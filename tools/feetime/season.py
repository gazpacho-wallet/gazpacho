#!/usr/bin/env python3
"""Section 3 of docs/design-2026-12/FEE-TIMING.md: weekly and daily patterns.

usage: python3 -I season.py <blocks.csv> [first_year] [last_year]

Each sampled block's median fee rate is divided by a local reference, the median of
the sampled block medians within 3.5 days either side (so trends and spikes do not
masquerade as a weekly pattern). The hour-of-week profile is the geometric mean of
that ratio per cell (log ratio clipped to +-3), as a percentage above or below the
week's typical rate. Prints:
  3a  day x hour heatmap (ET and UTC), all years pooled
  3b  per-year summary: weekend, overnight, Sunday 02 ET, cheapest 4-hour slot,
      and the correlation of the year's profile with the other years'
  3c  spike onsets by day and 6-hour block (ET), with a chi-square against uniform
  3d  the saving from scheduling a routine action into a cheap slot (slot chosen on
      the other years only), as a share and in sat for a 625-vB tree path
"""
import bisect
import math
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from collections import defaultdict
from common import chunks, dt_et, dt_utc, load_blocks, median, year_of

DAYS = ('Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun')
HALF_WIN = int(3.5 * 86400)


def with_ratio(blocks):
    blocks = sorted(blocks, key=lambda b: b['ts'])
    ts = [b['ts'] for b in blocks]
    # local reference: median of medians within +-3.5 days (sampled blocks), computed on a grid
    ref_cache = {}
    out = []
    for b in blocks:
        key = b['ts'] // 21600
        if key not in ref_cache:
            c = key * 21600 + 10800
            i0, i1 = bisect.bisect_left(ts, c - HALF_WIN), bisect.bisect_right(ts, c + HALF_WIN)
            ref_cache[key] = median([blocks[i]['med'] for i in range(i0, i1)])
        ref = ref_cache[key]
        if not ref > 0:  # also skips NaN
            continue
        r = b['med'] / ref
        e, u = dt_et(b['ts']), dt_utc(b['ts'])
        out.append(dict(b, ratio=r, lr=max(-3.0, min(3.0, math.log(r))), ref=ref,
                        et=(e.weekday(), e.hour), utc=(u.weekday(), u.hour), year=year_of(b['ts'])))
    return out


def profile(rows, key):
    cells = defaultdict(list)
    for r in rows:
        cells[r[key]].append(r['lr'])
    return {c: math.exp(sum(v) / len(v)) - 1 for c, v in cells.items()}


def heatmap(rows, key, label):
    p = profile(rows, key)
    # centre on the week: the average hour of the week reads 0
    mu = sum(math.log(1 + v) for v in p.values()) / len(p)
    p = {c: math.exp(math.log(1 + v) - mu) - 1 for c, v in p.items()}
    print(f'**{label}**: each hour\'s typical rate against the week\'s average hour, after dividing by the local 7-day median (%; negative is cheaper)\n')
    print('| Day | ' + ' | '.join(f'{h:02d}' for h in range(24)) + ' |')
    print('|---|' + '---|' * 24)
    for d in range(7):
        print(f'| {DAYS[d]} | ' + ' | '.join(f'{100 * p.get((d, h), float("nan")):+.0f}' for h in range(24)) + ' |')
    print()
    return p


def corr(a, b):
    ks = [k for k in a if k in b]
    xa, xb = [a[k] for k in ks], [b[k] for k in ks]
    ma, mb = sum(xa) / len(xa), sum(xb) / len(xb)
    num = sum((x - ma) * (y - mb) for x, y in zip(xa, xb))
    den = math.sqrt(sum((x - ma) ** 2 for x in xa) * sum((y - mb) ** 2 for y in xb))
    return num / den if den else float('nan')


def group_ratio(rows, pred):
    a = [r['lr'] for r in rows if pred(r)]
    b = [r['lr'] for r in rows if not pred(r)]
    return math.exp(sum(a) / len(a) - sum(b) / len(b)) - 1 if a and b else float('nan')


def slot_of(r, key, width=4):
    d, h = r[key]
    return d * 24 + h  # hour of week


def best_slot(rows, key, width=4):
    """Cheapest `width`-hour window of the week (cyclic), by mean ratio."""
    s = defaultdict(list)
    for r in rows:
        s[slot_of(r, key)].append(r['ratio'])
    m = {h: sum(v) / len(v) for h, v in s.items()}
    best = min(range(168), key=lambda h0: sum(m.get((h0 + i) % 168, 9) for i in range(width)))
    return best


def in_slot(r, key, h0, width=4):
    return (slot_of(r, key) - h0) % 168 < width


def per_year(rows):
    years = sorted({r['year'] for r in rows})
    prof = {y: profile([r for r in rows if r['year'] == y], 'et') for y in years}
    print('| Year | blocks | weekend (Sat+Sun ET) vs weekdays | 00-06 ET vs rest | Sun 00-04 ET vs rest | cheapest 4 h (ET, this year) | its discount | profile correlation with other years |')
    print('|---|---|---|---|---|---|---|---|')
    for y in years:
        ry = [r for r in rows if r['year'] == y]
        others = profile([r for r in rows if r['year'] != y], 'et')
        h0 = best_slot(ry, 'et')
        disc = group_ratio(ry, lambda r: in_slot(r, 'et', h0))
        print(f"| {y} | {len(ry):,} | {100 * group_ratio(ry, lambda r: r['et'][0] >= 5):+.1f}% | "
              f"{100 * group_ratio(ry, lambda r: r['et'][1] < 6):+.1f}% | "
              f"{100 * group_ratio(ry, lambda r: r['et'][0] == 6 and r['et'][1] < 4):+.1f}% | "
              f"{DAYS[h0 // 24]} {h0 % 24:02d}-{(h0 % 24 + 4) % 24:02d} | {100 * disc:+.1f}% | {corr(prof[y], others):.2f} |")
    print()


def onsets(rows_all, blocks):
    """Spike onsets on chunk medians: chunk median >= 2x the prior 7 days' chunk median and >= 10."""
    ch = chunks(blocks)
    cm = [(c[0]['ts'], median([b['med'] for b in c]), c) for c in ch]
    tss = [x[0] for x in cm]
    raw, held = [], {2: [], 3: []}
    prev_hot = False
    for i, (t, m, c) in enumerate(cm):
        j0 = bisect.bisect_left(tss, t - 7 * 86400)
        hist = [x[1] for x in cm[j0:i]]
        if len(hist) < 8:
            continue
        ref = median(hist)
        hot = m >= 2 * ref and m >= 10
        if hot and not prev_hot:
            # first block of the chunk at or above 2x ref
            fb = next((b for b in c if b['med'] >= 2 * ref), c[0])
            raw.append(fb['ts'])
            # persisting onsets (review rev368a M4): the next one or two sampled chunks
            # (about 10 and 20 h on) still at or above 2x the same reference
            nxt = [x[1] >= 2 * ref for x in cm[i + 1:i + 3]]
            if len(nxt) >= 1 and nxt[0]:
                held[2].append(fb['ts'])
            if len(nxt) == 2 and all(nxt):
                held[3].append(fb['ts'])
        prev_hot = hot
    gaps = sorted(cm[i + 1][0] - cm[i][0] for i in range(len(cm) - 1))
    print(f'Raw onsets (one chunk at least twice the previous 7 days\' median and at least 10 sat/vB, after a calm chunk): {len(raw)}; '
          f'still at 2x one sample later (about 10 h): {len(held[2])}; and two samples later (about 20 h): {len(held[3])}. '
          f'Sampled chunks start a median {median(gaps) / 3600:.1f} h apart, so an onset is logged up to about '
          f'{(median(gaps) - 15 * 600) / 3600:.1f} h after it began.\n')
    for label, found in (('raw onsets', raw), ('onsets held for 3 chunks (the definition used in 3.3)', held[3])):
        onset_table(found, label)
    clustered(held[3])
    return held[3]


def clustered(found):
    """Onsets are not independent (review rev368b L4): merge held onsets less than g days
    apart into one episode, timed at its first onset, and test the weekday-working-hours
    share (60 of 168 hours) against uniform on episodes."""
    p = 60 / 168
    print('| Onsets merged when less than | episodes | Mon-Fri 06-18 ET | share | z against 36% | Sunday |')
    print('|---|---|---|---|---|---|')
    for gd in (0, 3, 7, 14):
        ep, last = [], None
        for t in sorted(found):
            if last is None or t - last >= gd * 86400:
                ep.append(t)
            last = t
        n = len(ep)
        wk = sum(1 for t in ep if dt_et(t).weekday() < 5 and 6 <= dt_et(t).hour < 18)
        sun = sum(1 for t in ep if dt_et(t).weekday() == 6)
        z = (wk - n * p) / math.sqrt(n * p * (1 - p)) if n else 0.0
        print(f'| {gd} days | {n} | {wk} | {100 * wk / max(1, n):.0f}% | {z:.1f} | {sun} |')
    print()


def onset_table(found, label):
    cnt = defaultdict(int)
    for t in found:
        e = dt_et(t)
        cnt[(e.weekday(), e.hour // 6)] += 1
    n = len(found)
    wk = sum(1 for t in found if dt_et(t).weekday() < 5 and 6 <= dt_et(t).hour < 18)
    sun = sum(1 for t in found if dt_et(t).weekday() == 6)
    print(f'**{label}**: {n}; Monday to Friday 06-18 ET {wk} ({100 * wk / max(1, n):.0f}%; 60 of the week\'s 168 hours, 36%); Sunday {sun} ({100 * sun / max(1, n):.1f}%).\n')
    print('| Day (ET) | 00-06 | 06-12 | 12-18 | 18-24 | total |')
    print('|---|---|---|---|---|---|')
    exp = n / 28 if n else 0
    chi = 0.0
    for d in range(7):
        row = [cnt[(d, k)] for k in range(4)]
        chi += sum((x - exp) ** 2 / exp for x in row) if exp else 0
        print(f'| {DAYS[d]} | ' + ' | '.join(str(x) for x in row) + f' | {sum(row)} |')
    print(f'\nChi-square against uniform over 28 cells: {chi:.1f} on 27 degrees of freedom '
          f'(5% critical value 40.1).\n')
    dd = defaultdict(int)
    for t in found:
        dd[dt_et(t).weekday()] += 1
    chid = sum((dd[d] - n / 7) ** 2 / (n / 7) for d in range(7)) if n else 0
    print(f'By day only: chi-square {chid:.1f} on 6 degrees of freedom (5% critical value 12.6).\n')


def savings(rows):
    """Leave-one-year-out: pick the cheapest 4-hour weekly slot (ET) on the other years,
    and the cheapest 6-hour daily window, then measure this year's mean cost there
    against the year's mean cost at a random time."""
    years = sorted({r['year'] for r in rows})
    print('| Year | mean median rate, any time | weekly slot (from other years) | its mean | saving | daily window 6 h (from other years) | its mean | saving | fixed 22-04 ET saving | sat saved per 625-vB path, weekly slot | fixed 03-09 UTC saving |')
    print('|---|---|---|---|---|---|---|---|---|---|---|')
    tot = []
    for y in years:
        ry = [r for r in rows if r['year'] == y]
        ro = [r for r in rows if r['year'] != y]
        h0 = best_slot(ro, 'et')
        hs = defaultdict(list)
        for r in ro:
            hs[r['et'][1]].append(r['ratio'])
        hm = {h: sum(v) / len(v) for h, v in hs.items()}
        d0 = min(range(24), key=lambda a: sum(hm[(a + i) % 24] for i in range(6)))
        mean_all = sum(r['med'] for r in ry) / len(ry)
        sl = [r['med'] for r in ry if in_slot(r, 'et', h0)]
        dl = [r['med'] for r in ry if (r['et'][1] - d0) % 24 < 6]
        fl = [r['med'] for r in ry if r['et'][1] >= 22 or r['et'][1] < 4]
        # the same window as UTC 03-09 (review rev368b L7)
        ul = [r['med'] for r in ry if 3 <= r['utc'][1] < 9]
        ms, md, mf, mu = sum(sl) / len(sl), sum(dl) / len(dl), sum(fl) / len(fl), sum(ul) / len(ul)
        tot.append((y, mean_all, ms, md))
        print(f'| {y} | {mean_all:.2f} | {DAYS[h0 // 24]} {h0 % 24:02d}-{(h0 % 24 + 4) % 24:02d} | {ms:.2f} | {100 * (1 - ms / mean_all):+.1f}% | '
              f'{d0:02d}-{(d0 + 6) % 24:02d} | {md:.2f} | {100 * (1 - md / mean_all):+.1f}% | {100 * (1 - mf / mean_all):+.1f}% | {625 * (mean_all - ms):,.0f} | {100 * (1 - mu / mean_all):+.1f}% |')
    print()


def below_r(rows):
    """Share of blocks whose median is at or below R: any time, Sun 00-04 ET, daily 22-04 ET.
    A payout pre-signed at R confirms with no top-up only in such blocks."""
    years = sorted({r['year'] for r in rows})
    print('| Year | R | any time | Sun 00-04 ET | every night 22-04 ET | weekdays 09-17 ET |')
    print('|---|---|---|---|---|---|')
    for y in years:
        ry = [r for r in rows if r['year'] == y]
        for R in (2, 5):
            def sh(pred):
                v = [r for r in ry if pred(r)]
                return 100 * sum(r['med'] <= R for r in v) / max(1, len(v))
            print(f"| {y} | {R} | {sh(lambda r: True):.0f}% | {sh(lambda r: r['et'][0] == 6 and r['et'][1] < 4):.0f}% | "
                  f"{sh(lambda r: r['et'][1] >= 22 or r['et'][1] < 4):.0f}% | {sh(lambda r: r['et'][0] < 5 and 9 <= r['et'][1] < 17):.0f}% |")
    print()


def aim(blocks, n=4320):
    """How far from n x 10 minutes the chain's clock runs over n blocks: the spread of an end
    date E set n blocks ahead (Poisson alone: sqrt(n) x 10 min)."""
    by_h = {b['height']: b['ts'] for b in blocks}
    hs = sorted(by_h)
    by = {}
    for h in hs[::15]:
        if h + n in by_h:
            by.setdefault(year_of(by_h[h]), []).append((by_h[h + n] - by_h[h] - n * 600) / 3600)
    print(f'Poisson spread alone: +-{math.sqrt(n) * 600 / 3600:.1f} h (one standard deviation) over {n} blocks.\n')
    print('| Year E was set | spans | median error (h; negative = early) | 10th to 90th percentile (h) |')
    print('|---|---|---|---|')
    for y in sorted(by):
        v = sorted(by[y])
        print(f'| {y} | {len(v)} | {median(v):+.1f} | {v[len(v) // 10]:+.1f} to {v[9 * len(v) // 10]:+.1f} |')
    print()


def main():
    blocks = load_blocks(sys.argv[1])
    y0 = int(sys.argv[2]) if len(sys.argv) > 2 else 2017
    y1 = int(sys.argv[3]) if len(sys.argv) > 3 else 2100
    blocks = [b for b in blocks if y0 <= year_of(b['ts']) <= y1]
    rows = with_ratio(blocks)
    print(f'<!-- {len(rows)} sampled blocks, {y0}..{y1} -->\n')
    print('### 3a. Hour-of-week heatmaps\n')
    heatmap(rows, 'et', 'US Eastern time (with daylight saving), all years pooled')
    heatmap(rows, 'utc', 'UTC, all years pooled')
    heatmap([r for r in rows if r['year'] >= 2024], 'et', 'US Eastern time, 2024-2026')
    print('### 3b. Is it real, how big, is it stable?\n')
    per_year(rows)
    print('### 3c. When spikes start\n')
    onsets(rows, blocks)
    print('### 3d. What scheduling saves\n')
    savings(rows)
    print('### 3e. Blocks a payout pre-signed at R gets into with no top-up\n')
    below_r(rows)
    print('### 3f. How precisely an end date 30 days ahead can be aimed\n')
    aim(blocks)


if __name__ == '__main__':
    main()
