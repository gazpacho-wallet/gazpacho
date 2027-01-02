#!/usr/bin/env python3
"""The local API server inside the program (P5): program_api.

    python3 -I tests/program/api_program.py BUILD_DIR

Runs gazpacho-test and the release gazpacho, each in a fresh data folder,
their passphrase layer the wallet's encrypted storage (B3), and talks to the API over loopback as
the interface does (Host, Origin, fetch metadata, the session header):

  1. version and network; mainnet refused before anything opens;
  2. first run from the redirect file the program wrote: the start token,
     create (the 24 words), status (created_not_finished, the chain view
     honestly "unreachable" with --no-chain), finish-setup, then ready;
  3. the event stream, read through the program's one poll loop, carries the
     status change that finish-setup makes;
  4. the core's view and command results (W12): lobby lists empty, a lobby
     404, the core's refusal of a member's call on a host (409 not_a_member)
     as the call's error; then a member program (its own data folder, set up
     the same way): a discovery query held and answered from the command
     result, the core's 409 busy, and an unreachable host;
  5. a wrong passphrase: 401 with retry_after_s and wrong_in_row (open point 42);
  6. lock: refused with hosting_lobby_open while the hosted lobby is Open;
     cancelled, the wallet reads locked without a session;
  7. the release program serves the API too, and its first run works on the
     encrypted storage (create gives 24 words, the node then starts), and its
     output has no NOTIFY lines;
  8. no passphrase and no word of the phrase in any output line; a stop is clean.

The wallet phrase is fixed (review of P5): gazpacho-test is given the new
wallet's entropy (--test-entropy-hex), so the 24 words are known. A BIP-39 word that is
also an ordinary word the program prints or the API answers ("open", "start")
would make a single-word check fail by chance, so the seed was chosen to give
24 words outside that vocabulary:

  1. python3 -I tests/program/api_program.py BUILD --dump-vocab FILE
     runs every step below with a random phrase and writes every lower-case
     word found in the output of both programs and in every API answer
     (tests/program/api_program_vocab.txt is that file);
  2. python3 -I tests/program/api_program.py --choose-seed FILE
     tries SHA-256("gazpacho program_api test seed " + n) for n = 0, 1, ...
     and prints the first n whose 24 words are all outside FILE.

SEED_N below is that n. Every word of the phrase is then checked as a whole
word in all output, and so is every pair of neighbouring words.
Standard library only."""
import base64
import hashlib
import http.client
import json
import math
import os
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

BUILD = sys.argv[1] if len(sys.argv) > 1 else "build"
PASS = "a long enough passphrase, test only"
SEED_TAG = "gazpacho program_api test seed "
SEED_N = 3   # chosen by --choose-seed (docstring)
fails = []
DUMP = []       # --dump-vocab: every output line and API answer
HERE = os.path.dirname(os.path.abspath(__file__))


def can_connect(port):
    try:
        socket.create_connection(("127.0.0.1", port), timeout=2).close()
        return True
    except OSError:
        return False


def wordlist():
    """The BIP-39 English list, read from the interface's copy (web/js/bip39.js)."""
    text = open(os.path.join(HERE, "..", "..", "web", "js", "bip39.js"), encoding="utf-8").read()
    words = " ".join(re.findall(r'"([a-z ]+)"', text)).split()
    words = words[words.index("abandon"):][:2048]
    assert len(words) == 2048 and words[-1] == "zoo" and len(set(words)) == 2048, len(words)
    return words


def phrase_of(entropy):
    """BIP-39: 256 bits of entropy and 8 bits of SHA-256 checksum, 24 words of 11 bits."""
    wl = wordlist()
    bits = int.from_bytes(entropy, "big") << 8 | hashlib.sha256(entropy).digest()[0]
    return [wl[(bits >> (11 * (23 - i))) & 2047] for i in range(24)]


def seed_of(n):
    return hashlib.sha256((SEED_TAG + str(n)).encode()).digest()


def choose_seed(vocab_file):
    vocab = set(open(vocab_file, encoding="utf-8").read().split())
    for n in range(1000000):
        w = phrase_of(seed_of(n))
        if not vocab.intersection(w):
            print("SEED_N = %d" % n)
            print(" ".join(w))
            return 0
    return 1


def check(cond, what, extra=""):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        fails.append(what)
        if extra:
            print("     " + str(extra)[:500])


# the generator point: a valid key that no host here holds
NOBODY_KEY = "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"


def set_up(prog):
    """First run for a second program: the start token, create, finish-setup."""
    if prog.wait_line(r"interface listening") is None:
        return False
    page = open(os.path.join(prog.data, "first-run.html")).read()
    tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
    st, s = prog.call("POST", "/session/start", {"start_token": tok})
    prog.session = s["session"] if st == 200 and s else None
    st, c = prog.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": PASS, "confirm_passphrase": PASS})
    prog.create_answer = len(prog.answers) - 1
    prog.words = (c or {}).get("words", [])
    if st != 200:
        return False
    st, f = prog.call("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
    return st == 200 and f and f.get("state") == "ready"


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Prog:
    def __init__(self, exe, extra=(), seed=None, role="host", dump=True, connect=None):
        self.dir = tempfile.mkdtemp(prefix="gzapi-")
        self.data = os.path.join(self.dir, "d")
        self.port = free_port()
        self.listen = free_port()
        self.dump = dump                  # its answers go into DUMP (the host's phrase checks)
        self.answers = []                 # every answer, for its own secrets scan (review of #79, L3)
        self.create_answer = None
        if role == "host":
            args = [exe, "--data-dir", self.data, "--role", "host", "--listen", "127.0.0.1:%d" % self.listen, "--no-chain",
                    "--interface-port", str(self.port), "--name", "h1"] + list(extra)
        else:                             # a member names a host to connect to: one nobody listens at
            args = [exe, "--data-dir", self.data, "--role", "member", "--connect", connect or NOBODY_KEY + "@127.0.0.1:%d" % self.listen,
                    "--no-chain", "--interface-port", str(self.port), "--name", "m1"] + list(extra)
        if seed is not None:              # the new wallet's entropy (gazpacho-test)
            args += ["--test-entropy-hex", seed.hex()]
        env = dict(os.environ, XDG_RUNTIME_DIR=self.dir)
        # The API's sign-in and set-up, not the tests' passphrase file.
        env.pop("GZP_TEST_PASSPHRASE_FILE", None)
        self.p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, text=True)
        self.lines = []
        self.t = threading.Thread(target=self._read, daemon=True)
        self.t.start()
        self.session = None
        self.limited = 0
        self.last_check = 0.0             # when the last call carrying the password was answered

    def _read(self):
        for line in self.p.stdout:
            self.lines.append(line.rstrip("\n"))

    def wait_line(self, pattern, timeout=15):
        end = time.time() + timeout
        rx = re.compile(pattern)
        while time.time() < end:
            for l in list(self.lines):
                m = rx.search(l)
                if m:
                    return m
            time.sleep(0.05)
        return None

    def call(self, method, path, body=None, session=True):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=20)
        h = {"Host": "127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
             "Sec-Fetch-Dest": "empty"}
        if method != "GET":
            h["Origin"] = "http://127.0.0.1:%d" % self.port
        if session and self.session:
            h["X-Gazpacho-Session"] = self.session
        data = None
        if body is not None:
            data = json.dumps(body)
            h["Content-Type"] = "application/json"
        c.request(method, "/api/v1" + path, data, h)
        r = c.getresponse()
        raw = r.read()
        c.close()
        if self.dump:
            DUMP.append(raw.decode("utf-8", "replace"))
        self.answers.append(raw.decode("utf-8", "replace"))
        if isinstance(body, dict) and "passphrase" in body:
            self.last_check = max(getattr(self, "last_check", 0.0), time.time())   # some callers build a Prog without __init__
        try:
            j = json.loads(raw) if raw else None
        except ValueError:
            j = None
        return r.status, j

    def wait_gate(self):
        """Until the wallet takes the next password check. The second after a check
        (one check a second, storage 12.3) ends at a whole second, rounded up from
        the check's answer + 1 s; the answer came before this test saw it, so the
        gate is clear from the first whole second at or after (the last answer seen
        + 1 s). Only for that one-second delay, not the longer ones after wrong ones."""
        d = math.ceil(getattr(self, "last_check", 0.0) + 1.0) - time.time() + 0.05
        if d > 0:
            time.sleep(d)

    def pcall(self, method, path, body):
        """A call that carries the password: the wallet checks one password a second
        (storage, gz_sc_attempts_right), and answers sooner 429 rate_limited with
        retry_after_s. A client waits that long and asks again; `limited` counts them."""
        n = 0
        for _ in range(5):
            st, j = self.call(method, path, body)
            ra = ((j or {}).get("params") or {}).get("retry_after_s")
            if st != 429 or (j or {}).get("code") != "rate_limited" or ra is None:
                break
            n += 1
            self.limited += 1
            time.sleep(ra + 0.05)
        if n:   # one wait is enough: after retry_after_s the next try is checked
            check(n <= 1, "a password call waits for the limit once at most: %s %s" % (method, path), n)
        return st, j

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
            try:
                self.p.wait(15)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        self.t.join(5)
        return self.p.returncode


def member_queries(p, host):
    """Section 4 on a member: a query held and answered, busy, unreachable."""
    st, q = p.call("POST", "/discovery/query", {"host": host})
    check(st == 202 and q and q.get("query_id", "").startswith("q_") and q.get("state") == "asking",
          "a query: 202 from the core's command result, the query as the view holds it", (st, q))
    st, e = p.call("POST", "/discovery/query", {"host": host})
    check(st == 409 and e and e.get("code") == "busy", "a second query while one asks: the core's 409 busy", (st, e))
    qid = (q or {}).get("query_id", "q_0")
    end, g = time.time() + 20, None
    while time.time() < end:
        st, g = p.call("GET", "/discovery/queries/" + qid)
        if g and g.get("state") != "asking":
            break
        time.sleep(0.5)
    check(g and g.get("state") == "failed" and g.get("failed_because") == "unreachable" and g.get("lobbies") == [],
          "nobody at that address: the query failed, unreachable", g)


def activity_items(p, show=None, want=None, tries=20):
    """GET /activity, every page; waits (up to about 5 s) until `want(items)` holds."""
    items = []
    for _ in range(tries):
        items, cur = [], None
        while True:
            q = "/activity?limit=2" + ("&show=" + show if show else "") + ("&cursor=" + cur if cur else "")
            st, pg = p.call("GET", q)
            check(st == 200 and pg is not None and isinstance(pg.get("items"), list), "activity: a page answers", (st, pg))
            items += (pg or {}).get("items") or []
            cur = (pg or {}).get("next_cursor")
            if not cur:
                break
        if want is None or want(items):
            break
        time.sleep(0.25)
    return items


def activity_checks(h, ms, lids, hosted):
    """local-api.md 19 through the programs: each act the gate test made has exactly one entry,
    with who decided, the rule and the saved copy."""
    kinds = lambda it: [x.get("kind") for x in it]
    # the host: its lobby opened, by the person, terms saved
    hi = activity_items(h, want=lambda it: "lobby_opened" in kinds(it))
    lo = [x for x in hi if x.get("kind") == "lobby_opened"]
    check(len(lo) == 1 and lo[0].get("who_decided") == "you" and lo[0].get("lobby_id") == hosted and
          lo[0].get("has_saved_copy") is True, "activity: the host's lobby_opened, once, by you, with a saved copy", hi)
    if lo:
        st, one = h.call("GET", "/activity/" + lo[0]["id"])
        check(st == 200 and one and (one.get("saved_copy") or {}).get("terms") is not None and
              one["saved_copy"].get("saved_at") == lo[0].get("at"),
              "activity: the host's saved copy holds the terms as opened", (st, one))
    # member 1: joined (you), then left by its own leave
    m0 = activity_items(ms[0], want=lambda it: "left" in kinds(it))
    j = [x for x in m0 if x.get("kind") == "joined"]
    left = [x for x in m0 if x.get("kind") == "left"]
    check(len(j) == 1 and j[0].get("who_decided") == "you" and j[0].get("lobby_id") == lids[0] and j[0].get("has_saved_copy") is True,
          "activity: member 1 joined once, by you, with a saved copy", m0)
    check(len(left) == 1 and left[0].get("who_decided") == "you" and left[0].get("lobby_id") == lids[0],
          "activity: member 1 left once, by you", m0)
    check(m0 and m0[0].get("kind") == "left" and int(m0[0]["id"][4:]) > int(j[0]["id"][4:]) if j and m0 else False,
          "activity: newest first, numbers rising", kinds(m0))
    if j:
        st, one = ms[0].call("GET", "/activity/" + j[0]["id"])
        sc = (one or {}).get("saved_copy") or {}
        check(st == 200 and sc.get("terms") is not None and sc.get("conditions") is not None and sc.get("fit") is not None,
              "activity: the join's saved copy: terms, fit and conditions", (st, one))
    # member 2: refused by the app under its conditions, with both numbers, nothing signed
    m1 = activity_items(ms[1], show="refusals", want=lambda it: len(it) >= 1)
    check(len(m1) == 1 and m1[0].get("kind") == "refused" and m1[0].get("who_decided") == "the_app" and
          (m1[0].get("rule") or {}).get("code") == "my_conditions" and m1[0].get("lobby_id") == lids[1] and
          (m1[0].get("params") or {}).get("nothing_signed") is True,
          "activity: member 2's refusal, once, by the app under my_conditions, nothing signed", m1)
    fl = ((m1[0].get("params") or {}).get("failures") or []) if m1 else []
    check(any(f.get("condition") == "min_members" and f.get("yours") == 4 and f.get("offered") == 3 for f in fl),
          "activity: the refusal names min_members, yours 4, offered 3", fl)
    if m1:
        st, one = ms[1].call("GET", "/activity/" + m1[0]["id"])
        cond = ((one or {}).get("saved_copy") or {}).get("conditions") or {}
        check(st == 200 and cond.get("min_members") == 4, "activity: the refusal's saved conditions are the tightened ones", (st, one))
    by_app = activity_items(ms[1], show="by_app")
    check(all(x.get("who_decided") == "the_app" for x in by_app) and any(x.get("kind") == "refused" for x in by_app),
          "activity: show=by_app holds only the app's acts", by_app)
    # unknown ids and values
    st, e = ms[0].call("GET", "/activity/act_999999")
    check(st == 404, "activity: an unknown id: 404", (st, e))
    st, e = ms[0].call("GET", "/activity?show=everything")
    check(st == 400 and e and e.get("field") == "?show", "activity: an unknown show: 400 at ?show", (st, e))
    st, e = ms[0].call("GET", "/activity?cursor=act_x")
    check(st == 400 and e and e.get("field") == "?cursor", "activity: a bad cursor: 400 at ?cursor", (st, e))
    st, e = ms[0].call("GET", "/activity?limit=201")
    check(st == 400 and e and e.get("field") == "?limit", "activity: a limit past 200: 400 at ?limit", (st, e))
    # the program's log names every entry it saved, once
    for p in [h] + ms:
        ids = [l.split(" id=")[1].split()[0] for l in p.lines if "activity saved" in l and " id=" in l]
        check(len(ids) == len(set(ids)) and len(ids) >= 1, "activity: each entry is logged once as saved", ids)


def gate_after_seat_ends(exe):
    """14.3 rule 1 through the programs: a member's per-lobby gate is closed once its
    seat ends, after a leave and after a refusal (review of #79; the core used to keep
    it open, with its scoped secret, until the slot closed). A host and two members,
    with --test-engines 0 (net.h, single_key)."""
    te0 = ["--test-engines", "0"]
    dl = int(time.time()) + 3600
    h = Prog(exe, extra=te0 + ["--test-kdf-floor"], dump=False)
    ms = []
    try:
        check(set_up(h), "gate: the host, set up", h.lines[-5:])
        k = h.wait_line(r"host key=([0-9a-f]{66})")
        addr = "%s@127.0.0.1:%d" % (k.group(1) if k else NOBODY_KEY, h.listen)
        draft = {"name": "g", "target": 4, "minimum": 3, "listed": True, "deadline_at": dl}
        st, pv = h.call("POST", "/host/preview", draft)
        st, op = h.pcall("POST", "/host/lobbies", {"request_id": "GateSeatEndsOpen001", "draft": draft,
                                                 "draft_digest": (pv or {}).get("draft_digest"),
                                                 "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"), "passphrase": PASS})
        check(200 <= st < 300, "gate: the host opens a lobby", (st, op))
        lids = []
        for n in range(2):
            m = Prog(exe, role="member", extra=te0 + ["--test-kdf-floor"], dump=False, connect=addr)
            ms.append(m)
            check(set_up(m), "gate: member %d, set up" % (n + 1), m.lines[-5:])
            st, q = m.call("POST", "/discovery/query", {"host": addr})
            g = None
            for _ in range(30):
                st, g = m.call("GET", "/discovery/queries/" + str((q or {}).get("query_id")))
                if g and g.get("state") != "asking":
                    break
                time.sleep(0.5)
            lid = ((g or {}).get("lobbies") or ["lob_none"])[0]
            lids.append(lid)
            st, lo = m.call("GET", "/lobbies/" + lid)
            digest = ((lo or {}).get("terms") or {}).get("current", {}).get("digest")
            # rev2nd194 M1: this program signs INTERIM trees, which pay nobody at the end date, so the
            # join screen gets no design-2 exit cost (exit_cost null) until the design-2 lobby profile exists.
            check(lo is not None and "exit_cost" in lo and lo["exit_cost"] is None,
                  "gate: member %d gets no design-2 exit cost on an INTERIM lobby" % (n + 1), (lo or {}).get("exit_cost"))
            st, j = m.pcall("POST", "/lobbies/%s/join" % lid, {"request_id": "GateSeatEndsJoin%03d" % n, "seen_current_digest": digest,
                                                               "ready": True, "passphrase": PASS})
            you = {}
            for _ in range(40):
                st, lo = m.call("GET", "/lobbies/" + lid)
                you = (lo or {}).get("you") or {}
                if you.get("seat") == "ready":
                    break
                time.sleep(0.25)
            check(you.get("seat") == "ready" and (you.get("gate") or {}).get("state") == "open",
                  "gate: member %d joined ready, its gate open" % (n + 1), you)

        def closed_soon(m, lid):
            you = {}
            for _ in range(4):                    # within about a second: the step that ends the seat
                time.sleep(0.25)
                st, lo = m.call("GET", "/lobbies/" + lid)
                you = (lo or {}).get("you") or {}
                if you.get("seat") in ("left", "none", "refused") and (you.get("gate") is None or you["gate"].get("state") == "closed"):
                    return True, you
            return False, you

        st, e = ms[0].call("POST", "/lobbies/%s/leave" % lids[0], {"request_id": "GateSeatEndsLeave01"})
        ok, you = closed_soon(ms[0], lids[0])
        check(200 <= st < 300 and ok, "gate: after a leave, you.gate is closed (14.3 rule 1)", (st, you))
        st, c = ms[1].call("GET", "/conditions")
        tight = {k2: v for k2, v in ((c or {}).get("conditions") or {}).items()}
        tight["min_members"] = 4                  # past the lobby's minimum of 3: its own check refuses
        st, r = ms[1].call("PUT", "/conditions", {"conditions": tight, "based_on_version": (c or {}).get("version"),
                                                  "preset": (c or {}).get("preset"), "confirm_loosens": []})
        ok, you = closed_soon(ms[1], lids[1])
        check(st == 200 and ok, "gate: after a refusal, you.gate is closed (14.3 rule 1)", (st, r, you))
        # the host's status names the refusal (local-api.md 11.4): member_refused for its lobby,
        # hosted, one seat, from the core's attention item
        att = []
        for _ in range(20):
            st, hs = h.call("GET", "/status")
            att = [x for x in ((hs or {}).get("attention") or []) if x.get("code") == "member_refused"]
            if att:
                break
            time.sleep(0.25)
        check(len(att) == 1 and att[0].get("lobby_id") == (op or {}).get("id") and att[0].get("lobby_role") == "hosted" and
              att[0].get("tier") == "important" and (att[0].get("params") or {}).get("count") == 1,
              "gate: the host's status has member_refused for its lobby, hosted, one seat (11.4)", att)
        activity_checks(h, ms, lids, (op or {}).get("id"))
    finally:
        for m in ms:
            m.stop()
        h.stop()
    for m in ms:
        check(not any(PASS in l for l in m.lines), "gate: a member's passphrase is in no output line")
        shutil.rmtree(m.dir, ignore_errors=True)
    shutil.rmtree(h.dir, ignore_errors=True)


def events(prog, until_topic, timeout=10):
    """Read the event stream with the session header until a change of the topic."""
    s = socket.create_connection(("127.0.0.1", prog.port), timeout=timeout)
    req = ("GET /api/v1/events HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nSec-Fetch-Site: same-origin\r\n"
           "Sec-Fetch-Mode: cors\r\nSec-Fetch-Dest: empty\r\nX-Gazpacho-Session: %s\r\n\r\n") % (prog.port, prog.session)
    s.sendall(req.encode())
    got = b""
    end = time.time() + timeout
    return s, got, end


def main():
    exe_t = os.path.join(BUILD, "program", "gazpacho-test")
    exe_r = os.path.join(BUILD, "program", "gazpacho")

    # 1. mainnet refused before anything opens
    d = tempfile.mkdtemp(prefix="gzapi-main-")
    r = subprocess.run([exe_t, "--data-dir", os.path.join(d, "x"), "--role", "member", "--network", "mainnet", "--no-chain"],
                       capture_output=True, text=True, timeout=20)
    check(r.returncode != 0 and "refusing" in r.stderr and "mainnet" in r.stderr, "mainnet is refused", r.stderr)
    check(not os.path.exists(os.path.join(d, "x")), "nothing opened for mainnet")
    shutil.rmtree(d, ignore_errors=True)

    fixed = None if DUMP_FILE or SEED_N is None else phrase_of(seed_of(SEED_N))
    p = Prog(exe_t, ("--test-kdf-floor",), seed=None if fixed is None else seed_of(SEED_N))
    try:
        m = p.wait_line(r"interface listening http://127\.0\.0\.1:(\d+)/")
        check(m is not None and int(m.group(1)) == p.port, "the program's API server listens", p.lines[-5:])
        check(p.wait_line(r"unlock encrypted-storage") is not None and p.wait_line(r"locked: waiting for the local interface"),
              "the passphrase layer is the encrypted storage, and the program waits locked for the interface")
        check(p.wait_line(r"ready incarnation=", timeout=1) is None and not can_connect(p.listen),
              "locked: no node and no listener before the set-up")
        st, v = p.call("GET", "/version")
        check(st == 200 and v and v.get("network") == "signet" and v.get("api", "").startswith("1."), "version: signet", v)
        st, s = p.call("GET", "/session")
        check(st == 200 and s and s.get("wallet") == "none", "no wallet at first", s)

        # 2. first run
        page = open(os.path.join(p.data, "first-run.html")).read()
        tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
        st, s = p.call("POST", "/session/start", {"start_token": tok})
        check(st == 200 and s and s.get("kind") == "setup", "the start token gives a setup session", s)
        p.session = s["session"] if s else None
        st, c = p.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": PASS, "confirm_passphrase": PASS})
        words = c.get("words", []) if c else []
        check(st == 200 and len(words) == 24, "create gives the 24 words", st)
        create_answer = len(DUMP) - 1
        if fixed is not None:
            check(words == fixed, "the words are the fixed test phrase's")
        st, s = p.call("GET", "/status")
        check(st == 200 and s and s.get("wallet") == "created_not_finished", "status: created, not finished", s and s.get("wallet"))
        check(s and s.get("connection", {}).get("chain", {}).get("state") == "unreachable",
              "the chain view is honest: unreachable with no chain", s and s.get("connection"))
        check(s and s.get("network", {}).get("id") == "signet", "status names the network")

        # 3. the event stream through the program's loop: finish-setup changes the status
        sock = socket.create_connection(("127.0.0.1", p.port), timeout=10)
        sock.sendall(("GET /api/v1/events HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nSec-Fetch-Site: same-origin\r\nSec-Fetch-Mode: cors\r\n"
                      "Sec-Fetch-Dest: empty\r\nX-Gazpacho-Session: %s\r\n\r\n" % (p.port, p.session)).encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            buf += sock.recv(4096)
        check(buf.startswith(b"HTTP/1.1 200"), "the event stream opens", buf[:80])
        st, f = p.call("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        check(st == 200 and f and f.get("state") == "ready", "finish-setup", f)
        end = time.time() + 5
        while b'"topic":"status"' not in buf and time.time() < end:
            try:
                buf += sock.recv(4096)
            except socket.timeout:
                break
        check(b'"topic":"status"' in buf, "the stream carries the status change", buf[-200:])
        stream_bytes = buf
        sock.close()
        st, s = p.call("GET", "/status")
        check(st == 200 and s.get("wallet") == "ready", "status: ready", s.get("wallet"))

        # 3b. the factories of a wallet that has none, through the real program and its router (both reviews
        # of #426): the status counts none and does not call the list incomplete; both listings the screens
        # ask for are answered; a value of another list, or none of any, is refused with its pointer
        st, s = p.call("GET", "/status")
        wt = (s or {}).get("watching") or {}
        check(st == 200 and wt.get("factories_watched") == 0 and "factories_incomplete" not in wt and
              wt.get("state") == "nothing_to_watch", "status: no factory watched, the list whole, nothing to watch", wt)
        for q in ("", "?show=watched", "?show=all", "?show=watched&limit=200", "?limit=50"):
            st, l = p.call("GET", "/factories" + q)
            check(st == 200 and l and l.get("items") == [] and l.get("next_cursor") is None and "incomplete" not in l and
                  "left_out" not in l, "GET /factories%s: 200, empty and whole" % q, (st, l))
        for q in ("?show=fits", "?show=x", "?show=", "?show=payments"):
            st, e = p.call("GET", "/factories" + q)
            check(st == 400 and e and e.get("code") == "bad_value" and e.get("field") == "?show",
                  "GET /factories%s: 400 bad_value at ?show" % q, (st, e))
        st, e = p.call("GET", "/factories?cursor=fac_nothere")
        check(st == 400 and e and e.get("code") == "cursor_expired", "an unknown cursor: 400 cursor_expired", (st, e))

        # 4. the core's view and its command results (W12): no lobby yet, a lobby
        # the view does not hold is 404; a refusal the core gives arrives as the
        # call's error (a query is a member's call: on this host, 409
        # not_a_member). On a member program: a held call answered from the
        # command result (202, the object it made, read back from the view), the
        # core's 409 busy, and a host that is not there: the query fails, unreachable
        st, l = p.call("GET", "/lobbies?show=all")
        check(st == 200 and l and l.get("items") == [], "lobbies: an empty list before any query", l)
        st, l = p.call("GET", "/lobbies/lob_nothing")
        check(st == 404, "a lobby the view does not hold: 404", l)
        # leaving alone (16.3): a factory the view does not hold is 404; the
        # confirm echoes its preview, so preview_id and the amount are required
        # (400 missing_field, before the passphrase is looked at)
        st, e = p.call("POST", "/factories/fac_nothing/leave-alone/preview", {})
        check(st == 404, "leave-alone preview of a factory the view does not hold: 404", (st, e))
        full = {"request_id": "leave_request_00000001", "preview_id": "00" * 16, "confirm": "leave_alone",
                "confirm_amount_sat_estimate": 0, "passphrase": PASS}
        for k in ("preview_id", "confirm_amount_sat_estimate"):
            body = dict((a, b) for a, b in full.items() if a != k)
            st, e = p.call("POST", "/factories/fac_nothing/leave-alone", body)
            check(st == 400 and e and e.get("code") == "missing_field" and e.get("field") == "/" + k,
                  "leave-alone without %s: 400 missing_field" % k, (st, e))
        # the cooperative close (16.5): a factory the view does not hold is 404 on every call; the approval is
        # kind A with confirm "close" and the host's close echoes a preview (400 missing_field first)
        for m, path, body in (("GET", "/factories/fac_nothing/close", None),
                              ("POST", "/factories/fac_nothing/close/preview", {}),
                              ("POST", "/factories/fac_nothing/close/decline", {"request_id": "close_decline_0001"})):
            st, e = p.call(m, path, body)
            check(st == 404 and e and e.get("code") == "not_found", "%s %s of a factory not held: 404" % (m, path), (st, e))
        full = {"request_id": "close_approve_000001", "confirm": "close", "passphrase": PASS}
        for k in ("confirm", "passphrase"):
            body = dict((a, b) for a, b in full.items() if a != k)
            st, e = p.call("POST", "/factories/fac_nothing/close/approve", body)
            check(st == 400 and e and e.get("code") == "missing_field" and e.get("field") == "/" + k,
                  "close approve without %s: 400 missing_field" % k, (st, e))
        st, e = p.call("POST", "/factories/fac_nothing/close", {"request_id": "close_start_00000001", "confirm": "close"})
        check(st == 400 and e and e.get("code") == "missing_field" and e.get("field") == "/preview_id",
              "the host's close without its preview: 400 missing_field", (st, e))
        st, e = p.call("POST", "/factories/fac_nothing/close/preview", {"feerate_sat_kvb": "fast"})
        check(st == 400 and e and e.get("field") == "/feerate_sat_kvb", "a preview rate that is not a number: 400", (st, e))
        st, e = p.call("POST", "/discovery/query", {"host": "not a host"})
        check(st == 400 and e and e.get("code") == "bad_host_address", "a host address that is not one: 400", e)
        # a deadline is the person's and in the future (15.1): none, or one past, is a problem of
        # the draft and it cannot be opened (T1's own deadline is a fixed date, long past)
        DL = int(time.time()) + 3600
        st, pv = p.call("POST", "/host/preview", {"name": "x", "target": 3, "minimum": 3})
        check(st == 200 and pv and pv.get("can_open") is False and pv.get("cannot_open_because") == ["problems"] and
              pv.get("problems") == [{"field": "/deadline_at", "code": "deadline_missing"}],
              "a draft with no deadline: deadline_missing", (st, pv))
        st, pv = p.call("POST", "/host/preview", {"name": "x", "target": 3, "minimum": 3, "deadline_at": int(time.time()) - 60})
        check(st == 200 and pv and pv.get("can_open") is False and
              pv.get("problems") == [{"field": "/deadline_at", "code": "deadline_past"}],
              "a draft whose deadline has passed: deadline_past", (st, pv))
        st, e = p.pcall("POST", "/host/lobbies", {"request_id": "OpenDeadlinePast0001",
                                                "draft": {"name": "x", "target": 3, "minimum": 3, "deadline_at": int(time.time()) - 60},
                                                "draft_digest": "0" * 64, "confirm_funding_sat": 0, "passphrase": PASS})
        check(st == 409 and e and e.get("code") == "deadline_past", "opening it is refused: 409 deadline_past", (st, e))
        # a draft the terms refuse (terms.md type 12: the minimum is 3 to target) cannot be
        # opened, and says why; the same draft with a minimum of 3 can
        st, pv = p.call("POST", "/host/preview", {"name": "x", "target": 3, "minimum": 2, "deadline_at": DL})
        check(st == 200 and pv and pv.get("can_open") is False and pv.get("cannot_open_because") == ["bad_terms"] and
              "as_members_see_it" in pv and pv["as_members_see_it"] is None,
              "a draft with minimum 2: can_open false, bad_terms, no terms to show", (st, pv))
        st, pv = p.call("POST", "/host/preview", {"name": "x", "target": 3, "minimum": 3, "deadline_at": DL})
        seen = (pv or {}).get("as_members_see_it") or {}
        check(st == 200 and pv and pv.get("can_open") is True and pv.get("draft_digest"),
              "the same draft with minimum 3: can_open", (st, pv))
        # 15.1: the preview shows the terms as members will see them, not signed yet (the
        # interface renders this object; without it the page stopped before the reasons)
        check(seen.get("outer", {}).get("minimum") == 3 and seen.get("outer", {}).get("target") == 3 and
              seen.get("signatures_checked") is False and seen.get("fingerprint") is None and
              "joining_fee_sat" in seen.get("ranges", {}),
              "the preview's as_members_see_it: the draft's terms, unsigned", seen)
        # rev447b L0 (terms.md 9, local-api.md 15.1; D-cdelay-9): the test build's draft may name the claim delay.
        # In bounds it is the terms' own; out of bounds it is still a draft, with a warning that names both
        # values; what a record cannot hold is no draft at all.
        cdraft = {"name": "x", "target": 3, "minimum": 3, "deadline_at": DL}
        st, cv = p.call("POST", "/host/preview", dict(cdraft, claim_delay_blocks=144))
        check(st == 200 and cv and cv.get("can_open") is True and cv.get("warnings") == [] and
              ((cv.get("as_members_see_it") or {}).get("outer") or {}).get("claim_delay_blocks") == 144 and
              cv.get("draft_digest") and cv.get("draft_digest") != (pv or {}).get("draft_digest"),
              "a draft with claim_delay_blocks 144: its own terms, the term shown, no warning", (st, cv))
        check("claim_delay_blocks" in seen.get("outer", {}) and seen["outer"]["claim_delay_blocks"] is None,
              "the draft without it shows the term as null", seen.get("outer"))
        st, cv = p.call("POST", "/host/preview", dict(cdraft, claim_delay_blocks=65535))
        cw = [w for w in ((cv or {}).get("warnings") or []) if w.get("code") == "claim_delay_out_of_bounds"]
        co = ((cv or {}).get("as_members_see_it") or {}).get("outer") or {}
        ceiling = min(1008, co.get("lifetime_blocks", 0) + co.get("winddown_blocks", 0))   # terms.md 9
        check(st == 200 and cv and len(cw) == 1 and cw[0].get("field") == "/claim_delay_blocks" and ceiling >= 144 and
              cw[0].get("bound_blocks") == ceiling and cw[0].get("offered_blocks") == 65535 and
              co.get("claim_delay_blocks") == 65535,
              "claim_delay_blocks 65,535: a warning with the ceiling (the lower of 1,008 and the factory's life) and "
              "the value", (st, ceiling, (cv or {}).get("warnings")))
        st, cv = p.call("POST", "/host/preview", dict(cdraft, claim_delay_blocks=143))
        cw = [w for w in ((cv or {}).get("warnings") or []) if w.get("code") == "claim_delay_out_of_bounds"]
        check(st == 200 and cv and len(cw) == 1 and cw[0].get("bound_blocks") == 144 and cw[0].get("offered_blocks") == 143,
              "claim_delay_blocks 143: a warning with the floor 144 and the value", (st, (cv or {}).get("warnings")))
        for cd in (0, -1, 65536):
            st, cv = p.call("POST", "/host/preview", dict(cdraft, claim_delay_blocks=cd))
            check(st == 200 and cv and cv.get("can_open") is False and cv.get("cannot_open_because") == ["bad_terms"] and
                  cv.get("as_members_see_it") is None and cv.get("draft_digest") is None,
                  "claim_delay_blocks %d: no terms, bad_terms" % cd, (st, cv))
        # opening it answers the hosted lobby as the view holds it (15.2), though the core
        # gives its result before the view object: the answer waits for that object
        draft = {"name": "x", "target": 3, "minimum": 3, "deadline_at": DL}
        st, op = p.pcall("POST", "/host/lobbies", {"request_id": "OpenFromProgramApi01", "draft": draft,
                                                 "draft_digest": (pv or {}).get("draft_digest"),
                                                 "confirm_funding_sat": (pv or {}).get("funding_at_target_sat"),
                                                 "passphrase": PASS})
        check(200 <= st < 300 and op and str(op.get("id", "")).startswith("lob_") and op.get("stage") == "open",
              "open: the hosted lobby itself, with its id and stage", (st, op))
        # the limit holds (storage: one password check a second): a sign-in at once after
        # a check is refused 429 rate_limited with retry_after_s, never checked. The
        # storage keeps the delay's end in whole seconds, rounded up (12.3), so a
        # sign-in under a second after the check is refused, and one that lands later
        # is rightly checked; the open's answer waits for its view object, which under
        # load can take that long (CI run 48758054832). An accepted sign-in is itself a
        # fresh check: the next sign-in, sent at once, must be refused, unless that
        # pair too is a second or more apart.
        # Five pairs cannot all do so; a limiter that never refuses still fails here.
        tries = []
        for _ in range(5):
            st, e = p.call("POST", "/session", {"passphrase": PASS})
            tries.append((st, (e or {}).get("code")))
            if st != 200:
                break
            p.session = e.get("session") or p.session   # the sign-in's session takes over (handover)
        check(st == 429 and e and e.get("code") == "rate_limited" and ((e.get("params") or {}).get("retry_after_s") or 0) >= 1,
              "a second password check within the second: 429 rate_limited with retry_after_s", (st, e, tries))
        st, hl = p.call("GET", "/host/lobbies/" + str((op or {}).get("id")))
        check(st == 200 and hl and hl.get("id") == (op or {}).get("id"), "the opened lobby reads back", (st, hl))
        host = NOBODY_KEY + "@127.0.0.1:%d" % free_port()
        st, e = p.call("POST", "/discovery/query", {"host": host})
        check(st == 409 and e and e.get("code") == "not_a_member",
              "a query on a host: the core's refusal (409 not_a_member) as the call's error", (st, e))
        # the member has the same fixed phrase (its own data folder), so the
        # same whole-word scan holds for it: its output and every answer but
        # its create's carry no word of the 24 and never the passphrase
        m = Prog(exe_t, ("--test-kdf-floor",), role="member", dump=False, seed=None if fixed is None else seed_of(SEED_N))
        try:
            check(set_up(m), "a member program, set up", m.lines[-5:])
            # local-api.md 18: a member's wallet that is not open says so, and no figure stands for what it does not know
            st, wa = m.call("GET", "/wallet")
            check(st == 200 and wa and wa.get("state") == "not_open" and wa.get("coins") == [] and
                  all(k in wa and wa[k] is None for k in ("free_sat", "unconfirmed_sat", "set_aside_sat", "waiting_sat", "as_of_height")),
                  "a member's wallet before it is open: not_open, no figure and no 0", (st, wa))
            st, sa = m.call("GET", "/status")
            mo = (sa or {}).get("money") or {}
            check(st == 200 and sa.get("coins", 0) is None and mo.get("on_chain_free_sat", 0) is None and
                  mo.get("set_aside_sat", 0) is None, "its status: coins null, and no figure on chain", mo)
            member_queries(m, host)
            # PUT /conditions names the version it changes (7.4; review of #79, L4)
            st, e = m.call("PUT", "/conditions", {"conditions": {"min_members": 2}})
            check(st == 400 and e and e.get("code") == "missing_field" and e.get("field") == "/based_on_version",
                  "conditions without based_on_version: 400, never the current version", (st, e))
        finally:
            m.stop()
        mtexts = ["\n".join(m.lines)] + [a for i, a in enumerate(m.answers) if i != m.create_answer]
        if DUMP_FILE:                         # the member's words count in the vocabulary too
            DUMP.extend(mtexts)
        check(not any(PASS in t for t in mtexts), "the member: the passphrase is in no output line and no answer")
        if fixed is not None:
            check(getattr(m, "words", None) == fixed, "the member's words are the fixed phrase's")
            mflat = [" " + re.sub(r"[^a-z]+", " ", t.lower()) + " " for t in mtexts]
            found = sorted({w for t in mflat for w in set(fixed) if " %s " % w in t})
            check(not found, "the member: no word of the 24 in its output or any answer but create's", found)
        shutil.rmtree(m.dir, ignore_errors=True)

        # view_pending (7.4): a third program whose hosted-lobby views never reach the API
        # (--test-drop-view 3). Its open is taken by the core, but the object never comes:
        # 503 view_pending with the request id, never a 2xx without the object.
        # --test-hold-request: that call's 2 s wait for its view starts only when a retry
        # with its id has been told 409, so the retry lands while it waits on any machine.
        v = Prog(exe_t, extra=["--test-drop-view", "3", "--test-hold-request", "OpenViewNeverComes01",
                               "--test-kdf-floor"], dump=False)
        try:
            check(set_up(v), "a host whose hosted-lobby views are dropped, set up", v.lines[-5:])
            st, pv3 = v.call("POST", "/host/preview", {"name": "x", "target": 3, "minimum": 3, "deadline_at": DL})
            body = {"request_id": "OpenViewNeverComes01", "draft": {"name": "x", "target": 3, "minimum": 3, "deadline_at": DL},
                    "draft_digest": (pv3 or {}).get("draft_digest"),
                    "confirm_funding_sat": (pv3 or {}).get("funding_at_target_sat"), "passphrase": PASS}
            # a retry while the first call waits for its view (review B of #55, L-1): told to
            # try again at once, never given the first's answer nor held for good
            got = {}

            # one password check a second: the gate is clear before the first. The core's
            # result for the open comes after the first's password check was answered, so
            # once its line is seen the retry waits out that check's second (wait_gate) and
            # is itself checked; the first still waits for its view, held by the hook until
            # the retry has its answer, and then 2 s more.
            v.wait_gate()
            t0 = time.time()

            def first():
                got["a"] = v.call("POST", "/host/lobbies", body)
                got["t"] = time.time()
            th = threading.Thread(target=first)
            th.start()
            taken = v.wait_line(r"command-result id=OpenViewNeverComes01 status=20[01]", timeout=30)
            check(taken is not None and "a" not in got, "the first open: taken by the core, its answer still held", v.lines[-8:])
            v.last_check = max(getattr(v, "last_check", 0.0), time.time())
            v.wait_gate()
            t1 = time.time()
            st2, e2 = v.call("POST", "/host/lobbies", body)
            t2 = time.time()
            first_open = "a" not in got
            th.join(70)
            # "at once": the retry is answered within a second of being sent, while the first
            # is still held, and well before the first's own answer (its 2 s start at this
            # answer), so a retry handed the first's answer, or held, fails here
            check(st2 == 409 and e2 and e2.get("code") == "request_in_progress" and
                  (e2.get("params") or {}).get("request_id") == "OpenViewNeverComes01" and first_open and
                  t2 - t1 < 1.0 and got.get("t", 0) - t2 >= 1.5,
                  "a retry while it waits: 409 request_in_progress at once", (st2, e2, t2 - t1, got.get("t", 0) - t2))
            st, e = got.get("a", (0, None))
            check(st == 503 and e and e.get("code") == "view_pending" and
                  (e.get("params") or {}).get("request_id") == "OpenViewNeverComes01" and time.time() - t0 >= 1.5,
                  "the object never reaches the view: 503 view_pending, with the request id", (st, e))
            check(v.wait_line(r"command-result id=OpenViewNeverComes01 status=20[01]") is not None,
                  "the core took the open (its result was 2xx)", v.lines[-8:])
            # many such waits leave no held call behind: the table is never full (no 429). The
            # replays carry the password, so they come a second after the last check (storage's
            # limit, checked above): a 429 here is the held table's, never the limit's
            v.wait_gate()
            codes = []
            for k in range(3):
                st3, e3 = v.call("POST", "/host/lobbies", body)
                codes.append((st3, (e3 or {}).get("code")))
            check(all(c == (503, "view_pending") for c in codes), "a replay that waits again: view_pending each time, never 429", codes)
        finally:
            v.stop()
        check(not any(PASS in l for l in v.lines), "the third program: the passphrase is in no output line")
        shutil.rmtree(v.dir, ignore_errors=True)

        gate_after_seat_ends(exe_t)

        # 5. a wrong passphrase: when to try again, and how many in a row
        p.wait_gate()
        keep = p.session
        p.session = None
        st, e = p.call("POST", "/session", {"passphrase": "not the passphrase at all"})
        par = (e or {}).get("params", {})
        check(st == 401 and e.get("code") == "wrong_passphrase" and par.get("wrong_in_row") == 1 and par.get("retry_after_s", 0) >= 1,
              "wrong passphrase: retry_after_s and wrong_in_row", e)
        # One owner of attempts.gza (storage 12.3): the wallet. The API server
        # keeps no count of its own in it (two writers left a block the
        # wallet read as running at the next try: review A's re-confirmation
        # follow-up, run 32).
        check(not any("wrong passphrase (" in l for l in p.lines),
              "the API server keeps no attempts count of its own: the wallet's is the one", [l for l in p.lines if "wrong passphrase (" in l][:2])
        # Obeying retry_after_s exactly, the next try is checked: here, the right
        # password signs in (the server's view of the delay and the wallet's are one).
        time.sleep(par.get("retry_after_s", 1) + 0.05)
        st, s2 = p.call("POST", "/session", {"passphrase": PASS})
        check(st == 200 and s2 and s2.get("session"), "after retry_after_s the right password is checked and signs in", (st, s2))
        p.session = keep

        # 6. lock. While it hosts an Open lobby the lock is refused, naming the
        # lobby (4.7, 4.10 IL-6); cancelled, the lock goes through.
        lid = str((op or {}).get("id"))
        st, k = p.call("POST", "/wallet/lock", {"confirm": "lock_wallet"})
        check(st == 409 and k and k.get("code") == "hosting_lobby_open" and (k.get("params") or {}).get("lobby_ids") == [lid],
              "lock while hosting an Open lobby: 409 hosting_lobby_open with its id", (st, k))
        st, s = p.call("GET", "/status")
        check(st == 200 and s and s.get("wallet") == "ready", "the refused lock leaves the wallet unlocked", s and s.get("wallet"))
        st, e = p.call("POST", "/host/lobbies/%s/cancel" % lid, {"request_id": "CancelBeforeLock0001"})
        check(200 <= st < 300, "the hosted lobby is cancelled", (st, e))
        for _ in range(50):
            st, k = p.call("POST", "/wallet/lock", {"confirm": "lock_wallet"})
            if st != 409 or (k or {}).get("code") != "hosting_lobby_open":
                break
            time.sleep(0.1)
        check(st == 202 and k and k.get("wallet") == "locked", "lock", k)
        p.session = None
        st, s = p.call("GET", "/status")
        check(st == 200 and s and s.get("wallet") == "locked", "the locked status without a session", s)

        # 6b. lock stops the node (unlock.h; local-api.md 4.7): a locked program
        # answers no host, and an unlock starts the node again (review M5)
        check(p.wait_line(r"node-stopped-locked") is not None, "lock stops the node", p.lines[-6:])
        # The transport's static key (from the seed; the host's long-term key)
        # goes with the lock and comes back the same at the unlock (review A's
        # confirmation of PR 54, M-1).
        hk = p.wait_line(r"host key=([0-9a-f]{66})", timeout=1)
        check(p.wait_line(r"transport-key wiped zero=1 peers=0", timeout=5) is not None,
              "lock wipes the transport's static key; no transport holds it")
        check(p.wait_line(r"ready incarnation=1 ") is not None and not can_connect(p.listen),
              "a locked program answers no host: its listener is closed")
        p.wait_gate()
        st, s = p.call("POST", "/session", {"passphrase": PASS})
        check(st == 200 and s and s.get("session"), "unlock", (st, s))
        p.session = s.get("session") if s else None
        check(p.wait_line(r"node-starting-unlocked") is not None, "an unlock starts the node again")
        end = time.time() + 15
        while time.time() < end and not can_connect(p.listen):
            time.sleep(0.2)
        check(can_connect(p.listen), "the listener is open again after the unlock")
        check(p.wait_line(r"ready incarnation=2 ") is not None, "the node started as a new incarnation")
        rk = p.wait_line(r"transport-key restored key=([0-9a-f]{66})", timeout=1)
        check(hk is not None and rk is not None and rk.group(1) == hk.group(1),
              "the unlock derives the same transport key again from the seed", (hk and hk.group(1), rk and rk.group(1)))
        st, s = p.call("GET", "/status")
        check(st == 200 and s and s.get("wallet") == "ready", "status after the unlock: ready", s and s.get("wallet"))
    finally:
        rc = p.stop()
    check(rc == 0, "a clean stop", rc)
    out = "\n".join(p.lines)
    check(PASS not in out, "the passphrase is in no output line")
    # Every word of the phrase as a whole word, and every pair of neighbours.
    # The phrase is fixed and outside the program's vocabulary (docstring), so
    # a single word found here is a leak, not chance.
    flat = " " + re.sub(r"[^a-z]+", " ", out.lower()) + " "
    if fixed is not None:
        single = sorted(w for w in set(words) if " %s " % w in flat)
        check(len(words) == 24 and not single, "no word of the 24 is in the output", single)
    pairs = [" %s %s " % (words[i], words[i + 1]) for i in range(len(words) - 1)]
    leaked = [x.strip() for x in pairs if x in flat]
    check(len(words) == 24 and not leaked, "no two neighbouring words of the 24 are in the output", leaked)
    DUMP.extend(p.lines)
    check(re.search(r"shutdown node-stopped .*\n(.*\n)*.*shutdown lock-released", out) is not None, "the shutdown order holds")
    # the API server closes before the chain worker is joined, and both before
    # the connections (contract-v2.md 4); each line reads the others' state (review L2)
    order = [m.group(1) for m in (re.search(r"\bshutdown (\S+)", l) for l in p.lines) if m]
    check(order[:6] == ["node-stopped", "api-closed", "chain-closed", "connections-closed", "storage-closed", "lock-released"],
          "the shutdown order includes the API server and the chain worker", order)
    check(any(re.search(r"shutdown api-closed api=0 chain=1\b", l) for l in p.lines), "the API closes while the chain worker still runs")
    check(any(re.search(r"shutdown chain-closed api=0 chain=0\b", l) for l in p.lines), "the chain worker is joined after the API")

    # the entropy and the seed in hex (either case) or base64, and the words, in
    # the output, the event stream and every API answer but create's (review L3)
    if fixed is not None:
        ent = seed_of(SEED_N)
        seed = hashlib.pbkdf2_hmac("sha512", " ".join(fixed).encode(), b"mnemonic", 2048)
        forms = []
        for b in (ent, seed):
            forms += [b.hex(), b.hex().upper(), base64.b64encode(b).decode(), base64.urlsafe_b64encode(b).decode().rstrip("=")]
        texts = {"output": out, "event stream": stream_bytes.decode("utf-8", "replace")}
        for i, a in enumerate(DUMP):
            if i != create_answer:
                texts["answer %d" % i] = a
        found = [(k, f[:12]) for k, t in texts.items() for f in forms if f in t]
        check(not found, "neither the entropy nor the seed, in hex or base64, anywhere", found)
        wflat = {k: " " + re.sub(r"[^a-z]+", " ", t.lower()) + " " for k, t in texts.items() if k != "output"}
        found = sorted({(k, w) for k, t in wflat.items() for w in set(fixed) if " %s " % w in t})
        check(not found, "no word of the 24 in the event stream or in any answer but create's", found)
    shutil.rmtree(p.dir, ignore_errors=True)

    # 7. the release program: its first run on the encrypted storage
    q = Prog(exe_r)
    try:
        check(q.wait_line(r"interface listening") is not None, "the release program serves the API", q.lines[-5:])
        check(q.wait_line(r"unlock encrypted-storage") is not None, "release: the passphrase layer is the encrypted storage")
        st, s = q.call("GET", "/session")
        check(st == 200 and s and s.get("wallet") == "none", "release: no wallet at first", s)
        check(q.wait_line(r"ready incarnation=", timeout=1) is None, "release: no node before the set-up")
        page = open(os.path.join(q.data, "first-run.html")).read()
        tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
        st, s = q.call("POST", "/session/start", {"start_token": tok})
        q.session = s["session"] if s else None
        st, c = q.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": PASS, "confirm_passphrase": PASS})
        check(st == 200 and c and len(c.get("words", [])) == 24, "release: create gives the 24 words", st)
        check(q.wait_line(r"ready incarnation=1 ", timeout=60) is not None, "release: the node starts after the set-up", q.lines[-5:])
        files = os.listdir(q.data)
        check(all(f in files for f in ("keys.gzk", "journal.gzj", "starts.gzs", "attempts.gza")) and
              not any(f.endswith(".standin") for f in files), "release: the encrypted storage's files, no stand-in", files)
    finally:
        q.stop()
    check(not any(l.find("notify code=") >= 0 for l in q.lines), "release: no NOTIFY output lines (N1)")
    check(not any("TEST ONLY" in l for l in q.lines) and not any("TEST ONLY" in l for l in p.lines), "no stand-in in either build")
    check(PASS not in "\n".join(q.lines), "release: the passphrase is in no output line")
    shutil.rmtree(q.dir, ignore_errors=True)
    DUMP.extend(q.lines)

    if DUMP_FILE:
        # Every word of every answer and line but the create answer's: the run's own
        # random phrase is not taken away, so a fixed word of the program (a key such
        # as switches.chat) counts even when the run's phrase happens to hold it.
        vocab = set(re.findall(r"[a-z]+", "\n".join(t for i, t in enumerate(DUMP) if i != create_answer).lower()))
        with open(DUMP_FILE, "w", encoding="utf-8") as fh:
            fh.write("\n".join(sorted(vocab)) + "\n")
        print("wrote %d words to %s" % (len(vocab), DUMP_FILE))

    if fails:
        print("FAIL: %d of the checks" % len(fails))
        return 1
    print("PASS: the program's API server")
    return 0


DUMP_FILE = None
if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--choose-seed":
        sys.exit(choose_seed(sys.argv[2]))
    if len(sys.argv) == 4 and sys.argv[2] == "--dump-vocab":
        DUMP_FILE = sys.argv[3]
    sys.exit(main())
