#!/usr/bin/env python3
"""Host (LSP) economics per member: what a host commits, what it gets back,
what it spends, and the overhead each side carries.

Model for docs/design-2026-12/HOST-ECONOMICS.md. Round 2 (the owner's reframe of 2026-12-21)
separates WORKING CAPITAL (the receiving room, which earns) from OVERHEAD (security costs only),
for the host and for the member, and finds the smallest viable starter channel. Read only: no network, no
data files, no product code. Every amount comes from a formula in the specs,
cited at its definition; every assumption is a named constant below, marked
[A], and can be changed on the command line.

usage (yearly shares use 365 / 30 months; table M weights fees by #368 2.1):
  python3 -I tools/hostecon/model.py              all tables (the document's)
  python3 -I tools/hostecon/model.py --check      self-checks only
  python3 -I tools/hostecon/model.py --one N F BTC
                                                  one factory of N members at a
                                                  market of F sat/vB, BTC in USD
  options: --channel SAT  --R SAT_PER_VB (fixed R instead of the rule)
           --straggle P   --ownexit P   (monthly rates, 0..1)

Terms used (all per member unless marked "per factory"):
  working capital  the member's usable receiving room, the host's side at open: it earns;
  overhead         security costs: P(R), tree and channel fees and anchors, exits, watchers;
  locked   capital the host puts in and gets back when the factory ends
           cooperatively (renewal, moves, closes);
  spent    money that leaves the host for good (miners, or members on the
           failure path);
  R        the host's prepaid fee rate (terms.md term 32), sat/vB;
  f        the market fee rate at the moment of a spend, sat/vB.
"""
import math
import sys

# ---------------------------------------------------------------- constants
# [C] spec/terms.md 4.2b, spec/exit.md 5.9, spec/channel.md 4.4, 4.5, 7.1
ANCHOR_TREE = 240          # P2A on every tree transaction and payout
ANCHOR_HOST_CM = 240       # P2A on the host's commitment
ANCHOR_MEMBER_CM = 330     # member-keyed anchor on the member's commitment, host-funded
DUST = 546
PAYOUT_VB = 125            # P(R) is sized at 125 vB (exit.md 5.9)


def node_vb(k):
    """A tree transaction with k outputs (terms.md 4.2b fee(k)): 81 + 43k vB."""
    return 81 + 43 * k


# [C] channel.md 6.4: V_cm(k) = 197 + 43k, the member's commitment with no payment output; the
# host's is about 30 vB smaller (exit.md 5.10a), so 197 overstates its cost slightly (#363 2 uses 240)
COMMIT_VB = 197
# [C] channel.md 6.3: C_sweep = 1,370 sat at 10 sat/vB, so a to_local sweep of about 137 vB
SWEEP_VB = 137
# [C] TOWER-FEE.md (#348) 1: a P2A child with one coin in and change out, 153 vB
CHILD_VB = 153
# [C] LADDERING-DESIGN.md 5.3: the day's 1-in, 3-out combined transaction, about 165 vB plus
# a 240-sat anchor; each departing member adds an output (about 43 vB)
ROTATE_VB = 165
ROTATE_OUT_VB = 43

# [E] CLAIM-SAFETY.md 4.6 / 9: an HTLC transaction is about 219 vB (V_htlc), fee 0, with a
# host-funded 330-sat keyed anchor (channel.md 5.3); a payment output adds 43 vB to a commitment
HTLC_VB = 219
HTLC_OUT_VB = 43

LIFE_DAYS = 33             # 30 active + 3 dying days [S 1242/1:868-870], as #363
MONTH_DAYS = 30
YEAR_MONTHS = 365 / MONTH_DAYS  # 30-day months a year: every yearly share annualises with 365 / 30
CHANNEL_SAT = 100_000      # T1's channel_sat (terms.md 11, T1)

# [C] LH1-STUDY.md (#360) 3.1: the commitment deadline 151 blocks earlier; if E's placement
# absorbs it, at most 151 / (33 x 144) more capital-time
LH1_SHIFT_BLOCKS = 151

# [C] #363 4.1 option D: a fee-paying tower pays 451 sat a payout on average (2024-2026)
TOWER_PER_PAYOUT = 451
# [C] CLAIM-FUTURE.md (#356) 3.3: B2 allowance F per covered pending payment
B2_F = 55_950
# [B] COVER-1.0.md (#369) 2.1 S23 (the 2019-2023 peak + 5%): F = 79,176; 2.4, D-cover10-5 / -22: the
# competing form lapses once the member has received about 19,500 sat, so F is counted dedicated for
# the whole life; 0R.4, D-cover10-31: capped cover, F a fixed term, 20,000 recommended
B2_F_S23 = 79_176
B2_F_CAPPED = 20_000
B2_FS = (B2_F_CAPPED, B2_F, B2_F_S23)
# [B] COVER-1.0.md (#369) 5.6, option N (not adopted): the honest loss per member a month at silent
# rates 1e-5 / 1e-4 / 1e-3 (25 payments a month x min(cap, 10,000)), and N's griefing at g = 0.1% /
# 1% a seat-month (cap 10,000, k = 1)
N_HONEST = (2.5, 25, 250)
N_GRIEF = (17, 172)

# [A] assumptions, not measured anywhere (D-rrec-7: exit rates unknown)
STRAGGLE = 0.02            # members per renewal the host must force out (did not renew or close);
                           # one renewal a month at 30 active days
OWNEXIT = 0.01             # members per month who leave alone on chain
DEPART = 0.05              # members per month who leave cooperatively (an output in the rotation)
CAPITAL_RATES = (0.05, 0.10)
MEMBERS = (4, 16, 64)
FEES = (1, 5, 20, 100)
PRICES = (50_000, 100_000, 200_000)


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
    """#363's proposed rule min(5, max(2, ceil(q90))), with q90 taken as the market f [A]."""
    return min(5, max(2, math.ceil(f)))


# ---------------------------------------------------------------- the tree
def t1_shape(n):
    """T1's shape table, as tools/spec-vectors.py so_t1_shape: [3] to 4, [4, 3] to 23,
    [4, 4, 3] to 64 (terms.md 11; docs/notes/solo-leaf.md)."""
    return [3] if n <= 4 else [4, 3] if n <= 23 else [4, 4, 3]


def shape(levels, members, d=0):
    """terms.md 4.2's split rule with 4.2b's solo channel (copied from spec-vectors so_shape)."""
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
    """R_S: a channel needs exactly c; a node its outputs + fee(k) + anchor (terms.md 4.2b)."""
    if t[0] == "chan":
        return c
    return sum(need(k, c, R) for k in t[2]) + fee(R, node_vb(len(t[2]))) + ANCHOR_TREE


def paths(t, acc=()):
    """Every member's path: the list of node sizes (output counts) from the root down."""
    if t[0] == "chan":
        return {t[1]: list(acc)}
    out = {}
    for k in t[2]:
        out.update(paths(k, acc + (len(t[2]),)))
    return out


class Factory:
    def __init__(self, n, R, channel=CHANNEL_SAT, levels=None):
        self.n, self.R, self.channel = n, R, channel
        self.levels = levels or t1_shape(n)
        self.tree = shape(self.levels, list(range(n)))
        self.c = channel + P(R)
        self.funding = need(self.tree, self.c, R)
        ns = nodes(self.tree)
        self.n_tx = len(ns)
        self.tree_fees = sum(fee(R, node_vb(len(x[2]))) for x in ns)
        self.tree_anchors = ANCHOR_TREE * len(ns)
        pth = paths(self.tree)
        # the deepest path (worst case for one member): its node vbytes
        self.path_ks = max(pth.values(), key=lambda p: sum(node_vb(k) for k in p))
        self.path_vb = sum(node_vb(k) for k in self.path_ks)
        assert self.funding == self.n * self.c + self.tree_fees + self.tree_anchors

    # ---- locked, per member
    def lock_room(self):
        return self.channel                       # the receiving room, the host's side at open

    def lock_P(self):
        return P(self.R)                          # the payout reserve on every channel

    def lock_tree(self):
        return (self.tree_fees + self.tree_anchors) / self.n

    def lock_total(self):
        return self.funding / self.n

    def lock_overhead(self):
        return self.lock_total() - self.channel   # everything above the receiving room

    # ---- inside the channel: no extra funding, but the receiving room shrinks
    def commit_floor(self, htlcs=0):
        """channel.md 7.1 / L10: the host's side keeps max(P, 330) + fee_commit + anchor
        + 330 per payment. With c = channel + P the member's room is channel less the rest."""
        fee_cm = fee(self.R, COMMIT_VB)
        return fee_cm + ANCHOR_MEMBER_CM + 330 * htlcs + max(P(self.R), 330) - P(self.R)

    # ---- spent, per event (sat)
    def bump(self, f, vb, prepaid):
        """The host's own outlay to get a transaction of vb vbytes, prepaid `prepaid`,
        mined at market f: a 153-vB P2A child that also spends the 240-sat anchor."""
        if f <= self.R:
            return 0
        return max(0, fee(f, vb + CHILD_VB) - prepaid - ANCHOR_TREE)

    def path_cost(self, f):
        """The straggler's whole path at market f (worst case: shared nodes not split with other
        stragglers): prepaid fees and anchors (the host's, from the lock) and, above R, a child
        per transaction."""
        R = self.R
        txs = [node_vb(k) for k in self.path_ks]
        return (sum(fee(R, v) for v in txs) + ANCHOR_TREE * len(txs)
                + sum(self.bump(f, v, fee(R, v)) for v in txs))

    def commit_and_sweep(self, f):
        """The host's commitment at commit_feerate = R with its P2A (a child above R), and the
        sweep of its to_local at market."""
        R = self.R
        return (fee(R, COMMIT_VB) + ANCHOR_HOST_CM + self.bump(f, COMMIT_VB, fee(R, COMMIT_VB))
                + fee(max(f, 1), SWEEP_VB))

    def forced_exit(self, f):
        """The host forces one straggler out: its path, its commitment and its sweep."""
        return self.path_cost(f) + self.commit_and_sweep(f)

    def stall(self, f):
        """The host forces out a member that stalled between commit and release (I-2's patience,
        #361 D-claim2-7). Not a straggler: the payment's expiry is coming, so leaving the channel to
        E is no choice. The path, the commitment with the payment output (+43 vB) at R and a child
        above it, the sweep, and the HTLC-timeout (about 219 vB, fee 0) with a 153-vB child at the
        market that also spends its 330-sat anchor (host money, channel.md 4.5, so counted as
        path_cost and commit_and_sweep count theirs)."""
        R, cvb = self.R, COMMIT_VB + HTLC_OUT_VB
        commit = fee(R, cvb) + ANCHOR_HOST_CM + self.bump(f, cvb, fee(R, cvb))
        return (self.path_cost(f) + commit + fee(max(f, 1), SWEEP_VB)
                + ANCHOR_MEMBER_CM + max(0, fee(max(f, 1), HTLC_VB + CHILD_VB) - ANCHOR_MEMBER_CM))

    def straggler(self, f, b=0):
        """What one straggler costs the host. In the solo tree its channel is an output of a last
        tree transaction it shares with siblings, and every output above needs its signature, so
        carrying any sibling at renewal publishes its whole path anyway (LADDERING-DESIGN 7.2
        item 3, 7.3). The host then chooses between its commitment and sweep, and leaving the
        channel output to pay out at E, which pays the member its capacity: the host loses its
        side (channel - b) and P(R). b = 0 is the worst case. Only a whole factory left to E
        (no member carried) avoids the path: failure_at_E."""
        return self.path_cost(f) + min(self.commit_and_sweep(f), self.channel - b + P(self.R))

    def own_exit(self, f):
        """A member leaves alone: it publishes its path and its commitment, on the host's
        prepaid fees and anchors (exit.md 5.9 (c); #363 2's 334 vB at T1-4). The member pays
        any bump above R itself. The host then sweeps its own output on the member's commitment
        (`<host payment_basepoint> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY`, channel.md 4.3) at the market."""
        R = self.R
        txs = [node_vb(k) for k in self.path_ks] + [COMMIT_VB]
        return (sum(fee(R, v) for v in txs) + ANCHOR_TREE * len(self.path_ks) + ANCHOR_MEMBER_CM
                + fee(max(f, 1), SWEEP_VB))

    def rotation(self, f, departing=DEPART):
        """The day's combined transaction (LADDERING-DESIGN 5.3) per member per factory life:
        about 165 vB plus 43 vB per departing member, at market but at least R (its fee is "at
        least the tree fee rate", LADDERING-DESIGN 5.3), plus its anchor."""
        vb = ROTATE_VB + ROTATE_OUT_VB * departing * self.n
        return (fee(max(f, self.R), round(vb)) + ANCHOR_TREE) / self.n

    def failure_at_E(self, b=0):
        """The host neither renews nor forces: the untouched factory pays out at E. Each member
        gets its capacity (channel_sat), so the host loses its side (channel - b) and the whole
        overhead (exit.md 5.9 (c): prepaid fees of unpublished transactions go to the members)."""
        return (self.channel - b) + self.lock_overhead()


# ---------------------------------------------------------------- money
def capital_cost(locked, rate, days):
    return locked * rate * days / 365


def usd(sat, price):
    return sat * price / 1e8


# ---------------------------------------------------------------- round 2: working capital and overhead
# The owner's reframe (2026-12-21): the host's channel liquidity (the receiving room) is WORKING
# CAPITAL: it is the business and earns (routing and receiving fees, inbound liquidity sales).
# OVERHEAD is security cost only. Every table keeps the two apart.

# [C] spec/payment.md D-claim2-7 (claim safety part 2, branch claim-build-2): after I-2 an honest
# host force-exits a member that stalls more than 9 blocks between commit and release (15 blocks
# from an honest offer). [A] how often that happens is unmeasured: extra forced exits a member-month.
STALL = 0.005
# [A] the host's own watcher and node, per member-month, in USD (servers are priced in dollars)
HOST_WATCH_USD = 0.01
# [A] the member's tower subscription a month, USD (0 with its own tower or a free tier)
TOWER_SUB_USD = 0.10
# [A] what the host's working capital earns a year: routing and receiving fees and liquidity sales
EARN_YIELDS = (0.01, 0.04, 0.10)
# [A] the member's average balance as a share of channel_sat (it starts at 0, channel.md 8.4)
BALANCE_SHARE = 0.5
# [A] channel updates a member-month (10 a day), for LH-1's backup bytes
UPDATES_MONTH = 300
# [C] LH1-STUDY.md 5 (#360): the host's per_commitment_point, 33 bytes per update, in the backup
LH1_BYTES = 33
# [C] NO-REFUSALS.md 5.3 (#359): the opt-in coin reserve at the 50,000 floor
COIN_RESERVE = 66_734
# [C] NO-REFUSALS.md 0 (#359): backing's default cap X = min(payment, 50,000, half the balance)
BACKING_X_ABS = 50_000
MEMBER_RATE = 0.05         # [A] the member's own cost of capital, for the opt-in coin reserve
THRESHOLDS = (0.01, 0.02, 0.05)

# [B] FEE-TIMING.md (#368) 2.1: the share of sampled blocks whose median was above 5 / 10 / 20 / 50 /
# 100 / 300 sat/vB, and the blocks sampled, by year (block-level sample, 2017-01-01 to 2026-12-22)
FEE_YEARS = {
    2017: (13_986, (96.4, 94.0, 91.8, 86.1, 68.7, 14.2)),
    2018: (13_627, (64.6, 39.2, 22.8, 12.3, 9.4, 4.1)),
    2019: (13_560, (71.1, 59.8, 41.1, 18.9, 5.7, 0.0)),
    2020: (13_305, (78.8, 69.6, 51.0, 30.9, 12.0, 0.2)),
    2021: (13_170, (66.3, 48.2, 38.8, 27.1, 11.0, 0.0)),
    2022: (13_290, (60.6, 34.0, 6.6, 0.0, 0.0, 0.0)),
    2023: (13_500, (86.1, 70.1, 43.1, 18.2, 9.2, 1.3)),
    2024: (13_371, (73.1, 52.3, 32.6, 9.3, 3.5, 0.4)),
    2025: (13_269, (7.6, 1.0, 0.2, 0.0, 0.0, 0.0)),
    2026: (12_690, (1.8, 0.1, 0.0, 0.0, 0.0, 0.0)),
}
FEE_EDGES = (5, 10, 20, 50, 100, 300)
# [A] the rate charged for each band: its floor (a lower bound; 1 for the lowest band) and a central
# point (about the band's geometric middle; 2 for the lowest band, 2025's median; 450 above 300,
# near #369's 2019-2023 peak of 436 to 458)
BAND_FLOOR = (1, 5, 10, 20, 50, 100, 300)
BAND_MID = (2, 7, 14, 32, 71, 173, 450)
# [B] FEE-TIMING.md (#368) 3.5: the fixed 22:00-04:00 ET window saved 6.9% to 28.0% of the fee in every
# year, about 16% on average
SCHED_SAVING = 0.16
FEE_PERIODS = (("2024-2026", range(2024, 2027)), ("2025-2026", range(2025, 2027)),
               ("2017-2026 (since 2017)", range(2017, 2027)))


def band_shares(years):
    """Each band's share of time over `years`, weighted by blocks sampled (#368 2.1)."""
    tot = sum(FEE_YEARS[y][0] for y in years)
    above = [sum(FEE_YEARS[y][0] * FEE_YEARS[y][1][i] for y in years) / tot / 100
             for i in range(len(FEE_EDGES))]
    cum = [1.0] + above + [0.0]
    return [cum[i] - cum[i + 1] for i in range(len(cum) - 1)]


def weighted_overhead(n, price, years, rates, sched=0.0, channel=CHANNEL_SAT):
    """The host's overhead a month, each band's figure weighted by its share of time (R by the rule
    at the band's rate)."""
    return sum(w * host_overhead(Factory(n, R_rule(r), channel), r, price, sched=sched)["total"]
               for w, r in zip(band_shares(years), rates))
LH1_FRAC = LH1_SHIFT_BLOCKS / (LIFE_DAYS * 144)
CHANNEL_MIN, CHANNEL_MAX = 5_000, 100_000_000


def sat(usd_amount, price):
    return usd_amount * 1e8 / price


def working_capital(fx):
    """The member's usable receiving room: channel_sat less the commitment floor (2.1)."""
    return fx.channel - fx.commit_floor()


def overhead_locked(fx):
    """Security capital, returned at a cooperative end: P(R), the tree's fees and anchors, and the
    channel's own fee and anchor to R (the commitment floor, inside channel_sat)."""
    return fx.lock_total() - working_capital(fx)


def host_overhead(fx, f, price, rate=0.05, straggle=None, stall=None, ownexit=None,
                  watch_usd=None, active_days=MONTH_DAYS, depart=DEPART, sched=0.0):
    """The host's overhead per member per 30 days (sat), by item. Capital on the locked overhead;
    LH-1's longer life on the whole lock (an upper bound: LH1-STUDY 3.1 and 4 call it one the
    honest path does not pay); the renewal transaction once per active life; stragglers per renewal
    (STRAGGLE is a share of members at each renewal, one renewal a month at 30 active days); I-2
    stalls and own exits a month (with the host's sweep of its output); the watcher. `sched` is a
    saving on the market rate of the spends with slack (the renewal, a straggler's path and sweep,
    the sweep after an own exit), as in FEE-TIMING.md (#368) 3.5's nightly window; a stall has a
    9-block deadline and is not scheduled. Unset rates take the module's (command-line) values."""
    straggle = STRAGGLE if straggle is None else straggle
    stall = STALL if stall is None else stall
    ownexit = OWNEXIT if ownexit is None else ownexit
    watch_usd = HOST_WATCH_USD if watch_usd is None else watch_usd
    fs = f * (1 - sched)                         # the market rate a scheduled spend pays
    per_life = MONTH_DAYS / active_days          # renewals a month
    lh1 = LH1_SHIFT_BLOCKS / ((active_days + LIFE_DAYS - MONTH_DAYS) * 144)
    o = {"capital": capital_cost(overhead_locked(fx), rate, MONTH_DAYS),
         "lh1": capital_cost(fx.lock_total(), rate, MONTH_DAYS) * lh1,
         "rotation": fx.rotation(fs, depart) * per_life,
         "forced": straggle * fx.straggler(fs) * per_life + stall * fx.stall(f),
         "own": ownexit * fx.own_exit(fs),
         "watch": sat(watch_usd, price)}
    o["total"] = sum(o.values())
    return o


def wc_cost(fx, rate=0.05):
    return capital_cost(working_capital(fx), rate, MONTH_DAYS)


def earnings(fx, y):
    """[A] a month's earnings on the working capital at a yearly yield y."""
    return working_capital(fx) * y * MONTH_DAYS / 365


def member_exit_fees(fx, f):
    """What a member pays itself to leave alone at market f: a 153-vB child per path transaction
    and on its commitment above R (exit.md 5.10a; the commitment's child spends the member's
    330-sat anchor), and the sweep of its own output at the market."""
    R = fx.R
    out = sum(fx.bump(f, node_vb(k), fee(R, node_vb(k))) for k in fx.path_ks)
    if f > R:
        out += max(0, fee(f, COMMIT_VB + CHILD_VB) - fee(R, COMMIT_VB) - ANCHOR_MEMBER_CM)
    return out + fee(max(f, 1), SWEEP_VB)


def member_overhead(fx, f, price, ownexit=None, tower_usd=None):
    """The member's money overhead per 30 days (sat): its tower and its own exit's fees at the
    monthly own-exit rate. Backing and the coin reserve are shown apart: backing is spent only in
    an attack, the reserve is opt-in."""
    ownexit = OWNEXIT if ownexit is None else ownexit
    tower_usd = TOWER_SUB_USD if tower_usd is None else tower_usd
    o = {"tower": sat(tower_usd, price), "exit": ownexit * member_exit_fees(fx, f)}
    o["total"] = o["tower"] + o["exit"]
    return o


def balance(fx, share=None):
    return (BALANCE_SHARE if share is None else share) * fx.channel


def backing_at_risk(fx):
    return min(BACKING_X_ABS, balance(fx) / 2)


def host_pct(n, f, price, channel, Rfix=None, levels=None, **kw):
    """Host overhead a year as a share of the channel's value."""
    fx = Factory(n, Rfix or R_rule(f), channel, levels)
    return YEAR_MONTHS * host_overhead(fx, f, price, **kw)["total"] / channel


def member_pct(n, f, price, channel, Rfix=None, levels=None, balance_share=None, **kw):
    """Member overhead a year as a share of its balance."""
    fx = Factory(n, Rfix or R_rule(f), channel, levels)
    return YEAR_MONTHS * member_overhead(fx, f, price, **kw)["total"] / balance(fx, balance_share)


def min_channel(share, t):
    """The smallest channel_sat (rounded up to 1,000) whose overhead share is at most t; both
    shares fall as the channel grows (checked in checks()). None above CHANNEL_MAX (1 BTC)."""
    if share(CHANNEL_MAX) > t:
        return None
    lo, hi = CHANNEL_MIN, CHANNEL_MAX
    if share(lo) <= t:
        return lo
    while hi - lo > 1:
        mid = (lo + hi) // 2
        lo, hi = (lo, mid) if share(mid) <= t else (mid, hi)
    return ceil_div(hi, 1000) * 1000


def earn_even(n, f, price, y, Rfix=None):
    """The smallest channel_sat at which the host's overhead is no more than its earnings at a
    yearly yield y on the working capital."""
    def share(c):
        fx = Factory(n, Rfix or R_rule(f), c)
        return YEAR_MONTHS * host_overhead(fx, f, price)["total"] / max(working_capital(fx), 1)
    return min_channel(share, y)


def starter(n, f, price, t, Rfix=None, levels=None, hkw=None, mkw=None):
    """(host's, member's) smallest channel_sat for an overhead share of at most t a year."""
    h = min_channel(lambda c: host_pct(n, f, price, c, Rfix, levels, **(hkw or {})), t)
    m = min_channel(lambda c: member_pct(n, f, price, c, Rfix, levels, **(mkw or {})), t)
    return h, m


# ---------------------------------------------------------------- checks
def checks():
    # terms.md 4.2b / spec-vectors SOLO-A at R = 0.1 sat/vB
    assert P(0.1) == 253 and P(1) == 365 and P(2) == 490 and P(5) == 865 and P(10) == 1490
    assert Factory(4, 0.1).funding == 401_783
    assert Factory(16, 0.1).funding == 1_607_398
    assert Factory(64, 0.1).funding == 6_429_858 and Factory(64, 0.1).n_tx == 53
    assert Factory(23, 0.1).funding == 2_310_968
    # terms.md 4.2b SOLO-RT: T1-4 at R = 1 and 10 sat/vB
    assert Factory(4, 1).funding == 402_681 and Factory(4, 10).funding == 411_690
    # #363 2 / CLAIM-SAFETY: a T1-4 member's path is 334 vB
    assert Factory(4, 2).path_vb == 334
    # #363 2: 637 vB per member prepaid (its count, see the document's section 2.3)
    assert 501 / 4 + 253 / 4 + 334 / 4 + 240 + 125 == 637
    # B2 and tower figures are quoted, not derived
    # round 2: working capital + overhead is the whole lock; the shares fall as the channel grows,
    # which min_channel's bisection needs
    for n in MEMBERS:
        for f in FEES:
            fx = Factory(n, R_rule(f))
            assert working_capital(fx) + overhead_locked(fx) == fx.lock_total()
            for share in (host_pct, member_pct):
                v = [share(n, f, 100_000, c) for c in (5_000, 20_000, 100_000, 1_000_000, 10**8)]
                assert all(x > y for x, y in zip(v, v[1:])), (n, f, share.__name__)
    return True


# ---------------------------------------------------------------- output
def fmt(x):
    return f"{x:,.0f}"


def fmin(c):
    if c is None:
        return "> 1 BTC"
    return f"≤ {fmt(c)}" if c == CHANNEL_MIN else fmt(c)


def pct(x, d=2):
    return f"{100 * x:.{d}f}%"


def k(price):
    return f"${price // 1000}k"


def table_commit(channel, Rfix=None):
    print("\n## A. What the host locks per member (sat): working capital and overhead")
    print("Locked = returned when the factory ends cooperatively. R from #363's rule unless fixed.\n")
    print("| Members | R | Tree tx | Path vB | WORKING CAPITAL: usable receiving room | "
          "Overhead: P(R) | Overhead: tree fees + anchors | Overhead: channel fee + anchor to R | "
          "Overhead locked | Locked total | Overhead % of channel |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for R in ((Rfix,) if Rfix else (2, 5)):
            fx = Factory(n, R, channel)
            print(f"| {n} | {R:g} | {fx.n_tx} | {fx.path_vb} | {fmt(working_capital(fx))} | "
                  f"{fmt(fx.lock_P())} | {fmt(fx.lock_tree())} | {fmt(fx.commit_floor())} | "
                  f"{fmt(overhead_locked(fx))} | {fmt(fx.lock_total())} | "
                  f"{pct(overhead_locked(fx) / fx.channel)} |")


def table_events(channel, Rfix=None):
    print("\n## B. What the host spends per event (sat per member), at market f: all of it overhead")
    print("R = #363's rule at that market unless fixed. Forced exit: the member's whole path, "
          "worst case.\n")
    print("| Members | f | R | Rotation share (per life) | Own exit (host's prepaid and its sweep) | "
          "Forced exit | Straggler (path + the cheaper of force and E) | I-2 stall forced out "
          "(with its payment output) | Whole factory left to E: working capital lost | and overhead lost |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            fx = Factory(n, Rfix or R_rule(f), channel)
            print(f"| {n} | {f} | {fx.R:g} | {fmt(fx.rotation(f))} | {fmt(fx.own_exit(f))} | "
                  f"{fmt(fx.forced_exit(f))} | {fmt(fx.straggler(f))} | {fmt(fx.stall(f))} | "
                  f"{fmt(working_capital(fx))} | {fmt(overhead_locked(fx))} |")


def table_capital(channel, Rfix=None):
    print("\n## C. Cost of capital per member per 30 days (sat): working capital and overhead\n")
    print("| Members | R | Working capital | its cost at 5% | at 10% | Overhead locked | "
          "its cost at 5% | at 10% | LH-1's longer life (overhead, upper bound) at 5% | at 10% |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for R in ((Rfix,) if Rfix else (2, 5)):
            fx = Factory(n, R, channel)
            W, O, L = working_capital(fx), overhead_locked(fx), fx.lock_total()
            print(f"| {n} | {R:g} | {fmt(W)} | {fmt(capital_cost(W, 0.05, 30))} | "
                  f"{fmt(capital_cost(W, 0.10, 30))} | {fmt(O)} | "
                  f"{capital_cost(O, 0.05, 30):,.1f} | {capital_cost(O, 0.10, 30):,.1f} | "
                  f"{capital_cost(L, 0.05, 30) * LH1_FRAC:,.1f} | "
                  f"{capital_cost(L, 0.10, 30) * LH1_FRAC:,.1f} |")


def table_host_items(channel, Rfix=None, price=100_000):
    print(f"\n## D. The host's overhead per member per 30 days, by item (sat; capital at 5%; "
          f"watcher at ${price:,})")
    print(f"[A] stragglers {STRAGGLE:.0%} of members per renewal (one a month); I-2 stalls "
          f"{STALL:.1%}, own exits {OWNEXIT:.0%} (with the host's sweep) and departures {DEPART:.0%} a month; watcher "
          f"${HOST_WATCH_USD:.2f} a member-month.\n")
    print("| Members | f | R | Locked overhead's capital | LH-1's longer life (upper bound) | Rotation | "
          "Forced exits (incl. I-2) | Own exits | Watcher | Host overhead |")
    print("|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            fx = Factory(n, Rfix or R_rule(f), channel)
            o = host_overhead(fx, f, price)
            print(f"| {n} | {f} | {fx.R:g} | {o['capital']:,.1f} | {o['lh1']:,.1f} | "
                  f"{fmt(o['rotation'])} | {fmt(o['forced'])} | {fmt(o['own'])} | "
                  f"{fmt(o['watch'])} | {fmt(o['total'])} |")


def table_host_pct(channel, Rfix=None):
    ys = " / ".join(f"{y:.0%}" for y in EARN_YIELDS)
    print("\n## E. Host overhead against channel value and earnings (per member)")
    print(f"Earnings [A]: {ys} a year on the working capital. The working capital's own cost at 5% "
          "is shown apart (it is priced into earnings).\n")
    print("| Members | f | BTC | Overhead / month (sat) | USD | % of channel a year | "
          f"% of earnings at {ys} | Working capital's cost / month at 5% (sat) | Both / month, USD |")
    print("|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            fx = Factory(n, Rfix or R_rule(f), channel)
            for price in PRICES:
                o = host_overhead(fx, f, price)["total"]
                e = " / ".join(pct(o / earnings(fx, y), 0) for y in EARN_YIELDS)
                w = wc_cost(fx)
                print(f"| {n} | {f} | {k(price)} | {fmt(o)} | ${usd(o, price):.2f} | "
                      f"{pct(YEAR_MONTHS * o / fx.channel)} | {e} | {fmt(w)} | ${usd(o + w, price):.2f} |")


def table_member(channel, Rfix=None):
    print("\n## F. Member overhead per month (per member)")
    print(f"[A] tower ${TOWER_SUB_USD:.2f} a month, own exits {OWNEXIT:.0%} a month, balance "
          f"{BALANCE_SHARE:.0%} of channel_sat. Backing is spent only in an attack; the coin "
          "reserve is opt-in.\n")
    print("| Members | f | BTC | Tower (sat) | Own exit fees, expected (sat) | Member overhead / month "
          "(sat) | USD | % of balance a month | % of balance a year | One own exit, when it happens "
          "(sat) | Backing at risk in an attack (sat) | Opt-in coin reserve's cost / month (sat) |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            fx = Factory(n, Rfix or R_rule(f), channel)
            for price in PRICES:
                o = member_overhead(fx, f, price)
                b = balance(fx)
                print(f"| {n} | {f} | {k(price)} | {fmt(o['tower'])} | {o['exit']:,.1f} | "
                      f"{fmt(o['total'])} | ${usd(o['total'], price):.2f} | "
                      f"{pct(o['total'] / b, 3)} | {pct(YEAR_MONTHS * o['total'] / b)} | "
                      f"{fmt(member_exit_fees(fx, f))} | {fmt(backing_at_risk(fx))} | "
                      f"{fmt(capital_cost(COIN_RESERVE, MEMBER_RATE, 30))} |")


def table_side(channel, n=16, f=5, price=100_000):
    fx = Factory(n, R_rule(f), channel)
    h, m = host_overhead(fx, f, price), member_overhead(fx, f, price)
    print(f"\n## G. Side by side: {n} members, {f} sat/vB, ${price:,}, channel_sat {channel:,}\n")
    print("| Host overhead | Sat | Member overhead | Sat |")
    print("|---|---|---|---|")
    rows = [
        ("P(R), locked", fmt(fx.lock_P()), "Backing: its own balance, spent only in an attack",
         f"0; up to {fmt(backing_at_risk(fx))} at risk"),
        ("Tree fees + anchors, locked", fmt(fx.lock_tree()),
         "Opt-in coin reserve, locked in its wallet", f"0; {fmt(COIN_RESERVE)} if chosen"),
        ("Channel fee + anchors to R, locked", fmt(fx.commit_floor()),
         "Tower fees a month (or its own tower)", fmt(m["tower"])),
        ("Capital on those, a month at 5%", f"{h['capital']:,.1f}",
         "Own exit fees above R and its sweep, when it leaves alone", fmt(member_exit_fees(fx, f))),
        ("LH-1's earlier exit (longer life, upper bound), a month", f"{h['lh1']:,.1f}",
         "the same, expected a month", f"{m['exit']:,.1f}"),
        ("Rotation share, a month", fmt(h["rotation"]), "LH-1 backup storage a month (bytes)",
         fmt(LH1_BYTES * UPDATES_MONTH)),
        ("Forced exits (stragglers, I-2 stalls), a month", fmt(h["forced"]),
         "Waits: one pending payment at a time; tower ack", "time, no sats"),
        ("Own exits (the host's prepaid share and its sweep), a month", fmt(h["own"]), "", ""),
        ("Watcher, a month", fmt(h["watch"]), "", ""),
        ("B2 allowance (if adopted), competing form: F per pending payment, seconds",
         " / ".join(fmt(F) for F in B2_FS), "", ""),
        ("B2 allowance (if adopted), dedicated form: capital on F a month at 5%",
         " / ".join(f"{capital_cost(F, 0.05, MONTH_DAYS):,.0f}" for F in B2_FS), "", ""),
        ("**Host overhead, a month**", f"**{fmt(h['total'])}**", "**Member overhead, a month**",
         f"**{fmt(m['total'])}**"),
        ("**as % of channel a year**", f"**{pct(YEAR_MONTHS * h['total'] / fx.channel)}**",
         "**as % of balance a year**", f"**{pct(YEAR_MONTHS * m['total'] / balance(fx))}**"),
    ]
    for r in rows:
        print("| " + " | ".join(r) + " |")


def table_starter(Rfix=None):
    print("\n## H. The smallest starter channel (channel_sat) keeping overhead under 1% / 2% / 5% "
          "a year")
    print("Host: overhead a year as a share of channel_sat. Member: overhead a year as a share of "
          "its balance. \"> 1 BTC\": not reached at any channel up to 1 BTC.\n")
    print("| Members | f | BTC | Host ≤ 1% | Host ≤ 2% | Host ≤ 5% | Member ≤ 1% | Member ≤ 2% | "
          "Member ≤ 5% |")
    print("|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            for price in PRICES:
                hs, ms = zip(*(starter(n, f, price, t, Rfix) for t in THRESHOLDS))
                print(f"| {n} | {f} | {k(price)} | " + " | ".join(fmin(c) for c in hs + ms) + " |")


LEVERS = [
    ("base: T1's shape, R by the rule", {}),
    ("R fixed at 2", {"Rfix": 2}),
    ("R fixed at 10", {"Rfix": 10}),
    ("4 members (one level)", {"n": 4}),
    ("64 members", {"n": 64}),
    ("16 members, arity 2 ([2, 2, 2, 3])", {"levels": [2, 2, 2, 3]}),
    ("16 members, arity 4, three levels ([4, 4, 3])", {"levels": [4, 4, 3]}),
    ("16 members, one node ([16, 3])", {"levels": [16, 3]}),
    ("stragglers 0%", {"hkw": {"straggle": 0.0}}),
    ("stragglers 5%", {"hkw": {"straggle": 0.05}}),
    ("I-2 stalls 0%", {"hkw": {"stall": 0.0}}),
    ("I-2 stalls 2%", {"hkw": {"stall": 0.02}}),
    ("own exits 0%", {"hkw": {"ownexit": 0.0}, "mkw": {"ownexit": 0.0}}),
    ("own exits 3%", {"hkw": {"ownexit": 0.03}, "mkw": {"ownexit": 0.03}}),
    ("factory life 60 + 3 days (one renewal every two months)", {"hkw": {"active_days": 60}}),
    ("routine spends in the nightly window (16% lower, #368 3.5)", {"hkw": {"sched": SCHED_SAVING}}),
    ("departures 0% a month", {"hkw": {"depart": 0.0}}),
    ("departures 20% a month", {"hkw": {"depart": 0.20}}),
    ("capital at 10% a year", {"hkw": {"rate": 0.10}}),
    ("watcher $0.05 a member-month", {"hkw": {"watch_usd": 0.05}}),
    ("the member's balance 10% of channel_sat", {"mkw": {"balance_share": 0.10}}),
    ("the member's own tower ($0)", {"mkw": {"tower_usd": 0.0}}),
    ("tower $0.50 a month", {"mkw": {"tower_usd": 0.50}}),
]


def table_levers(price=100_000, t=0.02):
    print(f"\n## I. What moves the smallest channel: 16 members unless named, ${price:,}, "
          f"overhead ≤ {t:.0%} a year\n")
    print("| Lever | Host, f = 5 | Host, f = 20 | Host, f = 100 | Member, f = 5 | Member, f = 20 | "
          "Member, f = 100 |")
    print("|---|---|---|---|---|---|---|")
    for name, kw in LEVERS:
        kw = dict(kw)
        n = kw.pop("n", 16)
        hs, ms = [], []
        for f in (5, 20, 100):
            h, m = starter(n, f, price, t, **kw)
            hs.append(fmin(h))
            ms.append(fmin(m))
        print(f"| {name} | " + " | ".join(hs + ms) + " |")


def table_sensitivity(channel):
    print("\n## J. Sensitivity at 16 members, $100,000\n")
    print("| Stragglers per renewal (plus 0.5% I-2 stalls a month): host overhead / month (sat) | f = 1 | "
          "f = 5 | f = 20 | f = 100 |")
    print("|---|---|---|---|---|")
    for s in (0.0, 0.02, 0.05, 0.10, 0.25):
        row = [fmt(host_overhead(Factory(16, R_rule(f), channel), f, 100_000, straggle=s)["total"])
               for f in FEES]
        print(f"| {s:.0%} | " + " | ".join(row) + " |")
    print("\n| channel_sat | Host overhead, % of channel a year, f = 5 | f = 100 | "
          "Member overhead, % of balance a year, f = 5 | f = 100 |")
    print("|---|---|---|---|---|")
    for ch in (20_000, 50_000, 100_000, 500_000, 1_000_000):
        print(f"| {fmt(ch)} | {pct(host_pct(16, 5, 100_000, ch))} | "
              f"{pct(host_pct(16, 100, 100_000, ch))} | {pct(member_pct(16, 5, 100_000, ch))} | "
              f"{pct(member_pct(16, 100, 100_000, ch))} |")


def table_funds(channel, n=16, f=5, price=100_000):
    fx = Factory(n, R_rule(f), channel)
    h, m = host_overhead(fx, f, price), member_overhead(fx, f, price)
    print(f"\n## L. Who funds what: {n} members, {f} sat/vB, ${price:,} (sat)\n")
    print("| Item | Funded by | Locked or spent | Amount |")
    print("|---|---|---|---|")
    rows = [("Working capital (the usable receiving room)", "host", "locked; earns", fmt(working_capital(fx))),
            ("P(R), tree fees and anchors, the channel's fee and anchors to R", "host", "locked, returned",
             fmt(overhead_locked(fx))),
            ("Capital on those", "host", "spent", f"{h['capital']:,.1f} a month"),
            ("LH-1's longer life (on the whole lock; an upper bound)", "host", "spent", f"{h['lh1']:,.1f} a month"),
            ("The renewal transaction's share", "host", "spent", f"{fmt(h['rotation'])} a month"),
            ("Forced exits (stragglers, I-2 stalls)", "host", "spent", f"{fmt(h['forced'])} a month"),
            ("The prepaid share of own exits and the host's sweep", "host", "spent", f"{fmt(h['own'])} a month"),
            ("The watcher", "host", "spent", f"{fmt(h['watch'])} a month"),
            ("B2 allowance (if adopted), competing form, F = " + " / ".join(fmt(F) for F in B2_FS), "host",
             "locked while a payment is pending (seconds); lapses once the member holds more than the "
             "room less F", "0 a month"),
            ("B2 allowance (if adopted), dedicated form, F = " + " / ".join(fmt(F) for F in B2_FS), "host",
             "locked for the whole life", " / ".join(f"{capital_cost(F, 0.05, MONTH_DAYS):,.0f}"
                                                     for F in B2_FS) + " a month"),
            ("Option N (if adopted): honest loss at silent rates 1e-5 / 1e-4 / 1e-3; griefing at "
             "g = 0.1% / 1%", "host", "spent", " / ".join(fmt(x) if x >= 10 else f"{x:g}" for x in N_HONEST)
             + "; " + " / ".join(fmt(x) for x in N_GRIEF) + " a month"),
            ("Backing", "member", "spent only in an attack", f"up to {fmt(backing_at_risk(fx))} at risk"),
            ("Coin reserve (opt-in)", "member", "locked in its wallet", fmt(COIN_RESERVE)),
            ("Tower", "member", "spent", f"{fmt(m['tower'])} a month"),
            ("Its own exit's fees above R and its sweep", "member", "spent when it leaves alone",
             f"{fmt(member_exit_fees(fx, f))} per exit")]
    for r in rows:
        print("| " + " | ".join(r) + " |")


def table_options():
    print("\n## K. Optional and outside terms (per member)\n")
    print("| Term | Locked | Spent | Who pays |")
    print("|---|---|---|---|")
    print(f"| Tower cover at E (#363 option D) | 0 | {TOWER_PER_PAYOUT} sat per payout at E, "
          f"average 2024-2026 | the member's subscription or the provider's pool, not the host |")
    for F, what in ((B2_F_CAPPED, "capped cover (#369 0R, D-cover10-31)"),
                    (B2_F, "the 50,000 floor (#356 3.3)"), (B2_F_S23, "S23 (#369 2.1, D-cover10-4)")):
        print(f"| B2 allowance, F = {fmt(F)}, {what}; not adopted | competing: {fmt(F)} per covered "
              f"pending payment, seconds, from the host's side; dedicated (#369 2.4, D-cover10-5 / -22): "
              f"{fmt(F)} for the whole life, {capital_cost(F, 0.05, MONTH_DAYS):,.0f} a month at 5% | up to "
              f"F + 330 = {fmt(F + 330)} per seat and factory | the host |")
    print("| Option N, the no-retain timeout (#369 5.6, not adopted) | 0 | the honest loss "
          + " / ".join(f"{x:g}" for x in N_HONEST) + " per member a month at silent rates 1e-5 / 1e-4 "
          "/ 1e-3; griefing " + " / ".join(fmt(x) for x in N_GRIEF) + " per member a month at g = 0.1% / "
          "1% a seat-month | the host |")
    print(f"| Coin reserve (#359 5.3, opt-in) | {fmt(COIN_RESERVE)} in the member's wallet, unspent "
          f"| only by a coin rung in an attack, at most min(coin, k_c x payment) | the member |")
    print(f"| Backing (#359 3, on by default) | none extra: part of the balance | only in an attack, "
          f"up to min(payment, {fmt(BACKING_X_ABS)}, half the balance) | the member |")
    for f in FEES:
        fx = Factory(16, R_rule(f))
        print(f"| On-chain fee float for {STRAGGLE:.0%} stragglers and {STALL:.1%} stalls at f = {f} "
              f"(16 members) | {fmt(STRAGGLE * fx.straggler(f) + STALL * fx.stall(f))} per member a "
              f"month, outside channels | "
              f"as forced exits | the host |")


def table_feeyear(n=16, price=100_000):
    print(f"\n## M. A fee-weighted year: {n} members, ${price:,}, host overhead a month (sat) weighted "
          "by FEE-TIMING.md (#368) 2.1's share of time in each band")
    print("Bands: at or under 5, 5-10, 10-20, 20-50, 50-100, 100-300, above 300 sat/vB; each charged "
          "at its floor (" + " / ".join(map(str, BAND_FLOOR)) + ") or its middle ("
          + " / ".join(map(str, BAND_MID)) + ") [A]; R by the rule at that rate.\n")
    print("| Period | Time at or under 5 sat/vB | above 20 | above 100 | Host overhead / month, band "
          "floors | band middles | band middles, routine spends in the nightly window (16% lower) | "
          "% of channel a year (middles) | % of earnings at 4% (middles) |")
    print("|---|---|---|---|---|---|---|---|---|")
    fx = Factory(n, R_rule(5))
    for name, years in FEE_PERIODS:
        b = band_shares(years)
        lo = weighted_overhead(n, price, years, BAND_FLOOR)
        mid = weighted_overhead(n, price, years, BAND_MID)
        sch = weighted_overhead(n, price, years, BAND_MID, sched=SCHED_SAVING)
        print(f"| {name} | {pct(b[0], 1)} | {pct(sum(b[3:]), 1)} | {pct(sum(b[5:]), 1)} | {fmt(lo)} | "
              f"{fmt(mid)} | {fmt(sch)} | {pct(YEAR_MONTHS * mid / CHANNEL_SAT)} | "
              f"{pct(mid / earnings(fx, 0.04), 0)} |")


def one(n, f, price, channel, Rfix):
    R = Rfix or R_rule(f)
    fx = Factory(n, R, channel)
    h, m = host_overhead(fx, f, price), member_overhead(fx, f, price)
    print(f"{n} members, market {f:g} sat/vB, R {R:g}, BTC ${price:,}, channel_sat {channel:,}")
    print(f"  funding per factory      {fmt(fx.funding)} sat (${usd(fx.funding, price):,.2f}), "
          f"{fx.n_tx} tree transactions, deepest path {fx.path_vb} vB")
    rows = [("WORKING CAPITAL (usable room)", working_capital(fx)),
            ("P(R) (locked)", fx.lock_P()),
            ("tree fees + anchors (locked)", fx.lock_tree()),
            ("channel fee + anchor to R (locked)", fx.commit_floor()),
            ("OVERHEAD LOCKED", overhead_locked(fx)),
            ("LOCKED per member", fx.lock_total()),
            ("rotation share per life (spent)", fx.rotation(f)),
            ("own exit (spent, per event)", fx.own_exit(f)),
            ("forced exit (spent, per event)", fx.forced_exit(f)),
            ("straggler (path + cheaper of force/E)", fx.straggler(f)),
            ("working capital cost / month at 5%", wc_cost(fx)),
            ("HOST OVERHEAD / month", h["total"]),
            ("MEMBER OVERHEAD / month", m["total"]),
            ("member's own exit fees (per event)", member_exit_fees(fx, f))]
    for label, v in rows:
        print(f"  {label:37s} {fmt(v):>10s} sat  ${usd(v, price):,.2f}")
    print(f"  host overhead, % of channel a year    {pct(YEAR_MONTHS * h['total'] / channel)}")
    print(f"  host overhead, % of earnings at " + " / ".join(f"{y:.0%}" for y in EARN_YIELDS) + "  "
          + " / ".join(pct(h["total"] / earnings(fx, y), 0) for y in EARN_YIELDS))
    print(f"  member overhead, % of balance a year  {pct(YEAR_MONTHS * m['total'] / balance(fx))}")
    print("  smallest channel whose earnings at " + " / ".join(f"{y:.0%}" for y in EARN_YIELDS)
          + " cover the host's overhead: " + " / ".join(fmin(earn_even(n, f, price, y, Rfix))
                                                        for y in EARN_YIELDS))
    for t in THRESHOLDS:
        hs, ms = starter(n, f, price, t, Rfix)
        print(f"  smallest channel, overhead <= {t:.0%} a year: host {fmin(hs)}, member {fmin(ms)}; "
              f"locked overhead <= {t:.0%} of channel: {fmt(ceil_div(overhead_locked(fx), t * 1000) * 1000)}")


def main(argv):
    global STRAGGLE, OWNEXIT
    checks()
    channel, Rfix = CHANNEL_SAT, None
    args = list(argv)

    def take(flag, conv):
        if flag in args:
            i = args.index(flag)
            v = conv(args[i + 1])
            del args[i:i + 2]
            return v
        return None
    channel = take("--channel", int) or channel
    Rfix = take("--R", float)
    s = take("--straggle", float)
    STRAGGLE = STRAGGLE if s is None else s
    o = take("--ownexit", float)
    OWNEXIT = OWNEXIT if o is None else o
    if args[:1] == ["--check"]:
        print("checks passed")
        return 0
    if args[:1] == ["--one"] and len(args) == 4:
        one(int(args[1]), float(args[2]), int(args[3]), channel, Rfix)
        return 0
    if args:
        print(__doc__)
        return 2
    print("# Host economics model output (tools/hostecon/model.py)")
    table_commit(channel, Rfix)
    table_events(channel, Rfix)
    table_capital(channel, Rfix)
    table_host_items(channel, Rfix)
    table_host_pct(channel, Rfix)
    table_member(channel, Rfix)
    table_side(channel)
    table_starter(Rfix)
    table_levers()
    table_sensitivity(channel)
    table_options()
    table_funds(channel)
    table_feeyear()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
