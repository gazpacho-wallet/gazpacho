#!/usr/bin/env python3
"""CLAIM-FLOOR.md: the protected floor scaled by D, the factory's lifetime and the member's backing.

The model is wayout.py's (CLAIM-WAYOUT.md 3.1, round1.py part 2) with the window length as a
parameter. For each window of H days (one starting each day), L_win is the highest level the
block median held for D/2 consecutive blocks during the window. A released payment p can be waited
out by a thief host only if the claim's top rate is below L_win (necessary, not sufficient, so
every share is an upper bound). Top rate: coinless (p - 330) / 152; backed by X sat,
max((p - 330) / 152, (p - 330 + X) / 210), X = min(k * p, X_abs).

Risk is compared per unit of a member's time, not per factory life: a factory of T days is
measured over windows of H = max(T, 30 days). A member moving through 7-day factories is thereby
held to the exposure CLAIM-SAFETY.md (#310) accepts per 30 days.

Prints, per D in (144, 288) and table row T in (30, 60, 90) days (every T up to 30 days uses the
30-day row), plus the informational lengths 33 and 45 days:
  1. exposure: the share of H-long windows in which a payment of each size could be waited out,
     coinless and backed at k = 1 (X_abs = 50,000);
  2. P_rel(D, T, b): the smallest payment (1,000-sat grid) whose exposure is at most EPS_D, the
     exposure #310 accepts for a coinless 50,000-sat payment over 30 days at this D on the same
     series (a reference per D, as CLAIM-WAYOUT.md 4.6), and the number of separate fee episodes
     (runs of consecutive exposed windows) just below it;
  3. the worst window's floor: 330 + 152 * the worst window's level (P_none must stay above it);
  4. the floor rule p_min = max(Q, rate term), the rate term computed from the level over the
     lookback max(90 days, T) before the window's start, margin 2, with Q = max(50,000, P_rel) for
     a coinless member and Q = P_rel for a backed one: its median, p90 and maximum, and the share
     of windows in which a payment above it could still be waited out (missed windows);
  5. the same for the shipped table (SHIPPED, CLAIM-FLOOR.md 5.2);
  6. the static term Q_miss that brings the rule's coinless misses down to MISS_REF, the misses
     #310 accepts (max(50,000, rate term) at D = 144 over 30 days on the same series);
  7. the last 90 days' level and the rate term it gives.
The shipped table (CLAIM-FLOOR.md 5.2) is the larger of two series' values (the whole series and
the last three years); the misses printed here use this series' own values.
Usage: floor_life.py <fee-rates.json> <start_ts or -> [label]
Reads a saved copy of mempool.space's /api/v1/mining/blocks/fee-rates/{3y,all}; fetches nothing."""
import os, sys
from collections import deque
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round1 import load_centred

DAY = 144
PAY = (2_000, 5_000, 10_000, 20_000, 50_000, 100_000, 200_000)
X_ABS = 50_000
FLOOR_310 = 50_000  # #310's static term: a minimum, never lowered here
KS = (0, 1, 2, 4)  # 0 = coinless
ROWS = (30, 60, 90)  # shipped rows, in days
INFO = (33, 45)  # informational lengths (a 30 + 3-day factory; between rows)
# CLAIM-FLOOR.md 5.2's shipped table, (D, row days) -> (coinless, k=1, k=2, k=4): the larger of the
# two series' P_rel, coinless never below 50,000, each row never below the 30-day row
SHIPPED = {(144, 30): (50_000, 35_000, 23_000, 19_000), (144, 60): (78_000, 57_000, 57_000, 57_000),
           (144, 90): (78_000, 57_000, 57_000, 57_000), (288, 30): (50_000, 34_000, 23_000, 18_000),
           (288, 60): (53_000, 37_000, 25_000, 23_000), (288, 90): (60_000, 41_000, 32_000, 32_000)}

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
    # the smallest payment whose top rate is at least 2L (#310 9.1 item 5's margin), rounded up to
    # 1 sat (CLAIM-WAYOUT.md 4.6's terms: (420L + 330)/(1 + k) while k * p <= X_abs, else 420L + 330 - X_abs)
    lo = 330 + 304 * L
    if k == 0:
        return lo
    pb = (420 * L + 330) / (1 + k)
    if k * pb > X_ABS:
        pb = 420 * L + 330 - X_ABS
    return min(lo, -(-int(pb * 1000) // 1000))

def share(Ls, p, k):
    return sum(1 for L in Ls if top(p, k) < L) / len(Ls)

def episodes(Ls, p, k):
    # separate fee episodes: runs of consecutive (daily) windows in which p could be waited out
    n, prev = 0, False
    for L in Ls:
        cur = top(p, k) < L
        n += cur and not prev
        prev = cur
    return n

def smallest(ok, lo=1, hi=400):
    # the smallest multiple of 1,000 sat for which ok() holds; ok is monotone in p
    if not ok(hi * 1_000):
        return None
    while lo < hi:
        mid = (lo + hi) // 2
        if ok(mid * 1_000):
            hi = mid
        else:
            lo = mid + 1
    return lo * 1_000

def p_rel(Ls, k, eps):
    return smallest(lambda p: share(Ls, p, k) <= eps)

def lives(m, H, look):
    # look = D/2 gives every window, as wayout.py; (level over the lookback before the start, level
    # during the window), one window a day; sliding maxima: mx_W[i] = max(m[i - W + 1 .. i])
    mxT = [-x for x in slide_min([-x for x in m], H)]
    mxL = mxT if look == H else [-x for x in slide_min([-x for x in m], look)]
    return [(mxL[f0 - 1], mxT[f0 + H - 1]) for f0 in range(look, len(m) - H, DAY)]

def misses(rows, q, k):
    pm = [max(q, rate_term(Lp, k)) for Lp, _ in rows]
    return pm, sum(1 for (_, Lw), p in zip(rows, pm) if top(p, k) < Lw) / len(rows)

if __name__ == '__main__':
    path, st = sys.argv[1], sys.argv[2]
    label = sys.argv[3] if len(sys.argv) > 3 else path
    v, _ = load_centred(path, None if st == '-' else int(st))
    q = lambda xs, f: sorted(xs)[min(len(xs) - 1, int(f * len(xs)))]
    print(f'# {label}: blocks={len(v)}')
    m144 = slide_min(v, 72)
    ref = lives(m144, 30 * DAY, 90 * DAY)
    miss_ref = misses(ref, FLOOR_310, 0)[1] if ref else None  # too short a series: only today's level
    if ref:
        print(f'MISS_REF = #310 rule max(50,000, rate term), D=144, 30 days: {miss_ref:.2%} of windows')
    for D in (144, 288) if ref else ():
        m = slide_min(v, D // 2)
        eps = share([Lw for _, Lw in lives(m, 30 * DAY, D // 2)], FLOOR_310, 0)
        print(f'\n## D={D}: EPS_D = coinless 50,000 over 30 days: {eps:.2%}')
        for days in ROWS + INFO:
            H, look = max(days, 30) * DAY, max(90, days) * DAY
            Ls = [Lw for _, Lw in lives(m, H, D // 2)]
            rows = lives(m, H, look)
            if not Ls:
                continue
            tag = '' if days in ROWS else ' (informational)'
            print(f'\nD={D} T={days}d{tag} windows={len(Ls)} (with a lookback: {len(rows)}) '
                  f'L_win median/p90/max = {q(Ls, .5)}/{q(Ls, .9)}/{max(Ls)} sat/vB')
            print('exposure\t' + '\t'.join(f'{p:,}' for p in PAY))
            for k in (0, 1):
                print(('coinless' if k == 0 else f'k={k}') + '\t' +
                      '\t'.join(f'{share(Ls, p, k):.1%}' for p in PAY))
            pr = {k: p_rel(Ls, k, eps) for k in KS}
            print('P_rel: ' + ', '.join(
                f'{"coinless" if k == 0 else "k=%d" % k}: {pr[k]:,} '
                f'({episodes(Ls, pr[k] - 1_000, k)} episodes just below)' for k in KS))
            print(f'worst window\'s floor: {330 + 152 * max(Ls):,}')
            if not rows:
                continue
            for k in KS:
                qk = max(FLOOR_310, pr[k]) if k == 0 else pr[k]
                pm, miss = misses(rows, qk, k)
                print(f'rule {"coinless" if k == 0 else "k=%d" % k} (Q={qk:,}): p_min median/p90/max = '
                      f'{q(pm, .5):,}/{q(pm, .9):,}/{max(pm):,}; missed windows {miss:.2%}')
            if (D, days) in SHIPPED:
                sh = SHIPPED[(D, days)]
                print('shipped table: ' + '; '.join(
                    f'{"coinless" if k == 0 else "k=%d" % k} {sh[i]:,}: exposure {share(Ls, sh[i], k):.2%}, '
                    f'missed {misses(rows, sh[i], k)[1]:.2%}' for i, k in enumerate(KS)))
            qm = smallest(lambda p: misses(rows, p, 0)[1] <= miss_ref)
            print(f'Q_miss (coinless misses <= {miss_ref:.2%}): '
                  f'{"over 400,000" if qm is None else f"{max(FLOOR_310, qm):,}"}')
    # today's level: the last 90 days (12,960 blocks), and the rate term it gives
    for D in (144, 288):
        L = max(slide_min(v[-12960:], D // 2))
        print(f'last 90 days, D={D}: L={L} sat/vB; rate term coinless 330+304L = {rate_term(L, 0):,} sat')
