#!/usr/bin/env python3
"""Griefing, jamming and denial of service: who can hurt whom, at what cost.

Model for docs/design-2026-12/GRIEFING-AUDIT.md. Read only: no network, no data files, no product
code. It prices every vector of the audit in sats, and in dollars at a stated price, at markets of
1 / 5 / 20 / 100 sat/vB, for the solo tree of T1 (`channel_sat` 100,000) at 4, 16 and 64 members.

The on-chain cost functions (the tree, a forced exit, an I-2 stall, a straggler, a member's own
exit) reproduce `tools/hostecon/model.py` of PR #367 (HOST-ECONOMICS.md, branch host-economics) at
commit 08e3a6b4 (its round 3: the HTLC-timeout's 330-sat anchor is host money, and an own exit
includes the host's sweep) term for term, so that this tool runs on main without that branch;
`--check` asserts that commit's published table 3.2 and 2.9 to the sat (HE_32, HE_29 below), so any
drift between the two models fails here. A re-pin to a later #367 is a change to HE_PIN and the two
tables.

usage:
  python3 -I tools/grief/model.py              all tables (the document's)
  python3 -I tools/grief/model.py --check      self-checks only
  options: --price USD (default 100000)

Terms (per seat, that is per member channel, unless marked):
  f        the market fee rate when the spend happens, sat/vB
  R        the host's prepaid tree rate (terms.md term 32): #363's proposed rule, as #367 uses it
  stall    the host forces out a member that took an incoming payment's lock and neither releases
           nor fails it (I-2's patience, #361 D-claim2-7): path, commitment with the payment
           output, sweep and the HTLC-timeout with a child
  straggler a member that neither renews nor closes: path plus the cheaper of the host's commitment
           and sweep, or leaving the channel output to pay the member its capacity at E
Marks: [C] spec or merged study; [PR n] an open pull request; [A] an assumption, named below.
"""
import math
import sys

# ---------------------------------------------------------------- constants, as #367
ANCHOR_TREE = 240          # [C] P2A on every tree transaction and payout (exit.md 0)
ANCHOR_HOST_CM = 240       # [C] P2A on the host's commitment
ANCHOR_MEMBER_CM = 330     # [C] member-keyed anchor on the member's commitment, host-funded
PAYOUT_VB = 125            # [C] P(R) is sized at 125 vB (exit.md 5.9)
COMMIT_VB = 197            # [C] channel.md 6.4: the commitment with no payment output
SWEEP_VB = 137             # [C] channel.md 6.3: C_sweep, about 137 vB
CHILD_VB = 153             # [PR 348] TOWER-FEE.md 1: a P2A child, one coin in, change out
HTLC_VB = 219              # [C] CLAIM-SAFETY.md 1.3 item 2: V_htlc, fee 0, 330-sat keyed anchor
HTLC_OUT_VB = 43           # [C] a payment output adds 43 vB to a commitment
CLAIM_VB = 152             # [C] CLAIM-SAFETY 1.4: the member's claim of a payment output, 152 vB
CHANNEL_SAT = 100_000      # [C] terms.md T1 `channel_sat`
HTLC_MIN = 2_220           # [C] channel.md 1.2 `htlc_min`: below it a payment has no output (trimmed)
PAY_MAX = 200_000          # [C] payment_max_sat in production builds (NO-REFUSALS 2.4, R48)
BURN_SINCE_2017 = 212_000  # [C] CLAIM-SAFETY 0 item 5: the worst claim burn since 2017
C_M_SIGNET = 58            # [PR 361] payment.md: c_m, the member's final delta, signet worked values
D_WINDOW = 144             # [PR 354] CLAIM-SAFETY 1.4: window D on real factories
A_SIGNET = 6               # [C] exit.md 4.3: A
C_EXT_SIGNET = 228         # [PR 361] payment.md: c_ext, the external invoice's delta, signet worked values
UPSTREAM_LOCK = C_M_SIGNET + D_WINDOW + A_SIGNET  # the host fails upstream after h_out + D + A
B_SIGNET = 3                # [C] exit.md 4.3: B
M_HOST_SIGNET = 8          # [C] exit.md 4.3: M_host
S_SET = 24                 # [A] M12's settle margin S_set: blocks the host's node needs after a
                           # settle to collect a public upstream payment on chain if its peer is
                           # silent; a placeholder like K_out (payment.md, 24) until measured (HN-OP-2)
# M12's upstream deadline U for a public payer, in blocks after h_out: h_ext - K_node - S_set, with
# h_out = h_ext - Delta_ext and Delta_ext = A + (B - 1) + M_host + K_node + D ([PR 361] payment.md
# PW-14 at 4fb1fa44); the member computes it from its own constants (the wallet's floor U_w)
TRIMMED_U_AFTER_OUT = D_WINDOW + A_SIGNET + (B_SIGNET - 1) + M_HOST_SIGNET - S_SET
TRIMMED_UPSTREAM_HOLD = C_M_SIGNET + TRIMMED_U_AFTER_OUT  # a trimmed stall's upstream slot, offer to U

MEMBERS = (4, 16, 64)
FEES = (1, 5, 20, 100)

# ---------------------------------------------------------------- limits from the specs
MAX_ACCEPTED_HTLCS = 4     # [C] channel.md 7.5: 1.0.0 default and maximum, each direction
HOLD_MAX_S = 600           # [C] payment.md PW-D6: the host holds a public payment at most 600 s
UNPROTECTED_MAX = min(10_000, CHANNEL_SAT // 100)  # [C] channel.md 1.2: 1% of the channel, at most
                           # 10,000 sat: 1,000 in the standard factory
JOIN_FEE_T1_MAX = 2_000    # [C] terms.md T1: joining fee 0 to 2,000 sat, taken from the first
                           # payment the member receives (term 64), so a seat that never settles
                           # an incoming payment pays none of it
STATE_BLOB = 9_216         # [C] watchtower.md WT-3: state_blob_size under the ladder profile
SEALED_BLOB = 9_232        # [C] watchtower.md WT-3: a counting tower's max_blob must be at least this
BLOB_MB_PER_1000 = 18.46   # [C] watchtower.md WT-3: 18.46 MB of state blobs per 1,000 payments
TOWER_BYTES_PER_PAYMENT = 20_544  # [C] channel.md, changes of 2026-12-17 (rev306a L2): 20,544,000
                           # bytes per 1,000 payments at a tower, backup blobs included
BLOBS_PER_PAYMENT = 4      # [R] two revoked host states per committed-then-failed payment, each a
                           # state blob and a backup blob (watchtower.md 2.4: stored under a session)
MAX_BLOBS_SESSION = 20_000  # [C] watchtower.md 11: the public tower's max_blobs_per_session
I2_PATIENCE = 15           # [PR 361] D-claim2-7: the host forces after 15 blocks from an honest
                           # offer (6 at the least expiry)
RELEASE_DEADLINE = 46      # [C] NO-REFUSALS 2.3 / CLAIM-SAFETY 9.6: h - A about 46 blocks under (b')
N_CAP = (50_000, 67_000)   # [PR 369] proposal N's cap lines (49,999 / 66,999 destroyed at most)
T2_BASE_MSAT = 1_000       # [C] terms.md T2: fee base 1,000 msat
T2_PPM = 1_000             # [C] terms.md T2: fee proportional 1,000 millionths
COVER_F = 20_000           # [PR 369] COVER-1.0 0W.7 (5953a9fa): capped cover F per covered payment,
                           # S = 1 covered payment with signed rungs per seat; the drain is F + 330

# ---------------------------------------------------------------- assumptions, named
CAPITAL_RATE = 0.05        # [A] cost of capital a year, as #367
BLOCKS_YEAR = 52_560
CLTV_HOLD = 2_016          # [A] how long an outside node may hold an HTLC it was sent: the
                           # common max_total_cltv_expiry_delta of LND, CLN and Eclair (#361 I-1)
PUBLIC_SLOTS = (483, 30)   # [A] slots on one public channel: BOLT 2's maximum, and a lower
                           # setting many nodes use
PAY_MIN = 1                # [A] the smallest payment a griefer sends where term 74 is absent
TOWER_USD_GB_MONTH = 0.02  # [A] storage price for a tower operator, dollars per GB-month
TOWER_BUDGETS_GB = (100, 1_000)  # [A] the free public tower's total storage budget (watchtower.md
                           # 11 names a budget, not its size)
SPAM_RATE = 1.0            # [A] committed-then-failed payments a second one channel carries
FAIL_BUDGET_DAY = 1_000    # [A] M10 (round 5): member-to-member sends a seat makes that the payee member fails
                           # (its own sends that fail, its fail-backs of its own invoices, its
                           # withheld fulfils) per day before its own new sends and invoice
                           # requests wait; never counted against the payee of a payer's failure
F_CALM = 1                 # [A] the rate of a calm night, for a close scheduled with slack (#368
                           # D-feetime-3)


def ceil_div(a, b):
    return -(-a // b)


def fee(rate_svb, vb):
    """Fee rounded up per transaction, as terms.md 4.2 (rate in sat/vB, may be fractional)."""
    kvb = round(rate_svb * 1000)
    return ceil_div(kvb * vb, 1000)


def P(R):
    """The payout reserve P(R) = ceil(R x 125) + 240 (exit.md 5.9)."""
    return fee(R, PAYOUT_VB) + ANCHOR_TREE


def R_rule(f):
    """#363's proposed rule min(5, max(2, ceil(q90))), q90 taken as the market (as #367)."""
    return min(5, max(2, math.ceil(f)))


def node_vb(k):
    """A tree transaction with k outputs (terms.md 4.2b fee(k)): 81 + 43k vB."""
    return 81 + 43 * k


def t1_shape(n):
    """T1's shapes: [3] to 4 members, [4, 3] to 23, [4, 4, 3] to 64 (terms.md 11)."""
    return [3] if n <= 4 else [4, 3] if n <= 23 else [4, 4, 3]


def shape(levels, members, d=0):
    """terms.md 4.2's split rule with 4.2b's solo channel (as tools/spec-vectors.py so_shape)."""
    a = levels[d] if d < len(levels) else levels[-1]
    m = len(members)
    if a == 3 and m == 1:
        return ("chan", members[0], d)
    if a == 3:
        sizes = [m // 2, m - m // 2]
    else:
        sizes, rem = [], m
        for j in range(a):
            if rem == 0:
                break
            cc = min(rem, -(-rem // (a - j)))
            sizes.append(cc)
            rem -= cc
    kids, at = [], 0
    for s in sizes:
        kids.append(shape(levels, members[at:at + s], d + 1))
        at += s
    return ("node", d, kids)


def nodes(t):
    return [] if t[0] == "chan" else [t] + sum((nodes(k) for k in t[2]), [])


def need(t, c, R):
    if t[0] == "chan":
        return c
    return sum(need(k, c, R) for k in t[2]) + fee(R, node_vb(len(t[2]))) + ANCHOR_TREE


def paths(t, acc=()):
    if t[0] == "chan":
        return {t[1]: list(acc)}
    out = {}
    for k in t[2]:
        out.update(paths(k, acc + (len(t[2]),)))
    return out


class Factory:
    """One solo-tree factory of n members at prepaid rate R (as #367's Factory)."""

    def __init__(self, n, R, channel=CHANNEL_SAT):
        # R is a term frozen at creation (terms.md term 32): every later cost uses this R
        self.n, self.R, self.channel = n, R, channel
        self.tree = shape(t1_shape(n), list(range(n)))
        self.c = channel + P(R)
        self.funding = need(self.tree, self.c, R)
        self.all_nodes = nodes(self.tree)
        pth = paths(self.tree)
        self.path_ks = max(pth.values(), key=lambda p: sum(node_vb(k) for k in p))
        self.lock_overhead = self.funding / n - channel

    def bump(self, f, vb, prepaid):
        """The host's outlay to get vb vbytes, prepaid `prepaid`, mined at f: a 153-vB child
        that also spends the 240-sat anchor."""
        if f <= self.R:
            return 0
        return max(0, fee(f, vb + CHILD_VB) - prepaid - ANCHOR_TREE)

    def tx_cost(self, f, k):
        v = node_vb(k)
        return fee(self.R, v) + ANCHOR_TREE + self.bump(f, v, fee(self.R, v))

    def path_cost(self, f):
        return sum(self.tx_cost(f, k) for k in self.path_ks)

    def commit_and_sweep(self, f, htlcs=0):
        R, cvb = self.R, COMMIT_VB + HTLC_OUT_VB * htlcs
        return (fee(R, cvb) + ANCHOR_HOST_CM + self.bump(f, cvb, fee(R, cvb))
                + fee(max(f, 1), SWEEP_VB))

    def htlc_timeout(self, f):
        """The host's HTLC-timeout (219 vB, fee 0) with a 153-vB child that spends its 330-sat
        anchor. The anchor is host money (channel.md 0 item 13, 4.5), so it is counted, as #367's
        round 3 counts it."""
        return ANCHOR_MEMBER_CM + max(0, fee(max(f, 1), HTLC_VB + CHILD_VB) - ANCHOR_MEMBER_CM)

    def forced_exit(self, f):
        return self.path_cost(f) + self.commit_and_sweep(f)

    def stall(self, f, htlcs=1):
        """I-2's forced exit with `htlcs` withheld payment outputs, each timed out on chain."""
        return (self.path_cost(f) + self.commit_and_sweep(f, htlcs)
                + htlcs * self.htlc_timeout(f))

    def straggler(self, f, b=0):
        return self.path_cost(f) + min(self.commit_and_sweep(f), self.channel - b + P(self.R))

    def own_exit(self, f):
        """What a member leaving alone costs the host: its prepaid fees and anchors, and its sweep
        of its own output on the member's commitment at the market (as #367's round 3)."""
        R = self.R
        txs = [node_vb(k) for k in self.path_ks] + [COMMIT_VB]
        return (sum(fee(R, v) for v in txs) + ANCHOR_TREE * len(self.path_ks) + ANCHOR_MEMBER_CM
                + fee(max(f, 1), SWEEP_VB))

    def member_exit_fees(self, f):
        """What a member pays itself to leave alone at f (exit.md 5.10a, as #367)."""
        R = self.R
        out = sum(self.bump(f, node_vb(k), fee(R, node_vb(k))) for k in self.path_ks)
        if f > R:
            out += max(0, fee(f, COMMIT_VB + CHILD_VB) - fee(R, COMMIT_VB) - ANCHOR_MEMBER_CM)
        return out + fee(max(f, 1), SWEEP_VB)

    def stall_trimmed(self, f, p):
        """I-2's forced exit for withheld payments below htlc_min, together p: no payment output,
        so nothing to time out or claim. p is in the host's commitment fee, which lowers the child
        bump the commitment needs; the close recovers nothing."""
        R = self.R
        prepaid = fee(R, COMMIT_VB) + p
        commit = prepaid + ANCHOR_HOST_CM + self.bump(f, COMMIT_VB, prepaid)
        return self.path_cost(f) + commit + fee(max(f, 1), SWEEP_VB)

    def stall_mixed(self, f, htlcs, p_trim):
        """A forced close at f whose commitment carries `htlcs` payment outputs (each resolved on
        chain by the host's second-stage transaction) and trimmed payments together p_trim as fee
        (they lower the commitment's child bump; nothing recovers them). stall_mixed(f, j, 0) is
        stall(f, j) and stall_mixed(f, 0, p) is stall_trimmed(f, p). The host's claim of a payment
        the member offered (an outgoing payment, with the preimage) is priced as its HTLC-timeout:
        the same second-stage template with its 330-sat anchor [A]."""
        R, cvb = self.R, COMMIT_VB + HTLC_OUT_VB * htlcs
        prepaid = fee(R, cvb) + p_trim
        commit = prepaid + ANCHOR_HOST_CM + self.bump(f, cvb, prepaid)
        return (self.path_cost(f) + commit + fee(max(f, 1), SWEEP_VB)
                + htlcs * self.htlc_timeout(f))

    def late_close_with_output(self, f):
        """A later forced close that still carries a written-off payment's output: the member
        claims it with the secret, so the host builds no HTLC-timeout (path, commitment + 43 vB,
        sweep)."""
        return self.path_cost(f) + self.commit_and_sweep(f, 1)

    def cover_drain(self, f, withheld=0):
        """Only under #369's capped cover: the seat's one covered released payment is burned by
        its highest free rung on the host's commitment (F + 330 to fees; no HTLC-timeout for it),
        and `withheld` more payments are timed out as in a stall."""
        k = 1 + withheld
        return (self.path_cost(f) + self.commit_and_sweep(f, k) + withheld * self.htlc_timeout(f)
                + COVER_F + ANCHOR_MEMBER_CM)

    def all_stalled(self, f):
        """Every member of the factory stalls one payment at once: every tree transaction once,
        and per member its commitment with the payment output, its sweep and its HTLC-timeout."""
        tree = sum(self.tx_cost(f, len(x[2])) for x in self.all_nodes)
        return tree + self.n * (self.commit_and_sweep(f, 1) + self.htlc_timeout(f))

    def failure_at_E(self, b=0):
        return (self.channel - b) + self.lock_overhead

    def all_silent(self, f):
        """Every member of the factory silent at once (mass straggling): every tree transaction
        published once, shared nodes paid once, and per member the cheaper of its commitment and
        sweep or its channel output paid to it at E."""
        tree = sum(self.tx_cost(f, len(x[2])) for x in self.all_nodes)
        per = min(self.commit_and_sweep(f), self.channel + P(self.R))
        return tree + self.n * per


def usd(sat, price):
    return sat * price / 1e8


def fx(n, f):
    return Factory(n, R_rule(f))


def capital_cost(sat, blocks, rate=CAPITAL_RATE):
    return sat * rate * blocks / BLOCKS_YEAR


def host_fee_msat(amount_sat):
    """terms.md T2's host fee on one payment, in msat."""
    return T2_BASE_MSAT + amount_sat * 1000 * T2_PPM // 1_000_000


# ---------------------------------------------------------------- vectors, priced
def write_off_threshold(n, f, f_later=1, hostile_after=True):
    """The largest untrimmed p for which the host's write-off (fail upstream, stay off chain, let
    the member claim p later) costs it less than forcing now. A member that stays hostile must
    still be forced later (at f_later, in the same factory, so at the same R), and that close
    still carries the payment's output; one that cooperates afterwards costs nothing more."""
    F = fx(n, f)
    now = F.stall(f)
    later = F.late_close_with_output(f_later) if hostile_after else 0
    return max(0, now - later)


def burn_cap(b=0):
    """V7: the largest burn of a released payment's claim the host's choice of moment can cause:
    CLAIM-SAFETY's worst since 2017, capped by `payment_max_sat` and by L2 (balance + pending
    incoming <= channel_sat), less the 330-sat anchor."""
    return min(BURN_SINCE_2017, PAY_MAX, CHANNEL_SAT - b) - ANCHOR_MEMBER_CM


def burn_rate(burn):
    """The fee rate at which the claim (152 vB) burns `burn`: (p - 330) / 152 sat/vB."""
    return burn / CLAIM_VB


def m12_loop_per_day(k=MAX_ACCEPTED_HTLCS, p=HTLC_MIN - 1, round_blocks=I2_PATIENCE):
    """The first form of M12 (write off a trimmed payment, keep the channel and credit a late
    fulfil): a self-routing seat withholds k trimmed payments, the host fails them upstream at its
    date (the sender is refunded), the seat then fulfils and is credited k x p, and repeats. Sat per
    seat per day."""
    return 144 / round_blocks * k * p


def m12_stuck(n, f_create, f_calm=F_CALM, k=MAX_ACCEPTED_HTLCS, p=HTLC_MIN - 1):
    """M12 (round 5), the attacker's worst case: the seat holds k trimmed payments past the host's
    upstream deadline U and never fails them. The host has failed them upstream at U (the sender
    is refunded) and credits no fulfil after U, so nothing is taken; the slots stay occupied, and
    the k payments are lost as fee only when the seat's channel ends. Priced with that end as a
    forced close at f_calm, at a moment the host chooses (the seat cannot close cooperatively with
    payments pending). The factory keeps the R frozen at its creation (terms.md term 32)."""
    return Factory(n, R_rule(f_create)).stall_trimmed(f_calm, k * p)


def m12_orderings(n, f, p=HTLC_MIN - 1, others=1):
    """M12 (round 5) with one trimmed payment p held past the host's PM-13 date and `others` other
    pending (untrimmed) payments; factory created and stall at f. The host's cost in each case:
      resent_early  an honest member that released before its L8a date (a crash before the
                    commitment) resends its fulfil, and it reaches the host before U: credited as
                    normal, the host fulfils upstream; 0;
      unreleased    an honest member that had not released is back after its L8a date: PM-16
                    (#361) fails the payment back, the host fails upstream and the payer is
                    refunded; 0 to the host, nobody loses (unreleased_loss);
      resent_late   an honest member that released before its L8a date resends its fulfil only
                    after U: the host's warning (trimmed_written_off), the wallet fails the payment
                    back (channel.md 12.1 as amended); 0 to the host, p unpaid to the member
                    (member_late), the payer not charged;
      honest_r4     round 4 with channel.md 12.1 as written: the honest wallet resends the fulfil at
                    every reconnection, so its other payment is stranded and the host is forced at
                    that payment's deadline, at f;
      stuck         an attacker that never fails it: p lost at the seat's end, a calm close at a
                    moment the host chooses;
      insists       an attacker that resends the late fulfil, or withholds the other payment: forced
                    at the other payment's deadline, at f;
      today         no M12 (PM-13), honest or attacker: forced at once, at f."""
    F = Factory(n, R_rule(f))
    forced = F.stall_mixed(f, others, p)
    stuck = F.stall_trimmed(F_CALM, p)
    return {"resent_early": 0, "unreleased": 0, "unreleased_loss": 0, "resent_late": 0,
            "member_late": p, "honest_r4": forced,
            "stuck": stuck, "insists": forced, "today": forced}


def tower_budget_fill(budget_gb, channels, rate=SPAM_RATE):
    """The free public tower's whole budget filled by committed-then-failed payments pushed into
    `channels` members' channels at `rate` a second each: payments needed, and hours."""
    pays = budget_gb * 1e9 / TOWER_BYTES_PER_PAYMENT
    return pays, pays / (channels * rate) / 3600


def n_destroyed_per_seat(cap, room):
    """Under N: what one seat's withheld sub-cap payments let it destroy in one close: up to
    L3's four slots, each below the cap, and together at most the room (L2: balance + pending
    incoming <= channel_sat)."""
    return min(MAX_ACCEPTED_HTLCS * (cap - 1), room)


def seats_to_jam(slots):
    return ceil_div(slots, MAX_ACCEPTED_HTLCS)


def tower_fill(payments):
    """MB of state blobs a member's update stream puts on each of its towers (WT-3)."""
    return payments * BLOB_MB_PER_1000 / 1000


def tower_spam_cost(payments, amount=PAY_MIN):
    """What an outsider pays to push `payments` updates into one member's channel: the payments
    themselves (a gift to the member) and the host's fee on each, in sat."""
    return payments * amount + ceil_div(payments * host_fee_msat(amount), 1000)


# ---------------------------------------------------------------- tables
def row(cells):
    return "| " + " | ".join(str(c) for c in cells) + " |"


def n0(x):
    return f"{int(round(x)):,}"


def money(x, price):
    d = usd(x, price)
    return f"{n0(x)} (${d:,.2f})" if d < 100 else f"{n0(x)} (${d:,.0f})"


def table_A(price):
    print("## A. What one incident costs, per seat, 16 members")
    print()
    print(row(["Incident", "Who pays", "f = 1", "f = 5", "f = 20", "f = 100"]))
    print(row(["---"] * 6))
    lines = [
        ("Straggler (silent, no renewal): path + cheaper of force or E", "host",
         lambda F, f: F.straggler(f)),
        ("I-2 stall, one withheld incoming payment", "host", lambda F, f: F.stall(f, 1)),
        (f"I-2 stall, one trimmed payment (below {HTLC_MIN:,}): close + p lost, at p = {HTLC_MIN - 1:,}",
         "host", lambda F, f: F.stall_trimmed(f, HTLC_MIN - 1)),
        ("I-2 stall, four withheld (L3's maximum)", "host", lambda F, f: F.stall(f, 4)),
        ("Each further withheld payment in the same close", "host",
         lambda F, f: F.stall(f, 2) - F.stall(f, 1)),
        ("Each timed-out payment's second-stage sweep (can wait for a calm night; at 1 sat/vB)",
         "host", lambda F, f: fee(1, SWEEP_VB)),
        ("Member leaves alone: the host's prepaid share lost and its sweep", "host",
         lambda F, f: F.own_exit(f)),
        ("Member leaves alone: its own fees above R", "member", lambda F, f: F.member_exit_fees(f)),
        ("Host left the seat to E: room and overhead lost", "host", lambda F, f: F.failure_at_E()),
    ]
    for name, who, fn in lines:
        print(row([name, who] + [money(fn(fx(16, f), f), price) for f in FEES]))
    print()


def table_B(price):
    print("## B. Stall and straggler cost by factory size")
    print()
    print(row(["Members", "f", "R", "Straggler", "I-2 stall (1)", "I-2 stall (4)",
               "All members silent at once, per member", "Whole factory left to E, per member"]))
    print(row(["---"] * 8))
    for n in MEMBERS:
        for f in FEES:
            F = fx(n, f)
            print(row([n, f, F.R, n0(F.straggler(f)), n0(F.stall(f, 1)), n0(F.stall(f, 4)),
                       n0(F.all_silent(f) / n), n0(F.failure_at_E())]))
    print()


def table_C(price):
    print("## C. Sybil seats: n seats under one attacker, 16-member factories")
    print()
    print(row(["Seats", "Attacker's cost (seats are free; join fee unpaid)",
               "Host, straggling, f = 5", "Host, stalls, f = 5", "Host, stalls, f = 20",
               "Host, stalls, f = 100", "Extra under N (four slots, at most the room)"]))
    print(row(["---"] * 7))
    F5, F20, F100 = fx(16, 5), fx(16, 20), fx(16, 100)
    room = F5.channel - fee(F5.R, COMMIT_VB) - ANCHOR_MEMBER_CM
    nd = n_destroyed_per_seat(N_CAP[0], room)
    for s in (1, 16, 64, 256):
        print(row([f"{s}, one per factory (upper bound)", "0 sat + capital time",
                   money(s * F5.straggler(5), price), money(s * F5.stall(5), price),
                   money(s * F20.stall(20), price), money(s * F100.stall(100), price),
                   money(s * nd, price)]))
    print(row(["16, one whole factory (shared nodes)", "0 sat + capital time",
               money(F5.all_silent(5), price), money(F5.all_stalled(5), price),
               money(F20.all_stalled(20), price), money(F100.all_stalled(100), price),
               money(16 * nd, price)]))
    print()


def table_D(price):
    print("## D. The host's write-off: fail upstream, stay off chain (16 members)")
    print()
    print(row(["f now", "Force now (I-2 stall)", "Write-off cheaper below p, member cooperates after",
               "Write-off cheaper below p, member stays hostile (forced later at f = 1)",
               f"Trimmed p (below {HTLC_MIN:,}): forcing now costs, p included",
               f"Four trimmed: forcing now (4 x {HTLC_MIN - 1:,})",
               f"Four trimmed under M12, a seasoned seat that never fails them: lost at its end, closed at f = {F_CALM} when the host chooses, the factory's R",
               f"One trimmed under M12 (M3's one pending payment), never failed: lost at its end, closed at f = {F_CALM} when the host chooses, the factory's R"]))
    print(row(["---"] * 8))
    for f in FEES:
        F = fx(16, f)
        print(row([f, n0(F.stall(f)), n0(write_off_threshold(16, f, hostile_after=False)),
                   n0(write_off_threshold(16, f)), f"{n0(F.stall_trimmed(f, HTLC_MIN - 1))} at p = {HTLC_MIN - 1:,}",
                   n0(F.stall_trimmed(f, 4 * (HTLC_MIN - 1))), n0(m12_stuck(16, f)),
                   n0(m12_stuck(16, f, k=1))]))
    print()
    print(row(["M12's first form (keep the channel, credit a late fulfil): the loop", "Value"]))
    print(row(["---"] * 2))
    print(row([f"Written off and then credited per round per seat (4 x {HTLC_MIN - 1:,})",
               n0(MAX_ACCEPTED_HTLCS * (HTLC_MIN - 1))]))
    print(row([f"Rounds a day (one per {I2_PATIENCE} blocks, I-2's date)", f"{144 / I2_PATIENCE:.1f}"]))
    print(row(["Taken from the host per seat per day", n0(m12_loop_per_day())]))
    print()


def table_E(price):
    print("## E. Slot and liquidity jamming")
    print()
    print(row(["Quantity", "Value"]))
    print(row(["---"] * 2))
    print(row(["Slots one seat can hold toward the host, each way (L3)", MAX_ACCEPTED_HTLCS]))
    for s in PUBLIC_SLOTS:
        print(row([f"Seats to fill one public channel of {s} slots with outgoing holds",
                   seats_to_jam(s)]))
    for bal in (10_000, 100_000):
        print(row([f"Capital cost of {n0(bal)} sat held {CLTV_HOLD} blocks, to each side (5% a year)",
                   money(capital_cost(bal, CLTV_HOLD), price)]))
    print(row([f"Capital cost of 100,000 sat held for I-2's patience ({I2_PATIENCE} blocks)",
               money(capital_cost(100_000, I2_PATIENCE), price)]))
    print(row(["The member's stall before the host must force (blocks, I-2)", I2_PATIENCE]))
    print(row(["Upstream slot and p held after a stall, external payment (c_m + D + A, blocks)",
               UPSTREAM_LOCK]))
    print(row(["  at most c_ext (signet worked values, blocks)", C_EXT_SIGNET]))
    print(row(["Upstream slots one stalling seat holds on the host's public channels", MAX_ACCEPTED_HTLCS]))
    print(row(["Longest the host holds a public payment before the member commits (s)", HOLD_MAX_S]))
    print()


def table_F(price):
    print("## F. Update spam against a member's towers")
    print()
    print(row(["Payments pushed into one channel", "State blobs per tower (MB)",
               "Tower sessions filled (20,000 blobs each; 4 blobs a payment, backups included)",
               "Attacker's cost, unknown hash sent from a member's channel (committed, then failed)",
               "Attacker's cost, settled at 1 sat each", "Tower storage a month"]))
    print(row(["---"] * 6))
    for k in (1_000, 10_000, 100_000):
        mb = tower_fill(k)
        print(row([n0(k), f"{mb:,.1f}", f"{k * BLOBS_PER_PAYMENT / MAX_BLOBS_SESSION:,.1f}",
                   "0 (no fee on failure; the payer seat's balance as capital)",
                   money(tower_spam_cost(k), price), f"${mb / 1000 * TOWER_USD_GB_MONTH:,.4f}"]))
    print()
    print(row(["The free public tower's whole budget (V8b)", "Failed payments to fill it",
               "Hours, 100 channels", "Hours, 1,000 channels", "Attacker's cost",
               f"Under M10 (round 5, {FAIL_BUDGET_DAY:,} member-to-member sends failed by the payee, per payer seat a day): payer seats to fill it in a day"]))
    print(row(["---"] * 6))
    for gb in TOWER_BUDGETS_GB:
        pays, h100 = tower_budget_fill(gb, 100)
        _, h1000 = tower_budget_fill(gb, 1_000)
        print(row([f"{gb:,} GB ({TOWER_BYTES_PER_PAYMENT:,} bytes a payment, {SPAM_RATE:g} a second a channel)",
                   n0(pays), f"{h100:,.1f}", f"{h1000:,.1f}",
                   "0 (no fee on failure; payer seats with a balance)", n0(ceil_div(math.ceil(pays), FAIL_BUDGET_DAY))]))
    print()


def table_G(price):
    print("## G. Ranking: worst cost to the victim per incident, 16 members, f = 100")
    print()
    print(row(["Rank", "Vector", "Victim", "Victim's cost", "Attacker's cost", "Exists today"]))
    print(row(["---"] * 6))
    F, F5 = fx(16, 100), fx(16, 5)
    room = F.channel - fee(F.R, COMMIT_VB) - ANCHOR_MEMBER_CM
    burn = burn_cap()
    items = [
        ("V9+V1: stall timed into a spike, four payments", "host", F.stall(100, 4),
         money(F.stall(100, 4), price), "0 sat (free seat)", "yes"),
        ("V1: stall, one withheld payment", "host", F.stall(100, 1), money(F.stall(100, 1), price),
         "0 sat (free seat)", "yes"),
        ("V2: silent seat, no renewal (only if the wind-down's whole slack sits in a spike; "
         f"{n0(F5.straggler(5))} at 5)", "host", F.straggler(100), money(F.straggler(100), price),
         "0 sat (free seat)", "yes"),
        (f"V7: host chooses the moment; a released payment's claim burns up to p - 330 (L2: p at most "
         f"channel_sat; needs about {burn_rate(burn):,.0f} sat/vB)", "member", burn,
         money(burn, price), "its own close in that stretch (more than 153,300)",
         "yes (CLAIM-SAFETY 0 item 5)"),
        ("V7: host freezes or censors; the member waits for E", "member", 0,
         "time: to E (up to the life + wind-down); leaving alone costs min(b, its fees)",
         "the member's custom; its room at E", "yes"),
        ("V1 under N: four withheld sub-cap payments destroyed, plus the close", "host",
         F.stall(100, 4) + n_destroyed_per_seat(N_CAP[0], room),
         money(F.stall(100, 4) + n_destroyed_per_seat(N_CAP[0], room), price), "0 sat",
         "only under N"),
        (f"V12a: cover drain, one covered payment burned (F + 330) and three withheld", "host",
         F.cover_drain(100, 3), money(F.cover_drain(100, 3), price), "0 sat (free seat)",
         "only under #369's cover"),
    ]
    items.sort(key=lambda t: -t[2])
    for i, (v, who, _, shown, att, today) in enumerate(items, 1):
        print(row([i, v, who, shown, att, today]))
    print()


def table_H(price):
    print("## H. Under #369's capped cover (F = 20,000): the drain per seat, 16 members")
    print()
    print(row(["f", "I-2 stall (4)", "Cover drain alone (one covered payment burned)",
               "Cover drain and three withheld", "Worst per seat", "16 seats, one per factory"]))
    print(row(["---"] * 6))
    for f in FEES:
        F = fx(16, f)
        worst = max(F.stall(f, 4), F.cover_drain(f, 3))
        print(row([f, n0(F.stall(f, 4)), n0(F.cover_drain(f, 0)), n0(F.cover_drain(f, 3)),
                   n0(worst), money(16 * worst, price)]))
    print()


def table_I(price):
    print("## I. M12 with the seat's other pending payments: honest members and attackers (16 members, "
          "one trimmed payment of 2,219 past the host's date, one other payment pending)")
    print()
    print(row(["f (stall and factory)", "R",
               "Honest, released before its L8a date (a crash), fulfil resent before U: host's cost",
               "Honest, not yet released, back after its L8a date: fails it back under PM-16, the payer refunded: host's cost",
               "Honest, not yet released, back after its L8a date: anyone's loss",
               "Honest, released before its L8a date, fulfil resent after U: fails it on the host's warning (12.1 amended): host's cost",
               "Honest, released before its L8a date, fulfil resent after U: the member's loss (unpaid; the payer is not charged)",
               "Honest under round 4 and 12.1 as written: resends the fulfil, forced at the other payment's deadline, at f",
               f"Attacker never fails it: p lost at the seat's end, closed at f = {F_CALM} when the host chooses",
               "Attacker resends the late fulfil or withholds the other payment: forced at its deadline, at f",
               "Today, no M12, honest or attacker: forced at once, at f"]))
    print(row(["---"] * 11))
    for f in FEES:
        o = m12_orderings(16, f)
        print(row([f, R_rule(f), n0(o["resent_early"]), n0(o["unreleased"]), n0(o["unreleased_loss"]),
                   n0(o["resent_late"]), n0(o["member_late"]),
                   n0(o["honest_r4"]), n0(o["stuck"]), n0(o["insists"]), n0(o["today"])]))
    print()


TABLES = (table_A, table_B, table_C, table_D, table_E, table_F, table_G, table_H, table_I)


# ---------------------------------------------------------------- self-checks
# #367 HOST-ECONOMICS.md 3.2 at HE_PIN, columns Own exit (host's prepaid and its sweep) / Forced
# exit / Straggler / I-2 stall forced out / working capital lost / overhead lost:
# (members, f) -> (own exit, forced, straggler, stall, room, overhead)
HE_PIN = "08e3a6b4"
HE_32 = {
    (4, 1): (2_009, 1_919, 1_919, 2_377, 99_276, 1_644),
    (4, 5): (4_150, 4_060, 4_060, 6_135, 98_685, 2_986),
    (4, 20): (6_205, 22_540, 22_540, 30_840, 98_685, 2_986),
    (4, 100): (17_165, 112_700, 112_700, 154_200, 98_685, 2_986),
    (16, 1): (2_755, 2_665, 2_665, 3_123, 99_276, 1_691),
    (16, 5): (5_655, 5_565, 5_565, 7_640, 98_685, 3_080),
    (16, 20): (7_710, 30_660, 30_660, 38_960, 98_685, 3_080),
    (16, 100): (18_670, 153_300, 153_300, 194_800, 98_685, 3_080),
    (64, 1): (3_501, 3_411, 3_411, 3_869, 99_276, 1_703),
    (64, 5): (7_160, 7_070, 7_070, 9_145, 98_685, 3_104),
    (64, 20): (9_215, 38_780, 38_780, 47_080, 98_685, 3_104),
    (64, 100): (20_175, 193_900, 193_900, 235_400, 98_685, 3_104),
}
# #367 2.9 at HE_PIN: the member's own exit fees at 5 / 20 / 100 sat/vB, 16 members
HE_29 = {5: 685, 20: 25_690, 100: 148_330}


def self_check():
    errs = []

    def eq(a, b, what):
        if a != b:
            errs.append(f"{what}: {a} != {b}")

    for (n, f), (own, forced, strag, stall, room, over) in HE_32.items():
        F = fx(n, f)
        eq(F.own_exit(f), own, f"own exit n={n} f={f}")
        eq(F.forced_exit(f), forced, f"forced exit n={n} f={f}")
        eq(F.straggler(f), strag, f"straggler n={n} f={f}")
        eq(F.stall(f), stall, f"stall n={n} f={f}")
        eq(F.channel - fee(F.R, COMMIT_VB) - ANCHOR_MEMBER_CM, room, f"room n={n} f={f}")
        eq(round(F.lock_overhead + fee(F.R, COMMIT_VB) + ANCHOR_MEMBER_CM), over,
           f"overhead n={n} f={f}")
    for f, v in HE_29.items():
        eq(fx(16, f).member_exit_fees(f), v, f"member exit fees f={f}")
    # properties the audit's argument rests on
    for n in MEMBERS:
        for f in FEES:
            F = fx(n, f)
            if not F.stall(f, 1) > F.straggler(f):
                errs.append(f"a stall must cost more than a straggler n={n} f={f}")
            if not F.stall(f, 4) > F.stall(f, 1):
                errs.append(f"more withheld payments must cost more n={n} f={f}")
            if not F.all_silent(f) <= n * F.straggler(f):
                errs.append(f"mass straggling must not exceed n stragglers n={n} f={f}")
            if not F.straggler(f) <= F.path_cost(f) + F.channel + P(F.R):
                errs.append(f"a straggler never costs more than its path and its room n={n} f={f}")
    for f in FEES:
        if write_off_threshold(16, f) > write_off_threshold(16, f, hostile_after=False):
            errs.append(f"a hostile member must not raise the write-off threshold f={f}")
    if seats_to_jam(483) != 121 or seats_to_jam(30) != 8:
        errs.append("seats to jam")
    if abs(tower_fill(1000) - 18.46) > 1e-9:
        errs.append("tower fill")
    if round(2 * SEALED_BLOB * 1000 / 1e6, 2) != BLOB_MB_PER_1000:
        errs.append("WT-3's 18.46 MB per 1,000 payments is two 9,232-byte sealed blobs per payment")
    for n in MEMBERS:
        for f in FEES:
            F = fx(n, f)
            if not F.all_stalled(f) <= n * F.stall(f):
                errs.append(f"a whole factory of stalls must not exceed n stalls n={n} f={f}")
            if not F.forced_exit(f) <= F.stall_trimmed(f, HTLC_MIN - 1) <= F.forced_exit(f) + HTLC_MIN - 1:
                errs.append(f"a trimmed stall costs the close plus at most p n={n} f={f}")
    if n_destroyed_per_seat(50_000, 98_685) != 98_685 or n_destroyed_per_seat(10_000, 98_685) != 39_996:
        errs.append("N per seat")
    # bounds the reviews asked for
    if burn_cap() != 99_670 or burn_cap() > CHANNEL_SAT - ANCHOR_MEMBER_CM:
        errs.append("the burn is capped by L2's channel_sat")
    if UNPROTECTED_MAX != 1_000:
        errs.append("UNPROTECTED_MAX is 1% of the standard channel")
    for f in FEES:
        F = fx(16, f)
        # each timed-out payment costs the host at least its 330-sat anchor
        if not F.stall(f, 2) - F.stall(f, 1) >= ANCHOR_MEMBER_CM:
            errs.append(f"each further payment costs at least its anchor f={f}")
        # M12's worst case (k trimmed payments never failed, closed on a calm night) never costs
        # more than forcing four trimmed payments now, and equals it when the stall is calm
        now4 = F.stall_trimmed(f, 4 * (HTLC_MIN - 1))
        if m12_stuck(16, f) > now4 or (f == F_CALM and m12_stuck(16, f) != now4):
            errs.append(f"the stuck trimmed payments cost at most forcing now f={f}")
        # stall_mixed generalises stall and stall_trimmed
        if F.stall_mixed(f, 2, 0) != F.stall(f, 2) or F.stall_mixed(f, 0, 999) != F.stall_trimmed(f, 999):
            errs.append(f"stall_mixed f={f}")
        # M12 (round 5): an honest member never makes the host force and costs it nothing; an
        # attacker never costs the host more than today's close; nothing is ever credited after U
        o = m12_orderings(16, f)
        if not (o["resent_early"] == 0 and o["unreleased"] == 0 and o["unreleased_loss"] == 0
                and o["resent_late"] == 0 and o["member_late"] < HTLC_MIN
                and o["stuck"] <= o["today"] and o["insists"] == o["today"]
                and o["honest_r4"] == o["today"]):
            errs.append(f"M12 orderings f={f}")
        # the cover drain adds F + 330 to the close it rides on
        if F.cover_drain(f, 0) != F.late_close_with_output(f) + COVER_F + ANCHOR_MEMBER_CM:
            errs.append(f"cover drain f={f}")
    # rev370a RL1: the calm close keeps the factory's R (13,893 for four, 7,236 for one at R = 5)
    if (m12_stuck(16, 1), m12_stuck(16, 5), m12_stuck(16, 5, k=1)) != (11_541, 13_893, 7_236):
        errs.append("M12's calm close at the factory's R")
    if round(m12_loop_per_day()) != 85_210:
        errs.append("M12's first-form loop: 9.6 rounds a day of 4 x 2,219")
    # rev370a RL7: U keeps S_set for the node to collect; a trimmed stall holds its upstream slot
    # shorter than an untrimmed one's 208 exactly when (B - 1) + M_host < S_set
    if (TRIMMED_U_AFTER_OUT, TRIMMED_UPSTREAM_HOLD) != (136, 194) or not (
            (TRIMMED_UPSTREAM_HOLD < UPSTREAM_LOCK) == ((B_SIGNET - 1) + M_HOST_SIGNET < S_SET)):
        errs.append("M12's upstream deadline U with the settle margin")
    if round(tower_budget_fill(100, 1)[0]) != 4_867_601:
        errs.append("tower budget fill")
    return errs


def main(argv):
    price = 100_000
    if "--price" in argv:
        price = int(argv[argv.index("--price") + 1])
    errs = self_check()
    if errs:
        for e in errs:
            print("FAIL", e)
        return 1
    if "--check" in argv:
        print(f"all {len(HE_32) * 6 + len(HE_29)} figure checks (#367 at {HE_PIN}) and the property "
              "checks passed")
        return 0
    print(f"# Griefing audit model, BTC = ${price:,}")
    print()
    for t in TABLES:
        t(price)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
