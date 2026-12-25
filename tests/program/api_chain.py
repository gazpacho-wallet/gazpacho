#!/usr/bin/env python3
"""program_api_chain (spec/local-api.md 20.3.1, D-chainwire-3 to -9, fix round 1): the chain source calls of the
program's API.

gazpacho-test runs over its own node and an Electrum server (the fakes of fake_chain.py, as in
chain_sources.py), two operators on the command line, with its interface on, set up through the API (start token,
create, finish-setup), then:

  1. GET /settings/connections: both sources, compared, two operators, each answering at the tip, the cookie
     named by its path only, not waiting;
  W. WAITING (H1): the node goes away: the connections say waiting on it (named), the strip says the chain is in
     doubt; a block the Electrum server alone shows is not told (no tip); accept-one-source refuses a wrong echo
     and a wrong passphrase, then, accepted, the block is told and the acceptance shown; the node back, the
     acceptance ends by itself (logged, shown); accept-one-source when nothing waits: 409 not_waiting;
  W2. THE FLIP (fix round 2, High A): accepted (the Electrum server alone, the node absent: both named in the
     status), then the Electrum server goes away as the node comes back: the acceptance ends (named why), the
     status waits on the Electrum server; both back, not waiting;
  W3. accepted again, the node back: ended (back);
  2. kind A (4.8): a PATCH without the passphrase is refused, with a wrong one 401 wrong_passphrase, nothing changed;
  3. PATCH refusals, each naming the field, nothing changed: a password in a source's settings (not repeated);
     not {kind, settings}; the same source twice; two sources on one host (one operator, 20.3); another
     operator named; a node on another machine; a cookie that is a passwd-like file, a wallet file, a link out of
     the allowed folder, or a file readable by others (H2: nothing of it in the answer); the hosts' echo wrong
     (confirm_mismatch); the limit of one operator not accepted (every source set here is `you`, M1); an old
     version (changed_elsewhere);
  4. POST /settings/connections/chain/key (kind A): the confirmation must repeat the key; an address that is no
     Electrum server over TLS is 404;
  4b. the swap rule (D-chainwire-6): a new Electrum server five blocks behind the told tip stays pending,
     "catching up", nothing swapped; once it has the same blocks it is put in use, exactly one swap (rev415a M5:
     the log line waited for), and the wallet scan moves to it (rev415b M-1); one whose block at that height is
     another (a fork) stays pending, named so, nothing swapped, until the person confirms the swap
     (swap-now, kind A, the version echoed: rev415a M2); going back to the honest sources the same way;
  5. the Electrum key (D-chainwire-7): an Electrum server over TLS without a pin is pending, key_unconfirmed,
     nothing swapped; a key it did not show is refused (409 key_not_shown); its own key confirmed, the new
     sources reach the told tip and are put in use, the store written closed to others with the pin, no secret;
  6. no answer and no output line holds the cookie's contents;
  7. started again with no source on the command line, the program uses the stored sources.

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
                "--chain-poll-ms", "200", "--test-chain-monitor-ms", "300", "--bitcoind-datadir", WORK] + sources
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


def addr(src):
    """What GET shows as a source's name (gz_source_address): its settings up to the first comma."""
    return src["settings"].split(",", 1)[0]


def patch(p, ver, sources, accept=True, hosts=None, passphrase=PASS):
    body = {"based_on_version": ver, "chain": {"sources": sources}, "confirm_hosts":
            hosts if hosts is not None else [addr(x) for x in sources]}
    if accept is not None:
        body["chain"]["accept_one_source"] = accept
    if passphrase is not None:
        body["passphrase"] = passphrase
    return paced(p, "PATCH", "/settings/connections", body)


def paced(p, method, path, body):
    """A kind A call, waiting out the one-password-a-second limit (4.3)."""
    for _ in range(6):
        st, b = p.call(method, path, body)
        if st == 429:
            time.sleep(((b or {}).get("params") or {}).get("retry_after_s", 1) + 0.05)
            continue
        return st, b
    return st, b


def count(p, needle):
    return sum(1 for line in list(p.lines) if needle in line)


def wait_count(p, needle, want, timeout=20):
    """The log line read (the reader thread may lag the API, rev415a M5), then exactly `want` of them."""
    end = time.time() + timeout
    while time.time() < end and count(p, needle) < want:
        time.sleep(0.05)
    time.sleep(0.5)
    return count(p, needle) == want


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
    node_cli = "localhost:%d,cookie=%s,operator=me" % (ns.port, ns.cookie)
    el_cli = "127.0.0.1:%d,tls=off,operator=elx" % el.port
    node_set = "localhost:%d,cookie=%s" % (ns.port, ns.cookie)          # set here: the operator is `you`
    el_set = "127.0.0.1:%d,tls=off" % el.port
    p = Prog(["--chain-node", node_cli, "--chain-electrum", el_cli])
    try:
        check(set_up(p), "the program set up through its API", p.lines[-5:])

        # 1. both sources, compared, answering
        b = conn_until(p, lambda c: len(c["servers"]) == 2 and all(s["state"] == "ok" for s in c["servers"]))
        c = (b or {}).get("chain", {})
        srv = c.get("servers", [])
        check(len(srv) == 2 and all(s["state"] == "ok" and s["height"] == 120 for s in srv),
              "1: both sources answering at the tip (120)", c)
        check(c.get("compared") is True and c.get("sources_disagree") is False and c.get("pending") is None and
              c.get("operators") == 2 and (c.get("waiting") or {}).get("on") is False,
              "1: compared, two operators, agreeing, nothing pending, not waiting", c)
        check(any(s.get("settings", "").startswith("localhost:%d,cookie=" % ns.port) for s in srv),
              "1: the node's settings name its cookie by path", srv)
        ver = (b or {}).get("version")

        # W. waiting: the node goes away
        st, e = paced(p, "POST", "/settings/connections/chain/accept-one-source",
                      {"confirm": "accept_one_source", "confirm_unreachable": "x", "passphrase": PASS})
        check(st == 409 and e["code"] == "not_waiting", "W: nothing to accept while every source answers", (st, e))
        mk = len(p.lines)
        ns.go_away()
        node_addr = "localhost:%d" % ns.port
        b = conn_until(p, lambda c: (c.get("waiting") or {}).get("on"), timeout=20)
        w = ((b or {}).get("chain") or {}).get("waiting") or {}
        check(w.get("on") is True and w.get("unreachable") == node_addr and w.get("accepted") is False and
              "hide a transaction" in (w.get("limit") or ""), "W: waiting on the node, named, the limit shown", w)
        st, s1 = p.call("GET", "/status")
        check(st == 200 and (((s1 or {}).get("connection") or {}).get("chain") or {}).get("state") == "unreachable",
              "W: the strip says the chain is in doubt", (s1 or {}).get("connection"))
        chain.mine()                                        # 121, shown by the Electrum server alone
        # longer than the worker's first retry after a failed pass (chainw.c retry_ms, 5 s): a lone answer believed
        # would be told within it (p-pc-accepted-now told it about 3 s after the block)
        time.sleep(10)
        check(not any("chain-tip height=121" in line for line in p.lines[mk:]),
              "W: the Electrum server's block alone is not told (no automatic drop)")
        st, e = paced(p, "POST", "/settings/connections/chain/accept-one-source",
                      {"confirm": "accept_one_source", "confirm_unreachable": "127.0.0.1:1", "passphrase": PASS})
        check(st == 409 and e["code"] == "confirm_mismatch" and e["field"] == "/confirm_unreachable",
              "W: the echo must name the unreachable source", (st, e))
        st, e = paced(p, "POST", "/settings/connections/chain/accept-one-source",
                      {"confirm": "accept_one_source", "confirm_unreachable": node_addr, "passphrase": "wrong one"})
        check(st == 401 and e["code"] == "wrong_passphrase", "W: kind A: a wrong passphrase refused", (st, e))
        check(not any("chain-tip height=121" in line for line in p.lines[mk:]), "W: still not told")
        st, b = paced(p, "POST", "/settings/connections/chain/accept-one-source",
                      {"confirm": "accept_one_source", "confirm_unreachable": node_addr, "passphrase": PASS})
        check(st == 200 and b["chain"]["waiting"]["accepted"] is True and
              isinstance(b["chain"]["waiting"]["accepted_at"], int), "W: accepted, shown", (st, b))
        check(p.wait_line(r"chain-one-source-accepted unreachable=\"%s\"" % re.escape(node_addr)) and
              # the next pass waits out the unreachable node first: about 30 s under the sanitizers
              p.wait_line(r"chain-tip height=121", timeout=60), "W: accepted (logged): the Electrum server's block told",
              [l for l in p.lines[mk:] if "chain-" in l][-20:])
        el_addr = "127.0.0.1:%d" % el.port
        w = b["chain"]["waiting"]
        check(w.get("accepted_source") == el_addr and w.get("accepted_absent") == node_addr,
              "W2: the status names the source accepted alone and its absent partner", w)
        # W2. THE FLIP (fix round 2, High A): the Electrum server goes away as the node comes back. The
        # acceptance named the Electrum server: it ends, and the status is waiting on the Electrum server, not
        # accepted. (The node, the person's own, may still stand alone for what it proves, D-chainwire-13, never on
        # the acceptance; that the other source alone is not believed after a flip is hostile_chain_sources 9,
        # with two Electrum servers.)
        mk2 = len(p.lines)
        el.go_away()
        ns.come_back()
        b = conn_until(p, lambda c: (c.get("waiting") or {}).get("on") and
                       (c.get("waiting") or {}).get("unreachable") == el_addr and
                       not (c.get("waiting") or {}).get("accepted"), timeout=25)
        w = ((b or {}).get("chain") or {}).get("waiting") or {}
        check(w.get("accepted") is False and w.get("accepted_source") is None and
              w.get("last_ended") in ("another_source_alone", "back", "accepted_source_unreachable"),
              "W2: waiting on the Electrum server, the acceptance ended (named why)", w)
        check(any("chain-one-source-ended why=" in line for line in p.lines[mk2:]), "W2: the end logged")
        # both back: compared again, the block told, nothing accepted
        el.come_back()
        b = conn_until(p, lambda c: not (c.get("waiting") or {}).get("on"), timeout=25)
        check(b is not None and not b["chain"]["waiting"]["accepted"], "W2: not waiting, nothing accepted",
              b and b["chain"].get("waiting"))
        # W3. accepted again (the node away), then the node back: the acceptance ends by itself (back)
        ns.go_away()
        b = conn_until(p, lambda c: (c.get("waiting") or {}).get("on") and
                       (c.get("waiting") or {}).get("unreachable") == node_addr, timeout=20)
        st, b = paced(p, "POST", "/settings/connections/chain/accept-one-source",
                      {"confirm": "accept_one_source", "confirm_unreachable": node_addr, "passphrase": PASS})
        check(st == 200 and b["chain"]["waiting"]["accepted"] is True, "W3: accepted again", (st, b))
        mk3 = len(p.lines)
        ns.come_back()
        b = conn_until(p, lambda c: not (c.get("waiting") or {}).get("on") and
                       not (c.get("waiting") or {}).get("accepted"), timeout=20)
        check(b and p.wait_line(r"chain-one-source-ended why=back") and
              any("chain-one-source-ended why=back" in line for line in p.lines[mk3:]),
              "W3: the node back: the acceptance ends by itself", b and b["chain"].get("waiting"))
        ver = conn_until(p, lambda c: True)["version"]

        two = [{"kind": "own-node", "settings": node_set}, {"kind": "electrum", "settings": el_set}]

        # 2. kind A
        st, e = patch(p, ver, two, passphrase=None)
        check(st == 400 and e["code"] == "missing_field" and e["field"] == "/passphrase",
              "2: kind A: no passphrase, refused", (st, e))
        st, e = patch(p, ver, two, passphrase="not the passphrase")
        check(st == 401 and e["code"] == "wrong_passphrase", "2: kind A: a wrong passphrase, refused", (st, e))

        # 3. refusals, each naming its field; nothing changes
        st, e = patch(p, ver, [{"kind": "own-node", "settings": "localhost:%d,user=gz,password=hunter2" % ns.port},
                               two[1]])
        check(st == 400 and e["code"] == "bad_value" and e["field"] == "/chain/sources/0" and
              "password-file" in e["params"].get("reason", "") and "hunter2" not in json.dumps(e),
              "3: a password in the settings refused at /chain/sources/0, not repeated", (st, e))
        st, e = patch(p, ver, [two[0], {"kind": "gopher", "settings": "x"}], hosts=["a", "x"])
        check(st == 400 and e["code"] == "bad_value" and e["field"] == "/chain/sources/1",
              "3: a source that is not {kind, settings} refused at /chain/sources/1", (st, e))
        st, e = patch(p, ver, [two[0], two[1], {"kind": "electrum", "settings": "127.0.0.1:%d,tls=off" % el.port}])
        check(st == 400 and e["field"] == "/chain/sources/2" and "twice" in e["params"].get("reason", ""),
              "3: the same source twice refused at /chain/sources/2", (st, e))
        st, e = patch(p, ver, [two[1], {"kind": "electrum", "settings": "127.0.0.1:%d,tls=off" % tls.port}])
        check(st == 400 and e["field"] == "/chain/sources/1" and "one host" in e["params"].get("reason", ""),
              "3: two sources on one host refused: one operator, never two (M1)", (st, e))
        st, e = patch(p, ver, [two[0], {"kind": "electrum", "settings": el_set + ",operator=elsewhere"}])
        check(st == 400 and e["field"] == "/chain/sources/1" and "operator you" in e["params"].get("reason", ""),
              "3: another operator named: refused (every source set here is `you`)", (st, e))
        good_cookie = os.path.join(WORK, "good.cookie")
        with open(good_cookie, "w") as f:
            f.write("__cookie__:" + "ab" * 32)
        os.chmod(good_cookie, 0o600)
        st, e = patch(p, ver, [{"kind": "own-node", "settings": "node.example:8332,cookie=%s,remote=yes,tls=on" %
                                good_cookie}, two[1]])
        check(st == 400 and e["field"] == "/chain/sources/0" and "command line" in e["params"].get("reason", ""),
              "3: a node on another machine: command line only (H2)", (st, e))
        passwd = os.path.join(WORK, "passwd")
        with open(passwd, "w") as f:
            f.write("root:x:0:0:root:/nonexistent:/bin/sh\n")
        os.chmod(passwd, 0o600)
        wallet_file = next(os.path.join(p.data, n) for n in sorted(os.listdir(p.data))
                           if os.path.isfile(os.path.join(p.data, n)))
        link = os.path.join(WORK, "link.cookie")
        os.symlink(wallet_file, link)
        openly = os.path.join(WORK, "open.cookie")
        with open(openly, "w") as f:
            f.write("__cookie__:" + "cd" * 32)
        os.chmod(openly, 0o644)
        for what, path in (("a passwd-like file", passwd), ("a wallet file", wallet_file), ("a link", link),
                           ("a file readable by others", openly)):
            st, e = patch(p, ver, [{"kind": "own-node", "settings": "localhost:%d,cookie=%s" % (ns.port, path)},
                                   two[1]])
            check(st == 400 and e["field"] == "/chain/sources/0" and "refused" in e["params"].get("reason", "") and
                  "root:" not in json.dumps(e), "3: a cookie that is %s: refused, nothing of it shown (H2)" % what,
                  (st, e))
        st, e = patch(p, ver, two, hosts=[addr(two[0]), "electrum.example:50001"])
        check(st == 409 and e["code"] == "confirm_mismatch" and e["field"] == "/confirm_hosts",
              "3: the hosts' echo must name every address shown (M1)", (st, e))
        st, e = patch(p, ver, two, accept=None)
        check(st == 409 and e["code"] == "one_source_not_accepted" and
              "it can hide a transaction from you" in e["params"].get("limit", ""),
              "3: two sources set here are one operator (`you`): refused until the limit is accepted (M1)", (st, e))
        st, e = patch(p, ver - 1, two)
        check(st == 409 and e["code"] == "changed_elsewhere" and e["params"].get("version") == ver,
              "3: an old version refused: changed_elsewhere", (st, e))
        b = conn_until(p, lambda c: True)
        check(b["version"] == ver and b["chain"]["pending"] is None and b["chain"]["operators"] == 2,
              "3: nothing changed by any refusal", b["chain"])

        # 4. the key call (kind A)
        def key(address, k, ck, pw=PASS):
            return paced(p, "POST", "/settings/connections/chain/key",
                         {"address": address, "key": k, "confirm_key": ck, "passphrase": pw})
        st, e = key("127.0.0.1:%d" % el.port, "a" * 64, "b" * 64)
        check(st == 409 and e["code"] == "confirm_mismatch", "4: the confirmation must repeat the key", (st, e))
        st, e = key("electrum.example:50002", "a" * 64, "a" * 64)
        check(st == 404, "4: an address that is not a source: 404", (st, e))
        st, e = key("127.0.0.1:%d" % el.port, "a" * 64, "a" * 64)
        check(st == 404, "4: an Electrum server over plain TCP has no key to confirm: 404", (st, e))

        # 4b. the swap waits for the new sources to reach the told tip, on the same block
        behind = chain.copy()
        behind.blocks = behind.blocks[:117]                 # tip 116
        el_b = fc.ElectrumServer(fc.FakeNode(behind))
        fork = chain.copy()
        fork.blocks = fork.blocks[:121]
        fork.mine(tag=b"fork")                              # another block 121
        el_f = fc.ElectrumServer(fc.FakeNode(fork))
        SW = "chain-swap sources="
        try:
            b_src = {"kind": "electrum", "settings": "127.0.0.1:%d,tls=off" % el_b.port}
            st, b = patch(p, ver, [b_src])
            check(st == 200 and b["chain"]["pending"] is not None, "4b: a source behind accepted, pending", (st, b))
            b = conn_until(p, lambda c: c["pending"] and "catching up to block 121" in (c["pending"]["why"] or ""))
            time.sleep(1.5)
            b2 = conn_until(p, lambda c: True)
            check(b and b2["chain"]["pending"] is not None and "catching up" in (b2["chain"]["pending"]["why"] or "")
                  and count(p, SW) == 0 and len(b2["chain"]["servers"]) == 2,
                  "4b: behind the told tip: pending, catching up, nothing swapped", b2 and b2["chain"])
            behind.blocks = list(chain.blocks)              # it catches up, the same blocks
            b = conn_until(p, lambda c: c["pending"] is None and len(c["servers"]) == 1, timeout=30)
            check(b and b["chain"]["pending"] is None and wait_count(p, SW, 1),
                  "4b: at the tip on the same block: put in use, one swap", b and b["chain"])
            check(p.wait_line(r"wallet-scan-moved kind=electrum address=127\.0\.0\.1:%d" % el_b.port),
                  "4b: the wallet scan moved to the new source (M-1)")
            check(b and b["chain"]["operators"] == 1 and b["chain"]["one_source"]["on"] is True and
                  b["chain"]["one_source"]["accepted"] is True, "4b: one source in use, its limit accepted",
                  b and b["chain"])
            ver = b["version"]
            f_src = {"kind": "electrum", "settings": "127.0.0.1:%d,tls=off" % el_f.port}
            st, b = patch(p, ver, [two[0], f_src])
            check(st == 200 and b["chain"]["pending"] is not None, "4b: a source on a fork accepted, pending", (st, b))
            b = conn_until(p, lambda c: c["pending"] and "is not the one the wallet follows" in
                           (c["pending"]["why"] or ""))
            time.sleep(1.5)
            b2 = conn_until(p, lambda c: True)
            check(b and b2["chain"]["pending"] is not None and count(p, SW) == 1 and
                  "swap now" in (b2["chain"]["pending"]["why"] or ""),
                  "4b: another block at the told height: pending, named so, the way out named, nothing swapped",
                  b2 and b2["chain"])
            ver = b2["version"]
            st, e = paced(p, "POST", "/settings/connections/chain/swap-now",
                          {"confirm": "swap_now", "confirm_version": ver - 1, "passphrase": PASS})
            check(st == 409 and e["code"] == "changed_elsewhere", "4b: swap-now names the version seen", (st, e))
            st, e = paced(p, "POST", "/settings/connections/chain/swap-now",
                          {"confirm": "swap_now", "confirm_version": ver, "passphrase": "wrong"})
            check(st == 401, "4b: swap-now is kind A", (st, e))
            check(count(p, SW) == 1, "4b: nothing swapped yet")
            st, b = paced(p, "POST", "/settings/connections/chain/swap-now",
                          {"confirm": "swap_now", "confirm_version": ver, "passphrase": PASS})
            check(st == 200 and b["chain"]["pending"]["confirmed"] is True, "4b: the swap confirmed (M2)", (st, b))
            b = conn_until(p, lambda c: c["pending"] is None and any(str(el_f.port) in x["settings"]
                                                                     for x in c["servers"]), timeout=30)
            check(b and wait_count(p, SW, 2) and p.wait_line(r"chain-swap-forced sources=2"),
                  "4b: confirmed: put in use without the same-tip rule, logged", b and b["chain"])
            ver = b["version"]
            b = conn_until(p, lambda c: c["sources_disagree"], timeout=20)
            check(b and b["chain"]["sources_disagree"] is True and
                  p.wait_line(r"chain-sources servers-disagree"),
                  "4b: the confirmed set disagrees within itself: shown", b and b["chain"])
            # back to the honest sources: they are at the told tip on its block, the swap goes through by itself
            st, b = patch(p, ver, two)
            b = conn_until(p, lambda c: c["pending"] is None and any(str(el.port) in x["settings"]
                                                                     for x in c["servers"]), timeout=30)
            check(st == 200 and b and wait_count(p, SW, 3) and b["chain"]["sources_disagree"] is False and
                  all(x["state"] == "ok" for x in b["chain"]["servers"]) and p.wait_line(r"chain-sources ok by=swap"),
                  "4b: the honest two back in use, the old set's disagreement not carried over", b and b["chain"])
            ver = b["version"]
        finally:
            el_b.go_away()
            el_f.go_away()

        # 5. an Electrum server over TLS: its key shown, confirmed, then the swap
        tls_addr = "127.0.0.1:%d" % tls.port
        new = [two[0], {"kind": "electrum", "settings": tls_addr}]
        st, b = patch(p, ver, new)
        check(st == 200 and b["chain"]["pending"] is not None, "5: accepted, pending", (st, b))
        b = conn_until(p, lambda c: c["pending"] and any(s.get("key") for s in c["pending"]["servers"]))
        pend = (((b or {}).get("chain") or {}).get("pending") or {}).get("servers", [])
        el_p = [s for s in pend if s["kind"] == "electrum"]
        check(el_p and el_p[0]["state"] == "key_unconfirmed" and el_p[0].get("key") == good and
              el_p[0].get("key_confirmed") is False, "5: the new server shows its key, unconfirmed", pend)
        time.sleep(1.5)
        b = conn_until(p, lambda c: True)
        check(b["chain"]["pending"] is not None and not any(tls_addr in s["settings"] for s in b["chain"]["servers"])
              and count(p, SW) == 3, "5: nothing swapped while its key is unconfirmed; the sources in use go on",
              b["chain"])
        other = "c" * 64
        st, e = key(tls_addr, other, other)
        check(st == 409 and e["code"] == "key_not_shown", "5: a key it did not show: key_not_shown", (st, e))
        st, e = key(tls_addr, good, good, pw="wrong")
        check(st == 401, "5: the key call is kind A", (st, e))
        st, b = key(tls_addr, good, good)
        check(st == 200, "5: its own key confirmed", (st, b))
        b = conn_until(p, lambda c: c["pending"] is None and any(tls_addr in s["settings"] for s in c["servers"]),
                       timeout=30)
        c = (b or {}).get("chain", {})
        check(c.get("pending") is None and len(c.get("servers", [])) == 2 and
              all(s["state"] == "ok" for s in c["servers"]) and
              any(s.get("key") == good and s.get("key_confirmed") is True for s in c["servers"]),
              "5: the new sources in use, answering, the key confirmed", c)
        check((b or {}).get("version", 0) > ver, "5: the version up", (b or {}).get("version"))
        check(wait_count(p, SW, 4), "5: the program says it swapped", count(p, SW))
        check(any(m.startswith("blockchain.") for m in tls.log), "5: the TLS server was asked")
        store = os.path.join(p.data, "chain-sources")
        mode = stat.S_IMODE(os.stat(store).st_mode) if os.path.exists(store) else None
        text = open(store).read() if mode is not None else ""
        check(mode == 0o600 and ("pin=" + good) in text and "network regtest" in text and secret not in text and
              "operator=you" in text and "one-source accepted" in text,
              "5: the store written, closed to others, the pin, operator you, the limit accepted, no secret",
              (oct(mode or 0), text[:300]))

        # 6. no secret anywhere
        check(all(secret not in a for a in ANSWERS) and all(secret not in line for line in p.lines),
              "6: the cookie's contents in no answer and no output line")
        with open(os.path.join(WORK, "first-run.log"), "w") as f:
            f.write("\n".join(p.lines) + "\n")
        rc = p.stop()
        check(rc == 0, "a clean stop", rc)

        # 7. started again from the store alone
        p = Prog([])
        check(p.wait_line(r"chain network=regtest servers=2 ") and
              p.wait_line(r"chain-source index=1 kind=electrum address=127\.0\.0\.1:%d" % tls.port),
              "7: started again, the stored sources in use, the pinned server among them", p.lines[-8:])
        check(all(secret not in line for line in p.lines), "7: no secret in its output")
        check(p.wait_line(r"chain network=regtest servers=2 tip=\d+ hash=[0-9a-f]{64}") and
              not any("chain-waiting why=" in line for line in p.lines),
              "7: the saved acceptance in force from the first read: a tip at the start, not waiting", p.lines[:8])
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
