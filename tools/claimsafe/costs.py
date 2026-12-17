#!/usr/bin/env python3
"""Cost of a prepaid rate R for the host, and the price of a host-made spike (job claimsafe).

Sizes (vbytes), from spec/exit.md 4.2, 5.9, spec/channel.md 6.4 and the solo-leaf study
(PR #295 5.1; PR #309); [R] where marked:
  T (today's tree): tree vbytes per member about 416 (T1-4: 1,665 / 4) to 432 (16: 6,913 / 16);
     taken as 430 for 23 and 64 members [R]; the deepest path at T1-4 is 625 vB of tree
     transactions; 64 members 6 tree transactions on a path.
  Solo (PR #295): T1-4 tree 501 vB (167 x 3); path 2 transactions (334 vB);
     64 members about 84 vB per member (21 four-output nodes of 253 vB) [R].
  Commitment V_cm(1) = 240 vB (channel.md 6.4).  HTLC-success V_htlc = 180 vB (assumed, V-CH-14 owed).
  Channel payout 125 vB (P(R) = 125 R + 240).
"""
import math

RS = (0.1, 1, 2, 5, 10, 20, 50)

shapes = {
    # name: (members, tree vbytes total, claim path vbytes: tree steps + commitment + HTLC-success, steps k)
    'T1-4':   (4,  1665, 625 + 240 + 180, 6),
    'T-64':   (64, 64 * 430, 6 * 190 + 240 + 180, 8),
    'Solo-4': (4,  501, 334 + 240 + 180, 4),
    'Solo-64': (64, 21 * 253, 4 * 253 + 240 + 180, 6),
}

def fee(r, v):
    return math.ceil(r * v)

print('## Locked by the host per factory at R (tree fees + one commitment fee per channel + payout reserve fee), sat')
print('shape\t' + '\t'.join(f'R={r}' for r in RS))
for name, (m, tree, path, k) in shapes.items():
    row = []
    for r in RS:
        locked = fee(r, tree) + m * (fee(r, 240) + fee(r, 125))
        row.append(f'{locked:,}')
    print(name + '\t' + '\t'.join(row))

print('\n## Per in-flight incoming payment: the HTLC-success fee at R inside the payment output (host-funded), sat')
print('\t'.join(f'R={r}: {fee(r, 180):,}' for r in RS))

print('\n## Prepaid fees spent when ONE member\'s claim path goes on chain (tree steps + commitment + HTLC-success), sat')
print('shape\t' + '\t'.join(f'R={r}' for r in RS))
for name, (m, tree, path, k) in shapes.items():
    print(name + '\t' + '\t'.join(f'{fee(r, path):,}' for r in RS))

print('\n## Capital cost of the locked amount, per member per 30 days at 5%/year, T1-4 shape, sat')
for r in RS:
    m, tree, path, k = shapes['T1-4']
    locked = fee(r, tree) + m * (fee(r, 240) + fee(r, 125))
    print(f'R={r}: {locked/m*0.05*30/365:.1f}')

print('\n## A host-made spike: blocks the host must fill above R so that fewer than k blocks in W admit R')
print('## cost = (W - k + 1) x V_free x R, V_free = block space not already paid above R by others')
print('W\tk\tR\tcost at V_free=1,000,000 vB (BTC)\tat 500,000 vB (BTC)')
for W, k in ((34, 4), (58, 6), (100, 6), (144, 6), (144, 8)):
    for r in RS:
        n = W - k + 1
        print(f'{W}\t{k}\t{r}\t{n*1e6*r/1e8:.3f}\t{n*5e5*r/1e8:.3f}')

print('\n## The most a host can take at once from one factory (every member a full channel in flight), BTC')
for m in (1, 4, 23, 64):
    for ch in (100_000, 1_000_000):
        print(f'{m} members x {ch:,}: {m*ch/1e8:.3f}')
