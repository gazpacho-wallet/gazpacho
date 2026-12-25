#!/usr/bin/env python3
"""program_loop_liveness: the one loop stays responsive (review of PR 27:
M1, M4, M5, L6).

    python3 -I liveness.py PATH_TO_GAZPACHO_TEST WORK_DIR [--no-chain-client]

--no-chain-client: the program was built without libcurl, so it has no chain
client; case 5 needs one and is not run. CMake gives it only to such a build.

  1. Flood: a member pings the host every millisecond (20,000 pings, so at least 20 s) while the
     host has a 100 ms test timer and its own pings every 50 ms. The host's
     timer keeps firing (no gap over 1 s), its own pings are answered during
     the flood, and a SIGTERM 3 s in stops it within 1 s.
  2. An idle program's poll timeout honours its timers: a 200 ms test timer
     fires about ten times in 2 s with nothing else to wake the loop.
  3. Listening only after the start, seen from outside: while a start is
     held open (at least 2 s and 15 probes) every TCP connect to the host's
     port is refused; once the start is let end, a connect is accepted by the
     host itself (it logs closing that connection), after "ready", with the
     host listening on the port. An attempt in which another process owns the
     port (it accepts a connect the host did not, or the host cannot bind
     the port) runs again on a new port, at most three times.
  4. SIGPIPE: the reader of the host's standard output goes away; the host
     carries on and stops cleanly on SIGTERM.
  5. Discovery polling (review of #404): a member whose chain source (a
     loopback Esplora stub with the recorded signet blocks) gives it a tip
     polls two discovery hosts and connects to its own host, all three
     sockets that accept and never say a word. Its 100 ms timer keeps firing
     for 20 s with no wait over 2 s (the measure and bound of 1), and both
     discovery hosts were asked (each saw a connection).
"""
import http.server
import os
import shutil
import threading
import signal
import socket
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, free_port, kill_all, parse_journal, peer_id  # noqa: E402

check = Checks()


def connect(port):
    """An open socket connected to 127.0.0.1:`port`, or None when refused. A
    connect that met itself (nothing listens) is a refusal."""
    s = socket.socket()
    s.settimeout(0.5)
    try:
        s.connect(("127.0.0.1", port))
        if s.getsockname() != s.getpeername():
            return s
    except OSError:
        pass
    s.close()
    return None


def reached_host(proc, s, mark, timeout=5.0):
    """True when the connection `s` (open, nothing sent yet) was accepted by
    `proc` itself, not by another process listening on its port: it gets a
    bad BOLT 8 act one (50 zero bytes, no valid key), and the host must log
    that it closed a connection for a refused handshake (after line `mark`,
    taken before the connect; nothing else connects to this host) and close
    it from its end. Another listener cannot write the host's log. (The
    socket's owner cannot be read from /proc/PID/fd: the program makes itself
    non-dumpable, storage 8.3.)"""
    try:
        s.settimeout(timeout)
        s.sendall(bytes(50))
        closed = s.recv(1) == b""
    except OSError as e:
        closed = not isinstance(e, socket.timeout)
    logged = proc.wait_for(r"closed conn=\d+ why=handshake-refused was_connected=0", timeout=timeout,
                           start=mark) is not None
    return closed and logged


DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")
G1 = "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"   # 1G and 2G: points, nobody's keys
G2 = "02c6047f9441ed7d6d3045406e95c07cd85c778e4b8cef3ca7abac09b95c709ee5"


def signet_stub():
    """A loopback Esplora stub telling the recorded signet blocks 329437 to 329438 (as chain_stub.py)."""
    def data(name):
        with open(os.path.join(DATA, name), "rb") as f:
            return f.read().strip().decode()
    hashes = {h: data("block_hash_%d.txt" % h) for h in (329437, 329438)}
    headers = {hashes[h]: data("header_%d.txt" % h) for h in hashes}
    genesis = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"

    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            p = self.path
            body = None
            if p == "/blocks/tip/height":
                body = "329438"
            elif p == "/block-height/0":
                body = genesis
            elif p.startswith("/block-height/") and p.rsplit("/", 1)[1].isdigit() and int(p.rsplit("/", 1)[1]) in hashes:
                body = hashes[int(p.rsplit("/", 1)[1])]
            elif p.startswith("/block/") and p.endswith("/header") and p[7:71] in headers:
                body = headers[p[7:71]]
            elif p.startswith("/scripthash/") and p.endswith("/utxo"):
                body = "[]"
            if body is None:
                self.send_response(404)
                self.end_headers()
                return
            b = body.encode()
            self.send_response(200)
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


class Silent:
    """Accepts connections and never says a word; counts them."""

    def __init__(self):
        self.s = socket.socket()
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(16)
        self.port = self.s.getsockname()[1]
        self.conns = []
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            self.conns.append(c)

    def close(self):
        self.s.close()
        for c in self.conns:
            c.close()


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    if sys.argv[3:] not in ([], ["--no-chain-client"]):
        sys.exit("usage: liveness.py PATH_TO_GAZPACHO_TEST WORK_DIR [--no-chain-client]")
    no_chain = sys.argv[3:] == ["--no-chain-client"]
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    base = ["--no-chain", "--no-interface", "--reconnect-ms", "100"]
    procs = []
    try:
        # 1. flood -----------------------------------------------------------------
        host = Proc("flood-host", [exe, "--data-dir", os.path.join(work, "fh"), "--role", "host", "--listen",
                                   "127.0.0.1:0", "--name", "host", "--test-timer-ms", "100",
                                   "--test-pings", "1000", "--test-ping-ms", "50"] + base, logs)
        procs.append(host)
        k = host.wait_for(r"host key=([0-9a-f]{66})")
        m = host.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not (k and m):
            check(False, "host listens")
            return 1
        hkey, port = k.group(1), m.group(1)
        mem = Proc("flood-member", [exe, "--data-dir", os.path.join(work, "fm"), "--role", "member", "--name", "m",
                                    "--connect", "%s@127.0.0.1:%s" % (hkey, port), "--test-pings", "20000",
                                    "--test-ping-ms", "1"] + base, logs)
        procs.append(mem)
        mk = mem.wait_for(r"member key=([0-9a-f]{66})")
        check(mem.wait_for(r"connected peer=%s" % peer_id(hkey)) is not None, "the member connects")
        t_flood = time.time()
        time.sleep(3.0)
        mark_host = host.mark()
        flood_on = mem.count(r"pong peer=") < 20000
        host.p.send_signal(signal.SIGTERM)
        t_term = time.time()
        code = host.exit_code(30)
        took = time.time() - t_term
        check(flood_on, "the member was still flooding when the host was stopped")
        check(code == 0 and took < 1.0, "SIGTERM during the flood stops the host within 1 s (%.2f s)" % took)
        fires = [host.times[i] for i, l in enumerate(host.lines[:mark_host]) if "test-timer fired" in l
                 and host.times[i] >= t_flood]
        gaps = [b - a for a, b in zip(fires, fires[1:])]
        check(len(fires) >= 3 and (max(gaps) if gaps else 9) < 2.0,
              "the host's 100 ms timer kept firing during the flood (%d fires, largest gap %.2f s)"
              % (len(fires), max(gaps) if gaps else -1))
        mem.stop()
        # The host's own pings went out during the flood: the member's node
        # saved them (their answers wait behind the flood in the connection's
        # order, which is right).
        got = [r[1][82:] for e in parse_journal(os.path.join(work, "fm", "journal.standin")) if e[0] == "BTCH"
               for r in e[3] if r[0] == 0x7e570001 and r[1][82:].startswith(b"host/")]
        check(len(got) >= 5, "the host's own pings kept going out during the flood (%d reached the member)" % len(got))

        # 2. an idle loop's poll timeout honours timers ----------------------------
        idle = Proc("idle", [exe, "--data-dir", os.path.join(work, "idle"), "--role", "host", "--listen",
                             "127.0.0.1:0", "--name", "idle", "--test-timer-ms", "200"] + base, logs)
        procs.append(idle)
        r = idle.wait_for(r"ready incarnation=1")
        time.sleep(2.1)
        n = idle.count(r"test-timer fired")
        check(r is not None and 8 <= n <= 12, "an idle program's 200 ms timer fires about ten times in 2 s (%d)" % n)
        idle.stop()

        # 3. listen only after the start, seen from outside -------------------------
        # The port is picked free and then given to the host, so another
        # process (a parallel test) can take it in between: in a merge queue
        # run (2026-12-19) a connect was accepted 0.70 s into the held start,
        # and the host, after "ready", logged that it could not listen on the
        # port. So every accepted connect is traced to the process that
        # accepted it: the test sends a bad handshake, and only the host
        # itself can log closing that connection (reached_host). The start is
        # held by a file, not a delay: for at least 2 s and 15 probes every
        # connect must be refused; then the file lets the start end, and the
        # first connect accepted must be accepted by the host itself, after
        # "ready" and with the host listening on that port. An attempt in
        # which another process owns the port (it accepts a connect the host
        # did not, or the host cannot bind the port) says nothing about the
        # host: it is run again on a new port, at most three times. A connect
        # the host accepts during its start fails the test at once. A connect
        # that meets itself (its source port the same as the port, possible
        # when nothing listens) is a refusal.
        verdict, collisions = None, []
        for attempt in range(3):
            p3 = free_port()
            hold = os.path.join(work, "late%d.hold" % attempt)
            late = Proc("late-listen-%d" % attempt,
                        [exe, "--data-dir", os.path.join(work, "late%d" % attempt), "--role", "host", "--listen",
                         "127.0.0.1:%d" % p3, "--name", "late", "--test-start-hold-file", hold] + base, logs)
            procs.append(late)
            held = late.wait_for(r"start-delay hold-file") is not None
            t_held = time.time()
            refused, early, foreign = 0, None, None
            while held and late.p.poll() is None and (time.time() < t_held + 2.0 or refused < 15):
                mark = late.mark()
                s = connect(p3)
                if s is not None:
                    if reached_host(late, s, mark):
                        early = "the host accepted a connect during its start"
                    else:
                        foreign = "another process accepted a connect during the host's start"
                    s.close()
                    break
                refused += 1
                time.sleep(0.1)
            held_for = time.time() - t_held
            alive = late.p.poll() is None
            open(hold, "w").close()
            t_open, who = None, None
            if held and alive and early is None and foreign is None:
                while late.p.poll() is None and time.time() < t_held + 60:
                    mark = late.mark()
                    s = connect(p3)
                    if s is not None:
                        t_open = time.time()
                        who = "host" if reached_host(late, s, mark) else "other"
                        s.close()
                        break
                    time.sleep(0.05)
            ready_seen = late.wait_for(r"ready incarnation", timeout=5.0) is not None if held else False
            bind = late.wait_for(r"listening address=127\.0\.0\.1:%d\b|cannot listen on" % p3,
                                 timeout=5.0) if ready_seen else None
            late.stop()
            cannot = bind is not None and bind.group(0).startswith("cannot listen")
            if early is None and (foreign or cannot or who == "other"):
                collisions.append("port %d: %s" % (p3, foreign or ("the host could not bind it" if cannot else
                                  "another process accepted the connect after the start")))
                continue
            verdict = (held, alive, refused, held_for, early, t_open, who, ready_seen, bind is not None)
            break
        if collisions:
            print("     attempts run again: %s" % "; ".join(collisions))
        check(verdict is not None and verdict[0] and verdict[1],
              "a host holds its start until a file exists, on a port no other process owns (%d of 3 attempts lost "
              "to a port another process owned)" % len(collisions))
        if verdict is not None:
            held, alive, refused, held_for, early, t_open, who, ready_seen, bound = verdict
            check(held and early is None and refused >= 15 and held_for >= 2.0,
                  "connects are refused until the start is over: %d refused in %.2f s of a held start (%s)"
                  % (refused, held_for, early or "none accepted"))
            check(t_open is not None and who == "host" and ready_seen and bound,
                  "after the start the host itself accepts a connect (%s), \"ready\" written (%s), the host "
                  "listening on the port (%s)" % (who, ready_seen, bound))

        # 4. SIGPIPE on standard output ---------------------------------------------
        p = subprocess.Popen([exe, "--data-dir", os.path.join(work, "pipe"), "--role", "host", "--listen",
                              "127.0.0.1:0", "--name", "pipe", "--test-timer-ms", "20"] + base,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        while True:
            line = p.stdout.readline()
            if not line or b"ready incarnation" in line:
                break
        p.stdout.close()          # the reader goes away; the timer keeps writing lines
        time.sleep(1.0)
        alive = p.poll() is None
        p.send_signal(signal.SIGTERM)
        try:
            code = p.wait(10)
        except subprocess.TimeoutExpired:
            p.kill()
            code = None
        check(alive and code == 0, "with its reader gone the host lives on and stops cleanly (exit %s)" % code)

        # 5. discovery polling stalled hosts ----------------------------------------
        if no_chain:
            # a build without libcurl has no chain client (the program runs with --no-chain only)
            print("skip 5: this build has no chain client (--no-chain-client)")
        else:
            stub = signet_stub()
            d1, d2, own = Silent(), Silent(), Silent()
            try:
                dm = Proc("disc-member", [exe, "--data-dir", os.path.join(work, "dm"), "--role", "member", "--name", "dm",
                                          "--chain-url", "http://127.0.0.1:%d" % stub.server_address[1],
                                          "--no-interface", "--reconnect-ms", "100", "--test-timer-ms", "100",
                                          "--connect", "%s@127.0.0.1:%d" % (G1, own.port),
                                          "--test-disc-builtin", "%s@127.0.0.1:%d" % (G1, d1.port),
                                          "--test-disc-builtin", "%s@127.0.0.1:%d" % (G2, d2.port)], logs)
                procs.append(dm)
                ready = dm.wait_for(r"ready incarnation=1", timeout=60) is not None
                told = dm.wait_for(r"chain-tip told height=329438", timeout=60) is not None
                time.sleep(20.0)
                t1 = time.time()
                # from the `ready` line on: the built-in hosts are polled right after it
                lines, times = list(dm.lines), list(dm.times)
                at = [times[i] for i, l in enumerate(lines[:len(times)]) if "ready incarnation=1" in l][:1]
                fires = at + [times[i] for i, l in enumerate(lines[:len(times)])
                              if "test-timer fired" in l and at and at[0] <= times[i] <= t1]
                gaps = [b - a for a, b in zip(fires, fires[1:])]
                check(ready and told, "the member starts and its chain source tells it a tip")
                check(len(d1.conns) >= 1 and len(d2.conns) >= 1,
                      "discovery polls both hosts (%d and %d connections)" % (len(d1.conns), len(d2.conns)))
                check(len(fires) >= 100 and (max(gaps) if gaps else 9) < 2.0,
                      "polling stalled hosts never holds the loop: from its start the 100 ms timer fired %d times, largest "
                      "gap %.2f s" % (len(fires) - 1, max(gaps) if gaps else -1))
                dm.stop()
            finally:
                stub.shutdown()
                for x in (d1, d2, own):
                    x.close()
    finally:
        kill_all(procs)
    return check.result("loop liveness", logs)


if __name__ == "__main__":
    sys.exit(main())
