#!/usr/bin/env python3
"""program_slice2 (docs/SLICE-2-PLAN.md SL2-E5, SL2-E4): payments member to
member through the host, a host and three members, each its own process
(tests/program/payments_harness.py). Built on tentative owner decisions
(2026-12-07); to be compared with the owner's final answers.

After every step, every channel's balance on both its ends equals the
ledger to the satoshi, the members hold what they held at the start in all,
and each party's journal (decoded with the engines' own structures) holds
the same balances; each payment's end (done, failed) is in the payer's
journal.

  1. One factory, three members, opening balances 9,000, 6,000 and 3,000
     sat (none above the 10,000 sat cap).
  2. Ten payments in mixed directions (m1 -> m2, m2 -> m3, m3 -> m1, and
     back), with a restart in the middle: after the fifth the host is killed
     (SIGKILL) and started again, and m2 is stopped and started again.
  3. A failed payment (SL2-E4 --test-final-cltv-short, R2-3): m1 pays m2
     with the final expiry one block short of the least the path takes
     (the payee's L8a since claim safety I-2: the host's H18 plus A); it is failed back
     (by the host, expiry_too_soon: D-sl2e45-2) and nothing moves on any
     end. m1 started again with the switch at 0 (the
     expiry exactly at L8a): the same amount is paid.
  4. (run right after 1) A payment refused before anything leaves: above
     the payer's balance (not_enough_balance); nothing moves.
  5. --test-kill-after-send (SL2-E4; SLICE-2-PLAN 4.2 "after a send"): m3,
     the payee, runs with fulfill:1. Paid by m1, it releases the secret: its
     release record (S4) is saved, its update_fulfill_htlc goes, and it exits
     70 at once. Its journal ends with the batch holding S4 (nothing written
     after the send). Started again without the switch, the payment
     completes and every end agrees.
  6. Every process stops cleanly; no node-error line anywhere.

The regtest form (CI only; skipped without bitcoind, exit 77): the same,
every process on a regtest chain of the test's own (--test-regtest
--chain-url, tools/esplora-regtest.py), a block mined before each payment
(but step 3's two, each at an exact edge).

Usage: slice2.py <gazpacho-test> <workdir> [--regtest [BITCOIN_BIN_DIR]]"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import payments_harness as H  # noqa: E402
from gzp_harness import Checks  # noqa: E402

check = Checks()
EXPIRY_TOO_SOON = 0x100e   # GZ_PAY_F_EXPIRY_TOO_SOON (gazpacho/payment.h), BOLT 4's expiry_too_soon
FORWARD_PREIMAGE = 0x0006000a   # the host's forward_preimage record (P4; gazpacho/payment.h)
REC_S4 = 0x10   # GZ_CHE_REC_S4 (gazpacho/channel_engine.h): the batch holds the release record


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
    f = H.Factory(exe, work, check, [("m1", 9000), ("m2", 6000), ("m3", 3000)], regtest=rt)
    try:
        run(f)
    finally:
        f.stop_all()
    return check.result("slice2" + (" (regtest)" if rt else ""), f.logs)


def run(f):
    # 1. the factory
    f.start(f.host)
    for m in f.members.values():
        f.start(m)
    if not f.open_channels():
        return
    f.check_money("opened")

    # 4 (run first, while m3 holds least): refused before anything leaves, above the payer's balance; m2 can
    # receive it (6,000 + 3,001 stays under the cap)
    big = f.ledger["m3"] + 1
    inv = f.invoice("m2", big)
    if inv:
        r, why = f.send("m3", inv, big)
        check(r is not None and r[0] == 409 and why == "not_enough_balance",
              "a payment above the payer's balance is refused, 409 not_enough_balance (%s, %s)" % (r, why))
    f.check_money("after the refused payment")

    # 2. ten payments, mixed directions, a restart in the middle
    plan = [("m1", "m2", 1000), ("m2", "m3", 1500), ("m3", "m1", 700), ("m1", "m3", 1200), ("m2", "m1", 400),
            ("m3", "m2", 900), ("m1", "m2", 300), ("m2", "m3", 2000), ("m3", "m1", 1100), ("m1", "m3", 250)]
    for i, (a, b, amt) in enumerate(plan):
        f.pay(a, b, amt)
        if i == 4:
            f.restart_host(kill=True)
            f.check_money("after the host's crash and restart")
            f.restart_member("m2")
            f.check_money("after m2's restart")
    f.no_errors("ten payments")

    # 3. a failed payment: the final expiry one block short of the payee's L8a (R2-3), then exactly at it
    f.restart_member("m1", extra=("--test-final-cltv-short", "1"))
    # The host fails it first: its own check of the outgoing expiry at the payee's L8a, its H18 delta plus
    # the release margin A (pay_forward.c, expiry_too_soon), before it reaches m2 [D-sl2e45-2]
    # Both at an exact edge: no block mined first in the regtest form, so payer, host and payee are at one tip
    f.pay("m1", "m2", 600, fails=True, fail_code=EXPIRY_TOO_SOON, mine=False)
    f.restart_member("m1", extra=("--test-final-cltv-short", "0"))
    f.pay("m1", "m2", 600, mine=False)
    f.restart_member("m1")

    # 5. the payee killed right after sending update_fulfill_htlc
    m3 = f.members["m3"]
    f.stop(m3)
    f.start(m3, ("--test-kill-after-send", "fulfill:1"))
    inv = f.invoice("m3", 800)
    if inv:
        r, why = f.send("m1", inv, 800)
        check(r is not None and r[0] == 202, "kill-after-send: m1 sends 800 to m3 (%s, %s)" % (r, why))
        hit = m3.proc.wait_for(r"test-kill after-send kind=1036 m=1 ", timeout=30)
        check(hit is not None, "kill-after-send: m3 passes its kill point after its first update_fulfill_htlc")
        code = m3.proc.exit_code(30)
        check(code == 70, "kill-after-send: m3 exits 70 (%s)" % code)
        k_at, x_at = m3.proc.find(r"test-kill after-send kind=1036")[0], m3.proc.find(r"test-kill exit kind=1036 m=1")[0]
        check(k_at is not None and x_at is not None and m3.proc.times[x_at] - m3.proc.times[k_at] < 1.5,
              "kill-after-send: m3 exits once its connection is closed, not at the 2 s bound (%s s)"
              % (round(m3.proc.times[x_at] - m3.proc.times[k_at], 3) if k_at is not None and x_at is not None else None))
        # The runner saves a step's batches before any of its sends (S3 with S4, then S1 for the
        # commitment that removes the payment); the kill lands after the fulfil, so the journal holds the
        # release and none of what the host answered to it: no commitment crediting the 800 sat.
        recs = H.chan_records(f.dump(m3) or [], m3.chan)
        recs = [r for r in recs if r[0] == recs[-1][0]] if recs else []   # the killed run's
        check(any(r[1] & REC_S4 for r in recs),
              "kill-after-send: m3's journal holds the release (S4) of the killed run (%s)" % recs)
        check(recs and recs[-1][3] == f.ledger["m3"],
              "kill-after-send: nothing after the send is saved: m3's last record still holds %d sat, the 800 not "
              "credited (%s)" % (f.ledger["m3"], recs[-1:] if recs else None))
        # The fulfil reached the host before the exit (the connection was closed after its bytes were
        # written): the host has the secret on record (forward_preimage, S2-D4); and nothing m3 would have
        # sent after it did: the host never had m3's next commitment_signed (its own commitment is m3's).
        end, preimage, hrec = time.time() + 10, False, []
        while time.time() < end and not preimage:
            hl = f.dump(f.host) or []
            preimage = FORWARD_PREIMAGE in H.pay_record_types(hl)
            hrec = H.chan_records(hl, m3.chan)
            time.sleep(0.3)
        check(preimage, "kill-after-send: the host received the fulfil: its journal holds the secret (forward_preimage)")
        check(recs and hrec and hrec[-1][2] == recs[-1][2],
              "kill-after-send: nothing sent after the kill point: the host's own commitment is still %s (%s)"
              % (recs[-1][2] if recs else None, hrec[-1:] if hrec else None))
        f.start(m3)
        check(m3.proc.wait_for(r"node-log chan-resumed channel=%s " % m3.chan, timeout=30) is not None,
              "kill-after-send: m3 resumes its channel")
        state = f.pay_state("m1", inv, "done")
        check(state == "done", "kill-after-send: the payment completes after m3's restart (%s)" % state)
        f.ledger["m1"] -= 800
        f.ledger["m3"] += 800
        f.check_money("after the kill after a send and the payee's restart")

    # the check itself (SL2-E5): one satoshi altered anywhere, up or down, is seen
    live, jb = f.balances(), f.journal_balances()
    seen = []
    for n in f.ledger:
        for d in (1, -1):
            for what, view in (("ledger", None), ("member's end", 0), ("host's end", 1), ("member's journal", 0),
                               ("host's journal", 1)):
                led, lv, jr = dict(f.ledger), dict(live), dict(jb)
                if view is None:
                    led[n] += d
                elif "journal" in what:
                    t = list(jr[n]); t[view] += d; jr[n] = tuple(t)
                else:
                    t = list(lv[n]); t[view] += d; lv[n] = tuple(t)
                seen.append(bool(H.disagreements(led, f.total, lv, jr)))
    check(not H.disagreements(f.ledger, f.total, live, jb) and all(seen),
          "the money check sees one satoshi altered in the ledger, either end or either journal (%d of %d)"
          % (sum(seen), len(seen)))

    # 6. clean stops
    f.no_errors("the end")
    for p in f.parties():
        code = f.stop(p)
        check(code == 0, "%s stops cleanly (exit %s)" % (p.proc.name, code))
    jb = f.journal_balances()
    check(jb == f.wanted(), "every process stopped: every journal holds the ledger (%s, want %s)" % (jb, f.ledger))


if __name__ == "__main__":
    sys.exit(main())
