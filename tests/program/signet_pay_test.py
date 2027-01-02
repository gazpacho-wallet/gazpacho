#!/usr/bin/env python3
"""The signet payment run's driver (tools/signet_pay.py, --milestone pay) on a regtest chain that plays signet: two Bitcoin
Core nodes and their servers, kept and mined by this test alone, whose blocks come when they come. Test side only.

    python3 -I signet_pay_test.py CASE WORK_DIR [BITCOIN_BIN_DIR]

The four programs are played (played_party.py), since no build funds a solo factory yet: what is tested is the driver, on
real transactions. Exits 77 (skipped) without bitcoind. Cases, each a run of its own, the driver a process of its own:

  life      the whole run in one go, the host staying; then the plants: a sum that does not come out is no good run
  stops     the driver killed, or the whole machine, at every step's begin or end, and inside the ones that fund and pay
  gone      the host stopped for good before the end date, or silent at it: each member gets its third
  chain     the servers gone for a while, a node that forgets its mempool, a reorganisation across the funding and one
            across the end, a program killed inside a payment
  refusals  every refusal before the first funding, by name, with nothing asked for and nothing sent
  condition8  no program stopped with a forward under way; a start that does not bind a channel that held a payment ends the run
  missing   hostile: a member disappears in the middle, folder and all; everybody's coins are accounted for"""
import json
import os
import re
import shutil
import signal
import sqlite3
import stat
import subprocess
import sys
import threading
import time
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, "..", "..", "tools")
sys.path[:0] = [HERE, TOOLS]
import pay_ledger as L  # noqa: E402
import pay_wallet as PW  # noqa: E402
import regtest_kit as rk  # noqa: E402
import signet_pay as SP  # noqa: E402
from gzp_harness import TEST_PASSPHRASE, Checks  # noqa: E402

check = Checks()
SETTLED = ("pay-", "opening", "terms", "live")       # while these run, blocks come slowly: the end date is some 200 blocks away
STEPS = ["preflight", "coin", "opening", "live", "terms"] + ["pay-%02d" % (i + 1) for i in range(len(SP.PAYMENTS))] + ["shut", "end", "received", "sum"]


class Stage:
    """A chain, four wallets and one run of the driver on them."""

    def __init__(self, work, bindir, name):
        self.work, self.name = os.path.join(work, name), name
        shutil.rmtree(self.work, ignore_errors=True)
        os.makedirs(self.work)
        self.nodes, self.shims, self.net, self.stopping, self.hold = [], [], None, False, threading.Lock()
        self.wallets, self.out = os.path.join(self.work, "wallets"), os.path.join(self.work, "out")
        self.count = os.path.join(self.work, "paid.txt")
        try:
            self.nodes = [rk.Node(bindir, self.work, "alpha", floor=0.1)]
            self.nodes.append(rk.Node(bindir, self.work, "beta", floor=0.1))
            self.net = rk.Net(self.nodes)
            self.net.mine(101)
            self.shims = [rk.Shim(self.nodes[0], name="alpha"), rk.Shim(self.nodes[1], name="beta", host="localhost")]
        except BaseException:
            self.stop()
            raise
        with open(os.path.join(self.work, "chain.json"), "w") as f:
            json.dump({"servers": [[s.url, s.operator] for s in self.shims], "rpc": "127.0.0.1:%d" % self.nodes[0].rpc_port,
                       "cookie": os.path.join(self.nodes[0].dir, "regtest", ".cookie")}, f)
        self.program = os.path.join(self.work, "bin", "gazpacho-test")
        os.makedirs(os.path.dirname(self.program))
        with open(self.program, "w") as f:
            f.write("#!/bin/sh\nexec '%s' -I '%s' \"$@\"\n" % (sys.executable, os.path.join(HERE, "played_party.py")))
        os.chmod(self.program, stat.S_IRWXU)
        for who in SP.PARTIES:
            os.makedirs(os.path.join(self.wallets, who))
            self.put(who, "identity", "%s regtest\n" % ("host" if who == "host" else "member"))
            self.put(who, "words-checked", "")
        self.miner = threading.Thread(target=self.blocks, daemon=True)
        self.miner.start()

    def put(self, who, name, text):
        with open(os.path.join(self.wallets, who, name) if who else os.path.join(self.wallets, name), "w") as f:
            f.write(text)

    def state(self):
        try:
            with open(os.path.join(self.out, "state.json")) as f:
                return json.load(f)
        except (OSError, ValueError):
            return {"steps": {}, "values": {}}

    def at(self):
        """The step the run is at, as its state says."""
        done = self.state()["steps"]
        return next((s for s in STEPS if s not in done), None)

    def blocks(self):
        """The world's miner: it knows nothing of the run but how long the tests may take."""
        last = 0
        while not self.stopping:
            slow = (self.at() or "").startswith(SETTLED[0]) or self.at() in SETTLED[2:]
            if time.time() - last >= (4 if slow else 0.5):
                with self.hold:
                    if self.stopping:
                        return
                    try:
                        self.net.mine(1)
                    except (OSError, RuntimeError):
                        pass
                last = time.time()
            time.sleep(0.1)

    def command(self, *extra, **change):
        a = {"--program": self.program, "--chain-tool": self.program, "--out": self.out, "--wallets": self.wallets, "--poll-s": "1",
             "--test-chain": os.path.join(self.work, "chain.json"), "--lifetime": "108", "--wind-down": "36", "--net-patience-s": "600",
             "--fund-cmd": "%s -I %s {address} {sat} {rpc} {cookie} %s ok" % (sys.executable, os.path.join(HERE, "fund_stub.py"), self.count)}
        a.update({"--" + k.replace("_", "-"): v for k, v in change.items()})
        return [sys.executable, "-I", os.path.join(TOOLS, "signet-milestones.py"), "--milestone", "pay", "--chain", "regtest"] + \
            [x for k, v in a.items() if v is not None for x in (k, v)] + list(extra)

    def drive(self, *extra, timeout=900, **change):
        """One driver, until it ends: (its status, what it said)."""
        r = subprocess.run(self.command(*extra, **change), capture_output=True, text=True, timeout=timeout)
        with open(os.path.join(self.work, "driver.log"), "a") as f:
            f.write("$ %s\n%s%sexit %d\n\n" % (" ".join(extra), r.stdout, r.stderr, r.returncode))
        return r.returncode, r.stdout + r.stderr

    def start(self, *extra, **change):
        """A driver left running beside the test."""
        log = open(os.path.join(self.work, "driver.log"), "a")
        return subprocess.Popen(self.command(*extra, **change), stdout=log, stderr=subprocess.STDOUT, start_new_session=True)

    def until(self, cond, what, timeout=300):
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return True
            time.sleep(0.1)
        return check(False, "%s: %s within %d s" % (self.name, what, timeout))

    def log(self):
        try:
            with open(os.path.join(self.out, "WALKTHROUGH.md")) as f:
                return f.read()
        except OSError:
            return ""

    def paid(self):
        db = sqlite3.connect(os.path.join(self.wallets, "played.db"), timeout=60)
        try:
            return [tuple(r) for r in db.execute("select payer, payee, sat, state from pay order by rowid")]
        finally:
            db.close()

    def funded(self):
        if not os.path.exists(self.count):
            return 0
        with open(self.count) as f:
            return len(f.readlines())

    def good(self, rc, payments=SP.PAYMENTS, what="the run"):
        """The run is good, by the driver's word, and by what the programs and the chain have."""
        said = "GOOD: every step done" in self.log()
        check(rc == 0 and said, "%s: %s ends good (exit %s%s)" % (self.name, what, rc, "" if said else ": " + self.log()[-700:]))
        check(self.funded() == 1, "%s: the coin was asked for once (%d)" % (self.name, self.funded()))
        want = [(a, b, n, "done") for a, b, n in payments]
        check(self.paid() == want, "%s: every payment was made once, and in order (%s)" % (self.name, "" if self.paid() == want else self.paid()))
        begun = re.findall(r"\*\*step\*\*: ([\w-]+):", self.log())
        check([s for i, s in enumerate(begun) if s not in begun[:i]] == STEPS, "%s: every step was done, in order (not: %s)" % (
            self.name, sorted(set(STEPS) - set(begun))))
        self.no_secret()
        return self.sum()

    def sum(self):
        """The satoshis counted by this test, from COINS.tsv's own outpoints against the node."""
        v = self.state()["values"]
        left = {at: c for at, c in v.get("coins", {}).items() if not c.get("by")}
        for at, c in left.items():
            txid, n = at.rsplit(":", 1)
            o = self.nodes[0].rpc("gettxout", txid, int(n))
            check(o is not None and round(o["value"] * 1e8) == c["sat"], "%s: %s, %d sat of %s, is unspent on the node" % (self.name, at, c["sat"], c["who"]))
        total = sum(c["sat"] for c in left.values()) + sum(v.get("coin_fees", {}).values())
        check(left and total == SP.S.COIN_SAT, "%s: the outputs left and the fees are the coin, %d sat (%d)" % (self.name, SP.S.COIN_SAT, total))
        return v

    def no_secret(self):
        """No phrase, passphrase, or private key of the run's in any file the driver or a program's log holds."""
        words = [w for _, w in PW.WORDS.values()] + [e for e, _ in PW.WORDS.values() if len(set(e)) > 2] + [TEST_PASSPHRASE, "--test-entropy"]
        bad = []
        for root, _, files in os.walk(self.out):
            for name in files:
                with open(os.path.join(root, name), errors="replace") as f:
                    text = f.read()
                bad += ["%s in %s" % (w[:12], name) for w in words if w in text]
        check(not bad, "%s: no phrase, entropy or passphrase in any file of the run (%s)" % (self.name, bad[:2]))

    def leftovers(self):
        """The programs of this stage that still run, by the folder in their command line; stopped by their ids."""
        mine = []
        for pid in filter(str.isdigit, os.listdir("/proc")):
            try:
                with open("/proc/%s/cmdline" % pid, "rb") as f:
                    words = f.read().decode(errors="replace").split("\0")
            except OSError:
                continue
            if any(w.startswith(self.wallets + "/") for w in words) and "--data-dir" in words:
                mine.append(int(pid))
        return mine

    def stop(self):
        self.stopping = True
        with self.hold:
            for pid in self.leftovers():
                try:
                    os.kill(pid, 9)
                except ProcessLookupError:
                    pass
            for s in self.shims:
                s.stop()
            for n in self.nodes:
                n.stop()


# ---------------------------------------------------------------- the cases

def life(st):
    rc, said = st.drive()
    v = st.good(rc)
    bal = {"m1": 0, "m2": 0, "m3": 0}
    for a, b, sat in SP.PAYMENTS:                        # worked again here: the fee of 1 sat and a thousandth, rounded up
        bal[b] += sat
        if a != "host":
            bal[a] -= sat + (1000 + sat + 999) // 1000
    check({n: v["sum"][n] for n in bal} == bal, "each member got its balance by the payments alone, %s" % bal)
    with open(os.path.join(st.out, "COINS.tsv")) as f:
        rows = [x.rstrip("\n").split("\t") for x in f][1:]
    check({r[2] for r in rows} == {"funded", "spent", "fee", "received", "sum"}, "COINS.tsv tells what was funded, spent, received and paid to fees (%s)"
          % sorted({r[2] for r in rows}))
    for event, want in (("spent", {at for at, c in v["coins"].items() if c.get("by")}), ("fee", set(v["coin_fees"]))):
        got = [r[3].split()[0] for r in rows if r[2] == event]
        check(sorted(got) == sorted(want), "each %s stands there once (%d)" % (event, len(got)))
    waits = [ln for ln in said.splitlines() if "**wait**" in ln]
    check(waits and all("the tip is" in w for w in waits) and any("needs height" in w for w in waits), "every wait says what it waits for, and at which tip")
    check(not st.leftovers(), "no program is left running")
    rc, said = st.drive()
    check(rc == 0 and st.funded() == 1 and len(st.paid()) == len(SP.PAYMENTS), "the same command on the finished run does nothing more")
    # the last step again, from a state that is a satoshi wrong: the chain and the payments do not agree
    path = os.path.join(st.out, "state.json")
    for what, change in (("a payment of a satoshi more in the saved ledger", lambda v: v["book"][-1].__setitem__(3, v["book"][-1][3] + 1)),
                         ("a funding fee of a satoshi more", lambda v: v.update(fund_fee=v["fund_fee"] + 1)),
                         ("a member's coin at another script", lambda v: v["scripts"].update(m1=v["scripts"]["m2"]))):
        state = st.state()
        was = json.dumps(state)
        change(state["values"])
        del state["steps"]["sum"]
        with open(path, "w") as f:
            json.dump(state, f)
        rc, said = st.drive()
        check(rc == 1 and "SUM-DOES-NOT-COME-OUT" in said and "NOT good" in said and "GOOD" not in said, "planted, %s: the run is not called good" % what)
        with open(path, "w") as f:
            f.write(was)


def planted(work, bindir, plant, name, want):
    """A run whose programs do something wrong is refused by name, whatever step sees it."""
    st = Stage(work, bindir, name)
    try:
        st.put(None, plant, "")
        rc, said = st.drive()
        check(rc == 1 and re.search(want, said) and "GOOD" not in st.log(), "planted, %s: no good run, %s (%s)" % (plant, want, st.log()[-400:]))
        return st.state(), said
    finally:
        st.stop()


def stops(st):
    inside = ["opening:terms", "opening:opened", "opening:joined", "opening:funded", "fund-sent"] + \
             ["pay-02:invoice-unsaved", "pay-03:invoice", "pay-06:sent", "pay-08:book-unsaved", "pay-09:sent", "end:states"]
    points = ["%s:%s" % (s, ("begin", "unsaved")[i % 2]) for i, s in enumerate(STEPS)] + inside
    faults = ["%s@%s" % (("driver", "machine")[i % 2], p) for i, p in enumerate(points)]
    opts = [x for f in faults for x in ("--test-fault", f)]
    killed, rc = 0, None
    for _ in range(len(faults) + 3):
        rc, said = st.drive(*opts)
        if rc != -9:
            break
        killed += 1
    with open(os.path.join(st.out, "PRIVATE", "test-faults.json")) as f:
        fired = json.load(f)
    check(killed == len(faults) and sorted(fired) == sorted(faults), "the run was stopped at each of its %d points (%d; not at %s)"
          % (len(faults), killed, sorted(set(faults) - set(fired))))
    st.good(rc, what="the run stopped %d times" % killed)


def doubt(work, bindir):
    """Killed between the payment of the coin and its record: nobody pays again, and a person must look."""
    st = Stage(work, bindir, "doubt")
    try:
        rc, _ = st.drive("--test-fault", "machine@fund-cmd-returned")
        rc2, said = st.drive()
        check(rc == -9 and rc2 == 1 and "FundDoubt" in said and "24 words" in said and st.funded() == 1,
              "stopped while the coin was paid: the next start stops in doubt, and says how the coin comes back (%d)" % st.funded())
        rc, said = st.drive("--funding-checked", "--test-fault", "machine@coin:unsaved")
        check(rc == -9 and st.funded() == 1, "the wallet checked, the run goes on with the one coin")
    finally:
        st.stop()


def gone(st):
    st.put(None, "expire-once", "")
    rc, _ = st.drive("--ending", "gone", "--test-fault", "machine@end:host-gone")
    check(rc == -9, "the machine stops just after the host is given up")
    rc, _ = st.drive("--ending", "gone")
    v = st.good(rc)
    share, more = divmod(SP.S.FUNDING_SAT - L.ANCHOR_SAT - SP.S.DISTRIBUTION_FEE, 3)
    check(sorted(v["sum"][n] for n in SP.MEMBERS) == [share, share, share + more], "each member got its third")
    check("has expired: a new one" in st.log(), "the first invoice, expired before it was sent, was made anew, and paid once")


def deaf(work, bindir):
    """A host that runs on and publishes nothing: the members' programs pay them at the end date, and that is said."""
    st = Stage(work, bindir, "deaf")
    try:
        st.put(None, "deaf-at-the-end", "")
        rc, said = st.drive()
        check(rc == 1 and "HOST-LATE" in said and "--gone host" in said and "GOOD" not in said, "a host that publishes nothing: refused by name, no good run")
        rc, _ = st.drive("--gone", "host")
        st.good(rc, what="the run counted without its host")
    finally:
        st.stop()


def chain(st):
    p = st.start("--test-fault", "m2@pay-06:sent")
    net = st.net
    try:
        fund = lambda: st.state()["values"].get("funding_txid")  # noqa: E731
        st.until(fund, "the funding")
        # a node that forgets: the funding is in no block and in no mempool
        with st.hold:
            if st.nodes[0].confirmations(fund()) < 1:
                for n in st.nodes:
                    n.restart("-persistmempool=0")
                net = st.net = rk.Net(st.nodes)
        st.until(lambda: "live" in st.state()["steps"], "the funding buried, the mempool forgotten")
        with st.hold:
            net.reorg(st.nodes[0].confirmations(fund()), only=[])
        st.until(lambda: "REORGANISATION" in st.log() or "pay-04" in st.state()["steps"], "the reorganisation seen")
        check("REORGANISATION" in st.log(), "the driver sees the funding leave its block, and waits for it")
        st.until(lambda: "pay-04" in st.state()["steps"], "the payments go on after it")
        for s in st.shims:
            s.control(drop=True)
        time.sleep(20)
        was = st.log()
        for s in st.shims:
            s.control(drop=None)
        check("does not answer" in was and p.poll() is None, "the servers gone for a while: the driver waits")
        st.until(lambda: "shut" in st.state()["steps"], "all payments", 400)
        f = lambda: [t for t in st.state()["values"].get("coin_fees", {}) if t != fund()]  # noqa: E731
        st.until(lambda: len(f()) >= 2, "the end begun", 400)
        with st.hold:
            net.reorg(3, only=[])
        rc = p.wait(timeout=600)
    finally:
        if p.poll() is None:
            p.kill()
    st.good(rc)
    check("m2's program ended" in st.log(), "m2's program, killed with a payment under way, was started again")
    check(any(re.search(r"\t(undone|unburied)\t", x) for x in open(os.path.join(st.out, "COINS.tsv"))), "COINS.tsv says what the second reorganisation undid")


def refusals(st):
    def refused(name, what, **change):
        before = st.funded()
        out = st.out + "-" + name.lower()
        shutil.rmtree(out, ignore_errors=True)
        rc, said = st.drive(out=out, **change)
        text = said.splitlines()[-1] if said else ""
        check(rc in (1, 2) and re.search(r"\b%s: " % name, said) and "GOOD" not in said, "refused by name, %s, when %s (exit %d: %s)" % (name, what, rc, text[-200:]))
        check(st.funded() == before == 0 and not os.path.exists(os.path.join(st.wallets, "played.db")), "  and nothing was asked for, sent or started")
    refused("CAP-ABOVE-10000", "a member may hold 10,001", cap_sat="10001")
    refused("FEE-RATE", "the fee rate is 0.2 and nobody asked", fee_rate="0.2")
    refused("FEE-RATE", "the fee rate is 0.05, asked or not", fee_rate="0.05")
    refused("END-DATE-TOO-NEAR", "lifetime and wind-down are 143", lifetime="107")
    refused("END-DATE-TOO-FAR", "they are 1,009", lifetime="973")
    refused("TOO-FEW-COINS", "the coin is a satoshi short", fund_sat=str(SP.COIN_LEAST - 1))
    refused("NO-WALLETS", "no wallets are named", wallets=None)
    # a chain of another kind: a server whose block 0 is not the run's
    import http.server

    class Mainnet(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"000000000019d6689c085ae165831e934ff763ae46a2a6c172b3f1b60a8ce26f")

        def log_message(self, *a):
            pass
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Mainnet)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    path = os.path.join(st.work, "other-chain.json")
    with open(os.path.join(st.work, "chain.json")) as f, open(path, "w") as g:
        c = json.load(f)
        c["servers"][1][0] = "http://localhost:%d" % srv.server_address[1]
        json.dump(c, g)
    refused("WRONG-CHAIN", "one server's block 0 is mainnet's", test_chain=path)
    srv.shutdown()
    st.put("m2", "identity", "member signet\n")
    refused("WRONG-CHAIN", "a wallet is another chain's")
    st.put("m2", "identity", "member regtest\n")
    os.remove(os.path.join(st.wallets, "m3", "words-checked"))
    refused("BACKUP-NOT-CONFIRMED", "m3's words were never checked")
    st.put("m3", "words-checked", "")
    other = os.path.join(st.work, "bin", "gazpacho-test-off28")
    shutil.copy(st.program, other)
    refused("NOT-THE-CAPPED-TEST-BUILD", "the program is a rule-off build", program=other)
    release = os.path.join(st.work, "release", "gazpacho-test")
    os.makedirs(os.path.dirname(release))
    with open(release, "w") as f:
        f.write("#!/bin/sh\necho usage: gazpacho --data-dir DIR\n")
    os.chmod(release, stat.S_IRWXU)
    refused("NOT-THE-CAPPED-TEST-BUILD", "the program has no test options", program=release)
    was = SP.ROOT
    SP.ROOT = os.path.join(st.work, "tree")
    os.makedirs(os.path.join(SP.ROOT, "core", "channel"))
    with open(os.path.join(was, "core", "channel", "chan_engine.c")) as f, open(os.path.join(SP.ROOT, "core", "channel", "chan_engine.c"), "w") as g:
        g.write(f.read().replace("10000", "20000"))
    check("do not cap" in SP.build_problem(st.program), "a tree whose cap is 20,000 is refused as no capped build")
    SP.ROOT = was
    check(SP.build_problem(st.program) == "", "and this tree's is not")
    late = SimpleNamespace(cap_sat=10000, fee_rate=0.2, fee_rate_asked=True, lifetime=108, wind_down=36, fund_sat=SP.S.COIN_SAT, wallets="x")
    check(SP.argument_problem(late) is None, "a fee rate the owner asked for is taken")
    rc, said = st.drive("--gone", "m1")
    check(rc == 1 and "GONE-TOO-SOON" in said, "--gone before there is a channel is refused by name")


def missing(st):
    p = st.start("--test-fault", "machine@pay-08:invoice")
    p.wait(timeout=600)
    shutil.move(os.path.join(st.wallets, "m3"), os.path.join(st.work, "m3-lost"))
    rc, said = st.drive()
    check(rc == 1 and "WALLET-FOLDER-GONE" in said and "--gone m3" in said and "24 words" not in said.split("WALLET-FOLDER-GONE")[-1],
          "m3 disappears, folder and all: the driver stops by name and says how to go on")
    check("before height" in open(os.path.join(st.out, "RECOVERY.txt")).read(), "RECOVERY.txt says how the coins come back if nobody does")
    rc, said = st.drive("--gone", "m3")
    lost = [x for x in SP.PAYMENTS if "m3" in x[:2]]
    made = [x for i, x in enumerate(SP.PAYMENTS) if x not in lost or i < 7]
    v = st.good(rc, made, "the run without m3")
    bal = {"m1": 0, "m2": 0, "m3": 0}
    for a, b, sat in made:
        bal[b] += sat
        if a != "host":
            bal[a] -= sat + (1000 + sat + 999) // 1000
    check({n: v["sum"].get(n, 0) for n in bal} == bal, "everybody's coins are accounted for, m3's too: %s" % bal)
    o = [c for c in v["coins"].values() if c["who"] == "m3"]
    check(len(o) == 1 and o[0]["sat"] == bal["m3"], "m3's coin is on the chain, at an address of its own words, for whoever holds them")


def condition8(st):
    """Run condition 8. Nothing is stopped while a forward is under way: not by the operator's stop, and not by the next
    driver that finds the programs of a killed one. Then a start that does not bind a channel that held a payment ends the run."""
    st.put(None, "slow-payment", "")

    def pending():
        return [x for x in st.paid() if x[3] == "pending"]

    p = st.start("--test-fault", "driver@pay-05:sent")
    p.wait(timeout=600)
    pids = st.leftovers()
    check(p.returncode == -9 and pending() and len(pids) == 4, "the driver is killed with m1's payment under way; its four programs run on (%s)" % len(pids))
    p = st.start()
    broke = 0
    while pending() and p.poll() is None:
        broke += bool(set(pids) - set(st.leftovers())) and bool(pending())
        time.sleep(0.2)
    check(not broke and not pending(), "the next driver stops none of them until that payment has ended")
    st.until(lambda: not set(pids) & set(st.leftovers()), "and then it does, and starts its own")
    st.until(lambda: "pay-05" in st.state()["steps"], "the payment taken into the ledger")
    check(st.paid()[4] == ("m1", "m2", 2300, "done") and "a forward is under way" in st.log(), "it was made once, and the wait for it is said")
    # the operator's stop, with a payment under way: the payment is made slow again from outside
    db = sqlite3.connect(os.path.join(st.wallets, "played.db"), timeout=60, isolation_level=None)
    db.execute("insert into pay values(?,?,?,?,?,?,?)", ("f" * 16, "m1", "m2", 2300, "pending", 10 ** 6, time.time()))

    def written():
        with open(os.path.join(st.wallets, "m1", "journal.gzj")) as f:
            return "hash=" + "f" * 16 in f.read()
    st.until(written, "m1's journal shows it")
    pids, before = st.leftovers(), st.log().count("a forward is under way")
    os.killpg(p.pid, signal.SIGINT)                   # as a terminal's Ctrl-C: to the whole group
    time.sleep(8)
    check(p.poll() is None and set(pids) <= set(st.leftovers()) and pending() and st.log().count("a forward is under way") > before,
          "told to stop with a payment under way, the driver holds, and all four programs run")
    db.execute("delete from pay where ref=?", ("f" * 16,))
    db.close()
    rc = p.wait(timeout=120)
    check(rc == 1 and not st.leftovers(), "it ends once nothing is under way, and its programs with it (exit %s)" % rc)
    # a start that does not bind
    made = st.paid()
    st.put(None, "unbound-host", "chan-bind-refused channel=CHANNEL")
    rc, said = st.drive()
    check(rc == 1 and "CHANNEL-NOT-TAKEN-UP: host's program said chan-bind-refused" in said and "GOOD" not in said, "the host binds no channel that held a payment: the run ends by name")
    os.remove(os.path.join(st.wallets, "unbound-host"))
    # the same at a member's start: the mark of the ended run is taken away here, which no operator can ask for
    state = st.state()
    check(state["values"].pop("ended", None) is not None, "the end of the run is saved")
    with open(os.path.join(st.out, "state.json"), "w") as f:
        json.dump(state, f)
    st.put(None, "unbound-m1", "chan-parked channel=CHANNEL at=start")
    rc, said = st.drive()
    check(rc == 1 and "CHANNEL-NOT-TAKEN-UP: m1's program said chan-parked of m1's channel" in said, "a member's program parks it: the same")
    os.remove(os.path.join(st.wallets, "unbound-m1"))
    runs = len(os.listdir(os.path.join(st.out, "PRIVATE", "logs")))
    for extra in ((), ("--gone", "m1"), ("--skip-payments",)):
        rc, said = st.drive(*extra)
        check(rc == 1 and "CHANNEL-NOT-TAKEN-UP: this run was ended" in said, "no driver takes it up again%s" % (", with %s" % extra[0] if extra else ""))
    with open(os.path.join(st.out, "RECOVERY.txt")) as f:
        check("holds such a channel's records" in f.read(), "RECOVERY.txt says how the coins come back from there")
    check(len(os.listdir(os.path.join(st.out, "PRIVATE", "logs"))) == runs and st.paid() == made and not st.leftovers(), "no program was started again, no payment made")
    unbound_lines()


def unbound_lines():
    """Each line of condition 8 at either party, held to the channels that have held a payment; no program runs."""
    scope = "ab" * 32

    def ends(who, line, paid):
        r = SP.Run.__new__(SP.Run)
        members = {n: SimpleNamespace(chan=n * 8) for n in SP.MEMBERS}
        proc = SimpleNamespace(cv=threading.Condition(), lines=["node-log start", "node-log " + line])
        r.life = SimpleNamespace(party=lambda n: SimpleNamespace(proc=proc), members=members)
        r.rec, kept = {"terms": {"scope": scope}}, {}
        r.keep, r.invoices = kept.update, lambda: {"pay-%02d" % i: ["00"] for i in paid}
        try:
            r.taken_up(who)
        except SP.Refused as e:
            return e.name == "CHANNEL-NOT-TAKEN-UP" and "ended" in kept
        return False
    for name in ("chan-bind-refused", "chan-terms-refused", "chan-index-refused", "chan-parked"):
        for who in ("host", "m2"):
            line = "%s channel=%s at=start" % (name, "m2" * 8)
            check(ends(who, line, [1]), "%s at %s, its channel has held a payment: the run ends" % (name, who))
            check(not ends(who, line, []) and not ends(who, line, [2]), "  none yet, or only another channel: it does not")
    line = "chan-index-refused c=1 epoch=0 scope=%s why=signer"
    check(ends("host", line % scope[:16], [2]) and not ends("host", line % ("cd" * 8), [2]), "a line that names a reservation alone: this factory's counts, another's does not")
    check(ends("host", "chan-parked channel=ffff at=start", [2]), "a channel the driver does not know counts")
    # an order its payer has not written down yet: SIGTERM between the two
    inv, pays, done = "ab" * 32, {}, {"terms"}
    r = SP.Run.__new__(SP.Run)
    r.rec, r.invoices = SimpleNamespace(done=lambda n: n in done), lambda: {"pay-05": [inv]}
    r.life = SimpleNamespace(parties=lambda: [SimpleNamespace(name="m1")], gone=set(), folder=lambda p: HERE, dump=lambda p: [], real=True,
                             members={"m1": SimpleNamespace(id="0" * 64)}, journal_money=lambda p, d: ({}, dict(pays)))
    check(r.under_way() == ["pay-05, perhaps ordered"], "an invoice saved that its payer's journal does not show counts as under way")
    check(r.under_way(unseen=False) == [], "  but not for longer than an order takes")
    pays[inv[:16]] = "pending"
    check(r.under_way(unseen=False) == ["payment %s of m1" % inv[:16]], "  written down, it counts until it ends")
    pays[inv[:16]] = "done"
    check(r.under_way() == [], "  and then no more")
    check(not ends("host", "chan-resumed channel=%s own_n=1" % ("m2" * 8), [1]), "a channel taken up does not end the run")


CASES = {"life": life, "stops": stops, "gone": gone, "chain": chain, "refusals": refusals, "missing": missing, "condition8": condition8}


def main():
    case, work = sys.argv[1], os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    st = Stage(work, bindir, case)
    try:
        CASES[case](st)
    finally:
        st.stop()
    if case == "life":
        planted(work, bindir, "no-funding", "refused-by-the-build", r"REFUSED-BY-THE-PROGRAM: exit-plan-refused-tree at host")
        planted(work, bindir, "lose-a-sat", "a-satoshi-short", r"STEP-FAILED|SUM-DOES-NOT-COME-OUT")
    if case == "gone":
        deaf(work, bindir)
    if case == "stops":
        doubt(work, bindir)
    return check.result("signet_pay " + case, os.path.join(work, case))


if __name__ == "__main__":
    sys.exit(main())
