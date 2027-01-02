#!/usr/bin/env python3
"""host_sweep's sweeps on a real Bitcoin Core regtest node (docs/notes/signer.md
2.3; spec/exit.md 6.8; Slice 1.5 P5, INTERIM).

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Two T1 factories of 4 members whose host factory key is the signer's (slots
(7, 1) and (7, 3) of the test seed; signer/tests/sweep_regtest.c):
  A. only the root kickoff is published; every output of the root is swept
     by one signer sweep through the host-only CLTV leaf: refused by the node
     as non-final one block before E - 5, accepted and mined at it;
  B. the whole tree is published; member 1's channel (CLTV) and spare (CSV
     144) are swept together: refused while the spare's delay has not passed,
     accepted and mined once both have.
Each mined sweep pays exactly one output, the BIP 86 script of
m/86'/1'/0'/0/3 (signer/tests/vectors.txt, from tools/signer-vectors.py), of
the value swept less the fee asked; Bitcoin Core's own script interpreter
checks the leaves, the control blocks and the signatures.

It starts its own regtest bitcoind (own datadir, a free RPC port on
127.0.0.1, listen=0, no peers) and stops it. THE KEYS ARE TEST KEYS.
Exit 77 (skipped) without GZ_BITCOIN_BIN.

usage: sweep_regtest.py SIGNER_SWEEP_REGTEST WORKDIR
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

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tests", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-sweep"
INDEX = 3
RATE = 100   # sat/kvB: the owner's 0.1 sat/vB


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


def fields(line):
    """KEY VALUE pairs; a leading tag word ("sweep ...") is dropped."""
    w = line.split()
    if len(w) % 2:
        w = w[1:]
    return dict(zip(w[0::2], w[1::2]))


def vector(name):
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "vectors.txt")) as f:
        for line in f:
            w = line.split()
            if len(w) == 2 and w[0] == name:
                return w[1]
    sys.exit("no vector " + name)


def mine_to(node, addr, height):
    tip = node.rpc("getblockcount")
    if tip < height:
        mine_blocks(node.rpc, height - tip, addr)


def factory(node, tool, addr, k, end_after):
    """Fund factory k (slot key_index k); returns (txid, vout, E, nodes)."""
    p = fields(run([tool, "params", str(k)]))
    amount, script = int(p["funding"]), p["script"]
    info = node.rpc("getdescriptorinfo", f"rawtr({script[4:]})")
    fund_addr = node.rpc("deriveaddresses", info["descriptor"])[0]
    ftxid = node.rpc("sendtoaddress", fund_addr, f"{amount / 1e8:.8f}", wallet=WALLET)
    node.rpc("generatetoaddress", 1, addr)
    ftx = node.rpc("getrawtransaction", ftxid, True, node.rpc("getbestblockhash"))
    vout = next(o["n"] for o in ftx["vout"] if o["scriptPubKey"]["hex"] == script)
    E = node.rpc("getblockcount") + end_after
    nodes = [fields(l) for l in run([tool, "build", str(k), ftxid, str(vout), str(E)]).splitlines()]
    for nd in nodes:
        lvl, par = 0, int(nd["parent"])
        while par >= 0:
            lvl, par = lvl + 1, int(nodes[par]["parent"])
        nd["level"] = lvl
    print(f"  factory {k}: funding {ftxid}:{vout} of {amount} sat; E = {E}; {len(nodes)} tree transactions")
    return ftxid, vout, E, nodes


def publish(node, addr, nodes, levels):
    for lvl in range(levels):
        for nd in (n for n in nodes if n["level"] == lvl):
            node.rpc("sendrawtransaction", nd["tx"])
        node.rpc("generatetoaddress", 1, addr)
        for nd in (n for n in nodes if n["level"] == lvl):
            assert node.rpc("getrawtransaction", nd["txid"], True, node.rpc("getbestblockhash"))["confirmations"] >= 1


def check_sweep(node, addr, s, want_script, inputs_value, early_tip, ready_tip, early_reason):
    """Refused at early_tip, accepted and mined at ready_tip; the outcome on chain."""
    mine_to(node, addr, early_tip)
    r = node.rpc("testmempoolaccept", [s["tx"]])[0]
    print(f"    at tip {early_tip}: {'accepted' if r['allowed'] else 'refused (' + str(r.get('reject-reason')) + ')'}")
    if r["allowed"] or r.get("reject-reason") != early_reason:
        sys.exit(f"the sweep was not refused as {early_reason} at {early_tip}")
    mine_to(node, addr, ready_tip)
    r = node.rpc("testmempoolaccept", [s["tx"]])[0]
    print(f"    at tip {ready_tip}: {'accepted' if r['allowed'] else 'refused (' + str(r.get('reject-reason')) + ')'}")
    if not r["allowed"]:
        sys.exit("the sweep was refused when due")
    txid = node.rpc("sendrawtransaction", s["tx"])
    node.rpc("generatetoaddress", 1, addr)
    got = node.rpc("getrawtransaction", txid, True, node.rpc("getbestblockhash"))
    assert got["confirmations"] == 1 and got["version"] == 3 and got["locktime"] == int(s["locktime"])
    assert len(got["vout"]) == 1, "exactly one output"
    out = got["vout"][0]
    value = round(out["value"] * 1e8)
    assert out["scriptPubKey"]["hex"] == want_script, "the wallet's own receive script at the index"
    assert value == inputs_value - int(s["fee"]) == int(s["value"]), (value, inputs_value, s["fee"])
    assert all(len(i["txinwitness"]) == 3 and len(i["txinwitness"][0]) == 128 for i in got["vin"]), "64-byte signatures"
    print(f"    mined {txid}: {value} sat to m/86'/1'/0'/0/{INDEX}, fee {s['fee']} for {s['vsize']} vB")


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    tool, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    want = vector("sweep_dest_signet_%d" % INDEX)   # coin type 1: signet's and regtest's
    node = Node(bindir, os.path.join(work, "node"))
    try:
        node.rpc("createwallet", WALLET)
        addr = node.rpc("getnewaddress", wallet=WALLET)
        mine_blocks(node.rpc, 101, addr)

        print("A. the root's outputs, through the host-only CLTV leaf at E - 5")
        ftxid, vout, E, nodes = factory(node, tool, addr, 1, 30)
        publish(node, addr, nodes, 1)
        root = nodes[0]
        s = fields(run([tool, "sweep", "1", ftxid, str(vout), str(E), "root", str(INDEX), str(RATE)]))
        assert int(s["locktime"]) == E - 5
        dec = node.rpc("decoderawtransaction", root["tx"])
        swept = sum(round(o["value"] * 1e8) for o in dec["vout"][:-1])     # every output but the anchor
        check_sweep(node, addr, s, want, swept, E - 6, E - 5, "non-final")

        print("B. member 1's channel (CLTV) and spare (CSV 144), the whole tree published")
        ftxid, vout, E, nodes = factory(node, tool, addr, 3, 40)
        levels = max(n["level"] for n in nodes) + 1
        publish(node, addr, nodes, levels)
        s = fields(run([tool, "sweep", "3", ftxid, str(vout), str(E), "leaf", str(INDEX), str(RATE)]))
        dec = node.rpc("decoderawtransaction", s["tx"])
        leaf_txid = dec["vin"][0]["txid"]
        leaf = node.rpc("getrawtransaction", leaf_txid, True)
        swept = sum(round(o["value"] * 1e8) for o in leaf["vout"][:2])
        conf_at = node.rpc("getblockcount") - leaf["confirmations"] + 1
        lock = int(s["locktime"])
        ready = max(lock, conf_at + 144 - 1)
        assert ready > lock, "the spare's delay is the later condition"
        check_sweep(node, addr, s, want, swept, ready - 1, ready, "non-BIP68-final")
    finally:
        node.stop()
    print("PASS: both signer sweeps refused before their heights, then mined, paying the wallet's own script")
    return 0


if __name__ == "__main__":
    sys.exit(main())
