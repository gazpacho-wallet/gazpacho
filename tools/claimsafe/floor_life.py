#!/usr/bin/env python3
"""CLAIM-FLOOR.md: the protected floor scaled by D, the factory's lifetime and the member's backing.

The model is wayout.py's (CLAIM-WAYOUT.md 3.1, round1.py part 2) with the life length as a
parameter. For each factory life of T days (one factory a day), L_life is the highest level the
block median held for D/2 consecutive blocks during the life. A released payment p can be waited
out by a thief host only if the claim's top rate is below L_life (necessary, not sufficient, so
every share is an upper bound). Top rate: coinless (p - 330) / 152; backed by X sat,
max((p - 330) / 152, (p - 330 + X) / 210), X = min(k * p, X_abs).

Prints, per D in (144, 288) and T in (7, 30, 60, 90) days:
  1. exposure: the share of lives in which a payment of each size could be waited out, coinless
     and backed at k = 1 (X_abs = 50,000);
  2. P_rel(D, T, b): the smallest payment (1,000-sat grid) whose exposure is at most EPS, the
     exposure CLAIM-SAFETY.md (#310) accepts for a coinless 50,000-sat payment at D = 144 and
     30-day lives over the same period (the release minimum, from the whole series);
  3. P_none(D, T): 330 + 152 * the worst life's level (the floor with no fee history);
  4. the floor rule p_min = max(P_rel, rate term), the rate term computed from the level over
     the lookback max(90 days, T) before the life's start, margin 2: its median and p90, and the
     share of lives in which a payment above it could still be waited out (missed lives), with
     this series' own P_rel (CLAIM-FLOOR.md ships the larger of two series' values, which can
     only lower the misses);
  5. the last 90 days' level and the rate term it gives.
Usage: floor_life.py <fee-rates.json> <start_ts or -> [label]
Reads a saved copy of mempool.space's /api/v1/mining/blocks/fee-rates/{3y,all}; fetches nothing."""
import os, sys
from collections import deque
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round1 import load_centred

DAY = 144
PAY = (2_000, 5_000, 10_000, 20_000, 50_000, 100_000, 200_000)
X_ABS = 50_000
KS = (0, 1, 2, 4)  # 0 = coinless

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

def top(p, k):
    x = min(k * p, X_ABS)
    return max((p - 330) / 152, (p - 330 + x) / 210)

def rate_term(L, k):
    # the smallest payment whose top rate is at least 2L (#310 9.1 item 5's margin), 10-sat grid
    # (CLAIM-WAYOUT.md 4.6's terms: (420L + 330)/(1 + k) while k * p <= X_abs, else 420L + 330 - X_abs)
    lo = 330 + 304 * L
    if k == 0:
        return lo
    pb = (420 * L + 330) / (1 + k)
    if k * pb > X_ABS:
        pb = 420 * L + 330 - X_ABS
    return min(lo, -(-int(pb * 1000) // 1000))

def share(Ls, p, k):
    return sum(1 for L in Ls if top(p, k) < L) / len(Ls)

def p_rel(Ls, k, eps):
    # exposure falls as p rises, so bisect on the 1,000-sat grid
    lo, hi = 1, 400
    if share(Ls, hi * 1_000, k) > eps:
        return None
    while lo < hi:
        mid = (lo + hi) // 2
        if share(Ls, mid * 1_000, k) <= eps:
            hi = mid
        else:
            lo = mid + 1
    return lo * 1_000

def lives(m, T, look):
    # look = D/2 gives every life, as wayout.py; (level over the lookback before the start, level during the life), one factory a day
    # sliding maxima: mx_W[i] = max(m[i - W + 1 .. i])
    mxT = [-x for x in slide_min([-x for x in m], T)]
    mxL = mxT if look == T else [-x for x in slide_min([-x for x in m], look)]
    return [(mxL[f0 - 1], mxT[f0 + T - 1]) for f0 in range(look, len(m) - T, DAY)]

if __name__ == '__main__':
    path, st = sys.argv[1], sys.argv[2]
    label = sys.argv[3] if len(sys.argv) > 3 else path
    v, _ = load_centred(path, None if st == '-' else int(st))
    q = lambda xs, f: sorted(xs)[min(len(xs) - 1, int(f * len(xs)))]
    print(f'# {label}: blocks={len(v)}')
    m144 = slide_min(v, 72)
    ref = lives(m144, 30 * DAY, 72)
    eps = share([Ll for _, Ll in ref], 50_000, 0)
    print(f'EPS = coinless 50,000 at D=144, T=30: {eps:.2%}')
    for D in (144, 288):
        m = slide_min(v, D // 2)
        for days in (7, 30, 60, 90):
            T, look = days * DAY, max(90, days) * DAY
            # exposure and P_rel over every life (as wayout.py); the rule over lives with a lookback
            Ls = [Ll for _, Ll in lives(m, T, D // 2)]
            rows = lives(m, T, look)
            if not Ls:
                continue
            print(f'\nD={D} T={days}d lives={len(Ls)} (with a lookback: {len(rows)}) L_life median/p90/max = '
                  f'{q(Ls, .5)}/{q(Ls, .9)}/{max(Ls)} sat/vB')
            print('exposure\t' + '\t'.join(f'{p:,}' for p in PAY))
            for k in (0, 1):
                print(('coinless' if k == 0 else f'k={k}') + '\t' +
                      '\t'.join(f'{share(Ls, p, k):.1%}' for p in PAY))
            pr = {k: p_rel(Ls, k, eps) for k in KS}
            print('P_rel: ' + ', '.join(f'{"coinless" if k == 0 else "k=%d" % k}: {pr[k]:,}' for k in KS))
            print(f'P_none: {330 + 152 * max(Ls):,}')
            for k in KS if rows else ():
                pm = [max(pr[k], rate_term(Lp, k)) for Lp, _ in rows]
                miss = sum(1 for (Lp, Ll), p in zip(rows, pm) if top(p, k) < Ll) / len(rows)
                print(f'rule {"coinless" if k == 0 else "k=%d" % k}: p_min median/p90/max = '
                      f'{q(pm, .5):,}/{q(pm, .9):,}/{max(pm):,}; missed lives {miss:.1%}')
    # today's level: the last 90 days (12,960 blocks), and the rate term it gives
    for D in (144, 288):
        L = max(slide_min(v[-12960:], D // 2))
        print(f'last 90 days, D={D}: L={L} sat/vB; rate term coinless 330+304L = {rate_term(L, 0):,} sat')
