#!/usr/bin/env python3
"""The channel's test vectors (spec/channel.md 18), from tools/channel_ref.py.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

  channel-vectors.py              print the vectors file
  channel-vectors.py --check F    recompute and compare with F (exit 1 on a difference),
                                  and check V-CH-13 against the extension's own vectors

The file is read by the C tests (tests/channel/test_channel.c and the signer's
channel tests); every value in it is computed here, independently of the C code.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import channel_ref as R  # noqa: E402
import keys_ref as K  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXT = os.path.join(ROOT, "tests", "channel", "simple-taproot-vectors.json")


def sk(label: str) -> int:
    return int.from_bytes(R.sha256(b"gazpacho/ch-test/" + label.encode()), "big") % R.N


_PK = {}


def pk(label: str) -> bytes:
    if label not in _PK: _PK[label] = R.ser(R.pub(sk(label)))
    return _PK[label]


KEYS = {
    "host.revocation": "host-revocation", "host.payment": "host-payment", "host.delayed": "host-delayed",
    "host.htlc": "host-htlc", "host.anchor": "host-anchor",
    "member.revocation": "member-revocation", "member.delayed": "member-delayed", "member.htlc": "member-htlc",
    "member.anchor": "member-anchor", "member.K": "member-to-remote",
    "host.factory": "host-factory", "member.factory": "member-factory",
}
MEMBER_PCS_SEED = R.sha256(b"gazpacho/ch-test/member-pcs-seed")
MEMBER_N = 1
HOST_PCS = sk("host-pcs-1")
# the member's payout script (exit.md 3.4) the claim rungs pay (V-CH-15)
CLAIM_PAYOUT = R.p2tr(R.xonly(R.pub(sk("member-payout"))))


def channel(bm, htlcs, rate=100, prate=10000):
    c = {"funding_txid": R.sha256(b"gazpacho/ch-test/leaf-txid"), "funding_amount": 1_000_500,
         "payout_reserve": 500, "W": 144, "W_host": 144, "commit_feerate": rate, "penalty_rate": prate,
         "bm": bm, "htlcs": htlcs,
         "host": {k.split(".")[1]: pk(v) for k, v in KEYS.items() if k.startswith("host.")},
         "member": {k.split(".")[1]: pk(v) for k, v in KEYS.items() if k.startswith("member.")},
         "pcp_host": R.ser(R.pub(HOST_PCS)),
         "pcp_member": R.ser(R.pub(int.from_bytes(R.shachain(MEMBER_PCS_SEED, 2**48 - 1 - MEMBER_N), "big")))}
    return c


def htlc(amount, i, offered_by_host):
    return {"amount": amount, "cltv": 500 + i, "offered_by_host": offered_by_host, "preimage": bytes([i]) * 32}


def spec(htlcs):
    if not htlcs: return "-"
    return ",".join("%d:%d:%s:%d" % (h["amount"], h["cltv"], "H" if h["offered_by_host"] else "M", h["preimage"][0])
                    for h in htlcs)


def cases():
    hmin = R.htlc_min(10000)
    h2 = [htlc(50000, 1, True), htlc(30000, 2, False)]
    h24 = [htlc(10000 + 1000 * i, i, True) for i in range(12)] + \
          [htlc(5000 + 500 * i, 12 + i, False) for i in range(12)]
    out = [("c0", 0, [], 100), ("bal", 400000, [], 100), ("h1", 400000, [htlc(50000, 1, True)], 100),
           ("h2", 400000, h2, 100), ("h24", 200000, h24, 100),
           ("trim", 400000, [htlc(hmin - 1, 1, True), htlc(hmin, 2, False)], 100),
           ("m1", 1, [], 100), ("m329", 329, [], 100), ("m330", 330, [], 100),
           ("h2r1", 400000, h2, 1000), ("h2r10", 400000, h2, 10000)]
    # the host exactly at its floor on the member's commitment, the binding one (larger anchor and size)
    c = channel(400000, h2)
    cm = R.build_commitment(c, "member")
    bm = c["funding_amount"] - 80000 - cm["fee_commit"] - R.ANCHOR_MEMBER - 2 * R.HTLC_ANCHOR - max(500, R.DUST)
    out.append(("floor", bm, h2, 100))
    out.append(("floor1", bm + 1, h2, 100))
    return out


def lines():
    L = ["# Channel vectors (spec/channel.md 18), written by tools/channel-vectors.py from",
         "# tools/channel_ref.py. Built on tentative owner decisions (2026-12-07). Do not edit."]
    for k, v in KEYS.items():
        L.append("key %s %s" % (k, pk(v).hex()))
    c = channel(0, [])
    L.append("chan funding_txid %s" % c["funding_txid"].hex())
    for k in ("funding_amount", "payout_reserve", "W", "W_host"):
        L.append("chan %s %d" % (k, c[k]))
    L.append("chan pcp_host %s" % c["pcp_host"].hex())
    L.append("chan pcp_member %s" % c["pcp_member"].hex())
    L.append("chan claim_payout %s" % CLAIM_PAYOUT.hex())
    # V-CH-1: the funding script, MuSig2 KeyAgg in signer order (host, member), BIP 86 tweak
    hf, mf = pk("host-factory"), pk("member-factory")
    for name, order in (("host_first", [hf, mf]), ("member_first", [mf, hf])):
        Q = R.keyagg(order)
        L.append("v1 %s %s %s %s" % (name, order[0].hex(), order[1].hex(), R.p2tr(R.taproot(R.xonly(Q), None)[0]).hex()))
    # V-CH-9: thresholds under the Slice 2 profile (10.3a)
    L.append("v9 penalty_vsize %d" % R.penalty_vsize())
    for r in (10000, 20000):
        L.append("v9 htlc_min %d %d" % (r, R.htlc_min(r)))
    # V-CH-4 and V-CH-6: commitments, both sides; the member's anchor-only child
    for name, bm, hs, rate in cases():
        c = channel(bm, hs, rate)
        for side in ("host", "member"):
            head = "%s %s %d %d %d %s" % (name, side, bm, rate, c["penalty_rate"], spec(hs))
            try:
                cm = R.build_commitment(c, side)
            except ValueError as e:
                L.append("refuse %s %s" % (head, e))
                continue
            L.append("case %s %s %s %d %d %d %d %d %d" % (
                head, R.tx_ser(cm["tx"], False).hex(), R.txid(cm["tx"])[::-1].hex(), cm["vsize"], cm["fee"],
                cm["fee_commit"], cm["topup"], cm["host_main"], cm["member_main"]))
            # V-CH-9: the host's floor (7.1) on this commitment
            n_h = sum(1 for k, _ in cm["meta"] if k == "htlc")
            anchor = R.ANCHOR_HOST if side == "host" else R.ANCHOR_MEMBER
            L.append("v9 floor %s %s %d" % (name, side, max(500, R.DUST) + cm["fee_commit"] + anchor
                                             + R.HTLC_ANCHOR * n_h + cm["topup"]))
            # V-CH-5: the HTLC transactions of this commitment, both signatures
            # under SIGHASH_ALL (aux 0 here; the C side checks, never compares,
            # its own), the signed form and the anchor-only child
            X, Y = ("host", "member") if side == "host" else ("member", "host")
            pcp = c["pcp_" + side]
            xk = R.derive_priv(sk(X + "-htlc"), pcp)
            yk = R.derive_priv(sk(Y + "-htlc"), pcp)
            assert R.ser(R.pub(xk)) == cm["keys"]["lh"] and R.ser(R.pub(yk)) == cm["keys"]["rh"]
            for j, h in enumerate(R.build_htlc_txs(c, side, cm)):
                ysig = R.schnorr_sign(h["sighash"], yk, bytes(32))
                xsig = R.schnorr_sign(h["sighash"], xk, bytes(32))
                L.append("htlc %s %s %d %d %s %s %s %s %s" % (
                    name, side, j, h["vout"], R.tx_ser(h["tx"], False).hex(), R.txid(h["tx"])[::-1].hex(),
                    h["sighash"].hex(), ysig.hex(), xsig.hex()))
                pre = c["htlcs"][h["htlc"]]["preimage"]
                lh_ = R.tapleaf(h["leaf"])
                other = R.tapleaf(h["other"])
                root = R.tapbranch(lh_, other)
                _, par = R.taproot(cm["keys"]["rev"][1:], root)
                ctrl = bytes([0xc0 | par]) + cm["keys"]["rev"][1:] + other
                wit = [ysig + b"\x01", xsig + b"\x01"] + ([pre] if h["kind"] == "success" else []) + [h["leaf"], ctrl]
                signed = dict(h["tx"])
                signed["ins"] = [h["tx"]["ins"][0][:3] + (wit,)]
                L.append("htlcsigned %s %s %d %s %d" % (name, side, j, R.tx_ser(signed, True).hex(), R.vsize(signed)))
                ch = {"version": 3, "ins": [(R.txid(h["tx"]), 1, 0xFFFFFFFD, R.SIG_WITNESS)],
                      "outs": [(0, bytes.fromhex("6a03000000"))], "locktime": 0}
                L.append("htlcchild %s %s %d %s %d" % (name, side, j, R.tx_ser(ch, False).hex(), R.vsize(ch)))
                if name == "h2" and side == "member" and j == 0:
                    # SIM-CH-19: the host's signature on the member's HTLC
                    # transaction under the other types, and one that fails
                    for t in (0x00, 0x03, 0x83):
                        m = R.sighash(h["tx"], h["spent"], 0, t, R.tapleaf(h["leaf"]))
                        L.append("badsig %s %s %d %02x %s" % (name, side, j, t, R.schnorr_sign(m, yk, bytes(32)).hex()))
                    bad = bytearray(ysig)
                    bad[63] ^= 1
                    L.append("badsig %s %s %d 01 %s" % (name, side, j, bytes(bad).hex()))
                    # what 0x83 would allow: another input and output, the
                    # signature still valid, the txid another (CN-12)
                    v = {"version": 3, "locktime": h["tx"]["locktime"],
                         "ins": h["tx"]["ins"] + [(b"\x11" * 32, 0, 0xFFFFFFFF, [])],
                         "outs": h["tx"]["outs"] + [(1000, b"\x51\x20" + b"\x22" * 32)]}
                    L.append("variant %s %s %d %s" % (name, side, j, R.txid(v)[::-1].hex()))
            # V-CH-15 (CE-4, channel.md 5.5): the member's claim ladder of each
            # payment the host offered, on the host's commitment; the member's
            # signature (BIP 340, SIGHASH_DEFAULT, aux 0) and the signed form
            if side == "host" and name in ("h1", "h2", "h24"):
                for i, hh in enumerate(c["htlcs"]):
                    if not hh["offered_by_host"] or not any(k_ == "htlc" and x == i for k_, x in cm["meta"]):
                        continue
                    rungs = R.claim_ladder(c, cm, i, CLAIM_PAYOUT)
                    for j, r in enumerate(rungs):
                        msig = R.schnorr_sign(r["sighash"], yk, bytes(32))
                        L.append("claim %s %d %d %d %d %d %d %d %s %s %s %s" % (
                            name, i, j, len(rungs), r["vout"], r["lock"], r["fee"], r["vsize"],
                            R.tx_ser(r["tx"], False).hex(), R.txid(r["tx"])[::-1].hex(), r["sighash"].hex(),
                            msig.hex()))
                        signed = dict(r["tx"])
                        signed["ins"] = [r["tx"]["ins"][0][:3] + ([msig, hh["preimage"], r["leaf"], r["ctrl"]],)]
                        assert R.vsize(signed) == r["vsize"]
                        L.append("claimsigned %s %d %d %s" % (name, i, j, R.tx_ser(signed, True).hex()))
            if side == "member":
                ch = R.anchor_child(cm, side, c)
                vc = R.vsize(ch)
                L.append("child %s %s %s %d %d" % (name, R.tx_ser(ch, False).hex(), R.txid(ch)[::-1].hex(), vc,
                                                     R.ANCHOR_MEMBER * 1000 // (cm["vsize"] + vc)))
    # V-CH-5 at the claim delays the signed terms may hold (terms.md 9 "The claim delay"): the host's HTLC-timeout of
    # h2's payment to the member, with the member's signature
    for d in (180, 288, 1008):
        c = channel(400000, [htlc(50000, 1, True), htlc(30000, 2, False)])
        c["claim_delay"] = d
        cm = R.build_commitment(c, "host")
        h = [x for x in R.build_htlc_txs(c, "host", cm) if x["htlc"] == 0][0]
        assert h["tx"]["ins"][0][2] == d
        ysig = R.schnorr_sign(h["sighash"], R.derive_priv(sk("member-htlc"), c["pcp_host"]), bytes(32))
        L.append("htlcdelay h2 %d %s %s %s %s" % (d, R.tx_ser(h["tx"], False).hex(), R.txid(h["tx"])[::-1].hex(),
                                                  h["sighash"].hex(), ysig.hex()))
    L += key_lines()
    return L


# ---- SL2-B2: the channel keys (docs/notes/keys.md 12), V-CH-2, V-CH-3 ----

APPENDIX_E = {   # BOLT 3 appendix E, reused unchanged (V-CH-2)
    "base_secret": "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
    "per_commitment_secret": "1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100",
    "base_point": "036d6caac248af96f6afa7f904f550253a0f3ef3f5aa2fe6838a95b216691468e2",
    "per_commitment_point": "025f7117a78150fe2ef97db7cfc83bd57b2e2c0d0dd25eaf467a4a1c2a45ce1486",
    "localpubkey": "0235f2dbfaa89b57ec7b055afe29849ef7ddfeb1cefdb9ebdc43f5494984db29e5",
    "localprivkey": "cbced912d3b21bf196a766651e436aff192362621ce317704ea2f75d87e7be0f",
    "revocationpubkey": "02916e326636d19c33f13e8c0c3a03dd157f332f3e99c317c141dd865eb01f8ff0",
    "revocationprivkey": "d09ffff62ddb2297ab000cc85bcb4283fdeb6aa052affbc9dddcf33b61078110",
}
APPENDIX_D = [   # BOLT 3 appendix D, generation tests (V-CH-3)
    ("00" * 32, 281474976710655, "02a40c85b6f28da08dfdbe0926c53fab2de6d28c10301f8f7c4073d5e42e3148"),
    ("ff" * 32, 281474976710655, "7cc854b54e3e0dcdb010d7a3fee464a9687be6e8db3be6854c475621e007a5dc"),
    ("ff" * 32, 0xaaaaaaaaaaa, "56f4008fb007ca9acf0e15b054d5c9fd12ee06cea347914ddbaed70d1c13a528"),
    ("ff" * 32, 0x555555555555, "9015daaeb06dba4ccc05b91b2f73bd54405f2be9f217fbacd3c5ac2e62327d31"),
    ("01" * 32, 1, "915c75942a26bb3a433a8ce2cb0427c29ec6c1775cfc78328b57f6ba7bfeaa9c"),
]
H = K.HARD
MEMBER_KEYS = (("revocation", None), ("delayed", 0), ("htlc", 1), ("anchor", 2))
HOST_KEYS = (("revocation", None), ("delayed", 0), ("htlc", 1), ("anchor", 2), ("payment", 3))


def chan_secret(seed, net, role, epoch, c, k):
    """keys.md 12.1: member 4'/epoch'/c'/k' and 5'/epoch'/c'; host 6' and 7'."""
    fam, rev = (4, 5) if role == "member" else (6, 7)
    pre = [K.PURPOSE | H, K.NET_LEVEL[net] | H]
    if k is None:
        return K.derive(seed, pre + [rev | H, epoch | H, c | H])
    return K.derive(seed, pre + [fam | H, epoch | H, c | H, k | H])


def pcs_seed(seed, net, epoch, c, txid, vout):
    """keys.md 12.3: TH("gazpacho/chan-pcs", s3 || funding_txid || u32le(vout))."""
    s3 = chan_secret(seed, net, "member", epoch, c, 3).to_bytes(32, "big")
    return R.tagged("gazpacho/chan-pcs", s3 + txid + vout.to_bytes(4, "little"))


def key_lines():
    L = []
    for k, v in APPENDIX_E.items():
        L.append("v2 %s %s" % (k, v))
    b, p = int(APPENDIX_E["base_secret"], 16), int(APPENDIX_E["per_commitment_secret"], 16)
    bp, pcp = R.ser(R.pub(b)), R.ser(R.pub(p))
    assert bp.hex() == APPENDIX_E["base_point"] and pcp.hex() == APPENDIX_E["per_commitment_point"]
    assert R.derive_pub(bp, pcp).hex() == APPENDIX_E["localpubkey"]
    assert "%064x" % R.derive_priv(b, pcp) == APPENDIX_E["localprivkey"]
    assert R.revocation_pub(bp, pcp).hex() == APPENDIX_E["revocationpubkey"]
    assert "%064x" % R.revocation_priv(b, p) == APPENDIX_E["revocationprivkey"]
    for sd, i, out in APPENDIX_D:
        assert R.shachain(bytes.fromhex(sd), i).hex() == out
        L.append("v3 shachain %s %d %s" % (sd, i, out))
    # the host's flat secrets against their points (CH-OP-3, CH-23)
    for i in range(3):
        sec = sk("host-flat-%d" % i)
        L.append("v3 host_secret %064x %s ok" % (sec, R.ser(R.pub(sec)).hex()))
    L.append("v3 host_secret %064x %s bad" % (sk("host-flat-0"), R.ser(R.pub(sk("host-flat-1"))).hex()))
    L.append("v3 host_secret %064x %s bad" % (0, R.ser(R.pub(1)).hex()))
    L.append("v3 host_secret %064x %s bad" % (R.N, R.ser(R.pub(1)).hex()))
    # keys.md 12.5: every channel key from the test words
    seed = K.bip39_seed(K.ART)
    L.append("kseed %s" % seed.hex())
    for net in ("signet", "regtest"):
        for epoch in (0, 1):
            for c in (1, 2, 2**31 - 1):
                for role, keys in (("member", MEMBER_KEYS), ("host", HOST_KEYS)):
                    for name, k in keys:
                        L.append("ckey %s %s %d %d %s %s" % (net, role, epoch, c, name,
                                                             R.ser(R.pub(chan_secret(seed, net, role, epoch, c, k))).hex()))
    # the member's per-commitment points: two funding outpoints under one c, n = 0, 1, 2
    ftxid = R.sha256(b"gazpacho/ch-test/leaf-txid")
    for net in ("signet", "regtest"):
        for vout in (0, 1):
            ps = pcs_seed(seed, net, 0, 1, ftxid, vout)
            for n in range(3):
                sec = R.shachain(ps, 2**48 - 1 - n)
                L.append("pcp %s 0 1 %s %d %d %s %s" % (net, ftxid.hex(), vout, n, sec.hex(),
                                                        R.ser(R.pub(int.from_bytes(sec, "big"))).hex()))
    return L


def check_ext():
    """V-CH-13: the extension's own script vectors, for the parts kept unchanged."""
    d = json.load(open(EXT))
    k = {n: bytes.fromhex(v) for n, v in d["params"]["keys"].items()}
    s = d["scripts"]
    bad = []

    def eq(name, got, want):
        if got != want: bad.append(name)
    for side, pcp, rb, lb, rhb, pref in (
            ("local", k["local_per_commit_point"], k["remote_revocation_basepoint"], k["local_htlc_basepoint"],
             k["remote_htlc_basepoint"], "derived_"),
            ("remote", k["remote_per_commit_point"], k["local_revocation_basepoint"], k["remote_htlc_basepoint"],
             k["local_htlc_basepoint"], "remote_commit_")):
        rev = R.revocation_pub(rb, pcp)
        lh, rh = R.derive_pub(lb, pcp), R.derive_pub(rhb, pcp)
        eq(side + " revocation", rev, k[pref + "revocation_pubkey"])
        # the extension names a remote commitment's HTLC keys from its own
        # node's side: local_htlc_pubkey is ours, which on their commitment is
        # the script templates' <remote_htlcpubkey>
        eq(side + " holder htlc", lh if side == "local" else rh, k[pref + "local_htlc_pubkey"])
        eq(side + " other htlc", rh if side == "local" else lh, k[pref + "remote_htlc_pubkey"])
        hs = d["htlcs"]
        for kind in ("offered", "accepted"):
            v = s["%s_htlc_%s_commit" % (kind, side)]
            h = hs[0]
            ph = R.sha256(bytes.fromhex(h["preimage"]))
            if kind == "offered":
                a, b = R.s_offered_timeout(lh, rh), R.s_offered_success(rh, ph)
                names = ("timeout", "success")
            else:
                a, b = R.s_received_success(lh, rh, ph), R.s_received_timeout(rh, h["expiry"])
                names = ("success", "timeout")
            eq("%s %s %s" % (side, kind, names[0]), a.hex(), v["scripts"][names[0]])
            eq("%s %s %s" % (side, kind, names[1]), b.hex(), v["scripts"][names[1]])
            root, _ = R.tree2(a, b)
            eq("%s %s root" % (side, kind), root.hex(), v["tapscript_root"])
            eq("%s %s pkscript" % (side, kind), R.p2tr(R.taproot(rev[1:], root)[0]).hex(), v["pkscript"])
    pcp = k["local_per_commit_point"]
    dl = R.derive_pub(k["local_delayed_payment_basepoint"], pcp)
    rv = R.revocation_pub(k["remote_revocation_basepoint"], pcp)
    eq("delayed", dl, k["derived_local_delayed_pubkey"])
    delay = d["params"]["csv_delay"]
    root, _ = R.tree2(R.s_delay(dl, delay), R.s_revoke(dl, rv))
    eq("to_local settle", R.s_delay(dl, delay).hex(), s["to_local"]["scripts"]["settle"])
    eq("to_local revocation", R.s_revoke(dl, rv).hex(), s["to_local"]["scripts"]["revocation"])
    eq("to_local root", root.hex(), s["to_local"]["tapscript_root"])
    eq("to_local pkscript", R.p2tr(R.taproot(R.NUMS_X, root)[0]).hex(), s["to_local"]["pkscript"])
    tr = R.s_to_remote(k["remote_payment_basepoint"])
    eq("to_remote settle", tr.hex(), s["to_remote"]["scripts"]["settle"])
    eq("to_remote pkscript", R.p2tr(R.taproot(R.NUMS_X, R.tapleaf(tr))[0]).hex(), s["to_remote"]["pkscript"])
    for kind in ("success", "timeout"):
        v = s["second_level_htlc_" + kind]
        leaf = R.s_delay(dl, delay)
        eq("second " + kind + " delay", leaf.hex(), v["scripts"]["delay"])
        eq("second " + kind + " pkscript", R.p2tr(R.taproot(rv[1:], R.tapleaf(leaf))[0]).hex(), v["pkscript"])
    eq("nums", R.NUMS_X.hex(), d["params"]["nums_point"][2:])
    return bad


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        bad = check_ext()
        for b in bad:
            print("V-CH-13 MISMATCH: " + b)
        want = "\n".join(lines()) + "\n"
        with open(sys.argv[2]) as f:
            got = f.read()
        if got != want:
            print("channel vectors differ from %s (regenerate with tools/channel-vectors.py)" % sys.argv[2])
            return 1
        if bad:
            return 1
        print("channel vectors: %d lines match; V-CH-13: the extension's script vectors reproduced" % len(want.splitlines()))
        return 0
    if len(sys.argv) != 1:
        print(__doc__)
        return 2
    print("\n".join(lines()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
