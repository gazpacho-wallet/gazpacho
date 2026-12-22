#!/usr/bin/env python3
"""LSP viability: what a Gazpacho host's overhead is made of, what it costs against the
alternatives an LSP has today, the revenue it can collect, and the charge per member that breaks
even or earns a return on capital, for small, mid and large hosts.

Model for docs/design-2026-12/LSP-VIABILITY.md. It IMPORTS tools/hostecon/model.py (#367,
HOST-ECONOMICS.md) for every factory size, fee and per-event cost, so the two cannot drift: the
host's 319 sat a month at 16 members, 5 sat/vB and $100k is #367's number, reproduced here and
checked in checks(). What this model adds is marked where it is defined:
  - stragglers who share a path (several stragglers in one renewal publish shared tree
    transactions once), and the extra inputs a cut adds to the next renewal (#367 8 item 10);
  - cheap-hour scheduling of the renewal and the forced exits (#368 D-feetime-3);
  - a plain Lightning channel per user, with the same user behaviour, for comparison, with the
    factory's stragglers split into the vanished (forced by both) and the late who return (forced
    by the factory only);
  - what an up-front seat price must cover by factory size, and the owner's Q4 alone (a joining
    fee and per-payment fees) against each tier's break-even;
  - published prices of today's LSPs, liquidity markets and Ark, per user per year;
  - revenue sources, fixed operating costs per host tier, and the charges that break even.

Read only: no network, no data files, no product code. Every amount is a formula from the specs
(through #367), a published figure (cited at its constant), or an assumption marked [A] that the
command line can change.

usage:
  python3 -I tools/lspbiz/model.py           every table of the document (headings A to Q)
  python3 -I tools/lspbiz/model.py --check   self-checks only
  options: --channel SAT  --straggle P  --ownexit P  (monthly rates, 0..1)

Marks: [C] spec or merged note, [B] an open branch's note (with its PR), [P] a public published
figure, VERIFIED on the page unless marked [U], [E] an estimate, [A] an assumption, [R] arithmetic.
"""
import importlib.util
import os
import sys

sys.dont_write_bytecode = True
# tools/hostecon/model.py (#367): the factory, its fees, its events. Loaded by path under its own
# name, since both files are called model.py.
_HOSTECON = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "hostecon", "model.py")
_spec = importlib.util.spec_from_file_location("hostecon_model", _HOSTECON)
H = importlib.util.module_from_spec(_spec)
sys.modules["hostecon_model"] = H
_spec.loader.exec_module(H)

fee, node_vb, Factory, R_rule = H.fee, H.node_vb, H.Factory, H.R_rule

PRICES = (50_000, 100_000, 200_000)
FEES = (1, 5, 20)
MONTH = H.MONTH_DAYS
YEAR = H.YEAR_MONTHS      # 30-day months a year (365 / 30), as #367 round 3

# ---------------------------------------------------------------- new constants
# [E] a renewal after a cut spends each published output that is not cut further as an extra input
# of the combined transaction (LADDERING-DESIGN.md 7.2): a taproot key-path input, about 58 vB.
INPUT_VB = 58
# [B] #368 FEE-TIMING 3.5, D-feetime-3: the fixed nightly window (22:00-04:00 ET) saved 6.9% to
# 28.0% of the fee in every year since 2017, about 16% on average; a Sunday-night slot about 26% on
# average (but cost 7% more in 2023). Applied only to actions with slack: the renewal and forced
# exits of stragglers. Not to I-2 stalls (a payment's expiry is coming) nor to own exits.
CHEAP_NIGHTLY = 0.16
CHEAP_WEEKLY = 0.26

# ---- a plain Lightning channel per user (the comparison) ------------------------------------
# [E] sizes, from BOLT 3 weights where it gives them, otherwise arithmetic:
OPEN_VB = 153            # [E, R] one P2WPKH input, a P2WSH funding output and change
OPEN_OUT_VB = 43         # [E] one more funding output in a batched open
COOP_CLOSE_VB = 170      # [E, R] a 2-of-2 input and two outputs
LN_COMMIT_VB = 281       # [C] BOLT 3: an anchor commitment weighs 1,124 WU with no HTLC
LN_HTLC_OUT_VB = 43      # [C] BOLT 3: 172 WU per untrimmed HTLC output
LN_HTLC_TIMEOUT_VB = 167  # [C] BOLT 3: an anchor HTLC-timeout weighs 666 WU (fee from an added input)
LN_ANCHOR = 330          # [C] BOLT 3: each anchor output is 330 sat, funded by the opener
SPLICE_VB = 139          # [E, U] a splice with no added input (Delving Bitcoin, not checked first-hand)

# ---- user behaviour (the same for both, so the comparison is fair) -------------------------
# #367's [A] rates, a month: cooperative departures 5%, stragglers 2% per renewal (one a month),
# I-2 stalls 0.5%, own unilateral exits 1%. Every leaver is replaced by a new user.
# A straggler is one of two kinds, and only one of them costs a plain channel anything [A]:
#   - VANISHED: gone for good. The factory forces it; a plain-channel LSP force-closes it too.
#     A monthly rate, so a renewal every L days carries VANISH x L / 30 of them.
#   - LATE: misses the renewal and its grace windows but comes back. The factory must still force
#     it (1242/2: "If you miss all the above payment windows, your account will be closed and funds
#     will be moved onchain"); a plain channel's user who is offline for a while costs nothing.
#     A rate per renewal. The member rejoins a later factory, which costs no transaction of its own.
# #367's 2% a renewal at 30 days is split evenly [A]: 1% vanished a month and 1% late a renewal.
VANISH = 0.01
LATE = 0.01


def straggle_rate(active_days=MONTH, vanish=VANISH, late=LATE):
    """Stragglers per renewal: the vanished of the factory's life plus the late of one renewal."""
    return vanish * active_days / MONTH + late

# ---- published prices (per user, for inbound liquidity of c sat) ---------------------------
PHOENIX_PCT = 0.01        # [P] phoenix.acinq.co/content/faq.md: liquidity "1% + mining fees"
PHOENIX_CREATE = 1_000    # [P] same page: channel creation "1000 sat"
PHOENIX_SEND_PCT = 0.004  # [P] same page: outgoing Lightning payment "0.4 % + 4 sat"
PHOENIX_SEND_BASE = 4
OLYMPUS_OPEN = 10_000     # [P] docs.zeusln.com/lsp/fees: "New Channel Open (up to 1m sats)" 10,000
                          #     sats (low-fee periods; otherwise it varies with block space demand)
LSPS2_MIN = 546           # [P] LSPS2 README example: min_fee_msat 546,000 (an example, not a price)
LSPS2_PPM = 1_200         # [P] LSPS2 README example: proportional 1,200 ppm
BREEZ_PCT = 0.004         # [P, U] Breez: "0.4% of the amount received", page now 404
LEASE_BASE = 2_000        # [P] CLN funderupdate: lease_fee_base_msat default 2k sats
LEASE_PCT = 0.0065        # [P] CLN funderupdate: lease_fee_basis default 0.65%
LEASE_BLOCKS = 4_032      # [C] bLIP liquidity ads: a lease lasts 4,032 blocks (about 28 days)
MAGMA_APR = (0.026, 0.04)  # [P] Second's blog on Amboss Magma (2025-09-11): about 2.6% APR above
                          #     1 BTC, "often exceeding 4%" below; listings, not completed sales
THOR_USD_PER_MSAT = 10.83  # [P] bitrefill.com lightning-channel: 1,000,000 sat for $10.83, kept 30
                          #     days (listed as sold out)
ARK_REFRESH_MAX = 0.005   # [P] second.tech/docs/learn/lifetime: a refresh is "free during a VTXO's
                          #     last two days of lifetime and costs up to 0.5% before that"
ARK_LIFE_DAYS = 28        # [P] same page: "VTXOs created by refreshes have a 28-day lifetime"

# ---- revenue examples [A] -------------------------------------------------------------------
PAYMENTS_OUT = 15         # payments a member sends a month
PAYMENT_AVG = 5_000       # sat per payment
RECEIVED = 75_000         # sat a member receives a month
TENURE_MONTHS = 12        # a member's stay, for spreading a joining fee (8.5% leave a month)

# ---- host tiers [A] -------------------------------------------------------------------------
# fixed operating cost a month in USD: servers, node, bitcoind, monitoring, part of a person's time
TIERS = {
    "small": dict(factories=1, members=32, levels=None, fixed_usd=30, cheap=0.0),
    "mid": dict(factories=30, members=32, levels=None, fixed_usd=300, cheap=CHEAP_NIGHTLY),
    "large": dict(factories=150, members=64, levels=None, fixed_usd=3_000, cheap=CHEAP_NIGHTLY),
}
RETURNS = (0.0, 0.10, 0.20)
# proposed default charges per tier [A]: (joining fee, monthly fee at each renewal), sat
# The joining fee is paid UP FRONT by Lightning before the member signs (GRIEFING-AUDIT D-grief-1,
# branch griefing-audit): at least one calm-market forced exit (a straggler at 1 sat/vB, checked), so
# a seat that is abandoned on purpose has paid for its own exit. A refundable deposit would not do
# this: it goes back to the member, the griefer included, and prices nothing.
# The joining fee is taken from the member's first settled payment (term 64 as today, within owner
# decision 7 and Q4), at the Everyday preset's ceiling (Q3, 2,000). A seat that never settles a
# payment pays nothing (D-lspbiz-17). The monthly fee is a proposed term (D-lspbiz-7), set so that
# each tier breaks even with no routing income and no yield.
Q3_JOIN_MAX = 2_000
DEFAULTS = {"small": (Q3_JOIN_MAX, 1_100), "mid": (Q3_JOIN_MAX, 500), "large": (Q3_JOIN_MAX, 500)}
ROUTING_PPM, ROUTING_BASE = 2_500, 1   # the Everyday preset's ceiling, 1 sat + 2,500 ppm (Q3)

FLOAT_MONTHS = 1          # [A] the on-chain fee float held outside the channels: a month's spend


# ---------------------------------------------------------------- shapes
def levels_for(n):
    """T1's shape (terms.md 11) up to 64 members; above, more levels of 4 ending in T1's binary
    split ([4, 4, 4, 3] for 256), groups of at most 4 at the bottom as in T1. Ours above 64 [A]."""
    if n <= 64:
        return H.t1_shape(n)
    d = 1
    while 4 ** d * 4 < n:
        d += 1
    return [4] * d + [3]


def make(n, f, channel=H.CHANNEL_SAT, levels=None, Rfix=None):
    return Factory(n, Rfix or R_rule(f), channel, levels or levels_for(n))


# ---------------------------------------------------------------- the tree, node by node
def tree_nodes(fx):
    """Every tree transaction with the members under it and its children (node or channel)."""
    out = []

    def walk(t):
        if t[0] == "chan":
            return 1
        kids = [walk(k) for k in t[2]]
        out.append((len(t[2]), sum(kids), kids, [k[0] for k in t[2]]))
        return sum(kids)
    walk(fx.tree)
    return out


def node_cost(fx, f, k):
    """Publishing one tree transaction of k outputs at market f: its prepaid fee and anchor (from
    the lock) and, above R, the host's child (#367 path_cost, one node)."""
    v = node_vb(k)
    return fee(fx.R, v) + H.ANCHOR_TREE + fx.bump(f, v, fee(fx.R, v))


def stragglers_shared(fx, f, p):
    """[R] Expected cost per renewal, per member, of stragglers at rate p (independent members):
    each tree transaction is published once if any straggler is under it (probability
    1 - (1 - p)^m), each straggler adds its commitment and sweep (or leaves its channel to E, the
    cheaper, as #367's straggler), and every published output that is not cut further and is not a
    straggler's channel becomes an extra input of the next renewal. #367 counts each straggler's
    whole path alone (worst case); the two agree when stragglers are rare."""
    q = lambda m: 1 - (1 - p) ** m  # noqa: E731
    tree = inputs = 0.0
    for k, m, kids, kinds in tree_nodes(fx):
        pub = q(m)
        tree += pub * node_cost(fx, f, k)
        for km, kind in zip(kids, kinds):
            inputs += pub - (p if kind == "chan" else q(km))
    last = min(fx.commit_and_sweep(f), fx.channel + H.P(fx.R))
    rate = max(f, fx.R)
    return {"tree": tree / fx.n, "last": p * last, "inputs": inputs * fee(rate, INPUT_VB) / fx.n}


def stragglers_alone(fx, f, p):
    """#367's count: each straggler pays its whole deepest path alone."""
    return p * fx.straggler(f)


# ---------------------------------------------------------------- the host's month
def host_month(fx, f, price, straggle=None, stall=None, ownexit=None, active_days=MONTH,
               cheap=0.0, shared=True, watch_usd=None):
    """The host's overhead per member per 30 days, by item (sat). With shared=False and cheap=0 it
    is #367's host_overhead exactly, with its `sched` = cheap (checked). cheap: the share of the
    market fee saved by scheduling the renewal, the stragglers' forced exits and the host's sweep
    after an own exit in cheap hours (#367 round 3's set; a stall is not scheduled). Cooperative
    departures are a monthly rate, so a renewal every active_days carries DEPART x active_days / 30 of them
    (#367 keeps one month's worth; the same at 30 days)."""
    straggle = H.STRAGGLE if straggle is None else straggle
    stall = H.STALL if stall is None else stall
    ownexit = H.OWNEXIT if ownexit is None else ownexit
    per_life = MONTH / active_days
    base = H.host_overhead(fx, f, price, straggle=straggle, stall=stall, ownexit=ownexit,
                           watch_usd=watch_usd, active_days=active_days, sched=cheap)
    fc = f * (1 - cheap)
    o = {"capital": base["capital"], "lh1": base["lh1"],
         "rotation": fx.rotation(fc, departing=H.DEPART * active_days / MONTH) * per_life}
    if shared:
        s = stragglers_shared(fx, fc, straggle)
        o["str_tree"], o["str_last"], o["str_inputs"] = (v * per_life for v in s.values())
    else:
        o["str_tree"] = straggle * fx.path_cost(fc) * per_life
        o["str_last"] = straggle * (fx.straggler(fc) - fx.path_cost(fc)) * per_life
        o["str_inputs"] = 0.0
    o["stall"] = stall * fx.stall(f)
    o["own"], o["watch"] = base["own"], base["watch"]
    o["total"] = sum(o.values())
    return o


# ---------------------------------------------------------------- a plain channel per user
def plain_year(f, price, channel=H.CHANNEL_SAT, batched=False, splices=0, R=None,
               straggle=None, stall=None, ownexit=None, depart=None, cheap=0.0):
    """What an LSP spends on chain a year per user seat with ONE plain Lightning channel per user,
    the same behaviour as the factory (leavers replaced by new users), sat. The LSP opens and funds
    every channel (as JIT or LSPS1 LSPs do) and pays the commitment fee and both anchors (BOLT 3:
    the opener pays). Its commitments are signed at R (the same rule as the factory) and bumped
    above it. Capital and the watcher are as in the factory and are added by the caller. cheap: the
    share of the market fee saved by scheduling the actions with slack (cooperative and forced
    closes) in cheap hours, as the factory's renewal and stragglers."""
    straggle = H.STRAGGLE if straggle is None else straggle
    stall = H.STALL if stall is None else stall
    ownexit = H.OWNEXIT if ownexit is None else ownexit
    depart = H.DEPART if depart is None else depart
    R = R or R_rule(f)
    leave = depart + straggle + stall + ownexit
    open_one = fee(f, OPEN_OUT_VB) if batched else fee(f, OPEN_VB)

    fc = f * (1 - cheap)

    def commit(m, extra=0):
        """The LSP's own commitment at R, with a child above R that spends the LSP's anchor. Both
        330-sat anchors are the opener's: with a child the LSP's own goes to the fee and the
        other is lost; with none, both are lost."""
        v = LN_COMMIT_VB + extra
        bump = max(0, fee(m, v + H.CHILD_VB) - fee(R, v) - LN_ANCHOR) if m > R else 0
        return fee(R, v) + bump + 2 * LN_ANCHOR
    force = commit(fc) + fee(max(fc, 1), H.SWEEP_VB)
    stall_one = (commit(f, LN_HTLC_OUT_VB) + fee(max(f, 1), H.SWEEP_VB)
                 + fee(max(f, 1), LN_HTLC_TIMEOUT_VB + H.CHILD_VB))
    # the user closes alone: its commitment carries the LSP's fee at R and both anchors; the user
    # bumps; the LSP sweeps its own output, scheduled as the factory host's sweep after an own exit
    own_one = fee(R, LN_COMMIT_VB) + 2 * LN_ANCHOR + fee(max(fc, 1), H.SWEEP_VB)
    o = {"opens": YEAR * leave * open_one,
         "coop": YEAR * depart * fee(max(fc, 1), COOP_CLOSE_VB),
         "forced": YEAR * straggle * force,
         "stall": YEAR * stall * stall_one,
         "own": YEAR * ownexit * own_one,
         "splices": splices * fee(f, SPLICE_VB)}
    o["total"] = sum(o.values())
    return o


# ---------------------------------------------------------------- published prices
def prices_year(f, price, c=H.CHANNEL_SAT):
    """What a user pays a year today for c sat of inbound liquidity (or its nearest product), sat.
    One-off fees are spread over TENURE_MONTHS; rentals are renewed for a year. Each row says what
    it is (an LSP's price, a configuration default, a spec example, a listing)."""
    year = YEAR / TENURE_MONTHS
    thor = THOR_USD_PER_MSAT / price * 1e8 * c / 1_000_000 * 365 / 30
    leases = 365 * 144 / LEASE_BLOCKS
    return [
        ("Phoenix (ACINQ): liquidity 1% + mining fee, bought once a year", "LSP price",
         year * (PHOENIX_PCT * c + fee(f, SPLICE_VB))),
        ("Phoenix: channel creation fee, once per user", "LSP price", year * PHOENIX_CREATE),
        (f"Phoenix: sends at 0.4% + 4 sat, {PAYMENTS_OUT} payments of {PAYMENT_AVG:,} a month",
         "LSP price", YEAR * PAYMENTS_OUT * (PHOENIX_SEND_PCT * PAYMENT_AVG + PHOENIX_SEND_BASE)),
        ("ZEUS Olympus: new channel up to 1M sat, low-fee periods", "LSP price", year * OLYMPUS_OPEN),
        ("LSPS2 / bLIP-52: the spec's example parameters", "spec example",
         year * max(LSPS2_MIN, LSPS2_PPM * c / 1e6)),
        ("Breez: 0.4% of the amount received [U]", "LSP price, unverified", year * BREEZ_PCT * c),
        ("Liquidity ads: CLN's default lease, renewed for a year", "config default",
         leases * (LEASE_BASE + LEASE_PCT * c)),
        ("Amboss Magma: 2.6% APR (above 1 BTC)", "listings", MAGMA_APR[0] * c),
        ("Amboss Magma: 4% APR (below 1 BTC)", "listings", MAGMA_APR[1] * c),
        ("Bitrefill Thor: $10.83 per 1M sat per 30 days, renewed", "LSP price, sold out", thor),
        ("Ark (Second): refresh in a VTXO's last two days, on the balance",
         "operator price; its own cost unpublished", 0.0),
        ("Ark (Second): refresh up to 0.5% earlier, 13 times a year, on the balance",
         "operator price, ceiling", 365 / ARK_LIFE_DAYS * ARK_REFRESH_MAX * H.BALANCE_SHARE * c),
    ]


# ---------------------------------------------------------------- revenue
def routing_month():
    """[A] the member's sends at the Everyday preset's ceiling, sat a month."""
    return PAYMENTS_OUT * (ROUTING_BASE + PAYMENT_AVG * ROUTING_PPM / 1e6)


def seat_cover(n, f=1):
    """The smallest up-front seat price (to 100 sat) that pays the costliest thing one seat can make
    the host do in a market at f, in a factory of n members: a straggler forced out, an I-2 stall
    (one payment) forced out, or the host's share of the seat's own exit. At f = 1 this is the
    calm-market cover D-grief-1 asks for."""
    fx = make(n, f)
    worst = max(fx.straggler(f), fx.stall(f), fx.own_exit(f))
    return -(-int(round(worst)) // 100) * 100


def revenue_examples(price):
    """Each revenue source with a plain example, per member per month (sat), and who pays."""
    out_vol = PAYMENTS_OUT * PAYMENT_AVG
    routing = routing_month()
    return [
        ("Routing fee on sends, a signed quote within terms 66/68 (OD-15)",
         f"{PAYMENTS_OUT} payments of {PAYMENT_AVG:,} sat at 1 sat + 2,500 ppm (the Everyday "
         "preset's ceiling)", "the member, per payment sent", routing),
        ("Fee on payments received (a share of each payment into the factory)",
         f"{RECEIVED:,} sat received at 0.25%", "the member, from what it receives",
         RECEIVED * 0.0025),
        ("Joining fee (term 64), spread over a stay",
         f"{Q3_JOIN_MAX:,} sat (the Everyday ceiling), taken from the first settled payment, over "
         f"{TENURE_MONTHS} months", "a new member, once, from what it first receives; a seat that "
         "never settles a payment pays nothing", Q3_JOIN_MAX / TENURE_MONTHS),
        ("Joining fee paid up front, before signing (would end free seats: owner decision 7)",
         f"{seat_cover(32):,} sat (32 members) or {seat_cover(64):,} (64), one calm-market forced "
         f"exit, over {TENURE_MONTHS} months", "every new member, griefer included, before it holds "
         "a seat", seat_cover(32) / TENURE_MONTHS),
        ("Initial fee deducted from a required minimum deposit (the designer's 1242/2)",
         f"{Q3_JOIN_MAX:,} sat deducted as the deposit arrives; sending disabled until it is reached",
         "a new member, from what it first receives; a seat that never deposits pays nothing",
         Q3_JOIN_MAX / TENURE_MONTHS),
        ("Refundable minimum deposit, nothing deducted (the designer's 1242/2)",
         "any amount the seat must hold before it counts, returned in full", "nobody: it goes back "
         "to the member, a griefer included, so it prices nothing (GRIEFING-AUDIT M2)", 0.0),
        ("Monthly maintenance fee at each renewal (the move fee; not a term yet)",
         "500 sat at each move", "the member, from its balance, at each renewal", 500.0),
        ("Inbound liquidity sale (real 1.0's sales)",
         "100,000 sat of extra room at 1% once a year", "the member who buys", 1_000 / YEAR),
        ("The host's own public-channel fees on payments into the factory",
         f"{RECEIVED:,} sat at the network median 100 ppm", "the sender, on the public network",
         RECEIVED * 100 / 1e6),
        ("Exit fee above R on a cooperative departure",
         "at most what the member would pay to leave alone (685 sat at 5 sat/vB), 5% a month",
         "a departing member with a balance", 0.05 * 685),
        ("Cheap-hour batching discount (passed on, not earned)",
         "renewal and forced exits in the nightly window: about 16% of their market fee",
         "the host keeps or shares it", 0.0),
    ]


# ---------------------------------------------------------------- tiers
def tier_charge(tier, f, price, ret, channel=H.CHANNEL_SAT, yield_=0.0):
    """The charge per member per month (sat) at which a host of this tier covers what it spends
    (the renewal, exits, the watcher), its fixed costs and a yearly return `ret` on its capital
    (the whole lock plus a month's spend as float), less routing earnings at a yearly yield
    `yield_` on the working capital. Break even (ret = 0) carries no cost of capital."""
    t = TIERS[tier]
    fx = make(t["members"], f, channel, t["levels"])
    o = host_month(fx, f, price, cheap=t["cheap"])
    members = t["factories"] * t["members"]
    fixed = H.sat(t["fixed_usd"], price) / members
    spend = sum(o[x] for x in ("rotation", "str_tree", "str_last", "str_inputs", "stall", "own",
                               "watch"))
    capital = fx.lock_total() + FLOAT_MONTHS * spend
    # the return is on the whole lock for its whole life, LH-1's longer life included; #367's 5%
    # capital items are left out, so capital is charged once, at `ret`
    return (spend + fixed + capital * ret * (1 + H.LH1_FRAC) * MONTH / 365
            - H.working_capital(fx) * yield_ * MONTH / 365)


def plain_charge(tier, f, price, ret, channel=H.CHANNEL_SAT, yield_=0.0, straggle=VANISH):
    """The same charge for an LSP with the same users and fixed costs but one plain channel per
    user (plain_year): its spend, its watcher and fixed costs, and the return on the channel's
    capital plus a month's spend as float. It schedules in the tier's cheap hours, as the factory
    host does, and force-closes only the vanished (a late user costs it nothing)."""
    t = TIERS[tier]
    spend = plain_year(f, price, channel, straggle=straggle, cheap=t["cheap"])["total"] / YEAR
    members = t["factories"] * t["members"]
    fixed = H.sat(t["fixed_usd"], price) / members + H.sat(H.HOST_WATCH_USD, price)
    capital = channel + FLOAT_MONTHS * spend
    return spend + fixed + capital * ret * MONTH / 365 - channel * yield_ * MONTH / 365


def charged(tier, join=None, monthly=None, routing=False, tenure=TENURE_MONTHS):
    """What a configuration collects per member a month (sat): the joining fee over the stay, the
    monthly fee and, if asked, the member's sends at the Everyday ceiling."""
    j, m = DEFAULTS[tier]
    j = j if join is None else join
    m = m if monthly is None else monthly
    return j / tenure + m + (routing_month() if routing else 0.0)


def max_fee_level(tier, income, price=1e5, channel=H.CHANNEL_SAT, yield_=0.0):
    """The highest market fee (to 0.5 sat/vB, up to 50) at which `income` a month still breaks
    even for the tier; 0 if it never does."""
    best = 0.0
    f = 1.0
    while f <= 50:
        if income >= tier_charge(tier, f, price, 0, channel, yield_):
            best = f
        f += 0.5
    return best


def yield_needed(tier, income, f=5, price=1e5, channel=H.CHANNEL_SAT):
    """The yearly yield on the room (routing, sales; other than the members' own send fees) at
    which `income` a month breaks even for the tier. tier_charge is linear in the yield."""
    b0 = tier_charge(tier, f, price, 0, channel)
    per = b0 - tier_charge(tier, f, price, 0, channel, yield_=0.01)
    return max(0.0, (b0 - income) / per / 100)


def tier_min_channel(tier, f, price, share, ret=0.0):
    """The smallest channel_sat (to 1,000) at which the tier's break-even charge a year is at most
    `share` of the channel (the cost of capital excluded when ret = 0)."""
    def s(c):
        return YEAR * tier_charge(tier, f, price, ret, c) / c
    return H.min_channel(s, share)


# ---------------------------------------------------------------- checks
def checks():
    H.checks()
    # #367's headline, reproduced through this model's own path
    fx = make(16, 5)
    old = H.host_overhead(fx, 5, 100_000)["total"]
    new = host_month(fx, 5, 100_000, shared=False)["total"]
    assert abs(old - new) < 1e-6 and round(old) == 319, (old, new)
    old = H.host_overhead(fx, 20, 100_000, sched=CHEAP_NIGHTLY)["total"]
    new = host_month(fx, 20, 100_000, shared=False, cheap=CHEAP_NIGHTLY)["total"]
    assert abs(old - new) < 1e-6, (old, new)
    assert levels_for(16) == [4, 3] and levels_for(64) == [4, 4, 3] and levels_for(256) == [4, 4, 4, 3]
    for n in (4, 16, 64, 256):
        for f in FEES:
            fx = make(n, f)
            for p in (0.005, 0.02, 0.05):
                sh = stragglers_shared(fx, f, p)
                # sharing never costs more tree than each straggler alone
                assert sh["tree"] <= p * fx.path_cost(f) + 1e-9, (n, f, p)
                assert sh["inputs"] >= 0
            # cheap hours never raise the month
            assert host_month(fx, f, 1e5, cheap=0.16)["total"] <= host_month(fx, f, 1e5)["total"]
    # the shared tree part, averaged over members, equals the mean path cost as p -> 0
    fx = make(16, 5)
    p = 1e-7
    mean_path = sum(sum(node_cost(fx, 5, k) for k in path)
                    for path in H.paths(fx.tree).values()) / fx.n
    assert abs(stragglers_shared(fx, 5, p)["tree"] / p - mean_path) < 1e-3 * mean_path
    # a plain channel's year grows with the fee
    v = [plain_year(f, 1e5)["total"] for f in (1, 5, 20, 100)]
    assert all(a < b for a, b in zip(v, v[1:]))
    # tiers: more return needs more charge; bigger hosts never need more per member
    for f in FEES:
        for price in PRICES:
            for tier in TIERS:
                c = [tier_charge(tier, f, price, r) for r in RETURNS]
                assert c == sorted(c)
            assert tier_charge("small", f, price, 0) >= tier_charge("mid", f, price, 0), (f, price)
    # the proposed defaults break even at 5 sat/vB and $100k with no routing and no yield
    for tier in DEFAULTS:
        assert charged(tier) >= tier_charge(tier, 5, 1e5, 0), tier
    # an up-front seat price sized by seat_cover pays every calm-market forced exit one seat can
    # cause in a factory of that size: a straggler, a stall (the costliest) and an own exit
    for n in (16, 32, 64, 256):
        fx = make(n, 1)
        c = seat_cover(n)
        assert c >= fx.straggler(1) and c >= fx.stall(1) and c >= fx.own_exit(1), n
    assert seat_cover(64) >= 3_869  # the stall at 64 members, rev372 M1
    # stragglers split: at 30 days the factory's straggler rate is #367's 2%
    assert abs(straggle_rate() - H.STRAGGLE) < 1e-12
    # a plain channel with only the vanished forced costs less than with every straggler forced
    for f in FEES:
        assert plain_year(f, 1e5, straggle=VANISH)["total"] < plain_year(f, 1e5)["total"]
    # the owner's Q4 alone: yield_needed is where it breaks even
    for tier in TIERS:
        q4 = charged(tier, monthly=0, routing=True)
        y = yield_needed(tier, q4)
        assert abs(tier_charge(tier, 5, 1e5, 0, yield_=y) - q4) < 1e-6 or y == 0, tier
    return True


# ---------------------------------------------------------------- output
def fmt(x):
    return f"{x:,.0f}"


def usd(s, price):
    return f"${s * price / 1e8:,.2f}"


def k(price):
    return f"${price // 1000}k"


def row(*cells):
    print("| " + " | ".join(str(c) for c in cells) + " |")


def head(*cells):
    row(*cells)
    print("|" + "---|" * len(cells))


ITEMS = [("capital", "Capital on the locked overhead (P(R), tree and channel fees and anchors)",
          "rate 5% [A]; amounts [C]"),
         ("lh1", "LH-1's longer life (3.2% more capital-time on the whole lock)", "[B] #360; rate [A]"),
         ("rotation", "Renewal: the day's combined transaction and its anchor, shared",
          "size [C]; 5% departing [A]"),
         ("str_tree", "Stragglers: their tree paths", "rate 2% a renewal [A]; worst case alone [A]"),
         ("str_last", "Stragglers: commitment and sweep (or the channel left to E)", "rate [A]; sizes [C]"),
         ("str_inputs", "Stragglers: extra inputs at the next renewal (new here)", "size [E]; rate [A]"),
         ("stall", "I-2 stalls forced out (payment output, HTLC-timeout)", "rate 0.5% [A]; sizes [C, E]"),
         ("own", "Own exits: the host's prepaid fees and anchors lost", "rate 1% [A]; sizes [C]"),
         ("watch", "The host's watcher (servers)", "$0.01 a member-month [A]")]


def table_decompose():
    print("\n## A. The 319 sat a month, item by item (16 members, 5 sat/vB, $100k)")
    print("#367's count (each straggler's path alone) and this model's (stragglers share paths; a cut "
          "adds inputs to the next renewal).\n")
    fx = make(16, 5)
    a = host_month(fx, 5, 1e5, shared=False)
    b = host_month(fx, 5, 1e5)
    head("Item", "#367 (sat / month)", "Share", "Shared paths (sat / month)", "Fact or assumption")
    for key, name, tag in ITEMS:
        row(name, f"{a[key]:,.1f}", f"{a[key] / a['total']:.0%}", f"{b[key]:,.1f}", tag)
    row("**Total**", f"**{a['total']:,.1f}**", "100%", f"**{b['total']:,.1f}**", "")
    spent = sum(a[x] for x in ("rotation", "str_tree", "str_last", "stall", "own"))
    row("of which on chain (renewal, exits)", f"{spent:,.1f}", f"{spent / a['total']:.0%}", "", "")
    rates = sum(a[x] for x in ("str_tree", "str_last", "stall", "own"))
    row("of which set by assumed exit rates", f"{rates:,.1f}", f"{rates / a['total']:.0%}", "", "")


def table_event_parts():
    print("\n## B. One straggler and one stall, by part (16 members, sat)\n")
    head("Market f", "R", "Path: prepaid fees", "Path: anchors", "Path: children above R",
         "Commitment + sweep", "Straggler, all", "I-2 stall, all", "Own exit (host's share)")
    for f in FEES:
        fx = make(16, f)
        pre = sum(fee(fx.R, node_vb(kk)) for kk in fx.path_ks)
        anc = H.ANCHOR_TREE * len(fx.path_ks)
        kids = fx.path_cost(f) - pre - anc
        row(f, fx.R, fmt(pre), fmt(anc), fmt(kids), fmt(fx.straggler(f) - fx.path_cost(f)),
            fmt(fx.straggler(f)), fmt(fx.stall(f)), fmt(fx.own_exit(f)))


SENS = [
    ("base (16 members, 100,000 sat, 30 + 3 days, rates as #367)", {}, {}),
    ("stragglers 0.5% a renewal", {}, {"straggle": 0.005}),
    ("stragglers 5% a renewal", {}, {"straggle": 0.05}),
    ("own exits 0.5% a month", {}, {"ownexit": 0.005}),
    ("own exits 5% a month", {}, {"ownexit": 0.05}),
    ("stragglers and own exits both 0.5%", {}, {"straggle": 0.005, "ownexit": 0.005}),
    ("stragglers and own exits both 5%", {}, {"straggle": 0.05, "ownexit": 0.05}),
    ("I-2 stalls 0%", {}, {"stall": 0.0}),
    ("R fixed at 2", {"Rfix": 2}, {}),
    ("R fixed at 5", {"Rfix": 5}, {}),
    ("4 members", {"n": 4}, {}),
    ("64 members", {"n": 64}, {}),
    ("256 members ([4, 4, 4, 3])", {"n": 256}, {}),
    ("16 members, arity 2 ([2, 2, 2, 3])", {"levels": [2, 2, 2, 3]}, {}),
    ("16 members, [4, 4, 3]", {"levels": [4, 4, 3]}, {}),
    ("64 members, arity 8 ([8, 8, 3])", {"n": 64, "levels": [8, 8, 3]}, {}),
    ("256 members, arity 16 ([16, 16, 3])", {"n": 256, "levels": [16, 16, 3]}, {}),
    ("channel 50,000", {"channel": 50_000}, {}),
    ("channel 250,000", {"channel": 250_000}, {}),
    ("channel 1,000,000", {"channel": 1_000_000}, {}),
    ("life 60 + 3 days, stragglers per renewal as #367 (2%)", {}, {"active_days": 60}),
    ("life 60 + 3 days, stragglers 4% a renewal (2% a month)", {},
     {"active_days": 60, "straggle": 0.04}),
    ("life 90 + 3 days, stragglers per renewal as #367 (2%)", {}, {"active_days": 90}),
    ("life 90 + 3 days, stragglers 6% a renewal (2% a month)", {},
     {"active_days": 90, "straggle": 0.06}),
    ("life 90 + 3 days, stragglers 2%, own exits 2% a month (leavers between renewals go alone)",
     {}, {"active_days": 90, "ownexit": 0.02}),
    ("cheap hours, nightly (16%)", {}, {"cheap": CHEAP_NIGHTLY}),
    ("cheap hours, weekly slot (26%)", {}, {"cheap": CHEAP_WEEKLY}),
    ("256 members, 90 + 3 days, nightly, stragglers 1.5% a renewal (0.5% a month)", {"n": 256},
     {"active_days": 90, "cheap": CHEAP_NIGHTLY, "straggle": 0.015}),
]


def sens_value(fx_kw, hm_kw, f, price=1e5, shared=True):
    n = fx_kw.get("n", 16)
    fx = make(n, f, fx_kw.get("channel", H.CHANNEL_SAT), fx_kw.get("levels"), fx_kw.get("Rfix"))
    return fx, host_month(fx, f, price, shared=shared, **hm_kw)


def table_sensitivity():
    print("\n## C. Sensitivity: the host's overhead per member per month (sat; shared paths; $100k)")
    print("Each row changes one input from the base unless it says otherwise. % of channel a year in "
          "brackets.\n")
    head("Case", "f = 1", "f = 5", "f = 20", "#367's count at f = 5")
    for name, fk, hk in SENS:
        cells = []
        for f in FEES:
            fx, o = sens_value(fk, hk, f)
            cells.append(f"{fmt(o['total'])} ({YEAR * o['total'] / fx.channel:.2%})")
        _, o5 = sens_value(fk, hk, 5, shared=False)
        row(name, *cells, fmt(o5["total"]))


def table_yield():
    print("\n## D. Overhead against earnings: the yearly yield on working capital that covers it "
          "(16 members, shared paths, $100k)\n")
    head("channel_sat", "f = 1", "f = 5", "f = 20")
    for c in (50_000, 100_000, 250_000, 500_000, 1_000_000):
        cells = []
        for f in FEES:
            fx = make(16, f, c)
            o = host_month(fx, f, 1e5)
            cells.append(f"{YEAR * o['total'] / H.working_capital(fx):.2%}")
        row(fmt(c), *cells)


def table_plain():
    print("\n## E. One plain channel per user: what the LSP spends on chain a year per seat (sat)")
    print("Same users as the factory: 7.5% leave a month and are replaced (1% of them vanish and are "
          "force-closed); the factory's 1% late a renewal costs a plain channel nothing. The LSP "
          "opens and funds each channel. Capital and the watcher are the same as the factory's and "
          "left out.\n")
    head("f", "Opens", "Cooperative closes", "Forced closes", "Stalls", "Own closes", "Total",
         "Total, batched opens", "with one splice a year")
    for f in FEES:
        p = plain_year(f, 1e5, straggle=VANISH)
        b = plain_year(f, 1e5, straggle=VANISH, batched=True)
        s = plain_year(f, 1e5, straggle=VANISH, splices=1)
        row(f, fmt(p["opens"]), fmt(p["coop"]), fmt(p["forced"]), fmt(p["stall"]), fmt(p["own"]),
            fmt(p["total"]), fmt(b["total"]), fmt(s["total"]))


def table_compare():
    print("\n## F. The factory against a plain channel, per user per year (sat; $100k)")
    print("On-chain and security spend only: the capital on the receiving room is the same in both "
          "(the factory's extra locked overhead is in its column), and so is the watcher. The "
          "factory forces every straggler, 2% a renewal; the plain channel force-closes only the "
          "vanished, 1% a month. A late member who returns costs the plain channel nothing.\n")
    head("Members", "f", "Factory, #367's count", "Factory, shared paths",
         "Factory, shared + nightly", "Plain channel", "Plain, batched opens", "Plain, nightly",
         "Factory / plain", "Factory / plain, both nightly", "If every straggler vanished")
    w = H.sat(H.HOST_WATCH_USD, 1e5)
    for n in (16, 64, 256):
        for f in FEES:
            fx = make(n, f)
            a = YEAR * (host_month(fx, f, 1e5, shared=False)["total"] - w)
            b = YEAR * (host_month(fx, f, 1e5)["total"] - w)
            c = YEAR * (host_month(fx, f, 1e5, cheap=CHEAP_NIGHTLY)["total"] - w)
            p = plain_year(f, 1e5, straggle=VANISH)["total"]
            pb = plain_year(f, 1e5, straggle=VANISH, batched=True)["total"]
            pc = plain_year(f, 1e5, straggle=VANISH, cheap=CHEAP_NIGHTLY)["total"]
            pv = plain_year(f, 1e5)["total"]
            row(n, f, fmt(a), fmt(b), fmt(c), fmt(p), fmt(pb), fmt(pc), f"{b / p:.2f}x",
                f"{c / pc:.2f}x", f"{b / pv:.2f}x")
    print()
    head("Life", "Vanished a month", "Late a renewal", "Members", "Factory at f = 5",
         "Plain at f = 5", "Factory / plain, f = 1", "f = 5", "f = 20")
    for life, v, late in ((30, 0.01, 0.01), (30, 0.02, 0.01), (30, 0.02, 0.0), (90, 0.005, 0.01),
                          (90, 0.005, 0.0)):
        for n in (16, 64, 256):
            vals = {}
            for f in FEES:
                fx = make(n, f)
                b = YEAR * (host_month(fx, f, 1e5, straggle=straggle_rate(life, v, late),
                                     active_days=life, cheap=CHEAP_NIGHTLY)["total"] - w)
                p = plain_year(f, 1e5, straggle=v, cheap=CHEAP_NIGHTLY)["total"]
                vals[f] = (b, p)
            row(f"{life} + 3 days", f"{v:.1%}", f"{late:.0%}", n, fmt(vals[5][0]), fmt(vals[5][1]),
                *(f"{vals[f][0] / vals[f][1]:.2f}x" for f in FEES))


def table_prices():
    print("\n## G. What users pay today for 100,000 sat of inbound liquidity, a year (sat)")
    print(f"One-off fees spread over a {TENURE_MONTHS}-month stay; rentals renewed for a year. "
          "Mining fees at each f.\n")
    head("Product", "Kind", "f = 1", "f = 5", "f = 20", "USD at $100k, f = 5")
    rows = [prices_year(f, 1e5) for f in FEES]
    for i, (name, kind, _) in enumerate(rows[0]):
        row(name, kind, *(fmt(r[i][2]) for r in rows), usd(rows[1][i][2], 1e5))


def table_revenue():
    print("\n## H. Revenue a host can collect: plain examples, per member per month [A]\n")
    head("Source", "Example", "Who pays", "Sat / month", "USD at $100k")
    for name, ex, who, s in revenue_examples(1e5):
        row(name, ex, who, fmt(s), usd(s, 1e5))


def table_tiers():
    print("\n## I. Host tiers [A]\n")
    head("Tier", "Factories", "Members a factory", "Members", "Fixed cost a month", "Cheap hours")
    for name, t in TIERS.items():
        row(name, t["factories"], t["members"], fmt(t["factories"] * t["members"]),
            f"${t['fixed_usd']:,}", f"{t['cheap']:.0%}")


def table_charges():
    print("\n## J. The charge per member per month that breaks even, or earns 10% / 20% a year on "
          "capital (sat, USD below; channel_sat 100,000; no routing income)\n")
    head("Tier", "f", "BTC", "Break even", "10% on capital", "20% on capital", "Break even, USD",
         "10%, USD", "20%, USD")
    for tier in TIERS:
        for f in FEES:
            for price in PRICES:
                c = [tier_charge(tier, f, price, r) for r in RETURNS]
                row(tier, f, k(price), *(fmt(x) for x in c), *(usd(x, price) for x in c))


def table_charges_yield():
    print("\n## K. The same, less routing and sale income on the working capital, and against a "
          "plain-channel LSP (sat a month; $100k; f = 5; the plain LSP in the tier's cheap hours)\n")
    head("Tier", "Yield 0%: break even", "10%", "20%", "Yield 4%: break even", "10%", "20%",
         "Plain-channel LSP, same users: break even", "10%, 4% yield",
         "Plain, if every straggler vanished: break even")
    for tier in TIERS:
        a = [tier_charge(tier, 5, 1e5, r) for r in RETURNS]
        b = [tier_charge(tier, 5, 1e5, r, yield_=0.04) for r in RETURNS]
        p = [plain_charge(tier, 5, 1e5, 0), plain_charge(tier, 5, 1e5, 0.10, yield_=0.04),
             plain_charge(tier, 5, 1e5, 0, straggle=H.STRAGGLE)]
        row(tier, *(fmt(x) for x in a), *(fmt(x) for x in b), *(fmt(x) for x in p))


def table_minchan():
    print("\n## L. The smallest sensible channel per tier: break-even charge a year at most 2% / 5% "
          "of the channel (sat; $100k)\n")
    head("Tier", "f = 1: 2%", "5%", "f = 5: 2%", "5%", "f = 20: 2%", "5%")
    for tier in TIERS:
        cells = []
        for f in FEES:
            for s in (0.02, 0.05):
                m = tier_min_channel(tier, f, 1e5, s)
                cells.append(fmt(m) if m else "> 1 BTC")
        row(tier, *cells)


def table_q4():
    print("\n## Q. The owner's Q4 alone: a joining fee and per-payment fees, no monthly fee "
          "(f = 5, $100k)")
    print(f"Joining fee {Q3_JOIN_MAX:,} (the Everyday ceiling) over {TENURE_MONTHS} months, plus "
          "the member's sends at the ceiling. The yield is on the room, from routing and sales "
          "other than the members' own send fees (D-lspbiz-16).\n")
    head("Tier", "channel_sat", "Q4 collects a month", "Break even, no yield", "2% yield",
         "4% yield", "Q4 breaks even from a yield of", "Up to f, at 4% yield")
    for tier in TIERS:
        q4 = charged(tier, monthly=0, routing=True)
        for c in (100_000, 250_000):
            b = [tier_charge(tier, 5, 1e5, 0, c, yield_=y) for y in (0.0, 0.02, 0.04)]
            row(tier, fmt(c), fmt(q4), *(fmt(x) for x in b), f"{yield_needed(tier, q4, channel=c):.1%}",
                f"{max_fee_level(tier, q4, channel=c, yield_=0.04):g}")


def table_seat():
    print("\n## P. What an up-front seat price must cover: the costliest thing one seat can make the "
          "host pay, by factory size (sat)\n")
    head("Members", "f", "Straggler forced", "I-2 stall forced (one payment)",
         "Own exit (host's share)", "Seat cover (to 100)")
    for n in (16, 32, 64, 256):
        for f in (1, 5):
            fx = make(n, f)
            row(n, f, fmt(fx.straggler(f)), fmt(fx.stall(f)), fmt(fx.own_exit(f)),
                fmt(seat_cover(n, f)))


def table_defaults():
    print("\n## M. Proposed default charges, per member, against each tier's break even "
          "(f = 5, $100k, channel_sat 100,000)\n")
    head("Tier", "Joining fee (term 64)", "Monthly fee at renewal", "Charged a month, no routing",
         "with routing at 1 sat + 2,500 ppm", "Break even", "10% on capital", "20% on capital",
         "Breaks even up to f, no routing", "with routing", "No routing, 24-month stay")
    for tier, (join, monthly) in DEFAULTS.items():
        got, gotr = charged(tier), charged(tier, routing=True)
        c = [tier_charge(tier, 5, 1e5, r) for r in RETURNS]
        row(tier, fmt(join), fmt(monthly), fmt(got), fmt(gotr), *(fmt(x) for x in c),
            f"{max_fee_level(tier, got):g}", f"{max_fee_level(tier, gotr):g}",
            fmt(charged(tier, tenure=24)))


def table_channel_tier():
    print("\n## O. The mid tier's charge by channel size (f = 5, $100k): sat a month, and a year as "
          "a share of the channel\n")
    head("channel_sat", "Break even", "share a year", "10% on capital", "share a year",
         "10%, 4% yield", "share a year")
    for c in (50_000, 100_000, 250_000, 500_000, 1_000_000):
        v = [tier_charge("mid", 5, 1e5, 0, c), tier_charge("mid", 5, 1e5, 0.10, c),
             tier_charge("mid", 5, 1e5, 0.10, c, yield_=0.04)]
        row(fmt(c), *(x for y in v for x in (fmt(y), f"{YEAR * y / c:.1%}")))


def table_ark_note():
    print("\n## N. Where the factory's month goes at each size (f = 5, $100k, shared paths; "
          "sat a member)\n")
    head("Members", "Path vB", "Renewal", "Stragglers (all parts)", "Stalls", "Own exits",
         "Capital + LH-1 + watcher", "Total")
    for n in (4, 16, 64, 256):
        fx = make(n, 5)
        o = host_month(fx, 5, 1e5)
        row(n, fx.path_vb, f"{o['rotation']:,.1f}",
            f"{o['str_tree'] + o['str_last'] + o['str_inputs']:,.1f}", f"{o['stall']:,.1f}",
            f"{o['own']:,.1f}", f"{o['capital'] + o['lh1'] + o['watch']:,.1f}", f"{o['total']:,.1f}")


def main(argv):
    args = list(argv)
    while args:
        a = args.pop(0)
        if a == "--check":
            checks()
            print("checks passed")
            return 0
        elif a in ("--channel", "--straggle", "--ownexit") and args:
            v = args.pop(0)
            if a == "--channel":
                H.CHANNEL_SAT = int(v)
            elif a == "--straggle":
                H.STRAGGLE = float(v)
            else:
                H.OWNEXIT = float(v)
        else:
            print(__doc__, file=sys.stderr)
            return 2
    checks()
    for t in (table_decompose, table_event_parts, table_sensitivity, table_yield, table_plain,
              table_compare, table_prices, table_revenue, table_tiers, table_charges,
              table_charges_yield, table_minchan, table_seat, table_q4, table_defaults,
              table_ark_note, table_channel_tier):
        t()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
