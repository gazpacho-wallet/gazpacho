#!/usr/bin/env python3
"""Section 2 of docs/design-2026-12/FEE-TIMING.md: fee regimes and the spike catalogue.

usage: python3 -I regimes.py <frall.json> <blocks.csv> [fr3y.json]
  frall.json: /api/v1/mining/blocks/fee-rates/all (groups of about 147 blocks)
  blocks.csv: fetch_blocks.py output (block-level medians, 15-block chunks, sampled)
  fr3y.json:  /api/v1/mining/blocks/fee-rates/3y (groups of about 72 blocks), optional
Prints markdown tables. Start: 2017-01-01 (1483228800).
"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from collections import defaultdict
from common import THRESHOLDS, chunks, day, load_blocks, load_groups, median, year_of

START = 1483228800
FLOOR_LEVELS = (163, 219, 255, 466)  # L of p_min 50,000 / 67,000 / 78,000 / 141,994 (330 + 304 L)
# 2L, the ladder's top rung (p_min - 330)/152: a stretch above it for D/2 = 72 blocks can cost the
# payment whole (CLAIM-SAFETY.md 1.5); at L the claim still confirms but may burn up to about
# 75% of p - 330 (CLAIM-SAFETY.md 4.3)
TOP_LEVELS = (327, 439, 511, 932)


def burn_share(p, level):
    """CLAIM-SAFETY.md 4.3 (R-M2): the member's claim pays the rung that confirms, at most
    1.5 x the stretch's level x 152 vB and never more than p - 330. Returns that bound as a
    share of p - 330: 75% at L = (p - 330)/304, all of it from 4L/3 (= (p - 330)/228) on."""
    return min(1.0, 1.5 * level * 152 / (p - 330))


def zone_bounds(p):
    """The three levels of a payment of p sat: L, 4L/3 and 2L, unrounded."""
    L = (p - 330) / 304
    return L, 4 * L / 3, 2 * L


def zone_table(series, p):
    """Review rev368b M1: the share of 72-block windows by year in four zones of one
    payment's ladder. series: list of (label, groups, years). Zone 1 below L (the claim
    burns under 75%); zone 2, L to 4L/3 (75% up to all of p - 330); zone 3, 4L/3 to 2L
    (it can burn all of p - 330, yet the payment is not lost to the host); zone 4, above
    2L (held 72 blocks, the payment itself can be lost)."""
    L, L43, L2 = zone_bounds(p)
    print(f'### 2f. The burn zones of a {p:,}-sat payment (L {L:.1f}, 4L/3 {L43:.1f}, 2L {L2:.1f}): '
          f'share of 72-block windows with L72 in each zone\n')
    print(f'| Year (series) | below L: burn under 75% | L to 4L/3: 75% to all of p - 330 | '
          f'4L/3 to 2L: up to all of p - 330, not lost to the host | above 2L: can be lost |')
    print('|---|---|---|---|---|')
    for label, g, years in series:
        l72 = sliding_min([x[4] for x in g], 72)
        by = defaultdict(list)
        for i, v in enumerate(l72):
            by[year_of(g[i][1])].append(v)
        for name, ys in years:
            v = [x for y in ys for x in by.get(y, [])]
            if not v:
                continue
            n = len(v)
            z = (sum(x <= L for x in v), sum(L < x <= L43 for x in v),
                 sum(L43 < x <= L2 for x in v), sum(x > L2 for x in v))
            print(f'| {name} ({label}) | ' + ' | '.join(f'{100 * k / n:.2f}%' for k in z) + ' |')
    print()


def runs(series, pred):
    """Maximal runs of consecutive items satisfying pred: list of (i0, i1) inclusive."""
    out, s = [], None
    for i, x in enumerate(series):
        if pred(x):
            if s is None:
                s = i
        elif s is not None:
            out.append((s, i - 1))
            s = None
    if s is not None:
        out.append((s, len(series) - 1))
    return out


def sliding_min(vals, w):
    """min over [i, i + w) for each i (monotone deque)."""
    from collections import deque
    out, dq = [0] * (len(vals) - w + 1), deque()
    for i, v in enumerate(vals):
        while dq and vals[dq[-1]] >= v:
            dq.pop()
        dq.append(i)
        if dq[0] <= i - w:
            dq.popleft()
        if i >= w - 1:
            out[i - w + 1] = vals[dq[0]]
    return out


def share_table(blocks):
    by = defaultdict(list)
    for b in blocks:
        by[year_of(b['ts'])].append(b['med'])
    print('### 2a. Share of blocks whose median is above each rate (block-level sample)\n')
    print('| Year | blocks sampled | median of medians | ' + ' | '.join(f'> {t}' for t in THRESHOLDS) + ' |')
    print('|---|---|---|' + '---|' * len(THRESHOLDS))
    allv = []
    for y in sorted(by):
        v = by[y]
        allv += v
        print(f'| {y} | {len(v):,} | {median(v):g} | ' + ' | '.join(f'{100 * sum(x > t for x in v) / len(v):.1f}%' for t in THRESHOLDS) + ' |')
    print(f'| all | {len(allv):,} | {median(allv):g} | ' + ' | '.join(f'{100 * sum(x > t for x in allv) / len(allv):.1f}%' for t in THRESHOLDS) + ' |')
    print()


def stretch_table(g, label):
    """Longest sustained stretch above each threshold per year (group series, per block)."""
    p50 = [x[4] for x in g]
    print(f'### 2b. Longest sustained stretch above each rate, by year ({label}; days, and count of stretches of 12 h or more)\n')
    print('| Year | ' + ' | '.join(f'> {t}' for t in THRESHOLDS) + ' |')
    print('|---|' + '---|' * len(THRESHOLDS))
    years = sorted({year_of(x[1]) for x in g})
    rr = {t: runs(p50, lambda v, t=t: v > t) for t in THRESHOLDS}
    for y in years:
        cells = []
        for t in THRESHOLDS:
            # a stretch belongs to the year it starts in
            ys = [(a, b) for a, b in rr[t] if year_of(g[a][1]) == y]
            if not ys:
                cells.append('—')
                continue
            longest = max(b - a + 1 for a, b in ys) / 144
            n12 = sum(1 for a, b in ys if b - a + 1 >= 72)
            cells.append(f'{longest:.1f} d ({n12})')
        print(f'| {y} | ' + ' | '.join(cells) + ' |')
    print()


def level_table(g, label):
    """The floor's quantity: L72 = the level the median held for 72 consecutive blocks."""
    p50 = [x[4] for x in g]
    l72 = sliding_min(p50, 72)
    lev = (2, 5, 20, 50, 100) + FLOOR_LEVELS + TOP_LEVELS
    print(f'### 2c. Share of 72-block windows whose sustained level L72 exceeds a rate ({label})\n')
    print('| Year | ' + ' | '.join(f'L72 > {t}' for t in lev) + ' | highest L72 |')
    print('|---|' + '---|' * len(lev) + '---|')
    by = defaultdict(list)
    for i, v in enumerate(l72):
        by[year_of(g[i][1])].append(v)
    for y in sorted(by):
        v = by[y]
        print(f'| {y} | ' + ' | '.join(f'{100 * sum(x > t for x in v) / len(v):.2f}%' for t in lev) + f' | {max(v)} |')
    print()


def spike_lengths(g, label):
    """For exit.md 4.3's M_spike ("blocks a fee spike may outlast the allowance"): of the
    stretches above X lasting 12 h (72 blocks) or more, how long they last, in blocks."""
    p50 = [x[4] for x in g]
    print(f'### 2e. How long stretches of 12 h or more last, in blocks ({label})\n')
    print('| X (sat/vB) | stretches of 72 blocks or more | median length | 90th percentile | longest | share longer than 144 blocks (1 day) | share longer than 1,008 (7 days) |')
    print('|---|---|---|---|---|---|---|')
    for t in (20, 50, 100, 300):
        ls = sorted(b - a + 1 for a, b in runs(p50, lambda v, t=t: v > t) if b - a + 1 >= 72)
        if not ls:
            print(f'| {t} | 0 | — | — | — | — | — |')
            continue
        print(f'| {t} | {len(ls)} | {median(ls):,.0f} | {ls[min(len(ls) - 1, int(0.9 * len(ls)))]:,} | {ls[-1]:,} | '
              f'{100 * sum(x > 144 for x in ls) / len(ls):.0f}% | {100 * sum(x > 1008 for x in ls) / len(ls):.0f}% |')
    print()


def catalogue(g, blocks, label, lo=20, peak_min=50, merge_days=3):
    """Spikes: runs above `lo` (merged across gaps under merge_days) whose peak is >= peak_min."""
    p50 = [x[4] for x in g]
    rr = runs(p50, lambda v: v > lo)
    merged = []
    for a, b in rr:
        if merged and a - merged[-1][1] < merge_days * 144:
            merged[-1] = (merged[-1][0], b)
        else:
            merged.append((a, b))
    bts = [(b['ts'], b['med']) for b in blocks]
    print(f'### 2d. Spike catalogue ({label}; a spike = medians above {lo} sat/vB, gaps under {merge_days} days merged, peak at least {peak_min})\n')
    print('| Start | End | Days > 20 | Days > 50 | Days > 100 | Days > 300 | Peak group median | Highest sampled block median | Highest L72 |')
    print('|---|---|---|---|---|---|---|---|---|')
    for a, b in merged:
        seg = p50[a:b + 1]
        if max(seg) < peak_min:
            continue
        t0, t1 = g[a][1], g[b][1]
        bm = [m for ts, m in bts if t0 <= ts <= t1]
        l72 = max(sliding_min(seg, 72)) if len(seg) >= 72 else min(seg)
        d = [sum(v > t for v in seg) / 144 for t in (20, 50, 100, 300)]
        print(f'| {day(t0)} | {day(t1)} | ' + ' | '.join(f'{x:.1f}' for x in d) +
              f' | {max(seg)} | {max(bm) if bm else "—"} | {l72} |')
    print()


def main():
    g = load_groups(sys.argv[1], START)
    blocks = load_blocks(sys.argv[2], START)
    print(f'<!-- groups {len(g)} blocks, sampled blocks {len(blocks)} in {len(chunks(blocks))} chunks, '
          f'{day(g[0][1])}..{day(g[-1][1])} -->\n')
    share_table(blocks)
    stretch_table(g, 'all-time series, groups of about 147 blocks')
    level_table(g, 'all-time series')
    spike_lengths(g, 'all-time series')
    catalogue(g, blocks, 'all-time series')
    catalogue(g, blocks, 'all-time series, sharp spikes', lo=100, peak_min=150, merge_days=2)
    if len(sys.argv) > 3:
        g3 = load_groups(sys.argv[3], 1704067200)
        stretch_table(g3, '3-year series from 2024, groups of about 72 blocks')
        level_table(g3, '3-year series from 2024')
        spike_lengths(g3, '3-year series from 2024')
        catalogue(g3, blocks, '3-year series from 2024', lo=10, peak_min=30, merge_days=1)
        allt = [(str(y), [y]) for y in range(2017, 2024)] + [('2017–2026', list(range(2017, 2027)))]
        recent = [('2024', [2024]), ('2025–2026', [2025, 2026])]
        for p in (50_000, 78_000):
            zone_table([('all-time', g, allt), ('72-block', g3, recent)], p)


if __name__ == '__main__':
    main()
