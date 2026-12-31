#!/usr/bin/env python3
"""HH-24, reorganisations fed to strip a penalty, and HH-25, unconfirmed revoked commitments flooded to starve
a confirmed breach (docs/design-2026-12/THREAT-MODEL-2.md 5.2; spec/channel.md 10.3b rules 7 and 8; the reviews
of #423, M-2 and M-1). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final
answers.

    python3 -I hh_resend.py PATH_TO_GAZPACHO_TEST WORK_DIR reorg|flood

The folder is made as hh_spender.py makes it (a host and a member with no key store, --no-chain, test commands:
the test speaks for the chain with "tip H", "chain-spend OUTPOINT VOUT SPENDER CONFIRMATIONS" and
"chain-unspend OUTPOINT VOUT WAS"), with five update_fee rounds: the host's commitments 0 to 4 are revoked (R0 to
R4), its commitment 5 is the latest. Each case runs on its own copy of the member's folder, the host stopped.
What is asserted is how many penalties the member sends at which tip (which ones, and in which order, the node's
test asserts: test_node_lobby, test_breach_resend and test_breach_order).

  reorg (HH-24a)
    strip     the member's penalty confirms and rests; a reorganisation takes it out of the chain and the
              mempools (the outpoint reported unspent): it is sent again at the next tip and at every tip after.
              The host does it again at every depth below the burial: sent again each time. A confirmation
              withdrawn by a report at 0 confirmations does the same.
    commit    the revoked commitment itself reorganised out (ONE report: the channel output unspent again):
              the breach stays recorded and watched, the penalty that rested is sent at every tip, and is
              answered when the commitment is back; a watch asked again voids what was told before it.
    restart   a stop and a start while the penalty rests, the chain silent: sent at the next tip.
    buried    six deep the penalty is final: a later "unspent" sends nothing.
  flood (HH-25a)
    fifth     R0 to R3 named unconfirmed take every place the channel records; then R4 CONFIRMS. Its penalty
              is sent at every tip beside the others and its to_local is watched; no recorded breach is
              dropped; weaker reports (R4 back at 0 confirmations, a made-up spender) change nothing.
    restart   a stop and a start: the four recorded come back from the journal; the chain's first answer on
              the channel output (R4, two deep) brings R4's penalty back to every tip.
    final     R4 six deep: the others are dropped and R4 is the breach recorded.

Exit 0 when every assert holds, 1 otherwise. Standard library only."""
import os
import shutil
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "program"))
sys.path.insert(0, HERE)
import composite as C  # noqa: E402
from gzp_harness import Proc, cmd, kill_all  # noqa: E402
from hh_spender import BURY, MADE_UP, STRANGER, WAIT, World, breaches_recorded, check  # noqa: E402

FUND = 300000
RATES = (150, 200, 150, 200, 150)   # five update_fee rounds: the host's commitments 0 to 4 are revoked
PLACES = 4                          # core/node/internal.h CHP_BREACHES


def setup(w):
    """hh_spender.py's folder with len(RATES) revoked host commitments."""
    hfolder = os.path.join(w.work, "host")
    hc = Proc("host", [w.tst, "--data-dir", hfolder, "--role", "host", "--listen", "127.0.0.1:0", "--name", "hosthh24",
                       "--no-chain", "--no-interface", "--test-commands"], w.logs, stdin=True)
    w.procs.append(hc)
    hk = hc.wait_for(r"host key=([0-9a-f]{66})", timeout=WAIT)
    lp = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)", timeout=WAIT)
    if not check(hk is not None and lp is not None, "the host starts"):
        return False
    w.hkey, w.port = hk.group(1), lp.group(1)
    mc = w.member("member", w.folder)
    if not check(mc.wait_for(r"connected peer=", timeout=WAIT) is not None, "the member (no key store) connects"):
        return False
    scope, index, cc = bytes([0x4a]) * 32, struct.pack(">I", 3), struct.pack(">I", 9)

    def keys(p, role):
        mark = p.mark()
        p.send(cmd(C.CH_KEYS, (12, scope), (14, index), (16, cc)))
        m = p.wait_for(r"node-log (chan-keys role=%s .*)" % role, start=mark, timeout=WAIT)
        return C.fields(m.group(1)) if m else None

    def bp(k):
        return bytes.fromhex(k["rev"] + k["pay"] + k["del"] + k["htlc"] + k["anchor"])

    hkf, mkf = keys(hc, "host"), keys(mc, "member")
    if not check(hkf is not None and mkf is not None, "both sides give their channel keys"):
        return False
    mkey = mc.wait_for(r"member key=([0-9a-f]{66})", timeout=WAIT).group(1)
    mark = mc.mark()
    mc.send(cmd(C.SET_CONDITIONS, (12, struct.pack(">BHQIIIHBB", 0, 0, 0, C.FEE_CAP, 0, 0, 0, 0, 0)),
                (14, struct.pack(">I", 0))))
    check(mc.wait_for(r"command-result .*status=200", start=mark, timeout=WAIT) is not None,
          "the member saves conditions with a fee cap")
    mm, hm = mc.mark(), hc.mark()
    mc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(w.hkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(hkf["factory"])), (22, bp(hkf)), (30, struct.pack(">Q", FUND))))
    mo = mc.wait_for(r"node-log chan-opened channel=(\w+) role=member funding=(\w+):0", start=mm, timeout=WAIT)
    hc.send(cmd(C.CH_OPEN, (12, bytes.fromhex(mkey)), (14, scope), (16, index), (18, cc),
                (20, bytes.fromhex(mkf["factory"])), (22, bp(mkf)), (24, bytes.fromhex(mkf["K"])),
                (26, bytes.fromhex(mkf["payout"])), (30, struct.pack(">Q", FUND))))
    if not check(mo is not None, "the channel opens"):
        return False
    w.chan, w.funding = mo.group(1), mo.group(2)
    w.revoked = []
    for n, rate in enumerate(RATES):
        ho = hc.wait_for(r"node-log chan-own channel=%s n=%d txid=" % (w.chan, n), start=hm, timeout=WAIT)
        if not check(ho is not None, "the host's own commitment %d is complete" % n):
            return False
        mm = mc.mark()
        hc.send(cmd(C.CH_FEE, (12, bytes.fromhex(w.chan)), (14, struct.pack(">I", rate))))
        rv = mc.wait_for(r"node-log chan-revoked channel=%s n=%d txid=(\w+) penalties=(\d+)" % (w.chan, n), start=mm,
                         timeout=WAIT)
        if not check(rv is not None, "update_fee %d: the member holds the revocation of the host's commitment %d"
                     % (rate, n)):
            return False
        w.revoked.append(rv.group(1))
    lt = mc.wait_for(r"node-log chan-signed-other channel=%s n=%d txid=(\w+)" % (w.chan, len(RATES)), timeout=WAIT)
    if not check(lt is not None and len(set(w.revoked)) == len(RATES),
                 "the host's commitment %d is signed, the latest; %d different revoked commitments"
                 % (len(RATES), len(RATES))):
        return False
    time.sleep(0.5)
    return check(mc.stop(timeout=WAIT) is not None and hc.stop(timeout=WAIT) is not None,
                 "the member and the host stop by themselves, never killed mid-write")


def unspent(w, p, txid, vout, was):
    """The outpoint (txid in display order) reported unspent again: `was` (internal order) left."""
    mark = p.mark()
    p.send("chain-unspend %s %d %s" % (C.internal(txid), vout, was))
    w.sync(p)
    return mark


def case_reorg(w):
    """HH-24a: reorganisations fed to strip a penalty that rested on its own confirmation."""
    path = w.copy("reorg")
    p = w.start("member-reorg", path)
    if p is None:
        return
    r0 = w.revoked[0]
    w.tips(p, [1000])
    pen = w.breach(p, r0, 1, "strip")
    if pen is None:
        return
    txid, vout, rungs = pen
    own = C.internal(txid)
    h = 1001
    check(w.tips(p, [h]) == [rungs], "strip: the penalty's %d rungs go out at the tip after the breach" % rungs)
    # the member's own rung confirms: the penalty rests; the host's reorganisation takes it out again
    for depth in range(1, BURY):
        w.out_spent(p, r0, vout, own, depth)
        rest = w.tips(p, [h + 1])
        mark = unspent(w, p, r0, vout, own)
        sent = w.tips(p, [h + 2, h + 3])
        h += 3
        check(rest == [0] and sent == [rungs, rungs] and
              p.count(r"node-log chan-penalty-unspent channel=%s" % w.chan, start=mark) == 1,
              "strip: the penalty %d deep rests (%s); reorganised out of the chain and the mempools it is sent "
              "again at the next tip and the one after (%s), and it is said" % (depth, rest, sent))
        check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0,
              "strip: ... nothing dropped, its input still watched")
    w.out_spent(p, r0, vout, own, 2)
    w.out_spent(p, r0, vout, own, 0)
    sent = w.tips(p, [h + 1])
    h += 1
    check(sent == [rungs], "strip: a confirmation withdrawn by a report at 0 confirmations: sent again (%s)" % sent)
    # the revoked commitment itself reorganised out, then back
    # (the chain view may never report the penalty's own input for a transaction it no longer knows: the ONE
    # report, the channel output unspent, must be enough; review of #427, b-1)
    w.out_spent(p, r0, vout, own, 1)
    mark = unspent(w, p, w.funding, 0, C.internal(r0))
    sent = w.tips(p, [h + 1, h + 2])
    h += 2
    check(w.dropped(p, mark) == 0 and w.unwatched(p, r0, vout, mark) == 0 and sent == [rungs, rungs] and
          breaches_recorded(w, path) == [r0] and
          p.count(r"node-log chan-penalty-unspent channel=%s" % w.chan, start=mark) == 1,
          "commit: the revoked commitment reorganised out, the channel output reported unspent and nothing else: "
          "the breach stays recorded and watched, the penalty that rested is sent at every tip (%s)" % sent)
    again = w.breach(p, r0, 1, "commit, the commitment back")
    sent = w.tips(p, [h + 1])
    h += 1
    check(again is not None and again[0] == txid and sent == [rungs],
          "commit: the commitment back one deep: the same penalty, sent at the next tip (%s)" % sent)
    # ... and a later depth report of the commitment asks the penalty's watch again: what the chain view told
    # before that request is void, the penalty is sent until its confirmation is told again (b-2)
    w.out_spent(p, r0, vout, own, 1)
    rest = w.tips(p, [h + 1])
    w.breach(p, r0, 2, "commit, two deep")
    sent = w.tips(p, [h + 2])
    h += 2
    check(rest == [0] and sent == [rungs],
          "commit: the penalty rests (%s); the commitment two deep, its watch asked again: sent until the chain "
          "view tells its confirmation again (%s)" % (rest, sent))
    # a stop and a start while the penalty rests
    w.out_spent(p, r0, vout, own, 3)
    rest = w.tips(p, [h + 1])
    h += 1
    check(rest == [0] and p.stop(timeout=WAIT) is not None, "restart: the penalty rests three deep; the member stops")
    p = w.start("member-reorg-2", path)
    if p is None:
        return
    w.sync(p)
    sent = w.tips(p, [h + 1, h + 2])
    h += 2
    check(sent == [rungs, rungs],
          "restart: after the start, the chain silent, the penalty is sent at every tip (%s): no confirmation is "
          "believed from before" % sent)
    # final at the burial depth
    mark = w.out_spent(p, r0, vout, own, BURY)
    done = p.count(r"node-log chan-penalty-done channel=%s target=0 by=" % w.chan, start=mark)
    mark = unspent(w, p, r0, vout, own)
    sent = w.tips(p, [h + 1])
    check(done == rungs and sent == [0] and p.count(r"node-log chan-penalty-unspent", start=mark) == 0,
          "buried: %d deep the penalty is final (each rung done); an \"unspent\" after it sends nothing (%s)"
          % (BURY, sent))
    check(p.count(r"node-error") == 0, "reorg: no node error")
    p.stop(timeout=WAIT)


def case_flood(w):
    """HH-25a: unconfirmed revoked commitments take every place, then another one confirms."""
    path = w.copy("flood")
    p = w.start("member-flood", path)
    if p is None:
        return
    w.tips(p, [1000])
    pens = []
    for n in range(PLACES):
        pens.append(w.breach(p, w.revoked[n], 0, "fifth, R%d unconfirmed" % n))
    if None in pens:
        return
    rungs = pens[0][2]
    sent = w.tips(p, [1001])
    check(sent == [PLACES * rungs] and breaches_recorded(w, path) == w.revoked[:PLACES],
          "fifth: %d unconfirmed revoked commitments are answered at the tip (%s) and recorded" % (PLACES, sent))
    r4 = w.revoked[PLACES]
    mark = p.mark()
    p4 = w.breach(p, r4, 1, "fifth, R%d one deep" % PLACES)
    if p4 is None:
        return
    check(p.count(r"node-log chan-breach-full channel=%s" % w.chan, start=mark) == 1 and
          breaches_recorded(w, path) == w.revoked[:PLACES] and w.dropped(p, mark) == 0,
          "fifth: the confirmed one takes no place from the %d recorded (said), none is dropped" % PLACES)
    check(p.count(r"watch-outpoint txid=%s vout=%d depth=%d" % (C.internal(r4), p4[1], BURY), start=mark) >= 1,
          "fifth: ... and its to_local is watched to the burial depth")
    check(p.count(r"node-log chan-unconfirmed-evicted", start=mark) == 0 and
          p.count(r"chan-retry-full|chan-watch-cap", start=mark) == 0 and
          all(w.unwatched(p, w.revoked[n], pens[n][1], mark) == 0 for n in range(PLACES)),
          "fifth: ... it has its room without taking any: nothing of the %d recorded gives way" % PLACES)
    heights = list(range(1002, 1009)) + [1050, 1143, 1144, 1200]
    sent = w.tips(p, heights)
    check(sent == [(PLACES + 1) * rungs] * len(heights),
          "fifth: the CONFIRMED breach's penalty is sent at every one of %d tips beside the others (%s)"
          % (len(heights), sent))
    # weaker reports change nothing
    w.funding_spent(p, C.internal(r4), 0)
    w.funding_spent(p, MADE_UP, 0)
    w.funding_spent(p, C.internal(w.revoked[0]), 0)
    sent = w.tips(p, [1201, 1202])
    check(sent == [(PLACES + 1) * rungs] * 2,
          "fifth: its confirmation withdrawn, a made-up spender, an unconfirmed one named again: still sent (%s)"
          % sent)
    mark = w.out_spent(p, r4, p4[1], STRANGER, 1)
    sent = w.tips(p, [1203])
    check(sent == [(PLACES + 1) * rungs] and p.count(r"chan-penalty-done", start=mark) == 0,
          "fifth: a stranger's spend of its to_local one deep ends nothing (%s)" % sent)
    check(p.stop(timeout=WAIT) is not None, "restart: the member stops")
    p = w.start("member-flood-2", path)
    if p is None:
        return
    w.sync(p)
    sent = w.tips(p, [1300])
    check(sent == [PLACES * rungs] and p.count(r"node-log chan-breach-resumed channel=%s" % w.chan) == PLACES,
          "restart: the %d recorded come back from the journal, the chain silent (%s)" % (PLACES, sent))
    w.breach(p, r4, 2, "restart, the chain's answer")
    sent = w.tips(p, [1301, 1302])
    check(sent == [(PLACES + 1) * rungs] * 2,
          "restart: the chain's first answer on the channel output (two deep) brings the confirmed breach's "
          "penalty back to every tip (%s)" % sent)
    mark = w.funding_spent(p, C.internal(r4), BURY)
    sent = w.tips(p, [1303, 1304])
    check(w.dropped(p, mark) == 1 and sent == [rungs, rungs] and breaches_recorded(w, path) == [r4] and
          w.unwatched(p, r4, p4[1], mark) == 0 and w.unwatched(p, w.revoked[0], pens[0][1], mark) == 1,
          "final: %d deep the others are dropped, the confirmed breach is the one recorded and still sent (%s)"
          % (BURY, sent))
    check(p.count(r"node-error") == 0, "flood: no node error")
    p.stop(timeout=WAIT)


GROUPS = {"reorg": ("hh24_penalty_reorg", case_reorg), "flood": ("hh25_breach_flood", case_flood)}


def main():
    if len(sys.argv) != 4 or sys.argv[3] not in GROUPS:
        sys.exit(__doc__)
    tst, work = (os.path.abspath(a) for a in sys.argv[1:3])
    name, fn = GROUPS[sys.argv[3]]
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        w = World(tst, work, logs, procs)
        if setup(w):
            fn(w)
    finally:
        kill_all(procs)
    return check.result(name, logs)


if __name__ == "__main__":
    sys.exit(main())
