#!/usr/bin/env python3
"""R reconciliation model (docs/design-2026-12/R-RECONCILE.md).

Replays mempool.space block fee-rate percentiles (saved JSON from
/api/v1/mining/blocks/fee-rates/{3y,all}; third-party data, unverified, read only) to compare
fixed values and rules for R, the host's prepaid fee rate (term 32).

The clearing line is the block median (p50), as in #310 and #344: a block admits
a rate x when its integer median v <= floor(x) (x < 0.5: only v == 0).
A channel payout (124 vB) pre-signed at R with its 240-sat anchor-only child
(65 vB) reaches a(R) = max(R, (ceil(124 R) + 240) / 189) sat/vB with no member
money (#344 section 1).

usage: python3 -I rrec.py <json> <start_ts>
  1483228800 = 2017-01-01, 1704067200 = 2024-01-01
"""
import json
import math
import sys
import time

import numpy as np

DAY = 144
LIFE = 33 * DAY          # 30 active days + 3 dying days to E [S 1242/1:868-870]
HIST = 90 * DAY          # the 90 days of history a rule reads


def load(path, start_ts):
    """market.py's load(), keeping each block's group timestamp for dating."""
    d = json.load(open(path))
    d = [x for x in d if x['timestamp'] >= start_ts]
    med, ts = [], []
    for a, b in zip(d, d[1:]):
        g = max(1, min(400, b['avgHeight'] - a['avgHeight']))
        med.extend([a['avgFee_50']] * g)
        ts.extend([a['timestamp']] * g)
    med.append(d[-1]['avgFee_50'])
    ts.append(d[-1]['timestamp'])
    return np.array(med, dtype=np.int64), np.array(ts, dtype=np.int64)


def reach(R):
    return max(R, (math.ceil(124 * R) + 240) / 189)


def level(x):
    return 0 if x < 0.5 else int(math.floor(x))


def wait_from(adm):
    """For every block s, blocks until the first admitting block at or after s (inf if none)."""
    n = len(adm)
    w = np.full(n, np.inf)
    nxt = np.inf
    for i in range(n - 1, -1, -1):
        if adm[i]:
            nxt = i
        w[i] = nxt - i
    return w


def runs(adm, ts):
    """Maximal runs of non-admitting blocks: (length, start date)."""
    out, cur, st = [], 0, 0
    for i, a in enumerate(adm):
        if not a:
            if cur == 0:
                st = i
            cur += 1
        else:
            if cur:
                out.append((cur, st))
            cur = 0
    if cur:
        out.append((cur, st))
    out.sort(reverse=True)
    return [(n, time.strftime('%Y-%m-%d', time.gmtime(ts[s]))) for n, s in out]


def fixed(med, ts):
    print('## Fixed R: the channel payout with no top-up (anchor-only child)')
    print('R\treach\tblocks_above\tin6\tin144\tin1008\tlives_wait>1d\tlives_wait>7d\tlongest runs (blocks, start)')
    for R in (0.1, 1, 2, 5, 10, 20):
        a = reach(R)
        adm = med <= level(a)
        w = wait_from(adm)
        n = len(med) - 1008
        lives = np.arange(HIST + LIFE, len(med) - 1008, DAY)   # E of a factory started each day
        top = runs(adm, ts)[:3]
        print(f'{R}\t{a:.2f}\t{1 - adm.mean():.3f}\t{(w[:n] < 6).mean():.3f}\t{(w[:n] < 144).mean():.3f}\t'
              f'{(w[:n] < 1008).mean():.3f}\t{(w[lives] >= 144).mean():.3f}\t{(w[lives] >= 1008).mean():.3f}\t{top}')


def overpay(med):
    print('\n## What R costs per vbyte published, against the market at that moment (block median)')
    print('R\tE[max(0, R - m)] host overpays\tE[max(0, m - R)] left to the child\tshare of blocks m < R')
    for R in (2, 5, 10, 20):
        m = med.astype(float)
        print(f'{R}\t{np.maximum(0, R - m).mean():.2f}\t{np.maximum(0, m - R).mean():.2f}\t{(m < R).mean():.3f}')


RULES = {
    'fixed 2': lambda q50, q90: 2.0,
    'fixed 5': lambda q50, q90: 5.0,
    'min(5, max(2, q90))': lambda q50, q90: min(5.0, max(2.0, q90)),
    'min(5, max(2, 2 x q50))': lambda q50, q90: min(5.0, max(2.0, 2 * q50)),
    'min(10, max(2, q90))': lambda q50, q90: min(10.0, max(2.0, q90)),
    'min(20, max(5, 2 x q90)) (D-claimsafe-2)': lambda q50, q90: min(20.0, max(5.0, 2 * q90)),
}


def rules(med):
    print('\n## Rules: a factory a day, R set from the 90 days before its start, its payout at E 33 days later')
    print('rule\tR median/p90/max\tmean R\tat ceiling\tE payout in 144 / 1008 (no top-up)\tlocked per member T1-4 solo, mean (637 vB)')
    starts = np.arange(HIST, len(med) - LIFE - 1008, DAY)
    q50 = np.array([np.percentile(med[s - HIST:s], 50) for s in starts])
    q90 = np.array([np.percentile(med[s - HIST:s], 90) for s in starts])
    for name, f in RULES.items():
        Rs = np.array([f(a, b) for a, b in zip(q50, q90)])
        ok144 = ok1008 = 0
        for s, R in zip(starts, Rs):
            e = s + LIFE
            adm = med[e:e + 1008] <= level(reach(R))
            idx = np.argmax(adm) if adm.any() else 10**9
            ok144 += idx < 144
            ok1008 += idx < 1008
        ceil_v = max(Rs)
        print(f'{name}\t{np.median(Rs):.1f}/{np.percentile(Rs, 90):.1f}/{Rs.max():.1f}\t{Rs.mean():.2f}\t'
              f'{(Rs >= ceil_v).mean():.3f}\t{ok144 / len(starts):.3f} / {ok1008 / len(starts):.3f}\t{637 * Rs.mean():,.0f}')
    now = med[-HIST:]
    print(f'# the last 90 days: q50 {np.percentile(now, 50):.1f}, q90 {np.percentile(now, 90):.1f}, max {now.max()}')


def main():
    med, ts = load(sys.argv[1], int(sys.argv[2]))
    print(f'# {sys.argv[1]} blocks={len(med)} from {time.strftime("%Y-%m-%d", time.gmtime(ts[0]))}'
          f' to {time.strftime("%Y-%m-%d", time.gmtime(ts[-1]))}')
    fixed(med, ts)
    overpay(med)
    rules(med)


if __name__ == '__main__':
    main()
