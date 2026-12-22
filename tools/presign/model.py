#!/usr/bin/env python3
"""Pre-signing map: storage, bandwidth and signatures that pre-signed transactions cost.

Model for docs/design-2026-12/PRESIGN-MAP.md section 3. Read only: no network, no data files, no
product code. It counts, per channel update, per received payment and per day, the bytes a member's
phone and each tower store or receive and the signatures the member makes, for the pre-signed
classes that grow with use: the penalty ladders (built), the LH-1 late ladders (#360, proposed),
the claim ladder (#310 spec, #354 code), the cover rungs (#369, proposed). It also counts the rungs
a fee schedule needs to cover a range, which is the cost side of "a ladder or one transaction with
a P2A anchor".

usage:
  python3 -I tools/presign/model.py            all tables (the document's)
  python3 -I tools/presign/model.py --check    self-checks only

Terms:
  update     one host revocation (a host commitment replaced and revoked); an ordinary payment
             revokes two host states (channel.md 11.2), so U updates a day is U/2 payments a day
  typical    the revoked state carries one pending payment, offered by the host
  fullest    4 pending each way (channel.md 7.5's maximum), the shape state_blob_size is sized for
  tower      one counting tower; a member uses at least two (WATCHTOWER.md, CLAIM-SAFETY.md 6.1)
Marks: [C] spec or merged design on main; [PR n] an open pull request; [A] an assumption.
"""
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
BACKUP_BLOB = 1_024         # [C] 11.2 / watchtower.md 2.4: one backup blob per revoked state
SECRET_BYTES = 40           # [C] exit.md CH-19: 40 bytes per update in the penalty record

# ---------------------------------------------------------------- LH-1 late ladders [PR 360]
LATE_RUNGS = 12             # [PR 360] LH1-STUDY 4.2a: R = D_late / k = 144 / 12
LATE_RUNG_BYTES = 300       # [PR 360] about 146 vB, 300 bytes a complete rung
LATE_TPL_RUNG = 76          # [PR 360] a templated rung: lock time, fee and signature
LATE_TPL_BASE = 300         # [A] one template transaction per ladder, as a complete rung
LATE_MAX_LADDERS = 5        # [PR 360] to_local and up to 4 host-offered outputs
POINT_BYTES = 33            # [PR 360] the host's per_commitment_point, per update
HTLC_ENTRY = 44             # [PR 360] hash, amount and expiry of a host-offered payment

# ---------------------------------------------------------------- claim ladder [C] CLAIM-SAFETY 5.1
CLAIM_VB = 152
CLAIM_BYTES = 325
CLAIM_START = 0.11          # sat/vB, owner decision C542
CLAIM_STEP = 1.5
INCR_RELAY = 0.1            # sat/vB, Bitcoin Core 29.1 default incremental relay fee
KEEP = 330                  # the top rung leaves the member a 330-sat output

# ---------------------------------------------------------------- cover rungs [PR 369]
COVER_RUNGS_F20K = 19       # [PR 369] COVER-1.0 0W.6: 19 rungs at F = 20,000
SIG_BYTES = 64              # a BIP 340 signature
P2A_OUT_BYTES = 13          # a P2A output: 8 value + 1 length + 4 script (152 vB rung -> 165 vB twin)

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
    """LH-1 (a): signatures and the tower blob (padded to 5 ladders) for one host commitment."""
    ladders = 1 + host_offered
    sigs = LATE_RUNGS * ladders
    if templated:
        blob = LATE_MAX_LADDERS * (LATE_TPL_BASE + LATE_RUNGS * LATE_TPL_RUNG)
    else:
        blob = LATE_MAX_LADDERS * LATE_RUNGS * LATE_RUNG_BYTES
    backup = POINT_BYTES + HTLC_ENTRY * host_offered
    return sigs, blob, backup


def per_update(host_offered, lh1):
    """(tower bytes received, tower bytes kept, phone bytes, member signatures) for one update.
    lh1 is None (today), 'tpl' or 'full' (LH-1 (a) blobs as templates or complete rungs)."""
    pending = host_offered
    rungs, signed = penalty_state(pending)
    tower_in = STATE_BLOB + BLOB_TAG + BACKUP_BLOB + BLOB_TAG
    tower_kept = tower_in
    phone = signed + SECRET_BYTES
    sigs = rungs + 1 + pending + 1       # penalties, the partial signature, HTLC txs, own child
    if lh1:
        s, blob, backup = late_update(host_offered, lh1 == "tpl")
        sigs += s
        tower_in += blob + BLOB_TAG      # replaced at revocation: received, not kept
        phone += backup
    return tower_in, tower_kept, phone, sigs


def table_a():
    rows = ["| Case | Member signatures | Signing time | Phone bytes | Tower bytes received | "
            "Tower bytes kept |", "|---|---:|---:|---:|---:|---:|"]
    cases = [("Today (penalty ladders), typical state", 1, None),
             ("Today, fullest state (4 + 4 pending)", 4, None),
             ("+ LH-1 (a), templated blobs, typical", 1, "tpl"),
             ("+ LH-1 (a), templated blobs, fullest", 4, "tpl"),
             ("+ LH-1 (a), complete blobs, fullest", 4, "full")]
    for name, ho, lh1 in cases:
        if "fullest" in name:
            # the fullest state: 8 pending, 4 of them host-offered
            rungs, signed = penalty_state(MAX_PENDING)
            tin = STATE_BLOB + BLOB_TAG + BACKUP_BLOB + BLOB_TAG
            kept = tin
            phone = signed + SECRET_BYTES
            sigs = rungs + 1 + MAX_PENDING + 1
            if lh1:
                s, blob, backup = late_update(4, lh1 == "tpl")
                sigs += s
                tin += blob + BLOB_TAG
                phone += backup
        else:
            tin, kept, phone, sigs = per_update(ho, lh1)
        rows.append(f"| {name} | {sigs} | {fmt(sigs * SIG_MS)} ms | {fmt(phone)} | {fmt(tin)} | "
                    f"{fmt(kept)} |")
    return rows


def table_b():
    rows = ["| Payment p (sat) | Claim rungs | Claim bytes (phone, each tower) | Signing time | "
            "Top rung rate (sat/vB) |", "|---:|---:|---:|---:|---:|"]
    for p in (2_220, 10_000, 50_000, 150_000, 1_000_000, 10_000_000):
        f = claim_fees(p)
        rows.append(f"| {fmt(p)} | {len(f)} | {fmt(len(f) * CLAIM_BYTES)} | "
                    f"{fmt(len(f) * SIG_MS)} ms | {fmt(round(f[-1] / CLAIM_VB, 1))} |")
    rows.append(f"| cover rungs at F = 20,000 (host signatures, [PR 369]) | {COVER_RUNGS_F20K} | "
                f"{fmt(COVER_RUNGS_F20K * SIG_BYTES)} | host side | — |")
    return rows


def day_figures(u, lh1):
    tin, kept, phone, sigs = per_update(TYPICAL_HOST_OFFERED, lh1)
    received = u / 2 * RECEIVED_SHARE
    claim = len(claim_fees(10_000)) * CLAIM_BYTES
    return {"tower_in": u * tin + received * claim, "tower_kept": u * kept,
            "phone": u * phone + received * claim, "sigs": u * sigs + received * len(claim_fees(10_000))}


def table_c():
    rows = ["| Updates a day | Scheme | Tower bytes received a day | Tower storage after 30 days | "
            "Tower storage after a year | Phone bytes a day | Member signatures a day |",
            "|---:|---|---:|---:|---:|---:|---:|"]
    for u in (1, 10, 100):
        for name, lh1 in (("today", None), ("+ LH-1 (a) templated", "tpl")):
            d = day_figures(u, lh1)
            rows.append(f"| {u} | {name} | {fmt(round(d['tower_in']))} | {fmt(d['tower_kept'] * DAYS)} | "
                        f"{fmt(d['tower_kept'] * RETENTION_DAYS)} | {fmt(round(d['phone']))} | "
                        f"{fmt(round(d['sigs']))} |")
    return rows


def table_d():
    rows = ["| Schedule | From (sat/vB) | To (sat/vB) | Step | Rungs | Bytes a ladder | "
            "Most a forced moment overpays |", "|---|---:|---:|---:|---:|---:|---|"]
    cases = [("Penalty profile (channel.md 10.3a)", 10, 200, None),
             ("Claim ladder (CLAIM-SAFETY 5.1), p = 1,000,000", CLAIM_START, None, CLAIM_STEP),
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
        else:
            n, st, over = rungs_for_range(lo, hi, step), f"x{step}", f"{step}x"
        rows.append(f"| {name} | {fmt(lo)} | {fmt(hi)} | {st} | {n} | {fmt(n * size)} | {over} |")
    rows.append(f"| One transaction + P2A anchor, child live | R | any | — | 1 | "
                f"{fmt(CLAIM_BYTES + P2A_OUT_BYTES)} | none: the child's payer sets the rate live |")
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
    c(late_update(4, False)[0] == 60, "LH1-STUDY 4.2a: 60 late signatures at k = 12, fullest")
    c(late_update(4, False)[1] == 18_000, "LH1-STUDY 4.2a: about 18 kB as complete transactions")
    c(abs(late_update(4, True)[1] - 6_000) < 200, "LH1-STUDY 4.2a: about 6 kB as templates")
    c(2 * POINT_BYTES + MAX_PENDING * HTLC_ENTRY == 418, "LH1-STUDY: the backup holds at most 418 bytes")
    c(abs(COVER_RUNGS_F20K * SIG_BYTES - 1_200) < 50, "COVER-1.0 0W.6: about 1.2 kB of rungs a release")
    c(CLAIM_VB + P2A_OUT_BYTES == 165, "CLAIM-WAYOUT: the hooked twin is 165 vB")
    c(rungs_for_range(1, 1024, 2.0) == 11, "ten doublings cover 1,024x (CLAIM-WAYOUT's prior art)")
    for p in (2_220, 50_000, 10_000_000):
        f = claim_fees(p)
        steps_ok = all(b - a >= math.ceil(INCR_RELAY * CLAIM_VB) for a, b in zip(f, f[1:]))
        c(steps_ok and f[-1] == p - KEEP, f"every claim rung replaces the one below, p = {p:,}")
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
                                ("D", "Rungs a schedule needs", table_d())):
        print(f"## {letter}. {title}")
        print("\n".join(rows))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
