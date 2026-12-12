#!/usr/bin/env python3
"""rev206b M-2: a real payment through the node, end to end: a payer member,
the host and a payee member, three programs, with every channel taken as a
design-2 factory's past the gate (--test-pay-live, test builds only; the
member's opening balance is CHP_CMD_OPEN's field 30, as the payment
simulator's). The host's second channel opens on its live payment engine;
then a payment; then the host restarts (a start that is not a restore) and a
second payment runs over the same channels; then both members restart too
and a third runs. Each step asserts the balances on both ends of both
channels, and that nothing was dropped for a blocked engine (rev206b M-1:
the host's engine blocked for good after its second channel or a restart).

CN-18 (channel.md 14; safety-rule.md 12): then the payee, holding 4,200
sat, restarts with its factory failing the zero-balance gate
(--test-gate-failed, test builds only, as after a restore or a builder
change). Its channel freezes: gate_failed is raised once, payments stop (its
invoice refused), and the 4,200 it is owed stays on both ends of the channel.
The freeze is derived again at every start: a second start under the failed
gate freezes again; a start whose gate passes does not. Then mid-session
(CHP_CMD_GATE): the gate fails while the payee runs; the host's next offer
freezes it, the 4,200 stays, a new invoice is refused 409 not_live, and a
tip queues the leave alone by the held path.

Usage: pay_live.py <gazpacho-test> <workdir>"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, kill_all, peer_id  # noqa: E402

check = Checks()
FUND = 300000          # sat: the payer's opening balance (tests only)
FUNDING = 1000500      # sat: the stand-in leaf's channel amount (composite case 13)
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
    return check.result("pay_live", logs)


def run(exe, work, logs, procs):
    def host_proc(name, port="0"):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen",
                        "127.0.0.1:%s" % port, "--name", "hostpay", "--no-chain", "--no-interface",
                        "--test-commands", "--test-pay-live"], logs, stdin=True)
        procs.append(p)
        return p

    hc = host_proc("host")
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name, folder, extra=()):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)] + list(extra), logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    pa, pb = member_proc("payer", "payer"), member_proc("payee", "payee")

    def keys(p, role, scope, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, scope, c, fund):
        """The member mp's channel with the host; `fund` its opening balance."""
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
    cb = open_channel(pb, "payee", bytes([0x31]) * 32, 8, 0)   # the host's second channel, on its live engine
    if not (ca and cb):
        return

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        # its own command-result too: printed after the status line, it would
        # otherwise land after the next call's mark and be read as that call's
        # (CI: the invoice after the host's restart read as 200)
        r = C.wait_results(p, mark, 1)
        check(len(r) == 1 and r[0][0] == 200, "the channel status call is answered 200 (%s)" % (r,))
        return C.fields(m.group(1)) if m else {}

    def balances(h):
        return (int(status(pa, ca).get("member_balance", -1)), int(status(h, ca).get("member_balance", -1)),
                int(status(pb, cb).get("member_balance", -1)), int(status(h, cb).get("member_balance", -1)))

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        why = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=1)
        return mark, (r[0] if r else None), (why.group(1) if why else None)

    def pay(h, n, amount, before):
        """Payment n of `amount` sat, payer to payee through host h; the
        balances on both ends of both channels after it."""
        im, r, why = call(pb, C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
        check(r is not None and r[0] == 201, "%d: the payee issues an invoice of %d sat (%s, %s)" % (n, amount, r, why))
        dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        if not dec:
            check(False, "%d: the invoice's decoded form" % n)
            return before
        inv = bytes.fromhex(dec.group(1))
        check(struct.unpack(">Q", inv[65:73])[0] == amount * 1000, "%d: the invoice is for %d msat" % (n, amount * 1000))
        hm = h.mark()
        _, r, why = call(pa, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)), (18, u64(amount + 10)))
        check(r is not None and r[0] == 202, "%d: the payer sends it (%s, %s)" % (n, r, why))
        want = (before[0] - amount, before[1] - amount, before[2] + amount, before[3] + amount)
        end, got = time.time() + 30, None
        while time.time() < end:
            got = balances(h)
            if got == want:
                break
            time.sleep(0.3)
        check(got == want, "%d: paid: payer %d -> %d, payee %d -> %d, the host agrees on both channels (%s)"
              % (n, before[0], want[0], before[2], want[2], got))
        check(h.find(r"pay-not-taken|chan-drop|pay-not-set-up|pay-role-mismatch", start=hm)[0] is None,
              "%d: the host took every message (no pay-not-taken, chan-drop or set-up failure)" % n)
        return got if got is not None else before

    start = balances(hc)
    check(start == (FUND, FUND, 0, 0), "the payer holds %d sat, the payee none, both ends agree (%s)" % (FUND, start))
    now = pay(hc, 1, 1000, start)          # after the host's second channel (M-1)

    # the host restarts: a start that is not a restore (M-1)
    hc.stop()
    ma, mb = pa.mark(), pb.mark()
    hc = host_proc("host-restarted", port)
    check(hc.wait_for(r"node-log chan-resumed channel=%s " % ca, timeout=20) is not None and
          hc.wait_for(r"node-log chan-resumed channel=%s " % cb, timeout=20) is not None,
          "the host resumes both channels after its restart")
    ok = pa.wait_for(r"connected peer=%s" % peer_id(hkey), start=ma, timeout=20) is not None and \
        pb.wait_for(r"connected peer=%s" % peer_id(hkey), start=mb, timeout=20) is not None
    check(ok, "both members reconnect to the restarted host")
    time.sleep(1)
    check(balances(hc) == now, "after the host's restart the balances are as before (%s)" % (now,))
    now = pay(hc, 2, 2500, now)

    # both members restart as well
    pa.stop()
    pb.stop()
    pa, pb = member_proc("payer-restarted", "payer"), member_proc("payee-restarted", "payee")
    time.sleep(1)
    check(balances(hc) == now, "after the members' restarts the balances are as before (%s)" % (now,))
    now = pay(hc, 3, 700, now)
    check(now == (FUND - 4200, FUND - 4200, 4200, 4200), "in all, 4,200 sat moved from payer to payee (%s)" % (now,))
    for p, who in ((hc, "host"), (pa, "payer"), (pb, "payee")):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % who)

    # CN-18: the payee restarts with its factory failing the gate, holding 4,200
    def gate_failed_start(name):
        p = member_proc(name, "payee", ("--test-gate-failed",))
        hit = p.wait_for(r"node-log chan-gate-failed channel=%s .*what=frozen leave=held_path" % cb, timeout=20)
        check(hit is not None, "CN-18 %s: the payee's channel freezes and gate_failed is raised" % name)
        att = p.wait_for(r"view kind=7 id=att_gf_[0-9a-f]{16} ", timeout=10)
        check(att is not None, "CN-18 %s: the person's attention item gate_failed (att_gf_) is emitted" % name)
        return p

    pb.stop()
    pb = gate_failed_start("payee-gate-failed")
    time.sleep(1)
    ps = status(pb, cb)
    check(ps.get("frozen") == "1" and ps.get("gate") == "0" and ps.get("credit_gate") == "0",
          "CN-18: frozen, the gate closed (%s/%s/%s)" % (ps.get("frozen"), ps.get("gate"), ps.get("credit_gate")))
    check(int(ps.get("member_balance", -1)) == 4200 and int(status(hc, cb).get("member_balance", -1)) == 4200,
          "CN-18: the payee is still owed its 4,200 sat on both ends (%s)" % ps.get("member_balance"))
    check(pb.count(r"node-log chan-gate-failed channel=%s " % cb) == 1, "CN-18: gate_failed raised once this run")
    _, r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
    check(r is not None and r[0] == 409 and why == "not_live",
          "CN-18: payments stopped: the payee's invoice is refused, 409 not_live (%s, %s)" % (r, why))
    # and as a payer (revcna L-5): the payer's invoice paid from the frozen channel is refused before anything leaves
    im, r, why = call(pa, C.PAY_INVOICE, (12, u64(400)), (14, u64(3600)))
    dec = pa.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    check(r is not None and r[0] == 201 and dec is not None, "CN-18: the payer issues an invoice of 400 (%s)" % (r,))
    if dec:
        _, r, why = call(pb, C.PAY_SEND, (12, bytes.fromhex(dec.group(1))), (14, u64(10000)), (16, u64(400)),
                         (18, u64(410)))
        check(r is not None and r[0] == 409 and why == "not_live",
              "CN-18: the frozen payee cannot pay either, 409 not_live (%s, %s)" % (r, why))
    time.sleep(1)
    check(balances(hc) == now, "CN-18: nothing moved on either channel (%s)" % (now,))
    # derived again at every start: under the failed gate it freezes again; once the gate passes, it does not
    pb.stop()
    pb = gate_failed_start("payee-gate-failed-2")
    time.sleep(1)
    check(int(status(pb, cb).get("member_balance", -1)) == 4200, "CN-18: after a second start, still owed 4,200")
    pb.stop()
    pb = member_proc("payee-gate-passes", "payee")
    time.sleep(1)
    ps = status(pb, cb)
    check(ps.get("frozen") == "0" and int(ps.get("member_balance", -1)) == 4200,
          "CN-18: a start whose gate passes is not frozen (no saved flag), balance 4,200 (%s)" % ps.get("frozen"))
    check(pb.count(r"node-log chan-gate-failed") == 0 and pb.count(r"view kind=7 id=att_gf_") == 0,
          "CN-18: no gate_failed when the gate passes")
    for p, who in ((hc, "host"), (pa, "payer"), (pb, "payee")):
        check(p.count(r"node-error") == 0, "%s: no node-error line after CN-18's starts" % who)

    # CN-18 mid-session (revcnb M-3): the payee, not frozen, issues an invoice; then its factory fails the gate
    # (CHP_CMD_GATE, as a builder change seen while running). The host's offer of the payment is the first credit
    # asked: the node's gate answers GATE_FAILED, the payee freezes (not a failed channel: the offer is not taken),
    # raises gate_failed once, and the 4,200 it holds stays on both ends. A tip then runs the leave alone by the
    # held path, which waits for an exit plan (no factory here has one).
    before = balances(hc)
    im, r, why = call(pb, C.PAY_INVOICE, (12, u64(300)), (14, u64(3600)))
    check(r is not None and r[0] == 201, "CN-18 mid-session: the payee issues an invoice while the gate passes (%s)" % (r,))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    gm, r, why = call(pb, C.CH_GATE, (12, bytes([1])))
    check(r is not None and r[0] == 200, "CN-18 mid-session: the payee's factory now fails the gate (%s)" % (r,))
    ps = status(pb, cb)
    check(ps.get("frozen") == "0" and ps.get("credit_gate") == "0",
          "CN-18 mid-session: not frozen before any credit is asked, the gate's answer now closed (%s/%s)"
          % (ps.get("frozen"), ps.get("credit_gate")))
    if dec:
        _, r, why = call(pa, C.PAY_SEND, (12, bytes.fromhex(dec.group(1))), (14, u64(10000)), (16, u64(300)),
                         (18, u64(310)))
        check(r is not None and r[0] == 202, "CN-18 mid-session: the payer sends it (%s, %s)" % (r, why))
    hit = pb.wait_for(r"node-log chan-gate-failed channel=%s .*what=frozen leave=held_path" % cb, start=gm, timeout=20)
    check(hit is not None, "CN-18 mid-session: the host's offer freezes the payee's channel, gate_failed raised")
    check(pb.wait_for(r"view kind=7 id=att_gf_[0-9a-f]{16} ", start=gm, timeout=10) is not None,
          "CN-18 mid-session: the attention item gate_failed is emitted")
    time.sleep(1)
    ps = status(pb, cb)
    check(ps.get("frozen") == "1" and ps.get("failed") == "0" and ps.get("gate") == "0",
          "CN-18 mid-session: frozen, not failed, payments stopped (%s/%s/%s)"
          % (ps.get("frozen"), ps.get("failed"), ps.get("gate")))
    check(int(ps.get("member_balance", -1)) == 4200 and int(status(hc, cb).get("member_balance", -1)) == 4200,
          "CN-18 mid-session: the payee still holds 4,200 on both ends, the 300 never credited (%s)"
          % ps.get("member_balance"))
    check(int(status(pa, ca).get("member_balance", -1)) <= before[0],
          "CN-18 mid-session: nothing came back to the payer from the frozen payee")
    _, r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
    check(r is not None and r[0] == 409 and why == "not_live",
          "CN-18 mid-session: a new invoice refused, 409 not_live (%s, %s)" % (r, why))
    tm = pb.mark()
    pb.send("tip 500")
    check(pb.wait_for(r"node-log no-exit-plan: gate failed, leave alone waits for a plan scope=31313131 ", start=tm,
                      timeout=10) is not None,
          "CN-18 mid-session: the leave alone by the held path is queued for the factory (it waits for a plan)")
    check(pb.count(r"node-log chan-gate-failed channel=%s " % cb) == 1, "CN-18 mid-session: gate_failed raised once")
    for p, who in ((hc, "host"), (pa, "payer"), (pb, "payee")):
        check(p.count(r"node-error") == 0, "%s: no node-error line after CN-18 mid-session" % who)


if __name__ == "__main__":
    sys.exit(main())
