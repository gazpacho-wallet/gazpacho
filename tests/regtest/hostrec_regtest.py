#!/usr/bin/env python3
"""The host's recovery in a design-2 solo tree on a real Bitcoin Core regtest
node (docs/design-2026-12/HOST-RECOVERY.md; core/exit/exit_hostrec.c).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

T1-4's solo tree at 0.1 sat/vB, funded with 401,783 sat. Every member is gone.
Each round of the host is a new process (hostrec_regtest round) that knows
only its saved record and what this script reads from the node, so every block
is a restart.

  vanished  Nothing is sent before E_wd. From there: the root, the two steps
            below it, the four commitments, one level a block. To the satoshi,
            from the node's own UTXO set: the host's delayed outputs hold
            400,000, the fees are 103 and the seven anchors 1,680: 401,783.
            Cut off before the first save, after it, and after the first send:
            nothing is sent unsaved and nothing is lost. A reorganisation of two blocks takes
            the commitments and the steps below them out; the host sends them
            again. A block that leaves the root out: the next send carries the
            anchor-only child, accepted as a package. At E the seven payouts,
            all signed, are refused: nothing is left for them. The delayed
            outputs can be spent W = 144 blocks after they confirmed, not a
            block sooner, by the host's key alone (the test signs that; the
            product cannot yet: D-hostrec-1).
  balance   Member 1 holds 40,000: its output on the host's commitment is
            exactly that, and the host's 60,000 less the output's 43 vB.
  late      The host was off until one block past its last start: it sends
            nothing and records the loss for each member, and the
            distribution pays the members at E.

  clock     (--node --clock: this one alone) 1,352 blocks mined in seconds, with the host's own rules for
            a tip. Its clock not moved: it doubts the tip, no notice and no start,
            as in any fast run. Its clock moved with the blocks (regtest_kit.py,
            RunClock): no notice one block before the notice's date, the notice at
            it, no start one block before E_wd, the start at it.

With --node the tool is hostrec_node_regtest: the same life, each round one start
of the host's whole node (core/node/recslot.c, a test build) from its journal.
Its plan is saved before anything else and never made again, every member's
connection is handed the notice, and the item on the host's screen names the
coins that wait in outputs nothing sweeps yet.

usage: hostrec_regtest.py HOSTREC_REGTEST WORKDIR [--node [--clock]]
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
from regtest_kit import Net, Node, RPCError, RunClock  # noqa: E402

FUNDING, W = 401783, 144
LEAD = 144 + 1008      # the notice goes this many blocks before E_wd (exit_hostrec.h, D-hostrec-3)
LOCAL, PAYOUT = 1, 5   # gz_xhr_place_t
NODE = False           # --node


def sats(v):
    return round(v * 1e8)


def kv(words):
    return dict(zip(words[0::2], words[1::2]))


class Host:
    """The host: its record on disk, and a node. Every round is a fresh process."""

    def __init__(self, tool, net, work, name, balance=0, life=400):
        self.tool, self.net, self.node, self.balance = tool, net, net.nodes[0], balance
        self.state = os.path.join(work, name + ".rec")
        amount, script = self.run("params").split()
        assert int(amount) == FUNDING
        desc = self.node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")["descriptor"]
        addr = self.node.rpc("deriveaddresses", desc)[0]
        self.ftxid = self.node.rpc("sendtoaddress", addr, f"{FUNDING / 1e8:.8f}", wallet=self.node.wallet("miner"))
        net.mine(1)
        self.fvout = next(o["n"] for o in self.node.rpc("getrawtransaction", self.ftxid, True)["vout"]
                          if o["scriptPubKey"]["hex"] == script)
        self.E = self.node.tip() + life
        self.force_by = self.E - 28
        self.wd = self.force_by - 20
        self.stopped, self.sent, self.refused, self.unswept = set(), {}, [], 0
        self.clock = None                                      # the run's clock, seconds ahead; None: the tip's time

    def run(self, *args, stdin=""):
        r = subprocess.run([self.tool, *map(str, args)], capture_output=True, text=True, input=stdin)
        if r.returncode != 0:
            sys.exit(f"{' '.join(map(str, args))} failed: {r.stderr.strip()}")
        return r.stdout

    def args(self):
        return [self.ftxid, self.fvout, self.E, self.wd, self.balance]

    def height_of(self, txid):
        """The height a transaction is confirmed at, or 0 (the node's own index)."""
        c = self.node.confirmations(txid)
        return self.node.tip() - c + 1 if c else 0

    def view(self, estimate=100):
        lines = [f"tip {self.node.tip()}", f"estimate {estimate}"]
        if NODE:
            lines.append(f"time {self.node.rpc('getblockheader', self.node.rpc('getbestblockhash'))['time']}")
        if self.clock is not None:
            lines.append(f"clock {self.clock}")
        lines += [f"stopped {m}" for m in self.stopped]
        for key, txid in self.sent.items():
            h = self.height_of(txid)
            if h:
                lines.append(f"{'in' if key >= 0 else 'out'} {key if key >= 0 else -key - 1} {h} {txid}")
        return "\n".join(lines) + "\n"

    def round(self, kill=0, estimate=100):
        """One start, one round. Returns the sends: [(node or -1 - member, child or None)]. The node, just started, may
        send what it began once more before the chain has answered: those are sent, and only counted when it is killed."""
        self.told, self.early = set(), []
        out, self.where, self.notices, self.losses, self.killed = [], {}, 0, 0, False
        for line in self.run("round", self.state, *self.args(), kill, stdin=self.view(estimate)).splitlines():
            w = line.split()
            if w[0] == "send":
                key = int(w[1]) if int(w[1]) >= 0 else -1 - int(w[3])
                d = kv(w[8:])
                assert os.path.exists(self.state), "sent before saved"
                self.sent[key] = d["txid"]
                child = None if d["child"] == "-" else d["child"]
                self.send(d["tx"], child)
                out.append((key, child))
            elif w[0] == "synced":
                self.early, out = out, []
            elif w[0] == "told":
                self.told.add(int(w[1]))
            elif w[0] == "t_dl":
                self.t_dl = int(w[1])
            elif w[0] == "unswept":
                self.unswept = int(w[1])
            elif w[0] == "stop":
                self.stopped.add(int(w[1]))
            elif w[0] == "where":
                self.where[int(w[1])] = {k: (v if k == "txid" else int(v)) for k, v in kv(w[2:]).items()}
            elif w[0] == "notice":
                self.notices += 1
            elif w[0] == "loss":
                self.losses += 1
            elif w[0] == "alert":
                raise AssertionError(line)
            elif w[0] == "killed":
                self.killed = True
        return self.early + out if self.killed else out

    def send(self, tx, child):
        try:
            if child:
                self.node.rpc("submitpackage", [tx, child])
            else:
                self.node.rpc("sendrawtransaction", tx)
        except RPCError as e:
            self.refused.append(str(e))   # already in a block, or its parent is not

    def utxo(self, txid, vout):
        o = self.node.rpc("gettxout", txid, vout, False)
        return None if o is None else sats(o["value"])


def ledger(h):
    """Every satoshi of the funding from the node's own blocks: walk every spend from the funding output."""
    node, todo, host, member, fees, anchors, left = h.node, [(h.ftxid, h.fvout, FUNDING)], 0, 0, 0, 0, 0
    spends = {}
    for height in range(h.E - 400, node.tip() + 1):
        for tx in node.rpc("getblock", node.rpc("getblockhash", height), 2)["tx"][1:]:
            for i in tx["vin"]:
                spends[(i["txid"], i["vout"])] = tx
    commits = {t for k, t in h.sent.items() if k < 0}
    while todo:
        txid, vout, value = todo.pop()
        tx = spends.get((txid, vout))
        if tx is None:
            left += value
            continue
        outs = [sats(o["value"]) for o in tx["vout"]]
        fees += value - sum(outs)
        for n, v in enumerate(outs):
            if tx["vout"][n]["scriptPubKey"]["hex"] == "51024e73":
                anchors += v
            elif tx["txid"] in commits:
                if n == 0:
                    host += v
                else:
                    member += v
            elif tx["locktime"] == h.E:
                member += v
            else:
                todo.append((tx["txid"], n, v))
    assert host + member + fees + anchors + left == FUNDING
    return {"host": host, "member": member, "fees": fees, "anchors": anchors, "left": left}


def vanished(tool, net, work):
    print("vanished: every member gone")
    h = Host(tool, net, work, "vanished")
    node = h.node
    assert h.round(kill=1) == [] and h.killed and (NODE or not os.path.exists(h.state))
    assert h.round() == [] and h.notices == 4
    assert not NODE or h.told == {0, 1, 2, 3}                  # the notice, to every member's connection
    while node.tip() < h.wd - 1:
        net.mine(min(40, h.wd - 1 - node.tip()))
        assert h.round() == [], node.tip()
    net.mine(1)
    assert h.round(kill=1) == [] and h.killed                  # the start not written: nothing sent
    assert h.round(kill=2) == [] and h.killed                  # written, cut off before the send
    assert h.round(kill=3)[0] == (0, None) and h.killed        # and after it
    assert [k for k, _ in h.round()] == [0] and h.stopped == {0, 1, 2, 3}
    root = h.sent[0]
    assert node.in_mempool(root)
    net.mine_only([])                                          # a block that leaves the root out
    (key, child), = h.round()
    assert key == 0 and child is not None and node.in_mempool(root)
    entry = node.rpc("getmempoolentry", root)
    assert entry["descendantcount"] == 2 and sats(entry["fees"]["descendant"]) == 257 and entry["descendantsize"] == 232, entry
    print("   one block late: the root goes again with its anchor-only child, 257 sat for 232 vB")
    net.mine(1)
    assert [k for k, _ in h.round()] == [0, 1, 2]
    net.mine(1)
    assert sorted(k for k, _ in h.round()) == [-4, -3, -2, -1, 0, 1, 2]
    net.mine(1)
    commits = [h.sent[-1 - m] for m in range(4)]
    assert all(node.confirmations(t) == 1 for t in commits)
    print("   root, two steps, four commitments: confirmed in three blocks")
    # two blocks undone, and the new branch holds none of them
    net.reorg(2, only=[])
    assert node.confirmations(root) and not any(node.confirmations(h.sent[k]) for k in (1, 2, -1, -2, -3, -4))
    for _ in range(4):
        h.round()
        net.mine(1)
    assert all(node.confirmations(t) for t in commits)
    h.round()
    conf = {m: h.height_of(commits[m]) for m in range(4)}
    assert max(conf.values()) <= h.E - 2, (conf, h.E)          # in time for the burial of exit.md 4.4a
    for m in range(4):
        w = h.where[m]
        assert w["place"] == LOCAL and w["txid"] == commits[m] and w["value"] == 100000 and w["from"] == conf[m] + W, w
        assert h.utxo(commits[m], w["vout"]) == 100000
    got = ledger(h)
    assert got == {"host": 400000, "member": 0, "fees": 103, "anchors": 1680, "left": 0}, got
    assert not NODE or h.unswept == 400000, h.unswept          # on the host's screen
    print("   a reorganisation of two blocks, sent again; the ledger from the blocks:", got)
    # E: the payouts, all signed, find nothing
    net.mine(h.E - node.tip())
    pays = [kv(p.split()[1:]) for p in h.run("payouts", *h.args()).splitlines()]
    assert len(pays) == 7
    for p in pays:
        ok, why = node.accept(p["tx"])
        assert not ok and "missing" in why, (p["kind"], ok, why)
    print("   at E: the seven signed payouts are refused, their inputs are spent")
    # the delay, to the block
    sweeps = [kv(h.run("sweep", *h.args(), i).split()[2:]) for i in range(4)]
    first = min(conf.values()) + W
    m = min(conf, key=conf.get)
    net.mine(first - 2 - node.tip())
    ok, why = node.accept(sweeps[m]["tx"])
    assert not ok and why == "non-BIP68-final", (ok, why)
    net.mine(1)
    ok, why = node.accept(sweeps[m]["tx"])
    assert ok, why
    net.mine(max(conf.values()) + W - 1 - node.tip())
    for s in sweeps:
        assert node.rpc("sendrawtransaction", s["tx"]) == s["txid"]
    net.mine(1)
    assert sum(h.utxo(s["txid"], 0) for s in sweeps) == 400000 - 4 * 20
    assert h.round() == [] and all(h.where[m]["final"] for m in range(4))
    print(f"   the delayed outputs: spendable in block {first} (W = 144 on), not in {first - 1}; 144 deep, nothing more is sent")


def balance(tool, net, work):
    print("balance: member 1 holds 40,000")
    h = Host(tool, net, work, "balance", balance=40000)
    net.mine(1)
    assert h.round() == [] and h.notices == 4
    net.mine(h.wd - h.node.tip())
    for _ in range(4):
        h.round()
        net.mine(1)
    h.round()
    fee = 17                                                   # 167 vB at 0.1 sat/vB
    mine = 100253 - 40000 - 240 - fee
    assert h.utxo(h.sent[-1], 1) == 40000 and h.utxo(h.sent[-1], 0) == mine == h.where[0]["value"]
    got = ledger(h)
    assert got == {"host": 300000 + mine, "member": 40000, "fees": 103 + 4, "anchors": 1680, "left": 0}, got
    print("  ", got)


def late(tool, net, work):
    print("late: the host was off past its last start")
    h = Host(tool, net, work, "late")
    assert h.round() == [] and h.notices == 4
    net.mine(h.force_by + 1 - h.node.tip())
    assert h.round() == [] and h.losses == 4
    net.mine(h.E - 1 - h.node.tip())
    dist = kv(h.run("payouts", *h.args()).splitlines()[0].split()[1:])
    ok, why = h.node.accept(dist["tx"])
    assert not ok and why == "non-final", (ok, why)            # not a block before E
    net.mine(1)
    assert h.node.rpc("sendrawtransaction", dist["tx"]) == dist["txid"]
    net.mine(1)
    h.sent[0] = dist["txid"]                                    # what the node reports as the funding's spend
    assert h.round() == [] and all(h.where[m]["place"] == PAYOUT for m in range(4))
    got = ledger(h)
    assert got["host"] == 0 and got["left"] == 0 and got["member"] == 100380 + 3 * 100379, got
    print("   nothing sent, the loss recorded; the distribution pays the members:", got)


def clock(tool, net, work):
    print("clock: 200 blocks in seconds, then the rest of the factory's life")
    life = 48 + LEAD + 200                                     # the notice's date: 200 blocks from now
    # the host's clock is the computer's: the tip is doubted, nothing is decided
    h = Host(tool, net, work, "unmoved", life=life)
    h.clock = 0
    assert h.round() == [] and h.t_dl == h.node.tip()          # an honest tip is believed
    net.mine(200)
    assert h.node.tip() == h.wd - LEAD
    assert h.round() == [] and (h.t_dl, h.notices) == (0, 0), (h.t_dl, h.notices)
    net.mine(h.wd - h.node.tip())
    assert h.round() == [] and (h.t_dl, h.notices, h.told, h.sent) == (0, 0, set(), {}), (h.t_dl, h.notices, h.told, h.sent)
    print("   the clock not moved: the tip is doubted; no notice at its date, no start at E_wd")
    # the clock moved with the blocks: each on its date
    h, run = Host(tool, net, work, "moved", life=life), RunClock(net)
    h.clock = run.ahead
    assert h.round() == [] and h.t_dl == h.node.tip()

    def to(height):
        run.mine(height - h.node.tip())
        h.clock = run.ahead
        out = h.round()
        assert h.t_dl == h.node.tip() == height, (h.t_dl, h.node.tip(), height)
        return out
    assert to(h.wd - LEAD - 1) == [] and h.notices == 0
    assert to(h.wd - LEAD) == [] and h.notices == 4 and h.told == {0, 1, 2, 3}
    print("   moved: no notice 199 blocks on, the notice to all four at 200, its date")
    assert to(h.wd - 1) == [] and h.sent == {}
    assert [k for k, _ in to(h.wd)] == [0] and h.stopped == {0, 1, 2, 3} and h.node.in_mempool(h.sent[0])
    print("   and the start at E_wd, not a block before")


def main():
    global NODE
    NODE = "--node" in sys.argv[3:]
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    net = Net([Node(bindir, work, "a", floor=0.1, incremental=0.1)])
    try:
        net.mine(101)
        for scenario in ((clock,) if "--clock" in sys.argv[3:] else (vanished, balance, late)):
            scenario(tool, net, work)
    finally:
        net.stop()
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
