#!/usr/bin/env python3
"""The onion differential (Slice 2 gate B0-9, row 247): Gazpacho's BOLT 4
onion (core/onion) against Electrum's (tests/onion/electrum, vendored and
pinned by hash; see tests/onion/onion_ref.py). Built on tentative owner
decisions (2026-12-07); to be compared with the owner's final answers.

usage: onion_diff.py TOOL [--cases N] [--tlv N] [--seed S]

TOOL is the built tests/onion/onion_diff_tool. Every case is drawn from one
seeded generator; the seed is printed first, so a failure is replayed with
--seed. Without --seed a fresh one is drawn (the nightly run); ctest passes
a fixed one.

What is compared, byte for byte:

  vector    first, the reference alone must reproduce BOLT 4's vector
            (tests/onion/bolt04_vector.h): pins and stand-ins proved before
            anything is compared;
  onions    N random routes (1 to 20 hops, payload sizes across the BigSize
            boundaries, routes that fill the 1,300 bytes exactly, random
            odd TLV records, random associated data and session keys): the
            two builds must be equal; we build and Electrum peels every
            layer, Electrum builds and we peel every layer, and at every
            layer the final flag, the payload and the next packet agree;
  tamper    each built onion with one bit flipped (version, point, payload
            or HMAC), with other associated data, or with the wrong node
            key: both refuse, for the same reason;
  crafted   packets whose decrypted header an attacker chose (a valid
            HMAC): payload lengths 0, 1, a non-minimal BigSize, the largest
            that fits and one byte more, a next HMAC that is zero, zero but
            for its first or last byte, or random: both decide alike;
  payload   N random TLV hop payloads (valid, and broken in every way BOLT 1
            names): our reader accepts exactly what Electrum's reader plus
            BOLT 4's hop rules accept, with the same values; our writer's
            bytes equal Electrum's writer's.

Expected differences, asserted rather than skipped:
  - a hop payload of 0 or 1 byte (BOLT 4 has none): Electrum's builder
    builds it, Gazpacho refuses;
  - more than 20 hops: Electrum's builder builds them, Gazpacho refuses;
  - payloads over the 1,300 bytes: Electrum's builder builds a broken
    packet (the last hop is cut short and never sees itself final),
    Gazpacho refuses;
  - TLV types Electrum knows and Gazpacho does not (16, 66097 to 66100) are
    not generated: Gazpacho refuses the even ones as unknown, fail-closed.

Not compared: failure (error) onions. Gazpacho has none: the failure code
travels beside the message (spec/payment.md; gazpacho/onion.h "Not here").

Exit 0 when everything agrees, 1 on the first disagreement (with the case),
2 when the reference or the tool cannot run. Standard library only.
"""
import argparse
import io
import os
import random
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import onion_ref  # noqa: E402

LN, MSG = onion_ref.load()
HOPS_LEN = 1300
ONION_LEN = 1366
MAX_HOPS = 20
ELECTRUM_ONLY_TYPES = {16, 66097, 66098, 66099, 66100}

# gz_onion_err_t
E_ARG, E_VERSION, E_KEY, E_HMAC, E_PAYLOAD, E_ECDH = 1, 2, 3, 4, 5, 6


class Disagree(Exception):
    pass


def need(cond, what, **ctx):
    if not cond:
        detail = " ".join("%s=%s" % (k, (v.hex() if isinstance(v, (bytes, bytearray)) else v))
                          for k, v in ctx.items())
        raise Disagree(what + ((" | " + detail) if detail else ""))


# ---- the C side -------------------------------------------------------------------

class Tool:
    def __init__(self, path):
        self.p = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

    def ask(self, *fields):
        line = " ".join((f.hex() or "-") if isinstance(f, (bytes, bytearray)) else str(f) for f in fields)
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        out = self.p.stdout.readline()
        if not out:
            rc = self.p.wait()
            sys.stderr.write("onion_diff: the tool ended (status %s) on: %s\n" % (rc, line[:200]))
            sys.exit(1 if rc not in (2,) else 2)
        parts = out.split()
        if parts[0] == "ERR":
            return ("ERR", int(parts[1]))
        return ("OK",) + tuple(parts[1:])

    def build(self, session, ad, hops):
        f = [session, ad, len(hops)]
        for pub, pay in hops:
            f += [pub, pay]
        r = self.ask("B", *f)
        return r if r[0] == "ERR" else ("OK", bytes.fromhex(r[1]))

    def peel(self, key, ad, onion):
        r = self.ask("P", key, ad, onion)
        if r[0] == "ERR":
            return r
        unh = (lambda t: b"" if t == "-" else bytes.fromhex(t))
        return ("OK", r[1] == "1", unh(r[2]), unh(r[3]))

    def read(self, final, payload):
        r = self.ask("R", 1 if final else 0, payload)
        if r[0] == "ERR":
            return r
        return ("OK", dict(amt=int(r[1]), cltv=int(r[2]), has_scid=r[3] == "1", scid=int(r[4]),
                           has_pd=r[5] == "1", secret=bytes.fromhex(r[6]), total=int(r[7])))

    def write(self, p):
        r = self.ask("W", p["amt"], p["cltv"], int(p["has_scid"]), p["scid"], int(p["has_pd"]), p["secret"], p["total"])
        return r if r[0] == "ERR" else ("OK", b"" if r[1] == "-" else bytes.fromhex(r[1]))

    def close(self):
        self.p.stdin.close()
        rc = self.p.wait()
        if rc != 0:
            sys.stderr.write("onion_diff: the tool exited %d\n" % rc)
            sys.exit(1)


# ---- the reference ----------------------------------------------------------------

def bigsize(n):
    return MSG.write_bigsize_int(n)


def ref_build(session, ad, hops):
    """Electrum's packet; the payloads are given raw (Electrum's own tests do
    the same with BOLT 4's vector), so the TLV bytes are ours to choose."""
    data = []
    for _pub, pay in hops:
        h = LN.OnionHopsDataSingle()
        h._raw_bytes_payload = bigsize(len(pay)) + pay
        data.append(h)
    pkt = LN.new_onion_packet([pub for pub, _ in hops], session, data, associated_data=ad)
    return pkt.to_bytes()


def ref_peel(key, ad, onion):
    """("OK", final, parsed payload dict, next packet) or ("ERR", reason)."""
    try:
        pkt = LN.OnionPacket.from_bytes(onion)
    except LN.UnsupportedOnionPacketVersion:
        return ("ERR", "version")
    except LN.InvalidOnionPubkey:
        return ("ERR", "key")
    try:
        r = LN.process_onion_packet(pkt, ad, key)
    except LN.InvalidOnionMac:
        return ("ERR", "hmac")
    except LN.InvalidOnionPubkey:
        return ("ERR", "key")
    except Exception as e:   # the hop payload: legacy, length 1, bad TLV, EOF
        return ("ERR", "payload:" + type(e).__name__)
    return ("OK", r.are_we_final, r.hop_data.payload, r.next_packet.to_bytes())


def ref_tlv(payload):
    try:
        return MSG.OnionWireSerializer.read_tlv_stream(fd=io.BytesIO(payload), tlv_stream_name="payload")
    except Exception as e:
        return e


def hop_rules(d, final):
    """BOLT 4's rules for a hop's payload on top of BOLT 1's (which Electrum's
    reader applies): amt_to_forward and outgoing_cltv_value present; an
    intermediate hop has short_channel_id and no payment_data; the final
    hop has no short_channel_id. Electrum applies these in its channel code,
    not in the reader, so they are written out here, as gazpacho/onion.h
    states them."""
    if "amt_to_forward" not in d or "outgoing_cltv_value" not in d:
        return False
    if not final and ("short_channel_id" not in d or "payment_data" in d):
        return False
    if final and "short_channel_id" in d:
        return False
    return True


def ref_values(d):
    out = dict(amt=d["amt_to_forward"]["amt_to_forward"], cltv=d["outgoing_cltv_value"]["outgoing_cltv_value"],
               has_scid="short_channel_id" in d, scid=0, has_pd="payment_data" in d, secret=bytes(32), total=0)
    if out["has_scid"]:
        out["scid"] = int.from_bytes(d["short_channel_id"]["short_channel_id"], "big")
    if out["has_pd"]:
        out["secret"] = bytes(d["payment_data"]["payment_secret"])
        out["total"] = d["payment_data"]["total_msat"]
    return out


def ref_write(p):
    kw = {"amt_to_forward": {"amt_to_forward": p["amt"]},
          "outgoing_cltv_value": {"outgoing_cltv_value": p["cltv"]}}
    if p["has_scid"]:
        kw["short_channel_id"] = {"short_channel_id": p["scid"].to_bytes(8, "big")}
    if p["has_pd"]:
        kw["payment_data"] = {"payment_secret": p["secret"], "total_msat": p["total"]}
    fd = io.BytesIO()
    MSG.OnionWireSerializer.write_tlv_stream(fd=fd, tlv_stream_name="payload", **kw)
    return fd.getvalue()


# ---- the vector ---------------------------------------------------------------------

def load_vector():
    text = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "bolt04_vector.h"), encoding="utf-8").read()
    v = {}
    for m in re.finditer(r"static const char (V_\w+)\[\] =((?:\s*\"[0-9a-f]*\")+);", text):
        v[m.group(1)] = bytes.fromhex("".join(re.findall(r"\"([0-9a-f]*)\"", m.group(2))))
    return v


def check_vector():
    v = load_vector()
    hops, i = [], 0
    while "V_HOP%d_PUBKEY" % i in v:
        raw = v["V_HOP%d_PAYLOAD" % i]           # with its BigSize length
        fd = io.BytesIO(raw)
        n = MSG.read_bigsize_int(fd)
        if len(raw) != fd.tell() + n:
            onion_ref.fail("the vector's payload %d does not match its length" % i)
        hops.append((v["V_HOP%d_PUBKEY" % i], raw[fd.tell():]))
        i += 1
    if i != 5 or "V_ONION" not in v:
        onion_ref.fail("bolt04_vector.h no longer has the five hops and the onion")
    got = ref_build(v["V_SESSION_KEY"], v["V_ASSOCIATED_DATA"], hops)
    if got != v["V_ONION"]:
        onion_ref.fail("the reference does not reproduce BOLT 4's vector: refusing to compare")
    pkt = got
    for i in range(5):
        r = ref_peel(v["V_HOP%d_KEY" % i], v["V_ASSOCIATED_DATA"], pkt)
        if r[0] != "OK" or r[1] != (i == 4):
            onion_ref.fail("the reference cannot peel BOLT 4's vector at hop %d" % i)
        pkt = r[3]
    print("vector: the reference reproduces BOLT 4's onion and peels its 5 hops")


# ---- generation ---------------------------------------------------------------------

def rand_key(rng):
    while True:
        k = rng.randbytes(32)
        if 0 < int.from_bytes(k, "big") < onion_ref.N:
            return k


def pub_of(key):
    return onion_ref.ECPrivkey(key).get_public_key_bytes()


def tu(v):
    b = v.to_bytes(8, "big").lstrip(b"\0")
    return b


def rec(t, val):
    return bigsize(t) + bigsize(len(val)) + val


def odd_type(rng):
    while True:
        t = rng.choice([rng.randrange(9, 253, 2), rng.randrange(253, 0x10000) | 1,
                        rng.randrange(0x10000, 1 << 32) | 1, rng.randrange(1 << 32, 1 << 64) | 1])
        if t not in ELECTRUM_ONLY_TYPES:
            return t


def edge_int(rng, bits):
    top = (1 << bits) - 1
    return rng.choice([0, 1, 0xff, 0x100, 0xffff, 0x10000, top, top >> 1, rng.randrange(top + 1),
                       rng.randrange(1 << rng.randrange(1, bits + 1))])


def hop_body(rng, final, small):
    v64 = (lambda: 1) if small else (lambda: edge_int(rng, 64))
    v32 = (lambda: 1) if small else (lambda: edge_int(rng, 32))
    body = rec(2, tu(v64())) + rec(4, tu(v32()))
    if final:
        if not small and rng.random() < 0.8:
            body += rec(8, rng.randbytes(32) + tu(v64()))
    else:
        body += rec(6, rng.randbytes(8))
    return body


def padding(rng, room):
    """Odd records (unknown to both, so skipped by both) of exactly `room`
    bytes, or None. Small types first (BOLT 1's order), then at most one
    record with a 3-, 5- or 9-byte type; values with 1- and 3-byte lengths."""
    if room == 0:
        return b""
    tail = b""
    if room > 24 and rng.random() < 0.5:
        t = odd_type(rng)
        if t >= 253:
            tail = rec(t, rng.randbytes(rng.randrange(0, 10)))
            if room - len(tail) == 1:
                tail = b""
    left = room - len(tail)
    out, t = [], rng.randrange(9, 60, 2)
    while left > 0:
        if left == 1 or t > 251:
            return None
        if left >= 257 and rng.random() < 0.4:
            chunk = rng.randrange(257, min(left, 700) + 1)           # a 3-byte length (253 or more)
        else:
            chunk = rng.randrange(2, min(left, 202) + 1)             # a 1-byte length
        if left - chunk == 1:
            chunk = chunk - 1 if chunk > 2 else chunk + 1
        if chunk > left or (chunk - 4 < 253 and chunk > 202):
            chunk = min(left, 202)
            if left - chunk == 1:
                chunk -= 1
        vlen = chunk - 2 if chunk <= 202 else chunk - 4
        out.append(rec(t, rng.randbytes(vlen)))
        left -= chunk
        t += 2 * rng.randrange(1, 4)
    pad = b"".join(out) + tail
    return pad if len(pad) == room else None


def hop_payload(rng, final, size):
    """A valid hop payload with BOLT 4's records for its place in the route,
    padded with odd records to exactly `size` bytes (when even the smallest
    values leave no room, as small as it can be)."""
    for attempt in range(64):
        body = hop_body(rng, final, attempt >= 32)
        if len(body) > size:
            continue
        pad = padding(rng, size - len(body))
        if pad is not None:
            return body + pad
    return hop_body(rng, final, True)


def shift(pay):
    return len(bigsize(len(pay))) + len(pay) + 32


def route(rng):
    """(session, ad, hops, node keys)."""
    n = rng.choice([1, 2, 3, 4, 5, rng.randrange(1, MAX_HOPS + 1), MAX_HOPS, rng.randrange(10, MAX_HOPS + 1)])
    budget = HOPS_LEN
    keys = [rand_key(rng) for _ in range(n)]
    style = rng.choice(["small", "mixed", "fill", "boundary"])
    pays = []
    for i in range(n):
        final = i == n - 1
        left_hops = n - i - 1
        cap = budget - 32 - 3 - left_hops * (32 + 1 + 40)   # leave the others room for a small payload
        if style == "small" or cap < 60:
            size = rng.randrange(19, 60)
        elif style == "boundary":
            size = rng.choice([0xfb, 0xfc, 0xfd, 0xfe, rng.randrange(19, 60)])
        else:
            size = rng.randrange(19, max(20, min(cap, 1300)))
        if style == "fill" and final:
            size = budget - 32 - (1 if budget - 33 < 0xfd else 3)   # fill the 1,300 bytes exactly
        size = max(19, min(size, cap if cap >= 19 else 19))
        pay = hop_payload(rng, final, size)
        budget -= shift(pay)
        pays.append(pay)
    if budget < 0:
        return route(rng)
    ad = rng.choice([rng.randbytes(32), b"", rng.randbytes(rng.randrange(1, 80))])
    return rand_key(rng), ad, [(pub_of(k), p) for k, p in zip(keys, pays)], keys


# ---- the checks -----------------------------------------------------------------------

def peel_both(tool, keys, ad, onion, pays, tag):
    """Peel `onion` layer by layer with both; every layer must agree."""
    ours = ref = onion
    for i, key in enumerate(keys):
        o = tool.peel(key, ad, ours)
        r = ref_peel(key, ad, ref)
        need(o[0] == "OK", "%s: we refuse layer %d" % (tag, i), err=o[1] if o[0] == "ERR" else "")
        need(r[0] == "OK", "%s: Electrum refuses layer %d" % (tag, i), err=r[1] if r[0] == "ERR" else "")
        final = i == len(keys) - 1
        need(o[1] == final and r[1] == final, "%s: final flag at layer %d" % (tag, i), ours=o[1], electrum=r[1])
        need(o[2] == pays[i], "%s: our payload at layer %d is not what was built" % (tag, i), got=o[2], want=pays[i])
        need(ref_tlv(o[2]) == r[2], "%s: payload at layer %d parses differently" % (tag, i))
        if not final:
            need(o[3] == r[3], "%s: next packet after layer %d" % (tag, i), ours=o[3], electrum=r[3])
            # cross: each one's next packet peeled by the other at the next layer
            ours, ref = r[3], o[3]


def classify_ref(r):
    if r[0] == "OK":
        return "ok"
    return "payload" if r[1].startswith("payload") else r[1]


OURS_CLASS = {E_VERSION: "version", E_KEY: "key", E_HMAC: "hmac", E_PAYLOAD: "payload"}


def classify_ours(o):
    return "ok" if o[0] == "OK" else OURS_CLASS.get(o[1], "err%d" % o[1])


def check_tamper(tool, rng, onion, key, ad, n):
    trials = []
    # a random byte of each field, and each field's first and last bytes (a check cut one byte short)
    places = []
    for where, lo, hi in (("version", 0, 1), ("point", 1, 34), ("payload", 34, 34 + HOPS_LEN),
                          ("hmac", 34 + HOPS_LEN, ONION_LEN)):
        places += [(where, rng.randrange(lo, hi)), (where + " first", lo), (where + " last", hi - 1)]
    for where, pos in places:
        b = bytearray(onion)
        b[pos] ^= 1 << rng.randrange(8)
        trials.append((where, bytes(b), ad, key))
    other_ad = bytearray(ad + b"\x01") if not ad or rng.random() < 0.5 else bytearray(ad)
    if ad and len(other_ad) == len(ad):
        other_ad[rng.randrange(len(ad))] ^= 1 << rng.randrange(8)
    trials.append(("ad", onion, bytes(other_ad), key))
    trials.append(("node key", onion, ad, rand_key(rng)))
    for where, pkt, a, k in trials:
        o, r = classify_ours(tool.peel(k, a, pkt)), classify_ref(ref_peel(k, a, pkt))
        need(o != "ok" and r != "ok", "tamper %s: accepted" % where, ours=o, electrum=r, hops=n)
        need(o == r, "tamper %s: refused for different reasons" % where, ours=o, electrum=r, hops=n)


def craft(rng, node_pub, plain, ad):
    """An onion for node_pub whose decrypted hop_payloads begin with `plain`
    (the rest random), with a valid HMAC: what any sender can make."""
    sess = rand_key(rng)
    ss = onion_ref.get_ecdh(sess, node_pub)
    stream = LN.generate_cipher_stream(LN.get_bolt04_onion_key(b"rho", ss), 2 * HOPS_LEN)
    clear = (plain + rng.randbytes(HOPS_LEN))[:HOPS_LEN]
    hops = onion_ref.xor_bytes(clear, stream[:HOPS_LEN])
    mac = onion_ref.hmac_oneshot(LN.get_bolt04_onion_key(b"mu", ss), hops + ad, onion_ref.hashlib.sha256)
    return bytes([0]) + pub_of(sess) + hops + mac


def check_crafted(tool, rng):
    key = rand_key(rng)
    pub = pub_of(key)
    ad = rng.randbytes(32)
    small = rec(2, b"\x01") + rec(4, b"\x01")          # a final hop's minimum
    fwd = small + rec(6, rng.randbytes(8))
    zero = bytes(32)
    big_n = HOPS_LEN - 3 - 32                             # the largest payload that fits (1,265 bytes)
    big = small + rec(rng.choice([11, 13, 101]), bytes(big_n - len(small) - 4))
    assert len(big) == big_n
    cases = [
        ("length 0", b"\x00" + zero, "payload", "payload"),
        ("length 1", b"\x01\x00" + zero, "payload", "payload"),
        ("non-minimal length", b"\xfd\x00" + bytes([len(small)]) + small + zero, "payload", "payload"),
        ("final, zero next HMAC", bigsize(len(small)) + small + zero, "final", "final"),
        # a next HMAC zero but for its last byte, or its first: not final (a check cut one byte short)
        ("forward, next HMAC 0...01", bigsize(len(fwd)) + fwd + bytes(31) + b"\x01", "forward", "forward"),
        ("forward, next HMAC 10...0", bigsize(len(fwd)) + fwd + b"\x01" + bytes(31), "forward", "forward"),
        ("forward, random next HMAC", bigsize(len(fwd)) + fwd + rng.randbytes(32), "forward", "forward"),
        ("largest payload", bigsize(big_n) + big + zero, "final", "final"),
        # one byte more than fits: its HMAC would reach into the padding. Both refuse (Electrum when the
        # next packet comes out one byte short).
        ("one byte past the end", bigsize(big_n + 1) + big[:-1259] + rec(big[6], bytes(1256)) + zero, "payload",
         "payload"),
    ]
    for name, plain, want_ours, want_ref in cases:
        pkt = craft(rng, pub, plain, ad)
        o, r = tool.peel(key, ad, pkt), ref_peel(key, ad, pkt)
        oc = classify_ours(o) if o[0] == "ERR" else ("final" if o[1] else "forward")
        rc = classify_ref(r) if r[0] == "ERR" else ("final" if r[1] else "forward")
        need(oc == want_ours, "crafted %s: we decide %s" % (name, oc), want=want_ours)
        need(rc in (want_ref if isinstance(want_ref, tuple) else (want_ref,)), "crafted %s: Electrum decides %s (the reference changed?)" % (name, rc), want=want_ref)
        if o[0] == "OK" and r[0] == "OK":
            need(ref_tlv(o[2]) == r[2], "crafted %s: payload parses differently" % name)
            if not o[1]:
                need(o[3] == r[3], "crafted %s: next packet" % name)


def check_onion(tool, rng, idx):
    session, ad, hops, keys = route(rng)
    pays = [p for _, p in hops]
    ours = tool.build(session, ad, hops)
    ref = ref_build(session, ad, hops)
    need(ours[0] == "OK", "case %d: we refuse to build %d hops" % (idx, len(hops)), err=ours[1] if ours[0] == "ERR" else "",
         sizes=[len(p) for p in pays])
    need(ours[1] == ref, "case %d: the builds differ (%d hops)" % (idx, len(hops)), ours=ours[1], electrum=ref,
         session=session, ad=ad)
    peel_both(tool, keys, ad, ours[1], pays, "case %d we build, both peel" % idx)
    peel_both(tool, keys, ad, ref, pays, "case %d Electrum builds, both peel" % idx)
    check_tamper(tool, rng, ours[1], keys[0], ad, len(hops))
    return len(hops)


def check_limits(tool, rng):
    # a hop payload of 0 or 1 byte: BOLT 4 has no such payload (0 was the legacy form, 1 is reserved).
    # Electrum's builder builds it; we refuse.
    key = rand_key(rng)
    for short in (b"", b"\x02"):
        o = tool.build(rand_key(rng), rng.randbytes(32), [(pub_of(key), short)])
        need(o[0] == "ERR" and o[1] == E_ARG, "limits: a %d-byte payload built" % len(short), ours=o)
    # 21 small hops fit the 1,300 bytes: Electrum's builder builds them, we refuse (the hop limit)
    keys = [rand_key(rng) for _ in range(MAX_HOPS + 1)]
    hops = [(pub_of(k), rec(2, b"\x01") + rec(4, b"\x01") + (rec(6, bytes(8)) if i < MAX_HOPS else b""))
            for i, k in enumerate(keys)]
    session, ad = rand_key(rng), rng.randbytes(32)
    need(tool.build(session, ad, hops)[0] == "ERR", "21 hops: we build them")
    ref_build(session, ad, hops)   # Electrum does: the difference is ours, fail-closed
    # 20 hops that are 1 byte too long for the 1,300: both refuse
    per = (HOPS_LEN - 32 * MAX_HOPS) // MAX_HOPS            # 33 bytes a hop, with its length byte
    hops = [(pub_of(k), hop_payload(rng, i == MAX_HOPS - 1, per - 1)) for i, k in enumerate(keys[:MAX_HOPS])]
    used = sum(shift(p) for _, p in hops)
    need(used == HOPS_LEN, "limits: the exact-fit route is %d bytes" % used)
    o = tool.build(session, ad, hops)
    need(o[0] == "OK" and o[1] == ref_build(session, ad, hops), "limits: the exact 1,300-byte route")
    peel_both(tool, keys[:MAX_HOPS], ad, o[1], [p for _, p in hops], "limits exact fit")
    hops[-1] = (hops[-1][0], hop_payload(rng, True, per))
    need(sum(shift(p) for _, p in hops) == HOPS_LEN + 1, "limits: the over-full route is not 1,301 bytes")
    o = tool.build(session, ad, hops)
    need(o[0] == "ERR" and o[1] == E_ARG, "limits: 1 byte over 1,300: we build it", ours=o)
    # Electrum's builder does not check the size: it builds a packet whose last hop is cut short, so the
    # final hop does not find itself final. The difference is a check of ours, fail-closed.
    pkt = ref_build(session, ad, hops)
    for i, k in enumerate(keys[:MAX_HOPS]):
        r = ref_peel(k, ad, pkt)
        if r[0] != "OK" or i == MAX_HOPS - 1:
            break
        pkt = r[3]
    need(r[0] != "OK" or not r[1], "limits: Electrum's over-full packet reaches its final hop intact (the reference changed?)")


# ---- the payload ----------------------------------------------------------------------

def get(recs, t):
    return next((v for k, v in recs if k == t), None)


def put(recs, t, v):
    """Record t's value set to v, in its place: a fault must not be masked
    by records out of order."""
    for r in recs:
        if r[0] == t:
            r[1] = v
            return
    recs.append([t, v])
    recs.sort(key=lambda r: r[0])


def nonmin(rng, v):
    """v in a BigSize form longer than the minimal one."""
    forms = [(b"\xfd", 2, 0xffff), (b"\xfe", 4, 0xffffffff), (b"\xff", 8, (1 << 64) - 1)]
    need_len = len(bigsize(v))
    longer = [f for f in forms if 1 + f[1] > need_len and v <= f[2]]
    tag, n, _ = rng.choice(longer)
    return tag + v.to_bytes(n, "big")


def rand_tlv(rng):
    """A TLV stream, valid or broken in one of BOLT 1's ways."""
    recs = []
    if rng.random() < 0.65:   # BOLT 4's records, some odd ones, sometimes a record too many or too few
        recs = [[2, tu(edge_int(rng, 64))], [4, tu(edge_int(rng, 32))]]
        if rng.random() < 0.1:
            del recs[rng.randrange(2)]
        shape = rng.random()
        if shape < 0.45 or shape > 0.9 and rng.random() < 0.5:     # a forward hop's
            recs.append([6, rng.randbytes(8)])
        if 0.45 <= shape < 0.8 or shape > 0.9 and rng.random() < 0.5:   # a final hop's, with payment_data
            recs.append([8, rng.randbytes(32) + tu(edge_int(rng, 64))])
        for _ in range(rng.choice([0, 0, 1, 2, 3])):
            recs.append([odd_type(rng), rng.randbytes(rng.choice([0, 1, 8, rng.randrange(300)]))])
        types = set()
        recs = [r for r in recs if not (r[0] in types or types.add(r[0]))]
    else:
        t = 0
        for _ in range(rng.randrange(0, 7)):
            t = rng.choice([2, 4, 6, 8, 0, 1, 3, 5, 7, 9, 10, 12, 14, 254, 255, 256, 257, 0x10001, 1 << 33,
                            t, t + 1, t + 2, rng.randrange(1 << 16)])
            if t in ELECTRUM_ONLY_TYPES:
                continue
            if t == 2:
                v = tu(edge_int(rng, 64))
            elif t == 4:
                v = tu(edge_int(rng, 32))
            elif t == 6:
                v = rng.randbytes(8)
            elif t == 8:
                v = rng.randbytes(32) + tu(edge_int(rng, 64))
            else:
                v = rng.randbytes(rng.choice([0, 1, 5, rng.randrange(300)]))
            recs.append([t, v])
    if rng.random() < 0.85:
        recs.sort(key=lambda r: r[0])
    # a fault, sometimes
    fault = rng.choice([None] * 12 + ["dup", "swap", "tu-zero", "tu-long", "len-short", "len-long", "type-nonmin",
                                     "len-nonmin", "truncate", "scid-len", "pd-short", "garbage"])
    if fault == "dup" and recs:
        recs.insert(rng.randrange(len(recs)), list(rng.choice(recs)))
    elif fault == "swap" and len(recs) > 1:
        i = rng.randrange(len(recs) - 1)
        recs[i], recs[i + 1] = recs[i + 1], recs[i]
    elif fault == "tu-zero":
        t = rng.choice([2, 4])
        put(recs, t, b"\x00" + (get(recs, t) or b"\x01"))
    elif fault == "tu-long":   # one byte longer than a tu64 or tu32 holds
        t = rng.choice([2, 4])
        put(recs, t, b"\x01" + bytes(8 if t == 2 else 4))
    elif fault == "scid-len":
        put(recs, 6, rng.randbytes(rng.choice([0, 7, 9])))
    elif fault == "pd-short":
        put(recs, 8, rng.randbytes(rng.randrange(32)))
    out = b"".join(rec(t, v) for t, v in recs)
    if fault in ("len-short", "len-long") and recs:
        t, v = recs[-1]
        bad = len(v) + (1 if fault == "len-long" else -1)
        if bad >= 0:
            out = b"".join(rec(a, b) for a, b in recs[:-1]) + bigsize(t) + bigsize(bad) + v
    elif fault == "type-nonmin":   # a type in a longer BigSize than it needs, at each form's edge, in order
        last = max([t for t, _ in recs], default=-1)
        big = [v for v in (0xfd, 0xffff, 0x10001, 0xffffffff) if v > last]
        if big and (rng.random() < 0.7 or not recs or recs[0][0] <= 1):
            out = out + nonmin(rng, rng.choice(big)) + b"\x01\x01"
        else:
            out = nonmin(rng, 1) + b"\x01\x01" + out
    elif fault == "len-nonmin":
        v = rng.choice([1, 0xfc, 0xfd])
        out = b"\x01" + nonmin(rng, v) + bytes(v) + out
    elif fault == "truncate" and out:
        out = out[:rng.randrange(len(out))]
    elif fault == "garbage":
        out = rng.randbytes(rng.randrange(1, 40))
    return out


def read_alike(tool, p, tag):
    """Our reader and Electrum's plus BOLT 4's hop rules decide P alike, as
    final and as forward, with the same values; (accepted, refused)."""
    accepted = refused = 0
    d = ref_tlv(p)
    for final in (False, True):
        want = not isinstance(d, Exception) and hop_rules(d, final)
        o = tool.read(final, p)
        need((o[0] == "OK") == want, "payload %s (final=%d): we %s, Electrum and BOLT 4 %s" %
             (tag, final, "accept" if o[0] == "OK" else "refuse", "accept" if want else "refuse"),
             payload=p, electrum=(type(d).__name__ if isinstance(d, Exception) else sorted(d)))
        refused += not want
        if want:
            accepted += 1
            need(o[1] == ref_values(d), "payload %s: values differ" % tag, payload=p)
    return accepted, refused


def padded(head, total):
    """HEAD and one odd record (type 9 or past HEAD's last type) making
    TOTAL bytes in all."""
    for n in range(total, -1, -1):
        p = head + rec(1001, bytes(range(256)) * (n // 256) + bytes(range(n % 256)))
        if len(p) == total:
            return p
    raise AssertionError("no padding makes %d bytes" % total)


# Streams the generator drew that once ended the run, read alike every run
# with no draw from the generator (so every seed replays as before).
#   7565116139036892643: the deep checks of 2026-12-20 (--cases 3000 --tlv
#   100000) drew a stream past the 1,300 bytes of a hop's room, and the tool
#   died ("bad hex length") before the reader saw it: the tool's buffer was
#   a hop's, not a request line's.
REGRESSION_STREAMS = {
    7565116139036892643: bytes.fromhex(
        "01fe000000fd000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000007f22bed035e7fbb690bbf979ca865a993af5971c76f45f0e36b56f224"
        "8c734be81de310645c115d348d645c90f0ad6bd9df66ff99ac703d5a063edd811daca6809f122bcc627ce6ca96bf8e4f"
        "534238e34afc6c395e76969487f714643bf1c9f550353462e95088937877c333f92ef0785161402043d6afd3604d190b"
        "f9f9c1d1e59f2528b6ece8a798f326d646756e5fcbf70ad1292b370944bd8501411f83c3f9173c67bf43d2abe7d3ff63"
        "2fc7959812ee7bee8c43a2cf144a882db157100b7359613d8d6e0cc5bd20892dea8f4d46b7a361164dba8fc0cada5515"
        "c8cb8df0afd838e2aecd826e384ef4042b9ce3ba0bc0de0efd0116a03922ad44703b880339303efcd59aac6028f93dd2"
        "45116a63e4293e9ddfc17185a2dc78286b3ee1825dfde206b7453ead38be1533117e2253e46d050b0c74ba076e4dada0"
        "a42605382dd1d0de0a605d80e65fe7bba66e562311df84ec0f085b378c9d75efac80f7733e8955972a19a4983969738e"
        "133c01a38503c26735e4578d607b46c3131433c1582efc93d10ced30c022db8f31a8a6a7eaeec2e93f4ae75b63de3a35"
        "4590487e9c9516c4e1294990eb75b58a8a1bd9de7b6c443300c1861d992bd47b4f616ccc1a3982ea702421581fdd1560"
        "70f708ff5d883d264add8c9966a08fb6219b26752258b91fcd3e1081e2a0f9f938ec137bfb185516969a716fa784d433"
        "122be53bcda04af58f2f8ad20bc0f6b118fdb90d00fe00010001e4582546e697e29f567f428c40d4e0db3258f500eb2f"
        "371a45d71645700dde1eef3587199c33503e069e1ab9e864efcaef50171cbbe700c7ee90d96087357a2c22bed170ff45"
        "ec695e366b92812a985181386b7cd0c4de2b8a6a3bf957ce3c1de05004759e9205325e77899ced560004dbc502c3f7fd"
        "4a21f8944c6877e89c1a71c599b54a574f5cb07019c33c5972574d1e6320932fe09b8cf815005fdab2944cdb199ed068"
        "ef2026036de7c5f9af19baeca5e5d20af9f173cf2733fe3d52ab53370de49bdfb1c603b81b7254bf13709d87b6a08b70"
        "245bcfd6a9f6d858217919f82a33c903d89e262387eb96142caa58a8bce6753e8c076b56c7556c703eea99416ba63980"
        "6a16ded4f41941e1c66d015370a21436e3d1c84119c887d98c8bf3b00daee61a2c44111c8f9f3fcf2f2b1c0a240c73ee"
        "a6a0ed0fd909598ca1963c6c0a1c0fbb70ede15a56ee46e10ada8ab936f87db812592492b94dab02d8df36281c85ee9e"
        "394763c511fbdcd8abb2fe0cf4dac1c17d80a209d6fa9714b90082d81eaefa8bb8be8110556bd7c363ab05fbf7f44aca"
        "f4df75f3d0813949448355b6686eeabddc15603c4584a04f558170a56651242651d9a10c3b89b094480cde1670e3096d"
        "14d5d7e84d357e32226feea7a66030171b9d7e16dfb5a32bbbe6f7bbbbbf0873f772c5dbf0e1809273b32d10fc09e9a8"
        "2d5afa8746dc68d0cf2f3c291e578da978b85eed6655093c830eb06aadfe9d65aa69f745705f14acc8142f610f3516a2"
        "9d4c939fd115907b00ea5f08e570e5e8b1694e7a17fb1334598de457ba377ee8fc5ad64d1231e09a0c66f131138fb7ed"
        "f7fc8476ff582519a8bd145ecf6b09f1a94f17fdf5757d450f2003a40c408dd171220c6b9bab17d36f3c18411ce36eda"
        "41648626abba8b9499d512a0db220209d9a480c932a9a57de2"
    ),   # 1,465 bytes: a non-minimal length (len-nonmin) before the records
}


def check_long_streams(tool):
    """TLV streams around and past the 1,300 bytes of a hop's room (a peel
    never hands the reader more, but the reader takes any length): valid
    forward and final ones, one cut a byte short, and the regression streams."""
    fwd = rec(2, tu(1000)) + rec(4, tu(500000)) + rec(6, bytes(range(8)))
    fin = rec(2, tu(1000)) + rec(4, tu(500000)) + rec(8, bytes(32) + tu(1000))
    n = 0
    for total in (HOPS_LEN - 1, HOPS_LEN, HOPS_LEN + 1, 1370, 4096, 20000):
        for head in (fwd, fin):
            p = padded(head, total)
            need(len(p) == total, "long streams: %d bytes made, %d wanted" % (len(p), total))
            read_alike(tool, p, "long %d" % total)
            read_alike(tool, p[:-1], "long %d cut short" % total)
            n += 2
    for seed, p in sorted(REGRESSION_STREAMS.items()):
        read_alike(tool, p, "of seed %d" % seed)
        n += 1
    return n


def check_payload(tool, rng, n):
    accepted = refused = 0
    for i in range(n):
        a, r = read_alike(tool, rand_tlv(rng), str(i))
        accepted += a
        refused += r
    for i in range(n):
        final = rng.random() < 0.5
        v = dict(amt=edge_int(rng, 64), cltv=edge_int(rng, 32), has_scid=not final, scid=edge_int(rng, 64),
                 has_pd=final and rng.random() < 0.8, secret=rng.randbytes(32), total=edge_int(rng, 64))
        if not v["has_scid"]:
            v["scid"] = 0
        if not v["has_pd"]:
            v["secret"], v["total"] = bytes(32), 0
        o = tool.write(v)
        need(o[0] == "OK" and o[1] == ref_write(v), "write %d: bytes differ" % i, ours=o[1] if o[0] == "OK" else o,
             electrum=ref_write(v))
        back = tool.read(final, o[1])
        need(back[0] == "OK" and back[1] == v, "write %d: our reader does not read our writer back" % i)
    both = dict(amt=1, cltv=1, has_scid=True, scid=1, has_pd=True, secret=bytes(32), total=1)
    need(tool.write(both)[0] == "ERR", "write: short_channel_id and payment_data together accepted")
    need(accepted >= n // 8 and refused >= n // 4, "payload: the generator is lopsided (%d accepted, %d refused)" %
         (accepted, refused))
    return accepted, refused


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("tool")
    ap.add_argument("--cases", type=int, default=24)
    ap.add_argument("--tlv", type=int, default=2000)
    ap.add_argument("--seed", type=int)
    a = ap.parse_args()
    seed = a.seed if a.seed is not None else int.from_bytes(os.urandom(8), "big")
    print("seed %d (replay: --seed %d --cases %d --tlv %d)" % (seed, seed, a.cases, a.tlv), flush=True)
    rng = random.Random(seed)
    check_vector()
    tool = Tool(a.tool)
    try:
        hops = [check_onion(tool, rng, i) for i in range(a.cases)]
        print("onions: %d routes (%d to %d hops, %d layers) built equal and peeled alike both ways; tampering refused alike"
              % (len(hops), min(hops or [0]), max(hops or [0]), sum(hops)))
        for _ in range(max(1, a.cases // 8)):
            check_crafted(tool, rng)
        print("crafted: lengths 0, 1, non-minimal, largest, past the end; final and forward decided alike")
        check_limits(tool, rng)
        print("limits: 0- and 1-byte payloads refused; 21 hops refused (Electrum builds them); the exact 1,300 bytes built alike; 1 byte over refused "
              "(Electrum builds a broken packet)")
        n_long = check_long_streams(tool)
        print("long streams: %d TLV streams of 1,299 to 20,000 bytes (and the regression streams) read alike"
              % n_long)
        acc, ref = check_payload(tool, rng, a.tlv)
        print("payload: %d TLV streams read alike as final and as forward (%d accepted, %d refused), %d writes "
              "byte-equal" % (a.tlv, acc, ref, a.tlv))
    except Disagree as e:
        print("DISAGREE (seed %d): %s" % (seed, e))
        tool.close()
        return 1
    tool.close()
    print("onion_diff: agree")
    return 0


if __name__ == "__main__":
    sys.exit(main())
