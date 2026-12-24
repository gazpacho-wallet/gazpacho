#!/usr/bin/env python3
"""program_diag_chain_reorg: chain.reorg and chain.tip on a real reorganisation
(spec/diagnostics.md B17), on a Bitcoin Core regtest node of the test's own.

A host with the mode on watches the chain through tools/esplora-regtest.py.
Two blocks are mined; then the tip is invalidated and a longer branch of two
blocks mined in its place. In the host's trace:

  1. exactly one chain.reorg: from the old tip (its height and hash) to the
     first tip the host was told after it (as the host logged it, and the
     node's block at that height now), one block deep;
  2. chain.tip: one for each tip the host logged, in order, each with the
     node's hash for that height at the time (the old tip's included), all
     with state ok;
  3. chain.reorg and every chain.tip are roots.

    python3 -I diag_chain_reorg.py GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]
Exits 77 (skipped) without bitcoind."""
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import regtest_kit  # noqa: E402
from gzp_harness import Checks, Proc, kill_all, unlock_args  # noqa: E402


def diag_dump(exe, folder):
    with open(os.path.join(folder, "identity")) as f:
        role, network = f.read().split()
    net = ["--test-regtest"] if network == "regtest" else ["--network", network]
    r = subprocess.run(unlock_args([exe, "--data-dir", folder, "--role", role] + net +
                                   ["--no-chain", "--test-diag-dump"]), capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        print(r.stderr[-2000:])
    return r.returncode, [json.loads(l[len("diag-entry "):]) for l in r.stdout.splitlines()
                          if l.startswith("diag-entry ")]


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    check = Checks()
    node = regtest_kit.Node(bindir, work, "bitcoind", listen=False)
    shim = h = None
    seen = {}  # height -> hash, as the node had it when the host logged that tip
    try:
        shim = regtest_kit.Shim(node, log=os.path.join(work, "esplora.log"))
        net = regtest_kit.Net([node])
        net.mine(5)
        d = os.path.join(work, "host")
        os.makedirs(d, mode=0o700)
        h = Proc("host", [exe, "--data-dir", d, "--role", "host", "--name", "host", "--no-interface",
                          "--test-regtest", "--chain-url", shim.url, "--chain-poll-ms", "250", "--test-engines", "0",
                          "--listen", "127.0.0.1:0", "--diagnostics=on"], logs, stdin=True)
        check(h.wait_for(r" ready incarnation=", timeout=60) is not None, "the host is up on regtest, the mode on")
        start = node.tip()
        seen[start] = node.rpc("getblockhash", start)
        for _ in range(2):
            mk = h.mark()
            net.mine(1)
            t = node.tip()
            check(h.wait_for(r"chain-tip height=%d\b" % t, timeout=30, start=mk) is not None, "the host sees %d" % t)
            seen[t] = node.rpc("getblockhash", t)
        old_h = node.tip()
        old_hash = seen[old_h]
        mk = h.mark()
        _, _, new = net.reorg(1)
        new_tip = node.tip()
        check(len(new) == 2 and new_tip == old_h + 1, "the node is on a new branch, one block longer")
        check(h.wait_for(r"chain-reorg from=%d gone=1" % old_h, timeout=30, start=mk) is not None,
              "the host is told block %d left the best chain" % old_h)
        check(h.wait_for(r"chain-tip height=%d\b" % new_tip, timeout=30, start=mk) is not None,
              "the host sees the new tip %d" % new_tip)
        for hh in (old_h, new_tip):
            seen[(hh, "new")] = node.rpc("getblockhash", hh)
        time.sleep(0.5)
        h.p.send_signal(signal.SIGTERM)
        check(h.exit_code(30) == 0, "the host stops cleanly")
    finally:
        kill_all([h] if h else [])
        if shim:
            shim.stop()
        node.stop()
    code, entries = diag_dump(exe, os.path.join(work, "host"))
    check(code == 0 and entries, "the trace reads back (%d entries)" % len(entries))

    # The tips the host logged, in order, with the hash of the branch it was on.
    told = [int(x) for x in re.findall(r"chain-tip(?: told)? height=(\d+)", "\n".join(h.lines))]
    after = [int(x) for x in re.findall(r"chain-tip height=(\d+)", "\n".join(h.lines[mk:]))]
    first_after = after[0] if after else None

    # 1. one chain.reorg
    ro = [(e["from_height"], e["from_hash"], e["to_height"], e["to_hash"], e["depth"])
          for e in entries if e["type"] == "chain.reorg"]
    want = [(old_h, old_hash, first_after, seen.get((first_after, "new")), 1)]
    check(first_after is not None and ro == want, "1: one chain.reorg, old tip to the first new one (%s; want %s)"
          % (ro, want))

    # 2. chain.tip for each tip logged, in order, with its branch's hash
    tips = [(e["height"], e.get("hash"), e["state"]) for e in entries if e["type"] == "chain.tip"]
    exp = []
    n_before = len(told) - len(after)
    for i, t in enumerate(told):
        hsh = seen.get(t) if i < n_before else seen.get((t, "new"))
        exp.append((t, hsh, "ok"))
    check(tips == exp and len(exp) >= 4, "2: chain.tip, one per tip, in order, each its branch's hash (%s; want %s)"
          % (tips, exp))

    # 3. roots
    check(all("cause" not in e for e in entries if e["type"] in ("chain.tip", "chain.reorg")),
          "3: chain.reorg and chain.tip are roots")
    return check.result("program_diag_chain_reorg", logs)


if __name__ == "__main__":
    sys.exit(main())
