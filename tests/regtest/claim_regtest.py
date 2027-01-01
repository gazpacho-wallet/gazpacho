#!/usr/bin/env python3
"""CS-13 on a real Bitcoin Core regtest node: the member's claim ladder on
the host's commitment (CLAIM-SAFETY.md 5.1 and 9.7 item 3; spec/channel.md
5.5, piece CE-4), at Bitcoin Core's default relay settings.

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers. THE KEYS ARE TEST KEYS.

The ladder is the Python reference's (tools/channel_ref.py, claim_ladder),
which vector V-CH-15 ties byte for byte to the C builder
(core/channel/chan_rungs.c, tests/channel/test_channel_rungs.c). The payment
output is the host commitment's own (case h2 of tools/channel-vectors.py: a
payment of 50,000 sat the host offered, its output 50,330 to the commitment's
taproot key), funded on chain by the test wallet so that its confirmation
stands for the commitment's: BIP 68 counts from the block that confirms the
spent output, whichever transaction made it. Each rung is re-pointed at that
outpoint and signed by the member's HTLC key at the host's per-commitment
point. Asserted:
  - every rung is version 3 (TRUC), 152 vB, and pays the member's payout
    script the output's value less its fee; the top pays p - 330;
  - CS-13, a tower skipping rungs: right after the output confirms, every
    rung above the first is refused non-BIP68-final; rung j is refused at
    every tip before confirmation + 2j and accepted at confirmation + 2j
    (nSequence 1 + 2j: valid in block confirmation + 1 + 2j);
  - each rung, sent when it matures, replaces the one below in the mempool
    (BIP 125 rule 4 at the default incremental relay fee), up to rung 5;
  - the mined rung pays the payout script exactly the output's value less
    its fee;
  - the host's HTLC-timeout of the payment (nSequence D = 144, both
    signatures, past its lock time) is then refused: its input is spent.
The test passes only if all hold.

It starts its own regtest bitcoind (own datadir, a free RPC port on
the local host, listen=0, no peers, no relay options: Bitcoin Core's defaults),
runs, and stops it.

usage: claim_regtest.py WORKDIR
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

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
import channel_ref as R  # noqa: E402
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "program"))
from mine_blocks import mine_blocks  # noqa: E402

WALLET = "gz-claim"
P = 50000          # the payment, h2's first
D = R.CLAIM_DELAY_DEFAULT
RUNGS_SENT = 6     # rungs 0 to 5 sent in turn, each replacing the one below


def free_port():
    s = socket.socket()
    s.bind(("localhost", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Node:
    def __init__(self, bindir, datadir):
        self.datadir, self.port = datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", f"-rpcport={self.port}", "-fallbackfee=0.0001", "-printtoconsole=0", "-txindex=1"],
                       check=True)
        self.cookie = os.path.join(datadir, "regtest", ".cookie")
        for _ in range(100):
            if os.path.exists(self.cookie):
                break
            time.sleep(0.1)

    def rpc(self, method, *params, wallet=None):
        with open(self.cookie) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = http.client.HTTPConnection("localhost", self.port, timeout=120)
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


FAILS = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        FAILS.append(what)


def sk(label):
    return int.from_bytes(R.sha256(b"gazpacho/ch-test/" + label.encode()), "big") % R.N


def load_vectors_module():
    import importlib.util
    path = os.path.join(os.path.dirname(R.__file__), "channel-vectors.py")
    spec = importlib.util.spec_from_file_location("channel_vectors", path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def scenario(node):
    V = load_vectors_module()
    hs = [V.htlc(P, 1, True), V.htlc(30000, 2, False)]
    c = V.channel(400000, hs)
    cm = R.build_commitment(c, "host")
    payout = V.CLAIM_PAYOUT
    rungs = R.claim_ladder(c, cm, 0, payout)
    vout_c = rungs[0]["vout"]
    value, script = cm["tx"]["outs"][vout_c]
    check(value == P + R.HTLC_ANCHOR, "the payment output holds p + 330 = %d" % value)
    yk = R.derive_priv(sk("member-htlc"), c["pcp_host"])
    xk = R.derive_priv(sk("host-htlc"), c["pcp_host"])
    pre = hs[0]["preimage"]

    addr = node.rpc("getnewaddress", wallet=WALLET)
    mine_blocks(node.rpc, 101, addr)
    # past the host timeout's lock time (cltv 501), so only BIP 68 and spent inputs decide below
    mine_blocks(node.rpc, 420, addr)
    # the payment output, funded by the wallet: the stand-in for the host's commitment
    target = node.rpc("decodescript", script.hex())["address"]
    raw = node.rpc("createrawtransaction", [], [{target: value / 1e8}])
    raw = node.rpc("fundrawtransaction", raw, {"changePosition": 1, "fee_rate": 2}, wallet=WALLET)["hex"]
    signed = node.rpc("signrawtransactionwithwallet", raw, wallet=WALLET)
    check(signed["complete"], "the funding transaction signs")
    ftxid = node.rpc("sendrawtransaction", signed["hex"])
    node.rpc("generatetoaddress", 1, addr)
    conf = node.rpc("getblockcount")
    fout = node.rpc("getrawtransaction", ftxid, True)["vout"][0]
    check(bytes.fromhex(fout["scriptPubKey"]["hex"]) == script and round(fout["value"] * 1e8) == value,
          "the funded output is the commitment's payment output, %d sat, confirmed at %d" % (value, conf))
    net = node.rpc("getnetworkinfo")
    check(round(net["relayfee"] * 1e8) == 100 and round(net["incrementalfee"] * 1e8) == 100,
          "Bitcoin Core's defaults: min relay fee and incremental relay fee 100 sat/kvB (%s, %s)"
          % (net["relayfee"], net["incrementalfee"]))

    fin = bytes.fromhex(ftxid)[::-1]
    spent = [(value, script)]
    leaf_hash = R.tapleaf(rungs[0]["leaf"])
    txs = []
    for j, r in enumerate(rungs):
        tx = {"version": 3, "ins": [(fin, 0, r["lock"], [])], "outs": r["tx"]["outs"], "locktime": 0}
        sh = R.sighash(tx, spent, 0, 0x00, leaf_hash)
        sig = R.schnorr_sign(sh, yk, bytes(32))
        tx["ins"] = [(fin, 0, r["lock"], [sig, pre, r["leaf"], r["ctrl"]])]
        txs.append((tx, R.tx_ser(tx, True).hex(), R.txid(tx)[::-1].hex()))
        assert R.vsize(tx) == r["vsize"]
    n = len(rungs)
    check(n == 21 and all(r["vsize"] == 152 for r in rungs) and rungs[-1]["fee"] == P - 330,
          "the ladder: %d rungs of 152 vB, the top's fee p - 330 = %d" % (n, rungs[-1]["fee"]))
    check(all(t[0]["version"] == 3 and t[0]["outs"] == [(value - r["fee"], payout)] for t, r in zip(txs, rungs)),
          "every rung is version 3 (TRUC) and pays the payout script the output's value less its fee")

    # CS-13: right after confirmation, every rung but rung 0 refused
    tip = node.rpc("getblockcount")
    res = [node.rpc("testmempoolaccept", [t[1]])[0] for t in txs[1:]]   # one at a time: they conflict
    check(tip == conf and all(not x["allowed"] and x.get("reject-reason") == "non-BIP68-final" for x in res),
          "CS-13: at the confirming tip %d every rung above the first is refused non-BIP68-final" % tip)
    # rung j: refused at every tip before conf + 2j, accepted at conf + 2j; each replaces the one below
    in_pool = None
    for j in range(RUNGS_SENT):
        tx, hx, tid = txs[j]
        want = conf + 2 * j
        while node.rpc("getblockcount") < want:
            a = node.rpc("testmempoolaccept", [hx])[0]
            check(not a["allowed"] and a.get("reject-reason") == "non-BIP68-final",
                  "rung %d refused non-BIP68-final at tip %d" % (j, node.rpc("getblockcount")))
            node.rpc("generateblock", addr, [])   # an empty block: the rung in the pool stays there
        try:
            node.rpc("sendrawtransaction", hx)
            sent = True
        except RuntimeError as e:
            sent = False
            print("     " + str(e))
        pool = node.rpc("getrawmempool")
        check(sent and tid in pool and (in_pool is None or in_pool not in pool),
              "rung %d (lock %d, fee %d) accepted at tip %d%s" % (
                  j, rungs[j]["lock"], rungs[j]["fee"], node.rpc("getblockcount"),
                  "" if in_pool is None else ", replacing rung %d" % (j - 1)))
        in_pool = tid
    # mine it: the payout receives exactly the output's value less the rung's fee
    node.rpc("generatetoaddress", 1, addr)
    got = node.rpc("getrawtransaction", in_pool, True)
    j = RUNGS_SENT - 1
    check(got.get("confirmations", 0) == 1 and round(got["vout"][0]["value"] * 1e8) == value - rungs[j]["fee"] and
          bytes.fromhex(got["vout"][0]["scriptPubKey"]["hex"]) == payout,
          "rung %d confirmed: the payout script receives %d (= %d - %d)" % (
              j, value - rungs[j]["fee"], value, rungs[j]["fee"]))
    # the host's timeout: past its lock time, past D, input spent
    mine_blocks(node.rpc, D, addr)
    ht = [h for h in R.build_htlc_txs(c, "host", cm) if h["htlc"] == 0][0]
    tx = dict(ht["tx"])
    tx["ins"] = [(fin, 0, ht["tx"]["ins"][0][2], [])]
    sh = R.sighash(tx, spent, 0, 0x01, R.tapleaf(ht["leaf"]))
    other = R.tapleaf(ht["other"])
    _, par = R.taproot(cm["keys"]["rev"][1:], R.tapbranch(R.tapleaf(ht["leaf"]), other))
    ctrl = bytes([0xc0 | par]) + cm["keys"]["rev"][1:] + other
    tx["ins"] = [(fin, 0, ht["tx"]["ins"][0][2], [R.schnorr_sign(sh, yk, bytes(32)) + b"\x01",
                                                   R.schnorr_sign(sh, xk, bytes(32)) + b"\x01", ht["leaf"], ctrl])]
    check(ht["tx"]["ins"][0][2] == D and ht["tx"]["locktime"] < node.rpc("getblockcount"),
          "the host's HTLC-timeout: nSequence D = %d, lock time %d passed" % (D, ht["tx"]["locktime"]))
    a = node.rpc("testmempoolaccept", [R.tx_ser(tx, True).hex()])[0]
    check(not a["allowed"] and a.get("reject-reason") in ("missing-inputs", "bad-txns-inputs-missingorspent"),
          "the host's HTLC-timeout is refused: its input is spent by the member's claim (%s)"
          % a.get("reject-reason"))


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    work = sys.argv[1]
    if os.path.exists(work):
        shutil.rmtree(work)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        node.rpc("createwallet", WALLET)
        scenario(node)
    finally:
        node.stop()
    if FAILS:
        print("FAIL: %d check(s)" % len(FAILS))
        return 1
    print("PASS: CS-13, the claim ladder on regtest: no rung before its lock, each a replacement of the one "
          "below at default relay, the payout paid, the host's timeout too late")
    return 0


if __name__ == "__main__":
    sys.exit(main())
