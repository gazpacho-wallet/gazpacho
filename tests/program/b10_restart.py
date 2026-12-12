#!/usr/bin/env python3
"""program_b10_restart (spec/local-api.md 4.10 IL-8, storage-encryption.md
8.7.2 B10; T-B0-5's restart variant): a released, unremoved incoming payment
is in the sealed deadline list from the batch of its release, and a wallet
that crashes right after the release restarts locked with the entry, its
deadline the design-2 unlock_by.

Three programs as program_pay_live (--test-pay-live, no chain, test
commands): a payer member, the host and a payee member that has a key
store (so a bundle). The host drops every update_fulfill_htlc it receives
(--test-drop-kind 1036), so the payee's payment stays released and never
settles: the payee keeps the secret and the host the payment.

  1. the payer pays 1,000 sat; the payee releases: its bundle is written with
     one B10 entry, kind payment, its channel and h, deadline
     go_on_chain_by(h) below h; the payee's balance is unchanged (not
     settled), and so is the payer's on the host's side;
  2. the payee is killed (SIGKILL) and started again, locked
     (--test-stay-locked): its locked watcher reads B10 with the same entry,
     unlock_by = that deadline;
  3. the bundle holds no amount: the payment's 1,000,000 msat and 1,000 sat
     values appear in no deadline line (B10 holds heights and local numbers
     only).

The entry's removal when the payment ends is not shown here: a host that
dropped the fulfil refuses the payee's next commitment (the fault is not a
lost connection), so the payment never settles in this fixture.

Usage: b10_restart.py <gazpacho-test> <workdir>"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000
AMOUNT = 1000
FULFILL_KIND = 1036   # update_fulfill_htlc (core/node/chanpart.c)
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(exe, work, logs, procs)
    finally:
        kill_all(procs)
    return check.result("b10_restart", logs)


def run(exe, work, logs, procs):
    store = os.path.join(work, "payee-keystore")
    os.makedirs(store)
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                       "--name", "hostpay", "--no-chain", "--no-interface", "--test-commands", "--test-pay-live",
                       "--test-drop-kind", str(FULFILL_KIND)], logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name, folder, extra=()):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra), logs, stdin=True)
        procs.append(p)
        return p

    pa = member_proc("payer", "payer")
    pb = member_proc("payee", "payee", ("--test-key-store", store))
    for p, who in ((pa, "payer"), (pb, "payee")):
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % who)

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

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
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        C.wait_results(p, mark, 1)
        return C.fields(m.group(1)) if m else {}

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        return mark, (r[0] if r else None)

    # 1. the payment: released by the payee, its fulfil dropped by the host
    bmark = pb.mark()
    im, r = call(pb, C.PAY_INVOICE, (12, u64(AMOUNT)), (14, u64(3600)))
    check(r is not None and r[0] == 201, "the payee issues an invoice of %d sat (%s)" % (AMOUNT, r))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    if not dec:
        check(False, "the invoice's decoded form")
        return
    inv = bytes.fromhex(dec.group(1))
    _, r = call(pa, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(AMOUNT)), (18, u64(AMOUNT + 10)))
    check(r is not None and r[0] == 202, "the payer sends it (%s)" % (r,))
    dl = pb.wait_for(r"bundle-deadline kind=1 payment=(\d+) channel=(\d+) h=(\d+) by=(\d+)", start=bmark, timeout=30)
    check(dl is not None, "the payee's release puts one B10 entry in its bundle")
    if not dl:
        return
    pay_id, ch, h, by = (int(x) for x in dl.groups())
    check(0 < by < h, "B10's deadline is go_on_chain_by(h), below h (h=%d, by=%d)" % (h, by))
    wr = pb.wait_for(r"bundle-written factories=0 counter=(\d+) bytes=\d+ deadlines=1\b", start=bmark, timeout=10)
    check(wr is not None, "the bundle is written with the entry (no factory, one deadline)")
    n = pb.wait_for(r"bundle-deadlines n=1 unlock_by=(\d+)", start=bmark, timeout=5)
    check(n is not None and int(n.group(1)) == by, "the payee's unlock_by is that deadline")
    time.sleep(1.0)
    pbal, hbal = int(status(pb, cb).get("member_balance", -1)), int(status(hc, ca).get("member_balance", -1))
    check(pbal == 0, "not settled: the payee's balance is still 0 (%d)" % pbal)
    check(hbal == FUND - AMOUNT, "the payer's side: the host holds the payer's %d sat in flight (%d)" % (AMOUNT, hbal))
    check(pb.count(r"bundle-deadlines n=0", start=bmark) == 0, "the entry is not removed while the payment stays")

    # 2. the crash right after the release, and the locked restart
    pb.p.kill()
    pb.exit_code()
    lk = member_proc("payee-locked", "payee", ("--test-key-store", store, "--test-stay-locked"))
    got = lk.wait_for(r"lwatch-deadlines n=(\d+) unlock_by=(\d+)", timeout=30)
    check(got is not None and got.groups() == ("1", str(by)),
          "restarted locked: the watcher reads B10, one entry, unlock_by %d (%s)" % (by, got.groups() if got else None))
    check(lk.count(r"wallet state=unlocked") == 0, "the payee stays locked")
    check(lk.count(r"lwatch-deadlines refused") == 0 and lk.count(r"bundle=bundle_damaged") == 0,
          "the bundle and its list read")

    # 3. heights and local numbers only
    lines = [l for p in (pb, lk) for l in p.lines if "deadline" in l]
    check(not any(str(AMOUNT * 1000) in l or (" %d " % AMOUNT) in (l + " ") for l in lines),
          "no deadline line carries the amount")
    for p, who in ((hc, "host"), (pa, "payer")):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % who)


if __name__ == "__main__":
    sys.exit(main())
