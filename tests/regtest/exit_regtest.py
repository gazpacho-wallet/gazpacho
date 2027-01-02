#!/usr/bin/env python3
"""The member's exit engine on its design-2 payouts, on a real Bitcoin Core regtest node.

DESIGN-2-BUILD.md 4.1, pieces W1 (exit.md 6.4) and W2. Built on tentative
owner decisions (2026-12-07); to be compared with the owner's final
answers. THE KEYS ARE TEST KEYS.

tests/regtest/exit_regtest builds a T1-4 design-2 tree at 0.1 sat/vB, its
payouts, signs them with the test keys, and runs the exit engine of one
member; this script is the engine's chain view (watches answered from the
node: confirmed spends from the blocks, mempool spends from
gettxspendingprevout) and carries out its broadcasts (sendrawtransaction,
submitpackage). Each scenario has its own funding output and E:

  RD2-1  the host gone, nothing published: at E, and not before, the engine
         sends the distribution (never the root kickoff); it is mined,
         buried at B, and exit_ended names it: 201,143 to member 1.
  RD2-2  the root kickoff published before E: at E the engine sends the
         payout of the root output on member 3's path (201,016), never the
         distribution or the next tree transaction.
  RD2-3  member 1's path published down to its leaf kickoff (D2-5; R-B0-1,
         calm): at E the engine sends the kickoff payout (B0-1; exit.md 3.1,
         owner OD-1 (a)) with its anchor-only child, never the leaf
         transaction: 200,510 to member 1, the host 0.
  R-B0-1 spike: the same, member 1 coinless, with a fee spike from before
         E: blocks take only packages of at least 10 sat/vB (generateblock
         picks them by ancestor rate; the relay floor stays 0.1 sat/vB).
         At E - 1 the node refuses the kickoff payout as non-final; at E the
         engine sends it with its anchor-only child, not mined; at E + 1
         (CLIMB) a child on member 1's own output of exactly
         ceil(10,000 x (124 + 111) / 1000) - 13 = 2,337 replaces it; the
         package (10.0 sat/vB) is mined during the spike; member 1 keeps
         exactly 198,173, its only input the payout's own output; the leaf
         transaction never broadcast, never confirmed.
  R-B0-1 relay floor (B0-1 fix round, revkpa M1, revkpb M1): the same, the
         spike as a real relay floor: the node restarted with
         -minrelaytxfee=0.00005 (5 sat/vB) at E - 1, so at E it refuses the
         anchor-only package itself (1.34 sat/vB) and the payout is in no
         mempool. In that tip the engine sends the kickoff payout with a
         child on member 1's own output of exactly 2,337, accepted; both
         are mined in block E + 1; member 1 keeps exactly 198,173.
  RD2-6  member 2's leaf transaction on chain and the host's commitment of
         its channel output in the mempool (kept out of blocks): the engine
         sends the channel payout with a child on member 2's own output,
         raising the child's fee a quarter a tip until the package replaces
         the commitment; mined, both payouts received. Then with a gain of
         50 sat (the commitment paying the member all but 50): no bid above
         50, the commitment is never replaced, it is mined, and the exit ends
         mixed with the spare payout received.
RD2-4, RD2-5 and RD2-7 need the channel engine or the host's H2 (not built).

  W3     RD2-1 with the wallet locked (DESIGN-2-BUILD.md 4.1 piece W3): the
         unlocked node writes the bundle (watch.gzw, sealed under the key
         store's KB) from its exit_plan and payouts_held records; then the
         locked watcher, holding only the bundle and KB (no tree, no key, no
         journal), runs member 2's engine: nothing before E, at E the
         distribution with its anchor-only child, buried at B: 201,142 to
         member 2 (201,143, 201,142, 201,142, 201,142 to the four, the anchor
         240, the fee 26), no child of its own (it cannot sign), never the
         root kickoff. At the unlock the node's own engine, whose journal never
         saw the watcher's sends, takes its decisions from the chain: it ends
         distribution and sends nothing new. With rule 1 off (the bundle's
         payouts kept from the locked engine; EXIT_REGTEST_OFF1, the third
         argument) the watcher sends nothing through E + 3B: the funding output
         stays unspent and member 3 holds 0 while locked.

It starts its own regtest bitcoind (own datadir, a free RPC port on
127.0.0.1, listen=0, no peers), runs, and stops it.

usage: exit_regtest.py EXIT_REGTEST WORKDIR [EXIT_REGTEST_OFF1 [GAZPACHO_TEST]]
With GAZPACHO_TEST, W3's bundle is the member program's own, written from
its journal at an unlocked start (quick read of #207, M1).
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import base64
import http.client
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-exit"
RATE = 100   # sat/kvB: the owner's 0.1 sat/vB
N = 4
END_HOW = {10: "paid_at_end_date", 11: "distribution", 15: "mixed"}


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir):
        self.bindir, self.datadir, self.port = bindir, datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        self.start()

    def start(self, minrelay="0.000001"):
        """Start bitcoind; `minrelay` its relay floor in BTC/kvB (0.1 sat/vB by default)."""
        subprocess.run([os.path.join(self.bindir, "bitcoind"), "-regtest", "-datadir=" + self.datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", f"-minrelaytxfee={minrelay}", "-fallbackfee=0.0001",
                        "-printtoconsole=0", "-txindex=1"], check=True)
        self.cookie = os.path.join(self.datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)

    def restart(self, minrelay="0.000001"):
        """Stop and start again with another relay floor (the wallet loaded again)."""
        self.stop()
        self.start(minrelay)
        for _ in range(100):
            try:
                self.rpc("getblockcount")
                break
            except Exception:
                time.sleep(0.1)
        if WALLET not in self.rpc("listwallets"):
            self.rpc("loadwallet", WALLET)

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


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed: {r.stderr.strip()}")
    return r.stdout


def sats(v):
    return round(v * 1e8)


class Engine:
    """The driver: one command a line, the engine's actions back, then "end"."""

    def __init__(self, tool, args, mode="run"):
        self.p = subprocess.Popen([tool, mode] + [str(a) for a in args], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True, bufsize=1)
        self.nodes, self.held, self.B = [], [], None
        first = self.read()
        for w in first["facts"]:
            if w[0] == "B":
                self.B = int(w[1])
            elif w[0] == "node":
                self.nodes.append({"txid": w[3], "tx": w[5]})
            elif w[0] == "held":
                self.held.append({"j": int(w[1]), "kind": int(w[3]), "txid": w[5], "spent": (w[7], int(w[8])),
                                  "own": int(w[10]), "amount": int(w[12]), "tx": w[14] if len(w) > 14 else None})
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
            if w[0] in ("B", "node", "held"):
                facts.append(w)
            else:
                actions.append(w)

    def cmd(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self.read()["actions"]

    def quit(self):
        self.p.stdin.write("quit\n")
        self.p.stdin.flush()
        self.p.wait(timeout=30)


# Bitcoin Core's fee reject words, as program/pchain.c's gzp_refusal_class lists them (B0-1 fix rounds 2 and 3)
FEE_WORDS = ("min relay fee not met", "mempool min fee not met", "insufficient fee", "insufficient feerate",
             "insufficient anti-dos fees", "fee-too-low", "fee too low", "feerate too low", "mempool full")


class View:
    """The chain view of one engine, from the node."""

    def __init__(self, node, eng, log):
        self.node, self.eng, self.log = node, eng, log
        self.watch_out, self.watch_tx = {}, {}
        self.spends = {}                  # (txid, vout) -> (spender, height), confirmed
        self.scanned = node.rpc("getblockcount") - 300
        self.packages, self.broadcasts, self.bumps, self.saves, self.logs = [], [], [], [], []
        self.ended = None
        self.tip = None
        self.queue = []
        self.step_states = []             # the payout steps' states saved (kind 4 or 5), in order
        self.drop_after_save = None       # a crash test: drop this batch's broadcasts after a payout step saved in it
        self.dropping = False
        self.handle(eng.first_actions)

    def scan(self):
        h = self.node.rpc("getblockcount")
        # a reorganisation is not part of these scenarios: blocks are only added
        for height in range(max(self.scanned + 1, 1), h + 1):
            b = self.node.rpc("getblock", self.node.rpc("getblockhash", height), 2)
            for tx in b["tx"]:
                for vin in tx["vin"]:
                    if "txid" in vin:
                        self.spends[(vin["txid"], vin["vout"])] = (tx["txid"], height)
        self.scanned = h
        return h

    def state(self, op):
        if op in self.spends:
            s, h = self.spends[op]
            return s, h, self.tip - h + 1
        r = self.node.rpc("gettxspendingprevout", [{"txid": op[0], "vout": op[1]}])
        if r and r[0].get("spendingtxid"):
            return r[0]["spendingtxid"], 0, 0
        return None

    def txstate(self, txid):
        try:
            t = self.node.rpc("getrawtransaction", txid, True)
        except RuntimeError:
            return None
        c = t.get("confirmations", 0)
        return (self.tip - c + 1, c) if c else None

    def report(self, op, first):
        st = self.state(op)
        if st is not None and (first or st != self.watch_out[op]):
            self.watch_out[op] = st
            self.queue.append(f"spent {op[0]} {op[1]} {st[0]} {st[1]} {st[2]}")

    def report_tx(self, txid, first):
        st = self.txstate(txid)
        last = self.watch_tx[txid]
        if st is not None and (first or st != last):
            self.queue.append(f"txconf {txid} {st[0]} {st[1]}")
        elif st is None and last is not None:
            self.queue.append(f"txgone {txid}")
        self.watch_tx[txid] = st

    @staticmethod
    def word_of(err):
        """The class of one refusal's words, as the program's gzp_refusal_class reads them."""
        e = (err or "").lower()
        if "non-final" in e or "non-bip68-final" in e:
            return "nonfinal"
        if any(p in e for p in FEE_WORDS):
            return "fee"
        if "missingorspent" in e or "missing-inputs" in e or "missing inputs" in e:
            return "missing"
        return "other"

    @classmethod
    def package_word(cls, parent_err, child_err, msg):
        """A refused package's class as the program passes it (gzp_package_class; B0-1 fix round 3, revkp3a M1):
        the parent's own error if it gives a class, else the child's, else the pair's package_msg (Bitcoin Core 28 to
        30 write "transaction failed" there whenever a transaction fails). Both results carry it."""
        for e in (parent_err, child_err):
            if e and cls.word_of(e) != "other":
                return cls.word_of(e)
        return cls.word_of(msg)

    def result_of(self, txid, err, word=None):
        if txid in self.node.rpc("getrawmempool") or self.txstate(txid) is not None:
            return "ok"
        return word if word is not None else self.word_of(err)

    def handle(self, actions):
        for w in actions:
            k = w[0]
            if k == "save":
                self.saves.append(int(w[1], 16))
                d = dict(zip(w[2::2], w[3::2]))
                if "kind" in d and int(d["kind"]) >= 4:
                    self.step_states.append(int(d["state"]))
                    if self.drop_after_save is not None and int(d["state"]) == self.drop_after_save:
                        self.dropping, self.drop_after_save = True, None
            elif k == "log":
                self.logs.append(" ".join(w[1:]))
            elif k == "bump":
                self.bumps.append((self.tip, int(w[1])))
            elif k == "ended":
                self.ended = int(w[1])
            elif k == "watch":
                op = (w[1], int(w[2]))
                self.watch_out[op] = None
                self.report(op, True)
                self.queue.append(f"wsynced {op[0]} {op[1]}")
            elif k == "watchtx":
                self.watch_tx[w[1]] = None
                self.report_tx(w[1], True)
                self.queue.append(f"wsyncedtx {w[1]}")
            elif k == "unwatch":
                if int(w[2]) == 0xffffffff:
                    self.watch_tx.pop(w[1], None)
                else:
                    self.watch_out.pop((w[1], int(w[2])), None)
            elif k in ("broadcast", "package") and self.dropping:
                continue                  # the program died before it sent these
            elif k == "broadcast":
                txid = self.node.rpc("decoderawtransaction", w[1])["txid"]
                err = None
                try:
                    self.node.rpc("sendrawtransaction", w[1])
                except RuntimeError as e:
                    err = str(e)
                self.broadcasts.append((self.tip, txid))
                self.queue.append(f"result {txid} {self.result_of(txid, err)}")
            elif k == "package":
                ptx = self.node.rpc("decoderawtransaction", w[1])["txid"]
                ctx = self.node.rpc("decoderawtransaction", w[2])["txid"]
                try:
                    r = self.node.rpc("submitpackage", [w[1], w[2]])
                    # each transaction's own error, by txid (tx-results is keyed by wtxid), and the pair's message
                    errs = {t.get("txid"): t.get("error") for t in (r.get("tx-results") or {}).values()}
                    word = self.package_word(errs.get(ptx), errs.get(ctx), r.get("package_msg"))
                except RuntimeError as e:
                    word = self.word_of(str(e))
                self.packages.append((self.tip, ptx, ctx))
                self.queue.append(f"result {ptx} {self.result_of(ptx, None, word)}")
                self.queue.append(f"result {ctx} {self.result_of(ctx, None, word)}")
        if self.dropping:
            return                        # nothing more from a dead program
        while self.queue:
            self.handle(self.eng.cmd(self.queue.pop(0)))

    def at_tip(self):
        self.tip = self.scan()
        h = self.node.rpc("getblockhash", self.tip)
        self.handle(self.eng.cmd(f"tip {self.tip} {h}"))
        for op in list(self.watch_out):
            self.report(op, False)
        for txid in list(self.watch_tx):
            self.report_tx(txid, False)
        self.handle([])
        self.handle(self.eng.cmd(f"synced {self.tip} {h}"))


def mine(node, addr, n=1, without=()):
    """n blocks; with `without`, every mempool transaction but those (generateblock)."""
    for _ in range(n):
        if not without:
            node.rpc("generatetoaddress", 1, addr)
            continue
        pool = node.rpc("getrawmempool", True)
        keep = sorted((t for t in pool if t not in without and not set(pool[t]["depends"]) & set(without)),
                      key=lambda t: pool[t]["ancestorcount"])
        node.rpc("generateblock", addr, keep)


def mine_spike(node, addr, floor):
    """One block taking only the packages paying at least `floor` sat/kvB by ancestor rate."""
    pool = node.rpc("getrawmempool", True)
    keep = set()
    for t, e in pool.items():
        if sats(e["fees"]["ancestor"]) * 1000 >= floor * e["ancestorsize"]:
            keep |= {t} | set(e["depends"])
    node.rpc("generateblock", addr, sorted(keep, key=lambda t: pool[t]["ancestorcount"]))


def publish(node, addr, tx, txid):
    assert node.rpc("sendrawtransaction", tx) == txid
    node.rpc("generatetoaddress", 1, addr)
    assert node.rpc("getrawtransaction", txid, True).get("confirmations", 0) >= 1, txid


def paid(node, txid, vout, amount, script):
    t = node.rpc("getrawtransaction", txid, True)
    o = t["vout"][vout]
    return t.get("confirmations", 0) >= 1 and sats(o["value"]) == amount and o["scriptPubKey"]["hex"] == script


def in_chain_or_pool(node, txid):
    try:
        node.rpc("getrawtransaction", txid, True)
        return True
    except RuntimeError:
        return False


class Run:
    def __init__(self, node, addr, tool, own, lead=15):
        self.node, self.addr = node, addr
        ftxid, vout, amount = self.fund(tool, lead)
        self.own = own
        self.args = [N, RATE, ftxid, vout, amount, self.E, own]
        self.eng = Engine(tool, self.args)
        self.view = View(node, self.eng, print)

    def fund(self, tool, lead):
        node, addr = self.node, self.addr
        w = run([tool, "params", str(N), str(RATE)]).split()
        amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
        assert amount == 804835, amount
        info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
        fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
        ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
        node.rpc("generatetoaddress", 1, addr)
        ftx = node.rpc("getrawtransaction", ftxid, True)
        vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
        self.E = node.rpc("getblockcount") + lead
        self.funding = (ftxid, vout)
        return ftxid, vout, amount

    def held_of(self, kind, spent=None):
        for h in self.eng.held:
            if h["kind"] == kind and (spent is None or h["spent"] == spent):
                return h
        return None

    def step(self, n=1, without=(), spike=0):
        for _ in range(n):
            if spike:
                mine_spike(self.node, self.addr, spike)
            else:
                mine(self.node, self.addr, 1, without)
            self.view.at_tip()

    def to(self, height, without=(), spike=0):
        while self.node.rpc("getblockcount") < height:
            self.step(1, without, spike)

    def until_end(self, limit=60, without=(), spike=0):
        for _ in range(limit):
            if self.view.ended is not None:
                return
            self.step(1, without, spike)
        sys.exit(f"no end within {limit} blocks")

    def payout_script(self, txid, vout):
        t = self.node.rpc("getrawtransaction", txid, True)
        return t["vout"][vout]["scriptPubKey"]["hex"]


def facts_of(out):
    """The B, node and held lines a driver printed, as Engine parses them."""
    held, nodes, B = [], [], None
    for line in out.splitlines():
        w = line.split()
        if w and w[0] == "B":
            B = int(w[1])
        elif w and w[0] == "node":
            nodes.append({"txid": w[3], "tx": w[5]})
        elif w and w[0] == "held":
            held.append({"j": int(w[1]), "kind": int(w[3]), "txid": w[5], "spent": (w[7], int(w[8])),
                         "own": int(w[10]), "amount": int(w[12])})
    return B, nodes, held


class LockedRun(Run):
    """W3: the unlocked node writes the bundle; the locked watcher runs from it alone.

    With the program (gazpacho-test, the fourth argument) the bundle is the
    program's own (quick read of #207, M1): the factory's exit_plan and
    payouts_held, as the member's engine saved them, go into a member
    wallet's journal (--test-append-batch); its unlocked start writes
    watch.gzw from the journal (W4), and the locked watcher reads that file.
    Without it the driver writes the bundle as the program would."""

    def __init__(self, node, addr, tool, own, work, locked_tool, program=None, lead=15):
        self.node, self.addr = node, addr
        ftxid, vout, amount = self.fund(tool, lead)
        self.own = own
        self.args = [N, RATE, ftxid, vout, amount, self.E, own]
        d = os.path.join(work, f"member-{own}-{self.E}")
        store = d + "-keystore"
        os.makedirs(d, mode=0o700)
        os.makedirs(store, mode=0o700)
        os.chmod(d, 0o700)   # the program's folders are closed to others
        os.chmod(store, 0o700)
        if program:
            chain = bytes.fromhex(node.rpc("getblockhash", 0))[::-1].hex()   # as storage names it
            self.unlocked, self.bundle_log = program_bundle(program, tool, self.args, d, store, work)
        else:
            chain = node.rpc("getblockhash", 0)
            out = run([tool, "bundle"] + [str(a) for a in self.args] + [d, store, chain])
            assert any(l.startswith("bundle ") for l in out.splitlines()), out
            self.unlocked = facts_of(out)
        self.eng = Engine(locked_tool, [d, store, chain], mode="locked")
        self.view = View(node, self.eng, print)


def program_bundle(program, tool, args, d, store, work):
    """The member program writes the bundle itself: its engine's saved exit_plan
    and payouts_held into the wallet's journal, then an unlocked start. The
    facts the unlocked engine held, and the program's bundle-written line."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "program"))
    from gzp_harness import Proc   # noqa: E402
    eng = Engine(tool, args)
    saves = [(int(w[1], 16), bytes.fromhex(w[3])) for w in eng.first_actions if w[0] == "save"]
    unlocked = (eng.B, eng.nodes, eng.held)
    eng.quit()
    assert sorted(t for t, _ in saves) == [0x00070002, 0x0007001a], saves
    logs = os.path.join(work, "program-logs")
    os.makedirs(logs, exist_ok=True)
    base = [program, "--data-dir", d, "--role", "member", "--name", "m%d" % args[6], "--no-chain", "--no-interface",
            "--test-regtest", "--test-key-store", store]
    # a host nobody answers for: the unlocked start needs one to name
    host = ["--connect", "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798@127.0.0.1:%d" % free_port()]

    def start(name, extra, until):
        p = Proc(name, base + extra, logs)
        m = p.wait_for(until, timeout=60)
        p.stop()
        return m

    name = os.path.basename(d)
    assert start(name + "-new", host, r"wallet state=unlocked"), "the member wallet did not start"
    recs = b"".join(struct.pack(">II", t, len(b)) + b for t, b in saves)
    m = start(name + "-append", ["--test-append-batch", recs.hex()], r"test-append-batch records=(\d+) status=(\d+)")
    assert m and m.groups() == ("2", "0"), "the journal did not take the factory's records"
    m = start(name + "-unlocked", host, r"bundle-written factories=(\d+) counter=(\d+)")
    assert m and m.group(1) == "1", "the program did not write the bundle"
    assert os.path.exists(os.path.join(d, "watch.gzw"))
    return unlocked, m.group(0)


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    off1 = sys.argv[3] if len(sys.argv) > 3 else None
    program = sys.argv[4] if len(sys.argv) > 4 else None
    if os.path.exists(work):
        shutil.rmtree(work)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        node.rpc("createwallet", WALLET)
        addr = node.rpc("getnewaddress", wallet=WALLET)
        mine_blocks(node.rpc, 101, addr)
        EXITED = 0x0007000c

        print("RD2-1: the host gone, nothing published; member 1's engine")
        r = Run(node, addr, tool, 0)
        r.view.at_tip()
        dist = r.held_of(1)
        assert dist and dist["j"] == 0 and dist["amount"] == 201143, dist
        r.to(r.E - 1)
        assert not r.view.packages and not r.view.broadcasts, "sent before E"
        r.step()
        assert r.view.packages and r.view.packages[0][:2] == (r.E, dist["txid"]), r.view.packages
        assert node.rpc("getmempoolentry", dist["txid"]), "the distribution is not in the mempool"
        r.until_end()
        assert r.view.ended == 11, r.view.ended
        conf_h = r.E + 1
        assert node.rpc("getrawtransaction", dist["txid"], True)["confirmations"] == node.rpc("getblockcount") - conf_h + 1
        assert node.rpc("getblockcount") == conf_h + r.eng.B - 1, "not ended at burial depth B"
        assert sats(node.rpc("getrawtransaction", dist["txid"], True)["vout"][dist["own"]]["value"]) == 201143
        assert not in_chain_or_pool(node, r.eng.nodes[0]["txid"]), "the root kickoff was published"
        assert EXITED in r.view.saves
        print(f"   tip {r.E - 1}: nothing sent; tip {r.E}: the distribution and its anchor child; mined at {conf_h}, "
              f"buried at {conf_h + r.eng.B - 1}: exit_ended distribution, 201,143 to member 1; the root kickoff never sent")
        r.eng.quit()

        print("W3: RD2-1 with the wallet locked; member 2's watcher from the bundle alone")
        r = LockedRun(node, addr, tool, 1, work, tool, program)
        if program:
            print(f"   the unlocked program wrote the bundle from its journal: {r.bundle_log}")
        # the watcher holds what the unlocked node built, from the bundle alone
        assert (r.eng.B, r.eng.nodes, r.eng.held) == r.unlocked, "the bundle does not carry the node's payouts"
        r.view.at_tip()
        dist = r.held_of(1)
        assert dist and dist["j"] == 0 and dist["amount"] == 201142, dist
        r.to(r.E - 1)
        assert not r.view.packages and not r.view.broadcasts, "sent before E"
        r.step()
        assert r.view.packages and r.view.packages[0][:2] == (r.E, dist["txid"]), r.view.packages
        r.until_end()
        assert r.view.ended == 11, r.view.ended
        conf_h = r.E + 1
        assert node.rpc("getblockcount") == conf_h + r.eng.B - 1, "not ended at burial depth B"
        t = node.rpc("getrawtransaction", dist["txid"], True)
        outs = [sats(o["value"]) for o in t["vout"]]
        assert outs == [201143, 201142, 201142, 201142, 240], outs
        assert 804835 - sum(outs) == 26, outs
        assert outs[dist["own"]] == 201142
        assert not r.view.bumps, "the locked watcher signed a child"
        assert not in_chain_or_pool(node, r.eng.nodes[0]["txid"]), "the root kickoff was published"
        assert node.rpc("gettxout", r.funding[0], r.funding[1]) is None
        r.eng.quit()
        # the unlock: the node's engine from its journal (the plan and the payouts, nothing of the watcher's)
        u = Engine(tool, r.args)
        uv = View(node, u, print)
        before = set(node.rpc("getrawmempool"))
        for _ in range(3):
            if uv.ended is not None:
                break
            mine(node, addr, 1)
            uv.at_tip()
        assert uv.ended == 11, uv.ended
        sent = {b[1] for b in uv.broadcasts} | {p[1] for p in uv.packages}
        assert sent <= {dist["txid"]}, sent
        assert set(node.rpc("getrawmempool")) <= before, "the unlocked node sent something new"
        assert sats(node.rpc("getrawtransaction", dist["txid"], True)["vout"][dist["own"]]["value"]) == 201142
        print(f"   locked: tip {r.E - 1} nothing; tip {r.E} the distribution and its anchor child; buried at "
              f"{conf_h + r.eng.B - 1}: 201,142 to member 2 (201,143 + 3 x 201,142, anchor 240, fee 26), no "
              f"child signed, no root kickoff; unlocked: ended distribution from the chain, nothing new sent")
        u.quit()

        if off1:
            print("W3 with rule 1 off: the bundle's payouts kept from the locked engine; member 3's watcher")
            r = LockedRun(node, addr, tool, 2, work, off1, program)
            r.view.at_tip()
            assert not r.eng.held, "rule 1 off still loaded the payouts"
            dist = next(h for h in r.unlocked[2] if h["kind"] == 1)   # what the unlocked node built
            assert dist["amount"] == 201142, dist
            r.to(r.E + 3 * r.eng.B)
            assert not r.view.packages and not r.view.broadcasts and r.view.ended is None
            assert not in_chain_or_pool(node, dist["txid"])
            assert node.rpc("gettxout", r.funding[0], r.funding[1]) is not None, "the funding output was spent"
            print(f"   the loss: locked through E + {3 * r.eng.B}, nothing sent; the funding output unspent; "
                  f"member 3 holds 0 of its 201,142 while locked")
            r.eng.quit()

        print("RD2-2: the root kickoff published before E; member 3's engine")
        r = Run(node, addr, tool, 2)
        r.view.at_tip()
        publish(node, addr, r.eng.nodes[0]["tx"], r.eng.nodes[0]["txid"])
        r.view.at_tip()
        tp = r.held_of(2, (r.eng.nodes[0]["txid"], 1))
        assert tp and tp["amount"] == 201016, (tp, r.eng.held)
        r.to(r.E)
        sent = [p[1] for p in r.view.packages]
        assert sent and sent[0] == tp["txid"], sent
        assert r.held_of(1)["txid"] not in sent and r.eng.nodes[1]["txid"] not in [b[1] for b in r.view.broadcasts]
        r.until_end()
        assert r.view.ended == 10, r.view.ended
        assert sats(node.rpc("getrawtransaction", tp["txid"], True)["vout"][tp["own"]]["value"]) == 201016
        assert not in_chain_or_pool(node, r.held_of(1)["txid"])
        print(f"   at E the root output's payout (201,016 to member 3); never the distribution or the next tree "
              f"transaction; exit_ended paid_at_end_date")
        r.eng.quit()

        print("RD2-3 (R-B0-1, calm): member 1's path published down to its leaf kickoff")
        r = Run(node, addr, tool, 0)
        r.view.at_tip()
        L = len(r.eng.nodes) - 1
        for k in range(L):
            publish(node, addr, r.eng.nodes[k]["tx"], r.eng.nodes[k]["txid"])
        assert node.rpc("getblockcount") < r.E
        r.view.at_tip()
        leaf = r.eng.nodes[L]["txid"]
        kp = r.held_of(2, (r.eng.nodes[L - 1]["txid"], 0))
        assert kp and kp["amount"] == 200510, (kp, r.eng.held)
        r.to(r.E - 1)
        assert not r.view.packages and not r.view.broadcasts, "sent before E"
        r.step()
        assert r.view.packages and r.view.packages[0][:2] == (r.E, kp["txid"]), r.view.packages
        r.until_end()
        assert r.view.ended == 10, r.view.ended
        t = node.rpc("getrawtransaction", kp["txid"], True)
        assert t["confirmations"] >= 1 and [sats(o["value"]) for o in t["vout"]] == [200510, 240], t["vout"]
        dist = node.rpc("decoderawtransaction", r.held_of(1)["tx"])
        assert t["vout"][0]["scriptPubKey"]["hex"] == dist["vout"][0]["scriptPubKey"]["hex"]   # member 1's payout script
        sent = [b[1] for b in r.view.broadcasts] + [p[1] for p in r.view.packages]
        assert leaf not in sent and not in_chain_or_pool(node, leaf), "the leaf transaction was sent"
        assert set(sent) == {kp["txid"]} and not r.view.bumps, (sent, r.view.bumps)
        print("   at E the kickoff payout and its anchor-only child, never the leaf transaction: 200,510 to member "
              "1, the host 0; exit_ended paid_at_end_date")
        r.eng.quit()

        print("R-B0-1 (spike): member 1 coinless, blocks take only packages of 10 sat/vB or more from E - 3")
        r = Run(node, addr, tool, 0)
        r.view.at_tip()
        L = len(r.eng.nodes) - 1
        for k in range(L):
            publish(node, addr, r.eng.nodes[k]["tx"], r.eng.nodes[k]["txid"])
        r.view.at_tip()
        leaf = r.eng.nodes[L]["txid"]
        kp = r.held_of(2, (r.eng.nodes[L - 1]["txid"], 0))
        assert kp and kp["amount"] == 200510 and kp["tx"], kp
        r.eng.cmd("rate 10000")                                  # the wallet's estimate: 10 sat/vB
        r.to(r.E - 3)
        r.to(r.E - 1, spike=10000)
        acc = node.rpc("testmempoolaccept", [kp["tx"]])[0]
        assert not acc["allowed"] and "non-final" in acc.get("reject-reason", ""), acc   # E - 1: not yet valid
        assert not r.view.packages and not r.view.broadcasts, "sent before E"
        r.step(spike=10000)                                      # E
        assert r.view.packages and r.view.packages[0][:2] == (r.E, kp["txid"]) and not r.view.bumps
        anchor_child = r.view.packages[0][2]
        assert kp["txid"] in node.rpc("getrawmempool") and anchor_child in node.rpc("getrawmempool")
        r.step(spike=10000)                                      # E + 1: not mined at the anchor-only rate
        assert node.rpc("getrawtransaction", kp["txid"], True).get("confirmations", 0) == 0
        assert r.view.bumps == [(r.E + 1, 2337)], r.view.bumps   # CLIMB: the own-output child
        r.until_end(spike=10000)
        assert r.view.ended == 10, r.view.ended
        t = node.rpc("getrawtransaction", kp["txid"], True)
        assert t["confirmations"] >= 1 and [sats(o["value"]) for o in t["vout"]] == [200510, 240], t["vout"]
        mined_at = node.rpc("getblockcount") - t["confirmations"] + 1
        assert mined_at == r.E + 2, (mined_at, r.E)               # in the spike, the block after the bump
        child = None
        for h in range(mined_at, node.rpc("getblockcount") + 1):
            for tx in node.rpc("getblock", node.rpc("getblockhash", h), 2)["tx"]:
                if any(v.get("txid") == kp["txid"] and v.get("vout") == 0 for v in tx["vin"]):
                    child = tx
        assert child, "no child of the member's own output confirmed"
        assert [(v["txid"], v["vout"]) for v in child["vin"]] == [(kp["txid"], 0)], child["vin"]   # no wallet coin
        assert [sats(o["value"]) for o in child["vout"]] == [198173], child["vout"]
        assert child["vout"][0]["scriptPubKey"]["hex"] == t["vout"][0]["scriptPubKey"]["hex"]
        assert 200510 - 198173 + 13 == 2350 and child["vsize"] + t["vsize"] == 235, (child["vsize"], t["vsize"])
        sent = [b[1] for b in r.view.broadcasts] + [p[1] for p in r.view.packages]
        assert leaf not in sent and not in_chain_or_pool(node, leaf), "the leaf transaction was sent"
        assert not in_chain_or_pool(node, anchor_child), "the anchor-only child was mined"
        print(f"   E - 1: non-final; E: the kickoff payout with its anchor-only child, not mined; E + 1: a child on "
              f"the member's own output of 2,337 (package 2,350 sat over 235 vB, 10.0 sat/vB); mined at E + 2 in "
              f"the spike; member 1 keeps 198,173, no wallet coin; the leaf transaction never sent")
        r.eng.quit()

        print("R-B0-1 (relay floor): member 1 coinless; from E - 1 the node's relay floor is 5 sat/vB")
        r = Run(node, addr, tool, 0)
        r.view.at_tip()
        L = len(r.eng.nodes) - 1
        for k in range(L):
            publish(node, addr, r.eng.nodes[k]["tx"], r.eng.nodes[k]["txid"])
        r.view.at_tip()
        leaf = r.eng.nodes[L]["txid"]
        kp = r.held_of(2, (r.eng.nodes[L - 1]["txid"], 0))
        assert kp and kp["amount"] == 200510 and kp["tx"], kp
        r.eng.cmd("rate 10000")                                  # the wallet's estimate: 10 sat/vB
        r.to(r.E - 1)
        node.restart(minrelay="0.00005")                         # a real relay floor: 5 sat/vB
        assert node.rpc("getmempoolinfo")["minrelaytxfee"] == 0.00005
        r.view.at_tip()
        assert not r.view.packages and not r.view.broadcasts, "sent before E"
        r.step()                                                 # E
        pk = [p for p in r.view.packages if p[1] == kp["txid"]]
        assert pk and all(p[0] == r.E for p in pk) and len(pk) == 2, r.view.packages
        anchor_child, own_child = pk[0][2], pk[1][2]
        # the anchor-only package (253 sat over 189 vB, 1.34 sat/vB) refused by the node itself
        assert not in_chain_or_pool(node, anchor_child), "the anchor-only child was accepted"
        assert r.view.bumps == [(r.E, 2337)], r.view.bumps       # at once, in tip E, as one package
        pool = node.rpc("getrawmempool")
        assert kp["txid"] in pool and own_child in pool, pool
        r.step()                                                 # E + 1
        t = node.rpc("getrawtransaction", kp["txid"], True)
        assert t.get("confirmations", 0) == 1 and [sats(o["value"]) for o in t["vout"]] == [200510, 240], t
        c = node.rpc("getrawtransaction", own_child, True)
        assert c.get("confirmations", 0) == 1, c                 # in block E + 1 with the payout
        assert [(v["txid"], v["vout"]) for v in c["vin"]] == [(kp["txid"], 0)], c["vin"]   # no wallet coin
        assert [sats(o["value"]) for o in c["vout"]] == [198173], c["vout"]
        assert c["vout"][0]["scriptPubKey"]["hex"] == t["vout"][0]["scriptPubKey"]["hex"]
        r.until_end()
        assert r.view.ended == 10, r.view.ended
        sent = [b[1] for b in r.view.broadcasts] + [p[1] for p in r.view.packages]
        assert leaf not in sent and not in_chain_or_pool(node, leaf), "the leaf transaction was sent"
        node.restart()
        print("   E: the anchor-only package refused by the node's 5 sat/vB floor; in the same tip the kickoff "
              "payout with a child on the member's own output of 2,337 (10.0 sat/vB), accepted; both mined in "
              "block E + 1; member 1 keeps 198,173, no wallet coin; the leaf transaction never sent")
        r.eng.quit()

        for capped in (False, True):
            print("RD2-6: member 2's channel output, the host's commitment in the mempool"
                  + (", the gain 50 sat" if capped else ", the commitment paying the member nothing"))
            r = Run(node, addr, tool, 1)
            r.view.at_tip()
            for k in range(len(r.eng.nodes)):
                publish(node, addr, r.eng.nodes[k]["tx"], r.eng.nodes[k]["txid"])
            leaf = r.eng.nodes[-1]["txid"]
            chan, spare = r.held_of(3), r.held_of(4)
            assert chan["spent"] == (leaf, 0) and chan["amount"] == 100000
            commit = r.eng.cmd("commitment 300")
            # the driver printed "commitment HEX" before its "end"
            commit_hex = next(w[1] for w in commit if w[0] == "commitment")
            ctxid = node.rpc("sendrawtransaction", commit_hex)
            gain = 50 if capped else chan["amount"]
            r.eng.cmd(f"owed {chan['amount'] - gain}")
            r.view.at_tip()
            r.to(r.E - 1, without=(ctxid,))
            assert not r.view.bumps
            for _ in range(10):
                r.step(1, without=(ctxid,))
                if not capped and not in_chain_or_pool(node, ctxid):
                    break
            fees = [f for _, f in r.view.bumps]
            assert fees and all(f <= gain for f in fees), fees
            assert all(b >= a for a, b in zip(fees, fees[1:])), fees
            if not capped:
                assert not in_chain_or_pool(node, ctxid), "the commitment was not replaced"
                assert fees[0] < fees[-1], "the first bid replaced it: no climb seen"
                r.until_end()
                assert r.view.ended == 10, r.view.ended
                for h in (chan, spare):
                    t = node.rpc("getrawtransaction", h["txid"], True)
                    assert t["confirmations"] >= 1 and sats(t["vout"][h["own"]]["value"]) == 100000, (h, t)
                print(f"   child fees {fees} sat (the first bid below what replacement needs); the commitment "
                      f"replaced and gone; both payouts received: 100,000 + 100,000")
            else:
                assert fees[-1] == 50 and in_chain_or_pool(node, ctxid), fees
                r.until_end()
                assert r.view.ended == 15, r.view.ended
                assert node.rpc("getrawtransaction", ctxid, True)["confirmations"] >= r.eng.B
                assert not in_chain_or_pool(node, chan["txid"])
                t = node.rpc("getrawtransaction", spare["txid"], True)
                assert t["confirmations"] >= 1 and sats(t["vout"][spare["own"]]["value"]) == 100000
                print(f"   child fees {fees} sat, never above the gain of 50; the commitment mined; exit_ended "
                      f"mixed with the spare payout (100,000) received")
            r.eng.quit()
    finally:
        node.stop()
    print("PASS: the member's exit engine pays out at E on regtest (RD2-1, RD2-1 locked (W3), RD2-2, RD2-3, R-B0-1, "
          "R-B0-1 relay floor, RD2-6)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
