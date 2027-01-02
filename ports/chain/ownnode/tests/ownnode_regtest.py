#!/usr/bin/env python3
"""The own-node backend against a real Bitcoin Core regtest node
(ports/chain/ownnode/README.md, "Tests").

Starts its own bitcoind (own datadir, a free RPC port on 127.0.0.1, no
peers, cookie authentication), drives it with bitcoin's own RPC, and asks
the backend through the real libcurl transport with ownnode_probe:
  1. sync: the tip; a transaction broadcast through the backend, seen in the
     mempool and in the script's outputs; mined, then confirmed and checked
     six deep by gz_chain_confirm_tx; its block, raw bytes and Merkle branch;
  2. a spend: unspent, spent in the mempool, spent in a block;
  3. a package (submitpackage);
  4. a reorganisation: the block holding the spend invalidated, two empty
     blocks mined in its place: a new tip, the reorganisation counted, the
     spend back in the mempool; then mined again at the new height;
  5. a cookie file other users may read: not used; a wrong cookie: refused
     (rejected), never "not found";
  6. a pruned node (-prune=1 -fastprune, pruneblockchain): the tip, headers,
     current coins and recent blocks answered; an old block, an old
     transaction and a script's history: needs-other-source;
  7. a reorganisation inside one call: depth 1, 2 and 6, landing before
     each request of a query in turn (status, outspend, raw bytes, a
     branch; on a new and on a warm backend), made by the probe itself
     (invalidateblock, generateblock); every answer after it equal to a
     fresh backend's, a spent coin never "not spent", a confirmed
     transaction never "unknown".
Exit 77 (skipped) without GZ_BITCOIN_BIN.

usage: ownnode_regtest.py OWNNODE_PROBE WORKDIR [reorg]
  without "reorg": parts 1 to 6 (ctest chain_ownnode_regtest);
  with it: part 7 only (ctest chain_ownnode_reorg_regtest).
"""
import base64
import http.client
import json
import os
import shutil
import socket
import subprocess
import sys
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "..", "tests", "program"))
from mine_blocks import mine_blocks  # noqa: E402


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir, extra):
        self.bindir, self.datadir, self.port = bindir, datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", "-fallbackfee=0.0001", "-printtoconsole=0"] + extra, check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(200):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)
        for _ in range(200):
            try:
                self.rpc("getblockcount")
                return
            except Exception:
                time.sleep(0.1)
        raise RuntimeError("bitcoind did not start")

    def rpc(self, method, *params, wallet=None):
        with open(self.cookie) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=120)
        path = "/wallet/" + wallet if wallet else "/"
        c.request("POST", path, json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": list(params)}),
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
        for _ in range(100):
            if not os.path.exists(os.path.join(self.datadir, "regtest", "bitcoind.pid")):
                return
            time.sleep(0.1)


FAILED = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        FAILED.append(what)


def probe(exe, node, floor, *args, cookie=None):
    out = subprocess.run([exe, str(node.port), cookie or node.cookie, str(floor)] + [str(a) for a in args],
                         capture_output=True, text=True, timeout=300)
    kv = {}
    for line in out.stdout.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            kv.setdefault(k, v)
            if k == "out":
                kv.setdefault("outs", []).append(v)
    if "result" not in kv:
        print(out.stdout, out.stderr)
    return kv


def signed_spend(node, w, txid, vout, value, to):
    raw = node.rpc("createrawtransaction", [{"txid": txid, "vout": vout}], [{to: round(value, 8)}], wallet=w)
    s = node.rpc("signrawtransactionwithwallet", raw, wallet=w)
    assert s["complete"]
    return s["hex"]


def reorg_injection(exe, bindir, work):
    n = Node(bindir, os.path.join(work, "reorg"), [])
    try:
        w = "r"
        n.rpc("createwallet", w)
        mine_to = n.rpc("getnewaddress", "", "bech32", wallet=w)
        mine_blocks(n.rpc, 1200, mine_to)
        # regtest halves the subsidy every 150 blocks: any mature coin of 0.01 or more
        coins = sorted((u for u in n.rpc("listunspent", 101, 99999, wallet=w) if u["amount"] >= 0.01),
                       key=lambda u: -u["confirmations"])
        used = 0
        cases, bad, failed_reorgs = 0, [], 0
        for depth in (1, 2, 6):
            for query in ("status-x", "outspend-x", "raw-x", "proof-y"):
                for warm in (0, 1):
                    for k in range(1, 400):
                        coin = coins[used]
                        used += 1
                        dest = n.rpc("getnewaddress", "", "bech32", wallet=w)
                        xv = round(float(coin["amount"]) - 0.0001, 8)
                        x_hex = signed_spend(n, w, coin["txid"], coin["vout"], xv, dest)
                        x = n.rpc("decoderawtransaction", x_hex)
                        spk = n.rpc("getaddressinfo", dest, wallet=w)["scriptPubKey"]
                        yraw = n.rpc("createrawtransaction", [{"txid": x["txid"], "vout": 0}],
                                     [{mine_to: round(xv - 0.0001, 8)}])
                        ys = n.rpc("signrawtransactionwithwallet", yraw,
                                   [{"txid": x["txid"], "vout": 0, "scriptPubKey": spk, "amount": xv}], wallet=w)
                        floor = n.rpc("getblockcount") - 8
                        # a new coinbase address each time: an empty block mined again on the
                        # same parent in the same second would be one already invalidated
                        cb_to = n.rpc("getnewaddress", "", "bech32", wallet=w)
                        r = probe(exe, n, floor, "reorgat", k, depth, warm, query, cb_to, x_hex, ys["hex"])
                        if r.get("result") == "reorg-failed":
                            failed_reorgs += 1
                            break
                        if r.get("fired") != "1":
                            break
                        cases += 1
                        if r.get("verdict") != "ok":
                            bad.append(f"depth {depth} before request {k} of {query} ({'warm' if warm else 'new'}): "
                                       f"during {r.get('during')}; {r.get('mismatch')}")
        for b in bad[:10]:
            print("     " + b)
        check(failed_reorgs == 0, "reorganisation inside a call: the probe's reorganisations were all made")
        check(cases > 200, f"reorganisation inside a call: {cases} cases (depths 1, 2, 6 before each request)")
        check(not bad, f"reorganisation inside a call: every answer a fresh backend's ({len(bad)} differ)")
    finally:
        n.stop()


def main():
    if len(sys.argv) not in (3, 4) or (len(sys.argv) == 4 and sys.argv[3] != "reorg"):
        print(__doc__)
        return 2
    exe, work = sys.argv[1], sys.argv[2]
    only_reorg = len(sys.argv) == 4
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("GZ_BITCOIN_BIN not set: skipped")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    started = time.time()
    if only_reorg:
        reorg_injection(exe, bindir, work)
        print(f"chain_ownnode_reorg_regtest: {len(FAILED)} failed, {time.time() - started:.0f} s")
        return 1 if FAILED else 0

    # ---- 1 to 5: a full node -------------------------------------------------
    n = Node(bindir, os.path.join(work, "full"), [])
    try:
        w = "w"
        n.rpc("createwallet", w)
        mine_to = n.rpc("getnewaddress", "", "bech32", wallet=w)
        mine_blocks(n.rpc, 110, mine_to)
        t = probe(exe, n, 0, "tip")
        check(t["result"] == "ok" and t["height"] == "110" and t["hash"] == n.rpc("getbestblockhash"), "tip")
        check(t["pruned"] == "0" and t["txindex"] == "0", "a full node without -txindex")

        dest = n.rpc("getnewaddress", "", "bech32", wallet=w)
        spk = n.rpc("getaddressinfo", dest, wallet=w)["scriptPubKey"]
        coin = [u for u in n.rpc("listunspent", 1, 9999, wallet=w) if u["amount"] == 50][0]
        tx_hex = signed_spend(n, w, coin["txid"], coin["vout"], 49.9999, dest)
        txid = n.rpc("decoderawtransaction", tx_hex)["txid"]
        b = probe(exe, n, 0, "broadcast", tx_hex)
        check(b["result"] == "ok" and b["txid"] == txid and b["already_known"] == "0", "broadcast through the node")
        check(txid in n.rpc("getrawmempool"), "the node has it in its mempool")
        s = probe(exe, n, 0, "status", txid)
        check(s["result"] == "ok" and s["state"] == "mempool", "status: mempool")
        o = probe(exe, n, 0, "outputs", spk)
        check(o["result"] == "ok" and o["count"] == "1" and o["outs"][0] == f"{txid}:0:4999990000:0:0",
              "outputs: the unconfirmed coin")
        b2 = probe(exe, n, 0, "broadcast", tx_hex)
        check(b2["result"] == "ok", "broadcast again: the node takes it as known")

        n.rpc("generatetoaddress", 1, mine_to)
        s = probe(exe, n, 0, "status", txid)
        check(s["result"] == "ok" and s["state"] == "confirmed" and s["height"] == "111", "status: confirmed at 111")
        c1 = probe(exe, n, 0, "confirm", txid, 1)
        check(c1["result"] == "ok" and c1["checked"] == "1", "a checked confirmation, one deep")
        n.rpc("generatetoaddress", 5, mine_to)
        c6 = probe(exe, n, 0, "confirm", txid, 6)
        check(c6["result"] == "ok" and c6["checked"] == "6" and c6["height"] == "111", "checked six deep")
        o = probe(exe, n, 0, "outputs", spk)
        check(o["result"] == "ok" and o["outs"][0] == f"{txid}:0:4999990000:1:111", "outputs: confirmed at 111")
        sm = probe(exe, n, 0, "summary", 111)
        check(sm["result"] == "ok" and sm["tx_count"] == "2" and sm["hash"] == n.rpc("getblockhash", 111), "block summary")
        r = probe(exe, n, 0, "raw", txid)
        check(r["result"] == "ok" and r["len"] == str(len(tx_hex) // 2), "raw transaction from its block")
        p = probe(exe, n, 0, "proof", txid)
        check(p["result"] == "ok" and p["height"] == "111" and p["pos"] == "1", "Merkle branch")
        h = probe(exe, n, 0, "history", spk)
        check(h["result"] == "ok" and h["confirmed"] == "1" and h["mempool"] == "0", "script history")
        mf = probe(exe, n, 0, "minfee")
        check(mf["result"] == "ok" and int(mf["sat_per_kvb"]) > 0, "mempool minimum fee")
        fe = probe(exe, n, 0, "fees")
        check(fe["result"] == "ok", "fee estimates (none on a fresh regtest chain)")
        none = "00" * 31 + "01"
        u = probe(exe, n, 0, "status", none)
        check(u["result"] == "ok" and u["state"] == "unknown", "an unknown transaction")

        # ---- 2: a spend ----
        os0 = probe(exe, n, 0, "outspend", txid, 0)
        check(os0["result"] == "ok" and os0["spent"] == "0", "outspend: unspent")
        dest2 = n.rpc("getnewaddress", "", "bech32", wallet=w)
        sp_hex = signed_spend(n, w, txid, 0, 49.9998, dest2)
        sp_id = n.rpc("sendrawtransaction", sp_hex)
        os1 = probe(exe, n, 0, "outspend", txid, 0)
        check(os1["result"] == "ok" and os1["spent"] == "1" and os1["confirmed"] == "0" and os1["spender"] == sp_id,
              "outspend: spent in the mempool")
        n.rpc("generatetoaddress", 1, mine_to)
        spend_block = n.rpc("getbestblockhash")
        spend_height = n.rpc("getblockcount")
        os2 = probe(exe, n, 0, "outspend", txid, 0)
        check(os2["result"] == "ok" and os2["spent"] == "1" and os2["confirmed"] == "1" and
              os2["height"] == str(spend_height) and os2["vin"] == "0", "outspend: spent in a block")

        # ---- 3: a package ----
        coin2 = [u for u in n.rpc("listunspent", 1, 9999, wallet=w) if u["amount"] == 50][0]
        mid = n.rpc("getnewaddress", "", "bech32", wallet=w)
        par_hex = signed_spend(n, w, coin2["txid"], coin2["vout"], 49.9999, mid)
        par = n.rpc("decoderawtransaction", par_hex)
        mid_spk = n.rpc("getaddressinfo", mid, wallet=w)["scriptPubKey"]
        craw = n.rpc("createrawtransaction", [{"txid": par["txid"], "vout": 0}], [{mine_to: 49.9998}])
        cs = n.rpc("signrawtransactionwithwallet", craw,
                   [{"txid": par["txid"], "vout": 0, "scriptPubKey": mid_spk, "amount": 49.9999}], wallet=w)
        pk = probe(exe, n, 0, "package", par_hex, cs["hex"])
        check(pk["result"] == "ok" and pk["parent"] == "ok" and pk["child"] == "ok", "package through submitpackage")
        mp = n.rpc("getrawmempool")
        check(par["txid"] in mp, "the package's parent is in the mempool")

        # ---- 4: a reorganisation ----
        t0 = probe(exe, n, 0, "tip")
        n.rpc("invalidateblock", spend_block)
        empty_to = n.rpc("getnewaddress", "", "bech32", wallet=w)
        n.rpc("generateblock", empty_to, [])
        n.rpc("generateblock", empty_to, [])
        t1 = probe(exe, n, 0, "tip")
        check(t1["result"] == "ok" and int(t1["height"]) == spend_height + 1 and t1["hash"] != t0["hash"],
              "reorganisation: the new tip")
        # the probe is a new process each time: the counter is seen within one
        # process in the unit tests; here the block at the old height changed
        hh = n.rpc("getblockhash", spend_height)
        check(hh != spend_block, "reorganisation: another block at the spend's height")
        s = probe(exe, n, 0, "status", sp_id)
        check(s["result"] == "ok" and s["state"] == "mempool", "reorganisation: the spend back in the mempool")
        os3 = probe(exe, n, 0, "outspend", txid, 0)
        check(os3["result"] == "ok" and os3["spent"] == "1" and os3["confirmed"] == "0", "reorganisation: spent in the mempool again")
        n.rpc("generatetoaddress", 1, mine_to)
        s = probe(exe, n, 0, "status", sp_id)
        check(s["result"] == "ok" and s["state"] == "confirmed" and s["height"] == str(spend_height + 2),
              "reorganisation: confirmed again at the new height")

        # ---- 5: a wrong cookie ----
        bad = os.path.join(work, "bad.cookie")
        with open(bad, "w") as f:
            f.write("__cookie__:" + "0" * 64)
        # open to other users: refused by the backend's own read, so it never reaches the node (why 5, the
        # credential could not be read)
        os.chmod(bad, 0o644)
        oc = probe(exe, n, 0, "tip", cookie=bad)
        check(oc["result"] == "unreachable" and oc["why"] == "5" and "height" not in oc,
              "a cookie file other users may read: not used")
        # closed, as Bitcoin Core writes it: sent, and the node itself refuses it (why 4)
        os.chmod(bad, 0o600)
        wc = probe(exe, n, 0, "tip", cookie=bad)
        check(wc["result"] == "rejected" and wc["why"] == "4" and "height" not in wc, "a wrong cookie: refused")
    finally:
        n.stop()

    # ---- 6: a pruned node ---------------------------------------------------------
    pn = Node(bindir, os.path.join(work, "pruned"), ["-prune=1", "-fastprune"])
    try:
        w = "p"
        pn.rpc("createwallet", w)
        mine_to = pn.rpc("getnewaddress", "", "bech32", wallet=w)
        mine_blocks(pn.rpc, 110, mine_to)
        dest = pn.rpc("getnewaddress", "", "bech32", wallet=w)
        spk = pn.rpc("getaddressinfo", dest, wallet=w)["scriptPubKey"]
        coin = [u for u in pn.rpc("listunspent", 1, 9999, wallet=w) if u["amount"] == 50][0]
        old_hex = signed_spend(pn, w, coin["txid"], coin["vout"], 49.9999, dest)
        old = pn.rpc("sendrawtransaction", old_hex)
        pn.rpc("generatetoaddress", 1, mine_to)  # the old transaction at 111
        for _ in range(14):
            pn.rpc("generatetoaddress", 100, mine_to)
        tip = pn.rpc("getblockcount")
        kept = pn.rpc("pruneblockchain", tip - 300)
        info = pn.rpc("getblockchaininfo")
        prune_height = info["pruneheight"]
        check(info["pruned"] and prune_height > 111, f"the node pruned below {prune_height} (asked {tip - 300}, kept from {kept})")
        t = probe(exe, pn, 0, "tip")
        check(t["result"] == "ok" and t["height"] == str(tip) and t["pruned"] == "1" and
              t["prune_height"] == str(prune_height), "pruned: the tip and the prune height")
        hd = probe(exe, pn, 0, "header", 10)
        check(hd["result"] == "ok", "pruned: an old header")
        sm = probe(exe, pn, 0, "summary", tip - 1)
        check(sm["result"] == "ok", "pruned: a recent block")
        so = probe(exe, pn, 0, "summary", 10)
        check(so["result"] == "needs-other-source" and so["why"] == "1", "pruned: an old block needs another source")
        o = probe(exe, pn, 0, "outputs", spk)
        check(o["result"] == "ok" and o["count"] == "1" and o["outs"][0] == f"{old}:0:4999990000:1:111",
              "pruned: a current coin made below the prune height")
        s = probe(exe, pn, 0, "status", old)
        check(s["result"] == "needs-other-source", "pruned: an old transaction needs another source (never unknown)")
        r = probe(exe, pn, 0, "raw", old)
        check(r["result"] == "needs-other-source", "pruned: its raw bytes need another source")
        h = probe(exe, pn, 0, "history", spk)
        check(h["result"] == "needs-other-source", "pruned: a script's history needs another source")
        none = "00" * 31 + "01"
        u = probe(exe, pn, 0, "status", none)
        check(u["result"] == "needs-other-source", "pruned: an unknown transaction may be below: needs another source")
        u2 = probe(exe, pn, prune_height, "status", none)
        check(u2["result"] == "ok" and u2["state"] == "unknown", "pruned: a wallet born above the prune height: unknown")
        dest3 = pn.rpc("getnewaddress", "", "bech32", wallet=w)
        new_hex = signed_spend(pn, w, old, 0, 49.9998, dest3)
        b = probe(exe, pn, 0, "broadcast", new_hex)
        check(b["result"] == "ok", "pruned: broadcast through the node")
        pn.rpc("generatetoaddress", 1, mine_to)
        os_ = probe(exe, pn, 0, "outspend", old, 0)
        check(os_["result"] == "needs-other-source", "pruned: a spend of a coin made below the prune height: needs another source")
    finally:
        pn.stop()

    print(f"chain_ownnode_regtest: {len(FAILED)} failed, {time.time() - started:.0f} s")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
