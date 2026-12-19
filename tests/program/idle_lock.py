#!/usr/bin/env python3
"""program_idle_lock (spec/local-api.md 4.10, T-B0-5 items 1, 2, 3 and 5;
the manual lock with nothing held): the idle lock in the program, through
its API.

    python3 -I tests/program/idle_lock.py BUILD_DIR

gazpacho-test runs with --test-idle-lock-div 300, as T-B0-5 says, so every
idle-lock duration is divided by 300: the 900 s default is 3 s, 3600 s is
12 s.

  1. the timer starts at the unlock: GET /session's idle_lock reads
     after_s 900, counting, with due_at;
  2. item 2: a request marked as the person's (X-Gazpacho-User: 1) restarts
     the timer: marked requests one a second for 1.5 N keep it unlocked;
  3. item 3: unmarked traffic does not restart it: unmarked polls with the
     session, an open event stream, a wrong passphrase, and a bearer request
     over the socket without the mark. It is never locked before N after
     the last marked request (its send time), and the program's own drop
     line says it fired at N or after (late_ms >= 0, strict) and within
     300 ms of N plus the loop's delay measured around N, never more than
     1 s, on its boot clock (late_ms; the spec's bound is about 17 ms; see
     late_bound_ms); the person's client sees it locked by N + 2 s;
  4. item 1: the locked shape: lock.since "idle"; the transport key and the
     storage key wiped (the unlock module's line after the drop); the old
     session token gets an answer with params.ended.reason "idle_lock"; the
     socket token file is gone;
     after the unlock the activity shows wallet_locked by the_app, rule
     idle_lock;
  5. item 5: the setting: PATCH 3600 without the echo is 409 confirm_mismatch
     (expected 3600), with it 200; GET reads 3600, /session after_s 3600;
     a value outside the list is 400; 300 (shorter) needs no echo; null on a
     test network with its echo; 3600 again, then a restart of the program
     on the same data folder reads 3600 after the unlock (the journal's
     settings record), and with no use it is still unlocked at 11 s and
     locked by 12 s (N = 3600 / 300) plus the client's slack;
  6. the manual lock with nothing held: 202 locked, lock.since "lock", the old
     token's ended.reason "locked".

Standard library only."""
import http.client
import json
import os
import shutil
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import api_program as ap  # noqa: E402

BUILD = sys.argv[1] if len(sys.argv) > 1 else "build"
DIV = 300
N_S = 900.0 / DIV
check = ap.check
# Item 1's late bound. The program logs late_ms, the drop's lag behind N on
# its own boot clock. The spec's bound is 5 s / DIV, about 17 ms; LATE_BASE_MS
# covers that on an idle machine. Under a sanitizer, or on a loaded runner,
# the program's loop can be busy or descheduled at N for longer. That delay
# also holds up the answers to the status polls this test sends around N, so
# the slowest answer to a poll sent from N - 1 s on is added. LATE_CAP_MS
# never moves: a drop that late fails on any machine. "Never before N"
# (late_ms >= 0) stays strict.
LATE_BASE_MS = 300
LATE_CAP_MS = 1000
LATE_WINDOW_S = 1.0


def late_bound_ms(rtts):
    """LATE_BASE_MS plus the slowest poll answer sent from N - LATE_WINDOW_S
    on (rtts: (sent after the last use, answer time) in seconds), at most
    LATE_CAP_MS."""
    near = [r for at, r in rtts if at >= N_S - LATE_WINDOW_S]
    slack = int(max(near) * 1000) if near else 0
    return min(LATE_BASE_MS + slack, LATE_CAP_MS)


def call(p, method, path, body=None, user=False, session=True, token=None):
    """Prog.call with the person's mark, or another session token."""
    c = http.client.HTTPConnection("127.0.0.1", p.port, timeout=20)
    h = {"Host": "127.0.0.1:%d" % p.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
         "Sec-Fetch-Dest": "empty"}
    if method != "GET":
        h["Origin"] = "http://127.0.0.1:%d" % p.port
    tok = token if token is not None else (p.session if session else None)
    if tok:
        h["X-Gazpacho-Session"] = tok
    if user:
        h["X-Gazpacho-User"] = "1"
    data = None
    if body is not None:
        data = json.dumps(body)
        h["Content-Type"] = "application/json"
    c.request(method, "/api/v1" + path, data, h)
    r = c.getresponse()
    raw = r.read()
    c.close()
    try:
        j = json.loads(raw) if raw else None
    except ValueError:
        j = None
    return r.status, j


def wallet(p):
    """The wallet's state: with the session while it is signed in, else the
    locked status, which needs none."""
    st, s = call(p, "GET", "/status") if p.session else (0, None)
    if st != 200:
        st, s = call(p, "GET", "/status", session=False)
    return (s or {}).get("wallet") if st == 200 else "status_%d" % st, s


def events_open(p):
    """The event stream, open with the session and no mark (not use)."""
    import socket
    try:
        s = socket.create_connection(("127.0.0.1", p.port), timeout=5)
        s.sendall(("GET /api/v1/events HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nSec-Fetch-Site: same-origin\r\n"
                   "Sec-Fetch-Mode: cors\r\nSec-Fetch-Dest: empty\r\nX-Gazpacho-Session: %s\r\n\r\n"
                   % (p.port, p.session)).encode())
        return s
    except OSError:
        return None


def socket_token(root):
    """This test program's own socket token (its temporary folder), kept in memory only."""
    for f in token_files(root):
        with open(f) as fh:
            return fh.read().strip()
    return None


def bearer_call(root, tok, path):
    """A request over the program's socket with the bearer token and no mark (a command line's)."""
    import socket
    socks = []
    for d, _, fs in os.walk(root):
        socks += [os.path.join(d, f) for f in fs if f == "interface.sock"]
    if not socks:
        return 0
    try:
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(5)
        s.connect(socks[0])
        s.sendall(("GET /api/v1%s HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer %s\r\n"
                   "Connection: close\r\n\r\n" % (path, tok)).encode())
        got = b""
        while True:
            b = s.recv(4096)
            if not b:
                break
            got += b
        s.close()
        line = got.split(b"\r\n", 1)[0].split()
        return int(line[1]) if len(line) > 1 else 0
    except (OSError, ValueError):
        return 0


def token_files(root):
    out = []
    for d, _, fs in os.walk(root):
        out += [os.path.join(d, f) for f in fs if f == "socket.token"]
    return out


def sign_in(p):
    st, s = p.pcall("POST", "/session", {"passphrase": ap.PASS})
    p.session = (s or {}).get("session") if st == 200 else None
    return st == 200 and p.session


def wait_unlocked(p, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        if wallet(p)[0] == "ready":
            return True
        time.sleep(0.1)
    return False


def restart_same_data(old):
    """A second program on old's data folder."""
    p = ap.Prog.__new__(ap.Prog)
    p.__dict__.update({k: v for k, v in old.__dict__.items() if k in ("dir", "data")})
    p.port, p.listen = ap.free_port(), ap.free_port()   # the old ports may linger a moment
    p.dump, p.answers, p.create_answer, p.session, p.limited, p.lines = False, [], None, None, 0, []
    args = [os.path.join(BUILD, "program", "gazpacho-test"), "--data-dir", p.data, "--role", "host",
            "--listen", "127.0.0.1:%d" % p.listen, "--no-chain", "--interface-port", str(p.port), "--name", "h1",
            "--test-kdf-floor", "--test-idle-lock-div", str(DIV)]
    env = dict(os.environ, XDG_RUNTIME_DIR=p.dir)
    env.pop("GZP_TEST_PASSPHRASE_FILE", None)
    p.p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, text=True)
    import threading
    p.t = threading.Thread(target=p._read, daemon=True)
    p.t.start()
    return p


def main():
    exe = os.path.join(BUILD, "program", "gazpacho-test")
    p = ap.Prog(exe, ("--test-kdf-floor", "--test-idle-lock-div", str(DIV)), dump=False)
    p2 = None
    try:
        check(ap.set_up(p), "set-up: create and finish-setup")
        check(p.wait_line(r"idle-lock start after_s=900 div=%d" % DIV) is not None, "the idle timer starts at the unlock",
              p.lines[-5:])

        # 1. the timer's facts
        st, s = call(p, "GET", "/session")
        il = (s or {}).get("idle_lock") or {}
        check(st == 200 and il.get("after_s") == 900 and il.get("state") == "counting" and isinstance(il.get("due_at"), int)
              and il.get("waiting_for") == [], "GET /session: idle_lock after_s 900, counting, due_at", s)
        due = il.get("due_at") or 0
        check(abs(due - (time.time() + N_S)) <= 3, "due_at is about N from now", (due, time.time()))

        # 2. item 2: marked requests restart the timer
        t0 = time.time()
        seen = []
        while time.time() - t0 < 1.5 * N_S:
            st, _ = call(p, "GET", "/session", user=True)
            seen.append((st, wallet(p)[0]))
            time.sleep(1.0)
        st, _ = call(p, "GET", "/session", user=True)
        last_marked = time.time()
        seen.append((st, wallet(p)[0]))
        check(all(x == (200, "ready") for x in seen), "item 2: marked requests for 1.5 N keep the wallet unlocked", seen)

        # 3. item 3: unmarked requests do not restart it
        early_lock = None
        locked_at = None
        stream = events_open(p)                      # an open event stream: not use
        tok = socket_token(p.dir)
        sources = {"poll": 0, "wrong_passphrase": 0, "bearer": 0}
        mark = len(p.lines)
        rtts = []   # (sent, after last_marked; answer time): the program's loop delay as this client sees it
        while time.time() - last_marked < N_S + 2:
            t_req = time.time()
            stv, _ = call(p, "GET", "/status")   # the session, unmarked: not use
            rtts.append((t_req - last_marked, time.time() - t_req))
            sources["poll"] += 1
            if sources["wrong_passphrase"] == 0 and time.time() - last_marked > 1.1:
                stw, _ = call(p, "POST", "/session", {"passphrase": "not the passphrase"}, session=False)   # not use
                sources["wrong_passphrase"] = stw
            if tok and sources["bearer"] == 0:
                sources["bearer"] = bearer_call(p.dir, tok, "/status")   # a command line's request, unmarked
            t_req = time.time()
            w = wallet(p)[0]
            rtts.append((t_req - last_marked, time.time() - t_req))
            if w == "locked":
                locked_at = time.time() - last_marked
                break
            if w != "ready":
                early_lock = w
            time.sleep(0.1)
        if stream:
            stream.close()
        check(sources["wrong_passphrase"] in (401, 403, 429) and sources["bearer"] == 200 and sources["poll"] > 3,
              "item 3: the unmarked sources ran: polls, a wrong passphrase, a bearer request", sources)
        check(locked_at is not None and locked_at >= N_S, "item 3: never locked before N after the last marked request",
              locked_at)
        check(locked_at is not None and locked_at <= N_S + 2, "item 3: the client sees it locked by N + 2 s", locked_at)
        check(early_lock is None, "no other state on the way", early_lock)
        dl = p.wait_line(r"idle-lock dropped how=idle late_ms=(-?\d+)", timeout=3)
        late = int(dl.group(1)) if dl else None
        check(late is not None and late >= 0, "item 1: the drop never fired before N (late_ms >= 0)", late)
        bound = late_bound_ms(rtts)
        check(late is not None and late <= bound, "item 1: the drop fired within %d ms of N (late_ms %s; %d ms plus the "
              "loop's measured delay, at most %d ms)" % (bound, late, LATE_BASE_MS, LATE_CAP_MS), (late, bound))
        check(p.wait_line(r"transport-key wiped zero=1", timeout=5) is not None,
              "item 1: the keys are wiped after the idle drop", p.lines[-6:])

        # 4. item 1: the locked shape
        w, s = wallet(p)
        check(w == "locked" and (s or {}).get("lock", {}).get("since") == "idle", "item 1: locked, lock.since idle", s)
        old = p.session
        st, e = call(p, "GET", "/activity?limit=1", token=old)
        reason = (((e or {}).get("params") or {}).get("ended") or {}).get("reason")
        check(st in (401, 423) and reason == "idle_lock",
              "item 1: the old token: 423 with ended.reason idle_lock", (st, e))
        check(token_files(p.dir) == [], "item 1: the socket token file is gone", token_files(p.dir))
        time.sleep(1.2)
        p.session = None
        check(sign_in(p), "unlock", p.session)
        check(wait_unlocked(p), "the node runs again", (wallet(p), p.lines[-15:]))
        items = ap.activity_items(p, want=lambda it: any(i.get("kind") == "wallet_locked" for i in it))
        wl = [i for i in items if i.get("kind") == "wallet_locked"]
        check(len(wl) == 1, "item 1: one wallet_locked entry", items)
        if wl:
            check(wl[0].get("who_decided") == "the_app" and (wl[0].get("rule") or {}).get("code") == "idle_lock",
                  "item 1: wallet_locked by the_app, rule idle_lock", wl[0])

        # 5. item 5: the setting
        st, g = call(p, "GET", "/settings/application")
        check(st == 200 and g == {"wallet_lock_after_idle_s": 900}, "GET /settings/application: 900", (st, g))
        st, e = call(p, "PATCH", "/settings/application", {"wallet_lock_after_idle_s": 3600}, user=True)
        check(st == 409 and (e or {}).get("code") == "confirm_mismatch" and (e or {}).get("params", {}).get("expected") == 3600,
              "item 5: longer without the echo: 409 confirm_mismatch, expected 3600", (st, e))
        st, e = call(p, "PATCH", "/settings/application",
                     {"wallet_lock_after_idle_s": 3600, "confirm_wallet_lock_after_idle_s": 900}, user=True)
        check(st == 409 and (e or {}).get("code") == "confirm_mismatch", "item 5: a wrong echo: 409 confirm_mismatch", (st, e))
        st, g = call(p, "GET", "/settings/application")
        check(g == {"wallet_lock_after_idle_s": 900}, "a refused change saves nothing", g)
        st, e = call(p, "PATCH", "/settings/application", {"wallet_lock_after_idle_s": 1234}, user=True)
        check(st == 400 and (e or {}).get("code") == "bad_value", "item 5: a value off the list: 400 bad_value", (st, e))
        st, e = call(p, "PATCH", "/settings/application", {"wallet_lock_after_idle_s": 900, "theme": "dark"}, user=True)
        check(st == 501 and (e or {}).get("code") == "not_in_this_release", "another field: 501 not_in_this_release", (st, e))
        st, ok3600 = call(p, "PATCH", "/settings/application",
                          {"wallet_lock_after_idle_s": 3600, "confirm_wallet_lock_after_idle_s": 3600}, user=True)
        check(st == 200 and ok3600 == {"wallet_lock_after_idle_s": 3600}, "item 5: 3600 with a fresh sign-in and the echo", (st, ok3600))
        st, s = call(p, "GET", "/session")
        il = (s or {}).get("idle_lock") or {}
        check(il.get("after_s") == 3600 and abs((il.get("due_at") or 0) - (time.time() + 3600.0 / DIV)) <= 3,
              "item 5: /session after_s 3600, due_at moved to the new N", il)
        st, e = call(p, "PATCH", "/settings/application", {"wallet_lock_after_idle_s": 300}, user=True)
        check(st == 200 and e == {"wallet_lock_after_idle_s": 300}, "item 5: shorter needs no echo", (st, e))
        st, e = call(p, "PATCH", "/settings/application", {"wallet_lock_after_idle_s": None}, user=True)
        check(st == 409 and (e or {}).get("code") == "confirm_mismatch" and "expected" in (e or {}).get("params", {})
              and e["params"]["expected"] is None, "item 5: null without its echo: 409, expected null", (st, e))
        st, e = call(p, "PATCH", "/settings/application",
                     {"wallet_lock_after_idle_s": None, "confirm_wallet_lock_after_idle_s": None}, user=True)
        check(st == 200 and e == {"wallet_lock_after_idle_s": None}, "item 5: null on a test network with its echo", (st, e))
        st, s = call(p, "GET", "/session")
        il = (s or {}).get("idle_lock") or {}
        check(il.get("after_s") is None and il.get("due_at") is None and il.get("state") == "off",
              "null: the timer is off", il)
        st, e = call(p, "PATCH", "/settings/application",
                     {"wallet_lock_after_idle_s": 3600, "confirm_wallet_lock_after_idle_s": 3600}, user=True)
        check(st == 200, "3600 again", (st, e))

        # the restart: the setting is the journal's
        p.stop()
        p2 = restart_same_data(p)
        check(p2.wait_line(r"interface listening") is not None, "the program starts again on the same data folder", p2.lines[-5:])
        check(sign_in(p2), "unlock after the restart")
        check(wait_unlocked(p2), "the node runs after the restart")
        check(p2.wait_line(r"idle-lock start after_s=3600 div=%d" % DIV) is not None, "item 5: the timer starts with 3600",
              p2.lines[-8:])
        st, g = call(p2, "GET", "/settings/application")
        check(st == 200 and g == {"wallet_lock_after_idle_s": 3600}, "item 5: 3600 survives the restart", (st, g))
        # item 5's timing: N = 3600 / 300 = 12 s from the last use (this marked request)
        call(p2, "GET", "/session", user=True)
        t_use = time.time()
        while time.time() - t_use < 11.0:
            time.sleep(0.25)
        w11 = wallet(p2)[0]
        check(w11 == "ready", "item 5: still unlocked at 11 s", w11)
        locked5 = None
        while time.time() - t_use < 12.0 + 2.0:
            if wallet(p2)[0] == "locked":
                locked5 = time.time() - t_use
                break
            time.sleep(0.1)
        check(locked5 is not None and locked5 >= 11.9, "item 5: locked by 12 s (+ the client's slack)", locked5)
        time.sleep(1.2)
        p2.session = None
        check(sign_in(p2), "unlock again for the manual lock")
        check(wait_unlocked(p2), "the node runs again")

        # 6. the manual lock with nothing held
        old = p2.session
        st, k = call(p2, "POST", "/wallet/lock", {"confirm": "lock_wallet"}, user=True)
        check(st == 202 and (k or {}).get("wallet") == "locked", "manual lock: 202 locked", (st, k))
        end = time.time() + 5
        while time.time() < end and wallet(p2)[0] != "locked":
            time.sleep(0.1)
        w, s = wallet(p2)
        check(w == "locked" and (s or {}).get("lock", {}).get("since") == "lock", "manual lock: lock.since lock", s)
        st, e = call(p2, "GET", "/activity?limit=1", token=old)
        reason = (((e or {}).get("params") or {}).get("ended") or {}).get("reason")
        check(st in (401, 423) and reason == "locked", "manual lock: the old token's ended.reason locked", (st, e))
        check(p2.wait_line(r"idle-lock dropped how=manual", timeout=3) is not None, "the program logs the manual drop")
    finally:
        for q in (p, p2):
            if q is not None and q.p.poll() is None:
                q.stop()
        shutil.rmtree(p.dir, ignore_errors=True)
    if ap.fails:
        print("FAILED: %d" % len(ap.fails))
        for f in ap.fails:
            print("  " + f)
        return 1
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
