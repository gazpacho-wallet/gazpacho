#!/usr/bin/env python3
"""Job invslots (#300's LP-2; payment.md PM-3a): a member receives more
payments than its invoice table holds (GZ_PAY_MAX_INV = 16), end to end
through four programs: two payers, the host and the payee, every channel
taken as a design-2 factory's past the gate (--test-pay-live, test builds
only). Two payers, because a payer's own table of payments out is a cap of
its own (PM-OP-6): 11 payments each, 22 received.

Asserted: every invoice is issued (201; before the fix the 17th was refused
503 node_busy); every payment moves exactly its amount on both ends of both
channels; from the 17th invoice on, each takes the slot of the oldest paid
one, whose invoice object is withdrawn (view ... gone=1), exactly once and in
order; the payee restarts after receipt 12 and after receipt 18 (from its
journal) and re-emits only the 16 newest invoices; a late duplicate of the
first invoice, paid by the second payer (who never paid it), is failed: no
balance moves; the host restarts once too. No node-error anywhere.

Usage: pay_slots.py <gazpacho-test> <workdir>"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000          # sat: each payer's opening balance (tests only)
MAX_INV = 16           # GZ_PAY_MAX_INV
EACH = 11              # payments per payer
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
    return check.result("pay_slots", logs)


def run(exe, work, logs, procs):
    def host_proc(name, port="0"):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen",
                        "127.0.0.1:%s" % port, "--name", "hostslots", "--no-chain", "--no-interface",
                        "--test-commands", "--test-pay-live"], logs, stdin=True)
        procs.append(p)
        return p

    hc = host_proc("host")
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name, folder):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)], logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    p1, p2, pb = member_proc("payer1", "payer1"), member_proc("payer2", "payer2"), member_proc("payee", "payee")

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

    scope = bytes([0x32]) * 32
    c1 = open_channel(p1, "payer1", scope, 7, FUND)
    c2 = open_channel(p2, "payer2", scope, 8, FUND)
    cb = open_channel(pb, "payee", scope, 9, 0)
    if not (c1 and c2 and cb):
        return

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        r = C.wait_results(p, mark, 1)
        check(len(r) == 1 and r[0][0] == 200, "the channel status call is answered 200 (%s)" % (r,))
        return C.fields(m.group(1)) if m else {}

    def balances():
        """payer1 (its end, the host's), payer2 (both), payee (both)"""
        return tuple(int(status(p, ch).get("member_balance", -1))
                     for p, ch in ((p1, c1), (hc, c1), (p2, c2), (hc, c2), (pb, cb), (hc, cb)))

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        why = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=1)
        return mark, (r[0] if r else None), (why.group(1) if why else None)

    def wait_balances(want, what):
        end, got = time.time() + 30, None
        while time.time() < end:
            got = balances()
            if got == want:
                break
            time.sleep(0.3)
        check(got == want, "%s (%s, want %s)" % (what, got, want))
        return got

    invs = []      # (id, decoded bytes), in issue order

    def invoice(n, amount):
        im, r, why = call(pb, C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
        check(r is not None and r[0] == 201, "%d: the payee issues an invoice of %d sat (%s, %s)" % (n, amount, r, why))
        dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        if not dec:
            check(False, "%d: the invoice's decoded form" % n)
            return im, None, None
        inv = bytes.fromhex(dec.group(1))
        iid = "inv_" + inv[:8].hex()
        check(pb.wait_for(r"view kind=12 id=%s version=\d+(?!\d| gone)" % iid, start=im, timeout=5) is not None,
              "%d: the invoice's object %s is shown" % (n, iid))
        return im, iid, inv

    def send(payer, inv, amount):
        _, r, why = call(payer, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)), (18, u64(amount + 10)))
        return r, why

    GONE = r"view kind=12 id=\w+ version=\d+ gone=1"
    gone_before = 0
    now = balances()
    check(now == (FUND, FUND, FUND, FUND, 0, 0), "start: each payer holds %d, the payee none (%s)" % (FUND, now))
    amounts = [1000 + 37 * n for n in range(1, 2 * EACH + 1)]
    for n in range(1, 2 * EACH + 1):
        amount = amounts[n - 1]
        im, iid, inv = invoice(n, amount)
        if inv is None:
            return
        invs.append((iid, inv))
        # from the 17th on, the oldest paid invoice's object is withdrawn, once, in this call
        if n > MAX_INV:
            old = invs[n - 1 - MAX_INV][0]
            check(pb.wait_for(r"view kind=12 id=%s version=\d+ gone=1" % old, start=im, timeout=5) is not None,
                  "%d: the slot of invoice %d is taken, its object %s withdrawn" % (n, n - MAX_INV, old))
        else:
            check(pb.find(r"view kind=12 id=\w+ version=\d+ gone=1", start=im)[0] is None,
                  "%d: no invoice object withdrawn while a slot is free" % n)
        payer = p1 if n % 2 else p2
        r, why = send(payer, inv, amount)
        check(r is not None and r[0] == 202, "%d: the payer sends it (%s, %s)" % (n, r, why))
        if n % 2:
            want = (now[0] - amount, now[1] - amount, now[2], now[3], now[4] + amount, now[5] + amount)
        else:
            want = (now[0], now[1], now[2] - amount, now[3] - amount, now[4] + amount, now[5] + amount)
        now = wait_balances(want, "%d: %d sat moved, both ends of both channels agree" % (n, amount))
        if n in (12, 18):
            gone_before += pb.count(GONE)   # each run of the payee logs its own withdrawals
            pb.stop()
            pb = member_proc("payee-restart-%d" % n, "payee")
            # the start re-emits the invoices it holds: the 16 newest, never a taken one
            ok = pb.wait_for(r"view kind=12 id=%s version=" % iid, timeout=20) is not None
            check(ok, "%d: after the payee's restart its newest invoice is shown again" % n)
            time.sleep(1)
            shown = set(i for i, _ in invs if pb.find(r"view kind=12 id=%s " % i)[0] is not None)
            kept = set(i for i, _ in invs[-MAX_INV:])
            check(shown == kept, "%d: after the restart exactly the %d newest invoices are shown (%d shown)"
                  % (n, len(kept), len(shown)))
            now = wait_balances(now, "%d: after the payee's restart the balances are as before" % n)
        if n == 14:
            hc.stop()
            ma, mb, mc = p1.mark(), p2.mark(), pb.mark()
            hc = host_proc("host-restarted", port)
            ok = all(p.wait_for(r"connected peer=%s" % peer_id(hkey), start=m, timeout=20) is not None
                     for p, m in ((p1, ma), (p2, mb), (pb, mc)))
            check(ok, "every member reconnects to the restarted host")
            time.sleep(1)
            now = wait_balances(now, "after the host's restart the balances are as before")

    total = sum(amounts)
    check(now[4] == total and now[5] == total, "the payee received %d payments, %d sat in all (%s)"
          % (2 * EACH, total, now))
    gone = gone_before + pb.count(GONE)
    check(gone == 2 * EACH - MAX_INV, "exactly %d invoice objects withdrawn in all, over the payee's three runs (%d)"
          % (2 * EACH - MAX_INV, gone))

    # a late duplicate: invoice 1 (paid by payer1, its slot taken) paid by payer2, who has no record of it
    hm = hc.mark()
    r, why = send(p2, invs[0][1], amounts[0])
    check(r is not None and r[0] == 202, "the late duplicate of invoice 1 is sent (%s, %s)" % (r, why))
    time.sleep(3)
    wait_balances(now, "the late duplicate is not credited: no balance moves")
    check(hc.find(r"pay-not-taken|chan-drop", start=hm)[0] is None, "the host took every message")
    # and the payer's own record of a paid invoice still refuses to pay it twice (PM-4)
    r, why = send(p1, invs[0][1], amounts[0])
    check(r is not None and r[0] != 202, "payer1 refuses to pay invoice 1 again (%s, %s)" % (r, why))
    wait_balances(now, "nothing moved for the refused second payment")
    for p, who in ((hc, "host"), (p1, "payer1"), (p2, "payer2"), (pb, "payee")):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % who)


if __name__ == "__main__":
    sys.exit(main())
