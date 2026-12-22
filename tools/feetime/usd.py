#!/usr/bin/env python3
"""Section 1 of docs/design-2026-12/FEE-TIMING.md: the reserves in dollars.

Arithmetic only; no fee data. Every size and amount is quoted from the note it
comes from (cited in the table and in FEE-TIMING.md 1). Prints markdown.

usage: python3 -I usd.py
"""
import math

PRICES = (50_000, 100_000, 200_000)  # USD per BTC
RS = (2, 5, 10, 20)                  # sat/vB


def usd(sat, price):
    v = sat * price / 1e8
    return f'${v:,.2f}' if v < 100 else f'${v:,.0f}'


def p_of_r(r):
    """P(R) = ceil(R x 125) + 240 (terms.md 4.4; DESIGN-2-BUILD.md 1.4, R in sat/vB)."""
    return math.ceil(125 * r) + 240


def rows():
    out = []
    for r in RS:
        out.append((f'P(R), channel payout reserve, R = {r}', p_of_r(r),
                    'host funds it; locked in each channel output for the factory life', 'spent at the payout (fee + 240-sat anchor)'))
    for r in RS:
        out.append((f'Tree path prepaid, T1-4 (625 vB), R = {r}: whole path', 625 * r,
                    'host (from the funding)', 'spent only if that path goes on chain'))
        out.append((f'  per member when the whole T1-4 tree pays out (501/4 + 124 vB), R = {r}', round((501 / 4 + 124) * r),
                    'host', 'spent at E'))
        out.append((f'Solo tree path prepaid (334 vB), R = {r}', 334 * r,
                    'host', 'spent only if the path goes on chain'))
    out.append(('Tower top-up per payout, average 2024-2026 (R-RECONCILE option D)', 451,
                'the non-host tower pool (member subscription)', 'spent only when the payout needs a child'))
    out.append(('  same, since 2017 average', 3693, 'tower pool', 'spent'))
    out.append(('  same, in a spike, 2024-2026 (since 2017: 5,213)', 2683, 'tower pool', 'spent'))
    for p in (50_000, 67_000, 78_000, 141_994):
        out.append((f'Member claim at the floor p_min = {p:,} (rung rate 2L = {(p - 330) / 152:.0f} sat/vB, L = {(p - 330) / 304:.0f})',
                    p, 'member, out of the payment itself', 'spent only on an on-chain claim'))
    out.append(('Optional host allowance F at the 50,000 floor (CLAIM-FUTURE B2)', 55_950,
                'host, inside the payment output while a small payment is pending', 'only the claim fee above the plain rung; rest returns'))
    out.append(('  F at the 78,000 floor', 89_000, 'host', 'as above'))
    return out


def main():
    print('| Item | sat | ' + ' | '.join(f'BTC ${p // 1000}k' for p in PRICES) + ' | Who holds it | Locked or spent |')
    print('|---|---|' + '---|' * len(PRICES) + '---|---|')
    for name, sat, who, ls in rows():
        print(f'| {name} | {sat:,} | ' + ' | '.join(usd(sat, p) for p in PRICES) + f' | {who} | {ls} |')
    print()
    print('One transaction at a market rate (sat, and USD at $100k):')
    sizes = {'channel payout 124 vB': 124, 'payout + member child 235 vB': 235,
             'claim rung 152 vB': 152, 'T1-4 path 625 vB': 625, 'solo path 334 vB': 334}
    rates = (1, 2, 5, 10, 20, 50, 100, 300)
    print('| Size | ' + ' | '.join(f'{r} sat/vB' for r in rates) + ' |')
    print('|---|' + '---|' * len(rates))
    for n, v in sizes.items():
        print(f'| {n} | ' + ' | '.join(f'{v * r:,} ({usd(v * r, 100_000)})' for r in rates) + ' |')


if __name__ == '__main__':
    main()
