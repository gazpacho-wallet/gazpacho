#!/usr/bin/env python3
"""COVER-1.0.md: host cover for 1.0 -- sizing, theft by members, host cost, alternatives;
section M (round 3): capped cover with the allowance paying first, settle-later and the combinations.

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
    for F in CAP_ALL:
        rows.append((f'Round 3: capped B2, F = {fmt(F)}, allowance first (+ the hold)', 'As today + the hold; a '
                     f'covered payment loses nothing up to {(KEEP + F) / W_COV:.1f} sat/vB (section M)',
                     f'No loss below {(KEEP + F) / W_COV:.0f} sat/vB for a payment shown covered', 'F free while pending '
                     '(competing)', f'F + 330 = {fmt(F + KEEP)}, by any member', 'under 1', '+5,000-8,000, 3 PRs'))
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
        ('Round 3: capped B2, allowance first (section M; COVER-1.0.md 12.6)', 'spec pass (channel.md 4.3 '
         'leaf variant and refund leaf, 4.5 output p + 330 + F, 4.6 covered payments untrimmed, 5.1 timeout p + F, '
         '9.1 host rung signatures, 9.4 journal record, 10.3 penalties on the larger values, 11.2, 12.3 restore; '
         'terms F, S and the per-factory budget); chan_rungs.c ladder and checker; chan_tx.c / chan_htlc.c; signer '
         'rules on both sides; journal and restore; the claim blob and towers; G2, G3, G5 extended; the host\'s '
         'rung signing, liquidity check and budget; the "covered" state in the API; vectors, HH-C1 to HH-C10, '
         'regtests in CI', '5,000-8,000', 3),
        ('Round 3: settle-later (section M5)', 'the monitor client (two counted servers, the higher reading, '
         '#368 4.1; no code under core/ or wallet/ yet); a release gate G6 before G1; the held state, its '
         'fail-back at h - A and the host waking the phone at calm; local-api states; tests HH-S1 to HH-S4 and '
         'a regtest', '1,700-3,000', '1-2'),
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


# ---------------------------------------------------------------- capped host cover (section M)
# Round 3 (owner, 2026-12-22): the goal is that members do not lose. B2 with a fixed allowance F per
# covered payment, host-presigned rungs, fees only, refund to the host (CLAIM-FUTURE.md 3), with the
# absolute hold (D-cover10-26) in place, so every claim runs on the host's commitment.
CAP_F = (5_000, 10_000, 20_000, 40_000)
F_FLOOR = 55_950        # allowance(2,220, the 50,000 floor's top rate): the floor-matching F (checked)
CAP_ALL = CAP_F + (F_FLOOR,)
M_SIZES = (1_000, 2_220, 5_000, 10_000, 20_000, 49_999)
STEP = 1.5              # #368 2.3a: a claim at level r pays up to 1.5 x r x its vsize (the ladder's step)
W_PLAIN = STEP * V_PLAIN     # 228: the plain rung's fee per sat/vB of level, at the step's worst
W_COV = STEP * V_B2_TOP      # 265.5: the covered rung (177 vB) at the step's worst
H_REL = 46              # the release deadline h - A under (b'), about 7.7 hours (#359 2.3): settle-later's room
H_LONG = 144            # the same with the final-hop delta raised by 98 blocks [P]
ROOM_JOIN = H_JOIN_FEE_MAX - H_BREAKEVEN   # 1,330: the joining-fee room after #367's break-even


def covered(p, F, untrim=False):
    """A payment gets the allowance if its covered top rung reaches at least its plain top rate
    (otherwise the 25-vB 2-of-2 leaf would shorten its reach) and it is untrimmed (or the
    untrimmed-under-cover option, D-cover10-33, is taken)."""
    if F <= 0 or (p < HTLC_MIN and not untrim):
        return False
    return (p - KEEP + F) / V_B2_TOP >= (p - KEEP) / V_PLAIN


def member_pays(p, r, F, split='allowance', untrim=False):
    """What the member pays from p + 330 for a claim at the 72-block level r (the rung confirms at up
    to 1.5 r). None for a trimmed payment (no output: all of p goes to fees)."""
    if p < HTLC_MIN and not (untrim and covered(p, F, untrim)):
        return None
    if not covered(p, F, untrim):
        return min(math.ceil(W_PLAIN * r), p - KEEP)
    cov = math.ceil(W_COV * r) - F
    if split == 'member':        # CLAIM-FUTURE.md 3.1: today's plain rung, more only if F runs out
        return min(p - KEEP, max(math.ceil(W_PLAIN * r), cov))
    return min(p - KEEP, max(0, cov))   # allowance first (D-cover10-30)


def thresholds(p, F=0, split='allowance', untrim=False):
    """(tA, tC, tD, tE): the level up to which the member loses nothing (pays at most the 330 its
    output carries), loses under 75% of p - 330, keeps more than 660, and the top reach (above it,
    held D/2 blocks, the payment can be lost). None for a trimmed payment."""
    if p < HTLC_MIN and not (untrim and covered(p, F, untrim)):
        return None
    q = p - KEEP
    if not covered(p, F, untrim):
        return KEEP / W_PLAIN, 0.75 * q / W_PLAIN, q / W_PLAIN, q / V_PLAIN
    top = (q + F) / V_B2_TOP
    if split == 'member':
        return (min(KEEP / W_PLAIN, (KEEP + F) / W_COV), min(0.75 * q / W_PLAIN, (0.75 * q + F) / W_COV),
                min(q / W_PLAIN, (q + F) / W_COV), top)
    return (KEEP + F) / W_COV, (0.75 * q + F) / W_COV, (q + F) / W_COV, top


def bands(sorted_vals, th):
    """Shares (A no loss, B under 75%, C 75% to all but 660, D all but 660, E can be lost) of the
    sorted levels; a trimmed payment (th None) loses all of p to fees at any level: returned as -1."""
    import bisect
    n = len(sorted_vals)
    if n == 0:
        return None
    if th is None:
        return -1
    c = [bisect.bisect_right(sorted_vals, t) for t in th]
    a, b, cc, d = c
    return (a / n, (b - a) / n, (cc - b) / n, (d - cc) / n, (n - d) / n)


def loss_cells(bd):
    """'loses any / loses 75% or more / can be lost', in percent."""
    if bd == -1:
        return '100 (all, to fees) / 100 / 0'
    A, B, C, Dd, E = bd
    return f'{100 * (1 - A):.2f} / {100 * (C + Dd + E):.2f} / {100 * E:.2f}'


def ladder_rungs(top):
    """Rungs of #310 5.1's schedule (0.11 sat/vB x 1.5 per rung) up to a top rate."""
    return math.ceil(math.log(top / 0.11) / math.log(1.5)) + 1


def m_options(p):
    """(label, F, split, untrim) rows for a payment size."""
    rows = [('today (+ the hold)', 0, 'allowance', False)]
    for F in CAP_ALL:
        rows.append((f'F = {fmt(F)}' + (' (floor-matching)' if F == F_FLOOR else ''), F, 'allowance',
                     p < HTLC_MIN))
    return rows


def section_capped():
    print('## M. Capped host cover (round 3: members do not lose)\n')
    print('B2 with a fixed allowance F per covered payment (CLAIM-FUTURE.md 3: inside the payment output, '
          'host-presigned rungs, fees only, the rest refunded to the host), with the absolute hold '
          '(D-cover10-26) in place, so every claim runs on the host\'s commitment. A claim at the 72-block '
          f'level r pays up to {STEP} x r x its vsize (#368 2.3a): {W_PLAIN:g} r on the plain rung, '
          f'{W_COV:g} r on the covered one. **Allowance first** (D-cover10-30): F pays the fee first and the '
          'member pays only what F cannot. CLAIM-FUTURE.md 3.1\'s split (the member pays today\'s plain rung) '
          'is shown for comparison. A payment is covered when its covered top rung, (p - 330 + F)/177, reaches '
          'at least its plain top rate (p - 330)/152, so F covers payments up to 330 + F x 177/25.\n')
    print('### M1. The levels (sat/vB): no loss up to tA; under 75% of p - 330 up to tC; all but 660 from tD; '
          'can be lost above tE\n')
    print('| Payment | today: tA / tC / tD / tE | ' + ' | '.join(f'F = {fmt(F)}' for F in CAP_ALL) + ' |')
    print('|---|---|' + '---|' * len(CAP_ALL))
    for p in M_SIZES:
        cells = []
        for F in (0,) + CAP_ALL:
            th = thresholds(p, F, untrim=(p < HTLC_MIN and F > 0))
            cells.append('trimmed: all to fees' if th is None else ' / '.join(f'{t:.1f}' for t in th))
        print(f'| {fmt(p)} | ' + ' | '.join(cells) + ' |')
    print()
    print('What the member keeps, by zone (the same edges under every F; F moves the levels): no loss, at least p; '
          'under 75%, from p down to (p + 330) - 0.75 (p - 330); then down to 660; 660; above the top, 660 if the '
          'host lets the rung confirm when fees fall, 0 if it pays more than p to time it out (section J):\n')
    print('| Payment | No loss | Under 75% | 75% to all but 660 | All but 660 | Above the top |')
    print('|---|---|---|---|---|---|')
    for p in M_SIZES:
        q = p - KEEP
        if p < HTLC_MIN:
            print(f'| {fmt(p)} (trimmed today: 0 at any level; covered and untrimmed, D-cover10-33:) | '
                  f'{fmt(p)} to {fmt(p + KEEP)} | {fmt(p)} to {fmt(p + KEEP - 0.75 * q)} | down to 660 | 660 | 660 or 0 |')
            continue
        print(f'| {fmt(p)} | {fmt(p)} to {fmt(p + KEEP)} | {fmt(p)} to {fmt(p + KEEP - 0.75 * q)} | '
              f'{fmt(p + KEEP - 0.75 * q)} to 660 | 660 | 660 or 0 |')
    print()
    print('CLAIM-FUTURE.md 3.1\'s split (member pays today\'s plain rung), F = 20,000, for comparison: ' +
          '; '.join(f'{fmt(p)}: ' + ' / '.join(f'{t:.1f}' for t in thresholds(p, 20_000, 'member'))
                    for p in M_SIZES[1:]) +
          '. tA, tC and tD are today\'s: that split moves only the top, so it changes what members lose '
          'in no zone; it only turns "can be lost" into "keeps 660" up to the covered top.\n')
    print('### M4. Liquidity, the drain and the host-side caps, per F\n')
    print('| F | Covers payments up to | Rungs at 2,220 (top rate) | Cover lapses once the member holds more than | '
          'Drain per seat and factory (F + 330) | 16 / 64 seats | Member-first: public-broadcast break-even '
          'hash share at 2,220 | q a seat-month that fills the 1,330 room | Dedicated capital at 5% a year, a member-month | '
          'Allowance spent on an honest claim at 5 / 50 sat/vB |')
    print('|---|---|---|---|---|---|---|---|---|---|')
    for F in CAP_ALL:
        upto = KEEP + F * V_B2_TOP / (V_B2_TOP - V_PLAIN)
        top = (HTLC_MIN - KEEP + F) / V_B2_TOP
        lapse = ROOM - F - HTLC_MIN
        be = (HTLC_MIN - 2 * KEEP) / (F + HTLC_MIN - KEEP)
        hon = [min(F, math.ceil(W_COV * r)) for r in (5, 50)]
        print(f'| {fmt(F)} | {fmt(min(upto, 10 ** 9))} | {ladder_rungs(top)} ({top:.1f}) | {fmt(lapse)} | '
              f'{fmt(F + KEEP)} | {fmt(16 * (F + KEEP))} / {fmt(64 * (F + KEEP))} | {100 * be:.1f}% | '
              f'{100 * ROOM_JOIN / (F + KEEP):.1f}% | {fmt(F * 0.05 / 12)} | {fmt(hon[0])} / {fmt(hon[1])} |')
    print()
    print('Allowance first, any member can burn F at no cost to itself (it withholds its own routed payment and '
          'broadcasts the highest rung it pays nothing on), so F + 330 per seat and factory is reachable without a '
          'pool. Honest cost: a claim after an honest host close (the crash proxy, 1 in 60,000 to 1,300,000 '
          f'payments, {PAYMENTS_A_MONTH} a month) spends at most the cells above: at 5 sat/vB '
          f'{PAYMENTS_A_MONTH / 60_000 * min(20_000, W_COV * 5):.2f} sat a member a month at F = 20,000; a '
          'member silent before release costs today\'s timeout, and F comes back with it.\n')
    hon5, hon50 = (min(20_000, math.ceil(W_COV * r)) for r in (5, 50))
    print('Honest cost a member-month at F = 20,000, at 5 / 50 sat/vB (RC2-L3, R2-L2): crash proxy (1 in 60,000) '
          f'{PAYMENTS_A_MONTH / 60_000 * hon5:.2f} / {PAYMENTS_A_MONTH / 60_000 * hon50:.2f}; a phone silent '
          'after the host signed its rungs and before the fulfil (the tower\'s climb spends F), at the silent '
          'rate 1e-5 / 1e-3 of D-cover10-15: ' +
          f'{PAYMENTS_A_MONTH * SILENT[0] * hon5:.2f} to {PAYMENTS_A_MONTH * SILENT[2] * hon5:.1f} / '
          f'{PAYMENTS_A_MONTH * SILENT[0] * hon50:.1f} to {PAYMENTS_A_MONTH * SILENT[2] * hon50:.0f}.\n')
    section_budget()


# The per-factory budget B (fix round 3, RC2-M1 / R2-M2). A burn needs the host's rungs, and the host
# signs them only at release, so B counts only covered payments whose rungs are signed and that are not
# settled ("in flight"), each at its worst case F + 330, plus what claims have actually cost the host.
BUDGET_K = 2                 # B = 2 x (F + 330)
FACTORY_SEATS = 16
SETTLE_S = (10, 60)          # [A] an honest release settles in seconds; 60 s is a slow phone
HOUR_BLOCKS = 6


def budget_admit(spent, in_flight, F, k=BUDGET_K):
    """The host may sign the rungs of one more covered payment in a factory only if what claims have
    cost it there plus every in-flight payment at its worst case (F + 330), this one included, stays
    within B = k x (F + 330). Held (unreleased) payments are not counted: they have no rungs."""
    return spent + (in_flight + 1) * (F + KEEP) <= k * (F + KEEP)


def budget_figures(F=20_000, hold_blocks=H_REL):
    """Concurrency figures of the released-only count against the count of round 3 (every pending
    covered payment). Arrivals are Poisson [A]: 16 members x 25 payments a month."""
    lam_f = FACTORY_SEATS * PAYMENTS_A_MONTH / (30.44 * 24)   # arrivals an hour in a factory
    lam_m = PAYMENTS_A_MONTH / (30.44 * 24)                    # to one member
    hold_h = hold_blocks / HOUR_BLOCKS
    m_hold = lam_f * hold_h
    old_third = 1 - math.exp(-m_hold) * (1 + m_hold)           # >= 2 other arrivals during one hold
    old_seat = 1 - math.exp(-lam_m * hold_h)                   # another arrival to the same member
    waits = {}
    for s in SETTLE_S:
        m = lam_f * s / 3600
        waits[s] = (1 - math.exp(-m) * (1 + m), 1 - math.exp(-m))   # wait: no burn / one burn
    return lam_f, m_hold, old_third, old_seat, waits


def section_budget():
    print('### M4b. The per-factory budget B, counting only payments with signed rungs (fix round 3)\n')
    lam_f, m_hold, old_third, old_seat, waits = budget_figures()
    print('Round 3 counted every pending covered payment against B = 2 (F + 330) and S = 1. A payment held by '
          f'settle-later (up to {H_REL} blocks, unreleased) then used up cover: at {lam_f:.2f} arrivals an hour in '
          f'a 16-seat factory [A], a {H_REL}-block hold meets {m_hold:.1f} other arrivals on average; a third '
          f'arrival found B full in {100 * old_third:.0f}% of holds, and S = 1 left the next arrival to the same '
          f'member uncovered in {100 * old_seat:.0f}% of holds. Two seats holding self-routed payments denied '
          'cover to the factory for nothing.\n')
    print('**The fixed count.** A burn spends the allowance through a host-signed rung, and the host signs rungs '
          'only at release. So B counts only covered payments whose rungs are signed and not yet settled, each '
          'at its worst case F + 330, plus what claims have actually cost the host in that factory (F + 330 '
          'counted while a claim is unresolved). S = 1 counts the same payments (G1 already allows one released '
          'payment a channel). Held payments count against neither.\n')
    print('**The bound.** The host signs rungs only if spent + (in flight + 1) x (F + 330) <= B. Each in-flight '
          'payment can cost at most F + 330 (the rungs refund the rest; an unreleased payment times out with p + F). '
          'So at every moment, spent + in flight x (F + 330) <= B, and the host\'s total loss in a factory is at '
          'most B whatever the members do (`--check` runs the rule on random event sequences).\n')
    print('| Settle time of an honest release [A] | A release waits for a slot (no burn yet) | After one burn |')
    print('|---|---|---|')
    for s, (w0, w1) in waits.items():
        print(f'| {s} s | {w0:.1e} of releases, for the other\'s seconds | {w1:.1e} |')
    print()
    print('A waiting release waits seconds, not blocks, and stays covered. Cover ends in a factory only once '
          'claims have cost the host more than B - (F + 330): with B = 2 (F + 330), after one full burn plus '
          'part of another, which needs two seats that each lose their channel (S = 1, the channel ends).\n')


def budget_sim(seed=7, steps=20_000, F=20_000):
    """Random event sequences (offer, release, settle, burn); the admission rule must keep the host's
    total loss within B at every step."""
    import random
    rnd = random.Random(seed)
    B = BUDGET_K * (F + KEEP)
    spent, in_flight, held, worst = 0, 0, 0, 0
    for _ in range(steps):
        ev = rnd.random()
        if ev < 0.3:
            held += 1                                    # an arrival held by settle-later: no rungs
        elif ev < 0.6 and held:
            if budget_admit(spent, in_flight, F):        # release: the host signs the rungs
                held -= 1
                in_flight += 1
        elif ev < 0.85 and in_flight:
            in_flight -= 1                               # settled honestly
        elif in_flight:
            in_flight -= 1                               # a claim or burn on chain
            spent += rnd.randint(0, F + KEEP)
        elif held and rnd.random() < 0.5:
            held -= 1                                    # failed back at h - A
        worst = max(worst, spent + in_flight * (F + KEEP))
        assert spent + in_flight * (F + KEEP) <= B, (spent, in_flight)
    return worst, B


def calm_next(v, T):
    """Settle later's state: nxt[t] is the first block at or after t where both the current level and
    the trailing 72-block level are at or below T (fail closed, #368 4.1); len(v) if none."""
    n = len(v)
    trail = [None] * HALF + slide(v, HALF, 'min')[:-1]
    nxt = [n] * (n + 1)
    for t in range(n - 1, -1, -1):
        hi = v[t] > T or (trail[t] is not None and trail[t] > T)
        nxt[t] = nxt[t + 1] if hi else t
    return nxt


def climb(T):
    """Blocks the ladder needs to reach level T (0.11 sat/vB x 1.5 every 2 blocks, #310 5.1), at most 70."""
    return min(HALF - 2, 2 * max(0, math.ceil(math.log(max(T, 0.11) / 0.11) / math.log(1.5))))


def combo_window(v, yrs, T, H):
    """Per arrival year: (forward levels at release, arrivals, failed back). Without settle-later
    (T None) the level is #368's forward 72-block level from arrival (section G2's windows). With it,
    an arrival waits for calm (calm_next), is failed back after H blocks, and the level is the lowest
    held from the moment the ladder reaches T (climb(T) blocks after release) to release + 72: the best
    case for settle-later, the host's commitment confirming at release."""
    n = len(v)
    by, cnt, fb = defaultdict(list), defaultdict(int), defaultdict(int)
    if T is None:
        fwd = slide(v, HALF, 'min')
        for t in range(HALF, n - HALF):
            by[yrs[t]].append(fwd[t])
            cnt[yrs[t]] += 1
        return by, cnt, fb
    nxt = calm_next(v, T)
    c = climb(T)
    fwd = slide(v, HALF - c, 'min')          # fwd[i] = min v[i .. i + 72 - c)
    for t in range(HALF, n - HALF):
        y = yrs[t]
        cnt[y] += 1
        j = nxt[t]
        if j - t > H or j >= n - HALF:
            fb[y] += 1
        else:
            by[y].append(fwd[j + c])
    return by, cnt, fb


def combo_life(v, T, H):
    """33-day lives, one starting each day, the host picking the worst 72-block stretch: (sorted worst
    levels of the lives whose payment is released, lives, lives failed back). With settle-later the
    payment arriving at the life's start waits for calm and is failed back after H blocks; once
    released, the host can still wait for a stretch until E (the life is counted from release)."""
    l72 = slide(v, HALF, 'min')
    span = LIFE_DAYS * DAY - HALF + 1
    lw = slide(l72, span, 'max')             # lw[i]: worst level of a life starting at block i
    starts = range(0, len(lw), DAY)
    if T is None:
        return sorted(lw[s] for s in starts), len(starts), 0
    nxt = calm_next(v, T)
    out, f = [], 0
    for s in starts:
        j = nxt[s]
        if j - s > H or j >= len(lw):
            f += 1
        else:
            out.append(lw[j])
    return sorted(out), len(starts), f


YEAR_COLS = [(str(y), 'all', [y]) for y in range(2017, 2024)] + [('2024', '3y', [2024]),
                                                                 ('2025-26', '3y', [2025, 2026]),
                                                                 ('2017-2026', 'all', list(range(2017, 2027)))]


def combos_for(p):
    """(label, F, settle-later threshold or None, H) rows: the combinations of round 3, item 3.
    Backing adds nothing for a coinless member, and nothing for anyone under the 1.0 zero-balance gate
    (#347 4.3 item 6), so every row holds with or without it."""
    L = (p - KEEP) / 304
    rows = [('hold (+ backing)', 0, None, 0),
            ('hold + backing + settle-later at L, 46 blocks', 0, L, H_REL),
            ('hold + backing + settle-later at L, 144 blocks', 0, L, H_LONG)]
    for F in CAP_ALL:
        if covered(p, F, untrim=True):
            tA = (KEEP + F) / W_COV
            rows.append((f'capped B2 F = {fmt(F)}, no settle-later', F, None, 0))
            rows.append((f'hold + backing + settle-later at tA + capped B2 F = {fmt(F)}', F, tA, H_REL))
    return rows


def scaled_cells(bd, k):
    """loss_cells for released payments scaled to all arrivals (k = the released share)."""
    if bd == -1:
        return f'{100 * k:.1f} (all) / {100 * k:.1f} / 0'
    if bd is None:
        return '0 / 0 / 0'
    A, B, C, Dd, E = bd
    return f'{100 * k * (1 - A):.2f} / {100 * k * (C + Dd + E):.2f} / {100 * k * E:.2f}'


def combo_tables(series):
    (v_all, y_all), (v_3y, y_3y) = series
    cache_w, cache_l = {}, {}

    def win(T, H):
        if (T, H) not in cache_w:
            cache_w[(T, H)] = (combo_window(v_all, y_all, T, H), combo_window(v_3y, y_3y, T, H))
        return cache_w[(T, H)]

    def life(T, H):
        if (T, H) not in cache_l:
            cache_l[(T, H)] = (combo_life(v_all, T, H), combo_life(v_3y, T, H))
        return cache_l[(T, H)]
    print('### M2. Each F alone (no settle-later): member-loss shares of 72-block windows by year, '
          '"loses anything / loses 75% or more of p - 330 / can be lost" (%)\n')
    print('The moment is the one at which the host\'s commitment confirms (a close at a random time), with '
          '#368\'s forward 72-block level, as in G2. A covered 1,000-sat payment assumes the '
          'untrimmed-under-cover option (D-cover10-33).\n')
    wa, wy = win(None, 0)
    for p in M_SIZES:
        print(f'#### {fmt(p)} sat\n')
        print('| Option | ' + ' | '.join(c[0] for c in YEAR_COLS) + ' |')
        print('|---|' + '---|' * len(YEAR_COLS))
        for label, F, split, untrim in m_options(p):
            th = thresholds(p, F, split, untrim)
            cells = []
            for name, ser, ys in YEAR_COLS:
                by = wa[0] if ser == 'all' else wy[0]
                vals = sorted(x for y in ys for x in by.get(y, []))
                cells.append(loss_cells(bands(vals, th)))
            print(f'| {label} | ' + ' | '.join(cells) + ' |')
        print()
    print('### M3. Per 33-day life, the host picking its moment (spite at a loss to itself): share of lives in '
          'which a withheld payment loses anything / 75% or more / can be lost, 2017-2026 ; 2024-2026 (%)\n')
    print('| Payment | ' + ' | '.join(['today (+ the hold)'] + [f'F = {fmt(F)}' for F in CAP_ALL]) + ' |')
    print('|---|' + '---|' * (1 + len(CAP_ALL)))
    (la, _, _), (l3, _, _) = life(None, 0)
    for p in M_SIZES:
        cells = []
        for label, F, split, untrim in m_options(p):
            th = thresholds(p, F, split, untrim)
            cells.append(loss_cells(bands(la, th)) + ' ; ' + loss_cells(bands(l3, th)))
        print(f'| {fmt(p)} | ' + ' | '.join(cells) + ' |')
    print()
    print('### M5. Combinations: residual member-loss shares by payment and year\n')
    print('Per 72-block window by arrival year, as shares of all arrivals: "loses anything / loses 75% or more '
          '/ can be lost" (%) and, in brackets, the share settle-later fails back (the payer refunded: not a '
          'loss, not a receipt). Settle-later holds an arriving payment unreleased while the current or the '
          'trailing 72-block level is above T (fail closed, #368 4.1), releases it at the first block where '
          'both are at or below T, and fails it back after H blocks. T is the payment\'s L (#368\'s '
          'per-payment alert) without cover, and the no-loss level tA with cover. The level is the lowest held '
          'from the moment the ladder reaches T to 72 blocks after release: the best case for settle-later '
          '(the host\'s commitment confirming at release; a host that waits is M6). Backing changes nothing '
          'here (a coinless member; the 1.0 zero-balance gate, #347 4.3 item 6).\n')
    for p in M_SIZES:
        print(f'#### {fmt(p)} sat\n')
        print('| Combination | ' + ' | '.join(c[0] for c in YEAR_COLS) + ' |')
        print('|---|' + '---|' * len(YEAR_COLS))
        for label, F, T, H in combos_for(p):
            th = thresholds(p, F, untrim=(p < HTLC_MIN and F > 0))
            wa2, wy2 = win(T, H)
            cells = []
            for name, ser, ys in YEAR_COLS:
                by, cnt, fb = wa2 if ser == 'all' else wy2
                vals = sorted(x for y in ys for x in by.get(y, []))
                n = sum(cnt.get(y, 0) for y in ys)
                f = sum(fb.get(y, 0) for y in ys)
                cell = scaled_cells(bands(vals, th) if vals else None, (n - f) / n)
                cells.append(cell + (f' [{100 * f / n:.1f}]' if T is not None else ''))
            print(f'| {label} | ' + ' | '.join(cells) + ' |')
        print()
    print('### M6. Combinations per 33-day life (the host picking its moment, spite at a loss to itself), as '
          'shares of all lives: loses anything / 75% or more / can be lost (%), and in brackets the share '
          'failed back. The payment arrives at the life\'s start; once released, the host can still wait '
          'for a stretch until E\n')
    print('| Payment | Combination | 2017-2026 | 2024-2026 |')
    print('|---|---|---|---|')
    for p in M_SIZES:
        for label, F, T, H in combos_for(p):
            if 'no settle-later' in label:
                continue
            th = thresholds(p, F, untrim=(p < HTLC_MIN and F > 0))
            cells = []
            for lv, n, f in life(T, H):
                cells.append(scaled_cells(bands(lv, th) if lv else None, (n - f) / n) +
                             (f' [{100 * f / n:.1f}]' if T is not None else ''))
            print(f'| {fmt(p)} | {label} | ' + ' | '.join(cells) + ' |')
    print()
    # fix round 3 (RC2-M1 / R2-M2): the liquidity side of held payments. Budget B no longer counts held
    # payments; each still carries its own F, so a second arrival to the same member during a hold needs a
    # second F on the host's side of that channel. Share of all arrivals that are such second arrivals [E].
    lam_m = PAYMENTS_A_MONTH / (30.44 * 24) / HOUR_BLOCKS     # arrivals a block to one member
    tA20 = (KEEP + 20_000) / W_COV
    parts = []
    for name, v, yv, ys in (('2017-2026', v_all, y_all, set(range(2017, 2027))), ('2024', v_3y, y_3y, {2024}),
                            ('2025-26', v_3y, y_3y, {2025, 2026})):
        nxt = calm_next(v, tA20)
        idx = [t for t in range(HALF, len(v) - HALF) if yv[t] in ys]
        held = sum(1 for t in idx if nxt[t] > t)
        second = sum(1 - math.exp(-lam_m * min(nxt[t] - t, H_REL)) for t in idx if nxt[t] > t)
        parts.append(f'{name}: held {100 * held / len(idx):.1f}%, second arrivals during a hold '
                     f'{100 * second / len(idx):.2f}%')
    print('### M5b. Held payments and liquidity at F = 20,000, T = tA (fix round 3): share of arrivals held, and '
          'share that arrive to the same member while one is held (each needs its own F on the host\'s side; '
          'not covered only if that side is full, so an upper bound) [E]\n')
    print('; '.join(parts) + '.\n')
    # RC2-L1: the 2025-2026 lives alone, from the 72-block series cut at its first 2025 block
    v_25 = [x for x, y in zip(v_3y, y_3y) if y >= 2025]
    print('### M6b. 2025-2026 lives alone (the 72-block series from its first 2025 block): loses anything / 75% '
          'or more / can be lost (%) [failed back]\n')
    print('| Payment | Hold (+ backing) | + settle-later at L | ' +
          ' | '.join(f'F = {fmt(F)} alone | + settle-later at tA + F = {fmt(F)}' for F in CAP_ALL) + ' |')
    print('|---|---|---|' + '---|---|' * len(CAP_ALL))
    lives_25 = None
    for p in (HTLC_MIN, 20_000):
        L = (p - KEEP) / 304
        cells = []
        for F, T, H in [(0, None, 0), (0, L, H_REL)] + [x for F in CAP_ALL
                                                       for x in ((F, None, 0), (F, (KEEP + F) / W_COV, H_REL))]:
            lv, n, f = combo_life(v_25, T, H)
            lives_25 = n
            th = thresholds(p, F)
            cells.append(scaled_cells(bands(lv, th) if lv else None, (n - f) / n) +
                         (f' [{100 * f / n:.1f}]' if T is not None else ''))
        print(f'| {fmt(p)} | ' + ' | '.join(cells) + ' |')
    print(f'\n({lives_25} lives.)\n')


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


# ---------------------------------------------------------------- the hold with a way out (section W)
# Fix round 4 (owner, 2026-12-22): the hold stays the default, but the member may always leave now by
# publishing its own copy. What that costs for the one pending payment, by size, fee level and timing.
# [C: channel.md 4.3 "Received payment", 4.4, 5.1, 6.4; CLAIM-SAFETY.md 5.3; sizes E]
V_CM1 = 197 + 43       # the member's commitment with one payment output (channel.md 6.4, V_cm(1))
V_AO = 82              # its anchor-only child, and the HTLC-success's (channel.md 4.4, 5.3)
V_SW2 = 137            # the sweep of the second-stage output by its delay leaf, as V_sw (channel.md 6.4) [E]
M_W = 24               # blocks before h the default policy needs left to leave without the delay [P]
W_HOST_MAX = 144       # the member's maximum for W_host (channel.md CN-OP-6): the balance's own delay
RS = (0.1, 1, 5, 20)   # R: the lobby default 0.1 (channel.md 6.2), and the examples of CLAIM-SAFETY.md


def coinless_rates(R, fee_inside=True):
    """(commitment rate, success rate) at which a coinless member's own copy confirms: the commitment's
    fee at commit_feerate = R plus its 330-sat anchor child over both (channel.md 4.4, 6.4); the
    HTLC-success's fee inside at R, host-funded, below p_min (CLAIM-SAFETY.md 5.3), or zero from p_min
    (channel.md 5.1), plus its own 330-sat anchor child (channel.md 5.3)."""
    c = (math.ceil(R * V_CM1) + HTLC_ANCHOR) / (V_CM1 + V_AO)
    s = ((V_SUCC * R if fee_inside else 0) + HTLC_ANCHOR) / (V_SUCC + V_AO)
    return c, s


def host_take_after_h(p, R, fee_inside=True, r=0):
    """The member's copy confirmed at or after h, today's script (1 CSV): the host's direct timeout and
    the member's success both become valid one block later. To replace the success package (absolute
    fee V_SUCC R if inside, plus the 330 child) the host pays that + INCR x its own size, or the market
    r x its size if higher (BIP 125 rules 3 and 4; its rate is then above the package's, since 139 < 301
    vB). Returns (cost, the host's net). Section L's own_commit_keep is the same without the child."""
    pkg = (V_SUCC * R if fee_inside else 0) + HTLC_ANCHOR
    cost = max(math.ceil(V_TO_DIRECT * r), math.ceil(pkg) + INCR * V_TO_DIRECT)
    return cost, p - cost


def leave_keeps(p, R, when, r_sweep, fee_inside=True):
    """What the member ends with from the pending payment p when it leaves by its own copy (no cover:
    F is on the host's commitment only). when = 'before' (its copy and success confirm before h, or
    with the delay before conf + D), 'after' (its copy confirms at or after h, no delay), or 'spike'
    (fees above the coinless rates until h, no delay: the host acts as they fall). The success pays p
    to the second-stage output (the 330 goes to the anchor child); the member sweeps it after W_host
    at r_sweep from its own value."""
    if when == 'before':
        return p - math.ceil(V_SW2 * r_sweep)
    cost, net = host_take_after_h(p, R, fee_inside)
    return 0 if net > 0 else p - math.ceil(V_SW2 * r_sweep)


def leave_loss(v, yrs, years, c, s, b):
    """Of the blocks of `years` whose level is at or below c (a coinless member's copy confirms), the
    share after which every one of the next b blocks is above s (its success cannot confirm before the
    host's timeout is valid: b = blocks left to h without the delay, D with it). Crude, as section L2:
    the series are 72- or 147-block group averages."""
    mins = slide(v, b, 'min')
    trig = hits = 0
    for i in range(len(v) - b - 1):
        if yrs[i] in years and v[i] <= c:
            trig += 1
            hits += mins[i + 1] > s
    return trig, (hits / trig if trig else 0.0)


def longest_above(v, yrs, years, c):
    """The longest run of blocks of `years` above c: the longest a coinless member's copy (or a tree path
    prepaid at R) waited to confirm. Returns blocks."""
    best = run = 0
    for x, y in zip(v, yrs):
        if y in years and x > c:
            run += 1
            best = max(best, run)
        else:
            run = 0
    return best


def section_wayout():
    print('## W. The hold with a way out: what leaving now costs for the pending payment (fix round 4)\n')
    print('The member leaves by publishing its own copy (channel.md 4.3, "Received payment"). Its claim is '
          'the HTLC-success through the 2-of-2 leaf (preimage, both signatures; channel.md 5.1: version 3, '
          'input nSequence 1, lock time 0, output 0 = p to the second-stage script, output 1 = its 330 '
          'anchor), valid one block after its copy confirms and never expiring. The host\'s timeout on that '
          'copy is the direct leaf `<host_htlcpubkey> CHECKSIGVERIFY 1 CSV VERIFY <h> CLTV`: valid from h, '
          'one block after the copy confirms. Before h only the member can spend the output (or the host '
          'with a revocation secret, never revealed for a current state). After h it is a race the host '
          'wins by paying more. No cover on that copy: F sits on the host\'s commitment only. With the '
          f'delay (W3) the host\'s leaf reads `{D} CSV`: valid at max(h, conf + {D}).\n')
    print('### W1. The coinless rates of the member\'s own copy\n')
    print('| R (sat/vB) | Commitment + anchor child | Success, fee inside at R (below p_min) | Success, zero fee '
          '(from p_min) | The host\'s cost to take p after h: below p_min / from p_min |')
    print('|---|---|---|---|---|')
    for R in RS:
        c, s = coinless_rates(R)
        _, s0 = coinless_rates(R, False)
        print(f'| {R} | {c:.2f} | {s:.2f} | {s0:.2f} | {fmt(host_take_after_h(0, R)[0])} / '
              f'{fmt(host_take_after_h(0, R, False)[0])} |')
    print()
    print('### W1b. What the member keeps from the pending payment when it leaves now (sat)\n')
    print('"Calm" = the level at or below the copy\'s coinless rates; the second-stage sweep at 1 and at 5 '
          'sat/vB. "After h" = its copy confirms at or after h with today\'s script: the host can take p in '
          'any market for the cost in W1, so the member keeps 0 whenever p is above that cost. "2024 '
          f'spike" = {PEAK_24} sat/vB, 2024\'s highest 72-block level: nothing of a coinless member\'s '
          'confirms; if it lasts until h, the host takes p as fees fall (its direct timeout pays 139 r, '
          f'so it waits until r is below p/139: {fmt(HTLC_MIN / V_TO_DIRECT)} for 2,220, '
          f'{fmt(20_000 / V_TO_DIRECT)} for 20,000). With the delay the copy confirms when fees fall, and the '
          f'success then has {D} blocks.\n')
    print('| Payment | Calm, before h (or any time with the delay): sweep at 1 / 5 | After h, no delay: R = 0.1 / 5 '
          f'(host\'s net) | {PEAK_24} sat/vB until h, no delay | {PEAK_24} sat/vB, with the delay |')
    print('|---|---|---|---|---|')
    for p in (HTLC_MIN, 5_000, 20_000, 49_999):
        cb = [leave_keeps(p, 5, 'before', r) for r in (1, 5)]
        ah = [(leave_keeps(p, R, 'after', 1), host_take_after_h(p, R)[1]) for R in (0.1, 5)]
        sp = leave_keeps(p, 5, 'spike', 1)
        print(f'| {fmt(p)} | {fmt(cb[0])} / {fmt(cb[1])} | ' +
              ' / '.join(f'{fmt(k)} ({fmt(n)})' for k, n in ah) +
              f' | {fmt(sp)} | {fmt(cb[0])}, unless the level stays above the success rate for {D} blocks after '
              f'the copy confirms (W2) |')
    print()
    print('Staying instead (the hold; the host\'s commitment): a covered payment loses nothing below about '
          f'{(KEEP + 20_000) / W_COV:.1f} sat/vB at F = 20,000 (section M); at {PEAK_24} sat/vB it is above the '
          'top level of 2,220 (123.7) and of 20,000 (224.1), so a host can make it lose all, at a cost to '
          'itself above p. A spike hurts both choices; only leaving after h hurts in calm.\n')


def section_wayout_data(v_all, y_all, v_3y, y_3y):
    print('### W2. How often leaving now loses the payment, and how long a coinless leave waits (crude)\n')
    print(f'Of the blocks at or below the copy\'s commitment rate (it confirms), the share after which all of '
          f'the next b blocks are above the success rate: b = {M_W} (leaving without the delay with '
          f'{M_W} blocks left before h, the default policy\'s margin) and b = {D} (with the delay). Below p_min '
          f'(the success\'s fee inside at R). "Longest wait" is the longest run above the commitment rate: '
          f'how long a coinless own exit (and a path prepaid at R) waited. Group averages (72 or 147 blocks) '
          f'hide swings within a day: a lower bound on the loss, not a measurement (COVER-1.0.md 8).\n')
    print(f'| R | Period | Blocks calm | Lost, b = {M_W} | Lost, b = {D} | Longest wait (blocks; days) |')
    print('|---|---|---|---|---|---|')
    periods = (('2017-2026', v_all, y_all, set(range(2017, 2027))),
               ('2024', v_3y, y_3y, {2024}), ('2025-2026', v_3y, y_3y, {2025, 2026}))
    for R in RS[1:]:
        c, s = coinless_rates(R)
        for name, v, yrs, years in periods:
            n = sum(1 for x, y in zip(v, yrs) if y in years)
            calm = sum(1 for x, y in zip(v, yrs) if y in years and x <= c)
            _, l24 = leave_loss(v, yrs, years, c, s, M_W)
            _, l144 = leave_loss(v, yrs, years, c, s, D)
            w = longest_above(v, yrs, years, c)
            wait = f'{fmt(w)}; {w / DAY:.1f}' if R >= 5 else 'not resolved (below)'
            print(f'| {R} | {name} | {100 * calm / n:.1f}% | {100 * l24:.2f}% | {100 * l144:.2f}% | {wait} |')
    print()
    print('R = 0.1 (the lobby default) gives the same rows as R = 1: the series is whole sat/vB medians, so both '
          'rates (1.10 and 1.77) mean "a median of 1". A median overstates what a 1.1-sat/vB transaction needs '
          '(blocks include transactions below their median), so the R = 1 rows and every "longest wait" '
          'overstate the wait; the R = 1 waits (years, on medians) are not shown. **The longest wait is not new**: '
          'it is the wait of every coinless member\'s own exit and of every tree path prepaid at R '
          '(exit.md 5.10, 6.4a), and E\'s payout waits for R too (the end-date hold). Leaving never waits '
          'longer than staying would, since the member can still wait for the host or E.\n')
    print('**From p_min the success pays zero fee** (channel.md 5.1; the fee inside at R is only below p_min, '
          f'CLAIM-SAFETY.md 5.3), so it confirms coinless only at about {coinless_rates(5, False)[1]:.1f} sat/vB: '
          f'at R = 5 the copy confirms at {coinless_rates(5)[0]:.2f} but the success waits for a median of 1. '
          'Every payment of 2,220 to 49,999 is below p_min on calm days (#359 2.5b), and on market-term days '
          'p_min is higher still, so these sizes take the fee-inside rows; larger ones take the table below. '
          'Extending the fee inside to every untrimmed payment (W3) gives every size the first table\'s rows.\n')
    c5, s5 = coinless_rates(5, False)
    print(f'| R = 5, zero-fee success (from p_min) | Lost, b = {M_W} | Lost, b = {D} |')
    print('|---|---|---|')
    for name, v, yrs, years in periods:
        _, l24 = leave_loss(v, yrs, years, c5, s5, M_W)
        _, l144 = leave_loss(v, yrs, years, c5, s5, D)
        print(f'| {name} | {100 * l24:.2f}% | {100 * l144:.2f}% |')
    print()


# ---------------------------------------------------------------- the delay's host-side rule (fix round 5)
# rev369a RC4-M1, rev369b R4-M1: with D CSV on the host's timeout on the member's copy, a copy that
# confirms at t gives the host its timeout at max(h, t + D), and a self-paying member decides when its
# copy is broadcast. The host needs SOME commitment confirmed by T_conf = h + fwd_delta - D - U, where U is
# its time to claim upstream once it learns the secret [C: CLAIM-SAFETY.md 9.6; payment.md PM-10, PM-13].
W_TREE = 46            # (n + 1) A + (B - 1) at the 9.6 constants: the tree path's nSequence total
W_MHOST = 8            # M_host = M_safe + M_lag (exit.md 4.3 on main)
W_U = W_TREE + W_MHOST  # the host's time to claim upstream after it learns the secret (PM-12's reasoning)
W_A = 6                # A = FINAL_SLACK (payment.md PM-2)
W_B = 3                # B: the reorg allowance; rule (i) needs its commitment B deep by T_conf (fix round 6)
W_PAY_PAD = 3          # an honest payer's PAY_PAD (payment.md, I-2's table, #361)
W_HINTS = (("(b')", 342, 144), ("(c')", 198, 144), ("(d')", 126, 72), ("(b') + D, option (iii)", 486, 144))
# fix round 6 (rev369b R5-M2): the host cannot start its path before the payment is offered, nor before
# its own patience after the offer has run. Each row: (name, offer, patience), the offer in blocks
# relative to h (negative: before h). The host starts at max(go_on_chain_by(h), offer + patience).
W_SHAPES = (
    ("I-2 as built (#361 round 1): c = L8a + A = 66, honest offer h - 69, the host's date h - 54 (15 after)",
     -(W_TREE + W_MHOST + W_A + W_A + W_PAY_PAD), 0),
    ("I-2 as built, the least expiry the host forwards (h = offer + L8a = offer + 60; its date 6 after)",
     -(W_TREE + W_MHOST + W_A), 0),
    ("9.6 (b') as merged: c = 52, offer at the least expiry h - 52, the host waits A = 6 (D-claim2-7)",
     -(W_TREE + W_A), W_A),
    ("9.6 (b') as merged, the host waits 15 (D-claim2-7's honest-offer patience): the binding row",
     -(W_TREE + W_A), 15),
    ("9.6 (b') as merged, the host waits 30 (D-claim2-7's largest option)",
     -(W_TREE + W_A), 30),
)
V_TRUC_CHILD = 1_000   # TRUC_CHILD_MAX_VSIZE (Bitcoin Core policy/truc_policy.h): the member's anchor child
V_HOST_CHILD = 150     # the host's P2A child with one wallet input and change [E] (V_COMMIT includes it)
W_REL_H = 53           # h - release under (b'): about 52 to 55 blocks (CLAIM-SAFETY.md 9.6)
W_DROP = 5             # the drop's grace: about 5 blocks after the release
W_PATH = 5             # the path, d + 3 levels at nSequence 1 (exit.md 3.1): about 4 to 6 blocks in calm
W_LIFE = 30 * DAY      # the 30-day term: a first calm block further away than this is past E


def conf_deadline(fwd, d):
    """Blocks after h by which a commitment carrying the payment must confirm, so that the host's timeout
    (valid at conf + d) and, if the member claims with the secret just before it, the host's upstream claim
    (U blocks) both fit before h_in = h + fwd. Also the slack after the host's own go-on-chain schedule
    if it could start at go_on_chain_by(h) = h - U (its path takes up to W_TREE blocks): the figure of fix
    round 5, which holds only where the payment is offered at least the patience before that date."""
    t = fwd - d - W_U
    return t, t - (-W_U + W_TREE)


def host_slack(fwd, d, offer, patience, depth=1):
    """Fix round 6 (rev369b R5-M2): the slack when the host starts at max(go_on_chain_by(h), offer +
    patience), its path takes W_TREE blocks, and its commitment must be `depth` deep by T_conf (that is,
    first confirmed by T_conf - (depth - 1)). Negative: even a perfect engine in calm confirms late."""
    t, _ = conf_deadline(fwd, d)
    start = max(-W_U, offer + patience)
    return t - (depth - 1) - (start + W_TREE)


def replace_cost(r, a, v_copy=V_CM1):
    """The host's fee to replace, by a 1-parent-1-child package (package RBF), a member copy held in
    mempools at package rate a with the largest TRUC child, when the market for confirmation by the
    deadline is r: its own package (its commitment and P2A child, V_COMMIT) at r, or the member package's
    absolute fee plus the incremental relay fee over its own size if higher (BIP 125 rules 3 and 4, as
    package RBF applies them). The pin is never mined once replaced: the attacker pays nothing, the host
    pays this (fix round 6, rev369a RC5-L1)."""
    own = V_COMMIT
    pin = math.ceil(a * (v_copy + V_TRUC_CHILD))
    return max(math.ceil(r * own), pin + INCR * own), pin


def no_delay_outcomes(v, yrs, years, c, s):
    """Option (iv), no delay: of the release blocks t of `years`, the share with no calm block (level at
    or below c) in the leave window [t + W_DROP + W_PATH, h - M_W - 1] (h = t + W_REL_H), so that keeping p
    means waiting for the host or E; and the share where the first calm block j in it is followed by M_W
    blocks all above s (the success misses h). With the delay: the share whose first calm block j at any
    time after t + W_DROP + W_PATH is followed by D blocks all above s; and the share whose first calm
    block is more than W_LIFE blocks away (with the delay the wait then reaches E: the member is paid by
    the host's commitment or at E instead, not by its own copy)."""
    n = len(v)
    nxt = [n] * (n + 1)
    for i in range(n - 1, -1, -1):
        nxt[i] = i if v[i] <= c else nxt[i + 1]
    m24, m144 = slide(v, M_W, 'min'), slide(v, D, 'min')
    tot = nowin = lost = lost_d = far = 0
    lo, hi = W_DROP + W_PATH, W_REL_H - M_W - 1
    for t in range(n - W_REL_H - D - 2):
        if yrs[t] not in years:
            continue
        j = nxt[t + lo]
        if j - t > W_LIFE:
            far += 1
        elif j >= len(m144) - 1:
            continue
        else:
            lost_d += m144[j + 1] > s
        tot += 1
        if j > t + hi:
            nowin += 1
        elif m24[j + 1] > s:
            lost += 1
    return tot, nowin / tot, lost / tot, lost_d / tot, far / tot


def section_delay_rule():
    print('### W5. The delay\'s host-side rule: the confirmation deadline, and replacing a member copy\n')
    print(f'The host needs a commitment carrying the payment confirmed by T_conf = h + fwd_delta - D - U, '
          f'U = {W_U} (the tree path {W_TREE} + M_host {W_MHOST}: its upstream claim once it learns the '
          f'secret). Its path takes up to {W_TREE} blocks. The member copy and the host\'s commitment spend '
          'the same channel output, so exactly one confirms.\n')
    print('| Hint (CLAIM-SAFETY.md 9.6) | fwd_delta | D | T_conf (blocks after h) | Slack if the host could start at go_on_chain_by(h) (fix round 5) |')
    print('|---|---|---|---|---|')
    for name, fwd, d in W_HINTS:
        t, sl = conf_deadline(fwd, d)
        print(f'| {name} | {fwd} | {d} | h + {t} | {sl} |')
    print()
    print(f'Fix round 6 (rev369b R5-M2): the host starts at max(go_on_chain_by(h) = h - {W_U}, offer + its '
          f'patience); the slack is T_conf less the end of its path. "B deep" asks the commitment to be '
          f'{W_B} deep by T_conf (first confirmed by T_conf - {W_B - 1}). Negative: the deadline is missed '
          'even by a perfect engine in calm.\n')
    print("| Shape (offer relative to h; the host's start) | Start | (b') | (b') B deep | (c'), (d') | (c'), (d') B deep |")
    print('|---|---|---|---|---|---|')
    for name, offer, pat in W_SHAPES:
        start = max(-W_U, offer + pat)
        cells = [host_slack(fwd, d, offer, pat, dep) for fwd, d in ((342, 144), (198, 144)) for dep in (1, W_B)]
        print(f'| {name} | h - {-start} | ' + ' | '.join(str(c) for c in cells) + ' |')
    worst_b = min(host_slack(342, 144, o, q, W_B) for _, o, q in W_SHAPES)
    worst_c = min(host_slack(198, 144, o, q, W_B) for _, o, q in W_SHAPES)
    print(f'\nWorst, B deep: (b\') {worst_b}, (c\')/(d\') {worst_c}. The delay is allowed only with a hint whose '
          'slack is positive in every shape: (b\') (D-cover10-49).\n')
    print(f'The host\'s fee to replace a member copy pinned with the largest TRUC child ({fmt(V_TRUC_CHILD)} vB) '
          f'at a package rate a just below the market r (copy {V_CM1} vB; the host\'s commitment and its P2A '
          f'child {V_COMMIT} vB). A replaced pin is never mined: the attacker pays nothing, and the host pays '
          'the replacement (its grief bound, D-cover10-48):\n')
    print('| Market r (sat/vB) | The pin\'s fee at a = r - 1 (never paid if replaced) | The host\'s replacement fee | Its own fee without the pin |')
    print('|---|---|---|---|')
    for r in (2, 5, 20, 100, PEAK_24):
        cost, pin = replace_cost(r, r - 1)
        print(f'| {r} | {fmt(pin)} | {fmt(cost)} | {fmt(math.ceil(r * V_COMMIT))} |')
    print()


def section_delay_years(v_all, y_all, v_3y, y_3y):
    print('### W4. By year: what option (iv) (no delay) costs, and the longest coinless wait (crude)\n')
    print(f'Per release block t, R = 5, fee inside (below p_min): "no window" = no calm block (level at or '
          f'below the copy\'s rate) between the drop and h - {M_W} (blocks t + {W_DROP + W_PATH} to t + '
          f'{W_REL_H - M_W - 1}), so keeping p means waiting for the host or E, or giving p up; "lost after a '
          f'calm leave" = the success then misses h ({M_W} blocks above its rate). "With the delay" = lost '
          f'after the first calm block at any time ({D} blocks above). "Longest wait" = the longest run '
          'above the copy\'s rate (R = 5 and 20), and the share of calm blocks at R = 0.1 (a median of 1): '
          'the coinless exit\'s own wait, capped by the host\'s commitment or E.\n')
    print('| Year | No window (iv) | Lost after a calm leave (iv) | (iv) total | Lost with the delay | '
          f'With the delay, first calm block past {fmt(W_LIFE)} | '
          'Longest wait at R = 5 (blocks; days) | at R = 20 | Calm at R = 0.1 |')
    print('|---|---|---|---|---|---|---|---|---|')
    c5, s5 = coinless_rates(5)
    c20, _ = coinless_rates(20)
    c01, _ = coinless_rates(0.1)
    rows = [(str(y), v_all, y_all, {y}) for y in range(2017, 2024)] + \
           [(str(y), v_3y, y_3y, {y}) for y in (2024, 2025, 2026)]
    for name, v, yrs, years in rows:
        _, nw, lo, ld, far = no_delay_outcomes(v, yrs, years, c5, s5)
        w5, w20 = longest_above(v, yrs, years, c5), longest_above(v, yrs, years, c20)
        n = sum(1 for y in yrs if y in years)
        calm01 = sum(1 for x, y in zip(v, yrs) if y in years and x <= c01) / n
        print(f'| {name} | {100 * nw:.2f}% | {100 * lo:.2f}% | {100 * (nw + lo):.2f}% | {100 * ld:.2f}% | '
              f'{100 * far:.2f}% | {fmt(w5)}; {w5 / DAY:.1f} | {fmt(w20)}; {w20 / DAY:.1f} | {100 * calm01:.1f}% |')
    print()
    print('A year whose longest wait exceeds the factory\'s remaining life is one where the wait is capped by '
          'the host\'s commitment or E plus the end-date hold (about 4,750 to 4,950 blocks at the 30-day term), '
          'not by the fee market. At R = 0.1 a year with no calm block never confirms a coinless copy: E caps it.\n')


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
    combo_tables(series)
    section_wayout_data(v_all, y_all, v_3y, y_3y)
    section_delay_years(v_all, y_all, v_3y, y_3y)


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
    # M (round 3): capped cover
    assert F_FLOOR == allowance(HTLC_MIN, (50_000 - KEEP) / V_PLAIN)
    for p in (HTLC_MIN, 5_000, 20_000, 49_999):
        tA, tC, tD, tE = thresholds(p)
        L, L43, L2 = zones_of(p)
        assert abs(tC - L) < 1e-9 and abs(tD - L43) < 1e-9 and abs(tE - L2) < 1e-9
        assert abs(tA - KEEP / W_PLAIN) < 1e-9
        for F in CAP_ALL:
            if not covered(p, F):
                continue
            tA, tC, tD, tE = thresholds(p, F)
            # allowance first: no loss (pays at most the 330) up to tA, more just above it
            assert member_pays(p, tA - 0.01, F) <= KEEP < member_pays(p, tA + 0.05, F), (p, F)
            assert member_pays(p, tD + 0.01, F) == p - KEEP          # all but 660 from tD
            assert abs(tA - (KEEP + F) / W_COV) < 1e-9               # tA does not depend on p
            # CLAIM-FUTURE.md 3.1's split charges the member at least today's plain rung
            for r in (1, 5, 20, 100):
                assert member_pays(p, r, F, 'member') >= member_pays(p, r, 0)
                assert member_pays(p, r, F) <= member_pays(p, r, F, 'member')
    assert not covered(49_999, 5_000) and covered(49_999, 10_000) and not covered(1_000, 5_000)
    assert covered(1_000, 5_000, untrim=True) and member_pays(1_000, 5, 0) is None
    assert ladder_rungs((HTLC_MIN - KEEP + F_FLOOR) / V_B2_TOP) == 21     # CLAIM-FUTURE.md 3.1: 21 rungs
    assert climb(0.11) == 0 and climb(76.6) == 34 and climb(1e6) == HALF - 2
    # settle-later on a toy series: calm, a 100-block spike, calm
    toy = [1] * 200 + [50] * 100 + [1] * 300
    nxt = calm_next(toy, 10)
    assert nxt[150] == 150 and nxt[200] == nxt[250] == 301      # the trailing level falls with the first calm block
    by, cnt, fb = combo_window(toy, [2025] * len(toy), 10, 46)
    assert fb[2025] == sum(1 for t in range(HALF, len(toy) - HALF) if nxt[t] - t > 46)
    # fix round 3: the budget counts only payments with signed rungs, and bounds the host's loss by B
    assert budget_admit(0, 1, 20_000) and not budget_admit(0, 2, 20_000)
    assert budget_admit(20_330, 0, 20_000) and not budget_admit(20_331, 0, 20_000)
    for seed in range(5):
        worst, B = budget_sim(seed)
        assert worst <= B == 40_660
    lam_f, m_hold, old_third, old_seat, waits = budget_figures()
    assert 4.0 < m_hold < 4.5 and old_third > 0.9 and 0.2 < old_seat < 0.25 and waits[60][0] < 1e-4
    # W (fix round 4): the way out
    c, s_ = coinless_rates(5)
    assert abs(c - 4.75) < 0.01 and abs(s_ - 4.73) < 0.01
    assert abs(coinless_rates(5, False)[1] - 330 / 301) < 1e-9
    assert host_take_after_h(0, 5)[0] == 1_095 + 330 + 139 == 1_564
    assert host_take_after_h(0, 0.1)[0] == 22 + 330 + 139 and host_take_after_h(0, 5, False)[0] == 469
    assert host_take_after_h(0, 5, r=504)[0] == 139 * 504
    assert host_take_after_h(HTLC_MIN, 5)[1] == 656 and host_take_after_h(20_000, 5)[1] == 18_436
    # after h every untrimmed payment is the host's to take, at any R up to 5
    for R in (0.1, 1, 5):
        assert all(host_take_after_h(p, R)[1] > 0 for p in range(HTLC_MIN, 200_001, 500))
    assert leave_keeps(HTLC_MIN, 5, 'before', 1) == HTLC_MIN - 137
    assert leave_keeps(HTLC_MIN, 5, 'after', 1) == 0 == leave_keeps(20_000, 5, 'spike', 1)
    assert leave_keeps(1_000, 5, 'after', 1) == 1_000 - 137     # below the host's cost: not worth taking
    toy = [1] * 50 + [9] * 30 + [1] * 50
    yrs = [2025] * len(toy)
    n, share = leave_loss(toy, yrs, {2025}, 4, 4, 24)
    assert n == sum(1 for i in range(len(toy) - 25) if toy[i] <= 4)
    assert share == sum(1 for i in range(len(toy) - 25) if toy[i] <= 4 and min(toy[i + 1:i + 25]) > 4) / n
    assert longest_above(toy, yrs, {2025}, 4) == 30
    # fix round 5: the delay's host-side deadline (CLAIM-SAFETY.md 9.6) and the replacement cost
    assert conf_deadline(342, 144) == (144, 152) and conf_deadline(198, 144) == (0, 8)
    assert conf_deadline(126, 72) == (0, 8) and conf_deadline(486, 144) == (288, 296)
    assert replace_cost(5, 4) == (4_960 + 380, 4_960)
    assert replace_cost(504, 1)[0] == 504 * 380        # a cheap pin costs the host nothing extra
    # fix round 6 (rev369b R5-M2): the start is max(go_on_chain_by(h), offer + patience)
    sh = {name.split(':')[0][:12]: (o, q) for name, o, q in W_SHAPES}
    assert [host_slack(342, 144, o, q) for _, o, q in W_SHAPES] == [152, 152, 144, 135, 120]
    assert [host_slack(198, 144, o, q) for _, o, q in W_SHAPES] == [8, 8, 0, -9, -24]
    assert host_slack(126, 72, -52, 15) == -9                  # (d') as (c')
    assert host_slack(342, 144, -52, 15, W_B) == 133 and host_slack(198, 144, -52, 15, W_B) == -11
    assert host_slack(342, 144, -69, 0, W_B) == 150 and host_slack(198, 144, -69, 0, W_B) == 6
    # the delay is allowed only where every shape keeps positive slack at depth B: (b') yes, (c') no
    assert min(host_slack(342, 144, o, q, W_B) for _, o, q in W_SHAPES) > 0
    assert min(host_slack(198, 144, o, q, W_B) for _, o, q in W_SHAPES) < 0
    # option (iv) on a toy series: calm, then a 300-block rise, then calm
    toy = [1] * 400 + [9] * 300 + [1] * 600
    yrs = [2025] * len(toy)
    tot, nw, lo, ld, far = no_delay_outcomes(toy, yrs, {2025}, 4, 4)
    lo_, hi_ = W_DROP + W_PATH, W_REL_H - M_W - 1
    ts = [t for t in range(len(toy) - W_REL_H - D - 2)]
    exp_nw = sum(1 for t in ts if min(toy[t + lo_:t + hi_ + 1]) > 4)
    assert tot == len(ts) and abs(nw - exp_nw / tot) < 1e-12 and exp_nw > 0
    def first_calm(i):
        return next(j for j in range(i, len(toy)) if toy[j] <= 4)
    exp_ld = sum(1 for t in ts if min(toy[first_calm(t + lo_) + 1:first_calm(t + lo_) + 1 + D]) > 4)
    assert abs(ld - exp_ld / tot) < 1e-12 and 0 < exp_ld < exp_nw   # only a leave just before the rise
    assert far == 0.0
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
    section_capped()
    section_wayout()
    section_delay_rule()
    if len(argv) > 2:
        series = (load_json(argv[1], 1483228800), load_json(argv[2], 1704067200))
        label = f'all-time {fingerprint(argv[1])}..., 3y {fingerprint(argv[2])}... (sha256 prefixes)'
    else:
        series = load_csv(SERIES)
        label = f'feeseries.csv {fingerprint(SERIES)}... (sha256 prefix)'
    data_sections(series, label)


if __name__ == '__main__':
    main(sys.argv)
