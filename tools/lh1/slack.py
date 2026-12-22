#!/usr/bin/env python3
"""LH-1 study (docs/design-2026-12/LH1-STUDY.md, 3.1d): how often an honest host's
to_local sweep misses its slack, by fee policy and by year.

Usage: python3 -I tools/lh1/slack.py <feeseries.csv>

The input is #369's tools/cover10/feeseries.csv (mempool.space group medians, avgFee_50:
the "all" series up to 2023, the 72-block "3y" series from 2024), only read. Each group is
repeated per block up to the next group (as tools/cover10/model.py expand()). Group medians
are crude in both directions (FEE-TIMING.md 5). Standard library only.

A host whose sweep pays at most X sat/vB misses a window of N blocks starting at height i
when every block in [i, i + N) has a median above X. An uncapped host whose sweep may spend
up to V - 330 of a to_local worth V on a 146-vB sweep has X = (V - 330) / 146.
"""
import csv
import sys
import time
from collections import deque

SWEEP_VB = 146
DUST = 330


def expand(d, gapcap=400):
    v, yr = [], []
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, b['avgHeight'] - a['avgHeight']))
        v.extend([a['avgFee_50']] * g)
        yr.extend([time.gmtime(a['timestamp']).tm_year] * g)
    return v, yr


def load(path):
    rows = {'all': [], '3y': []}
    with open(path) as f:
        for r in csv.DictReader(line for line in f if not line.startswith('#')):
            rows[r['series']].append({k: int(r[k]) for k in ('avgHeight', 'timestamp', 'avgFee_50')})
    a, ay = expand(rows['all'])
    b, by = expand(rows['3y'])
    v = [x for x, y in zip(a, ay) if 2017 <= y < 2024] + [x for x, y in zip(b, by) if y >= 2024]
    yr = [y for y in ay if 2017 <= y < 2024] + [y for y in by if y >= 2024]
    return v, yr


def window_min(v, n):
    out, dq = [], deque()
    for i, x in enumerate(v):
        while dq and v[dq[-1]] >= x:
            dq.pop()
        dq.append(i)
        if dq[0] <= i - n:
            dq.popleft()
        if i >= n - 1:
            out.append(v[dq[0]])
    return out  # out[i] = min of v[i .. i + n)


def pct(xs, q):
    s = sorted(xs)
    return s[min(len(s) - 1, int(q * len(s)))]


def main(path):
    v, yr = load(path)
    groups = [('2017-26', range(2017, 2027)), ('2019-26', range(2019, 2027)), ('2024-26', range(2024, 2027))]
    years = sorted(set(yr))
    for n in (55, 17):
        m = window_min(v, n)
        ys = yr[:len(m)]
        print(f'\n== slack N = {n} blocks: share of start heights where the sweep misses ==')
        caps = [('cap 50', 50), ('cap 100', 100), ('cap 300', 300)]
        for V in (15000, 50000, 100000):
            caps.append((f'V={V} uncapped (X={(V - DUST) / SWEEP_VB:.0f})', (V - DUST) / SWEEP_VB))
        print('policy | ' + ' | '.join(g for g, _ in groups) + ' | ' + ' | '.join(str(y) for y in years))
        for name, x in caps:
            cells = []
            for _, rg in groups:
                sel = [mm for mm, y in zip(m, ys) if y in rg]
                cells.append(f'{100 * sum(1 for mm in sel if mm > x) / len(sel):.2f}%')
            for y in years:
                sel = [mm for mm, yy in zip(m, ys) if yy == y]
                cells.append(f'{100 * sum(1 for mm in sel if mm > x) / len(sel):.2f}%' if sel else '-')
            print(name + ' | ' + ' | '.join(cells))
        print(f'\n== N = {n}: the fee an uncapped host pays for a 146-vB sweep at the cheapest block of its window (sat) ==')
        print('year | median | p90 | p99 | max')
        for y in years:
            sel = [mm * SWEEP_VB for mm, yy in zip(m, ys) if yy == y]
            if sel:
                print(f'{y} | {pct(sel, .5)} | {pct(sel, .9)} | {pct(sel, .99)} | {max(sel)}')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
