#!/usr/bin/env python3
"""The solo tree's end-date payout procedure on a real Bitcoin Core regtest
node (SOLO-TREE.md 6, piece solo-4; exit.md 6.4a).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. Every fee number the procedure uses is [TENTATIVE,
owner to confirm] and lives in gz_xso_params_default (core/exit/exit_solo.c).
THE KEYS ARE TEST KEYS.

Two T1-4 solo trees at 0.1 sat/vB, built and signed by
tests/regtest/solo_payout_regtest (the rules, compared with the import). The
procedure (gz_xso_tip, one call per tip, its state kept in a file) decides;
this script does what it says on the node and checks the chain:
  A. tree A: at tip E - 1 the distribution is refused as non-final; at E the
     procedure says SEND; mined, it pays 100,380 and 3 x 100,379.
  B. tree B published down to its leaves; then each member's channel payout:
     m0 RS-1 and a lying server: at r = 10 sat/vB, Normal, the procedure
        signs one child of 2,337 sat on the member's own output (no wallet
        input); a fourth server inventing a pin and a 500 sat/vB estimate
        changes nothing (logged only, never alerted); mined, the member
        nets 97,663.
     m1 RS-3 raise: 457 sat at 2 sat/vB; three empty blocks later, at
        20 sat/vB, a raise to 4,687 (the stuck-blocks wait); the mined fee is
        exactly H.
     m2 RS-3j: the host's commitment paying b = 99,000 is in the mempool; the
        procedure yields (no child, no alert); mined, the member gets b.
     m3 RS-3d/3g: a stranger's occupant (a child on the payout's anchor) below
        r: exactly one hold event, logged and alerted; no automatic raise on
        later tips; the person's preview and confirm at Y; the child at Y
        evicts the occupant; mined, the member nets 100,000 - Y; the next tip
        gives exactly one resolved event.
Server answers are taken from the node (gettxspendingprevout and
getmempoolentry) and given as three servers.

It starts its own regtest bitcoind (own datadir, a free RPC port on
127.0.0.1, listen=0, no peers), runs, and stops it.

usage: solo_payout_regtest.py SOLO_PAYOUT_REGTEST WORKDIR
Exit 77 (skipped) without GZ_BITCOIN_BIN.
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

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-solo-payout"
RATE = 100        # sat/kvB: the tree's own rate, 0.1 sat/vB
NORMAL = 2        # GZ_XSO_NORMAL
CHANNEL = 3       # GZ_PAYOUT_CHANNEL
ACT = {"0": "none", "1": "send", "2": "child", "3": "resend"}
EV_HOLD, EV_RESOLVED, EV_UNCONFIRMED, EV_YIELD = 1, 2, 3, 5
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
                        "-printtoconsole=0", "-txindex=1"], check=True)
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


def run(cmd):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(str(c) for c in cmd)} failed ({r.returncode}): {r.stderr.strip()}")
    return r.stdout


def kv(words):
    return dict(zip(words[0::2], words[1::2]))


def sats(v):
    return round(v * 1e8)


def accept(node, tx):
    return node.rpc("testmempoolaccept", [tx])[0]


def mine_to(node, addr, height):
    tip = node.rpc("getblockcount")
    if tip < height:
        mine_blocks(node.rpc, height - tip, addr)
    assert node.rpc("getblockcount") == height


def empty_block(node, addr):
    """A block that mines nothing from the mempool (a stuck payout)."""
    node.rpc("generateblock", addr, [])


def confirmations(node, txid):
    try:
        return node.rpc("getrawtransaction", txid, True).get("confirmations", 0)
    except RuntimeError:
        return 0


def le_hex(txid):
    return bytes.fromhex(txid)[::-1].hex()


def occupant_tx(payout_txid, anchor_vout):
    """A stranger's child on the payout's anchor alone: version 3, the 240-sat
    P2A (no witness), one zero-value OP_RETURN output; its fee is 240."""
    return ("03000000" + "01" + le_hex(payout_txid) + anchor_vout.to_bytes(4, "little").hex() + "00" + "ffffffff"
            + "01" + "0000000000000000" + "05" + "6a03ababab" + "00000000")


class Procedure:
    """One payout's procedure: the C tool's decide/signed/preview/confirm."""

    def __init__(self, tool, path, payout, preset=NORMAL):
        self.tool, self.path, self.p, self.preset = tool, path, payout, preset
        if os.path.exists(path):
            os.remove(path)

    def decide(self, tip, servers, confirmed=0, owed=None, cap=10000):
        args = [self.tool, "decide", self.path, self.preset, self.p["kind"], self.p["own"], self.p["vsize"],
                self.p["fee"], tip, confirmed, 1, 1 if owed is not None else 0, owed or 0, cap] + servers
        return parse(run(args))

    def signed(self, txid, fee):
        run([self.tool, "signed", self.path, txid, fee])

    def preview(self, tip, servers):
        w = run([self.tool, "preview", self.path, tip, 1] + servers).split()
        assert w[0] == "preview", w
        return {k: int(v) for k, v in kv(w[1:]).items()}

    def confirm(self, tip, amount, servers):
        w = run([self.tool, "confirm", self.path, tip, 1, amount] + servers).split()
        return {k: int(v) for k, v in kv(w[1:]).items()}


def parse(out):
    d = {"events": []}
    for line in out.splitlines():
        w = line.split()
        if w[0] == "action":
            d.update({k: int(v) for k, v in kv(w).items()})
        elif w[0] == "event":
            d["events"].append({"kind": int(w[1]), "log": int(w[3]), "alert": int(w[5]), "text": " ".join(w[7:])})
    return d


def servers_from_node(node, payout, ours, rate, n=3, liar=None):
    """What each of n servers sees: its estimate (sat/kvB) and any conflict on
    the payout's input (a competitor) or on its anchor (an occupant), not
    counting the payout itself or the wallet's own children."""
    est, kind, txid, pkg_fee, pkg_vs, hc = rate, 0, "-", 0, 0, 0
    spent = node.rpc("gettxspendingprevout", [{"txid": payout["in_txid"], "vout": payout["in_vout"]},
                                              {"txid": payout["txid"], "vout": payout["anchor"]}])
    for i, s in enumerate(spent):
        sp = s.get("spendingtxid")
        if not sp or sp == payout["txid"] or sp in ours:
            continue
        e = node.rpc("getmempoolentry", sp)
        kind, txid = (1, sp) if i == 0 else (2, sp)
        pkg_fee, pkg_vs = sats(e["fees"]["ancestor"]), e["ancestorsize"]
        if i == 0:
            tx = node.rpc("getrawtransaction", sp, True)
            hc = int(any(o["scriptPubKey"]["hex"] == payout["script"] for o in tx["vout"]))
    out = [f"{est},{kind},{txid},{pkg_fee},{pkg_vs},{hc}" for _ in range(n)]
    if liar:
        out.append(liar)
    return out


def build_tree(node, tool, addr, work, name):
    w = run([tool, "params", RATE]).split()
    amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
    assert amount == 401783, amount
    info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
    fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
    ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
    node.rpc("generatetoaddress", 1, addr)
    ftx = node.rpc("getrawtransaction", ftxid, True)
    vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
    E = node.rpc("getblockcount") + 12
    nodes, payouts, chans = [], [], {}
    for line in run([tool, "build", RATE, ftxid, vout, amount, E]).splitlines():
        w = line.split()
        if w[0] == "node":
            nodes.append(kv(w))
        elif w[0] == "payout":
            d = kv(w)
            d["pays"] = []
            payouts.append(d)
        elif w[0] == "pays":
            payouts[int(w[1])]["pays"].append((int(w[2]), int(w[3]), int(w[4]), w[5]))
        elif w[0] == "chan":
            chans[int(w[1])] = kv(w)
    for d in nodes + payouts:
        dec = node.rpc("decoderawtransaction", d["tx"])
        assert dec["txid"] == d["txid"] and dec["version"] == 3
        d["dec"] = dec
    print(f"tree {name}: funding {ftxid}:{vout}, {amount} sat; E = {E}")
    return {"E": E, "nodes": nodes, "payouts": payouts, "chans": chans, "fund": (ftxid, vout)}


def channel_payout(tree, m):
    q = next(p for p in tree["payouts"] if int(p["kind"]) == CHANNEL and int(p["first"]) == m)
    dec = q["dec"]
    assert len(dec["vin"]) == 1 and len(dec["vout"]) == 2 and dec["vout"][1]["scriptPubKey"]["hex"] == P2A
    member, own, index, script = q["pays"][0]
    assert member == m and index == 0 and own == 100000 and int(q["vsize"]) == 124 and int(q["fee"]) == 13, q
    return {"txid": q["txid"], "tx": q["tx"], "kind": CHANNEL, "own": own, "vsize": 124, "fee": 13,
            "in_txid": dec["vin"][0]["txid"], "in_vout": dec["vin"][0]["vout"], "anchor": 1, "script": script}


def only(events, kind):
    return [e for e in events if e["kind"] == kind]


def no_secret(text):
    """A log line names the payout, the contest, Z and the servers; never a key
    or a signature (no hex run longer than a txid)."""
    for word in text.replace("=", " ").split():
        assert not (len(word) > 64 and all(c in "0123456789abcdef" for c in word)), text


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        node.rpc("createwallet", WALLET)
        addr = node.rpc("getnewaddress", wallet=WALLET)
        mine_blocks(node.rpc, 101, addr)
        A = build_tree(node, tool, addr, work, "A")
        B = build_tree(node, tool, addr, work, "B")
        E = max(A["E"], B["E"])

        print("A. the distribution transaction (6.4a, a payout at E)")
        dist = A["payouts"][0]
        assert dist["kind"] == "1" and dist["vsize"] == "253" and dist["fee"] == "26", dist
        assert [a for _, a, _, _ in dist["pays"]] == [100380, 100379, 100379, 100379]
        mine_to(node, addr, A["E"] - 1)
        r = accept(node, dist["tx"])
        assert not r["allowed"] and r.get("reject-reason") == "non-final", r
        proc = Procedure(tool, os.path.join(work, "dist.state"),
                         {"kind": 1, "own": 100380, "vsize": 253, "fee": 26})
        mine_to(node, addr, A["E"])
        d = proc.decide(A["E"], ["0,0,-,0,0,0"] * 3)
        assert ACT[str(d["action"])] == "send" and not d["events"], d
        assert node.rpc("sendrawtransaction", dist["tx"]) == dist["txid"]
        node.rpc("generatetoaddress", 1, addr)
        got = node.rpc("getrawtransaction", dist["txid"], True)
        assert got["confirmations"] >= 1
        assert [sats(o["value"]) for o in got["vout"]] == [100380, 100379, 100379, 100379, 240]
        print(f"   tip {A['E'] - 1}: refused (non-final); tip {A['E']}: send; mined 100,380 + 3 x 100,379")

        print("B. tree B published down to its leaves")
        for n in B["nodes"]:
            assert node.rpc("sendrawtransaction", n["tx"]) == n["txid"]
            node.rpc("generatetoaddress", 1, addr)
            assert confirmations(node, n["txid"]) >= 1, n["txid"]
        mine_to(node, addr, max(E, node.rpc("getblockcount")))
        pay = [channel_payout(B, m) for m in range(4)]
        for p in pay:
            assert accept(node, p["tx"])["allowed"]

        print("m0. RS-1 at 10 sat/vB, and a lying single server")
        p = pay[0]
        proc = Procedure(tool, os.path.join(work, "m0.state"), p)
        tip = node.rpc("getblockcount")
        liar = f"500000,1,{'ee' * 32},900000,300,0"
        d = proc.decide(tip, servers_from_node(node, p, set(), 10000, liar=liar))
        assert ACT[str(d["action"])] == "child" and d["fee"] == 2337 and d["estimate"] == 10000, d
        unc = only(d["events"], EV_UNCONFIRMED)
        assert len(d["events"]) == 1 and len(unc) == 1 and unc[0]["log"] == 1 and unc[0]["alert"] == 0, d
        no_secret(unc[0]["text"])
        honest = Procedure(tool, os.path.join(work, "m0b.state"), p).decide(
            tip, servers_from_node(node, p, set(), 10000))
        assert honest["action"] == d["action"] and honest["fee"] == d["fee"] and not honest["events"], honest
        w = run([tool, "child", p["txid"], 0, 100000, 2337, 0, 0]).split()
        child = kv(w[1:])
        assert child["vsize"] == "111", child
        proc.signed(child["txid"], 2337)
        res = node.rpc("submitpackage", [p["tx"], child["tx"]])
        assert res["package_msg"] == "success", res
        node.rpc("generatetoaddress", 1, addr)
        got = node.rpc("getrawtransaction", child["txid"], True)
        assert got["confirmations"] >= 1 and sats(got["vout"][0]["value"]) == 97663
        assert got["vout"][0]["scriptPubKey"]["hex"] == p["script"] and len(got["vin"]) == 1
        d = proc.decide(tip + 1, servers_from_node(node, p, {child["txid"]}, 10000), confirmed=1)
        assert d["action"] == 0 and not only(d["events"], EV_HOLD), d
        print("   one child of 2,337 sat, no wallet input; the liar logged once, never alerted; nets 97,663")

        print("m1. RS-3: a raise only after the stuck-blocks wait")
        p = pay[1]
        proc = Procedure(tool, os.path.join(work, "m1.state"), p)
        tip = node.rpc("getblockcount")
        d = proc.decide(tip, servers_from_node(node, p, set(), 2000))
        assert ACT[str(d["action"])] == "child" and d["fee"] == 457, d
        c1 = kv(run([tool, "child", p["txid"], 0, 100000, 457, 1, 0]).split()[1:])
        proc.signed(c1["txid"], 457)
        assert node.rpc("submitpackage", [p["tx"], c1["tx"]])["package_msg"] == "success"
        ours = {c1["txid"]}
        for k in (1, 2):
            empty_block(node, addr)
            d = proc.decide(tip + k, servers_from_node(node, p, ours, 20000))
            assert d["fee"] <= 457 and ACT[str(d["action"])] != "child", (k, d)
        empty_block(node, addr)
        d = proc.decide(tip + 3, servers_from_node(node, p, ours, 20000))
        assert ACT[str(d["action"])] == "child" and d["fee"] == 4687, d
        c2 = kv(run([tool, "child", p["txid"], 0, 100000, 4687, 1, 0]).split()[1:])
        proc.signed(c2["txid"], 4687)
        assert node.rpc("sendrawtransaction", c2["tx"]) == c2["txid"]
        node.rpc("generatetoaddress", 1, addr)
        assert confirmations(node, c2["txid"]) >= 1 and confirmations(node, c1["txid"]) == 0
        got = node.rpc("getrawtransaction", c2["txid"], True)
        assert sats(got["vout"][0]["value"]) == 100000 - 4687
        print("   457 sat, nothing more for two stuck blocks, 4,687 at the third; mined at H = 4,687")

        print("m2. RS-3j: the host's commitment paying b is not bid against")
        p = pay[2]
        chan_tx = node.rpc("getrawtransaction", p["in_txid"], True)
        chan_script = chan_tx["vout"][p["in_vout"]]["scriptPubKey"]["hex"]
        chan_amount = sats(chan_tx["vout"][p["in_vout"]]["value"])
        hc = kv(run([tool, "hostcommit", p["in_txid"], p["in_vout"], chan_amount, chan_script, 2, 99000,
                     2000]).split()[1:])
        assert node.rpc("sendrawtransaction", hc["tx"]) == hc["txid"]
        proc = Procedure(tool, os.path.join(work, "m2.state"), p)
        tip = node.rpc("getblockcount")
        srv = servers_from_node(node, p, set(), 10000)
        assert srv[0].split(",")[1] == "1" and srv[0].endswith(",1"), srv
        d = proc.decide(tip, srv, owed=99000)
        assert d["action"] == 0 and d["fee"] == 0, d
        y = only(d["events"], EV_YIELD)
        assert len(d["events"]) == 1 and len(y) == 1 and y[0]["alert"] == 0, d
        d = proc.decide(tip, srv, owed=99000)
        assert d["action"] == 0 and not d["events"], d
        node.rpc("generatetoaddress", 1, addr)
        got = node.rpc("getrawtransaction", hc["txid"], True)
        assert got["confirmations"] >= 1 and sats(got["vout"][0]["value"]) == 99000
        assert got["vout"][0]["scriptPubKey"]["hex"] == p["script"]
        r = accept(node, p["tx"])
        assert not r["allowed"], r
        print("   no child, logged once, no alert; the member gets exactly b = 99,000")

        print("m3. RS-3d/RS-3g: an occupant below r is a hold; the person raises")
        p = pay[3]
        assert node.rpc("sendrawtransaction", p["tx"]) == p["txid"]
        occ = occupant_tx(p["txid"], 1)
        occ_txid = node.rpc("sendrawtransaction", occ)
        proc = Procedure(tool, os.path.join(work, "m3.state"), p)
        tip = node.rpc("getblockcount")
        srv = servers_from_node(node, p, set(), 10000)
        assert srv[0].split(",")[1:3] == ["2", occ_txid], srv
        d = proc.decide(tip, srv)
        holds = only(d["events"], EV_HOLD)
        assert len(holds) == 1 and holds[0]["log"] == 1 and holds[0]["alert"] == 1, d
        assert ACT[str(d["action"])] != "child", d
        no_secret(holds[0]["text"])
        assert "contest=2" in holds[0]["text"] or "occupant" in holds[0]["text"], holds[0]
        for k in (1, 2, 3, 4):
            empty_block(node, addr)
            d = proc.decide(tip + k, servers_from_node(node, p, set(), 10000))
            assert ACT[str(d["action"])] != "child" and not only(d["events"], EV_HOLD), (k, d)
        tip += 4
        pv = proc.preview(tip, servers_from_node(node, p, set(), 10000))
        assert pv["has_y"] == 1 and pv["possible"] == 1 and pv["y"] > 0, pv
        Y = pv["y"]
        cf = proc.confirm(tip, Y, servers_from_node(node, p, set(), 10000))
        assert cf["code"] == 0 and ACT[str(cf["action"])] == "child" and cf["fee"] == Y, cf
        cy = kv(run([tool, "child", p["txid"], 0, 100000, Y, 3, 0]).split()[1:])
        proc.signed(cy["txid"], Y)
        assert node.rpc("sendrawtransaction", cy["tx"]) == cy["txid"]
        assert occ_txid not in node.rpc("getrawmempool"), "the occupant was not evicted"
        node.rpc("generatetoaddress", 1, addr)
        got = node.rpc("getrawtransaction", cy["txid"], True)
        assert got["confirmations"] >= 1 and sats(got["vout"][0]["value"]) == 100000 - Y
        d = proc.decide(tip + 1, servers_from_node(node, p, {cy["txid"]}, 10000), confirmed=1)
        res = only(d["events"], EV_RESOLVED)
        assert len(res) == 1 and res[0]["log"] == 1 and res[0]["alert"] == 1 and len(d["events"]) == 1, d
        d = proc.decide(tip + 2, servers_from_node(node, p, {cy["txid"]}, 10000), confirmed=1)
        assert not d["events"] and d["action"] == 0, d
        print(f"   one hold event (logged, alerted), no automatic raise for 4 tips; Y = {Y}; "
              f"the occupant evicted; nets {100000 - Y}; one resolved event")
        print("PASS")
        return 0
    finally:
        node.stop()


if __name__ == "__main__":
    sys.exit(main())
