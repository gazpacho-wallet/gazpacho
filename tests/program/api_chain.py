#!/usr/bin/env python3
"""program_api_chain (spec/local-api.md 20.3.1, D-chainwire-4 to -9): the chain source calls of the program's API.

gazpacho-test runs over its own node and an Electrum server (the fakes of fake_chain.py, as in
chain_sources.py), with its interface on, set up through the API (start token, create, finish-setup), then:

  1. GET /settings/connections: both sources, compared, each answering with the tip height, the cookie named by
     its path only;
  2. a fresh sign-in (PATCH and the key call are kind B, 4.8; the route table's rule is tested in api_server);
  3. PATCH refusals, each naming the field: a password in a source's settings (the text not repeated), a source
     that is not {kind, settings} in second place, the same source twice, an old version (changed_elsewhere),
     one source without its limit accepted (409 one_source_not_accepted, the limit in the plan's words);
  4. POST /settings/connections/chain/key: the confirmation must repeat the key; an address that is no Electrum
     server over TLS is 404;
  4b. the swap rule (D-chainwire-6): a new Electrum server five blocks behind the tip the program was told stays
     pending, "catching up", and nothing is swapped; once it has the same blocks it is put in use; one whose block
     at that height is another (a fork) stays pending, named so, and nothing is swapped;
  5. the Electrum key (D-chainwire-7): a PATCH putting in an Electrum server over TLS (a certificate of its own)
     without a pin is accepted and pending; the server shows its key and stays key_unconfirmed, nothing swapped;
     a key it did not show is refused (409 key_not_shown); its own key confirmed, the new sources reach the tip
     the program was told and are put in use (the swap, D-chainwire-6), the version up, the store written closed
     to others with the pin and no secret;
  6. no answer and no output line holds the cookie's contents;
  7. started again with no source on the command line, the program uses the stored sources, the pinned
     Electrum server among them.

Exit 77 (skipped) without the openssl command (the certificate).

usage: api_chain.py GAZPACHO_TEST WORKDIR
"""
import http.client
import json
import os
import re
import shutil
import signal
import socket
import stat
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_chain as fc  # noqa: E402
import electrum_regtest as er  # noqa: E402

EXE, WORK = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK, mode=0o700)
PASS = "a long enough passphrase, test only"
FAILS = []
ANSWERS = []


def check(cond, what, extra=""):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        FAILS.append(what)
        if extra:
            print("     " + str(extra)[:600])


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Prog:
    def __init__(self, sources):
        self.data = os.path.join(WORK, "d")
        self.port = free_port()
        args = [EXE, "--data-dir", self.data, "--role", "host", "--name", "h1", "--test-regtest",
                "--listen", "127.0.0.1:%d" % free_port(), "--interface-port", str(self.port),
                "--chain-poll-ms", "200", "--test-chain-monitor-ms", "300"] + sources
        env = dict(os.environ, XDG_RUNTIME_DIR=WORK)
        env.pop("GZP_TEST_PASSPHRASE_FILE", None)  # the API's set-up, not the tests' passphrase file
        self.p = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, text=True)
        self.lines = []
        self.session = None
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            self.lines.append(line.rstrip("\n"))

    def wait_line(self, pattern, timeout=20):
        end, rx = time.time() + timeout, re.compile(pattern)
        while time.time() < end:
            for line in list(self.lines):
                if rx.search(line):
                    return True
            time.sleep(0.05)
        return False

    def call(self, method, path, body=None):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=180)  # creating a wallet is slow under the sanitizers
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
        ANSWERS.append(raw)
        try:
            return r.status, json.loads(raw) if raw else None
        except ValueError:
            return r.status, None

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
            try:
                self.p.wait(15)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        return self.p.returncode


def set_up(p):
    if not p.wait_line(r"interface listening"):
        return False
    page = open(os.path.join(p.data, "first-run.html")).read()
    tok = re.search(r"#start=([A-Za-z0-9_-]{43})", page).group(1)
    st, s = p.call("POST", "/session/start", {"start_token": tok})
    p.session = s["session"] if st == 200 and s else None
    st, _ = p.call("POST", "/wallet/create", {"confirm": "create_wallet", "passphrase": PASS,
                                              "confirm_passphrase": PASS})
    if st != 200:
        return False
    st, f = p.call("POST", "/wallet/finish-setup", {"preset": "everyday", "find": "browse"})
    return st == 200 and f and f.get("state") == "ready"


def conn_until(p, cond, timeout=20):
    end, last = time.time() + timeout, None
    while time.time() < end:
        st, b = p.call("GET", "/settings/connections")
        last = b
        if st == 200 and b and cond(b["chain"]):
            return b
        time.sleep(0.3)
    return last


def fresh(p):
    """A fresh sign-in (4.8), waiting out the one-password-a-second limit."""
    for _ in range(5):
        st, b = p.call("POST", "/session/fresh", {"passphrase": PASS})
        if st == 429:
            time.sleep(((b or {}).get("params") or {}).get("retry_after_s", 1) + 0.05)
            continue
        if st == 200 and b and b.get("session"):
            p.session = b["session"]
        return st == 200
    return False


def main():
    if shutil.which("openssl") is None:
        print("SKIP: no openssl command")
        return 77
    chain = fc.Chain()
    for _ in range(120):
        chain.mine()
    node = fc.FakeNode(chain)
    ns = fc.NodeServer(node, WORK)
    el = fc.ElectrumServer(fc.FakeNode(chain))
    cert, key = er.make_cert(WORK, "el")
    tls = fc.ElectrumServer(fc.FakeNode(chain), cert, key)
    good = er.spki_hash(cert)
    secret = open(ns.cookie).read().strip().split(":", 1)[1]
    node_set = "localhost:%d,cookie=%s,operator=me" % (ns.port, ns.cookie)
    el_set = "127.0.0.1:%d,tls=off,operator=elx" % el.port
    p = Prog(["--chain-node", node_set, "--chain-electrum", el_set])
    try:
        check(set_up(p), "the program set up through its API", p.lines[-5:])

        # 1. both sources, compared, answering
        b = conn_until(p, lambda c: len(c["servers"]) == 2 and all(s["state"] == "ok" for s in c["servers"]))
        c = (b or {}).get("chain", {})
        srv = c.get("servers", [])
        check(len(srv) == 2 and all(s["state"] == "ok" and s["height"] == 120 for s in srv),
              "1: both sources answering at the tip (120)", c)
        check(c.get("compared") is True and c.get("sources_disagree") is False and c.get("pending") is None,
              "1: compared, agreeing, nothing pending", c)
        check(any(s.get("settings", "").startswith("localhost:%d,cookie=" % ns.port) for s in srv),
              "1: the node's settings name its cookie by path", srv)
        ver = (b or {}).get("version")

        # 2. a fresh sign-in
        two = [{"kind": "own-node", "settings": node_set}, {"kind": "electrum", "settings": el_set}]
        check(fresh(p), "2: a fresh sign-in")

        # 3. refusals, each naming its field
        st, e = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": [
            {"kind": "own-node", "settings": "localhost:%d,user=gz,password=hunter2" % ns.port}, two[1]]}})
        check(st == 400 and e["code"] == "bad_value" and e["field"] == "/chain/sources/0" and
              "password-file" in e["params"].get("reason", "") and "hunter2" not in json.dumps(e),
              "3: a password in the settings refused at /chain/sources/0, not repeated", (st, e))
        st, e = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": [
            two[0], {"kind": "gopher", "settings": "x"}]}})
        check(st == 400 and e["code"] == "bad_value" and e["field"] == "/chain/sources/1",
              "3: a source that is not {kind, settings} refused at /chain/sources/1", (st, e))
        st, e = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": [
            two[0], two[1], {"kind": "electrum", "settings": "127.0.0.1:%d,tls=off" % el.port}]}})
        check(st == 400 and e["field"] == "/chain/sources/2" and "twice" in e["params"].get("reason", ""),
              "3: the same source twice refused at /chain/sources/2", (st, e))
        st, e = p.call("PATCH", "/settings/connections", {"based_on_version": ver - 1, "chain": {"sources": two}})
        check(st == 409 and e["code"] == "changed_elsewhere" and e["params"].get("version") == ver,
              "3: an old version refused: changed_elsewhere", (st, e))
        st, e = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": two[:1]}})
        check(st == 409 and e["code"] == "one_source_not_accepted" and
              "it can hide a transaction from you" in e["params"].get("limit", ""),
              "3: one source refused until its limit is accepted", (st, e))

        # 4. the key call
        st, e = p.call("POST", "/settings/connections/chain/key",
                       {"address": "127.0.0.1:%d" % el.port, "key": "a" * 64, "confirm_key": "b" * 64})
        check(st == 409 and e["code"] == "confirm_mismatch", "4: the confirmation must repeat the key", (st, e))
        st, e = p.call("POST", "/settings/connections/chain/key",
                       {"address": "electrum.example:50002", "key": "a" * 64, "confirm_key": "a" * 64})
        check(st == 404, "4: an address that is not a source: 404", (st, e))
        st, e = p.call("POST", "/settings/connections/chain/key",
                       {"address": "127.0.0.1:%d" % el.port, "key": "a" * 64, "confirm_key": "a" * 64})
        check(st == 404, "4: an Electrum server over plain TCP has no key to confirm: 404", (st, e))

        # 4b. the swap waits for the new sources to reach the told tip, on the same block
        behind = chain.copy()
        behind.blocks = behind.blocks[:116]                 # tip 115
        el_b = fc.ElectrumServer(fc.FakeNode(behind))
        fork = chain.copy()
        fork.blocks = fork.blocks[:120]
        fork.mine(tag=b"fork")                              # another block 120
        el_f = fc.ElectrumServer(fc.FakeNode(fork))
        swaps = lambda: sum(1 for line in list(p.lines) if "chain-swap sources=" in line)
        try:
            ver = conn_until(p, lambda c: True)["version"]
            b_set = "127.0.0.1:%d,tls=off,operator=elb" % el_b.port
            st, b = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": [
                two[0], {"kind": "electrum", "settings": b_set}]}})
            check(st == 200 and b["chain"]["pending"] is not None, "4b: a source behind accepted, pending", (st, b))
            b = conn_until(p, lambda c: c["pending"] and "catching up to block 120" in (c["pending"]["why"] or ""))
            time.sleep(1.5)
            b2 = conn_until(p, lambda c: True)
            check(b and b2["chain"]["pending"] is not None and "catching up" in (b2["chain"]["pending"]["why"] or "")
                  and swaps() == 0 and not any("operator=elb" in x["settings"] for x in b2["chain"]["servers"]),
                  "4b: behind the told tip: pending, catching up, nothing swapped", b2 and b2["chain"])
            behind.blocks = list(chain.blocks)              # it catches up, the same blocks
            b = conn_until(p, lambda c: c["pending"] is None and any("operator=elb" in x["settings"]
                                                                     for x in c["servers"]), timeout=30)
            check(b and b["chain"]["pending"] is None and swaps() == 1,
                  "4b: at the tip on the same block: put in use", b and b["chain"])
            ver = b["version"]
            f_set = "127.0.0.1:%d,tls=off,operator=elf" % el_f.port
            st, b = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": [
                two[0], {"kind": "electrum", "settings": f_set}]}})
            check(st == 200 and b["chain"]["pending"] is not None, "4b: a source on a fork accepted, pending", (st, b))
            b = conn_until(p, lambda c: c["pending"] and "is not the one the wallet follows" in
                           (c["pending"]["why"] or ""))
            time.sleep(1.5)
            b2 = conn_until(p, lambda c: True)
            check(b and b2["chain"]["pending"] is not None and swaps() == 1 and
                  not any("operator=elf" in x["settings"] for x in b2["chain"]["servers"]),
                  "4b: another block at the told height: pending, named so, nothing swapped", b2 and b2["chain"])
            ver = b2["version"]
            # back to the first two, for what follows (the fork's set is replaced while pending)
            st, b = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": two}})
            b = conn_until(p, lambda c: c["pending"] is None and any("operator=elx" in x["settings"]
                                                                     for x in c["servers"]), timeout=30)
            check(st == 200 and b and swaps() == 2, "4b: the first two back in use", b and b["chain"])
            ver = b["version"]
        finally:
            el_b.go_away()
            el_f.go_away()

        # 5. an Electrum server over TLS: its key shown, confirmed, then the swap
        tls_addr = "127.0.0.1:%d" % tls.port
        new = [two[0], {"kind": "electrum", "settings": tls_addr + ",operator=ely"}]
        st, b = p.call("PATCH", "/settings/connections", {"based_on_version": ver, "chain": {"sources": new}})
        check(st == 200 and b["chain"]["pending"] is not None, "5: accepted, pending", (st, b))
        b = conn_until(p, lambda c: c["pending"] and any(s.get("key") for s in c["pending"]["servers"]))
        pend = (((b or {}).get("chain") or {}).get("pending") or {}).get("servers", [])
        el_p = [s for s in pend if s["kind"] == "electrum"]
        check(el_p and el_p[0]["state"] == "key_unconfirmed" and el_p[0].get("key") == good and
              el_p[0].get("key_confirmed") is False, "5: the new server shows its key, unconfirmed", pend)
        time.sleep(1.5)
        b = conn_until(p, lambda c: True)
        check(b["chain"]["pending"] is not None and len(b["chain"]["servers"]) == 2 and
              not any("operator=ely" in s["settings"] for s in b["chain"]["servers"]) and
              swaps() == 2,
              "5: nothing swapped while its key is unconfirmed; the sources in use go on", b["chain"])
        other = "c" * 64
        st, e = p.call("POST", "/settings/connections/chain/key", {"address": tls_addr, "key": other,
                                                                  "confirm_key": other})
        check(st == 409 and e["code"] == "key_not_shown", "5: a key it did not show: key_not_shown", (st, e))
        st, b = p.call("POST", "/settings/connections/chain/key", {"address": tls_addr, "key": good,
                                                                  "confirm_key": good})
        check(st == 200, "5: its own key confirmed", (st, b))
        b = conn_until(p, lambda c: c["pending"] is None and any(tls_addr in s["settings"] for s in c["servers"]),
                       timeout=30)
        c = (b or {}).get("chain", {})
        check(c.get("pending") is None and len(c.get("servers", [])) == 2 and
              all(s["state"] == "ok" for s in c["servers"]) and
              any(s.get("key") == good and s.get("key_confirmed") is True for s in c["servers"]),
              "5: the new sources in use, answering, the key confirmed", c)
        check((b or {}).get("version", 0) > ver, "5: the version up", (b or {}).get("version"))
        end = time.time() + 10
        while swaps() < 3 and time.time() < end:
            time.sleep(0.1)
        check(swaps() == 3, "5: the program says it swapped", swaps())
        check(any(m.startswith("blockchain.") for m in tls.log), "5: the TLS server was asked")
        store = os.path.join(p.data, "chain-sources")
        mode = stat.S_IMODE(os.stat(store).st_mode) if os.path.exists(store) else None
        text = open(store).read() if mode is not None else ""
        check(mode == 0o600 and ("pin=" + good) in text and "network regtest" in text and secret not in text,
              "5: the store written, closed to others, with the pin, no secret", (oct(mode or 0), text[:300]))

        # 6. no secret anywhere
        check(all(secret not in a for a in ANSWERS) and all(secret not in line for line in p.lines),
              "6: the cookie's contents in no answer and no output line")
        rc = p.stop()
        check(rc == 0, "a clean stop", rc)

        # 7. started again from the store alone
        p = Prog([])
        check(p.wait_line(r"chain network=regtest servers=2 ") and
              p.wait_line(r"chain-source index=1 kind=electrum address=127\.0\.0\.1:%d" % tls.port),
              "7: started again, the stored sources in use, the pinned server among them", p.lines[-8:])
        check(all(secret not in line for line in p.lines), "7: no secret in its output")
    finally:
        rc = p.stop()
        el.go_away()
        tls.go_away()
        ns.stop()
    check(rc == 0, "a clean stop", rc)
    if FAILS:
        print("RESULT: FAIL (%d)" % len(FAILS))
        for line in p.lines[-30:]:
            print("     | " + line)
        return 1
    print("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
