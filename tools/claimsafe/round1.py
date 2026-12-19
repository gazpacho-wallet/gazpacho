#!/usr/bin/env python3
"""Fix round 1 measurements (job claimsafe). Read-only on the saved mempool.space series.

1. Member goes first at R (the self-paying path), with the reviewers' corrections:
   points re-centred on avgHeight (each point covers [h - g/2, h + g/2)), and three estimators
   for the release test: the current block (as draft 1), the max of the previous 6 blocks,
   and the value one whole point earlier (no look-ahead at all; pessimistic).
   Reports fail share, refuse share, failing blocks and episodes (maximal runs), with dates.
2. Host goes first (the claim ladder on the host's commitment): per factory life (30 days,
   a factory each day), L_H = max over windows of the min over H consecutive blocks of the
   block-median proxy: the highest rate a thief host can wait for and hold H blocks naturally.
   A payment p with claim size V and top rung p - 330 can be lost only if (p - 330) / V < L_H.
Usage: round1.py <fee-rates.json> <start_ts or -> <part: 1|2>
"""
import json, sys, time

def load_centred(path, start_ts=None, gapcap=400):
    d = json.load(open(path))
    d = [x for x in d if start_ts is None or x['timestamp'] >= start_ts]
    h0 = d[0]['avgHeight']
    v, ts = [], []
    for i, x in enumerate(d):
        lo = x['avgHeight'] if i == 0 else (d[i - 1]['avgHeight'] + x['avgHeight']) // 2
        hi = x['avgHeight'] + 1 if i == len(d) - 1 else (x['avgHeight'] + d[i + 1]['avgHeight']) // 2
        g = max(1, min(gapcap, hi - lo))
        v.extend([x['avgFee_50']] * g)
        ts.extend([x['timestamp']] * g)
    return v, ts

def adm(x, R):
    return x <= R

def part1(v, ts, years):
    n = len(v)
    W, k, margin = 144, 6, 0.5
    print('R\testimator\trefuse\tfail_rel\tfailing_blocks\tepisodes\tepisode_dates(first..last, blocks)')
    for R in (5, 10, 20, 50):
        a = [1 if adm(x, R) else 0 for x in v]
        pre = [0]
        for z in a:
            pre.append(pre[-1] + z)
        for est in ('current', 'prev6max', 'lag72'):
            allowed = fails = 0
            eps = []
            cur = None
            for s in range(80, n - W):
                if est == 'current':
                    e = v[s]
                elif est == 'prev6max':
                    e = max(v[s - 6:s])
                else:
                    e = v[s - 72]
                if not adm(e, R * margin):
                    continue
                allowed += 1
                f = pre[s + W] - pre[s] < k
                if f:
                    fails += 1
                    if cur is None:
                        cur = [s, s]
                    else:
                        cur[1] = s
                elif cur is not None:
                    eps.append(cur)
                    cur = None
            if cur is not None:
                eps.append(cur)
            starts = n - W - 80
            dates = '; '.join(f"{time.strftime('%Y-%m-%d', time.gmtime(ts[e0]))} ({e1 - e0 + 1})" for e0, e1 in eps)
            print(f'{R}\t{est}\t{1 - allowed / starts:.4f}\t{fails / max(1, allowed):.6f}\t{fails}\t{len(eps)}\t{dates}')

def part2(v, ts):
    n = len(v)
    life, step = 4320, 144
    V = 152
    print('H\tlives\tL_median\tL_p90\tL_max\tshare of lives a payment is at risk: 10k / 50k / 100k / 1M sat (top rung p-330)')
    for H in (36, 72, 144):
        # sliding min over H
        from collections import deque
        mins = []
        dq = deque()
        for i, x in enumerate(v):
            while dq and v[dq[-1]] >= x:
                dq.pop()
            dq.append(i)
            if dq[0] <= i - H:
                dq.popleft()
            if i >= H - 1:
                mins.append(v[dq[0]])   # min over [i-H+1, i]
        Ls = []
        for f0 in range(0, len(mins) - life, step):
            Ls.append(max(mins[f0:f0 + life]))
        Ls.sort()
        q = lambda p: Ls[min(len(Ls) - 1, int(p * len(Ls)))]
        risk = []
        for p in (10_000, 50_000, 100_000, 1_000_000):
            r = (p - 330) / V
            risk.append(f'{sum(1 for L in Ls if L > r) / len(Ls):.3f}')
        print(f'{H}\t{len(Ls)}\t{q(0.5)}\t{q(0.9)}\t{Ls[-1]}\t' + ' / '.join(risk))

if __name__ == '__main__':
    path, st, part = sys.argv[1], sys.argv[2], sys.argv[3]
    v, ts = load_centred(path, None if st == '-' else int(st))
    years = len(v) / 52560
    print(f'# {path} blocks={len(v)} years={years:.2f} part={part}')
    if part == '1':
        part1(v, ts, years)
    else:
        part2(v, ts)
