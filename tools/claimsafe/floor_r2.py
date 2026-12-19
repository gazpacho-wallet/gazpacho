#!/usr/bin/env python3
"""Fix round 2 (job claimsafe): how a small-payment floor p_min set at a factory's start compares
with what the factory's life then needed. Re-centred block-median points; D = 144 (top-rung span 72).

For each factory (one a day, 30-day life):
  L_life  = the highest level the block median held for 72 consecutive blocks during the life;
  need    = 330 + 152 * L_life  (a payment below it could be waited out by a thief host);
  p_min   = 330 + 152 * 2 * L_past, L_past the same level over the 90 days before the start
            (the wallet's own rule, margin 2), or a fixed default.
Reports, per rule: p_min median / p90 / max; the share of lives where need > p_min (under-protected:
some payment above p_min could be waited out); and the share of lives in which payments of
10k / 50k / 100k / 500k sat fall below p_min (counted in UNPROTECTED_MAX).
Usage: floor_r2.py <fee-rates.json> <start_ts or ->"""
import os, sys
from collections import deque
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round1 import load_centred

def slide_min(v, H):
    out, dq = [0] * len(v), deque()
    for i, x in enumerate(v):
        while dq and v[dq[-1]] >= x:
            dq.pop()
        dq.append(i)
        if dq[0] <= i - H:
            dq.popleft()
        out[i] = v[dq[0]] if i >= H - 1 else 0
    return out

path, st = sys.argv[1], sys.argv[2]
v, ts = load_centred(path, None if st == '-' else int(st))
m = slide_min(v, 72)
life, look, step = 4320, 12960, 144
rows = []
for f0 in range(look, len(v) - life, step):
    rows.append((max(m[f0 - look:f0]), max(m[f0:f0 + life])))
q = lambda xs, p: sorted(xs)[min(len(xs) - 1, int(p * len(xs)))]
print(f'# {path} factories={len(rows)}')
print('rule\tp_min median/p90/max\tunder-protected lives\tbelow p_min: 10k / 50k / 100k / 500k')
rules = [('own 90 days x2', lambda Lp: 330 + 152 * 2 * Lp),
         ('own 90 days x4', lambda Lp: 330 + 152 * 4 * Lp),
         ('fixed 50,000', lambda Lp: 50_000), ('fixed 150,000', lambda Lp: 150_000),
         ('max(50,000, own x2)', lambda Lp: max(50_000, 330 + 152 * 2 * Lp))]
for name, f in rules:
    pm = [f(Lp) for Lp, _ in rows]
    under = sum(1 for (Lp, Ll), p in zip(rows, pm) if 330 + 152 * Ll > p) / len(rows)
    below = ' / '.join(f'{sum(1 for p in pm if x < p) / len(pm):.3f}' for x in (10_000, 50_000, 100_000, 500_000))
    print(f'{name}\t{q(pm, .5):,} / {q(pm, .9):,} / {max(pm):,}\t{under:.3f}\t{below}')
burn = sorted(min(10**9, int(1.5 * 152 * Ll)) for _, Ll in rows)
print(f'member burn bound 1.5 x 152 x L_life (sat), median / p90 / max: {q(burn,.5):,} / {q(burn,.9):,} / {burn[-1]:,}')
