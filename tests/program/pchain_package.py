#!/usr/bin/env python3
"""BROADCAST_PACKAGE through the chain adapter (core/gazpacho action.h,
PACKAGES; the review of #104, M6).

    pchain_package.py TEST_PCHAIN_PACKAGE

Serves a local Esplora stub (plain HTTP on 127.0.0.1, which ports/chain
allows) with the recorded signet blocks, and runs the driver three times:

  1. a server with a package endpoint: one POST to it, no POST /tx, and two
     results, the parent's first, both accepted;
  2. a server without one (404 on both package paths): the fallback, two
     POST /tx, the parent first, and two results, both accepted;
  3. a server whose package endpoint refuses the pair: no fallback (the
     endpoint exists), two results, both refused, each refusal classed from
     the transactions' own words (B0-1 fix round 3, revkp3a M1): a fee
     refusal is class 1 (fee), though the pair's message is "transaction
     failed"; also Bitcoin Core 29.2's own answers, as captured on regtest
     (the relay floor, a package replacement paying too little) and a child
     refused against a sibling while its parent is taken;
  2c. the fallback's lone parent refused for its fee: class 4 (other), not
     the child's fee (revkp3b M3).

Standard library only."""
import http.server
import json
import os
import subprocess
import sys
import threading
import time

EXE = sys.argv[1]
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "ports", "chain", "tests", "data")
GENESIS_SIGNET = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
TX_A = "8690387a65262437580d45b77f1cb0792faff46cecb72c5ee22390e5193a6c9a"
TX_SP = "ee18add119d09dc5b01cde93367391947495b656c30c5935cbde8374aa9d944b"


def data(name):
    with open(os.path.join(DATA, name), "rb") as f:
        return f.read().strip().decode()


HASH = {h: data("block_hash_%d.txt" % h) for h in (329437, 329438, 329439)}
HEADER = {HASH[h]: data("header_%d.txt" % h) for h in HASH}
TIP = 329438
PARENT, CHILD = data("tx_a_hex.txt"), data("tx_spender_hex.txt")
FIRST = data("tx_b_hex.txt")
TX_B = "a8f29683fcf6687b0944580cca8ee91b44c7ce3fa79fddcafc3c33334e5f411f"
MODE = {"m": "package"}
# A package refused: the pair's message and each transaction's own error (None: taken), as Esplora passes on
# Bitcoin Core's answer. "core292-floor" and "core292-rbf" are Bitcoin Core 29.2's own words, captured on regtest
# (revkp3a): the anchor-only package under a 5 sat/vB relay floor (R-B0-1), and under the host's pinned leaf
# transaction (RD2-15f (ii)); "sibling": the parent taken, the child refused against a sibling on its P2A.
REFUSALS = {
    "refuse": ("transaction failed", ["min relay fee not met", "min relay fee not met"]),
    "core292-floor": ("transaction failed", ["min relay fee not met, 13 < 620", "min relay fee not met, 253 < 945"]),
    "core292-rbf": ("package RBF failed: insufficient anti-DoS fees, rejecting replacement "
                    "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0, less fees than conflicting "
                    "txs; 0.00000253 < 0.00009517",
                    ["insufficient fee, rejecting replacement "
                     "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0, less fees than conflicting "
                     "txs; 0.00000253 < 0.00009517", "bad-txns-inputs-missingorspent"]),
    "sibling": ("transaction failed", [None, "insufficient fee, rejecting replacement "
                                             "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0; new "
                                             "feerate 0.00002000 BTC/kvB <= old feerate 0.00009000 BTC/kvB"]),
    "nonfinal": ("transaction failed", ["non-BIP68-final", "bad-txns-inputs-missingorspent"]),
}
posts = []
lock = threading.Lock()
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, status, body, ctype="text/plain"):
        b = body.encode()
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_GET(self):
        p = self.path
        if p == "/blocks/tip/height":
            return self.reply(200, str(TIP))
        if p == "/block-height/0":
            return self.reply(200, GENESIS_SIGNET)
        if p.startswith("/block-height/") and p.rsplit("/", 1)[1].isdigit():
            h = int(p.rsplit("/", 1)[1])
            if h in HASH and h <= TIP:
                return self.reply(200, HASH[h])
        if p.startswith("/block/") and p.endswith("/header") and p[7:71] in HEADER:
            return self.reply(200, HEADER[p[7:71]])
        self.reply(404, "Not Found")

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(n).decode()
        p = self.path
        with lock:
            posts.append((p, body))
        if p == "/tx":
            b = body.strip()
            if b == FIRST:                      # an earlier broadcast that holds a job slot a while
                time.sleep(1.5)
                return self.reply(200, TX_B)
            if MODE["m"] == "refuse_alone":
                return self.reply(400, "sendrawtransaction RPC error: {\"code\":-26,\"message\":\"min relay fee not met\"}"
                                  if b == PARENT else
                                  "sendrawtransaction RPC error: {\"code\":-25,\"message\":\"bad-txns-inputs-missingorspent\"}")
            txid = {PARENT: TX_A, CHILD: TX_SP}.get(b)
            return self.reply(200, txid) if txid else self.reply(400, "bad tx")
        if p in ("/txs/package", "/v1/txs/package"):
            if MODE["m"] in ("none", "refuse_alone"):
                return self.reply(404, "Not Found")
            if json.loads(body) != [PARENT, CHILD]:
                return self.reply(400, "unexpected package")
            if MODE["m"] in REFUSALS:
                # as the real servers' electrs writes it: absent fields null
                msg, errs = REFUSALS[MODE["m"]]
                res = {t: {"txid": t, "other-wtxid": None, "vsize": None if e else 61, "fees": None,
                           "error": e} for t, e in zip((TX_A, TX_SP), errs)}
                return self.reply(200, json.dumps({"package_msg": msg, "tx-results": res,
                                                    "replaced-transactions": []}), "application/json")
            res = {t: {"txid": t, "other-wtxid": None, "vsize": 61,
                       "fees": {"base": 2.4e-6, "effective-feerate": None, "effective-includes": None},
                       "error": None} for t in (TX_A, TX_SP)}
            return self.reply(200, json.dumps({"package_msg": "success", "tx-results": res,
                                                "replaced-transactions": []}), "application/json")
        self.reply(404, "Not Found")


srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
url = "http://127.0.0.1:%d" % srv.server_address[1]


def run(mode, first=False, repeat=0):
    MODE["m"] = mode
    with lock:
        del posts[:]
    extra = [FIRST] if first else (["x%d" % repeat] if repeat else [])
    p = subprocess.run([EXE, url, PARENT, CHILD] + extra, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       timeout=240, text=True, errors="replace")
    res = [l.split() for l in p.stdout.splitlines() if l.startswith("result ")]
    res = [(r[1][5:], int(r[2][8:])) for r in res]
    with lock:
        paths = [q for q, _ in posts]
        bodies = [b for q, b in posts if q == "/tx" and b != FIRST]
    return p.returncode, res, paths, bodies, p.stdout


rc, res, paths, bodies, out = run("package")
check(rc == 0, "1: the driver ran")
check(paths == ["/txs/package"], "1: one package POST, nothing else: %r" % paths)
check(res == [(TX_A, 1), (TX_SP, 1)], "1: two results, the parent's first, both accepted: %r" % res)

rc, res, paths, bodies, out = run("none")
check(rc == 0, "2: the driver ran")
check(paths[:2] == ["/txs/package", "/v1/txs/package"] and paths[2:] == ["/tx", "/tx"],
      "2: both package paths absent, then two broadcasts: %r" % paths)
check(bodies == [PARENT, CHILD], "2: the parent first, then the child")
check(res == [(TX_A, 1), (TX_SP, 1)], "2: two results, the parent's first, both accepted: %r" % res)
check("package-fallback" in out, "2: the fallback is written to the output")

# The review of #130, M-a: an earlier broadcast holds the worker's first job
# slot while the fallback starts, and frees it; the child still goes after the
# parent, and only once the parent's result is in. No sorting anywhere.
rc, res, paths, bodies, out = run("none", first=True)
check(rc == 0, "2b: the driver ran")
check(bodies == [PARENT, CHILD], "2b: the parent posted first, then the child: %r" % bodies)
res2 = [r for r in res if r[0] != TX_B]
check(res2 == [(TX_A, 1), (TX_SP, 1)], "2b: the parent's result first: %r" % res)
lines = out.splitlines()
pr = [i for i, l in enumerate(lines) if "chain-broadcast-result txid=%s" % TX_A in l]
cq = [i for i, l in enumerate(lines) if "broadcast-queued" in l and TX_SP in l]
check(pr and cq and cq[0] > pr[0], "2b: the child queued only after the parent's result")

# The parent refused alone (below the server's relay minimum): its result
# says so, with the server's reason, and so does the child's.
rc, res, paths, bodies, out = run("refuse_alone")
check(rc == 0, "2c: the driver ran")
# L-1 of the review of #130: a child is not sent after its parent was
# refused alone; its result is a refusal all the same (two results).
check(bodies == [PARENT], "2c: the parent only, no child after its refusal: %r" % bodies)
check(res == [(TX_A, 2), (TX_SP, 2)], "2c: both refused, the parent's first: %r" % res)
check("not sent: the parent was refused" in out, "2c: the child's refusal says why")
classes = [l.split("class=")[1].split()[0] for l in out.splitlines() if "chain-refusal-class class=" in l]
check(classes == ["4", "4"], "2c: the lone parent's fee refusal reaches the node as other, and the child's: %r" % classes)
check("chain-refusal-fallback-parent" in out, "2c: the fallback's parent is named")
check("outcome=refused reason=" in out and "min relay fee not met" in out,
      "2c: the refusal and the server's reason are written")

rc, res, paths, bodies, out = run("refuse")
check(rc == 0, "3: the driver ran")
check("/tx" not in paths, "3: no fallback when the endpoint answered: %r" % paths)
check(res == [(TX_A, 2), (TX_SP, 2)], "3: two results, the parent's first, both refused: %r" % res)
classes = [l.split("class=")[1].split()[0] for l in out.splitlines() if "chain-refusal-class class=" in l]
check(classes == ["1", "1"], "3: a fee refusal under \"transaction failed\" is class 1 (fee): %r" % classes)

for mode, want_res, want_cls in (("core292-floor", [(TX_A, 2), (TX_SP, 2)], ["1", "1"]),
                                 ("core292-rbf", [(TX_A, 2), (TX_SP, 2)], ["1", "1"]),
                                 ("sibling", [(TX_A, 1), (TX_SP, 2)], ["1"]),
                                 ("nonfinal", [(TX_A, 2), (TX_SP, 2)], ["2", "2"])):
    rc, res, paths, bodies, out = run(mode)
    check(rc == 0 and "/tx" not in paths, "3 %s: the driver ran, no fallback" % mode)
    check(res == want_res, "3 %s: the results: %r" % (mode, res))
    classes = [l.split("class=")[1].split()[0] for l in out.splitlines() if "chain-refusal-class class=" in l]
    check(classes == want_cls, "3 %s: the classes %r, want %r" % (mode, classes, want_cls))

# L-b of the review of #130: more packages at once than the worker holds
# (16) wait their turn instead of stopping the program; every one of them
# gets its two results.
rc, res, paths, bodies, out = run("package", repeat=20)
check(rc == 0, "4: the driver ran")
check(len(res) == 40 and res[0::2] == [(TX_A, 1)] * 20 and res[1::2] == [(TX_SP, 1)] * 20,
      "4: twenty packages, forty results, each parent's before its child's: %d" % len(res))
check("chain-package-full" not in out, "4: no package table full")

srv.shutdown()
if failures:
    print("FAILED: %d" % len(failures))
    sys.exit(1)
print("PASS")
