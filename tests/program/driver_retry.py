#!/usr/bin/env python3
"""program_driver_retry: the signet driver (tools/signet-milestones.py) survives a
chain server going away (D-signetrun-18, D-signetrun-19).

    python3 -I driver_retry.py unit WORK_DIR
    python3 -I driver_retry.py regtest PATH_TO_GAZPACHO_TEST WORK_DIR GZ_CHAIN_TEST [BITCOIN_BIN_DIR]

unit (no chain, no program):
  - --server URL=OPERATOR: accepted and refused lists; which servers a program and
    the ledger are given when some do not answer (two configured: both, as
    before; more: those that answer, two operators with a public one);
  - a program whose start is refused ("cannot check the chain server", the
    program's own rule, unchanged) is started again with a growing pause; any
    other exit is not retried;
  - the lobby open answered 409 coins_unknown is sent again once the wallet
    lists its coin, and opens the lobby; funds_short is final;
  - --start-gap-s: two drivers of one run area start one at a time, the second
    at least the gap after the first ended.
regtest (exits 77 without bitcoind): S1 at host + 3 through three faults:
  - both servers' look-alikes: alpha drops every connection just after the
    driver saw both answer and before the host's own check (a server that
    disappears mid-begin): the host's start is refused, started again;
  - every server drops connections for 100 s just after the host started: its
    wallet cannot list its coin, the lobby open answers coins_unknown, and is
    sent again until it opens;
  - beta holds every request of the final ledger unanswered for 20 s: each
    request is cut off at --ledger-timeout-s 3 and asked again of beta, and the
    ledger still needs both servers.
  The run must pass with the coin asked for and paid once (one coin at the
  host's address, from the chain), and S1's amounts to the satoshi: 100,000 =
  16 + 17,173 change + 82,811; the two root-output spends return 82,528.
"""
import importlib.util
import json
import os
import shutil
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


def server_checks(d):
    ok = d.parse_servers([OWN + "=you", MEMPOOL + "=mempool.space", STREAM + "/=blockstream.info"])
    check(ok == ((OWN, "you"), (MEMPOOL, "mempool.space"), (STREAM, "blockstream.info")),
          "--server: our own server first, then the two public ones, in that order (%s)" % (ok,))
    for what, specs in (
            ("one operator", [MEMPOOL + "=mempool.space", MEMPOOL + "/x=mempool.space"]),
            ("our own server alone with no public one", [OWN + "=you", "http://localhost:3003=you"]),
            ("a server on this machine named as a public operator", [OWN + "=mempool.space", STREAM + "=blockstream.info"]),
            ("a public server named you", [MEMPOOL + "=you", STREAM + "=blockstream.info"]),
            ("plain http off this machine", ["http://mempool.space/signet/api=mempool.space", STREAM + "=blockstream.info"]),
            ("no operator", [MEMPOOL, STREAM + "=blockstream.info"]),
            ("an operator in capitals", [MEMPOOL + "=Mempool", STREAM + "=blockstream.info"]),
            ("a server twice", [MEMPOOL + "=mempool.space", MEMPOOL + "/=mempool.space", STREAM + "=blockstream.info"])):
        try:
            d.parse_servers(specs)
            why = None
        except ValueError as e:
            why = str(e)
        check(why is not None, "--server refused: %s (%s)" % (what, why))
    two = list(d.SIGNET_SERVERS)
    check(d.enough_servers(two, two) == two and d.enough_servers(two, two[1:]) is None,
          "two servers configured: a program is given both, and waits while one does not answer (as before)")
    three = list(ok)
    check(d.enough_servers(three, three[::-1]) == three, "three configured, all answer: all three, in the configured order")
    check(d.enough_servers(three, [three[0], three[2]]) == [three[0], three[2]],
          "mempool.space silent: our own server and blockstream.info (two operators, one public)")
    check(d.enough_servers(three, three[1:]) == three[1:], "our own server silent: the two public ones")
    check(d.enough_servers(three, [three[0]]) is None and d.enough_servers(three, [three[1]]) is None,
          "one server left of three: nothing is given (fewer than two operators): the driver waits")
    four = three + [("http://localhost:3004", "you")]
    check(d.enough_servers(four, [three[0], four[3]]) is None,
          "two servers of our own and no public one: nothing is given (one operator, no public view)")
    sb = d.SignetBackend("/nonexistent", Rec(), "", None, 120, 60, servers=ok)
    sb.current = (three[0], three[2])
    a = sb.program_args()
    check(a.count("--chain-url") == 2 and a[a.index("--chain-url") + 1] == OWN and MEMPOOL not in a
          and sb.tool_args()[2:] == ["--server", OWN, "--operator", "you", "--server", STREAM, "--operator", "blockstream.info"],
          "a program and gz-chain are given the servers chosen at the start, our own first (%s)" % a)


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
    sys.stderr.write("gazpacho: cannot check the chain server http://127.0.0.1:1: unreachable\n")
    sys.exit(4)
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
              and all("cannot check the chain server" in r["why"] for r in refusals)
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


def unit(work):
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    d = driver()
    server_checks(d)
    start_checks(d, os.path.join(work, "start"))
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
    check(len(refusals) >= 1 and all(e["who"] == "host" for e in refusals)
          and all("cannot check the chain server" in e["why"] for e in refusals),
          "alpha gone between the driver's check and the host's own: the host's start refused %d time(s), started "
          "again (%s)" % (len(refusals), [e["why"][:60] for e in refusals]))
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
    return check.result("program_driver_retry", work)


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
