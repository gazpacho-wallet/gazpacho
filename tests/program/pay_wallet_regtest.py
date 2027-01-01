#!/usr/bin/env python3
"""program_pay_wallet_regtest: the questions the stage 1 run asks of each party's own wallet (pay_wallet.py), on a node and
on real programs, before a real factory exists.

    python3 -I pay_wallet_regtest.py GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

  1. Every party's words give scripts of its own, and the address each program shows first is one of them.
  2. A host's wallet, started, killed and started again: its API shows the coin it was paid and the amount. Asked for a
     satoshi more, for another coin, or for no coin, the same question says no.
  3. Bitcoin Core spends that coin from the host's words alone, and a member's coin from the member's; from another
     party's words it cannot. The host's wallet then shows nothing.
What a member's own API answers is printed, not judged: 0 and no coin, whatever it owns (program/main.c:1455 gives a host
alone a wallet port). The run has a failing check for it. Exits 77 (skipped) without bitcoind. Test builds only."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pay_wallet as PW  # noqa: E402
from gzp_harness import Checks, kill_all  # noqa: E402
from lobby import started  # noqa: E402
from slice1 import Regtest  # noqa: E402

check = Checks()
SAT, MEMBER_SAT = 250000, 6619


def script_of(rt, addr):
    return rt.cli("-rpcwallet=miner", "getaddressinfo", addr)["scriptPubKey"]


def pay(rt, addr, sat):
    """(txid, vout) of a coin of `sat` paid to addr, mined."""
    txid, script = rt.pay(addr, sat), script_of(rt, addr)
    outs = rt.cli("getrawtransaction", txid, "1")["vout"]
    return txid, next(o["n"] for o in outs if o["scriptPubKey"]["hex"] == script)


def run(exe, work, rt):
    w = PW.World(exe, work, "run", rt)
    try:
        every = [x for who in PW.WORDS for change in (0, 1) for x in PW.scripts(who, change)]
        check(len(every) == len(set(every)), "no two parties' words give the same script")
        addr = w.host_address()
        if not check(addr is not None and script_of(rt, addr) in PW.scripts("host"), "the host's first address is one its words give"):
            return
        coin = pay(rt, addr, SAT)
        h = w.host()
        check(started(h), "the host starts")
        ok, said = PW.shows(w.ports["host"], {coin: SAT})
        check(ok, "its wallet shows %d sat and that coin (%s)" % (SAT, said))
        h.p.kill()
        h.exit_code(timeout=10)
        h = w.host()
        ok, said = PW.shows(w.ports["host"], {coin: SAT})
        check(started(h) and ok, "killed and started again, it shows them still (%s)" % (said,))
        for what, coins in (("a satoshi more", {coin: SAT + 1}), ("another coin", {(coin[0], coin[1] + 1): SAT}), ("no coin", {})):
            check(not PW.shows(w.ports["host"], coins, timeout=1)[0], "planted, %s: the same question says no" % what)

        m = w.member("m1", *PW.entropy("m1"))
        line = m.wait_for(r"first-address=(bcrt1[a-z0-9]+)", timeout=30) if check(started(m), "a member starts") else None
        if not check(line is not None and script_of(rt, line.group(1)) in PW.scripts("m1"), "its first address is one its words give"):
            return
        mine = pay(rt, line.group(1), MEMBER_SAT)
        print("MEMBER-WALLET-API today: a member that owns %d sat answers %s" % (MEMBER_SAT, PW.shows(w.ports["m1"], {mine: MEMBER_SAT}, timeout=5)[1]))
        check(not PW.spend(rt, "m2", mine, "stranger")[0], "m2's words cannot spend m1's coin")
        for who, c in (("host", coin), ("m1", mine)):
            ok, why = PW.spend(rt, who, c, "own")
            check(ok, "%s's words alone spend its coin, mined and confirmed (%s)" % (who, why))
        ok, said = PW.shows(w.ports["host"], {})
        check(ok, "and the host's wallet shows nothing any more (%s)" % (said,))
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_pay_wallet_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
