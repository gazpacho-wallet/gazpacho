#!/usr/bin/env python3
"""J-1, the release journaled (CLAIM-SAFETY 9.7; spec/journal.md 9.2a), on the
real programs: a payer, the host and a payee, every channel past the gate
(--test-pay-live), no chain, as pay_live.py.

The payee is the member that releases. Every payment is far above the trim
line, so every release of the payee carries a claim ladder. Throughout, the
payee's journal must say, after any stop: each channel record with S4 has bit
0x40 and its release_ladder (0x00050020) just before it in the same batch,
for the payment it releases; the payee is paid exactly once per ladder; and
both ends of both channels agree, every sat accounted for.

1. A payment: the release batch holds [release_ladder, S4 with 0x40]; the
   ladder's fields are those of 9.2a (kind 1, the payment's hash, n, the
   index, L rungs of 1 to 384 bytes); the payee logs chan-ladder-saved and,
   at its next start, chan-ladder.
2. The crash matrix of the release: the payee stopped at each point of the
   release in turn: --test-crash-after-record 00050020 (the ladder's batch
   durable, the fulfil not sent), --test-kill-after-send fulfill:1 (the
   fulfil gone), then SIGKILL (--test-kill-at K) and a power cut
   (--test-power-cut-at K) before every storage write, sync and rename of a
   payee started anew and paid, K = 1, 2, ... until a run is paid without
   being stopped (the start's own calls, before the payee connects, FIRST at
   a time: journal_kill.py runs each of those; from the first run that
   connects, every STEP-th K: program_j1_release_full (slow) 4 and 1,
   program_j1_release 16 and 5). After each stop the payee starts again with no hook: the
   invariant above holds, and the payment arrives. The sweep must have
   stopped the payee both before the ladder's batch was durable and after it.
3. A failing journal write (--test-storage-fail-at K) and a failing sync
   (--test-sync-fail-at K) for every append and batch of a paid payee, K = 1,
   2, ...: the release goes ahead only with its ladder durable (the
   invariant), and the payment arrives once the payee is started again.
4. Replay: on copies of the payee's folder as it stood just before the
   release batch (its earlier batches appended again, --test-append-batch),
   the release batch appended unchanged starts (the control), and each of: a
   ladder alone in its batch, the S4 without its ladder (bit 0x40 kept), the
   two in the other order, the ladder twice before the S4, the release batch
   twice (a replay: corrupt, the payment already released), a rung byte
   flipped, a rung dropped, the rungs one byte short, another n, another
   index, another hash, another channel, stops the start as corrupt; an
   unknown kind (2) or unknown even field stops it with version_mismatch,
   naming the record; an unknown odd field is skipped. The S4 without its
   ladder and without bit 0x40 is what a build from before J-1 wrote (M-1 of
   J-1's read; second-opinion audit M-409-1): it is refused as that build's
   record, version_mismatch with the cause and the remedy named, never as
   corrupt and never with a restore; the journal's batches are the same
   before and after the refusal, and it stays refused with the later batches
   of the same payment settling appended (nothing is compacted). The whole
   journal, later batches included, starts (the read-only pass refuses no
   journal of this build). With GZ_J1_OLDER_EXE naming a gazpacho-test built
   from before J-1 (not in ctest: no such build is at hand there), that
   build then opens the refused folder: the remedy the message states.

Usage: j1_release.py <gazpacho-test> <workdir> [STEP [FIRST] | replay]   (default 1 and 4; step 3's sweeps always
take every K)"""
import os
import shutil
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import composite as C  # noqa: E402
from gzp_harness import Checks, Proc, cmd, dump_journal, kill_all, peer_id  # noqa: E402
from journal_sparse import enc_tlv, tlv  # noqa: E402

check = Checks()
FUND = 900000                      # the payer's opening balance: 150 payments; the sweeps take about 120
AMOUNT = 6000                      # far above the trim line, below UNPROTECTED_MAX (9,000 here): every release
                                   # carries a ladder and waits for no copy
EXPIRY_S = 3600                    # an invoice's
BLOCKS = 110                       # more than the blocks from a payment to its own expiry (98 here)
u64 = lambda v: struct.pack(">Q", v)  # noqa: E731
REC_J1 = 0x00050020                # spec/journal.md 9.2a release_ladder
REC_S4_TYPE = 0x0005000e           # chanpart.c rec_type: the channel record of a batch with S4
F_S4, F_J1 = 0x10, 0x40            # gazpacho/channel_engine.h GZ_CHE_REC_S4, GZ_CHE_REC_J1
EXIT_VERSION = 9                   # program/gzp.h GZP_EXIT_VERSION
CHAN_SNAP = set(range(0x00050006, 0x00050016, 2))
COARSE = 4                         # the sweeps' step through the start's own storage calls


def flags_of(f):
    return struct.unpack(">I", f[4])[0] if 4 in f and len(f[4]) == 4 else 0


def rungs(b):
    """Field 16's rungs, or None if they do not fill it exactly."""
    if not b:
        return None
    n, at, out = b[0], 1, []
    for _ in range(n):
        if at + 2 > len(b):
            return None
        ln = struct.unpack(">H", b[at:at + 2])[0]
        if not 1 <= ln <= 384 or at + 2 + ln > len(b):
            return None
        out.append(b[at + 2:at + 2 + ln])
        at += 2 + ln
    return out if at == len(b) and 1 <= n <= 80 else None


def enc_rungs(rs):
    return bytes([len(rs)]) + b"".join(struct.pack(">H", len(r)) + r for r in rs)


def ladders(journal):
    """(batches with a release, ladders, problems) of a journal: every S4 must carry bit 0x40 and its ladder just
    before it, of the same channel."""
    releases, lads, bad = 0, [], []
    for e in journal:
        if e[0] != "BTCH":
            continue
        recs = e[3]
        for i, (t, b) in enumerate(recs):
            if t == REC_J1:
                f = tlv(b)
                lads.append(f)
                nxt = tlv(recs[i + 1][1]) if i + 1 < len(recs) and recs[i + 1][0] in CHAN_SNAP else None
                if nxt is None or flags_of(nxt) & (F_S4 | F_J1) != F_S4 | F_J1 or nxt.get(2) != f.get(2):
                    bad.append("ladder at %d/%d not followed by its S4" % (e[1], e[2]))
            elif t in CHAN_SNAP and flags_of(tlv(b)) & F_S4:
                releases += 1
                prev = recs[i - 1][0] if i > 0 else None
                if not flags_of(tlv(b)) & F_J1 or prev != REC_J1:
                    bad.append("S4 at %d/%d without its ladder" % (e[1], e[2]))
    return releases, lads, bad


def main():
    exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    # "replay": steps 1 and 4 alone (the load's checks; the mutants of tests/node/mutants.d/j1.txt marked untested)
    step = 0 if sys.argv[3:4] == ["replay"] else int(sys.argv[3]) if len(sys.argv) > 3 else 1
    first = int(sys.argv[4]) if len(sys.argv) > 4 else COARSE
    shutil.rmtree(work, ignore_errors=True)
    logs = os.path.join(work, "logs")
    os.makedirs(logs)
    procs = []
    try:
        run(exe, work, logs, procs, step, first)
    finally:
        kill_all(procs)
    return check.result("j1_release", logs)


def run(exe, work, logs, procs, step, first=COARSE):
    common = ["--no-chain", "--no-interface", "--test-commands", "--test-pay-live", "--test-regtest"]
    clock = {"ahead": 0, "tip": 0, "sent": 0}   # the run's clock (program/runclock.h), the payer's tip: see room()
    hc = Proc("host", [exe, "--data-dir", os.path.join(work, "host"), "--role", "host", "--listen", "127.0.0.1:0",
                       "--name", "hostj1", "--test-clock-ahead", "0"] + common, logs, stdin=True)
    procs.append(hc)
    hkey = hc.wait_for(r"host key=([0-9a-f]{66})").group(1)
    port = hc.wait_for(r"listening address=127\.0\.0\.1:(\d+)").group(1)

    def member_args(folder, extra=()):
        return [exe, "--data-dir", os.path.join(work, folder), "--role", "member", "--name", folder] + common + \
            ["--reconnect-ms", "100", "--connect", "%s@127.0.0.1:%s" % (hkey, port),
             "--test-clock-ahead", str(clock["ahead"])] + list(extra)

    def member_proc(name, folder, extra=(), wait=True):
        p = Proc(name, member_args(folder, extra), logs, stdin=True)
        procs.append(p)
        if wait:
            check(p.wait_for(r"connected peer=%s" % peer_id(hkey), timeout=20) is not None, "%s connects" % name)
        return p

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
              "%s saves conditions" % name)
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

    pa = member_proc("payer", "payer")
    pb = member_proc("payee", "payee")
    ca = open_channel(pa, "payer", bytes([0x42]) * 32, 7, FUND)
    cb = open_channel(pb, "payee", bytes([0x42]) * 32, 8, 0)
    if not (ca and cb):
        return
    state = {"pa": pa, "pb": pb, "paid": 0}
    # the payee's folder at its channel's opening, for step 4
    pb.stop()
    shutil.copytree(os.path.join(work, "payee"), os.path.join(work, "payee-open"))
    state["pb"] = pb = member_proc("payee-0", "payee")

    def status(p, chan):
        mark = p.mark()
        try:
            p.send(cmd(C.CH_STATUS, (12, bytes.fromhex(chan))))
        except (BrokenPipeError, OSError):
            return {}
        m = p.wait_for(r"node-log (chan-status .*)", start=mark, timeout=10)
        C.wait_results(p, mark, 1)
        return C.fields(m.group(1)) if m else {}

    def balances():
        return (int(status(state["pa"], ca).get("member_balance", -1)), int(status(hc, ca).get("member_balance", -1)),
                int(status(state["pb"], cb).get("member_balance", -1)), int(status(hc, cb).get("member_balance", -1)))

    def settled(timeout=60):
        end, got = time.time() + timeout, None
        while time.time() < end:
            got = balances()
            if got[0] == got[1] and got[2] == got[3] and got[0] + got[2] == FUND:
                return got
            time.sleep(0.3)
        return got

    def call(p, code, *args):
        mark = p.mark()
        p.send(cmd(code, *args))
        r = C.wait_results(p, mark, 1)
        return mark, (r[0] if r else None)

    def room():
        """Called while the payee is stopped, before each payment of a sweep. The payer pays far more than the 16
        invoices it keeps on record (payment.md PM-4a): every 12, an hour passes for all three, so that the invoices
        have run out, and the payer is given a block past the payments' expiries. Not inside a run: a refused payment
        would have the payee save an invoice more than the sweep counts."""
        if clock["sent"] < 12:
            return
        clock["sent"] = 0
        clock["ahead"] += EXPIRY_S + 60
        clock["tip"] += BLOCKS
        for p in (state["pa"], hc):
            at = p.mark()
            p.send("clock-ahead %d" % clock["ahead"])
            check(p.wait_for(r"test-clock ahead=%d ok=1" % clock["ahead"], start=at, timeout=10) is not None,
                  "the clock %d s on" % clock["ahead"])
        state["pa"].send("tip %d" % clock["tip"])

    def ask(amount=AMOUNT):
        """Payment of `amount`, payer to payee, asked for; True once the payer has sent it."""
        end = time.time() + 60
        while True:
            im, r = call(state["pb"], C.PAY_INVOICE, (12, u64(amount)), (14, u64(EXPIRY_S)))
            if not state["pb"].wait_for(r"node-log pay-refused reason=host_offline", start=im, timeout=0.5) or \
                    time.time() > end:
                break
            time.sleep(0.5)
        dec = state["pb"].wait_for(r"node-log pay-test-invoice decoded=([0-9a-f]{342})", start=im, timeout=5)
        if not (r and r[0] == 201 and dec):
            return False
        inv = bytes.fromhex(dec.group(1))
        end = time.time() + 60
        while True:
            sm, r = call(state["pa"], C.PAY_SEND, (12, inv), (14, u64(10000)), (16, u64(amount)),
                         (18, u64(amount + 10)))
            if not state["pa"].wait_for(r"node-log pay-refused reason=host_offline", start=sm, timeout=0.5) or \
                    time.time() > end:
                break
            time.sleep(0.5)
        clock["sent"] += 1
        return r is not None and r[0] == 202

    def dump(folder):
        return dump_journal(os.path.join(work, folder), exe)

    def invariant(why, journal=None):
        """The payee stopped: its journal's releases each with their ladder, and the payee paid once per ladder."""
        rel, lads, bad = ladders(journal if journal is not None else dump("payee"))
        check(not bad, "%s: every release with its ladder, just before it (%s)" % (why, bad[:3]))
        check(rel == len(lads), "%s: as many ladders as releases (%d, %d)" % (why, len(lads), rel))
        return rel, lads

    # 1. one payment: the release batch
    now = settled()
    check(now == (FUND, FUND, 0, 0), "1: the opening balances (%s)" % (now,))
    pm = pb.mark()
    check(ask(), "1: the payer sends a payment")
    got = settled()
    check(got == (FUND - AMOUNT, FUND - AMOUNT, AMOUNT, AMOUNT), "1: paid exactly, all four ends (%s)" % (got,))
    m = pb.wait_for(r"node-log chan-ladder-saved channel=%s id=(\d+) n=(\d+) rungs=(\d+) top=([0-9a-f]{64})" % cb,
                    start=pm, timeout=10)
    check(m is not None and int(m.group(3)) >= 1, "1: the payee logs the ladder saved with the release")
    pb.stop()
    pre_rel = dump("payee")
    rel, lads, bad = ladders(pre_rel)
    check(rel == 1 and len(lads) == 1 and not bad, "1: one release, one ladder, just before it (%d, %d, %s)"
          % (rel, len(lads), bad))
    if lads:
        f = lads[0]
        rs = rungs(f.get(16, b""))
        check(set(f) == {2, 4, 6, 8, 10, 12, 14, 16} and f[4] == b"\x01" and len(f[2]) == 32 and len(f[6]) == 8 and
              len(f[8]) == 32 and len(f[10]) == 8 and len(f[12]) == 32 and len(f[14]) == 1 and rs is not None,
              "1: the ladder's fields are 9.2a's, kind 1, the rungs filling field 16 (%s)" % sorted(f))
        check(m is not None and rs is not None and int(m.group(3)) == len(rs) and
              int(m.group(2)) == int.from_bytes(f[10], "big") and int(m.group(1)) == int.from_bytes(f[6], "big"),
              "1: the log and the record agree (id, n, L)")
    state["pb"] = member_proc("payee-1", "payee")
    check(state["pb"].wait_for(r"node-log chan-ladder channel=%s id=\d+ n=\d+ rungs=\d+ top=[0-9a-f]{64}" % cb,
                               timeout=20) is not None, "1: the start reads the ladder back and logs it")
    state["paid"] = 1

    # 2 and 3. stops at each point of the release
    kinds = {}

    def stopped_run(name, hook, dies=None):
        """The payee started with `hook` and paid; it may stop. Then started with no hook: the invariant, and every
        payment arrived. Returns how the run ended: 'none' (paid, never stopped), 'early' (stopped before it was
        asked to pay), 'before' (stopped before this payment's ladder was durable), 'after' (after), 'refused' (a
        failed write: the node restarted from its storage and took no payment), 'restarted' (a failed write after the
        payment was asked: the node restarted from its storage, and was paid after)."""
        state["pb"].stop()
        room()
        state["pb"] = p = member_proc("payee-%s" % name, "payee", hook, wait=False)
        m = p.wait_for(r"connected peer=%s|test-kill before=\S+" % peer_id(hkey), timeout=30)
        asked = False
        if m is not None and m.group(0).startswith("connected"):
            try:
                asked = ask()
            except (BrokenPipeError, OSError):
                asked = False
        refused = False
        if not asked and p.p.poll() is None and m is not None and m.group(0).startswith("connected"):
            # alive and connected, and still no payment: a failed write the node refused on (it restarts from its
            # storage and takes no payment), or not a fault the hook made (the payer short of funds?)
            refused = p.wait_for(r"fatal why=storage-failed", timeout=0) is not None
        if refused:
            p.stop()
        elif not asked and p.p.poll() is None and m is not None and m.group(0).startswith("connected"):
            p.stop()
            check(False, "%s: the payment is asked for (the payer holds %s)" % (name, balances()[0]))
            return "error"
        code = p.exit_code(20) if (p.p.poll() is not None or not asked) and not refused else None
        if refused:
            alive = True
        elif code is None:
            end = time.time() + 30
            while time.time() < end and p.p.poll() is None:
                got = balances()
                if got[2] == AMOUNT * (state["paid"] + 1) and got[2] == got[3]:
                    break
                time.sleep(0.3)
            alive = p.p.poll() is None
            p.stop()
        else:
            alive = False
        jn = dump("payee")
        rel_stop, _ = invariant("%s (as stopped)" % name, jn)
        # a failed write (--test-storage-fail-at, --test-sync-fail-at): its batch's seq, the incarnation it ended
        # (the node restarts from its storage in the same process), and that incarnation's batches
        failed = p.wait_for(r"save-failed seq=(\d+)", timeout=0)
        ended = p.wait_for(r"fatal why=storage-failed incarnation=(\d+)", timeout=0)
        first = p.wait_for(r"ready incarnation=(\d+)", timeout=0)
        inc = int(ended.group(1)) if ended else (int(first.group(1)) if first else None)
        state["last"] = {"failed": int(failed.group(1)) if failed and ended else None,
                         "batches": {e[2]: tuple(t for t, _ in e[3]) for e in jn if e[0] == "BTCH" and e[1] == inc}}
        if refused:
            how = "refused"
            check(rel_stop == state["paid"], "%s: the failed write took no release (%d, %d)"
                  % (name, rel_stop, state["paid"]))
        else:
            how = "none" if alive else ("early" if not asked else ("after" if rel_stop > state["paid"] else "before"))
            if how == "none" and state["last"]["failed"] is not None:
                how = "restarted"
        if dies is not None:
            check(not alive, "%s: the payee stops at the hook" % name)
        state["pb"] = member_proc("payee-%s-again" % name, "payee")
        if asked or not alive:
            state["paid"] += 1 if asked else 0
        got = settled(90)
        check(got[0] == got[1] and got[2] == got[3] and got[2] == AMOUNT * state["paid"],
              "%s (%s): started again, the payment arrived exactly, both ends agree (%s, %d payments)"
              % (name, how, got, state["paid"]))
        state["pb"].stop()
        rel, lads = invariant("%s (after the start)" % name)
        check(rel == state["paid"], "%s: one release and one ladder per payment (%d, %d)" % (name, rel, state["paid"]))
        kinds.setdefault(hook[0] if hook else "", []).append(how)
        return how

    if step == 0:
        state["pb"].stop()
        replay(exe, work, logs, procs, member_args, pre_rel, cb)
        return
    # the named points: the ladder's batch durable (the fulfil not sent), then the fulfil gone
    how = stopped_run("crash-after-ladder", ["--test-crash-after-record", "%08x" % REC_J1], dies=True)
    check(how == "after", "2: stopped once the ladder's batch is durable (%s)" % how)
    how = stopped_run("kill-after-fulfil", ["--test-kill-after-send", "fulfill:1"], dies=True)
    check(how == "after", "2: stopped once the fulfil is gone, its ladder already durable (%s)" % how)

    def sweep(hook, limit, fine, jump):
        """K = 1, 2, ... until a run is paid unstopped. The start's own storage calls (stopped before the payee
        connects: 'early'; tests/program/journal_kill.py runs every one of them) are passed `jump` at a time;
        from the first run that connects, back `jump` and every `fine`-th K from there."""
        k, seen, coarse = 0, [], True
        state["runs"] = {}
        while k < limit:
            k += jump if coarse else fine
            how = stopped_run("%s-%d" % (hook.strip("-"), k), [hook, str(k)])
            print("sweep %s K=%d: %s" % (hook, k, how))
            seen.append(how)
            state["runs"][k] = dict(state["last"], how=how)
            if how == "error":
                break
            if coarse and how != "early":
                coarse = False
                k -= jump
                continue
            if how == "none":
                break
        return seen

    for hook in ("--test-kill-at", "--test-power-cut-at"):
        seen = sweep(hook, 400, step, first)
        check("none" in seen, "2 %s: the sweep reaches a run that is paid without a stop (%d runs)" % (hook, len(seen)))
        check("before" in seen and "after" in seen,
              "2 %s: the sweep stops the payee before the ladder's batch is durable and after (%s)"
              % (hook, sorted(set(seen))))
    for hook in ("--test-storage-fail-at", "--test-sync-fail-at"):
        seen = sweep(hook, 200, 1, COARSE)
        check("none" in seen, "3 %s: the sweep reaches a run with no fault left (%d runs)" % (hook, len(seen)))
        check("refused" in seen, "3 %s: a failed write takes no payment (%s)" % (hook, sorted(set(seen))))
        # the release batch's own write failed: the unstopped run's release is its R-th batch; run K = R failed at
        # seq R after the same R - 1 batches and was paid once after it. A failed append leaves no batch R: no
        # ladder, no release. A failed sync may leave batch R whole on the disk (written, its durability not
        # confirmed; nothing sent): then it is the clean run's release batch, ladder and release together.
        runs = state["runs"]
        clean = runs[max(runs)]
        rs = [q for q, ts in clean["batches"].items() if REC_J1 in ts]
        r = rs[0] if len(rs) == 1 else None
        hit = runs.get(r) if r is not None else None
        check(clean["how"] == "none" and r is not None and hit is not None and hit["failed"] == r and
              hit["how"] == "restarted" and
              all(hit["batches"].get(q) == clean["batches"].get(q) for q in range(1, r)) and
              not any(REC_J1 in ts for q, ts in hit["batches"].items() if q != r) and
              (hit["batches"].get(r) is None or
               (hook == "--test-sync-fail-at" and hit["batches"].get(r) == clean["batches"].get(r))),
              "3 %s: the release batch's write failed (K=%s): its ladder and release kept whole or neither, paid once "
              "after the restart (%s)"
              % (hook, r, None if hit is None else (hit["failed"], hit["how"], sorted(hit["batches"]))))

    # 4. replay
    state["pb"].stop()
    replay(exe, work, logs, procs, member_args, pre_rel, cb)


def replay(exe, work, logs, procs, member_args, journal, cb):
    """journal: the payee's journal after its first payment. The folder as it stood before the release batch is
    made by appending its batches but that one to a copy of the payee's opening (payee-open)."""
    src = os.path.join(work, "payee-open")
    batches = [e for e in journal if e[0] == "BTCH"]
    rel_at = [i for i, e in enumerate(batches) if any(t == REC_J1 for t, _ in e[3])]
    if not check(len(rel_at) == 1, "4: the release batch found (%s)" % rel_at):
        return
    rb = batches[rel_at[0]][3]
    base = os.path.join(work, "payee-base")
    if not check(os.path.isdir(src), "4: the payee's folder at its channel's opening was kept"):
        return
    shutil.rmtree(base, ignore_errors=True)
    shutil.copytree(src, base)
    have = len([e for e in dump_journal(base, exe) if e[0] == "BTCH"])
    for e in batches[have:rel_at[0]]:
        C.append_batch(os.path.join(base, "journal.standin"), e[3])
    i_j1 = [i for i, (t, _) in enumerate(rb) if t == REC_J1][0]
    j1 = tlv(rb[i_j1][1])
    s4 = rb[i_j1 + 1]
    rs = rungs(j1[16])

    def with_(**kw):
        g = dict(j1)
        for k, v in kw.items():
            g[int(k[1:])] = v
        return (REC_J1, enc_tlv(g))

    def flip(b, at):
        return b[:at] + bytes([b[at] ^ 1]) + b[at + 1:]

    s4f = tlv(s4[1])
    s4_noflag = (s4[0], enc_tlv({**s4f, 4: struct.pack(">I", flags_of(s4f) & ~F_J1)}))
    before, after = rb[:i_j1], rb[i_j1 + 2:]
    whole = list(rb)
    one = lambda *x: [before + list(x) + after]  # noqa: E731
    later = [e[3] for e in batches[rel_at[0] + 1:]]   # the payment's commitment round after the release, settling it
    check(len(later) > 0, "4: the journal holds batches after the release batch (%d)" % len(later))
    cases = [
        ("control", [whole], "start"),
        # the read-only pass follows every channel record of a whole journal of this build and refuses none
        ("control-settled", [whole] + later, "start"),
        ("ladder-alone", [[rb[i_j1]], before + [s4] + after], "corrupt"),
        ("s4-without-ladder", one(s4), "corrupt"),
        ("reordered", one(s4, rb[i_j1]), "corrupt"),
        ("ladder-twice", one(rb[i_j1], rb[i_j1], s4), "corrupt"),
        # a second ladder must not replace the first: a wrong one, then the right one, is refused too
        ("ladder-twice-other", one(with_(f10=u64(int.from_bytes(j1[10], "big") + 1)), rb[i_j1], s4), "corrupt"),
        # nothing between a ladder and its channel record: the batch's next record moved between them
        ("between", [before + [rb[i_j1]] + after[:1] + [s4] + after[1:]] if after else [], "corrupt"),
        ("replayed", [whole, whole], "corrupt"),
        ("rung-byte", one(with_(f16=enc_rungs([flip(rs[0], len(rs[0]) // 2)] + rs[1:])), s4), "corrupt"),
        ("rung-sig", one(with_(f16=enc_rungs(rs[:-1] + [flip(rs[-1], 100)])), s4), "corrupt"),
        ("rung-dropped", one(with_(f16=enc_rungs(rs[:-1])), s4), "corrupt"),
        ("rungs-short", one(with_(f16=j1[16][:-1]), s4), "corrupt"),
        ("other-n", one(with_(f10=u64(int.from_bytes(j1[10], "big") + 1)), s4), "corrupt"),
        ("other-index", one(with_(f14=bytes([j1[14][0] + 1])), s4), "corrupt"),
        ("other-hash", one(with_(f8=flip(j1[8], 0)), s4), "corrupt"),
        ("other-channel", one(with_(f2=flip(j1[2], 31)), s4), "corrupt"),
        ("kind-2", one(with_(f4=b"\x02"), s4), "version"),
        ("even", one((REC_J1, enc_tlv({**j1, 20: b"\x01"})), s4), "version"),
        ("odd", one((REC_J1, enc_tlv({**j1, 19: b"\x01"})), s4), "start"),
        # M-1: no ladder and no bit 0x40 is no release of this build's: an older build's record, said so (audit
        # M-409-1). Kills j1-m1-no-ladder, j1-older-pass, j1-older-note, j1-older-load
        ("before-j1", one(s4_noflag), "older"),
        # refused for good: the same journal once the payment has settled
        ("before-j1-settled", one(s4_noflag) + later, "older"),
        # only that shape: with a ladder before it, an unflagged S4 is no build's. Kills j1-older-after-ladder
        ("ladder-then-unflagged", one(rb[i_j1], s4_noflag), "corrupt"),
    ]
    older_exe = os.environ.get("GZ_J1_OLDER_EXE")
    for why, add, want in cases:
        folder = "payee-r-%s" % why
        dst = os.path.join(work, folder)
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(base, dst)
        for b in add:
            C.append_batch(os.path.join(dst, "journal.standin"), b)
        # what the journal holds before the start (read while no program has the folder)
        held = [e for e in dump_journal(dst, exe) if e[0] == "BTCH"] if want == "older" else None
        p = Proc(folder, member_args(folder), logs, stdin=True)
        procs.append(p)
        if want == "start":
            ok = p.wait_for(r"start steps=\d+", timeout=30) is not None and \
                p.find(r"chan-resumed")[0] is not None and p.find(r"start-storage-corrupt")[0] is None
            check(ok, "4 %s: loads and the start finishes" % why)
            lad = p.find(r"node-log chan-ladder channel=%s " % cb)[0]
            check(lad is not None, "4 %s: the ladder logged at the start" % why)
        elif want == "corrupt":
            m = p.wait_for(r"node-error engine=0x[0-9a-f]{4} status=corrupt", timeout=30)
            check(m is not None and p.wait_for(r"start-storage-corrupt", timeout=10) is not None,
                  "4 %s: the start stops as corrupt" % why)
            check(p.find(r"ready incarnation|start-version-mismatch|chan-resumed")[0] is None,
                  "4 %s: not ready, not a version mismatch, nothing resumed" % why)
        elif want == "older":
            m = p.wait_for(r"start-version-mismatch record=0x%08x field=4 " % s4[0], timeout=30)
            cause = p.wait_for(r"start-version-older-build cause=release-without-ladder record=0x%08x" % s4[0],
                               timeout=10)
            said = p.wait_for(r"written by an older build of Gazpacho.*It is not damaged.*do NOT restore.*"
                              r"Open this wallet with the build that wrote it.*first close the channels or leave "
                              r"the factory with that build", timeout=10)
            code = p.stop(30)
            check(m is not None and cause is not None and code == EXIT_VERSION,
                  "4 %s: version_mismatch naming the channel record, its flags and the cause, exit %d (%s)"
                  % (why, EXIT_VERSION, code))
            check(p.find(r"version-scan status=")[0] is not None,
                  "4 %s: found in the read-only pass, before anything the journal feeds is written" % why)
            check(said is not None, "4 %s: the person is told the cause and the remedy that costs no funds" % why)
            check(p.find(r"start-storage-corrupt|status=corrupt|restore-|ready incarnation|chan-resumed|"
                         r"penalty-file-written")[0] is None,
                  "4 %s: not corrupt, no restore, not ready, nothing resumed" % why)
            now = [e for e in dump_journal(dst, exe) if e[0] == "BTCH"]
            check(now == held and len(now) > 0,
                  "4 %s: the journal's batches are the same after the refusal (%d, %d)" % (why, len(held), len(now)))
            # refused again at the next start, the same way, nothing changed in between
            p2 = Proc(folder + "-again", member_args(folder), logs, stdin=True)
            procs.append(p2)
            m2 = p2.wait_for(r"start-version-older-build cause=release-without-ladder", timeout=30)
            check(m2 is not None and p2.stop(30) == EXIT_VERSION, "4 %s: refused the same way at the next start" % why)
            if older_exe:
                # the remedy: the build that wrote such a journal opens the folder this build refused
                p3 = Proc(folder + "-older", [os.path.abspath(older_exe)] + member_args(folder)[1:], logs, stdin=True)
                procs.append(p3)
                ok = p3.wait_for(r"start steps=\d+", timeout=30) is not None and \
                    p3.find(r"chan-resumed")[0] is not None and \
                    p3.find(r"start-storage-corrupt|start-version-mismatch")[0] is None
                check(ok, "4 %s: the older build opens the refused folder and resumes its channel" % why)
                p3.stop(30)
            else:
                print("4 %s: GZ_J1_OLDER_EXE not set: the older build's start of the refused folder not run" % why)
        else:
            m = p.wait_for(r"start-version-mismatch record=0x%08x field=(\d+) " % REC_J1, timeout=30)
            code = p.stop(30)
            check(m is not None and code == EXIT_VERSION and m.group(1) == ("4" if why == "kind-2" else "20"),
                  "4 %s: version_mismatch naming the record and field, exit %d (%s, %s)"
                  % (why, EXIT_VERSION, m.group(1) if m else None, code))
        p.stop()
        shutil.rmtree(dst, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
