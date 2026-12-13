#!/usr/bin/env python3
"""Design 2 with the host gone, every member's exit engine on regtest (DESIGN-2-BUILD.md 4.1, T1 and part of T2).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

The engine level of RD2-1, RD2-2, RD2-3, RD2-9 and RD2-11 (4.3). Two regtest
nodes are two operators: node A is the host's and mines; node B is the
members'. Every member of a T1-4 design-2 factory at R = 0.1 sat/vB runs its
own exit engine, in its own process with its own journal
(tests/regtest/exit_regtest run ... JOURNAL), whose chain view and broadcasts
are node B. A chain ledger accounts every satoshi of the funding at the end:
each member's payout script holds exactly what the rules give it, the host
nothing, and the rest is fees and anchors.

  RD2-1   the host gone, nothing published: at E - 1 the distribution is
          refused by the node as non-final; at E the members send it; buried
          at E + 1 + B - 1: 201,143 and 3 x 201,142, fee 26, anchor 240 (spent
          by an anchor-only child), the host 0, no root kickoff on chain.
  RD2-2   the host gone after publishing the root kickoff: each member
          exactly 201,016 from its root output's payout; the distribution is
          dead.
  RD2-3   the host gone after publishing m1's path to its leaf kickoff (D2-5):
          nothing of m1's before E; at E m1 sends its kickoff payout (B0-1;
          exit.md 3.1, owner OD-1 (a)), 200,510, never the leaf transaction,
          and nothing else; m2 is paid from its own leaf kickoff's input, m3
          and m4 from the root output's payout.
  RD2-9   the host alone signs a spend of the funding output and of every
          shared output left unspent (m1's leaf kickoff's output, the tree
          outputs) at E - 1, E and E + 1: the node
          refuses each for its signature (key path only: it needs the
          members); the members' payouts spending the same outputs are
          accepted.
  RD2-11  m2's program killed at each payout step (the step saved and the
          package not yet sent; confirmed; buried): each start resumes from
          its journal, sends the payout again before any new tip, and the
          payout is buried with RD2-1's amounts.

The program-level form (separate gazpacho-test processes running the
lobby, the signing round and the wallet) needs G2 (the node holding
design-2 rounds and their payouts) and is not built; see the PR.

usage: d2_hostgone_regtest.py EXIT_REGTEST WORKDIR [SCENARIO ...]
Exit 77 (skipped) without GZ_BITCOIN_BIN.
"""
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exit_regtest as xr  # noqa: E402  (the driver's protocol, the chain view)

N = 4
RATE = 100
FUNDING = 804835
S_SPARE = 144            # the driver's spare delay S_spare (exit_regtest's lstock_csv)
P2A = "51024e73"
DIST = [201143, 201142, 201142, 201142]


class Node(xr.Node):
    """A regtest node that listens (A) or connects to A (B)."""

    def __init__(self, bindir, datadir, p2p=None, connect=None):
        self.datadir, self.port = datadir, xr.free_port()
        os.makedirs(datadir, exist_ok=True)
        net = [f"-bind=127.0.0.1:{p2p}", "-listen=1"] if p2p else ["-listen=0"]
        net += [f"-connect=127.0.0.1:{connect}"] if connect else ["-connect=0"]
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1", f"-rpcport={self.port}",
                        "-minrelaytxfee=0.000001", "-fallbackfee=0.0001", "-printtoconsole=0", "-txindex=1"] + net,
                       check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)


def wait(what, cond, secs=90):
    end = time.time() + secs
    while time.time() < end:
        if cond():
            return
        time.sleep(0.2)
    sys.exit(f"timed out: {what}")


class Member:
    def __init__(self, f, own):
        self.f, self.own = f, own
        self.journal = os.path.join(f.work, f"m{own + 1}.journal")
        self.start()

    def start(self):
        f = self.f
        self.eng = xr.Engine(f.tool, [N, RATE, f.ftxid, f.vout, FUNDING, f.E, self.own, self.journal])
        self.view = xr.View(f.B, self.eng, print)

    def kill(self):
        self.eng.p.kill()
        self.eng.p.wait(timeout=30)


class Factory:
    """One T1-4 design-2 factory, its members' engines, the two nodes."""

    def __init__(self, A, B, addr, tool, work, lead):
        self.A, self.B, self.addr, self.tool = A, B, addr, tool
        self.work = work
        os.makedirs(work, exist_ok=True)
        w = xr.run([tool, "params", str(N), str(RATE)]).split()
        script = w[w.index("script") + 1]
        assert int(w[w.index("funding") + 1]) == FUNDING
        desc = A.rpc("getdescriptorinfo", f"rawtr({script[4:]})")["descriptor"]
        self.ftxid = A.rpc("sendtoaddress", A.rpc("deriveaddresses", desc)[0], f"{FUNDING / 1e8:.8f}", wallet=xr.WALLET)
        ftx = A.rpc("getrawtransaction", self.ftxid, True)
        self.vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
        self.fscript = script
        self.mine()
        self.E = A.rpc("getblockcount") + lead
        self.m = [Member(self, i) for i in range(N)]
        e = self.m[0].eng
        self.nodes, self.Bdepth = e.nodes, e.B
        self.tick()

    def held(self, i, kind, spent=None):
        for h in self.m[i].eng.held:
            if h["kind"] == kind and (spent is None or tuple(h["spent"]) == tuple(spent)):
                return h
        return None

    def relay(self):
        """Every transaction in B's mempool reaches A's (the members' broadcasts reach the miner)."""
        wait("relay to the host's node", lambda: set(self.B.rpc("getrawmempool")) <= set(self.A.rpc("getrawmempool")))

    def mine(self, n=1):
        for _ in range(n):
            self.A.rpc("generatetoaddress", 1, self.addr)
            h = self.A.rpc("getbestblockhash")
            wait("block to the members' node", lambda: self.B.rpc("getbestblockhash") == h)

    def tick(self, members=None):
        for mb in (self.m if members is None else members):
            if mb is not None and mb.view.ended is None:
                mb.view.at_tip()
        self.relay()

    def step(self, n=1):
        for _ in range(n):
            self.mine()
            self.tick()

    def to(self, height):
        while self.A.rpc("getblockcount") < height:
            self.step()

    def until_all_end(self, limit=60):
        for _ in range(limit):
            if all(mb.view.ended is not None for mb in self.m):
                return
            self.step()
        sys.exit("not every member's exit ended")

    def publish(self, k):
        tx, txid = self.nodes[k]["tx"], self.nodes[k]["txid"]
        assert self.A.rpc("sendrawtransaction", tx) == txid
        self.mine()

    def quit(self):
        for mb in self.m:
            try:
                mb.eng.quit()
            except Exception:
                pass

    # ---- the ledger ----------------------------------------------------------

    def ledger(self):
        """Every transaction descending from the funding output on A's chain, and what each terminal output holds."""
        spends = {}
        for height in range(max(0, self.A.rpc("getblockcount") - 400), self.A.rpc("getblockcount") + 1):
            b = self.A.rpc("getblock", self.A.rpc("getblockhash", height), 2)
            for tx in b["tx"]:
                for vin in tx.get("vin", []):
                    if "txid" in vin:
                        spends[(vin["txid"], vin["vout"])] = tx
        fees, terminal, seen = 0, [], set()
        todo = [(self.ftxid, self.vout, FUNDING)]
        while todo:
            txid, vout, value = todo.pop()
            tx = spends.get((txid, vout))
            if tx is None:
                terminal.append((txid, vout, value))
                continue
            if tx["txid"] in seen:
                continue
            seen.add(tx["txid"])
            ins = 0
            for vin in tx["vin"]:
                prev = self.A.rpc("getrawtransaction", vin["txid"], True)["vout"][vin["vout"]]
                ins += xr.sats(prev["value"])
            outs = sum(xr.sats(o["value"]) for o in tx["vout"])
            fees += ins - outs
            for o in tx["vout"]:
                todo.append((tx["txid"], o["n"], xr.sats(o["value"])))
        return fees, terminal, seen

    def account(self, expected):
        """expected: member -> sats its payout script must hold. Every terminal output is a member's
        payout script, an OP_RETURN of 0 (an anchor child's) or nothing else; the host gets 0."""
        fees, terminal, seen = self.ledger()
        scripts = self.member_scripts()
        got = {i: 0 for i in range(N)}
        other, anchors = [], 0
        for txid, vout, value in terminal:
            s = self.A.rpc("getrawtransaction", txid, True)["vout"][vout]["scriptPubKey"]["hex"]
            if s in scripts:
                got[scripts.index(s)] += value
            elif s.startswith("6a") and value == 0:
                pass
            elif s == P2A and value == 240:
                anchors += value          # an anchor no child spent (a tree transaction the host sent alone)
            else:
                other.append((txid, vout, value, s))
        assert not other, f"outputs the ledger cannot account: {other}"
        assert got == expected, (got, expected)
        assert sum(got.values()) + fees + anchors == FUNDING, (got, fees, anchors)   # nothing left for the host
        self.unspent_anchors = anchors
        return fees, len(seen)

    def member_scripts(self):
        d = self.A.rpc("decoderawtransaction", self.held(0, 1)["tx"])
        return [o["scriptPubKey"]["hex"] for o in d["vout"][:N]]



def refused_for_signature(node, hexes):
    for h in hexes:
        r = node.rpc("testmempoolaccept", [h])[0]
        assert not r["allowed"], r
        reason = r.get("reject-reason", "")
        assert "schnorr" in reason.lower() or "script-verify" in reason, r


def rd2_1(A, B, addr, tool, work):
    print("RD2-1: the host gone, nothing published; every member's engine")
    f = Factory(A, B, addr, tool, os.path.join(work, "rd2-1"), 14)
    dist = f.held(0, 1)
    assert [f.held(i, 1)["txid"] for i in range(N)] == [dist["txid"]] * N, "the members hold different distributions"
    f.to(f.E - 1)
    r = A.rpc("testmempoolaccept", [dist["tx"]])[0]
    assert not r["allowed"] and r.get("reject-reason") == "non-final", r
    assert all(not mb.view.packages and not mb.view.broadcasts for mb in f.m), "sent before E"
    f.step()                                                     # tip E
    for mb in f.m:
        assert mb.view.packages and mb.view.packages[0][:2] == (f.E, dist["txid"]), mb.view.packages
        assert all(p[1] == dist["txid"] for p in mb.view.packages), "a member sent something else"
    f.until_all_end()
    t = A.rpc("getrawtransaction", dist["txid"], True)
    conf_h = A.rpc("getblockcount") - t["confirmations"] + 1
    assert conf_h == f.E + 1, conf_h
    for mb in f.m:
        assert mb.view.ended == 11, mb.view.ended
    assert A.rpc("getblockcount") == f.E + 1 + f.Bdepth - 1, "not ended at burial depth B"
    assert not xr.in_chain_or_pool(A, f.nodes[0]["txid"]), "a root kickoff on chain"
    fees, n = f.account({i: DIST[i] for i in range(N)})
    assert fees == 26 + 240 and f.unspent_anchors == 0, fees                                # the distribution's fee and its anchor child's
    print(f"   tip {f.E - 1}: refused non-final; tip {f.E}: every member sends it; mined at {conf_h}, buried at "
          f"{conf_h + f.Bdepth - 1}; ledger: 201,143 + 3 x 201,142 to the members, fee 26, anchor 240, the host 0")
    f.quit()


def rd2_2(A, B, addr, tool, work):
    print("RD2-2: the host gone after publishing the root kickoff")
    f = Factory(A, B, addr, tool, os.path.join(work, "rd2-2"), 14)
    f.publish(0)
    f.tick()
    root = f.nodes[0]["txid"]
    f.to(f.E)
    r = A.rpc("testmempoolaccept", [f.held(0, 1)["tx"]])[0]
    assert not r["allowed"], r                                  # the distribution is dead
    for i, mb in enumerate(f.m):
        tp = f.held(i, 2, (root, i // 2))
        assert tp and tp["amount"] == 201016, tp
        assert mb.view.packages and mb.view.packages[0][1] == tp["txid"], mb.view.packages
    f.until_all_end()
    for mb in f.m:
        assert mb.view.ended == 10, mb.view.ended
    f.account({i: 201016 for i in range(N)})
    print(f"   each member exactly 201,016 from its root output's payout; the distribution dead; the ledger closes "
          f"(an unspent anchor of {f.unspent_anchors} sat: the root kickoff's, sent alone by the host)")
    f.quit()


def rd2_3_and_9(A, B, addr, tool, work):
    print("RD2-3: the host gone after publishing m1's path to its leaf kickoff; RD2-9 along the way")
    f = Factory(A, B, addr, tool, os.path.join(work, "rd2-3"), S_SPARE + 26)   # E - S_spare + B after the path confirms
    m1 = f.m[0]
    L = len(m1.eng.nodes) - 1
    # m1's own plan's nodes: its path; publish all but the leaf transaction
    for k in range(L):
        tx, txid = m1.eng.nodes[k]["tx"], m1.eng.nodes[k]["txid"]
        assert A.rpc("sendrawtransaction", tx) == txid
        f.mine()
    f.tick()
    leaf = m1.eng.nodes[L]["txid"]
    chan, spare = f.held(0, 3), f.held(0, 4)
    kin = A.rpc("decoderawtransaction", m1.eng.nodes[L]["tx"])["vin"][0]
    kick = ((kin["txid"], kin["vout"]),)                         # the leaf kickoff's output into the leaf transaction
    kp = f.held(0, 2, kick[0])                                   # its kickoff payout (B0-1)
    assert kp and kp["amount"] == 200510, kp
    # rev158a L-1: nothing of m1's (the leaf transaction above all) before E - S_spare + B, which must lie
    # after the path's last transaction confirmed, or the check cannot fail
    bound = f.E - S_SPARE + f.Bdepth
    path_at = A.rpc("getblockcount")
    assert path_at < bound - 1, (path_at, bound)
    while A.rpc("getblockcount") < bound - 1:
        f.step()
        early = m1.view.broadcasts + [(p[0], p[1]) for p in m1.view.packages]
        assert not early, f"m1 sent before E - S_spare + B = {bound}: {early}"
    assert tuple(chan["spent"]) == (leaf, 0) and tuple(spare["spent"]) == (leaf, 1)
    # RD2-9: the host alone, at E - 1, E and E + 1, on every shared output still unspent
    def host_alone(extra=(), may_be_none=False):
        """The host alone signs a spend of every shared output unspent on A (mempool included); the node refuses
        each for its signature. Run after a block is mined and before the members react to it."""
        hexes = []
        outs = {tuple(h["spent"]) for mb in f.m for h in mb.eng.held} | set(extra)
        for txid, vout in sorted(outs):
            if not xr.in_chain_or_pool(A, txid) or A.rpc("gettxout", txid, vout) is None:
                continue
            prev = A.rpc("getrawtransaction", txid, True)["vout"][vout]
            w = m1.eng.cmd(f"hostspend {txid} {vout} {xr.sats(prev['value'])} {prev['scriptPubKey']['hex']}")
            hexes.append(w[0][1])
        assert hexes or may_be_none, "nothing left to try"
        if not hexes:
            return 0
        refused_for_signature(A, hexes)
        return len(hexes)
    f.to(f.E - 1)
    tried = [host_alone(kick)]                                   # E - 1
    f.mine()                                                     # E, before the members act
    tried.append(host_alone(kick))
    f.tick()
    sent = [b[1] for b in m1.view.broadcasts] + [p[1] for p in m1.view.packages]
    assert kp["txid"] in sent and leaf not in sent, sent         # the kickoff payout, never the leaf transaction
    sent_at = min(t for t, x in m1.view.broadcasts + [(p[0], p[1]) for p in m1.view.packages] if x == kp["txid"])
    assert sent_at == f.E, sent_at                               # sent at E
    f.mine()                                                     # E + 1: the kickoff payout mined
    assert A.rpc("getrawtransaction", kp["txid"], True).get("confirmations", 0) == 1
    # E + 1: the kickoff payout spent the leaf kickoff's output and the leaf transaction never existed, so no
    # shared output of m1's path is left for the host alone (B0-1); any other member's still unspent is tried
    assert A.rpc("gettxout", kick[0][0], kick[0][1], True) is None
    assert not xr.in_chain_or_pool(A, leaf)
    tried.append(host_alone(may_be_none=True))
    f.tick()
    n9 = sum(tried)
    f.until_all_end()
    assert m1.view.ended == 10
    mine = {p[1] for p in m1.view.packages} | {b[1] for b in m1.view.broadcasts}
    assert mine == {kp["txid"]}, mine                            # m1 sent its kickoff payout (and its child), nothing else
    assert A.rpc("getrawtransaction", kp["txid"], True)["confirmations"] >= f.Bdepth
    assert not xr.in_chain_or_pool(A, leaf), "the leaf transaction reached the chain"
    expected = {0: 200510}
    for i in range(1, N):
        own = [h for h in f.m[i].eng.held
               if xr.in_chain_or_pool(A, h["txid"]) and A.rpc("getrawtransaction", h["txid"], True).get("confirmations", 0)]
        expected[i] = sum(h["amount"] for h in own)
    assert expected[1] == 200763 and expected[2] == expected[3] == 201016, expected
    f.account(expected)
    print(f"   m1: nothing before E; its kickoff payout at {sent_at}, 200,510, never the leaf transaction, nothing "
          f"else; m2 {expected[1]:,}, m3 and m4 201,016; the ledger closes. RD2-9: {n9} host-alone spends refused "
          f"for their signature ({tried[0]} at E - 1, {tried[1]} at E, {tried[2]} at E + 1, the leaf kickoff's "
          f"output among them before E + 1)")
    f.quit()


def rd2_11(A, B, addr, tool, work):
    print("RD2-11: m2's program killed at each payout step, started again from its journal")
    f = Factory(A, B, addr, tool, os.path.join(work, "rd2-11"), 14)
    m2 = f.m[1]
    dist = f.held(1, 1)
    f.to(f.E - 1)
    # the others stay put until m2 has sent: m2's own package is what must arrive
    for mb in f.m:
        if mb is not m2:
            mb.view.ended = -1                                   # not ticked for now
    kills = []
    for state in (4, 5, 6):
        # tick m2 alone until its step reaches `state`; at 4 (sent) the package is dropped, as if it crashed
        # between the save and the broadcast
        for _ in range(20):
            if state == 4:
                m2.view.drop_after_save = 4
            f.relay()
            f.mine()
            m2.view.at_tip()
            if any(s == state for s in m2.view.step_states):
                break
        else:
            sys.exit(f"m2 never reached state {state}")
        if state == 4:
            assert not xr.in_chain_or_pool(A, dist["txid"]) and not xr.in_chain_or_pool(B, dist["txid"])
        m2.kill()
        kills.append((state, A.rpc("getblockcount")))
        m2.start()
        acts = m2.eng.first_actions
        assert ["restored"] in acts, acts
        if state == 4:
            assert [a for a in acts if a[0] == "package"], "the start did not send the payout again"
            assert dist["txid"] in B.rpc("getrawmempool"), "the payout is not in the mempool after the start"
            f.relay()
    for mb in f.m:
        if mb is not m2:
            mb.view.ended = None
    f.until_all_end()
    assert m2.view.ended == 11, m2.view.ended                    # distribution
    f.account({i: DIST[i] for i in range(N)})
    print(f"   killed at sent (before the broadcast), confirmed and buried {kills}; each start resumed from the "
          f"journal and sent the payout again first; buried; the ledger as RD2-1")
    f.quit()


SCENARIOS = {"RD2-1": rd2_1, "RD2-2": rd2_2, "RD2-3": rd2_3_and_9, "RD2-11": rd2_11}


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    which = sys.argv[3:] or list(SCENARIOS)
    if os.path.exists(work):
        shutil.rmtree(work)
    p2p = xr.free_port()
    A = Node(bindir, os.path.join(work, "nodeA"), p2p=p2p)
    B = None
    try:
        B = Node(bindir, os.path.join(work, "nodeB"), connect=p2p)
        wait("the two nodes connected", lambda: A.rpc("getconnectioncount") >= 1)
        A.rpc("createwallet", xr.WALLET)
        addr = A.rpc("getnewaddress", wallet=xr.WALLET)
        A.rpc("generatetoaddress", 101, addr)
        wait("B synced", lambda: B.rpc("getblockcount") == A.rpc("getblockcount"))
        for name in which:
            SCENARIOS[name](A, B, addr, tool, work)
    finally:
        for n in (B, A):
            if n:
                n.stop()
    print("PASS: " + ", ".join(which) + ": every member paid exactly the rules' amount with the host gone; "
          "the ledger accounts the whole funding")
    return 0


if __name__ == "__main__":
    sys.exit(main())
