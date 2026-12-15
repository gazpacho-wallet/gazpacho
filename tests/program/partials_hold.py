#!/usr/bin/env python3
"""program_partials_hold (Slice 1 blocker C1; docs/notes/integration.md on the
integration branch, B17): a member whose partial signatures are out never
gives up the factory. A leave is refused while they are out; the host can
still fund the factory, and the member acks.

    python3 -I partials_hold.py PATH_TO_GAZPACHO_TEST WORK_DIR

One host and three AUTO members with a fixed tip (--tip, no chain), the
terms of program_signing with three seats. Member m1 drops every
round_complete it is sent (--test-drop-kind 74): its partial signatures are
out and the round cannot end on its side. Then the person asks m1 to leave
the lobby: refused now (409 too_late); the slot stays open, nothing is
aborted. m1 starts again without the drop: it acks, and the host reaches
Funding. Case 2, the pause (local-api.md 11.3, PR 55): m1 is paused while its
partial signatures are out: held for signing (202), the slot stays open, and
after a start without the drop m1 acks and the host reaches Funding. Every process is checked for no node-error, repair or fatal
line.

Case 2b (review A of PR 54, M-2): the same, but m1 locks once its partials
are out (--test-lock-after-drop) and unlocks again from its passphrase,
without the drop: while locked, the node's and the signing engine's memory
read zero (no gate secret, nonce or keypair kept); after the unlock a leave
is still refused, from the journal (C1), no round begins afresh (no new
nonces), m1 acks and the host reaches Funding.

Case 3 (the same review, the AT_JOIN path): an AT_JOIN member readies with
its passphrase, which opens its gate with the factory secret set, and locks
at once (--test-lock-after-command): while locked the node's and the
signing engine's memory read zero; after the unlock its gate is closed
(ready=0) and none of its rounds begins until it readies again; readied,
the lobby reaches Funding.

Case 4 (K1, BD2; reviews of #98, #115 and #141): m1 restored from its words
while its round is in flight (--test-restore-from, a copy of its sealed
journal as the backup). Then an ordinary start while the old seat is left
out, and another after the person tried to join the lobby again: at none of
them is anything derived or sent under the old epoch or the old round
resumed. The old round's exposure is Abandoned (reason 12) and followed until
it is Dead, so the person's rejoin is refused at once with
closed_seat_followed (safety-rule.md C7 "Closed seat", exit.md 3.4): no new
slot, nothing sent, and the old seat stays left out (its leave answered
seat_lost).
"""
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import dump_journal, kill_all  # noqa: E402
from lobby import LEAVE, World, cmd, parse_tlv, started, state  # noqa: E402
import signing  # noqa: E402

check = signing.check
TIP = signing.TIP
FUNDING = 4
ROUND_COMPLETE_KIND = 74
ROUND_ENDED, END_ABANDONED, REASON_STALE_EPOCH = 0x0002000e, 3, 12
API_PAUSE = 0x0d01


def leave_held(exe, work):
    name = "1 leave"
    w = World(exe, work, "case1")
    tick = ("--test-sign-tick-ms", "100")
    try:
        h = w.host("--tip", str(TIP), *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        t = signing.Terms(w.hkey, 900, target=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": w.member("m1", "--member-signing", "auto", "--tip", str(TIP),
                             "--test-drop-kind", str(ROUND_COMPLETE_KIND), *tick)}
        for n in ("m2", "m3"):
            ms[n] = w.member(n, "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        m1 = ms["m1"]
        check(m1.wait_for(r"test-drop kind=%d" % ROUND_COMPLETE_KIND, timeout=120) is not None,
              "%s: m1's partial signatures are out (the host's round_complete reached it, and was dropped)" % name)
        mk, hk = m1.mark(), h.mark()
        m1.send(cmd(LEAVE, (12, t.scope)))
        r = m1.wait_for(r"command-result id=\S+ status=(\d+)", timeout=10, start=mk)
        check(r is not None and r.group(1) == "409", "%s: a leave while partials are out: answered 409 (got %s)"
              % (name, r.group(1) if r else None))
        check(m1.count(r"too_late", start=mk) >= 1, "%s: the refusal says too_late" % name)
        time.sleep(2)
        check(m1.count(r"slot-closed scope=%s" % t.tag, start=mk) == 0, "%s: m1's slot stays open" % name)
        # What the host received: no leave (its seat count would drop: joined below 3), and its lobby goes on.
        check(h.count(r"lobby scope=%s\S* role=host state=\d+ joined=[012] " % t.tag, start=hk) == 0,
              "%s: the host received no leave: m1 is still seated" % name)
        check(h.count(r"slot-closed scope=%s" % t.tag) == 0, "%s: the host's lobby goes on" % name)
        m1.stop()
        m1 = w.member("m1", "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(started(m1), "%s: m1 starts again, without the drop" % name)
        # Right after the start, from the journal: still refused.
        mk2 = m1.mark()
        m1.send(cmd(LEAVE, (12, t.scope)))
        r2 = m1.wait_for(r"command-result id=\S+ status=(\d+)", timeout=10, start=mk2)
        check(r2 is not None and r2.group(1) == "409", "%s: a leave right after the restart: answered 409 (got %s)"
              % (name, r2.group(1) if r2 else None))
        check(m1.wait_for(r"sign-outcome scope=%s .*outcome=1 " % t.tag, timeout=90) is not None,
              "%s: m1 acks: Funding" % name)
        check(state(h, t, "host", FUNDING, timeout=60), "%s: the host reaches Funding: the factory is not abandoned" % name)
        check(m1.count(r"slot-closed scope=%s" % t.tag) == 0, "%s: m1's slot is still open after the restart" % name)
        w.clean(name)
    finally:
        kill_all(w.procs)


def pause_held(exe, work):
    name = "2 pause"
    w = World(exe, work, "case2")
    tick = ("--test-sign-tick-ms", "100")
    try:
        h = w.host("--tip", str(TIP), *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        t = signing.Terms(w.hkey, 900, target=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": w.member("m1", "--member-signing", "auto", "--tip", str(TIP),
                             "--test-drop-kind", str(ROUND_COMPLETE_KIND), *tick)}
        for n in ("m2", "m3"):
            ms[n] = w.member(n, "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        m1 = ms["m1"]
        check(m1.wait_for(r"test-drop kind=%d" % ROUND_COMPLETE_KIND, timeout=120) is not None,
              "%s: m1's partial signatures are out (the host's round_complete reached it, and was dropped)" % name)
        mk, hk = m1.mark(), h.mark()
        m1.send(cmd(API_PAUSE, (12, bytes([1]))))
        r = m1.wait_for(r"command-result id=\S+ status=(\d+)", timeout=10, start=mk)
        check(r is not None and r.group(1) == "202", "%s: a pause while partials are out: held for signing, 202 (got %s)"
              % (name, r.group(1) if r else None))
        time.sleep(2)
        check(m1.count(r"slot-closed scope=%s" % t.tag, start=mk) == 0, "%s: m1's slot stays open" % name)
        check(h.count(r"lobby scope=%s\S* role=host state=\d+ joined=[012] " % t.tag, start=hk) == 0,
              "%s: the host received no leave: m1 is still seated" % name)
        m1.stop()
        m1 = w.member("m1", "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(started(m1), "%s: m1 starts again, without the drop (still paused, held)" % name)
        check(m1.wait_for(r"sign-outcome scope=%s .*outcome=1 " % t.tag, timeout=90) is not None,
              "%s: m1 acks: Funding" % name)
        check(state(h, t, "host", FUNDING, timeout=60), "%s: the host reaches Funding: the factory is not abandoned" % name)
        w.clean(name)
    finally:
        kill_all(w.procs)


def lock_held(exe, work):
    name = "2b lock"
    w = World(exe, work, "case2")
    tick = ("--test-sign-tick-ms", "100")
    try:
        h = w.host("--tip", str(TIP), *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        t = signing.Terms(w.hkey, 900, target=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": w.member("m1", "--member-signing", "auto", "--tip", str(TIP),
                             "--test-drop-kind", str(ROUND_COMPLETE_KIND), "--test-lock-after-drop", *tick)}
        for n in ("m2", "m3"):
            ms[n] = w.member(n, "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        m1 = ms["m1"]
        check(m1.wait_for(r"test-lock after-drop", timeout=120) is not None,
              "%s: m1 locks with its partial signatures out" % name)
        z = m1.wait_for(r"locked-memory node-zero=(\d) sign-zero=(\d)", timeout=20)
        check(z is not None and z.group(1) == "1" and z.group(2) == "1",
              "%s: while locked the node's and the signing engine's memory read zero (%s)" % (name, z.group(0) if z else None))
        check(m1.wait_for(r"ready incarnation=2 ", timeout=60) is not None, "%s: the unlock starts m1's node again" % name)
        mk = m1.mark()
        m1.send(cmd(LEAVE, (12, t.scope)))
        r = m1.wait_for(r"command-result id=\S+ status=(\d+)", timeout=10, start=mk)
        check(r is not None and r.group(1) == "409", "%s: a leave after the unlock: answered 409, from the journal (got %s)"
              % (name, r.group(1) if r else None))
        check(m1.wait_for(r"sign-outcome scope=%s .*outcome=1 " % t.tag, timeout=90) is not None,
              "%s: m1 acks: Funding" % name)
        check(m1.count(r"sign-begin scope=%s .*resume=0" % t.tag, start=mk) == 0,
              "%s: no round begins afresh after the unlock (no new nonces for it)" % name)
        check(state(h, t, "host", FUNDING, timeout=60), "%s: the host reaches Funding" % name)
        w.clean(name)
    finally:
        kill_all(w.procs)


def at_join_lock(exe, work):
    import lobby
    name = "3 at-join lock"
    w = World(exe, work, "case3")
    tick = ("--test-sign-tick-ms", "100")
    try:
        h = w.host("--tip", str(TIP), *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        t = signing.Terms(w.hkey, 900, target=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {n: w.member(n, "--member-signing", "auto", "--tip", str(TIP), *tick) for n in ("m1", "m2")}
        # Its 2nd command answered 200 is the ready (the 1st, the join).
        ms["m3"] = w.member("m3", "--member-signing", "at-join", "--tip", str(TIP), "--test-lock-after-command", "2", *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        # m3 alone first: its ready and lock come while the lobby cannot run a check (one seat of three).
        # Were m1 and m2 seated and ready already, the host's check could reach m3 between its ready and
        # its lock (the lock comes at m3's next loop turn, after the network's input of that turn): m3
        # would answer it with its gate open, be chosen, and be unable to sign once locked (its secret
        # wiped), the attempt failed and m3 left out of the next check (PR 258's clang ASan run).
        w.join(ms["m3"], t)
        m3 = ms["m3"]
        check(m3.wait_for(r"lobby scope=%s role=member state=\d+ seat=\d+ joined=1" % t.tag, timeout=30) is not None,
              "%s: the AT_JOIN member is seated" % name)
        m3.send(cmd(lobby.READY, (12, t.scope), (14, bytes([1])), (16, lobby.th("gazpacho/terms/current", t.current))))
        i_lock = m3.index_of(r"test-lock after-drop", timeout=30)
        check(i_lock is not None, "%s: readied with the passphrase, it locks" % name)
        z = m3.wait_for(r"locked-memory node-zero=(\d) sign-zero=(\d)", timeout=20)
        check(z is not None and z.group(1) == "1" and z.group(2) == "1",
              "%s: while locked the node's and the signing engine's memory read zero (%s)" % (name, z.group(0) if z else None))
        check(m3.wait_for(r"ready incarnation=2 ", timeout=60) is not None, "%s: the unlock starts its node again" % name)
        # From the lock on: every line after it is the new incarnation's (a mark taken after the wait could
        # already be past the line, read in the same burst as "ready").
        mk = i_lock + 1 if i_lock is not None else m3.mark()
        check(m3.wait_for(r"lobby scope=%s role=member state=1 .*ready=0" % t.tag, timeout=30, start=mk) is not None,
              "%s: after the unlock its gate is closed: not ready" % name)
        # Now the two AUTO members: seated and ready, the lobby's minimum met but for m3, whose gate is closed.
        hk = h.mark()
        for n in ("m1", "m2"):
            w.join(ms[n], t)
        check(h.wait_for(r"lobby scope=%s role=host state=1 joined=3 ready=2\b" % t.tag, timeout=30, start=hk) is not None,
              "%s: m1 and m2 seated and ready, m3 not counted ready" % name)
        time.sleep(3)
        check(m3.count(r"sign-begin scope=%s" % t.tag, start=mk) == 0,
              "%s: none of its rounds begins before it readies again (no key used)" % name)
        m3.send(cmd(lobby.READY, (12, t.scope), (14, bytes([1])), (16, lobby.th("gazpacho/terms/current", t.current))))
        check(state(h, t, "host", FUNDING, timeout=180), "%s: readied again, the lobby reaches Funding" % name)
        w.clean(name)
    finally:
        kill_all(w.procs)


def journal_file(w, who):
    """The member's journal file: the sealed journal (journal.gzj), or the stand-in's GZJSTAND file."""
    stand = None
    for root, _, files in os.walk(os.path.join(w.work, who)):
        for f in files:
            path = os.path.join(root, f)
            if f == "journal.gzj":
                return path
            with open(path, "rb") as fh:
                if fh.read(8) == b"GZJSTAND":
                    stand = path
    return stand


def abandoned_at_restore(w, who):
    """The round_ended records of a stopped member's journal that say Abandoned, reason 12 (BD2: its seat's
    epoch replaced by a restore while the round was unresolved; journal.md round_ended)."""
    n = 0
    for e in dump_journal(os.path.join(w.work, who), w.exe):
        if e[0] != "BTCH":
            continue
        for typ, b in e[3]:
            if typ != ROUND_ENDED:
                continue
            f = dict(parse_tlv(b))
            n += f.get(4, b"")[:1] == bytes([END_ABANDONED]) and f.get(6) == REASON_STALE_EPOCH.to_bytes(2, "big")
    return n


def restore_mid_round(exe, work):
    """Case 4, K1 (BD2; review A of #98, M1): m1 restored from its words while its round is in flight (its
    partial signatures out, the host's round_complete dropped). The restored node has a new epoch: the
    old seat's round is dropped before the signing engine resumes. No secret of the old epoch is derived,
    no nonce made, nothing sent for the lobby (no resend of the round's saved messages either), and the
    person is told the seat was lost."""
    name = "4 restore mid-round"
    w = World(exe, work, "case4")
    tick = ("--test-sign-tick-ms", "100")
    try:
        h = w.host("--tip", str(TIP), *tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return
        t = signing.Terms(w.hkey, 900, target=3)
        w.open(h, t)
        check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "%s: the lobby opens" % name)
        ms = {"m1": w.member("m1", "--member-signing", "auto", "--tip", str(TIP), "--test-log-sends", "1",
                             "--test-drop-kind", str(ROUND_COMPLETE_KIND), *tick)}
        for n in ("m2", "m3"):
            ms[n] = w.member(n, "--member-signing", "auto", "--tip", str(TIP), *tick)
        check(all(started(m) for m in ms.values()), "%s: three members start" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        m1 = ms["m1"]
        check(m1.wait_for(r"test-drop kind=%d" % ROUND_COMPLETE_KIND, timeout=120) is not None,
              "%s: m1's round is in flight (partials out, the host's round_complete dropped)" % name)
        # e0: the epoch m1's round runs under, the last key_epoch line before the stop
        e0 = None
        for line in list(m1.lines):
            mm = re.search(r"key-epoch seq=\d+ epoch=([0-9a-f]{8})", line)
            if mm:
                e0 = mm.group(1)
        check(e0 is not None, "%s: m1's epoch before the restore is known" % name)
        check(m1.count(r"key-secret epoch=%s" % e0) >= 1, "%s: m1 derived its keys for the round (the control)" % name)
        m1.stop()
        src = journal_file(w, "m1")
        check(src is not None, "%s: m1's journal is found" % name)
        if not src or not e0:
            return
        words = os.path.join(w.work, "m1-words.jrn")
        shutil.copyfile(src, words)                       # the backup: the journal as it stands (the device keeps its guard file)
        flags = ("--member-signing", "auto", "--tip", str(TIP), "--test-log-sends", "1") + tick

        def quiet(m, when, barrier_scope):
            """After a window of several signing ticks and lobby timers, a positive barrier (a leave the node
            answers), then nothing of the old epoch in this process's whole run."""
            time.sleep(5)
            mk = m.mark()
            m.send(cmd(LEAVE, (12, barrier_scope)))
            check(m.wait_for(r"command-result id=\S+ status=\d+", timeout=10, start=mk) is not None,
                  "%s, %s: the node answers after the window (the barrier)" % (name, when))
            check(m.count(r"key-secret epoch=%s" % e0) == 0, "%s, %s: no secret derived under the old epoch" % (name, when))
            check(m.count(r"test-send kind=\d+ scope=%s" % t.tag) == 0,
                  "%s, %s: nothing sent for the lobby: no nonce, partial, ack or resend" % (name, when))
            check(m.count(r"start-resend") == 0, "%s, %s: nothing resent at the start" % (name, when))
            check(m.count(r"sign-(begin|outcome|refused) scope=%s" % t.tag) == 0,
                  "%s, %s: the old round is not resumed" % (name, when))

        def rejoin_refused(m, when):
            """The person joins the lobby again while the old seat's round is followed (Abandoned at the
            restore, reason 12, until it is Dead): refused at once with closed_seat_followed, not taken and
            then left unready under the watch budget (reviews A and B of #141, M1). No new slot, nothing sent
            for the lobby, and the old seat stays the lobby's, left out (its leave answered seat_lost)."""
            mk_j = m.mark()
            w.join(m, t)
            rj = m.wait_for(r"command-result id=\S+ status=(\d+) error=(\S+)", timeout=10, start=mk_j)
            check(rj is not None and rj.group(1) == "409" and rj.group(2) == "closed_seat_followed",
                  "%s, %s: the person's rejoin is refused, told closed_seat_followed (got %s %s)"
                  % (name, when, rj.group(1) if rj else None, rj.group(2) if rj else None))
            time.sleep(1)
            check(m.count(r"slot-opened scope=%s .*role=member" % t.tag, start=mk_j) == 0,
                  "%s, %s: no new slot for the lobby" % (name, when))
            check(m.count(r"test-send kind=\d+ scope=%s" % t.tag, start=mk_j) == 0,
                  "%s, %s: nothing sent for the lobby after the refused rejoin" % (name, when))
            mk_l = m.mark()
            m.send(cmd(LEAVE, (12, t.scope)))
            rl = m.wait_for(r"command-result id=\S+ status=(\d+) error=(\S+)", timeout=10, start=mk_l)
            check(rl is not None and rl.group(1) == "409" and rl.group(2) == "seat_lost",
                  "%s, %s: the old seat is still left out: its leave answered seat_lost (got %s %s)"
                  % (name, when, rl.group(1) if rl else None, rl.group(2) if rl else None))

        # A: the restored start
        m1 = w.member("m1", *flags, "--test-restore-from", words)
        check(started(m1), "%s: m1 starts again, restored from its words" % name)
        r = m1.wait_for(r"restore-batch seq=\d+ epoch=([0-9a-f]{8})", timeout=10)
        check(r is not None and r.group(1) != e0, "%s: the restore draws a new epoch" % name)
        check(m1.wait_for(r"lobby-left-out scope=%s\S* .*why=stale_epoch" % t.tag, timeout=20) is not None,
              "%s: the old seat is left out, the person told (why=stale_epoch)" % name)
        quiet(m1, "restored start", t.scope)
        # B: an ordinary start while the seat is still left out (review A of #115, H1)
        m1.stop()
        m1 = w.member("m1", *flags)
        check(started(m1), "%s: m1 starts again (no restore), the seat still left out" % name)
        check(m1.wait_for(r"lobby-left-out scope=%s\S* .*why=stale_epoch" % t.tag, timeout=20) is not None,
              "%s: the old seat is left out again" % name)
        quiet(m1, "start after the restore", t.scope)
        check(m1.count(r"restore-batch") == 0, "%s: an ordinary start: no restore batch, the epoch kept" % name)
        rejoin_refused(m1, "start after the restore")
        m1.stop()
        # The old round's end, saved at the restored start (it is what the refusal rests on, and what a later start
        # reads): Abandoned, reason 12
        ab = abandoned_at_restore(w, "m1")
        check(ab >= 1, "%s: m1's journal holds the old round's end: Abandoned, reason 12 (%d)" % (name, ab))
        # C: an ordinary start after the refused rejoin: the old seat is left out again, nothing of the old epoch
        # derived or sent, and the rejoin still refused (the old round is still followed)
        m1 = w.member("m1", *flags)
        check(started(m1), "%s: m1 starts again after the refused rejoin" % name)
        check(m1.wait_for(r"lobby-left-out scope=%s\S* .*why=stale_epoch" % t.tag, timeout=20) is not None,
              "%s: the old seat is left out once more" % name)
        quiet(m1, "start after the refused rejoin", bytes([0x5a]) * 32)
        check(m1.count(r"restore-batch") == 0, "%s, start after the refused rejoin: no restore batch, the epoch kept" % name)
        rejoin_refused(m1, "start after the refused rejoin")
        m1.stop()
        ab2 = abandoned_at_restore(w, "m1")
        check(ab2 == ab, "%s: a later start saves no second end for the old round (%d, then %d)" % (name, ab, ab2))
        w.clean(name)
    finally:
        kill_all(w.procs)


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    os.makedirs(work, exist_ok=True)
    leave_held(exe, work)
    pause_held(exe, work)
    lock_held(exe, work)
    at_join_lock(exe, work)
    restore_mid_round(exe, work)
    return check.result("partials_hold", work)


if __name__ == "__main__":
    sys.exit(main())
