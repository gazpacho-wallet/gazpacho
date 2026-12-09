#!/usr/bin/env python3
"""The Slice 1.5 signet milestone set (docs/SLICE-1.5-PLAN.md 6.3), one
milestone per run, against a chain backend of the caller's choice: a regtest
pair of our own (the dry run) or signet through the public servers of two
operators. The runbook is docs/runbooks/slice-1.5-signet.md.

    python3 -I tools/signet-milestones.py --list [--chain signet]
    python3 -I tools/signet-milestones.py --chain regtest --bitcoin-bin DIR \\
        --program BUILD/program/gazpacho-test --chain-tool BUILD/ports/chain/gz-chain-test \\
        --milestone NAME --out DIR
    python3 -I tools/signet-milestones.py --chain signet --standing-approval \\
        --program BUILD/program/gazpacho-test --chain-tool BUILD/ports/chain/gz-chain \\
        --milestone NAME --out DIR [--fund-cmd 'COMMAND {address} {sat} {change}' --change-index N]

Milestones (the plan's order, 6.1: S12 first):
  s12   S12, packages and TRUC (2.12): the package-endpoint probe on every
        server (nothing broadcast); on regtest also steps 2 and 3, a
        zero-fee version-3 parent refused alone and taken as a package.
        Step 4, a real tree step as a package, runs inside s1 --kickoff package.
  s5    S5, the host never funds (2.5): --test-never-fund; the members
        abandon the creation 36 blocks after their ack; --test-spend-coin
        spends the planned input back to the host; the members show it dead.
  s1    S1, the host recovers by its timeouts (2.1): host + 3; the root
        kickoff after burial (alone, or --kickoff package for S12 step 4);
        at tip L-1 the host's spends are refused as non-final by every
        server; at tip L they are sent and mined; the ledger balances.
  life  The full life (6.3) at host + 4: S2 at depth 2 (m1's path), S3
        (m2's own two steps), S4 (the host's sweep of the untouched branch,
        with the --test-owed refusal first).
  s2d3  S2 at depth 3, host + 9: m1's five-step path, then the host's sweep.

Each run writes, under --out: WALKTHROUGH.md (who did what, the command, the
txids printed, the tip, the UTC and US Eastern time of every step),
state.json (every step done and what it recorded), results.json, the
ledger's output, tree.txt (the host's signed tree, sweep-tree lines), and
PRIVATE/ (every party's data folder: it opens the wallets; never shared).

Chain-only steps resume: run the same command again on the same --out after
an interruption (the server's daily restart) and the driver carries on from
the last step it finished. A step with live parties (the lobby, the round,
the burial wait, S5's verdicts) does not resume; the runbook says what to do.

Fail-closed rules. On signet the driver refuses:
  - without --standing-approval (the owner's standing approval for signet
    runs and recoveries; the coordinator passes it);
  - a milestone whose coins it cannot bring back today. S2's member path is
    published from the host's held tree as a stand-in until P4 (leave-alone,
    #135/#136) is on main, and the host's deeper sweeps (E-15, H_leaf, the
    spare liquidity) need P5's recover call (#181): until both are merged and
    this driver uses them, "life" and "s2d3" run on regtest only;
  - a fee rate other than 0.1 sat/vB (the owner's rule), and any network
    but signet or regtest.
Every fee is 0.1 sat/vB. Standard library only (and the test harness in
tests/program)."""
import argparse
import datetime
import hashlib
import importlib.util
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "program"))
import gzp_harness  # noqa: E402
from gzp_harness import Proc, kill_all, passphrase_file  # noqa: E402
import lobby  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402

_spec = importlib.util.spec_from_file_location("chain_ledger", os.path.join(ROOT, "tools", "chain-ledger.py"))
ledger_mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ledger_mod)
parse_tx = ledger_mod.parse_tx

SIGNET_SERVERS = (("https://mempool.space/signet/api", "mempool.space"),
                  ("https://blockstream.info/signet/api", "blockstream.info"))
FEE_RATE_SAT_KVB = 100        # 0.1 sat/vB: the owner's rule, and T1's tree rate
CHANNEL_SAT = 10000           # integration F14: a host + 3 factory fits one 0.001 coin
LIFETIME, WINDDOWN = 144, 36  # T1: E = the tip at the begin + 180
BURIAL = 3                    # B
DEADLINE_BLOCKS = 36          # the members' funding deadline after their ack
OP_RETURN_CHILD = "6a04677a7037"
P2A = "51024e73"
ANCHOR_SAT = 240
UA = {"User-Agent": "gazpacho-test"}


# ---------------------------------------------------------------- milestones

class Milestone:
    def __init__(self, name, members, fund_sat, signet_ready, why, about):
        self.name, self.members, self.fund_sat = name, members, fund_sat
        self.signet_ready, self.why, self.about = signet_ready, why, about


MILESTONES = {
    "s12": Milestone("s12", 0, 0, True, "", "S12 probe (regtest: and steps 2-3)"),
    "s5": Milestone("s5", 3, 100000, True, "", "S5 never funded, host + 3"),
    "s1": Milestone("s1", 3, 100000, True, "", "S1 host timeout recovery, host + 3"),
    "life": Milestone("life", 4, 150000, False,
                      "the member path is a stand-in until P4 (#135, #136) and the deeper sweeps need P5 (#181)",
                      "full life host + 4: S2 depth 2, S3, S4"),
    "s2d3": Milestone("s2d3", 9, 350000, False,
                      "the member path is a stand-in until P4 (#135, #136) and the deeper sweeps need P5 (#181)",
                      "S2 depth 3, host + 9"),
}


# ---------------------------------------------------------------- record keeping

def utc_now():
    return datetime.datetime.now(datetime.timezone.utc)


def eastern(t):
    """US Eastern time without a time-zone database: EDT from the second Sunday of March 2:00
    to the first Sunday of November 2:00 (local), else EST."""
    y = t.year

    def sunday(month, nth):
        d = datetime.datetime(y, month, 1, tzinfo=datetime.timezone.utc)
        d += datetime.timedelta(days=(6 - d.weekday()) % 7 + 7 * (nth - 1))
        return d
    start = sunday(3, 2) + datetime.timedelta(hours=7)    # 2:00 EST = 07:00 UTC
    end = sunday(11, 1) + datetime.timedelta(hours=6)     # 2:00 EDT = 06:00 UTC
    dst = start <= t < end
    return (t - datetime.timedelta(hours=4 if dst else 5)).strftime("%Y-%m-%d %H:%M ") + ("EDT" if dst else "EST")


class Record:
    """WALKTHROUGH.md (the written walkthrough, plan 5.1's form) and state.json (resume)."""

    def __init__(self, out):
        self.out = out
        self.path = os.path.join(out, "state.json")
        self.state = {"steps": {}, "values": {}}
        if os.path.exists(self.path):
            with open(self.path) as f:
                self.state = json.load(f)
        self.failures = []

    def save(self):
        tmp = self.path + ".tmp"
        with open(tmp, "w") as f:
            json.dump(self.state, f, indent=2, sort_keys=True)
        os.replace(tmp, self.path)

    def log(self, who, what, tip=None):
        t = utc_now()
        line = "- %s UTC (%s)%s **%s**: %s" % (t.strftime("%Y-%m-%d %H:%M:%S"), eastern(t),
                                             "" if tip is None else ", tip %d," % tip, who, what)
        print(line, flush=True)
        with open(os.path.join(self.out, "WALKTHROUGH.md"), "a") as f:
            f.write(line + "\n")

    def check(self, cond, what):
        self.log("check", ("ok: " if cond else "FAIL: ") + what)
        if not cond:
            self.failures.append(what)
        return cond

    def done(self, step):
        return step in self.state["steps"]

    def finish(self, step, **values):
        self.state["steps"][step] = utc_now().strftime("%Y-%m-%dT%H:%M:%SZ")
        self.state["values"].update(values)
        self.save()

    def __getitem__(self, k):
        return self.state["values"][k]

    def get(self, k, d=None):
        return self.state["values"].get(k, d)


# ---------------------------------------------------------------- chain backends

def http(url, data=None, ctype="text/plain", timeout=30):
    """(status, body text). Loopback http or https only (callers pass their own servers)."""
    req = urllib.request.Request(url, data=data.encode() if data is not None else None,
                                 headers=dict(UA, **({"Content-Type": ctype} if data is not None else {})))
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read().decode(errors="replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace")


class Backend:
    """What a milestone asks of the chain. Subclasses give servers, tip moves and payments."""
    name = "?"
    servers = ()

    def esplora(self, server, path):
        return http(server + path)

    def tip(self):
        tips = []
        for s, _ in self.servers:
            st, body = self.esplora(s, "/blocks/tip/height")
            if st != 200:
                raise RuntimeError("%s: tip answered %d" % (s, st))
            tips.append(int(body))
        return min(tips)   # the lowest tip any server shows: a height is reached when all agree

    def raw(self, txid):
        answers = set()
        for s, _ in self.servers:
            st, body = self.esplora(s, "/tx/%s/hex" % txid)
            if st == 200:
                answers.add(body.strip())
        return answers.pop() if len(answers) == 1 else None

    def confirmations(self, txid):
        """The fewest confirmations any server shows (0 when one of them has it unconfirmed or not at all)."""
        tip, low = self.tip(), None
        for s, _ in self.servers:
            st, body = self.esplora(s, "/tx/%s/status" % txid)
            n = 0
            if st == 200:
                j = json.loads(body)
                if j.get("confirmed"):
                    n = tip - j["block_height"] + 1
            low = n if low is None else min(low, n)
        return low or 0

    def outspend(self, txid, vout):
        st, body = self.esplora(self.servers[0][0], "/tx/%s/outspend/%d" % (txid, vout))
        return json.loads(body) if st == 200 else None

    def broadcast(self, raw):
        """POST /tx to every server: [(operator, accepted, answer)]."""
        res = []
        for s, op in self.servers:
            st, body = http(s + "/tx", raw)
            res.append((op, st == 200, body.strip()[:300]))
        return res

    def chain_tool(self, tool, *cmd):
        a = [tool] + self.tool_args() + list(cmd)
        r = subprocess.run(a, capture_output=True, text=True, timeout=300)
        return r.returncode, r.stdout + r.stderr


class RegtestBackend(Backend):
    """Two peered Bitcoin Core regtest nodes: alpha at a 0.1 sat/vB relay floor (Core 29.1's default)
    and beta at 1 sat/vB (older servers'), each behind its own Esplora look-alike with the package
    endpoint, named as two operators: what the programs see on signet, mined at will."""
    name = "regtest"

    def __init__(self, bindir, work, rec):
        self.rec, self.nodes, self.shims, self.net = rec, [], [], None
        try:
            self.nodes.append(rk.Node(bindir, work, "alpha", floor=0.1))
            self.nodes.append(rk.Node(bindir, work, "beta", floor=1))
            self.net = rk.Net(self.nodes)
            self.shims.append(rk.Shim(self.nodes[0], name="alpha", host="127.0.0.1",
                                      log=os.path.join(work, "esplora-alpha.log")))
            self.shims.append(rk.Shim(self.nodes[1], name="beta", host="localhost",
                                      log=os.path.join(work, "esplora-beta.log")))
            self.net.mine(101)
        except BaseException:
            self.stop()
            raise
        self.servers = tuple((s.url, s.operator) for s in self.shims)
        self.node = self.nodes[0]

    def program_args(self):
        a = ["--test-regtest", "--chain-poll-ms", "250"]
        for s in self.shims:
            a += s.chain_args()
        return a

    def fast_args(self):
        return ["--test-sign-tick-ms", "100"]

    def tool_args(self):
        a = ["--test-regtest"]
        for url, op in self.servers:
            a += ["--server", url, "--operator", op]
        return a

    def mine(self, n=1):
        self.net.mine(n)
        time.sleep(0.5)

    def wait_tip(self, h, why):
        while self.net.tip() < h:
            self.mine(min(50, h - self.net.tip()))

    def wait_conf(self, txid, n, why, timeout=120):
        end = time.time() + timeout
        while time.time() < end:
            if self.confirmations(txid) >= n:
                return True
            self.mine(1)
        return False

    def wait_until(self, cond, why, timeout=180, step=2):
        """A block every `step` seconds until cond() holds."""
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return True
            self.mine(1)
            time.sleep(step)
        return cond()

    def pay(self, address, sat):
        txid = self.node.rpc("sendtoaddress", address=address, amount="%.8f" % (sat / 1e8), fee_rate=0.1,
                             wallet="miner")
        self.mine(1)
        tx = parse_tx(bytes.fromhex(self.raw(txid)))
        vout = [i for i, o in enumerate(tx["outputs"]) if o["value"] == sat]
        return txid, vout[0], tx["outputs"][vout[0]]["script"]

    def stop(self):
        for s in self.shims:
            s.stop()
        if self.net is not None:
            self.net.stop()
        else:
            for n in self.nodes:
                n.stop()


class SignetBackend(Backend):
    """Signet through the public servers of two operators. Moves no coin by itself."""
    name = "signet"
    servers = SIGNET_SERVERS

    def __init__(self, out, rec, fund_cmd, change_index, poll_s):
        self.out, self.rec, self.fund_cmd, self.change, self.poll_s = out, rec, fund_cmd, change_index, poll_s

    def program_args(self):
        a = ["--network", "signet"]
        for url, op in self.servers:
            a += ["--chain-url", url, "--chain-operator", op]
        return a

    def fast_args(self):
        return []

    def tool_args(self):
        return ["--network", "signet"]

    def wait_tip(self, h, why):
        last = 0
        while True:
            try:
                t = self.tip()
            except Exception as e:  # noqa: BLE001 - a server that fails is asked again
                self.rec.log("driver", "tip read failed (%s); again in %d s" % (e, self.poll_s))
                t = -1
            if t >= h:
                return
            if time.time() - last > 1800:
                self.rec.log("driver", "waiting for tip %d (%s); now %d, about %d min" % (h, why, t, (h - t) * 10), t)
                last = time.time()
            time.sleep(self.poll_s)

    def wait_conf(self, txid, n, why, timeout=6 * 3600):
        end = time.time() + timeout
        while time.time() < end:
            try:
                if self.confirmations(txid) >= n:
                    return True
            except Exception as e:  # noqa: BLE001
                self.rec.log("driver", "status read failed: %s" % e)
            time.sleep(self.poll_s)
        return False

    def wait_until(self, cond, why, timeout=12 * 3600, step=None):
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return True
            time.sleep(self.poll_s)
        return cond()

    def pay(self, address, sat):
        """FUND-REQUEST-<address>.txt, then --fund-cmd once if given, then wait for the coin on both servers."""
        path = os.path.join(self.out, "FUND-REQUEST.txt")
        with open(path, "a") as f:
            f.write("Pay %d sat (%.8f signet BTC) at 0.1 sat/vB to %s; log it in FUNDS.md\n" % (sat, sat / 1e8, address))
        self.rec.log("driver", "FUND REQUEST: pay %d sat at 0.1 sat/vB to %s (written to FUND-REQUEST.txt)" % (sat, address))
        if self.fund_cmd:
            if "{change}" in self.fund_cmd and self.change is None:
                raise RuntimeError("--fund-cmd names {change}: give --change-index (FUNDS.md: the next unused one)")
            argv = [a.replace("{address}", address).replace("{sat}", str(sat)).replace("{change}", str(self.change))
                    for a in shlex.split(self.fund_cmd)]
            r = subprocess.run(argv, capture_output=True, text=True, timeout=600)
            txids = re.findall(r"\b[0-9a-f]{64}\b", r.stdout)
            self.rec.log("driver", "funding command exit %d, txid %s" % (r.returncode, txids[-1] if txids else "none"))
            if r.returncode != 0:
                raise RuntimeError("the funding command failed")
        while True:
            seen = []
            for s, _ in self.servers:
                st, body = self.esplora(s, "/address/%s/utxo" % address)
                ok = [u for u in json.loads(body) if u["status"]["confirmed"] and u["value"] == sat] if st == 200 else []
                seen.append(ok)
            if all(seen) and seen[0][0]["txid"] == seen[1][0]["txid"]:
                u = seen[0][0]
                tx = parse_tx(bytes.fromhex(self.raw(u["txid"])))
                return u["txid"], u["vout"], tx["outputs"][u["vout"]]["script"]
            time.sleep(self.poll_s)

    def stop(self):
        pass


# ---------------------------------------------------------------- the parties

class World(lobby.World):
    """lobby.World over a backend, its folders kept under PRIVATE/ (never wiped: a run resumes)."""

    def __init__(self, exe, private, chain):
        self.exe, self.work, self.chain = exe, private, chain
        self.logs = os.path.join(private, "logs")
        os.makedirs(self.logs, exist_ok=True)
        self.procs, self.port, self.hkey, self.runs = [], lobby.free_port(), None, {}

    def args(self, who, role):
        a = [self.exe, "--data-dir", os.path.join(self.work, who), "--role", role, "--name", who]
        a += self.chain.program_args() + ["--no-interface", "--test-engines", "0", "--test-commands"]
        if role == "host":
            a += ["--listen", "127.0.0.1:%d" % self.port, "--max-per-address", "0"]
        else:
            a += ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%d" % (self.hkey, self.port)]
        return a

    def _start(self, who, role, extra):
        self.runs[who] = self.runs.get(who, 0) + 1
        p = Proc("%s-%d" % (who, self.runs[who]), self.args(who, role) + list(extra), self.logs, stdin=True)
        self.procs.append(p)
        return p

    def host_tool(self, *extra, folder=None, timeout=300):
        a = self.args("host", "host")
        if folder:
            a[a.index("--data-dir") + 1] = folder
        a += ["--test-passphrase-file", passphrase_file(), "--test-kdf-floor"] + list(extra)
        r = subprocess.run(a, capture_output=True, text=True, timeout=timeout)
        return r.returncode, r.stdout + r.stderr

    def host_address(self):
        _, out = self.host_tool("--check-chain")
        m = re.search(r"first-address=((?:tb1|bcrt1)[a-z0-9]+)", out)
        return m.group(1) if m else None

    def sweep(self, height, *extra):
        """gazpacho-test --test-sweep on a fresh copy of the host's folder (opening a journal can write)."""
        copy = os.path.join(self.work, "host-copy")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(os.path.join(self.work, "host"), copy, symlinks=True)
        rc, out = self.host_tool("--test-sweep", str(height), *extra, folder=copy)
        shutil.rmtree(copy, ignore_errors=True)
        kv = lambda ln: dict(x.split("=", 1) for x in ln.split()[1:] if "=" in x)  # noqa: E731
        lines = out.splitlines()
        o = {k: [kv(ln) for ln in lines if ln.startswith("sweep-" + k + " ")] for k in ("round", "tree", "refused", "spend")}
        o["error"] = [ln for ln in lines if ln.startswith("sweep-error")] + (["exit %d" % rc] if rc else [])
        o["lines"] = [ln for ln in lines if ln.startswith("sweep-")]
        return o


def make_terms(hkey, n):
    t = slice1.Terms(hkey, 1800, target=n, minimum=n, lifetime=LIFETIME)
    t.outer = lobby.tlv(*[(k, v if k != 30 else CHANNEL_SAT.to_bytes(8, "big")) for k, v in lobby.parse_tlv(t.outer)])
    t.scope = lobby.th("gazpacho/terms/outer", t.outer)
    t.current = lobby.tlv(*[(k, t.scope if k == 2 else v) for k, v in lobby.parse_tlv(t.current)])
    t.tag = t.scope[:4].hex()
    return t


def form(ctx, n, fund_sat, host_extra=(), live=True):
    """The lobby, the round and (live) the burial: S1 step 1. Returns (world, host, members, terms).
    Parties stay up; the caller stops them."""
    rec, chain = ctx.rec, ctx.chain
    if rec.get("form_started") and not rec.done("form"):
        raise RuntimeError("the lobby step was interrupted (it has live parties and does not resume): "
                           "see the runbook, 'A step with live parties was interrupted'")
    w = World(ctx.program, ctx.private, chain)
    addr = w.host_address()
    if not rec.check(addr is not None, "the host's first receive address"):
        raise RuntimeError("no host address")
    rec.finish("address", host_address=addr, form_started=True)
    rec.log("driver", "host wallet made; its first receive address is %s" % addr)
    coin = chain.pay(addr, fund_sat)
    rec.finish("paid", coin="%s:%d" % coin[:2], coin_sat=fund_sat, coin_script=coin[2])
    rec.log("driver", "the host's coin %s:%d, %d sat, confirmed" % (coin[0], coin[1], fund_sat), chain.tip())
    h = w.host(*(list(host_extra) + chain.fast_args()))
    if not rec.check(lobby.started(h) and w.hkey is not None, "the host starts"):
        raise RuntimeError("the host did not start")
    rec.check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % fund_sat, timeout=ctx.slow(60, 900)) is not None,
              "the host's wallet port finds its coin")
    t = make_terms(w.hkey, n)
    w.open(h, t)
    rec.check(h.wait_for(r"slot-opened scope=%s .*role=host" % t.tag, timeout=60) is not None,
              "the host opens a lobby on T1 (lifetime %d, wind-down %d, channel %d sat, 0.1 sat/vB)" % (LIFETIME, WINDDOWN, CHANNEL_SAT))
    names = ["m%d" % i for i in range(1, n + 1)]
    ms = {k: w.member(k, "--member-signing", "auto", *chain.fast_args()) for k in names}
    rec.check(all(lobby.started(p) for p in ms.values()), "%d members start" % n)
    for k in names:
        w.join(ms[k], t)
    if not rec.check(lobby.state(h, t, "host", slice1.FUNDING, timeout=ctx.slow(300, 1800)), "the round is signed: Funding"):
        r = h.wait_for(r"wallet-plan-refused coins=(\d+) amount=(\d+)", timeout=1)
        raise RuntimeError("the round was not signed%s" % (": the funding needs %s sat" % r.group(2) if r else ""))
    begin = chain.tip()
    rec.finish("signed", begin_tip=begin, tag=t.tag)
    rec.log("host + %d" % n, "every member acked; the round is signed (tip at the begin %d, so E = %d)" % (begin, begin + LIFETIME + WINDDOWN), begin)
    if live:
        f = h.wait_for(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", timeout=300)
        if not rec.check(f is not None, "the host broadcasts the funding"):
            raise RuntimeError("no funding")
        rec.log("host", "funding broadcast, txid %s" % f.group(1), chain.tip())
        procs = [h] + list(ms.values())
        ok = chain.wait_until(lambda: all(slice1.live(p, t) for p in procs), "the funding buried",
                              timeout=ctx.slow(120, 4 * 3600), step=2)
        if not rec.check(ok, "buried: the host and every member Live, each by its own chain view"):
            raise RuntimeError("not Live")
        rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=[234]" % t.tag) for p in procs),
                  "nobody judged it abandoned, dead or late")
        lobby.check = rec.check
        w.clean("form")
        rec.finish("form", funding_txid=f.group(1))
        rec.log("everyone", "Live", chain.tip())
    return w, h, ms, t


# ---------------------------------------------------------------- broadcasting

def anchor_child(ptxid, anchor_vout):
    """The 65-byte anchor-only child (exit.md 5.2): the anchor in, a zero-value OP_RETURN out."""
    raw = rk.ser_tx(3, [(ptxid, anchor_vout, 0xFFFFFFFD)], [(0, OP_RETURN_CHILD)])
    return raw, parse_tx(bytes.fromhex(raw))["txid"]


def publish(ctx, raw, label, package=False):
    """Alone to every server; if none takes it (or package=True) and it carries a P2A last, as a
    package with its anchor-only child through gz-chain. Returns {'txid', 'how', 'child'}."""
    rec, chain = ctx.rec, ctx.chain
    tx = parse_tx(bytes.fromhex(raw))
    txid = tx["txid"]
    anchored = tx["version"] == 3 and tx["outputs"][-1]["script"] == P2A
    if not package:
        res = chain.broadcast(raw)
        rec.log("driver", "%s %s sent alone: %s" % (label, txid, "; ".join("%s %s (%s)" % (op, "accepted" if ok else "refused", a[:120])
                                                                          for op, ok, a in res)), chain.tip())
        if any(ok for _, ok, _ in res):
            return {"txid": txid, "how": "alone", "child": None, "answers": res}
        if not anchored:
            return {"txid": txid, "how": "refused", "child": None, "answers": res}
    if not anchored:
        raise RuntimeError("%s has no anchor: it cannot go as a package" % label)
    child, ctxid = anchor_child(txid, len(tx["outputs"]) - 1)
    rc, out = chain.chain_tool(ctx.chain_tool, "package", raw, child)
    with open(os.path.join(ctx.out, "gz-chain.log"), "a") as f:
        f.write("$ gz-chain package %s.. %s..\n%s(exit %d)\n\n" % (raw[:16], child[:16], out, rc))
    rec.log("driver", "%s %s sent as a package with its anchor-only child %s: gz-chain exit %d" % (label, txid, ctxid, rc), chain.tip())
    return {"txid": txid, "how": "package" if rc == 0 else "refused", "child": ctxid if rc == 0 else None, "answers": out[-600:]}


def ledger(ctx, args, name):
    """tools/chain-ledger.py against the backend's servers; its output kept under --out."""
    a = [sys.executable, "-I", os.path.join(ROOT, "tools", "chain-ledger.py")]
    for url, _ in ctx.chain.servers:
        a += ["--server", url]
    a += list(args)
    r = subprocess.run(a, capture_output=True, text=True, timeout=600)
    with open(os.path.join(ctx.out, "ledger-%s.txt" % name), "w") as f:
        f.write("$ %s\n%s%s\nexit %d\n" % (" ".join(x if len(x) < 80 else x[:40] + "..." for x in a[3:]), r.stdout, r.stderr, r.returncode))
    return r.returncode, r.stdout + r.stderr


# ---------------------------------------------------------------- S12

def run_s12(ctx):
    rec, chain = ctx.rec, ctx.chain
    rc, out = chain.chain_tool(ctx.chain_tool, "package", "--probe")
    with open(os.path.join(ctx.out, "gz-chain.log"), "a") as f:
        f.write("$ gz-chain package --probe\n%s(exit %d)\n\n" % (out, rc))
    present = len(re.findall(r"present: HTTP 400", out))
    rec.log("driver", "S12 1: package endpoint probe: %d of %d servers answer 400 (present); nothing broadcast"
            % (present, len(chain.servers)), chain.tip())
    rec.check(rc == 0, "S12 1: every server said whether it has a package endpoint")
    rec.finish("probe", package_servers=present)
    if chain.name != "regtest":
        rec.log("driver", "S12 2 and 3 (a zero-fee parent from a host coin) need a host-wallet builder: not run on "
                "signet (runbook, S12); step 4 runs in s1 --kickoff package")
        return
    coins = rk.Coins(chain.net)
    coins.split(2, 100000)
    p, c, pt, ct = rk.truc_package(coins)
    res = chain.broadcast(p)
    rec.check(not any(ok for _, ok, _ in res) and all("min relay fee not met" in a for _, _, a in res),
              "S12 2: the zero-fee version-3 parent alone is refused by both servers for its fee")
    rc, out = chain.chain_tool(ctx.chain_tool, "package", p, c)
    rec.check(rc == 0, "S12 3: the parent with its anchor-only child is taken as a package")
    chain.mine(1)
    rec.check(chain.confirmations(pt) >= 1 and chain.confirmations(ct) >= 1, "S12 3: parent %s and child mined" % pt[:16])
    rec.finish("package", package_parent=pt, package_child=ct)


# ---------------------------------------------------------------- S5

def run_s5(ctx):
    rec, chain, m = ctx.rec, ctx.chain, ctx.m
    if rec.done("s5-spent"):
        w = World(ctx.program, ctx.private, chain)
    else:
        if rec.get("form_started"):
            raise RuntimeError("S5's live part was interrupted: see the runbook, 'A step with live parties was interrupted'")
        w, h, ms, t = form(ctx, m.members, m.fund_sat, host_extra=("--test-never-fund",), live=False)
        try:
            held = h.wait_for(r"test-never-fund held txid=([0-9a-f]{64})", timeout=120)
            if not rec.check(held is not None, "S5 2: the host holds the signed funding (--test-never-fund)"):
                raise RuntimeError("no held funding")
            ack = rec["begin_tip"]
            rec.log("host", "funding %s signed and held, never broadcast" % held.group(1), chain.tip())
            members = list(ms.values())
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=3" % t.tag) for p in members),
                                  "the members' funding deadline", timeout=ctx.slow(180, 10 * 3600))
            rec.check(ok, "S5 3: every member shows the creation abandoned (deadline: tip at the ack %d + %d)" % (ack, DEADLINE_BLOCKS))
            rec.check(chain.tip() >= ack + DEADLINE_BLOCKS - 1, "S5 3: not before the deadline (tip %d)" % chain.tip())
            rec.check(chain.raw(held.group(1)) is None, "S5: the funding was never on chain or in a mempool")
            h.stop()
            o = w.host_tool("--test-spend-coin", "%s:%d:%s" % (rec["coin"], rec["coin_sat"], rec["coin_script"]),
                            "--test-never-fund")[1]
            b = re.search(r"spend-coin-broadcast txid=([0-9a-f]{64}) outcome=(\S+)", o)
            tx = re.search(r"spend-tx amount=(\d+) fee=(\d+) out=(\d+) vsize=(\d+) tx=([0-9a-f]+)", o)
            if not rec.check(b is not None and tx is not None and b.group(2) == "accepted",
                             "S5 4: the host spends the planned input to itself (%s)" % (b.group(0) if b else o[-200:])):
                raise RuntimeError("spend refused")
            rec.log("host", "spend of the funding's input: txid %s, fee %s sat, %s vB" % (b.group(1), tx.group(2), tx.group(4)), chain.tip())
            rec.finish("s5-spent", spend_txid=b.group(1), spend_out=int(tx.group(3)), spend_fee=int(tx.group(2)),
                       held_funding=held.group(1))
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=2" % t.tag) for p in members),
                                  "the spend buried", timeout=ctx.slow(180, 4 * 3600))
            rec.check(ok, "S5 4: once the spend is buried every member shows the creation dead")
            rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in members + [h]),
                      "S5: nobody judged it Live")
            lobby.check = rec.check
            w.clean("S5")
        finally:
            w.stop()
            kill_all(w.procs)
    chain.wait_conf(rec["spend_txid"], BURIAL, "the spend buried")
    sp = parse_tx(bytes.fromhex(chain.raw(rec["spend_txid"])))
    rec.check([(i["prev_txid"], i["prev_vout"]) for i in sp["inputs"]] == [tuple_coin(rec["coin"])],
              "S5: the spend's one input is the planned funding's input")
    a = ["--no-tree", "--funding", str(rec["coin_sat"]), "--expect", "fees=%d" % rec["spend_fee"]]
    for o in sp["outputs"]:
        a += ["--group", "host=" + o["script"]]
    a += ["--expect", "host=%d" % rec["spend_out"], rec["spend_txid"]]
    rc, out = ledger(ctx, a, "s5")
    rec.check(rc == 0, "S5 ledger: coin %d = fee %d + %d back to the host, from the chain alone"
              % (rec["coin_sat"], rec["spend_fee"], rec["spend_out"]))
    rec.finish("ledger")


def tuple_coin(s):
    t, v = s.split(":")
    return (t, int(v))


# ---------------------------------------------------------------- S1, life, S2 at depth 3

def formed_factory(ctx):
    """form() once, then every party stopped (X-7: a stopped member is the normal case); the host's
    signed tree written to tree.txt."""
    rec, chain, m = ctx.rec, ctx.chain, ctx.m
    w = World(ctx.program, ctx.private, chain)
    if not rec.done("form"):
        w, h, ms, t = form(ctx, m.members, m.fund_sat)
        w.stop()
        kill_all(w.procs)
        rec.log("everyone", "every party stopped (members are owed nothing)", chain.tip())
    if not rec.done("tree"):
        o = w.sweep(chain.tip())
        if not rec.check(not o["error"] and len(o["round"]) == 1 and o["tree"],
                         "the host's tool reads one funded round and its signed tree (%s)" % o["error"][:2]):
            raise RuntimeError("no tree")
        with open(os.path.join(ctx.out, "tree.txt"), "w") as f:
            f.write("# the host's signed tree (gazpacho-test --test-sweep), one line per transaction\n")
            for ln in o["lines"]:
                if ln.startswith("sweep-tree ") or ln.startswith("sweep-round "):
                    f.write(ln + "\n")
        rnd = o["round"][0]
        tree = {int(x["node"]): {k: x[k] for k in ("parent", "vout", "kind", "depth", "first", "count", "cltv", "txid", "vsize", "tx")}
                for x in o["tree"]}
        rec.finish("tree", funding=rnd["funding"], amount=int(rnd["amount"]), tree=tree)
        rec.log("host", "factory %s, %s sat in the factory output; %d tree transactions held" % (rnd["funding"], rnd["amount"], len(tree)))
    return w


def tree(rec):
    return {int(k): v for k, v in rec["tree"].items()}


def publish_root(ctx, w, package):
    rec, chain = ctx.rec, ctx.chain
    if rec.done("root"):
        return
    tr = tree(rec)
    r = publish(ctx, tr[0]["tx"], "root kickoff", package=package)
    if not rec.check(r["how"] in ("alone", "package") and r["txid"] == tr[0]["txid"],
                     "the root kickoff %s is the held tree's and a server took it (%s)" % (r["txid"], r["how"])):
        raise RuntimeError("root kickoff not taken")
    rec.check(chain.wait_conf(r["txid"], 1, "the root kickoff"), "the root kickoff confirms")
    rec.finish("root", root_how=r["how"], root_child=r["child"], root_alone_answers=r.get("answers") if r["how"] == "alone" else None)


def path_of(tr, member):
    """The nodes from the root to member's leaf (member counted from 1), in order."""
    mine = [i for i, x in tr.items() if int(x["first"]) < member <= int(x["first"]) + int(x["count"])]
    parents = {int(tr[i]["parent"]) for i in mine}
    leaf = [i for i in mine if i not in parents]
    if len(leaf) != 1:
        raise RuntimeError("member %d: %d leaves in the held tree" % (member, len(leaf)))
    leaf = leaf[0]
    p = [leaf]
    while int(tr[p[-1]]["parent"]) >= 0:
        p.append(int(tr[p[-1]]["parent"]))
    return p[::-1]


def publish_path(ctx, member, label):
    """S2 step 3 (stand-in until P4): m's path, one level per block, each step alone if a server takes
    it, otherwise as a package; skips a step already confirmed (U-2). Records blocks per step (A)."""
    rec, chain = ctx.rec, ctx.chain
    key = "path-%s" % label
    if rec.done(key):
        return
    tr = tree(rec)
    steps = []
    for i in path_of(tr, member):
        x = tr[i]
        if chain.confirmations(x["txid"]) >= 1:
            rec.log("m%d" % member, "%s node %d (%s) already confirmed: skipped" % (label, i, x["txid"][:16]), chain.tip())
            steps.append({"node": i, "txid": x["txid"], "how": "already"})
            continue
        t0, tries = chain.tip(), 0
        while True:
            r = publish(ctx, x["tx"], "m%d step node %d" % (member, i))
            if r["how"] != "refused":
                break
            # a relative lock not yet met (non-BIP68-final): one more block, then again
            tries += 1
            if tries > 200 or "non-BIP68-final" not in json.dumps(r.get("answers")):
                raise RuntimeError("step node %d refused: %s" % (i, json.dumps(r.get("answers"))[:400]))
            chain.wait_tip(chain.tip() + 1, "a relative lock")
        if not rec.check(chain.wait_conf(x["txid"], 1, "a path step"), "%s node %d confirms" % (label, i)):
            raise RuntimeError("step did not confirm")
        st = json.loads(chain.esplora(chain.servers[0][0], "/tx/%s/status" % x["txid"])[1])
        steps.append({"node": i, "txid": x["txid"], "how": r["how"], "child": r["child"], "sent_tip": t0,
                      "blocks": st["block_height"] - t0})
        rec.log("m%d" % member, "%s node %d (depth %s) %s confirmed in block %d, %d block(s) after first sent (%s)"
                % (label, i, x["depth"], x["txid"], st["block_height"], st["block_height"] - t0, r["how"]), chain.tip())
    rec.finish(key, **{key: steps})


def host_root_sweep(ctx, w, owed_check=None):
    """The host's spends of the root outputs (E-5 INTERIM): at tip L-1 refused by the tool and, built
    anyway, by every server as non-final; at tip L sent; only outputs not already spent."""
    rec, chain = ctx.rec, ctx.chain
    tr = tree(rec)
    kids = [i for i, x in tr.items() if int(x["parent"]) == 0]
    L = max(int(tr[i]["cltv"]) for i in kids)
    root = tr[0]["txid"]
    unspent = lambda i: not (chain.outspend(root, int(tr[i]["vout"])) or {}).get("spent")  # noqa: E731
    if not rec.done("early"):
        chain.wait_tip(L - 1, "the host's timeout height L - 1")
        o = w.sweep(L - 1)
        rec.check(sorted(int(x["node"]) for x in o["refused"] if x.get("why") == "not-yet") == sorted(kids) and not o["spend"],
                  "at tip %d = L - 1 the host's tool refuses every root-output spend (not yet)" % (L - 1))
        if owed_check:
            o2 = w.sweep(L, "--test-owed", str(owed_check))
            owed = [int(x["node"]) for x in o2["refused"] if x.get("why") == "owed"]
            rec.check(len(owed) == 1 and str(owed[0]) not in [x["node"] for x in o2["spend"]],
                      "S4: with member %d owed (--test-owed) the output above it is refused (node %s)" % (owed_check, owed))
        f = w.sweep(L - 1, "--test-sweep-force")
        for x in f["spend"]:
            if not unspent(int(x["node"])):
                continue
            res = chain.broadcast(x["tx"])
            rec.check(not any(ok for _, ok, _ in res) and all("non-final" in a for _, _, a in res),
                      "at tip L - 1 every server refuses the host's spend of node %s as non-final (%s)"
                      % (x["node"], "; ".join(a[:60] for _, _, a in res)))
        rec.finish("early", L=L)
    if not rec.done("sweep"):
        chain.wait_tip(L, "the host's timeout height L")
        o = w.sweep(L)
        rec.check(not o["error"] and not o["refused"], "at tip L = %d the tool builds every root-output spend" % L)
        sent = []
        for x in o["spend"]:
            i = int(x["node"])
            if not unspent(i):
                rec.log("host", "root output %s (node %d) already spent by a member's path: not swept" % (x["vout"], i))
                continue
            res = chain.broadcast(x["tx"])
            txid = parse_tx(bytes.fromhex(x["tx"]))["txid"]
            rec.check(any(ok for _, ok, _ in res), "the host's spend of node %d is taken (%s)" % (i, txid))
            sent.append({"node": i, "txid": txid, "out": int(x["out"]), "fee": int(x["fee"]), "locktime": int(x["locktime"])})
            rec.log("host", "timeout spend of root output %s: %s, %s sat back, fee %s, lock time %s"
                    % (x["vout"], txid, x["out"], x["fee"], x["locktime"]), chain.tip())
        rec.finish("sweep", sweeps=sent)
    for s in rec["sweeps"]:
        rec.check(chain.wait_conf(s["txid"], BURIAL, "the sweep buried"), "the host's spend %s is buried (%d blocks)" % (s["txid"][:16], BURIAL))
        st = json.loads(chain.esplora(chain.servers[0][0], "/tx/%s/status" % s["txid"])[1])
        rec.check(st["block_height"] >= s["locktime"] + 1, "it was mined from block L + 1 (block %d)" % st["block_height"])


def host_script(ctx):
    """The host's first receive address's script: the sweep's own output (the tool pays it)."""
    s = ctx.rec["sweeps"]
    return parse_tx(bytes.fromhex(ctx.chain.raw(s[0]["txid"])))["outputs"][0]["script"] if s else None


def run_ledger(ctx, standin):
    rec = ctx.rec
    if rec.done("ledger"):
        return
    back = sum(s["out"] for s in rec["sweeps"])
    ftxid, fvout = tuple_coin(rec["funding"])
    ftx = parse_tx(bytes.fromhex(ctx.chain.raw(ftxid)))
    change = [o for i, o in enumerate(ftx["outputs"]) if i != fvout]
    rec.check([(i["prev_txid"], i["prev_vout"]) for i in ftx["inputs"]] == [tuple_coin(rec["coin"])]
              and ftx["outputs"][fvout]["value"] == rec["amount"],
              "the funding spends the host's one coin; its factory output holds %d sat" % rec["amount"])
    # Money in is the host's coin; the funding's other output is the host's change, left in its wallet.
    a = ["--follow", rec["funding"], "--funding", str(rec["coin_sat"]), "--tree-file", os.path.join(ctx.out, "tree.txt"),
         "--min-conf", str(BURIAL), "--group", "host=" + host_script(ctx), "--expect", "host=%d" % back]
    for o in change:
        a += ["--group", "change=" + o["script"]]
    if change:
        a += ["--expect", "change=%d" % sum(o["value"] for o in change)]
    rec.state["values"]["change_sat"] = sum(o["value"] for o in change)
    if standin:
        # Stand-in only (regtest): the deeper outputs wait for P5's sweeps; they are listed, not lost.
        a.append("--allow-unnamed")
    rc, out = ledger(ctx, a, ctx.m.name)
    left = re.findall(r"^\s*(\S+)\s+left\s+(\d+)", out, re.M)
    rec.check(rc == 0, "ledger: funding output %d sat = tree fees + anchors + the host's spends' fees + %d sat back, "
              "from both servers' confirmed transactions alone (%s)" % (rec["amount"], back, out.strip().splitlines()[-1][:160] if out.strip() else ""))
    rec.finish("ledger", ledger_left=left)


def run_s1(ctx):
    w = formed_factory(ctx)
    publish_root(ctx, w, package=ctx.args.kickoff == "package")
    host_root_sweep(ctx, w)
    run_ledger(ctx, standin=False)
    if ctx.args.kickoff == "package":
        ctx.rec.check(bool(ctx.rec["root_child"]), "S12 4: the root kickoff went as a package with its anchor-only child")


def run_life(ctx):
    w = formed_factory(ctx)
    ctx.rec.log("note", "stand-in: m1's and m2's paths are published from the host's held tree until P4 (leave-alone) is on main")
    publish_path(ctx, 1, "S2")
    publish_path(ctx, 2, "S3")
    s3 = ctx.rec["path-S3"]
    ctx.rec.check([s["how"] for s in s3][:2] == ["already", "already"] and all(s["how"] != "already" for s in s3[2:]),
                  "S3: m2's plan finds the root and the shared kickoff confirmed already and sends only its own steps")
    host_root_sweep(ctx, w, owed_check=3)
    run_ledger(ctx, standin=True)


def run_s2d3(ctx):
    w = formed_factory(ctx)
    tr = tree(ctx.rec)
    # 9 members are uneven: the root's first output holds three (one at depth 2, two at depth 3).
    deep = max(range(1, ctx.m.members + 1), key=lambda k: (len(path_of(tr, k)), -k))
    ctx.rec.log("note", "stand-in: m%d's path (the first member at depth 3) is published from the host's held tree "
                "until P4 (leave-alone) is on main" % deep)
    publish_path(ctx, deep, "S2")
    ctx.rec.check(len(ctx.rec["path-S2"]) == 5, "S2 at depth 3: m%d's path has five steps (%d)" % (deep, len(ctx.rec["path-S2"])))
    ctx.rec.finish("deep", deep_member=deep)
    host_root_sweep(ctx, w)
    run_ledger(ctx, standin=True)


RUNNERS = {"s12": run_s12, "s5": run_s5, "s1": run_s1, "life": run_life, "s2d3": run_s2d3}


class Ctx:
    def __init__(self, args, chain, rec, m):
        self.args, self.chain, self.rec, self.m = args, chain, rec, m
        self.program, self.chain_tool, self.out = args.program, args.chain_tool, args.out
        self.private = os.path.join(args.out, "PRIVATE")

    def slow(self, regtest_s, signet_s):
        return regtest_s if self.chain.name == "regtest" else signet_s


def listing(chain):
    for k, m in MILESTONES.items():
        ready = m.signet_ready or chain != "signet"
        print("%-5s %-45s %s" % (k, m.about, "ready" if ready else "NOT on %s: %s" % (chain, m.why)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--chain", choices=("regtest", "signet"), default="regtest")
    ap.add_argument("--milestone", choices=sorted(MILESTONES))
    ap.add_argument("--list", action="store_true", help="print the set and whether each may run on --chain")
    ap.add_argument("--program", help="the built gazpacho-test")
    ap.add_argument("--chain-tool", help="gz-chain (signet) or gz-chain-test (regtest)")
    ap.add_argument("--out", help="this run's folder (resumed if it holds a state.json)")
    ap.add_argument("--bitcoin-bin", default=os.environ.get("GZ_BITCOIN_BIN", ""))
    ap.add_argument("--kickoff", choices=("alone", "package"), default="alone", help="s1: how the root kickoff is sent")
    ap.add_argument("--fund-cmd", default="", help="signet: the approved command that pays {address} {sat}")
    ap.add_argument("--change-index", type=int, default=None,
                    help="signet: {change} in --fund-cmd (the paying wallet's next unused change index, FUNDS.md)")
    ap.add_argument("--standing-approval", action="store_true",
                    help="signet: the coordinator starts the run under the owner's standing approval")
    ap.add_argument("--poll-s", type=int, default=60, help="signet: seconds between reads of the servers")
    ap.add_argument("--fee-rate", type=float, default=0.1, help="sat/vB; only 0.1 is accepted (the owner's rule)")
    args = ap.parse_args()
    if args.list:
        listing(args.chain)
        return 0
    if not (args.milestone and args.program and args.chain_tool and args.out):
        ap.error("--milestone, --program, --chain-tool and --out are needed")
    if args.fee_rate != 0.1:
        ap.error("the fee rate is 0.1 sat/vB (the owner's rule)")
    m = MILESTONES[args.milestone]
    args.program, args.chain_tool, args.out = (os.path.abspath(args.program), os.path.abspath(args.chain_tool),
                                               os.path.abspath(args.out))
    if args.chain == "signet":
        if not args.standing_approval:
            ap.error("signet moves coins: the coordinator starts it, with --standing-approval")
        if not m.signet_ready:
            ap.error("%s does not run on signet yet: %s" % (m.name, m.why))
        if os.path.basename(args.chain_tool) == "gz-chain-test":
            ap.error("signet uses gz-chain, not gz-chain-test")
    resumed = os.path.exists(os.path.join(args.out, "state.json"))
    if args.chain == "regtest" and resumed:
        ap.error("a regtest run does not resume (its chain is gone): give a new --out")
    if not resumed and os.path.exists(args.out) and os.listdir(args.out):
        ap.error("--out must be new, empty, or a run to resume")
    os.makedirs(os.path.join(args.out, "PRIVATE"), mode=0o700, exist_ok=True)
    rec = Record(args.out)
    if resumed and rec.state.get("milestone") != m.name:
        ap.error("--out holds a run of %s" % rec.state.get("milestone"))
    rec.state.update(milestone=m.name, chain=args.chain)
    rec.save()
    prog_sha = hashlib.sha256(open(args.program, "rb").read()).hexdigest()
    rec.log("driver", "%s %s on %s; program sha256 %s; fee rate 0.1 sat/vB" % ("resuming" if resumed else "starting", m.about, args.chain, prog_sha[:16]))
    if args.chain == "regtest":
        if not os.path.exists(os.path.join(args.bitcoin_bin, "bitcoind")):
            ap.error("regtest needs --bitcoin-bin (or GZ_BITCOIN_BIN)")
        chain = RegtestBackend(args.bitcoin_bin, os.path.join(args.out, "chain"), rec)
    else:
        chain = SignetBackend(args.out, rec, args.fund_cmd, args.change_index, args.poll_s)
    ctx = Ctx(args, chain, rec, m)
    err = None
    try:
        RUNNERS[m.name](ctx)
    except Exception as e:  # noqa: BLE001 - recorded; the run fails
        err = "%s: %s" % (type(e).__name__, e)
        rec.failures.append(err)
        rec.log("driver", "STOPPED: %s" % err)
    finally:
        chain.stop()
    ok = not rec.failures
    res = {"milestone": m.name, "chain": args.chain, "result": "pass" if ok else "fail", "failures": rec.failures,
           "program_sha256": prog_sha, "values": {k: v for k, v in rec.state["values"].items() if k != "tree"}}
    with open(os.path.join(args.out, "results.json"), "w") as f:
        json.dump(res, f, indent=2, sort_keys=True)
    rec.log("driver", "%s: %s" % (m.name, "PASS" if ok else "FAIL (%d)" % len(rec.failures)))
    return 0 if ok else 1


if __name__ == "__main__":
    gzp_harness.TIMEOUT = getattr(gzp_harness, "TIMEOUT", 60)
    sys.exit(main())
