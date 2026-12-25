#!/usr/bin/env python3
"""program_chain_sources (D-chainwire-2, -3, -6): the program over its own node and an Electrum server, compared.

A made-up regtest chain (fake_chain.py: real proof of work at regtest's target, real txids and Merkle roots) is
served by a fake Bitcoin Core node (JSON-RPC, cookie authentication, the own-node source) and by the in-tree
Electrum server over the same chain (plain TCP on this machine). gazpacho-test runs with --chain-node and
--chain-electrum, two operators named, and the test engine's watches (node-log test-chain lines):

  1. sync: both sources opened and compared, the tip read through them;
  2. a funding transaction confirmed is seen through both: one CONFIRMED, at its block;
  3. the Electrum server lies about a confirmation (it serves a fork whose block confirms a transaction the node
     holds unconfirmed): the sources disagree (the worker's state and the status monitor's), and the
     confirmation is never told; when it tells the truth again the transaction is confirmed only once the node
     has it too;
  4. the Electrum server goes away: the person's own node may be believed alone for what it can stand behind
     (D-chainwire-3, fix round 1: a full node checks every block itself), so the tip and a confirmation are
     still told at once (the deadline checks go on); the monitor shows the server unreachable and the program
     "waiting";
  4b. THE LIE WHILE THE OTHER IS DOWN: the node goes away and the Electrum server, alone, serves a fork whose
     block confirms a transaction: no automatic drop (H1 of rev415a/b): neither its tip nor its confirmation is
     told, however long; the program says it is waiting on the node;
  5. a pruned node (no -txindex) asked about a transaction below its prune height answers "needs another
     source" (16): alone, the watch is pending, told so, never "not found" and never fatal; with the Electrum
     server beside it, still pending: the Electrum server alone is believed for nothing (D-chainwire-13);
  6. the cookie's contents appear in no output line;
  7. one source unreachable at the start does not stop the program (rev415a M3): it starts "waiting", tells no
     tip until one stands, and goes on once the source is back.

The same with a real bitcoind (GZ_BITCOIN_BIN) runs on CI's runners (chain_ownnode_regtest and
chain_electrum_live cover the backends there); nothing here needs one.

usage: chain_sources.py GAZPACHO_TEST WORKDIR
"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_chain as fc  # noqa: E402
from gzp_harness import Checks, Proc, area, cmd, kill_all  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
shutil.rmtree(WORK, ignore_errors=True)
LOGS = os.path.join(WORK, "logs")
os.makedirs(LOGS)
check = Checks()
procs = []

A = 0x7e57
TE_WATCH = 0x7e05
KIND_CONFIRMED, KIND_TIP = 2, 3


def spend(chain, height, tag):
    """A transaction spending block `height`'s coinbase to a script of its own."""
    cb = chain.blocks[height].txs[0]
    script = b"\x00\x20" + fc.hashlib.sha256(tag).digest()
    return fc.Tx([(cb.txid, 0)], [(49 * 100_000_000, script)])


def start(name, *sources):
    d = os.path.join(WORK, name)
    os.makedirs(d, mode=0o700, exist_ok=True)
    os.chmod(d, 0o700)
    args = [EXE, "--data-dir", d, "--role", "host", "--name", name, "--no-interface", "--test-regtest",
            "--listen", "127.0.0.1:0", "--chain-poll-ms", "200", "--test-engines", "1", "--test-commands",
            "--test-chain-monitor-ms", "300", "--bitcoind-datadir", WORK] + list(sources)
    p = Proc(name, args, LOGS, stdin=True)
    procs.append(p)
    return p


def watch(p, txid, depth=1):
    p.send(cmd(TE_WATCH, area(A), (12, bytes.fromhex(txid)[::-1]), (14, struct.pack(">I", depth))))


def saw(p, kind, conf=None, height=None, start=0, timeout=30):
    rx = r"node-log test-chain area=0x7e57 kind=%d" % kind
    rx += r" conf=%d" % conf if conf is not None else r" conf=\d+"
    rx += r" height=%d" % height if height is not None else ""
    return p.wait_for(rx, timeout=timeout, start=start) is not None


def no_trouble(p, what):
    check(p.count(r"node-error|chain-request-refused|chain-backlog-full|chain-swap-failed") == 0,
          "%s: nothing fatal" % what)


try:
    chain = fc.Chain()
    for _ in range(110):
        chain.mine()
    old = spend(chain, 1, b"old")
    chain.mine([old])                       # block 111: the old transaction
    for _ in range(9):
        chain.mine()                        # tip 120
    fund, lie, late = spend(chain, 3, b"fund"), spend(chain, 4, b"lie"), spend(chain, 5, b"late")
    chain.mempool += [fund, lie, late]
    node = fc.FakeNode(chain)
    ns = fc.NodeServer(node, WORK)
    el_node = fc.FakeNode(chain)
    el = fc.ElectrumServer(el_node)
    NODE = ["--chain-node", "localhost:%d,cookie=%s,operator=me" % (ns.port, ns.cookie)]
    ELEC = ["--chain-electrum", "127.0.0.1:%d,tls=off,operator=elx" % el.port]

    # 1. sync ------------------------------------------------------------------------------------------------
    h = start("both", *(NODE + ELEC))
    check(h.wait_for(r"chain network=regtest servers=2 tip=120 ") is not None,
          "1: both sources opened and compared, the tip read (120)")
    check(h.wait_for(r"chain-source index=0 kind=own-node address=localhost:%d" % ns.port) is not None and
          h.wait_for(r"chain-source index=1 kind=electrum address=127\.0\.0\.1:%d" % el.port) is not None,
          "1: each source named by kind and address, never by its credential")
    check(h.wait_for(r" ready incarnation=") is not None, "1: the node is up")

    # 2. a funding confirmation seen through both -------------------------------------------------------------
    mk = h.mark()
    watch(h, fund.txid)
    time.sleep(1.0)
    chain.mine([fund])                      # 121
    check(saw(h, KIND_CONFIRMED, 1, 121, start=mk), "2: the funding transaction confirmed once, in 121")
    check(node.calls.count("getrawtransaction") > 0 and any(m.startswith("blockchain.") for m in el.log),
          "2: both sources were asked")
    no_trouble(h, "2")

    # 3. the Electrum server lies about a confirmation --------------------------------------------------------
    mk = h.mark()
    watch(h, lie.txid)
    time.sleep(1.0)
    forked = chain.copy()
    chain.mine()                            # the node's 122: without it
    forked.mine([lie], tag=b"fork")         # the Electrum server's 122: with it
    el_node.chain = forked
    el.set_mode(None)                       # its open connections closed: it is asked again
    check(h.wait_for(r"chain-sources disagree|chain-sources-disagree", timeout=30, start=mk) is not None,
          "3: the sources disagree (told)")
    time.sleep(3.0)
    check(h.find(r"node-log test-chain area=0x7e57 kind=%d conf=\d+ height=122" % KIND_CONFIRMED, start=mk)[0] is None,
          "3: the lied confirmation is never told")
    mk3 = h.mark()
    el_node.chain = chain                   # the truth again
    el.set_mode(None)
    time.sleep(2.0)
    check(h.find(r"node-log test-chain area=0x7e57 kind=%d" % KIND_CONFIRMED, start=mk)[0] is None,
          "3: agreeing again, still unconfirmed (the node holds it in its mempool)")
    chain.mine([lie])                       # 123
    check(saw(h, KIND_CONFIRMED, 1, 123, start=mk3), "3: confirmed once both show it, in 123")
    no_trouble(h, "3")

    # 4. the Electrum server goes away --------------------------------------------------------------------------
    mk = h.mark()
    el.go_away()
    watch(h, late.txid)
    time.sleep(1.0)
    chain.mine([late])                      # 124
    check(saw(h, KIND_TIP, 0, 124, start=mk, timeout=40), "4: the new tip told by the node alone (its own check)")
    check(saw(h, KIND_CONFIRMED, 1, 124, start=mk, timeout=40), "4: a confirmation told by the node alone")
    check(h.wait_for(r"chain-source-state index=1 state=unreachable", timeout=10, start=mk) is not None,
          "4: the status shows the Electrum server unreachable")
    check(h.wait_for(r"chain-waiting on unreachable=\"127\.0\.0\.1:%d\"" % el.port, timeout=10, start=mk) is not None,
          "4: the program says it is waiting on the Electrum server")
    no_trouble(h, "4")
    h.stop()

    # 4b. the lie while the other is down -------------------------------------------------------------------------
    el.come_back()
    el_node.chain = chain
    hb = start("lie", *(NODE + ELEC))
    check(hb.wait_for(r" ready incarnation=") is not None, "4b: both sources again")
    tip_before = chain.tip().height
    lie2 = spend(chain, 6, b"lie2")
    chain.mempool.append(lie2)
    mk = hb.mark()
    watch(hb, lie2.txid)
    time.sleep(1.5)
    ns.go_away()                            # the node unreachable
    forked2 = chain.copy()
    for k in range(3):
        forked2.mine([lie2] if k == 0 else [], tag=b"lie2-%d" % k)   # the Electrum server's own three blocks
    el_node.chain = forked2
    el.set_mode(None)
    check(hb.wait_for(r"chain-waiting on unreachable=\"localhost:%d\"" % ns.port, timeout=20, start=mk) is not None,
          "4b: the program says it is waiting on the node")
    time.sleep(6.0)
    told_tip = hb.find(r"node-log test-chain area=0x7e57 kind=%d conf=\d+ height=(%s)" %
                       (KIND_TIP, "|".join(str(tip_before + k) for k in range(1, 4))), start=mk)[0]
    told_conf = hb.find(r"node-log test-chain area=0x7e57 kind=%d" % KIND_CONFIRMED, start=mk)[0]
    check(told_tip is None, "4b: the lone server's tip is never told (the deadline clock stays on the agreed tip)")
    check(told_conf is None, "4b: the lone server's confirmation is never told")
    check(hb.count(r"chain-one-source-accepted") == 0, "4b: nothing accepted one source by itself")
    no_trouble(hb, "4b")
    hb.stop()
    ns.come_back()
    el_node.chain = chain

    # 5. a pruned node: "needs another source" (16) -------------------------------------------------------------
    pruned = fc.FakeNode(chain, pruned_below=115, txindex=False)
    ps = fc.NodeServer(pruned, os.path.join(WORK, "both"))
    PNODE = ["--chain-node", "localhost:%d,cookie=%s,operator=me" % (ps.port, ps.cookie)]
    p1 = start("pruned", *PNODE)
    check(p1.wait_for(r" ready incarnation=") is not None, "5: the program starts on a pruned node alone")
    mk = p1.mark()
    watch(p1, old.txid)
    check(p1.wait_for(r"chain-watch-pending tx=%s result=needs-other-source" % old.txid, timeout=30, start=mk)
          is not None, "5: alone, the old transaction's watch is pending: needs another source")
    time.sleep(2.0)
    check(p1.find(r"node-log test-chain area=0x7e57 kind=%d" % KIND_CONFIRMED, start=mk)[0] is None,
          "5: alone, nothing told as confirmed (nor as not found)")
    no_trouble(p1, "5 alone")
    p1.stop()
    el.come_back()
    el_node.chain = chain
    p2 = start("pruned2", *(PNODE + ELEC))
    check(p2.wait_for(r" ready incarnation=") is not None, "5: a pruned node beside an Electrum server")
    mk = p2.mark()
    watch(p2, old.txid)
    check(p2.wait_for(r"chain-watch-pending tx=%s result=needs-other-source" % old.txid, timeout=30, start=mk)
          is not None, "5: with the Electrum server beside it, still pending: the Electrum server alone is not enough")
    time.sleep(2.0)
    check(p2.find(r"node-log test-chain area=0x7e57 kind=%d" % KIND_CONFIRMED, start=mk)[0] is None,
          "5: the Electrum server's word alone confirms nothing")
    no_trouble(p2, "5 both")
    p2.stop()

    # 7. one source unreachable at the start -----------------------------------------------------------------------
    ns.go_away()
    p3 = start("late", *(NODE + ELEC))
    check(p3.wait_for(r"chain-source-not-checked index=0 address=localhost:%d" % ns.port, timeout=30) is not None,
          "7: the node not checked at the start, named")
    check(p3.wait_for(r"chain-waiting why=") is not None and p3.wait_for(r" ready incarnation=") is not None,
          "7: the program started anyway, waiting, no tip told")
    check(p3.find(r"chain-tip height=")[0] is None, "7: no tip while one source of two is unreachable")
    mk = p3.mark()
    ns.come_back()
    chain.mine()
    check(p3.wait_for(r"chain-tip height=%d" % chain.tip().height, timeout=40, start=mk) is not None,
          "7: the node back: the agreed tip told")
    no_trouble(p3, "7")
    p3.stop()

    # 6. no secret in any line ----------------------------------------------------------------------------------
    secret = open(ns.cookie).read().split(":", 1)[1]
    psecret = open(ps.cookie).read().split(":", 1)[1]
    leaked = [p.name for p in procs if any(secret in l or psecret in l for l in p.lines)]
    check(not leaked, "6: the cookie's contents in no output line %s" % leaked)
finally:
    kill_all(procs)

sys.exit(check.result("program_chain_sources", LOGS))
