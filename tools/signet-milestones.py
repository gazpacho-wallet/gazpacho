#!/usr/bin/env python3
"""The Slice 1.5 signet milestone set (docs/SLICE-1.5-PLAN.md 6.3), one
milestone per run, against a chain backend of the caller's choice: a regtest
pair of our own (the dry run) or signet through the public servers of two
operators. The runbook is docs/runbooks/slice-1.5-signet.md.

    python3 -I tools/signet-milestones.py --list [--chain signet]
    python3 -I tools/signet-milestones.py --chain regtest --bitcoin-bin DIR \\
        --program BUILD/program/gazpacho-test --chain-tool BUILD/ports/chain/gz-chain-test \\
        --milestone NAME --out DIR
    python3 -I tools/signet-milestones.py --chain signet --standing-approval \\
        --program BUILD/program/gazpacho-test --chain-tool BUILD/ports/chain/gz-chain \\
        --milestone NAME --out DIR [--fund-cmd 'COMMAND {address} {sat} {change}' --change-index N]
        [--host-config FILE]

This host's settings (tools/signet_host.py, docs/runbooks/signet-new-host.md;
--host-config or $GZ_SIGNET_HOST_CONF, each key overridable by its variable),
on signet only: our own node's RPC and cookie (--node-rpc, --node-cookie),
--own-esplora and --server where no flag names them; the run area, where a
bare --out NAME goes; and the paying wallet's phrase file, which {phrase_file}
in --fund-cmd stands for (its place and permissions are checked; the driver
never opens it, and no path of this host is written into the run's folder).
Every server and the node must give the default signet's block 0 before the
run uses them. When the run's public servers are not the default pair,
--fund-cmd must pass them on ({servers}: --server URL --operator NAME each, as
gz-wallet-tx takes them) or name its own --server.

Milestones (the plan's order, 6.1: S12 first):
  s12   S12, packages and TRUC (2.12): the package-endpoint probe on every
        server (nothing broadcast); on regtest also steps 2 and 3, a
        zero-fee version-3 parent refused alone and taken as a package.
        Step 4, a real tree step as a package, runs inside s1 --kickoff package.
  s5    S5, the host never funds (2.5): --test-never-fund; the members
        abandon the creation 36 blocks after their ack; --test-spend-coin
        spends the planned input back to the host; the members show it dead.
  s1    S1, the host recovers by its timeouts (2.1): host + 3; the root
        kickoff after burial (alone, or --kickoff package for S12 step 4);
        at tip L-1 the host's spends are refused as non-final by every
        server; at tip L they are sent and mined; the ledger balances.
  life  F2, the full life (6.3) at host + 4: S2 at depth 2 and S3 through the
        members' own leave-alone (P4), S4 (the host's sweep of the untouched
        branch, with the --test-owed refusal first); then the host's program
        sweeps what is left in the tree (P5, #181: the leaves' channel
        outputs from H_leaf, their spare liquidity after 144 blocks).
  wide  F1, host + 9 at depth 3, every member a different path (runbook
        section 10): S2 at depth 3 and S3 by P4; CRASH killed during S2's
        exit and started again; RESTORE started from its backup; S4, CRASH,
        RESTORE and STAY online at the host's sweep, OFF offline until after
        it; then the host's program sweeps what is left in the tree (P5,
        #181); every member's root output accounted to the satoshi.
  s6    S6 run B (2.6): host + 4, lifetime 72 and wind-down 40, the funding
        held 45 blocks (--test-fund-after-blocks): every member abandons it at
        its deadline and refuses it at the late burial; the host recovers it
        as S1.
  s9    S9 (2.9): --test-abort-after-partials, the host stopped at its cancel:
        no attempt 2, no funding; each member's journal ends attempt 1
        Abandoned, then Dead once the host's coin is spent back.
  s10   S10 part 2 (2.10): m1 --test-withhold-ack, minimum = target = 4: no
        funding; the others abandon at their deadline, then Dead.

Each run writes, under --out: WALKTHROUGH.md (who did what, the command, the
txids printed, the tip, the UTC and US Eastern time of every step),
state.json (every step done and what it recorded), results.json, the
ledger's output, tree.txt (the host's signed tree, sweep-tree lines), and
PRIVATE/ (every party's data folder: it opens the wallets; never shared).

Chain-only steps resume: run the same command again on the same --out after
an interruption (the server's daily restart) and the driver carries on from
the last step it finished. The coin is part of that: the request for it and
the coin itself are recorded as they happen, before any live party starts,
so a resumed run waits for the coin it asked for and never pays twice. A step
with live parties (the lobby, the round, the burial wait, S5's verdicts) does
not resume; the runbook says what to do.

The network. Every question goes to every source that answers: the two
public servers, and our own node's RPC if --node-rpc names it (read-only
calls and sendrawtransaction only). A source that fails (no connection, a
dropped one, a timeout, a 429 or 5xx) rests, with a growing pause, and the
others answer meanwhile; it is logged once when it goes and once when it is
back. With none answering the driver waits, up to --net-patience-s, then
stops (NetworkDown), resumable. The lobby starts only when both public
servers answer (the programs ask them). On signet the driver and the
programs read the servers every --poll-s (120 s), and the drivers of one run
area read the tip together (a file beside their --out folders). With
--own-esplora URL, our own mempool-electrs on this machine (operator
this-machine, the same node as --node-rpc) is the first server, for the
driver, the programs, gz-chain (packages) and the ledger; the public servers
stay listed after it as the second operator, and the lobby then also waits
for it to answer.

A server that goes in mid-begin (the runbook, section 6): a program's start
refused for a server that did not answer is tried again with a growing pause,
and so is a lobby open answered coins_unknown; neither has started or opened
anything, and no coin is ever asked for twice. The ledger cuts off each
request at --ledger-timeout-s and asks the same server again (--ledger-retries).
--server URL names the public chain servers (each operator derived from its
host, as the programs do); --own-esplora URL puts our own mempool-electrs on
this machine first (operator this-machine), an extra view that never counts
as one of the two independent operators: every program, gz-chain and the
ledger need two public operators. With more than two servers, each gets
those that answer, if two public operators are among them.
--start-gap-s starts the factories of one run area one at a time.

Fail-closed rules. On signet the driver refuses:
  - without --standing-approval (the owner's standing approval for signet
    runs and recoveries; the coordinator passes it);
  - a milestone not built yet (none today; F10's close is built: #214);
  - a fee rate other than 0.1 sat/vB (the owner's rule), and any network
    but signet or regtest.
Every fee is 0.1 sat/vB. Standard library only (and the test harness in
tests/program)."""
import argparse
import base64
import datetime
import hashlib
import http.client as httpclient
import importlib.util
import json
import os
import re
import shlex
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.join(ROOT, "tests", "program"))
import gzp_harness  # noqa: E402
from gzp_harness import Proc, cmd, kill_all, passphrase_file  # noqa: E402
import lobby  # noqa: E402
import regtest_kit as rk  # noqa: E402
import slice1  # noqa: E402
sys.path.insert(0, os.path.join(ROOT, "tools"))
import signet_host  # noqa: E402
import signet_pay  # noqa: E402

_spec = importlib.util.spec_from_file_location("chain_ledger", os.path.join(ROOT, "tools", "chain-ledger.py"))
ledger_mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ledger_mod)
parse_tx = ledger_mod.parse_tx

SIGNET_SERVERS = (("https://mempool.space/signet/api", "mempool.space"),
                  ("https://blockstream.info/signet/api", "blockstream.info"))
OPERATOR_RE = re.compile(r"[a-z0-9][a-z0-9.-]{0,62}")
FEE_RATE_SAT_KVB = 100        # 0.1 sat/vB: the owner's rule, and T1's tree rate
CHANNEL_SAT = 10000           # integration F14: a host + 3 factory fits one 0.001 coin
LIFETIME, WINDDOWN = 144, 36  # T1: E = the tip at the begin + 180
# The host's lobby port: from this fixed range, never the kernel's ephemeral range
# (/proc/sys/net/ipv4/ip_local_port_range, 32768-60999 on the build server), where an outgoing connection
# (hours later, after the daily reboot) could hold it when the host starts again (runbook 10.7).
LOBBY_PORTS = (20000, 29999)
EPHEMERAL_RANGE = "/proc/sys/net/ipv4/ip_local_port_range"
BURIAL = 3                    # B
RETRY_CAP_S = 300             # the program's chain backoff cap after a failure (ports/chain, retry_max_ms)
DEADLINE_BLOCKS = 36          # the members' funding deadline after their ack
S6_LIFETIME, S6_WINDDOWN = 72, 40   # S6 run B (plan 2.6): E = begin + 112
S6_HOLD = 45                  # S6: the funding held 45 blocks after the last ack, past the deadline (ack + 36);
                              # host + 4, every leaf at depth 2: leave_by = E - 66 = begin + 46 < burial + B + 1
S9_UNFINISHED_MS = 20000      # S9 on regtest only: the members' shortened unfinished deadline (an hour on signet)
OP_RETURN_CHILD = "6a04677a7037"
P2A = "51024e73"
ANCHOR_SAT = 240
UA = {"User-Agent": "gazpacho-test"}


# ---------------------------------------------------------------- milestones

class Milestone:
    def __init__(self, name, members, fund_sat, signet_ready, why, about, built=True):
        self.name, self.members, self.fund_sat = name, members, fund_sat
        self.signet_ready, self.why, self.about = signet_ready, why, about
        self.built = built          # False: a placeholder; refused on signet, skipped (exit 77) on regtest


MILESTONES = {
    "s12": Milestone("s12", 0, 0, True, "", "S12 probe (regtest: and steps 2-3)"),
    "s5": Milestone("s5", 3, 100000, True, "", "S5 never funded, host + 3"),
    "s1": Milestone("s1", 3, 100000, True, "", "S1 host timeout recovery, host + 3"),
    "life": Milestone("life", 4, 150000, True, "", "F2 full life host + 4: S2 depth 2, S3, S4"),
    "wide": Milestone("wide", 9, 350000, True, "", "F1 host + 9 depth 3, nine paths"),
    "s6": Milestone("s6", 4, 100000, True, "", "F7 S6 funded too late, host + 4"),
    "s9": Milestone("s9", 4, 100000, True, "", "F8 S9 abort after partials, host + 4"),
    "s10": Milestone("s10", 4, 100000, True, "", "F9 S10 an ack withheld, host + 4"),
    "close": Milestone("close", 4, 100000, True, "", "F10 S14 cooperative close, host + 4"),
    # Signet: the change that opens the solo switch in the test build makes this one ready; until then the host's
    # program refuses the funding by name (exit-plan-refused-tree), and the coin would be asked for in vain.
    "pay": Milestone("pay", 3, signet_pay.S.COIN_SAT, False, "no build funds a solo factory yet (the switch is closed)",
                     "a solo factory's payment life, host + 3"),
}


# ---------------------------------------------------------------- record keeping

def utc_now():
    return datetime.datetime.now(datetime.timezone.utc)


def eastern(t):
    """US Eastern time without a time-zone database: EDT from the second Sunday of March 2:00
    to the first Sunday of November 2:00 (local), else EST."""
    y = t.year

    def sunday(month, nth):
        d = datetime.datetime(y, month, 1, tzinfo=datetime.timezone.utc)
        d += datetime.timedelta(days=(6 - d.weekday()) % 7 + 7 * (nth - 1))
        return d
    start = sunday(3, 2) + datetime.timedelta(hours=7)    # 2:00 EST = 07:00 UTC
    end = sunday(11, 1) + datetime.timedelta(hours=6)     # 2:00 EDT = 06:00 UTC
    dst = start <= t < end
    return (t - datetime.timedelta(hours=4 if dst else 5)).strftime("%Y-%m-%d %H:%M ") + ("EDT" if dst else "EST")


class Record:
    """WALKTHROUGH.md (the written walkthrough, plan 5.1's form) and state.json (resume)."""

    def __init__(self, out):
        self.out = out
        self.path = os.path.join(out, "state.json")
        self.state = {"steps": {}, "values": {}}
        if os.path.exists(self.path):
            with open(self.path) as f:
                self.state = json.load(f)
        self.failures = []
        self.hooks = []           # f(step) after each step is saved: the dry run's faults (--test-*)

    def save(self):
        tmp = self.path + ".tmp"
        with open(tmp, "w") as f:
            json.dump(self.state, f, indent=2, sort_keys=True)
            f.flush()
            os.fsync(f.fileno())          # what is written ahead of a payment must outlive the machine's stop
        os.replace(tmp, self.path)
        d = os.open(self.out, os.O_RDONLY)
        try:
            os.fsync(d)
        finally:
            os.close(d)

    def log(self, who, what, tip=None):
        t = utc_now()
        line = "- %s UTC (%s)%s **%s**: %s" % (t.strftime("%Y-%m-%d %H:%M:%S"), eastern(t),
                                             "" if tip is None else ", tip %d," % tip, who, what)
        print(line, flush=True)
        with open(os.path.join(self.out, "WALKTHROUGH.md"), "a") as f:
            f.write(line + "\n")

    def check(self, cond, what):
        self.log("check", ("ok: " if cond else "FAIL: ") + what)
        if not cond:
            self.failures.append(what)
        return cond

    def done(self, step):
        return step in self.state["steps"]

    def finish(self, step, **values):
        self.state["steps"][step] = utc_now().strftime("%Y-%m-%dT%H:%M:%SZ")
        self.state["values"].update(values)
        self.save()
        for h in list(self.hooks):
            h(step)

    def point(self, name):
        """A moment the dry run may stop the driver at, recorded nowhere (as a crash there would be)."""
        for h in list(self.hooks):
            h(name)

    def __getitem__(self, k):
        return self.state["values"][k]

    def get(self, k, d=None):
        return self.state["values"].get(k, d)


# ---------------------------------------------------------------- the host's lobby port

def ephemeral_range(path=EPHEMERAL_RANGE):
    """(low, high) of the kernel's ephemeral ports; fails closed (the whole port space) if unreadable."""
    try:
        with open(path) as f:
            lo, hi = (int(x) for x in f.read().split()[:2])
        return lo, hi
    except (OSError, ValueError):
        return 1, 65535


def port_free(port):
    """Nothing listens on or holds 127.0.0.1:port (SO_REUSEADDR: a TIME_WAIT left by the last run does not
    count, as it does not stop the host's own bind)."""
    s = socket.socket()
    try:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("127.0.0.1", port))
        return True
    except OSError:
        return False
    finally:
        s.close()


def lobby_port(seed, path=EPHEMERAL_RANGE):
    """A free port of LOBBY_PORTS outside the ephemeral range, the scan starting at an offset from `seed`
    (the run's folder) so that runs started together pick different ports. None if there is none."""
    lo, hi = LOBBY_PORTS
    elo, ehi = ephemeral_range(path)
    ports = [p for p in range(lo, hi + 1) if not elo <= p <= ehi]
    if not ports:
        return None
    start = int(hashlib.sha256(seed.encode()).hexdigest(), 16) % len(ports)
    for p in ports[start:] + ports[:start]:
        if port_free(p):
            return p
    return None


# ---------------------------------------------------------------- addresses (BIP 173, BIP 350)

BECH32_CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"
BECH32M_CONST = 0x2BC830A3


def _bech32_polymod(values):
    gen = (0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3)
    chk = 1
    for v in values:
        b = chk >> 25
        chk = (chk & 0x1FFFFFF) << 5 ^ v
        for i in range(5):
            chk ^= gen[i] if (b >> i) & 1 else 0
    return chk


def address_script(address, hrp):
    """The output script a segwit address pays (BIP 173 for version 0, BIP 350 for 1 to 16), checked
    against the network's prefix `hrp` ("tb" signet, "bcrt" regtest). ValueError for anything else: the
    driver never guesses a script."""
    a = address.lower()
    if address != a and address != address.upper():
        raise ValueError("mixed case address")
    pos = a.rfind("1")
    if a[:pos] != hrp or len(a) > 90 or len(a) - pos - 1 < 7:
        raise ValueError("not a %s1 segwit address: %s" % (hrp, address))
    try:
        data = [BECH32_CHARSET.index(c) for c in a[pos + 1:]]
    except ValueError:
        raise ValueError("not a bech32 address: %s" % address)
    const = _bech32_polymod([ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp] + data)
    ver, body = data[0], data[1:-6]
    if ver > 16 or const != (1 if ver == 0 else BECH32M_CONST):
        raise ValueError("bad checksum or version: %s" % address)
    acc, bits, prog = 0, 0, []
    for v in body:
        acc, bits = (acc << 5) | v, bits + 5
        while bits >= 8:
            bits -= 8
            prog.append((acc >> bits) & 0xFF)
    if bits >= 5 or (acc & ((1 << bits) - 1)):
        raise ValueError("bad padding: %s" % address)
    if not 2 <= len(prog) <= 40 or (ver == 0 and len(prog) not in (20, 32)):
        raise ValueError("bad witness program length: %s" % address)
    return bytes([ver + 0x50 if ver else 0, len(prog)] + prog).hex()


class PortBusy(RuntimeError):
    pass


# Every program this driver started (World._spawn), whichever World started it: whatever ends the
# driver (a check that failed, NetworkDown past the patience, any exception), main() stops those still
# running, so no host or member is left running without its driver (F8, signet run 3).
STARTED = []


def stop_started(rec):
    """Stops every program this driver started that still runs; logs who. The number stopped."""
    left = [p for p in STARTED if p and p.p.poll() is None]
    if left:
        kill_all(left)
        for p in left:
            try:
                p.p.wait(timeout=30)
            except subprocess.TimeoutExpired:
                pass
        try:
            rec.log("driver", "stopped the %d program%s it started that still ran: %s" % (
                len(left), "" if len(left) == 1 else "s", ", ".join(p.name for p in left)))
        except OSError:
            pass                # a closed terminal: the programs are stopped all the same
    del STARTED[:]
    return len(left)


# A program's start refused because no chain server answered its first question (program/pchain.c,
# gzp_chain_client_open; one gone of several does not refuse it: it starts waiting, local-api.md
# 20.3.1), or because its servers' first tip read gave a passing verdict (gzp_chain_open_sources: the
# servers contradict each other for a moment, "servers-disagree", as when their tips are blocks apart;
# "no-quorum" and "unreachable" for servers that count as one operator): nothing of the program ran, so
# it is started again (bounded by the backend's patience). Any other refusal (another network, a
# malformed answer) is not retried.
REFUSED_START = (r"gazpacho: (?:no chain source could be checked: |cannot read the chain tip: "
                 r"(?:servers-disagree|no-quorum|server-lagging|unreachable)\b)")
COINS_UNKNOWN = r"command-result id=\S+ status=409 error=coins_unknown"
OPEN_REFUSED = r"command-result id=\S+ status=4\d\d error=\S+"


# ---------------------------------------------------------------- the chain servers (--server)

def loopback(url):
    return urllib.parse.urlsplit(url).hostname in LOOPBACK


def redact(url):
    """The URL with any user and password replaced, for an error message (never printed in clear)."""
    u = urllib.parse.urlsplit(url)
    if u.username is None and u.password is None:
        return url
    host = u.netloc.rpartition("@")[2]
    return urllib.parse.urlunsplit((u.scheme, "***@" + host, u.path, u.query, u.fragment))


def operator_of(url):
    """The operator the programs themselves name a server by (ports/chain/chain.c gz_operator_from_host):
    every name of this machine is one operator, this-machine; an IPv4 address is its own; any other host
    name, its last two labels. The driver passes this name, never one typed on its command line, so a
    name cannot make two servers of one operator count as two (revdr M2)."""
    host = (urllib.parse.urlsplit(url).hostname or "").rstrip(".")
    if host in LOOPBACK:
        return OWN_OPERATOR
    if re.fullmatch(r"(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(\.(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)){3}", host):
        return host
    return ".".join(host.split(".")[-2:])


def public_operators(servers):
    """The distinct operators of `servers` that are not this machine. Our own mempool-electrs reads our
    own node (the one --node-rpc names), so it is never one of the independent operators (revdr H1)."""
    return {op for _, op in servers if op != OWN_OPERATOR}


def parse_servers(specs):
    """--server URL[=OPERATOR], in order (the first is asked first, and takes packages first): a tuple of
    (url, operator). The operator is the one the programs derive from the host (operator_of); a name given
    must be that one. Refused (ValueError, the URL's user and password never in the message): not https
    (http only on this machine); a user or password in the URL; a server on this machine without a port
    (own_esplora_url's rule); a query or fragment; a name that differs from the host's operator; a server
    twice; fewer than two public operators (our own server is an extra view, never one of the two)."""
    out = []
    for spec in specs:
        url, named = spec, None
        if "=" in spec:                     # a URL with "=" in it has a query, refused below
            url, _, named = spec.rpartition("=")
        u = urllib.parse.urlsplit(url)
        shown = redact(url)
        try:
            port = u.port
        except ValueError:
            port = -1
        if u.username is not None or u.password is not None or "@" in u.netloc:
            raise ValueError("--server %s: no user or password in a server's URL (a secret is never an argument)"
                             % shown)
        if u.scheme not in ("https", "http") or not u.hostname or port == -1 or (u.scheme == "http" and not loopback(url)):
            raise ValueError("--server %s: https, or http only on this machine (127.0.0.1, localhost, [::1])" % shown)
        if u.query or u.fragment:
            raise ValueError("--server %s: no query or fragment" % shown)
        if loopback(url):
            url = own_esplora_url(url)          # this machine: a port, nothing else (#248's rule)
        op = operator_of(url)
        if named is not None and named != op:
            raise ValueError("--server %s: the programs name this server's operator %s, not %s (the operator is "
                             "derived from the host, never chosen)" % (shown, op, named))
        url = url.rstrip("/")
        if url in [x for x, _ in out]:
            raise ValueError("--server %s is given twice" % shown)
        out.append((url, op))
    if len(public_operators(out)) < 2:
        raise ValueError("--server: at least two public operators (our own server on this machine is an extra "
                         "view and never counts as one: it reads our own node)")
    return tuple(out)


def enough_servers(configured, up):
    """The servers a program, gz-chain or the ledger is given now, of those that answer (`up`, in the
    configured order), or None to wait. Two configured: both, as before (each program refuses to start
    without every server it is given). More: those that answer, if two public operators or more are among
    them; our own server (this-machine) is given while it answers but never counts (revdr H1): our own
    server and one public operator is one independent operator, and waits."""
    up = [s for s in configured if s in up]
    if len(configured) <= 2:
        return up if len(up) == len(configured) else None
    if len(public_operators(up)) < 2:
        return None
    return up


# ---------------------------------------------------------------- one factory's start at a time

class StartGate:
    """--start-gap-s: the drivers of one run area start their factories one at a time (a lock file beside
    their --out folders, held from the host's start until every member joined) and at least gap_s apart
    (the end of the last start, in a second file). The lock is the kernel's (flock): a driver that dies
    lets the next one go. gap_s None: no gate."""

    def __init__(self, area, gap_s, rec):
        self.lock_path = os.path.join(area, ".factory-start.lock")
        self.last_path = os.path.join(area, ".factory-start.last")
        self.gap_s, self.rec, self.f = gap_s, rec, None

    def last(self):
        try:
            with open(self.last_path) as f:
                return float(f.read().strip())
        except (OSError, ValueError):
            return 0.0

    def __enter__(self):
        if self.gap_s is None:
            return self
        import fcntl
        self.f = open(self.lock_path, "a+")
        try:
            fcntl.flock(self.f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.rec.log("driver", "another factory of this run area is starting: waiting for it (--start-gap-s)")
            fcntl.flock(self.f, fcntl.LOCK_EX)
        wait = self.last() + self.gap_s - time.time()
        if wait > 0:
            self.rec.log("driver", "the last factory of this run area started %d s ago: waiting %d s more "
                         "(--start-gap-s %d)" % (self.gap_s - wait, wait, self.gap_s))
            time.sleep(wait)
        return self

    def __exit__(self, *exc):
        if self.f is None:
            return False
        import fcntl
        tmp = "%s.%d.tmp" % (self.last_path, os.getpid())
        try:
            with open(tmp, "w") as f:
                f.write("%.6f\n" % time.time())
            os.replace(tmp, self.last_path)
        finally:
            fcntl.flock(self.f, fcntl.LOCK_UN)
            self.f.close()
            self.f = None
        return False


# ---------------------------------------------------------------- chain backends

# A server's failure the driver waits out: no connection, a dropped connection, a timeout, or an answer
# that says "busy" (rate limits and gateway errors). Any other answer (200, 400, 404) is the server's word.
TRANSIENT_HTTP = (408, 425, 429, 500, 502, 503, 504)
# gz-chain's verdicts that mean "not reached", not "refused" (ports/chain/chain.c).
# --test-behind: how far a look-alike's tip is held back; more than the programs' allowed lag
# (GZ_MULTI_LAG_MAX_BLOCKS, 3), so their first tip read says servers-disagree.
BEHIND_BLOCKS = 4
TRANSIENT_VERDICTS = ("unreachable", "no-quorum", "server-lagging")
NODE_KEY = "node:"           # the sources' key of our own node (its RPC), beside the servers' URLs
# The node's RPC methods the driver may call: reads, and sendrawtransaction (runbook 4: never a wallet call).
NODE_METHODS = ("getblockchaininfo", "getblockhash", "getindexinfo", "getblockcount", "getrawtransaction",
                "getblockheader", "scantxoutset", "sendrawtransaction")
# Block 0 of each chain a run is on (Bitcoin Core's chainparams; signet: the default signet). Every source a
# run reads or broadcasts through must give it before it is used (NotSignet otherwise).
GENESIS = {"signet": "00000008819873e925422c1ff0f99f7cc9bbb232af63a077a480a3633bee1ef6",
           "regtest": "0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206"}
# --own-esplora: our own mempool-electrs on this machine (docs/CHAIN-SERVERS.md). It reads the same node as
# --node-rpc, so it is one operator with it, and the name every loopback server gets (ports/chain/chain.c).
OWN_OPERATOR = "this-machine"
LOOPBACK = ("localhost", "127.0.0.1", "::1")


def own_esplora_url(url):
    """--own-esplora's URL, checked: http or https, a loopback host, a port; no trailing slash.
    ValueError for anything else (a server elsewhere is not ours, and plain http leaves the machine)."""
    u = urllib.parse.urlsplit(url)
    try:
        port = u.port
    except ValueError:
        port = None
    if u.scheme not in ("http", "https") or u.hostname not in LOOPBACK or not port or u.query or u.fragment \
            or u.username or u.password:
        raise ValueError("--own-esplora is our own server on this machine: http://localhost:PORT")
    return url.rstrip("/")


class Unreachable(Exception):
    """A source that could not be asked this time (a transient failure): asked again after a pause."""


class Abstain(Exception):
    """A source that cannot answer this kind of question (the node's RPC: who spent an output, or a
    confirmed transaction without its transaction index)."""


class NetworkDown(RuntimeError):
    """No source answered for the backend's patience: the run stops; the same command resumes it."""


class NotSignet(RuntimeError):
    """A source whose block 0 is not the run's chain's (a mainnet server in the list, a custom signet
    node): the run refuses it, never waits it out."""


class FundNotReady(RuntimeError):
    """The funding command cannot be run as given ({change} without --change-index, a phrase file that
    fails its check): found before the request is recorded, so nothing was asked for and nothing paid."""


class FundDoubt(RuntimeError):
    """A funding command that may have paid without the driver knowing it did: the run stops, and is
    never paid again by this driver (runbook 5: check the paying wallet)."""


class Terminated(BaseException):
    """SIGTERM to the driver (the operator's stop): raised where the driver is, so main() records it,
    stops every program it started and the chain, and writes results.json. A BaseException, so no
    "except Exception" on the way swallows it. state.json is only ever replaced whole, so the same
    command resumes the run as before."""


def on_sigterm(signum, frame):
    signal.signal(signal.SIGTERM, signal.SIG_IGN)     # once: a second SIGTERM never cuts the cleanup short
    raise Terminated()


class TestRestart(Exception):
    """--test-restart-after: the driver stops right after a step, as at a reboot, and starts again."""


def http(url, data=None, ctype="text/plain", timeout=30):
    """(status, body text). Loopback http or https only (callers pass their own servers)."""
    req = urllib.request.Request(url, data=data.encode() if data is not None else None,
                                 headers=dict(UA, **({"Content-Type": ctype} if data is not None else {})))
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read().decode(errors="replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace")


class NodeRpc:
    """Our own node, through its RPC, as one more source: read-only questions and sendrawtransaction
    only (NODE_METHODS; anything else is refused before it is sent). It answers in the servers' (Esplora)
    form what it can: the tip, a transaction and its status (a confirmed one only with -txindex), an
    address's or script's confirmed coins (scantxoutset), and a broadcast. Who spent an output it cannot
    say (Abstain). Its cookie is read from the file the operator names at each call and never written
    anywhere; only the file's path is an argument."""
    name = "node"

    def __init__(self, url, cookie_file, chain):
        u = urllib.parse.urlsplit(url)
        if u.scheme != "http" or u.hostname not in ("127.0.0.1", "localhost", "::1") or not u.port:
            raise ValueError("--node-rpc is the node's RPC on this machine: http://127.0.0.1:PORT")
        self.host, self.port, self.cookie_file, self.chain = u.hostname, u.port, cookie_file, chain
        self.scripts = {}            # scripthash (either byte order) -> script, for /scripthash/H/utxo
        self.txindex = None
        self.proven = False          # its block 0 checked (check()): nothing is asked or sent before

    def call(self, method, *params):
        if method not in NODE_METHODS:
            raise ValueError("the node's RPC is read-only here: %s is not called" % method)
        try:
            with open(self.cookie_file) as f:
                auth = base64.b64encode(f.read().strip().encode()).decode()
        except OSError as e:
            raise Unreachable("the node's cookie file cannot be read (%s)" % e.strerror)
        try:
            c = httpclient.HTTPConnection(self.host, self.port, timeout=60)
            c.request("POST", "/", json.dumps({"jsonrpc": "1.0", "id": 1, "method": method, "params": list(params)}),
                      {"Authorization": "Basic " + auth, "Content-Type": "application/json"})
            resp = c.getresponse()
            body = resp.read()
            c.close()
        except (OSError, httpclient.HTTPException) as e:
            raise Unreachable("%s: %s" % (type(e).__name__, e))
        if resp.status in (401, 403):
            raise Unreachable("the node refused the cookie (HTTP %d)" % resp.status)
        try:
            r = json.loads(body)
        except ValueError:
            raise Unreachable("the node's answer is not JSON (HTTP %d)" % resp.status)
        if r.get("error"):
            e = r["error"]
            if e.get("code") == -28 or (e.get("code") == -8 and "progress" in e.get("message", "")):
                raise Unreachable("the node is busy: %s" % e.get("message"))   # warming up, a scan running
            raise RpcRefused(e.get("code"), e.get("message", ""))
        return r["result"]

    def check(self):
        """Its chain is the run's, block 0 included (fail closed otherwise: NotSignet); whether it has the
        transaction index."""
        info = self.call("getblockchaininfo")
        if info.get("chain") != self.chain:
            raise NotSignet("--node-rpc: the node is on %s, the run on %s" % (info.get("chain"), self.chain))
        block0 = self.call("getblockhash", 0)
        if block0 != GENESIS[self.chain]:
            raise NotSignet("--node-rpc: the node's block 0 is %s, not %s's (a custom chain)" % (str(block0)[:64],
                                                                                                self.chain))
        self.proven = True
        try:
            self.txindex = bool(self.call("getindexinfo").get("txindex", {}).get("synced"))
        except RpcRefused:
            self.txindex = False
        return info.get("blocks")

    def know_script(self, script):
        h = hashlib.sha256(bytes.fromhex(script)).digest()
        self.scripts[h.hex()] = self.scripts[h[::-1].hex()] = script

    def answer(self, path, data=None):
        if not self.proven:
            self.check()
        p = path.strip("/").split("/")
        if data is not None:
            if p != ["tx"]:
                raise Abstain()
            try:
                return 200, self.call("sendrawtransaction", data)
            except RpcRefused as e:
                return 400, "sendrawtransaction RPC error: %s" % e.message
        if p == ["blocks", "tip", "height"]:
            return 200, str(self.call("getblockcount"))
        if len(p) == 3 and p[0] == "tx" and p[2] in ("hex", "status"):
            if self.txindex is None:
                self.check()
            try:
                t = self.call("getrawtransaction", p[1], p[2] == "status")
            except RpcRefused as e:
                if e.code == -5 and self.txindex:
                    return 404, "Transaction not found"
                raise Abstain()          # not in the mempool, and no index to find it confirmed
            if p[2] == "hex":
                return 200, t
            if not t.get("blockhash") or not t.get("confirmations"):
                return 200, json.dumps({"confirmed": False})
            h = self.call("getblockheader", t["blockhash"])["height"]
            return 200, json.dumps({"confirmed": True, "block_height": h, "block_hash": t["blockhash"]})
        if len(p) == 3 and p[2] == "utxo" and p[0] in ("address", "scripthash"):
            if p[0] == "address":
                desc = "addr(%s)" % p[1]
            elif p[1].lower() in self.scripts:
                desc = "raw(%s)" % self.scripts[p[1].lower()]
            else:
                raise Abstain()
            r = self.call("scantxoutset", "start", [desc])
            return 200, json.dumps([{"txid": u["txid"], "vout": u["vout"], "value": round(u["amount"] * 1e8),
                                     "status": {"confirmed": True, "block_height": u["height"]}}
                                    for u in r.get("unspents", [])])
        raise Abstain()


class RpcRefused(Exception):
    def __init__(self, code, message):
        super().__init__("RPC error %s: %s" % (code, message))
        self.code, self.message = code, message


class Backend:
    """What a milestone asks of the chain. Subclasses give servers, tip moves and payments.

    Every question goes to every source (the servers, and our own node if --node-rpc names it) that is
    not resting after a failure; the answers of those that answer are compared (the lowest tip, the one
    transaction, the fewest confirmations, the same coin), so one server down never stops a run. A source
    that fails transiently rests (backoff), and is logged once when it goes and once when it is back. If
    no source answers, the driver waits and asks again, for up to `patience_s`, then stops with
    NetworkDown: every step it finished is in state.json, and the same command resumes the run."""
    name = "?"
    servers = ()
    node = None
    out = ""
    patience_s = 600
    backoff_s = (5, 10, 20, 40, 60)
    pause_s = 1                      # between two reads of something awaited (signet: --poll-s)
    tip_cache = None                 # signet: one file shared by the drivers of a run area
    tip_cache_s = 0

    def sources(self):
        return list(self.servers) + ([(NODE_KEY, NodeRpc.name)] if self.node is not None else [])

    def _down(self):
        if not hasattr(self, "_rest"):
            self._rest = {}
        return self._rest

    genesis = None                   # signet: GENESIS["signet"], set by main(); every server must give it

    def prove(self, src):
        """A server's block 0 is the run's chain's, asked once per server before anything else is asked or
        sent to it. Unreachable if it does not answer now (asked again on its next use); NotSignet if it
        answers anything else (the run stops: a server of another chain is never waited out)."""
        proven = self.__dict__.setdefault("_proven", set())
        if not self.genesis or src == NODE_KEY or src in proven:
            return
        try:
            st, body = http(src + "/block-height/0")
        except (OSError, httpclient.HTTPException) as e:
            raise Unreachable("%s: %s" % (type(e).__name__, getattr(e, "reason", e)))
        if st in TRANSIENT_HTTP:
            raise Unreachable("HTTP %d" % st)
        if st != 200 or body.strip() != self.genesis:
            raise NotSignet("the server %s gives block 0 as %s (HTTP %d), not the run's chain's %s" % (
                redact(src), body.strip()[:64], st, self.genesis))
        proven.add(src)

    def prove_all(self):
        """At the start: every source that answers proves its chain (NotSignet stops the run); one that does
        not answer now proves it at its first use."""
        for src, op in self.sources():
            try:
                if src == NODE_KEY:
                    self.node.check()
                else:
                    self.prove(src)
            except Unreachable as e:
                self.rec.log("driver", "%s does not answer now (%s): its block 0 is checked at its first use"
                             % (op, str(e)[:120]))

    def _ask(self, src, path, data=None):
        if src == NODE_KEY:
            return self.node.answer(path, data)
        self.prove(src)
        try:
            st, body = http(src + path, data)
        except (OSError, httpclient.HTTPException) as e:     # URLError and timeouts are OSErrors
            raise Unreachable("%s: %s" % (type(e).__name__, getattr(e, "reason", e)))
        if st in TRANSIENT_HTTP:
            raise Unreachable("HTTP %d" % st)
        return st, body

    def esplora(self, server, path):
        """One request to one server (Unreachable if it fails transiently)."""
        return self._ask(server, path)

    def _went(self, src, op, e):
        d, now = self._down().get(src), time.time()
        if d is None:
            d = {"since": now, "fails": 0}
            self._down()[src] = d
            self.rec.log("driver", "%s does not answer (%s): the other sources are asked; it rests, then is "
                         "asked again" % (op, str(e)[:160]))
        d["fails"] += 1
        d["until"] = now + self.backoff_s[min(d["fails"] - 1, len(self.backoff_s) - 1)]
        d["last"] = str(e)[:200]

    def _back(self, src, op):
        d = self._down().pop(src, None)
        if d is not None:
            secs = int(time.time() - d["since"])
            self.rec.log("driver", "%s answers again, after %d s (%d failed requests)" % (op, secs, d["fails"]))
            self.rec.state["values"].setdefault("net_outages", []).append({"source": op, "seconds": secs,
                                                                           "fails": d["fails"]})
            self.rec.save()

    def _resting(self, src):
        d = self._down().get(src)
        return d is not None and d["until"] > time.time()

    def _wait_any(self, start, what):
        if time.time() - start > self.patience_s:
            raise NetworkDown("no source answered %s for %d s (%s); the same command resumes the run" % (
                what, self.patience_s, "; ".join("%s: %s" % (k, d["last"]) for k, d in self._down().items())))
        rest = [d["until"] for d in self._down().values()]
        time.sleep(min(60, max(1.0, min(rest) - time.time())) if rest else self.backoff_s[0])

    def ask(self, path, valid=None, first=False):
        """{op: (status, body)} from every source that answers (at least one); first: the first only.
        valid(status, body) raises ValueError on an answer that is not one (a proxy's page): that source
        counts as not answering."""
        start = time.time()
        while True:
            got = {}
            for src, op in self.sources():
                if self._resting(src):
                    continue
                try:
                    a = self._ask(src, path)
                    if valid is not None:
                        try:
                            valid(*a)
                        except (ValueError, KeyError, TypeError) as e:
                            raise Unreachable("an answer that is not one (%s)" % e)
                except Abstain:
                    continue
                except Unreachable as e:
                    self._went(src, op, e)
                    continue
                self._back(src, op)
                got[op] = a
                if first:
                    return got
            if got:
                return got
            self._wait_any(start, path.split("/")[1])

    current = None                   # the servers the last program start was given (servers_up)

    def servers_up(self, why):
        """The servers a program is given (the programs ask them, not our node): asked before a program
        starts, so that no party starts blind. Two configured: both must answer. More (--server): those
        that answer, if they are two operators with a public server among them (enough_servers). Waits,
        up to the patience, then NetworkDown. Returns the servers chosen (also kept in self.current)."""
        start, said = time.time(), False
        while True:
            bad, up = [], []
            for src, op in self.servers:
                try:
                    st, _ = self._ask(src, "/blocks/tip/height")
                    self._back(src, op)
                    up.append((src, op))
                except Unreachable as e:
                    self._went(src, op, e)
                    bad.append(op)
            chosen = enough_servers(list(self.servers), up)
            if chosen:
                if said:
                    self.rec.log("driver", "enough servers answer: %s" % why)
                if bad:
                    self.rec.log("driver", "%s does not answer: %s with %s" % (", ".join(bad), why,
                                                                              ", ".join(op for _, op in chosen)))
                self.current = tuple(chosen)
                return self.current
            if time.time() - start > self.patience_s:
                raise NetworkDown("%s did not answer for %d s before %s (at least two public operators must; our own "
                                  "server never counts as one); the same command resumes the run"
                                  % (", ".join(bad), self.patience_s, why))
            if not said:
                self.rec.log("driver", "%s does not answer: waiting before %s" % (", ".join(bad), why))
                said = True
            time.sleep(max(self.backoff_s[0], min(self.pause_s, 60)))

    def _tip_cached(self):
        if not self.tip_cache:
            return None
        try:
            with open(self.tip_cache) as f:
                c = json.load(f)
            if c.get("sources") == [op for _, op in self.sources()] and time.time() - c["at"] < self.tip_cache_s:
                return int(c["tip"])
        except (OSError, ValueError, KeyError, TypeError):
            pass
        return None

    def _tip_store(self, tip):
        if not self.tip_cache:
            return
        tmp = "%s.%d.tmp" % (self.tip_cache, os.getpid())
        try:
            with open(tmp, "w") as f:
                json.dump({"at": time.time(), "tip": tip, "sources": [op for _, op in self.sources()]}, f)
            os.replace(tmp, self.tip_cache)
        except OSError:
            pass

    def tip(self, fresh=False):
        """The lowest tip any answering source shows: a height is reached when all that answer agree
        (signet: read once per tip_cache_s by all the drivers of a run area together; fresh: asked now,
        for the checks that must not send a spend after the tip moved)."""
        t = None if fresh else self._tip_cached()
        if t is not None:
            return t
        got = self.ask("/blocks/tip/height", valid=lambda st, b: int(b) if st == 200 else None)
        bad = [op for op, (st, _) in got.items() if st != 200]
        if bad:
            raise RuntimeError("%s: the tip answered %s" % (bad[0], got[bad[0]][0]))
        t = min(int(b) for _, b in got.values())
        self._tip_store(t)
        return t

    def raw(self, txid):
        got = self.ask("/tx/%s/hex" % txid)
        answers = {body.strip() for st, body in got.values() if st == 200}
        return answers.pop() if len(answers) == 1 else None

    def tx_status(self, txid):
        """/tx/T/status from the first source that answers ({} if it does not know the transaction)."""
        st, body = list(self.ask("/tx/%s/status" % txid, first=True,
                                 valid=lambda st, b: json.loads(b) if st == 200 else None).values())[0]
        return json.loads(body) if st == 200 else {}

    def confirmations(self, txid):
        """The fewest confirmations any answering source shows (0 when one of them has it unconfirmed or
        not at all)."""
        tip = self.tip()
        got = self.ask("/tx/%s/status" % txid, valid=lambda st, b: json.loads(b) if st == 200 else None)
        low = None
        for st, body in got.values():
            n = 0
            if st == 200:
                j = json.loads(body)
                if j.get("confirmed"):
                    n = max(0, tip - j["block_height"] + 1)
            low = n if low is None else min(low, n)
        return low or 0

    def outspend(self, txid, vout):
        st, body = list(self.ask("/tx/%s/outspend/%d" % (txid, vout), first=True,
                                 valid=lambda st, b: json.loads(b) if st == 200 else None).values())[0]
        return json.loads(body) if st == 200 else None

    def broadcast(self, raw):
        """POST /tx to every source: [(operator, accepted, answer)]; a source that cannot be reached is
        listed as "unreachable: ..." (not a refusal). If none can be reached, the driver waits and sends
        again (a broadcast is idempotent), up to the patience."""
        start = time.time()
        while True:
            res, answered = [], 0
            for src, op in self.sources():
                try:
                    st, body = self._ask(src, "/tx", raw)
                except Abstain:
                    continue
                except Unreachable as e:
                    self._went(src, op, e)
                    res.append((op, False, "unreachable: %s" % str(e)[:200]))
                    continue
                self._back(src, op)
                answered += 1
                res.append((op, st == 200, body.strip()[:300]))
            if answered:
                return res
            self._wait_any(start, "a broadcast")

    def answered(self, res):
        """The answers of a broadcast from the sources that were reached."""
        return [r for r in res if not r[2].startswith("unreachable: ")]

    def chain_tool(self, tool, *cmd):
        """gz-chain; a verdict that says no server was reached is asked again after a pause."""
        start, n = time.time(), 0
        while True:
            if len(self.servers) > 2:
                self.servers_up("gz-chain %s" % cmd[0])
            a = [tool] + self.tool_args() + list(cmd)
            r = subprocess.run(a, capture_output=True, text=True, timeout=300)
            out = r.stdout + r.stderr
            v = re.search(r"^verdict: (\S+)", out, re.M)
            if r.returncode == 0 or not v or v.group(1) not in TRANSIENT_VERDICTS or time.time() - start > self.patience_s:
                return r.returncode, out
            n += 1
            pause = self.backoff_s[min(n - 1, len(self.backoff_s) - 1)]
            self.rec.log("driver", "gz-chain %s: %s; asked again in %d s" % (cmd[0], v.group(1), pause))
            time.sleep(pause)

    def coin_path(self, address, script):
        """The coin wait's question: /scripthash/H/utxo, the path the programs' chain port asks
        (ports/chain/esplora.c, es_script_outputs), so every server that serves the programs serves the
        driver too (not every Esplora server answers /address/: D-signetrun3-6). H is the script's sha256
        in hex as it comes, NOT reversed (Esplora's convention; Electrum's reversed one finds nothing)."""
        if not script:
            raise RuntimeError("the coin's script is unknown for %s: the coin wait needs it" % address)
        return "/scripthash/%s/utxo" % hashlib.sha256(bytes.fromhex(script)).hexdigest()

    fund_cmd, change, fund_timeout_s, phrase_file, run_area = "", None, 600, "", ""

    def fund_fields(self):
        return {}

    def fund_server_args(self):
        return []

    def fund_ready(self):
        """Every refusal of --fund-cmd, made before the request is recorded (fund_host), so one never
        leaves a run waiting for a coin nobody was asked to pay: FundNotReady (nothing asked, nothing paid).
        main() checked the phrase file before anything was written; it is checked again here (its place and
        permissions only, never opened), so a file moved or opened up since is refused."""
        if not self.fund_cmd:
            return
        if "{change}" in self.fund_cmd and self.change is None:
            raise FundNotReady("--fund-cmd names {change}: give --change-index (FUNDS.md: the next unused one)")
        if "{phrase_file}" in self.fund_cmd:
            why = signet_host.phrase_file_problem(self.phrase_file, self.run_area)
            if why:
                raise FundNotReady("--fund-cmd names {phrase_file}: %s" % why)

    def fund_argv(self, address, sat):
        """--fund-cmd's argv: each {field} filled in; a whole {servers} word becomes the run's public servers
        (fund_server_args)."""
        fields = dict(self.fund_fields(), address=address, sat=str(sat), change=str(self.change), out=self.out)
        if "{phrase_file}" in self.fund_cmd:
            fields["phrase_file"] = self.phrase_file
        argv = []
        for a in shlex.split(self.fund_cmd):
            if a == "{servers}":
                argv += self.fund_server_args()
                continue
            for k, v in fields.items():
                a = a.replace("{%s}" % k, v)
            argv.append(a)
        return argv

    def run_fund_cmd(self, address, sat):
        """--fund-cmd, run once (the caller checked it with fund_ready and recorded the request first): the
        txid it printed, or None. It refuses nothing itself: anything that leaves it unknown whether it paid
        (a non-zero exit, no end within --fund-timeout-s, a command that cannot be started) is FundDoubt."""
        argv = self.fund_argv(address, sat)
        try:
            r = subprocess.run(argv, capture_output=True, text=True, timeout=self.fund_timeout_s)
        except subprocess.TimeoutExpired:
            raise FundDoubt("the funding command did not end within %d s; it was stopped, and may have paid"
                            % self.fund_timeout_s)
        except OSError as e:
            raise FundDoubt("the funding command could not be run (%s)" % e.strerror)
        txids = re.findall(r"\b[0-9a-f]{64}\b", r.stdout)
        self.rec.log("driver", "funding command exit %d, txid %s" % (r.returncode, txids[-1] if txids else "none"))
        if r.returncode != 0:
            raise FundDoubt("the funding command failed (exit %d%s); it may have paid" % (
                r.returncode, ", it printed txid %s" % txids[-1] if txids else ""))
        return txids[-1] if txids else None

    def wait_coin(self, address, script, sat):
        """The coin of `sat` paying address, confirmed: the same outpoint on every source that answers.
        (txid, vout, script, the sources that showed it, how many such coins the address holds: more than one
        is a payment made twice)."""
        if self.node is not None and script:
            self.node.know_script(script)
        path = self.coin_path(address, script)

        def valid(st, b):
            if st == 200 and not isinstance(json.loads(b), list):
                raise ValueError("not a list")
        while True:
            got = self.ask(path, valid=valid)
            seen = {}
            for op, (st, body) in got.items():
                us = json.loads(body) if st == 200 else []
                seen[op] = sorted((u["txid"], u["vout"]) for u in us
                                  if u.get("status", {}).get("confirmed") and u.get("value") == sat)
            if all(seen.values()) and len({tuple(v) for v in seen.values()}) == 1:
                txid, vout = list(seen.values())[0][0]
                raw = self.raw(txid)
                if raw:
                    tx = parse_tx(bytes.fromhex(raw))
                    return txid, vout, tx["outputs"][vout]["script"], sorted(seen), max(len(v) for v in seen.values())
            time.sleep(self.pause_s)

    def given(self):
        """The servers a program or tool is given: those chosen at the last servers_up, else every one."""
        return self.current or self.servers

    def ledger_servers(self):
        """The ledger's servers if it ran now without asking (ledger() asks servers_up first)."""
        return [u for u, _ in self.given()]


class RegtestBackend(Backend):
    """Two peered Bitcoin Core regtest nodes: alpha at a 0.1 sat/vB relay floor (Core 29.1's default)
    and beta at 1 sat/vB (older servers'), each behind its own Esplora look-alike with the package
    endpoint, named as two operators: what the programs see on signet, mined at will. With node=True,
    alpha's RPC is our own node as well (--test-node-rpc: what --node-rpc is on signet)."""
    name = "regtest"

    def __init__(self, bindir, work, rec, node=False):
        self.rec, self.nodes, self.shims, self.net = rec, [], [], None
        try:
            self.nodes.append(rk.Node(bindir, work, "alpha", floor=0.1))
            self.nodes.append(rk.Node(bindir, work, "beta", floor=1))
            self.net = rk.Net(self.nodes)
            self.shims.append(rk.Shim(self.nodes[0], name="alpha", host="127.0.0.1",
                                      log=os.path.join(work, "esplora-alpha.log")))
            self.shims.append(rk.Shim(self.nodes[1], name="beta", host="localhost",
                                      log=os.path.join(work, "esplora-beta.log")))
            self.net.mine(101)
        except BaseException:
            self.stop()
            raise
        self.servers = tuple((s.url, s.operator) for s in self.shims)
        self.node = None
        if node:
            n = self.nodes[0]
            self.node = NodeRpc("http://127.0.0.1:%d" % n.rpc_port, os.path.join(n.dir, "regtest", ".cookie"), "regtest")
            self.node.check()

    def outage(self, who, seconds, how="drop"):
        """--test-outage: the look-alikes named (all, alpha or beta) drop every connection for `seconds`;
        --test-hang (how "hang"): they hold every request unanswered for that long; --test-behind (how
        "behind"): they show a tip BEHIND_BLOCKS below the chain's (more than the programs' allowed lag, so
        a program reading both tips then says servers-disagree, as two servers a block apart can)."""
        shims = [s for s in self.shims if who in ("all", s.operator)]
        for s in shims:
            if how == "behind":
                s.control(freeze_at=s.node.tip() - BEHIND_BLOCKS)
            else:
                s.control(**{how: True if how == "drop" else seconds})
        self.outages = getattr(self, "outages", 0) + 1

        def end():
            for s in shims:
                s.control(**{"freeze_at" if how == "behind" else how: None})
            self.outages -= 1
        t = threading.Timer(seconds, end)
        t.daemon = True
        t.start()
        self.timers = getattr(self, "timers", []) + [t]

    def program_args(self):
        a = ["--test-regtest", "--chain-poll-ms", "250"]
        given = self.given()
        for s in self.shims:
            if (s.url, s.operator) in given:
                a += s.chain_args()
        return a

    def fast_args(self):
        return ["--test-sign-tick-ms", "100"]

    def tool_args(self):
        a = ["--test-regtest"]
        for url, op in self.given():
            a += ["--server", url, "--operator", op]
        return a

    def mine(self, n=1):
        # No block during a test outage: on signet an outage of minutes is a fraction of a block, so the
        # chain does not run ahead of parties that cannot read it (it would run them past their deadlines).
        if getattr(self, "outages", 0):
            time.sleep(1)
            self.held_s = getattr(self, "held_s", 0) + 1
            return
        self.net.mine(n)
        time.sleep(0.5)

    def wait_tip(self, h, why):
        while self.net.tip() < h:
            self.mine(min(50, h - self.net.tip()))

    def _deadline(self, timeout):
        """A wait's end, moved on by the time blocks were held in a test outage (the chain stood still)."""
        start, held = time.time(), getattr(self, "held_s", 0)
        return lambda: time.time() < start + timeout + (getattr(self, "held_s", 0) - held)

    def wait_conf(self, txid, n, why, timeout=120):
        more = self._deadline(timeout)
        while more():
            if self.confirmations(txid) >= n:
                return True
            self.mine(1)
        return False

    def wait_until(self, cond, why, timeout=180, step=2):
        """A block every `step` seconds until cond() holds."""
        more = self._deadline(timeout)
        while more():
            if cond():
                return True
            self.mine(1)
            time.sleep(step)
        return cond()

    def fund_fields(self):
        n = self.nodes[0]
        return {"rpc": "127.0.0.1:%d" % n.rpc_port, "cookie": os.path.join(n.dir, "regtest", ".cookie")}

    def request_coin(self, address, sat):
        if self.fund_cmd:            # the dry run's stand-in for the paying wallet (its faults)
            return self.run_fund_cmd(address, sat)
        txid = self.node_rpc("sendtoaddress", address=address, amount="%.8f" % (sat / 1e8), fee_rate=0.1, wallet="miner")
        self.net.mine(1)     # the coin's own block, even in a test outage (it was paid before the outage)
        return txid

    def node_rpc(self, *a, **k):
        return self.nodes[0].rpc(*a, **k)

    def script_of(self, address):
        return self.nodes[0].script_of(address)

    def stop(self):
        for t in getattr(self, "timers", []):
            t.cancel()
        for s in self.shims:
            s.stop()
        if self.net is not None:
            self.net.stop()
        else:
            for n in self.nodes:
                n.stop()


class SignetBackend(Backend):
    """Signet through the public servers of two operators, and our own node if --node-rpc names it.
    With own (--own-esplora), our own mempool-electrs is the first server, operator this-machine, and the
    public servers stay listed after it: they are the second operator, so no answer rests on our node
    alone. Moves no coin by itself."""
    name = "signet"
    servers = SIGNET_SERVERS
    backoff_s = (15, 30, 60, 120, 240, 300)

    def __init__(self, out, rec, fund_cmd, change_index, poll_s, patience_s, node=None, tip_cache=None,
                 servers=None, own="", genesis=None):
        # servers: the public list (--server; default SIGNET_SERVERS, read now); own (--own-esplora): our
        # own mempool-electrs, put first as this-machine: an extra view, never one of the two operators.
        base = tuple(servers) if servers else SIGNET_SERVERS
        if own:
            base = ((own_esplora_url(own), OWN_OPERATOR),) + tuple(x for x in base if x[1] != OWN_OPERATOR)
        if base != SIGNET_SERVERS:
            self.servers = base
        self.out, self.rec, self.fund_cmd, self.change, self.poll_s = out, rec, fund_cmd, change_index, poll_s
        self.pause_s, self.patience_s, self.node = poll_s, patience_s, node
        self.tip_cache, self.tip_cache_s = tip_cache, max(1, poll_s // 2)
        self.genesis = genesis

    def fund_server_args(self):
        """{servers} in --fund-cmd: the run's public servers as gz-wallet-tx takes them (--server URL
        --operator NAME each). Our own server is left out: it is one view of our own node, and the paying
        tool's quorum is two public operators (its block-0 check is its own, ports/chain/multi.c)."""
        a = []
        for url, op in self.servers:
            if op != OWN_OPERATOR:
                a += ["--server", url, "--operator", op]
        return a

    def program_args(self):
        # The programs read the servers every --poll-s too (their default is a minute): half the load
        # of 51 processes on the public servers; a block is about ten minutes.
        a = ["--network", "signet", "--chain-poll-ms", str(self.poll_s * 1000)]
        for url, op in self.given():
            a += ["--chain-url", url, "--chain-operator", op]
        return a

    def fast_args(self):
        return []

    def tool_args(self):
        # Every server by name, as on regtest: gz-chain's built-in list is the public servers only, so
        # without this a package (S12, --kickoff package) would never reach --own-esplora. The servers
        # chosen at the last start (servers_up), else every one.
        a = ["--network", "signet"]
        for url, op in self.given():
            a += ["--server", url, "--operator", op]
        return a

    def wait_tip(self, h, why):
        last = 0
        while True:
            try:
                t = self.tip()
            except Exception as e:  # noqa: BLE001 - a server that fails is asked again
                self.rec.log("driver", "tip read failed (%s); again in %d s" % (e, self.poll_s))
                t = -1
            if t >= h:
                return
            if time.time() - last > 1800:
                self.rec.log("driver", "waiting for tip %d (%s); now %d, about %d min" % (h, why, t, (h - t) * 10), t)
                last = time.time()
            time.sleep(self.poll_s)

    def wait_conf(self, txid, n, why, timeout=6 * 3600):
        end = time.time() + timeout
        while time.time() < end:
            try:
                if self.confirmations(txid) >= n:
                    return True
            except Exception as e:  # noqa: BLE001
                self.rec.log("driver", "status read failed: %s" % e)
            time.sleep(self.poll_s)
        return False

    def wait_until(self, cond, why, timeout=12 * 3600, step=None):
        end = time.time() + timeout
        while time.time() < end:
            if cond():
                return True
            time.sleep(self.poll_s)
        return cond()

    def request_coin(self, address, sat):
        """FUND-REQUEST.txt, then --fund-cmd once if given: the txid it printed, or None."""
        path = os.path.join(self.out, "FUND-REQUEST.txt")
        with open(path, "a") as f:
            f.write("Pay %d sat (%.8f signet BTC) at 0.1 sat/vB to %s; log it in FUNDS.md\n" % (sat, sat / 1e8, address))
        self.rec.log("driver", "FUND REQUEST: pay %d sat at 0.1 sat/vB to %s (written to FUND-REQUEST.txt)" % (sat, address))
        if not self.fund_cmd:
            return None
        return self.run_fund_cmd(address, sat)

    def script_of(self, address):
        return address_script(address, "tb")

    def stop(self):
        pass


class AttachedBackend(SignetBackend):
    """--test-chain: the signet backend over a regtest chain somebody else keeps and mines, as signet is kept: the
    driver makes no block, and a run of it resumes. FILE: {"servers": [[URL, operator], ...], "rpc", "cookie"}."""
    name = "regtest"
    backoff_s = (1, 2, 4, 8)

    def __init__(self, path, *a, **k):
        with open(path) as f:
            self.test = json.load(f)
        super().__init__(*a, servers=[tuple(x) for x in self.test["servers"]], genesis=GENESIS["regtest"], **k)

    def fund_fields(self):
        return {"rpc": self.test["rpc"], "cookie": self.test["cookie"]}

    def program_args(self):
        a = ["--test-regtest", "--chain-poll-ms", "250"]
        for url, op in self.given():
            a += ["--chain-url", url, "--chain-operator", op]
        return a

    def fast_args(self):
        return ["--test-sign-tick-ms", "100"]

    def tool_args(self):
        return ["--test-regtest"] + super().tool_args()[2:]

    def script_of(self, address):
        return address_script(address, "bcrt")


# ---------------------------------------------------------------- the parties

class World(lobby.World):
    """lobby.World over a backend, its folders kept under PRIVATE/ (never wiped: a run resumes)."""

    def __init__(self, exe, private, chain, hkey=None, port=None):
        self.exe, self.work, self.chain = exe, private, chain
        self.logs = os.path.join(private, "logs")
        os.makedirs(self.logs, exist_ok=True)
        # The host listens where it listened at the lobby: each member's journal holds the address its JOIN
        # named and reconnects there, so a host started again must be found at the same address (F10). A
        # world made before the lobby (port None) has no host yet: start_lobby picks its port.
        self.procs, self.port, self.hkey, self.runs = [], port, hkey, {}
        self.busy_wait = 60         # seconds a held lobby port is waited for before host() fails closed
        # Process logs are numbered per run of the driver; a resumed run starts after the last.
        for f in os.listdir(self.logs):
            m = re.match(r"(\w+)-(\d+)\.", f)
            if m:
                self.runs[m.group(1)] = max(self.runs.get(m.group(1), 0), int(m.group(2)))

    def host(self, *extra):
        """The host, on its lobby port. If something else holds the port, wait up to a minute, then fail
        closed: nothing is started, signed or sent; the step runs again once the port is free."""
        if self.port is None:
            raise RuntimeError("the host's lobby port is not chosen yet")
        end = time.time() + self.busy_wait
        while not port_free(self.port):
            if time.time() > end:
                raise PortBusy("host port %d busy (something else holds 127.0.0.1:%d): nothing was started; "
                               "retry this step once the port is free (runbook 10.7)" % (self.port, self.port))
            time.sleep(2)
        return super().host(*extra)

    def args(self, who, role):
        a = [self.exe, "--data-dir", os.path.join(self.work, who), "--role", role, "--name", who]
        a += self.chain.program_args() + ["--no-interface", "--test-engines", "0", "--test-commands"]
        # No lobby port yet (a host tool, or a run that never had a lobby): any port will do, as nothing
        # listens on it for long (host() itself refuses to start without the lobby's port).
        port = self.port if self.port is not None else lobby.free_port()
        if role == "host":
            a += ["--listen", "127.0.0.1:%d" % port, "--max-per-address", "0"]
        else:
            a += ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%d" % (self.hkey, port)]
        return a

    ready_s = 120                   # how long a started program is watched for its start being refused

    def _spawn(self, who, role, extra):
        self.runs[who] = self.runs.get(who, 0) + 1
        p = Proc("%s-%d" % (who, self.runs[who]), self.args(who, role) + list(extra), self.logs, stdin=True)
        self.procs.append(p)
        STARTED.append(p)
        return p

    def _refused_again(self, who, line, start, n):
        """A program's start refused for its servers (none answered, or they contradict each other; the
        program's own rule, checked before it does anything): logged, and the pause before the next
        try (capped backoff); NetworkDown past the patience."""
        chain = self.chain
        chain.rec.state["values"].setdefault("start_refusals", []).append(
            {"who": who, "try": n, "at": utc_now().strftime("%Y-%m-%dT%H:%M:%SZ"), "why": line[:200]})
        chain.rec.save()
        if time.time() - start > chain.patience_s:
            raise NetworkDown("%s's start was refused for %d s (%s); the same command resumes the run"
                              % (who, chain.patience_s, line[:160]))
        pause = chain.backoff_s[min(n - 1, len(chain.backoff_s) - 1)]
        chain.rec.log("driver", "%s refused to start (%s): nothing of it runs; started again in %d s, once its "
                      "servers answer (try %d)" % (who, line[:160], pause, n + 1))
        time.sleep(pause)

    def _start(self, who, role, extra):
        # A program refuses to start while none of its servers answers ("no chain source could be checked") or
        # while they contradict each other ("cannot read the chain tip: servers-disagree"): it is started once
        # the servers answer (the driver waits, up to its patience). A server can still change between that
        # check and the program's own: the refused start is then tried again, with a growing pause, up to the
        # patience (D-signetrun-19; nothing of the program ran). With one server of several gone the program
        # starts waiting, and opens no lobby until a tip stands (open_lobby sends the open again).
        if self.chain is None:
            return self._spawn(who, role, extra)
        start, n = time.time(), 0
        while True:
            self.chain.servers_up("%s starts" % who)
            self.chain.rec.point("program-start-%s" % who)
            p = self._spawn(who, role, extra)
            m = p.wait_for(r"ready incarnation=|" + REFUSED_START, timeout=self.ready_s)
            if m is None or not re.match(REFUSED_START, m.group(0)):
                return p
            p.stop()
            self.procs.remove(p)
            n += 1
            self._refused_again(who, p.lines[p.find(REFUSED_START)[0]], start, n)

    def host_tool(self, *extra, folder=None, timeout=300, retry=True):
        """The host's program as a tool (one command, then it exits). A start refused for a server that
        did not answer is run again as _start does (retry=False: the caller does it, on a fresh copy)."""
        start, n = time.time(), 0
        while True:
            if self.chain is not None and len(self.chain.servers) > 2:
                self.chain.servers_up("the host's tool")
            a = self.args("host", "host")
            if folder:
                a[a.index("--data-dir") + 1] = folder
            a += ["--test-passphrase-file", passphrase_file(), "--test-kdf-floor"] + list(extra)
            r = subprocess.run(a, capture_output=True, text=True, timeout=timeout)
            out = r.stdout + r.stderr
            refused = re.search(REFUSED_START + ".*", out)
            if not retry or r.returncode == 0 or refused is None or self.chain is None:
                return r.returncode, out
            n += 1
            self._refused_again("the host's tool", refused.group(0), start, n)
            self.chain.servers_up("the host's tool")

    def host_address(self):
        _, out = self.host_tool("--check-chain")
        m = re.search(r"first-address=((?:tb1|bcrt1)[a-z0-9]+)", out)
        return m.group(1) if m else None

    def sweep(self, height, *extra):
        """gazpacho-test --test-sweep on a fresh copy of the host's folder (opening a journal can write);
        a start refused for a server that did not answer is tried again, on a fresh copy each time."""
        copy = os.path.join(self.work, "host-copy")
        start, n = time.time(), 0
        while True:
            shutil.rmtree(copy, ignore_errors=True)
            shutil.copytree(os.path.join(self.work, "host"), copy, symlinks=True)
            if self.chain is not None:
                self.chain.servers_up("the host's sweep tool")
            rc, out = self.host_tool("--test-sweep", str(height), *extra, folder=copy, retry=False)
            shutil.rmtree(copy, ignore_errors=True)
            refused = re.search(REFUSED_START + ".*", out)
            if rc == 0 or refused is None or self.chain is None:
                break
            n += 1
            self._refused_again("the host's sweep tool", refused.group(0), start, n)
        kv = lambda ln: dict(x.split("=", 1) for x in ln.split()[1:] if "=" in x)  # noqa: E731
        lines = out.splitlines()
        o = {k: [kv(ln) for ln in lines if ln.startswith("sweep-" + k + " ")] for k in ("round", "tree", "refused", "spend")}
        o["error"] = [ln for ln in lines if ln.startswith("sweep-error")] + (["exit %d" % rc] if rc else [])
        o["lines"] = [ln for ln in lines if ln.startswith("sweep-")]
        return o


def make_terms(hkey, n, lifetime=LIFETIME, winddown=WINDDOWN, minimum=None):
    """T1 for this host with n seats (minimum n unless given), channel_sat 10,000, the given life."""
    t = slice1.Terms(hkey, 1800, target=n, minimum=n if minimum is None else minimum, lifetime=lifetime)
    change = {30: CHANNEL_SAT.to_bytes(8, "big"), 28: winddown.to_bytes(4, "big")}
    t.outer = lobby.tlv(*[(k, change.get(k, v)) for k, v in lobby.parse_tlv(t.outer)])
    t.scope = lobby.th("gazpacho/terms/outer", t.outer)
    t.current = lobby.tlv(*[(k, t.scope if k == 2 else v) for k, v in lobby.parse_tlv(t.current)])
    t.tag = t.scope[:4].hex()
    return t


def fund_host(rec, chain, addr, fund_sat, funding_checked):
    """The host's coin, each step recorded as it ends: the request written ahead of the funding command,
    so no driver on this --out ever runs it twice, then the coin awaited. Before the request is recorded,
    every refusal (chain.fund_ready) is made."""
    if rec.done("paid"):
        return
    if not rec.done("fund-requested"):
        # Every refusal first (FundNotReady: nothing asked, nothing recorded, the same command runs again).
        chain.fund_ready()
        # Write-ahead: the request is on disk before anything can pay. From here no driver on this
        # --out runs the funding command again, whatever happens next.
        rec.finish("fund-requested", fund_requests=rec.get("fund_requests", 0) + 1,
                   fund_request={"address": addr, "sat": fund_sat, "at": utc_now().strftime("%Y-%m-%dT%H:%M:%SZ")})
        try:
            txid = chain.request_coin(addr, fund_sat)
        except FundDoubt as e:
            rec.finish("fund-doubt", fund_doubt=str(e))
            raise FundDoubt(fund_doubt_text(rec, str(e)))
        rec.point("fund-cmd-returned")
        rec.finish("fund-sent", fund_txid=txid)
    elif not rec.done("fund-sent") and not funding_checked:
        why = rec.get("fund_doubt") or "the driver stopped while the funding command ran (its end is not recorded)"
        raise FundDoubt(fund_doubt_text(rec, why))
    else:
        rec.log("driver", "the coin was asked for before this driver started (%s): waiting for it, never paying "
                "again" % (rec.get("fund_txid") or rec.get("fund_doubt") or "no txid printed"))
    coin = chain.wait_coin(addr, chain.script_of(addr), fund_sat)
    if coin[4] != 1:
        rec.finish("fund-doubt", fund_doubt="%d coins of %d sat at the host's address" % (coin[4], fund_sat))
        raise FundDoubt(fund_doubt_text(rec, "%d coins of %d sat at the host's address %s: paid more than once"
                                        % (coin[4], fund_sat, addr)))
    rec.finish("paid", coin="%s:%d" % coin[:2], coin_sat=fund_sat, coin_script=coin[2], coin_sources=coin[3],
               coins_at_address=coin[4])
    rec.log("driver", "the host's coin %s:%d, %d sat, confirmed (seen by %s)" % (
        coin[0], coin[1], fund_sat, ", ".join(coin[3])), chain.tip())


def start_lobby(ctx, n, fund_sat, host_extra=(), member_extra=None, life=(LIFETIME, WINDDOWN), minimum=None):
    """The host's wallet, its coin, the host, the lobby and every member joined: S1 step 1's first half.
    member_extra: {name: (switch, ...)} for the members that run with a switch. Returns (world, host,
    members, terms). Parties stay up; the caller stops them."""
    rec, chain = ctx.rec, ctx.chain
    if rec.get("form_started") and not rec.done("form"):
        raise RuntimeError("the lobby step was interrupted (it has live parties and does not resume): "
                           "see the runbook, 'A step with live parties was interrupted'")
    port = rec.get("host_port") or lobby_port(ctx.out)
    if not rec.check(port is not None, "the host's lobby port, free, from %d-%d outside the ephemeral range %d-%d (%s)"
                     % (LOBBY_PORTS + ephemeral_range() + (port,))):
        raise RuntimeError("no free lobby port")
    rec.finish("port", host_port=port)
    w = World(ctx.program, ctx.private, chain, port=port)
    # The coin before any live party, each step recorded as it ends: a driver stopped here (a server
    # that stops answering, the daily reboot) resumes with the same command, and never pays twice.
    if rec.done("address"):
        addr = rec["host_address"]
    else:
        addr = w.host_address()
        if not rec.check(addr is not None, "the host's first receive address"):
            raise RuntimeError("no host address")
        rec.finish("address", host_address=addr)
        rec.log("driver", "host wallet made; its first receive address is %s" % addr)
    fund_host(rec, chain, addr, fund_sat, ctx.args.funding_checked)
    # From here the lobby has live parties: an interruption is handled as the runbook says (section 6).
    # The programs ask the public servers themselves: the lobby starts only once they answer (no coin is
    # committed yet, so waiting costs nothing). With --start-gap-s the factories of one run area start one
    # at a time, from the host's start to the last member's join.
    with StartGate(os.path.dirname(ctx.out), ctx.args.start_gap_s, rec):
        chain.servers_up("the lobby (the host starts)")
        rec.finish("lobby-start", form_started=True)
        h = w.host(*(list(host_extra) + chain.fast_args()))
        if not rec.check(lobby.started(h) and w.hkey is not None, "the host starts"):
            raise RuntimeError("the host did not start")
        rec.finish("host-key", hkey=w.hkey)
        coins = r"wallet-coins count=1 total_sat=%d" % fund_sat
        if h.wait_for(coins, timeout=ctx.slow(60, 900)) is None:
            rec.log("driver", "the host's wallet has not listed its coin yet (its program asks its servers again "
                    "by itself): the lobby is opened, and opened again while it answers coins_unknown")
        t = make_terms(w.hkey, n, lifetime=life[0], winddown=life[1], minimum=minimum)
        opened = open_lobby(ctx, w, h, t, coins)
        rec.check(h.wait_for(coins, timeout=1) is not None, "the host's wallet port finds its coin")
        rec.check(opened, "the host opens a lobby on T1 (target %d, minimum %d, lifetime %d, wind-down %d, channel %d "
                  "sat, 0.1 sat/vB)" % (n, n if minimum is None else minimum, life[0], life[1], CHANNEL_SAT))
        names = ["m%d" % i for i in range(1, n + 1)]
        member_extra = member_extra or {}
        ms = {k: w.member(k, *(member_args(chain) + list(member_extra.get(k, ())))) for k in names}
        if not rec.check(all(lobby.started(p) for p in ms.values()), "%d members start" % n):
            # Nothing is joined to a member that did not start (a JOIN written to an ended program was
            # F8's BrokenPipeError); main() stops the programs started so far. No round has begun: no
            # coin is committed, the run is recovered as runbook 6 says.
            raise RuntimeError("a member did not start (%s): nothing was joined, signed or sent" % ", ".join(
                k for k in names if ms[k].p.poll() is not None or ms[k].find(r"ready incarnation=")[0] is None))
        # The host reads its coins again at each new tip of the one server it lists them from. A server that showed
        # an older tip for a while (--test-behind, or a lagging public server) makes that list short for a while; a
        # lobby that fills then waits, Open, for the next tip (local-api.md 11.4), which no one mines here.
        if not coin_listed(h, fund_sat, ctx.slow(60, 900)):
            rec.log("driver", "the host's newest coin listing does not hold its coin: the lobby starts at the first "
                    "tip after it does")
        for k in names:
            w.join(ms[k], t)
        rec.finish("joined", tag=t.tag, scope=t.scope.hex(), E_life=life[0] + life[1])
    return w, h, ms, t


def coin_listed(h, fund_sat, timeout):
    """True once the host's newest coin listing is its one coin of fund_sat."""
    end = time.time() + timeout
    while True:
        with h.cv:
            newest = next((ln for ln in reversed(h.lines) if re.search(r"wallet-coins count=\d", ln)), "")
        if re.search(r"wallet-coins count=1 total_sat=%d\b" % fund_sat, newest):
            return True
        if time.time() > end or h.p.poll() is not None:
            return False
        time.sleep(0.5)


def open_lobby(ctx, w, h, t, coins):
    """The host's lobby open. A 409 coins_unknown (its wallet could not list its coins: a server did not
    answer) opens nothing, so the open is sent again once the wallet lists its coin, or after a growing
    pause, up to the patience. Any other answer is final. True once the lobby is open."""
    rec, chain = ctx.rec, ctx.chain
    start, n = time.time(), 0
    while True:
        mark = h.mark()
        w.open(h, t)
        m = h.wait_for(r"slot-opened scope=%s .*role=host|%s|%s" % (t.tag, COINS_UNKNOWN, OPEN_REFUSED), timeout=60,
                       start=mark)
        if m is None:
            return False
        if m.group(0).startswith("slot-opened"):
            return True
        if not re.match(COINS_UNKNOWN, m.group(0)):
            rec.log("driver", "the lobby open was refused: %s (final)" % m.group(0))
            return False
        n += 1
        rec.state["values"]["open_refusals"] = rec.get("open_refusals", 0) + 1
        rec.save()
        if time.time() - start > chain.patience_s:
            rec.log("driver", "the lobby open answered coins_unknown for %d s: given up" % chain.patience_s)
            return False
        pause = chain.backoff_s[min(n - 1, len(chain.backoff_s) - 1)]
        rec.log("driver", "the lobby open answered 409 coins_unknown (nothing opened: the host's wallet has not listed "
                "its coins, a server did not answer); sent again after its next whole coin listing, at most %d s "
                "(try %d)" % (pause, n + 1))
        # A whole listing since this open was sent (it may come just before the refusal is read), else
        # the growing pause (revdr L2): then the open is sent again either way.
        h.wait_for(coins + r" lookups-failed=\d+$", timeout=pause, start=mark)
        time.sleep(1)


def member_args(chain):
    return ["--member-signing", "auto"] + chain.fast_args()


def form(ctx, n, fund_sat, host_extra=(), live=True, life=(LIFETIME, WINDDOWN)):
    """The lobby, the round and (live) the burial: S1 step 1. Returns (world, host, members, terms).
    Parties stay up; the caller stops them. Live: every member's exit plan (P4) is recorded."""
    rec, chain = ctx.rec, ctx.chain
    w, h, ms, t = start_lobby(ctx, n, fund_sat, host_extra, life=life)
    if not rec.check(lobby.state(h, t, "host", slice1.FUNDING, timeout=ctx.slow(300, 1800)), "the round is signed: Funding"):
        r = h.wait_for(r"wallet-plan-refused coins=(\d+) amount=(\d+)", timeout=1)
        raise RuntimeError("the round was not signed%s" % (": the funding needs %s sat" % r.group(2) if r else ""))
    begin = chain.tip()
    E = begin + life[0] + life[1]
    rec.finish("signed", begin_tip=begin, E=E)
    rec.log("host + %d" % n, "every member acked; the round is signed (tip at the begin %d, so E = %d)" % (begin, E), begin)
    if live:
        f = h.wait_for(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", timeout=300)
        if not rec.check(f is not None, "the host broadcasts the funding"):
            raise RuntimeError("no funding")
        rec.log("host", "funding broadcast, txid %s" % f.group(1), chain.tip())
        procs = [h] + list(ms.values())
        ok = chain.wait_until(lambda: all(slice1.live(p, t) for p in procs), "the funding buried",
                              timeout=ctx.slow(120, 4 * 3600), step=2)
        if not ok and ctx.chain.name == "regtest" and any(slice1.live(p, t) for p in procs):
            # Buried for some parties: the rest wait without new blocks (more would run the factory towards
            # its end). A program that met a failure asks the servers again after at most 300 s (its
            # backoff cap), and it does not lower the backoff until a whole pass succeeds.
            behind = [k for k, p in [("host", h)] + list(ms.items()) if not slice1.live(p, t)]
            rec.log("driver", "buried for some parties; %s not yet Live: waiting up to %d s without new blocks"
                    % (", ".join(behind), RETRY_CAP_S + 30), chain.tip())
            end = time.time() + RETRY_CAP_S + 30
            while time.time() < end and not ok:
                time.sleep(2)
                ok = all(slice1.live(p, t) for p in procs)
        if not rec.check(ok, "buried: the host and every member Live, each by its own chain view"):
            raise RuntimeError("not Live")
        rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=[234]" % t.tag) for p in procs),
                  "nobody judged it abandoned, dead or late")
        plans = {k: exit_plan(p, t) for k, p in ms.items()}
        rec.check(all(plans.values()), "every member saved its exit plan at Live (P4): %s"
                  % ", ".join("%s %d steps" % (k, len(v or [])) for k, v in plans.items()))
        lobby.check = rec.check
        w.clean("form")
        rec.finish("form", funding_txid=f.group(1), plans=plans)
        rec.log("everyone", "Live", chain.tip())
    return w, h, ms, t


# ---------------------------------------------------------------- broadcasting

def anchor_child(ptxid, anchor_vout):
    """The 65-byte anchor-only child (exit.md 5.2): the anchor in, a zero-value OP_RETURN out."""
    raw = rk.ser_tx(3, [(ptxid, anchor_vout, 0xFFFFFFFD)], [(0, OP_RETURN_CHILD)])
    return raw, parse_tx(bytes.fromhex(raw))["txid"]


def publish(ctx, raw, label, package=False):
    """Alone to every server; if none takes it (or package=True) and it carries a P2A last, as a
    package with its anchor-only child through gz-chain. Returns {'txid', 'how', 'child'}."""
    rec, chain = ctx.rec, ctx.chain
    tx = parse_tx(bytes.fromhex(raw))
    txid = tx["txid"]
    anchored = tx["version"] == 3 and tx["outputs"][-1]["script"] == P2A
    if not package:
        res = chain.broadcast(raw)
        rec.log("driver", "%s %s sent alone: %s" % (label, txid, "; ".join("%s %s (%s)" % (op, "accepted" if ok else "refused", a[:120])
                                                                          for op, ok, a in res)), chain.tip())
        if any(ok for _, ok, _ in res):
            return {"txid": txid, "how": "alone", "child": None, "answers": res}
        if not anchored:
            return {"txid": txid, "how": "refused", "child": None, "answers": res}
    if not anchored:
        raise RuntimeError("%s has no anchor: it cannot go as a package" % label)
    child, ctxid = anchor_child(txid, len(tx["outputs"]) - 1)
    rc, out = chain.chain_tool(ctx.chain_tool, "package", raw, child)
    with open(os.path.join(ctx.out, "gz-chain.log"), "a") as f:
        f.write("$ gz-chain package %s.. %s..\n%s(exit %d)\n\n" % (raw[:16], child[:16], out, rc))
    rec.log("driver", "%s %s sent as a package with its anchor-only child %s: gz-chain exit %d" % (label, txid, ctxid, rc), chain.tip())
    return {"txid": txid, "how": "package" if rc == 0 else "refused", "child": ctxid if rc == 0 else None, "answers": out[-600:]}


def ledger(ctx, args, name):
    """tools/chain-ledger.py against the backend's servers; its output kept under --out.

    Each request of the ledger has --ledger-timeout-s for its whole answer and is asked again of the same
    server up to --ledger-retries times (chain-ledger.py --timeout, --retries): a server that hangs is cut
    off per request, not by one limit on the whole run (D-signetrun-18). Exit 3 (a server could not be
    read, after its retries) runs the whole ledger again after a pause, up to the backend's patience. The
    ledger is a proof from two operators, so it is never cut down to one: two servers configured, both;
    more (--server), those that answer, of two operators or more with a public one among them."""
    chain, start, n = ctx.chain, time.time(), 0
    lim = ctx.args.ledger_timeout_s
    while True:
        servers = chain.servers_up("the ledger %s" % name)
        if n == 0:
            ctx.rec.point("ledger-%s" % name)
        a = [sys.executable, "-I", os.path.join(ROOT, "tools", "chain-ledger.py")]
        for url, _ in servers:
            a += ["--server", url]
        a += ["--timeout", str(lim), "--retries", str(ctx.args.ledger_retries)] + list(args)
        try:
            # A backstop only: each request is bounded by --timeout; the whole run by the patience.
            r = subprocess.run(a, capture_output=True, text=True, timeout=max(600, chain.patience_s))
            rc, out, err = r.returncode, r.stdout, r.stderr
        except subprocess.TimeoutExpired as e:
            rc, out = 3, (e.stdout or b"").decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
            err = "the ledger did not end within %d s: run again (as exit 3)\n" % max(600, chain.patience_s)
        with open(os.path.join(ctx.out, "ledger-%s.txt" % name), "w") as f:
            f.write("$ %s\n%s%s\nexit %d\n" % (" ".join(x if len(x) < 80 else x[:40] + "..." for x in a[3:]), out, err, rc))
        if rc != 3 or time.time() - start > chain.patience_s:
            if n:
                ctx.rec.state["values"].setdefault("ledger_reruns", {})[name] = n
                ctx.rec.save()
            return rc, out + err
        n += 1
        pause = chain.backoff_s[min(n - 1, len(chain.backoff_s) - 1)]
        ctx.rec.log("driver", "ledger %s: a server's answer could not be read (%s); run again in %d s"
                    % (name, err.strip().splitlines()[-1][:160] if err.strip() else "exit 3", pause))
        time.sleep(pause)


# ---------------------------------------------------------------- S12

def run_s12(ctx):
    rec, chain = ctx.rec, ctx.chain
    rc, out = chain.chain_tool(ctx.chain_tool, "package", "--probe")
    with open(os.path.join(ctx.out, "gz-chain.log"), "a") as f:
        f.write("$ gz-chain package --probe\n%s(exit %d)\n\n" % (out, rc))
    present = len(re.findall(r"present: HTTP 400", out))
    rec.log("driver", "S12 1: package endpoint probe: %d of %d servers answer 400 (present); nothing broadcast"
            % (present, len(chain.servers)), chain.tip())
    rec.check(rc == 0, "S12 1: every server said whether it has a package endpoint")
    rec.finish("probe", package_servers=present)
    if chain.name != "regtest":
        rec.log("driver", "S12 2 and 3 (a zero-fee parent from a host coin) need a host-wallet builder: not run on "
                "signet (runbook, S12); step 4 runs in s1 --kickoff package")
        return
    coins = rk.Coins(chain.net)
    coins.split(2, 100000)
    p, c, pt, ct = rk.truc_package(coins)
    res = chain.answered(chain.broadcast(p))
    rec.check(res and not any(ok for _, ok, _ in res) and all("min relay fee not met" in a for _, _, a in res),
              "S12 2: the zero-fee version-3 parent alone is refused by both servers for its fee")
    rc, out = chain.chain_tool(ctx.chain_tool, "package", p, c)
    rec.check(rc == 0, "S12 3: the parent with its anchor-only child is taken as a package")
    chain.mine(1)
    rec.check(chain.confirmations(pt) >= 1 and chain.confirmations(ct) >= 1, "S12 3: parent %s and child mined" % pt[:16])
    rec.finish("package", package_parent=pt, package_child=ct)


# ---------------------------------------------------------------- S5

def run_s5(ctx):
    rec, chain, m = ctx.rec, ctx.chain, ctx.m
    if rec.done("s5-spent"):
        w = world(ctx)
    else:
        if rec.get("form_started"):
            raise RuntimeError("S5's live part was interrupted: see the runbook, 'A step with live parties was interrupted'")
        w, h, ms, t = form(ctx, m.members, m.fund_sat, host_extra=("--test-never-fund",), live=False)
        try:
            held = h.wait_for(r"test-never-fund held txid=([0-9a-f]{64})", timeout=120)
            if not rec.check(held is not None, "S5 2: the host holds the signed funding (--test-never-fund)"):
                raise RuntimeError("no held funding")
            ack = rec["begin_tip"]
            rec.log("host", "funding %s signed and held, never broadcast" % held.group(1), chain.tip())
            members = list(ms.values())
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=3" % t.tag) for p in members),
                                  "the members' funding deadline", timeout=ctx.slow(180, 10 * 3600))
            rec.check(ok, "S5 3: every member shows the creation abandoned (deadline: tip at the ack %d + %d)" % (ack, DEADLINE_BLOCKS))
            rec.check(chain.tip() >= ack + DEADLINE_BLOCKS - 1, "S5 3: not before the deadline (tip %d)" % chain.tip())
            rec.check(chain.raw(held.group(1)) is None, "S5: the funding was never on chain or in a mempool")
            h.stop()
            o = w.host_tool("--test-spend-coin", "%s:%d:%s" % (rec["coin"], rec["coin_sat"], rec["coin_script"]),
                            "--test-never-fund")[1]
            b = re.search(r"spend-coin-broadcast txid=([0-9a-f]{64}) outcome=(\S+)", o)
            tx = re.search(r"spend-tx amount=(\d+) fee=(\d+) out=(\d+) vsize=(\d+) tx=([0-9a-f]+)", o)
            if not rec.check(b is not None and tx is not None and b.group(2) == "accepted",
                             "S5 4: the host spends the planned input to itself (%s)" % (b.group(0) if b else o[-200:])):
                raise RuntimeError("spend refused")
            rec.log("host", "spend of the funding's input: txid %s, fee %s sat, %s vB" % (b.group(1), tx.group(2), tx.group(4)), chain.tip())
            rec.finish("s5-spent", spend_txid=b.group(1), spend_out=int(tx.group(3)), spend_fee=int(tx.group(2)),
                       held_funding=held.group(1))
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=2" % t.tag) for p in members),
                                  "the spend buried", timeout=ctx.slow(180, 4 * 3600))
            rec.check(ok, "S5 4: once the spend is buried every member shows the creation dead")
            rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=[14]" % t.tag) for p in members + [h]),
                      "S5: nobody judged it Live")
            lobby.check = rec.check
            w.clean("S5")
        finally:
            w.stop()
            kill_all(w.procs)
    chain.wait_conf(rec["spend_txid"], BURIAL, "the spend buried")
    sp = parse_tx(bytes.fromhex(chain.raw(rec["spend_txid"])))
    rec.check([(i["prev_txid"], i["prev_vout"]) for i in sp["inputs"]] == [tuple_coin(rec["coin"])],
              "S5: the spend's one input is the planned funding's input")
    a = ["--no-tree", "--funding", str(rec["coin_sat"]), "--expect", "fees=%d" % rec["spend_fee"]]
    for o in sp["outputs"]:
        a += ["--group", "host=" + o["script"]]
    a += ["--expect", "host=%d" % rec["spend_out"], rec["spend_txid"]]
    rc, out = ledger(ctx, a, "s5")
    rec.check(rc == 0, "S5 ledger: coin %d = fee %d + %d back to the host, from the chain alone"
              % (rec["coin_sat"], rec["spend_fee"], rec["spend_out"]))
    rec.finish("ledger")


def tuple_coin(s):
    t, v = s.split(":")
    return (t, int(v))


# ---------------------------------------------------------------- S1, life, S2 at depth 3

def formed_factory(ctx):
    """form() once, then every party stopped (X-7: a stopped member is the normal case); the host's
    signed tree written to tree.txt."""
    rec, chain, m = ctx.rec, ctx.chain, ctx.m
    w = world(ctx)
    if not rec.done("form"):
        w, h, ms, t = form(ctx, m.members, m.fund_sat)
        w.stop()
        kill_all(w.procs)
        rec.log("everyone", "every party stopped (members are owed nothing)", chain.tip())
    if not rec.done("tree"):
        o = w.sweep(chain.tip())
        if not rec.check(not o["error"] and len(o["round"]) == 1 and o["tree"],
                         "the host's tool reads one funded round and its signed tree (%s)" % o["error"][:2]):
            raise RuntimeError("no tree")
        with open(os.path.join(ctx.out, "tree.txt"), "w") as f:
            f.write("# the host's signed tree (gazpacho-test --test-sweep), one line per transaction\n")
            for ln in o["lines"]:
                if ln.startswith("sweep-tree ") or ln.startswith("sweep-round "):
                    f.write(ln + "\n")
        rnd = o["round"][0]
        tree = {int(x["node"]): {k: x[k] for k in ("parent", "vout", "kind", "depth", "first", "count", "cltv", "txid", "vsize", "tx")}
                for x in o["tree"]}
        rec.finish("tree", funding=rnd["funding"], amount=int(rnd["amount"]), tree=tree)
        rec.log("host", "factory %s, %s sat in the factory output; %d tree transactions held" % (rnd["funding"], rnd["amount"], len(tree)))
    return w


def tree(rec):
    return {int(k): v for k, v in rec["tree"].items()}


def publish_root(ctx, w, package):
    rec, chain = ctx.rec, ctx.chain
    if rec.done("root"):
        return
    tr = tree(rec)
    r = publish(ctx, tr[0]["tx"], "root kickoff", package=package)
    if not rec.check(r["how"] in ("alone", "package") and r["txid"] == tr[0]["txid"],
                     "the root kickoff %s is the held tree's and a server took it (%s)" % (r["txid"], r["how"])):
        raise RuntimeError("root kickoff not taken")
    rec.check(chain.wait_conf(r["txid"], 1, "the root kickoff"), "the root kickoff confirms")
    rec.finish("root", root_how=r["how"], root_child=r["child"], root_alone_answers=r.get("answers") if r["how"] == "alone" else None)


def path_of(tr, member):
    """The nodes from the root to member's leaf (member counted from 1), in order."""
    mine = [i for i, x in tr.items() if int(x["first"]) < member <= int(x["first"]) + int(x["count"])]
    parents = {int(tr[i]["parent"]) for i in mine}
    leaf = [i for i in mine if i not in parents]
    if len(leaf) != 1:
        raise RuntimeError("member %d: %d leaves in the held tree" % (member, len(leaf)))
    leaf = leaf[0]
    p = [leaf]
    while int(tr[p[-1]]["parent"]) >= 0:
        p.append(int(tr[p[-1]]["parent"]))
    return p[::-1]


# ---------------------------------------------------------------- members: plans, phases, leave-alone (P4)

ACTIVE = 5
LEAVE_PREVIEW, LEAVE_CONFIRM = 0x0701, 0x0702      # local-api.md 16.3 through the test commands
BAD = r"at_risk|unexplained_spend|node-error|repair|fatal"


def exit_plan(p, t):
    """The exit plan a member printed at Live (P4: exit-plan, exit-plan-step lines): its txids in order."""
    hit = p.wait_for(r"exit-plan scope=%s steps=(\d+)" % t.tag, timeout=30)
    if not hit:
        return None
    path = []
    for i in range(int(hit.group(1))):
        s = p.wait_for(r"exit-plan-step scope=%s i=%d txid=([0-9a-f]{64})" % (t.tag, i), timeout=5)
        path.append(s.group(1) if s else None)
    return path if all(path) else None


def num(name):
    return int(name[1:])


def tree_index(rec):
    """{member name: its index in the held tree}: the tree path whose txids are the member's own plan."""
    tr = tree(rec)
    paths = {k: [tr[i]["txid"] for i in path_of(tr, k)] for k in range(1, len(rec["plans"]) + 1)}
    out = {}
    for name, plan in rec["plans"].items():
        ks = [k for k, p in paths.items() if p == plan]
        out[name] = ks[0] if len(ks) == 1 else None
    return out


def shared(a, b):
    n = 0
    while n < min(len(a), len(b)) and a[n] == b[n]:
        n += 1
    return n


class Tag:
    def __init__(self, tag):
        self.tag = tag


def world(ctx):
    return World(ctx.program, ctx.private, ctx.chain, hkey=ctx.rec.get("hkey"), port=ctx.rec.get("host_port"))


def start_members(ctx, w, names, extra=None, active=None, mine=True):
    """Members started again (the host stays stopped); each of `active` (default: all) shows the factory
    Active again. mine=False: no block is mined meanwhile (the sweep phase, which must stop at L - 1)."""
    rec, chain = ctx.rec, ctx.chain
    extra = extra or {}
    active = names if active is None else active
    ps = {n: w.member(n, *(member_args(chain) + list(extra.get(n, ())))) for n in names}
    rec.check(all(lobby.started(p) for p in ps.values()), "%s start" % ", ".join(names))
    up = lambda: all(slice1.has(ps[n], r"lobby scope=%s role=member state=%d\b" % (rec["tag"], ACTIVE)) for n in active)  # noqa: E731
    if mine:
        ok = chain.wait_until(up, "members up", timeout=ctx.slow(60, 1800), step=2)
    else:
        end = time.time() + ctx.slow(60, 1800)
        while time.time() < end and not up():
            time.sleep(1)
        ok = up()
    rec.check(ok, "%s show the factory Active again, from their own journals" % ", ".join(active))
    return ps


def leave_alone(ctx, p, name, label):
    """S2 or S3: the member's own leave-alone (P4, local-api.md 16.3): the preview (amount 0, one block
    a step), a confirm with another preview's id refused 410, the confirm; then the member's program
    publishes its path itself, one level per block, alone or as a package (P2), until its exit ends.
    Records each step: its txid, node, block, how it went (the member's log), or 'already' (U-2)."""
    rec, chain = ctx.rec, ctx.chain
    key = "leave-" + label
    if rec.done(key):
        return rec[key]
    scope, tag, plan = bytes.fromhex(rec["scope"]), rec["tag"], rec["plans"][name]
    tr = tree(rec)
    node_of = {x["txid"]: i for i, x in tr.items()}
    k = tree_index(rec)[name]
    rec.check(k is not None and plan == [tr[i]["txid"] for i in path_of(tr, k)],
              "%s %s: its plan is the held tree's path of member %s (%d steps)" % (label, name, k, len(plan)))
    already = [x for x in plan if chain.confirmations(x) >= 1]
    t0 = chain.tip()
    mark = p.mark()
    p.send(cmd(LEAVE_PREVIEW, (12, scope)))
    pre = p.wait_for(r'command-result id=\S* status=(\d+) error=(\S*)(?: params=\{"preview_id":"([0-9a-f]{32})",'
                     r'"amount_sat_estimate":(\d+),"fee_sat_estimate":(\d+),"blocks":(\d+)\})?',
                     timeout=ctx.slow(30, 300), start=mark)
    resumed = pre is not None and pre.group(1) == "409"
    if not resumed:
        # "blocks" counts every step of the path, those on chain already too (P4, as program_slice15's B1;
        # local-api.md 16.3 does not say: the runbook's UNCLEAR on the preview's blocks).
        if not rec.check(pre is not None and pre.group(1) == "200" and pre.group(4) == "0"
                         and int(pre.group(6)) == len(plan),
                         "%s %s: the preview: amount 0, one block a step of its path (%s)"
                         % (label, name, pre.group(0) if pre else "no answer")):
            raise RuntimeError("no preview")
        mark = p.mark()
        p.send(cmd(LEAVE_CONFIRM, (12, scope), (14, bytes(16)), (16, struct.pack(">Q", 0))))
        r = p.wait_for(r"command-result id=\S* status=(\d+) error=(\S+)", timeout=ctx.slow(30, 300), start=mark)
        rec.check(r is not None and r.group(1) == "410" and r.group(2) == "preview_expired",
                  "%s %s: a confirm with another preview's id answers 410 preview_expired" % (label, name))
        mark = p.mark()
        p.send(cmd(LEAVE_CONFIRM, (12, scope), (14, bytes.fromhex(pre.group(3))), (16, struct.pack(">Q", 0))))
        r = p.wait_for(r"command-result id=\S* status=(\d+)", timeout=ctx.slow(30, 300), start=mark)
        if not rec.check(r is not None and r.group(1) == "202", "%s %s leaves alone (202)" % (label, name)):
            raise RuntimeError("leave-alone refused")
    rec.log(name, "%s: leave-alone confirmed at tip %d; %d of its %d steps on chain already" % (label, t0, len(already), len(plan)), t0)
    ok = chain.wait_until(lambda: slice1.has(p, r"\bexit_ended\b"), "the exit's steps", timeout=ctx.slow(600, 6 * 3600), step=2)
    if not rec.check(ok and not slice1.has(p, r"unexplained_spend|at_risk"),
                     "%s %s: its exit ends, its path on chain, no unexplained spend" % (label, name)):
        raise RuntimeError("exit did not end")
    sent = " ".join(ln for ln in p.lines if "broadcast-queued" in ln or "package-queued" in ln)
    steps = []
    for x in plan:
        st = chain.tx_status(x)
        how = "already" if x in already else ("package" if "parent=" + x in sent else "alone" if "txid=" + x in sent else "?")
        steps.append({"node": node_of.get(x), "txid": x, "block": st.get("block_height"), "how": how,
                      "conf": chain.confirmations(x)})
        rec.log(name, "%s node %s (depth %s) %s in block %s (%s)" % (label, node_of.get(x), tr[node_of[x]]["depth"], x,
                                                                   st.get("block_height"), how), chain.tip())
    rec.check(all(s["conf"] >= 1 for s in steps) and all(s["how"] != "?" for s in steps),
              "%s %s: every step of its path confirmed, each sent by its own program or on chain already" % (label, name))
    rec.check(all(s["how"] == "already" for s in steps if s["txid"] in already)
              and not any(("txid=" + x in sent or "parent=" + x in sent) for x in already),
              "%s %s: it sent none of the %d steps already on chain (U-2)" % (label, name, len(already)))
    own = [s["block"] for s in steps if s["how"] != "already"]
    rec.check(all(b2 > b1 for b1, b2 in zip(own, own[1:])), "%s %s: one level per block (%s)" % (label, name, own))
    rec.finish(key, **{key: steps})
    return steps


def bad_lines(ps):
    return [(p.name, ln) for p in ps for ln in p.lines if re.search(BAD, ln)]


def member_ledger(ctx):
    """Per member, to the satoshi: the root output above it, and who spent it; for a host sweep, the
    sweep's output plus its fee equals that output; for a member's own path, its leaf's outputs."""
    rec, chain = ctx.rec, ctx.chain
    tr = tree(rec)
    idx = tree_index(rec)
    root = parse_tx(bytes.fromhex(tr[0]["tx"]))
    sweeps = {s["node"]: s for s in rec.get("sweeps", [])}
    roles = rec.get("roles", {})
    remainder = rec.get("tree_left", [])
    by = {tuple_coin(i): s["txid"] for s in rec.get("recovered", []) for i in s["inputs"]}
    out = {}
    for name in sorted(rec["plans"], key=num):
        k = idx[name]
        path = path_of(tr, k)
        c = path[1]
        vout = int(tr[c]["vout"])
        value = root["outputs"][vout]["value"]
        sp = chain.outspend(tr[0]["txid"], vout) or {}
        row = {"role": roles.get(name, ""), "tree_member": k, "depth": int(tr[path[-1]]["depth"]), "root_vout": vout,
               "root_value": value, "spent_by": sp.get("txid")}
        if sp.get("txid") == tr[c]["txid"]:
            leaf = parse_tx(bytes.fromhex(tr[path[-1]]["tx"]))
            on = chain.confirmations(tr[path[-1]]["txid"]) >= 1
            row.update(ended="tree", leaf=tr[path[-1]]["txid"], leaf_on_chain=on,
                       leaf_outputs=[o["value"] for o in leaf["outputs"]])
            # What its path left in the tree for this member, to the satoshi: its leaf's channel and spare
            # outputs if its leaf is on chain; else the output of the last confirmed step of its path that
            # leads to it. Each is swept by the host's recovery (P5): nothing stays in the tree.
            if on:
                mine = [(tr[path[-1]]["txid"], v) for v, o in enumerate(leaf["outputs"]) if o["script"] != P2A]
                sat = {m: leaf["outputs"][m[1]]["value"] for m in mine}
                ok = [sat[m] for m in mine] == [CHANNEL_SAT, CHANNEL_SAT]
            else:
                j = max(n for n, i in enumerate(path) if chain.confirmations(tr[i]["txid"]) >= 1)
                mine = [(tr[path[j]]["txid"], int(tr[path[j + 1]]["vout"]))]
                sat = {mine[0]: parse_tx(bytes.fromhex(tr[path[j]]["tx"]))["outputs"][mine[0][1]]["value"]}
                ok = True
            ok = ok and not remainder and all(m in by for m in mine)
            row.update(left=[{"outpoint": "%s:%d" % m, "sat": sat[m], "swept_by": by.get(m)} for m in mine])
        elif c in sweeps:
            s = sweeps[c]
            row.update(ended="host_sweep", sweep=s["txid"], back=s["out"], fee=s["fee"])
            ok = s["out"] + s["fee"] == value and sp.get("txid") == s["txid"]
        else:
            row.update(ended="unspent")
            ok = False
        rec.check(ok, "member %s (%s, tree member %d, depth %d): root output %d of %d sat %s" % (
            name, row["role"] or "-", k, row["depth"], vout, value,
            "spent by its branch's kickoff %s; its leaf %s %s; what its path left, swept by the host (P5): %s" % (
                (row.get("spent_by") or "")[:16], (row.get("leaf") or "")[:16],
                "on chain" if row.get("leaf_on_chain") else "not on chain", row.get("left"))
            if row["ended"] == "tree" else
            "swept by the host's %s: %s back + %s fee = %s" % ((row.get("sweep") or "")[:16], row.get("back"), row.get("fee"),
                                                             (row.get("back") or 0) + (row.get("fee") or 0))
            if row["ended"] == "host_sweep" else "UNSPENT"))
        out[name] = row
    rec.finish("members", members=out)
    with open(os.path.join(ctx.out, "members.md"), "w") as f:
        f.write("| member | role | tree member | depth | root output | sat | ended | txid | back | fee |\n|---|---|---|---|---|---|---|---|---|---|\n")
        for name, r in out.items():
            f.write("| %s | %s | %d | %d | %d | %d | %s | %s | %s | %s |\n" % (
                name, r["role"], r["tree_member"], r["depth"], r["root_vout"], r["root_value"], r["ended"],
                r.get("sweep") or r.get("spent_by") or "", r.get("back", ""), r.get("fee", "")))
    return out


def journal_records(ctx, name):
    """[(type, {field: bytes})] of a stopped member's journal (gazpacho-test --test-dump-journal)."""
    net = ["--test-regtest"] if ctx.chain.name == "regtest" else ["--network", "signet"]
    r = subprocess.run([ctx.program, "--data-dir", os.path.join(ctx.private, name), "--role", "member"] + net +
                       ["--no-chain", "--test-dump-journal", "--test-passphrase-file", passphrase_file(), "--test-kdf-floor"],
                       capture_output=True, text=True, timeout=300)
    out, rx = [], re.compile(r"journal-record .*type=0x([0-9a-fA-F]+)(?: .*hex=([0-9a-f]*))?")
    for line in r.stdout.splitlines():
        m = rx.search(line)
        if m:
            out.append((int(m.group(1), 16), dict(lobby.parse_tlv(bytes.fromhex(m.group(2) or "")))))
    return r.returncode, out


ROUND_ENDED, EXPOSURE, END_ABANDONED, END_DEAD = 0x0002000e, 0x00020006, 3, 4


def round_ends(records):
    """{round id hex: [outcomes in order]} of round_ended records; {round id hex: [tiers]} of exposures."""
    ends, exp = {}, {}
    for t, f in records:
        if t == ROUND_ENDED and 2 in f and 4 in f:
            ends.setdefault(f[2].hex(), []).append(f[4][0])
        if t == EXPOSURE and 2 in f and 4 in f:
            exp.setdefault(f[2].hex(), []).append(f[4][0])
    return ends, exp


def host_root_sweep(ctx, w, owed_check=None):
    """The host's spends of the root outputs (E-5 INTERIM): at tip L-1 refused by the tool and, built
    anyway, by every server as non-final; at tip L sent; only outputs not already spent."""
    rec, chain = ctx.rec, ctx.chain
    tr = tree(rec)
    kids = [i for i, x in tr.items() if int(x["parent"]) == 0]
    L = max(int(tr[i]["cltv"]) for i in kids)
    root = tr[0]["txid"]
    unspent = lambda i: not (chain.outspend(root, int(tr[i]["vout"])) or {}).get("spent")  # noqa: E731
    if not rec.done("early"):
        chain.wait_tip(L - 1, "the host's timeout height L - 1")
        o = w.sweep(L - 1)
        rec.check(sorted(int(x["node"]) for x in o["refused"] if x.get("why") == "not-yet") == sorted(kids) and not o["spend"],
                  "at tip %d = L - 1 the host's tool refuses every root-output spend (not yet)" % (L - 1))
        if owed_check:
            o2 = w.sweep(L, "--test-owed", str(owed_check))
            owed = [int(x["node"]) for x in o2["refused"] if x.get("why") == "owed"]
            rec.check(len(owed) == 1 and str(owed[0]) not in [x["node"] for x in o2["spend"]],
                      "S4: with member %d owed (--test-owed) the output above it is refused (node %s)" % (owed_check, owed))
        f = w.sweep(L - 1, "--test-sweep-force")
        if not rec.check(chain.tip(fresh=True) == L - 1, "the chain's tip is L - 1 = %d for the non-final check (it is %d)"
                         % (L - 1, chain.tip(fresh=True))):
            # Past L - 1 (a late resume): these spends would be final; nothing is sent early, the check fails.
            f["spend"] = []
        for x in f["spend"]:
            if not unspent(int(x["node"])):
                continue
            if not rec.check(chain.tip(fresh=True) == L - 1, "the tip is still L - 1 before sending node %s's spend early" % x["node"]):
                break       # a block came in: these spends would be final now; send nothing early
            res = chain.answered(chain.broadcast(x["tx"]))
            rec.check(res and not any(ok for _, ok, _ in res) and all("non-final" in a for _, _, a in res),
                      "at tip L - 1 every server refuses the host's spend of node %s as non-final (%s)"
                      % (x["node"], "; ".join(a[:60] for _, _, a in res)))
        rec.finish("early", L=L)
    if not rec.done("sweep"):
        chain.wait_tip(L, "the host's timeout height L")
        o = w.sweep(L)
        rec.check(not o["error"] and not o["refused"], "at tip L = %d the tool builds every root-output spend" % L)
        sent = []
        for x in o["spend"]:
            i = int(x["node"])
            txid = parse_tx(bytes.fromhex(x["tx"]))["txid"]
            if not unspent(i):
                by = (chain.outspend(root, int(tr[i]["vout"])) or {}).get("txid")
                if by == txid:   # the host's own spend, already sent (a resume): it is the sweep
                    sent.append({"node": i, "txid": txid, "out": int(x["out"]), "fee": int(x["fee"]), "locktime": int(x["locktime"])})
                    rec.log("host", "timeout spend of root output %s already on chain: %s" % (x["vout"], txid))
                else:
                    rec.log("host", "root output %s (node %d) already spent by %s (a member's path): not swept" % (x["vout"], i, by))
                continue
            res = chain.broadcast(x["tx"])
            rec.check(any(ok for _, ok, _ in res), "the host's spend of node %d is taken (%s)" % (i, txid))
            sent.append({"node": i, "txid": txid, "out": int(x["out"]), "fee": int(x["fee"]), "locktime": int(x["locktime"])})
            rec.log("host", "timeout spend of root output %s: %s, %s sat back, fee %s, lock time %s"
                    % (x["vout"], txid, x["out"], x["fee"], x["locktime"]), chain.tip())
        rec.finish("sweep", sweeps=sent)
    for s in rec["sweeps"]:
        rec.check(chain.wait_conf(s["txid"], BURIAL, "the sweep buried"), "the host's spend %s is buried (%d blocks)" % (s["txid"][:16], BURIAL))
        st = chain.tx_status(s["txid"])
        rec.check(st.get("block_height", 0) >= s["locktime"] + 1, "it was mined from block L + 1 (block %d)" % st["block_height"])


def host_script(ctx):
    """The host's first receive address's script: the sweep's own output (the tool pays it)."""
    s = ctx.rec["sweeps"]
    return parse_tx(bytes.fromhex(ctx.chain.raw(s[0]["txid"])))["outputs"][0]["script"] if s else None


BECH32 = "qpzry9x8gf2tvdw0s3jn54khce6mua7l"


def taproot_script(addr):
    """The output script of a segwit v1 (bech32m) address, decoded here from the address alone; None
    if it is not one."""
    hrp, _, data = addr.lower().rpartition("1")
    if not hrp or len(data) < 7 or any(c not in BECH32 for c in data):
        return None
    d = [BECH32.index(c) for c in data]
    chk = 1
    for v in [ord(c) >> 5 for c in hrp] + [0] + [ord(c) & 31 for c in hrp] + d:
        top, chk = chk >> 25, (chk & 0x1ffffff) << 5 ^ v
        for i, g in enumerate((0x3b6a57b2, 0x26508e6d, 0x1ea119fa, 0x3d4233dd, 0x2a1462b3)):
            chk ^= g if (top >> i) & 1 else 0
    if chk != 0x2bc830a3 or d[0] != 1:
        return None
    acc, bits, prog = 0, 0, []
    for v in d[1:-6]:
        acc, bits = (acc << 5) | v, bits + 5
        if bits >= 8:
            bits -= 8
            prog.append((acc >> bits) & 0xff)
    if bits >= 5 or acc & ((1 << bits) - 1) or len(prog) != 32:
        return None
    return "5120" + bytes(prog).hex()


def host_recover(ctx, interrupt=False):
    """P5 (#181): what the host's root-output spends leave in the tree (the leaves' channel outputs from
    H_leaf, their spare liquidity 144 blocks after the leaf, the untouched subtrees below a member's
    path from E - 15 and E - 25) is swept by the host's own program, its exit engine on, to receive
    addresses of its own wallet. The host runs until every such output is spent and the spends buried;
    each spend must take only outputs left in the tree and pay one address the host named as its sweep
    destination, at 0.1 sat/vB. Nothing is left in the tree after it. The step is recorded done only
    then; otherwise it raises, and a resumed run starts the host again (an output that appeared since,
    a tree transaction confirmed late, joins what it must sweep)."""
    rec, chain = ctx.rec, ctx.chain
    if rec.done("recover"):
        return
    left = list(rec.get("recover_left", []))
    known = {(o["txid"], o["vout"]) for o in left}
    new = [o for o in tree_left(ctx) if (o["txid"], o["vout"]) not in known]
    if new or not rec.done("recover-left"):
        left += new
        rec.finish("recover-left", recover_left=left)
    w = world(ctx)
    held = {"%s:%d" % (o["txid"], o["vout"]): o["value"] for o in left}

    def spender(op):
        return (chain.outspend(*tuple_coin(op)) or {}).get("txid")

    def buried():
        return all(spender(op) and chain.confirmations(spender(op)) >= BURIAL for op in held)

    if left and not buried():
        n = len(tree(rec))
        rec.log("driver", "%d outputs, %d sat, left in the tree: the host's program started to sweep them (P5)"
                % (len(left), sum(held.values())), chain.tip())
        try:
            h = w.host(*chain.fast_args())
            rec.check(lobby.started(h) and h.wait_for(r"exit-hold-ok nodes=%d " % n, timeout=ctx.slow(60, 600)) is not None,
                      "the host's program starts and its signer holds the factory's %d-transaction tree" % n)
            if chain.name == "regtest":
                # One block at a time, each only once the host's view is synced at the tip: its engine
                # decides on a synced view only (action.h), so blocks mined faster than it reads them
                # would starve it.
                end, ok = time.time() + 1200, buried()
                while not ok and time.time() < end:
                    if interrupt and slice1.has(h, r"exit-sweep-signed "):
                        break       # the test's interruption: the host stopped after its first sweep
                    h.wait_for(r"chain-tip-synced height=%d\b" % chain.tip(), timeout=60)
                    time.sleep(1)
                    ok = buried()
                    if not ok:
                        chain.mine(1)
            else:
                ok = chain.wait_until(buried, "the host's sweeps of what is left in the tree, buried",
                                      timeout=72 * 3600)
            rec.check(ok, "every output left in the tree is spent and buried (%d blocks)" % BURIAL)
            rec.check(not bad_lines([h]), "the host's recovery: no bad line (%s)" % bad_lines([h])[:2])
        finally:
            w.stop()
            kill_all(w.procs)
    # The host's sweep destinations, from every run of its program (a resumed run included).
    dests = {}
    for f in sorted(os.listdir(w.logs)):
        if f.startswith("host-"):
            with open(os.path.join(w.logs, f), errors="replace") as fh:
                for m in re.finditer(r"exit-destination-address index=(\d+) address=(\w+)", fh.read()):
                    dests[taproot_script(m.group(2))] = int(m.group(1))
    dests.pop(None, None)
    rows = []
    for txid in sorted({spender(op) for op in held} - {None}):
        tx = parse_tx(bytes.fromhex(chain.raw(txid)))
        ins = ["%s:%d" % (i["prev_txid"], i["prev_vout"]) for i in tx["inputs"]]
        outs = tx["outputs"]
        s = {"txid": txid, "inputs": ins, "out": sum(o["value"] for o in outs), "vsize": tx["vsize"], "n_out": len(outs),
             "script": outs[0]["script"] if outs else "", "index": dests.get(outs[0]["script"]) if outs else None}
        s["fee"] = sum(held.get(i, 0) for i in ins) - s["out"]
        rec.check(all(i in held for i in ins) and len(outs) == 1 and s["index"] is not None,
                  "the host's sweep %s spends only outputs left in the tree (%d) and pays %d sat to its own receive "
                  "index %s" % (txid[:16], len(ins), s["out"], s["index"]))
        rec.check(s["vsize"] * 0.1 <= s["fee"] < s["vsize"] * 0.1 + 1,
                  "the sweep %s pays 0.1 sat/vB (%d sat, %d vB)" % (txid[:16], s["fee"], s["vsize"]))
        rows.append(s)
    swept = {i for s in rows for i in s["inputs"]}
    rec.check(set(held) <= swept, "every output left in the tree is swept by the host (%d of %d)" % (len(swept & set(held)), len(held)))
    rec.check(sum(s["out"] + s["fee"] for s in rows) == sum(held.values()),
              "the host's recovery: %d sat left in the tree = %d sat back + %d sat fees" % (
                  sum(held.values()), sum(s["out"] for s in rows), sum(s["fee"] for s in rows)))
    whole = (buried() and set(held) <= swept and sum(s["out"] + s["fee"] for s in rows) == sum(held.values())
             and all(all(i in held for i in s["inputs"]) and s["index"] is not None and s["n_out"] == 1
                     and s["vsize"] * 0.1 <= s["fee"] < s["vsize"] * 0.1 + 1 for s in rows)
             and not tree_left(ctx))
    if not whole:
        # Not recorded as done: running the driver again on this --out starts the host again.
        raise RuntimeError("the host's recovery is not complete: resume the run")
    rec.finish("recover", recovered=rows, recovered_sat=sum(s["out"] for s in rows),
               recovered_fee=sum(s["fee"] for s in rows))


def recover(ctx):
    """host_recover, then the ledger. With --test-interrupt-recover (regtest only), the recovery is first
    interrupted (the host stopped after its first sweep is signed, as by the server's restart) and then
    resumed as a new run of the driver would: from the state saved on disk, its failures not carried."""
    rec = ctx.rec
    if ctx.args.test_interrupt_recover and not rec.done("recover-interrupted"):
        before = list(rec.failures)
        try:
            host_recover(ctx, interrupt=True)
            run_ledger(ctx)
            stopped = "none"
        except RuntimeError as e:
            stopped = str(e)
        left = tree_left(ctx)
        rec.finish("recover-interrupted", interrupted_left=len(left), interrupted_how=stopped)
        rec.log("driver", "the recovery interrupted (%s), %d outputs still in the tree: resumed from state.json"
                % (stopped, len(left)), ctx.chain.tip())
        rec.state = Record(ctx.out).state
        rec.failures = before
    host_recover(ctx)
    run_ledger(ctx)


def run_ledger(ctx):
    rec = ctx.rec
    if rec.done("ledger"):
        return
    recovered = rec.get("recovered", [])
    back = sum(s["out"] for s in rec["sweeps"]) + sum(s["out"] for s in recovered)
    ftxid, fvout = tuple_coin(rec["funding"])
    ftx = parse_tx(bytes.fromhex(ctx.chain.raw(ftxid)))
    change = [o for i, o in enumerate(ftx["outputs"]) if i != fvout]
    rec.check([(i["prev_txid"], i["prev_vout"]) for i in ftx["inputs"]] == [tuple_coin(rec["coin"])]
              and ftx["outputs"][fvout]["value"] == rec["amount"],
              "the funding spends the host's one coin; its factory output holds %d sat" % rec["amount"])
    # Money in is the host's coin; the funding's other output is the host's change, left in its wallet.
    hs = host_script(ctx)
    if not rec.check(hs is not None, "the host's spends name its script"):
        raise RuntimeError("no host spend on chain")
    a = ["--follow", rec["funding"], "--funding", str(rec["coin_sat"]), "--tree-file", os.path.join(ctx.out, "tree.txt"),
         "--min-conf", str(BURIAL)]
    # The host's group: its root-output spends' address and the sweep destinations of its recovery (P5).
    for s in sorted({hs} | {s["script"] for s in recovered}):
        a += ["--group", "host=" + s]
    a += ["--expect", "host=%d" % back]
    for o in change:
        a += ["--group", "change=" + o["script"]]
    if change:
        a += ["--expect", "change=%d" % sum(o["value"] for o in change)]
    rec.state["values"]["change_sat"] = sum(o["value"] for o in change)
    # Every run recovers its factory whole: an unspent non-anchor output of a confirmed tree transaction
    # fails here, and any other output left (a stranger's script) fails the ledger.
    left = tree_left(ctx)
    if not rec.check(not left, "nothing is left in the tree (%d outputs, %d sat)" % (len(left), sum(o["value"] for o in left))):
        raise RuntimeError("tree outputs left")
    rc, out = ledger(ctx, a, ctx.m.name)
    groups = {g: int(v) for g, v in re.findall(r"^group (\S+) (\d+)$", out, re.M)}
    rec.check(rc == 0, "ledger: funding output %d sat = tree fees + anchors + the host's spends' fees + %d sat back, "
              "from both servers' confirmed transactions alone (%s)" % (
                  rec["amount"], back, out.strip().splitlines()[-1][:160] if out.strip() else ""))
    rec.check(groups.get("host") == back, "ledger group host: %s = %d" % (groups.get("host"), back))
    rec.finish("ledger", ledger_groups=groups, tree_left=left, tree_left_sat=0)


def tree_left(ctx):
    """Every unspent output of a confirmed transaction of the held tree, anchors (P2A) and OP_RETURN aside:
    [{txid, vout, value, script, node}]. Read from the held tree and the chain's spends."""
    rec, chain = ctx.rec, ctx.chain
    out = []
    for i, x in sorted(tree(rec).items()):
        if chain.confirmations(x["txid"]) < 1:
            continue
        tx = parse_tx(bytes.fromhex(x["tx"]))
        for v, o in enumerate(tx["outputs"]):
            if o["script"] == P2A or o["script"].startswith("6a"):
                continue
            if (chain.outspend(x["txid"], v) or {}).get("spent"):
                continue
            out.append({"txid": x["txid"], "vout": v, "value": o["value"], "script": o["script"], "node": i})
    return out


CLOSE_APPROVE, CLOSE_CLOSE = 0x0704, 0x0705     # local-api.md 16.5 through the test commands (spec/close.md)


def close_shape(ctx, raw):
    """The close's shape (spec/close.md): one input, the funding, nSequence 1, version 3, lock time 0; the
    host's output (P2TR) then the 240-sat anchor; the fee at 0.1 sat/vB of its size. (tx, fee) or None."""
    rec = ctx.rec
    tx = parse_tx(bytes.fromhex(raw))
    outs = tx["outputs"]
    fee = rec["amount"] - sum(o["value"] for o in outs)
    ok = ([(i["prev_txid"], i["prev_vout"], i["sequence"]) for i in tx["inputs"]] == [tuple_coin(rec["funding"]) + (1,)]
          and tx["version"] == 3 and tx["locktime"] == 0 and len(outs) == 2
          and (outs[1]["value"], outs[1]["script"]) == (ANCHOR_SAT, P2A)
          and outs[0]["script"].startswith("5120") and len(outs[0]["script"]) == 68
          and tx["vsize"] * FEE_RATE_SAT_KVB <= fee * 1000 < tx["vsize"] * FEE_RATE_SAT_KVB + 1000)
    return (tx, fee) if ok else None


def run_close(ctx):
    """F10, S14 (spec/close.md, the cooperative close): host + 4, Live, every party stopped; then the host
    and every member started again, every member approves (0x0704), the host closes (0x0705, 0.1 sat/vB).
    From the chain: one transaction spends the funding, the rules' close, paying the host its output and
    each member its balance (0 sat: owed nothing, INTERIM, so no member output); every party sends that same
    txid and, at depth B, records it buried with its own amount; the root kickoff is refused (its input
    spent). The ledger names every output: host, anchor and the funding's change, to the satoshi."""
    rec, chain = ctx.rec, ctx.chain
    formed_factory(ctx)
    names = sorted(rec["plans"], key=num)
    tag, scope = rec["tag"], bytes.fromhex(rec["scope"])
    ftxid, fvout = tuple_coin(rec["funding"])
    if not rec.done("close"):
        ww = world(ctx)
        try:
            h = ww.host(*chain.fast_args())
            if not rec.check(lobby.started(h), "F10: the host starts again"):
                raise RuntimeError("host")
            ps = start_members(ctx, ww, names)
            rec.check(h.wait_for(r"wallet-coins count=", timeout=ctx.slow(60, 900)) is not None, "F10: the host's wallet is read")
            res = {}
            for n in names:
                mk = ps[n].mark()
                ps[n].send(cmd(CLOSE_APPROVE, (12, scope), (14, bytes([1]))))
                r = ps[n].wait_for(r"command-result id=\S* status=(\d+)", timeout=ctx.slow(30, 300), start=mk)
                res[n] = r.group(1) if r else None
            if not rec.check(all(v == "200" for v in res.values()), "F10: every member approves the close (%s)" % res):
                raise RuntimeError("not approved")
            marks = {p.name: p.mark() for p in [h] + list(ps.values())}
            mk = h.mark()
            h.send(cmd(CLOSE_CLOSE, (12, scope), (14, struct.pack(">I", FEE_RATE_SAT_KVB))))
            r = h.wait_for(r"command-result id=\S* status=(\d+)(?: error=(\S+))?", timeout=ctx.slow(30, 300), start=mk)
            if not rec.check(r is not None and r.group(1) == "202", "F10: the host's close is taken (202; %s)" % (r.group(0) if r else None)):
                raise RuntimeError("close refused")
            spent = lambda: (chain.outspend(ftxid, fvout) or {}).get("txid")  # noqa: E731
            if not rec.check(chain.wait_until(lambda: spent() is not None, "the close sent", timeout=ctx.slow(180, 3600), step=2),
                             "F10: a transaction spends the funding"):
                raise RuntimeError("no close on chain")
            ctxid = spent()
            shape = close_shape(ctx, chain.raw(ctxid) or "")
            if not rec.check(shape is not None, "F10: %s is the rules' close: the funding its one input (nSequence 1), "
                             "version 3, the host's output and the 240-sat anchor, the fee at 0.1 sat/vB" % ctxid):
                raise RuntimeError("not the close")
            tx, fee = shape
            host_sat, host_spk = tx["outputs"][0]["value"], tx["outputs"][0]["script"]
            rec.check(host_sat + ANCHOR_SAT + fee == rec["amount"],
                      "F10: %d = host %d + anchor 240 + fee %d (%d vB): each member's balance is 0 (owed nothing), "
                      "so no member output" % (rec["amount"], host_sat, fee, tx["vsize"]))
            sent = lambda p: any(p.count(r"txid=%s" % x, marks[p.name]) for x in (ctxid, bytes.fromhex(ctxid)[::-1].hex()))  # noqa: E731
            rec.check(chain.wait_until(lambda: all(sent(p) for p in [h] + list(ps.values())), "everyone sends it",
                                       timeout=ctx.slow(60, 1800), step=2),
                      "F10: the host and every member hold the same signed close and send it")
            rec.check(chain.wait_conf(ctxid, BURIAL, "the close buried"), "F10: the close is buried (%d blocks)" % BURIAL)
            buried = lambda p: p.find(r"close-buried scope=%s amount=(\d+)" % tag)[1]  # noqa: E731
            ok = chain.wait_until(lambda: all(buried(p) for p in [h] + list(ps.values())), "everyone records it",
                                  timeout=ctx.slow(120, 3600), step=2)
            amounts = {p.name.split("-")[0]: int(buried(p).group(1)) if buried(p) else None for p in [h] + list(ps.values())}
            rec.check(ok and amounts.get("host") == host_sat and all(amounts.get(n) == 0 for n in names),
                      "F10: every party records the close buried with its amount: host %d, each member 0 (%s)" % (host_sat, amounts))
            # The host's output pays its own wallet: the receive index its program took for this factory's
            # destination (as P5's sweeps are checked), kept for the sweep back (section 7).
            dests = {taproot_script(m.group(2)): int(m.group(1)) for m in
                     (re.search(r"exit-destination-address index=(\d+) address=(\w+)", ln) for ln in h.lines) if m}
            host_index = dests.get(host_spk)
            rec.check(host_index is not None, "F10: the close's host output %s... pays the host wallet's own receive "
                      "index %s (the host's destinations: %s)" % (host_spk[:20], host_index, sorted(dests.values())))
            res = chain.broadcast(tree(rec)[0]["tx"])
            got = chain.answered(res)
            rec.check(len(got) >= 1 and all(not ok and "missingorspent" in a for _, ok, a in got),
                      "F10: the root kickoff is refused by every server, each for its input spent (missingorspent): %s"
                      % "; ".join(a[:90] for _, _, a in res))
            rec.check(not bad_lines(ps.values()), "F10: no bad line in any member (%s)" % bad_lines(ps.values())[:2])
            lobby.check = rec.check
            ww.clean("F10")
            rec.finish("close", close_txid=ctxid, close_host_sat=host_sat, close_host_script=host_spk, close_host_index=host_index, close_fee=fee,
                       close_vsize=tx["vsize"], close_amounts=amounts)
            rec.log("host + %d" % len(names), "the cooperative close %s: host %d, members %s, fee %d" % (
                ctxid, host_sat, {n: amounts.get(n) for n in names}, fee), chain.tip())
        finally:
            ww.stop()
            kill_all(ww.procs)
    if not rec.done("ledger"):
        tf = os.path.join(ctx.out, "close-set.txt")
        with open(tf, "w") as f:
            f.write("".join(x["txid"] + "\n" for x in tree(rec).values()) + rec["close_txid"] + "\n")
        ftx = parse_tx(bytes.fromhex(chain.raw(ftxid)))
        change = [o for i, o in enumerate(ftx["outputs"]) if i != fvout]

        def args(host_extra=0):
            a = ["--follow", rec["funding"], "--funding", str(rec["coin_sat"]), "--tree-file", tf, "--min-conf", str(BURIAL),
                 "--group", "host=" + rec["close_host_script"], "--expect", "host=%d" % (rec["close_host_sat"] + host_extra),
                 "--expect", "anchor=%d" % ANCHOR_SAT]
            for o in change:
                a += ["--group", "change=" + o["script"]]
            return a + ["--expect", "change=%d" % sum(o["value"] for o in change)]
        rc, out = ledger(ctx, args(), "close")
        groups = {g: int(v) for g, v in re.findall(r"^group (\S+) (\d+)$", out, re.M)}
        rec.check(rc == 0 and set(groups) == {"host", "anchor", "change"},
                  "F10 ledger: coin %d = funding fee + change %s + close fee %d + host %d + anchor 240, every output named "
                  "(%s)" % (rec["coin_sat"], groups.get("change"), rec["close_fee"], rec["close_host_sat"],
                            out.strip().splitlines()[-1][:160] if out.strip() else ""))
        rc2, out2 = ledger(ctx, args(1), "close-plus1")
        rec.check(rc2 != 0, "F10 ledger: the same, expecting 1 sat more for the host, fails")
        rec.finish("ledger", ledger_groups=groups, change_sat=sum(o["value"] for o in change))


def run_s1(ctx):
    w = formed_factory(ctx)
    publish_root(ctx, w, package=ctx.args.kickoff == "package")
    host_root_sweep(ctx, w)
    run_ledger(ctx)
    if ctx.args.kickoff == "package":
        ctx.rec.check(bool(ctx.rec["root_child"]), "S12 4: the root kickoff went as a package with its anchor-only child")
    members_at_end(ctx, sorted(ctx.rec["plans"], key=num), "S1: the members, started again after the host's recovery")


def members_at_end(ctx, names, what, key="end"):
    """The members started again once the host's spends are buried: each reads the chain, nothing
    alarms it (no at_risk or unexplained spend; they are owed nothing), then they stop."""
    rec, chain = ctx.rec, ctx.chain
    if rec.done(key) or not names:
        return
    w = world(ctx)
    try:
        ps = {n: w.member(n, *member_args(chain)) for n in names}
        rec.check(all(lobby.started(p) for p in ps.values()), "%s: %s start" % (what, ", ".join(names)))
        for _ in range(3):
            chain.wait_tip(chain.tip() + 1, "the members read the chain")
            time.sleep(ctx.slow(2, 60))
        rec.check(not bad_lines(ps.values()), "%s: no at_risk, unexplained spend, node error or repair (%s)"
                  % (what, bad_lines(ps.values())[:2]))
    finally:
        w.stop()
        kill_all(w.procs)
    rec.finish(key)


def roles_life(rec):
    """F2 (the full life): S2 is the last member, S3 the member sharing most of its path, and the
    owed check (--test-owed) a member under the root's other output: not F1's assignments."""
    plans = rec["plans"]
    names = sorted(plans, key=num)
    s2 = names[-1]
    s3 = max((n for n in names if n != s2), key=lambda n: (shared(plans[s2], plans[n]), num(n)))
    owed = [n for n in names if plans[n][1] != plans[s2][1]][0]
    return {s2: "S2", s3: "S3", owed: "S4 owed check"}


def run_life(ctx):
    rec = ctx.rec
    w = formed_factory(ctx)
    if not rec.done("roles"):
        roles = roles_life(rec)
        rec.finish("roles", roles=roles)
        rec.log("driver", "roles: %s" % ", ".join("%s %s" % kv for kv in sorted(roles.items(), key=lambda kv: num(kv[0]))))
    roles = {v: k for k, v in rec["roles"].items()}
    if not rec.done("exits"):
        ww = world(ctx)
        try:
            ps = start_members(ctx, ww, [roles["S2"], roles["S3"]])
            leave_alone(ctx, ps[roles["S2"]], roles["S2"], "S2")
            s3 = leave_alone(ctx, ps[roles["S3"]], roles["S3"], "S3")
            n_shared = shared(rec["plans"][roles["S2"]], rec["plans"][roles["S3"]])
            rec.check([s["how"] for s in s3][:n_shared] == ["already"] * n_shared and
                      all(s["how"] != "already" for s in s3[n_shared:]),
                      "S3: %s's program finds the %d shared steps confirmed and sends only its own %d"
                      % (roles["S3"], n_shared, len(s3) - n_shared))
            rec.check(not bad_lines(ps.values()), "the exits: no bad line (%s)" % bad_lines(ps.values())[:2])
        finally:
            ww.stop()
            kill_all(ww.procs)
        rec.finish("exits")
    host_root_sweep(ctx, w, owed_check=tree_index(rec)[roles["S4 owed check"]])
    recover(ctx)
    member_ledger(ctx)
    members_at_end(ctx, sorted(rec["plans"], key=num), "the full life's end")


def roles_wide(rec):
    """F1's roles, by the members' own plans: S2 the first member at the greatest depth; S3 the member
    sharing most of S2's path; S4 (stays, swept) and OFF (offline, swept) under root outputs S2's
    branch does not touch, different ones when there are; then CRASH, RESTORE; the rest STAY."""
    plans = rec["plans"]
    names = sorted(plans, key=num)
    deep = max(len(p) for p in plans.values())
    s2 = [n for n in names if len(plans[n]) == deep][0]
    s3 = max((n for n in names if n != s2), key=lambda n: (shared(plans[s2], plans[n]), -num(n)))
    untouched = [n for n in names if plans[n][1] != plans[s2][1]]
    s4 = untouched[0]
    off = ([n for n in untouched if plans[n][1] != plans[s4][1]] + untouched[1:])[0]
    rest = [n for n in names if n not in (s2, s3, s4, off)]
    roles = {s2: "S2", s3: "S3", s4: "S4", off: "OFF", rest[0]: "CRASH", rest[1]: "RESTORE"}
    for n in rest[2:]:
        roles[n] = "STAY"
    return roles


def run_wide(ctx):
    """F1: host + 9 at depth 3, every member a different path (runbook section 10)."""
    rec, chain = ctx.rec, ctx.chain
    w = formed_factory(ctx)
    if not rec.done("roles"):
        roles = roles_wide(rec)
        tr, idx = tree(rec), tree_index(rec)
        rec.check(all(idx.values()) and len(set(idx.values())) == len(idx),
                  "every member's plan is one path of the held tree, a different one each")
        backup = os.path.join(ctx.private, "backup")
        os.makedirs(backup, exist_ok=True)
        r = [n for n, v in roles.items() if v == "RESTORE"][0]
        shutil.copy(os.path.join(ctx.private, r, "journal.gzj"), os.path.join(backup, r + ".gzj"))
        rec.finish("roles", roles=roles)
        rec.log("driver", "roles: %s; %s's journal copied (its backup, taken at Live)" % (
            ", ".join("%s %s (depth %s)" % (n, roles[n], tr[path_of(tr, idx[n])[-1]]["depth"]) for n in sorted(roles, key=num)), r))
    role = {}
    for n, v in rec["roles"].items():
        role.setdefault(v, []).append(n)
    one = {v: ns[0] for v, ns in role.items()}
    online = sorted([n for n in rec["roles"] if rec["roles"][n] not in ("OFF",)], key=num)
    if not rec.done("exits"):
        ww = world(ctx)
        try:
            ps = start_members(ctx, ww, online)
            # S2 leaves alone; while its exit runs, CRASH is killed (SIGKILL) and started again.
            ps[one["CRASH"]] = leave_alone_crash(ctx, ww, ps, one["S2"], one["CRASH"])
            s3 = leave_alone(ctx, ps[one["S3"]], one["S3"], "S3")
            n_shared = shared(rec["plans"][one["S2"]], rec["plans"][one["S3"]])
            rec.check([s["how"] for s in s3][:n_shared] == ["already"] * n_shared and
                      all(s["how"] != "already" for s in s3[n_shared:]),
                      "S3: %s's program finds the %d steps it shares with %s confirmed and sends only its own %d"
                      % (one["S3"], n_shared, one["S2"], len(s3) - n_shared))
            # RESTORE: stopped, started from its backup (taken at Live); no replay fault.
            rn = one["RESTORE"]
            ps[rn].stop()
            mk_restore = ww.member(rn, *(member_args(chain) + ["--test-restore-from", os.path.join(ctx.private, "backup", rn + ".gzj")]))
            ps[rn] = mk_restore
            rb = mk_restore.wait_for(r"restore-batch seq=\d+ epoch=([0-9a-f]{8})", timeout=ctx.slow(60, 600))
            rec.check(lobby.started(mk_restore) and rb is not None and int(rb.group(1), 16) != 0
                      and mk_restore.find(r"start steps=\d+ restored=1")[0] is not None,
                      "RESTORE %s: started from its backup as a restore, with a new epoch (%s)" % (rn, rb.group(1) if rb else None))
            for _ in range(2):
                chain.wait_tip(chain.tip() + 1, "the restored member reads the chain")
                time.sleep(ctx.slow(2, 30))
            restored_lines = [ln for ln in mk_restore.lines if rec["tag"] in ln][:12]
            rec.log(rn, "after the restore, its lines on the factory: %s" % (restored_lines or "none"))
            # Its lobby seat is under the old epoch (BD2: left out as stale); what must survive the restore
            # is its way out: the exit plan saved at Live. Asked for a leave-alone preview (not confirmed).
            mk = mk_restore.mark()
            mk_restore.send(cmd(LEAVE_PREVIEW, (12, bytes.fromhex(rec["scope"]))))
            pre = mk_restore.wait_for(r'command-result id=\S* status=(\d+) error=(\S*)(?: params=\{"preview_id":"[0-9a-f]{32}",'
                                      r'"amount_sat_estimate":\d+,"fee_sat_estimate":\d+,"blocks":(\d+)\})?',
                                      timeout=ctx.slow(30, 300), start=mk)
            rec.finish("restore-probe", restore_left_out=slice1.has(mk_restore, r"lobby-left-out scope=%s" % rec["tag"]),
                       restore_preview=pre.group(0) if pre else None)
            rec.check(pre is not None and pre.group(1) == "200" and int(pre.group(3) or 0) == len(rec["plans"][rn]),
                      "RESTORE %s: after the restore it can still leave alone: the preview answers 200 with its %d-step "
                      "path (%s)" % (rn, len(rec["plans"][rn]), pre.group(0) if pre else "no answer"))
            rec.check(not slice1.has(mk_restore, r"sign-begin|sign-outcome|exit_started|leave"),
                      "RESTORE %s: it signs nothing and starts no exit" % rn)
            rec.check(not bad_lines(ps.values()), "the exits: no bad line in any member (%s)" % bad_lines(ps.values())[:2])
        finally:
            ww.stop()
            kill_all(ww.procs)
        rec.finish("exits")
    # The host's sweeps of the untouched root outputs at L; S4, CRASH, RESTORE and STAY online, OFF not.
    tr = tree(rec)
    L = max(int(tr[i]["cltv"]) for i in tr if int(tr[i]["parent"]) == 0)
    watching = sorted([n for n in rec["roles"] if rec["roles"][n] in ("S4", "CRASH", "RESTORE", "STAY")], key=num)
    if not rec.done("sweep"):
        chain.wait_tip(L - 2, "two blocks before the host's timeout height")
        ww = world(ctx)
        try:
            # RESTORE's lobby seat is left out since its restore (BD2): it is watched, not expected Active.
            ps = start_members(ctx, ww, watching, active=[n for n in watching if rec["roles"][n] != "RESTORE"], mine=False)
            host_root_sweep(ctx, w)
            for _ in range(2):
                chain.wait_tip(chain.tip() + 1, "the members read the sweep")
                time.sleep(ctx.slow(2, 30))
            rec.check(not bad_lines(ps.values()), "the sweep: %s online, no at_risk or unexplained spend (%s)"
                      % (", ".join(watching), bad_lines(ps.values())[:2]))
        finally:
            ww.stop()
            kill_all(ww.procs)
    else:
        host_root_sweep(ctx, w)
    off = one["OFF"]
    members_at_end(ctx, [off], "OFF %s, offline since Live, started after the sweep is buried" % off, key="offline")
    recover(ctx)
    member_ledger(ctx)
    members_at_end(ctx, sorted(rec["plans"], key=num), "every member at the end")


def leave_alone_crash(ctx, ww, ps, s2, crash):
    """S2's leave-alone; right after its confirm, CRASH is killed (SIGKILL) and, a block later,
    started again: it shows the factory Active again from its journal, judges and signs nothing."""
    rec, chain = ctx.rec, ctx.chain
    out = {}

    def crash_it():
        p = ps[crash]
        p2 = ps[s2]
        p2.wait_for(r"command-result id=\S* status=202", timeout=ctx.slow(60, 600))
        p.p.kill()
        p.exit_code(10)
        out["killed_tip"] = chain.tip()
        rec.log(crash, "CRASH: killed (SIGKILL) while %s's exit runs" % s2, out["killed_tip"])
        end = time.time() + ctx.slow(120, 3600)
        while time.time() < end and chain.tip() < out["killed_tip"] + 1:   # a block later (leave_alone mines)
            time.sleep(1)
        out["p"] = ww.member(crash, *member_args(chain))
        out["started_tip"] = chain.tip()
        rec.log(crash, "CRASH: started again", out["started_tip"])

    th = threading.Thread(target=crash_it, daemon=True)
    th.start()
    leave_alone(ctx, ps[s2], s2, "S2")
    th.join(ctx.slow(180, 3700))
    s2_end = max(x["block"] or 0 for x in rec["leave-S2"])
    rec.check("p" in out and out["started_tip"] < s2_end,
              "CRASH %s: killed during %s's exit (tip %s) and started again a block later (tip %s), before that exit "
              "ended (block %d)" % (crash, s2, out.get("killed_tip"), out.get("started_tip"), s2_end))
    p = out.get("p") or ww.member(crash, *member_args(chain))
    ok = chain.wait_until(lambda: slice1.has(p, r"lobby scope=%s role=member state=%d\b" % (rec["tag"], ACTIVE)),
                          "restarted", timeout=ctx.slow(60, 1800), step=2)
    rec.check(lobby.started(p) and ok, "CRASH %s: started again, it shows the factory Active from its journal" % crash)
    rec.check(not slice1.has(p, r"sign-begin|fund-report scope=%s kind=[234]" % rec["tag"]),
              "CRASH %s: nothing begun or judged again after the restart" % crash)
    return p


def spend_back(ctx, label):
    """The host's coin spent back to its own first address by its tool (--test-spend-coin, broadcast
    with --test-never-fund): the planned funding's input. Records spend_txid, spend_out, spend_fee."""
    rec, chain = ctx.rec, ctx.chain
    if rec.done("spent"):
        return
    w = world(ctx)
    o = w.host_tool("--test-spend-coin", "%s:%d:%s" % (rec["coin"], rec["coin_sat"], rec["coin_script"]), "--test-never-fund")[1]
    b = re.search(r"spend-coin-broadcast txid=([0-9a-f]{64}) outcome=(\S+)", o)
    tx = re.search(r"spend-tx amount=(\d+) fee=(\d+) out=(\d+) vsize=(\d+) tx=([0-9a-f]+)", o)
    if not rec.check(b is not None and tx is not None and b.group(2) == "accepted",
                     "%s: the host spends its coin, the planned funding's input, to itself (%s)" % (label, b.group(0) if b else o[-200:])):
        raise RuntimeError("spend refused")
    rec.log("host", "spend of its coin: txid %s, fee %s sat, %s vB" % (b.group(1), tx.group(2), tx.group(4)), chain.tip())
    rec.finish("spent", spend_txid=b.group(1), spend_out=int(tx.group(3)), spend_fee=int(tx.group(2)))


def coin_ledger(ctx, label):
    """No funding on chain: the coin = the spend's fee + what it pays the host, from the chain alone."""
    rec, chain = ctx.rec, ctx.chain
    if rec.done("ledger"):
        return
    chain.wait_conf(rec["spend_txid"], BURIAL, "the spend buried")
    sp = parse_tx(bytes.fromhex(chain.raw(rec["spend_txid"])))
    rec.check([(i["prev_txid"], i["prev_vout"]) for i in sp["inputs"]] == [tuple_coin(rec["coin"])],
              "%s: the spend's one input is the host's coin" % label)
    a = ["--no-tree", "--funding", str(rec["coin_sat"]), "--expect", "fees=%d" % rec["spend_fee"]]
    for o in sp["outputs"]:
        a += ["--group", "host=" + o["script"]]
    a += ["--expect", "host=%d" % rec["spend_out"], rec["spend_txid"]]
    rc, out = ledger(ctx, a, ctx.m.name)
    rec.check(rc == 0, "%s ledger: coin %d = fee %d + %d back to the host, from the chain alone"
              % (label, rec["coin_sat"], rec["spend_fee"], rec["spend_out"]))
    rec.finish("ledger")


def run_s6(ctx):
    """F7, S6 run B: the funding held 45 blocks (--test-fund-after-blocks), past the members' deadline
    (ack + 36), on terms of lifetime 72 and wind-down 40 (E = begin + 112): at the late burial the
    members' time check fails (leave_by below burial + B + 1), so they stay Abandoned; the host
    recovers the factory as S1 (root kickoff, then its spends at L = E - 5)."""
    rec, chain = ctx.rec, ctx.chain
    if not rec.done("form"):
        w, h, ms, t = start_lobby(ctx, ctx.m.members, ctx.m.fund_sat, host_extra=("--test-fund-after-blocks", str(S6_HOLD)),
                                  life=(S6_LIFETIME, S6_WINDDOWN))
        try:
            members = list(ms.values())
            if not rec.check(lobby.state(h, t, "host", slice1.FUNDING, timeout=ctx.slow(300, 1800)), "the round is signed: Funding"):
                raise RuntimeError("not signed")
            held = h.wait_for(r"test-fund-late held txid=([0-9a-f]{64}) tip=(\d+) until=(\d+)", timeout=ctx.slow(60, 600))
            if not rec.check(held is not None and int(held.group(3)) == int(held.group(2)) + S6_HOLD,
                             "S6: the host holds the signed funding %d blocks (%s)" % (S6_HOLD, held.group(0) if held else None)):
                raise RuntimeError("no held funding")
            f, at, until = held.group(1), int(held.group(2)), int(held.group(3))
            begin = chain.tip()
            rec.finish("signed", begin_tip=begin, E=begin + S6_LIFETIME + S6_WINDDOWN, held_funding=f, held_until=until)
            rec.log("host + %d" % ctx.m.members, "every member acked; the funding %s is held until tip %d (E = %d)" % (f, until, begin + S6_LIFETIME + S6_WINDDOWN), begin)
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=3" % t.tag) for p in members),
                                  "the members' deadline", timeout=ctx.slow(180, 10 * 3600))
            rec.check(ok and chain.tip() >= at + DEADLINE_BLOCKS - 1,
                      "S6: every member shows the creation abandoned at its deadline (ack + %d), tip %d" % (DEADLINE_BLOCKS, chain.tip()))
            rec.check(chain.raw(f) is None, "S6: the funding is not on chain before its time")
            ok = chain.wait_until(lambda: slice1.has(h, r"test-fund-late sent txid=%s" % f), "the late send",
                                  timeout=ctx.slow(180, 4 * 3600))
            s = h.find(r"test-fund-late sent txid=%s tip=(\d+)" % f)[1]
            rec.check(ok and s is not None and int(s.group(1)) == until, "S6: the host sends the funding at tip %d" % until)
            rec.check(chain.wait_conf(f, BURIAL + 2, "the late funding buried"), "S6: the late funding is buried")
            chain.wait_until(lambda: slice1.has(h, r"fund-report scope=%s kind=4" % t.tag), "the host's verdict",
                             timeout=ctx.slow(60, 3600))
            rec.check(slice1.has(h, r"fund-report scope=%s kind=4" % t.tag), "S6: the host's engine reports it funded late")
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=[45]" % t.tag) for p in members),
                                  "the members' late verdicts", timeout=ctx.slow(60, 3600), step=2)
            verdicts = {k: sorted(set(re.findall(r"fund-report scope=%s kind=(\d)" % t.tag, "\n".join(p.lines)))) for k, p in ms.items()}
            rec.log("members", "S6: their verdicts (fund-report kinds) after the late burial: %s" % verdicts, chain.tip())
            rec.check(ok and all(v == ["3", "5"] for v in verdicts.values()),
                      "S6: every member (each at depth 2) refuses the late factory: abandoned (3), then funded, not live (5; "
                      "C11's late branch fails), never Live (1) nor live late (4): %s" % verdicts)
            rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=2" % t.tag) for p in members),
                      "S6: no member reports it dead (it is on chain)")
            lobby.check = rec.check
            w.clean("S6")
            rec.finish("form", funding_txid=f, plans={k: [] for k in ms}, member_verdicts=verdicts)
        finally:
            w.stop()
            kill_all(w.procs)
    w = formed_factory(ctx)
    publish_root(ctx, w, package=False)
    host_root_sweep(ctx, w)
    run_ledger(ctx)
    members_at_end(ctx, sorted(rec["plans"], key=num), "S6: the members, after the host's recovery")


def watch_coin_dead(ctx, label, members, extra, funded=False):
    """The members (stopped) started again; the host's coin, the planned funding's input, is spent
    back to the host; once it is buried, every member's journal holds the round Dead."""
    rec, chain = ctx.rec, ctx.chain
    if not rec.done("dead"):
        ww = world(ctx)
        try:
            ps = {n: ww.member(n, *(member_args(chain) + list(extra.get(n, ())))) for n in members}
            rec.check(all(lobby.started(p) for p in ps.values()), "%s: %s start again" % (label, ", ".join(members)))
            spend_back(ctx, label)
            coin, vout = tuple_coin(rec["coin"])

            def seen(p):
                c = [int(x) for x in re.findall(r"chain-spent outpoint=%s:%d by=\S+ vin=\d+ conf=(\d+)" % (coin, vout),
                                                 "\n".join(p.lines))]
                return bool(c) and max(c) >= BURIAL
            ok = chain.wait_until(lambda: all(seen(p) for p in ps.values()), "every member sees the spend buried",
                                  timeout=ctx.slow(180, 4 * 3600), step=2)
            rec.check(ok, "%s: every member's own chain view sees the coin spent, buried (%d blocks)" % (label, BURIAL))
            if funded:
                ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=2" % rec["tag"]) for p in ps.values()),
                                      "dead", timeout=ctx.slow(120, 3600), step=2)
                rec.check(ok, "%s: every member that acked shows the creation dead" % label)
            time.sleep(ctx.slow(3, 60))
            rec.check(not bad_lines(ps.values()), "%s: no bad line in any member (%s)" % (label, bad_lines(ps.values())[:2]))
        finally:
            ww.stop()
            kill_all(ww.procs)
        rec.finish("dead")


def run_s9(ctx):
    """F8, S9: --test-abort-after-partials; the host is stopped the moment it cancels attempt 1 (after
    every member's partial signatures, before it combines them), so no attempt 2 and no funding:
    no coin moves into a factory. Each member ends attempt 1 Unfinished, then Abandoned; the host's
    coin spent back to itself makes it Dead. One round of partial signatures per member."""
    rec, chain = ctx.rec, ctx.chain
    names = ["m%d" % i for i in range(1, ctx.m.members + 1)]
    extra = {n: ("--test-unfinished-ms", str(S9_UNFINISHED_MS)) for n in names} if chain.name == "regtest" else {}
    if not rec.done("aborted"):
        w, h, ms, t = start_lobby(ctx, ctx.m.members, ctx.m.fund_sat, host_extra=("--test-abort-after-partials",),
                                  member_extra=extra)
        try:
            b = h.wait_for(r"sign-begin scope=%s check=(\S+) members=%d" % (t.tag, ctx.m.members), timeout=ctx.slow(240, 1800))
            c = h.wait_for(r"test-abort-after-partials cancel scope=%s missing=(\d+)" % t.tag, timeout=ctx.slow(240, 1800))
            kill_all([h])
            h.exit_code(10)
            begin = chain.tip()
            if not rec.check(b is not None and c is not None, "S9: every member sent its partial signatures; the host "
                             "cancels attempt 1 before combining them (round_abort), and is stopped at once"):
                raise RuntimeError("no abort")
            first = b.group(1)
            plans = re.findall(r"wallet-plan inputs=\d+ fee=\d+ in0=(\S+) must=\S+ txid=([0-9a-f]{64})", "\n".join(h.lines))
            rec.check(len(plans) == 1 and h.count(r"sign-begin scope=%s" % t.tag) == 1,
                      "S9: one plan and one attempt: no attempt 2 began (%d plans)" % len(plans))
            rec.check(not slice1.has(h, r"broadcast-queued|package-queued"), "S9: the host broadcast nothing")
            outs = {}
            for n in names:
                m = ms[n].wait_for(r"sign-outcome scope=%s check=%s outcome=(\d+)" % (t.tag, first), timeout=ctx.slow(120, 1800))
                outs[n] = m.group(1) if m else None
            rec.check(all(v == "2" for v in outs.values()), "S9: every member ends attempt 1 Unfinished (Retry, not Funding): %s" % outs)
            rec.finish("signed", begin_tip=begin, attempt1_check=first, attempt1_txid=plans[0][1] if plans else None,
                       attempt1_in0=plans[0][0] if plans else None)
            # The members' unfinished deadline (the test build's shortened one on regtest; an hour on signet).
            time.sleep(S9_UNFINISHED_MS / 1000 + 5 if chain.name == "regtest" else 3700)
            rec.check(chain.raw(rec["attempt1_txid"]) is None, "S9: attempt 1's funding was never on chain or in a mempool")
            sp = chain.outspend(*tuple_coin(rec["coin"])) or {}
            rec.check(not sp.get("spent"), "S9: the host's coin is unspent")
            lobby.check = rec.check
            w.clean("S9")
        finally:
            w.stop()
            kill_all(w.procs)
        rec.finish("aborted")
    watch_coin_dead(ctx, "S9", names, extra)
    if not rec.done("journals"):
        res = {}
        for n in names:
            rc, recs = journal_records(ctx, n)
            ends, exp = round_ends(recs)
            res[n] = {"ends": ends, "exposures": exp}
            old = [r for r, o in ends.items() if END_ABANDONED in o]
            rec.check(rc == 0 and len(old) == 1 and END_DEAD in ends[old[0]]
                      and ends[old[0]].index(END_ABANDONED) < ends[old[0]].index(END_DEAD),
                      "S9: %s's journal holds attempt 1 Abandoned, then Dead once the host's coin is spent and buried: %s" % (n, ends))
            rec.check(len(exp) == 1 and all(len(v) == len(set(v)) for v in exp.values()),
                      "S9: %s released partial signatures for one round only, each tier once: %s" % (n, exp))
        rec.finish("journals", journals={n: {"ends": v["ends"]} for n, v in res.items()})
    coin_ledger(ctx, "S9")


def run_s10(ctx):
    """F9, S10 part 2: m1 signs and never sends its round_ack (--test-withhold-ack); target and minimum
    are both 4, so the host can neither fund (H1: an ack missing) nor start again without m1: no
    coin moves. The members that acked show the creation abandoned at their deadline (ack + 36);
    the host's coin spent back to itself then makes it dead (S5's end)."""
    rec, chain = ctx.rec, ctx.chain
    names = ["m%d" % i for i in range(1, ctx.m.members + 1)]
    extra = {"m1": ("--test-withhold-ack",)}
    if not rec.done("withheld"):
        w, h, ms, t = start_lobby(ctx, ctx.m.members, ctx.m.fund_sat, member_extra=extra)
        try:
            b = h.wait_for(r"sign-begin scope=%s .*members=%d" % (t.tag, ctx.m.members), timeout=ctx.slow(240, 1800))
            d = ms["m1"].wait_for(r"test-withhold-ack dropped scope=%s" % t.tag, timeout=ctx.slow(120, 1800))
            if not rec.check(b is not None and d is not None, "S10: the round is signed; m1 drops its round_ack"):
                raise RuntimeError("no withheld ack")
            begin = chain.tip()
            rec.finish("signed", begin_tip=begin)
            others = [ms[n] for n in names if n != "m1"]
            acked = [n for n in names if n != "m1" and ms[n].wait_for(r"sign-outcome scope=%s check=\S+ outcome=1" % t.tag,
                                                                       timeout=ctx.slow(60, 600)) is not None]
            rec.log("members", "S10: signed to Funding (their ack sent): %s" % acked, chain.tip())
            ok = chain.wait_until(lambda: all(slice1.has(p, r"fund-report scope=%s kind=3" % t.tag) for p in others),
                                  "the members' deadline", timeout=ctx.slow(180, 10 * 3600))
            rec.check(ok and chain.tip() >= begin + DEADLINE_BLOCKS - 1,
                      "S10: m2, m3 and m4 show the creation abandoned at their deadline (ack + %d), tip %d" % (DEADLINE_BLOCKS, chain.tip()))
            rec.check(not slice1.has(h, r"broadcast-queued|package-queued"), "S10: the host broadcast nothing (H1)")
            rec.check(not any(slice1.has(p, r"fund-report scope=%s kind=1" % t.tag) for p in ms.values()),
                      "S10: nobody reports it Live (m1 signed too: the switch drops only its ack)")
            sp = chain.outspend(*tuple_coin(rec["coin"])) or {}
            rec.check(not sp.get("spent"), "S10: the host's coin is unspent")
            lobby.check = rec.check
            w.clean("S10")
        finally:
            w.stop()
            kill_all(w.procs)
        rec.finish("withheld")
    watch_coin_dead(ctx, "S10", [n for n in names if n != "m1"], {}, funded=True)
    if not rec.done("journals"):
        for n in names:
            if n == "m1":
                continue
            rc, recs = journal_records(ctx, n)
            ends, _ = round_ends(recs)
            rec.check(rc == 0 and any(END_DEAD in o for o in ends.values()),
                      "S10: %s's journal holds the round Dead once the host's coin is spent and buried: %s" % (n, ends))
        rec.finish("journals")
    coin_ledger(ctx, "S10")


RUNNERS = {"s12": run_s12, "s5": run_s5, "s1": run_s1, "life": run_life, "wide": run_wide, "s6": run_s6,
           "s9": run_s9, "s10": run_s10, "close": run_close, "pay": lambda ctx: signet_pay.run(ctx, sys.modules[__name__])}


class Ctx:
    def __init__(self, args, chain, rec, m):
        self.args, self.chain, self.rec, self.m = args, chain, rec, m
        self.program, self.chain_tool, self.out = args.program, args.chain_tool, args.out
        self.private = os.path.join(args.out, "PRIVATE")

    def slow(self, regtest_s, signet_s):
        return regtest_s if self.chain.name == "regtest" else signet_s


def resumed_run(out):
    return bool(out) and os.path.exists(os.path.join(out, "state.json"))


def fund_doubt_text(rec, why):
    r = rec.get("fund_request") or {}
    return ("STOP: check the paying wallet (FUNDS.md) before anything else. %s. The request: %s sat to %s, at %s "
            "(--out %s). This driver never runs the funding command again for this run. If the wallet paid it once, "
            "resume with the same command and --funding-checked: the driver then waits for that coin. If it did not "
            "pay, start a new --out. If it paid more than once, recover the host wallet's coins (runbook 7)."
            % (why[:1].upper() + why[1:], r.get("sat"), r.get("address"), r.get("at"), rec.out))


def hooks(rec, chain, outages, restart_after):
    """The dry run's faults, each fired once, when its step is recorded."""
    fired = set(rec.state["values"].get("test_outages_fired", []))

    def on(step):
        for i, (st, who, secs, how) in enumerate(outages):
            if st == step and i not in fired:
                fired.add(i)
                rec.state["values"]["test_outages_fired"] = sorted(fired)
                rec.save()
                rec.log("driver", "test: the servers %s %s for %d s, from now (after step %s)"
                        % (who, {"drop": "drop every connection", "hang": "hold every request unanswered",
                                 "behind": "show a tip %d blocks behind" % BEHIND_BLOCKS}[how], secs, step))
                chain.outage(who, secs, how)
        if restart_after and step == restart_after:
            raise TestRestart()
    rec.hooks.append(on)


def listing(chain):
    for k, m in MILESTONES.items():
        ready = m.built and (m.signet_ready or chain != "signet")
        print("%-5s %-45s %s" % (k, m.about, "ready" if ready else "NOT on %s: %s" % (chain, m.why)))


def fund_cmd_servers_problem(fund_cmd, servers):
    """Why --fund-cmd may not run with the run's public servers, or "". The paying tool (gz-wallet-tx)
    reads wallet 1's coins from, and broadcasts its payment to, its own two built-in servers (the default
    pair) unless it is given --server: a run on other servers must pass them on ({servers}) or name the
    tool's servers itself, so it never pays through servers nobody chose for this host."""
    if not fund_cmd or tuple(servers) == SIGNET_SERVERS:
        return ""
    words = shlex.split(fund_cmd)
    if "{servers}" in words or any(w == "--server" or w.startswith("--server=") for w in words):
        return ""
    return ("--fund-cmd: the run's servers are not the default pair, so the funding command is given them: put "
            "{servers} in it (each becomes --server URL --operator NAME), or its own --server")


def host_settings(args, error):
    """This host's settings (tools/signet_host.py), applied to args before anything is written: on signet
    a bare --out NAME goes in the run area, and the node's RPC, our own server and the public servers come
    from the host config where no flag names them; a --fund-cmd naming {phrase_file} needs the configured
    phrase file in a private place (its path is checked, never opened). A regtest run reads none of it.
    The settings (signet_host.HostConfig), or error(text), which does not return."""
    host = signet_host.HostConfig()
    if args.chain != "signet":
        if args.host_config:
            error("--host-config is for signet (a regtest run never reads this host's node or wallet)")
        for f in ("{phrase_file}", "{servers}"):
            if f in args.fund_cmd:
                error("%s in --fund-cmd is for signet" % f)
        return host
    try:
        host = signet_host.load(args.host_config or None)
    except (signet_host.ConfigError, OSError) as e:
        error("--host-config: %s" % e)
    args.out = signet_host.resolve_out(args.out, host)
    if not args.node_rpc and not args.node_cookie and host.node_rpc:
        args.node_rpc, args.node_cookie = host.node_rpc, host.node_cookie
    if not args.own_esplora and host.own_esplora:
        args.own_esplora = host.own_esplora
    if not args.server and host.server_list():
        args.server = host.server_list()
    if "{phrase_file}" in args.fund_cmd:
        why = signet_host.phrase_file_problem(host.phrase_file, host.run_area)
        if why:
            error("--fund-cmd names {phrase_file}: %s" % why)
    return host


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--chain", choices=("regtest", "signet"), default="regtest")
    ap.add_argument("--milestone", choices=sorted(MILESTONES))
    ap.add_argument("--list", action="store_true", help="print the set and whether each may run on --chain")
    ap.add_argument("--program", help="the built gazpacho-test")
    ap.add_argument("--chain-tool", help="gz-chain (signet) or gz-chain-test (regtest)")
    ap.add_argument("--out", help="this run's folder (resumed if it holds a state.json)")
    ap.add_argument("--bitcoin-bin", default=os.environ.get("GZ_BITCOIN_BIN", ""))
    ap.add_argument("--kickoff", choices=("alone", "package"), default="alone", help="s1: how the root kickoff is sent")
    ap.add_argument("--fund-cmd", default="", help="signet: the approved command that pays {address} {sat} (run "
                    "once per run, ever: the request is recorded before it runs; {servers} becomes the run's public servers as "
                    "--server URL --operator NAME); regtest: the dry run's stand-in")
    ap.add_argument("--fund-timeout-s", type=int, default=600,
                    help="the funding command's time; past it, it is stopped and the run stops in doubt")
    ap.add_argument("--funding-checked", action="store_true",
                    help="resume after a funding doubt: the operator checked the paying wallet and it paid once; "
                         "the driver waits for that coin (it never runs the funding command again)")
    ap.add_argument("--test-resume-checked", action="store_true",
                    help="regtest: after a funding doubt, start again from state.json with --funding-checked")
    ap.add_argument("--change-index", type=int, default=None,
                    help="signet: {change} in --fund-cmd (the paying wallet's next unused change index, FUNDS.md)")
    ap.add_argument("--standing-approval", action="store_true",
                    help="signet: the coordinator starts the run under the owner's standing approval")
    ap.add_argument("--test-interrupt-recover", action="store_true",
                    help="regtest, life and wide: interrupt the host's recovery after its first sweep, then resume it")
    ap.add_argument("--poll-s", type=int, default=120,
                    help="signet: seconds between reads of the servers, the driver's and the programs' (default 120)")
    ap.add_argument("--net-patience-s", type=int, default=None,
                    help="how long no source may answer before the run stops, resumable (signet 21600, regtest 600)")
    ap.add_argument("--node-rpc", default="",
                    help="signet: our own node's RPC on this machine (http://127.0.0.1:PORT), one more source: "
                         "read-only calls and sendrawtransaction only")
    ap.add_argument("--node-cookie", default="", help="with --node-rpc: the path of the node's RPC cookie file")
    ap.add_argument("--test-node-rpc", action="store_true", help="regtest: alpha's RPC as our own node (--node-rpc)")
    ap.add_argument("--own-esplora", default="", metavar="URL",
                    help="signet: our own mempool-electrs on this machine (http://localhost:PORT), the first "
                         "server and the first to get packages, operator this-machine; the public servers "
                         "stay listed as the second operator (docs/CHAIN-SERVERS.md)")
    ap.add_argument("--test-outage", action="append", default=[], metavar="STEP:WHO:SECONDS",
                    help="regtest: once STEP is recorded, the look-alikes WHO (all, alpha, beta) drop every "
                         "connection for SECONDS")
    ap.add_argument("--test-restart-after", default="", metavar="STEP",
                    help="regtest: once STEP is recorded the driver stops and starts again from state.json")
    ap.add_argument("--server", action="append", default=[], metavar="URL",
                    help="signet: a public chain server, in order; repeat for each (default mempool.space and "
                         "blockstream.info). Its operator is derived from its host as the programs do (URL=NAME "
                         "only checks it). No user or password in a URL. At least two public operators; with more "
                         "than two servers, each program, gz-chain and ledger gets those that answer, if two public "
                         "operators are among them. Our own server: --own-esplora")
    ap.add_argument("--start-gap-s", type=int, default=None,
                    help="start the factories of one run area (the folder holding --out) one at a time, from the "
                         "host's start to the last join, and at least this many seconds apart (default: no gate)")
    ap.add_argument("--ledger-timeout-s", type=int, default=30,
                    help="the ledger's limit on each request's whole answer, in seconds (default 30)")
    ap.add_argument("--ledger-retries", type=int, default=4,
                    help="how many times the ledger asks the same server again after a request fails (default 4)")
    ap.add_argument("--test-hang", action="append", default=[], metavar="STEP:WHO:SECONDS",
                    help="regtest: once STEP is recorded, the look-alikes WHO (all, alpha, beta) hold every request "
                         "unanswered for SECONDS")
    ap.add_argument("--test-behind", action="append", default=[], metavar="STEP:WHO:SECONDS",
                    help="regtest: once STEP is recorded, the look-alikes WHO (all, alpha, beta) show a tip %d blocks "
                         "behind for SECONDS (a program starting then is refused: servers-disagree)" % BEHIND_BLOCKS)
    ap.add_argument("--fee-rate", type=float, default=0.1, help="sat/vB; only 0.1 is accepted (the owner's rule)")
    ap.add_argument("--host-config", default="", metavar="FILE",
                    help="signet: this host's settings (tools/signet_host.py; default $%s): the node's RPC, the "
                         "run area a bare --out NAME goes in, and the phrase file {phrase_file} in --fund-cmd "
                         "stands for; a flag given here wins" % signet_host.CONFIG_ENV)
    signet_pay.options(ap)
    args = ap.parse_args()
    if args.list:
        listing(args.chain)
        return 0
    host = host_settings(args, ap.error)
    if not (args.milestone and args.program and args.chain_tool and args.out):
        ap.error("--milestone, --program, --chain-tool and --out are needed")
    if args.milestone == "pay":
        bad = signet_pay.argument_problem(args)
        if bad:
            ap.error("%s: %s" % bad)
    elif args.fee_rate != 0.1:
        ap.error("the fee rate is 0.1 sat/vB (the owner's rule)")
    if (args.test_chain or args.test_fault) and (args.chain != "regtest" or args.milestone != "pay"):
        ap.error("--test-chain and --test-fault are for pay on regtest")
    if args.milestone == "pay" and args.chain == "regtest" and not args.test_chain:
        ap.error("pay on regtest needs --test-chain: nobody here mines its blocks")
    m = MILESTONES[args.milestone]
    args.program, args.chain_tool, args.out = (os.path.abspath(args.program), os.path.abspath(args.chain_tool),
                                               os.path.abspath(args.out))
    if args.test_interrupt_recover and (args.chain != "regtest" or args.milestone not in ("life", "wide")):
        ap.error("--test-interrupt-recover is for life and wide on regtest")
    if args.chain != "regtest" and (args.test_node_rpc or args.test_outage or args.test_restart_after
                                    or args.test_resume_checked or args.test_hang or args.test_behind):
        ap.error("--test-node-rpc, --test-outage, --test-hang, --test-behind, --test-restart-after and "
                 "--test-resume-checked are for regtest")
    if args.funding_checked and not resumed_run(args.out):
        ap.error("--funding-checked resumes a run whose funding is in doubt: give its --out")
    outages = []
    for how, opt in (("drop", args.test_outage), ("hang", args.test_hang), ("behind", args.test_behind)):
        for o in opt:
            x = o.split(":")
            if len(x) != 3 or x[1] not in ("all", "alpha", "beta") or not x[2].isdigit():
                ap.error("--test-outage, --test-hang and --test-behind are STEP:all|alpha|beta:SECONDS")
            outages.append((x[0], x[1], int(x[2]), how))
    servers = SIGNET_SERVERS
    if args.server:
        if args.chain != "signet":
            ap.error("--server is for signet (regtest runs its own look-alikes)")
        try:
            servers = parse_servers(args.server)
        except ValueError as e:
            ap.error(str(e))
    if args.start_gap_s is not None and not 0 <= args.start_gap_s <= 86400:
        ap.error("--start-gap-s is 0 to 86400 seconds")
    if not 1 <= args.ledger_timeout_s <= 3600 or not 0 <= args.ledger_retries <= 100:
        ap.error("--ledger-timeout-s is 1 to 3600, --ledger-retries 0 to 100")
    if bool(args.node_rpc) != bool(args.node_cookie) or (args.node_rpc and args.chain != "signet"):
        ap.error("--node-rpc and --node-cookie go together, on signet (regtest: --test-node-rpc)")
    if args.own_esplora:
        if args.chain != "signet":
            ap.error("--own-esplora is for signet (regtest has its own look-alikes)")
        try:
            own_esplora_url(args.own_esplora)
        except ValueError as e:
            ap.error(str(e))
    if args.poll_s < 30 and args.chain == "signet":
        ap.error("--poll-s is at least 30 on signet (the public servers' load)")
    if args.chain == "signet":
        if not args.standing_approval:
            ap.error("signet moves coins: the coordinator starts it, with --standing-approval")
        if not m.signet_ready:
            ap.error("%s does not run on signet yet: %s" % (m.name, m.why))
        if os.path.basename(args.chain_tool) == "gz-chain-test":
            ap.error("signet uses gz-chain, not gz-chain-test")
        why = fund_cmd_servers_problem(args.fund_cmd, servers)
        if why:
            ap.error(why)
    if not m.built:
        # A placeholder (F10): nothing starts, no chain, no coin; the reason is recorded and the run skipped.
        os.makedirs(args.out, exist_ok=True)
        res = {"milestone": m.name, "chain": args.chain, "result": "skipped", "why": m.why, "failures": [], "values": {}}
        with open(os.path.join(args.out, "results.json"), "w") as f:
            json.dump(res, f, indent=2, sort_keys=True)
        Record(args.out).log("driver", "%s skipped: %s (nothing started, no coin moved)" % (m.name, m.why))
        return 77
    resumed = os.path.exists(os.path.join(args.out, "state.json"))
    if args.chain == "regtest" and resumed and not args.test_chain:
        ap.error("a regtest run does not resume (its chain is gone): give a new --out")
    if not resumed and os.path.exists(args.out) and os.listdir(args.out):
        ap.error("--out must be new, empty, or a run to resume")
    os.makedirs(os.path.join(args.out, "PRIVATE"), mode=0o700, exist_ok=True)
    rec = Record(args.out)
    if resumed and rec.state.get("milestone") != m.name:
        ap.error("--out holds a run of %s" % rec.state.get("milestone"))
    rec.state.update(milestone=m.name, chain=args.chain)
    rec.save()
    prog_sha = hashlib.sha256(open(args.program, "rb").read()).hexdigest()
    rec.log("driver", "%s %s on %s; program sha256 %s; fee rate %g sat/vB" % ("resuming" if resumed else "starting", m.about, args.chain, prog_sha[:16], args.fee_rate))
    if args.chain == "regtest" and not args.test_chain and not os.path.exists(os.path.join(args.bitcoin_bin, "bitcoind")):
        ap.error("regtest needs --bitcoin-bin (or GZ_BITCOIN_BIN)")
    chain = None
    err = None
    try:
        # From here a SIGTERM (the operator's stop) ends the driver through main()'s cleanup: the
        # programs it started are stopped, not left running without it (F8, rev272 M1).
        signal.signal(signal.SIGTERM, on_sigterm)
        if args.test_chain:
            chain = AttachedBackend(args.test_chain, args.out, rec, args.fund_cmd, args.change_index, args.poll_s, args.net_patience_s or 600)
            chain.prove_all()
        elif args.chain == "regtest":
            # A node pair of its own; runs started together can race for a free port: up to three tries.
            for k in range(3):
                try:
                    chain = RegtestBackend(args.bitcoin_bin, os.path.join(args.out, "chain" if k == 0 else "chain-%d" % k), rec,
                                           node=args.test_node_rpc)
                    break
                except (RuntimeError, SystemExit) as e:   # regtest_kit says SystemExit when a node exits at start
                    rec.log("driver", "the regtest pair did not start (%s); try %d of 3" % (str(e)[:120], k + 1))
                    if k == 2:
                        raise RuntimeError("the regtest pair did not start: %s" % str(e)[:200])
        else:
            node = None
            if args.node_rpc:
                node = NodeRpc(args.node_rpc, os.path.abspath(args.node_cookie), "signet")
                try:
                    rec.log("driver", "our own node answers at height %s (transaction index: %s)" % (
                        node.check(), "yes" if node.txindex else "no"))
                except Unreachable as e:
                    rec.log("driver", "our own node does not answer now (%s): asked again later" % e)
            chain = SignetBackend(args.out, rec, args.fund_cmd, args.change_index, args.poll_s,
                                  args.net_patience_s or 21600, node=node,
                                  tip_cache=os.path.join(os.path.dirname(args.out), ".chain-tip.json"),
                                  servers=servers, own=args.own_esplora, genesis=GENESIS["signet"])
            rec.log("driver", "chain servers, in order: %s" % ", ".join("%s (%s)" % x for x in chain.servers))
            # Every source proves it is on signet (block 0) before anything is asked of it or sent to it.
            chain.prove_all()
        if args.net_patience_s:
            chain.patience_s = args.net_patience_s
        chain.out, chain.fund_cmd, chain.change, chain.fund_timeout_s = (args.out, args.fund_cmd, args.change_index,
                                                                        args.fund_timeout_s)
        chain.phrase_file, chain.run_area = host.phrase_file, host.run_area
        if host.file or any(host.source[k] != "default" for k in signet_host.KEYS):
            # Which settings came from the host config, by name and source only: a run's folder is its
            # public proof, so no path, port or file name of this host is written into it.
            rec.log("driver", "host settings: %s" % ", ".join(
                "%s (%s)" % (k, host.source[k]) for k in signet_host.KEYS if host.source[k] != "default"))
        hooks(rec, chain, outages, args.test_restart_after)
        while True:
            try:
                RUNNERS[m.name](Ctx(args, chain, rec, m))
                break
            except FundDoubt as e:
                if not args.test_resume_checked or args.funding_checked:
                    raise
                # The dry run plays the operator: the paying wallet checked (it paid once), the same command
                # again with --funding-checked.
                rec.log("driver", "STOPPED in doubt: %s" % e)
                rec.log("driver", "test: the paying wallet is checked (it paid once); the driver starts again with "
                        "--funding-checked")
                args.funding_checked = True
                n = rec.get("test_restarts", 0) + 1
                failures, rec = rec.failures, Record(args.out)
                rec.failures = failures
                rec.state["values"]["test_restarts"] = n
                rec.save()
                chain.rec = rec
                hooks(rec, chain, outages, "")
            except TestRestart:
                # As a new driver process on the same --out: it knows only state.json and the files.
                n = rec.get("test_restarts", 0) + 1
                rec.log("driver", "test: the driver stops after step %s and starts again from state.json" % args.test_restart_after)
                failures, rec = rec.failures, Record(args.out)
                rec.failures = failures
                rec.state["values"]["test_restarts"] = n
                rec.save()
                chain.rec = rec
                hooks(rec, chain, outages, "")
                rec.log("driver", "resuming %s from state.json (test restart %d)" % (m.about, n))
    except Exception as e:  # noqa: BLE001 - recorded; the run fails
        err = "%s: %s" % ("WRONG-CHAIN" if isinstance(e, NotSignet) else type(e).__name__, e)
        rec.failures.append(err)
        rec.log("driver", "STOPPED: %s" % err)
    except Terminated:
        err = "Terminated: SIGTERM; the programs it started are stopped; the same command resumes the run"
        rec.failures.append(err)
        rec.log("driver", "STOPPED: %s" % err)
    finally:
        try:
            stop_started(rec)       # before the chain: no program outlives its driver (F8, signet run 3)
        finally:
            if chain is not None:
                chain.stop()
    ok = not rec.failures
    res = {"milestone": m.name, "chain": args.chain, "result": "pass" if ok else "fail", "failures": rec.failures,
           "program_sha256": prog_sha, "values": {k: v for k, v in rec.state["values"].items() if k != "tree"}}
    with open(os.path.join(args.out, "results.json"), "w") as f:
        json.dump(res, f, indent=2, sort_keys=True)
    rec.log("driver", "%s: %s" % (m.name, "PASS" if ok else "FAIL (%d)" % len(rec.failures)))
    return 0 if ok else 1


if __name__ == "__main__":
    gzp_harness.TIMEOUT = getattr(gzp_harness, "TIMEOUT", 60)
    sys.exit(main())
