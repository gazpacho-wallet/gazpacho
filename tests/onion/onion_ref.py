#!/usr/bin/env python3
"""The reference of the onion differential: Electrum's BOLT 4 onion, vendored
unchanged in tests/onion/electrum/ (see SOURCE.md there) and pinned by hash.
Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

load() checks every vendored file's sha256, then imports Electrum's lnonion
and lnmsg under a package of their own with the few names they take from
Electrum's other modules supplied here, from the standard library only:

  ecc     secp256k1 points (ECPubkey, ECPrivkey, CURVE_ORDER)
  crypto  sha256, hmac_oneshot, chacha20_encrypt (RFC 8439, checked against
          its section 2.4.2 vector at load)
  util    xor_bytes, bfh, profiler
  lnutil  get_ecdh (as Electrum's lnutil.get_ecdh: SHA256 of the compressed
          point), the failure-code flags, the hop limit

Nothing is fetched. A hash mismatch, or a stand-in that fails its check,
stops the run (exit 2) before anything is compared.

Standard library only; run with python3 -I.
"""
import hashlib
import hmac
import importlib.util
import os
import sys
import types
from enum import IntFlag

HERE = os.path.dirname(os.path.abspath(__file__))
VENDOR = os.path.join(HERE, "electrum")
PKG = "gz_onion_ref_electrum"

# Electrum 4.5.8 (commit 657199155526b825735dcd3e11aeb8179d5a91de); also in electrum/SOURCE.md.
PINS = {
    "lnonion.py": "49200dd52cad0b5a2c358c1c84c1967d955f0a40031cac83e9a552779e072ade",
    "lnmsg.py": "cefd78fb5d3b9d94aa44bc9eb47594d88aec5a846cf63ee3f883896bd77fdbfd",
    "lnwire/onion_wire.csv": "2ddbc1ff1b9ec2e7d2e86e50147a3e61ee569d53e8e097633a61a7e18a9cdfa4",
    "lnwire/peer_wire.csv": "8bf80cab57f38296474611af11c116b34a93aecf8575f0164a9e886b335d2422",
    "LICENCE": "fae9c8f29c1493f99de4cd7d4407ff6006e919833e9a8c191b355750ec08a349",
}


def fail(why):
    sys.stderr.write("onion_ref: %s\n" % why)
    sys.exit(2)


def check_pins():
    for rel, want in sorted(PINS.items()):
        path = os.path.join(VENDOR, rel)
        try:
            with open(path, "rb") as f:
                got = hashlib.sha256(f.read()).hexdigest()
        except OSError as e:
            fail("cannot read vendored %s: %s" % (rel, e))
        if got != want:
            fail("vendored %s has sha256 %s, pinned %s: refusing to run" % (rel, got, want))


# ---- ecc: secp256k1 ------------------------------------------------------------

P = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEFFFFFC2F
N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
G = (0x79BE667EF9DCBBAC55A06295CE870B07029BFCDB2DCE28D959F2815B16F81798,
     0x483ADA7726A3C4655DA4FBFC0E1108A8FD17B448A68554199C47D08FFB10D4B8)


def _jdouble(p):
    x, y, z = p
    if y == 0:
        return (0, 1, 0)
    s = 4 * x * y * y % P
    m = 3 * x * x % P
    nx = (m * m - 2 * s) % P
    ny = (m * (s - nx) - 8 * pow(y, 4, P)) % P
    return (nx, ny, 2 * y * z % P)


def _jadd(p, q):
    if p[2] == 0:
        return q
    if q[2] == 0:
        return p
    z1z1, z2z2 = p[2] * p[2] % P, q[2] * q[2] % P
    u1, u2 = p[0] * z2z2 % P, q[0] * z1z1 % P
    s1, s2 = p[1] * q[2] * z2z2 % P, q[1] * p[2] * z1z1 % P
    if u1 == u2:
        return _jdouble(p) if s1 == s2 else (0, 1, 0)
    h, r = (u2 - u1) % P, (s2 - s1) % P
    h2 = h * h % P
    h3 = h * h2 % P
    nx = (r * r - h3 - 2 * u1 * h2) % P
    ny = (r * (u1 * h2 - nx) - s1 * h3) % P
    return (nx, ny, h * p[2] * q[2] % P)


def _mul(pt, k):
    k %= N
    acc, add = (0, 1, 0), (pt[0], pt[1], 1)
    while k:
        if k & 1:
            acc = _jadd(acc, add)
        add = _jdouble(add)
        k >>= 1
    if acc[2] == 0:
        return None
    zi = pow(acc[2], P - 2, P)
    return (acc[0] * zi * zi % P, acc[1] * zi * zi * zi % P)


def _decode(b):
    if not isinstance(b, (bytes, bytearray)) or len(b) != 33 or b[0] not in (2, 3):
        return None
    x = int.from_bytes(b[1:], "big")
    if x >= P:
        return None
    y2 = (pow(x, 3, P) + 7) % P
    y = pow(y2, (P + 1) // 4, P)
    if y * y % P != y2:
        return None
    if (y & 1) != (b[0] & 1):
        y = P - y
    return (x, y)


def _encode(pt):
    return bytes([2 + (pt[1] & 1)]) + pt[0].to_bytes(32, "big")


class ECPubkey:
    def __init__(self, b):
        pt = _decode(b)
        if pt is None:
            raise ValueError("not a public key")
        self.pt = pt

    @classmethod
    def is_pubkey_bytes(cls, b):
        return _decode(b) is not None

    def __mul__(self, k):
        pt = _mul(self.pt, k)
        if pt is None:
            raise ValueError("point at infinity")
        out = ECPubkey.__new__(ECPubkey)
        out.pt = pt
        return out

    def get_public_key_bytes(self, compressed=True):
        assert compressed
        return _encode(self.pt)


class ECPrivkey(ECPubkey):
    def __init__(self, secret):
        k = int.from_bytes(secret, "big")
        if not 0 < k < N:
            raise ValueError("not a secret key")
        self.secret = k
        self.pt = _mul(G, k)


# ---- crypto ---------------------------------------------------------------------

def sha256(b):
    return hashlib.sha256(bytes(b)).digest()


def hmac_oneshot(key, msg, digest):
    return hmac.new(key, msg, digest).digest()


def _rotl(v, c):
    return ((v << c) & 0xFFFFFFFF) | (v >> (32 - c))


def _chacha_block(key, counter, nonce12):
    st = [0x61707865, 0x3320646E, 0x79622D32, 0x6B206574]
    st += [int.from_bytes(key[4 * i:4 * i + 4], "little") for i in range(8)]
    st += [counter & 0xFFFFFFFF] + [int.from_bytes(nonce12[4 * i:4 * i + 4], "little") for i in range(3)]
    x = list(st)

    def qr(a, b, c, d):
        x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 16)
        x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 12)
        x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 8)
        x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 7)

    for _ in range(10):
        qr(0, 4, 8, 12); qr(1, 5, 9, 13); qr(2, 6, 10, 14); qr(3, 7, 11, 15)
        qr(0, 5, 10, 15); qr(1, 6, 11, 12); qr(2, 7, 8, 13); qr(3, 4, 9, 14)
    return b"".join(((x[i] + st[i]) & 0xFFFFFFFF).to_bytes(4, "little") for i in range(16))


def _chacha_xor(key, counter, nonce12, data):
    out = bytearray(data)
    for off in range(0, len(out), 64):
        ks = _chacha_block(key, counter + off // 64, nonce12)
        for i in range(min(64, len(out) - off)):
            out[off + i] ^= ks[i]
    return bytes(out)


def chacha20_encrypt(*, key, nonce, data):
    """As Electrum's: an 8-byte nonce is the original ChaCha20's (a 64-bit
    counter from 0), a 12-byte one RFC 8439's (counter 0). The onion's
    streams are far below 2^32 blocks, so the counter never reaches the
    nonce words and the 8-byte form is the 12-byte one with 4 zero bytes in
    front."""
    assert len(key) == 32 and len(nonce) in (8, 12)
    return _chacha_xor(bytes(key), 0, bytes(12 - len(nonce)) + bytes(nonce), bytes(data))


def check_chacha():
    # RFC 8439 2.4.2
    key = bytes(range(32))
    nonce = bytes.fromhex("000000000000004a00000000")
    pt = (b"Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
          b"sunscreen would be it.")
    want = ("6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b357"
            "1639d624e65152ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab7793736"
            "5af90bbf74a35be6b40b8eedf2785e42874d")
    if _chacha_xor(key, 1, nonce, pt).hex() != want:
        fail("the ChaCha20 stand-in fails RFC 8439 2.4.2")


# ---- util, lnutil -----------------------------------------------------------------

def xor_bytes(a, b):
    n = min(len(a), len(b))
    return (int.from_bytes(a[:n], "big") ^ int.from_bytes(b[:n], "big")).to_bytes(n, "big")


def bfh(x):
    return bytes.fromhex(x)


def profiler(func=None, **_kw):
    return func if func is not None else (lambda f: f)


def get_ecdh(priv, pub):
    # Electrum 4.5.8 lnutil.py:1117-1119, verbatim in effect
    pt = ECPubkey(pub) * int.from_bytes(priv, "big")
    return sha256(pt.get_public_key_bytes())


class OnionFailureCodeMetaFlag(IntFlag):
    BADONION = 0x8000
    PERM = 0x4000
    NODE = 0x2000
    UPDATE = 0x1000


class PaymentFailure(Exception):
    pass


class ShortChannelID(bytes):
    pass


# ---- loading ----------------------------------------------------------------------

_loaded = None


def load():
    """(lnonion, lnmsg), Electrum's modules, after the pins and the stand-ins
    pass their checks."""
    global _loaded
    if _loaded:
        return _loaded
    check_pins()
    check_chacha()
    pkg = types.ModuleType(PKG)
    pkg.__path__ = [VENDOR]
    sys.modules[PKG] = pkg
    shims = {
        "ecc": dict(ECPubkey=ECPubkey, ECPrivkey=ECPrivkey, CURVE_ORDER=N),
        "crypto": dict(sha256=sha256, hmac_oneshot=hmac_oneshot, chacha20_encrypt=chacha20_encrypt),
        "util": dict(profiler=profiler, xor_bytes=xor_bytes, bfh=bfh),
        "lnutil": dict(get_ecdh=get_ecdh, PaymentFailure=PaymentFailure, NUM_MAX_HOPS_IN_PAYMENT_PATH=20,
                       NUM_MAX_EDGES_IN_PAYMENT_PATH=20, ShortChannelID=ShortChannelID,
                       OnionFailureCodeMetaFlag=OnionFailureCodeMetaFlag),
    }
    for name, attrs in shims.items():
        m = types.ModuleType(PKG + "." + name)
        m.__dict__.update(attrs)
        sys.modules[m.__name__] = m
        setattr(pkg, name, m)
    mods = []
    for name in ("lnmsg", "lnonion"):
        spec = importlib.util.spec_from_file_location(PKG + "." + name, os.path.join(VENDOR, name + ".py"))
        m = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = m
        spec.loader.exec_module(m)
        setattr(pkg, name, m)
        mods.append(m)
    _loaded = (mods[1], mods[0])
    return _loaded


if __name__ == "__main__":
    load()
    print("onion_ref: pins and stand-ins ok")
