#!/usr/bin/env python3
"""Where the signet runs live on this host: the node's RPC, the run area and the
paying wallet's phrase file (docs/runbooks/signet-new-host.md).

Built on tentative owner decisions (2026-12-07); to be compared with the owner's
final answers.

    python3 -I tools/signet_host.py show  [--config FILE]
    python3 -I tools/signet_host.py check [--config FILE] [--no-net]

The settings come from a file (--config, or the file GZ_SIGNET_HOST_CONF names)
of `key = value` lines (`#` starts a comment), each of which an environment
variable overrides, and a driver's own flag overrides both:

  key            variable                  what
  node_datadir   GZ_SIGNET_NODE_DATADIR    the signet node's data folder (holds bitcoin.conf);
                                           node_rpc and node_cookie are derived from it
  node_conf      GZ_SIGNET_NODE_CONF       its bitcoin.conf, if not in node_datadir
  node_rpc       GZ_SIGNET_NODE_RPC        http://127.0.0.1:PORT (this machine only)
  node_cookie    GZ_SIGNET_NODE_COOKIE     the node's RPC cookie file (read at each call, never copied)
  run_area       GZ_SIGNET_RUN_AREA        the folder the runs' --out folders go in
  phrase_file    GZ_SIGNET_PHRASE_FILE     the paying wallet's phrase file: only its path is used,
                                           as {phrase_file} in --fund-cmd; nothing here opens it
  own_esplora    GZ_SIGNET_OWN_ESPLORA     our own mempool-electrs on this machine, if one runs
  servers        GZ_SIGNET_SERVERS         the public chain servers, comma separated (default:
                                           mempool.space and blockstream.info)

Nothing set is today's behaviour: no node, the two public servers, --out as
given, and a --fund-cmd that names its phrase file itself. Paths are absolute.
An unknown key, a relative path, a node RPC off this machine or a bitcoin.conf
for another chain is refused.

`check` reads, and changes nothing: the node through its RPC (getblockchaininfo,
getblockhash, getindexinfo, getnetworkinfo, getmempoolinfo only; nothing else is
sent), each server's block 0 (signet's, or it fails) and tip (unless --no-net),
the run area's folder, and the phrase
file's place and permissions (never its contents). It exits 1 if a check
fails, 0 otherwise; a missing optional setting is a note, not a failure.
Standard library only."""
import argparse
import base64
import http.client as httpclient
import json
import os
import shutil
import stat
import sys
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
CONFIG_ENV = "GZ_SIGNET_HOST_CONF"
KEYS = {
    "node_datadir": "GZ_SIGNET_NODE_DATADIR",
    "node_conf": "GZ_SIGNET_NODE_CONF",
    "node_rpc": "GZ_SIGNET_NODE_RPC",
    "node_cookie": "GZ_SIGNET_NODE_COOKIE",
    "run_area": "GZ_SIGNET_RUN_AREA",
    "phrase_file": "GZ_SIGNET_PHRASE_FILE",
    "own_esplora": "GZ_SIGNET_OWN_ESPLORA",
    "servers": "GZ_SIGNET_SERVERS",
}
PATH_KEYS = ("node_datadir", "node_conf", "node_cookie", "run_area", "phrase_file")
SIGNET_RPC_PORT = 38332            # Bitcoin Core's default RPC port on signet
LOOPBACK = ("127.0.0.1", "localhost", "::1")
# The methods `check` may call: questions only. The driver's own list (signet-milestones.py NODE_METHODS)
# adds the reads a run needs and sendrawtransaction; this tool never broadcasts.
CHECK_METHODS = ("getblockchaininfo", "getblockhash", "getindexinfo", "getnetworkinfo", "getmempoolinfo")
# Block 0 of the default signet (Bitcoin Core's chainparams): every server and the node must give it. A custom
# signet (signetchallenge) and every other chain have another one.
SIGNET_GENESIS = "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6"
TIP_SPREAD = 2                     # blocks a server's tip may differ from the node's, or from another server's
FLOOR_BTC_KVB = 0.000001           # 0.1 sat/vB, the owner's fee rate: the node must relay it


class ConfigError(ValueError):
    pass


class HostConfig:
    """The settings, each with where it came from ("file", "env", "derived" or "default")."""

    def __init__(self):
        self.values = {k: "" for k in KEYS}
        self.source = {k: "default" for k in KEYS}
        self.file = ""

    def __getattr__(self, k):
        if k in KEYS:
            return self.values[k]
        raise AttributeError(k)

    def server_list(self):
        """The servers as given (URL or URL=OPERATOR), in order: the driver's --server."""
        return [s.strip() for s in self.values["servers"].split(",") if s.strip()]

    def server_urls(self):
        """The servers' URLs alone, in order."""
        # Splitting at the last "=" is safe: a URL with "=" in it has a query, which the driver refuses.
        return [s.rpartition("=")[0] if "=" in s else s for s in self.server_list()]


def read_file(path):
    """The `key = value` lines of a host config file."""
    out = {}
    with open(path) as f:
        for n, line in enumerate(f, 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            k, eq, v = line.partition("=")
            k, v = k.strip(), v.strip()
            if not eq or k not in KEYS:
                raise ConfigError("%s:%d: not a known `key = value` line (keys: %s)" % (path, n, ", ".join(KEYS)))
            if k in out:
                raise ConfigError("%s:%d: %s is given twice" % (path, n, k))
            out[k] = v
    return out


def node_conf_settings(conf):
    """rpcport and rpccookiefile for signet from a bitcoin.conf: the [signet] section over the top
    lines, except rpcport, which Bitcoin Core takes on signet only from [signet] (a top-level one is
    ignored there, as Core does). A conf for another chain, or for a custom signet (signetchallenge), is
    refused (the runs are on the default signet only)."""
    top, sig, section = {}, {}, ""
    with open(conf) as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            if line.startswith("[") and line.endswith("]"):
                section = line[1:-1].strip()
                continue
            k, _, v = line.partition("=")
            k, v = k.strip(), v.strip()
            if section == "":
                top[k] = v
            elif section == "signet":
                sig[k] = v
    chain = top.get("chain") or ("signet" if top.get("signet") == "1" else
                                 "test" if top.get("testnet") == "1" else
                                 "testnet4" if top.get("testnet4") == "1" else
                                 "regtest" if top.get("regtest") == "1" else "main")
    if chain != "signet":
        raise ConfigError("the node's bitcoin.conf is for %s, not signet" % chain)
    if "signetchallenge" in top or "signetchallenge" in sig:
        raise ConfigError("the node's bitcoin.conf names a signetchallenge: a custom signet, not the default one")
    merged = dict(top, **sig)
    port = sig.get("rpcport", "")
    if port and not port.isdigit():
        raise ConfigError("the node's bitcoin.conf has rpcport %r" % port)
    return int(port) if port else SIGNET_RPC_PORT, merged.get("rpccookiefile", "")


def node_rpc_url(url):
    """The node's RPC URL, checked: http to this machine, with a port (the driver's rule)."""
    u = urllib.parse.urlsplit(url)
    try:
        port = u.port
    except ValueError:
        port = None
    if u.scheme != "http" or u.hostname not in LOOPBACK or not port or u.username or u.password \
            or u.path not in ("", "/") or u.query:
        raise ConfigError("node_rpc is the node's RPC on this machine: http://127.0.0.1:PORT")
    return "http://%s:%d" % ("[::1]" if u.hostname == "::1" else u.hostname, port)


def load(path=None, environ=None):
    """The host config: the file (path, or the one CONFIG_ENV names), each key overridden by its
    variable, then the node's RPC and cookie derived from node_datadir where not given."""
    environ = os.environ if environ is None else environ
    cfg = HostConfig()
    path = path or environ.get(CONFIG_ENV, "")
    if path:
        if not os.path.isabs(path):
            raise ConfigError("the host config is named by an absolute path, not %r" % path)
        cfg.file = path
        for k, v in read_file(path).items():
            cfg.values[k], cfg.source[k] = v, "file"
    for k, var in KEYS.items():
        if environ.get(var):
            cfg.values[k], cfg.source[k] = environ[var], "env"
    for k in PATH_KEYS:
        v = cfg.values[k]
        if v and not os.path.isabs(v):
            raise ConfigError("%s is an absolute path, not %r" % (k, v))
        if v:
            cfg.values[k] = os.path.normpath(v)
    if cfg.node_datadir or cfg.node_conf:
        conf = cfg.node_conf or os.path.join(cfg.node_datadir, "bitcoin.conf")
        port, cookie = SIGNET_RPC_PORT, ""
        if os.path.exists(conf):
            port, cookie = node_conf_settings(conf)
        elif cfg.node_conf:
            raise ConfigError("node_conf: no such file")
        if not cfg.node_rpc:
            cfg.values["node_rpc"], cfg.source["node_rpc"] = "http://127.0.0.1:%d" % port, "derived"
        if not cfg.node_cookie and cfg.node_datadir:
            # rpccookiefile is relative to the network's folder unless absolute (Bitcoin Core's rule).
            c = cookie or ".cookie"
            if not os.path.isabs(c):
                c = os.path.join(cfg.node_datadir, "signet", c)
            cfg.values["node_cookie"], cfg.source["node_cookie"] = os.path.normpath(c), "derived"
    if cfg.node_rpc:
        cfg.values["node_rpc"] = node_rpc_url(cfg.node_rpc)
        if not cfg.node_cookie:
            raise ConfigError("node_rpc needs node_cookie (or node_datadir to derive it from)")
    elif cfg.node_cookie:
        raise ConfigError("node_cookie without node_rpc (or node_datadir)")
    return cfg


def resolve_out(out, cfg):
    """--out: a bare name goes in the run area (when one is set); a path is taken as given."""
    if cfg.run_area and out and os.sep not in out and out not in (".", ".."):
        return os.path.join(cfg.run_area, out)
    return out


def inside(path, folder):
    path, folder = os.path.realpath(path), os.path.realpath(folder)
    return path == folder or path.startswith(folder.rstrip(os.sep) + os.sep)


def in_git_tree(path):
    p = os.path.realpath(path)
    while True:
        if os.path.exists(os.path.join(p, ".git")):
            return p
        up = os.path.dirname(p)
        if up == p:
            return ""
        p = up


def phrase_file_problem(path, run_area=""):
    """Why the paying wallet's phrase file may not be used, or "" if it may. Only its place and
    permissions are looked at (os.stat); it is never opened. It must be a regular file of this user,
    closed to everyone else, not a symbolic link, outside the run area (the run's public proof) and
    outside any git work tree (it is never committed), in a folder of this user closed to everyone else
    (mode 700, runbook 4.1)."""
    if not path:
        return "no phrase file is configured (phrase_file, GZ_SIGNET_PHRASE_FILE)"
    if not os.path.isabs(path):
        return "the phrase file's path is not absolute"
    try:
        st = os.lstat(path)
    except OSError as e:
        return "the phrase file cannot be found (%s)" % e.strerror
    if stat.S_ISLNK(st.st_mode):
        return "the phrase file is a symbolic link (name the file itself)"
    if not stat.S_ISREG(st.st_mode):
        return "the phrase file is not a regular file"
    if st.st_uid != os.geteuid():
        return "the phrase file belongs to another user"
    if st.st_mode & 0o077:
        return "the phrase file is open to others (mode %o; it must be 600 or 400)" % stat.S_IMODE(st.st_mode)
    if run_area and inside(path, run_area):
        return "the phrase file is inside the run area (the run's folders are its public proof)"
    if in_git_tree(path):
        return "the phrase file is inside a git work tree (it is never committed)"
    d = os.stat(os.path.dirname(os.path.realpath(path)))
    if d.st_uid != os.geteuid():
        return "the phrase file's folder belongs to another user"
    if d.st_mode & 0o077:
        return "the phrase file's folder is open to others (mode %o; it must be 700)" % stat.S_IMODE(d.st_mode)
    return ""


class ReadOnlyRpc:
    """The node's RPC for `check`: CHECK_METHODS only, refused before anything is sent otherwise."""

    def __init__(self, url, cookie_file):
        u = urllib.parse.urlsplit(node_rpc_url(url))
        self.host, self.port, self.cookie_file = u.hostname, u.port, cookie_file

    def call(self, method, *params):
        if method not in CHECK_METHODS:
            raise ValueError("the node's RPC is read-only here: %s is not called" % method)
        with open(self.cookie_file) as f:
            auth = base64.b64encode(f.read().strip().encode()).decode()
        c = httpclient.HTTPConnection(self.host, self.port, timeout=30)
        try:
            c.request("POST", "/", json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
                      {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
            resp = c.getresponse()
            body = resp.read()
        finally:
            c.close()
        if resp.status in (401, 403):
            raise RuntimeError("the node refused the cookie (HTTP %d)" % resp.status)
        r = json.loads(body)
        if r.get("error"):
            raise RuntimeError("%s: %s" % (method, r["error"].get("message")))
        return r["result"]


class Report:
    def __init__(self):
        self.fails = 0

    def __call__(self, kind, what):
        print("%-5s %s" % (kind, what), flush=True)
        if kind == "FAIL":
            self.fails += 1


def check_node(cfg, say):
    """The node: signet, synced, the transaction index synced, relaying 0.1 sat/vB. Its tip, or None."""
    if not cfg.node_rpc:
        say("note", "node: none configured (node_datadir or node_rpc); the runs use the public servers only")
        return None
    if not os.access(cfg.node_cookie, os.R_OK):
        say("FAIL", "node: its cookie file cannot be read by this user")
        return None
    rpc = ReadOnlyRpc(cfg.node_rpc, cfg.node_cookie)
    try:
        info = rpc.call("getblockchaininfo")
        block0 = rpc.call("getblockhash", 0)
        idx = rpc.call("getindexinfo")
        net = rpc.call("getnetworkinfo")
        mp = rpc.call("getmempoolinfo")
    except (OSError, ValueError, RuntimeError, httpclient.HTTPException) as e:
        say("FAIL", "node: no answer at its RPC (%s)" % str(e)[:160])
        return None
    say("ok" if info.get("chain") == "signet" else "FAIL", "node: chain %s" % info.get("chain"))
    if info.get("chain") != "signet":
        return None
    say("ok" if block0 == SIGNET_GENESIS else "FAIL", "node: block 0 %s" % (
        "is signet's" if block0 == SIGNET_GENESIS else "%s, not signet's (a custom signet?)" % str(block0)[:64]))
    if block0 != SIGNET_GENESIS:
        return None
    synced = not info.get("initialblockdownload") and info.get("blocks") == info.get("headers")
    say("ok" if synced else "FAIL", "node: height %s of %s headers%s" % (
        info.get("blocks"), info.get("headers"), "" if synced else ", still syncing"))
    say("ok", "node: %s, %s peer connections" % (net.get("subversion"), net.get("connections")))
    tx = idx.get("txindex", {})
    say("ok" if tx.get("synced") else "note", "node: transaction index %s" % (
        "synced at %s" % tx.get("best_block_height") if tx.get("synced") else
        "absent or behind (the driver then answers only the tip, coins and its mempool)"))
    floor = max(float(mp.get("minrelaytxfee", 1)), float(mp.get("mempoolminfee", 1)))
    say("ok" if floor <= FLOOR_BTC_KVB + 1e-12 else "note",
        "node: relay floor %.1f sat/vB (the runs pay 0.1)" % (floor * 1e5))
    if info.get("pruned"):
        say("note", "node: pruned (old transactions are not served)")
    return info.get("blocks") if synced else None


def server_get(url, path):
    req = urllib.request.Request(url.rstrip("/") + path, headers={"User-Agent": "gazpacho-check"})
    with urllib.request.urlopen(req, timeout=20) as r:
        return r.read().decode().strip()


def check_servers(cfg, node_tip, say):
    """Each server (our own first, then the public ones): block 0 must be signet's, and its tip near
    the node's, or, with no node, near every other server's."""
    servers = cfg.server_urls() or [u for u, _ in DEFAULT_SERVERS]
    if cfg.own_esplora:
        servers = [cfg.own_esplora] + servers
    tips = {}
    for url in servers:
        try:
            block0 = server_get(url, "/block-height/0")
            tip = int(server_get(url, "/blocks/tip/height"))
        except (OSError, ValueError) as e:
            say("FAIL", "server %s: no answer (%s)" % (url, str(e)[:120]))
            continue
        if block0 != SIGNET_GENESIS:
            say("FAIL", "server %s: block 0 is %s, not signet's (another chain)" % (url, block0[:64]))
            continue
        tips[url] = tip
        near = node_tip is None or abs(tip - node_tip) <= TIP_SPREAD
        say("ok" if near else "FAIL", "server %s: signet, tip %d%s" % (
            url, tip, "" if node_tip is None else " (the node: %d)" % node_tip))
    if node_tip is None and tips:
        spread = max(tips.values()) - min(tips.values())
        say("ok" if spread <= TIP_SPREAD else "FAIL", "servers: their tips are %d block(s) apart" % spread)


def check_run_area(cfg, say):
    if not cfg.run_area:
        say("note", "run area: none configured (run_area); each --out must then be a path")
        return
    if not os.path.isdir(cfg.run_area):
        say("FAIL", "run area: not a folder (make it with mode 700 first)")
        return
    st = os.stat(cfg.run_area)
    say("ok" if st.st_uid == os.geteuid() and not st.st_mode & 0o022 else "FAIL",
        "run area: this user's, mode %o" % stat.S_IMODE(st.st_mode))
    say("ok" if os.access(cfg.run_area, os.W_OK) else "FAIL", "run area: writable")
    g = in_git_tree(cfg.run_area)
    say("FAIL" if g else "ok", "run area: %s" % ("inside a git work tree" if g else "outside any git work tree"))
    free = shutil.disk_usage(cfg.run_area).free
    say("ok" if free >= 2 << 30 else "note", "run area: %.1f GB free" % (free / (1 << 30)))
    runs = sorted(n for n in os.listdir(cfg.run_area) if os.path.exists(os.path.join(cfg.run_area, n, "state.json")))
    say("ok", "run area: %d run(s) with a state.json%s" % (len(runs), (": " + ", ".join(runs)) if runs else ""))


def check_phrase_file(cfg, say):
    if not cfg.phrase_file:
        say("note", "phrase file: none configured (phrase_file); needed only by a --fund-cmd naming {phrase_file}")
        return
    why = phrase_file_problem(cfg.phrase_file, cfg.run_area)
    say("FAIL" if why else "ok", "phrase file: %s" % (why or "in place, this user's only (not opened)"))


def check_ports(say):
    try:
        with open("/proc/sys/net/ipv4/ip_local_port_range") as f:
            lo, hi = (int(x) for x in f.read().split())
    except (OSError, ValueError):
        say("note", "ports: the ephemeral range cannot be read")
        return
    clash = lo <= 29999 and hi >= 20000
    say("note" if clash else "ok", "ports: ephemeral range %d-%d%s" % (
        lo, hi, " overlaps the hosts' 20000-29999 (the driver skips the overlap)" if clash else ""))


DEFAULT_SERVERS = (("https://mempool.space/signet/api", "mempool.space"),
                   ("https://blockstream.info/signet/api", "blockstream.info"))


def show(cfg):
    print("config file: %s" % (cfg.file or "none"))
    for k in KEYS:
        print("%-13s %-8s %s" % (k, cfg.source[k], cfg.values[k] or "-"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("what", choices=("show", "check"))
    ap.add_argument("--config", default="", help="the host config file (default: $%s)" % CONFIG_ENV)
    ap.add_argument("--no-net", action="store_true", help="check: do not ask the public servers")
    a = ap.parse_args(argv)
    try:
        cfg = load(a.config or None)
    except (ConfigError, OSError) as e:
        print("FAIL  host config: %s" % e)
        return 1
    show(cfg)
    if a.what == "show":
        return 0
    say = Report()
    tip = check_node(cfg, say)
    if not a.no_net:
        check_servers(cfg, tip, say)
    check_run_area(cfg, say)
    check_phrase_file(cfg, say)
    check_ports(say)
    print("%s: %d check(s) failed" % ("FAIL" if say.fails else "PASS", say.fails))
    return 1 if say.fails else 0


if __name__ == "__main__":
    sys.exit(main())
