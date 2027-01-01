#!/usr/bin/env python3
"""Section 4 of docs/design-2026-12/FEE-TIMING.md: the fee monitor's levels, and two backtests.

usage: python3 -I monitor.py <blocks.csv> <stats.json> <fr_groups.json> [start_ts]
  stats.json:     /api/v1/statistics/all (mempool vsize per fee band, about 12-hourly)
  fr_groups.json: /api/v1/mining/blocks/fee-rates/all (the 72-block sustained level L72)

classify() and classify_servers() are the reference rule of section 4.2 (levels 0-4, on the
higher reading of the counted servers); Monitor its hysteresis; payment_exposure() the
per-payment alert of 4.2. The backtests:
  4a persistence: a 6-block median above X; is the median still above X about 10 h later?
     Both for every such chunk (a state) and for fresh crossings (the previous chunk at or
     below X).
  4b depth warning, the rule of 4.2: depth(X) >= N MvB while L6 <= X, L6 at block level;
     how often does a sustained rise above X begin within 48 h, counted by episode, with
     95% intervals, against two targets: A, two consecutive sampled chunks above X (block
     level); B, L72 > X on the all-time series with each group centred on its span.
"""
import bisect
import json
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import BANDS, chunks, load_blocks, load_groups, median, wilson
from regimes import runs, sliding_min

# Section 4.2: (level, name, next-block rate at or above, sustained 72-block level above).
# Level 4's L72 bound is the L of the lowest shown floor, 50,000 sat, unrounded:
# (50,000 - 330)/304 = 163.4 (review rev368b L2: the cautious choice; a factory with a higher
# shown floor reaches its own L later, and the per-payment alerts cover that). It is compared
# as payment_exposure() compares, strictly above and unrounded.
FLOOR_MIN = 50_000
L_FLOOR_MIN = (FLOOR_MIN - 330) / 304
LEVELS = ((4, 'extreme', 300, L_FLOOR_MIN), (3, 'spike', 100, 50), (2, 'high', 20, 20),
          (1, 'raised', 0, 0), (0, 'calm', 0, 0))
DROP_BLOCKS = 144  # the floor's recompute cadence (#355 D-claimfloor-5)


def classify(next_block, l72, depth_mvb_above_r, r):
    """Reference level rule for one set of readings. next_block: the projected next block's
    median (sat/vB); l72: the lowest block median over the last 72 blocks; depth_mvb_above_r:
    mempool vsize paying at least R, in MvB; r: the factory's prepaid rate R. Returns
    (level, name). Fed with classify_servers()'s maxima, never with one server's view."""
    for lvl, name, nb, sus in LEVELS[:3]:
        if next_block >= nb and (l72 > sus if lvl == 4 else l72 >= sus):
            return lvl, name
    if next_block > r or depth_mvb_above_r >= 3:
        return 1, 'raised'
    return 0, 'calm'


def classify_servers(readings, r):
    """Fail closed (review rev368b M3): each input is the higher reading of the counted
    servers (or the own node), as the floor takes its history (#355 D-claimfloor-6), so one
    lagging or misreporting server can never hold the level down. readings: one
    (next_block, l72, depth_mvb_above_r) per counted server, at least one."""
    nb = max(x[0] for x in readings)
    l72 = max(x[1] for x in readings)
    dep = max(x[2] for x in readings)
    return classify(nb, l72, dep, r)


class Monitor:
    """The hysteresis of 4.2: climb at the first tip where the maximum over the counted
    servers meets a higher level's entry conditions; drop one level only after DROP_BLOCKS
    consecutive blocks in which that maximum, so every server, stayed below the current
    level's entry conditions."""

    def __init__(self):
        self.level = 0
        self.below_since = None

    def update(self, height, readings, r):
        now = classify_servers(readings, r)[0]
        if now >= self.level:
            self.level, self.below_since = now, None
        elif self.below_since is None:
            self.below_since = height
        elif height - self.below_since >= DROP_BLOCKS:
            self.level -= 1
            self.below_since = height if now < self.level else None
        return self.level


def payment_exposure(p, l72, l6=None):
    """The member alert of section 4.2 for one pending payment of p sat, on CLAIM-SAFETY.md's
    ladder (D = 144). With the market held above the top rung, (p - 330)/152 = 2L, for
    D/2 = 72 blocks the payment can be lost whole. Below that the claim confirms, and pays
    at most 1.5 x the level x 152 vB, capped at p - 330 (CLAIM-SAFETY.md 4.3): about 75% of
    p - 330 at L = (p - 330)/304, and all of it from 4L/3 on (review rev368b M1). l6, if
    given, is the last 6 blocks' median: above 2L with L72 not yet there, it gives the early
    stage, before the 72 blocks complete (review rev368b L3). All levels are the maximum
    over the counted servers. Returns 'can be lost', 'may be lost if this lasts 12 hours',
    'claim burns most of it', or None."""
    if l72 > (p - 330) / 152:
        return 'can be lost'
    if l6 is not None and l6 > (p - 330) / 152:
        return 'may be lost if this lasts 12 hours'
    if l72 > (p - 330) / 304:
        return 'claim burns most of it'
    return None


def persistence(blocks):
    """Two measures (review rev368a M2). State: every chunk whose last 6 blocks' median is
    above X (long regimes included). Fresh crossing: the previous sampled chunk's median was
    at or below X and this chunk's last 6 are above X, the moment a rise is first seen."""
    ch = chunks(blocks)
    print('| X (sat/vB) | state: chunks with last-6 median > X | still > X one sample later (about 10 h) | about 20 h later | '
          'fresh crossings | still > X about 10 h later (95% interval) | about 20 h later | base rate of > X |')
    print('|---|---|---|---|---|---|---|---|')
    for X in (5, 10, 20, 50, 100, 300):
        trig = keep1 = keep2 = base = 0
        ftrig = fkeep1 = fkeep2 = 0
        for i, c in enumerate(ch[:-2]):
            m6 = median([b['med'] for b in c[-6:]])
            nxt = median([b['med'] for b in ch[i + 1]])
            nx2 = median([b['med'] for b in ch[i + 2]])
            base += nxt > X
            if m6 > X:
                trig += 1
                keep1 += nxt > X
                keep2 += nx2 > X
                if i > 0 and median([b['med'] for b in ch[i - 1]]) <= X:
                    ftrig += 1
                    fkeep1 += nxt > X
                    fkeep2 += nx2 > X
        n = len(ch) - 2
        lo, hi = wilson(fkeep1, ftrig)
        print(f'| {X} | {trig:,} | {100 * keep1 / max(1, trig):.0f}% | {100 * keep2 / max(1, trig):.0f}% | '
              f'{ftrig:,} | {100 * fkeep1 / max(1, ftrig):.0f}% ({lo:.0f}–{hi:.0f}%) | {100 * fkeep2 / max(1, ftrig):.0f}% | {100 * base / n:.1f}% |')
    print()


def last6(blocks, bts, t, stale=3600):
    """L6 at time t from the block-level sample: the median of the last 6 sampled blocks at or
    before t, if they are consecutive heights and the newest is at most `stale` seconds old;
    else None (that reading is not observed at block level)."""
    i = bisect.bisect_right(bts, t)
    if i < 6:
        return None
    v = blocks[i - 6:i]
    if t - v[-1]['ts'] > stale or v[-1]['height'] - v[0]['height'] != 5:
        return None
    return median([b['med'] for b in v])


def rises_blocks(blocks, X):
    """Target A, block level: start times of sustained rises above X, a sampled chunk whose
    median is above X followed by the next sampled chunk (about 10 h later, none missing)
    also above X, after a chunk at or below X."""
    ch = chunks(blocks)
    cm = [(c[0]['ts'], median([b['med'] for b in c])) for c in ch]
    out = []
    for i in range(1, len(cm) - 1):
        if cm[i][1] > X and cm[i + 1][1] > X and cm[i - 1][1] <= X and cm[i + 1][0] - cm[i][0] < 15 * 3600:
            out.append(cm[i][0])
    return out


def rises_groups(g, X):
    """Target B: start times of stretches with L72 > X on the all-time series, each group's
    value centred on the blocks it averages (common.load_groups(centred=True))."""
    ts_g = [x[1] for x in g]
    l72 = sliding_min([x[4] for x in g], 72)
    return [ts_g[a] for a, b in runs(l72, lambda v: v > X)]


def episodes(ts, gap=48 * 3600):
    """Merge sorted times closer than `gap` into episodes; returns each episode's first time."""
    out, last = [], None
    for t in ts:
        if last is None or t - last > gap:
            out.append(t)
        last = t
    return out


def depth_warning(stats, blocks, g):
    """The rule of section 4.2 (review rev368a M1): W(X) when depth(X) >= N MvB while L6 <= X,
    with L6 taken at block level at the reading (readings with no sampled block in the hour
    before are not observed, about two in three). Hit: a sustained rise above X begins within
    48 h. Counted by episode (warnings less than 48 h apart are one), with 95% intervals."""
    pts = sorted(((x['added'], x['vsizes']) for x in stats), key=lambda p: p[0])
    bts = [b['ts'] for b in blocks]
    obs = [(t, vs, last6(blocks, bts, t)) for t, vs in pts]
    obs = [o for o in obs if o[2] is not None]
    print(f'<!-- {len(pts):,} mempool readings, {len(obs):,} with a sampled block in the hour before -->\n')
    print('| X (sat/vB) | target | depth above X at least | fresh readings (L6 <= X) | episodes | episodes followed by a rise within 48 h (95% interval) | base rate, all fresh readings (95% interval) | rises | rises with a fresh observed reading in the 24 h before | of those, warned |')
    print('|---|---|---|---|---|---|---|---|---|---|')
    for X in (10, 20, 50, 100):
        bi = BANDS.index(X)
        fresh = [(t, vs) for t, vs, l6 in obs if l6 <= X]
        for tname, starts in (('A blocks', rises_blocks(blocks, X)), ('B L72', rises_groups(g, X))):
            def hit(t):
                j = bisect.bisect_right(starts, t)
                return j < len(starts) and starts[j] <= t + 48 * 3600
            bk = sum(hit(t) for t, vs in fresh)
            blo, bhi = wilson(bk, len(fresh))
            ft = [t for t, vs in fresh]
            seen = [s for s in starts if any(s - 24 * 3600 <= t < s for t in ft[bisect.bisect_left(ft, s - 24 * 3600):bisect.bisect_left(ft, s)])]
            for n_mvb in (1, 3):
                warn = [t for t, vs in fresh if sum(vs[bi:]) >= n_mvb * 1e6]
                ep = episodes(warn)
                k = sum(hit(t) for t in ep)
                lo, hi = wilson(k, len(ep))
                warned = 0
                for s in seen:
                    j = bisect.bisect_left(warn, s - 24 * 3600)
                    warned += j < len(warn) and warn[j] < s
                prec = f'{k}/{len(ep)} = {100 * k / len(ep):.0f}% ({lo:.0f}–{hi:.0f}%)' if ep else '—'
                print(f'| {X} | {tname} | {n_mvb} MvB | {len(warn)} | {len(ep)} | {prec} | {100 * bk / max(1, len(fresh)):.1f}% ({blo:.1f}–{bhi:.1f}%) of {len(fresh):,} | '
                      f'{len(starts)} | {len(seen)} | {warned} |')
    print()


def main():
    start = int(sys.argv[4]) if len(sys.argv) > 4 else 1483228800
    blocks = load_blocks(sys.argv[1], start)
    stats = [x for x in json.load(open(sys.argv[2])) if x['added'] >= start and len(x['vsizes']) == len(BANDS)]
    g = load_groups(sys.argv[3], start, centred=True)
    print('### 4a. Does a rise persist?\n')
    persistence(blocks)
    print('### 4b. Does mempool depth warn of a sustained stretch?\n')
    depth_warning(stats, blocks, g)
    print('### classify() spot checks\n')
    for args in ((1, 1, 0.2, 2), (4, 3, 4, 2), (25, 21, 30, 5), (150, 60, 80, 5), (400, 163, 200, 5),
                 (400, 164, 200, 5), (400, 170, 200, 5)):
        print(f'- next block {args[0]}, L72 {args[1]}, depth above R {args[2]} MvB, R {args[3]}: level {classify(*args)}')
    print(f'- two servers, one lagging: (400, 170, 200) and (30, 25, 5), R 5: level {classify_servers(((400, 170, 200), (30, 25, 5)), 5)}')
    m = Monitor()
    hi, lo = ((400, 170, 200), (30, 25, 5)), ((30, 25, 5), (30, 25, 5))
    trace = [(h, m.update(h, hi if h < 10 else (hi[1:] + hi[:1] if h < 20 else lo), 5)) for h in range(0, 600)]
    seen = [trace[0]] + [trace[i] for i in range(1, len(trace)) if trace[i][1] != trace[i - 1][1]]
    print('- Monitor, one server at level 4 until height 19 (the two swap at height 10), then both at level 2: '
          + ', '.join(f'level {lv} from height {h}' for h, lv in seen))
    for p, l72, l6 in ((50_000, 150, None), (50_000, 170, None), (50_000, 200, 330), (50_000, 330, None),
                       (78_000, 330, None), (78_000, 520, None)):
        print(f'- payment {p:,} sat, L72 {l72}' + (f', L6 {l6}' if l6 else '') + f': {payment_exposure(p, l72, l6)}')

if __name__ == '__main__':
    main()
