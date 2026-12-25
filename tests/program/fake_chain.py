"""A made-up regtest chain served the two ways the program reads a chain without Esplora: as a Bitcoin Core node
over JSON-RPC (the own-node source, cookie authentication) and as an Electrum server (the in-tree server of
ports/chain/electrum/tests/electrum_regtest.py, over this chain instead of a real node).

Every block meets regtest's own target, every transaction hashes to its txid and every Merkle root is the real
one, so the backends check what they are served as they would a real node's answers. The test may change what a
server shows while it runs: mine a block, put a transaction in the mempool, serve a fork, prune old blocks, or
go away.

Standard library only (the tests run with python3 -I)."""
import base64
import hashlib
import http.server
import json
import os
import secrets
import socket
import struct
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "ports", "chain", "electrum", "tests"))
import electrum_regtest as er  # noqa: E402

BITS = 0x207fffff
REGTEST_GENESIS = "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206"
GENESIS_MERKLE = "4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b"


def dsha(b):
    return hashlib.sha256(hashlib.sha256(b).digest()).digest()


def varint(n):
    if n < 0xfd:
        return bytes([n])
    if n <= 0xffff:
        return b"\xfd" + struct.pack("<H", n)
    return b"\xfe" + struct.pack("<I", n)


class Tx:
    """A transaction: inputs (txid hex, vout), outputs (value in sat, script bytes); `witness`, optional, one list
    of items (bytes) per input: then served in the segwit form, its txid over the form without the witness."""

    def __init__(self, vin, vout, coinbase_tag=None, witness=None):
        self.vin, self.vout, self.coinbase = list(vin), list(vout), coinbase_tag is not None
        raw = struct.pack("<I", 2) + varint(len(self.vin) if not self.coinbase else 1)
        if self.coinbase:
            tag = coinbase_tag
            raw += bytes(32) + struct.pack("<I", 0xffffffff) + varint(len(tag)) + tag + struct.pack("<I", 0xffffffff)
        else:
            for txid, n in self.vin:
                raw += bytes.fromhex(txid)[::-1] + struct.pack("<I", n) + b"\x00" + struct.pack("<I", 0xfffffffd)
        raw += varint(len(self.vout))
        for value, script in self.vout:
            raw += struct.pack("<q", value) + varint(len(script)) + script
        raw += struct.pack("<I", 0)
        self.txid = dsha(raw)[::-1].hex()
        if witness is not None:
            wit = b"".join(varint(len(items)) + b"".join(varint(len(i)) + i for i in items) for items in witness)
            raw = raw[:4] + b"\x00\x01" + raw[4:-4] + wit + raw[-4:]
        self.raw = raw

    def as_json(self):
        vin = [{"coinbase": "00", "sequence": 4294967295}] if self.coinbase else \
            [{"txid": t, "vout": n, "scriptSig": {"asm": "", "hex": ""}, "sequence": 4294967293} for t, n in self.vin]
        return {"txid": self.txid, "hash": self.txid, "version": 2, "size": len(self.raw), "vin": vin,
                "vout": [{"value": v / 1e8, "n": i, "scriptPubKey": {"hex": s.hex()}}
                         for i, (v, s) in enumerate(self.vout)],
                "hex": self.raw.hex()}


def merkle_root(txids):
    level = [bytes.fromhex(t)[::-1] for t in txids]
    while len(level) > 1:
        if len(level) % 2:
            level.append(level[-1])
        level = [dsha(level[i] + level[i + 1]) for i in range(0, len(level), 2)]
    return level[0]


def ground_header(prev_hex, merkle, t):
    for nonce in range(1 << 20):
        h = struct.pack("<I", 0x20000000) + bytes.fromhex(prev_hex)[::-1] + merkle + struct.pack("<III", t, BITS, nonce)
        if int(dsha(h)[::-1].hex(), 16) <= er.target_of(BITS):
            return h
    raise RuntimeError("no nonce")


class Block:
    def __init__(self, header, txs, height):
        self.header, self.txs, self.height = header, txs, height
        self.hash = dsha(header)[::-1].hex()

    def raw(self):
        return self.header + varint(len(self.txs)) + b"".join(t.raw for t in self.txs)


def genesis():
    h = struct.pack("<I", 1) + bytes(32) + bytes.fromhex(GENESIS_MERKLE)[::-1] + struct.pack("<III", 1296688602, BITS, 2)
    b = Block(h, [], 0)
    assert b.hash == REGTEST_GENESIS, "regtest genesis"
    # its coinbase: listed by id only (nothing asks for its bytes)
    b.genesis_txid = GENESIS_MERKLE
    return b


class Chain:
    """Blocks from regtest's block 0, and a mempool. A copy shares nothing that later changes."""

    T0 = int(time.time()) - 400 * 600

    def __init__(self):
        self.blocks = [genesis()]
        self.mempool = []
        self.lock = threading.RLock()

    def copy(self):
        c = Chain.__new__(Chain)
        c.blocks, c.mempool, c.lock = list(self.blocks), list(self.mempool), threading.RLock()
        return c

    def tip(self):
        return self.blocks[-1]

    def mine(self, txs=(), tag=b""):
        with self.lock:
            h = len(self.blocks)
            cb = Tx([], [(50 * 100_000_000, b"\x51")], coinbase_tag=bytes([4]) + struct.pack("<I", h) + tag)
            txs = [cb] + list(txs)
            ids = {t.txid for t in txs}
            self.mempool = [t for t in self.mempool if t.txid not in ids]
            hdr = ground_header(self.tip().hash, merkle_root([t.txid for t in txs]), Chain.T0 + 600 * h)
            self.blocks.append(Block(hdr, txs, h))
            return self.blocks[-1]

    def where(self, txid):
        """(block, position) of a confirmed transaction, or (None, None)."""
        for b in self.blocks:
            for i, t in enumerate(b.txs):
                if t.txid == txid:
                    return b, i
        return None, None

    def find(self, txid):
        b, i = self.where(txid)
        if b is not None:
            return b.txs[i]
        for t in self.mempool:
            if t.txid == txid:
                return t
        return None

    def by_hash(self, h):
        for b in self.blocks:
            if b.hash == h:
                return b
        return None

    def spent_by(self, txid, n, mempool=True):
        pool = [t for b in self.blocks for t in b.txs] + (self.mempool if mempool else [])
        for t in pool:
            if (txid, n) in t.vin:
                return t
        return None


class RpcError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code, self.message = code, message


class FakeNode:
    """Bitcoin Core's answers over a Chain, for the methods the own-node backend and the Electrum server ask."""

    def __init__(self, chain, pruned_below=None, txindex=True):
        self.chain, self.pruned_below, self.txindex = chain, pruned_below, txindex
        self.calls = []

    def pruned(self, height):
        return self.pruned_below is not None and 0 < height < self.pruned_below

    def rpc(self, method, *p, wallet=None):
        c = self.chain
        with c.lock:
            self.calls.append(method)
            tip = c.tip()
            if method == "getnetworkinfo":
                return {"version": 290200, "subversion": "/Satoshi:29.2.0/", "localservicesnames": ["WITNESS"],
                        "relayfee": 0.00001}
            if method == "getblockchaininfo":
                r = {"chain": "regtest", "blocks": tip.height, "headers": tip.height, "bestblockhash": tip.hash,
                     "difficulty": 4.6e-10, "initialblockdownload": False, "pruned": self.pruned_below is not None,
                     "warnings": []}
                if self.pruned_below is not None:
                    r["pruneheight"] = self.pruned_below
                    r["automatic_pruning"] = False
                return r
            if method == "getbestblockhash":
                return tip.hash
            if method == "getblockcount":
                return tip.height
            if method == "getblockhash":
                if not 0 <= p[0] <= tip.height:
                    raise RpcError(-8, "Block height out of range")
                return c.blocks[p[0]].hash
            if method == "getblockheader":
                b = c.by_hash(p[0])
                if b is None:
                    raise RpcError(-5, "Block not found")
                if len(p) > 1 and p[1] is False:
                    return b.header.hex()
                return {"hash": b.hash, "confirmations": tip.height - b.height + 1, "height": b.height,
                        "difficulty": 4.6e-10}
            if method == "getblock":
                b = c.by_hash(p[0])
                if b is None:
                    raise RpcError(-5, "Block not found")
                if self.pruned(b.height):
                    raise RpcError(-1, "Block not available (pruned data)")
                if len(p) > 1 and p[1] == 2:
                    txs = [t.as_json() for t in b.txs] if b.height else \
                        [{"txid": GENESIS_MERKLE, "vin": [{"coinbase": "00"}], "vout": []}]
                    return {"hash": b.hash, "height": b.height, "tx": txs}
                return b.raw().hex()
            if method == "getindexinfo":
                return {"txindex": {"synced": True, "best_block_height": tip.height}} if self.txindex else {}
            if method == "getrawtransaction":
                txid, verbose = p[0], len(p) > 1 and p[1] in (True, 1, 2)
                b, i = c.where(txid)
                if len(p) > 2 and p[2]:
                    blk = c.by_hash(p[2])
                    if blk is None:
                        raise RpcError(-5, "Block hash not found")
                    if self.pruned(blk.height):
                        raise RpcError(-1, "Block not available")
                    if b is None or b.hash != blk.hash:
                        raise RpcError(-5, "No such transaction found in the provided block")
                else:
                    in_pool = any(t.txid == txid for t in c.mempool)
                    if not in_pool and (b is None or not self.txindex or self.pruned(b.height)):
                        # Bitcoin Core's wordings of -5 (rpc/rawtransaction.cpp): with and without -txindex
                        raise RpcError(-5, "No such mempool or blockchain transaction. Use gettransaction for "
                                           "wallet transactions." if self.txindex else
                                       "No such mempool transaction. Use -txindex or provide a block hash to "
                                       "enable blockchain transaction queries. Use gettransaction for wallet "
                                       "transactions.")
                t = c.find(txid)
                if not verbose:
                    return t.raw.hex()
                j = t.as_json()
                if b is not None:
                    j["blockhash"], j["confirmations"] = b.hash, tip.height - b.height + 1
                return j
            if method == "gettxout":
                t = c.find(p[0])
                if t is None or p[1] >= len(t.vout) or c.spent_by(p[0], p[1]) is not None:
                    return None
                v, s = t.vout[p[1]]
                return {"bestblock": tip.hash, "confirmations": 1, "value": v / 1e8, "scriptPubKey": {"hex": s.hex()},
                        "coinbase": t.coinbase}
            if method == "gettxspendingprevout":
                out = []
                for o in p[0]:
                    e = {"txid": o["txid"], "vout": o["vout"]}
                    sp = next((t for t in c.mempool if (o["txid"], o["vout"]) in t.vin), None)
                    if sp is not None:
                        e["spendingtxid"] = sp.txid
                    out.append(e)
                return out
            if method == "scantxoutset":
                want = bytes.fromhex(p[1][0][4:-1])
                un, total = [], 0
                for b in c.blocks:
                    for t in b.txs:
                        for n, (v, s) in enumerate(t.vout):
                            if s != want or c.spent_by(t.txid, n, mempool=False) is not None:
                                continue
                            un.append({"txid": t.txid, "vout": n, "scriptPubKey": s.hex(), "desc": "raw(%s)#00000000" % s.hex(),
                                       "amount": v / 1e8, "coinbase": t.coinbase, "height": b.height, "blockhash": b.hash,
                                       "confirmations": tip.height - b.height + 1})
                            total += v
                return {"success": True, "txouts": 1, "height": tip.height, "bestblock": tip.hash, "unspents": un,
                        "total_amount": total / 1e8}
            if method == "getrawmempool":
                return [t.txid for t in c.mempool]
            if method == "getmempoolentry":
                if not any(t.txid == p[0] for t in c.mempool):
                    raise RpcError(-5, "Transaction not in mempool")
                return {"vsize": 110, "weight": 440, "time": 1, "height": tip.height,
                        "fees": {"base": 0.00001, "modified": 0.00001, "ancestor": 0.00001, "descendant": 0.00001},
                        "depends": [], "spentby": [], "bip125-replaceable": True, "unbroadcast": False}
            if method == "getmempoolinfo":
                return {"loaded": True, "size": len(c.mempool), "bytes": 0, "usage": 0, "total_fee": 0,
                        "maxmempool": 300000000, "mempoolminfee": 0.00001, "minrelaytxfee": 0.000001, "fullrbf": True}
            if method == "estimatesmartfee":
                return {"feerate": 0.0001, "blocks": max(2, p[0])}
            if method == "sendrawtransaction":
                raise RpcError(-25, "bad-txns-inputs-missingorspent")
            raise RpcError(-32601, "Method not found")


class NodeServer:
    """The node's JSON-RPC over HTTP on 127.0.0.1, cookie authentication (the cookie file written here)."""

    def __init__(self, node, folder):
        self.node, self.requests, self.gone = node, 0, False
        self.cookie = os.path.join(folder, ".cookie")
        secret = "__cookie__:" + secrets.token_hex(32)
        fd = os.open(self.cookie, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        os.write(fd, secret.encode())
        os.close(fd)
        want = "Basic " + base64.b64encode(secret.encode()).decode()
        outer = self

        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_POST(self):
                body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
                outer.requests += 1
                if outer.gone:                      # gone: the connection closed with no answer
                    self.close_connection = True
                    try:
                        self.connection.shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
                    return
                if self.headers.get("Authorization") != want:
                    self.send_response(401)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                    return
                req = json.loads(body)
                try:
                    out = {"jsonrpc": "2.0", "result": outer.node.rpc(req["method"], *req.get("params", [])),
                           "id": req.get("id")}
                except RpcError as e:
                    out = {"jsonrpc": "2.0", "error": {"code": e.code, "message": e.message}, "id": req.get("id")}
                data = (json.dumps(out, separators=(",", ":")) + "\n").encode()   # as Core writes it: compact
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)

        class Srv(http.server.ThreadingHTTPServer):
            daemon_threads = True

            def handle_error(self, request, client_address):
                pass

        self.srv = Srv(("127.0.0.1", 0), H)
        self.port = self.srv.server_address[1]
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()

    def go_away(self):
        """Every request from now on is cut off unanswered: the node has gone (its port still open)."""
        self.gone = True

    def come_back(self):
        self.gone = False


class ElectrumServer(er.Server):
    """The in-tree Electrum server over a FakeNode, plain TCP on 127.0.0.1 (or TLS with a certificate), that can
    go away and come back on the same port."""

    def __init__(self, node, cert=None, key=None):
        self.stopped = False
        super().__init__(node, er.Index(node), cert, key)

    def accept(self):
        while True:
            try:
                c, _ = self.sock.accept()
            except OSError:
                return
            if self.stopped:
                c.close()
                continue
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def answer(self, method, p):
        if method == "blockchain.transaction.get" and self.mode != "withhold":
            self.index.refresh()
            if p[0] not in self.index.txs:
                raise er.RpcError(2, er.NOT_FOUND)
            return self.node.chain.find(p[0]).raw.hex()
        if method == "blockchain.transaction.id_from_pos":
            self.index.refresh()
            b = self.node.chain.blocks[p[0]]
            order = [t.txid for t in b.txs]
            if p[1] >= len(order):
                raise er.RpcError(1, "no tx at position %d in block at height %d" % (p[1], p[0]))
            if len(p) > 2 and p[2]:
                return {"tx_hash": order[p[1]], "merkle": er.merkle_branch(order, p[1])}
            return order[p[1]]
        return super().answer(method, p)

    def go_away(self):
        """Every connection closed, and new ones closed at once: the server has gone."""
        self.stopped = True
        self.set_mode(None)

    def come_back(self):
        self.stopped = False


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p
