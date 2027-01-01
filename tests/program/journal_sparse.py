#!/usr/bin/env python3
"""Journal step 1 on the real programs (spec/journal.md 5 and 9.5;
docs/design-2026-12/JOURNAL-STEP1.md 5): T1.2, T1.4, T1.6's record part,
a crash after every kind of save, and W2-0's T2.0.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Three programs, as pay_live.py: a payer, the host and a payee, every channel
taken past the gate (--test-pay-live), no chain.

1. The payer and the host journal WHOLE snapshots (--test-whole-snapshots,
   as every journal before step 1); the payee journals as a build whose
   structs are 8 bytes smaller (--test-layout-skew smaller), sparse. Two
   payments. Every channel and payment record of the payer and the host holds
   the whole field (6, 4) and not the sparse one (16, 6); the payee's hold the
   sparse field, of the smaller size.
2. T1.6, whole records (M6): the payer's journal, all whole, opened by a build
   whose structs are 8 bytes smaller, then one 8 bytes larger: each stops with
   version_mismatch (exit 9), never corrupt, nothing restored or offered;
   the journal gains one incarnation entry and no batch, and the mark, guard,
   change and receive files are byte for byte as before.
3. T1.6, sparse records: the payee's journal opened by this build: the same.
   The build that wrote it opens it again and pays.
4. T1.4 and T1.2: the payer and the host restart as this build (sparse
   writer) over their whole journals: each channel's and the payment engine's
   restored snapshot is byte for byte the newest whole record (an FNV-1a
   digest the start logs, against this test's own reading of the journal).
   Two payments, exact on all four ends.
5. A crash after every kind of save a payment makes (each record type the
   payer and the host wrote in step 4, --test-crash-after-record, and the
   status record, which a reconnection that sends something again writes,
   never a payment: it follows a crash after S2, which cuts an exchange): the
   program exits 70 once that batch is durable (its line names the batch, the
   last of its journal), restarts, and its restored
   snapshots are the newest records, sparse ones decoded by this test's own
   decoder (an independent reading of gazpacho/sparse.h). The money stays
   exact: both ends of both channels agree and the total is unchanged.
6. The journals now mix whole and sparse records (T1.4), and every sparse
   one decodes, with its tag and size, to a struct of the size the whole ones
   have.
7. T2.0 (W2-0): every sparse S3 record, on the payer, the host and the
   payee, carries field 22: the counterparty's secret for the revoked number
   n, equal to the snapshot's their_last_secret (its other_revoked n) and to
   the secret of the point the counterparty gave for n (checked with
   tools/keys_ref.py's curve). The whole S3s of step 1 have none, as every
   S3 before W2-0 (review B of #315, M4), and step 4 loads them.
8. The load's checks on a record this build did not write (reviews A and B
   of #315: A M2, B L1, L2, M5): on copies of the payer's folder, the newest
   S3 appended again (through the sealed store, --test-append-batch),
   altered: field 22 with a bit flipped, of 31 and of 33 bytes, holding the
   previous S3's secret, removed, or for another n; field 22 on a record that
   is not S3; both snapshot fields; each stops the start as corrupt, while the record unchanged
   (and each control) starts. An unknown even field stops it with
   version_mismatch (field named); an unknown odd one is skipped.
9. CE-1's decoder of the channel layout before it (claim safety, #354): a
   new member journals as the build before CE-1 (--test-layout-skew base,
   sparse records of the base tag, the old padding filled with 0xa5a5); a
   build of another channel tag refuses it; this build opens it, restores
   each channel as its newest record with every state legacy (claim_delay 1:
   HTLC-timeouts signed with nSequence 1, no D), and keeps the balance on
   both ends. Step 4's whole journals are restored legacy too.

Usage: journal_sparse.py <gazpacho-test> <workdir>"""
import hashlib
import os
import re
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, dump_journal, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731

CHE_SIZE, PAY_SIZE = 18544, 129272          # gazpacho/layout_tags.h GZ_LAYOUT_CHE_SIZE, GZ_LAYOUT_PAY_SIZE
# The channel struct of the base layout and of CE-1's: both end before the taken-back versions kept since (rev443g
# M-1). A whole record is the base layout's, at this length; this build reads either as the head of its own struct.
CHE_OLD_SIZE = 18200
CHE_BEFORE_HELD = 0xa5f3e7d937c62588        # CE-1's layout (core/node/chanpart.c CHE_TAG_BEFORE_HELD)
CHAN_TYPES = set(range(0x00050006, 0x00050016, 2))   # commit0 .. channel_status (chanpart.c rec_type)
PAY_TYPES = {0x00060002, 0x00060004, 0x00060006, 0x00060008, 0x0006000a, 0x0006000c, 0x00060010,
             0x00060014, 0x00060016, 0x00060018, 0x0006001a, 0x0006001c}
EXIT_VERSION = 9                             # program/gzp.h GZP_EXIT_VERSION
SAME_FILES = ("mark.gzm", "guard.gzg", "change.gzm", "receive.gzm", "keys.gzk", "identity", "watch.gzp", "watch.gzw",
              "watch.gzl", "watch.gzp.newer")
REC_S3 = 0x08                                # gazpacho/channel_engine.h GZ_CHE_REC_S3
REC_STATUS = 0x00050014                      # chanpart.c CHP_REC_STATUS: a batch with no S-record
REC_CUT = 0x0005000a                         # chanpart.c CHP_REC_S2: own_commitment, then the revoke_and_ack
CRASH_WAIT = 180                             # s: bounds the wait for a crash event (a slow sanitizer build)
CHE_BEFORE_CE1 = 0x54b92bdf05501937          # gz_che_persist_t's tag before CE-1, the base tag (chanpart.c)
LEGACY_D = "1,1,1,1"                         # every state GZ_CH_CLAIM_DELAY_LEGACY (gazpacho/channel.h)
LAYOUT_H = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "core", "gazpacho", "include",
                        "gazpacho", "layout_tags.h")


# ---- this test's own reading of the records (TLV, BigSize, sparse) ----

def bigsize(b, at):
    if at >= len(b):
        raise ValueError("short")
    v = b[at]
    if v < 0xfd:
        return v, at + 1
    n = {0xfd: 2, 0xfe: 4, 0xff: 8}[v]
    if at + 1 + n > len(b):
        raise ValueError("short")
    x = int.from_bytes(b[at + 1:at + 1 + n], "big")
    if x < {2: 0xfd, 4: 0x10000, 8: 0x100000000}[n]:
        raise ValueError("not minimal")
    return x, at + 1 + n


def tlv(b):
    out, at = {}, 0
    while at < len(b):
        t, at = bigsize(b, at)
        n, at = bigsize(b, at)
        out[t] = b[at:at + n]
        at += n
    return out


def sparse(b):
    """(tag, size, bytes) of a sparse snapshot."""
    tag = int.from_bytes(b[:8], "big")
    size, at = bigsize(b, 8)
    runs, at = bigsize(b, at)
    out = bytearray(size)
    pos = 0
    for _ in range(runs):
        skip, at = bigsize(b, at)
        n, at = bigsize(b, at)
        if n == 0 or pos + skip + n > size:
            raise ValueError("bad run")
        pos += skip
        out[pos:pos + n] = b[at:at + n]
        pos += n
        at += n
    tail, at = bigsize(b, at)
    if pos + tail != size or at != len(b):
        raise ValueError("bad tail")
    return tag, size, bytes(out)


def enc_bigsize(v):
    if v < 0xfd:
        return bytes([v])
    if v < 0x10000:
        return b"\xfd" + v.to_bytes(2, "big")
    if v < 0x100000000:
        return b"\xfe" + v.to_bytes(4, "big")
    return b"\xff" + v.to_bytes(8, "big")


def enc_tlv(f):
    """A record's fields, ascending, minimal BigSize (envelope.c's form)."""
    return b"".join(enc_bigsize(t) + enc_bigsize(len(v)) + v for t, v in sorted(f.items()))


def chan_rec_type(flags):
    """chanpart.c rec_type."""
    for bit, t in ((0x01, 0x00050006), (0x08, 0x0005000c), (0x04, 0x0005000a), (0x02, 0x00050008),
                   (0x10, 0x0005000e), (0x20, 0x00050010)):
        if flags & bit:
            return t
    return 0x00050014


def fnv(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return "%016x" % h


def snapshot(t, f):
    """(form, bytes) of a channel or payment record's snapshot."""
    whole, sp = (6, 16) if t in CHAN_TYPES else (4, 6)
    if (whole in f) == (sp in f):
        raise ValueError("record 0x%08x: not exactly one snapshot field" % t)
    if whole in f:
        return "whole", f[whole]
    return "sparse", sparse(f[sp])[2]


def newest(journal, upto):
    """Each channel's (by id) and the payment engine's newest snapshot in the batches of incarnations up to `upto`."""
    ch, pay = {}, None
    for e in journal:
        if e[0] != "BTCH" or e[1] > upto:
            continue
        for t, b in e[3]:
            if t in CHAN_TYPES:
                f = tlv(b)
                # a record of an older layout is restored as the head of this build's struct, the rest zero
                ch[f[2].hex()[:16]] = snapshot(t, f)[1].ljust(CHE_SIZE, b"\0")
            elif t in PAY_TYPES:
                pay = snapshot(t, tlv(b))[1]
    return ch, pay


def files(folder):
    out = {}
    for n in SAME_FILES:
        p = os.path.join(folder, n)
        if os.path.exists(p):
            with open(p, "rb") as fh:
                out[n] = hashlib.sha256(fh.read()).hexdigest()
    return out


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("journal_sparse", logs)


def run(exe, work, logs, procs):
    common = ["--no-chain", "--no-interface", "--test-commands", "--test-pay-live"]

    def host_proc(name, extra=(), port="0"):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen",
                        "127.0.0.1:%s" % port, "--name", "hostjs"] + common + list(extra), logs, stdin=True)
        procs.append(p)
        return p

    hc = host_proc("host", ["--test-whole-snapshots"])
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_args(folder, extra=()):
        return [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder] + common + \
            ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra)

    def member_proc(name, folder, extra=()):
        p = Proc(name, member_args(folder, extra), logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    pa = member_proc("payer", "payer", ["--test-whole-snapshots"])
    pb = member_proc("payee", "payee", ["--test-layout-skew", "smaller"])
    skew = {"payer": ["--test-whole-snapshots"], "payee": ["--test-layout-skew", "smaller"]}

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c, fund, h=None):
        hc_ = h or hc
        index, cc = struct.pack(">I", 3), struct.pack(">I", c)
        hk, mk = keys(hc_, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                    (14, struct.pack(">I", 0))))
        check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
              "%s saves conditions" % name)
        extra = [(30, u64(fund))] if fund else []
        mm, hm = mp.mark(), hc_.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk)), *extra))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc_.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                     (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                     (26, bytes.fromhex(mk["payout"])), *extra))
        if not mo:
            check(False, "%s's channel opens" % name)
            return None
        chan = mo.group(1)
        ok = hc_.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and \
            mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None
        check(ok, "%s's channel: commitment 0 on both sides" % name)
        return chan

    ca = open_channel(pa, "payer", bytes([0x41]) * 32, 7, FUND)
    cb = open_channel(pb, "payee", bytes([0x41]) * 32, 8, 0)
    if not (ca and cb):
        return
    state = {"hc": hc, "pa": pa, "pb": pb}

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark, timeout=10)
        C.wait_results(p, mark, 1)
        return C.fields(m.group(1)) if m else {}

    def balances():
        h = state["hc"]
        return (int(status(state["pa"], ca).get("member_balance", -1)), int(status(h, ca).get("member_balance", -1)),
                int(status(state["pb"], cb).get("member_balance", -1)), int(status(h, cb).get("member_balance", -1)))

    def settled(timeout=30):
        """The balances once both ends of both channels agree and no payment is in flight (every sat back on one
        side or the other)."""
        end, got = time.time() + timeout, None
        while time.time() < end:
            got = balances()
            if got[0] == got[1] and got[2] == got[3] and got[0] + got[2] == FUND:
                return got
            time.sleep(0.3)
        return got

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        return mark, (r[0] if r else None)

    def pay(n, amount, before, expect=True, back=False):
        """Payment n, payer to payee (back: payee to payer); with expect, it must arrive. A member keeps the records of
        its 16 last payments until their invoices expire and a block passes (payment.md PM-4a), and these programs
        have no chain: so neither end pays more than 16 in the whole scenario."""
        src, dst, d = ("pb", "pa", -amount) if back else ("pa", "pb", amount)
        end = time.time() + 60
        while True:   # after a restart, until the channels are back (pay-refused host_offline)
            im, r = call(state[dst], C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
            if not state[dst].wait_for(r"node-log pay-refused reason=host_offline", start=im, timeout=0.5) or \
                    time.time() > end:
                break
            time.sleep(0.5)
        dec = state[dst].wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        if not (r and r[0] == 201 and dec):
            check(not expect, "%s: the paid end issues an invoice (%s)" % (n, r))
            return before
        inv = bytes.fromhex(dec.group(1))
        end = time.time() + 60
        while True:
            sm, r = call(state[src], C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)), (18, u64(amount + 10)))
            if not state[src].wait_for(r"node-log pay-refused reason=host_offline", start=sm, timeout=0.5) or \
                    time.time() > end:
                break
            time.sleep(0.5)
        if not expect:
            return before
        check(r is not None and r[0] == 202, "%s: the paying end sends it (%s)" % (n, r))
        want = (before[0] - d, before[1] - d, before[2] + d, before[3] + d)
        end, got = time.time() + 30, None
        while time.time() < end:
            got = balances()
            if got == want:
                break
            time.sleep(0.3)
        check(got == want, "%s: paid exactly, all four ends (%s, wanted %s)" % (n, got, want))
        return got

    now = settled()
    check(now == (FUND, FUND, 0, 0), "1: the opening balances (%s)" % (now,))
    now = pay("1.1", 1000, now)
    now = pay("1.2", 1500, now)

    def stop_all():
        for k in ("pa", "pb", "hc"):
            state[k].stop()

    def dump(folder):
        return dump_journal(os.path.join(work, folder), exe)

    # 1. the forms written
    stop_all()
    j = {f: dump(f) for f in ("payer", "host", "payee")}
    for f, (w, s, sz) in (("payer", (6, 16, CHE_OLD_SIZE)), ("host", (6, 16, CHE_OLD_SIZE))):
        recs = [(t, tlv(b)) for e in j[f] if e[0] == "BTCH" for t, b in e[3] if t in CHAN_TYPES | PAY_TYPES]
        check(len(recs) > 4 and all((6 in x if t in CHAN_TYPES else 4 in x) and 16 not in x and
                                    not (t in PAY_TYPES and 6 in x) for t, x in recs),
              "1: %s: every snapshot record whole (%d records)" % (f, len(recs)))
        s3 = [x for t, x in recs if t in CHAN_TYPES and struct.unpack(">I", x[4])[0] & REC_S3]
        # Kills js-whole-writes-secret.
        check(len(s3) >= 2 and all(22 not in x for x in s3),
              "1: %s: every whole S3 (%d) is as before W2-0, without field 22 (review B of #315, M4)" % (f, len(s3)))
        check(all(len(x[6]) == CHE_OLD_SIZE for t, x in recs if t in CHAN_TYPES) and
              all(len(x[4]) == PAY_SIZE for t, x in recs if t in PAY_TYPES), "1: %s: whole fields of the structs' sizes" % f)
    recs = [(t, tlv(b)) for e in j["payee"] if e[0] == "BTCH" for t, b in e[3] if t in CHAN_TYPES | PAY_TYPES]
    check(len(recs) > 2 and all(sparse(x[16 if t in CHAN_TYPES else 6])[1] ==
                                (CHE_SIZE if t in CHAN_TYPES else PAY_SIZE) - 8 for t, x in recs),
          "1: payee (a build 8 bytes smaller): every snapshot sparse, of its own size")

    # 2 and 3. T1.6: another build's records stop the start, nothing touched
    def mismatch(folder, extra, why):
        before_files, before_j = files(os.path.join(work, folder)), dump(folder)
        p = Proc("%s-%s" % (folder, why), member_args(folder, extra), logs, stdin=True)
        procs.append(p)
        m = p.wait_for(r"start-version-mismatch record=0x([0-9a-f]{8}) field=0 found-layout=([0-9a-f]{16}) "
                       r"found-size=(\d+) this-layout=([0-9a-f]{16}) this-size=(\d+)", timeout=30)
        # Kills js-keys-kept.
        check(p.wait_for(r"version-mismatch keys-dropped wallet-unlocked=0 transport-key-zero=1", timeout=10)
              is not None, "T1.6 %s %s: the keys are dropped" % (folder, why))
        p.wait_for(r"node-stopped-version", timeout=10)
        code = p.stop(30)   # stays while its locked watcher has something to watch
        # This and the incarnation count below kill js-version-restarts and js-version-not-stopped.
        check(m is not None and code == EXIT_VERSION,
              "T1.6 %s %s: the start stops with version_mismatch, exit %d (%s)" % (folder, why, EXIT_VERSION, code))
        check(p.find(r"start-storage-corrupt|restore-marker|start-as-restore|restart-from-storage|chan-resumed|"
                     r"node-log ")[0] is None,
              "T1.6 %s %s: not corrupt, no restore, no restart, nothing resumed or logged by the node" % (folder, why))
        after_j = dump(folder)
        b0 = [e for e in before_j if e[0] == "BTCH"]
        b1 = [e for e in after_j if e[0] == "BTCH"]
        i0 = [e for e in before_j if e[0] == "INCN"]
        i1 = [e for e in after_j if e[0] == "INCN"]
        check(b0 == b1 and len(i1) == len(i0) + 1,
              "T1.6 %s %s: the journal gains one incarnation entry and no batch (%d/%d batches, %d/%d incarnations)"
              % (folder, why, len(b0), len(b1), len(i0), len(i1)))
        check(files(os.path.join(work, folder)) == before_files,
              "T1.6 %s %s: the mark, guard, change, receive and watch files byte for byte as before" % (folder, why))
        return m

    # Kills js-whole-wrong-length-corrupt (smaller and larger), js-whole-tag-ignored (tag) and
    # cd-old-layout-any-build (tag: the decoder of the layout before CE-1 is this build's alone).
    m = mismatch("payer", ["--test-layout-skew", "smaller"], "smaller")
    check(m and int(m.group(3)) in (CHE_OLD_SIZE, PAY_SIZE) and int(m.group(5)) == int(m.group(3)) - 8,
          "T1.6 payer smaller: a whole record of the size 8 above this build's (%s)" % (m.groups() if m else None,))
    m = mismatch("payer", ["--test-layout-skew", "larger"], "larger")
    check(m and int(m.group(5)) == int(m.group(3)) + 8, "T1.6 payer larger: a whole record 8 below this build's")
    m = mismatch("payer", ["--test-layout-skew", "tag"], "tag")
    check(m and m.group(2) != m.group(4) and m.group(3) == m.group(5),
          "T1.6 payer tag: whole records, read as the base tag, refused by a build of another tag")
    # Kills js-sparse-mismatch-unrecorded (the found and expected sizes).
    m = mismatch("payee", [], "this-build")
    check(m and int(m.group(3)) == int(m.group(5)) - 8 and m.group(2) == m.group(4),
          "T1.6 payee: a sparse record of the same layout tag, 8 bytes smaller (%s)" % (m.groups() if m else None,))
    m = mismatch("payee", ["--test-layout-skew", "tag"], "tag")
    check(m and m.group(2) != m.group(4), "T1.6 payee: a build with another tag refuses it too")

    # 4. T1.4, T1.2: this build over the whole journals; the payee as the build that wrote it
    def restored(p, journal, who, d=None):
        """d: every channel's restored states' claim_delay (own, other, prev, held), as the engine holds them
        after the decoder's fix-up, and each state's leaf form the configuration's (0, the pair form)."""
        upto = max(e[1] for e in journal if e[0] == "BTCH")
        ch, paysnap = newest(journal, upto)
        for cid, snap in ch.items():
            m = p.wait_for(r"node-log chan-resumed channel=%s .*restored=([0-9a-f]{16}) high=\S+ d=(\S+) form=(\S+)"
                           % cid, timeout=30)
            check(m is not None and m.group(1) == fnv(snap),
                  "T1.2 %s: channel %s restored byte for byte as its newest record (%s, %s)"
                  % (who, cid, m.group(1) if m else None, fnv(snap)))
            if d is not None:
                check(m is not None and m.group(2) == d and m.group(3) == "0,0,0,0",
                      "%s: channel %s's states restored with claim_delay %s and the pair form (%s)"
                      % (who, cid, d, m.groups()[1:] if m else None))
        if paysnap is not None:
            m = p.wait_for(r"node-log pay-restored digest=([0-9a-f]{16})", timeout=30)
            check(m is not None and m.group(1) == fnv(paysnap),
                  "T1.2 %s: the payment engine restored byte for byte as its newest record" % who)

    # The restores kill js-old-s3-refused (the whole S3s of step 1) and js-pay-tag-of-channel (every later start
    # stops); the payments kill js-encode-last-run-dropped (the writer's self-check stops the node). The whole
    # journals are of the base layout, CE-1's old one: kills cd-old-layout-none and cd-old-whole-refused; they
    # are 344 bytes shorter than this build's struct: kills cd-whole-size.
    # A whole record is of the base layout, written before CE-1: each state restored legacy (1), never the
    # padding (the test writer's 0xa5a5 = 42405) nor a D (rev354d-a H1, M1).
    hj = dump("host")
    state["hc"] = host_proc("host-sparse", port=port)
    restored(state["hc"], hj, "host (whole journal, T1.4)", d=LEGACY_D)
    state["pa"] = member_proc("payer-sparse", "payer")
    restored(state["pa"], j["payer"], "payer (whole journal, T1.4)", d=LEGACY_D)
    state["pb"] = member_proc("payee-again", "payee", skew["payee"])
    check(state["pb"].find(r"start-version-mismatch")[0] is None, "T1.6: the build that wrote the payee's journal opens it")
    now = settled()
    check(now[0] + now[2] == FUND, "4: after the restarts, every sat accounted for (%s)" % (now,))
    now = pay("4.1", 700, now)
    now = pay("4.2", 900, now)

    # 5. a crash after every kind of save
    stop_all()
    seen = {}
    for f in ("payer", "host"):
        jj = dump(f)
        last_inc = max(e[1] for e in jj if e[0] == "BTCH")
        seen[f] = sorted({t for e in jj if e[0] == "BTCH" and e[1] == last_inc for t, _ in e[3]
                          if t in CHAN_TYPES | PAY_TYPES})
    check(len(seen["payer"]) >= 3 and len(seen["host"]) >= 3,
          "5: the payments wrote several kinds of record (payer %s, host %s)"
          % ([hex(t) for t in seen["payer"]], [hex(t) for t in seen["host"]]))
    state["hc"] = host_proc("host-5", port=port)
    state["pa"] = member_proc("payer-5", "payer")
    state["pb"] = member_proc("payee-5", "payee", skew["payee"])
    now = settled()
    n = 0

    def crash_at(f, t, name, pay_n):
        """Restart f to stop once a batch holding a record of type t is durable (--test-crash-after-record),
        with a payment asked for when pay_n is given; wait for that event, not for a time; then the journal,
        read after the exit. f must exit 70 (GZP_EXIT_TEST) with the batch it named (its seq) the last in its
        journal and holding a record of type t: never before that batch is durable, and nothing written after."""
        key = "pa" if f == "payer" else "hc"
        marks = (state["pa"].mark(), state["pb"].mark())
        state[key].stop()
        crash = ["--test-crash-after-record", "%08x" % t]
        state[key] = host_proc(name, crash, port) if f == "host" else member_proc(name, "payer", crash)
        if f == "host":   # both members back on the restarted host before the payment
            state["pa"].wait_for(r"connected peer=%s" % peer_id(hkey), start=marks[0], timeout=20)
            state["pb"].wait_for(r"connected peer=%s" % peer_id(hkey), start=marks[1], timeout=20)
        if pay_n is not None:
            time.sleep(0.5)
            try:
                pay("5.%d" % pay_n, 300 + pay_n, now, expect=False, back=f == "host")
            except (BrokenPipeError, OSError):
                pass   # it saved that record and stopped before the payment was asked for (a reconnection's save)
        # The event: the program's own line, written once the batch is durable and just before it exits. The
        # deadline only bounds a run that never gets there; a passing run waits no longer than the event takes.
        m = state[key].wait_for(r"test-crash after-record type=%08x seq=(\d+)" % t, timeout=CRASH_WAIT)
        code = state[key].exit_code(30)
        jj = dump(f)
        last = [e for e in jj if e[0] == "BTCH"][-1]
        newest_inc = max(e[1] for e in jj if e[0] == "INCN")
        check(m is not None and code == 70 and last[1] == newest_inc and last[2] == int(m.group(1)) and
              any(x == t for x, _ in last[3]),
              "5: %s exits once a 0x%08x record is durable (exit %s; crash line %s; last batch inc %d of %d, seq %d, "
              "types %s)" % (f, t, code, m.group(1) if m else None, last[1], newest_inc, last[2],
                             " ".join("%x" % x for x, _ in last[3])))
        return jj

    for f in ("payer", "host"):
        # A status record is written by a reconnection that sends something again (channel.md 9.4; a
        # stop, a close or a failure too), never by a payment: step 4 holds one only when its stop cut an
        # exchange, which a slow build does more often. So it is not taken from step 4 but always tested,
        # on its own event: f first stops after its own commitment is durable and before the revoke_and_ack
        # that follows it goes out (S2), then restarts to stop after the status record its reconnection
        # writes, with no payment asked for.
        for t in [x for x in seen[f] if x != REC_STATUS] + [REC_STATUS]:
            n += 1
            name = "%s-crash-%08x" % (f, t)
            if t == REC_STATUS:
                crash_at(f, REC_CUT, "%s-cut-%08x" % (f, REC_CUT), n)
                jj = crash_at(f, t, name, None)
            else:
                jj = crash_at(f, t, name, n)
            key = "pa" if f == "payer" else "hc"
            state[key] = host_proc("host-after-%08x" % t, port=port) if f == "host" else \
                member_proc("payer-after-%08x" % t, "payer")
            restored(state[key], jj, "%s after a crash at 0x%08x" % (f, t))
            got = settled(60)
            check(got[0] == got[1] and got[2] == got[3] and got[0] + got[2] == FUND,
                  "5: after the crash at 0x%08x, both ends agree and every sat is there (%s)" % (t, got))
            now = got
    now = pay("5.end", 400, now)

    # 6. mixed journals. Kills js-whole-in-release; t20 kills js-secret-wrong-number and js-secret-not-written.
    stop_all()
    for f in ("payer", "host"):
        jj = dump(f)
        forms = {}
        for e in jj:
            if e[0] != "BTCH":
                continue
            for t, b in e[3]:
                if t in CHAN_TYPES | PAY_TYPES:
                    form, snap = snapshot(t, tlv(b))
                    forms.setdefault(form, set()).add(len(snap))
        check(set(forms) == {"whole", "sparse"} and forms["sparse"] <= {CHE_SIZE, PAY_SIZE},
              "T1.4 %s: the journal mixes whole and sparse records, every one of a struct's size (%s)" % (f, forms))
        t20(jj, f)
    t20(dump("payee"), "payee")

    # 8. the load's checks on records this build did not write
    forged(exe, work, logs, procs, member_args)

    # 9. CE-1's decoder of the layout before it (claim safety, #354; spec/journal.md 9.5):
    # LAYOUT-DECODER-TEST 0x54b92bdf05501937. A new member journals as the build before CE-1 did
    # (--test-layout-skew base: sparse channel snapshots of the base tag); this build then opens that journal,
    # restores each channel byte for byte as its newest record and holds the same balance on both ends. Step 4
    # opened whole journals (read as the base tag) through the same decoder.
    with open(LAYOUT_H) as fh:
        this_tag = int(re.search(r"#define GZ_LAYOUT_CHE UINT64_C\(0x([0-9a-f]{16})\)", fh.read()).group(1), 16)
    check(this_tag != CHE_BEFORE_CE1, "9: this build's channel layout is not the one before CE-1 (%016x)" % this_tag)
    state["hc"] = host_proc("host-9", port=port)
    po = member_proc("old", "old", ["--test-layout-skew", "base"])
    co = open_channel(po, "old", bytes([0x41]) * 32, 9, FUND, h=state["hc"])
    if not co:
        return
    want = (status(po, co).get("member_balance"), status(state["hc"], co).get("member_balance"))
    check(want == (str(FUND), str(FUND)), "9: the old build's channel, both ends (%s)" % (want,))
    po.stop()
    oj = dump("old")
    recs = [tlv(b) for e in oj if e[0] == "BTCH" for t, b in e[3] if t in CHAN_TYPES]
    tags = {sparse(f[16])[:2] for f in recs if 16 in f}
    check(len(recs) >= 1 and all(16 in f and 6 not in f for f in recs) and tags == {(CHE_BEFORE_CE1, CHE_OLD_SIZE)},
          "9: every channel record of the old build is sparse, of the layout before CE-1 (%d, %s)"
          % (len(recs), sorted("%016x/%d" % x for x in tags)))
    # The decoder is this build's alone (rev354d-a M2): a build whose channel tag alone differs (payments as this
    # build's) refuses the base-layout channel records, naming one. Kills cd-old-layout-any-build and
    # cd-chantag-skew-none.
    m = mismatch("old", ["--test-layout-skew", "chantag"], "chantag")
    check(m is not None and int(m.group(1), 16) in CHAN_TYPES and int(m.group(2), 16) == CHE_BEFORE_CE1 and
          int(m.group(4), 16) == this_tag ^ 1,
          "9: a build of another channel tag refuses the channel record of the layout before CE-1 (%s)"
          % (m.groups() if m else None,))
    pn = member_proc("old-this-build", "old")
    # Kills cd-old-sparse-refused and cd-old-decoded-as-new; the claim_delay asserted kills cd-pre-ce1-not-noted
    # and cd-restore-not-told (every state legacy, never the padding the old build left).
    restored(pn, oj, "this build over the journal of the build before CE-1", d=LEGACY_D)
    check(pn.find(r"start-version-mismatch|start-storage-corrupt")[0] is None,
          "9: this build opens it: no version mismatch, not corrupt")
    got = (status(pn, co).get("member_balance"), status(state["hc"], co).get("member_balance"))
    check(got == want, "9: the same balance on both ends after the reopen (%s, was %s)" % (got, want))

    # 10. The decoder of CE-1's layout, before the later versions of a taken-back member commitment were kept
    # (rev443g M-1; spec/journal.md 9.5): LAYOUT-DECODER-TEST 0xa5f3e7d937c62588. A new member journals as that
    # build did (--test-layout-skew held: sparse channel snapshots of CE-1's tag, 18,200 bytes); this build then
    # opens that journal, restores each channel as its newest record with no later version kept, each state with
    # the D it was saved under (never legacy: that layout had D), and holds the same balance on both ends.
    check(this_tag != CHE_BEFORE_HELD, "10: this build's channel layout is not CE-1's (%016x)" % this_tag)
    pn.stop()
    ph = member_proc("held", "held", ["--test-layout-skew", "held"])
    ch = open_channel(ph, "held", bytes([0x41]) * 32, 10, FUND, h=state["hc"])
    if not ch:
        return
    want = (status(ph, ch).get("member_balance"), status(state["hc"], ch).get("member_balance"))
    check(want == (str(FUND), str(FUND)), "10: the channel of the build before the versions were kept, both ends (%s)" % (want,))
    ph.stop()
    hj = dump("held")
    recs = [tlv(b) for e in hj if e[0] == "BTCH" for t, b in e[3] if t in CHAN_TYPES]
    tags = {sparse(f[16])[:2] for f in recs if 16 in f}
    check(len(recs) >= 1 and all(16 in f and 6 not in f for f in recs) and tags == {(CHE_BEFORE_HELD, CHE_OLD_SIZE)},
          "10: every channel record of that build is sparse, of CE-1's layout and length (%d, %s)"
          % (len(recs), sorted("%016x/%d" % x for x in tags)))
    # the decoder is this build's alone
    m = mismatch("held", ["--test-layout-skew", "chantag"], "chantag")
    check(m is not None and int(m.group(1), 16) in CHAN_TYPES and int(m.group(2), 16) == CHE_BEFORE_HELD and
          int(m.group(4), 16) == this_tag ^ 1,
          "10: a build of another channel tag refuses the channel record of CE-1's layout (%s)"
          % (m.groups() if m else None,))
    pn = member_proc("held-this-build", "held")
    restored(pn, hj, "this build over the journal of the build before the versions were kept")
    check(pn.find(r"start-version-mismatch|start-storage-corrupt")[0] is None,
          "10: this build opens it: no version mismatch, not corrupt")
    m = pn.find(r"node-log chan-resumed channel=\S+ .*restored=[0-9a-f]{16} high=\S+ d=(\S+) form=")[1]
    check(m is not None and LEGACY_D.split(",")[0] not in m.group(1).split(","),
          "10: its states keep the D they were saved under, none legacy (%s)" % (m.group(1) if m else None,))
    got = (status(pn, ch).get("member_balance"), status(state["hc"], ch).get("member_balance"))
    check(got == want, "10: the same balance on both ends after the reopen (%s, was %s)" % (got, want))


def forged(exe, work, logs, procs, member_args):
    src = os.path.join(work, "payer")
    jj = dump_journal(src, exe)
    s3 = [tlv(b) for e in jj if e[0] == "BTCH" for t, b in e[3] if t == 0x0005000c and 16 in tlv(b)]
    if not check(len(s3) >= 2, "8: the payer has two sparse S3s (%d)" % len(s3)):
        return
    f, prev = s3[-1], s3[-2]
    n = int.from_bytes(f[8], "big")

    def with_(**kw):
        g = dict(f)
        for k, v in kw.items():
            t = int(k[1:])
            if v is None:
                g.pop(t, None)
                if t == 10:
                    # The family label (field 11) is written only beside field 10 (spec/journal.md 9.5).
                    g.pop(11, None)
            else:
                g[t] = v
        return g
    # The control S3 holds penalties (field 10) and, beside them, field 11 = AX-1, the penalty family
    # (spec/safety-rule.md 3b; spec/journal.md 9.5). Kills ax-j-no-label and ax-j-wrong-label.
    if not check(10 in f and f.get(11) == b"\x00\x01",
                 "8: the last S3 holds penalties (field 10) and field 11 = AX-1 (%s)" % (f.get(11),)):
        return
    sec = f[22]
    flags = struct.unpack(">I", f[4])[0] & ~REC_S3
    not_s3 = with_(f4=struct.pack(">I", flags), f8=None, f10=None, f12=None, f22=None)
    # flip and previous kill js-secret-load-unchecked, long js-secret-len-unchecked, removed
    # js-sparse-without-secret, both-snapshots js-get-snap-both, other-n js-secret-n-unchecked, not-s3
    # js-secret-off-s3, even js-even-unknown-loaded.
    cases = [
        ("control", 0x0005000c, f, "start"),
        ("flip", 0x0005000c, with_(f22=bytes([sec[0] ^ 1]) + sec[1:]), "corrupt"),
        ("short", 0x0005000c, with_(f22=sec[:31]), "corrupt"),
        ("long", 0x0005000c, with_(f22=sec + b"\x00"), "corrupt"),
        ("previous", 0x0005000c, with_(f22=prev[22]), "corrupt"),
        ("removed", 0x0005000c, with_(f22=None), "corrupt"),
        ("both-snapshots", 0x0005000c, with_(f6=sparse(f[16])[2]), "corrupt"),
        ("n-control", 0x0005000c, with_(f10=None), "start"),
        ("other-n", 0x0005000c, with_(f10=None, f8=(n + 1).to_bytes(8, "big")), "corrupt"),
        ("not-s3-control", chan_rec_type(flags), not_s3, "start"),
        ("not-s3", chan_rec_type(flags), {**not_s3, 22: sec}, "corrupt"),
        ("odd", 0x0005000c, {**f, 23: b"\x01"}, "start"),
        ("even", 0x0005000c, {**f, 24: b"\x01"}, "version24"),
        # Field 11, the family of field 10's spends (spec/safety-rule.md 3b; journal.md 9.5). Absent alone: a record
        # written before the register, read as AX-1 (D-lblexc-4); kills ax-j-absent-refused. An unknown or a planned
        # family (AX-7): another version's record, field 11 named; kills ax-j-unknown-acted and ax-j-version-field.
        # Another family in code (AX-2), a label of the wrong length, or a label with no field 10 beside it:
        # corrupt; kills ax-j-corrupt-as-version, ax-j-len and ax-j-orphan.
        ("label-absent", 0x0005000c, {k: v for k, v in f.items() if k != 11}, "start"),
        ("label-unknown", 0x0005000c, {**f, 11: b"\x7e\x57"}, "version11"),
        ("label-planned", 0x0005000c, {**f, 11: b"\x00\x07"}, "version11"),
        ("label-other-family", 0x0005000c, {**f, 11: b"\x00\x02"}, "corrupt"),
        ("label-long", 0x0005000c, {**f, 11: b"\x00\x01\x00"}, "corrupt"),
        ("label-short", 0x0005000c, {**f, 11: b"\x01"}, "corrupt"),
        ("label-orphan", 0x0005000c, {**with_(f10=None), 11: f[11]}, "corrupt"),
    ]
    for why, typ, rec, want in cases:
        folder = "payer-f-%s" % why
        dst = os.path.join(work, folder)
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(src, dst)
        C.append_batch(os.path.join(dst, "journal.standin"), [(typ, enc_tlv(rec))])
        before = files(dst)
        p = Proc(folder, member_args(folder), logs, stdin=True)
        procs.append(p)
        if want == "start":
            ok = p.wait_for(r"start steps=\d+", timeout=30) is not None and \
                p.find(r"chan-resumed")[0] is not None and p.find(r"start-storage-corrupt")[0] is None
            check(ok, "8 %s: the record (0x%08x) loads and the start finishes" % (why, typ))
        elif want == "corrupt":
            m = p.wait_for(r"node-error engine=0x[0-9a-f]{4} status=corrupt", timeout=30)
            check(m is not None and p.wait_for(r"start-storage-corrupt", timeout=10) is not None,
                  "8 %s: the start stops as corrupt" % why)
            check(p.find(r"ready incarnation|start-version-mismatch|chan-resumed")[0] is None,
                  "8 %s: not ready, not a version mismatch, nothing resumed" % why)
        else:
            fld = int(want[len("version"):])
            m = p.wait_for(r"start-version-mismatch record=0x0005000c field=%d " % fld, timeout=30)
            code = p.stop(30)
            # Kills jw-stop-not-version (this stop lands while the journal's penalties are read).
            check(m is not None and code == EXIT_VERSION,
                  "8 %s: another version's record: version_mismatch naming field %d, exit %d (%s)"
                  % (why, fld, EXIT_VERSION, code))
            check(files(dst) == before, "8 %s: nothing touched" % why)
        p.stop()
        shutil.rmtree(dst, ignore_errors=True)


def t20(journal, who):
    """T2.0 (JOURNAL-COMPACTION.md 4.2, W2-0): every S3 carries field 22, the secret the counterparty's
    revocation of n carried: the snapshot's their_last_secret, and the secret of the point the counterparty
    gave for its commitment n (a their_pt entry of some snapshot of the channel; secret times G)."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                                    "tools"))
    import keys_ref as K  # the independent secp256k1 of tools/keys_ref.py
    points, s3 = {}, []
    for e in journal:
        if e[0] != "BTCH":
            continue
        for t, b in e[3]:
            if t not in CHAN_TYPES:
                continue
            f = tlv(b)
            snap = snapshot(t, f)[1]
            for i in range(4):   # their_pt: 4 entries of 88 bytes at 7376 (used, n, point, secret)
                ent = snap[7376 + 88 * i:7376 + 88 * (i + 1)]
                if ent[0]:
                    points[(f[2], int.from_bytes(ent[8:16], "little"))] = ent[16:49]
            if struct.unpack(">I", f[4])[0] & REC_S3 and 16 in f:   # by the flag (review B of #315, N1)
                s3.append((f, snap))
    good = 0
    for f, snap in s3:
        sec = f.get(22)
        n = int.from_bytes(f[8], "big")
        pt = points.get((f[2], n))
        if sec is not None and len(sec) == 32 and sec == snap[102:134] and pt is not None and \
                int.from_bytes(snap[176:184], "little") == n and \
                K.ser33(K.mul(int.from_bytes(sec, "big"))) == pt:
            good += 1
    check(len(s3) >= 2 and good == len(s3),
          "T2.0 %s: every sparse S3 (%d) carries field 22, the snapshot's revoked secret (other_revoked n) and the "
          "secret of the counterparty's point for n (%d good)" % (who, len(s3), good))


if __name__ == "__main__":
    sys.exit(main())
