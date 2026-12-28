#!/usr/bin/env python3
"""HH-22, a second spender named to cancel a penalty (docs/design-2026-12/THREAT-MODEL-2.md 5.2; spec/channel.md
10.4 "A second spender"; spec/exit.md 5.4). Built on tentative owner decisions (2026-12-07); to be compared with
the owner's final answers.

    python3 -I hh_spender.py PATH_TO_GAZPACHO_TEST WORK_DIR [CASE]

The host has published a revoked commitment and the member answers it with its penalties. A chain source that
lies (or a reorganisation race, or a double spend that lost) then names ANOTHER spender of the channel output.
The member's rule: a breach once recorded is given up only when another spender of that output is final, that is
confirmed CHP_BURY (6) deep; anything less changes nothing: the penalties go out at every tip and the revoked
commitment's outputs stay watched. Both are followed until one is final, and what is recorded survives a start.

gazpacho-test makes the folder: a host and a member with no key store, --no-chain, test commands (the test speaks
for the chain: "tip H", "chain-spend OUTPOINT VOUT SPENDER CONFIRMATIONS"). A channel opens and two update_fee
rounds revoke the host's commitments 0 and 1 (R0, R1); the host's commitment 2 is the latest. Each case runs on
its own copy of the member's folder, the host stopped.

  lie       the reviewers' case (rev421c M-1, rev421d finding 1): R0 three deep, then a made-up spender at 0
            confirmations. Nothing is dropped: one resend at every tip to 1200, the to_local still watched (a
            stranger's spend of it 1 deep does not stop the resends; 6 deep ends the penalty, by=other).
  depths    the second spender at depth 1 to 5: nothing dropped. Back to 0 and R0 again: nothing dropped. At
            depth 6: the breach is dropped (the chain chose the other), nothing more is sent, and that survives a
            start. Then R0 again (a reorganisation): answered again.
  early     the second spender named before the breach has a confirmation: nothing dropped.
  three     R0, then R1 (revoked as well, unconfirmed), then the latest commitment: R0 and R1 are both answered at
            every tip; R1 six deep drops R0's watches and keeps its own.
  restart   R0 three deep, the lie, then a stop and a start with a silent chain: the breach is back from the
            journal (chan_spend field 11) before any report: its outputs watched, its penalties sent at the next
            tip.

Exit 0 when every assert holds, 1 otherwise. Standard library only."""
import os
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
WAIT = 180   # bounds how long a loaded machine may take to reach an event; every wait is for an event
BURY = 6     # core/node/internal.h CHP_BURY
MADE_UP = "7b" * 32
STRANGER = "cd" * 32
SPEND_BREACHES = 11   # chan_spend field 11 (spec/journal.md 9.2)


class World:
    """The stopped member's folder with two revoked host commitments, and what the cases need to speak of it."""

    def __init__(self, tst, work, logs, procs):
        self.tst, self.work, self.logs, self.procs = tst, work, logs, procs
        self.folder = os.path.join(work, "member")
        # The storage library's test floor, as gzp_harness adds when a test names no passphrase file: at the
        # wallet's own 256 MiB x 3 a Debug build with sanitizers needs about 38 s for one unlock, and the program
        # stops a derivation at 42 s (sc_kdf.c), so on a shared machine the wallet did not open and no case ran.
        self.pw = ["--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
        self.n_sync = 0

    def member(self, name, path):
        # the host is stopped: the member keeps asking for it at a port nobody listens on
        p = Proc(name, [self.tst, "--data-dir", path, "--role", "member", "--name", "memberhh22", "--no-chain",
                        "--no-interface", "--test-commands", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (self.hkey, self.port)] + self.pw, self.logs, stdin=True)
        self.procs.append(p)
        return p

    def copy(self, case):
        path = os.path.join(self.work, "member-" + case)
        shutil.copytree(self.folder, path)
        return path

    def start(self, name, path):
        p = self.member(name, path)
        ok = p.wait_for(r"node-log chan-resumed channel=%s" % self.chan, timeout=WAIT) is not None
        check(ok, "%s: the member starts with its channel" % name)
        return p if ok else None

    def sync(self, p):
        """Every line sent so far has been carried out: a report on an outpoint nobody watches, in order."""
        self.n_sync += 1
        vout = 100000 + self.n_sync
        p.send("chain-spend %s %d %s 0" % ("ee" * 32, vout, "ee" * 32))
        return p.wait_for(r"test-chain-spend vout=%d confirmations=0" % vout, timeout=WAIT) is not None

    def funding_spent(self, p, spender, conf):
        mark = p.mark()
        p.send("chain-spend %s 0 %s %d" % (C.internal(self.funding), spender, conf))
        self.sync(p)
        return mark

    def out_spent(self, p, commitment, vout, spender, conf):
        mark = p.mark()
        p.send("chain-spend %s %d %s %d" % (C.internal(commitment), vout, spender, conf))
        self.sync(p)
        return mark

    def tips(self, p, heights):
        """The rungs sent again at each tip of `heights` (chan-penalty-again's sent), 0 for a tip with none."""
        out = []
        for h in heights:
            mark = p.mark()
            p.send("tip %d" % h)
            self.sync(p)
            _, m = p.find(r"node-log chan-penalty-again channel=%s sent=(\d+) tip=%d\b" % (self.chan, h), start=mark)
            out.append(int(m.group(1)) if m else 0)
        return out

    def breach(self, p, commitment, conf, what):
        """`commitment` reported as the channel output's spender; its to_local penalty's (txid, vout, rungs)."""
        mark = self.funding_spent(p, C.internal(commitment), conf)
        _, m = p.find(r"node-log chan-penalty channel=%s target=0 txid=(\w+) spends=%s:(\d+) " % (self.chan, commitment),
                      start=mark)
        rungs = p.count(r"node-log chan-penalty channel=%s target=0 txid=\w+ spends=%s:" % (self.chan, commitment),
                        start=mark)
        check(m is not None and rungs > 0, "%s: the revoked commitment is answered with its to_local penalty (%d rungs)"
              % (what, rungs))
        return (m.group(1), int(m.group(2)), rungs) if m else None

    def dropped(self, p, mark):
        return p.count(r"node-log chan-breach-dropped channel=%s" % self.chan, start=mark)

    def unwatched(self, p, commitment, vout, mark):
        return p.count(r"unwatch txid=%s vout=%d tx=0" % (C.internal(commitment), vout), start=mark)


def setup(w):
    hfolder = os.path.join(w.work, "host")
    hc = Proc("host", [w.tst, "--data-dir", hfolder, "--role", "host", "--listen", "127.0.0.1:0", "--name", "hosthh22",
                       "--no-chain", "--no-interface", "--test-commands"], w.logs, stdin=True)
    w.procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})", timeout=WAIT)
    lp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)", timeout=WAIT)
    if not check(hk is not None and lp is not None, "the host starts"):
        return False
    w.hkey, w.port = hk.group(1), lp.group(1)
    mc = w.member("member", w.folder)
    if not check(mc.wait_for(r"connected peer=", timeout=WAIT) is not None, "the member (no key store) connects"):
        return False
    scope, index, cc = bytes([0x49]) * 32, struct.pack(">I", 3), struct.pack(">I", 9)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, cc)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark, timeout=WAIT)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return False
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})", timeout=WAIT).group(1)
    mark = mc.mark()
    mc.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    check(mc.wait_for(r"command-result .*status=200", start=mark, timeout=WAIT) is not None,
          "the member saves conditions with a fee cap")
    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(w.hkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(hkf["factory"])), (22, bp(hkf)), (30, struct.pack(">Q", FUND))))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mm, timeout=WAIT)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(mkf["factory"])), (22, bp(mkf)), (24, bytes.fromhex(mkf["K"])),
                (26, bytes.fromhex(mkf["payout"])), (30, struct.pack(">Q", FUND))))
    if not check(mo is not None, "the channel opens"):
        return False
    w.chan, w.funding = mo.group(1), mo.group(2)
    w.revoked = []
    for n, rate in ((0, 150), (1, 200)):
        ho = hc.wait_for(r"node-log chan-own channel=%s n=%d txid=" % (w.chan, n), start=hm, timeout=WAIT)
        if not check(ho is not None, "the host's own commitment %d is complete" % n):
            return False
        mm = mc.mark()
        hc.send(cmd(C.CH_FEE, (12, bytes.fromhex(w.chan)), (14, struct.pack(">I", rate))))
        rv = mc.wait_for(r"node-log chan-revoked channel=%s n=%d txid=(\w+) penalties=(\d+)" % (w.chan, n), start=mm,
                         timeout=WAIT)
        if not check(rv is not None, "update_fee %d: the member holds the revocation of the host's commitment %d"
                     % (rate, n)):
            return False
        w.revoked.append(rv.group(1))
    lt = mc.wait_for(r"node-log chan-signed-other channel=%s n=2 txid=(\w+)" % w.chan, timeout=WAIT)
    if not check(lt is not None, "the host's commitment 2 is signed: the latest"):
        return False
    w.latest = lt.group(1)
    time.sleep(0.5)
    return check(mc.stop(timeout=WAIT) is not None and hc.stop(timeout=WAIT) is not None,
                 "the member and the host stop by themselves, never killed mid-write")


def breaches_recorded(w, path):
    """The txids of the latest chan_spend's field 11 (display order), None when the journal holds no chan_spend."""
    recs = [r for e in dump_journal(path, w.tst) if e[0] == "BTCH" for r in e[3] if r[0] == C.REC_CHAN_SPEND]
    if not recs:
        return None
    v = JS.tlv(recs[-1][1]).get(SPEND_BREACHES, b"")
    return [v[i:i + 32][::-1].hex() for i in range(0, len(v), 32)]


def case_lie(w):
    """The reviewers' case: one unconfirmed made-up spender against a breach three deep."""
    p = w.start("member-lie", w.copy("lie"))
    if p is None:
        return
    r0 = w.revoked[0]
    pen = None
    again = []
    for depth, h in ((1, 1000), (2, 1001), (3, 1002)):
        again += w.tips(p, [h])
        pen = w.breach(p, r0, depth, "lie, depth %d" % depth) or pen
    if pen is None:
        return
    _txid, vout, rungs = pen
    check(again == [0, rungs, rungs], "lie: before the lie the penalty's rungs go out again at each tip (%s)" % again)
    mark = w.funding_spent(p, MADE_UP, 0)
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0,
          "lie: an unconfirmed made-up spender of the channel output drops nothing: no chan-breach-dropped, the "
          "revoked to_local still watched")
    check(p.count(r"node-log chan-breach-kept channel=%s" % w.chan, start=mark) == 1,
          "lie: ... and it is said (chan-breach-kept)")
    heights = list(range(1003, 1013)) + [1050, 1100, 1143, 1144, 1145, 1199, 1200]
    sent = w.tips(p, heights)
    check(sent == [rungs] * len(heights),
          "lie: the penalty is sent again at every one of %d tips through 1200 (%s)" % (len(heights), sent))
    # the to_local is still watched: a stranger's spend of it is taken. One deep it ends nothing (not final):
    mark = w.out_spent(p, r0, vout, STRANGER, 1)
    sent = w.tips(p, [1201, 1202])
    check(sent == [rungs, rungs] and p.count(r"chan-penalty-done", start=mark) == 0,
          "lie: a stranger's spend of the to_local one deep does not end the resends (%s)" % sent)
    mark = w.out_spent(p, r0, vout, STRANGER, BURY)
    check(p.count(r"node-log chan-penalty-done channel=%s target=0 by=other" % w.chan, start=mark) == rungs and
          w.unwatched(p, r0, vout, mark) == 1,
          "lie: buried by the stranger (%d deep) the report reaches the member (each rung done, by=other): the "
          "to_local was watched to the end" % BURY)
    check(p.count(r"node-error") == 0, "lie: no node error")
    p.stop(timeout=WAIT)


def case_depths(w):
    """The second spender at every depth below the burial, at it, and the breach back."""
    path = w.copy("depths")
    p = w.start("member-depths", path)
    if p is None:
        return
    r0 = w.revoked[0]
    w.tips(p, [1000])
    pen = w.breach(p, r0, 3, "depths")
    if pen is None:
        return
    _txid, vout, rungs = pen
    h = 1001
    for depth in range(1, BURY):
        mark = w.funding_spent(p, MADE_UP, depth)
        sent = w.tips(p, [h])
        h += 1
        check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0 and sent == [rungs],
              "depths: another spender %d deep (below %d) drops nothing, the rungs go out at the next tip (%s)"
              % (depth, BURY, sent))
    # a reorganisation takes the other spender back to the mempool, then the revoked commitment is reported again
    mark = w.funding_spent(p, MADE_UP, 0)
    w.funding_spent(p, C.internal(r0), 4)
    sent = w.tips(p, [h, h + 1])
    h += 2
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0 and sent == [rungs, rungs],
          "depths: the other spender unconfirmed again, then the breach reported again: its watches never left (%s)"
          % sent)
    check(breaches_recorded(w, path) == [r0], "depths: the journal's latest chan_spend names the breach (field 11)")
    mark = w.funding_spent(p, MADE_UP, BURY)
    sent = w.tips(p, [h, h + 1])
    h += 2
    check(w.dropped(p, mark) == 1 and w.unwatched(p, r0, vout, mark) == 1 and sent == [0, 0],
          "depths: another spender %d deep is final: the breach is dropped, its to_local unwatched, nothing sent (%s)"
          % (BURY, sent))
    check(breaches_recorded(w, path) == [], "depths: ... and the journal's latest chan_spend names no breach")
    p.stop(timeout=WAIT)
    p = w.start("member-depths-2", path)
    if p is None:
        return
    w.sync(p)
    sent = w.tips(p, [h])
    h += 1
    check(sent == [0] and p.count(r"node-log chan-breach-resumed") == 0,
          "depths: after a start the dropped breach stays dropped (%s)" % sent)
    # a reorganisation below the burial brings the revoked commitment back: answered again
    again = w.breach(p, r0, 1, "depths, the breach back")
    sent = w.tips(p, [h])
    check(again is not None and again[0] == pen[0] and sent == [rungs],
          "depths: the revoked commitment back: the same penalty, sent at the next tip (%s)" % sent)
    check(p.count(r"node-error") == 0, "depths: no node error")
    p.stop(timeout=WAIT)


def case_early(w):
    """The second spender named before the breach has a confirmation."""
    p = w.start("member-early", w.copy("early"))
    if p is None:
        return
    r0 = w.revoked[0]
    w.tips(p, [1000])
    pen = w.breach(p, r0, 0, "early")
    if pen is None:
        return
    _txid, vout, rungs = pen
    mark = w.funding_spent(p, MADE_UP, 0)
    sent = w.tips(p, [1001])
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0 and sent == [rungs],
          "early: an unconfirmed second spender against an unconfirmed breach drops nothing (%s)" % sent)
    mark = w.funding_spent(p, MADE_UP, 1)
    sent = w.tips(p, [1002])
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0 and sent == [rungs],
          "early: ... nor does it one deep (%s)" % sent)
    w.breach(p, r0, 1, "early, the breach confirmed")
    sent = w.tips(p, [1003])
    check(sent == [rungs] and w.dropped(p, mark) == 0, "early: the breach confirms and is still answered (%s)" % sent)
    check(p.count(r"node-error") == 0, "early: no node error")
    p.stop(timeout=WAIT)


def case_three(w):
    """Three spenders: two revoked commitments and the latest one."""
    path = w.copy("three")
    p = w.start("member-three", path)
    if p is None:
        return
    r0, r1 = w.revoked
    w.tips(p, [1000])
    p0 = w.breach(p, r0, 2, "three, R0")
    mark = p.mark()
    p1 = w.breach(p, r1, 0, "three, R1")
    if p0 is None or p1 is None:
        return
    sent = w.tips(p, [1001])
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, p0[1], mark) == 0 and sent == [p0[2] + p1[2]],
          "three: a second revoked commitment, unconfirmed: both are answered, every rung of both at the next tip (%s)"
          % sent)
    check(sorted(breaches_recorded(w, path) or []) == sorted([r0, r1]),
          "three: the journal's latest chan_spend names both")
    mark = w.funding_spent(p, C.internal(w.latest), 1)
    sent = w.tips(p, [1002])
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, p0[1], mark) == 0 and w.unwatched(p, r1, p1[1], mark) == 0 and
          sent == [p0[2] + p1[2]],
          "three: a third spender (the latest commitment, one deep): nothing dropped (%s)" % sent)
    mark = w.funding_spent(p, C.internal(r1), BURY)
    sent = w.tips(p, [1003])
    check(w.dropped(p, mark) == 1 and w.unwatched(p, r0, p0[1], mark) == 1 and w.unwatched(p, r1, p1[1], mark) == 0 and
          sent == [p1[2]],
          "three: R1 %d deep is final: R0's watches go, R1's stay and its rungs are sent (%s)" % (BURY, sent))
    check(breaches_recorded(w, path) == [r1], "three: the journal's latest chan_spend names R1 only")
    check(p.count(r"node-error") == 0 and p.count(r"chan-watch-cap|chan-breach-full") == 0,
          "three: no node error, no watch refused")
    p.stop(timeout=WAIT)


def case_restart(w):
    """A stop and a start in the middle, the chain silent after it."""
    path = w.copy("restart")
    p = w.start("member-restart", path)
    if p is None:
        return
    r0 = w.revoked[0]
    w.tips(p, [1000])
    pen = w.breach(p, r0, 3, "restart")
    if pen is None:
        return
    _txid, vout, rungs = pen
    w.funding_spent(p, MADE_UP, 0)
    check(breaches_recorded(w, path) == [r0], "restart: after the lie the journal still names the breach")
    check(p.stop(timeout=WAIT) is not None, "restart: the member stops")
    p = w.start("member-restart-2", path)
    if p is None:
        return
    w.sync(p)
    check(p.count(r"node-log chan-breach-resumed channel=%s" % w.chan) == 1 and
          p.count(r"watch-outpoint txid=%s vout=%d depth=%d" % (C.internal(r0), vout, BURY)) >= 1,
          "restart: the breach is back from the journal before any report: its to_local watched again")
    sent = w.tips(p, [1300, 1301])
    check(sent == [rungs, rungs], "restart: its rungs are sent at the tips after the start, the chain silent (%s)" % sent)
    mark = w.funding_spent(p, MADE_UP, 0)
    sent = w.tips(p, [1302])
    check(w.dropped(p, mark) == 0 and sent == [rungs],
          "restart: the liar, the only voice after the start, still drops nothing (%s)" % sent)
    mark = w.out_spent(p, r0, vout, STRANGER, BURY)
    check(p.count(r"node-log chan-penalty-done channel=%s target=0 by=other" % w.chan, start=mark) == rungs,
          "restart: the to_local is watched: its burial by a stranger is reported (each rung done)")
    check(p.count(r"node-error") == 0, "restart: no node error")
    p.stop(timeout=WAIT)


CASES = {"lie": case_lie, "depths": case_depths, "early": case_early, "three": case_three, "restart": case_restart}


def main():
    tst, work = (os.path.abspath(a) for a in sys.argv[1:3])
    only = sys.argv[3] if len(sys.argv) > 3 else None
    if only is not None and only not in CASES:
        sys.exit("unknown case %s" % only)
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        w = World(tst, work, logs, procs)
        if setup(w):
            for name, fn in CASES.items():
                if only in (None, name):
                    fn(w)
    finally:
        kill_all(procs)
    return check.result("hh22_spender_lie", logs)


if __name__ == "__main__":
    sys.exit(main())
