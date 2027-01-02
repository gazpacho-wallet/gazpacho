#!/usr/bin/env python3
"""The Electrum backend live (ctest chain_electrum_live, label slow).

A real Bitcoin Core regtest node (GZ_BITCOIN_BIN), and in front of it a small
Electrum-protocol server written here (no Electrum server ships with the build
image, and the project takes no test dependency for it): JSON-RPC 2.0 lines
over TLS on 127.0.0.1, protocol 1.4, every answer read from the node (headers,
histories, unspent outputs, transactions, Merkle branches, broadcasts, fee
estimates), ElectrumX's error texts. The client is the real backend over the
real libcurl stream (chain_live_electrum, tests/live_electrum.c); each answer
it prints is compared with the node.

Then the server lies, one way at a time, and each lie must give "cannot know"
(a refusal), never a certain wrong answer: it stalls, withholds a transaction,
answers for another network, announces a tip its chain does not hold, serves a
fork with less work, and shows another certificate than the pinned one. In
none of the chain lies may a script of the wallet reach the server.

    electrum_regtest.py CLIENT WORKDIR

Exit 77 (skipped) without GZ_BITCOIN_BIN or the openssl command.
"""
import base64
import hashlib
import http.client
import json
import os
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import threading
import time

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "..", "tests", "program"))
from mine_blocks import mine_blocks  # noqa: E402

REGTEST_LIMIT = (0x7fffff << (8 * (0x20 - 3)))
# Signet's block 0 (BIP 325): built below and checked against its known hash.
SIGNET_GENESIS = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
GENESIS_MERKLE = "4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b"

NOT_FOUND = ("daemon error: DaemonError({'code': -5, 'message': 'No such mempool or blockchain transaction. "
             "Use gettransaction for wallet transactions.'})")


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def dsha(b):
    return hashlib.sha256(hashlib.sha256(b).digest()).digest()


def rev_hex(b):
    return b[::-1].hex()


def header_hash(h):
    return rev_hex(dsha(h))


def target_of(bits):
    exp, mant = bits >> 24, bits & 0x7fffff
    return mant << (8 * (exp - 3)) if exp > 3 else mant >> (8 * (3 - exp))


def grind(prev_hex, merkle_seed, t):
    """A regtest header on `prev_hex` (display order) meeting its own target."""
    merkle = hashlib.sha256(merkle_seed).digest()
    for nonce in range(1 << 20):
        h = struct.pack("<I", 0x20000000) + bytes.fromhex(prev_hex)[::-1] + merkle + \
            struct.pack("<III", t, 0x207fffff, nonce)
        if int(header_hash(h), 16) <= target_of(0x207fffff):
            return h
    raise RuntimeError("no nonce")


def signet_genesis():
    h = struct.pack("<I", 1) + bytes(32) + bytes.fromhex(GENESIS_MERKLE)[::-1] + \
        struct.pack("<III", 1598918400, 0x1e0377ae, 52613770)
    assert header_hash(h) == SIGNET_GENESIS, "signet genesis"
    return h


class Node:
    def __init__(self, bindir, datadir):
        self.datadir, self.port = datadir, free_port()
        os.makedirs(datadir, exist_ok=True)
        subprocess.run([os.path.join(bindir, "bitcoind"), "-regtest", "-datadir=" + datadir, "-daemonwait",
                        "-listen=0", "-connect=0", "-dnsseed=0", "-rpcbind=127.0.0.1", "-rpcallowip=127.0.0.1",
                        f"-rpcport={self.port}", "-fallbackfee=0.0002", "-printtoconsole=0", "-txindex=1",
                        "-rpcthreads=8"], check=True)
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


class RpcError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code, self.message = code, message


class Index:
    """What an Electrum server indexes, rebuilt from the node when its tip or mempool changes."""

    def __init__(self, node):
        self.node, self.key, self.lock = node, None, threading.Lock()
        self.blocks = {}   # hash -> (header bytes, [txid])

    def refresh(self):
        with self.lock:
            best = self.node.rpc("getbestblockhash")
            pool = sorted(self.node.rpc("getrawmempool"))
            if self.key == (best, pool):
                return
            n = self.node.rpc("getblockcount")
            headers, txs, hist, outs, spent = [], {}, {}, {}, set()
            for height in range(n + 1):
                bh = self.node.rpc("getblockhash", height)
                if bh not in self.blocks:
                    b = self.node.rpc("getblock", bh, 2)
                    hx = self.node.rpc("getblockheader", bh, False)
                    self.blocks[bh] = (bytes.fromhex(hx), b["tx"])
                hdr, btx = self.blocks[bh]
                headers.append(hdr)
                self.add(btx, height, txs, hist, outs, spent, [t["txid"] for t in btx])
            mtx = [self.node.rpc("getrawtransaction", t, True) for t in pool]
            fees = {t: self.node.rpc("getmempoolentry", t)["fees"]["base"] for t in pool}
            self.add(mtx, None, txs, hist, outs, spent, None, fees)
            self.headers, self.hist, self.outs, self.spent, self.txs = headers, hist, outs, spent, txs
            self.key = (best, pool)

    def add(self, txlist, height, txs, hist, outs, spent, order, fees=None):
        for pos, t in enumerate(txlist):
            txid = t["txid"]
            txs[txid] = (height, pos, order)
            touched = set()
            for v in t["vin"]:
                if "txid" in v:
                    spent.add((v["txid"], v["vout"]))
                    prev = outs.get((v["txid"], v["vout"]))
                    if prev:
                        touched.add(prev[0])
            for o in t["vout"]:
                sh = rev_hex(hashlib.sha256(bytes.fromhex(o["scriptPubKey"]["hex"])).digest())
                outs[(txid, o["n"])] = (sh, round(o["value"] * 100_000_000), height)
                touched.add(sh)
            for sh in touched:
                e = {"tx_hash": txid, "height": height if height is not None else 0}
                if height is None:
                    unconf_parent = any(txs.get(v.get("txid"), (0,))[0] is None for v in t["vin"] if "txid" in v)
                    e["height"] = -1 if unconf_parent else 0
                    e["fee"] = round(fees[txid] * 100_000_000)
                hist.setdefault(sh, []).append(e)

    def status(self, sh):
        h = self.hist.get(sh, [])
        if not h:
            return None
        return hashlib.sha256("".join("%s:%d:" % (e["tx_hash"], e["height"]) for e in h).encode()).hexdigest()

    def unspent(self, sh):
        r = []
        for (txid, n), (s, value, height) in self.outs.items():
            if s == sh and (txid, n) not in self.spent:
                r.append({"tx_hash": txid, "tx_pos": n, "height": height if height is not None else 0,
                          "value": value})
        r.sort(key=lambda u: (u["height"] == 0, u["height"], u["tx_hash"], u["tx_pos"]))
        return r


def merkle_branch(txids, pos):
    level = [bytes.fromhex(t)[::-1] for t in txids]
    branch = []
    while len(level) > 1:
        if len(level) % 2:
            level.append(level[-1])
        branch.append(rev_hex(level[pos ^ 1]))
        level = [dsha(level[i] + level[i + 1]) for i in range(0, len(level), 2)]
        pos >>= 1
    return branch


class Server:
    """One TLS (or plain) listener; `mode` is the lie in force (None: honest)."""

    def __init__(self, node, index, cert=None, key=None):
        self.node, self.index, self.mode, self.extra = node, index, None, None
        self.log, self.conns, self.lock = [], [], threading.Lock()
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(16)
        self.port = self.sock.getsockname()[1]
        self.ctx = None
        if cert:
            self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.ctx.load_cert_chain(cert, key)
        threading.Thread(target=self.accept, daemon=True).start()

    def set_mode(self, mode, extra=None):
        """A new lie; every open connection is closed, so the client asks again."""
        with self.lock:
            self.mode, self.extra = mode, extra
            for c in self.conns:
                try:
                    c.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
            self.conns = []
            self.log = []

    def accept(self):
        while True:
            c, _ = self.sock.accept()
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, raw):
        try:
            c = self.ctx.wrap_socket(raw, server_side=True) if self.ctx else raw
        except (ssl.SSLError, OSError):
            raw.close()   # the client refused the certificate: nothing was sent
            return
        with self.lock:
            self.conns.append(c)
        buf = b""
        try:
            while True:
                d = c.recv(65536)
                if not d:
                    return
                buf += d
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    req = json.loads(line)
                    with self.lock:
                        self.log.append(req["method"])
                        mode = self.mode
                    if mode == "stall":
                        continue
                    try:
                        out = {"jsonrpc": "2.0", "result": self.answer(req["method"], req.get("params", [])),
                               "id": req["id"]}
                    except RpcError as e:
                        out = {"jsonrpc": "2.0", "error": {"code": e.code, "message": e.message}, "id": req["id"]}
                    c.sendall((json.dumps(out) + "\n").encode())
        except (OSError, ssl.SSLError, ValueError):
            return
        finally:
            c.close()

    def chain(self):
        """The headers this server shows, its lie included."""
        h = list(self.index.headers)
        if self.mode == "network":
            h[0] = signet_genesis()
        elif self.mode == "tiplie":
            h.append(grind(rev_hex(os.urandom(32)), b"tiplie", 1700000000))
        elif self.mode in ("fork-less", "fork-more"):
            base = len(h) - 3                     # the fork leaves after block tip - 2
            h = h[:base + 1]
            for i in range(1 if self.mode == "fork-less" else 3):
                h.append(grind(header_hash(h[-1]), b"fork%d" % i, 1700000000 + i))
        return h

    def answer(self, method, p):
        self.index.refresh()
        ix, h = self.index, self.chain()
        if method == "server.version":
            return ["live-fake 1.0", "1.4"]
        if method == "server.ping":
            return None
        if method == "blockchain.headers.subscribe":
            return {"hex": h[-1].hex(), "height": len(h) - 1}
        if method == "blockchain.block.header":
            if not 0 <= p[0] < len(h):
                raise RpcError(1, "height %d out of range" % p[0])
            return h[p[0]].hex()
        if method == "blockchain.block.headers":
            start, count = p[0], min(p[1], 2016)
            got = h[start:start + count] if 0 <= start else []
            return {"count": len(got), "hex": b"".join(got).hex(), "max": 2016}
        if method.startswith("blockchain.scripthash."):
            sh = p[0]
            if method.endswith(".subscribe"):
                return ix.status(sh)
            if method.endswith(".get_history"):
                return ix.hist.get(sh, [])
            if method.endswith(".listunspent"):
                return ix.unspent(sh)
        if method == "blockchain.transaction.get":
            if self.mode == "withhold" or p[0] not in ix.txs:
                raise RpcError(2, NOT_FOUND)
            return self.node.rpc("getrawtransaction", p[0])
        if method == "blockchain.transaction.get_merkle":
            height, pos, order = ix.txs.get(p[0], (None, 0, None))
            if height is None or height != p[1]:
                raise RpcError(1, "tx %s not in block at height %d" % (p[0], p[1]))
            return {"block_height": height, "merkle": merkle_branch(order, pos), "pos": pos}
        if method == "blockchain.transaction.id_from_pos":
            height, pos = p[0], p[1]
            bh = self.node.rpc("getblockhash", height)
            order = [t["txid"] for t in ix.blocks[bh][1]]
            if pos >= len(order):
                raise RpcError(1, "no tx at position %d in block at height %d" % (pos, height))
            if len(p) > 2 and p[2]:
                return {"tx_hash": order[pos], "merkle": merkle_branch(order, pos)}
            return order[pos]
        if method == "blockchain.transaction.broadcast":
            try:
                return self.node.rpc("sendrawtransaction", p[0])
            except RuntimeError as e:
                msg = str(e)
                reason = msg.split("'message': '")[-1].split("'")[0] if "'message': '" in msg else msg
                raise RpcError(1, "the transaction was rejected by network rules.\n\n%s\n[%s]" % (reason, p[0]))
        if method == "blockchain.estimatefee":
            r = self.node.rpc("estimatesmartfee", p[0])
            return r.get("feerate", -1)
        if method == "blockchain.relayfee":
            return 0.00001
        raise RpcError(-32601, "unknown method \"%s\"" % method)

    def asked_scripts(self):
        with self.lock:
            return [m for m in self.log if m.startswith("blockchain.scripthash.")]


def spki_hash(cert):
    pem = subprocess.run(["openssl", "x509", "-in", cert, "-pubkey", "-noout"], check=True,
                         capture_output=True).stdout
    der = subprocess.run(["openssl", "pkey", "-pubin", "-outform", "DER"], input=pem, check=True,
                         capture_output=True).stdout
    return hashlib.sha256(der).hexdigest()


def make_cert(work, name):
    cert, key = os.path.join(work, name + ".pem"), os.path.join(work, name + ".key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1",
                    "-nodes", "-keyout", key, "-out", cert, "-days", "2", "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=DNS:localhost,IP:127.0.0.1"], check=True, capture_output=True)
    return cert, key


FAILS = []
LAST = []


def check(cond, what):
    print(("ok    " if cond else "FAIL  ") + what)
    if not cond:
        FAILS.append(what)
        print("      the client printed: " + " | ".join(LAST))


def client(exe, port, pin, *cmd, env=None, stdin=None, host="localhost"):
    e = dict(os.environ)
    e.pop("GZ_LIVE_CA_FILE", None)
    e.update(env or {})
    r = subprocess.run([exe, host, str(port), pin] + list(cmd), capture_output=True, text=True, env=e,
                       input=stdin, timeout=120)
    if r.returncode != 0:
        raise RuntimeError("client failed: %s %s" % (cmd, r.stderr))
    lines = r.stdout.splitlines()
    LAST[:] = lines
    out = {"result": [l.split()[1].upper().replace("-", "_") for l in lines if l.startswith("result ")],
           "lines": lines}
    for l in lines:
        if l.startswith("cert "):
            f = dict(kv.split("=") for kv in l.split()[1:])
            out["refused"], out["seen"] = f["refused"] == "1", f["seen"]
    return out


def main():
    bindir = os.environ.get("GZ_BITCOIN_BIN")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("skipped: GZ_BITCOIN_BIN is not set")
        return 77
    if shutil.which("openssl") is None:
        print("skipped: no openssl command")
        return 77
    exe, work = sys.argv[1], sys.argv[2]
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    node = Node(bindir, os.path.join(work, "node"))
    try:
        return run(node, exe, work)
    finally:
        node.stop()


def run(node, exe, work):
    node.rpc("createwallet", "w")
    mine_to = node.rpc("getnewaddress", wallet="w")
    mine_blocks(node.rpc, 101, mine_to)
    node.rpc("createwallet", "watched")   # a wallet of its own, so the sender never spends its coins
    addr = node.rpc("getnewaddress", "", "bech32", wallet="watched")
    script = node.rpc("getaddressinfo", addr, wallet="watched")["scriptPubKey"]
    t_conf = node.rpc("sendtoaddress", addr, 1.25, wallet="w")
    node.rpc("generatetoaddress", 1, mine_to)
    t_pool = node.rpc("sendtoaddress", addr, 0.5, wallet="w")

    cert_a, key_a = make_cert(work, "a")
    cert_b, key_b = make_cert(work, "b")
    pin_a, pin_b = spki_hash(cert_a), spki_hash(cert_b)
    index = Index(node)
    sa = Server(node, index, cert_a, key_a)
    sb = Server(node, index, cert_b, key_b)
    plain = Server(node, index)

    print("A. certificates")
    r = client(exe, sa.port, "-", "tip")
    check(r["result"] == ["BAD_PROOF"] and r["refused"] and r["seen"] == pin_a and not sa.log,
          "a certificate of its own, not pinned: refused before anything is sent, its key shown")
    r = client(exe, sa.port, pin_a, "tip")
    check(r["result"] == ["OK"] and not r["refused"] and r["seen"] == pin_a, "pinned: accepted, its key reported")
    r = client(exe, sb.port, pin_a, "tip")
    check(r["result"] == ["BAD_PROOF"] and r["refused"] and r["seen"] == pin_b and not sb.log,
          "another key than the pinned one: refused, the new key shown")
    r = client(exe, sb.port, pin_a, "tip", env={"GZ_LIVE_CA_FILE": cert_b})
    check(r["result"] == ["BAD_PROOF"] and r["refused"],
          "another key than the pinned one, its certificate valid under the CA file: still refused")
    r = client(exe, sa.port, "-", "tip", env={"GZ_LIVE_CA_FILE": cert_a})
    check(r["result"] == ["OK"] and r["seen"] == pin_a, "not pinned, valid under the CA file: accepted, key reported")
    r = client(exe, plain.port, "plain", "tip", host="127.0.0.1")
    check(r["result"] == ["OK"] and r["seen"] == "-", "plain TCP to this machine, as the person set it")
    r = client(exe, 50002, pin_a, "tip", host="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.onion")
    check(r["result"] == ["UNREACHABLE"], "an onion host without a proxy: not reached")

    print("B. honest answers, compared with the node")
    r = client(exe, sa.port, pin_a, "tip")
    want = "tip %d %s" % (node.rpc("getblockcount"), node.rpc("getbestblockhash"))
    check(want in r["lines"], "tip: " + want)
    r = client(exe, sa.port, pin_a, "outputs", script)
    got = sorted(l for l in r["lines"] if l.startswith("out "))
    exp = []
    for u in node.rpc("listunspent", 0, 9999999, [addr], wallet="watched"):
        conf = u["confirmations"] > 0
        bh = node.rpc("getrawtransaction", u["txid"], True).get("blockhash", "-") if conf else "-"
        height = node.rpc("getblockheader", bh)["height"] if conf else 0
        exp.append("out %s %d %d %d %d %s" % (u["txid"], u["vout"], round(u["amount"] * 100_000_000),
                                              1 if conf else 0, height, bh))
    check(r["result"] == ["OK"] and got == sorted(exp) and len(got) == 2,
          "script outputs: both coins, each value, vout, height and block as the node has them")
    tx = node.rpc("getrawtransaction", t_conf, True)
    r = client(exe, sa.port, pin_a, "status", t_conf)
    check("status 2 %d %s" % (node.rpc("getblockheader", tx["blockhash"])["height"], tx["blockhash"]) in r["lines"],
          "a confirmed transaction: its block and height, the branch checked")
    r = client(exe, sa.port, pin_a, "status", t_pool)
    check(any(l.startswith("status 1 ") for l in r["lines"]), "a mempool transaction: in the mempool")
    unsigned = node.rpc("createrawtransaction", [], {node.rpc("getnewaddress", wallet="w"): 0.1})
    funded = node.rpc("fundrawtransaction", unsigned, wallet="w")["hex"]
    signed = node.rpc("signrawtransactionwithwallet", funded, wallet="w")["hex"]
    txid = node.rpc("decoderawtransaction", signed)["txid"]
    r = client(exe, sa.port, pin_a, "broadcast", signed)
    check(r["result"] == ["OK"] and any(l.startswith("broadcast " + txid) for l in r["lines"]) and
          txid in node.rpc("getrawmempool"), "a broadcast: in the node's mempool, under its own txid")
    # the same inputs again, paying elsewhere: the node's refusal in ElectrumX's words
    dec = node.rpc("decoderawtransaction", signed)
    ins = [{"txid": v["txid"], "vout": v["vout"]} for v in dec["vin"]]
    paid = sum(o["value"] for o in dec["vout"])   # the same amount again, a lower fee: a conflict
    dbl = node.rpc("createrawtransaction", ins, {node.rpc("getnewaddress", wallet="w"): round(paid + 0.00000500, 8)})
    dbl = node.rpc("signrawtransactionwithwallet", dbl, wallet="w")["hex"]
    r = client(exe, sa.port, pin_a, "broadcast", dbl)
    check(r["result"] == ["REJECTED"] and any("rejected by network rules" in l for l in r["lines"]),
          "a conflicting broadcast: refused with the server's words")
    r = client(exe, sa.port, pin_a, "status", "00" * 31 + "01")
    check(any(l.startswith("status 0 ") for l in r["lines"]), "an unknown transaction (ElectrumX's not found)")

    print("C. lies: each gives no answer, never a wrong one")
    sa.set_mode("stall")
    t0 = time.time()
    r = client(exe, sa.port, pin_a, "tip")
    check(r["result"] == ["UNREACHABLE"] and time.time() - t0 < 30, "a server that stalls: unreachable in time")
    sa.set_mode("withhold")
    r = client(exe, sa.port, pin_a, "outputs", script)
    check(r["result"] == ["MALFORMED"] and not any(l.startswith("out ") for l in r["lines"]),
          "a server that lists coins but withholds their transactions: no coin")
    sa.set_mode("network")
    r = client(exe, sa.port, pin_a, "outputs", script)
    check(r["result"] == ["WRONG_NETWORK"] and not sa.asked_scripts(),
          "a server for another network (signet's block 0): refused, no script sent")
    sa.set_mode("tiplie")
    r = client(exe, sa.port, pin_a, "outputs", script)
    check(r["result"] == ["BAD_PROOF"] and not sa.asked_scripts(),
          "a tip its chain does not hold: refused, no script sent")
    sa.set_mode(None)
    p = subprocess.Popen([exe, "localhost", str(sa.port), pin_a, "twice"], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, text=True)
    first = [p.stdout.readline(), p.stdout.readline()]
    sa.set_mode("fork-less")
    rest, _ = p.communicate("go\n", timeout=60)
    LAST[:] = first + rest.splitlines()
    check(first[0].split()[1] == "ok" and rest.splitlines()[0] == "result bad-proof",
          "a fork with less work than the chain held: refused")
    sa.set_mode(None)
    p = subprocess.Popen([exe, "localhost", str(sa.port), pin_a, "twice"], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, text=True)
    first = [p.stdout.readline(), p.stdout.readline()]
    sa.set_mode("fork-more")
    rest, _ = p.communicate("go\n", timeout=60)
    fork_tip = header_hash(sa.chain()[-1])
    LAST[:] = first + rest.splitlines()
    check(first[0].split()[1] == "ok" and rest.splitlines()[0] == "result ok" and fork_tip in rest.splitlines()[1],
          "a fork with more work: followed (the rule cuts both ways)")
    sa.set_mode(None)

    print("%d checks failed" % len(FAILS))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
