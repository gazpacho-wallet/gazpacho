#!/usr/bin/env python3
"""program_slice15_s14a ... s14f, s14c2 (spec/close.md 12.2, S14 in its Slice 1.5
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
  s14b  a member refuses: m2 declines; the host cancels with reason 1 and
        proposes nothing; no transaction spends the funding.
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
  s14d  a kill at the journal points: the host killed (SIGKILL) at once after
        its close_plan (HJ1) and after its signed close is held (HJ2/HJ3); m1
        killed after its signed close is held (MJ3). Each restarted at once:
        exactly one close txid is ever broadcast, it confirms, and every party
        records one burial; s14a's ledger exactly.
  s14e  a 1-sat underpay refused by every member: the host's records say m1
        is owed 1 sat and the close pays it nothing (--test-close-amount 1=1).
        Every member refuses (close-refused); no transaction. The host
        restarted without the switch then closes exactly as s14a.
  s14f  a close racing a unilateral step already on chain: the root kickoff
        (m1's first step, the tree's own bytes) is mined first; then the
        host's close. No close transaction is ever accepted: the funding's one
        spender is the root kickoff, and nobody records a close buried.
"""
import os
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


def s14d(exe, work, rt):
    f = Factory(exe, work, rt, "S14d")
    if not f.ok or not f.start() or not everyone_approves(f):
        return
    tag = f.w.terms.tag
    # HJ1: the host killed at once after its plan is saved (the proposal's batch).
    st, err = close(f.h, f.scope)
    check(st == "202", "%s HJ1: the host's check is sent (%s)" % (f.name, st))
    seen = f.h.wait_for(r"close-propose scope=%s" % tag, timeout=60)
    sh.kill9(f.h)
    check(seen is not None, "%s HJ1: the host proposed, then was killed" % f.name)
    f.h = f.w.host(*TICK)
    check(started(f.h) and f.h.wait_for(r"wallet-coins count=", timeout=60) is not None, "%s HJ1: the host restarts" % f.name)
    time.sleep(5)
    first = f.spender()
    if first is None:
        # the attempt died with the host: a new check closes
        time.sleep(3)
        r = closes(f, "d-HJ1")
    else:
        shape = close_tx(f, first)
        r = (first,) + (shape[0], shape[1], shape[2]) if shape else None
        check(r is not None, "%s HJ1: the close sent before the kill is the rules' close" % f.name)
    if r is None:
        return
    txid = r[0]
    # MJ3: m1 killed after it holds the signed close; restarted, it broadcasts the same txid, never another.
    check(sh.wait(lambda: f.ms["m1"].count(r"close-held ") > 0, 60), "%s MJ3: m1 holds the signed close" % f.name)
    sh.kill9(f.ms["m1"])
    mark_restart = 0
    f.ms["m1"] = f.w.member("m1", "--member-signing", "auto", *TICK)
    check(started(f.ms["m1"]), "%s MJ3: m1 restarts" % f.name)
    check(sh.wait(lambda: broadcast_by(f.ms["m1"], txid, mark_restart), 60),
          "%s MJ3: restarted, m1 broadcasts the held close again: the same txid %s" % (f.name, txid))
    # HJ3: the host killed with its close held and sent; restarted, the same txid only.
    sh.kill9(f.h)
    f.h = f.w.host(*TICK)
    check(started(f.h), "%s HJ3: the host restarts" % f.name)
    check(sh.wait(lambda: broadcast_by(f.h, txid), 60), "%s HJ3: the host sends the same close again" % f.name)
    check(f.spender() == txid, "%s: one close only spends the funding" % f.name)
    buried_everywhere(f, *r, label="s14d")
    for p in [f.h] + list(f.ms.values()):
        check(p.count(r"close-buried scope=%s" % tag) == 1, "%s: %s records exactly one burial in its run" % (f.name, p.name))
    f.w.clean(f.name)
    f.w.stop()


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
    f = Factory(exe, work, rt, "S14f")
    if not f.ok:
        return
    root = f.tree[0]
    if not sh.publish(rt, root, "%s: the root kickoff (the tree's own bytes, m1's first step) is sent and" % f.name):
        return
    if not f.start() or not everyone_approves(f):
        return
    time.sleep(5)
    st, err = close(f.h, f.scope)
    time.sleep(20)
    rt.mine(B + 1)
    time.sleep(10)
    check(f.spender() == root["txid"], "%s: the funding's one spender is the root kickoff (close %s %s)" % (f.name, st, err))
    check(all(p.count(r"close-buried ") == 0 for p in [f.h] + list(f.ms.values())),
          "%s: nobody records a close buried" % f.name)
    f.w.clean(f.name)
    f.w.stop()


CASES = {"s14a": s14a, "s14b": s14b, "s14c": s14c, "s14c2": s14c2, "s14d": s14d, "s14e": s14e, "s14f": s14f}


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
