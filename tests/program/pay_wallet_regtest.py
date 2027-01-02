#!/usr/bin/env python3
"""program_pay_wallet_regtest: the questions the stage 1 run asks of each party's own wallet (pay_wallet.py), on a node and
on real programs, before a real factory exists.

    python3 -I pay_wallet_regtest.py GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

  1. Every party's words give scripts of its own, and the address each program shows first is one of them.
  2. A host's wallet, started, killed and started again: its API shows the coin it was paid and the amount. Asked for a
     satoshi more, for another coin, or for no coin, the same question says no.
  3. A member told by its own API never to lock itself keeps that after a kill and a start, and stays open with every idle
     time 300 times shorter; one that is not told locks itself, and the run's steps say so by name (pay_steps.py).
  4. Bitcoin Core spends that coin from the host's words alone, and a member's coin from the member's; from another
     party's words it cannot. The host's wallet then shows nothing.
A member's own API: asked as the run asks it, the same question says no, since no round has opened the wallet here (today it
answers 0 and no coin whatever it owns; with branch member-wallet-shown, not_open), and POST /wallet/address is refused by
name, with no index taken. The run's own check for it fails until that branch is in. Exits 77 (skipped) without bitcoind. Test builds only."""
import os
import sys
import time
from types import SimpleNamespace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pay_steps as P  # noqa: E402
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


def idle_lock(w, m):
    check(PW.lock_after(w.ports["m1"]) == 900, "a member's wallet locks itself after 900 s, its API says")
    ok, said = PW.no_idle_lock(w.ports["m1"])
    check(ok, "told never to, it takes it (%s)" % (said,))
    m.p.kill()
    m.exit_code(timeout=10)
    ms = {n: w.member(n, "--test-idle-lock-div", "300", *PW.entropy(n)) for n in ("m1", "m2")}
    check(all(started(p) for p in ms.values()) and PW.lock_after(w.ports["m1"]) is None, "killed and started again, it still never locks itself")
    check(ms["m2"].wait_for(r"idle-lock dropped how=idle", timeout=60) is not None, "m2, never told, locks itself")
    time.sleep(6)                                   # twice what the 900 s are here
    bad = []
    f = SimpleNamespace(gone=set(), parties=lambda: [SimpleNamespace(name=n, proc=p) for n, p in ms.items()], check=lambda _, what: bad.append(what))
    P.Steps.unlocked(f, "a step")
    check(len(bad) == 1 and "m2's wallet is locked (idle)" in bad[0] and "m1" not in bad[0], "the run's steps say that m2 did, and m1 did not (%s)" % bad)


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
        ok, said = PW.shows(w.ports["m1"], {mine: MEMBER_SAT}, timeout=5, member=True)
        check(not ok and not PW.shows(w.ports["m1"], {}, timeout=1, member=True)[0],
              "MEMBER-WALLET-API a member with no round owns %d sat; its API is taken neither for that nor for nothing (%s)" % (MEMBER_SAT, said))
        got = PW.Api(w.ports["m1"]).address()
        check(got == (501, "not_in_this_release") and not m.count(r"payout-index-take|wallet-address"),
              "its POST /wallet/address is refused by name, no index taken (%s)" % (got,))
        check(not PW.spend(rt, "m2", mine, "stranger")[0], "m2's words cannot spend m1's coin")
        for who, c in (("host", coin), ("m1", mine)):
            ok, why = PW.spend(rt, who, c, "own")
            check(ok, "%s's words alone spend its coin, mined and confirmed (%s)" % (who, why))
        ok, said = PW.shows(w.ports["host"], {})
        check(ok, "and the host's wallet shows nothing any more (%s)" % (said,))
        idle_lock(w, m)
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
