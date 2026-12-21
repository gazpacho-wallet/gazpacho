#!/usr/bin/env python3
"""CLAIM-FUTURE.md: the arithmetic behind its tables. Reads and fetches nothing.

Sizes (vB), all carried from the studies the note cites:
  plain claim rung 152 (#310 5.1); hooked twin 165 with a 240-sat P2A (#347 4.5);
  helper child 153 (#348 1.1); backed rung 210 (#347 3.1); host commitment with its
  anchor child about 380 (#310 4.3); T1-4's tree path 1,063 vB-equivalent at the
  market rate (spec/exit.md 5.10: C_leave 10,626 sat at 10 sat/vB).
Run: python3 -I tools/claimsafe/future.py
"""
import math

V_PLAIN, V_TWIN, V_CHILD, V_BACKED = 152, 165, 153, 210
P2A, INCR = 240, 0.1            # anchor value; incremental relay fee, sat/vB
V_HOST, V_PATH = 380, 1063
CAP = 10_000                    # UNPROTECTED_MAX at its ceiling
HTLC_MIN = 2_220                # channel.md 1.2, ladder profile
FLOORS = (50_000, 78_000)       # CLAIM-FLOOR 5.2, D = 144: <= 30 days; 31 to 90 days
RATES = (10, 50, 100, 200)
PAYS = (HTLC_MIN, 5_000, CAP)


def top_rate(p):
    """The coinless claim's top rate (#310 5.1)."""
    return (p - 330) / V_PLAIN


def fund_outlay(p, r):
    """A helper's own outlay (child fee less the 240-sat anchor) so the twin's
    package confirms at market rate r; 0 while the plain top rung reaches r."""
    if r <= top_rate(p):
        return 0
    pkg = V_TWIN + V_CHILD
    child_fee = math.ceil(r * pkg - (p - 570))
    return child_fee - P2A + math.ceil(INCR * pkg)


def fund_threshold(p):
    """#348 1.3: the outlay before the package beats the plain top rung."""
    return (V_TWIN + V_CHILD) / V_PLAIN - 1  # times (p - 330)


def b2_allowance(p, floor):
    """Proposal B, allowance in the payment output: same top rate as a floor payment."""
    return max(0, floor - p)


def b1_allowance(p, floor):
    """Proposal B as briefed, a separate fee output spent as a second input."""
    return max(0, math.ceil(V_BACKED * top_rate(floor) - (p - 330)))


def main():
    print("1. Facts")
    print(f"  coinless top rate: " + ", ".join(f"{p}: {top_rate(p):.1f}" for p in PAYS))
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

    print("\n2. Proposal A: the fund's outlay per incident (sat)")
    print(f"  threshold: outlay > {fund_threshold(1):.3f} x (p - 330)")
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
    print("  miner-colluding griefer, per incident at stretch r_s after confirming at r_c:")
    print("    (the coalition pays its commitment and the claim's own fee p - 330; a miner"
          " with hash share alpha gets alpha of every fee back)")
    p = HTLC_MIN
    for rs, rc, alpha in ((200, 5, 0.05), (200, 5, 0.10), (100, 2, 0.10), (200, 200, 0.30)):
        fund = fund_outlay(p, rs)
        own = V_HOST * rc + (p - 330)
        net = alpha * (fund + own) - own
        print(f"    p={p} r_s={rs} r_c={rc} alpha={alpha:.0%}: fund {fund:,}, coalition net {net:,.0f}"
              f" (path not counted)")
    for rc in (2, 5):
        own = V_HOST * rc + (p - 330)
        print(f"    break-even alpha at r_s=200, r_c={rc}: {own / (fund_outlay(p, 200) + own):.1%}")

    print("\n3. Proposal B: the host's allowance per payment (sat)")
    for floor in FLOORS:
        print(f"  floor {floor:,}: "
              + ", ".join(f"p={p}: B2 {b2_allowance(p, floor):,} / B1 {b1_allowance(p, floor):,}"
                          for p in PAYS))
    print(f"  B1 extra: +43 vB on the commitment, +58 vB on the claim; "
          f"F1/F2 at p=5000, 50k floor: {b1_allowance(5000, 50_000) / b2_allowance(5000, 50_000):.2f}")
    print("  honest-close cost per 1,000 members, 300 below-floor payments each a year:")
    for drop in (60_000, 1_300_000):
        n = 300_000 / drop
        f = b2_allowance(HTLC_MIN, 50_000)
        print(f"    1 drop in {drop:,} payments: {n:.2f} closes x <= {f:,} = <= {n * f:,.0f} sat/yr")
    for g in (0.001, 0.01):
        f = b2_allowance(HTLC_MIN, 50_000)
        print(f"    griefing members {g:.1%}/yr: <= {1000 * g * f:,.0f} sat/yr")


if __name__ == "__main__":
    main()
