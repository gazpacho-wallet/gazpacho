#!/usr/bin/env python3
"""Adaptive R (floor 5, 2 x q90 of the last 90 days) on re-centred points, three estimators.
Counts failing release blocks and episodes (runs of failing releases, merged across factories by block).
Usage: adapt_r1.py <fee-rates.json> <start_ts or -> (job claimsafe, fix round 1)"""
import sys, time
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round1 import load_centred
path, st = sys.argv[1], sys.argv[2]
v, ts = load_centred(path, None if st == '-' else int(st))
n = len(v); life, step, look, W, k, margin = 4320, 144, 12960, 144, 6, 0.5
def quant(xs, q):
    s = sorted(xs); return s[min(len(s) - 1, int(q * len(s)))]
print(f'# {path} blocks={n}')
print('estimator\tR_med\tR_p90\tR_max\trefuse\tfail_rel\tfailing_blocks\tepisodes\tdates')
if n < look + life + W + 1:
    sys.exit('series too short for a 90-day look-back')
for est in ('current', 'prev6max', 'lag72'):
    Rs = []; starts = allowed = fails = 0; failset = set()
    for f0 in range(look, n - life - W, step):
        R = max(5, 2 * quant(v[f0 - look:f0], 0.9)); Rs.append(R)
        pre = [0]
        for x in v[f0:f0 + life + W]:
            pre.append(pre[-1] + (x <= R))
        for s in range(life):
            starts += 1
            b = f0 + s
            e = v[b] if est == 'current' else (max(v[b - 6:b]) if est == 'prev6max' else v[b - 72])
            if e <= margin * R:
                allowed += 1
                if pre[s + W] - pre[s] < k:
                    fails += 1; failset.add(b)
    fb = sorted(failset); eps = []
    for b in fb:
        if eps and b - eps[-1][1] <= 144: eps[-1][1] = b
        else: eps.append([b, b])
    d = '; '.join(time.strftime('%Y-%m-%d', time.gmtime(ts[a])) + f' ({c - a + 1})' for a, c in eps)
    print(f'{est}\t{quant(Rs,.5)}\t{quant(Rs,.9)}\t{max(Rs)}\t{1-allowed/starts:.4f}\t{fails/max(1,allowed):.6f}\t{fails}\t{len(eps)}\t{d}')
