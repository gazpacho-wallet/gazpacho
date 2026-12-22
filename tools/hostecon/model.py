#!/usr/bin/env python3
"""Host (LSP) economics per member: what a host commits, what it gets back,
what it spends, and what it must charge to break even.

Model for docs/design-2026-12/HOST-ECONOMICS.md. Read only: no network, no
data files, no product code. Every amount comes from a formula in the specs,
cited at its definition; every assumption is a named constant below, marked
[A], and can be changed on the command line.

usage:
  python3 -I tools/hostecon/model.py              all tables (the document's)
  python3 -I tools/hostecon/model.py --check      self-checks only
  python3 -I tools/hostecon/model.py --one N F BTC
                                                  one factory of N members at a
                                                  market of F sat/vB, BTC in USD
  options: --channel SAT  --R SAT_PER_VB (fixed R instead of the rule)
           --straggle P   --ownexit P   (monthly rates, 0..1)

Terms used (all per member unless marked "per factory"):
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

LIFE_DAYS = 33             # 30 active + 3 dying days [S 1242/1:868-870], as #363
MONTH_DAYS = 30
CHANNEL_SAT = 100_000      # T1's channel_sat (terms.md 11, T1)

# [C] LH1-STUDY.md (#360) 3.1: the commitment deadline 151 blocks earlier; if E's placement
# absorbs it, at most 151 / (33 x 144) more capital-time
LH1_SHIFT_BLOCKS = 151

# [C] #363 4.1 option D: a fee-paying tower pays 451 sat a payout on average (2024-2026)
TOWER_PER_PAYOUT = 451
# [C] CLAIM-FUTURE.md (#356) 3.3: B2 allowance F per covered pending payment
B2_F = 55_950

# [A] assumptions, not measured anywhere (D-rrec-7: exit rates unknown)
STRAGGLE = 0.02            # members per month the host must force out (did not renew or close)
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
    def __init__(self, n, R, channel=CHANNEL_SAT):
        self.n, self.R, self.channel = n, R, channel
        self.tree = shape(t1_shape(n), list(range(n)))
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

    def straggler(self, f, b=0):
        """What one straggler costs the host. In the solo tree its channel is an output of a last
        tree transaction it shares with siblings, and every output above needs its signature, so
        carrying any sibling at renewal publishes its whole path anyway (LADDERING-DESIGN 7.2
        item 3, 7.3). The host then chooses between its commitment and sweep, and leaving the
        channel output to pay out at E, which pays the member its capacity: the host loses its
        side (channel - b) and P(R). b = 0 is the worst case. Only a whole factory left to E
        (no member carried) avoids the path: failure_at_E."""
        return self.path_cost(f) + min(self.commit_and_sweep(f), self.channel - b + P(self.R))

    def own_exit(self):
        """A member leaves alone: it publishes its path and its commitment, on the host's
        prepaid fees and anchors (exit.md 5.9 (c); #363 2's 334 vB at T1-4). The member pays
        any bump above R itself."""
        R = self.R
        txs = [node_vb(k) for k in self.path_ks] + [COMMIT_VB]
        return sum(fee(R, v) for v in txs) + ANCHOR_TREE * len(self.path_ks) + ANCHOR_MEMBER_CM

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


def monthly_breakeven(fx, f, rate, straggle=STRAGGLE, ownexit=OWNEXIT, room=True):
    """Sat per member per 30 days. Capital is locked continuously (a ladder renews into the
    next factory in the same transaction, LADDERING-DESIGN 5.3), so its cost is rate x locked
    / 12, uplifted by LH-1's longer life. Rotation once per 30 days. Forced and own exits at
    the monthly rates. The receiving room's capital can be left out (room=False) to show the
    factory's own overhead."""
    locked = fx.lock_total() if room else fx.lock_overhead()
    lh1 = 1 + LH1_SHIFT_BLOCKS / (LIFE_DAYS * 144)
    cap = capital_cost(locked, rate, MONTH_DAYS) * lh1
    return (cap + fx.rotation(f) + straggle * fx.straggler(f) + ownexit * fx.own_exit())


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
    return True


# ---------------------------------------------------------------- output
def fmt(x):
    return f"{x:,.0f}"


def table_commit(channel, Rfix=None):
    print("\n## A. What the host commits per member (sat), by factory size and prepaid rate R")
    print("Locked = returned when the factory ends cooperatively. R from #363's rule unless fixed.\n")
    print("| Members | R | Tree tx | Path vB | Receiving room | P(R) | Tree fees+anchors | "
          "Locked total | Overhead | Overhead % | Room trimmed by commitment floor |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for R in ((Rfix,) if Rfix else (2, 5)):
            fx = Factory(n, R, channel)
            print(f"| {n} | {R:g} | {fx.n_tx} | {fx.path_vb} | {fmt(fx.lock_room())} | "
                  f"{fmt(fx.lock_P())} | {fmt(fx.lock_tree())} | {fmt(fx.lock_total())} | "
                  f"{fmt(fx.lock_overhead())} | {100 * fx.lock_overhead() / fx.lock_total():.2f}% | "
                  f"{fmt(fx.commit_floor())} |")


def table_events(channel, Rfix=None):
    print("\n## B. What the host spends per event (sat per member), at market f")
    print("R = #363's rule at that market unless fixed. Forced exit: the member's whole path, "
          "worst case.\n")
    print("| Members | f | R | Rotation share (per life) | Own exit (host's prepaid) | "
          "Forced exit | Straggler (path + the cheaper of force and E) | Whole factory left to E (b = 0) |")
    print("|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            R = Rfix or R_rule(f)
            fx = Factory(n, R, channel)
            print(f"| {n} | {f} | {R:g} | {fmt(fx.rotation(f))} | {fmt(fx.own_exit())} | "
                  f"{fmt(fx.forced_exit(f))} | {fmt(fx.straggler(f))} | {fmt(fx.failure_at_E())} |")


def table_capital(channel, Rfix=None):
    print("\n## C. Cost of capital per member, one factory life (33 days) and per month")
    print("Sat; USD at the three prices in brackets for the 30-day figure at 5% / 10%.\n")
    print("| Members | R | Locked | 33 d at 5% | 33 d at 10% | 30 d at 5% | 30 d at 10% | "
          "30 d at 5%, USD 50k/100k/200k | of it, overhead only at 5% (sat) |")
    print("|---|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for R in ((Rfix,) if Rfix else (2, 5)):
            fx = Factory(n, R, channel)
            L = fx.lock_total()
            m5 = capital_cost(L, 0.05, 30)
            m10 = capital_cost(L, 0.10, 30)
            us = " / ".join(f"${usd(m5, p):.2f}" for p in PRICES)
            print(f"| {n} | {R:g} | {fmt(L)} | {fmt(capital_cost(L, 0.05, 33))} | "
                  f"{fmt(capital_cost(L, 0.10, 33))} | {fmt(m5)} | {fmt(m10)} | {us} | "
                  f"{capital_cost(fx.lock_overhead(), 0.05, 30):,.1f} |")


def table_breakeven(channel, Rfix=None, straggle=STRAGGLE, ownexit=OWNEXIT):
    print(f"\n## D. Break-even charge per member per month (sat, then USD at 50k / 100k / 200k)")
    print(f"Assumptions [A]: forced exits {straggle:.0%} and own exits {ownexit:.0%} of members a "
          f"month, departures {DEPART:.0%}, LH-1's longer life included, no routing income, "
          f"no tower or B2 cost (sections 2.6, 2.7).\n")
    print("| Members | f | R | at 5% | at 10% | at 5%, USD | at 10%, USD | "
          "overhead only (room's capital left out) at 5% |")
    print("|---|---|---|---|---|---|---|---|")
    for n in MEMBERS:
        for f in FEES:
            R = Rfix or R_rule(f)
            fx = Factory(n, R, channel)
            b5 = monthly_breakeven(fx, f, 0.05, straggle, ownexit)
            b10 = monthly_breakeven(fx, f, 0.10, straggle, ownexit)
            o5 = monthly_breakeven(fx, f, 0.05, straggle, ownexit, room=False)
            u5 = " / ".join(f"${usd(b5, p):.2f}" for p in PRICES)
            u10 = " / ".join(f"${usd(b10, p):.2f}" for p in PRICES)
            print(f"| {n} | {f} | {R:g} | {fmt(b5)} | {fmt(b10)} | {u5} | {u10} | {fmt(o5)} |")


def table_sensitivity(channel):
    print("\n## E. Sensitivity: break-even at 16 members, 5% a year (sat per member per month)\n")
    print("| Forced exits a month | f = 1 | f = 5 | f = 20 | f = 100 |")
    print("|---|---|---|---|---|")
    for s in (0.0, 0.02, 0.05, 0.10, 0.25):
        row = [fmt(monthly_breakeven(Factory(16, R_rule(f), channel), f, 0.05, s, OWNEXIT))
               for f in FEES]
        print(f"| {s:.0%} | " + " | ".join(row) + " |")
    print("\n| channel_sat | f = 5, 2% forced | f = 100, 2% forced |")
    print("|---|---|---|")
    for ch in (20_000, 50_000, 100_000, 500_000, 1_000_000):
        a = monthly_breakeven(Factory(16, 5, ch), 5, 0.05)
        b = monthly_breakeven(Factory(16, 5, ch), 100, 0.05)
        print(f"| {fmt(ch)} | {fmt(a)} | {fmt(b)} |")


def table_options():
    print("\n## F. Optional and outside terms (per member)\n")
    print("| Term | Locked | Spent | Who pays |")
    print("|---|---|---|---|")
    print(f"| Tower cover at E (#363 option D) | 0 | {TOWER_PER_PAYOUT} sat per payout at E, "
          f"average 2024-2026 | the member's subscription or the provider's pool, not the host |")
    print(f"| B2 allowance (#356, not adopted) | {fmt(B2_F)} per covered pending payment, "
          f"seconds, from the host's side | up to F + 330 = {fmt(B2_F + 330)} per seat and factory "
          f"to a member that mines | the host |")
    for f in FEES:
        fx = Factory(16, R_rule(f))
        print(f"| On-chain fee float to force 2% of members at f = {f} (16 members) | "
              f"{fmt(0.02 * fx.forced_exit(f))} per member, outside channels | "
              f"as forced exits | the host |")


def one(n, f, price, channel, Rfix, straggle, ownexit):
    R = Rfix or R_rule(f)
    fx = Factory(n, R, channel)
    print(f"{n} members, market {f} sat/vB, R {R:g}, BTC ${price:,}, channel_sat {channel:,}")
    print(f"  funding per factory      {fmt(fx.funding)} sat (${usd(fx.funding, price):,.2f}), "
          f"{fx.n_tx} tree transactions, deepest path {fx.path_vb} vB")
    rows = [("receiving room (locked)", fx.lock_room()), ("P(R) (locked)", fx.lock_P()),
            ("tree fees + anchors (locked)", fx.lock_tree()),
            ("LOCKED per member", fx.lock_total()), ("  of it overhead", fx.lock_overhead()),
            ("room trimmed by commitment floor", fx.commit_floor()),
            ("rotation share per life (spent)", fx.rotation(f)),
            ("own exit (spent, per event)", fx.own_exit()),
            ("forced exit (spent, per event)", fx.forced_exit(f)),
            ("straggler (path + cheaper of force/E)", fx.straggler(f)),
            ("capital 33 d at 5%", capital_cost(fx.lock_total(), 0.05, 33)),
            ("capital 33 d at 10%", capital_cost(fx.lock_total(), 0.10, 33)),
            ("break-even / month at 5%", monthly_breakeven(fx, f, 0.05, straggle, ownexit)),
            ("break-even / month at 10%", monthly_breakeven(fx, f, 0.10, straggle, ownexit))]
    for k, v in rows:
        print(f"  {k:34s} {fmt(v):>10s} sat  ${usd(v, price):,.2f}")


def main(argv):
    checks()
    channel, Rfix, straggle, ownexit = CHANNEL_SAT, None, STRAGGLE, OWNEXIT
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
    straggle = straggle if s is None else s
    o = take("--ownexit", float)
    ownexit = ownexit if o is None else o
    if args[:1] == ["--check"]:
        print("checks passed")
        return 0
    if args[:1] == ["--one"]:
        one(int(args[1]), float(args[2]), int(args[3]), channel, Rfix, straggle, ownexit)
        return 0
    if args:
        print(__doc__)
        return 2
    print("# Host economics model output (tools/hostecon/model.py)")
    table_commit(channel, Rfix)
    table_events(channel, Rfix)
    table_capital(channel, Rfix)
    table_breakeven(channel, Rfix, straggle, ownexit)
    table_sensitivity(channel)
    table_options()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
