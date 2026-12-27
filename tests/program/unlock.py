#!/usr/bin/env python3
"""program_unlock: the start order and the passphrase layer (S6; unlock.h).

    python3 -I unlock.py PATH_TO_GAZPACHO_TEST WORK_DIR

1. A new folder comes up with no wallet; the passphrase file sets it up
   (keys.gzk, guard.gzg, mark.gzm, starts.gzs, attempts.gza, journal.gzj),
   and only after the unlock does the node start and the host listen
   ("wallet state" before "ready" before "listening"). Nothing of the old
   stand-in key files is made. The passphrase is in no output line, in no
   file of the folder and on no command line.
2. Wrong passphrases are counted (storage 12.3, local-api.md 4.3): one try a
   second, five free, then the delay doubles; a try inside the delay is
   refused before any derivation and not counted; the right passphrase
   after the delay opens the wallet and clears the count.
3. A missing attempts file is the strictest state: refused for 15 minutes.
4. A damaged key file reads as a wrong passphrase (4.5) and opens nothing.
5. The release program, without the local interface, stays locked: no
   journal is made, nothing listens, it stops on SIGTERM.
8. No core dumps and no same-user ptrace (storage 8.3; review A of PR 54,
   M2): the running program's core limit is 0 (both builds) and it is not
   dumpable (gazpacho-test reports PR_GET_DUMPABLE; the release program's
   /proc files belong to root when the test does not run as root).
9. The passphrase check (CHECK, the fresh sign-in of local-api.md) compares
   the storage key, not the key file's public ids (storage 4.6; review B of
   PR 54, M1): a key file forged with this wallet's vault_id and another
   passphrase answers wrong, and is counted (two wrong in a row after one
   wrong check), never resetting the count; the right passphrase passes CHECK.
10. The attempt is counted before the passphrase is checked (storage 12.3):
   a power cut right after each of three wrong guesses (before anything
   else could be written) still leaves them counted.
12. A delay lasts its full length, across a second boundary too (storage
   12.3, found in PR 262): a wrong CHECK answered late in a second, then a
   second wrong CHECK just after the next second starts, under 1 s after the
   first: the attempts gate and begin refuse it and it is not counted (the
   delay's end, kept in whole seconds, is rounded up, not down). And the
   rearm (review of PR 271, M-2): a wrong CHECK whose derivation is held so
   that its answer lands in the second after its begin; a second wrong CHECK
   under 1 s after that answer, but after the delay counted from the begin, is
   refused and not counted: the delay runs again from the answer, in ms.
"""
import os
import re
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, TEST_PASSPHRASE, can_connect, free_port, kill_all  # noqa: E402

check = Checks()


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    release = sys.argv[3] if len(sys.argv) > 3 else None
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    folder = os.path.join(work, "host")
    wrong = os.path.join(work, "wrong-pass")
    with open(wrong, "w") as f:
        f.write("not the passphrase of this wallet at all")
    os.chmod(wrong, 0o600)
    procs = []
    runs = [0]

    def start(*extra, name="host"):
        runs[0] += 1
        port = free_port()
        p = Proc("%s-%d" % (name, runs[0]), [exe, "--data-dir", folder, "--role", "host", "--name", "h",
                                            "--listen", "127.0.0.1:%d" % port, "--no-chain", "--no-interface"]
                 + list(extra), logs)
        procs.append(p)
        return p, port

    def attempt(passfile):
        """One start with this passphrase file: (exit code or None if it started, result line)."""
        p, _ = start("--test-passphrase-file", passfile, "--test-kdf-floor")
        m = p.wait_for(r"unlock op=\w+ status=(\w+) wrong_in_row=(\d+) attempts_left=(\d+) retry_after_s=(\d+)")
        if m and m.group(1) == "ok":
            p.wait_for(r"ready incarnation=")
            p.stop()
            return None, m
        return p.exit_code(timeout=30), m

    try:
        # 1. Set-up, the start order, no stand-in key files, the passphrase nowhere.
        p, port = start()
        i_state = p.index_of(r"wallet state=none")
        i_ok = p.index_of(r"unlock op=create status=ok")
        i_ready = p.index_of(r"ready incarnation=")
        i_listen = p.index_of(r"listening address=")
        check(None not in (i_state, i_ok, i_ready, i_listen) and i_state < i_ok < i_ready < i_listen,
              "1: no wallet, then set-up, then the node, then listening")
        check(can_connect(port), "1: the host listens once unlocked")
        cmdline = open("/proc/%d/cmdline" % p.p.pid, "rb").read()
        check(_core_limit(p.p.pid) == ("0", "0"), "8: the core limit is 0 (%s)" % (_core_limit(p.p.pid),))
        check(p.find(r"process dumpable=0 core=0")[0] is not None, "8: the program is not dumpable")
        check(TEST_PASSPHRASE.encode() not in cmdline, "1: the passphrase is not on the command line")
        p.stop()
        files = sorted(os.listdir(folder))
        for f in ("keys.gzk", "guard.gzg", "mark.gzm", "starts.gzs", "attempts.gza", "journal.gzj"):
            check(f in files, "1: set-up made " + f)
        for f in ("transport.key", "wallet-seed.standin", "journal.standin", "starts.standin"):
            check(f not in files, "1: no stand-in file " + f)
        # Every file under the folder, the diagnostic trace's diag/ included.
        every = [os.path.relpath(os.path.join(d, n), folder) for d, _, ns in os.walk(folder) for n in ns]
        check(any(f.startswith("diag" + os.sep) for f in every) or not os.path.isdir(os.path.join(folder, "diag")),
              "1: the scan reaches the files of diag/ when it exists")
        leaked = [f for f in every if TEST_PASSPHRASE.encode() in open(os.path.join(folder, f), "rb").read()]
        check(not leaked, "1: the passphrase is in no file of the folder %s" % leaked)
        out = "".join(open(os.path.join(logs, n)).read() for n in os.listdir(logs))
        check(TEST_PASSPHRASE not in out, "1: the passphrase is in no output line")
        for f in ("keys.gzk", "guard.gzg", "mark.gzm", "starts.gzs", "journal.gzj"):
            check(os.stat(os.path.join(folder, f)).st_mode & 0o077 == 0, "1: %s closed to others" % f)

        # 2. Wrong passphrases: counted, then delayed; one inside the delay is not counted.
        # Each try at once after the last: one that comes inside the delay is
        # busy and leaves the count alone; one after it (a slow start, under
        # a sanitizer, can outlast a 1 s delay) is counted. Until seven are
        # counted, so that a 4 s delay certainly catches a try inside it.
        seen, prev, busy, steps = [], 0, 0, 0
        while prev < 7 and steps < 40:
            steps += 1
            code, m = attempt(wrong)
            if not check(code == 8 and m is not None, "2: try %d refused (%s)" % (steps, m.group(0) if m else None)):
                break
            st, n = m.group(1), int(m.group(2))
            if st == "busy":
                busy += 1
                check(n == prev, "2: a try inside the delay is refused and not counted (%s)" % m.group(0))
                time.sleep(int(m.group(4)) + 0.2)
            else:
                check(st == "wrong" and n == prev + 1, "2: wrong passphrase %d counted (%s)" % (prev + 1, m.group(0)))
                seen.append((int(m.group(3)), int(m.group(4))))
                prev = n
        check(busy >= 1, "2: %d tries inside the delay, each refused and not counted" % busy)
        check([a for a, _ in seen] == [4, 3, 2, 1, 0, 0, 0], "2: attempts left 4, 3, 2, 1, 0, 0, 0: %s" % seen)
        # The delay after each: 1 s for the first five, then 2 and 4 s. Its end is
        # kept in whole seconds, rounded up (storage 12.3), so the seconds told
        # right after the answer are the delay or the delay + 1, never fewer.
        check(len(seen) == 7 and all(d <= r <= d + 1 for (_, r), d in zip(seen, (1, 1, 1, 1, 1, 2, 4))),
              "2: past five the delay doubles (1, 1, 1, 1, 1, 2, 4 s; told rounded up): %s" % seen)
        time.sleep((seen[-1][1] if seen else 1) + 0.2)
        code, m = attempt(_pass_file())
        check(code is None and m and m.group(1) == "ok", "2: the right passphrase opens the wallet after the delay")
        code, m = attempt(wrong)
        check(code == 8 and m and m.group(1) == "wrong" and int(m.group(2)) == 1,
              "2: the count starts again after a right one (%s)" % (m.group(0) if m else None))
        time.sleep(1.2)

        # 10. A power cut after each wrong guess: still counted.
        for i in range(3):
            p, _ = start("--test-passphrase-file", wrong, "--test-kdf-floor", "--test-cut-after-derive")
            cm = p.wait_for(r"test-cut after-derive|unlock op=\w+ status=\w+.*", timeout=60)
            check(cm is not None and cm.group(0).startswith("test-cut"),
                  "10: guess %d cut after the derivation (%s)" % (i + 1, cm.group(0) if cm else None))
            p.exit_code(timeout=30)
            time.sleep(1.2)
        code, m = attempt(wrong)
        check(code == 8 and m is not None and m.group(1) == "wrong" and int(m.group(2)) == 5,
              "10: three guesses cut by power are still counted (wrong_in_row %s, 5 expected)" %
              (m.group(2) if m else None))
        time.sleep(1.2)

        # 3. A missing attempts file is the strictest state.
        os.unlink(os.path.join(folder, "attempts.gza"))
        code, m = attempt(_pass_file())
        check(code == 8 and m and m.group(1) == "busy" and int(m.group(4)) >= 890,
              "3: a missing attempts file refuses for 15 minutes (%s)" % (m.group(0) if m else None))

        # 4. A damaged key file opens nothing (a fresh folder, set up again).
        shutil.rmtree(folder)
        code, m = attempt(_pass_file())
        check(code is None, "4: a new wallet is set up")
        kf = os.path.join(folder, "keys.gzk")
        with open(kf, "r+b") as f:
            f.seek(300)
            b = f.read(1)
            f.seek(300)
            f.write(bytes([b[0] ^ 1]))
        time.sleep(1.1)
        code, m = attempt(_pass_file())
        check(code == 8 and m and m.group(1) in ("wrong", "storage_failed"),
              "4: a damaged key file is refused (%s)" % (m.group(0) if m else None))
        check(not os.path.exists(os.path.join(folder, "restore.gzr")), "4: nothing written by the refusal")

        # 6. Reveal and the words check (storage 9.2): statuses only, never a word.
        shutil.rmtree(folder)
        p, _ = start("--test-passphrase-file", _pass_file(), "--test-kdf-floor", "--test-reveal-check")
        ok = p.wait_for(r"test-reveal wrong status=(\w+) words=(\d+)", timeout=60)
        check(p.find(r"test-reveal status=ok words=24")[0] is not None, "6: the 24 words are revealed")
        check(p.find(r"test-words-check right status=ok")[0] is not None, "6: three right words at their positions: ok")
        check(p.find(r"test-words-check changed status=words_differ")[0] is not None,
              "6: one word changed: words_differ")
        check(ok is not None and ok.group(1) == "wrong" and ok.group(2) == "0",
              "6: a wrong passphrase reveals nothing and is counted wrong")
        p.stop()

        # 7. seed() (unlock.h, for P8): -1 while locked with the buffer untouched,
        #    0 and the seed once unlocked, -2 with the buffer wiped on a storage
        #    fault; and no line holds a seed's 128 hex digits.
        time.sleep(1.2)
        p, _ = start("--test-passphrase-file", _pass_file(), "--test-kdf-floor", "--test-seed-check")
        f = p.wait_for(r"test-seed fault rc=(-?\d+) wiped=(\d)", timeout=60)
        lk = p.find(r"test-seed locked rc=(-?\d+) untouched=(\d)")[1]
        ul = p.find(r"test-seed unlocked rc=(-?\d+) filled=(\d)")[1]
        check(lk is not None and lk.group(1) == "-1" and lk.group(2) == "1", "7: locked: -1, the buffer untouched")
        check(ul is not None and ul.group(1) == "0" and ul.group(2) == "1", "7: unlocked: 0 and the seed")
        check(f is not None and f.group(1) == "-2" and f.group(2) == "1", "7: a storage fault: -2, the buffer wiped")
        p.stop()
        out = "".join(open(os.path.join(logs, n)).read() for n in os.listdir(logs))
        check(re.search(r"[0-9a-f]{128}", out) is None, "7: no output line holds 64 bytes in hex")

        # 9. A forged key file with this wallet's vault_id: CHECK says wrong.
        time.sleep(1.2)
        p, _ = start("--test-passphrase-file", _pass_file(), "--test-kdf-floor", "--test-check-forged")
        fg = p.wait_for(r"test-check forged status=(\S+) wrong_in_row=(\d+)", timeout=90)
        wr = p.find(r"test-check wrong status=(\S+)")[1]
        rt = p.find(r"test-check right status=(\S+) wrong_in_row=(\d+)")[1]
        bd = p.wait_for(r"test-begin-in-delay status=(\S+) before=(\d+) after=(\d+)", timeout=60)
        df = p.wait_for(r"test-deferred-finish right status=(\S+)", timeout=30)
        check(df is not None and df.group(1) == "ok",
              "9: a wrong answer's delay runs from the answer, not from a late finish: the next try is checked (%s)"
              % (df.group(0) if df else None))
        check(bd is not None and bd.group(1) == "busy" and bd.group(2) == bd.group(3) and bd.group(2) != "0",
              "9: begin itself refuses a try inside the delay, not counted (review A's L3; %s)" % (bd.group(0) if bd else None))
        check(rt is not None and rt.group(1) == "ok" and rt.group(2) == "0",
              "9: the right passphrase passes CHECK and clears the count (%s)" % (rt.group(0) if rt else None))
        check(wr is not None and wr.group(1) == "wrong", "9: a wrong passphrase: CHECK says wrong")
        check(fg is not None and fg.group(1) == "wrong",
              "9: a forged key file with this wallet's vault_id: CHECK says wrong (%s)" % (fg.group(0) if fg else None))
        check(fg is not None and fg.group(2) == "2", "9: and it is counted, not reset (%s)" % (fg.group(0) if fg else None))
        p.stop()

        # 12. Two wrong answers never under the stated delay apart, across a second boundary.
        # A fresh wallet: case 9 left this folder's key file forged.
        shutil.rmtree(folder)
        # On the injected clock (--test-manual-clock, test build only): each
        # round's moments are exactly the ones it asks for, so a loaded runner
        # can no longer spoil all of them; the derivation itself is real.
        p, _ = start("--test-passphrase-file", _pass_file(), "--test-kdf-floor", "--test-delay-boundary",
                     "--test-manual-clock")
        db = p.wait_for(r"test-delay-boundary (untimed|first=(\S+) n=(\d+) gate=(\S+) begin=(\S+) after=(\d+) "
                        r"apart_ms=(\d+) crossed=(\d))", timeout=90)
        check(db is not None and db.group(1) != "untimed" and db.group(2) == "wrong" and int(db.group(3)) >= 1
              and db.group(8) == "1" and int(db.group(7)) < 1000,
              "12: a wrong CHECK late in a second, a second one after the boundary under 1 s later (%s)"
              % (db.group(0) if db else None))
        check(db is not None and db.group(4) == "busy" and db.group(5) == "busy" and db.group(6) == db.group(3),
              "12: the second is refused by the gate and by begin, and not counted (%s)" % (db.group(0) if db else None))
        dr = p.wait_for(r"test-delay-rearm (untimed|first=(\S+) n=(\d+) answer_second=(\d+) gate=(\S+) begin=(\S+) "
                        r"after=(\d+) since_begin_ms=(\d+))", timeout=120)
        check(dr is not None and dr.group(1) != "untimed" and dr.group(2) == "wrong" and int(dr.group(3)) >= 1
              and dr.group(4) == "1" and 2000 <= int(dr.group(8)) < 2600,
              "12: a wrong CHECK answered in the second after its begin, a second one after the begin's delay "
              "but under 1 s after the answer (%s)" % (dr.group(0) if dr else None))
        check(dr is not None and dr.group(5) == "busy" and dr.group(6) == "busy" and dr.group(7) == dr.group(3),
              "12: the delay runs again from the answer: the second is refused and not counted (%s)"
              % (dr.group(0) if dr else None))
        p.stop()

        # 11. An incarnation that fails after its node started (the listen port is
        #     taken, so the network does not open) still wipes the node's and the
        #     signing engine's memory (review A of PR 54, the Low on 1867a7c).
        import socket
        taken = socket.socket()
        taken.bind(("127.0.0.1", 0))
        taken.listen(1)
        q = Proc("listen-taken", [exe, "--data-dir", os.path.join(work, "listen-taken"), "--role", "host", "--name", "h",
                                  "--listen", "127.0.0.1:%d" % taken.getsockname()[1], "--no-chain", "--no-interface",
                                  "--test-passphrase-file", _pass_file(), "--test-kdf-floor"], logs)
        procs.append(q)
        ie = q.wait_for(r"incarnation-end rc=(-?\d+) node-zero=(\d) sign-zero=(\d)", timeout=90)
        check(q.find(r"ready incarnation=")[0] is not None and ie is not None and ie.group(2) == "1" and ie.group(3) == "1",
              "11: the network fails to open after the node started: its memory is wiped all the same (%s)"
              % (ie.group(0) if ie else None))
        q.exit_code(timeout=30)
        taken.close()

        # 5. The release program stays locked without the local interface.
        if release:
            rfolder = os.path.join(work, "release")
            rport = free_port()
            r = Proc("release", [release, "--data-dir", rfolder, "--role", "host", "--name", "r",
                                 "--listen", "127.0.0.1:%d" % rport, "--no-chain", "--no-interface"], logs)
            procs.append(r)
            check(r.wait_for(r"locked: waiting for the local interface") is not None, "5: release comes up locked")
            time.sleep(0.5)
            check(not can_connect(rport), "5: nothing listens while locked")
            check(not os.path.exists(os.path.join(rfolder, "journal.gzj")), "5: no journal while locked")
            check(_core_limit(r.p.pid) == ("0", "0"), "8: release: the core limit is 0")
            if os.getuid() != 0:
                check(os.stat("/proc/%d/status" % r.p.pid).st_uid == 0, "8: release: not dumpable")
            r.stop()
            check(r.exit_code() == 0, "5: SIGTERM stops a locked program")
    finally:
        kill_all(procs)
    return check.result("program_unlock", logs)


def _core_limit(pid):
    """The soft and hard core file size limits of a running process."""
    for line in open("/proc/%d/limits" % pid):
        if line.startswith("Max core file size"):
            f = line.split()
            return f[4], f[5]
    return None


def _pass_file():
    from gzp_harness import passphrase_file
    return passphrase_file()


if __name__ == "__main__":
    sys.exit(main())
