"""A side's own commitment, read from its own journal and built again by other code.

Test side only, standard library only. The member's own commitment is read here without the program's account of it
(test builds print that too, chan-own-raw; the two are not compared yet). Here the newest channel record of the party's journal is
decoded with a mirror of the engine's saved state (gz_che_persist_t, core/channel/include/gazpacho/channel_engine.h),
and the commitment is built from it by tools/channel_ref.py, the reference the channel's vectors come from: no code of
the program. The caller compares its txid with the one the running program names, so a mirror that no longer fits the
struct, or a reference that builds another transaction, can only fail a run, never pass one.

What such a state holds is the program's word. Whose its keys are is asked of the words (pay_wallet.Words), its terms, its
amounts and its output of the ledger (pay_ledger.Book).
"""
import ctypes
import functools
import hashlib
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import channel_ref as R  # noqa: E402
from lobby import parse_tlv  # noqa: E402

# The run builds and checks the same channel's commitments again and again: each product, each key's point and each
# signature's check is worked out once. The generator's own products come from a table of j * 16^i * G, any other
# key's from its doublings, both by the reference's own addition; pay_ledger_test.py holds them to its own multiplication, kept here as plain_pmul.
plain_pmul = R.pmul


@functools.lru_cache(maxsize=None)
def _g_row(i):
    """j * 16^i * G for j from 0 to 15, in Jacobian coordinates."""
    row, step = [None], (R.G[0], R.G[1], 1) if i == 0 else R._jdbl(_g_row(i - 1)[8])
    for _ in range(15):
        row.append(R._jadd(row[-1], step))
    return row


@functools.lru_cache(maxsize=None)
def _doubled(p):
    """p, 2p, 4p and on, in Jacobian coordinates: most keys are multiplied many times."""
    out = [(p[0], p[1], 1)]
    for _ in range(255):
        out.append(R._jdbl(out[-1]))
    return out


@functools.lru_cache(maxsize=None)
def _pmul(p, k):
    k %= R.N
    if p is None or k == 0:
        return None
    r, i = None, 0
    if p != R.G:
        for i, d in enumerate(_doubled(p)):
            r = R._jadd(r, d) if k >> i & 1 else r
    else:
        while k >> 4 * i:
            r, i = R._jadd(r, _g_row(i)[k >> 4 * i & 15]), i + 1
    zi = pow(r[2], R.P - 2, R.P)
    return (r[0] * zi * zi % R.P, r[1] * zi * zi * zi % R.P)


R.pmul = _pmul
R.parse, R.schnorr_verify = (functools.lru_cache(maxsize=None)(x) for x in (R.parse, R.schnorr_verify))

HOST, MEMBER = 0, 1
SEQ = {(HOST, False): 1, (HOST, True): 1, (MEMBER, False): 0xFFFFFFFE, (MEMBER, True): 1}   # (side, solo tree): CN-1b
REC_FIRST, REC_LAST = 0x00050006, 0x00050014     # the channel engine's records; field 6 whole, field 16 sparse
MAX_HTLC, MAX_UPD, MAX_HELD_MORE = 24, 64, 7
TERMS = ("funding_amount", "payout_reserve", "W", "W_host", "commit_feerate", "penalty_rate", "claim_delay")

u8, u16, u32, u64 = ctypes.c_uint8, ctypes.c_uint16, ctypes.c_uint32, ctypes.c_uint64


class Unread(Exception):
    """The record is not one this mirror fits."""


def _struct(name, *fields):
    return type(name, (ctypes.Structure,), {"_fields_": list(fields)})


Htlc = _struct("Htlc", ("amount", u64), ("cltv", u32), ("hash", u8 * 32), ("offered_by_host", u8))
Keys = _struct("Keys", *[(k, u8 * 33) for k in ("revocation", "delayed", "htlc", "anchor", "payment")])
State = _struct("State", ("funding_txid", u8 * 32), ("funding_vout", u32), ("funding_amount", u64), ("payout_reserve", u64),
                ("W", u32), ("W_host", u32), ("host", Keys), ("member", Keys), ("member_K", u8 * 33),
                ("pcp_host", u8 * 33), ("pcp_member", u8 * 33), ("leaf_form", u8), ("claim_delay", u16),
                ("member_balance", u64), ("n_htlcs", u32), ("htlcs", Htlc * MAX_HTLC), ("commit_feerate", u64),
                ("penalty_rate", u64))
Upd = _struct("Upd", ("kind", u8), ("from_", u8), ("id", u64), ("amount", u64), ("cltv", u32), ("hash", u8 * 32),
              ("preimage", u8 * 32), ("m_sig", u8), ("m_ack", u8), ("o_sig", u8), ("o_ack", u8), ("o_sig_n", u64),
              ("refused", u8), ("fail_back", u8), ("held_var", u8), ("released", u8))
Point = _struct("Point", ("used", u8), ("n", u64), ("point", u8 * 33), ("secret", u8 * 32))
Ver = _struct("Ver", ("value", u64), ("vout", u32), ("n_payments", u32), ("txid", u8 * 32))
Saved = _struct("Saved", ("magic", u32), ("role", u8), ("failed", u8), ("waiting_revoke", u8), ("have_vnonce", u8),
                ("open_flags", u8), ("member_base", u64), ("feerate", u64), ("crossed", u8), ("stopped", u8), ("behind", u8),
                ("reest", u8), ("reest_vnonce", u8 * 66), ("their_last_secret", u8 * 32), ("seq", u64), ("rev_seq", u64),
                ("commit_seq", u64), ("own_n", u64), ("other_n", u64), ("other_revoked", u64), ("next_id", u64),
                ("their_next_id", u64), ("n_upd", u32), ("upd", Upd * MAX_UPD), ("their_pt", Point * 4), ("my_pt", Point * 4),
                ("their_vnonce", u8 * 66), ("own_state", State), ("own_sig", u8 * 64), ("own_txid", u8 * 32),
                ("own_n_htlc", u32), ("own_htlc_sig", u8 * 64 * MAX_HTLC), ("own_revoked_txid", u8 * 32),
                ("other_state", State), ("other_txid", u8 * 32), ("other_n_htlc", u32), ("other_htlc_txid", u8 * 32 * MAX_HTLC),
                ("prev_state", State), ("prev_txid", u8 * 32), ("prev_n_htlc", u32), ("prev_htlc_txid", u8 * 32 * MAX_HTLC),
                ("held_n", u64), ("held_state", State), ("held_txid", u8 * 32), ("n_held_more", u32),
                ("held_more", Ver * MAX_HELD_MORE))


def _bigsize(b, at):
    n = {0xfd: 2, 0xfe: 4, 0xff: 8}.get(b[at], 0)
    if not n:
        return b[at], at + 1
    return int.from_bytes(b[at + 1:at + 1 + n], "big"), at + 1 + n


def unsparse(enc):
    """spec/journal.md 9.5: the struct's bytes."""
    size, at = _bigsize(enc, 8)
    runs, at = _bigsize(enc, at)
    if size > 1 << 20:
        raise Unread("a struct of %d bytes" % size)
    out = b""
    for _ in range(runs):
        skip, at = _bigsize(enc, at)
        n, at = _bigsize(enc, at)
        out += bytes(skip) + enc[at:at + n]
        at += n
    tail, at = _bigsize(enc, at)
    out += bytes(tail)
    if len(out) != size or at != len(enc):
        raise Unread("the sparse form does not end at its size")
    return out


def saved(record):
    """The engine's state in one channel record (its bytes), or None when it holds none."""
    f = dict(parse_tlv(record))
    if (6 in f) == (16 in f):
        return None
    b = f[6] if 6 in f else unsparse(f[16])
    if len(b) != ctypes.sizeof(Saved):
        raise Unread("the saved state has %d bytes, this mirror %d: gz_che_persist_t changed" % (len(b), ctypes.sizeof(Saved)))
    return Saved.from_buffer_copy(b)


def channel_id(txid, vout):
    """The id, hex, of the channel on output `vout` of `txid` (as a node shows it): the transaction's own bytes, the index
    XORed into the last two (BOLT 2; channel.md CN-6)."""
    b = bytearray(bytes.fromhex(txid)[::-1])
    b[30] ^= vout >> 8
    b[31] ^= vout & 255
    return bytes(b).hex()


def name(txid, vout, solo):
    """The 8 bytes a program's lines name that channel by: of its id; in a solo tree, where two channels of one
    transaction share those, of its payment address (channel.md CN-1b)."""
    if not solo:
        return channel_id(txid, vout)[:16]
    return hashlib.sha256(b"gazpacho/solo-alias" + bytes.fromhex(txid)[::-1] + vout.to_bytes(4, "big")).hexdigest()[:16]


def balances(dump_lines):
    """{channel id: the member's balance}, each channel's newest as the program itself decodes it: a journal-chan line
    gives the first bytes of the id alone, which two channels share, so each is read with the record before it."""
    out, at = {}, None
    for line in dump_lines or ():
        kv = dict(w.split("=", 1) for w in line.split()[1:] if "=" in w)
        if line.startswith("journal-record "):
            at = kv
        elif line.startswith("journal-chan ") and at and at["type"] == kv["type"]:
            ident = dict(parse_tlv(bytes.fromhex(at["hex"])))[2].hex()
            if ident.startswith(kv["channel"]):
                out[ident] = int(kv["member_balance"])
    return out


def newest(dump_lines, channel):
    """The newest state of `channel` (its whole id, hex) in a --test-dump-journal output."""
    out = None
    for line in dump_lines or ():
        if not line.startswith("journal-record "):
            continue
        kv = dict(w.split("=", 1) for w in line.split()[1:] if "=" in w)
        if not REC_FIRST <= int(kv["type"], 16) <= REC_LAST or not kv.get("hex"):
            continue
        rec = bytes.fromhex(kv["hex"])
        if dict(parse_tlv(rec)).get(2, b"").hex() == channel:
            out = saved(rec) or out
    return out


def keys(s):
    """The public keys both sides put in a channel, which no payment changes."""
    return {"%s.%s" % (who, k): bytes(getattr(getattr(s, who), k)).hex() for who in ("host", "member") for k, _ in Keys._fields_
            if (who, k) != ("member", "payment")} | {"member.K": bytes(s.member_K).hex()}


class Own:
    """A commitment rebuilt: tx (channel_ref's form, signed as saved), hex, txid (as a node shows it), pending; and what
    it was built from: keys, terms, outpoint (txid in its own byte order, vout), side, its number n, its side's
    per-commitment point (hex) and, at the host, the secret of that point."""

    def __init__(self, st, side, solo, sig, n=0, secret=None):
        self.pending, self.keys, self.hex, self.txid, self.tx = st.n_htlcs, keys(st), None, None, None
        self.side, self.n, self.secret, self.outpoint = side, n, secret, (bytes(st.funding_txid), st.funding_vout)
        self.point = bytes(st.pcp_host if side == HOST else st.pcp_member).hex()
        self.terms = {k: getattr(st, k) for k in TERMS}
        if st.n_htlcs:
            return                                   # what it pays is not settled: the caller says so
        c = {k: getattr(st, k) for k in ("funding_amount", "payout_reserve", "W", "W_host", "commit_feerate", "penalty_rate")}
        c.update(bm=st.member_balance, htlcs=[], funding_txid=bytes(st.funding_txid), pcp_host=bytes(st.pcp_host),
                 pcp_member=bytes(st.pcp_member), member={"K": bytes(st.member_K)}, host={})
        for who in ("host", "member"):
            c[who].update({k: bytes(getattr(getattr(st, who), k)) for k, _ in Keys._fields_})
        try:
            self.tx = R.build_commitment(c, "host" if side == HOST else "member")["tx"]
        except (ValueError, AssertionError) as e:
            raise Unread("the reference builds no commitment from it (%s)" % e)
        # the reference is a leaf pair's: the channel is output 0 there, and the member's nSequence is the pair's
        self.tx["ins"] = [(bytes(st.funding_txid), st.funding_vout, SEQ[side, solo], [sig])]
        self.hex, self.txid = R.tx_ser(self.tx).hex(), R.txid(self.tx)[::-1].hex()

    def signed_for(self, script_hex, sat):
        """Whether its signature spends an output of `sat` to this P2TR script, as the chain would ask."""
        script = bytes.fromhex(script_hex)
        msg = R.sighash(self.tx, [(sat, script)], 0, 0)
        return len(script) == 34 and R.schnorr_verify(msg, script[2:], self.tx["ins"][0][3][0])


def own(dump_lines, channel, solo):
    """The party's own newest commitment of `channel`, or None when its journal holds none."""
    s = newest(dump_lines, channel)
    if s is None:
        return None
    secret = [bytes(p.secret) for p in s.my_pt if p.used and p.n == s.own_n]
    return Own(s.own_state, s.role, solo, bytes(s.own_sig), s.own_n, secret[0] if secret and s.role == HOST else None)
