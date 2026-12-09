#!/usr/bin/env python3
"""The secret scan (spec/diagnostics.md 8.3, DG-T2) and the secrets flag's
guards (DG-T18).

    python3 -I diag_secrets.py PATH_TO_GAZPACHO_TEST WORK_DIR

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
"""
import atexit
import base64
import os
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import Checks, unlock_args  # noqa: E402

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
        buf = b""
        with os.fdopen(rfd, "rb") as f:
            for chunk in iter(lambda: f.read(65536), b""):
                buf += chunk
        for line in buf.decode().splitlines():
            parts = line.split(" ")
            if len(parts) == 3 and parts[0] == "secret":
                self.secrets.append((parts[1], bytes.fromhex(parts[2])))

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


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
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
    return check.result("diag_secrets", logs)


if __name__ == "__main__":
    sys.exit(main())
