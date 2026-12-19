#!/usr/bin/env python3
"""Adaptive R per factory (job claimsafe).

A factory is created every `step` blocks and lives `life` blocks. At creation its tree rate is
  R_f = max(R_min, mult x the q-quantile of the trailing `look` blocks' clearing proxy).
During its life a coinless member releases a secret only when the proxy <= margin x R_f, and
its claim needs k admitting blocks (proxy <= R_f) in the next W blocks.
Reports, over all factories: the median and 90th-percentile R_f (the host's price), the share
of blocks a member cannot receive (refuse), and the share of released payments whose claim
fails (fail_rel), with the number of failing factories.
Usage: adaptive.py <fee-rates.json> <start_ts or -> <proxy>"""
import json, sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from market import load, PROXY

path, st, proxy = sys.argv[1], sys.argv[2], sys.argv[3]
blocks, t0, t1 = load(path, None if st == '-' else int(st))
pi = PROXY[proxy]
v = [b[pi] for b in blocks]
n = len(v)
life, step, look = 4320, 144, 12960   # 30 days, a new factory each day, 90 days of history
W, k, margin = 144, 6, 0.5

def quant(xs, q):
    s = sorted(xs)
    return s[min(len(s) - 1, int(q * len(s)))]

print(f'# {path} proxy={proxy} blocks={n} life={life} look={look} W={W} k={k} margin={margin}')
print('R_min\tmult\tq\tfactories\tR_med\tR_p90\trefuse\tfail_rel\tfailing_factories')
for R_min in (1, 2, 5):
    for mult in (1, 2, 4):
        for q in (0.5, 0.9, 0.99):
            Rs = []
            starts = allowed = fails = 0
            bad = 0
            for f0 in range(look, n - life - W, step):
                hist = v[f0 - look:f0]
                R = max(R_min, mult * quant(hist, q))
                Rs.append(R)
                adm = [1 if x <= R else 0 for x in v[f0:f0 + life + W]]
                pre = [0]
                for a in adm:
                    pre.append(pre[-1] + a)
                fb = 0
                for s in range(life):
                    starts += 1
                    if v[f0 + s] <= margin * R:
                        allowed += 1
                        if pre[s + W] - pre[s] < k:
                            fails += 1
                            fb = 1
                bad += fb
            print(f'{R_min}\t{mult}\t{q}\t{len(Rs)}\t{quant(Rs,0.5)}\t{quant(Rs,0.9)}\t{1-allowed/starts:.4f}\t{fails/max(1,allowed):.6f}\t{bad}')
