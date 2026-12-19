#!/usr/bin/env python3
"""Per-year view of market.py's measures for selected cells (job claimsafe).
Usage: byyear.py <fee-rates.json> <start_ts or -> <proxy>"""
import json, sys, time
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from market import admits, PROXY

def expand(d, gapcap=400):
    out = []  # (year, p10, p25, p50)
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, b['avgHeight'] - a['avgHeight']))
        y = time.gmtime(a['timestamp']).tm_year
        out.extend([(y, a['avgFee_10'], a['avgFee_25'], a['avgFee_50'])] * g)
    return out

path, st, proxy = sys.argv[1], sys.argv[2], sys.argv[3]
d = json.load(open(path))
if st != '-':
    d = [x for x in d if x['timestamp'] >= int(st)]
bl = expand(d)
pi = PROXY[proxy] + 1
years = sorted(set(b[0] for b in bl))
print(f'# {path} proxy={proxy}')
print('year\tR\tW\tk\tmargin\tblocks\trefuse\tfail_rel\tepisodes')
for R in (1, 2, 5, 10, 20, 50):
    adm = [1 if admits(b[pi], R) else 0 for b in bl]
    pre = [0]
    for a in adm:
        pre.append(pre[-1] + a)
    for W, k in ((58, 6), (144, 6), (144, 8)):
        for margin in (1.0, 0.5):
            rel = [1 if admits(b[pi], R * margin) else 0 for b in bl]
            stats = {y: [0, 0, 0, 0, False] for y in years}  # starts, allowed, fails, episodes, in_ep
            for s in range(len(bl) - W):
                y = bl[s][0]
                st_ = stats[y]
                st_[0] += 1
                if rel[s]:
                    st_[1] += 1
                    if pre[s + W] - pre[s] < k:
                        st_[2] += 1
                        if not st_[4]:
                            st_[3] += 1
                            st_[4] = True
                    else:
                        st_[4] = False
            for y in years:
                a, al, f, e, _ = stats[y]
                if a == 0:
                    continue
                print(f'{y}\t{R}\t{W}\t{k}\t{margin}\t{a}\t{1-al/a:.3f}\t{f/max(1,al):.5f}\t{e}')
