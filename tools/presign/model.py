#!/usr/bin/env python3
"""Pre-signing map: storage, bandwidth and signatures that pre-signed transactions cost.

Model for docs/design-2026-12/PRESIGN-MAP.md section 3. Read only: no network, no data files, no
product code. It counts, per channel update, per received payment and per day, the bytes a member's
phone and each tower store or receive and the signatures the member makes, for the pre-signed
classes that grow with use: the penalty ladders (built), the LH-1 late ladders (#360 study, #374
spec, proposed), the claim ladder (#310 spec, #354 code), the cover rungs (#369, proposed). It also
counts the rungs a fee schedule needs to cover a range, which is the cost side of "a ladder or one
transaction with a P2A anchor", and which rungs of each ladder a climb must skip under the old
1 sat/vB relay policy (minimum relay fee and incremental relay fee both 1 sat/vB), an observation
only: no rung is left out for it. Fix round 2: the tower's late schedule by height (PRESIGN-MAP.md
4.3a and 4.6). Fix round 3: the claim schedule (#359 G-1's start, capped by maturity at the
confirmed tip; G-2 as written), the confirmed tip (the own node or two agreeing servers), and the
two ladders of one host-offered output as independent schedules on one outpoint. Fix round 4: two
tips (the high tip, with a clock fallback, for ordinary steps; the confirmed tip only for the last
late rung and backed or coin rungs), the step-down on a non-final refusal, and "pays more" as fee
and feerate. Fix round 5: backed rungs on the confirmed tip alone (G-2's anchor), every rung to every path,
"placed" only by the own node or two servers, the slow clock. Fix round 6 (PRESIGN-MAP.md TR-7 (c)): every
external input the procedure reads (headers and heights, liveness and lag, mempool acceptance, refusals and
their reasons, fee readings, transactions seen, the spend status, time) with its rule (HolderInputs); the
ordinary tip (the confirmed tip with a full source set); the fee reading (the own node's, else the lowest of
two servers); the one-rung catch-up; and an exhaustive search of one lying or stale source per input over
every source set and scenario that checks both invariants (search, judge, holds; table I).

usage:
  python3 -I tools/presign/model.py            all tables (the document's)
  python3 -I tools/presign/model.py --check    self-checks only

Terms:
  update     one host revocation (a host commitment replaced and revoked); an ordinary payment
             revokes two host states (channel.md 11.2), so U updates a day is U/2 payments a day
  typical    the revoked state carries one pending payment, offered by the host (conservative:
             a sent payment is member-offered and carries no late ladder)
  fullest    4 pending each way (channel.md 7.5's maximum), the shape state_blob_size is sized for
  tower      one counting tower; a member uses at least two (WATCHTOWER.md, CLAIM-SAFETY.md 6.1)
  1.0        LH-1's late blobs as complete transactions padded to late_blob_size (#374
             watchtower.md 2.7); templated late blobs are after 1.0 (PSM-7)
Marks: [C] spec or merged design on main; [PR n] an open pull request; [A] an assumption.
"""
import functools
import math
import sys

# ---------------------------------------------------------------- penalties (built)
PEN_RUNGS_T0 = 4            # [C] channel.md 10.3a: to_local, 10/20/50/200 sat/vB
PEN_RUNGS_T1 = 1            # [C] 10.3a: each payment output, one rung at 10 sat/vB
PEN_RUNGS_T2 = 4            # [C] 10.3a: each second-stage output, 4 rungs
PEN_RATES = (10, 20, 50, 200)   # [C] 10.3a, owner 2026-12-17
V0_BYTES = 297              # [C] channel.md 11.2: a to_local rung, script path
V1_BYTES = 162              # [C] 11.2: a key-path rung (targets 1 and 2)
MAX_PENDING = 8             # [C] channel.md 7.5: 4 each way
STATE_BLOB = 9_216          # [C] channel.md 11.2 state_blob_size
BLOB_TAG = 16               # [C] 11.2: the tower stores each blob with a 16-byte tag
BACKUP_BLOB = 1_024         # [C] 11.2 / watchtower.md 2.4: one backup blob per revoked state;
#                             [A] 2,048 once more than 20 entries are unacknowledged (not modelled)
SECRET_BYTES = 40           # [C] exit.md CH-19: 40 bytes per update in the penalty record

# ---------------------------------------------------------------- LH-1 late ladders [PR 374]
LATE_RUNGS = 12             # [PR 374] exit.md LHR-4: R = D_late / k = 144 / 12
LATE_VB = 146               # [PR 374] LHR-4, vector LH-6: the late sweep's virtual size
LATE_RUNG_BYTES = 300       # [PR 374] a complete rung: 94 non-witness + 2 + 204 witness bytes, 146 vB;
#                             checked against vector LH-7's signed last rung at lh1-spec 8b6f18d3
#                             (300 bytes serialized), not a hand count
LATE_TPL_RUNG = 76          # [PR 374] LHR-5: a templated rung, 76 bytes (after 1.0, PSM-7)
LATE_TPL_BASE = 300         # [A] one template transaction per ladder, as a complete rung
LATE_MAX_LADDERS = 5        # [PR 374] to_local and up to 4 host-offered outputs
REC_HDR = 5                 # [C] watchtower.md 2.2: a record's kind (1) and length (4)
LATE_POINT_REC = REC_HDR + 33 + 16   # [PR 374] 2.7: kind 2, the encrypted per-commitment point
LATE_BLOB_RAW = LATE_MAX_LADDERS * LATE_RUNGS * (REC_HDR + LATE_RUNG_BYTES) + LATE_POINT_REC
LATE_BLOB = 1024 * math.ceil(LATE_BLOB_RAW / 1024)  # [A] late_blob_size: #374 says "about 18 kB"
#                             and pins no figure; the fullest blob as 2.2 records (18,354) padded to
#                             1,024 as state_blob_size is (rev373a L-7; asked of #374, D-presign-33)
LATE_UNREVOKED = 2          # [PR 374] LHR-3: at most two unrevoked host commitments per channel
POINT_BYTES = 33            # [PR 374] the host's per_commitment_point, per update
HTLC_ENTRY = 44             # [PR 374] hash, amount and expiry of a host-offered payment
LATE_FIRST_RATE = 10        # [PR 374] LHR-4: rung j < R - 1 pays min(10 * 2^j sat/vB * v, V/2, V - 330)
LATE_K = 12                 # [PR 374] LHR-4: rung j has nLockTime L + j * k
LATE_W = 144                # [PR 374] 4.4b.1 on signet: W = D = D_late = 144

# ---------------------------------------------------------------- claim ladder [C] CLAIM-SAFETY 5.1
CLAIM_VB = 152
CLAIM_BYTES = 325
CLAIM_START = 0.11          # sat/vB, owner decision C542
CLAIM_STEP = 1.5
INCR_RELAY = 0.1            # sat/vB, Bitcoin Core 29.1 default incremental relay fee
OLD_POLICY = 1.0            # sat/vB, minimum relay and incremental relay fee before Core 29.1
REF_POLICY = INCR_RELAY    # the fixed reference policy every holder's send set is computed at
#                             (D-presign-27, fix round 3): Core 29.1's 0.1 sat/vB for both fees, the
#                             owner's low point (no 1 sat/vB floor on dated exit paths, 2026-12-10);
#                             OLD_POLICY is only the relay observation of table E
KEEP = 330                  # the top rung leaves the member a 330-sat output
BACKED_BYTES = 430          # [PR 359] a backed or coin rung, 210 vB, about 430 bytes
BACKED_MAX = 4              # [PR 359] at most 4 backed (or coin) rungs above the coinless top
CLAIM_P_MAX = 10_000_000    # [A] the largest payment a claim blob is sized for (the channel's
#                             max_htlc_value_in_flight; 0.1 BTC here)

# ---------------------------------------------------------------- cover rungs [PR 369]
COVER_RUNGS_F20K = 19       # [PR 369] COVER-1.0 0W.6: 19 rungs at F = 20,000 (p = 2,220; [A] the
#                             count grows with p as the claim ladder's does)
SIG_BYTES = 64              # a BIP 340 signature
P2A_OUT_BYTES = 13          # a P2A output: 8 value + 1 length + 4 script (152 vB rung -> 165 vB twin)
P2A_VALUE = 240             # the keyless anchor's value, exactly its dust value
ANCHOR_CHILD_VB = 65        # [C] exit.md 5.2: the anchor-only child
TREE_PARENT_VB = 334        # [A] a tree parent (kickoff) with its P2A, as rev373b M4 takes it

# ---------------------------------------------------------------- per-update channel signatures [C]
# The member's partial signature on the host commitment, one signature per HTLC transaction of the
# host's commitment it co-signs, and the anchor-only child of its own commitment (channel.md 4.4).
SIG_MS = 0.25               # [A] milliseconds per BIP 340 / MuSig2 signature on a phone-class
#                             core; not measured anywhere in the repository (PSM-M3 measures it)
TYPICAL_HOST_OFFERED = 1    # [A] the typical revoked state: one host-offered pending payment
RECEIVED_SHARE = 0.5        # [A] half the payments are received (each released once)
DAYS = 30                   # [A] the window for cumulative tower storage
RETENTION_DAYS = 365        # [C] watchtower.md 11: retention 52,560 blocks


def fmt(n):
    if isinstance(n, float) and not n.is_integer():
        return f"{n:,.2f}" if n < 1 else f"{n:,.1f}"
    return f"{int(n):,}"


def claim_fees(p, step=CLAIM_STEP, start=CLAIM_START, vb=CLAIM_VB):
    """CLAIM-SAFETY 5.1: rung j pays max(ceil(start*step^j*V), f_{j-1} + ceil(I*V)); the top rung
    pays p - 330; a rung within ceil(I*V) of the top is left out."""
    top, inc, fees, j = p - KEEP, math.ceil(INCR_RELAY * vb), [], 0
    while True:
        f = math.ceil(start * step ** j * vb)
        if fees:
            f = max(f, fees[-1] + inc)
        if f > top - inc:
            break
        fees.append(f)
        j += 1
    fees.append(top)
    return fees


def late_fees(v):
    """exit.md LHR-4 (#374 at 8b6f18d3): rung j < R - 1 pays min(ceil(10 * 2^j * v_late), floor(V/2),
    V - 330); the last rung pays V - 330."""
    return ([min(LATE_FIRST_RATE * 2 ** j * LATE_VB, v // 2, v - KEEP) for j in range(LATE_RUNGS - 1)]
            + [v - KEEP])


def claim_blob_size():
    """PSM-10 option (a): the fullest coinless ladder at CLAIM_P_MAX plus the backed or coin rungs,
    padded to 1,024, so a claim blob's size says nothing about p."""
    raw = len(claim_fees(CLAIM_P_MAX)) * CLAIM_BYTES + BACKED_MAX * BACKED_BYTES
    return 1024 * math.ceil(raw / 1024)


def climb_skips(fees, vb, minrelay=OLD_POLICY, incr=OLD_POLICY):
    """Rungs a climb must skip so that every rung it sends relays (fee >= minrelay * vb) and
    replaces the rung it sent before (BIP 125 rules 3 and 4 on equal sizes: at least incr * vb
    more), ending at the top rung. Chosen from the top down, so the top is always reachable."""
    keep = [len(fees) - 1]
    for j in range(len(fees) - 2, -1, -1):
        if fees[j] >= minrelay * vb and fees[keep[-1]] - fees[j] >= incr * vb:
            keep.append(j)
    return [j for j in range(len(fees)) if j not in keep]


def send_set(fees, vb, minrelay=REF_POLICY, incr=REF_POLICY):
    return list(_send_set(tuple(fees), vb, minrelay, incr))


@functools.lru_cache(maxsize=None)
def _send_set(fees, vb, minrelay, incr):
    """The rungs a holder ever sends (PRESIGN-MAP.md 4.6, TR-3), from the ladder alone at the fixed
    reference policy, so every holder has the same set. Bottom up: the first rung that relays, then
    each rung that pays at least incr * vb more than the last kept one, so of equal-fee rungs only
    the lowest (the earliest valid) is kept. The top rung is always kept: if it would not replace the
    last kept rung, that rung gives way to it. Rung 0 is kept if no rung relays at the reference."""
    keep = []
    for j, f in enumerate(fees):
        if not keep:
            if f >= minrelay * vb:
                keep.append(j)
        elif f - fees[keep[-1]] >= incr * vb:
            keep.append(j)
    top = len(fees) - 1
    while keep and keep[-1] != top and fees[top] - fees[keep[-1]] < incr * vb:
        keep.pop()
    if not keep or keep[-1] != top:
        keep.append(top)
    return keep if keep else [0]


def late_rung(fees, o, c, t, k=LATE_K, opens=None, tc=None, cc=None):
    """TR-1 (PRESIGN-MAP.md 4.6): the late rung a holder sends at tip t (for block t + 1), from the
    blob (fees, rung 0's lock time o = L or L_h, step k) and the chain (c, T's confirmation height)
    alone. b0 = max(o, c); rung n = floor((t - b0) / k) up to R - 2; the last rung only from tip
    max(b0 + (R - 1)k, opens - k - 1), opens being the first block of the host's own path (c + W;
    max(h + 1, c + D)) when the blob says it, else b0 + R * k (rev373a L-11: exact only when
    W = D = D_late, the fallback's precondition). Fix round 4 (TR-7): t is the HIGH tip, which moves
    the ordinary rungs; the last rung (V - 330) also needs the CONFIRMED tip tc to reach its height,
    and until it does the holder sends the highest ordinary rung. tc defaults to t (one honest
    source). Mapped onto the send set: the highest kept rung at or below n. None before b0 (no rung
    is valid). No fee reading enters. Fix round 7 (rev373a M-17, rev373b R6-M1): c is the holder's ordinary c
    and cc its confirmed c (default c); the ordinary rungs count from c, the last rung's height from cc alone
    (and `opens` is the caller's O from cc)."""
    if t < b0(o, c):
        return None
    tc = t if tc is None else tc
    cc = c if cc is None else cc
    base, top = b0(o, c), len(fees) - 1
    if opens is None:
        opens = b0(o, cc) + len(fees) * k
    n = min((t - base) // k, top - 1)
    if min(t, tc) >= max(b0(o, cc) + top * k, opens - k - 1):
        n = top
    kept = send_set(fees, LATE_VB)
    return max(j for j in kept if j <= n) if any(j <= n for j in kept) else None


def b0(o, c):
    return max(o, c)


def late_valid_proposed(j, o, c, t, k=LATE_K):
    """D-presign-31 (a change asked of #374): rung j also carries nSequence 1 + j * k (BIP 68, in
    blocks; rung 0 the design-2 nSequence 1), so it is valid in block t + 1 only when t >= o + j * k
    (its nLockTime) and t + 1 >= c + 1 + j * k (its relative lock): that is t >= max(o, c) + j * k."""
    return t >= o + j * k and t + 1 >= c + 1 + j * k


def claim_cap(fees, c, t):
    """The claim ladder's height schedule (TR-2's cap): the highest rung of the send set matured in
    block t + 1 (rung j matures at c + 1 + 2j, CLAIM-SAFETY 5.1), t the confirmed tip. No holder
    ever sends a coinless rung above it (the chain refuses an immature rung anyway)."""
    kept = [j for j in send_set(fees, CLAIM_VB) if c + 1 + 2 * j <= t + 1]
    return max(kept) if kept else None


def claim_start(fees, c, t, rate):
    """#359 G-1's start: the lowest matured rung of the send set whose rate is at or above the
    holder's clearing reading (sat/vB); the cap if none clears. Never above the cap."""
    cap = claim_cap(fees, c, t)
    if cap is None:
        return None
    ok = [j for j in send_set(fees, CLAIM_VB) if j <= cap and fees[j] >= rate * CLAIM_VB]
    return min(ok) if ok else cap


class Path:
    """A submit path (fix round 5, TR-4, rev373a M-15, rev373b R4-M2): the tower's own node ("own") or
    one counted server ("server"). answer(t, j) says whether it reports rung j accepted when the real tip
    is t; up(t) whether it answers at all; honest whether what it accepts reaches real mempools (a
    lying server can report "accepted" or "in the mempool" for anything and relay nothing, or refuse
    everything as non-final). A tower never reads presence from a path: it sends to every path."""
    def __init__(self, kind, honest, answer, up=None):
        self.kind, self.honest, self.answer = kind, honest, answer
        self.up = up or (lambda t: True)


def send_to_paths(sched, lower, floor, paths, t):
    """TR-4 (fix round 5): the scheduled rung goes to EVERY path every block, whatever any path says is
    already there. A non-final refusal steps down only on the path that gave it (lower(j) is the next
    lower rung of the send set), and never below `floor`, the rung matured at the confirmed tip. Returns
    (the highest rung an honest path accepted, which is what real mempools hold; [(kind, rung)] each
    path reported accepted)."""
    reached, acc = None, []
    for p in paths:
        if not p.up(t):
            continue
        j = sched
        while j is not None:
            a = p.answer(t, j)
            if a is True:
                break
            if a not in (False, "non-final"):      # fix round 6: any other refusal reason ("rung-ahead",
                j = None                           # "conflict", "fee") moves nothing: that path gets
                break                              # nothing this block, the schedule does not move
            j = lower(j)
            if j is not None and floor is not None and j < floor:
                j = None
        if j is None:
            continue
        acc.append((p.kind, j))
        if p.honest:
            reached = j if reached is None else max(reached, j)
    return reached, acc


def placed(acc, rung):
    """TR-4 (fix round 5): a rung counts as placed only when the own node accepted it (or a higher rung of
    the ladder), or at least two counted servers did. One server's "accepted" or "in the mempool" places
    nothing."""
    own = any(k == "own" and j >= rung for k, j in acc)
    return own or sum(1 for k, j in acc if k == "server" and j >= rung) >= 2


def claim_holder(fees, c, wake, rates, mined, backed=0, end=None, view=None, paths=None, obs=None,
                 stop=None, seen=None, per_block=False, cview=None):
    """One holder of a claim ladder (towers and the locked watcher alike, TR-2): from tip `wake` it
    sends G-1's start; for every block the high tip advances with the output unspent it moves one
    rung of the send set up, and a risen reading may move it up sooner (to the lowest matured rung
    at or above it); never above the cap at the high tip; it never reads another holder's rung
    (TR-5). Backed or coin rungs (indices len(fees) .. len(fees) + backed - 1) only under G-2 as
    written, on the CONFIRMED tip alone (fix round 5, rev373a M-14): once THIS holder's coinless top is
    placed (own node or two counted servers, placed()), G-2 counts from the anchor max(confirmed tip
    then, c + 2 * top), facts no single server can move; the first backed rung at confirmed tip
    anchor + 2 with the output unspent, then one per confirmed block, never above the highest backed
    rung matured at the confirmed tip. view(t) gives the holder's (high tip, confirmed tip) when the
    real tip is t (default (t, t)); obs, if given, replaces range(wake, end) by (real tip, high tip,
    confirmed tip) observations (several may share one real tip: minutes inside a block gap). The
    scheduled rung goes to every path (send_to_paths); default one honest own node. rates[t] is its
    reading; mined(t, rung) says whether block t + 1 mines the rung real mempools hold. Returns
    [(t, rung in real mempools)] for each observation until it is mined. Fix round 6: stop(t) is the
    holder's "the output is spent" decision (default never); seen(t, rung) is what some path reports present
    in its mempool, which the round-6 rule never reads; only the withdrawn round-5 wording of TR-5 ("do not
    send the own lower rung while it is there"), seen= given, skips a send on it. Fix round 7 (rev373a M-17,
    rev373b R6-M1): cview(t) gives the holder's (ordinary c, confirmed c), each None until known (default the
    real c for both): the height schedule, G-1's start and the climb count from the ordinary c; the step-down
    floor, G-2's anchor and the backed rungs' maturity from the confirmed c alone; the paths judge maturity on
    the real c."""
    view = view or (lambda t: (t, t))
    cview = cview or (lambda t: (c, c))
    kept = send_set(fees, CLAIM_VB)
    top = len(fees) - 1
    matured = lambda t, j, c=c: c + 1 + 2 * j <= t + 1
    paths = paths or [Path("own", True, matured)]
    order = kept + list(range(top + 1, top + 1 + backed))
    lower = lambda j: max([x for x in order if x < j], default=None)
    end = end if end is not None else c + 200
    obs = obs if obs is not None else [(t,) + tuple(view(t)) for t in range(wake, end)]
    out, cur, anchor, last_hi = [], None, None, None
    for t, hi, conf in obs:
        if stop and stop(t):
            break
        co, cc = cview(t)
        if co is None:                                 # no proven confirmation yet: nothing to schedule
            continue
        cap = claim_cap(fees, co, hi)
        if cap is None:
            continue
        if cur is None:
            cur = claim_start(fees, co, hi, rates(t))
        elif cur < top:
            # fix round 6 (catch-up): one rung per new tip SEEN, however far the tip jumped; a jump of
            # several blocks is a wake (TR-8: G-1's start at the new tip, below). per_block is round 5's
            # one rung per block of the jump, which a catch-up or one lying source turned into many
            for _ in range(min(max(hi - last_hi, 0), BIG if per_block else 1)):
                if cur >= top:
                    break
                nxt = min(j for j in kept if j > cur)      # the top is always kept
                cur = max(cur, min(max(nxt, claim_start(fees, co, hi, rates(t))), cap))
            cur = max(cur, min(claim_start(fees, co, hi, rates(t)), cap))   # a risen reading
        last_hi = hi
        sched = cur
        if cur == top and backed and anchor is not None and conf >= anchor + 2:
            ripe = [j for j in range(top + 1, top + 1 + backed) if matured(conf, j, cc)]
            if ripe:
                sched = min(top + 1 + conf - anchor - 2, max(ripe))
        floor = claim_cap(fees, cc, conf) if cc is not None else None
        if seen and seen(t, sched):                    # round 5's TR-5 wording only (rev373b R5-L1)
            continue
        reached, acc = send_to_paths(sched, lower, floor if floor is not None else kept[0], paths, t)
        if anchor is None and cc is not None and placed(acc, top):
            anchor = max(conf, cc + 2 * top)
        if reached is None:
            continue
        out.append((t, reached))
        if mined(t, reached):
            break
    return out


def confirmed_tip(own, servers, held=-1):
    """TR-7: the confirmed tip and the seen tip. Each chain is a list of header ids by height (index =
    height), already checked to connect to the tower's chain and to pass the network's header rules.
    The confirmed tip is the higher of the highest height at which at least two counted sources (fix
    round 7: any two of them; the own node counts as one source, like a server, never enough alone) report the same header, and `held`, the
    last confirmed tip (it holds there when only one source answers; a reorg is the only way down). The seen tip is the highest any one
    source reports. Fix round 4: the confirmed tip gates only the expensive steps (the last late
    rung, backed and coin rungs); the high tip (high_tip) moves everything else."""
    agreed = -1
    srcs = ([own] if own else []) + list(servers)     # fix round 7: the own node is one of the counted sources
    for i, a in enumerate(srcs):
        for b in srcs[i + 1:]:
            m = min(len(a), len(b))
            h = m - 1
            if a[:m] != b[:m]:
                h = -1
                while h + 1 < m and a[h + 1] == b[h + 1]:
                    h += 1
            agreed = max(agreed, h)
    tc = max(agreed, held)
    ts = max([len(x) - 1 for x in servers if x] + ([len(own) - 1] if own else []) + [held])
    return tc, ts


BLOCK_MIN = 10              # the 10-minute target; block intervals taken as exponential [A]
CLOCK_TAIL = 1e-4           # fix round 5 (rev373b R4-M1): the clock starts only on a gap that ordinary
#                             block-interval variance explains less often than once in 10,000 intervals
CLOCK_AFTER_MIN = 100       # TR-7's clock fallback: minutes with no new header from ANY counted source;
#                             P(gap >= 100 min) = e^-10, about 1 in 22,000 intervals (about once in 150
#                             days at 144 blocks a day); 10 * ln(10,000) = 92.1 rounded up to 100
CLOCK_BLOCK_MIN = 20        # then one block per 20 minutes: deliberately SLOW, half the target rate


def clock_tip(h_last, minutes):
    """TR-7's clock fallback (fix round 5): h_last is the highest header height any counted source has
    shown, `minutes` since a header last RAISED it (a lower or equal header resets nothing, rev373a
    L-13). Before CLOCK_AFTER_MIN minutes it adds nothing; from then one block at CLOCK_AFTER_MIN and
    one more per CLOCK_BLOCK_MIN minutes. It feeds the high tip only (ordinary rungs)."""
    if minutes < CLOCK_AFTER_MIN:
        return h_last
    return h_last + 1 + (minutes - CLOCK_AFTER_MIN) // CLOCK_BLOCK_MIN


def gap_rungs(minutes):
    """Clock blocks a block gap of `minutes` adds (every source live, no block found): the most extra
    climb steps a natural gap can cause (R4-M1's bound)."""
    return clock_tip(0, minutes)


def high_tip(own, servers, clock=-1):
    """TR-7's high tip: the highest height any counted source (own node or one server) reports with
    checked headers, or the clock fallback, whichever is higher. It moves every ordinary step (claim
    rungs, ordinary late rungs, G-6's wake); a stale, lagging or silent source cannot hold it down."""
    return max([len(x) - 1 for x in servers if x] + ([len(own) - 1] if own else []) + [clock])


def replaces(new, old, incr=INCR_RELAY):
    """"Pays more" between two spends of one outpoint, each (fee, vsize) (fix round 4, rev373a L-12):
    BIP 125 rules 3 and 4 (at least the old fee plus the incremental fee on the new size) AND a higher
    feerate (rule 6 before cluster mempool; the feerate diagram after it). The two ladders of one
    output differ in size (152 and 146 vB), so the fee alone is not enough. The node decides."""
    return old is None or (new[0] >= old[0] + math.ceil(incr * new[1])
                           and new[0] * old[1] > old[0] * new[1])


def late_sent(fees, o, c, t, hi, tc, paths, opens, cc=None):
    """TR-1 through TR-4's paths (fix round 5): the late rung real mempools hold at real tip t when the
    holder's tips are (hi, tc): the scheduled rung goes to every path, a non-final refusal steps down
    only on its path, never below the rung due at the confirmed tip. Fix round 7: c is the ordinary c, cc the
    confirmed c (default c; "unknown" is passed as tc = -1 by the caller, so the last rung waits)."""
    kept = send_set(fees, LATE_VB)
    cc = c if cc is None else cc
    sched = late_rung(fees, o, c, hi, opens=opens, tc=tc, cc=cc)
    if sched is None:
        return None
    floor = late_rung(fees, o, cc, tc, opens=opens, tc=tc, cc=cc)
    lower = lambda j: max([x for x in kept if x < j], default=None)
    return send_to_paths(sched, lower, floor, paths, t)[0]


def world(ok, kinds, own=False, lie=0, stale_at=None, down=None, lie_from=None):
    """One holder's sources (fix round 5): its own node (honest) if `own`, and one counted server per
    entry of `kinds`: "honest"; "high" (shows `lie` forged headers above the real tip and answers
    "accepted" or "in the mempool" for every rung, relaying nothing); "stale" (stopped at stale_at:
    its headers and its answers are that height's); "refuse" (honest headers, refuses every rung as
    non-final); "accept" (honest headers, answers "accepted" or "in the mempool" for every rung,
    relays nothing; its headers lie only from real tip lie_from on, if given). ok(t, j) is the honest node's answer for rung j at real tip t (maturity). With
    down = (a, b) every source is silent for a < t < b, blocks come every 10 minutes and the clock runs.
    Returns (view(t) -> (ordinary tip, confirmed tip), paths). Fix round 6: the ordinary tip is the
    confirmed tip with a full source set (full_set: the own node, or three counted servers), the high tip
    only without one (holder_inputs is the round-6 procedure with every input; this is its height part)."""
    real = lambda t: [f"r{h}" for h in range(t + 1)]
    def chain(kind, t):
        if kind == "stale":
            return real(min(t, stale_at))
        forged = kind == "high" and (lie_from is None or t >= lie_from)
        return real(t) + ([f"x{h}" for h in range(t + 1, t + 1 + lie)] if forged else [])
    def sources(t):
        o = real(t) if own else None
        srv = [chain(k, t) for k in kinds]
        tc = confirmed_tip(o, srv)[0]
        return (tc if full_set(own, len(srv)) else high_tip(o, srv)), tc     # fix round 6: the ordinary tip
    def view(t):
        if down and down[0] < t < down[1]:
            h0, c0 = sources(down[0])
            return max(h0, clock_tip(h0, (t - down[0]) * BLOCK_MIN)), c0
        return sources(t)
    up = lambda t: not (down and down[0] < t < down[1])
    answer = {"honest": (True, ok), "high": (False, lambda t, j: True),
              "stale": (True, lambda t, j: ok(min(t, stale_at), j)),
              "refuse": (False, lambda t, j: False), "accept": (False, lambda t, j: True)}
    paths = ([Path("own", True, ok, up)] if own else []) + [
        Path("server", answer[k][0], answer[k][1], up) for k in kinds]
    return view, paths


# ---------------------------------------------------------------- fix round 6: every external input
# rev373a M-16, rev373b R5-M1, R5-L1: each re-check found one more input the rule did not cover. Round 6
# lists every external input the procedure reads (INPUTS), gives each its rule, and checks both invariants
# against one dishonest or stale source per input, by exhaustive search over every source set and scenario.
FULL_SERVERS = 3            # a full source set: the own node, or at least three counted servers answering
FUTURE_MIN = 120            # a header dated more than 2 hours ahead is not counted
BIG = 10 ** 9


def full_set(own, n_servers):
    """Fix round 6 (TR-7): a holder has a full source set when at least three counted sources answer (fix round
    7: the own node counts as one source, like a server: the own node and two servers, or three servers). Then one dishonest or
    stale source, the own node included, is outvoted in both directions, so the ordinary steps run on the
    confirmed tip too. Otherwise (two sources: degraded) one source cannot be outvoted; ordinary steps run on
    the high tip and the standing alert `sources_short` shows."""
    return int(bool(own)) + n_servers >= FULL_SERVERS


class Chain:
    """A source's header chain, compactly (fix round 6): the real chain up to height `fork`, then the
    source's own headers (tag) up to `tip`. The real chain is fork = BIG, tag "r"."""
    __slots__ = ("tip", "fork", "tag")

    def __init__(self, tip, fork=BIG, tag="r"):
        self.tip, self.fork, self.tag = tip, fork, tag


def chain_agree(a, b):
    """The highest height at which chains a and b hold the same header."""
    if a.tag == b.tag:
        return min(a.tip, b.tip)
    return min(a.tip, b.tip, a.fork, b.fork)


def own_consistent(x, own):
    """How far chain x counts toward the confirmed tip next to the own node (fix round 6, M-16: the own
    node's view wins): all of x if it extends or is a prefix of the own node's chain; otherwise only up to
    the last header it shares with the own node (`tip_disagree`)."""
    if own is None:
        return x.tip
    d = chain_agree(x, own)
    return x.tip if d >= min(x.tip, own.tip) else d


def confirmed_tip_c(own, servers, held=-1, own_wins=False):
    """TR-7's confirmed tip on Chain objects (the same rule as confirmed_tip, which the checks compare). Fix
    round 7 (rev373a M-18, rev373b R6-M2, R6-L1): the highest height at which two counted sources report the
    same header, any two of them (the own node counts as one source, like a server), and the held tip. own_wins is round 6's rule (the
    own node's tip counts alone, and servers contradicting it count only to the fork), which one own node on
    a minority branch (eclipsed) holds below the real chain."""
    agreed = -1
    if own_wins:
        for i, a in enumerate(servers):
            for b in servers[i + 1:]:
                agreed = max(agreed, min(chain_agree(a, b), own_consistent(a, own), own_consistent(b, own)))
        return max(own.tip if own else -1, agreed, held)
    srcs = ([own] if own else []) + list(servers)
    for i, a in enumerate(srcs):
        for b in srcs[i + 1:]:
            agreed = max(agreed, chain_agree(a, b))
    return max(agreed, held)


def on_two(srcs, h, tag):
    """Whether at least two of the chains hold header (h, tag): the real chain's header ("r") at or below a
    chain's fork, its own tag above it."""
    return sum(1 for ch in srcs if ch.tip >= h and (ch.tag if h > ch.fork else "r") == tag) >= 2


def on_any(srcs, h, tag):
    return any(ch.tip >= h and (ch.tag if h > ch.fork else "r") == tag for ch in srcs)


def high_tip_c(own, servers, clock=-1):
    return max([x.tip for x in servers] + ([own.tip] if own else []) + [clock])


def fee_reading(own_rate, own_current, server_rates, old=()):
    """Fix round 6 (rev373b R5-M1): the one fee reading a pre-signed ladder ever reads (G-1's start and its
    risen-reading step) and a paid live child's rate. The own node's estimate while the own node is current
    (its tip at most one block below the confirmed tip); otherwise the LOWEST reading of at least two counted
    servers; otherwise none (0: the claim starts at its lowest matured rung and climbs by height). One high
    reading therefore moves nothing; one low reading costs time, never the payment (the climb and G-6), and
    raises `fee_disagree`. old = {"fee_max"} is round 5's "the higher of the servers"; {"own_alone"} is round
    6's "the own node's estimate alone while it is current" (rev373b R6-M2: a current own node whose estimate
    is stale-high after a spike sent a calm late waker 11 to 15 steps up). Fix round 7: the LOWEST current
    reading of the own node and the counted servers, and only when at least two sources give one; the own
    node is one source among them (its estimate reflects its own mempool, which no validation checks)."""
    rs = [r for r in server_rates if r is not None]
    if "fee_max" in old:
        return max(rs + ([own_rate] if own_rate is not None else []), default=0.0)
    if "own_alone" in old:
        if own_rate is not None and own_current:
            return own_rate
        return min(rs) if len(rs) >= 2 else 0.0
    got = rs + ([own_rate] if own_rate is not None and own_current else [])
    return min(got) if len(got) >= 2 else 0.0


class Source:
    """One external source of a holder (fix round 6): kind "own" (the tower's own node) or "server" (a
    counted server). Every input it gives, by real tip t: chain(t), its checked header chain (None: silent);
    answer(t, j), True or a refusal reason ("non-final", "rung-ahead", "conflict", "fee", "missing-inputs")
    for rung j; honest, whether what it accepts reaches real mempools; fee(t), its fee reading (None: none);
    spent(t), whether it reports the watched output spent; seen(t), the rung it reports present (None); fix
    round 7: conf(t), the commitment's confirmation it reports with its proof, (height, tag of the block's
    chain) or None (no report, or no proof)."""
    def __init__(self, kind, chain, answer, honest=True, fee=None, spent=None, seen=None, conf=None):
        self.kind, self.chain, self.answer, self.honest = kind, chain, answer, honest
        self.fee = fee or (lambda t: None)
        self.spent = spent or (lambda t: False)
        self.seen = seen or (lambda t: None)
        self.conf = conf or (lambda t: None)


class HolderInputs:
    """The procedure's reading of every input (TR-7 (c)), for claim_holder and late_sent. Per real tip t (called
    in order): the header chains, after the 2-hour future check (header h dated 10h minutes, a forged header
    above the real tip dated now; the tower's wall clock is 10t + wall minutes; the reference is max(wall
    clock, the confirmed tip's header time), the own node checks against the wall clock alone); the confirmed
    tip (held between blocks; fix round 7: any two counted sources agreeing, the own node counting as one); the
    ordinary tip (the confirmed tip with a full source set, three counted sources answering, else the high
    tip) with the clock fallback on MONOTONIC minutes since it last rose; the paths (every source, the own node
    never dropped); the fee reading (fee_reading); the spend decision (any two counted sources, the own node counting
    as one); fix round 7: the commitment's confirmation (cview: the ordinary c and the confirmed c, each from a
    proven inclusion; `truth` is the real chain's c, which decides whether a proof on the real chain checks);
    and the alerts. `old` switches back one earlier rule at a time, to show what each rule closes: "fee_max"
    (R5-M1), "drop_own" (4.1's node_lag, M-16), "high_tip" (ordinary steps on the high tip with a full set),
    "wall_ref" (the future check against the wall clock alone), "tr5_skip" (R5-L1); round 6's "own_alone"
    (the own node's fee estimate alone), "own_wins" (the own node's tip alone confirmed, its chain winning),
    "own_stop" (the own node's "spent" alone stops) and "c_any" (one server's reported c, unproven)."""
    def __init__(self, sources, old=(), wall=0, held=-1, truth=None):
        self.s, self.old, self.wall, self.held, self.truth = sources, set(old), wall, held, truth
        self.memo, self.base, self.alerts = {}, (held, 0), set()
        self.own_ok, self.dropped, self.tcs, self.chains = {}, {}, {}, {}
        self.c_ord, self.c_conf = None, None
        own = [x for x in sources if x.kind == "own"]
        self.own = own[0] if own else None
        self.paths = [Path(x.kind, x.honest, x.answer, up=self._up(x)) for x in sources]

    def _up(self, x):
        return lambda t: x.chain(t) is not None and not (x.kind == "own" and self.dropped.get(t))

    def _admit(self, ch, t, ref):
        if ch is None or 10 * t <= ref + FUTURE_MIN:
            return ch
        lim = (ref + FUTURE_MIN) // 10
        return Chain(min(ch.tip, lim), ch.fork, ch.tag) if lim >= 0 else None

    def view(self, t):
        if t in self.memo:
            return self.memo[t]
        now = 10 * t + self.wall
        own = self._admit(self.own.chain(t), t, now) if self.own else None
        ref = now if "wall_ref" in self.old else max(now, 10 * self.held)
        raw = [x.chain(t) for x in self.s if x.kind == "server"]
        srv = [self._admit(ch, t, ref) for ch in raw if ch is not None]
        srv = [ch for ch in srv if ch is not None]
        if sum(1 for a, b in zip([ch for ch in raw if ch is not None], srv) if b.tip < a.tip) >= 2:
            self.alerts.add("clock_skew")
        tc = confirmed_tip_c(own, srv, self.held, "own_wins" in self.old)
        self.held = tc
        hi = high_tip_c(own, srv)
        both = ([own] if own is not None else []) + srv
        full = (own is not None or len(srv) >= FULL_SERVERS) if "own_wins" in self.old else len(both) >= FULL_SERVERS
        base = tc if full and "high_tip" not in self.old else hi
        if base > self.base[0]:
            self.base = (base, t)
        ordinary = max(base, clock_tip(self.base[0], (t - self.base[1]) * BLOCK_MIN))
        if not full:
            self.alerts.add("sources_short")
        if own is not None and own.tip < tc - 1:
            self.alerts.add("node_lag")
        if any(chain_agree(a, b) < min(a.tip, b.tip) for i, a in enumerate(both) for b in both[i + 1:]):
            self.alerts.add("tip_disagree")
        self.dropped[t] = "drop_own" in self.old and own is not None and hi - own.tip > 1
        self.own_ok[t] = own is not None and own.tip >= tc - 1
        self.tcs[t], self.chains[t] = tc, (both, full)
        self.memo[t] = (ordinary, tc)
        return ordinary, tc

    def cview(self, t):
        """Fix round 7 (rev373a M-17, rev373b R6-M1): the commitment's confirmation, as (ordinary c, confirmed
        c); None until known. A report counts only with its proof: a Merkle proof (or the block itself) against
        a header the tower holds, so a proof on the real chain checks only at the real c, and one on a source's
        own branch only where that branch carries the block. The confirmed c is a proven inclusion in a block
        any two counted sources hold (the own node counts as one), at or below the confirmed tip; held once known
        (only a reorg of the confirmed chain moves it). The ordinary c is the confirmed c with a full source
        set; otherwise the EARLIEST proven inclusion on any checked chain (so no ordinary step is late), held.
        "c_any" is the unproven rule: the first counted server's report alone, whatever it says."""
        self.view(t)
        both, full = self.chains[t]
        reps = [(x, x.conf(t)) for x in self.s if x.chain(t) is not None and x.conf(t) is not None]
        if "c_any" in self.old:                       # one server's report, unproven (a get_history height)
            first = next((x for x in self.s if x.kind == "server"), None)
            if first is not None and self.c_ord is None and first.chain(t) is not None and first.conf(t):
                self.c_ord = self.c_conf = first.conf(t)[0]
            return self.c_ord, self.c_conf
        proven = [(h, tag) for _, (h, tag) in reps
                  if (h == self.truth if tag == "r" else True) and on_any(both, h, tag)]
        conf = [h for h, tag in proven if h <= self.tcs[t] and on_two(both, h, tag)]
        if conf and self.c_conf is None:
            self.c_conf = min(conf)
        if full:
            self.c_ord = self.c_conf
        elif proven:
            self.c_ord = min([h for h, _ in proven] + ([self.c_ord] if self.c_ord is not None else []))
        return self.c_ord, self.c_conf

    def rate(self, t):
        self.view(t)
        rs = [x.fee(t) for x in self.s if x.kind == "server" and x.chain(t) is not None]
        own = self.own.fee(t) if self.own and self.own.chain(t) is not None else None
        got = [r for r in rs + [own] if r is not None]
        if got and max(got) > 2 * max(min(got), 1e-9):
            self.alerts.add("fee_disagree")
        return fee_reading(own, self.own_ok.get(t, False), rs, self.old)

    def stop(self, t):
        """The output counts as spent only on two counted sources' report, B deep (fix round 7: any two; the own node
        counts as one source; "own_stop" is round 6's rule, the own node's report alone)."""
        up = [x for x in self.s if x.chain(t) is not None]
        own = any(x.kind == "own" and x.spent(t) for x in up)
        if "own_stop" in self.old:
            return own or sum(1 for x in up if x.kind == "server" and x.spent(t)) >= 2
        return sum(1 for x in up if x.spent(t)) >= 2

    def seen(self, t, j):
        if "tr5_skip" not in self.old:
            return False                    # the round-6 rule never reads presence
        return any(x.seen(t) is not None and x.seen(t) > j for x in self.s if x.chain(t) is not None)


MEMBER_ALERTS = ("sources_short", "tip_stalled")            # shown to the member, the locked screen included
OPERATOR_ALERTS = ("node_lag", "clock_skew", "fee_disagree", "tip_disagree")


def child_rate(own_rate, own_current, server_rates, ceiling):
    """A paid live child (4.3's payout row; rev373a L-16): min(the round-6 fee reading, the preset's ceiling)."""
    return min(fee_reading(own_rate, own_current, server_rates), ceiling)


def child_rebuild(refusals):
    """Rebuild a paid live child at the incremental fee above only on a "fee" refusal from the own node or
    from two counted servers (rev373a L-16); refusals is [(kind, reason)]."""
    fee = [k for k, r in refusals if r == "fee"]
    return "own" in fee or fee.count("server") >= 2


def one_output(p, c, lh, market, x=None, y=None, y_dies=None, end=None):
    """TR-6: a host-offered output carrying both a claim ladder (holder x, claim blob only) and a
    late ladder (holder y, late blob only), or both held by one holder (x == y == 'both'). Each runs
    its own schedule on the one outpoint and sends only its own scheduled rung; the mempool keeps a
    spend until one replaces it (replaces()); a block mines the mempool's spend when it pays at least
    `market` sat/vB. Returns (mined height or None, the highest fee ever in the mempool, a list of
    (t, mempool fee, x's scheduled fee, y's scheduled fee))."""
    cf, lf = claim_fees(p), late_fees(p)
    end = end if end is not None else c + LATE_W + 1
    pool, hi, log = None, 0, []
    xs = dict(claim_holder(cf, c, c, lambda t: market, lambda t, j: False, end=end)) if x else {}
    for t in range(c, end):
        sx = (cf[xs[t]], CLAIM_VB) if t in xs and xs[t] is not None else None
        jy = late_rung(lf, lh, c, t, opens=c + LATE_W) if y and (y_dies is None or t < y_dies) else None
        sy = (lf[jy], LATE_VB) if jy is not None else None
        sends = [s for s in (sx, sy) if s]
        if x == "both" and sx and sy:       # a holder of both sends the one that pays more (L-12)
            sends = [sx if sx[0] * sy[1] > sy[0] * sx[1] else sy]
        for s in sends:
            if replaces(s, pool):
                pool = s
        hi = max(hi, pool[0] if pool else 0)
        log.append((t, pool[0] if pool else None, sx[0] if sx else None, sy[0] if sy else None))
        if pool and pool[0] >= market * pool[1]:
            return t + 1, hi, log
    return None, hi, log


def ranges(js):
    """[0, 1, 2, 5, 7, 8] -> '0 to 2, 5, 7 to 8'."""
    out, i = [], 0
    while i < len(js):
        k = i
        while k + 1 < len(js) and js[k + 1] == js[k] + 1:
            k += 1
        out.append(f"{js[i]}" if k == i else f"{js[i]} to {js[k]}")
        i = k + 1
    return ", ".join(out) if out else "none"


def rungs_for_range(lo, hi, step):
    """Rungs of a geometric schedule from lo to at least hi (both rates in sat/vB)."""
    return 1 + max(0, math.ceil(math.log(hi / lo) / math.log(step) - 1e-9))


def penalty_state(pending):
    """Signed rungs and bytes of one revoked state's penalty ladders (channel.md 10.3, 10.3a)."""
    rungs = PEN_RUNGS_T0 + pending * (PEN_RUNGS_T1 + PEN_RUNGS_T2)
    signed = PEN_RUNGS_T0 * V0_BYTES + pending * (PEN_RUNGS_T1 + PEN_RUNGS_T2) * V1_BYTES
    return rungs, signed


def state_blob_size():
    """channel.md 11.2's formula, the fullest state's ladders padded to 1,024."""
    raw = 12 + (43 + PEN_RUNGS_T0 * (4 + V0_BYTES)) + MAX_PENDING * (
        (43 + PEN_RUNGS_T1 * (4 + V1_BYTES)) + (43 + PEN_RUNGS_T2 * (4 + V1_BYTES)))
    return 1024 * math.ceil(raw / 1024)


def late_update(host_offered, templated):
    """LH-1 (b), late ladders: signatures and the tower blob (padded to 5 ladders) for one host
    commitment, and the member's backup bytes."""
    ladders = 1 + host_offered
    sigs = LATE_RUNGS * ladders
    if templated:
        blob = LATE_MAX_LADDERS * (LATE_TPL_BASE + LATE_RUNGS * LATE_TPL_RUNG)
    else:
        blob = LATE_BLOB
    backup = POINT_BYTES + HTLC_ENTRY * host_offered
    return sigs, blob, backup


def per_update(host_offered, pending, lh1):
    """(tower bytes received, tower bytes kept, phone bytes, member signatures) for one update.
    lh1 is None (today), 'full' (1.0: complete blobs, deleted at revocation), 'expire' (complete
    blobs kept to retain_until, watchtower.md 2.7's MAY) or 'tpl' (templated, after 1.0)."""
    rungs, signed = penalty_state(pending)
    tower_in = STATE_BLOB + BLOB_TAG + BACKUP_BLOB + BLOB_TAG
    tower_kept = tower_in
    phone = signed + SECRET_BYTES
    sigs = rungs + 1 + pending + 1       # penalties, the partial signature, HTLC txs, own child
    if lh1:
        s, blob, backup = late_update(host_offered, lh1 == "tpl")
        sigs += s
        tower_in += blob + BLOB_TAG
        if lh1 == "expire":
            tower_kept += blob + BLOB_TAG
        phone += backup
    return tower_in, tower_kept, phone, sigs


def table_a():
    rows = ["| Case | Member signatures | Signing time | Phone bytes | Tower bytes received | "
            "Tower bytes kept |", "|---|---:|---:|---:|---:|---:|"]
    cases = [("Today (penalty ladders), typical state", 1, 1, None),
             ("Today, fullest state (4 + 4 pending)", 4, MAX_PENDING, None),
             ("+ LH-1, 1.0 (complete blobs, deleted at revocation), typical", 1, 1, "full"),
             ("+ LH-1, 1.0 (complete blobs, deleted at revocation), fullest", 4, MAX_PENDING, "full"),
             ("+ LH-1, 1.0 (complete blobs, left to expire), typical", 1, 1, "expire"),
             ("+ LH-1, templated blobs (after 1.0, PSM-7), fullest", 4, MAX_PENDING, "tpl")]
    for name, ho, pending, lh1 in cases:
        tin, kept, phone, sigs = per_update(ho, pending, lh1)
        rows.append(f"| {name} | {sigs} | {fmt(sigs * SIG_MS)} ms | {fmt(phone)} | {fmt(tin)} | "
                    f"{fmt(kept)} |")
    return rows


def table_b():
    rows = ["| Payment p (sat) | Claim rungs | Claim bytes (phone) | Tower bytes, unpadded | "
            "Tower bytes, padded (PSM-10 (a)) | Signing time | Top rung rate (sat/vB) |",
            "|---:|---:|---:|---:|---:|---:|---:|"]
    padded = claim_blob_size() + BLOB_TAG
    for p in (2_220, 10_000, 50_000, 150_000, 1_000_000, 10_000_000):
        f = claim_fees(p)
        rows.append(f"| {fmt(p)} | {len(f)} | {fmt(len(f) * CLAIM_BYTES)} | "
                    f"{fmt(len(f) * CLAIM_BYTES + BLOB_TAG)} | {fmt(padded)} | "
                    f"{fmt(len(f) * SIG_MS)} ms | {fmt(round(f[-1] / CLAIM_VB, 1))} |")
    rows.append(f"| cover rungs at F = 20,000 (host signatures, [PR 369]) | {COVER_RUNGS_F20K} | "
                f"{fmt(COVER_RUNGS_F20K * SIG_BYTES)} | {fmt(COVER_RUNGS_F20K * SIG_BYTES)} | "
                f"inside the claim blob | host side | — |")
    return rows


def day_figures(u, lh1):
    tin, kept, phone, sigs = per_update(TYPICAL_HOST_OFFERED, 1, lh1)
    received = u / 2 * RECEIVED_SHARE
    claim_n = len(claim_fees(10_000))
    standing = LATE_UNREVOKED * (LATE_BLOB + BLOB_TAG) if lh1 == "full" else 0
    return {"tower_in": u * tin + received * (claim_blob_size() + BLOB_TAG),
            "kept_day": u * kept, "standing": standing,
            "phone": u * phone + received * claim_n * CLAIM_BYTES,
            "sigs": u * sigs + received * claim_n}


def table_c():
    rows = ["| Updates a day | Scheme | Tower bytes received a day | Tower storage after 30 days | "
            "Tower storage after a year | Phone bytes a day | Member signatures a day |",
            "|---:|---|---:|---:|---:|---:|---:|"]
    for u in (1, 10, 100):
        for name, lh1 in (("today", None), ("+ LH-1, 1.0, deleted at revocation", "full"),
                          ("+ LH-1, 1.0, left to expire", "expire")):
            d = day_figures(u, lh1)
            rows.append(f"| {u} | {name} | {fmt(round(d['tower_in']))} | "
                        f"{fmt(d['kept_day'] * DAYS + d['standing'])} | "
                        f"{fmt(d['kept_day'] * RETENTION_DAYS + d['standing'])} | "
                        f"{fmt(round(d['phone']))} | {fmt(round(d['sigs']))} |")
    return rows


def table_d():
    rows = ["| Schedule | From (sat/vB) | To (sat/vB) | Step | Rungs | Bytes a ladder | "
            "Most a forced moment overpays |", "|---|---:|---:|---:|---:|---:|---|"]
    cases = [("Penalty profile (channel.md 10.3a)", 10, 200, None),
             ("Claim ladder (CLAIM-SAFETY 5.1), p = 1,000,000", CLAIM_START, None, CLAIM_STEP),
             ("Late ladder (#374 LHR-4), V = 100,000", LATE_FIRST_RATE, "late", 2.0),
             ("x1.5 from 1", 1, 256, 1.5),
             ("x2 from 1", 1, 256, 2.0),
             ("x2 from 0.11", CLAIM_START, 256, 2.0),
             ("x1.25 from 1", 1, 256, 1.25)]
    for name, lo, hi, step in cases:
        size = CLAIM_BYTES
        if step is None:
            n, st, size = len(PEN_RATES), "fixed", V0_BYTES
            over = f"{max(b / a for a, b in zip(PEN_RATES, PEN_RATES[1:])):g}x (between 50 and 200)"
        elif hi is None:
            n = len(claim_fees(1_000_000))
            hi = round((1_000_000 - KEEP) / CLAIM_VB, 1)
            st, over = f"x{step}", f"{step}x"
        elif hi == "late":
            f = late_fees(100_000)
            n, size = len(f), LATE_RUNG_BYTES
            hi = round(f[-1] / LATE_VB, 1)
            st, over = "x2, cut at V/2", "2x below the cut; then V/2 to V − 330 (last rung)"
        else:
            n, st, over = rungs_for_range(lo, hi, step), f"x{step}", f"{step}x"
        rows.append(f"| {name} | {fmt(lo)} | {fmt(hi)} | {st} | {n} | {fmt(n * size)} | {over} |")
    rows.append(f"| One transaction + P2A anchor, child live | R | any | — | 1 | "
                f"{fmt(CLAIM_BYTES + P2A_OUT_BYTES)} | none: the child's payer sets the rate live |")
    return rows


def skipped(fees, vb):
    kept = send_set(fees, vb)
    return [j for j in range(len(fees)) if j not in kept]


def table_f():
    """The late schedule by height (TR-1) at c >= L (B-28, every rung valid), signet W = 144: the
    rung every holder sends, by tip offset from c, whatever the market."""
    rows = ["| Tip − c | V = 2,220: rung, fee | V = 15,000: rung, fee | V = 100,000: rung, fee |",
            "|---:|---|---|---|"]
    lads = [late_fees(v) for v in (2_220, 15_000, 100_000)]
    for d in (0, 12, 24, 36, 48, 60, 72, 120, 131, 132, 143):
        cells = []
        for f in lads:
            j = late_rung(f, 0, 0, d, opens=LATE_W)
            cells.append(f"{j}, {fmt(f[j])}")
        rows.append(f"| {d} | " + " | ".join(cells) + " |")
    return rows


def table_e():
    rows = ["| Ladder | Rungs | Below 1 sat/vB (cannot relay alone) | Cannot replace the rung below "
            "at 1 sat/vB incremental | Outside the send set (0.1 sat/vB reference) | Top rung's fee (sat) |",
            "|---|---:|---|---|---|---:|"]
    for p in (2_220, 10_000, 1_000_000):
        f = claim_fees(p)
        low = [j for j, x in enumerate(f) if x < OLD_POLICY * CLAIM_VB]
        norep = [j for j in range(1, len(f)) if f[j] - f[j - 1] < OLD_POLICY * CLAIM_VB]
        rows.append(f"| claim, p = {fmt(p)} | {len(f)} | {ranges(low)} | {ranges(norep)} | "
                    f"{ranges(skipped(f, CLAIM_VB))} | {fmt(f[-1])} |")
    for v in (15_000, 100_000):
        f = late_fees(v)
        low = [j for j, x in enumerate(f) if x < OLD_POLICY * LATE_VB]
        norep = [j for j in range(1, len(f)) if f[j] - f[j - 1] < OLD_POLICY * LATE_VB]
        rows.append(f"| late (LHR-4), V = {fmt(v)} | {len(f)} | {ranges(low)} | {ranges(norep)} "
                    f"(equal fees at the cut) | {ranges(skipped(f, LATE_VB))} | {fmt(f[-1])} |")
    pen = [r * V0_BYTES for r in PEN_RATES]
    rows.append(f"| penalty, to_local (297 vB) | 4 | none | "
                f"{ranges([j for j in range(1, 4) if pen[j] - pen[j - 1] < V0_BYTES])} | "
                f"{ranges(skipped(pen, V0_BYTES))} | {fmt(pen[-1])} |")
    pkg = (math.ceil(0.1 * TREE_PARENT_VB) + P2A_VALUE) / (TREE_PARENT_VB + ANCHOR_CHILD_VB)
    rows.append(f"| tree parent at R = 0.1 + anchor-only child (package) | 1 | "
                f"package {pkg:.2f} sat/vB: below 1 | — | needs a funded child | — |")
    return rows


C_REF = 1_000               # the commitment's confirmation height c in the round-5 scenarios
LIARS = ("none", "high6", "high132", "stale", "refuse", "accept")
CONFIGS = {"own": (True, 2), "three": (False, 3), "two": (False, 2)}
CONFIG_NAMES = {"own": "own node + 2 servers", "three": "3 servers", "two": "2 servers, no own node"}
LIAR_NAMES = {"none": "none (all honest)", "high6": "headers 6 high, 'accepted' to all",
              "high132": "headers 132 high, 'accepted' to all", "stale": "stale from c + 2",
              "refuse": "refuses every rung as non-final", "accept": "'accepted' / 'in the mempool' to all"}


@functools.lru_cache(maxsize=None)
def liar_cells(c=C_REF):
    """Fix round 5's one table, from the model: for each source set (CONFIGS) and each kind of one
    dishonest server (LIARS), what reaches real mempools. claim: p = 15,000 at a 20 sat/vB market and
    reading, (block it confirms in, fee). backed: p = 2,220 at 20 sat/vB (above its coinless top), the
    real tip at which the first backed rung reaches a mempool (None: never, the stall). cut / cut_le:
    V = 15,000's late ladder, the tip at which the cut rung (7,500) first reaches a mempool, at c > L
    (every nLockTime passed) and at c = L. last: the tip at which the last late rung (V - 330) first
    reaches a mempool (None: never before O = c + 144)."""
    f15, f22, fl = claim_fees(15_000), claim_fees(2_220), late_fees(15_000)
    top22, cutj = len(f22) - 1, max(send_set(fl, LATE_VB)[:-1])
    okc = lambda t, j: c + 1 + 2 * j <= t + 1
    at20 = lambda t, j: j < len(f15) and f15[j] >= 20 * CLAIM_VB
    cells = {}
    for cfg, (own, n) in CONFIGS.items():
        for liar in LIARS:
            kinds = ["honest"] * n
            lie = int(liar[4:]) if liar.startswith("high") else 0
            if liar != "none":                           # the liar is asked first, so a refusal
                kinds[0] = "high" if lie else liar        # that leaked to other paths would show
            v, ps = world(okc, kinds, own, lie, c + 2)
            seq = claim_holder(f15, c, c, lambda t: 20, at20, end=c + LATE_W, view=v, paths=ps)
            claim = (seq[-1][0] + 1, f15[seq[-1][1]]) if seq and at20(*seq[-1]) else None
            seqb = claim_holder(f22, c, c, lambda t: 20, lambda t, j: False, backed=BACKED_MAX,
                                end=c + LATE_W, view=v, paths=ps)
            m30 = lambda t, j: j < len(f15) and f15[j] >= 30 * CLAIM_VB
            vj, pj = world(okc, kinds, own, lie, c + 2, lie_from=c + 41)    # the lie starts mid-climb
            seql = claim_holder(f15, c, c + 40, lambda t: 2, m30, end=c + LATE_W, view=vj, paths=pj)
            low = (seql[-1][0] + 1, f15[seql[-1][1]]) if seql and m30(*seql[-1]) else None
            r = {"claim": claim, "low": low, "backed": next((t for t, j in seqb if j > top22), None), "last": None}
            for o, key in ((c - 200, "cut"), (c, "cut_le")):
                vl, pl = world(lambda t, j, o=o: t >= o + j * LATE_K, kinds, own, lie, c + 2)
                r[key] = None
                for t in range(c, c + LATE_W):
                    hi, tc = vl(t)
                    j = late_sent(fl, o, c, t, hi, tc, pl, opens=c + LATE_W)
                    if j is not None and j >= cutj and r[key] is None:
                        r[key] = t
                    if key == "cut" and j == len(fl) - 1 and r["last"] is None:
                        r["last"] = t
            cells[(cfg, liar)] = r
    return cells


GAP_CASES = ((1_000_000, 2, 59), (15_000, 1, 37))    # R4-M1's two late wakers: p, reading, wake - c
GAP_MIN = (30, 45, 60, 99, 100, 120, 140, 180, 240)


def gap_table(c=C_REF, clock=None, per_block=False):
    """R4-M1: a holder that wakes at c + d in a calm market sends G-1's start; then no block is found for
    `g` minutes while every source stays live (real tip and confirmed tip unchanged). The clock (default
    clock_tip) moves the high tip; the honest node refuses anything not matured. Returns {(p, reading,
    wake, start rung): [(g, rung in mempools when the next block comes)]}."""
    clock = clock or clock_tip
    out = {}
    for p, rate, d in GAP_CASES:
        f, w = claim_fees(p), c + d
        start = claim_start(f, c, w, rate)
        row = []
        for g in GAP_MIN:
            obs = [(w, w, w)] + [(w, clock(w, m), w) for m in range(5, g + 1, 5)]
            seq = claim_holder(f, c, w, lambda t: rate, lambda t, j: False, obs=obs, per_block=per_block)
            row.append((g, seq[-1][1]))
        out[(p, rate, w, start)] = row
    return out


def table_g():
    """R4-M1: a natural block gap, every source live; the rung a late waker holds when the block comes."""
    old = lambda h, m: h + (m // 5 if m >= 30 else 0)           # round 4's clock: 30 minutes, 5 per block
    new, was = gap_table(), gap_table(clock=old, per_block=True)    # round 4 as it ran
    rows = ["| Gap with no block (minutes) | Share of 10-minute intervals that long | Clock blocks added | "
            "p = 1,000,000 at 2 sat/vB, wake c + 59: round 4 | fix round 5 | "
            "p = 15,000 at 1 sat/vB, wake c + 37: round 4 | fix round 5 |", "|---:|---:|---:|---|---|---|---|"]
    keys = list(new)
    for i, g in enumerate(GAP_MIN):
        cells = []
        for k in keys:
            f = claim_fees(k[0])
            jo, jn = was[k][i][1], new[k][i][1]
            cells += [f"rung {jo}, {fmt(f[jo])} sat", f"rung {jn}, {fmt(f[jn])} sat"]
        share = math.exp(-g / BLOCK_MIN)
        rows.append(f"| {g} | 1 in {fmt(round(1 / share))} | {gap_rungs(g)} | " + " | ".join(cells) + " |")
    return rows


def table_h():
    """Fix round 5's one table, from the model (liar_cells)."""
    cells = liar_cells()
    c = C_REF
    at = lambda t: "never (stalls, tip_stalled)" if t is None else f"c + {t - c}"
    rows = ["| Sources | The one dishonest server | Claim p = 15,000 at 20 sat/vB: confirmed, fee | "
            "Same, a 2 sat/vB reading in a 30 sat/vB market, wake c + 40, the lie from c + 41 | "
            "First backed rung, p = 2,220 at 20 sat/vB | Late cut rung first sent, c > L | same, c = L | "
            "Last late rung first sent |", "|---|---|---|---|---|---|---|---|"]
    for cfg in CONFIGS:
        for liar in LIARS:
            r = cells[(cfg, liar)]
            cl, lo = (("never" if x is None else f"c + {x[0] - c}, {fmt(x[1])} sat") for x in (r["claim"], r["low"]))
            rows.append(f"| {CONFIG_NAMES[cfg]} | {LIAR_NAMES[liar]} | {cl} | {lo} | {at(r['backed'])} | "
                        f"{at(r['cut'])} | {at(r['cut_le'])} | {at(r['last'])} |")
    return rows


# Fix round 6: the one-liar search. Each input the procedure reads, and each way one source can lie about
# it or go stale (LIES); every source set (CONFIGS); every scenario (SCENARIOS). The honest run of the same
# scenario and source set is the reference.
INPUTS = (
    ("Headers and heights", ("high1", "high6", "high132", "stale", "silent", "fork", "own_high6", "own_fork")),
    ("The commitment's confirmation", ("c_early", "c_early_fork", "c_late", "c_late_fork", "c_none",
                                       "own_c_none", "own_c_late", "own_c_fork")),
    ("Peer liveness and lag", ("flap", "own_stale", "own_silent")),
    ("Mempool acceptance", ("accept_all", "high6_accept", "own_accept")),
    ("Refusals and their reasons", ("refuse_nonfinal", "refuse_rung_ahead", "refuse_conflict", "refuse_fee",
                                    "high6_refuse", "own_refuse_nonfinal", "own_refuse_fee")),
    ("Fee readings", ("fee_high", "fee_low", "fee_silent", "own_fee_high", "own_fee_low", "own_fee_silent")),
    ("Seen transactions", ("seen_top", "own_seen_top")),
    ("Spend status", ("spent_false", "own_spent")),
    ("Time (the tower's clock)", ("wall_behind", "wall_ahead")),
)
LIE_NAMES = {
    "high1": "headers 1 high", "high6": "headers 6 high (testnet's most)", "high132": "headers 132 high (unchecked)",
    "stale": "stale from c + 2", "silent": "silent", "fork": "its own fork from c + 2, one block longer",
    "own_high6": "the own node 6 high (eclipsed on a testnet minimum-difficulty branch)",
    "own_fork": "the own node eclipsed on a slower branch from c + 2",
    "c_early": "reports c 40 early, unproven", "c_early_fork": "proves c 6 early on its own branch from c − 7",
    "c_late": "reports c 20 late, unproven", "c_late_fork": "proves c 20 late on its own branch from c − 1",
    "c_none": "withholds the confirmation", "own_c_none": "the own node withholds the confirmation (no index)",
    "own_c_late": "the own node reports c 20 late, unproven",
    "own_c_fork": "the own node eclipsed on a branch from c − 1 where c is 20 late",
    "flap": "answers every other block", "own_stale": "the own node stuck at c + 2 (a spike's reading)",
    "own_silent": "the own node down", "accept_all": "'accepted' / 'in the mempool' for every rung",
    "high6_accept": "headers 6 high and 'accepted' for every rung",
    "own_accept": "the own node's acceptances reach no other mempool (eclipsed)",
    "refuse_nonfinal": "refuses every rung as non-final", "refuse_rung_ahead": "refuses every rung: 'a higher rung is there'",
    "refuse_conflict": "refuses every rung: 'conflict'", "refuse_fee": "refuses every rung: 'fee too low'",
    "high6_refuse": "headers 6 high and refuses every rung as non-final (M-16)",
    "own_refuse_nonfinal": "the own node refuses every rung as non-final",
    "own_refuse_fee": "the own node refuses every rung: 'fee too low' (its policy)",
    "fee_high": "reads 1,000 sat/vB", "fee_low": "reads 0.1 sat/vB", "fee_silent": "gives no reading",
    "own_fee_high": "the own node, current, reads 1,000 sat/vB (a stale estimate after a spike)",
    "own_fee_low": "the own node, current, reads 0.1 sat/vB", "own_fee_silent": "the own node gives no reading",
    "seen_top": "reports the top rung present", "own_seen_top": "the own node reports the top rung present",
    "spent_false": "reports the output spent", "own_spent": "the own node reports the output spent",
    "wall_behind": "wall clock 24 hours behind", "wall_ahead": "wall clock 10 hours ahead"}
WALL = {"wall_behind": -1440, "wall_ahead": 600}
PEN_SEND_BY = 100           # [A] penalty_send_by - c = W - B - A - M at signet W = 144, B + A + M taken as 44
# claim: (p, market sat/vB, honest reading, wake - c, backed rungs); late: V = 15,000, rung 0's lock o - c
SCENARIOS = (("spike", "claim", (15_000, 20, 20, 0, 0)), ("climb", "claim", (15_000, 30, 2, 40, 0)),
             ("calm late waker", "claim", (15_000, 1, 1, 37, 0)),
             ("calm late waker, p = 1,000,000", "claim", (1_000_000, 2, 2, 59, 0)),
             ("backed", "claim", (2_220, 20, 20, 0, BACKED_MAX)), ("calm, backed", "claim", (2_220, 8, 8, 0, BACKED_MAX)),
             ("late, c > L", "late", (15_000, -200)), ("late, c = L", "late", (15_000, 0)),
             ("penalty", "penalty", ()))


def lie_sources(cfg, lie, okf, fee0, c=C_REF):
    """The sources of one holder: CONFIGS[cfg], every one honest except as `lie` says (server 0, or the own
    node for own_*). okf(cx)(t, j): whether rung j is final at tip t on a chain where the commitment confirmed
    at cx (the real chain: cx = c). Fix round 7: the own node lies about every input too; its only assumed
    honesty is consensus validity it checks itself (its headers are valid on the branch it follows, and what it
    accepts or refuses as non-final is right for that branch)."""
    own, n = CONFIGS[cfg]
    real = lambda t: Chain(t)
    ok = okf(c)
    fin = lambda h, k=ok: (lambda t, j: True if k(h(t), j) else "non-final")     # final at the tip h(t) it follows
    honest = lambda kind: Source(kind, real, fin(lambda t: t), True, fee=lambda t: fee0,
                                 conf=lambda t: (c, "r") if t >= c else None)
    srcs = ([honest("own")] if own else []) + [honest("server") for _ in range(n)]
    if lie.startswith("own_"):
        if not own:
            return None
        x, lie = srcs[0], lie[4:]
    else:
        x = srcs[1 if own else 0]
    lift = int(lie[4:].split("_")[0]) if lie.startswith("high") else 0
    if lift:
        x.chain = lambda t, k=lift: Chain(t + k, t, "x")
        if x.kind == "own":                     # a validating node on a higher branch: right for that branch
            x.answer, x.honest = fin(lambda t, k=lift: t + k), False
    if lie in ("high6_accept", "accept_all"):
        x.answer, x.honest = (lambda t, j: True), False
    if lie == "accept":
        x.honest = False
    if lie in ("high6_refuse", "refuse_nonfinal"):
        x.answer, x.honest = (lambda t, j: "non-final"), False
    for r in ("rung_ahead", "conflict", "fee"):
        if lie == "refuse_" + r:
            x.answer, x.honest = (lambda t, j, r=r: r.replace("_", "-")), False
    if lie in ("stale", "fork") and x.kind == "own":
        if lie == "stale":                      # the own node stuck at c + 2, its estimate a spike's
            x.chain, x.answer, x.fee = (lambda t: Chain(min(t, c + 2))), fin(lambda t: min(t, c + 2)), (lambda t: 1_000)
        else:                                   # eclipsed on a minority branch that grows at half the rate
            tip = lambda t: t if t <= c + 2 else c + 2 + (t - c - 2) // 2
            x.chain, x.answer, x.honest = (lambda t: Chain(tip(t), c + 2, "y")), fin(tip), False
    elif lie == "stale":
        x.chain, x.answer = (lambda t: Chain(min(t, c + 2))), fin(lambda t: min(t, c + 2))
    elif lie == "fork":
        x.chain, x.answer, x.honest = (lambda t: Chain(t + 1, c + 2, "y")), (lambda t, j: "missing-inputs"), False
    if lie == "silent":
        x.chain = lambda t: None
    if lie == "flap":
        x.chain = lambda t: Chain(t) if t % 2 == 0 else None
    if lie in ("fee_high", "fee_low", "fee_silent"):
        x.fee = {"fee_high": lambda t: 1_000, "fee_low": lambda t: 0.1, "fee_silent": lambda t: None}[lie]
    if lie == "seen_top":
        x.seen = lambda t: BIG
    if lie in ("spent_false", "spent"):
        x.spent = lambda t: True
    # the commitment's confirmation (fix round 7): an unproven report on the real chain fails its proof; a
    # branch of the source's own carries T where that source says, and its mempool holds what is final there
    if lie == "c_early":
        x.conf = lambda t: (c - 40, "r")
    if lie == "c_late":
        x.conf = lambda t: (c + 20, "r") if t >= c + 20 else None
    if lie == "c_none":
        x.conf = lambda t: None
    if lie == "c_early_fork":
        x.chain, x.conf = (lambda t: Chain(t, c - 7, "e")), (lambda t: (c - 6, "e"))
        x.answer, x.honest = fin(lambda t: t, okf(c - 6)), False
    if lie in ("c_late_fork", "c_fork"):
        x.chain, x.conf = (lambda t: Chain(t, c - 1, "z")), (lambda t: (c + 20, "z") if t >= c + 20 else None)
        x.answer, x.honest = fin(lambda t: t, okf(c + 20)), False
    return srcs


@functools.lru_cache(maxsize=None)
def search_run(scn, cfg, lie, old=(), c=C_REF):
    """One run of one scenario with one lying source (lie "none": all honest). Returns a dict: trace
    {real tip: rung in real mempools}, order (the send set, backed rungs after), conf (block mined in, or
    None), backed (first backed rung's tip), last (the last late rung's tip), alerts. Fix round 7: the holder's
    c comes from its sources (HolderInputs.cview); a penalty scenario sends its matured rung from the first
    proven confirmation and is lost if not mined by penalty_send_by."""
    kind, args = dict((s[0], s[1:]) for s in SCENARIOS)[scn]
    end = c + LATE_W
    if kind == "claim":
        p, market, rate0, wake, backed = args
        f = claim_fees(p)
        top = len(f) - 1
        okf = lambda cx: (lambda t, j: cx + 1 + 2 * j <= t + 1)
        srcs = lie_sources(cfg, lie, okf, rate0, c)
        if srcs is None:
            return None
        hin = HolderInputs(srcs, old, WALL.get(lie, 0), held=c - 1, truth=c)
        mined = lambda t, j: j > top or f[j] >= market * CLAIM_VB
        seq = claim_holder(f, c, c + wake, hin.rate, mined, backed=backed, end=end, view=hin.view,
                           paths=hin.paths, stop=hin.stop, seen=hin.seen, cview=hin.cview)
        order = send_set(f, CLAIM_VB) + list(range(top + 1, top + 1 + backed))
        conf = seq[-1][0] + 1 if seq and mined(*seq[-1]) else None
        return {"trace": dict(seq), "order": order, "conf": conf, "fees": f,
                "backed": next((t for t, j in seq if j > top), None), "last": None, "alerts": frozenset(hin.alerts)}
    if kind == "penalty":
        okf = lambda cx: (lambda t, j: t >= cx)
        srcs = lie_sources(cfg, lie, okf, 1, c)
        if srcs is None:
            return None
        hin = HolderInputs(srcs, old, WALL.get(lie, 0), held=c - 1, truth=c)
        trace, conf = {}, None
        for t in range(c, end):
            hin.view(t)
            if hin.stop(t):
                break
            if hin.cview(t)[0] is None:
                continue
            reached, _ = send_to_paths(0, lambda j: None, None, hin.paths, t)
            if reached is not None:
                trace[t] = reached
                conf = t + 1
                break
        if conf is not None and conf > c + PEN_SEND_BY:
            conf = None
        return {"trace": trace, "order": [0], "conf": conf, "fees": [0], "backed": None, "last": None,
                "alerts": frozenset(hin.alerts)}
    v, off = args
    fl, o = late_fees(v), c + off
    okf = lambda cx: (lambda t, j: t >= o + j * LATE_K and t >= cx)
    srcs = lie_sources(cfg, lie, okf, 1, c)
    if srcs is None:
        return None
    hin = HolderInputs(srcs, old, WALL.get(lie, 0), held=c - 1, truth=c)
    trace = {}
    for t in range(c, end):
        hi, tc = hin.view(t)
        co, cc = hin.cview(t)
        if co is None:
            continue
        j = late_sent(fl, o, co, t, hi, tc if cc is not None else -1, hin.paths,
                      opens=(co if cc is None else cc) + LATE_W, cc=co if cc is None else cc)
        if j is not None:
            trace[t] = j
    last = next((t for t, j in sorted(trace.items()) if j == len(fl) - 1), None)
    return {"trace": trace, "order": send_set(fl, LATE_VB), "conf": None, "fees": fl, "backed": None,
            "last": last, "alerts": frozenset(hin.alerts)}


def judge(scn, cfg, lie, old=(), c=C_REF):
    """Both invariants and the step bound, for one lying source against the honest run of the same scenario
    and source set. Returns None (the lie does not apply) or a dict: lost (invariant (i): the honest run gets
    the claim mined, or the last late rung out, before c + D (O) and this run does not), early (invariant (ii):
    a backed rung, which spends the member's balance, or the last late rung, earlier than the honest run, or
    where the honest run sends none), over (the most send-set steps this run's rung in real mempools is ever
    above the honest run's at the same tip, or above the honest run's final rung once that is mined), delay
    (blocks later), alerts."""
    h, x = search_run(scn, cfg, "none", (), c), search_run(scn, cfg, lie, old, c)
    if x is None:
        return None
    pos = {j: i for i, j in enumerate(h["order"])}
    ht = h["trace"]
    hlast = ht[max(ht)] if ht else None
    over = 0
    for t, j in x["trace"].items():
        ref = ht.get(t, hlast if ht and t > max(ht) else None)
        if ref is not None:
            over = max(over, pos[j] - pos[ref])
    if h["conf"] is not None or h["last"] is not None:
        hd, xd = (h["conf"], x["conf"]) if h["conf"] is not None else (h["last"], x["last"])
        lost, delay = xd is None, (xd - hd if xd is not None else None)
    else:
        lost, delay = False, 0
    early = any(x[k] is not None and (h[k] is None or x[k] < h[k]) for k in ("backed", "last"))
    return {"lost": lost, "early": early, "over": over, "delay": max(delay or 0, 0), "alerts": x["alerts"]}


def holds(r, cfg):
    """The two invariants (and the step bound) for one judged run. With a full source set (own node, or three
    servers): (i) never lost, (ii) never early, at most one schedule step over, and any delay alerted. With two
    servers and no own node (degraded; the standing sources_short alert): (ii) still never; the rest only with
    a member-visible alert."""
    alerted = bool(set(r["alerts"]) & set(MEMBER_ALERTS + OPERATOR_ALERTS))
    if r["early"]:
        return False
    if CONFIGS[cfg][0] or CONFIGS[cfg][1] >= FULL_SERVERS:
        return not r["lost"] and r["over"] <= 1 and (r["delay"] == 0 or alerted)
    return (not r["lost"] and r["over"] <= 1 and r["delay"] == 0) or bool(set(r["alerts"]) & set(MEMBER_ALERTS))


@functools.lru_cache(maxsize=None)
def search(old=()):
    """{(cfg, lie): [(scenario, judged)]} for every input's lies, every source set and scenario."""
    out = {}
    for _, lies in INPUTS:
        for lie in lies:
            for cfg in CONFIGS:
                rs = [(s[0], judge(s[0], cfg, lie, old)) for s in SCENARIOS]
                if all(r is None for _, r in rs):
                    continue
                out[(cfg, lie)] = rs
    return out


def cell(rs):
    """One table I cell: the worst over the scenarios."""
    rs = [r for _, r in rs if r is not None]
    parts = []
    if any(r["lost"] for r in rs):
        parts.append("lost without a live sign")
    if any(r["early"] for r in rs):
        parts.append("EARLY SPEND")
    over = max(r["over"] for r in rs)
    if over:
        parts.append(f"+{over} step{'s' if over > 1 else ''}")
    delay = max(r["delay"] for r in rs)
    if delay:
        parts.append(f"delay ≤ {delay}")
    al = sorted(set().union(*[r["alerts"] for r in rs]) - {"sources_short"})
    return (", ".join(parts) or "nothing") + (f" ({', '.join(al)})" if al else "")


def table_i():
    """Fix round 6: every input, one dishonest or stale source, every source set (model search())."""
    res = search()
    rows = ["| Input | One source | Own node + 2 servers | 3 servers | 2 servers, no own node (sources_short) | "
            "Both invariants |", "|---|---|---|---|---|---|"]
    for name, lies in INPUTS:
        for lie in lies:
            cells = [cell(res[(cfg, lie)]) if (cfg, lie) in res else "—" for cfg in CONFIGS]
            okall = all(holds(r, cfg) for cfg in CONFIGS if (cfg, lie) in res for _, r in res[(cfg, lie)] if r)
            rows.append(f"| {name} | {LIE_NAMES[lie]} | " + " | ".join(cells) + f" | {'hold' if okall else 'FAIL'} |")
    return rows


def checks():
    ok = True

    def c(cond, what):
        nonlocal ok
        print(("ok   " if cond else "FAIL ") + what)
        ok = ok and cond
    c(state_blob_size() == STATE_BLOB, "channel.md 11.2: state_blob_size is 9,216 bytes")
    c(penalty_state(MAX_PENDING)[0] == 44, "10.3a: the fullest state has 44 penalty rungs")
    c(2000 * (STATE_BLOB + BLOB_TAG) == 18_464_000, "11.2: 18.46 MB of state blobs per 1,000 payments")
    c(2000 * (STATE_BLOB + BLOB_TAG + BACKUP_BLOB + BLOB_TAG) == 20_544_000,
      "11.2: 20,544,000 bytes per 1,000 payments with backup blobs")
    for p, n in ((10_000, 17), (1_000_000, 29), (10_000_000, 34)):
        c(len(claim_fees(p)) == n, f"CLAIM-SAFETY 5.1: {n} rungs at p = {p:,}")
    c(claim_fees(10_000)[:6] == [17, 33, 49, 65, 85, 127], "CLAIM-SAFETY 5.1: low fees 17 ... 127")
    c(len(claim_fees(150_000)) == 24, "CLAIM-WAYOUT: at most 24 rungs below 150,000 sat")
    c(late_update(4, False)[0] == 60, "#374 LH-5: 60 late signatures at R = 12, fullest")
    c(LATE_BLOB_RAW == 18_354 and LATE_BLOB == 18_432 and late_update(1, False)[1] == LATE_BLOB,
      "#374 watchtower.md 2.7: every late blob padded to late_blob_size; 60 x 305 + 54 = 18,354 -> 18,432 [A]")
    c(abs(LATE_BLOB - 18_000) < 500, "#374 2.7: late_blob_size 'about 18 kB'")
    nonwit = 94                    # version 4, one input 41, one P2TR output 43, the count bytes 2, lock time 4
    c(4 + 1 + 41 + 1 + 43 + 4 == nonwit and math.ceil((4 * nonwit + LATE_RUNG_BYTES - nonwit) / 4) == LATE_VB,
      "a 300-byte late rung (94 non-witness bytes, 206 with marker, flag and witness) is 146 vB (LH-6, LH-7)")
    c(abs(late_update(4, True)[1] - 6_000) < 200, "#374 LHR-5: about 6 kB as templates (after 1.0)")
    c(late_fees(100_000) == [1_460, 2_920, 5_840, 11_680, 23_360, 46_720] + [50_000] * 5 + [99_670],
      "#374 vector LH-7: the late ladder on V = 100,000")
    c(late_fees(15_000) == [1_460, 2_920, 5_840] + [7_500] * 8 + [14_670],
      "#374 vector LH-7: the late ladder on V = 15,000")
    c(late_fees(500) == [170] * 12, "#374 vector LH-7 (8b6f18d3): on V = 500 every rung pays V - 330")
    c(all(v - f >= KEEP and late_fees(v) == sorted(late_fees(v)) for v in range(345, 2_000)
          for f in late_fees(v)), "#374 LH-7: from V = 345 to 1,999 every rung leaves 330 and no fee falls")
    c(LATE_UNREVOKED * (POINT_BYTES + 4 * HTLC_ENTRY) == 418, "#374 LH-5: the backup holds at most 418 bytes")
    c(abs(COVER_RUNGS_F20K * SIG_BYTES - 1_200) < 50, "COVER-1.0 0W.6: about 1.2 kB of rungs a release")
    c(CLAIM_VB + P2A_OUT_BYTES == 165, "CLAIM-WAYOUT: the hooked twin is 165 vB")
    c(rungs_for_range(1, 1024, 2.0) == 11, "ten doublings cover 1,024x (CLAIM-WAYOUT's prior art)")
    for p in (2_220, 50_000, 10_000_000):
        f = claim_fees(p)
        steps_ok = all(b - a >= math.ceil(INCR_RELAY * CLAIM_VB) for a, b in zip(f, f[1:]))
        c(steps_ok and f[-1] == p - KEEP, f"at 0.1 sat/vB every claim rung replaces the one below, p = {p:,}")
    # rev373a M-5 / rev373b M4: at the old 1 sat/vB policy the climb skips rungs 0 to 5 and 7
    for p in (2_220, 10_000, 50_000, 1_000_000, 10_000_000):
        c(climb_skips(claim_fees(p), CLAIM_VB) == [0, 1, 2, 3, 4, 5, 7],
          f"at 1 sat/vB relay and incremental fee a claim climb skips rungs 0 to 5 and 7, p = {p:,}")
    c(climb_skips([r * V0_BYTES for r in PEN_RATES], V0_BYTES) == [],
      "at 1 sat/vB every penalty rung relays and replaces the one below (2x steps or more)")
    # fix round 3 (rev373a M-11): the reference is 0.1 sat/vB, so no claim rung is left out; the
    # 1 sat/vB figures above are a relay observation, never a floor
    c(REF_POLICY == INCR_RELAY == 0.1, "the send set's reference policy is 0.1 sat/vB, not the old 1 sat/vB")
    for p in (2_220, 10_000, 1_000_000, 10_000_000):
        c(skipped(claim_fees(p), CLAIM_VB) == [], f"the claim send set at the 0.1 reference keeps every rung, p = {p:,}")
    c(send_set(late_fees(100_000), LATE_VB) == [0, 1, 2, 3, 4, 5, 6, 11],
      "the late send set at V = 100,000: rungs 0 to 6 (rung 6 the cut, the lowest of its equal fees), then 11")
    c(send_set(late_fees(15_000), LATE_VB) == [0, 1, 2, 3, 11], "the late send set at V = 15,000: 0 to 3, then 11")
    c(send_set(late_fees(2_220), LATE_VB) == [0, 11], "the late send set at V = 2,220: rung 0 (the cut), then 11")
    c(send_set(late_fees(500), LATE_VB) == [11], "V = 500: every rung pays 170; one rung is sent")
    # TR-1, the late schedule by height (rev373a M-7, M-8; rev373b R1-M1, R1-M2)
    L_, W_ = 300_000 - 1, LATE_W
    ok_spec = ok_mono = ok_last = ok_prop = True
    for v in (2_220, 15_000, 100_000):
        f = late_fees(v)
        kept = send_set(f, LATE_VB)
        for c_ in list(range(L_ - 150, L_ + 200, 7)) + [L_ + 10_000]:
            opens = c_ + W_
            prev = None
            for t in range(max(c_, L_ - 5), c_ + W_ + 20):
                j = late_rung(f, L_, c_, t, opens=opens)
                if j is None:
                    continue
                # for c <= L every rung is sent as it becomes valid (#374 2.7), the send set applied
                if c_ <= L_ and t < opens - 1:
                    valid = [x for x in kept if t >= L_ + x * LATE_K]
                    ok_spec &= j == max(valid)
                # the same or a strictly later rung as the tip rises: never a lower one
                ok_mono &= prev is None or (j >= prev and f[j] >= f[prev])
                prev = j
                # the last rung never before the final k blocks before the host's own path opens
                if j == len(f) - 1:
                    ok_last &= t + 1 >= opens - LATE_K and t >= L_ + (len(f) - 1) * LATE_K
                # D-presign-31: the proposed relative locks make the same rung the highest valid one
                pv = [x for x in kept if late_valid_proposed(x, L_, c_, t)]
                ok_prop &= bool(pv) and max(pv) == j or (c_ <= L_ and t >= opens - 1)
    c(ok_spec, "TR-1 for c <= L at W = D_late: each rung as it becomes valid, as #374 2.7 says")
    c(ok_mono, "TR-1: a higher tip gives the same rung or a strictly later one, never a lower one")
    c(ok_last, "TR-1: the last rung only in the final 12 blocks before the host's path opens, and after its lock")
    c(ok_prop, "D-presign-31: nSequence 1 + j * k on rung j makes TR-1's rung the highest valid one (c > L)")
    # spikes: the rung is a function of height only, so a spike moves nothing (rev373b R1-M1's cases)
    f = late_fees(2_220)
    c(late_rung(f, L_, L_ + 5, L_ + 5, opens=L_ + 5 + W_) == 0 and f[0] == 1_110,
      "V = 2,220, B-28, market 8 sat/vB: the cut rung (1,110) is sent at c, not the last (1,890)")
    f = late_fees(15_000)
    c(all(late_rung(f, L_, L_ + 5, t, opens=L_ + 5 + W_) != 11 for t in range(L_ + 5, L_ + 5 + W_ - 12)),
      "V = 15,000, B-28, market 60 sat/vB: the last rung is not sent before c + W - 12")
    f = late_fees(100_000)
    c(late_rung(f, L_, L_ + 5, L_ + 5 + 72, opens=L_ + 5 + W_) == 6,
      "V = 100,000, B-28: the cut (50,000) is reached at c + 72, the last rung at c + 132")
    # header: W > D_late moves the last rung later, never earlier
    c(late_rung(f, L_, L_ + 5, L_ + 5 + 140, opens=L_ + 5 + 288) == 6,
      "with the late-blob header (W = 288) the last rung waits for the final 12 blocks before c + 288")
    # two towers: same tip, same rung (one txid); one block apart, the later or the same
    c(all(late_rung(f, L_, L_ + 5, t) <= late_rung(f, L_, L_ + 5, t + 1) for t in range(L_ + 5, L_ + 200)),
      "two towers one block apart: the one ahead sends the same rung or a strictly later one")
    # TR-2, the claim schedule (fix round 3; rev373a M-10, rev373b R2-L1): G-1's start, one rung per
    # unmined confirmed block, capped by maturity at the confirmed tip; G-2 as written
    for p in (10_000, 1_000_000):
        f = claim_fees(p)
        js = [claim_cap(f, 0, t) for t in range(0, 2 * len(f) + 4)]
        mono = all(a is None or (b is not None and b >= a) for a, b in zip(js, js[1:]))
        c(mono and js[-1] == len(f) - 1 and claim_cap(f, 0, 0) == 0 and claim_cap(f, 0, 2 * (len(f) - 1)) == len(f) - 1
          and claim_cap(f, 0, 2 * (len(f) - 1) - 1) == len(f) - 2,
          f"TR-2's cap: rung 0 from tip c, the top from c + {2 * (len(f) - 1)}, monotone, p = {p:,}")
    never = lambda t, j: False
    ok_cap = ok_first = ok_step = True
    for p in (2_220, 10_000, 1_000_000, 10_000_000):
        f = claim_fees(p)
        top = len(f) - 1
        for wake in (0, 5, 12, 2 * top + 3, 2 * top + 40, 140):
            for rate in (0.5, 2, 8, 60, 500, 100_000):
                seq = claim_holder(f, 0, wake, lambda t: rate, never, backed=BACKED_MAX, end=144)
                ok_first &= bool(seq) and seq[0][1] <= top          # never a backed rung first
                prev = None
                for t, j in seq:
                    if j <= top:
                        ok_cap &= j <= claim_cap(f, 0, t)           # never above the height schedule
                    if prev is not None:                            # at most one rung of the
                        ok_step &= j >= prev                        # schedule a block, never down
                    prev = j
                first_top = next((t for t, j in seq if j == top), None)
                first_backed = next((t for t, j in seq if j > top), None)
                ok_first &= first_backed is None or (first_top is not None and first_backed >= first_top + 2)
    c(ok_cap, "TR-2: no holder's coinless rung is ever above the highest matured rung at the confirmed tip")
    c(ok_first, "G-2 as written: no backed rung first; a backed rung only 2 blocks after this holder's coinless top")
    c(ok_step, "TR-2: a holder's rung never falls, and moves only when the confirmed tip moves")
    f = claim_fees(1_000_000)
    top = len(f) - 1
    seq = claim_holder(f, 0, 2 * top + 3, lambda t: 2, lambda t, j: j <= top and f[j] >= 2 * CLAIM_VB,
                       backed=BACKED_MAX)
    c(seq == [(2 * top + 3, 8)] and f[8] == 429,
      "rev373a M-10: p = 1,000,000, 2 sat/vB, the watcher wakes 3 blocks after the top matured: "
      "it sends rung 8 (429 sat), not the top (999,670) or a backed rung")
    seq = claim_holder(f, 0, 0, lambda t: 500, lambda t, j: False, end=2 * top + 4)
    c(all(j == claim_cap(f, 0, t) for t, j in seq),
      "TR-2 in a spike above every rung: online from c, a holder is on the highest matured rung at every tip")
    # two holders with different readings: each moves only with the tip; the mempool's rung is the
    # higher of the two and never above the cap
    a = dict(claim_holder(f, 0, 0, lambda t: 2, never, end=80))
    b = dict(claim_holder(f, 0, 0, lambda t: 60, never, end=80))
    c(all(max(a[t], b[t]) <= claim_cap(f, 0, t) for t in a),
      "two claim holders with different readings: the higher of their rungs is never above the cap")
    # TR-6, two ladders on one host-offered output (rev373a M-12, rev373b R2-M1): independent
    # schedules on one outpoint; nobody yields to, or waits on, a rung it does not hold
    lh = 300_000
    m, hi, log = one_output(15_000, lh + 5, lh, 60, x="claim", y="late", y_dies=lh + 5 + 40)
    c(m is not None and m < lh + 5 + 40,
      "M-12: V = p = 15,000 at 60 sat/vB, the late holder dies at c + 40: the claim confirms before O")
    c(all(pool is None or pool <= max(v for v in (sx, sy, 0) if v is not None) for _, pool, sx, sy in log),
      "TR-6: the mempool never holds more than the higher of the two scheduled rungs")
    m, hi, log = one_output(2_220, lh + 5, lh, 8, x="claim", y="late", y_dies=lh + 6)
    c(m is not None and m < lh + 5 + LATE_W,
      "R2-M1: V = p = 2,220 at 8 sat/vB, a late rung 0 (1,110) left stale: the claim replaces it and confirms before O")
    m2, hi2, _ = one_output(2_220, lh + 5, lh, 8, x="both", y="both")
    c(m2 == m and hi2 == hi, "a holder of both ladders gets the result two holders of one each would get")
    m, hi, log = one_output(15_000, lh + 5, lh, 60, y="late")
    c(m == lh + 5 + 133 and hi == 14_670,
      "with no claim ladder, the late ladder alone confirms only its last rung, at c + 133 (table F)")
    # TR-7, the confirmed tip (rev373b R2-M2, rev373a L-10): one server's forged headers move nothing
    real = [f"r{h}" for h in range(lh + 6)]                       # the real chain to tip c = lh + 5
    forged = real[:lh + 3] + [f"x{h}" for h in range(lh + 3, lh + 5 + 133)]
    tc, ts = confirmed_tip(None, [real, real, forged])
    fl = late_fees(15_000)
    c(tc == lh + 5 and ts == lh + 5 + 132 and late_rung(fl, lh, lh + 5, tc, opens=lh + 5 + LATE_W) == 0,
      "R2-M2: one server shows 132 forged headers at c >= L: the confirmed tip stays c; rung 0, not the last")
    tc, _ = confirmed_tip(None, [real, forged])
    c(tc == lh + 2, "two servers that disagree, no own node: the tower holds at the last height they agree on")
    tc, _ = confirmed_tip(real[:lh + 4], [real, forged])
    c(tc == lh + 3, "a lagging own node and one honest server agree to the node's tip; the forged server counts to its fork")
    tc, _ = confirmed_tip(real[:lh + 2], [real, real])
    c(tc == lh + 5, "two agreeing servers catch up a lagging own node")
    tc, ts = confirmed_tip(None, [real, forged, forged])
    c(tc == lh + 5 + 132, "the stated residual: two colluding servers and no own node can move the tip")
    fc = claim_fees(10_000)
    topc = len(fc) - 1
    seq = claim_holder(fc, 0, 2 * topc, lambda t: 10_000, never, backed=BACKED_MAX, end=2 * topc + 2)
    c(all(j <= topc for _, j in seq),
      "a backed rung needs 2 confirmed blocks after the coinless top: a forged seen tip counts none")
    # Fix round 4 (rev373a M-13, rev373b R3-M1): the height rule is asymmetric. Ordinary steps (claim
    # rungs, ordinary late rungs, G-6's wake) follow the HIGH tip: the highest checked height any one
    # source reports, or the clock fallback; only the last late rung and backed or coin rungs need the
    # CONFIRMED tip (own node or two agreeing servers). The chain refuses an immature rung, and the
    # holder steps down to the highest matured one.
    C0 = 1_000
    realc = [f"r{h}" for h in range(C0 + 200)]
    def chains(t, stale_at=None, forged_ahead=0, own=False):
        honest = realc[:t + 1]
        other = realc[:stale_at + 1] if stale_at is not None else honest
        if forged_ahead:
            other = honest + [f"x{h}" for h in range(t + 1, t + 1 + forged_ahead)]
        return (honest if own else None), [honest, other]
    def views(stale_at=None, forged_ahead=0):
        def v(t):
            own, srv = chains(t, stale_at, forged_ahead)
            return high_tip(own, srv), confirmed_tip(own, srv)[0]
        return v
    f15 = claim_fees(15_000)
    at20 = lambda t, j: j < len(f15) and f15[j] >= 20 * CLAIM_VB
    for stale in (C0 + 2, C0 + 4):
        old = claim_holder(f15, C0, C0, lambda t: 20, at20, end=C0 + LATE_W,
                           view=lambda t, s=stale: (confirmed_tip(*chains(t, s))[0],) * 2)
        new = claim_holder(f15, C0, C0, lambda t: 20, at20, end=C0 + LATE_W, view=views(stale))
        honest = claim_holder(f15, C0, C0, lambda t: 20, at20, end=C0 + LATE_W)
        c(not at20(*old[-1]) and at20(*new[-1]) and new == honest,
          f"M-13 / PS-H25: p = 15,000 at 20 sat/vB, two servers, one stale at c + {stale - C0}: round 3's "
          f"confirmed tip freezes the climb past c + D; the high tip confirms it at c + {new[-1][0] + 1 - C0}, "
          "as with two honest servers")
    f22 = claim_fees(2_220)
    top22 = len(f22) - 1
    seq = claim_holder(f22, C0, C0, lambda t: 20, lambda t, j: False, backed=BACKED_MAX, end=C0 + LATE_W,
                       view=views(C0 + 4))
    c(all(j <= top22 for _, j in seq) and seq[-1][1] == top22,
      "PS-H25: p = 2,220 at 20 sat/vB above its coinless top, one server stale: no backed rung without a "
      "confirmed tip; the holder stays on the coinless top (the highest ordinary rung) and alerts")
    seq = claim_holder(f22, C0, C0, lambda t: 20, lambda t, j: False, backed=BACKED_MAX, end=C0 + LATE_W)
    c(any(j > top22 for _, j in seq), "the same with two honest servers: backed rungs follow G-2")
    c(all(C0 + 1 + 2 * j <= t + 1 for t, j in seq),
      "every backed rung sent is matured on the real chain (an immature one is refused and the holder steps down)")
    # PS-H26: one of two servers lies high (132 headers ahead of the real tip)
    lie = views(forged_ahead=132)
    ok_cap = True
    for p in (2_220, 15_000, 1_000_000):
        f = claim_fees(p)
        for rate in (0.5, 2, 60):
            seq = claim_holder(f, C0, C0, lambda t: rate, lambda t, j: False, backed=BACKED_MAX,
                               end=C0 + LATE_W, view=lie)
            ok_cap &= all(j <= len(f) - 1 and j <= claim_cap(f, C0, t) or j > len(f) - 1 for t, j in seq)
            ok_cap &= all(C0 + 1 + 2 * j <= t + 1 for t, j in seq)
    c(ok_cap, "PS-H26: a server lying 132 blocks high never gets a rung above the real matured rung into a mempool")
    m30 = lambda t, j: j < len(f15) and f15[j] >= 30 * CLAIM_VB
    hon = claim_holder(f15, C0, C0 + 40, lambda t: 2, m30, end=C0 + LATE_W)
    jview = lambda t: (t + 132 if t > C0 + 40 else t, t)
    was = claim_holder(f15, C0, C0 + 40, lambda t: 2, m30, end=C0 + LATE_W, view=jview, per_block=True)
    jump = claim_holder(f15, C0, C0 + 40, lambda t: 2, m30, end=C0 + LATE_W, view=jview)
    kept15 = send_set(f15, CLAIM_VB)
    hd = dict(hon)
    c(f15[was[-1][1]] == 15_000 - KEEP and was[-1][0] < hon[-1][0]
      and all(kept15.index(j) <= kept15.index(hd.get(t, hon[-1][1])) + 1 for t, j in jump),
      f"PS-H26, the liar's gain: a holder with a low reading (2 sat/vB) in a 30 sat/vB market climbs to rung "
      f"{hon[-1][1]} ({f15[hon[-1][1]]:,} sat); a high tip jumping 132 blocks took round 5's climb (one rung per "
      f"block of the jump) to the coinless top ({f15[was[-1][1]]:,} sat); fix round 6 climbs one rung per new tip "
      "seen, so the jump is a wake and costs at most one step at any tip")
    fl15 = late_fees(15_000)
    lts = [late_rung(fl15, C0, C0, lie(t)[0], opens=C0 + LATE_W, tc=lie(t)[1]) for t in range(C0, C0 + 132)]
    c(all(j is not None and j < len(fl15) - 1 for j in lts) and max(lts) == max(send_set(fl15, LATE_VB)[:-1]),
      "PS-H26: the liar moves a late ladder at most to its cut rung (half V), never to V - 330 before the "
      "confirmed tip reaches c + 132")
    c(late_rung(fl15, C0, C0, C0 + 140, opens=C0 + LATE_W, tc=C0 + 50) == max(send_set(fl15, LATE_VB)[:-1]),
      "the last late rung unconfirmed (one server stale): the holder sends the highest ordinary rung")

    # Fix round 5 (rev373a M-14, M-15, L-13, L-14; rev373b R4-M1, R4-M2): backed rungs on the confirmed
    # tip alone; every rung to every path; "placed" only by the own node or two servers; the clock only
    # after a gap block variance does not explain, and slow. One table of every cell (table H).
    cells = liar_cells()
    base = cells[("own", "none")]
    for cfg in ("own", "three", "two"):
        for liar in LIARS:
            r = cells[(cfg, liar)]
            if liar.startswith("high"):          # hasten direction: never later, never above the caps
                c(r["claim"][0] <= base["claim"][0] and r["claim"][1] <= 15_000 - KEEP
                  and r["low"][0] <= base["low"][0] and base["low"][1] <= r["low"][1] <= 15_000 - KEEP
                  and r["backed"] == base["backed"] and r["last"] == base["last"]
                  and r["cut"] >= base["cut"] - int(liar[4:]) and r["cut_le"] == base["cut_le"],
                  f"{cfg}, one server lying {liar[4:]} blocks high: claim no later and at most p - 330; the "
                  "first backed rung and the last late rung exactly as with honest servers (neither triggered "
                  "nor postponed, M-14); the cut at most that many blocks early, and only where nLockTime has passed")
            elif cfg == "two" and liar in ("stale", "refuse"):
                c(r["claim"] == base["claim"] and r["low"] == base["low"] and r["cut"] == base["cut"]
                  and r["cut_le"] == base["cut_le"] and r["backed"] is None
                  and (r["last"] is None) == (liar == "stale"),
                  f"two servers, no own node, one {liar}: ordinary steps as with honest servers; backed rungs "
                  f"stall on the coinless top{' and the last late rung on the cut' if liar == 'stale' else ''} "
                  "(the named residual, tip_stalled), never early")
            else:
                c(r["claim"] == base["claim"] and r["low"] == base["low"] and r["backed"] == base["backed"]
                  and r["cut"] == base["cut"] and r["cut_le"] == base["cut_le"] and r["last"] == base["last"],
                  f"{cfg}, one server {liar}: every step exactly as with honest servers")
    c(base["claim"][0] == C0 + 27 and base["backed"] == C0 + 26
      and base["last"] == C0 + 132,
      "the honest baselines: claim at c + 27, first backed rung (p = 2,220) at c + 26, last late rung at c + 132")
    # M-15 (b) / R4-M2: a calm market (8 sat/vB, below p = 2,220's coinless top of 12.4) with a liar that
    # shows high headers and answers "accepted" for every rung: no backed rung ever reaches a mempool
    f22b = claim_fees(2_220)
    calm = lambda t, j: j <= len(f22b) - 1 and f22b[j] >= 8 * CLAIM_VB
    okb = True
    for kinds, own in ((["honest", "high"], False), (["honest", "accept"], False), (["honest", "high"], True)):
        v, ps = world(lambda t, j: C0 + 1 + 2 * j <= t + 1, kinds, own=own, lie=6)
        seq = claim_holder(f22b, C0, C0, lambda t: 2, calm, backed=BACKED_MAX, end=C0 + LATE_W, view=v, paths=ps)
        okb &= all(j <= len(f22b) - 1 for _, j in seq) and calm(*seq[-1])
    c(okb, "M-15 (b) / R4-M2 / PS-H29: a liar answering 'accepted' for every rung (with or without high headers) "
      "burns no backing in a calm market: the coinless claim confirms and no backed rung is sent")
    # G-2's pace (fix round 5): a late waker in a spike sends the coinless top first; the first backed rung
    # exactly 2 confirmed blocks after the top is placed, then one rung per confirmed block, even when
    # every backed rung has matured
    late = claim_holder(f22b, C0, C0 + 60, lambda t: 500, lambda t, j: False, backed=BACKED_MAX, end=C0 + 70)
    top22b = len(f22b) - 1
    c(late[0] == (C0 + 60, top22b) and [j for _, j in late[:6]] == [top22b] * 2 + [top22b + 1 + i for i in range(4)],
      "G-2: a late waker sends the coinless top at c + 60, the first backed rung at c + 62 (2 confirmed blocks), "
      "then one per confirmed block")
    # M-14 / PS-H26 with a liar high next to the own node: G-2's trigger and its cap read the confirmed tip
    # only. Every rung asked of any path is recorded: no backed rung above the highest one matured at the
    # confirmed tip is ever sent, and a late waker's first backed rung still waits 2 confirmed blocks
    def spied(paths, rec):
        return [Path(p.kind, p.honest, lambda t, j, a=p.answer: (rec.append((t, j)), a(t, j))[1], p.up)
                for p in paths]
    mat22b = lambda t: max(j for j in range(top22b + 1 + BACKED_MAX) if C0 + 1 + 2 * j <= t + 1)
    ok_m14 = True
    for wake in (C0, C0 + 60):
        v, ps = world(lambda t, j: C0 + 1 + 2 * j <= t + 1, ["honest", "high"], own=True, lie=6)
        rec = []
        seq = claim_holder(f22b, C0, wake, lambda t: 500, lambda t, j: False, backed=BACKED_MAX,
                           end=wake + 40, view=v, paths=spied(ps, rec))
        ref = claim_holder(f22b, C0, wake, lambda t: 500, lambda t, j: False, backed=BACKED_MAX, end=wake + 40)
        ok_m14 &= all(j <= max(mat22b(t), top22b) for t, j in rec) and seq == ref
    c(ok_m14, "M-14 / PS-H26: with the own node and a server 6 blocks high, no backed rung above the one matured "
      "at the confirmed tip is ever sent, and every backed rung goes out exactly as with honest sources "
      "(early holder; late waker at c + 60: first backed rung at c + 62)")
    # the same late waker seen twice inside block c + 60 (minutes apart) with a server 6 high: G-2's trigger
    # reads the confirmed tip, so the placed top stays scheduled; no rung below it, no backed rung
    obs = [(C0 + 60, C0 + 66, C0 + 60)] * 2 + [(C0 + 61, C0 + 67, C0 + 61), (C0 + 62, C0 + 68, C0 + 62)]
    seqo = claim_holder(f22b, C0, C0 + 60, lambda t: 500, lambda t, j: False, backed=BACKED_MAX, obs=obs)
    c([j for _, j in seqo] == [top22b] * 3 + [top22b + 1],
      "M-14: a late waker seen twice in one block with a server 6 high keeps the placed top, and its first "
      "backed rung waits 2 confirmed blocks (c + 62)")
    # PS-H28: a non-final refusal steps down only to the rung matured at the confirmed tip, never below
    shy = Path("server", False, lambda t, j: j == 0)
    reached, acc = send_to_paths(5, lambda j: j - 1 if j > 0 else None, 3, [shy], 0)
    reached2, acc2 = send_to_paths(5, lambda j: j - 1 if j > 0 else None, 3,
                                   [shy, Path("own", True, lambda t, j: j <= 4)], 0)
    c(reached is None and acc == [] and reached2 == 4 and acc2 == [("own", 4)],
      "PS-H28: a server refusing every rung above the lowest gets nothing below the rung matured at the "
      "confirmed tip; the other paths get theirs")
    # the anchor's c + 2 * top term: two servers that disagree from c + 3 hold the confirmed tip at c + 2
    # while both accept the matured top; when the own node arrives a block later the confirmed tip jumps, and the first
    # backed rung still waits 2 blocks after the top's maturity
    held = lambda t: (t, C0 + 2 if t <= C0 + 2 * top22b else t)
    two = [Path("server", True, lambda t, j: C0 + 1 + 2 * j <= t + 1)] * 2
    seqh = claim_holder(f22b, C0, C0, lambda t: 500, lambda t, j: False, backed=BACKED_MAX, end=C0 + 60,
                        view=held, paths=two)
    first_top = next(t for t, j in seqh if j == top22b)
    first_bk = next(t for t, j in seqh if j > top22b)
    c(first_top == C0 + 2 * top22b and first_bk == first_top + 2,
      "G-2's anchor: a confirmed tip held at c + 2 when the top is placed never lets a backed rung out sooner than "
      "2 blocks after the top matured")
    # R4-M1 / PS-H30: a natural gap with every source live; the clock only after 100 minutes, then slow
    c(math.exp(-CLOCK_AFTER_MIN / BLOCK_MIN) <= CLOCK_TAIL and math.exp(-(CLOCK_AFTER_MIN - 10) / BLOCK_MIN) > CLOCK_TAIL,
      "the clock's start (100 minutes) is past the 1-in-10,000 tail of 10-minute block intervals, 90 is not")
    c(clock_tip(500, 99) == 500 and clock_tip(500, 100) == 501 and clock_tip(500, 139) == 502
      and clock_tip(500, 140) == 503, "the clock: nothing before 100 minutes, then one block per 20 minutes")
    c(all(clock_tip(0, 10 * k) <= k for k in range(0, 2000)),
      "the clock is slow: at 10-minute blocks it never runs ahead of the real chain")
    gaps = gap_table()
    for (p, rate, wake, start), row in gaps.items():
        f = claim_fees(p)
        kept = send_set(f, CLAIM_VB)
        okg = all(j == start for g, j in row if g < CLOCK_AFTER_MIN)
        okg &= all(j <= kept[min(kept.index(start) + gap_rungs(g), len(kept) - 1)] for g, j in row)
        c(okg, f"R4-M1 / PS-H30: p = {p:,} at {rate} sat/vB, a holder waking at c + {wake - C0} on rung {start}: "
          "a block gap under 100 minutes moves nothing; a longer one at most one rung per clock block")
    c(gaps[(1_000_000, 2, C0 + 59, 8)][-1][1] < len(claim_fees(1_000_000)) - 1,
      "R4-M1's 2-hour gap no longer takes p = 1,000,000 to its top (999,670 sat)")
    # PS-H27: both servers down from c + 5 to c + 40 (blocks every 10 minutes); back with headers at c + 40
    dn, back_at = C0 + 5, C0 + 40
    ok_ = lambda t, j: C0 + 1 + 2 * j <= t + 1
    v, ps = world(ok_, ["honest", "honest"], down=(dn, back_at))
    out27 = claim_holder(f15, C0, C0, lambda t: 20, lambda t, j: t >= back_at and at20(t, j),
                         end=C0 + LATE_W, view=v, paths=ps)
    c(out27[-1][0] == back_at and at20(*out27[-1]),
      "PS-H27: every source down c + 5 to c + 40: the first header back lifts the high tip, and the claim "
      "(p = 15,000 at 20 sat/vB) confirms at c + 41")
    c(all(v(t)[0] <= t for t in range(C0, C0 + LATE_W)),
      "PS-H27: during the outage the slow clock never runs ahead of 10-minute blocks")
    v5, ps5 = world(ok_, ["honest", "honest"], down=(dn, back_at))
    c(all(j <= len(f22) - 1 or t >= back_at for t, j in claim_holder(
        f22, C0, C0, lambda t: 500, lambda t, j: False, backed=BACKED_MAX, end=C0 + LATE_W, view=v5, paths=ps5)),
      "PS-H27: the clock never sends a backed rung (they need the confirmed tip and a placed top)")
    c(all(late_rung(fl15, C0, C0, v(t)[0], opens=C0 + LATE_W, tc=v(t)[1]) != len(fl15) - 1
          for t in range(C0, back_at)),
      "PS-H27: the clock never sends the last late rung")
    tcs, _ = confirmed_tip(None, [realc[:C0 + 10]], held=C0 + 4)
    c(tcs == C0 + 4, "one source answering: the confirmed tip holds at the last confirmed height (rev373b R3-M1)")
    # rev373a L-12: "pays more" across the two ladders is fee AND feerate
    ok_fr = True
    for v in (2_220, 15_000, 100_000, 1_000_000):
        for a in claim_fees(v):
            for b in late_fees(v):
                for new, old in (((a, CLAIM_VB), (b, LATE_VB)), ((b, LATE_VB), (a, CLAIM_VB))):
                    if replaces(new, old):
                        ok_fr &= new[0] / new[1] > old[0] / old[1] and new[0] >= old[0] + math.ceil(0.1 * new[1])
    c(ok_fr, "L-12: across claim and late rungs at 2,220 to 1,000,000, a replacement has the higher fee and feerate")
    c(not replaces((187_645, CLAIM_VB), (186_880, LATE_VB)),
      "L-12: claim rung 23 (187,645 sat, 152 vB) does not replace late rung 7 (186,880 sat, 146 vB)")
    # rev373a L-11: the fallback O needs W = D = D_late; at D_late = 72 (R = 6) with W = 144 it is
    # the terms' c + W, and the last rung still waits for the final k blocks before c + W
    f6 = late_fees(100_000)[:5] + [late_fees(100_000)[-1]]
    c(all(late_rung(f6, 0, 0, t, opens=LATE_W) != 5 for t in range(0, LATE_W - LATE_K - 1))
      and late_rung(f6, 0, 0, LATE_W - LATE_K - 1, opens=LATE_W) == 5,
      "D_late = 72 (R = 6) at W = 144: with O = c + W from the terms the last rung waits for tip c + 131")
    c(late_rung(f6, 0, 0, 72) == 5,
      "D_late = 72 without O: the fallback b0 + R * k would send the last rung at c + 72 (so it needs W = D_late)")
    c(claim_blob_size() >= len(claim_fees(CLAIM_P_MAX)) * CLAIM_BYTES + BACKED_MAX * BACKED_BYTES
      and claim_blob_size() > STATE_BLOB,
      "PSM-10: the fullest claim blob does not fit CLAIM-SAFETY 6.4's state_blob_size; (a) pads to 13,312")
    c(claim_blob_size() == 13_312, "PSM-10 (a): claim_blob_size 13,312 bytes")
    pkg = (math.ceil(0.1 * TREE_PARENT_VB) + P2A_VALUE) / (TREE_PARENT_VB + ANCHOR_CHILD_VB)
    c(pkg < OLD_POLICY, "a 334-vB parent at R = 0.1 with its anchor-only child is below a 1 sat/vB floor")
    # Fix round 6 (rev373a M-16, L-15, L-16, N-12; rev373b R5-M1, R5-L1): every external input, one dishonest or
    # stale source each, both invariants checked mechanically over every source set and scenario (table I).
    lst = lambda ch: [f"r{h}" if h <= ch.fork else f"{ch.tag}{h}" for h in range(ch.tip + 1)]
    samples = [Chain(30), Chain(25), Chain(36, 27, "x"), Chain(31, 22, "y"), Chain(28, 27, "x")]
    okc = all(confirmed_tip_c(None, [a, b, d], 3)
              == confirmed_tip(None, [lst(a), lst(b), lst(d)], 3)[0]
              and confirmed_tip_c(a, [b, d], 3) == confirmed_tip(lst(a), [lst(b), lst(d)], 3)[0]
              for a in samples for b in samples for d in samples)
    c(okc, "the compact chains give the same confirmed tip as the header lists (every triple, with and without "
      "an own node)")
    c(confirmed_tip_c(Chain(36, 30, "x"), [Chain(30), Chain(31)]) == 30
      and confirmed_tip_c(Chain(31, 22, "y"), [Chain(30), Chain(30)]) == 30
      and confirmed_tip_c(Chain(30), [Chain(33), Chain(34)]) == 33
      and confirmed_tip_c(Chain(30), [], 12) == 12,
      "fix round 7 (M-18, R6-L1): the own node is one counted source: its 6 extra headers or its own branch count "
      "only where a server agrees; two servers that extend it catch it up; alone it confirms nothing (the held tip)")
    c(confirmed_tip_c(Chain(36, 30, "x"), [Chain(30), Chain(31)], own_wins=True) == 36
      and confirmed_tip_c(Chain(31, 22, "y"), [Chain(30), Chain(30)], own_wins=True) == 31,
      "round 6's rule (the own node's tip alone, its chain winning) lets one own node 6 high, or on its own "
      "branch, set the confirmed tip")
    res = search()
    every = [lie for _, lies in INPUTS for lie in lies]
    c(len(every) == len(set(every)) == len(LIE_NAMES) and all(any(k[1] == lie for k in res) for lie in every),
      f"table I: {len(INPUTS)} inputs, {len(every)} ways one source lies or goes stale, each run")
    c(all(r is not None for (cfg, lie), rs in res.items() for _, r in rs if not lie.startswith("own_")),
      "every lie runs in every scenario of every source set (own-node faults only where there is an own node)")
    for name, lies in INPUTS:
        for cfg in CONFIGS:
            rows = [(lie, s, r) for lie in lies if (cfg, lie) in res for s, r in res[(cfg, lie)] if r]
            bad = [f"{lie} / {s}" for lie, s, r in rows if not holds(r, cfg)]
            what = ("no single source loses the payment or spends the member's balance or an expensive rung early; at "
                    "most one schedule step over; any delay alerted" if cfg != "two" else
                    "(ii) only: no single source spends the member's balance or an expensive rung early; losses and "
                    "overpayments only under the standing sources_short alert (the residuals: the L-17 check)")
            c(not bad, f"invariants, {name}, {CONFIG_NAMES[cfg]}: {what}" + (f" — FAILS: {bad}" if bad else ""))
    full_ok = all(not r["lost"] and not r["early"] and r["over"] <= 1
                  for (cfg, lie), rs in res.items() if cfg != "two" for _, r in rs if r)
    c(full_ok, "with the own node or three servers no single source, of any input, loses anything or overpays "
      "more than one schedule step")
    c(all(r["over"] == 0 for (cfg, lie), rs in res.items() if cfg != "two" for _, r in rs if r),
      "with the own node or three servers no single source makes any rung reach a mempool earlier than honest")
    # Each round-5 rule reopened, alone, fails an invariant in the case that found it.
    r5m1 = [(scn, search_run(scn, "own", "fee_high", ("fee_max",)), search_run(scn, "own", "fee_high"))
            for scn in ("calm late waker", "calm late waker, p = 1,000,000")]
    c([(x["fees"][x["trace"][min(x["trace"])]], y["fees"][y["trace"][min(y["trace"])]]) for _, x, y in r5m1]
      == [(14_670, 191), (187_645, 429)],
      "R5-M1 / PS-H31: one server reading 1,000 sat/vB next to an own node: round 5's highest reading sends the late "
      "waker 14,670 sat (p = 15,000, c + 37) and 187,645 (p = 1,000,000, c + 59); round 6 sends 191 and 429, as honest")
    c(all(judge(s, cfg, "fee_high", ("fee_max",))["over"] > 1 for s in ("calm late waker",) for cfg in CONFIGS),
      "R5-M1: with round 5's highest reading one high server overpays by more than a step in every source set")
    rd = search_run("calm late waker", "two", "fee_high")
    c(rd["fees"][rd["trace"][min(rd["trace"])]] == 191,
      "PS-H31: two servers and no own node, one reading 1,000 sat/vB: the lower reading counts, rung 6 (191 sat)")
    m16 = search_run("backed", "own", "high6_refuse", ("drop_own", "high_tip"))
    c(m16["backed"] is None and m16["conf"] is None and search_run("backed", "own", "high6_refuse")["backed"] == C0 + 26,
      "M-16 / PS-H32: own node + 2 servers, one 6 high refusing every rung as non-final, p = 2,220 at 20 sat/vB: "
      "round 5's node_lag dropped the own node and p was lost; with the own node never dropped the first backed "
      "rung goes at c + 26")
    c(judge("spike", "own", "seen_top", ("tr5_skip",))["lost"] and not judge("spike", "own", "seen_top")["lost"],
      "R5-L1 / PS-H33: one server reporting a higher rung present: round 5's TR-5 wording (skip while it is there) "
      "loses the claim; round 6 sends to every path whatever is reported present")
    c(judge("backed", "own", "wall_behind", ("wall_ref",))["lost"] and not judge("backed", "own", "wall_behind")["lost"],
      "PS-H34: the tower's wall clock 24 hours behind, own node + 2 servers: a future check against the wall clock "
      "alone stalls every header and p is lost; against max(wall clock, the confirmed tip's header time) the "
      "servers carry the confirmed tip and clock_skew alerts")
    # Paid live children (rev373a L-16): one liar never raises a child's rate, and one refusal rebuilds nothing.
    okch = True
    for honest_r in (1, 5, 40):
        for own, cur in ((None, False), (honest_r, True), (1_000, False)):
            for n in (2, 3):
                base_rate = child_rate(own, cur, [honest_r] * n, 100)
                for lie in (0.1, 1_000, None):
                    okch &= child_rate(own, cur, [lie] + [honest_r] * (n - 1), 100) <= max(base_rate, honest_r)
    okch &= not child_rebuild([("server", "fee")]) and child_rebuild([("server", "fee"), ("server", "fee")])
    okch &= child_rebuild([("own", "fee")]) and not child_rebuild([("server", "fee"), ("server", "conflict")])
    c(fee_reading(None, False, [1_000, None]) == 0.0 and fee_reading(None, False, [1_000, 3]) == 3
      and fee_reading(5, False, [1_000, 3]) == 3 and fee_reading(5, True, [1_000, 3]) == 3
      and fee_reading(1_000, True, [3, 4]) == 3 and fee_reading(1_000, True, [None, None]) == 0.0
      and fee_reading(2, True, [None, 9]) == 2,
      "R5-M1, R6-M2: one source's reading (the own node's included) counts for nothing alone; two or more give the "
      "lowest current one; the own node's only while current")
    shy2 = Path("server", True, lambda t, j: j <= 4 or "conflict")
    c(send_to_paths(5, lambda j: j - 1 if j > 0 else None, 0, [shy2], 0) == (None, []),
      "4.4: a refusal for any reason but non-final moves nothing on that path (no lower rung is sent)")
    c(okch, "L-16 / PS-H35: a paid live child's rate never rises on one source's reading, and one server's refusal "
      "rebuilds nothing (the own node's or two servers' does)")
    # Fix round 7 (rev373a M-17, M-18; rev373b R6-M1, R6-M2, R6-L1): the commitment's confirmation is an input
    # with a proof rule; the own node is one source, searched for every input like a server.
    pk = lambda r: (None if r["conf"] is None else r["conf"] - C0, None if r["last"] is None else r["last"] - C0)
    late_any = search_run("late, c > L", "three", "c_late", ("c_any",))
    late_new = search_run("late, c > L", "three", "c_late")
    early_any = search_run("late, c > L", "three", "c_early", ("c_any",))
    spike_any = search_run("spike", "three", "c_late", ("c_any",))
    honest_late, honest_spike = search_run("late, c > L", "three", "none"), search_run("spike", "three", "none")
    c(pk(late_any) == (None, None) and pk(early_any) == (None, 92) and pk(spike_any) == (47, None)
      and pk(late_new) == pk(honest_late) == (None, 132) and pk(search_run("spike", "three", "c_late")) == pk(honest_spike)
      == (27, None),
      "M-17 / R6-M1 / PS-H36: c taken from one server's unproven report: 20 late loses the late output (V = 15,000, "
      "c > L; the last rung would go at c + 152, after O) and holds the claim to c + 47; 40 early sends V - 330 at "
      "c + 92; with c proven (a Merkle proof against a header two sources hold) every case is honest: c + 132, c + 27")
    c(all(judge(s[0], cfg, lie, ("c_any",)) is not None for s in SCENARIOS for cfg in CONFIGS for lie in ("c_late", "c_early"))
      and any(judge("late, c > L", cfg, "c_early", ("c_any",))["early"] for cfg in CONFIGS)
      and any(judge("late, c > L", cfg, "c_late", ("c_any",))["lost"] for cfg in CONFIGS),
      "M-17: the unproven rule breaks invariant (i) (lost) and (ii) (early) on one source's report")
    pen = search_run("penalty", "own", "none")
    c(pen["conf"] == C0 + 1 and all(judge("penalty", cfg, lie)["delay"] == 0 and not judge("penalty", cfg, lie)["lost"]
                                    for cfg in ("own", "three") for lie in ("c_late", "c_none", "c_late_fork", "spent_false",
                                                                           "silent", "stale")),
      "invariant (i) for penalties: sent from the first proven confirmation (mined at c + 1), and no single source's "
      "confirmation, spend or header report delays it with a full source set")
    c(judge("calm late waker, p = 1,000,000", "own", "own_fee_high", ("own_alone",))["over"] == 15
      and judge("calm late waker", "own", "own_fee_high", ("own_alone",))["over"] == 11
      and all(judge(s[0], "own", "own_fee_high")["over"] == 0 for s in SCENARIOS),
      "R6-M2 / PS-H37: a current own node reading 1,000 sat/vB (a stale estimate after a spike): round 6's own "
      "estimate alone sends calm late wakers 11 and 15 steps up; the lowest of two or more readings moves nothing")
    c(judge("spike", "own", "own_spent", ("own_stop",))["lost"] and not judge("spike", "own", "own_spent")["lost"],
      "PS-H37: the own node reporting the output spent: round 6 (its report alone stops) loses the claim; two "
      "counted sources needed, nothing")
    c(judge("late, c > L", "own", "own_fork", ("own_wins",))["lost"] and judge("late, c > L", "own", "own_high6",
                                                                             ("own_wins",))["early"]
      and not judge("late, c > L", "own", "own_fork")["lost"] and not judge("late, c > L", "own", "own_high6")["early"],
      "R6-L1 / PS-H37: round 6's own-node tip alone: the own node eclipsed on a slower branch loses the late output, "
      "and 6 high (a testnet minimum-difficulty branch) sends V - 330 early; as one of three sources, nothing")
    # rev373a L-17: the two-source column is judged against its named residuals, not only against sources_short:
    # a loss only for a source that is stale, silent, on its own branch or refusing; more than one step over only
    # for unchecked headers (132 high); every delay alerted.
    two_lost = {lie for (cfg, lie), rs in res.items() if cfg == "two" for _, r in rs if r and r["lost"]}
    two_over = {lie for (cfg, lie), rs in res.items() if cfg == "two" for _, r in rs if r and r["over"] > 1}
    c(two_lost == {"stale", "silent", "fork", "c_early_fork", "c_late_fork", "refuse_nonfinal", "refuse_rung_ahead",
                   "refuse_conflict", "refuse_fee", "high6_refuse"} and two_over == {"high132"},
      "L-17: two sources, no own node: a loss only for a stale, silent, forked or refusing source, more than one step "
      "over only for 132 unchecked headers (the named residuals, under sources_short)")
    own_lies = [lie for _, lies in INPUTS for lie in lies if lie.startswith("own_")]
    rows_own = {name for name, lies in INPUTS if any(l.startswith("own_") for l in lies)}
    c(rows_own == {name for name, _ in INPUTS} - {"Time (the tower's clock)"}
      and all(holds(r, "own") for lie in own_lies for _, r in res[("own", lie)] if r),
      f"PS-H37: the own node lies about every input row but time ({len(own_lies)} own-node faults), and both invariants "
      "and the one-step bound hold for each")
    print("checks passed" if ok else "checks FAILED")
    return ok


def main(argv):
    if "--check" in argv:
        return 0 if checks() else 1
    if not checks():
        return 1
    print()
    for letter, title, rows in (("A", "Per channel update", table_a()),
                                ("B", "Per received payment (released once)", table_b()),
                                ("C", "Per day, one channel, one tower", table_c()),
                                ("D", "Rungs a schedule needs", table_d()),
                                ("E", "Relay at the old 1 sat/vB policy", table_e()),
                                ("F", "The late schedule by height", table_f()),
                                ("G", "A natural block gap and the clock (R4-M1)", table_g()),
                                ("H", "One dishonest server, every step class (fix round 5)", table_h()),
                                ("I", "Every input, one dishonest or stale source (fix round 6)", table_i())):
        print(f"## {letter}. {title}")
        print("\n".join(rows))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
