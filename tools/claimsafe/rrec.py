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
    'min(5, max(2, ceil q90))': lambda q50, q90: min(5.0, max(2.0, math.ceil(q90))),
    'min(5, max(2, 2 x q50))': lambda q50, q90: min(5.0, max(2.0, 2 * q50)),
    'min(10, max(2, ceil q90))': lambda q50, q90: min(10.0, max(2.0, math.ceil(q90))),
    'min(20, max(2, ceil q90))': lambda q50, q90: min(20.0, max(2.0, math.ceil(q90))),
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


def lives(med):
    """A factory a day: its start s (after 90 days of history) and its end date E = s + LIFE."""
    s = np.arange(HIST, len(med) - LIFE - 1008, DAY)
    q50 = np.array([np.percentile(med[x - HIST:x], 50) for x in s])
    q90 = np.array([np.percentile(med[x - HIST:x], 90) for x in s])
    return s, s + LIFE, q50, q90


def days(x):
    return 'never' if not np.isfinite(x) else f'{x / DAY:.1f}'


def waits(med):
    """The payout at E with no top-up, published from E + 1 by the member's wallet, its locked
    watcher or a tower (nobody else publishes it): how long it waits, in every life and in the
    lives that meet a fee spike at E (block median above 5 sat/vB). Waits run to the end of the
    data, not to a 1,008-block horizon. Also the honest host's burn above the market per forced
    exit (574 vB, averaged over each life's blocks at that life's R)."""
    print('\n## Waits of the payout at E with no top-up (days), all lives and spike lives (median at E > 5)')
    print('rule\tmean R\tlock 637R\tburn/forced exit\tin1d\tin7d\t>30d\tp50/p90/p99/max days'
          '\t| spike share\tspike in1d\tspike in7d\tspike p50/p90/max days')
    s, e, q50, q90 = lives(med)
    spike = med[e] > 5
    cache = {}
    for name, f in RULES.items():
        Rs = np.array([f(a, b) for a, b in zip(q50, q90)])
        w = np.empty(len(e))
        for R in np.unique(Rs):
            if R not in cache:
                cache[R] = wait_from(med <= level(reach(R)))
            sel = Rs == R
            w[sel] = cache[R][e[sel]]
        burn = np.mean([np.maximum(0, R - med[a:b]).mean() for a, b, R in zip(s, e, Rs)]) * 574
        pc = np.percentile(w, [50, 90, 99]) if np.isfinite(w).all() else [np.nan] * 3
        ws = w[spike]
        print(f'{name}\t{Rs.mean():.2f}\t{637 * Rs.mean():,.0f}\t{burn:,.0f}\t{(w < 144).mean():.3f}\t'
              f'{(w < 1008).mean():.3f}\t{(w >= 30 * DAY).mean():.3f}\t'
              f'{"/".join(days(x) for x in np.sort(w)[[int(.5 * (len(w) - 1)), int(.9 * (len(w) - 1)), int(.99 * (len(w) - 1)), -1]])}\t| '
              f'{spike.mean():.3f}\t{(ws < 144).mean():.3f}\t{(ws < 1008).mean():.3f}\t'
              f'{"/".join(days(x) for x in np.sort(ws)[[int(.5 * (len(ws) - 1)), int(.9 * (len(ws) - 1)), -1]])}')


def tower(med):
    """The same lives with a fee-paying tower publishing the payout from E + 1 and bumping it on the
    Normal preset of #344 (D-feestudy-1): after every 3 blocks unconfirmed, a child bidding
    min(block median, 50) sat/vB on a 235-vB package, at most min(10% of 100,000, 12,000) sat.
    Reports completion and the tower's spend per payout (the member's subscription or the
    provider's pool pays it, not the host)."""
    print('\n## A fee-paying tower bumps the payout from E (Normal preset, 100,000 sat)')
    print('rule\tin1d\tin7d\t>30d\tp99 days\tspike in1d\tspike in7d\tmax days (120-day horizon)\tpaying share\tmean spend\tmean spend if paying\tspike mean spend')
    s, e, q50, q90 = lives(med)
    spike = med[e] > 5
    lim, cr, N, H = 10_000, 50, 3, 120 * DAY
    for name in ('fixed 2', 'min(5, max(2, ceil q90))', 'min(10, max(2, ceil q90))', 'min(20, max(2, ceil q90))'):
        f = RULES[name]
        Rs = np.array([f(a, b) for a, b in zip(q50, q90)])
        pf = np.ceil(124 * Rs)
        rate = np.array([reach(R) for R in Rs])
        fee = np.zeros(len(e))
        done = np.full(len(e), np.inf)
        live = np.arange(len(e))
        for t in range(H):
            if not len(live):
                break
            if t >= N and t % N == 0:
                m = med[e[live] + t].astype(float)
                bid = np.minimum(m, cr)
                want = np.where(bid <= rate[live], 0, np.ceil(235 * bid - pf[live]))
                fv = np.minimum(want, lim)
                nr = (pf[live] + fv) / 235
                up = nr > rate[live]
                rate[live[up]] = nr[up]
                fee[live[up]] = fv[up]
            lv = np.where(rate[live] < 0.5, 0, np.floor(rate[live]))
            ok = med[np.minimum(e[live] + t, len(med) - 1)] <= lv
            done[live[ok]] = t
            live = live[~ok]
        paying = fee > 0
        print(f'{name}\t{(done < 144).mean():.3f}\t{(done < 1008).mean():.3f}\t{(done >= 30 * DAY).mean():.3f}\t'
              f'{days(np.sort(done)[int(.99 * (len(done) - 1))])}\t{(done[spike] < 144).mean():.3f}\t'
              f'{(done[spike] < 1008).mean():.3f}\t{days(done.max())}\t{paying.mean():.3f}\t{fee.mean():,.0f}\t'
              f'{fee[paying].mean() if paying.any() else 0:,.0f}\t{fee[spike].mean():,.0f}')


def main():
    med, ts = load(sys.argv[1], int(sys.argv[2]))
    print(f'# {sys.argv[1]} blocks={len(med)} from {time.strftime("%Y-%m-%d", time.gmtime(ts[0]))}'
          f' to {time.strftime("%Y-%m-%d", time.gmtime(ts[-1]))}')
    fixed(med, ts)
    overpay(med)
    rules(med)
    waits(med)
    tower(med)


if __name__ == '__main__':
    main()
