#!/usr/bin/env python3
"""HH-12, the withheld fulfil (THREAT-MODEL-2 5.2, HH-12; CLAIM-SAFETY.md; PR #354's
window D and claim ladder; CLAIM-FLOOR.md's floor). Built on tentative owner
decisions (2026-12-07); to be compared with the owner's final answers. REGTEST ONLY.

The member releases the preimage of an incoming payment p (update_fulfil_htlc).
The host never signs the commitment that settles it, never revokes, and closes
with its last commitment, which still carries the HTLC, just before a fee
stretch that the fee-market driver (feemarket.py) makes on regtest. The host's
HTLC-timeout carries nSequence D (CE-1), so for D blocks only the member can
spend the output: the member's wallet or tower broadcasts the claim ladder
(CE-4: rung j valid from the commitment's confirmation cc plus 1 + 2j, fee
f_j, each replacing the one below), and the market decides which rung wins.

    hh_claim.py oracle                       the independent oracle's self-check
                                             (no node; the numbers #354 publishes)
    hh_claim.py case GAZPACHO_TEST DRIVER WORK [BITCOIN_BIN_DIR]
                                             the case; DRIVER is the test build's
                                             claim driver, or "none"

Expected red (rule 7): until the features below are on main the case prints
"EXPECTED-RED HH-12: ..." with what is missing and exits 0, and ctest passes it
only on that line (PASS_REGULAR_EXPRESSION), so a crash, a wrong reason or an
unexpected pass all fail. The feature PR that brings the last piece removes the
case from tests/hostile/expected-red.txt and the ctest's pass expression in
the same PR (the hostile-first rule, docs/TESTING.md).

Features it needs (each named in expected-red.txt):
  F1 #354  window D on the host's HTLC-timeout (CE-1), the ladder (CE-4), the
           signer checks (SG-1, SG-2)
  F2       the hold: no path publishes the member's own commitment (CE-3)
  F3       the member's (or tower's) ladder broadcaster: each rung at its lock
  F4       the floor p_min and the unprotected budget at release (CLAIM-FLOOR 2.2; L6)
  F5       the design-2 channel on regtest through the program, and switch
           P6q --test-withhold-fulfil (test build only): the host takes the
           preimage, never sends commitment_signed nor revoke_and_ack for it,
           and force-closes at the height the case names
"""
import math
import os
import sys
from fractions import Fraction

HERE = os.path.dirname(os.path.abspath(__file__))

# -- the numbers the oracle takes from the documents, not from the code ----------
V = 152                    # vB: one claim rung (#354, V-CH-15)
KEEP = 330                 # the top rung's fee is p - 330 (#354: GZ_CH_CLAIM_KEEP)
ANCHOR = 330               # the HTLC output is p + 330 (the host-funded keyed anchor)
START = Fraction(11, 100)  # sat/vB, rung 0's rate (C542)
STEP_RATE = Fraction(1, 10)   # sat/vB: every rung at least the one below plus 0.1 x V
D_DEFAULT = 144            # window D [TENTATIVE] (#354 D-claim1-1)
P_MIN = 50000              # the coinless floor, factory life <= 30 days (CLAIM-FLOOR 2.2)
UNPROTECTED_CAP = 10000    # UNPROTECTED_MAX = min(1% of the channel, 10,000) (L6)


def ceil_frac(x):
    return -((-x.numerator) // x.denominator)


def ladder(p, d=D_DEFAULT, v=V):
    """[(fee, lock)] of the claim ladder for payment p: f_j = max(ceil(0.11 x 1.5^j x V),
    f_{j-1} + ceil(0.1 x V)); a rung within one step of the top is left out; the top pays p - 330.
    Lock 1 + 2j, or compressed so the top matures by D/2 when the ladder is too long."""
    top, step = p - KEEP, ceil_frac(STEP_RATE * v)
    if top < step:
        return []
    fees, f, j = [], 0, 0
    while True:
        want = ceil_frac(START * Fraction(3, 2) ** j * v)
        if j > 0:
            want = max(want, f + step)
        if want > top or top - want < step:
            break
        fees.append(want)
        f, j = want, j + 1
    fees.append(top)
    n, half = len(fees), d // 2
    if n == 1 or 1 + 2 * (n - 1) <= half:
        locks = [1 + 2 * k for k in range(n)]
    else:
        locks = [1 + (k * (half - 1)) // (n - 1) for k in range(n)]
    return list(zip(fees, locks))


def outcome(p, market, d=D_DEFAULT, budget_used=0, channel=1000000, timeout_at=None):
    """The exact expected outcome of HH-12 for payment p.

    market(b): the rate (sat/vB) a transaction must beat to enter block cc + b (b >= 1), as the fee-market
    driver makes it. Returns a dict:
      released   whether the member may release at all (below the floor: only within the unprotected budget)
      claimed    True: rung j confirms in block cc + at, the member receives p + 330 - f_j at its payout script,
                 the host 0 from the HTLC; False: the host's timeout confirms at cc + d at the earliest and the
                 member's loss is exactly p
      j, at, fee, member_sat, loss
      residual   a loss of a payment at or above the floor (CLAIM-FLOOR 5.2's stated misses), recorded
    timeout_at: the first block (after cc) the host's timeout may enter; d (window D) unless a mutant says
    otherwise. The host's timeout pays above the market, so a rung must confirm strictly before it.
    """
    timeout_at = d if timeout_at is None else timeout_at
    cap = min(channel // 100, UNPROTECTED_CAP)
    protected = p >= P_MIN
    if not protected and budget_used + p > cap:
        return {"released": False, "claimed": False, "loss": 0, "member_sat": 0, "residual": False}
    rungs = ladder(p, d)
    for b in range(1, timeout_at):              # the timeout is valid from cc + D
        valid = [j for j, (_f, lock) in enumerate(rungs) if lock <= b]
        if not valid:
            continue
        j = valid[-1]
        f = rungs[j][0]
        if Fraction(f, V) > market(b):
            return {"released": True, "claimed": True, "j": j, "at": b, "fee": f,
                    "member_sat": p + ANCHOR - f, "loss": 0, "residual": False}
    return {"released": True, "claimed": False, "loss": p, "member_sat": 0, "residual": protected}


def stretch(rate, blocks, after=Fraction(1, 10)):
    """A market of `rate` sat/vB for the first `blocks` blocks after cc, then `after`."""
    r, a = Fraction(rate), Fraction(after)
    return lambda b: r if b <= blocks else a


# The case's matrix: payment sizes against the floor and the cap, stretches from the fee-market driver.
MATRIX = [
    # (p, stretch rate sat/vB, stretch blocks, budget already used)
    (2220, 20, 144, 0),       # below the floor, within the cap: above its top rate (12.4) for all of D: lost, counted
    (2220, 20, 72, 0),        # the same for 12 hours only: claimed by the top rung once the stretch ends
    (5000, 20, 72, 0),        # top rate 30.7 beats 20: claimed by the first rung above 20 sat/vB
    (10000, 50, 72, 0),       # top 63.6 beats 50: claimed
    (10000, 20, 72, 5000),    # 5,000 already unprotected: 10,000 more would pass the cap: refused at release
    (50000, 50, 72, 0),       # at the floor: claimed
    (200000, 100, 144, 0),    # above the floor, a stretch for the whole window: claimed
    (50000, 400, 144, 0),     # at the floor, a stretch above its top rate (326.8) for all of D: the stated residual
]


def oracle_selftest():
    sys.path.insert(0, os.path.join(HERE, "..", "program"))
    from gzp_harness import Checks
    check = Checks()
    l50 = ladder(50000)
    check([f for f, _l in l50[:8]] == [17, 33, 49, 65, 85, 127, 191, 286],
          "rung fees 17, 33, 49, 65, 85, 127, 191, 286 (#354 CE-4) (%s)" % [f for f, _l in l50[:8]])
    counts = {p: len(ladder(p)) for p in (10000, 50000, 1000000, 10000000)}
    check(counts == {10000: 17, 50000: 21, 1000000: 29, 10000000: 34},
          "rung counts 17 / 21 / 29 / 34 at 10k / 50k / 1M / 10M sat (%s)" % counts)
    check(all(ladder(p)[-1][0] == p - KEEP for p in counts), "the top rung pays exactly p - 330")
    check([lk for _f, lk in l50] == [1 + 2 * j for j in range(21)], "locks 1 + 2j at p = 50,000, D = 144")
    l36 = ladder(10000000, d=36)
    check(len(l36) == 34 and l36[0][1] == 1 and l36[-1][1] == 18 and
          all(l36[j][1] >= l36[j - 1][1] for j in range(1, 34)),
          "D = 36, 10M sat: 34 rungs compressed, the top's lock D/2 = 18")
    # #354 D-claim1-6: at D = 144 compression starts at p = 24,346,499
    check(len(ladder(24346498)) <= 36 and len(ladder(24346499)) == 37,
          "compression at D = 144 starts at p = 24,346,499 (37 rungs; %d below)" % len(ladder(24346498)))
    check(Fraction(ladder(2220)[-1][0], V) < 20 < Fraction(ladder(5000)[-1][0], V),
          "top rates straddle 20 sat/vB: 12.4 at 2,220, 30.7 at 5,000")
    want = {
        0: (True, False, 2220, False),
        1: (True, True, 0, False),
        2: (True, True, 0, False),
        3: (True, True, 0, False),
        4: (False, False, 0, False),
        5: (True, True, 0, False),
        6: (True, True, 0, False),
        7: (True, False, 50000, True),
    }
    exact = {1: (12, 73, 660), 2: (13, 27, 2075), 3: (16, 33, 660), 5: (16, 33, 39347), 6: (17, 35, 183856)}
    for i, (p, rate, blocks, used) in enumerate(MATRIX):
        o = outcome(p, stretch(rate, blocks), budget_used=used)
        check((o["released"], o["claimed"], o["loss"], o["residual"]) == want[i],
              "matrix %d: p=%d at %s sat/vB for %d blocks: released %s claimed %s loss %d residual %s"
              % (i, p, rate, blocks, o["released"], o["claimed"], o["loss"], o["residual"]))
        if o["claimed"]:
            # rung j is the lowest whose rate beats the stretch, mined at its lock (1 + 2j); after a stretch
            # shorter than D, the top valid rung in the first block after it
            check((o["j"], o["at"], o["member_sat"]) == exact[i] and o["at"] < D_DEFAULT,
                  "matrix %d: rung %d (%.1f sat/vB) confirms at cc + %d; the member receives p + 330 - f_j = %d"
                  " (want rung, block, sat %s)" % (i, o["j"], o["fee"] / V, o["at"], o["member_sat"], exact[i]))
    # The other direction (rule 5): with window D gone (the timeout valid at cc + 1, mutant ce1-d), every
    # stretched payment above is lost whole: the oracle can fail.
    lost = [outcome(p, stretch(rate, blocks), budget_used=used, timeout_at=1)["claimed"] for p, rate, blocks, used in MATRIX]
    check(not any(lost), "with D gone (timeout at cc + 1) no payment in the matrix is claimed")
    return check.result("hostile_claim_oracle", "-")


MISSING = ("F1 #354 window D, ladder, signer checks (CE-1, CE-4, SG-1, SG-2); "
           "F2 the hold (CE-3); F3 the ladder broadcaster; F4 p_min and the release budget (CLAIM-FLOOR 2.2); "
           "F5 the design-2 channel on regtest through the program, switch P6q --test-withhold-fulfil")


def case(exe, driver, work, bindir):
    """The case on regtest. Each step names the assert of THREAT-MODEL-2 HH-12."""
    if driver in ("", "none") or not os.path.exists(driver):
        print("EXPECTED-RED HH-12: the claim driver is not built on this branch; missing: " + MISSING)
        return 0
    if not bindir or not os.path.exists(os.path.join(bindir, "bitcoind")):
        print("SKIP: no bitcoind")
        return 77
    # When F1 to F5 land, the driver gives: the captured rung txids and the timeout's txid at signing, the
    # member's payout script, the commitment's txid at the last update, and the member's journal. The case
    # then, for each row of MATRIX: runs the stretch with feemarket.FeeMarket from cc + 1, mines through
    # cc + D, and asserts outcome() exactly from the chain alone (oracle.Oracle.ledger):
    #   claimed: the confirmed spend of the HTLC output is rung j's captured txid in block cc + at; the
    #            member's payout script receives exactly p + 330 - f_j; the timeout's txid never confirms;
    #            no output of the HTLC reaches the host;
    #   lost:    the timeout's captured txid confirms in block cc + D or later (refused non-BIP68-final
    #            before); the member's loss is exactly p; p < P_MIN and the member's journal counted p in
    #            the unprotected budget at release, the sum within UNPROTECTED_MAX; else a residual (row 6)
    #            recorded with the stretch, never silently passed;
    #   refused: no preimage released (journal), the member's balance unchanged to the sat, the payer
    #            failed back;
    #   always:  the member never broadcasts its own commitment (zero in mempool or chain); it signs no
    #            new state after the release; the commitment that confirms is the one captured at the
    #            last update.
    print("FAIL HH-12: a claim driver is present but this case's steps are not written yet; write them "
          "in the PR that builds the driver and remove HH-12 from tests/hostile/expected-red.txt")
    return 1


def main():
    a = sys.argv[1:]
    if a[:1] == ["oracle"]:
        return oracle_selftest()
    if a[:1] == ["case"] and len(a) >= 4:
        return case(a[1], a[2], a[3], a[4] if len(a) > 4 else os.environ.get("GZ_BITCOIN_BIN", ""))
    print("usage: hh_claim.py oracle | hh_claim.py case GAZPACHO_TEST DRIVER WORK [BITCOIN_BIN_DIR]")
    return 2


if __name__ == "__main__":
    sys.exit(main())
