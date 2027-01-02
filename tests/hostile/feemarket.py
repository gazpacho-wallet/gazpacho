#!/usr/bin/env python3
"""The regtest fee-market driver (THREAT-MODEL-2 section 5.3; HH-12, HH-2c, HH-4,
EXP-5, EXP-6). REGTEST ONLY; every amount is from regtest.

Built on tentative owner decisions (2026-12-07); to be compared with the owner's
final answers.

A claim, a payout or a penalty that only ever meets an empty mempool proves
little: on regtest everything at 0.1 sat/vB confirms in the next block. This
driver makes the regtest market expensive on a schedule, with its own wallet,
so the hostile cases see their transactions wait, climb and miss deadlines
under real high-fee conditions:

    schedule   steps of BLOCKS@RATE, e.g. "72@20,6@5,12@1": 72 blocks (12 hours
               of mainnet time) in which no transaction paying under 20 sat/vB
               is mined, then 6 blocks at 5 sat/vB, then 12 at 1 sat/vB.
               "12h@20" is accepted for 72@20 (6 blocks an hour).
    compressed blocks
               the node runs with a small -blockmaxweight (default 40,000 WU,
               8,000 vB of transactions a block; NODE_ARGS), so the driver fills each
               block with a few dozen transactions instead of thousands.

How a block is made full at a rate r: before each block the driver tops up the
mempool with its own transactions: "big" ones (one coin in, BIG_OUTPUTS outputs
of 330 sat to P2WSH(OP_TRUE) and its change, about 1,000 vB, paying r + 0.1
sat/vB) until their unconfirmed total is at least one block, and "small" ones
(one keyless-anchor (P2A) coin in, one 0-sat OP_RETURN out, the whole coin as
fee: exactly 65 vB, the smallest standard transaction, each coin prepared for
its step's rate so it pays r and less than 1/65 sat/vB more) until those of
this step's rate cover a big one and two more. Bitcoin Core's block template
fills the block by feerate: the big ones first, then everything paying r or
more, the small ones last among those; the gap left is smaller than 65 vB, so
no standard transaction paying under r fits, a lone anchor spend included.
The driver mines the block itself (generatetoaddress to its own address) and
reports it: its vsize, the lowest feerate of its own transactions in it, the
other transactions it holds and their feerates.

A step down takes effect once the backlog of the higher step has cleared: the
driver tops up only to the target, counting what is still waiting (big ones of
any step, small ones of this step's rate), so the lowest feerate in a block is
never below the step's rate. drain() mines until none of its transactions is
left. The small fillers' coins are keyless, so another party on the same
regtest node could spend them; the cases give the driver its own node.

Guards: the driver refuses a node whose chain is not regtest (every call
checks getblockchaininfo first), a rate below the node's relay floor, and a
node whose blocks are not compressed (its first block larger than the stated
capacity plus one small filler fails the run).

As a module (the hostile cases):
    fm = FeeMarket(node)                     # regtest_kit.Node, or Attached
    fm.prepare("72@20")                      # coins for the whole schedule
    for report in fm.run("72@20", before_block=case.broadcast):
        ...                                  # one report per mined block
As a program:
    feemarket.py selftest BITCOIN_BIN_DIR WORK_DIR
    feemarket.py drive --datadir DIR --rpcport PORT --schedule 72@20

The selftest (ctest hostile_feemarket) starts its own regtest bitcoind with
compressed blocks and asserts the market's outcome exactly: a probe paying
below the rate is never mined during the step, a probe above it is mined in
the step's first block, every block of every step is full and holds nothing
paying under that step's rate (probes below it, a 65-vB anchor spend among
them, held out of both steps), and the low probe of the first step confirms
within the first two blocks of the cheap step that follows. Exit 77 (skipped)
without a bitcoind.
"""
import base64
import http.client
import json
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

BLOCK_WEIGHT = 40000                    # WU: a compressed block, 8,000 vB of transactions
RESERVED_WEIGHT = 8000                  # WU kept for the coinbase (-blockreservedweight, Core 29's default)
NODE_ARGS = ("-blockmaxweight=%d" % BLOCK_WEIGHT, "-blockreservedweight=%d" % RESERVED_WEIGHT)
BIG_OUTPUTS = 22                        # 22 x 43 bytes of P2WSH outputs: about 1,000 vB a big filler
P2WSH_TRUE = "0020" + "4ae81572f06e1b88fd5ced7a1a000945432e83e1551e6f721ee9c00b8cc33260"   # sha256(OP_TRUE)
NULL_OUT = "6a03677a70"                 # OP_RETURN "gzp": the small filler's only output, 0 sat
P2A = "51024e73"                        # the keyless anchor: the small filler's coin (no signature)
PREMIUM = 0.1                           # sat/vB a big filler pays above the step's rate, so the small fill last
DUST = 330
P2WPKH_IN_VB = 68                       # one P2WPKH input, witness at most 72-byte signature
BLOCKS_PER_HOUR = 6


class MarketError(RuntimeError):
    pass


def parse_schedule(text):
    """'72@20,6@5' or '12h@20' -> [(blocks, rate sat/vB)]."""
    out = []
    for part in text.split(","):
        m = re.fullmatch(r"\s*(\d+)(h?)@(\d+(?:\.\d+)?)\s*", part)
        if not m:
            raise MarketError("bad schedule step %r (BLOCKS@RATE or HOURSh@RATE)" % part)
        blocks = int(m.group(1)) * (BLOCKS_PER_HOUR if m.group(2) else 1)
        rate = float(m.group(3))
        if blocks <= 0 or rate <= 0:
            raise MarketError("a schedule step needs blocks > 0 and a rate > 0: %r" % part)
        out.append((blocks, rate))
    return out


def varint(n):
    if n < 0xfd:
        return bytes([n])
    if n <= 0xffff:
        return b"\xfd" + n.to_bytes(2, "little")
    return b"\xfe" + n.to_bytes(4, "little")


def ser_tx(version, ins, outs, locktime=0):
    """Unsigned (no witness) transaction hex. ins: [(txid, vout, sequence)]; outs: [(sat, script hex)]."""
    b = version.to_bytes(4, "little") + varint(len(ins))
    for txid, vout, seq in ins:
        b += bytes.fromhex(txid)[::-1] + vout.to_bytes(4, "little") + b"\x00" + seq.to_bytes(4, "little")
    b += varint(len(outs))
    for sat, spk in outs:
        s = bytes.fromhex(spk)
        b += sat.to_bytes(8, "little") + varint(len(s)) + s
    return (b + locktime.to_bytes(4, "little")).hex()


def vsize_bound(n_outs_bytes):
    """Upper bound of the vsize of a one-P2WPKH-input transaction with these output bytes."""
    return math.ceil(10.5 + P2WPKH_IN_VB + n_outs_bytes)


BIG_VB = vsize_bound(BIG_OUTPUTS * 43 + 31 + 1)     # the outputs, the change, the count
SMALL_VB = 65                                        # one P2A input, one 0-sat OP_RETURN output, no witness:
                                                     # 4 + 1 + 41 + 1 + 14 + 4 bytes, the smallest standard size


class Attached:
    """A running regtest bitcoind reached by its data folder's cookie and RPC port."""

    def __init__(self, datadir, rpcport):
        self.dir, self.rpc_port = datadir, rpcport

    def rpc(self, method, *params, wallet=None, **named):
        with open(os.path.join(self.dir, "regtest", ".cookie")) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("127.0.0.1", self.rpc_port, timeout=120)
        body = json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": named if named else list(params)})
        c.request("POST", "/wallet/" + wallet if wallet else "/", body,
                  {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
        r = json.loads(c.getresponse().read())
        c.close()
        if r.get("error"):
            raise MarketError(r["error"].get("message", "error"))
        return r["result"]


def require_regtest(node):
    chain = node.rpc("getblockchaininfo")["chain"]
    if chain != "regtest":
        raise MarketError("the fee-market driver runs on regtest only; this node is on %r" % chain)


class FeeMarket:
    def __init__(self, node, wallet="feemarket", block_weight=BLOCK_WEIGHT):
        require_regtest(node)
        self.node, self.wallet = node, wallet
        self.capacity = (block_weight - RESERVED_WEIGHT) // 4   # vB of transactions a block takes
        if wallet not in node.rpc("listwallets"):
            try:
                node.rpc("createwallet", wallet)
            except Exception:  # noqa: BLE001 (an existing wallet on disk)
                node.rpc("loadwallet", wallet)
        self.addr = node.rpc("getnewaddress", wallet=wallet)
        self.spk = node.rpc("getaddressinfo", self.addr, wallet=wallet)["scriptPubKey"]
        self.big, self.small = [], {}                 # confirmed coins: (txid, vout, sat); small by rate
        self.mine_txids = {}                          # txid -> (kind, vsize, rate) of every filler sent
        self.rmax = None
        self.reports = []

    # -- coins ---------------------------------------------------------------
    def _rpc(self, method, *params, **named):
        require_regtest(self.node)
        return self.node.rpc(method, *params, **named)

    def need(self, schedule):
        """(big coins, {rate: small coins}, the highest rate) the schedule can use."""
        steps = parse_schedule(schedule) if isinstance(schedule, str) else schedule
        blocks = sum(b for b, _r in steps) + 2
        per_big = math.ceil(self.capacity / BIG_VB) + 1
        per_small = math.ceil((BIG_VB + 2 * SMALL_VB) / SMALL_VB) + 1
        small = {}
        for b, r in steps:
            small[r] = small.get(r, 0) + (b + 2) * per_small
        return blocks * per_big, small, max(r for _b, r in steps)

    @staticmethod
    def small_value(rate):
        return math.ceil(rate * SMALL_VB)

    def prepare(self, schedule, fund_from=None):
        """Split coins for the whole schedule, confirmed in blocks holding only the splits (generateblock:
        consensus limits only, so a split larger than a compressed block is still mined). fund_from: a
        wallet of the node to pay the driver's wallet from; None: the driver mines 101 blocks to itself, which
        moves the case's heights by 101 and, at high regtest heights (the subsidy halves every 150 blocks), yields
        little: a case passes fund_from (re-check 1, B N1)."""
        n_big, n_small, rmax = self.need(schedule)
        self.rmax = rmax
        floor = self.node.rpc("getnetworkinfo")["relayfee"] * 1e5
        for _b, r in (parse_schedule(schedule) if isinstance(schedule, str) else schedule):
            if r < floor:
                raise MarketError("rate %s sat/vB is below the node's relay floor %s" % (r, floor))
        big_sat = BIG_OUTPUTS * DUST + math.ceil((rmax + PREMIUM) * BIG_VB) + 2 * DUST
        total = n_big * big_sat + sum(n * self.small_value(r) for r, n in n_small.items())
        bal = self._rpc("getbalance", wallet=self.wallet)
        if bal * 1e8 < total + 10_000_000:
            if fund_from:
                amt = "%.8f" % ((total + 20_000_000) / 1e8)
                txid = self._rpc("send", outputs=[{self.addr: amt}], fee_rate=max(floor, 1), wallet=fund_from)["txid"]
                self._rpc("generateblock", self.addr, [txid])
            else:
                self._rpc("generatetoaddress", 1, self.addr)
                self._rpc("generatetoaddress", 100, self._rpc("getnewaddress", wallet=self.wallet))
            if self._rpc("getbalance", wallet=self.wallet) * 1e8 < total:
                raise MarketError("the driver's wallet holds too little regtest coin for the schedule")
        jobs = [(big_sat, n_big, self.big, self.spk)]
        for r, n in sorted(n_small.items()):
            jobs.append((self.small_value(r), n, self.small.setdefault(r, []), P2A))
        for value, n, pool, script in jobs:
            self.split(value, n, pool, script, floor)

    def split(self, value, n, pool, script, floor=None):
        """n confirmed coins of `value` to `script`, appended to pool, mined in blocks of their own
        (generateblock: consensus limits only, so a keyless coin below the dust limit is still made)."""
        if floor is None:
            floor = self.node.rpc("getnetworkinfo")["relayfee"] * 1e5
        while n > 0:
            k = min(n, 1500)
            # the largest confirmed coin of the wallet pays for k outputs to the driver's own script
            utxos = sorted(self._rpc("listunspent", 1, wallet=self.wallet), key=lambda u: u["amount"])
            u = utxos[-1] if utxos else None
            fee = math.ceil(max(floor, 1) * vsize_bound(k * (9 + len(script) // 2) + 31 + 3))
            have = round(u["amount"] * 1e8) if u else 0
            if have < k * value + fee + DUST:
                raise MarketError("no single coin of the driver's wallet pays for a split of %d" % k)
            outs = [(value, script)] * k + [(have - k * value - fee, self.spk)]
            hexraw = self._sign(ser_tx(2, [(u["txid"], u["vout"], 0xFFFFFFFD)], outs), None)
            self._rpc("generateblock", self.addr, [hexraw])
            tx = self._rpc("decoderawtransaction", hexraw)
            pool += [(tx["txid"], i, value) for i in range(k)]
            n -= k

    def _sign(self, raw, coin):
        r = self._rpc("signrawtransactionwithwallet", raw, [], wallet=self.wallet)
        if not r.get("complete"):
            raise MarketError("could not sign a filler: %s" % r.get("errors"))
        return r["hex"]

    def _send(self, kind, rate):
        if kind == "big":
            if not self.big:
                raise MarketError("out of big coins: prepare() a longer schedule")
            if self.rmax is None or rate > self.rmax:
                raise MarketError("a big filler cannot pay %s sat/vB (prepared for %s)" % (rate, self.rmax))
            txid, vout, value = self.big.pop()
            fee = math.ceil((rate + PREMIUM) * BIG_VB)
            change = value - BIG_OUTPUTS * DUST - fee
            outs = [(DUST, P2WSH_TRUE)] * BIG_OUTPUTS + [(change, self.spk)]
            raw = self._sign(ser_tx(2, [(txid, vout, 0xFFFFFFFD)], outs), (txid, vout, value))
        else:
            if not self.small.get(rate):
                raise MarketError("out of small coins at %s sat/vB: prepare() this schedule" % rate)
            txid, vout, value = self.small[rate].pop()
            raw = ser_tx(2, [(txid, vout, 0xFFFFFFFD)], [(0, NULL_OUT)])   # keyless: nothing to sign
        t = self._rpc("sendrawtransaction", raw, 0)
        self.mine_txids[t] = (kind, self._rpc("getmempoolentry", t)["vsize"], rate)
        return t

    def waiting(self, rate=None):
        """{kind: unconfirmed vsize} of the driver's fillers still in the mempool (small ones: of `rate` only,
        when given)."""
        pool = set(self._rpc("getrawmempool"))
        out = {"big": 0, "small": 0}
        for t, (kind, vs, r) in self.mine_txids.items():
            if t in pool and (kind == "big" or rate is None or r == rate):
                out[kind] += vs
        return out

    def top_up(self, rate):
        w = self.waiting(rate)
        while w["big"] < self.capacity:
            self._send("big", rate)
            w["big"] += BIG_VB
        while w["small"] < BIG_VB + 2 * SMALL_VB:
            self._send("small", rate)
            w["small"] += SMALL_VB

    # -- blocks --------------------------------------------------------------
    def mine(self, rate):
        """One block (to the driver's own address) and its report."""
        h = self._rpc("generatetoaddress", 1, self.addr)[0]
        b = self._rpc("getblock", h, 2)
        own, other, total, wu = [], [], 0, 0
        for tx in b["tx"][1:]:
            total += tx["vsize"]
            wu += tx["weight"]
            fr = round(tx["fee"] * 1e8) / tx["vsize"]
            (own if tx["txid"] in self.mine_txids else other).append((tx["txid"], fr))
        # full: less than one 65-vB transaction's weight (260 WU) left of the template, from the exact weights,
        # not from the vsizes, which are rounded up per transaction (re-check 1, R1-N2)
        rep = {"height": b["height"], "hash": h, "rate": rate, "vsize": total, "weight": wu,
               "own_min_rate": min((r for _t, r in own), default=None), "own": len(own),
               "other": other, "full": 4 * self.capacity - wu < 4 * SMALL_VB}
        if total > self.capacity + SMALL_VB:
            raise MarketError("block %d holds %d vB: the node's blocks are not compressed (start it with %s)"
                              % (b["height"], total, " ".join(NODE_ARGS)))
        self.reports.append(rep)
        return rep

    def run(self, schedule, before_block=None):
        """Every block of the schedule: top up at the step's rate, call before_block(height, rate), mine,
        yield the block's report."""
        steps = parse_schedule(schedule) if isinstance(schedule, str) else schedule
        for blocks, rate in steps:
            for _ in range(blocks):
                self.top_up(rate)
                if before_block:
                    before_block(self._rpc("getblockcount") + 1, rate)
                yield self.mine(rate)

    def drain(self, cap=20):
        """Mine until none of the driver's fillers is left unconfirmed."""
        for _ in range(cap):
            w = self.waiting()
            if not (w["big"] or w["small"]):
                return
            self.mine(None)
        raise MarketError("fillers still unconfirmed after %d blocks" % cap)


# -- the selftest (ctest hostile_feemarket) --------------------------------------
def probe(node, wallet, addr, rate):
    """A plain one-in, one-out spend of a fresh wallet coin paying `rate` sat/vB (about 110 vB)."""
    txid = node.rpc("send", outputs=[{addr: "0.001"}], fee_rate=1, wallet=wallet)["txid"]
    node.rpc("generateblock", addr, [txid])
    tx = node.rpc("getrawtransaction", txid, True)
    vout = [o["n"] for o in tx["vout"] if round(o["value"] * 1e8) == 100000][0]
    spk = node.rpc("getaddressinfo", addr, wallet=wallet)["scriptPubKey"]
    fee = math.ceil(rate * vsize_bound(31 + 1))
    raw = ser_tx(2, [(txid, vout, 0xFFFFFFFD)], [(100000 - fee, spk)])
    signed = node.rpc("signrawtransactionwithwallet", raw, wallet=wallet)["hex"]
    return node.rpc("sendrawtransaction", signed, 0)


def anchor_probe(fm, rate):
    """A lone keyless-anchor spend, 65 vB, paying `rate` sat/vB: the smallest transaction a gap could take."""
    coins = []
    fm.split(fm.small_value(rate), 1, coins, P2A)
    txid, vout, _v = coins[0]
    return fm.node.rpc("sendrawtransaction", ser_tx(2, [(txid, vout, 0xFFFFFFFD)], [(0, NULL_OUT)]), 0)


def selftest(bindir, work):
    from gzp_harness import Checks
    import regtest_kit
    check = Checks()
    os.makedirs(work, exist_ok=True)
    node = regtest_kit.Node(bindir, work, "bitcoind", floor=0.1, listen=False, extra=NODE_ARGS)
    try:
        node.wallet("miner")
        maddr = node.address("miner")
        mine_blocks(node.rpc, 110, maddr)
        # The guard: a node that says it is not on regtest is refused before anything is sent.
        class Liar:
            def rpc(self, method, *p, **k):
                return {"chain": "main"} if method == "getblockchaininfo" else node.rpc(method, *p, **k)
        try:
            FeeMarket(Liar())
            refused = False
        except MarketError:
            refused = True
        check(refused, "the driver refuses a node whose chain is not regtest")
        try:
            parse_schedule("0@5")
            bad = False
        except MarketError:
            bad = True
        check(bad and parse_schedule("12h@20,3@1.5") == [(72, 20.0), (3, 1.5)],
              "schedules: 12h@20 is 72 blocks at 20 sat/vB; an empty step is refused")
        fm = FeeMarket(node)
        sched = "6@5,4@1"
        fm.prepare(sched, fund_from="miner")
        low = probe(node, "miner", maddr, 2)       # under the 5 sat/vB step, over the 1 sat/vB one
        high = probe(node, "miner", maddr, 8)      # over the 5 sat/vB step
        low1 = probe(node, "miner", maddr, 0.5)    # under both steps
        anc4 = anchor_probe(fm, 4.5)               # a lone 65-vB anchor spend under the 5 sat/vB step
        anc09 = anchor_probe(fm, 0.9)              # and under the 1 sat/vB step
        reps = list(fm.run(sched))
        step1, step2 = reps[:6], reps[6:]
        where = {t: node.rpc("getrawtransaction", t, True).get("blockhash") for t in (low, high, low1, anc4, anc09)}
        check(where[high] == step1[0]["hash"], "the 8 sat/vB probe is mined in the first block of the 5 sat/vB step")
        for t, what in ((low, "2 sat/vB probe"), (anc4, "4.5 sat/vB anchor spend (65 vB)"),
                        (low1, "0.5 sat/vB probe"), (anc09, "0.9 sat/vB anchor spend (65 vB)")):
            check(where[t] not in [r["hash"] for r in step1], "the %s is not mined in any of the 6 blocks at 5 sat/vB" % what)
        for t, what in ((low1, "0.5 sat/vB probe"), (anc09, "0.9 sat/vB anchor spend (65 vB)")):
            check(where[t] not in [r["hash"] for r in step2], "the %s is not mined in any of the 4 blocks at 1 sat/vB" % what)
        for name, step, rate in (("5 sat/vB", step1, 5), ("1 sat/vB", step2, 1)):
            check(all(r["full"] for r in step),
                  "every block of the %s step is full, less than 260 WU (65 vB) left (weight %s of %d)"
                  % (name, [r["weight"] for r in step], 4 * fm.capacity))
            check(all(r["own_min_rate"] is not None and r["own_min_rate"] >= rate and
                      all(fr >= rate for _t, fr in r["other"]) for r in step),
                  "no transaction paying under %s is in any block of the step (%s)"
                  % (name, [(r["own_min_rate"], r["other"]) for r in step]))
        check(where[low] in (step2[0]["hash"], step2[1]["hash"]) and where[anc4] in (step2[0]["hash"], step2[1]["hash"]),
              "the 2 sat/vB probe and the 4.5 sat/vB anchor spend confirm within the first two blocks of the 1 sat/vB step")
        fm.drain()
        check(fm.waiting() == {"big": 0, "small": 0}, "drain() leaves none of the driver's fillers unconfirmed")
        for r in reps:
            print("block %d rate %s vsize %d own %d own_min %.3f other %s" %
                  (r["height"], r["rate"], r["vsize"], r["own"], r["own_min_rate"] or 0, r["other"]))
    finally:
        node.stop()
    # The other direction: a node with full-size blocks takes the whole top-up in one block, so no rate holds;
    # the driver must say so at its first block rather than report a market that is not there.
    big = regtest_kit.Node(bindir, work, "bitcoind-full", listen=False)
    try:
        big.wallet("miner")
        mine_blocks(big.rpc, 110, big.address("miner"))
        fm = FeeMarket(big)
        fm.prepare("1@5", fund_from="miner")
        try:
            list(fm.run("1@5"))
            said = None
        except MarketError as e:
            said = str(e)
        check(said is not None and "not compressed" in said,
              "a node without compressed blocks is refused at its first block (%s)" % said)
    finally:
        big.stop()
    return check.result("hostile_feemarket", work)


def main():
    a = sys.argv[1:]
    if a[:1] == ["selftest"] and len(a) >= 3:
        bindir = a[1] if a[1] not in ("", "-") else os.environ.get("GZ_BITCOIN_BIN", "")
        if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
            print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
            return 77
        return selftest(bindir, a[2])
    if a[:1] == ["drive"]:
        import argparse
        p = argparse.ArgumentParser(prog="feemarket.py drive")
        p.add_argument("--datadir", required=True)
        p.add_argument("--rpcport", type=int, required=True)
        p.add_argument("--schedule", required=True)
        p.add_argument("--fund-from", default=None)
        o = p.parse_args(a[1:])
        fm = FeeMarket(Attached(o.datadir, o.rpcport))
        fm.prepare(o.schedule, fund_from=o.fund_from)
        for r in fm.run(o.schedule):
            print(json.dumps({k: r[k] for k in ("height", "rate", "vsize", "weight", "own", "own_min_rate", "full")}),
                  flush=True)
        return 0
    print(__doc__.split("\n\n")[0])
    print("usage: feemarket.py selftest BITCOIN_BIN_DIR WORK_DIR | feemarket.py drive --datadir D --rpcport P --schedule S")
    return 2


if __name__ == "__main__":
    sys.exit(main())
