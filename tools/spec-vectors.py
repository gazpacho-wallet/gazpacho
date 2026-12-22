#!/usr/bin/env python3
"""Compute the test vectors printed in spec/terms.md, spec/messages.md,
spec/journal.md, spec/discovery.md, (section E) spec/storage-encryption.md and
(section X, deadline arithmetic) spec/exit.md, and (section AC, design-2
amounts and the ledgers of the paths) specs/02-paths.md and specs/03-transactions.md.
Factory messages use the native type 52791; vector M3 shows the same bytes
through the bLIP-56 adapter (open PR lightning/blips#56).

    python -I tools/spec-vectors.py           # everything except E2r
    python -I tools/spec-vectors.py --slow    # also recomputes E2r: Argon2id at 256 MiB, about 30 minutes

Standard library only. Run it again whenever one of those encodings changes,
and paste the new output into the specification.

Changed after review 3 (docs/reviews/spec-review-3.md): the shape table carries the
leaf kind (F1), T1 uses one-member pseudo-Spilman shapes and a short Slice 1
life, so T1 to T6, M1 and M3 changed; the split and funding rules of terms.md
section 4 are checked here against the build-server run; the journal has sync
marks (F2), so J4 changed and J5 and J6 are new. J1 to J3 and M2 are unchanged.

THE KEYS HERE ARE TEST KEYS. They are derived from public strings, so anyone
can recompute them. Never use them for coins.

The BIP 340 code below follows the reference implementation in BIP 340 and is
checked against its first official test vector before anything is printed.
It is NOT constant time and is for vectors only.
"""
import hashlib

# ---------------------------------------------------------------- BIP 340 ---
P = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEFFFFFC2F
N = 0xFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEBAAEDCE6AF48A03BBFD25E8CD0364141
G = (0x79BE667EF9DCBBAC55A06295CE870B07029BFCDB2DCE28D959F2815B16F81798,
     0x483ADA7726A3C4655DA4FBFC0E1108A8FD17B448A68554199C47D08FFB10D4B8)


def tagged_hash(tag: str, msg: bytes) -> bytes:
    t = hashlib.sha256(tag.encode()).digest()
    return hashlib.sha256(t + t + msg).digest()


def point_add(p1, p2):
    if p1 is None:
        return p2
    if p2 is None:
        return p1
    if p1[0] == p2[0] and p1[1] != p2[1]:
        return None
    if p1 == p2:
        lam = (3 * p1[0] * p1[0] * pow(2 * p1[1], P - 2, P)) % P
    else:
        lam = ((p2[1] - p1[1]) * pow(p2[0] - p1[0], P - 2, P)) % P
    x3 = (lam * lam - p1[0] - p2[0]) % P
    return (x3, (lam * (p1[0] - x3) - p1[1]) % P)


def point_mul(p, n):
    r = None
    for i in range(256):
        if (n >> i) & 1:
            r = point_add(r, p)
        p = point_add(p, p)
    return r


def xonly(sk: int) -> bytes:
    return point_mul(G, sk)[0].to_bytes(32, "big")


def compressed(sk: int) -> bytes:
    pt = point_mul(G, sk)
    return bytes([2 + (pt[1] & 1)]) + pt[0].to_bytes(32, "big")


def lift_x(x: int):
    if x >= P:
        return None
    y_sq = (pow(x, 3, P) + 7) % P
    y = pow(y_sq, (P + 1) // 4, P)
    if pow(y, 2, P) != y_sq:
        return None
    return (x, y if y & 1 == 0 else P - y)


def schnorr_sign(msg: bytes, sk: int, aux: bytes) -> bytes:
    pt = point_mul(G, sk)
    d = sk if pt[1] % 2 == 0 else N - sk
    t = (d ^ int.from_bytes(tagged_hash("BIP0340/aux", aux), "big")).to_bytes(32, "big")
    k0 = int.from_bytes(tagged_hash("BIP0340/nonce", t + pt[0].to_bytes(32, "big") + msg), "big") % N
    assert k0 != 0
    r = point_mul(G, k0)
    k = k0 if r[1] % 2 == 0 else N - k0
    e = int.from_bytes(tagged_hash("BIP0340/challenge",
                                   r[0].to_bytes(32, "big") + pt[0].to_bytes(32, "big") + msg), "big") % N
    sig = r[0].to_bytes(32, "big") + ((k + e * d) % N).to_bytes(32, "big")
    assert schnorr_verify(msg, pt[0].to_bytes(32, "big"), sig)
    return sig


def schnorr_verify(msg: bytes, pub: bytes, sig: bytes) -> bool:
    pt = lift_x(int.from_bytes(pub, "big"))
    r = int.from_bytes(sig[:32], "big")
    s = int.from_bytes(sig[32:], "big")
    if pt is None or r >= P or s >= N:
        return False
    e = int.from_bytes(tagged_hash("BIP0340/challenge", sig[:32] + pub + msg), "big") % N
    rr = point_add(point_mul(G, s), point_mul(pt, N - e))
    return rr is not None and rr[1] % 2 == 0 and rr[0] == r


# BIP 340 official test vector 0.
_v0 = schnorr_sign(bytes(32), 3, bytes(32))
assert xonly(3).hex().upper() == "F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9"
assert _v0.hex().upper() == ("E907831F80848D1069A5371B402410364BDF1C5F8307B0084C55F1CE2DCA8215"
                            "25F66A4A85EA8B71E482A74F382D2CE5EBEEE8FDB2172F477DF4900D310536C0")

# ------------------------------------------------------------- encodings ---


def bigsize(x: int) -> bytes:
    if x < 0xfd:
        return bytes([x])
    if x < 0x10000:
        return b"\xfd" + x.to_bytes(2, "big")
    if x < 0x100000000:
        return b"\xfe" + x.to_bytes(4, "big")
    return b"\xff" + x.to_bytes(8, "big")


def tlv(records) -> bytes:
    """records: list of (type, value bytes); written in strictly increasing type."""
    out = b""
    last = -1
    for t, v in records:
        assert t > last, "types must strictly increase"
        last = t
        out += bigsize(t) + bigsize(len(v)) + v
    return out


def u8(x): return x.to_bytes(1, "big")
def u16(x): return x.to_bytes(2, "big")
def u32(x): return x.to_bytes(4, "big")
def u64(x): return x.to_bytes(8, "big")
def rng(lo, hi): return u64(lo) + u64(hi)


def show(name, b: bytes):
    print(f"{name} ({len(b)} bytes):")
    h = b.hex()
    for i in range(0, len(h), 64):
        print("    " + h[i:i + 64])


# ----------------------------------------------------- the custom type -----
d = hashlib.sha256(b"gazpacho factory message").digest()
raw = int.from_bytes(d[:2], "big")
custom_type = raw | 0x8001          # into 32768..65535 and odd
print("== messages.md: custom message type")
print(f"sha256('gazpacho factory message')[0:2] = 0x{raw:04x}; | 0x8001 = {custom_type} (0x{custom_type:04x})")
assert 32768 <= custom_type <= 65535 and custom_type % 2 == 1
MAGIC = bytes.fromhex("677a6601")   # the native 4-byte protocol tag

# ------------------------------------- bLIP-56 adapter (not in slice 1) ----
FACTORY_MESSAGE_ID = 32800           # bLIP-56 factory_message_id
SUB_SUPPORTED = 2                    # supported_factory_protocols
SUB_PIGGYBACK = 4                    # factory_piggyback
PROTOCOL_NAME = b"SuperScalar/1"
PROTOCOL_ID = hashlib.sha256(PROTOCOL_NAME).digest()
print("\n== messages.md: factory_protocol_id = sha256('SuperScalar/1'), decided (owner, 2026-11-12)")
print(PROTOCOL_ID.hex())


def piggyback(inner: bytes) -> bytes:
    """A whole Lightning message: type 32800, submessage 4, TLV 0 and TLV 1024."""
    return u16(FACTORY_MESSAGE_ID) + u16(SUB_PIGGYBACK) + tlv([(0, PROTOCOL_ID), (1024, inner)])


supported = u16(FACTORY_MESSAGE_ID) + u16(SUB_SUPPORTED) + tlv([(512, PROTOCOL_ID)])
print("\n== vector M0, supported_factory_protocols naming only SuperScalar/1")
print(supported.hex())
OVERHEAD = len(piggyback(bytes(60_000))) - 60_000
print("piggyback overhead for a payload of 253..65535 bytes:", OVERHEAD, "bytes; largest payload:", 65_535 - OVERHEAD)

# ----------------------------------------------------- chain and keys ------
SIGNET_GENESIS_DISPLAY = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
chain = bytes.fromhex(SIGNET_GENESIS_DISPLAY)[::-1]
print("\n== chain_hash for signet (genesis hash, internal byte order)")
print(chain.hex())

def test_key(label: str) -> int:
    return int.from_bytes(hashlib.sha256(("gazpacho test key: " + label).encode()).digest(), "big") % N

host_sk = test_key("host")
mem_factory_sk = test_key("member 1 factory")
mem_contrib_sk = test_key("member 1 contribution")
AUX = bytes(32)  # fixed auxiliary randomness, for repeatable vectors only

print("\n== TEST KEYS (never for coins)")
print("host secret        = sha256('gazpacho test key: host') mod n")
print("  host_key (33)    =", compressed(host_sk).hex())
print("member 1 factory   = sha256('gazpacho test key: member 1 factory') mod n")
print("  factory_key (33) =", compressed(mem_factory_sk).hex())
print("member 1 contrib.  = sha256('gazpacho test key: member 1 contribution') mod n")
print("  contribution (33)=", compressed(mem_contrib_sk).hex())
print("aux_rand for every signature below = 32 zero bytes")

# ----------------------------------------------------- terms ---------------
salt = hashlib.sha256(b"gazpacho test lobby salt").digest()[:16]
# Shape table (terms.md section 4, after review 3): per entry max_members (u16),
# n_interior (u8), the interior widths from the root down (u8 each, 4..15), and
# the leaf kind (u8, 3 = one-member pseudo-Spilman leaf). The import is given
# level arity = interior widths ++ [leaf kind]; its last entry selects the leaf type.
LEAF_PS = 3
SHAPE_T1 = [(4, [], LEAF_PS), (16, [4], LEAF_PS)]


def shape_bytes(entries) -> bytes:
    out = b""
    for max_members, interior, leaf in entries:
        out += u16(max_members) + u8(len(interior)) + bytes(interior) + u8(leaf)
    return out


def split_walk(levels, m, d=0):
    """terms.md section 4's split rule, as the import applies it. Yields
    (depth, members) for every leaf; raises if a node at an interior depth would
    itself be a leaf (a multi-member or non-pseudo-Spilman leaf)."""
    a = levels[d] if d < len(levels) else levels[-1]
    if a == LEAF_PS:
        if m == 1:
            yield (d, 1)
            return
        left = m // 2
        yield from split_walk(levels, left, d + 1)
        yield from split_walk(levels, m - left, d + 1)
        return
    if m <= a:
        raise ValueError(f"{m} members at depth {d} under width {a} would be one leaf")
    rem = m
    for j in range(a):
        if rem == 0:
            break
        c = min(rem, -(-rem // (a - j)))
        yield from split_walk(levels, c, d + 1)
        rem -= c


TREE_FEE_MAX = 2_100_000_000_000_000     # FEE_MAX_SATS, fee.h: no transaction can pay more


def tree_fee(rate, k):
    """terms.md section 4.2: the fee of a tree transaction with k P2TR outputs
    and the anchor, at `rate` satoshis per 1000 vbytes, for its exact signed
    size 64 + 43 k + 17 vbytes (one key-path input). None if no transaction
    could pay it (the import's FEE_INVALID)."""
    v = 64 + 43 * k + 17
    if rate == 0:
        return 0
    if rate > TREE_FEE_MAX * 1000 // v:
        return None
    fee = -(-rate * v // 1000)
    return None if fee > TREE_FEE_MAX else fee


def tree_anchor(rate):
    """The anchor's value: 240 (ANCHOR_OUTPUT_AMOUNT), or 0 at rate 0."""
    return 240 if rate else 0


def funding_requirement(levels, m, channel, rate, d=0):
    """terms.md section 4.2: the funding amount of a tree whose interior nodes are
    all fixed: R(leaf) = 2 channel + fee(1) + fee(2) + 2 anchor; R(node with k
    children) = k * max R(child) + fee(k) + anchor. None if a fee cannot be paid."""
    a = levels[d] if d < len(levels) else levels[-1]
    anchor = tree_anchor(rate)
    if a == LEAF_PS:
        if m == 1:
            f1, f2 = tree_fee(rate, 1), tree_fee(rate, 2)
            return None if f1 is None or f2 is None else 2 * channel + f1 + f2 + 2 * anchor
        left = m // 2
        kids = [left, m - left]
    else:
        kids, rem = [], m
        for j in range(a):
            if rem == 0:
                break
            c = min(rem, -(-rem // (a - j)))
            kids.append(c)
            rem -= c
    below = [funding_requirement(levels, k, channel, rate, d + 1) for k in kids]
    fk = tree_fee(rate, len(kids))
    return None if fk is None or None in below else len(kids) * max(below) + fk + anchor


print("\n== terms.md: shape table of T1, checked by the split rule")
prev = 2
for max_members, interior, leaf in SHAPE_T1:
    levels = interior + [leaf]
    for n in range(max(3, prev + 1), max_members + 1):
        leaves = list(split_walk(levels, n))
        assert len(leaves) == n and all(k == 1 for _, k in leaves)
        D = max(dd for dd, _ in leaves)
        if n in (3, 4, 5, 8, 16):
            print(f"  {n:2d} members: level arity {levels}, {n} one-member pseudo-Spilman leaves, fixed_levels D = {D}")
    prev = max_members
# Reproduces the build-server run at the re-import of SuperScalar 50f7fa13 (terms.md section 4.2):
# each tree transaction pays 0.1 sat/vB for its own size, 13, 17 or 26 sat.
assert [tree_fee(100, k) for k in (1, 2, 4, 15)] == [13, 17, 26, 73]
assert tree_fee(0, 15) == 0 and tree_anchor(0) == 0 and tree_anchor(1) == 240
assert funding_requirement([3], 3, 100_000, 100) == 802_811
assert funding_requirement([3], 4, 100_000, 100) == 802_811
assert funding_requirement([4, 3], 5, 100_000, 100) == 1_605_374
assert funding_requirement([4, 3], 16, 100_000, 100) == 3_211_510
print("  funding_amount, channel 100000, rate 100 sat/kvB, anchors on: 3 or 4 members =",
      funding_requirement([3], 3, 100_000, 100), "; 5 to 8 members =", funding_requirement([4, 3], 5, 100_000, 100),
      "; 16 members =", funding_requirement([4, 3], 16, 100_000, 100))
for bad in ([4], [4, 3]):
    try:
        list(split_walk(bad, 3))
        raise AssertionError("must be refused")
    except ValueError as e:
        print(f"  level arity {bad} at 3 members is refused: {e}")
shape = shape_bytes(SHAPE_T1)
outer_records = [
    (2, chain),
    (4, compressed(host_sk)),
    (6, salt),
    (8, u8(2)),                 # Standard
    (10, u16(8)),               # target
    (12, u16(3)),               # minimum
    (14, u64(1794441600)),      # deadline: 2026-11-12T00:00:00Z
    (16, u8(0)),                # on shortfall: cancel
    (18, u32(30_000)),          # ready window
    (20, u32(600_000)),         # signing budget
    (22, u32(60_000)),          # step timeout
    (24, shape),
    (26, u32(144)),             # lifetime blocks (Slice 1: a short life, about a day)
    (28, u32(36)),              # wind-down blocks
    (30, u64(100_000)),         # channel_sat: smallest channel output on any leaf
    (32, u32(100)),             # tree fee rate, sat per 1000 vB = 0.1 sat/vB
    (34, u8(0)),                # switches: names, chat, change requests all off
    (64, rng(0, 2_000)),        # joining fee, sat
    (66, rng(0, 1_000)),        # fee base, msat
    (68, rng(100, 2_500)),      # fee proportional, millionths
]
outer = tlv(outer_records)
outer_digest = tagged_hash("gazpacho/terms/outer", outer)
outer_sig = schnorr_sign(outer_digest, host_sk, AUX)

def current(version, jf, base, prop):
    return tlv([(2, outer_digest), (4, u32(version)), (64, u64(jf)), (66, u64(base)), (68, u64(prop))])

cur1 = current(1, 500, 1_000, 1_000)
cur1_digest = tagged_hash("gazpacho/terms/current", cur1)
cur1_sig = schnorr_sign(cur1_digest, host_sk, AUX)
cur2 = current(2, 1_500, 1_000, 1_000)
cur2_digest = tagged_hash("gazpacho/terms/current", cur2)
cur2_sig = schnorr_sign(cur2_digest, host_sk, AUX)

import datetime
print("\n== terms.md: vector T1, outer rules")
print("deadline 1794441600 =", datetime.datetime.fromtimestamp(1794441600, datetime.timezone.utc).isoformat())
print("lobby_salt =", salt.hex(), "= sha256('gazpacho test lobby salt')[0:16]")
show("outer record", outer)
print("outer_digest = tagged_hash('gazpacho/terms/outer', outer) =", outer_digest.hex())
print("outer_sig    =", outer_sig.hex())
print("\n== vector T2, current values version 1 (joining fee 500, base 1000, prop 1000)")
show("current v1", cur1)
print("current_digest v1 =", cur1_digest.hex())
print("current_sig v1    =", cur1_sig.hex())
print("\n== vector T3, current values version 2 (joining fee 1500)")
show("current v2", cur2)
print("current_digest v2 =", cur2_digest.hex())
print("current_sig v2    =", cur2_sig.hex())

# Hostile variants: each must be refused.
bad_nonmin = outer.replace(bytes([10, 2]) + u16(8), bytes([10, 0xfd, 0x00, 0x02]) + u16(8), 1)
print("\n== vector T4 (refuse): T1 with the length of record 10 written as fd0002 (not minimal)")
print("first differing offset:", next(i for i in range(len(outer)) if outer[i] != bad_nonmin[i]))
print("digest if a careless parser hashed it anyway:", tagged_hash("gazpacho/terms/outer", bad_nonmin).hex())
cur_out = current(3, 2_001, 1_000, 1_000)
print("== vector T5 (refuse): current version 3 with joining fee 2001, outside 0..2000")
show("current v3", cur_out)

# --------------------------------------------- the ready message --------------
KIND_READY = 22
binding = tagged_hash("gazpacho/bind", outer_digest + compressed(mem_factory_sk) + compressed(mem_contrib_sk))
# messages.md 6.4 (BD, option c): the factory key signs no binding; the
# contribution key's binding signature and the factory key travel in `ready`.
binding_sig_c = schnorr_sign(binding, mem_contrib_sk, AUX)
ready_body = tlv([(2, outer_digest), (4, u32(1)), (6, cur1_digest),
                  (12, compressed(mem_factory_sk)), (14, binding_sig_c)])
header = MAGIC + u16(KIND_READY) + outer_digest
msg_hash = tagged_hash("gazpacho/msg", header + ready_body)
ready_sig = schnorr_sign(msg_hash, mem_contrib_sk, AUX)
ready_env = header + ready_body + tlv([(240, ready_sig)])
wire = u16(custom_type) + ready_env
adapted = piggyback(ready_env[4:])   # the tag is dropped; TLV 0 carries the id
print("\n== messages.md: vector M1, member 1 'ready' for T1 / T2, no ready check")
print("binding = tagged_hash('gazpacho/bind', lobby_id||factory_key||contribution_key) =", binding.hex())
print("bind_by_contribution =", binding_sig_c.hex())
print("signed hash = tagged_hash('gazpacho/msg', tag||kind||scope||records before 240) =", msg_hash.hex())
show("Lightning message, native (52791, tag, kind, scope, records)", wire)
print("\n== vector M3, the same message through the bLIP-56 adapter (same signature)")
show("Lightning message, adapter (32800, submessage 4, TLV 0, TLV 1024)", adapted)
# type, submessage, TLV 0 (34), TLV 1024's type (fd0400) and its BigSize length
assert MAGIC + adapted[2 + 2 + 34 + 3 + len(bigsize(len(ready_env) - 4)):] == ready_env

# --------------------------------------------- a cancel, reason 5 -------------
# messages.md 6.10 and vector M4: the host could not fund the lobby by its
# deadline (review B of #106, L-1). Signed by the host's long-term key.
KIND_CANCEL = 34
cancel_body = tlv([(2, u16(5))])
cancel_header = MAGIC + u16(KIND_CANCEL) + outer_digest
cancel_hash = tagged_hash("gazpacho/msg", cancel_header + cancel_body)
cancel_sig = schnorr_sign(cancel_hash, host_sk, AUX)
assert schnorr_verify(cancel_hash, xonly(host_sk), cancel_sig)
cancel_env = cancel_header + cancel_body + tlv([(240, cancel_sig)])
print("\n== messages.md: vector M4, the host's 'cancel' of T1's lobby, reason 5")
print("signed hash =", cancel_hash.hex())
show("Lightning message, native (52791, tag, kind, scope, records 2, 240)", u16(custom_type) + cancel_env)

# --------------------------------------------- a part --------------------------
inner = bytes(range(256)) * 300   # 76,800 bytes of test data as an inner body
INNER_KIND = 68
tid = tagged_hash("gazpacho/part", u16(INNER_KIND) + inner)
CH = 65_000
count = -(-len(inner) // CH)
print("\n== messages.md: vector M2, a 76,800-byte body of kind 68 split in", count, "parts")
print("transfer_id =", tid.hex())
for i in range(count):
    data = inner[i * CH:(i + 1) * CH]
    body = tlv([(2, tid), (4, u16(INNER_KIND)), (6, u32(len(inner))), (8, u16(i)), (10, u16(count)), (12, data)])
    env = MAGIC + u16(2) + outer_digest + body
    print(f"part {i}: data {len(data)} bytes, native Lightning message {len(env) + 2} bytes, "
          f"through the adapter {len(piggyback(env[4:]))} bytes, "
          f"first 64 hex of body: {body[:32].hex()}")

# --------------------------------------------- terms classification ----------
print("\n== terms.md: vector T6, member limits against T1 and T2")
limits = {"joining fee": (64, 1_000), "fee base": (66, 1_000), "fee prop": (68, 2_500)}
ranges = {64: (0, 2_000), 66: (0, 1_000), 68: (100, 2_500)}
curv = {64: 500, 66: 1_000, 68: 1_000}
for name, (t, lim) in limits.items():
    lo, hi = ranges[t]
    whole = hi <= lim
    now = curv[t] <= lim
    print(f"{name}: limit {lim}, range {lo}..{hi}, current {curv[t]} -> "
          f"{'fits the whole range' if whole else ('fits only now' if now else 'does not fit')}")

# --------------------------------------------- journal entries ----------------
# The salted clear format (after the confirmation review of PR 29, H1): a
# random 32-byte salt in the header, and every entry's 16-byte check is
# SHA-256(salt || u64 offset || frame), so an entry is valid only in its own
# file at its own offset. The vectors use the salt 00 01 .. 1f.
print("\n== journal.md: vector J1, file header, salt 000102..1f")
jmagic = b"GZJOURNS"
jsalt = bytes(range(32))
hdr = jmagic + chain + jsalt
hdr_check = hashlib.sha256(hdr).digest()[:16]
show("header", hdr + hdr_check)
HEADER_LEN = len(hdr) + 16         # 88

def entry(kind, inc, seq, payload, offset):
    body = u8(kind) + u64(inc) + u64(seq) + payload
    head = u32(len(body)) + body
    return head + hashlib.sha256(jsalt + u64(offset) + head).digest()[:16]

inc_entry = entry(1, 1, 0, u64(1_794_000_000_000), HEADER_LEN)
print("== vector J2, incarnation 1, clock 1794000000000 ms")
show("entry", inc_entry)
def mark(inc, offset):
    """Sync mark (kind 3): written after a sync returned; says 'every byte before
    this entry was synced'. Its payload is its own offset in the file."""
    return entry(3, inc, 0, u64(offset), offset)


mark1 = mark(1, HEADER_LEN + len(inc_entry))
rec = u32(1) + u32(0x7e570001) + u32(4) + b"ping"
off_j3 = HEADER_LEN + len(inc_entry) + len(mark1)
batch_entry = entry(2, 1, 1, rec, off_j3)
print(f"== vector J3, batch (1,1) holding one record of type 0x7e570001 with bytes 'ping', at offset {off_j3}")
show("entry", batch_entry)
print(f"== vector J5, sync mark of incarnation 1 at offset {HEADER_LEN + len(inc_entry)} (just after J2)")
show("entry", mark1)


def read_journal(data: bytes):
    """journal.md section 5, steps 3 and 4: returns ('clean'|'torn'|'corrupt', V)."""
    pos = HEADER_LEN
    def valid_at(p):
        if p + 4 > len(data):
            return None
        ln = int.from_bytes(data[p:p + 4], "big")
        if ln < 21 or ln > 8_388_625 or p + 4 + ln + 16 > len(data):
            return None
        body = data[p:p + 4 + ln]
        salt = data[40:72]
        if hashlib.sha256(salt + u64(p) + body).digest()[:16] != data[p + 4 + ln:p + 4 + ln + 16]:
            return None
        kind = data[p + 4]
        if kind not in (1, 2, 3) or (kind in (1, 3) and ln != 25):
            return None
        return p + 4 + ln + 16, kind, body
    while pos < len(data):
        r = valid_at(pos)
        if r is None:
            break
        pos = r[0]
    if pos == len(data):
        return "clean", pos
    # Damage at pos: is there a valid sync mark after it, naming its own offset?
    for p in range(pos + 1, len(data)):
        r = valid_at(p)
        if r and r[1] == 3 and int.from_bytes(r[2][21:29], "big") == p:
            return "corrupt", pos
    return "torn", pos


j4 = hdr + hdr_check + inc_entry + mark1 + batch_entry[:-3]
state, v = read_journal(j4)
assert state == "torn" and v == HEADER_LEN + len(inc_entry) + len(mark1)
print(f"== vector J4 (torn): header, J2, J5, then J3 with its last 3 bytes missing: {len(j4)} bytes;"
      f" no sync mark after the damage, so the reader cuts to offset {v} and keeps J2 and J5")
mark2 = mark(1, off_j3 + len(batch_entry))
damaged = bytearray(batch_entry)
damaged[25] ^= 0x01                 # one bit of the record type inside J3
j6 = hdr + hdr_check + inc_entry + mark1 + bytes(damaged) + mark2
state, v = read_journal(j6)
assert state == "corrupt" and v == off_j3
print(f"== vector J6 (corruption): header, J2, J5, J3 with bit 0 of byte 25 flipped, then the sync mark "
      f"at offset {off_j3 + len(batch_entry)}: {len(j6)} bytes; the damage at {v} lies before a sync mark,"
      f" so the start is refused")
show("second sync mark (offset %d)" % (off_j3 + len(batch_entry)), mark2)
assert read_journal(hdr + hdr_check + inc_entry + mark1 + batch_entry + mark2)[0] == "clean"
# H1: a valid-looking sync mark written by a peer inside a record, at the
# offset it would land on, but sealed without the salt (a peer does not know
# it), followed by a tear: still a torn tail, never corruption.
inner_off = off_j3 + 21 + 4 + 8                     # where the record's bytes start
fake = bytearray(u32(25) + u8(3) + u64(1) + u64(0) + u64(inner_off))
fake += hashlib.sha256(bytes(32) + u64(inner_off) + bytes(fake)).digest()[:16]
rec_h1 = u32(1) + u32(0x7e570001) + u32(len(fake) + 20) + bytes(fake) + bytes(20)
h1_batch = entry(2, 1, 1, rec_h1, off_j3)
h1 = hdr + hdr_check + inc_entry + mark1 + h1_batch[:-10]
state, v = read_journal(h1)
assert state == "torn" and v == off_j3
print(f"== H1 check: a peer's mark inside a torn batch (no salt) is cut as a torn tail at {v}")

# ===================================================== discovery.md ==========
# Draft 4.1 (after docs/reviews/review-discovery-d4-confirm.md): the reader's pending
# pool checks the price first and evicts from the link holding most (D28, E1);
# beacons from asked-for pool pages are relayed only within the arrival cap (D29,
# E2); tombstones of beacons this node held are never evicted (D30, E3).
# Draft 3 (after docs/reviews/review-discovery-d2.md): the listing withdrawal is its
# own signed record (D4w, tag gazpacho/withdrawal); D2t adds a BIP 86 coin
# anchor; D5's "unknown" answer names the requested digest; beacon sequences
# are height x 16 + counter, so D7, D8, D9, D15 and D17 changed; D12 and the
# new D20 to D23 RUN the acceptance rules in arrival order (a small reference
# reader below) instead of computing the result; D13c and D15b are new.
#
# Vectors D0 to D23 of spec/discovery.md draft 3 (draft 2 notes follow). Every number marked CANDIDATE
# is a reproducible random pick, not a final number: it must pass the checks of
# discovery.md section 2 on the day it is chosen.
#
# Changed in draft 2: one feature bit (the factory_host pair is gone); the host
# card is withdrawn (D1 and D3 are no longer printed; its TLV number and Nostr
# kind are only reserved), so the index record of D5 changed; the beacon carries
# two proposed filter fields, profile and channel_sat, so D7, D8 and D9 changed.
# New: D13 overlay_init (lobby store flag), D14 pool_request, D15 pool, D16
# listing_not_held, D17 equivocation tie-break, D18 orphan pool bounds, D19
# host_list_request naming keys. D2, D4, D6 (listing content), D10, D11, D12 are
# unchanged.
import base64

print("\n\n######## discovery.md ########")

# ---- D0: candidate numbers -------------------------------------------------
# Known uses read or recalled in docs/research/discovery-research.md. Not exhaustive.
KNOWN_BITS = {0: "BOLT", 256: "hosted_channels", 257: "hosted_channels", 258: "dns_resolver",
              259: "dns_resolver", 270: "bLIP-56", 271: "bLIP-56", 728: "LSPS", 729: "LSPS"}
KNOWN_ONION = {64: "BOLT 12 invoice_request", 66: "BOLT 12 invoice", 68: "BOLT 12 invoice_error",
               65536: "bLIP-32", 65538: "bLIP-32", 65550: "bLIP-32"}
KNOWN_NA_TLV = {1: "CLN will_fund (bolts#878)", 5: "bolts#1153 will_fund_rates", 1339: "Eclair prototype"}
KNOWN_NOSTR = set(range(30000, 30031)) | {30078, 30311, 30315, 30402, 30403, 30617, 30618,
                                          31922, 31923, 31924, 31925, 31989, 31990, 34235, 34236,
                                          34550, 37375, 38099, 38101, 39735} | set(range(38383, 38390)) \
              | set(range(39000, 39010))


def h16(s):
    return int.from_bytes(hashlib.sha256(s.encode()).digest()[:2], "big")


print("== D0: candidate numbers (NOT final; see discovery.md section 2)")
# Feature bit: one pair, 256..511 so the feature field stays at most 64 bytes.
# The pick still walks 4-aligned blocks, as in draft 1, so the candidate is
# unchanged (448/449); the upper pair of the block (draft 1's factory_host) is
# free again, neither used nor reserved.
pick = h16("gazpacho feature bits")
bit_cands = []
step = 0
while len(bit_cands) < 3:
    base = 256 + 4 * ((pick + step) % 64)
    step += 1
    if any(b in KNOWN_BITS for b in range(base, base + 4)):
        continue
    bit_cands.append(base)
for base in bit_cands:
    print(f"  bit: factory_capable {base}/{base + 1} (advertise {base + 1});"
          f" features field with bit {base + 1} set = {(base + 1) // 8 + 1} bytes")
FC_ODD = bit_cands[0] + 1
assert FC_ODD == 449

# Onion payload types: one block of 64 above 65,600; odd types base+1, +3, ...
# Draft 2 appends three types; the first six are unchanged.
pick = h16("gazpacho onion payload types")
ON_BASE = 65_600 + 64 * (pick % 1024)
ON = {name: ON_BASE + 1 + 2 * i for i, name in enumerate(
    ["lobby_index_request", "lobby_index", "listing_request", "listing",
     "host_list_request", "host_list", "pool_request", "pool", "listing_not_held"])}
assert not set(ON.values()) & set(KNOWN_ONION)
print("  onion payload types:", ", ".join(f"{k} {v}" for k, v in ON.items()))
# node_announcement TLV for the withdrawn host card: odd, above 65,536. Reserved only.
CARD_TLV = 65_537 + 2 * h16("gazpacho host card tlv")
assert CARD_TLV % 2 == 1 and CARD_TLV not in KNOWN_NA_TLV
print("  node_announcement TLV type", CARD_TLV, "RESERVED (host card withdrawn in draft 2; never sent)")


def nostr_kind(label):
    k = 30000 + h16(label) % 10000
    while k in KNOWN_NOSTR:
        k += 1
    return k


NK_LISTING = nostr_kind("gazpacho nostr listing kind")
NK_CARD = nostr_kind("gazpacho nostr card kind")
print(f"  Nostr addressable kind: listing {NK_LISTING}; {NK_CARD} RESERVED (was the host card)")

# Native kinds: fixed by discovery.md section 6.3 in PROTOCOL.md's range 128..159.
K_INDEX_REQ, K_INDEX, K_LISTING_REQ, K_LISTING, K_HL_REQ, K_HL, K_BEACON, K_BFILTER = \
    129, 131, 133, 135, 137, 139, 141, 143
K_POOL_REQ, K_POOL = 145, 147                 # new in draft 2
K_SUMMARY, K_STORE_SYNC = 149, 151            # reserved: no format
K_OVERLAY_INIT, K_NOT_HELD = 153, 155         # new in draft 2
K_HOST_PROOFS = 157                           # reserved: no format
assert all(k % 2 == 1 and 128 <= k <= 159 for k in
           (K_POOL_REQ, K_POOL, K_SUMMARY, K_STORE_SYNC, K_OVERLAY_INIT, K_NOT_HELD, K_HOST_PROOFS))

# ---- shared test values ----------------------------------------------------
host_pub = compressed(host_sk)
coin_sk = test_key("host coin")
coin_q = xonly(coin_sk)                       # treated as the P2TR output key Q
coin_txid = hashlib.sha256(b"gazpacho test coin txid").digest()
coin_outpoint = coin_txid + u32(0)            # big-endian index, messages.md section 1
TIP = 290_000                                 # a signet height used by every vector
START = TIP
EXPIRY = TIP + 144
VALID_UNTIL = TIP + 1_008


def native(kind, records):
    """A whole Lightning message on the native carrier, scope all zero."""
    return u16(custom_type) + MAGIC + u16(kind) + bytes(32) + records


def onion_payload(ptype, records):
    """The one payload field inside the final hop's onionmsg_tlv."""
    return bigsize(ptype) + bigsize(len(records)) + records


# ---- D1: host card: WITHDRAWN in draft 2 (number reserved, no vector) --------
print("\n== D1: withdrawn (host card removed in draft 2)")

# ---- D2: coin anchor ---------------------------------------------------------
anchor_msg = chain + host_pub + coin_outpoint + u32(VALID_UNTIL)
anchor_digest = tagged_hash("gazpacho/anchor", anchor_msg)
anchor_sig = schnorr_sign(anchor_digest, coin_sk, AUX)
anchor = tlv([(4, coin_outpoint), (6, u32(VALID_UNTIL)), (8, anchor_sig)])
print("\n== D2: coin anchor (test coin; never for coins)")
print("coin secret = sha256('gazpacho test key: host coin') mod n; output key Q =", coin_q.hex())
print("outpoint txid = sha256('gazpacho test coin txid'), index 0; valid_until_height", VALID_UNTIL)
print("anchor_digest = TH('gazpacho/anchor', chain||host_key||outpoint||valid_until) =", anchor_digest.hex())
show("anchor record value", anchor)
# A borrowed coin: the same signature presented for another host key fails.
other_pub = compressed(test_key("other host"))
borrowed = tagged_hash("gazpacho/anchor", chain + other_pub + coin_outpoint + u32(VALID_UNTIL))
assert not schnorr_verify(borrowed, coin_q, anchor_sig)
print("the same anchor under another host key: signature fails (D11)")


def allowance(value, unit):
    """discovery.md section 9, rule A3."""
    if value < unit // 4:
        return 0
    return min(4, max(1, value // unit))


for v in (2_499, 2_500, 19_999, 20_000, 100_000):
    print(f"  signet anchor of {v} sat backs {allowance(v, 10_000)} open listing(s)")
assert [allowance(v, 10_000) for v in (2_499, 2_500, 19_999, 20_000, 100_000)] == [0, 1, 1, 2, 4]

# ---- D2t: a BIP 86 wallet coin as the anchor ---------------------------------
# A wallet's P2TR key-path coin has output key Q = P + t*G, with P the internal
# key (even y) and t = TH("TapTweak", x(P)). coin_sig is made with the tweaked
# secret. D2 used a secret directly as Q, which is also a valid P2TR output key.
int_sk = test_key("host coin internal")
P_pt = point_mul(G, int_sk)
d_even = int_sk if P_pt[1] % 2 == 0 else N - int_sk
t_tw = int.from_bytes(tagged_hash("TapTweak", P_pt[0].to_bytes(32, "big")), "big")
assert t_tw < N
tw_sk = (d_even + t_tw) % N
Q86 = xonly(tw_sk)
assert point_add(point_mul(G, d_even), point_mul(G, t_tw))[0].to_bytes(32, "big") == Q86
anchor86_sig = schnorr_sign(anchor_digest, tw_sk, AUX)
assert schnorr_verify(anchor_digest, Q86, anchor86_sig)
print("\n== D2t: BIP 86 coin anchor (same outpoint and statement as D2)")
print("internal secret = sha256('gazpacho test key: host coin internal') mod n; internal key P =",
      xonly(int_sk).hex())
print("tweak t = TH('TapTweak', x(P)) =", t_tw.to_bytes(32, "big").hex())
print("output key Q = P + tG =", Q86.hex(), "; script 5120 || Q")
print("coin_sig with the tweaked secret =", anchor86_sig.hex())

# ---- D3: signed card: WITHDRAWN in draft 2 (tag gazpacho/card reserved) ------
print("\n== D3: withdrawn (signed host card removed in draft 2)")

# ---- D4: the listing for lobby T1 -------------------------------------------
def listing_record(start, expiry, with_anchor=True, key=host_sk):
    recs = [(2, compressed(key)), (4, outer), (6, u32(start)), (8, u32(expiry))]
    if with_anchor:
        recs.append((10, anchor))
    body = tlv(recs)
    dg = tagged_hash("gazpacho/listing", body)
    return body + tlv([(240, schnorr_sign(dg, key, AUX))]), dg


listing, listing_digest = listing_record(START, EXPIRY)
print("\n== D4: listing of lobby T1, start", START, "expiry", EXPIRY, "with the coin anchor")
print("listing_id = outer_digest =", outer_digest.hex())
print("listing_digest = TH('gazpacho/listing', records before 240) =", listing_digest.hex())
show("listing", listing)
print("listing_sig =", listing[-64:].hex())
def withdrawal_record(listing_id, height, key=host_sk):
    """discovery.md 5.3: a signed tombstone, its own record and tag."""
    body = tlv([(2, compressed(key)), (4, listing_id), (6, u32(height))])
    dg = tagged_hash("gazpacho/withdrawal", body)
    return body + tlv([(240, schnorr_sign(dg, key, AUX))]), dg


WD_HEIGHT = TIP + 10
withdrawal, wd_digest = withdrawal_record(outer_digest, WD_HEIGHT)
print(f"== D4w: withdrawal of lobby T1 at height {WD_HEIGHT} (tag gazpacho/withdrawal)")
print("withdrawal_digest =", wd_digest.hex())
show("withdrawal record", withdrawal)
too_long, _ = listing_record(START, START + 1_009)
print("D4x refuse: expiry = start + 1009, listing_sig", too_long[-64:].hex())
# Size bound of discovery.md section 5: the sum of each record's maximum.
MAX_LISTING = (1 + 1 + 33) + (1 + 3 + 4096) + 6 + 6 + (1 + 3 + 600) + (2 + 64)
print("largest possible listing:", MAX_LISTING, "bytes")

# ---- D5: the queries ---------------------------------------------------------
idx_req = tlv([(2, chain)])
entry_t1 = outer_digest + u64(1794441600) + u8(2) + u64(100_000)
idx_body = tlv([(2, chain), (4, host_pub), (6, u32(TIP)), (8, entry_t1)])   # draft 2: no card
idx_digest = tagged_hash("gazpacho/index", idx_body)
index = idx_body + tlv([(240, schnorr_sign(idx_digest, host_sk, AUX))])
idx_msg = tlv([(2, index)])
lst_req = tlv([(2, chain), (4, outer_digest)])
lst_msg = tlv([(2, listing)])
unk_msg = tlv([(4, outer_digest)])          # draft 3: names the requested digest (Q4)
wdn_msg = tlv([(6, withdrawal)])            # draft 3: the host answers a withdrawn lobby so
print("\n== D5: queries for the test host (records; same bytes on both carriers)")
show("lobby_index_request records", idx_req)
print("index_digest = TH('gazpacho/index', records before 240) =", idx_digest.hex())
show("index record", index)
show("lobby_index records", idx_msg)
show("listing_request records", lst_req)
print(f"listing answer records: {len(lst_msg)} bytes = record 2 holding the D4 listing")
show("listing answer 'unknown' (record 4 = the requested outer_digest)", unk_msg)
print(f"listing answer 'withdrawn' (record 6 = D4w): {len(wdn_msg)} bytes")
show(f"native lobby_index_request (kind {K_INDEX_REQ})", native(K_INDEX_REQ, idx_req))
show(f"native listing_request (kind {K_LISTING_REQ})", native(K_LISTING_REQ, lst_req))
show(f"onion payload field, lobby_index_request (type {ON['lobby_index_request']}, candidate)",
     onion_payload(ON["lobby_index_request"], idx_req))
print("sizes: native lobby_index", len(native(K_INDEX, idx_msg)), "bytes; native listing",
      len(native(K_LISTING, lst_msg)), "bytes; onion listing payload field",
      len(onion_payload(ON["listing"], lst_msg)), "bytes")
assert native(K_LISTING, lst_msg).endswith(lst_msg) and onion_payload(ON["listing"], lst_msg).endswith(lst_msg)

# ---- D6: Nostr content -------------------------------------------------------
print("\n== D6: Nostr annex (content only; event ids depend on author and time)")
print(f"listing event kind {NK_LISTING} (candidate), d =", outer_digest.hex())
print("content (base64 of D4):")
b64 = base64.b64encode(listing).decode()
for i in range(0, len(b64), 76):
    print("    " + b64[i:i + 76])
print(f"content: {len(b64)} characters; no card event in draft 2 (kind {NK_CARD} reserved)")

# ---- D7 to D10: lobby beacon -------------------------------------------------
# Draft 2 added two PROPOSED filter fields, copied from the outer record:
# 12 profile (u8: 1 Safety, 2 Standard, 3 Starter; never 4 Circle) and
# 14 channel_sat (u64, at least 546). Draft 3: sequence = height x 16 + counter
# (discovery.md 8.1), so it survives a restore and cannot jump to 2^32 - 1.
BEACON_PROFILE, BEACON_CHANNEL = 2, 100_000


def seq_of(height, counter=0):
    assert 0 <= counter < 16
    return height * 16 + counter


def beacon(seq, digest=outer_digest, open_h=TIP, deadline_h=TIP + 144, key=host_sk,
           profile=BEACON_PROFILE, channel_sat=BEACON_CHANNEL):
    body = tlv([(2, compressed(key)), (4, digest), (6, u32(open_h)), (8, u32(deadline_h)),
                (10, u32(seq)), (12, u8(profile)), (14, u64(channel_sat))])
    bid = tagged_hash("gazpacho/beacon", body)
    return body + tlv([(240, schnorr_sign(bid, key, AUX))]), bid


S1 = seq_of(TIP, 0)
b1, b1_id = beacon(S1)
print(f"\n== D7: lobby beacon for lobby T1, open {TIP} deadline {TIP + 144} sequence {S1} (= {TIP} x 16 + 0),",
      "profile 2 (Standard), channel_sat 100000")
print("beacon_id = TH('gazpacho/beacon', records before 240) =", b1_id.hex())
show("beacon records", b1)
show(f"native lobby_beacon (kind {K_BEACON})", native(K_BEACON, b1))
S2 = seq_of(TIP + 10, 0)
b2, b2_id = beacon(S2, open_h=TIP, deadline_h=TIP)
print(f"== D8: the same lobby withdrawn at height {TIP + 10}: sequence {S2} (= {TIP + 10} x 16), "
      "deadline_height = open_height")
print("beacon_id =", b2_id.hex(), "; sig", b2[-64:].hex())
forged, _ = beacon(S1, key=test_key("other host"))
forged = b1[:35] + forged[35:]                # host id of the test host, signed by another key
assert not schnorr_verify(tagged_hash("gazpacho/beacon", forged[:-66]), host_pub[1:], forged[-64:])
print("== D9 (refuse): D7's records with the signature of key 'other host': signature fails")
bf_all = tlv([(2, chain), (4, u32(0)), (6, u32(0xFFFFFFFF))])
bf_off = tlv([(2, chain), (4, u32(0xFFFFFFFF)), (6, u32(0))])
print("== D10: beacon_filter")
show(f"native beacon_filter 'everything' (kind {K_BFILTER})", native(K_BFILTER, bf_all))
show("beacon_filter records 'nothing' (off)", bf_off)
# Seen-set and held-set bounds, discovery.md section 8.6 (draft 3 sizing: the
# seen-set also holds tombstones and every accepted id for 1,008 blocks).
for hosts in (10, 1_000, 10_000):
    entries = min(262_144, max(4_096, 64 * hosts))
    print(f"  seen-set for {hosts} factory-capable nodes in the graph: {entries} entries, {entries * 40} bytes")
print(f"  held set at 1000 hosts: at most 4 x 1000 x {len(b1)} = {4 * 1000 * len(b1)} bytes of live beacons")


def read_bigsize(b: bytes, i: int):
    if b[i] < 0xfd:
        return b[i], i + 1
    n = {0xfd: 2, 0xfe: 4, 0xff: 8}[b[i]]
    return int.from_bytes(b[i + 1:i + 1 + n], "big"), i + 1 + n


def read_tlv(b: bytes) -> dict:
    out, i, last = {}, 0, -1
    while i < len(b):
        t, i = read_bigsize(b, i)
        ln, i = read_bigsize(b, i)
        assert t > last and i + ln <= len(b)
        out[t], i, last = b[i:i + ln], i + ln, t
    return out


# ---- The reference reader: discovery.md 8.3 to 8.6, in arrival order -------
UNIT_SIGNET = 10_000


class Reader:
    """A minimal relay that runs B1 to B10 in order (draft 4). Signatures are
    checked for real. graph: {host point: (half-capacity sat, oldest channel age)}.
    Draft 4 adds: the pending pool for beacons ahead of this node's tip,
    re-offered on each new block (R-P1 to R-P3); the arrival-rate cap (B9 b);
    the tombstone cap (B10); and B3's full shape checks."""

    KNOWN = {2, 4, 6, 8, 10, 12, 14, 240}

    def __init__(self, tip, graph, unit=UNIT_SIGNET):
        self.tip, self.graph, self.unit = tip, graph, unit
        self.seen = set()
        self.held = {}          # (host, digest) -> (seq, bid, withdrawn, open_h, deadline_h, rec)
        self.seqs = {}          # host -> {seq}
        self.arrivals = {}      # host -> [tip at acceptance of each new number, relayed path]
        self.orphans = []
        self.pending = []       # (link, time, rec)
        self.relayed = []
        self.lobbies = set()    # (host, digest) of every live beacon accepted (E3)
        self.synced = False     # draft 4.1, E1: a node not behind holds at most 12 blocks ahead
        self.clock = 0

    def set_tip(self, tip):
        """A new block: re-offer pending beacons (R-P2). Returns their results."""
        self.tip = tip
        again, self.pending = self.pending, []
        return [self.offer(rec, link) for link, _, rec in again]

    def offer(self, rec, link="l0", from_pool=False):
        r = read_tlv(rec)
        host, dg = r[2], r[4]
        open_h, dl = int.from_bytes(r[6], "big"), int.from_bytes(r[8], "big")
        seq = int.from_bytes(r[10], "big")
        bid = tagged_hash("gazpacho/beacon", rec[:-66])
        if (not set(r) >= self.KNOWN or any(t % 2 == 0 and t not in self.KNOWN for t in r)
                or r[12][0] not in (1, 2, 3) or int.from_bytes(r[14], "big") < 546
                or dl < open_h or dl > open_h + 1_008):          # B3 (Ignore)
            return "ignore:B3"
        if bid in self.seen:                                      # B4
            return "ignore:dup"
        if not schnorr_verify(bid, host[1:], r[240]):             # B5: never seen
            return "reject:B5"
        withdrawal = dl == open_h
        h = seq >> 4
        if h < open_h:
            return "ignore:B6"
        if open_h > self.tip + 6 or h > self.tip + 6:             # B6: ahead
            ahead = 12 if self.synced else 144                    # E1
            if h > self.tip + ahead or open_h > self.tip + ahead:
                return "ignore:B6"                                # too far ahead: not pending
            g0 = self.graph.get(host)                             # E1: price first if known
            if g0 is not None and (g0[1] < 144 or allowance(g0[0], self.unit) == 0):
                return "ignore:B7"
            self.clock += 1
            mine_l = [x for x in self.pending if x[0] == link]
            if len(mine_l) >= 8:
                self.pending.remove(mine_l[0])                    # that link's oldest
            if len(self.pending) >= 64:                           # oldest of the link holding most
                counts = {}
                for x in self.pending:
                    counts[x[0]] = counts.get(x[0], 0) + 1
                worst = max(counts, key=lambda l: (counts[l], -min(x[1] for x in self.pending if x[0] == l)))
                self.pending.remove(min((x for x in self.pending if x[0] == worst), key=lambda x: x[1]))
            self.pending.append((link, self.clock, rec))
            return "pending"
        if withdrawal and open_h + 1_008 <= self.tip:
            return "ignore:B6"
        if not withdrawal and dl <= self.tip:
            return "ignore:B6"
        g = self.graph.get(host)                                  # B7
        if g is None:
            self.orphans.append(rec)
            return "orphan"
        cap, age = g
        allow = allowance(cap, self.unit) if age >= 144 else 0
        if allow == 0:
            return "ignore:B7"
        old = self.held.get((host, dg))                           # B8 a
        if old is not None:
            if old[2] and not withdrawal:
                return "ignore:B8a"                               # a tombstone is final
            if seq <= old[0]:
                if not (seq == old[0] and bid < old[1]):
                    return "ignore:B8a"
        for (hh, d2), v in list(self.held.items()):               # B8 b, other lobby
            if hh == host and d2 != dg and v[0] == seq:
                if bid < v[1]:
                    del self.held[(hh, d2)]
                else:
                    return "ignore:B8b"
        mine = self.seqs.setdefault(host, set())
        arr = self.arrivals.setdefault(host, [])
        if seq not in mine:
            hs = sorted([s >> 4 for s in mine] + [h])             # B9 a: by height part
            for lo in range(h - 143, h + 1):
                if sum(1 for x in hs if lo <= x < lo + 144) > 8:
                    return "ignore:B9"
            if not from_pool and sum(1 for t in arr if t > self.tip - 144) >= 8:
                return "ignore:B9"                                # B9 b: by arrival
        if withdrawal:                                            # B10, E3: only orphan tombstones capped
            capped = (host, dg) not in self.lobbies
            same = sorted((v[0], k) for k, v in self.held.items()
                          if k[0] == host and v[2] and k[1] != dg and k not in self.lobbies)
            limit = allow + 4
        else:
            capped = True
            same = sorted((v[0], k) for k, v in self.held.items()
                          if k[0] == host and not v[2] and k[1] != dg)
            limit = allow
        if capped and len(same) >= limit:
            if seq < same[0][0]:
                return "ignore:B10"
            del self.held[same[0][1]]
        self.held[(host, dg)] = (seq, bid, withdrawal, open_h, dl, rec)
        if not withdrawal:
            self.lobbies.add((host, dg))
        relay = True
        if seq not in mine:
            mine.add(seq)
            if from_pool:                                         # E2: relay a pool-page number
                relay = sum(1 for t in arr if t > self.tip - 144) < 8   # only if it passes B9 (b)
            if relay:
                arr.append(self.tip)
        self.seen.add(bid)
        if relay:
            self.relayed.append(bid)
        return "tombstone" if withdrawal else "held"

    def live(self, host):
        return sorted(v[0] for k, v in self.held.items() if k[0] == host and not v[2])

    def tombs(self, host):
        return sorted(v[0] for k, v in self.held.items() if k[0] == host and v[2])

    def pending_ids(self):
        return [tagged_hash("gazpacho/beacon", x[2][:-66]) for x in self.pending]

    def pool(self):
        """PL1: live beacons and tombstones."""
        return [k for k in self.held]


def relay_to(src, dst, known, link="a"):
    """RL1 and RL2 between two readers: send every held beacon of src that dst
    is not known to have. known: the beacon ids already sent on this link."""
    out = []
    for v in list(src.held.values()):
        if v[1] in known:
            continue
        known.add(v[1])
        out.append(dst.offer(v[5], link))
    return out


class PoolServer:
    """discovery.md 11.4, PL1 to PL3 (draft 4), over one reader.
    Cursor = (host_id, sequence); a new request may carry `after` (a scout)."""

    def __init__(self, reader):
        self.r, self.tokens, self.new_on = reader, {}, {}

    def answer(self, conn, now, after=None, token=None, profiles=None, crange=None, max_entries=356):
        if token is not None:
            t = self.tokens.pop(token, None)                      # one use
            if t is None or t[0] != conn or t[1] != after or now - t[2] > 60:
                return "dropped"
        else:
            last = self.new_on.get(conn)                          # one new request an hour
            if last is not None and now - last < 3_600:
                return "dropped"
            self.new_on[conn] = now
        rows = []
        for v in self.r.held.values():
            rec = v[5]
            if beacon_matches(rec, profiles, crange):             # tombstones filtered too
                rows.append(((read_tlv(rec)[2], v[0]), rec))
        rows.sort(key=lambda x: x[0])
        if after is not None:
            rows = [x for x in rows if x[0] > after]
        page, rest = rows[:max_entries], rows[max_entries:]
        nxt = page[-1][0] if rest else None
        tok2 = None
        if nxt is not None:
            tok2 = hashlib.sha256(b"tok" + repr((conn, now, nxt)).encode()).digest()[:8]
            self.tokens[tok2] = (conn, nxt, now)
        return [x[1] for x in page], nxt, tok2


GRAPH = {host_pub: (100_000, 1_008)}       # half-capacity 100,000 sat on signet: allowance 4

# ---- D12: five beacons of one host, in arrival order ------------------------
rd = Reader(TIP + 4, GRAPH)
for c in range(5):
    rec, _ = beacon(seq_of(TIP + c), digest=hashlib.sha256(b"lobby %d" % c).digest(), open_h=TIP + c)
    assert rd.offer(rec) == "held"
assert rd.live(host_pub) == [seq_of(TIP + c) for c in range(1, 5)]
print("\n== D12 (run in arrival order): five beacons, heights 290000 to 290004, one per lobby:"
      " the fifth evicts the first; held = the last four")

# ---- D20: churn, in both orders (finding 1) -----------------------------------
# An attacker sends 12 new numbers for 12 lobbies, all inside one 144-block
# window, in three orders. Draft 2's rules relayed every one of them after a
# first sequence of 2^32 - 1.
def churn2(pairs):
    r = Reader(TIP + 6, GRAPH)
    res = []
    for h, c in pairs:
        rec, _ = beacon(seq_of(h, c), digest=hashlib.sha256(b"c2 %d %d" % (h, c)).digest(),
                        open_h=TIP, deadline_h=TIP + 144)
        res.append(r.offer(rec))
    return res, r


ascending = [(TIP + i, 0) for i in range(6)] + [(TIP + 6, c) for c in range(6)]
descending = list(reversed(ascending))
desc_asc = [(TIP + 6, 5 - c) for c in range(6)] + [(TIP + i, 0) for i in range(6)]
huge, _ = beacon(0xFFFFFFFF, digest=hashlib.sha256(b"huge").digest())
r_h = Reader(TIP, GRAPH)
assert r_h.offer(huge) == "ignore:B6"
res_up, r_up = churn2(ascending)
assert len(r_up.relayed) == 8 and res_up.count("ignore:B9") == 4
counts = []
for order in (ascending, descending, desc_asc):
    res, r = churn2(order)
    assert len(r.relayed) <= 8 and len(r.seqs[host_pub]) <= 8
    counts.append(len(r.relayed))
print("== D20 (finding 1): sequence 2^32 - 1 is ignored (B6: its height part is far ahead)."
      " 12 new numbers for 12 lobbies in one 144-block window: ascending, descending, and"
      " descending-then-ascending; relayed", counts, "(never more than 8; ascending: 8 held, 4 ignored by B9)")

# ---- D21: withdrawal first; resurrection by a relay; catch-up (finding 3) ---
r1 = Reader(TIP + 10, GRAPH)
assert r1.offer(b2) == "tombstone"             # D8 before D7
assert r1.offer(b1) == "ignore:B8a"            # D7 afterwards, from any relay
assert (host_pub, outer_digest) in r1.pool()   # the tombstone is in pool answers
r2 = Reader(TIP + 10, GRAPH)
assert r2.offer(b1) == "held"
assert r2.offer(b2) == "tombstone" and r2.live(host_pub) == []
assert r2.offer(b1) == "ignore:dup"
print("== D21 (finding 3): D8 then D7: D7 ignored, the tombstone is held and served in pool;"
      " D7 then D8: the lobby is withdrawn; D7 resent by a relay: ignored")

# ---- D22: a node behind the tip does not mark beacons seen (finding 3) ----
r3 = Reader(TIP - 10, GRAPH)
assert r3.offer(b1) == "pending" and b1_id not in r3.seen
assert r3.set_tip(TIP) == ["held"]
r4 = Reader(TIP, {})
assert r4.offer(b1) == "orphan" and b1_id not in r4.seen
r4.graph = GRAPH
assert r4.offer(r4.orphans.pop()) == "held"
cheap = Reader(TIP, {host_pub: (2_499, 1_008)})
assert cheap.offer(b1) == "ignore:B7"
young = Reader(TIP, {host_pub: (100_000, 143)})
assert young.offer(b1) == "ignore:B7"
print("== D22 (finding 3, 4): a node 10 blocks behind holds D7 pending without marking it seen,"
      " and accepts it at its next block (R-P2); an orphan is accepted once the host's gossip arrives;"
      " a host with 2,499 sat of half-capacity, or a channel 143 blocks old, is below the beacon price (B7)")

# ---- D23: the listing reader: tombstones and the per-host cap (finding 2) ---
def show_listings(records, tip, unit=UNIT_SIGNET):
    """discovery.md 5.2 and 5.3: returns the listing_ids shown, in order."""
    tomb, lst = set(), {}
    for kind, rec in records:
        r = read_tlv(rec)
        if kind == "w":
            dg = tagged_hash("gazpacho/withdrawal", rec[:-66])
            hgt = int.from_bytes(r[6], "big")
            if schnorr_verify(dg, r[2][1:], r[240]) and hgt <= tip + 6 and tip < hgt + 1_014:
                tomb.add((r[2], r[4]))
            continue
        dg = tagged_hash("gazpacho/listing", rec[:-66])
        if not schnorr_verify(dg, r[2][1:], r[240]):
            continue
        st, ex = int.from_bytes(r[6], "big"), int.from_bytes(r[8], "big")
        lid = tagged_hash("gazpacho/terms/outer", r[4])
        if not (st <= tip + 6 and st <= ex <= st + 1_008 and tip < ex):
            continue
        cur = lst.get((r[2], lid))
        if cur is None or (ex, dg) < (cur[1], cur[2]):
            lst[(r[2], lid)] = (st, ex, dg)
    shown = {}
    for (hk, lid), (st, ex, dg) in lst.items():
        if (hk, lid) in tomb:
            continue
        shown.setdefault(hk, []).append((st, lid))
    out = []
    for hk, v in shown.items():
        v.sort(key=lambda x: (-x[0], x[1]))            # latest start first
        out += [lid for _, lid in v[:4]]
    return out


L_T1 = ("l", listing)
W_T1 = ("w", withdrawal)
assert show_listings([L_T1, W_T1], TIP + 10) == []
assert show_listings([W_T1, L_T1], TIP + 10) == []
assert show_listings([L_T1], TIP + 10) == [outer_digest]
other_wd, _ = withdrawal_record(outer_digest, WD_HEIGHT, key=test_key("other host"))
assert show_listings([L_T1, ("w", other_wd)], TIP + 10) == [outer_digest]


def lobby_outer(i):
    recs = [x for x in outer_records if x[0] != 6] + [(6, hashlib.sha256(b"salt %d" % i).digest()[:16])]
    return tlv(sorted(recs))


def signed_listing(o, start, expiry):
    body = tlv([(2, host_pub), (4, o), (6, u32(start)), (8, u32(expiry))])
    dg = tagged_hash("gazpacho/listing", body)
    return body + tlv([(240, schnorr_sign(dg, host_sk, AUX))])


old = [("l", signed_listing(lobby_outer(i), TIP, TIP + 1_008)) for i in range(4)]
new_o = lobby_outer(9)
new = ("l", signed_listing(new_o, TIP + 100, TIP + 244))
seen_ids = show_listings(old + [new], TIP + 101)
assert tagged_hash("gazpacho/terms/outer", new_o) in seen_ids and len(seen_ids) == 4
tombs = [("w", withdrawal_record(tagged_hash("gazpacho/terms/outer", lobby_outer(i)), TIP + 50)[0])
         for i in range(4)]
assert show_listings(old + tombs + [new], TIP + 101) == [tagged_hash("gazpacho/terms/outer", new_o)]
print("\n== D23 (finding 2): D4 and D4w in either order: nothing shown; a withdrawal signed by"
      " another key: ignored. A replay of four old listings (start 290000) beside the host's new"
      " lobby (start 290100): the new lobby is shown (latest start wins the cap); with the four"
      " old lobbies' withdrawals: only the new lobby is shown")

# ---- D13: overlay_init, the lobby store flag ---------------------------------
oi_store = tlv([(2, chain), (4, u8(1))])
oi_relay = tlv([(2, chain), (4, u8(0))])
oi_client = tlv([(2, chain), (4, u8(0)), (5, u8(1))])
print(f"\n== D13: overlay_init (kind {K_OVERLAY_INIT}), sent once per connection before any beacon")
show(f"native overlay_init, store = 1 (kind {K_OVERLAY_INIT})", native(K_OVERLAY_INIT, oi_store))
show("overlay_init records, store = 0 (relay only)", oi_relay)
show("D13c overlay_init records, light client (store = 0, client = 1)", oi_client)

# ---- D14: pool_request ---------------------------------------------------------
PROFILE_BITS_STANDARD = 1 << (2 - 1)          # bit (profile - 1): Standard = bit 1
pr = tlv([(2, chain), (3, u8(PROFILE_BITS_STANDARD)), (5, rng(50_000, 200_000))])
pr_all = tlv([(2, chain)])
print(f"\n== D14: pool_request (kind {K_POOL_REQ}): Standard only, channel_sat 50000..200000")
show("pool_request records", pr)
show(f"native pool_request (kind {K_POOL_REQ})", native(K_POOL_REQ, pr))
show(f"onion payload field, pool_request (type {ON['pool_request']}, candidate)",
     onion_payload(ON["pool_request"], pr))
show("pool_request records, no filter (everything)", pr_all)
assert native(K_POOL_REQ, pr).endswith(pr) and onion_payload(ON["pool_request"], pr).endswith(pr)


def beacon_matches(rec: bytes, profiles=None, crange=None) -> bool:
    """discovery.md section 11.4: the pool filter. rec is a beacon's records."""
    r = read_tlv(rec)
    prof, chan = r[12][0], int.from_bytes(r[14], "big")
    if profiles is not None and not (profiles >> (prof - 1)) & 1:
        return False
    if crange is not None and not (crange[0] <= chan <= crange[1]):
        return False
    return True


assert beacon_matches(b1, PROFILE_BITS_STANDARD, (50_000, 200_000))
b_starter, _ = beacon(seq_of(TIP, 1), digest=hashlib.sha256(b"starter lobby").digest(), profile=3)
assert not beacon_matches(b_starter, PROFILE_BITS_STANDARD, (50_000, 200_000))
b_big, _ = beacon(seq_of(TIP, 2), digest=hashlib.sha256(b"big lobby").digest(), channel_sat=1_000_000)
assert not beacon_matches(b_big, PROFILE_BITS_STANDARD, (50_000, 200_000))
print("  filter check: D7 matches; a Starter beacon and a 1,000,000-sat beacon do not")

# ---- D15: pool answer -----------------------------------------------------------
pool = tlv([(2, chain), (4, u16(len(b1)) + b1)])
print(f"\n== D15: pool (kind {K_POOL}) answering D14 with the one matching beacon, D7; no 'next' record")
show("pool records", pool)
print(f"native pool {len(native(K_POOL, pool))} bytes; onion payload field "
      f"{len(onion_payload(ON['pool'], pool))} bytes")
per_entry = 2 + len(b1)
print(f"  one entry = {per_entry} bytes; a 30,000-byte onion page holds {(30_000 - 34 - 4 - 35 - 10) // per_entry}"
      f" beacons; a 60,000-byte native page {(60_000 - 34 - 4 - 35 - 10) // per_entry};"
      f" a 1,366-byte onion holds {(1_100 - 34 - 4 - 35 - 10) // per_entry}")
tok = hashlib.sha256(b"gazpacho test pool token").digest()[:8]
pr_next = tlv([(2, chain), (7, host_pub + u32(S1)), (9, tok)])
print("== D15b: a continuation pool_request: after = test host key and D7 sequence, token = sha256('gazpacho test pool token')[0:8]")
show("pool_request records (continuation)", pr_next)
pr_scout = tlv([(2, chain), (7, host_pub + u32(0)), (11, u16(64))])
print("== D15c: a scout pool_request: a new request with after (test host key, 0) and max_entries 64, no token")
show("pool_request records (scout)", pr_scout)

# ---- D24: back-dated sequences and orphan tombstones (draft 3 review N4) ---
GRAPH1 = {host_pub: (10_000, 1_008)}       # allowance 1 on signet
T_LATE = TIP + 1_000
r24 = Reader(T_LATE, GRAPH1)
res24 = []
BACK = [beacon(seq_of(TIP + 18 * i), digest=hashlib.sha256(b"back %d" % i).digest(),
               open_h=TIP, deadline_h=TIP + 1_008)[0] for i in range(56)]
for rec in BACK:
    res24.append(r24.offer(rec))
assert len(r24.relayed) <= 8 and res24.count("ignore:B9") >= 48
r24t = Reader(T_LATE, GRAPH1)
TOMBS = [beacon(seq_of(TIP + 18 * i), digest=hashlib.sha256(b"tomb %d" % i).digest(),
                open_h=TIP, deadline_h=TIP)[0] for i in range(56)]
for rec in TOMBS:
    r24t.offer(rec, from_pool=True)            # asked-for page: no arrival cap; B9 a and B10 still apply
assert len(r24t.tombs(host_pub)) <= 1 + 4
r24r = Reader(T_LATE, GRAPH1)
for rec in TOMBS:
    r24r.offer(rec)
assert len(r24r.relayed) <= 8
print(f"\n== D24 (review 2, N4): one host with allowance 1, 56 beacons back-dated one every 18 blocks,"
      f" offered at tip {T_LATE}: {len(r24.relayed)} relayed (draft 3: 56). 56 withdrawals for unknown"
      f" lobbies: {len(r24r.relayed)} relayed; from asked-for pool pages, {len(r24t.tombs(host_pub))}"
      " tombstones held (allowance + 4)")

# ---- D25: a node behind the tip gets the beacon again (N7) ------------------
ra, rb, rc = Reader(TIP, GRAPH), Reader(TIP - 10, GRAPH), Reader(TIP, GRAPH)
assert ra.offer(b1) == "held"
k_ab, k_bc = set(), set()
assert relay_to(ra, rb, k_ab) == ["pending"]
assert relay_to(ra, rb, k_ab) == []           # RL2: never sent twice on one link
assert relay_to(rb, rc, k_bc) == []           # pending beacons are not relayed
assert rb.set_tip(TIP) == ["held"]            # R-P2: re-offered on a new block
assert relay_to(rb, rc, k_bc) == ["held"]
print("== D25 (review 2, N7): D7 reaches a node 10 blocks behind: held pending, not relayed, never"
      " resent on that link; at the next block it is accepted from the pending pool and relayed on")

# ---- D26: pool paging, scouts, tokens, tombstone filter (N2, N4) -----------
keys26 = [test_key("pool host %d" % i) for i in range(6)]
graph26 = {compressed(k): (100_000, 1_008) for k in keys26}
r26 = Reader(TIP + 10, graph26)
for i, k in enumerate(keys26):
    d_live = hashlib.sha256(b"p live %d" % i).digest()
    d_gone = hashlib.sha256(b"p gone %d" % i).digest()
    prof = 3 if i == 0 else 2
    assert r26.offer(beacon(seq_of(TIP, 0), digest=d_live, key=k, profile=prof)[0], from_pool=True) == "held"
    assert r26.offer(beacon(seq_of(TIP + 1, 0), digest=d_gone, key=k, open_h=TIP, deadline_h=TIP,
                            profile=prof)[0], from_pool=True) == "tombstone"
srv = PoolServer(r26)
mid = (sorted(compressed(k) for k in keys26)[2], 0)
scout = srv.answer("scout", 0, after=mid, max_entries=4)
assert scout != "dropped" and len(scout[0]) == 4                    # N2: a scout's random `after`
got, after, token, now = [], None, None, 0
while True:
    ans = srv.answer("c1", now, after=after, token=token, max_entries=5)
    assert ans != "dropped"
    page, after, token = ans
    got += page
    now += 10
    if after is None:
        break
assert len(got) == 12 and len(set(got)) == 12                     # every entry once, hosts split across pages
again = srv.answer("c2", 0, max_entries=5)
assert srv.answer("c2", 5, after=again[1], token=again[2], max_entries=5) != "dropped"
assert srv.answer("c2", 6, after=again[1], token=again[2], max_entries=5) == "dropped"   # one use
late = srv.answer("c3", 0, max_entries=5)
assert srv.answer("c3", 61, after=late[1], token=late[2]) == "dropped"                 # 60 s
assert srv.answer("c1", 100) == "dropped"                                              # one new an hour
std = PoolServer(r26).answer("c4", 0, profiles=PROFILE_BITS_STANDARD)
assert len(std[0]) == 10                                            # tombstones are filtered too
print("== D26 (review 2, N2, N4): 6 hosts, each 1 live beacon and 1 tombstone: a scout's new request"
      " with a random `after` and no token is answered; paging 5 at a time returns all 12 entries once,"
      " splitting hosts across pages; a reused token, a token older than 60 s, and a second new"
      " request within the hour are dropped; a Standard-only filter drops the Starter host's beacon"
      " and its tombstone")

# ---- D27: Tor budgets per connection, served in turn (N1) --------------------
def tor_budget(per_connection, seconds=30):
    """H2 for Tor: 8 lobby_index_requests per 10 s in total. Draft 3 shared one
    budget first come, first served; draft 4 serves connections in turn, at
    most 1 per connection per 10 s. One attacker sends 10 a second from t = 0;
    one honest wallet asks once at t = 0.5. Returns the time it is answered."""
    queue = []
    for t10 in range(seconds * 10):
        t = t10 / 10
        queue.append(("attacker", t))
        if t10 == 50:
            queue.append(("honest", t))
    served, used, last = None, {}, {}
    for w in range(0, seconds, 10):
        budget = 8
        waiting = [q for q in queue if q[1] < w + 10 and q not in used]
        if per_connection:
            order, seenc = [], set()
            for q in waiting:
                if q[0] not in seenc and last.get(q[0], -99) <= w - 10:
                    order.append(q)
                    seenc.add(q[0])
        else:
            order = waiting
        for q in order[:budget]:
            used[q] = True
            last[q[0]] = w
            if q[0] == "honest":
                served = max(q[1], w)
        if served is not None:
            return served
    return None


assert tor_budget(False) is None
assert tor_budget(True) is not None and tor_budget(True) <= 30
print("== D27 (review 2, N1): one Tor attacker at 10 index requests a second and one honest Tor"
      " wallet: draft 3's shared Tor budget never answers the wallet in 30 s; draft 4 answers it"
      f" at t = {tor_budget(True)} s")

# ---- D28: pending pool against junk (confirmation review E1) ---------------
r28 = Reader(TIP, {host_pub: (100_000, 1_008), compressed(test_key("unpriced")): (2_499, 1_008)})
honest_ahead, _ = beacon(seq_of(TIP + 10), open_h=TIP + 10, deadline_h=TIP + 154)
assert r28.offer(honest_ahead, "good") == "pending"
junk_key = test_key("junk host")
for j in range(9):
    for n in range(8):
        rec, _ = beacon(seq_of(TIP + 10), digest=hashlib.sha256(b"junk %d %d" % (j, n)).digest(),
                        open_h=TIP + 10, deadline_h=TIP + 154, key=junk_key)
        assert r28.offer(rec, "j%d" % j) == "pending"
assert len(r28.pending) == 64
assert tagged_hash("gazpacho/beacon", honest_ahead[:-66]) in r28.pending_ids()
unpriced, _ = beacon(seq_of(TIP + 10), open_h=TIP + 10, deadline_h=TIP + 154, key=test_key("unpriced"))
assert r28.offer(unpriced, "j0") == "ignore:B7"
r28s = Reader(TIP, GRAPH)
r28s.synced = True
far, _ = beacon(seq_of(TIP + 100), open_h=TIP + 100, deadline_h=TIP + 244)
assert r28s.offer(far, "j0") == "ignore:B6"
print("\n== D28 (confirmation review E1): one honest beacon 10 blocks ahead from link 'good', then 72 junk"
      " beacons from an unknown host over 9 links: the pending pool holds 64 and the honest beacon"
      " survives (eviction from the link holding most); a priced-out known host is ignored at B7"
      " before pending; a synced node does not hold a beacon 100 blocks ahead")

# ---- D29: pool pages are not relayed past the arrival cap (E2) -------------
r29 = Reader(T_LATE, GRAPH1)
for rec in BACK:
    r29.offer(rec, from_pool=True)
assert len(r29.relayed) <= 8 and len(r29.live(host_pub)) == 1
assert len(r24t.relayed) <= 8
print("== D29 (E2): the 56 back-dated beacons of D24 arriving in an asked-for pool page: accepted"
      f" (the newest held), {len(r29.relayed)} relayed (draft 4: 56); the 56 orphan withdrawals:"
      f" {len(r24t.relayed)} relayed, {len(r24t.tombs(host_pub))} held")

# ---- D30: tombstones of beacons this node held are never evicted (E3) ------
r30 = Reader(TIP, GRAPH1)
OPENED = []
for day in range(6):
    hgt = TIP + 144 * day
    r30.tip = hgt + 1
    d30 = hashlib.sha256(b"daily lobby %d" % day).digest()
    live30, _ = beacon(seq_of(hgt, 0), digest=d30, open_h=hgt, deadline_h=hgt + 1_008)
    gone30, _ = beacon(seq_of(hgt + 1, 0), digest=d30, open_h=hgt, deadline_h=hgt)
    assert r30.offer(live30) == "held"
    assert r30.offer(gone30) == "tombstone"
    OPENED.append(live30)
assert len(r30.tombs(host_pub)) == 6
assert r30.offer(OPENED[0]) == "ignore:dup"
r30.seen.clear()
assert r30.offer(OPENED[0]) == "ignore:B8a"
print("== D30 (E3): a host with allowance 1 opens and withdraws one lobby a day for 6 days: all 6"
      " tombstones are kept (they withdraw beacons this node held), and day 1's beacon offered"
      " again, even after the seen-set lost it, is ignored by its tombstone")

# ---- D16: listing_not_held ---------------------------------------------------------
nh = tlv([(2, chain), (4, outer_digest)])
print(f"\n== D16: listing_not_held (kind {K_NOT_HELD}): a store peer does not hold T1's listing")
show(f"native listing_not_held (kind {K_NOT_HELD})", native(K_NOT_HELD, nh))

# ---- D17: two valid beacons, one host, one sequence, run in both orders ----
bx, bx_id = beacon(S1, digest=hashlib.sha256(b"lobby 2").digest())
keep = min(b1_id, bx_id)
for first, second in ((b1, bx), (bx, b1)):
    rr = Reader(TIP, GRAPH)
    rr.offer(first)
    rr.offer(second)
    kept = [v[1] for v in rr.held.values()]
    assert kept == [keep]
print("\n== D17 (run in both orders): D7 and a beacon for lobby sha256('lobby 2'), both sequence", S1)
print("  other beacon_id =", bx_id.hex())
print("  kept everywhere (lower beacon_id):", "D7" if keep == b1_id else "the other", keep.hex())


# ---- D18: orphan pool bounds -------------------------------------------------
def orphan_pool(arrivals, per_link=8, total=64):
    """discovery.md section 8.4. arrivals: list of (time_s, link). Returns the
    pool as {link: [times]} after eviction (oldest from the link holding most)."""
    pool = {}
    for t, link in arrivals:
        pool = {l: [x for x in ts if t - x < 1_200] for l, ts in pool.items()}   # 20 minutes
        pool.setdefault(link, []).append(t)
        if len(pool[link]) > per_link:
            pool[link].pop(0)
        while sum(len(v) for v in pool.values()) > total:
            worst = max(pool, key=lambda l: (len(pool[l]), -min(pool[l])))
            pool[worst].pop(0)
    return pool


p = orphan_pool([(i, "a") for i in range(10)])
assert len(p["a"]) == 8 and p["a"][0] == 2
p = orphan_pool([(i, l) for i, l in enumerate([f"l{k}" for k in range(9) for _ in range(8)])])
assert sum(len(v) for v in p.values()) == 64
p20 = orphan_pool([(0, "a"), (1_199, "b"), (1_200, "b")])
assert "a" not in p20 or p20["a"] == []
print("\n== D18: orphan pool: 10 orphans on one link keep the last 8; 72 orphans over 9 links keep 64;"
      " an orphan 20 minutes old is gone")

# ---- D19: host_list_request naming keys ---------------------------------------
hlr = tlv([(2, chain), (5, host_pub)])
print(f"\n== D19: host_list_request (kind {K_HL_REQ}) asking only for the test host")
show(f"native host_list_request (kind {K_HL_REQ})", native(K_HL_REQ, hlr))


# ===================================================== storage-encryption.md =====
# Section E, draft 3 (2026-11-12). Storage encryption: the passphrase key (Argon2id,
# RFC 9106), subkeys (HKDF-SHA256, RFC 5869), XChaCha20-Poly1305 (RFC 8439 with
# draft-irtf-cfrg-xchacha-03) with hedged nonces, the key file, the encrypted journal,
# the guard file, the mark file, the export, the watch bundle, the penalty file and the
# attempts file; and local-api.md's request digest (E15). Draft 3 changed E9 (the guard
# lost its high-water mark to the mark file, E9m, new), E10 (it carries that guard), E14
# (a counter) and added E13p and E15. Neither Argon2id nor XChaCha20-Poly1305 is in the
# Python standard library, so both are written out below from their specifications
# and checked against the published vectors (E0) before anything is printed. Like the
# BIP 340 code above they are slow, NOT constant time, and for vectors only. The
# implementation uses libsodium; its results must equal these (storage-encryption.md
# section 15). E2r, at the real parameters, runs only with --slow (about 30 minutes).
import hmac
import struct
import sys
import unicodedata

M64 = (1 << 64) - 1
M32 = (1 << 32) - 1


# ------------------------------------------------ ChaCha20, RFC 8439 ---------
def _rotl32(v, c):
    return ((v << c) & M32) | (v >> (32 - c))


def _qr(s, a, b, c, d):
    s[a] = (s[a] + s[b]) & M32; s[d] = _rotl32(s[d] ^ s[a], 16)
    s[c] = (s[c] + s[d]) & M32; s[b] = _rotl32(s[b] ^ s[c], 12)
    s[a] = (s[a] + s[b]) & M32; s[d] = _rotl32(s[d] ^ s[a], 8)
    s[c] = (s[c] + s[d]) & M32; s[b] = _rotl32(s[b] ^ s[c], 7)


def _rounds(s):
    for _ in range(10):
        _qr(s, 0, 4, 8, 12); _qr(s, 1, 5, 9, 13); _qr(s, 2, 6, 10, 14); _qr(s, 3, 7, 11, 15)
        _qr(s, 0, 5, 10, 15); _qr(s, 1, 6, 11, 12); _qr(s, 2, 7, 8, 13); _qr(s, 3, 4, 9, 14)


_SIGMA = struct.unpack("<4I", b"expand 32-byte k")


def chacha20_block(key, counter, nonce12):
    init = list(_SIGMA) + list(struct.unpack("<8I", key)) + [counter] + list(struct.unpack("<3I", nonce12))
    s = init[:]
    _rounds(s)
    return struct.pack("<16I", *[(s[i] + init[i]) & M32 for i in range(16)])


def chacha20_xor(key, counter, nonce12, data):
    out = bytearray()
    for i in range(0, len(data), 64):
        ks = chacha20_block(key, counter + i // 64, nonce12)
        out += bytes(a ^ b for a, b in zip(data[i:i + 64], ks))
    return bytes(out)


def hchacha20(key, nonce16):
    s = list(_SIGMA) + list(struct.unpack("<8I", key)) + list(struct.unpack("<4I", nonce16))
    _rounds(s)
    return struct.pack("<8I", *(s[0:4] + s[12:16]))


def poly1305(key32, msg):
    r = int.from_bytes(key32[:16], "little") & 0x0ffffffc0ffffffc0ffffffc0fffffff
    s = int.from_bytes(key32[16:], "little")
    p = (1 << 130) - 5
    acc = 0
    for i in range(0, len(msg), 16):
        n = int.from_bytes(msg[i:i + 16] + b"\x01", "little")
        acc = ((acc + n) * r) % p
    return ((acc + s) & ((1 << 128) - 1)).to_bytes(16, "little")


def _pad16(b):
    return b"\x00" * (-len(b) % 16)


def aead_chacha20_poly1305_encrypt(key, nonce12, pt, ad):
    otk = chacha20_block(key, 0, nonce12)[:32]
    ct = chacha20_xor(key, 1, nonce12, pt)
    mac = ad + _pad16(ad) + ct + _pad16(ct) + struct.pack("<QQ", len(ad), len(ct))
    return ct + poly1305(otk, mac)


def aead_chacha20_poly1305_decrypt(key, nonce12, ct_tag, ad):
    if len(ct_tag) < 16:
        return None
    ct, tag = ct_tag[:-16], ct_tag[-16:]
    otk = chacha20_block(key, 0, nonce12)[:32]
    mac = ad + _pad16(ad) + ct + _pad16(ct) + struct.pack("<QQ", len(ad), len(ct))
    if not hmac.compare_digest(poly1305(otk, mac), tag):
        return None
    return chacha20_xor(key, 1, nonce12, ct)


def xchacha_encrypt(key, nonce24, pt, ad):
    """AEAD_XChaCha20_Poly1305, draft-irtf-cfrg-xchacha-03 section 2.3; libsodium
    crypto_aead_xchacha20poly1305_ietf_encrypt. Returns ciphertext || tag."""
    return aead_chacha20_poly1305_encrypt(hchacha20(key, nonce24[:16]), b"\x00" * 4 + nonce24[16:], pt, ad)


def xchacha_decrypt(key, nonce24, ct_tag, ad):
    return aead_chacha20_poly1305_decrypt(hchacha20(key, nonce24[:16]), b"\x00" * 4 + nonce24[16:], ct_tag, ad)


# ------------------------------------------------ Argon2id, RFC 9106 ---------
def _blake2b(data, n):
    return hashlib.blake2b(data, digest_size=n).digest()


def _hprime(data, t):
    """RFC 9106 section 3.3, H'^T."""
    x = struct.pack("<I", t) + data
    if t <= 64:
        return _blake2b(x, t)
    r = (t + 31) // 32 - 2
    v = _blake2b(x, 64)
    out = v[:32]
    for _ in range(r - 1):
        v = _blake2b(v, 64)
        out += v[:32]
    return out + _blake2b(v, t - 32 * r)


def _gb(v, a, b, c, d):
    va, vb, vc, vd = v[a], v[b], v[c], v[d]
    va = (va + vb + 2 * (va & M32) * (vb & M32)) & M64
    vd ^= va; vd = ((vd >> 32) | (vd << 32)) & M64
    vc = (vc + vd + 2 * (vc & M32) * (vd & M32)) & M64
    vb ^= vc; vb = ((vb >> 24) | (vb << 40)) & M64
    va = (va + vb + 2 * (va & M32) * (vb & M32)) & M64
    vd ^= va; vd = ((vd >> 16) | (vd << 48)) & M64
    vc = (vc + vd + 2 * (vc & M32) * (vd & M32)) & M64
    vb ^= vc; vb = ((vb >> 63) | (vb << 1)) & M64
    v[a], v[b], v[c], v[d] = va, vb, vc, vd


def _perm(v, idx):
    w = [v[i] for i in idx]
    _gb(w, 0, 4, 8, 12); _gb(w, 1, 5, 9, 13); _gb(w, 2, 6, 10, 14); _gb(w, 3, 7, 11, 15)
    _gb(w, 0, 5, 10, 15); _gb(w, 1, 6, 11, 12); _gb(w, 2, 7, 8, 13); _gb(w, 3, 4, 9, 14)
    for k, i in enumerate(idx):
        v[i] = w[k]


_ROWS = [list(range(16 * i, 16 * i + 16)) for i in range(8)]
_COLS = [[2 * i + 16 * j + k for j in range(8) for k in (0, 1)] for i in range(8)]


def _g(x, y):
    """RFC 9106 section 3.5, compression function G on 128-word blocks."""
    r = [a ^ b for a, b in zip(x, y)]
    q = r[:]
    for idx in _ROWS:
        _perm(q, idx)
    for idx in _COLS:
        _perm(q, idx)
    return [a ^ b for a, b in zip(q, r)]


_U = struct.Struct("<128Q")
_u = _U.unpack
def _pk(w):
    return _U.pack(*w)


def _words(b):
    return list(struct.unpack("<128Q", b))


def argon2id(password, salt, t, m_kib, p, taglen, secret=b"", ad=b""):
    """Argon2id version 0x13 (RFC 9106). For vectors only: slow, not constant time."""
    y, ver = 2, 0x13
    h0 = _blake2b(struct.pack("<6I", p, taglen, m_kib, t, ver, y)
                  + struct.pack("<I", len(password)) + password
                  + struct.pack("<I", len(salt)) + salt
                  + struct.pack("<I", len(secret)) + secret
                  + struct.pack("<I", len(ad)) + ad, 64)
    mp = 4 * p * (m_kib // (4 * p))
    q = mp // p
    sl = q // 4
    B = [[None] * q for _ in range(p)]
    for l in range(p):
        B[l][0] = _hprime(h0 + struct.pack("<II", 0, l), 1024)
        B[l][1] = _hprime(h0 + struct.pack("<II", 1, l), 1024)
    zero = [0] * 128
    for r in range(t):
        for s in range(4):
            for l in range(p):
                indep = (r == 0 and s < 2)
                addr, counter = None, 0
                start = 2 if (r == 0 and s == 0) else 0
                for i in range(start, sl):
                    if indep and (addr is None or i % 128 == 0):
                        counter += 1
                        z = [r, l, s, mp, t, y, counter] + [0] * 121
                        addr = _g(zero, _g(zero, z))
                    col = s * sl + i
                    prev = col - 1 if col > 0 else q - 1
                    rnd = addr[i % 128] if indep else struct.unpack_from("<Q", B[l][prev])[0]
                    j1, j2 = rnd & M32, rnd >> 32
                    lr = l if (r == 0 and s == 0) else j2 % p
                    if lr == l:
                        w = (s * sl + i - 1) if r == 0 else (q - sl + i - 1)
                    else:
                        w = (s * sl if r == 0 else q - sl) - (1 if i == 0 else 0)
                    x = (j1 * j1) >> 32
                    yy = (w * x) >> 32
                    zz = w - 1 - yy
                    startpos = 0 if (r == 0 or s == 3) else (s + 1) * sl
                    ref = (startpos + zz) % q
                    nb = _g(_u(B[l][prev]), _u(B[lr][ref]))
                    if r > 0:
                        nb = [a ^ b for a, b in zip(nb, _u(B[l][col]))]
                    B[l][col] = _pk(nb)
    c = _u(B[0][q - 1])
    for l in range(1, p):
        c = [a ^ b for a, b in zip(c, _u(B[l][q - 1]))]
    return _hprime(struct.pack("<128Q", *c), taglen)


# ------------------------------------------------ HKDF, RFC 5869 -------------
def hkdf_sha256(ikm, salt, info, n):
    prk = hmac.new(salt if salt else b"\x00" * 32, ikm, hashlib.sha256).digest()
    out, t, i = b"", b"", 1
    while len(out) < n:
        t = hmac.new(prk, t + info + bytes([i]), hashlib.sha256).digest()
        out += t
        i += 1
    return out[:n]



# ---------------------------------------------------- E0: the primitives check ---
# Each primitive is checked against its published vector before anything is printed.
_k8439 = bytes(range(0x80, 0xa0))
_pt8439 = (b"Ladies and Gentlemen of the class of '99: If I could offer you only one tip "
           b"for the future, sunscreen would be it.")
_ad8439 = bytes.fromhex("50515253c0c1c2c3c4c5c6c7")
_o = aead_chacha20_poly1305_encrypt(_k8439, bytes.fromhex("070000004041424344454647"), _pt8439, _ad8439)
assert _o[:16].hex() == "d31a8d34648e60db7b86afbc53ef7ec2"            # RFC 8439 2.8.2
assert _o[-16:].hex() == "1ae10b594f09e26a7e902ecbd0600691"
assert hchacha20(bytes(range(32)), bytes.fromhex("000000090000004a0000000031415927")).hex() == (
    "82413b4227b27bfed30e42508a877d73a0f9e4d58a74a853c12ec41326d3ecdc")  # xchacha-03 2.2.1
_o = xchacha_encrypt(_k8439, bytes.fromhex("404142434445464748494a4b4c4d4e4f5051525354555657"),
                     _pt8439, _ad8439)
assert _o[-16:].hex() == "c0875924c1c7987947deafd8780acf49"            # xchacha-03 A.3.1
assert _o[:16].hex() == "bd6d179d3e83d43b9576579493c0e939"
assert xchacha_decrypt(_k8439, bytes.fromhex("404142434445464748494a4b4c4d4e4f5051525354555657"),
                       _o, _ad8439) == _pt8439
assert hkdf_sha256(b"\x0b" * 22, bytes(range(13)), bytes(range(0xf0, 0xfa)), 42).hex() == (
    "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865")  # RFC 5869 A.1
assert argon2id(b"\x01" * 32, b"\x02" * 16, 3, 32, 4, 32, b"\x03" * 8, b"\x04" * 12).hex() == (
    "0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659")  # RFC 9106 5.3
print("\n== storage-encryption.md: vector E0, primitives checked against RFC 8439 2.8.2, "
      "draft-irtf-cfrg-xchacha-03 2.2.1 and A.3.1, RFC 5869 A.1, RFC 9106 5.3: all pass")


# ---------------------------------------------------- storage test values -------
# THESE ARE TEST VALUES, derived from public strings. Real files draw every salt,
# identifier, key and nonce input r from the operating system's random source.
# Draft 2: every sealing key has its own nonce key from the same input keying
# material under its own label (review F14); passphrase-derived wraps carry a key
# commitment (F12); the key file is 363 bytes and the export slot ends at 188.
def tv(label, n=32):
    return hashlib.sha256(b"gazpacho test " + label.encode()).digest()[:n]


HKDF_SALT = b"gazpacho/v1/storage"


def derive(ikm, label, ctx):
    """storage-encryption.md section 4.4: one 32-byte subkey per (label, context)."""
    return hkdf_sha256(ikm, HKDF_SALT, label.encode() + b"\x00" + ctx, 32)


def keys(ikm, label, ctx):
    """A sealing key and its nonce key (section 5.2): labels '<label>' and '<label> nonce'."""
    return derive(ikm, label, ctx), derive(ikm, label + " nonce", ctx)


def seal(kp, r, pt, ad):
    """Section 5.2: XChaCha20-Poly1305 with a hedged nonce (Bellare-Tackmann).
    r is 32 fresh random bytes. Returns nonce || ct || tag."""
    k, nk = kp
    n = hmac.new(nk, r + u32(len(ad)) + ad + pt, hashlib.sha256).digest()[:24]
    return n + xchacha_encrypt(k, n, pt, ad)


def sealed(kp, label, pt, ad):
    """seal() with the test input r = sha256('gazpacho test r: <label>')."""
    return seal(kp, tv("r: " + label), pt, ad)


def unseal(kp, data, ad):
    return xchacha_decrypt(kp[0], data[:24], data[24:], ad)


def commitment(pk, label, ctx, ad):
    """Section 4.6: key commitment of a passphrase-derived wrap (review F12)."""
    return hmac.new(derive(pk, label, ctx), ad, hashlib.sha256).digest()


KDF_CEIL_M = 4_194_304                       # KiB; the implementation also caps it (4.2)


def params_ok(alg, t, m, p, floor):
    return alg == 1 and p == 1 and floor[0] <= t <= 16 and floor[1] <= m <= KDF_CEIL_M


def nfc_utf8(s):
    return unicodedata.normalize("NFC", s).encode("utf-8")


PW1 = "gazpacho test passphrase, never for coins: caf\u00e9"
PW1_DECOMPOSED = "gazpacho test passphrase, never for coins: cafe\u0301"
PW2 = "gazpacho second test passphrase, never for coins"
assert PW1 != PW1_DECOMPOSED and nfc_utf8(PW1) == nfc_utf8(PW1_DECOMPOSED)
print("\n== vector E1, passphrase normalisation: NFC, then UTF-8. 'caf' + U+00E9 and 'cafe' + U+0301"
      " give the same bytes")
show("  passphrase bytes", nfc_utf8(PW1))

T_TEST, M_TEST = 3, 64                       # test parameters: 64 KiB, 3 passes, 1 lane
T_REAL, M_REAL = 3, 262_144                  # the default: 256 MiB, 3 passes, 1 lane
SALT1 = tv("kdf salt", 16)
SALT2 = tv("kdf salt 2", 16)
VAULT_ID = tv("vault id", 16)
FILE_ID = tv("journal file id", 16)
MSK = tv("storage key")
ENTROPY = tv("words entropy")                 # 32 bytes: 24 words
SEED64 = hashlib.sha512(b"gazpacho test bip39 seed").digest()   # stands for the BIP 39 seed

pk1 = argon2id(nfc_utf8(PW1), SALT1, T_TEST, M_TEST, 1, 32)
print(f"\n== vector E2, Argon2id v1.3, t = {T_TEST}, m = {M_TEST} KiB, p = 1, 32 bytes, no secret, no"
      " associated data. TEST PARAMETERS, below the floor: only the test entry point accepts them")
print("  salt = sha256('gazpacho test kdf salt')[0:16] =", SALT1.hex())
print("  passphrase key PK =", pk1.hex())
# E2r: the default parameters. The pure-Python Argon2id above needs about 30 minutes for
# them, so E2r runs only with --slow. E2R_EXPECTED was computed by this reference on
# 2026-11-12 and agrees with OpenSSL 3.5.5 (openssl kdf -keylen 32 -kdfopt hexpass:...
# -kdfopt hexsalt:... -kdfopt iter:3 -kdfopt memcost:262144 -kdfopt lanes:1 ARGON2ID) and
# Node 24's crypto.argon2Sync (built on OpenSSL), and with libsodium 1.0.22's
# crypto_pwhash(..., crypto_pwhash_ALG_ARGON2ID13), the implementation's library
# (ports/storage/crypto/tests/test_vectors.c, which reproduces all of section E).
E2R_EXPECTED = "acfe7a0e9b72c011d3382684f2b9b06a221f61aeb29fe3382299419b6433c945"
if "--slow" in sys.argv:
    _pkr = argon2id(nfc_utf8(PW1), SALT1, T_REAL, M_REAL, 1, 32)
    print(f"== vector E2r, the same passphrase and salt at t = {T_REAL}, m = {M_REAL} KiB, p = 1:", _pkr.hex())
    if E2R_EXPECTED is not None:
        assert _pkr.hex() == E2R_EXPECTED
else:
    print(f"== vector E2r (t = {T_REAL}, m = {M_REAL} KiB, p = 1, same passphrase and salt):",
          E2R_EXPECTED, "(recomputed only with --slow)")


# ---------------------------------------------------- the key file --------------
KF_MAGIC = b"GZKEYFIL"
KF_LEN = 363
FLOOR_TEST, FLOOR_RELEASE = (1, 8), (3, 65_536)


def key_file(pw, salt, t, m, msk, entropy, seed64, tag):
    head = KF_MAGIC + u8(1) + chain + VAULT_ID + u8(1) + u32(t) + u32(m) + u8(1) + salt
    assert len(head) == 83
    pk = argon2id(nfc_utf8(pw), salt, t, m, 1, 32)
    ctx = chain + VAULT_ID
    out = (head + commitment(pk, "key file commitment", ctx, head)
           + sealed(keys(pk, "key file wrap", ctx), "key file wrap " + tag, msk, head)
           + sealed(keys(pk, "words", ctx), "key file words " + tag, entropy, head)
           + sealed(keys(msk, "node seed", ctx), "key file seed", seed64, head[:57]))
    assert len(out) == KF_LEN
    return out


def kf_params(data):
    return data[57], int.from_bytes(data[58:62], "big"), int.from_bytes(data[62:66], "big"), data[66]


def open_key_file(data, pw, floor=FLOOR_TEST):
    """Section 4.5. Returns (msk, seed64) or the refusal. The words are opened separately (9)."""
    if len(data) != KF_LEN or data[:8] != KF_MAGIC or data[8] != 1:
        return "not a key file"
    if data[9:41] != chain:
        return "other network"
    alg, t, m, p = kf_params(data)
    if not params_ok(alg, t, m, p, floor):
        return "parameters refused"
    head, ctx = data[:83], chain + data[41:57]
    pk = argon2id(nfc_utf8(pw), data[67:83], t, m, 1, 32)
    if not hmac.compare_digest(commitment(pk, "key file commitment", ctx, head), data[83:115]):
        return "wrong passphrase or damaged key file"
    msk = unseal(keys(pk, "key file wrap", ctx), data[115:187], head)
    if msk is None:
        return "wrong passphrase or damaged key file"
    seed = unseal(keys(msk, "node seed", ctx), data[259:363], data[:57])
    if seed is None:
        return "damaged key file"
    return msk, seed


def open_words(data, pw):
    _, t, m, _ = kf_params(data)
    pk = argon2id(nfc_utf8(pw), data[67:83], t, m, 1, 32)
    ctx = chain + data[41:57]
    if not hmac.compare_digest(commitment(pk, "key file commitment", ctx, data[:83]), data[83:115]):
        return None
    return unseal(keys(pk, "words", ctx), data[187:259], data[:83])


kf1 = key_file(PW1, SALT1, T_TEST, M_TEST, MSK, ENTROPY, SEED64, "1")
_ctx_v = chain + VAULT_ID
print(f"\n== vector E3, key file keys.gzk ({KF_LEN} bytes), passphrase of E1, parameters and salt of E2")
print("  vault_id = sha256('gazpacho test vault id')[0:16] =", VAULT_ID.hex())
print("  storage key MSK = sha256('gazpacho test storage key') =", MSK.hex())
print("  words entropy = sha256('gazpacho test words entropy'); BIP 39 seed stand-in = sha512('gazpacho test bip39 seed')")
print("  nonce inputs r = sha256('gazpacho test r: <label>'), labels 'key file wrap 1', 'key file words 1', 'key file seed'")
print("  commitment key =", derive(pk1, "key file commitment", _ctx_v).hex())
print("  wrap key KW    =", derive(pk1, "key file wrap", _ctx_v).hex())
print("  words key KD   =", derive(pk1, "words", _ctx_v).hex())
print("  seed key KS    =", derive(MSK, "node seed", _ctx_v).hex())
show("key file", kf1)
assert open_key_file(kf1, PW1) == (MSK, SEED64)
assert open_key_file(kf1, PW1_DECOMPOSED) == (MSK, SEED64)
assert open_words(kf1, PW1) == ENTROPY

# E4: refusals.
assert open_key_file(kf1, PW1 + " ") == "wrong passphrase or damaged key file"
_bad = bytearray(kf1); _bad[65] ^= 0x01                     # m: 64 -> 65 KiB
assert open_key_file(bytes(_bad), PW1) == "wrong passphrase or damaged key file"
_bad = bytearray(kf1); _bad[61] = 1                          # t: 3 -> 1
assert open_key_file(bytes(_bad), PW1) == "wrong passphrase or damaged key file"
_bad = bytearray(kf1); _bad[90] ^= 0x01                      # the key commitment
assert open_key_file(bytes(_bad), PW1) == "wrong passphrase or damaged key file"
_bad = bytearray(kf1); _bad[150] ^= 0x01                     # the wrapped MSK
assert open_key_file(bytes(_bad), PW1) == "wrong passphrase or damaged key file"
_bad = bytearray(kf1); _bad[330] ^= 0x80                     # seed ciphertext
assert open_key_file(bytes(_bad), PW1) == "damaged key file"
_bad = bytearray(kf1); _bad[9] ^= 0x01                       # chain
assert open_key_file(bytes(_bad), PW1) == "other network"
assert open_key_file(kf1, PW1, floor=FLOOR_RELEASE) == "parameters refused"
_bad = bytearray(kf1); _bad[62:66] = u32(KDF_CEIL_M + 1)     # above the ceiling: refused before deriving
assert open_key_file(bytes(_bad), PW1) == "parameters refused"
print("== vector E4 (refuse): E3 opened with the passphrase plus a space; with m changed to 65 KiB; with t"
      " changed to 1; with a bit of the key commitment or of the wrapped MSK flipped; with a bit of the seed"
      " ciphertext flipped (damaged key file); with the chain changed; under the release floor (t >= 3,"
      " m >= 65536 KiB); with m above the ceiling (refused before any derivation)")

# ---------------------------------------------------- the journal ---------------
JE_MAGIC = b"GZJOURNE"
JE_HEADER_LEN = 185
KJ = keys(MSK, "journal", chain + FILE_ID)
KR = keys(SEED64, "journal recovery", chain + FILE_ID)


def ejournal_header(msk, seed64, file_id):
    jh = JE_MAGIC + u8(1) + chain + VAULT_ID + file_id
    pre = jh + sealed(keys(seed64, "journal recovery", chain + file_id), "journal recovery", msk, jh)
    out = pre + sealed(keys(msk, "journal", chain + file_id), "journal header", b"", pre)
    assert len(out) == JE_HEADER_LEN
    return out


ehdr = ejournal_header(MSK, SEED64, FILE_ID)
print(f"\n== vector E5, encrypted journal header ({JE_HEADER_LEN} bytes), file_id = sha256('gazpacho test journal file id')[0:16]")
print("  journal key KJ  =", KJ[0].hex(), " nonce key", KJ[1].hex())
print("  recovery key KR =", KR[0].hex(), "(from the BIP 39 seed)")
show("header", ehdr)


def check_header(data, msk=None, seed64=None):
    """Section 5.3. With msk: the key file's storage key. With seed64 only: recovery by the words."""
    if data[:8] != JE_MAGIC or data[8] != 1:
        return "not a journal"
    if data[9:41] != chain:
        return "other network"
    jh, fid = data[:73], data[57:73]
    if msk is None:
        msk = unseal(keys(seed64, "journal recovery", chain + fid), data[73:145], jh)
        if msk is None:
            return "not this wallet's journal"
    if unseal(keys(msk, "journal", chain + fid), data[145:185], data[:145]) != b"":
        return "not this wallet's journal"
    return msk


assert check_header(ehdr, msk=MSK) == MSK
assert check_header(ehdr, seed64=SEED64) == MSK
assert check_header(ehdr, msk=tv("other storage key")) == "not this wallet's journal"
_bad = bytearray(ehdr); _bad[50] ^= 1                                  # vault_id
assert check_header(bytes(_bad), msk=MSK) == "not this wallet's journal"
_bad = bytearray(ehdr); _bad[9] ^= 1                                   # chain
assert check_header(bytes(_bad), msk=MSK) == "other network"


def eentry(kind, inc, seq, payload, offset, label, kj=KJ, file_id=FILE_ID):
    head = u32(57 + len(payload)) + u8(kind) + u64(inc) + u64(seq)
    return head + sealed(kj, label, payload, file_id + u64(offset) + head)


off_inc = JE_HEADER_LEN
e_inc = eentry(1, 1, 0, u64(1_794_000_000_000), off_inc, "entry incarnation 1")
off_m1 = off_inc + len(e_inc)
e_m1 = eentry(3, 1, 0, u64(off_m1), off_m1, "entry mark 1")
off_b = off_m1 + len(e_m1)
PING = u32(1) + u32(0x7e570001) + u32(4) + b"ping"
e_b = eentry(2, 1, 1, PING, off_b, "entry batch 1 1")
off_m2 = off_b + len(e_b)
e_m2 = eentry(3, 1, 0, u64(off_m2), off_m2, "entry mark 2")
assert (len(e_inc), len(e_m1), len(e_b), len(e_m2)) == (69, 69, 77, 69)
print(f"== vector E6, encrypted entries after E5: incarnation 1 (clock 1794000000000 ms) at {off_inc}; sync"
      f" mark at {off_m1}; batch (1,1) with one record of type 0x7e570001 and bytes 'ping' at {off_b}; sync"
      f" mark at {off_m2}. Nonce input labels 'entry incarnation 1', 'entry mark 1', 'entry batch 1 1',"
      " 'entry mark 2'")
show("E6a incarnation entry", e_inc)
show("E6b sync mark", e_m1)
show("E6c batch entry", e_b)
show("E6d sync mark", e_m2)
EJ_GOOD = ehdr + e_inc + e_m1 + e_b + e_m2


def read_ejournal(data, kj=KJ, file_id=FILE_ID):
    """journal.md section 5 steps 3 and 4 over encrypted entries (section 5.5 here).
    Returns (state, V, offset of the last valid sync mark, [(kind, inc, seq, payload)])."""
    def valid_at(p):
        if p + 4 > len(data):
            return None
        ln = int.from_bytes(data[p:p + 4], "big")
        if ln < 61 or ln > 8_388_665 or p + 4 + ln > len(data):
            return None
        kind = data[p + 4]
        if kind not in (1, 2, 3) or (kind in (1, 3) and ln != 65):
            return None
        head = data[p:p + 21]
        pt = unseal(kj, data[p + 21:p + 4 + ln], file_id + u64(p) + head)
        if pt is None or (kind == 3 and int.from_bytes(pt, "big") != p):
            return None
        return p + 4 + ln, kind, int.from_bytes(head[5:13], "big"), int.from_bytes(head[13:21], "big"), pt
    pos, last_mark, got = JE_HEADER_LEN, None, []
    while pos < len(data):
        r = valid_at(pos)
        if r is None:
            break
        if r[1] == 3:
            last_mark = pos
        got.append(r[1:])
        pos = r[0]
    if pos == len(data):
        return "clean", pos, last_mark, got
    for p in range(pos + 1, len(data) - 68):
        if data[p:p + 5] == u32(65) + u8(3) and valid_at(p):
            return "corrupt", pos, last_mark, got
    return "torn", pos, last_mark, got


st = read_ejournal(EJ_GOOD)
assert st[0] == "clean" and st[2] == off_m2 and [g[0] for g in st[3]] == [1, 3, 2, 3]
assert st[3][2][3] == PING
MARKS_GOOD = [off_m1, off_m2]

# E7: tampering.
_t = bytearray(EJ_GOOD); _t[off_b + 50] ^= 0x01                         # a bit of the batch ciphertext
assert read_ejournal(bytes(_t))[:2] == ("corrupt", off_b)
_t = bytearray(EJ_GOOD); _t[off_b + 10] ^= 0x01                         # the batch's clear incarnation
assert read_ejournal(bytes(_t))[:2] == ("corrupt", off_b)
_e7c = read_ejournal(EJ_GOOD + e_b)                                      # the batch appended again
assert _e7c[:2] == ("torn", len(EJ_GOOD)) and len(_e7c[3]) == 4
_ofid = tv("other journal file id", 16)
_spliced = eentry(2, 1, 1, PING, off_b, "other", kj=keys(MSK, "journal", chain + _ofid), file_id=_ofid)
assert read_ejournal(ehdr + e_inc + e_m1 + _spliced + e_m2)[:2] == ("corrupt", off_b)
_swap = read_ejournal(ehdr + e_inc + e_m1 + e_m2 + e_b)                 # two entries swapped
assert _swap[1] == off_b and len(_swap[3]) == 2
_e7g = read_ejournal(EJ_GOOD[:-3])
assert _e7g[:2] == ("torn", off_m2)
_e7h = read_ejournal(EJ_GOOD[:off_b])                                    # cut at an entry boundary
assert _e7h[0] == "clean" and _e7h[2] == off_m1
_t = bytearray(EJ_GOOD); _t[off_b + 50] ^= 0x01; _t[off_m2 + 50] ^= 0x01   # F25: corruption made to look torn
_e7i = read_ejournal(bytes(_t))
assert _e7i[:2] == ("torn", off_b)
print(f"== vector E7 (tampering), each applied to the {len(EJ_GOOD)} bytes of E5 + E6:")
print(f"  E7a one bit of the batch ciphertext flipped: invalid at {off_b}, a sync mark follows: corruption, refused")
print(f"  E7b one bit of the batch's clear incarnation field flipped: the same")
print(f"  E7c the batch entry appended again at {len(EJ_GOOD)}: invalid there (its offset is in the associated"
      " data); no mark follows: cut as a torn tail; never read as a batch")
print(f"  E7d the batch replaced by one from another journal file under the same storage key: corruption at {off_b}")
print(f"  E7e the batch and the second mark swapped: invalid at {off_b}; nothing after it is read")
print(f"  E7f the last 3 bytes missing: torn tail, cut to {off_m2}")
print(f"  E7g the file cut at {off_b}, an entry boundary: reads as a clean, shorter journal whose last mark is"
      f" at {off_m1}. Only the guard's high-water mark (E9) shows it")
print(f"  E7h the batch and every later sync mark damaged: reads as a torn tail at {off_b}, like E7g;"
      " caught only by the high-water mark (review F25)")

# ---------------------------------------------------- passphrase change ---------
kf2 = key_file(PW2, SALT2, T_TEST, M_TEST, MSK, ENTROPY, SEED64, "2")
assert kf2[259:] == kf1[259:]                 # the seed part is copied unchanged
assert kf2[:67] == kf1[:67]                   # same vault, same parameters
assert open_key_file(kf2, PW2) == (MSK, SEED64) and open_words(kf2, PW2) == ENTROPY
assert open_key_file(kf2, PW1) == "wrong passphrase or damaged key file"
assert open_key_file(kf1, PW1) == (MSK, SEED64)   # an old copy still opens with the old passphrase
assert check_header(ehdr, msk=open_key_file(kf2, PW2)[0]) == MSK
print("\n== vector E8, passphrase change to '" + PW2 + "', salt sha256('gazpacho test kdf salt 2')[0:16],"
      " labels 'key file wrap 2' and 'key file words 2': the same storage key rewrapped; bytes 259 to 362"
      " (the seed) unchanged; the journal untouched; the old key file still opens with the old passphrase")
show("new key file", kf2)

# ---------------------------------------------------- the guard file ------------
# Draft 3 (review round 2, R2-8): the guard keeps epochs, key indexes and rounds
# started and is replaced only for batches with a guard record; the journal's
# high-water mark moves to the append-only mark file mark.gzm (E9m below).
KG = keys(SEED64, "guard", chain)
GUARD_PLAIN = u64(3) + u16(1) + u32(0) + u32(2) + u64(1)
_gh = b"GZGUARDE" + u8(1) + chain
e_guard = _gh + sealed(KG, "guard", GUARD_PLAIN, _gh)
assert len(e_guard) == 41 + 24 + 26 + 16
print("\n== vector E9, encrypted guard file guard.gzg (draft 3, no high-water mark): counter 3; one epoch,"
      " 0, highest index 2; one round started")
print("  guard key KG =", KG[0].hex(), "(from the BIP 39 seed)")
show("guard file", e_guard)
_gp = unseal(KG, e_guard[41:], e_guard[:41])
assert _gp == GUARD_PLAIN

# ---------------------------------------------------- the start counter --------
# Section 10.3 (contract-v2.md section 8, P9): starts.gzs, counter 6.
KC = keys(SEED64, "start counter", chain)
_sh = b"GZSTART1" + u8(1) + chain
e_starts = _sh + sealed(KC, "start counter", u64(6), _sh)
assert len(e_starts) == 89
assert unseal(KC, e_starts[41:], _sh) == u64(6)
print("\n== vector E9c, start counter starts.gzs: counter 6")
print("  KC =", KC[0].hex(), "nonce key", KC[1].hex())
print("  E9c starts.gzs =", e_starts.hex())
show("start counter", e_starts)

# ---------------------------------------------------- the change mark ----------
# Section 10.4: change.gzm, the host wallet port's change mark, mark 7, no wide read
# pending. The start counter's header under its own magic and key (neither opens
# as the other); the sealed plaintext is u64 mark || u8 flags (bit 0: wide read pending).
KM = keys(SEED64, "change mark", chain)
_mh = b"GZCHMRK1" + u8(1) + chain
e_mark = _mh + sealed(KM, "change mark", u64(7) + u8(0), _mh)
assert len(e_mark) == 90
assert unseal(KM, e_mark[41:], _mh) == u64(7) + u8(0)
assert KM[0] != KC[0] and KM[1] != KC[1]
print("\n== vector E9d, change mark change.gzm: mark 7, flags 0")
print("  KM =", KM[0].hex(), "nonce key", KM[1].hex())
print("  E9d change.gzm =", e_mark.hex())
show("change mark", e_mark)

# ---------------------------------------------------- the receive mark --------
# Section 10.5: receive.gzm, the wallet's receive mark, mark 1 (set-up's), flags 0.
# The change mark's layout under its own magic and key.
KN = keys(SEED64, "receive mark", chain)
_rh = b"GZRCMRK1" + u8(1) + chain
e_rmark = _rh + sealed(KN, "receive mark", u64(1) + u8(0), _rh)
assert len(e_rmark) == 90
assert unseal(KN, e_rmark[41:], _rh) == u64(1) + u8(0)
assert KN[0] != KM[0] and KN[0] != KC[0]
print("\n== vector E9e, receive mark receive.gzm: mark 1, flags 0")
print("  KN =", KN[0].hex(), "nonce key", KN[1].hex())
print("  E9e receive.gzm =", e_rmark.hex())
show("receive mark", e_rmark)

# ---------------------------------------------------- the mark file -------------
# Section 10.2, draft 3: append-only, one sealed 56-byte entry per anchored batch:
# seal(KH, u64 incarnation || u64 mark_offset, ad = the 57-byte header || u64 entry
# offset). The first entry, (0, 0), is written at set-up and means "no mark yet".
KH = keys(MSK, "high water", chain + FILE_ID)
MARK_MAGIC = b"GZMARKS1"
_mh = MARK_MAGIC + u8(1) + chain + FILE_ID
MARK_HEADER_LEN = 57
MARK_ENTRY_LEN = 56


def mark_entry(inc, mark_offset, at, label, kh=KH, header=_mh):
    return sealed(kh, label, u64(inc) + u64(mark_offset), header + u64(at))


def mark_file(points, kh=KH, file_id=FILE_ID):
    head = MARK_MAGIC + u8(1) + chain + file_id
    out = head
    for i, (inc, mo) in enumerate(points):
        out += mark_entry(inc, mo, len(out), f"mark entry {i}", kh, head)
    return out


def read_mark_file(data, file_id, kh=KH):
    """Section 10.2: the newest valid entry, or a reason the journal is 'possibly old'.
    A trailing short or invalid entry is a torn tail; an invalid entry before a valid one is damage."""
    if len(data) < MARK_HEADER_LEN or data[:8] != MARK_MAGIC or data[8] != 1 or data[9:41] != chain:
        return "possibly old: no mark file of this network"
    if data[41:57] != file_id:
        return "behind: the mark file names another journal"
    head, pos, got, bad_at = data[:57], MARK_HEADER_LEN, [], None
    while pos + MARK_ENTRY_LEN <= len(data):
        pt = unseal(kh, data[pos:pos + MARK_ENTRY_LEN], head + u64(pos))
        if pt is None:
            bad_at = bad_at if bad_at is not None else pos
        elif bad_at is not None:
            return "possibly old: damaged mark file"
        else:
            point = (int.from_bytes(pt[:8], "big"), int.from_bytes(pt[8:], "big"))
            if got and point < got[-1]:
                return "possibly old: damaged mark file"
            got.append(point)
        pos += MARK_ENTRY_LEN
    if not got:
        return "possibly old: no valid mark entry"
    return got[-1]


def _offsets(state):
    out, p = [], JE_HEADER_LEN
    for k, inc, seq, pt in state[3]:
        out.append(p)
        p += 4 + 57 + len(pt)
    return out


def behind_mark(journal_state, newest):
    """Section 6.3 step 2, the mark test: the newest mark entry must name a valid sync
    mark of the journal, under that incarnation; (0, 0) means 'no mark yet'."""
    if isinstance(newest, str):
        return True
    inc, mo = newest
    if (inc, mo) == (0, 0):
        return False
    marks = [(g[1], o) for o, g in zip(_offsets(journal_state), journal_state[3]) if g[0] == 3]
    return (inc, mo) not in marks


e_marks = mark_file([(0, 0), (1, off_m2)])
assert len(e_marks) == MARK_HEADER_LEN + 2 * MARK_ENTRY_LEN
_newest = read_mark_file(e_marks, FILE_ID)
assert _newest == (1, off_m2)
print(f"\n== vector E9m, mark file mark.gzm ({len(e_marks)} bytes): the set-up entry (0, 0), then incarnation 1,"
      f" sync mark at {off_m2}. Nonce input labels 'mark entry 0', 'mark entry 1'")
print("  mark key KH =", KH[0].hex(), " nonce key", KH[1].hex())
show("mark file", e_marks)
assert behind_mark(_e7h, _newest) and behind_mark(_e7i, _newest) and not behind_mark(st, _newest)
assert read_mark_file(e_marks + e_marks[57:80], FILE_ID) == (1, off_m2)          # a torn append: ignored
_bad = bytearray(e_marks); _bad[60] ^= 1                                          # damage before a valid entry
assert read_mark_file(bytes(_bad), FILE_ID) == "possibly old: damaged mark file"
assert read_mark_file(e_marks[:57], FILE_ID) == "possibly old: no valid mark entry"
assert read_mark_file(e_marks, tv("other journal file id", 16)).startswith("behind")
assert not behind_mark(st, read_mark_file(e_marks[:57 + 56], FILE_ID))           # cut to the set-up entry
print(f"  against E7g (last mark {_e7h[2]}) and E7h the newest entry's mark {off_m2} is not a sync mark of the"
      " journal: the start is refused as a rolled-back journal (section 6.3); against E6 it passes. A torn"
      " last entry is ignored; a damaged entry before a valid one, or no valid entry: possibly old; another"
      " journal's file_id: behind. Cut back to its set-up entry, the file reads as 'no mark yet': an older"
      " copy, not detectable here (section 6.4)")

# ---------------------------------------------------- the export ----------------
BK = derive(SEED64, "backup", chain)
EXPORT_ID = tv("export id", 16)
EK = keys(BK, "export", chain + EXPORT_ID)
# Profile 1's own key (storage review B, L4): the passphrase slot wraps XR, never BK, and
# the chunks of a profile 1 export are sealed under keys(XR, ...); profile 2 stays under BK.
XR = derive(BK, "export key", chain + EXPORT_ID)
EK1 = keys(XR, "export", chain + EXPORT_ID)
SALT_X = tv("export kdf salt", 16)
EX_SLOT_END = 58 + 26 + 32 + 72               # 188


def export_file(profile, body, chunk, pw=None):
    head = b"GZBACKUP" + u8(1) + u8(profile) + chain + EXPORT_ID
    if profile == 1:
        slot = u8(1) + u32(T_TEST) + u32(M_TEST) + u8(1) + SALT_X
        pkx = argon2id(nfc_utf8(pw), SALT_X, T_TEST, M_TEST, 1, 32)
        ctx = chain + EXPORT_ID
        prefix = (head + slot + commitment(pkx, "backup commitment", ctx, head + slot)
                  + sealed(keys(pkx, "backup wrap", ctx), "export slot", XR, head + slot))
        assert len(prefix) == EX_SLOT_END
    else:
        prefix = head
    out = prefix
    ek = EK1 if profile == 1 else EK
    parts = [body[i:i + chunk] for i in range(0, len(body), chunk)] or [b""]
    for i, part in enumerate(parts):
        fin = 1 if i == len(parts) - 1 else 0
        sc = sealed(ek, f"export chunk {i}", part, prefix + u64(i) + u8(fin))
        out += u32(len(sc)) + sc
    return out


def open_export(data, pw=None, seed64=None, floor=FLOOR_TEST):
    """Section 11. Returns the body or the refusal."""
    if data[:8] != b"GZBACKUP" or data[8] != 1 or data[10:42] != chain:
        return "not a backup of this network"
    profile, eid = data[9], data[42:58]
    ctx = chain + eid
    if profile == 1:
        prefix_len = EX_SLOT_END
        if pw is not None:
            alg, t, m, p = data[58], int.from_bytes(data[59:63], "big"), int.from_bytes(data[63:67], "big"), data[67]
            if not params_ok(alg, t, m, p, floor):
                return "parameters refused"
            pkx = argon2id(nfc_utf8(pw), data[68:84], t, m, 1, 32)
            if not hmac.compare_digest(commitment(pkx, "backup commitment", ctx, data[:84]), data[84:116]):
                return "wrong passphrase"
            bk = unseal(keys(pkx, "backup wrap", ctx), data[116:188], data[:84])   # XR
            if bk is None:
                return "wrong passphrase"
        else:
            bk = derive(derive(seed64, "backup", chain), "export key", ctx)        # XR
    elif profile == 2:
        prefix_len = 58
        if seed64 is None:
            return "needs the 24 words"
        bk = derive(seed64, "backup", chain)
    else:
        return "unknown profile"
    ek, prefix = keys(bk, "export", ctx), data[:prefix_len]
    pos, i, body = prefix_len, 0, b""
    while True:
        if pos + 4 > len(data):
            return "truncated"
        n = int.from_bytes(data[pos:pos + 4], "big")
        if n < 40 or n > 65_576 or pos + 4 + n > len(data):
            return "truncated"
        sc = data[pos + 4:pos + 4 + n]
        pt = unseal(ek, sc, prefix + u64(i) + u8(1))
        if pt is not None:
            if pos + 4 + n != len(data):
                return "data after the final chunk"
            body += pt
            break
        pt = unseal(ek, sc, prefix + u64(i) + u8(0))
        if pt is None:
            return "damaged"
        if pt == b"":
            return "empty chunk before the end"
        body += pt
        pos, i = pos + 4 + n, i + 1
    return body


def plain_entries(entries):
    return b"".join(u8(k) + u64(inc) + u64(seq) + u32(len(pt)) + pt for k, inc, seq, pt in entries)


EXP_BODY = (u8(1) + u64(1_794_000_100_000) + u8(0) + u32(len(GUARD_PLAIN)) + GUARD_PLAIN
            + plain_entries(st[3]))
ex1 = export_file(1, EXP_BODY, 65_536, PW1)
ex2 = export_file(2, EXP_BODY, 65_536)
ex1s = export_file(1, EXP_BODY, 64, PW1)
print("\n== vector E10, export (.gzb), export_id = sha256('gazpacho test export id')[0:16], slot salt"
      " sha256('gazpacho test export kdf salt')[0:16], test parameters of E2, created 1794000100000 ms,"
      " flags 0 (no words), body = the entries of E6 and the guard of E9")
print("  backup key BK =", BK.hex(), "(from the BIP 39 seed)")
print("  export key EK =", EK[0].hex(), "(profile 2)")
print("  profile 1's own key XR =", XR.hex(), "(wrapped by the slot), its EK =", EK1[0].hex())
assert unseal(keys(argon2id(nfc_utf8(PW1), SALT_X, T_TEST, M_TEST, 1, 32), "backup wrap", chain + EXPORT_ID),
              ex1[116:188], ex1[:84]) == XR != BK
show("E10a profile 1, the person's export: passphrase slot with key commitment, one chunk", ex1)
show("E10b profile 2, the host's copy: no slot, one chunk", ex2)
assert open_export(ex1, pw=PW1) == EXP_BODY
assert open_export(ex1, pw=PW1_DECOMPOSED) == EXP_BODY
assert open_export(ex1, seed64=SEED64) == EXP_BODY
assert open_export(ex2, seed64=SEED64) == EXP_BODY
assert open_export(ex2, pw=PW1) == "needs the 24 words"
assert open_export(ex1, pw=PW2) == "wrong passphrase"
assert open_export(ex1, seed64=hashlib.sha512(b"other").digest()) == "damaged"
assert open_export(ex1s, pw=PW1) == EXP_BODY
_chunks, _p = [], EX_SLOT_END
while _p < len(ex1s):
    _chunks.append(_p); _p += 4 + int.from_bytes(ex1s[_p:_p + 4], "big")
assert open_export(ex1s[:_chunks[-1]], pw=PW1) == "truncated"
_sw = ex1s[:_chunks[0]] + ex1s[_chunks[1]:_chunks[2]] + ex1s[_chunks[0]:_chunks[1]] + ex1s[_chunks[2]:]
assert open_export(_sw, pw=PW1) == "damaged"
assert open_export(ex1s + ex1s[_chunks[-1]:], pw=PW1) == "data after the final chunk"
_bad = bytearray(ex1); _bad[64] ^= 0x01                                  # the slot's m
assert open_export(bytes(_bad), pw=PW1) == "wrong passphrase"
_bad = bytearray(ex1); _bad[63:67] = u32(0xFFFFFFFF)                     # F9: m = 2^32 - 1 KiB
assert open_export(bytes(_bad), pw=PW1) == "parameters refused"
_bad = bytearray(ex1); _bad[67] = 4                                      # F9: four lanes
assert open_export(bytes(_bad), pw=PW1) == "parameters refused"
# F17: an empty chunk that is not the last.
_prefix = ex1[:EX_SLOT_END]
_empty = sealed(EK1, "export empty chunk", b"", _prefix + u64(0) + u8(0))
_rest = sealed(EK1, "export chunk after empty", EXP_BODY, _prefix + u64(1) + u8(1))
assert open_export(_prefix + u32(len(_empty)) + _empty + u32(len(_rest)) + _rest, pw=PW1) == "empty chunk before the end"
print(f"== vector E11 (refuse): E10a's body sealed in {len(_chunks)} chunks of at most 64 bytes opens; with the"
      " last chunk dropped: truncated; with chunks 0 and 1 swapped: damaged; with the last chunk repeated:"
      " data after the final chunk; with the slot's memory changed or the second passphrase: wrong passphrase;"
      " with the slot's memory 2^32 - 1 KiB or four lanes: parameters refused before deriving; an empty"
      " chunk before the last: refused; with other words: damaged; E10b with a passphrase: needs the 24 words")

# ---------------------------------------------------- the watch bundle ----------
# storage-encryption.md section 8.7, draft 3. The envelope only: the contents' records
# are spec/exit.md's. KB is a random root key kept in the OS key store; the bundle and
# the watcher's log have their own keys under it (review F5).
KB = tv("watch bundle key")
BUNDLE_ID = tv("watch bundle id", 16)
KWB = keys(KB, "watch bundle", chain + BUNDLE_ID)
_bh = b"GZWATCH1" + u8(1) + chain + BUNDLE_ID + u64(7)
BUNDLE_PLAIN = tlv([(2, b"test contents: see spec/exit.md")])
e_bundle = _bh + sealed(KWB, "watch bundle 7", BUNDLE_PLAIN, _bh)


def open_bundle(data, kb, last_counter=0):
    if data[:8] != b"GZWATCH1" or data[8] != 1 or data[9:41] != chain:
        return "not a bundle of this network"
    head = data[:65]
    pt = unseal(keys(kb, "watch bundle", chain + data[41:57]), data[65:], head)
    if pt is None:
        return "damaged"
    if int.from_bytes(head[57:65], "big") < last_counter:
        return "older than the last bundle seen"
    return pt


assert open_bundle(e_bundle, KB) == BUNDLE_PLAIN
_bad = bytearray(e_bundle); _bad[64] ^= 0x01                         # counter 7 -> 6
assert open_bundle(bytes(_bad), KB) == "damaged"
assert open_bundle(e_bundle, KB, last_counter=8) == "older than the last bundle seen"
assert open_bundle(e_bundle, MSK) == "damaged"
_kwl = keys(KB, "watch log", chain + tv("watch log file id", 16))
assert unseal(_kwl, e_bundle[65:], _bh) is None                      # the log key cannot open the bundle
print("\n== vector E12, watch-and-exit bundle watch.gzw (65-byte clear header): bundle_id"
      " sha256('gazpacho test watch bundle id')[0:16], counter 7, contents one placeholder TLV record"
      " (spec/exit.md defines them)")
print("  root key KB = sha256('gazpacho test watch bundle key') =", KB.hex())
print("  bundle key  =", KWB[0].hex())
show("bundle", e_bundle)
print("== vector E13 (refuse): E12 with its counter changed: damaged; opened after counter 8 was seen:"
      " older than the last bundle seen; under the storage key, or under the watcher log's key: damaged")

# ---------------------------------------------------- the penalty file ----------
# Section 8.7.6, draft 3 (review round 2, R2-1 and R2-4). watch.gzp: a 97-byte header
# (magic, format, chain, file_id, a header tag under KWP), then entries in the
# framing of section 5.4 under KWP: kind 2 penalty entries, incarnation 0, sequence =
# the entry's number from 1; kind 3 sync marks. A penalty entry's payload is
# spec/exit.md 5.6's penalty entry, a TLV stream whose type 2 is the journal file_id
# and type 4 the sync-mark offset (u64) of the batch that recorded the host's
# revocation; the vector's other record is an odd placeholder (type 99) standing for
# exit.md's types 6 to 14. The OS key store keeps the number of the last penalty
# entry beside KB; a file whose last entry is below it is refused as short.
P_MAGIC = b"GZPENALT"
PFILE_ID = tv("watch penalty file id", 16)
KWP = keys(KB, "watch penalties", chain + PFILE_ID)
_ph = P_MAGIC + u8(1) + chain + PFILE_ID
p_header = _ph + sealed(KWP, "penalty header", b"", _ph)
assert len(p_header) == 97
PEN_ENTRY = tlv([(2, FILE_ID), (4, u64(off_m2)), (99, b"test penalty: see spec/exit.md")])
_p_off1 = len(p_header)
p_e1 = eentry(2, 0, 1, PEN_ENTRY, _p_off1, "penalty entry 1", kj=KWP, file_id=PFILE_ID)
_p_off2 = _p_off1 + len(p_e1)
p_m1 = eentry(3, 0, 0, u64(_p_off2), _p_off2, "penalty mark 1", kj=KWP, file_id=PFILE_ID)
e_penalties = p_header + p_e1 + p_m1


def open_penalties(data, kb, count_seen):
    """Returns (journal file_id, mark offset) of the newest penalty entry, or a refusal."""
    if data[:8] != P_MAGIC or data[8] != 1 or data[9:41] != chain:
        return "not a penalty file of this network"
    fid = data[41:57]
    kwp = keys(kb, "watch penalties", chain + fid)
    if unseal(kwp, data[57:97], data[:57]) != b"":
        return "damaged"
    pos, n, newest = 97, 0, None
    while pos + 4 <= len(data):
        ln = int.from_bytes(data[pos:pos + 4], "big")
        if ln < 61 or pos + 4 + ln > len(data):
            break
        head = data[pos:pos + 21]
        pt = unseal(kwp, data[pos + 21:pos + 4 + ln], fid + u64(pos) + head)
        if pt is None:
            break
        if head[4] == 2:
            seq = int.from_bytes(head[13:21], "big")
            if seq != n + 1:
                return "damaged"
            rec = read_tlv(pt)
            n, newest = seq, (rec[2], int.from_bytes(rec[4], "big"))
        pos += 4 + ln
    if n < count_seen:
        return "shorter than the last count seen"
    return newest


assert open_penalties(e_penalties, KB, 1) == (FILE_ID, off_m2)
assert open_penalties(e_penalties, KB, 2) == "shorter than the last count seen"
assert open_penalties(p_header, KB, 1) == "shorter than the last count seen"   # cut at an entry boundary
assert open_penalties(e_penalties, MSK, 1) == "damaged"
assert unseal(KWB, p_e1[21:], FILE_ID + u64(_p_off1) + p_e1[:21]) is None       # the bundle key cannot open it
print(f"\n== vector E13p, penalty file watch.gzp ({len(e_penalties)} bytes): file_id sha256('gazpacho test"
      f" watch penalty file id')[0:16]; one penalty entry (sequence 1) naming E5's journal and its sync mark at"
      f" {off_m2}, then a sync mark at {_p_off2}. Nonce input labels 'penalty header', 'penalty entry 1',"
      " 'penalty mark 1'")
print("  penalty key KWP =", KWP[0].hex())
show("penalty file", e_penalties)
print("  refusals: with the key store's count at 2, or the file cut back to its header: shorter than the last"
      " count seen; under the storage key: damaged")

# ---------------------------------------------------- the attempts file ---------
# Section 12.3, draft 3 (review F20, round 2 R2-9): keyed under KA when KB is in an OS
# store, and carrying a counter whose highest value is kept in the OS store beside KB,
# so an older valid file put back by a folder-only writer is read as the strictest state.
ATT_LEN = 85


def attempts_file(counter, wrong, last_s, until_s, kb=None):
    body = (b"GZTRIES1" + chain + u64(counter) + u32(wrong) + u64(last_s) + u64(until_s)
            + u8(2 if kb else 1))
    if kb:
        return body + hmac.new(derive(kb, "attempts", chain), body, hashlib.sha256).digest()[:16]
    return body + hashlib.sha256(body).digest()[:16]


def read_attempts(data, kb=None, counter_seen=0, now=1_794_000_000):
    strict = ("strictest", now + 901)   # 15 minutes from any moment in the second `now`, rounded up
    if len(data) != ATT_LEN or data[:8] != b"GZTRIES1" or data[8:40] != chain:
        return strict
    body, mode = data[:69], data[68]
    want = (hmac.new(derive(kb, "attempts", chain), body, hashlib.sha256).digest()[:16] if mode == 2 and kb
            else hashlib.sha256(body).digest()[:16] if mode == 1 else None)
    if want is None or not hmac.compare_digest(want, data[69:]) or (kb and mode != 2):
        return strict
    if int.from_bytes(data[40:48], "big") < counter_seen:
        return strict
    return int.from_bytes(data[48:52], "big"), int.from_bytes(data[60:68], "big")


def attempts_end(now_ms, delay_s):
    """12.3: a delay's end in whole seconds, rounded up from now_ms + the delay."""
    return -(-(now_ms + delay_s * 1000) // 1000)


# Refused while the current second is below the end: never less than the delay from the answer.
assert attempts_end(1_794_000_000_999, 1) == 1_794_000_002
assert attempts_end(1_794_000_000_000, 1) == 1_794_000_001
assert all(attempts_end(t, d) * 1000 >= t + d * 1000 > (attempts_end(t, d) - 1) * 1000
           for t in range(1_794_000_000_000, 1_794_000_002_000) for d in (1, 2, 900))

at = attempts_file(9, 6, 1_793_999_990, 1_794_000_030, kb=KB)
assert len(at) == ATT_LEN
assert read_attempts(at, kb=KB, counter_seen=9) == (6, 1_794_000_030)
_bad = bytearray(at); _bad[51] = 0                                    # count reset by a folder writer
assert read_attempts(bytes(_bad), kb=KB, counter_seen=9)[0] == "strictest"
assert read_attempts(attempts_file(0, 0, 0, 0), kb=KB)[0] == "strictest"   # a plain file where KB exists
_older = attempts_file(8, 0, 0, 0, kb=KB)                             # an older valid file put back
assert read_attempts(_older, kb=KB, counter_seen=8) == (0, 0)
assert read_attempts(_older, kb=KB, counter_seen=9)[0] == "strictest"
print(f"\n== vector E14, attempts file attempts.gza ({ATT_LEN} bytes), keyed under KB: counter 9, 6 wrong in a"
      " row, last at 1793999990, blocked until 1794000030")
show("attempts file", at)
print("  with the count rewritten, replaced by an unkeyed file while KB exists, or replaced by an older valid"
      " file (counter 8) once the key store has seen counter 9: read as the strictest state")

# ---------------------------------------------------- local-api.md 7.4 ----------
# The request digest (RFC 8785, JCS), kept in section E because it is this writer's
# section; local-api.md 7.4 cites it as vector E15. Integers only (local-api.md 7.1);
# member names sorted by UTF-16 code units; strings escape only the control
# characters, '"' and '\', with the short forms where they exist and lowercase \u00xx
# otherwise. The top-level "passphrase" member is removed before digesting.
def jcs(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if v is None:
        return "null"
    if isinstance(v, int):
        assert -(2 ** 53 - 1) <= v <= 2 ** 53 - 1
        return str(v)
    if isinstance(v, str):
        short = {0x08: "\\b", 0x09: "\\t", 0x0a: "\\n", 0x0c: "\\f", 0x0d: "\\r", 0x22: '\\"', 0x5c: "\\\\"}
        out = []
        for ch in v:
            c = ord(ch)
            assert not 0xd800 <= c <= 0xdfff
            out.append(short[c] if c in short else f"\\u{c:04x}" if c < 0x20 else ch)
        return '"' + "".join(out) + '"'
    if isinstance(v, list):
        return "[" + ",".join(jcs(x) for x in v) + "]"
    if isinstance(v, dict):
        names = sorted(v, key=lambda k: k.encode("utf-16-be"))
        return "{" + ",".join(jcs(k) + ":" + jcs(v[k]) for k in names) + "}"
    raise ValueError(v)


def request_digest(body):
    body = {k: x for k, x in body.items() if k != "passphrase"}
    return hashlib.sha256(jcs(body).encode("utf-8")).digest()


JCS_BODY = {"request_id": "e15_test_request_0001", "passphrase": "not digested",
            "name": "Café ½ \U0001f600 tab\there", "note": "unit\u001fsep \"q\" \\",
            "confirm_funding_sat": 250000, "draft": {"z": [3, 2, 1], "a": {"b": True, "a": None}},
            "été": -7, "Zed": 0}
_jcs = jcs({k: x for k, x in JCS_BODY.items() if k != "passphrase"})
assert request_digest(JCS_BODY) == request_digest(dict(JCS_BODY, passphrase="another"))
assert request_digest(JCS_BODY) == request_digest(dict(reversed(list(JCS_BODY.items()))))
assert jcs({"\U0001f600": 1, "￿": 2}) == '{"\U0001f600":1,"￿":2}'   # UTF-16 order, not code points
print("\n== vector E15 (for local-api.md 7.4), request digest under RFC 8785: the body below, with its"
      " top-level passphrase removed, in canonical form (UTF-8), and its SHA-256")
print("  canonical, non-ASCII written here as Python escapes (the bytes below are UTF-8):",
      _jcs.encode("ascii", "backslashreplace").decode("ascii"))
show("canonical bytes", _jcs.encode("utf-8"))
print("  digest =", request_digest(JCS_BODY).hex())
print("  the same digest for any member order and any passphrase value; names of this API are ASCII, where"
      " UTF-16 order equals byte order; a name outside the BMP sorts before U+FFFF (shown above)")
print("\n== storage-encryption.md: section E done")


# ============================================================== exit.md =====
# Section X, draft 2 (2026-11-12, after docs/reviews/review-exit-d1.md). The
# deadline arithmetic of spec/exit.md section 4, the transaction sizes it uses,
# and the keyless anchor-only child of section 6.2. Everything here is integer
# arithmetic on heights, sizes and fees; none of it signs anything. The timeout
# formula is the import's (core/superscalar/src/factory.c:1475, :1635-1644,
# :1314); the sizes follow tx_builder.c:65-100 and BIP 141.
# Draft 2: X2 prints the depth of every member at 3 to 16 members (F11); X3 adds
# the signing-time check and unlock_by recomputed from the missing steps (F6);
# X4 adds the host's payment rule H18 (F8); X5 is the new tip estimate, which
# advances with the clock and never freezes (F1); X8 is the pinning threshold
# of the anchor-only child (F3); X9 is move_by and the wind-down for the proposed Slice 3
# terms T1-long (F9; named T1-long, not T3, after cross-spec review 1, D14: T3 is a
# terms.md vector).

X_STEP = 5                      # TIMEOUT_STEP_BLOCKS, factory.c:1475
X_BURY = 3                      # B: burial depth, signet (safety-rule.md 12 value 3)
X_ALLOW = 6                     # A: confirmation allowance per transaction, signet (12 value 6)
X_M_SAFE = 6                    # M_safe (safety-rule.md 12 value 6)
X_M_LAG = 2                     # M_lag: chain-view lag
X_M_SPIKE = 6                   # M_spike: fee spike, signet placeholder
X_M = X_M_SAFE + X_M_LAG + X_M_SPIKE
X_M_HOST = X_M_SAFE + X_M_LAG   # the host's margin (exit.md 9.3)
X_PAY_STOP = X_ALLOW            # no new payment within one allowance of leave_by
X_ANCHOR = 240                  # ANCHOR_OUTPUT_AMOUNT, channel.h:16
X_BLOCK_FAST_S = 300            # exit.md 4.5: blocks assumed at most twice as fast as 600 s
X_GRACE_S = 1800                # exit.md 4.5: after a start or a wake, floor-only triggers wait this long
X_FUNDING_DEADLINE = 36         # safety-rule.md 12 value 4


def x_cltv_feeding(E, j, kind):
    """Height in the host-only timeout leaf of the output that feeds the node at
    depth j (factory.c:1635-1644). kind 'fixed' or 'leaf_kickoff' uses ko_cltv,
    'leaf' (the leaf transaction, a state node) uses st_cltv. The channel output
    of a pseudo-Spilman leaf copies the leaf node's spending script
    (factory.c:1314), so it carries the 'leaf' height too."""
    if j == 0:
        return None             # the root kickoff spends the funding output: no timeout
    if kind == "leaf":
        return E - 2 * j * X_STEP
    return E - (2 * j - 1) * X_STEP


def x_path_timeouts(E, d):
    """[(transaction, height of the timeout on the output it spends)] for a
    member whose leaf is at depth d, then the channel output."""
    rows = [(f"fixed kickoff, depth {j}", x_cltv_feeding(E, j, "fixed")) for j in range(d)]
    rows.append((f"leaf kickoff, depth {d}", x_cltv_feeding(E, d, "leaf_kickoff")))
    rows.append((f"leaf transaction, depth {d}", x_cltv_feeding(E, d, "leaf")))
    rows.append(("commitment (spends the channel output)", x_cltv_feeding(E, d, "leaf")))
    return rows


def x_h_leaf(E, d):
    return E - 2 * d * X_STEP


def x_n_path(d):
    return d + 3                # d fixed kickoffs, leaf kickoff, leaf transaction, commitment


def x_last_safe_confirm(E, d, bury=X_BURY):
    # The host's timeout spend has nLockTime = H_leaf (factory.c:4856-4861), so it can
    # first be mined in block H_leaf + 1. Ours must have `bury` confirmations at tip H_leaf.
    return x_h_leaf(E, d) - (bury - 1)


def x_leave_by(E, d, n_missing=None, allow=X_ALLOW, m=X_M):
    n = x_n_path(d) if n_missing is None else n_missing
    return x_last_safe_confirm(E, d) - n * allow - m


def x_step_due(E, d, i, n_missing=None, allow=X_ALLOW, m=X_M):
    """Latest height at which missing step i (1 = first) must be confirmed."""
    n = x_n_path(d) if n_missing is None else n_missing
    return x_last_safe_confirm(E, d) - (n - i) * allow - m


def x_vsize_tree(k_outputs):
    """A tree transaction: 1 key-path input, k P2TR outputs and the 240-sat P2A.
    Unsigned bytes 64 + 43 k; signed vsize ceil((4 (64 + 43 k) + 2 + 66) / 4)."""
    unsigned = 4 + 1 + 41 + 1 + 43 * k_outputs + 13 + 4
    assert unsigned == 64 + 43 * k_outputs
    return -(-(4 * unsigned + 2 + 66) // 4)


assert x_vsize_tree(2) == 167 and x_vsize_tree(4) == 253   # terms.md 4.2: V = 167, 253


def x_path_shape(levels, n, member):
    """Leaf depth of member `member` (0-based, in placement order), and the number
    of outputs (without the anchor) of each tree transaction on its path."""
    def walk(m, d, offset):
        a = levels[d] if d < len(levels) else levels[-1]
        if a == LEAF_PS:
            if m == 1:
                return [1, 2] if offset == member else None    # leaf kickoff: 1 output; leaf: 2
            left = m // 2
            parts = [left, m - left]
        else:
            parts, rem = [], m
            for j in range(a):
                if rem == 0:
                    break
                c = min(rem, -(-rem // (a - j)))
                parts.append(c)
                rem -= c
        off = offset
        for c in parts:
            if off <= member < off + c:
                below = walk(c, d + 1, off)
                return [len(parts)] + below
            off += c
        return None
    outs = walk(n, 0, 0)
    return len(outs) - 2, outs


# The keyless anchor-only child (exit.md 6.2): one input spending the parent's
# pay-to-anchor output with an empty scriptSig and no witness, one zero-value
# OP_RETURN output of 3 zero bytes, so the transaction is exactly 65 bytes, the
# smallest standard non-witness size. Its whole input, 240 sat, is its fee.
def x_anchor_child(parent_txid_display: bytes, anchor_vout: int, version: int) -> bytes:
    prev = parent_txid_display[::-1]
    tx = (version.to_bytes(4, "little") + b"\x01" + prev + anchor_vout.to_bytes(4, "little")
          + b"\x00" + (0xFFFFFFFD).to_bytes(4, "little") + b"\x01" + (0).to_bytes(8, "little")
          + b"\x05" + b"\x6a\x03\x00\x00\x00" + (0).to_bytes(4, "little"))
    assert len(tx) == 65
    return tx


def x_txid(tx: bytes) -> str:
    return hashlib.sha256(hashlib.sha256(tx).digest()).digest()[::-1].hex()


def x_package_rate_kvb(fee_parent, v_parent, fee_child, v_child):
    """Package fee rate in sat per 1000 vB, rounded down."""
    return (1000 * (fee_parent + fee_child)) // (v_parent + v_child)


# A wallet-funded child: inputs the P2A (no witness) and one P2TR key-path coin
# (64-byte signature), one P2TR change output. Non-witness 4+1+2*41+1+43+4 = 135;
# witness: marker and flag 2, P2A item count 1, P2TR count 1 + length 1 + 64.
X_V_CHILD_WALLET = -(-(4 * 135 + 2 + 1 + 66) // 4)
assert X_V_CHILD_WALLET == 153


def x_child_fee(rate_kvb, fee_parent, v_parent, v_child=X_V_CHILD_WALLET):
    """Child fee so that the package pays at least rate_kvb."""
    return max(0, -(-(rate_kvb * (v_parent + v_child)) // 1000) - fee_parent)


print("\n== exit.md: section X, deadline arithmetic (signet constants B=%d, A=%d, M=%d+%d+%d=%d)"
      % (X_BURY, X_ALLOW, X_M_SAFE, X_M_LAG, X_M_SPIKE, X_M))
X_TIP = 290_000
X_E = X_TIP + 144 + 36            # T1: lifetime 144, wind-down 36 (terms.md T1)
print(f"  T1 factory proposed at tip {X_TIP}: end height E = {X_E}; lifetime ends at {X_TIP + 144}")

print("\n== X1: host-only timeouts on a member's path, leaf depth d (the root kickoff has none)")
for d in (1, 2, 3):
    print(f"  d = {d}:")
    for name, h in x_path_timeouts(X_E, d):
        print(f"    {name:40s} spends an output timing out at {'none' if h is None else h}"
              + ("" if h is None else f" (E - {X_E - h})"))
    hs = [h for _, h in x_path_timeouts(X_E, d) if h is not None]
    assert min(hs) == x_h_leaf(X_E, d) == X_E - 10 * d
print("  so H_leaf = E - 10 d, not E - 5 d: two tree transactions (kickoff and leaf) per leaf depth,"
      " and fixed levels step by 10 too")

print("\n== X2: path shapes and sizes for T1 (each transaction pays 0.1 sat/vB for its own size)")
for n, member in ((3, 0), (3, 1), (4, 0), (5, 0), (5, 4), (8, 0), (16, 0), (16, 15)):
    levels = (SHAPE_T1[0][1] if n <= 4 else SHAPE_T1[1][1]) + [LEAF_PS]
    d, outs = x_path_shape(levels, n, member)
    assert d == [dd for dd, _ in split_walk(levels, n)][member]
    sizes = [x_vsize_tree(k) for k in outs]
    fees = [tree_fee(100, k) for k in outs]
    assert fees == [-(-100 * v // 1000) for v in sizes]
    print(f"  {n:2d} members, member {member + 1:2d}: leaf depth d = {d}, tree transactions {len(outs)} = d + 2,"
          f" vsizes {sizes}, fees {fees} sat; with the commitment, n = {x_n_path(d)} transactions")
# F11: the depth of every member, by member count (the split rule decides, not a range).
x_depths = {}
for n in range(3, 17):
    levels = (SHAPE_T1[0][1] if n <= 4 else SHAPE_T1[1][1]) + [LEAF_PS]
    ds = [dd for dd, _ in split_walk(levels, n)]
    x_depths[n] = ds
    print(f"  {n:2d} members: leaf depths {ds}")
assert x_depths[3] == [1, 2, 2] and set(x_depths[4]) == {2} and 1 in x_depths[5] and 1 in x_depths[7]
assert set(x_depths[8]) == {2} and set(x_depths[9]) == {2, 3} and set(x_depths[15]) == {2, 3}
assert set(x_depths[16]) == {3}

print("\n== X3: start leaving by, step deadlines, and the T1 wind-down shortfall")
for d in (1, 2, 3):
    lb = x_leave_by(X_E, d)
    lsc = x_last_safe_confirm(X_E, d)
    dues = [x_step_due(X_E, d, i) for i in range(1, x_n_path(d) + 1)]
    assert dues[-1] == lsc - X_M and dues[0] == lb + X_ALLOW
    lead = X_E - lb
    print(f"  d = {d}: H_leaf = {x_h_leaf(X_E, d)}, last safe confirmation = {lsc}, "
          f"leave_by = {lb} (E - {lead}), step deadlines {dues}")
    print(f"         lead time E - leave_by = {lead} blocks against wind-down 36: "
          + ("inside the wind-down" if lead <= 36 else f"starts {lead - 36} blocks before the lifetime ends"))
    hf = x_last_safe_confirm(X_E, d) - x_n_path(d) * X_ALLOW - X_M_HOST
    assert hf == lb + X_M_SPIKE
    print(f"         host_force_by = {hf} (leave_by + {hf - lb})")
assert x_leave_by(X_E, 1) == X_E - 50 and x_leave_by(X_E, 2) == X_E - 66 and x_leave_by(X_E, 3) == X_E - 82
# Part of the path already on chain (U-a'): only the missing steps count.
for missing in (5, 3, 1):
    print(f"  d = 2 with {missing} of 5 steps missing: leave_by = {x_leave_by(X_E, 2, missing)}")
assert x_leave_by(X_E, 2, 1) == X_E - 20 - 2 - 6 - 14
print(f"  smallest wind-down at which leave_by never falls inside the lifetime: "
      f"{X_E - x_leave_by(X_E, 3)} blocks for d <= 3 (T1 has 36)")
# The signing-time check of exit.md 4.4 (safety-rule.md C8): leave_by with every
# step missing is at least the funding deadline + B + one block of being live.
for d in (1, 2, 3):
    need = X_TIP + X_FUNDING_DEADLINE + X_BURY + 1
    assert x_leave_by(X_E, d) >= need
    print(f"  signing-time check, d = {d}: leave_by {x_leave_by(X_E, d)} >= funding deadline + B + 1 = {need}: passes")


def x_unlock_by(E, d, n_missing, tree_late=False):
    """exit.md 5.6 (draft 2, F6). While the watcher runs and no missing tree step
    is past its step_due, the person's only step is the commitment: unlock by
    last_safe_confirm - A - M. Once a tree step is late (or the watcher was not
    running), unlocking is what helps (the node can bump with wallet coins):
    unlock_by is leave_by recomputed at the steps still missing."""
    if not tree_late:
        return x_last_safe_confirm(E, d) - X_ALLOW - X_M
    return x_leave_by(E, d, n_missing)


for n_miss, late in ((5, False), (3, False), (3, True), (2, True), (1, False)):
    u = x_unlock_by(X_E, 2, n_miss, late)
    print(f"  d = 2, {n_miss} of 5 steps missing, tree steps {'late' if late else 'on time'}: "
          f"unlock_by = {u} (E - {X_E - u})")
assert x_unlock_by(X_E, 2, 5) == X_E - 42 and x_unlock_by(X_E, 2, 3, True) == X_E - 54

print("\n== X4: payments against the exit (d = 2, every step missing)")
d = 2
n = x_n_path(d)
min_delta = (n + 1) * X_ALLOW + (X_BURY - 1) + X_M
print(f"  an incoming payment is accepted at tip t only if its expiry h >= t + {min_delta}"
      f" ((n + 1) A + (B - 1) + M, n = {n}); invoices ask min_final_cltv_expiry_delta >= {min_delta}")
h = X_TIP + 100
print(f"  an incoming payment expiring at {h} whose secret is released and not yet removed goes on chain by "
      f"{h - (X_BURY - 1) - (n + 1) * X_ALLOW - X_M}")
print(f"  no new payment once the tip reaches leave_by - {X_PAY_STOP} = {x_leave_by(X_E, d) - X_PAY_STOP}")
W = 2016
c = X_TIP + 120
print(f"  a revoked host commitment confirmed at {c} with to_self_delay W = {W} (example; channel.md sets W):"
      f" the penalty must be confirmed by {c + W - X_BURY} (c + W - B) and sent by"
      f" {c + W - X_BURY - X_ALLOW - X_M} (c + W - B - A - M)")


def x_min_final(d):
    """exit.md 4.4: the member's min_final_cltv_expiry_delta, n = d + 3."""
    return (x_n_path(d) + 1) * X_ALLOW + (X_BURY - 1) + X_M


def x_host_delta(d):
    """exit.md 9.5, rule H18: the host's cltv_expiry_delta toward a member at
    depth d covers the member's whole path, the host's commitment and its
    HTLC-timeout transaction: (n + 1) A + (B - 1) + M_host, n = d + 3."""
    return (x_n_path(d) + 1) * X_ALLOW + (X_BURY - 1) + X_M_HOST


for d in (1, 2, 3):
    print(f"  H18, member at d = {d}: the host's delta toward it >= {x_host_delta(d)};"
          f" the member's own min_final >= {x_min_final(d)}")
assert x_host_delta(1) == 40 and x_host_delta(3) == 52 and x_min_final(2) == 52

print("\n== X5: the tip estimate (exit.md 4.5, draft 2): it advances with the clock and never freezes")


def x_view_tip(claims, checked):
    """A claim counts only when a second right-network server reaches it, or when
    its headers were checked. claims: tips claimed (no headers); checked: tips
    whose headers the program checked."""
    agreed = sorted(claims, reverse=True)[1] if len(claims) >= 2 else None
    cands = [t for t in [agreed] + list(checked) if t is not None]
    return max(cands) if cands else None


def x_tip_deadline(view_tip, anchor_tip, anchor_time, now, in_grace=False):
    """T_dl = max(T_view, T_a + floor((now - t_a) / BLOCK_FAST_S)). The anchor
    (T_a, t_a) is the highest agreed or header-checked tip, with t_a the earlier
    of when it was first seen and its header's timestamp. In the grace after a
    start or a wake, triggers driven by the clock term alone wait: T_view only."""
    floor = anchor_tip + max(0, now - anchor_time) // X_BLOCK_FAST_S
    if view_tip is None:
        view_tip = anchor_tip
    return view_tip if in_grace else max(view_tip, floor)


def x_tip_draft1(t0, t0_time, now, claims):
    bound = t0 + -(-(now - t0_time) // X_BLOCK_FAST_S)
    return max(t0, min(max(claims) if claims else t0, bound))


T0, t0 = X_E - 80, 1_800_000_000
WEEK = 7 * 86400
rows = [
    # (case, claims, checked, anchor tip, anchor time, now, grace, real tip at the expected 600 s)
    ("trusted, 2 min after the tip's block", [T0, T0], [T0], T0, t0, t0 + 120, False, T0),
    ("trusted, 10 min, no block yet", [T0, T0], [T0], T0, t0, t0 + 600, False, T0 + 1),
    ("trusted, a natural one-hour gap", [T0, T0], [T0], T0, t0, t0 + 3600, False, T0),
    ("every server hides blocks for 4 hours", [T0, T0], [T0], T0, t0, t0 + 14400, False, T0 + 24),
    ("no server answers for 4 hours", [], [], T0, t0, t0 + 14400, False, T0 + 24),
    ("offline by choice for a day", [], [], T0, t0, t0 + 86400, False, T0 + 144),
    ("one server claims +40 without headers, 1 hour", [T0 + 40, T0], [T0], T0, t0, t0 + 3600, False, T0 + 6),
    ("one server shows +3 with checked headers, 1 hour", [T0 + 3, T0], [T0 + 3], T0 + 3, t0 + 3000, t0 + 3600, False, T0 + 4),
    ("a week asleep; two servers check headers to +1008, tip 3 min old; one liar claims +1900",
     [T0 + 1900, T0 + 1008, T0 + 1008], [T0 + 1008], T0 + 1008, t0 + WEEK - 180, t0 + WEEK, False, T0 + 1008),
    ("a week asleep, first 30 min after waking, no server has answered", [], [], T0, t0, t0 + WEEK + 600, True, T0 + 1009),
    ("a week asleep, grace over, still no server answers", [], [], T0, t0, t0 + WEEK + X_GRACE_S, False, T0 + 1011),
]
for case, claims, checked, ta, tt, now, grace, real in rows:
    view = x_view_tip(claims, checked)
    est = x_tip_deadline(view, ta, tt, now, grace)
    old = x_tip_draft1(T0, t0, now, claims)
    print(f"  {case}: T_view {view if view is not None else 'none'}, estimate T0 + {est - T0}"
          f" (draft 1: T0 + {old - T0}; the chain at 600 s per block: T0 + {real - T0})")
    if not grace:
        assert est >= real, case          # never behind the chain at its expected pace
r_hide = x_tip_deadline(x_view_tip([T0, T0], [T0]), T0, t0, t0 + 14400)
assert r_hide == T0 + 48 and x_tip_draft1(T0, t0, t0 + 14400, [T0, T0]) == T0     # draft 1 froze
r_wake = x_tip_deadline(x_view_tip([T0 + 1900, T0 + 1008, T0 + 1008], [T0 + 1008]), T0 + 1008, t0 + WEEK - 180, t0 + WEEK)
assert r_wake == T0 + 1008                                                          # the liar is not counted
assert x_tip_draft1(T0, t0, t0 + WEEK, [T0 + 1900, T0 + 1008]) == T0 + 1900          # draft 1 started at once
lb = x_leave_by(X_E, 2)
s_needed = (lb - T0) * X_BLOCK_FAST_S
print(f"  with every server hiding from T0 = {T0} (E - {X_E - T0}), the estimate reaches leave_by {lb} (d = 2) after"
      f" {s_needed} s, when the chain at 600 s per block is at {T0 + s_needed // 600}: the exit starts"
      f" {lb - (T0 + s_needed // 600)} blocks early, never late")
ob_end = lb - X_ALLOW
print(f"  offline by choice from T0 ends itself when the estimate reaches leave_by - A = {ob_end}:"
      f" after {(ob_end - T0) * X_BLOCK_FAST_S} s")
print(f"  the grace after a start or a wake can delay a clock-only trigger by at most"
      f" {X_GRACE_S // X_BLOCK_FAST_S} blocks (<= M_safe = {X_M_SAFE})")
assert X_GRACE_S // X_BLOCK_FAST_S <= X_M_SAFE

print("\n== X6: the anchor-only child, keyless (exit.md 6.2)")
x_parent = hashlib.sha256(b"gazpacho test exit parent").digest()
child = x_anchor_child(x_parent, 2, 3)
print("  parent txid (test value, display order) =", x_parent.hex(), " anchor vout 2, version 3 (TRUC)")
show("anchor-only child (65 bytes, no witness)", child)
print("  txid =", x_txid(child))
for k, fee in ((1, 13), (2, 17), (4, 26)):
    v = x_vsize_tree(k)
    r = x_package_rate_kvb(fee, v, X_ANCHOR, 65)
    print(f"  parent {v} vB paying {fee} sat ({1000 * fee // v} sat/kvB) + anchor-only child: package {r} sat/kvB")
assert x_package_rate_kvb(17, 167, 240, 65) == 1107

print("\n== X7: wallet-funded child (P2A + one P2TR coin, change to P2TR): %d vB; fee for a package rate" % X_V_CHILD_WALLET)
X_LADDER = [2_000, 5_000, 10_000, 20_000, 50_000, 100_000, 200_000]   # sat/kvB, exit.md 6.6
X_INCREMENTAL_KVB = 100         # Bitcoin Core 29.1 and later: -incrementalrelayfee 100 sat/kvB


def x_replaces(fee_new, v_new, fee_old, v_old, fee_parent, v_parent):
    """exit.md 6.3: a child replacing another on the same anchor must (a) pay at
    least the old fee plus the incremental fee on its own size (BIP 125 rule 4),
    (b) have a higher fee rate of its own than the child it replaces (the
    pre-cluster rule 6), and (c) give the parent a higher package rate (the
    cluster mempool's diagram check, 31.0 and later)."""
    a = fee_new >= fee_old + -(-(X_INCREMENTAL_KVB * v_new) // 1000)
    b = fee_new * v_old > fee_old * v_new
    c = (fee_parent + fee_new) * (v_parent + v_old) > (fee_parent + fee_old) * (v_parent + v_new)
    return a and b and c


# A wallet child at a package rate of 1 sat/vB does NOT replace the anchor-only child:
assert not x_replaces(x_child_fee(1_000, 17, 167), X_V_CHILD_WALLET, X_ANCHOR, 65, 17, 167)
x_min_first = next(f for f in range(X_ANCHOR, 10_000)
                   if x_replaces(f, X_V_CHILD_WALLET, X_ANCHOR, 65, 17, 167))
print(f"  the smallest wallet child that replaces the anchor-only child of the 167 vB leaf transaction:"
      f" fee {x_min_first} sat, package {x_package_rate_kvb(17, 167, x_min_first, X_V_CHILD_WALLET)} sat/kvB"
      f" (a 1 sat/vB rung, fee {x_child_fee(1_000, 17, 167)}, would be refused)")


def x_ladder(fee_parent, v_parent):
    """exit.md 6.6: each rung pays the larger of its rate's fee and the smallest
    fee that replaces the rung below (rung 0 is the anchor-only child)."""
    out, prev_f, prev_v = [], X_ANCHOR, 65
    for r in X_LADDER:
        f = x_child_fee(r, fee_parent, v_parent)
        while not x_replaces(f, X_V_CHILD_WALLET, prev_f, prev_v, fee_parent, v_parent):
            f += 1
        out.append((r, f))
        prev_f, prev_v = f, X_V_CHILD_WALLET
    return out


for v_p, f_p in ((124, 13), (167, 17), (253, 26)):
    rungs = x_ladder(f_p, v_p)
    print(f"  parent {v_p} vB paying {f_p} sat: rung fees "
          + ", ".join(f"{r / 1000:g} sat/vB {f}" for r, f in rungs))
assert x_ladder(17, 167)[0] == (2_000, 623) and x_ladder(13, 124)[0] == (2_000, 565)

print("\n== X8: pinning the anchor-only child (exit.md 6.5, F3): someone spends the anchor first")
# TRUC parent (BIP 431): the attacker's child is at most 1,000 vB. The member's
# anchor-only child (240 sat, 65 vB) replaces it only under 6.3's (a) to (c).
X_TRUC_CHILD_MAX = 1000
x_pin_f = next(f for f in range(0, 1000)
               if not x_replaces(X_ANCHOR, 65, f, X_TRUC_CHILD_MAX, 17, 167))
x_pin_rate = x_package_rate_kvb(17, 167, x_pin_f, X_TRUC_CHILD_MAX)
print(f"  TRUC parent 167 vB paying 17 sat: a {X_TRUC_CHILD_MAX} vB child paying {x_pin_f} sat or more cannot be"
      f" replaced by the anchor-only child; the step's package rate falls to {x_pin_rate} sat/kvB"
      f" (from 1107); the attacker pays only if it is mined")
assert x_pin_f == 234 and x_pin_rate == 215
x_out_truc = next(f for f in range(0, 100_000)
                  if x_replaces(f, X_V_CHILD_WALLET, x_pin_f, X_TRUC_CHILD_MAX, 17, 167))
print(f"  a member with a coin replaces that pin with a wallet child of at least {x_out_truc} sat"
      f" (more if the market rate needs it)")
# Every tree transaction is TRUC since the re-import of SuperScalar 50f7fa13: the version-2 case
# (a 100,000 vB pin for about 10,000 sat) no longer arises and is no longer computed.

print("\n== X9: move_by and the wind-down a Slice 3 term needs (exit.md 12 point 1, F9; MULTI-FACTORY.md 4.1)")


def x_move_by(E, d_src, d_dst):
    """MULTI-FACTORY.md 4.1 for a move through the same host (path B):
    move_by = leave_by(source) - (host's delta toward the destination, H18
    + the destination's min_final) - A (claim on chain) - M."""
    return x_leave_by(E, d_src) - (x_host_delta(d_dst) + x_min_final(d_dst)) - X_ALLOW - X_M


worst = 0
for ds in (1, 2, 3):
    for dd in (1, 2, 3):
        mb = x_move_by(X_E, ds, dd)
        worst = max(worst, X_E - mb)
        print(f"  source d = {ds}, destination d = {dd}: move_by = E - {X_E - mb}")
X_T1LONG_MOVE_WINDOW = 40
x_t1long_wd = worst + X_T1LONG_MOVE_WINDOW
print(f"  the earliest move_by is E - {worst}; with a move window of {X_T1LONG_MOVE_WINDOW} blocks"
      f" the wind-down must be at least {x_t1long_wd} (proposed T1-long: lifetime 144, wind-down {x_t1long_wd})")
assert worst == 212 and x_t1long_wd == 252
# The same arithmetic at the design's example mainnet constants (exit.md 4.6), [R]:
mA, mB, mM, mMh, md = 12, 6, 6 + 2 + 144, 6 + 2, 4
m_lead = 10 * md + (mB - 1) + (md + 3) * mA + mM
m_delta = (md + 4) * mA + (mB - 1) + mMh
m_final = (md + 4) * mA + (mB - 1) + mM
m_move = m_lead + m_delta + m_final + mA + mM
print(f"  example mainnet constants (A = {mA}, B = {mB}, M = {mM}, d = {md}): leave_by lead {m_lead},"
      f" host delta {m_delta}, min_final {m_final}, move_by lead {m_move} against a wind-down of 432:"
      f" {'fits' if m_move <= 432 else 'does not fit'}")
assert m_lead == 281 and m_move > 432
print("\n== exit.md: section X done")

# ================================================== terms.md T8: the tree ====
# The tree T1 builds, written out a second time from terms.md 4.2,
# signing-round.md 4.1 and 13 and safety-rule.md C5 (core/tree builds it from
# the same rules in C and through the imported SuperScalar code, and pins the
# txids in tests/reference/tree-from-terms-txids.txt). Advanceless: every
# interior node a fixed kickoff, each member a pseudo-Spilman leaf (a kickoff
# and a leaf transaction), anchors on, no hashes. MuSig2 KeyAgg is BIP 327's,
# keys in the given order. Also the BIP 341 digest of each node, and the tree
# digest and round identifier of messages.md 7.12 and 7.1 for a 4-member T1
# proposal (those sections have no vectors yet). Slow pure-Python curve
# arithmetic: a few seconds.

def t8_point(b33):
    pt = lift_x(int.from_bytes(b33[1:], "big"))
    return pt if pt[1] % 2 == b33[0] % 2 else (pt[0], P - pt[1])


_t8_agg = {}


def t8_keyagg(keys):
    """BIP 327 KeyAgg; returns the aggregate point Q."""
    k = tuple(keys)
    if k not in _t8_agg:
        L = tagged_hash("KeyAgg list", b"".join(keys))
        second = next((x for x in keys[1:] if x != keys[0]), None)
        Q = None
        for x in keys:
            a = 1 if x == second else int.from_bytes(tagged_hash("KeyAgg coefficient", L + x), "big") % N
            Q = point_add(Q, point_mul(t8_point(x), a))
        _t8_agg[k] = Q
    return _t8_agg[k]


def t8_taproot(keys, merkle):
    """(output x-only key, internal x-only key, tweak) for the aggregate tweaked
    with merkle (or BIP 86 when None)."""
    xq = t8_keyagg(keys)[0].to_bytes(32, "big")
    t = tagged_hash("TapTweak", xq + (merkle or b""))
    out = point_add(lift_x(int.from_bytes(xq, "big")), point_mul(G, int.from_bytes(t, "big")))
    return out[0].to_bytes(32, "big"), xq, t


def t8_scriptnum(v):
    if v == 0:
        return b"\x00"
    if v <= 16:
        return bytes([0x50 + v])
    b = v.to_bytes((v.bit_length() + 7) // 8, "little")
    if b[-1] & 0x80:
        b += b"\x00"
    return bytes([len(b)]) + b


def t8_leaf(v, op, host):
    """<v> OP_CLTV (0xb1) or OP_CSV (0xb2) OP_DROP <host x> OP_CHECKSIG, as a TapLeaf hash."""
    s = t8_scriptnum(v) + bytes([op, 0x75, 0x20]) + host[1:] + b"\xac"
    return tagged_hash("TapLeaf", bytes([0xc0, len(s)]) + s)


def t8_children(levels, m, d):
    a = levels[d] if d < len(levels) else levels[-1]
    if a == LEAF_PS:
        return [] if m == 1 else [m // 2, m - m // 2]
    out, rem = [], m
    for j in range(a):
        if rem == 0:
            break
        c = -(-rem // (a - j))
        out.append(c)
        rem -= c
    return out


def t8_build(levels, host, members, E, rate, amount, ftxid, fvout, csv=144):
    """Nodes in the import's order: dicts with kind, keys (signers), cltv,
    sequence, spent (txid, vout, amount, script), outputs, tx, txid, sighash.
    Every transaction is version 3 (TRUC) and pays `rate` for its own size."""
    P2A = bytes.fromhex("51024e73")
    ANCHOR = tree_anchor(rate)
    nodes = []

    def spk(keys, cltv):
        merkle = t8_leaf(cltv, 0xb1, host) if cltv > 0 else None
        out, internal, tweak = t8_taproot(keys, merkle)
        return b"\x51\x20" + out, internal, tweak

    def add(kind, keys, cltv, parent, vout, amt):
        script, internal, tweak = spk(keys, cltv)
        nodes.append(dict(kind=kind, keys=keys, cltv=cltv, parent=parent, vout=vout, amount=amt, script=script,
                          internal=internal, tweak=tweak, outs=[],
                          seq=0xFFFFFFFF if kind == "leaf_kickoff" else 0xFFFFFFFE))
        return len(nodes) - 1

    def sub(first, count, d, parent, vout, amt):
        keys = [host] + members[first:first + count]
        ko = 0 if d == 0 else max(0, E - (2 * d - 1) * 5)
        st = E if d == 0 else max(0, E - 2 * d * 5)
        kids = t8_children(levels, count, d)
        if not kids:                                   # a one-member pseudo-Spilman leaf
            k = add("leaf_kickoff", keys, ko, parent, vout, amt)
            into_leaf = amt - tree_fee(rate, 1) - ANCHOR
            s = add("leaf", keys, st, k, 0, into_leaf)
            nodes[k]["outs"] = [(into_leaf, nodes[s]["script"]), (ANCHOR, P2A)]
            total = into_leaf - tree_fee(rate, 2) - ANCHOR
            half = total // 2
            assert half >= 546
            lout = t8_taproot(keys, t8_leaf(csv, 0xb2, host))[0]
            nodes[s]["outs"] = [(half, nodes[s]["script"]), (total - half, b"\x51\x20" + lout), (ANCHOR, P2A)]
            return
        k = add("fixed", keys, ko, parent, vout, amt)
        budget = amt - tree_fee(rate, len(kids)) - ANCHOR
        per = budget // len(kids)
        firsts, off = [], first
        for j, c in enumerate(kids):
            firsts.append(len(nodes))
            sub(off, c, d + 1, k, j, per + (budget - per * len(kids) if j == len(kids) - 1 else 0))
            off += c
        nodes[k]["outs"] = [(nodes[f]["amount"], nodes[f]["script"]) for f in firsts] + [(ANCHOR, P2A)]

    sub(0, len(members), 0, -1, 0, amount)
    for nd in nodes:
        if nd["parent"] < 0:
            prev, vout = ftxid, fvout
        else:
            prev, vout = nodes[nd["parent"]]["txid"], nd["vout"]
        outs = b"".join(a.to_bytes(8, "little") + bytes([len(s)]) + s for a, s in nd["outs"])
        nd["tx"] = (u32(3)[::-1] + b"\x01" + prev + vout.to_bytes(4, "little") + b"\x00"
                    + nd["seq"].to_bytes(4, "little") + bytes([len(nd["outs"])]) + outs + bytes(4))
        nd["txid"] = hashlib.sha256(hashlib.sha256(nd["tx"]).digest()).digest()
        sha = lambda b: hashlib.sha256(b).digest()
        msg = (b"\x00" + b"\x00" + u32(3)[::-1] + bytes(4) + sha(prev + vout.to_bytes(4, "little"))
               + sha(nd["amount"].to_bytes(8, "little")) + sha(bytes([34]) + nd["script"])
               + sha(nd["seq"].to_bytes(4, "little")) + sha(outs) + b"\x00" + bytes(4))
        nd["sighash"] = tagged_hash("TapSighash", msg)
    return nodes


def t8_items(nodes, members):
    out = u32(len(nodes))
    for i, nd in enumerate(nodes):
        prev, vout = (nd["tx"][5:37], int.from_bytes(nd["tx"][37:41], "little"))
        first = members.index(nd["keys"][1]) if len(nd["keys"]) > 1 else 0
        out += (u32(i) + prev + u32(vout) + nd["sighash"] + b"\x00" + nd["tweak"] + u16(len(nd["keys"])) + u16(0)
                + b"".join(u16(1 + first + k) for k in range(len(nd["keys"]) - 1)))
    return out


print("\n== terms.md: T8, the tree T1 builds (advanceless; tests/reference/tree-from-terms-txids.txt)")
T8_HOST = compressed(test_key("host"))
T8_MEMBERS = [compressed(test_key(f"member {i} factory")) for i in range(1, 17)]
T8_FUND = hashlib.sha256(b"gazpacho test funding").digest()
T8_E = 290_000 + 144 + 36
t8_first, t8_all = {}, {}
for n in (3, 4, 8, 16):
    levels = (SHAPE_T1[0][1] if n <= 4 else SHAPE_T1[1][1]) + [LEAF_PS]
    amount = funding_requirement(levels, n, 100_000, 100)
    fs = b"\x51\x20" + t8_taproot([T8_HOST] + T8_MEMBERS[:n], None)[0]
    nodes = t8_build(levels, T8_HOST, T8_MEMBERS[:n], T8_E, 100, amount, T8_FUND, 0)
    assert nodes[0]["script"] == fs                       # the root spends the BIP 86 aggregate
    # every transaction pays 100 sat/kvB for its own signed size, and is small enough for a TRUC child
    for n_ in nodes:
        v_ = -(-(4 * len(n_["tx"]) + 2 + 66) // 4)
        assert n_["amount"] - sum(a for a, _ in n_["outs"]) == -(-100 * v_ // 1000) and v_ <= 1000
        assert n_["tx"][:4] == bytes([3, 0, 0, 0])
    t8_first[n] = nodes[0]["txid"][::-1].hex()
    t8_all[n] = [nd["txid"][::-1].hex() for nd in nodes]
    print(f"  {n:2d} members: funding {amount}, {len(nodes)} transactions, root txid {t8_first[n]}")
    for i, nd in enumerate(nodes):
        print(f"    node {i:2d} {nd['kind']:12s} signers {len(nd['keys']):2d} txid {nd['txid'][::-1].hex()}")
# Every txid pinned by core/tree, node by node (review A, R3).
import os
t8_ref = {}
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "reference",
                       "tree-from-terms-txids.txt"), encoding="ascii") as f:
    for line in f:
        w = line.split()
        if w and w[0] == "n":
            t8_ref.setdefault(int(w[1]), []).append((int(w[3]), w[-1]))
assert sorted(t8_ref) == [3, 4, 8, 16]
for n, rows in t8_ref.items():
    assert [i for i, _ in rows] == list(range(len(t8_all[n])))
    assert [h for _, h in rows] == t8_all[n], n
assert sum(len(v) for v in t8_all.values()) == 85
print("  all 85 txids equal tests/reference/tree-from-terms-txids.txt")
assert t8_first == {
    3: "ccbcd2b12308463508cb3716827a111d2bef5a461bef7f5978f3aa871494d557",
    4: "3fa6ed62b4a35f535446a1851e9233373a2efd00c0cf52ae73d2c81260dcf834",
    8: "32144e6d23f9d95f2591411372c9c02dc69958e9fd798e25e2942963574ea7ef",
    16: "c272932aa36a7be0ea48f1ef97f6a15b9956146f233d2b77ae06625b1e402415"}

print("\n== messages.md 7.12 and 7.1 (no vectors there yet): T1, 4 members, as tests/tree/test_tree_checks.c")
T8_PHOST = compressed(test_key("host factory"))
T8_PMEM = [compressed(test_key(f"member {i} factory")) for i in range(1, 5)]
T8_PCON = [compressed(host_sk)] + [compressed(test_key(f"member {i} contribution")) for i in range(1, 5)]
amount = funding_requirement([LEAF_PS], 4, 100_000, 100)
fs = b"\x51\x20" + t8_taproot([T8_PHOST] + T8_PMEM, None)[0]
change = compressed(test_key("change 0"))
change_script = b"\x51\x20" + change[2:33] + b"\x00"
ftx = (u32(2)[::-1] + b"\x01" + hashlib.sha256(b"gazpacho test funding input").digest() + bytes(4) + b"\x00"
       + (0xFFFFFFFD).to_bytes(4, "little") + b"\x02" + amount.to_bytes(8, "little") + b"\x22" + fs
       + (5000).to_bytes(8, "little") + b"\x22" + change_script + bytes(4))
ftxid = hashlib.sha256(hashlib.sha256(ftx).digest()).digest()
nodes = t8_build([LEAF_PS], T8_PHOST, T8_PMEM, T8_E, 100, amount, ftxid, 0)
items = t8_items(nodes, T8_PMEM)
tree_digest = tagged_hash("gazpacho/tree", chain + ftxid + u32(0) + u64(amount) + u16(5) + T8_PHOST + b"".join(T8_PMEM) + items)
round_id = tagged_hash("gazpacho/round_id", MAGIC + chain + compressed(host_sk) + outer_digest + cur1_digest + ftxid + u32(0)
                       + u64(amount) + u16(5) + T8_PHOST + b"".join(T8_PMEM) + b"".join(T8_PCON) + u8(1) + u8(1)
                       + u32(len(nodes)) + items + bytes([7]) + bytes(31))
print("  funding txid (internal order) =", ftxid.hex())
print("  tree_digest =", tree_digest.hex())
print("  round_id (host_random 07 00..00) =", round_id.hex())
assert tree_digest.hex() == "3c5302b30ce340eb97edd0029aa56e07bacc81b9c4f28a26ec163736e3397cbd"
assert round_id.hex() == "56816d059a569223e59a859c9281c1bc9fbdb91d5d0cf3efda45a9799cebd9b1"
print("\n== terms.md: T8 done")

# ===================================================== watchtower.md ==========
# TB-S5 (the tower build plan's E7): W0 the message type, W1 a state blob, W2
# backup locators and keys under two tower keys, W3 factory-backup locators and
# keys for j = 0 and 1 and one XChaCha20 blob with a fixed test nonce, W4 the
# tower's signed answers, W5 the member's request digests, W6 ladder locks,
# W7 a session_open on the wire and a store in parts. Built on tentative owner
# decisions (2026-12-07). tests/tower/test_tower_vectors.c checks the C library
# against every value printed here. TEST KEYS ONLY.
print("\n== watchtower.md 16: W0 to W7")
d = hashlib.sha256(b"gazpacho tower message").digest()
W_TYPE = (int.from_bytes(d[:2], "big")) | 0x8001
assert W_TYPE == 47999
print(f"W0 type: sha256('gazpacho tower message')[0:2] = {d[:2].hex()}; | 0x8001 = {W_TYPE} (0x{W_TYPE:04x})")
W_T = hashlib.sha256(b"gazpacho tower test txid").digest()       # internal byte order
W_PT = bytes(range(64))
W_LOC = W_T[:16]
W_KEY = hashlib.sha256(W_T).digest()
W_BLOB = aead_chacha20_poly1305_encrypt(W_KEY, bytes(12), W_PT, b"")
assert aead_chacha20_poly1305_decrypt(W_KEY, bytes(12), W_BLOB, b"") == W_PT
print("W1 txid T (internal order) =", W_T.hex())
print("W1 locator =", W_LOC.hex())
print("W1 key =", W_KEY.hex())
show("W1 blob (plaintext 00..3f)", W_BLOB)
W_ROOT = hashlib.sha256(b"gazpacho tower test backup_root").digest()
W_TSK = [test_key("tower 1"), test_key("tower 2")]
W_TK = [compressed(k) for k in W_TSK]
W_REF = u32(7) + u32(3)
print("W2 backup_root =", W_ROOT.hex())
w2 = {}
for t, tk in enumerate(W_TK):
    print(f"W2 tower key {t + 1} =", tk.hex())
    for i in (0, 1):
        pre = W_ROOT + tk + W_REF + u64(i)
        loc = tagged_hash("gazpacho/tower-backup-locator", pre)[:16]
        key = tagged_hash("gazpacho/tower-backup-key", pre)
        w2[(t, i)] = (loc, key)
        print(f"W2 tower {t + 1} ref (7, 3) i {i}: locator {loc.hex()} key {key.hex()}")
assert w2[(0, 0)][1] != w2[(1, 0)][1]
w3 = {}
for t, tk in enumerate(W_TK):
    for j in (0, 1):
        pre = W_ROOT + tk + u64(j)
        loc = tagged_hash("gazpacho/tower-factory-backup-locator", pre)[:16]
        key = tagged_hash("gazpacho/tower-factory-backup-key", pre)
        w3[(t, j)] = (loc, key)
        print(f"W3 tower {t + 1} j {j}: locator {loc.hex()} key {key.hex()}")
W_NONCE = bytes(range(24))
W_TOMB = u8(1) + u64(0) + u8(2)
W3_BLOB = W_NONCE + xchacha_encrypt(w3[(0, 0)][1], W_NONCE, W_TOMB, b"")
assert xchacha_decrypt(w3[(0, 0)][1], W_NONCE, W3_BLOB[24:], b"") == W_TOMB
show("W3 blob: tower 1, j 0, nonce 00..17, a tombstone (version 1, j 0, status 2)", W3_BLOB)
W_SSK = test_key("tower session")
W_SES = xonly(W_SSK)
W_CH = hashlib.sha256(b"gazpacho tower test challenge").digest()
W_TIP = hashlib.sha256(b"gazpacho tower test tip").digest()
W_BH = hashlib.sha256(W_BLOB).digest()
d_ack = tagged_hash("gazpacho/tower-ack", W_SES + W_LOC + u8(1) + u32(400000) + u32(300000) + W_BH)
W_ANS = hashlib.sha256(W_CH + W_BLOB).digest()
d_chk = tagged_hash("gazpacho/tower-check", W_SES + W_CH + W_LOC + W_ANS)
d_sta = tagged_hash("gazpacho/tower-status", W_SES + W_CH + u32(300000) + W_TIP + u32(5))
print("W4 session x-only key =", W_SES.hex())
for name, dg in (("stored (kind 1, retain 400000, start 300000)", d_ack), ("checked (answer over W1's blob)", d_chk),
                 ("tower_status (tip 300000, 5 blobs)", d_sta)):
    sig = schnorr_sign(dg, W_TSK[0], bytes(32))
    assert schnorr_verify(dg, xonly(W_TSK[0]), sig)
    print(f"W4 {name}: digest {dg.hex()}")
    print(f"   signature by tower 1 (aux 0) {sig.hex()}")
d_ses = tagged_hash("gazpacho/tower-session", W_TK[0] + W_SES + u32(4096))
d_sto = tagged_hash("gazpacho/tower-store", W_LOC + u8(1) + u32(400000) + W_BH)
d_qry = tagged_hash("gazpacho/tower-query", W_TK[0] + W_SES + W_CH + W_LOC)
d_qst = tagged_hash("gazpacho/tower-query", W_TK[0] + W_SES + W_CH + bytes(16))
d_ext = tagged_hash("gazpacho/tower-extend", W_TK[0] + W_SES + W_LOC + u32(450000))
d_del = tagged_hash("gazpacho/tower-delete", W_TK[0] + W_SES + W_LOC)
for name, dg in (("session_open (size 4096)", d_ses), ("store", d_sto), ("check", d_qry),
                 ("tower_status_request", d_qst), ("extend (450000)", d_ext), ("delete", d_del)):
    sig = schnorr_sign(dg, W_SSK, bytes(32))
    assert schnorr_verify(dg, W_SES, sig)
    print(f"W5 {name}: digest {dg.hex()}")
    print(f"   session signature (aux 0) {sig.hex()}")
W_SESSION_SIG = schnorr_sign(d_ses, W_SSK, bytes(32))


def w_lock(k, r, sbd, rush):
    if k == 0 or r < 2:
        return 0
    return k * max(sbd - rush, 0) // (r - 1)


for r in (1, 2, 4, 32):
    print(f"W6 send_by_delta 200, rush 10, R {r}: locks {[w_lock(k, r, 200, 10) for k in range(r)]}")
assert [w_lock(k, 4, 200, 10) for k in range(4)] == [0, 63, 126, 190]
W_PROTO = bytes([0x67, 0x7A, 0x74, 0x01])
w7 = u16(W_TYPE) + W_PROTO + u16(20) + tlv([(2, W_SES), (6, W_SESSION_SIG), (16, u32(4096)), (36, u8(3))])
show("W7 session_open (regtest, state_blob_size 4096), whole Lightning message", w7)
w7_blob = bytes((i * 7 + 3) & 0xFF for i in range(70000))
w7_rec = tlv([(2, W_SES), (4, W_LOC), (6, bytes(64)), (8, u32(400000)), (10, u8(1)), (12, w7_blob)])
w7_tid = tagged_hash("gazpacho/part", u16(24) + w7_rec)
w7_count = -(-len(w7_rec) // 65000)
assert w7_count == 2
print(f"W7 store of a 70,000-byte blob (zero signature): records {len(w7_rec)} bytes, {w7_count} parts,"
      f" transfer_id {w7_tid.hex()}")
for idx in range(w7_count):
    data = w7_rec[idx * 65000:(idx + 1) * 65000]
    part = u16(W_TYPE) + W_PROTO + u16(2) + tlv([(2, w7_tid), (4, u16(24)), (6, u32(len(w7_rec))), (8, u16(idx)),
                                                 (10, u16(w7_count)), (12, data)])
    print(f"W7 part {idx}: {len(part)} bytes, sha256 {hashlib.sha256(part).hexdigest()}")
print("== watchtower.md: W0 to W7 done")

# ================================================================ section AC ===
# specs/02-paths.md and specs/03-transactions.md (part T3, 2026-12-08): the
# design-2 amounts of every tree transaction and every payout, the sat-exact
# ledgers of the paths, and the member's exit cost. AMOUNTS AND SIZES ONLY: the
# bytes and txids of the design-2 tree and its payouts are vectors X10 to X14
# (docs/design-2026-12/DESIGN-2-BUILD.md piece B6), still owed; they must agree
# with the amounts here. Sizes are serialization arithmetic for the stated
# shapes (one key-path input with a 64-byte signature unless said), not built
# transactions, except where an assertion below ties them to a measured value.

print("\n== specs/ part T3: section AC, design-2 accounting (amounts and sizes; bytes and txids are X10 to X14, owed)")


def ac_fee(rate, vsize):
    """The one fee rule (terms.md 4.2): ceil(rate x vsize / 1000), rate in sat/kvB."""
    return -(-rate * vsize // 1000)


def ac_vsize_tx(k):
    """A version-3 transaction, one key-path input (64-byte signature), k P2TR
    outputs and one P2A last: 81 + 43 k vbytes (terms.md 4.2). Tree transactions,
    payouts, the distribution transaction, the host's commitment."""
    return 81 + 43 * k


def ac_P(rate):
    """The payout reserve P(r) (terms.md 4.4): a one-member payout sized at 125 vB."""
    return ac_fee(rate, 125) + 240


ANCHOR = 240          # P2A, ANCHOR_OUTPUT_AMOUNT
DUST = 546            # #508's payout dust bound (exit.md 3.1)


def ac_build(levels, m, channel_sat, rate):
    """The design-2 tree of terms.md 4.2 with P(r) on the channel and the spare:
    bottom-up requirements, then the import's top-down equal split (remainder
    to the last child; a leaf transaction's remainder to the spare). Returns
    (funding, nodes, members); each node is a dict with its kind, depth, input,
    fee, the member indexes under it, and its outputs."""
    c = channel_sat + ac_P(rate)
    nodes = []
    counter = [0]

    def shape(mm, d):
        a = levels[d] if d < len(levels) else levels[-1]
        if a == LEAF_PS and mm == 1:
            idx = counter[0]
            counter[0] += 1
            return {"kind": "leaf", "depth": d, "members": [idx], "kids": []}
        if a == LEAF_PS:
            sizes = [mm // 2, mm - mm // 2]
        else:
            sizes, rem = [], mm
            for j in range(a):
                if rem == 0:
                    break
                cc = min(rem, -(-rem // (a - j)))
                sizes.append(cc)
                rem -= cc
        kids = [shape(s, d + 1) for s in sizes]
        return {"kind": "fixed", "depth": d, "members": sum((k["members"] for k in kids), []), "kids": kids}

    def req(n):
        if n["kind"] == "leaf":
            return 2 * c + ac_fee(rate, ac_vsize_tx(1)) + ac_fee(rate, ac_vsize_tx(2)) + 2 * ANCHOR
        return len(n["kids"]) * max(req(k) for k in n["kids"]) + ac_fee(rate, ac_vsize_tx(len(n["kids"]))) + ANCHOR

    def assign(n, amount):
        if n["kind"] == "leaf":
            f1, f2 = ac_fee(rate, ac_vsize_tx(1)), ac_fee(rate, ac_vsize_tx(2))
            lk_out = amount - f1 - ANCHOR
            avail = lk_out - f2 - ANCHOR
            chan = avail // 2
            nodes.append({"kind": "leaf_kickoff", "depth": n["depth"], "input": amount, "fee": f1,
                          "members": n["members"], "outs": [lk_out]})
            nodes.append({"kind": "leaf_tx", "depth": n["depth"], "input": lk_out, "fee": f2,
                          "members": n["members"], "outs": [chan, avail - chan]})
            return
        k = len(n["kids"])
        f = ac_fee(rate, ac_vsize_tx(k))
        avail = amount - f - ANCHOR
        shares = [avail // k] * k
        shares[-1] += avail - sum(shares)
        nodes.append({"kind": "fixed", "depth": n["depth"], "input": amount, "fee": f,
                      "members": n["members"], "outs": shares,
                      "out_members": [kid["members"] for kid in n["kids"]]})
        for kid, s in zip(n["kids"], shares):
            assign(kid, s)

    root = shape(m, 0)
    funding = req(root)
    assign(root, funding)
    return funding, nodes, m


def ac_leaf_outputs(nodes):
    """(channel output, spare output) per member index."""
    out = {}
    for n in nodes:
        if n["kind"] == "leaf_tx":
            out[n["members"][0]] = (n["outs"][0], n["outs"][1])
    return out


def ac_payouts(funding, nodes, m, rate):
    """Every design-2 payout (exit.md 3.1, safety-rule.md C8 as amended by #167):
    the distribution transaction, a tree payout on every fixed kickoff's output,
    none on the leaf kickoff's output (D2-13R), the channel payout and the spare
    payout. Each entry: (kind, spent amount, vsize, fee, {member: amount})."""
    leaf = ac_leaf_outputs(nodes)
    pays = []
    # distribution: payout capacity (channel output) + leaf stock share (spare) + equal rest, remainder to the first
    v = ac_vsize_tx(m)
    f = ac_fee(rate, v)
    avail = funding - f - ANCHOR
    base = {i: leaf[i][0] + leaf[i][1] for i in range(m)}
    rest = avail - sum(base.values())
    amts = {i: base[i] + rest // m for i in range(m)}
    amts[0] += rest - (rest // m) * m
    pays.append(("distribution", funding, v, f, amts))
    for n in nodes:
        if n["kind"] == "fixed":
            for out, mem in zip(n["outs"], n["out_members"]):
                v = ac_vsize_tx(len(mem))
                f = ac_fee(rate, v)
                avail = out - f - ANCHOR
                rest = avail - sum(leaf[i][0] for i in mem)
                share = rest // len(mem)          # the remainder of the division goes to the fee (#508)
                amts = {i: leaf[i][0] + share for i in mem}
                f += avail - sum(amts.values())
                pays.append(("tree", out, v, f, amts))
        elif n["kind"] == "leaf_tx":
            i = n["members"][0]
            for kind, out in (("channel", n["outs"][0]), ("spare", n["outs"][1])):
                v = ac_vsize_tx(1)
                f = ac_fee(rate, v)
                amt = out - f - ANCHOR
                if kind == "spare" and amt < DUST:
                    continue
                pays.append((kind, out, v, f, {i: amt}))
    return pays


# --- AC1: the design-2 tree, every amount, and its conservation
print("\n== AC1: design-2 tree amounts (T1 shapes, channel_sat 100000; P(r) on the channel and the spare)")
AC_SHAPES = {3: [LEAF_PS], 4: [LEAF_PS], 16: [4, LEAF_PS]}
for m in (3, 4, 16):
    for rate in (100, 1000, 10000):
        funding, nodes, _ = ac_build(AC_SHAPES[m], m, 100_000, rate)
        assert funding == funding_requirement(AC_SHAPES[m], m, 100_000 + ac_P(rate), rate)
        for n in nodes:                      # every transaction: input = outputs + fee + anchor
            assert n["input"] == sum(n["outs"]) + n["fee"] + ANCHOR
        leaf = ac_leaf_outputs(nodes)
        fees = sum(n["fee"] for n in nodes)
        anchors = ANCHOR * len(nodes)
        outs = sum(a + b for a, b in leaf.values())
        assert funding == outs + fees + anchors
        assert all(ch >= 100_000 + ac_P(rate) and sp >= DUST for ch, sp in leaf.values())
        print(f"  {m:2d} members at {rate:5d} sat/kvB: P(r) = {ac_P(rate)}, funding {funding} = channels and spares {outs}"
              f" + {len(nodes)} tree fees {fees} + anchors {anchors}; channel outputs {sorted(set(ch for ch, _ in leaf.values()))}")
f4, n4, _ = ac_build([LEAF_PS], 4, 100_000, 100)
assert f4 == 804_835 and ac_P(100) == 253 and (ac_P(1000), ac_P(10000)) == (365, 1490)
assert [n["input"] for n in n4 if n["kind"] == "fixed"] == [804_835, 402_289, 402_289]
assert {n["input"] for n in n4 if n["kind"] == "leaf_kickoff"} == {201_016}
assert {n["input"] for n in n4 if n["kind"] == "leaf_tx"} == {200_763}
# Agrees with the design-2 builder of PR #175 (tests/tree/test_tree_d2.c, T1-4 at 100 sat/kvB) and with
# DESIGN-2-BUILD 1.4: funding 804835, depth-1 inputs 402289, leaf kickoffs 201016, leaf transactions 200763.

# --- AC2: every payout of T1-4 and T1-16
print("\n== AC2: every design-2 payout (lock time E, nSequence 1 except the distribution's 0xFFFFFFFE, P2A last, no host output)")
for m in (3, 4, 16):
    for rate in (100, 1000, 10000):
        funding, nodes, _ = ac_build(AC_SHAPES[m], m, 100_000, rate)
        leaf = ac_leaf_outputs(nodes)
        pays = ac_payouts(funding, nodes, m, rate)
        seen = {}
        for kind, spent, v, f, amts in pays:
            assert spent == sum(amts.values()) + f + ANCHOR        # conservation
            assert v <= 10_000 and all(a >= DUST for a in amts.values())
            if kind in ("distribution", "tree"):
                assert all(amts[i] >= leaf[i][0] for i in amts)   # at least the payout capacity (channel output)
            if kind == "channel":
                assert all(a >= 100_000 for a in amts.values())   # at least channel_sat, the capacity
            key = (kind, len(amts), spent)
            if key not in seen:
                seen[key] = (v, f, sorted(set(amts.values())))
        print(f"  {m:2d} members at {rate:5d} sat/kvB:")
        for (kind, k, spent), (v, f, a) in seen.items():
            print(f"    {kind:12s} {k:2d} member(s), spends {spent:8d}: {v:4d} vB, fee {f:5d}, anchor 240, each member {a}")
p4 = ac_payouts(f4, n4, 4, 100)
dist = p4[0][4]
assert dist == {0: 201_143, 1: 201_142, 2: 201_142, 3: 201_142} and p4[0][3] == 26
assert {tuple(sorted(a.values())) for k, s, v, f, a in p4 if k == "tree" and s == 402_289} == {(201_016, 201_016)}
assert {tuple(a.values()) for k, s, v, f, a in p4 if k == "tree" and s == 201_016} == {(200_763,)}
assert {tuple(a.values()) for k, s, v, f, a in p4 if k in ("channel", "spare")} == {(100_000,)}
assert len([p for p in p4 if p[0] == "tree"]) == 6     # 2 root outputs, 4 depth-1 outputs; none on a leaf kickoff's output
# Agrees with PR #175 (tests/tree/test_tree_d2.c): 201143 then 201142 x 3; 201016; 200763; 100000 and 100000.
# T1-3, the unbalanced shape (02-paths.md 3.3): member 1's channel output 200889 pays 200636 (c - 253); the others 100000.
f3, n3, _ = ac_build([LEAF_PS], 3, 100_000, 100)
assert {i: ch for i, (ch, sp) in ac_leaf_outputs(n3).items()} == {0: 200_889, 1: 100_253, 2: 100_253}
assert sorted(a[i] for k, s, v, f, a in ac_payouts(f3, n3, 3, 100) if k == "channel" for i in a) == [100_000, 100_000, 200_636]

# --- AC3: the host's and the member's commitment (spec/channel.md 4.1 to 4.5) at R = 100 sat/kvB
print("\n== AC3: commitment values on the T1-4 channel output (100253), member balance b, commit_feerate 100 sat/kvB")


def ac_commitment(side, chan, b, htlcs, rate):
    """channel.md 4.5: returns (vsize, fee, member output, host output, payment outputs, anchor).
    The host's commitment: P2A 240 last, 81 + 43 k vB; the member's: a member-keyed
    P2TR anchor of 330 sat, 111 + 43 k vB (its anchor is a 43-byte P2TR output)."""
    k = 1 + (1 if b > 0 else 0) + len(htlcs)
    v = ac_vsize_tx(k) if side == "host" else 111 + 43 * k
    anchor = 240 if side == "host" else 330
    fee = ac_fee(rate, v)
    member = 0 if b == 0 else max(b, 330)
    topup = 330 - b if 0 < b < 330 else 0
    b_h = chan - b - sum(htlcs)
    host = b_h - fee - anchor - 330 * len(htlcs) - topup
    pay = [h + 330 for h in htlcs]
    assert member + host + sum(pay) + anchor + fee == chan
    return v, fee, member, host, pay, anchor


for side in ("host", "member"):
    for b, htlcs in ((0, []), (30_000, []), (30_000, [5_000])):
        v, fee, mem, host, pay, anc = ac_commitment(side, 100_253, b, htlcs, 100)
        print(f"  {side:6s}'s commitment, b = {b:5d}, incoming pending {htlcs}: {v} vB, fee {fee}, member {mem}, host {host},"
              f" payment outputs {pay}, anchor {anc}")
assert ac_commitment("host", 100_253, 30_000, [], 100) == (167, 17, 30_000, 69_996, [], 240)
assert ac_commitment("member", 100_253, 30_000, [], 100) == (197, 20, 30_000, 69_903, [], 330)
assert ac_commitment("host", 100_253, 30_000, [5_000], 100) == (210, 21, 30_000, 64_662, [5_330], 240)

# --- AC4: the sat-exact ledger of each path, T1-4 at R = 100 sat/kvB, member m1 (index 0) with b = 30000
print("\n== AC4: path ledgers, T1-4 at 100 sat/kvB, funding 804835, m1's balance 30000; every satoshi of the funding")
# Who ends with what. "fees" are pre-signed fees (the host's, inside the funding); "anchors" are the
# 240-sat P2A outputs (and the member commitment's 330-sat keyed anchor), each spent by a child
# into fees or left on chain (HX-3). Fees above R, paid by children from outside coins, are not
# part of the funding and are listed in 02-paths.md per path. Sweeps of the host's own outputs
# (the spare by its CSV leaf, its to_local) are counted at full value to the host before its sweep fee.
F = f4
CH = SP = 100_253
PAY1 = 13 + 240          # one-member payout: fee + anchor
PAY2 = 17 + 240          # two-member payout
TX2 = 17 + 240           # two-output tree transaction
LK = 13 + 240            # leaf kickoff
host_c = ac_commitment("host", CH, 30_000, [], 100)
mem_c = ac_commitment("member", CH, 30_000, [], 100)
AC4 = {
    # D2-3 / E-7: host gone, nothing published: the distribution transaction
    "PA-END1 distribution": {"m1": 201_143, "m2": 201_142, "m3": 201_142, "m4": 201_142, "host": 0, "fees": 26, "anchors": 240},
    # D2-4: the root kickoff only, then the two root outputs' tree payouts
    "PA-END2 root published, tree payouts": {"m1": 201_016, "m2": 201_016, "m3": 201_016, "m4": 201_016, "host": 0,
                                              "fees": 17 + 2 * 17, "anchors": 3 * 240},
    # D2-5: m1's path to the leaf kickoff, host gone; m1 publishes its leaf transaction, then channel and spare payouts;
    # m2 gets its depth-1 output's payout; m3, m4 the other root output's payout
    "PA-END3 host left after m1's leaf kickoff": {"m1": 100_000 + 100_000, "m2": 200_763, "m3": 201_016, "m4": 201_016,
                                                   "host": 0, "fees": 17 + 17 + 13 + 17 + 13 + 13 + 13 + 17,
                                                   "anchors": 8 * 240},
    # H-1: the host forces m1 out on time (path + its latest co-signed commitment), sweeps m1's spare by its CSV leaf;
    # the host forces nobody else and the others are paid at E
    "PA-HOST1 host forces m1 only": {"m1": 30_000, "m2": 200_763, "m3": 201_016, "m4": 201_016,
                                     "host": host_c[3] + SP, "fees": 17 + 17 + 13 + 17 + host_c[1] + 13 + 17,
                                     "anchors": 7 * 240},
    # U-1: m1 leaves alone (path + its own commitment); the host sweeps the spare; the others are paid at E
    "PA-LEAVE1 m1 leaves alone": {"m1": 30_000, "m2": 200_763, "m3": 201_016, "m4": 201_016,
                                  "host": mem_c[3] + SP, "fees": 17 + 17 + 13 + 17 + mem_c[1] + 13 + 17,
                                  "anchors": 6 * 240 + 330},
    # The host's recovery by forcing every member (H6): the whole tree, four host commitments (m1 at 30000,
    # m2 to m4 at zero, so no member output), every spare swept by its CSV leaf
    "PA-HOST4 host forces every member": {"m1": 30_000, "m2": 0, "m3": 0, "m4": 0,
                                          "host": host_c[3] + 3 * ac_commitment("host", CH, 0, [], 100)[3] + 4 * SP,
                                          "fees": 171 + host_c[1] + 3 * ac_commitment("host", CH, 0, [], 100)[1],
                                          "anchors": 11 * 240 + 4 * 240},
    # E-1: friendly close, one transaction: m1's balance, the host the rest (members at zero get no output)
    "PA-END4 friendly close": {"m1": 30_000, "m2": 0, "m3": 0, "m4": 0,
                               "host": F - 30_000 - ac_fee(100, ac_vsize_tx(2)) - 240, "fees": ac_fee(100, ac_vsize_tx(2)),
                               "anchors": 240},
}
for name, led in AC4.items():
    total = sum(led.values())
    assert total == F, (name, total)
    print(f"  {name:44s} " + ", ".join(f"{k} {v}" for k, v in led.items()) + f"; sum {total}")
assert AC4["PA-HOST1 host forces m1 only"]["host"] == 170_249
assert AC4["PA-LEAVE1 m1 leaves alone"]["host"] == 170_156
assert AC4["PA-END4 friendly close"]["host"] == 774_578
assert AC4["PA-HOST4 host forces every member"]["host"] == 771_008

# O-1 on m1's channel alone: the host publishes revoked commitment n (m1 had 10000 then), the member answers
# with rung 0 of the to_local penalty: one script-path input (the revoke leaf, 68-byte script, 65-byte control
# block, 64-byte signature), one P2TR output: 94 non-witness bytes and 203 witness bytes, 145 vB.
rev = ac_commitment("host", CH, 10_000, [], 100)
pen_v = -(-(94 * 4 + 2 + 1 + 65 + 69 + 66) // 4)
assert pen_v == 145
pen_fee0 = ac_fee(100, pen_v)        # rung 0 at the channel's minimum rate (the further rungs: owner questions Q1/Q2, open)
answered = {"m1": rev[2] + rev[3] - pen_fee0, "host": 0, "fees": rev[1] + pen_fee0, "anchors": 240}
unanswered = {"m1": rev[2], "host": rev[3], "fees": rev[1], "anchors": 240}
for name, led in (("PA-OLD1 revoked host commitment, penalty rung 0", answered),
                  ("PA-OLD1 unanswered within W", unanswered)):
    assert sum(led.values()) == CH
    print(f"  {name:44s} " + ", ".join(f"{k} {v}" for k, v in led.items()) + f"; sum {CH} (the channel output)")
assert answered["m1"] == 99_981 and unanswered["m1"] == 10_000 and unanswered["host"] == 89_996

# --- AC5: the member's exit cost above R (exit.md 5.10 as #167 and #176 write it), and the child sizes
print("\n== AC5: the member's worst-case exit cost at r = 10 sat/vB, T1-4 (d = 2), R = 0.1 sat/vB")
V_OWN = 111      # a child spending the member's own P2TR payout output, one P2TR output (key path both)
V_P2A = 153      # vector X7: P2A input + one P2TR coin + P2TR change
V_WC = 169       # a child spending the member-keyed 330-sat anchor + one P2TR coin + change (channel.md, #176)
assert V_OWN == -(-((4 + 1 + 41 + 1 + 43 + 4) * 4 + 2 + 66) // 4)
assert V_P2A == -(-((4 + 1 + 82 + 1 + 43 + 4) * 4 + 2 + 1 + 66) // 4)
assert V_WC == -(-((4 + 1 + 82 + 1 + 43 + 4) * 4 + 2 + 66 + 66) // 4)


def ac_c(r, v_t, v_c, R=100, extra=0):
    return max(0, ac_fee(r, v_t + v_c) - ac_fee(R, v_t) - extra)


r = 10_000
ce_111 = ac_c(r, 167, V_OWN) + ac_c(r, 124, V_OWN)
cl_111 = ac_c(r, 167, V_OWN) * 3 + ac_c(r, 124, V_OWN)
# A P2A child also spends the 240-sat anchor, which the host funded: the member's own coin pays the rest
ce_ok = ac_c(r, 167, V_P2A, extra=ANCHOR) + ac_c(r, 124, V_OWN)
cl_ok = ac_c(r, 167, V_P2A, extra=ANCHOR) * 3 + ac_c(r, 124, V_P2A, extra=ANCHOR)
c_commit = ac_c(r, 197, V_WC, extra=330)
print(f"  with a 111 vB child on every step (exit.md 5.10 in #167/#176): C_E {ce_111}, C_leave {cl_111}")
print(f"  with the child each step can have (tree steps: P2A + coin, {V_P2A} vB, X7, less the 240-sat anchor it spends;"
      f" the payout: its own output, {V_OWN} vB): C_E {ce_ok}, C_leave {cl_ok};"
      f" the member's commitment {c_commit} (V_wc {V_WC}, less its 330-sat anchor); with C_sweep 1370: {cl_ok + c_commit + 1370}")
assert (ce_111, cl_111) == (5_100, 10_626)
assert (ce_ok, cl_ok, c_commit) == (5_280, 11_346, 3_310)
assert ac_c(r, 167, V_P2A) == 3_183 and ac_c(r, 124, V_P2A) == 2_757    # X7's rung fees at 10 sat/vB: the child's whole fee

# --- AC6: the kickoff payout and the payout invariant (docs/design-2026-12/KICKOFF-PAYOUT.md, draft 3; PROPOSED).
# The invariant (exit.md 3.1, safety-rule.md C8): a payout may be signed on a shared output only if, for every
# state that can later spend that output, it pays each member under it at least what that member would be paid
# at E under that state. Three cases: the K = 1 kickoff payout (holds), an upper tree payout of 1.0.0 (holds),
# and a K = 2 leaf after a sale (fails: the reason K >= 2 is a 1.1.0 blocker).
print("\n== AC6: the kickoff payout and the payout invariant, T1-4 at R = 0.1 sat/vB")


def ac_invariant(payout_pays, later_states):
    """True when the payout pays each member at least what every later state pays it at E."""
    return all(payout_pays[mb] >= st.get(mb, 0) for st in later_states for mb in payout_pays)


R6 = 100
ch6 = 100_000 + ac_P(R6)                                   # channel output 100,253; the spare the same in T1
leaf_in6 = 2 * ch6 + ac_fee(R6, ac_vsize_tx(2)) + ANCHOR   # leaf transaction's input = leaf kickoff's output 0
kp6 = leaf_in6 - ac_fee(R6, ac_vsize_tx(1)) - ANCHOR       # the kickoff payout, one member
leaf_at_E = {0: (ch6 - ac_P(R6)) * 2}                      # leaf transaction, then channel and spare payouts at E
assert (leaf_in6, kp6, leaf_at_E[0]) == (200_763, 200_510, 200_000)
assert ac_invariant({0: kp6}, [leaf_at_E])                 # case 1: holds (200,510 >= 200,000)
print(f"  case 1, K = 1 kickoff payout: pays {kp6}; the leaf transaction's state pays {leaf_at_E[0]} at E: holds")

lk_in6 = leaf_in6 + ac_fee(R6, ac_vsize_tx(1)) + ANCHOR    # the leaf kickoff's input = the depth-1 kickoff's output
d1_pay = lk_in6 - ac_fee(R6, ac_vsize_tx(1)) - ANCHOR      # that output's one-member tree payout
root_out = 2 * lk_in6 + ac_fee(R6, ac_vsize_tx(2)) + ANCHOR
rest6 = root_out - ac_fee(R6, ac_vsize_tx(2)) - ANCHOR - 2 * ch6
root_pay = {0: ch6 + rest6 // 2, 1: ch6 + rest6 // 2}      # the root output's payout, two members, remainder to fee
assert (lk_in6, d1_pay, root_out, root_pay[0], rest6 % 2) == (201_016, 200_763, 402_289, 201_016, 0)
later_root = [{0: d1_pay, 1: d1_pay}, {0: kp6, 1: kp6}, {0: leaf_at_E[0], 1: leaf_at_E[0]}]
assert ac_invariant(root_pay, later_root)                  # case 2: holds (201,016 >= 200,763, 200,510, 200,000)
assert ac_invariant({0: d1_pay}, [{0: kp6}, leaf_at_E])
print(f"  case 2, an upper tree payout (the root output's, two members): pays {root_pay[0]} each;"
      f" later states pay at most {d1_pay}: holds")

leaf2_in = 2 * ch6 + 200_000 + ANCHOR + ac_fee(R6, ac_vsize_tx(3))   # K = 2 leaf of A, B: two channels and a 200,000 stock
rest2 = leaf2_in - ac_fee(R6, ac_vsize_tx(2)) - ANCHOR - 2 * ch6
kp2 = {0: ch6 + rest2 // 2, 1: ch6 + rest2 // 2}           # a creation-time kickoff payout, two members
S1 = 200_000 - (150_000 + ac_P(R6)) - ac_fee(R6, ac_vsize_tx(2)) - ANCHOR   # A buys 150,000 (02's step)
s1_share = (S1 - ac_fee(R6, ac_vsize_tx(2)) - ANCHOR) // 2
sale_at_E = {0: 100_000 + 150_000 + s1_share, 1: 100_000 + s1_share}
assert (leaf2_in, kp2[0], rest2 % 2, S1, s1_share) == (400_767, 200_255, 0, 49_490, 24_616)
assert (sale_at_E[0], sale_at_E[1]) == (274_616, 124_616)
assert not ac_invariant(kp2, [sale_at_E])                  # case 3: fails (200,255 < 274,616); B would gain 75,639
assert kp2[1] - sale_at_E[1] == 75_639
print(f"  case 3, K = 2 after A buys 150,000: the kickoff payout pays A {kp2[0]}, the sale state {sale_at_E[0]} at E:"
      f" fails (B gains {kp2[1] - sale_at_E[1]})")

# The worst cost of the kickoff payout at r = 10 sat/vB: the host's leaf transaction pinned just below r with a
# 1,000-vB TRUC child (167 + 1,000 vB unmined), replaced by the member's package (payout 124 + own child 111 vB).
pin_total = ac_fee(r, 167 + 1_000) - 1
worst_01 = pin_total + ac_fee(100, 124 + V_OWN) - ac_fee(R6, 124)     # incremental relay 0.1 sat/vB (Core 29.1)
worst_1 = pin_total + ac_fee(1_000, 124 + V_OWN) - ac_fee(R6, 124)    # incremental relay 1 sat/vB (Core 28.x, 29.0)
assert (pin_total, worst_01, worst_1) == (11_669, 11_680, 11_891)
assert kp6 - ac_c(r, 124, V_OWN) == 198_173 and ac_c(r, 124, V_OWN) == 2_337
print(f"  C_E with the kickoff payout at 10 sat/vB: {ac_c(r, 124, V_OWN)} without a pin; worst {worst_01}"
      f" ({worst_1} at a 1 sat/vB incremental fee), from the host's pinned leaf transaction")
print("\n== specs/ part T3: section AC done")

# ================================================================ section AS ===
# spec/terms.md 4.2a (B0-3, 2026-12-12): the minimum spare, spare rule 1
# (round_propose record 52). A design-2 tree of spare rule 1 is sized bottom-up,
# as the import's capacity mode builds it (factory_set_member_capacities with
# every capacity c, factory_set_leaf_stock(S_min), factory_capacity_funding_amount;
# core/superscalar/src/factory.c capacity_subtree_input, leaf_output_amounts,
# child_budgets_for): every channel output is exactly c, every spare exactly
# S_min(R), every output into a child exactly that child's requirement, and the
# funding exactly the root's. AMOUNTS ONLY: the bytes are owed with X10 to X14
# and with the import compare in capacity mode (terms.md 12, test 25).
print("\n== AS: the minimum spare (terms.md 4.2a, spare rule 1): design-2 amounts")


def as_smin(rate):
    """S_min(R) = P(R) + 546: the least spare whose payout still pays 546 after
    its own fee and anchor (terms.md 4.2a)."""
    return ac_P(rate) + DUST


def as_requirement(levels, m, channel_sat, rate, d=0):
    """terms.md 4.2a, written independently of as_build: R1(leaf) = c + S_min +
    fee(1) + fee(2) + 2 anchors; R1(node) = sum of R1(child) + fee(k) + anchor."""
    a = levels[d] if d < len(levels) else levels[-1]
    if a == LEAF_PS and m == 1:
        return (channel_sat + ac_P(rate)) + as_smin(rate) + tree_fee(rate, 1) + tree_fee(rate, 2) + 2 * ANCHOR
    if a == LEAF_PS:
        kids = [m // 2, m - m // 2]
    else:
        kids, rem = [], m
        for j in range(a):
            if rem == 0:
                break
            cc = min(rem, -(-rem // (a - j)))
            kids.append(cc)
            rem -= cc
    return sum(as_requirement(levels, k, channel_sat, rate, d + 1) for k in kids) + tree_fee(rate, len(kids)) + ANCHOR


def as_build(levels, m, channel_sat, rate):
    """The spare-rule-1 tree, bottom-up; the same node format as ac_build."""
    c, s = channel_sat + ac_P(rate), as_smin(rate)
    f1, f2 = ac_fee(rate, ac_vsize_tx(1)), ac_fee(rate, ac_vsize_tx(2))
    counter = [0]

    def sub(mm, d):
        a = levels[d] if d < len(levels) else levels[-1]
        if a == LEAF_PS and mm == 1:
            i = counter[0]
            counter[0] += 1
            lk_out = c + s + f2 + ANCHOR
            amount = lk_out + f1 + ANCHOR
            return amount, [i], [
                {"kind": "leaf_kickoff", "depth": d, "input": amount, "fee": f1, "members": [i], "outs": [lk_out]},
                {"kind": "leaf_tx", "depth": d, "input": lk_out, "fee": f2, "members": [i], "outs": [c, s]}]
        if a == LEAF_PS:
            sizes = [mm // 2, mm - mm // 2]
        else:
            sizes, rem = [], mm
            for j in range(a):
                if rem == 0:
                    break
                cc = min(rem, -(-rem // (a - j)))
                sizes.append(cc)
                rem -= cc
        kids = [sub(z, d + 1) for z in sizes]
        f = ac_fee(rate, ac_vsize_tx(len(kids)))
        outs = [k[0] for k in kids]
        members = sum((k[1] for k in kids), [])
        node = {"kind": "fixed", "depth": d, "input": sum(outs) + f + ANCHOR, "fee": f, "members": members,
                "outs": outs, "out_members": [k[1] for k in kids]}
        return node["input"], members, [node] + sum((k[2] for k in kids), [])

    funding, _, nodes = sub(m, 0)
    return funding, nodes, m


def as_import_minimum(n_leaves, rate):
    """factory_build_tree's floor (terms.md 4.2): 2 (2L - 1) (fee(1) + anchor) + 1092 L."""
    return 2 * (2 * n_leaves - 1) * (tree_fee(rate, 1) + ANCHOR) + 1092 * n_leaves


assert (as_smin(100), as_smin(1000), as_smin(10000)) == (799, 911, 2036)
AS_SHAPES = {3: [LEAF_PS], 4: [LEAF_PS], 5: [4, LEAF_PS], 8: [4, LEAF_PS], 16: [4, LEAF_PS]}
AS_T1 = {}
for m in (3, 4, 5, 8, 16):
    for rate in (100, 1000, 10000, 100_000, 1_000_000):     # up to term 32's maximum (fix round 1, revspb L3)
        funding, nodes, _ = as_build(AS_SHAPES[m], m, 100_000, rate)
        assert funding == as_requirement(AS_SHAPES[m], m, 100_000, rate)
        for n in nodes:                                       # input = outputs + fee + anchor, every transaction
            assert n["input"] == sum(n["outs"]) + n["fee"] + ANCHOR
        leaf = ac_leaf_outputs(nodes)
        c = 100_000 + ac_P(rate)
        assert all(ch == c and sp == as_smin(rate) for ch, sp in leaf.values())   # exact, every leaf
        assert funding >= as_import_minimum(m, rate)
        old = funding_requirement(AS_SHAPES[m], m, c, rate)  # spare rule 0: the half split (AC1)
        if rate == 100:
            AS_T1[m] = (old, funding)
        for kind, spent, v, f, amts in ac_payouts(funding, nodes, m, rate):
            assert spent == sum(amts.values()) + f + ANCHOR and all(a >= DUST for a in amts.values())
            if kind in ("distribution", "tree"):
                assert all(amts[i] >= c for i in amts)
            if kind == "channel":
                assert list(amts.values()) == [100_000 + ac_P(rate) - tree_fee(rate, 1) - ANCHOR]
            if kind == "spare":
                assert list(amts.values()) == [as_smin(rate) - tree_fee(rate, 1) - ANCHOR]
        # every leaf keeps its spare payout, so the payout count (B0-2) is the same as under rule 0
        assert len(ac_payouts(funding, nodes, m, rate)) == len(ac_payouts(*ac_build(AS_SHAPES[m], m, 100_000, rate)[:2], m, rate))
    print(f"  {m:2d} members at 100 sat/kvB: funding {AS_T1[m][1]} (rule 0, the half split: {AS_T1[m][0]};"
          f" the host saves {AS_T1[m][0] - AS_T1[m][1]}, {100 * (AS_T1[m][0] - AS_T1[m][1]) // AS_T1[m][0]}%)")
assert AS_T1 == {3: (804_835, 305_200), 4: (804_835, 407_019), 5: (1_609_422, 508_333),
                 8: (1_609_422, 813_790), 16: (3_219_606, 1_628_342)}
assert ac_P(100) == 253 and tree_fee(100, 1) == 13
# the import's floor never binds under rule 1 at the smallest channel_sat, 546 (it does under rule 0 below 638 / 685)
for m in range(3, 17):
    lv = [LEAF_PS] if m <= 4 else [4, LEAF_PS]
    for rate in (100, 1000, 10000, 100_000):
        assert as_requirement(lv, m, 546, rate) >= as_import_minimum(m, rate)

# T1-4 at 100 sat/kvB, every amount (terms.md 11, T8)
f4s, n4s, _ = as_build([LEAF_PS], 4, 100_000, 100)
assert f4s == 407_019
assert [n["input"] for n in n4s if n["kind"] == "fixed"] == [407_019, 203_381, 203_381]
assert {n["input"] for n in n4s if n["kind"] == "leaf_kickoff"} == {101_562}
assert {n["input"] for n in n4s if n["kind"] == "leaf_tx"} == {101_309}
p4s = ac_payouts(f4s, n4s, 4, 100)
assert p4s[0][4] == {0: 101_689, 1: 101_688, 2: 101_688, 3: 101_688} and p4s[0][3] == 26
assert {tuple(sorted(a.values())) for k, s, v, f, a in p4s if k == "tree" and s == 203_381} == {(101_562, 101_562)}
assert {tuple(a.values()) for k, s, v, f, a in p4s if k == "tree" and s == 101_562} == {(101_309,)}
assert {tuple(a.values()) for k, s, v, f, a in p4s if k == "channel"} == {(100_000,)}
assert {tuple(a.values()) for k, s, v, f, a in p4s if k == "spare"} == {(546,)}
print("  T1-4 at 100 sat/kvB: funding 407019; depth-1 inputs 203381; leaf kickoffs 101562; leaf transactions 101309"
      " = channel 100253 + spare 799 + fee 17 + anchor 240")
print("  payouts: distribution 101689, 101688 x 3 (fee 26); tree payouts 101562 x 2 and 101309;"
      " channel 100000; spare 546")
# T1-3, the unbalanced count: every channel is now exactly c (rule 0 gave member 1 a channel output of 200889)
f3s, n3s, _ = as_build([LEAF_PS], 3, 100_000, 100)
assert {i: ch for i, (ch, sp) in ac_leaf_outputs(n3s).items()} == {0: 100_253, 1: 100_253, 2: 100_253}
# H-1 under rule 1 (AC4's PA-HOST1 with the spare at S_min): the host forces m1 out, sweeps m1's 799-sat spare
host_c1 = ac_commitment("host", 100_253, 30_000, [], 100)
led = {"m1": 30_000, "m2": 101_309, "m3": 101_562, "m4": 101_562, "host": host_c1[3] + 799,
       "fees": 17 + 17 + 13 + 17 + host_c1[1] + 13 + 17, "anchors": 7 * 240}
assert sum(led.values()) == f4s
assert led["host"] == 70_795
print("  PA-HOST1 under rule 1: " + ", ".join(f"{k} {v}" for k, v in led.items()) + f"; sum {f4s}")

# D2-5 net of fees (fix round 1, revspa M-1, revspb M1; terms.md D-b03spec-5): T1-4, R = 100, the member's balance
# b, the host publishes its path to the leaf kickoff and leaves; the member confirms its leaf transaction and its
# channel payout with keyed children at r = 10 sat/vB (C_E, exit.md 5.10), and claims the spare payout only when
# that payout exceeds its own child's cost. r_plan = 10,000 sat/kvB for options (d), (d') and (e).
R_PLAN = 10_000
CE = ac_c(R_PLAN, 167, V_OWN) + ac_c(R_PLAN, 124, V_OWN)     # 2,763 + 2,337
C_SP = ac_c(R_PLAN, 124, V_OWN)                               # the spare payout's own child
assert (CE, C_SP) == (5_100, 2_337)


def as_d25(spare, b):
    """(member's net, host's loss) in D2-5 with leaf spare `spare` and balance b; the host's loss is its side of
    the channel (capacity - b, paid to the member by the channel payout) plus the spare."""
    sp_pay = spare - tree_fee(100, 1) - ANCHOR
    net = 100_000 - CE + max(0, sp_pay - C_SP)
    return net, (100_000 - b) + spare


S_D = as_smin(100) + CE                    # option (d): P(R) + 546 + C_E(r_plan)
S_D2 = as_smin(100) + CE + C_SP            # option (d'): also the spare payout's own child
AS_D25 = {
    "rule 0": as_d25(100_253, 100_000),
    "rule 1 (b)": as_d25(799, 100_000),
    "(d)": as_d25(S_D, 100_000),
    "(d')": as_d25(S_D2, 100_000),
    "(e)": as_d25(799, 100_000 - CE),      # D2B-21: b <= capacity - host_reserve, host_reserve = C_E(r_plan)
}
assert AS_D25 == {"rule 0": (192_563, 100_253), "rule 1 (b)": (94_900, 799), "(d)": (98_209, 5_899),
                  "(d')": (100_546, 8_236), "(e)": (94_900, 5_899)}
assert (S_D, S_D2) == (5_899, 8_236)
AS_FUND = {"(b)": f4s, "(d)": f4s + 4 * (S_D - 799), "(d')": f4s + 4 * (S_D2 - 799), "(e)": f4s}
assert AS_FUND == {"(b)": 407_019, "(d)": 427_419, "(d')": 436_767, "(e)": 407_019}
for k, (net, loss) in AS_D25.items():
    print(f"  D2-5 at 10 sat/vB, {k:10s}: the member nets {net}, the host loses {loss}")
print("  T1-4 funding by option: " + ", ".join(f"{k} {v}" for k, v in AS_FUND.items()))
# #215's kickoff payout (the M2 fix) under rule 1: the leaf kickoff's output less its fee and anchor
assert 101_309 - tree_fee(100, 1) - ANCHOR == 101_056
# AC6 restated under rule 1 (#215 merged after #234; owner OD-1 (a), 2026-12-12; KICKOFF-PAYOUT.md 12)
kp1 = 101_309 - tree_fee(100, 1) - ANCHOR                   # the kickoff payout, one member
leaf1_at_E = {0: 100_000 + 546}                             # the leaf transaction, then channel and spare payouts
assert ac_invariant({0: kp1}, [leaf1_at_E])                 # case 1: holds (101,056 >= 100,546)
d1_pay1 = 101_562 - tree_fee(100, 1) - ANCHOR               # the one-member payout of the leaf kickoff's input
assert d1_pay1 == 101_309
assert ac_invariant({0: 101_562, 1: 101_562},               # case 2: the depth-1 output's two-member payout holds
                    [{0: d1_pay1, 1: d1_pay1}, {0: kp1, 1: kp1}, {0: 100_546, 1: 100_546}])
c_kp1 = ac_c(R_PLAN, 124, V_OWN)                            # C_E at 10 sat/vB, from the payout's own output
pin1 = ac_fee(R_PLAN, 167 + 1_000) - 1                      # the host's leaf transaction pinned below 10 sat/vB
worst1 = pin1 + ac_fee(100, 124 + V_OWN) - ac_fee(100, 124)
budget1 = kp1 // 4                                          # exit.md 5.4: 25% of the whole kickoff payout
assert (kp1, c_kp1, kp1 - c_kp1, worst1, kp1 - worst1, budget1) == (101_056, 2_337, 98_719, 11_680, 89_376, 25_264)
assert (budget1 - 17 - ac_fee(100, 124 + V_OWN)) // 1000 == 25    # the pin residual from about 25 sat/vB (rule 0: 50)
assert 101_562 == (kp1 - c_kp1) + c_kp1 + 13 + 240 + 13 + 240   # RD2-15a's ledger: the leaf kickoff's input
# RD2-15c: the 546-sat spare payout cannot pay a 2,337-sat child from its own output; it waits for calm fees
assert 546 < c_kp1 and 100_000 - c_kp1 == 97_663 and 97_663 + 546 == 98_209 < 99_000
assert AS_D25["rule 1 (b)"][0] == 94_900                    # without the kickoff payout, with a wallet coin
print(f"  AC6 under rule 1: kickoff payout {kp1} (later states pay at most {leaf1_at_E[0]}); at 10 sat/vB the"
      f" member nets {kp1 - c_kp1} ({kp1 - worst1} at the worst pin); budget {budget1}; RD2-15c 97663 + 546")
# the host's sweep of a rule-1 spare (fix round 1, revspb L2): a CSV script-path input costs about 84 vB more
# than nothing; it loses money once 84 x rate exceeds the spare
assert ac_fee(9_000, 84) < 799 < ac_fee(10_000, 84)

# OD-16 decided (b), 2026-12-13 (terms.md 4.2a "OD-16 decided"; docs/design-2026-12/SPARE-LIQUIDITY.md 6):
# no host reserve by default; the opt-in reserve `require_host_reserve` sizes host_reserve = C_stall(r_plan),
# the largest over the stall states G0 to G4 of (the member's bump above R) - (what that state pays above the
# capacity), never below 0. T1-4, R = 100, #215's kickoff payout in force; a bump below the anchor-only rate is 0.
CAP = 100_000
ANCHOR_ONLY_V = 65                                          # the keyless child spending the 240-sat anchor alone


def od16_bump(r, v_t):
    """What the member pays above R to confirm a v_t-vB pre-signed transaction at r sat/kvB: 0 when the
    anchor-only child (no coin, no key) already reaches r, else a keyed child on its own output (V_OWN)."""
    f_t = ac_fee(100, v_t)
    if (f_t + ANCHOR) * 1000 >= r * (v_t + ANCHOR_ONLY_V):
        return 0
    return ac_c(r, v_t, V_OWN)


# (state, the transaction the member must send, its size, what the member is then paid)
OD16_STATES = [("G0", "distribution", 253, 101_688), ("G1", "root output payout", 167, 101_562),
               ("G2", "depth-1 output payout", 124, 101_309), ("G3", "kickoff payout (#215)", 124, 101_056),
               ("G4", "channel payout", 124, 100_000)]


def od16_c_stall(r):
    return max(max(0, od16_bump(r, v) - (pay - CAP)) for _, _, v, pay in OD16_STATES)


OD16 = {}
for r_ in (1_000, 10_000, 50_000):
    bumps = [od16_bump(r_, v) for _, _, v, _ in OD16_STATES]
    nets = [pay - b for (_, _, _, pay), b in zip(OD16_STATES, bumps)]
    OD16[r_] = (bumps, nets, od16_c_stall(r_))
assert OD16[1_000] == ([338, 0, 0, 0, 0], [101_350, 101_562, 101_309, 101_056, 100_000], 0)
assert OD16[10_000] == ([3_614, 2_763, 2_337, 2_337, 2_337], [98_074, 98_799, 98_972, 98_719, 97_663], 2_337)
assert OD16[50_000] == ([18_174, 13_883, 11_737, 11_737, 11_737], [83_514, 87_679, 89_572, 89_319, 88_263],
                        16_486)
# the anchor-only rates (no coin, no key): about 1.34 sat/vB on a 124-vB step, 1.11 on 167, 0.84 on the distribution
assert [(ac_fee(100, v) + ANCHOR) * 100 // (v + ANCHOR_ONLY_V) for v in (124, 167, 253)] == [133, 110, 83]
# (b), the default: host_reserve 0, receiving room 100,000; a full-balance member abandoned at G4 nets 97,663 at
# 10 sat/vB (2,337 short of its balance, a fee, never principal); the host's stake is the kickoff payout's surplus
assert OD16[10_000][1][4] == 97_663 and 101_056 - CAP == 1_056
# (e) opted in at r_plan = 10 sat/vB: host_reserve 2,337, the member's balance cap 97,663; abandoned at any stall
# state at 10 sat/vB it nets at least its largest balance; at 50 sat/vB, G4 leaves it 9,400 short of that balance
res10 = OD16[10_000][2]
assert res10 == 2_337 and CAP - res10 == 97_663 and min(OD16[10_000][1]) >= CAP - res10
assert (CAP - res10) - OD16[50_000][1][4] == 9_400
# the bound on a requested reserve (terms.md 4.2a): at most floor(channel_sat / 2); at 50 sat/vB T1-4 needs 16,486
assert od16_c_stall(50_000) <= CAP // 2 and od16_c_stall(142_000) <= CAP // 2 < od16_c_stall(143_000)   # ~142 sat/vB
# the mutants of terms.md test 33: without the anchor-only exemption C_stall at 1 sat/vB is 222; with only the
# kickoff payout's bump it is 11,737 at 50 sat/vB; and the bound's edge of test 36
assert max(max(0, ac_c(1_000, v, V_OWN) - (p - CAP)) for _, _, v, p in OD16_STATES) == 222
assert ac_c(50_000, 124, V_OWN) == 11_737 and (od16_c_stall(142_000), od16_c_stall(143_000)) == (49_974, 50_338)
# leaving alone before E (U-1): the tree steps of C_leave; channel.md 6.4 adds the commitment and the sweep
leave = {r_: sum(od16_bump(r_, v) for v in (167, 167, 124, 167)) for r_ in (1_000, 10_000, 50_000)}
assert leave == {1_000: 0, 10_000: 10_626, 50_000: 53_386}
assert (10_626 + 3_310 + 1_370, 53_386 + 17_950 + 6_850, 0 + 0 + 137) == (15_306, 78_186, 137)
# Fix round 1 of #249 (revsda M1, revsdb M1): the reserve is per leaf. C_leaf(r) counts only the states of the
# member's own leaf (the one-member payout into its leaf kickoff, the kickoff payout, the channel payout), each a
# 124-vB one-member payout: the channel payout, with no surplus, is the largest, so C_leaf(r) = od16_bump(r, 124)
# whatever the member count, depth or position. C_factory(r) counts every state, shared ones as if this member
# bumped them alone: shown at join, never reserved. Shapes [3] at 4, [4, 3] at 23, [4, 4, 3] at 64 members.


def od16_states(levels, n):
    """{member: [(kind, vsize, members paid, amount to this member)]} over every stall state of its path."""
    fund, nodes, _ = as_build(levels, n, CAP, 100)
    st = {i: [] for i in range(n)}
    for kind, spent, v, f, amts in ac_payouts(fund, nodes, n, 100):
        if kind in ("distribution", "tree", "channel"):
            for i, a in amts.items():
                st[i].append((kind, v, len(amts), a))
    for nd in nodes:
        if nd["kind"] == "leaf_kickoff":
            st[nd["members"][0]].append(("kickoff", 124, 1, nd["outs"][0] - tree_fee(100, 1) - ANCHOR))
    return fund, st


def od16_short(r, v, a):
    return max(0, od16_bump(r, v) - (a - CAP))


OD16_N = {}
for lv, n in (([LEAF_PS], 4), ([4, LEAF_PS], 23), ([4, 4, LEAF_PS], 64)):
    fund_n, st_n = od16_states(lv, n)
    for r_ in (1_000, 10_000, 50_000):
        c_leaf = max(od16_short(r_, v, a) for s_ in st_n.values() for _, v, k, a in s_ if k == 1)
        c_fac = max(od16_short(r_, v, a) for s_ in st_n.values() for _, v, k, a in s_)
        share = max(max(0, -(-od16_bump(r_, v) // k) - (a - CAP)) for s_ in st_n.values() for _, v, k, a in s_)
        assert c_leaf == share == od16_bump(r_, 124)          # a per-share count of shared states adds nothing
        OD16_N[(n, r_)] = (c_leaf, c_fac)
assert {k: v[0] for k, v in OD16_N.items()} == {(n, r_): {1_000: 0, 10_000: 2_337, 50_000: 11_737}[r_]
                                                 for n in (4, 23, 64) for r_ in (1_000, 10_000, 50_000)}
assert {k: v[1] for k, v in OD16_N.items()} == {(4, 1_000): 0, (4, 10_000): 2_337, (4, 50_000): 16_486,
                                                 (23, 1_000): 0, (23, 10_000): 9_933, (23, 50_000): 57_173,
                                                 (64, 1_000): 893, (64, 10_000): 27_389, (64, 50_000): 145_149}
assert OD16[10_000][2] == OD16_N[(4, 10_000)][1]             # T1-4's C_stall above is its C_factory
# the bound on the declared reserve, floor(channel_sat / 2): C_leaf passes it only above 212,821 sat/kvB
assert od16_bump(212_821, 124) == 50_000 and od16_bump(212_822, 124) == 50_001
for (n, r_), (cl, cf) in sorted(OD16_N.items()):
    print(f"  OD-16 per leaf / per factory, {n} members at {r_ // 1000} sat/vB: C_leaf {cl}, C_factory {cf}")
for r_, (bumps, nets, cs) in OD16.items():
    print(f"  OD-16 at {r_ // 1000} sat/vB: bumps G0-G4 {bumps}, nets {nets}; C_stall {cs}; leaving alone's tree"
          f" steps {leave[r_]}")
print("\n== AS done")

print("\n== channel.md 18 (section CH): tests/channel/vectors.txt against tools/channel_ref.py")
import subprocess as _sp  # noqa: E402
_ch = os.path.dirname(os.path.abspath(__file__))
_r = _sp.run([sys.executable, "-I", os.path.join(_ch, "channel-vectors.py"), "--check",
              os.path.join(os.path.dirname(_ch), "tests", "channel", "vectors.txt")], capture_output=True, text=True)
print("  " + (_r.stdout.strip() or _r.stderr.strip()))
assert _r.returncode == 0, "channel vectors"

# ---------------------------------------------------- payment.md Part 2 (section PW) ---
# The wider-network messages (messages.md 14.11) and the host's two signatures
# (payment.md PW-3, PW-12). Fix round 1 of #264 (review rev264 M-2). The invoice
# strings are ASCII stand-ins, not valid BOLT 11 invoices: these vectors fix the
# encodings and the signed bytes only.
print("\n== payment.md Part 2 (section PW): wider-network messages and signatures")
PW_SCOPE = hashlib.sha256(b"gazpacho test lobby PW").digest()
PW_CHAN = hashlib.sha256(b"gazpacho test channel PW").digest()
PW_HASH = hashlib.sha256(hashlib.sha256(b"gazpacho test preimage PW").digest()).digest()
PW_QUOTE_ID = hashlib.sha256(b"gazpacho test quote id PW").digest()
PW_SECRET = hashlib.sha256(b"gazpacho test payment secret PW").digest()
PW_NODE = compressed(test_key("host node PW"))
PW_INV_OUT = b"lntbs-test-invoice-out-not-valid-bolt11"
PW_INV_IN = b"lntbs-test-hold-invoice-not-valid-bolt11"


def pw_msg(kind, records):
    """A channel message on the native carrier with the lobby scope (messages.md 14.1)."""
    return u16(custom_type) + MAGIC + u16(kind) + PW_SCOPE + records


# PW-3: the quote's signed bytes, widths fixed: 32 + 32 + 32 + 8 + 8 + 8 + 4 + 8 + 33 = 165
q_amt_out, q_fee_lim, q_host_fee, q_budget, q_expiry = 50_000_000, 60_000, 50_000, 288, 1_800_000_000
quote_signed = (PW_CHAN + PW_QUOTE_ID + PW_HASH + u64(q_amt_out) + u64(q_fee_lim) + u64(q_host_fee)
                + u32(q_budget) + u64(q_expiry) + PW_NODE)
assert len(quote_signed) == 165
quote_digest = tagged_hash("gazpacho/ext-quote", quote_signed)
quote_sig = schnorr_sign(quote_digest, host_sk, AUX)
assert schnorr_verify(quote_digest, xonly(host_sk), quote_sig)
show("PW-V1 ext-quote signed bytes", quote_signed)
print("PW-V1 TH('gazpacho/ext-quote', ...) =", quote_digest.hex())
show("PW-V1 quote_sig (host test key)", quote_sig)
# refuse: the same signature over host_fee + 1
HF = 32 + 32 + 32 + 8 + 8                     # host_fee's offset: bytes 112 to 120 (fix round 2, rev264b L-b2)
bad = quote_signed[:HF] + u64(q_host_fee + 1) + quote_signed[HF + 8:]
assert bad[HF:HF + 8] == u64(q_host_fee + 1) and len(bad) == 165
assert not schnorr_verify(tagged_hash("gazpacho/ext-quote", bad), xonly(host_sk), quote_sig)
print("PW-V1r (refuse): host_fee 50,001 msat under the same quote_sig: signature fails")

# PW-12: the hold invoice's signed bytes: 32 + 32 + 8 + 8 + 2 + 33 + the invoice string,
# last and unprefixed (its length is the rest of the bytes)
i_amt, i_fee, i_cext = 30_000_000, 0, 84
inv_signed = PW_CHAN + PW_HASH + u64(i_amt) + u64(i_fee) + u16(i_cext) + PW_NODE + PW_INV_IN
assert len(inv_signed) == 115 + len(PW_INV_IN)
inv_digest = tagged_hash("gazpacho/ext-invoice", inv_signed)
inv_sig = schnorr_sign(inv_digest, host_sk, AUX)
assert schnorr_verify(inv_digest, xonly(host_sk), inv_sig)
show("PW-V2 ext-invoice signed bytes", inv_signed)
print("PW-V2 TH('gazpacho/ext-invoice', ...) =", inv_digest.hex())
show("PW-V2 invoice_sig (host test key)", inv_sig)
bad = PW_CHAN + PW_HASH + u64(i_amt) + u64(i_fee) + u16(i_cext - 1) + PW_NODE + PW_INV_IN
assert not schnorr_verify(tagged_hash("gazpacho/ext-invoice", bad), xonly(host_sk), inv_sig)
print("PW-V2r (refuse): c_ext 83 under the same invoice_sig: signature fails")

# The four kinds (messages.md 14.11)
m1054 = pw_msg(1054, tlv([(2, PW_CHAN), (4, PW_INV_OUT), (6, u64(110_000))]))
m1056 = pw_msg(1056, tlv([(2, PW_CHAN), (4, PW_HASH), (8, PW_QUOTE_ID), (10, u64(q_amt_out)),
                          (12, u64(q_fee_lim)), (14, u64(q_host_fee)), (16, u32(q_budget)),
                          (18, u64(q_expiry)), (20, PW_NODE), (22, quote_sig)]))
m1056r = pw_msg(1056, tlv([(2, PW_CHAN), (4, PW_HASH), (6, u16(1))]))
m1058 = pw_msg(1058, tlv([(2, PW_CHAN), (4, PW_HASH), (6, u64(i_amt)), (8, u32(3600)), (10, u16(58)),
                          (12, PW_SECRET)]))
m1060 = pw_msg(1060, tlv([(2, PW_CHAN), (4, PW_HASH), (8, PW_INV_IN), (10, u64(i_fee)), (12, u16(i_cext)),
                          (14, PW_NODE), (16, inv_sig)]))
for name, m in (("PW-V3 ext_quote_request (1054)", m1054), ("PW-V4 ext_quote (1056)", m1056),
                ("PW-V4r ext_quote (1056), refusal 1 no route", m1056r),
                ("PW-V5 ext_invoice_request (1058)", m1058), ("PW-V6 ext_invoice (1060)", m1060)):
    show(name, m)
print("\n== PW done")

# ================================================================ section SOLO ===
# spec/terms.md 4.2b, spec/exit.md 3.1a, 4.4a, spec/channel.md 2a, spec/safety-rule.md 3a
# (job solospec, 2026-12-17; owner question 1, "okay, yes on 1"): the solo tree.
# Every member's channel output sits directly on the last tree transaction of its
# path; there is no leaf kickoff, leaf transaction, spare, kickoff payout or spare
# payout. Written from the rules, independently of sections AC and AS and of the
# C code: its own splitter, sizing, KeyAgg (checked against BIP 327's vector),
# BIP 86 tweak, serialiser and txids. Checked here against job soloe1's measured
# figures (E1, 2026-12-17) and docs/notes/solo-leaf.md's calculator.
print("\n== SOLO: the solo tree (terms.md 4.2b): amounts, receipt floor, payouts, dates and bytes")

SO_ANCHOR = 240
SO_DUST = 546
SO_P2A = bytes.fromhex("51024e73")


def so_fee(rate, vsize):
    """terms.md 4.2's one fee rule: ceil(rate x vsize / 1000), rate in sat/kvB."""
    return -(-rate * vsize // 1000)


def so_vsize(k):
    """A version-3 transaction, one key-path input with a 64-byte signature,
    k P2TR outputs and the P2A last."""
    return 81 + 43 * k


def so_P(rate):
    """terms.md 4.4's payout reserve P(r), a one-member payout sized at 125 vB."""
    return so_fee(rate, 125) + SO_ANCHOR


def so_shape(levels, members, d=0):
    """terms.md 4.2's split rule over a list of member indexes. A one-member
    position under entry 3 is a channel output of its parent (the solo tree),
    not a leaf pair. Returns ("chan", member, depth) or ("node", depth, kids)."""
    a = levels[d] if d < len(levels) else levels[-1]
    m = len(members)
    if a == 3 and m == 1:
        return ("chan", members[0], d)
    if a == 3:
        sizes = [m // 2, m - m // 2]
    else:
        if m <= a:
            raise ValueError(f"{m} members at depth {d} under width {a}")
        sizes, rem = [], m
        for j in range(a):
            if rem == 0:
                break
            cc = min(rem, -(-rem // (a - j)))
            sizes.append(cc)
            rem -= cc
    kids, at = [], 0
    for s in sizes:
        kids.append(so_shape(levels, members[at:at + s], d + 1))
        at += s
    return ("node", d, kids)


def so_need(t, c, rate):
    """R_S: a channel needs exactly c; a node its outputs + fee(k) + anchor."""
    if t[0] == "chan":
        return c
    kids = t[2]
    return sum(so_need(k, c, rate) for k in kids) + so_fee(rate, so_vsize(len(kids))) + SO_ANCHOR


def so_members(t):
    return [t[1]] if t[0] == "chan" else sum((so_members(k) for k in t[2]), [])


def so_depth(t):
    return t[2] if t[0] == "chan" else max(so_depth(k) for k in t[2])


def so_nodes(t):
    return [] if t[0] == "chan" else [t] + sum((so_nodes(k) for k in t[2]), [])


def so_import_min(n, rate):
    """factory_build_tree's floor (terms.md 4.2), sized for leaf pairs."""
    return 2 * (2 * n - 1) * (so_fee(rate, so_vsize(1)) + SO_ANCHOR) + 1092 * n


def so_receipt_ok(shape_for, channel_sat, rate, n_lo, n_hi):
    """terms.md 4.2b's receipt bound, for every member count n_lo..n_hi:
    c <= the supply; c' = c - 546 - fee(1) - fee(2) - 480 >= 546 (the import's
    capacity bound in the prefix check); R_S(root) >= the import's minimum
    funding; R_S(root) <= the supply. False on any failure (fail closed)."""
    c = channel_sat + so_P(rate)
    if c > 2_100_000_000_000_000:
        return False
    c_prime = c - SO_DUST - so_fee(rate, so_vsize(1)) - so_fee(rate, so_vsize(2)) - 2 * SO_ANCHOR
    if c_prime < SO_DUST:
        return False
    for n in range(n_lo, n_hi + 1):
        need = so_need(so_shape(shape_for(n), list(range(n))), c, rate)
        if need < so_import_min(n, rate) or need > 2_100_000_000_000_000:
            return False
    return True


def so_t1_shape(n):
    """T1's shape table: [3] up to 4 members, [4, 3] up to 16 (terms.md 11);
    beyond it, the illustration shapes of solo-leaf.md: [4, 3] to 23, [4, 4, 3] to 64."""
    return [3] if n <= 4 else [4, 3] if n <= 23 else [4, 4, 3]


# --- SOLO-A: amounts, T1 at 0.1 sat/vB ---
so_c = 100_000 + so_P(100)
assert so_P(100) == 253 and so_c == 100_253
SO_T14 = so_shape([3], [0, 1, 2, 3])
assert so_need(SO_T14, so_c, 100) == 401_783                       # solo-leaf.md 5.1, E1
assert so_need(so_shape([4, 3], list(range(23))), so_c, 100) == 2_310_968
assert so_need(so_shape([4, 4, 3], list(range(64))), so_c, 100) == 6_429_858     # E1
assert so_depth(SO_T14) == 2 and so_depth(so_shape([4, 4, 3], list(range(64)))) == 4
for n in (3, 4, 5, 8, 16, 23, 64):
    t = so_shape(so_t1_shape(n), list(range(n)))
    assert sorted(so_members(t)) == list(range(n))                  # every member exactly once
    for nd in so_nodes(t):                                          # input = outputs + fee + anchor
        outs = [so_need(k, so_c, 100) for k in nd[2]]
        assert so_need(nd, so_c, 100) == sum(outs) + so_fee(100, so_vsize(len(outs))) + SO_ANCHOR
    print(f"  SOLO-A {n:2d} members, shape {so_t1_shape(n)}: funding {so_need(t, so_c, 100):,}, "
          f"{len(so_nodes(t))} tree transactions, deepest channel at depth {so_depth(t)}, every channel output {so_c:,}")
# The saving against spare rule 1 (section AS: 407,019 at T1-4): 1,309 per member.
assert (407_019 - 401_783) // 4 == 1_309
# The import's capacity-mode mapping used by the prefix check (E1): c' and stock 546.
so_cprime = so_c - SO_DUST - so_fee(100, so_vsize(1)) - so_fee(100, so_vsize(2)) - 2 * SO_ANCHOR
assert so_cprime == 99_197
print(f"  SOLO-A prefix check mapping: c' = {so_cprime:,} with leaf stock 546; the import's output into each"
      f" dropped leaf kickoff is then c' + 546 + 13 + 17 + 480 = {so_cprime + 546 + 13 + 17 + 480:,} = c")

# --- SOLO-F: the receipt floor (E1's measurements, reproduced) ---
SO_FLOOR = {(2, 100): 1_470, (4, 100): 1_532, (23, 100): 1_606, (64, 100): 1_630,
            (2, 1000): 1_616, (4, 1000): 1_696, (23, 1000): 1_794, (64, 1000): 1_828,
            (2, 10_000): 3_087, (4, 10_000): 3_350, (23, 10_000): 3_696, (64, 10_000): 3_827}
SO_FLOOR_SHAPE = {2: [3], 4: [3], 23: [4, 3], 64: [4, 4, 3]}
for (n, rate), low in SO_FLOOR.items():
    lv = SO_FLOOR_SHAPE[n]
    ok = lambda cs: so_receipt_ok(lambda _n: lv, cs, rate, n, n)
    assert ok(low) and not ok(low - 1), (n, rate, low)
print("  SOLO-F lowest channel_sat a single member count accepts (refused one sat below), E1's measurements:")
for rate in (100, 1000, 10_000):
    print(f"    {rate:>6} sat/kvB: " + ", ".join(f"{n} members {SO_FLOOR[(n, rate)]:,}" for n in (2, 4, 23, 64)))
# The vectors of terms.md 4.2b: a lobby is judged over every count up to target.
assert so_receipt_ok(so_t1_shape, 1_532, 100, 3, 4) and not so_receipt_ok(so_t1_shape, 1_531, 100, 3, 4)
assert so_receipt_ok(so_t1_shape, 3_350, 10_000, 3, 4) and not so_receipt_ok(so_t1_shape, 3_349, 10_000, 3, 4)
assert so_receipt_ok(lambda _n: [4, 4, 3], 1_630, 100, 64, 64) and not so_receipt_ok(lambda _n: [4, 4, 3], 1_629, 100, 64, 64)
assert not so_receipt_ok(so_t1_shape, 100_000, 1_000_000, 3, 4)          # term 32's maximum
assert so_receipt_ok(so_t1_shape, 100_000, 100, 3, 16)                   # T1 itself
def so_maxrate(lv, n, channel_sat=100_000):
    """The highest rate one member count accepts. Acceptance is NOT monotone in the
    rate (the ceilings in fee(.) leave isolated refused rates, revssa L1), so this search
    only finds a candidate; the exact scan below fixes the top and the gaps."""
    lo, hi = 100, 1_000_000
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if so_receipt_ok(lambda _n: lv, channel_sat, mid, n, n):
            lo = mid
        else:
            hi = mid - 1
    return lo


so_hi4, so_hi64 = so_maxrate([3], 4), so_maxrate([4, 4, 3], 64)
assert (so_hi4, so_hi64) == (535_983, 442_991)                           # solo-leaf.md 6.1: about 536 and 443 sat/vB
# Exact scan of every rate in the 20,000 sat/kvB below the top and 2,000 above: the
# refused rates there are exactly these gaps (the check is evaluated at the terms' rate
# exactly, never interpolated; terms.md 4.2b).
SO_GAPS = {4: ([3], so_hi4, [535_976]), 64: ([4, 4, 3], so_hi64, [442_984])}
for n_, (lv_, hi_, gaps_) in SO_GAPS.items():
    refused = [r for r in range(hi_ - 20_000, hi_ + 2_001)
               if not so_receipt_ok(lambda _n: lv_, 100_000, r, n_, n_)]
    assert [r for r in refused if r <= hi_] == gaps_, (n_, refused[:5])
    assert all(r > hi_ for r in refused if r not in gaps_)
print("  SOLO-F vectors: T1 shapes, target 4: channel_sat 1,531 refused, 1,532 accepted (0.1 sat/vB);"
      " 3,349 refused, 3,350 accepted (10 sat/vB); [4,4,3] at 64: 1,629 refused, 1,630 accepted;"
      f" channel_sat 100,000 at 1,000,000 sat/kvB refused; accepted up to {so_hi4:,} sat/kvB at 4 members"
      f" and {so_hi64:,} at 64; not monotone: {SO_GAPS[4][2][0]:,} and {SO_GAPS[64][2][0]:,} are refused below those tops")


# --- SOLO-P: the payouts of a solo tree ---
def so_split(amount_in, vsize, caps):
    """A payout's or the distribution's outputs: each member its payout capacity
    plus an equal share of the rest. Returns (outputs, remainder)."""
    rest = amount_in - so_fee(RATE_SO, vsize) - SO_ANCHOR - sum(caps)
    assert rest >= 0
    share = rest // len(caps)
    return [cp + share for cp in caps], rest - share * len(caps)


RATE_SO = 100
so_fund = so_need(SO_T14, so_c, RATE_SO)
dist, drem = so_split(so_fund, so_vsize(4), [so_c] * 4)
dist[0] += drem                                    # the distribution: remainder to the first member
assert dist == [100_380, 100_379, 100_379, 100_379]
g1, g1rem = so_split(so_need(SO_T14[2][0], so_c, RATE_SO), so_vsize(2), [so_c] * 2)
assert g1 == [100_253, 100_253] and g1rem == 0      # a tree payout: remainder to its fee
chpay = so_c - so_fee(RATE_SO, so_vsize(1)) - SO_ANCHOR
assert chpay == 100_000
# Signing items: tree transactions + distribution + one payout per node output + one per channel.
def so_items(t):
    nodes = so_nodes(t)
    node_outs = sum(1 for nd in nodes for k in nd[2] if k[0] == "node") + 1   # + the funding's distribution
    return len(nodes) + node_outs + len(so_members(t))
assert so_items(SO_T14) == 10
assert so_items(so_shape([4, 3], list(range(23)))) == 63 and so_items(so_shape([4, 4, 3], list(range(64)))) == 170
print(f"  SOLO-P T1-4 at E: distribution {dist} (253 vB); root output's payout {g1} (167 vB);"
      f" channel payout {chpay:,} (124 vB); signing items 10 (23 members: 63; 64: 170)")
# The payout invariant (exit.md 3.1): each payout pays each member under it at least
# what every later state pays it at E: 100,380 >= 100,253 >= 100,000, nothing on a leaf pair.
assert min(dist) >= max(g1) >= chpay


# --- SOLO-D: dates (signet constants, exit.md 4.3) ---
SO_B, SO_A, SO_M, SO_MH = 3, 6, 14, 8
def so_dates(d):
    n = d + 1                                       # d tree transactions on the path, then the commitment
    return {"n": n, "allowance": (n + 1) * SO_A + (SO_B - 1) + SO_M,
            "force_by_whole_path": (SO_B - 1) + n * SO_A + SO_MH,
            "placement": (SO_B - 1) + (d + 1) * SO_A + SO_MH,
            "x_lower": (SO_B - 1) + (d + 1) * SO_A + SO_M}
assert so_dates(2) == {"n": 3, "allowance": 40, "force_by_whole_path": 28, "placement": 28, "x_lower": 34}
assert so_dates(4)["allowance"] == 52 and so_dates(4)["placement"] == 40
assert so_dates(1)["force_by_whole_path"] == 22
for d in (1, 2, 3, 4):
    print(f"  SOLO-D depth {d}: path n = {so_dates(d)['n']}, min_final_cltv_delta >= {so_dates(d)['allowance']},"
          f" host_force_by = E - {so_dates(d)['force_by_whole_path']} (whole path missing), placement E - E_wd >="
          f" {so_dates(d)['placement']}, record 24 lower bound X = {so_dates(d)['x_lower']}")


# --- SOLO-C: the coinless member's end-date costs (exit.md 5.10; terms.md 4.2a's formulas) ---
def so_bump(r, v):
    if so_fee(RATE_SO, v) + SO_ANCHOR >= -(-r * (v + 65) // 1000):
        return 0
    return max(0, so_fee(r, v + 111) - so_fee(RATE_SO, v))


def so_cfactory(t, r, channel_sat=100_000):
    """C_factory: over every stop of every member's path, the bump of what it
    sends there less that payout's surplus above channel_sat, counted as if it
    bumped alone; the largest over members."""
    n = len(so_members(t))
    fund = so_need(t, so_c, RATE_SO)
    d_out, d_rem = so_split(fund, so_vsize(n), [so_c] * n)
    d_out[0] += d_rem
    worst = 0
    for m in range(n):
        stops = [(so_vsize(n), d_out[m])]
        def walk(nd):
            for k in nd[2]:
                if m in so_members(k):
                    if k[0] == "chan":
                        stops.append((so_vsize(1), chpay))
                    else:
                        caps = [so_c] * len(so_members(k))
                        outs, _ = so_split(so_need(k, so_c, RATE_SO), so_vsize(len(caps)), caps)
                        stops.append((so_vsize(len(caps)), outs[so_members(k).index(m)]))
                        walk(k)
        walk(t)
        worst = max(worst, max(max(0, so_bump(r, v) - (pay - channel_sat)) for v, pay in stops))
    return worst


SO_CF = {4: ([3], (0, 3_235, 17_795, 72_395)), 23: ([4, 3], (613, 11_242, 58_482, 235_632)),
         64: ([4, 4, 3], (2_202, 28_698, 146_458, 588_058))}
for n, (lv, want) in SO_CF.items():
    got = tuple(so_cfactory(so_shape(lv, list(range(n))), r) for r in (1000, 10_000, 50_000, 200_000))
    assert got == want, (n, got)
    print(f"  SOLO-C {n} members: C_factory at 1 / 10 / 50 / 200 sat/vB = " + " / ".join(f"{x:,}" for x in got))
so_cleaf = tuple(so_bump(r, so_vsize(1)) for r in (1000, 10_000, 50_000, 200_000))
assert so_cleaf == (0, 2_337, 11_737, 46_987)
so_path = tuple(sum(so_bump(r, so_vsize(2)) for _ in range(2)) for r in (1000, 10_000, 50_000, 200_000))
assert so_path == (0, 5_526, 27_766, 111_166)
SO_COMMIT_SWEEP = (137, 4_680, 24_800, 100_250)       # channel.md 6.4 (T's C_leave less its path, section AC)
assert tuple(a + b for a, b in zip(so_path, SO_COMMIT_SWEEP)) == (137, 10_206, 52_566, 211_416)
print(f"  SOLO-C C_leaf {so_cleaf}; T1-4 whole path {so_path}; C_leave with the commitment and sweep"
      " 137 / 10,206 / 52,566 / 211,416")


# --- SOLO-K: BIP 327 KeyAgg and BIP 86, for the byte vectors ---
def so_cpoint(b33):
    pt = lift_x(int.from_bytes(b33[1:], "big"))
    return pt if b33[0] == 2 else (pt[0], P - pt[1])


def so_keyagg(pks):
    """BIP 327 KeyAgg of 33-byte keys, in the given order (no sorting)."""
    L = tagged_hash("KeyAgg list", b"".join(pks))
    second = next((pk for pk in pks[1:] if pk != pks[0]), b"\x00" * 33)
    q = None
    for pk in pks:
        a = 1 if pk == second else int.from_bytes(tagged_hash("KeyAgg coefficient", L + pk), "big") % N
        q = point_add(q, point_mul(so_cpoint(pk), a))
    return q


def so_p2tr_bip86(pks):
    """OP_1 <Q>: the BIP 86 key (no script tree) of KeyAgg(pks)."""
    q = so_keyagg(pks)
    p = lift_x(q[0])
    t = int.from_bytes(tagged_hash("TapTweak", q[0].to_bytes(32, "big")), "big") % N
    return bytes([0x51, 0x20]) + point_add(p, point_mul(G, t))[0].to_bytes(32, "big")


_X1 = bytes.fromhex("02F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9")
_X2 = bytes.fromhex("03DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659")
_X3 = bytes.fromhex("023590A94E768F8E1815C2F24B4D80A8E3149316C3518CE7B7AD338368D038CA66")
assert so_keyagg([_X1, _X2, _X3])[0].to_bytes(32, "big").hex().upper() == \
    "90539EEDE565F5D054F32CC0C220126889ED1E5D193BAF15AEF344FE59D4610C"          # BIP 327 key_agg vector 1


def so_le(x, n):
    return x.to_bytes(n, "little")


def so_tx(prev_txid_internal, vout, nseq, outs, locktime):
    """Version 3, one input, empty scriptSig; outs = [(amount, script)], P2A included."""
    b = so_le(3, 4) + b"\x01" + prev_txid_internal + so_le(vout, 4) + b"\x00" + so_le(nseq, 4)
    b += bytes([len(outs)]) + b"".join(so_le(a, 8) + bytes([len(s)]) + s for a, s in outs)
    return b + so_le(locktime, 4)


def so_txid(raw):
    return hashlib.sha256(hashlib.sha256(raw).digest()).digest()


# --- SOLO-X: T1-4 at 0.1 sat/vB, bytes and txids (test keys, never for coins) ---
so_host = compressed(test_key("host"))
so_mem = [compressed(test_key(f"solo member {i} factory")) for i in range(1, 5)]
so_pay = [bytes([0x51, 0x20]) + xonly(test_key(f"solo member {i} payout")) for i in range(1, 5)]
so_fund_txid = hashlib.sha256(b"gazpacho test solo funding").digest()   # internal order, output 0
SO_E = 300_000
so_fund_spk = so_p2tr_bip86([so_host] + so_mem)


def so_spk(members):
    return so_p2tr_bip86([so_host] + [so_mem[i] for i in members])


so_out = {}


def so_emit(t, prev, vout, label):
    """Every tree transaction of t, top-down: nSequence 1, lock time 0."""
    outs = [(so_need(k, so_c, RATE_SO), so_spk(so_members(k))) for k in t[2]] + [(SO_ANCHOR, SO_P2A)]
    raw = so_tx(prev, vout, 1, outs, 0)
    assert len(raw) == 64 + 43 * len(t[2])                       # 81 + 43k vB once signed
    assert so_need(t, so_c, RATE_SO) - sum(a for a, _ in outs) == so_fee(RATE_SO, so_vsize(len(t[2])))
    so_out[label] = raw
    txid = so_txid(raw)
    for j, k in enumerate(t[2]):
        if k[0] == "node":
            so_emit(k, txid, j, label + f".{j}")


so_emit(SO_T14, so_fund_txid, 0, "N")
for i, m in enumerate(so_mem):
    assert so_spk([i]) == so_p2tr_bip86([so_host, m])            # channel.md CN-2: KeyAgg(host, member)
assert so_spk([0, 1, 2, 3]) == so_fund_spk
nA = so_txid(so_out["N.0"])
so_out["dist"] = so_tx(so_fund_txid, 0, 0xFFFFFFFE, [(a, so_pay[i]) for i, a in enumerate(dist)] + [(SO_ANCHOR, SO_P2A)], SO_E)
so_out["payout N:0"] = so_tx(so_txid(so_out["N"]), 0, 1, [(g1[0], so_pay[0]), (g1[1], so_pay[1]), (SO_ANCHOR, SO_P2A)], SO_E)
so_out["channel payout m1"] = so_tx(nA, 0, 1, [(chpay, so_pay[0]), (SO_ANCHOR, SO_P2A)], SO_E)
print("  SOLO-X T1-4, R = 100 sat/kvB, E = 300,000, funding outpoint (sha256('gazpacho test solo funding'), 0),"
      " keys test_key('host') and test_key('solo member i factory'), payout scripts 51 20 x(test_key('solo member i payout'))")
show("SOLO-X funding script (KeyAgg host, m1..m4, BIP 86)", so_fund_spk)
show("SOLO-X channel script m1 (KeyAgg host, m1, BIP 86)", so_spk([0]))
for label in ("N", "N.0", "N.1", "dist", "payout N:0", "channel payout m1"):
    show(f"SOLO-X {label} (unsigned)", so_out[label])
    print(f"SOLO-X {label} txid =", so_txid(so_out[label])[::-1].hex())
print("  N is the root; N.0 holds m1 and m2's channels at outputs 0 and 1; N.1 m3's and m4's."
      " The channel outpoint of m1 is (txid of N.0, 0), of m2 (N.0, 1), of m3 (N.1, 0), of m4 (N.1, 1).")


# --- SOLO-R: the reservations for shared slots leave every all-solo byte unchanged ---
# A builder with reservations 2 (child kinds node, channel, stock), 3 (output order:
# a group's channels in member order, then its stock, P2A last), 4 (payout capacity
# = channel + floor(stock / K) for each stock under the output), 6 (the stock key,
# a key of its own per member) and 10 (a group inside one last node, contiguous)
# in place. With no group it must give section SOLO-X's bytes exactly; with #297's
# M4 it must give #297's figures (job soloe2 reproduced them with its own builder).
def so_slot_need(t, groups):
    """(amount needed, payout capacity per member) for a subtree under groups."""
    if t[0] == "chan":
        return so_c, {t[1]: so_c}
    outs, caps = so_slot_outputs(t, groups)
    return sum(a for a, _ in outs) + so_fee(RATE_SO, so_vsize(len(outs))) + SO_ANCHOR, caps


def so_slot_outputs(t, groups):
    """A node's P2TR outputs [(amount, script)] and its members' payout capacities."""
    outs, caps = [], {}
    chans_here = [k[1] for k in t[2] if k[0] == "chan"]
    for k in t[2]:
        need, kc = so_slot_need(k, groups)
        outs.append((need, so_spk(so_members(k))))
        caps.update(kc)
        if k[0] != "chan":
            continue
        for g, stock in groups:
            if k[1] == g[-1]:
                pos = [chans_here.index(x) if x in chans_here else -1 for x in g]
                if -1 in pos or pos != list(range(pos[0], pos[0] + len(g))):
                    raise ValueError(f"group {g} is not contiguous inside one last node")
                stock_spk = so_p2tr_bip86([so_host] + [compressed(test_key(f"solo member {x + 1} stock")) for x in g])
                outs.append((stock, stock_spk))
                for x in g:
                    caps[x] += stock // len(g)
    return outs, caps


def so_slot_emit(t, prev, vout, label, groups, acc):
    outs, _ = so_slot_outputs(t, groups)
    raw = so_tx(prev, vout, 1, outs + [(SO_ANCHOR, SO_P2A)], 0)
    acc[label] = raw
    for j, k in enumerate([k for k in t[2]]):
        if k[0] == "node":
            so_slot_emit(k, so_txid(raw), j, label + f".{j}", groups, acc)


so_r = {}
so_slot_emit(SO_T14, so_fund_txid, 0, "N", [], so_r)
assert so_r == {k: v for k, v in so_out.items() if k.startswith("N")}      # every all-solo tree byte unchanged
assert so_slot_need(SO_T14, [])[0] == 401_783
assert so_slot_need(SO_T14, [])[1] == {m: so_c for m in range(4)}          # payout capacity = the channel output
m4_need, m4_caps = so_slot_need(SO_T14, [((0, 1), 200_000)])
assert m4_need == 601_787                                                    # #297 section 2, E2
assert so_slot_need(SO_T14[2][0], [((0, 1), 200_000)])[0] == 400_767       # the output into N_AB
nab_pay, _ = so_split(400_767, so_vsize(2), [m4_caps[0], m4_caps[1]])
assert nab_pay == [200_255, 200_255]                                         # #297: the G1 payout under reservation 4
assert (200_000 - so_fee(RATE_SO, so_vsize(2)) - SO_ANCHOR) // 2 == 99_871  # #297: the stock's payout
for bad in ([((1, 2), 50_000)], [((0, 2), 50_000)]):                       # across two nodes; not contiguous
    try:
        so_slot_need(SO_T14, bad)
        raise AssertionError("must be refused")
    except ValueError:
        pass
print("  SOLO-R with reservations 2, 3, 4, 6 and 10 in place and no group: the root and both last nodes are"
      " byte for byte SOLO-X's, payout capacity is the channel output; #297's M4 (m1 and m2 sharing a"
      " 200,000 stock): funding 601,787, output into N_AB 400,767, its payout 200,255 each, stock payout 99,871;"
      " a group across two last nodes, or not contiguous, is refused")
# --- SOLO-RT: what moves with the prepaid rate R (exit.md 6.4a, "R stays a term") ---
# Every figure above is T1's, at R = 100 sat/kvB. Job claimsafe studies a higher R; these are the
# same T1-4 figures at R = 1,000 and 10,000 sat/kvB. The anchor (240) and dust (546) do not move;
# neither do TRUC's limits behind the free hold (1,000-vB child, 1,167-vB pin package).
def so_split_at(R, amount_in, vsize, caps):
    rest = amount_in - so_fee(R, vsize) - SO_ANCHOR - sum(caps)
    assert rest >= 0
    share = rest // len(caps)
    return [cp + share for cp in caps], rest - share * len(caps)


def so_bump_at(R, r, v):
    """o(r) for a payout of v vB prepaid at R: 0 while its anchor alone reaches r."""
    if so_fee(R, v) + SO_ANCHOR >= -(-r * (v + 65) // 1000):
        return 0
    return max(0, so_fee(r, v + 111) - so_fee(R, v))


def so_reach(R, v):
    """The highest market rate (sat/kvB) at which the payout needs its anchor only."""
    r = 0
    while so_bump_at(R, r + 1, v) == 0:
        r += 1
    return r


def so_at_rate(R):
    c = 100_000 + so_P(R)
    fund = so_need(SO_T14, c, R)
    d, drem = so_split_at(R, fund, so_vsize(4), [c] * 4)
    d[0] += drem
    g, grem = so_split_at(R, so_need(SO_T14[2][0], c, R), so_vsize(2), [c] * 2)
    ch = c - so_fee(R, so_vsize(1)) - SO_ANCHOR
    return {"c": c, "funding": fund, "dist": d, "tree_payout": g[0], "tree_rem": grem, "channel_payout": ch,
            "reach_tree": so_reach(R, so_vsize(2)), "reach_channel": so_reach(R, so_vsize(1)),
            "ceiling_tree": g[0] // 4, "ceiling_channel": ch // 4, "o_channel_at_10": so_bump_at(R, 10_000, so_vsize(1))}


SO_RT = {100: {"c": 100_253, "funding": 401_783, "dist": [100_380, 100_379, 100_379, 100_379],
               "tree_payout": 100_253, "tree_rem": 0, "channel_payout": 100_000, "reach_tree": 1_107,
               "reach_channel": 1_338, "ceiling_tree": 25_063, "ceiling_channel": 25_000, "o_channel_at_10": 2_337},
         1_000: {"c": 100_365, "funding": 402_681, "dist": [100_547] * 4, "tree_payout": 100_365,
                 "tree_rem": 0, "channel_payout": 100_001, "reach_tree": 1_754, "reach_channel": 1_925,
                 "ceiling_tree": 25_091, "ceiling_channel": 25_000, "o_channel_at_10": 2_226},
         10_000: {"c": 101_490, "funding": 411_690, "dist": [102_230] * 4, "tree_payout": 101_490,
                  "tree_rem": 0, "channel_payout": 100_010, "reach_tree": 8_232, "reach_channel": 7_830,
                  "ceiling_tree": 25_372, "ceiling_channel": 25_002, "o_channel_at_10": 1_110}}
for R, want in SO_RT.items():
    got = so_at_rate(R)
    assert got == want, (R, got)
    assert got["channel_payout"] >= 100_000 and min(got["dist"]) >= got["tree_payout"] >= got["channel_payout"]
    print(f"  SOLO-RT R = {R:,} sat/kvB, T1-4: c {got['c']:,}, funding {got['funding']:,}, distribution"
          f" {got['dist']}, tree payout {got['tree_payout']:,}, channel payout {got['channel_payout']:,};"
          f" anchor alone reaches {got['reach_tree']:,} (tree payout) and {got['reach_channel']:,} (channel"
          f" payout) sat/kvB; 25% of the member's output: tree payout {got['ceiling_tree']:,}, channel payout"
          f" {got['ceiling_channel']:,}; o at 10 sat/vB on the channel payout"
          f" {got['o_channel_at_10']:,}")
assert so_at_rate(RATE_SO)["funding"] == so_fund                 # the T1 figures above are R = 100's row

# --- SOLO-CP: the end-date worst pin, solo tree (exit.md 5.10a; D-solo5-5) ---
# The larger of C_E, a stranger's P2A pin on the 124-vB channel payout (only while
# the payout's own rate is below r) and the host's commitment V_cm(k) = 197 + 43k
# with a 1,000-vB child just below r, which spends the same channel output and so
# competes at any R: the payout and its 111-vB child must pay that package's whole
# fee plus the 1 sat/vB incremental fee on their 235 vB. k = 8 (channel.md 7.5).
SO_INCR = 1_000                                       # sat/kvB, Core 28.x and 29.0 (5.9)


def so_chan_pin(R, r, k=8):
    v = so_vsize(1)
    f = so_fee(R, v)
    c = so_bump_at(R, r, v)
    p2a = 0
    if f * 1000 < r * v:                              # the payout alone does not reach r
        p2a = max(0, so_fee(r, v + 1000) - f - 1) + so_fee(SO_INCR, 111)
    host = max(0, so_fee(r, 197 + 43 * k + 1000) - 1 + so_fee(SO_INCR, v + 111) - f)
    return max(c, p2a, host)


SO_RATES = (1000, 10_000, 50_000, 200_000)
so_cp = tuple(so_chan_pin(100, r) for r in SO_RATES)
assert so_cp == (1_762, 15_631, 77_271, 308_421), so_cp
so_cp_rr = tuple(so_chan_pin(r, r) for r in SO_RATES)     # R = r: C_E alone would show 0 / 1,110 / ...
assert so_cp_rr == (1_651, 14_404, 71_084, 283_634), so_cp_rr
assert so_chan_pin(100, 10_000, 0) == 12_191 and so_chan_pin(100, 10_000, 1) == 12_621
assert so_chan_pin(100, 104) == 382 and so_chan_pin(100, 105) == 383
assert so_chan_pin(100_000, 10_000) == 3_244 and so_chan_pin(12_000, 12_000) == 17_238
for R_ in (100, 1_000, 10_000):
    for r_ in range(100, 300_001, 997):
        row = [so_chan_pin(R_, r_, k_) for k_ in range(9)]
        assert row == sorted(row) and row[0] >= so_bump_at(R_, r_, so_vsize(1))
        # where the commitment's term is positive, each payment output adds 43 vB at r: 43r/1000 sat, +-1
        if so_fee(r_, 1197) - 1 + so_fee(SO_INCR, 235) > so_fee(R_, so_vsize(1)):
            assert all(-(-43 * r_ // 1000) - 1 <= b - a <= -(-43 * r_ // 1000) + 1
                       for a, b in zip(row, row[1:]))
# 5.10's leaf-pair pin beside it (the host's leaf transaction, 167 vB, against the kickoff payout, at
# Core 29's 0.1 sat/vB incremental fee), for 5.10a's table; unchanged by SOLO-CP.
def so_pair_pin(R, r):
    v, f = so_vsize(1), so_fee(R, so_vsize(1))
    if f * 1000 >= r * v:
        return so_bump_at(R, r, v)
    p2a = max(so_fee(r, v + 111) - f, max(0, so_fee(r, v + 1000) - f - 1) + so_fee(SO_INCR, 111))
    host = max(0, so_fee(r, so_vsize(2) + 1000) - 1 + so_fee(100, v + 111) - f)
    return max(so_bump_at(R, r, v), p2a, host)


assert tuple(so_pair_pin(100, r) for r in SO_RATES) == (1_221, 11_680, 58_360, 233_410)
so_cp_q = next(r for r in range(1000, 100_000) if so_chan_pin(100, r) > so_at_rate(100)["ceiling_channel"])
assert so_cp_q == 16_080, so_cp_q
print("  SOLO-CP worst pin at E, T1-4 at R = 100: " + " / ".join(f"{x:,}" for x in so_cp) + " at 1 / 10 / 50 / 200"
      " sat/vB; at R = r " + " / ".join(f"{x:,}" for x in so_cp_rr) + f"; k = 0: 12,191 at 10 sat/vB;"
      f" above 25,000 (25% of the channel payout) from {so_cp_q:,} sat/kvB")


# D-solospec-13's owner question (SOLO-TREE.md 5): o at 2 and 20 sat/vB, T1-4 at R = 100.
SO_Q13 = {(2_000, 1): 457, (20_000, 1): 4_687, (2_000, 2): 539, (20_000, 2): 5_543}
for (r_, k_), want in SO_Q13.items():
    assert so_bump_at(100, r_, so_vsize(k_)) == want, (r_, k_)
print("  SOLO-Q13 o on the channel payout 457 at 2 sat/vB, 4,687 at 20; on a tree payout 539 and 5,543")
print("== SOLO done")


# ============================================================== LH-1 =========
# Section LH (job lh1spec, 2026-12-22; TENTATIVE on the owner's WORKING
# ASSUMPTION 5): the late-host rule of spec/exit.md 4.4b and spec/channel.md 4.7.
# LH-1 dates, LH-2 heights, LH-3 the three script trees (test keys), LH-4 record
# 24's bound, LH-5 storage per update, LH-6 the late sweep's size, LH-7 a late
# ladder and one signed rung, LH-8 the penalty at 153 vB, LH-9 the late blob's
# keys, LH-10 the late blob's drop rule. The scripts reuse tools/channel_ref.py's builders,
# so the unchanged leaves are byte for byte the channel's.
import os as _lh_os
import sys as _lh_sys
_lh_sys.path.insert(0, _lh_os.path.dirname(_lh_os.path.abspath(__file__)))
import channel_ref as LR  # noqa: E402

LH_B, LH_A, LH_M, LH_MH, LH_STOP, LH_LAG = 3, 6, 14, 8, 6, 2   # exit.md 4.3, signet
LH_W, LH_D, LH_DLATE, LH_SHOST, LH_SMAX, LH_PAD = 144, 144, 144, 72, 144, 3
LH_NOTICE = 144                                               # FORCE_NOTICE_LEAD


def lh_floor(B=LH_B, A=LH_A, MH=LH_MH):
    return 1 + (B - 1) + A + MH


def lh_shift(s_host=LH_SHOST, dlate=LH_DLATE):
    return dlate + s_host - (LH_B - 1) - LH_MH


def lh_dates(d, s_host=LH_SHOST, dlate=LH_DLATE):
    """Offsets before E (positive numbers) of exit.md 4.4b.2, whole path missing (n_host = d + 1)."""
    n = d + 1
    force = dlate + s_host + n * LH_A
    old_force = (LH_B - 1) + n * LH_A + LH_MH                  # 4.4a
    return {"force_by": force, "stop": force + LH_STOP, "notice": force + LH_NOTICE,
            "placement": (d + 1) * LH_A + dlate + s_host, "old_force_by": old_force,
            "shift": force - old_force}


assert lh_floor() == 17 and lh_shift() == 206 and lh_shift(17) == 151 and lh_shift(144) == 278
LH_TABLE = {1: (228, 234, 372, 228, 22), 2: (234, 240, 378, 234, 28), 3: (240, 246, 384, 240, 34),
            4: (246, 252, 390, 246, 40)}
for d_, want in LH_TABLE.items():
    x = lh_dates(d_)
    assert (x["force_by"], x["stop"], x["notice"], x["placement"], x["old_force_by"]) == want, (d_, x)
    assert x["shift"] == 206 and x["placement"] == so_dates(d_)["placement"] + 206
print("\n== section LH (exit.md 4.4b, channel.md 4.7; TENTATIVE): the late-host rule, LH-1")
print(f"  LH-1 S_HOST_FLOOR = 1 + (B - 1) + A + M_host = {lh_floor()}; shift = D_late + S_host - (B - 1) - M_host ="
      f" {lh_shift()} at S_host 72 ({lh_shift(17)} at the floor, {lh_shift(144)} at 144)")
for d_ in (1, 2, 3, 4):
    x = lh_dates(d_)
    print(f"  LH-1 depth {d_}: host_force_by = E - {x['force_by']}, host_stop_credit = E - {x['stop']},"
          f" host_notice_at = E - {x['notice']}, placement E - E_wd >= {x['placement']}"
          f" (4.4a: host_force_by E - {x['old_force_by']}; shift {x['shift']})")


def lh_heights(E, D=LH_D, W=LH_W, dlate=LH_DLATE, s_host=LH_SHOST, d=2):
    L = E + W - dlate - 1
    Lh = E + D - dlate - 1
    # An HTLC-timeout with nLockTime h is first valid in block h + 1 (the convention of L), so the
    # timeout's window before L_h + 1 matches the sweep's at host_commit_by: S_host blocks, of which
    # S_HOST_FLOOR are needed (fix round 1, rev374a L-1).
    h_max = Lh - lh_floor()
    h_host = E + D - dlate - s_host - 1
    stop = E - lh_dates(d, s_host, dlate)["stop"]
    return {"L": L, "L_h": Lh, "hard": E - dlate - 1, "commit_by": E - dlate - s_host,
            "H_max": h_max, "H_host": h_host, "c_cap": h_host - stop - LH_PAD,
            "timeout_by": Lh - (LH_B - 1) - LH_MH, "close_ask_by": E - lh_dates(d, s_host, dlate)["force_by"] - LH_LAG}


def lh_first(c, E, W=LH_W, dlate=LH_DLATE):
    """(who moves first on to_local, blocks alone) for a host commitment confirmed in block c. The
    output exists from block c, so the member's blocks alone run from max(L + 1, c), never before c
    (fix round 1: for c > L + 1 it is all of W, not c - E + D_late)."""
    host_open, late_open = c + W, E + W - dlate            # first blocks each leaf is valid in
    if host_open < late_open:
        return "host", late_open - host_open
    if host_open == late_open:
        return "race", 0
    return "member", host_open - max(late_open, c)


LH_E = 300_000
hh = lh_heights(LH_E)
assert (hh["L"] - LH_E, hh["L_h"] - LH_E, hh["hard"] - LH_E, hh["commit_by"] - LH_E) == (-1, -1, -145, -216)
assert (hh["H_max"] - LH_E, hh["H_host"] - LH_E, hh["c_cap"], hh["timeout_by"] - LH_E) == (-18, -73, 164, -11)
assert hh["H_host"] == hh["H_max"] - (LH_SHOST - lh_floor())
h288 = lh_heights(LH_E, D=288)
assert (h288["L_h"] - LH_E, h288["H_max"] - LH_E, h288["H_host"] - LH_E, h288["c_cap"]) == (143, 126, 71, 308)
assert [lh_heights(LH_E, d=k)["c_cap"] for k in (1, 2, 3, 4)] == [158, 164, 170, 176]
assert lh_first(LH_E - 216, LH_E) == ("host", 72) and lh_first(LH_E - 145, LH_E) == ("host", 1)
assert lh_first(LH_E - 144, LH_E) == ("race", 0) and lh_first(LH_E - 143, LH_E) == ("member", 1)
assert lh_first(LH_E, LH_E) == ("member", 144) and lh_first(LH_E + 5, LH_E) == ("member", 144)
assert all(lh_first(LH_E + k_, LH_E) == ("member", LH_W) for k_ in (1, 289, 10_000))
# the host's offered timeout at h = H_host: first valid in block H_host + 1, the same S_host blocks before
# L_h + 1 as the sweep at host_commit_by, so the same slack S_host - floor = 55; at H_max no slack, the
# tie block counted (block h + 1, never block h: fix round 1, rev374a L-1)
assert (hh["L_h"] + 1) - (hh["H_host"] + 1) == LH_SHOST
assert (hh["L_h"] + 1) - (hh["H_host"] + 1) - lh_floor() == LH_SHOST - lh_floor() == 55
assert (hh["L_h"] + 1) - (hh["H_max"] + 1) == lh_floor()
assert (hh["L"] + 1) - (hh["commit_by"] + LH_W) == LH_SHOST       # the sweep's window, for comparison
print(f"  LH-2 at E = {LH_E:,}, D = W = D_late = 144, S_host 72, d = 2: L = L_h = E - 1; hard deadline E - 145;"
      f" host_commit_by E - 216; H_max E - 18; H_host E - 73; PM-2 cap on c = 164 (d = 1 to 4: 158, 164, 170, 176);"
      f" offered timeout confirmed by E - 11; close_ask_by E - {LH_E - hh['close_ask_by']}")
print("  LH-2 at D = 288: L_h = E + 143, H_max = E + 126, H_host = E + 71, cap on c = 308")
print("  LH-2 who moves first on to_local (c: who, blocks alone): E - 216: host 72; E - 145: host 1;"
      " E - 144: race; E - 143: member 1; E: member 144; E + 5, E + 289, E + 10,000: member 144 (all of W)")

# --- LH-3: the three trees on an LH-1 host commitment (test keys; derived keys taken as given) ---
def lh_k(label):
    return LR.ser(LR.pub(test_key("lh1 " + label)))


LH_KEYS = {n: lh_k(n) for n in ("local_delayedpubkey", "revocation_pubkey", "late_key", "local_htlcpubkey",
                                 "remote_htlcpubkey", "K")}
LH_PH = hashlib.sha256(b"lh1 test preimage").digest()


def lh_late(late33, height):
    return LR.push(late33[1:]) + LR.OP_CHECKSIGVERIFY + LR.num(height) + LR.OP_CLTV


def lh_tree3(depth1, a, b, internal_x):
    """(output key, root, {script: control-block path}) for depth1 at depth 1 and (a, b) at depth 2."""
    l1, la, lb = LR.tapleaf(depth1), LR.tapleaf(a), LR.tapleaf(b)
    br = LR.tapbranch(la, lb)
    root = LR.tapbranch(l1, br)
    out, parity = LR.taproot(internal_x, root)
    return out, parity, root, {depth1: [br], a: [lb, l1], b: [la, l1]}


K_ = LH_KEYS
s_delay = LR.s_delay(K_["local_delayedpubkey"], LH_W)
s_rev = LR.s_revoke(K_["local_delayedpubkey"], K_["revocation_pubkey"])
s_late = lh_late(K_["late_key"], hh["L"])
assert len(s_late) == 39 and s_late[0] == 0x20 and s_late[33] == 0xad and s_late[-1] == 0xb1
tl_out, tl_par, tl_root, tl_paths = lh_tree3(s_delay, s_rev, s_late, LR.NUMS_X)
s_succ = LR.s_offered_success(K_["remote_htlcpubkey"], LH_PH)
s_tout = LR.s_offered_timeout(K_["local_htlcpubkey"], K_["remote_htlcpubkey"])
s_latep = lh_late(K_["late_key"], hh["L_h"])
of_out, of_par, of_root, of_paths = lh_tree3(s_succ, s_tout, s_latep, K_["revocation_pubkey"][1:])
s_rem = LR.s_to_remote(K_["K"])
rem_out, _ = LR.taproot(LR.NUMS_X, LR.tapleaf(s_rem))
print("  LH-3 test keys: sha256('gazpacho test key: lh1 <name>') mod n, taken directly as the derived keys:")
for n_, k_ in LH_KEYS.items():
    print(f"    {n_:20s} = {k_.hex()}")
print(f"  LH-3 payment_hash = sha256('lh1 test preimage') = {LH_PH.hex()}")
print(f"  LH-3 host to_local, E = {LH_E:,} (L = {hh['L']:,}), W = 144:")
print(f"    delay leaf (depth 1)  {s_delay.hex()}  hash {LR.tapleaf(s_delay).hex()}")
print(f"    revoke leaf (depth 2) {s_rev.hex()}  hash {LR.tapleaf(s_rev).hex()}")
print(f"    late leaf (depth 2)   {s_late.hex()}  hash {LR.tapleaf(s_late).hex()}")
print(f"    merkle root {tl_root.hex()}; scriptPubKey {LR.p2tr(tl_out).hex()}")
print(f"  LH-3 host-offered payment (internal key revocation_pubkey), L_h = {hh['L_h']:,}:")
print(f"    success leaf (depth 1) {s_succ.hex()}")
print(f"    timeout leaf (depth 2) {s_tout.hex()}")
print(f"    late leaf (depth 2)    {s_latep.hex()}")
print(f"    merkle root {of_root.hex()}; scriptPubKey {LR.p2tr(of_out).hex()}")
print(f"  LH-3 member's to_remote on the host's commitment (CN-D4 (b)): leaf {s_rem.hex()};"
      f" scriptPubKey {LR.p2tr(rem_out).hex()}")

# --- LH-4: record 24's solo upper bound with the shift (messages.md 7.2) ---
def lh_r24_upper(T, F, life, wd, D, s_host=None):
    old = T + F + life + wd + (LH_B - 1) + (D + 1) * LH_A + LH_M + 6
    if s_host is None:
        return old
    return T + F + life + wd + (D + 1) * LH_A + LH_DLATE + s_host + (LH_M - LH_MH) + 6


def lh_s_ok(s_host, smax=LH_SMAX):
    return lh_floor() <= s_host <= smax


T_, F_, LIFE_, WD_ = 250_000, 36, 4_320, 432
E_place = T_ + F_ + LIFE_ + WD_ + lh_dates(2)["placement"]          # the host's LH-1 placement, D = 2
assert lh_r24_upper(T_, F_, LIFE_, WD_, 2, 72) - lh_r24_upper(T_, F_, LIFE_, WD_, 2) == 206
assert lh_r24_upper(T_, F_, LIFE_, WD_, 2, 72) - E_place == 12 == LH_M - LH_MH + 6
assert E_place > lh_r24_upper(T_, F_, LIFE_, WD_, 2)                  # the old bound refuses it
assert [lh_s_ok(s) for s in (16, 17, 72, 144, 145)] == [False, True, True, True, False]
print(f"  LH-4 T = {T_:,}, F 36, lifetime 4,320, wind-down 432, D = 2, S_host 72: the host places E = {E_place:,};"
      f" old upper bound {lh_r24_upper(T_, F_, LIFE_, WD_, 2):,} (refuses it, reason 9); LH-1 bound"
      f" {lh_r24_upper(T_, F_, LIFE_, WD_, 2, 72):,} (slack 12, as today); S_host 16 and 145 refused, 17 to 144 accepted")

# --- LH-5: storage per update ---
LH_POINT, LH_PAY_ENTRY, LH_MAX_PAY, LH_UNREVOKED, LH_R = 33, 32 + 8 + 4, 4, 2, LH_DLATE // 12
assert LH_UNREVOKED * (LH_POINT + LH_MAX_PAY * LH_PAY_ENTRY) == 418
assert LH_R * (1 + LH_MAX_PAY) == 60

# --- LH-6: the late sweep's size, built ---
def lh_sweep(prev, vout, value, path, script, parity, internal_x, locktime, fee, payout_spk, sig=b"\x00" * 64):
    cb = bytes([0xc0 | parity]) + internal_x + b"".join(path)
    return {"version": 2, "ins": [(prev, vout, 0xFFFFFFFD, [sig, script, cb])],
            "outs": [(value - fee, payout_spk)], "locktime": locktime}


LH_PAYOUT = LR.bip86_script(lh_k("payout"))
prev_ = hashlib.sha256(b"lh1 host commitment").digest()
v_late = LR.vsize(lh_sweep(prev_, 0, 100_000, tl_paths[s_late], s_late, tl_par, LR.NUMS_X, hh["L"], 0, LH_PAYOUT))
v_delay_now = LR.vsize(lh_sweep(prev_, 0, 100_000, [LR.tapleaf(s_rev)], s_delay, 0, LR.NUMS_X, 0, 0, LH_PAYOUT))
v_delay_lh = LR.vsize(lh_sweep(prev_, 0, 100_000, tl_paths[s_delay], s_delay, tl_par, LR.NUMS_X, 0, 0, LH_PAYOUT))
v_rev_now = LR.vsize(lh_sweep(prev_, 0, 100_000, [LR.tapleaf(s_delay)], s_rev, 0, LR.NUMS_X, 0, 0, LH_PAYOUT,
                              sig=b"\x00" * 64))
v_rev_lh = LR.vsize(lh_sweep(prev_, 0, 100_000, tl_paths[s_rev], s_rev, tl_par, LR.NUMS_X, 0, 0, LH_PAYOUT))
assert v_late == 146, v_late
assert v_delay_lh == v_delay_now and v_rev_lh == v_rev_now + 8
print(f"  LH-5 backup per channel <= 2 x (33 + 4 x 44) = 418 bytes; member signatures per update <= R x 5 = 60 (R = 12)")
print(f"  LH-6 late sweep {v_late} vB (one input through the late leaf at depth 2, 39-byte leaf, one P2TR output);"
      f" the host's delay-leaf sweep {v_delay_lh} vB with or without the late leaf; the revoke-leaf spend"
      f" {v_rev_now} -> {v_rev_lh} vB (+8)")

# --- LH-7: a late ladder (exit.md LHR-4) and its last rung, signed with the test late key ---
def lh_ladder(V, v=v_late, R=LH_R, k=12, base=0):
    rungs = []
    for j in range(R):
        # every rung leaves the member 330 sat (fix round 1, rev374b L-1): below V = 660 the cap
        # V - 330 binds before V / 2, so no rung is dust and no rung pays more than the last
        fee = V - 330 if j == R - 1 else min(-(-10 * (2 ** j) * v // 1), V // 2, V - 330)
        rungs.append((base + j * k, fee))
    return rungs


lad = lh_ladder(100_000, base=hh["L"])
assert [f for _, f in lad] == [1_460, 2_920, 5_840, 11_680, 23_360, 46_720] + [50_000] * 5 + [99_670]
assert lad[0][0] == hh["L"] and lad[-1][0] == hh["L"] + 132 and lad[-1][0] < LH_E + LH_W - 1
lad15 = lh_ladder(15_000, base=hh["L"])
assert [f for _, f in lad15] == [1_460, 2_920, 5_840] + [7_500] * 8 + [14_670]
lad500 = lh_ladder(500, base=hh["L"])
assert [f for _, f in lad500] == [170] * 12                        # V = 500: every rung leaves 330
for V_ in range(345, 2_000):
    fs_ = [f for _, f in lh_ladder(V_)]
    assert all(V_ - f >= 330 for f in fs_) and fs_ == sorted(fs_), V_
lt_, fee_ = lad[-1]
tx_ = lh_sweep(prev_, 0, 100_000, tl_paths[s_late], s_late, tl_par, LR.NUMS_X, lt_, fee_, LH_PAYOUT)
late_sk = test_key("lh1 late_key")
sh_ = LR.sighash(tx_, [(100_000, LR.p2tr(tl_out))], 0, 0, leaf=LR.tapleaf(s_late))
sig_ = LR.schnorr_sign(sh_, late_sk, bytes(32))
assert LR.schnorr_verify(sh_, LR.xonly(LR.pub(late_sk)), sig_)
tx_["ins"][0] = (prev_, 0, 0xFFFFFFFD, [sig_, s_late, tx_["ins"][0][3][2]])
assert LR.vsize(tx_) == 146
print("  LH-7 the late ladder on V = 100,000 (lock times L + 12j): fees " + ", ".join(f"{f:,}" for _, f in lad)
      + "; on V = 15,000: " + ", ".join(f"{f:,}" for _, f in lad15))
print(f"  LH-7 its last rung (lock time {lt_:,}, fee {fee_:,}, 330 to the payout script), prevout"
      f" sha256('lh1 host commitment'):0, signed with the test late key, aux 32 zero bytes:")
print(f"    txid {LR.txid(tx_)[::-1].hex()}")
print(f"    {LR.tx_ser(tx_).hex()}")
print("  LH-7 on V = 500 (345 <= V < 660): every rung pays 170 and leaves 330; for every V from 345 to 1,999"
      " each rung leaves at least 330 and the fees never fall")

# --- LH-8: the member's penalty ladder on an LH-1 channel (channel.md 4.6, 10.3a; V-CH-7a-LH) ---
# The revoke leaf moves to depth 2, so the to_local penalty rung is 153 vB, not 145 (LH-6). The
# profile's rates are unchanged (10, 20, 50, 200 sat/vB); each rung's fee is rate x 153 and every
# half-value threshold is 2 x rate x 153 (fix round 1, rev374a M-2). Target 1 (key path) and
# target 2 (the second stage, its script unchanged) keep their sizes.
LH_PEN_RATES = (10, 20, 50, 200)
assert v_rev_now == 145 and v_rev_lh == 153
pen_fees = [r * v_rev_lh for r in LH_PEN_RATES]
pen_thresh = [2 * f for f in pen_fees[1:]]
assert pen_fees == [1_530, 3_060, 7_650, 30_600]
assert pen_thresh == [6_120, 15_300, 61_200]
assert [2 * r * v_rev_now for r in LH_PEN_RATES[1:]] == [5_800, 14_500, 58_000]    # today's channel.md 4.6
assert 330 + -(-1 * v_rev_lh // 10) == 346                                          # relay floor at 0.1 sat/vB
V0_LH = 297 + 32                                  # channel.md 11.2's V_0 with one more 32-byte path element
blob_lh = 12 + (43 + 4 * (4 + V0_LH)) + 8 * ((43 + 1 * (4 + 162)) + (43 + 4 * (4 + 162)))
assert blob_lh == 8_715 and 1_024 * -(-blob_lh // 1_024) == 9_216                 # state_blob_size unchanged


def lh_pen_ladder(V, v=v_rev_lh):
    """to_local penalty fees under 10.3a on an LH-1 channel: rung 0 never dropped (half the value, 330
    left, below twice its fee); a further rung dropped, with every rung above it, past half the value."""
    out = []
    for i, r in enumerate(LH_PEN_RATES):
        f = r * v
        if i == 0:
            out.append(min(f, V // 2, V - 330))
        elif f <= V // 2 and V - f >= 330:
            out.append(f)
        else:
            break
    return out


assert lh_pen_ladder(100_000) == [1_530, 3_060, 7_650, 30_600]
assert lh_pen_ladder(61_199) == [1_530, 3_060, 7_650] and lh_pen_ladder(61_200) == [1_530, 3_060, 7_650, 30_600]
assert lh_pen_ladder(6_119) == [1_530] and lh_pen_ladder(6_120) == [1_530, 3_060]
assert lh_pen_ladder(15_299) == [1_530, 3_060] and lh_pen_ladder(2_000) == [1_000]
print("  LH-8 the to_local penalty on an LH-1 channel (V-CH-7a-LH): 153 vB; rungs 1,530, 3,060, 7,650 and 30,600 sat"
      " at 10, 20, 50 and 200 sat/vB; the 20, 50 and 200 rungs kept from 6,120, 15,300 and 61,200 sat (today 5,800,"
      " 14,500, 58,000); relay floor 346; the most a rung takes 30,600; state_blob_size 9,216 (8,715 bytes), unchanged")

# --- LH-9: a late blob's own locator and key (watchtower.md 2.7; fix round 1, rev374b H-2) ---
# A state blob and a late blob for the same host commitment T never share a locator, a key or a
# (key, nonce) pair: the late blob's are tagged hashes of T in a domain of their own.
T_lh = prev_                                                      # the test host commitment's txid
st_loc, st_key = T_lh[:16], hashlib.sha256(T_lh).digest()         # watchtower.md 2.1
lt_loc = tagged_hash("gazpacho/late-locator", T_lh)[:16]
lt_key = tagged_hash("gazpacho/late-key", T_lh)
assert lt_loc != st_loc and lt_key != st_key and lt_key[:16] != lt_loc
LH_BACKUP_ROOT = hashlib.sha256(b"lh1 test backup_root").digest()
pt_key = tagged_hash("gazpacho/late-point", LH_BACKUP_ROOT + T_lh)
assert len({st_key, lt_key, pt_key}) == 3
LH_POINT_TEST = LR.ser(LR.pub(test_key("lh1 host per-commitment point")))
pt_ct = aead_chacha20_poly1305_encrypt(pt_key, bytes(12), LH_POINT_TEST, b"")
assert len(pt_ct) == 33 + 16 and aead_chacha20_poly1305_decrypt(pt_key, bytes(12), pt_ct, b"") == LH_POINT_TEST
sample_ = b"\x00" + (16).to_bytes(4, "big") + bytes(16)           # one kind-0 padding record
sample_ct = aead_chacha20_poly1305_encrypt(lt_key, bytes(12), sample_, b"")
same_as_state = aead_chacha20_poly1305_encrypt(st_key, bytes(12), sample_, b"")
assert sample_ct != same_as_state
print(f"  LH-9 T = sha256('lh1 host commitment') = {T_lh.hex()}")
print(f"    state blob (2.1): locator T[0..16] = {st_loc.hex()}; key SHA256(T) = {st_key.hex()}")
print(f"    late blob (2.7):  locator TH('gazpacho/late-locator', T)[0..16] = {lt_loc.hex()}")
print(f"                      key TH('gazpacho/late-key', T) = {lt_key.hex()}")
print(f"    a 21-byte kind-0 record under the late key, zero nonce: {sample_ct.hex()}")
print(f"    backup_root sha256('lh1 test backup_root'); point key TH('gazpacho/late-point', backup_root || T) ="
      f" {pt_key.hex()}")
print(f"    the test point {LH_POINT_TEST.hex()} encrypted (49 bytes): {pt_ct.hex()}")
# --- LH-10: when a late blob may be dropped (watchtower.md 2.7's drop rule; fix round 2, R1-H1) ---
# A spend at height h is buried at tip t when it has B confirmations: t - h + 1 >= B.
def lh_buried(h, tip, B=LH_B):
    return h is not None and tip - h + 1 >= B


def lh_late_blob_done(tip, revoked=False, x_spend=None, t_conf=None, claims=()):
    """True when a late blob of host commitment T may be deleted, left to expire or
    left unextended. x_spend: (height, is_T) of the channel output's spend, or None.
    t_conf: T's confirmation height, or None. claims: the spend height (or None) of
    every output of T the blob claims (to_local and each untrimmed offered payment)."""
    if revoked:                                                     # (r)
        return True
    if x_spend is not None and not x_spend[1] and lh_buried(x_spend[0], tip):
        return True                                                 # (i): not T, buried
    if t_conf is not None and lh_buried(t_conf, tip) and claims \
            and all(lh_buried(h, tip) for h in claims):
        return True                                                 # (ii)
    return False                                                    # T's own burial: never


def lh_tower_keeps(tip, retain_until, t_conf, claims):
    """A tower keeps a late blob until retain_until, and past it once T confirmed until (ii)."""
    if tip <= retain_until:
        return True
    return t_conf is not None and not all(lh_buried(h, tip) for h in claims)


E10 = 300_000
c10 = E10 - 100                                     # a late commitment in the band (after E - 145)
hh10 = lh_heights(E10)
assert c10 > E10 - LH_DLATE - 1 and hh10["L"] + 1 == E10   # the rungs open only at E
# R1-H1: T is the channel output's spend, buried at c + B; the blob is NOT done
assert not lh_late_blob_done(c10 + LH_B, x_spend=(c10, True), t_conf=c10, claims=(None, None))
assert not lh_late_blob_done(E10 - 60, x_spend=(c10, True), t_conf=c10, claims=(None, None))
# to_local taken by a rung at E, a payment output still unspent: not done
assert not lh_late_blob_done(E10 + 10, x_spend=(c10, True), t_conf=c10, claims=(E10, None))
# both claimed outputs spent by rungs at E and E + 1: done at B confirmations of the later, not at B - 1
assert not lh_late_blob_done(E10 + 1 + LH_B - 2, x_spend=(c10, True), t_conf=c10, claims=(E10, E10 + 1))
assert lh_late_blob_done(E10 + 1 + LH_B - 1, x_spend=(c10, True), t_conf=c10, claims=(E10, E10 + 1))
# a payout (or a cooperative close, or another host commitment T') buried B deep: done (i)
assert not lh_late_blob_done(E10 + 1 + LH_B - 2, x_spend=(E10 + 1, False))
assert lh_late_blob_done(E10 + 1 + LH_B - 1, x_spend=(E10 + 1, False))
# a punctual T (c = E - 300): its burial alone is not enough; its normal resolution buried is
cp = E10 - 300
assert not lh_late_blob_done(cp + 50, x_spend=(cp, True), t_conf=cp, claims=(None,))
assert lh_late_blob_done(cp + LH_W + LH_B, x_spend=(cp, True), t_conf=cp, claims=(cp + LH_W + 1,))
# revoked: done (the state blob answers T)
assert lh_late_blob_done(c10 - 500, revoked=True)
# the tower: retain_until at E + 10 falls before the rungs are buried; a confirmed T's blob is kept
assert lh_tower_keeps(E10 + 11, E10 + 10, c10, (None, None))
assert lh_tower_keeps(E10 + 11, E10 + 10, c10, (E10, None))
assert not lh_tower_keeps(E10 + 11, E10 + 10, None, ())             # T unconfirmed: retain_until rules
assert not lh_tower_keeps(E10 + 20, E10 + 10, c10, (E10, E10 + 1))
print(f"  LH-10 drop rule, B = {LH_B}: a band T confirmed at E - 100 = {c10}, buried at {c10 + LH_B}: not done"
      f" (rungs open at E = {E10}); the rungs at E and E + 1: done at {E10 + LH_B}, not at {E10 + LH_B - 1};"
      f" a payout at E + 1: done at {E10 + LH_B}; a punctual T at E - 300: done only once its sweep is buried;"
      f" a tower keeps a confirmed T's blob past retain_until E + 10 until both claims are buried")
print("== LH done")
