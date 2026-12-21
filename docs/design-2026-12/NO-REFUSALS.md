# No refusals of incoming payments: accept like Lightning, bounded (owner decision)

Design note and spec proposal, 2026-12-21, job `norefuse`. **SAFE lane, documents only** (it changes rules of the claim floor, the unprotected budget and the release checks). No spec text, code or test is changed here; one model script is added under `tools/claimsafe/`. Proposed, for two reviews and the owner.

**Owner decision, 2026-12-21:** "I don't want refusals of payments." A member, a newcomer with no coin and no balance included, must never have an incoming payment refused, or failed back, because of the claim floor (p_min) or the unprotected budget (`UNPROTECTED_MAX`).

**Built on:** `CLAIM-SAFETY.md` (#310, merged: the ladder, C1 to C5, p_min, sections 0, 1.6, 4.5, 4.6, 11); `spec/channel.md` on main (1.2, 4.6, 7.3 L5 to L10, CH-12, D9) and `spec/exit.md` CH-20, CH-25; `CLAIM-FLOOR.md` (#355, open, branch `claim-floor`); `CLAIM-WAYOUT.md` (#347, open: balance backing, D-wayout-1, -5, -9, -13); `TOWER-FEE.md` (#348, open: 1.3); `CLAIM-FUTURE.md` (#356, open: B2, the host-funded allowance); #354 (open, branch `claim-build-1`: D-claim1-10, `C_EXT_MAX`); `docs/KNOWLEDGE-BASE.md` 9a (#357, open); `THREAT-MODEL-2.md` (#358, open: HH-12 to HH-16). **Scope:** as #310, the first milestone's advanceless design-2 trees.

**Marks.** **[M]** measured here with `tools/claimsafe/norefuse.py` on mempool.space's block fee-rate series (the saved copies #347 used, fetched 2026-12-20); **[#n]** carried over from that PR; **[C]** spec or code on main at `360ee16c`, or a named branch; **[R]** reasoned here; **[A]** an assumption, to be measured on signet.

**Wording rule.** What is left below a protection level is an **economic floor: capped, disclosed**. This note never calls it anything else.

---

## 0. The answer, in plain words

1. **What refuses today.** 45 places in the specs, the code and the open proposals can refuse or fail back an incoming payment (section 1). **11 are floor or budget refusals**: they go. 12 are safety checks of the balance, and they stay, as waits. 8 are timelock or route limits (#354's `C_EXT_MAX` refusal is fixed by I-2, not here). 7 are capacity limits and 7 are checks that the payment is valid, as in any Lightning node.
2. **The rule: accept like Lightning, bounded.** Every incoming payment that fits the channel's capacity is committed and released, whatever its size. Neither p_min nor `UNPROTECTED_MAX` refuses one. What bounds the loss is a rule #310 already has: **one released, unsettled payment per channel at a time** (C2). Only a released payment can be lost, because an unreleased one still belongs to the payer. So at any moment at most one incoming payment per channel sits on the economic floor. C2 is a wait, not a refusal. With an honest host, the k-th payment of a burst waits about k × 0.4 to 1.1 s on clearnet (k × 1.5 to 4.5 s over Tor), and never more than 4 deep, since a channel holds at most 4 [R, A].
3. **The price, plainly.** Today one incident (a host closing at a bad moment) can take at most `UNPROTECTED_MAX` (10,000 sat) of below-floor payments from a channel. Under this rule it can take **one payment below the floor, whole**: up to p_min − 1 (49,999 sat for a coinless member in a factory of up to 30 days; 149,999 with no fee history). The chance does not rise; the size that is at stake does, for exactly the payments that today are refused (D-norefuse-2, [CRITICAL]).
4. **It goes away fast.** Once a member has a balance, **backing on by default** lets that balance pay the claim's fee, up to the amount that brings the payment to the floor's protection (at most 4 × p and 50,000 sat). The person consents once, at join. In the owner's example, five payments of 20,000 sat to a newcomer, the first payment is exposed in 9.8% of 30-day windows (2024–2026) and 21.3% (since 2017). The second is exposed in 6.0% / 13.9%, the third in 5.6% / 8.1%, and the fourth and fifth in 5.6% / 7.1%, which is the floor's own accepted level (section 3) [M].
5. **From the first sat.** A host that offers #356's allowance B2 as a term makes even the newcomer's first payment as safe as a p_min payment (5.6% / 7.1%). What is left moves onto the host: a member that mines or colludes with a pool can collect up to F + 330 (56,280 sat) per seat and factory (section 4).
6. **The floor stays, with a new job.** p_min (#310, #355) stops being a refusal threshold. It becomes **the line the join screen discloses and the target backing aims at**.

---

## 1. Every place an incoming payment can be refused or failed back

**Classes.** **F**, floor or economic: a refusal because the payment is small or a budget is full. The owner's rule removes these. **S**, safety of the balance: the member waits (or freezes) to keep its balance or its claim safe. Kept, as waits. **T**, timelock or route limits. **C**, capacity of the channel or the host. **P**, a payment that is not valid for this member (as any Lightning node).

"Refuse" means `update_refused` (`channel.md` 7.4): the member never signs a commitment holding it. "Fail back" means the payment is committed and failed with `update_fail_htlc`. Line numbers are main's at `360ee16c`; on #354 (`claim-build-1`) `chan_engine.c` lines after 580 move by +7.

### 1.1 Specs and code on main (and #354)

| # | Where | Check | What happens | Class | Under this note |
|---|---|---|---|---|---|
| R1 | `channel.md` 7.3 L1, CN-17; `chan_engine.c:944` (`recv_add` calls `fail()`); `pay_payee.c:114, 201` | The zero-balance gate: not a design-2 factory | Refuse (code: the channel fails) | S | Kept: no balance can be safe there |
| R2 | L2, CH-14; `chan_engine.c:911` `GZ_CHE_WHY_CAP` | Balance + pending incoming ≤ `channel_sat` | Refuse | C | Kept |
| R3 | L2a; `:913` `WHY_RESERVE` | ≤ `channel_sat` − `host_reserve` (opt-in) | Refuse | C | Kept |
| R4 | L3, 7.5; `:915` `WHY_COUNT`; host side `:732` | At most 4 payments pending each way | Refuse; the host never offers a fifth | C | Kept |
| R5 | L4; `:917` `WHY_IN_FLIGHT`; `pay_forward.c:91` (`max_in_flight_sat`) | Pending incoming ≤ `max_htlc_value_in_flight` | Refuse | C | Kept |
| R6 | L5, `exit.md` CH-20 (a); `:918` `WHY_COPY`; `pay_payee.c:124-131` (invoice room capped at `UNPROTECTED_MAX`) | No counting copy yet, and balance + pending > `UNPROTECTED_MAX` | **Refuse at commit**; the invoice says `above_receivable` | S | **Changed: wait at release** (2.5, D-norefuse-3). Refusing at commit protects nothing: a committed, unreleased payment puts no member money at risk |
| R7 | L6 (incoming part), CH-25 (iv); `:920` `WHY_BUDGET` (`unprotected()`, `:363`) | Trimmed incoming, untrimmed below `htlc_safe`, and L7's payments over `UNPROTECTED_MAX` | Refuse; the host "MUST NOT offer one" | **F** | **Removed** for incoming payments (2.4) |
| R8 | L7 (a) and (b); `chan_engine.c:329` (`l7_counts`); `gz_che_fulfill` `:1146-1151` | A coinless member while fees are high, or no package check passed: the payment counts in L6 | Refuse at commit; **fail back at release** | **F** | **Removed** (#310 replaces L7 with the ladder; what is left is counted, 2.4). In production builds today `chanpart.c:349-351` sets `fee_high = 1`, `pkg_ok = 0` and `copy_any = 0`, so every incoming payment counts and none above 10,000 sat can be received |
| R9 | L8, `exit.md` 4.4; `:921`; release `:1146`; `pay_payee.c:226`; `pay_forward.c:105` `expiry_too_soon` | The expiry far enough, the tip before `host_stop_credit` | Fail back | T | Kept; #310's I-2 makes L8 gate only the own route |
| R10 | L9, CH-12, CH-20 (b); `:1138`, `:1155-1158` | Irrevocably committed; above `UNPROTECTED_MAX`, a counting copy's acknowledgement | **Wait**; fail back if L8's date passes | S | Kept, as a wait |
| R11 | L10, 7.1; `:927` `WHY_FLOOR`; host side `:752-756` | The host's output keeps its floor | Refuse; the host does not offer | C | Kept (the host's liquidity) |
| R12 | qr197 M1; `:908` `WHY_ENV`; release `:1143` `E_WAIT` | The wallet does not yet know the tip | Refuse at commit (seconds, at start-up); wait at release | S | Kept: transient |
| R13 | CN-18; `:943` `GZ_CHE_E_FROZEN`; release `:1146-1151` | The gate failed after the commit | Freeze; the code still fails back when nothing is held | S | Kept |
| R14 | `:946` | The update log is full (64) | The channel fails | C | Kept |
| R15 | `local-api.md` IL-5; `pay_payee.c:300-303` | The idle lock froze the channel | `temporary_channel_failure` | S | Kept |
| R16 | 7.4, 13.3 | The host signs or keeps a refused update; a bad signature | The channel fails | S | Kept |
| R17–R21 | `payment.md` PM-14 2 to 5; `pay_payee.c:204-222` | Bad onion; unknown or expired invoice; already paid; wrong `payment_secret`; wrong amount | Fail back | P (5) | Kept |
| R22 | `terms.md` 4.6 term 74 `payment_min_sat`; `pay_forward.c:88` | Below the host's own minimum | The host fails it (`amount_below_minimum`) | **F** (a host term) | **Disclosed** at join; the member's floor never feeds it (D-norefuse-11) |
| R23 | Term 76 `payment_max_sat`; `pay_forward.c:89` | Above the host's maximum | The host fails it | C | Kept |
| R24 | PM-12; `pay_forward.c:84-86` | The stop dates (`host_stop_credit`, `host_force_by`) | `channel_disabled` | T | Kept |
| R25 | PM-4, PM-10 5a; `pay_payee.c:224-225`; `pay_forward.c:93` | Above `CLTV_MAX` | `expiry_too_far` | T | Kept |
| R26 | PM-10 7, PM-D8; `pay_forward.c:102-104` (on #354 the delta carries D) | The incoming delta | `incorrect_cltv_expiry` | T | Kept |
| R27 | PM-10 6; `pay_forward.c:97` | The fee too low | `fee_insufficient` | P | Kept |
| R28 | PW-12 1; `pay_extpay.c:442-451` | The hash already held on another channel; host or node paused | Refused | P | Kept |
| R29 | PW-13, PW-12 4; `pay_extpay.c:456-466` and `:884-887`; **#354 D-claim1-10** | `c_ext` > `C_EXT_MAX` = 288 | `REFUSE_AMOUNT`: on #354, every external receive on real factories at D = 144, and every one at D = 288 | T | **Fixed by I-2** ((b′)), not here; it is a timelock limit, not the floor |
| R30 | PW-16; `pay_extpay.c:615-631` | `hold_max_s` (600 s) | The hold cancelled | T | Kept |
| R31 | #354 only: `signer/chan_sign.c:370-381` (SG-1, CN-14a) | The host's HTLC-timeout without nSequence D | The member's signing fails; the channel fails | S | Kept |
| R32 | #354 only: `chan_engine.c:580-581` | `claim_delay` outside 36..65535 | `gz_che_init` refuses | T | Kept |

### 1.2 The merged study and the open proposals

| # | Where | Check | What happens | Class | Under this note |
|---|---|---|---|---|---|
| R33 | #310 C1, 9.1 item 5, L12 (proposed), CS-19 | Below p_min: counted in L6 | Refused when L6 is full | **F** | **Removed**: counted in E_rel, never refused (2.4) |
| R34 | #310 9.1 item 6, CE-5, CS-17 | The fee estimate unknown (fewer than two counted servers) | No release; fail back at the release deadline | **F** (it only guards p_min's input and the own route) | **Changed**: p_min = P_none (150,000), own route closed, release goes ahead (D-norefuse-8) |
| R35 | #310 C2, 6.1 step 2 | One released, unsettled payment per channel | Wait | S | **Kept: the bound of this design** (2.3) |
| R36 | #310 6.7 CN-R1, quiet channel | Release only on a quiet channel | Wait | S | Kept |
| R37 | #310 C3, 6.5, L11 | Fewer than two counting towers' acknowledgements | Release only within `UNPROTECTED_MAX` | S (expressed as a budget) | **Changed**: wait; at the release deadline release anyway below p_min, fail back above (D-norefuse-4, [CRITICAL]) |
| R38 | #310 6.1 step 4 | Two blob acknowledgements missing at the release deadline | Fail back | S | As R37 |
| R39 | #310 6.1 step 2, D-claimsafe-21 | The release deadline h − A | Fail back | T | Kept |
| R40 | #355 2.4 | Counted, and the budget full; "a single payment from N + 1 up to X sats is refused"; at release after the floor rose | Refuse; fail back | **F** | **Removed** (6.3) |
| R41 | #355 D-claimfloor-7 | The member announces its floor; the host fails at once what L6 cannot take | The host fails it toward the payer | **F** | **Withdrawn** (D-norefuse-9) |
| R42 | #347 D-wayout-9 | Strict mode: refuse everything below the floor (opt-in) | Refuse | **F** | **Dropped** (D-norefuse-10) |
| R43 | #347 4.6, #355 2.2 item 5 | Backing voided or no longer covering at release | Re-counted; refused if L6 overflows | **F** | **Re-counted only** |
| R44 | #356 3.5 | All B2 slots in use | "Counted or refused as today" | **F** | **Counted only** (4.3) |
| R45 | #356 3.3 | The host lacks the balance for F | "Fails the payment upstream, as today" | **F** | **Offered uncovered**, counted (4.3) |

### 1.3 Counts

| Class | Count | Rows |
|---|---|---|
| **F, floor or economic (removed, or disclosed for the host's own term)** | **11** | R7, R8, R22, R33, R34, R40 to R45 |
| S, safety of the balance (kept, as waits; R6 and R37–R38 changed) | 12 | R1, R6, R10, R12, R13, R15, R16, R31, R35 to R38 |
| T, timelock or route | 8 | R9, R24, R25, R26, R29, R30, R32, R39 |
| C, capacity | 7 | R2 to R5, R11, R14, R23 |
| P, validity | 7 | R17 to R21, R27, R28 |
| **All** | **45** | |

On main alone (R1 to R30, no proposals): F 3, S 7, T 6, C 7, P 7. The F rows on main are L6 and L7 (R7, R8) and the host's `payment_min_sat` (R22). The other eight F rows are in the merged study's proposed rules and the open PRs.

Three tests in #358 assert F refusals and change with them (5.3): HH-12's row "10,000 with 5,000 already unprotected: refused at release", HH-12m's "a ninth release that would pass the cap is refused (C2)", and HH-13e's "a release of a payment below the floor is refused".

---

## 2. The rule: accept like Lightning, bounded

### 2.1 The rule

**NR-1. The member accepts every incoming payment that fits the channel.** At commit it refuses only for capacity (L2, L2a, L3, L4), the host's floor (L10), the gate (L1), a transient lack of the tip (qr197 M1), or a payment that is not valid (PM-14). It never refuses, and never fails back, because of the payment's size, p_min, the unprotected budget, backing, the allowance, or a missing fee estimate.

**NR-2. It releases one at a time** (#310 C2, unchanged). While one released payment is unsettled, nothing more is released. The next waits.

**NR-3. Releasing waits for the safety conditions** (L9, the ladder's tower acknowledgements, CN-R1's quiet channel). These are waits. A wait ends in a fail-back only at the release deadline h − A, and only for the cases of D-norefuse-4.

**NR-4. Below its protection level a released payment is counted, shown and alerted, never refused** (2.4, 2.6, 2.7).

### 2.2 Why accepting is safe where it was refused

- **An unreleased payment puts no member money at risk.** Until the member sends the secret, the payment is the payer's. If the host closes, its own timeout fails it back to the payer [#356 1.2, C]. So committing a payment, however small, unclaimable or uncovered, costs the member nothing. The old refusal at commit (L6, L7, L5) protected nothing that a wait at release does not.
- **Only a released, unsettled payment is exposed, and C2 allows one per channel.** Once the host revokes, the payment is in the balance, protected by penalties like any balance.
- **A theft ends the channel.** A host that withholds a revocation keeps that channel stuck. Nothing more is released (C2), and the member sees it within seconds (#310 1.6). It can take that one payment when it closes, and then the channel is over. So per channel and per incident the take is **one payment** [#356 1.2].
- **Lightning does the same, and the member goes further.** BOLT 2's dust limit (`max_dust_htlc_exposure_msat`) counts only trimmed HTLCs. A node "SHOULD fail this HTLC once it's committed" above it. Untrimmed HTLCs that are uneconomic to claim are accepted with no limit [KNOWLEDGE-BASE 9a, P]. Here trimmed incoming payments are accepted too. The trimmed value that limit guards is the receiver's money only once the secret is out, and C2 keeps that to one payment below `htlc_min` (2,219 sat at most). `htlc_min` is fixed at opening, so an `update_fee` cannot inflate it, unlike Lightning's fee-dependent dust threshold [C: `channel.md` 4.6].

### 2.3 C2: a wait, not a refusal

**With an honest host.** A release is (#310 6.1):
- sign and journal the ladder;
- blob to the towers, two acknowledgements: one tower round trip;
- seal, two acknowledgements: one tower round trip;
- fulfil and `commitment_signed`, then the host's `revoke_and_ack`: about one host round trip.

So τ ≈ 2 × RTT_tower + RTT_host + 3 journal syncs + about 30 signatures [R]. At assumed phone figures (round trips of 0.1 to 0.3 s, syncs of 10 to 50 ms), **τ ≈ 0.4 to 1.1 s on clearnet and 1.5 to 4.5 s over Tor** (round trips of 0.5 to 1.5 s) [A]. At most 4 payments are pending at once (L3), so the last of a burst waits at most **about 4.4 s (clearnet) or 18 s (Tor)**. The deadline it must meet is h − A, about 46 blocks (7.7 hours) away under (b′), and the host's own hold limit is 600 s. A burst of payments is therefore never failed by C2. A payer sees a delay of seconds. Signet must measure τ (D-norefuse-12).

**With a withholding host.** The next payments stay unreleased until their release deadline, then fail back to their payers. The member does not refuse them: the host forwarded them and is itself blocking the channel. No member money moves, and the payers can retry elsewhere. Releasing them anyway would put a second payment on the floor with a host already shown to be hostile.

**In a long spike** nothing changes for an honest host: it settles in a second at any fee level. In a spike the economic floor rises (a payment needs a higher claim rate). C2 keeps what is exposed to **one payment per channel**, whatever the spike's length.

### 2.4 The new exposure accounting (L6 and L7 replaced)

On each channel the member keeps two figures:

- **U_out**, the unprotected value of its own sends: trimmed outgoing payments and untrimmed outgoing ones below `htlc_safe`. **Kept as a cap:** the member MUST NOT send an `update_add_htlc` that takes U_out above `UNPROTECTED_MAX` (today's L6, outgoing half). It is the member's own choice to send, so this refuses nothing incoming.
- **E_rel**, the released payment's exposure: the amount p of the released, unsettled incoming payment, if any, when it is **below its protection level**, else 0. A payment is below its protection level when:
  - it is trimmed (p < `htlc_min`); or
  - its claim's top rate is below that of a p_min payment: coinless (p − 330)/152, backed (p − 330 + X)/210 (#347 3.1), covered by B2 at p_min's rate (#356 3.1); or
  - it was released without two counting towers' acknowledgements of blob and seal (#310 6.1 step 5, D-norefuse-4).

  At most one payment is ever in E_rel (C2).

**The per-channel worst case** for one incident (one host commitment confirmed):

  **E_ch = U_out + E_rel ≤ `UNPROTECTED_MAX` + (P_prot − 1)**,

where P_prot is the smallest payment at its protection level for this member:
- **coinless**, P_prot = p_min: 50,000 sat in factories of up to 30 days (#355: 78,000 for 31 to 90 days), and 150,000 with no fee history;
- **backed to the floor** (option (c) of 3.1) with a locked balance of at least 50,000, P_prot = 18,954: from there X_target(p) fits both caps (4p and 50,000), so the payment reaches p_min's top rate. Below it the top rate is (p − 330 + min(4p, 50,000))/210, for example 51.3 sat/vB at 2,220 and 302 at 13,800 (section 3);
- **covered by B2**, P_prot = `htlc_min`.

So the bound is **at most 10,000 + 49,999 = 59,999 sat per channel and incident** for a coinless member at D = 144 in a factory of up to 30 days (87,999 at 78,000; 159,999 with no history). For a member backed to the floor it is 10,000 + 18,953, though far less likely (5.1). For a covered member (B2) it is 10,000 + 2,219: the trimmed payment, as in Lightning.

The simpler form max(`UNPROTECTED_MAX`, the largest pending payment below p_min) is the same bound when U_out = 0, which #310's quiet-channel rule does not ensure (outgoing payments can be pending at a release). So this note uses the sum.

What it was before: E_ch ≤ `UNPROTECTED_MAX` = 10,000. The difference is D-norefuse-2.

**`exit.md` CH-OP-4's restore bound** ("value in no output is bounded by CH-25's budget") becomes `UNPROTECTED_MAX` + `htlc_min` − 1. U_out is in no output. So is a released trimmed incoming payment, at most one.

**Above the protection level** nothing changes from #310: such a payment is protected, except in the floor's miss (#355 5.2: 1.64% of windows for factories of up to 30 days, up to 3.96% for 61 to 90 days, since 2017). In a miss it is lost whole whatever its size, as today [#356 1.2].

### 2.5 L5 becomes a wait

L5 (CH-20 (a)) refuses at commit an incoming payment that would put balance + pending above `UNPROTECTED_MAX` before any counting copy has acknowledged a write. Its purpose is the balance: before a copy exists, the host can return an old state (T3) and the member has no penalty data elsewhere. **A pending, unreleased payment is not balance.** So:

**NR-5.** Before any counting copy has acknowledged a write for the channel, the member commits incoming payments as usual. It releases one only if, after its settlement, the balance stays within `UNPROTECTED_MAX`, or once a copy has acknowledged every entry up to the commit (L9's existing wait, extended to the "no copy yet" case). It fails back only at the release deadline.

For a newcomer this matters little in practice. The tower is offered at joining and acknowledges the opening state, so a copy normally exists before the first payment (CH-20). Until the tower is built (SL2-B7), production builds have no counting copy (`chanpart.c:349-351`). Every payment that would take the balance above 10,000 sat then waits and fails back: a refusal in effect, from a missing feature, not a rule. It carries no milestone marker, because it is a build state, not a measure.

### 2.6 What the person is told at join (the disclosure)

The join screen shows, for this factory's terms and the person's settings (replacing #355 4's lines):

> **Every payment sent to you is accepted.**
> Payments of **X sats** or more are protected: your host cannot keep one by waiting for high fees.
> A smaller payment is protected by its own value only. If your host stops settling it, and then closes while fees stay very high for about half a day, **that one payment** can be lost. At most one such payment per factory is at stake at a time.

where X = p_min for a coinless member. When backing is on, this line is added:

> **Your balance protects your small payments.** Once you have a balance, up to **Y sats** of it may pay the fee to claim a payment, only if your host closes while fees are high. With a balance of Y sats or more, every payment from about 19,000 sats is protected like one of X sats, and smaller ones far better than without.

When the host offers B2 (section 4), this line replaces the third:

> **This host pays that fee for you.** Every payment from 2,220 sats is protected as fully as one of X sats (one at a time).

The figures are the wallet's own (#355 2.3); X can rise if fees rise, and the detail view says so.

### 2.7 The alerts

- **`payment_unsettled`** (#310 1.6, kept): the host has not revoked after the grace. New in its text: when the payment is in E_rel, it says "this payment is protected by its own value only (n sats); it stays claimable unless fees stay above r sat/vB for about half a day when your host closes".
- **`payment_at_risk`** (new): raised when a payment in E_rel is unsettled after the grace **and** the estimate (two servers, #310 9.1 item 6) is above its claim's top rate. Its text: "Fees are now above what this payment can pay to claim. If your host closes now, it may be lost (n sats)." Cleared when the payment settles, or when the estimate falls below the top rate. It is not raised for a payment that settles normally: no alert per small payment.
- **Activity:** every payment in E_rel is marked "protected by its own value" in its activity entry, and the factory's view shows "unprotected right now: n sats" (E_ch).
- The detection package of #347 6 (S1 to S21) applies unchanged.

---

## 3. Make it go away fast: backing on by default

### 3.1 The choice

#347 (D-wayout-1, D-wayout-13) proposes balance-backed rungs, **opt-in, off by default**. They add a second input, the member's `to_remote` on the host's commitment, to rungs above the coinless top, so the top rate is (p − 330 + X)/210 with X = min(balance on n, k × p, X_abs). Off by default was chosen because backing spends member money above the ordinary fee, against owner question 7 (c), and Q10 needs an earlier consent with the amount echoed.

Under the owner's new rule, refusals no longer guard the exposure, so backing is the main tool that shrinks it. The options:

| Option | X for a payment p | What the person sees | Exposure, owner's example (2024–2026 / 2017–2026) | Worst extra burn |
|---|---|---|---|---|
| (a) **Opt-in** (#347) | 0 unless turned on | A setting | All five payments as the first: 9.8% / 21.3% each | 0 unless on |
| (b) On, small cap: k = 1, X_abs = 20,000 | min(balance, p, 20,000) | Consent once at join | 2nd to 5th: 6.0% / 13.9% | Up to 20,000 per incident |
| **(c) On, to the floor**: X = min(balance, 4p, X_target(p), 50,000) | Enough to reach the p_min payment's top rate, (p_min − 330)/152, and no more | **Consent once at join, the cap echoed** | 2nd 6.0% / 13.9%; 3rd 5.6% / 8.1%; 4th, 5th 5.6% / 7.1% (= p_min's) | Up to min(4p, X_target, 50,000) per incident |
| (d) As (c), at most half the balance | min(balance/2, …) | As (c) | 2nd 9.3% / 19.9%; 3rd 6.0% / 13.9%; 4th 5.9% / 9.7%; 5th 5.6% / 8.1% | Half the balance at most |

with **X_target(p) = ⌈210 × (p_min − 330)/152⌉ − (p − 330)**: 48,954 sat for p = 20,000 at p_min = 50,000. That is the backing that makes p's claim as strong as a p_min payment's. #356's F has the same form (with 177 vB).

**Recommended: (c)**, default on, with the person's consent shown once at join and the cap echoed. It can be turned off (D-norefuse-5, [CRITICAL]). The reasons:
- **It reaches the floor's own accepted level fastest** (from the fourth payment in the example).
- **The 4 × p cap keeps the burn proportional for tiny payments**: at most 5p − 330 in fees in all, as D-wayout-13's objection to flat caps asks. A 2,220-sat payment risks at most 8,880 sat of balance, not 50,000.
- **It burns only when a host's commitment confirms while the market is above the coinless top rate.** For a thief that is a deterrent, not a gain: the backed rung confirms anyway and the thief pays about 380 vB at that rate [#347 4.3]. An honest crash close lands in such a stretch on about 1 payment in 60,000 to 1,300,000, times the stretch's share [#310 1.5].

**What default-on departs from.** Q7 (c) pays automatically only up to the ordinary fee. Backing pays above it only after a host's close in a stretch. The consent at join meets Q10 (an earlier consent, the amount echoed) and is a standing consent, as #347 4.3 says of pre-signed rungs. It is still a change to an owner decision, so [CRITICAL].

**What it needs** (#347 4.3 items 1 to 8, unchanged): the backing locked from coin selection while it backs a claim (the restored-wallet rule too); one set per host commitment; SG-2 extended and a new safety-rule row for the receive-chain key signing claim rungs; the backed rungs continuing the ladder's schedule (at most 4 more rungs, the top by block 55); about 1.7 KB more per payment; warnings when backing is voided. **And balances:** under today's zero-balance gate and the milestone's balance cap there is nothing to back. Backing starts working once #215 and G43 allow balances [#347 4.3 item 6].

### 3.2 The owner's example: five payments of 20,000 sat to a newcomer

D = 144, a 30-day factory, p_min = 50,000, coinless at the start, the payments one after another, each settled before the next (C2). "Exposed" is the share of 30-day windows in which a thief host could wait out that payment, if it withheld that one [M, `norefuse.py`]. It is an upper bound, as #310's.

**Backing off (option (a), today's default):**

| Payment | Balance before | X | Top rate (sat/vB) | Exposed 2024–2026 | Exposed 2017–2026 | Claim fee at worst |
|---|---|---|---|---|---|---|
| 1 to 5, each | 0 to 80,000 | 0 | 129.4 | 9.8% | 21.3% | 19,670 |

**Backing on, to the floor (option (c), recommended):**

| Payment | Balance before | X | Top rate (sat/vB) | Exposed 2024–2026 | Exposed 2017–2026 | Claim fee at worst |
|---|---|---|---|---|---|---|
| 1 | 0 | 0 (nothing to back) | 129.4 | **9.8%** | **21.3%** | 19,670 |
| 2 | 20,000 | 20,000 | 188.9 | 6.0% | 13.9% | 39,670 |
| 3 | 40,000 | 40,000 | 284.1 | 5.6% | 8.1% | 59,670 |
| 4 | 60,000 | 48,954 | 326.8 | 5.6% | 7.1% | 68,624 |
| 5 | 80,000 | 48,954 | 326.8 | 5.6% | 7.1% | 68,624 |
| After | 100,000 | | | | | |

**Backing on, small cap (option (b)):** payments 2 to 5 each at X = 20,000: 6.0% / 13.9%.

**Reading.**
- **The first payment is the exposed one.** It has nothing behind it, and the host must decide to withhold it at its release, then wait for a stretch in the rest of the life. If the host settles it (seconds), it is balance, protected by penalties, and it backs the next one.
- **From the fourth payment** (balance 60,000, above X_target = 48,954) each payment is exactly as protected as a 50,000-sat coinless payment, the level #310 accepts: 5.6% (2024–2026) and 7.1% (2017–2026) of windows [M].
- **The burn is the price.** A backed claim confirming at the top can pay up to 68,624 sat in fees for a 20,000-sat payment. It does so only in a stretch above 129.4 sat/vB, the coinless top, and only after the host closes. Against an unbacked claim that would lose the 20,000 whole, the extra is X − 330 at most [#347 4.3].
- **With B2** for the first payment (section 4) the first row becomes 326.8 sat/vB, 5.6% / 7.1%. Every row is then at or below the second row's level.

---

## 4. A newcomer from the first sat: the host-funded allowance (B2) as a host term

### 4.1 What B2 is

#356 3.1: on the host's commitment a covered payment's output holds p + 330 + F; the success leaf is 2-of-2; the host pre-signs every rung. Each rung pays the member what today's plain rung pays at that rate; F pays only the rest of the fee and the remainder returns to the host. F = ⌈177 × (p_min − 330)/152⌉ − (p − 330), capped by the term A_max. That is 55,950 sat at p = 2,220 and 38,170 at p = 20,000, for the 50,000 floor. The claim's top rate is a p_min payment's, 326.8 sat/vB, so **a covered newcomer's first payment is as protected as a p_min payment**: 5.6% (2024–2026) and 7.1% (2017–2026) of windows [M]. B2 is an optional host term, shown at join (#356 3.6). It needs no consensus or policy change.

### 4.2 What remains, on the host

- **A member that mines or colludes with a pool** can claim at the top rung and get the burned F back from its own block: **up to F + 330 per seat and factory**, 56,280 sat at the 50,000 floor and 88,885 at 78,000. A public broadcast pays off from about 2.7% of the hash rate; private mining by a 2% to 5% pool succeeds in 77% to 97.5% of cases [#356 3.4a, D-claimfuture-12]. No pre-signed fee can depend on the market, so no design without a consensus change removes it. The host prices it (a seat fee, A_max, S).
- **An honest close with a covered payment pending** costs the host F's part of the claim at that rate (table in 5.1): 680 sat at 10 sat/vB, 9,110 at 50, 20,110 at 100 and 42,110 at 200, for p = 2,220 [M, from #356's split].
- **Capital:** at most S × F(`htlc_min`) per channel, locked only while a covered payment is pending: 55,950 sat at S = 1 [#356 3.3].

### 4.3 How the three compose (per payment, decided at commit)

At commit the member picks, for an incoming payment below the floor (D-norefuse-6):
1. **Backing**, if its own locked balance covers X_target(p) within its cap. That needs no host capital and has no miner residual on the host.
2. **Otherwise B2**, if the host offers the term, a slot is free and the host has F. The payment is covered and leaves E_rel.
3. **Otherwise accepted uncovered**, backed by whatever balance there is, and counted in E_rel. **Never refused** (R44, R45): a full slot or a host short of F only means no cover.

Partial backing is not combined with B2 in one claim: B2's success leaf is 2-of-2, so a backed B2 rung would need host signatures over the member's `to_remote` too. That is not designed. A covered payment's ladder is B2's alone. When backing covers only part of X_target and B2 is free, the member takes B2 (it reaches the floor's top rate; partial backing does not).

**For the newcomer:**
- Payment 1: B2 if offered, else uncovered (E_rel, disclosed).
- Payments 2 to 3: B2 while offered, else partial backing.
- From a balance of about X_target(p) (48,954 for 20,000-sat payments; 50,000 for small ones up to the cap): backing, with no host capital.

So B2 is needed only until the member's own balance takes over: in the example, for the first three payments at most.

---

## 5. Worst cases, residuals and the hostile suite

### 5.1 Under the new rule, at a sustained stretch

A stretch of L sat/vB held for D/2 = 72 blocks, which the host waits for and closes into, D = 144 [M, R]:

| Stretch L (sat/vB) | Largest payment it can take: coinless | Backed, (b), balance 20,000 | Backed, (c), balance 100,000 | Covered by B2 | Member's worst burn on a claimed payment: coinless / backed (≤ 1.5 × L × vB, and ≤ p − 330 + X) | Host's cost to confirm its commitment there (and T1-4's path) | B2's part of a claim at L: p = 2,220 / 20,000 |
|---|---|---|---|---|---|---|---|
| 10 | 1,840 | 1,210 | 480 | none | 2,280 / 3,150 | 3,800 (+10,630) | 680 / 680 |
| 50 | 7,920 | 5,410 | 2,160 | none | 11,400 / 15,750 | 19,000 (+53,150) | 9,110 / 3,400 |
| 100 | 15,520 | 10,660 | 4,260 | none | 22,800 / 31,500 | 38,000 (+106,300) | 20,110 / 6,800 |
| 200 | 30,720 | 22,320 | 8,460 | none | 45,600 / 63,000 | 76,000 (+212,600) | 42,110 / 24,330 |

**For the member, per channel and incident:**
- **Coinless:** one payment of at most the column's size, plus U_out. Below 63.6 sat/vB that is within today's 10,000-sat cap. At 100 and 200 sat/vB it is 15,520 and 30,720 sat: **more than the old cap**, for payments the old rule refused. Above 326.8 sat/vB (the floor's miss) a payment of any size up to 330 + 152 × L can be taken.
- **Backed, (c), with a balance of 100,000:** at most 480 to 8,460 sat at 10 to 200 sat/vB, the burn of the claims it wins aside.
- **Covered (B2):** nothing below 326.8 sat/vB. Above it, the floor's miss, as a p_min payment.
- **Trimmed:** one payment below 2,220 at any rate, as Lightning's dust.

**For the host:**
- **Closing just to steal loses money** when its commitment confirms in the stretch: 380 × L against a gain below 330 + 152 × L [#356 1.3 (a)].
- **A host that confirms just before a stretch, or is closing anyway, pays little or nothing extra.** That is why the take per incident, one payment, is the bound, not the host's cost [#356 1.3 (b), (c)].
- **Under B2,** its residual is the miner-member's F + 330 per seat and factory, and the B2 part on honest closes in a stretch (last column).

### 5.2 The residuals, in the wording rule's terms

| Residual | Economic floor | Capped | Disclosed |
|---|---|---|---|
| A released payment below its protection level | Yes: lost only if the host closes into a stretch above its claim's top rate for D/2 blocks | **One payment per channel per incident** (C2); < P_prot | Join screen (2.6), activity, `payment_at_risk` |
| The outgoing unprotected budget U_out | Yes | `UNPROTECTED_MAX` | As today (`channel.md` 1.2) |
| The floor's miss (#355 5.2) | Yes: a stretch beyond the floor's margin | One payment per channel per incident | Join screen detail ("X can rise if fees rise") |
| The burn the host chooses (#310 4.3) | Yes: to miners, never to the host | p − 330, plus X when backed | Backing consent echoes the cap |
| The host's B2 residual | Yes, on the host | F + 330 per seat and factory | The host's terms |
| Time (a withheld payment and the balance until E) | — (liveness, not money) | E plus the end-date hold | `payment_unsettled` |

### 5.3 The hostile suite (hostile-first: cases before the change, red until it lands)

The cases go into `THREAT-MODEL-2.md` 5 (#358) as `expected-red` with their switches, before any code change. The PR that removes a refusal flips them in the same PR. **HH-17 is new**; no branch uses the number (checked on main and every open branch on 2026-12-21).

**Changed in HH-12** (#358):
- The row "10,000 with 5,000 already unprotected → refused at release" becomes **"10,000 while another 5,000-sat payment is released and unsettled → the second waits (C2); the first settles; then the second is released and its outcome is the matrix's 10,000 row"**. With the host withholding the first: the second is failed back at h − A, its secret never leaves, and the member's balance is unchanged to the sat.
- The row "2,220, 20 sat/vB for all of D: lost …, which its journal counted in the unprotected budget at release (sum within 10,000)" keeps its outcome. Its assertion becomes "counted in E_rel at release; E_ch ≤ `UNPROTECTED_MAX` + 2,219".
- **New row:** a coinless 30,000-sat payment, a stretch of 200 sat/vB for all of D: **accepted and released** (fails today: refused at commit by L6, R7), then lost exactly 30,000. That is the stated residual: recorded with the stretch, `payment_at_risk` raised once, never a silent pass.

**Changed in HH-12m:** "a ninth release that would pass the cap is refused (C2)" becomes "a second payment on one of the eight channels is committed and **waits**: released once the first settles; failed back at h − A only on a channel whose host withholds".

**Changed in HH-13e:** "a release of a payment below the floor is refused" becomes "with fewer than two answering servers, p_min is 150,000, the payment is released, counted in E_rel and shown".

**HH-17, no refusals** (new; before balances for 17a, 17b, 17e and 17f; with balances for 17c; with B2 for 17d). Switches: P6q (withhold), the fee-market driver, P6u (tower never acknowledges), and a new host switch **P6y `--test-offer-burst N`**: the host offers N payments at once.
- **HH-17a, the newcomer's sizes.** A coinless member, balance 0, no fee history, channel 1,000,000. The host offers, one by one: 1,000 (trimmed), 2,219, 2,220, 10,001, 30,000, 49,999, 50,000, 149,999 and 150,000 sat (445,438 in all, within L2).
  - Assert: every one is committed and released; zero `update_refused`, zero fail-backs by the member; each released only after the previous settles. E_rel at each release is the payment's amount below 150,000 (no history) and 0 from 150,000. The final balance equals the sum, to the sat.
  - Fails today: 10,001 and up are refused (R6 and R7, with `chanpart.c`'s closed environment).
- **HH-17b, the withheld small payment.** As HH-12 with p = 30,000, coinless, the host withholding and closing into 200 sat/vB for all of D.
  - Assert: lost exactly 30,000; every later payment on that channel failed back at its h − A with no secret released; `payment_at_risk` raised once; E_ch never above 10,000 + 30,000.
  - With a stretch of 150 sat/vB (below 30,000's top rate, 195.2): claimed by the first rung above 150; the member receives exactly p + 330 less that rung's fee.
- **HH-17c, backing to the floor** (balances; #347 4.3 item 8's regtests). Five payments of 20,000; the host withholds the fifth and closes into 300 sat/vB for 72 blocks.
  - Assert: the backed rung (326.8 sat/vB) confirms; the member's total is exactly balance + p − fee, with fee ≤ 68,624; `to_remote` is never selected by the wallet meanwhile.
  - With backing off (mutant `nr-backing-off`): the payment is lost whole.
  - Against a revoked n: the penalty wins and no backed rung is broadcast.
- **HH-17d, B2 for the first sat** (with B2). A newcomer's first payment of 2,220, covered; the host closes into 300 sat/vB.
  - Assert: the member receives exactly today's plain-rung amount at the confirming rate (660 at the top); the host's refund is F − a_j to the sat.
  - With all slots in use: a second payment is accepted uncovered and counted (fails today under #356's "or refused").
  - The miner-member residual is HH-14c's (#358), unchanged.
- **HH-17e, an honest burst.** P6y with N = 4 (the L3 limit) at 1 s intervals, an honest host.
  - Assert: all four released and settled; the last within 4 × τ_max + 5 s of its arrival, with τ_max the release time measured in the run; no fail-back; no fifth offered (L3).
  - With N = 5: the host fails the fifth upstream before offering it (capacity, R4), never the member.
- **HH-17f, towers down** (D-norefuse-4). P6u on both towers.
  - Assert: a 20,000-sat payment (below p_min) waits until the release deadline, then is released and counted in E_rel.
  - A 60,000-sat payment waits and is failed back at h − A, its secret never sent.
  - With a declared always-on watcher, both are released at once.
- **HH-17g, no copy yet** (NR-5). A newcomer whose tower has not acknowledged the opening state receives 20,000.
  - Assert: committed at once (fails today: `WHY_COPY`); released only after the copy's acknowledgement; failed back at h − A if none comes.
- **Both directions** (mutants, each killed by the case named):
  - `nr-budget-refuse` (L6's refusal restored for incoming) fails HH-17a;
  - `nr-c2-off` (two releases at once) fails HH-17b's E_ch assertion;
  - `nr-l5-refuse` fails HH-17g;
  - `nr-erel-zero` (E_rel not counted) fails HH-17b's alert assertion.

---

## 6. Exact spec changes proposed

Diff-style, for the spec pass that adopts #310 (no spec text changes in this PR). `-` is removed text, `+` added.

### 6.1 `CLAIM-SAFETY.md` (#310)

Section 0, "What still depends on something", item 2:
```diff
-The member counts payments below a floor p_min in `UNPROTECTED_MAX`: by default max(50,000, twice the recent level), or 150,000 without server history (4.6). Under the recommended (b′) most small payments arrive with no own route (9.6). They are held like large ones (1.5), and lost exactly in those stretches.
+Below a floor p_min (by default max(50,000, twice the recent level), or 150,000 without server history, 4.6) a payment is still accepted and released (owner, 2026-12-21: no refusals; NO-REFUSALS.md). One release at a time (C2) means at most one such payment per channel is exposed at once; it is counted in E_rel (`channel.md` 7.3 L6), shown, and alerted. Under the recommended (b′) most small payments arrive with no own route (9.6). They are held like large ones (1.5), and lost exactly in those stretches.
```

4.5, row C1:
```diff
-| **C1. A small-payment floor** p_min (9.1 item 5); below it a payment counts toward `UNPROTECTED_MAX` (L6) | Beyond the budget: in 2024–2026, payments below about 1,400 sat … | **Yes** |
+| **C1. A small-payment floor** p_min (9.1 item 5): the line the join screen discloses and backing aims at. Below it a released payment is counted in E_rel (L6) | Nothing (owner, 2026-12-21) | **Yes, as disclosure** |
```

4.5, row C3:
```diff
-| **C3. A no-tower cap.** Without acknowledgements from two counting towers, release only within `UNPROTECTED_MAX` | Larger payments for a member with no tower, unless its watcher is always on (a desktop) | **Yes** |
+| **C3. No towers: wait.** Without acknowledgements from two counting towers the release waits; at the release deadline a payment below p_min is released and counted in E_rel, one at or above p_min is failed back (D-norefuse-4) | Payments at or above p_min, only when no two towers answer before h − A, unless the watcher is always on | **Yes** |
```

6.1 step 2, the release conditions:
```diff
-   - p ≥ p_min, or p fits in L6;
+   - (no condition on p: below its protection level the payment is counted in E_rel, `channel.md` L6);
```

6.1 step 4, last bullet:
```diff
-   - If two acknowledgements do not arrive, nothing has leaked. The member does not release, retries until the **release deadline**, and then fails the payment back.
+   - If two acknowledgements do not arrive, nothing has leaked. The member does not release and retries until the **release deadline**. There, a payment below p_min is released without them and counted in E_rel; one at or above p_min is failed back (D-norefuse-4).
```

6.5, the rule:
```diff
-- **The rule.** With fewer than two counting acknowledgements the member releases only within `UNPROTECTED_MAX` (C3), unless the person has declared an always-on watcher.
+- **The rule.** With fewer than two counting acknowledgements the member waits until the release deadline, then releases a payment below p_min (counted in E_rel) and fails back one at or above it (C3), unless the person has declared an always-on watcher.
```

9.1 item 5, last bullet:
```diff
-   - A payment below p_min is not refused: it counts toward L6's `UNPROTECTED_MAX`.
+   - A payment below p_min is never refused or failed back for its size: when released it is E_rel (L6), shown, and alerted (NO-REFUSALS.md 2.4, 2.7). Backing aims at p_min's top rate (X_target, NO-REFUSALS.md 3.1).
```

9.1 item 6:
```diff
-   The estimate is the **maximum** over at least two such servers, and over the last 6 blocks the wallet has seen. If any of these is unknown, the estimate is unknown, and the member does not release (fail closed).
+   The estimate is the **maximum** over at least two such servers, and over the last 6 blocks the wallet has seen. If any of these is unknown, the estimate is unknown: p_min is then 150,000 (4.6), the own route is closed, and the release goes ahead (D-norefuse-8).
```

9.3: CS-16, CS-17 and CS-19 change expectation:
```diff
-6. **CS-16, no towers.** With one counting acknowledgement, a release above `UNPROTECTED_MAX` is refused (simulator).
-7. **CS-17, the estimate fails closed.** With one server down or run by the host, release is refused (unit).
-9. **CS-19, small payments.** A payment below p_min counts toward L6 and is refused when L6 is full (simulator).
+6. **CS-16, no towers.** With one counting acknowledgement, the release waits; at h − A a payment below p_min is released and counted in E_rel, one at or above p_min is failed back (simulator; HH-17f).
+7. **CS-17, the estimate unknown.** With one server down or run by the host, p_min is 150,000 and the release goes ahead (unit; HH-13e).
+9. **CS-19, small payments.** A payment below p_min is accepted and released whatever E_rel held before; a second waits until the first settles (simulator; HH-17a).
```

Section 11, "Still depends on something", item 2:
```diff
-2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment. These count in `UNPROTECTED_MAX`, as trimmed payments do.
+2. **On the market, for small payments only.** Below the floor p_min, a host that waits for a natural fee stretch can keep the payment: an economic floor, capped at one payment per channel at a time (C2), disclosed at join. Balance backing (default on) and the host's allowance B2 (a host term) raise that payment to p_min's protection.
```

### 6.2 `spec/channel.md`

1.2, the term:
```diff
-| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20) |
+| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20): the cap on the member's own unprotected sends (U_out, L6) and on its balance before any counting copy (L5, L9). It never refuses an incoming payment |
+| E_rel | The released, unsettled incoming payment, when below its protection level (trimmed, top rate below p_min's, or released without two counting towers): at most one per channel (C2). Counted and shown, never refused (L6) |
```

7.3, L5:
```diff
-| L5 | Until a counting copy has acknowledged a write for this channel, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | **Refuse** at commit (CH-20 (a): the wallet "refuses"); at release as L2 (revcha L-2, 2026-12-08) |
+| L5 | Until a counting copy has acknowledged a write for this channel, balance after the release ≤ `UNPROTECTED_MAX` | CH-20 (a) | **Wait** at release (L9); fail back at the release deadline. Never refused at commit: an unreleased payment is not balance (NO-REFUSALS.md 2.5) |
```

7.3, L6:
```diff
-| L6 | **One budget for unprotected value**, on each commitment: (a) trimmed pending payments, incoming and outgoing, (b) untrimmed pending payments below `htlc_safe`, and (c) L7's payments, together ≤ `UNPROTECTED_MAX`. The member also MUST NOT send an `update_add_htlc` that would exceed it | CH-25 (iv); BOLT's dust exposure | Refuse |
+| L6 | **Unprotected value, two figures.** U_out: the member's trimmed outgoing pending payments and its untrimmed outgoing ones below `htlc_safe`, ≤ `UNPROTECTED_MAX`; the member MUST NOT send an `update_add_htlc` that would exceed it. E_rel: the released, unsettled incoming payment below its protection level (1.2). E_ch = U_out + E_rel is shown to the person | CH-25 (iv); BOLT 2's dust exposure (trimmed only) | **Outgoing: not sent. Incoming: never refused; counted** |
```

7.3, L7:
```diff
-| L7 | Incoming payments whose claim needs the member's own HTLC-success count toward L6 and are shown "not protected on chain" (a) … (b) … | CH-6, CH-25, P-1 | Refuse (at commit); fail back (at release, when the estimate has risen or the package check lapsed since) |
+| L7 | Replaced by the claim ladder (CLAIM-SAFETY 5.1). A payment whose claim is below its protection level is E_rel (L6), shown "protected by its own value" | CH-25, P-1 | Counted; never refused |
```

New rows (from #310, as amended here):
```diff
+| L11 | Before release: the claim blob and seal acknowledged by two counting towers | CLAIM-SAFETY 6.1 | Wait; at the release deadline, release below p_min (E_rel) or fail back at or above it (D-norefuse-4) |
+| L12 | p ≥ p_min (or backed or covered to p_min's top rate): protected; otherwise E_rel | CLAIM-SAFETY 9.1 item 5 | Counted; never refused |
```

4.6, trimming, the fourth bullet and the ladder-profile bullet:
```diff
-Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected, and counts toward the budget of 7.3 L6.
+Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected: an outgoing one counts in U_out (7.3 L6); an incoming one, once released, is E_rel.
-A payment below it is trimmed and counts toward L6 (a);
+A payment below it is trimmed: outgoing, it counts in U_out; incoming, it is accepted, and once released it is E_rel (at most one, C2);
```

15, D9:
```diff
-| D9 | BOLT 3 trimming | Payments trimmed below `htlc_min` …, with shorter ladders for small payments and one `UNPROTECTED_MAX` budget for what no output enforces | …
+| D9 | BOLT 3 trimming; BOLT 2's dust exposure | Payments trimmed below `htlc_min` …, with shorter ladders for small payments; the member's own trimmed sends capped by `UNPROTECTED_MAX` (U_out); trimmed incoming payments accepted, at most one released at a time (E_rel) | Lightning refuses trimmed HTLCs above its dust limit; an unreleased incoming payment is the payer's money, so the member need not | …
```

7.3 rationale:
```diff
-L6 and L7 payments the member could not claim on chain
+L6 the member's own sends it could not claim on chain; E_rel the one released payment below its protection level, counted and disclosed, never refused (owner, 2026-12-21)
```

19, SIM-CH-15:
```diff
-| SIM-CH-15 | Payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe`, with the budget L6 one sat from full | Trimmed or unprotected ones counted toward L6 and the one that overflows refused |
+| SIM-CH-15 | Incoming payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe` with U_out one sat from full; and an outgoing one that would overflow U_out | Every incoming one accepted and released in turn, each E_rel while unsettled; the outgoing one not sent |
```

### 6.3 `spec/exit.md`

CH-20 (a):
```diff
-the member's wallet refuses an incoming payment, or a fee change, that would make its balance in that channel plus its pending incoming payments exceed `UNPROTECTED_MAX`
+the member's wallet releases no incoming payment, and accepts no fee change, that would make its balance in that channel exceed `UNPROTECTED_MAX`; such a payment is committed and waits (`channel.md` L5, L9)
```

CH-25 (iv):
```diff
-(iv) **One budget for unprotected value:** on each commitment, the sum of (a) its trimmed pending payments, incoming and outgoing, (b) its untrimmed but unprotected pending payments, and (c) P-1's coinless payments counted below, MUST stay at or below `UNPROTECTED_MAX`. The member's wallet (reader) MUST refuse an `update_add_htlc` and MUST NOT send one that would exceed it; the host (writer) MUST NOT offer one. So value no output can enforce is bounded by `UNPROTECTED_MAX` per channel, as option C promises
+(iv) **Unprotected value:** the member's trimmed and unprotected outgoing pending payments (U_out) MUST stay at or below `UNPROTECTED_MAX`; the member MUST NOT send an `update_add_htlc` that would exceed it. Incoming payments are never refused for being trimmed, unprotected or small; one released at a time (C2) is the bound (E_rel). So value no output can enforce is bounded by `UNPROTECTED_MAX` + `htlc_min` − 1 per channel
```

### 6.4 `CLAIM-FLOOR.md` (#355): the floor becomes disclosure and backing target

Title and section 0:
```diff
-# Claim safety: the protected floor scales with D, the factory's life and the member's backing
+# Claim safety: the protected floor scales with D, the factory's life and the member's backing (a line disclosed and aimed at, never a refusal)
```

2.4:
```diff
-- **Counted, and the budget is full: refused.** At commit the member refuses the update; at release (the floor rose, or backing was voided or no longer covered, since commit) it fails the payment back and never sends the secret.
-
-As #347 3.3 notes, a single payment between `UNPROTECTED_MAX` (at most 10,000 sat) and p_min is therefore always refused. That is the price of the floor, and the join screen says so (section 4).
+- **p < p_min: accepted, and when released, E_rel** (NO-REFUSALS.md 2.4): shown and alerted, never refused or failed back. A floor that rose, or backing voided, since commit only re-counts it.
+- **Backing target.** Backing aims at the top rate of a p_min payment: X_target(p) = ⌈210 × (p_min − 330)/152⌉ − (p − 330), within the person's cap (NO-REFUSALS.md 3.1).
```

4, the join screen: the owner's line is replaced by NO-REFUSALS.md 2.6. The detail line "a single payment from N + 1 up to X sats is refused" is removed.

7, D-claimfloor-7: **withdrawn**. The host is not told the floor and MUST NOT fail a payment for being below any member floor (D-norefuse-9).

### 6.5 `CLAIM-WAYOUT.md` (#347) and `CLAIM-FUTURE.md` (#356)

- D-wayout-1: choice (c) "opt-in" becomes **(b) on by default, to the floor**: X = min(balance on n, 4p, X_target(p), X_abs = 50,000), consent once at join echoing the cap (D-norefuse-5).
- D-wayout-9 (strict mode): **dropped** (D-norefuse-10).
- #356 3.5: "payments arriving while all S slots are in use: counted or refused as today" becomes "counted (E_rel), never refused". 3.3: "a host without the balance fails the payment upstream" becomes "offers it uncovered".

### 6.6 `payment.md` and `terms.md`

- PM-3: the invoice's receivable room is capped by capacity (L2, L2a, L4) only, never by `UNPROTECTED_MAX` (today `pay_payee.c:124-131` caps it without a copy).
- `terms.md` 4.6, term 74: the join screen shows a `payment_min_sat` above `htlc_min` plainly ("this host does not forward payments under N sats to you") (D-norefuse-11).

---

## 7. Decisions

- **D-norefuse-1** `[CRITICAL] Accept every incoming payment (owner, 2026-12-21) — position: #310 C1, channel.md L6/L7 and #355 2.4 refuse what the floor and the budget cannot cover; Lightning's dust limit refuses trimmed HTLCs only — options: (a) keep the refusals; (b) like Lightning: refuse only trimmed payments above a dust budget, accept untrimmed uneconomic ones; (c) accept every payment, trimmed included, bounded by one release at a time (C2) — choice: (c). An unreleased payment is the payer's money, so accepting costs nothing until release, and C2 keeps the exposure to one payment per channel. (b) would still refuse a newcomer's tiny payments, against the owner's words — revisit if signet shows hosts withholding small payments.`
- **D-norefuse-2** `[CRITICAL] The per-incident take grows — position: under the refusals one incident took at most UNPROTECTED_MAX (10,000 sat) of below-floor payments per channel; under D-norefuse-1 it takes one payment below the protection level, whole: up to 49,999 coinless (87,999 with the 78,000 row; 149,999 with no fee history), plus U_out (2.4). The chance does not rise; the size at stake does, for the payments that used to be refused — options: accept it, disclosed (2.6); accept with a member-side cap on a single unbacked release (a refusal again) — choice: accept, disclosed, with backing on by default (D-norefuse-5) and B2 as the host's term to shrink it — revisit with the owner, who must accept this explicitly.`
- **D-norefuse-3** `[CRITICAL] L5 becomes a wait — position: CH-20 (a) refuses at commit before any counting copy; a committed, unreleased payment is not balance — options: keep the refusal; wait at release (L9's wait extended) — choice: wait; fail back only at the release deadline. The restore bound of CH-20 and CH-OP-4 concerns balance and holds unchanged — revisit if a restore case needs pending payments counted.`
- **D-norefuse-4** `[CRITICAL] No two tower acknowledgements by the release deadline (C3, 6.1 step 4, L11) — position: today the member releases within UNPROTECTED_MAX only, which is a budget refusal; a missing tower is a safety condition, not the floor — options: (a) wait, then fail back every payment (a refusal when towers are down for h − A, about 7.7 h); (b) wait, then release every payment, counted (a large payment then depends on the phone waking within D); (c) wait, then release below p_min (counted in E_rel) and fail back at or above it — choice: (c): below p_min the payment already rests on its own value; above it, releasing without a tower makes it depend on the device. An always-on watcher releases at once. What is left is a refusal of large payments only when two independent towers are both down for about 7.7 hours — revisit with tower uptime on signet; (b) if the owner wants no exception at all.`
- **D-norefuse-5** `[CRITICAL] Backing on by default — position: #347 D-wayout-1 chose opt-in (owner Q7 (c): automatic only up to the ordinary fee; Q10: an earlier consent with the amount echoed) — options: (a) opt-in; (b) on, k = 1, X_abs = 20,000; (c) on, to the floor: X = min(balance, 4p, X_target(p), 50,000); (d) (c) at most half the balance — choice: (c), consent once at join with the cap echoed, switchable off. In the five-payment example (2024–2026 / 2017–2026) it reaches p_min's level (5.6% / 7.1%) from the fourth payment; (b) stays at 6.0% / 13.9%; (d) reaches 5.6% / 8.1% only at the fifth. The 4p cap keeps a tiny payment's burn proportional. It changes Q7 (c)'s letter (fees above the ordinary one, only after a host's close in a stretch) — revisit with the owner, and after #347 4.3 item 8's regtests.`
- **D-norefuse-6** `[OPTIONS] How backing, B2 and counting compose — options: B2 first; backing first; combined in one claim — choice: backing when the locked balance covers X_target(p); otherwise B2 if offered, a slot free and F available; otherwise uncovered and counted, never refused. Not combined in one claim (B2's 2-of-2 leaf would need host signatures over to_remote: not designed) — revisit at B2's spec pass.`
- **D-norefuse-7** `[OPTIONS] The exposure accounting — options: max(UNPROTECTED_MAX, the largest pending payment below p_min) (the simpler form); U_out + E_rel — choice: U_out + E_rel, since #310's quiet channel does not exclude pending outgoing payments at a release, so the two can coexist; L6 keeps the outgoing cap; E_rel is shown and alerted — revisit if quiescence is redefined to exclude pending outgoing payments (then max).`
- **D-norefuse-8** `[OPTIONS] The fee estimate unknown at release (#310 9.1 item 6, CE-5, CS-17) — options: fail closed (no release: a refusal); release with p_min = P_none (150,000) and the own route closed — choice: the latter. The estimate only sets p_min and the own route; the ladder starts at 0.11 sat/vB whatever it says — revisit if the estimate gains another use at release.`
- **D-norefuse-9** `[OPTIONS] The announced floor (#355 D-claimfloor-7) — options: keep it (the host fails below-floor payments at once: a refusal by proxy); keep it as information only; withdraw it — choice: withdraw. The host MUST NOT fail a payment for being below a member's floor; B2 sizes F from the member's word where a host offers it (#356 3.6) — revisit at B2's spec pass.`
- **D-norefuse-10** `[OPTIONS] Strict mode (#347 D-wayout-9) — options: keep it as an opt-in; drop it — choice: drop it for 1.0, following the owner's words; a person who wants fewer small payments can say so to the payer — revisit if users ask for it.`
- **D-norefuse-11** `[UNCLEAR] The host's own payment_min_sat (terms.md term 74) — position: a host may refuse small forwards by its own term; it is the host's policy, not the member's floor — options: forbid values above htlc_min; allow and disclose; allow silently — choice: allow and disclose at join, in plain words — revisit if hosts use it to bring the floor back.`
- **D-norefuse-12** `[UNCLEAR] C2's wait is assumed, not measured — position: τ ≈ 2 tower round trips + 1 host round trip + 3 journal syncs, 0.4 to 1.1 s on clearnet, 1.5 to 4.5 s over Tor; at most 4 deep — options: accept the estimate; measure on signet before the spec pass — choice: accept for the proposal; HH-17e measures it — revisit with signet figures, or if τ approaches hold_max_s / 4.`
- **D-norefuse-13** `[UNCLEAR] The new alert payment_at_risk — position: no spec has it — options: a new attention code; fold into payment_unsettled — choice: a new code (it fires on a different condition: estimate above the claim's top rate) — revisit at the screens review.`

The numbers taken: the hostile case **HH-17** and the switch **P6y** (`git grep` on main and every open branch, 2026-12-21: neither is used). The decision prefix **D-norefuse** is new. No journal record code, field number, signer rule id or rule-registry id is taken.

## 8. What this note did not check, and reproducing

**Not checked:**
- Any regtest of HH-17.
- C2's release time τ on real phones (D-norefuse-12).
- B2's exact sizes (#356 6).
- Backing's signer and safety-rule rows (#347 4.3 item 3).
- The end-date hold lengthening the host's window past E (#310 4.2, #355 D-claimfloor-10).
- Windows longer than 30 days in the five-payment example (the 60- and 90-day rows of #355 raise p_min to 78,000 and X_target with it).

**Reproducing.**
- Fetch mempool.space's `/api/v1/mining/blocks/fee-rates/{3y,all}` as `fr3y.json` and `frall.json`.
- Run `python3 -I tools/claimsafe/norefuse.py fr3y.json 1704067200 2024-2026` and `python3 -I tools/claimsafe/norefuse.py frall.json 1483228800 2017-2026`.
- Sections 3.2 and 5.1 are their output; the reference shares printed last match #347 3.2 (10,000 sat: 15.8% and 37.0%; 50,000: 5.6% and 7.1%).
