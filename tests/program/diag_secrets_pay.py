#!/usr/bin/env python3
"""DG-T2's secret scan (spec/diagnostics.md 8.3) on channels and a payment:
the "pay" scenario of tools/secret-kinds.txt.

    python3 -I diag_secrets_pay.py PATH_TO_GAZPACHO_TEST WORK_DIR

Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

A payer member, the host and a payee member (three gazpacho-test processes on
regtest, no chain, the diagnostic mode on), as program_pay_live runs them:
two channels taken as a design-2 factory's past the gate (--test-pay-live),
then one payment through the host. Each process writes every secret it
handles to its own --test-secrets-out pipe. Then every process stops, and:

  1. every registry kind of scenario "pay" is reported (per-commitment
     secrets, the payment engine's draws, onion shared secrets), and nothing
     outside the registry;
  2. no reported secret, in any encoding or 8-byte window (secret_scan.py),
     is in any process's decrypted trace, its output, or any file of the
     three data folders.

The passphrase and the words are left to program_diag_secrets, which runs
with a passphrase of its own (the shared test passphrase is plain words that
the program's output can hold by chance). Exempt by design: two test-build
output lines (the decoded invoice for the test's own payer, which carries the
payment secret as a BOLT 11 invoice does; the host's own signed commitment,
GZ_TEST_KINDS only, for the regtest tests that publish it) and the folder
key's own file, diag/run.key.
"""
import json
import os
import re
import shutil
import signal
import struct
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import secret_scan  # noqa: E402
from diag_trace import diag_dump  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000
NET = ["--test-regtest", "--network", "regtest", "--diagnostics=on", "--no-chain", "--no-interface",
       "--test-commands", "--test-pay-live"]
# Test-build output lines that carry a reported value by design (never in a trace):
#   pay-test-invoice: the decoded invoice for the test's own payer (a BOLT 11 invoice carries the payment secret);
#   chan-own-raw: the host's own commitment, signed (GZ_TEST_KINDS only), for the regtest tests that publish it.
EXEMPT_LINE = re.compile(r"node-log (pay-test-invoice decoded=|chan-own-raw )")
# The folder key's own file (diagnostics 5.9), as program_diag_secrets exempts it.
EXEMPT_FILE = re.compile(r"^(host|payer|payee)/diag/run\.key$")
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731


class Secrets:
    """A --test-secrets-out pipe, read into memory."""

    def __init__(self):
        self.rfd, self.wfd = os.pipe()
        os.set_inheritable(self.wfd, True)
        self.got = []
        self.t = threading.Thread(target=self._read, daemon=True)
        self.t.start()

    def args(self):
        return ["--test-secrets-out", str(self.wfd)]

    def started(self):
        os.close(self.wfd)

    def _read(self):
        buf = b""
        with os.fdopen(self.rfd, "rb") as f:
            for chunk in iter(lambda: f.read(65536), b""):
                buf += chunk
        for line in buf.decode().splitlines():
            parts = line.split(" ")
            if len(parts) == 3 and parts[0] == "secret":
                self.got.append((parts[1], bytes.fromhex(parts[2])))


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs, pipes = [], []
    try:
        run(exe, work, logs, procs, pipes)
    finally:
        kill_all(procs)
    for s in pipes:
        s.t.join(30)

    got = [x for s in pipes for x in s.got]
    reg = secret_scan.registry()
    kinds = {k for k, _ in got}
    want = {k for k, scen in reg.items() if scen == "pay"}
    check(want and want <= kinds and kinds <= set(reg),
          "every registry kind of scenario 'pay' is reported, nothing outside the registry "
          "(%d secrets; missing %s; unregistered %s)" % (len(got), sorted(want - kinds), sorted(kinds - set(reg))))
    others = [(k, v) for k, v in got if k not in ("passphrase", "words", "planted")]

    texts, raws = [], []
    for name, role in (("host", "host"), ("payer", "member"), ("payee", "member")):
        code, entries, stats = diag_dump(exe, os.path.join(work, name))
        check(code == 0 and entries and stats.get("invalid") == "0",
              "%s: the trace reads back, all valid (%d entries; %s)" % (name, len(entries), stats))
        texts.append(("%s trace" % name, "\n".join(json.dumps(e) for e in entries)))
    for p in procs:
        texts.append(("%s output" % p.name, "\n".join(x for x in p.lines if not EXEMPT_LINE.search(x))))
    for name in ("host", "payer", "payee"):
        for d, _, ns in os.walk(os.path.join(work, name)):
            for n in ns:
                path = os.path.join(d, n)
                try:
                    with open(path, "rb") as f:
                        raws.append((os.path.relpath(path, work), f.read()))
                except OSError:
                    pass
    sc = secret_scan.Scanner(others, [])
    missed = [(n, k) for n, k, data in secret_scan.in_memory_controls(others)
              if k not in {x for x, _ in sc.find(data)}]
    check(not missed, "control: every reported kind is found in every encoding (missed %s)" % missed[:10])
    hits = sc.scan(texts, raws, lambda where, kind: kind == "folder_key" and EXEMPT_FILE.match(where) is not None)
    check(not hits, "no secret in any encoding or 8-byte window, in traces, output or files "
          "(%d secrets, %d texts, %d files; hits %s)" % (len(others), len(texts), len(raws), hits[:10]))
    return check.result("diag_secrets_pay", logs)


def run(exe, work, logs, procs, pipes):
    def start(name, args):
        s = Secrets()
        p = Proc(name, args + s.args(), logs, stdin=True, pass_fds=(s.wfd,))
        s.started()
        procs.append(p)
        pipes.append(s)
        return p

    hc = start("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                        "--name", "hostpay"] + NET)
    m = hc.wait_for(r"host key=([0-9a-f]{66})")
    pm = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)")
    if not (m and pm):
        check(False, "the host starts")
        return
    hkey, port = m.group(1), pm.group(1)

    def member(name):
        p = start(name, [exe, "--data-dir", os.path.join(work, name), "--role", "member", "--name", name,
                         "--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + NET)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    pa, pb = member("payer"), member("payee")

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        mk = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(mk.group(1)) if mk else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c, fund):
        index, cc = struct.pack(">I", 3), struct.pack(">I", c)
        hk, mk = keys(hc, "host", scope, index, cc), keys(mp, "member", scope, index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                    (14, struct.pack(">I", 0))))
        check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
              "%s saves conditions with a fee cap" % name)
        extra = [(30, u64(fund))] if fund else []
        mm, hm = mp.mark(), hc.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk)), *extra))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                    (20, bytes.fromhex(mk["factory"])), (22, bp(mk)), (24, bytes.fromhex(mk["K"])),
                    (26, bytes.fromhex(mk["payout"])), *extra))
        if not mo:
            check(False, "%s's channel opens" % name)
            return None
        chan = mo.group(1)
        ok = hc.wait_for(r"node-log chan-own channel=%s n=0" % chan, start=hm, timeout=20) is not None and \
            mp.wait_for(r"node-log chan-signed-other channel=%s n=0" % chan, start=mm, timeout=20) is not None
        check(ok, "%s's channel: commitment 0 on both sides" % name)
        return chan

    ca = open_channel(pa, "payer", bytes([0x31]) * 32, 7, FUND)
    cb = open_channel(pb, "payee", bytes([0x31]) * 32, 8, 0)
    if not (ca and cb):
        return

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        ms = p.wait_for(r"node-log (chan-status .*)", start=mark)
        C.wait_results(p, mark, 1)
        return C.fields(ms.group(1)) if ms else {}

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        return r[0] if r else None

    amount = 1000
    r = call(pb, C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
    check(r is not None and r[0] == 201, "the payee issues an invoice (%s)" % (r,))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", timeout=5)
    if not dec:
        check(False, "the invoice's decoded form")
        return
    r = call(pa, C.PAY_SEND, (12, bytes.fromhex(dec.group(1))), (14, u64(10000)), (16, u64(amount)),
             (18, u64(amount + 10)))
    check(r is not None and r[0] == 202, "the payer sends it (%s)" % (r,))
    end, got = time.time() + 30, None
    while time.time() < end:
        got = int(status(pb, cb).get("member_balance", -1))
        if got == amount:
            break
        time.sleep(0.3)
    check(got == amount, "paid: the payee holds %d sat (%s)" % (amount, got))
    for p in (pa, pb, hc):
        p.p.send_signal(signal.SIGTERM)
        check(p.exit_code(30) == 0, "%s stops cleanly" % p.name)


if __name__ == "__main__":
    sys.exit(main())
