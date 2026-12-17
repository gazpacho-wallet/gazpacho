#!/usr/bin/env python3
"""Figures for docs/full-scope/13-receiving-room.md: receiving room, every way.

Prints every amount the document quotes in its sections 3 to 6, so a reader can
re-run them. Standard library only:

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
    and change (10.5 + 57.5 + 2 * 43 = 154 vB); folded later as one more
    key-path input of the rotation transaction (57.5 vB, rounded up to 58);
  - one rotation (close-and-fund) transaction per factory per life, 210 vB
    (04-rotation-laddering.md 6), the same for every option and so left out of
    the differences.

Every behavioural number (who needs room, who is online, the price of capital)
is an assumption, marked [I] in the document and printed here with its value.
"""
import math

ANCHOR = 240
R = 100                  # sat/kvB, the pre-signed rate
CHAN = 100_000           # channel_sat, the room every member gets at join
X = 100_000              # the extra room a member asks for in mid-life
RATES = [0.1, 1, 10, 50]  # market rates, sat/vB
JIT_OPEN_VB = 154
JIT_FOLD_VB = 58
JIT_VB = JIT_OPEN_VB + JIT_FOLD_VB
SALE_STEP_VB = 81 + 43 * 2          # buyer's channel + change stock
SALE_STEP_HELPER_VB = 81 + 43 * 3   # + one helper channel for the partner
SPLICE_VB = 10.5 + 57.5 + 57.5 + 2 * 43   # channel + host coin in; channel + change out
SWAP_OUT_VB = 154 + 111  # provider's lock-up (1 in, 2 out) + member's key-path claim
ROTATION_VB = 210        # one close-and-fund transaction per factory life (04 section 6)
CAPITAL_RATE_YEAR = 0.05  # [I] the host's price of capital, an owner's money choice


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


def scenario(n, q, p, k=2, stock=X):
    """Expected per-factory-life figures for one demand scenario.

    q: chance a member needs +X room before the next renewal [I]
    p: chance one given leaf partner is online when asked [I]
    k: members per shared leaf; the stock serves one sale of X
    """
    solo = funding(SHAPES[n], n, solo_leaf(CHAN))
    big = funding(SHAPES[n], n, solo_leaf(CHAN + X))
    # n not a multiple of k: the remainder sits in one solo (K = 1) leaf, which sells nothing
    lv, units = shape_for_units(n, k)
    kinds = [shared_leaf(CHAN, k, stock)] * (n // k) + ([solo_leaf(CHAN)] if n % k else [])
    shared = funding(lv, len(kinds), kinds)
    demand = q * n
    leaves = n // k
    served = leaves * binom_ge1(k, q) * p ** (k - 1)
    jit_solo = demand
    jit_shared = demand - served
    return dict(solo=solo, big=big, shared=shared, demand=demand, served=served,
                jit_solo=jit_solo, jit_shared=jit_shared,
                cap_solo_jit=solo + jit_solo * X,
                cap_shared=shared + jit_shared * X)


def fmt(x):
    return f"{x:,.0f}"


def main():
    print(f"P(R) = {P()}  S_min = {smin()}  sale step {SALE_STEP_VB} vB ({SALE_STEP_HELPER_VB} with a helper)")
    print(f"JIT open {JIT_OPEN_VB} vB + fold {JIT_FOLD_VB} vB = {JIT_VB} vB;  "
          f"splice of an on-chain channel {SPLICE_VB} vB;  swap-out {SWAP_OUT_VB} vB")
    print()
    print("Section 3: on-chain fee per method at each market rate (sat)")
    for name, vb in [("JIT open + fold", JIT_VB), ("JIT open + cooperative close", JIT_OPEN_VB + 154),
                     ("swap-out", SWAP_OUT_VB), ("splice-in to an on-chain channel", SPLICE_VB),
                     ]:
        print(f"  {name:45s}" + "  ".join(f"{r:>4}: {fmt(math.ceil(vb * r)):>7}" for r in RATES))
    print(f"  {'sale step, bumped only if the buyer exits alone':45s}"
          + "  ".join(f"{r:>4}: {fmt(bump(r, SALE_STEP_VB)):>7}" for r in RATES))
    print()
    print("Section 6: host capital per factory (sat), K = 2 shared leaves with a stock of X per leaf")
    for n in (8, 23, 64):
        s = scenario(n, 0.25, 0.8)
        solo = funding(SHAPES[n], n, solo_leaf(CHAN))
        big = funding(SHAPES[n], n, solo_leaf(CHAN + X))
        print(f"  n={n:2d}: solo {fmt(solo)} ({fmt(solo / n)}/member)   all-big-at-join {fmt(big)} "
              f"({fmt(big / n)}/member)   shared K=2 {fmt(s['shared'])} ({fmt(s['shared'] / n)}/member)")
    print()
    month = CAPITAL_RATE_YEAR / 12
    print(f"Section 6: expected per factory-month; capital priced at {CAPITAL_RATE_YEAR:.0%}/year [I]")
    for q in (0.10, 0.25, 0.50):
        for p in (0.5, 0.8):
            print(f"  q = {q:.2f} (members needing +{fmt(X)} before renewal), p = {p} (partner online)")
            for n in (8, 23, 64):
                s = scenario(n, q, p)
                cap_diff = s['cap_shared'] - s['cap_solo_jit']
                cap_cost = cap_diff * month
                saved_vb = (s['jit_solo'] - s['jit_shared']) * JIT_VB
                row = (f"    n={n:2d}: JITs solo {s['jit_solo']:.1f} shared {s['jit_shared']:.1f}; "
                       f"capital solo+JIT {fmt(s['cap_solo_jit'])} shared {fmt(s['cap_shared'])} "
                       f"(diff {fmt(cap_diff)}, {fmt(cap_cost)} sat/month);  fees saved by sharing: ")
                row += ", ".join(f"{r}: {fmt(saved_vb * r)}" for r in RATES)
                be = cap_cost / saved_vb if saved_vb else float('inf')
                row += f";  break-even {be:.1f} sat/vB"
                print(row)
    print()
    print("Section 6: solo fees per factory-month for the JITs alone (q = 0.25), sat")
    for n in (8, 23, 64):
        d = 0.25 * n
        print(f"  n={n:2d}: {d:.2f} JITs: " + ", ".join(f"{r}: {fmt(d * JIT_VB * r)}" for r in RATES)
              + f"  per member: " + ", ".join(f"{r}: {fmt(0.25 * JIT_VB * r)}" for r in RATES))

    print()
    print("Section 6.3: the answer table, q = 0.25, per factory-month (one 30-day life); base rotation "
          f"{ROTATION_VB} vB included")
    for n in (8, 23, 64):
        for label, kind, p in [("renewal only (wait)", "wait", None), ("all bigger at join", "big", None),
                               ("solo + renewal + JIT", "jit", None),
                               ("shared K=2, p=0.5", "shared", 0.5), ("shared K=2, p=0.8", "shared", 0.8)]:
            s = scenario(n, 0.25, p if p is not None else 0.8)
            if kind == "wait":
                cap, jits = s['solo'], 0
            elif kind == "big":
                cap, jits = s['big'], 0
            elif kind == "jit":
                cap, jits = s['cap_solo_jit'], s['jit_solo']
            else:
                cap, jits = s['cap_shared'], s['jit_shared']
            vb = ROTATION_VB + jits * JIT_VB
            print(f"  n={n:2d} {label:22s} capital {fmt(cap):>11} ({fmt(cap / n):>7}/member)  JITs {jits:5.2f}  "
                  f"{fmt(vb):>5} vB  fees " + ", ".join(f"{r}: {fmt(vb * r)}" for r in RATES)
                  + f"  capital cost {fmt(cap * CAPITAL_RATE_YEAR / 12)}")


if __name__ == "__main__":
    main()
