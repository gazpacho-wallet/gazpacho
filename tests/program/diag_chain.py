#!/usr/bin/env python3
"""program_diag_chain: the chain hooks against a local Esplora stub (spec/diagnostics.md
B16, B17), checked against what the stub served.

A host with the mode on and a chain worker against one local Esplora stub that
serves the recorded signet blocks 329437 to 329439 (ports/chain/tests/data, as
program_chain_watch; no node, no coins). The test engine watches a transaction
and its output 0; the tip moves from 329438 to 329439; the stub fails for a
while. Then the stub holds
every new request unanswered, and the host is stopped. In the host's trace:

  1. every request the stub answered is exactly one chain.http entry with that
     HTTP status and the endpoint of its path (tip_height, block_header,
     tx_status, ...; "other" for the rest), and nothing else has a status; the
     entries without one are failures (the held ones among them), never ok;
     the chain open's requests, made before the writer can start, included;
  2. every chain event the test engine logged (node-log test-chain) is one
     chain.report, a root, causing one engine.step_begin of event "chain";
     every chain step is caused by a chain.report;
  3. the two watch commands are one chain.watch each (watch_tx with depth 2,
     watch_outpoint), outcome queued, caused by a runner.carry;
  4. no URL, host, port or request path is in any chain.http entry;
  5. chain.tip is the tip the open read, then each new tip and each change of
     the servers' state (the stub fails for a while), in the order logged,
     roots; no chain.reorg (program_diag_chain_reorg has one, on regtest);
  7. one chain.broadcast for each broadcast handed over: the recorded
     transaction queued with size 244 and vsize 163 (Bitcoin Core's), bytes
     that are not a transaction and a package of two such, refused.

usage: diag_chain.py GAZPACHO_TEST WORKDIR
"""
import collections
import http.server
import json
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, Proc, area, cmd, kill_all, unlock_args  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")
shutil.rmtree(WORK, ignore_errors=True)
LOGS = os.path.join(WORK, "logs")
os.makedirs(LOGS)

TX_A = "8690387a65262437580d45b77f1cb0792faff46cecb72c5ee22390e5193a6c9a"
TX_SP = "ee18add119d09dc5b01cde93367391947495b656c30c5935cbde8374aa9d944b"
TX_CB = "f5b99c0f9b9150d7b980e249419425152f849b0d3e3bf0c1052c534688a18f54"
TX_CB39 = "bfe8f6f98a4052d3e0c3989ab13cb9744d724b2905a4de15f4366be0ba77eb16"
GEN = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
A = 0x7e57
TE_WATCH, TE_WATCH_OUTPOINT = 0x7e05, 0x7e0c


def data(name):
    with open(os.path.join(DATA, name), "rb") as f:
        return f.read().strip()


HASH = {h: data("block_hash_%d.txt" % h).decode() for h in (329437, 329438, 329439)}
state = {"tip": 329438, "hold": False, "fail": False, "answered": [], "subjects": [], "held": 0}
lock = threading.Lock()
release = threading.Event()


def answer(path):
    """(status, body) for GET `path` at state["tip"] (as program_chain_watch's stub)."""
    tip = state["tip"]
    if state["fail"]:
        return 503, b"unavailable"
    if path == "/blocks/tip/height":
        return 200, str(tip).encode()
    if path.startswith("/scripthash/") and path.endswith("/utxo"):
        return 200, b"[]"
    if path == "/block-height/0":
        return 200, GEN.encode()
    if path.startswith("/block-height/"):
        h = int(path.rsplit("/", 1)[1])
        return (200, HASH[h].encode()) if h in HASH and h <= tip else (404, b"Block not found")
    for h, bh in HASH.items():
        if h > tip:
            continue
        if path == "/block/%s/header" % bh:
            return 200, data("header_%d.txt" % h)
        if h >= 329438 and path == "/block/%s" % bh:
            return 200, data("block_%d.json" % h)
        if h >= 329438 and path == "/block/%s/txid/0" % bh:
            return 200, data("block_%d_txid_0.txt" % h)
    files = {"/tx/%s/status" % TX_A: "tx_a_status.json", "/tx/%s/hex" % TX_A: "tx_a_hex.txt",
             "/tx/%s/merkle-proof" % TX_A: "tx_a_merkle_proof.json",
             "/tx/%s/hex" % TX_CB: "tx_coinbase_hex.txt",
             "/tx/%s/merkle-proof" % TX_CB: "tx_coinbase_merkle_proof.json",
             "/tx/%s/hex" % TX_SP: "tx_spender_hex.txt"}
    if tip >= 329439:
        files.update({"/tx/%s/outspend/0" % TX_A: "tx_a_outspend_0.json",
                      "/tx/%s/status" % TX_SP: "tx_spender_status.json",
                      "/tx/%s/merkle-proof" % TX_SP: "tx_spender_merkle_proof.json",
                      "/tx/%s/hex" % TX_CB39: "tx_coinbase_329439_hex.txt",
                      "/tx/%s/merkle-proof" % TX_CB39: "tx_coinbase_329439_merkle_proof.json"})
    if path in files:
        return 200, data(files[path])
    if path.endswith("/status"):
        return 200, b'{"confirmed":false}'
    if "/outspend/" in path:
        return 200, b'{"spent":false}'
    return 404, b"not found"


def endpoint(path, post):
    """The endpoint a request is, from its path (local-api's Esplora list); 'other' for the rest."""
    s = [x for x in path.split("?")[0].split("/") if x]
    if post:
        return "post_tx" if s == ["tx"] else "post_package" if s == ["txs", "package"] else "other"
    if s == ["blocks", "tip", "height"]:
        return "tip_height"
    if s == ["blocks", "tip", "hash"]:
        return "tip_hash"
    if len(s) == 3 and s[0] == "block" and s[2] in ("header", "txids"):
        return "block_header" if s[2] == "header" else "block_txids"
    if len(s) == 3 and s[0] == "tx" and s[2] in ("status", "hex"):
        return "tx_status" if s[2] == "status" else "tx_hex"
    if len(s) == 4 and s[0] == "tx" and s[2] == "outspend":
        return "outspend"
    if s == ["fee-estimates"]:
        return "fee_estimates"
    if len(s) == 3 and s[0] == "address" and s[2] == "utxo":
        return "address_utxo"
    if len(s) == 3 and s[0] == "scripthash" and s[2] == "txs":
        return "scripthash_txs"
    return "other"


def subject(path):
    """What a GET is about, from its path: ("txid", T), ("outpoint", "T:N"), ("height", N) or None."""
    m = re.fullmatch(r"/tx/([0-9a-f]{64})/outspend/(\d+)", path)
    if m:
        return ("outpoint", "%s:%s" % (m.group(1), m.group(2)))
    m = re.fullmatch(r"/tx/([0-9a-f]{64})(/.*)?", path)
    if m:
        return ("txid", m.group(1))
    m = re.fullmatch(r"/block-height/(\d+)", path)
    if m:
        return ("height", int(m.group(1)))
    return None


def subject_in(e):
    for k in ("txid", "outpoint", "height"):
        if "subject_" + k in e:
            return (k, e["subject_" + k])
    return None


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reply(self, status, body, post=False):
        self.send_response(status)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        self.wfile.flush()
        with lock:
            state["answered"].append((endpoint(self.path, post), status))
            state["subjects"].append((endpoint(self.path, post), status, None if post else subject(self.path)))

    def hold(self):
        with lock:
            if not state["hold"]:
                return False
            state["held"] += 1
        release.wait(30)  # never answered while the host runs
        return True

    def do_GET(self):
        try:
            if self.hold():
                return
            self.reply(*answer(self.path))
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_POST(self):
        try:
            n = int(self.headers.get("Content-Length", "0"))
            self.rfile.read(n)
            if self.hold():
                return
            self.reply(400, b"sendrawtransaction RPC error: rejected by the stub", post=True)
        except (BrokenPipeError, ConnectionResetError):
            pass


class Quiet(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass


def diag_dump(folder):
    with open(os.path.join(folder, "identity")) as f:
        role, network = f.read().split()
    r = subprocess.run(unlock_args([EXE, "--data-dir", folder, "--role", role, "--network", network,
                                    "--no-chain", "--test-diag-dump"]), capture_output=True, text=True, timeout=120)
    return r.returncode, [json.loads(l[len("diag-entry "):]) for l in r.stdout.splitlines()
                          if l.startswith("diag-entry ")]


def main():
    check = Checks()
    srv = Quiet(("127.0.0.1", 0), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    url = "http://127.0.0.1:%d" % srv.server_address[1]
    d = os.path.join(WORK, "host")
    os.makedirs(d, mode=0o700)
    h = Proc("host", [EXE, "--data-dir", d, "--role", "host", "--name", "host", "--no-interface",
                      "--chain-url", url, "--chain-poll-ms", "200", "--test-engines", "1", "--test-commands",
                      "--listen", "127.0.0.1:0", "--diagnostics=on"], LOGS, stdin=True)
    try:
        check(h.wait_for(r" ready incarnation=") is not None, "the host is up with the mode on")
        h.send(cmd(TE_WATCH, area(A), (12, bytes.fromhex(TX_A)[::-1]), (14, struct.pack(">I", 2))))
        h.send(cmd(TE_WATCH_OUTPOINT, area(A), (12, bytes.fromhex(TX_A)[::-1]), (14, struct.pack(">I", 0)),
                   (16, struct.pack(">I", 1))))
        check(h.wait_for(r"node-log test-chain area=0x7e57 kind=2 conf=1 height=329438", timeout=30) is not None,
              "the transaction confirmed once, in 329438")
        mk = h.mark()
        state["tip"] = 329439
        check(h.wait_for(r"node-log test-chain area=0x7e57 kind=5 conf=1 height=329439", timeout=30, start=mk)
              is not None, "output 0 spent at the next block")
        # Three broadcasts: the recorded transaction (the stub refuses it), bytes that are not one,
        # and a package whose two parts are not transactions.
        mk = h.mark()
        h.send("chain-broadcast " + data("tx_a_hex.txt").decode())
        h.send("chain-broadcast 01020304")
        h.send("chain-package 0102030405 2")
        check(h.wait_for(r"package-refused len=5", timeout=30, start=mk) is not None and
              h.wait_for(r"chain-broadcast-result txid=%s outcome=refused" % TX_A, timeout=30, start=mk) is not None,
              "the three broadcasts are answered")
        # The servers fail for a while, then answer again.
        mk = h.mark()
        state["fail"] = True
        check(h.wait_for(r"chain-sources (?!ok)", timeout=30, start=mk) is not None, "the servers fail")
        mk = h.mark()
        state["fail"] = False
        check(h.wait_for(r"chain-sources ok", timeout=30, start=mk) is not None, "the servers answer again")
        time.sleep(1.0)
        with lock:
            state["hold"] = True
        time.sleep(1.0)  # whatever was in flight is answered; the rest is held
        h.p.send_signal(signal.SIGTERM)
        check(h.exit_code(20) == 0, "the host stops cleanly with a request held")
    finally:
        release.set()
        kill_all([h])
    code, entries = diag_dump(d)
    check(code == 0 and entries, "the trace reads back (%d entries)" % len(entries))
    with lock:
        answered = list(state["answered"])
        held = state["held"]
    with open(os.path.join(WORK, "entries.json"), "w") as f:
        json.dump({"entries": entries, "answered": answered, "held": held}, f, indent=1)

    # 1. chain.http against the stub
    http_e = [e for e in entries if e["type"] == "chain.http"]
    with_status = collections.Counter((e["op"], e["http"]) for e in http_e if "http" in e)
    served = collections.Counter(answered)
    # The chain open's requests come before the writer starts; they are kept
    # and written when it does, so none is missing.
    # A body larger than the request's buffer is too_large: the transport stops
    # reading, so no status is known; each such answer is one too_large entry.
    big = collections.Counter(e["op"] for e in http_e if e["result"] == "too_large")
    missing = served - with_status
    check(collections.Counter(op for op, _ in missing.elements()) == big,
          "1: every answer with no status is one too_large entry of its endpoint (%s; %s)" % (dict(missing), dict(big)))
    with_status.update(missing)
    check(served and with_status == served,
          "1: every answered request is one chain.http with its endpoint and status, the chain open's "
          "included (%d served; extra %s; missing %s)"
          % (len(answered), dict(with_status - served), dict(served - with_status)))
    # what each request was about, from the stub's own paths; the server and the call number
    answered_s = collections.Counter((e["op"], subject_in(e)) for e in http_e
                                     if "http" in e or e["result"] == "too_large")
    with lock:
        subs = collections.Counter((op, sj) for op, _, sj in state["subjects"])
    check(answered_s == subs and any(sj for _, sj in subs),
          "1: each answered request's subject is what its path names (extra %s; missing %s)"
          % (dict(answered_s - subs), dict(subs - answered_s)))
    check(all(e.get("server") == 0 for e in http_e if e["client"] == "chain"),
          "1: every chain request is server 0, the one given")
    for cl in ("chain", "wallet"):
        calls = [e["call"] for e in http_e if e["client"] == cl]
        check(len(calls) == len(set(calls)), "1: every %s request a call number of its own (%d)" % (cl, len(calls)))
    no_status = [e for e in http_e if "http" not in e]
    check(len(no_status) >= held and all(e["result"] != "ok" for e in no_status),
          "1: every held request is an entry with no status and a failed result (%d, %d held)"
          % (len(no_status), held))
    check({e["op"] for e in http_e} >= {"tip_height", "block_header", "tx_status"},
          "1: the endpoints are told apart (%s)" % sorted({e["op"] for e in http_e}))

    # 2. chain.report: one root per event the engine saw, causing its step
    # the chain events the node got: the test engine's (it logs each) and the broadcast results
    logged = h.count(r"node-log test-chain area=0x7e57 ") + h.count(r"chain-broadcast-result ")
    reports = [e for e in entries if e["type"] == "chain.report"]
    rseq = {e["seq"] for e in reports}
    csteps = [e for e in entries if e["type"] == "engine.step_begin" and e.get("event") == "chain"]
    check(logged > 0 and len(reports) == logged == len(csteps),
          "2: one chain.report per chain event the node got, one step each (%d logged, %d reports, %d steps)"
          % (logged, len(reports), len(csteps)))
    check(all("cause" not in e for e in reports), "2: every chain.report is a root")
    check(all(e.get("cause") in rseq for e in csteps) and len({e.get("cause") for e in csteps}) == len(csteps),
          "2: every chain step is caused by its own chain.report")

    sp = [(e.get("txid"), e.get("outpoint"), e.get("spent_by"), e.get("confirmations"), e.get("height"))
          for e in reports if e["report"] == "outpoint_spent"]
    check(sp == [(None, TX_A + ":0", TX_SP, 1, 329439)],
          "2: the spend is reported with the outpoint and its spender as spent_by (%s)" % sp)

    # 3. chain.watch
    bys = {e["seq"]: e for e in entries}
    watches = [e for e in entries if e["type"] == "chain.watch"]
    ops = sorted(e["op"] for e in watches)
    check(ops == ["watch_outpoint", "watch_tx"] and all(e["outcome"] == "queued" for e in watches) and
          [e.get("depth") for e in watches if e["op"] == "watch_tx"] == [2],
          "3: the two watches, queued, the transaction's at depth 2 (%s)" %
          [(e["op"], e["outcome"], e.get("depth")) for e in watches])
    check(all(bys.get(e.get("cause"), {}).get("type") == "runner.carry" for e in watches),
          "3: each watch is caused by the runner.carry of its action")

    # 5. chain.tip: the tip the open read, then each tip and each change of the servers' state, as logged
    want, st, cur = [(329438, HASH[329438], "ok")], "ok", 329438
    for m in re.finditer(r"chain-tip height=(\d+)|chain-sources (\S+)", "\n".join(h.lines)):
        if m.group(1):
            cur = int(m.group(1))
            want.append((cur, HASH[cur], st))
        elif m.group(2).replace("-", "_") != st:
            st = m.group(2).replace("-", "_")
            want.append((cur, HASH[cur], st))
    got = [(e["height"], e.get("hash"), e["state"]) for e in entries if e["type"] == "chain.tip"]
    check(got == want and len(want) >= 4 and any(x[2] != "ok" for x in want),
          "5: chain.tip is the open's tip, each new tip and each change of state, in order (%s; want %s)"
          % (got, want))
    check(all("cause" not in e for e in entries if e["type"] == "chain.tip"), "5: every chain.tip is a root")
    check(not [e for e in entries if e["type"] == "chain.reorg"], "5: no chain.reorg where the chain did not reorganise")

    # 7. chain.broadcast: one per hand-over, with its size and vsize (Core: 163 for the recorded one)
    bc = [(e.get("txid"), e.get("child_txid"), e["size"], e.get("vsize"), e["outcome"])
          for e in entries if e["type"] == "chain.broadcast"]
    check(bc == [(TX_A, None, 244, 163, "queued"), (None, None, 4, None, "refused"), (None, None, 5, None, "refused")],
          "7: one chain.broadcast per hand-over: the transaction queued with its vsize, both malformed refused (%s)"
          % bc)

    # 4. no address or path
    text = "\n".join(json.dumps(e) for e in http_e)
    port = str(srv.server_address[1])
    check(http_e and "127.0.0.1" not in text and ":" + port not in text and "/tx/" not in text and
          "blocks/tip" not in text and "block-height" not in text,
          "4: no URL, host, port or path in chain.http")
    srv.shutdown()
    return check.result("program_diag_chain", LOGS)


if __name__ == "__main__":
    sys.exit(main())
