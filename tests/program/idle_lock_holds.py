#!/usr/bin/env python3
"""program_idle_lock_holds (spec/local-api.md 4.10 IL-4 to IL-6; B0-4 and
B0-13; T-B0-5 item 4 and R-B0-5's "the lock does not fire", in the form the
program can run today): the idle lock WAITS while a signing round is under
way or has partial signatures out (H1) and while a deadline-bound action is
pending (H3 a), and locks right
after the hold ends, without restarting its timer.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

    python3 -I idle_lock_holds.py PATH_TO_GAZPACHO_TEST WORK_DIR [b10|h1|h1b|h3]

Every program here runs without a chain (--no-chain), as program_lobby,
program_partials_hold and program_b10_restart do: the rounds are the signing
stand-in's (H1) and the real signing engine's (H1b), and a released payment
is the payment engine's over --test-pay-live. The
member under test runs its interface with --test-idle-lock-div 300 (N = 3 s).
Until its hold starts, a client sends a marked request every 0.4 s (use);
from then on nothing marked is sent. Its details (the unlocked status) are read over the local
socket with the bearer token and no mark (not use; IL-3), which IL-5 step 5
keeps.

  H1. A host and three members; the member under test readies by itself
      (--member-signing auto), answers the ready check, and its round runs
      for 9 s from the hand-off (the signing stand-in, --test-sign-outcome
      funding --test-sign-delay-ms 9000). At N after the last use:
        - it is unlocked, idle_lock.state waiting, waiting_for exactly
          [{signing_round, lobby_ids: [that lobby]}]; without a session GET
          /session gives only the kinds; the browser session ended with
          idle_lock_waiting; the attention item idle_lock_waiting is up;
        - it stays so until the round resolves; the lobby reaches Funding;
        - the idle drop starts within 300 ms of the round's end (IL-4: within
          5 s of the last hold's end, about 17 ms here; the end of a hold
          does not restart the timer; measured on the program's own lines,
          before the activity entry's durable save): lock.since idle, the
          keys wiped.
  H1b. Partial signatures out, with the real signing engine
      (program_partials_hold's fixture: a fixed tip, no chain): the member
      under test drops every round_complete (--test-drop-kind 74), so its
      partial signatures are out and its round cannot end. At N and at 3 N
      after the last use: unlocked, waiting for [signing_round with its
      lobby], the kinds alone without a session, not locked. The end of
      this hold is not shown (D-idlereg-3, [UNCLEAR]): the signing engine
      counts a completed round whose partials went out as unresolved until
      its funding is settled, so the real engine's hold lasts through
      Funding, and with a fixed tip the funding never confirms.
  H3. A payer, the host and a payee with a key store. The host exits right
      after its second revoke_and_ack (--test-kill-after-send revoke:2), the
      one that makes the payee's incoming payment of 1,000 sat irrevocable:
      the payee releases the secret to a host that is gone, so the payment
      stays unsettled (H3 a). At N after the last use, and still at 10 N:
        - the payee is unlocked, waiting, waiting_for[0] = {payment_claim,
          amount_sat 1000, deadline claim_on_chain_by at go_on_chain_by(h)},
          the height computed here from h, B, A, n and M; then chain_in_doubt
          (one chain source, IL-D12); the attention item is up;
      Then the host is started again: the payee sends the secret again on
      the new connection, the host takes the fulfil, the payment settles
      (the payee holds 1,000 sat on the host's side; the payee revokes its
      commitment 1 and holds 2, the first without it) and the idle drop
      starts within 300 ms of the hold's end, lock.since idle.
      FINDING D-idlereg-1: after the lock the payee's bundle still holds the
      settled payment's B10 entry (the locked watcher reads one deadline):
      IL-8 removes it in the batch that records the end, and IL-5 step 4
      drops the keys only with the bundle current. The mode "b10" runs H3
      alone and passes only on its EXPECTED-RED line while the finding
      stands (program_idle_lock_b10_settled); it fails once it is fixed.

Not here: a second lobby's ready check refused during the wait (T-B0-5 item
4's second point); new payments failed back during the wait (the freeze,
T-B0-5 items 7 and 8: tests/payment/test_payment_lock.c); the R-B0-5 runs on a chain (they need M's on-chain claim,
SL2-D3b, not built).

Standard library only. About 90 s (the mode b10: 60 s)."""
import http.client
import json
import os
import shutil
import socket
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import lobby as L  # noqa: E402
import signing as SG  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, Checks, Proc, cmd, free_port, kill_all, peer_id  # noqa: E402

check = Checks()
DIV = 300
N_S = 900.0 / DIV
END_BOUND_MS = 300   # the lock after the last hold's end (IL-4: 5 s / DIV, about 17 ms; slack for a loaded machine)
SIGN_MS = 9000
FUND, AMOUNT = 300000, 1000
ROUND_COMPLETE_KIND = 74   # round_complete, dropped by m1 in H1b: its partial signatures stay out
B10_STALE = [None]   # D-idlereg-1: what the locked wallet still reads of the settled payment
PAY_N, PAY_A, PAY_B, PAY_M = 8 + 3, 6, 3, 14   # core/node/chanpart.c's payment terms, as program_b10_restart


def go_on_chain_by(h):
    return h - ((PAY_B - 1) + (PAY_N + 1) * PAY_A + PAY_M)


u64 = lambda v: struct.pack(">Q", v)  # noqa: E731


class Ui:
    """The member's interface: TCP as the browser, and the local socket with the bearer token."""

    def __init__(self, port, xdg, data):
        self.port, self.xdg, self.data, self.session = port, xdg, data, None

    def call(self, method, path, body=None, user=False, token=None, session=True):
        h = {"Host": "127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
             "Sec-Fetch-Dest": "empty"}
        if method != "GET":
            h["Origin"] = "http://127.0.0.1:%d" % self.port
        tok = token if token is not None else (self.session if session else None)
        if tok:
            h["X-Gazpacho-Session"] = tok
        if user:
            h["X-Gazpacho-User"] = "1"
        data = json.dumps(body) if body is not None else None
        if data:
            h["Content-Type"] = "application/json"
        try:
            c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=20)
            c.request(method, "/api/v1" + path, data, h)
            r = c.getresponse()
            raw = r.read()
            c.close()
        except OSError:
            return 0, None
        try:
            return r.status, (json.loads(raw) if raw else None)
        except ValueError:
            return r.status, None

    def sign_in(self):
        for _ in range(3):   # one password check a second (429 rate_limited, retry_after_s)
            st, s = self.call("POST", "/session", {"passphrase": TEST_PASSPHRASE}, session=False)
            ra = ((s or {}).get("params") or {}).get("retry_after_s")
            if st != 429 or ra is None:
                break
            time.sleep(ra + 0.05)
        self.session = (s or {}).get("session") if st == 200 else None
        return self.session is not None

    def _files(self, name):
        """The socket token is in the runtime folder, the socket in the data folder."""
        out = []
        for root in (self.xdg, self.data):
            for d, _, fs in os.walk(root):
                out += [os.path.join(d, f) for f in fs if f == name]
        return out

    def bearer(self, path):
        """GET over the socket with the bearer token and no mark: (status, JSON)."""
        toks, socks = self._files("socket.token"), self._files("interface.sock")
        if not toks or not socks:
            return 0, None
        with open(toks[0]) as fh:
            tok = fh.read().strip()
        try:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.settimeout(5)
            s.connect(socks[0])
            s.sendall(("GET /api/v1%s HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer %s\r\n"
                       "Connection: close\r\n\r\n" % (path, tok)).encode())
            got = b""
            while True:
                b = s.recv(65536)
                if not b:
                    break
                got += b
            s.close()
        except OSError:
            return 0, None
        head, _, body = got.partition(b"\r\n\r\n")
        try:
            st = int(head.split(b"\r\n", 1)[0].split()[1])
        except (IndexError, ValueError):
            return 0, None
        if b"chunked" in head.lower():
            out, rest = b"", body
            while rest:
                ln, _, rest = rest.partition(b"\r\n")
                n = int(ln.split(b";")[0] or b"0", 16)
                if n == 0:
                    break
                out, rest = out + rest[:n], rest[n + 2:]
            body = out
        try:
            return st, json.loads(body) if body else None
        except ValueError:
            return st, None

    def wallet(self):
        st, s = self.call("GET", "/status", session=False)
        return ((s or {}).get("wallet") if st == 200 else "status_%d" % st), s


class Use:
    """The person's marked requests every 0.4 s until stopped; `last` is when the last one was answered."""

    def __init__(self, ui):
        self.ui, self.on, self.last = ui, True, None
        self.t = threading.Thread(target=self._run, daemon=True)
        self.t.start()

    def _run(self):
        while self.on:
            st, _ = self.ui.call("GET", "/session", user=True)
            if st == 200:
                self.last = time.time()
            time.sleep(0.4)

    def stop(self):
        self.on = False
        self.t.join(5)
        return self.last


def start(exe, name, args, logs, procs, xdg=None):
    old = os.environ.get("XDG_RUNTIME_DIR")
    if xdg:
        os.environ["XDG_RUNTIME_DIR"] = xdg
    try:
        p = Proc(name, [exe] + args, logs, stdin=True)
    finally:
        if old is None:
            os.environ.pop("XDG_RUNTIME_DIR", None)
        else:
            os.environ["XDG_RUNTIME_DIR"] = old
    procs.append(p)
    return p


def waiting_facts(ui):
    """The details (the unlocked status over the socket: bearer, unmarked) and the kinds without a session."""
    st, s = ui.bearer("/status")
    il = (s or {}).get("idle_lock") or {}
    st2, k = ui.call("GET", "/session", session=False)
    return il, (k or {}).get("idle_lock") or {}


def attention_codes(ui):
    st, s = ui.bearer("/status")
    return [a.get("code") for a in ((s or {}).get("attention") or {}).get("items", [])] if isinstance(
        (s or {}).get("attention"), dict) else [a.get("code") for a in ((s or {}).get("attention") or [])]


def lock_after_end(p, end_rx, start, what):
    """The lock follows the hold's end within END_BOUND_MS (the program's own lines and their times)."""
    ei = p.index_of(end_rx, timeout=30, start=start)
    di = p.index_of(r"idle-lock drop-start how=idle", timeout=30, start=start)   # before the entry's durable save
    if not check(ei is not None and di is not None, "%s: the hold ends and the idle lock drops" % what):
        return None
    gap = (p.times[di] - p.times[ei]) * 1000.0
    check(di > ei and 0 <= gap <= END_BOUND_MS,
          "%s: the idle drop starts %.0f ms after the hold's end (bound %d ms; the timer is not restarted)" %
          (what, gap, END_BOUND_MS))
    return gap


MODE = "all"


def main():
    global MODE
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    MODE = sys.argv[3] if len(sys.argv) > 3 else "all"
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    t0 = time.time()
    cases = (("h1", h1_round), ("h1b", h1b_partials), ("h3", h3_payment))
    if MODE == "b10":
        cases = (("h3", h3_payment),)
    elif MODE != "all":
        cases = tuple(c for c in cases if c[0] == MODE)
    for name, fn in cases:
        logs = os.path.join(work, name, "logs")
        os.makedirs(logs)
        procs = []
        try:
            fn(exe, os.path.join(work, name), logs, procs)
        finally:
            kill_all(procs)
        bad = [(p.name, l) for p in procs for l in p.lines if "node-error" in l or "fatal" in l]
        check(not bad, "%s: no node-error or fatal line (%s)" % (name, bad[:2]))
    print("time: %.1f s" % (time.time() - t0))
    if MODE == "b10":
        if check.failures:
            print("FAIL: %d check(s) before the finding's point" % len(check.failures))
            return 1
        if B10_STALE[0]:
            print("EXPECTED-RED D-idlereg-1: the settled payment's B10 entry is still in the bundle after the idle "
                  "lock (%s)" % B10_STALE[0])
            return 0
        print("D-idlereg-1 is fixed (B10 emptied when the payment settled): turn program_idle_lock_b10_settled "
              "green, its pass expression removed, and assert it in H3")
        return 1
    return check.result("idle_lock_holds", work)


def h1_round(exe, work, logs, procs):
    lport = free_port()
    base = ["--no-chain", "--test-engines", "0", "--test-commands"]
    h = start(exe, "host", ["--data-dir", os.path.join(work, "host"), "--role", "host", "--name", "host",
                            "--listen", "127.0.0.1:%d" % lport, "--max-per-address", "0", "--no-interface",
                            "--test-sign-outcome", "funding", "--test-sign-delay-ms", str(SIGN_MS)] + base, logs, procs)
    hk = h.wait_for(r"host key=([0-9a-f]{66})")
    if not check(hk is not None, "H1: the host starts"):
        return
    hkey = hk.group(1)

    def member(who, extra, ui=None):
        xdg = None
        a = ["--data-dir", os.path.join(work, who), "--role", "member", "--name", who, "--reconnect-ms", "100",
             "--connect", "%s@127.0.0.1:%d" % (hkey, lport), "--member-signing", "auto"] + base + extra
        if ui:
            xdg = ui.xdg
            a += ["--interface-port", str(ui.port), "--test-idle-lock-div", str(DIV)]
        else:
            a += ["--no-interface"]
        return start(exe, who, a, logs, procs, xdg)

    xdg = os.path.join(work, "m1-run")
    os.makedirs(xdg, mode=0o700)
    ui = Ui(free_port(), xdg, os.path.join(work, "m1"))
    m1 = member("m1", ["--test-sign-outcome", "funding", "--test-sign-delay-ms", str(SIGN_MS)], ui)
    others = [member(n, ["--test-sign-outcome", "funding", "--test-sign-delay-ms", str(SIGN_MS)]) for n in ("m2", "m3")]
    check(m1.wait_for(r"idle-lock start after_s=900 div=%d" % DIV, timeout=30) is not None,
          "H1: the member under test is unlocked, its timer at 900 s (3 s here)")
    check(ui.sign_in(), "H1: signed in")
    use = Use(ui)
    t = L.Terms(hkey, 600)
    h.send(cmd(L.OPEN, (12, t.outer), (14, t.current), (16, bytes([1]))))
    for m in [m1] + others:
        m.send(cmd(L.JOIN, (12, t.scope), (14, bytes.fromhex(hkey)), (16, ("127.0.0.1:%d" % lport).encode()),
                   (18, L.conditions())))
    mark = m1.mark()
    b = m1.wait_for(r"sign-begin scope=%s" % t.tag, timeout=60)
    last = use.stop()
    if not check(b is not None and last is not None, "H1: the round begins on the member (the hand-off)"):
        return
    begin_t = m1.times[m1.index_of(r"sign-begin scope=%s" % t.tag, start=0)]
    check(last - begin_t < N_S - 0.5, "H1: the last use is just before the hand-off (%.2f s)" % (last - begin_t))
    # the lock is due at last + N, inside the round (9 s from the hand-off)
    while time.time() < last + N_S + 0.7:
        time.sleep(0.05)
    wl = m1.find(r"idle-lock waiting items=0 round=1 hosting=0", start=mark)[0]
    check(wl is not None and m1.times[wl] >= last + N_S - 0.05,
          "H1: at N the lock is due and waits for the round (the program's line, not before N)")
    il, kinds = waiting_facts(ui)
    lid = None
    wf = il.get("waiting_for") or []
    if wf:
        lid = (wf[0].get("lobby_ids") or [None])[0]
    check(il.get("state") == "waiting" and len(wf) == 1 and wf[0].get("kind") == "signing_round" and lid,
          "H1: unlocked and waiting, waiting_for = [signing_round with its lobby] (%s)" % il)
    st, lob = ui.bearer("/lobbies/%s" % lid) if lid else (0, None)
    check(st == 200, "H1: the lobby named is the member's (%s)" % st)
    check(kinds == {"state": "waiting", "kinds": ["signing_round"]},
          "H1: without a session, GET /session gives only the kinds (%s)" % kinds)
    st, e = ui.call("GET", "/status")
    reason = (((e or {}).get("params") or {}).get("ended") or {}).get("reason")
    check(st in (401, 423) and reason == "idle_lock_waiting",
          "H1: the browser session ended with idle_lock_waiting (%s %s)" % (st, e))
    check("idle_lock_waiting" in attention_codes(ui), "H1: the attention item idle_lock_waiting is up")
    check(m1.find(r"idle-lock dropped", start=mark)[0] is None and m1.find(r"sign-outcome", start=mark)[0] is None,
          "H1: not locked while the round runs")
    # the round ends: funding, then the lock
    # the hold's end: the round resolves on the member, by its stand-in's outcome or the lobby's Funding
    gap = lock_after_end(m1, r"sign-outcome scope=%s|lobby scope=%s role=member state=4\b" % (t.tag, t.tag), mark, "H1")
    check(m1.find(r"lobby scope=%s role=member state=4\b" % t.tag, start=mark)[0] is not None,
          "H1: the round completes: the member's lobby reaches Funding")
    check(m1.wait_for(r"transport-key wiped zero=1", start=mark, timeout=10) is not None, "H1: the keys are wiped")
    w, s = ui.wallet()
    check(w == "locked" and ((s or {}).get("lock") or {}).get("since") == "idle", "H1: locked, lock.since idle (%s)" % s)
    print("     H1: last use %.2f s before the hand-off; lock %.0f ms after the round's end" %
          (begin_t - last, gap if gap is not None else -1))


def h1b_partials(exe, work, logs, procs):
    """H1 with the real signing engine: m1's partial signatures out (program_partials_hold's fixture)."""
    tick = ["--test-sign-tick-ms", "100"]
    lport = free_port()
    base = ["--tip", str(SG.TIP), "--no-chain", "--test-engines", "0", "--test-commands"]
    h = start(exe, "host", ["--data-dir", os.path.join(work, "host"), "--role", "host", "--name", "host",
                            "--listen", "127.0.0.1:%d" % lport, "--max-per-address", "0", "--no-interface"] + base + tick,
              logs, procs)
    hk = h.wait_for(r"host key=([0-9a-f]{66})")
    if not check(hk is not None, "H1b: the host starts"):
        return
    hkey = hk.group(1)
    xdg = os.path.join(work, "m1-run")
    os.makedirs(xdg, mode=0o700)
    ui = Ui(free_port(), xdg, os.path.join(work, "m1"))

    def member(who, extra, uip=None):
        a = ["--data-dir", os.path.join(work, who), "--role", "member", "--name", who, "--reconnect-ms", "100",
             "--connect", "%s@127.0.0.1:%d" % (hkey, lport), "--member-signing", "auto"] + base + extra
        a += (["--interface-port", str(uip.port), "--test-idle-lock-div", str(DIV)] if uip else ["--no-interface"])
        return start(exe, who, a, logs, procs, uip.xdg if uip else None)

    t = SG.Terms(hkey, 900, target=3)
    h.send(cmd(L.OPEN, (12, t.outer), (14, t.current), (16, bytes([1]))))
    check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=10) is not None, "H1b: the lobby opens")
    m1 = member("m1", ["--test-drop-kind", str(ROUND_COMPLETE_KIND)] + tick, ui)
    others = [member(n, tick) for n in ("m2", "m3")]
    check(m1.wait_for(r"idle-lock start after_s=900 div=%d" % DIV, timeout=30) is not None and ui.sign_in(),
          "H1b: m1 is unlocked and signed in, its timer at 900 s (3 s here)")
    use = Use(ui)
    for m in [m1] + others:
        m.send(cmd(L.JOIN, (12, t.scope), (14, bytes.fromhex(hkey)), (16, ("127.0.0.1:%d" % lport).encode()),
                   (18, L.conditions())))
    mark = m1.mark()
    dropped = m1.wait_for(r"test-drop kind=%d" % ROUND_COMPLETE_KIND, timeout=120)
    last = use.stop()
    if not check(dropped is not None and last is not None,
                 "H1b: m1's partial signatures are out (the host's round_complete reached it and was dropped)"):
        return
    while time.time() < last + N_S + 0.7:
        time.sleep(0.05)
    for when in ("at N", "at 3 N"):
        if when == "at 3 N":
            while time.time() < last + 3 * N_S:
                time.sleep(0.05)
        il, kinds = waiting_facts(ui)
        wf = il.get("waiting_for") or []
        check(il.get("state") == "waiting" and [x.get("kind") for x in wf] == ["signing_round"] and
              len(wf[0].get("lobby_ids") or []) == 1,
              "H1b %s: unlocked and waiting, waiting_for = [signing_round with its lobby] (%s)" % (when, il))
        check(kinds == {"state": "waiting", "kinds": ["signing_round"]}, "H1b %s: the kinds alone (%s)" % (when, kinds))
        check(m1.find(r"idle-lock dropped", start=mark)[0] is None, "H1b %s: not locked" % when)
    wl = m1.find(r"idle-lock waiting items=0 round=1 hosting=0", start=mark)[0]
    check(wl is not None and m1.times[wl] >= last + N_S - 0.05, "H1b: the wait began at N, not before")
    # The end of this hold is not shown here (D-idlereg-3): the signing engine counts a completed round
    # whose partials went out as unresolved until its funding is settled (RULE:UNRESOLVED_ENDED), and with
    # a fixed tip the funding never confirms. H1 shows the lock following a round's end.


def h3_payment(exe, work, logs, procs):
    store = os.path.join(work, "payee-keystore")
    os.makedirs(store)
    host_args = ["--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0", "--name",
                 "hostpay", "--no-chain", "--no-interface", "--test-commands", "--test-pay-live"]
    # the host goes away right after its second revoke_and_ack: the one that makes the payee's
    # incoming payment irrevocable, so the payee releases the secret to a host that is gone
    hc = start(exe, "host", host_args + ["--test-kill-after-send", "revoke:2"], logs, procs)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})")
    hp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
    if not check(hk is not None and hp is not None, "H3: the host starts"):
        return
    hkey, port = hk.group(1), hp.group(1)
    xdg = os.path.join(work, "payee-run")
    os.makedirs(xdg, mode=0o700)
    ui = Ui(free_port(), xdg, os.path.join(work, "payee"))

    def member_proc(name, folder, extra=(), uip=None):
        a = ["--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder, "--no-chain",
             "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
             "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra)
        a += (["--interface-port", str(uip.port), "--test-idle-lock-div", str(DIV)] if uip else ["--no-interface"])
        return start(exe, name, a, logs, procs, uip.xdg if uip else None)

    pa = member_proc("payer", "payer")
    pb = member_proc("payee", "payee", ("--test-key-store", store), ui)
    check(pb.wait_for(r"idle-lock start after_s=900 div=%d" % DIV, timeout=30) is not None,
          "H3: the payee is unlocked, its timer at 900 s (3 s here)")
    check(ui.sign_in(), "H3: signed in")
    use = Use(ui)
    for p, who in ((pa, "payer"), (pb, "payee")):
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "H3: the %s connects" % who)

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c, fund):
        index, cc = struct.pack(">I", 3), struct.pack(">I", c)
        hkf, mkf = keys(hc, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                    (14, struct.pack(">I", 0))))
        mp.wait_for(r"command-result .*status=200", start=mm, timeout=10)
        extra = [(30, u64(fund))] if fund else []
        mm, hm = mp.mark(), hc.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(hkf["factory"])), (22, bp(hkf)), *extra))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(mkf["factory"])), (22, bp(mkf)), (24, bytes.fromhex(mkf["K"])),
                    (26, bytes.fromhex(mkf["payout"])), *extra))
        if not mo:
            return None
        chan = mo.group(1)
        ok = hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and \
            mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None
        return chan if ok else None

    ca = open_channel(pa, "payer", bytes([0x31]) * 32, 7, FUND)
    cb = open_channel(pb, "payee", bytes([0x31]) * 32, 8, 0)
    if not check(ca is not None and cb is not None, "H3: both channels open"):
        use.stop()
        return

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark, timeout=10)
        C.wait_results(p, mark, 1)
        return C.fields(m.group(1)) if m else {}

    def pay(amount):
        mark = pb.mark()
        pb.send(cmd(C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600))))
        dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=mark, timeout=10)
        if not dec:
            return False
        pa.send(cmd(C.PAY_SEND, (12, bytes.fromhex(dec.group(1))), (14, u64(10000)), (16, u64(amount)),
                    (18, u64(amount + 10))))
        return True

    bmark = pb.mark()
    check(pay(AMOUNT), "H3: the payee issues an invoice of %d sat and the payer sends it" % AMOUNT)
    dl = pb.wait_for(r"bundle-deadline kind=1 payment=(\d+) channel=(\d+) h=(\d+) by=(\d+)", start=bmark, timeout=30)
    last = use.stop()
    if not check(dl is not None and last is not None, "H3: the payee releases the secret (its B10 entry)"):
        return
    h = int(dl.group(3))
    by = go_on_chain_by(h)
    check(int(dl.group(4)) == by, "H3: B10's deadline is go_on_chain_by(h) = %d, computed here" % by)
    mark = pb.mark()
    while time.time() < last + N_S + 0.7:
        time.sleep(0.05)

    def assert_waiting(when):
        il, kinds = waiting_facts(ui)
        wf = il.get("waiting_for") or []
        w0 = wf[0] if wf else {}
        dd = w0.get("deadline") or {}
        check(il.get("state") == "waiting" and w0.get("kind") == "payment_claim" and w0.get("amount_sat") == AMOUNT and
              dd.get("kind") == "claim_on_chain_by" and dd.get("due_height") == by,
              "H3 %s: unlocked and waiting, waiting_for[0] = payment_claim of %d sat by block %d (%s)" %
              (when, AMOUNT, by, wf))
        check([x.get("kind") for x in wf] == ["payment_claim", "chain_in_doubt"],
              "H3 %s: then chain_in_doubt, nothing else (%s)" % (when, [x.get("kind") for x in wf]))
        check(kinds == {"state": "waiting", "kinds": ["payment_claim", "chain_in_doubt"]},
              "H3 %s: without a session, only the kinds (%s)" % (when, kinds))
        check("idle_lock_waiting" in attention_codes(ui), "H3 %s: the attention item idle_lock_waiting is up" % when)
        check(pb.find(r"idle-lock dropped", start=mark)[0] is None, "H3 %s: not locked" % when)

    wl = pb.find(r"idle-lock waiting items=2 round=0 hosting=0", start=mark)[0]
    check(wl is not None and pb.times[wl] >= last + N_S - 0.05, "H3: at N the lock is due and waits (not before N)")
    assert_waiting("at N")
    st, e = ui.call("GET", "/status")
    reason = (((e or {}).get("params") or {}).get("ended") or {}).get("reason")
    check(st in (401, 423) and reason == "idle_lock_waiting", "H3: the session ended with idle_lock_waiting (%s)" % st)
    check(hc.exit_code(timeout=5) is not None and pb.count(r"bundle-deadlines n=0", start=bmark) == 0,
          "H3: the host is gone; the released payment is not settled")
    while time.time() < last + 10 * N_S:
        time.sleep(0.1)
    assert_waiting("at 10 N")
    # the hold ends: the host is back; the payee sends the fulfil again on the new connection
    hc2 = start(exe, "host-2", host_args[:5] + ["127.0.0.1:%s" % port] + host_args[6:], logs, procs)
    # the hold's end: the payee holds its commitment 2, the first without the payment, and has revoked 1
    gap = lock_after_end(pb, r"node-log chan-own channel=%s n=2 " % cb, mark, "H3")
    bal = int(status(hc2, cb).get("member_balance", -1))
    check(bal == AMOUNT, "H3: the payment settled: the payee holds %d sat on the host's side (%d)" % (AMOUNT, bal))
    w, s = ui.wallet()
    check(w == "locked" and ((s or {}).get("lock") or {}).get("since") == "idle", "H3: locked, lock.since idle (%s)" % s)
    # D-idlereg-1 (a finding): IL-8 removes the B10 entry in the batch that records the payment's end, and
    # IL-5 step 4 drops the keys only with the bundle current; the locked watcher must read no deadline
    lw = pb.wait_for(r"lwatch-deadlines n=(\d+) unlock_by=(\d+)", start=mark, timeout=10)
    ub = (((s or {}).get("watching") or {}).get("unlock_by"))
    if (lw is not None and lw.group(1) != "0") or ub:
        B10_STALE[0] = "locked watcher: %s; locked status watching.unlock_by: %s" % (lw.group(0) if lw else None, ub)
    print("     H3: after the lock, B10 as the locked watcher reads it: %s (D-idlereg-1)" % (B10_STALE[0] or "empty"))
    print("     H3: lock %.0f ms after the payment's end" % (gap if gap is not None else -1))


if __name__ == "__main__":
    sys.exit(main())
