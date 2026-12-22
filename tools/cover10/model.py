#!/usr/bin/env python3
"""COVER-1.0.md: host cover for 1.0 -- sizing, theft by members, host cost, alternatives.

usage:
  python3 -I tools/cover10/model.py                      every table (reads tools/cover10/feeseries.csv)
  python3 -I tools/cover10/model.py <frall.json> <fr3y.json>   the same, from other saved copies
  python3 -I tools/cover10/model.py --check              self-checks (no data needed)

feeseries.csv is derived from saved copies of mempool.space's public
/api/v1/mining/blocks/fee-rates/all (groups of about 147 blocks) and .../3y (about 72 blocks),
fetched 2026-12-20, the copies FEE-TIMING.md (#368) reads; its header names their sha256. Other
copies given on the command line are untrusted input and only read. Nothing is fetched.

Sizes and rules carried from the notes the document cites:
  plain claim rung 152 vB, top fee p - 330, member keeps 660 at the top (#310 5.1, #354);
  B2's top rung 177 vB (152 + the 2-of-2 leaf's 25, no refund output) and its other rungs
  220 vB (+ the 43-vB refund) (CLAIM-FUTURE.md 3.1, sizes [E]);
  htlc_min 2,220 sat (channel.md 4.6, ladder profile); D = 144, so a stretch must hold
  D/2 = 72 blocks to beat a ladder's top rung (#310 1.4);
  the burn zones of a payment p: L = (p - 330)/304, 4L/3, 2L = its own top rate (#368 2.3a);
  the host's commitment with its anchor child about 380 vB (CLAIM-SAFETY.md 4.3 item 1);
  the host's HTLC-timeout 196 vB today, 163 vB with N's OP_RETURN, and its CPFP child 169 vB
  (136 vB with an OP_RETURN output and no change: the lower bound) (byte counts in section J's notes) [E];
  on the member's own commitment: the host's direct timeout 139 vB, the member's HTLC-success 219 vB
  with its fee inside at R, 8 blocks of margin once P-1 publishes (CLAIM-SAFETY.md 1.5, 5.3) [E];
  max_accepted_htlcs 4 each way (channel.md 7.5); the destroy's window before the host's
  upstream expiry about 152 blocks under (b') (route-hint delta 342 = 46 + 152 + 144).
Host figures from HOST-ECONOMICS.md (#367): the 16-member factory at 5 sat/vB, 5% a year:
  break-even 670 sat a member a month; one forced exit 5,565 sat; commitment floor 1,315 at R = 5.
"""
import csv
import hashlib
import json
import math
import os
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
MARGIN = 1.05          # sizes are the measured peak + 5% (rev369a L1, rev369b L2)

# the host's own transactions [C: CLAIM-SAFETY.md 4.3; E: byte counts in section J]
V_COMMIT = 380         # the host's commitment with its anchor child
V_TO = 196             # today's HTLC-timeout (version 3, zero fee, 2-of-2 leaf, keyed anchor)
V_TO_N = 163           # the same with output 0 an OP_RETURN (script 6a): 104 non-witness bytes
V_CHILD = 169          # its CPFP child: the 330 anchor + one host coin, one change output
V_CHILD_MIN = 136      # the smallest child: the same two inputs, one OP_RETURN output, no change (rev369a RC1-L2)
V_PKG = V_TO + V_CHILD          # 365: today's timeout package with a change output
V_PKG_MIN = V_TO + V_CHILD_MIN  # 332: the smallest timeout package (the lower bound in section J)
V_PKG_N = V_TO_N + V_CHILD      # 332: N's destroy package
PATH_LOST = (1_670, 5_420)      # prepaid path fees lost at R = 5: solo tree, 4-member tree (#310 1.5, 4.3)
CALM = 5               # sat/vB
INCR = 1               # Bitcoin Core's incremental relay fee, sat/vB (BIP 125 rule 4)
# the member's own commitment (section L) [C: channel.md 4.3 "Received payment"; CLAIM-SAFETY.md 5.3; E]
V_TO_DIRECT = 139      # the host's direct timeout on it: script path, one signature, one P2TR output
V_SUCC = 219           # the member's HTLC-success with its fee inside at R, host-funded (CLAIM-SAFETY.md 5.3)
M_OWN = 8              # M_safe + M_lag: the own route's margin once taken (CLAIM-SAFETY.md 1.5, 9.1 item 10)

# #367 HOST-ECONOMICS.md, 16 members, 5 sat/vB, R = 5, 5% a year [C, #367 3.4, 3.2]
H_BREAKEVEN = 670
H_FORCED_EXIT = 5_565
H_LOCK = 101_765
H_COMMIT_FLOOR = 1_315
CHANNEL_SAT = 100_000
ROOM = CHANNEL_SAT - H_COMMIT_FLOOR     # 98,685: the most a member can have pending or held
H_JOIN_FEE_MAX = 2_000   # terms.md term 64, T1 allows 0 to 2,000 per factory
MAX_HTLC = 4             # channel.md 7.5: max_accepted_htlcs, 1.0.0 default and maximum
W_DESTROY = 152          # blocks between the destroy's validity and the upstream expiry - margin

PAYMENTS_A_MONTH = 25    # [A] 300 small payments a member a year (CLAIM-FUTURE.md 3.3)
CRASH = (1 / 1_300_000, 1 / 60_000)   # [A] #310 1.5's tree-drop rate, a crash proxy, per payment
SILENT = (1e-5, 1e-4, 1e-3)           # [A] a phone silent between commit and settle past the deadline
GRIEF = (0.001, 0.01)                 # [A] griefing seats a seat-month
NCAP = (10_000, 49_999, 66_999, None)  # N's fixed cap options; None = every untrimmed payment

HERE = os.path.dirname(os.path.abspath(__file__))
SERIES = os.path.join(HERE, 'feeseries.csv')


def top_rate(p):
    """A coinless claim's top rate (#310 5.1): fee p - 330 on 152 vB."""
    return (p - KEEP) / V_PLAIN


def zones_of(p):
    """#368 2.3a: L, 4L/3, 2L of a payment p (unrounded)."""
    L = (p - KEEP) / 304
    return L, 4 * L / 3, 2 * L


# ---------------------------------------------------------------- sizing options
# Each option is the claim's top rate r_c that a covered payment's ladder reaches: a measured
# peak of the 72-block level (L72) + 5%, from feeseries.csv (section G checks them).
PEAK_1923, PEAK_24, PEAK_ALL = 436, 504, 932      # measured, feeseries.csv (section G)
OPTIONS = (
    ('S50', 'match the 50,000 floor', (50_000 - KEEP) / V_PLAIN),
    ('S23', '2019-2023 peak + 5%', float(math.ceil(MARGIN * PEAK_1923))),
    ('S24', '2024 halving + 5%', float(math.ceil(MARGIN * PEAK_24))),
    ('SALL', 'all history + 5%', float(math.ceil(MARGIN * PEAK_ALL))),
)
S23_STRICT = float(PEAK_1923)    # the strict reading, no margin (knife-edge, rev369a L1)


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


def keep_cost(p, commit_rate=None, path=PATH_LOST[0], pkg=V_PKG_MIN):
    """Lower bound on what a host pays to keep a withheld payment p today (section J).
    Its timeout package must confirm while the market is above p's top rate, or replace the
    member's live top rung (feerate above it, absolute fee above p - 330): at least pkg x r_top.
    pkg is the smallest package (332 vB: an OP_RETURN child, no change; rev369a RC1-L2).
    Its commitment (380 vB) confirms at commit_rate (None: already on chain, sunk) and it loses
    the prepaid path it publishes (path; 0 if already on chain)."""
    r = top_rate(p)
    c = pkg * r
    if commit_rate is not None:
        c += V_COMMIT * commit_rate + path
    return c


def miner_gain(p, r_m):
    """A host that mines, or pays a pool out of band, to include its zero-fee 196-vB timeout and leave
    out the member's live top rung (152 vB, fee p - 330), its commitment already on chain (sunk).
    r_m is the lowest rate that block would otherwise include (rev369a RC1-M1, rev369b R1-Nit).
    If r_m <= r_top the rung would be in that block, so leaving it out forfeits p - 330 and the extra
    44 vB costs 44 r_m: gain 330 - 44 r_m. If r_m > r_top the rung is not in the block anyway and
    the timeout's space costs 196 r_m > p."""
    r_top = top_rate(p)
    if r_m <= r_top:
        return KEEP - (V_TO - V_PLAIN) * r_m
    return p - V_TO * r_m


def first_seen_gain(p):
    """The rung absent from mempools (evicted in a spike), the host's package enters first. To stop
    the rung replacing it later (BIP 125 rules 3 and 4: the rung must pay the package's absolute fee
    plus INCR x 152), the package must pay more than p - 330 - 152 x INCR: the host keeps at most
    330 + 152 x INCR (rev369a RC1-M2, rev369b R1-L1). Commitment sunk."""
    return KEEP + V_PLAIN * INCR


def own_commit_keep(p, R, r):
    """The member's own commitment on chain (P-1, the explicit confirm, or a payer's extra blocks) and
    its HTLC-success (fee V_SUCC x R inside, nothing else to bump with) still unconfirmed at h. The
    host's direct timeout (single key, 1 CSV, lock time h) must replace the success in mempools
    (absolute fee at least V_SUCC x R + INCR x its size, rate above R) and confirm at the market r.
    Returns (cost, the host's net)."""
    cost = max(V_TO_DIRECT * r, V_SUCC * R + INCR * V_TO_DIRECT)
    return cost, p - cost


def destroyed(cap, k):
    """N: the most one seat can make the host destroy in one close: k sub-cap payments pending
    at once, never more than the receiving room (L2, L3, L4)."""
    per = (HTLC_MIN if cap is None else cap)
    if cap is None:
        return ROOM
    return min(k * per, ROOM)


def n_incident(cap, k, rate):
    """(destroyed value, destroy fees, the close) for one griefing close at a fee rate."""
    v = destroyed(cap, k)
    n = k if cap is not None else min(MAX_HTLC, max(1, ROOM // HTLC_MIN))
    fees = n * V_PKG_N * rate
    close = H_FORCED_EXIT * rate / 5
    return v, fees, close


def usd(sat, price):
    return sat * price / 1e8


def fmt(x):
    return f'{x:,.0f}'


def capname(cap):
    return 'every untrimmed' if cap is None else fmt(cap)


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
    fs = allowance(HTLC_MIN, S23_STRICT)
    print(f'Without the margin, S23 at the measured peak itself ({S23_STRICT:.0f}) would need F = {fmt(fs)}; '
          f'the first version of this note used 435 from another fetch (F = 75,105).\n')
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
        g = [F * x for x in GRIEF]
        q = [(F + 330) * x for x in (0.001, 0.01, 0.05)]
        s = cap5 + hon_hi + g[0] + q[0]
        print(f'| {key} | {fmt(F)} | {fmt(cap5)} / {fmt(cap10)} | {hon_lo:.2f} .. {hon_hi:.0f} | '
              f'{fmt(g[0])} / {fmt(g[1])} | {fmt(q[0])} / {fmt(q[1])} / {fmt(q[2])} | {fmt(s)} | '
              f'+{100 * s / H_BREAKEVEN:.0f}% |')
    print()
    print('Worst case per factory life (every seat a miner-colluding member, one claim each): '
          + '; '.join(f'{k} {fmt(16 * (allowance(HTLC_MIN, r) + 330))} (16 seats), '
                      f'{fmt(64 * (allowance(HTLC_MIN, r) + 330))} (64)' for k, _, r in OPTIONS) + '.\n')
    q_room = H_JOIN_FEE_MAX - H_BREAKEVEN
    print('Joining-fee room after #367\'s break-even: 2,000 - 670 = ' + fmt(q_room) + '; less S23\'s capital at 5%, '
          f'{fmt(q_room - allowance(HTLC_MIN, OPTIONS[1][2]) * 0.05 / 12)}, which covers miner-colluding seats up to q = '
          f'{100 * (q_room - allowance(HTLC_MIN, OPTIONS[1][2]) * 0.05 / 12) / (allowance(HTLC_MIN, OPTIONS[1][2]) + 330):.2f}% a seat-month.\n')
    print('If F competes with the receiving room instead (no extra capital), the member\'s room '
          'falls by F while a covered payment is pending, and a member that has received more than '
          'channel_sat - F - the commitment floor (1,315 at R = 5, #367) has no room left for F: '
          + '; '.join(f'{k} {fmt(ROOM - allowance(HTLC_MIN, r))}' for k, _, r in OPTIONS[:3])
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


def section_keep():
    print('## J. What keeping a withheld payment costs a host today, on the host\'s commitment '
          '(rev369a M1, RC1-M1, RC1-L2)\n')
    print('To keep p, the host must (1) confirm its commitment (380 vB with its anchor child) so that '
          'the stretch covers the ladder\'s top half, and (2) confirm its HTLC-timeout package after '
          'conf + D, before the member\'s top rung. The smallest package is ' + f'{V_PKG_MIN} vB (the '
          f'{V_TO}-vB zero-fee timeout and a {V_CHILD_MIN}-vB child with an OP_RETURN output and no change; '
          f'{V_PKG} vB with change). While the market is above p\'s top rate r_top the package pays at '
          'least the market; once the market falls below r_top it must replace the member\'s live top '
          'rung (a higher feerate, and more than its p - 330 absolute fee). Either way at least '
          f'{V_PKG_MIN} x r_top = {V_PKG_MIN / V_PLAIN:.2f} (p - 330), more than p for every p above 611. '
          'Even the timeout alone at r_top, 196 x r_top = 1.29 (p - 330), is more than p for every p of '
          '1,478 and up, whatever the child. Lower bounds, at the 5-sat/vB path cost '
          f'of the solo tree ({fmt(PATH_LOST[0])}; {fmt(PATH_LOST[1])} for the 4-member tree):\n')
    print('| Payment | r_top | Commitment in the stretch: cost / net | Commitment already on chain '
          '(sunk): cost / net | Predictable spike, commitment in calm at 5 / 20 sat/vB: net | Towers down or '
          'host-run and member asleep (no live rung; calm 5 sat/vB): net, solo / 4-member path |')
    print('|---|---|---|---|---|---|')
    for p in (HTLC_MIN, 5_000, 10_000, 20_000, 49_999, 67_000):
        r = top_rate(p)
        c1 = keep_cost(p, commit_rate=r)
        c0 = keep_cost(p)
        n5 = p - keep_cost(p, commit_rate=5)
        n20 = p - keep_cost(p, commit_rate=20)
        tw = [p - ((V_COMMIT + V_PKG_MIN) * CALM + path) for path in PATH_LOST]
        print(f'| {fmt(p)} | {r:.1f} | {fmt(c1)} / {fmt(p - c1)} | {fmt(c0)} / {fmt(p - c0)} | '
              f'{fmt(n5)} / {fmt(n20)} | {fmt(tw[0])} / {fmt(tw[1])} |')
    print()
    print('Byte counts [E]. Today\'s HTLC-timeout: 137 non-witness bytes (version, 1 input, output 0 '
          'P2TR 43, keyed anchor P2TR 43, lock time) and 236 witness units (two signatures, the 68-byte '
          '2-of-2 leaf, a 33-byte control block, counts and marker): 784 WU = 196 vB. N\'s: output 0 '
          'an OP_RETURN of script 6a (10 bytes): 104 non-witness bytes, 652 WU = 163 vB. The child: '
          'two key-path inputs (the 330 anchor and one host coin) and one P2TR output: 135 non-witness '
          'bytes and 134 witness units, 169 vB; with an OP_RETURN output instead, 102 bytes, 136 vB. '
          'A regtest measures them (COVER-1.0.md 6.4, HH-N14).\n')
    print('### J2. A host that mines, or pays a pool out of band; a host first in the mempool '
          '(commitment sunk)\n')
    print('A mining host (or one paying a pool to include its timeout and leave out the rung) gives up '
          'the rung\'s p - 330 whenever the rung would have been in that block (r_m <= r_top), so it gains '
          f'330 - 44 r_m, positive only below {KEEP / (V_TO - V_PLAIN):.1f} sat/vB. If r_m > r_top the '
          'rung is not in the block anyway, and the timeout\'s 196 vB cost more than p. A host whose package '
          'enters first while the rung is out of mempools must pay more than p - 330 - 152 x 1 so that the '
          f'rung cannot replace it: it keeps at most {first_seen_gain(0)} sat. Without a sunk commitment '
          'each is a loss (380 vB at 1 sat/vB alone is 380).\n')
    print('| Payment | r_top | Mining or pool, r_m = 1 / 2 / 5 / 7 / r_top / 2 r_top: host\'s net | First seen: at most |')
    print('|---|---|---|---|')
    for p in (HTLC_MIN, 5_000, 10_000, 49_999):
        r = top_rate(p)
        g = [miner_gain(p, x) for x in (1, 2, 5, 7, r, 2 * r)]
        print(f'| {fmt(p)} | {r:.1f} | ' + ' / '.join(fmt(x) for x in g) + f' | {first_seen_gain(p)} |')
    print()


def section_own():
    print('## L. The member\'s own commitment on chain (rev369a RC1-H1, rev369b R1-H1)\n')
    print('On the member\'s commitment the host\'s timeout for a payment the host offered is the direct '
          'single-key leaf `<host_htlcpubkey> CHECKSIGVERIFY 1 CSV VERIFY <h> CLTV` (channel.md 4.3, '
          '"Received payment"): nothing pre-signed, no D, no ladder. The member\'s HTLC-success carries a '
          f'fixed fee at R inside ({V_SUCC} vB x R, CLAIM-SAFETY.md 5.3). Once P-1 publishes, the success '
          f'has {M_OWN} blocks of margin before h (CLAIM-SAFETY.md 1.5). If it is still unconfirmed at h '
          '(fees above R for about 9 blocks during the path), the host\'s direct timeout replaces it: '
          f'absolute fee at least {V_SUCC} R + {V_TO_DIRECT} (BIP 125 rules 3 and 4), at the market rate r. '
          'The host has the preimage from the fulfil and has already been paid upstream, so it keeps p '
          'less that fee. The prepaid path and the member commitment\'s fee at R are the host\'s, lost '
          'whether or not it keeps p.\n')
    print('| Payment | R = 5: market r = 6 / 10 / 20 / 50 / 100 | R = 20: r = 21 / 50 / 100 / 200 |')
    print('|---|---|---|')
    for p in (HTLC_MIN, 5_000, 10_000, 20_000, 49_999):
        a = [own_commit_keep(p, 5, r) for r in (6, 10, 20, 50, 100)]
        b = [own_commit_keep(p, 20, r) for r in (21, 50, 100, 200)]
        print(f'| {fmt(p)} | ' + ' / '.join(f'{fmt(n)}' for c, n in a) + ' | ' +
              ' / '.join(f'{fmt(n)}' for c, n in b) + ' |')
    print()
    print('Host\'s net = p - max(139 r, 219 R + 139) [R; sizes E]. The host\'s fee: ' +
          ', '.join(f'{fmt(own_commit_keep(0, 5, r)[0])} at r = {r}' for r in (6, 10, 20, 50, 100)) +
          ' (R = 5). Against the host\'s commitment (section J) there is no outbid: the success\'s fee '
          'is fixed, and a coinless member has nothing to raise it with. Profitable for every p above '
          f'{fmt(own_commit_keep(0, 5, 6)[0])} at R = 5 ({fmt(own_commit_keep(0, 20, 21)[0])} at R = 20). The direct spend: 94 non-witness bytes '
          '(1 input, 1 P2TR output) and 177 witness units (one signature, a 42-byte leaf, a 65-byte '
          'control block, counts and marker): 553 WU = 139 vB [E].\n')


def section_noretain():
    print('## E. N, the no-retain timeout: what griefing and honest timeouts cost the host\n')
    print('Under N the host\'s HTLC-timeout for a payment it offered the member, with amount_msat/1000 '
          'at most the fixed cap, pays output 0 to an OP_RETURN carrying the value. The member always '
          'knows the preimage, so a timeout the host enforces always ends in p lost to the host: '
          'destroyed, or, if the host does not confirm the destroy before its upstream expires, claimed '
          'by the member after the sender was refunded. Policy: the host broadcasts the destroy when '
          f'valid and confirms it within about {W_DESTROY} blocks, before its upstream expiry less a '
          'margin.\n')
    print('### E1. One griefing close, per seat and factory\n')
    print(f'Destroyed value = min(k x cap, the receiving room {fmt(ROOM)}); k = sub-cap payments pending '
          f'at once (at most {MAX_HTLC}, L3; 1 with the host-side limit). Destroy fees: one {V_PKG_N}-vB '
          'package each (TRUC allows one unconfirmed parent per child). The close (commitment and '
          f'path, #367: {fmt(H_FORCED_EXIT)} at 5 sat/vB) scales with the rate. "New under N" is the '
          'destroyed value: the destroy fee replaces today\'s timeout fee, and the close is today\'s.\n')
    print('| Cap | k | Destroyed (new under N) | Absolute at 5 sat/vB: destroyed + fees + close | at 50 | '
          f'at {PEAK_1923} (the 2023 peak) | 16 seats at 5 sat/vB |')
    print('|---|---|---|---|---|---|---|')
    for cap in NCAP:
        for k in ((1, MAX_HTLC) if cap is not None else (MAX_HTLC,)):
            cells = []
            for rate in (CALM, 50, PEAK_1923):
                v, f, c = n_incident(cap, k, rate)
                cells.append(fmt(v + f + c))
            v, f, c = n_incident(cap, k, CALM)
            print(f'| {capname(cap)} | {k} | {fmt(destroyed(cap, k))} | ' + ' | '.join(cells) +
                  f' | {fmt(16 * (v + f + c))} |')
    print()
    print('### E2. Per member a month, and against the joining-fee room\n')
    print(f'Griefing g a seat-month x the absolute calm incident; honest timeouts: {PAYMENTS_A_MONTH} '
          'payments a month x a silent rate x min(cap, 10,000) (a payment lost whole, its destroy fee '
          'replacing today\'s timeout fee). The joining-fee room after #367\'s break-even is '
          f'{fmt(H_JOIN_FEE_MAX - H_BREAKEVEN)} a seat per 30-day factory.\n')
    print('| Cap | k | Griefing g = 0.1% / 1% | Honest, silent 1e-5 / 1e-4 / 1e-3 | Sum (g = 0.1%, silent 1e-4) | '
          'g at which griefing alone fills the room |')
    print('|---|---|---|---|---|---|')
    for cap in NCAP:
        for k in ((1, MAX_HTLC) if cap is not None else (MAX_HTLC,)):
            v, f, c = n_incident(cap, k, CALM)
            inc = v + f + c
            gr = [inc * x for x in GRIEF]
            base = min(cap if cap is not None else 10_000, 10_000)
            hon = [PAYMENTS_A_MONTH * x * base for x in SILENT]
            room = H_JOIN_FEE_MAX - H_BREAKEVEN
            print(f'| {capname(cap)} | {k} | {fmt(gr[0])} / {fmt(gr[1])} | ' +
                  ' / '.join(f'{h:.1f}' for h in hon) + f' | {fmt(gr[0] + hon[1])} | {100 * room / inc:.1f}% |')
    print()
    print('Not counted: the attacker\'s cost, which is one seat (a joining fee of at most 2,000 in T1) and '
          'routing fees; its payment is refunded upstream, and it needs no on-chain action.\n')


def section_compare():
    print('## K. The options compared (per seat, 5 sat/vB unless stated)\n')
    print('| Option | Can a host profit from keeping a small payment? | Member-facing claim | Host capital | '
          'Griefing per seat and factory (absolute; new) | Honest cost, member-month (silent 1e-4) | '
          'Build on 1.0\'s path [E] |')
    print('|---|---|---|---|---|---|---|')
    s23 = allowance(HTLC_MIN, OPTIONS[1][2])
    rows = []
    rows.append(('Today (gates G1-G5, floor, LH-1), without the 1.0 hold', 'Yes on the member\'s own commitment '
                 '(section L: p - max(139 r, 219 R + 139)); otherwise only with no live rung (every tower down or '
                 'host-run and the phone off for about a day: p above about 5,200 to 9,000 at 5 sat/vB), or a few '
                 'hundred sat with a sunk commitment (J2)', 'Not true as worded (section L)', '0',
                 'close + timeout fee (p recovered)', '0', 'the gates'))
    rows.append(('Today + the 1.0 hold (D-cover10-26) + the rung resend (D-cover10-28)', 'Only with no live rung '
                 '(p above about 5,200 to 9,000), or at most about 480 sat with a sunk commitment (J2)',
                 'COVER-1.0.md 6.2, exceptions named', '0', 'close + timeout fee (p recovered)', '0',
                 'the gates, + about 300-700 lines inside CE-3'))
    for cap, k, label in ((10_000, MAX_HTLC, 'N fixed, cap 10,000, no concurrency limit'),
                          (10_000, 1, 'N fixed, cap 10,000, host limit k = 1'),
                          (49_999, 1, 'N fixed, cap 49,999, host limit k = 1'),
                          (None, MAX_HTLC, 'N on every untrimmed payment')):
        v, f, c = n_incident(cap, k, CALM)
        hon = PAYMENTS_A_MONTH * SILENT[1] * min(cap if cap is not None else 10_000, 10_000)
        rows.append((label, 'No, below the cap (with the hold and the overpay rule)', 'Cannot keep any payment '
                     'below the cap, whatever the fees', '0', f'{fmt(v + f + c)}; {fmt(v)} new', f'{hon:.0f}',
                     '+2,000-4,000 lines, 2 PRs, partly after #354'))
    v, f, c = n_incident(10_000, 1, CALM)
    rows.append(('N one-slot (rev369b 2), cap 10,000', 'No, below the cap', 'As N', '0', f'{fmt(v + f + c)}; {fmt(v)} new',
                 'less than N fixed: the window runs from the N mark to the fulfil, G3\'s wait included [A]',
                 '+3,000-5,000, a protocol flag'))
    rows.append((f'B2 at S23 (F = {fmt(s23)})', 'Above r_c only (and a member with a pool profits)', 'Covered while F fits',
                 f'+{fmt(s23)} a channel', f'F + 330 = {fmt(s23 + 330)} to a pool', 'capital ' + fmt(s23 * 0.05 / 12), '+6,000-9,000, 3 PRs'))
    rows.append(('Settle later in a spike', 'As today', 'As today; fails back a quarter to two-fifths of small '
                 'payments in 2017-2023 markets', '0', 'as today', '0', 'small'))
    rows.append(('Host limit k = 1 alone (no N)', 'As today (G1 already allows one release)', 'As today', '0',
                 'as today', '0', 'small'))
    for r in rows:
        print('| ' + ' | '.join(r) + ' |')
    print()


def section_build():
    print('## F. Build size, rough [E]\n')
    rows = (
        ('Release gates G1-G5 (#359 Precondition)', '#354 (+3,489 / -175, GitHub\'s count) + #361 (+3,681 / -228) + '
         'CE-2/CE-3/T-1..T-3 and the climb (about 2 more pieces)', '12,000-14,000', 4),
        ('B2 (CLAIM-FUTURE.md 3.2a, 5)', 'spec pass; 2-of-2 leaf; host rung signatures in every update; '
         'member checks (about 21 signatures an update); signer rules on both sides; journal record; '
         'claim blob about 2.3x; towers; restore; terms; vectors; regtest; HH cases; signet', '6,000-9,000', 3),
        ('The 1.0 hold on the member\'s own commitment (D-cover10-26), inside CE-3', 'CLAIM-SAFETY.md 1.5, 5.3, '
         'CS-23c, D-claimsafe-17 and -24; exit.md 6.1 (user, payment_on_chain); local-api.md 16.3; chan_claim.c '
         '(gz_chcl_released never due for a released, unsettled payment; gz_chcl_package refuses an HTLC-success '
         'from the own commitment for any payment the host has not settled); exitslot.c (user leave held); '
         'tests CS-23c rewritten, HH-O1 to HH-O4', '300-700', '0 (inside CE-3)'),
        ('The rung resend (D-cover10-28), inside TB-L4', 'resend the highest matured rung every block and on '
         'every drop of the node\'s minimum mempool fee and on seeing a conflicting spend; TWR test', '100-300',
         '0 (inside TB-L4)'),
        ('N fixed (section E)', 'spec pass (channel.md 4.6 term, 5.1, 7.3, 7.4, 10.3, 11.2; CLAIM-SAFETY.md 1.5 and '
         'P-1; payment.md PM-15); chan_tx.c / chan_htlc.c (the timeout shape), chan_penalty.c (no target 2 for a '
         'destroyed output), signer/chan_sign.c and policy.c (one rule at every commitment number), the tower '
         'state blob (signer/tower.c, 11.2), chan_claim.c (the absolute hold), the host\'s destroy-and-CPFP '
         'policy and its upstream accounting, the cap term and its vectors, the overpay fail-back, the '
         'host-side limit; vectors; a CI regtest; HH cases', '2,000-4,000', 2),
    )
    print('| Piece | What | Lines, code + tests [E] | Pull requests [E] |')
    print('|---|---|---|---|')
    for a, b, c, d in rows:
        print(f'| {a} | {b} | {c} | {d} |')
    print()


# ---------------------------------------------------------------- fee history
def check_rows(d):
    for x in d:
        for k in ('avgHeight', 'timestamp', 'avgFee_50'):
            if isinstance(x[k], bool) or not isinstance(x[k], (int, float)):
                raise ValueError('bad number in input')


def expand(d, gapcap=400):
    """Per-block expansion of a fee-rates series, lagged as tools/feetime/common.py load_groups
    (each group repeated up to the next group): returns (medians, years)."""
    v, yr = [], []
    for a, b in zip(d, d[1:]):
        g = max(1, min(gapcap, b['avgHeight'] - a['avgHeight']))
        y = time.gmtime(a['timestamp']).tm_year
        v.extend([a['avgFee_50']] * g)
        yr.extend([y] * g)
    v.append(d[-1]['avgFee_50'])
    yr.append(time.gmtime(d[-1]['timestamp']).tm_year)
    return v, yr


def load_json(path, start_ts):
    d = json.load(open(path))
    check_rows(d)
    return expand([x for x in d if x['timestamp'] >= start_ts])


def load_csv(path):
    rows = {'all': [], '3y': []}
    with open(path) as f:
        for row in csv.DictReader(line for line in f if not line.startswith('#')):
            rows[row['series']].append({k: int(row[k]) for k in ('avgHeight', 'timestamp', 'avgFee_50')})
    return expand(rows['all']), expand(rows['3y'])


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
    print('| Year (series) | Below L | L to 4L/3 | 4L/3 to 2L (today) | **Above 2L: a host can keep it, at a '
          'loss (today)** | Above r_c: S50 / S23 / S24 / SALL |')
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


def pct(lst, q):
    s = sorted(lst)
    return s[min(len(s) - 1, int(q * len(s)))]


def life_table(v_all, v_3y):
    print(f'## H. Per {LIFE_DAYS}-day factory life: share of lives in which a host that withholds one '
          'released payment can keep it (the host picks the moment, #310 4.2), and what that costs it\n')
    la, l3 = life_levels(v_all), life_levels(v_3y)
    la2, l32 = life_levels(v_all, half=D), life_levels(v_3y, half=D)
    print('| Payment | Today: 2017-2026 / 2024-2026 | Today at D = 288 | B2 S50 | S23 | S24 | SALL | '
          'N, cap 10,000 (with the hold) | The host\'s cost to keep it, at least (commitment in the stretch / sunk) |')
    print('|---|---|---|---|---|---|---|---|---|')

    def sh(lst, r):
        return 100 * sum(x > r for x in lst) / len(lst)
    for p in (HTLC_MIN,) + PAYS[1:] + (50_000, 67_000):
        r = top_rate(p)
        cells = [f'{sh(la, r):.2f}% / {sh(l3, r):.2f}%', f'{sh(la2, r):.2f}% / {sh(l32, r):.2f}%']
        for _, _, rc in OPTIONS:
            rr = max(r, rc)
            cells.append(f'{sh(la, rr):.2f}% / {sh(l3, rr):.2f}%')
        cells.append('0 / 0 (by construction)' if p <= NCAP[0] else f'{sh(la, r):.2f}% / {sh(l3, r):.2f}% (above the cap)')
        cells.append(f'{fmt(keep_cost(p, commit_rate=r))} / {fmt(keep_cost(p))}')
        print(f'| {fmt(p)} | ' + ' | '.join(cells) + ' |')
    print(f'\n({len(la)} lives on the whole series from 2017, {len(l3)} on the 72-block series from 2024.)\n')
    print('### H2. The destroy\'s fee rate under N: the highest level held for 152 blocks in a life '
          '(the host confirms the destroy at the cheapest block of its window)\n')
    print('| Series | Median life | 90th percentile | Worst life | One destroy package (332 vB) at the worst | '
          'Four at the worst |')
    print('|---|---|---|---|---|---|')
    for name, v in (('2017-2026', v_all), ('2024-2026', v_3y)):
        lw = life_levels(v, half=W_DESTROY)
        w = max(lw)
        print(f'| {name} | {pct(lw, 0.5)} | {pct(lw, 0.9)} | {w} | {fmt(V_PKG_N * w)} | {fmt(4 * V_PKG_N * w)} |')
    print()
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


def p1_rise(v, R, k):
    """Section L2, crude: among blocks whose level is at most R/2 (when an open own route fires P-1),
    the share after which more than M_OWN of the next k + M_OWN blocks are above R, so that a path of
    k steps at R cannot finish before h. The series are averages of 72- or 147-block groups, so swings
    shorter than a group are invisible: a lower bound, not a measurement."""
    n = len(v) - (k + M_OWN)
    trig = [i for i in range(n) if v[i] <= R / 2]
    if not trig:
        return 0, 0.0
    w = k + M_OWN
    above = [1 if x > R else 0 for x in v]
    run = sum(above[:w])
    hits = 0
    pref = [0]
    for x in above:
        pref.append(pref[-1] + x)
    for i in trig:
        if pref[i + w] - pref[i] > M_OWN:
            hits += 1
    return len(trig), hits / len(trig)


def fingerprint(path):
    return hashlib.sha256(open(path, 'rb').read()).hexdigest()[:16]


def data_sections(series, label):
    (v_all, y_all), (v_3y, y_3y) = series
    print(f'<!-- inputs: {label} -->\n')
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
    peak24, peakall = max(by_3[2024]), max(l72a)
    print(f'\n2019-2023 peak: {peak1923}; 2024 on the 72-block series: {peak24}; worst since 2017: {peakall}. '
          f'Options (peak + 5%): S23 {math.ceil(MARGIN * peak1923)}, S24 {math.ceil(MARGIN * peak24)}, '
          f'SALL {math.ceil(MARGIN * peakall)}.')
    if (peak1923, peak24, peakall) != (PEAK_1923, PEAK_24, PEAK_ALL):
        print(f'**These inputs differ from feeseries.csv** (436 / 504 / 932): the arithmetic sections '
              f'above still use the committed peaks.')
    print()
    print('## G2. Burn zones by year for the owner\'s sizes, today and under each cover size\n')
    print('Shares of 72-block windows. "Above 2L" is the share in which a host that withholds the payment '
          'can keep it, today at a cost above p (section J); under a cover size, above max(own top, r_c). '
          'Under N it is 0 below the cap; the burn zones are unchanged under every option '
          '(the member pays today\'s plain rung).\n')
    allt = [(str(y), [y]) for y in range(2017, 2024)] + [('2017-2026', list(range(2017, 2027)))]
    recent = [('2024', [2024]), ('2025-2026', [2025, 2026])]
    srs = [('all-time', by_a, allt), ('72-block', by_3, recent)]
    for p in PAYS:
        zone_table(srs, p)
    print('### G3. How often fees take most of a small payment (rev369a RC1-M3, rev369b R1-M1)\n')
    print('Shares of 72-block windows with the level between L and 2L (the member keeps from about '
          '(p + 330)/2 down to 660) and above 2L (it keeps 660, or nothing if the host times out at a '
          'loss to itself), by the payment\'s L = (p - 330)/304.\n')
    print('| Payment | L (sat/vB) | 2024: L to 2L / above 2L | 2017-2026: L to 2L / above 2L |')
    print('|---|---|---|---|')
    for p in (HTLC_MIN, 5_000, 10_000, 20_000):
        L, _, L2 = zones_of(p)
        out = []
        for by, ys in ((by_3, [2024]), (by_a, list(range(2017, 2027)))):
            v = [x for y in ys for x in by.get(y, [])]
            out.append(f'{100 * sum(L < x <= L2 for x in v) / len(v):.1f}% / {100 * sum(x > L2 for x in v) / len(v):.1f}%')
        print(f'| {fmt(p)} | {L:.1f} | {out[0]} | {out[1]} |')
    print()
    print('1,000 sat is trimmed today: on a confirmed host commitment its amount is fee in every '
          'market (channel.md 4.5), so the host never keeps it; the zones above are those it would '
          'have if it were untrimmed (D-claimfuture-9).\n')
    life_table(v_all, v_3y)
    print('## L2. P-1 then fees above R: a crude lower bound from the group averages\n')
    print('Of the blocks whose level is at most R/2 (when an open own route fires), the share after which more '
          f'than {M_OWN} of the next k + {M_OWN} blocks are above R (k = 4, solo tree path; k = 6, 4-member '
          'tree). Group averages hide swings shorter than 72 to 147 blocks, and fee rates swing within a day, '
          'so the true share is higher [U]: per-block data is needed (COVER-1.0.md 8).\n')
    print('| R | Series | Blocks at or below R/2 | k = 4 | k = 6 |')
    print('|---|---|---|---|---|')
    for R in (2, 5, 10, 20):
        for name, v in (('all-time 2017-2026', v_all), ('72-block 2024-2026', v_3y)):
            n4, s4 = p1_rise(v, R, 4)
            n6, s6 = p1_rise(v, R, 6)
            print(f'| {R} | {name} | {fmt(n4)} | {100 * s4:.3f}% | {100 * s6:.3f}% |')
    print()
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
    # the first version's S23 (435) gave 75,105 (both reviews reproduced it)
    assert allowance(HTLC_MIN, 435.0) == 75_105
    # the options: measured peak + 5%
    assert [r for _, _, r in OPTIONS[1:]] == [458.0, 530.0, 979.0]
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
    # section J: keeping costs more than p for every untrimmed payment, even with the commitment sunk
    for p in range(HTLC_MIN, 1_000_001, 1_000):
        assert keep_cost(p) > p, p
        assert keep_cost(p, commit_rate=top_rate(p)) > 2 * p, p
        # even a mining host without a child loses if its block's marginal rate is r_top
        assert V_TO * top_rate(p) > p, p
    # the smallest package still costs more than p at r_top (rev369a RC1-L2)
    for p in range(HTLC_MIN, 1_000_001, 1_000):
        assert V_PKG_MIN * top_rate(p) > p, p
    assert abs(V_PKG_MIN / V_PLAIN - 2.18) < 0.01
    # J2: a mining or pool-paying host gains at most 330 - 44 r_m, and nothing at r_m >= 7.5 (RC1-M1)
    for p in (HTLC_MIN, 5_000, 10_000, 49_999, 200_000):
        for r_m in (0.5, 1, 2, 5, 7, 7.5, 8, 20, 100, 500):
            g = miner_gain(p, r_m)
            assert g <= KEEP - 44 * min(r_m, top_rate(p)) + 1e-9, (p, r_m)
            if r_m >= KEEP / (V_TO - V_PLAIN):
                assert g <= 0, (p, r_m)
    assert first_seen_gain(10_000) == 482
    # L: the member's own commitment: the host's direct timeout profits for every p above 219 R + 139
    assert own_commit_keep(10_000, 5, 6) == (1_234, 8_766)
    assert own_commit_keep(2_220, 5, 6)[1] > 0 and own_commit_keep(1_234, 5, 6)[1] == 0
    assert own_commit_keep(49_999, 20, 100)[1] > 0
    # L2 helper
    assert p1_rise([1] * 5 + [9] * 20, 4, 4) == (5, 0.6)
    # transaction sizes [E]: weight units / 4, rounded up
    assert math.ceil((137 * 4 + 236) / 4) == V_TO
    assert math.ceil((104 * 4 + 236) / 4) == V_TO_N
    assert math.ceil((135 * 4 + 134) / 4) == V_CHILD
    assert math.ceil((102 * 4 + 134) / 4) == V_CHILD_MIN
    assert math.ceil((94 * 4 + 177) / 4) == V_TO_DIRECT
    # N: per-seat bound is min(k x cap, room)
    assert destroyed(10_000, 1) == 10_000 and destroyed(10_000, 4) == 40_000
    assert destroyed(49_999, 4) == ROOM == 98_685 and destroyed(None, 4) == ROOM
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
    section_keep()
    section_own()
    section_sizing()
    section_split()
    section_host_cost()
    section_attacks()
    section_noretain()
    section_compare()
    section_build()
    if len(argv) > 2:
        series = (load_json(argv[1], 1483228800), load_json(argv[2], 1704067200))
        label = f'all-time {fingerprint(argv[1])}..., 3y {fingerprint(argv[2])}... (sha256 prefixes)'
    else:
        series = load_csv(SERIES)
        label = f'feeseries.csv {fingerprint(SERIES)}... (sha256 prefix)'
    data_sections(series, label)


if __name__ == '__main__':
    main(sys.argv)
