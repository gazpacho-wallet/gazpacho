#!/usr/bin/env python3
"""program_run_clock_regtest: the helper that moves the run's clock (regtest_kit.py,
RunClock) with real blocks, over programs that follow a real chain.

    python3 -I run_clock_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR

  1. A host and a member, each reading its own chain server over one regtest
     node: 20 blocks mined through the helper, each seen by both programs before
     the clock moves on, and the last one before mine() returns.
  2. The member started again locked, by the helper, with its watcher: it follows
     the clock and the chain, and one unlocked start later its node does.
  3. The host's chain server stands still, so the host sees no more blocks: the
     clock does not move past the first block it misses. With the server back,
     the run goes on.

Exits 77 (skipped) without bitcoind (GZ_BITCOIN_BIN). Standard library only."""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import regtest_kit as K  # noqa: E402
from gzp_harness import Checks, kill_all  # noqa: E402

check = Checks()


def clocks(proc):
    return proc.count(r"test-clock ahead=\d+ ok=1$")


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bins = K.core_bins()
    if not bins:
        print("skipped: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(os.path.join(work, "keystore"))
    os.makedirs(logs)
    node, shims, clock = None, [], None
    try:
        node = K.Node(sorted(bins.items())[-1][1], work, "n0", floor=0.1)
        net = K.Net([node])
        net.mine(101)
        shims = [K.Shim(node, "host-server"), K.Shim(node, "member-server")]
        clock = K.RunClock(net)

        def start(name, shim, extra):
            return clock.start(name, [exe, "--data-dir", os.path.join(work, name), "--role", name, "--test-regtest", "--no-interface",
                                      "--chain-poll-ms", "100"] + shim.chain_args() + extra, logs)
        host = start("host", shims[0], ["--listen", "127.0.0.1:0"])
        key, port = host.wait_for(r"host key=([0-9a-f]{66})"), host.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not check(key is not None and port is not None, "the host starts on regtest"):
            return 1
        member = start("member", shims[1], ["--connect", "%s@127.0.0.1:%s" % (key.group(1), port.group(1)), "--reconnect-ms", "100",
                                            "--test-key-store", os.path.join(work, "keystore")])
        check(len(clock.mine(20)) == 20 and clock.ahead == 20 * clock.BLOCK_S, "20 blocks, the clock 300 s on for each")
        check(node.tip() == 121 and clock.seen(host) == clock.seen(member) == 121, "both programs saw the last one (%s, %s)"
              % (clock.seen(host), clock.seen(member)))
        check(all(p.find(r"chain-tip height=%d$" % h)[1] for p in (host, member) for h in range(103, 122)),
              "and every one before it")

        member = clock.restart(member, ["--test-stay-locked"])
        check(member.wait_for(r"lwatch state=\w+ reason=\S+ ") is not None, "the member starts locked")
        clock.mine(3)
        check(clocks(member) == 3 and clock.seen(member) == 124 and member.count(r"ready incarnation=") == 0,
              "locked, the member follows the clock and the chain")
        member = clock.restart(member)
        clock.mine(2)
        check(clocks(member) == 2 and clock.seen(member) == 126 and member.count(r"ready incarnation=") == 1, "and unlocked again")

        shims[0].freeze()
        clock.SEEN_S = 5
        ahead, moved = clock.ahead, clocks(host)
        why = ""
        try:
            clock.mine(5)
        except RuntimeError as e:
            why = str(e)
        check("host saw the tip 126, the node's is 127" in why and clock.ahead == ahead + clock.BLOCK_S and clocks(host) == moved + 1,
              "a host that sees no more blocks: the clock stops at the first it misses (%s)" % why)
        shims[0].unfreeze()
        clock.SEEN_S = 60
        clock.mine(2)
        check(node.tip() == 129 and clock.seen(host) == 129, "its server back, the run goes on")
    finally:
        kill_all(clock.procs if clock else [])
        for s in shims:
            s.stop()
        if node:
            node.stop()
    return check.result("run clock on regtest", logs)


if __name__ == "__main__":
    sys.exit(main())
