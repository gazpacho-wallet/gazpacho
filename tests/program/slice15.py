#!/usr/bin/env python3
"""program_slice15 (docs/SLICE-1.5-PLAN.md, P7): the Slice 1.5 paths on the
local test chain, every party a separate gazpacho-test process, the chain a
real Bitcoin Core regtest node behind Esplora look-alikes (regtest_kit).

    python3 -I slice15.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

The cases that need no program switch are here now; the others (S1 to S12,
R1 to R8) join as their pieces (P1 to P6, P9) reach the integration branch.
Every fee is 0.1 sat/vB. Exits 77 (skipped) without bitcoind.

  S13 (plan 2.13, C11): a member's chain servers lie about the funding, or
      one of its two hides it. The host and m3 read an honest look-alike; m1
      reads that one (operator honest) and a second (operator hider, on
      another host spelling); m2 reads two others (liar1, liar2). After step
      0 the funding is hidden on the hider: status unconfirmed, bytes 404,
      its outputs absent.
      0. First, while the funding is only in the mempool and empty
         blocks are mined, the hider lies: it claims the funding confirmed
         six deep in a real block, with a forged Merkle branch of that
         block's depth. m2 reads only two other servers (operators liar1,
         liar2) that tell the same lie, so they agree and only the proof
         check stands in the way. m1 reads the lie (its servers disagree),
         m2 asks for the forged proof, and nobody goes Live. Then m2's
         servers tell the truth.
      1. Six blocks are mined: the host, m2 and m3 go Live; m1 does not go
         Live on the honest server's word alone.
      2. The hiding stops but the hider's tip is frozen below the funding's
         block: m1 still does not go Live.
      3. The tip is unfrozen: m1 goes Live at burial as both servers see it.
      Nobody judges the factory abandoned, dead or late, and nothing is
      lost: the funding every party went Live on is the host's broadcast
      txid, paying the factory output 0 at 0.1 sat/vB, still unspent at
      the end; the host's change is back in its wallet. (The clock half of
      step 2, the deadline estimate T_dl advancing with real time while the
      tip is frozen, is not built in the program yet, exit.md 4.6: nothing
      judges a date by it, so there is nothing to run.)

  B1 (audit A of P3; P4, leaving alone): the factory goes Live, every
      member saving its exit plan from its signing engine's records; the
      host is killed; a member at depth 2, then (a second factory) one at
      depth 3, leaves alone through the node's commands (the preview, a confirm with a
      stale id refused 410, the confirm with its id). Only that member's
      path appears on chain, its txids are the held tree's, the path and its
      anchor children balance to the satoshi, and every step ends buried.
"""
import json
import os
import re
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import cmd, kill_all  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
from lobby import started  # noqa: E402

check = slice1.check


class TwoServerWorld(slice1.ChainWorld):
    """ChainWorld where chosen members read a second look-alike too, or (only)
    other look-alikes instead of the honest one."""

    def __init__(self, exe, work, name, rt, honest, extra_servers, only=None):
        super().__init__(exe, work, name, rt)
        self.honest, self.extra_servers, self.only = honest, extra_servers, only or {}

    def args(self, who, role):
        a = super().args(who, role)
        i = a.index("--chain-url")
        servers = [] if who in self.only else self.honest.chain_args()
        for s in self.extra_servers.get(who, ()) or self.only.get(who, ()):
            servers += s.chain_args()
        a[i:i + 2] = servers
        return a


def mine_watch(rt, n, procs, t, pause=2):
    """n blocks, one every `pause` seconds; returns the processes Live by then."""
    for _ in range(n):
        rt.mine(1)
        time.sleep(pause)
    return [p for p in procs if slice1.live(p, t)]


def asked(log, op, path):
    """How many GETs of `path` the member programs sent the look-alike of operator `op`,
    from the GZ_ESPLORA_LOG file every look-alike of this run writes. The test's own
    requests (Shim.request, logged by=test) are not counted."""
    rx = re.compile(r" op=%s .* %s$" % (re.escape(op), re.escape(path)))
    try:
        with open(log) as f:
            return sum(1 for line in f if rx.search(line.rstrip()) and " by=test " not in line)
    except OSError:
        return 0


def filler_block(rt):
    """One block holding one unrelated transaction (the miner pays itself at 0.1 sat/vB) and
    not the funding: two transactions, so a forged branch into it has depth 1 and position 1
    and fails at the Merkle root, not at the coinbase check."""
    t = rt.cli("-rpcwallet=miner", "-named", "sendtoaddress", "address=" + rt.node.address(),
               "amount=0.001", "fee_rate=0.1")
    rt.node.rpc("generateblock", rt.node.address(), [t.strip() if isinstance(t, str) else t])


def s13(exe, work, rt, blind=False):
    """blind: the check of the checks. m1 and m2 read only the honest server, so they never
    see the lying ones: every count of member reads from the liars must then be 0, and the
    test stops after step 0."""
    name = "S13 blind" if blind else "S13"
    gets = os.path.join(work, "esplora-gets.log")   # one line per GET, every look-alike started below
    if os.path.exists(gets):
        os.remove(gets)
    os.environ["GZ_ESPLORA_LOG"] = gets
    honest = rk.Shim(rt.node, name="honest", host="127.0.0.1", log=os.path.join(work, "esplora-honest.log"))
    hider = rk.Shim(rt.node, name="hider", host="localhost", log=os.path.join(work, "esplora-hider.log"))
    # m2 reads only two servers of two operators that tell the same lie in step 0:
    # they agree, so only the check of the Merkle branch stands between it and Live
    liars = [rk.Shim(rt.node, name="liar%d" % k, host=hn, log=os.path.join(work, "esplora-liar%d.log" % k))
             for k, hn in ((1, "127.0.0.1"), (2, "localhost"))]
    del os.environ["GZ_ESPLORA_LOG"]
    if blind:
        w = TwoServerWorld(exe, work, "s13blind", rt, honest, {})
    else:
        w = TwoServerWorld(exe, work, "s13", rt, honest, {"m1": [hider]}, only={"m2": liars})
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return
        paid = rt.pay(addr, slice1.FUNDED_SAT)
        paid = paid.strip() if isinstance(paid, str) else paid
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % slice1.FUNDED_SAT, timeout=60) is not None,
              "%s: the host's wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()),
              "%s: three members start (m1 on two servers, m2 on two others)" % name)
        for n in ("m1", "m2", "m3"):
            w.join(ms[n], t)
        check(slice1.state(h, t, "host", slice1.FUNDING, timeout=240), "%s: the round is signed" % name)
        txid = slice1.funding_txid(h, t)
        if not check(txid is not None, "%s: the host broadcasts the funding" % name):
            return
        tx = {}
        for _ in range(40):
            tx = slice1.chain_tx(rt, txid)
            if tx:
                break
            time.sleep(0.5)
        if not check(bool(tx), "%s: the funding is in the node's mempool" % name):
            return
        ftx = tx["txid"]
        everyone = [h] + list(ms.values())
        # 0. a lie: the funding, only in the mempool, claimed six deep with a forged proof,
        # by m1's hider (m1's honest server disagrees) and by both of m2's servers (they agree)
        status_path, proof_path = "/tx/%s/status" % ftx, "/tx/%s/merkle-proof" % ftx
        # six blocks of two transactions first, so every block a lie points into has two
        for _ in range(6):
            filler_block(rt)
        start_tip = rt.node.tip()
        lie_from = asked(gets, "hider", status_path)
        proof_from = sum(asked(gets, s.operator, proof_path) for s in liars)
        for s in [hider] + liars:
            s.lie(ftx, 6)
            st = s.get_json(status_path)
            n_tx = rt.node.rpc("getblock", st["block_hash"], 1)["nTx"] if st.get("confirmed") else 0
            check(st.get("confirmed") and st.get("block_height") == start_tip - 5 and n_tx >= 2,
                  "%s 0: %s claims the funding confirmed six deep, in a block of %d transactions (%s)"
                  % (name, s.operator, n_tx, st))
        check(honest.get_json("/tx/%s/status" % ftx) == {"confirmed": False}, "%s 0: the honest server: unconfirmed" % name)
        # The chain moves on without the funding (blocks of one other transaction), so the lie
        # stays six deep at every tip: at least three blocks, and on until m1 has read the lie
        # and m2 has asked for the forged proof (when m2 asks depends on when its watch passes
        # meet the tips).
        empty = 0
        while empty < 10:
            filler_block(rt)
            empty += 1
            time.sleep(3)
            reads = asked(gets, "hider", status_path) - lie_from
            proofs = sum(asked(gets, s.operator, proof_path) for s in liars) - proof_from
            if empty >= 3 and reads >= 1 and proofs >= 1:
                break
        if blind:
            lied = {op: asked(gets, op, status_path) for op in ("hider", "liar1", "liar2")}
            check(reads == 0 and proofs == 0 and not any(lied.values()),
                  "%s: with no member pointed at the lying servers, no member read is counted there "
                  "(m1 status %d, m2 proofs %d, all status %s)" % (name, reads, proofs, lied))
            w.clean(name)
            return
        check(reads >= 1, "%s 0: m1 read the hider's lie (%d status reads)" % (name, reads))
        check(proofs >= 1, "%s 0: m2's two servers agreed, so m2 asked for the proof (%d times, %d blocks)"
              % (name, proofs, empty))
        check(rt.node.tip() == start_tip + empty and rt.node.in_mempool(ftx),
              "%s 0: %d blocks later the funding is still only in the mempool" % (name, empty))
        time.sleep(5)   # a few more watch passes: a Live judged just after the proof would show by now
        check(not slice1.has(ms["m1"], r"fund-report scope=%s kind=1" % t.tag),
              "%s 0: m1 does not go Live on one server's forged burial" % name)
        check(not slice1.has(ms["m2"], r"fund-report scope=%s kind=1" % t.tag),
              "%s 0: m2 does not go Live on a burial two servers agree on but whose proof is forged" % name)
        check(not any(slice1.live(p, t) for p in everyone), "%s 0: nobody is Live" % name)
        for s in [hider] + liars:
            s.unlie()
        hider.hide(ftx)
        before = rt.node.tip()
        check(hider.get_json("/tx/%s/status" % ftx) == {"confirmed": False} and hider.get("/tx/%s/hex" % ftx)[0] == 404,
              "%s: the hider hides the funding (status unconfirmed, bytes 404)" % name)
        others = [h, ms["m2"], ms["m3"]]
        # 1. hidden: everyone else goes Live; m1 does not
        end = time.time() + 90
        while time.time() < end and not all(slice1.live(p, t) for p in others):
            rt.mine(1)
            time.sleep(2)
        check(all(slice1.live(p, t) for p in others), "%s 1: the host, m2 and m3 go Live" % name)
        mine_watch(rt, 3, [], t)
        st = honest.get_json("/tx/%s/status" % ftx)
        check(st.get("confirmed") and rt.node.tip() - st["block_height"] + 1 >= 6,
              "%s 1: the funding is %d deep on the honest server" % (name, rt.node.tip() - st.get("block_height", 0) + 1))
        check(not slice1.live(ms["m1"], t), "%s 1: m1 does not go Live on the other server's word" % name)
        # 2. not hidden, but the hider's tip frozen below the funding's block
        hider.freeze(before)
        hider.unhide(ftx)
        check(hider.get_json("/tx/%s/status" % ftx) == {"confirmed": False}
              and int(hider.get("/blocks/tip/height")[1]) == before,
              "%s 2: the hider shows the funding again, its tip frozen at %d" % (name, before))
        mine_watch(rt, 4, [], t)
        check(not slice1.live(ms["m1"], t), "%s 2: with the hider's tip frozen, m1 still does not go Live" % name)
        # 3. caught up: m1 goes Live at burial as both see it
        hider.unfreeze()
        check(slice1.bury(rt, [ms["m1"]], t, timeout=90), "%s 3: the hider caught up, m1 goes Live" % name)
        check(all(p.count(r"fund-report scope=%s kind=1" % t.tag) == 1 for p in everyone),
              "%s: each party judged the factory Live exactly once" % name)
        # what everyone went Live on, and that nothing was lost
        tx = slice1.chain_tx(rt, txid)
        block_txs = rt.cli("getblock", tx["blockhash"])["tx"] if tx.get("blockhash") else []
        check(ftx in block_txs and tx.get("confirmations", 0) >= 6,
              "%s: the funding is confirmed, %d deep, in a block that holds it" % (name, tx.get("confirmations", 0)))
        check(len(tx["vin"]) == 1 and tx["vin"][0]["txid"] == paid
              and not rt.cli("gettxout", paid, str(tx["vin"][0]["vout"])),
              "%s: it spends the host's one paid coin, and nothing else does" % name)
        # the program logs no txid with a member's Live; what it watched is in the look-alikes' logs
        check(all(asked(gets, op, status_path) > 0 for op in ("honest", "hider", "liar1", "liar2")),
              "%s: m1 (honest, hider) and m2 (liar1, liar2) themselves asked each server about that txid" % name)
        if not check(len(tx.get("vout", [])) == 2 and tx["vout"][0]["scriptPubKey"]["type"] == "witness_v1_taproot",
                     "%s: it pays the factory (output 0, taproot) and the host's change, nothing else" % name):
            return
        out0 = tx["vout"][0]
        utxo = rt.cli("gettxout", ftx, "0")
        check(bool(utxo) and round(utxo["value"] * 1e8) == round(out0["value"] * 1e8),
              "%s: the factory output, %d sat, is unspent: nobody took it" % (name, round(out0["value"] * 1e8)))
        fee = round(sum(rt.cli("getrawtransaction", i["txid"], "1")["vout"][i["vout"]]["value"] for i in tx["vin"]) * 1e8
                    - sum(o["value"] for o in tx["vout"]) * 1e8)
        need = -(-tx["vsize"] // 10)   # 0.1 sat/vB, rounded up
        check(need <= fee <= need + 1,
              "%s: its fee is %d sat for %d vB: 0.1 sat/vB" % (name, fee, tx["vsize"]))
        change = round(tx["vout"][1]["value"] * 1e8)
        check(round(out0["value"] * 1e8) + change + fee == slice1.FUNDED_SAT,
              "%s: the host's coin is all accounted for: factory + change + fee = %d" % (name, slice1.FUNDED_SAT))
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d\b" % change, timeout=60) is not None,
              "%s: the host's wallet holds its change, %d sat" % (name, change))
        check(not any(slice1.has(p, r"fund-report scope=%s kind=[234]" % t.tag) for p in everyone),
              "%s: nobody judged the factory abandoned, dead or late" % name)
        check(not any(slice1.has(p, r"fatal|repair") for p in everyone), "%s: no fatal or repair line" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
        honest.stop()
        hider.stop()
        for s in liars:
            s.stop()


def tx_full(rt, txid):
    """getrawtransaction with prevouts (verbosity 2), or {}."""
    try:
        return rt.cli("getrawtransaction", txid, "2")
    except RuntimeError:
        return {}


def sat(btc):
    return int(round(float(btc) * 100000000))


B1_FUNDED_SAT = 20000000   # 0.2 coins: a factory of up to sixteen members


def b1(exe, work, rt, depth, n_members):
    """B1 (audit A of P3; P4): with the host killed after Live, one member
    leaves alone at `depth`. Only its path appears on chain, each step's txid
    is the held tree's (the plan made at Live from the signing engine's
    records), the chain's ledger of the path balances to the satoshi, and
    every step ends buried."""
    name = "B1 depth %d" % depth
    w = slice1.ChainWorld(exe, work, "b1d%d" % depth, rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return
        rt.pay(addr, B1_FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % B1_FUNDED_SAT, timeout=60) is not None,
              "%s: the host's wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900, target=n_members, minimum=n_members)   # the lobby starts when full
        w.open(h, t)
        names = ["m%d" % (i + 1) for i in range(n_members)]
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in names}
        check(all(started(m) for m in ms.values()), "%s: %d members start" % (name, n_members))
        for n in names:
            w.join(ms[n], t)
        check(slice1.state(h, t, "host", slice1.FUNDING, timeout=300), "%s: the round is signed" % name)
        check(slice1.bury(rt, [h] + list(ms.values()), t, timeout=180), "%s: every party goes Live" % name)
        # The plan each member made at Live, from its signing engine's records.
        plans = {}
        for n, m in ms.items():
            hit = m.wait_for(r"exit-plan scope=%s steps=(\d+)" % t.tag, timeout=30)
            if hit:
                steps = int(hit.group(1))
                path = []
                for i in range(steps):
                    s = m.wait_for(r"exit-plan-step scope=%s i=%d txid=([0-9a-f]{64})" % (t.tag, i), timeout=5)
                    path.append(s.group(1) if s else None)
                plans[n] = path
        check(len(plans) == n_members, "%s: every member saved its plan at Live (%d of %d)" % (name, len(plans), n_members))
        who = [n for n, p in plans.items() if len(p) == depth + 2]
        if not check(bool(who), "%s: a member at depth %d" % (name, depth)):
            return
        m1n = who[0]
        m1, path = ms[m1n], plans[m1n]
        others = set()
        for n, p in plans.items():
            others.update(x for x in p if x)
        # The host is gone after Live.
        kill_all([h])
        rt.mine(1)                                   # a tip after the host is gone
        time.sleep(2)
        # The preview (16.3): its id, the amount 0 and one block a step.
        mark = m1.mark()
        m1.send(cmd(0x0701, (12, t.scope)))
        pre = m1.wait_for(r'command-result id=\S* status=200 error=\S* params=\{"preview_id":"([0-9a-f]{32})",'
                          r'"amount_sat_estimate":0,"fee_sat_estimate":0,"blocks":(\d+)\}', timeout=30, start=mark)
        if not check(pre is not None and int(pre.group(2)) == len(path),
                     "%s: %s's preview gives its id, amount 0 and one block a step" % (name, m1n)):
            return
        pid = bytes.fromhex(pre.group(1))
        # A confirm with another preview's id is refused, and starts nothing.
        mark = m1.mark()
        m1.send(cmd(0x0702, (12, t.scope), (14, bytes(16)), (16, struct.pack(">Q", 0))))
        res = m1.wait_for(r"command-result id=\S* status=(\d+) error=(\S+)", timeout=30, start=mark)
        check(res is not None and res.group(1) == "410" and res.group(2) == "preview_expired",
              "%s: a stale preview id answers 410 preview_expired (got %s)" % (name, res.group(0) if res else "nothing"))
        mark = m1.mark()
        m1.send(cmd(0x0702, (12, t.scope), (14, pid), (16, struct.pack(">Q", 0))))
        res = m1.wait_for(r"command-result id=\S* status=(\d+)", timeout=30, start=mark)
        # 202, not 409 already_exiting: the refused confirm started nothing.
        check(res is not None and res.group(1) == "202", "%s: %s leaves alone (202; got %s)"
              % (name, m1n, res.group(0) if res else "nothing"))
        # One block at a time until its exit ends with its path buried.
        end = time.time() + 600
        while time.time() < end and not slice1.has(m1, r"exit_ended"):
            rt.mine(1)
            time.sleep(2)
        check(slice1.has(m1, r"exit_ended") and not slice1.has(m1, r"unexplained_spend"),
              "%s: %s's exit ends (tree path done), no unexplained spend" % (name, m1n))
        # Only m1's path, its txids the held tree's, each buried.
        on_chain = {}
        for x in sorted(others):
            tx = tx_full(rt, x)
            if tx and tx.get("confirmations", 0) > 0:
                on_chain[x] = tx
        check(set(on_chain) == set(path), "%s: on chain exactly %s's path (%d of %d)"
              % (name, m1n, len(set(on_chain) & set(path)), len(path)))
        check(all(on_chain.get(x, {}).get("confirmations", 0) >= 6 for x in path),
              "%s: every step buried (%s)" % (name, ",".join(str(on_chain.get(x, {}).get("confirmations", 0)) for x in path)))
        # The ledger: the path and its anchor children, taken together: what
        # enters from outside (the funding output) equals what they leave
        # unspent plus every fee they paid, to the satoshi.
        txs = [on_chain[x] for x in path if x in on_chain]
        if check(len(txs) == len(path), "%s: every step fetched" % name):
            for tx in list(txs):
                for o in tx["vout"]:
                    if o["scriptPubKey"]["hex"] == "51024e73":
                        sp = rt.cli("gettxspendingprevout", json.dumps([{"txid": tx["txid"], "vout": o["n"]}]))
                        if sp and sp[0].get("spendingtxid"):
                            txs.append(tx_full(rt, sp[0]["spendingtxid"]))
            made = {(tx["txid"], o["n"]) for tx in txs for o in tx["vout"]}
            spent = {(v["txid"], v["vout"]) for tx in txs for v in tx["vin"]}
            enter = sum(sat(v["prevout"]["value"]) for tx in txs for v in tx["vin"] if (v["txid"], v["vout"]) not in made)
            left = sum(sat(o["value"]) for tx in txs for o in tx["vout"] if (tx["txid"], o["n"]) not in spent)
            fees = sum(sat(tx.get("fee", 0)) for tx in txs)
            check(enter == left + fees and enter > 0,
                  "%s: the ledger balances (in %d = unspent %d + fees %d)" % (name, enter, left, fees))
        check(not any(slice1.has(p, r"fatal|repair") for p in ms.values()), "%s: no fatal or repair line" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work = sys.argv[1], sys.argv[2]
    pos = [a for a in sys.argv[3:] if a != "--blind"]
    bindir = pos[0] if pos and pos[0] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        blind = "--blind" in sys.argv[3:]
        s13(exe, work, rt, blind=blind)
        if not blind:                    # the check of S13's checks runs S13 alone
            b1(exe, work, rt, 2, 4)
            b1(exe, work, rt, 3, int(os.environ.get("GZ_B1_DEPTH3_MEMBERS", "16")))
    finally:
        rt.stop()
    return check.result("program_slice15", work)


if __name__ == "__main__":
    sys.exit(main())
