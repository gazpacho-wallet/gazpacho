#!/usr/bin/env python3
"""Section 4 of docs/design-2026-12/FEE-TIMING.md: the fee monitor's levels, and two backtests.

usage: python3 -I monitor.py <blocks.csv> <stats.json> <fr_groups.json> [start_ts]
  stats.json:     /api/v1/statistics/all (mempool vsize per fee band, about 12-hourly)
  fr_groups.json: /api/v1/mining/blocks/fee-rates/all (the 72-block sustained level L72)

classify() is the reference rule of section 4.2 (levels 0-4). The backtests:
  4a persistence: a 6-block median above X; is the median still above X about 10 h later?
  4b depth warning: mempool depth above X of at least N MvB; how often does a 72-block
     stretch above X (the floor's L72) begin within 48 h, and how many such stretches
     had a warning in the 24 h before they began?
"""
import bisect
import json
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import BANDS, chunks, load_blocks, load_groups, median
from regimes import runs, sliding_min

# Section 4.2: (level, name, next-block rate at or above, sustained 72-block level at or above)
LEVELS = ((4, 'extreme', 300, 163), (3, 'spike', 100, 50), (2, 'high', 20, 20),
          (1, 'raised', 0, 0), (0, 'calm', 0, 0))


def classify(next_block, l72, depth_mvb_above_r, r):
    """Reference level rule. next_block: the projected next block's median (sat/vB);
    l72: the lowest block median over the last 72 blocks; depth_mvb_above_r: mempool vsize
    paying at least R, in MvB; r: the factory's prepaid rate R. Returns (level, name)."""
    for lvl, name, nb, sus in LEVELS[:3]:
        if next_block >= nb and l72 >= sus:
            return lvl, name
    if next_block > r or depth_mvb_above_r >= 3:
        return 1, 'raised'
    return 0, 'calm'


def persistence(blocks):
    ch = chunks(blocks)
    print('| X (sat/vB) | chunks with last-6 median > X | still > X one sample later (about 10 h) | base rate of > X | still > X two samples later (about 20 h) |')
    print('|---|---|---|---|---|')
    for X in (5, 10, 20, 50, 100, 300):
        trig = keep1 = keep2 = 0
        base = 0
        for i, c in enumerate(ch[:-2]):
            m6 = median([b['med'] for b in c[-6:]])
            nxt = median([b['med'] for b in ch[i + 1]])
            nx2 = median([b['med'] for b in ch[i + 2]])
            base += nxt > X
            if m6 > X:
                trig += 1
                keep1 += nxt > X
                keep2 += nx2 > X
        n = len(ch) - 2
        print(f'| {X} | {trig:,} | {100 * keep1 / max(1, trig):.0f}% | {100 * base / n:.1f}% | {100 * keep2 / max(1, trig):.0f}% |')
    print()


def depth_warning(stats, g):
    """Only fresh readings count: the block median at the reading is at or below X (not
    already in a stretch). Readings are 12-hourly, so leads finer than 12 h are not seen."""
    pts = sorted(((x['added'], x['vsizes']) for x in stats), key=lambda p: p[0])
    ts_g = [x[1] for x in g]
    p50 = [x[4] for x in g]
    l72 = sliding_min(p50, 72)

    def now(t):
        return p50[min(len(p50) - 1, bisect.bisect_left(ts_g, t))]
    print('| X (sat/vB) | depth above X at least | fresh readings (median still at or below X) | followed by an L72 > X stretch within 48 h | L72 > X stretches | warned by a fresh reading in the 24 h before |')
    print('|---|---|---|---|---|---|')
    for X in (10, 20, 50, 100):
        starts = [ts_g[a] for a, b in runs(l72, lambda v: v > X)]
        bi = BANDS.index(X)
        for n_mvb in (1, 3, 10):
            warn = [t for t, vs in pts if sum(vs[bi:]) >= n_mvb * 1e6 and now(t) <= X]
            hit = 0
            for t in warn:
                j = bisect.bisect_left(ts_g, t)
                k = bisect.bisect_right(ts_g, t + 48 * 3600)
                hit += any(v > X for v in l72[j:min(k, len(l72))])
            warned = 0
            for s in starts:
                j = bisect.bisect_left(warn, s - 24 * 3600)
                warned += j < len(warn) and warn[j] <= s
            prec = f'{100 * hit / len(warn):.0f}%' if warn else '—'
            print(f'| {X} | {n_mvb} MvB | {len(warn):,} | {prec} | {len(starts)} | {warned} ({100 * warned / max(1, len(starts)):.0f}%) |')
    # base rate: any reading with the median at or below X, followed by a stretch within 48 h
    print()
    print('| X | base rate: any calm reading followed by an L72 > X stretch within 48 h |')
    print('|---|---|')
    for X in (10, 20, 50, 100):
        calm = [t for t, vs in pts if now(t) <= X]
        hit = 0
        for t in calm:
            j = bisect.bisect_left(ts_g, t)
            k = bisect.bisect_right(ts_g, t + 48 * 3600)
            hit += any(v > X for v in l72[j:min(k, len(l72))])
        print(f'| {X} | {100 * hit / max(1, len(calm)):.1f}% of {len(calm):,} |')
    print()


def main():
    start = int(sys.argv[4]) if len(sys.argv) > 4 else 1483228800
    blocks = load_blocks(sys.argv[1], start)
    stats = [x for x in json.load(open(sys.argv[2])) if x['added'] >= start and len(x['vsizes']) == len(BANDS)]
    g = load_groups(sys.argv[3], start)
    print('### 4a. Does a rise persist?\n')
    persistence(blocks)
    print('### 4b. Does mempool depth warn of a sustained stretch?\n')
    print(f'<!-- {len(stats)} mempool readings -->\n')
    depth_warning(stats, g)
    print('### classify() spot checks\n')
    for args in ((1, 1, 0.2, 2), (4, 3, 4, 2), (25, 21, 30, 5), (150, 60, 80, 5), (400, 170, 200, 5)):
        print(f'- next block {args[0]}, L72 {args[1]}, depth above R {args[2]} MvB, R {args[3]}: level {classify(*args)}')


if __name__ == '__main__':
    main()
