#!/usr/bin/env python3
"""CLAIM-WAYOUT.md (job wayout): who is exposed, and what a fee reserve changes.

Model (as round1.py part 2): for each 30-day factory life (one a day), L_H is the highest
level the block median held for H = D/2 consecutive blocks during the life. A released payment
p, claimed from the host's commitment by a ladder whose top rung holds for the second half of D,
can be waited out by a thief host only if the ladder's top rate is below L_H (a necessary
condition, so the shares are upper bounds).

Top rate of the claim, by fee source:
  coinless (today's ladder):           (p - 330) / 152
  backed by X sat more (the member's balance on the host's commitment, or a wallet coin, as a
  second key-path input of about 58 vB): max((p - 330) / 152, (p - 330 + X) / 210), since the
  backed rungs are signed beside the coinless ones

Prints, per period and D: the share of lives in which a payment of each size could be waited out,
for X = 0, 10,000, 50,000, and X = k * p for k = 1, 2, 4 (round 1: the backing capped relative to
the payment); the hooked top rung's worst case (p - 570) / 165; and, per k, the smallest payment
whose backed exposure, with X = min(k * p, X_abs) and X_abs = 50,000 (round 2: the absolute cap
of 4.3 applied), is at most #310's coinless exposure at 50,000 sat.
Also the floor 330 + 152 * L for today's level (the last 90 days) and the worst life.
Usage: wayout.py <fee-rates.json> <start_ts or -> [label]"""
import os, sys
from collections import deque
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round1 import load_centred

def slide_min(v, H):
    out, dq = [0] * len(v), deque()
    for i, x in enumerate(v):
        while dq and v[dq[-1]] >= x:
            dq.pop()
        dq.append(i)
        if dq[0] <= i - H:
            dq.popleft()
        out[i] = v[dq[0]] if i >= H - 1 else 0
    return out

def lives(v, H, life=4320, step=144):
    m = slide_min(v, H)
    return [max(m[f0:f0 + life]) for f0 in range(H, len(v) - life, step)]

def top(p, X):
    # the backed rungs are signed beside the coinless ones, so the better of the two counts:
    # a 58-vB second input lowers the rate unless X > 0.38 (p - 330)
    return max((p - 330) / 152, (p - 330 + X) / 210)

PAY = (2_000, 5_000, 10_000, 20_000, 50_000, 100_000, 200_000)
# backing sources; the capped rows X = k * p assume the balance on n covers k * p
BACK = (('coinless', lambda p: 0), ('X=10k', lambda p: 10_000), ('X=50k', lambda p: 50_000),
        ('X=p', lambda p: p), ('X=2p', lambda p: 2 * p), ('X=4p', lambda p: 4 * p))
KS = (1, 2, 4)
X_ABS = 50_000  # the absolute backing cap proposed in CLAIM-WAYOUT.md 4.3 (D-wayout-13)

def top_hooked(p):
    # round 1: the worst case of the top-rung hook, if the hooked twin is what sits in mempools
    # with no helper's child (an occupant, or a leaked twin): a 240-sat P2A on a 165-vB rung
    return (p - 570) / 165

def share(Ls, f):
    return sum(1 for L in Ls if f(L)) / len(Ls)

def backed_rungs(p, k):
    # rungs added above the coinless top at the ladder's x1.5 step (CLAIM-SAFETY.md 5.1)
    import math
    lo, hi = (p - 330) / 152, ((1 + k) * p - 330) / 210
    return 0 if hi <= lo else math.ceil(math.log(hi / lo, 1.5))

def p_equiv(Ls, k, ref, xabs=X_ABS):
    # the smallest payment (1,000-sat grid) whose exposure with X = min(k * p, xabs) is at most
    # ref (round 2: the absolute cap applied; uncapped, k = 4 understated P(4))
    for p in range(1_000, 200_001, 1_000):
        if share(Ls, lambda L: top(p, min(k * p, xabs)) < L) <= ref:
            return p
    return None

if __name__ == '__main__':
    path, st = sys.argv[1], sys.argv[2]
    label = sys.argv[3] if len(sys.argv) > 3 else path
    v, ts = load_centred(path, None if st == '-' else int(st))
    print(f'# {label}: blocks={len(v)}')
    for D in (144, 288):
        Ls = lives(v, D // 2)
        q = lambda p: sorted(Ls)[min(len(Ls) - 1, int(p * len(Ls)))]
        print(f'D={D} lives={len(Ls)} L median/p90/max = {q(.5)}/{q(.9)}/{max(Ls)} sat/vB')
        print('backing\t' + '\t'.join(f'{p:,}' for p in PAY))
        for name, f in BACK:
            row = [share(Ls, lambda L: top(p, f(p)) < L) for p in PAY]
            print(name + '\t' + '\t'.join(f'{x:.1%}' for x in row))
        row = [share(Ls, lambda L: top_hooked(p) < L) for p in PAY]
        print('hooked\t' + '\t'.join(f'{x:.1%}' for x in row))
        # the per-member floor: the payment with backing k*p exposed no more than #310 accepts
        # for a coinless payment at its 50,000-sat term
        ref = share(Ls, lambda L: top(50_000, 0) < L)
        print(f'p_equiv, X = min(k*p, {X_ABS:,}) (exposure <= coinless 50,000 = {ref:.1%}): ' +
              ', '.join(f'k={k}: {p_equiv(Ls, k, ref)}' for k in KS))
        # the check: each P(k)'s capped exposure, against the reference
        print('  exposure at P(k): ' + ', '.join(
            f'k={k}: {share(Ls, lambda L, p=p_equiv(Ls, k, ref): top(p, min(k * p, X_ABS)) < L):.2%}'
            for k in KS))
    # today's level: the last 90 days (12,960 blocks), H = 72 and 144
    for D in (144, 288):
        m = slide_min(v[-12960:], D // 2)
        L = max(m)
        print(f'last 90 days, D={D}: L={L} sat/vB; coinless floor 330+152L = {330 + 152 * L:,} sat')
    print('worst-case fee of the top backed rung, (1+k)p - 330, and the backed rungs added:')
    for k in KS:
        print(f'k={k}: ' + ', '.join(f'{p:,}: {(1 + k) * p - 330:,} ({backed_rungs(p, k)})'
                                     for p in PAY))
