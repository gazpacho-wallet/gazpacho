#!/usr/bin/env python3
"""program_slice15 (docs/SLICE-1.5-PLAN.md, P7): the Slice 1.5 paths on the
local test chain, every party a separate gazpacho-test process, the chain a
real Bitcoin Core regtest node behind Esplora look-alikes (regtest_kit).

    python3 -I slice15.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

The cases that need no program switch are here now; the others (S1 to S12,
R1 to R8) join as their pieces (P1 to P6, P9) reach the integration branch.
Every fee is 0.1 sat/vB. Exits 77 (skipped) without bitcoind.

  S13 (plan 2.13, C11): one of a member's two chain servers hides the
      funding. The host and two members read an honest look-alike; m1 reads
      that one (operator honest) and a second (operator hider, on another
      host spelling). The funding is hidden on the hider as soon as the host
      broadcasts it: status unconfirmed, bytes 404, its outputs absent.
      1. Six blocks are mined: the host, m2 and m3 go Live; m1 does not go
         Live on the honest server's word alone.
      2. The hiding stops but the hider's tip is frozen below the funding's
         block: m1 still does not go Live.
      3. The tip is unfrozen: m1 goes Live at burial as both servers see it.
      Nobody judges the factory abandoned, dead or late. (The clock half of
      step 2, the deadline estimate advancing with real time while the tip
      is frozen, needs about 15 minutes of real time and is not run here.)
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import kill_all  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
from lobby import started  # noqa: E402

check = slice1.check


class TwoServerWorld(slice1.ChainWorld):
    """ChainWorld where chosen members read a second look-alike too."""

    def __init__(self, exe, work, name, rt, honest, extra_servers):
        super().__init__(exe, work, name, rt)
        self.honest, self.extra_servers = honest, extra_servers

    def args(self, who, role):
        a = super().args(who, role)
        i = a.index("--chain-url")
        servers = self.honest.chain_args()
        for s in self.extra_servers.get(who, ()):
            servers += s.chain_args()
        a[i:i + 2] = servers
        return a


def mine_watch(rt, n, procs, t, pause=2):
    """n blocks, one every `pause` seconds; returns the processes Live by then."""
    for _ in range(n):
        rt.mine(1)
        time.sleep(pause)
    return [p for p in procs if slice1.live(p, t)]


def s13(exe, work, rt):
    name = "S13"
    honest = rk.Shim(rt.node, name="honest", host="127.0.0.1", log=os.path.join(work, "esplora-honest.log"))
    hider = rk.Shim(rt.node, name="hider", host="localhost", log=os.path.join(work, "esplora-hider.log"))
    w = TwoServerWorld(exe, work, "s13", rt, honest, {"m1": [hider]})
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % slice1.FUNDED_SAT, timeout=60) is not None,
              "%s: the host's wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: three members start (m1 on two servers)" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        check(slice1.state(h, t, "host", slice1.FUNDING, timeout=240), "%s: the round is signed" % name)
        txid = slice1.funding_txid(h, t)
        if not check(txid is not None, "%s: the host broadcasts the funding" % name):
            return
        tx = {}
        for _ in range(40):
            tx = slice1.chain_tx(rt, txid)
            if tx:
                break
            time.sleep(0.5)
        if not check(bool(tx), "%s: the funding is in the node's mempool" % name):
            return
        ftx = tx["txid"]
        hider.hide(ftx)
        before = rt.node.tip()
        check(hider.get_json("/tx/%s/status" % ftx) == {"confirmed": False} and hider.get("/tx/%s/hex" % ftx)[0] == 404,
              "%s: the hider hides the funding (status unconfirmed, bytes 404)" % name)
        others = [h, ms["m2"], ms["m3"]]
        # 1. hidden: everyone else goes Live; m1 does not
        end = time.time() + 90
        while time.time() < end and not all(slice1.live(p, t) for p in others):
            rt.mine(1)
            time.sleep(2)
        check(all(slice1.live(p, t) for p in others), "%s 1: the host, m2 and m3 go Live" % name)
        mine_watch(rt, 3, [], t)
        st = honest.get_json("/tx/%s/status" % ftx)
        check(st.get("confirmed") and rt.node.tip() - st["block_height"] + 1 >= 6,
              "%s 1: the funding is %d deep on the honest server" % (name, rt.node.tip() - st.get("block_height", 0) + 1))
        check(not slice1.live(ms["m1"], t), "%s 1: m1 does not go Live on the other server's word" % name)
        # 2. not hidden, but the hider's tip frozen below the funding's block
        hider.freeze(before)
        hider.unhide(ftx)
        check(hider.get_json("/tx/%s/status" % ftx) == {"confirmed": False}
              and int(hider.get("/blocks/tip/height")[1]) == before,
              "%s 2: the hider shows the funding again, its tip frozen at %d" % (name, before))
        mine_watch(rt, 4, [], t)
        check(not slice1.live(ms["m1"], t), "%s 2: with the hider's tip frozen, m1 still does not go Live" % name)
        # 3. caught up: m1 goes Live at burial as both see it
        hider.unfreeze()
        check(slice1.bury(rt, [ms["m1"]], t, timeout=90), "%s 3: the hider caught up, m1 goes Live" % name)
        everyone = [h] + list(ms.values())
        check(not any(slice1.has(p, r"fund-report scope=%s kind=[234]" % t.tag) for p in everyone),
              "%s: nobody judged the factory abandoned, dead or late" % name)
        check(not any(slice1.has(p, r"fatal|repair") for p in everyone), "%s: no fatal or repair line" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
        honest.stop()
        hider.stop()


def main():
    exe, work = sys.argv[1], sys.argv[2]
    bindir = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        s13(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_slice15", work)


if __name__ == "__main__":
    sys.exit(main())
