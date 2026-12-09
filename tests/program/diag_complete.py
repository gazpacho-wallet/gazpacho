#!/usr/bin/env python3
"""DG-T1, completeness against ground truth on a multi-process regtest run
(spec/diagnostics.md 6.5, 16).

    python3 -I diag_complete.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Slice 1's first case (tests/program/slice1.py) with the diagnostic mode on in
every process: a host and three members (AUTO signing) on a real regtest
node through the Esplora look-alike. The lobby fills, the round is signed,
the host broadcasts the funding, it is buried and every party goes Live;
then every process is stopped. Exits 77 when no bitcoind is given.

Each process's trace is then checked against what lies outside the traced
path:

  1. its journal file (read back by the journal's own reader): every batch
     is exactly one journal.batch stored, and back, same ids, record count
     and types;
  2. bitcoind's RPC: every transaction of the run's blocks and mempool but
     the test's own payment to the host (a third party's, logged here) is a
     chain.broadcast in some process's trace, the funding among them; every
     broadcast the chain answered accepted is in a block or the mempool;
  3. its transport frame log: every frame out is one digest of a net.send
     or one net.frame_own, every frame in one of a net.recv or one
     net.frame_own, and back; between the host and the members, every frame
     received is a frame sent;
  4. every chain.broadcast and every net.send reaches, by cause, a
     runner.carry, its engine.action, its engine.step_end and
     engine.step_begin, and a root;
  5. every engine.action has at most one runner.carry or runner.drop, no
     fifo_mismatch, a held action carried after its journal.confirm;
  6. the signing round: signer.key op=secret entries, more than zero in
     every member, equal in number to the key port's own count (the test
     build's "diag-keyport" line, counted in the port's body);
  7. no seq repeats, every cause and corr resolves, nothing dropped.
"""
import collections
import os
import shutil
import signal
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, kill_all, peer_id  # noqa: E402
import diag_trace  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = Checks()
diag_trace.check = check
lobby.check = check
slice1.check = check
DIAG = "--diagnostics=on"
TICK = ("--test-sign-tick-ms", "100")


def run_ids(entries):
    return diag_trace.runs_in_order(entries)


def cause_chain_ok(bys, e):
    """e -> runner.carry -> engine.action -> engine.step_end -> engine.step_begin -> ... -> a root."""
    c = bys.get(e.get("cause"))
    if not c or c["type"] != "runner.carry":
        return "no runner.carry"
    a = bys.get(c.get("action"))
    if not a or a["type"] != "engine.action":
        return "no engine.action"
    end = bys.get(a.get("cause"))
    if not end or end["type"] != "engine.step_end":
        return "no step_end"
    begin = bys.get(end.get("cause"))
    if not begin or begin["type"] != "engine.step_begin" or end.get("step") != begin["seq"]:
        return "no step_begin"
    seen, x = set(), begin
    while "cause" in x:
        if x["seq"] in seen:
            return "a cause loop"
        seen.add(x["seq"])
        x = bys.get(x["cause"])
        if x is None:
            return "a cause that does not resolve"
    return None


def chain_txids(rt, start_height):
    """Every non-coinbase txid in the blocks after start_height, and the mempool's."""
    out = set()
    tip = int(rt.cli("getblockcount"))
    for h in range(start_height + 1, tip + 1):
        b = rt.cli("getblock", rt.cli("getblockhash", str(h)), "1")
        out.update(b["tx"][1:])
    out.update(rt.cli("getrawmempool"))
    return out


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    rt = slice1.Regtest(bindir, work)
    w = slice1.ChainWorld(exe, work, "case", rt)
    try:
        start_height = int(rt.cli("getblockcount"))
        addr = w.host_address()
        if not check(addr is not None, "the host's first receive address is a regtest one"):
            return check.result("program_diag_complete", work)
        third_party = {rt.pay(addr, slice1.FUNDED_SAT)}   # the test's own payment: logged here
        h = w.host(*TICK, DIAG)
        if not check(started(h) and w.hkey is not None, "the host starts on regtest"):
            return check.result("program_diag_complete", work)
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % slice1.FUNDED_SAT, timeout=30) is not None,
              "the host's wallet finds its coin")
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "the lobby opens")
        names = ("m1", "m2", "m3")
        ms = {n: w.member(n, "--member-signing", "auto", *TICK, DIAG) for n in names}
        check(all(started(m) for m in ms.values()), "three members start")
        for n in names:
            w.join(ms[n], t)
        check(state(h, t, "host", slice1.FUNDING, timeout=240), "the round is signed: the host reaches Funding")
        txid = slice1.funding_txid(h, t)
        check(txid is not None, "the host broadcasts the funding")
        procs = [h] + [ms[n] for n in names]
        check(slice1.bury(rt, procs, t), "the funding is buried and every party goes Live")
        time.sleep(1.5)
        for p in procs:
            p.p.send_signal(signal.SIGTERM)
        for p in procs:
            check(p.exit_code(30) == 0, "%s stops cleanly" % p.name)
        w.clean("the run")

        keys = [w.hkey] + [m.group(1) for m in (ms[n].wait_for(r"member key=([0-9a-f]{66})", timeout=0.1)
                                                for n in names) if m]
        traces = {}
        for name, proc in [("host", h)] + [(n, ms[n]) for n in names]:
            folder = os.path.join(work, "case", name)
            # 1, 5, 7 (and the step pairs, the program entries, the scan of 8-byte key windows)
            entries = diag_trace.compare(name, folder, exe, keys, 1)
            runs = run_ids(entries)
            if not check(bool(runs), "%s: the trace has its runs (%d)" % (name, len(runs))):
                continue
            run = runs[-1]
            traces[name] = (entries, run, proc)
            # 3: the frame log against the trace
            diag_trace.check_frames(name, entries, run, proc)
            es = [e for e in entries if e["run"] == run]
            bys = {e["seq"]: e for e in es}
            # 4: the cause chains
            sends = [e for e in es if e["type"] in ("chain.broadcast", "net.send")]
            broken = [(e["type"], e["seq"], why) for e in sends for why in [cause_chain_ok(bys, e)] if why]
            check(sends and not broken,
                  "%s: every chain.broadcast and net.send (%d) reaches a carry, its action, step_end, step_begin "
                  "and a root (%s)" % (name, len(sends), broken[:4]))
            # 6: the key port
            traced = sum(1 for e in entries if e["type"] == "signer.key" and e["op"] == "secret")
            ported = sum(int(l.split("diag-keyport secret=")[1].split()[0]) for l in list(proc.lines)
                         if "diag-keyport secret=" in l)
            check(traced == ported and (name == "host" or traced > 0),
                  "%s: signer.key op=secret entries (%d) equal the key port's own count (%d)%s" %
                  (name, traced, ported, "" if name == "host" else ", more than zero"))

        # 3 between peers: every frame received is a frame sent (members to the host and back)
        if "host" in traces and all(n in traces for n in names):
            hid = peer_id(w.hkey)
            hlog = diag_trace.frame_log(h)
            mlogs = [diag_trace.frame_log(ms[n]) for n in names]
            to_host = collections.Counter(g for lg in mlogs for d, peer, _, g in lg if d == "out" and peer == hid)
            from_host = collections.Counter(g for lg in mlogs for d, peer, _, g in lg if d == "in" and peer == hid)
            host_in = collections.Counter(g for d, _, _, g in hlog if d == "in")
            host_out = collections.Counter(g for d, _, _, g in hlog if d == "out")
            check(sum(host_in.values()) > 0 and not (host_in - to_host),
                  "between: every frame the host received is a frame a member sent it (%d; %d not sent)" %
                  (sum(host_in.values()), sum((host_in - to_host).values())))
            check(sum(from_host.values()) > 0 and not (from_host - host_out),
                  "between: every frame a member received from the host is a frame the host sent (%d; %d not sent)" %
                  (sum(from_host.values()), sum((from_host - host_out).values())))

        # 2: bitcoind's view against every trace's broadcasts
        on_chain = chain_txids(rt, start_height)
        broadcast = set()
        accepted = set()
        for entries, run, _ in traces.values():
            for e in entries:
                if e["type"] == "chain.broadcast":
                    broadcast.update(x for x in (e.get("txid"), e.get("child_txid")) if x)
                elif e["type"] == "chain.report" and e.get("broadcast") == "accepted" and e.get("txid"):
                    accepted.add(e["txid"])
        ours = on_chain - third_party
        check(txid in broadcast and txid in on_chain,
              "chain: the funding (%s) is a chain.broadcast and on the chain" % (txid or "?")[:16])
        check(ours and not (ours - broadcast),
              "chain: every transaction of the run on the chain but the test's payment is a chain.broadcast "
              "(%d; not traced %s)" % (len(ours), sorted(ours - broadcast)[:3]))
        check(accepted and not (accepted - on_chain),
              "chain: every broadcast answered accepted is on the chain (%d; missing %s)" %
              (len(accepted), sorted(accepted - on_chain)[:3]))
    finally:
        w.stop()
        kill_all(w.procs)
        rt.stop()
    return check.result("program_diag_complete", work)


if __name__ == "__main__":
    sys.exit(main())
