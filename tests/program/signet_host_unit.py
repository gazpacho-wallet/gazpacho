#!/usr/bin/env python3
"""program_signet_host: this host's signet settings (tools/signet_host.py) and how the signet driver
(tools/signet-milestones.py) takes them (docs/runbooks/signet-new-host.md).

    python3 -I signet_host_unit.py WORK_DIR

No chain and no network: the node is stood in for by a JSON-RPC look-alike on this machine. Checked:
  - nothing set is today's behaviour (no node, the public servers, --out as given);
  - the file, then each variable over it; an unknown or repeated key, a relative path, a node RPC off
    this machine or with a user, a cookie without an RPC, and a bitcoin.conf for another chain are
    refused;
  - the node's RPC port and cookie derived from its data folder and bitcoin.conf ([signet] rpcport,
    rpccookiefile, Core's default 38332; a top-level rpcport ignored on signet, as Core does); a custom
    signet (signetchallenge) refused;
  - the phrase file: refused when missing, a symbolic link, open to others, in a folder open to others
    or of another user, inside the run area or a git work tree; accepted when private; and never opened
    by the checks;
  - `check` asks the node only the read-only methods, refuses a node on another chain, with another
    block 0 or still syncing, and a method outside its list is refused before anything is sent;
  - every server must give signet's block 0: `check` fails a mainnet server (with or without a node),
    and servers whose tips are far apart when no node is configured; the driver refuses a mainnet
    server or node before asking it anything else;
  - the driver: a bare --out goes in the run area; the node, our own server and the servers come from
    the config unless a flag names them; a regtest run refuses --host-config, {phrase_file} and
    {servers}; a bad phrase file stops the driver before it writes anything; servers other than the
    default pair with a --fund-cmd that does not pass them on are refused; {phrase_file} and {servers}
    in --fund-cmd are filled in; a phrase file opened up since the start is refused before the funding
    request is recorded (nothing asked, nothing paid, the same command runs again).
"""
import builtins
import importlib.util
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import types
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
from gzp_harness import Checks  # noqa: E402
import signet_host as sh  # noqa: E402

check = Checks()


def refused(fn, *a, **k):
    try:
        fn(*a, **k)
    except (sh.ConfigError, ValueError) as e:
        return str(e)
    return ""


def write(path, text, mode=0o600):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)
    return path


MAINNET_GENESIS = "000000000019d6689c085ae165831e934ff763ae46a2a332c47e8f3d0b3b7b2c"


class FakeEsplora:
    """An Esplora look-alike: its block 0 and tip; every path asked is kept in `asked`."""

    def __init__(self, block0, tip):
        self.asked, self.block0, self.tip = [], block0, tip
        outer = self

        class H(BaseHTTPRequestHandler):
            def do_GET(self):
                outer.asked.append(self.path)
                body = {"/block-height/0": outer.block0, "/blocks/tip/height": str(outer.tip)}.get(self.path)
                b = (body or "not found").encode()
                self.send_response(200 if body else 404)
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)

            def log_message(self, *a):
                pass

        self.srv = ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.url = "http://127.0.0.1:%d" % self.srv.server_address[1]
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


class FakeNode:
    """A JSON-RPC look-alike of a signet node; every method asked is kept in `asked`."""

    def __init__(self, cookie, chain="signet", ibd=False):
        self.asked, self.chain, self.ibd, self.block0 = [], chain, ibd, sh.SIGNET_GENESIS
        outer = self

        class H(BaseHTTPRequestHandler):
            def do_POST(self):
                body = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)))
                outer.asked.append(body["method"])
                ok = self.headers.get("Authorization") == "Basic " + __import__("base64").b64encode(cookie.encode()).decode()
                res = {"getblockchaininfo": {"chain": outer.chain, "blocks": 1000, "headers": 1000 if not outer.ibd else 1200,
                                             "initialblockdownload": outer.ibd, "pruned": False},
                       "getblockhash": outer.block0 if body.get("params") == [0] else None,
                       "getindexinfo": {"txindex": {"synced": True, "best_block_height": 1000}},
                       "getnetworkinfo": {"subversion": "/Satoshi:29.2.0/", "connections": 8},
                       "getmempoolinfo": {"minrelaytxfee": 0.000001, "mempoolminfee": 0.000001}}.get(body["method"])
                b = json.dumps({"result": res, "error": None if res is not None else {"code": -32601, "message": "no"},
                                "id": 1}).encode()
                self.send_response(200 if ok else 401)
                self.send_header("Content-Length", str(len(b)))
                self.end_headers()
                self.wfile.write(b)

            def log_message(self, *a):
                pass

        self.srv = ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.port = self.srv.server_address[1]
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown()
        self.srv.server_close()


def load_driver():
    spec = importlib.util.spec_from_file_location("signet_milestones", os.path.join(ROOT, "tools", "signet-milestones.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def config_cases(work):
    cfg = sh.load(None, {})
    check(all(v == "" for v in cfg.values.values()) and cfg.file == "", "nothing set: every setting empty (today's behaviour)")
    check(sh.resolve_out("s1a", cfg) == "s1a", "nothing set: --out is taken as given")

    f = write(os.path.join(work, "a.conf"), "# a host\nrun_area = %s\nservers = https://a.example/api, https://b.example/api\n"
              % os.path.join(work, "runs"))
    cfg = sh.load(f, {})
    check(cfg.run_area == os.path.join(work, "runs") and cfg.source["run_area"] == "file", "the file's run area")
    check(cfg.server_urls() == ["https://a.example/api", "https://b.example/api"], "the file's servers, in order")
    cfg = sh.load(None, {sh.CONFIG_ENV: f, "GZ_SIGNET_RUN_AREA": os.path.join(work, "other")})
    check(cfg.run_area == os.path.join(work, "other") and cfg.source["run_area"] == "env",
          "the file named by GZ_SIGNET_HOST_CONF; a variable wins over the file")
    check(sh.resolve_out("s1a", cfg) == os.path.join(work, "other", "s1a"), "a bare --out goes in the run area")
    check(sh.resolve_out("x/s1a", cfg) == "x/s1a" and sh.resolve_out("/abs/s1a", cfg) == "/abs/s1a",
          "an --out with a folder in it is taken as given")

    check("not a known" in refused(sh.load, write(os.path.join(work, "b.conf"), "run_aera = /x\n"), {}), "an unknown key is refused")
    check("twice" in refused(sh.load, write(os.path.join(work, "c.conf"), "run_area = /x\nrun_area = /y\n"), {}),
          "a key given twice is refused")
    check("absolute" in refused(sh.load, None, {"GZ_SIGNET_RUN_AREA": "runs"}), "a relative run area is refused")
    check("absolute" in refused(sh.load, None, {"GZ_SIGNET_PHRASE_FILE": "w1.txt"}), "a relative phrase file is refused")
    check("absolute" in refused(sh.load, "a.conf", {}), "a relative config path is refused")
    for bad in ("http://192.0.2.1:38332", "https://127.0.0.1:38332", "http://127.0.0.1", "http://u:p@127.0.0.1:38332",
                "http://127.0.0.1:38332/wallet/w1"):
        check("this machine" in refused(sh.load, None, {"GZ_SIGNET_NODE_RPC": bad, "GZ_SIGNET_NODE_COOKIE": "/c"}),
              "node_rpc %s is refused" % bad)
    check("needs node_cookie" in refused(sh.load, None, {"GZ_SIGNET_NODE_RPC": "http://127.0.0.1:1"}),
          "node_rpc without a cookie is refused")
    check("without node_rpc" in refused(sh.load, None, {"GZ_SIGNET_NODE_COOKIE": "/c"}), "a cookie without node_rpc is refused")

    d = os.path.join(work, "node")
    write(os.path.join(d, "bitcoin.conf"), "signet=1\ntxindex=1\n[signet]\nrpcbind=127.0.0.1\n", 0o644)
    cfg = sh.load(None, {"GZ_SIGNET_NODE_DATADIR": d})
    check(cfg.node_rpc == "http://127.0.0.1:38332" and cfg.node_cookie == os.path.join(d, "signet", ".cookie")
          and cfg.source["node_rpc"] == "derived", "from the data folder: Core's signet port 38332 and signet/.cookie")
    write(os.path.join(d, "bitcoin.conf"), "chain=signet\nrpcport=1111\n[signet]\nrpcport=40000\nrpccookiefile=rpc.cookie\n", 0o644)
    cfg = sh.load(None, {"GZ_SIGNET_NODE_DATADIR": d})
    check(cfg.node_rpc == "http://127.0.0.1:40000" and cfg.node_cookie == os.path.join(d, "signet", "rpc.cookie"),
          "[signet] rpcport and rpccookiefile win over the top lines")
    cfg = sh.load(None, {"GZ_SIGNET_NODE_DATADIR": d, "GZ_SIGNET_NODE_RPC": "http://localhost:5"})
    check(cfg.node_rpc == "http://localhost:5" and cfg.source["node_rpc"] == "env", "a given node_rpc wins over the derived one")
    write(os.path.join(d, "bitcoin.conf"), "signet=1\nrpcport=8332\n", 0o644)
    cfg = sh.load(None, {"GZ_SIGNET_NODE_DATADIR": d})
    check(cfg.node_rpc == "http://127.0.0.1:38332", "a top-level rpcport is ignored on signet, as Core does (%s)"
          % cfg.node_rpc)
    for conf in ("signet=1\nsignetchallenge=51\n", "signet=1\n[signet]\nsignetchallenge=51\n"):
        write(os.path.join(d, "bitcoin.conf"), conf, 0o644)
        check("custom signet" in refused(sh.load, None, {"GZ_SIGNET_NODE_DATADIR": d}),
              "a custom signet (signetchallenge) is refused (%s)" % conf.replace("\n", " "))
    for conf, chain in (("txindex=1\n", "main"), ("testnet=1\n", "test"), ("regtest=1\n", "regtest"), ("chain=main\n", "main")):
        write(os.path.join(d, "bitcoin.conf"), conf, 0o644)
        check(("for %s, not signet" % chain) in refused(sh.load, None, {"GZ_SIGNET_NODE_DATADIR": d}),
              "a bitcoin.conf for %s is refused" % chain)
    shutil.rmtree(d)
    os.makedirs(d)
    cfg = sh.load(None, {"GZ_SIGNET_NODE_DATADIR": d})
    check(cfg.node_rpc == "http://127.0.0.1:38332", "no bitcoin.conf in the data folder: Core's defaults")


def phrase_cases(work):
    priv = os.path.join(work, "private")
    os.makedirs(priv, mode=0o700)
    os.chmod(priv, 0o700)
    pf = write(os.path.join(priv, "wallet1.phrase"), "not a phrase: never read\n", 0o600)
    runs = os.path.join(work, "runs")
    os.makedirs(runs, exist_ok=True)
    inrun_pf = write(os.path.join(runs, "w.phrase"), "x", 0o600)
    gitd = os.path.join(work, "clone")
    os.makedirs(os.path.join(gitd, ".git"), exist_ok=True)
    os.chmod(gitd, 0o700)
    ingit_pf = write(os.path.join(gitd, "w.phrase"), "x", 0o600)
    opened = []
    real_open, real_os_open = builtins.open, os.open

    def spy_open(p, *a, **k):
        opened.append(os.fspath(p) if not isinstance(p, int) else p)
        return real_open(p, *a, **k)

    def spy_os_open(p, *a, **k):
        opened.append(os.fspath(p))
        return real_os_open(p, *a, **k)

    builtins.open, os.open = spy_open, spy_os_open
    try:
        ok = sh.phrase_file_problem(pf, runs)
        missing = sh.phrase_file_problem(os.path.join(priv, "none"), runs)
        unset = sh.phrase_file_problem("", runs)
        os.chmod(pf, 0o640)
        group = sh.phrase_file_problem(pf, runs)
        os.chmod(pf, 0o400)
        ro = sh.phrase_file_problem(pf, runs)
        os.chmod(pf, 0o600)
        os.chmod(priv, 0o770)
        folder = sh.phrase_file_problem(pf, runs)
        os.chmod(priv, 0o750)
        folder_read = sh.phrase_file_problem(pf, runs)
        os.chmod(priv, 0o700)
        link = os.path.join(priv, "link.phrase")
        os.symlink(pf, link)
        linked = sh.phrase_file_problem(link, runs)
        os.remove(link)
        inrun = sh.phrase_file_problem(inrun_pf, runs)
        ingit = sh.phrase_file_problem(ingit_pf, runs)
        notreg = sh.phrase_file_problem(priv, runs)
        other = ""
        if os.geteuid() == 0:            # as root, a file of another user can be made
            os.chown(pf, 65534, -1)
            other = sh.phrase_file_problem(pf, runs)
            os.chown(pf, 0, -1)
            os.chown(priv, 65534, -1)
            other_folder = sh.phrase_file_problem(pf, runs)
            os.chown(priv, 0, -1)
    finally:
        builtins.open, os.open = real_open, real_os_open
    check(ok == "", "a private phrase file is accepted (%s)" % (ok or "ok"))
    check("cannot be found" in missing, "a missing phrase file is refused")
    check("no phrase file" in unset, "no phrase file configured is refused")
    check("open to others" in group, "a phrase file open to the group is refused")
    check(ro == "", "a read-only private phrase file (400) is accepted")
    check("folder is open to others" in folder, "a phrase file in a folder others can write is refused")
    check("folder is open to others" in folder_read, "a phrase file in a folder others can read (750) is refused")
    check("symbolic link" in linked, "a symbolic link to a private phrase file is refused")
    check("inside the run area" in inrun, "a phrase file inside the run area is refused")
    check("git work tree" in ingit, "a phrase file inside a git work tree is refused")
    check("not a regular file" in notreg, "a folder as the phrase file is refused")
    if os.geteuid() == 0:
        check("another user" in other, "a phrase file of another user is refused")
        check("folder belongs to another user" in other_folder, "a phrase file in another user's folder is refused")
    check(not [p for p in opened if "phrase" in str(p)], "the checks never opened a phrase file (%s)" % opened)
    return pf


def node_cases(work):
    cookie_text = "__cookie__:abc123"
    cookie = write(os.path.join(work, "nodec", "signet", ".cookie"), cookie_text)
    node = FakeNode(cookie_text)
    try:
        env = {"GZ_SIGNET_NODE_RPC": "http://127.0.0.1:%d" % node.port, "GZ_SIGNET_NODE_COOKIE": cookie}
        lines = []

        def say(kind, what):
            lines.append((kind, what))
        tip = sh.check_node(sh.load(None, env), say)
        check(tip == 1000 and not [x for x in lines if x[0] == "FAIL"], "check: a synced signet node passes (%s)" % lines)
        check(node.asked and set(node.asked) <= set(sh.CHECK_METHODS), "check asks only %s (%s)" % (sh.CHECK_METHODS, node.asked))
        n = len(node.asked)
        rpc = sh.ReadOnlyRpc(env["GZ_SIGNET_NODE_RPC"], cookie)
        for m in ("sendrawtransaction", "importdescriptors", "stop", "createwallet", "setnetworkactive"):
            check("read-only" in refused(rpc.call, m, "00"), "check refuses %s" % m)
        check(len(node.asked) == n, "nothing was sent for a refused method")
        node.chain = "main"
        lines.clear()
        check(sh.check_node(sh.load(None, env), say) is None and any(k == "FAIL" and "chain main" in w for k, w in lines),
              "check fails a node on main")
        node.chain, node.block0 = "signet", "00" * 32
        lines.clear()
        check(sh.check_node(sh.load(None, env), say) is None and any(k == "FAIL" and "block 0" in w for k, w in lines),
              "check fails a signet node with another block 0 (a custom signet)")
        node.block0, node.ibd = sh.SIGNET_GENESIS, True
        lines.clear()
        check(sh.check_node(sh.load(None, env), say) is None and any(k == "FAIL" and "syncing" in w for k, w in lines),
              "check fails a node still syncing")
        node.ibd = False
        write(cookie, "__cookie__:wrong")
        lines.clear()
        check(sh.check_node(sh.load(None, env), say) is None and any(k == "FAIL" for k, _ in lines),
              "check fails a node that refuses the cookie")
        write(cookie, cookie_text)

        runs = os.path.join(work, "area")
        os.makedirs(runs, mode=0o700, exist_ok=True)
        os.chmod(runs, 0o700)
        conf = write(os.path.join(work, "host.conf"), "node_rpc = %s\nnode_cookie = %s\nrun_area = %s\n"
                     % (env["GZ_SIGNET_NODE_RPC"], cookie, runs))
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "signet_host.py"), "check", "--no-net",
                            "--config", conf], capture_output=True, text=True, timeout=60)
        check(r.returncode == 0 and "PASS" in r.stdout, "signet_host.py check passes on a good host (exit %d)%s"
              % (r.returncode, "" if r.returncode == 0 else "\n" + r.stdout + r.stderr))
        bad = write(os.path.join(work, "loose.phrase"), "x", 0o644)
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "signet_host.py"), "check", "--no-net",
                            "--config", conf], capture_output=True, text=True, timeout=60,
                           env=dict(os.environ, GZ_SIGNET_PHRASE_FILE=bad))
        check(r.returncode == 1 and "open to others" in r.stdout, "check fails a phrase file open to others (exit %d)"
              % r.returncode)
        return env
    finally:
        node.stop()


def server_cases(work, env):
    """A mainnet server among the configured ones fails `check` and stops the driver before it asks it
    anything else; a node with another block 0 stops the driver too."""
    sig, sig2, main_ = (FakeEsplora(sh.SIGNET_GENESIS, 1000), FakeEsplora(sh.SIGNET_GENESIS, 1001),
                        FakeEsplora(MAINNET_GENESIS, 1000))
    try:
        lines = []

        def say(kind, what):
            lines.append((kind, what))
        good = sh.load(None, {"GZ_SIGNET_SERVERS": "%s, %s" % (sig.url, sig2.url)})
        sh.check_servers(good, None, say)
        check(not [x for x in lines if x[0] == "FAIL"] and len(lines) == 3, "check: two signet servers pass (%s)" % lines)
        for tip in (1000, None):
            lines.clear()
            sh.check_servers(sh.load(None, {"GZ_SIGNET_SERVERS": "%s, %s" % (sig.url, main_.url)}), tip, say)
            check(any(k == "FAIL" and main_.url in w and "not signet's" in w for k, w in lines),
                  "check fails a mainnet server in the config (node tip %s): %s" % (tip, lines))
        sig2.tip = 1010
        lines.clear()
        sh.check_servers(good, None, say)
        check(any(k == "FAIL" and "10 block(s) apart" in w for k, w in lines),
              "check fails, with no node, servers whose tips are far apart (%s)" % lines)
        conf = write(os.path.join(work, "main.conf"), "servers = %s, %s\n" % (sig.url, main_.url))
        r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "signet_host.py"), "check", "--config", conf],
                           capture_output=True, text=True, timeout=60)
        check(r.returncode == 1 and "not signet's" in r.stdout, "signet_host.py check fails a mainnet server, no node "
              "configured (exit %d)" % r.returncode)

        drv = load_driver()
        logs = []
        rec = types.SimpleNamespace(log=lambda who, what: logs.append(what))
        main_.asked.clear()
        b = drv.SignetBackend("/nonexistent", rec, "", None, 120, 60, genesis=drv.GENESIS["signet"],
                              servers=((sig.url, "a.example"), (main_.url, "b.example")))
        try:
            b.prove_all()
            r = ""
        except drv.NotSignet as e:
            r = str(e)
        check("not the run's chain's" in r and main_.asked == ["/block-height/0"],
              "driver: a mainnet server stops the run at the start, asked nothing but block 0 (%s)" % main_.asked)
        try:
            b.esplora(main_.url, "/blocks/tip/height")
            r = ""
        except drv.NotSignet as e:
            r = str(e)
        check(r and "/blocks/tip/height" not in main_.asked, "driver: an unproven mainnet server is never asked a "
              "question or sent a transaction")
        sig.asked.clear()
        b = drv.SignetBackend("/nonexistent", rec, "", None, 120, 60, genesis=drv.GENESIS["signet"],
                              servers=((sig.url, "a.example"), (sig2.url, "b.example")))
        b.prove_all()
        check(b.esplora(sig.url, "/blocks/tip/height") == (200, "1000") and sig.asked.count("/block-height/0") == 1,
              "driver: a signet server is proven once, then asked (%s)" % sig.asked)
    finally:
        for s in (sig, sig2, main_):
            s.stop()

    cookie_text = "__cookie__:abc123"
    node = FakeNode(cookie_text)
    try:
        cookie = write(os.path.join(work, "nodeg", ".cookie"), cookie_text)
        n = drv.NodeRpc("http://127.0.0.1:%d" % node.port, cookie, "signet")
        check(n.check() == 1000 and n.proven, "driver: a node with signet's block 0 passes")
        node.block0 = "00" * 32
        n = drv.NodeRpc("http://127.0.0.1:%d" % node.port, cookie, "signet")
        try:
            n.answer("/blocks/tip/height")
            r = ""
        except drv.NotSignet as e:
            r = str(e)
        check("block 0" in r and "getblockcount" not in node.asked,
              "driver: a node with another block 0 is refused before it is asked anything else")
    finally:
        node.stop()


def driver_cases(work, pf, env):
    drv = load_driver()
    runs = os.path.join(work, "drv-runs")
    os.makedirs(runs, mode=0o700)
    conf = write(os.path.join(work, "drv.conf"), "node_rpc = %s\nnode_cookie = %s\nrun_area = %s\nphrase_file = %s\n"
                 "own_esplora = http://localhost:3003\nservers = https://mempool.space/signet/api, https://blockstream.info/signet/api\n"
                 % (env["GZ_SIGNET_NODE_RPC"], env["GZ_SIGNET_NODE_COOKIE"], runs, pf))

    def args(**k):
        a = dict(chain="signet", host_config=conf, out="s1a", node_rpc="", node_cookie="", own_esplora="", server=[],
                 fund_cmd="")
        a.update(k)
        return types.SimpleNamespace(**a)

    def err(text):
        raise SystemExit("error: " + text)

    a = args()
    host = drv.host_settings(a, err)
    check(a.out == os.path.join(runs, "s1a"), "driver: a bare --out goes in the run area")
    check((a.node_rpc, a.node_cookie) == (env["GZ_SIGNET_NODE_RPC"], env["GZ_SIGNET_NODE_COOKIE"]),
          "driver: the node's RPC and cookie from the config")
    check(a.own_esplora == "http://localhost:3003" and len(a.server) == 2, "driver: our own server and the servers from the config")
    check(host.phrase_file == pf, "driver: the phrase file's path kept for {phrase_file}")
    a = args(node_rpc="http://127.0.0.1:9", node_cookie="/c", own_esplora="http://localhost:4000",
             server=["https://x.example/api"], out="/elsewhere/s1a")
    drv.host_settings(a, err)
    check((a.node_rpc, a.own_esplora, a.server, a.out) ==
          ("http://127.0.0.1:9", "http://localhost:4000", ["https://x.example/api"], "/elsewhere/s1a"),
          "driver: a flag wins over the config")
    try:
        drv.host_settings(args(chain="regtest"), err)
        r = ""
    except SystemExit as e:
        r = str(e)
    check("for signet" in r, "driver: --host-config refused on regtest")
    try:
        drv.host_settings(args(chain="regtest", host_config="", fund_cmd="pay --in {phrase_file}"), err)
        r = ""
    except SystemExit as e:
        r = str(e)
    check("for signet" in r, "driver: {phrase_file} refused on regtest")
    try:
        drv.host_settings(args(chain="regtest", host_config="", fund_cmd="pay {servers}"), err)
        r = ""
    except SystemExit as e:
        r = str(e)
    check("for signet" in r, "driver: {servers} refused on regtest")
    a = args(chain="regtest", host_config="")
    h = drv.host_settings(a, err)
    check(a.out == "s1a" and a.node_rpc == "" and not h.node_rpc, "driver: a regtest run reads no host config")

    # The whole driver: a phrase file open to others stops it before anything is written.
    os.chmod(pf, 0o644)
    out = os.path.join(runs, "never")
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "signet-milestones.py"), "--chain", "signet",
                        "--standing-approval", "--host-config", conf, "--milestone", "s1", "--program", sys.executable,
                        "--chain-tool", sys.executable, "--out", "never", "--change-index", "0",
                        "--fund-cmd", "pay --in {phrase_file} --to {address} --amount {sat} --change-index {change}"],
                       capture_output=True, text=True, timeout=60)
    check(r.returncode == 2 and "open to others" in r.stderr and not os.path.exists(out),
          "driver: a phrase file open to others stops it before anything is written (exit %d: %s)"
          % (r.returncode, r.stderr.strip()[-200:]))
    os.chmod(pf, 0o600)

    # Servers other than the default pair: a funding command that does not pass them on is refused.
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "signet-milestones.py"), "--chain", "signet",
                        "--standing-approval", "--host-config", conf, "--milestone", "s1", "--program", sys.executable,
                        "--chain-tool", sys.executable, "--out", "never", "--change-index", "0",
                        "--server", "https://a.example/api", "--server", "https://b.example/api",
                        "--fund-cmd", "pay --in {phrase_file} --to {address} --amount {sat}"],
                       capture_output=True, text=True, timeout=60)
    check(r.returncode == 2 and "funding command is given them" in r.stderr and not os.path.exists(out),
          "driver: other servers and a --fund-cmd that does not pass them on: refused before anything is written "
          "(exit %d: %s)" % (r.returncode, r.stderr.strip()[-160:]))
    other = (("https://a.example/api", "a.example"), ("https://b.example/api", "b.example"))
    for fund, refuse, servers in (("pay --to {address}", True, other), ("pay {servers} --to {address}", False, other),
                                  ("pay --server https://a.example/api --server https://b.example/api", False, other),
                                  ("pay --server=https://a.example/api", False, other),
                                  ("pay --serverless {address}", True, other),
                                  ("pay --to {address}", False, drv.SIGNET_SERVERS), ("", False, other)):
        why = drv.fund_cmd_servers_problem(fund, servers)
        check(bool(why) == refuse, "driver: --fund-cmd %r with %s servers: %s" % (
            fund, "the default" if servers == drv.SIGNET_SERVERS else "other", why or "accepted"))

    # run_fund_cmd: {phrase_file} filled with the path; refused before the command if opened up since.
    seen = os.path.join(work, "fund-argv.json")
    stub = write(os.path.join(work, "stubs", "pay.py"),
                 "import json, sys\njson.dump(sys.argv[1:], open(%r, 'w'))\nprint('ab' * 32)\n" % seen, 0o644)
    logs = []
    b = drv.SignetBackend(os.path.join(runs, "fund"), types.SimpleNamespace(log=lambda who, what: logs.append(what)),
                          "%s -I %s --in {phrase_file} --to {address} --amount {sat}" % (sys.executable, stub),
                          None, 120, 60)
    b.phrase_file, b.run_area = pf, runs
    b.fund_ready()
    txid = b.run_fund_cmd("tb1qexample", 100000)
    argv = json.load(open(seen)) if os.path.exists(seen) else []
    check(txid == "ab" * 32 and argv == ["--in", pf, "--to", "tb1qexample", "--amount", "100000"],
          "driver: {phrase_file} is the configured path in the funding command (%s)" % argv)
    check(not [x for x in logs if pf in x], "driver: the phrase file's path is not written to the run's log")
    os.remove(seen)

    # fund_host: the request is recorded only after every refusal; a phrase file opened up between the start
    # and the payment leaves no request on record (no run waits for a coin nobody was asked to pay).
    addr = "tb1qw508d6qejxtdg4y5r3zarvary0c5xw7kxpjzsx"
    fout = os.path.join(runs, "fund-host")
    os.makedirs(fout)
    rec = drv.Record(fout)
    rec.save()
    b = drv.SignetBackend(fout, rec, "%s -I %s --in {phrase_file} {servers} --to {address}" % (sys.executable, stub),
                          None, 120, 60, servers=(("https://a.example/api", "a.example"), ("https://b.example/api",
                                                                                           "b.example")),
                          own="http://localhost:3003")
    b.phrase_file, b.run_area = pf, runs
    b.wait_coin = lambda a, script, sat: ("cd" * 32, 0, script, ["a.example", "b.example"], 1)
    b.tip = lambda: 1000
    os.chmod(pf, 0o604)
    try:
        drv.fund_host(rec, b, addr, 100000, False)
        r = ""
    except drv.FundNotReady as e:
        r = str(e)
    state = json.load(open(os.path.join(fout, "state.json")))
    check("open to others" in r and not os.path.exists(seen) and "fund-requested" not in state["steps"]
          and not state["values"].get("fund_requests"),
          "driver: a phrase file opened up since the start stops the funding before the request is recorded (%s)"
          % sorted(state["steps"]))
    os.chmod(pf, 0o600)
    drv.fund_host(rec, b, addr, 100000, False)
    state = json.load(open(os.path.join(fout, "state.json")))
    argv = json.load(open(seen)) if os.path.exists(seen) else []
    check({"fund-requested", "fund-sent", "paid"} <= set(state["steps"]) and state["values"].get("fund_requests") == 1,
          "driver: the same command, the file private again, asks once and is paid (%s)" % sorted(state["steps"]))
    check(argv == ["--in", pf, "--server", "https://a.example/api", "--operator", "a.example", "--server",
                   "https://b.example/api", "--operator", "b.example", "--to", addr],
          "driver: {servers} is the run's public servers, our own left out (%s)" % argv)


def main():
    # The files live outside any git work tree (a build folder sits inside the clone, and a phrase file or a
    # run area there is refused): a private temporary folder, removed at the end. WORK_DIR is kept for the
    # ctest form.
    os.makedirs(os.path.abspath(sys.argv[1]), exist_ok=True)
    work = tempfile.mkdtemp(prefix="gz-signet-host-")
    try:
        config_cases(work)
        pf = phrase_cases(work)
        env = node_cases(work)
        server_cases(work, env)
        driver_cases(work, pf, env)
        return check.result("signet host settings", work)
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    socket.setdefaulttimeout(30)
    sys.exit(main())
