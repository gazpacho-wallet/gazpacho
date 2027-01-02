#!/usr/bin/env python3
"""Design 2's payouts on a real Bitcoin Core regtest node (DESIGN-2-BUILD.md, piece B4).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

A T1-4 design-2 tree at 0.1 sat/vB (funding 804,835), built and signed by
tests/regtest/payout_regtest (the rules, compared with the import), then on
the node:
  1. at tip E - 1 the distribution transaction is refused as non-final; at
     tip E it is accepted (testmempoolaccept), paying 201,143 and 3 x 201,142
     to the members' payout scripts, nothing to the host;
  2. the root kickoff published: the distribution is dead (its input spent),
     and each root output's tree payout is accepted; one is mined, paying
     201,016 to each of its two members;
  3. member 1's path published down to its leaf transaction: the depth-1
     output's payout is accepted; the leaf kickoff's output has exactly one
     payout, the kickoff payout (B0-1; exit.md 3.1, owner OD-1 (a)), paying
     200,510 to member 1 alone, accepted before the leaf transaction spends
     that output; the channel and spare payouts are mined, each paying
     exactly 100,000 to member 1's payout script.
Every signature is a MuSig2 key-path signature of the host and the members
under the spent output, so the node itself confirms who can spend each one.

It starts its own regtest bitcoind (own datadir, a free RPC port on
127.0.0.1, listen=0, no peers), runs, and stops it.

usage: payout_regtest.py PAYOUT_REGTEST WORKDIR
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

WALLET = "gz-payout"
RATE = 100   # sat/kvB: the owner's 0.1 sat/vB
N = 4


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
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"{' '.join(cmd)} failed: {r.stderr.strip()}")
    return r.stdout


def kv(words):
    return dict(zip(words[0::2], words[1::2]))


def accept(node, tx):
    return node.rpc("testmempoolaccept", [tx])[0]


def sats(v):
    return round(v * 1e8)


def mine_to(node, addr, height):
    tip = node.rpc("getblockcount")
    if tip < height:
        mine_blocks(node.rpc, height - tip, addr)
    assert node.rpc("getblockcount") == height


def publish(node, addr, tx, txid):
    assert node.rpc("sendrawtransaction", tx) == txid
    node.rpc("generatetoaddress", 1, addr)
    assert node.rpc("getrawtransaction", txid, True).get("confirmations", 0) >= 1, txid


def check_paid(node, txid, pays):
    """Every member output of a mined payout: exactly its amount to its script; the anchor last."""
    got = node.rpc("getrawtransaction", txid, True)
    assert got.get("confirmations", 0) >= 1, txid
    assert got["version"] == 3
    for j, (m, amount, script) in enumerate(pays):
        o = got["vout"][j]
        assert sats(o["value"]) == amount and o["scriptPubKey"]["hex"] == script, (txid, j, o)
    assert got["vout"][-1]["scriptPubKey"]["hex"] == "51024e73" and sats(got["vout"][-1]["value"]) == 240
    assert len(got["vout"]) == len(pays) + 1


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
        w = run([tool, "params", str(N), str(RATE)]).split()
        amount, script = int(w[w.index("funding") + 1]), w[w.index("script") + 1]
        assert amount == 804835, amount
        info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
        fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
        ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
        node.rpc("generatetoaddress", 1, addr)
        ftx = node.rpc("getrawtransaction", ftxid, True)
        vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
        E = node.rpc("getblockcount") + 12
        print(f"T1-{N} design 2 at {RATE} sat/kvB: funding {ftxid}:{vout}, {amount} sat; E = {E}")
        nodes, payouts = [], []
        for line in run([tool, "build", str(N), str(RATE), ftxid, str(vout), str(amount), str(E)]).splitlines():
            w = line.split()
            if w[0] == "node":
                nodes.append(kv(w))
            elif w[0] == "payout":
                d = kv(w)
                d["pays"] = []
                payouts.append(d)
            elif w[0] == "pays":
                payouts[int(w[1])]["pays"].append((int(w[2]), int(w[3]), w[4]))
        for d in nodes + payouts:
            dec = node.rpc("decoderawtransaction", d["tx"])
            assert dec["txid"] == d["txid"] and dec["version"] == 3
        dist = payouts[0]
        assert dist["kind"] == "1" and dist["node"] == "-1"
        assert [a for _, a, _ in dist["pays"]] == [201143, 201142, 201142, 201142]
        member_scripts = [s for _, _, s in dist["pays"]]
        assert script not in member_scripts

        print("1. the distribution transaction, lock time E")
        mine_to(node, addr, E - 1)
        r = accept(node, dist["tx"])
        assert not r["allowed"] and r.get("reject-reason") == "non-final", r
        print(f"   tip {E - 1}: refused ({r['reject-reason']})")
        mine_to(node, addr, E)
        r = accept(node, dist["tx"])
        assert r["allowed"], r
        assert sats(r["fees"]["base"]) == 26, r
        print(f"   tip {E}: accepted, {r['vsize']} vB, fee 26 sat; pays 201,143 + 3 x 201,142, the host 0")

        print("2. the root kickoff published")
        publish(node, addr, nodes[0]["tx"], nodes[0]["txid"])
        r = accept(node, dist["tx"])
        assert not r["allowed"], r
        print(f"   the distribution is dead: {r.get('reject-reason')}")
        root_payouts = [q for q in payouts if q["kind"] == "2" and q["node"] == "0"]
        assert len(root_payouts) == 2
        for q in root_payouts:
            r = accept(node, q["tx"])
            assert r["allowed"], r
            assert [a for _, a, _ in q["pays"]] == [201016, 201016]
        q = root_payouts[1]
        publish(node, addr, q["tx"], q["txid"])
        check_paid(node, q["txid"], q["pays"])
        print(f"   both root outputs' tree payouts accepted; one mined: 201,016 to members 3 and 4")

        print("3. member 1's path, then its channel and spare payouts")
        # member 1's leaf transaction is the node its channel payout spends
        path = []
        chan = next(q for q in payouts if q["kind"] == "3" and q["first"] == "0")
        spare = next(q for q in payouts if q["kind"] == "4" and q["first"] == "0")
        i = int(chan["node"])
        while i > 0:
            path.append(i)
            i = int(nodes[i]["parent"])
        for i in reversed(path):
            publish(node, addr, nodes[i]["tx"], nodes[i]["txid"])
            mine = [q for q in payouts if q["node"] == str(i) and q["kind"] == "2"]
            for q in mine:
                r = accept(node, q["tx"])
                assert r["allowed"], r
        leaf_kickoff = int(nodes[int(chan["node"])]["parent"])
        kps = [q for q in payouts if q["node"] == str(leaf_kickoff)]
        assert len(kps) == 1 and kps[0]["kind"] == "2" and kps[0]["vout"] == "0", kps       # accepted in the loop above
        assert kps[0]["pays"] == [(0, 200510, chan["pays"][0][2])], kps[0]["pays"]           # member 1 alone, its script
        for q in (chan, spare):
            assert [a for _, a, _ in q["pays"]] == [100000]
            publish(node, addr, q["tx"], q["txid"])
            check_paid(node, q["txid"], q["pays"])
        print(f"   path of {len(path)} transactions mined; channel payout and spare payout mined: 100,000 + 100,000 "
              f"to member 1's payout script")
    finally:
        node.stop()
    print("PASS: design-2 payouts accepted and mined on regtest at the amounts of DESIGN-2-BUILD.md 1.4")
    return 0


if __name__ == "__main__":
    sys.exit(main())
