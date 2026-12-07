#!/usr/bin/env python3
"""program_packages (docs/SLICE-1.5-PLAN.md 2.12, S12 on regtest; X-2,
THREAT-MODEL.md 2.4): packages and TRUC on our own chain servers, through
gz-chain-test (gz-chain with --test-regtest) and, for the tree step, the
host's own signed tree.

    python3 -I packages.py PATH_TO_GAZPACHO_TEST WORK_DIR GZ_CHAIN_TEST [BITCOIN_BIN_DIR]

Exits 77 (skipped) without bitcoind. Two Bitcoin Core regtest nodes, peered:
"alpha" at a relay floor of 0.1 sat/vB (Core 29.1's default) and "beta" at
1 sat/vB (the default before 29.1, still common on servers), each behind an
Esplora look-alike with the package endpoint; a third look-alike, "gamma",
over alpha with no package endpoint (404).

  1. The probe (plan step 1): alpha and beta answer 400 at the package path
     (present), gamma 404 (absent). Nothing is broadcast: both mempools stay
     empty.
  2. Alone, refused (step 2): a zero-fee version-3 parent, one test coin to
     its own script plus a 240-sat P2A, is refused by both servers for its
     fee, and is in neither mempool.
  3. As a package (step 3): the same parent with its anchor-only child is
     accepted by beta alone (1 sat/vB floor), a second pair by alpha alone;
     a third pair sent to gamma alone is not sent at all (no endpoint) and
     its coin stays unspent. The first pair sent again to both servers is
     taken by both (already there or accepted). Mined: each parent pays its
     coin back to the coin's own script less exactly the 240-sat anchor, the
     parent's fee is 0 and the child's the whole 240 sat.
  4. A real tree step (step 4): a host and three members fund a factory on
     alpha; it goes Live. The host's signed root kickoff (pre-paid at
     0.1 sat/vB) would be accepted alone by alpha and is refused alone by
     beta; sent with its anchor-only child as one package to beta, it is
     accepted, and mined. The root spends the funding output; its anchor is
     spent by the child and nothing else; no other tree transaction is on
     chain; funding = root fee + root outputs, and the anchor's 240 sat are
     the child's whole fee.
"""
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import passphrase_file, kill_all  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state  # noqa: E402

check = slice1.check
FEE_REFUSED = "min relay fee not met"
OP_RETURN_CHILD = "6a04677a7037"   # the anchor-only child's one output, as regtest_kit.truc_package's


class Chain:
    """What slice1's ChainWorld and helpers ask of `rt`, over a regtest_kit Net
    (node 0 mines) and the look-alike the programs read."""

    def __init__(self, net, shim):
        self.net, self.node, self.shim, self.url = net, net.nodes[0], shim, shim.url
        self.miner = net.miner

    def cli(self, *args):
        return self.node.cli(*args)

    def mine(self, n):
        return self.net.mine(n)

    def pay(self, address, sat):
        txid = self.node.rpc("sendtoaddress", address=address, amount="%.8f" % (sat / 1e8), fee_rate=0.1,
                             wallet="miner")
        self.mine(1)
        return txid

    def esplora(self, path):
        return self.shim.get(path)[1]


class GzChain:
    def __init__(self, exe, log):
        self.exe, self.log = exe, log

    def run(self, servers, *cmd):
        """(exit status, stdout, {url: that server's line}) of gz-chain-test --test-regtest."""
        a = [self.exe, "--test-regtest"]
        for url, op in servers:
            a += ["--server", url, "--operator", op]
        r = subprocess.run(a + list(cmd), capture_output=True, text=True, timeout=120)
        with open(self.log, "a") as f:
            f.write("$ gz-chain-test %s\n%s%s(exit %d)\n\n" % (" ".join(c[:24] for c in cmd), r.stdout, r.stderr,
                                                           r.returncode))
        per, lines = {}, r.stdout.splitlines()
        for i, l in enumerate(lines):
            m = re.match(r"  (\S+)(\s|$)", l)   # the probe prints the URL alone, other calls add [operator: X]
            if m and i + 1 < len(lines) and lines[i + 1].startswith("    "):
                per[m.group(1)] = lines[i + 1].strip()
        return r.returncode, r.stdout, per


def fee_of(node, txid):
    """Inputs minus outputs, in sat, from the node's own view (txindex)."""
    t = node.rpc("getrawtransaction", txid, True)
    ins = 0
    for v in t["vin"]:
        p = node.rpc("getrawtransaction", v["txid"], True)
        ins += round(p["vout"][v["vout"]]["value"] * 1e8)
    return ins - sum(round(o["value"] * 1e8) for o in t["vout"])


def mempools_empty(nodes):
    return all(not n.rpc("getrawmempool") for n in nodes)


def side_ok(line, ptxid, ctxid):
    """One server's package line: the package taken, each side accepted or already there."""
    return (line.startswith("accepted (HTTP 200)") and
            re.search(r"parent (accepted|already there) %s" % ptxid, line) is not None and
            re.search(r"child (accepted|already there) %s" % ctxid, line) is not None)


def truc_steps(g, net, alpha, beta, gamma, coins):
    a, b = net.nodes
    A, B, G = (alpha.url, "alpha"), (beta.url, "beta"), (gamma.url, "gamma")

    # 1. The probe: present on alpha and beta, absent on gamma; nothing broadcast.
    rc, out, per = g.run([A, B], "package", "--probe")
    check(rc == 0 and all(per.get(u, "").startswith("present: HTTP 400") for u in (alpha.url, beta.url))
          and "package endpoint: 2 of 2 server(s); nothing was broadcast" in out,
          "S12 1: alpha and beta have a package endpoint (HTTP 400 to the probe)")
    rc, out, per = g.run([G], "package", "--probe")
    check(rc == 0 and per.get(gamma.url, "").startswith("absent: HTTP 404")
          and "package endpoint: 0 of 1 server(s)" in out, "S12 1: gamma has none (HTTP 404)")
    check(mempools_empty([a, b]), "S12 1: the probe broadcast nothing (both mempools empty)")

    p1, c1, pt1, ct1 = rk.truc_package(coins)
    p2, c2, pt2, ct2 = rk.truc_package(coins)
    coin3 = coins.free[0]
    p3, c3, pt3, ct3 = rk.truc_package(coins)

    # 2. Alone: refused by both for its fee, in neither mempool.
    d = a.rpc("decoderawtransaction", p1)
    check(d["version"] == 3 and d["vout"][-1]["scriptPubKey"]["hex"] == rk.P2A
          and round(d["vout"][-1]["value"] * 1e8) == rk.ANCHOR_SAT,
          "S12 2: the parent is version 3 with a 240-sat P2A last")
    rc, out, per = g.run([A, B], "broadcast", p1)
    check(rc == 1 and all(FEE_REFUSED in per.get(u, "") for u in (alpha.url, beta.url)),
          "S12 2: the zero-fee parent alone is refused by both servers for its fee (%s)" % per.get(beta.url))
    check(not a.in_mempool(pt1) and not b.in_mempool(pt1), "S12 2: and is in neither mempool")

    # 3. As a package: beta (1 sat/vB) alone, alpha alone, gamma (no endpoint) alone, then both.
    vs = rk.vsize(a, p1) + rk.vsize(a, c1)
    rc, out, per = g.run([B], "package", p1, c1)
    check(rc == 0 and side_ok(per.get(beta.url, ""), pt1, ct1) and b.in_mempool(pt1) and b.in_mempool(ct1),
          "S12 3: beta (floor 1 sat/vB) accepts the pair as a package (%d sat over %d vB, %.2f sat/vB)"
          % (rk.ANCHOR_SAT, vs, rk.ANCHOR_SAT / vs))
    rc, out, per = g.run([A], "package", p2, c2)
    check(rc == 0 and side_ok(per.get(alpha.url, ""), pt2, ct2) and a.in_mempool(pt2) and a.in_mempool(ct2),
          "S12 3: alpha (floor 0.1 sat/vB) accepts a second pair as a package")
    rc, out, per = g.run([G], "package", p3, c3)
    check(rc == 1 and "no server here has a package endpoint; nothing was sent" in out
          and per.get(gamma.url, "").startswith("unsupported: no package endpoint (HTTP 404)"),
          "S12 3: gamma has no package endpoint: nothing sent")
    check(not a.in_mempool(pt3) and not a.in_mempool(ct3) and not b.in_mempool(pt3),
          "S12 3: the third pair is in no mempool")
    rc, out, per = g.run([A, B], "package", p1, c1)
    check(rc == 0 and side_ok(per.get(alpha.url, ""), pt1, ct1) and side_ok(per.get(beta.url, ""), pt1, ct1),
          "S12 3: the first pair sent to both servers again is taken by both (%s | %s)"
          % (per.get(alpha.url), per.get(beta.url)))
    net.mine(1)
    for p, pt, ct in ((p1, pt1, ct1), (p2, pt2, ct2)):
        pd, cd = a.rpc("getrawtransaction", pt, True), a.rpc("getrawtransaction", ct, True)
        coin_in = pd["vin"][0]
        prev = a.rpc("getrawtransaction", coin_in["txid"], True)["vout"][coin_in["vout"]]
        value, spk = round(prev["value"] * 1e8), prev["scriptPubKey"]["hex"]
        check(a.confirmations(pt) == 1 and a.confirmations(ct) == 1 and b.confirmations(pt) == 1,
              "S12 3: parent %s.. and child mined, on both nodes" % pt[:8])
        check(len(pd["vout"]) == 2 and pd["vout"][0]["scriptPubKey"]["hex"] == spk
              and round(pd["vout"][0]["value"] * 1e8) == value - rk.ANCHOR_SAT
              and fee_of(a, pt) == 0 and fee_of(a, ct) == rk.ANCHOR_SAT
              and len(cd["vin"]) == 1 and cd["vin"][0]["txid"] == pt and cd["vin"][0]["vout"] == 1
              and len(cd["vout"]) == 1 and cd["vout"][0]["scriptPubKey"]["hex"] == OP_RETURN_CHILD,
              "S12 3: the coin (%d sat) back to its own script less 240 sat; parent fee 0, "
              "the child spends only the anchor and pays all 240 as fee" % value)
    check(a.rpc("gettxout", coin3[0], coin3[1]) is not None and not a.in_mempool(pt3),
          "S12 3: the coin of the pair gamma could not send is unspent")


def sweep_tool(w, height):
    """The host's --test-sweep on a copy of its folder: (exit, round line, {node: tree line})."""
    dst = os.path.join(w.work, "host-copy")
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(os.path.join(w.work, "host"), dst, symlinks=True)
    a = w.args("host", "host")
    a[a.index("--data-dir") + 1] = dst
    a += ["--test-sweep", str(height), "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    kv = lambda l: dict(x.split("=", 1) for x in l.split()[1:] if "=" in x)
    lines = r.stdout.splitlines()
    rnd = [kv(l) for l in lines if l.startswith("sweep-round")]
    tree = {int(x["node"]): x for x in (kv(l) for l in lines if l.startswith("sweep-tree"))}
    return r.returncode, rnd[0] if len(rnd) == 1 else None, tree


def tree_step(g, exe, work, net, alpha, beta):
    a, b = net.nodes
    A, B = (alpha.url, "alpha"), (beta.url, "beta")
    rt = Chain(net, alpha)
    w = slice1.ChainWorld(exe, work, "packages", rt)
    tick = ("--test-sign-tick-ms", "100")
    try:
        addr = w.host_address()
        if not check(addr is not None, "S12 4: the host's first receive address"):
            return
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*tick)
        if not check(started(h) and w.hkey is not None, "S12 4: the host starts"):
            return
        check(h.wait_for(r"wallet-coins count=1 ", timeout=60) is not None, "S12 4: its wallet port finds its coin")
        t = slice1.Terms(w.hkey, 900, lifetime=144)
        w.open(h, t)
        ms = [w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")]
        check(all(started(m) for m in ms), "S12 4: three members start")
        for m in ms:
            w.join(m, t)
        check(state(h, t, "host", slice1.FUNDING, timeout=300), "S12 4: the round is signed: Funding")
        check(slice1.bury(rt, [h] + ms, t), "S12 4: the factory goes Live on the host and every member")
        w.clean("S12 4, before the step")
        w.stop()

        rc, rnd, tree = sweep_tool(w, a.tip())
        root = tree.get(0)
        if not check(rc == 0 and rnd is not None and root is not None, "S12 4: the host's signed root kickoff"):
            return
        raw, rtxid, rvs = root["tx"], root["txid"], int(root["vsize"])
        d = a.rpc("decoderawtransaction", raw)
        fund_txid, fund_vout = rnd["funding"].split(":")
        anchor = len(d["vout"]) - 1
        check(d["version"] == 3 and d["vout"][anchor]["scriptPubKey"]["hex"] == rk.P2A
              and round(d["vout"][anchor]["value"] * 1e8) == rk.ANCHOR_SAT
              and len(d["vin"]) == 1 and d["vin"][0]["txid"] == fund_txid and d["vin"][0]["vout"] == int(fund_vout),
              "S12 4: the root kickoff is version 3, spends the funding output, its 240-sat P2A last")
        child = rk.ser_tx(3, [(rtxid, anchor, 0xFFFFFFFD)], [(0, OP_RETURN_CHILD)])
        ctxid = a.rpc("decoderawtransaction", child)["txid"]
        outs = sum(round(o["value"] * 1e8) for o in d["vout"])
        root_fee = int(rnd["amount"]) - outs
        ok_a, why_a = a.accept(raw)
        ok_b, why_b = b.accept(raw)
        check(ok_a and not ok_b and FEE_REFUSED in why_b,
              "S12 4: alone, alpha (0.1 sat/vB) would accept it and beta (1 sat/vB) refuses it (%s)" % why_b)
        rc, out, per = g.run([B], "broadcast", raw)
        check(rc == 1 and FEE_REFUSED in per.get(beta.url, ""), "S12 4: sent alone to beta, refused for its fee")
        check(not a.in_mempool(rtxid) and not b.in_mempool(rtxid), "S12 4: the root kickoff is in no mempool")
        vs = rvs + rk.vsize(a, child)
        rate = (root_fee + rk.ANCHOR_SAT) / vs
        rc, out, per = g.run([B], "package", raw, child)
        check(rc == 0 and side_ok(per.get(beta.url, ""), rtxid, ctxid) and b.in_mempool(rtxid),
              "S12 4: sent with its anchor-only child as one package, beta accepts it (%d sat over %d vB, "
              "%.2f sat/vB)" % (root_fee + rk.ANCHOR_SAT, vs, rate))
        rc, out, per = g.run([A, B], "package", raw, child)
        check(rc == 0 and all(side_ok(per.get(u, ""), rtxid, ctxid) for u in (alpha.url, beta.url)),
              "S12 4: sent to both servers, both have it")
        net.mine(1)
        check(a.confirmations(rtxid) == 1 and a.confirmations(ctxid) == 1, "S12 4: the root kickoff and child mined")
        sp = alpha.get_json("/tx/%s/outspend/%d" % (rtxid, anchor))
        check(sp.get("spent") and sp.get("txid") == ctxid, "S12 4: the root's anchor is spent by the child")
        others = [n for n, x in tree.items() if n != 0 and a.confirmations(x["txid"]) is not None]
        check(not others, "S12 4: no other tree transaction is on chain or in a mempool")
        kept = all(a.rpc("gettxout", rtxid, i) is not None for i in range(anchor))
        check(kept, "S12 4: every root output but the anchor is unspent")
        check(fee_of(a, rtxid) == root_fee and int(rnd["amount"]) == root_fee + outs
              and root_fee >= rvs * 0.1 and root_fee < rvs * 0.2 + 2 and fee_of(a, ctxid) == rk.ANCHOR_SAT,
              "S12 4: funding %s = root fee %d (0.1 sat/vB of %d vB) + outputs %d; the child's fee is the anchor's 240"
              % (rnd["amount"], root_fee, rvs, outs))
    finally:
        w.stop()
        kill_all(w.procs)


def main():
    exe, work, gzc = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
    bindir = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    nodes, shims, net = [], [], None
    try:
        nodes.append(rk.Node(bindir, work, "alpha", floor=0.1))
        nodes.append(rk.Node(bindir, work, "beta", floor=1))
        net = rk.Net(nodes)
        alpha = rk.Shim(nodes[0], name="alpha", host="127.0.0.1", log=os.path.join(work, "esplora-alpha.log"))
        shims.append(alpha)
        beta = rk.Shim(nodes[1], name="beta", host="localhost", log=os.path.join(work, "esplora-beta.log"))
        shims.append(beta)
        gamma = rk.Shim(nodes[0], name="gamma", host="127.0.0.1", package=False,
                        log=os.path.join(work, "esplora-gamma.log"))
        shims.append(gamma)
        check(nodes[0].floor() == 0.1 and nodes[1].floor() == 1, "the floors: alpha 0.1 sat/vB, beta 1 sat/vB")
        net.mine(101)
        coins = rk.Coins(net)
        coins.split(3, 100000)
        g = GzChain(gzc, os.path.join(work, "gz-chain.log"))
        truc_steps(g, net, alpha, beta, gamma, coins)
        tree_step(g, exe, work, net, alpha, beta)
    finally:
        for s in shims:
            s.stop()
        if net is not None:
            net.stop()
        else:
            for n in nodes:
                n.stop()
    return check.result("program_packages", work)


if __name__ == "__main__":
    sys.exit(main())
