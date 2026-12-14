#!/usr/bin/env python3
"""program_signet_own_server: tools/signet-milestones.py --own-esplora (docs/CHAIN-SERVERS.md,
"Our own signet server").

    python3 -I signet_own_server.py GZ_CHAIN WORK_DIR

No chain and no network: the public servers are stood in for by look-alikes on
this machine. Checked:
  - the URL rule: only http(s) to a loopback name with a port; a server
    elsewhere, no port, a user or password in the URL are refused, and the
    driver refuses --own-esplora on regtest and with a bad URL before it
    writes anything;
  - without --own-esplora the servers are the two public ones, and gz-chain
    now gets them by name (it used to get only --network signet);
  - with it, our server is the first server, operator this-machine, for the
    driver's reads, the programs (--chain-url), the ledger and gz-chain, with
    both public servers after it (the second operator); the module's public
    list is not changed;
  - the real gz-chain, run by the driver with those arguments (package
    --probe: nothing is sent), asks our server first and finds its package
    endpoint, and the public look-alikes after it.
"""
import importlib.util
import json
import os
import shutil
import socket
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks  # noqa: E402

check = Checks()
DRIVER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "signet-milestones.py")
MEMPOOL, BLOCKSTREAM = "https://mempool.space/signet/api", "https://blockstream.info/signet/api"


def load_driver():
    spec = importlib.util.spec_from_file_location("signet_milestones", DRIVER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class Fake:
    """An Esplora look-alike with a package endpoint: POST /txs/package answers 400 to a body that is
    not a package (what mempool-electrs does), any other POST 404. Every request is logged, in order,
    into the shared list."""

    def __init__(self, name, log, host="localhost"):
        outer = self

        class H(BaseHTTPRequestHandler):
            def _answer(self, st, body):
                b = body.encode()
                self.send_response(st)
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)

            def do_GET(self):
                log.append((outer.name, "GET", self.path))
                self._answer(200, "1000") if self.path == "/blocks/tip/height" else self._answer(404, "not found")

            def do_POST(self):
                n = int(self.headers.get("Content-Length") or 0)
                self.rfile.read(n)
                log.append((outer.name, "POST", self.path))
                self._answer(400, "invalid package") if self.path == "/txs/package" else self._answer(404, "no")

            def log_message(self, *a):
                pass

        class S(ThreadingHTTPServer):
            address_family = socket.AF_INET6 if host == "::1" else socket.AF_INET

        self.name = name
        self.srv = S(("::1" if host == "::1" else "127.0.0.1", 0), H)
        self.url = "http://%s:%d" % ("[::1]" if host == "::1" else host, self.srv.server_address[1])
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


def pairs(argv, flag, op_flag):
    """[(value of flag, value of the op_flag right after it)] from an argument list."""
    out = []
    for i, a in enumerate(argv):
        if a == flag:
            out.append((argv[i + 1], argv[i + 3] if i + 3 < len(argv) and argv[i + 2] == op_flag else None))
    return out


def url_rule(d):
    for good, want in (("http://localhost:3003", "http://localhost:3003"),
                       ("http://localhost:3003/", "http://localhost:3003"),
                       ("http://127.0.0.1:3003", "http://127.0.0.1:3003"),
                       ("http://[::1]:3003", "http://[::1]:3003"),
                       ("https://localhost:3443/api", "https://localhost:3443/api")):
        try:
            got = d.own_esplora_url(good)
        except ValueError:
            got = None
        check(got == want, "own server URL %s accepted as %s (got %s)" % (good, want, got))
    for bad in ("http://example.org:3003", "http://localhost", "ftp://localhost:3003",
                "http://user:pw@localhost:3003", "http://localhost.example.org:3003", "http://192.0.2.1:3003",
                "http://localhost:3003/?x=1", "http://localhost:99999", "localhost:3003", ""):
        try:
            d.own_esplora_url(bad)
            refused = False
        except ValueError:
            refused = True
        check(refused, "own server URL %r refused" % bad)


def cli_refusals(work):
    exe = os.path.join(work, "no-such-program")
    for chain, url, why in (("regtest", "http://localhost:3003", "--own-esplora is for signet"),
                            ("signet", "http://example.org:3003", "our own server on this machine")):
        out = os.path.join(work, "refused-%s" % chain)
        r = subprocess.run([sys.executable, "-I", DRIVER, "--milestone", "s12", "--chain", chain, "--program", exe,
                            "--chain-tool", exe, "--out", out, "--own-esplora", url, "--standing-approval"],
                           capture_output=True, text=True, timeout=60)
        check(r.returncode == 2 and why in r.stderr, "the driver refuses --own-esplora %s on %s (exit %d: %s)"
              % (url, chain, r.returncode, r.stderr.strip()[-160:]))
        check(not os.path.exists(out), "and writes nothing (%s)" % out)


def arguments(d):
    public = d.SignetBackend("/nonexistent", None, "", None, 120, 600)
    check(list(public.servers) == [(MEMPOOL, "mempool.space"), (BLOCKSTREAM, "blockstream.info")],
          "without --own-esplora: the two public servers (%s)" % (public.servers,))
    ta = public.tool_args()
    check(ta[:2] == ["--network", "signet"] and pairs(ta, "--server", "--operator") ==
          [(MEMPOOL, "mempool.space"), (BLOCKSTREAM, "blockstream.info")],
          "gz-chain gets both public servers by name (%s)" % ta)

    own_url = "http://localhost:3003"
    b = d.SignetBackend("/nonexistent", None, "", None, 120, 600, own=own_url + "/")
    want = [(own_url, "this-machine"), (MEMPOOL, "mempool.space"), (BLOCKSTREAM, "blockstream.info")]
    check(list(b.servers) == want, "with --own-esplora: ours first as this-machine, then both public (%s)"
          % (b.servers,))
    check(pairs(b.tool_args(), "--server", "--operator") == want, "gz-chain: the same three, ours first (%s)"
          % b.tool_args())
    check(pairs(b.program_args(), "--chain-url", "--chain-operator") == want,
          "the programs: the same three, ours first (%s)" % b.program_args())
    check(b.ledger_servers() == [u for u, _ in want], "the ledger: the same three, ours first")
    check([s for s, _ in b.sources()] == [u for u, _ in want], "the driver's reads: the same three, ours first")
    check(d.SIGNET_SERVERS == ((MEMPOOL, "mempool.space"), (BLOCKSTREAM, "blockstream.info"))
          and d.SignetBackend.servers == d.SIGNET_SERVERS and list(public.servers) == want[1:],
          "the public list is not changed by an own server")
    n_ops = len({op for _, op in b.servers} - {"this-machine"})
    check(n_ops == 2, "two operators besides ours (%d)" % n_ops)


def probe(d, gzc, work):
    # gz-chain refuses one host name twice (a server is never compared with itself), so each look-alike
    # has its own loopback name; [::1] only where this machine has IPv6.
    log = []
    fakes = [Fake("own", log, "localhost"), Fake("mempool.space", log, "127.0.0.1")]
    try:
        fakes.append(Fake("blockstream.info", log, "::1"))
    except OSError as e:
        print("note: no IPv6 loopback here (%s): the probe runs with ours and one public look-alike" % e)
    want = [f.name for f in fakes]
    try:
        # The public servers' places, taken by look-alikes on this machine: no network.
        d.SIGNET_SERVERS = tuple((f.url, f.name) for f in fakes[1:])
        b = d.SignetBackend(work, None, "", None, 120, 30, own=fakes[0].url)
        rc, out = b.chain_tool(gzc, "package", "--probe")
        with open(os.path.join(work, "probe.txt"), "w") as f:
            f.write("%s\n%s\nexit %d\n%s\n" % (b.tool_args(), out, rc, json.dumps(log)))
        print(out, flush=True)
        posts = [(who, p) for who, m, p in log if m == "POST"]
        n = len(fakes)
        check(rc == 0 and "package endpoint: %d of %d server(s)" % (n, n) in out,
              "gz-chain (driver's arguments): a package endpoint on all %d, nothing sent (exit %d)" % (n, rc))
        check(("own", "/txs/package") in posts, "our server was asked at POST /txs/package (%s)" % posts)
        firsts = []
        for who, _ in posts:
            if who not in firsts:
                firsts.append(who)
        check(firsts == want,
              "asked in order: ours first, then the public look-alikes (%s)" % firsts)
    finally:
        for f in fakes:
            f.stop()


def main():
    gzc, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    d = load_driver()
    url_rule(d)
    cli_refusals(work)
    arguments(d)
    probe(d, gzc, work)
    return check.result("program_signet_own_server", work)


if __name__ == "__main__":
    sys.exit(main())
