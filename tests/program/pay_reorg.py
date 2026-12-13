#!/usr/bin/env python3
"""spec/exit.md C-9 (register row 232), end to end through three programs: a
payer member, the host and a payee member, every channel taken as a design-2
factory's past the gate (--test-pay-live, test builds only; pay_live.py's
setup), both members' channels in one factory (scope 0x31..).

The members' funding engines follow that factory from an ack the test gives
(GZ_TE_CMD_FUND_ACKED, test builds only) and judge it Live from the chain
reports the test gives on standard input (tip, chain-tx, chain-unconf,
chain-spend): the live-funding guard then holds it.

  1. Live: a payment of 1,000 sat moves both channels.
  2. The funding reorganised out (TX_UNCONFIRMED at both members): each logs
     funding-reorganised payments=stopped; the payee's invoice and the payer's
     payment are refused not_live; no balance moves on any of the four ends.
  3. The payer restarts in the middle: it is still stopped (from its journal
     alone, its chain view silent), its payment refused, its balance as before.
  4. Buried again: funding-buried-again payments=resumed at both; a payment of
     2,500 sat moves both channels. Then the payee alone sees it reorganised:
     the payer (still Live) pays an invoice of 700 sat issued before; the
     payee's credit gate refuses it (its channel fails closed), nothing is
     credited to the payee, the 700 sat stay in flight; the payee is buried
     again.
  4a. (after 4's payment, before the payee alone reorganises) The payee
     restarts while Live: its invoice is refused not_live until the chain
     answers for the funding, then issued.
  5. Out again and its input spent by another transaction buried at B:
     void_funding funding_double_spent with what each member holds in the
     factory (the payer 296,500: its balance and its 700 sat in flight; the
     payee 3,500), fund-report kind 8; every
     payment refused from then on, nothing moves; a restart keeps it so.

Usage: pay_reorg.py <gazpacho-test> <workdir>"""
import hashlib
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
SCOPE = bytes([0x31]) * 32
TE_FUND_ACKED = 0x7e8b  # GZ_TE_CMD_FUND_ACKED (core/node/include/gazpacho/test_engine.h)
B = 3                   # the signet burial (gz_exit_signet().B)
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731
u32 = lambda v: struct.pack(">I", v)  # noqa: E731


def funding_tx():
    """A funding transaction without witnesses: one input (0x4c.. : 1), output 0
    200,000 sat to a P2TR script. Its txid as the chain hashes it (raw order)."""
    script = b"\x51\x20" + bytes([0x7d]) * 32
    tx = struct.pack("<I", 2) + b"\x01" + bytes([0x4c]) * 32 + struct.pack("<I", 1) + b"\x00" + \
        struct.pack("<I", 0xfffffffd) + b"\x01" + struct.pack("<Q", 200000) + bytes([len(script)]) + script + \
        struct.pack("<I", 0)
    txid = hashlib.sha256(hashlib.sha256(tx).digest()).digest()
    return tx, txid, script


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
    return check.result("pay_reorg", logs)


def run(exe, work, logs, procs):
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                       "--name", "hostpay", "--no-chain", "--no-interface", "--test-commands", "--test-pay-live"],
              logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_proc(name, folder):
        p = Proc(name, [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder,
                        "--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--reconnect-ms", "100",
                        "--connect", "%s@127.0.0.1:%s" % (hkey, port)], logs, stdin=True)
        procs.append(p)
        check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

    pa, pb = member_proc("payer", "payer"), member_proc("payee", "payee")

    def keys(p, role, index, c):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, SCOPE), (14, index), (16, c)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    def open_channel(mp, name, c, fund):
        index, cc = u32(3), u32(c)
        hk, mk = keys(hc, "host", index, cc), keys(mp, "member", index, cc)
        mkey = mp.wait_for(r"member key=([0-9a-f]{66})").group(1)
        mm = mp.mark()
        mp.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)), (14, u32(0))))
        check(mp.wait_for(r"command-result .*status=200", start=mm, timeout=10) is not None,
              "%s saves conditions with a fee cap" % name)
        extra = [(30, u64(fund))] if fund else []
        mm, hm = mp.mark(), hc.mark()
        mp.send(cmd(C.CH_OPEN, (12, bytes.fromhex(hkey)), (14, SCOPE), (16, index), (18, cc),
                    (20, bytes.fromhex(hk["factory"])), (22, bp(hk)), *extra))
        mo = mp.wait_for(r"node-log chan-opened channel=(\w+) role=member", start=mm)
        hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, SCOPE), (16, index), (18, cc),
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

    ca = open_channel(pa, "payer", 7, FUND)
    cb = open_channel(pb, "payee", 8, 0)
    if not (ca and cb):
        return
    procs_now = {"pa": pa, "pb": pb}

    def status(p, chan):
        mark = p.mark()
        p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        m = p.wait_for(r"node-log (chan-status .*)", start=mark)
        r = C.wait_results(p, mark, 1)
        check(len(r) == 1 and r[0][0] == 200, "the channel status call is answered 200 (%s)" % (r,))
        return C.fields(m.group(1)) if m else {}

    def balances():
        pa, pb = procs_now["pa"], procs_now["pb"]
        return (int(status(pa, ca).get("member_balance", -1)), int(status(hc, ca).get("member_balance", -1)),
                int(status(pb, cb).get("member_balance", -1)), int(status(hc, cb).get("member_balance", -1)))

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        why = p.wait_for(r"node-log pay-refused reason=(\w+)", start=mark, timeout=1)
        return (r[0] if r else None), (why.group(1) if why else None)

    def pay(n, amount, before):
        pa, pb = procs_now["pa"], procs_now["pb"]
        im = pb.mark()
        r, why = call(pb, C.PAY_INVOICE, (12, u64(amount)), (14, u64(3600)))
        check(r is not None and r[0] == 201, "%d: the payee issues an invoice of %d sat (%s, %s)" % (n, amount, r, why))
        dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        if not dec:
            check(False, "%d: the invoice's decoded form" % n)
            return before
        inv = bytes.fromhex(dec.group(1))
        r, why = call(pa, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)), (18, u64(amount + 10)))
        check(r is not None and r[0] == 202, "%d: the payer sends it (%s, %s)" % (n, r, why))
        want = (before[0] - amount, before[1] - amount, before[2] + amount, before[3] + amount)
        end, got = time.time() + 30, None
        while time.time() < end:
            got = balances()
            if got == want:
                break
            time.sleep(0.3)
        check(got == want, "%d: paid %d: both channels moved, both ends agree (%s, want %s)" % (n, amount, got, want))
        return got if got is not None else before

    def refused(n, before, inv_hex):
        """Both calls refused not_live, and nothing moves on any end."""
        pa, pb = procs_now["pa"], procs_now["pb"]
        r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
        check(r is not None and r[0] == 409 and why == "not_live",
              "%s: the payee's invoice is refused not_live (%s, %s)" % (n, r, why))
        r, why = call(pa, C.PAY_SEND, (12, inv_hex), (14, u64(10000)), (16, u64(500)), (18, u64(510)))
        check(r is not None and r[0] == 409 and why == "not_live",
              "%s: the payer's payment is refused not_live (%s, %s)" % (n, r, why))
        time.sleep(1)
        got = balances()
        check(got == before, "%s: no balance moved on any end (%s)" % (n, got))

    tx, txid, script = funding_tx()

    def chain(lines, who=("pa", "pb")):
        for w in who:
            for line in lines:
                procs_now[w].send(line)

    # 0. the members follow the factory and judge it Live from the chain (B confirmations, in time)
    chain(["tip 1000"])
    time.sleep(0.5)
    for w in ("pa", "pb"):
        p = procs_now[w]
        mark = p.mark()
        p.send(cmd(TE_FUND_ACKED, (12, SCOPE), (14, tx), (16, u32(0)), (18, u64(200000)), (20, script)))
        r = C.wait_results(p, mark, 1)
        check(len(r) == 1 and r[0][0] == 200, "%s: its funding engine follows the factory (%s)" % (w, r))
    marks = {w: procs_now[w].mark() for w in ("pa", "pb")}
    chain(["chain-tx %s %d 1001" % (txid.hex(), B), "tip 1003"])
    for w in ("pa", "pb"):
        check(procs_now[w].wait_for(r"node-log fund-report scope=31313131 kind=1\b", start=marks[w], timeout=10)
              is not None, "%s: the factory is Live" % w)

    start = balances()
    check(start == (FUND, FUND, 0, 0), "the payer holds %d sat, the payee none, both ends agree (%s)" % (FUND, start))
    now = pay(1, 1000, start)
    # a decoded invoice to retry with while stopped
    im = pb.mark()
    r, _ = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    inv = bytes.fromhex(dec.group(1)) if dec else b""

    # 2. reorganised out
    marks = {w: procs_now[w].mark() for w in ("pa", "pb")}
    chain(["chain-unconf %s" % txid.hex()])
    for w in ("pa", "pb"):
        check(procs_now[w].wait_for(r"node-log funding-reorganised payments=stopped scope=31313131", start=marks[w],
                                    timeout=10) is not None, "%s: payments stopped at the reorganisation" % w)
    refused("2", now, inv)

    # 3. the payer restarts mid-reorganisation: still stopped from its journal
    pa.stop()
    pa = member_proc("payer-restarted", "payer")
    procs_now["pa"] = pa
    time.sleep(1)
    chain(["tip 1004"], who=("pa",))
    time.sleep(0.5)
    r, why = call(pa, C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(500)), (18, u64(510)))
    check(r is not None and r[0] == 409 and why == "not_live",
          "3: after its restart the payer's payment is still refused not_live (%s, %s)" % (r, why))
    check(balances() == now, "3: after the restart nothing moved (%s)" % (now,))

    # 4. buried again
    marks = {w: procs_now[w].mark() for w in ("pa", "pb")}
    chain(["chain-tx %s %d 1008" % (txid.hex(), B), "tip 1010"])
    for w in ("pa", "pb"):
        check(procs_now[w].wait_for(r"node-log funding-buried-again payments=resumed scope=31313131", start=marks[w],
                                    timeout=10) is not None, "%s: payments resume once buried again" % w)
    now = pay(4, 2500, now)
    check(now == (FUND - 3500, FUND - 3500, 3500, 3500), "4: in all 3,500 sat moved (%s)" % (now,))

    # 4a. the payee restarts while Live: its guard has not heard from the chain yet, so its own payment calls wait
    # for that first answer (revcrb L-1; D-c9reorg-11): an invoice refused not_live, a tip alone answers nothing;
    # the funding's confirmations then let it through
    pb = procs_now["pb"]
    pb.stop()
    pb = member_proc("payee-restarted-live", "payee")
    procs_now["pb"] = pb
    time.sleep(1)
    chain(["tip 1010"], who=("pb",))
    time.sleep(0.5)
    r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
    check(r is not None and r[0] == 409 and why == "not_live",
          "4a: after its restart while Live, the payee's invoice waits for the chain: not_live (%s, %s)" % (r, why))
    chain(["chain-tx %s %d 1008" % (txid.hex(), B)], who=("pb",))
    end, r, why = time.time() + 10, None, None
    while time.time() < end:
        r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
        if r is not None and r[0] == 201:
            break
        time.sleep(0.3)
    check(r is not None and r[0] == 201, "4a: the funding confirmed, the payee's invoice is issued (%s, %s)" % (r, why))
    check(balances() == now, "4a: nothing moved across the restart (%s)" % (now,))

    # 4b. only the payee's view reorganised: the payer (still Live) pays an invoice issued before; the payee's
    # credit gate refuses the incoming payment (RULE-NODE:GUARD_STOPS_CREDIT), nothing moves on any end
    pb = procs_now["pb"]
    im = pb.mark()
    r, why = call(pb, C.PAY_INVOICE, (12, u64(700)), (14, u64(3600)))
    check(r is not None and r[0] == 201, "4b: the payee issues an invoice of 700 sat while Live (%s, %s)" % (r, why))
    dec = pb.wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
    inv700 = bytes.fromhex(dec.group(1)) if dec else b""
    mark = pb.mark()
    chain(["chain-unconf %s" % txid.hex()], who=("pb",))
    check(pb.wait_for(r"node-log funding-reorganised payments=stopped scope=31313131", start=mark, timeout=10)
          is not None, "4b: the payee alone stopped")
    r, why = call(pa, C.PAY_SEND, (12, inv700), (14, u64(10000)), (16, u64(700)), (18, u64(710)))
    check(r is not None and r[0] != 409, "4b: the payer, still Live, sends it (%s, %s)" % (r, why))
    # the payee refuses the credit, which fails its channel (the channel engine's fail-closed answer to a
    # refused update; D-c9reorg-5); the payee and the host's end of its channel credited nothing; the payer's
    # 700 sat are in flight (offered, never delivered), both ends of its channel agreeing
    want = (now[0] - 700, now[1] - 700, now[2], now[3])
    end, got = time.time() + 15, None
    while time.time() < end:
        got = balances()
        if got == want:
            break
        time.sleep(0.5)
    check(got == want, "4b: the payee credited nothing, the payer's 700 sat in flight (%s, want %s)" % (got, want))
    time.sleep(1)
    check(balances() == want, "4b: and it stays so")
    check(status(pb, cb).get("failed") == "1", "4b: the payee's channel failed closed at the refused credit")
    check(status(hc, cb).get("member_balance") == str(now[2]), "4b: the host's end of the payee's channel unchanged")
    now = want
    mark = pb.mark()
    chain(["chain-tx %s %d 1008" % (txid.hex(), B), "tip 1011"], who=("pb",))
    check(pb.wait_for(r"node-log funding-buried-again payments=resumed scope=31313131", start=mark, timeout=10)
          is not None, "4b: the payee buried again")

    # 5. out again, its input double-spent and buried: void, with what each member held
    marks = {w: procs_now[w].mark() for w in ("pa", "pb")}
    chain(["chain-unconf %s" % txid.hex(), "chain-spend %s 1 %s %d" % ((bytes([0x4c]) * 32).hex(), "db" * 32, B)])
    held = {"pa": FUND - 3500, "pb": 3500}   # the payer's: its balance and its 700 sat in flight
    for w in ("pa", "pb"):
        m = procs_now[w].wait_for(r"node-log void_funding funding_double_spent scope=31313131 lost=(\d+)",
                                  start=marks[w], timeout=10)
        check(m is not None and int(m.group(1)) == held[w],
              "%s: void_funding, funding_double_spent, the amount lost %d (%s)" % (w, held[w], m and m.group(1)))
        check(procs_now[w].count(r"node-log fund-report scope=31313131 kind=8\b", marks[w]) == 1,
              "%s: the factory reported void once" % w)
    refused("5", now, inv)
    pb.stop()
    pb = member_proc("payee-restarted", "payee")
    procs_now["pb"] = pb
    time.sleep(1)
    r, why = call(pb, C.PAY_INVOICE, (12, u64(500)), (14, u64(3600)))
    check(r is not None and r[0] == 409 and why == "not_live",
          "5: after its restart the payee's invoice is still refused not_live (%s, %s)" % (r, why))
    check(balances() == now, "5: after the restart nothing moved (%s)" % (now,))
    for p, who in ((hc, "host"), (procs_now["pa"], "payer"), (procs_now["pb"], "payee")):
        check(p.count(r"node-error") == 0, "%s: no node-error line" % who)


if __name__ == "__main__":
    sys.exit(main())
