#!/usr/bin/env python3
"""program_d2_ready_regtest (docs/notes/d2-open.md 2 item 5 and 3.1; B9-1):
a design-2 lobby's readies on the local test chain, every party a separate
gazpacho-test process, the chain a real Bitcoin Core regtest node.

    python3 -I d2_ready_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

Exits 77 (skipped) when BITCOIN_BIN_DIR holds no bitcoind. Every fee here is
0.1 sat/vB. Test builds only: a release build refuses term 40 (switch S-A).

  1. One host (funded from a real regtest coin) and three members open and
     join a lobby whose outer terms carry term 40 = 2. Each member takes one
     payout index from its own wallet's receive allocator, saves the
     payout_index record in the batch of its first ready, before ready_sent,
     and sends record 64 with the BIP 86 script at that index (checked
     against tools/keys_ref.py for the two members whose test words are
     known). The three scripts differ; the host's seat records hold exactly
     them. Each member opens its payout wallet port once, at that take. The
     host begins the design-2 round (B9-2, T0 of docs/notes/d2-open.md 13):
     every member checks and signs the tree and its payouts, its own signer
     first holding the round's tree, built by itself from the saved proposal
     and the lobby's terms (B9b, TH-3 of d2-open.md 7: chan-hold at=r3), and
     saving its channel_index reservation in the batch of its partial
     signatures; the
     host holds every result back (release-held commit0, all three missing)
     and opens each member's channel (B9b). These members set no fee ceiling,
     and with none set no channel is opened for them (spec/local-api.md 13.1,
     fail closed): each refuses its opening, spends no receive index on it and
     retires its reservation (state 3), and the first refusal the host hears
     (round_abort 131) fails the attempt for all, one member named. No
     member acks, the host releases no tier result (it saves its one, R4 of
     d2-open.md 3.2), nothing is broadcast, and
     the host's funded coin is still unspent on the chain (gettxout). The
     openings that succeed are program_d2_open_regtest's.
  2. A member stopped and started again on its folder takes no new index:
     it keeps its one payout_index record and readies with the same script,
     and opens no payout wallet port nor its chain scan. Its reservation was
     retired, so its signer holds no tree for it at the start (the hold of a
     reservation in use at a start: program_d2_open_regtest).
  3. An INTERIM lobby (no term 40) of the same host and members: no member
     takes a payout index or opens a payout wallet port or its chain scan
     (revb9a M-1), no ready carries record 64 (parsed).
Every process is checked for no node-error, repair or fatal line.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
from gzp_harness import dump_journal, kill_all  # noqa: E402
import keys_ref as KR  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import parse_tlv, started, tlv  # noqa: E402
from slice1 import FUNDED_SAT, ChainWorld, Regtest, Terms, has  # noqa: E402

check = slice1.check
REC_SEAT, REC_READY_SENT, REC_PAYOUT_INDEX = 0x00010006, 0x00010010, 0x0001001e
REC_ROUND_STARTED = 0x00020002
REC_EXPOSURE, REC_ROUND_SIGNED, REC_ROUND_COMPLETED = 0x00020006, 0x00020008, 0x0002000a
REC_CHAN_INDEX = 0x0005001c
REC_PAYOUTS_HELD = 0x0007001a   # one per completed attempt, field 2 its funding outpoint
TERM_TREE_DESIGN = 40
TERM_CLAIM_DELAY = 44   # terms.md 9 "The claim delay": signet's floor
# Members with known test words (keys_ref.ART: 32 zero bytes of entropy; keys_ref.VOTE: 32 bytes of 0xff)
WORDS = {"m1": ("00" * 32, KR.ART), "m2": ("ff" * 32, KR.VOTE), "m3": (None, None)}


def design2(t):
    """The same terms with terms 40 = 2 and 44 = 144 in their places (canonical order), scope and current made again."""
    recs = sorted(parse_tlv(t.outer) + [(TERM_TREE_DESIGN, bytes([2])), (TERM_CLAIM_DELAY, (144).to_bytes(2, "big"))], key=lambda r: r[0])
    t.outer = tlv(*recs)
    t.scope = lobby.th("gazpacho/terms/outer", t.outer)
    t.current = tlv(*[(k, t.scope if k == 2 else v) for k, v in parse_tlv(t.current)])
    t.tag = t.scope[:4].hex()
    return t


def fields(rec):
    return dict(parse_tlv(rec))


def batches(w, who):
    return [e[3] for e in dump_journal(os.path.join(w.work, who), w.exe) if e[0] == "BTCH"]


def of_scope(bs, scope, rtype):
    """Every record of `rtype` for `scope`, with the index of its batch and its place in it."""
    return [(i, j, fields(r[1])) for i, b in enumerate(bs) for j, r in enumerate(b)
            if r[0] == rtype and fields(r[1]).get(2) == scope]


def ready_records(rf):
    """The records of the ready a ready_sent record saved (field 4: the envelope, its 38-byte header first)."""
    msg = rf.get(4, b"")
    return dict(parse_tlv(msg[38:])) if len(msg) > 38 else None


def coin_unspent(rt, txid, address):
    """Whether the output of `txid` paying `address` is unspent, the mempool counted (gettxout)."""
    tx = rt.cli("getrawtransaction", txid, "true")
    outs = [o["n"] for o in tx.get("vout", []) if o.get("scriptPubKey", {}).get("address") == address] \
        if isinstance(tx, dict) else []
    if len(outs) != 1:
        return False
    r = rt.cli("gettxout", txid, str(outs[0]), "true")
    return isinstance(r, dict) and r.get("value") is not None


# The lines of a member's payout wallet port and of its chain scan (wport.c): none unless a design-2 seat takes
PAYOUT_PORT = r"member-payout-wallet|wallet-coins|wallet-receive"


def member(w, who, tick):
    hx = WORDS[who][0]
    return w.member(who, "--member-signing", "auto", *(tick + (("--test-entropy-hex", hx) if hx else ())))


def run(exe, work, rt):
    name = "1 design 2"
    w = ChainWorld(exe, work, "d2", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address is a regtest one" % name):
            return
        coin = rt.pay(addr, FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % FUNDED_SAT, timeout=30) is not None,
              "%s: the host's wallet finds its coin (the round is refused for design 2, not for coins)" % name)
        t = design2(Terms(w.hkey, 900))
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None,
              "%s: a test build's host opens a term-40 lobby" % name)
        ms = {n: member(w, n, tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: three members start on regtest" % name)
        for n in ms:
            w.join(ms[n], t)
        idx = {}
        for n, m in ms.items():
            a = m.wait_for(r"payout-index-take index=(\d+)", timeout=120)
            b = m.wait_for(r"payout-index scope=%s index=(\d+) records=1\b" % t.tag, timeout=60)
            if check(a is not None and b is not None and a.group(1) == b.group(1),
                     "%s: %s takes one payout index from its receive allocator and saves it" % (name, n)):
                idx[n] = int(a.group(1))
        # B9-2 (T0 of docs/notes/d2-open.md 13): the design-2 round runs; every member checks and signs the
        # tree and its payouts and reserves its channel's index; the host holds every result back (no
        # commitment 0) and opens the channels; every member refuses its own (no fee ceiling), and the attempt fails.
        check(h.wait_for(r"sign-begin scope=%s .*members=3" % t.tag, timeout=120) is not None,
              "%s: the full lobby's design-2 round begins at the host" % name)
        held_line = h.wait_for(r"release-held commit0 scope=%s .* missing=(\d+)" % t.tag, timeout=180)
        check(held_line is not None and int(held_line.group(1)) == 0b1110,
              "%s: with every partial signature in, the host holds the results back: commit0 missing for "
              "participants 1, 2 and 3" % name)
        failed = h.wait_for(r"sign-outcome scope=%s .* outcome=2 blamed=1\b" % t.tag, timeout=60)
        check(failed is not None, "%s: a refused opening fails the attempt at once, one member named" % name)
        for n, m in ms.items():
            check(m.wait_for(r"chan-open-refused .*scope=%s\w* why=rate" % t.tag, timeout=30) is not None and
                  m.wait_for(r"chan-index-retired .*scope=%s" % t.tag, timeout=30) is not None,
                  "%s: %s, with no fee ceiling set, refuses its opening and retires its reservation" % (name, n))
        check(h.wait_for(r"chan-index-retired c=3 ", timeout=30) is not None and not has(h, r"chan-open-stored"),
              "%s: the host retires all three: none of that attempt's channels can exist" % name)
        for m in ms.values():
            m.wait_for(r"$^", timeout=3)   # a moment for any late line
        check(not has(h, r"sign-begin-refused") and not has(h, r"broadcast-queued"),
              "%s: nothing refused at the host and nothing broadcast" % name)
        check(not any(has(m, r"sign-refused|fund-") for m in ms.values()),
              "%s: no member refuses the proposal, and none follows a funding (no ack)" % name)
        check(all(m.count(r"payout-index-take ") == 1 for m in ms.values()),
              "%s: each member took exactly one index" % name)
        check(all(m.count(r"member-payout-wallet opened") == 1 and not has(m, r"member-payout-wallet unavailable")
                  for m in ms.values()),
              "%s: each member opened its payout wallet port once, for its take" % name)
        # B9b, TH-3 (d2-open.md 7): before its first partial signature each member's own signer held the
        # round's tree, built by itself from the saved proposal and the lobby's terms (gz_sg_tree_hold: the
        # scope recomputed, every signature checked, the tree and payouts rebuilt by core/tree's rules, its own
        # record-64 script derived at its payout index), then the channel index was reserved
        for n, m in ms.items():
            check(m.count(r"chan-hold scope=%s\w* round=\w+ at=r3\b" % t.tag) >= 1 and not has(m, r"chan-hold-missing"),
                  "%s: %s's signer held the round's tree at R3, built from the round's inputs" % (name, n))
            ih, ir = m.find(r"chan-hold scope=%s" % t.tag)[0], m.find(r"chan-index-reserved .*scope=%s" % t.tag)[0]
            check(ih is not None and ir is not None and ih < ir,
                  "%s: %s held the tree before reserving its channel index" % (name, n))
        rt.mine(1)
        check(coin_unspent(rt, coin, addr), "%s: the host's funded coin is still unspent on the chain" % name)
        w.stop()
        # The journals, read through the stopped programs.
        scripts = {}
        for n in ms:
            bs = batches(w, n)
            pis = of_scope(bs, t.scope, REC_PAYOUT_INDEX)
            rss = of_scope(bs, t.scope, REC_READY_SENT)
            if not check(len(pis) == 1 and rss, "%s: %s's journal holds one payout_index record and its ready" % (name, n)):
                continue
            pb, pj, pf = pis[0]
            check(int.from_bytes(pf.get(4, b""), "big") == idx.get(n) and 8 not in pf,
                  "%s: %s's record names the index taken, and replaces none" % (name, n))
            check(any(rb == pb and rj > pj for rb, rj, _ in rss) and not any(rb < pb for rb, _, _ in rss),
                  "%s: %s saved it in the batch of its first ready, before ready_sent" % (name, n))
            s = pf.get(6, b"")
            scripts[n] = s
            check(len(s) == 34 and s[:2] == b"\x51\x20", "%s: %s's payout script is a taproot output script" % (name, n))
            check(all((ready_records(rf) or {}).get(64) == s for _, _, rf in rss),
                  "%s: every ready %s sent carries record 64 with that script" % (name, n))
            if WORDS[n][1] is not None and n in idx:
                exp = KR.bip86(KR.bip39_seed(WORDS[n][1]), "regtest", 0, idx[n])[2]
                check(s == exp, "%s: %s's script is its wallet's BIP 86 receive script at index %d (keys_ref.py)"
                      % (name, n, idx[n]))
        check(len(scripts) == 3 and len(set(scripts.values())) == 3, "%s: the three payout scripts differ" % name)
        seats = of_scope(batches(w, "host"), t.scope, REC_SEAT)
        held = {f.get(22) for _, _, f in seats if 22 in f}
        check(held == set(scripts.values()), "%s: the host's seat records hold exactly the members' scripts" % name)
        # B9-2: each member saved, in one batch, its exposure record (the partial signatures it released) and
        # the channel_index reservation of its channel (d2-open.md 3.2 R3, 4.1): state 1, the member's own
        # round, d its leaf depth; no member saved round_completed (no ack); the host its one tier result, released to nobody
        for n in ms:
            bs = batches(w, n)
            exp = [i for i, b in enumerate(bs) for r in b if r[0] == REC_EXPOSURE]
            idx_b = [(i, fields(r[1])) for i, b in enumerate(bs) for r in b if r[0] == REC_CHAN_INDEX]
            check(len(exp) >= 1 and len(idx_b) >= 1 and idx_b[0][0] == exp[0],
                  "%s: %s saved its channel_index in the batch of its first partial signatures" % (name, n))
            check(len(idx_b) == 2 and idx_b[1][1].get(18) == b"\x03" and idx_b[1][1].get(2) == idx_b[0][1].get(2),
                  "%s: %s: then retired it (state 3)" % (name, n))
            if idx_b:
                f = idx_b[0][1]
                check(f.get(10) == t.scope and f.get(8) == b"\x02" and f.get(18) == b"\x01" and
                      len(f.get(2, b"")) == 32 and len(f.get(12, b"")) == 32 and f.get(20, b"\xff")[0] <= 4,
                      "%s: %s's reservation: its lobby, role member, state reserved, a leaf depth" % (name, n))
            check(not any(r[0] == REC_ROUND_COMPLETED for b in bs for r in b),
                  "%s: %s saved no round_completed: it never acked" % (name, n))
        # d2-open.md 3.2 R4: the host saves the round's one result before the first opening, and releases nothing
        hb = batches(w, "host")
        sg = [(i, fields(r[1])) for i, b in enumerate(hb) for r in b if r[0] == REC_ROUND_SIGNED]
        ci = [i for i, b in enumerate(hb) for r in b if r[0] == REC_CHAN_INDEX]
        rid = [fields(r[1]).get(2) for b in hb for r in b if r[0] == REC_ROUND_STARTED]
        check(len(sg) == 1 and rid == [sg[0][1].get(2)] and sg[0][1].get(4) == b"\x00",
              "%s: the host saved its one round's result, once" % name)
        check(len(sg) == 1 and ci and sg[0][0] < ci[0], "%s: it saved it before any channel's record" % name)
        check(not any(r[0] == REC_ROUND_COMPLETED for b in hb for r in b) and
              not any(r[0] == REC_ROUND_SIGNED for n in ms for b in batches(w, n) for r in b),
              "%s: the host saved no round_completed and no member holds a result: nothing released" % name)
        w.clean(name)

        # 2: a restart keeps the index and the script. rev286a M-1: m1's receive mark is lost (an import or a
        # restore on a new device): the node tells the payout floor at load, one past the index it took.
        name = "2 restart"
        mark = os.path.join(w.work, "m1", "receive.gzm")
        check(os.path.exists(mark), "%s: m1 kept a receive mark" % name)
        if os.path.exists(mark):
            os.remove(mark)
        h = w.host(*tick)
        check(started(h), "%s: the host starts again" % name)
        check(h.wait_for(r"payout-floor-told next=0\b", timeout=30) is not None,
              "%s: the host's node tells its wallet the payout floor at load (none: 0)" % name)
        m1 = member(w, "m1", tick)
        check(started(m1), "%s: m1 starts again on its folder" % name)
        check("m1" in idx and m1.wait_for(r"payout-floor-told next=%d\b" % (idx.get("m1", -2) + 1), timeout=30)
              is not None, "%s: m1's node tells the floor one past its payout index, its receive mark lost" % name)
        m1.wait_for(r"$^", timeout=8)
        check(not has(m1, r"chan-hold"), "%s: m1's retired reservation needs no hold, and none is said missing" % name)
        check(not has(m1, r"payout-index-take") and not has(m1, r"payout-index scope="),
              "%s: m1 takes and saves no new index" % name)
        check(not has(m1, PAYOUT_PORT), "%s: m1 opens no payout wallet port and no chain scan for it" % name)
        w.stop()
        bs = batches(w, "m1")
        pis = of_scope(bs, t.scope, REC_PAYOUT_INDEX)
        rss = of_scope(bs, t.scope, REC_READY_SENT)
        check(len(pis) == 1 and pis[0][2].get(6) == scripts.get("m1"),
              "%s: m1 still has its one payout_index record, the same script" % name)
        check(all(scripts.get("m1", b"?") in rf.get(4, b"") for _, _, rf in rss),
              "%s: every ready of m1, before and after, carries the same script" % name)
        w.clean(name)

        # 3: an INTERIM lobby of the same parties: no payout index.
        name = "3 INTERIM"
        rt.pay(addr, FUNDED_SAT)   # a second coin: the design-2 lobby, still open, keeps its set-aside
        h = w.host(*tick)
        check(started(h), "%s: the host starts again" % name)
        check(h.wait_for(r"wallet-coins count=2 total_sat=%d" % (2 * FUNDED_SAT), timeout=60) is not None,
              "%s: its wallet finds its two coins" % name)
        ti = Terms(w.hkey, 900)
        w.open(h, ti)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % ti.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {n: member(w, n, tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: the members start again" % name)
        for n in ms:
            w.join(ms[n], ti)
        check(h.wait_for(r"sign-begin scope=%s .*members=3" % ti.tag, timeout=120) is not None,
              "%s: the INTERIM lobby fills and its round begins" % name)
        check(not any(has(m, r"payout-index") for m in ms.values()), "%s: no member takes a payout index" % name)
        check(not any(has(m, PAYOUT_PORT) for m in ms.values()),
              "%s: no member opens a payout wallet port or a chain scan for it (revb9a M-1)" % name)
        w.stop()
        for n in ms:
            bs = batches(w, n)
            check(not of_scope(bs, ti.scope, REC_PAYOUT_INDEX), "%s: %s saved no payout_index record" % (name, n))
            rss = of_scope(bs, ti.scope, REC_READY_SENT)
            check(rss and all(ready_records(rf) is not None and 64 not in ready_records(rf) for _, _, rf in rss),
                  "%s: %s's INTERIM readies carry no record 64" % (name, n))
        seats = of_scope(batches(w, "host"), ti.scope, REC_SEAT)
        check(seats and not any(22 in f for _, _, f in seats), "%s: the host's INTERIM seats hold no payout script" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work, bindir = sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = Regtest(bindir, work)
    try:
        run(exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_d2_ready_regtest", work)


if __name__ == "__main__":
    sys.exit(main())
