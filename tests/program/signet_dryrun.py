#!/usr/bin/env python3
"""program_signet_dryrun (docs/runbooks/slice-1.5-signet.md): the whole Slice 1.5
signet milestone set, the wide set of section 10 (F1 to F10 and the S12 probe),
through tools/signet-milestones.py on regtest pairs of our own (alpha at 0.1
sat/vB, beta at 1 sat/vB, two operators), with the terms, amounts and timelocks
the signet run uses; the runs started together, GZ_DRYRUN_PARALLEL at a time
(default 3), each on its own node pair.

    python3 -I signet_dryrun.py PATH_TO_GAZPACHO_TEST WORK_DIR GZ_CHAIN_TEST [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. Before any chain starts, the driver's
fail-closed rules: signet without --standing-approval, a fee rate other than
0.1 sat/vB, gz-chain-test on signet, and
resuming a regtest run are each refused, and nothing is written. Then each run, from its results.json:
  s12        the probe finds the package endpoint on both servers; the zero-fee
             parent is refused alone and taken as a package, both mined.
  f3, f4     S1: the root kickoff as a package (S12 step 4) and alone; the
             spends refused as non-final at L - 1, mined from L + 1; 100,000 =
             16 + 17,173 change + 82,811, and 82,528 back to the host.
  f5, f6     S5: the funding never on chain; the coin = the spend's fee + what
             it pays the host.
  f7         S6 run B at host + 4: the funding held 45 blocks; the members abandon it at
             their deadline and refuse it at the late burial (never Live); the
             host recovers it as S1, every satoshi accounted.
  f8         S9: aborted after the partial signatures, the host stopped: no
             attempt 2, nothing broadcast; each member's journal: attempt 1
             Abandoned, then Dead when the coin is spent back.
  f9         S10: an ack withheld, minimum = target: no funding; the others
             abandon at their deadline, then Dead.
  f2 (life)  host + 4: S2 and S3 through the members' own leave-alone (P4),
             S3 sending only its own steps; the owed refusal; the host's
             sweep of the untouched root output; every member's root output
             accounted to the satoshi. Its recovery is interrupted after the
             host's first sweep (--test-interrupt-recover) and resumed from
             state.json, as after the server's restart: it must end whole.
  f1 (wide)  host + 9 at depth 3: S2 at depth 3 and S3 by P4, CRASH killed and
             restarted during S2's exit, RESTORE started from its backup, S4,
             CRASH, RESTORE and STAY online at the sweep, OFF offline until
             after it; every member's root output accounted to the satoshi.
  f1, f2     what the root sweeps leave in the tree (f2: S2's and S3's leaves,
             40,000; f1: more) is swept by the host's own program (P5, #181)
             to its own receive addresses at 0.1 sat/vB: every leftover output
             of each member's path swept, left = back + fees to the satoshi,
             nothing left in the tree, the ledger's host group = every sweep.
  f10        S14, the cooperative close (spec/close.md) at host + 4, Live: every
             member approves, the host closes; from the chain, one transaction
             spends the funding (nSequence 1, version 3) and pays the host its
             output and the 240-sat anchor at 0.1 sat/vB, each member its
             balance (0: owed nothing, no member output); every party sends
             it and records it buried; the root kickoff is refused; the ledger
             names every output (host, anchor, change), and fails at +1.
The faults (runbook 8): f3 and f10 run through server outages, f10 with our own
node as a third source, f5's driver restarts after its coin is recorded, and
f4, f6 and f8 pay through fund_stub.py, which pays and then fails, hangs past
the timeout, or outlives a driver that dies before its record: each stops in
doubt, is resumed with --funding-checked, and the coin is paid exactly once.
With GZ_DRYRUN_ONLY set, the runs left out are named and the test exits 77
(skipped): only the whole set passes.
"""
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks  # noqa: E402

check = Checks()
DRIVER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "signet-milestones.py")


def drive(*a, timeout=1500):
    r = subprocess.run([sys.executable, "-I", DRIVER] + list(a), capture_output=True, text=True, timeout=timeout)
    return r.returncode, r.stdout + r.stderr


def refusals(exe, gzc, work):
    base = ["--program", exe, "--chain-tool", gzc]
    out = os.path.join(work, "refused")
    cases = [
        ("signet without the standing approval", ["--chain", "signet", "--milestone", "s1"], "standing-approval"),
        ("the recovery's interruption on signet", ["--chain", "signet", "--standing-approval", "--milestone", "life",
                                                   "--test-interrupt-recover"], "for life and wide on regtest"),
        ("a fee rate of 1 sat/vB", ["--chain", "regtest", "--milestone", "s1", "--fee-rate", "1"], "0.1 sat/vB"),
        ("gz-chain-test on signet", ["--chain", "signet", "--standing-approval", "--milestone", "s1"], "not gz-chain-test"),
    ]
    for what, a, why in cases:
        rc, o = drive(*(base + a + ["--out", out]))
        check(rc == 2 and why in o and not os.path.exists(out), "refused: %s (%s)" % (what, why))
    os.makedirs(out)
    with open(os.path.join(out, "state.json"), "w") as f:
        json.dump({"steps": {}, "values": {}, "milestone": "s1"}, f)
    rc, o = drive(*(base + ["--chain", "regtest", "--milestone", "s1", "--out", out]))
    check(rc == 2 and "does not resume" in o, "refused: resuming a regtest run")
    rc, o = drive("--list", "--chain", "signet")
    ready = sorted(ln.split()[0] for ln in o.splitlines() if ln.rstrip().endswith("ready"))
    check(rc == 0 and ready == ["close", "life", "s1", "s10", "s12", "s5", "s6", "s9", "wide"] and
          [ln.split()[0] for ln in o.splitlines() if "NOT on signet" in ln] == ["pay"],
          "--list: nine runs ready on signet, close (F10) too, and pay not, until a build funds a solo factory (%s)" % ready)
    rc, o = drive("--list", "--chain", "regtest")
    check(rc == 0 and "NOT on" not in o and o.count("ready") == 10, "--list on regtest: all ten runs ready")


def port_checks(work):
    """The host's lobby port (runbook 10.7), without a chain: taken from 20000-29999 outside the kernel's
    ephemeral range; none (fail closed) when that range covers it all; a held port is reported busy and
    the host is not started."""
    import importlib.util
    import socket
    spec = importlib.util.spec_from_file_location("signet_milestones", DRIVER)
    d = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(d)
    os.makedirs(work, exist_ok=True)
    rng = os.path.join(work, "range")
    with open(rng, "w") as f:
        f.write("20000\t25000\n")
    picks = {d.lobby_port(seed, rng) for seed in ("a", "b", "c", "d")}
    check(all(p is not None and 25001 <= p <= 29999 for p in picks) and len(picks) > 1,
          "lobby port: from 25001-29999 when the ephemeral range is 20000-25000, spread by the run's folder (%s)" % picks)
    with open(rng, "w") as f:
        f.write("1024\t65535\n")
    check(d.lobby_port("a", rng) is None, "lobby port: none when the ephemeral range covers 20000-29999 (fail closed)")
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    s.listen(1)
    held = s.getsockname()[1]
    try:
        w = d.World("/nonexistent-program", os.path.join(work, "private"), None, port=held)
        w.busy_wait = 0
        try:
            w.host()
            busy = None
        except d.PortBusy as e:
            busy = str(e)
        check(not d.port_free(held) and busy is not None and ("host port %d busy" % held) in busy and not w.procs,
              "a held lobby port: host() fails closed, nothing started (%s)" % busy)
    finally:
        s.close()
    check(d.port_free(held), "the same port, released: free again")


def net_checks():
    """Our own node's RPC (runbook 4), without a chain: only this machine, and only read-only calls and
    sendrawtransaction, refused before anything is sent."""
    import importlib.util
    spec = importlib.util.spec_from_file_location("signet_milestones_net", DRIVER)
    d = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(d)
    for url in ("http://192.0.2.1:38332", "https://127.0.0.1:38332", "http://127.0.0.1"):
        try:
            d.NodeRpc(url, "/nonexistent", "signet")
            bad = None
        except ValueError as e:
            bad = str(e)
        check(bad is not None, "--node-rpc %s is refused: the node's RPC on this machine only" % url)
    n = d.NodeRpc("http://127.0.0.1:1", "/nonexistent", "signet")
    for method in ("sendtoaddress", "walletpassphrase", "dumpprivkey", "stop", "getnewaddress"):
        try:
            n.call(method)
            bad = None
        except ValueError as e:
            bad = str(e)
        check(bad is not None and "read-only" in bad, "the node's RPC: %s is never called" % method)
    try:
        n.call("getblockcount")
        how = "answered"
    except d.Unreachable as e:
        how = str(e)
    check("cookie" in how, "a read the cookie file cannot serve is a source that does not answer (%s)" % how)


def outage_seen(x, who, at_least):
    """The driver logged each of `who` gone and back, after at least `at_least` seconds."""
    o = x.get("net_outages", [])
    return all(any(e["source"] == w and e["seconds"] >= at_least for e in o) for w in who)


def result(work, name):
    p = os.path.join(work, name, "results.json")
    if not os.path.exists(p):
        return {"result": "missing", "values": {}, "failures": ["no results.json"]}
    with open(p) as f:
        return json.load(f)


# The network faults (runbook 8): f3's coin wait with both servers dropping every connection for 150 s;
# f5's driver stopped right after it asked for its coin and started again from state.json; f10 with our own
# node as a third source (alpha's RPC), its coin wait in the same 150 s outage (the node alone answers),
# then alpha alone dropping connections for 60 s once the members joined (the programs running: the round,
# the funding, the burial).
# The funding faults (review H1 of #230): the paying wallet stood in for by fund_stub.py, which pays, then
# f4: fails (exit 1); f6: never ends (stopped at --fund-timeout-s 20); f8: the driver dies after it paid,
# before its record. Each stops in doubt, the dry run checks the wallet (it paid once) and resumes with
# --funding-checked: the coin paid exactly once, the command run exactly once.
OUTAGE_S = 150
STUB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fund_stub.py")


def stub(mode, *extra):
    return ["--fund-cmd", " ".join([sys.executable, "-I", STUB, "{address}", "{sat}", "{rpc}", "{cookie}",
                                    "{out}/fund-count", mode] + list(extra)), "--test-resume-checked"]


RUNS = [("s12", "s12"), ("f3", "s1", "--kickoff", "package", "--test-outage", "address:all:%d" % OUTAGE_S),
        ("f4", "s1", "--kickoff", "alone", *stub("fail")),
        ("f5", "s5", "--test-restart-after", "fund-sent"),
        ("f6", "s5", "--fund-timeout-s", "20", *stub("hang", "120")), ("f7", "s6"), ("f8", "s9", "--test-restart-after", "fund-cmd-returned", *stub("ok")), ("f9", "s10"), ("f2", "life", "--test-interrupt-recover"), ("f1", "wide"),
        ("f10", "close", "--test-node-rpc", "--test-outage", "address:all:%d" % OUTAGE_S, "--test-outage", "joined:alpha:60")]


def run(exe, gzc, bindir, work, name, milestone, *extra):
    rc, o = drive("--chain", "regtest", "--bitcoin-bin", bindir, "--program", exe, "--chain-tool", gzc,
                  "--milestone", milestone, "--out", os.path.join(work, name), *extra, timeout=2400)
    return rc, o


def remainders(mem):
    """The sum of what is left in the tree for the members, each outpoint once (members share them)."""
    seen = {}
    for m in mem.values():
        for e in m.get("left", []):
            seen[e["outpoint"]] = e["sat"] or 0
    return sum(seen.values())


def recovered(x, mem, want):
    """P5: what the root sweeps left in the tree, `want` sat (the members' remainders), all swept by the
    host's own program: every remainder outpoint spent by one of its sweeps, each sweep paying one output
    to a receive index of the host's at 0.1 sat/vB, back + fees = want; the ledger: no tree group, and
    its host group = the root sweeps + the recovery."""
    rows = x.get("recovered", [])
    left = {"%s:%d" % (o["txid"], o["vout"]): o["value"] for o in x.get("recover_left", [])}
    sweeps = {s["txid"] for s in rows}
    paths = [e for m in mem.values() for e in m.get("left", [])]
    back = sum(s["out"] for s in x.get("sweeps", [])) + x.get("recovered_sat", -1)
    return (sum(left.values()) == want == remainders(mem) and set(e["outpoint"] for e in paths) == set(left)
            and all(e["swept_by"] in sweeps for e in paths)
            and sorted(i for s in rows for i in s["inputs"]) == sorted(left)
            and all(isinstance(s["index"], int) and s["vsize"] * 0.1 <= s["fee"] < s["vsize"] * 0.1 + 1 for s in rows)
            and x.get("recovered_sat", 0) + x.get("recovered_fee", 0) == want and x.get("recovered_sat", 0) > 0
            and sum(s["out"] for s in rows) == x.get("recovered_sat") and sum(s["fee"] for s in rows) == x.get("recovered_fee")
            and x.get("tree_left_sat") == 0 and "tree" not in x.get("ledger_groups", {})
            and x.get("ledger_groups", {}).get("host") == back)


def outcome(work, name, rc, o):
    r = result(work, name)
    ok = check(rc == 0 and r["result"] == "pass", "%s: the driver passes (%s)" % (name, r["failures"][:3]))
    if not ok:
        print(o[-3000:])
    return r["values"]


def main():
    exe, work, gzc = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
    bindir = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    refusals(exe, gzc, work)
    port_checks(os.path.join(work, "ports"))
    net_checks()
    only = os.environ.get("GZ_DRYRUN_ONLY", "").split(",") if os.environ.get("GZ_DRYRUN_ONLY") else None
    runs = [r for r in RUNS if only is None or r[0] in only]
    with ThreadPoolExecutor(max_workers=int(os.environ.get("GZ_DRYRUN_PARALLEL", "3"))) as pool:
        futs = {r[0]: pool.submit(run, exe, gzc, bindir, work, *r) for r in runs}
        res = {k: f.result() for k, f in futs.items()}
    v = {k: outcome(work, k, *res[k]) for k in res}

    with open("/proc/sys/net/ipv4/ip_local_port_range") as f:
        elo, ehi = (int(x) for x in f.read().split()[:2])
    ports = {k: x.get("host_port") for k, x in v.items() if k != "s12"}
    check(all(isinstance(p, int) and 20000 <= p <= 29999 and not elo <= p <= ehi for p in ports.values())
          and len(set(ports.values())) == len(ports),
          "every host's lobby port is from 20000-29999, outside the ephemeral range %d-%d, one each: %s" % (elo, ehi, ports))
    if "s12" in v:
        check(v["s12"].get("package_servers") == 2 and len(v["s12"].get("package_parent", "")) == 64,
              "s12: two package endpoints; the pair mined")
    if "f3" in v:
        x = v["f3"]
        check(outage_seen(x, ("alpha", "beta"), OUTAGE_S - 30) and x.get("coin_sources")
              and set(x.get("coin_sources")) <= {"alpha", "beta"} and x.get("fund_requests") == 1,
              "f3: both servers dropped every connection for %d s during the coin wait; the driver waited, saw the "
              "coin once they answered (%s), and the run ends whole (%s)" % (OUTAGE_S, x.get("coin_sources"), x.get("net_outages")))
    for name, why, restarts in (("f4", "failed (exit 1", 1), ("f6", "did not end within 20 s", 1),
                                ("f8", None, 2)):
        if name not in v:
            continue
        x = v[name]
        try:
            with open(os.path.join(work, name, "fund-count")) as f:
                paid = len(f.read().splitlines())
        except OSError:
            paid = 0
        check(paid == 1 and x.get("fund_requests") == 1 and x.get("coins_at_address") == 1 and x.get("coin_sat") == 100000
              and x.get("test_restarts") == restarts and (why is None or why in (x.get("fund_doubt") or ""))
              and (why is not None or not x.get("fund_doubt")),
              "%s: the paying wallet paid, then %s; the driver stopped in doubt and, resumed with --funding-checked, "
              "never ran it again: the command ran %d time(s), %s coin(s) of 100,000 sat at the host's address, from "
              "the chain (%s)" % (name, why or "the driver died before its record", paid, x.get("coins_at_address"),
                                  x.get("fund_doubt")))
    if "f5" in v:
        x = v["f5"]
        check(x.get("test_restarts") == 1 and x.get("fund_requests") == 1 and x.get("coin_sat") == 100000,
              "f5: the driver stopped once its coin was paid and recorded, and started again from state.json: the coin asked "
              "for once, found, the run whole (restarts %s, coin requests %s)" % (x.get("test_restarts"), x.get("fund_requests")))
    for name in ("f5", "f6"):
        if name in v:
            x = v[name]
            check(x.get("spend_out", 0) + x.get("spend_fee", 0) == x.get("coin_sat") == 100000 and 0 < x.get("spend_fee", 0) < 100,
                  "%s: the coin (%s) = the spend's fee (%s) + what it pays the host (%s)"
                  % (name, x.get("coin_sat"), x.get("spend_fee"), x.get("spend_out")))
    for name, how in (("f3", "package"), ("f4", "alone"), ("f7", "alone")):
        if name not in v:
            continue
        x = v[name]
        sw = x.get("sweeps", [])
        check(len(sw) == 2 and all(s["locktime"] == x.get("L") for s in sw) and x.get("L") == x.get("E", 0) - 5,
              "%s: two root-output spends, each with lock time L = E - 5 = %s" % (name, x.get("L")))
        check(x.get("root_how") == how and (bool(x.get("root_child")) == (how == "package")),
              "%s: the root kickoff went %s" % (name, how))
        back = sum(s["out"] for s in sw)
        check(x.get("amount") == 82811 and back == 82528 and x.get("change_sat") == 17173,
              "%s: coin 100000 = change %s + factory %s (+ 16 fee); %s back to the host (82811 - 17 - 240 - 26)"
              % (name, x.get("change_sat"), x.get("amount"), back))
    if "f3" in v:
        check(v["f3"].get("E") == v["f3"].get("begin_tip", 0) + 180, "f3: E = the begin + 180 (T1)")
    if "f7" in v:
        x = v["f7"]
        check(x.get("E") == x.get("begin_tip", 0) + 112 and x.get("held_until", 0) > x.get("begin_tip", 0) + 36,
              "f7: E = the begin + 112 (lifetime 72, wind-down 40); the funding held past the deadline (until %s)"
              % x.get("held_until"))
        check(all(k == ["3", "5"] for k in x.get("member_verdicts", {}).values()) and len(x.get("member_verdicts", {})) == 4,
              "f7: every member refused the late factory (abandoned, then funded, not live): %s" % x.get("member_verdicts"))
    for name in ("f8", "f9"):
        if name in v:
            x = v[name]
            check(x.get("spend_out", 0) + x.get("spend_fee", 0) == x.get("coin_sat") == 100000 and 0 < x.get("spend_fee", 0) < 100,
                  "%s: no factory: the coin (%s) = the spend's fee (%s) + what it pays the host (%s)"
                  % (name, x.get("coin_sat"), x.get("spend_fee"), x.get("spend_out")))
    if "f2" in v:
        x = v["f2"]
        s2, s3 = x.get("leave-S2", []), x.get("leave-S3", [])
        check(len(s2) == 4 and all(s["how"] in ("alone", "package") for s in s2), "f2: S2's path, four steps sent by its program")
        check(len(s3) == 4 and [s["how"] for s in s3[:2]] == ["already", "already"]
              and all(s["how"] in ("alone", "package") for s in s3[2:]), "f2: S3 sends only its own two steps")
        check(len(x.get("sweeps", [])) == 1, "f2: the host sweeps the one untouched root output")
        mem = x.get("members", {})
        check(len(mem) == 4 and all(m["ended"] in ("tree", "host_sweep") for m in mem.values()),
              "f2: every member's root output accounted: %s" % {k: m["ended"] for k, m in mem.items()})
        check(x.get("interrupted_left", 0) > 0 and x.get("interrupted_how") != "none",
              "f2: the recovery interrupted after the host's first sweep, %s outputs still in the tree (%s)"
              % (x.get("interrupted_left"), x.get("interrupted_how")))
        check(recovered(x, mem, 40000), "f2: the host's program sweeps S2's and S3's leaves, 4 x 10,000 sat, to its own "
              "addresses: %s sat back + %s sat fees; nothing left in the tree" % (x.get("recovered_sat"), x.get("recovered_fee")))
    if "f1" in v:
        x = v["f1"]
        roles = x.get("roles", {})
        check(sorted(roles.values()) == sorted(["S2", "S3", "S4", "OFF", "CRASH", "RESTORE", "STAY", "STAY", "STAY"]),
              "f1: nine members, nine paths: %s" % roles)
        check(len(x.get("leave-S2", [])) == 5 and x.get("amount") == 331510,
              "f1: S2's path at depth 3, five steps; the factory output %s sat" % x.get("amount"))
        mem = x.get("members", {})
        swept = [m for m in mem.values() if m["ended"] == "host_sweep"]
        check(len(mem) == 9 and all(m["ended"] in ("tree", "host_sweep") for m in mem.values()) and
              all(m["back"] + m["fee"] == m["root_value"] for m in swept),
              "f1: every member's root output accounted to the satoshi: %s" % {k: m["ended"] for k, m in mem.items()})
        check(all(mem[n]["ended"] == "host_sweep" for n, r in roles.items() if r in ("S4", "OFF")),
              "f1: S4 and OFF swept by the host at L")
        leaves = [m for n, m in mem.items() if roles.get(n) in ("S2", "S3")]
        check(len(leaves) == 2 and all([e["sat"] for e in m["left"]] == [10000, 10000] for m in leaves),
              "f1: S2's and S3's leaves each leave 10,000 + 10,000 sat (channel and spare) in the tree")
        check(remainders(mem) > 40000 and recovered(x, mem, remainders(mem)),
              "f1: the host's program sweeps what the members' paths left, %s sat: %s sat back + %s sat fees; "
              "nothing left in the tree" % (remainders(mem), x.get("recovered_sat"), x.get("recovered_fee")))
    if "f10" in v:
        x = v["f10"]
        check(x.get("coin_sources") == ["node"] and outage_seen(x, ("alpha", "beta"), OUTAGE_S - 30)
              and sum(e["source"] == "alpha" for e in x.get("net_outages", [])) >= 2,
              "f10: with both servers down, our own node alone showed the coin; the lobby waited for the servers; "
              "alpha down again for 60 s while the parties ran the round, the run went on (coin seen by %s; %s)" % (x.get("coin_sources"), x.get("net_outages")))
        am, host, fee, vs = x.get("amount", 0), x.get("close_host_sat", -1), x.get("close_fee", -1), x.get("close_vsize", 0)
        amounts = x.get("close_amounts", {})
        check(len(x.get("close_txid", "")) == 64 and host + 240 + fee == am and vs * 0.1 <= fee < vs * 0.1 + 1
              and x.get("close_host_script", "").startswith("5120") and (am, host, fee) == (82811, 82558, 13)
              and isinstance(x.get("close_host_index"), int),
              "f10: the close pays the factory output %s = host %s (its own receive index %s) + anchor 240 + fee %s "
              "(%s vB, 0.1 sat/vB); 82,811 = 82,558 + 240 + 13" % (am, host, x.get("close_host_index"), fee, vs))
        check(amounts.get("host") == host and sorted(k for k in amounts if k != "host") == ["m1", "m2", "m3", "m4"]
              and all(amounts[k] == 0 for k in amounts if k != "host"),
              "f10: every party records the close buried: the host its output, each member its balance 0 (%s)" % amounts)
        check(x.get("ledger_groups") == {"host": host, "anchor": 240, "change": x.get("change_sat")}
              and x.get("coin_sat") == 100000 and x.get("change_sat") == 17173 and 100000 - 17173 - am == 16,
              "f10: the ledger names every output: host %s, anchor 240, change %s; coin 100000 (%s)"
              % (host, x.get("change_sat"), x.get("ledger_groups")))
    skipped = [r[0] for r in RUNS if r not in runs]
    if skipped:
        print("SKIP: GZ_DRYRUN_ONLY left out %s: only the whole set passes" % ", ".join(skipped))
        check.result("program_signet_dryrun", work)
        return 77
    return check.result("program_signet_dryrun", work)


if __name__ == "__main__":
    sys.exit(main())
