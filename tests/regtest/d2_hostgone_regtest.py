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
  RD2-15f the host's leaf transaction in the mempools at E (B0-1 fix round;
          owner 2026-12-17, Q-KB-1: the bid never above the host's share,
          the kickoff payout less b, and with b unknown no share at all):
          (i) alone, 17 sat, blocks at 1 sat/vB: at tip E m1's kickoff payout
          with its anchor-only child replaces it; m1 200,510. (ii) with a
          1,000-vB TRUC child paying 9,500, blocks at 10 sat/vB, b unknown:
          the anchor-only package refused, in the same tip only what an
          uncontested confirmation bids, ceil(10 x 235) - 13 = 2,337,
          refused by the nodes; no other bid while the pin holds (to E + 3).
          b = 30,000 told at E + 4: in that tip the bid that prices the worst
          pin below the estimate, 17 + 10 x (167 + 1,000) + 235 - 13 =
          11,909; its package, 11,922, is over the default fee cap of 10,000
          and goes unasked, as it is below the host's share (170,510); it
          replaces the host's package, in the miner's mempool after
          peer-to-peer relay from m1's node; m1 188,601. (iii) the child
          paying 90,000, blocks at 100 sat/vB, b = 30,000 told: m1's bid
          stops at the quarter, 50,127, sent unasked and refused by the
          nodes; nothing of m1's spent; when the spike ends the host's
          package confirms and m1 gets 100,000 + 100,000. (iv) as (iii) with
          b unknown: the uncontested bid, 23,487 (package 23,500), is over
          the cap with no share to rescue: asked, never sent; the same
          100,000 + 100,000. The ledger closes each time.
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

    def mine(self, n=1, spike=0):
        """n blocks on A; with `spike` (sat/kvB) only the packages paying that much by ancestor rate."""
        for _ in range(n):
            if spike:
                xr.mine_spike(self.A, self.addr, spike)
            else:
                self.A.rpc("generatetoaddress", 1, self.addr)
            h = self.A.rpc("getbestblockhash")
            wait("block to the members' node", lambda: self.B.rpc("getbestblockhash") == h)

    def tick(self, members=None):
        for mb in (self.m if members is None else members):
            if mb is not None and mb.view.ended is None:
                mb.view.at_tip()
        self.relay()

    def step(self, n=1, spike=0):
        for _ in range(n):
            self.mine(1, spike)
            self.tick()

    def to(self, height, spike=0):
        while self.A.rpc("getblockcount") < height:
            self.step(1, spike)

    def until_all_end(self, limit=60, spike=0):
        for _ in range(limit):
            if all(mb.view.ended is not None for mb in self.m):
                return
            self.step(1, spike)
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

    def ledger(self, stop=()):
        """Every transaction descending from the funding output on A's chain, and what each terminal output holds.
        An output spent by a transaction in `stop` (the host's own child, paid from its own coin) is terminal."""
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
            if tx is None or tx["txid"] in stop:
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

    def account(self, expected, stop=()):
        """expected: member -> sats its payout script must hold. Every terminal output is a member's
        payout script, an OP_RETURN of 0 (an anchor child's) or nothing else; the host gets 0. A P2A spent
        by a transaction in `stop` (the host's own pinning child) counts as an anchor."""
        fees, terminal, seen = self.ledger(stop)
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


def host_pin(A, f, leaf_hex, fee):
    """The host's leaf transaction with a TRUC child of exactly 1,000 vB paying `fee` (its P2A plus a coin of the
    host's wallet), sent on A as one package (RD2-15f (ii), (iii)). Returns the child's txid."""
    leaf = A.rpc("decoderawtransaction", leaf_hex)
    p2a = next(o["n"] for o in leaf["vout"] if o["scriptPubKey"]["hex"] == P2A)
    coin_addr = A.rpc("getnewaddress", "", "bech32m", wallet=xr.WALLET)
    ctxid = A.rpc("sendtoaddress", coin_addr, "0.00200000", wallet=xr.WALLET)
    f.mine()
    ct = A.rpc("getrawtransaction", ctxid, True)
    cv = next(o for o in ct["vout"] if o["scriptPubKey"].get("address") == coin_addr)
    coin = xr.sats(cv["value"])
    pads = [A.rpc("getnewaddress", "", "bech32m", wallet=xr.WALLET) for _ in range(20)]
    change = A.rpc("getnewaddress", "", "bech32m", wallet=xr.WALLET)
    prev = [{"txid": leaf["txid"], "vout": p2a, "scriptPubKey": P2A, "amount": 0.0000024}]
    for k in range(16, 21):
        for d in range(1, 76):
            outs = [{change: f"{(240 + coin - fee - 330 * k) / 1e8:.8f}"}] + [{a: "0.00000330"} for a in pads[:k]]
            outs.append({"data": "00" * d})
            raw = A.rpc("createrawtransaction", [{"txid": leaf["txid"], "vout": p2a}, {"txid": ctxid, "vout": cv["n"]}],
                        outs)
            raw = "03000000" + raw[8:]                               # TRUC (version 3), as the leaf transaction
            sig = A.rpc("signrawtransactionwithwallet", raw, prev, wallet=xr.WALLET)["hex"]
            vs = A.rpc("decoderawtransaction", sig)["vsize"]
            if vs == 1000:
                r = A.rpc("submitpackage", [leaf_hex, sig])
                child = A.rpc("decoderawtransaction", sig)["txid"]
                assert child in A.rpc("getrawmempool") and leaf["txid"] in A.rpc("getrawmempool"), r
                return child
            if vs > 1000:
                break
    sys.exit("no 1,000-vB child")


def rd2_15f(A, B, addr, tool, work):
    """RD2-15f (KICKOFF-PAYOUT.md 7; B0-1 fix round, revkpb M2, revkpa L4): the host's leaf transaction in
    the mempools at E, against m1's kickoff payout. m1's engine broadcasts through node B; the replacement is
    asserted in A's mempool (the miner's) after it relays over the peer-to-peer network (1P1C)."""
    cases = [("i", 1000, 0, 1000, None), ("ii", 10000, 9500, 10000, None), ("iii", 100000, 90000, 100000, 30000),
             ("iv", 100000, 90000, 100000, None)]
    for name, spike, pin_fee, rate, owed in cases:
        print(f"RD2-15f ({name}): the host's leaf transaction at E - 2" +
              (f", with a 1,000-vB TRUC child paying {pin_fee:,}" if pin_fee else " alone (17 sat)") +
              f"; blocks take packages of {spike / 1000:g} sat/vB or more")
        f = Factory(A, B, addr, tool, os.path.join(work, f"rd2-15f-{name}"), 16)
        m1 = f.m[0]
        L = len(m1.eng.nodes) - 1
        for k in range(L):
            f.publish(k)
        f.tick()
        leaf_hex, leaf = m1.eng.nodes[L]["tx"], m1.eng.nodes[L]["txid"]
        kin = A.rpc("decoderawtransaction", leaf_hex)["vin"][0]
        kp = f.held(0, 2, (kin["txid"], kin["vout"]))
        assert kp and kp["amount"] == 200510, kp
        m1.eng.cmd(f"rate {rate}")                                   # m1's wallet estimate
        if owed is not None:
            m1.eng.cmd(f"owed {owed}")                               # b, told by the channel side
        f.to(f.E - 3)
        pin = None
        if pin_fee:
            pin = host_pin(A, f, leaf_hex, pin_fee)                  # mines one block: E - 2
        else:
            f.mine()
            assert A.rpc("sendrawtransaction", leaf_hex) == leaf
        assert A.rpc("getblockcount") == f.E - 2
        wait("the host's leaf transaction at B", lambda: leaf in B.rpc("getrawmempool")
             and (pin is None or pin in B.rpc("getrawmempool")))
        f.tick()
        f.step(spike=spike)                                           # E - 1
        assert leaf in A.rpc("getrawmempool"), "the host's leaf transaction was mined"
        assert not m1.view.packages and not m1.view.broadcasts, "m1 sent before E"
        f.mine(1, spike)                                              # E
        m1.view.at_tip()
        mine_ = [p for p in m1.view.packages if p[1] == kp["txid"]]
        assert mine_ and all(p[0] == f.E for p in mine_), m1.view.packages
        asks = [l for l in m1.view.logs if l.startswith("exit_spend_asked")]
        assert len(asks) == (1 if name == "iv" else 0), m1.view.logs   # (iii): over the cap, sent unasked
        if name == "i":
            assert not m1.view.bumps, m1.view.bumps                   # the anchor-only package alone
        elif name == "ii":
            assert m1.view.bumps == [(f.E, 2337)], m1.view.bumps      # b unknown: the uncontested bid only
            assert leaf in A.rpc("getrawmempool") and pin in A.rpc("getrawmempool")
            f.tick(f.m[1:])
            for _ in range(3):
                f.step(spike=spike)                                   # E + 1 .. E + 3: the pin holds
            assert m1.view.bumps == [(f.E, 2337)], m1.view.bumps
            assert not xr.in_chain_or_pool(A, kp["txid"]) and leaf in A.rpc("getrawmempool")
            m1.eng.cmd("owed 30000")                                  # b told
            f.mine(1, spike)                                          # E + 4
            m1.view.at_tip()
            assert m1.view.bumps == [(f.E, 2337), (f.E + 4, 17 + 11670 + 235 - 13)], m1.view.bumps
            assert not [l for l in m1.view.logs if l.startswith("exit_spend_asked")], m1.view.logs
            mine_ = [p for p in m1.view.packages if p[1] == kp["txid"]]
        elif name == "iii":
            assert m1.view.bumps == [(f.E, 50127)], m1.view.bumps     # the quarter: 200,510 / 4
            assert leaf in A.rpc("getrawmempool") and pin in A.rpc("getrawmempool")
        else:
            assert m1.view.bumps == [(f.E, 23487)], m1.view.bumps     # made, asked, never sent
            assert len(mine_) == 1 and leaf in A.rpc("getrawmempool") and pin in A.rpc("getrawmempool")
        if name in ("i", "ii"):
            own_child = mine_[-1][2]
            wait("m1's package in the miner's mempool (peer to peer)",
                 lambda: kp["txid"] in A.rpc("getrawmempool") and own_child in A.rpc("getrawmempool"))
            assert leaf not in A.rpc("getrawmempool") and (pin is None or pin not in A.rpc("getrawmempool"))
            f.tick(f.m[1:])
            f.step(spike=spike)                                       # E + 1
            t = A.rpc("getrawtransaction", kp["txid"], True)
            assert t.get("confirmations", 0) == 1 and [xr.sats(o["value"]) for o in t["vout"]] == [200510, 240], t
            c = A.rpc("getrawtransaction", own_child, True)
            assert c.get("confirmations", 0) == 1, c
            if name == "ii":
                assert [(v["txid"], v["vout"]) for v in c["vin"]] == [(kp["txid"], 0)], c["vin"]
                assert [xr.sats(o["value"]) for o in c["vout"]] == [188601], c["vout"]   # 200,510 - 11,909
                assert c["vout"][0]["scriptPubKey"]["hex"] == t["vout"][0]["scriptPubKey"]["hex"]
            m1_gets = 200510 if name == "i" else 188601
            f.until_all_end()
        else:
            f.tick(f.m[1:])
            for _ in range(3):
                f.step(spike=spike)                                   # E + 1 .. E + 3: the pin holds
            assert not xr.in_chain_or_pool(A, kp["txid"]) and not xr.in_chain_or_pool(B, kp["txid"])
            assert leaf in A.rpc("getrawmempool") and pin in A.rpc("getrawmempool")
            want = [(f.E, 50127)] if name == "iii" else [(f.E, 23487)]
            assert m1.view.bumps == want, m1.view.bumps               # no bid above the limit
            assert len([l for l in m1.view.logs if l.startswith("exit_spend_asked")]) == (name == "iv"), m1.view.logs
            m1.eng.cmd("rate 100")                                    # the spike ends
            f.step()
            t = A.rpc("getrawtransaction", leaf, True)
            assert t.get("confirmations", 0) == 1, "the host's leaf transaction did not confirm"
            f.until_all_end()
            chan, spare = f.held(0, 3), f.held(0, 4)
            for h in (chan, spare):
                ht = A.rpc("getrawtransaction", h["txid"], True)
                assert ht.get("confirmations", 0) >= 1 and xr.sats(ht["vout"][h["own"]]["value"]) == 100000, ht
            assert not xr.in_chain_or_pool(A, kp["txid"]), "the kickoff payout reached the chain"
            m1_gets = 200000
        assert m1.view.ended is not None
        expected = {0: m1_gets}
        for i in range(1, N):
            own = [h for h in f.m[i].eng.held
                   if xr.in_chain_or_pool(A, h["txid"]) and A.rpc("getrawtransaction", h["txid"], True).get("confirmations", 0)]
            expected[i] = sum(h["amount"] for h in own)
        assert expected[1] == 200763 and expected[2] == expected[3] == 201016, expected
        fees, _ = f.account(expected, stop=(pin,) if pin else ())
        print(f"   tip E: " + {"i": "the kickoff payout with its anchor-only child replaced the leaf transaction",
                               "ii": "b unknown: the anchor-only package and the uncontested bid of 2,337 "
                                     "refused, no other bid while the pin held; b = 30,000 told at E + 4: the bid "
                                     "of 11,909, over the default cap and unasked (below the host's share, 170,510), "
                                     "replaced the host's package, in the miner's mempool by relay",
                               "iii": "the bid stopped at the quarter, 50,127, sent unasked and refused; the host's "
                                      "package confirmed when the spike ended; m1 paid its channel and spare "
                                      "payouts",
                               "iv": "b unknown: the uncontested bid, 23,487, over the cap with no share: asked, "
                                     "never sent; the host's package confirmed when the spike ended; m1 paid its "
                                     "channel and spare payouts"}[name] +
              f"; m1 {m1_gets:,}; m2 200,763, m3 and m4 201,016; the ledger closes")
        f.quit()


SCENARIOS = {"RD2-1": rd2_1, "RD2-2": rd2_2, "RD2-3": rd2_3_and_9, "RD2-11": rd2_11, "RD2-15f": rd2_15f}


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
