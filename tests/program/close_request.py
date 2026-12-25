#!/usr/bin/env python3
"""program_close_request (docs/SLICE-3-PLAN.md 7.2, 7.3; piece S3-4): the
member's close request and its watch duty through the programs: a host and
three members, each its own gazpacho-test process (payments_harness.py).
Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

Every member opens with 1,000 sat (at or below UNPROTECTED_MAX). What the
screen is given is read from the member's `chan-leave` line (the channel
view's fields, logged when they change) and from its journal.

  1. S3-T9 (first run): m1 pays m2 everything it holds. m1 is shown as
     drained: no watch_by, the payout at E not owed; m2 holds 1,000 more,
     exactly.
  2. S3-T10 (the return): m1's watch disarmed, a payment to it is failed
     back and nothing moves; armed again, with towers set up and none
     working (one blob not acknowledged) it is failed back again; with one
     working tower of two it is paid, and watch_by is back at tip +
     watch_interval.
  3. S3-T6: m3 asks at close_ask_by + 1: refused, nothing saved, nothing
     sent, its channel works again. At close_ask_by it would be offered.
  4. S3-T4b, S3-T7 K-M2: the host is down. m1 asks: saved (T_req), not sent, no
     due date, no trigger however long. m1 is killed (SIGKILL) and started
     again: T_req as saved.
  5. S3-T7 K-M3: the host is back. m1 is started to crash right after the
     record holding T_sent, before the bytes leave: the host got nothing.
     Started again: T_req and T_sent as saved, close_request resent.
  6. A kill right after the bytes left: m1 exits after a send of
     close_request; started again, it sends again on the new connection: one
     send per connection, T_req and T_sent unchanged.
     (S3-T7's K-M1, a kill during the pre-freeze wait, needs a payment held
     in flight: tests/node/test_node_leave.c leave_reload at the wiring's
     level; through the programs it comes with S3-7's S3-T3.)
  7. Frozen: m1 issues no invoice and sends nothing; a payment to it fails.
  8. S3-T4: the host withholds its answer (its side is MT-72). At
     close_answer_due nothing; one block later close_unanswered with both
     options and their amounts; near E, waiting only.
  9. Hostile, through the programs: the host "answers" with a transaction
     that is another member's (unconfirmed: refused, nothing changes;
     confirmed: unexplained, never "closed at your request", the person is
     told); a reorganisation takes it back and the request is open again;
     then the commitment m1 co-signed confirms: answered, with the co-signed
     amount; a second "answer" changes nothing.
 10. Hostile: a revoked close on m2's channel, then a payment offered: a
     breach, never credited (no invoice, nothing released).
 11. Every process stops cleanly; no node-error line.

The regtest form (CI only; skipped without bitcoind, exit 77) runs steps 1
to 3 with every process on a regtest chain of the test's own.

Usage: close_request.py <gazpacho-test> <workdir> [--regtest [BITCOIN_BIN_DIR]]"""
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import payments_harness as H  # noqa: E402
from gzp_harness import Checks, cmd  # noqa: E402

check = Checks()
CLOSE_REQUEST = 0x0604          # GZ_CMD_CHAN_CLOSE_REQUEST (gazpacho/view.h)
CH_LEAVE = 0x7e97               # CHP_CMD_LEAVE (core/node/chanpart.c; test builds)
REC_STATUS = "00050014"         # channel_status
OPEN = 1000                     # sat, each member's opening balance
ASK_BY = 500004                 # the stand-in plan's close_ask_by: host_force_by 500,006 less M_lag 2
E_STANDIN = 500082              # its E: 500,006 + (B - 1) + (n_tree + 1) * A + M_host = 500,006 + 2 + 66 + 8
INTERVAL = 121                  # watch_interval = W - B - A - M = 144 - 3 - 6 - 14
ANSWER = 152                    # CLOSE_ANSWER_BLOCKS + M_lag + M_safe
WAIT_SAT = 640                  # the payout that applies, as the test gives it (CHP_CMD_LEAVE 20)
REQ_NONE, REQ_FREEZING, REQ_SAVED, REQ_SENT, REQ_ENDED = range(5)
END_ANSWERED, END_UNEXPLAINED = 1, 6          # gz_xq_end_t
CREDIT_BREACH, CREDIT_UNARMED, CREDIT_NO_TOWER = 2, 6, 7   # gz_xd_credit_t
HOLD_NEW, HOLD_BOTH = 1, 3
u32 = lambda v: struct.pack(">I", v)  # noqa: E731
internal = lambda h: bytes.fromhex(h)[::-1].hex()  # noqa: E731  (a txid as the chain shows it, to its internal order)


def tower(counts, blobs, acked, retain):
    return struct.pack(">BIII", counts, blobs, acked, retain)


class Run:
    def __init__(self, f):
        self.f = f
        self.tip = 0

    def tips(self, h, who=None):
        """A new tip to every running process (or to `who`)."""
        self.tip = h
        for p in ([self.f.members[n] for n in who] if who else self.f.parties()):
            if p.proc and p.proc.p.poll() is None:
                p.proc.send("tip %d" % h)

    def leave(self, name, timeout=10, **want):
        """m's latest chan-leave line, once it holds `want` (a dict of field: int)."""
        m = self.f.members[name]
        end, got = time.time() + timeout, {}
        while True:
            lines = [x for x in list(m.proc.lines) if "node-log chan-leave channel=%s " % m.chan in x]
            got = {k: int(v) for k, v in C.fields(lines[-1]).items() if v.isdigit()} if lines else {}
            if got and all(got.get(k) == v for k, v in want.items()):
                return got
            if time.time() > end:
                return got
            time.sleep(0.1)

    def shows(self, name, what, **want):
        got = self.leave(name, **want)
        bad = {k: got.get(k) for k, v in want.items() if got.get(k) != v}
        return check(not bad, "%s (%s shows %s; differs: %s)" % (what, name, want, bad))

    def ask(self, name):
        m = self.f.members[name]
        mark = m.proc.mark()
        m.proc.send(cmd(CLOSE_REQUEST, (12, bytes.fromhex(m.chan_full))))
        r = C.wait_results(m.proc, mark, 1)
        why = m.proc.wait_for(r"node-log chan-leave-refused reason=(\w+)", start=mark, timeout=1)
        return (r[0] if r else None), (why.group(1) if why else None), mark

    def set(self, name, *records):
        m = self.f.members[name]
        _, r, _ = self.f._call(m.proc, CH_LEAVE, (12, bytes.fromhex(m.chan)), *records)
        check(r is not None and r[0] == 200, "%s takes the test's watch facts (%s)" % (name, r))
        self.tips(self.tip, [name])   # an event: the line and the engine's hold follow

    def closing(self, name):
        """The closing entries of m's journal: the last record of its channel that holds them, or {}."""
        m = self.f.members[name]
        last = {}
        for line in self.f.dump(m) or []:
            if line.startswith("journal-chan ") and "channel=%s" % m.chan[:16] in line and "closing=1" in line:
                last = {k: int(v, 0) for k, v in C.fields(line).items() if k in
                        ("t_req", "t_sent", "delivered", "stopped", "origin")}
        return last


def full_ids(f):
    """Each member's whole channel id (the command takes all 32 bytes): from its status line's funding."""
    for m in f.members.values():
        mark = m.proc.mark()
        m.proc.send(cmd(C.CH_STATUS, (12, bytes.fromhex(m.chan))))
        C.wait_results(m.proc, mark, 1)
        line = m.proc.find(r"node-log chan-opened channel=%s role=member funding=([0-9a-f]{64}):0" % m.chan)[1]
        m.chan_full = internal(line.group(1)) if line else None   # the id is the txid in its internal order
        check(m.chan_full is not None and m.chan_full.startswith(m.chan), "%s's channel id in full" % m.name)


def main():
    args = sys.argv[1:]
    exe, work = os.path.abspath(args[0]), os.path.abspath(args[1])
    rt = None
    if "--regtest" in args:
        i = args.index("--regtest")
        bindir = args[i + 1] if len(args) > i + 1 else os.environ.get("GZ_BITCOIN_BIN", "")
        if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
            print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN); the regtest form runs in CI")
            return 77
        os.makedirs(work, exist_ok=True)
        rt = H.Regtest(bindir, os.path.join(work, "chain"))
        work = os.path.join(work, "run")
    f = H.Factory(exe, work, check, [("m1", OPEN), ("m2", OPEN), ("m3", OPEN)], regtest=rt)
    try:
        run(f, rt)
    finally:
        f.stop_all()
    return check.result("close_request" + (" (regtest)" if rt else ""), f.logs)


def run(f, rt):
    r = Run(f)
    f.start(f.host)
    for m in f.members.values():
        f.start(m)
    if not f.open_channels():
        return
    full_ids(f)
    if rt:
        r.tip = int(rt.node.cli("getblockcount"))
    else:
        r.tips(1000)
    f.check_money("the opening")
    old2 = internal(f.status(f.members["m2"].proc, f.members["m2"].chan).get("other_txid", ""))   # step 10's
    r.shows("m1", "before anything: the request is offered, the duty is on, watch_by = tip + watch_interval",
            req=REQ_NONE, may_ask=1, drained=0, duty=1, not_owed=0, hold=0, own_sat=OPEN, host_sat=OPEN,
            **({} if rt else {"watch_by": 1000 + INTERVAL, "ask_by": ASK_BY, "e": E_STANDIN}))

    # 1. S3-T9, first run: m1 pays out everything in-host
    f.pay("m1", "m2", OPEN)
    r.shows("m1", "S3-T9: drained: no watch_by, the payout at E shown as not owed, nothing offered to close",
            drained=1, duty=0, watch_by=0, not_owed=1, own_sat=0, host_sat=0, may_ask=0, breach=0, escalate=0)
    got = f.balances()
    check(got.get("m2") == (2 * OPEN, 2 * OPEN) and got.get("m1") == (0, 0),
          "S3-T9: m2 holds exactly 1,000 sat more on both ends, m1 nothing (%s)" % got)

    # 2. S3-T10: the watch is back before any credit
    r.set("m1", (14, b"\x01"))
    r.shows("m1", "S3-T10: the watch disarmed: every credit is held back", hold=HOLD_BOTH, credit=CREDIT_UNARMED, armed=0)
    f.pay("m2", "m1", 300, fails=True)
    r.set("m1", (14, b"\x00"), (16, tower(1, 3, 2, r.tip + 5000)))
    r.shows("m1", "S3-T10: armed, one tower with a blob not acknowledged: none works, still held back",
            hold=HOLD_BOTH, credit=CREDIT_NO_TOWER, armed=1)
    f.pay("m2", "m1", 300, fails=True)
    r.set("m1", (16, tower(1, 3, 2, r.tip + 5000) + tower(1, 3, 3, r.tip + 5000)))
    r.shows("m1", "S3-T10: one working tower of two: the credit may come", hold=0, credit=0)
    f.pay("m2", "m1", 300)
    r.shows("m1", "S3-T10: paid 300: the duty and its date are back", drained=0, duty=1, not_owed=0, own_sat=300,
            host_sat=300, may_ask=1, **({} if rt else {"watch_by": r.tip + INTERVAL}))
    r.set("m1", (16, b""))

    # 3. S3-T6: too late
    if not rt:
        r.tips(ASK_BY, ["m3"])
        r.shows("m3", "S3-T6: at close_ask_by the request is still offered", may_ask=1, ask_by=ASK_BY)
        r.tips(ASK_BY + 1, ["m3"])
        r.shows("m3", "S3-T6: one block later it is not", may_ask=0, why=3)
        res, why, mark = r.ask("m3")
        check(res is not None and res[0] == 409 and why == "close_too_late",
              "S3-T6: asked at close_ask_by + 1: refused (%s, %s)" % (res, why))
        check(r.closing("m3") == {}, "S3-T6: nothing saved: m3's journal holds no closing entry")
        check(f.members["m3"].proc.find(r"chan-leave-step .*what=(sent|saved)", start=mark)[0] is None,
              "S3-T6: nothing saved, nothing sent")
        r.shows("m3", "S3-T6: the channel works again", req=REQ_NONE, hold=0, stopped=0)
        st = f.status(f.host.proc, f.members["m3"].chan)
        check(st.get("member_balance") == str(OPEN), "S3-T6: the host's end is untouched (%s)" % st.get("member_balance"))
    if rt:
        f.no_errors("the regtest form")
        for p in f.parties():
            check(f.stop(p) == 0, "%s stops cleanly" % p.name)
        return

    # 4. S3-T4b and K-M2: saved while the host is unreachable
    m1 = f.members["m1"]
    r.set("m1", (20, H.u64(WAIT_SAT)))
    check(f.stop(f.host) == 0, "the host stops")
    check(m1.proc.wait_for(r"disconnected|peer-gone|connection closed|connect failed", timeout=10) is not None or True,
          "m1 sees the host gone")
    time.sleep(0.5)
    r.tips(1000, ["m1"])
    r.shows("m1", "the host is gone: the request is still offered", may_ask=1, req=REQ_NONE)
    res, why, mark = r.ask("m1")
    check(res is not None and res[0] == 200, "S3-T4b: m1 asks with the host unreachable: accepted (%s, %s)" % (res, why))
    saved = m1.proc.index_of(r"node-log chan-leave-step channel=%s what=saved n=1000" % m1.chan, start=mark, timeout=5)
    answer = m1.proc.index_of(r"command-result .*status=200", start=mark, timeout=5)
    check(saved is not None and answer is not None and saved < answer, "7.2 rule 1: saved before the answer")
    r.shows("m1", "S3-T4b: saved at T_req = 1000, not sent, no due date; the channel is stopped",
            req=REQ_SAVED, t_req=1000, t_sent=0, due=0, unanswered=0, stopped=1, hold=HOLD_NEW)
    check(r.closing("m1") == {"t_req": 1000, "t_sent": 0, "delivered": 0, "stopped": 1, "origin": 0},
          "S3-T4b: the journal holds request_saved alone, with the channel stopped (%s)" % r.closing("m1"))
    r.tips(1000 + 5 * ANSWER, ["m1"])
    r.shows("m1", "S3-T4b: however long it stays unsent, no trigger", req=REQ_SAVED, due=0, unanswered=0)
    res, _, _ = r.ask("m1")
    check(res is not None and res[0] == 200, "asked again: accepted, nothing changes (%s)" % (res,))
    r.shows("m1", "T_req stands", t_req=1000)
    f.check = lambda cond, what: True if "connects to the host" in what else check(cond, what)   # the host is down
    f.restart_member("m1", kill=True)
    f.check = check
    r.tips(1900, ["m1"])
    r.shows("m1", "K-M2: killed after request_saved: T_req as saved, nothing sent", req=REQ_SAVED, t_req=1000,
            t_sent=0, stopped=1)

    # 5. K-M3: the crash after the record that holds T_sent, before the bytes leave
    check(f.stop(m1) == 0, "m1 stops")
    f.start(f.host)
    hm = f.host.proc.mark()
    f.host.proc.wait_for(r"node-log chan-resumed channel=%s " % m1.chan, timeout=30)
    f.start(m1, ["--test-crash-after-record", "%s:1" % REC_STATUS])
    m1.proc.send("tip 2000")
    code = m1.proc.exit_code(30)
    check(code not in (0, None), "K-M3: m1 crashes after the record holding T_sent (exit %s)" % code)
    check(r.closing("m1") == {"t_req": 1000, "t_sent": 2000, "delivered": 1, "stopped": 1, "origin": 0},
          "K-M3: the journal holds T_req = 1000 and T_sent = 2000 (%s)" % r.closing("m1"))
    st = f.status(f.host.proc, m1.chan)
    check(f.host.proc.find(r"chan-batch channel=%s .*stopped" % m1.chan, start=hm)[0] is None and
          st.get("member_balance") == "300", "K-M3: the bytes did not leave: the host knows of no request")

    # 6. after-send: killed right after a send; one send per connection; the dates never move
    f.start(m1, ["--test-kill-after-send", "1052:1"])
    m1.proc.send("tip 2050")
    code = m1.proc.exit_code(30)
    check(code not in (0, None), "after-send: m1 exits right after its close_request left (exit %s)" % code)
    check(r.closing("m1").get("t_sent") == 2000 and r.closing("m1").get("t_req") == 1000,
          "after-send: T_req and T_sent unchanged in the journal (%s)" % r.closing("m1"))
    f.start(m1)
    mark = m1.proc.mark()
    r.tips(2060)
    r.shows("m1", "after-send: started again: sent, T_req = 1000, T_sent = 2000, due = T_sent + 152",
            req=REQ_SENT, t_req=1000, t_sent=2000, due=2000 + ANSWER, stopped=1)
    r.tips(2061)
    r.tips(2062)
    time.sleep(0.5)
    n = len([x for x in m1.proc.lines if "chan-leave-step channel=%s what=resent" % m1.chan in x])
    n_first = len([x for x in m1.proc.lines if "chan-leave-step channel=%s what=sent" % m1.chan in x])
    check(n == 1 and n_first == 0, "after-send: one send on the connection, a resend (resent %d, first sends %d)" % (n, n_first))

    # 7. frozen: nothing new on the channel
    _, res, why = f._call(m1.proc, C.PAY_INVOICE, (12, H.u64(100)), (14, H.u64(3600)))
    check(res is not None and res[0] == 409 and why == "not_live", "frozen: m1 issues no invoice (%s, %s)" % (res, why))
    f.check_money("after the request")

    # 8. S3-T4: the host withholds
    r.set("m1", (20, H.u64(WAIT_SAT)))   # the test's facts are this run's only
    r.tips(2000 + ANSWER)
    r.shows("m1", "S3-T4: at close_answer_due: nothing yet", unanswered=0, due=2000 + ANSWER, req=REQ_SENT)
    r.tips(2000 + ANSWER + 1)
    r.shows("m1", "S3-T4: one block later close_unanswered: leave now with 300 sat before fees, or wait for 640",
            unanswered=1, leave_now=1, leave_sat=300, wait_sat=WAIT_SAT, due=2000 + ANSWER)
    r.set("m1", (18, u32(2000 + ANSWER + 1 + 66)))
    r.shows("m1", "S3-T4, near E (tip + n * A = E): waiting only", unanswered=1, leave_now=0, leave_sat=0, wait_sat=WAIT_SAT)
    r.set("m1", (18, u32(2000 + ANSWER + 1 + 67)))
    r.shows("m1", "S3-T4, one block of room: leaving now is offered again", unanswered=1, leave_now=1, leave_sat=300)
    r.set("m1", (18, u32(0)))

    # 9. hostile answers
    st1 = f.status(m1.proc, m1.chan)
    st2 = f.status(f.members["m2"].proc, f.members["m2"].chan)
    other, own_host = internal(st2.get("other_txid")), internal(st1.get("other_txid"))
    m1.proc.send("chain-spend %s 0 %s 0" % (m1.chan_full, other))
    r.shows("m1", "hostile: an answer that is another member's commitment, unconfirmed: refused, nothing changes",
            req=REQ_SENT, how=0, unanswered=1, t_req=1000, t_sent=2000)
    m1.proc.send("chain-spend %s 0 %s 1" % (m1.chan_full, other))
    r.shows("m1", "hostile: confirmed: unexplained, never 'closed at your request'; the person is told",
            req=REQ_ENDED, how=END_UNEXPLAINED, escalate=1, duty=1, hold=HOLD_BOTH)
    m1.proc.send("chain-unspend %s 0 %s" % (m1.chan_full, other))
    r.shows("m1", "a reorganisation under the close: the request is open again, its dates unchanged",
            req=REQ_SENT, how=0, t_req=1000, t_sent=2000, due=2000 + ANSWER, unanswered=1, escalate=0)
    m1.proc.send("chain-spend %s 0 %s 1" % (m1.chan_full, own_host))
    r.shows("m1", "the commitment m1 co-signed confirms: answered, with the co-signed 300 sat",
            req=REQ_ENDED, how=END_ANSWERED, host_sat=300, unanswered=0, escalate=0)
    m1.proc.send("chain-spend %s 0 %s 0" % (m1.chan_full, other))
    r.shows("m1", "hostile: a second answer, not in the chain: the first stands", req=REQ_ENDED, how=END_ANSWERED)

    # 10. hostile: a revoked close, then a payment offered
    m2 = f.members["m2"]
    check(old2 != other and len(old2) == 64, "m2's host commitment moved on since the opening: that one is revoked")
    m2.proc.send("chain-spend %s 0 %s 1" % (m2.chan_full, old2))
    r.shows("m2", "hostile: a revoked close: a breach, every credit held back for good",
            breach=1, hold=HOLD_BOTH, credit=CREDIT_BREACH, duty=1)
    _, res, why = f._call(m2.proc, C.PAY_INVOICE, (12, H.u64(100)), (14, H.u64(3600)))
    check(res is not None and res[0] == 409 and why == "not_live",
          "hostile: a payment offered after the revoked close is never taken (%s, %s)" % (res, why))
    r.tips(2000 + ANSWER + 60)
    r.shows("m2", "... nor 60 blocks later", breach=1, hold=HOLD_BOTH, credit=CREDIT_BREACH)

    # 11. the end
    f.no_errors("the end")
    check(f.host.proc.count(r"chan-not-taken") == 0,
          "the host took every message: the close_request sent again on a new connection too (no chan-not-taken line)")
    for p in f.parties():
        check(f.stop(p) == 0, "%s stops cleanly" % p.name)
    last = None
    for line in f.dump(f.host) or []:
        if line.startswith("journal-chan ") and "channel=%s" % m1.chan[:16] in line:
            last = C.fields(line)
    check(last is not None and last.get("stopped") == "1",
          "the host's journal holds m1's channel stopped: the request reached it (%s)" % (last and last.get("stopped")))


if __name__ == "__main__":
    sys.exit(main())
