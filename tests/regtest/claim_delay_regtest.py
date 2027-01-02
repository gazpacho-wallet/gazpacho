#!/usr/bin/env python3
"""HH-38 on a real Bitcoin Core regtest node: the host's HTLC-timeout confirms after exactly D blocks, D the claim
delay of the signed terms (spec/terms.md 9 "The claim delay"; spec/channel.md 5.1, CE-1). THE KEYS ARE TEST KEYS.

For each D a member may join under on signet's rule (144 the floor, 180 the example terms' whole life, 288, 1,008 the cap):
the payment output of the host's commitment is funded on chain and confirmed at height C. BIP 68 counts from the block
that confirms the spent output, whichever transaction made it, so this stands for the commitment itself. The host's
HTLC-timeout carries both signatures and its lock time is long past. The transactions are the Python reference's
(tools/channel_ref.py), tied to the C builder at these values by vector V-CH-5. Asserted:
  - in block C + D - 1 it is refused: by the mempool (non-BIP68-final) and in a block handed to the node; while the
    member's own claim, with the secret, is accepted at the same tip;
  - the same timeout with nSequence D - 1 carries no valid signature: the member signed D alone;
  - in block C + D it confirms, and pays the host's second stage exactly the payment, 50,000 sat;
  - then the member's claim is refused: its input is spent.
It starts its own regtest bitcoind (claim_regtest.py's Node: own datadir, no peers, default relay) and stops it.

usage: claim_delay_regtest.py WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import claim_regtest as T  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

R, P, WALLET, check = T.R, T.P, T.WALLET, T.check
DELAYS = (144, 180, 288, 1008)


def refusal(node, hx, addr):
    """Why the node refuses the transaction: from its mempool's rules, and in a block that holds it (None: taken)."""
    a = node.rpc("testmempoolaccept", [hx])[0]
    try:
        node.rpc("generateblock", addr, [hx])
        return a.get("reject-reason"), None
    except RuntimeError as e:
        return a.get("reject-reason"), str(e)


def one(node, V, d, addr):
    c = V.channel(400000, [V.htlc(P, 1, True), V.htlc(30000, 2, False)])
    c["claim_delay"] = d
    cm = R.build_commitment(c, "host")
    rung = R.claim_ladder(c, cm, 0, V.CLAIM_PAYOUT, d)[0]
    value, script = cm["tx"]["outs"][rung["vout"]]
    ht = [h for h in R.build_htlc_txs(c, "host", cm) if h["htlc"] == 0][0]
    check(ht["tx"]["ins"][0][2] == d, "D %d: the timeout's nSequence is D" % d)
    yk = R.derive_priv(T.sk("member-htlc"), c["pcp_host"])
    xk = R.derive_priv(T.sk("host-htlc"), c["pcp_host"])

    target = node.rpc("decodescript", script.hex())["address"]
    raw = node.rpc("createrawtransaction", [], [{target: value / 1e8}])
    raw = node.rpc("fundrawtransaction", raw, {"changePosition": 1, "fee_rate": 2}, wallet=WALLET)["hex"]
    ftxid = node.rpc("sendrawtransaction", node.rpc("signrawtransactionwithwallet", raw, wallet=WALLET)["hex"])
    node.rpc("generatetoaddress", 1, addr)
    conf = node.rpc("getblockcount")
    check(ht["tx"]["locktime"] < conf and node.rpc("getrawtransaction", ftxid, True).get("confirmations") == 1,
          "D %d: the output confirmed at %d, the payment's expiry %d long past" % (d, conf, ht["tx"]["locktime"]))
    fin = bytes.fromhex(ftxid)[::-1]
    spent = [(value, script)]

    leaf, other = ht["leaf"], R.tapleaf(ht["other"])
    _, par = R.taproot(cm["keys"]["rev"][1:], R.tapbranch(R.tapleaf(leaf), other))
    ctrl = bytes([0xc0 | par]) + cm["keys"]["rev"][1:] + other
    tx = dict(ht["tx"], ins=[(fin, 0, d, [])])
    sh = R.sighash(tx, spent, 0, 0x01, R.tapleaf(leaf))
    wit = [R.schnorr_sign(sh, yk, bytes(32)) + b"\x01", R.schnorr_sign(sh, xk, bytes(32)) + b"\x01", leaf, ctrl]
    timeout = R.tx_ser(dict(tx, ins=[(fin, 0, d, wit)]), True).hex()
    early = R.tx_ser(dict(tx, ins=[(fin, 0, d - 1, wit)]), True).hex()

    mtx = {"version": 3, "ins": [(fin, 0, rung["lock"], [])], "outs": rung["tx"]["outs"], "locktime": 0}
    msig = R.schnorr_sign(R.sighash(mtx, spent, 0, 0x00, R.tapleaf(rung["leaf"])), yk, bytes(32))
    pre = c["htlcs"][0]["preimage"]
    claim = R.tx_ser(dict(mtx, ins=[(fin, 0, rung["lock"], [msig, pre, rung["leaf"], rung["ctrl"]])]), True).hex()

    # one block early: the next block would be C + D - 1
    while node.rpc("getblockcount") < conf + d - 2:
        mine_blocks(node.rpc, min(200, conf + d - 2 - node.rpc("getblockcount")), addr)
    pool, block = refusal(node, timeout, addr)
    check(pool == "non-BIP68-final" and block is not None and "bad-txns-nonfinal" in block,
          "D %d: refused in block %d, one early (%s; %s)" % (d, conf + d - 1, pool, block))
    check(node.rpc("testmempoolaccept", [claim])[0]["allowed"], "D %d: the member's own claim is still accepted there" % d)
    node.rpc("generatetoaddress", 1, addr)   # block C + D - 1, without it

    # the next block is C + D
    pool, block = refusal(node, early, addr)
    check(block is not None and "bad-txns-nonfinal" not in block and node.rpc("getblockcount") == conf + d - 1,
          "D %d: the same timeout at nSequence D - 1 has no valid signature (%s)" % (d, block))
    pool, block = refusal(node, timeout, addr)
    txid = R.txid(tx)[::-1].hex()
    got = node.rpc("getrawtransaction", txid, True) if block is None else {}
    at = node.rpc("getblockheader", got["blockhash"])["height"] if got.get("blockhash") else None
    check(at == conf + d, "D %d: confirmed in block %s, D after %d (%s)" % (d, at, conf, block))
    check(bool(got) and round(got["vout"][0]["value"] * 1e8) == P, "D %d: the host's second stage holds %d sat" % (d, P))
    a = node.rpc("testmempoolaccept", [claim])[0]
    check(not a["allowed"] and a.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"),
          "D %d: the member's claim comes too late then (%s)" % (d, a.get("reject-reason")))


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    work = sys.argv[1]
    if os.path.exists(work):
        shutil.rmtree(work)
    node = T.Node(bindir, os.path.join(work, "node"))
    try:
        node.rpc("createwallet", WALLET)
        addr = node.rpc("getnewaddress", wallet=WALLET)
        mine_blocks(node.rpc, 101, addr)
        mine_blocks(node.rpc, 420, addr)   # past the payment's expiry (501)
        V = T.load_vectors_module()
        for d in DELAYS:
            one(node, V, d, addr)
    finally:
        node.stop()
    if T.FAILS:
        print("FAIL: %d check(s)" % len(T.FAILS))
        return 1
    print("PASS: the host's HTLC-timeout confirms after exactly D blocks, D %s, never one earlier" % (DELAYS,))
    return 0


if __name__ == "__main__":
    sys.exit(main())
