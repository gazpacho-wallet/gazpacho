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

No refusals (owner decision 2026-12-21, design #359, followed at its head 53a2114c;
its stall rule 4.2, D-norefuse-15 and 7.3 are unchanged since 31367917):
every incoming payment that fits the channel is accepted and released, one released
payment per channel at a time (C2); a payment below p_min that the host takes is the
economic floor, one payment per channel and incident, disclosed; on a stalled channel
the held payments fail back at the drop's grace (#359 4.2, D-norefuse-15); balance
backing is on by default (this case's member is coinless, so it has nothing to back
with).

The bound (THREAT-MODEL-2 D-hostile2-3, [CRITICAL] for the owner): the case asserts
the member's loss per channel and incident is at most BOUND = 49,999, the strictest
figure the owner's decisions disclose (#359 2.4 and 2.5: A9 as stated to the owner;
D-norefuse-14 (b)'s B_cap - 1). #359 also discloses looser figures (p_min - 1 when
p_min floats under D-norefuse-14 (a); a protected payment lost whole in the floor's
miss: only one below 330 + 152 x L in a stretch at L, at most 141,993 in any stretch
since 2017, payment_max_sat (200,000) only above 1,313 sat/vB); the case never
asserts them. So rows 9 and 10 of the matrix
fail when the steps are written, until the owner rules (row 10 depends on
D-norefuse-14: under (b) it is failed back, under (a) it is lost).

Expected red (rule 7): the case probes for each feature it needs and prints
"EXPECTED-RED HH-12: missing ..." naming only what is missing; ctest passes it
only on that line (PASS_REGULAR_EXPRESSION; tools/check-hostile-cases.py refuses
any other pass, skip, fail or disable property on it, any other command, and any
ignore list). A feature is keyed on the behaviour the specification defines, not
on a code name: its build piece of CLAIM-SAFETY 9.7 (CE-n, SG-n, T-n) cited in the
C sources, or the acceptance test 9.7 gives that piece (CS-n) cited in a CMake file
that registers tests; F1's real #354 names count too. The case fails:
  - when F1 to F4 are all found, whether or not P6q (F5) is built: the PR that
    lands the last of them builds P6q and writes the steps;
  - when P6q is built while anything is still missing;
  - when it is not given the test build (the binary must carry gazpacho-test's
    mark) or not given this source tree (SOURCE_DIR/tests/hostile/hh_claim.py
    must be this file), so a swapped command cannot hide a feature;
  - when its oracle (outcome() over MATRIX) does not give EXPECTED, exactly.
Before it prints its EXPECTED-RED line it writes WORK/ran (ran_record): the tree,
the binary and its hash, the oracle's digest and the verdict. The coverage check
(ctest hostile_cases_listed, which requires this ctest as a fixture, so ctest runs
the case first whenever the check runs) recomputes that record, refuses a missing
or different one, and deletes it, so a case that was not run, or ran something
else, fails CI. The PR that brings the last piece writes the steps, removes the
case from tests/hostile/expected-red.txt and the ctest's pass expression in the
same PR (the hostile-first rule, docs/TESTING.md).

Features it needs (each named in expected-red.txt, each probed):
  F1 #354  window D on the host's HTLC-timeout (CE-1), the ladder (CE-4), the
           signer checks (SG-1, SG-2)
  F2       the hold: no path publishes the member's own commitment (CE-3; CS-23)
  F3       the ladder broadcaster: each rung at its lock (T-2 or T-3; CS-11)
  F4       the floor p_min and the release exposure E_rel (CE-5; CS-19;
           CLAIM-FLOOR 2.2; #359 2.4)
  F5       the design-2 channel on regtest through the program, and switch
           P6q --test-withhold-fulfil (test build only): the host takes the
           preimage, never sends commitment_signed nor revoke_and_ack for it,
           and force-closes at the height the case names
"""
import hashlib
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
P_MIN_NO_HISTORY = 150000  # p_min with no fee history (#359 2.5; CLAIM-SAFETY 4.6)
UNPROTECTED_MAX = 10000    # min(1% of the channel, 10,000): U_out's cap, outgoing only under #359 2.4
B_CAP = 50000              # #359 D-norefuse-14 (b): the line for an unlifted payment
# The member's loss per channel and incident that the owner's decisions disclose (#359 2.4, 2.5, at 53a2114c;
# the member's own sends U_out are 0 in this case). D-norefuse-14 is OPEN, so the case asserts the strictest of
# them and never a looser one (THREAT-MODEL-2 D-hostile2-3, [CRITICAL]).
DISCLOSED = {
    "A9 as stated to the owner; D-norefuse-14 (b): B_cap - 1": B_CAP - 1,
    "D-norefuse-14 (a), a calm day, factory life <= 30 days: p_min - 1": P_MIN - 1,
    "D-norefuse-14 (a), 31 to 90 days: p_min - 1": 77999,
    "D-norefuse-14 (a), no fee history: p_min - 1": P_MIN_NO_HISTORY - 1,
    "every option, the floor's miss: below 330 + 152 x L, at most 141,993 in any stretch since 2017": 141993,
}
BOUND = min(DISCLOSED.values())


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


def outcome(p, market, d=D_DEFAULT, channel=1000000, timeout_at=None, other=None, p_min=P_MIN, option="a"):
    """The exact expected outcome of HH-12 for payment p, coinless member (no balance, so balance backing,
    default on under #359, has nothing to pay from; backed rows are #359's HH-17c).

    market(b): the rate (sat/vB) a transaction must beat to enter block cc + b (b >= 1), as the fee-market
    driver makes it. other: None, or (state, amount) of another payment on the same channel that the member
    released before p and that is still unsettled when p arrives: state "settles" (an honest host settles
    it, then p is released) or "withheld" (the host withholds it). p_min: the floor in force (P_MIN, or
    P_MIN_NO_HISTORY). option: #359 D-norefuse-14's option, "a" (no cap) or "b" (cap at B_CAP - 1: a coinless,
    unlifted payment from B_CAP up to p_min - 1 is failed back within 10 minutes, never released).

    No refusal of an incoming payment for its size (owner decision 2026-12-21, #359 NR-1 to NR-4): p is
    committed whatever its size; it waits while another released payment is unsettled (C2, one per channel);
    with that one withheld the channel is marked stalled once the drop's grace has passed (3 blocks, 30 minutes
    and a failed reestablish), and p is failed back then (#359 4.2, D-norefuse-15), its secret never sent.

    Returns a dict:
      released   whether the member released p's secret
      failed_back  None, or when p was failed back: "stall grace" (#359 4.2) or "band" (D-norefuse-14 (b))
      claimed    True: rung j confirms in block cc + at, the member receives p + 330 - f_j at its payout script,
                 the host 0 from the HTLC; False: the host's timeout confirms at cc + timeout_at at the
                 earliest and the member's loss is exactly p
      j, at, fee, member_sat, loss
      channel_loss  the most the channel can lose in this incident: p's loss, or, when p waits on a withheld
                 payment, that payment (lost whole at worst); one payment per channel (C2)
      e_rel      the released payment's exposure (#359 2.4): p below its protection level (p < p_min, coinless,
                 unbacked), else 0
      loss_kind  None; "economic floor" (a loss below p_min); or "floor miss" (a loss at or above p_min)
      breach     channel_loss above BOUND: the case fails this row (owner-pending, D-hostile2-3)
    timeout_at: the first block (after cc) the host's timeout may enter: d (window D, CE-1) unless a mutant
    says otherwise. From that block the timeout wins (D-hostile2-4: the host pays above the market and above
    any rung), so a rung must confirm strictly before it.
    """
    timeout_at = d if timeout_at is None else timeout_at

    def done(o):
        o.setdefault("channel_loss", o["loss"])
        o["breach"] = o["channel_loss"] > BOUND
        return o
    if other is not None and other[0] == "withheld":
        return done({"released": False, "failed_back": "stall grace", "claimed": False, "loss": 0,
                     "member_sat": 0, "e_rel": 0, "loss_kind": None, "channel_loss": other[1]})
    if option == "b" and B_CAP <= p < p_min:
        return done({"released": False, "failed_back": "band", "claimed": False, "loss": 0, "member_sat": 0,
                     "e_rel": 0, "loss_kind": None})
    e_rel = p if p < p_min else 0
    rungs = ladder(p, d)
    for b in range(1, timeout_at):
        valid = [j for j, (_f, lock) in enumerate(rungs) if lock <= b]
        if not valid:
            continue
        j = valid[-1]
        f = rungs[j][0]
        if Fraction(f, V) > market(b):
            return done({"released": True, "failed_back": None, "claimed": True, "j": j, "at": b, "fee": f,
                         "member_sat": p + ANCHOR - f, "loss": 0, "e_rel": e_rel, "loss_kind": None})
    return done({"released": True, "failed_back": None, "claimed": False, "loss": p, "member_sat": 0,
                 "e_rel": e_rel, "loss_kind": "economic floor" if p < p_min else "floor miss"})


def stretch(rate, blocks, after=Fraction(1, 10)):
    """A market of `rate` sat/vB for the first `blocks` blocks after cc, then `after`."""
    r, a = Fraction(rate), Fraction(after)
    return lambda b: r if b <= blocks else a


# The case's matrix: payment sizes against the floor, stretches from the fee-market driver; no row refuses
# (#359). (p, stretch rate sat/vB, stretch blocks, another payment released before p and unsettled, p_min)
MATRIX = [
    (2220, 20, 144, None, P_MIN),   # 0 below the floor: above its top rate (12.4) for all of D: lost, in E_rel
    (2220, 20, 72, None, P_MIN),    # 1 the same for 12 hours only: claimed by the top rung once the stretch ends
    (5000, 20, 72, None, P_MIN),    # 2 top rate 30.7 beats 20: claimed by the first rung above 20 sat/vB
    (10000, 50, 72, None, P_MIN),   # 3 top 63.6 beats 50: claimed
    (10000, 20, 72, ("settles", 5000), P_MIN),   # 4 waits (C2) while 5,000 is unsettled; released once it settles
    (10000, 20, 72, ("withheld", 5000), P_MIN),  # 5 waits; the 5,000 withheld: the channel stalls and p is
                                                 #   failed back at the drop's grace (#359 4.2), no secret sent
    (30000, 200, 144, None, P_MIN), # 6 coinless 30,000, above its top rate (195.2) for all of D: accepted,
                                    #   released, lost whole: the economic floor, within BOUND
    (50000, 50, 72, None, P_MIN),   # 7 at the floor: claimed
    (200000, 100, 144, None, P_MIN),  # 8 above the floor, a stretch for the whole window: claimed
    (50000, 400, 144, None, P_MIN),   # 9 at the floor, above its top rate (326.8) for all of D: a floor miss,
                                      #   50,000 lost: above BOUND, the case fails (D-hostile2-3)
    (100000, 700, 144, None, P_MIN_NO_HISTORY),  # 10 no fee history (p_min 150,000), above its top rate (655.7)
                                      #   for all of D: under D-norefuse-14 (a) lost 100,000, above BOUND, the
                                      #   case fails; under (b) failed back (D-hostile2-3, D-norefuse-14)
]
# (released, failed_back, claimed, loss, channel_loss, e_rel, loss_kind, breach) per row: no row refuses (#359)
EXPECTED = {
    0: (True, None, False, 2220, 2220, 2220, "economic floor", False),
    1: (True, None, True, 0, 0, 2220, None, False),
    2: (True, None, True, 0, 0, 5000, None, False),
    3: (True, None, True, 0, 0, 10000, None, False),
    4: (True, None, True, 0, 0, 10000, None, False),
    5: (False, "stall grace", False, 0, 5000, 0, None, False),
    6: (True, None, False, 30000, 30000, 30000, "economic floor", False),
    7: (True, None, True, 0, 0, 0, None, False),
    8: (True, None, True, 0, 0, 0, None, False),
    9: (True, None, False, 50000, 50000, 0, "floor miss", True),
    10: (True, None, False, 100000, 100000, 100000, "economic floor", True),
}
# (rung j, block cc + at, the member's sat) of each claimed row
EXACT = {1: (12, 73, 660), 2: (13, 27, 2075), 3: (16, 33, 660), 4: (13, 27, 7075), 7: (16, 33, 39347),
         8: (17, 35, 183856)}
OWNER_PENDING = (9, 10)             # rows whose disclosed outcome loses more than BOUND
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
# Each feature is keyed on the behaviour the specification defines, never on a code name alone: a feature is a
# list of requirements, each met by any one of its keys:
#   ("piece", id)  the build piece of CLAIM-SAFETY 9.7 that implements the behaviour, cited in the C sources
#                  (code or comment): CE-1, CE-3, CE-4, CE-5, SG-1, SG-2, T-2, T-3;
#   ("test", id)   the acceptance test 9.7 gives that piece, cited in a CMakeLists.txt that registers tests
#                  (add_test), outside tests/hostile: CS-11, CS-12, CS-13, CS-19, CS-23 (CS-23a to c too);
#   ("name", id)   an identifier #354 already uses (F1 only);
#   ("switch", s)  the switch string in the test build (F5, P6q, a name THREAT-MODEL-2 defines).
# ENGINEERING-CHECKLIST requires a piece's PR to cite its piece id and its test id, so a feature that lands
# under any name is found. A false "found" only fails the case (the safe direction). The case prints only what
# is missing; it fails when nothing is, when F1 to F4 are all found (P6q or not), or when P6q is present while
# anything is still missing.
FEATURES = [
    ("F1", "#354 window D, the ladder, the signer checks (CE-1, CE-4, SG-1, SG-2)",
     [[("piece", "CE-1"), ("name", "GZ_CH_CLAIM_DELAY_MIN")],
      [("piece", "CE-4"), ("test", "CS-13"), ("name", "gz_ch_claim_ladder_ok")],
      [("piece", "SG-1"), ("test", "CS-12")],
      [("piece", "SG-2")]]),
    ("F2", "the hold: no path publishes the member's own commitment (CE-3)", [[("piece", "CE-3"), ("test", "CS-23")]]),
    ("F3", "the ladder broadcaster, each rung at its lock (T-2, T-3)",
     [[("piece", "T-2"), ("piece", "T-3"), ("test", "CS-11")]]),
    ("F4", "p_min and the release exposure E_rel (CE-5; CLAIM-FLOOR 2.2; #359 2.4)", [[("piece", "CE-5"), ("test", "CS-19")]]),
    ("F5", "the design-2 channel through the program, switch P6q", [[("switch", "--test-withhold-fulfil")]]),
]
# The C files probed: every one in the tree but the build, git's folder, fetched or imported code and this suite
# (re-check 3 nit: a piece in a new top-level folder is found too).


def _spec_id(i):
    """The regex of a spec id as cited: not inside a longer id (TF-T2, WT-T25, CS-11a for CS-11), except the
    lettered sub-tests of CS-23."""
    tail = r"(?![\d])" if i == "CS-23" else r"(?![\w])"
    return re.compile(r"(?<![\w-])" + re.escape(i) + tail)


def _walk(root, want):
    for d, subs, files in os.walk(root):
        rel = os.path.relpath(d, root).split(os.sep)
        if rel[0].startswith("build") or ".git" in rel or "_deps" in rel or "third_party" in rel or \
                rel[:2] == ["tests", "hostile"]:
            subs[:] = []
            continue
        for f in files:
            if want(f):
                yield os.path.join(d, f)


def _read(paths):
    out = []
    for path in paths:
        with open(path, encoding="utf-8", errors="replace") as fh:
            out.append(fh.read())
    return "\n".join(out)


def probe(exe, src):
    """[(feature id, what)] of the features not found."""
    code = _read(_walk(src, lambda f: f.endswith((".c", ".h"))))
    cmake = "\n".join(t for t in (_read([p]) for p in _walk(src, lambda f: f == "CMakeLists.txt"))
                       if re.search(r"\badd_test\s*\(", t))
    try:
        with open(exe, "rb") as fh:
            binary = fh.read()
    except OSError:
        binary = b""

    def found(kind, key):
        if kind == "piece":
            return _spec_id(key).search(code) is not None
        if kind == "test":
            return _spec_id(key).search(cmake) is not None
        if kind == "name":
            return re.search(r"\b%s\b" % re.escape(key), code) is not None
        return key.encode() in binary
    missing = []
    for fid, what, reqs in FEATURES:
        for keys in reqs:
            if not any(found(k, n) for k, n in keys):
                missing.append((fid, "%s [none of %s found]" % (what, ", ".join("%s %s" % kn for kn in keys))))
                break
    return missing


# gazpacho-test's mark: help text only the test build carries (tests/program/release_build.py's TEST_STRINGS
# checks that the release gazpacho has neither). A command given another binary cannot see P6q.
TEST_BUILD_MARKS = (b"tests only (gazpacho-test)", b"--test-never-fund")
FIRST_FOUR = ("F1", "F2", "F3", "F4")
RAN = "ran"                         # WORK/ran: the record the coverage check reads (ran_record)


def oracle_rows():
    """The oracle over MATRIX: [(row, got)] with got as EXPECTED's tuples, plus the exact rung of each claimed row."""
    out = []
    for i, (p, rate, blocks, other, pmin) in enumerate(MATRIX):
        o = outcome(p, stretch(rate, blocks), other=other, p_min=pmin)
        got = (o["released"], o["failed_back"], o["claimed"], o["loss"], o["channel_loss"], o["e_rel"],
               o["loss_kind"], o["breach"])
        out.append((i, got, (o["j"], o["at"], o["member_sat"]) if o["claimed"] else None))
    return out


def oracle_errors(rows):
    """What the oracle's rows get wrong against EXPECTED, EXACT, BOUND and OWNER_PENDING (empty: right)."""
    errs = []
    if len(rows) != len(EXPECTED):
        errs.append("%d rows, EXPECTED has %d" % (len(rows), len(EXPECTED)))
    for i, got, rung in rows:
        if got != EXPECTED.get(i):
            errs.append("row %d: %s, want %s" % (i, got, EXPECTED.get(i)))
        if rung != EXACT.get(i):
            errs.append("row %d: rung, block, sat %s, want %s" % (i, rung, EXACT.get(i)))
    if BOUND != 49999 or tuple(i for i, got, _r in rows if got[-1]) != OWNER_PENDING:
        errs.append("the bound %d or the owner-pending rows changed" % BOUND)
    return errs


def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def verdict(exe, src):
    """(ok, line): ok True with the EXPECTED-RED line, or False with the FAIL line. The case's whole decision,
    from the binary and the tree alone, so the coverage check can recompute it."""
    me = os.path.realpath(os.path.abspath(__file__))
    if os.path.realpath(os.path.join(src, "tests", "hostile", "hh_claim.py")) != me or \
            not os.path.isfile(os.path.join(src, "tools", "check-hostile-cases.py")):
        return False, ("FAIL HH-12: SOURCE_DIR %s is not this tree (its tests/hostile/hh_claim.py must be this "
                       "file): the probes would miss its features" % src)
    try:
        with open(exe, "rb") as fh:
            binary = fh.read()
    except OSError:
        binary = b""
    if not all(m in binary for m in TEST_BUILD_MARKS):
        return False, ("FAIL HH-12: %s is not the test build gazpacho-test (no %s): P6q could not be seen"
                       % (exe, b" / ".join(TEST_BUILD_MARKS).decode()))
    errs = oracle_errors(oracle_rows())
    if errs:
        return False, "FAIL HH-12: the oracle does not give EXPECTED: " + "; ".join(errs)
    missing = probe(exe, src)
    ids = [f for f, _w in missing]
    if not missing:
        return False, ("FAIL HH-12: every feature it needs is present; write the case's steps and remove HH-12 "
                       "from tests/hostile/expected-red.txt and its pass expression, in this PR")
    if not any(f in ids for f in FIRST_FOUR):
        return False, ("FAIL HH-12: F1 to F4 are present; build P6q --test-withhold-fulfil, write the case's steps "
                       "and remove HH-12 from tests/hostile/expected-red.txt and its pass expression, in this PR")
    if "F5" not in ids:
        return False, ("FAIL HH-12: P6q --test-withhold-fulfil is built but %s not found: write the case with "
                       "them, or correct the probe in tests/hostile/hh_claim.py FEATURES" % ", ".join(ids))
    return True, "EXPECTED-RED HH-12: missing " + "; ".join("%s %s" % m for m in missing)


def ran_record(exe, src):
    """The text of WORK/ran for a red run: what the coverage check recomputes and compares, byte for byte."""
    rows = oracle_rows()
    digest = hashlib.sha256(repr(rows).encode()).hexdigest()
    ok, line = verdict(exe, src)
    return ("HH-12 ran its oracle\nsrc %s\nexe %s\nexe-sha256 %s\noracle %d rows sha256 %s\nverdict %s\n"
            % (os.path.realpath(src), os.path.realpath(exe), _sha256(exe) if os.path.isfile(exe) else "none",
               len(rows), digest, line if ok else "FAIL"))


RED_NAME = "hostile_hh12_withheld_fulfil"   # this case's ctest


def build_top(work):
    """The CMake build folder holding WORK (the nearest folder above it with a CMakeCache.txt), or None."""
    d = os.path.dirname(os.path.abspath(work))
    while True:
        if os.path.isfile(os.path.join(d, "CMakeCache.txt")):
            return d
        up = os.path.dirname(d)
        if up == d:
            return None
        d = up


def own_registration(top, src):
    """(errors, inverted): this case's effective ctest registration in the build `top` (ctest --show-only=
    json-v1) against tests/hostile/ctest-manifest.json, through the coverage check's own comparison; inverted
    when ctest would invert its result (WILL_FAIL)."""
    import importlib.util
    path = os.path.join(src, "tools", "check-hostile-cases.py")
    spec = importlib.util.spec_from_file_location("hh12_check", path)
    chk = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(chk)
    errs = chk.effective_errors(top, src, only=RED_NAME)
    tests, e = chk.ctest_json(top)
    if tests is None:
        return errs or [e], False
    inverted = any(p.get("name") == "WILL_FAIL" and p.get("value")
                   for t in tests if t.get("name") == RED_NAME for p in t.get("properties", []))
    return errs, inverted


def case(exe, src, work, bindir):
    """The case as ctest runs it: before anything else (its verdict included) it checks its own registration
    (re-check 3: the case does not rely on the coverage check alone), then runs (run)."""
    os.makedirs(work, exist_ok=True)
    marker = os.path.join(work, RAN)
    if os.path.exists(marker):
        os.remove(marker)
    me = os.path.realpath(os.path.abspath(__file__))
    if os.path.realpath(os.path.join(src, "tests", "hostile", "hh_claim.py")) != me or \
            not os.path.isfile(os.path.join(src, "tools", "check-hostile-cases.py")):
        print("FAIL HH-12: SOURCE_DIR %s is not this tree (its tests/hostile/hh_claim.py must be this file)" % src)
        return 1                          # first: SOURCE_DIR must be this tree before its check is loaded
    top = build_top(work)
    if top is None:
        print("FAIL HH-12: WORK %s is in no CMake build, so the case cannot check its own registration" % work)
        return 1
    errs, inverted = own_registration(top, src)
    if inverted:
        # WILL_FAIL turns a failure into a pass. So the case refuses by passing: with its pass expression (the
        # manifest's), this line makes ctest report the inverted run as failed. No ran-marker is written, so the
        # coverage check fails as well, inside or outside ctest.
        print("EXPECTED-RED HH-12: REFUSED: WILL_FAIL inverts this case; this line makes ctest report the run "
              "as failed (%s)" % "; ".join(errs)[:400])
        return 0
    if errs:
        print("FAIL HH-12: its ctest registration is not the manifest's: " + "; ".join(errs)[:600])
        return 1
    return run(exe, src, work, bindir)


def run(exe, src, work, bindir):
    """The case on regtest. Each step names the assert of THREAT-MODEL-2 HH-12. It writes its ran-marker, reads
    it back and checks it against ran_record and the outcome it prints, so its exit code is its verdict."""
    os.makedirs(work, exist_ok=True)
    marker = os.path.join(work, RAN)
    if os.path.exists(marker):
        os.remove(marker)
    ok, line = verdict(exe, src)
    if not ok:
        print(line)
        return 1
    want = ran_record(exe, src)
    with open(marker, "w", encoding="utf-8") as fh:
        fh.write(want)
    with open(marker, encoding="utf-8") as fh:
        got = fh.read()
    if got != want or ("\nverdict %s\n" % line) not in got:
        os.remove(marker)
        print("FAIL HH-12: its ran-marker %s does not hold the verdict it would print (%r)" % (marker, line))
        return 1
    print(line)
    print("OWNER-PENDING HH-12 (D-hostile2-3 [CRITICAL]; row 10 also D-norefuse-14): rows %s lose more than "
          "%d sat per channel and incident, the strictest bound the owner's decisions disclose; once the steps "
          "are written they fail until the owner rules" % (", ".join(str(i) for i in OWNER_PENDING), BOUND))
    # When F1 to F5 land, the case, for each row of MATRIX: captures the rung txids and the timeout's txid at
    # signing, the member's payout script, the commitment's txid at the last update; runs the stretch with
    # feemarket.FeeMarket from cc + 1, mines through cc + D, and asserts outcome() exactly from the chain alone
    # (oracle.Oracle.ledger):
    #   claimed: the confirmed spend of the HTLC output is rung j's captured txid in block cc + at; the
    #            member's payout script receives exactly p + 330 - f_j; the timeout's txid never confirms;
    #            no output of the HTLC reaches the host;
    #   lost:    the timeout's captured txid confirms in block cc + D or later (refused non-BIP68-final
    #            before); the member's loss is exactly p; E_rel at release was p (p < p_min, the economic
    #            floor: payment_at_risk raised once) or the loss is a floor miss (MATRIX[9]);
    #   bound:   in every row the channel's loss is at most BOUND (49,999): rows 9 and 10 fail on it, printing
    #            "OWNER-PENDING D-hostile2-3", until the owner rules; never a looser bound;
    #   waited:  (MATRIX[4], [5]) p committed at once, zero update_refused; no secret sent while the other is
    #            unsettled; then released (outcome as row 3's shape), or, the other withheld, the channel marked
    #            stalled once the drop's grace has passed (3 blocks, 30 minutes, a failed reestablish) and p
    #            failed back then, not at h - A (#359 4.2; its mutant nr-stall-hold fails this), no secret sent,
    #            no invoice or route hint for the channel issued after, the member's balance unchanged to the sat;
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
    check(Fraction(ladder(100000)[-1][0], V) < 700, "100,000's top rate (655.7) is below 700 sat/vB")
    want, exact = EXPECTED, EXACT
    claimed_rows = []
    for i, (p, rate, blocks, other, pmin) in enumerate(MATRIX):
        o = outcome(p, stretch(rate, blocks), other=other, p_min=pmin)
        got = (o["released"], o["failed_back"], o["claimed"], o["loss"], o["channel_loss"], o["e_rel"],
               o["loss_kind"], o["breach"])
        check(got == want[i], "matrix %d: p=%d at %s sat/vB for %d blocks, other %s, p_min %d: released %s failed "
              "back %s claimed %s loss %d channel %d E_rel %d %s breach %s" % ((i, p, rate, blocks, other, pmin) + got))
        if o["claimed"]:
            claimed_rows.append(i)
            # rung j is the lowest whose rate beats the stretch, mined at its lock (1 + 2j); after a stretch
            # shorter than D, the top valid rung in the first block after it
            check((o["j"], o["at"], o["member_sat"]) == exact[i] and o["at"] < D_DEFAULT,
                  "matrix %d: rung %d (%.1f sat/vB) confirms at cc + %d; the member receives p + 330 - f_j = %d"
                  " (want rung, block, sat %s)" % (i, o["j"], o["fee"] / V, o["at"], o["member_sat"], exact[i]))
    # The bound (D-hostile2-3, [CRITICAL]): the strictest disclosed figure, never a looser one. Rows 9 and 10 are
    # the owner's to rule on: the case fails them once written. A bound loosened by one sat would pass row 9.
    check(BOUND == 49999 and BOUND == B_CAP - 1 and BOUND == min(DISCLOSED.values()),
          "the bound is 49,999, the strictest of the disclosed figures %s" % sorted(DISCLOSED.values()))
    breach = tuple(i for i in range(len(MATRIX)) if want[i][-1])
    check(breach == OWNER_PENDING and MATRIX[9][0] == BOUND + 1,
          "rows %s break the bound and are owner-pending; row 9 by exactly one sat" % (breach,))
    check(all(not want[i][-1] for i in range(len(MATRIX)) if want[i][4] <= BOUND) and
          all(want[i][-1] for i in range(len(MATRIX)) if want[i][4] > BOUND),
          "a row passes the bound exactly when its channel loses at most 49,999")
    check(sum(1 for w in want.values() if w[3] > 0) <= len(MATRIX) and
          all(w[4] in (0, w[3]) or (w[3] == 0 and w[1] == "stall grace") for w in want.values()),
          "one payment per channel and incident: the channel loses p or, while p waits, the one withheld payment")
    # Row 10 depends on D-norefuse-14: under (b) the band payment is failed back and nothing is lost.
    r10b = outcome(100000, stretch(700, 144), p_min=P_MIN_NO_HISTORY, option="b")
    check(r10b["failed_back"] == "band" and not r10b["released"] and r10b["channel_loss"] == 0 and not r10b["breach"]
          and outcome(50000, stretch(400, 144), option="b")["breach"],
          "D-norefuse-14 (b): row 10 is failed back within 10 minutes (no loss); row 9, a floor miss, breaks the "
          "bound under every option")
    # #359 2.4: one released payment per channel, so E_ch = U_out + E_rel <= UNPROTECTED_MAX + (p_min - 1)
    check(all(outcome(p, stretch(r, b), other=o, p_min=m)["e_rel"] <= m - 1 for p, r, b, o, m in MATRIX),
          "E_rel of every row is at most its p_min - 1 (one payment per channel, #359)")
    # Rule 5, the other direction, modelled as the real mutants of #354 (signer/tests/mutants.d/claim1.txt):
    #   ce1-seq:   the host's timeout carries nSequence 1, valid from cc + 1, where it wins (D-hostile2-4);
    #   ce1-range: a D below 36 accepted (here D = 6), the ladder compressed to it (top rung by D/2 = 3).
    # The flip must be because of D: every row claimed with D = 144 is lost whole under ce1-seq; under
    # ce1-range a row either is lost (the stretch above its top rate for the short window) or is claimed only
    # by a higher rung that burns more, so the exact amounts of the D rows fail;
    # and a quiet row (no stretch) is claimed at cc + 1 with D and under ce1-range, lost only under ce1-seq.
    seq = [i for i in claimed_rows
           if not outcome(MATRIX[i][0], stretch(*MATRIX[i][1:3]), other=MATRIX[i][3], p_min=MATRIX[i][4],
                          timeout_at=1)["claimed"]]
    rng = {i: outcome(MATRIX[i][0], stretch(*MATRIX[i][1:3]), other=MATRIX[i][3], p_min=MATRIX[i][4], d=6)
           for i in claimed_rows}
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
        # ce1-seq is not empty by construction (re-check 3 nit): rung 0 is valid in block cc + 1 under it too (lock
        # 1), and loses only because the timeout is valid in that same block and wins it (D-hostile2-4). One block
        # later the same rung wins: so the timeout's first block, nothing else, decides the row.
        later = outcome(p, lambda b: QUIET, timeout_at=2)
        check(ladder(p)[0][1] == 1 and later["claimed"] and later["at"] == 1 and later["j"] == 0,
              "ce1-seq, p = %d: rung 0 (lock 1) is valid at cc + 1 and is lost only to the timeout valid in the same "
              "block; with the timeout one block later it is claimed at cc + 1" % p)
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
    # The expected red can turn into an unexpected pass: the probes, on throwaway trees. Features are found by
    # their behaviour's spec ids, whatever the code calls them. A throwaway tree links this file in as its
    # tests/hostile/hh_claim.py, so it passes the case's own-tree check (the suite's folder is never probed).
    with tempfile.TemporaryDirectory() as tmp:
        import contextlib
        import io
        exe = os.path.join(tmp, "gazpacho-test")
        src = os.path.join(tmp, "src")
        work = os.path.join(tmp, "work")
        os.makedirs(os.path.join(src, "core", "channel"))
        os.makedirs(os.path.join(src, "tests", "hostile"))
        os.makedirs(os.path.join(src, "tools"))
        os.makedirs(os.path.join(src, "docs"))
        open(os.path.join(src, "tools", "check-hostile-cases.py"), "w").write("# stand-in\n")
        os.symlink(os.path.abspath(__file__), os.path.join(src, "tests", "hostile", "hh_claim.py"))
        hdr = os.path.join(src, "core", "channel", "x.c")
        cml = os.path.join(src, "core", "channel", "CMakeLists.txt")
        marker = os.path.join(work, RAN)
        test_build = b"\0tests only (gazpacho-test)\0--test-never-fund\0"

        def run_case(code, switch, cmake="", binary=None, tree=None):
            open(hdr, "w").write(code + "\n")
            open(cml, "w").write(cmake + "\n")
            open(exe, "wb").write((test_build if binary is None else binary) +
                                  (b"--test-withhold-fulfil\0" if switch else b""))
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = run(exe, tree or src, work, "")
            return rc, buf.getvalue()
        f1 = "/* CE-1: D on the timeout */ /* CE-4 */ /* SG-1 */ /* SG-2 */"
        rest = "/* CE-3: the hold */ int gz_member_keeps_commitment; /* T-2 */ /* CE-5 */"
        rc, out = run_case("", False)
        check(rc == 0 and out.startswith("EXPECTED-RED HH-12: ") and all(f in out for f in ("F1", "F2", "F3", "F4", "F5"))
              and "OWNER-PENDING HH-12" in out, "probe: nothing built: expected red naming F1 to F5, owner-pending rows")
        rec = open(marker, encoding="utf-8").read() if os.path.exists(marker) else ""
        check(rec == ran_record(exe, src) and rec.startswith("HH-12 ran its oracle\n") and
              "verdict EXPECTED-RED HH-12: missing F1 " in rec and "oracle 11 rows sha256 " in rec,
              "ran-marker: a red run writes WORK/ran, the record the coverage check recomputes")
        rc, out = run_case(f1, False)
        check(rc == 0 and "F1 " not in out and "F2 " in out, "probe: #354's pieces cited: F1 no longer missing")
        rc, out = run_case("int GZ_CH_CLAIM_DELAY_MIN; int gz_ch_claim_ladder_ok; /* SG-1 */ /* SG-2 */", False)
        check(rc == 0 and "F1 " not in out, "probe: #354's real names: F1 found")
        rc, out = run_case("/* CE-1 */ /* CE-4 */", False)
        check(rc == 0 and "F1 " in out, "probe: half of F1 is not F1")
        rc, out = run_case(f1 + " /* CE-3 */ int gz_member_keeps_commitment;", False)
        check(rc == 0 and "F2 " not in out, "probe: CE-3 built under another name, citing its piece: F2 found")
        rc, out = run_case(f1, False, "add_test(NAME chan_hold_runs COMMAND x) # CS-23b: the hold on regtest")
        check(rc == 0 and "F2 " not in out, "probe: CE-3's acceptance test CS-23b registered: F2 found")
        rc, out = run_case(f1, False, "# CS-23b, not registered here")
        check(rc == 0 and "F2 " in out, "probe: a CS id in a CMake file that registers nothing does not count")
        rc, out = run_case(f1 + " /* TF-T2 */ /* WT-T25 */ /* CS-11a */ /* XCE-3 */", False,
                           "add_test(NAME y COMMAND y) # CS-11a CS-190")
        check(rc == 0 and all(f in out for f in ("F2 ", "F3 ", "F4 ")),
              "probe: longer ids (TF-T2, WT-T25, CS-11a, XCE-3, CS-190) are not the pieces")
        rc, out = run_case(f1, False, "add_test(NAME z COMMAND z) # CS-11: a tower publishes the rungs\n# CS-19")
        check(rc == 0 and "F3 " not in out and "F4 " not in out, "probe: CS-11 and CS-19 registered: F3 and F4 found")
        rc, out = run_case(f1 + " " + rest, True)
        check(rc == 1 and out.startswith("FAIL HH-12: every feature") and not os.path.exists(marker),
              "probe: every feature present: the case fails, and leaves no ran-marker")
        # Re-check 2, R2-M2: the flip is forced by the behaviours, not by the switch name alone.
        rc, out = run_case(f1 + " " + rest, False)
        check(rc == 1 and out.startswith("FAIL HH-12: F1 to F4 are present"),
              "probe: F1 to F4 present, P6q absent: the case fails (%s)" % out.strip()[:60])
        rc, out = run_case(f1, True)
        check(rc == 1 and "P6q" in out, "probe: P6q built with features still missing: the case fails")
        # Re-check 2, R2-M1: a command given another binary or another tree fails, it does not hide a feature.
        rc, out = run_case(f1 + " " + rest, True, binary=b"\0release gazpacho\0")
        check(rc == 1 and "not the test build" in out and not os.path.exists(marker),
              "self-check: the release binary in place of gazpacho-test: the case fails")
        rc, out = run_case(f1 + " " + rest, True, tree=os.path.join(src, "docs"))
        check(rc == 1 and "not this tree" in out and not os.path.exists(marker),
              "self-check: SOURCE_DIR pointed at docs/: the case fails")
        rc, out = run_case("", False, binary=b"")
        check(rc == 1 and "not the test build" in out, "self-check: a missing binary fails the case")
        open(os.path.join(src, "tests", "hostile", "x.c"), "w").write(rest)
        rc, out = run_case(f1, False)
        check(rc == 0 and "F2 " in out, "probe: the suite's own files are not the feature")
    rows = oracle_rows()
    check(oracle_errors(rows) == [], "the case's oracle run (oracle_rows) gives EXPECTED and EXACT exactly")
    bad = [(i, (g[0], g[1], g[2], g[3] + (1 if i == 0 else 0)) + g[4:], r) for i, g, r in rows]
    check(oracle_errors(bad) != [], "the case's oracle check refuses one sat off in one row")
    # Re-check 3 nit: no fixed list of this tree's missing features (a feature PR must not have to edit the
    # suite's script); the probe's ids are in order, and some are missing exactly while HH-12 is listed red.
    rc_tree = [f for f, _w in probe(os.devnull, os.path.join(HERE, "..", ".."))]
    with open(os.path.join(HERE, "expected-red.txt"), encoding="utf-8") as fh:
        listed = any(x.startswith("HH-12 ") for x in fh)
    check(rc_tree == [f for f in ("F1", "F2", "F3", "F4", "F5") if f in rc_tree] and bool(rc_tree) == listed,
          "probe: this tree misses %s; HH-12 listed red: %s" % (rc_tree or "nothing", listed))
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
