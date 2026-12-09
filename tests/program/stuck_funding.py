#!/usr/bin/env python3
"""program_stuck_funding (Slice 1.5 plan, P9; owner decision 17c; S7 runs a, b,
b2, c and d): the host's speed-up handle on fundings and its warning, on the
local test chain, every party a separate gazpacho-test process, the chain a
real Bitcoin Core regtest node behind Esplora look-alikes (regtest_kit).

    python3 -I stuck_funding.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. Every fee is 0.1 sat/vB unless a case
says otherwise. Runs e and f are elsewhere: e (below every floor, refused
alone and as a package) is program_funding_package's negative half; f (the
waiting status's N, M and colour) is the funding engine's unit test
(test_speedup_rules), the views not being wired yet.

  a (with b): the node mines nothing below 0.2 sat/vB (-blockmintxfee), so
      the funding at 0.1 sat/vB is stuck on its own: with the child's fee
      taken out of the node's count (prioritisetransaction) it stays in the
      mempool for 3 blocks; counted again, the funding and the host's child
      are mined together in the next block, the funding's txid unchanged.
  b, b2 (Auto, the default, at the floor): the funding carries the
      host's speed-up handle, its change: a P2TR output on the host's change
      chain, and no keyless anchor. A stranger cannot spend either of the
      funding's outputs (a child with a witness not made by the host's key is
      refused by the node), so nothing but the host's child can be attached.
      The host's child on the handle (--test-funding-child, as one package)
      is accepted; the same funding txid confirms; every member and the host
      go Live at burial, each member having watched that txid.
  c, d (Never, with coins that leave no change; the funding at 0.3 sat/vB):
      the funding has one output, the factory's; it has no handle, so the
      host reads the current minimum fee of its two servers, which differ
      (0.1 and 0.2 sat/vB), and warns because 0.3 is within twice the higher
      (0.2), where it would not be against the lower (0.1). The warning never
      blocks: the same funding is broadcast, confirms, and every member and
      the host go Live at burial (the members' verdict is the same as for a
      funding with change).
Every process is checked for no node-error, repair or fatal line.
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import kill_all  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
from lobby import started  # noqa: E402

check = slice1.check
TICK = ("--test-sign-tick-ms", "100")
P2A = "51024e73"
# The node mines nothing below 0.2 sat/vB (BLOCK_FLOOR, -blockmintxfee), so a funding at the
# 0.1 sat/vB floor is stuck on its own (review A of PR 156, M-1); the miner's payments to the
# host go at 1 sat/vB, so they are mined (regtest coins; the funding keeps 0.1)
BLOCK_FLOOR = 200          # sat/kvB
PAY_RATE = 1               # sat/vB
CHILD_RATE = "1000"        # sat/kvB, the host's child's own rate (--test-funding-child)
PKG = r"test-funding-child package parent=([0-9a-f]{64}) child=([0-9a-f]{64}) outcome=(\S+)"


class HostServers(slice1.ChainWorld):
    """ChainWorld whose host reads the given look-alikes, members the first."""

    def __init__(self, exe, work, name, rt, servers):
        super().__init__(exe, work, name, rt)
        self.servers = servers

    def args(self, who, role):
        a = super().args(who, role)
        i = a.index("--chain-url")
        chosen = self.servers if role == "host" else self.servers[:1]
        a[i:i + 2] = [x for s in chosen for x in s.chain_args()]
        return a


def either(txid):
    return "(?:%s|%s)" % (txid, bytes.fromhex(txid)[::-1].hex())


def to_funding(w, rt, name, coin_sat, *host_args):
    """A host paid one coin of coin_sat, with host_args, and three AUTO members, signed: (h, members, t) or None."""
    addr = w.host_address()
    if not check(addr is not None, "%s: the host's first receive address" % name):
        return None
    rt.pay(addr, coin_sat, fee_rate=PAY_RATE)
    h = w.host(*(list(host_args) + list(TICK)))
    if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
        return None
    check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % coin_sat, timeout=60) is not None,
          "%s: the host's wallet port finds its one coin of %d sat" % (name, coin_sat))
    t = slice1.Terms(w.hkey, 900)
    w.open(h, t)
    check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=20) is not None, "%s: the lobby opens" % name)
    ms = [w.member(n, "--member-signing", "auto", *TICK) for n in ("m1", "m2", "m3")]
    check(all(started(m) for m in ms), "%s: three members start" % name)
    for m in ms:
        w.join(m, t)
    if not check(slice1.state(h, t, "host", slice1.FUNDING, timeout=240), "%s: the round is signed" % name):
        return None
    return h, ms, t


def tx_in_node(rt, txid, wait=20):
    end = time.time() + wait
    while time.time() < end:
        tx = slice1.chain_tx(rt, txid)
        if tx:
            return tx
        time.sleep(0.5)
    return {}


def stranger_child(rt, ftx, vout):
    """A child spending ftx:vout with a 64-byte witness no host key made: the node's verdict."""
    value = ftx["vout"][vout]["value"]
    to = rt.cli("-rpcwallet=miner", "getnewaddress", "", "bech32m")
    raw = rt.cli("createrawtransaction", '[{"txid":"%s","vout":%d}]' % (ftx["txid"], vout),
                 '[{"%s":%.8f}]' % (to, value - 0.00000200))
    # the segwit form: marker and flag, then the one input's witness, a 64-byte "signature"
    b = bytes.fromhex(raw)
    signed = b[:4] + b"\x00\x01" + b[4:-4] + b"\x01\x40" + bytes(range(64)) + b[-4:]
    r = rt.cli("testmempoolaccept", '["%s"]' % signed.hex())
    return r[0]


def run_b(exe, work, rt, shim):
    name = "S7b Auto at the floor"
    w = HostServers(exe, work, "s7b", rt, [shim])
    amount = None
    try:
        r = to_funding(w, rt, name, slice1.FUNDED_SAT, "--test-funding-child", CHILD_RATE)
        if r is None:
            return None
        h, ms, t = r
        plan = h.wait_for(r"wallet-plan inputs=1 fee=\d+ .*\bhandle=(\S+) speed-up=(\S+)", timeout=30)
        check(plan is not None and plan.group(1) == "change" and plan.group(2) == "auto",
              "%s: the plan carries a speed-up handle, under the default setting auto (%s)"
              % (name, plan.group(0) if plan else None))
        check(not h.count(r"funding-warning"), "%s: no warning, since the funding has a handle" % name)
        p = h.wait_for(PKG, timeout=60)
        if not check(p is not None and p.group(3) == "accepted",
                     "%s: the host's child on the handle is accepted with the funding as one package" % name):
            return None
        f, c = p.group(1), p.group(2)
        ftx, ctx = tx_in_node(rt, f), tx_in_node(rt, c)
        if not check(bool(ftx) and bool(ctx), "%s: the node has the funding and the child" % name):
            return None
        outs = [o["scriptPubKey"]["hex"] for o in ftx["vout"]]
        amount = int(round(ftx["vout"][0]["value"] * 1e8))
        check(len(outs) == 2 and all(len(s) == 68 and s.startswith("5120") for s in outs) and P2A not in outs,
              "%s: two P2TR outputs, the factory's and the host's handle; no keyless anchor (%s)" % (name, outs))
        check(ftx["version"] == 2, "%s: the funding stays version 2" % name)
        check(len(ctx["vin"]) == 1 and ctx["vin"][0]["txid"] == ftx["txid"] and ctx["vin"][0]["vout"] == 1,
              "%s: the child spends the handle, output 1, only" % name)
        # b2: a stranger's child on either output is refused: neither is anyone-can-spend
        for vout in (0, 1):
            v = stranger_child(rt, ftx, vout)
            check(not v.get("allowed") and "script-verify" in v.get("reject-reason", ""),
                  "%s b2: a stranger's child on output %d is refused by the node (%s)" % (name, vout, v.get("reject-reason")))
        # a: stuck on its own, confirmed because of the host's child (review A of PR 156, M-1)
        fe, ce = rt.cli("getmempoolentry", ftx["txid"]), rt.cli("getmempoolentry", ctx["txid"])
        f_fee, f_vs = int(round(fe["fees"]["base"] * 1e8)), fe["vsize"]
        c_fee, c_vs = int(round(ce["fees"]["base"] * 1e8)), ce["vsize"]
        check(f_fee * 1000 < BLOCK_FLOOR * f_vs,
              "%s a: the funding alone pays %d sat for %d vB, below the node's block floor of %d sat/kvB"
              % (name, f_fee, f_vs, BLOCK_FLOOR))
        check((f_fee + c_fee) * 1000 >= BLOCK_FLOOR * (f_vs + c_vs),
              "%s a: with the child (%d sat, %d vB) the two pay at least the floor" % (name, c_fee, c_vs))
        # the child's fee taken out of the node's count: the funding is not mined
        rt.node.rpc("prioritisetransaction", ctx["txid"], 0, -c_fee)
        rt.mine(3)
        stuck = slice1.chain_tx(rt, f)
        check(stuck.get("confirmations", 0) == 0 and bool(rt.cli("getmempoolentry", ftx["txid"])),
              "%s a: without the child's fee the funding stays unconfirmed in the mempool for 3 blocks" % name)
        # the child's fee counted again: both are mined in the next block
        rt.node.rpc("prioritisetransaction", ctx["txid"], 0, c_fee)
        rt.mine(1)
        fm, cm = slice1.chain_tx(rt, f), slice1.chain_tx(rt, c)
        check(fm.get("confirmations", 0) == 1 and cm.get("confirmations", 0) == 1 and
              fm.get("blockhash") == cm.get("blockhash") and fm.get("txid") == ftx["txid"],
              "%s a: with the child, the same funding txid and the child confirm in the next block" % name)
        check(all(m.count(r"watch-tx txid=%s" % either(f)) for m in ms),
              "%s: every member watched this funding txid" % name)
        check(slice1.bury(rt, ms + [h], t, timeout=90), "%s: the same txid confirms; everyone goes Live" % name)
        check(slice1.chain_tx(rt, f).get("confirmations", 0) >= 3 and slice1.chain_tx(rt, c).get("confirmations", 0) >= 1,
              "%s: the funding and the host's child are mined" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
    return amount


def run_c(exe, work, rt, amount):
    name = "S7c Never, no change, two servers"
    low = rk.Shim(rt.node, name="low", host="127.0.0.1", log=os.path.join(work, "esplora-low.log"))
    high = rk.Shim(rt.node, name="high", host="localhost", log=os.path.join(work, "esplora-high.log"))
    high.set_mempool_min(0.2)
    w = HostServers(exe, work, "s7c", rt, [low, high])
    # 0.3 sat/vB: a one-in, one-out funding of 111 vB pays 34; 100 sat over the amount leaves no
    # change (16 + 330 would be needed at the least) and stays under the ceiling (333)
    coin = amount + 100
    try:
        check(abs(low.mempool_min() - 0.1) < 1e-9 and abs(high.mempool_min() - 0.2) < 1e-9,
              "%s: the two servers' minimum fees are 0.1 and 0.2 sat/vB" % name)
        r = to_funding(w, rt, name, coin, "--speed-up-output", "never", "--test-funding-rate", "300")
        if r is None:
            return
        h, ms, t = r
        plan = h.wait_for(r"wallet-plan inputs=1 fee=(\d+) .*\bhandle=(\S+) speed-up=(\S+)", timeout=30)
        check(plan is not None and plan.group(2) == "none" and plan.group(3) == "never" and int(plan.group(1)) == 100,
              "%s: the plan has no handle, under never, and pays the 100 sat left as its fee (%s)"
              % (name, plan.group(0) if plan else None))
        answers = [h.wait_for(r"chain-mempool-min server=%d result=ok sat_per_kvb=(\d+)" % i, timeout=30) for i in (0, 1)]
        check(all(answers) and sorted(int(a.group(1)) for a in answers) == [100, 200],
              "%s d: both servers answer, 100 and 200 sat/kvB" % name)
        wl = h.wait_for(r"funding-speed-up handle=none rate=(\d+) floor=(\d+) mempool-min=(\d+) servers=(\d+) warning=(\S+)",
                        timeout=30)
        check(wl is not None and wl.groups() == ("300", "100", "200", "2", "yes"),
              "%s d: the warning reads the higher answer, 200: 300 is within twice it (%s)"
              % (name, wl.group(0) if wl else None))
        warn = h.wait_for(r'funding-warning code=no_speed_up_handle blocks=36 text="(.*)"$', timeout=30)
        check(warn is not None and re.search(r"can't be sped up if it gets stuck.*within 36 blocks.*coins stay yours",
                                             warn.group(1)) is not None,
              "%s c: the preview's warning, in the owner's words" % name)
        f = slice1.funding_txid(h, t)
        ftx = tx_in_node(rt, f) if f else {}
        if not check(bool(ftx), "%s c: the warning does not block: the funding is broadcast" % name):
            return
        check(len(ftx["vout"]) == 1 and int(round(ftx["vout"][0]["value"] * 1e8)) == amount,
              "%s c: the funding's one output is the factory's, %d sat" % (name, amount))
        check(all(m.count(r"watch-tx txid=%s" % either(f)) for m in ms),
              "%s c: every member watched this funding txid" % name)
        check(slice1.bury(rt, ms + [h], t, timeout=90),
              "%s c: it confirms; every member and the host go Live, as with change" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
        low.stop()
        high.stop()


def main():
    exe, work = sys.argv[1], sys.argv[2]
    bindir = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work, extra=("-blockmintxfee=%.8f" % (BLOCK_FLOOR / 1e8),))
    try:
        amount = run_b(exe, work, rt, rt.shim)
        if check(amount is not None, "S7b gives the factory amount for run c"):
            run_c(exe, work, rt, amount)
    finally:
        rt.stop()
    return check.result("program_stuck_funding", work)


if __name__ == "__main__":
    sys.exit(main())
