#!/usr/bin/env python3
"""Fetch block-level fee rates from mempool.space (docs/design-2026-12/FEE-TIMING.md).

The same public source the fee studies already use (tools/claimsafe/README.md). Each
`/api/v1/blocks/<h>` call returns 15 blocks (h-14..h) with their median fee rate and
fee range (min, 10th, 25th, 50th, 75th, 90th, max percentile, sat/vB).

usage: python3 -I fetch_blocks.py <out.csv> <first_height> <last_height> [stride] [workers]
  stride: fetch one 15-block chunk in every `stride` (default 4: about 10 h of every 40)
  Resumable: heights already in out.csv are skipped. Writes rows
  height,timestamp,median,min,p10,p25,p50,p75,p90,max
The response is unverified input: only numbers are kept, each checked for type and range.
"""
import csv
import json
import os
import sys
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor

URL = 'https://mempool.space/api/v1/blocks/%d'


def num(x, lo, hi):
    if isinstance(x, bool) or not isinstance(x, (int, float)) or not lo <= x <= hi:
        raise ValueError('bad number')
    return x


def fetch(h):
    for attempt in range(6):
        try:
            req = urllib.request.Request(URL % h, headers={'User-Agent': 'fee-history-study'})
            with urllib.request.urlopen(req, timeout=30) as r:
                data = json.loads(r.read(2_000_000))
            rows = []
            for b in data:
                ex = b['extras']
                fr = ex.get('feeRange') or []
                if len(fr) != 7:
                    continue
                rows.append([int(num(b['height'], 0, 10**7)), int(num(b['timestamp'], 1.2e9, 4e9)),
                             round(float(num(ex['medianFee'], 0, 1e6)), 2)]
                            + [round(float(num(v, 0, 1e7)), 2) for v in fr])
            return rows
        except Exception as e:  # noqa: BLE001 - retry with back-off, then give up on this chunk
            time.sleep(5 * (attempt + 1))
            err = e
    print(f'give up {h}: {err}', file=sys.stderr)
    return []


def main():
    out, first, last = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    stride = int(sys.argv[4]) if len(sys.argv) > 4 else 4
    workers = int(sys.argv[5]) if len(sys.argv) > 5 else 3
    have = set()
    if os.path.exists(out):
        with open(out) as f:
            have = {int(r[0]) for r in csv.reader(f) if r and r[0].isdigit()}
    tops = [h for h in range(first + 14, last + 1, 15 * stride) if h not in have]
    print(f'{len(tops)} chunks to fetch', file=sys.stderr)
    with open(out, 'a', newline='') as f, ThreadPoolExecutor(workers) as ex:
        w = csv.writer(f)
        for i, rows in enumerate(ex.map(fetch, tops)):
            w.writerows(rows)
            if i % 200 == 0:
                f.flush()
                print(f'{i}/{len(tops)}', file=sys.stderr)


if __name__ == '__main__':
    main()
