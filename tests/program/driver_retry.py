#!/usr/bin/env python3
"""program_driver_retry: the signet driver (tools/signet-milestones.py) survives a
chain server going away (D-signetrun-18, D-signetrun-19).

    python3 -I driver_retry.py unit WORK_DIR
    python3 -I driver_retry.py regtest PATH_TO_GAZPACHO_TEST WORK_DIR GZ_CHAIN_TEST [BITCOIN_BIN_DIR]

unit (no chain, no program):
  - --server URL=OPERATOR: accepted and refused lists; which servers a program and
    the ledger are given when some do not answer (two configured: both, as
    before; more: those that answer, two operators with a public one);
  - a program whose start is refused ("no chain source could be checked", the
    program's own rule, unchanged) is started again with a growing pause; any
    other exit is not retried;
  - the lobby open answered 409 coins_unknown is sent again once the wallet
    lists its coin, and opens the lobby; funds_short is final;
  - --start-gap-s: two drivers of one run area start one at a time, the second
    at least the gap after the first ended.
regtest (exits 77 without bitcoind): S1 at host + 3 through three faults:
  - both servers' look-alikes: alpha drops every connection just after the
    driver saw both answer and before the host's own check (a server that
    disappears mid-begin): the host starts waiting, with no tip on beta's word
    alone (local-api.md 20.3.1), and opens no lobby until both gave a tip;
  - every server drops connections for 100 s just after the host started: its
    wallet cannot list its coin, the lobby open answers coins_unknown, and is
    sent again until it opens;
  - beta holds every request of the final ledger unanswered for 20 s: each
    request is cut off at --ledger-timeout-s 3 and asked again of beta, and the
    ledger still needs both servers.
  - alpha's tip held 4 blocks behind for 8 s from m2's start (F8, signet run
    3: two blocks a minute apart): m2's start is refused "cannot read the
    chain tip: servers-disagree" and started again.
  The run must pass with the coin asked for and paid once (one coin at the
  host's address, from the chain), and S1's amounts to the satoshi: 100,000 =
  16 + 17,173 change + 82,811; the two root-output spends return 82,528.
  Then a second S1 whose alpha stays behind from m2's start on: the driver
  gives up after its patience (NetworkDown) and stops the host and m1 it had
  started; nothing of that run is left running, no member joined. And a
  third S1 stopped by SIGTERM while its lobby is live: the same cleanup, the
  stop recorded in results.json, state.json whole (rev272 M1).
"""
import importlib.util
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from gzp_harness import Checks  # noqa: E402

check = Checks()
DRIVER = os.path.join(HERE, "..", "..", "tools", "signet-milestones.py")


def driver():
    spec = importlib.util.spec_from_file_location("signet_milestones_retry", DRIVER)
    d = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(d)
    return d


class Rec:
    """The driver's Record, in memory."""

    def __init__(self):
        self.state, self.lines, self.points = {"steps": {}, "values": {}}, [], []

    def log(self, who, what, tip=None):
        self.lines.append(what)

    def save(self):
        pass

    def point(self, name):
        self.points.append(name)

    def get(self, k, d=None):
        return self.state["values"].get(k, d)


class FakeChain:
    name, patience_s, backoff_s, servers = "fake", 60, (0.2, 0.4, 0.8), (("http://127.0.0.1:1", "alpha"),)

    def __init__(self, rec):
        self.rec, self.ups = rec, 0

    def servers_up(self, why):
        self.ups += 1
        return self.servers

    def program_args(self):
        return []


MEMPOOL = "https://mempool.space/signet/api"
STREAM = "https://blockstream.info/signet/api"
OWN = "http://127.0.0.1:3002"


THIS = "this-machine"
EXTRA = "https://signet.example.org/api"


def server_checks(d):
    ok = d.parse_servers([OWN, MEMPOOL + "=mempool.space", STREAM + "/"])
    check(ok == ((OWN, THIS), (MEMPOOL, "mempool.space"), (STREAM, "blockstream.info")),
          "--server: our own server first (this-machine, derived), then the two public ones, in order (%s)" % (ok,))
    b = d.SignetBackend("/nonexistent", Rec(), "", None, 120, 60, own=OWN)
    check(b.servers == ok, "--own-esplora gives the same list as --server with our server first (%s)" % (b.servers,))
    secret = "s3cr3tpw"
    for what, specs, words in (
            # revdr H1: our own server never counts as one of the two operators
            ("our own server and one public server (one independent operator)", [OWN, MEMPOOL], "two public operators"),
            ("our own server alone", [OWN, "http://localhost:3004"], "two public operators"),
            ("one public operator twice", [MEMPOOL, MEMPOOL + "/x"], "two public operators"),
            # revdr M1: no user or password, never echoed
            ("a password in a public URL", ["https://u:%s@mempool.space/signet/api" % secret, STREAM], "no user or password"),
            ("a password in our own server's URL", ["http://u:%s@127.0.0.1:3002" % secret, MEMPOOL, STREAM],
             "no user or password"),
            ("a user alone", ["https://u@mempool.space/signet/api", STREAM], "no user or password"),
            ("our own server without a port", ["http://127.0.0.1", MEMPOOL, STREAM], "this machine"),
            # revdr M2: the operator is the host's, never a typed name
            ("two names of one operator under two typed names",
             ["https://blockstream.info/signet/api=a", "https://www.blockstream.info/signet/api=b"], "not a"),
            ("two hosts of one operator, no names", [STREAM, "https://www.blockstream.info/signet/api"],
             "two public operators"),
            ("our own server named as a public operator", [OWN + "=mempool.space", MEMPOOL, STREAM], "not mempool.space"),
            ("a public server named this-machine", [MEMPOOL + "=" + THIS, STREAM], "not this-machine"),
            ("plain http off this machine", ["http://mempool.space/signet/api", STREAM], "https"),
            ("a query", [MEMPOOL + "?x=1", STREAM], ""),
            ("a server twice", [MEMPOOL, MEMPOOL + "/", STREAM], "twice")):
        try:
            d.parse_servers(specs)
            why = None
        except ValueError as e:
            why = str(e)
        check(why is not None and words in why and secret not in why,
              "--server refused: %s (%s)" % (what, why))
    r = subprocess.run([sys.executable, "-I", DRIVER, "--chain", "signet", "--standing-approval", "--milestone", "s1",
                        "--program", "/nonexistent", "--chain-tool", "/nonexistent/gz-chain", "--out", "/nonexistent/x",
                        "--server", "https://u:%s@mempool.space/signet/api" % secret, "--server", STREAM],
                       capture_output=True, text=True, timeout=60)
    check(r.returncode == 2 and secret not in r.stdout + r.stderr and "***@mempool.space" in r.stderr,
          "the driver refuses a password in --server before anything is written, and never prints it (%s)"
          % r.stderr.strip()[-120:])
    check(d.operator_of("https://www.blockstream.info/x") == "blockstream.info" and d.operator_of("http://[::1]:1") == THIS
          and d.operator_of("https://192.0.2.7/api") == "192.0.2.7",
          "operators as the programs derive them: the last two labels, this-machine, an address its own")
    two = list(d.SIGNET_SERVERS)
    check(d.enough_servers(two, two) == two and d.enough_servers(two, two[1:]) is None,
          "two servers configured: a program is given both, and waits while one does not answer (as before)")
    three = list(ok)
    check(d.enough_servers(three, three[::-1]) == three, "three configured, all answer: all three, in the configured order")
    check(d.enough_servers(three, [three[0], three[2]]) is None,
          "mempool.space silent: our own server and blockstream.info is ONE independent operator: nothing is given, "
          "the driver waits (revdr H1)")
    check(d.enough_servers(three, three[1:]) == three[1:], "our own server silent: the two public ones")
    four = list(d.parse_servers([OWN, MEMPOOL, STREAM, EXTRA]))
    check(d.enough_servers(four, [four[0], four[2], four[3]]) == [four[0], four[2], four[3]],
          "four configured, mempool.space silent: ours and the other two public operators")
    sb = d.SignetBackend("/nonexistent", Rec(), "", None, 120, 60, servers=four[1:], own=OWN)
    sb.current = (four[0], four[2], four[3])
    a = sb.program_args()
    check(a.count("--chain-url") == 3 and a[a.index("--chain-url") + 1] == OWN and MEMPOOL not in a
          and sb.tool_args()[2:4] == ["--server", OWN] and sb.tool_args()[5] == THIS
          and a.count("--chain-operator") == 3 and "blockstream.info" in a and "example.org" in a,
          "a program and gz-chain are given the servers chosen at the start, our own first, each operator "
          "derived from its host (%s)" % a)


def ledger_checks(d, work):
    """revdr H1: a ledger with only our own server and one public server is one operator: it never runs."""
    os.makedirs(work, exist_ok=True)
    rec = Rec()
    b = d.SignetBackend(work, rec, "", None, 120, 0, own=OWN)
    silent = MEMPOOL

    def ask(src, path, data=None):
        if src == silent:
            raise d.Unreachable("dropped")
        return 200, "1000"
    b._ask = ask
    b.backoff_s = (0.1,)
    ran = []
    real = d.subprocess.run
    d.subprocess.run = lambda *a, **k: ran.append(a) or real([sys.executable, "-c", "pass"], capture_output=True, text=True)

    class A:
        ledger_timeout_s, ledger_retries = 3, 0

    class Ctx:
        pass
    ctx = Ctx()
    ctx.rec, ctx.chain, ctx.out, ctx.args = rec, b, work, A()
    try:
        try:
            d.ledger(ctx, ["--no-tree"], "own-plus-one")
            down = None
        except d.NetworkDown as e:
            down = str(e)
        check(down is not None and "mempool.space" in down and not ran,
              "the ledger with only our own server and blockstream.info answering: refused as one operator, "
              "chain-ledger never run (%s)" % down)
        silent = "none"
        b.current = None
        rc, out = d.ledger(ctx, ["--no-tree"], "all-three")
        args = ran[0][0] if ran else []
        check(len(ran) == 1 and [args[i + 1] for i, x in enumerate(args) if x == "--server"] == [OWN, MEMPOOL, STREAM],
              "every server answering: the ledger runs on all three, ours first (%s)" % args[3:9])
    finally:
        d.subprocess.run = real


def fake_program(work, script):
    os.makedirs(work, exist_ok=True)
    path = os.path.join(work, "fake-program-%d.py" % (abs(hash(script)) % 100000))
    with open(path, "w") as f:
        f.write(script)
    return path


REFUSING = r'''
import os, sys, time
count = os.path.join(os.path.dirname(os.path.abspath(__file__)), "starts")
n = len(open(count).read().splitlines()) + 1 if os.path.exists(count) else 1
open(count, "a").write("start\n")
if n <= int(os.environ.get("REFUSE", "0")):
    sys.stderr.write(os.environ.get("REFUSE_LINE", "gazpacho: no chain source could be checked: none "
                                    "answered with its block 0 (and a key confirmed)") + "\n")
    sys.exit(5)
if os.environ.get("OTHER"):
    sys.stderr.write("gazpacho: the chain server http://127.0.0.1:1 is on mainnet, not signet: refused\n")
    sys.exit(4)
print("ready incarnation=1", flush=True)
for line in sys.stdin:
    pass
'''


class FakeWorld:
    """The driver's World over a fake program (a Python script): only the start is real."""

    @staticmethod
    def make(d, work, chain, script):
        exe = fake_program(work, script)

        class W(d.World):
            def args(self, who, role):
                return [sys.executable, "-I", exe, who]
        w = W(exe, os.path.join(work, "private"), chain, port=1)
        return w


def start_checks(d, work):
    os.makedirs(work, exist_ok=True)
    rec = Rec()
    chain = FakeChain(rec)
    w = FakeWorld.make(d, work, chain, REFUSING)
    os.environ["REFUSE"] = "2"
    try:
        p = w._start("host", "host", ())
        ready = p.wait_for(r"ready incarnation=", timeout=10) is not None
        refusals = rec.get("start_refusals", [])
        with open(os.path.join(work, "starts")) as f:
            starts = len(f.read().splitlines())
        check(ready and starts == 3 and len(refusals) == 2 and [r["try"] for r in refusals] == [1, 2]
              and all("no chain source could be checked" in r["why"] for r in refusals)
              and rec.points == ["program-start-host"] * 3 and chain.ups == 3 and w.procs == [p],
              "a refused program start: started again twice, each after the servers were asked again; the third "
              "start runs, and only it is kept (%d starts, refusals %s)" % (starts, [r["try"] for r in refusals]))
        p.stop()
    finally:
        os.environ.pop("REFUSE", None)
    os.remove(os.path.join(work, "starts"))
    rec2 = Rec()
    w2 = FakeWorld.make(d, work, FakeChain(rec2), REFUSING)
    os.environ["OTHER"] = "1"
    try:
        p = w2._start("host", "host", ())
        with open(os.path.join(work, "starts")) as f:
            starts = len(f.read().splitlines())
        check(starts == 1 and not rec2.get("start_refusals") and p.wait_for("ready", timeout=1) is None,
              "a server on another network is not retried: started once, the refusal left to the caller's checks")
    finally:
        os.environ.pop("OTHER", None)
    os.remove(os.path.join(work, "starts"))
    rec3 = Rec()
    ch3 = FakeChain(rec3)
    ch3.patience_s = 0
    w3 = FakeWorld.make(d, work, ch3, REFUSING)
    os.environ["REFUSE"] = "99"
    try:
        try:
            w3._start("m1", "member", ())
            down = None
        except d.NetworkDown as e:
            down = str(e)
        check(down is not None and "m1's start was refused" in down and not w3.procs,
              "refused past the patience: NetworkDown (resumable), nothing left running (%s)" % down)
    finally:
        os.environ.pop("REFUSE", None)
    tip_refusal_checks(d, work)
    give_up_checks(d, work)


def tip_refusal_checks(d, work):
    """F8 (signet run 3): a start refused because the servers' first tip read disagreed (blocks a minute
    apart) is started again like a server that did not answer; a tip read that failed for a lasting reason
    is not."""
    for verdict in ("servers-disagree", "no-quorum", "server-lagging", "unreachable"):
        clear_starts(work)
        rec = Rec()
        chain = FakeChain(rec)
        w = FakeWorld.make(d, work, chain, REFUSING)
        os.environ.update(REFUSE="2", REFUSE_LINE="gazpacho: cannot read the chain tip: %s" % verdict)
        try:
            p = w._start("m2", "member", ())
            ready = p.wait_for(r"ready incarnation=", timeout=10) is not None
            refusals = rec.get("start_refusals", [])
            with open(os.path.join(work, "starts")) as f:
                starts = len(f.read().splitlines())
            check(ready and starts == 3 and [r["try"] for r in refusals] == [1, 2]
                  and all(r["who"] == "m2" and verdict in r["why"] for r in refusals) and w.procs == [p]
                  and chain.ups == 3,
                  "m2's start refused twice (cannot read the chain tip: %s): started again after the servers were "
                  "asked again, the third start runs (%d starts)" % (verdict, starts))
            p.stop()
        finally:
            os.environ.pop("REFUSE", None)
            os.environ.pop("REFUSE_LINE", None)
    for verdict in ("malformed", "wrong-network", "bad-proof"):
        clear_starts(work)
        rec = Rec()
        w = FakeWorld.make(d, work, FakeChain(rec), REFUSING)
        os.environ.update(REFUSE="1", REFUSE_LINE="gazpacho: cannot read the chain tip: %s" % verdict)
        try:
            p = w._start("m2", "member", ())
            with open(os.path.join(work, "starts")) as f:
                starts = len(f.read().splitlines())
            check(starts == 1 and not rec.get("start_refusals") and p.exit_code(10) == 5,
                  "a tip read refused for %s is not retried: started once, left to the caller's checks" % verdict)
        finally:
            os.environ.pop("REFUSE", None)
            os.environ.pop("REFUSE_LINE", None)
    clear_starts(work)


def clear_starts(work):
    try:
        os.remove(os.path.join(work, "starts"))
    except FileNotFoundError:
        pass


def give_up_checks(d, work):
    """On giving up (a member refused past the patience), the driver stops every program it started:
    the host already running is not left behind (F8 left the host and three members running)."""
    del d.STARTED[:]
    rec = Rec()
    ch = FakeChain(rec)
    ch.patience_s = 1
    w = FakeWorld.make(d, work, ch, REFUSING)
    h = w._start("host", "host", ())          # the first start runs (REFUSE not set)
    m1 = w._start("m1", "member", ())
    os.environ.update(REFUSE="99", REFUSE_LINE="gazpacho: cannot read the chain tip: servers-disagree")
    try:
        try:
            w._start("m2", "member", ())
            down = None
        except d.NetworkDown as e:
            down = str(e)
    finally:
        os.environ.pop("REFUSE", None)
        os.environ.pop("REFUSE_LINE", None)
    running = h.p.poll() is None and m1.p.poll() is None
    n = d.stop_started(rec)
    check(down is not None and "servers-disagree" in down and running and n == 2
          and h.p.poll() is not None and m1.p.poll() is not None and not d.STARTED
          and any("stopped the 2 programs it started" in x and "host-" in x and "m1-" in x for x in rec.lines),
          "m2 refused past the patience: NetworkDown; the host and m1, still running, are stopped and named "
          "(%s; stopped %d)" % (down, n))
    check(d.stop_started(rec) == 0, "stopping again finds nothing left")
    clear_starts(work)


OPENER = r'''
import sys, os
mode = os.environ.get("OPEN_MODE", "unknown")
n = 0
print("ready incarnation=1", flush=True)
for line in sys.stdin:
    n += 1
    if mode == "short":
        print("host command-result id=p-%d status=409 error=funds_short" % n, flush=True)
    elif n <= 2:
        print("host command-result id=p-%d status=409 error=coins_unknown" % n, flush=True)
        print("host wallet-coins count=1 total_sat=100000 lookups-failed=0", flush=True)
    else:
        print("host slot-opened scope=%s serial=1 role=host index=0 set_aside=0" % os.environ["TAG"], flush=True)
'''


def open_checks(d, work):
    class T:
        tag, outer, current = "abcd1234", b"", b""

    for mode in ("unknown", "short"):
        rec = Rec()
        chain = FakeChain(rec)
        w = FakeWorld.make(d, work, chain, OPENER)
        os.environ.update(OPEN_MODE=mode, TAG=T.tag)
        sent = []
        w.open = lambda h, t: (sent.append(t.tag), h.send("OPEN"))

        class Ctx:
            pass
        ctx = Ctx()
        ctx.rec, ctx.chain = rec, chain
        try:
            h = w._start("host", "host", ())
            t0 = time.time()
            opened = d.open_lobby(ctx, w, h, T, r"wallet-coins count=1 total_sat=100000")
            took = time.time() - t0
            if mode == "unknown":
                check(opened and len(sent) == 3 and rec.get("open_refusals") == 2 and took < 30,
                      "the lobby open answered coins_unknown twice: sent again each time the wallet listed its coin; "
                      "the third opens the lobby (%d opens, %.1f s)" % (len(sent), took))
            else:
                check(not opened and len(sent) == 1 and not rec.get("open_refusals") and took < 10,
                      "the lobby open answered funds_short: final at once (%.1f s), sent once, not opened" % took)
            h.stop()
        finally:
            os.environ.pop("OPEN_MODE", None)


GATE = r'''
import importlib.util, json, sys, time
spec = importlib.util.spec_from_file_location("d", sys.argv[1])
d = importlib.util.module_from_spec(spec)
spec.loader.exec_module(d)
class R:
    def log(self, who, what, tip=None):
        pass
with d.StartGate(sys.argv[2], float(sys.argv[3]), R()):
    a = time.time()
    time.sleep(1.0)
    b = time.time()
print(json.dumps([a, b]))
'''


def gate_checks(d, work):
    area = os.path.join(work, "area")
    os.makedirs(area, exist_ok=True)
    script = fake_program(work, GATE)
    ps = [subprocess.Popen([sys.executable, "-I", script, DRIVER, area, "2"], stdout=subprocess.PIPE, text=True)
          for _ in range(2)]
    spans = sorted(json.loads(p.communicate(timeout=60)[0]) for p in ps)
    check(len(spans) == 2 and spans[1][0] >= spans[0][1] + 2.0,
          "--start-gap-s 2: two drivers of one run area start one at a time, the second %.1f s after the first "
          "ended" % (spans[1][0] - spans[0][1]))
    with d.StartGate(area, None, Rec()) as g:
        check(g.f is None, "no --start-gap-s: no gate (no lock taken)")


# Our own signet electrs' answers for one wallet address (recorded 2026-12-16, read only).
REC_ADDRESS = "tb1p6qgkj4nlve3vfsacgwvuhvvq0s49eqp4qyvpgeh2vdndjz05v7lq80ta9g"
REC_SCRIPT = "5120d01169567f6662c4c3b84399cbb1807c2a5c803501181466ea6366d909f467be"
REC_SCRIPTHASH = "739056703641d499ad91fcddde5dc871f8f924f807cebb05ddc2f44cb2245765"
REC_TXID = "6daa32f2c1d852b602256d3c846360e4143c981320f7ef270ef31f81c0e6f3fc"
REC_UTXO = (
    '[{"txid":"65010ba93bd3a42877ea2befa17b93e27b76887e4150a058c6e3e3e5162b526c","vout":0,"status":{"'
    'confirmed":true,"block_height":335343,"block_hash":"0000001060cee678e549643d95099d4a0f86fca4958b'
    '9c52935d5a5a1e4c1c5f","block_time":1797376251},"value":99976},{"txid":"6daa32f2c1d852b602256d3c8'
    '46360e4143c981320f7ef270ef31f81c0e6f3fc","vout":0,"status":{"confirmed":true,"block_height":3353'
    '43,"block_hash":"0000001060cee678e549643d95099d4a0f86fca4958b9c52935d5a5a1e4c1c5f","block_time":'
    '1797376251},"value":82546},{"txid":"43cb0853245f05a943944f872273f35713fa40f73bad0ab835254e91489a'
    '1a35","vout":0,"status":{"confirmed":true,"block_height":335343,"block_hash":"0000001060cee678e5'
    '49643d95099d4a0f86fca4958b9c52935d5a5a1e4c1c5f","block_time":1797376251},"value":17161}]')
REC_HEX = (
    "0200000000010100fb1c59833fab993718a1ea3ba7146bdaa71a359e7f995b0316d601265bc93e0000000000fdffffff0172"
    "42010000000000225120d01169567f6662c4c3b84399cbb1807c2a5c803501181466ea6366d909f467be01406a3d40aca67a"
    "fea8c134ac7bb1cf3776ee35264c7a78d4480226b6a0e3f5ee19e407331c9c4bb0f2bdbae61b61de04aeb63b733794493c3b"
    "5c88d4ab63a8f69900000000")


def coin_checks(d, work):
    """The coin wait asks /scripthash/H/utxo (the programs' chain port's path), on signet as on regtest:
    a server that answers only that path (emzy.de answered /address/ with 404, D-signetrun3-6) serves
    the driver too. The address's script is decoded from the address itself (BIP 173, BIP 350)."""
    vectors = (("BC1QW508D6QEJXTDG4Y5R3ZARVARY0C5XW7KV8F3T4", "bc", "0014751e76e8199196d454941c45d1b3a323f1433bd6"),
               ("tb1qrp33g0q5c5txsp9arysrx4k6zdkfs4nce4xj0gdcccefvpysxf3q0sl5k7", "tb",
                "00201863143c14c5166804bd19203356da136c985678cd4d27a1b8c6329604903262"),
               ("tb1pqqqqp399et2xygdj5xreqhjjvcmzhxw4aywxecjdzew6hylgvsesf3hn0c", "tb",
                "5120000000c4a5cad46221b2a187905e5266362b99d5e91c6ce24d165dab93e86433"),
               ("bcrt1qw508d6qejxtdg4y5r3zarvary0c5xw7kygt080", "bcrt", "0014751e76e8199196d454941c45d1b3a323f1433bd6"))
    got = [d.address_script(a, h) for a, h, _ in vectors]
    check(got == [x for _, _, x in vectors], "addresses to scripts: BIP 173 and BIP 350 vectors (%s)" % got)
    for what, a, h in (("a version-0 address with a bech32m checksum",
                        "tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kvfeyt2", "tb"),   # not a valid address under either rule
                       ("a version-1 address with a bech32 checksum (BIP 350 invalid)",
                        "tb1pw508d6qejxtdg4y5r3zarqfsj6c3", "tb"),
                       ("another network's address", "bc1qw508d6qejxtdg4y5r3zarvary0c5xw7kv8f3t4", "tb"),
                       ("mixed case", "tb1Qrp33g0q5c5txsp9arysrx4k6zdkfs4nce4xj0gdcccefvpysxf3q0sl5k7", "tb"),
                       ("a changed character", "tb1pqqqqp399et2xygdj5xreqhjjvcmzhxw4aywxecjdzew6hylgvsesf3hn0d", "tb")):
        try:
            d.address_script(a, h)
            why = None
        except ValueError as e:
            why = str(e)
        check(why is not None, "address refused: %s (%s)" % (what, why))
    # A recorded answer of our own signet electrs (2026-12-16, read only), for a wallet address that
    # holds three coins: the coin wait must find the 82,546-sat one by its plain sha256 (rev272 H1: the
    # reversed hash, Electrum's convention, finds nothing on any Esplora server).
    addr = REC_ADDRESS
    check(d.address_script(addr, "tb") == REC_SCRIPT, "a real signet address decoded to its script (%s)" % REC_SCRIPT[:16])
    f10 = "512075ddc6e9a8e697459db53f4519906629c7d37642f051702cb97ef299fd58f8f3"   # F10's host output (run 3)
    check(d.SignetBackend.coin_path(None, "x", f10)
          == "/scripthash/ce567af287dcda482401512eb71ac7d6b053dee25b338d5f63a78645a9a49275/utxo"
          and d.SignetBackend.coin_path(None, "x", REC_SCRIPT) == "/scripthash/%s/utxo" % REC_SCRIPTHASH,
          "the coin path's hash as our electrs and mempool.space index it: F10's host script -> ce567af2..., "
          "the recorded one -> %s... (plain sha256, never reversed)" % REC_SCRIPTHASH[:8])
    rec = Rec()
    b = d.SignetBackend(work, rec, "", None, 120, 60, servers=(("https://a.example/api", "a.example"),
                                                                 ("https://b.example/api", "b.example")))
    answers = {"/scripthash/%s/utxo" % REC_SCRIPTHASH: REC_UTXO, "/tx/%s/hex" % REC_TXID: REC_HEX}
    asked = []

    def ask(src, path, data=None):
        asked.append((src, path))
        if path in answers:
            return 200, answers[path]
        if path.startswith("/scripthash/"):
            return 200, "[]"                   # an unknown scripthash: Esplora answers an empty list
        return 404, "<html>404 Not Found</html>"          # /address/...: what emzy.de's nginx answered
    b._ask = ask
    b.pause_s = 0.1
    check(b.script_of(addr) == REC_SCRIPT and b.coin_path(addr, REC_SCRIPT) == "/scripthash/%s/utxo" % REC_SCRIPTHASH,
          "signet: the coin's script from its address, its path /scripthash/H/utxo (H its plain sha256, as the "
          "chain port's es_script_outputs)")
    got = []
    t = threading.Thread(target=lambda: got.append(b.wait_coin(addr, b.script_of(addr), 82546)), daemon=True)
    t.start()
    t.join(20)
    coin = got[0] if got else None
    check(coin == (REC_TXID, 0, REC_SCRIPT, ["a.example", "b.example"], 1)
          and not any("/address/" in p for _, p in asked) and len({s for s, _ in asked}) == 2,
          "signet: the recorded coin %s:0 (82,546 sat) found through /scripthash/ on both servers, /address/ "
          "never asked (%s)" % (REC_TXID[:16], coin,))
    try:
        b.coin_path(addr, None)
        why = None
    except RuntimeError as e:
        why = str(e)
    check(why is not None, "no script: the coin wait refuses to start (never asks /address/) (%s)" % why)


def unit(work):
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    d = driver()
    server_checks(d)
    ledger_checks(d, os.path.join(work, "ledger"))
    start_checks(d, os.path.join(work, "start"))
    coin_checks(d, os.path.join(work, "coin"))
    open_checks(d, os.path.join(work, "open"))
    gate_checks(d, os.path.join(work, "gate"))
    return check.result("program_driver_retry", work)


def regtest(exe, work, gzc, bindir):
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    out = os.path.join(work, "s1")
    a = [sys.executable, "-I", DRIVER, "--chain", "regtest", "--bitcoin-bin", bindir, "--program", exe,
         "--chain-tool", gzc, "--milestone", "s1", "--out", out,
         "--test-outage", "program-start-host:alpha:20", "--test-outage", "host-key:all:100",
         "--test-behind", "program-start-m2:alpha:8",
         "--test-hang", "ledger-s1:beta:20", "--ledger-timeout-s", "3", "--ledger-retries", "6"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=2400)
    try:
        with open(os.path.join(out, "results.json")) as f:
            res = json.load(f)
    except (OSError, ValueError):
        res = {"result": "missing", "failures": ["no results.json"], "values": {}}
    x = res["values"]
    if not check(r.returncode == 0 and res["result"] == "pass", "s1 through the faults: the driver passes (%s)"
                 % res["failures"][:3]):
        print((r.stdout + r.stderr)[-4000:])
    refusals = x.get("start_refusals", [])
    host = [e for e in refusals if e["who"] == "host"]
    m2 = [e for e in refusals if e["who"] == "m2"]
    try:
        with open(os.path.join(out, "PRIVATE", "logs", "host-1.log")) as f:
            hl = f.read().splitlines()
    except OSError:
        hl = []

    def first(what):
        return next((i for i, ln in enumerate(hl) if what in ln), None)
    waiting, tip, opened = first("chain-waiting why=no-quorum"), first("chain-tip height="), first("slot-opened ")
    check(not host and None not in (waiting, tip, opened) and waiting < tip < opened,
          "alpha gone between the driver's check and the host's own: the host starts waiting, believes no tip on "
          "beta's word alone, and opens its lobby only after both gave the tip (lines %s; refusals %s)"
          % ((waiting, tip, opened), [e["why"][:60] for e in host]))
    check(len(m2) >= 1 and all("cannot read the chain tip: servers-disagree" in e["why"] for e in m2)
          and len(m2) == len(refusals),
          "alpha's tip 4 blocks behind as m2 starts (F8, signet run 3): m2's start refused %d time(s) for "
          "servers-disagree, started again, and the run goes on (%s)" % (len(m2), [e["why"][:60] for e in m2]))
    check(x.get("open_refusals", 0) >= 1,
          "every server gone just after the host started: the lobby open answered coins_unknown %s time(s) and was "
          "sent again until it opened" % x.get("open_refusals"))
    try:
        with open(os.path.join(out, "ledger-s1.txt")) as f:
            led = f.read()
    except OSError:
        led = ""
    check("requests asked again (--retries)" in led and led.rstrip().endswith("exit 0"),
          "beta hung during the ledger: requests cut off at 3 s and asked again of beta; the ledger from both servers "
          "exits 0 (%s)" % led.strip().splitlines()[-2:] if led else "no ledger file")
    check(x.get("fund_requests") == 1 and x.get("coins_at_address") == 1 and x.get("coin_sat") == 100000,
          "the coin asked for once and paid once: one coin of 100,000 sat at the host's address, from the chain "
          "(requests %s, coins %s)" % (x.get("fund_requests"), x.get("coins_at_address")))
    sw = x.get("sweeps", [])
    back = sum(s["out"] for s in sw)
    check(x.get("amount") == 82811 and x.get("change_sat") == 17173 and len(sw) == 2 and back == 82528
          and all(s["locktime"] == x.get("L") for s in sw),
          "S1's amounts: coin 100,000 = change %s + factory %s (+ 16 fee); two spends at L return %s (82,811 - 17 - "
          "240 - 26)" % (x.get("change_sat"), x.get("amount"), back))
    give_up_regtest(exe, work, gzc, bindir)
    sigterm_regtest(exe, work, gzc, bindir)
    return check.result("program_driver_retry", work)


def running_under(folder):
    """The processes whose command line names `folder` (the programs a driver started there)."""
    found = []
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open("/proc/%s/cmdline" % pid, "rb") as f:
                line = f.read().replace(b"\0", b" ").decode(errors="replace")
        except OSError:
            continue
        if folder in line:
            found.append((int(pid), line[:160]))
    return found


def sigterm_regtest(exe, work, gzc, bindir):
    """rev272 M1: the operator stops a driver with SIGTERM while its lobby is live (the host and m1 up,
    m2 being refused): the driver stops the programs it started and its chain, records the stop in
    results.json, and leaves state.json whole for the same command to resume (on signet)."""
    out = os.path.join(work, "sigterm")
    a = [sys.executable, "-I", DRIVER, "--chain", "regtest", "--bitcoin-bin", bindir, "--program", exe,
         "--chain-tool", gzc, "--milestone", "s1", "--out", out, "--net-patience-s", "900",
         "--test-behind", "program-start-m2:alpha:900"]
    p = subprocess.Popen(a, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    state = os.path.join(out, "state.json")
    refused = False
    end = time.time() + 900
    while time.time() < end and p.poll() is None and not refused:
        time.sleep(2)
        try:
            with open(state) as f:
                refused = any(e["who"] == "m2" for e in json.load(f)["values"].get("start_refusals", []))
        except (OSError, ValueError, KeyError):
            pass
    live = running_under(out)
    p.send_signal(signal.SIGTERM)
    try:
        rc = p.wait(120)
    except subprocess.TimeoutExpired:
        p.kill()
        rc = None
    left = running_under(out)
    try:
        with open(os.path.join(out, "results.json")) as f:
            res = json.load(f)
    except (OSError, ValueError):
        res = {"result": "missing", "failures": []}
    try:
        with open(state) as f:
            st = json.load(f)
    except (OSError, ValueError):
        st = {}
    try:
        with open(os.path.join(out, "WALKTHROUGH.md")) as f:
            walk = f.read()
    except OSError:
        walk = ""
    check(refused and len(live) >= 3 and rc == 1 and res["result"] == "fail"
          and any(f.startswith("Terminated: SIGTERM") for f in res["failures"]),
          "SIGTERM while the host and m1 run and m2 is refused: the driver ends through its cleanup, the stop "
          "recorded (exit %s, %s; %d processes of the run were up)" % (rc, res["failures"][-1:], len(live)))
    check(not left and "stopped the 2 programs it started that still ran" in walk,
          "after SIGTERM nothing of the run is left running: host and m1 stopped, the nodes and look-alikes too "
          "(%s)" % (left[:3],))
    check(st.get("milestone") == "s1" and "lobby-start" in st.get("steps", {}) and "joined" not in st.get("steps", {}),
          "state.json whole after the SIGTERM (the steps done so far), the run resumable by the same command")
    for pid, _ in left:
        try:
            os.kill(pid, 9)
        except OSError:
            pass


def give_up_regtest(exe, work, gzc, bindir):
    """F8 (signet run 3): a member's start refused past the patience (alpha's tip held 4 blocks behind
    from m2's start on): the driver fails closed with NetworkDown before any JOIN, and stops the host and
    m1 it had started: nothing of the run is left running, nothing was signed or sent."""
    out = os.path.join(work, "giveup")
    a = [sys.executable, "-I", DRIVER, "--chain", "regtest", "--bitcoin-bin", bindir, "--program", exe,
         "--chain-tool", gzc, "--milestone", "s1", "--out", out, "--net-patience-s", "40",
         "--test-behind", "program-start-m2:alpha:900"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=1200)
    try:
        with open(os.path.join(out, "results.json")) as f:
            res = json.load(f)
    except (OSError, ValueError):
        res = {"result": "missing", "failures": ["no results.json"], "values": {}}
    left = running_under(out)
    try:
        with open(os.path.join(out, "WALKTHROUGH.md")) as f:
            walk = f.read()
    except OSError:
        walk = ""
    x = res["values"]
    m2 = [e for e in x.get("start_refusals", []) if e["who"] == "m2"]
    if not check(r.returncode == 1 and res["result"] == "fail"
                 and any("NetworkDown" in f and "m2's start was refused" in f and "servers-disagree" in f
                         for f in res["failures"]) and len(m2) >= 2,
                 "m2 refused for servers-disagree past the patience (40 s, %d tries): the driver fails closed with "
                 "NetworkDown (%s)" % (len(m2), res["failures"][-1:])):
        print((r.stdout + r.stderr)[-3000:])
    check(not left and "stopped the 2 programs it started that still ran" in walk and "host-1" in walk
          and "m1-1" in walk,
          "on giving up the driver stopped the host and m1 it had started: nothing of the run left running (%s)"
          % (left[:3],))
    try:
        with open(os.path.join(out, "state.json")) as f:
            steps = json.load(f).get("steps", {})
    except (OSError, ValueError):
        steps = {"unreadable": 1}
    check("lobby-start" in steps and "joined" not in steps,
          "the lobby started, the members' start failed closed before any JOIN (steps %s)" % sorted(steps))
    for pid, _ in left:
        try:
            os.kill(pid, 9)
        except OSError:
            pass


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "unit":
        return unit(os.path.abspath(sys.argv[2]))
    if len(sys.argv) >= 5 and sys.argv[1] == "regtest":
        bindir = sys.argv[5] if len(sys.argv) > 5 and sys.argv[5] else os.environ.get("GZ_BITCOIN_BIN", "")
        return regtest(os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3]), os.path.abspath(sys.argv[4]), bindir)
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
