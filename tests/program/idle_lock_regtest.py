#!/usr/bin/env python3
"""program_idle_lock_regtest (spec/local-api.md 4.10 and 4.7; docs/SLICES.md,
"Right after Slice 1: the idle lock", its done-when; the R-B0-5 cases the
program can run today, B0-4): the idle lock of a member whose channel is on
a real chain.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

    python3 -I idle_lock_regtest.py PATH_TO_GAZPACHO_TEST WORK_DIR [breach]

The fixture is program_locked_regtest's: a Bitcoin Core regtest node read
through tools/esplora-regtest.py; a host and a member made from the test
words; a channel over the stand-in leaf, whose kickoff and leaf this test
puts on the chain; the host's commitment 0 revoked by an update_fee, so the
member holds its penalty. Here the member also runs its interface, a key
store (so a bundle and the locked watcher) and --test-idle-lock-div 300
(T-B0-5's divisor: N = 900 s is 3 s). Its setting is "never" while the
fixture is made, then 900.

  1. A request just before N restarts the timer: a marked request at
     N - 0.5 s, and the wallet is still unlocked at N + 0.5 s after the
     first use.
  2. Engine work is not use: the setting 3600 (12 s here, so the work fits
     inside it), then nothing marked is sent; the host sends an update_fee
     (the member signs commitment 2 and revokes 1), three blocks are mined
     and the member follows them, status is polled without the mark. The
     member's log shows that work inside the idle window, and the wallet
     locks anyway: never before N after the last marked request, the drop
     started within 300 ms of N (the program's own line, as
     program_idle_lock), seen locked by N + 2 s.
  3. Locked and wiped, shown as the manual lock's test shows it: lock.since
     "idle"; the transport key and the storage key wiped (the unlock
     module's line); the old session token answers 423 with ended.reason
     idle_lock; the socket token file is gone.
  4. Locked with a channel on the chain (4.7's table), each asserted:
     KEEPS: the locked watcher runs from the penalty file (one channel) and
       watches the channel output; the locked status says watcher_locked
       (and step 7: it answers a breach).
     STOPS: the node (the host sees the member's link drop); every API call
       but the locked ones answers 423 wallet_locked (activity, settings,
       factories, lobbies, signing, the lock itself; the program has no
       payment call yet); no new signature (the host's update_fee gets no
       revocation from it).
  5. The unlock: the node runs again, the timer with the saved 3600 s.
  6. The setting survives a restart: the member stopped and started on the
     same folder, unlocked: GET reads 3600, the timer starts with 3600, and
     with no use the wallet is unlocked at 11 s and locked by 12 s (3600 /
     300) plus the client's slack, lock.since idle.
  7. The breach while idle-locked: the watcher runs again after the idle
     lock; the host's revoked commitment 0 is mined and the watcher answers
     it with the penalty, which is mined and pays the member's payout script
     the swept value less the fee, to the sat; buried, it is confirmed.
  8. The unlock records the watcher's claim and checks it on the chain. Then
     the wallet idle-locks again. FINDING D-idlereg-2: right after the
     unlock, with the penalty already buried, the lock waits on a fee_short
     item (the channel's whole amount, no deadline) until the unlocked node
     has followed B = 3 more blocks; IL-4 (c) ends at the burial. The mode
     "breach" passes only on its EXPECTED-RED line while the finding stands
     (program_idle_lock_after_breach); the plain run asserts that within B
     more blocks the hold ends and the idle drop starts by itself.

Not here (docs/SLICE-2-PLAN.md B0-4, B0-13): the R-B0-5 runs with a
released payment on the chain (base, fee spike, forcing, restart, manual)
need M's on-chain claim (SL2-D3b, not built). The holds are shown by
program_idle_lock_holds.

Exits 77 (skipped) without bitcoind (GZ_BITCOIN_BIN). Standard library
only. About 100 s."""
import http.client
import json
import os
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import channel_ref as CR  # noqa: E402
import keys_ref as KR  # noqa: E402
import locked_regtest as LR  # noqa: E402
import regtest_kit as K  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, Checks, Proc, cmd, free_port, peer_id  # noqa: E402

check = Checks()
HELD_AFTER_BREACH = [None]   # D-idlereg-2: what holds the idle lock right after the unlock (8)
DIV = 300
N_S = 900.0 / DIV
START_BOUND_MS = 300   # program_idle_lock's bound on the drop's start (IL-3's 5 s / DIV is about 17 ms)
CH_KEYS, CH_OPEN, CH_FEE = LR.CH_KEYS, LR.CH_OPEN, LR.CH_FEE


class Api:
    """The member's interface over TCP, as the browser calls it."""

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
        data = None
        if body is not None:
            data = json.dumps(body)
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

    def wallet(self):
        """The wallet's state: with the session while signed in, else the locked status."""
        st, s = self.call("GET", "/status") if self.session else (0, None)
        if st != 200:
            st, s = self.call("GET", "/status", session=False)
        return ((s or {}).get("wallet") if st == 200 else "status_%d" % st), s

    def bearer(self, path):
        """GET over the local socket with the bearer token and no mark (not use): (status, JSON)."""
        import socket
        toks, socks = self.token_files(), []
        for d, _, fs in os.walk(self.data):
            socks += [os.path.join(d, f) for f in fs if f == "interface.sock"]
        if not toks or not socks:
            return 0, None
        with open(toks[0]) as fh:
            tok = fh.read().strip()
        try:
            c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            c.settimeout(5)
            c.connect(socks[0])
            c.sendall(("GET /api/v1%s HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer %s\r\n"
                       "Connection: close\r\n\r\n" % (path, tok)).encode())
            got = b""
            while True:
                b = c.recv(65536)
                if not b:
                    break
                got += b
            c.close()
        except OSError:
            return 0, None
        head, _, body = got.partition(b"\r\n\r\n")
        try:
            st = int(head.split(b"\r\n", 1)[0].split()[1])
            return st, (json.loads(body) if body else None)
        except (IndexError, ValueError):
            return 0, None

    def token_files(self):
        out = []
        for d, _, fs in os.walk(self.xdg):
            out += [os.path.join(d, f) for f in fs if f == "socket.token"]
        return out


def unlocked(w):
    """An unlocked wallet's state (this test wallet's setup is not finished: created_not_finished)."""
    return w not in ("locked", "node_stopped", "files_behind") and not w.startswith("status_")


def wait_ready(api, timeout=60):
    end = time.time() + timeout
    while time.time() < end:
        if unlocked(api.wallet()[0]):
            return True
        time.sleep(0.1)
    return False


MODE = "all"


def main():
    global MODE
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    MODE = sys.argv[3] if len(sys.argv) > 3 else "all"
    bins = K.core_bins()
    if not bins:
        print("skipped: no bitcoind (GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs, node, shim = [], None, None
    t0 = time.time()
    try:
        node = K.Node(sorted(bins.items())[-1][1], work, "n0", floor=0.1)
        net = K.Net([node])
        net.mine(101)
        shim = K.Shim(node)
        coins = K.Coins(net)
        coins.split(2, 2000000)
        run(exe, work, logs, procs, node, net, shim, coins)
    finally:
        for p in procs:
            try:
                p.stop(5)
            except Exception:
                pass
        if shim:
            shim.stop()
        if node:
            node.stop()
    print("time: %.1f s" % (time.time() - t0))
    if MODE == "breach":
        if check.failures:
            print("FAIL: %d check(s) before the finding's point; logs in %s" % (len(check.failures), logs))
            return 1
        if HELD_AFTER_BREACH[0]:
            print("EXPECTED-RED D-idlereg-2: right after the unlock, a breach whose penalty is already buried "
                  "holds the idle lock (waiting for %s) until the node has followed %s more block(s)" %
                  HELD_AFTER_BREACH[0])
            return 0
        print("D-idlereg-2 is fixed (nothing holds once the penalty is buried): turn "
              "program_idle_lock_after_breach green, its pass expression removed, and assert it in step 8")
        return 1
    if check.failures:
        print("FAIL: %d check(s); logs in %s" % (len(check.failures), logs))
        return 1
    print("all checks passed")
    return 0


def run(exe, work, logs, procs, node, net, shim, coins):
    common = ["--test-regtest"] + shim.chain_args() + ["--chain-poll-ms", "250", "--test-commands"]
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--name", "hostch",
                       "--listen", "127.0.0.1:0", "--test-entropy-hex", "00" * 32, "--no-interface"] + common,
              logs, stdin=True)
    procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})", timeout=60)
    hp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)", timeout=60)
    if not check(hk is not None and hp is not None, "the host starts on regtest"):
        return
    hkey, port = hk.group(1), hp.group(1)
    store = os.path.join(work, "member-keystore")
    xdg = os.path.join(work, "member-run")
    os.makedirs(store)
    os.makedirs(xdg, mode=0o700)
    runs = [0]
    api = Api(free_port(), xdg, os.path.join(work, "member"))

    def member():
        runs[0] += 1
        a = [exe, "--data-dir", os.path.join(work, "member"), "--role", "member", "--name", "memberch",
             "--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port), "--test-key-store", store,
             "--test-entropy-hex", "ff" * 32, "--interface-port", str(api.port),
             "--test-idle-lock-div", str(DIV)] + common
        old = os.environ.get("XDG_RUNTIME_DIR")
        os.environ["XDG_RUNTIME_DIR"] = xdg   # the socket and its token live here
        try:
            p = Proc("member-%d" % runs[0], a, logs, stdin=True)
        finally:
            if old is None:
                os.environ.pop("XDG_RUNTIME_DIR", None)
            else:
                os.environ["XDG_RUNTIME_DIR"] = old
        procs.append(p)
        return p

    mc = member()
    check(mc.wait_for(r"idle-lock start after_s=900 div=%d" % DIV, timeout=60) is not None,
          "the member starts unlocked, its idle timer at the default 900 s (3 s here)")
    # the setting "never" while the fixture is made (a test network; kind B: a fresh sign-in and the echo)
    ok = api.sign_in()
    st, e = api.call("PATCH", "/settings/application",
                     {"wallet_lock_after_idle_s": None, "confirm_wallet_lock_after_idle_s": None}, user=True)
    if not check(ok and st == 200 and e == {"wallet_lock_after_idle_s": None},
                 "set-up: the setting 'never' on regtest (%s %s)" % (st, e)):
        return
    mk_ = mc.wait_for(r"member key=([0-9a-f]{66})", timeout=60)
    if not check(mk_ is not None and mc.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=60) is not None,
                 "the member starts on regtest and connects"):
        return
    mkey = mk_.group(1)
    fx = fixture(mc, hc, hkey, mkey, node, net, coins)
    if fx is None:
        return
    chan, funding, c0, c0tx, revoked, mkf = fx

    # 1. a request just before N restarts the timer
    st, e = api.call("PATCH", "/settings/application", {"wallet_lock_after_idle_s": 900}, user=True)
    t_use = time.time()
    check(st == 200 and e == {"wallet_lock_after_idle_s": 900}, "900 again (shorter: no echo) (%s %s)" % (st, e))
    st, s = api.call("GET", "/session")
    il = (s or {}).get("idle_lock") or {}
    check(il.get("after_s") == 900 and il.get("state") == "counting", "the timer counts, N = 900 s (%s)" % il)
    while time.time() < t_use + N_S - 0.5:
        time.sleep(0.02)
    t_req = time.time()
    st, _ = api.call("GET", "/session", user=True)
    last_marked = time.time()
    check(st == 200, "1: a marked request at N - 0.5 s")
    while time.time() < t_use + N_S + 0.5:
        time.sleep(0.02)
    w = api.wallet()[0]
    check(unlocked(w), "1: still unlocked at N + 0.5 s after the first use (%.2f s after the request; %s)" %
          (time.time() - t_req, w))

    # 2. engine work is not use: N = 3600 s (12 s here), so that the work fits well inside it
    st, e = api.call("PATCH", "/settings/application",
                     {"wallet_lock_after_idle_s": 3600, "confirm_wallet_lock_after_idle_s": 3600}, user=True)
    last_marked = time.time()
    n2 = 3600.0 / DIV
    check(st == 200 and e == {"wallet_lock_after_idle_s": 3600}, "2: 3600 (a fresh sign-in and the echo) (%s)" % st)
    mmark, hmark = mc.mark(), hc.mark()
    tip0 = node.rpc("getblockcount")
    hc.send(cmd(CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", 200))))
    locked_at, other, mined = None, None, 0
    while time.time() - last_marked < n2 + 2:
        el = time.time() - last_marked
        if mined < 3 and el > 1.0 + 1.5 * mined:
            net.mine(1)
            mined += 1
        w = api.wallet()[0]
        if w == "locked":
            locked_at = time.time() - last_marked
            break
        if not unlocked(w):
            other = w
        time.sleep(0.05)
    rv1 = mc.find(r"node-log chan-revoked channel=%s n=1 " % chan, start=mmark)[0]
    tip = mc.find(r"chain-tip height=%d\b" % (tip0 + 3), start=mmark)[0]
    check(rv1 is not None and mc.times[rv1] < last_marked + n2,
          "2: inside the idle window the member signed commitment 2 and revoked 1 (the host's update_fee)")
    check(tip is not None and mc.times[tip] < last_marked + n2,
          "2: inside the idle window the member followed three blocks, to height %d" % (tip0 + 3))
    check(locked_at is not None and locked_at >= n2 - 0.05,
          "2: never locked before N after the last marked request (%s)" % locked_at)
    check(locked_at is not None and locked_at <= n2 + 2, "2: seen locked by N + 2 s (%s)" % locked_at)
    check(other is None, "2: no other state on the way (%s)" % other)
    ds = mc.wait_for(r"idle-lock drop-start how=idle late_ms=(-?\d+)", start=mmark, timeout=5)
    late = int(ds.group(1)) if ds else None
    check(late is not None and 0 <= late <= START_BOUND_MS,
          "2: the idle drop started at N or after, within %d ms of it (late_ms=%s)" % (START_BOUND_MS, late))
    print("     late_ms: %s; seen locked %.2f s after the last marked request" % (late, locked_at or -1))

    # 3. locked and wiped, as the manual lock's test shows it
    check(mc.wait_for(r"idle-lock dropped how=idle", start=mmark, timeout=5) is not None, "3: the idle drop")
    check(mc.wait_for(r"transport-key wiped zero=1", start=mmark, timeout=10) is not None,
          "3: the keys are wiped (the unlock module's line)")
    w, s = api.wallet()
    check(w == "locked" and ((s or {}).get("lock") or {}).get("since") == "idle", "3: locked, lock.since idle (%s)" % s)
    old = api.session
    st, e = api.call("GET", "/activity?limit=1", token=old)
    reason = (((e or {}).get("params") or {}).get("ended") or {}).get("reason")
    check(st == 423 and (e or {}).get("code") == "wallet_locked" and reason == "idle_lock",
          "3: the old session token: 423 wallet_locked, ended.reason idle_lock (%s %s)" % (st, e))
    check(api.token_files() == [], "3: the socket token file is gone")

    # 4. locked with a channel on the chain: what keeps working, what stops (the breach is in 7)
    lw = mc.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+)", start=mmark, timeout=30)
    check(lw is not None and lw.group(1) == "watcher_locked" and lw.group(3) == "1",
          "4 keeps: the locked watcher runs from the penalty file, one channel (%s)" % ((lw.groups() if lw else None),))
    check(mc.wait_for(r"lwatch-watch-outpoint txid=%s vout=0" % LR.internal(funding), start=mmark, timeout=30)
          is not None, "4 keeps: it watches the channel output on the chain")
    st, s = api.call("GET", "/status", session=False)
    check(st == 200 and ((s or {}).get("watching") or {}).get("state") == "watcher_locked",
          "4 keeps: the locked status says watcher_locked (%s)" % ((s or {}).get("watching"),))
    drop = hc.wait_for(r"disconnected peer=%s" % peer_id(mkey), start=hmark, timeout=20)
    check(drop is not None, "4 stops: the member's node stops; the host sees its link drop")
    # every call but the locked ones: 423 wallet_locked
    for method, path, body in (("GET", "/activity?limit=1", None), ("GET", "/settings/application", None),
                               ("PATCH", "/settings/application", {"wallet_lock_after_idle_s": 300}),
                               ("GET", "/factories", None), ("GET", "/lobbies", None),
                               ("PUT", "/signing", {"member_signing": "auto"}),
                               ("POST", "/wallet/lock", {"confirm": "lock_wallet"})):
        st, e = api.call(method, path, body, user=True, session=False)
        check(st == 423 and (e or {}).get("code") == "wallet_locked",
              "4 stops: %s %s answers 423 wallet_locked (%s %s)" % (method, path, st, (e or {}).get("code")))
    # no new signature: the host's next update_fee gets no revocation from the locked member
    hmark2, mmark2 = hc.mark(), mc.mark()
    hc.send(cmd(CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", 250))))
    time.sleep(3.0)
    check(mc.count(r"chan-revoked|chan-signed", start=mmark2) == 0 and
          hc.count(r"node-log chan-revoked channel=%s n=2 " % chan, start=hmark2) == 0,
          "4 stops: the host's update_fee while locked: the member signs nothing and revokes nothing")
    check(mc.count(r"wallet state=unlocked", start=mmark) == 0 and mc.count(r"chan-resumed", start=mmark) == 0,
          "4: the wallet stayed locked")

    # 5. the unlock: the node runs again, the timer with it
    mark = mc.mark()
    check(api.sign_in(), "5: the unlock (a right passphrase)")
    check(wait_ready(api), "5: the node runs again")
    check(mc.wait_for(r"idle-lock start after_s=3600 div=%d" % DIV, start=mark, timeout=10) is not None,
          "5: the timer starts again at the unlock, with the saved 3600 s")

    # 6. the setting survives a restart
    mc.stop()
    api.port = free_port()   # the old port may linger a moment
    mc = member()
    check(mc.wait_for(r"idle-lock start after_s=3600 div=%d" % DIV, timeout=60) is not None,
          "6: started again on the same folder: the timer starts with 3600")
    api.session = None
    check(api.sign_in() and wait_ready(api), "6: unlocked after the restart")
    st, g = api.call("GET", "/settings/application")
    check(st == 200 and g == {"wallet_lock_after_idle_s": 3600}, "6: GET reads 3600 after the restart (%s)" % g)
    mark = mc.mark()
    locked6 = lock_at_n(api, 3600.0 / DIV, "6")
    w, s = api.wallet()
    check(((s or {}).get("lock") or {}).get("since") == "idle", "6: lock.since idle")

    # 7. the breach while idle-locked: the watcher answers it, to the sat
    lw = mc.wait_for(r"lwatch state=(\S+) reason=(\S+) channels=(\d+) entries=(\d+)", start=mark, timeout=30)
    check(lw is not None and lw.group(1) == "watcher_locked" and lw.group(3) == "1",
          "7 keeps: after the idle lock the watcher runs again, one channel (%s)" % ((lw.groups() if lw else None),))
    check(mc.wait_for(r"lwatch-watch-outpoint txid=%s vout=0" % LR.internal(funding), start=mark, timeout=30)
          is not None, "7 keeps: it watches the channel output")
    time.sleep(1.0)
    mark = mc.mark()
    try:
        node.rpc("sendrawtransaction", c0.group(1))
    except K.RPCError as ex:
        check(False, "the node takes the host's revoked commitment 0 (%s)" % ex)
        return
    net.mine(1)
    pen = mc.wait_for(r"lwatch-penalty target=0 txid=(\w+) spends=(\w+):(\d+) in=(\d+) out=(\d+) fee=(\d+) sent=(\d)",
                      start=mark, timeout=60)
    if not check(pen is not None and pen.group(2) == revoked,
                 "7 keeps: the revoked commitment 0 is mined; the locked watcher answers with the penalty"):
        return
    ptx = pen.group(1)
    check(K.wait_for(lambda: node.in_mempool(ptx), 60), "7 keeps: the penalty reaches the node")
    net.mine(1)
    tx = node.rpc("getrawtransaction", ptx, True)
    vin, vout_v, fee = int(pen.group(4)), int(pen.group(5)), int(pen.group(6))
    outs = [(int(round(o["value"] * 1e8)), o["scriptPubKey"]["hex"]) for o in tx["vout"]]
    check(node.confirmations(ptx) == 1 and tx["vin"][0]["txid"] == revoked and
          c0tx["outs"][int(pen.group(3))][0] == vin and outs == [(vout_v, mkf["payout"])] and vout_v == vin - fee > 0,
          "7 keeps: the penalty %s is mined and pays the member's payout script %d sat = %d - fee %d, to the sat" %
          (ptx[:16], vout_v, vin, fee))
    net.mine(LR.BURIAL - 1)
    check(mc.wait_for(r"lwatch-penalty-confirmed txid=%s spender=%s confirmations=%d" % (ptx, ptx, LR.BURIAL),
                      start=mark, timeout=60) is not None,
          "7 keeps: buried %d deep, the watcher takes it as confirmed" % LR.BURIAL)
    check(mc.count(r"wallet state=unlocked", start=mark) == 0, "7: the wallet stayed locked throughout")

    # 8. the unlock records the claim; then, with nothing left to hold it, the idle lock fires at N again
    mark = mc.mark()
    check(api.sign_in() and wait_ready(api), "8: the unlock")
    check(mc.wait_for(r"node-log chan-lwclaim-recorded channel=%s n=0 penalty=%s written_while_locked=1" % (chan, ptx),
                      start=mark, timeout=60) is not None,
          "8: the node records the watcher's claim, written while locked")
    check(mc.wait_for(r"node-log chan-lwclaim-checked channel=%s n=0 penalty=%s .*shown=fact" % (chan, ptx),
                      start=mark, timeout=60) is not None, "8: and checks it on the chain: a fact")
    # no new block yet: the penalty is buried (B deep, a fact on the chain), so nothing holds (IL-4 (c) ends)
    held = None
    lock8 = lock_at_n(api, 3600.0 / DIV, "8", report=False)
    if lock8 is None:
        st, s = api.bearer("/status")
        held = ((s or {}).get("idle_lock") or {}).get("waiting_for")
        HELD_AFTER_BREACH[0] = (held, None)
        # blocks, one at a time, each followed by the unlocked node, until the hold ends and the lock fires by
        # itself (no use needed); the count is reported (D-idlereg-2)
        for k in range(1, 7):
            mark = mc.mark()
            tip0 = node.rpc("getblockcount")
            net.mine(1)
            if not check(mc.wait_for(r"chain-tip height=%d\b" % (tip0 + 1), start=mark, timeout=30) is not None,
                         "8: the unlocked node follows block %d" % (tip0 + 1)):
                break
            if mc.wait_for(r"idle-lock drop-start how=idle", start=mark, timeout=1.5) is not None:
                HELD_AFTER_BREACH[0] = (held, k)
                break
        check(HELD_AFTER_BREACH[0] and HELD_AFTER_BREACH[0][1] <= LR.BURIAL,
              "8: within B = %d more blocks the hold ends and the idle drop starts by itself (%s)" %
              (LR.BURIAL, HELD_AFTER_BREACH[0] and HELD_AFTER_BREACH[0][1]))
    check(api.wallet()[0] == "locked" or K.wait_for(lambda: api.wallet()[0] == "locked", 5),
          "8: after the answered breach, the wallet idle-locks")
    print("     8: right after the unlock, the answered breach %s" %
          ("holds nothing: locked at N" if lock8 else "holds the lock: %s, until %s more block(s) (D-idlereg-2)" %
           HELD_AFTER_BREACH[0]))
    bad = [(p.name, l) for p in procs for l in p.lines if "node-error" in l or "fatal" in l]
    check(not bad, "no node-error or fatal line in any process (%s)" % bad[:2])


def lock_at_n(api, n_s, what, report=True):
    """From a marked request: unlocked at N - 1 s, locked by N plus the client's slack. The lock's moment, or None."""
    api.call("GET", "/session", user=True)
    t_use = time.time()
    st, s = api.call("GET", "/session")
    il = (s or {}).get("idle_lock") or {}
    if report:
        check(il.get("after_s") == int(n_s * DIV) and abs((il.get("due_at") or 0) - (t_use + n_s)) <= 2,
              "%s: idle_lock.after_s %d, due_at the last use plus %.0f s (%s)" % (what, n_s * DIV, n_s, il))
    while time.time() - t_use < n_s - 1.0:
        time.sleep(0.1)
    w = api.wallet()[0]
    if report:
        check(unlocked(w), "%s: still unlocked at %.0f s (%s)" % (what, n_s - 1.0, w))
    at = None
    while time.time() - t_use < n_s + 2.0:
        if api.wallet()[0] == "locked":
            at = time.time() - t_use
            break
        time.sleep(0.05)
    if report:
        check(at is not None and at >= n_s - 0.05, "%s: locked by %.0f s plus the client's slack (%s)" % (what, n_s, at))
    return at


def fixture(mc, hc, hkey, mkey, node, net, coins):
    """program_locked_regtest's channel, on the chain, the host's commitment 0 revoked."""
    scope, index, c = bytes([0x21]) * 32, struct.pack(">I", 3), struct.pack(">I", 7)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark, timeout=20)
        return LR.fields(m.group(1)) if m else None

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return None
    xh = KR.lobby(KR.bip39_seed(KR.ART), "regtest", 0, 4, host=True)
    xm = KR.lobby(KR.bip39_seed(KR.VOTE), "regtest", 0, 4, host=False)
    hf, mf = bytes.fromhex(hkf["factory"]), bytes.fromhex(mkf["factory"])
    if not check(CR.ser(CR.pub(xh)) == hf and CR.ser(CR.pub(xm)) == mf, "the test derives both factory keys"):
        return None
    txid0, vout0, value0, spk0 = coins.take()
    pv = LR.CHP_KICK + 240 + LR.PARENT_FEE
    parent = coins.sign(K.ser_tx(2, [(txid0, vout0, 0xFFFFFFFD)], [(pv, K.P2A), (value0 - pv - 1000, spk0)]))
    ptxid = node.rpc("sendrawtransaction", parent)
    net.mine(1)
    rec30 = bytes.fromhex(ptxid)[::-1] + struct.pack(">I", 0)

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    mmark = mc.mark()
    mc.send(cmd(LR.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, LR.FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    if not check(mc.wait_for(r"command-result .*status=200", start=mmark, timeout=10) is not None,
                 "the member saves conditions with a fee cap"):
        return None
    mmark, hmark = mc.mark(), hc.mark()
    mc.send(cmd(CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, c), (20, hf), (22, bp(hkf)),
                (30, rec30)))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mmark, timeout=20)
    hc.send(cmd(CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, c), (20, mf), (22, bp(mkf)),
                (24, bytes.fromhex(mkf["K"])), (26, bytes.fromhex(mkf["payout"])), (30, rec30)))
    ms = mc.wait_for(r"node-log chan-standin channel=\w+ kickoff=([0-9a-f]+) leaf=([0-9a-f]+)", start=mmark, timeout=20)
    if not check(mo is not None and ms is not None, "the channel opens over the stand-in path"):
        return None
    chan, funding = mo.group(1), mo.group(2)
    kick, leaf = LR.read_tx(bytes.fromhex(ms.group(1))), LR.read_tx(bytes.fromhex(ms.group(2)))
    c0 = hc.wait_for(r"node-log chan-own-raw channel=%s n=0 hex=([0-9a-f]+)" % chan, start=hmark, timeout=30)
    s0 = mc.wait_for(r"node-log chan-signed-other channel=%s n=0 txid=(\w+)" % chan, start=mmark, timeout=30)
    if not check(c0 is not None and s0 is not None, "commitment 0 completes"):
        return None
    c0tx = LR.read_tx(bytes.fromhex(c0.group(1)))
    revoked = LR.display(CR.txid(c0tx))
    try:
        node.rpc("sendrawtransaction", ms.group(1))
    except K.RPCError as e:
        check(False, "the node takes the kickoff (%s)" % e)
        return None
    net.mine(1)
    spk = kick["outs"][0][1]
    d = LR.tweaked_secret(xh, xm, hf, mf)
    msg = CR.sighash(leaf, [(kick["outs"][0][0], spk)], 0, 0x00)
    leaf["ins"] = [(leaf["ins"][0][0], leaf["ins"][0][1], leaf["ins"][0][2], [CR.schnorr_sign(msg, d, bytes(32))])]
    anchor_vout = next(i for i, (_v, s) in enumerate(leaf["outs"]) if s == LR.P2A)
    child = K.ser_tx(3, [(funding, anchor_vout, 0xFFFFFFFD)], [(0, LR.OP_RETURN)])
    try:
        node.rpc("submitpackage", [CR.tx_ser(leaf).hex(), child])
    except K.RPCError as e:
        check(False, "the node takes the leaf and its anchor child (%s)" % e)
        return None
    net.mine(1)
    if not check(node.confirmations(funding) >= 1, "the channel output %s:0 is on the chain" % funding[:16]):
        return None
    mmark = mc.mark()
    hc.send(cmd(CH_FEE, (12, bytes.fromhex(chan)), (14, struct.pack(">I", 150))))
    rv = mc.wait_for(r"node-log chan-revoked channel=%s n=0 txid=(\w+) penalties=(\d+)" % chan, start=mmark, timeout=30)
    if not check(rv is not None and rv.group(1) == revoked, "the member holds the revocation of the host's commitment 0"):
        return None
    check(mc.wait_for(r"pfile-append n=0 count=1 record_count=1", start=mmark, timeout=20) is not None,
          "its penalty is in the member's penalty file")
    return chan, funding, c0, c0tx, revoked, mkf


if __name__ == "__main__":
    sys.exit(main())
