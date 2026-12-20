#!/usr/bin/env python3
"""The secret scan (spec/diagnostics.md 8.3, DG-T2) and the secrets flag's
guards (DG-T18).

    python3 -I diag_secrets.py PATH_TO_GAZPACHO_TEST WORK_DIR

DG-T18: gazpacho-test with --test-secrets-out on signet and on testnet4
refuses to start and writes nothing to the pipe; on regtest it refuses a
regular file and accepts a pipe.

DG-T2: a regtest host and member, each with its own data folder and the
diagnostic mode on, exchange test pings over loopback. The host runs its
local interface: a browser signs in with the passphrase, and the local
socket (its token) reads the trace redacted and makes a redacted export.
Each process writes every secret it handles, by its registry kind
(tools/secret-kinds.txt), to its own --test-secrets-out pipe, read here into
memory only, never to a file. The host also writes the planted controls
(--test-diag-plant). Every registry kind whose scenario is "scan" must be
reported. After a clean stop, each folder's trace is decrypted and validated
(--test-diag-dump), then the scan (secret_scan.py) looks in:
  - the decrypted trace;
  - every process's output, and every API answer and export;
  - the bytes of every file in the work folder (the data folders, the
    runtime folder with the socket token, the logs), as bytes and as text.
For each secret: raw bytes, lower- and uppercase hex, byte-reversed hex,
base64 and URL-safe base64 at every alignment, by window; for every 8-byte
window the raw bytes XORed with any one repeated byte and the big- and
little-endian u64 decimal; for the words every three words. Any hit fails,
naming where, the kind and the form, never the secret. Exempt, by exact path
and for that kind only, what holds a secret by design: the socket token file
(api_token), each folder's diag/run.key (folder_key), and the browser's
sign-in answer, which carries its session token (api_token).

The controls, which must all be found:
  - the planted secret as a 32-byte kind (reversed hex) and 8 bytes of it
    as a decimal u64, in the host's trace;
  - a fake secret written into files of the scanned folder, one per
    encoding (raw, hex, HEX, base64, base64url), each found in its file;
  - in memory, the first secret of every reported kind in every encoding.
"""
import atexit
import http.client
import json
import os
import re
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diag_trace  # noqa: E402
import secret_scan  # noqa: E402
from gzp_harness import Checks, free_port, unlock_args  # noqa: E402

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


EXEMPT = (
    # (exact path relative to the work folder, the one kind it may hold, why)
    (re.compile(r"^runtime/gazpacho-[0-9a-f]+/socket\.token$"), "api_token", "the socket token file (local-api 4.6)"),
    (re.compile(r"^(host|member)/diag/run\.key$"), "folder_key", "the folder key's own file (diagnostics 5.9)"),
    (re.compile(r"^browser sign-in answer$"), "api_token", "the sign-in answer carries its session token (local-api 4.3)"),
)


def exempt(where, kind):
    return any(rx.match(where) and kind == k for rx, k, _ in EXEMPT)


def browser_sign_in(port):
    """POST /session with the passphrase, as the browser does: a session token (api_token)."""
    h = {"Origin": "http://127.0.0.1:%d" % port, "Sec-Fetch-Site": "same-origin", "Sec-Fetch-Mode": "cors",
         "Sec-Fetch-Dest": "empty", "Content-Type": "application/json"}
    for _ in range(10):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=60)
        c.request("POST", "/api/v1/session", body=json.dumps({"passphrase": PASSPHRASE}), headers=h)
        r = c.getresponse()
        raw = r.read()
        c.close()
        j = json.loads(raw) if raw else {}
        if r.status == 429:
            time.sleep(j.get("params", {}).get("retry_after_s", 1) + 0.1)
            continue
        return r.status, raw.decode("utf-8", "replace")
    return 0, ""


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    guards(exe, work, logs)
    runtime = os.path.join(work, "runtime")
    os.makedirs(runtime, mode=0o700)
    os.environ["XDG_RUNTIME_DIR"] = runtime   # the host's socket token goes here, inside the scanned folder

    hdir, mdir = os.path.join(work, "host"), os.path.join(work, "member")
    iport = free_port()
    runs, api_texts = [], []
    try:
        host = Run("host", [exe, "--data-dir", hdir, "--role", "host", "--listen", "127.0.0.1:0", "--name", "host",
                            "--test-diag-plant"] + [a for a in COMMON if a != "--no-interface"] +
                   ["--interface-port", str(iport)], logs)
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
        # The interface: a browser session, and the socket's redacted reads and export.
        bs, braw = browser_sign_in(iport)
        check(bs == 200, "a browser signs in with the passphrase (%d)" % bs)
        api_texts.append(("browser sign-in answer", braw))
        ce, xe = diag_trace.socket_call(hdir, runtime, "GET", "/diagnostics/entries?level=redacted&limit=200")
        check(ce == 200 and xe.get("entries"), "the socket reads the trace redacted (%d)" % ce)
        api_texts.append(("socket entries", json.dumps(xe)))
        cx, xx = diag_trace.socket_call(hdir, runtime, "POST", "/diagnostics/exports", {"level": "redacted"})
        cr, _, raw = diag_trace.socket_raw(hdir, runtime, "/diagnostics/exports/%s/file" % xx.get("export_id"))
        check(cx in (200, 202) and cr == 200 and raw, "the socket makes a redacted export (%d, %d)" % (cx, cr))
        api_texts.append(("socket export answer", json.dumps(xx)))
        try:
            api_texts.append(("redacted export", "\n".join(json.dumps(e) for e in diag_trace.export_lines(raw))))
        except (OSError, ValueError, EOFError):
            check(False, "the redacted export unpacks")
        time.sleep(1.5)
        for r in runs:
            check(r.stop() == 0, "%s stops cleanly" % r.name)
    finally:
        for r in runs:
            if r.p.poll() is None:
                r.p.kill()

    secrets_ = []
    for r in runs:
        secrets_ += [(k, v) for k, v in r.secrets]
    reg = secret_scan.registry()
    kinds = sorted({k for k, _ in secrets_})
    want = {k for k, scen in reg.items() if scen == "scan"}
    check(want <= set(kinds) and set(kinds) <= set(reg),
          "every registry kind of scenario 'scan' is reported, and nothing outside the registry "
          "(%d secrets; missing %s; unregistered %s)" % (len(secrets_), sorted(want - set(kinds)),
                                                         sorted(set(kinds) - set(reg))))
    words = [(k, v.decode()) for k, v in secrets_ if k == "words"]
    planted = [v for k, v in secrets_ if k == "planted"]
    others = [(k, v) for k, v in secrets_ if k not in ("planted", "words")]
    others.append(("passphrase", PASSPHRASE.encode()))

    texts, raws = [], []
    for name, folder, role in (("host", hdir, "host"), ("member", mdir, "member")):
        code, lines, stats = dump(exe, folder, role)
        check(code == 0 and lines and " invalid=0" in stats and " unreadable=0" in stats,
              "%s: the trace reads back, all valid (%d entries; %s)" % (name, len(lines), stats))
        texts.append(("%s trace" % name, "\n".join(lines)))
    for r in runs:
        texts.append(("%s output" % r.name, "\n".join(r.lines)))
    texts += api_texts
    # The on-disk controls: a fake secret in each encoding, in files of the scanned folder.
    fake = secrets.token_bytes(32)
    controls = secret_scan.write_controls(os.path.join(work, "control"), fake)
    for d, _, ns in os.walk(work):
        for n in ns:
            p = os.path.join(d, n)
            try:
                with open(p, "rb") as f:
                    raws.append((os.path.relpath(p, work), f.read()))
            except OSError:
                pass

    # The controls first: the scan must see them.
    ph = secret_scan.Scanner([("planted", v) for v in planted]).scan(texts, [])
    check(len(planted) == 1 and any(h[0] == "host trace" for h in ph),
          "the planted secret is found in the host's trace (%s)" % ph)
    if planted:
        pv = planted[0]
        host_trace = texts[0][1]
        check(pv[::-1].hex() in host_trace, "control 1: the planted secret found as a 32-byte kind (reversed hex)")
        check(str(int.from_bytes(pv[8:16], "big")) in host_trace,
              "control 2: 8 bytes of it found as a decimal u64")
    ch = secret_scan.Scanner([("control", fake)]).scan([], raws)
    for name, enc in controls:
        rel = os.path.join("control", name)
        check(any(h[0] == rel and h[1] == "control" for h in ch),
              "control 3: the fake secret is found as %s in a file of the scanned folder (%s)" % (enc, rel))
    sc = secret_scan.Scanner(others, words)
    missed = [(n, k) for n, k, data in secret_scan.in_memory_controls(others)
              if k not in {x for x, _ in sc.find(data)}]
    check(not missed, "control 4: every reported kind is found in every encoding (%d kinds; missed %s)"
          % (len({k for k, _ in others}), missed[:10]))
    hits = sc.scan(texts, [(w, d) for w, d in raws if not w.startswith("control/")], exempt)
    check(not hits, "no secret in any encoding or 8-byte window, in traces, output, API answers or files "
          "(%d secrets, %d texts, %d files; hits %s)" % (len(others) + len(words), len(texts), len(raws), hits[:10]))
    return check.result("diag_secrets", logs)


if __name__ == "__main__":
    sys.exit(main())
