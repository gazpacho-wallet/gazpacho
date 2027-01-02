#!/usr/bin/env python3
"""Replacement cycling against a member's exit path, on a real Bitcoin Core regtest node: what is
left for members after REPLACEMENT-CYCLING.md 7.3 (PR #333).

spec/exit.md 5.4 as reworked and 11.4 (CYC-3); balance gate item B0-15. Built on tentative owner
decisions (2026-12-07); to be compared with the owner's final answers. THE KEYS ARE TEST KEYS;
regtest only. CI ONLY: written on a server without bitcoind; never run there (#260's rework).

Members never climb (D-cycle-3): claim safety (#310) is the member's answer, and the member's
balance has no deadline before E. What a member's wallet child still does is B0-15: at every
tip a child at the estimate with a FRESH TXID, never more (5.3 of REPLACEMENT-CYCLING.md:
"the ordinary fee, capped"). The host's own defence, the carried climb on its coins, is
hostpath_regtest.py.

tests/regtest/exit_regtest builds a T1-4 design-2 tree at 0.1 sat/vB and runs member 1's exit
engine; this script is its chain view and carries out its broadcasts (exit_regtest.py's driver).
The node is a busy miner: -blockmintxfee is the market, 0.15 sat/vB, so a tree step (0.1 sat/vB)
is mined only with a child that lifts its package to the market. The member holds one wallet coin
(1,000,000 sat) reserved for the exit, and its engine has the child port on ("children on").

The attacker evicts the honest child before every block: a child of its own on the same anchor
paying the honest fee plus the incremental relay fee (a replacement), then a double-spend of that
child's coin, which the miner takes; the step is left with no child and is not mined.

  PUSH    stalled for the window (34 blocks): every push a fresh txid (CYC-3), one a tip; the
          honest fee is flat (at most the eviction increment apart), never a climb, so the
          attacker stalls the path for about one honest bid a block; released, the path
          confirms, and the member's coin is what it was less exactly what its confirmed
          children paid, plus their anchors.
  OFF     the child port off: the anchor-only child, the same bytes every block, no wallet
          child; the attacker stalls the root kickoff just the same.

It starts its own regtest bitcoind (own datadir, a free RPC port on 127.0.0.1, listen=0, no
peers), runs, and stops it.

usage: cycle_regtest.py EXIT_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import base64
import http.client
import json
import math
import os
import shutil
import socket
import subprocess
import sys
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

RATE = 100                # sat/kvB: the tree rate, 0.1 sat/vB
MARKET = 150              # sat/kvB: the busy miner's -blockmintxfee, 0.15 sat/vB
N = 4
OWN = 1
WINDOW = 34
COIN = 1000000
P2A = "51024e73"


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir):
        self.datadir, self.port = datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", "-minrelaytxfee=0.000001", "-fallbackfee=0.0001",
                        f"-blockmintxfee={MARKET / 1e8:.8f}", "-printtoconsole=0", "-txindex=1"], check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)

    def rpc(self, method, *params, wallet=None):
        with open(self.cookie) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=120)
        c.request("POST", "/wallet/" + wallet if wallet else "/",
                  json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
                  {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
        r = json.loads(c.getresponse().read())
        c.close()
        if r.get("error"):
            raise RuntimeError(f"{method}: {r['error']}")
        return r["result"]

    def stop(self):
        try:
            self.rpc("stop")
        except Exception:
            pass
        for _ in range(300):
            if not os.path.exists(os.path.join(self.datadir, "regtest", "bitcoind.pid")):
                return
            time.sleep(0.1)


def sats(v):
    return round(v * 1e8)


def btc(s):
    return f"{s / 1e8:.8f}"


def le(v, n):
    return v.to_bytes(n, "little")


def varint(n):
    return bytes([n]) if n < 0xfd else b"\xfd" + le(n, 2)


def ser_tx(version, ins, outs, locktime=0):
    """ins: (txid display hex, vout, nSequence); outs: (sat, script hex). No witness."""
    b = le(version, 4) + varint(len(ins))
    for txid, vout, seq in ins:
        b += bytes.fromhex(txid)[::-1] + le(vout, 4) + b"\x00" + le(seq, 4)
    b += varint(len(outs))
    for v, s in outs:
        sb = bytes.fromhex(s)
        b += le(v, 8) + varint(len(sb)) + sb
    return (b + le(locktime, 4)).hex()


def check(cond, what):
    if not cond:
        sys.exit("FAIL: " + what)
    print("ok:", what, flush=True)


class Lab:
    def __init__(self, node, tool):
        self.node, self.tool = node, tool
        for w in ("gz", "honest", "attacker"):
            node.rpc("createwallet", w)
        self.addr = node.rpc("getnewaddress", "", "bech32m", wallet="gz")
        mine_blocks(node.rpc, 150, self.addr)
        self.incr = sats(node.rpc("getnetworkinfo")["incrementalfee"])   # sat/kvB
        self.att_spk = self.spk("attacker")
        self.honest_spk = self.spk("honest")
        # the attacker's coins: one per cycle
        outs = {node.rpc("getnewaddress", "", "bech32m", wallet="attacker"): 0.002 for _ in range(150)}
        node.rpc("sendmany", "", outs, 0, "", [], True, None, "unset", 2, wallet="gz")
        node.rpc("generatetoaddress", 1, self.addr)
        self.att_used = set()

    def spk(self, wallet):
        a = self.node.rpc("getnewaddress", "", "bech32m", wallet=wallet)
        return self.node.rpc("getaddressinfo", a, wallet=wallet)["scriptPubKey"]

    def mine(self, n=1):
        mine_blocks(self.node.rpc, n, self.addr)

    def sign(self, wallet, raw, prev):
        return self.node.rpc("signrawtransactionwithwallet", raw, prev, wallet=wallet)["hex"]

    def vsize(self, tx):
        return self.node.rpc("decoderawtransaction", tx)["vsize"]

    def att_coin(self):
        for u in self.node.rpc("listunspent", 1, 9999999, [], True, wallet="attacker"):
            k = (u["txid"], u["vout"])
            if k not in self.att_used and abs(u["amount"] - 0.002) < 1e-9:
                self.att_used.add(k)
                return u
        raise RuntimeError("the attacker has no coin left")

    def confs(self, txid):
        try:
            return self.node.rpc("getrawtransaction", txid, True).get("confirmations", 0)
        except RuntimeError:
            return -1


class Engine:
    """exit_regtest's driver: one command a line, the engine's actions back, then "end". A
    "child" line asks for a step's wallet child, answered at once."""

    def __init__(self, tool, args, child_fn):
        self.child_fn = child_fn
        self.p = subprocess.Popen([tool, "run"] + [str(a) for a in args], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True, bufsize=1)
        self.nodes = []
        first = self.read()
        for w in first["facts"]:
            if w[0] == "node":
                self.nodes.append({"txid": w[3], "tx": w[5]})
        self.first_actions = first["actions"]

    def read(self):
        facts, actions = [], []
        while True:
            line = self.p.stdout.readline()
            if not line:
                sys.exit("the driver stopped")
            w = line.split()
            if w == ["end"]:
                return {"facts": facts, "actions": actions}
            if w[0] == "child":
                ans = self.child_fn(w[1], int(w[2]), int(w[3]), int(w[4]), int(w[5]))
                self.p.stdin.write(ans + "\n")
                self.p.stdin.flush()
                continue
            if w[0] in ("B", "node", "held"):
                facts.append(w)
            else:
                actions.append(w)

    def cmd(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self.read()

    def quit(self):
        self.p.stdin.write("quit\n")
        self.p.stdin.flush()
        self.p.wait(timeout=30)


class Run:
    """One factory, one engine, the attacker."""

    def __init__(self, lab, label, children):
        self.lab, self.node, self.label = lab, lab.node, label
        node = self.node
        w = subprocess.run([lab.tool, "params", str(N), str(RATE)], capture_output=True, text=True, check=True).stdout.split()
        amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
        info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
        fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
        ftxid = node.rpc("sendtoaddress", fund_addr, btc(amount), wallet="gz")
        # the member's reserved coin
        haddr = node.rpc("getnewaddress", "", "bech32m", wallet="honest")
        ctxid = node.rpc("sendtoaddress", haddr, btc(COIN), wallet="gz")
        lab.mine()
        ftx = node.rpc("getrawtransaction", ftxid, True)
        vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
        ctx = node.rpc("getrawtransaction", ctxid, True)
        cv = next(o for o in ctx["vout"] if sats(o["value"]) == COIN and o["scriptPubKey"]["address"] == haddr)
        self.coin = {"txid": ctxid, "vout": cv["n"], "amount": COIN, "spk": cv["scriptPubKey"]["hex"]}
        self.coin0 = dict(self.coin)
        self.E = node.rpc("getblockcount") + 120
        self.children = {}                # txid -> (fee, lock, parent)
        self.sent_bytes = set()           # every package child's bytes
        self.repeats = 0
        self.watch_out, self.queue = {}, []
        self.eng = Engine(lab.tool, [N, RATE, ftxid, vout, amount, self.E, OWN], self.child)
        self.steps = self.eng.nodes        # node k: the plan's nodes; the path's steps are found by spend
        self.handle(self.eng.first_actions)
        self.tip = node.rpc("getblockcount")
        self.at_tip()
        self.start = self.tip
        self.date = self.start + WINDOW
        if children:
            self.handle(self.eng.cmd("children on")["actions"])
            self.handle(self.eng.cmd(f"estimate {MARKET}")["actions"])
        self.handle(self.eng.cmd("begin")["actions"])
        self.att_spent = []               # (txid, fee) of the attacker's double-spends
        self.done_at = None               # the tip the last step confirmed at

    # ---- the member's wallet ----
    def follow_coin(self):
        """The reserved coin moves to the change of our child that confirmed."""
        while True:
            r = self.node.rpc("gettxspendingprevout", [{"txid": self.coin["txid"], "vout": self.coin["vout"]}])
            sp = r[0].get("spendingtxid") if r else None
            if sp is None:
                if self.node.rpc("gettxout", self.coin["txid"], self.coin["vout"], False) is not None:
                    return
                sp = self.spender_in_chain(self.coin["txid"], self.coin["vout"])
                if sp is None:
                    return
            if sp not in self.children or self.lab.confs(sp) < 1:
                return
            t = self.node.rpc("getrawtransaction", sp, True)
            self.coin = {"txid": sp, "vout": 0, "amount": sats(t["vout"][0]["value"]),
                         "spk": t["vout"][0]["scriptPubKey"]["hex"]}

    def spender_in_chain(self, txid, vout):
        for c in self.children:
            if self.lab.confs(c) >= 1:
                t = self.node.rpc("getrawtransaction", c, True)
                if any(i.get("txid") == txid and i.get("vout") == vout for i in t["vin"]):
                    return c
        return None

    def child(self, parent, vout, anchor, fee, lock):
        self.follow_coin()
        c = self.coin
        total = anchor + c["amount"]
        if fee + 330 > total:
            return "none"
        raw = ser_tx(3, [(parent, vout, 0xfffffffd), (c["txid"], c["vout"], 0xfffffffd)],
                     [(total - fee, self.lab.honest_spk)], lock)
        prev = [{"txid": parent, "vout": vout, "scriptPubKey": P2A, "amount": btc(anchor)},
                {"txid": c["txid"], "vout": c["vout"], "scriptPubKey": c["spk"], "amount": btc(c["amount"])}]
        tx = self.lab.sign("honest", raw, prev)
        txid = self.node.rpc("decoderawtransaction", tx)["txid"]
        self.children[txid] = (fee, lock, parent)
        return f"signed {tx} {c['amount']}"

    # ---- the chain view (exit_regtest.py's) ----
    def state(self, op):
        r = self.node.rpc("gettxspendingprevout", [{"txid": op[0], "vout": op[1]}])
        if r and r[0].get("spendingtxid"):
            return r[0]["spendingtxid"], 0, 0
        if self.node.rpc("gettxout", op[0], op[1], True) is not None:
            return None
        try:
            t = self.node.rpc("getrawtransaction", op[0], True)
        except RuntimeError:
            return None
        if not t.get("confirmations"):
            return None
        # spent in a block: find it from the blocks since
        for h in range(self.tip - t["confirmations"] + 1, self.tip + 1):
            b = self.node.rpc("getblock", self.node.rpc("getblockhash", h), 2)
            for x in b["tx"]:
                for i in x["vin"]:
                    if i.get("txid") == op[0] and i.get("vout") == op[1]:
                        return x["txid"], h, self.tip - h + 1
        return None

    def report(self, op, first):
        st = self.state(op)
        if st is not None and (first or st != self.watch_out.get(op)):
            self.watch_out[op] = st
            self.queue.append(f"spent {op[0]} {op[1]} {st[0]} {st[1]} {st[2]}")

    def result_of(self, txid, err):
        if txid in self.node.rpc("getrawmempool") or self.lab.confs(txid) >= 1:
            return "ok"
        e = (err or "").lower()
        return "nonfinal" if "non-final" in e else "missing" if "missing" in e else "fee" if "fee" in e else "other"

    def handle(self, actions):
        for w in actions:
            k = w[0]
            if k == "watch":
                op = (w[1], int(w[2]))
                self.watch_out[op] = None
                self.report(op, True)
                self.queue.append(f"wsynced {op[0]} {op[1]}")
            elif k == "watchtx":
                self.queue.append(f"wsyncedtx {w[1]}")
            elif k == "unwatch":
                self.watch_out.pop((w[1], int(w[2])), None)
            elif k == "broadcast":
                txid = self.node.rpc("decoderawtransaction", w[1])["txid"]
                err = None
                try:
                    self.node.rpc("sendrawtransaction", w[1])
                except RuntimeError as e:
                    err = str(e)
                self.queue.append(f"result {txid} {self.result_of(txid, err)}")
            elif k == "package":
                ptx = self.node.rpc("decoderawtransaction", w[1])["txid"]
                ctx = self.node.rpc("decoderawtransaction", w[2])["txid"]
                if w[2] in self.sent_bytes and ctx in self.children:
                    self.repeats += 1                 # CYC-3: a wallet child's bytes sent twice
                self.sent_bytes.add(w[2])
                try:
                    r = self.node.rpc("submitpackage", [w[1], w[2]])
                    err = r.get("package_msg")
                except RuntimeError as e:
                    err = str(e)
                self.queue.append(f"result {ptx} {self.result_of(ptx, err)}")
                self.queue.append(f"result {ctx} {self.result_of(ctx, err)}")
        while self.queue:
            self.handle(self.eng.cmd(self.queue.pop(0))["actions"])

    def at_tip(self):
        self.tip = self.node.rpc("getblockcount")
        h = self.node.rpc("getblockhash", self.tip)
        self.handle(self.eng.cmd(f"tip {self.tip} {h}")["actions"])
        for op in list(self.watch_out):
            self.report(op, False)
        self.handle([])
        self.handle(self.eng.cmd(f"synced {self.tip} {h}")["actions"])

    def current_step(self):
        """The first step of the member's path not confirmed: (txid, its anchor's vout)."""
        for n in self.steps:
            if self.lab.confs(n["txid"]) >= 1:
                continue
            if "nout" not in n:
                n["nout"] = len(self.node.rpc("decoderawtransaction", n["tx"])["vout"])
            return n["txid"], n["nout"] - 1
        return None

    # ---- the attacker ----
    def cycle(self):
        """Evict the honest child of the unconfirmed step, then double-spend the evicting child's
        coin. Returns the double-spend's fee, or 0 when there was nothing to evict."""
        cur = self.current_step()
        if cur is None:
            return 0
        step, av = cur
        r = self.node.rpc("gettxspendingprevout", [{"txid": step, "vout": av}])
        sp = r[0].get("spendingtxid") if r else None
        if sp is None:
            return 0
        ent = self.node.rpc("getmempoolentry", sp)
        hfee, hvs = sats(ent["fees"]["base"]), ent["vsize"]
        c = self.lab.att_coin()
        total = 240 + sats(c["amount"])
        prev = [{"txid": step, "vout": av, "scriptPubKey": P2A, "amount": btc(240)},
                {"txid": c["txid"], "vout": c["vout"], "scriptPubKey": c["scriptPubKey"], "amount": c["amount"]}]
        ins = [(step, av, 0xfffffffd), (c["txid"], c["vout"], 0xfffffffd)]
        probe = self.lab.sign("attacker", ser_tx(3, ins, [(total - 1000, self.lab.att_spk)]), prev)
        va = self.lab.vsize(probe)
        # a replacement pays the replaced fee plus the incremental fee, at a higher rate (the
        # 65-vB anchor-only child's 240 sat is a higher rate than a 153-vB child at that fee)
        fe = max(hfee + math.ceil(self.lab.incr * va / 1000) + 1, -(-hfee * va // hvs) + va // 100 + 2)
        a1 = self.lab.sign("attacker", ser_tx(3, ins, [(total - fe, self.lab.att_spk)]), prev)
        self.node.rpc("sendrawtransaction", a1)
        cprev = [{"txid": c["txid"], "vout": c["vout"], "scriptPubKey": c["scriptPubKey"], "amount": c["amount"]}]
        dins = [(c["txid"], c["vout"], 0xfffffffd)]
        probe2 = self.lab.sign("attacker", ser_tx(2, dins, [(sats(c["amount"]) - 1000, self.lab.att_spk)]), cprev)
        vd = self.lab.vsize(probe2)
        fd = max(fe + math.ceil(self.lab.incr * vd / 1000) + 1, math.ceil(MARKET * vd / 1000) + 1)
        d = self.lab.sign("attacker", ser_tx(2, dins, [(sats(c["amount"]) - fd, self.lab.att_spk)]), cprev)
        dtxid = self.node.rpc("sendrawtransaction", d)
        self.att_spent.append((dtxid, fd))
        return fd

    def attacker_mined(self):
        return sum(f for t, f in self.att_spent if self.lab.confs(t) >= 1)

    def block(self, attack):
        if attack:
            self.cycle()
        self.lab.mine()
        self.at_tip()
        if self.done_at is None and self.current_step() is None:
            self.done_at = self.tip

    def confirmed_children(self):
        """Our children in the chain, each with its fee."""
        return {t: v for t, v in self.children.items() if self.lab.confs(t) >= 1}


def scenario_push(lab):
    """CYC-3 for a member: stalled for the window, then released."""
    r = Run(lab, "PUSH", children=True)
    step0 = r.current_step()[0]
    while r.tip < r.date:
        r.block(True)
    stalled = lab.confs(step0) < 1
    att = r.attacker_mined()
    pushes_attacked = len(r.children)
    for _ in range(40):
        if r.current_step() is None:
            break
        r.block(False)
    for _ in range(2):                        # the last children's confirmations reported
        r.block(False)
    conf = r.confirmed_children()
    honest = sum(v[0] for v in conf.values())
    r.follow_coin()
    print(f"PUSH: date {r.date}; attacker mined {att}; pushes while attacked {pushes_attacked}; "
          f"honest children {len(conf)} paying {honest}; done at {r.done_at}", flush=True)
    incr = math.ceil(lab.incr * 153 / 1000)
    by_parent = {}
    for t, (fee, lock, parent) in r.children.items():
        by_parent.setdefault(parent, []).append(fee)
    check(all(max(f) - min(f) <= incr for f in by_parent.values()),
          f"PUSH: never a climb: each step's children within one eviction increment ({incr}) of each other")
    check(stalled, "PUSH: with no climb, the attacker stalls the root kickoff through the window (no member deadline: #310)")
    check(pushes_attacked >= WINDOW, f"PUSH: CYC-3, a push every tip ({pushes_attacked} >= {WINDOW})")
    check(r.repeats == 0 and len(r.children) == len(set(r.children)), f"PUSH: CYC-3, every push a fresh txid ({len(r.children)})")
    check(r.current_step() is None, "PUSH: released, the path confirms")
    check(r.coin["amount"] == COIN + 240 * len(conf) - honest,
          f"PUSH: the member keeps {r.coin['amount']} = {COIN} + 240 x {len(conf)} - {honest}")
    r.eng.quit()


def scenario_off(lab):
    """The child port off: the anchor-only child; stalled to the date."""
    r = Run(lab, "OFF", children=False)
    step0 = r.current_step()[0]
    while r.tip < r.date:
        r.block(True)
    att = r.attacker_mined()
    print(f"OFF: tip {r.tip} date {r.date}; attacker mined {att}; wallet children {len(r.children)}", flush=True)
    check(lab.confs(step0) < 1, "OFF: the root kickoff is not confirmed by the date")
    check(len(r.children) == 0, "OFF: no wallet child (the anchor-only child, the same bytes every block)")
    r.eng.quit()


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir:
        print("GZ_BITCOIN_BIN not set: skipped")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    shutil.rmtree(work, ignore_errors=True)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        lab = Lab(node, tool)
        print(f"incremental relay fee {lab.incr} sat/kvB, market {MARKET}", flush=True)
        scenario_push(lab)
        scenario_off(lab)
    finally:
        node.stop()
    print("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
