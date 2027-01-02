#!/usr/bin/env python3
"""Leaving a solo-tree factory before its end date, on regtest (exit.md 6.3, 6.4a; SOLO-TREE.md 6, solo-4 part 2c).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

The two nodes, the members' processes with their journals and the chain ledger
are d2_hostgone_regtest.py's; the tree is T1-4's solo tree at R = 0.1 sat/vB
(GZ_TEST_SOLO=1: no program loads one), funding 401,783: the root transaction,
and below it one transaction for m1 and m2 and one for m3 and m4, each with its
two members' channel outputs. Every member runs its own engine. The ledger
follows every satoshi of the funding at the end of each scenario: the members'
payout scripts, the fees, and nothing for the host.

  LE-1  m1 leaves alone in a calm market: its two steps go one block apart and
        nobody else sends anything before E; the distribution is then void;
        nothing of m1's goes between the path's end and E (its commitment is
        not this wallet's to publish yet); at E every member's wallet sends its
        own payout: m1 and m2 the channel payout, 100,000 each, m3 and m4 the
        tree payout of the root's other output, 100,253 each.
  LE-2  m1 and m3 leave at the same tip: the shared root goes once, then each
        its own transaction; m1's program is killed after its first step is
        saved and before it is sent, and starts again from its journal. At E
        100,000 each.
  LE-3  after the root the market rises to 10 sat/vB: m1's second step (0.1
        sat/vB, and its anchor) stays in the mempool; from its last start on
        nothing of the path is sent again; at E m1 and m2 replace that stuck
        step with their tree payout and its child at the market's rate.
  LE-4  one block after the last start: nothing is sent before E, and the
        distribution pays 100,380 and 3 x 100,379.
  LE-5  the host's commitment paying b = 99,000 appears in the middle, on m1's
        channel output: m1 has exactly b, m2 its channel payout, and the
        siblings what LE-1 gives them.

usage: solo_leave_regtest.py EXIT_REGTEST SOLO_PAYOUT_REGTEST WORKDIR [SCENARIO ...]
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
os.environ["GZ_TEST_SOLO"] = "1"
import d2_hostgone_regtest as hg  # noqa: E402
import exit_regtest as xr  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

FUNDING = 401783
DIST = [100380, 100379, 100379, 100379]
TREE, CHAN = 100253, 100000
A_BLOCKS = 6                       # exit.md 4.3: the allowance of one confirmation
LAST = (2 + 1) * A_BLOCKS + 1      # the last start is E - 19 (6.3 step 0): two steps and the commitment
PAID, DISTRIBUTION, HOST = 10, 11, 9            # ended_how
MARKET = {"rate": 0}               # the fee servers' estimate, sat/kvB


class Engine(xr.Engine):
    """The driver, whose solo walk asks its three fee servers: what the members' node says of a payout's inputs."""
    node = None

    def read(self):
        facts, actions = [], []
        while True:
            line = self.p.stdout.readline()
            if not line:
                sys.exit("the driver stopped")
            w = line.split()
            if w == ["end"]:
                return {"facts": facts, "actions": actions}
            if w[0] == "observe":
                self.p.stdin.write("servers " + self.servers(w[1], int(w[2]), w[3]) + "\n")
                self.p.stdin.flush()
            elif w[0] in ("B", "node", "held"):
                facts.append(w)
            else:
                actions.append(w)

    def servers(self, txid, vout, payout):
        rate = MARKET["rate"]
        anchor = next(h["anchor"] for h in self.held if h["txid"] == payout)
        for kind, op in ((1, (txid, vout)), (2, (payout, anchor))):
            r = self.node.rpc("gettxspendingprevout", [{"txid": op[0], "vout": op[1]}])[0].get("spendingtxid")
            if r and r != payout:
                e = self.node.rpc("getmempoolentry", r)
                which = "descendant" if kind == 1 else "ancestor"
                return f"{rate} {kind} {r} {xr.sats(e['fees'][which])} {e[which + 'size']} 0"
        return f"{rate} 0 - 0 0 0"


class Member(hg.Member):
    engine = Engine


class Factory(hg.Factory):
    funding, member = FUNDING, Member

    def __init__(self, A, B, addr, tool, work, lead):
        MARKET["rate"] = 0
        super().__init__(A, B, addr, tool, work, lead)
        for i, mb in enumerate(self.m):
            assert len(mb.eng.nodes) == 2 and len(mb.eng.held) == 3, (mb.eng.nodes, mb.eng.held)
            assert [h["amount"] for h in mb.eng.held] == [DIST[i], TREE, CHAN], mb.eng.held
        path = [[n["txid"] for n in mb.eng.nodes] for mb in self.m]       # each process signs for itself: other witnesses
        assert path[0] == path[1] and path[2] == path[3] and path[0][0] == path[2][0] and path[0][1] != path[2][1], path
        self.root, self.low, self.high = self.nodes[0]["txid"], self.nodes[1]["txid"], self.m[2].eng.nodes[1]["txid"]

    def tip(self):
        return self.A.rpc("getblockcount")

    def leave(self, i):
        self.m[i].view.handle(self.m[i].eng.cmd("begin"))

    def leaving(self, i):
        w = self.m[i].eng.cmd("leaving")[0]
        assert w[0] == "leaving", w
        return dict(zip(("steps", "confirmed", "leaving", "waits", "last_start"), map(int, w[1:])))

    def sent(self, i):
        v = self.m[i].view
        return sorted([(t, x) for t, x in v.broadcasts] + [(p[0], p[1]) for p in v.packages])

    def height_of(self, txid):
        c = self.A.rpc("getrawtransaction", txid, True).get("confirmations", 0)
        return self.tip() - c + 1 if c else 0

    def quiet(self, members):
        for i in members:
            assert not self.sent(i), f"m{i + 1} sent before E: {self.sent(i)}"

    def dead(self, i, kind):
        h = self.held(i, kind)
        r = self.A.rpc("testmempoolaccept", [h["tx"]])[0]
        assert not r["allowed"], r

    def ends(self, how):
        self.until_all_end()
        assert [mb.view.ended for mb in self.m] == how, [mb.view.ended for mb in self.m]


def attach_anchors(view_node, eng):
    for h in eng.held:
        d = view_node.rpc("decoderawtransaction", h["tx"])
        h["anchor"] = next(o["n"] for o in d["vout"] if o["scriptPubKey"]["hex"] == hg.P2A)


def factory(A, B, addr, tool, work, name, lead):
    Engine.node = B
    # the anchors are read when a payout is first asked about, at E at the earliest: attached at once after the start
    f = Factory(A, B, addr, tool, os.path.join(work, name), lead)
    for mb in f.m:
        attach_anchors(B, mb.eng)
    return f


def le_1(A, B, addr, tool, work, _):
    print("LE-1: m1 leaves alone, in a calm market")
    f = factory(A, B, addr, tool, work, "le-1", 34)
    assert f.leaving(0) == dict(steps=2, confirmed=0, leaving=0, waits=0, last_start=f.E - LAST), f.leaving(0)
    f.to(f.E - 28)
    f.quiet(range(4))
    f.leave(0)
    f.relay()
    assert f.sent(0) == [(f.E - 28, f.root)] and f.leaving(0)["leaving"] == 1, f.sent(0)
    f.step()
    assert f.height_of(f.root) == f.E - 27 and f.sent(0)[-1] == (f.E - 27, f.low)
    f.dead(0, 1)                                                 # the distribution, for everybody
    f.step()
    assert f.height_of(f.low) == f.E - 26
    n = len(f.sent(0))
    f.to(f.E - 1)
    assert len(f.sent(0)) == n == 2, f.sent(0)                   # and nothing between the path's end and E
    assert f.leaving(0) == dict(steps=2, confirmed=2, leaving=0, waits=1, last_start=f.E - LAST), f.leaving(0)
    f.quiet((1, 2, 3))
    assert not xr.in_chain_or_pool(A, f.high)
    f.ends([PAID] * 4)
    for i in range(4):
        h = f.held(i, 3 if i < 2 else 2)
        assert f.sent(i)[n if i == 0 else 0] == (f.E, h["txid"]) and f.height_of(h["txid"]) == f.E + 1
    fees, _n = f.account({0: CHAN, 1: CHAN, 2: TREE, 3: TREE})
    print(f"   the root in E - 27, m1's own in E - 26, then nothing till E; {CHAN:,} each to m1 and m2, {TREE:,} each to m3 "
          f"and m4, fees {fees:,}, the host 0")
    f.quit()


def le_2(A, B, addr, tool, work, _):
    print("LE-2: m1 and m3 leave at once; m1's program dies with its step saved and not sent")
    f = factory(A, B, addr, tool, work, "le-2", 34)
    f.to(f.E - 26)
    f.m[0].view.dropping = True                                  # everything saved, nothing sent
    f.leave(0)
    f.quiet((0,))
    f.m[0].kill()
    f.leave(2)
    f.relay()
    assert f.sent(2) == [(f.E - 26, f.root)]
    f.m[0].start()
    attach_anchors(B, f.m[0].eng)
    f.quiet((0,))                                                # nothing before a tip is known
    f.tick([f.m[0]])
    assert f.sent(0) == [(f.E - 26, f.root)], f.sent(0)
    f.step()
    f.step()
    assert f.height_of(f.root) == f.E - 25 and f.height_of(f.low) == f.height_of(f.high) == f.E - 24
    f.to(f.E - 1)
    f.quiet((1, 3))
    f.ends([PAID] * 4)
    fees, _n = f.account({i: CHAN for i in range(4)})
    print(f"   one root, both transactions below it in one block; {CHAN:,} each; fees {fees:,}, the host 0")
    f.quit()


def le_3(A, B, addr, tool, work, _):
    print("LE-3: the market rises to 10 sat/vB after the root")
    f = factory(A, B, addr, tool, work, "le-3", 34)
    f.to(f.E - 24)
    f.leave(0)
    f.relay()
    f.step()
    assert f.height_of(f.root) == f.E - 23
    MARKET["rate"] = 10000
    f.to(f.E - 1, spike=10000)
    assert f.height_of(f.low) == 0 and f.low in B.rpc("getrawmempool")
    steps = [t for t, x in f.sent(0) if x == f.low]
    # 6.3 step 0 for the last step: itself and the commitment, A blocks each, before E
    assert steps == list(range(f.E - 23, f.E - 2 * A_BLOCKS)), (f.E, steps)
    assert f.leaving(0)["waits"] == 1 and f.leaving(0)["confirmed"] == 1
    f.quiet((1, 2, 3))
    f.step(1, spike=10000)                                       # tip E: the payouts bid
    own = f.held(0, 2)["txid"]
    pool = A.rpc("getrawmempool")
    assert own in pool and f.low not in pool, "the stuck step was not replaced by the payout"
    f.until_all_end(spike=10000)
    assert [mb.view.ended for mb in f.m] == [PAID] * 4
    assert not xr.in_chain_or_pool(A, f.low)
    got, bids = {}, 0
    scripts = f.member_scripts()
    for i in range(4):
        h = f.held(i, 2)
        # a payout holds one child (TRUC): one of the pair's two wallets paid for both, from its own output
        spent = A.rpc("getrawtransaction", h["txid"], True)
        me = next(o["n"] for o in spent["vout"] if o["scriptPubKey"]["hex"] == scripts[i])
        child = f.m[i].view.spends.get((h["txid"], me))
        got[i] = TREE
        if child:
            fee = TREE - xr.sats(A.rpc("getrawtransaction", child[0], True)["vout"][0]["value"])
            assert 0 < fee <= TREE // 4, fee
            got[i] -= fee
            bids += 1
    assert bids == 2, bids
    fees, _n = f.account(got)
    print(f"   the last step sent for the last time at E - {f.E - steps[-1]}; at E the payouts replace it: "
          f"{', '.join(format(got[i], ',') for i in range(4))}; fees {fees:,}, the host 0")
    f.quit()


def le_4(A, B, addr, tool, work, _):
    print("LE-4: one block after the last start")
    f = factory(A, B, addr, tool, work, "le-4", 26)
    f.to(f.E - LAST + 1)
    f.leave(0)
    s = f.leaving(0)
    assert s["waits"] == 1 and s["last_start"] == f.E - LAST, s
    f.to(f.E - 1)
    f.quiet(range(4))
    assert [x.split()[0] for x in f.m[0].view.logs].count("exit_waits_end_date") == 1, f.m[0].view.logs
    f.ends([DISTRIBUTION] * 4)
    fees, _n = f.account({i: DIST[i] for i in range(4)})
    print(f"   nothing before E; {DIST[0]:,} and 3 x {DIST[1]:,}; fees {fees:,}, the host 0")
    f.quit()


def le_5(A, B, addr, tool, work, solo):
    print("LE-5: the host's commitment on m1's channel output, in the middle")
    f = factory(A, B, addr, tool, work, "le-5", 34)
    f.to(f.E - 26)
    f.leave(0)
    f.relay()
    f.step(2)
    assert f.height_of(f.low) == f.E - 24
    h = f.held(0, 3)
    out = A.rpc("getrawtransaction", f.low, True)["vout"][h["spent"][1]]
    w = xr.run([solo, "hostcommit", h["spent"][0], str(h["spent"][1]), str(xr.sats(out["value"])),
                out["scriptPubKey"]["hex"], "0", "99000", "1000"]).split()
    hc = dict(zip(w[1::2], w[2::2]))
    assert A.rpc("sendrawtransaction", hc["tx"]) == hc["txid"]
    f.step()
    assert f.height_of(hc["txid"]) == f.E - 23
    f.to(f.E - 1)
    assert len(f.sent(0)) == 2, f.sent(0)
    f.dead(0, 3)
    f.ends([HOST, PAID, PAID, PAID])
    # the host's commitment is where the ledger stops for the host's own share: everything else is as in LE-1
    fees, terminal, _seen = f.ledger()
    scripts, got, host = f.member_scripts(), [0] * 4, 0
    for txid, vout, value in terminal:
        spk = A.rpc("getrawtransaction", txid, True)["vout"][vout]["scriptPubKey"]["hex"]
        if spk in scripts:
            got[scripts.index(spk)] += value
        elif txid == hc["txid"]:
            host += value
        else:
            assert value == 0 and spk.startswith("6a"), (txid, vout, value, spk)
    assert got == [99000, CHAN, TREE, TREE], got
    assert sum(got) + host + fees == FUNDING and host == xr.sats(out["value"]) - 99000 - int(hc["fee"]), (got, host, fees)
    print(f"   m1 exactly b = 99,000; m2 {CHAN:,}, m3 and m4 {TREE:,}; the host {host:,} (its own share and anchor); "
          f"fees {fees:,}")
    f.quit()


SCENARIOS = {"le1": le_1, "le2": le_2, "le3": le_3, "le4": le_4, "le5": le_5}


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, solo, work = sys.argv[1], sys.argv[2], sys.argv[3]
    chosen = sys.argv[4:] or list(SCENARIOS)
    if os.path.exists(work):
        shutil.rmtree(work)
    p2p = xr.free_port()
    A = hg.Node(bindir, os.path.join(work, "a"), p2p=p2p)
    B = None
    try:
        B = hg.Node(bindir, os.path.join(work, "b"), connect=p2p)
        A.rpc("createwallet", xr.WALLET)
        addr = A.rpc("getnewaddress", wallet=xr.WALLET)
        mine_blocks(A.rpc, 101, addr)
        hg.wait("the members' node", lambda: B.rpc("getbestblockhash") == A.rpc("getbestblockhash"))
        for s in chosen:
            SCENARIOS[s](A, B, addr, tool, work, solo)
        print("PASS")
        return 0
    finally:
        if B:
            B.stop()
        A.stop()


if __name__ == "__main__":
    sys.exit(main())
