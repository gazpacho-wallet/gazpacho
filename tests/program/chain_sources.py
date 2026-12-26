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
     tip until one stands, and goes on once the source is back;
  8. VERIFIED SPENDS FROM ONE SOURCE (fix round 3, D-chainwire-17, -18): two Electrum servers, one away; a spend of
     a watched P2TR output signed by its key (as a revoked commitment spends a channel's funding) appears on the
     live one: its signature is verified and it is told at once as one source's spend (`chain-spend-one-source`),
     which only the channel part's breach answer takes (the test engines are told no spend); the reviewers'
     probe, a spend with 64 random bytes as its signature, is told to nobody; no tip and no depth from the lone
     server; both back, the spend and its depth told as ever;
  9. THE FLIP (fix round 2, High A), through the API: the person accepts server B alone while A is away; B goes
     away as A returns: A alone is not believed, the acceptance ends, the status waits on B.
  10. THE OWN NODE COMES BACK WITHOUT ITS INDEX (fix round 4, rev415g/h finding 1): the person's node, with
     -txindex, is the only source. It is started again without the index inside one poll gap (no request fails),
     and a watched output is then spent in a block the wallet never saw in the mempool (a revoked commitment
     confirmed while nobody looked). The spend is told, confirmed, to the engines (the penalty duty); and where
     the node can no longer answer at all (it came back pruned as well), the watch is told pending "needs another
     source": never a silent, final "not spent".

A program built without libcurl opens no chain source: the case says so and skips (exit 77).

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
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import channel_ref as cr  # noqa: E402
from gzp_harness import Checks, Proc, area, cmd, kill_all  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
shutil.rmtree(WORK, ignore_errors=True)
LOGS = os.path.join(WORK, "logs")
os.makedirs(LOGS)
check = Checks()
procs = []

A = 0x7e57
TE_WATCH = 0x7e05
TE_WATCH_OUTPOINT = 0x7e0c
KIND_CONFIRMED, KIND_TIP, KIND_SPENT = 2, 3, 5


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


API_PASS = "a long enough passphrase, test only"
procs_api = []


class ApiProg:
    """gazpacho-test with its interface on, set up through the API (as api_chain.py does), for case 9."""

    def __init__(self, name, sources):
        import socket
        import subprocess
        import threading

        def free_port():
            k = socket.socket()
            k.bind(("127.0.0.1", 0))
            port = k.getsockname()[1]
            k.close()
            return port
        self.data = os.path.join(WORK, name)
        os.makedirs(self.data, mode=0o700, exist_ok=True)
        self.port = free_port()
        args = [EXE, "--data-dir", self.data, "--role", "host", "--name", name, "--test-regtest",
                "--listen", "127.0.0.1:%d" % free_port(), "--interface-port", str(self.port),
                "--chain-poll-ms", "200", "--test-chain-monitor-ms", "300", "--bitcoind-datadir", WORK] + sources
        env = dict(os.environ, XDG_RUNTIME_DIR=WORK)
        env.pop("GZP_TEST_PASSPHRASE_FILE", None)
        self.p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, text=True)
        self.lines, self.session = [], None
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        with open(os.path.join(LOGS, "api-flip.log"), "a") as log:
            for line in self.p.stdout:
                self.lines.append(line.rstrip("\n"))
                log.write(line)

    def wait_line(self, pattern, timeout=20):
        import re
        end, rx = time.time() + timeout, re.compile(pattern)
        while time.time() < end:
            if any(rx.search(line) for line in list(self.lines)):
                return True
            time.sleep(0.05)
        return False

    def call(self, method, path, body=None):
        import http.client
        import json
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=180)
        h = {"Host": "127.0.0.1:%d" % self.port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
             "Sec-Fetch-Dest": "empty"}
        if method != "GET":
            h["Origin"] = "http://127.0.0.1:%d" % self.port
        if self.session:
            h["X-Gazpacho-Session"] = self.session
        data = None
        if body is not None:
            data = json.dumps(body)
            h["Content-Type"] = "application/json"
        c.request(method, "/api/v1" + path, data, h)
        r = c.getresponse()
        raw = r.read().decode("utf-8", "replace")
        c.close()
        try:
            return r.status, json.loads(raw) if raw else None
        except ValueError:
            return r.status, None

    def set_up(self):
        import re
        if not self.wait_line(r"interface listening", timeout=60):
            return False
        page = open(os.path.join(self.data, "first-run.html")).read()
        tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
        st, x = self.call("POST", "/session/start", {"start_token": tok})
        self.session = x["session"] if st == 200 and x else None
        st, _ = self.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": API_PASS,
                                                     "confirm_passphrase": API_PASS})
        if st != 200:
            return False
        st, f = self.call("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        return st == 200 and f and f.get("state") == "ready"

    def conn_until(self, cond, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            st, x = self.call("GET", "/settings/connections")
            if st == 200 and x and cond(x["chain"]):
                return x
            time.sleep(0.3)
        return None

    def paced(self, method, path, body):
        for _ in range(6):
            st, x = self.call(method, path, body)
            if st == 429:
                time.sleep(((x or {}).get("params") or {}).get("retry_after_s", 1) + 0.05)
                continue
            return st, x
        return st, x

    def stop(self):
        import signal
        import subprocess
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
            try:
                self.p.wait(15)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()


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
    # A program built without libcurl opens no chain source of any kind: it refuses them at its start, in these
    # words, with its usage exit code. Nothing below can be asked of it: the case skips (77; the hostile suite's
    # manifest registers this case in every build). Only that refusal skips: any other early exit fails below.
    for _ in range(100):
        if h.p.poll() is not None or h.find(r"chain network=")[0] is not None:
            break
        time.sleep(0.1)
    if h.p.poll() == 2 and h.wait_for(r"^gazpacho: built without libcurl: only --no-chain is available$",
                                      timeout=5) is not None:
        print("SKIP: this program was built without libcurl: it opens no chain source")
        sys.exit(77)                        # the finally below stops what was started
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

    # 8. VERIFIED SPENDS FROM ONE SOURCE (fix round 3, D-chainwire-17, -18) ------------------------------------
    # Two Electrum servers (no own node: neither may be believed alone for anything), one goes away. Two watched
    # P2TR outputs, each to a key of the test's. On the live server: a spend of the first signed by its key (BIP 340
    # over BIP 341's default hash: what a revoked commitment is to a channel's funding), and a spend of the second
    # whose "signature" is 64 random bytes (the reviewers' probe). The signed one is verified and told at once as
    # one source's spend; it is GZ_CHAIN_SPEND_ONE_SOURCE, never an OUTPOINT_SPENT, so the test engines (not the
    # channel part) are told nothing. The probe is told to nobody. Nothing else (tip, depth) from the lone server.
    sk1, sk2 = 0x1d2c3b4a59687 * 7919, 0x51ab4c3d2e1f * 104729
    tr1, tr2 = b"\x51\x20" + cr.xonly(cr.pub(sk1)), b"\x51\x20" + cr.xonly(cr.pub(sk2))
    cb7, cb8 = chain.blocks[7].txs[0], chain.blocks[8].txs[0]
    chan, other = fc.Tx([(cb7.txid, 0)], [(49 * 100_000_000, tr1)]), fc.Tx([(cb8.txid, 0)], [(49 * 100_000_000, tr2)])
    chain.mine([chan, other])
    elA, elB = fc.ElectrumServer(fc.FakeNode(chain)), fc.ElectrumServer(fc.FakeNode(chain))
    TWO_EL = ["--chain-electrum", "127.0.0.1:%d,tls=off,operator=ela" % elA.port,
              "--chain-electrum", "localhost:%d,tls=off,operator=elb" % elB.port]
    h8 = start("lone", *TWO_EL)
    check(h8.wait_for(r" ready incarnation=") is not None, "8: two Electrum servers, compared")
    mk = h8.mark()
    for t in (chan, other):
        h8.send(cmd(TE_WATCH_OUTPOINT, area(A), (12, bytes.fromhex(t.txid)[::-1]), (14, struct.pack(">I", 0)),
                    (16, struct.pack(">I", 1))))
    time.sleep(1.5)
    elB.go_away()
    check(h8.wait_for(r"chain-waiting on unreachable=\"localhost:%d\"" % elB.port, timeout=20, start=mk)
          is not None, "8: waiting on the server that went away")
    tip8 = chain.tip().height
    mk = h8.mark()
    pay = [(48 * 100_000_000, b"\x00\x14" + bytes(20))]

    def keypath_spend(prev, prev_script, sk, junk=False):
        t = {"version": 2, "ins": [(bytes.fromhex(prev.txid)[::-1], 0, 0xfffffffd, [])], "outs": pay, "locktime": 0}
        sig = os.urandom(64) if junk else cr.schnorr_sign(cr.sighash(t, [(49 * 100_000_000, prev_script)], 0, 0), sk,
                                                           bytes(32))
        return fc.Tx([(prev.txid, 0)], pay, witness=[[sig]])

    breach = keypath_spend(chan, tr1, sk1)
    probe = keypath_spend(other, tr2, sk2, junk=True)
    chain.mempool += [breach, probe]
    check(h8.wait_for(r"chain-spend-one-source outpoint=%s:0 by=%s vin=0 verified=1" % (chan.txid, breach.txid),
                      timeout=40, start=mk) is not None,
          "8: the signed spend seen by the live server alone is verified and told at once (one source)")
    time.sleep(4.0)
    check(h8.find(r"chain-spend-one-source outpoint=%s:0" % other.txid, start=mk)[0] is None and
          h8.find(r"chain-spent outpoint=%s:0" % other.txid, start=mk)[0] is None,
          "8: the probe (64 random bytes as its signature) is told to nobody")
    check(h8.find(r"chain-spent outpoint=%s:0" % chan.txid, start=mk)[0] is None and
          not saw(h8, KIND_SPENT, 0, start=mk, timeout=1),
          "8: ... and the verified one is no OUTPOINT_SPENT: the test engines are told no spend")
    chain.mine([breach])
    time.sleep(4.0)
    check(h8.find(r"chain-tip height=%d" % (tip8 + 1), start=mk)[0] is None and
          h8.find(r"chain-spent outpoint=%s:0 by=%s vin=0 conf=1" % (chan.txid, breach.txid), start=mk)[0] is None,
          "8: the lone server's block and the spend's depth are not believed")
    mk = h8.mark()
    elB.come_back()
    check(h8.wait_for(r"chain-spent outpoint=%s:0 by=%s vin=0 conf=1" % (chan.txid, breach.txid), timeout=40,
                      start=mk) is not None and saw(h8, KIND_SPENT, 1, start=mk, timeout=10),
          "8: both back: the spend and its depth told as ever")
    no_trouble(h8, "8")
    h8.stop()
    chain.mempool = [t for t in chain.mempool if t.txid != probe.txid]

    # 9. THE FLIP (fix round 2, High A), through the API ----------------------------------------------------------
    ap = ApiProg("flip", TWO_EL)
    procs_api.append(ap)
    check(ap.set_up(), "9: the program set up through its API")
    a_addr, b_addr = "127.0.0.1:%d" % elA.port, "localhost:%d" % elB.port
    check(ap.conn_until(lambda c: len(c["servers"]) == 2 and all(x["state"] == "ok" for x in c["servers"])) is not None,
          "9: both servers answering")
    elA.go_away()
    check(ap.conn_until(lambda c: (c.get("waiting") or {}).get("unreachable") == a_addr) is not None,
          "9: waiting on A")
    st, b = ap.paced("POST", "/settings/connections/chain/accept-one-source",
                     {"confirm": "accept_one_source", "confirm_unreachable": a_addr, "passphrase": API_PASS})
    w = ((b or {}).get("chain") or {}).get("waiting") or {}
    check(st == 200 and w.get("accepted") is True and w.get("accepted_source") == b_addr and
          w.get("accepted_absent") == a_addr, "9: B accepted alone, A named as the absent partner %s" % str((st, w))[:300])
    # the flip: B away, A back; A then shows a block of its own (served alone)
    mk = len(ap.lines)
    elB.go_away()
    elA.come_back()
    chain.mine()
    time.sleep(10)
    check(not any(("chain-tip height=%d" % chain.tip().height) in line for line in ap.lines[mk:]),
          "9: A alone is not believed (the acceptance named B): its block is not told")
    b = ap.conn_until(lambda c: (c.get("waiting") or {}).get("unreachable") == b_addr and
                      not (c.get("waiting") or {}).get("accepted"), timeout=25)
    w = ((b or {}).get("chain") or {}).get("waiting") or {}
    check(w.get("on") is True and w.get("accepted") is False and w.get("accepted_source") is None and
          w.get("last_ended") in ("another_source_alone", "accepted_source_unreachable", "back"),
          "9: the acceptance ended (named why); waiting on B, nothing accepted %s" % str(w)[:300])
    elB.come_back()
    check(ap.wait_line(r"chain-tip height=%d" % chain.tip().height, timeout=40), "9: both back: the block told")
    ap.stop()

    # 10. THE OWN NODE COMES BACK WITHOUT ITS INDEX (fix round 4) --------------------------------------------------
    # Bitcoin Core answers getrawtransaction with -5 both for "no such transaction" and for "confirmed, but I have
    # no -txindex": a backend that remembered the index from its connection read the second as "nowhere" and
    # answered "not spent" for good.
    held, held2 = spend(chain, 9, b"r4-held"), spend(chain, 10, b"r4-held2")
    chain.mine([held, held2])
    inode = fc.FakeNode(chain, txindex=True)
    os.makedirs(os.path.join(WORK, "lostindex"), mode=0o700, exist_ok=True)
    ins = fc.NodeServer(inode, os.path.join(WORK, "lostindex"))
    h10 = start("lostindex", "--chain-node", "localhost:%d,cookie=%s,operator=me" % (ins.port, ins.cookie))
    check(h10.wait_for(r" ready incarnation=") is not None, "10: the program on its own node (with -txindex) alone")
    mk = h10.mark()

    def watch_out(t):
        h10.send(cmd(TE_WATCH_OUTPOINT, area(A), (12, bytes.fromhex(t.txid)[::-1]), (14, struct.pack(">I", 0)),
                     (16, struct.pack(">I", 1))))

    watch_out(held)
    time.sleep(2.0)                         # polled, unspent, through the index
    check(inode.calls.count("getindexinfo") > 0 and h10.find(r"chain-spent outpoint=", start=mk)[0] is None,
          "10: the output watched and unspent")
    inode.txindex = False                   # the node started again without -txindex, between two polls
    taker = fc.Tx([(held.txid, 0)], [(48 * 100_000_000, b"\x00\x14" + bytes(20))])
    chain.mine([taker])                     # ... and the spend is in a block, never seen in the mempool
    check(h10.wait_for(r"chain-spent outpoint=%s:0 by=%s vin=0 conf=1" % (held.txid, taker.txid), timeout=40,
                       start=mk) is not None and saw(h10, KIND_SPENT, 1, start=mk, timeout=10),
          "10: the spend confirmed after the node lost its index is told to the engines (the penalty duty)")
    # the node comes back pruned as well, and a second output, spent meanwhile, is watched only now: the node can
    # no longer say where it was made, so not whether it is spent (the index it had at connection would have
    # said "no such transaction": the old, wrong "not spent")
    mk = h10.mark()
    taker2 = fc.Tx([(held2.txid, 0)], [(48 * 100_000_000, b"\x00\x14" + bytes(20))])
    chain.mine([taker2])
    inode.pruned_below = chain.tip().height
    watch_out(held2)
    check(h10.wait_for(r"chain-watch-pending outpoint=%s:0 result=needs-other-source" % held2.txid, timeout=40,
                       start=mk) is not None,
          "10: where the node cannot answer, the watch is pending 'needs another source' (told), not 'not spent'")
    time.sleep(2.0)
    check(h10.find(r"chain-unspent outpoint=%s:0" % held2.txid, start=mk)[0] is None and
          h10.find(r"chain-spent outpoint=%s:0" % held2.txid, start=mk)[0] is None,
          "10: ... and nothing told as unspent (nor a spend it cannot stand behind)")
    no_trouble(h10, "10")
    h10.stop()

    # 6. no secret in any line ----------------------------------------------------------------------------------
    secret = open(ns.cookie).read().split(":", 1)[1]
    psecret = open(ps.cookie).read().split(":", 1)[1]
    leaked = [p.name for p in procs if any(secret in l or psecret in l for l in p.lines)]
    check(not leaked, "6: the cookie's contents in no output line %s" % leaked)
finally:
    kill_all(procs)
    for ap_ in procs_api:
        ap_.stop()

sys.exit(check.result("program_chain_sources", LOGS))
