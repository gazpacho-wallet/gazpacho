#!/usr/bin/env python3
"""program_fund_late (Slice 1.5 plan, P6b; the program half of S6, run A):
the host's --test-fund-after-blocks on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I fund_late.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee is 0.1 sat/vB.

  1. A host with --test-fund-after-blocks 40 and three AUTO members: the round
     is signed, every member acks, and the switch holds the signed funding F
     at the tip T it is broadcast at ("test-fund-late held txid=F tip=T
     until=T+40"): F is not queued for the chain and the node does not have it.
  2. Past the members' funding deadline (the tip at the ack + 36): every
     member reports the creation abandoned (fund-report kind=3); the host's
     engine abandons too, and its spend-back is held ("held-spend-back ...
     funding=F"): no input of F is spent.
  3. One block below T+40, F is still held; at T+40 the switch sends it
     ("test-fund-late sent txid=F tip=T+40") and the node has it.
  4. F confirms with at least 3 blocks; every member's chain view sees it
     buried and the host reports it funded late (kind=4); nobody reports it
     dead. Each member's verdict at the late burial (C11's late branch) is
     written out as a note: it is S6's question, not the switch's.
Every process is checked for no node-error, repair or fatal line.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, kill_all  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = Checks()
lobby.check = check
slice1.check = check
FUNDING = slice1.FUNDING
FUNDED_SAT = slice1.FUNDED_SAT
LATE = 40


def has(p, pattern):
    return p.count(pattern) > 0


def mine_until(rt, procs, pattern, timeout=90):
    """A block every two seconds until every process shows `pattern`, or the time is up."""
    end = time.time() + timeout
    while time.time() < end:
        if all(has(p, pattern) for p in procs):
            return True
        rt.mine(1)
        time.sleep(2)
    return all(has(p, pattern) for p in procs)


def either(txid):
    """A txid as a regex, in either byte order (the program writes both kinds)."""
    return "(?:%s|%s)" % (txid, bytes.fromhex(txid)[::-1].hex())


def tip(rt):
    return int(rt.cli("getblockcount"))


def fund_late(exe, work, rt, name="S6 funded late"):
    w = slice1.ChainWorld(exe, work, "fl", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coin_txid = rt.pay(addr, FUNDED_SAT)
        spk = rt.cli("-rpcwallet=miner", "getaddressinfo", addr)["scriptPubKey"]
        coin = rt.cli("getrawtransaction", coin_txid, "1")
        vout = [v["n"] for v in coin["vout"] if v["scriptPubKey"]["hex"] == spk]
        h = w.host("--test-fund-after-blocks", str(LATE), *tick)
        if not check(started(h) and w.hkey is not None and len(vout) == 1, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: its wallet port finds its one coin" % name)
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ms:
            w.join(ms[n], t)
        check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name)
        members = list(ms.values())

        # 1. Held at the tip it was broadcast at.
        m = h.wait_for(r"test-fund-late held txid=([0-9a-f]{64}) tip=(\d+) until=(\d+)", timeout=60)
        if not check(m is not None, "%s: the switch holds the signed funding" % name):
            return
        f, at, until = m.group(1), int(m.group(2)), int(m.group(3))
        check(until == at + LATE and at <= tip(rt), "%s: it goes out %d blocks later (held at %d, until %d)"
              % (name, LATE, at, until))
        check(not has(h, r"broadcast-queued id=\d+ txid=%s" % f), "%s: the funding is not queued for the chain" % name)
        time.sleep(3)
        check(not slice1.chain_tx(rt, f), "%s: the node does not have the funding" % name)

        # 2. Past the members' deadline: abandoned; the host's spend-back held.
        # A block at a time near the deadline, so that every chain view sees each tip and none
        # passes T+40 before the test means it to (a chain worker may skip tips mined at once).
        rt.mine(at + 30 - tip(rt))
        end = time.time() + 90
        while time.time() < end and tip(rt) < until - 1 and \
                not all(has(p, r"fund-report scope=%s kind=3" % t.tag) for p in members):
            rt.mine(1)
            time.sleep(1.5)
        # At most one block below the release tip: the members' views may still be catching up.
        check(all(p.wait_for(r"fund-report scope=%s kind=3" % t.tag, timeout=30) is not None for p in members),
              "%s: past the deadline every member reports the creation abandoned (tip %d)" % (name, tip(rt)))
        check(h.wait_for(r"test-fund-late held-spend-back txid=[0-9a-f]{64} funding=%s" % f, timeout=60) is not None,
              "%s: the host's own spend-back of the funding's input is held" % name)
        out = rt.esplora("/tx/%s/outspend/%d" % (coin_txid, vout[0]))
        check('"spent":false' in out.replace(" ", ""), "%s: the funding's input is still unspent" % name)

        # 3. Not one block early; sent at T+40.
        if tip(rt) < until - 1:
            rt.mine(until - 1 - tip(rt))
        time.sleep(4)
        check(tip(rt) == until - 1 and not has(h, r"test-fund-late sent") and not slice1.chain_tx(rt, f),
              "%s: one block before, the funding is still held (tip %d)" % (name, tip(rt)))
        rt.mine(1)
        s = h.wait_for(r"test-fund-late sent txid=%s tip=(\d+) until=%d" % (f, until), timeout=30)
        check(s is not None and int(s.group(1)) == until, "%s: at %d the switch sends it" % (name, until))
        check(h.wait_for(r"broadcast-queued id=\d+ txid=%s" % f, timeout=10) is not None,
              "%s: queued for the chain as a broadcast would be" % name)
        end = time.time() + 20
        while time.time() < end and not slice1.chain_tx(rt, f):
            time.sleep(1)
        check(bool(slice1.chain_tx(rt, f)), "%s: the node has the funding" % name)

        # 4. Buried late: every member's chain view sees the funding buried; the host's engine reports
        # it funded late. A member judges a late burial by C11's late branch (Live only with the whole
        # signed tree held, safety-rule.md C11): which verdict it reaches is S6's question (P7), not
        # the switch's, so it is written out, not checked here.
        conf = r"chain-tx-confirmed txid=%s conf=([3-9]|\d\d+) " % either(f)
        check(mine_until(rt, members, conf), "%s: every member's chain view sees the funding buried" % name)
        for n, p in ms.items():
            print("note %s: %s's verdicts after the late burial (fund-report kinds): %s" % (name, n, [
                k for k in ("1", "3", "4") if has(p, r"fund-report scope=%s kind=%s\b" % (t.tag, k))]))
        check(h.wait_for(r"fund-report scope=%s kind=4" % t.tag, timeout=60) is not None,
              "%s: the host's engine reports it funded late" % name)
        check(slice1.chain_tx(rt, f).get("confirmations", 0) >= 3, "%s: the funding has 3 confirmations" % name)
        check(not any(has(p, r"fund-report scope=%s kind=2" % t.tag) for p in members + [h]),
              "%s: nobody judged it dead" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = sys.argv[1], sys.argv[2]
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        fund_late(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_fund_late", work)


if __name__ == "__main__":
    sys.exit(main())
