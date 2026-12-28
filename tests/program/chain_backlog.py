#!/usr/bin/env python3
"""program_chain_backlog: the chain backlog under a flood of penalties (program/pchain.h, THE BACKLOG RULE;
spec/channel.md 10.3b rule 9; review e of #427, Medium 1; review f, finding 1).

One gazpacho-test process with a chain worker against a local Esplora stub (the recorded signet headers 329437
to 329439) that refuses every broadcast. The test command "chain-broadcast TX-HEX ORDER" gives the chain adapter
what the node's BROADCAST action of that order would. The worker holds 16 broadcasts and asks the server at a
fixed pace, so the rest wait in the backlog; of the penalties sent again it is given one at a time. What the server is sent, and in which order, is asserted exactly.

  1. (review e's probe) a tip's 880 penalties, a gap, the same 880 again: on the head reviewed the second tip
     overflowed the backlog of 1,024: fatal, a restart, 1,024 held broadcasts dropped. Now: no fatal, no restart,
     nothing dropped, and nothing that waits is kept twice.
  2. (review f's finding) a confirmed breach's 44 while those 836 or more wait: they leave next, in the order
     asked, behind only the one the worker already holds; offered again meanwhile they keep their places. A
     penalty that waits with a later order moves up when it is asked with an earlier one.
  3. a full backlog (--test-chain-backlog 40): a penalty that finds no room is left out and said, never fatal;
     a confirmed breach's takes the place of the last of the latest order; every one left out is said by its
     txid, is taken when it is offered again (the next tip), and in the end every penalty has been sent.
  4. two packages of one parent, on a server with no package endpoint, their parents waiting as two broadcasts:
     neither is taken for the other or for a penalty of the same bytes, so each package has both its results.
  5. what is no penalty is never left out: more than fit is one fatal error and one restart, as before this rule;
     the penalties sent again go on after it.
  6. the whole path (tests/hostile/hh_resend.py's member with five revoked commitments): four named unconfirmed,
     a tip, then the fifth CONFIRMED while the four's penalties wait: the server gets the fifth's next.

usage: chain_backlog.py GAZPACHO_TEST WORKDIR [measure WAITING FIRST GAP_S]
measure prints how long FIRST broadcasts take behind WAITING others and asserts nothing; with a last argument
--no-orders the orders are left out (a program from before them)."""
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
HELD = 1                   # the penalties sent again that the worker holds itself (THE BACKLOG RULE)
TIP_RESENDS = 880          # GZ_NODE_MAX_RESENDS
ONE_BREACH = 44            # GZ_CH_MAX_PENALTY
FIRST, REPORTED, AGAIN, LAST = 0, 1, 2, 3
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


def offer(p, ids, order, orders=True):
    p.p.stdin.write("".join("chain-broadcast %s%s\n" % (tx(i).hex(), " %d" % order if orders else "") for i in ids))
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
    offer(p, tip, AGAIN)
    check(taken_in(p, len(tip), mk), "1: a tip's %d penalties asked" % len(tip))
    time.sleep(3)
    mk = p.mark()
    offer(p, tip, AGAIN)
    check(taken_in(p, len(tip), mk), "1: the next tip: the same %d asked again" % len(tip))
    again, new = p.count(r"broadcast-held id=\d+ order=2", start=mk), p.count(r"broadcast-queued id=", start=mk)
    gone = len(sent())
    check(again + new == len(tip) and again >= len(tip) - gone - HELD - 1 and new <= gone + HELD,
          "1: %d still waited and are not kept twice; %d had left and are asked again" % (again, new))
    check(max(held(p)) <= len(tip), "1: at most %d requests waited (%d)" % (len(tip), max(held(p))))
    # Kills backlog-twice and backlog-full-fatal
    no_trouble(p, "1")
    # 2. the confirmed breach's 44: 40 new ones and 4 that wait already, the last of the tip
    lead = list(range(901, 901 + ONE_BREACH - 4)) + tip[-4:]
    mk = p.mark()
    before = len(sent())
    offer(p, lead, FIRST)
    offer(p, lead, FIRST)            # ... reported again: no place lost, none kept twice
    offer(p, lead[:20], REPORTED)    # ... and with a later order: it moves nothing back
    check(taken_in(p, 2 * len(lead) + 20, mk), "2: the confirmed breach's %d asked, twice" % len(lead))
    out = wait_sent(before + HELD + len(lead) + 24, 60)
    where = [out.index(ids[i], before) if ids[i] in out[before:] else -1 for i in lead]
    # Kills backlog-fifo, backlog-lifo, backlog-no-move-up, backlog-move-back, backlog-many-again and backlog-order-lost
    check(where == list(range(where[0], where[0] + len(lead))) and before <= where[0] <= before + HELD + 1,
          "2: they leave next, one after another in the order asked, behind the %d the worker held (from "
          "%d after the report on)" % (HELD, where[0] - before))
    rest = out[where[-1] + 1:]
    order = {ids[i]: i for i in tip}
    k = [order.get(t, 0) for t in rest]
    # Kills backlog-again-stuck
    check(len(k) >= 7 and 0 not in k and k == list(range(k[0], k[0] + len(k))),
          "2: then the recorded ones go on where they were, in their order (%s)" % k[:4])
    no_trouble(p, "2")
    check(p.count(r"chain-backlog-left-out") == 0, "2: nothing left out")
    p.stop()


def full():
    cap = 40
    p = start("full", "--test-chain-backlog", str(cap))
    with lock:
        del posts[:]
    a, b, lead = list(range(2001, 2071)), list(range(2101, 2106)), list(range(2201, 2211))
    ids = {i: txid(tx(i)) for i in a + b + lead}
    mk = p.mark()
    offer(p, b, LAST)       # a commitment neither recorded nor confirmed; then the recorded: more than fit
    offer(p, a, AGAIN)
    offer(p, lead, FIRST)   # the confirmed breach's, last of all
    check(taken_in(p, len(a) + len(b) + len(lead), mk), "3: %d penalties asked, a backlog of %d"
          % (len(a) + len(b) + len(lead), cap))
    left = re.findall(r"chain-backlog-left-out id=\d+ txid=([0-9a-f]{64}) order=(\d)", text(p))
    names = [t for t, _ in left]
    # Kills backlog-full-none-gives and backlog-left-unsaid
    later = [t for t, o in left if o == "3"]
    check(len(left) >= len(a) + len(b) + len(lead) - cap - HELD - 4 and len(set(names)) == len(names) and
          len(later) >= len(b) - HELD - 1 and set(later) <= {ids[i] for i in b} and names[:len(later)] == later and
          set(names[len(later):]) <= {ids[i] for i in a},
          "3: %d left out, each said once by its txid: first the %d of the latest order that waited, then recorded "
          "ones, none of the confirmed breach's" % (len(left), len(later)))
    check(max(held(p)) == cap, "3: the backlog was full and never over (%d)" % max(held(p)))
    no_trouble(p, "3: full")
    # Kills backlog-full-same-gives
    # those that left first are the last of the tip, and the confirmed breach's leave before every waiting one
    keep = [i for i in a if ids[i] not in names]
    check(len(names) > len(later) and keep == a[:len(keep)], "3: the first %d of the tip's are kept, the last ones left out" % len(keep))
    out = wait_sent(len(a) + len(b) + len(lead) - len(names), 60)
    at = [out.index(ids[i]) if ids[i] in out else -1 for i in lead]
    check(at == list(range(at[0], at[0] + len(lead))) and 0 <= at[0] <= HELD + 1,
          "3: the confirmed breach's %d leave together, first of all that waited (from %d on)" % (len(lead), at[0]))
    # the next tips: what was left out is offered again and is taken, until every one has been sent
    missing = [i for i in a + b if ids[i] in names]
    for _ in range(4):
        if not missing:
            break
        n = len(sent())
        offer(p, missing, AGAIN)
        wait_sent(n + min(len(missing), cap), 60)
        time.sleep(1)
        got = set(sent())
        missing = [i for i in missing if ids[i] not in got]
    check(not missing and {ids[i] for i in a + b + lead} == set(sent()),
          "3: offered again at the next tips, every penalty was sent (%d missing)" % len(missing))
    no_trouble(p, "3: the next tips")
    # a later order gives way to an earlier one, the last first: LAST before AGAIN, AGAIN before FIRST
    mk = p.mark()
    a, b = list(range(3001, 3021)), list(range(3101, 3201))
    offer(p, b, LAST)
    offer(p, a, AGAIN)
    check(taken_in(p, len(a) + len(b), mk), "3: a full backlog of the last order, then %d recorded ones" % len(a))
    left = re.findall(r"chain-backlog-left-out id=\d+ txid=([0-9a-f]{64}) order=(\d)", text(p, mk))
    mine = {txid(tx(i)) for i in a}
    check(left and all(o == "3" and t not in mine for t, o in left),
          "3: only the last order's were left out (%d), none of the recorded" % len(left))
    n = len(sent())
    out = wait_sent(n + HELD + len(a), 60)
    check(mine <= set(out), "3: the %d recorded ones were sent" % len(a))
    no_trouble(p, "3: the orders")
    p.stop()


def packages():
    p = start("packages")
    with lock:
        del posts[:]
    first = list(range(4001, 4031))
    parent, kids = tx(4100), [tx(4101), tx(4102)]
    offer(p, first, FIRST)     # the worker is full: whatever follows waits
    for k in kids:
        p.send("chain-package %s %d" % ((parent + k).hex(), len(parent)))
    offer(p, range(4031, 4061), FIRST)
    check(p.wait_for(r"package-fallback id=", timeout=60) is not None and
          p.wait_for(r"package-fallback id=.*", start=p.find(r"package-fallback id=")[0] + 1, timeout=60) is not None,
          "4: both packages go as two broadcasts each, the parents waiting")
    offer(p, [4100], FIRST)    # the same bytes as the parents that wait, asked by nobody who follows them
    out = wait_sent(60 + 3, 90)
    time.sleep(2)
    # Kills backlog-followed-new and backlog-followed-held
    check(len(out) == 63 and out.count(txid(parent)) == 3,
          "4: the parent sent for each package and for itself (%d times)" % out.count(txid(parent)))
    told = [p.count(r"chain-broadcast-result txid=%s " % txid(k)) for k in kids]
    check(told == [1, 1] and p.count(r"package-child-not-sent id=") == 2,
          "4: each package's child has its result (%s)" % told)
    no_trouble(p, "4")
    p.stop()


def restart():
    p = start("restart", "--test-chain-backlog", "40")
    with lock:
        del posts[:]
    offer(p, range(5001, 5006), AGAIN)
    wait_sent(1, 20)
    offer(p, range(5101, 5181), FIRST)
    r = p.index_of(r"restart-from-storage", timeout=60)
    # Kills backlog-full-never-fatal
    check(r is not None and p.count(r"fatal why=chain-backlog-full") == 1,
          "5: more requests that are no penalties than fit: fatal, none left out")
    check(p.wait_for(r" ready incarnation=", start=r or 0, timeout=60) is not None and
          p.count(r"chain-backlog-left-out id=\d+ txid=\w+ order=0") == 0, "5: one restart from storage")
    time.sleep(8)     # what was asked before the restart has been read and sent
    again = list(range(5201, 5206))
    offer(p, again, AGAIN)
    end = time.time() + 40
    while time.time() < end and not {txid(tx(i)) for i in again} <= set(sent()):
        time.sleep(0.1)
    # Kills backlog-restart-stuck
    check({txid(tx(i)) for i in again} <= set(sent()), "5: penalties sent again after the restart leave")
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
    if not check(hh_resend.setup(w), "6: a member with %d revoked host commitments" % len(hh_resend.RATES)):
        return
    w.chain = True
    p = w.start("whole", w.folder)
    if p is None or not check(p.wait_for(r"chain-tip told", timeout=30) is not None, "6: ... on the stub's chain"):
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
    check(len(four) == 16 and set(four) <= set(sent()), "6: four unconfirmed, their %d penalties sent" % len(four))
    w.tips(p, [TIP + 1])
    before, mark = len(sent()), p.mark()
    w.funding_spent(p, C.internal(w.revoked[hh_resend.PLACES]), 1)
    fifth = rungs(mark)
    out = wait_sent(before + 16, 40)[before:]
    at = [out.index(t) if t in out else -1 for t in fifth]
    # Kills backlog-action-order
    check(len(fifth) == 4 and at == list(range(at[0], at[0] + 4)) and 0 <= at[0] <= HELD + 1,
          "6: the fifth confirmed while they wait again: its 4 penalties leave next (from %s on)" % at[:1])
    rest = [t for t in out if t in four]
    check(len(rest) >= 11 and len(set(rest)) == len(rest), "6: then the others' go on (%d)" % len(rest))
    check(p.count(r"node-error|fatal why=") == 0, "6: no node error")
    p.stop()


def measure(waiting, first, gap, orders):
    p = start("measure")
    offer(p, range(1, waiting + 1), AGAIN, orders)
    time.sleep(gap)
    t0, n = time.time(), len(sent())
    offer(p, range(2001, 2001 + first), FIRST, orders)
    want = {txid(tx(i)) for i in range(2001, 2001 + first)}
    while not want <= set(sent()) and time.time() - t0 < 900:
        time.sleep(0.1)
    dt = time.time() - t0
    print("waiting=%d first=%d: the last of them sent %.1f s after the report, %d requests after it; fatal=%d; at one "
          "request in 2 s: %.1f min" % (waiting, first, dt, len(sent()) - n, p.count(r"fatal why="),
                                        (len(sent()) - n) * 2 / 60.0))
    p.stop()


if len(sys.argv) > 3:
    measure(int(sys.argv[4]), int(sys.argv[5]), float(sys.argv[6]), "--no-orders" not in sys.argv)
    sys.exit(0)
try:
    flood()
    full()
    packages()
    restart()
    whole()
finally:
    kill_all(procs)
    srv.shutdown()
sys.exit(check.result("program_chain_backlog", LOGS))
