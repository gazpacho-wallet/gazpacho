#!/usr/bin/env python3
"""Claim-safety market model (job claimsafe).

Replays real block fee-rate percentiles (mempool.space
/api/v1/mining/blocks/fee-rates/<period>, saved as JSON; untrusted data, read only)
against a claim path of k self-paying transactions that must each confirm, one per
block, inside a window of W blocks, every transaction pre-paying R sat/vB.

A block "admits R" when its clearing proxy is at or below R. Proxies: the block
group's average 10th, 25th or 50th percentile fee rate (p50 is the most
pessimistic: half the block paid more than the proxy). Values are integers in the
source, so a value v means [v - 0.5, v + 0.5); R = 0.1 is admitted only where the
proxy rounds to 0 (an optimistic reading for 0.1).

For every start block s the member needs k admitting blocks in [s, s + W).
Outputs, per (R, proxy, W, k):
  fail_all   share of start blocks where the path cannot confirm
  refuse     share of blocks where the release rule (proxy <= R * margin at s) refuses
  fail_rel   share of allowed starts that still fail (the member's residual risk)
  episodes   number of maximal runs of failing allowed starts (theft opportunities)
  longest    longest run of blocks not admitting R (in blocks)
"""
import json, sys

def load(path, start_ts=None, gapcap=400):
    d = json.load(open(path))
    d = [x for x in d if start_ts is None or x['timestamp'] >= start_ts]
    blocks = []  # list of (p10, p25, p50)
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, b['avgHeight'] - a['avgHeight']))
        blocks.extend([(a['avgFee_10'], a['avgFee_25'], a['avgFee_50'])] * g)
    x = d[-1]
    blocks.append((x['avgFee_10'], x['avgFee_25'], x['avgFee_50']))
    return blocks, d[0]['timestamp'], d[-1]['timestamp']

PROXY = {'p10': 0, 'p25': 1, 'p50': 2}

def admits(v, R):
    if R < 0.5:
        return v == 0
    return v <= R

def run(blocks, R, proxy, W, k, margin=1.0):
    i = PROXY[proxy]
    n = len(blocks)
    adm = [1 if admits(b[i], R) else 0 for b in blocks]
    rel = [1 if admits(b[i], R * margin) or (R * margin < 0.5 and b[i] == 0) else 0 for b in blocks]
    pre = [0]
    for a in adm:
        pre.append(pre[-1] + a)
    starts = n - W
    fail_all = fail_rel = allowed = 0
    episodes = 0
    in_ep = False
    for s in range(starts):
        f = (pre[s + W] - pre[s]) < k
        fail_all += f
        if rel[s]:
            allowed += 1
            if f:
                fail_rel += 1
                if not in_ep:
                    episodes += 1
                    in_ep = True
            else:
                in_ep = False
        # a refused start neither opens nor closes an episode
    longest = cur = 0
    for a in adm:
        cur = 0 if a else cur + 1
        longest = max(longest, cur)
    return dict(fail_all=fail_all / max(1, starts),
                refuse=1 - allowed / max(1, starts),
                fail_rel=fail_rel / max(1, allowed),
                episodes=episodes, longest=longest, starts=starts)

if __name__ == '__main__':
    path = sys.argv[1]
    start_ts = int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2] != '-' else None
    margin = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
    blocks, t0, t1 = load(path, start_ts)
    years = len(blocks) / 52560
    print(f'# {path} blocks={len(blocks)} years={years:.2f} ts={t0}..{t1} release margin={margin}')
    print('R\tproxy\tW\tk\tfail_all\trefuse\tfail_rel\tepisodes\tep_per_year\tlongest_blocks')
    for R in (0.1, 1, 2, 5, 10, 20, 50):
        for proxy in ('p10', 'p50'):
            for W in (34, 58, 100, 144):
                for k in (3, 4, 6, 8):
                    r = run(blocks, R, proxy, W, k, margin)
                    print(f"{R}\t{proxy}\t{W}\t{k}\t{r['fail_all']:.4f}\t{r['refuse']:.4f}\t{r['fail_rel']:.5f}\t{r['episodes']}\t{r['episodes']/years:.2f}\t{r['longest']}")
