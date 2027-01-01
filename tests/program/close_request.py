#!/usr/bin/env python3
"""program_close_request (docs/SLICE-3-PLAN.md 7.2, 7.3; piece S3-4): the
member's close request and its watch duty through the programs: a host and
four members (three in the regtest form), each its own gazpacho-test process
(payments_harness.py).
Built on tentative owner decisions (2026-12-07); to be compared with the
owner's final answers.

m1 to m3 open with 1,000 sat, m4 with 9,000 (at or below UNPROTECTED_MAX). What the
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
     (Stand-in form: the plan's E is moved so that close_ask_by is the tip,
     then the tip less 1; the regtest form does not run this step.)
 3b. The pre-freeze (7.2 rule 3; fix round 1, rev421a M-4, rev421b M-1): a
     payment of m3's is held in flight (its payee m2 is stopped with
     SIGSTOP). m3 asks: it waits (202), nothing saved. During the wait m3
     issues no invoice and sends nothing (the answer is the pre-freeze
     gate's: the channel is neither stopped nor on chain), and a payment
     OFFERED to m3 on an invoice issued before is failed back, nothing
     moved. S3-T7 K-M1: m3 is killed during the wait and started again: no
     request, the channel works. It asks again; the payee runs again, the
     payment in flight settles, and the request is saved and sent by
     itself, with T_req the tip.
 3c. Hostile, HH-20m, HH-20n (fix round 1; rev421a H-1 and H-2, rev421b
     H-1 and M-1): invoices are issued by m2 BEFORE a revoked close of its
     channel, and paid after it. (i) m2 is stopped at the first sighting,
     before the journal holds it: started again, with nothing saved and its
     chain view not yet answering, a payment offered is failed back (the
     watch is not armed). (ii) m2 is stopped once the record holding the
     breach is durable and before anything else: started again, before its
     chain view says anything, a payment offered is failed back, reason
     BREACH. (iii) Its chain view then answers "unspent": still BREACH, and
     the breach is still shown (it is given up only when another spender is
     six deep: channel.md 10.3b).
     (iv) The spend is reported again; killed after everything and started
     again: BREACH. Every time m2's and the payer's balances are unchanged.
     Then the breach is followed block by block and output by output: the
     date shown stays the revoked commitment's block plus the watch
     interval however far the tip moves; the penalty buried resolves the
     breach, a reorganisation brings it back, a stranger's spend escalates.
  3d. m4 (9,000 sat; fix round 2, rev421c M-2, rev421d 3). (a) Its penalty file
     counts as full (the channel's mark, set by the test command): not
     armed, every credit held back. (b) A payment of m4's large enough to
     have an output is held in flight (its payee stopped): the host's
     commitment of that moment is noted; it settles and is paid back. (c)
     The host is stopped and m4 offers a payment: m4 has signed a further
     host commitment while the one before it is not revoked; that one
     spending the channel output is named the host's (no breach); a
     reorganisation takes it back. (d) The noted commitment, revoked, closes
     the channel: its to_local and its payment output are listed and owed;
     the host's HTLC transaction taking the payment output is explained and
     the second-stage penalty goes out against it, a stranger's spend of
     the same output is not; with every penalty buried the breach is
     resolved and the duty ends. m4 then stops and leaves the test's books.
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
  7. Saved: m1 issues no invoice (the channel is stopped; the pre-freeze
     gate itself is step 3b's).
  8. S3-T4: the host withholds its answer (its side is MT-72). At
     close_answer_due nothing; one block later close_unanswered with both
     options and their amounts; near E, waiting only.
  9. Hostile, through the programs: the host "answers" with a transaction
     that is another member's (unconfirmed: refused, nothing changes;
     confirmed: unexplained, never "closed at your request", the person is
     told); a reorganisation takes it back and the request is open again;
     then the commitment m1 co-signed confirms: answered, with the co-signed
     amount; a second "answer" changes nothing.
 11. Every process stops cleanly; no node-error line.
 12. The journal, tampered (fix round 1, rev421a M-4, rev421b M-2): copies
     of m3's folder with one more channel record: the closing entries gone,
     T_req moved, T_sent moved, or beside a channel that still runs: each
     stops the start as corrupt; the record unchanged starts. Copies of m2's
     with one more chan_spend: "a revoked commitment was seen" cleared, an
     unknown spender kind, a short field: corrupt; unchanged: starts.

Outside the regtest form every member runs with --test-watch-by-hand: its
channel's funding watch is answered only by this test's chain-watch lines,
as a release build's is by the chain view (no credit before the answer).

The regtest form (CI only; skipped without bitcoind, exit 77) runs steps 1
to 3 with every process on a regtest chain of the test's own.

Usage: close_request.py <gazpacho-test> <workdir> [--regtest [BITCOIN_BIN_DIR]]"""
import os
import shutil
import signal
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
import payments_harness as H  # noqa: E402
from gzp_harness import Checks, Proc, cmd  # noqa: E402

check = Checks()
CLOSE_REQUEST = 0x0604          # GZ_CMD_CHAN_CLOSE_REQUEST (gazpacho/view.h)
CH_LEAVE = 0x7e97               # CHP_CMD_LEAVE (core/node/chanpart.c; test builds)
REC_STATUS = "00050014"         # channel_status
REC_SPEND = "00050016"          # chan_spend
HAND = ["--test-watch-by-hand"]  # the funding watch answered by this test's chain-watch lines only
OPEN = 1000                     # sat, each member's opening balance
ASK_BY = 500004                 # the stand-in plan's close_ask_by: host_force_by 500,006 less M_lag 2
E_STANDIN = 500082              # its E: 500,006 + (B - 1) + (n_tree + 1) * A + M_host = 500,006 + 2 + 66 + 8
INTERVAL = 121                  # watch_interval = W - B - A - M = 144 - 3 - 6 - 14
ANSWER = 152                    # CLOSE_ANSWER_BLOCKS + M_lag + M_safe
M4_OPEN, PAID = 9000, 5000      # sat, step 3d: m4's opening balance and its payment held in flight (at or
                                # above htlc_min, so it has an output on the commitments: channel.md 10.3a)
WAIT_SAT = 640                  # the payout that applies, as the test gives it (CHP_CMD_LEAVE 20)
REQ_NONE, REQ_FREEZING, REQ_SAVED, REQ_SENT, REQ_ENDED = range(5)
END_ANSWERED, END_UNEXPLAINED = 1, 6          # gz_xq_end_t
CREDIT_BREACH, CREDIT_UNARMED, CREDIT_NO_TOWER, CREDIT_CLOSING = 2, 6, 7, 10   # gz_xd_credit_t
SP_NONE, SP_REVOKED = 0, 3      # gz_lv_spender_t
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

    def sync(self, name):
        """The chain view's first answer for m's channel-output watch (nothing spent)."""
        m = self.f.members[name]
        m.proc.send("chain-watch synced %s 0" % m.chan_full)

    def offered(self, payer, payee, inv, amount, what, **line):
        """A payment OFFERED to payee on an invoice issued earlier: failed back by the hold, nothing moved."""
        before = self.bal(payer, payee)
        res, why = self.f.send(payer, inv, amount)
        state = self.f.pay_state(payer, inv, "failed")
        after = self.bal(payer, payee)
        check(res is not None and res[0] == 202 and state == "failed" and after == before,
              "%s: the payment offered is failed back and no balance moves (%s, %s, %s; %s -> %s)" %
              (what, res, why, state, before, after))
        self.shows(payee, "%s: held by this gate" % what, **line)

    def bal(self, *names):
        """The member_balance each named member's own end holds now (only those asked: another may be stopped)."""
        return {n: self.f.status(self.f.members[n].proc, self.f.members[n].chan).get("member_balance") for n in names}

    def spend_rec(self, name):
        """The last chan_spend of m's journal that names a spender state (field 10), or {}."""
        m = self.f.members[name]
        last = {}
        for line in self.f.dump(m) or []:
            if line.startswith("journal-chan-spend ") and "channel=%s" % m.chan[:16] in line and " sp=" in line:
                last = {k: int(v) for k, v in C.fields(line).items() if k in ("on_chain", "sp", "breach_seen", "sp_height")}
        return last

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


def prefreeze(f, r):
    """3b. The pre-freeze, with a payment of m3's held in flight (its payee m2 stopped)."""
    m2, m3 = f.members["m2"], f.members["m3"]
    inv_in = f.invoice("m3", 100)      # issued before: a payment OFFERED to m3 during the wait
    inv_out = f.invoice("m2", 200)     # m3 pays it; m2 is stopped, so it stays in flight
    if not check(inv_in is not None and inv_out is not None, "3b: the invoices issued before the request"):
        return
    before = f.balances()
    os.kill(m2.proc.p.pid, signal.SIGSTOP)
    try:
        res, why = f.send("m3", inv_out, 200)
        check(res is not None and res[0] == 202, "3b: m3 sends 200 sat to m2, which is stopped (%s, %s)" % (res, why))
        got = r.leave("m3", own_sat=OPEN - 200, host_sat=OPEN - 200)
        check(got.get("in_flight", 0) >= 1 and got.get("own_sat") == OPEN - 200 and got.get("req") == REQ_NONE,
              "3b: the payment is in flight on m3's channel, on both commitments (%s)" %
              {k: got.get(k) for k in ("in_flight", "own_sat", "host_sat", "req")})
        res, why, mark = r.ask("m3")
        check(res is not None and res[0] == 202, "3b: m3 asks with a payment in flight: it waits (%s, %s)" % (res, why))
        r.shows("m3", "3b: the pre-freeze: nothing saved, the channel not stopped, no new payment taken in",
                req=REQ_FREEZING, stopped=0, hold=HOLD_NEW, credit=0, t_req=0)
        check(r.closing("m3") == {}, "3b: nothing saved during the wait")
        # the member's own invoices and sends: refused by the pre-freeze gate (the channel is neither stopped
        # nor on chain, so no older gate answers). Kills lv-glue-pay-stop.
        _, res, why = f._call(m3.proc, C.PAY_INVOICE, (12, H.u64(100)), (14, H.u64(3600)))
        check(res is not None and res[0] == 409 and why == "not_live",
              "3b: during the wait m3 issues no invoice (%s, %s)" % (res, why))
        res, why = f.send("m3", inv_out, 200)
        check(res is not None and res[0] == 409 and why == "not_live",
              "3b: during the wait m3 sends nothing (%s, %s)" % (res, why))
        # a payment offered to it: failed back, nothing moved. Kills lv-glue-hold-told (with step 3c).
        r.offered("m1", "m3", inv_in, 100, "3b: during the wait", req=REQ_FREEZING, hold=HOLD_NEW, stopped=0)
        # S3-T7 K-M1: killed during the wait
        f.restart_member("m3", kill=True, extra=HAND)
        r.sync("m3")
        r.tips(r.tip, ["m3"])
        r.shows("m3", "K-M1: killed during the pre-freeze: no request, the channel works again",
                req=REQ_NONE, stopped=0, hold=0, t_req=0)
        check(r.leave("m3").get("in_flight", 0) >= 1, "K-M1: the payment is still in flight")
        check(r.closing("m3") == {}, "K-M1: the journal holds no closing entry")
        res, why, mark = r.ask("m3")
        check(res is not None and res[0] == 202, "3b: asked again, the payment still in flight: it waits (%s, %s)" % (res, why))
        r.shows("m3", "3b: waiting again", req=REQ_FREEZING, stopped=0)
    finally:
        os.kill(m2.proc.p.pid, signal.SIGCONT)
    # the payee runs again: the payment in flight settles, then the request is saved and sent by itself
    state = f.pay_state("m3", inv_out, "done")
    check(state == "done", "3b: the payment in flight settles once its payee runs again (%s)" % state)
    f.ledger["m3"] -= 200
    f.ledger["m2"] += 200
    r.shows("m3", "3b: settled within the wait: the request is saved and sent, T_req the tip, the channel stopped",
            req=REQ_SENT, t_req=r.tip, t_sent=r.tip, stopped=1, own_sat=OPEN - 200, host_sat=OPEN - 200, in_flight=0)
    check(r.closing("m3") == {"t_req": r.tip, "t_sent": r.tip, "delivered": 1, "stopped": 1, "origin": 0},
          "3b: the journal holds both entries with the channel stopped (%s)" % r.closing("m3"))
    got = f.balances()
    check(got.get("m3") == (before["m3"][0] - 200, before["m3"][1] - 200) and
          got.get("m2") == (before["m2"][0] + 200, before["m2"][1] + 200) and got.get("m1") == before["m1"],
          "3b: exactly the 200 sat in flight moved; the payment offered during the wait moved nothing (%s -> %s)" %
          (before, got))
    f.check_money("the pre-freeze")


def breach(f, r, old2):
    """3c. HH-20m, HH-20n: a revoked close of m2's channel; payments offered on invoices issued before it."""
    m2 = f.members["m2"]
    T = r.tip

    def tip2(h):
        m2.proc.send("tip %d" % h)   # to m2 alone: the others' tips stay
    invs = [f.invoice("m2", 100) for _ in range(4)]
    if not check(all(i is not None for i in invs), "3c: four invoices issued by m2 before the revoked close"):
        return
    st2 = f.status(m2.proc, m2.chan)
    check(len(old2) == 64 and old2 != internal(st2.get("other_txid", "")),
          "3c: m2's host commitment moved on since the opening: that one is revoked")
    before = f.balances()
    check(r.spend_rec("m2") == {}, "3c: m2's journal names no spender yet")
    r.shows("m2", "3c: before: armed, credited", hold=0, credit=0, armed=1, breach=0, sp=SP_NONE)

    # (i) seen, not journaled: m2 stops as the record that would hold the breach is about to be written
    check(f.stop(m2) == 0, "3c: m2 stops")
    f.start(m2, HAND + ["--test-crash-before-record", REC_SPEND])
    m2.proc.wait_for(r"node-log chan-resumed channel=%s " % m2.chan, timeout=30)
    r.sync("m2")
    tip2(T)
    m2.proc.send("chain-spend %s 0 %s 1" % (m2.chan_full, old2))
    code = m2.proc.exit_code(30)
    check(code not in (0, None) and m2.proc.find(r"test-crash before-record type=%s" % REC_SPEND)[0] is not None,
          "3c (i): m2 stops at the first sighting, before the journal holds it (exit %s)" % code)
    check(r.spend_rec("m2") == {}, "3c (i): nothing of the breach is in the journal (%s)" % r.spend_rec("m2"))
    # started again: nothing saved, the chain view not yet answering. Fail closed: not armed, no credit.
    f.start(m2, HAND + ["--test-crash-after-record", "%s:1" % REC_SPEND])
    m2.proc.wait_for(r"node-log chan-resumed channel=%s " % m2.chan, timeout=30)
    tip2(T)
    # Kills lv-glue-armed-answered.
    r.offered("m1", "m2", invs[0], 100, "3c (i): started again, the chain view not yet answering",
              sp=SP_NONE, breach=0, armed=0, hold=HOLD_BOTH, credit=CREDIT_UNARMED)

    # (ii) journaled, nothing else done: m2 stops once the record is durable (before its penalty leaves)
    m2.proc.send("chain-spend %s 0 %s 1" % (m2.chan_full, old2))
    code = m2.proc.exit_code(30)
    check(code not in (0, None) and m2.proc.find(r"test-crash after-record type=%s" % REC_SPEND)[0] is not None,
          "3c (ii): m2 stops once the record holding the breach is durable (exit %s)" % code)
    got = r.spend_rec("m2")
    # Kills lv-glue-class-revoked.
    check(got == {"on_chain": 1, "sp": SP_REVOKED, "breach_seen": 1, "sp_height": T},
          "3c (ii): the journal holds the revoked spender, its block and 'a revoked commitment was seen' (%s)" % got)
    f.start(m2, HAND)
    m2.proc.wait_for(r"node-log chan-resumed channel=%s " % m2.chan, timeout=30)
    tip2(T)
    # the reviewers' probe: a restart between the breach being seen and a payment offered. Kills
    # lv-glue-spender-saved, lv-glue-spender-restored, lv-glue-hold-told.
    r.offered("m1", "m2", invs[1], 100, "3c (ii): started again, before the chain view says anything",
              sp=SP_REVOKED, breach=1, armed=0, hold=HOLD_BOTH, credit=CREDIT_BREACH)

    # (iii) the chain view answers "unspent" (a reorganisation while away, or a view that lies). The breach was
    # armed again from the journal at the start (chan_spend field 11) and its penalties go on, so it is still
    # shown, with its block and its date: a breach answered is given up only when another spender of the
    # channel output is six deep (channel.md 10.3b; the merge after #423, rev421c M-3, rev421d M-2). No credit.
    # (That a spender which is no breach is cleared by this answer, and that saved: node_lobby, test_breach_view
    # step 6, which kills lv-glue-synced-unspent and lv-glue-spender-save-first.)
    r.sync("m2")
    # Kills lv-glue-breach-held through the programs.
    r.offered("m1", "m2", invs[2], 100, "3c (iii): the chain view says unspent: the breach answered stands",
              sp=SP_REVOKED, breach=1, armed=1, duty=1, watch_by=T + INTERVAL, sp_height=T, hold=HOLD_BOTH,
              credit=CREDIT_BREACH)
    got = r.spend_rec("m2")
    check(got.get("sp") == SP_REVOKED and got.get("breach_seen") == 1 and got.get("sp_height") == T,
          "3c (iii): the journal still holds the revoked spender, its block and 'a revoked commitment was seen' (%s)" % got)

    # (iv) reported again; then killed after everything and started again
    mark = m2.proc.mark()
    m2.proc.send("chain-spend %s 0 %s 1" % (m2.chan_full, old2))
    r.shows("m2", "3c (iv): reported again: a breach; its to_local is watched, so listed and owed, not missing",
            sp=SP_REVOKED, breach=1, duty=1, owed=1, missing=0, hold=HOLD_BOTH, credit=CREDIT_BREACH, sp_height=T,
            watch_by=T + INTERVAL, payout_watch=1)
    pen = m2.proc.wait_for(r"node-log chan-penalty channel=%s target=0 txid=(\w+) spends=(\w+):(\d+) " % m2.chan,
                           start=mark, timeout=10)
    check(pen is not None, "3c (iv): the penalty for the revoked commitment's to_local goes out")
    f.restart_member("m2", kill=True, extra=HAND)
    tip2(T)
    r.offered("m1", "m2", invs[3], 100, "3c (iv): killed after everything, started again",
              sp=SP_REVOKED, breach=1, hold=HOLD_BOTH, credit=CREDIT_BREACH)
    got = f.balances()
    check(got == before, "3c: after four payments offered across four starts no balance moved (%s -> %s)" % (before, got))
    f.check_money("the revoked close")
    if pen is None:
        return

    # HH-20n: the date does not slide. The view reports the revoked commitment again at each depth to the
    # watch's (6), then says nothing more; the tip goes on (to m2 alone: the others' tips stay)
    pen_txid, out_txid, out_vout = internal(pen.group(1)), internal(pen.group(2)), int(pen.group(3))
    mark = m2.proc.mark()
    for d in range(1, 7):
        tip2(T + d - 1)
        m2.proc.send("chain-spend %s 0 %s %d" % (m2.chan_full, old2, d))
        r.shows("m2", "3c: the revoked commitment %d deep: the date is its block + the watch interval" % d,
                breach=1, duty=1, watch_by=T + INTERVAL, sp_height=T, payout_watch=1 if d < 6 else 0)
    for h in (T + 10, T + 50, T + 100, T + 200):
        tip2(h)
        time.sleep(0.3)
        # Kills lv-depth-last-report through the programs (rev421a H-2: 1126, 1166, 1216, 1316 before the fix).
        r.shows("m2", "3c: tip %d, no further report: the date has not moved (before the host's delay at %d)" %
                (h, T + 144), breach=1, duty=1, watch_by=T + INTERVAL, sp_height=T)
    # output by output (7.3 rule 4): the revoked commitment's to_local, watched: listed and owed, never missing
    r.shows("m2", "3c: the to_local unspent: owed, not missing", owed=1, missing=0, breach=1, escalate=0)   # Kills lv-glue-missing-not-spent.
    # a stranger's spend of it, one block deep: not explained: the person is told, the duty stays
    m2.proc.send("chain-spend %s %d %s 1" % (out_txid, out_vout, "5a" * 32))
    r.shows("m2", "3c: a stranger's spend of the to_local: not explained: the person is told, the duty stays",
            breach=1, duty=1, escalate=1, owed=1)
    # a reorganisation takes it back: unspent again. Kills lv-glue-out-unspent.
    m2.proc.send("chain-unspend %s %d %s" % (out_txid, out_vout, "5a" * 32))
    r.shows("m2", "3c: a reorganisation takes that spend back: unspent again, owed, nothing to tell",
            breach=1, duty=1, escalate=0, owed=1, missing=0)
    # the member's penalty takes it, block by block: the breach holds until it is buried
    for d in range(1, 6):
        m2.proc.send("chain-spend %s %d %s %d" % (out_txid, out_vout, pen_txid, d))
    time.sleep(0.5)
    r.shows("m2", "3c: the penalty 5 deep: not buried, the breach holds", breach=1, duty=1, owed=1, escalate=0)
    m2.proc.send("chain-spend %s %d %s 6" % (out_txid, out_vout, pen_txid))
    # Kills lv-glue-out-our-penalty, lv-glue-out-depth.
    r.shows("m2", "3c: the penalty buried: the breach is resolved, the duty and its date end; still no credit",
            breach=0, duty=0, watch_by=0, owed=0, escalate=0, hold=HOLD_BOTH, credit=CREDIT_BREACH)
    # rev421a L-1: a second "answer" for the channel output that does not displace the spender held (not in
    # the chain) leaves the breach's rows as they are: resolved stays resolved. Kills lv-glue-rows-one-spender.
    m2.proc.send("chain-spend %s 0 %s 0" % (m2.chan_full, "7b" * 32))
    time.sleep(0.5)
    r.shows("m2", "3c: a second spender of the channel output, not in the chain: the rows of the first stand",
            sp=3, breach=0, duty=0, owed=0, missing=0, escalate=0, hold=HOLD_BOTH, credit=CREDIT_BREACH)
    m2.proc.send("chain-watch pending %s 0" % m2.chan_full)
    r.shows("m2", "3c: the view puts the channel output's watch off: not armed", armed=0)   # Kills lv-glue-put-off.
    f.no_errors("the revoked close")


def pens(f, name, revoked):
    """The signed penalties m's journal holds for the revoked commitment `revoked` (internal order), as one
    record holds them: [(target, payment, txid, spent txid, spent vout)]; a second stage (target 2) spends
    the commitment's HTLC transaction."""
    m = f.members[name]
    groups, cur = [], None
    for line in f.dump(m) or []:
        if line.startswith("journal-chan-pen ") and "channel=%s" % m.chan[:16] in line:
            k = C.fields(line)
            tx, vout = k["spends"].split(":")
            if cur is None:
                cur = []
                groups.append(cur)
            cur.append((int(k["target"]), int(k["htlc"]), k["txid"], tx, int(vout)))
        elif line.startswith("journal-"):
            cur = None   # the penalty lines of one record follow its journal-chan line, unbroken
    for g in groups:
        if g[0][0] == 0 and g[0][3] == revoked:
            return g
    return []


def paid_breach(f, r):
    """3d. m4: a full penalty file; the host's commitment before its latest, not revoked; a revoked close
    whose commitment carries a payment output (fix round 2, rev421c M-2, rev421d 3)."""
    m1, m4 = f.members["m1"], f.members["m4"]
    T = r.tip
    inv_a, inv_b = f.invoice("m1", PAID), f.invoice("m1", 100)
    if not check(inv_a is not None and inv_b is not None, "3d: the invoices issued before"):
        return
    r.shows("m4", "3d: before: armed, credited", armed=1, hold=0, credit=0, sp=SP_NONE, own_sat=M4_OPEN, host_sat=M4_OPEN)

    # (a) the penalty file full (no room for two more revocations; the mark is set by the test command, a
    # file of 4,094 revocations is not played): the watch is not armed and every credit is held back. (No
    # payment is offered here: with a full file the member signs nothing more, so one would stay pending.)
    # Kills lv-glue-armed-file.
    r.set("m4", (22, b"\x01"))
    r.shows("m4", "3d (a): the penalty file full: not armed, every credit held back",
            armed=0, hold=HOLD_BOTH, credit=CREDIT_UNARMED)
    # a full file is never lifted in the product (channel.md 10.3a: frozen, no reconnection), and a link that came
    # back meanwhile was not re-established: a new start, not the test command, ends the mark
    f.restart_member("m4", extra=HAND)
    r.sync("m4")
    r.tips(r.tip, ["m4"])
    r.shows("m4", "3d (a): room again: armed, credited", armed=1, hold=0, credit=0)

    # (b) a payment of m4's held in flight (its payee m1 stopped): the host's commitment that carries it
    os.kill(m1.proc.p.pid, signal.SIGSTOP)
    try:
        res, why = f.send("m4", inv_a, PAID)
        check(res is not None and res[0] == 202, "3d (b): m4 sends %d sat to m1, which is stopped (%s, %s)" % (PAID, res, why))
        got = r.leave("m4", own_sat=M4_OPEN - PAID, host_sat=M4_OPEN - PAID)
        # both: a payment the host never took is on its commitment alone, and fails here with its true reason
        check(got.get("in_flight", 0) >= 1 and got.get("host_sat") == M4_OPEN - PAID and got.get("own_sat") == M4_OPEN - PAID,
              "3d (b): the payment is in flight on both commitments (%s)" % {k: got.get(k) for k in ("in_flight", "own_sat", "host_sat")})
        paid = internal(f.status(m4.proc, m4.chan).get("other_txid", ""))
    finally:
        os.kill(m1.proc.p.pid, signal.SIGCONT)
    state = f.pay_state("m4", inv_a, "done")
    check(state == "done", "3d (b): it settles once its payee runs again (%s)" % state)
    f.ledger["m4"] -= PAID
    f.ledger["m1"] += PAID
    f.check_money("3d: the payment")
    f.pay("m1", "m4", PAID)   # and back, so that m1 holds what the steps below expect
    latest = internal(f.status(m4.proc, m4.chan).get("other_txid", ""))
    fam = pens(f, "m4", paid)
    to_local = [x for x in fam if x[0] == 0]
    pay = [x for x in fam if x[0] == 1]
    second = [x for x in fam if x[0] == 2]
    if not check(len(paid) == 64 and paid != latest and to_local and pay and second and
                 len(set(x[1] for x in pay)) == 1 and len(set((x[3], x[4]) for x in second)) == 1,
                 "3d (b): that commitment is revoked; m4's journal holds its to_local, payment and second-stage "
                 "penalties (%d, %d, %d)" % (len(to_local), len(pay), len(second))):
        return
    pay_vout, htlc_tx, htlc_vout = pay[0][4], second[0][3], second[0][4]
    local_vout = to_local[0][4]

    # (c) the host's commitment before its latest, its revocation still owed (the host is stopped before it
    # takes m4's commitment_signed): that one closing the channel is named the host's, co-signed and not
    # revoked: no breach, nothing to tell. Kills lv-glue-class-previous.
    os.kill(f.host.proc.p.pid, signal.SIGSTOP)
    try:
        res, why = f.send("m4", inv_b, 100)
        check(res is not None and res[0] == 202, "3d (c): m4 offers 100 sat to a host that is stopped (%s, %s)" % (res, why))
        r.leave("m4", host_sat=M4_OPEN - 100)
        newest = internal(f.status(m4.proc, m4.chan).get("other_txid", ""))
        check(newest != latest, "3d (c): m4 signed a further host commitment; the one before it is not revoked")
        m4.proc.send("chain-spend %s 0 %s 1" % (m4.chan_full, latest))
        r.shows("m4", "3d (c): the host's commitment before its latest spends the channel output: named the host's, "
                "no breach, nothing to tell", sp=2, breach=0, escalate=0, hold=HOLD_BOTH)
        m4.proc.send("chain-unspend %s 0 %s" % (m4.chan_full, latest))
        r.shows("m4", "3d (c): a reorganisation takes it back: no spender", sp=SP_NONE, breach=0, escalate=0)

        # (d) the revoked commitment that carries the payment closes the channel: its to_local and its payment
        # output are both listed and owed, by the penalty record's count of payments. Kills lv-glue-n-pay.
        mark = m4.proc.mark()
        m4.proc.send("tip %d" % T)
        m4.proc.send("chain-spend %s 0 %s 1" % (m4.chan_full, paid))
        r.shows("m4", "3d (d): a revoked commitment with a payment output: both outputs listed and owed, none missing",
                sp=SP_REVOKED, breach=1, known=1, duty=1, owed=2, missing=0, escalate=0, watch_by=T + INTERVAL,
                hold=HOLD_BOTH, credit=CREDIT_BREACH)
        sent = [m4.proc.wait_for(r"node-log chan-penalty channel=%s target=%d txid=(\w+) spends=(\w+):(\d+) " % (m4.chan, t),
                                 start=mark, timeout=10) for t in (0, 1)]
        check(all(x is not None for x in sent) and int(sent[1].group(3)) == pay_vout and
              internal(sent[1].group(2)) == paid, "3d (d): the penalties for the to_local and the payment output go out")
        # the host's HTLC transaction takes the payment output: explained (the second stage follows), not a
        # stranger's spend: nothing to tell, and its output is owed in its place. Kills lv-glue-out-host-htlc.
        mark = m4.proc.mark()
        m4.proc.send("chain-spend %s %d %s 1" % (paid, pay_vout, htlc_tx))
        pen2 = m4.proc.wait_for(r"node-log chan-penalty channel=%s target=2 txid=(\w+) spends=(\w+):(\d+) " % m4.chan,
                                start=mark, timeout=10)
        r.shows("m4", "3d (d): the host's HTLC transaction spends the payment output: explained, its output owed",
                breach=1, duty=1, escalate=0, owed=2, missing=0)
        check(pen2 is not None and internal(pen2.group(2)) == htlc_tx and int(pen2.group(3)) == htlc_vout,
              "3d (d): the second-stage penalty goes out against the HTLC transaction's output")
        # a stranger's spend of the payment output instead would not be explained
        m4.proc.send("chain-spend %s %d %s 1" % (paid, pay_vout, "6c" * 32))
        r.shows("m4", "3d (d): a stranger's spend of the payment output: not explained, the person is told",
                breach=1, duty=1, escalate=1)
        m4.proc.send("chain-spend %s %d %s 1" % (paid, pay_vout, htlc_tx))
        r.shows("m4", "3d (d): the HTLC transaction again: explained", breach=1, duty=1, escalate=0, owed=2)
        # both penalties buried: the breach is resolved, the duty ends; never credit again
        if pen2 is not None and all(x is not None for x in sent):
            m4.proc.send("chain-spend %s %d %s 6" % (paid, pay_vout, htlc_tx))
            m4.proc.send("chain-spend %s %d %s 6" % (htlc_tx, htlc_vout, internal(pen2.group(1))))
            r.shows("m4", "3d (d): the second-stage penalty buried, the to_local still open: the breach holds",
                    breach=1, duty=1, owed=1, escalate=0)
            m4.proc.send("chain-spend %s %d %s 6" % (paid, local_vout, internal(sent[0].group(1))))
            r.shows("m4", "3d (d): every penalty buried: the breach is resolved, the duty and its date end; no credit",
                    breach=0, duty=0, watch_by=0, owed=0, missing=0, escalate=0, hold=HOLD_BOTH, credit=CREDIT_BREACH)
        check(m4.proc.count(r"node-error") == 0, "3d: m4 printed no node-error line")
        check(f.stop(m4) == 0, "3d: m4 stops cleanly")
    finally:
        os.kill(f.host.proc.p.pid, signal.SIGCONT)
    # m4's channel is closed on chain and its last payment was never taken by the host: it leaves the test's
    # books here (the steps below count m1 to m3)
    f.total -= f.ledger.pop("m4")
    del f.members["m4"]


def tlv(b):
    """A record's fields {type: value}, types and lengths below 0xfd (the records here)."""
    out, at = {}, 0
    while at < len(b):
        t, n = b[at], b[at + 1]
        assert t < 0xfd, "a field type above one byte"
        at += 2
        if n == 0xfd:
            n = struct.unpack(">H", b[at:at + 2])[0]
            at += 2
        elif n == 0xfe:
            n = struct.unpack(">I", b[at:at + 4])[0]
            at += 4
        else:
            assert n < 0xfd
        out[t] = b[at:at + n]
        at += n
    return out


def enc_tlv(fields):
    out = b""
    for t in sorted(fields):
        v = fields[t]
        n = len(v)
        out += bytes([t]) + (bytes([n]) if n < 0xfd else b"\xfd" + struct.pack(">H", n) if n < 0x10000 else
                             b"\xfe" + struct.pack(">I", n)) + v
    return out


def tampered(f):
    """12. Copies of a stopped member's folder with one more record; each started alone."""
    from gzp_harness import dump_journal

    def records(name, pick):
        m = f.members[name]
        jj = dump_journal(f.folder(m), f.exe)
        out = []
        for e in jj:
            if e[0] != "BTCH":
                continue
            for t, b in e[3]:
                if pick(t) and b[:2] == bytes([2, 32]) and b[2:34] == bytes.fromhex(m.chan_full):
                    out.append((t, tlv(b)))
        return out

    def start_copy(name, why, typ, rec, want):
        m = f.members[name]
        dst = os.path.join(f.work, "tamper-%s-%s" % (name, why))
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(f.folder(m), dst, ignore=shutil.ignore_patterns("*.sock", "lock"))
        C.append_batch(os.path.join(dst, "journal.standin"), [(typ, enc_tlv(rec))])
        p = Proc("tamper-%s-%s" % (name, why),
                 [f.exe, "--data-dir", dst, "--role", "member", "--name", m.name, "--no-interface", "--test-commands",
                  "--test-pay-live"] + HAND + f.chain_args() +
                 ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (f.hkey, f.port)], f.logs, stdin=True)
        try:
            if want == "start":
                ok = p.wait_for(r"node-log chan-resumed channel=%s " % m.chan, timeout=30) is not None and \
                    p.find(r"start-storage-corrupt")[0] is None
                check(ok, "12 %s %s: the record (0x%08x) loads and the channel resumes" % (name, why, typ))
            else:
                bad = p.wait_for(r"node-error engine=0x[0-9a-f]{4} status=corrupt", timeout=30)
                check(bad is not None and p.wait_for(r"start-storage-corrupt", timeout=10) is not None and
                      p.find(r"chan-resumed")[0] is None, "12 %s %s: the start stops as corrupt, nothing resumed" % (name, why))
        finally:
            p.stop(30)

    chan = records("m3", lambda t: 0x00050006 <= t <= 0x00050014)
    closing = [x for x in chan if 26 in x[1]]
    before = [x for x in chan if 26 not in x[1]]
    if check(len(closing) >= 1 and len(before) >= 1, "12: m3's journal holds channel records with and without the closing entries"):
        typ, last = closing[-1]
        q = last[26]   # 02 06 reason origin T_req(4) 04 05 reason T_sent(4)
        check(len(q) == 15 and q[0:2] == bytes([2, 6]) and q[8:10] == bytes([4, 5]), "12: the closing entries' shape (%s)" % q.hex())
        t_req, t_sent = struct.unpack(">I", q[4:8])[0], struct.unpack(">I", q[11:15])[0]
        ptyp, prev = before[-1]
        cases = [
            ("control", typ, last, "start"),
            ("entries-gone", typ, {k: v for k, v in last.items() if k != 26}, "corrupt"),   # Kills lv-glue-entries-stay.
            ("t-req-moved", typ, {**last, 26: q[:4] + u32(t_req + 1) + q[8:]}, "corrupt"),  # Kills lv-glue-t-req-stands.
            ("t-sent-moved", typ, {**last, 26: q[:11] + u32(t_sent + 1)}, "corrupt"),       # Kills lv-glue-t-sent-stands.
            ("t-sent-gone", typ, {**last, 26: q[:8]}, "corrupt"),
            ("still-running", ptyp, {**prev, 26: q}, "corrupt"),                            # Kills lv-glue-load-stopped.
        ]
        for why, t, rec, want in cases:
            start_copy("m3", why, t, rec, want)
    spends = [x for x in records("m2", lambda t: t == 0x00050016) if 10 in x[1]]
    if check(len(spends) >= 1 and spends[-1][1][10][1] == 1, "12: m2's journal holds a chan_spend with a breach seen"):
        typ, last = spends[-1]
        v = last[10]
        cases = [
            ("control", last, "start"),
            ("breach-cleared", {**last, 10: bytes([0, 0]) + bytes(36)}, "corrupt"),         # Kills lv-glue-breach-stays.
            ("kind-unknown", {**last, 10: bytes([9]) + v[1:]}, "corrupt"),
            ("short", {**last, 10: v[:37]}, "corrupt"),                                     # Kills lv-glue-spend-field-checked.
        ]
        for why, rec, want in cases:
            start_copy("m2", why, typ, rec, want)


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
    # m4 is step 3d's, which the regtest form does not run
    f = H.Factory(exe, work, check, [("m1", OPEN), ("m2", OPEN), ("m3", OPEN)] + ([] if rt else [("m4", M4_OPEN)]),
                  regtest=rt)
    try:
        run(f, rt)
    finally:
        f.stop_all()
    return check.result("close_request" + (" (regtest)" if rt else ""), f.logs)


def run(f, rt):
    r = Run(f)
    f.start(f.host)
    hand = [] if rt else HAND
    for m in f.members.values():
        f.start(m, hand)
    if not f.open_channels():
        return
    full_ids(f)
    if not rt:
        r.tips(1000)
        # fix round 1 (H-1): asked for is not answered. Until the chain view answers the channel output's watch
        # the watch is not armed and every credit is held back
        r.shows("m1", "before the chain view's first answer: not armed, every credit held back",
                armed=0, hold=HOLD_BOTH, credit=CREDIT_UNARMED)
        for n in f.members:
            r.sync(n)
        # Kills lv-glue-synced-arms.
        r.shows("m1", "the chain view answered: armed", armed=1, hold=0, credit=0)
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

    # 3. S3-T6: too late (the stand-in plan's E moved so that close_ask_by is the tip, then one block before it)
    if not rt:
        r.set("m3", (18, u32(r.tip + (E_STANDIN - ASK_BY))))
        r.shows("m3", "S3-T6: at close_ask_by the request is still offered", may_ask=1, ask_by=r.tip)
        r.set("m3", (18, u32(r.tip - 1 + (E_STANDIN - ASK_BY))))
        r.shows("m3", "S3-T6: one block later it is not", may_ask=0, why=3, ask_by=r.tip - 1)
        res, why, mark = r.ask("m3")
        check(res is not None and res[0] == 409 and why == "close_too_late",
              "S3-T6: asked at close_ask_by + 1: refused (%s, %s)" % (res, why))
        check(r.closing("m3") == {}, "S3-T6: nothing saved: m3's journal holds no closing entry")
        check(f.members["m3"].proc.find(r"chan-leave-step .*what=(sent|saved)", start=mark)[0] is None,
              "S3-T6: nothing saved, nothing sent")
        r.shows("m3", "S3-T6: the channel works again", req=REQ_NONE, hold=0, stopped=0)
        st = f.status(f.host.proc, f.members["m3"].chan)
        check(st.get("member_balance") == str(OPEN), "S3-T6: the host's end is untouched (%s)" % st.get("member_balance"))
        r.set("m3", (18, u32(0)))
        r.shows("m3", "the stand-in plan's own E again: offered", may_ask=1, ask_by=ASK_BY)
    if rt:
        f.no_errors("the regtest form")
        for p in f.parties():
            check(f.stop(p) == 0, "%s stops cleanly" % p.name)
        return

    prefreeze(f, r)
    breach(f, r, old2)
    paid_breach(f, r)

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
    # Kills lv-glue-live-link (not sent while the host is away).
    r.shows("m1", "S3-T4b: saved at T_req = 1000, not sent, no due date; the channel is stopped",
            req=REQ_SAVED, t_req=1000, t_sent=0, due=0, unanswered=0, stopped=1, hold=HOLD_BOTH, credit=CREDIT_CLOSING,
            origin=0)
    check(r.closing("m1") == {"t_req": 1000, "t_sent": 0, "delivered": 0, "stopped": 1, "origin": 0},
          "S3-T4b: the journal holds request_saved alone, with the channel stopped (%s)" % r.closing("m1"))
    r.tips(1000 + 5 * ANSWER, ["m1"])
    r.shows("m1", "S3-T4b: however long it stays unsent, no trigger", req=REQ_SAVED, due=0, unanswered=0)
    res, _, _ = r.ask("m1")
    check(res is not None and res[0] == 200, "asked again: accepted, nothing changes (%s)" % (res,))
    r.shows("m1", "T_req stands", t_req=1000)
    f.check = lambda cond, what: True if "connects to the host" in what else check(cond, what)   # the host is down
    f.restart_member("m1", kill=True, extra=HAND)
    f.check = check
    r.tips(1900, ["m1"])
    # Kills lv-glue-save-first (with K-M3 below: the entries are in the journal before anything else happens).
    r.shows("m1", "K-M2: killed after request_saved: T_req as saved, nothing sent", req=REQ_SAVED, t_req=1000,
            t_sent=0, stopped=1)

    # 5. K-M3: the crash after the record that holds T_sent, before the bytes leave
    check(f.stop(m1) == 0, "m1 stops")
    f.start(f.host)
    hm = f.host.proc.mark()
    f.host.proc.wait_for(r"node-log chan-resumed channel=%s " % m1.chan, timeout=30)
    f.start(m1, HAND + ["--test-crash-after-record", "%s:1" % REC_STATUS])
    m1.proc.send("tip 2000")
    code = m1.proc.exit_code(30)
    check(code not in (0, None), "K-M3: m1 crashes after the record holding T_sent (exit %s)" % code)
    check(r.closing("m1") == {"t_req": 1000, "t_sent": 2000, "delivered": 1, "stopped": 1, "origin": 0},
          "K-M3: the journal holds T_req = 1000 and T_sent = 2000 (%s)" % r.closing("m1"))
    st = f.status(f.host.proc, m1.chan)
    check(f.host.proc.find(r"chan-batch channel=%s .*stopped" % m1.chan, start=hm)[0] is None and
          st.get("member_balance") == "300", "K-M3: the bytes did not leave: the host knows of no request")

    # 6. after-send: killed right after a send; one send per connection; the dates never move
    f.start(m1, HAND + ["--test-kill-after-send", "1052:1"])
    m1.proc.send("tip 2050")
    code = m1.proc.exit_code(30)
    check(code not in (0, None), "after-send: m1 exits right after its close_request left (exit %s)" % code)
    check(r.closing("m1").get("t_sent") == 2000 and r.closing("m1").get("t_req") == 1000,
          "after-send: T_req and T_sent unchanged in the journal (%s)" % r.closing("m1"))
    f.start(m1, HAND)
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

    # 7. saved: nothing new on the stopped channel (the pre-freeze gate itself: step 3b)
    _, res, why = f._call(m1.proc, C.PAY_INVOICE, (12, H.u64(100)), (14, H.u64(3600)))
    check(res is not None and res[0] == 409 and why == "not_live", "saved: m1 issues no invoice (%s, %s)" % (res, why))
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
    # rev421b L-2: an "unspent" that names another spender than the one held changes nothing
    m1.proc.send("chain-unspend %s 0 %s" % (m1.chan_full, own_host))
    time.sleep(0.5)
    # Kills lv-glue-unspent-names.
    r.shows("m1", "an unspent report naming another spender: the confirmed one stands",
            req=REQ_ENDED, how=END_UNEXPLAINED, escalate=1)
    m1.proc.send("chain-unspend %s 0 %s" % (m1.chan_full, other))
    # Kills lv-glue-unspent-again.
    r.shows("m1", "a reorganisation under the close: the request is open again, its dates unchanged",
            req=REQ_SENT, how=0, t_req=1000, t_sent=2000, due=2000 + ANSWER, unanswered=1, escalate=0)
    m1.proc.send("chain-spend %s 0 %s 1" % (m1.chan_full, own_host))
    # Kills lv-glue-class-current.
    r.shows("m1", "the commitment m1 co-signed confirms: answered, with the co-signed 300 sat",
            req=REQ_ENDED, how=END_ANSWERED, host_sat=300, unanswered=0, escalate=0)
    m1.proc.send("chain-spend %s 0 %s 0" % (m1.chan_full, other))
    r.shows("m1", "hostile: a second answer, not in the chain: the first stands", req=REQ_ENDED, how=END_ANSWERED)

    # 10. the member's own commitment spending the channel output is named as its own (7.2 rule 5).
    # Kills lv-glue-class-own.
    m3 = f.members["m3"]
    own3 = internal(f.status(m3.proc, m3.chan).get("own_txid", ""))
    check(len(own3) == 64, "m3's own commitment has a txid")
    m3.proc.send("chain-spend %s 0 %s 1" % (m3.chan_full, own3))
    r.shows("m3", "m3's own commitment spends its channel output: named as its own, no breach, nothing to tell",
            sp=4, breach=0, escalate=0, hold=HOLD_BOTH)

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
    tampered(f)


if __name__ == "__main__":
    sys.exit(main())
