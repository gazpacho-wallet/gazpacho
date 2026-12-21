#!/usr/bin/env python3
"""program_chain_stub (written by review B of PR 27, copied as written): the chain adapter against a local Esplora stub (plain
HTTP on loopback, which ports/chain allows). usage: chain_t.py GAZPACHO_TEST WORKDIR [ignored]

P7: the chain worker checks headers (proof of work, linking), so the stub
serves the recorded signet blocks 329437 to 329439 (ports/chain/tests/data)
instead of made-up hashes, and the slow server is now an assertion: the loop
is not held. The slow server holds a tip read until the test lets it go, so
the loop's timer is counted while that read is surely in progress, and the
stop is checked to come before its answer: no wall-clock rate or bound."""
import http.server
import os
import re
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
fails = []


def check(c, what):
    print(("ok   " if c else "FAIL ") + what, flush=True)
    if not c:
        fails.append(what)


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
# tip read, the worker's, is held until the test lets it go. While one is held the
# loop's 50 ms timer must keep firing: 60 fires (3 s of them) are waited for, as
# many as the old 8 s window asked for. Counting them while the read is held,
# not over a fixed wall-clock window, keeps a loaded runner (a sanitizer build,
# a parallel build) from failing a loop that is not held.
state["hold_after"] = 1
p, L = run("slow", ["--chain-poll-ms", "100", "--test-timer-ms", "50"])


def fires(lines):
    return sum(1 for l in lines if " test-timer fired " in l)


held = wait_for(L, lambda ls: state["held"] >= 1, 60)
check(held, "the worker's tip read is held by the stub (%d tip reads)" % state["tip_reads"])
f0 = fires(L)
wait_for(L, lambda ls: fires(ls) - f0 >= 60, 120)
f1 = fires(L) - f0
still = state["held"] >= 1 and state["answered_held"] == 0
print("note: slow chain server (a tip read held): %d test-timer fires at 50 ms while it was held" % f1)
check(held and still and f1 >= 60,
      "a slow chain server does not hold the loop (%d timer fires while a tip read was held)" % f1)
# SIGTERM with that read still unanswered: the stop does not wait for it.
alive = p.poll() is None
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
wait_for(L, lambda ls: state["held"] == 0, 10)    # the held handler done before the end
print("note: SIGTERM took %.1f s with the tip read held" % stop_s)
check(alive and rc == 0 and unanswered and stop_s < 2.0,
      "SIGTERM stops it in %.1f s with a chain request in progress, before its answer (exit %s)" % (stop_s, rc))
print("RESULT %s failures=%d" % ("PASS" if not fails else "FAIL", len(fails)))
sys.exit(1 if fails else 0)
