#!/usr/bin/env python3
"""program_recover_api (spec/local-api.md 15.6; P5 build step 6, TENTATIVE
2026-12-08): the host's recovery through the local API, on a real Bitcoin
Core regtest node.

    python3 -I recover_api.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

A host and three AUTO members fund a factory as program_slice1 does, and it
goes Live; the members stop. The host runs with its interface; {id} is its
hosted lobby's id.

  0. The host restarts with its chain server dropping every spend lookup:
     the preview is refused chain_in_doubt (reason engine) and nothing
     is taken or started. Once the server answers, the engine's tip is
     synced before the live-funding guard's watch of the funding (its
     block about 160 below the tip, linked a few headers a pass) has its
     answer: that watch is told pending and holds back no other engine.
  1. POST .../recover/preview: the root kickoff's txid (the tool's), the
     sweep of the root outputs at their timeout, paying the index the take
     would use now (not taken: reserved false); back_sat + fees_sat +
     left_on_chain_sat + held = the factory's amount.
  2. A stale preview is refused: an address handed out after it (the receive
     mark moved) -> preview_expired, and nothing starts; the next preview
     shows the next index. A spent preview id is refused too.
  3. The echo: a wrong confirm_back_sat -> confirm_mismatch; a wrong
     passphrase -> wrong_passphrase; nothing starts.
  4. The confirm -> 202 with recover_progress (started_by host); the kickoff
     sent has the preview's txid; a second preview -> not_yet.
  5. One block below the timeout no sweep; at it the sweep sent has the
     preview's txid, pays its out_sat to its address at its fee.
  6. GET .../recover: the steps, done once the sweep is mined.
  7. The funding's watch, put off in 0, has its answer once linked.
Exits 77 (skipped) without bitcoind.
"""
import http.client
import json
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import passphrase_file, kill_all, TEST_PASSPHRASE  # noqa: E402
import slice1  # noqa: E402
from lobby import started, state, free_port  # noqa: E402

check = slice1.check
TICK = ("--test-sign-tick-ms", "100")


class ApiWorld(slice1.ChainWorld):
    """The host with its interface on (the other parties as ChainWorld has them)."""

    def __init__(self, exe, work, name, rt):
        super().__init__(exe, work, name, rt)
        self.api_port = None

    def args(self, who, role):
        a = super().args(who, role)
        if role == "host" and self.api_port:
            a[a.index("--no-interface")] = "--interface-port"
            a.insert(a.index("--interface-port") + 1, str(self.api_port))
        return a


class Api:
    def __init__(self, port):
        self.port, self.session = port, None

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=60)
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
        raw = r.read()
        c.close()
        try:
            return r.status, json.loads(raw) if raw else None
        except ValueError:
            print("     (not JSON: %r)" % raw[:300])
            return r.status, None

    def pcall(self, method, path, body):
        for _ in range(5):
            st, j = self.call(method, path, body)
            ra = ((j or {}).get("params") or {}).get("retry_after_s")
            if st != 429 or ra is None:
                return st, j
            time.sleep(ra + 0.1)
        return st, j

    def sign_in(self):
        st, j = self.pcall("POST", "/session", {"passphrase": TEST_PASSPHRASE})
        self.session = (j or {}).get("session") if st == 200 else None
        return st == 200


def tool(w, folder, height):
    a = slice1.ChainWorld.args(w, "host", "host")
    a[a.index("--data-dir") + 1] = folder
    a += ["--test-sweep", str(height), "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"]
    r = subprocess.run(a, capture_output=True, text=True, timeout=120)
    kv = lambda l: dict(x.split("=", 1) for x in l.split()[1:] if "=" in x)
    lines = r.stdout.splitlines()
    return [kv(l) for l in lines if l.startswith("sweep-round")], [kv(l) for l in lines if l.startswith("sweep-tree")]


def mine_to(rt, height):
    while rt.cli("getblockcount") < height:
        rt.mine(min(50, height - rt.cli("getblockcount")))


def in_mempool(rt, txid):
    try:
        rt.cli("getmempoolentry", txid)
        return True
    except RuntimeError:
        return False


def wait(cond, timeout, step=0.5):
    end = time.time() + timeout
    while time.time() < end:
        if cond():
            return True
        time.sleep(step)
    return False


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    w = ApiWorld(exe, work, "recapi", rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "the host's first receive address"):
            return check.result("program_recover_api", work)
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "the host starts, its coin found")
        t = slice1.Terms(w.hkey, 900, lifetime=144)
        w.open(h, t)
        ms = [w.member(n, "--member-signing", "auto", *TICK) for n in ("m1", "m2", "m3")]
        for m in ms:
            w.join(m, t)
        check(state(h, t, "host", slice1.FUNDING, timeout=300), "the round is signed: Funding")
        check(slice1.bury(rt, [h] + ms, t), "the factory goes Live")
        pm = h.wait_for(r"exit-planned scope=\w+ auto_from=(\d+)", timeout=30)
        lm = h.wait_for(r"view kind=\d+ id=(lob_[0-9a-f]+)", timeout=10)
        auto = int(pm.group(1)) if pm else None
        lob = lm.group(1) if lm else None
        w.stop()
        if not check(auto is not None and lob is not None, "planned (auto_from=%s), hosted lobby %s" % (auto, lob)):
            return check.result("program_recover_api", work)
        copy = os.path.join(w.work, "host-copy")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(os.path.join(w.work, "host"), copy, symlinks=True)
        rounds, tree_l = tool(w, copy, rt.cli("getblockcount"))
        tree = {int(x["node"]): x for x in tree_l}
        root = tree.get(0)
        kids = [x for x in tree_l if x["parent"] == "0"]
        if not check(rounds and root is not None and kids, "the tool reads the tree"):
            return check.result("program_recover_api", work)
        amount = int(rounds[0]["amount"])
        lock = max(int(x["cltv"]) for x in kids)
        root_disp = {root["txid"], bytes.fromhex(root["txid"])[::-1].hex()}

        # The host alone, with its interface, below the automatic start, its chain server dropping every spend
        # lookup (the look-alike's drop_paths) while its tip still answers: no watcher pass can end, so the chain
        # view really is in doubt.
        mine_to(rt, auto - 4)
        tip0 = rt.cli("getblockcount")
        w.api_port = free_port()
        rt.shim.control(drop_paths=["/outspend"])
        h = w.host(*TICK)
        check(started(h) and h.wait_for(r"interface listening", timeout=90) is not None, "the host starts with its interface")
        check(h.wait_for(r"exit-hold-ok nodes=%d pin=none" % len(tree), timeout=60) is not None, "its signer holds the tree")
        api = Api(w.api_port)
        check(api.sign_in(), "signed in")
        base = "/host/factories/fac_%s/recover" % lob[4:]

        # 0. In doubt: no synced tip yet, so the preview is refused and nothing is taken or started.
        st, p = api.call("POST", base + "/preview", {})
        check(st == 409 and (p or {}).get("code") == "chain_in_doubt" and ((p or {}).get("params") or {}).get("reason") == "engine"
              and h.count(r"chain-tip-synced ") == 0,
              "in doubt, the preview is refused: %s %s %s" % (st, (p or {}).get("code"), (p or {}).get("params")))
        check(h.count(r"recover-preview ") == 0 and h.count(r"host_recovery_started") == 0, "no preview made, nothing started")
        rt.shim.control(drop_paths=None)

        # The funding's own watch (the live-funding guard's, spec/exit.md C-9) answers only once the watcher has
        # linked its block, about 160 below the tip at the server's pace; the engine's synced tip waits for none
        # of that (the watch is told pending), so the preview works first.
        fm = h.wait_for(r"kind=funded .*txid=([0-9a-f]{64})", timeout=10)
        fund = fm.group(1) if fm else None
        fund_rx = "(%s|%s)" % (fund, bytes.fromhex(fund)[::-1].hex()) if fund else "-"
        check(fund is not None and h.wait_for(r"chain-tip-synced height=%d\b" % tip0, timeout=120) is not None and
              h.wait_for(r"wallet-coins count=", timeout=60) is not None,
              "back from doubt: the tip %d synced, the wallet has read the chain" % tip0)

        # 1. The preview.
        st, p = api.call("POST", base + "/preview", {})
        check(st == 200 and p and p.get("preview_id", "").startswith("pv_"), "a preview (%s %s %s)" % (st, (p or {}).get("code"), (p or {}).get("params")))
        if st != 200:
            return check.result("program_recover_api", work)
        i_pv = h.index_of(r"api POST /api/v1/host/factories/\{fac\}/recover/preview 200 ", timeout=10)
        i_fs, _ = h.find(r"chain-synced tx=%s" % fund_rx)
        check(h.count(r"chain-watch-pending tx=%s" % fund_rx) == 1 and i_pv is not None and (i_fs is None or i_fs > i_pv),
              "before the funding's deep watch answered (told pending once; preview at line %s, its answer at %s)" % (i_pv, i_fs))
        pv = p
        txs = pv["transactions"]
        check(len(txs) == 2 and txs[0]["kind"] == "tree" and txs[0]["txid"] in root_disp,
              "first the root kickoff, its txid the tree's")
        sw = txs[1]
        check(sw["kind"] == "sweep" and len(sw["spends"]) == len(kids) and sw["locktime"] == lock and sw["valid_from_tip"] == lock,
              "then one sweep of the %d root outputs, valid from their timeout %d" % (len(kids), lock))
        d1 = pv["destination"]
        check(d1["wallet_index"] == 1 and d1["reserved"] is False, "paying index 1, not taken (reserved false)")
        check(pv["back_sat"] + pv["fees_sat"] + pv["left_on_chain_sat"] + pv["held_sat"] == pv["factory_amount_sat"] == amount,
              "every satoshi: %d = back %d + fees %d + left %d + held %d" % (amount, pv["back_sat"], pv["fees_sat"],
                                                                             pv["left_on_chain_sat"], pv["held_sat"]))
        check(sw["fee_sat"] >= sw["vsize"] * 0.1 and sw["fee_sat"] < sw["vsize"] * 0.1 + 1, "the sweep at 0.1 sat/vB")

        # 2. Stale: an address handed out moves the mark.
        st, a1 = api.call("POST", "/wallet/address", {})
        check(st == 200, "an address handed out (index 1)")
        body = {"request_id": "RecoverStalePv0001", "preview_id": p["preview_id"], "confirm": "recover",
                "confirm_back_sat": pv["back_sat"], "passphrase": TEST_PASSPHRASE}
        st, j = api.pcall("POST", base, body)
        check(st == 409 and (j or {}).get("code") == "preview_expired", "the stale preview is refused: %s %s" % (st, (j or {}).get("code")))
        check(h.count(r"host_recovery_started") == 0 and not in_mempool(rt, sw["txid"]) and
              not any(in_mempool(rt, x) for x in root_disp), "and nothing starts")
        st, p2 = api.call("POST", base + "/preview", {})
        pv2 = p2 or {}
        check(st == 200 and pv2.get("destination", {}).get("wallet_index") == 2 and
              pv2["transactions"][1]["txid"] != sw["txid"], "the next preview pays index 2: another sweep txid")

        # 3. The echo and the passphrase.
        body = {"request_id": "RecoverEchoPv00002", "preview_id": p2["preview_id"], "confirm": "recover",
                "confirm_back_sat": pv2["back_sat"] + 1, "passphrase": TEST_PASSPHRASE}
        st, j = api.pcall("POST", base, body)
        check(st == 409 and (j or {}).get("code") == "confirm_mismatch", "a wrong confirm_back_sat: confirm_mismatch")
        body.update(confirm_back_sat=pv2["back_sat"], passphrase="not the passphrase of this wallet at all")
        st, j = api.pcall("POST", base, body)
        check(st in (401, 403) and (j or {}).get("code") == "wrong_passphrase", "a wrong passphrase: %s %s" % (st, (j or {}).get("code")))
        check(h.count(r"host_recovery_started") == 0, "nothing started")

        # 4. The confirm.
        body.update(request_id="RecoverConfirm0003", passphrase=TEST_PASSPHRASE)
        st, j = api.pcall("POST", base, body)
        check(st == 202 and (j or {}).get("started_by") == "host", "the confirm: 202, recover_progress started_by host (%s %s)"
              % (st, j))
        check(wait(lambda: any(in_mempool(rt, x) for x in root_disp), 60),
              "the kickoff sent is the previewed one (%s)" % pv2["transactions"][0]["txid"])
        st, j = api.pcall("POST", base, dict(body, request_id="RecoverSpentPv0004"))
        check(st == 409 and (j or {}).get("code") == "preview_expired", "the spent preview id again: preview_expired")
        st, j = api.call("POST", base + "/preview", {})
        check(st == 409 and (j or {}).get("code") == "not_yet", "a preview after the start: not_yet")
        rt.mine(1)

        # 5. The sweep: not one block early, then the previewed one.
        sw2 = pv2["transactions"][1]
        mine_to(rt, lock - 1)
        time.sleep(4)
        check(not in_mempool(rt, sw2["txid"]) and h.count(r"exit-sweep-signed ") == 0, "one block below %d, no sweep" % lock)
        rt.mine(1)
        check(wait(lambda: in_mempool(rt, sw2["txid"]), 60), "at %d the sweep sent is the previewed one (%s)" % (lock, sw2["txid"]))
        if in_mempool(rt, sw2["txid"]):
            d = rt.cli("getrawtransaction", sw2["txid"], "1")
            out = round(d["vout"][0]["value"] * 1e8)
            check(len(d["vout"]) == 1 and out == sw2["out_sat"] and d["vout"][0]["scriptPubKey"].get("address") ==
                  pv2["destination"]["address"], "it pays %d sat to the previewed address" % sw2["out_sat"])
            check(sw2["amount_in_sat"] - out == sw2["fee_sat"], "at the previewed fee %d" % sw2["fee_sat"])
        rt.mine(1)

        # 6. Progress.
        def done():
            s, j = api.call("GET", base)
            if not (s == 200 and j.get("done") is True):
                rt.mine(1)   # the end waits for the sweep's burial
                return False
            return True
        check(wait(done, 60), "GET .../recover: done once the sweep is mined")
        st, j = api.call("GET", base)
        check(st == 200 and j.get("ended_how") == "host_timeout_recovered", "ended_how host_timeout_recovered (%s)" % j)
        # 7. The guard's deep watch was only put off: linked at last, it has its answer (no watch left behind).
        t_link = time.time()
        check(h.wait_for(r"chain-synced tx=%s" % fund_rx, timeout=700) is not None,
              "the funding's watch answers once its block is linked (%.0f s more)" % (time.time() - t_link))
        w.clean("the recovery through the API")
    finally:
        w.stop()
        kill_all(w.procs)
        rt.stop()
    return check.result("program_recover_api", work)


if __name__ == "__main__":
    sys.exit(main())
