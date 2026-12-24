#!/usr/bin/env python3
"""The secret scan (spec/diagnostics.md 8.3, DG-T2) and the secrets flag's
guards (DG-T18).

    python3 -I diag_secrets.py PATH_TO_GAZPACHO_TEST WORK_DIR [BITCOIN_BIN_DIR]

DG-T18: gazpacho-test with --test-secrets-out on signet and on testnet4
refuses to start and writes nothing to the pipe; on regtest it refuses a
regular file and accepts a pipe.

DG-T2: a regtest host and member, each with its own data folder and the
diagnostic mode on, exchange test pings over loopback. Each writes every
secret it handles to its own --test-secrets-out pipe, read here into memory
only, never to a file. The host also writes the planted controls
(--test-diag-plant). After a clean stop, each folder's trace is decrypted and
validated (--test-diag-dump), then the scan looks in:
  - the decrypted trace;
  - every process's output;
  - the raw bytes of every file in the work folder, which holds the data
    folders, the runtime folder (socket tokens) and the logs.
For each secret it tries raw bytes, lowercase and uppercase hex, byte-reversed
hex, standard and URL-safe base64. For every 8-byte window of each secret it
tries raw bytes, hex, reversed hex, the window XORed with any one repeated
byte, and the big- and little-endian unsigned 64-bit decimal number. For the
words it tries every window of three words, and it tries the passphrase
itself. Any hit fails, naming where and the secret's kind, never the
secret.

The planted controls (a fake secret as a 32-byte kind in the trace, and 8
bytes of it as a decimal u64) must both be found in the trace.

The channel leg (main's channel part, program/chan_port.c): a regtest host, a
payer and a payee, no chain, the diagnostic mode on, open two stand-in
channels through the test commands (--test-pay-live) and pay one invoice
across the host, so that per-commitment secrets are revealed both ways, the
payment secret is made and the onion is peeled. Each process reports every
channel secret, payment secret, onion shared secret and random draw it
handles; the same scan runs over the three folders, traces and outputs. One
exemption, by line, never by kind: the test build's `pay-test-invoice
decoded=` line is the invoice as the API would decode its string for the
payer, and by BOLT 11 that string carries the payment secret to the payer;
that line's payload is cut out before the scan, everything else of the payee
is scanned for it.
The node core's preimages are reported through its test-build note
(pay_secret, preimage, preimage_received), and the leg runs a second time
with a planted leak: the payee prints its preimage once (--test-diag-leak
preimage), and the scan must fail on it in the payee's output.

The exit leg (program/exitport.c), only with a regtest bitcoind (the third
argument or GZ_BITCOIN_BIN; otherwise it prints SKIP and the rest still
runs): a host and three AUTO members fund a factory as program_recovery does;
it goes Live, the members stop, the host sends the root kickoff and its exit
signer signs the sweep, blocks mined one at a time, each once the host has
reported the last (no fixed wall-time window). The host reports every secret draw of the exit
signer (exit_random_secret); its folder, trace and output are scanned.

Every kind each leg must report is then planted, one secret of it at a time,
into a scratch corpus in each encoding and as an 8-byte window, and the scan
must find every plant: a leak of any recorded kind would fail the scan.
"""
import atexit
import base64
import os
import re
import struct
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id, unlock_args  # noqa: E402

# This run's own passphrase: random, so that no 8-byte piece of it is also a
# phrase the program prints (the shared test passphrase is plain words, and
# "st wallet" is in "host: wallet state="). Kept outside the scanned folders.
PASSPHRASE = "gzp-" + secrets.token_urlsafe(30)
_PASS_FILE = None


def ua(args):
    """unlock_args, with this run's passphrase file."""
    global _PASS_FILE
    args = list(args)
    if args and os.path.basename(args[0]) == "gazpacho-test" and "--data-dir" in args:
        if _PASS_FILE is None:
            fd, _PASS_FILE = tempfile.mkstemp(prefix="gzp-scan-pass-")
            os.write(fd, PASSPHRASE.encode())
            os.close(fd)
            os.chmod(_PASS_FILE, 0o600)
            atexit.register(os.unlink, _PASS_FILE)
        args += ["--test-passphrase-file", _PASS_FILE, "--test-kdf-floor"]
    return unlock_args(args)

check = Checks()
COMMON = ["--no-chain", "--no-interface", "--handshake-ms", "3000", "--recv-ms", "3000", "--send-ms", "3000",
          "--reconnect-ms", "100", "--max-per-address", "0", "--test-pings", "15", "--test-ping-ms", "40",
          "--diagnostics=on", "--test-regtest", "--network", "regtest"]


def read_secrets(rfd, into):
    """The --test-secrets-out pipe, read into memory only, to its end."""
    buf = b""
    with os.fdopen(rfd, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            buf += chunk
    for line in buf.decode().splitlines():
        parts = line.split(" ")
        if len(parts) == 3 and parts[0] == "secret":
            into.append((parts[1], bytes.fromhex(parts[2])))


class SecretsProc:
    """A gzp_harness.Proc (stdin for --test-commands) with its own --test-secrets-out pipe."""

    def __init__(self, name, args, logs):
        rfd, wfd = os.pipe()
        os.set_inheritable(wfd, True)
        self.secrets = []
        self.proc = Proc(name, ua(list(args) + ["--test-secrets-out", str(wfd)]), logs, stdin=True, pass_fds=(wfd,))
        os.close(wfd)
        self.t = threading.Thread(target=read_secrets, args=(rfd, self.secrets), daemon=True)
        self.t.start()

    def stop(self):
        code = self.proc.stop(30)
        self.t.join(10)
        return code


class Run:
    """A process with its output read into memory and its secrets from a pipe."""

    def __init__(self, name, args, logs, secrets=True):
        self.name, self.lines, self.secrets = name, [], []
        self.log = open(os.path.join(logs, name + ".log"), "w")
        rfd = wfd = None
        fds = ()
        if secrets:
            rfd, wfd = os.pipe()
            os.set_inheritable(wfd, True)
            args = args + ["--test-secrets-out", str(wfd)]
            fds = (wfd,)
        self.p = subprocess.Popen(ua(args), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                  stdin=subprocess.DEVNULL, pass_fds=fds)
        if wfd is not None:
            os.close(wfd)
        self.t1 = threading.Thread(target=self._out, daemon=True)
        self.t1.start()
        self.t2 = None
        if rfd is not None:
            self.t2 = threading.Thread(target=self._sec, args=(rfd,), daemon=True)
            self.t2.start()

    def _out(self):
        for line in self.p.stdout:
            self.lines.append(line.rstrip("\n"))
            self.log.write(line)
            self.log.flush()

    def _sec(self, rfd):
        read_secrets(rfd, self.secrets)

    def wait_for(self, text, timeout=30):
        end = time.time() + timeout
        while time.time() < end:
            for line in list(self.lines):
                if text in line:
                    return line
            if self.p.poll() is not None and not any(text in x for x in self.lines):
                time.sleep(0.2)
                return next((x for x in self.lines if text in x), None)
            time.sleep(0.05)
        return None

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGTERM)
        try:
            code = self.p.wait(30)
        except subprocess.TimeoutExpired:
            self.p.kill()
            code = None
        self.t1.join(10)
        if self.t2:
            self.t2.join(10)
        self.log.close()
        return code


def guards(exe, work, logs):
    """DG-T18."""
    for net in ("signet", "testnet4"):
        d = os.path.join(work, "guard-" + net)
        rfd, wfd = os.pipe()
        r = subprocess.run(ua([exe, "--data-dir", d, "--role", "host", "--network", net, "--no-chain",
                                        "--no-interface", "--test-secrets-out", str(wfd)]),
                           pass_fds=(wfd,), capture_output=True, text=True, timeout=60)
        os.close(wfd)
        with os.fdopen(rfd, "rb") as f:
            got = f.read()
        check(r.returncode != 0 and "regtest only" in r.stderr and got == b"" and not os.path.exists(d),
              "DG-T18: on %s the flag is refused, nothing written, no folder made (%s)" % (net, r.returncode))
    d = os.path.join(work, "guard-file")
    path = os.path.join(work, "not-a-pipe")
    fd = os.open(path, os.O_WRONLY | os.O_CREAT, 0o600)
    r = subprocess.run(ua([exe, "--data-dir", d, "--role", "host", "--no-chain", "--no-interface",
                                    "--test-regtest", "--network", "regtest", "--test-secrets-out", str(fd)]),
                       pass_fds=(fd,), capture_output=True, text=True, timeout=60)
    os.close(fd)
    check(r.returncode != 0 and "pipe only" in r.stderr and os.path.getsize(path) == 0 and not os.path.exists(d),
          "DG-T18: on regtest a regular file is refused and stays empty (%s)" % r.returncode)
    os.unlink(path)


def dump(exe, folder, role):
    r = subprocess.run(ua([exe, "--data-dir", folder, "--role", role, "--test-regtest", "--network",
                                    "regtest", "--no-chain", "--test-diag-dump"]),
                       capture_output=True, text=True, timeout=120)
    lines = [x[len("diag-entry "):] for x in r.stdout.splitlines() if x.startswith("diag-entry ")]
    stats = next((x for x in r.stdout.splitlines() if x.startswith("diag-stats ")), "")
    return r.returncode, lines, stats


def forms(secret):
    """(text forms, byte forms) of a secret, whole and by 8-byte window."""
    text, raw = set(), set()
    h = secret.hex()
    text |= {h, h.upper(), secret[::-1].hex(), base64.b64encode(secret).decode().rstrip("="),
             base64.urlsafe_b64encode(secret).decode().rstrip("=")}
    raw.add(secret)
    for i in range(0, max(1, len(secret) - 7)):
        w = secret[i:i + 8]
        if len(w) < 8:
            break
        text |= {w.hex(), w[::-1].hex(), str(int.from_bytes(w, "big")), str(int.from_bytes(w, "little"))}
    return text, raw


REP = 0x0101010101010101


def norm(w):
    """An 8-byte window XORed with its first byte repeated: equal for w and w ^ (k*8)."""
    return int.from_bytes(w, "big") ^ (w[0] * REP)


def scan(secrets, words, corpora_text, corpora_raw):
    """Hits: (where, kind). Never the secret."""
    hits = []
    windows = {}
    for kind, s in secrets:
        t, r = forms(s)
        for where, txt in corpora_text:
            low = txt.lower()
            if any((f.lower() in low) if not f.isdigit() else (f in txt) for f in t if len(f) >= 8):
                hits.append((where, kind))
        for i in range(0, len(s) - 7):
            w = s[i:i + 8]
            if len(set(w)) > 2:
                windows.setdefault(norm(w), kind)
        for where, data in corpora_raw:
            if any(f in data for f in r):
                hits.append((where, kind))
    # Raw windows, any repeated-byte XOR, in one pass over each file.
    for where, data in corpora_raw:
        for p in range(0, len(data) - 7):
            n = int.from_bytes(data[p:p + 8], "big") ^ (data[p] * REP)
            if n in windows:
                hits.append((where, windows[n] + " (8-byte window)"))
                break
    for kind, ws in words:
        parts = ws.split(" ")
        for i in range(0, len(parts) - 2):
            tri = " ".join(parts[i:i + 3])
            for where, txt in corpora_text:
                if tri in txt:
                    hits.append((where, kind + " (three words)"))
            for where, data in corpora_raw:
                if tri.encode() in data:
                    hits.append((where, kind + " (three words)"))
    return sorted(set(hits))


def raw_files(root):
    """(path relative to root, bytes) of every file under root."""
    out = []
    for d, _, ns in os.walk(root):
        for n in ns:
            p = os.path.join(d, n)
            try:
                with open(p, "rb") as f:
                    out.append((os.path.relpath(p, root), f.read()))
            except OSError:
                pass
    return out


def scan_leg(leg, exe, procs, folders, root, need, cut=(), leaked=None):
    """Every secret the leg's processes reported, against their traces, outputs and the raw folder `root`.
    `procs` and `folders` (name, folder, role) in the same order, one process per folder; `need`: the kinds
    each must report, by folder name. `cut`: exact payloads taken out of every corpus first (the payee's test
    invoice line, see the top). `leaked` (name, kind): a run with a planted leak, so the scan must fail, on
    that kind, in that process's output."""
    secrets = [(k, v) for p in procs for k, v in p.secrets]
    words = [(k, v.decode()) for k, v in secrets if k == "words"]
    others = [(k, v) for k, v in secrets if k not in ("planted", "words")]
    others.append(("passphrase_text", PASSPHRASE.encode()))
    texts = []
    for (name, folder, role), p in zip(folders, procs):
        code, lines, stats = dump(exe, folder, role)
        check(code == 0 and lines and " invalid=0" in stats and " unreadable=0" in stats,
              "%s: %s: the trace reads back, all valid (%d entries; %s)" % (leg, name, len(lines), stats))
        texts.append(("%s %s trace" % (leg, name), "\n".join(lines)))
        # B5: every secret draw of a random port, the executor's and the exit signer's, is counted in the trace
        sd = sum(1 for x in lines if '"type":"port.random"' in x and '"purpose":"secret"' in x)
        notes = sum(1 for k, _ in p.secrets if k in ("random_secret", "exit_random_secret"))
        check(sd == notes, "%s: %s: every secret draw reported is counted in the trace (%d traced, %d reported)"
              % (leg, name, sd, notes))
        kinds = {k for k, _ in p.secrets}
        check(need.get(name, set()) <= kinds, "%s: %s reported every kind it handles (missing %s)"
              % (leg, name, sorted(need.get(name, set()) - kinds)))
    for p in procs:
        texts.append(("%s %s output" % (leg, p.proc.name), "\n".join(p.proc.lines)))
    raws = raw_files(root)

    def cut_all(x, b):
        for c in cut:
            x = x.replace(c.encode() if b else c, b"<test invoice>" if b else "<test invoice>")
        return x
    texts = [(w, cut_all(t, False)) for w, t in texts]
    raws = [(w, cut_all(d, True)) for w, d in raws]
    hits = scan(others, words, texts, raws)
    if leaked:
        pname, kind = leaked
        where = [k for w, k in hits if w == "%s %s output" % (leg, pname) and k.split(" (")[0] == kind]
        check(where != [], "%s: the scan FAILS on the planted %s leak in %s's output (hits %s)"
              % (leg, kind, pname, hits[:10]))
        return secrets
    check(not hits, "%s: no secret in any encoding or 8-byte window, in traces, output or raw folders "
          "(%d secrets scanned; hits %s)" % (leg, len(others) + len(words), hits[:10]))
    return secrets


def plants_found(leg, secrets, required):
    """Every required kind, planted one secret at a time in each encoding the scan knows, is found."""
    for kind in sorted(required):
        s = next((v for k, v in secrets if k == kind and len(v) >= 16), None)
        if not check(s is not None, "%s: a %s was reported, to plant" % (leg, kind)):
            continue
        w = s[8:16]
        x = bytes(b ^ 0x5a for b in w)
        texts = [("hex", "a=" + s.hex()), ("HEX", "a=" + s.hex().upper()), ("reversed", "a=" + s[::-1].hex()),
                 ("base64", base64.b64encode(s).decode()), ("url-base64", base64.urlsafe_b64encode(s).decode()),
                 ("window hex", "x " + w.hex() + " y"), ("window reversed", "x " + w[::-1].hex() + " y"),
                 ("window u64 be", "n=%d" % int.from_bytes(w, "big")),
                 ("window u64 le", "n=%d" % int.from_bytes(w, "little"))]
        raws = [("raw", b"\x00head" + s + b"tail"), ("raw window", b"\x01" + w + b"\x02"),
                ("raw window xor", b"\x03" + x + b"\x04")]
        missed = [where for where, t in texts if not scan([(kind, s)], [], [(where, t)], [])] + \
                 [where for where, d in raws if not scan([(kind, s)], [], [], [(where, d)])]
        check(not missed, "%s: a planted %s is found in every form (missed: %s)" % (leg, kind, missed))


# The kinds each process of the channel leg handles, so that a note dropped from any of chan_port.c's places is
# missed: the host's own and the members' revealed per-commitment secrets (channel_secret_host, _member), each
# side's received ones (_received), the member's penalty set made with one (_penalty), the payee's payment
# secret, the onion's shared secrets where it is peeled (the host forwards, the payee receives); from the node
# core: every secret its channel part derives for a payment (pay_secret: the payee's preimage and payment
# secret, the payer's onion session key, the host's instance), the payee's preimage as drawn (preimage), and
# the preimage as the payer and the host receive it in the fulfil (preimage_received).
CHANNEL_NEED = {
    "host": {"channel_secret_host", "channel_secret_received", "onion_shared_secret", "random_secret",
             "pay_secret", "preimage_received"},
    "payer": {"channel_secret_member", "channel_secret_received", "channel_secret_penalty", "random_secret",
              "pay_secret", "preimage_received"},
    "payee": {"channel_secret_member", "channel_secret_received", "channel_secret_penalty", "payment_secret",
              "onion_shared_secret", "random_secret", "pay_secret", "preimage"},
}


def channel_leg(exe, work, leak=None):
    """The channel leg: see the top. `leak` (name, kind): that process prints the first secret of that kind
    it notes (--test-diag-leak), and the scan must fail on it."""
    leg = "channel" if not leak else "channel, planted %s leak" % leak[1]
    root = os.path.join(work, "chan" if not leak else "chan-leak-" + leak[1])
    logs = os.path.join(root, "logs")
    os.makedirs(logs)
    base = ["--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--diagnostics=on",
            "--test-regtest", "--network", "regtest"]
    procs = []
    folders = []
    cut = []
    u32 = lambda v: struct.pack(">I", v)  # noqa: E731
    u64 = lambda v: struct.pack(">Q", v)  # noqa: E731
    try:
        hd = os.path.join(root, "host")
        h = SecretsProc("chan-host", [exe, "--data-dir", hd, "--role", "host", "--listen", "127.0.0.1:0",
                                      "--name", "chost"] + base, logs)
        procs.append(h)
        folders.append(("host", hd, "host"))
        hk = h.proc.wait_for(r"host key=([0-9a-f]{66})")
        pl = h.proc.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
        if not check(hk is not None and pl is not None, "%s: the host starts and listens" % leg):
            return None
        hkey, port = hk.group(1), pl.group(1)
        mem = {}
        for name in ("payer", "payee"):
            d = os.path.join(root, name)
            plant = ["--test-diag-leak", leak[1]] if leak and leak[0] == name else []
            m = SecretsProc("chan-" + name, [exe, "--data-dir", d, "--role", "member", "--name", "c" + name,
                                             "--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port)]
                            + base + plant, logs)
            procs.append(m)
            folders.append((name, d, "member"))
            check(m.proc.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None,
                  "%s: the %s connects" % (leg, name))
            mem[name] = m.proc
        hc, payer, payee = h.proc, mem["payer"], mem["payee"]

        def keys(p, role, scope, index, c):
            mark = p.mark()
            p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
            m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
            return C.fields(m.group(1)) if m else None

        def bp(k):
            return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

        def open_channel(mp, name, scope, c, fund):
            index, cc = u32(3), u32(c)
            hks, mks = keys(hc, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
            mkm = mp.wait_for(r"member key=([0-9a-f]{66})")
            if not (hks and mks and mkm):
                check(False, "%s: the %s's channel keys" % (leg, name))
                return None
            mm = mp.mark()
            mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                        (14, u32(0))))
            check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
                  "%s: the %s saves conditions with a fee cap" % (leg, name))
            extra = [(30, u64(fund))] if fund else []
            mm, hm = mp.mark(), hc.mark()
            mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                        (20, bytes.fromhex(hks["factory"])), (22, bp(hks)), *extra))
            mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
            hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkm.group(1))), (14, scope), (16, index), (18, cc),
                        (20, bytes.fromhex(mks["factory"])), (22, bp(mks)), (24, bytes.fromhex(mks["K"])),
                        (26, bytes.fromhex(mks["payout"])), *extra))
            if not check(mo is not None, "%s: the %s's channel opens" % (leg, name)):
                return None
            chan = mo.group(1)
            check(hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and
                  mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None,
                  "%s: the %s's channel: commitment 0 on both sides" % (leg, name))
            return chan

        def balance(p, chan):
            mark = p.mark()
            p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
            m = p.wait_for(r"node-log (chan-status .*)", start=mark, timeout=10)
            return int(C.fields(m.group(1)).get("member_balance", -1)) if m else None

        scope = bytes([0x32]) * 32
        fund, amount = 300000, 4321
        c1 = open_channel(payer, "payer", scope, 7, fund)
        c2 = open_channel(payee, "payee", scope, 8, 0)
        if not (c1 and c2):
            return None
        im = payee.mark()
        payee.send(cmd(C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600))))
        r = C.wait_results(payee, im, 1)
        dec = payee.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=10)
        if not check(r and r[0][0] == 201 and dec is not None, "%s: the payee issues an invoice (%s)" % (leg, r)):
            return None
        cut.append(dec.group(1))
        pm = payer.mark()
        payer.send(cmd(C.PAY_SEND, (12, bytes.fromhex(dec.group(1))), (14, u64(10000)), (16, u64(amount)),
                       (18, u64(amount + 10))))
        r = C.wait_results(payer, pm, 1)
        check(r and r[0][0] == 202, "%s: the payer sends it (%s)" % (leg, r))
        want = (fund - amount, fund - amount, amount, amount)
        end, got = time.time() + 30, None
        while time.time() < end and got != want:
            got = (balance(payer, c1), balance(hc, c1), balance(payee, c2), balance(hc, c2))
            time.sleep(0.3)
        check(got == want, "%s: the payment settles on both ends of both channels (%s, want %s)" % (leg, got, want))
        time.sleep(1)
        bad = [(p.proc.name, x) for p in procs for x in p.proc.lines if "node-error" in x or "fatal" in x]
        check(not bad, "%s: no node-error or fatal line (%s)" % (leg, bad[:2]))
        for p in procs:
            check(p.stop() == 0, "%s: %s stops cleanly" % (leg, p.proc.name))
    finally:
        kill_all([p.proc for p in procs])
    return scan_leg(leg, exe, procs, folders, root, CHANNEL_NEED, cut,
                    leaked=("chan-" + leak[0], leak[1]) if leak else None)


# The exit leg's bounds (review B's L3): blocks mined past the automatic start before the sweep must be signed
# (the clean run needs about 280 in all), and how long the host may take to report one new block.
SWEEP_BLOCKS = 1000
TIP_WAIT = 120


def tip_reached(p, height, timeout, start):
    """The process reports a chain tip at `height` or above, at or after line `start`, within `timeout` s."""
    end = time.time() + timeout
    while True:
        i = p.index_of(r"chain-tip height=\d+", timeout=max(0.0, end - time.time()), start=start)
        if i is None:
            return False
        if int(re.search(r"chain-tip height=(\d+)", p.lines[i]).group(1)) >= height:
            return True
        start = i + 1


def exit_leg(exe, work, bindir):
    """The exit leg: see the top. The bitcoind folder is the chain's, not the program's: not scanned."""
    import lobby  # noqa: E402
    import slice1  # noqa: E402
    leg = "exit"
    tick = ("--test-sign-tick-ms", "100")
    root = os.path.join(work, "exit")
    os.makedirs(root)
    rt = slice1.Regtest(bindir, root)
    procs = []

    class W(slice1.ChainWorld):
        def args(self, who, role):
            return ua(super().args(who, role))

        def _start(self, who, role, extra):
            self.runs[who] = self.runs.get(who, 0) + 1
            p = SecretsProc("%s-%d" % (who, self.runs[who]), self.args(who, role) + list(extra) +
                            ["--diagnostics=on"], self.logs)
            procs.append(p)
            self.procs.append(p.proc)
            return p.proc

        def host_address(self):
            r = subprocess.run(self.args("host", "host") + ["--check-chain"], capture_output=True, text=True,
                               timeout=120)
            m = re.search(r"first-address=(bcrt1[a-z0-9]+)", r.stdout + r.stderr)
            return m.group(1) if m else None

    w = W(exe, root, "world", rt)
    try:
        addr = w.host_address()
        if not check(addr is not None, "%s: the host's first receive address" % leg):
            return None
        rt.pay(addr, slice1.FUNDED_SAT)
        h = w.host(*tick)
        if not check(lobby.started(h) and w.hkey is not None, "%s: the host starts" % leg):
            return None
        check(h.wait_for(r"wallet-coins count=1 ", timeout=30) is not None, "%s: its wallet port finds its coin" % leg)
        t = slice1.Terms(w.hkey, 900, lifetime=144)
        w.open(h, t)
        ms = [w.member(n, "--member-signing", "auto", *tick) for n in ("m1", "m2", "m3")]
        check(all(lobby.started(m) for m in ms), "%s: three members start" % leg)
        for m in ms:
            w.join(m, t)
        check(lobby.state(h, t, "host", slice1.FUNDING, timeout=300), "%s: the round is signed: Funding" % leg)
        check(slice1.bury(rt, [h] + ms, t), "%s: the factory goes Live everywhere" % leg)
        pm = h.wait_for(r"exit-planned scope=\w+ auto_from=(\d+)", timeout=30)
        if not check(pm is not None and h.wait_for(r"exit-hold-ok nodes=\d+ pin=none", timeout=10) is not None,
                     "%s: the host plans its recovery and its exit signer holds the tree" % leg):
            return None
        for m in ms:
            m.stop()
        auto = int(pm.group(1))
        n = int(rt.cli("getblockcount"))
        if auto - 1 > n:
            rt.mine(auto - 1 - n)
        # From the automatic start the host sends the root kickoff, then sweeps the root outputs at their
        # timeout. Paced by the host's own tip, not by wall time: a block is mined only once the host has
        # reported the last one (chain-tip), so a host slowed by load is waited for, never outrun past the
        # kickoff. Bounded by blocks (SWEEP_BLOCKS past the start) and by TIP_WAIT s without the host's tip.
        signed, stalled = None, None
        for _ in range(SWEEP_BLOCKS):
            mk = h.mark()
            rt.mine(1)
            t = int(rt.cli("getblockcount"))
            if not tip_reached(h, t, TIP_WAIT, mk):
                stalled = t
                break
            signed = h.wait_for(r"exit-sweep-signed inputs=\d+", timeout=0.3)
            if signed is not None:
                break
        why = ("the host never reported height %d within %d s" % (stalled, TIP_WAIT) if stalled else
               "within %d blocks of its start, each mined once the host saw the last" % SWEEP_BLOCKS)
        if not check(signed is not None, "%s: the host's exit signer signs the sweep (%s)" % (leg, why)):
            return None
        time.sleep(2)
        w.clean(leg)
        for p in procs:
            p.stop()
    finally:
        kill_all(w.procs)
        rt.stop()
    host = [p for p in procs if p.proc.name.startswith("host-")]
    folders = [("host", os.path.join(w.work, "host"), "host")] + \
        [(m, os.path.join(w.work, m), "member") for m in ("m1", "m2", "m3")]
    return scan_leg(leg, exe, procs, folders, w.work, {"host": {"exit_random_secret"}}) if host else None


def main():
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    bindir = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("GZ_BITCOIN_BIN", "")
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    guards(exe, work, logs)

    hdir, mdir = os.path.join(work, "host"), os.path.join(work, "member")
    runs = []
    try:
        host = Run("host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "host",
                            "--test-diag-plant"] + COMMON, logs)
        runs.append(host)
        kl = host.wait_for("host key=")
        pl = host.wait_for("listening address=127.0.0.1:")
        if not kl or not pl:
            check(False, "the regtest host starts and listens")
            return check.result("diag_secrets", logs)
        hkey = kl.split("host key=")[1].split()[0]
        port = pl.split("listening address=127.0.0.1:")[1].split()[0]
        member = Run("member", [exe, "--data-dir", mdir, "--role", "member", "--name", "m1", "--connect",
                                "%s@127.0.0.1:%s" % (hkey, port)] + COMMON, logs)
        runs.append(member)
        check(host.wait_for("connected peer=") is not None, "the member connects")
        for r in runs:
            r.wait_for("pings-done", timeout=15)
        time.sleep(1.5)
        for r in runs:
            check(r.stop() == 0, "%s stops cleanly" % r.name)
    finally:
        for r in runs:
            if r.p.poll() is None:
                r.p.kill()

    secrets = []
    for r in runs:
        secrets += [(k, v) for k, v in r.secrets]
    kinds = sorted({k for k, _ in secrets})
    check({"passphrase", "seed", "dsk", "private_key", "transport_key", "planted"} <= set(kinds),
          "every process reported its secrets (%d, kinds %s)" % (len(secrets), kinds))
    words = [(k, v.decode()) for k, v in secrets if k == "words"]
    planted = [v for k, v in secrets if k == "planted"]
    others = [(k, v) for k, v in secrets if k not in ("planted", "words")]
    others.append(("passphrase_text", PASSPHRASE.encode()))

    texts, raws = [], []
    for name, folder, role in (("host", hdir, "host"), ("member", mdir, "member")):
        code, lines, stats = dump(exe, folder, role)
        check(code == 0 and lines and " invalid=0" in stats and " unreadable=0" in stats,
              "%s: the trace reads back, all valid (%d entries; %s)" % (name, len(lines), stats))
        texts.append(("%s trace" % name, "\n".join(lines)))
    for r in runs:
        texts.append(("%s output" % r.name, "\n".join(r.lines)))
    for d, _, ns in os.walk(work):
        for n in ns:
            p = os.path.join(d, n)
            try:
                with open(p, "rb") as f:
                    raws.append((os.path.relpath(p, work), f.read()))
            except OSError:
                pass

    # The controls first: the scan must see them, in the host's trace only.
    ph = scan([("planted", v) for v in planted], [], texts, [])
    trace_hits = [h for h in ph if h[0] == "host trace"]
    check(len(planted) == 1 and trace_hits, "the planted secret is found in the host's trace (%s)" % ph)
    if planted:
        pv = planted[0]
        host_trace = texts[0][1]
        check(pv[::-1].hex() in host_trace, "control 1: the planted secret found as a 32-byte kind (reversed hex)")
        check(str(int.from_bytes(pv[8:16], "big")) in host_trace,
              "control 2: 8 bytes of it found as a decimal u64")
    hits = scan(others, words, texts, raws)
    check(not hits, "no secret in any encoding or 8-byte window, in traces, output or raw folders "
          "(%d secrets scanned; hits %s)" % (len(others) + len(words), hits[:10]))
    plants_found("ping", secrets, {"passphrase", "seed", "dsk", "private_key", "transport_key"})

    # The channel leg (8.3: the channel secrets, the payment secret, the onion's shared secret).
    got = channel_leg(exe, work)
    check(got is not None, "channel: the leg ran")
    if got is not None:
        plants_found("channel", got, set().union(*CHANNEL_NEED.values()))
    # The planted preimage (review B's M3): the payee prints its preimage once; the scan must fail on it.
    got = channel_leg(exe, work, leak=("payee", "preimage"))
    check(got is not None, "channel, planted preimage leak: the leg ran")

    # The exit leg (8.3: every secret draw of the exit signer's random port), with a regtest bitcoind only.
    if not bindir:
        print("SKIP: the exit leg (no bitcoind: give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
    elif not check(os.path.exists(os.path.join(bindir, "bitcoind")), "exit: bitcoind is in the folder named"):
        pass
    else:
        got = exit_leg(exe, work, bindir)
        check(got is not None, "exit: the leg ran")
        if got:
            plants_found("exit", got, {"exit_random_secret"})
    return check.result("diag_secrets", logs)


if __name__ == "__main__":
    sys.exit(main())
