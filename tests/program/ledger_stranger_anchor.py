#!/usr/bin/env python3
"""program_ledger_stranger_anchor: two findings of signet run 3 (Slice 1.5), on regtest.

    python3 -I ledger_stranger_anchor.py WORK_DIR [BITCOIN_BIN_DIR]

1. The ledger and a stranger's anchor sweeper (F10). A funding F, a close C
   spending it (version 3, the host's output and a 240-sat pay-to-anchor), and
   a stranger's transaction S with an anchor of its own. A sweeper W, not ours,
   spends C's anchor and S's anchor together. Our own D spends C's host output
   (version 3, an anchor), and our own anchor-only child K spends D's anchor.
   tools/chain-ledger.py --follow F:0 must count every satoshi of ours and none
   of the stranger's: the set is F, C, D, K (W is not in it), money in is the
   funding coin, C's anchor counts 240 in group "anchor", printed as taken by
   W; K's 240 sat are a fee. The same set given as a list gives the same.
   (Before the fix: "money in 100240 is not the funding 100000".)
2. The driver's coin wait on signet asks /scripthash/H/utxo, as the programs'
   chain port does (D-signetrun3-6: a server that answers only that path).
   The look-alikes (tools/esplora-regtest.py) answer /scripthash/ (either
   byte order) and not /address/; the path asked must hold the script's plain
   sha256, the real servers' convention (rev272 H1). The signet backend of tools/signet-milestones.py, given them as
   its two servers, finds a coin paid to a fresh bech32m address, its script
   decoded from the address (checked against the node's own), and never asks
   /address/.

Exits 77 without bitcoind.
"""
import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from gzp_harness import Checks  # noqa: E402
import regtest_kit as rk  # noqa: E402

check = Checks()
ROOT = os.path.dirname(os.path.dirname(HERE))
LEDGER = os.path.join(ROOT, "tools", "chain-ledger.py")
DRIVER = os.path.join(ROOT, "tools", "signet-milestones.py")
SEQ = 0xFFFFFFFD
FEE = 200                      # each of our transactions' fee (well above 0.1 sat/vB)
DATA = "6a13" + b"everything's fine!!".hex()


class Rec:
    def __init__(self):
        self.lines, self.state = [], {"steps": {}, "values": {}}

    def log(self, who, what, tip=None):
        self.lines.append(what)

    def save(self):
        pass


def ledger(servers, *args):
    a = [sys.executable, "-I", LEDGER]
    for s in servers:
        a += ["--server", s.url]
    r = subprocess.run(a + list(args), capture_output=True, text=True, timeout=300)
    return r.returncode, r.stdout, r.stderr


def anchors_case(node, net, servers):
    coins = rk.Coins(net)
    coins.split(2, 100000)
    w = coins.wallet
    spk = lambda: node.script_of(node.address(w))  # noqa: E731
    change_spk, host_spk, host2_spk, stranger_spk = spk(), spk(), spk(), spk()

    # F: the funding, coin -> factory 82,811 + change.
    c_txid, c_vout, c_value, _ = coins.take()
    f_raw = coins.sign(rk.ser_tx(2, [(c_txid, c_vout, SEQ)], [(82811, spk()), (c_value - 82811 - FEE, change_spk)]))
    f = node.rpc("sendrawtransaction", f_raw)
    factory_spk = node.rpc("getrawtransaction", f, True)["vout"][0]["scriptPubKey"]["hex"]
    check(factory_spk != change_spk, "(the factory and change outputs pay different scripts)")
    net.mine(1)
    # C: the close, version 3: the host's output and a 240-sat anchor. S: a stranger's, with its own anchor.
    host_sat = 82811 - FEE - rk.ANCHOR_SAT
    c = node.rpc("sendrawtransaction", coins.sign(rk.ser_tx(3, [(f, 0, SEQ)], [(host_sat, host_spk), (rk.ANCHOR_SAT, rk.P2A)])))
    s_txid, s_vout, s_value, _ = coins.take()
    s = node.rpc("sendrawtransaction", coins.sign(rk.ser_tx(3, [(s_txid, s_vout, SEQ)],
                                                            [(s_value - FEE - rk.ANCHOR_SAT, stranger_spk),
                                                             (rk.ANCHOR_SAT, rk.P2A)])))
    net.mine(1)
    # W: the stranger's sweeper, both anchors in, an OP_RETURN out (480 sat of fee). D: ours, from C's host output.
    wtx = node.rpc("sendrawtransaction", rk.ser_tx(3, [(c, 1, SEQ), (s, 1, SEQ)], [(0, DATA)]))
    host2_sat = host_sat - FEE - rk.ANCHOR_SAT
    d = node.rpc("sendrawtransaction", coins.sign(rk.ser_tx(3, [(c, 0, SEQ)], [(host2_sat, host2_spk), (rk.ANCHOR_SAT, rk.P2A)])))
    net.mine(1)
    # K: our own anchor-only child on D's anchor.
    k = node.rpc("sendrawtransaction", rk.ser_tx(3, [(d, 1, SEQ)], [(0, "6a04677a7037")]))
    net.mine(4)
    check(all(node.confirmations(t) >= 4 for t in (f, c, s, wtx, d, k)),
          "F, C, S, the stranger's sweeper W, D and our child K confirmed")

    groups = ["--group", "change=" + change_spk, "--group", "host=" + host2_spk,
              "--expect", "change=%d" % (c_value - 82811 - FEE), "--expect", "host=%d" % host2_sat,
              "--expect", "anchor=240", "--expect", "in=%d" % c_value, "--expect", "fees=%d" % (3 * FEE + rk.ANCHOR_SAT),
              "--expect", "data=0"]
    rc, out, err = ledger(servers, "--follow", "%s:0" % f, "--funding", str(c_value), "--no-tree", "--json", *groups)
    try:
        j = json.loads(out)
    except ValueError:
        j = {}
    check(rc == 0 and [t["txid"] for t in j.get("transactions", [])] == [f, c, d, k]
          and j.get("money_in") == c_value and j.get("anchors_taken") == ["%s:1 by %s:0" % (c, wtx)]
          and j.get("groups") == {"change": c_value - 82811 - FEE, "host": host2_sat, "anchor": 240, "data": 0}
          and j.get("fees") == 3 * FEE + rk.ANCHOR_SAT,
          "--follow F:0: the set is F, C, D and our child K, never the stranger's sweeper; money in %s is the coin "
          "%d; C's anchor 240 taken by W; K's 240 a fee (exit %d %s)" % (j.get("money_in"), c_value, rc, err.strip()[-200:]))
    rc, out, err = ledger(servers, "--follow", "%s:0" % f, "--funding", str(c_value), "--no-tree", *groups)
    check(rc == 0 and ("taken by %s:0" % wtx) in out and wtx not in out.replace("taken by %s:0" % wtx, "")
          and s not in out,
          "the text: C's anchor 'taken by' the sweeper; neither the sweeper nor the stranger's S counted (exit %d)" % rc)
    rc, out, err = ledger(servers, f, c, d, k, "--funding", str(c_value), "--no-tree", "--json", *groups)
    try:
        j2 = json.loads(out)
    except ValueError:
        j2 = {}
    check(rc == 0 and j2.get("money_in") == c_value and j2.get("anchors_taken") == j.get("anchors_taken")
          and j2.get("groups") == j.get("groups"),
          "the same set given as a list: the same totals, the anchor taken by the sweeper (exit %d %s)"
          % (rc, err.strip()[-200:]))
    rc, out, err = ledger(servers, f, c, d, "--funding", str(c_value), "--no-tree", "--allow-unnamed",
                          "--unchecked-groups", "--group", "change=" + change_spk)
    check(rc == 1 and ("spent by %s" % k) in err and "not in the set" in err,
          "our own child left out of a list: still refused (exit %d %s)" % (rc, err.strip()[-160:]))


def coin_case(node, net, servers, work):
    spec = importlib.util.spec_from_file_location("signet_milestones_ledger", DRIVER)
    dm = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(dm)
    addr = node.rpc("getnewaddress", "", "bech32m", wallet="miner")
    script = dm.address_script(addr, "bcrt")
    check(script == node.script_of(addr) and script.startswith("5120"),
          "a fresh bech32m address decoded to the node's own script (%s)" % script[:12])
    txid = node.rpc("sendtoaddress", address=addr, amount="0.00100000", fee_rate=1, wallet="miner")
    net.mine(1)
    rec = Rec()
    b = dm.SignetBackend(work, rec, "", None, 1, 60, servers=tuple((s.url, s.operator) for s in servers))
    asked = []
    real = b._ask

    def ask(src, path, data=None):
        asked.append(path)
        return real(src, path, data)
    b._ask = ask
    got = []
    t = threading.Thread(target=lambda: got.append(b.wait_coin(addr, script, 100000)), daemon=True)
    t.start()
    t.join(120)
    coin = got[0] if got else None
    check(coin is not None and coin[0] == txid and coin[2] == script and coin[3] == ["alpha", "beta"] and coin[4] == 1,
          "the signet backend's coin wait over the two look-alikes: the coin found by both (%s)" % (coin,))
    plain = "/scripthash/%s/utxo" % hashlib.sha256(bytes.fromhex(script)).hexdigest()
    check(plain in asked and all(p == plain for p in asked if p.startswith("/scripthash/"))
          and not any(p.startswith("/address/") for p in asked),
          "asked /scripthash/H/utxo with H the script's plain sha256 (the look-alikes accept either order, so "
          "the path itself is checked), never /address/ (%s)" % sorted({p.split("/")[1] for p in asked}))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    work = os.path.abspath(sys.argv[1])
    bindir = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    nodes, shims, net = [], [], None
    try:
        nodes.append(rk.Node(bindir, work, "alpha", floor=0.1))
        net = rk.Net(nodes)
        shims.append(rk.Shim(nodes[0], name="alpha", host="127.0.0.1", log=os.path.join(work, "esplora-alpha.log")))
        shims.append(rk.Shim(nodes[0], name="beta", host="localhost", log=os.path.join(work, "esplora-beta.log")))
        net.mine(101)
        anchors_case(nodes[0], net, shims)
        coin_case(nodes[0], net, shims, work)
    finally:
        for s in shims:
            s.stop()
        if net is not None:
            net.stop()
        else:
            for n in nodes:
                n.stop()
    return check.result("program_ledger_stranger_anchor", work)


if __name__ == "__main__":
    sys.exit(main())
