"""Shared loaders for tools/feetime (docs/design-2026-12/FEE-TIMING.md).

All inputs are saved copies of mempool.space public data (unverified input, read only):
  - groups: /api/v1/mining/blocks/fee-rates/{all,3y,3m,...} (block groups' average percentiles)
  - blocks: fetch_blocks.py's CSV (block-level median and fee range, sampled chunks)
  - stats:  /api/v1/statistics/{all,4y,...} (mempool vsize per fee band over time)
Pure Python (no numpy), so it runs on a bare python3 -I.
"""
import csv
import json
import math
import time
from datetime import datetime, timezone
from zoneinfo import ZoneInfo

ET = ZoneInfo('America/New_York')
UTC = timezone.utc
THRESHOLDS = (5, 10, 20, 50, 100, 300)
# mempool.space's fee bands for /statistics vsizes (sat/vB, lower edge of each band)
BANDS = (0, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 30, 40, 50, 60, 70, 80, 90, 100, 125, 150, 175,
         200, 250, 300, 350, 400, 500, 600, 700, 800, 900, 1000, 1200, 1400, 1600, 1800, 2000)


def _num(x):
    if isinstance(x, bool) or not isinstance(x, (int, float)):
        raise ValueError('bad number')
    return x


def load_groups(path, start_ts=None, gapcap=400, centred=False):
    """Per-block expansion of a fee-rates series, as tools/claimsafe/market.py's load().

    Returns a list of (height, ts, p10, p25, p50): each group repeated over the blocks
    up to the next group, with the timestamp interpolated linearly between groups.
    A group's value is the average over blocks on both sides of its avgHeight, so this
    expansion lags real time by about half a group (about 12 h on the all-time series).
    centred=True shifts each group's span back by half the gap to the next group, so a
    value sits on the blocks it averages (used where the time base matters: monitor.py 4b).
    """
    d = json.load(open(path))
    d = [x for x in d if start_ts is None or _num(x['timestamp']) >= start_ts]
    out = []
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, _num(b['avgHeight']) - _num(a['avgHeight'])))
        dt = (_num(b['timestamp']) - _num(a['timestamp'])) / g
        off = g // 2 if centred else 0
        for i in range(g):
            out.append((a['avgHeight'] + i - off, a['timestamp'] + (i - off) * dt,
                        _num(a['avgFee_10']), _num(a['avgFee_25']), _num(a['avgFee_50'])))
    x = d[-1]
    out.append((x['avgHeight'], x['timestamp'], x['avgFee_10'], x['avgFee_25'], x['avgFee_50']))
    return out


def load_blocks(path, start_ts=None, end_ts=None):
    """fetch_blocks.py's CSV -> list of dicts (height, ts, med, p10, p25, p50, p75, p90), by height."""
    rows = {}
    with open(path) as f:
        for r in csv.reader(f):
            if not r or not r[0].isdigit():
                continue
            h, ts = int(r[0]), int(r[1])
            if (start_ts and ts < start_ts) or (end_ts and ts >= end_ts):
                continue
            v = [float(x) for x in r[2:10]]
            # med: the fee range's 50th percentile (it keeps decimals in many blocks), else
            # medianFee; floored at 0.1 sat/vB, the relay floor, because the source rounds
            # sub-1 rates to 0 in part of 2025-2026
            med = max(v[4] if v[4] > 0 else v[0], 0.1)
            rows[h] = dict(height=h, ts=ts, med=med, p10=v[2], p25=v[3], p50=v[4], p75=v[5], p90=v[6])
    return [rows[h] for h in sorted(rows)]


def chunks(blocks):
    """Group sampled blocks into their 15-block chunks (consecutive heights)."""
    out, cur = [], []
    for b in blocks:
        if cur and b['height'] != cur[-1]['height'] + 1:
            out.append(cur)
            cur = []
        cur.append(b)
    if cur:
        out.append(cur)
    return out


def median(xs):
    s = sorted(xs)
    n = len(s)
    if not n:
        return float('nan')
    return s[n // 2] if n % 2 else (s[n // 2 - 1] + s[n // 2]) / 2


def quantile(xs, q):
    s = sorted(xs)
    if not s:
        return float('nan')
    i = min(len(s) - 1, max(0, int(round(q * (len(s) - 1)))))
    return s[i]


def wilson(k, n, z=1.96):
    """95% Wilson score interval for k successes in n trials, as percentages (lo, hi)."""
    if not n:
        return float('nan'), float('nan')
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return 100 * max(0.0, c - h), 100 * min(1.0, c + h)


def year_of(ts):
    return time.gmtime(ts).tm_year


def dt_utc(ts):
    return datetime.fromtimestamp(ts, UTC)


def dt_et(ts):
    return datetime.fromtimestamp(ts, ET)


def day(ts):
    return time.strftime('%Y-%m-%d', time.gmtime(ts))
