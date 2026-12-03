#!/usr/bin/env python3
"""program_wallet_address (local-api.md 18; storage-encryption.md 10.5): the
host's receive addresses and coins through the local API, on a real Bitcoin
Core regtest node.

    python3 -I wallet_address.py PATH_TO_GAZPACHO_TEST WORK_DIR BITCOIN_BIN_DIR

  1. A host made through the API: POST /wallet/address gives a new address
     each time, a regtest one of the wallet's (never the same twice).
  2. A coin paid to the second address after the start: GET /wallet shows it
     after POST /wallet/refresh, without a restart.
  3. A coin paid to the first address and mined, nothing asked: GET /wallet
     shows it after the new block, without a restart.
  4. The host stopped and started again on its folder: the receive mark is
     read back, and the next address is none of the earlier ones.
  5. A member's wallet has no wallet port in Slice 1: 501 not_in_this_release.
Exits 77 (skipped) without bitcoind. Standard library only, and regtest_kit."""
import http.client
import json
import os
import re
import socket
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import regtest_kit  # noqa: E402

FAILS = []
PASS = "wallet address test passphrase, test only"


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what, flush=True)
    if not cond:
        FAILS.append(what)
    return cond


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Party:
    def __init__(self, exe, work, name, role, extra):
        self.name, self.dir = name, os.path.join(work, name)
        self.data = os.path.join(self.dir, "d")
        os.makedirs(self.data, mode=0o700)
        self.port = free_port()
        self.origin = "http://127.0.0.1:%d" % self.port
        self.argv = [exe, "--data-dir", self.data, "--role", role, "--name", name, "--interface-port", str(self.port),
                     "--test-engines", "0", "--test-kdf-floor"] + extra
        self.lines, self.proc, self.session, self.runs = [], None, None, 0
        self.cv = threading.Condition()

    def start(self):
        self.runs += 1
        self.lines = []
        log = open(os.path.join(self.dir, "out-%d.log" % self.runs), "w")
        env = dict(os.environ, XDG_RUNTIME_DIR=self.dir)
        # the wallet is made through the API here, not from CTest's passphrase file
        env.pop("GZP_TEST_PASSPHRASE_FILE", None)
        self.proc = subprocess.Popen(self.argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)

        def reader():
            for ln in self.proc.stdout:
                log.write(ln)
                log.flush()
                with self.cv:
                    self.lines.append(ln.rstrip("\n"))
                    self.cv.notify_all()
            log.close()
        threading.Thread(target=reader, daemon=True).start()
        m = self.until(r"interface listening http://127\.0\.0\.1:%d/|interface refused port=" % self.port, 60)
        if m and "refused" in m.group(0):
            # no SO_REUSEADDR on the interface port (local-api.md 3.1): after a stop it can stay
            # taken for up to a minute; started again after that
            self.stop()
            time.sleep(65)
            self.runs -= 1
            return self.start()
        return m

    def until(self, pattern, timeout):
        rx, end = re.compile(pattern), time.time() + timeout
        with self.cv:
            while True:
                for ln in self.lines:
                    m = rx.search(ln)
                    if m:
                        return m
                if time.time() > end:
                    return None
                self.cv.wait(0.5)

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(timeout=30)
            except subprocess.TimeoutExpired:
                self.proc.kill()

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=60)
        h = {"Origin": self.origin, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors", "Sec-Fetch-Dest": "empty"}
        data = None
        if body is not None:
            data = json.dumps(body)
            h["Content-Type"] = "application/json"
        if self.session:
            h["X-Gazpacho-Session"] = self.session
        c.request(method, "/api/v1" + path, body=data, headers=h)
        r = c.getresponse()
        raw = r.read()
        c.close()
        try:
            return r.status, json.loads(raw) if raw else None
        except ValueError:
            return r.status, None

    def first_run(self):
        with open(os.path.join(self.data, "first-run.html")) as f:
            tok = re.search(r"#start=([A-Za-z0-9_-]{43})", f.read()).group(1)
        s, j = self.call("POST", "/session/start", {"start_token": tok})
        self.session = j["session"] if s == 200 else None
        s1, j1 = self.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": PASS, "confirm_passphrase": PASS})
        s2, j2 = self.call("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
        print("%s: first run answered %d, %d %s, %d %s" % (self.name, s, s1, (j1 or {}).get("code"), s2, (j2 or {}).get("code")))
        return s == 200 and s1 == 200 and s2 == 200

    def sign_in(self):
        self.session = None
        for _ in range(10):
            s, j = self.call("POST", "/session", {"passphrase": PASS})
            if s == 429:
                time.sleep(j["params"]["retry_after_s"] + 0.1)
                continue
            if s == 200:
                self.session = j["session"]
            return s == 200
        return False

    def free_sat(self):
        s, j = self.call("GET", "/wallet")
        return j["free_sat"] if s == 200 else None


def wait(cond, timeout, step=1.0):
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
    if os.path.exists(work):
        subprocess.run(["rm", "-rf", work], check=True)
    os.makedirs(work)
    node = regtest_kit.Node(bindir, work, "bitcoind", listen=False)
    shim = parties = None
    try:
        shim = regtest_kit.Shim(node, log=os.path.join(work, "esplora.log"))
        node.cli("createwallet", "miner")
        miner = node.cli("-rpcwallet=miner", "getnewaddress")
        node.cli("generatetoaddress", "101", miner)

        def pay(addr, sat):
            node.cli("-rpcwallet=miner", "-named", "sendtoaddress", "address=" + addr, "amount=%.8f" % (sat / 1e8),
                     "fee_rate=0.1")
            node.cli("generatetoaddress", "1", miner)

        chain = ["--test-regtest", "--chain-url", shim.url, "--chain-poll-ms", "250"]
        listen = free_port()
        host = Party(exe, work, "host", "host", chain + ["--listen", "127.0.0.1:%d" % listen])
        parties = [host]
        check(host.start() is not None, "the host starts on regtest")
        check(host.first_run(), "its wallet is made through the API")
        check(host.until(r"wallet-receive-mark mark=0 missing=0", 30) is not None,
              "a new wallet's receive mark is kept at set-up: 0")
        check(host.until(r"wallet-coins count=0 ", 60) is not None, "its first coin list: no coin")
        given = []
        for i in range(2):
            s, j = host.call("POST", "/wallet/address", {})
            a = (j or {}).get("address", "")
            check(s == 200 and re.fullmatch(r"bcrt1p[a-z0-9]{58}", a) is not None, "address %d: a regtest taproot address" % (i + 1))
            given.append(a)
        check(len(set(given)) == 2, "two addresses, two different ones")
        check(host.until(r"wallet-address index=1 ", 5) is not None, "the second is receive index 1, its mark kept first")
        check(host.free_sat() == 0, "GET /wallet: nothing free yet")

        pay(given[1], 150000)
        s, j = host.call("POST", "/wallet/refresh", {})
        check(s == 202 and (j or {}).get("reading") is True, "POST /wallet/refresh: 202, a read under way")
        check(wait(lambda: host.free_sat() == 150000, 60), "a coin paid after the start shows after the refresh, no restart")

        pay(given[0], 50000)   # mined: a new block, and nothing asked
        check(wait(lambda: host.free_sat() == 200000, 60), "a coin paid and mined shows after the new block, no restart")
        s, j = host.call("GET", "/wallet")
        coins = (j or {}).get("coins", [])
        check(s == 200 and len(coins) == 2 and all(c["confirmations"] >= 1 and c["held_for"] is None for c in coins),
              "GET /wallet lists the two coins, confirmed, held for nothing")
        sent = {t["txid"] for t in node.cli("-rpcwallet=miner", "listtransactions", "*", "500")}
        check(all(c["txid"] in sent for c in coins), "their txids as the node shows them")

        host.stop()
        check(host.start() is not None, "the host starts again on its folder")
        check(host.sign_in(), "and is signed in")
        check(host.until(r"wallet-receive-mark mark=2 missing=0", 30) is not None, "the receive mark is read back: 2")
        s, j = host.call("POST", "/wallet/address", {})
        a = (j or {}).get("address", "")
        check(s == 200 and a and a not in given, "after the restart, a third address, none of the earlier ones")
        check(host.until(r"wallet-address index=2 ", 5) is not None, "receive index 2")
        check(not any(g in ln for g in given + [a] for ln in host.lines if "wallet-address" in ln),
              "the program's output names the index, never the address it gave")

        hk = host.until(r"host key=([0-9a-f]{66})", 30)
        member = Party(exe, work, "m1", "member",
                       chain + ["--connect", "%s@127.0.0.1:%d" % (hk.group(1) if hk else "00" * 33, listen)])
        parties.append(member)
        check(member.start() is not None and member.first_run(), "a member's wallet is made through the API")
        s, j = member.call("POST", "/wallet/address", {})
        check(s == 501 and (j or {}).get("code") == "not_in_this_release", "a member: 501 not_in_this_release")
        for p in parties:
            text = "\n".join(p.lines)
            check(not re.search(r"node-error|repair|fatal", text, re.I), "%s: no node-error, repair or fatal line" % p.name)
    finally:
        for p in parties or []:
            p.stop()
        if shim:
            shim.proc.terminate()
        node.stop()
    print("program_wallet_address: %s (%d failed)" % ("PASS" if not FAILS else "FAIL", len(FAILS)))
    return 0 if not FAILS else 1


if __name__ == "__main__":
    sys.exit(main())
