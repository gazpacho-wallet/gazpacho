"""Independent reference for the channel's transactions (spec/channel.md 3 to 5).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Pure Python, standard library only (hashlib's SHA-256; RIPEMD-160, secp256k1,
BIP 340, BIP 327 key aggregation, BIP 341 and every transaction format are
written here), so it shares no code with the C engine (core/channel, signer/)
that tools/channel-vectors.py checks against it. Used by:
  tools/channel-vectors.py   writes and checks tests/channel/vectors.txt
  tools/spec-vectors.py      section CH runs that check
"""

import hashlib

# ------------------------------------------------------------- hashing ----

def sha256(b: bytes) -> bytes:
    return hashlib.sha256(b).digest()


def tagged(tag: str, msg: bytes) -> bytes:
    t = sha256(tag.encode())
    return sha256(t + t + msg)


def _rmd160(msg: bytes) -> bytes:
    """RIPEMD-160, written out (hashlib's may be missing under OpenSSL 3)."""
    def f(j, x, y, z):
        if j < 16: return x ^ y ^ z
        if j < 32: return (x & y) | (~x & z)
        if j < 48: return (x | ~y) ^ z
        if j < 64: return (x & z) | (y & ~z)
        return x ^ (y | ~z)
    K = [0x00000000, 0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xA953FD4E]
    KK = [0x50A28BE6, 0x5C4DD124, 0x6D703EF3, 0x7A6D76E9, 0x00000000]
    R = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
         7, 4, 13, 1, 10, 6, 15, 3, 12, 0, 9, 5, 2, 14, 11, 8,
         3, 10, 14, 4, 9, 15, 8, 1, 2, 7, 0, 6, 13, 11, 5, 12,
         1, 9, 11, 10, 0, 8, 12, 4, 13, 3, 7, 15, 14, 5, 6, 2,
         4, 0, 5, 9, 7, 12, 2, 10, 14, 1, 3, 8, 11, 6, 15, 13]
    RR = [5, 14, 7, 0, 9, 2, 11, 4, 13, 6, 15, 8, 1, 10, 3, 12,
          6, 11, 3, 7, 0, 13, 5, 10, 14, 15, 8, 12, 4, 9, 1, 2,
          15, 5, 1, 3, 7, 14, 6, 9, 11, 8, 12, 2, 10, 0, 4, 13,
          8, 6, 4, 1, 3, 11, 15, 0, 5, 12, 2, 13, 9, 7, 10, 14,
          12, 15, 10, 4, 1, 5, 8, 7, 6, 2, 13, 14, 0, 3, 9, 11]
    S = [11, 14, 15, 12, 5, 8, 7, 9, 11, 13, 14, 15, 6, 7, 9, 8,
         7, 6, 8, 13, 11, 9, 7, 15, 7, 12, 15, 9, 11, 7, 13, 12,
         11, 13, 6, 7, 14, 9, 13, 15, 14, 8, 13, 6, 5, 12, 7, 5,
         11, 12, 14, 15, 14, 15, 9, 8, 9, 14, 5, 6, 8, 6, 5, 12,
         9, 15, 5, 11, 6, 8, 13, 12, 5, 12, 13, 14, 11, 8, 5, 6]
    SS = [8, 9, 9, 11, 13, 15, 15, 5, 7, 7, 8, 11, 14, 14, 12, 6,
          9, 13, 15, 7, 12, 8, 9, 11, 7, 7, 12, 7, 6, 15, 13, 11,
          9, 7, 15, 11, 8, 6, 6, 14, 12, 13, 5, 14, 13, 13, 7, 5,
          15, 5, 8, 11, 14, 14, 6, 14, 6, 9, 12, 9, 12, 5, 15, 8,
          8, 5, 12, 9, 12, 5, 14, 6, 8, 13, 6, 5, 15, 13, 11, 11]
    M = 0xffffffff
    rol = lambda x, n: ((x << n) | (x >> (32 - n))) & M
    h = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0]
    ml = len(msg) * 8
    msg = msg + b"\x80" + b"\x00" * ((55 - len(msg)) % 64) + ml.to_bytes(8, "little")
    for off in range(0, len(msg), 64):
        X = [int.from_bytes(msg[off + 4 * i:off + 4 * i + 4], "little") for i in range(16)]
        al, bl, cl, dl, el = h
        ar, br, cr, dr, er = h
        for j in range(80):
            t = rol((al + (f(j, bl, cl, dl) & M) + X[R[j]] + K[j // 16]) & M, S[j])
            t = (t + el) & M
            al, el, dl, cl, bl = el, dl, rol(cl, 10), bl, t
            t = rol((ar + (f(79 - j, br, cr, dr) & M) + X[RR[j]] + KK[j // 16]) & M, SS[j])
            t = (t + er) & M
            ar, er, dr, cr, br = er, dr, rol(cr, 10), br, t
        t = (h[1] + cl + dr) & M
        h[1] = (h[2] + dl + er) & M
        h[2] = (h[3] + el + ar) & M
        h[3] = (h[4] + al + br) & M
        h[4] = (h[0] + bl + cr) & M
        h[0] = t
    return b"".join(x.to_bytes(4, "little") for x in h)


assert _rmd160(b"").hex() == "9c1185a5c5e9fc54612808977ee8f548b2258d31"
assert _rmd160(b"abc").hex() == "8eb208f7e05d987a9b044a8e98c6b087f15a0bfc"


def ripemd160(b: bytes) -> bytes:
    return _rmd160(b)

# ----------------------------------------------------------- secp256k1 ----

P = 2**256 - 2**32 - 977
N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
G = (0x79BE667EF9DCBBAC55A06295CE870B07029BFCDB2DCE28D959F2815B16F81798,
     0x483ADA7726A3C4655DA4FBFC0E1108A8FD17B448A68554199C47D08FFB10D4B8)


def padd(a, b):
    if a is None: return b
    if b is None: return a
    if a[0] == b[0] and a[1] != b[1]: return None
    if a == b:
        lam = 3 * a[0] * a[0] * pow(2 * a[1], P - 2, P) % P
    else:
        lam = (b[1] - a[1]) * pow(b[0] - a[0], P - 2, P) % P
    x = (lam * lam - a[0] - b[0]) % P
    return (x, (lam * (a[0] - x) - a[1]) % P)


def _jadd(a, b):
    """Jacobian addition (None is infinity)."""
    if a is None: return b
    if b is None: return a
    X1, Y1, Z1 = a
    X2, Y2, Z2 = b
    Z1Z1, Z2Z2 = Z1 * Z1 % P, Z2 * Z2 % P
    U1, U2 = X1 * Z2Z2 % P, X2 * Z1Z1 % P
    S1, S2 = Y1 * Z2 * Z2Z2 % P, Y2 * Z1 * Z1Z1 % P
    if U1 == U2:
        if S1 != S2: return None
        return _jdbl(a)
    H = (U2 - U1) % P
    Rr = (S2 - S1) % P
    H2 = H * H % P
    H3 = H * H2 % P
    U1H2 = U1 * H2 % P
    X3 = (Rr * Rr - H3 - 2 * U1H2) % P
    return (X3, (Rr * (U1H2 - X3) - S1 * H3) % P, H * Z1 * Z2 % P)


def _jdbl(a):
    if a is None: return None
    X, Y, Z = a
    if Y == 0: return None
    S = 4 * X * Y * Y % P
    M = 3 * X * X % P
    X3 = (M * M - 2 * S) % P
    return (X3, (M * (S - X3) - 8 * pow(Y, 4, P)) % P, 2 * Y * Z % P)


def pmul(p, k):
    """k * p in Jacobian coordinates; affine in and out."""
    k %= N
    if p is None or k == 0: return None
    r, q = None, (p[0], p[1], 1)
    while k:
        if k & 1: r = _jadd(r, q)
        q = _jdbl(q)
        k >>= 1
    if r is None: return None
    zi = pow(r[2], P - 2, P)
    return (r[0] * zi * zi % P, r[1] * zi * zi * zi % P)


def ser(p) -> bytes:
    return bytes([2 + (p[1] & 1)]) + p[0].to_bytes(32, "big")


def parse(b: bytes):
    assert len(b) == 33 and b[0] in (2, 3)
    x = int.from_bytes(b[1:], "big")
    y = pow((x * x * x + 7) % P, (P + 1) // 4, P)
    assert y * y % P == (x * x * x + 7) % P
    if (y & 1) != (b[0] & 1): y = P - y
    return (x, y)


def lift_x(xb: bytes):
    return parse(b"\x02" + xb)


def xonly(p) -> bytes:
    return p[0].to_bytes(32, "big")


def pub(sk: int):
    return pmul(G, sk)


def schnorr_sign(msg: bytes, sk: int, aux: bytes) -> bytes:
    """BIP 340 Sign."""
    Pp = pub(sk)
    d = sk if Pp[1] % 2 == 0 else N - sk
    t = (d ^ int.from_bytes(tagged("BIP0340/aux", aux), "big")).to_bytes(32, "big")
    k0 = int.from_bytes(tagged("BIP0340/nonce", t + xonly(Pp) + msg), "big") % N
    Rp = pub(k0)
    k = k0 if Rp[1] % 2 == 0 else N - k0
    e = int.from_bytes(tagged("BIP0340/challenge", xonly(Rp) + xonly(Pp) + msg), "big") % N
    return xonly(Rp) + ((k + e * d) % N).to_bytes(32, "big")


def schnorr_verify(msg: bytes, pk: bytes, sig: bytes) -> bool:
    Pp = lift_x(pk)
    r = int.from_bytes(sig[:32], "big")
    s = int.from_bytes(sig[32:], "big")
    if r >= P or s >= N: return False
    e = int.from_bytes(tagged("BIP0340/challenge", sig[:32] + pk + msg), "big") % N
    Rp = padd(pmul(G, s), pmul(Pp, N - e))
    return Rp is not None and Rp[1] % 2 == 0 and Rp[0] == r

# --------------------------------------------------- BIP 327 key agg -------

def keyagg(pks):
    """BIP 327 KeyAgg over 33-byte keys in the order given (no KeySort)."""
    L = tagged("KeyAgg list", b"".join(pks))
    second = next((k for k in pks[1:] if k != pks[0]), None)
    Q = None
    for k in pks:
        a = 1 if k == second else int.from_bytes(tagged("KeyAgg coefficient", L + k), "big") % N
        Q = padd(Q, pmul(parse(k), a))
    return Q

# ------------------------------------------------------------- taproot ----

def compact(n: int) -> bytes:
    if n < 0xfd: return bytes([n])
    if n <= 0xffff: return b"\xfd" + n.to_bytes(2, "little")
    if n <= 0xffffffff: return b"\xfe" + n.to_bytes(4, "little")
    return b"\xff" + n.to_bytes(8, "little")


def tapleaf(script: bytes) -> bytes:
    return tagged("TapLeaf", b"\xc0" + compact(len(script)) + script)


def tapbranch(a: bytes, b: bytes) -> bytes:
    return tagged("TapBranch", min(a, b) + max(a, b))


def taproot(internal_x: bytes, root):
    """(output x-only key, parity) of BIP 341, root None for no script tree."""
    t = int.from_bytes(tagged("TapTweak", internal_x + (root or b"")), "big")
    assert t < N
    Q = padd(lift_x(internal_x), pmul(G, t))
    return xonly(Q), Q[1] & 1


def p2tr(x: bytes) -> bytes:
    return b"\x51\x20" + x


def bip86_script(key33: bytes) -> bytes:
    return p2tr(taproot(key33[1:], None)[0])


P2A = bytes.fromhex("51024e73")
NUMS_X = bytes.fromhex("dca094751109d0bd055d03565874e8276dd53e926b44e3bd1bb6bf4bc130a279")

# --------------------------------------------------------- BOLT 3 keys ----

def derive_pub(base33: bytes, pcp33: bytes) -> bytes:
    t = int.from_bytes(sha256(pcp33 + base33), "big")
    return ser(padd(parse(base33), pmul(G, t)))


def derive_priv(base_secret: int, pcp33: bytes) -> int:
    base33 = ser(pub(base_secret))
    return (base_secret + int.from_bytes(sha256(pcp33 + base33), "big")) % N


def revocation_pub(rb33: bytes, pcp33: bytes) -> bytes:
    a = int.from_bytes(sha256(rb33 + pcp33), "big")
    b = int.from_bytes(sha256(pcp33 + rb33), "big")
    return ser(padd(pmul(parse(rb33), a), pmul(parse(pcp33), b)))


def revocation_priv(rb_secret: int, pc_secret: int) -> int:
    rb33 = ser(pub(rb_secret))
    pcp33 = ser(pub(pc_secret))
    a = int.from_bytes(sha256(rb33 + pcp33), "big")
    b = int.from_bytes(sha256(pcp33 + rb33), "big")
    return (rb_secret * a + pc_secret * b) % N


def shachain(seed: bytes, index: int) -> bytes:
    """BOLT 3 generate_from_seed."""
    p = bytearray(seed)
    for b in range(47, -1, -1):
        if (index >> b) & 1:
            p[b // 8] ^= 1 << (b % 8)
            p = bytearray(sha256(bytes(p)))
    return bytes(p)

# ------------------------------------------------------------- scripts ----

def push(b: bytes) -> bytes:
    assert len(b) < 76
    return bytes([len(b)]) + b


def num(n: int) -> bytes:
    """A minimal CScriptNum push of 0 <= n < 2^31."""
    if n == 0: return b"\x00"
    if 1 <= n <= 16: return bytes([0x50 + n])
    v = bytearray()
    while n:
        v.append(n & 0xff)
        n >>= 8
    if v[-1] & 0x80: v.append(0)
    return push(bytes(v))


OP_CHECKSIG, OP_CHECKSIGVERIFY, OP_CSV, OP_CLTV = b"\xac", b"\xad", b"\xb2", b"\xb1"
OP_DROP, OP_VERIFY, OP_SIZE, OP_EQUALVERIFY, OP_HASH160 = b"\x75", b"\x69", b"\x82", b"\x88", b"\xa9"


def s_delay(delayed33, delay):
    return push(delayed33[1:]) + OP_CHECKSIGVERIFY + num(delay) + OP_CSV


def s_revoke(delayed33, rev33):
    return push(delayed33[1:]) + OP_DROP + push(rev33[1:]) + OP_CHECKSIG


def s_to_remote(key33):
    return push(key33[1:]) + OP_CHECKSIGVERIFY + num(1) + OP_CSV


def s_hashlock(payment_hash):
    return OP_SIZE + num(32) + OP_EQUALVERIFY + OP_HASH160 + push(ripemd160(payment_hash)) + OP_EQUALVERIFY


def s_offered_timeout(lh, rh):
    return push(lh[1:]) + OP_CHECKSIGVERIFY + push(rh[1:]) + OP_CHECKSIG


def s_offered_success(rh, ph):
    return s_hashlock(ph) + push(rh[1:]) + OP_CHECKSIGVERIFY + num(1) + OP_CSV


def s_received_success(lh, rh, ph):
    return s_hashlock(ph) + push(lh[1:]) + OP_CHECKSIGVERIFY + push(rh[1:]) + OP_CHECKSIG


def s_received_timeout(rh, cltv):
    return push(rh[1:]) + OP_CHECKSIGVERIFY + num(1) + OP_CSV + OP_VERIFY + num(cltv) + OP_CLTV


def tree2(a: bytes, b: bytes):
    """(root, {script: sibling leaf hash}) of the two-leaf BIP 341 tree."""
    la, lb = tapleaf(a), tapleaf(b)
    return tapbranch(la, lb), {a: lb, b: la}

# --------------------------------------------------------------- tx -------

def tx_ser(tx, witness=True) -> bytes:
    """tx: dict version, ins [(txid32 internal, vout, seq, [items])], outs [(value, script)], locktime."""
    has_w = witness and any(i[3] for i in tx["ins"])
    b = tx["version"].to_bytes(4, "little")
    if has_w: b += b"\x00\x01"
    b += compact(len(tx["ins"]))
    for t, v, s, _ in tx["ins"]:
        b += t + v.to_bytes(4, "little") + b"\x00" + s.to_bytes(4, "little")
    b += compact(len(tx["outs"]))
    for v, s in tx["outs"]:
        b += v.to_bytes(8, "little") + compact(len(s)) + s
    if has_w:
        for i in tx["ins"]:
            b += compact(len(i[3]))
            for it in i[3]: b += compact(len(it)) + it
    return b + tx["locktime"].to_bytes(4, "little")


def txid(tx) -> bytes:
    """Internal byte order."""
    return sha256(sha256(tx_ser(tx, False)))


def vsize(tx) -> int:
    base = len(tx_ser(tx, False))
    full = len(tx_ser(tx, True))
    return (base * 3 + full + 3) // 4


def sighash(tx, spent, idx, ht, leaf=None) -> bytes:
    """BIP 341 SigMsg and TapSighash; spent = [(amount, script)] per input."""
    acp = ht & 0x80
    out_t = ht & 3
    m = bytes([ht]) + tx["version"].to_bytes(4, "little") + tx["locktime"].to_bytes(4, "little")
    if not acp:
        m += sha256(b"".join(t + v.to_bytes(4, "little") for t, v, _, _ in tx["ins"]))
        m += sha256(b"".join(a.to_bytes(8, "little") for a, _ in spent))
        m += sha256(b"".join(compact(len(s)) + s for _, s in spent))
        m += sha256(b"".join(s.to_bytes(4, "little") for _, _, s, _ in tx["ins"]))
    if out_t not in (2, 3):
        m += sha256(b"".join(v.to_bytes(8, "little") + compact(len(s)) + s for v, s in tx["outs"]))
    m += bytes([(1 if leaf is not None else 0) * 2])
    if acp:
        t, v, s, _ = tx["ins"][idx]
        a, sc = spent[idx]
        m += t + v.to_bytes(4, "little") + a.to_bytes(8, "little") + compact(len(sc)) + sc + s.to_bytes(4, "little")
    else:
        m += idx.to_bytes(4, "little")
    if out_t == 3:
        v, s = tx["outs"][idx]
        m += sha256(v.to_bytes(8, "little") + compact(len(s)) + s)
    if leaf is not None:
        m += leaf + b"\x00" + b"\xff\xff\xff\xff"
    return tagged("TapSighash", b"\x00" + m)

# ------------------------------------------------------- the channel -------

DUST = 330
ANCHOR_MEMBER = 330
ANCHOR_HOST = 240
HTLC_ANCHOR = 330
PROTECT_RATE = 10000       # sat/kvB: htlc_protect_rate, 10 sat/vB
SEQ_HOST = 1
SEQ_MEMBER = 0xFFFFFFFE
SIG_WITNESS = [b"\x00" * 64]


def penalty_vsize():
    """V(1) = V(2): one key-path input, one P2TR output to payout_script, v3."""
    tx = {"version": 3, "ins": [(b"\x00" * 32, 0, 0xFFFFFFFF, SIG_WITNESS)],
          "outs": [(0, b"\x51\x20" + b"\x00" * 32)], "locktime": 0}
    return vsize(tx)


def fee(rate_kvb, vb):
    return -(-rate_kvb * vb // 1000)


def htlc_min(penalty_rate):
    """10.3a: htlc_min = htlc_safe = max over k of max(330 + F, 2F) at penalty_rate."""
    F = fee(penalty_rate, penalty_vsize())
    return max(DUST + F, 2 * F)


def build_commitment(c, side):
    """c: the channel's public state (dict); side 'host' or 'member' (whose commitment).
    Returns dict with tx, outs meta, fee, fee_commit, topup, host_main, member_main, vsize, or raises ValueError."""
    X, Y = (c["host"], c["member"]) if side == "host" else (c["member"], c["host"])
    pcp = c["pcp_" + side]
    bm = c["bm"]
    htlcs = c["htlcs"]
    hmin = htlc_min(c["penalty_rate"])
    total_h = sum(h["amount"] for h in htlcs)
    bh = c["funding_amount"] - bm - total_h
    if bh < 0: raise ValueError("balance")
    untrimmed = [i for i, h in enumerate(htlcs) if h["amount"] >= hmin]
    trimmed_sum = sum(h["amount"] for i, h in enumerate(htlcs) if i not in untrimmed)
    topup = DUST - bm if 0 < bm < DUST else 0
    member_main = 0 if bm == 0 else max(bm, DUST)
    anchor = ANCHOR_HOST if side == "host" else ANCHOR_MEMBER
    delayed = derive_pub(X["delayed"], pcp)
    rev = revocation_pub(Y["revocation"], pcp)
    lh = derive_pub(X["htlc"], pcp)
    rh = derive_pub(Y["htlc"], pcp)
    delay = c["W"] if side == "host" else c["W_host"]
    # to_local of X
    root, _ = tree2(s_delay(delayed, delay), s_revoke(delayed, rev))
    to_local = p2tr(taproot(NUMS_X, root)[0])
    if side == "host":
        to_remote = bip86_script(c["member"]["K"])
    else:
        to_remote = p2tr(taproot(NUMS_X, tapleaf(s_to_remote(c["host"]["payment"])))[0])
    pay = []
    for i in untrimmed:
        h = htlcs[i]
        offered_by_x = h["offered_by_host"] == (side == "host")
        ph = sha256(h["preimage"])
        if offered_by_x:
            a, b = s_offered_timeout(lh, rh), s_offered_success(rh, ph)
        else:
            a, b = s_received_success(lh, rh, ph), s_received_timeout(rh, h["cltv"])
        r, _ = tree2(a, b)
        pay.append((h["amount"] + HTLC_ANCHOR, p2tr(taproot(rev[1:], r)[0]), h["cltv"], i))
    pay.sort(key=lambda o: (o[0], o[1], o[2]))
    anchor_script = P2A if side == "host" else bip86_script(c["member"]["anchor"])
    outs, meta = [], []
    x_main = (bh if side == "host" else member_main)
    y_main = (member_main if side == "host" else bh)
    # values: the host's output is filled in once the fee is known
    if side == "host" or member_main:
        outs.append([0, to_local]); meta.append(("to_local", -1))
    if side == "member" or member_main:
        outs.append([0, to_remote]); meta.append(("to_remote", -1))
    for v, s, _, i in pay:
        outs.append([v, s]); meta.append(("htlc", i))
    outs.append([anchor, anchor_script]); meta.append(("anchor", -1))
    seq = SEQ_HOST if side == "host" else SEQ_MEMBER
    tx = {"version": 3, "ins": [(c["funding_txid"], 0, seq, SIG_WITNESS)],
          "outs": [tuple(o) for o in outs], "locktime": 0}
    vb = vsize(tx)
    fee_commit = fee(c["commit_feerate"], vb)
    host_main = bh - fee_commit - anchor - HTLC_ANCHOR * len(untrimmed) - topup
    floor = max(c["payout_reserve"], DUST)
    if host_main < floor: raise ValueError("floor")
    for k, (kind, _) in enumerate(meta):
        if kind == "to_local": outs[k][0] = host_main if side == "host" else member_main
        if kind == "to_remote": outs[k][0] = member_main if side == "host" else host_main
    tx["outs"] = [tuple(o) for o in outs]
    total_out = sum(v for v, _ in tx["outs"])
    assert total_out + fee_commit + trimmed_sum == c["funding_amount"], "sum"
    return {"tx": tx, "meta": meta, "fee": fee_commit + trimmed_sum, "fee_commit": fee_commit, "topup": topup,
            "host_main": host_main, "member_main": member_main, "vsize": vb, "x_main": x_main, "y_main": y_main,
            "keys": {"delayed": delayed, "rev": rev, "lh": lh, "rh": rh, "delay": delay}}


def anchor_child(cm, side, c):
    """4.4: the member's anchor-only child (unsigned, one 64-byte signature slot)."""
    assert side == "member"
    vout = len(cm["tx"]["outs"]) - 1
    tx = {"version": 3, "ins": [(txid(cm["tx"]), vout, 0xFFFFFFFD, SIG_WITNESS)],
          "outs": [(0, bytes.fromhex("6a03000000"))], "locktime": 0}
    return tx


# CLAIM-SAFETY 1.4, 9.1 item 1 (CE-1): D, the host's HTLC-timeout's nSequence
# for a payment to the member. [TENTATIVE] owner choosing 144 or 288.
CLAIM_DELAY_DEFAULT = 144


def build_htlc_txs(c, side, cm):
    """5.1: one HTLC transaction per untrimmed payment output of `side`'s commitment, output order."""
    X = c["host"] if side == "host" else c["member"]
    k = cm["keys"]
    second = p2tr(taproot(k["rev"][1:], tapleaf(s_delay(k["delayed"], k["delay"])))[0])
    anchor = bip86_script(X["anchor"])
    ctxid = txid(cm["tx"])
    res = []
    for vout, (kind, i) in enumerate(cm["meta"]):
        if kind != "htlc": continue
        h = c["htlcs"][i]
        offered_by_x = h["offered_by_host"] == (side == "host")
        ph = sha256(h["preimage"])
        seq = 1
        if offered_by_x:
            leaf, other = s_offered_timeout(k["lh"], k["rh"]), s_offered_success(k["rh"], ph)
            lock, kind2 = h["cltv"], "timeout"
            # CLAIM-SAFETY 1.4 (CE-1): the host's HTLC-timeout of a payment to
            # the member waits D blocks after the host's commitment (BIP 68)
            if side == "host":
                seq = c.get("claim_delay", CLAIM_DELAY_DEFAULT)
        else:
            leaf, other = s_received_success(k["lh"], k["rh"], ph), s_received_timeout(k["rh"], h["cltv"])
            lock, kind2 = 0, "success"
        tx = {"version": 3, "ins": [(ctxid, vout, seq, [])],
              "outs": [(h["amount"], second), (HTLC_ANCHOR, anchor)], "locktime": lock}
        spent = [cm["tx"]["outs"][vout]]
        res.append({"tx": tx, "spent": spent, "leaf": leaf, "other": other, "kind": kind2, "htlc": i, "vout": vout,
                    "sighash": sighash(tx, spent, 0, 0x01, tapleaf(leaf))})
    return res


# CLAIM-SAFETY 5.1 (CE-4, channel.md 5.5): the member's claim ladder on the
# host's commitment, the offered-success leaf, each rung TRUC (version 3,
# D-wayout-14, D-claim1-3, TENTATIVE). Built on tentative owner decisions
# (2026-12-07).
CLAIM_START_RATE = 110     # sat/kvB, exit.md's start rate (C542)
CLAIM_KEEP = 330           # the top rung's fee is the payment less this (D-claim1-5)
RELAY_RATE = 100           # sat/kvB, Bitcoin Core's default incremental relay fee


def claim_schedule(top, vb):
    """[(fee, rate)] lowest first: f_j = max(ceil(0.11 x 1.5^j x vb), f_{j-1} +
    ceil(0.1 x vb)), exactly; a rung within that step of the top left out; the
    last pays exactly `top`. rate: the one each fee gives, sat/kvB, rounded down."""
    step = fee(RELAY_RATE, vb)
    if top < step: raise ValueError("small")
    f, res, j = 0, [], 0
    while True:
        a = CLAIM_START_RATE * vb * 3 ** j
        q = a >> j
        if a >= 2 ** 128 or q >= 2 ** 63: break    # the C side's bound, far past any payment
        want = -(-a // (1000 * 2 ** j))
        if res and want < f + step: want = f + step
        if want > top or top - want < step: break
        res.append(want)
        f = want
        j += 1
    res.append(top)
    return [(x, x * 1000 // vb) for x in res]


def claim_lock(j, n, claim_delay=CLAIM_DELAY_DEFAULT, locks=True):
    """Rung j's nSequence: 1 + 2j, or compressed so the top matures by D / 2 (D-claim1-6)."""
    if not locks: return 1
    half = claim_delay // 2
    if n == 1 or 1 + 2 * (n - 1) <= half: return 1 + 2 * j
    return 1 + j * (half - 1) // (n - 1)


def claim_ladder(c, cm, i, payout, claim_delay=CLAIM_DELAY_DEFAULT):
    """The rungs of payment i (offered by the host) on the host's commitment cm, unsigned."""
    h = c["htlcs"][i]
    assert h["offered_by_host"]
    k = cm["keys"]
    vout = [n for n, (kind, x) in enumerate(cm["meta"]) if kind == "htlc" and x == i][0]
    spent = cm["tx"]["outs"][vout]
    leaf, other = s_offered_success(k["rh"], sha256(h["preimage"])), s_offered_timeout(k["lh"], k["rh"])
    lo = tapleaf(other)
    _, par = taproot(k["rev"][1:], tapbranch(tapleaf(leaf), lo))
    ctrl = bytes([0xc0 | par]) + k["rev"][1:] + lo
    ctxid = txid(cm["tx"])
    sized = {"version": 3, "ins": [(ctxid, vout, 1, [b"\x00" * 64, b"\x00" * 32, leaf, ctrl])],
             "outs": [(spent[0], payout)], "locktime": 0}
    vb = vsize(sized)
    sched = claim_schedule(h["amount"] - CLAIM_KEEP, vb)
    rungs = []
    for j, (f, r) in enumerate(sched):
        lock = claim_lock(j, len(sched), claim_delay)
        tx = {"version": 3, "ins": [(ctxid, vout, lock, [])], "outs": [(spent[0] - f, payout)], "locktime": 0}
        rungs.append({"tx": tx, "lock": lock, "fee": f, "rate": r, "vsize": vb, "vout": vout, "leaf": leaf,
                      "ctrl": ctrl, "spent": [spent], "sighash": sighash(tx, [spent], 0, 0x00, tapleaf(leaf))})
    return rungs
