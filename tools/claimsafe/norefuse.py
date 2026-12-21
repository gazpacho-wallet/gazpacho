#!/usr/bin/env python3
"""NO-REFUSALS.md: accept every incoming payment, bounded by one release at a time.

Model: wayout.py's (CLAIM-WAYOUT.md 3.1; round1.py part 2). For each 30-day window (one a day),
L is the highest level the block median held for D/2 consecutive blocks. A released payment p
can be waited out by a thief host only if its claim's top rate is below L (necessary, not
sufficient: every share is an upper bound). Top rates:
  coinless:            (p - 330) / 152
  backed by X sat:     max((p - 330) / 152, (p - 330 + X) / 210), X = min(balance, k * p, X_abs)
  host allowance (B2): the top rate of a payment at the floor P_FLOOR, (P_FLOOR - 330) / 152
                       (CLAIM-FUTURE.md 3.1: F sized so the top rung reaches that rate)

Prints:
  1. the owner's example: five payments of 20,000 sat to a newcomer (balance 0), D = 144, for
     each backing policy; per payment the balance on the host's commitment before it, the
     backing X, the top rate, the share of windows in which it could be waited out, and the
     worst fee its claim can pay (p - 330 + X);
  2. the worst cases at a sustained stretch of 10, 50, 100, 200 sat/vB: the largest payment
     that stretch can take (coinless, backed, with the allowance), the member's worst burn on a
     claimed payment, the host's cost to confirm its commitment there, and the allowance's part
     of a claim at that rate (what the host pays, B2: later, shown for comparison only);
  3. (round 1) the worst case per incident, p_min - 1, per D and lifetime row: p_min =
     max(static row, 330 + 304 L), L the highest level the block median held for D/2 blocks in
     the 90 days before each day (CLAIM-SAFETY.md 9.1 item 5, CLAIM-FLOOR.md 2.2); its median,
     p90 and maximum over the days of the series, the share of days the recent-market term lifts
     p_min above the row, and the share of days p_min is above 50,000 (the figure the owner was
     given); and the same under the proposed cap B_cap = 50,000 (NO-REFUSALS.md 2.4);
  4. (round 1) P_prot per floor: the smallest payment backing lifts to the floor's top rate, at
     k = 1 (the proposed default) and k = 4, X_abs = 50,000;
  5. (round 1) the backing guard: per payment, the backed rungs, the balance a rung that clears a
     market at L can spend (G-1: the lowest rung at or above L, rungs at x1.5), and the cap;
  6. (round 1) an outside coin: the coin a live CPFP child needs to clear L, and the reserve a
     pre-signed coin rung needs to reach the floor's top rate.
Usage: norefuse.py <fee-rates.json> <start_ts or -> [label]
Reads a saved copy of mempool.space's /api/v1/mining/blocks/fee-rates/{3y,all}; fetches nothing."""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from collections import deque
from round1 import load_centred

# slide_min, lives, top and share as in wayout.py (CLAIM-WAYOUT.md, #347), copied so this script
# runs on main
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
    return max((p - 330) / 152, (p - 330 + X) / 210)

def share(Ls, f):
    return sum(1 for L in Ls if f(L)) / len(Ls)

D = 144
P = 20_000          # the owner's example: five payments of $20, 20,000 sat each
N_PAY = 5
P_FLOOR = 50_000    # #310's coinless p_min (CLAIM-FLOOR.md 5.2, D = 144, lives up to 30 days)
HOST_CLOSE_VB = 380  # the host's commitment and its anchor child (#310 4.3)
PATH_VB = 1_063      # T1-4's path with children, linearised (CLAIM-FUTURE.md 1.3)
# backing policies: (name, k, X_abs); k = 0 is coinless; k = -1 backs to the floor (x_target);
# k = -2 the same with X at most half the balance;
# 'B2' adds the host's allowance to the first payment only (the newcomer's), backing after it
POLICIES = (('off (coinless)', 0, 0), ('on, k=1, X_abs=20,000', 1, 20_000),
            ('on, k=1, X_abs=50,000', 1, 50_000), ('on, k=2, X_abs=50,000', 2, 50_000),
            ('on, k=4, X_abs=50,000', 4, 50_000), ('on, to the floor, k<=4, X_abs=50,000', -1, 50_000),
            ('on, to the floor, k<=4, at most half the balance, X_abs=50,000', -2, 50_000),
            ('B2 first, then to the floor, k<=4, X_abs=50,000', -1, 50_000))
RATES = (10, 50, 100, 200)

def x_target(p):
    # backing to the floor (k = -1): the X that brings p's top rate to a P_FLOOR payment's
    # coinless top rate, (P_FLOOR - 330) / 152, on a 210-vB backed rung
    return max(0, math.ceil(210 * (P_FLOOR - 330) / 152) - (p - 330))

def backing(p, bal, k, xabs):
    # X for a payment p with balance bal on the host's commitment, by policy k (see POLICIES)
    if k < 0:
        return min(bal // 2 if k == -2 else bal, 4 * p, x_target(p), xabs)
    return min(bal, k * p, xabs)

def top_b2():
    return (P_FLOOR - 330) / 152

def example(Ls):
    for name, k, xabs in POLICIES:
        print(f'policy: {name}')
        print('  i\tbalance\tX\ttop sat/vB\texposed\tworst claim fee')
        bal = 0
        for i in range(1, N_PAY + 1):
            x = backing(P, bal, k, xabs)
            if name.startswith('B2') and i == 1:
                t = max(top(P, 0), top_b2())
                fee = P - 330  # the member's part; the allowance pays the rest (CLAIM-FUTURE 3.1)
                x_txt = 'F'
            else:
                t = top(P, x)
                fee = P - 330 + (x if (P - 330 + x) / 210 > (P - 330) / 152 else 0)
                x_txt = f'{x:,}'
            sh = share(Ls, lambda L: t < L)
            print(f'  {i}\t{bal:,}\t{x_txt}\t{t:.1f}\t{sh:.1%}\t{fee:,}')
            bal += P
        print(f'  final balance {bal:,}')

def largest_waitable(L, k, xabs, bal):
    # the largest payment (10-sat grid) whose top rate is below L
    best = 0
    for p in range(340, 400_001, 10):
        if top(p, backing(p, bal, k, xabs)) < L:
            best = p
    return best

def worst(Ls):
    print('stretch\tcoinless\tk=1,20k,bal 20k\tfloor,k<=4,50k,bal 100k\tB2 below floor\t'
          'burn coinless/backed\thost close (+path)\tB2 part at p=2,220 / 20,000')
    for L in RATES:
        c = largest_waitable(L, 0, 0, 0)
        b20 = largest_waitable(L, 1, 20_000, 20_000)
        b50 = largest_waitable(L, -1, 50_000, 100_000)
        b2 = 'none waitable' if top_b2() >= L else 'all below the floor'
        burn_c, burn_b = math.ceil(1.5 * L * 152), math.ceil(1.5 * L * 210)
        host = HOST_CLOSE_VB * L
        parts = []
        for p in (2_220, 20_000):
            fee = math.ceil(L * 220)
            m = min(math.ceil(L * 152), p - 330)
            parts.append(f'{fee - m:,}')
        print(f'{L}\t{c:,}\t{b20:,}\t{b50:,}\t{b2}\t{burn_c:,}/{burn_b:,}\t'
              f'{host:,} (+{PATH_VB * L:,})\t{" / ".join(parts)}')
    print(f'B2 top rate (floor {P_FLOOR:,}): {top_b2():.1f} sat/vB')

# ---- round 1 ----
DAYS90 = 90 * 144
# CLAIM-FLOOR.md 5.2 (#355): the coinless static term per (D, lifetime row); D = 288 is conditional
STATIC = {(144, '<=30'): 50_000, (144, '31-60'): 78_000, (144, '61-90'): 78_000,
          (288, '<=30'): 50_000, (288, '31-60'): 53_000, (288, '61-90'): 60_000}
P_NONE = 150_000
B_CAP = 50_000      # the proposed cap on the unbacked exposed payment (D-norefuse-14)
HTLC_MIN = 2_220
CHILD_VB = 168.5    # a CPFP child: the rung's P2TR output and one P2TR coin in, one P2TR out
RUNG_VB, BACKED_VB = 152, 210

def slide_max(v, H):
    return [-x for x in slide_min([-x for x in v], H)]

def pct(xs, q):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(q * len(xs)))]

def incident(v, ts):
    import time
    print('worst case per incident, p_min - 1 (one day a point; L over the 90 days before)')
    print('D\trow\tstatic\tmedian\tp90\tmax (date)\tdays the market term binds\tdays p_min > 50,000')
    for D in (144, 288):
        m = slide_min(v, D // 2)
        mx = slide_max(m, DAYS90)
        days = range(DAYS90, len(v), 144)
        rate = [330 + 304 * mx[i - 1] for i in days]
        for (d, row), st in STATIC.items():
            if d != D:
                continue
            pm = [max(st, r) for r in rate]
            i_max = max(range(len(pm)), key=lambda j: pm[j])
            date = time.strftime('%Y-%m-%d', time.gmtime(ts[list(days)[i_max]]))
            print(f'{D}\t{row}\t{st:,}\t{pct(pm, .5) - 1:,}\t{pct(pm, .9) - 1:,}\t{max(pm) - 1:,} ({date})\t'
                  f'{sum(1 for x in pm if x > st) / len(pm):.1%}\t{sum(1 for x in pm if x > B_CAP) / len(pm):.1%}')
    print(f'no fee history: p_min = max(last p_min, {P_NONE:,}, row): at least {P_NONE - 1:,}')
    print(f'under B_cap = {B_CAP:,}: the unbacked exposed payment is at most {B_CAP - 1:,} in every row')

def p_prot(F, k, xabs=50_000):
    # the smallest payment (1-sat steps on a 10-sat grid) whose backed top rate reaches F's
    want = (F - 330) / 152
    for p in range(HTLC_MIN, F, 10):
        if top(p, min(k * p, xabs)) >= want:
            return p
    return None

def prot_table():
    print('P_prot per floor (smallest payment backing lifts to the floor top rate; X_abs 50,000)')
    print('floor\ttop sat/vB\tk=1\tk=4\tX_target(htlc_min)')
    for F in (50_000, 78_000, 125_274, 150_000, 283_658):
        a, b = p_prot(F, 1), p_prot(F, 4)
        xt = math.ceil(BACKED_VB * (F - 330) / 152) - (HTLC_MIN - 330)
        print(f'{F:,}\t{(F - 330) / 152:.1f}\t{a and format(a, ",") or "none below the floor"}\t'
              f'{b and format(b, ",") or "none below the floor"}\t{xt:,}')

def rungs_above(p, X):
    # backed rungs continue the coinless ladder at x1.5 above its top (CLAIM-WAYOUT.md 4.3 item 4)
    t0, tb = (p - 330) / RUNG_VB, (p - 330 + X) / BACKED_VB
    n, r = 0, t0
    while r < tb - 1e-9:
        r *= 1.5
        n += 1
    return n

def guard():
    print('backing guard: balance spent by the lowest backed rung that clears L (rung <= 1.5 L), capped by X; '
          '0 while a coinless rung clears')
    print('p\tk\tX\tcoinless top\tbacked top\tbacked rungs\tspent at L=10/50/100/200/500\tworst extra loss X-330')
    for p in (2_220, 10_000, 20_000, 49_999):
        for k in (1, 4):
            X = min(k * p, 50_000)
            t0, tb = (p - 330) / RUNG_VB, (p - 330 + X) / BACKED_VB
            spent = []
            for L in (10, 50, 100, 200, 500):
                if L <= t0:
                    spent.append(0)  # G-1: a coinless rung clears; no backed rung is broadcast
                elif L > tb:
                    spent.append('none clears')  # no rung clears: G-1 broadcasts none above the market
                else:
                    spent.append(min(X, max(0, math.ceil(BACKED_VB * 1.5 * L) - (p - 330))))
            print(f'{p:,}\t{k}\t{X:,}\t{t0:.1f}\t{tb:.1f}\t{rungs_above(p, X)}\t'
                  f'{" / ".join(x if isinstance(x, str) else format(x, ",") for x in spent)}\t{X - 330:,}')

def coin():
    pkg = RUNG_VB + CHILD_VB
    print(f'outside coin: live CPFP package {pkg} vB; coin needed c = {pkg} L + 330 - p; member net p - {pkg} L')
    print('L\tc for p=2,220\tc for p=20,000\tc for p=49,999\tnet for p=20,000')
    for L in (10, 50, 100, 200, 326.8, 500):
        cs = [max(0, math.ceil(pkg * L + 330 - p)) for p in (2_220, 20_000, 49_999)]
        print(f'{L}\t' + '\t'.join(format(c, ',') for c in cs) + f'\t{20_000 - math.ceil(pkg * L):,}')
    for F in (50_000, 78_000):
        t = (F - 330) / 152
        pre = math.ceil(BACKED_VB * t) - (HTLC_MIN - 330)
        live = math.ceil(pkg * t + 330 - HTLC_MIN)
        print(f'reserve to reach the {F:,} floor top rate ({t:.1f}) for any untrimmed payment: '
              f'pre-signed {pre:,}, live CPFP {live:,}')

if __name__ == '__main__':
    path, st = sys.argv[1], sys.argv[2]
    label = sys.argv[3] if len(sys.argv) > 3 else path
    v, ts = load_centred(path, None if st == '-' else int(st))
    Ls = lives(v, D // 2)
    print(f'# {label}: blocks={len(v)} windows={len(Ls)} D={D}')
    example(Ls)
    worst(Ls)
    print('reference shares (coinless): ' + ', '.join(
        f'{p:,}: {share(Ls, lambda L, p=p: top(p, 0) < L):.1%}' for p in (2_220, 10_000, 20_000, 50_000, 100_000)))
    incident(v, ts)
    prot_table()
    guard()
    coin()
