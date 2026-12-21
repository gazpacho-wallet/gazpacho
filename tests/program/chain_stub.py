#!/usr/bin/env python3
"""program_chain_stub (written by review B of PR 27, copied as written): the chain adapter against a local Esplora stub (plain
HTTP on loopback, which ports/chain allows). usage: chain_t.py GAZPACHO_TEST WORKDIR [ignored]

P7: the chain worker checks headers (proof of work, linking), so the stub
serves the recorded signet blocks 329437 to 329439 (ports/chain/tests/data)
instead of made-up hashes, and the slow server is now an assertion: the loop
is not held. The slow server holds the tip reads until the test lets them go,
so the loop's timer is counted while the program itself still has those
requests open (their connections are checked from the stub's side), its pace is
read from the program's own turns (how late each fire comes), and the stop is
checked to come before their answer, timed by the program: no wall-clock rate."""
import http.server
import os
import re
import select
import shutil
import socket
import subprocess
import sys
import threading
import time

EXE, WORK = sys.argv[1], sys.argv[2]
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")


def data(name):
    with open(os.path.join(DATA, name), "rb") as f:
        return f.read().strip().decode()


HASH = {h: data("block_hash_%d.txt" % h) for h in (329437, 329438, 329439)}
HEADER = {HASH[h]: data("header_%d.txt" % h) for h in HASH}
shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
GEN = {"signet": "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6",
       "mainnet": "000000000019d6689c085ae165831e934ff763ae46a2a6c172b3f1b60a8ce26f",
       "testnet4": "00000000da84f2bafbbc53dee25a72ae507ff4914b867c565be350b0da8bf043"}
state = {"genesis": GEN["signet"], "tip": 329438, "delay": 0.0, "hits": 0,
         "hold_after": None, "tip_reads": 0, "held": 0, "answered_held": 0}
release = threading.Event()
held_conns = []   # each held read: (its connection, the loop's timer fires when it came)
seen = {"lines": []}   # the running program's lines, read by the handler
fails = []


def check(c, what):
    print(("ok   " if c else "FAIL ") + what, flush=True)
    if not c:
        fails.append(what)


def fires(lines):
    return sum(1 for l in list(lines) if " test-timer fired " in l)


def lates(lines):
    """Each fire's late_ms, in order: how far past its due time the loop fired it, on the
    program's own clock."""
    return [int(m.group(1)) for m in (re.search(r" test-timer fired .* late_ms=(\d+)", l) for l in list(lines)) if m]


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        state["hits"] += 1
        if state["delay"] and self.path == "/blocks/tip/height":
            time.sleep(state["delay"])
        if state["hold_after"] is not None and self.path == "/blocks/tip/height":
            state["tip_reads"] += 1
            if state["tip_reads"] > state["hold_after"]:
                # held until the test lets go: a chain request surely in progress
                held_conns.append((self.connection, fires(seen["lines"])))
                state["held"] += 1
                release.wait()
                state["held"] -= 1
                state["answered_held"] += 1
        if self.path == "/blocks/tip/height":
            body = str(state["tip"])
        elif self.path == "/block-height/0":
            body = state["genesis"]
        elif self.path.startswith("/block-height/") and int(self.path.rsplit("/", 1)[1]) in HASH \
                and int(self.path.rsplit("/", 1)[1]) <= state["tip"]:
            body = HASH[int(self.path.rsplit("/", 1)[1])]
        elif self.path.startswith("/block/") and self.path.endswith("/header") and self.path[7:71] in HEADER:
            body = HEADER[self.path[7:71]]
        elif self.path.startswith("/scripthash/") and self.path.endswith("/utxo"):
            body = "[]"   # an address with no unspent output, as a real Esplora server answers
        elif self.path.startswith("/scripthash/") and self.path.count("/") == 2:
            zero = '{"funded_txo_count":0,"funded_txo_sum":0,"spent_txo_count":0,"spent_txo_sum":0,"tx_count":0}'
            body = '{"scripthash":"%s","chain_stats":%s,"mempool_stats":%s}' % (self.path[12:], zero, zero)
        else:
            self.send_response(404)
            self.end_headers()
            return
        b = body.encode()
        try:
            self.send_response(200)
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)
        except (BrokenPipeError, ConnectionResetError):
            pass    # a held read's client is gone (the program was stopped): nothing to answer


srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
URL = "http://127.0.0.1:%d" % srv.server_address[1]


def run(name, args, timeout=None):
    d = os.path.join(WORK, name)
    os.makedirs(d, mode=0o700, exist_ok=True)
    os.chmod(d, 0o700)
    p = subprocess.Popen([EXE, "--data-dir", d, "--name", name, "--no-interface", "--role", "host",
                          "--listen", "127.0.0.1:0", "--chain-url", URL] + args,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
    lines = []
    threading.Thread(target=lambda: [lines.append(l.rstrip("\n")) for l in p.stdout], daemon=True).start()
    return p, lines


# Wrong networks are refused at start (exit 5).
for net in ("mainnet", "testnet4"):
    state["genesis"] = GEN[net]
    p, L = run("wrong-" + net, [])
    rc = p.wait(20)
    check(rc == 5, "a %s chain server is refused for a signet host (exit %s)" % (net, rc))
state["genesis"] = GEN["signet"]

def wait_for(lines, pred, limit_s):
    """Waits until pred(lines) holds or limit_s has passed; returns whether it held. The
    process's lines arrive on their own thread."""
    end = time.time() + limit_s
    while time.time() < end:
        if pred(list(lines)):
            return True
        time.sleep(0.05)
    return pred(list(lines))


def told_after_second_ready(lines):
    r = [i for i, l in enumerate(lines) if " ready incarnation=" in l]
    return len(r) >= 2 and any("chain-tip told height=329438" in l for l in lines[r[1]:])


# The tip is told at every start, including an in-process restart; a new tip once.
# The tip moves only once the second incarnation is up and has been told the old tip, and
# the run then waits for the new tip's report rather than a fixed time: the program keeps
# its requests to a signet server 250 ms apart (GZP_PACE_PUBLIC_MS), so a header sync is
# five paced requests and the report can come more than 2 s after the move, later under
# load (the fixed 2.0 s and 1.5 s sleeps here failed about one run in six). After the
# report it watches 1.5 s more (seven polls), so "once" is checked over a full window.
p, L = run("tip", ["--chain-poll-ms", "200", "--test-node-error-at", "1", "--test-timer-ms", "1000"])
wait_for(L, told_after_second_ready, 60)
state["tip"] = 329439
if wait_for(L, lambda ls: any(re.search(r" chain-tip height=329439", l) for l in ls), 60):
    time.sleep(1.5)
p.terminate()
p.wait(15)
time.sleep(0.2)
open(os.path.join(WORK, "tip.log"), "w").write("\n".join(L) + "\n")
readies = [i for i, l in enumerate(L) if " ready incarnation=" in l]
check(len(readies) >= 2, "the host restarted in process (%d readies)" % len(readies))
for k, i in enumerate(readies):
    nxt = readies[k + 1] if k + 1 < len(readies) else len(L)
    check(any("chain-tip told height=329438" in l for l in L[i:nxt]),
          "incarnation %d is told the tip after its start" % (k + 1))
new = [l for l in L if re.search(r" chain-tip height=329439", l)]
check(len(new) == 1, "a new tip is reported once (%d)" % len(new))
check(not any(re.search(r" chain-tip height=329438", l) for l in L), "an unchanged tip is not reported again")

# A slow chain server does not hold the loop (P7): the worker waits, not the loop.
# The start's own tip read (blocking, by design) is answered at once; every later
# tip read is held until the test lets it go. Two read the tip after the start, the
# worker and the wallet scan, one read at a time each. The loop's 50 ms timer must
# fire 60 times (3 s of them, as many as the old 8 s window asked for) while the
# program itself keeps both current tip reads open: fires count only from the
# arrival of the newer of the two held reads still open, their connections are
# checked open from the stub's side, and the program must not log giving up on the
# chain. A held read the program ends and asks again (a reset of the worker ends
# the request in progress) starts the count again. The program's request timeout is
# 120 s (--test-chain-timeout-ms, test build only), so it does not drop a held read
# inside the 120 s wait below: that wait only bounds a hang, and a loaded runner (a
# sanitizer build, a parallel build) cannot fail a loop that is not held. A loop
# that waits for the worker's network step gets no fire while the worker's read is
# open, and fires after the program drops a read do not count (cs-loop-waits-worker).
# The count alone has no pace: a loop held a bounded time in every turn still fires
# 60 times inside the hang guard (review of #362, re-check 1, H1). So the pace is
# measured in the program's own turns: each fire logs how late its turn came past the
# timer's due time (late_ms, the loop's monotonic clock), and the 50 ms periods the
# loop missed from the first held read on (each fire's late_ms // 50, summed) must be
# at most MISSED_MAX, a loop held 1 s in all. A loop held in every turn misses periods at
# every fire (cs-loop-waits-worker-1s: about 19 each), one held once for seconds
# misses them all at once (cs-loop-held-once-3s: about 60); a loaded runner or a
# sanitizer build delays a scattered turn by under one period, which counts nothing,
# and the runner that counts the fires is not timed at all. The two reads are those of
# the worker and of the wallet scan: if the scan ever stops reading the tip here, the
# test fails at "held" below while the loop is fine (re-check 1, N1).
state["hold_after"] = 1
p, L = run("slow", ["--chain-poll-ms", "100", "--test-timer-ms", "50", "--test-chain-timeout-ms", "120000"])
seen["lines"] = L


def still_open(conn):
    """Whether the program still has this held request's connection open: nothing
    to read on it, or bytes that are not its end (a closed or reset end is given up)."""
    try:
        if not select.select([conn], [], [], 0)[0]:
            return True
        return conn.recv(1, socket.MSG_PEEK) != b""
    except OSError:
        return False


def gave_up(lines):
    """The program's own lines that it dropped a chain request (a timeout or an error)."""
    return [l for l in list(lines) if (" chain-sources " in l and not l.endswith(" chain-sources ok"))
            or " wallet-coins incomplete" in l]


def fires_while_held(lines):
    """The fires since both current tip reads were held, the program having both still
    open (None if it does not). Read before the connections, so a fire counted came
    while they were open."""
    now = fires(lines)
    held_now = [at for c, at in list(held_conns) if still_open(c)]
    if len(held_now) < 2 or gave_up(lines):
        return None
    return now - max(held_now)


def held_count(lines):
    n = fires_while_held(lines)
    return -1 if n is None else n


held = wait_for(L, lambda ls: fires_while_held(ls) is not None, 60)
check(held, "the worker's and the wallet scan's tip reads are held by the stub (%d tip reads)" % state["tip_reads"])
wait_for(L, lambda ls: held_count(ls) >= 60 or p.poll() is not None, 120)
L1 = list(L)    # the lines the count is read from
f1 = held_count(L1)
quit60 = gave_up(L)
still = state["answered_held"] == 0
print("note: slow chain server (tip reads held): %d test-timer fires at 50 ms while the program kept both open; "
      "%d held reads, %d still open; %d tip reads"
      % (f1, len(held_conns), sum(1 for c, _ in list(held_conns) if still_open(c)), state["tip_reads"]))
for l in quit60:
    print("note: gave up: " + l)
# Kills cs-loop-waits-worker.
check(held and still and f1 >= 60,
      "a slow chain server does not hold the loop (%d timer fires while the program kept its tip reads open)" % f1)
# Kills cs-loop-waits-worker-1s and cs-loop-held-once-3s: every fire from the first held
# read's arrival (a hold before the second read arrives counts too) to the end of the
# lines the count was read from.
MISSED_MAX = 20
all_lates = lates(L1)
since_hold = all_lates[held_conns[0][1]:] if held_conns and f1 >= 60 else []
missed = sum(x // 50 for x in since_hold)
print("note: %d fires since the first held read came late_ms median %s, max %s: %d periods of 50 ms missed"
      % (len(since_hold), sorted(since_hold)[len(since_hold) // 2] if since_hold else "-",
         max(since_hold) if since_hold else "-", missed))
check(len(since_hold) >= 60 and missed <= MISSED_MAX,
      "the loop keeps its timer's pace while the tip reads are held (%d periods of 50 ms missed, at most %d)"
      % (missed, MISSED_MAX))
# SIGTERM with those reads still open and unanswered: the stop does not wait for them.
alive = p.poll() is None
open_at_stop = fires_while_held(L) is not None
p.terminate()
t0 = time.time()
try:
    rc = p.wait(30)
except subprocess.TimeoutExpired:
    rc = None
stop_s = time.time() - t0
unanswered = state["held"] >= 1 and state["answered_held"] == 0
release.set()
if rc is None:
    p.kill()
    p.wait(15)
wait_for(L, lambda ls: state["held"] == 0, 10)    # the held handlers done before the end
# The stop's time is the program's own, from the signal to its "stopped" line
# (since_signal_ms, test build): the process's exit after it (a sanitizer's exit
# work) is not the stop, and the 30 s wait above only bounds a hang (re-check 1, M1).
wait_for(L, lambda ls: any(" stopped status=" in l for l in ls), 5)
since = [int(m.group(1)) for m in (re.search(r" stopped status=\d+ since_signal_ms=(\d+)", l) for l in list(L)) if m]
stop_ms = since[-1] if since else None
print("note: SIGTERM: stopped %s ms after the signal by the program's clock, exited after %.1f s, the tip reads held"
      % (stop_ms, stop_s))
check(alive and open_at_stop and rc == 0 and unanswered and stop_ms is not None and stop_ms < 2000,
      "SIGTERM stops it in %s ms with a chain request in progress, before its answer (exit %s)" % (stop_ms, rc))
print("RESULT %s failures=%d" % ("PASS" if not fails else "FAIL", len(fails)))
sys.exit(1 if fails else 0)
