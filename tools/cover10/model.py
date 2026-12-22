#!/usr/bin/env python3
"""COVER-1.0.md: host cover for 1.0 -- sizing, theft by members, host cost, alternatives.

usage:
  python3 -I tools/cover10/model.py                      arithmetic only (sizing, costs, attacks)
  python3 -I tools/cover10/model.py <frall.json> <fr3y.json>   also the fee-history tables
  python3 -I tools/cover10/model.py --check              self-checks (no data needed)

The two optional inputs are saved copies of mempool.space's public
/api/v1/mining/blocks/fee-rates/all (groups of about 147 blocks) and .../3y (about 72 blocks),
the files FEE-TIMING.md (#368) reads. They are untrusted input and only read. Nothing is fetched.

Sizes and rules carried from the notes the document cites:
  plain claim rung 152 vB, top fee p - 330, member keeps 660 at the top (#310 5.1, #354);
  B2's top rung 177 vB (152 + the 2-of-2 leaf's 25, no refund output) and its other rungs
  220 vB (+ the 43-vB refund) (CLAIM-FUTURE.md 3.1, sizes [E]);
  htlc_min 2,220 sat (channel.md 4.6, ladder profile); D = 144, so a stretch must hold
  D/2 = 72 blocks to beat a ladder's top rung (#310 1.4);
  the burn zones of a payment p: L = (p - 330)/304, 4L/3, 2L = its own top rate (#368 2.3a).
Host figures from HOST-ECONOMICS.md (#367): the 16-member factory at 5 sat/vB, 5% a year:
  break-even 670 sat a member a month; one forced exit 5,565 sat.
"""
import hashlib
import json
import math
import sys
import time
from collections import defaultdict, deque

# ---------------------------------------------------------------- sizes and rules
V_PLAIN = 152          # plain claim rung (#310 5.1)
V_B2_TOP = 177         # B2's top rung: + 25 vB for the 2-of-2 leaf, no refund output [E]
V_B2_MID = 220         # B2's rungs with a refund output (+ 43 vB) [E]
KEEP = 330             # GZ_CH_CLAIM_KEEP
HTLC_ANCHOR = 330      # the payment output's extra 330 (channel.md 4.5)
HTLC_MIN = 2_220       # channel.md 4.6, ladder profile: below it a payment is trimmed
D = 144
HALF = D // 2          # 72 blocks: the stretch a host needs above the top rate
LIFE_DAYS = 33         # the standard 30 + 3-day factory (#359 2.5a)
DAY = 144
PAYS = (1_000, 5_000, 20_000, 49_999)   # the owner's sizes; 1,000 is trimmed today
PRICES = (50_000, 100_000, 200_000)     # USD per BTC

# #367 HOST-ECONOMICS.md, 16 members, 5 sat/vB, R = 5, 5% a year [C, #367 3.4, 3.2]
H_BREAKEVEN = 670
H_FORCED_EXIT = 5_565
H_LOCK = 101_765
H_JOIN_FEE_MAX = 2_000   # terms.md term 64, T1 allows 0 to 2,000 per factory

PAYMENTS_A_MONTH = 25    # [A] 300 small payments a member a year (CLAIM-FUTURE.md 3.3)
CRASH = (1 / 1_300_000, 1 / 60_000)   # [A] #310 1.5's tree-drop rate, a crash proxy, per payment


def top_rate(p):
    """A coinless claim's top rate (#310 5.1): fee p - 330 on 152 vB."""
    return (p - KEEP) / V_PLAIN


def zones_of(p):
    """#368 2.3a: L, 4L/3, 2L of a payment p (unrounded)."""
    L = (p - KEEP) / 304
    return L, 4 * L / 3, 2 * L


# ---------------------------------------------------------------- sizing options
# Each option is the claim's top rate r_c that a covered payment's ladder reaches. The levels
# are the highest 72-block level (L72) of the series FEE-TIMING.md 2.3 measured; model.py
# recomputes them when the data is given and reports any difference.
OPTIONS = (
    ('S50', 'match the 50,000 floor', (50_000 - KEEP) / V_PLAIN),
    ('S23', '2019-2023 peak (2023-05)', 435.0),
    ('S24', '2024 halving', 506.0),
    ('SALL', 'all history (2017-12)', 932.0),
)


def allowance(p, r_c):
    """B2's allowance F for a payment p so that its 177-vB top rung reaches r_c
    (CLAIM-FUTURE.md 3.1), and 0 where the plain 152-vB ladder already reaches r_c."""
    if top_rate(p) >= r_c:
        return 0
    return max(0, math.ceil(V_B2_TOP * r_c) - (p - KEEP))


def b2_member_amount(p, r):
    """What the member receives from a B2 rung at rate r: today's plain rung, exactly."""
    return p + HTLC_ANCHOR - min(math.ceil(r * V_PLAIN), p - KEEP)


def b2_split(p, F, r):
    """(rung fee, member pays, allowance pays, refund to host, member receives) at rate r."""
    m = min(math.ceil(r * V_PLAIN), p - KEEP)
    fee = math.ceil(r * V_B2_MID)
    a = fee - m
    refund = F - a
    if refund < 330:                    # refund dropped: the top-rung shape
        fee = p - KEEP + F if a >= F else math.ceil(r * V_B2_TOP)
        a = min(F, fee - m)
        refund = 0
    return fee, m, a, refund, p + HTLC_ANCHOR - m


def usd(sat, price):
    return sat * price / 1e8


def fmt(x):
    return f'{x:,.0f}'


# ---------------------------------------------------------------- arithmetic sections
def section_sizing():
    print('## A. Sizing options: the allowance F, liquidity and dollars\n')
    print('| Option | Top rate r_c (sat/vB) | Equivalent floor 330 + 152 r_c | F at 2,220 (the host\'s '
          'liquidity per channel) | USD at $50k / $100k / $200k | F at 5,000 | F at 20,000 | F at 49,999 | '
          'Payments that need no F (plain rung reaches r_c) | F / channel_sat (100,000) |')
    print('|---|---|---|---|---|---|---|---|---|---|')
    for key, name, r in OPTIONS:
        fmax = allowance(HTLC_MIN, r)
        u = ' / '.join(f'${usd(fmax, pr):,.0f}' for pr in PRICES)
        print(f'| {key}: {name} | {r:.1f} | {fmt(330 + 152 * r)} | **{fmt(fmax)}** | {u} | '
              f'{fmt(allowance(5_000, r))} | {fmt(allowance(20_000, r))} | {fmt(allowance(49_999, r))} | '
              f'from {fmt(math.ceil(330 + 152 * r))} | {100 * fmax / 100_000:.0f}% |')
    print()
    print('1,000 sat is below htlc_min (trimmed): no output, so no allowance can attach to it '
          '(CLAIM-FUTURE.md D-claimfuture-9). Untrimmed, it would need F = '
          + ', '.join(f'{fmt(math.ceil(V_B2_TOP * r) - (1_000 - KEEP))} ({k})' for k, _, r in OPTIONS) + '.\n')


def section_split():
    print('## B. A B2 rung split at the 2019-2023 size (S23), p = 2,220\n')
    r_c = OPTIONS[1][2]
    F = allowance(HTLC_MIN, r_c)
    print(f'F = {fmt(F)}.\n')
    print('| Rate (sat/vB) | Rung fee | The member pays (today\'s plain rung) | The allowance pays | '
          'Back to the host | The member receives |')
    print('|---|---|---|---|---|---|')
    for r in (1, 5, 12.4, 50, 200, 326.8, r_c):
        fee, m, a, refund, recv = b2_split(HTLC_MIN, F, r)
        print(f'| {r:g} | {fmt(fee)} | {fmt(m)} | {fmt(a)} | {fmt(refund)} | {fmt(recv)} |')
    print()


def section_host_cost():
    print('## C. What B2 costs the host, per member a month (16-member factory, #367)\n')
    print('Capital: F held free in each channel for the factory\'s life (dedicated), at 5% and 10% a '
          'year. Honest closes: the crash proxy (#310 1.5), 25 small payments a member a month [A]; '
          'calm cost 68 vB x 5 sat/vB of F, worst case all of F. Forced closes (stragglers): an '
          'offline member never claims, F returns by the host\'s timeout: 0. Attacks: g griefing '
          'members a seat a month (each burns F, paying about 1,560 of its own), q miner-colluding '
          'members (each takes F + 330) [A].\n')
    print('| Option | F | Capital 5% / 10% | Honest closes (calm .. worst) | Griefing g = 0.1% / 1% | '
          'Miner-colluding q = 0.1% / 1% / 5% | Sum at 5%, honest worst, g = 0.1%, q = 0.1% | '
          'Against #367\'s break-even (670) |')
    print('|---|---|---|---|---|---|---|---|')
    for key, name, r in OPTIONS:
        F = allowance(HTLC_MIN, r)
        cap5, cap10 = F * 0.05 / 12, F * 0.10 / 12
        hon_lo = PAYMENTS_A_MONTH * CRASH[0] * 68 * 5
        hon_hi = PAYMENTS_A_MONTH * CRASH[1] * F
        g = [F * x for x in (0.001, 0.01)]
        q = [(F + 330) * x for x in (0.001, 0.01, 0.05)]
        s = cap5 + hon_hi + g[0] + q[0]
        print(f'| {key} | {fmt(F)} | {fmt(cap5)} / {fmt(cap10)} | {hon_lo:.2f} .. {hon_hi:.0f} | '
              f'{fmt(g[0])} / {fmt(g[1])} | {fmt(q[0])} / {fmt(q[1])} / {fmt(q[2])} | {fmt(s)} | '
              f'+{100 * s / H_BREAKEVEN:.0f}% |')
    print()
    print('Worst case per factory life (every seat a miner-colluding member, one claim each): '
          + '; '.join(f'{k} {fmt(16 * (allowance(HTLC_MIN, r) + 330))} (16 seats), '
                      f'{fmt(64 * (allowance(HTLC_MIN, r) + 330))} (64)' for k, _, r in OPTIONS) + '.\n')
    print('If F competes with the receiving room instead (no extra capital), the member\'s room '
          'falls by F while a covered payment is pending, and a member that has received more than '
          'channel_sat - F - the commitment floor has no room left for F: '
          + '; '.join(f'{k} {fmt(100_000 - allowance(HTLC_MIN, r))}' for k, _, r in OPTIONS[:3])
          + '; SALL: F exceeds the channel.\n')


def section_attacks():
    print('## D. Can a member with 0 sat take F? Payoffs per seat and factory (p = 2,220)\n')
    p = HTLC_MIN
    print('| Option | F | Alone, lowest rung (gain against settling) | Alone, burning the top rung '
          '(member\'s cost / host\'s loss) | Public broadcast with hash share a: break-even a | '
          'Private pool: gain if mined in the 72-block window | P(mined) for a 2% / 5% / 20% pool | '
          '16 Sybil seats, one factory |')
    print('|---|---|---|---|---|---|---|---|')
    for key, name, r in OPTIONS:
        F = allowance(p, r)
        lowest = KEEP - math.ceil(0.11 * V_PLAIN)        # +313: the host-funded 330 less rung 0
        burn_cost = p - 2 * KEEP                          # pays p upstream, gets 660 back
        host_loss = F
        a_be = (p - 2 * KEEP) / (F + p - KEEP)
        pm = [1 - (1 - a) ** HALF for a in (0.02, 0.05, 0.20)]
        print(f'| {key} | {fmt(F)} | +{lowest} (today\'s) | {fmt(burn_cost)} / {fmt(host_loss)} '
              f'({host_loss / burn_cost:.0f}x) | {100 * a_be:.1f}% | {fmt(F + 330)} | '
              + ' / '.join(f'{100 * x:.0f}%' for x in pm) + f' | {fmt(16 * (F + 330))} |')
    print()
    print('Not counted: the seat\'s joining fee (term 64, at most 2,000 in T1), routing fees, and '
          'the host\'s own close (its commitment and the path, #367: 5,565 at 5 sat/vB), which every '
          'forced close costs the host already.\n')


def section_noretain():
    print('## E. The no-retain timeout (N): the host\'s timeout destroys a small payment instead of '
          'returning it\n')
    print('The host\'s HTLC-timeout transaction for a payment it offered the member (channel.md 5.1) '
          'is co-signed by the member under SIGHASH_ALL (CN-12). Under N, for p below a cap, its '
          'output 0 is an OP_RETURN carrying p (destroyed: no miner can collect it). Costs, per '
          'member a month [A]:\n')
    print('| Cap | Capital | Honest on-chain timeouts (member offline past the host\'s deadline, '
          '1e-5 .. 1e-4 a payment, p = 10,000 average) | Griefing (a member withholds its fulfil; '
          'the host destroys p): per seat and factory, at most | 16 seats, one factory | Miner gain | '
          'Host gain from withholding a released payment |')
    print('|---|---|---|---|---|---|---|')
    for cap in (10_000, 49_999, 66_999, 200_000):
        hon = [PAYMENTS_A_MONTH * x * min(cap, 10_000) for x in (1e-5, 1e-4)]
        print(f'| {fmt(cap)} | 0 | {hon[0]:.1f} .. {hon[1]:.0f} | {fmt(cap)} + the close | '
              f'{fmt(16 * cap)} + 16 closes | 0 | 0, in every stretch |')
    print()


def section_build():
    print('## F. Build size, rough [E]\n')
    rows = (
        ('Release gates G1-G5 (#359 Precondition)', '#354 (3,238 lines) + #361 (3,681) + CE-2/CE-3/T-1..T-3 '
         'and the climb (about 2 more pieces)', '12,000-14,000', 4),
        ('B2 (CLAIM-FUTURE.md 3.2a, 5)', 'spec pass; 2-of-2 leaf; host rung signatures in every update; '
         'member checks (about 21 signatures an update); signer rules on both sides; journal record; '
         'claim blob about 2.3x; towers; restore; terms; vectors; regtest; HH cases; signet', '6,000-9,000', 3),
        ('N (section E)', 'spec rows; the HTLC-timeout builder for small host-offered payments; one '
         'signer rule; vectors; a regtest that a value-carrying OP_RETURN relays and confirms; HH cases',
         '1,000-2,000', 1),
    )
    print('| Piece | What | Lines, code + tests [E] | Pull requests [E] |')
    print('|---|---|---|---|')
    for a, b, c, d in rows:
        print(f'| {a} | {b} | {c} | {d} |')
    print()


# ---------------------------------------------------------------- fee history
def load_series(path, start_ts=None, gapcap=400):
    """Per-block expansion of a fee-rates series, lagged as tools/feetime/common.py load_groups
    (each group repeated up to the next group): returns (medians, years)."""
    d = json.load(open(path))
    for x in d:
        for k in ('avgHeight', 'timestamp', 'avgFee_50'):
            if isinstance(x[k], bool) or not isinstance(x[k], (int, float)):
                raise ValueError('bad number in input')
    d = [x for x in d if start_ts is None or x['timestamp'] >= start_ts]
    v, yr = [], []
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, b['avgHeight'] - a['avgHeight']))
        y = time.gmtime(a['timestamp']).tm_year
        v.extend([a['avgFee_50']] * g)
        yr.extend([y] * g)
    v.append(d[-1]['avgFee_50'])
    yr.append(time.gmtime(d[-1]['timestamp']).tm_year)
    return v, yr


def slide(vals, w, op):
    """op(min or max) over [i, i + w) for each i."""
    out, dq = [], deque()
    better = (lambda a, b: a <= b) if op == 'min' else (lambda a, b: a >= b)
    for i, x in enumerate(vals):
        while dq and better(x, vals[dq[-1]]):
            dq.pop()
        dq.append(i)
        if dq[0] <= i - w:
            dq.popleft()
        if i >= w - 1:
            out.append(vals[dq[0]])
    return out


def year_groups(by, groups):
    for name, ys in groups:
        v = [x for y in ys for x in by.get(y, [])]
        if v:
            yield name, v


def zone_table(series, p):
    """Shares of 72-block windows by year: below L; L..4L/3; 4L/3..top (burned, the host gains
    nothing); above top (the host can keep it). Today top = 2L; under an option, max(2L, r_c)."""
    L, L43, L2 = zones_of(p)
    print(f'### {fmt(p)} sat (L {L:.1f}, 4L/3 {L43:.1f}, 2L {L2:.1f})\n')
    print('| Year (series) | Below L | L to 4L/3 | 4L/3 to 2L (today) | **Above 2L: the host can keep it '
          '(today)** | Kept above r_c: S50 / S23 / S24 / SALL |')
    print('|---|---|---|---|---|---|')
    for label, by, groups in series:
        for name, v in year_groups(by, groups):
            n = len(v)
            z = (sum(x <= L for x in v), sum(L < x <= L43 for x in v), sum(L43 < x <= L2 for x in v),
                 sum(x > L2 for x in v))
            kept = [sum(x > max(L2, r) for x in v) for _, _, r in OPTIONS]
            print(f'| {name} ({label}) | ' + ' | '.join(f'{100 * k / n:.2f}%' for k in z[:3]) +
                  f' | **{100 * z[3] / n:.2f}%** | ' + ' / '.join(f'{100 * k / n:.2f}%' for k in kept) + ' |')
    print()


def life_levels(v, half=HALF, days=LIFE_DAYS):
    """For windows of `days` starting each day: the highest level held for `half` blocks."""
    lv = slide(v, half, 'min')
    H = days * DAY
    lw = slide(lv, H - half + 1, 'max')
    return lw[::DAY]


def life_table(v_all, v_3y):
    print(f'## H. Per {LIFE_DAYS}-day factory life: share of lives in which a host that withholds one '
          'released payment can keep it (the host picks the moment, #310 4.2)\n')
    la, l3 = life_levels(v_all), life_levels(v_3y)
    la2, l32 = life_levels(v_all, half=D), life_levels(v_3y, half=D)
    print('| Payment | Today: 2017-2026 / 2024-2026 | Today at D = 288: 2017-2026 / 2024-2026 | '
          'Covered S50 | S23 | S24 | SALL | Under N (below its cap) |')
    print('|---|---|---|---|---|---|---|---|')

    def sh(lst, r):
        return 100 * sum(x > r for x in lst) / len(lst)
    for p in (HTLC_MIN,) + PAYS[1:] + (50_000, 67_000):
        r = top_rate(p)
        cells = [f'{sh(la, r):.2f}% / {sh(l3, r):.2f}%', f'{sh(la2, r):.2f}% / {sh(l32, r):.2f}%']
        for _, _, rc in OPTIONS:
            rr = max(r, rc)
            cells.append(f'{sh(la, rr):.2f}% / {sh(l3, rr):.2f}%')
        print(f'| {fmt(p)} | ' + ' | '.join(cells) + ' | 0 / 0 |')
    print(f'\n({len(la)} lives on the whole series from 2017, {len(l3)} on the 72-block series from 2024.)\n')
    return la, l3


def hold_table(v, label, holds=(144, 432)):
    """Settle later: hold an arriving payment unreleased while the monitor's 72-block level is
    above the payment's own top rate; fail it back if the hold outlasts H blocks."""
    trail = [None] * HALF + slide(v, HALF, 'min')[:-1]   # level held over the 72 blocks before t
    n = len(v)
    lw = life_levels(v)
    print(f'### Settle later ({label})\n')
    print('| Payment | Arrivals that must wait | Failed back after ' + ' / '.join(f'{h} blocks' for h in holds) +
          ' | Lives exposed: release at any time / only when calm |')
    print('|---|---|---|---|')
    for p in (HTLC_MIN, 5_000, 20_000, 49_999):
        thr = top_rate(p)
        hi = [t is not None and t > thr for t in trail]
        # blocks until the level is back at or below thr
        wait = [0] * n
        for i in range(n - 1, -1, -1):
            if hi[i]:
                wait[i] = (wait[i + 1] + 1) if i + 1 < n else 10 ** 9
        m = [i for i in range(HALF, n) if hi[i]]
        base = n - HALF
        fails = [sum(wait[i] > h for i in m) for h in holds]
        starts = list(range(HALF, HALF + len(lw) * DAY, DAY))[:len(lw)]
        calm = [k for k, s in enumerate(starts) if s < n and not hi[s]]
        e_all = 100 * sum(x > thr for x in lw) / len(lw)
        e_calm = 100 * sum(lw[k] > thr for k in calm) / max(1, len(calm))
        print(f'| {fmt(p)} | {100 * len(m) / base:.2f}% | ' +
              ' / '.join(f'{100 * f / base:.2f}%' for f in fails) + f' | {e_all:.2f}% / {e_calm:.2f}% |')
    print()


def fingerprint(path):
    return hashlib.sha256(open(path, 'rb').read()).hexdigest()[:16]


def data_sections(p_all, p_3y):
    print(f'<!-- inputs: all-time {fingerprint(p_all)}..., 3y {fingerprint(p_3y)}... (sha256 prefixes) -->\n')
    v_all, y_all = load_series(p_all, 1483228800)
    v_3y, y_3y = load_series(p_3y, 1704067200)
    l72a, l723 = slide(v_all, HALF, 'min'), slide(v_3y, HALF, 'min')
    by_a, by_3 = defaultdict(list), defaultdict(list)
    for i, x in enumerate(l72a):
        by_a[y_all[i]].append(x)
    for i, x in enumerate(l723):
        by_3[y_3y[i]].append(x)
    print('## G. The levels behind the options (highest L72 by year)\n')
    print('| Year | ' + ' | '.join(str(y) for y in range(2017, 2024)) + ' | 2024 (72-block) | 2025 | 2026 |')
    print('|---|' + '---|' * 10)
    print('| Highest L72 | ' + ' | '.join(str(max(by_a[y])) for y in range(2017, 2024)) + ' | ' +
          ' | '.join(str(max(by_3[y])) if by_3.get(y) else '-' for y in (2024, 2025, 2026)) + ' |')
    peak1923 = max(max(by_a[y]) for y in range(2019, 2024))
    print(f'\n2019-2023 peak: {peak1923} (option S23 uses 435); 2024 on the 72-block series: '
          f'{max(by_3[2024])} (S24 uses 506); worst since 2017: {max(l72a)} (SALL uses 932).\n')
    print('## G2. Burn zones by year for the owner\'s sizes, today and under each cover size\n')
    print('Shares of 72-block windows. "Kept" is the share in which a host that withholds the payment '
          'can keep it: above its own top rate today, above max(own top, r_c) when covered. Under N '
          'it is 0 for every payment below the cap; the burn zones are unchanged under every option '
          '(the member pays today\'s plain rung).\n')
    allt = [(str(y), [y]) for y in range(2017, 2024)] + [('2017-2026', list(range(2017, 2027)))]
    recent = [('2024', [2024]), ('2025-2026', [2025, 2026])]
    series = [('all-time', by_a, allt), ('72-block', by_3, recent)]
    for p in PAYS:
        zone_table(series, p)
    print('1,000 sat is trimmed today: on a confirmed host commitment its amount is fee in every '
          'market (channel.md 4.5), so the host never keeps it; the zones above are those it would '
          'have if it were untrimmed (D-claimfuture-9).\n')
    life_table(v_all, v_3y)
    print('## I. Settle later in a spike\n')
    print('An arriving payment waits unreleased while the 72-block level just observed is above its '
          'own top rate; it fails back if that lasts beyond the hold. "Lives exposed" is per 33-day '
          'life: releasing only when calm barely changes it, because a host that withholds a release '
          'can wait for a stretch until E.\n')
    hold_table(v_all, 'all-time series, 2017-2026')
    hold_table(v_3y, '72-block series, 2024-2026')


# ---------------------------------------------------------------- self-checks
def check():
    # CLAIM-FUTURE.md 3.1: F = 55,950 at p = 2,220 for the 50,000 floor
    assert allowance(HTLC_MIN, (50_000 - KEEP) / V_PLAIN) == 55_950, allowance(HTLC_MIN, (50_000 - KEEP) / V_PLAIN)
    assert allowance(5_000, (50_000 - KEEP) / V_PLAIN) == 53_170
    assert allowance(10_000, (50_000 - KEEP) / V_PLAIN) == 48_170
    # a payment whose plain ladder reaches r_c needs no allowance
    assert allowance(70_000, 435.0) == 0
    # B2: the member receives today's plain rung at every rate, and never less than 660
    for key, _, r_c in OPTIONS:
        for p in (HTLC_MIN, 5_000, 20_000, 49_999):
            F = allowance(p, r_c)
            for r in (0.11, 1, 5, 12.4, 30, 100, 300, r_c):
                fee, m, a, refund, recv = b2_split(p, F, r)
                assert recv == b2_member_amount(p, r) >= 2 * KEEP, (key, p, r)
                assert 0 <= a <= max(F, 0) or F == 0, (key, p, r, a, F)
                assert refund >= 0
    # the zone bounds of #368 2.3a for the 50,000 floor
    L, L43, L2 = zones_of(50_000)
    assert abs(L - 163.4) < 0.1 and abs(L43 - 217.9) < 0.1 and abs(L2 - 326.8) < 0.1
    # sliding helpers
    assert slide([3, 1, 2, 5, 4], 2, 'min') == [1, 1, 2, 4]
    assert slide([3, 1, 2, 5, 4], 2, 'max') == [3, 2, 5, 5]
    print('model.py --check: all checks passed')


def main(argv):
    if len(argv) > 1 and argv[1] == '--check':
        check()
        return
    print('# tools/cover10/model.py output\n')
    section_sizing()
    section_split()
    section_host_cost()
    section_attacks()
    section_noretain()
    section_build()
    if len(argv) > 2:
        data_sections(argv[1], argv[2])


if __name__ == '__main__':
    main(sys.argv)
