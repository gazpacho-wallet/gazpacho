"""Item, signer-slot and message-size model for a design-2 creation round.

Applies spec/terms.md 4.2's split rule and spec/exit.md 3.1's payout set
(spec/full-scope/05 3.2). kick=1 adds #215's payout on each leaf kickoff
output (OD-1 option (a)). Sizes from spec/messages.md 7.3-7.6 and
core/signing/include/gazpacho/signing.h."""
import math, sys

def build(n, interior):
    levels = interior + [3]
    nodes = []  # (depth, first, count, kind) kind: 'int' | 'lk' | 'lt'
    def rec(d, first, m):
        e = levels[d] if d < len(levels) else levels[-1]
        if e == 3:
            if m == 1:
                nodes.append((d, first, 1, 'lk')); nodes.append((d + 1, first, 1, 'lt')); return
            nodes.append((d, first, m, 'int'))
            a = m // 2; rec(d + 1, first, a); rec(d + 1, first + a, m - a); return
        assert m > e
        nodes.append((d, first, m, 'int'))
        r, j, f = m, 0, first
        while r:
            c = math.ceil(r / (e - j)); rec(d + 1, f, c); f += c; r -= c; j += 1
    rec(0, 0, n)
    return nodes

def model(n, interior, kick):
    nodes = build(n, interior)
    T = len(nodes)
    items = []  # (signers count, member set range)
    for d, first, m, k in nodes:
        items.append((m + 1, first, m, 'tree'))
    # payouts: distribution on the funding output
    items.append((n + 1, 0, n, 'dist'))
    # one payout per tree output into a child tree transaction, except leaf kickoff -> leaf tx (unless kick)
    for d, first, m, k in nodes:
        if d == 0: continue
        if k == 'lt' and not kick: continue  # output of the leaf kickoff into the leaf tx
        items.append((m + 1, first, m, 'payout'))
    for j in range(n):
        items.append((2, j, 1, 'chan')); items.append((2, j, 1, 'spare'))
    slots = sum(s for s, *_ in items)
    per = []
    for j in range(n):
        mine = [s for s, f, m, _ in items if f <= j < f + m]
        per.append((len(mine), sum(mine)))
    deep = max(per, key=lambda x: (x[1], x[0]))
    hdr = 38 + 64
    nonces = hdr + 134 * deep[0]
    alln = hdr + sum(6 + 130 * s for s in [s for s, f, m, _ in items if f <= per.index(deep) < f + m])
    alln_total = sum(hdr + sum(6 + 130 * s for s, f, m, _ in items if f <= j < f + m) for j in range(n))
    partials = hdr + 68 * deep[0] + 67
    result = partials
    propose = 38 + 1024 + 8192 + 130 * (n + 1) + (2 * 8 + 4 + 43 * (n + 1) + 34 * n)
    host_items = len(items)
    member_slots = slots - host_items
    return dict(n=n, shape=interior, kick=kick, T=T, items=len(items), payouts=len(items) - T,
                slots=slots, host_items=host_items, member_slots=member_slots,
                deep_items=deep[0], deep_slots=deep[1], round_nonces=nonces, all_nonces_deep=alln,
                all_nonces_sum=alln_total, partials=partials, propose=propose,
                dense_slots=len(items) * (n + 1), max_signers=n + 1)

if __name__ == '__main__':
    for n, sh in [(16, [4]), (23, [8]), (32, [8]), (64, [8]), (65, [8]), (64, [4]), (64, [15]), (127, [8, 4])]:
        for kick in (0, 1):
            print(model(n, sh, kick))
