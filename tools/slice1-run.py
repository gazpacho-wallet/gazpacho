#!/usr/bin/env python3
"""The Slice 1 run (docs/SLICES.md, "Done when"): the walkthrough through the
interface, twice from a clean start, then the automated run through the same
local API, on a regtest node of its own or on signet.

    python3 -I tools/slice1-run.py --chain regtest --program BUILD/program/gazpacho-test \
        --bitcoin-bin DIR --out DIR [--ui-runs 2] [--api-runs 1]
    python3 -I tools/slice1-run.py --chain signet --program BUILD/program/gazpacho-test \
        --out DIR [--ui-runs 2] [--api-runs 1] [--fund-cmd 'COMMAND {address} {sat}']

Each run starts every party (a host and four members, each a gazpacho-test
process with its own data folder and local API) from empty folders. The
interface runs are tests/web/slice1-walkthrough.spec.mjs in Playwright; the
API run is api_run() below, the same steps as plain HTTP calls. Everything a
run shows or says is kept under --out: screenshots, a written log, every
process's output and a summary per run, and RESULTS.txt for the whole.

The host needs a coin. The walkthrough shows an address in the interface and
asks this script for coins through a small control server on 127.0.0.1:
  - regtest: the node's own miner wallet pays it at 0.1 sat/vB and mines a
    block; a miner thread then mines while the mempool holds anything, and a
    few blocks more, so that the funding is buried;
  - signet: this script moves no coin by itself. It writes FUND-REQUEST-N.txt
    (address and amount) and waits until both public servers show the coin
    confirmed. With --fund-cmd it runs that command once per request, with
    {address}, {sat} and {change} (--change-base plus the request's number
    less one) replaced, with no shell; phase B passes the approved funding
    command here. Every fee is 0.1 sat/vB.
Standard library only (and Playwright for the interface runs)."""
import argparse
import hashlib
import http.client
import http.server
import json
import os
import re
import secrets
import shlex
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SIGNET_SERVERS = ("https://mempool.space/signet/api", "https://blockstream.info/signet/api")
SPEC = "slice1-walkthrough.spec.mjs"
# --idle-ms floor: shorter, the setup's own pages (the host's screen while the members make their
# wallets, the refusing member's page) are signed out before the long waits, and the rehearsal
# fails where nothing signs in again. 180 s is the shortest the rehearsal has passed with.
IDLE_MS_MIN = 180000
# The program's line for a session ended by the idle rule (ports/api/session.c, through the
# program's "api" log prefix).
IDLE_LINE = re.compile(r"api session \d+ signed out \(idle\)")


def idle_lines(text):
    """How many sessions the idle rule has ended, by the program's own log."""
    return len(IDLE_LINE.findall(text))


def idle_sign_in_due(idle_sign_out_at, now_s):
    """True once a session's idle sign-out time (GET /session, idle_sign_out_at, whole seconds rounded
    down, hence one second of slack) has passed. Before it, a 401 is not the idle rule."""
    return idle_sign_out_at is not None and now_s >= idle_sign_out_at - 1


def now():
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())


class Log:
    def __init__(self, path):
        self.path = path

    def __call__(self, line):
        s = "%s %s" % (now(), line)
        print(s, flush=True)
        with open(self.path, "a") as f:
            f.write(s + "\n")


# ---------------------------------------------------------------- the chain

class RegtestChain:
    """A regtest node of our own and the Esplora look-alike over it (tests/program/regtest_kit)."""

    def __init__(self, bindir, work, log):
        sys.path.insert(0, os.path.join(ROOT, "tests", "program"))
        import regtest_kit  # noqa: E402
        self.log = log
        self.node = regtest_kit.Node(bindir, work, "bitcoind", listen=False)
        try:
            self.shim = regtest_kit.Shim(self.node, log=os.path.join(work, "esplora.log"))
        except BaseException:
            self.node.stop()
            raise
        self.url = self.shim.url
        self.node.cli("createwallet", "miner")
        self.miner = self.node.cli("-rpcwallet=miner", "getnewaddress")
        self.mine(101)
        self.lock = threading.Lock()
        self.stopping = False
        self.thread = threading.Thread(target=self._miner, daemon=True)
        self.thread.start()

    def program_args(self):
        return ["--test-regtest", "--chain-url", self.url, "--chain-poll-ms", "250"]

    def mine(self, n):
        from mine_blocks import mine_blocks   # tests/program, on the path since __init__
        return mine_blocks(lambda m, k, to: self.node.cli(m, str(k), to), n, self.miner)

    def _miner(self):
        """Mine while the mempool holds anything, then six blocks more, one every 3 s."""
        more = 0
        while not self.stopping:
            try:
                with self.lock:
                    size = self.node.cli("getmempoolinfo")["size"]
                    if size:
                        self.mine(1)
                        more = 6
                    elif more:
                        self.mine(1)
                        more -= 1
            except Exception as e:  # noqa: BLE001 - a failed call is retried on the next turn
                self.log("miner: %s" % e)
            time.sleep(3)

    def fund(self, address, sat, req):
        self.log("regtest: paying %d sat to %s" % (sat, address))
        with self.lock:
            txid = self.node.cli("-rpcwallet=miner", "-named", "sendtoaddress", "address=" + address,
                                 "amount=%.8f" % (sat / 1e8), "fee_rate=0.1")
            self.mine(1)
        self.log("regtest: paid, txid %s, mined" % txid)
        req.update(state="confirmed", txid=txid)

    def stop(self):
        self.stopping = True
        self.thread.join(timeout=10)
        self.shim.proc.terminate()
        self.node.stop()


class SignetChain:
    """Signet through the public servers of two operators, as the program reads it."""

    def __init__(self, out, log, fund_cmd, change_base):
        self.out, self.log, self.fund_cmd, self.change_base = out, log, fund_cmd, change_base

    def program_args(self):
        a = ["--network", "signet"]
        for u in SIGNET_SERVERS:
            a += ["--chain-url", u]
        return a

    def utxos(self, server, address):
        req = urllib.request.Request(server + "/address/" + address + "/utxo", headers={"User-Agent": "gazpacho-test"})
        with urllib.request.urlopen(req, timeout=30) as r:
            return json.loads(r.read().decode())

    def fund(self, address, sat, req):
        path = os.path.join(self.out, "FUND-REQUEST-%s.txt" % req["id"])
        with open(path, "w") as f:
            f.write("Pay %d sat (%.8f signet BTC) at 0.1 sat/vB to %s\n" % (sat, sat / 1e8, address))
        self.log("FUND REQUEST %s: pay %d sat at 0.1 sat/vB to %s (written to %s)" % (req["id"], sat, address, path))
        if self.fund_cmd:
            change = str(self.change_base + int(req["id"]) - 1)
            argv = [a.replace("{address}", address).replace("{sat}", str(sat)).replace("{change}", change)
                    for a in shlex.split(self.fund_cmd)]
            r = subprocess.run(argv, capture_output=True, text=True, timeout=600)
            txids = re.findall(r"\b[0-9a-f]{64}\b", r.stdout)
            with open(os.path.join(self.out, "fund-%s.log" % req["id"]), "w") as f:
                f.write("exit %d\ntxid %s\n" % (r.returncode, txids[-1] if txids else "none"))
            if r.returncode != 0:
                req.update(state="failed", error="the funding command failed (exit %d)" % r.returncode)
                return
            self.log("funding command done for request %s" % req["id"])
        while True:
            seen = []
            for s in SIGNET_SERVERS:
                try:
                    seen.append([u for u in self.utxos(s, address) if u["status"]["confirmed"] and u["value"] >= sat])
                except Exception as e:  # noqa: BLE001 - a server that fails is asked again
                    self.log("signet %s: %s" % (s, e))
                    seen.append([])
            if all(seen):
                req.update(state="confirmed", txid=seen[0][0]["txid"])
                self.log("request %s: coin confirmed on both servers, txid %s" % (req["id"], seen[0][0]["txid"]))
                return
            time.sleep(30)

    def stop(self):
        pass


class Control:
    """The walkthrough's control server: POST /fund {address}; GET /fund/ID; on regtest POST /mine
    {blocks} (1 to 6). It pays only
    the run's own amount (--fund-sat), at most once per interface or API run, and only
    to a request that carries the run's token, as JSON, with no Origin header (no web
    page can make it pay). On signet it pays only through --fund-cmd."""

    def __init__(self, chain, log, sat, limit):
        self.chain, self.log, self.reqs, self.n = chain, log, {}, 0
        self.sat, self.limit, self.token = sat, limit, secrets.token_urlsafe(24)
        self.lock = threading.Lock()
        outer = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def _send(self, code, obj):
                b = json.dumps(obj).encode()
                self.send_response(code)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)

            def allowed(self):
                return (self.headers.get("Origin") is None and
                        secrets.compare_digest(self.headers.get("X-Slice1-Token", ""), outer.token))

            def do_POST(self):
                if not self.allowed() or self.headers.get("Content-Type", "").split(";")[0] != "application/json":
                    return self._send(403, {"error": "refused"})
                try:
                    body = json.loads(self.rfile.read(min(int(self.headers.get("Content-Length", "0")), 4096)) or b"{}")
                except ValueError:
                    return self._send(400, {"error": "bad request"})
                if self.path == "/mine":
                    # regtest only: blocks on demand, so a screen can be seen counting confirmations up by itself
                    n = body.get("blocks", 1)
                    if not hasattr(outer.chain, "mine") or not isinstance(n, int) or not 1 <= n <= 6:
                        return self._send(400, {"error": "regtest only, 1 to 6 blocks"})
                    with outer.chain.lock:
                        outer.chain.mine(n)
                    outer.log("control: %d block(s) mined on request" % n)
                    return self._send(200, {"mined": n})
                if self.path != "/fund" or not re.fullmatch(r"(tb1|bcrt1)[a-z0-9]{20,90}", str(body.get("address", ""))):
                    return self._send(400, {"error": "bad request"})
                if "sat" in body and body["sat"] != outer.sat:
                    return self._send(403, {"error": "the run pays its own amount only"})
                r = outer.fund(body["address"])
                if r is None:
                    return self._send(429, {"error": "every run of this invocation has been paid"})
                self._send(200, dict(r))

            def do_GET(self):
                if not self.allowed():
                    return self._send(403, {"error": "refused"})
                m = re.fullmatch(r"/fund/(\d+)", self.path)
                r = outer.reqs.get(m.group(1)) if m else None
                self._send(200 if r else 404, dict(r) if r else {"error": "unknown"})

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.url = "http://127.0.0.1:%d" % self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def fund(self, address):
        sat = self.sat
        with self.lock:
            if self.n >= self.limit:
                self.log("funding request refused: the %d of this invocation are made" % self.limit)
                return None
            self.n += 1
            req = {"id": str(self.n), "address": address, "sat": sat, "state": "waiting"}
            self.reqs[req["id"]] = req
        self.log("funding request %s: %d sat to %s" % (req["id"], sat, address))

        def run():
            try:
                self.chain.fund(address, sat, req)
            except BaseException as e:  # noqa: BLE001 - reported to the waiting run
                self.log("funding request %s failed: %r" % (req["id"], e))
                req.update(state="failed", error=repr(e))
        threading.Thread(target=run, daemon=True).start()
        return req

    def wait(self, req, timeout):
        end = time.time() + timeout
        while time.time() < end:
            if req["state"] in ("confirmed", "failed"):
                return req
            time.sleep(2)
        return req

    def stop(self):
        self.server.shutdown()


# The local API's socket is <data folder>/interface.sock, and a Unix socket's path has room for 107 bytes. A deep
# --out (a ctest build folder on a CI runner) leaves too little room for <work>/<party>-XXXXXX/d/interface.sock: the
# program then refuses its interface port. Such a run's wallet folders go in a short private folder of the system's
# temporary area, and PRIVATE/<run> is a link to it, so the layout written in the log stays the same.
SOCKET_ROOM = 107
PARTY_TAIL = len("/members-3-XXXXXX/d/interface.sock")


def private_work(args, run):
    """The folder for one run's wallet folders: PRIVATE/<run> under --out, or a link from it to a short folder."""
    os.makedirs(os.path.join(args.out, "PRIVATE"), exist_ok=True)
    work = os.path.join(args.out, "PRIVATE", run)
    if len(os.path.abspath(work)) + PARTY_TAIL <= SOCKET_ROOM:
        os.makedirs(work, exist_ok=True)
        return work
    short = tempfile.mkdtemp(prefix="gzs1-")          # mode 0700
    if os.path.islink(work):
        os.unlink(work)
    os.symlink(short, work)
    return short


# ---------------------------------------------------------------- the interface runs

def ui_run(args, chain, ctl, n, log):
    out = os.path.join(args.out, "ui-run-%d" % n)
    work = private_work(args, "ui-run-%d" % n)
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ)
    env.update(GZ_PROGRAM=args.program, GZ_S1_CTL=ctl.url, GZ_S1_CTL_TOKEN=ctl.token, GZ_S1_OUT=out, GZ_S1_WORK=work, GZ_S1_CHAIN=args.chain,
               GZ_S1_CHAIN_ARGS=json.dumps(chain.program_args()), GZ_S1_EXTRA_ARGS=json.dumps(extra_args(args)),
               GZ_S1_FUND_SAT=str(args.fund_sat), GZ_S1_CHANNEL_SAT=str(args.channel_sat), GZ_S1_LIFETIME=str(args.lifetime),
               GZ_S1_WINDDOWN=str(args.winddown), GZ_S1_IDLE_MS=str(args.idle_ms),
               GZ_S1_LIVE_MS=str(args.live_s * 1000), GZ_S1_FUND_MS=str(args.fund_wait_s * 1000),
               GZ_S1_TIMEOUT_MS=str((args.live_s + args.fund_wait_s + 1800) * 1000))
    env.pop("CI", None)
    log("interface run %d: begins (%s)" % (n, out))
    with open(os.path.join(out, "playwright.log"), "w") as f:
        r = subprocess.run(["npx", "playwright", "test", SPEC, "--reporter=list", "--output", os.path.join(out, "pw")],
                           cwd=os.path.join(ROOT, "tests", "web"), env=env, stdout=f, stderr=subprocess.STDOUT)
    ok = r.returncode == 0 and summary_result(out) == "pass"
    log("interface run %d: %s" % (n, "PASS" if ok else "FAIL (playwright exit %d)" % r.returncode))
    return ok


def summary_result(out):
    try:
        with open(os.path.join(out, "summary.json")) as f:
            return json.load(f).get("result")
    except (OSError, ValueError):
        return None


def extra_args(args):
    # --test-kdf-floor: the storage library's test floor for the password's derivation, on regtest
    # only; on signet the derivation runs at its real cost. --test-idle-ms (--idle-ms): a short idle
    # sign-out for the rehearsal, on regtest only; on signet the program's own 15 minutes.
    if args.chain != "regtest":
        return []
    return ["--test-kdf-floor"] + (["--test-idle-ms", str(args.idle_ms)] if args.idle_ms else [])


# ---------------------------------------------------------------- the API run

class Party:
    """One gazpacho-test process and its local API, as the interface calls it."""

    idle_line_wait = 15   # seconds to wait for the idle line after a 401 (the program writes it from its tick)

    def __init__(self, args, chain, out, work, name, role, extra, log):
        self.name, self.role, self.log = name, role, log
        self.dir = os.path.join(work, name)
        self.data = os.path.join(self.dir, "d")
        os.makedirs(self.data, mode=0o700)
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        self.port = s.getsockname()[1]
        s.close()
        self.origin = "http://127.0.0.1:%d" % self.port
        self.argv = [args.program, "--data-dir", self.data, "--role", role, "--name", name, "--interface-port",
                     str(self.port), "--test-engines", "0"] + chain.program_args() + extra_args(args) + list(extra)
        self.out, self.runs, self.lines, self.proc, self.session = out, 0, [], None, None
        self.passphrase, self.sign_ins = None, 0   # held in memory only, to sign in again after an idle sign-out
        self.idle_at, self.idle_seen = None, 0     # the session's idle sign-out time; idle lines already used
        self.cv = threading.Condition()

    def start(self):
        self.runs += 1
        self.lines = []
        self.idle_seen = 0
        f = open(os.path.join(self.out, "%s-%d.log" % (self.name, self.runs)), "w")
        f.write("args: %s\n" % " ".join(self.argv))
        self.proc = subprocess.Popen(self.argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                     stdin=subprocess.PIPE if "--test-commands" in self.argv else None,
                                     env=dict(os.environ, XDG_RUNTIME_DIR=self.dir))

        def reader():
            for line in self.proc.stdout:
                f.write(line)
                f.flush()
                with self.cv:
                    self.lines.append(line.rstrip("\n"))
                    self.cv.notify_all()
            f.close()
        threading.Thread(target=reader, daemon=True).start()
        self.until(r"interface listening http://127\.0\.0\.1:%d/" % self.port, 60)
        self.log("%s: started (run %d)" % (self.name, self.runs))

    def until(self, pattern, timeout):
        rx, end = re.compile(pattern), time.time() + timeout
        with self.cv:
            while True:
                for ln in self.lines:
                    m = rx.search(ln)
                    if m:
                        return m
                left = end - time.time()
                if left <= 0:
                    raise RuntimeError("%s: no /%s/ in its output" % (self.name, pattern))
                self.cv.wait(min(left, 1))

    def text(self):
        with self.cv:
            return "\n".join(self.lines)

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=30)
            except subprocess.TimeoutExpired:
                self.proc.kill()

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=120)
        h = {"Origin": self.origin, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"}
        data = None
        if body is not None:
            data = json.dumps(body)
            h["Content-Type"] = "application/json"
        if self.session:
            h["X-Gazpacho-Session"] = self.session
        c.request(method, "/api/v1" + path, body=data, headers=h)
        r = c.getresponse()
        raw = r.read()
        c.close()
        try:
            j = json.loads(raw) if raw else None
        except ValueError:
            j = None
        return r.status, j

    def ok(self, method, path, body=None, codes=(200, 201, 202)):
        s, j = self.call(method, path, body)
        if s == 401 and self.passphrase and self.session and (j or {}).get("code") == "not_signed_in":
            # The long waits outlast the idle sign-out (local-api.md 4.7: 15 minutes without input).
            # These calls are never input, so a session ends at its idle_sign_out_at, read after the
            # sign-in. Only that end is healed, by signing in again as the interface would: the time
            # must have passed and the program must have logged the idle end. Any other end (revoked,
            # replaced, or a session ended early by a fault) fails the run. The 401 itself names no
            # reason yet (local-api.md 10.2, params.ended), so it is not read.
            t = time.time()
            if not idle_sign_in_due(self.idle_at, t):
                raise RuntimeError("%s: %s %s answered 401 not_signed_in at %d, before its idle sign-out time %s: "
                                   "not the idle rule" % (self.name, method, path, int(t), self.idle_at))
            if not self.idle_line_seen():
                raise RuntimeError("%s: %s %s answered 401 not_signed_in, but its log has no new "
                                   "'api session N signed out (idle)' line: not the idle rule" % (self.name, method, path))
            self.sign_in(self.passphrase)
            self.sign_ins += 1
            self.log("%s: signed out by the idle rule while waiting (its log says so); signed in again" % self.name)
            s, j = self.call(method, path, body)
        if s not in codes:
            raise RuntimeError("%s: %s %s answered %d %s" % (self.name, method, path, s, json.dumps(j)[:400]))
        return j

    def first_run(self, passphrase):
        with open(os.path.join(self.data, "first-run.html")) as f:
            tok = re.search(r"#start=([A-Za-z0-9_-]{43})", f.read()).group(1)
        self.session = self.ok("POST", "/session/start", {"start_token": tok})["session"]
        self.ok("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": passphrase, "confirm_passphrase": passphrase})
        self.ok("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        self.note_session()
        self.passphrase = passphrase
        self.log("%s: wallet made through the API" % self.name)

    def sign_in(self, passphrase):
        self.session = None
        for _ in range(10):
            s, j = self.call("POST", "/session", {"passphrase": passphrase})
            if s == 429:
                time.sleep(j["params"]["retry_after_s"] + 0.1)
                continue
            if s != 200:
                raise RuntimeError("%s: sign-in answered %d %s" % (self.name, s, j))
            self.session = j["session"]
            self.note_session()
            return
        raise RuntimeError("%s: sign-in rate limited" % self.name)

    def note_session(self):
        """After every sign-in: when the idle rule will end this session (GET /session, idle_sign_out_at,
        local-api.md 4.4). The run's calls never send X-Gazpacho-User, so nothing moves it later."""
        s, j = self.call("GET", "/session")
        if s != 200 or not (j or {}).get("signed_in") or not isinstance((j or {}).get("idle_sign_out_at"), int):
            raise RuntimeError("%s: GET /session answered %d %s" % (self.name, s, json.dumps(j)[:400]))
        self.idle_at = j["idle_sign_out_at"]

    def idle_line_seen(self):
        """True when the program's log holds an idle line not used by an earlier sign-in again. Waits a
        moment for it: the program writes it from its idle tick, as the session ends."""
        end = time.time() + self.idle_line_wait
        with self.cv:
            while True:
                n = idle_lines("\n".join(self.lines))
                if n > self.idle_seen:
                    self.idle_seen += 1
                    return True
                left = end - time.time()
                if left <= 0:
                    return False
                self.cv.wait(min(left, 1))


def rid():
    return secrets.token_urlsafe(16)


def api_run(args, chain, ctl, n, log):
    out = os.path.join(args.out, "api-run-%d" % n)
    work = private_work(args, "api-run-%d" % n)
    os.makedirs(out, exist_ok=True)
    summary = {"chain": args.chain, "started": now()}
    parties = []
    pw = {k: "api run %d %s passphrase, test only, %s" % (n, k, secrets.token_hex(4)) for k in ("host", "mr", "m1", "m2", "m3")}
    plog = Log(os.path.join(out, "api-run.log"))
    try:
        plog("API run %d begins: chain %s" % (n, args.chain))
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        listen = s.getsockname()[1]
        s.close()
        host = Party(args, chain, out, work, "host", "host", ["--listen", "127.0.0.1:%d" % listen, "--max-per-address", "0"], plog)
        parties.append(host)
        host.start()
        host.first_run(pw["host"])
        # the host's timeout sweep needs it after the end height (owner only, never logged)
        fd = os.open(os.path.join(host.dir, "passphrase.recovery"), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        os.write(fd, pw["host"].encode())
        os.close(fd)
        end = time.time() + 300
        while True:   # node_busy until the receive chain has been read since the start
            s, j = host.call("POST", "/wallet/address", {})
            if s == 200 or time.time() > end:
                break
            time.sleep(2)
        if s != 200:
            raise RuntimeError("host: POST /wallet/address answered %d %s" % (s, j))
        addr = j["address"]
        plog("host: POST /wallet/address gave %s" % addr)
        req = ctl.fund(addr)
        if req is None:
            raise RuntimeError("no payment left for this run")
        req = ctl.wait(req, args.fund_wait_s)
        if req["state"] != "confirmed":
            raise RuntimeError("the host was not paid: %s" % req)
        summary["host_coin"] = req["txid"]
        plog("host: paid %d sat, txid %s" % (args.fund_sat, req["txid"]))
        # no restart: the wallet reads its coins again when asked (and at each new block)
        end = time.time() + args.fund_wait_s
        while True:
            host.ok("POST", "/wallet/refresh", {}, codes=(202,))
            time.sleep(3)
            free = host.ok("GET", "/wallet")["free_sat"] or 0   # null until the wallet is read
            if free >= args.fund_sat:
                break
            if time.time() > end:
                raise RuntimeError("the coin did not show in GET /wallet (free %d)" % free)
            time.sleep(12)
        plog("host: GET /wallet shows %d sat free, with no restart" % free)
        if host.runs != 1:
            raise RuntimeError("the host was restarted")
        key = host.until(r"host key=([0-9a-f]{66})", 60).group(1)
        haddr = "%s@127.0.0.1:%d" % (key, listen)
        d = int(time.time())
        draft = {"name": "Slice 1 API run", "description": "", "profile": "standard", "target": 3, "minimum": 3,
                 "deadline_at": d + 6 * 3600, "on_shortfall": "cancel", "ready_window_ms": 60000, "signing_budget_ms": 600000,
                 "step_timeout_ms": 60000, "lifetime_blocks": args.lifetime, "winddown_blocks": args.winddown,
                 "channel_sat": args.channel_sat, "tree_feerate_sat_per_kvb": 100, "shape": "default",
                 "joining_fee_sat": {"now": 1000, "min": 500, "max": 1500}, "fee_base_msat": {"now": 1000, "min": 1000, "max": 1000},
                 "fee_ppm": {"now": 500, "min": 500, "max": 500}, "listed": True,
                 "switches": {"names": False, "chat": False, "rule_requests": False},
                 "reserved": {"spare_liquidity_sat": None, "receiving_room_fee_ppm": None, "admission": None,
                              "newcomer_seats_pct": None, "invitation_only": None, "move_window": None}}
        p = host.ok("POST", "/host/preview", draft)
        if not p.get("can_open"):
            raise RuntimeError("host: the preview says the terms cannot be opened: %s" % json.dumps(p)[:600])
        time.sleep(1.1)
        lobby = host.ok("POST", "/host/lobbies", {"request_id": rid(), "draft": draft, "draft_digest": p["draft_digest"],
                                                   "confirm_funding_sat": p["funding_at_target_sat"], "passphrase": pw["host"]})
        lid = lobby["id"]
        plog("host: lobby %s open" % lid)
        ms = {}
        for k in ("mr", "m1", "m2", "m3"):
            ms[k] = Party(args, chain, out, work, k, "member", ["--connect", haddr], plog)
            parties.append(ms[k])
            ms[k].start()
            ms[k].first_run(pw[k])

        def join(k):
            m = ms[k]
            q = m.ok("POST", "/discovery/query", {"host": haddr})
            end = time.time() + 120
            while time.time() < end:
                r = m.ok("GET", "/discovery/queries/" + q["query_id"])
                if r.get("state") not in ("pending", "asking", "running", None):
                    break
                time.sleep(1)
            end = time.time() + 60
            while True:
                ls = m.ok("GET", "/lobbies?show=all&sort=fit")["items"]
                fit = [x for x in ls if x.get("fit", {}).get("class") == "fits"]
                if fit or time.time() > end:
                    break
                time.sleep(1)
            if not fit:
                raise RuntimeError("%s: no lobby fits: %s" % (k, json.dumps(ls)[:600]))
            lo = m.ok("GET", "/lobbies/" + fit[0]["id"])
            time.sleep(1.1)
            m.ok("POST", "/lobbies/%s/join" % lo["id"], {"request_id": rid(), "seen_current_digest": lo["terms"]["current"]["digest"],
                                                         "ready": True, "passphrase": pw[k]})
            end = time.time() + 60
            while m.ok("GET", "/lobbies/" + lo["id"])["you"]["seat"] != "ready":
                if time.time() > end:
                    raise RuntimeError("%s: never ready" % k)
                time.sleep(1)
            plog("%s: joined %s, ready" % (k, lo["id"]))
            return lo["id"]

        def host_lobby():
            return host.ok("GET", "/host/lobbies/" + lid)

        def wait(cond, timeout, what):
            end = time.time() + timeout
            while time.time() < end:
                v = cond()
                if v:
                    return v
                time.sleep(2)
            raise RuntimeError("timed out: " + what)

        mlid = join("mr")
        wait(lambda: host_lobby()["counts"]["ready"] == 1, 60, "host counts 1 ready")
        c = ms["mr"].ok("GET", "/conditions")
        cond = dict(c["conditions"], min_members=4)
        pv = ms["mr"].ok("POST", "/conditions/preview", {"conditions": cond})
        ms["mr"].ok("PUT", "/conditions", {"conditions": cond, "based_on_version": c["version"], "preset": c.get("preset"),
                                           "confirm_loosens": pv.get("loosens") or []})
        wait(lambda: any(x.get("state") == "refused" for x in host_lobby().get("seats", [])), 60, "the host sees the refusal")
        you = ms["mr"].ok("GET", "/lobbies/" + mlid)["you"]
        plog("mr: conditions tightened (min_members 4); its seat: %s, outcome %s; the host shows a refused seat"
             % (you["seat"], json.dumps(you.get("outcome"))))
        summary["refusal"] = you
        if you.get("outcome") != {"code": "left", "reason": "conditions_tightened"}:
            raise RuntimeError("mr: its outcome is %s, not left for conditions_tightened" % json.dumps(you.get("outcome")))
        lids = {k: join(k) for k in ("m1", "m2", "m3")}
        wait(lambda: host_lobby()["stage"] in ("ready_check", "signing", "funding", "active"), 120, "the lobby starts")
        if args.idle_ms:
            # Regtest rehearsal. These calls never count as input (no X-Gazpacho-User), so every party's
            # session ends idle_ms after its sign-in, whatever it calls. The wait only makes sure that
            # happens before the round is signed, as on signet's burial wait.
            plog("rehearsal: waiting %d ms, past the idle sign-out of %d ms (API calls are never input, so "
                 "every party's session ends by then)" % (args.idle_ms + 15000, args.idle_ms))
            time.sleep(args.idle_ms / 1000 + 15)
        wait(lambda: host_lobby()["stage"] in ("funding", "active"), 900, "the round is signed")
        f = host.until(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", 600)
        summary["funding_txid"] = f.group(1)
        plog("host: funding broadcast %s" % f.group(1))
        wait(lambda: host_lobby()["stage"] == "active", args.live_s, "the host's lobby Active")
        for k in ("m1", "m2", "m3"):
            wait(lambda: ms[k].ok("GET", "/lobbies/" + lids[k])["stage"] == "active", args.live_s, "%s Active" % k)
            ms[k].until(r"fund-report scope=\S+ kind=1", args.live_s)
        host.until(r"fund-report scope=\S+ kind=1", args.live_s)
        plog("host and m1, m2, m3: Active, each Live by its own chain view")
        problems = []
        if re.search(r"sign-begin|sign-outcome|fund-report", ms["mr"].text()):
            problems.append("mr signed or follows a funding")
        if not re.search(r"sign-begin scope=\S+ .*members=3", host.text()):
            problems.append("the round did not have three members")
        if args.idle_ms:
            for k in ("host", "m1", "m2", "m3"):
                pt = host if k == "host" else ms[k]
                if pt.sign_ins < 1:
                    problems.append("%s: never signed out while waiting, so the rehearsal proved nothing" % k)
        for pt in parties:
            if re.search(r"node-error|repair|fatal", pt.text(), re.I):
                problems.append("%s: a node-error, repair or fatal line" % pt.name)
            for v in pw.values():
                if v in pt.text():
                    problems.append("%s: a passphrase in its output" % pt.name)
        if problems:
            raise RuntimeError("; ".join(problems))
        summary["result"] = "pass"
        plog("API run %d passed" % n)
    except Exception as e:  # noqa: BLE001 - recorded, and the run fails
        summary["result"] = "fail"
        summary["error"] = str(e)[:2000]
        plog("API run %d FAILED: %s" % (n, e))
    finally:
        summary["ended"] = now()
        for pt in parties:
            pt.stop()
        with open(os.path.join(out, "summary.json"), "w") as f:
            json.dump(summary, f, indent=2)
    log("API run %d: %s" % (n, "PASS" if summary["result"] == "pass" else "FAIL"))
    return summary["result"] == "pass"


# ---------------------------------------------------------------- the coins back

def host_folders(out):
    """Every run's host data folder under --out (the ones with a passphrase.recovery beside them)."""
    found = []
    for root, dirs, files in os.walk(out, followlinks=True):
        if "passphrase.recovery" in files and os.path.isdir(os.path.join(root, "d")):
            found.append(os.path.join(root, "d"))
    return sorted(found)


def sweep_tool(args, chain, folder, height, work):
    """gazpacho-test --test-sweep on a copy of the host's folder (opening a journal can write):
    the round, the signed tree and the host's timeout spends at `height`; nothing is broadcast."""
    copy = os.path.join(work, "sweep-copy-%d-%d" % (height, int(time.time() * 1000)))
    subprocess.run(["cp", "-a", folder, copy], check=True)
    a = [args.program, "--data-dir", copy, "--role", "host", "--name", "host"] + chain.program_args() + extra_args(args) + [
        "--test-sweep", str(height), "--test-passphrase-file", os.path.join(os.path.dirname(folder), "passphrase.recovery")]
    r = subprocess.run(a, capture_output=True, text=True, timeout=600)
    kv = lambda ln: dict(x.split("=", 1) for x in ln.split()[1:] if "=" in x)  # noqa: E731
    lines = r.stdout.splitlines()
    o = {k: [kv(ln) for ln in lines if ln.startswith("sweep-" + k)] for k in ("round", "tree", "refused", "spend")}
    o["error"] = [ln for ln in lines if ln.startswith("sweep-error")] + ([r.stderr.strip()[-400:]] if r.returncode else [])
    o["first"] = (re.search(r"first-address=(\S+)", r.stdout + r.stderr) or [None, None])[1]
    return o


def recover_regtest(args, chain, log):
    """Phase B's recovery, rehearsed: for every host of this run, the root kickoff, then at the
    timeout heights the host's spends, to its first receive address, all at 0.1 sat/vB."""
    ok = True
    for folder in host_folders(args.out):
        work = os.path.join(os.path.dirname(folder), "sweep")
        os.makedirs(work, exist_ok=True)
        node = chain.node
        with chain.lock:
            o = sweep_tool(args, chain, folder, node.cli("getblockcount"), work)
            tree = {int(x["node"]): x for x in o["tree"]}
            kids = [x for x in o["tree"] if x.get("parent") == "0"]
            if o["error"] or len(o["round"]) != 1 or 0 not in tree or not kids:
                log("recovery %s: the tool did not read one funded round: %s" % (folder, o["error"][:2]))
                ok = False
                continue
            amount = int(o["round"][0]["amount"])
            node.cli("sendrawtransaction", tree[0]["tx"])
            chain.mine(1)
            top = max(int(x["cltv"]) for x in kids)
            while node.cli("getblockcount") < top:
                chain.mine(min(100, top - node.cli("getblockcount")))
            o2 = sweep_tool(args, chain, folder, node.cli("getblockcount"), work)
            spends = o2["spend"]
            for x in spends:
                node.cli("sendrawtransaction", x["tx"])
            chain.mine(1)
            back = sum(int(x["out"]) for x in spends)
            conf = all(node.cli("getrawtransaction", node.cli("decoderawtransaction", x["tx"])["txid"], "1").get("confirmations", 0) >= 1
                       for x in spends)
            good = bool(spends) and conf and not o2["refused"]
            ok = ok and good
            log("recovery %s: factory %d sat; root kickoff and %d timeout spends mined at height %d; %d sat back to "
                "the host's first address: %s" % (os.path.relpath(folder, args.out), amount, len(spends), top, back,
                                                    "PASS" if good else "FAIL"))
    return ok


def sweep_plan(args, chain, folder, log):
    """Signet: print what the host's timeout sweep would broadcast now; nothing is sent."""
    work = os.path.join(args.out, "sweep-plan")
    os.makedirs(work, exist_ok=True)
    tip = int(urllib.request.urlopen(urllib.request.Request(SIGNET_SERVERS[0] + "/blocks/tip/height",
                                                           headers={"User-Agent": "gazpacho-test"}), timeout=30).read())
    o = sweep_tool(args, chain, os.path.abspath(folder), tip, work)
    with open(os.path.join(work, "plan-%d.json" % tip), "w") as f:
        json.dump(o, f, indent=2)
    for x in o["tree"]:
        if x.get("node") == "0":
            log("root kickoff txid %s (valid now; broadcast first)" % x.get("txid"))
    for x in o["spend"]:
        log("host timeout spend of node %s: %s sat back, valid from height %s" % (x.get("node"), x.get("out"), x.get("locktime")))
    for x in o["refused"]:
        log("refused: node %s why=%s cltv=%s" % (x.get("node"), x.get("why"), x.get("cltv")))
    log("tip %d; plan written to %s (nothing broadcast)" % (tip, work))
    return not o["error"]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--chain", choices=("regtest", "signet"), required=True)
    ap.add_argument("--program", required=True, help="the built gazpacho-test")
    ap.add_argument("--out", required=True, help="a new folder for everything the run records")
    ap.add_argument("--bitcoin-bin", default=os.environ.get("GZ_BITCOIN_BIN", ""), help="regtest: the folder of bitcoind")
    ap.add_argument("--ui-runs", type=int, default=2)
    ap.add_argument("--api-runs", type=int, default=1)
    ap.add_argument("--fund-sat", type=int, default=200000, help="what the host is paid per run (at most 1,000,000 on signet)")
    ap.add_argument("--channel-sat", type=int, default=10000)
    ap.add_argument("--lifetime", type=int, default=144, help="the factory's life in blocks")
    ap.add_argument("--winddown", type=int, default=1,
                    help="the wind-down in blocks (terms.md: 1 to 52,560): the host's coins come back after life + wind-down")
    ap.add_argument("--fund-cmd", default="", help="signet: the approved command that pays {address} {sat}")
    ap.add_argument("--change-base", type=int, default=0,
                    help="signet: {change} in --fund-cmd is this plus the request's number less one")
    ap.add_argument("--no-recover", action="store_true", help="regtest: skip the recovery rehearsal after the runs")
    ap.add_argument("--sweep-plan", default="", help="signet: a host data folder; print its timeout sweep and stop")
    ap.add_argument("--fund-wait-s", type=int, default=0, help="how long a run waits for the host's coin")
    ap.add_argument("--live-s", type=int, default=0, help="how long a run waits for the funding to be buried")
    ap.add_argument("--idle-ms", type=int, default=0,
                    help="regtest: every party's idle sign-out in ms (gazpacho-test --test-idle-ms), at least %d; "
                         "each run then waits past it with no input and must sign in again" % IDLE_MS_MIN)
    args = ap.parse_args()
    args.program, args.out = os.path.abspath(args.program), os.path.abspath(args.out)
    if args.chain == "signet" and args.fund_sat > 1000000:
        ap.error("at most 0.01 signet BTC per factory")
    if args.idle_ms and (args.chain != "regtest" or args.idle_ms < IDLE_MS_MIN):
        ap.error("--idle-ms is for the regtest rehearsal only, at least %d" % IDLE_MS_MIN)
    args.fund_wait_s = args.fund_wait_s or (300 if args.chain == "regtest" else 7200)
    args.live_s = args.live_s or (300 if args.chain == "regtest" else 10800)
    if args.sweep_plan:
        os.makedirs(args.out, exist_ok=True)
        log = Log(os.path.join(args.out, "SWEEP-PLAN.txt"))
        return 0 if sweep_plan(args, SignetChain(args.out, log, "", 0), args.sweep_plan, log) else 1
    if os.path.exists(args.out) and os.listdir(args.out):
        ap.error("--out must be a new or empty folder (a clean start)")
    os.makedirs(args.out, exist_ok=True)
    log = Log(os.path.join(args.out, "RESULTS.txt"))
    log("Slice 1 run: chain %s, program %s (sha256 %s), %d interface runs, %d API runs" % (
        args.chain, args.program, hashlib.sha256(open(args.program, "rb").read()).hexdigest()[:16], args.ui_runs, args.api_runs))
    if args.chain == "regtest":
        if not os.path.exists(os.path.join(args.bitcoin_bin, "bitcoind")):
            ap.error("regtest needs --bitcoin-bin (the folder holding bitcoind and bitcoin-cli)")
        chain = RegtestChain(args.bitcoin_bin, os.path.join(args.out, "chain"), log)
    else:
        chain = SignetChain(args.out, log, args.fund_cmd, args.change_base)
    ctl = Control(chain, log, args.fund_sat, args.ui_runs + args.api_runs)
    results = []
    try:
        for i in range(1, args.ui_runs + 1):
            results.append(("interface run %d" % i, ui_run(args, chain, ctl, i, log)))
        for i in range(1, args.api_runs + 1):
            results.append(("API run %d" % i, api_run(args, chain, ctl, i, log)))
        if args.chain == "regtest" and not args.no_recover:
            results.append(("recovery", recover_regtest(args, chain, log)))
    finally:
        ctl.stop()
        chain.stop()
    for what, ok in results:
        log("%-16s %s" % (what, "PASS" if ok else "FAIL"))
    ok = bool(results) and all(r for _, r in results)
    log("Slice 1 run: %s" % ("PASS" if ok else "FAIL"))
    log("PRIVATE/ holds every party's wallet folder and the hosts' passphrase.recovery: it opens the hosts' "
        "wallets. Share the rest of %s, never PRIVATE/." % args.out)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
