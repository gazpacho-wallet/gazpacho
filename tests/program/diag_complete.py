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

The same run is DG-T2's scan (8.3) on a signing scenario. The run uses its
own random passphrase. Every process writes every secret it handles to its
own --test-secrets-out pipe, read here into memory only. The host also
writes the planted controls, and its local socket is used before the stop
to read the trace in full, follow a chain, and make a redacted and a full
export. No secret, in any form diag_secrets.py tries (whole, by 8-byte
window, by three words), is in any trace, output, API answer or export file,
or in the raw bytes of any file of the run (the bitcoind folder aside). The
controls are found in the host's trace, so the scan sees what it looks for,
and the members' secrets include the signing round's.
"""
import collections
import json
import os
import secrets as pysecrets
import shutil
import signal
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gzp_harness  # noqa: E402
from gzp_harness import Checks, Proc, free_port, kill_all, peer_id  # noqa: E402
# DG-T2: this run's own random passphrase (the shared one is plain words, whose
# 8-byte windows are ordinary log text), set before any process or file uses it.
gzp_harness.TEST_PASSPHRASE = "gzp-" + pysecrets.token_urlsafe(30)
import diag_trace  # noqa: E402
import re  # noqa: E402
import secret_scan  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = Checks()
diag_trace.check = check
lobby.check = check
slice1.check = check
DIAG = "--diagnostics=on"
TICK = ("--test-sign-tick-ms", "100")


class ScanWorld(slice1.ChainWorld):
    """ChainWorld with every process's secrets read from its own pipe, the host's
    planted controls, and the host's local socket (its interface on a free port)."""

    def __init__(self, exe, work, name, rt):
        super().__init__(exe, work, name, rt)
        self.secrets = []
        self.readers = []

    def args(self, who, role):
        a = super().args(who, role)
        if role == "host":
            a = [x for x in a if x != "--no-interface"] + ["--interface-port", str(free_port()),
                                                            "--test-diag-plant"]
        return a

    def _start(self, who, role, extra):
        self.runs[who] = self.runs.get(who, 0) + 1
        rfd, wfd = os.pipe()
        os.set_inheritable(wfd, True)
        p = Proc("%s-%d" % (who, self.runs[who]), self.args(who, role) + list(extra) +
                 ["--test-secrets-out", str(wfd)], self.logs, stdin=True, pass_fds=(wfd,))
        os.close(wfd)
        t = threading.Thread(target=self._read, args=(rfd, who), daemon=True)
        t.start()
        self.readers.append(t)
        self.procs.append(p)
        return p

    def _read(self, rfd, who):
        buf = b""
        with os.fdopen(rfd, "rb") as f:
            for chunk in iter(lambda: f.read(65536), b""):
                buf += chunk
        for line in buf.decode().splitlines():
            parts = line.split(" ")
            if len(parts) == 3 and parts[0] == "secret":
                self.secrets.append((who, parts[1], bytes.fromhex(parts[2])))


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
    runtime = os.path.join(work, "runtime")
    os.makedirs(runtime, mode=0o700)
    os.environ["XDG_RUNTIME_DIR"] = runtime   # the host's socket token goes here
    rt = slice1.Regtest(bindir, work)
    w = ScanWorld(exe, work, "case", rt)
    api_texts, api_raws = [], []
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
        # DG-T2: what the host's local socket gives out, kept for the scan. On the socket the
        # full trace comes only through a full export with the passphrase (diagnostics 3.3).
        hdir = os.path.join(work, "case", "host")
        ce, xe = diag_trace.socket_call(hdir, runtime, "GET", "/diagnostics/entries?level=redacted&limit=200")
        check(ce == 200 and xe.get("entries"), "the host's redacted entries over its socket (%s)" % ce)
        api_texts.append(("api entries", json.dumps(xe)))
        cb, xb = diag_trace.socket_call(hdir, runtime, "GET",
                                        "/diagnostics/entries?level=redacted&type=chain.broadcast")
        corr = next((e["corr"] for e in xb.get("entries", [])), None)
        api_texts.append(("api broadcasts", json.dumps(xb)))
        cc, xc = diag_trace.socket_call(hdir, runtime, "GET", "/diagnostics/chains/%s?level=redacted" % corr)
        check(cb == 200 and corr is not None and cc == 200 and
              any(e["type"] == "chain.broadcast" for e in xc.get("entries", [])),
              "the funding broadcast's chain over the socket (%s %s %s)" % (cb, corr, cc))
        api_texts.append(("api chain", json.dumps(xc)))
        cf, xf = diag_trace.socket_call(hdir, runtime, "GET", "/diagnostics/entries?level=full&limit=200")
        check(cf == 400 and xf.get("code") == "missing_field" and xf.get("field") == "/passphrase",
              "full entries over the socket are refused: a read carries no passphrase (%s %s)" % (cf, xf.get("code")))
        full_body = {"level": "full", "confirm_level": "full", "passphrase": gzp_harness.TEST_PASSPHRASE}
        for level, body in (("redacted", {"level": "redacted"}), ("full", full_body)):
            cx, xx = diag_trace.socket_call(hdir, runtime, "POST", "/diagnostics/exports", body)
            cr, _, raw = diag_trace.socket_raw(hdir, runtime, "/diagnostics/exports/%s/file" % xx.get("export_id"))
            lines = diag_trace.export_lines(raw) if cr == 200 else []
            check(cx == 202 and cr == 200 and len(lines) > 1,
                  "a %s export made and taken over the socket (%s %s, %d lines)" % (level, cx, cr, len(lines)))
            api_texts.append(("%s export" % level, "\n".join(json.dumps(x) for x in lines)))
            api_raws.append(("%s export file" % level, raw))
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
        scan_secrets(w, work, exe, traces, api_texts, api_raws)
    finally:
        w.stop()
        kill_all(w.procs)
        rt.stop()
    return check.result("program_diag_complete", work)


EXEMPT = (
    # (exact path relative to the work folder, the one kind it may hold, why)
    (re.compile(r"^runtime/gazpacho-[0-9a-f]+/socket\.token$"), "api_token", "the socket token file (local-api 4.6)"),
    (re.compile(r"^case/(host|m[0-9])/diag/run\.key$"), "folder_key", "the folder key's own file (diagnostics 5.9)"),
)


def exempt(where, kind):
    return any(rx.match(where) and kind == k for rx, k, _ in EXEMPT)


def scan_secrets(w, work, exe, traces, api_texts, api_raws):
    """DG-T2 on this run (secret_scan.py: every encoding, by window)."""
    for t in w.readers:
        t.join(10)
    kinds = collections.defaultdict(set)
    for who, k, _ in w.secrets:
        kinds[who].add(k)
    reg = secret_scan.registry()
    every = set().union(*kinds.values()) if kinds else set()
    want = {k for k, scen in reg.items() if scen == "complete"}
    check(want <= every and every <= set(reg),
          "secrets: every registry kind of scenario 'complete' is reported, nothing outside the registry "
          "(missing %s; unregistered %s)" % (sorted(want - every), sorted(every - set(reg))))
    check({"passphrase", "seed", "dsk", "transport_key", "host_key", "planted", "final_sig", "wallet_key"}
          <= kinds["host"], "secrets: the host reported its secrets (%s)" % sorted(kinds["host"]))
    for n in ("m1", "m2", "m3"):
        check({"passphrase", "seed", "lobby_key", "random_secret", "musig_secnonce", "musig_pubnonce",
               "partial_sig"} <= kinds[n],
              "secrets: %s reported its secrets, the signing round's included (%s)" % (n, sorted(kinds[n])))
    words = [(k, v.decode()) for _, k, v in w.secrets if k == "words"]
    planted = [v for _, k, v in w.secrets if k == "planted"]
    others = sorted({(k, v) for _, k, v in w.secrets if k not in ("planted", "words")})
    others.append(("passphrase", gzp_harness.TEST_PASSPHRASE.encode()))
    texts = [("%s trace" % n, "\n".join(json.dumps(e) for e in entries)) for n, (entries, _, _) in traces.items()]
    texts += [("%s output" % p.name, "\n".join(p.lines)) for p in w.procs]
    texts += api_texts
    raws = list(api_raws)
    fake = pysecrets.token_bytes(32)
    controls = secret_scan.write_controls(os.path.join(work, "control"), fake)
    for d, dirs, ns in os.walk(work):
        if os.path.abspath(d) == os.path.abspath(work):
            dirs[:] = [x for x in dirs if x != "bitcoind"]   # the node's own folder: not ours
        for n in ns:
            pth = os.path.join(d, n)
            try:
                with open(pth, "rb") as f:
                    raws.append((os.path.relpath(pth, work), f.read()))
            except OSError:
                pass
    ph = secret_scan.Scanner([("planted", v) for v in planted]).scan(texts, [])
    check(len(planted) == 1 and any(h[0] == "host trace" for h in ph),
          "secrets: the planted control is found in the host's trace (%s)" % ph)
    ch = secret_scan.Scanner([("control", fake)]).scan([], raws)
    for name, enc in controls:
        rel = os.path.join("control", name)
        check(any(h[0] == rel for h in ch), "secrets: the fake secret is found as %s in a file of the run (%s)"
              % (enc, rel))
    sc = secret_scan.Scanner(others, words)
    missed = [(n, k) for n, k, data in secret_scan.in_memory_controls(others)
              if k not in {x for x, _ in sc.find(data)}]
    check(not missed, "secrets: every reported kind is found in every encoding (%d kinds; missed %s)"
          % (len({k for k, _ in others}), missed[:10]))
    hits = sc.scan(texts, [(x, d) for x, d in raws if not x.startswith("control/")], exempt)
    check(not hits, "secrets: none in any form or 8-byte window, in traces, outputs, API answers, exports or files "
          "(%d secrets, %d texts, %d files; hits %s)" % (len(others) + len(words), len(texts), len(raws), hits[:10]))


if __name__ == "__main__":
    sys.exit(main())
