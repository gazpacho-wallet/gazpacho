#!/usr/bin/env python3
"""CLAIM-FUTURE.md: the arithmetic behind its tables. Reads and fetches nothing.

Sizes (vB), all carried from the studies the note cites:
  plain claim rung 152 (#310 5.1); hooked twin 165 with a 240-sat P2A (#347 4.5);
  helper child 153 (#348 1.1); host commitment with its anchor child about 380
  (#310 4.3); T1-4's tree path 1,063 vB-equivalent at the market rate
  (spec/exit.md 5.10: C_leave 10,626 sat at 10 sat/vB; linearised, so it
  overstates the path below 10 sat/vB, where exit.md 5.10 gives less).
Estimated here, for Proposal B (round 1), to be sized exactly at a spec pass:
  the 2-of-2 success leaf adds one 64-byte signature, 34 script bytes and one
  witness count byte: 99 weight units, about 25 vB; the host's refund output is
  a P2TR output, 43 vB; B1's second input spent through a 2-of-2 leaf is about
  108 vB (41 non-witness, 266 witness weight units).
Run: python3 -I tools/claimsafe/future.py
"""
import math

V_PLAIN, V_TWIN, V_CHILD = 152, 165, 153
P2A, INCR = 240, 0.1            # anchor value; incremental relay fee, sat/vB
V_HOST, V_PATH = 380, 1063
KEEP, HTLC_ANCHOR = 330, 330    # GZ_CH_CLAIM_KEEP; the payment output's extra 330
CAP = 10_000                    # UNPROTECTED_MAX at its ceiling
HTLC_MIN = 2_220                # channel.md 1.2, ladder profile
FLOORS = (50_000, 78_000)       # CLAIM-FLOOR 5.2, D = 144: <= 30 days; 31 to 90 days
RATES = (10, 50, 100, 200)
PAYS = (HTLC_MIN, 5_000, CAP)
START, STEP = 0.11, 1.5         # the claim ladder's schedule (#310 5.1)

V_2OF2 = 25                     # estimate (header)
V_REFUND = 43
V_B2_TOP = V_PLAIN + V_2OF2     # B2's top rung: the refund is used up, no refund output
V_B2_MID = V_B2_TOP + V_REFUND  # B2's rungs that still return part of F
V_B1_IN = 108                   # estimate (header)
V_B1_TOP = V_PLAIN + V_B1_IN


def top_rate(p):
    """The coinless claim's top rate (#310 5.1)."""
    return (p - KEEP) / V_PLAIN


def plain_fee(j, v=V_PLAIN):
    """Rung j's scheduled fee on v vB (chan_rungs.c fee_exact, without the step floor)."""
    return math.ceil(START * STEP ** j * v)


def n_rungs(top, v):
    """chan_rungs.c schedule(): the rung count, top included."""
    step, f, k = math.ceil(INCR * v), 0, 0
    while True:
        want = plain_fee(k, v)
        if k > 0 and want < f + step:
            want = f + step
        if want > top or top - want < step:
            break
        f, k = want, k + 1
    return k + 1


def fund_outlay(p, r):
    """A helper's own outlay (child fee less the 240-sat anchor) so the twin's
    package confirms at market rate r; 0 while the plain top rung reaches r."""
    if r <= top_rate(p):
        return 0
    pkg = V_TWIN + V_CHILD
    child_fee = math.ceil(r * pkg - (p - 570))
    return child_fee - P2A + math.ceil(INCR * pkg)


def fund_threshold():
    """#348 1.3: the outlay before the package beats the plain top rung."""
    return (V_TWIN + V_CHILD) / V_PLAIN - 1  # times (p - 330)


def b2_allowance(p, floor):
    """B2 (round 1): the top rung (V_B2_TOP) reaches a floor payment's plain top rate."""
    return max(0, math.ceil(V_B2_TOP * top_rate(floor)) - (p - KEEP))


def b1_allowance(p, floor):
    """B1 (round 1): a separate host-signed allowance input, top rung V_B1_TOP."""
    return max(0, math.ceil(V_B1_TOP * top_rate(floor)) - (p - KEEP))


def b2_split(p, F, r):
    """B2 rung at rate r: (fee, the member's part, the allowance's part, refund to the host).
    The member pays exactly what today's plain rung at r would charge it, capped at p - 330;
    the allowance pays the rest; whatever is left returns to the host (dropped below 330)."""
    member = min(math.ceil(r * V_PLAIN), p - KEEP)
    fee = math.ceil(r * V_B2_MID)
    part = fee - member
    refund = F - part
    if refund < 330:                       # no refund output: the top-rung shape
        fee = min(p - KEEP + F, max(math.ceil(r * V_B2_TOP), member + F))
        return fee, member, fee - member, 0
    return fee, member, part, refund


def main():
    print("1. Facts")
    print("  coinless top rate: " + ", ".join(f"{p}: {top_rate(p):.1f}" for p in PAYS))
    print(f"  the member keeps at the top rung: (p + {HTLC_ANCHOR}) - (p - {KEEP}) = {HTLC_ANCHOR + KEEP}")
    for p in PAYS:
        r0 = top_rate(p)
        own = V_HOST * r0
        print(f"  p={p}: host commitment at the top rate {own:,.0f} "
              f"(+path {V_PATH * r0:,.0f}); ratio to p {own / p:.2f}")
    print(f"  steal-only at its top rate: gain <= p - 2.5(p-330) < 0 for p > {330 * 2.5 / 1.5:.0f}")
    for rc in (1, 2, 5, 10, 20):
        print(f"  confirmed at {rc} sat/vB before the stretch: host cost {V_HOST * rc:,}"
              f" (+path {V_PATH * rc:,}); a {CAP}-sat take nets {CAP - V_HOST * rc:,}"
              f" ({CAP - (V_HOST + V_PATH) * rc:,} with the path)")
    print(f"  the commitment alone exceeds the cap from {CAP / V_HOST:.1f} sat/vB;"
          f" with the path from {CAP / (V_HOST + V_PATH):.1f}")
    print("  the onset window: block at which the plain ladder's rung first reaches r:")
    for r in (1.25, 5, 6.3):
        j = next(j for j in range(80) if START * STEP ** j >= r - 1e-9)
        print(f"    {r} sat/vB: rung {j}, nSequence {1 + 2 * j}")

    print("\n2. Proposal A: the fund's outlay per incident (sat)")
    print(f"  threshold: outlay > {fund_threshold():.3f} x (p - 330)")
    print("  p \\ r " + " ".join(f"{r:>8}" for r in RATES))
    for p in PAYS:
        print(f"  {p:>6} " + " ".join(f"{fund_outlay(p, r):>8,}" for r in RATES))
    for floor in FLOORS:
        r_eq = top_rate(floor)
        print(f"  cap to match the {floor:,} floor (r = {r_eq:.1f}): "
              + ", ".join(f"{p}: {fund_outlay(p, r_eq):,}" for p in PAYS))
    print("  host's own cost if it confirms inside the stretch at r: "
          + ", ".join(f"{r}: {V_HOST * r:,} (+{V_PATH * r:,})" for r in RATES))
    print("  yearly per 1,000 members (incidents/yr x cost):")
    for f in (0.001, 0.01, 0.05):
        n = 1000 * f
        for label, c in (("r=100,p=5000", fund_outlay(5_000, 100)),
                         ("r=200,p=2220", fund_outlay(HTLC_MIN, 200)),
                         ("floor cap", fund_outlay(HTLC_MIN, top_rate(50_000)))):
            print(f"    rate {f:.1%}: {label}: {n * c:,.0f} sat/yr ({n * c / 1000:,.0f} per member)")
    print("  colluders (host and member, or one person), per incident at stretch r_s after"
          " confirming at r_c:")
    print("    (they pay the commitment, the claim's own fee p - 330 and, unless already on chain,"
          " the path; a miner with hash share alpha gets alpha of every fee back)")
    p = HTLC_MIN
    fund = fund_outlay(p, 200)
    for rc in (2, 5):
        own = V_HOST * rc + (p - KEEP)
        path = V_PATH * rc
        print(f"    r_s=200 r_c={rc}: fund burns {fund:,}; colluders pay {own:,} ({own + path:,} with"
              f" the path): ratio {fund / own:.1f} ({fund / (own + path):.1f}); commitment alone"
              f" {fund / (V_HOST * rc):.1f}")
        print(f"      break-even alpha {own / (fund + own):.1%} (path not counted),"
              f" {(own + path) / (fund + own + path):.1%} (with the path)")
    for rs, rc, alpha in ((200, 5, 0.10), (200, 5, 0.15), (200, 200, 0.30)):
        fund = fund_outlay(p, rs)
        own = V_HOST * rc + (p - KEEP)
        for label, cost in (("path not counted", own), ("with the path", own + V_PATH * rc)):
            net = alpha * (fund + cost) - cost
            print(f"    p={p} r_s={rs} r_c={rc} alpha={alpha:.0%}: fund {fund:,}, net {net:,.0f} ({label})")

    print("\n3. Proposal B (round 1): the host's allowance per payment (sat)")
    print(f"  sizes: B2 top rung {V_B2_TOP} vB, B2 rung with refund {V_B2_MID} vB, B1 top rung {V_B1_TOP} vB")
    for floor in FLOORS:
        print(f"  floor {floor:,}: "
              + ", ".join(f"p={p}: B2 {b2_allowance(p, floor):,} / B1 {b1_allowance(p, floor):,}"
                          f" ({b1_allowance(p, floor) / b2_allowance(p, floor):.2f}x)"
                          for p in PAYS))
        print("    rungs: " + ", ".join(
            f"p={p}: B2 {n_rungs(p - KEEP + b2_allowance(p, floor), V_B2_TOP)} (today"
            f" {n_rungs(p - KEEP, V_PLAIN)})" for p in PAYS)
            + f"; host signatures per covered payment and update: up to"
              f" {n_rungs(HTLC_MIN - KEEP + b2_allowance(HTLC_MIN, floor), V_B2_TOP) * 64:,} bytes")
    p, floor = HTLC_MIN, 50_000
    F = b2_allowance(p, floor)
    print(f"  B2 rung split at p={p}, floor {floor:,} (F = {F:,}): rate: fee / member / allowance / refund")
    for r in (1, 5, 10, 12.4, 50, 100, 200, top_rate(floor)):
        fee, mem, part, ref = b2_split(p, F, r)
        today = p + HTLC_ANCHOR - min(math.ceil(r * V_PLAIN), p - KEEP)   # today's plain rung at r
        got = p + HTLC_ANCHOR + F - fee - ref                               # what B2's rung leaves it
        assert got == today
        print(f"    {r:6.1f}: {fee:,} / {mem:,} / {part:,} / {ref:,}; the member receives"
              f" {got:,} (today's plain rung at that rate: {today:,})")
    print("  forcing the close, per seat, against settling off chain (the member then has p):")
    print(f"    member alone, best rung: +{HTLC_ANCHOR - plain_fee(0):,} (rung 0; today the same; B adds 0)")
    print(f"    member burning the top rung: receives {HTLC_ANCHOR + KEEP}, so {HTLC_ANCHOR + KEEP - p:,};"
          f" it burns F = {F:,} of the host's and p - 330 = {p - KEEP:,} of its own")
    top = p - KEEP + F
    print(f"    with a miner of share alpha (public): alpha x {top:,} + {HTLC_ANCHOR + KEEP} - {p:,};"
          f" break-even alpha {(p - HTLC_ANCHOR - KEEP) / top:.1%}")
    print(f"    with a colluding pool mining it privately (all of the fee back): +{top + HTLC_ANCHOR + KEEP - p:,}")
    for a in (0.02, 0.05, 0.10):
        print(f"      a pool of {a:.0%} finds a block in the {72} blocks from D/2 to D:"
              f" {1 - (1 - a) ** 72:.1%}")
    print("    host: never more than without B (the refund returns at most F; the timeout as today)")
    print("  host's cost per close with a covered payment pending:")
    for r in (1, 5, 10):
        fee, mem, part, ref = b2_split(p, F, r)
        print(f"    calm close, claim at {r} sat/vB: the allowance pays {part:,}; {ref:,} returns")
    print("  per 1,000 members a year (A: 300 below-floor payments each):")
    for drop in (60_000, 1_300_000):
        n = 300_000 / drop
        print(f"    honest crash-closes, 1 drop in {drop:,} payments: {n:.2f} closes;"
              f" at most {n * F:,.0f} sat/yr (all of F), {n * b2_split(p, F, 5)[2]:,.0f} at 5 sat/vB")
    for g in (0.001, 0.01):
        print(f"    griefing members {g:.1%}/yr (no miner; each pays {p - HTLC_ANCHOR - KEEP:,} of its own):"
              f" at most {1000 * g * F:,.0f} sat/yr")
    print(f"    a member that mines or colludes with a pool: up to {top + HTLC_ANCHOR + KEEP - p:,} per seat"
          " per factory (not priced: no data)")


if __name__ == "__main__":
    main()
