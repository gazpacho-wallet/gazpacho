#!/usr/bin/env python3
"""The solo tree's shared last transaction on a real Bitcoin Core regtest node
(docs/design-2026-12/SOLO-TREE.md 6, solo-3: RS-2, RS-2b, RS-2c; spec/channel.md
2a CN-1a and CN-1b; revssb L1).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

T1-4's solo tree at R = 0.1 sat/vB (funding 401,783; root, then N.0 paying
m1's and m2's channels 100,253 each and a 240-sat P2A; N.1 the same for m3
and m4), built by the rules and checked against the import (the prefix
check), signed with the test keys by tests/regtest/solo_regtest. Every
channel spend is a MuSig2 key-path signature under CN-2's KeyAgg(host,
member), so the node itself confirms who can spend each one. m is member 1
(N.0, output 0); its sibling is member 2 (N.0, output 1). Each scenario funds
a factory of its own; the root is mined and N.0 is in the mempool,
unconfirmed, when it starts.

  RS-2   the sibling broadcasts its own commitment (core/channel, solo form:
         nSequence 1): refused as non-BIP68-final. The control: the same
         commitment in the leaf-pair form (nSequence 0xFFFFFFFE) would have
         been accepted as N.0's one TRUC child. m's anchor child (N.0's P2A
         and a coin of m's) confirms N.0; m's channel output then carries
         exactly 100,253 to KeyAgg(host, m1), m's own commitment spends it,
         and the sibling's commitment, now final, is accepted and mined
         without touching it.
  RS-2b  the host broadcasts m's signed release at b = 0 (nSequence 1):
         refused as non-BIP68-final; m's anchor child confirms N.0; m's
         channel output carries exactly 100,253, and only then is the release
         final (paying the host 100,000).
  RS-2c  the host and a sockpuppet sibling (member 2) sign a fresh spend of
         the sockpuppet's channel output at nSequence 0, exactly 1,000 vB at
         the relay floor (fee 100): accepted as N.0's one TRUC child. m's
         anchor child evicts it by sibling eviction: one sat below (the
         evicted package's whole fee, 100, plus the incremental relay fee on
         m's child's own vsize) it is refused, at exactly that fee it is
         accepted and the sockpuppet's child is gone; the block mines N.0 and
         m's child, not the sockpuppet's; m's and the sockpuppet's channel
         outputs each carry exactly 100,253. Run twice: incremental relay fee
         0.1 sat/vB (the project's floor) and 1 sat/vB (Core's default).

usage: solo_regtest.py SOLO_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import math
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
from regtest_kit import Coins, Net, Node, RPCError, ser_tx  # noqa: E402

RATE = 100          # sat/kvB: R, the owner's 0.1 sat/vB
C = 100253          # channel_sat + P(R): every channel output (SOLO-A)
FUNDING = 401783    # R_S(root) at T1-4
BALANCE = 40000     # the member balance on every commitment built here
M, SIB = 0, 1       # m = member 1 (N.0 output 0); its sibling member 2 (N.0 output 1)
P2A = "51024e73"
SEQ_SOLO, SEQ_PAIR = 1, 0xFFFFFFFE   # CN-1b: the member commitment in a solo factory; the leaf-pair form


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed: {r.stderr.strip()}")
    return r.stdout


def kv(words):
    return dict(zip(words[0::2], words[1::2]))


def sats(v):
    return round(v * 1e8)


class Factory:
    """One funded T1-4 solo factory and every transaction the tool signed for it."""

    def __init__(self, tool, net, label):
        node = net.nodes[0]
        w = run([tool, "params", str(RATE)]).split()
        amount, script, cap = int(w[1]), w[3], int(w[5])
        assert amount == FUNDING and cap == C, (amount, cap)
        info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
        addr = node.rpc("deriveaddresses", info["descriptor"])[0]
        ftxid = node.rpc("sendtoaddress", addr, f"{amount / 1e8:.8f}", wallet=node.wallet("miner"))
        net.mine(1)
        vout = next(o["n"] for o in node.rpc("getrawtransaction", ftxid, True)["vout"]
                    if o["scriptPubKey"]["hex"] == script)
        E = node.tip() + 1000
        self.nodes, self.chan, self.commit, self.release, self.puppet = [], {}, {}, {}, {}
        for line in run([tool, "build", str(RATE), ftxid, str(vout), str(amount), str(E), str(BALANCE)]).splitlines():
            w = line.split()
            if w[0] == "node":
                self.nodes.append(kv(w))
            elif w[0] == "chan":
                d = kv(w[2:])
                self.chan[int(w[1])] = {"node": int(d["node"]), "vout": int(d["vout"]), "amount": int(d["amount"]),
                                        "script": d["script"]}
            elif w[0] == "commit":
                d = kv(w[2:])
                self.commit[(int(w[1]), d["form"])] = d
            elif w[0] == "release":
                self.release[int(w[1])] = kv(w[2:])
            elif w[0] == "puppet":
                self.puppet[int(w[1])] = kv(w[2:])
        assert len(self.nodes) == 3 and len(self.chan) == 4, label
        for d in self.nodes:
            dec = node.rpc("decoderawtransaction", d["tx"])
            assert dec["txid"] == d["txid"] and dec["version"] == 3 and dec["vin"][0]["sequence"] == 1
        # CN-1a: m's channel is (N.0's txid, 0), m2's (N.0, 1), m3's and m4's on N.1; each exactly c
        for m in range(4):
            assert self.chan[m]["node"] == 1 + m // 2 and self.chan[m]["vout"] == m % 2 and self.chan[m]["amount"] == C
        n0 = node.rpc("decoderawtransaction", self.nodes[1]["tx"])
        assert [sats(o["value"]) for o in n0["vout"]] == [C, C, 240] and n0["vout"][2]["scriptPubKey"]["hex"] == P2A
        assert [o["scriptPubKey"]["hex"] for o in n0["vout"][:2]] == [self.chan[0]["script"], self.chan[1]["script"]]
        assert n0["vsize"] == 167, n0["vsize"]
        self.n0 = self.nodes[1]["txid"]
        # the host publishes m's path: the root mined, then N.0 into the mempool, unconfirmed
        assert node.rpc("sendrawtransaction", self.nodes[0]["tx"]) == self.nodes[0]["txid"]
        net.mine(1)
        assert node.confirmations(self.nodes[0]["txid"]) == 1
        assert node.rpc("sendrawtransaction", self.nodes[1]["tx"]) == self.n0
        assert node.confirmations(self.n0) == 0
        e = node.rpc("getmempoolentry", self.n0)
        assert sats(e["fees"]["base"]) == 17 and e["vsize"] == 167, e   # N.0 pays R for its own size
        print(f"   [{label}] funding {ftxid}:{vout} {amount}; root mined; N.0 {self.n0} in the mempool (17 sat)")

    def utxo(self, node, m):
        """m's channel output as the node's UTXO set has it: (amount, script), or None when spent or unknown."""
        c = self.chan[m]
        o = node.rpc("gettxout", self.nodes[c["node"]]["txid"], c["vout"], False)
        return None if o is None else (sats(o["value"]), o["scriptPubKey"]["hex"])


def anchor_child(node, coins, parent_txid, fee_of, coin=None):
    """m's anchor child: N.0's P2A (vout 2) and one coin of m's (`coin`, else a fresh one) in, the change to
    m out, version 3. fee_of(vsize) gives its fee. Returns (hex, txid, fee, vsize)."""
    txid, vout, value, spk = coin or coins.take()
    ins = [(parent_txid, 2, 0xFFFFFFFD), (txid, vout, 0xFFFFFFFD)]

    def build(fee):
        return coins.sign(ser_tx(3, ins, [(value + 240 - fee, spk)]))

    raw = build(200)
    vs = node.rpc("decoderawtransaction", raw)["vsize"]
    fee = fee_of(vs)
    raw = build(fee)
    dec = node.rpc("decoderawtransaction", raw)
    assert dec["vsize"] == vs, (dec["vsize"], vs)     # low-R signatures: the size does not move with the fee
    return raw, dec["txid"], fee, vs


def refused_bip68(node, raw, what):
    ok, why = node.accept(raw)
    assert not ok and why == "non-BIP68-final", (what, ok, why)
    try:
        node.rpc("sendrawtransaction", raw)
        raise AssertionError(f"{what}: broadcast accepted")
    except RPCError as e:
        assert "non-BIP68-final" in str(e), (what, e)


def rs2(tool, net, coins):
    node = net.nodes[0]
    print("RS-2: a sibling's own commitment while the shared last transaction is unconfirmed")
    f = Factory(tool, net, "RS-2")
    sib = f.commit[(SIB, "solo")]
    refused_bip68(node, sib["tx"], "the sibling's commitment")
    assert not node.in_mempool(sib["txid"])
    dec = node.rpc("decoderawtransaction", sib["tx"])
    assert dec["vin"][0]["txid"] == f.n0 and dec["vin"][0]["vout"] == 1 and dec["vin"][0]["sequence"] == SEQ_SOLO
    # the control: the same commitment at the leaf-pair form's 0xFFFFFFFE would take N.0's one TRUC child
    pair = f.commit[(SIB, "pair")]
    assert node.rpc("decoderawtransaction", pair["tx"])["vin"][0]["sequence"] == SEQ_PAIR
    ok, why = node.accept(pair["tx"])
    assert ok, ("control: the 0xFFFFFFFE commitment", why)
    print("   refused: non-BIP68-final (control: the same commitment at 0xFFFFFFFE is accepted as N.0's child)")
    raw, ctxid, fee, vs = anchor_child(node, coins, f.n0, lambda v: 2 * v)
    assert node.rpc("sendrawtransaction", raw) == ctxid
    assert sats(node.rpc("getmempoolentry", ctxid)["fees"]["base"]) == fee
    net.mine(1)
    assert node.confirmations(f.n0) == 1 and node.confirmations(ctxid) == 1
    assert f.utxo(node, M) == (C, f.chan[M]["script"]), f.utxo(node, M)
    print(f"   m's anchor child ({vs} vB, {fee} sat) confirmed N.0; m's channel output: {C} to KeyAgg(host, m1)")
    # who can spend: m's own commitment (nSequence 1, now final) spends it; the sibling's is now final too
    ok, why = node.accept(f.commit[(M, "solo")]["tx"])
    assert ok, ("m's own commitment", why)
    assert node.rpc("sendrawtransaction", sib["tx"]) == sib["txid"]
    net.mine(1)
    assert node.confirmations(sib["txid"]) == 1
    assert f.utxo(node, SIB) is None and f.utxo(node, M) == (C, f.chan[M]["script"])
    print(f"   the sibling's commitment, final now, mined; m's channel output still exactly {C}")
    return {"child_fee": fee, "child_vsize": vs}


def rs2b(tool, net, coins):
    node = net.nodes[0]
    print("RS-2b: the host broadcasts m's signed release at b = 0 while the last transaction is unconfirmed")
    f = Factory(tool, net, "RS-2b")
    rel = f.release[M]
    dec = node.rpc("decoderawtransaction", rel["tx"])
    assert dec["vin"][0]["txid"] == f.n0 and dec["vin"][0]["vout"] == 0 and dec["vin"][0]["sequence"] == 1
    assert dec["locktime"] == 0 and dec["version"] == 3
    assert [(sats(o["value"]), o["scriptPubKey"]["hex"]) for o in dec["vout"]] == \
        [(int(rel["host"]), rel["script"]), (240, P2A)]
    assert int(rel["host"]) == C - int(rel["fee"]) - 240 == 100000
    refused_bip68(node, rel["tx"], "m's release")
    print("   refused: non-BIP68-final")
    raw, ctxid, fee, vs = anchor_child(node, coins, f.n0, lambda v: 2 * v)
    assert node.rpc("sendrawtransaction", raw) == ctxid
    net.mine(1)
    assert node.confirmations(f.n0) == 1 and node.confirmations(ctxid) == 1
    assert f.utxo(node, M) == (C, f.chan[M]["script"]), f.utxo(node, M)
    ok, why = node.accept(rel["tx"])
    assert ok, ("the release once N.0 is confirmed", why)
    print(f"   m's anchor child confirmed N.0; m's channel output: exactly {C}; the release final only now "
          f"(the host 100,000)")
    return {}


def rs2c(tool, net, coins, incremental):
    node = net.nodes[0]
    print(f"RS-2c: a sockpuppet's fresh nSequence-0 spend as N.0's child; incremental relay fee "
          f"{incremental} sat/vB")
    f = Factory(tool, net, f"RS-2c at {incremental}")
    pup = f.puppet[SIB]
    dec = node.rpc("decoderawtransaction", pup["tx"])
    assert dec["vsize"] == 1000 and dec["version"] == 3 and dec["vin"][0]["sequence"] == 0
    assert dec["vin"][0]["txid"] == f.n0 and dec["vin"][0]["vout"] == 1
    pfee = int(pup["fee"])
    assert pfee == 100 == C - sum(sats(o["value"]) for o in dec["vout"])     # 1,000 vB at the 0.1 sat/vB floor
    assert node.rpc("sendrawtransaction", pup["tx"]) == pup["txid"]
    e = node.rpc("getmempoolentry", pup["txid"])
    assert sats(e["fees"]["base"]) == 100 and e["vsize"] == 1000 and e["depends"] == [f.n0], e
    print(f"   the sockpuppet's child accepted: 1,000 vB, 100 sat, N.0's one TRUC child")
    incr_kvb = round(incremental * 1000)
    need = lambda v: pfee + math.ceil(incr_kvb * v / 1000)   # noqa: E731
    # one sat short: refused, the sockpuppet's child stays; then the same child, the same coin, one sat more
    coin = coins.take()
    raw, ctxid, fee, vs = anchor_child(node, coins, f.n0, lambda v: need(v) - 1, coin)
    try:
        node.rpc("sendrawtransaction", raw)
        raise AssertionError("m's child one sat short was accepted")
    except RPCError as e:
        assert "insufficient fee" in str(e), e
    assert node.in_mempool(pup["txid"]) and not node.in_mempool(ctxid)
    short = fee
    # exactly the fee: accepted, the sockpuppet's child evicted
    raw, ctxid, fee, vs2 = anchor_child(node, coins, f.n0, need, coin)
    assert vs2 == vs and fee == short + 1
    assert node.rpc("sendrawtransaction", raw) == ctxid
    assert not node.in_mempool(pup["txid"]) and node.in_mempool(ctxid) and node.in_mempool(f.n0)
    e = node.rpc("getmempoolentry", ctxid)
    assert sats(e["fees"]["base"]) == fee == 100 + math.ceil(incr_kvb * vs / 1000), (e, fee)
    print(f"   m's anchor child ({vs} vB): {short} sat refused (insufficient fee); {fee} sat = 100 (the evicted "
          f"package's whole fee) + {fee - 100} (incremental relay on {vs} vB) accepted, the sockpuppet's child evicted")
    blk = net.mine(1)[0]
    mined = node.rpc("getblock", blk)["tx"]
    assert f.n0 in mined and ctxid in mined and pup["txid"] not in mined
    assert f.utxo(node, M) == (C, f.chan[M]["script"]) and f.utxo(node, SIB) == (C, f.chan[SIB]["script"])
    ok, why = node.accept(f.commit[(M, "solo")]["tx"])
    assert ok, ("m's own commitment", why)
    print(f"   mined: N.0 and m's child, not the sockpuppet's; m's channel output exactly {C} (its own commitment "
          f"spends it); the sockpuppet's exactly {C}")
    return {"child_fee": fee, "child_vsize": vs}


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    results = {}
    for incremental in (0.1, 1.0):
        node = Node(bindir, work, "floor-incr-%s" % incremental, floor=0.1, incremental=incremental)
        try:
            net = Net([node])
            net.mine(101)
            coins = Coins(net, wallet="m1")
            coins.split(4, 100000)
            if incremental == 0.1:
                results["RS-2"] = rs2(tool, net, coins)
                results["RS-2b"] = rs2b(tool, net, coins)
            results["RS-2c@%s" % incremental] = rs2c(tool, net, coins, incremental)
        finally:
            node.stop()
    print("PASS: RS-2, RS-2b, RS-2c " + " ".join(f"{k}={v}" for k, v in results.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
