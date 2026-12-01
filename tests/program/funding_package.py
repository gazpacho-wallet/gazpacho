#!/usr/bin/env python3
"""program_funding_package (Slice 1.5 plan, P6c; the program half of S7,
runs a and e): the host's --test-funding-rate and --test-funding-child on the
local test chain, every party a separate gazpacho-test process, the chain a
real Bitcoin Core regtest node (as program_slice1, whose node and Esplora
look-alike it uses, here with its package endpoint: GZ_ESPLORA_PACKAGE).

    python3 -I funding_package.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. The node's relay
floor is 0.1 sat/vB (Core 29.1), the terms' too. The rates here are chosen to
show one thing each: the negative half's funding at 0.05 sat/vB (below the
floor) with a child at 1 sat/vB, so that the package as a whole pays well
above the floor and a refusal can only be the parent's own rate; the
positive half's funding at the floor and its child at 0.2 sat/vB.

  1. Negative half. A host with --test-funding-rate 50 --test-funding-child
     1000 and three AUTO members: the funding F is planned at 50 sat/kvB (the
     engine asked 100). Sent first with its child C as one package: refused
     (the server's reason recorded); then alone: refused (its reason
     recorded). The node has neither. Past the members' deadline every member
     reports the creation abandoned (kind=3); nobody judges it Live.
  2. Positive half. A host with --test-funding-child 200 and three AUTO
     members: F at the engine's rate (the floor), sent with its child as one
     package: accepted. The node has both; C spends only F's change (output
     1), whole, back to the change's own script. Once F is buried every
     member and the host report the factory Live (kind=1): F is the funding
     each member watched.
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


def lobby_to_funding(w, rt, name, *host_args):
    """A paid host with `host_args` and three AUTO members, the round signed: (host, members, terms) or None."""
    tick = ("--test-sign-tick-ms", "100")
    addr = w.host_address()
    if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
        return None
    rt.pay(addr, FUNDED_SAT)
    h = w.host(*(list(host_args) + list(tick)))
    if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
        return None
    check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
          "%s: its wallet port finds its one coin" % name)
    t = slice1.Terms(w.hkey, 900)
    w.open(h, t)
    check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
    ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")}
    check(all(started(m) for m in ms.values()), "%s: three members start" % name)
    for n in ms:
        w.join(ms[n], t)
    if not check(state(h, t, "host", FUNDING, timeout=240), "%s: the round is signed: the host reaches Funding" % name):
        return None
    return h, list(ms.values()), t


PKG = (r"test-funding-child package parent=([0-9a-f]{64}) child=([0-9a-f]{64}) outcome=(\S+) result=\S+ "
       r"parent-result=\S+ child-result=\S+ status=\S+ reason=(.*) parent-reason=(.*) child-reason=(.*)$")


def negative(exe, work, rt, name="S7e below the floor"):
    w = slice1.ChainWorld(exe, work, "fpn", rt)
    try:
        r = lobby_to_funding(w, rt, name, "--test-funding-rate", "50", "--test-funding-child", "1000")
        if r is None:
            return
        h, members, t = r
        check(h.wait_for(r"test-funding-rate plan feerate=50 asked=100", timeout=10) is not None,
              "%s: the funding is planned at 50 sat/kvB where the engine asked 100" % name)
        p = h.wait_for(PKG, timeout=60)
        if not check(p is not None, "%s: the funding is sent with its child as one package" % name):
            return
        f, c = p.group(1), p.group(2)
        check(p.group(3) == "refused", "%s: the package is refused: %s / parent: %s / child: %s"
              % (name, p.group(4), p.group(5), p.group(6)))
        a = h.wait_for(r"chain-broadcast-result txid=%s outcome=(\S+) reason=(.*)$" % either(f), timeout=60)
        check(a is not None and a.group(1) == "refused",
              "%s: then alone, refused too: %s" % (name, a.group(2) if a else None))
        time.sleep(2)
        pool = rt.cli("getrawmempool")
        check(f not in pool and c not in pool and not slice1.chain_tx(rt, f), "%s: the node has neither" % name)
        rt.mine(36)
        check(mine_until(rt, members, r"fund-report scope=%s kind=3" % t.tag, timeout=60),
              "%s: past the deadline every member reports the creation abandoned" % name)
        check(not slice1.chain_tx(rt, f) and not any(has(q, r"fund-report scope=%s kind=1" % t.tag) for q in members + [h]),
              "%s: the funding never confirmed and nobody judged it Live" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def positive(exe, work, rt, name="S7a a child on the change"):
    w = slice1.ChainWorld(exe, work, "fpp", rt)
    try:
        r = lobby_to_funding(w, rt, name, "--test-funding-child", "200")
        if r is None:
            return
        h, members, t = r
        p = h.wait_for(PKG, timeout=60)
        if not check(p is not None and p.group(3) == "accepted",
                     "%s: the funding and its child are accepted as one package (%s)" % (name, p.group(0) if p else None)):
            return
        f, c = p.group(1), p.group(2)
        check(not has(h, r"test-funding-rate"), "%s: the funding is at the engine's rate" % name)
        ftx, ctx = slice1.chain_tx(rt, f), slice1.chain_tx(rt, c)
        check(bool(ftx) and bool(ctx), "%s: the node has both" % name)
        if ftx and ctx:
            check(len(ctx["vin"]) == 1 and ctx["vin"][0]["txid"] == f and ctx["vin"][0]["vout"] == 1 and
                  len(ctx["vout"]) == 1 and
                  ctx["vout"][0]["scriptPubKey"]["hex"] == ftx["vout"][1]["scriptPubKey"]["hex"],
                  "%s: the child spends only the funding's change, back to the change's script" % name)
        check(all(has(m, r"watch-tx txid=%s" % either(f)) for m in members),
              "%s: the funding is the one every member watches" % name)
        check(mine_until(rt, members + [h], r"fund-report scope=%s kind=1" % t.tag),
              "%s: once it is buried every member and the host report the factory Live" % name)
        check(slice1.chain_tx(rt, f).get("confirmations", 0) >= 3 and slice1.chain_tx(rt, c).get("confirmations", 0) >= 1,
              "%s: the funding and the child are mined" % name)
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
    os.environ["GZ_ESPLORA_PACKAGE"] = "1"   # the look-alike answers POST /txs/package
    rt = slice1.Regtest(bindir, work)
    try:
        negative(exe, work, rt)
        positive(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_funding_package", work)


if __name__ == "__main__":
    sys.exit(main())
