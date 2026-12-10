#!/usr/bin/env python3
"""program_slice15_s14a ... s14g, s14c2 (spec/close.md 12.2, S14 in its Slice 1.5
form): the cooperative close on regtest. Built on tentative owner decisions
(2026-12-07, 2026-12-09); to be compared with the owner's final answers.

    python3 -I slice15_close.py PATH_TO_GAZPACHO_TEST WORK_DIR CASE [BITCOIN_BIN_DIR]

Host + 3 AUTO members, Live; every party its own gazpacho-test process, the
chain a real Bitcoin Core regtest node behind the Esplora look-alike; the
rate 0.1 sat/vB. The members' word and the host's close are the program's
commands (USER_COMMAND 0x0704 approve or decline, 0x0705 close, as the local
API's 16.5 calls send them). Who ends with which sats is read from the chain
by the independent ledger (tools/chain-ledger.py), never from the program.
Exits 77 (skipped) without bitcoind.

  s14a  all sign and close: every member approves, the host closes. One
        transaction spends the funding: the host's output (funding - 240 -
        fee), the 240-sat anchor, the fee at 0.1 sat/vB of its size; nothing
        to any member (INTERIM). Every party broadcast the same txid. At depth
        B every party records it buried (members: amount 0); the host's wallet
        holds its change and the close's output; the root kickoff is refused
        (input spent). Ledger: funding = host + 240 + fee, exactly.
  s14b  a member refuses. (1) m2 declines; the host cancels with reason 1
        and proposes nothing; no transaction spends the funding. (2) m2
        refuses the proposal (--test-close-refuse: round_abort 1 before its
        nonce): the host cancels with reason 2, no second attempt, no partial
        signature released by m1 or m3; m2 restarted without the switch, the
        next close closes as s14a, ledger exactly.
  s14c  a member goes silent mid-round (S14c(1)): m3 drops the host's
        round_all_nonces (--test-drop-kind 68), so it never sends its partial
        signature; m1 and m2 do; m3 is killed. The attempt fails on the
        silence; the host holds no final signature and nothing spends the
        funding; m3's root kickoff is still accepted by the node (its
        unilateral path untouched). The host sends the same check again; m3
        restarted without the switch answers it, as m1 and m2 do; attempt 2
        under the same check pays the same outputs, every party holds and
        broadcasts it; s14a's burial and ledger exactly.
  s14c2 S14c(2): m3 never returns. The check sent again times out (cancel
        reason 4, no attempt 2); m3's root kickoff confirms; at depth B m1
        and m2 resolve their Unfinished attempt; no close anywhere.
  s14d  a crash at every journal point, one factory per point: m1 at MJ0
        (answered ready, nothing saved: SIGKILL), MJ1, MJ2, MJ3, MJ4, MJ6, the
        host at HJ1 to HJ4 (--test-crash-after-record T:N: the process exits
        once that batch is durable, before its sends). Each restarted at once
        without the switch: exactly one close txid is ever sent by anyone, it
        confirms, every party records one burial; s14a's ledger exactly
        (GZ_S14D_POINTS=MJ1,HJ2 runs only those). HK1 (7.3 row 2): the
        host killed after m1's and m3's partial signatures (m2 dropping
        round_all_nonces, then restarted without it); the restarted host
        sends the same check again and closes by attempt 2 under it.
  s14e  (1) a 1-sat underpay refused by every member: the host's proposal
        says m1 is owed 1 sat and the close pays it nothing
        (--test-close-amount 1=1). Every member refuses (close-refused); no
        transaction. (2) Only CCL-14 can refuse: m2's answer left out
        (--test-close-drop-answer 2), its signature spoiled
        (--test-close-bad-answer 2), m1 answering 1 sat with the host's
        records check skipped (--test-close-answer-balance 1 on m1,
        --test-close-skip-h23): every member refuses with rule 14, nothing
        signed. The host restarted without a switch then closes exactly as
        s14a.
  s14f  a close racing a unilateral step. (1) The root kickoff (m1's first
        step, the tree's own bytes) mined first: the host refuses its close
        (409 recovering, no check); forced past that refusal
        (--test-close-force-propose) every member answers not ready, reason
        5, and the host cancels: no proposal, nothing held. (2) The close
        signed and held by all four while the chain server refuses every
        spend of the funding; the root kickoff mined first; then the close
        sent: refused (input spent), and every party records it Dead at the
        kickoff's depth B. The funding's one spender is the root kickoff.
  s14g  the close reorganised (R3). (1) Mined to depth B - 1, its block
        invalidated, mined again: nobody records it buried before depth B,
        then one burial each and S14a's ledger. (2) Mined to depth B - 1,
        then its block replaced by one holding the root kickoff (the close
        kept off the node): every party records the close Dead, none buried.
"""
import json
import os
import re
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gzp_harness import cmd  # noqa: E402
import slice1  # noqa: E402
import slice15_host as sh  # noqa: E402
from lobby import started  # noqa: E402

check = slice1.check
TICK = sh.TICK
ANCHOR_SAT = 240
P2A = "51024e73"
B = 3            # burial depth (exit.md 4.3: gz_exit_signet)
NAMES = ["m1", "m2", "m3"]


def approve(m, scope, value=1):
    mark = m.mark()
    m.send(cmd(0x0704, (12, scope), (14, bytes([value]))))
    r = m.wait_for(r"command-result id=\S* status=(\d+)", timeout=30, start=mark)
    return r.group(1) if r else None


def close(h, scope, rate=100):
    mark = h.mark()
    h.send(cmd(0x0705, (12, scope), (14, struct.pack(">I", rate))))
    r = h.wait_for(r"command-result id=\S* status=(\d+)(?: error=(\S+))?", timeout=30, start=mark)
    return (r.group(1), r.group(2)) if r else (None, None)


class Factory:
    """A Live factory, its tree and its funding, every process stopped."""

    def __init__(self, exe, work, rt, name):
        self.rt, self.name = rt, name
        self.w = sh.ApiWorld(exe, work, name.lower(), rt)
        self.w.name = name
        self.ok = False
        lv = sh.make_live(self.w, rt, NAMES)
        if lv is None:
            return
        rnd, tree, _, _ = sh.read_tree(self.w, rt)
        if not check(rnd is not None and 0 in tree, "%s: the tool reads the funded round and its tree" % name):
            return
        self.amount, self.E, self.tree = int(rnd["amount"]), int(rnd["end"]), tree
        rd = rt.cli("decoderawtransaction", tree[0]["tx"])
        self.ftxid, self.fvout = rd["vin"][0]["txid"], rd["vin"][0]["vout"]
        self.funding = "%s:%d" % (self.ftxid, self.fvout)
        self.scope = self.w.terms.scope
        self.ok = True

    def start(self, host_extra=(), member_extra=None):
        member_extra = member_extra or {}
        self.h = self.w.host(*TICK, *host_extra)
        self.ms = {n: self.w.member(n, "--member-signing", "auto", *TICK, *member_extra.get(n, ())) for n in NAMES}
        ok = started(self.h) and all(started(m) for m in self.ms.values())
        ok = ok and self.h.wait_for(r"wallet-coins count=", timeout=60) is not None
        return check(ok, "%s: the host and every member start again" % self.name)

    def spender(self):
        return sh.spender(self.rt, self.ftxid, self.fvout)


def close_tx(f, txid):
    """The close's shape, from the node: (host output, fee, vsize) or None when it is not the rules' close."""
    d = f.rt.cli("getrawtransaction", txid, "1")
    outs = [(round(o["value"] * 1e8), o["scriptPubKey"]["hex"]) for o in d["vout"]]
    fee = f.amount - sum(v for v, _ in outs)
    ok = (len(d["vin"]) == 1 and d["vin"][0]["txid"] == f.ftxid and d["vin"][0]["vout"] == f.fvout and
          d["vin"][0]["sequence"] == 1 and d["version"] == 3 and d["locktime"] == 0 and len(outs) == 2 and
          outs[1] == (ANCHOR_SAT, P2A) and outs[0][1].startswith("5120") and len(outs[0][1]) == 68 and
          d["vsize"] * 0.1 <= fee < d["vsize"] * 0.1 + 1)
    return (outs[0][0], outs[0][1], fee, d["vsize"]) if ok else None


def everyone_approves(f):
    res = [approve(f.ms[n], f.scope) for n in NAMES]
    return check(res == ["200"] * 3, "%s: every member approves the close (%s)" % (f.name, res))


def closes(f, label, start_marks=None):
    """The host's close, its transaction in the mempool: (txid, host_sat, script, fee) or None."""
    st, err = close(f.h, f.scope)
    if not check(st == "202", "%s %s: the host's close is taken (%s %s)" % (f.name, label, st, err)):
        return None
    if not check(sh.wait(lambda: f.spender() is not None, 120), "%s %s: a transaction spends the funding" % (f.name, label)):
        return None
    txid = f.spender()
    shape = close_tx(f, txid)
    if not check(shape is not None, "%s %s: it is the rules' close (one input, nSequence 1, v3, the host's output, "
                 "the anchor of 240, the fee at 0.1 sat/vB)" % (f.name, label)):
        return None
    host_sat, spk, fee, vsize = shape
    check(host_sat + ANCHOR_SAT + fee == f.amount and host_sat == f.amount - ANCHOR_SAT - fee,
          "%s %s: %d = host %d + anchor 240 + fee %d (vsize %d)" % (f.name, label, f.amount, host_sat, fee, vsize))
    return txid, host_sat, spk, fee


def broadcast_by(p, txid, start=0):
    return any(p.count(r"txid=%s" % x, start) for x in (txid, bytes.fromhex(txid)[::-1].hex()))


def buried_everywhere(f, txid, host_sat, spk, fee, label):
    """Depth B: every party records the close buried; the ledger from the host's coin; the root kickoff refused."""
    f.rt.mine(B + 1)
    for p in [f.h] + list(f.ms.values()):
        check(p.wait_for(r"close-buried scope=%s amount=(\d+)" % f.w.terms.tag, timeout=120) is not None,
              "%s %s: %s records the close buried" % (f.name, label, p.name))
    for n in NAMES:
        m = f.ms[n].find(r"close-buried scope=%s amount=(\d+)" % f.w.terms.tag)[1]
        check(m is not None and m.group(1) == "0", "%s %s: %s's amount is 0 (owed nothing, INTERIM)" % (f.name, label, n))
    hm = f.h.find(r"close-buried scope=%s amount=(\d+)" % f.w.terms.tag)[1]
    check(hm is not None and int(hm.group(1)) == host_sat, "%s %s: the host's amount is its output, %d" % (f.name, label, host_sat))
    ok, why = f.rt.node.accept(f.tree[0]["tx"])
    # the ledger follows the funding through the factory's own transactions: here the close
    tree = dict(f.tree)
    tree["close"] = {"txid": txid}
    check(not ok and ("missing" in why or "spent" in why), "%s %s: the root kickoff is refused: its input is spent (%s)"
          % (f.name, label, why))
    code, j, err = sh.ledger(f.rt, f.w.work, label, f.amount, f.funding, tree,
                             [("host", spk), ("anchor", P2A)], [("host", host_sat), ("anchor", ANCHOR_SAT)])
    check(code == 0 and j is not None, "%s %s: the ledger balances to the satoshi: funding %d = host %d + anchor 240 + "
          "fee %d (%s)" % (f.name, label, f.amount, host_sat, fee, err.strip()[-300:] if err else ""))
    code2, err2 = None, None
    code2, _, err2 = sh.ledger(f.rt, f.w.work, label + "-plus1", f.amount, f.funding, tree,
                            [("host", spk), ("anchor", P2A)], [("host", host_sat + 1), ("anchor", ANCHOR_SAT)])
    check(code2 != 0 and "host" in (err2 or ""), "%s %s: the same ledger expecting one satoshi more for the host fails, on "
          "the host's amount (%s)" % (f.name, label, (err2 or "").strip()[-200:]))


# ---- the scenarios -------------------------------------------------------------

def s14a(exe, work, rt):
    f = Factory(exe, work, rt, "S14a")
    if not f.ok or not f.start() or not everyone_approves(f):
        return
    marks = {p.name: p.mark() for p in [f.h] + list(f.ms.values())}
    r = closes(f, "a")
    if r is None:
        return
    txid, host_sat, spk, fee = r
    check(f.h.count(r"close-propose scope=%s attempt=1" % f.w.terms.tag) == 1 and
          f.h.count(r"close-propose scope=") == 1, "%s: one check, one attempt" % f.name)
    for p in [f.h] + list(f.ms.values()):
        check(sh.wait(lambda: broadcast_by(p, txid, marks[p.name]), 60),
              "%s: %s holds the same signed close and broadcasts it (%s)" % (f.name, p.name, txid))
    buried_everywhere(f, txid, host_sat, spk, fee, "s14a")
    f.w.clean(f.name)
    f.w.stop()


def s14b(exe, work, rt):
    f = Factory(exe, work, rt, "S14b")
    if not f.ok or not f.start():
        return
    res = [approve(f.ms["m1"], f.scope), approve(f.ms["m2"], f.scope, 2), approve(f.ms["m3"], f.scope)]
    check(res == ["200"] * 3, "%s: m1 and m3 approve, m2's person declines (%s)" % (f.name, res))
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s)" % (f.name, st))
    tag = f.w.terms.tag
    # the host names members by participant position, not by name: exactly one answered not ready (m2, the only
    # one that declined), with reason 3
    check(f.h.wait_for(r"close-not-ready-reason scope=%s reason=3" % tag, timeout=60) is not None and
          f.h.count(r"close-not-ready scope=%s member=" % tag) == 1 and f.h.count(r"close-not-ready-reason ") == 1,
          "%s: m2 answers not ready, reason 3 (declined), and only m2" % f.name)
    check(f.h.wait_for(r"close-cancel scope=%s reason=1" % tag, timeout=30) is not None,
          "%s: the host cancels the check with reason 1" % f.name)
    time.sleep(5)
    check(f.h.count(r"close-propose ") == 0 and all(m.count(r"close-held ") == 0 for m in f.ms.values()),
          "%s: no proposal, nothing signed or held by anyone" % f.name)
    f.rt.mine(1)
    time.sleep(3)
    check(f.spender() is None, "%s: no transaction spends the funding" % f.name)
    f.w.clean(f.name)
    f.w.stop()

    # (2) every member approves; m2 refuses the proposal itself (--test-close-refuse: round_abort 1 before its
    # nonce). The host ends the attempt and cancels (a refusal is never tried again); no member released a
    # partial signature, so none is paused; m2 restarted without the switch, the next check closes as s14a.
    f = Factory(exe, work, rt, "S14b2")
    if not f.ok or not f.start(member_extra={"m2": ("--test-close-refuse",)}) or not everyone_approves(f):
        return
    tag = f.w.terms.tag
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s)" % (f.name, st))
    check(f.h.wait_for(r"close-propose scope=%s attempt=1" % tag, timeout=60) is not None, "%s: attempt 1 proposed" % f.name)
    check(f.ms["m2"].wait_for(r"test-close-refuse scope=%s" % tag, timeout=60) is not None,
          "%s: m2 refuses the proposal before its nonce" % f.name)
    check(f.h.wait_for(r"close-cancel scope=%s reason=2" % tag, timeout=60) is not None and
          f.h.count(r"close-recheck ") == 0 and f.h.count(r"attempt=2") == 0,
          "%s: the host cancels with reason 2 and tries no second attempt" % f.name)
    time.sleep(5)
    check(all(p.count(r"close-held ") == 0 for p in [f.h] + list(f.ms.values())) and f.spender() is None,
          "%s: no close held anywhere, nothing spends the funding" % f.name)
    for n in ("m1", "m3"):
        check(f.ms[n].count(r"activity saved .*kind=signed") == 0,
              "%s: %s released no partial signature (no exposure)" % (f.name, n))
    f.ms["m2"].stop()
    f.ms["m2"] = f.w.member("m2", "--member-signing", "auto", *TICK)
    check(started(f.ms["m2"]), "%s: m2 restarts without the switch" % f.name)
    time.sleep(5)
    r = closes(f, "b2-next")
    if r is None:
        return
    buried_everywhere(f, *r, label="s14b2")
    f.w.clean(f.name)
    f.w.stop()


def silent_m3(f):
    """Attempt 1 with m3 silent after its nonces (it drops round_all_nonces), then m3 killed: (tag, mark) or None.
    m1 and m2 release their partial signatures on attempt 1; the attempt fails on m3's silence."""
    tag = f.w.terms.tag
    mark = f.h.mark()
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s)" % (f.name, st))
    if not check(f.h.wait_for(r"close-propose scope=%s attempt=1" % tag, timeout=60) is not None, "%s: attempt 1 proposed" % f.name):
        return None
    check(f.ms["m3"].wait_for(r"test-drop kind=68", timeout=60) is not None,
          "%s: m3 sent its nonces and never took the others' (silent from here)" % f.name)
    for n in ("m1", "m2"):
        check(f.ms[n].wait_for(r"activity saved .*kind=signed", timeout=60, start=0) is not None,
              "%s: %s signs attempt 1 (its partial signature saved and sent, MJ2)" % (f.name, n))
    sh.kill9(f.ms["m3"])
    check(f.h.wait_for(r"close-attempt-failed scope=%s why=" % tag, timeout=150, start=mark) is not None and
          f.h.count(r"close-held ", mark) == 0 and f.spender() is None,
          "%s: attempt 1 fails on m3's silence; the host holds no final signature; nothing spends the funding" % f.name)
    check(f.h.wait_for(r"close-recheck scope=%s attempt=2" % tag, timeout=30, start=mark) is not None,
          "%s: a silence, not a refusal: the host sends the same check again before attempt 2 (H40 item 9)" % f.name)
    # nothing changed for m3: its root kickoff, the tree's own bytes it holds, is still valid on the node
    ok, why = f.rt.node.accept(f.tree[0]["tx"])
    check(ok, "%s: m3's unilateral path is intact: its root kickoff is accepted by the node (%s)" % (f.name, why))
    check(all(f.ms[n].count(r"close-held ") == 0 for n in ("m1", "m2")), "%s: no member holds a signed close" % f.name)
    return tag, mark


def s14c(exe, work, rt):
    f = Factory(exe, work, rt, "S14c")
    if not f.ok or not f.start(member_extra={"m3": ("--test-drop-kind", "68")}) or not everyone_approves(f):
        return
    r = silent_m3(f)
    if r is None:
        return
    tag, mark = r
    # (1) m3 back without the switch; its approval stands from its journal (it dials the host again at start).
    f.ms["m3"] = f.w.member("m3", "--member-signing", "auto", *TICK)
    check(started(f.ms["m3"]), "%s: m3 starts again" % f.name)
    check(f.h.wait_for(r"close-propose scope=%s attempt=2" % tag, timeout=90, start=mark) is not None,
          "%s: every member answered the same check ready again: attempt 2 proposed" % f.name)
    check(f.h.count(r"close-cancel ", mark) == 0 and f.h.count(r"close-check scope=", mark) == 1,
          "%s: one check (no cancel, no new check_id): attempt 2 is under attempt 1's check" % f.name)
    check(sh.wait(lambda: f.spender() is not None, 120), "%s: attempt 2's close spends the funding" % f.name)
    txid = f.spender()
    shape = close_tx(f, txid)
    if not check(shape is not None, "%s: it is the rules' close, the same as attempt 1's: the same member outputs (none, "
                 "INTERIM), the host's output, the anchor of 240, the fee at 0.1 sat/vB" % f.name):
        return
    host_sat, spk, fee, vsize = shape
    check(host_sat + ANCHOR_SAT + fee == f.amount, "%s: %d = host %d + anchor 240 + fee %d" % (f.name, f.amount, host_sat, fee))
    for p in [f.h] + list(f.ms.values()):
        check(sh.wait(lambda: p.count(r"close-held ") == 1, 60), "%s: %s holds attempt 2's signed close, once" % (f.name, p.name))
    buried_everywhere(f, txid, host_sat, spk, fee, "s14c")
    f.w.clean(f.name)
    f.w.stop()


def s14c2(exe, work, rt):
    """S14c(2): m3 never returns. The check sent again times out (reason 4); m1 and m2, their partial signatures
    out, stay paused; m3 leaves alone: its root kickoff confirms, and at depth B m1 and m2 resolve attempt 1 Dead.
    The funding's one spender is the root kickoff; nobody records a close."""
    f = Factory(exe, work, rt, "S14c2")
    if not f.ok or not f.start(member_extra={"m3": ("--test-drop-kind", "68")}) or not everyone_approves(f):
        return
    r = silent_m3(f)
    if r is None:
        return
    tag, mark = r
    check(f.h.wait_for(r"close-cancel scope=%s reason=4" % tag, timeout=90, start=mark) is not None and
          f.h.count(r"close-propose scope=%s attempt=2" % tag, mark) == 0,
          "%s: m3 never answers the check sent again: the host cancels at the answers' deadline (reason 4), no attempt 2" % f.name)
    root = f.tree[0]
    if not sh.publish(rt, root, "%s: m3's root kickoff (the tree's own bytes) is sent and" % f.name):
        return
    rt.mine(B + 1)
    for n in ("m1", "m2"):
        check(f.ms[n].wait_for(r"close-attempts-resolved scope=%s n=1" % tag, timeout=120) is not None,
              "%s: %s resolves its Unfinished attempt with the kickoff buried (its pause ends)" % (f.name, n))
    check(f.spender() == root["txid"], "%s: the funding's one spender is the root kickoff" % f.name)
    check(all(p.count(r"close-buried ") == 0 and p.count(r"close-held ") == 0 for p in [f.h, f.ms["m1"], f.ms["m2"]]),
          "%s: no close held or buried anywhere" % f.name)
    f.w.clean(f.name)
    f.w.stop()


# S14d's journal points (close.md 7.2): (party, the record type whose batch is durable, which such batch). MJ0
# (answered ready, nothing saved) is a SIGKILL at the answer's line. The process exits at once after that batch
# (--test-crash-after-record T:N), before the batch's sends; it is restarted at once without the switch.
CRASH_POINTS = [
    ("MJ0", "m1", None),
    ("MJ1", "m1", "00020002:1"),   # round_started: its nonces about to leave
    ("MJ2", "m1", "00020006:1"),   # exposure: its partial signatures about to leave
    ("MJ3", "m1", "00070028:1"),   # close_status held, with round_signed
    ("MJ4", "m1", "00070028:2"),   # close_status sent, before the first broadcast
    ("MJ6", "m1", "0007000c:1"),   # exit_ended, with close_status buried
    ("HJ1", "host", "00070026:1"),  # close_plan, before the proposal
    ("HJ2", "host", "00020008:1"),  # the host's round_signed: the result about to be sent
    ("HJ3", "host", "00070028:1"),  # close_status held
    ("HJ4", "host", "00070028:2"),  # close_status sent
]


def both(txid):
    """A txid as the node shows it and byte-reversed (the program's lines may use either order)."""
    return {txid, bytes.fromhex(txid)[::-1].hex()}


def sent_txids(f):
    """Every txid any party queued for broadcast, in this test's processes (the stopped one's too)."""
    rx = re.compile(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})")
    out = set()
    for q in [f.h] + list(f.ms.values()) + list(getattr(f, "gone", [])):
        out |= {m.group(1) for m in (rx.search(x) for x in list(q.lines)) if m}
    return out


def crash_point(exe, work, rt, point, who, rec):
    f = Factory(exe, work, rt, "S14d-" + point)
    sw = ("--test-crash-after-record", rec) if rec else ()
    if not f.ok or not f.start(host_extra=sw if who == "host" else (), member_extra={who: sw} if who != "host" else None):
        return
    if not everyone_approves(f):
        return
    tag = f.w.terms.tag
    p = f.h if who == "host" else f.ms[who]
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s %s)" % (f.name, st, err))
    mj6_txid = None
    if point == "MJ6":
        # the burial: the close mined to depth B
        check(sh.wait(lambda: f.spender() is not None, 120), "%s: the close spends the funding" % f.name)
        mj6_txid = f.spender()
        f.rt.mine(B + 1)
    if rec is None:
        seen = p.wait_for(r"close-answer ready scope=%s" % tag, timeout=60)
        sh.kill9(p)
        check(seen is not None, "%s: %s answered ready and was killed at once (nothing saved)" % (f.name, who))
    else:
        check(p.wait_for(r"test-crash after-record type=%s" % rec.split(":")[0], timeout=180) is not None,
              "%s: %s stops at once after its %s batch is durable" % (f.name, who, point))
        p.exit_code(30)
    f.gone = [p]
    if who == "host":
        f.h = f.w.host(*TICK)
        p = f.h
        ok = started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None
    else:
        f.ms[who] = f.w.member(who, "--member-signing", "auto", *TICK)
        p = f.ms[who]
        ok = started(p)
    check(ok, "%s: %s restarts at once, without the switch" % (f.name, who))
    if point == "MJ6":
        # m1 stopped with its burial durable: restarted it ends nothing again and sends nothing
        time.sleep(8)
        check(p.count(r"close-buried ") == 0 and p.count(r"close-exit-ended ") == 0 and p.count(r"broadcast-queued ") == 0,
              "%s: restarted, m1 records no second burial or end and sends nothing" % f.name)
        for q in [f.h] + [f.ms[n] for n in NAMES if n != who]:
            check(q.wait_for(r"close-buried scope=%s" % tag, timeout=60) is not None and
                  q.count(r"close-buried scope=%s" % tag) == 1, "%s: %s records exactly one burial" % (f.name, q.name))
        check(mj6_txid is not None and sent_txids(f) <= both(mj6_txid), "%s: one close txid only" % f.name)
        f.w.clean(f.name)
        f.w.stop()
        return
    # the close completes: a held close is sent again; an attempt that died is tried again (the check sent
    # again, or, where the host's check itself ended, the person closes again)
    if not sh.wait(lambda: f.spender() is not None, 150):
        st, err = close(f.h, f.scope)
        check(st == "202", "%s: the attempt died with the crash; the host's close is taken again (%s %s)" % (f.name, st, err))
        sh.wait(lambda: f.spender() is not None, 150)
    txid = f.spender()
    shape = close_tx(f, txid) if txid else None
    if not check(shape is not None, "%s: a close spends the funding and it is the rules' close" % f.name):
        return
    host_sat, spk, fee, vsize = shape
    check(sent_txids(f) <= both(txid), "%s: no party ever sent another close: one txid only (%s)" % (f.name, sorted(sent_txids(f))))
    buried_everywhere(f, txid, host_sat, spk, fee, "s14d-" + point)
    for q in [f.h] + list(f.ms.values()):
        check(q.count(r"close-buried scope=%s" % tag) == 1, "%s: %s records exactly one burial" % (f.name, q.name))
    f.w.clean(f.name)
    f.w.stop()


def host_killed_after_partials(exe, work, rt):
    """7.3 row 2 (revcl2b M2, revcl2a M3): the host killed after m1's and m3's partial signatures are out (m2 drops
    round_all_nonces, so the attempt cannot finish first). m2 is killed too and restarted without its switch. The
    restarted host fails attempt 1 (H13), sends the same check again, and proposes attempt 2 under it; m1 and m3, their
    partials out and never restarted, answer it ready (not busy). One close txid, buried everywhere, ledger exact."""
    f = Factory(exe, work, rt, "S14d-HK1")
    if not f.ok or not f.start(member_extra={"m2": ("--test-drop-kind", "68")}) or not everyone_approves(f):
        return
    tag = f.w.terms.tag
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s %s)" % (f.name, st, err))
    if not check(f.h.wait_for(r"close-propose scope=%s attempt=1" % tag, timeout=60) is not None, "%s: attempt 1 proposed" % f.name):
        return
    check(f.ms["m2"].wait_for(r"test-drop kind=68", timeout=60) is not None, "%s: m2 never takes the others' nonces" % f.name)
    for n in ("m1", "m3"):
        check(f.ms[n].wait_for(r"activity saved .*kind=signed", timeout=60, start=0) is not None,
              "%s: %s's partial signature is saved and out (MJ2)" % (f.name, n))
    check(f.h.count(r"close-held ") == 0 and f.spender() is None, "%s: no final signature yet; nothing spends the funding" % f.name)
    marks = {n: f.ms[n].mark() for n in ("m1", "m3")}
    sh.kill9(f.h)
    sh.kill9(f.ms["m2"])
    f.gone = [f.h, f.ms["m2"]]
    f.ms["m2"] = f.w.member("m2", "--member-signing", "auto", *TICK)
    check(started(f.ms["m2"]), "%s: m2 restarts without its switch" % f.name)
    f.h = f.w.host(*TICK)
    check(started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None, "%s: the host restarts" % f.name)
    check(f.h.wait_for(r"close-resume scope=%s attempt=1" % tag, timeout=60) is not None,
          "%s: at its start the host fails attempt 1 (H13) and keeps its close (7.3)" % f.name)
    check(f.h.wait_for(r"close-recheck scope=%s attempt=2" % tag, timeout=60) is not None,
          "%s: the host sends the same check again" % f.name)
    check(f.h.wait_for(r"close-propose scope=%s attempt=2" % tag, timeout=120) is not None,
          "%s: every member answered it ready: attempt 2 proposed" % f.name)
    check(f.h.count(r"close-check scope=") == 0 and f.h.count(r"close-cancel ") == 0 and f.h.count(r"close-resume-refused ") == 0,
          "%s: no new check and no cancel: attempt 2 is under attempt 1's check" % f.name)
    for n in ("m1", "m3"):
        check(f.ms[n].count(r"close-answer ready scope=%s" % tag, marks[n]) >= 1 and
              f.ms[n].count(r"close-answer not-ready scope=%s" % tag, marks[n]) == 0,
              "%s: %s, its partial out, answers the same check ready, not busy" % (f.name, n))
    if not check(sh.wait(lambda: f.spender() is not None, 150), "%s: attempt 2's close spends the funding" % f.name):
        return
    txid = f.spender()
    shape = close_tx(f, txid)
    if not check(shape is not None, "%s: it is the rules' close" % f.name):
        return
    host_sat, spk, fee, vsize = shape
    check(host_sat + ANCHOR_SAT + fee == f.amount, "%s: %d = host %d + anchor 240 + fee %d" % (f.name, f.amount, host_sat, fee))
    check(sent_txids(f) <= both(txid), "%s: no party ever sent another close: one txid only (%s)" % (f.name, sorted(sent_txids(f))))
    buried_everywhere(f, txid, host_sat, spk, fee, "s14d-HK1")
    for q in [f.h] + list(f.ms.values()):
        check(q.count(r"close-buried scope=%s" % tag) == 1, "%s: %s records exactly one burial" % (f.name, q.name))
    f.w.clean(f.name)
    f.w.stop()


def s14d(exe, work, rt):
    only = os.environ.get("GZ_S14D_POINTS")
    for point, who, rec in CRASH_POINTS:
        if only and point not in only.split(","):
            continue
        crash_point(exe, work, rt, point, who, rec)
    if not only or "HK1" in only.split(","):
        host_killed_after_partials(exe, work, rt)


def s14e(exe, work, rt):
    f = Factory(exe, work, rt, "S14e")
    if not f.ok or not f.start(host_extra=("--test-close-amount", "1=1")) or not everyone_approves(f):
        return
    tag = f.w.terms.tag
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's check is sent (%s)" % (f.name, st))
    check(f.h.wait_for(r"close-propose scope=%s" % tag, timeout=60) is not None,
          "%s: the host proposes a close whose records say m1 is owed 1 sat and which pays m1 nothing" % f.name)
    for n in NAMES:
        check(f.ms[n].wait_for(r"close-refused scope=%s rule=\d+" % tag, timeout=60) is not None,
              "%s: %s refuses the proposal" % (f.name, n))
    time.sleep(5)
    check(f.spender() is None and all(p.count(r"close-held ") == 0 for p in [f.h] + list(f.ms.values())),
          "%s: no signed close anywhere, nothing spends the funding" % f.name)
    # (2) only CCL-14 can refuse: every amount 0 (CCL-7 and CCL-9 pass), the answers spoiled. Each case refused
    # by every member with rule 14 before its nonce: no partial signature, nothing held, the host cancels.
    cases = [("m2's answer left out", ("--test-close-drop-answer", "2"), None),
             ("m2's answer with its signature spoiled", ("--test-close-bad-answer", "2"), None),
             ("m1's answer states 1 sat, the host's records check skipped", ("--test-close-skip-h23",),
              ("--test-close-answer-balance", "1"))]
    for what, hsw, m1sw in cases:
        f.h.stop()
        f.h = f.w.host(*TICK, *hsw)
        if m1sw:
            f.ms["m1"].stop()
            f.ms["m1"] = f.w.member("m1", "--member-signing", "auto", *TICK, *m1sw)
        ok = started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None and started(f.ms["m1"])
        check(ok, "%s(2) %s: restarted with the switch" % (f.name, what))
        time.sleep(3)
        marks = {p.name: p.mark() for p in [f.h] + list(f.ms.values())}
        st, err = close(f.h, f.scope)
        check(st == "202", "%s(2) %s: the host's check is sent (%s %s)" % (f.name, what, st, err))
        check(f.h.wait_for(r"close-propose scope=%s" % tag, timeout=60, start=marks[f.h.name]) is not None,
              "%s(2) %s: proposed" % (f.name, what))
        for n in NAMES:
            check(f.ms[n].wait_for(r"close-refused scope=%s rule=14\b" % tag, timeout=60, start=marks[f.ms[n].name]) is not None,
                  "%s(2) %s: %s refuses with CCL-14 (141)" % (f.name, what, n))
        check(f.h.wait_for(r"close-cancel scope=%s reason=2" % tag, timeout=60, start=marks[f.h.name]) is not None,
              "%s(2) %s: the host cancels (reason 2)" % (f.name, what))
        time.sleep(3)
        check(f.spender() is None and all(p.count(r"close-held ") == 0 for p in [f.h] + list(f.ms.values())) and
              all(f.ms[n].count(r"activity saved .*kind=signed", marks[f.ms[n].name]) == 0 for n in NAMES),
              "%s(2) %s: no partial signature released, nothing held, nothing spends the funding" % (f.name, what))
    f.ms["m1"].stop()
    f.ms["m1"] = f.w.member("m1", "--member-signing", "auto", *TICK)
    check(started(f.ms["m1"]), "%s: m1 restarts honest" % f.name)
    # The honest host closes exactly as s14a.
    f.h.stop()
    f.h = f.w.host(*TICK)
    check(started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None, "%s: the host restarts honest" % f.name)
    time.sleep(3)
    r = closes(f, "e-honest")
    if r is None:
        return
    buried_everywhere(f, *r, label="s14e")
    f.w.clean(f.name)
    f.w.stop()


def s14f(exe, work, rt):
    """(1) the root kickoff on chain first: the host's close is refused before any check (409 recovering) and, with
    --test-close-force-propose past that refusal, every member answers the check not ready with reason 5 (the
    chain): no proposal, nothing signed. (2) A fresh factory: the close signed and held by all four parties while
    the chain server refuses every spend of the funding; the root kickoff mined; then the close sent: the node
    refuses it (input spent) and every party records it Dead at the kickoff's depth B."""
    f = Factory(exe, work, rt, "S14f")
    if not f.ok:
        return
    tag = f.w.terms.tag
    root = f.tree[0]
    if not sh.publish(rt, root, "%s(1): the root kickoff (the tree's own bytes, m1's first step) is sent and" % f.name):
        return
    if not f.start() or not everyone_approves(f):
        return
    time.sleep(5)
    st, err = close(f.h, f.scope)
    check((st, err) == ("409", "recovering"), "%s(1): the host refuses its own close: the tree is on chain, its "
          "recovery begun (409 recovering; got %s %s)" % (f.name, st, err))
    check(f.h.count(r"close-check scope=") == 0, "%s(1): no check was sent" % f.name)
    f.h.stop()
    f.h = f.w.host(*TICK, "--test-close-force-propose")
    check(started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None,
          "%s(1): the host restarts with --test-close-force-propose" % f.name)
    mark = f.h.mark()
    st, err = close(f.h, f.scope)
    check(st == "202", "%s(1): forced past its own refusal, the host sends the check (%s %s)" % (f.name, st, err))
    check(f.h.wait_for(r"close-cancel scope=%s reason=1" % tag, timeout=60, start=mark) is not None,
          "%s(1): the host cancels the check (reason 1: not every member ready)" % f.name)
    for n in NAMES:
        check(f.ms[n].wait_for(r"close-answer not-ready scope=%s reason=5" % tag, timeout=30) is not None,
              "%s(1): %s answers not ready with reason 5 (the tree's own transaction on chain)" % (f.name, n))
    time.sleep(3)
    check(f.h.count(r"close-propose ", mark) == 0 and
          all(p.count(r"close-held ") == 0 for p in [f.h] + list(f.ms.values())),
          "%s(1): no proposal, nothing signed or held by anyone" % f.name)
    rt.mine(B + 1)
    time.sleep(5)
    check(sh.spender(rt, f.ftxid, f.fvout) == root["txid"], "%s(1): the funding's one spender is the root kickoff" % f.name)
    check(all(p.count(r"close-buried ") == 0 for p in [f.h] + list(f.ms.values())), "%s(1): nobody records a close buried" % f.name)
    f.w.clean(f.name + "(1)")
    f.w.stop()

    # (2) the close signed and held; the root kickoff wins the race
    f = Factory(exe, work, rt, "S14f2")
    if not f.ok or not f.start() or not everyone_approves(f):
        return
    tag, root = f.w.terms.tag, f.tree[0]
    rt.shim.refuse_spend(f.ftxid, f.fvout)
    marks = {p.name: p.mark() for p in [f.h] + list(f.ms.values())}
    st, err = close(f.h, f.scope)
    check(st == "202", "%s: the host's close is taken (%s %s)" % (f.name, st, err))
    held = {}
    for p in [f.h] + list(f.ms.values()):
        ok = p.wait_for(r"close-held scope=%s amount=" % tag, timeout=90, start=marks[p.name]) is not None
        q = p.find(r"broadcast-queued id=\d+ txid=([0-9a-f]{64})", marks[p.name])[1] if ok else None
        held[p.name] = q.group(1) if q else None
        check(ok and held[p.name] is not None, "%s: %s holds the signed close (%s)" % (f.name, p.name, held[p.name]))
    txids = set(held.values())
    check(len(txids) == 1 and None not in txids, "%s: the four parties hold the same close" % f.name)
    close_txid = txids.pop() if len(txids) == 1 else None
    check(f.spender() is None, "%s: the chain server kept every send of the close off the node" % f.name)
    if not sh.publish(rt, root, "%s: m1's root kickoff is sent first and" % f.name):
        return
    rt.shim.unrefuse_spend()
    rt.mine(B + 1)
    for p in [f.h] + list(f.ms.values()):
        check(p.wait_for(r"close-dead scope=%s amount=0" % tag, timeout=120, start=marks[p.name]) is not None,
              "%s: %s records the close Dead at the kickoff's depth B" % (f.name, p.name))
    check(sh.spender(rt, f.ftxid, f.fvout) == root["txid"], "%s: the funding's one spender is the root kickoff" % f.name)
    if close_txid:
        try:
            rt.cli("getrawtransaction", close_txid)
            known = True
        except RuntimeError:
            known = False
        check(not known, "%s: the close %s never reached the chain or the node's mempool" % (f.name, close_txid))
    check(all(p.count(r"close-buried ") == 0 for p in [f.h] + list(f.ms.values())), "%s: nobody records a close buried" % f.name)
    check(all(p.count(r"close-exit-ended ") == 0 for p in [f.h] + list(f.ms.values())),
          "%s: no party ends its exit by the close" % f.name)
    f.w.clean(f.name)
    f.w.stop()


def s14g(exe, work, rt):
    """(1) The close mined to depth B - 1, its block invalidated (the close back in the mempool), mined again: no
    party records it buried before depth B of the second mining, then exactly one burial each; S14a's ledger.
    (2) A fresh factory: the close mined to depth B - 1, then replaced: its block invalidated and a block holding
    the root kickoff mined in its place, the close kept off the node from then on (the chain server refuses every
    spend of the funding), the kickoff buried: every party records the close Dead, none buried, none ended."""
    f = Factory(exe, work, rt, "S14g")
    if not f.ok or not f.start() or not everyone_approves(f):
        return
    tag = f.w.terms.tag
    r = closes(f, "g1")
    if r is None:
        return
    txid = r[0]
    parties = [f.h] + list(f.ms.values())
    check(sh.wait(lambda: all(broadcast_by(p, txid) for p in parties), 60), "%s(1): every party sent the close" % f.name)
    first = rt.mine(1)[0]
    rt.mine(B - 2)
    time.sleep(8)
    check(sh.confirmations(rt, txid) == B - 1 and all(p.count(r"close-buried ") == 0 for p in parties),
          "%s(1): at depth B - 1 nobody records the close buried" % f.name)
    rt.cli("invalidateblock", first)
    check(sh.wait(lambda: txid in rt.cli("getrawmempool"), 30), "%s(1): its block invalidated, the close is back in the "
          "mempool" % f.name)
    rt.mine(B - 1)
    time.sleep(8)
    check(all(p.count(r"close-buried ") == 0 for p in parties),
          "%s(1): mined again to depth B - 1: still nobody records it buried" % f.name)
    buried_everywhere(f, *r, label="s14g1")
    for p in parties:
        check(p.count(r"close-buried scope=%s" % tag) == 1 and p.count(r"close-exit-ended scope=%s" % tag) <= 1,
              "%s(1): %s records exactly one burial" % (f.name, p.name))
    f.w.clean(f.name + "(1)")
    f.w.stop()

    f = Factory(exe, work, rt, "S14g2")
    if not f.ok or not f.start() or not everyone_approves(f):
        return
    tag, root = f.w.terms.tag, f.tree[0]
    parties = [f.h] + list(f.ms.values())
    r = closes(f, "g2")
    if r is None:
        return
    txid = r[0]
    first = rt.mine(1)[0]
    rt.mine(B - 2)
    time.sleep(5)
    check(sh.confirmations(rt, txid) == B - 1 and all(p.count(r"close-buried ") == 0 for p in parties),
          "%s: the close at depth B - 1, nobody records it buried" % f.name)
    rt.shim.refuse_spend(f.ftxid, f.fvout)
    rt.cli("invalidateblock", first)
    # the longer chain: a block holding the root kickoff where the close's was, then B + 1 more
    rt.cli("generateblock", rt.miner, json.dumps([root["tx"]]))
    check(txid not in rt.cli("getrawmempool"), "%s: the kickoff's block took the close out of the mempool" % f.name)
    rt.mine(B + 1)
    for p in parties:
        check(p.wait_for(r"close-dead scope=%s amount=0" % tag, timeout=120) is not None,
              "%s: %s records the close Dead" % (f.name, p.name))
    check(sh.spender(rt, f.ftxid, f.fvout) == root["txid"], "%s: the funding's one spender is the root kickoff" % f.name)
    check(all(p.count(r"close-buried ") == 0 and p.count(r"close-exit-ended ") == 0 for p in parties),
          "%s: nobody records the close buried, nobody ends its exit by it" % f.name)
    rt.shim.unrefuse_spend()
    f.w.clean(f.name)
    f.w.stop()


CASES = {"s14a": s14a, "s14b": s14b, "s14c": s14c, "s14c2": s14c2, "s14d": s14d, "s14e": s14e, "s14f": s14f, "s14g": s14g}


def main():
    exe, work, case = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3]
    bindir = sys.argv[4] if len(sys.argv) > 4 and sys.argv[4] else os.environ.get("GZ_BITCOIN_BIN", "")
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind (give BITCOIN_BIN_DIR or GZ_BITCOIN_BIN)")
        return 77
    if case not in CASES:
        print("unknown case %s" % case)
        return 2
    os.makedirs(work, exist_ok=True)
    rt = slice1.Regtest(bindir, work)
    try:
        CASES[case](exe, work, rt)
    finally:
        rt.stop()
    return check.result("program_slice15_%s" % case, work)


if __name__ == "__main__":
    sys.exit(main())
