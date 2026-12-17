#!/usr/bin/env python3
"""Figures for docs/full-scope/13-receiving-room.md: receiving room, every way.

Prints every amount the document quotes, so a reader can re-run them. Standard
library only:

    python3 -I docs/full-scope/receiving_room_calc.py

Sizes and rules (all in vbytes, amounts in sat):
  - a tree step with one key-path input and k P2TR outputs plus a P2A is
    81 + 43k vB (spec/close.md 3; 02-liquidity-sales.md 4);
  - P(R) = ceil(R * 125 / 1000) + 240, the payout reserve on every channel
    output (spec/exit.md 5.9); S_min(R) = P(R) + 546 (spec/terms.md 4.2a);
  - R = 100 sat/kvB (0.1 sat/vB), the rate every pre-signed transaction carries;
  - the solo (K = 1) leaf is spare rule 1 with #215's kickoff payout, the "T"
    shape of the solo-leaf study: leaf kickoff, leaf transaction with channel,
    spare and anchor;
  - the shared (K > 1) leaf is 02-liquidity-sales.md 6.2's: K channel outputs,
    one stock, an anchor, under a leaf kickoff;
  - an on-chain JIT channel: funding from one host P2TR coin, outputs channel
    and change (10.5 + 57.5 + 2 * 43 = 154 vB); at renewal the member drains it
    over Lightning into its new factory channel and the drained channel is
    closed cooperatively in its own transaction, one input and one output to
    the host (10.5 + 57.5 + 43 = 111 vB): 265 vB per use. It is never an input
    of a shared transaction (13-receiving-room.md 3.4, D-liqplan-12);
  - one rotation (close-and-fund) transaction per factory per life:
    81 + 43 * (2 + departing outputs) vB (04-rotation-laddering.md 6);
  - a forced exit publishes the member's tree path, the commitment (224 vB [I])
    and one sweep (111 vB [I]).

Every behavioural number (who needs room, who is online, the price of capital,
churn, forced exits, a plain channel's life) is an assumption, marked [I] in
the document and printed here with its value.
"""
import math

ANCHOR = 240
R = 100                  # sat/kvB, the pre-signed rate
CHAN = 100_000           # channel_sat, the room every member gets at join
X = 100_000              # [I] the extra room a member asks for in mid-life
RATES = [0.1, 1, 10, 50]  # market rates, sat/vB
SPIKE = 200              # [I] a fee spike, sat/vB
JIT_OPEN_VB = 154
JIT_CLOSE_VB = 111       # drained channel, cooperative close to the host alone
JIT_VB = JIT_OPEN_VB + JIT_CLOSE_VB
SALE_STEP_VB = 81 + 43 * 2          # buyer's channel + change stock
SALE_STEP_HELPER_VB = 81 + 43 * 3   # + one helper channel for the partner
SPLICE_VB = 10.5 + 57.5 + 57.5 + 2 * 43   # channel + host coin in; channel + change out
SWAP_OUT_VB = 154 + 111  # provider's lock-up (1 in, 2 out) + member's key-path claim
COMMIT_VB = 224          # [I] a commitment with anchors
SWEEP_VB = 111           # [I] one key-path sweep
CAPITAL_RATE_YEAR = 0.05  # [I] the host's price of capital, an owner's money choice
CHURN = 0.05             # [I] members leaving at each renewal (a departing output each)
FORCED = 0.02            # [I] members forced out per month (absent from every window)
PLAIN_LIFE_MONTHS = 12   # [I] the life of a plain Lightning channel
BLOCK_VB = 1_000_000
BLOCKS_MONTH = 144 * 30


def bump(r_satvb, v):
    """The member's child fee to confirm a pre-signed v-vB step at r (SPARE-LIQUIDITY.md 3.3):
    0 when the 65-vB anchor-only child already reaches r, else a 111-vB keyed child."""
    pre = math.ceil(R * v / 1000)
    if pre + ANCHOR >= r_satvb * (v + 65):
        return 0
    return max(0, math.ceil(r_satvb * (v + 111)) - pre)


def vs(k):
    return 81 + 43 * k


def fee(k):
    return math.ceil(R * vs(k) / 1000)


def P():
    return math.ceil(R * 125 / 1000) + ANCHOR


def smin():
    return P() + 546


def children(levels, m, depth):
    """Split m leaf units into children; a level value of 3 means a binary split."""
    a = levels[depth] if depth < len(levels) else levels[-1]
    if a == 3:
        if m == 1:
            return None
        return [m // 2, m - m // 2]
    if m <= a:
        raise ValueError("shape invalid")
    out, r = [], m
    for j in range(a):
        if r == 0:
            break
        t = math.ceil(r / (a - j))
        out.append(t)
        r -= t
    return out


def funding(levels, units, leaf_req):
    """leaf_req: a function (one leaf kind) or a list of functions (one per leaf, in order)."""
    leaves = leaf_req if isinstance(leaf_req, list) else [leaf_req] * units
    assert len(leaves) == units
    pos = [0]

    def req(m, depth):
        ch = children(levels, m, depth)
        if ch is None:
            f = leaves[pos[0]]
            pos[0] += 1
            return f()
        return sum(req(x, depth + 1) for x in ch) + fee(len(ch)) + ANCHOR
    return req(units, 0)


def path_vb(levels, units, leaf_steps_vb):
    """vB of the deepest root-to-leaf path's interior steps, plus the leaf's own steps."""
    def walk(m, depth):
        ch = children(levels, m, depth)
        if ch is None:
            return leaf_steps_vb
        return vs(len(ch)) + max(walk(x, depth + 1) for x in ch)
    return walk(units, 0)


def solo_leaf(chan):
    c = chan + P()
    return lambda: c + smin() + fee(1) + fee(2) + 2 * ANCHOR


def shared_leaf(chan, k, stock):
    c = chan + P()
    # leaf transaction: k channels + stock + anchor; its kickoff: one output + anchor
    return lambda: k * c + stock + fee(k + 1) + ANCHOR + fee(1) + ANCHOR


SHAPES = {8: [4, 3], 23: [4, 3], 64: [4, 4, 3]}


def shape_for_units(n_members, k):
    """Leaf-unit shape: the members' shape with the leaf level folded in."""
    units = n_members // k + (1 if n_members % k else 0)
    if units <= 4:
        return [3], units
    if units <= 16:
        return [4, 3], units
    return [4, 4, 3], units


def binom_ge1(k, q):
    return 1 - (1 - q) ** k


def scenario(n, q, p, k=2, x=X):
    """Expected per-factory-life figures for one demand scenario.

    q: chance a member needs +x room before the next renewal [I]
    p: chance one given leaf partner is online when asked [I]
    k: members per shared leaf; the stock serves one sale of x
    """
    solo = funding(SHAPES[n], n, solo_leaf(CHAN))
    big = funding(SHAPES[n], n, solo_leaf(CHAN + x))
    # n not a multiple of k: the remainder sits in one solo (K = 1) leaf, which sells nothing
    lv, _ = shape_for_units(n, k)
    kinds = [shared_leaf(CHAN, k, x)] * (n // k) + ([solo_leaf(CHAN)] if n % k else [])
    shared = funding(lv, len(kinds), kinds)
    demand = q * n
    served = (n // k) * binom_ge1(k, q) * p ** (k - 1)
    jit_solo = demand
    jit_shared = demand - served
    return dict(solo=solo, big=big, shared=shared, demand=demand, served=served,
                jit_solo=jit_solo, jit_shared=jit_shared,
                cap_solo_jit=solo + jit_solo * x,
                cap_shared=shared + jit_shared * x)


def break_even(n, q, p, x=X, rate=CAPITAL_RATE_YEAR, jit_capital_share=1.0):
    """Market rate (sat/vB) above which the shared stage costs less than the solo stage
    in fees plus capital. jit_capital_share: the part of a life a JIT channel's capital
    is locked (1.0: the whole life, as section 5's tables; 0.5: from mid-life on)."""
    s = scenario(n, q, p, x=x)
    cap_solo = s['solo'] + s['jit_solo'] * x * jit_capital_share
    cap_shared = s['shared'] + s['jit_shared'] * x * jit_capital_share
    saved_vb = (s['jit_solo'] - s['jit_shared']) * JIT_VB
    return (cap_shared - cap_solo) * rate / 12 / saved_vb


def fmt(x):
    return f"{x:,.0f}"


def chain_space(n, forced=FORCED):
    """vB per member-month: the factory's own transactions (any stage), and plain channels.
    A forced exit is counted with its whole path, as if no sibling had published a node
    of it already (an over-count)."""
    rot = vs(2 + CHURN * n)
    solo_path = path_vb(SHAPES[n], n, vs(1) + vs(2))
    factory = (rot + forced * n * (solo_path + COMMIT_VB + SWEEP_VB)) / n
    plain = (JIT_OPEN_VB + 154) / PLAIN_LIFE_MONTHS + forced * (COMMIT_VB + SWEEP_VB)
    return rot, solo_path, factory, plain


def main():
    print(f"P(R) = {P()}  S_min = {smin()}  sale step {SALE_STEP_VB} vB ({SALE_STEP_HELPER_VB} with a helper)")
    print(f"JIT open {JIT_OPEN_VB} vB + drained close {JIT_CLOSE_VB} vB = {JIT_VB} vB;  "
          f"splice of an on-chain channel {SPLICE_VB} vB;  swap-out {SWAP_OUT_VB} vB")
    print()
    print("Section 3: on-chain fee per method at each market rate, and at a spike (sat)")
    for name, vb in [("JIT open + drained close", JIT_VB), ("JIT open + close with both outputs", JIT_OPEN_VB + 154),
                     ("swap-out", SWAP_OUT_VB), ("splice-in to an on-chain channel", SPLICE_VB)]:
        print(f"  {name:45s}" + "  ".join(f"{r:>4}: {fmt(math.ceil(vb * r)):>7}" for r in RATES + [SPIKE]))
    print(f"  {'sale step, bumped only if the buyer exits alone':45s}"
          + "  ".join(f"{r:>4}: {fmt(bump(r, SALE_STEP_VB)):>7}" for r in RATES + [SPIKE]))
    print()
    print("Section 3: host capital per factory (sat), K = 2 shared leaves with a stock of X per leaf")
    for n in (8, 23, 64):
        s = scenario(n, 0.25, 0.8)
        print(f"  n={n:2d}: solo {fmt(s['solo'])} ({fmt(s['solo'] / n)}/member)   all-big-at-join {fmt(s['big'])} "
              f"({fmt(s['big'] / n)}/member)   shared K=2 {fmt(s['shared'])} ({fmt(s['shared'] / n)}/member)")
    print()
    print(f"Section 5.2: per factory-month, X = {fmt(X)}, capital at {CAPITAL_RATE_YEAR:.0%}/year, q = 0.25 [I]")
    for n in (8, 23, 64):
        for label, kind, p in [("renewal only (wait)", "wait", None), ("all bigger at join", "big", None),
                               ("solo stage (renewal + JIT)", "jit", None),
                               ("shared K=2, p=0.5", "shared", 0.5), ("shared K=2, p=0.8", "shared", 0.8)]:
            s = scenario(n, 0.25, p if p is not None else 0.8)
            cap, jits = {"wait": (s['solo'], 0), "big": (s['big'], 0), "jit": (s['cap_solo_jit'], s['jit_solo']),
                         "shared": (s['cap_shared'], s['jit_shared'])}[kind]
            vb = jits * JIT_VB
            print(f"  n={n:2d} {label:27s} capital {fmt(cap):>11} ({fmt(cap / n):>7}/member)  JITs {jits:5.2f}  "
                  f"JIT {fmt(vb):>5} vB  fees " + ", ".join(f"{r}: {fmt(vb * r)}" for r in RATES + [SPIKE])
                  + f"  capital cost {fmt(cap * CAPITAL_RATE_YEAR / 12)}")
    print()
    print("Section 5.3: break-even market rate (sat/vB), n = 64 (the same to 0.1 at 8 and 23)")
    print("  grid, X = 100,000, 5%:")
    for q in (0.10, 0.25, 0.50):
        print(f"    q = {q:.2f}: " + ", ".join(f"p = {p}: {break_even(64, q, p):.1f}" for p in (0.5, 0.8)))
    print("  one driver at a time, from q = 0.25, p = 0.8, X = 100,000, 5%, JIT capital whole life:")
    rows = [("as modelled", {}),
            ("X = 25,000", dict(x=25_000)), ("X = 50,000", dict(x=50_000)), ("X = 200,000", dict(x=200_000)),
            ("capital 2%", dict(rate=0.02)), ("capital 10%", dict(rate=0.10)), ("capital 15%", dict(rate=0.15)),
            ("p = 0.5", dict(p=0.5)), ("p = 0.6", dict(p=0.6)), ("p = 0.9", dict(p=0.9)), ("p = 1.0", dict(p=1.0)),
            ("q = 0.10", dict(q=0.10)), ("q = 0.50", dict(q=0.50)),
            ("JIT capital half a life", dict(jit_capital_share=0.5))]
    for label, kw in rows:
        args = dict(q=0.25, p=0.8)
        args.update(kw)
        print(f"    {label:26s} {break_even(64, **args):6.1f}   (n=8: {break_even(8, **args):.1f})")
    lo = break_even(64, q=0.5, p=0.9, x=25_000, rate=0.02)
    hi = break_even(64, q=0.1, p=0.5, x=200_000, rate=0.15, jit_capital_share=0.5)
    print(f"  extremes: low (q 0.5, p 0.9, X 25k, 2%) {lo:.2f};  high (q 0.1, p 0.5, X 200k, 15%, half life) {hi:.1f}")
    print()
    print(f"Section 5.4: fee-spike exposure at {SPIKE} sat/vB, q = 0.25, per factory-month (sat)")
    for n in (8, 23, 64):
        s = scenario(n, 0.25, 0.8)
        print(f"  n={n:2d}: solo stage {fmt(s['jit_solo'] * JIT_VB * SPIKE)}   shared p=0.8 "
              f"{fmt(s['jit_shared'] * JIT_VB * SPIKE)}   per JIT {fmt(JIT_VB * SPIKE)}")
    print()
    print(f"Section 4: chain space per member-month (vB); churn {CHURN:.0%} at each renewal, "
          f"{FORCED:.0%} forced out a month, plain channels live {PLAIN_LIFE_MONTHS} months [I]")
    for n in (8, 23, 64):
        rot, spath, factory, plain = chain_space(n)
        s = scenario(n, 0.25, 0.8)
        shared_jit_share = s['jit_shared'] / n
        line = f"  n={n:2d}: rotation {rot:.0f} vB, forced-exit path {spath + COMMIT_VB + SWEEP_VB:.0f} vB; factory {factory:5.1f}"
        for share in (0, 0.05, 0.25, 1.0):
            line += f" | JIT {share:4.0%}: {factory + share * JIT_VB:6.1f}"
        line += f" | shared (q .25, p .8; JIT {shared_jit_share:.1%}): {factory + shared_jit_share * JIT_VB:5.1f}"
        print(line)
    _, _, _, plain = chain_space(64)
    line = f"  plain channels: base {plain:.1f}"
    for share in (0, 0.05, 0.25, 1.0):
        line += f" | top-ups {share:4.0%}: {plain + share * SPLICE_VB:6.1f}"
    print(line)
    print("  forced exits per month 0% / 0.5% / 2%:")
    for n in (8, 23, 64):
        print(f"    n={n:2d}: factory " + " / ".join(f"{chain_space(n, f)[2]:.1f}" for f in (0, 0.005, 0.02))
              + "   plain " + " / ".join(f"{chain_space(n, f)[3]:.1f}" for f in (0, 0.005, 0.02)))
    print()
    print("Section 4: share of all block space for 1,000,000 users (percent)")
    cap = BLOCK_VB * BLOCKS_MONTH
    for f in (0.005, 0.02):
        print(f"  forced exits {f:.1%} a month:")
        for n in (8, 23, 64):
            _, _, factory, _ = chain_space(n, f)
            print(f"    n={n:2d}: " + ", ".join(f"JIT {share:.0%}: {(factory + share * JIT_VB) * 1e6 / cap * 100:.2f}"
                                              for share in (0, 0.05, 0.25, 1.0)))
        plain = chain_space(64, f)[3]
        print("    plain: " + ", ".join(f"top-ups {share:.0%}: {(plain + share * SPLICE_VB) * 1e6 / cap * 100:.2f}"
                                        for share in (0, 0.05, 0.25, 1.0)))

if __name__ == "__main__":
    main()
