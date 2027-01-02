#!/usr/bin/env python3
"""program_big_factory (docs/notes/big-factory.md): how large a factory gets
on a real Bitcoin Core regtest node, and where it stops.

    python3 -I big_factory.py GAZPACHO_TEST TREE_MASSEXIT WORK_DIR [BITCOIN_BIN_DIR]
                              [--sizes 16,32,64,127] [--tree-sizes 64,127]

Built on tentative owner decisions (2026-12-07). Every fee is 0.1 sat/vB.
Exits 77 (skipped) without bitcoind (BITCOIN_BIN_DIR or GZ_BITCOIN_BIN).
Runs in the nightly deep checks (label slow), not per pull request.

THE RAMP (owner, 2026-12-09: "be careful on resources, ramp up slowly"). The
sizes run one after another, never two at once: 16, the program's ceiling
(below), 32, 64, 127. Before each size the server must have a 1-minute load
below 6, more than 4 GB available and swap not growing; otherwise the run
waits (120 s, at most 5 times) and then stops at the last size that fit,
which fails the run, saying so. A watchdog stops every process at once if
available memory falls below 2 GB. Member processes start in batches of 8.

PART 1, the program: the host and every member a separate gazpacho-test
process, the terms' shape table extended to 128 members (up to 4: no
interior level; 16: [4]; 64: [8]; 128: [8, 4], the R6 shapes). For each size:

  * If the program's own limits allow the size (a round has at most
    GZ_SIGN_MAX_PARTICIPANTS signers, host included; a member signs a tree of
    at most GZ_SIGN_MAX_ITEMS transactions; a lobby has GZ_LOBBY_MAX_SEATS
    seats; and the node's own, which stay below the engine's until Slice 2b
    piece 5: a node's round has at most GZ_NODE_MAX_PARTICIPANTS signers, and
    its lobbies take trees of at most GZ_NODE_MAX_TREE transactions, refused
    at the open (M2); read from the headers, so the expectation follows the
    code):
    the lobby fills, the round is signed, the host funds and every party goes
    Live. Then S2 and S3: the host is stopped, every member but the two
    chosen is stopped, and two members at the deepest leaves (siblings where
    the tree has them) leave alone through the node's commands (preview, then
    confirm), one after the other. On chain are exactly the two paths, each
    txid the one their plans held at Live, the second sending only its own
    steps. Then S4: the host's timeout spends of the root kickoff's other
    outputs (gazpacho-test --test-sweep on a copy of its folder; the deeper
    sweeps wait for P5's recover call): refused by the tool at L - 1, sent and
    mined at L. The ledger, from the chain alone: the factory output = every
    fee + every output left unspent, to the satoshi; every output left is
    named (an anchor, a member's channel or spare output, a tree output
    whose spend the host's deeper sweeps will make, or an anchor child's
    zero-value OP_RETURN) and, but for the OP_RETURNs, unspent on chain;
    every root output is spent exactly once.
  * If not: the refusal is the finding. It must be clean: no funding is
    broadcast, the host's coin is unspent, nobody goes Live. Where it was
    refused is recorded.

PART 2, one process: a factory of 64 and of 127 members built and signed with
the test keys by tests/regtest/tree_massexit (the rules' tree and the import,
byte for byte), funded on the node; the same two exits at the deepest leaves
(published step by step from the signed tree), the host's timeout spends of
the other root outputs at L, and the same ledger.

Recorded per size, in WORK_DIR/big-factory.json: tree depth and transaction
count, the funding amount and fee, the exit paths' fees and anchors, the
host's sweep fees, the blocks each exit took against its minimum and the
terms' bounds (exit.md 4.3, 4.4) and BOLT's 2,016-block ceiling, the signing
round's time, the memory of every process (each peak, and their sum, checked
against PROC_HWM_KB a process), and the signing messages' sizes
against the engine's limits (computed from signing.h's formulas, not taken
from the wire). THE ONE-PROCESS KEYS ARE TEST KEYS.
"""
import ast
import glob
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import copy_running, kill_all, passphrase_file  # noqa: E402
import lobby  # noqa: E402
import slice1  # noqa: E402
from lobby import cmd, parse_tlv, started, tlv  # noqa: E402

check = slice1.check
lobby.check = check
SRC = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
RATE = 100                       # sat/kvB: 0.1 sat/vB, the owner's rule and T1's tree rate
P2A = "51024e73"
ANCHOR_SAT = 240
BURIAL = 3                       # B
BOLT_MAX_DELAY = 2016            # BOLT 2: the largest to_self_delay a node accepts by default
# exit.md 4.3 (signet values, proposed): B, A, M_host, S_spare
EXIT_B, EXIT_A, EXIT_M_HOST, EXIT_S_SPARE = 3, 6, 8, 144
# The ramp's gate (owner, 2026-12-09).
GATE_LOAD, GATE_AVAIL_MB, STOP_AVAIL_MB, GATE_WAIT_S, GATE_TRIES, BATCH = 6.0, 4096, 2048, 120, 5, 8
# Each node process's peak memory (VmHWM), checked (rev306a L3; the owner's
# storage checks in the large-factory tests, 2026-12-17): the signing memory
# tests/node/test_node_sizing.c bounds at 48 MiB (43.65 MB measured under the
# ladder profile), plus 16 MiB for the rest (a member peaked at 44 MB with
# 31 MB of signing memory on 2026-12-09). The factory's total is checked
# against the same bound times its processes.
PROC_HWM_KB = 64 * 1024
MB = 1024


# ---------------------------------------------------------------- the code's limits

INCLUDE_DIRS = sorted(glob.glob(os.path.join(SRC, "core", "*", "include")))
_HEADERS = {}


def _defines(path):
    """The object-like macros of header `path` (comments removed, continued lines joined) and the
    project headers it includes ("gazpacho/..." under a core/*/include folder), cached."""
    if path not in _HEADERS:
        with open(path) as f:
            text = f.read()
        text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
        text = re.sub(r"//[^\n]*", "", text).replace("\\\n", " ")
        macros = dict(re.findall(r"^[ \t]*#[ \t]*define[ \t]+([A-Za-z_]\w*)(?![\w(])[ \t]*([^\n]*)", text, re.M))
        includes = []
        for inc in re.findall(r'^[ \t]*#[ \t]*include[ \t]+["<]([^">]+)[">]', text, re.M):
            for d in [os.path.dirname(path)] + INCLUDE_DIRS:
                if os.path.isfile(os.path.join(d, inc)):
                    includes.append(os.path.join(d, inc))
                    break
        _HEADERS[path] = (macros, includes)
    return _HEADERS[path]


def _find_macro(name, path, seen):
    """The body of macro `name` as header `path` sees it: its own definition, else the first
    one found through its includes, depth first in include order."""
    if path in seen:
        return None
    seen.add(path)
    macros, includes = _defines(path)
    if name in macros:
        return macros[name].strip()
    for inc in includes:
        body = _find_macro(name, inc, seen)
        if body is not None:
            return body
    return None


def _c_int(node):
    """An integer constant expression of the C preprocessor (literals, + - * / % << >>, unary
    signs, parentheses), with C's division toward zero. Anything else is refused."""
    if isinstance(node, ast.Expression):
        return _c_int(node.body)
    if isinstance(node, ast.Constant) and type(node.value) is int:
        return node.value
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub)):
        v = _c_int(node.operand)
        return -v if isinstance(node.op, ast.USub) else v
    if isinstance(node, ast.BinOp):
        a, b = _c_int(node.left), _c_int(node.right)
        op = type(node.op)
        if op in (ast.FloorDiv, ast.Mod):
            if b == 0:
                raise RuntimeError("division by zero")
            q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
            return q if op is ast.FloorDiv else a - q * b
        ops = {ast.Add: a + b, ast.Sub: a - b, ast.Mult: a * b}
        if op in ops:
            return ops[op]
        if op in (ast.LShift, ast.RShift) and b >= 0:
            return a << b if op is ast.LShift else a >> b
    raise RuntimeError("not an integer constant expression: %s" % ast.dump(node))


def define(header, name, _depth=0):
    """The value of macro `name` as `header` (under SRC) defines it: a number, or an integer
    expression whose names are followed to their own definitions, through the headers it includes
    (GZ_SIGN_MAX_PARTICIPANTS is GZ_SIGN_CEIL_PARTICIPANTS, GZ_SIGN_MAX_MEMBERS + 1 in
    sign_ceiling.h). A name that is not found, or a body that is not integer arithmetic, fails."""
    if _depth > 32:
        raise RuntimeError("%s: macros nested too deep in %s" % (name, header))
    body = _find_macro(name, os.path.join(SRC, header), set())
    if body is None:
        raise RuntimeError("%s not found in %s or the headers it includes" % (name, header))
    expr = re.sub(r"\b0[xX]([0-9a-fA-F]+)[uUlL]*\b", lambda m: str(int(m.group(1), 16)), body)
    expr = re.sub(r"\b(\d+)[uUlL]*\b", r"\1", expr)
    expr = re.sub(r"[A-Za-z_]\w*", lambda m: "(%d)" % define(header, m.group(0), _depth + 1), expr)
    if re.search(r"//|\*\*", expr):
        raise RuntimeError("%s: unexpected operator in %r" % (name, body))
    return _c_int(ast.parse(expr.replace("/", "//"), mode="eval"))


LIMITS = {
    "participants": define("core/signing/include/gazpacho/signing.h", "GZ_SIGN_MAX_PARTICIPANTS"),
    "signers": define("core/signing/include/gazpacho/signing.h", "GZ_SIGN_MAX_SIGNERS"),
    "items": define("core/signing/include/gazpacho/signing.h", "GZ_SIGN_MAX_ITEMS"),
    "funding_tx": define("core/signing/include/gazpacho/signing.h", "GZ_SIGN_MAX_FUNDING_TX"),
    "seats": define("core/lobby/include/gazpacho/lobby.h", "GZ_LOBBY_MAX_SEATS"),
    "conns": define("core/gazpacho/include/gazpacho/node.h", "GZ_NODE_MAX_CONNS"),
    "tree_members": define("core/tree/include/gazpacho/tree.h", "GZ_TREE_MAX_MEMBERS"),
    # The node's own limits, below the engine's until Slice 2b piece 5 (core/node/internal.h): the
    # host's open refuses a larger tree with bad_terms (M2), and its rounds take so many signers.
    "node_participants": define("core/node/internal.h", "GZ_NODE_MAX_PARTICIPANTS"),
    "node_tree": define("core/node/internal.h", "GZ_NODE_MAX_TREE"),
    "rmsg_header": define("core/signing/include/gazpacho/round_msg.h", "GZ_RMSG_HEADER"),
    "rmsg_one": define("core/signing/include/gazpacho/round_msg.h", "GZ_RMSG_MAX_RECORDS_ONE"),
    "rmsg_whole": define("core/signing/include/gazpacho/round_msg.h", "GZ_RMSG_MAX_WHOLE"),
}


def shape_for(n):
    """The interior widths of the shape table below (the R6 shapes)."""
    return "ps" if n <= 4 else "4" if n <= 16 else "8" if n <= 64 else "8,4"


SHAPE_TABLE = bytes.fromhex("0004" "00" "03" "0010" "01" "04" "03" "0040" "01" "08" "03" "0080" "02" "08" "04" "03")


class BigTerms(slice1.Terms):
    """slice1.Terms (target and minimum n, lifetime 4320) with the shape table above."""

    def __init__(self, hkey, deadline_in, n, budget_ms=1800000):
        super().__init__(hkey, deadline_in, target=n, minimum=n, budget_ms=budget_ms)
        self.outer = tlv(*[(t, SHAPE_TABLE if t == 24 else v) for t, v in parse_tlv(self.outer)])
        self.scope = lobby.th("gazpacho/terms/outer", self.outer)
        self.current = tlv(*[(t, self.scope if t == 2 else v) for t, v in parse_tlv(self.current)])
        self.tag = self.scope[:4].hex()


def params(tool, n):
    out = subprocess.run([tool, "params", str(n), str(RATE), shape_for(n)], capture_output=True, text=True, timeout=120)
    w = out.stdout.split()
    if out.returncode != 0 or len(w) < 8:
        tool_failed("tree_massexit params %d" % n, out.returncode, out.stdout, out.stderr)
        raise RuntimeError("tree_massexit params %d: %s" % (n, out.stderr.strip()[-300:]))
    d = dict(zip(w[0::2], w[1::2]))
    return {"levels": d["levels"], "D": int(d["D"]), "funding": int(d["funding"]), "nodes": int(d["nodes"]),
            "script": d["script"]}


def program_fits(n, p):
    """Which of the program's limits refuse n members (empty: none)."""
    why = []
    if n + 1 > LIMITS["participants"]:
        why.append("participants %d > GZ_SIGN_MAX_PARTICIPANTS %d" % (n + 1, LIMITS["participants"]))
    if p["nodes"] > LIMITS["items"]:
        why.append("tree transactions %d > GZ_SIGN_MAX_ITEMS %d" % (p["nodes"], LIMITS["items"]))
    if n > LIMITS["seats"]:
        why.append("seats %d > GZ_LOBBY_MAX_SEATS %d" % (n, LIMITS["seats"]))
    if p["nodes"] > LIMITS["node_tree"]:
        why.append("tree transactions %d > GZ_NODE_MAX_TREE %d" % (p["nodes"], LIMITS["node_tree"]))
    if n + 1 > LIMITS["node_participants"]:
        why.append("participants %d > GZ_NODE_MAX_PARTICIPANTS %d" % (n + 1, LIMITS["node_participants"]))
    return why


# ---------------------------------------------------------------- resources

def meminfo():
    d = {}
    with open("/proc/meminfo") as f:
        for line in f:
            k, v = line.split(":", 1)
            d[k] = int(v.split()[0]) // 1024      # MB
    return d


def load1():
    with open("/proc/loadavg") as f:
        return float(f.read().split()[0])


def last_lines(text, n=15):
    """The last n lines of a tool's output, indented, or a word that it said nothing."""
    lines = [l[:300] for l in text.splitlines() if l.strip()][-n:]
    return "\n".join("    | " + l for l in lines) or "    | (no output)"


def tool_failed(what, code, out, err):
    """Prints a tool's own last lines beside its failure."""
    print("%s ended with %d; its last lines, output then errors:\n%s\n%s"
          % (what, code, last_lines(out), last_lines(err)), flush=True)


class Guard:
    """The ramp's gate and the 2 GB watchdog. why_shut: after a gate that stayed shut, what kept it shut."""

    def __init__(self):
        self.why_shut = ""
        self.procs, self.tripped, self.lock = [], None, threading.Lock()
        self.swap_free = meminfo().get("SwapFree", 0)
        self.low = meminfo()["MemAvailable"]
        threading.Thread(target=self._watch, daemon=True).start()

    def track(self, procs):
        with self.lock:
            self.procs = procs

    def _watch(self):
        while True:
            a = meminfo()["MemAvailable"]
            self.low = min(self.low, a)
            if a < STOP_AVAIL_MB and not self.tripped:
                self.tripped = "available memory %d MB fell below %d MB: every process stopped" % (a, STOP_AVAIL_MB)
                print("STOP: " + self.tripped, flush=True)
                with self.lock:
                    kill_all(self.procs)
            time.sleep(2)

    def _shut(self, loads, avail, grew):
        why = []
        if max(loads) >= GATE_LOAD:
            why.append("1-minute load %.2f to %.2f (it must be below %.1f; it was not in %d)"
                       % (min(loads), max(loads), GATE_LOAD, sum(l >= GATE_LOAD for l in loads)))
        if min(avail) <= GATE_AVAIL_MB:
            why.append("available memory %d to %d MB (it must be above %d MB; it was not in %d)"
                       % (min(avail), max(avail), GATE_AVAIL_MB, sum(a <= GATE_AVAIL_MB for a in avail)))
        if grew:
            why.append("swap growing in %d" % grew)
        return "the gate did not open in %d looks over %d s: %s" % (len(loads), GATE_WAIT_S * (len(loads) - 1), "; ".join(why))

    def gate(self, label):
        """True when the next size may start; waits at most GATE_TRIES times."""
        loads, avail, grew = [], [], 0
        for i in range(GATE_TRIES + 1):
            m, l = meminfo(), load1()
            growing = m.get("SwapFree", 0) < self.swap_free - 16
            self.swap_free = m.get("SwapFree", 0)
            loads.append(l)
            avail.append(m["MemAvailable"])
            grew += growing
            ok = l < GATE_LOAD and m["MemAvailable"] > GATE_AVAIL_MB and not growing and not self.tripped
            print("gate %s: load %.2f, available %d MB, swap free %d MB%s -> %s"
                  % (label, l, m["MemAvailable"], self.swap_free, " (growing)" if growing else "",
                     "go" if ok else "wait" if i < GATE_TRIES else "stop"), flush=True)
            if ok:
                return True
            if self.tripped or i == GATE_TRIES:
                self.why_shut = self.tripped or self._shut(loads, avail, grew)
                return False
            time.sleep(GATE_WAIT_S)
        return False


def rss(pid):
    """(VmRSS, VmHWM) in kB, or (0, 0)."""
    try:
        with open("/proc/%d/status" % pid) as f:
            t = f.read()
        g = lambda k: int(re.search(r"^%s:\s+(\d+)" % k, t, re.M).group(1))  # noqa: E731
        return g("VmRSS"), g("VmHWM")
    except (OSError, AttributeError):
        return 0, 0


# ---------------------------------------------------------------- chain helpers

def sat(btc):
    return int(round(float(btc) * 100000000))


def tx_full(rt, txid):
    try:
        return rt.cli("getrawtransaction", txid, "2")
    except RuntimeError:
        return {}


def tip(rt):
    return int(rt.cli("getblockcount"))


def mine_to(rt, height):
    while tip(rt) < height:
        rt.mine(min(500, height - tip(rt)))


def utxo(rt, txid, vout):
    """The unspent output as gettxout shows it, or None when it is spent or unknown
    (bitcoin-cli prints nothing then, which the kit's cli returns as an empty string)."""
    r = rt.cli("gettxout", txid, str(vout))
    return r if isinstance(r, dict) and r.get("value") is not None else None


def spender(rt, txid, vout, window=30):
    """The txid that spends txid:vout, or None while it is unspent. In the mempool:
    gettxspendingprevout; confirmed: the blocks from the parent's own up to `window`
    later (an anchor's child confirms with its parent or soon after). "unknown" if it
    is spent and its spender is not found there (a check then fails)."""
    r = rt.cli("gettxspendingprevout", json.dumps([{"txid": txid, "vout": vout}]))
    if r and r[0].get("spendingtxid"):
        return r[0]["spendingtxid"]
    if utxo(rt, txid, vout) is not None:
        return None
    tx = tx_full(rt, txid)
    if not tx.get("confirmations"):
        return "unknown"
    h0, top = tip(rt) - tx["confirmations"] + 1, tip(rt)
    for h in range(h0, min(top, h0 + window) + 1):
        for b in rt.cli("getblock", rt.cli("getblockhash", str(h)), "2")["tx"]:
            if any(v.get("txid") == txid and v.get("vout") == vout for v in b["vin"]):
                return b["txid"]
    return "unknown"


def send(rt, raw):
    """(txid, None) when the node takes it, else (None, its reason)."""
    try:
        return rt.cli("sendrawtransaction", raw), None
    except RuntimeError as e:
        return None, str(e)


def ledger(rt, name, txs, funding, named):
    """The satoshi-exact ledger of a factory from the chain: txs are every confirmed
    transaction spending the factory output, directly or not (the tree steps, their
    anchor children, the host's sweeps). What enters (the factory output) equals every
    fee plus every output left unspent; every output left is named and unspent on
    chain. Returns the totals."""
    made = {(tx["txid"], o["n"]): o for tx in txs for o in tx["vout"]}
    spent = {(v["txid"], v["vout"]) for tx in txs for v in tx["vin"]}
    enter = [(v["txid"], v["vout"], sat(v["prevout"]["value"])) for tx in txs for v in tx["vin"]
             if (v["txid"], v["vout"]) not in made]
    left = {k: sat(o["value"]) for k, o in made.items() if k not in spent}
    fees = sum(sat(tx.get("fee", 0)) for tx in txs)
    check([(t, v) for t, v, _ in enter] == [funding[:2]] and enter[0][2] == funding[2],
          "%s ledger: the only coin entering is the factory output %s:%d (%d sat)" % (name, funding[0][:16], funding[1], funding[2]))
    check(sum(a for _, _, a in enter) == sum(left.values()) + fees,
          "%s ledger: factory output %d = fees %d + outputs left %d, to the satoshi"
          % (name, sum(a for _, _, a in enter), fees, sum(left.values())))
    unnamed = [k for k in left if k not in named]
    check(not unnamed, "%s ledger: every output left is named (%d left, unnamed %s)" % (name, len(left), unnamed[:3]))
    # An OP_RETURN (the anchor-only child's one output) is never in the UTXO set: it must carry 0 sat.
    nulldata = [k for k in left if made[k]["scriptPubKey"]["hex"].startswith("6a")]
    check(all(left[k] == 0 for k in nulldata), "%s ledger: the %d OP_RETURN outputs carry 0 sat" % (name, len(nulldata)))
    still = [(k, named.get(k)) for k in left if k not in nulldata and utxo(rt, k[0], k[1]) is None]
    check(not still, "%s ledger: every other output left is unspent on chain (%d; spent: %s)"
          % (name, len(left) - len(nulldata), still[:3]))
    kinds = {}
    for k, a in left.items():
        n = named.get(k, "unnamed").split(" ")[0]
        kinds.setdefault(n, [0, 0])
        kinds[n][0] += 1
        kinds[n][1] += a
    return {"factory_output": funding[2], "fees": fees, "left": sum(left.values()), "left_by_kind": kinds}


# ---------------------------------------------------------------- the tree, as the host holds it

class HeldTree:
    """sweep-tree lines (gazpacho-test --test-sweep) or node/timeout lines (tree_massexit)."""

    def __init__(self):
        self.nodes = {}

    def path(self, leaf):
        p = [leaf]
        while self.nodes[p[-1]]["parent"] >= 0:
            p.append(self.nodes[p[-1]]["parent"])
        return p[::-1]

    def child_of(self, parent, vout):
        for i, x in self.nodes.items():
            if x["parent"] == parent and x["vout"] == vout:
                return i
        return None

    def name_outputs(self, rt, txid_of_node, chosen_leaves, sweeps):
        """Every output of every confirmed tree transaction and sweep, named."""
        named = {}
        for i in txid_of_node:
            x = self.nodes[i]
            tx = tx_full(rt, x["txid"])
            for o in tx.get("vout", []):
                k = (x["txid"], o["n"])
                c = self.child_of(i, o["n"])
                if o["scriptPubKey"]["hex"] == P2A:
                    named[k] = "anchor of node %d" % i
                elif c is not None:
                    named[k] = "tree output to node %d (members %d..%d; the host's deeper sweep, P5)" % (
                        c, self.nodes[c]["first"] + 1, self.nodes[c]["first"] + self.nodes[c]["count"])
                elif i in chosen_leaves:
                    named[k] = "member %d's %s output" % (self.nodes[i]["first"] + 1, "channel" if o["n"] == 0 else "spare")
        for s in sweeps:
            named[(s["txid"], 0)] = "host sweep of root output %d" % s["vout"]
        return named


def held_tree_from_sweep(lines):
    t = HeldTree()
    for x in lines:
        t.nodes[int(x["node"])] = {"parent": int(x["parent"]), "vout": int(x["vout"]), "depth": int(x["depth"]),
                                   "first": int(x["first"]), "count": int(x["count"]), "cltv": int(x["cltv"]),
                                   "txid": x["txid"], "tx": x["tx"]}
    return t


def deepest_pair(t, leaves):
    """Two members at the deepest leaves: the first deepest, and the deepest member
    whose path shares the most steps with it (its sibling where there is one)."""
    depth = {m: len(t.path(leaf)) for m, leaf in leaves.items()}
    d = max(depth.values())
    deep = sorted(m for m in depth if depth[m] == d)
    a = deep[0]
    pa = t.path(leaves[a])
    share = lambda m: sum(1 for x, y in zip(pa, t.path(leaves[m])) if x == y)  # noqa: E731
    b = max(deep[1:], key=lambda m: (share(m), -m)) if len(deep) > 1 else None
    return a, b, d


def exit_bounds(D):
    """exit.md 4.4's placement need, (B - 1) + S_spare + (D + 3) * A + M_host, and the
    least blocks a whole path takes: one per step (D + 2 tree steps) plus burial."""
    return {"placement_need": (EXIT_B - 1) + EXIT_S_SPARE + (D + 3) * EXIT_A + EXIT_M_HOST,
            "allowance_path": (D + 2) * EXIT_A + EXIT_B, "least_path": D + 2 + EXIT_B, "bolt_ceiling": BOLT_MAX_DELAY}


def message_sizes(n, t, leaves):
    """Upper bounds of the signing messages for this tree, from signing.h's formulas
    (GZ_SIGN_MAX_PROPOSAL, _NONCES_MSG, _MSG) with this tree's items and signers in
    place of the engine's maxima. Not measured on the wire."""
    H = LIMITS["rmsg_header"]
    signers = {i: x["count"] + 1 for i, x in t.nodes.items()}
    worst_member = max(leaves, key=lambda m: sum(signers[i] for i in t.path(leaves[m])))
    path = t.path(leaves[worst_member])
    out = {
        "proposal": H + 1024 + LIMITS["funding_tx"] + 130 * (n + 1),
        "member_nonces": H + 64 + len(path) * 134,
        "host_nonces_to_member": H + 64 + sum(6 + signers[i] * 130 for i in path),
        "host_all_items": H + 64 + sum(6 + s * 130 for s in signers.values()),
        "limit_unsplit": H + LIMITS["rmsg_one"],
        "limit_whole": LIMITS["rmsg_whole"],
        "engine_limit_msg": H + 64 + LIMITS["items"] * (6 + LIMITS["signers"] * 130),
        "root_signers": signers[0],
    }
    out["fits_unsplit"] = max(out["proposal"], out["host_nonces_to_member"]) <= out["limit_unsplit"]
    out["fits_whole"] = out["host_all_items"] <= out["limit_whole"]
    return out


# ---------------------------------------------------------------- part 1, the program

def batched_members(w, names, tick, guard):
    ms = {}
    for i in range(0, len(names), BATCH):
        if guard.tripped:
            break
        for n in names[i:i + BATCH]:
            ms[n] = w.member(n, "--member-signing", "auto", *tick)
        guard.track(w.procs)
        time.sleep(3)                              # let the batch settle before the next one
    return ms


def sweep_tool(w, height, *extra):
    src = os.path.join(w.work, "host")
    dst = os.path.join(w.work, "host-copy")
    shutil.rmtree(dst, ignore_errors=True)
    copy_running(src, dst, symlinks=True)          # the first call finds the host still running
    a = w.args("host", "host")
    a[a.index("--data-dir") + 1] = dst
    a += ["--test-sweep", str(height), "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"] + list(extra)
    r = subprocess.run(a, capture_output=True, text=True, timeout=300)
    kv = lambda l: dict(x.split("=", 1) for x in l.split()[1:] if "=" in x)  # noqa: E731
    lines = r.stdout.splitlines()
    if r.returncode or any(l.startswith("sweep-error") for l in lines):
        tool_failed("the host's tool (--test-sweep %s)" % height, r.returncode, r.stdout, r.stderr)
    return {k: [kv(l) for l in lines if l.startswith("sweep-" + k + " ") or l.startswith("sweep-" + k + "\t")]
            for k in ("round", "tree", "refused", "spend")} | {
        "error": [l for l in lines if l.startswith("sweep-error")] + ([r.stderr.strip()[-300:]] if r.returncode else [])}


def leave_alone(rt, m, t, name, who):
    """The node's leave-alone commands (local-api.md 16.3): the preview, then the confirm
    with its id; one block every two seconds until the exit ends."""
    mark = m.mark()
    m.send(cmd(0x0701, (12, t.scope)))
    pre = m.wait_for(r'command-result id=\S* status=200 error=\S* params=\{"preview_id":"([0-9a-f]{32})",'
                     r'"amount_sat_estimate":0,"fee_sat_estimate":0,"blocks":(\d+)\}', timeout=60, start=mark)
    if not check(pre is not None, "%s: %s's leave-alone preview answers 200" % (name, who)):
        return None
    mark = m.mark()
    m.send(cmd(0x0702, (12, t.scope), (14, bytes.fromhex(pre.group(1))), (16, struct.pack(">Q", 0))))
    res = m.wait_for(r"command-result id=\S* status=(\d+)", timeout=60, start=mark)
    if not check(res is not None and res.group(1) == "202", "%s: %s leaves alone (202; got %s)"
                 % (name, who, res.group(0) if res else "nothing")):
        return None
    h0 = tip(rt)
    end = time.time() + 900
    while time.time() < end and not slice1.has(m, r"exit_ended"):
        rt.mine(1)
        time.sleep(2)
    ok = check(slice1.has(m, r"exit_ended") and not slice1.has(m, r"unexplained_spend"),
               "%s: %s's exit ends, no unexplained spend" % (name, who))
    return {"blocks_preview": int(pre.group(2)), "start_tip": h0, "end_tip": tip(rt)} if ok else None


def program_size(exe, tool, work, rt, n, guard, report):
    name = "program %d" % n
    p = params(tool, n)
    refuse = program_fits(n, p)
    rec = {"members": n, "shape": p["levels"], "depth": p["D"], "tree_tx": p["nodes"], "funding_amount": p["funding"],
           "expected_refusal": refuse, "processes": "separate"}
    report["program"].append(rec)
    print("%s: shape %s, depth %d, %d tree transactions, funding %d sat; the program's limits %s"
          % (name, p["levels"], p["D"], p["nodes"], p["funding"], "; ".join(refuse) or "allow it"), flush=True)
    w = slice1.ChainWorld(exe, work, "p%d" % n, rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return False
        coin_sat = p["funding"] + 200000
        coin_txid = rt.pay(addr, coin_sat)
        coin_vout = [o["n"] for o in tx_full(rt, coin_txid)["vout"] if o["scriptPubKey"].get("address") == addr][0]
        coin_unspent = lambda: utxo(rt, coin_txid, coin_vout) is not None  # noqa: E731
        h = w.host(*tick)
        guard.track(w.procs)
        if not check(started(h) and w.hkey is not None, "%s: the host starts" % name):
            return False
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % coin_sat, timeout=60) is not None,
              "%s: the host's wallet finds its coin" % name)
        t = BigTerms(w.hkey, 3600, n)
        mark = h.mark()
        w.open(h, t)
        opened = h.wait_for(r"slot-opened scope=%s .*role=host|command-result id=\S* status=(\d+) error=(\S+)" % t.tag,
                            timeout=30, start=mark)
        if opened is None or "slot-opened" not in opened.group(0):
            rec["refused_at"] = "the host's open: %s" % (opened.group(0) if opened else "no answer")
            check(bool(refuse), "%s: the lobby's open is refused only where a limit says so (%s)" % (name, rec["refused_at"]))
            check(not slice1.has(h, r"broadcast-queued") and coin_unspent(),
                  "%s: refused cleanly: nothing broadcast, the host's coin unspent" % name)
            rec["memory_kb"] = {"host": rss(h.p.pid)}
            print("%s: refused at the open (%s); no member started" % (name, rec["refused_at"]), flush=True)
            return True
        names = ["m%d" % (i + 1) for i in range(n)]
        ms = batched_members(w, names, tick, guard)
        if not check(not guard.tripped and all(started(m) for m in ms.values()), "%s: %d members start, in batches of %d"
                     % (name, n, BATCH)):
            return False
        for i, nm in enumerate(names):
            w.join(ms[nm], t)
            if i % BATCH == BATCH - 1:
                time.sleep(1)
        t0 = time.time()
        signed = slice1.state(h, t, "host", slice1.FUNDING, timeout=600 + 20 * n)
        procs = [h] + list(ms.values())
        mem = {pr.name: rss(pr.p.pid) for pr in procs}
        rec["memory_kb"] = {"host": mem[h.name],
                            "member_rss_mean": sum(mem[m.name][0] for m in ms.values()) // max(1, len(ms)),
                            "member_rss_max": max(mem[m.name][0] for m in ms.values()),
                            "member_hwm_max": max(mem[m.name][1] for m in ms.values()),
                            "all_rss_sum": sum(v[0] for v in mem.values()),
                            "all_hwm_sum": sum(v[1] for v in mem.values())}
        hwm_max = max(v[1] for v in mem.values())
        print("%s: peak memory per process (kB): %s; largest %d, total %d for %d processes"
              % (name, " ".join("%s=%d" % (k, v[1]) for k, v in sorted(mem.items())), hwm_max,
                 rec["memory_kb"]["all_hwm_sum"], len(mem)), flush=True)
        check(0 < hwm_max <= PROC_HWM_KB and all(v[1] > 0 for v in mem.values()),
              "%s: every process's peak memory at most %d kB (largest %d kB)" % (name, PROC_HWM_KB, hwm_max))
        check(rec["memory_kb"]["all_hwm_sum"] <= len(mem) * PROC_HWM_KB,
              "%s: the factory's %d processes peak at most %d kB together (%d kB)"
              % (name, len(mem), len(mem) * PROC_HWM_KB, rec["memory_kb"]["all_hwm_sum"]))
        rec["lowest_available_mb"] = guard.low
        if refuse:
            # The finding: where the program refuses. Clean: no funding, the coin unspent, nobody Live.
            time.sleep(20)
            lines = [l for pr in procs for l in pr.lines
                     if re.search(r"sign-begin-refused|lobby-note code|sign-refused|sign-abort|command-result id=\S* status=4", l)]
            rec["refused_at"] = sorted(set(re.sub(r"scope=\S+ ", "", l)[:160] for l in lines))[:8]
            check(not signed, "%s: the round is not signed (the program's limits: %s)" % (name, "; ".join(refuse)))
            check(not slice1.has(h, r"broadcast-queued") and not any(slice1.has(pr, r"fund-report scope=%s kind=1" % t.tag) for pr in procs),
                  "%s: refused cleanly: no funding broadcast, nobody Live" % name)
            check(coin_unspent(), "%s: the host's coin is unspent" % name)
            check(bool(rec["refused_at"]), "%s: the refusal is reported (%s)" % (name, rec["refused_at"][:2]))
            print("%s: refused: %s" % (name, rec["refused_at"]), flush=True)
            return True
        if not check(signed, "%s: the round is signed" % name):
            return False
        b = h.find(r"sign-begin scope=%s" % t.tag)[0]
        e = h.find(r"lobby scope=%s role=host state=%d\b" % (t.tag, slice1.FUNDING))[0]
        rec["signing_s"] = round(h.times[e] - h.times[b], 1) if b is not None and e is not None else round(time.time() - t0, 1)
        ftxid = slice1.funding_txid(h, t)
        if not check(ftxid is not None and slice1.bury(rt, procs, t, timeout=300 + 5 * n), "%s: every party goes Live" % name):
            return False
        ftx = tx_full(rt, ftxid)
        rec["funding_fee"] = sat(ftx["fee"])
        rec["funding_vsize"] = ftx["vsize"]
        check(rec["funding_fee"] >= ftx["vsize"] * 0.1 and rec["funding_fee"] < ftx["vsize"] * 0.2 + 2,
              "%s: the funding pays 0.1 sat/vB (%d sat, %d vB)" % (name, rec["funding_fee"], ftx["vsize"]))
        plans = {}
        for nm, m in ms.items():
            hit = m.wait_for(r"exit-plan scope=%s steps=(\d+)" % t.tag, timeout=60)
            if hit:
                plans[nm] = [(m.wait_for(r"exit-plan-step scope=%s i=%d txid=([0-9a-f]{64})" % (t.tag, i), timeout=5) or [None, None])[1]
                             for i in range(int(hit.group(1)))]
        check(len(plans) == n, "%s: every member saved its exit plan at Live (%d of %d)" % (name, len(plans), n))
        # S2: the host stops; every member but the two at the deepest leaves stops (X-7).
        sw = sweep_tool(w, tip(rt))
        if not check(not sw["error"] and len(sw["round"]) == 1 and sw["tree"], "%s: the host's tool reads its signed tree" % name):
            return False
        tr = held_tree_from_sweep(sw["tree"])
        leaves = {x["first"] + 1: i for i, x in tr.nodes.items() if x["count"] == 1 and tr.child_of(i, 0) is None}
        rec["message_bytes"] = message_sizes(n, tr, leaves)
        a, bm, d = deepest_pair(tr, leaves)
        rec["deepest_path_tx"] = d
        # Tree order is not the processes' names: each process is the member whose leaf its plan ends at.
        proc_of = {}
        for nm, plan in plans.items():
            for m, leaf in leaves.items():
                if plan and plan[-1] == tr.nodes[leaf]["txid"]:
                    proc_of[m] = nm
        check(len(proc_of) == n and len(set(proc_of.values())) == n,
              "%s: each member's plan ends at its own leaf in the host's signed tree (%d of %d)" % (name, len(proc_of), n))
        for m in (a, bm):
            check(plans.get(proc_of.get(m)) == [tr.nodes[i]["txid"] for i in tr.path(leaves[m])],
                  "%s: %s's plan (tree member %d) is its path in the host's signed tree (%d steps)"
                  % (name, proc_of.get(m), m, d))
        if a not in proc_of or bm not in proc_of:
            return False
        kill_all([h])
        for nm, m in ms.items():
            if nm not in (proc_of[a], proc_of[bm]):
                m.stop()
        rt.mine(1)
        time.sleep(2)
        exits = []
        for m in (a, bm):
            r = leave_alone(rt, ms[proc_of[m]], t, name, "%s (tree member %d)" % (proc_of[m], m))
            if r is None:
                return False
            exits.append(r)
        pa, pb = tr.path(leaves[a]), tr.path(leaves[bm])
        on = set(pa) | set(pb)
        txs = {i: tx_full(rt, tr.nodes[i]["txid"]) for i in tr.nodes}
        conf = {i for i, x in txs.items() if x and x.get("confirmations", 0) > 0}
        check(conf == on, "%s: on chain exactly the two paths (%d steps; %d tree transactions confirmed)" % (name, len(on), len(conf)))
        shared = sum(1 for x, y in zip(pa, pb) if x == y)
        heights = {i: tip(rt) - txs[i]["confirmations"] + 1 for i in conf}
        check(all(heights[i] <= exits[0]["end_tip"] for i in pa) and all(heights[i] > exits[0]["end_tip"] for i in pb[shared:]),
              "%s: S3: the second member sent only its own %d steps; %d were shared" % (name, len(pb) - shared, shared))
        rec["exits"] = [{"member": m, "steps": len(tr.path(leaves[m])), "blocks": r["end_tip"] - r["start_tip"],
                         "start_tip": r["start_tip"], "preview_blocks": r["blocks_preview"],
                         "step_heights": [heights[i] for i in tr.path(leaves[m])]} for m, r in zip((a, bm), exits)]
        for m in (a, bm):
            ms[proc_of[m]].stop()
        return host_sweep_and_ledger(rt, name, tr, conf, (ftxid, 0, sat(ftx["vout"][0]["value"])), leaves, (a, bm), rec,
                                     lambda height, *x: sweep_tool(w, height, *x)["spend"],
                                     lambda height: sweep_tool(w, height)["refused"])
    finally:
        w.stop()
        kill_all(w.procs)
        guard.track([])


def host_sweep_and_ledger(rt, name, tr, conf, funding, leaves, chosen, rec, spends_at, refused_at):
    """S4: the host's timeout spends of the root outputs not on a published path: the
    tool refuses them at L - 1, they are sent and mined at L. Then the ledger."""
    kids = [i for i, x in tr.nodes.items() if x["parent"] == 0]
    L = max(tr.nodes[i]["cltv"] for i in kids)
    E_minus = {i: tr.nodes[i]["cltv"] for i in tr.nodes}
    rec["timeouts"] = {"root_outputs_L": L, "lowest_cltv": min(v for v in E_minus.values() if v),
                       "spread": L - min(v for v in E_minus.values() if v)}
    mine_to(rt, L - 1)
    if refused_at is not None:
        r = refused_at(L - 1)
        check(sorted(int(x["node"]) for x in r if x.get("why") == "not-yet") == sorted(kids),
              "%s: at tip L - 1 = %d the host's tool refuses every root-output spend (not yet)" % (name, L - 1))
    mine_to(rt, L)
    sweeps = []
    root = tr.nodes[0]["txid"]
    for x in spends_at(L):
        i = int(x["node"])
        if i in conf:
            continue                                          # spent by a member's path
        txid, why = send(rt, x["tx"])
        check(txid is not None, "%s: the host's spend of root output %d (node %d) is taken%s" % (name, int(x["vout"]), i,
                                                                                               "" if txid else ": " + why[:120]))
        if txid:
            sweeps.append({"node": i, "vout": int(x["vout"]), "txid": txid, "fee": int(x["fee"]), "out": int(x["out"])})
    rt.mine(BURIAL)
    sw_txs = [tx_full(rt, s["txid"]) for s in sweeps]
    check(all(s.get("confirmations", 0) >= BURIAL for s in sw_txs), "%s: the host's %d sweeps are buried" % (name, len(sweeps)))
    check(all(s.get("fee") and sat(s["fee"]) >= s["vsize"] * 0.1 and sat(s["fee"]) < s["vsize"] * 0.2 + 2 for s in sw_txs),
          "%s: each sweep pays 0.1 sat/vB" % name)
    outs = [o for o in tx_full(rt, root)["vout"] if o["scriptPubKey"]["hex"] != P2A]
    path_txs = [tx_full(rt, tr.nodes[i]["txid"]) for i in sorted(conf)]
    uses = {o["n"]: sum(1 for tx in path_txs + sw_txs for v in tx["vin"] if v["txid"] == root and v["vout"] == o["n"])
            for o in outs}
    check(len(outs) == len(kids) and all(u == 1 for u in uses.values()) and all(utxo(rt, root, n) is None for n in uses),
          "%s: every root output (%d) is spent exactly once, by a path step or a host sweep (%s)" % (name, len(outs), uses))
    # The tree transactions and their anchor children, and the sweeps.
    txs = [tx_full(rt, tr.nodes[i]["txid"]) for i in sorted(conf)]
    children = []
    for tx in txs:
        for o in tx["vout"]:
            if o["scriptPubKey"]["hex"] == P2A:
                s = spender(rt, tx["txid"], o["n"])
                check(s != "unknown", "%s: the anchor of %s is unspent or spent by a child found on chain" % (name, tx["txid"][:16]))
                if s and s != "unknown":
                    children.append(tx_full(rt, s))
    named = tr.name_outputs(rt, sorted(conf), {leaves[m] for m in chosen}, sweeps)
    for c in children:
        for o in c["vout"]:
            named[(c["txid"], o["n"])] = "anchor-child output (%s)" % ("OP_RETURN" if o["scriptPubKey"]["hex"].startswith("6a")
                                                                         else o["scriptPubKey"]["hex"][:12])
    rec["ledger"] = ledger(rt, name, txs + children + sw_txs, funding, named)
    rec["path_fees"] = sum(sat(tx["fee"]) for tx in txs)
    rec["anchors"] = {"count": len(txs), "sat": ANCHOR_SAT * len(txs), "spent_by_child": len(children)}
    rec["sweeps"] = {"count": len(sweeps), "fees": sum(s["fee"] for s in sweeps), "back": sum(s["out"] for s in sweeps)}
    rec["bounds"] = exit_bounds(rec["depth"])
    worst = max(x["blocks"] for x in rec["exits"])
    rec["bounds"]["worst_exit_blocks"] = worst
    rec["bounds"]["within_allowance"] = worst <= rec["bounds"]["allowance_path"]
    # Hard: every exit ended before the first host timeout on its path could be used, and the
    # placement need and the exit stay under BOLT's ceiling. The allowance A is a proposed
    # constant (exit.md 4.3, "measured by S2"): recorded, not asserted.
    first_timeout = {x["member"]: min(tr.nodes[i]["cltv"] for i in tr.path(leaves[x["member"]]) if tr.nodes[i]["cltv"])
                     for x in rec["exits"]}
    check(all(x["start_tip"] + x["blocks"] < first_timeout[x["member"]] for x in rec["exits"] if x.get("start_tip")),
          "%s: each exit ended before the first host timeout on its path (%s)" % (name, first_timeout))
    check(worst < BOLT_MAX_DELAY and rec["bounds"]["placement_need"] < BOLT_MAX_DELAY,
          "%s: the slowest exit took %d blocks (least %d; allowance (D+2)A+B %d: %s); placement needs %d; both < %d"
          % (name, worst, rec["bounds"]["least_path"], rec["bounds"]["allowance_path"],
             "within" if rec["bounds"]["within_allowance"] else "OVER", rec["bounds"]["placement_need"], BOLT_MAX_DELAY))
    return True


# ---------------------------------------------------------------- part 2, one process

def tree_size(tool, work, rt, n, guard, report):
    name = "one-process %d" % n
    p = params(tool, n)
    rec = {"members": n, "shape": p["levels"], "depth": p["D"], "tree_tx": p["nodes"], "funding_amount": p["funding"],
           "processes": "one (tree_massexit, every key in one process)", "program_limits": program_fits(n, p)}
    report["one_process"].append(rec)
    addr = rt.cli("decodescript", p["script"])["address"]
    host_addr = rt.cli("-rpcwallet=miner", "getnewaddress", "", "bech32m")
    host_script = rt.cli("-rpcwallet=miner", "getaddressinfo", host_addr)["scriptPubKey"]
    ftxid = rt.pay(addr, p["funding"])
    ftx = tx_full(rt, ftxid)
    vout = [o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == p["script"]][0]
    rec["funding_fee"], rec["funding_vsize"] = sat(ftx["fee"]), ftx["vsize"]
    E = tip(rt) + 400
    t0 = time.time()
    # The child's own peak memory and time, from wait4 (the build is too short to sample).
    with open(os.path.join(work, "tree-%d.txt" % n), "w+") as fo, open(os.path.join(work, "tree-%d.err" % n), "w+") as fe:
        r = subprocess.Popen([tool, "build", str(n), str(RATE), shape_for(n), ftxid, str(vout), str(p["funding"]), str(E),
                              host_script], stdout=fo, stderr=fe)
        _, status, use = os.wait4(r.pid, 0)
        r.returncode = os.waitstatus_to_exitcode(status)
        fo.seek(0)
        fe.seek(0)
        out, err = fo.read(), fe.read()
    rec["signing_s"] = round(time.time() - t0, 2)
    rec["signing_cpu_s"] = round(use.ru_utime + use.ru_stime, 2)
    rec["memory_kb"] = {"tree_massexit_peak": use.ru_maxrss}
    if r.returncode:
        tool_failed("tree_massexit build %d" % n, r.returncode, out, err)
    if not check(r.returncode == 0, "%s: the tree is built by the rules and the import, byte for byte, and signed (%s)"
                 % (name, err.strip()[-200:])):
        return False
    tr = HeldTree()
    leaves, sweeps = {}, []
    for line in out.splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == "node":
            d = dict(zip(w[0::2], w[1::2]))
            tr.nodes[int(d["node"])] = {"parent": int(d["parent"]), "vout": int(d["vout"]), "txid": d["txid"], "tx": d["tx"],
                                        "signers": int(d["signers"]), "seq": int(d["seq"])}
        elif w[0] == "member":
            d = dict(zip(w[0::2], w[1::2]))
            leaves[int(d["member"])] = int(d["leaf"])
        elif w[0] == "timeout":
            d = dict(zip(w[1::2], w[2::2]))
            tr.nodes[int(d["node"])].update(depth=int(d["depth"]), cltv=int(d["cltv"]))
        elif w[0] == "sweep":
            d = dict(zip(w[1::2], w[2::2]))
            sweeps.append({k: d[k] for k in ("node", "vout", "fee", "out", "tx")})
    for i, x in tr.nodes.items():
        x["count"] = x["signers"] - 1
    # first: the members under a node, in order (the leaf's member for a leaf)
    owner = {}
    for m, leaf in leaves.items():
        for i in tr.path(leaf):
            owner.setdefault(i, []).append(m)
    for i, x in tr.nodes.items():
        x["first"] = min(owner.get(i, [1])) - 1
    check(len(leaves) == n and len(tr.nodes) == p["nodes"], "%s: %d members, %d tree transactions" % (name, len(leaves), len(tr.nodes)))
    rec["message_bytes"] = message_sizes(n, tr, leaves)
    a, bm, d = deepest_pair(tr, leaves)
    rec["deepest_path_tx"] = d
    exits = []
    for m in (a, bm):
        start = tip(rt)
        for i in tr.path(leaves[m]):
            if tx_full(rt, tr.nodes[i]["txid"]).get("confirmations", 0) > 0:
                continue
            for _ in range(300):
                txid, why = send(rt, tr.nodes[i]["tx"])
                if txid or "non-BIP68-final" not in (why or ""):
                    break
                rt.mine(1)
            if not check(txid == tr.nodes[i]["txid"], "%s: m%d's step node %d is taken (%s)" % (name, m, i, (why or "")[:120])):
                return False
            rt.mine(1)
        rt.mine(BURIAL - 1)
        exits.append({"member": m, "steps": len(tr.path(leaves[m])), "blocks": tip(rt) - start, "preview_blocks": None,
                      "start_tip": start, "pace": "the harness's own: one block a step, no exit engine"})
    rec["exits"] = exits
    conf = {i for i in tr.nodes if tx_full(rt, tr.nodes[i]["txid"]).get("confirmations", 0) > 0}
    pa, pb = tr.path(leaves[a]), tr.path(leaves[bm])
    check(conf == set(pa) | set(pb), "%s: on chain exactly the two paths (%d steps)" % (name, len(conf)))
    funding = (ftxid, vout, p["funding"])
    ok = host_sweep_and_ledger(rt, name, tr, conf, funding, leaves, (a, bm), rec,
                               lambda height, *x: sweeps, None)
    return ok


# ---------------------------------------------------------------- main

def main():
    args = sys.argv[1:]
    opt = lambda k, d: args[args.index(k) + 1] if k in args else d  # noqa: E731
    pos = [a for i, a in enumerate(args) if not a.startswith("--") and (i == 0 or not args[i - 1].startswith("--"))]
    if len(pos) < 3:
        print(__doc__)
        return 2
    exe, tool, work = pos[0], pos[1], pos[2]
    bindir = pos[3] if len(pos) > 3 and pos[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    asked = [int(x) for x in opt("--sizes", "16,32,64,127").split(",")]
    # The program's ceiling joins the ramp: the most members its limits allow.
    ceiling = max(k for k in range(3, LIMITS["participants"]) if not program_fits(k, params(tool, k)))
    sizes = sorted(set(asked) | ({ceiling} if min(asked) < ceiling < max(asked) else set()))
    tree_sizes = [int(x) for x in opt("--tree-sizes", "64,127").split(",") if x]
    report = {"limits": LIMITS, "program_ceiling": ceiling, "program": [], "one_process": [], "stopped": None}
    print("the program's ceiling: %d members; the ramp: %s; one process: %s" % (ceiling, sizes, tree_sizes), flush=True)
    guard = Guard()
    rt = slice1.Regtest(bindir, work)
    ran = None
    try:
        for kind, n in [("program", n) for n in sizes] + [("one-process", n) for n in tree_sizes]:
            if not guard.gate("%s %d" % (kind, n)):
                report["stopped"] = "before %s %d: %s" % (kind, n, guard.why_shut)
                check(False, "%s; the ramp stopped %s" % ("NOT RUN, no size was tried, so nothing is said of the program" if ran is None
                                                          else "the last size that ran: %s" % ran, report["stopped"]))
                break
            ran = "%s %d" % (kind, n)
            ok = (program_size(exe, tool, work, rt, n, guard, report) if kind == "program"
                  else tree_size(tool, work, rt, n, guard, report))
            if guard.tripped:
                report["stopped"] = "during %s %d: %s" % (kind, n, guard.tripped)
                check(False, "the watchdog stopped %s" % report["stopped"])
                break
            if not ok:
                break
    finally:
        rt.stop()
        report["lowest_available_mb"] = guard.low
        with open(os.path.join(work, "big-factory.json"), "w") as f:
            json.dump(report, f, indent=1, sort_keys=True)
        print("report: %s" % os.path.join(work, "big-factory.json"), flush=True)
    return check.result("program_big_factory", work)


if __name__ == "__main__":
    sys.exit(main())
