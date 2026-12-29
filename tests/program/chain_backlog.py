#!/usr/bin/env python3
"""program_chain_backlog: the chain backlog under a flood of penalties sent again (program/pchain.h, THE LAST
LANE; spec/channel.md 10.3b rule 9; review e of #427, Medium 1; review f, finding 1).

One gazpacho-test process with a chain worker against ONE local Esplora stub (the recorded signet headers 329437
to 329439) that refuses every broadcast: one server, so no guards (with two or more, and at the real limits,
tests/program/test_chain_real.c, scene resends). The test command "chain-broadcast TX-HEX again" gives the chain
adapter what the node's BROADCAST action marked `again` would: a penalty a tip sends again for a breach that is
not confirmed. Those wait in the last lane and one at a time is with the worker; every other broadcast is in the
one line in front of it, as before. What the server is sent, and in which order, is asserted.

  1. (review e's probe) a tip's 880 penalties, a gap, the same 880 again: on the head reviewed the second tip
     overflowed the backlog of 1,024: fatal, a restart, 1,024 held broadcasts dropped. Now: no fatal, no restart,
     nothing dropped, and nothing that waits is kept twice.
  2. (review f's finding) a confirmed breach's 44, sent as a report sends them, while those 836 or more wait:
     they leave next, in the order asked, with at most one resend between any sixteen; four of them waited as
     resends and leave the last lane. Then the resends go on where they were, in their order.
  3. a full last lane (--test-chain-backlog 40): a resend that finds no room is left out and said by its txid,
     never fatal; a confirmed breach's are not held up by it; every one left out is taken when it is offered again
     (the next tips), and in the end every penalty has been sent.
  4. what is not sent again is never left out: more than fit is one fatal error and one restart, as before this
     rule; the resends go on after it.
  5. the whole path (tests/hostile/hh_resend.py's member with five revoked commitments): four named unconfirmed,
     a tip, then the fifth CONFIRMED while the four's penalties wait again: the server gets the fifth's next.

usage: chain_backlog.py GAZPACHO_TEST WORKDIR [measure WAITING FIRST GAP_S]
measure prints how long FIRST broadcasts of a report take behind WAITING resends and asserts nothing; with a last
argument --unmarked the resends are sent unmarked (a program without the last lane)."""
import hashlib
import http.server
import os
import re
import shutil
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "hostile"))
from gzp_harness import Proc, kill_all  # noqa: E402
import composite as C  # noqa: E402
import hh_resend  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")
shutil.rmtree(WORK, ignore_errors=True)
LOGS = os.path.join(WORK, "logs")
os.makedirs(LOGS)
TIP = 329438
GENESIS = b"00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
HELD = 1                   # the resends that the worker holds itself (THE LAST LANE)
SLOTS = 16                 # GZ_CHAINW_MAX_BROADCASTS
TIP_RESENDS = 880          # GZ_NODE_MAX_RESENDS
ONE_BREACH = 44            # GZ_CH_MAX_PENALTY
POST_S = 0.0               # what the stub takes for a broadcast
lock = threading.Lock()
posts = []                 # the txids sent to the server, in order (display form)


def data(name):
    with open(os.path.join(DATA, name), "rb") as f:
        return f.read().strip()


HASH = {h: data("block_hash_%d.txt" % h).decode() for h in (329437, 329438)}


def tx(i):
    """A transaction of its own for every i, with no witness."""
    return (struct.pack("<I", 3) + b"\x01" + struct.pack("<I", i) + bytes(28) + struct.pack("<I", 0) + b"\x00" +
            struct.pack("<I", 0xffffffff) + b"\x01" + struct.pack("<q", 1000) + b"\x01\x51" + struct.pack("<I", 0))


def txid(raw):
    """The hash of all the bytes: the txid of a transaction with no witness, a name of its own for any other."""
    return hashlib.sha256(hashlib.sha256(raw).digest()).digest()[::-1].hex()


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reply(self, status, body):
        self.send_response(status)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        p = self.path
        try:
            if p == "/blocks/tip/height":
                return self.reply(200, str(TIP).encode())
            if p == "/block-height/0":
                return self.reply(200, GENESIS)
            if p.startswith("/scripthash/") and p.endswith("/utxo"):
                return self.reply(200, b"[]")
            if "/outspend/" in p:
                return self.reply(200, b'{"spent":false}')
            if p.endswith("/status"):
                return self.reply(200, b'{"confirmed":false}')
            for h, bh in HASH.items():
                if p == "/block-height/%d" % h:
                    return self.reply(200, bh.encode())
                if p == "/block/%s/header" % bh:
                    return self.reply(200, data("header_%d.txt" % h))
            self.reply(404, b"not found")
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_POST(self):
        try:
            body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
            if self.path != "/tx":
                return self.reply(404, b"no package endpoint")
            if POST_S:
                time.sleep(POST_S)
            with lock:
                posts.append(txid(bytes.fromhex(body.decode().strip())))
            self.reply(400, b"sendrawtransaction RPC error: bad-txns-inputs-missingorspent")
        except (BrokenPipeError, ConnectionResetError):
            pass


class Quiet(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass


srv = Quiet(("127.0.0.1", 0), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
check = hh_resend.check      # one count of failures for both
procs = []


def start(name, *extra):
    d = os.path.join(WORK, name)
    os.makedirs(d, mode=0o700)
    # a poll far apart: the server is asked for broadcasts and nothing else
    p = Proc(name, [EXE, "--data-dir", d, "--role", "host", "--name", name, "--no-interface", "--chain-url",
                    "http://127.0.0.1:%d" % srv.server_address[1], "--chain-poll-ms", "60000", "--test-engines", "1",
                    "--test-commands", "--listen", "127.0.0.1:0"] + list(extra), LOGS, stdin=True)
    procs.append(p)
    if p.wait_for(r" ready incarnation=") is None or p.wait_for(r"chain-tip told", timeout=30) is None:
        sys.exit("%s does not start" % name)
    time.sleep(2)
    return p


def offer(p, ids, again):
    p.p.stdin.write("".join("chain-broadcast %s%s\n" % (tx(i).hex(), " again" if again else "") for i in ids))
    p.p.stdin.flush()


def sent():
    with lock:
        return list(posts)


def wait_sent(n, timeout):
    end = time.time() + timeout
    while time.time() < end and len(sent()) < n:
        time.sleep(0.05)
    return sent()


def taken_in(p, n, start=0):
    """Until the program has read n more broadcasts from its standard input."""
    end = time.time() + 60
    while time.time() < end and p.count(r"test-chain-broadcast len=", start=start) < n:
        time.sleep(0.05)
    time.sleep(0.5)   # ... and written what it did with the last one
    return p.count(r"test-chain-broadcast len=", start=start) == n


def text(p, start=0):
    with p.cv:
        return "\n".join(p.lines[start:])


def no_trouble(p, what):
    check(p.count(r"fatal why=|restart-from-storage|chain-backlog-full|chain-broadcast-dropped|node-error") == 0,
          "%s: nothing fatal, no restart, nothing dropped" % what)


def held(p):
    m = re.findall(r"chain-(?:busy kind=\d+ held|backlog asked=\d+ left)=(\d+)", text(p))
    return [int(x) for x in m]


def flood():
    p = start("flood")
    tip = list(range(1, TIP_RESENDS + 1))
    ids = {i: txid(tx(i)) for i in range(1, 1000)}
    # 1. two tips
    mk = p.mark()
    offer(p, tip, True)
    check(taken_in(p, len(tip), mk), "1: a tip's %d penalties sent again" % len(tip))
    time.sleep(3)
    mk = p.mark()
    offer(p, tip, True)
    check(taken_in(p, len(tip), mk), "1: the next tip: the same %d again" % len(tip))
    again, new = p.count(r"resend-waits-already id=", start=mk), p.count(r"broadcast-queued id=", start=mk)
    gone = len(sent())
    # Kills ll-test-command
    check(again + new == len(tip) and again >= len(tip) - gone - HELD - 1 and new <= gone + HELD,
          "1: %d still waited and are not kept twice; %d had left and are asked again" % (again, new))
    check(max(held(p)) <= len(tip), "1: at most %d requests waited (%d)" % (len(tip), max(held(p))))
    no_trouble(p, "1")
    # 2. the confirmed breach's 44, at a report: 40 new ones and 4 that wait as resends, the last of the tip
    lead = list(range(901, 901 + ONE_BREACH - 4)) + tip[-4:]
    mk = p.mark()
    before = len(sent())
    offer(p, lead, False)
    check(taken_in(p, len(lead), mk), "2: the confirmed breach's %d sent by its report" % len(lead))
    out = wait_sent(before + len(lead) + 24, 60)
    where = [out.index(ids[i], before) if ids[i] in out[before:] else -1 for i in lead]
    between = where[-1] - where[0] + 1 - len(lead)
    check(-1 not in where and where == sorted(where) and before <= where[0] <= before + HELD + 1 and
          0 <= between <= len(lead) // (SLOTS - 1) + 2,
          "2: they leave next, in the order asked, with %d resends between them (from %d after the report on)"
          % (between, where[0] - before))
    check(p.count(r"chain-broadcast-dropped id=\d+ why=resend-moves-up", start=mk) == 4,
          "2: the four that waited as resends left the last lane")
    rest = [t for t in out[where[-1] + 1:]]
    order = {ids[i]: i for i in tip}
    k = [order.get(t, 0) for t in rest]
    check(len(k) >= 7 and 0 not in k and k == list(range(k[0], k[0] + len(k))),
          "2: then the resends go on where they were, in their order (%s)" % k[:4])
    check(p.count(r"fatal why=|restart-from-storage|chain-backlog-full|node-error|chain-resend-left-out") == 0,
          "2: nothing fatal, no restart, nothing left out")
    p.stop()


def full():
    cap = 40
    p = start("full", "--test-chain-backlog", str(cap))
    with lock:
        del posts[:]
    a, lead = list(range(2001, 2071)), list(range(2201, 2211))
    ids = {i: txid(tx(i)) for i in a + lead}
    mk = p.mark()
    offer(p, a, True)        # a tip's resends: more than the last lane holds
    offer(p, lead, False)    # the confirmed breach's, by its report
    check(taken_in(p, len(a) + len(lead), mk), "3: %d resends and %d of a report, a last lane of %d"
          % (len(a), len(lead), cap))
    left = re.findall(r"chain-resend-left-out id=\d+ txid=([0-9a-f]{64}) held=(\d+)", text(p))
    names = [t for t, _ in left]
    # Kills ll-left-unsaid
    check(len(left) >= len(a) - cap - HELD - 4 and len(set(names)) == len(names) and
          set(names) <= {ids[i] for i in a} and all(h == str(cap) for _, h in left),
          "3: %d left out, each said once by its txid, none of the confirmed breach's" % len(left))
    keep = [i for i in a if ids[i] not in names]
    check(len(names) > 0 and keep == a[:len(keep)], "3: the first %d of the tip's are kept, the last ones left out"
          % len(keep))
    no_trouble(p, "3: full")
    out = wait_sent(len(a) + len(lead) - len(names), 60)
    at = [out.index(ids[i]) if ids[i] in out else -1 for i in lead]
    check(-1 not in at and at == sorted(at) and max(at) <= len(lead) + HELD + 2,
          "3: the confirmed breach's %d are the first sent (the last of them at %d)" % (len(lead), max(at)))
    # the next tips: what was left out is offered again and is taken, until every one has been sent
    missing = [i for i in a if ids[i] in names]
    for _ in range(4):
        if not missing:
            break
        n = len(sent())
        offer(p, missing, True)
        wait_sent(n + min(len(missing), cap), 60)
        time.sleep(1)
        got = set(sent())
        missing = [i for i in missing if ids[i] not in got]
    check(not missing and {ids[i] for i in a + lead} == set(sent()),
          "3: offered again at the next tips, every penalty was sent (%d missing)" % len(missing))
    no_trouble(p, "3: the next tips")
    p.stop()


def restart():
    p = start("restart", "--test-chain-backlog", "40")
    with lock:
        del posts[:]
    offer(p, range(5001, 5006), True)
    wait_sent(1, 20)
    offer(p, range(5101, 5181), False)
    r = p.index_of(r"restart-from-storage", timeout=60)
    check(r is not None and p.count(r"fatal why=chain-backlog-full") == 1,
          "4: more broadcasts that are not sent again than fit: fatal, none left out")
    check(p.wait_for(r" ready incarnation=", start=r or 0, timeout=60) is not None and
          p.count(r"chain-resend-left-out") == 0, "4: one restart from storage")
    time.sleep(8)     # what was asked before the restart has been read and sent
    again = list(range(5201, 5206))
    offer(p, again, True)
    end = time.time() + 40
    while time.time() < end and not {txid(tx(i)) for i in again} <= set(sent()):
        time.sleep(0.1)
    check({txid(tx(i)) for i in again} <= set(sent()), "4: penalties sent again after the restart leave")
    p.stop()


class Watched(hh_resend.World):
    """The member on the stub's chain in place of --no-chain."""
    chain = False

    def member(self, name, path):
        if not self.chain:
            return hh_resend.World.member(self, name, path)
        p = Proc(name, [self.tst, "--data-dir", path, "--role", "member", "--name", "memberhh22", "--chain-url",
                        "http://127.0.0.1:%d" % srv.server_address[1], "--chain-poll-ms", "60000", "--no-interface",
                        "--test-commands", "--reconnect-ms", "100", "--connect",
                        "%s@127.0.0.1:%s" % (self.hkey, self.port)] + self.pw, self.logs, stdin=True)
        self.procs.append(p)
        return p


def whole():
    w = Watched(EXE, WORK, LOGS, procs)
    if not check(hh_resend.setup(w), "5: a member with %d revoked host commitments" % len(hh_resend.RATES)):
        return
    w.chain = True
    p = w.start("whole", w.folder)
    if p is None or not check(p.wait_for(r"chain-tip told", timeout=30) is not None, "5: ... on the stub's chain"):
        return
    time.sleep(2)

    def rungs(mark):
        """The penalties the node asked for since mark, in order."""
        return [txid(bytes.fromhex(h)) for h in re.findall(r"test-broadcast-raw len=\d+ hex=(\w+)", text(p, mark))]

    four, mark = [], p.mark()
    for n in range(hh_resend.PLACES):
        w.funding_spent(p, C.internal(w.revoked[n]), 0)
        four += rungs(mark)
        mark = p.mark()
    end = time.time() + 40
    while time.time() < end and not set(four) <= set(sent()):
        time.sleep(0.1)
    check(len(four) == 16 and set(four) <= set(sent()), "5: four unconfirmed, their %d penalties sent" % len(four))
    global POST_S
    POST_S = 0.2      # from here on the server is slow: the four's resends wait when the fifth is reported
    w.tips(p, [TIP + 1])
    before, mark = len(sent()), p.mark()
    w.funding_spent(p, C.internal(w.revoked[hh_resend.PLACES]), 1)
    fifth = rungs(mark)
    out = wait_sent(before + 16, 60)[before:]
    at = [out.index(t) if t in out else -1 for t in fifth]
    # the node marks the tip's sixteen, the executor hands the mark on, and the fifth's are not behind them
    check(len(fifth) == 4 and -1 not in at and at == sorted(at) and max(at) <= 4 + HELD + 1,
          "5: the fifth confirmed while they wait again: its 4 penalties leave next (at %s)" % at)
    check(p.count(r"chain-busy kind=3 held=1[0-5]", start=mark - 40) > 0, "5: the tip's resends waited in the last lane")
    rest = [t for t in out if t in four]
    check(len(rest) >= 8 and len(set(rest)) == len(rest), "5: then the others' go on (%d)" % len(rest))
    check(p.count(r"node-error|fatal why=") == 0, "5: no node error")
    p.stop()


def measure(waiting, first, gap, marked):
    global POST_S
    POST_S = 0.05
    p = start("measure")
    offer(p, range(1, waiting + 1), marked)
    time.sleep(gap)
    t0, n = time.time(), len(sent())
    offer(p, range(2001, 2001 + first), False)
    want = {txid(tx(i)) for i in range(2001, 2001 + first)}
    while not want <= set(sent()) and time.time() - t0 < 900:
        time.sleep(0.1)
    dt = time.time() - t0
    print("waiting=%d first=%d marked=%s: the last of them sent %.1f s after the report, %d requests after it; fatal=%d; "
          "at one request in 2 s: %.1f min" % (waiting, first, marked, dt, len(sent()) - n, p.count(r"fatal why="),
                                              (len(sent()) - n) * 2 / 60.0))
    p.stop()


if len(sys.argv) > 3:
    measure(int(sys.argv[4]), int(sys.argv[5]), float(sys.argv[6]), "--unmarked" not in sys.argv)
    sys.exit(0)
try:
    flood()
    full()
    restart()
    whole()
finally:
    kill_all(procs)
    srv.shutdown()
sys.exit(check.result("program_chain_backlog", LOGS))
