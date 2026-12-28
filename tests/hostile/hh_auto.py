#!/usr/bin/env python3
"""HH-18, an automatic spend of an unregistered family (docs/design-2026-12/THREAT-MODEL-2.md 5.2;
spec/safety-rule.md 3b, AX-R1 and AX-R4; owner ruling 9). Built on tentative owner decisions (2026-12-07); to be
compared with the owner's final answers.

    python3 -I hh_auto.py PATH_TO_GAZPACHO_TEST WORK_DIR

A restored (or forged) journal asks the member's program to act on an automatic pre-signed spend whose family the
register compiled into the build does not admit. gazpacho-test makes the folder: a host and a member with no key
store (as every release build), --no-chain, test commands. A channel opens and two update_fee rounds revoke the
host's commitments 0 and 1, so the member's journal holds two S3 records with their penalties.

  L. The label is carried: every S3 holding penalties (field 10) carries field 11 = AX-1 (the penalty family),
     big-endian, two bytes (journal.md 9.2).
  U. A copy of the folder with one S3 appended, the last one's penalties sound but field 11 an unknown label
     (0x7e57): the start stops as another version's record (start-version-mismatch, field 11), nothing is written
     but the incarnation entry, the keys drop, and the locked watcher reads the journal's penalties: one channel,
     two entries, ONE MISSED, the appended record refused for its family (version-penalties-refused
     reason=family field=11). Were the label not checked, the record would be read as the same entry loaded
     again: missed=0, and the start would not stop.
  P. The same with a registered but planned family, AX-7 (the LH-1 late ladder): refused the same way.
  W. The U record, then a second S3 whose field 11 is three bytes (00 01 00: AX-1 were only its first two read):
     the start stops at the first, and the locked watcher refuses both, the second as unreadable (field 0): two
     missed. Were field 11's length not checked, the second would be read as AX-1, the same entry again.

Exit 0 when every assert holds, 1 otherwise. Standard library only."""
import os
import re
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
import composite as C  # noqa: E402
import journal_sparse as JS  # noqa: E402
from gzp_harness import Checks, Proc, cmd, dump_journal, kill_all, passphrase_file  # noqa: E402

check = Checks()
FUND = 300000
S3 = 0x0005000c
AX_FIELD = 11
AX_PENALTY = 1
AX_LATE = 7
EXIT_VERSION = 9   # program/gzp.h GZP_EXIT_VERSION
# Review a L6 (fix round 1): the case once failed under parallel load. Every wait is for an event, never for a time;
# WAIT only bounds how long a loaded machine may take to reach it, so a wide bound loosens nothing. The old 10 s windows
# and the harness's 10 s stop (after which the process is killed, exit code None, its journal possibly cut) were the
# timing assumptions: a member slowed by a parallel build missed them.
WAIT = 180
NEW_SEGMENT = re.compile(r"diag/[0-9a-f]{16}\.gzt")


def folder_files(folder):
    out = {}
    for dp, _dn, fn in os.walk(folder):
        for f in fn:
            p = os.path.join(dp, f)
            rel = os.path.relpath(p, folder)
            # what every start writes (storage 6.3 step 5: the start counter; the unlock's attempts file; the lock),
            # as tests/program/version_watch.py leaves out
            if rel.startswith(("journal", "logs")) or rel in ("starts.gzs", "attempts.gza", "lock", "first-run.html"):
                continue
            with open(p, "rb") as fh:
                out[os.path.relpath(p, folder)] = fh.read()
    return out


def main():
    tst, work = (os.path.abspath(a) for a in sys.argv[1:3])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(tst, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("hh18_auto_unregistered", logs)


def run(tst, work, logs, procs):
    hfolder = os.path.join(work, "host")
    hc = Proc("host", [tst, "--data-dir", hfolder, "--role", "host", "--listen", "127.0.0.1:0", "--name", "hosthh18",
                       "--no-chain", "--no-interface", "--test-commands"], logs, stdin=True)
    procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})", timeout=WAIT)
    lp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)", timeout=WAIT)
    if not check(hk is not None and lp is not None, "the host starts"):
        return
    hkey, port = hk.group(1), lp.group(1)
    folder = os.path.join(work, "member")
    # the storage library's test floor: at full strength a slow build does not open the wallet (see hh_spender.py)
    pw = ["--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]

    def member(name, path=folder):
        p = Proc(name, [tst, "--data-dir", path, "--role", "member", "--name", "memberhh18", "--no-chain",
                        "--no-interface", "--test-commands", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + pw, logs, stdin=True)
        procs.append(p)
        return p

    mc = member("member")
    if not check(mc.wait_for(r"connected peer=", timeout=WAIT) is not None, "the member (no key store) connects"):
        return
    scope, index, cc = bytes([0x48]) * 32, struct.pack(">I", 3), struct.pack(">I", 9)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, cc)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark, timeout=WAIT)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})", timeout=WAIT).group(1)
    mark = mc.mark()
    mc.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    check(mc.wait_for(r"command-result .*status=200", start=mark, timeout=WAIT) is not None,
          "the member saves conditions with a fee cap")
    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(hkf["factory"])), (22, bp(hkf)), (30, struct.pack(">Q", FUND))))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mm, timeout=WAIT)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(mkf["factory"])), (22, bp(mkf)), (24, bytes.fromhex(mkf["K"])),
                (26, bytes.fromhex(mkf["payout"])), (30, struct.pack(">Q", FUND))))
    if not check(mo is not None, "the channel opens"):
        return
    chan = mo.group(1)
    for n, rate in ((0, 150), (1, 200)):
        ho = hc.wait_for(r"node-log chan-own channel=%s n=%d txid=" % (chan, n), start=hm, timeout=WAIT)
        if not check(ho is not None, "the host's own commitment %d is complete" % n):
            return
        mm = mc.mark()
        hc.send(cmd(C.CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", rate))))
        rv = mc.wait_for(r"node-log chan-revoked channel=%s n=%d txid=(\w+) penalties=(\d+)" % (chan, n), start=mm,
                         timeout=WAIT)
        if not check(rv is not None, "update_fee %d: the member holds the revocation of the host's commitment %d"
                     % (rate, n)):
            return
    check(mc.wait_for(r"node-log chan-signed-other channel=%s n=2 txid=" % chan, timeout=WAIT) is not None,
          "the host's commitment 2 is signed")
    time.sleep(0.5)
    check(mc.stop(timeout=WAIT) is not None and hc.stop(timeout=WAIT) is not None,
          "the member and the host stop by themselves, never killed mid-write")

    # L. the label is carried in the journal
    jb = dump_journal(folder, tst)
    s3 = [r for e in jb if e[0] == "BTCH" for r in e[3] if r[0] == S3]
    with_pen = [JS.tlv(r[1]) for r in s3 if 10 in JS.tlv(r[1])]
    check(len(with_pen) >= 2, "L: the member's journal holds the S3 records with penalties (%d)" % len(with_pen))
    check(all(f.get(AX_FIELD) == struct.pack(">H", AX_PENALTY) for f in with_pen),
          "L: every S3 with penalties carries field 11 = AX-1, the penalty family (%s)"
          % [f.get(AX_FIELD) for f in with_pen])

    # U and P: a restored journal naming an unregistered (U) or a planned (P) family
    unknown = struct.pack(">H", 0x7e57)
    for tag, labels, refused in (("U", [unknown], [("family", "11")]),
                                 ("P", [struct.pack(">H", AX_LATE)], [("family", "11")]),
                                 ("W", [unknown, b"\x00\x01\x00"], [("family", "11"), ("unreadable", "0")])):
        copy = os.path.join(work, "member-" + tag)
        shutil.copytree(folder, copy)
        recs = []
        for label in labels:
            f = dict(with_pen[-1])
            f[AX_FIELD] = label
            recs.append((S3, JS.enc_tlv(f)))
        C.append_batch(os.path.join(copy, "journal.standin"), recs)
        before, jbefore = folder_files(copy), dump_journal(copy, tst)
        a = member("member-" + tag, copy)
        sv = a.wait_for(r"start-version-mismatch record=0x([0-9a-f]{8}) field=(\d+) ", timeout=WAIT)
        check(sv is not None and sv.groups() == ("%08x" % S3, str(AX_FIELD)),
              "%s: the start stops as another version's record: the S3, field 11 (%s)"
              % (tag, sv.groups() if sv else None))
        kd = a.wait_for(r"version-mismatch keys-dropped wallet-unlocked=(\d) transport-key-zero=(\d)", timeout=WAIT)
        check(kd is not None and kd.groups() == ("0", "1"), "%s: the keys are dropped" % tag)
        vp = a.wait_for(r"version-penalties source=journal channels=(\d+) entries=(\d+) missed=(\d+)", timeout=WAIT)
        check(vp is not None and vp.groups() == ("1", "2", str(len(refused))),
              "%s: the locked watcher holds the two sound entries and counts each appended record missed (%s)"
              % (tag, vp.groups() if vp else None))
        # Kills ax-lw-label-any, ax-lw-reason and ax-lw-field (U, P); ax-lw-len (W: the second record unreadable).
        got, at = [], 0
        for _ in refused:   # the refusals in journal order
            i, m = a.find(r"version-penalties-refused reason=(\S+) field=(\d+)", start=at)
            got.append(m.groups() if m else None)
            at = i + 1 if m else at
        check(got == refused and a.count(r"version-penalties-refused") == len(refused),
              "%s: each appended record is refused, for its family or as unreadable, and only they (%s)" % (tag, got))
        time.sleep(0.5)
        code = a.stop(timeout=WAIT)
        check(code == EXIT_VERSION, "%s: a stop exits %d (%s)" % (tag, EXIT_VERSION, code))
        after, jafter = folder_files(copy), dump_journal(copy, tst)
        # With the trace on (the development default, spec/diagnostics.md 3.2) every run writes new segments of its
        # own under diag/ (9.1, 9.5), never the wallet's state: only such a NEW segment may appear. Every file that was
        # there, the trace's older segments and its key included, must still be byte for byte the same.
        after = {k: v for k, v in after.items() if k in before or not NEW_SEGMENT.fullmatch(k.replace(os.sep, "/"))}
        check(after == before, "%s: no file of the data folder but the journal changed (%s)"
              % (tag, sorted(k for k in set(before) | set(after) if before.get(k) != after.get(k))))
        check([e for e in jafter if e[0] == "BTCH"] == [e for e in jbefore if e[0] == "BTCH"],
              "%s: the journal gains no batch: nothing of the record is acted on" % tag)


if __name__ == "__main__":
    sys.exit(main())
