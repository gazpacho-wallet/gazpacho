#!/usr/bin/env python3
"""program_slice15 (docs/SLICE-1.5-PLAN.md, P7): the Slice 1.5 paths on the
local test chain, every party a separate gazpacho-test process, the chain a
real Bitcoin Core regtest node behind Esplora look-alikes (regtest_kit).

    python3 -I slice15.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

The cases that need no program switch are here now; the others (S1 to S12,
R1 to R8) join as their pieces (P1 to P6, P9) reach the integration branch.
Every fee is 0.1 sat/vB. Exits 77 (skipped) without bitcoind.

  S13 (plan 2.13, C11): one of a member's two chain servers hides the
      funding. The host and two members read an honest look-alike; m1 reads
      that one (operator honest) and a second (operator hider, on another
      host spelling). The funding is hidden on the hider as soon as the host
      broadcasts it: status unconfirmed, bytes 404, its outputs absent.
      1. Six blocks are mined: the host, m2 and m3 go Live; m1 does not go
         Live on the honest server's word alone.
      2. The hiding stops but the hider's tip is frozen below the funding's
         block: m1 still does not go Live.
      3. The tip is unfrozen: m1 goes Live at burial as both servers see it.
      Nobody judges the factory abandoned, dead or late. (The clock half of
      step 2, the deadline estimate advancing with real time while the tip
      is frozen, needs about 15 minutes of real time and is not run here.)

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
    """ChainWorld where chosen members read a second look-alike too."""

    def __init__(self, exe, work, name, rt, honest, extra_servers):
        super().__init__(exe, work, name, rt)
        self.honest, self.extra_servers = honest, extra_servers

    def args(self, who, role):
        a = super().args(who, role)
        i = a.index("--chain-url")
        servers = self.honest.chain_args()
        for s in self.extra_servers.get(who, ()):
            servers += s.chain_args()
        a[i:i + 2] = servers
        return a


def mine_watch(rt, n, procs, t, pause=2):
    """n blocks, one every `pause` seconds; returns the processes Live by then."""
    for _ in range(n):
        rt.mine(1)
        time.sleep(pause)
    return [p for p in procs if slice1.live(p, t)]


def s13(exe, work, rt):
    name = "S13"
    honest = rk.Shim(rt.node, name="honest", host="127.0.0.1", log=os.path.join(work, "esplora-honest.log"))
    hider = rk.Shim(rt.node, name="hider", host="localhost", log=os.path.join(work, "esplora-hider.log"))
    w = TwoServerWorld(exe, work, "s13", rt, honest, {"m1": [hider]})
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % name):
            return
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "%s: the host starts on regtest" % name):
            return
        check(h.wait_for(r"wallet-coins count=1 total_sat=%d" % slice1.FUNDED_SAT, timeout=60) is not None,
              "%s: the host's wallet port finds its coin" % name)
        t = slice1.Terms(w.hkey, 900)
        w.open(h, t)
        ms = {n: w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")}
        check(all(started(m) for m in ms.values()), "%s: three members start (m1 on two servers)" % name)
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
        everyone = [h] + list(ms.values())
        check(not any(slice1.has(p, r"fund-report scope=%s kind=[234]" % t.tag) for p in everyone),
              "%s: nobody judged the factory abandoned, dead or late" % name)
        check(not any(slice1.has(p, r"fatal|repair") for p in everyone), "%s: no fatal or repair line" % name)
        w.clean(name)
    finally:
        w.stop()
        kill_all(w.procs)
        honest.stop()
        hider.stop()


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
    bindir = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        s13(exe, work, rt)
        b1(exe, work, rt, 2, 4)
        b1(exe, work, rt, 3, int(os.environ.get("GZ_B1_DEPTH3_MEMBERS", "16")))
    finally:
        rt.stop()
    return check.result("program_slice15", work)


if __name__ == "__main__":
    sys.exit(main())
