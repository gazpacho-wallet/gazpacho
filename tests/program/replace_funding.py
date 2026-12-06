#!/usr/bin/env python3
"""program_replace_funding (Slice 1.5 plan, P6d; the program half of S8):
the host's --test-replace-funding on the local test chain, every party a
separate gazpacho-test process, the chain a real Bitcoin Core regtest node
(as program_slice1, whose node and Esplora look-alike it uses).

    python3 -I replace_funding.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. The funding pays
0.1 sat/vB. The replacement pays 0.3 sat/vB (RATE): the lowest round rate
whose fee, on its own smaller size, is above the funding's fee plus the
incremental relay fee (0.1 sat/vB on Core 29.1), which a replacement must pay.

  1. A host with --test-replace-funding 300 and three AUTO members: the round
     is signed, every member acks, the funding F is queued for the chain, and
     right after it the replacement R ("test-replace-funding sent txid=R
     funding=F fee=.. vsize=.."): one input, F's input 0 (the host's coin),
     one output, at 0.3 sat/vB on its own size.
  2. The node takes R in place of F: R is in its mempool, F is not; R's fee is
     at least F's (the plan's) plus 0.1 sat/vB on R's size.
  3. Once R is buried: every member reports the creation dead (fund-report
     kind=2) and so does the host; nobody judges it Live; F never confirms.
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
RATE = 300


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


def replace_funding(exe, work, rt, name="S8 replaced by fee"):
    w = slice1.ChainWorld(exe, work, "rf", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coin_txid = rt.pay(addr, FUNDED_SAT)
        spk = rt.cli("-rpcwallet=miner", "getaddressinfo", addr)["scriptPubKey"]
        coin = rt.cli("getrawtransaction", coin_txid, "1")
        vout = [v["n"] for v in coin["vout"] if v["scriptPubKey"]["hex"] == spk]
        h = w.host("--test-replace-funding", str(RATE), *tick)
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

        # 1. The funding queued, then its replacement.
        f = slice1.funding_txid(h, t)
        r = h.wait_for(r"test-replace-funding sent txid=([0-9a-f]{64}) funding=([0-9a-f]{64}) fee=(\d+) vsize=(\d+)",
                       timeout=60)
        if not check(f is not None and r is not None and r.group(2) == f,
                     "%s: the funding is queued and right after it its replacement" % name):
            return
        rtx, rfee, rvs = r.group(1), int(r.group(3)), int(r.group(4))
        qf = h.index_of(r"broadcast-queued id=\d+ txid=%s" % f, timeout=10)
        qr = h.index_of(r"broadcast-queued id=\d+ txid=%s" % rtx, timeout=10)
        check(qf is not None and qr is not None and qf < qr, "%s: the replacement is queued after the funding" % name)
        check(rfee == (rvs * RATE + 999) // 1000, "%s: at %d sat/kvB on its own size (%d sat, %d vB)" % (name, RATE, rfee, rvs))

        # 2. The node holds the replacement, not the funding.
        end = time.time() + 30
        while time.time() < end and rtx not in rt.cli("getrawmempool"):
            time.sleep(1)
        pool = rt.cli("getrawmempool")
        check(rtx in pool and f not in pool, "%s: the node's mempool has the replacement and not the funding" % name)
        d = slice1.chain_tx(rt, rtx)
        check(len(d.get("vin", [])) == 1 and d["vin"][0]["txid"] == coin_txid and d["vin"][0]["vout"] == vout[0] and
              len(d.get("vout", [])) == 1 and d["vout"][0]["scriptPubKey"]["type"] == "witness_v1_taproot",
              "%s: it spends the funding's input (the host's coin) to one output of the host's" % name)
        pf = h.find(r"wallet-plan inputs=1 fee=(\d+)")[1]
        ffee = int(pf.group(1)) if pf else None
        check(ffee is not None and rfee >= ffee + (rvs + 9) // 10,
              "%s: its fee %d is at least the funding's %s plus 0.1 sat/vB on its size" % (name, rfee, ffee))

        # 3. Buried: dead for every member and the host; the funding never confirms.
        check(mine_until(rt, members + [h], r"fund-report scope=%s kind=2" % t.tag),
              "%s: once the replacement is buried every member and the host report the creation dead" % name)
        check(slice1.chain_tx(rt, rtx).get("confirmations", 0) >= 1 and not slice1.chain_tx(rt, f),
              "%s: the replacement is mined and the funding never is" % name)
        check(not any(has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in members + [h]),
              "%s: nobody judged it Live" % name)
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
        replace_funding(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_replace_funding", work)


if __name__ == "__main__":
    sys.exit(main())
