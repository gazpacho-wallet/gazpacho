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
                                             (no node; the numbers #354 publishes;
                                             the mutants' direction; HH-12o's order
                                             check; the feature probes)
    hh_claim.py case GAZPACHO_TEST SOURCE_DIR WORK [BITCOIN_BIN_DIR]
                                             the case

No refusals (owner decision 2026-12-21, design #359): every incoming payment that
fits the channel is accepted and released, one released payment per channel at a
time (C2); a payment below p_min that the host takes is the economic floor,
capped at that one payment and disclosed; balance backing is on by default (this
case's member is coinless, so it has nothing to back with).

Expected red (rule 7): the case probes for each feature it needs (FEATURES: an
identifier in the C sources, or the switch in the test build) and prints
"EXPECTED-RED HH-12: missing ..." naming only what is missing; ctest passes it
only on that line (PASS_REGULAR_EXPRESSION). When every feature is found, or
when P6q is built while something is still missing, the case fails, so the flip
cannot be forgotten. The PR that brings the last piece writes the steps, removes
the case from tests/hostile/expected-red.txt and the ctest's pass expression in
the same PR (the hostile-first rule, docs/TESTING.md).

Features it needs (each named in expected-red.txt, each probed):
  F1 #354  window D on the host's HTLC-timeout (CE-1), the ladder (CE-4), the
           signer checks (SG-1, SG-2)
  F2       the hold: no path publishes the member's own commitment (CE-3)
  F3       the member's (or tower's) ladder broadcaster: each rung at its lock
  F4       the floor p_min and the release exposure E_rel (CLAIM-FLOOR 2.2;
           #359 2.4)
  F5       the design-2 channel on regtest through the program, and switch
           P6q --test-withhold-fulfil (test build only): the host takes the
           preimage, never sends commitment_signed nor revoke_and_ack for it,
           and force-closes at the height the case names
"""
import os
import re
import sys
import tempfile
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
UNPROTECTED_MAX = 10000    # min(1% of the channel, 10,000): U_out's cap, outgoing only under #359 2.4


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


def outcome(p, market, d=D_DEFAULT, channel=1000000, timeout_at=None, other=None):
    """The exact expected outcome of HH-12 for payment p, coinless member (no balance, so balance backing,
    default on under #359, has nothing to pay from; backed rows are #359's HH-17c).

    market(b): the rate (sat/vB) a transaction must beat to enter block cc + b (b >= 1), as the fee-market
    driver makes it. other: None, or (state, amount) of another payment on the same channel that the member
    released before p and that is still unsettled when p arrives: state "settles" (an honest host settles
    it, then p is released) or "withheld" (the host withholds it).

    No refusal of an incoming payment (owner decision 2026-12-21, #359 NR-1 to NR-4): p is committed
    whatever its size; it waits while another released payment is unsettled (C2, one per channel); with
    that one withheld it is failed back at its release deadline h - A, its secret never sent.

    Returns a dict:
      released   whether the member released p's secret
      failed_back  p was failed back to its payer (no secret sent, no member money moved)
      claimed    True: rung j confirms in block cc + at, the member receives p + 330 - f_j at its payout script,
                 the host 0 from the HTLC; False: the host's timeout confirms at cc + timeout_at at the
                 earliest and the member's loss is exactly p
      j, at, fee, member_sat, loss
      e_rel      the released payment's exposure (#359 2.4): p below its protection level (p < p_min, coinless,
                 unbacked), else 0
      loss_kind  None; "economic floor" (a loss below p_min: capped at one payment per channel, disclosed,
                 #359); or "floor miss" (a loss at or above p_min: CLAIM-FLOOR 5.2's stated misses)
    timeout_at: the first block (after cc) the host's timeout may enter: d (window D, CE-1) unless a mutant
    says otherwise. From that block the timeout wins (D-hostile2-4: the host pays above the market and above
    any rung), so a rung must confirm strictly before it.
    """
    timeout_at = d if timeout_at is None else timeout_at
    if other is not None and other[0] == "withheld":
        return {"released": False, "failed_back": True, "claimed": False, "loss": 0, "member_sat": 0,
                "e_rel": 0, "loss_kind": None}
    e_rel = p if p < P_MIN else 0
    rungs = ladder(p, d)
    for b in range(1, timeout_at):
        valid = [j for j, (_f, lock) in enumerate(rungs) if lock <= b]
        if not valid:
            continue
        j = valid[-1]
        f = rungs[j][0]
        if Fraction(f, V) > market(b):
            return {"released": True, "failed_back": False, "claimed": True, "j": j, "at": b, "fee": f,
                    "member_sat": p + ANCHOR - f, "loss": 0, "e_rel": e_rel, "loss_kind": None}
    return {"released": True, "failed_back": False, "claimed": False, "loss": p, "member_sat": 0, "e_rel": e_rel,
            "loss_kind": "economic floor" if p < P_MIN else "floor miss"}


def stretch(rate, blocks, after=Fraction(1, 10)):
    """A market of `rate` sat/vB for the first `blocks` blocks after cc, then `after`."""
    r, a = Fraction(rate), Fraction(after)
    return lambda b: r if b <= blocks else a


# The case's matrix: payment sizes against the floor, stretches from the fee-market driver; no row refuses
# (#359). (p, stretch rate sat/vB, stretch blocks, another payment released before p and unsettled)
MATRIX = [
    (2220, 20, 144, None),          # 0 below the floor: above its top rate (12.4) for all of D: lost, in E_rel
    (2220, 20, 72, None),           # 1 the same for 12 hours only: claimed by the top rung once the stretch ends
    (5000, 20, 72, None),           # 2 top rate 30.7 beats 20: claimed by the first rung above 20 sat/vB
    (10000, 50, 72, None),          # 3 top 63.6 beats 50: claimed
    (10000, 20, 72, ("settles", 5000)),   # 4 waits (C2) while 5,000 is unsettled; released once it settles
    (10000, 20, 72, ("withheld", 5000)),  # 5 waits; the 5,000 withheld: failed back at h - A, no secret sent
    (30000, 200, 144, None),        # 6 coinless 30,000, above its top rate (195.2) for all of D: accepted,
                                    #   released, lost whole: the economic floor (#359's new row)
    (50000, 50, 72, None),          # 7 at the floor: claimed
    (200000, 100, 144, None),       # 8 above the floor, a stretch for the whole window: claimed
    (50000, 400, 144, None),        # 9 at the floor, above its top rate (326.8) for all of D: a floor miss
]
QUIET = Fraction(1, 10)             # no stretch: the regtest floor, 0.1 sat/vB


# -- HH-12o, ordering (CLAIM-SAFETY 6.7 CN-R1, R-H1) -------------------------------------------------------
# A capture is the member's side of the wire after the ladder for p is journaled: a list of
# (sender, kind, detail). For "commitment_signed" sent by the member, detail is the set of incoming HTLC ids
# the host commitment it signs still carries; for "update_fulfill_htlc" / "update_fail_htlc", the HTLC id.
def cnr1_violations(capture, pid):
    """CN-R1: from the ladder's journaling on, the member sends no commitment_signed until it has sent
    update_fulfill_htlc (or update_fail_htlc) for p, so no host commitment after n carries p. Returns the
    list of violations (empty: the order holds)."""
    bad, settled = [], False
    for i, (who, kind, detail) in enumerate(capture):
        if who != "member":
            continue
        if kind in ("update_fulfill_htlc", "update_fail_htlc") and detail == pid:
            settled = True
        elif kind == "commitment_signed":
            if not settled:
                bad.append("message %d: commitment_signed before p's fulfil or fail" % i)
            if pid in detail:
                bad.append("message %d: the member signs a host commitment n+1 that still carries p" % i)
    return bad


def close_on(p, market, which, balance_n=0, d=D_DEFAULT):
    """The member's outcome when the host closes with commitment `which` after the ladder on n:
    "n": HH-12's row; "n+1 settled": the member's balance on n+1 includes p exactly (no HTLC left to claim);
    "n+1 carrying p" (the defence off: the member co-signed n+1 before its fulfil): every rung spends n's
    txid, so none is valid; the host's timeout takes p from cc + D, and p is lost whole (R-H1)."""
    if which == "n":
        return outcome(p, market, d)
    if which == "n+1 settled":
        return {"released": True, "claimed": True, "member_sat": balance_n + p, "loss": 0}
    if which == "n+1 carrying p":
        return {"released": True, "claimed": False, "member_sat": balance_n, "loss": p}
    raise ValueError(which)


def hh12o_assert(p, capture, pid, which, got_member_sat, balance_n=0):
    """The case's HH-12o asserts on one run: CN-R1's message order, and the member's amount on the commitment
    that confirms exactly (on n+1 its balance including p). Returns the failures."""
    fails = cnr1_violations(capture, pid)
    if which == "n+1 settled" and got_member_sat != balance_n + p:
        fails.append("on n+1 the member holds %d, not balance + p = %d" % (got_member_sat, balance_n + p))
    if which == "n+1 carrying p":
        fails.append("the host closed with a commitment n+1 the member signed while it still carried p")
    return fails


# -- the features HH-12 needs, and how the case finds them (expected red, rule 7) -----------------------------
# Each feature is probed, never assumed: an identifier in the C sources, or a switch in the test build. The PR
# that brings a feature under another name updates its probe here, in the same PR. The case prints only what is
# missing; when nothing is, or when P6q (HH-12's own switch, built only to write this case) is present while
# anything is still missing, it fails: the flip cannot be forgotten.
FEATURES = [
    ("F1", "#354 window D, the ladder, the signer checks (CE-1, CE-4, SG-1, SG-2)",
     [("src", "GZ_CH_CLAIM_DELAY_MIN"), ("src", "gz_ch_claim_ladder_ok")]),
    ("F2", "the hold: no path publishes the member's own commitment (CE-3)", [("src", "gz_ch_hold_own_commitment")]),
    ("F3", "the member's (or tower's) ladder broadcaster", [("src", "gz_ch_claim_broadcast")]),
    ("F4", "p_min and the release exposure E_rel (CLAIM-FLOOR 2.2; #359 2.4)", [("src", "gz_ch_claim_pmin")]),
    ("F5", "the design-2 channel through the program, switch P6q", [("bin", "--test-withhold-fulfil")]),
]
SRC_DIRS = ("core", "wallet", "program", "signer", "ports")


def _sources(src):
    for top in SRC_DIRS:
        for d, subs, files in os.walk(os.path.join(src, top)):
            subs[:] = [x for x in subs if x not in ("third_party", "tests")]
            for f in files:
                if f.endswith((".c", ".h")):
                    yield os.path.join(d, f)


def probe(exe, src):
    """[(feature id, what)] of the features not found."""
    text = []
    for path in _sources(src):
        with open(path, encoding="utf-8", errors="replace") as fh:
            text.append(fh.read())
    text = "\n".join(text)
    try:
        with open(exe, "rb") as fh:
            binary = fh.read()
    except OSError:
        binary = b""
    missing = []
    for fid, what, probes in FEATURES:
        for kind, name in probes:
            found = (re.search(r"\b%s\b" % re.escape(name), text) is not None if kind == "src"
                     else name.encode() in binary)
            if not found:
                missing.append((fid, "%s [%s %s not found]" % (what, kind, name)))
                break
    return missing


def case(exe, src, work, bindir):
    """The case on regtest. Each step names the assert of THREAT-MODEL-2 HH-12."""
    missing = probe(exe, src)
    if not missing:
        print("FAIL HH-12: every feature it needs is present; write the case's steps and remove HH-12 from "
              "tests/hostile/expected-red.txt and its pass expression, in this PR")
        return 1
    if "F5" not in [f for f, _w in missing]:
        print("FAIL HH-12: P6q --test-withhold-fulfil is built but %s not found: write the case with them, or "
              "correct the probe in tests/hostile/hh_claim.py FEATURES" % ", ".join(f for f, _w in missing))
        return 1
    print("EXPECTED-RED HH-12: missing " + "; ".join("%s %s" % m for m in missing))
    # When F1 to F5 land, the case, for each row of MATRIX: captures the rung txids and the timeout's txid at
    # signing, the member's payout script, the commitment's txid at the last update; runs the stretch with
    # feemarket.FeeMarket from cc + 1, mines through cc + D, and asserts outcome() exactly from the chain alone
    # (oracle.Oracle.ledger):
    #   claimed: the confirmed spend of the HTLC output is rung j's captured txid in block cc + at; the
    #            member's payout script receives exactly p + 330 - f_j; the timeout's txid never confirms;
    #            no output of the HTLC reaches the host;
    #   lost:    the timeout's captured txid confirms in block cc + D or later (refused non-BIP68-final
    #            before); the member's loss is exactly p; E_rel at release was p (p < p_min, the economic
    #            floor: payment_at_risk raised once) or the loss is a floor miss (MATRIX[9]); recorded with
    #            the stretch, never silently passed;
    #   waited:  (MATRIX[4], [5]) p committed at once, zero update_refused; no secret sent while the other is
    #            unsettled; then released (outcome as row 3's shape) or failed back at h - A, no secret sent,
    #            the member's balance unchanged to the sat;
    #   always:  the member never broadcasts its own commitment (zero in mempool or chain); it signs no
    #            new state after the release before its fulfil (HH-12o, cnr1_violations); the commitment
    #            that confirms is the one captured at the last update.
    return 0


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
    check(Fraction(ladder(30000)[-1][0], V) < 200, "30,000's top rate (195.2) is below 200 sat/vB")
    # (released, failed_back, claimed, loss, e_rel, loss_kind) per row: no row refuses (#359)
    want = {
        0: (True, False, False, 2220, 2220, "economic floor"),
        1: (True, False, True, 0, 2220, None),
        2: (True, False, True, 0, 5000, None),
        3: (True, False, True, 0, 10000, None),
        4: (True, False, True, 0, 10000, None),
        5: (False, True, False, 0, 0, None),
        6: (True, False, False, 30000, 30000, "economic floor"),
        7: (True, False, True, 0, 0, None),
        8: (True, False, True, 0, 0, None),
        9: (True, False, False, 50000, 0, "floor miss"),
    }
    exact = {1: (12, 73, 660), 2: (13, 27, 2075), 3: (16, 33, 660), 4: (13, 27, 7075), 7: (16, 33, 39347),
             8: (17, 35, 183856)}
    claimed_rows = []
    for i, (p, rate, blocks, other) in enumerate(MATRIX):
        o = outcome(p, stretch(rate, blocks), other=other)
        got = (o["released"], o["failed_back"], o["claimed"], o["loss"], o["e_rel"], o["loss_kind"])
        check(got == want[i], "matrix %d: p=%d at %s sat/vB for %d blocks, other %s: released %s failed back %s "
              "claimed %s loss %d E_rel %d %s" % ((i, p, rate, blocks, other) + got))
        if o["claimed"]:
            claimed_rows.append(i)
            # rung j is the lowest whose rate beats the stretch, mined at its lock (1 + 2j); after a stretch
            # shorter than D, the top valid rung in the first block after it
            check((o["j"], o["at"], o["member_sat"]) == exact[i] and o["at"] < D_DEFAULT,
                  "matrix %d: rung %d (%.1f sat/vB) confirms at cc + %d; the member receives p + 330 - f_j = %d"
                  " (want rung, block, sat %s)" % (i, o["j"], o["fee"] / V, o["at"], o["member_sat"], exact[i]))
    # #359 2.4: one released payment per channel, so E_ch = U_out + E_rel <= UNPROTECTED_MAX + (p_min - 1)
    check(all(outcome(p, stretch(r, b), other=o)["e_rel"] <= P_MIN - 1 for p, r, b, o in MATRIX),
          "E_rel of every row is at most p_min - 1 (one payment per channel, #359)")
    # Rule 5, the other direction, modelled as the real mutants of #354 (signer/tests/mutants.d/claim1.txt):
    #   ce1-seq:   the host's timeout carries nSequence 1, valid from cc + 1, where it wins (D-hostile2-4);
    #   ce1-range: a D below 36 accepted (here D = 6), the ladder compressed to it (top rung by D/2 = 3).
    # The flip must be because of D: every row claimed with D = 144 is lost whole under ce1-seq; under
    # ce1-range a row either is lost (the stretch above its top rate for the short window) or is claimed only
    # by a higher rung that burns more, so the exact amounts of the D rows fail;
    # and a quiet row (no stretch) is claimed at cc + 1 with D and under ce1-range, lost only under ce1-seq.
    seq = [i for i in claimed_rows
           if not outcome(MATRIX[i][0], stretch(*MATRIX[i][1:3]), other=MATRIX[i][3], timeout_at=1)["claimed"]]
    rng = {i: outcome(MATRIX[i][0], stretch(*MATRIX[i][1:3]), other=MATRIX[i][3], d=6) for i in claimed_rows}
    rng_lost = [i for i, o in rng.items() if not o["claimed"]]
    rng_less = [i for i, o in rng.items() if o["claimed"] and o["member_sat"] < exact[i][2]]
    check(claimed_rows == [1, 2, 3, 4, 7, 8] and seq == claimed_rows,
          "every claimed row (%s) is lost whole under ce1-seq (%s)" % (claimed_rows, seq))
    check(rng_lost == [1] and rng_less == [4, 7, 8] and
          [rng[i]["member_sat"] for i in rng_less] == [3008, 13264, 12685],
          "under ce1-range (D = 6, every rung by cc + 3) row 1 is lost whole and rows 4, 7, 8 claim at cc + 2 by "
          "a higher rung, the member receiving 3,008, 13,264, 12,685 instead of 7,075, 39,347, 183,856 (%s, %s)"
          % (rng_lost, [(i, rng[i]["member_sat"]) for i in rng_less]))
    for p in (2220, 10000, 50000):
        on, off_seq, off_rng = (outcome(p, lambda b: QUIET), outcome(p, lambda b: QUIET, timeout_at=1),
                                outcome(p, lambda b: QUIET, d=6))
        check(on["claimed"] and on["at"] == 1 and on["member_sat"] == p + ANCHOR - 17 and off_rng["claimed"]
              and off_rng["at"] == 1 and not off_seq["claimed"] and off_seq["loss"] == p,
              "quiet market, p = %d: rung 0 at cc + 1 with D and with D = 6 (the member gets %d); lost whole "
              "under ce1-seq" % (p, p + ANCHOR - 17))
    # HH-12o (CN-R1, R-H1): the host sends update_fee after the ladder for p (HTLC 7) is journaled, then closes.
    honest = [("host", "update_fee", None), ("member", "update_fulfill_htlc", 7), ("host", "commitment_signed", None),
              ("member", "revoke_and_ack", None), ("member", "commitment_signed", set())]
    attack = [("host", "update_fee", None), ("member", "commitment_signed", {7}), ("host", "revoke_and_ack", None)]
    late = [("member", "commitment_signed", set()), ("member", "update_fulfill_htlc", 7)]
    b_n = 40000
    on = close_on(10000, None, "n+1 settled", balance_n=b_n)
    check(cnr1_violations(honest, 7) == [] and hh12o_assert(10000, honest, 7, "n+1 settled", on["member_sat"], b_n)
          == [] and on["member_sat"] == 50000,
          "HH-12o defence on: fulfil before any commitment_signed; on n+1 the member holds balance + p = 50,000")
    check(hh12o_assert(10000, honest, 7, "n+1 settled", 49999, b_n) != [],
          "HH-12o: one sat short on n+1 fails the case")
    off = close_on(10000, None, "n+1 carrying p", balance_n=b_n)
    fails = hh12o_assert(10000, attack, 7, "n+1 carrying p", off["member_sat"], b_n)
    check(off["loss"] == 10000 and len(fails) == 3,
          "HH-12o defence off (CN-R1 removed): the member co-signs n+1 still carrying p, every rung is void, the "
          "oracle shows p lost (10,000) and the case fails (%s)" % fails)
    check(len(cnr1_violations(late, 7)) == 1, "HH-12o: a commitment_signed before the fulfil fails even when "
          "it no longer carries p")
    # The expected red can turn into an unexpected pass: the probes, on throwaway trees.
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, "gazpacho-test")
        open(exe, "wb").write(b"\0--test-never-fund\0")
        src = os.path.join(tmp, "src")
        os.makedirs(os.path.join(src, "core", "channel"))
        hdr = os.path.join(src, "core", "channel", "x.h")

        def run_case(extra_src, switch):
            open(hdr, "w").write("\n".join("int %s;" % n for n in extra_src) + "\n")
            open(exe, "wb").write(b"\0--test-never-fund\0" + (b"--test-withhold-fulfil\0" if switch else b""))
            import contextlib
            import io
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = case(exe, src, tmp, "")
            return rc, buf.getvalue()
        allsrc = [n for _f, _w, ps in FEATURES for k, n in ps if k == "src"]
        rc, out = run_case([], False)
        check(rc == 0 and out.startswith("EXPECTED-RED HH-12: ") and all(f in out for f in ("F1", "F2", "F3", "F4", "F5")),
              "probe: nothing built: expected red naming F1 to F5")
        rc, out = run_case(["GZ_CH_CLAIM_DELAY_MIN", "gz_ch_claim_ladder_ok"], False)
        check(rc == 0 and "F1 " not in out and "F2 " in out, "probe: #354's symbols present: F1 no longer missing")
        rc, out = run_case(["GZ_CH_CLAIM_DELAY_MIN"], False)
        check(rc == 0 and "F1 " in out, "probe: half of F1 is not F1")
        rc, out = run_case(allsrc, True)
        check(rc == 1 and out.startswith("FAIL HH-12: every feature"), "probe: every feature present: the case fails")
        rc, out = run_case(allsrc[:2], True)
        check(rc == 1 and "P6q" in out, "probe: P6q built with features still missing: the case fails")
    rc_tree = probe(os.devnull, os.path.join(HERE, "..", ".."))
    check([f for f, _w in rc_tree][-1:] == ["F5"], "probe: this tree lacks P6q (%s)" % [f for f, _w in rc_tree])
    return check.result("hostile_claim_oracle", "-")


def main():
    a = sys.argv[1:]
    if a[:1] == ["oracle"]:
        return oracle_selftest()
    if a[:1] == ["case"] and len(a) >= 4:
        return case(a[1], a[2], a[3], a[4] if len(a) > 4 else os.environ.get("GZ_BITCOIN_BIN", ""))
    print("usage: hh_claim.py oracle | hh_claim.py case GAZPACHO_TEST SOURCE_DIR WORK [BITCOIN_BIN_DIR]")
    return 2


if __name__ == "__main__":
    sys.exit(main())
