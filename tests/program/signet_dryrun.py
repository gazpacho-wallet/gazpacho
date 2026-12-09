#!/usr/bin/env python3
"""program_signet_dryrun (docs/runbooks/slice-1.5-signet.md): the whole Slice 1.5
signet milestone set, in the runbook's order, through tools/signet-milestones.py
on a regtest pair of our own (alpha at 0.1 sat/vB, beta at 1 sat/vB, two
operators), with the terms, amounts and timelocks the signet run uses.

    python3 -I signet_dryrun.py PATH_TO_GAZPACHO_TEST WORK_DIR GZ_CHAIN_TEST [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. Before any chain starts, the driver's
fail-closed rules: signet without --standing-approval, a milestone that cannot
bring its coins back on signet yet, a fee rate other than 0.1 sat/vB, gz-chain-test
on signet, and resuming a regtest run are each refused, and nothing is written.
Then each milestone, from its results.json and the chain:
  s12   the probe finds the package endpoint on both servers; the zero-fee
        parent is refused alone and taken as a package, both mined.
  s5    the funding is never on chain; every member abandons it at the deadline
        and shows it dead once the input's spend is buried; the ledger: the
        coin = the spend's fee + what it pays the host.
  s1    twice: the root kickoff as a package (S12 step 4: the anchor spent by
        its child) and alone (the anchor left); the spends refused as
        non-final at L - 1 by both servers, mined from L + 1; the ledger
        balances with the host's amount = the spends' outputs.
  life  host + 4: m1's four steps, then m2's two own steps after the two
        shared ones; the owed refusal; the host's sweep of the untouched
        root output only; the ledger balances.
  s2d3  host + 9: the first member at depth 3 (m2) publishes its five steps;
        the ledger balances.
"""
import json
import os
import shutil
import subprocess
import sys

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
        ("life on signet (its coins need P4 and P5)", ["--chain", "signet", "--standing-approval", "--milestone", "life"],
         "does not run on signet yet"),
        ("s2d3 on signet", ["--chain", "signet", "--standing-approval", "--milestone", "s2d3"], "does not run on signet yet"),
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
    check(rc == 0 and "NOT on signet" in o and o.count("ready") == 3, "--list: s12, s5 and s1 ready on signet, life and s2d3 not")


def result(work, name):
    p = os.path.join(work, name, "results.json")
    if not os.path.exists(p):
        return {"result": "missing", "values": {}, "failures": ["no results.json"]}
    with open(p) as f:
        return json.load(f)


def run(exe, gzc, bindir, work, name, milestone, *extra):
    rc, o = drive("--chain", "regtest", "--bitcoin-bin", bindir, "--program", exe, "--chain-tool", gzc,
                  "--milestone", milestone, "--out", os.path.join(work, name), *extra)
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

    v = run(exe, gzc, bindir, work, "s12", "s12")
    check(v.get("package_servers") == 2 and len(v.get("package_parent", "")) == 64, "s12: two package endpoints; the pair mined")

    v = run(exe, gzc, bindir, work, "s5", "s5")
    check(v.get("spend_out", 0) + v.get("spend_fee", 0) == v.get("coin_sat") == 100000 and 0 < v.get("spend_fee", 0) < 100,
          "s5: the coin (%s) = the spend's fee (%s) + what it pays the host (%s)"
          % (v.get("coin_sat"), v.get("spend_fee"), v.get("spend_out")))

    for name, how in (("s1a", "package"), ("s1b", "alone")):
        v = run(exe, gzc, bindir, work, name, "s1", "--kickoff", how)
        sw = v.get("sweeps", [])
        check(len(sw) == 2 and all(s["locktime"] == v.get("L") for s in sw)
              and v.get("L") == v.get("begin_tip", 0) + 180 - 5,
              "%s: two root-output spends, each with lock time L = E - 5 = %s" % (name, v.get("L")))
        check(v.get("root_how") == how and (bool(v.get("root_child")) == (how == "package")),
              "%s: the root kickoff went %s" % (name, how))
        back = sum(s["out"] for s in sw)
        check(v.get("amount") == 82811 and back == 82528 and v.get("change_sat") == 17173,
              "%s: coin 100000 = change %s + factory %s (+ 16 fee); %s back to the host (82811 - 17 - 240 - 26)"
              % (name, v.get("change_sat"), v.get("amount"), back))

    v = run(exe, gzc, bindir, work, "life", "life")
    s2, s3 = v.get("path-S2", []), v.get("path-S3", [])
    check(len(s2) == 4 and all(s["how"] in ("alone", "package") for s in s2), "life: m1's path, four steps sent")
    check(len(s3) == 4 and [s["how"] for s in s3[:2]] == ["already", "already"], "life: m2 sends only its own two steps")
    check(len(v.get("sweeps", [])) == 1, "life: the host sweeps the one untouched root output")

    v = run(exe, gzc, bindir, work, "s2d3", "s2d3")
    check(len(v.get("path-S2", [])) == 5 and v.get("deep_member") == 2 and v.get("amount") == 331510,
          "s2d3: m%s's path, five steps; the factory output %s sat" % (v.get("deep_member"), v.get("amount")))
    check(len(v.get("sweeps", [])) >= 1, "s2d3: the host sweeps the untouched root outputs")
    return check.result("program_signet_dryrun", work)


if __name__ == "__main__":
    sys.exit(main())
