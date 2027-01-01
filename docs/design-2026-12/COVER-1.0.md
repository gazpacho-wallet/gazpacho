# Host cover for 1.0: sizing, theft by members, the designer, build cost

Study, 2026-12-22, job `cover10`; draft 4 with fix round 6 (the delay not assumed until MP-21, defined in 0W.5b, shows the host's replacement reaching and mined by a miner that held the member's copy; the deadline's slack corrected to 135 under (b′) and −9 under (c′)/(d′), so the delay is (b′)-only; the pin's cost on the host; the commitment B deep; a restored copy proven stale never offered; the claims lead without the delay; LH-1's checklist, 0W.10; section 16), fix round 5 (the delay's host-side rule, rule (i) of 0W.5a, with the delay not assumed until it passes review; the true exit bound, capped by E; the way out after a restore, 0W.4a; per-seat HH-C cases; section 15), fix round 4 (the hold with a way out, the delay on the host's timeout on the member's copy, rungs signed at release, cover terms per seat, the three-mode setting: section 0W and section 14) and fix round 3 (budget B counts only payments with signed rungs; the claims say a member can lose all above the top level; section 13), round 3 on the owner's new goal (section 0R and section 12; fix round 2, section 11; fix round 1, section 10). **Draft 4's main change:** the owner (2026-12-22) rejects "the host cannot profit" as the goal; the goal is that **members do not lose**. Section 0R re-derives the recommendation: capped host cover (B2 with a fixed allowance F, the allowance paying first) in 1.0 at F = 20,000, with the hold, the resend, backing and settle-later. Where it differs, 0R supersedes 0.2, 5.1 and 6.1 to 6.3. **Draft 3's change stands, amended:** the member's own commitment is a hole in today's design (0.1a), and this note asks 1.0 to close it with the hold; fix round 4 turns the absolute hold (D-cover10-26) into a hold with a way out (D-cover10-38). **SAFE lane, documents only.** It changes no spec, code or test. It adds one read-only model, `tools/cover10/model.py`, and the fee series it reads. Its subject is a rule-changing proposal on claims, signing and transaction building, and it proposes a change to merged CLAIM-SAFETY rules (D-cover10-26), so it is for review and the owner. **Nothing here is adopted.** Every choice is a D-cover10 row (section 7).

Built on tentative owner decisions (2026-12-07) and the owner's framing of 2026-12-21; to be compared with the owner's final answers.

**The owner's question (2026-12-21):** "Should we ship LSP full cover for 1.0, sized to cover up to 2023-level spikes? Critics will say small coffee payers with no bitcoin can be robbed by any thieving LSP, so the trustless claim is hollow. Did the original designer ever talk about full LSP cover? Can a user steal the cover amount if they received 0 sats? Dig into it all."

**Built on:**
- `CLAIM-FUTURE.md` (#356, merged): Proposal B2. The allowance F sits inside the payment output on the host's commitment. The host pre-signs 2-of-2 rungs. F pays only fees, and the rest is refunded to the host.
- `CLAIM-SAFETY.md` (#310): the ladder, p_min, C2, the hold (1.5), the drop and the host's cost (4.3).
- `CLAIM-WAYOUT.md` (#347, open): backing, the coin, strict mode.
- `NO-REFUSALS.md` (#359, open, `b4812289`): the gates G1 to G5, the ceiling per incident (2.5b) and D-norefuse-14 and -22.
- `LH1-STUDY.md` (#360, open): the member-only late leaf (3.1); the designer's burn on `to_local` is that study's dominated option (3.4).
- `HOST-ECONOMICS.md` (#367, open): the break-even, the forced-exit cost and the commitment floor.
- `FEE-TIMING.md` (#368, open): the four zones, the levels by year and the monitor.
- `spec/channel.md` 4.3, 4.5, 4.6, 5.1, 5.2, 7.3, 7.5; `spec/payment.md` PM-15, PW-17.
- The designer's posts, read raw (section 1).

**Marks.** **[S]** the designer's words, quoted exactly from `delvingbitcoin.org/raw/<topic>`, cited topic/post:line with line 1 the post's first line (the convention of `KNOWLEDGE-BASE.md` 10). **[C]** spec or merged note. **[B]** an open branch's note, with its PR. **[M]** measured here from public fee history (`model.py`; section 9). **[R]** our reasoning or arithmetic. **[E]** an estimate. **[A]** an assumption. **[U]** not checked first-hand. **[P]** proposed here.

---

## 0W. The hold with a way out, rungs at release, cover terms per seat (fix round 4, 2026-12-22)

**Why this section.** Both reviews ACK `d7d760b2`, and both find the same gap (rev369a Re-check 3, RC3-L1 to RC3-L3; rev369b Re-check 3, R3-M1 and R3-M2). The absolute hold of 0.1a (A) lets a host delay a member's exit until the end date, about 4,750 to 4,950 blocks at the 30-day term, with one released payment. The member has no way out. Since then the owner (2026-12-22) has decided four things:
- capped cover at F = 20,000, allowance first, in 1.0 (D-chat-15; tentative D-chat-16);
- cover limits must be terms the member can check, signed per seat, with no silent shared budget (D-chat-17);
- a wallet setting "payment without host cover": Smart (the default; accept when the member's balance can back it, otherwise return it to the sender), Always accept with a notice, or Never accept uncovered (D-chat-18).

**What this section replaces.** Where it differs, it supersedes:
- the absolute form of 0.1a (A), D-cover10-26 (now D-cover10-38);
- 0R.4's per-factory budget B, D-cover10-32 (now D-cover10-42);
- HH-C2, and the rung sizing in 0R.7 and 4.1 (now D-cover10-41).

The model is `model.py` section W [M, R; sizes E].

### 0W.0 The owner's question: is the hold a bad feature that cannot work? What was it for, and what breaks without it?

**What it is for.** On the member's own copy of the channel, the host's claim on a payment it offered is a one-signature spend that becomes valid at the payment's expiry h, one block after the copy confirms (`channel.md` 4.3, "Received payment", timeout leaf). The member's claim on that copy, its HTLC-success, carries a fixed small fee, and a member without coins has nothing to raise it with. So if the member's copy goes on chain near h or after it, the host can take the payment back for about 470 to 1,600 sat at R up to 5 (W1). By then the host has already been paid upstream. That is real profit, with no claim to outbid. The hold keeps the member's copy off chain while a released payment is unsettled. The payment then stays on the host's commitment, where the ladder and cover make keeping it a loss for the host (0.1, 0R).

**Does it work?** Yes. Both reviews walked every route and found it closed: P-1, the explicit confirm, every leave reason, crash recovery, restore, tower copies and revoked states (rev369a Re-check 2, rev369b Re-check 2 B).

**What is wrong with it.** The absolute form gives the host a lever over the member's time, and using it costs the host nothing.
- **Any released payment pulls the lever**, even a trimmed 1-sat one. The host can then hold the member's whole channel balance until the end date. The bound is the factory's `lifetime_blocks` term (`terms.md` 26: up to 52,560) plus the wind-down. That is about 4,750 to 4,950 blocks at the 30-day term.
- **The member had no way out.** The explicit confirm was its only one, and only below p_min.
- It costs time, not money: the balance stays safe throughout (rev369a Re-check 3 (1)).

**What breaks without any hold.** The 1.0 claim ("your host can't gain by keeping a payment you received") becomes false:
- P-1, the explicit confirm, every leave reason and a payer's padded h would all put the member's copy on chain;
- the host would keep p less about 1,200 to 1,600 sat (0.1a's table);
- a host could set this up on every small payment, by padding h and withholding.

**The fix: a hold with a way out.**
- The hold stays the default protection.
- Trimmed payments are exempt.
- The member may always **leave now** by publishing its own copy, with the cost shown first.
- By default the wallet waits while fees are high and leaves when they are calm. Nothing forces it.

**1.0 as planned (without the delay, option (iv) of 0W.5a):** leaving keeps the payment, less about 140 sat (the second-stage sweep), only if it starts in a calm block within a window of about 20 blocks (3 hours) after the drop; after that the member waits for the host's commitment or E, or gives the payment up. With the delay on the host's timeout on the member's copy (0W.5; **not assumed until MP-21 passes**, 0W.5b), the same would hold whenever the member leaves.

### 0W.1 The rule [P; D-cover10-38]

1. **Which payments hold.** Only an **untrimmed** released, unsettled payment holds: one with an output on the member's own copy.
   - A trimmed payment (below `htlc_min`, 2,220) is fee on every commitment (`channel.md` 4.5, 4.6). No host can gain it, so holding protects nothing (rev369a RC3-L2, rev369b R3-M2 (a)).
   - A covered 1,000-sat payment that D-cover10-33 untrims is untrimmed on the host's commitment only. F sits there only, and on the member's copy the payment stays trimmed, so it is exempt [P; D-cover10-45].
   - An unreleased payment never holds (HH-O3; rev369b R3-Nit). Otherwise a host could freeze a member with payments it never offers to settle.
2. **The default is the hold, as (A).** No trigger in `CLAIM-SAFETY.md` 1.5's table publishes the member's copy. The drop publishes the tree path to the channel output, as before.
3. **Leave now, always.** The person can choose this at any time, for any size, after a restart too, and after a restore once the copy is proven current (0W.4a). The wallet publishes the tree path and its own copy, then claims the payment with its HTLC-success. First it shows the cost of 0W.2 for that moment:
   - before h in calm: "about 140 sat";
   - after h without the delay: "you give up p sat to your host";
   - in a spike: "waits for fees to fall; can be lost if they stay high until the payment's expiry" (with the delay, once assumed: "for a day");
   - from `host_force_by(m)` (LH-1, #360 4.9b; 0W.10): also "and give up the end-date payout of X sat", where X is the payout less what the copy pays the member; one screen with both costs, consent per use.

   This replaces the explicit confirm (D-claimsafe-17) and is no longer limited to payments below p_min. The claims name it (0W.8, 0R.6).
4. **The default policy** leaves on its own only when fees are calm (0W.3). It acts on an earlier consent given at join, per the automation policy (owner, Q10: "the app acts alone only on an earlier consent with the amount or rule echoed then").
5. **A pending leave stops new releases** (rev369a RC3-L2). Once the person asks to leave, or the policy decides to:
   - the wallet releases no new incoming payment;
   - an unreleased one fails back with the reason "leaving";
   - the decision is journaled, so a restart keeps it.

   This stops a host from re-arming the hold with each new payment. [DEVIATION] D-cover10-46: it is the person's own exit, not one of #359's classes, and it is counted apart.
6. **Never forced.** No deadline, failure or timer publishes the copy. Only the person, or the policy's calm condition under the consent given at join, does.

### 0W.2 What leaving now costs for the pending payment (`model.py` W1, W1b, W2)

**How the member claims the payment on its own copy** [C: `channel.md` 4.3, 5.1, 5.3, 6.4]:
- The payment output carries p + 330.
- The member's claim is the HTLC-success through the 2-of-2 leaf: the preimage and both signatures, version 3, input nSequence 1, lock time 0. Output 0 is p, to the second-stage script; output 1 is its own 330-sat anchor.
- It becomes valid one block after the copy confirms and **never expires**.
- Before h, nobody else can spend the output. The revocation path needs a secret the member never reveals for a current state.
- From h, the host's direct timeout (`<host_htlcpubkey> CHECKSIGVERIFY 1 CSV VERIFY <h> CLTV`) races it. To replace the member's success package, the host pays its absolute fee plus 139 sat (BIP 125 rules 3 and 4).
- The second-stage output is the member's alone. It sweeps it after `W_host` (at most 144) from its own value, at a rate it chooses: about 137 vB [E].
- **There is no cover on this copy.** F sits on the host's commitment only.

**The coinless rates** (W1):

| R | The copy confirms at | The success, fee inside at R (below p_min, `CLAIM-SAFETY.md` 5.3) | The success, zero fee (from p_min, `channel.md` 5.1) | The host's cost to take p after h, below p_min / from p_min |
|---|---|---|---|---|
| 0.1 (lobby default) | 1.10 sat/vB | 1.17 | 1.10 | 491 / 469 |
| 5 | 4.75 | 4.73 | 1.10 | 1,564 / 469 |
| 20 | 15.93 | 15.65 | 1.10 | 4,849 / 469 |

**What the member keeps from the pending payment when it leaves now** (W1b; coinless, no cover):

| Payment | Calm, before h (any time with the delay); sweep at 1 / 5 sat/vB | After h, without the delay, at R = 0.1 / 5 (the host's net) | A 2024-level spike (504 sat/vB, 2024's highest 72-block level) lasting until h, without the delay | The same spike, with the delay |
|---|---|---|---|---|
| **2,220** | **2,083** / 1,535 | **0** (+1,729) / **0** (+656) | **0**: the host takes it once fees fall below 16 sat/vB (p/139) | **2,083**, unless fees stay above the success rate for 144 blocks after the copy confirms |
| 5,000 | 4,863 / 4,315 | 0 (+4,509) / 0 (+3,436) | 0 | 4,863, with the same condition |
| **20,000** | **19,863** / 19,315 | **0** (+19,509) / **0** (+18,436) | **0**: the host takes it once fees fall below 144 sat/vB | **19,863**, with the same condition |
| 49,999 | 49,862 / 49,314 | 0 (+49,508) / 0 (+48,435) | 0 | 49,862, with the same condition |

**When the payment is lost:**
- **Before h, in calm.** The member's copy and success confirm at about R (4.75 sat/vB at R = 5). The host cannot spend before h. The member keeps p less the sweep: **about 140 sat at 1 sat/vB**.
- **A rise after the copy confirms, lasting until h** (without the delay). The success cannot confirm, and at h the host takes p.
  - Measured on leaving at a calm block with 24 blocks left before h (the policy's margin, R = 5, below p_min): lost after **0.32% of 2024's calm blocks, 0.03% of 2025–2026's, and 0.06% since 2017** (W2).
  - Group averages hide swings within a day, so these are lower bounds [M, crude].
  - The host cannot cause the rise, short of buying blocks (`CLAIM-SAFETY.md` 1.5: about 9 × R × 10⁶ sat).
- **After h, without the delay: lost in any market.** At R up to 5 the host takes p for 491 to 1,564 sat (469 for a zero-fee success), which is less than any untrimmed payment. At R = 20 it costs 4,849, so smaller payments are not worth its while.
  - Leaving after h without the delay is therefore **giving the payment up**, and the screen says so.
  - Only a member with a coin (#347) can outbid, by spending up to p.
- **In a 2024-level spike.** Nothing of a coinless member's confirms: not the path (prepaid at R), not its copy, not the success.
  - Without the delay: if the spike lasts until h, the host takes p as fees fall. It acts once its 139-vB timeout costs less than p: below 16 sat/vB for 2,220, below 144 for 20,000.
  - With the delay: the copy confirms when fees fall to about R, and the success then has 144 blocks. It is lost only if fees stay above the success's rate for that whole day after the copy confirms. That happened after 0.13% of 2024's calm blocks, after 0.05% since 2017, and after none of 2025–2026's (R = 5).
- **From p_min, where the success pays zero fee.** The success confirms coinless only at about 1.1 sat/vB. On the median series it is lost after **100% of 2024's calm blocks and 28% of 2025–2026's, even with the delay** (W2).
  - Every payment from 2,220 to 49,999 is below p_min on calm days (#359 2.5b).
  - For larger payments, W3 extends the fee inside to every untrimmed payment.

**Staying instead** (the hold; the payment on the host's commitment): a covered payment loses nothing below about 76 sat/vB at F = 20,000 (0R.2). At 504 sat/vB the host can make it lose all, but only at a cost to itself above p. So a spike harms both choices. **Only leaving after h, without the delay, harms in calm.**

**The timeline under (b′)** [C: `CLAIM-SAFETY.md` 9.6; R]:
1. h is about release + 52 to 55 blocks.
2. The drop comes about 5 blocks after the release: the grace, then a failed reestablish.
3. In calm the path (d + 3 levels at nSequence 1, `exit.md` 3.1) takes about 4 to 6 blocks and the copy 1 more.
4. So without the delay, the window to leave and keep p, with 24 blocks to spare, is **about 20 blocks (3 hours) after the drop**. Under (b), or with a payer's extra blocks, it is longer.
5. With the delay there is no window: the member can leave and keep p at any time.

### 0W.3 The default wallet policy [P; D-cover10-39]

While a released, untrimmed payment is withheld past the drop's grace (the failed reestablish of `CLAIM-SAFETY.md` 1.5):

| State | The wallet does | Why |
|---|---|---|
| **#368's monitor high**: the current or trailing 72-block level, at the higher reading of the counted servers (fail closed), is above the copy's coinless rates (4.75 / 4.73 sat/vB at R = 5) | **Waits** (the hold) | The payment is protected on the host's commitment by the ladder and cover. Leaving now could not confirm, and would risk p if the rise outlasted h |
| **Calm**: both readings are at or below both rates | **Leaves**: the path, its copy, then the success | Without the delay, only while at least M_W = 24 blocks would remain before h after the copy confirms. After that it waits, since leaving would hand p over. With the delay, at any time |
| **The person asks** | Leaves, after showing the cost of 0W.2 | Allowed in every state. After h without the delay, the screen reads "Leave now and give up p sat to your host?", with consent per payment |
| A trimmed released payment, unsettled | Nothing holds. Leaving is not slowed, and the trimmed amount goes to fees | 0W.1 item 1 |
| No reading at all | Waits | Fail closed, as #368 4.1 |
| **From `host_force_by(m)`** (LH-1, #360 4.9b item 1; 0W.10) | **Never publishes the member's own copy, calm or not; no other trigger does either** (`exit.md` 6.1 `payment_on_chain`, 6.3 step 0, `CLAIM-SAFETY.md` 1.5). Never bumps or rebroadcasts a pending own copy; shows "your earlier exit is still unconfirmed; the host must settle your channel by its deadline, or the end-date payout applies". At E it publishes the payout and its child; never its copy after E | Near E, waiting is better: a late host's payout pays the whole channel, payment included. A copy published then lets a late host have it mined after E and keep its balance (#360 4.9b) |
| **A restored copy the guard proves stale** (`own_high` > n, 0W.4a) | **Never publishes it; "leave now" is not offered for it** | It is known older than the member's latest copy, so very likely revoked: publishing it loses the whole balance L |

- **Never forced.** The locked watcher never leaves on its own. The member's copy needs the member's signature when it is broadcast (`exit.md` W2), so the watcher wakes the wallet when the calm condition holds, and the policy leaves once the person unlocks it (`exit.md` W1).
- **M_W = 24** [E] is 3 times P-1's 8-block margin (M_safe + M_lag). It trades the keep-p window for the residual: at 24, 0.32% of 2024's calm leaves are lost; at 8, P-1's own figure was 0.004% to 0.37% (D-cover10-29), on a 9-block rise. [OPTIONS] D-cover10-39 gives the alternatives.

### 0W.4 The worst-case exit delay with the way out, and every route

| What the member does | **Without the delay (1.0 as planned, option (iv))** | With the delay (not assumed until MP-21 passes, 0W.5b) |
|---|---|---|
| **Gives up the payment**, or the payment is trimmed | **The host adds no delay.** The exit takes the drop's grace (about 5 blocks), then the path and the copy at the coinless rate: the wait any coinless member's own exit has (`exit.md` 5.10). The balance can be spent after `W_host` (at most 144) | The same |
| **Keeps the payment** | It leaves at the first calm block between the drop and h − 24, a window of about 20 blocks under (b′). If there is none, it waits for the host's commitment or E (about 4,750 to 4,950 blocks at the 30-day term), or gives p up. At R = 5 there was none after 78% of 2024's releases, 85% to 100% of 2017–2023's, 4.4% of 2025's and 0.6% of 2026's (W4) | **The first calm block, the host's commitment or E, whichever comes first; then up to 144 blocks for the success.** The first calm block came within the 30-day term for every release of 2025–2026, but not for 47% of 2024's and 42% to 100% of 2017–2023's (W4): there E is the bound, as before. Longest stretch above the copy's rate (on medians, which overstate it): at R = 5, **29,347 blocks (204 days) in 2024**, 80,426 since 2017, 663 in 2025–2026; at R = 20, 7,816 (54 days) in 2024; at R = 0.1, the lobby default, **no calm block at all in 2017–2024**, so there the wait is unbounded by the fee market and E caps it (W2, W4). That wait is the wait of every coinless exit, so it is not new |
| *For comparison: the absolute hold of `d7d760b2`* | Until the host's commitment, or E plus the end-date hold: about 4,750 to 4,950 blocks at the 30-day term, up to `lifetime_blocks` (52,560) plus the wind-down; with no way out | — |

**The true exit bound** (rev369b R4-M2, rev369a RC4-L1) [R; M crude]:
- **For a coinless member keeping a withheld payment:** min(the first block at or below its copy's coinless rate, plus up to 144 for the success with the delay; the host's commitment confirming, after which the ladder and cover pay; **E plus the end-date hold**, about 4,750 to 4,950 blocks at the 30-day term, up to `lifetime_blocks` (52,560) plus the wind-down, or 4,320 plus the wind-down with Q-hold (e)).
- **E is the only hard cap.** The fee market's term is not bounded: 204 days in 2024 at R = 5, and never at R = 0.1 in 2017–2024 (on medians). So in a 2024-like market the way out comes, for a coinless member, at the first calm block if that is before E, and otherwise at E: the same bound as every coinless exit, and the same as the absolute hold's in those markets.
- **What "leave now" caps.** It removes the host's part of the wait (the hold), not the fee market's: giving the payment up does not make a coinless copy confirm sooner. A member with a coin (#347) can bump its copy's anchor child and leave at once, at the market rate.
- **Without the delay** the bound is the same min(), except that the first calm block counts only inside the ~20-block window; outside it the member waits for the host or E, or gives p up.

**Every route** (rev369a RC2-L2; rev369b R2-L1) [C, R]:

| Route | Under the hold with a way out |
|---|---|
| P-1 (`CLAIM-SAFETY.md` 1.5, 5.3; D-claimsafe-24) | **Replaced by the policy.** P-1 published when the estimate was at or below R/2 with 8 blocks left. The policy publishes in calm with 24 blocks left, or at any time with the delay. A payer's padded h only lengthens the window |
| The explicit confirm (D-claimsafe-17) | **Becomes "leave now"**, for every size, with the cost shown |
| The leave reasons (`user`, `host_silent`, `close_unanswered`, `gate_failed`, `host_fault`, `round_unfinished`, channel failure, payee restart PM-16, RS-4b) | Each runs to the channel output and waits, as (A). Each offers "leave now" with the cost, and the policy applies |
| Crash recovery (`channel.md` 9.4 S4) | The release record (S4) and the new leave record are journaled before acting. A restarted wallet knows the payment is held and whether a leave is pending. A copy broadcast before the crash is followed by its success, which is journaled at every update (9.4) |
| Restore from seed and journal (`exit.md` 6.7, 12.2; CN-9, 12.3) | **The way out too, once the restored copy is proven current** (0W.4a, [OPTIONS] D-cover10-47, fix round 5): on the same device by the restore guard's new `own_high`, then every way out of 0W.1; on a new device, "leave now" as the person's choice with the risk shown. No old freeze is kept for the hold |
| Tower copies (`spec/watchtower.md` line 507) | Unchanged. Towers never hold or publish the member's copy, and keep the rungs for the host's commitment |
| The locked watcher | It cannot publish the member's copy (it needs the member's signature at broadcast). It publishes the drop and the penalties, and wakes the wallet when the calm condition holds |
| Revoked states (CN-8, S2) | Unchanged. The member never broadcasts a revoked copy |
| The host's commitment confirming first | The claim then runs there (the ladder and cover). Leaving never removes that path |
| An unreleased payment | Never holds. On the member's copy it times out to the host, and the payer is refunded (HH-O3) |
| From `host_force_by(m)` (LH-1, #360 4.9b; 0W.10) | No trigger publishes the member's own copy; "leave now" stays, its screen adding the end-date payout given up. A pending own copy is never bumped or rebroadcast; the host must confirm its own commitment over it by its deadline (H6, at its cost). At E the payout. With LH-1's shift the end-date figures above (about 4,750 to 4,950 blocks) grow by the shift (206 blocks at the default) |
| A host that replaces a leaving member's copy of a **released** payment with its own commitment | Allowed by relay rules, not by rule (i) (which covers only payments the host holds no secret for). It only moves the claim to the host's commitment, where the ladder and cover pay and an uncovered payment is claimed at conf + D (CE-1); the host's package cannot confirm more slowly than the copy it replaces, since package RBF needs a higher package rate |

### 0W.4a After a restore: the way out too [P; [OPTIONS] D-cover10-47] (fix round 5; rev369a RC4-L2, rev369b R4-L1)

**The problem.** `channel.md` CN-9 and `exit.md` 6.7 forbid a restored wallet from broadcasting a commitment from before the restore, because the restored copy may be revoked, and a revoked copy loses the whole channel balance to the host's penalty. Fix round 4 kept that, so a restored member with a released, withheld payment had the old freeze: no way out until the host's commitment or E. The way out needs **proof that the restored copy is current**.

**The proof, on the same device** (the app's data lost or rolled back, the device kept):
- The restore guard (`safety-rule.md` R6), which lives outside the journal where a restore never overwrites it, gains per channel **`own_high`**: the number of the member's latest completed own copy. It is written in the same save batch as the S1 record that completes that copy (`channel.md` 9.4), so before the member can revoke the copy before it.
- **A restored copy n is current exactly when the guard is the device's own file (as `exit.md` 6.7 item 3) and n = `own_high`.** A later copy would have raised `own_high` in the same batch before copy n could be revoked.
- **A restored copy the guard proves stale (`own_high` > n)** (fix round 6; rev369a RC5-L4) [P; D-cover10-50]. The wallet knows copy n is older than its latest, so it is very likely revoked, and publishing it would lose the whole channel balance L to the host's penalty. Then:
  - "leave now" is **not offered** for that channel, and no policy, trigger or timer publishes copy n;
  - the screen says why: "Your backup is older than your last channel update. Publishing it would lose your whole channel balance (L sat). Your wallet waits for your host to close the channel, or for the end date." It offers what `exit.md` 6.7 item 2 allows: `close_request` to the host;
  - the channel's state is the restore limit of 6.7 (the host's commitment or E), which pays the held payment through the ladder and cover, or at E;
  - the "may be older" text and choice of the new-device case below are **never** shown for it: that text is only for the case where nothing proves the copy current or stale.
  - A guard with `own_high` < n (the guard older than the journal) is a guard fault: the wallet raises an attention code and treats the channel as on a new device (the person's choice below), never as proven.
- With the proof, every way out of 0W.1 applies to that channel: "leave now" with the cost of 0W.2, the policy of 0W.3, the delay if it is built. The wallet still sends only `close_request` to the host (6.7 item 2), never `channel_reestablish`. It completes the journal's copy at broadcast with what the journal holds (`exit.md` 6.6: the member never holds a final signature on its own copy before broadcast; rev369b R5-L4). [UNCLEAR] D-cover10-47: whether W2's completion at broadcast is allowed for a restored copy under C12 (it signs only copy n = `own_high`, never an earlier epoch); to settle at the spec pass, and HH-W9 (a) depends on it.
- Cost [E]: one u64 per channel in the guard (format 4, a vector), the check, and HH-W9. About 100 to 200 lines, inside CE-3.

**On a new device** (no device guard: a restore from an export or a folder):
- Nothing the wallet holds can prove the copy current, for any channel, held payment or not. This is the restore limit of `exit.md` 6.7 for every channel (it waits for the host's commitment or E), not a lever the hold adds.
- **The way out is still offered, as the person's choice, only where no guard exists** (`exit.md` 6.7 item 4's `restored_commitment_choice`, extended to "leave now"; never where the guard proves the copy stale, above): "Your backup may be older than your last payment. If it is, leaving now loses your whole channel balance (L sat). If it is not, leaving costs about 140 sat of the pending payment." Never by the policy, never automatic.
- After 1.0 [OPTIONS]: each tower backup blob (`watchtower.md` 2.4) also carries the member's latest copy and its number, and the member revokes copy n only after one tower has acknowledged a blob carrying copy n + 1. The merged highest copy is then current if one acknowledging tower answers honestly, the same assumption 6.7 item 3 states. It costs a tower round trip before every revocation.

**Choice:** the same-device proof in 1.0; a copy the guard proves stale never offered; on a new device the person's choice with the risk shown; tower copies after 1.0. HH-W9 tests all three.

### 0W.5 The delay on the host's timeout on the member's copy (proposed; not assumed until MP-21 passes, 0W.5b) [P; D-cover10-40, -48, -49]

**The two forms:**
- **(i) CSV, recommended.** On the **member's** commitment only, the received-payment timeout leaf becomes `<remote_htlcpubkey> OP_CHECKSIGVERIFY <D> OP_CHECKSEQUENCEVERIFY OP_VERIFY <cltv_expiry> OP_CHECKLOCKTIMEVERIFY`, with D = 144, the same D as CE-1. The host's direct spend is then valid at max(h, conf + D).
  - Nothing is pre-signed and nothing new is signed, so the tower blob is unchanged.
  - The script grows by 2 bytes (the push of 144 instead of `OP_1`).
  - On the **host's** commitment, the same script template carries the member's own outgoing payments, and their timeout is the member's. That leaf keeps `1 CSV`, so the member's own refunds are not delayed.
- **(ii) A second-stage host timeout** (0.1a (B)). A 2-of-2 leaf, with the member pre-signing the host's HTLC-timeout with nSequence D. It adds a signature in every update and a larger blob: 2,000 to 3,500 lines. It is the same delay at about five times the cost.

**The spec change for (i)** [E]:
- `channel.md`: 4.3 (one leaf, member's commitment only); 15 (a new departure row); 18 (the V-CH-4 and V-CH-5 vectors regenerated for the member's commitment).
- `CLAIM-SAFETY.md`: 1.5 (the own route's window no longer gates a claim); 5.3; 9.1 item 10 (L8's M_safe + M_lag test becomes moot).
- `exit.md` 6.1 (the leave flows).
- Code: the script builder (one constant), the host's direct-timeout builder (nSequence D) and its watcher's timing, vectors and tests.
- **The host's fee escalation** (rev369b R4-L5): rule (i) of 0W.5a. `payment.md` PM-13's outgoing side and `CLAIM-SAFETY.md` 9.1 (CE-1) gain the confirmation deadline T_conf; the host's on-chain engine counts a commitment only once confirmed, and replaces a member copy by a one-parent-one-child package. Regtests HH-W11 to HH-W13.
- **About 450 to 1,100 lines** [E] (300 to 800 for the script, 150 to 300 for the host's escalation and its regtests), inside the gates' CE-3 piece, which already opens these files for the hold.

**Compared with BOLT 3** [S: BOLT 3 "Received HTLC Outputs", as quoted in 0.1a]:
- BOLT 3's timeout branch is the offerer's direct spend after `cltv_expiry`, with `1 OP_CHECKSEQUENCEVERIFY` under `option_anchors`.
- BOLT has no such delay. Its payee goes on chain before the expiry and bumps its claim with its own coins.
- So the delay is ours: a **[DEVIATION] D-cover10-40** from BOLT 3 and simple taproot channels. It mirrors CE-1, the host's HTLC-timeout at conf + D on its own commitment, so both copies give the member the same D blocks.

**Revocation and the penalties.** Unaffected:
- The payment output's revocation spend is the key path (`revocation_pubkey`).
- The host's penalty against a revoked member copy (10.4) stays immediate.
- Towers hold nothing of the member's copy.
- The member's HTLC-success, its second-stage output and the target-2 penalties (on the host's revoked HTLC transactions) do not change, and neither does the 10.3a ladder.

**The host's upstream timing** [R; fix round 5 replaces fix round 4's one rule, which both re-checks found incomplete (rev369a RC4-M1, rev369b R4-M1)]:
- For a **released** payment the delay cannot hurt the host: it holds the secret and has been paid upstream.
- For an **unreleased** payment held by a member that knows the secret (it paid itself, or colludes with the payer), the host must learn the secret, or time the payment out, before its upstream payment expires at h_in = h + `fwd_delta`.
- On a commitment confirmed at t, the host's timeout is valid at max(h, t + D), and the member can claim with the secret until then. If it does, the host then needs U = 54 blocks (the tree path 46 + `M_host` 8, `payment.md` PM-12's reasoning) to claim upstream. So **some commitment carrying the payment must confirm by T_conf = h + `fwd_delta` − D − U**: h + 144 under (b′), h + 0 under (c′) and (d′) (`model.py` W5). The slack the host has is in 0W.5b: **135 under (b′) and −9 under (c′) and (d′)** in the binding shape, so the delay is allowed with (b′) only (D-cover10-49).
- CE-1 already needs this on the host's own commitment, and the host controls that commitment's fee. The member's copy is different: **the member decides when it is broadcast, at what fee, and whether it goes to a miner privately, and the host has no anchor on it** (`channel.md` 4.4, D6). With today's `1 CSV`, a member copy confirming after T_conf leaves a race the host can still win; with `D CSV` it is a certain loss of p (up to 141,930 if covered).
- **Fix round 4's single rule ("the host computes its CE-1 deadline from whichever commitment confirms") is therefore not enough.** 0W.5a gives the rule that is.
- An unreleased payment the member fails back is unaffected: the host fails upstream only after the removal is irrevocably committed, and from then on a member copy carrying the payment is revoked (BOLT 2; the penalty applies).

**LH-1** (#360, head `b083d3d9`). Not independent near E: see #360 4.9b and this note's 0W.10. From `host_force_by(m)` no trigger publishes the member's copy, "leave now" shows the end-date payout given up, and a pending own copy is never bumped; the host's H6 duty to confirm its own commitment over a pending copy is the same replacement as rule (i) (0W.5a), under LH-1's deadline instead of T_conf.

**I-2** (#361, `payment.md` PM-2 and D-claim2-7: `c` = L8a + `FINAL_SLACK`, with `FINAL_SLACK` = A = 6; 58 at T1-4, 66 at 9.6's tree window of about 46; `CLAIM-SAFETY.md` 9.6's merged (b′) has `c` = 52 at that window). Unchanged by the delay: it decides the release window, and the hold stays the default. But the payment's offer time sets when the host can start its path, so the deadline's slack depends on which `c` is built (0W.5b). With the delay, the own route's window (M_safe + M_lag) no longer gates anything. A claim on the member's copy has D blocks after the copy confirms, whatever h is.

**What the delay buys:**
- Leaving costs only the sweep in calm, at any time.
- The payment is lost only if fees stay above the copy's coinless success rate for 144 blocks after the copy confirms (W2: 0.13% of 2024's calm blocks, 0.05% since 2017, none in 2025–2026; R = 5, below p_min).
- It also closes most of RC1-H1's hole for every way a copy can reach the chain, an overriding or tampered wallet included: the host's 9-block window becomes 144.
- Without it, leaving after h gives the payment up. The host keeps the lever "wait until E or lose p" whenever it withholds into about 8 hours of high fees.

**With it: the fee inside for every untrimmed payment** [P; part of D-cover10-40]. From p_min the success pays zero fee and needs about 1 sat/vB within the 144 blocks: lost after 100% of 2024's calm blocks and 28% of 2025–2026's (W2).
- `CLAIM-SAFETY.md` 5.3's host-funded fee inside at R (219 × R, D-claimsafe-3) applies today below p_min only.
- Extending it to every untrimmed payment costs the host 219 × R locked per pending payment (1,095 at R = 5).
- It is one rule, consistent with register row 193 ("the host pre-pays R").

**Recommendation: proposed for 1.0 with rule (i) of 0W.5a and the (b′) hint only (D-cover10-49), but not assumed until MP-21 passes (0W.5b)** (owner assumption 4, 2026-12-22, given to this job with fix round 5 and not yet in `owner-decisions-2026-12.md`: "the hold has a way out; the delay is NOT assumed until its host-safety rule passes review"). If built, the CSV form with D = 144 inside CE-3, plus the fee inside for every untrimmed payment, is **its own commit after the way out**, so that dropping it touches nothing else.
- It is small, it makes "leave now" nearly free in calm, and it ends the host's lever over the member's time, except for spikes longer than the factory's life, which stall every coinless exit anyway (0W.4).
- **The risks:** it departs from simple taproot channels' scripts (the vectors change), and its host-side rule (0W.5a) is new. Two reviews are needed (SAFE).
- **Until MP-21 passes:** 1.0 is planned, built and claimed as (iv), the way out without the delay (Q-hold (b)). Every figure in this note is given both ways, (iv) first.

### 0W.5a The delay's host-side rule: four options compared, (i) chosen [P; [CRITICAL] D-cover10-48]

**Why a rule is needed** (rev369a RC4-M1, rev369b R4-M1; 0W.5 "The host's upstream timing"). A member that pays itself through the host holds the payment unreleased and knows the secret. It puts its copy in mempools at a low fee with a pinning child, or gives it to a miner privately, so that the copy confirms after T_conf. The host's timeout is then valid only at t + 144, after its upstream payment has expired and been refunded, and the member claims with the secret.

**The four options** [R; `model.py` W4, W5]:

| | (i) Replace by deadline | (ii) A host anchor on the member's copy | (iii) The host's upstream margin + 144 | (iv) No delay in 1.0 |
|---|---|---|---|---|
| **What it is** | The host counts a commitment only once confirmed. From `go_on_chain_by(h)` it publishes **its own** commitment as a one-parent-one-child package and replaces any unconfirmed member copy, escalating so that a commitment confirms by T_conf | A second, host-keyed anchor output on the member's copy, so the host can fee-bump (CPFP) the member's copy itself | The route hint grows by D for member-bound payments: `fwd_delta` 342 → 486 under (b′), 198 → 342 under (c′), so T_conf moves 144 blocks later | The host's timeout on the member's copy keeps `1 CSV` |
| **Does it close the gap?** | **Yes**, down to the residual below, which is CE-1's own | Yes, the same way as (i), at the same fee: a TRUC parent has one child, so the host's child must evict the member's by the same replacement rules | **No, alone.** A member copy can be pinned or held private past the later deadline just as well, so (iii) still needs (i); it only adds 144 blocks of slack | Yes: there is no delay |
| **What changes** | The host's fee engine only (`payment.md` PM-13, CE-1). No script, vector, message or member-side change | `channel.md` 4.4 and D6, both copies' txids and every V-CH vector; +330 sat (or a keyed P2A) on every member copy; a member's commitment then carries a host-spendable output | Every member-bound payment, since the host cannot know at the invoice which will be covered: payers lock 144 more blocks. The last two hops 394 → 538 (3.7 days) under (b′); an LDK payer (cap 1,008) has 470 blocks left, about 3 hops at Eclair's 144 instead of 4 (`CLAIM-SAFETY.md` 9.6). `c` (I-2, #361: L8a + `FINAL_SLACK`) and the host's patience after the offer (#361 D-claim2-7: 15 blocks from an honest offer, 6 at the least expiry) are unchanged: they are set on the member's side by h. The host cannot instead take the 144 from its own schedule: it would have to force the member 144 blocks earlier, before the payment is even offered | Nothing |
| **Cost to the member** | None | Its copy is bigger, and the host can make it confirm when the host chooses | Its invoices are harder to pay (above) | **Without the delay, keeping p needs a calm block in the ~20 blocks between the drop and h − 24** (0W.2). At R = 5 a withheld payment had no such block after **100% of 2017's releases, 99% of 2018–2020's and 2023's, 85% of 2021's, 87% of 2022's, 78% of 2024's, 4.4% of 2025's and 0.6% of 2026's** (W4). Then the member waits for the host or E, or gives p up. With the delay it keeps p at the first calm block |
| **Cost to the host** | Its own fee at the market, plus, against a pin, the pinning package's fee, which the attacker never pays once replaced (W5: at most (copy + 1,000 vB) × the pin's rate + the incremental fee; grief bound below) | As (i) | None in fees | None |
| **Size** [E] | 150 to 300 lines, plus regtests | 800 to 1,500 lines and new vectors | Constants and invoice vectors; 50 to 150 lines | 0 |

**The rule (i), in full** [P; for `payment.md` PM-13 and CE-1 at the spec pass; fix round 6 adds the hint, the depth, the relay and the fallback]:
1. **The deadline, and the hint.** For every payment it offered to a member and holds no secret for, the host computes T_conf = h + `fwd_delta` − D − U (U = (n(payer) + 1)·A + (B − 1) + `M_host`; h + 144 under (b′), h + 0 under (c′) and (d′)). **The delay is allowed only with the (b′) hint** (D-cover10-49, 0W.5b): under (c′) and (d′) the slack is negative, and the host's timeout on the member's copy keeps `1 CSV`.
2. **Only a commitment confirmed B deep counts** (fix round 6; rev369a RC5-L3, rev369b R5-L2). The host's commitment must be first confirmed by T_conf − (B − 1), B = 3, the reorg allowance `exit.md` 4.4's floor already counts. A member copy seen in a mempool, or not seen at all, satisfies nothing. If a reorg removes a counted commitment, the host resumes items 3 and 4 at once. A reorg deeper than B − 1 blocks is in the residual (D-cover10-48), as for every (B − 1) floor in `exit.md`.
3. **The host publishes its own commitment, as today, at its PM-13 date** (unchanged; never before the payment is offered and its patience has run, 0W.5b), as a one-parent-one-child package: the commitment (version 3, TRUC) and its P2A child. Its node relays the package to its peers. Where a node, the host's or a miner's, holds a member copy that spends the same channel output, the package replaces it by **package RBF**, which is Bitcoin Core relay policy, not BIP 431 (BIP 431 defines TRUC only; rev369b R5-N1). The rules, from the Bitcoin Core 28.0 source, are in 0W.5b.
4. **It escalates** each block so that a commitment confirms B deep by T_conf, up to p plus its normal fee. It re-sends to every peer after every block in which a conflicting member copy reappears.
5. **The fallback** (rev369b R5-M1). If no commitment has confirmed within 3 blocks of its first broadcast while its package rate is at or above the rate of the last block's lowest included package, the host also submits the package directly to miners or pools that accept direct submission [U: which do, and on what terms; at the spec pass].
6. **It never fails the payment upstream** before its timeout on the confirmed commitment has confirmed (as today).

**The relay policy rule (i) assumes** [A; part of D-cover10-48]: the host's node and the miners that hold a member copy run Bitcoin Core 28.0 or later (TRUC, one-parent-one-child package relay over p2p, and package RBF), or a policy that accepts the same package. Miners on older versions or other policies are in the residual. MP-21 runs on the oldest version the host supports and on the current one.

**The two copies conflict, and which one wins** [R]:
- Both the member's copy and the host's commitment spend **the same channel output** (the leaf's 2-of-2), so exactly one confirms. Revoked copies of either side spend it too (CN-1b, `exit.md` 6.7); that is harmless: a revoked member copy that confirms is penalised in full, and cycling through one only raises the fee of whatever holds the slot (rev369a RC5 Nit). While the member copy is unconfirmed nothing else can spend it in mempools (each other output carries a relative lock or, for a current state, needs a key the host lacks; the anchor is the member's, D6), so the member's package is its copy plus at most one child of at most 1,000 vB (TRUC).
- **In mempools**, the host's package replaces the member's when its package rate is higher and its absolute fee exceeds the member package's by the incremental relay fee over its own size (rules 3 and 4, as package RBF applies them, 0W.5b). The member can re-replace only by paying more, which makes its own copy confirm sooner.
- **Replacement cycling** (`exit.md` 5.4's class) does not remove the member's copy: the copy's only input is the channel output, so the member can evict its child but never its copy. What is left is a copy at R, which either confirms (before T_conf: safe) or is replaced again.
- **On chain**, the first one mined wins. A member copy confirmed at t ≤ T_conf gives the host its timeout at t + 144 ≤ h_in − U: safe. The host's commitment confirmed B deep by T_conf: CE-1 as today.
- **A pin's price, and who pays it** (fix round 6; rev369a RC5-L1, rev369b R5-L1; W5). Only a mined transaction pays its fee. A pin that the host replaces is never mined, so **the attacker pays nothing**; it pays its pin's fee, a × (copy + child) (4,960 sat at a = 4 with a 240-vB copy and a 1,000-vB child), only if the pin is mined, and then it is mined before T_conf and the host is safe. **The host pays** its replacement: at most max(380·r, a·1,240 + 380) sat (its commitment and P2A child are 380 vB), capped by item 4 at p plus its normal fee. **The host's grief bound per seat-channel:** min(p, 1,240·a + 380) + 380·r. It is once per seat-channel (the attack publishes the member's copy, which closes the channel) and costs the attacker its joining fee, its routing fees and its channel. 0W.7 states it beside the disclosed worst case.

**The residual, [CRITICAL] D-cover10-48, in Q-hold (a).** The host loses p (up to 141,930 if covered) only if no commitment confirms B deep by T_conf: its node is eclipsed or partitioned; miners hold the member's copy and do not accept its package (an older or different relay policy, or a private copy); a reorg deeper than B − 1; or it fails to escalate. Without the delay these are **CE-1's own residual on the host's commitment**, and PM-13's today; the delay turns today's race after T_conf into a certain loss, so MP-21 must show the replacement reaching miners. The slack is in 0W.5b: in the binding shape 133 blocks under (b′) at depth B, and negative under (c′) and (d′), which is why the delay is (b′)-only.

**Choice for 1.0: (i), if the delay is built.** It closes the gap with a rule the host's engine needs for CE-1 anyway, and changes no script, message or member-side rule beyond the delay itself. Its cost is the host's own fees, and against a pin the replacement above, which the host does not get back (the grief bound). (ii) costs more for the same fee rules. (iii) does not close the gap alone and costs every payer a day of lock. **(iv) is 1.0's plan until MP-21 passes**: it is safe for the host, but in a 2017–2024-like market it gives a withheld member no window to keep p most of the time (above).

**Does (i) let the delay be assumed?** **No: not until MP-21 passes** (0W.5b). Owner assumption 4 holds: the delay is not assumed until rule (i) passes two reviews at the spec pass and MP-21 (HH-W11 to HH-W13 in CI regtest) passes. Until then 1.0's plan, figures and claims are those of (iv); the way out does not depend on the delay. Once both pass, the delay can be assumed with the (b′) hint: (i) is the only host-side rule it needs.

**The tests owed** (6.4; all in MP-21, regtest in CI; failing first where marked):
- **HH-W11, the replacement reaches miners** (rewritten in fix round 6; rev369b R5-M1, rev369a RC5-L2). Fails without rule (i)'s step 3. Two regtest nodes, A (the miner that holds the member's copy) and B (the host's node), connected only by p2p (`addnode`, no RPC from the host to A); a third node M for the member, connected only to A. An unreleased self-paid payment under (b′), with the delay. At h the member's copy and a 1,000-vB TRUC child at 1 sat/vB below the market are submitted on M and are in A's mempool; B has never seen them. The host submits its package on B only.
  - Run (a): A's mempool replaces the member's copy by the host's package, received by p2p one-parent-one-child relay; **the block mined on A** contains the host's commitment; it is B deep by T_conf; the host's timeout confirms at conf + 144; the member's success never confirms; the host's upstream timeout or claim completes before h_in; every amount asserted; the host's spend at most the grief bound (above).
  - Run (b): the same with A started first from M's copy and B mining instead: B's block contains the host's package and A drops the copy on the block.
  - Run (c): A on the oldest Bitcoin Core version the host supports (28.0 at least), B on the current one: as run (a).
  - Run (d), the fallback: A with p2p package relay disabled or the package not received within 3 blocks: the host's step 5 submits the package to A directly; A's block contains it.
- **HH-W12**: the member's copy given to a miner privately (`generateblock` with the copy). Run (a): mined at T_conf − 1 while the host's package is public: the host's timeout is valid at t + 144 ≤ h_in − U; if the member's success confirms first, the host learns the secret and claims upstream before h_in. Run (b), the documented residual: the host's package withheld from every miner until T_conf + 1 (simulating an eclipse), the copy mined then: the member's success confirms; the host loses p, asserted to the satoshi. **Run (c)** (fix round 6; rev369b R5-M2): the payment offered at the least expiry under (b′), the host starting at its patience, and a 46-block path: its commitment is B deep by T_conf. **Run (d)** (fix round 6; reorgs): the host's commitment confirmed at T_conf − B, then `invalidateblock` on that block and the member's private copy mined instead: the host resumes and its package wins within the slack; and the same with a reorg of B blocks at T_conf, asserted as the residual.
- **HH-W13**: the replacement against cycling: the member evicts its child, re-pins, and re-broadcasts after each host replacement, for 20 blocks, through A as in HH-W11. The host re-sends after every block, its spend stays within the grief bound, the attacker's own spend is zero unless its copy is mined, and a commitment confirms B deep by T_conf.

### 0W.5b The deadline's slack, and MP-21 (fix round 6; rev369b R5-M1, R5-M2; rev369a RC5-L2, RC5-L6) [P; D-cover10-48, -49]

**The slack, corrected** (`model.py` W5) [R]. Fix round 5 computed the slack as if the host could start at `go_on_chain_by(h)` = h − 54 (152 under (b′), 8 under (c′) and (d′)). The host cannot start before the payment is offered, nor before its patience after the offer has run. So the host starts at max(h − 54, the offer + its patience); its path takes up to 46 blocks; the slack is T_conf less the end of that path.

| Shape | The host starts | (b′) | (b′), B deep | (c′), (d′) | (c′), (d′), B deep |
|---|---|---|---|---|---|
| I-2 as built (#361, `c` = L8a + A): honest offer at h − 69; the host's date h − 54 is 15 after it (D-claim2-7) | h − 54 | 152 | 150 | 8 | 6 |
| I-2 as built, the least expiry the host forwards (offer at h − 60; its date 6 after) | h − 54 | 152 | 150 | 8 | 6 |
| `CLAIM-SAFETY.md` 9.6's merged (b′), `c` = 52: offer at h − 52, the host waits A = 6 | h − 46 | 144 | 142 | 0 | −2 |
| **The same, the host waits 15** (D-claim2-7's patience from an honest offer): **the binding row** (rev369b R5-M2) | **h − 37** | **135** | **133** | **−9** | **−11** |
| The same, the host waits 30 (D-claim2-7's largest option) | h − 22 | 120 | 118 | −24 | −26 |

- **The patience's source.** "The 15-block patience" of fix round 5 is #361's D-claim2-7 ([CRITICAL] there): on a real factory the host forces a member 15 blocks after an honest offer, 6 at the least expiry. Under I-2 as built that patience is not a free constant: `c` = L8a + `FINAL_SLACK` puts the offer at least A blocks before the host's date, so the host's date is h − 54 in every case and the slack is fix round 5's 152 and 8. Under 9.6's merged `c` = 52 the offer comes after h − 54, so any patience comes off the slack. Which `c` is built is #361's to settle; this note takes the binding row.
- **What a negative slack means.** Under (c′) and (d′) with `c` = 52 and a 15-block wait, a host that starts at the first block it may and confirms its commitment along the worst-case path still confirms 9 blocks after T_conf (11 at depth B). A self-paying member needs no pin and no private miner: it holds its copy back and publishes it after T_conf, or simply lets the host's commitment confirm late. With `D CSV` the host's timeout comes after its upstream payment has expired, and the member claims with the secret: a certain loss of p, by design, not a residual. The same arithmetic is CE-1's on the host's own commitment, which already carries D: in that shape CE-1 is also late, delay or not. That is a finding for `CLAIM-SAFETY.md` 9.6 and #361 (I-2 as built gives 8), recorded as [UNCLEAR] D-cover10-49 (c).
- **The choice** [P; D-cover10-49]: **the delay is allowed only with the (b′) hint**, where every shape keeps at least 118 blocks of slack at depth B (133 in the binding row). With (c′) or (d′) the member's copy keeps `1 CSV` (option (iv)). Options rejected: forbidding (c′) and (d′) outright (they are the host's own choice and are safe without the delay, as far as this note can tell); adding the patience to the hint (it is (iii) in part, and costs every payer).

**MP-21: the gate that lets the delay be assumed** [P; defined here; no MP-21 exists elsewhere in the repository or the reference documents (rev369a RC5-L6, rev369b R5-L3)]:
- **What.** A regtest suite in CI: HH-W10 (the delay's vectors and script), HH-W11 runs (a) to (d), HH-W12 runs (a) to (d) and HH-W13, all at the (b′) hint, on the program's own host engine and member wallet with real Bitcoin Core nodes (multi-node, connected only by p2p, as HH-W11 describes).
- **Pass rule.** Every run passes with every amount asserted to the satoshi, on two node versions: the oldest Bitcoin Core the host supports (at least 28.0) and the current release. In HH-W11 (a) and (c) the host's commitment must be **in a block mined by node A**, which received it only over p2p. Failing first: HH-W11 (a) must fail with rule (i)'s step 3 disabled. HH-W12 (b) and the deep-reorg case of (d) must show the documented loss. No run may be loosened or skipped to pass; a flaky run counts as a failure.
- **Where it runs.** CI on GitHub's runners (the regtests need `bitcoind`; none runs on the build machine), as a required job of the delay's own commit, and in the merge queue's full suite.
- **What it decides.** Until MP-21 passes and rule (i) passes two reviews at the spec pass, the delay is **not assumed**: 1.0 is planned, built and claimed as option (iv). If it fails, the delay's commit is dropped, which touches nothing else (0W.5).

**The relay rules MP-21 relies on, from the Bitcoin Core 28.0 source** [C: tag v28.0, read for this round; U where marked]:
- **TRUC** (BIP 431; Core #28948, #29306, #29873): `src/policy/truc_policy.h`: `TRUC_VERSION` 3, `TRUC_ANCESTOR_LIMIT` 2, `TRUC_DESCENDANT_LIMIT` 2, `TRUC_MAX_VSIZE` 10,000, `TRUC_CHILD_MAX_VSIZE` 1,000; checked by `SingleTRUCChecks` and `PackageTRUCChecks`. So the member's package is its copy plus one child of at most 1,000 vB.
- **Rules 3 and 4** (absolute fee; the incremental relay fee over the replacement's size): `src/policy/rbf.cpp` `PaysForRBF` ("less fees than conflicting txs"; "not enough additional fees to relay"); at most `MAX_REPLACEMENT_CANDIDATES` = 100 evicted (`GetEntriesForConflicts`); the feerate-diagram check `ImprovesFeerateDiagram`.
- **Package RBF** (Core #28984): `src/validation.cpp` `MemPoolAccept::PackageMempoolChecks`, called from `AcceptMultipleTransactions`: the package must be one parent and one child ("package RBF failed: package must be 1-parent-1-child"), with no mempool ancestors, the replacement-candidate limit unchanged, "insufficient anti-DoS fees", and the package feerate above the parent's. The release notes limit it to conflicts with clusters of size 2 or less [U: where the code checks that; the member's copy and its child are such a cluster].
- **One-parent-one-child relay over p2p** (Core #28970): `src/net_processing.cpp`: a transaction rejected as `TX_RECONSIDERABLE` is kept in `RecentRejectsReconsiderableFilter()`; when its child arrives, `Find1P1CPackage` pairs them and calls `ProcessNewPackage`, which runs the same `AcceptPackage` → `AcceptMultipleTransactions` → `PackageMempoolChecks` path. So package RBF applies to packages relayed over p2p. [U: whether a parent that fails a replacement on fees alone is classed `TX_RECONSIDERABLE`, so that its child triggers the package path; this is exactly what HH-W11 (a) and (c) show or refute.]

### 0W.6 Rungs signed at release (rev369b R3-M1) [P; D-cover10-41]

- **The host signs a covered payment's rungs at release, not when the payment is added.** Before the member sends `update_fulfill_htlc`, the host sends its signatures for every rung of the claim on the one host commitment that carries the payment at that moment. L9 makes that commitment unique: the payment is irrevocably committed and the previous host commitment is revoked (`CLAIM-SAFETY.md` 6.7, one ladder for one host commitment). This needs a new message.
  - The member checks every rung signature against the rungs it built itself (G2, extended).
  - The tower's claim blob carries them (G3).
  - They are journaled in the S4 batch with the release record.
  - The message type and the journal record are numbered at the spec pass, after a `git grep` of main and every open branch.
- **When the host's commitment is co-signed, the member checks F only:** the covered output p + 330 + F, the timeout p + F and the 2-of-2 success leaf. No rung signature travels with `commitment_signed`.
- **An unreleased covered payment has no valid rung.** On a confirmed host commitment its 2-of-2 success leaf has no host signature, so no member can burn its F. The host's timeout then takes p + F at max(h, conf + D) (new HH-C15).
- **The sizes.** 19 host rung signatures (2,220 sat at F = 20,000), about 1.2 kB **per release**, not per update (0R.7 and 4.1 are corrected).
- **Fixed in every place that said otherwise:** HH-C2 (6.4), 0R.7's spec row, and 4.1's ladder row.

### 0W.7 Cover terms per seat, the wallet's check before release, and the three-mode setting [P; D-cover10-42 to -44]

**Per-seat terms only** (D-chat-17). They are co-signed at creation in the factory's terms and shown on the join screen; their numbers are taken at the spec pass. Each one the member can check alone from its own journal:

| Term | Default for 1.0 | The member's check |
|---|---|---|
| F | 20,000 | The covered output carries p + 330 + F, and the timeout returns p + F (at co-signing) |
| S | 1 covered payment with signed rungs, not yet settled, per seat | G1 already releases one payment at a time |
| N_s: covered only after N settled incoming payments of this seat | **0** | It counts its own settled incoming payments in this channel |
| k_c per P: at most k_c covered releases per seat per P blocks | 100 per 4,320 [P] (4 times the assumed 25 a month) | It counts its own covered releases in the window |

**The host-side budget is withdrawn as a cover rule** (supersedes 0R.4's budget B).
- A host may disclose its worst case (the join screen states "this host's worst case per factory is seats × (F + 330)"); it may not cap cover below the terms. If the delay of 0W.5 is ever assumed, the host's own exposure adds, per seat-channel, the pin's grief bound min(p, 1,240·a + 380) + 380·r (0W.5a; a pin that is replaced costs the attacker nothing).
- If the host does not sign the rungs for a payment the terms cover, that is **cover denied**. The wallet shows it, raises an attention code naming the host, and applies the setting below. Nothing is silent.

**The drain without B:**
- seats × (F + 330) per factory, 325,280 at 16 seats (0R.4's table), once per seat, because the channel ends;
- priced up to q = 6.5% draining seats a seat-month in T1's 1,330 room (rev369b R3-L3: B's two burns per factory were twice that share; now each seat prices itself);
- the host's levers are N_s and k_c, which members can check.

**Problems that go away with B:**
- RC3-L1: no seat ever waits on another seat's silent payee;
- rev369a RC2-M1, rev369b R2-M2, R3-L3: no shared count to exhaust.

**The wallet's check before release** (G2, extended):
1. **At co-signing:** the host's commitment carries the covered output p + 330 + F and the timeout p + F.
2. **The seat's terms say "covered":** N_s is reached, k_c is not used up, p ≤ 330 + 7.08 F (141,930), the payment is untrimmed (or D-cover10-33 is taken), and the balance plus p is within the room less F.
3. **The host's rung signatures for that commitment arrive within T_cov = 60 s [P] and all verify.**

If all three hold, the payment is released covered. If 1 or 2 fails, it is "not covered by the terms"; if 3 fails, cover is denied. In both cases the setting decides.

**The setting "payment without host cover"** (D-chat-18) [P; D-cover10-43]:

| Mode | Uncovered (by the terms, or cover denied) | Shown |
|---|---|---|
| **Smart (default)** | Released if **the member's balance can back it**: locked backing on the host's commitment of at least min(p, 50,000) at release (#347 4.3, k = 1, X_abs = 50,000). Otherwise returned to the sender: `update_fail_htlc` before the secret leaves, reason "no host cover" | "Returned: your host did not cover this payment" / "Received, backed by your balance" |
| Always accept with a notice | Released uncovered | "Received without host cover: if your host forces it on chain, network fees come out of it" (0R.6 row 1) |
| Never accept uncovered | Returned to the sender | "Returned: no host cover" |

- **Trimmed payments are outside the setting** [P]. No host can keep one; the risk is fees only, bounded by #359's D_trim. With D-cover10-33 taken, a 1,000-sat payment is covered anyway.
- **Under the zero-balance gate** (before #215 and G43) no member has a balance to back with, so **Smart acts as Never** for every uncovered untrimmed payment.
  - In 1.0, with N_s = 0, an honest host and k_c not reached, the only uncovered untrimmed payments are cover denials. The other two cases cannot occur yet: above 141,930 is impossible at a `channel_sat` of 100,000, and a balance above the room less F needs #215.
  - So in 1.0, Smart returns only payments whose cover the host denied: rare with an honest host, and a sign of fault or griefing otherwise.
  - With N_s > 0, a newcomer's first payments would be returned. That is why N_s = 0 is the default for 1.0.

**Smart's "return to sender" against #359 (no refusals)** [D-cover10-44]:
- #359 classes as **F** ("floor or economic: a refusal because the payment is small or a budget is full") every refusal or fail-back made for an economic reason, and the owner's rule A8 ("I don't want refusals of payments") removes class F (`NO-REFUSALS.md` 1). Smart's return is a committed payment failed back with `update_fail_htlc` because host money is missing. **So yes: in #359's sense it is a class F refusal.**
- It comes from the owner's own later decision (D-chat-18) and the person's setting. It is therefore a **[DEVIATION] D-cover10-44 from A8 / D-norefuse-0 made by the owner**:
  - it is counted in #359's refusal count, by cause;
  - "Always accept" keeps A8 exactly;
  - in 1.0 its frequency is the cover-denied rate, unmeasured until signet.
- It is not a safety wait (class S). Nothing about the balance is at risk when it is returned.

### 0W.8 For the owner: D-chat-16's five questions, with the hold with a way out (and the delay)

| Question | Answer | Without the delay | Severity |
|---|---|---|---|
| **1. Exit delay, and its bound** | **1.0 as planned is the next column (without the delay).** With the delay, once MP-21 passes: **the host adds none beyond the fee market, and E caps the fee market.** The member leaves at the first calm block (its copy confirms at about R: 4.75 sat/vB at R = 5), and the success then has 144 blocks. Leaving costs about 140 sat of the payment (the sweep), and the balance can be spent after `W_host` (at most 144). The bound is the first calm block, the host's commitment or E, whichever comes first (0W.4): in 2025–2026 a calm block always came within days (at most 663 blocks at R = 5); in 2024 the longest wait was 204 days at R = 5, and at R = 0.1 no calm block came in 2017–2024, so there **E is the bound**, as for every coinless exit | Keep p only by leaving in a window of about 20 blocks after the drop. Otherwise wait for the host or E (about 4,750 to 4,950 blocks at the 30-day term; up to `lifetime_blocks` 52,560 plus the wind-down), or give p up (the host takes it for 491 to 1,564 sat) | **Low in 2025-like markets; bounded by E in 2024-like ones, as every coinless exit** (with the delay). Medium without it (the host can still force "wait or lose p" with one payment in a spike; at R = 5, 78% of 2024's releases had no window) |
| **2. Routes removed** | **None of the person's.** P-1 is replaced by the policy (24 blocks or D, against 8). The explicit confirm becomes "leave now" for every size. The automatic triggers still stop at the channel output by default. Every state has a route. Two limits: after a restore on a new device the way out is the person's choice with the risk shown (0W.4a; on the same device it is proven and complete), and the locked watcher cannot leave on its own (it needs the member's signature; the wallet leaves once the person unlocks) | As with the delay, but "leave now" after h gives p up | Low |
| **3. Cover's side effects** | Leaving gives up F (there is no cover on the member's copy): in calm that costs about the sweep. Per-seat terms replace B: the host's worst case is seats × (F + 330) per factory (325,280 at 16), once per seat, priced up to 6.5% draining seats a month. No seat waits on another. Cover denied goes to the setting, never silently. Rungs exist only at release, so a held payment's F cannot be burned (HH-C15). Smart acts as Never under the zero-balance gate | The same | Low |
| **4. Interactions** | LH-1 (#360): from `host_force_by(m)` no trigger publishes the member's copy, "leave now" shows the end-date payout given up, a pending copy is never bumped (0W.3, 0W.10). I-2 (#361): `c` unchanged, but it sets the deadline's slack (0W.5b: the delay is (b′)-only); and with the delay the own-route window no longer gates a claim. End date, design 2: E's payout still pays a held payment, and the way out never needs it. Release gates: G2 carries the rungs and the cover check, G6 (settle-later) runs first, and a pending leave stops G1's releases. #359: the hold adds no refusal; Smart's returns are class F (D-cover10-44); a leave's fail-backs are counted apart (D-cover10-46). #368: its monitor drives the policy. CE-1: the host's deadline counts the member's copy | No delay-specific items. The policy's 24-block margin applies | Low |
| **5. The designer** | The way out restores his "any arbitrary client of the LSP is capable of performing unilateral exit" [S 1143/1, as both reviews quote it] at any time, with the cost shown. The default wait is ours: **[DEVIATION]**, narrowed from D-cover10-26 (D-cover10-38). The drop keeps 1143/16's MUST (D-claimsafe-20). The delay postpones the LSP's enforcement of "the timeout on HTLCs it offered to the client" [S 1143/27:9] by D on the client's copy, as CE-1 does on its own: **[DEVIATION]** in timing (D-cover10-40). Cover's allowance first: D-cover10-2, -30 | Without the delay, only the first deviation | — |

**In one line for the owner:** the hold is not a bad feature. It is what stops a host from taking a payment back cheaply from the member's own copy, and it works. Its absolute form gave the host a free freeze until the end date. **In 1.0 as planned** (without the delay), trimmed payments are exempt and "leave now" is always available (after a proven restore too, by 0W.4a): leaving keeps the payment, less about 140 sat, only from a calm block within about 20 blocks (3 hours) of the drop; after that the member waits for the host or E, or gives the payment up. The delay on the host's timeout on the member's copy would make that window "any time", but it is **not assumed until MP-21 passes** (0W.5b), and only with the (b′) hint. In a 2024-like market a coinless member's exit, held payment or not, can still wait for E: the fee market, not the host, sets that.

### 0W.9 The owner's questions (replace Q2 of 6.3; Q11 stands)

**Q-hold [CRITICAL] D-cover10-38, -40, -48: the hold in 1.0.**
- **(a) The hold with a way out (0W.1 to 0W.4a), plus the delay (the CSV form, D = 144) with its host-side rule (i) of 0W.5a, and the fee inside for every untrimmed payment, in 1.0, inside CE-3; the delay as its own commit, assumed only once rule (i) passes two reviews and MP-21 passes in CI (0W.5b), with the (b′) hint only (owner assumption 4).** (**Recommended.**)
  - Leaving costs about 140 sat in calm, at any time; the wait is the first calm block, the host's commitment or E (0W.4).
  - It is lost only if fees stay above the success's coinless rate (W1) for a day after the member's copy confirms.
  - The host has no free lever over the member's time.
  - **[CRITICAL] D-cover10-48, the host's residual:** if no commitment confirms B deep by T_conf (an eclipsed node, miners holding the member's copy that do not accept its package, a reorg deeper than B − 1, a failed escalation), a self-paying member takes a payment the host has refunded upstream: up to p, 141,930 if covered. It is CE-1's own residual. **The slack is 135 blocks under (b′) (133 at depth B) and −9 under (c′) and (d′)** in the binding shape (0W.5b), so the delay is (b′)-only (D-cover10-49); the host's grief bound against a pin is min(p, 1,240·a + 380) + 380·r per seat-channel.
  - **Not assumed until MP-21 passes** (0W.5b): the multi-node regtest showing the host's replacement reaching and mined by a miner that held the member's copy.
  - About 450 to 1,100 lines more than (b) [E], a departure from simple taproot channels' scripts.
- (b) The hold with a way out, without the delay (option (iv) of 0W.5a; **1.0's plan until MP-21 passes and (a)'s rule passes two reviews**).
  - Leaving keeps p only in calm, in a window of about 20 blocks after the drop; after h, leaving gives p up (the host takes it for 491 to 1,564 sat). At R = 5 a withheld payment had no window after 78% of 2024's releases and 0.6% to 4.4% of 2025–2026's (W4).
  - No script change, and no host-side rule.
- (c) The absolute hold of `d7d760b2`: a freeze until E with one payment, and no way out.
- (d) "Give up this payment and leave now" only after `HOST_SILENT_OFFER` (1,008 blocks) (rev369a RC3-L3 (ii)).
- (e) A member-side maximum for `lifetime_blocks` (for example 4,320), checked at C8 (rev369a RC3-L3 (iii)). It can be combined with any of the above.

**Q-setting [OPTIONS] D-cover10-43, -44: confirm the setting "payment without host cover".**
- **(a) Smart as the default** (accept when locked balance backing covers min(p, 50,000), otherwise return to the sender), with trimmed payments outside the setting and N_s = 0 in 1.0. (**Recommended**, as the owner decided in D-chat-18.)
  - Under the zero-balance gate it returns only payments whose cover the host denied.
  - It is a class F refusal by #359's definition, counted.
- (b) Always accept as the default (keeps A8 exactly; uncovered payments carry the 0R.6 row 1 claim).
- (c) Never as the default.
- (d) Smart with "can back it" meaning backing of at least 0.38 (p − 330), the least that adds a rung (#347).


### 0W.10 What LH-1 (#360, head `b083d3d9`) needs from this document: leave-now near the end date (fix round 6)

LH-1's study (`LH1-STUDY.md` 4.9b and 4.10, D-lh1study-9 and -18) asks this note for the items below. Its 4.9b: a member's own copy broadcast before E and still unconfirmed lets a late host have it mined after E and keep its balance, and near E waiting is better for the member, since a late host's payout pays the whole channel. `host_force_by(m)` = E − (B − 1) − n_host(m)·A − `M_host` (#360's `exit_force.h`). [B: #360; checked against this note at fix round 6.]

| | What LH-1 needs | Where it stands here |
|---|---|---|
| [x] | 0W.3 gains a row: from `host_force_by(m)` the policy never publishes the member's own copy, calm or not, and no other trigger does (`exit.md` 6.1 `payment_on_chain`, 6.3 step 0, `CLAIM-SAFETY.md` 1.5) | 0W.3, new row |
| [x] | One "leave now" screen with both costs: p given up after h without the delay, and from `host_force_by(m)` "the end-date payout of X sat" given up; consent per use | 0W.1 item 3 |
| [x] | From `host_force_by(m)` the wallet neither bumps nor rebroadcasts a pending own copy; it shows "your earlier exit is still unconfirmed; the host must settle your channel by its deadline"; at E it publishes the payout and its child; never its copy after E | 0W.3, new row |
| [x] | 0W.4: the end-date wait grows by LH-1's shift (206 blocks at the default); the route table gains the `host_force_by(m)` row | 0W.4, new route row (the figures elsewhere stay at today's E and grow by the shift if LH-1's placement is adopted) |
| [x] | 0W.5: "LH-1 … independent" replaced by a pointer to #360 4.9b | 0W.5 |
| [ ] | The covered output gets the late leaf (#360 amendment 12): the member's check at co-signing (0W.6, 0W.7's F row) adds the late leaf at L_h and the bound H_max to "the covered output p + 330 + F, the timeout p + F and the 2-of-2 success leaf" | At the spec pass, if LH-1 (b) is adopted; the check row of 0W.7 then names it |
| [ ] | The covered output's leaf placement: the success leaf at depth 1 so the measured 177/220-vB rungs hold, or the vsizes re-measured; the late rung on p + 330 + F weighed (#360's MP-1) | At the spec pass, with HH-C9's vsizes |
| [ ] | On a late host commitment the late rungs go first and the claim rungs only as a fallback; the refund F − a is then a named residual (at most F) | At the spec pass; the residual is inside the per-seat F + 330 |
| [x] | HH-C15 gains its late case: on a host commitment confirmed after E − D_late − 1 the late ladder takes p + 330 + F less a rung | 6.4, HH-C15 (stated; run only if LH-1 (b) is adopted) |
| [x] | The cover's per-seat bound F + 330 stays; LH-1 adds no host exposure to it | 0W.7, unchanged |

**What this note adds for LH-1** [R]:
- **H6 and rule (i) are one mechanism.** LH-1's H6 duty (a member copy unconfirmed at `host_force_by(m)` counts as not forced; the host confirms its own commitment over it by its deadline) uses the same one-parent-one-child replacement as rule (i) (0W.5a). MP-21's HH-W11, which shows that replacement reaching a miner that holds the member's copy, is evidence for H6 too; LH-1's own measure (#360's MP-4) still sizes its race.
- **The delay never meets E by the policy.** From `host_force_by(m)` no trigger publishes the member's copy, so the delay's conf + D never runs into E except by the person's own "leave now", which shows the payout given up.
- **A restored wallet near E.** A copy the guard proves stale is never published (0W.4a), at any height. A proven-current copy follows the rows above from `host_force_by(m)`.

---

## 0R. Capped host cover for 1.0 (round 3, 2026-12-22: the goal is that members do not lose)

**The owner (2026-12-22) rejects "the host cannot profit" as the goal. The goal is that members do not lose.** This section re-derives the recommendation toward that goal. Where it differs, it supersedes 0.2, 5.1, 6.1 to 6.3, and D-cover10-4, -6, -7, -12, -13 and -14 (their rows in section 7 say so). Sections 0.1 and 0.1a stand: the host still cannot gain, and the hold and the resend (D-cover10-28) are assumed in place throughout, so every claim runs on the host's commitment. Fix round 4 (0W) makes the hold one with a way out (D-cover10-38): a member that chooses to leave claims from its own copy, without cover, at the cost in 0W.2; the tables here are for a member that stays. 0W.7 replaces budget B with terms per seat. Every number here is printed by `model.py` section M [M, R; sizes E].

**How a loss is measured** [R; D-cover10-36]:
- **"Loses"** means that the member ends with less than p. Its claim pays up to 1.5 × the 72-block level × the rung's vsize (the ladder's step, #368 2.3a). The payment output carries p + 330, so **the member loses nothing while the fee it pays is at most 330 sat**.
- **Per window:** the host's commitment confirms at a random moment, and the level is #368's forward 72-block level, as in section 2.2.
- **Per life:** the host withholds a payment released at the start of a 33-day life and picks the worst 72-block stretch before E. That is spite: on its commitment it pays its close and gains nothing (0.1).

### 0R.0 The answer

1. **Without host money, the fee to claim a payment comes out of the payment.** With the hold and the resend the host gains nothing. But a coinless member whose host forces a payment on chain loses part of it whenever fees are above 1.4 sat/vB: in 100% of 2024's 72-block windows, and in 33% of 2025–2026's.
   - A host that waits for a stretch makes a **2,220-sat payment lose 75% or more of p − 330 in 84.7% of 33-day lives since 2017, 49.2% in 2024–2026, and 21.7% even of 2025–2026's lives**.
   - Backing changes nothing for a coinless member. Under 1.0's zero-balance gate it changes nothing for anyone (#347 4.3 item 6).
2. **Settle-later cannot fix that.** It acts at release, and a host that withholds picks its moment later. With the host waiting, a 2,220-sat payment still loses 75% or more in 17.3% of 2017–2026 lives and 26.3% of 2024–2026's. To get that far it fails back **67% of 2,220-sat payments in 2017–2026 markets (64% in 2024)**, against no refusals (D-norefuse-0).
3. **Capped cover with the allowance paying first does fix it, up to a level.** A covered payment of any size loses nothing below **(F + 330)/265.5 sat/vB** held for 12 hours:
   - **20.1 / 38.9 / 76.6 / 151.9 / 212.0** at F = 5,000 / 10,000 / 20,000 / 40,000 / 55,950.
   - At **F = 20,000**, a forced close loses anything in 2.8% of 2024's windows and in none of 2025–2026's (14.7% over 2017–2026).
   - Adding settle-later at that level brings it to 0.75% of 2024 arrivals and 0.41% over 2017–2026. It fails back 3.4% of 2024 arrivals and 15.1% over 2017–2026 (none in 2025–2026).
   - **CLAIM-FUTURE.md 3.1's split (the member pays today's plain rung) does not do this.** It changes what members lose in no zone (0R.1).
4. **The cost of F = 20,000:**
   - any member can burn **20,330 per seat and factory** (no pool needed), bounded by S = 1, once per seat (the channel ends). Fix round 4 (D-chat-17, 0W.7): the per-factory budget B is withdrawn; the host's worst case is seats × (F + 330) per factory (325,280 at 16 seats), and its levers are terms per seat that members can check (N_s settled payments, k_c covered releases per period). The host signs rungs only at release (0W.6), so held payments carry no burnable F;
   - no new capital: F is free on the host's side of that channel while a covered payment is pending;
   - honest cost: 0.55 sat a member a month at 5 sat/vB and 5.5 at 50 from crashes, plus 0.3 to 33 sat (3 to 332 at 50 sat/vB) from phones silent between the rungs and the fulfil, at D-cover10-15's unmeasured silent rate;
   - **5,000–8,000 lines, 3 PRs and 3 to 6 weeks of delay to 1.0** [E], against settle-later's 1,700–3,000 lines and 0 to 1 week.
5. **Recommendation (0R.8): capped cover in 1.0 at F = 20,000, allowance first**, with the hold, the resend, backing, and settle-later for payments that arrive above the no-loss level or are not covered. [CRITICAL] D-cover10-35.

### 0R.1 Capped B2, and the split that decides whether members lose

**The form** [C: `CLAIM-FUTURE.md` 3.1, 3.2a; P]. As B2, with F a **fixed co-signed term** rather than sized from p:
- on the host's commitment, the covered output holds p + 330 + F;
- the success leaf is 2-of-2;
- the host pre-signs every rung under `SIGHASH_ALL`;
- each rung refunds the unspent allowance to the host through the refund leaf;
- the host's HTLC-timeout returns p + F;
- S = 1: one covered payment per channel whose rungs the host has signed and that is not yet settled (fix round 3; G1 already allows one released payment per channel). A payment held unreleased carries F but has no rungs, so it counts against neither S nor B (0R.4).

**The split.** CLAIM-FUTURE.md 3.1 has the member pay exactly today's plain rung, and F pays only the 68 extra vB and the reach above p's own top rate. So **the member loses exactly what it loses today in every zone below 2L**. That split only turns "can be lost" into "keeps 660" up to the covered top (M1's comparison line). It answers "the host cannot profit", not "members do not lose".

**Allowance first** [P; [DEVIATION] D-cover10-30]:
- F pays the rung's fee first. The member pays max(0, fee − F), capped at p − 330, and receives p + 330 less that.
- At level r the fee is up to 1.5 × r × 177, so **the member loses nothing up to tA = (F + 330)/265.5**, whatever p is. It pays all but 660 from (p − 330 + F)/265.5, and the payment can be lost above the covered top, (p − 330 + F)/177.
- **What it changes for forcing a close:**
  - A member alone gains at most +330, as today (+313).
  - **Any member can burn up to F at no cost to itself.** It withholds its own routed payment and broadcasts the highest rung it pays nothing on. CLAIM-FUTURE's split charged it 1,560 for the same burn (51 to 1).
  - The bound per seat and factory stays **F + 330**, but it is now reachable without a pool. 0R.4 bounds it.

**Which payments are covered.** A payment gets F only if its covered top rung reaches at least its plain top rate: (p − 330 + F)/177 ≥ (p − 330)/152, so p ≤ 330 + 7.08 F. That is 35,730 at F = 5,000 and 71,130 at 10,000. Otherwise the 25-vB leaf would shorten its reach. So **49,999 is not covered at F = 5,000**.

**1,000 sat.**
- Today it is trimmed: in any host close while it is unsettled, all of it goes to fees, at any fee level. The host gains nothing.
- Cover can untrim it: the output 1,330 + F is economic, and F pays its claim. That is a `channel.md` 4.6 change, and #359's trimmed-payment rules for covered payments. [OPTIONS] D-cover10-33; recommended with the cover build.

### 0R.2 The levels, and what the member keeps (`model.py` M1)

Levels in sat/vB: tA, no loss up to here / tC, under 75% of p − 330 up to here / tD, all but 660 from here / tE, the top (above it, held 72 blocks, the payment can be lost):

| Payment | Today (+ the hold) | F = 5,000 | F = 10,000 | **F = 20,000** | F = 40,000 | F = 55,950 (floor-matching) |
|---|---|---|---|---|---|---|
| 1,000 | trimmed: all to fees | 20.1 / 20.7 / 21.4 / 32.0 | 38.9 / 39.6 / 40.2 / 60.3 | 76.6 / 77.2 / 77.9 / 116.8 | 151.9 / 152.6 / 153.2 / 229.8 | 212.0 / 212.6 / 213.3 / 319.9 |
| 2,220 | 1.4 / 6.2 / 8.3 / 12.4 | 20.1 / 24.2 / 26.0 / 38.9 | 38.9 / 43.0 / 44.8 / 67.2 | **76.6 / 80.7 / 82.4 / 123.7** | 151.9 / 156.0 / 157.8 / 236.7 | 212.0 / 216.1 / 217.9 / 326.8 |
| 5,000 | 1.4 / 15.4 / 20.5 / 30.7 | 20.1 / 32.0 / 36.4 / 54.6 | 38.9 / 50.9 / 55.3 / 82.9 | **76.6 / 88.5 / 92.9 / 139.4** | 151.9 / 163.9 / 168.2 / 252.4 | 212.0 / 223.9 / 228.3 / 342.5 |
| 10,000 | 1.4 / 31.8 / 42.4 / 63.6 | 20.1 / 46.1 / 55.3 / 82.9 | 38.9 / 65.0 / 74.1 / 111.1 | **76.6 / 102.6 / 111.8 / 167.6** | 151.9 / 178.0 / 187.1 / 280.6 | 212.0 / 238.1 / 247.2 / 370.7 |
| 20,000 | 1.4 / 64.7 / 86.3 / 129.4 | 20.1 / 74.4 / 92.9 / 139.4 | 38.9 / 93.2 / 111.8 / 167.6 | **76.6 / 130.9 / 149.4 / 224.1** | 151.9 / 206.2 / 224.7 / 337.1 | 212.0 / 266.3 / 284.8 / 427.2 |
| 49,999 | 1.4 / 163.4 / 217.8 / 326.8 | not covered (as today) | 38.9 / 178.0 / 224.7 / 337.1 | **76.6 / 215.6 / 262.4 / 393.6** | 151.9 / 291.0 / 337.7 / 506.6 | 212.0 / 351.0 / 397.8 / 596.7 |

**What the member keeps in each zone.** The edges are the same under every F; F only moves the levels:

| Payment | No loss | Under 75% | 75% to all but 660 | All but 660 | Above the top |
|---|---|---|---|---|---|
| 1,000 (covered, untrimmed) | 1,000 to 1,330 | 1,000 to 828 | down to 660 | 660 | 660, or 0 |
| 2,220 | 2,220 to 2,550 | 2,220 to 1,132 | 1,132 to 660 | 660 | 660, or 0 |
| 5,000 | 5,000 to 5,330 | 5,000 to 1,828 | 1,828 to 660 | 660 | 660, or 0 |
| 20,000 | 20,000 to 20,330 | 20,000 to 5,578 | 5,578 to 660 | 660 | 660, or 0 |
| 49,999 | 49,999 to 50,329 | 49,999 to 13,077 | 13,077 to 660 | 660 | 660, or 0 |

"660, or 0": 660 if the host lets the rung confirm when fees fall; 0 if it pays more than p to time it out (0.1). Today's "no loss" zone ends at 1.4 sat/vB for every payment. A trimmed 1,000-sat payment keeps 0 at any level.

### 0R.3 The four zones by year, with each F (`model.py` M2, M3)

Each cell is "loses anything / loses 75% or more of p − 330 / can be lost", in % of 72-block windows. #368's four zones are: below tC (with the no-loss part split out), tC to tD, tD to tE, and above tE.

**2,220 sat:**

| Option | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 | 2025–26 | 2017–2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Today (+ the hold) | 100 / 100 / 100 | 100 / 86.0 / 35.4 | 100 / 90.2 / 66.3 | 100 / 95.2 / 79.8 | 100 / 63.2 / 50.6 | 100 / 60.2 / 15.4 | 100 / 94.8 / 64.6 | 100 / 62.8 / 42.8 | 33.0 / 0.25 / 0 | 88.9 / 66.4 / 46.5 |
| F = 5,000 | 100 / 100 / 100 | 19.5 / 16.9 / 14.3 | 42.1 / 35.4 / 22.3 | 62.0 / 57.1 / 38.3 | 46.0 / 44.1 / 35.6 | 0.4 / 0.1 / 0 | 36.2 / 31.7 / 24.1 | 27.2 / 22.8 / 11.1 | 0 / 0 / 0 | 34.3 / 31.7 / 25.3 |
| F = 10,000 | 100 / 100 / 95.3 | 14.3 / 12.8 / 10.9 | 22.3 / 19.1 / 9.2 | 38.3 / 34.0 / 15.1 | 35.6 / 32.1 / 15.8 | 0 / 0 / 0 | 24.1 / 21.2 / 13.7 | 11.1 / 9.5 / 3.7 | 0 / 0 / 0 | 25.3 / 23.5 / 16.9 |
| **F = 20,000** | 89.0 / 85.5 / 55.4 | 9.8 / 9.0 / 7.4 | 6.1 / 5.9 / 1.1 | 11.1 / 10.8 / 2.5 | 12.2 / 9.5 / 2.4 | 0 / 0 / 0 | 12.0 / 11.5 / 5.8 | **2.8 / 2.5 / 1.0** | **0 / 0 / 0** | **14.7 / 13.9 / 7.9** |
| F = 40,000 | 38.3 / 34.7 / 19.1 | 5.9 / 5.9 / 5.6 | 0.2 / 0.2 / 0 | 1.4 / 1.4 / 0 | 1.5 / 1.5 / 0.1 | 0 / 0 / 0 | 5.5 / 4.8 / 1.8 | 0.8 / 0.8 / 0.1 | 0 / 0 / 0 | 5.5 / 5.1 / 2.8 |
| F = 55,950 | 21.9 / 21.6 / 5.9 | 5.6 / 5.6 / 3.4 | 0 / 0 / 0 | 0.7 / 0.7 / 0 | 0.3 / 0.3 / 0 | 0 / 0 / 0 | 2.6 / 2.1 / 0.6 | 0.4 / 0.4 / 0.1 | 0 / 0 / 0 | 3.3 / 3.2 / 1.0 |

**20,000 sat:**

| Option | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 | 2025–26 | 2017–2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Today (+ the hold) | 100 / 97.5 / 51.8 | 100 / 11.5 / 6.9 | 100 / 9.2 / 0.7 | 100 / 16.2 / 2.2 | 100 / 17.3 / 2.3 | 100 / 0 / 0 | 100 / 14.5 / 5.5 | 100 / 3.7 / 1.0 | 33.0 / 0 / 0 | 88.9 / 17.6 / 7.3 |
| F = 5,000 | 100 / 89.8 / 45.5 | 19.5 / 10.2 / 6.7 | 42.1 / 7.0 / 0.4 | 62.0 / 12.2 / 2.0 | 46.0 / 12.5 / 1.5 | 0.4 / 0 / 0 | 36.2 / 12.1 / 5.5 | 27.2 / 2.8 / 0.8 | 0 / 0 / 0 | 34.3 / 15.2 / 6.5 |
| F = 10,000 | 100 / 77.7 / 31.2 | 14.3 / 8.7 / 5.9 | 22.3 / 3.7 / 0 | 38.3 / 6.5 / 1.3 | 35.6 / 5.5 / 1.1 | 0 / 0 / 0 | 24.1 / 8.1 / 3.8 | 11.1 / 1.9 / 0.6 | 0 / 0 / 0 | 25.3 / 11.6 / 4.6 |
| **F = 20,000** | 89.0 / 50.8 / 20.4 | 9.8 / 6.9 / 5.6 | 6.1 / 0.7 / 0 | 11.1 / 2.2 / 0.1 | 12.2 / 2.1 / 0.1 | 0 / 0 / 0 | 12.0 / 5.5 / 2.1 | **2.8 / 1.0 / 0.4** | **0 / 0 / 0** | **14.7 / 7.2 / 3.0** |
| F = 40,000 | 38.3 / 22.3 / 5.2 | 5.9 / 5.9 / 3.4 | 0.2 / 0 / 0 | 1.4 / 0.7 / 0 | 1.5 / 0.5 / 0 | 0 / 0 / 0 | 5.5 / 2.6 / 0.3 | 0.8 / 0.6 / 0.1 | 0 / 0 / 0 | 5.5 / 3.4 / 0.9 |
| F = 55,950 | 21.9 / 13.0 / 2.8 | 5.6 / 5.3 / 0.6 | 0 / 0 / 0 | 0.7 / 0 / 0 | 0.3 / 0 / 0 | 0 / 0 / 0 | 2.6 / 0.8 / 0.1 | 0.4 / 0.1 / 0.1 | 0 / 0 / 0 | 3.3 / 2.0 / 0.4 |

**The other sizes.** "Loses anything" is the same for every covered size, because tA does not depend on p. The other two figures shrink as p grows. In 2017–2026 / 2024 / 2025–26:

| Payment | Today: loses anything; 75% or more | F = 5,000 | F = 10,000 | F = 20,000 | F = 40,000 | F = 55,950 |
|---|---|---|---|---|---|---|
| 1,000 | 100 (all, to fees) in every period | 34.3 / 27.2 / 0 | 25.3 / 11.1 / 0 | 14.7 / 2.8 / 0 | 5.5 / 0.8 / 0 | 3.3 / 0.4 / 0 |
| 5,000 | 88.9 / 100 / 33.0; 40.7 / 38.1 / 0 | 34.3 / 27.2 / 0 | 25.3 / 11.1 / 0 | 14.7 / 2.8 / 0 | 5.5 / 0.8 / 0 | 3.3 / 0.4 / 0 |
| 10,000 | 88.9 / 100 / 33.0; 28.2 / 15.0 / 0 | as above | as above | as above | as above | as above |
| 49,999 | 88.9 / 100 / 33.0; 4.7 / 0.6 / 0 | not covered (= today) | 25.3 / 11.1 / 0 | 14.7 / 2.8 / 0 | 5.5 / 0.8 / 0 | 3.3 / 0.4 / 0 |

**Per 33-day life, the host waiting for a stretch** (M3): loses anything / 75% or more / can be lost, 2017–2026 ; 2024–2026:

| Payment | Today (+ the hold) | F = 5,000 | F = 10,000 | **F = 20,000** | F = 40,000 | F = 55,950 |
|---|---|---|---|---|---|---|
| 1,000 | 100 (all, to fees) ; 100 | 59.7 / 59.7 / 46.3 ; 26.1 / 26.1 / 25.1 | 43.3 / 43.2 / 38.0 ; 23.0 / 22.5 / 19.9 | 32.8 / 32.8 / 26.0 ; 14.0 / 14.0 / 10.3 | 19.6 / 19.6 / 10.4 ; 9.8 / 9.8 / 6.5 | 12.9 / 12.9 / 7.9 ; 6.5 / 6.5 / 6.1 |
| 2,220 | 100 / 84.7 / 72.3 ; 99.2 / 49.2 / 29.2 | 59.7 / 54.2 / 43.3 ; 26.1 / 25.6 / 23.0 | 43.3 / 42.4 / 36.2 ; 23.0 / 22.5 / 19.9 | **32.8 / 32.7 / 23.0 ; 14.0 / 14.0 / 10.3** | 19.6 / 19.2 / 10.2 ; 9.8 / 9.8 / 6.1 | 12.9 / 12.4 / 7.5 ; 6.5 / 6.5 / 6.1 |
| 5,000 | 100 / 67.9 / 47.7 ; 99.2 / 26.8 / 25.2 | 59.7 / 46.3 / 39.4 ; 26.1 / 25.1 / 20.2 | 43.3 / 40.1 / 32.7 ; 23.0 / 21.8 / 14.0 | 32.8 / 31.7 / 20.6 ; 14.0 / 10.9 / 9.8 | 19.6 / 15.9 / 9.2 ; 9.8 / 9.6 / 6.1 | 12.9 / 11.3 / 6.6 ; 6.5 / 6.5 / 6.1 |
| 10,000 | 100 / 46.9 / 37.7 ; 99.2 / 25.1 / 19.9 | 59.7 / 41.4 / 32.7 ; 26.1 / 22.4 / 14.0 | 43.3 / 37.7 / 26.4 ; 23.0 / 19.9 / 10.6 | 32.8 / 29.8 / 15.0 ; 14.0 / 10.6 / 9.6 | 19.6 / 14.9 / 8.7 ; 9.8 / 9.6 / 6.1 | 12.9 / 10.2 / 5.7 ; 6.5 / 6.1 / 6.1 |
| 20,000 | 100 / 37.7 / 22.0 ; 99.2 / 19.9 / 10.3 | 59.7 / 33.1 / 20.6 ; 26.1 / 14.0 / 9.8 | 43.3 / 30.0 / 15.0 ; 23.0 / 10.8 / 9.6 | **32.8 / 22.0 / 11.3 ; 14.0 / 10.3 / 6.5** | 19.6 / 13.0 / 6.6 ; 9.8 / 6.5 / 6.1 | 12.9 / 8.9 / 4.3 ; 6.5 / 6.1 / 3.0 |
| 49,999 | 100 / 15.9 / 7.5 ; 99.2 / 9.6 / 6.1 | not covered (= today) | 43.3 / 14.9 / 6.6 ; 23.0 / 9.6 / 6.1 | 32.8 / 12.4 / 5.4 ; 14.0 / 6.5 / 6.1 | 19.6 / 8.6 / 2.8 ; 9.8 / 6.1 / 0 | 12.9 / 5.7 / 2.8 ; 6.5 / 6.1 / 0 |

**2025–2026 lives alone** (the 72-block series from 2025; `model.py` M6b):
- With the hold, a 2,220-sat payment loses anything in 98.8% of lives and 75% or more in 21.7%.
- With settle-later at L, 98.1% and 21.4%.
- With F = 5,000 or more: **0 and 0**.
- A 20,000-sat payment: 98.8% and 0 with the hold; 0 with any F.

**Reading it.**
- Every 2025–2026 cell is 0 from F = 5,000 up, per window and per life.
- What F buys beyond that is the 2024-type market:
  - per window, 2024's "loses anything" falls from 100% to 27.2 / 11.1 / 2.8 / 0.8 / 0.4% as F grows;
  - per life, 2024–2026's falls to 26.1 / 23.0 / 14.0 / 9.8 / 6.5%.
- The 2017–2023 markets stay partly uncovered at every F short of SALL.

### 0R.4 Host liquidity, the drain, the host-side caps, the honest cost (`model.py` M4)

| F | Covers payments up to | Rungs at 2,220 (top rate) | Cover lapses once the member holds more than | **Drain per seat and factory, F + 330** | 16 / 64 seats | Draining seats a seat-month that fill T1's 1,330 room | Dedicated capital instead (5% a year), a member-month | Allowance spent on one honest claim at 5 / 50 sat/vB |
|---|---|---|---|---|---|---|---|---|
| 5,000 | 35,730 | 16 (38.9) | 91,465 | 5,330 | 85,280 / 341,120 | 25.0% | 21 | 1,328 / 5,000 |
| 10,000 | 71,130 | 17 (67.2) | 86,465 | 10,330 | 165,280 / 661,120 | 12.9% | 42 | 1,328 / 10,000 |
| **20,000** | 141,930 | 19 (123.7) | 76,465 | **20,330** | 325,280 / 1,301,120 | **6.5%** | 83 | 1,328 / 13,275 |
| 40,000 | 283,530 | 20 (236.7) | 56,465 | 40,330 | 645,280 / 2,581,120 | 3.3% | 167 | 1,328 / 13,275 |
| 55,950 | 396,456 | 21 (326.8) | 40,515 | 56,280 | 900,480 / 3,601,920 | 2.4% | 233 | 1,328 / 13,275 |

**Liquidity** (the competing form, F free in the channel while pending; one with signed rungs at a time):
- The host needs F free on its own side of that channel, above its floor, from the offer until the payment settles. That is seconds with an honest member, at most to h − A.
- It is the host's channel balance, so there is **no new capital**. Each pending covered payment carries its own F, held ones included (up to L3's four per channel). A channel whose host side cannot hold another F above its floor offers the next payment "not covered", as when cover lapses [E: at 25 payments a member a month, a second arrival meets a held one in about 23% of 46-block holds, `model.py` M4b].
- Cover lapses once the member's balance plus the payment exceeds the room less F: 76,465 at F = 20,000. No member balance may exceed `UNPROTECTED_MAX` before #215 and G43, so **it cannot lapse before those gates**. After them it can, and such a payment is then shown "not covered".
- Dedicating F for the whole life instead costs 83 sat a member-month at F = 20,000.

**The drain.**
- **With the allowance first, any member can burn F + 330 per seat and factory.** It withholds its own routed payment and broadcasts the highest rung it pays nothing on. A member colluding with a pool takes the same F + 330, as F + p − 330 in fee less p.
- A host commitment on chain ends the channel, so it happens once per seat.
- Its cost to the attacker is the seat (a joining fee of at most 2,000 in T1) and routing fees.

**The host-side caps** [OPTIONS] D-cover10-32:

| Cap | Bounds the drain? | What members see | Verdict |
|---|---|---|---|
| S = 1 (co-signed term) | Yes: F + 330 per seat and factory | Nothing | **Keep** (CLAIM-FUTURE 3.3) |
| **A per-factory budget B** (**withdrawn in fix round 4**, D-chat-17: no silent shared budget; 0W.7. Kept here as fix round 3's analysis) (host-side; fix round 3: counts only covered payments whose rungs the host has signed and that are not settled, each at F + 330, plus what claims have actually cost the host in this factory; held, unreleased payments count nothing) | **Yes: at most B per factory** (the bound below) | Each payment shows "covered" or "not covered" before release. Cover is in the co-signed commitment and the host's signed rungs, which the member checks (CLAIM-FUTURE 3.4 item 1). A release that finds no room waits seconds for an honest settle and stays covered. Once claims have cost more than B − (F + 330), new payments there are not covered, and settle-later applies to them | **Keep, B = 2 × (F + 330)** (40,660 at F = 20,000). Ending cover in a factory takes claims costing the host more than F + 330, so two seats that each lose their channel. Holding payments, in a spike or by griefing, costs no cover |
| Only after N settled payments (seasoning) | No: F + 330 per seat. It only adds N routed payments to the attack | The newcomer's first N payments, the coffee payer's, are uncovered | **Reject** (N = 0). Revisit if burns are seen |
| Calm monitor only (cover attached only while #368's monitor is calm) | **No**: the burn and the pool's take pay a fixed fee in any market | Covered payments arriving in a spike would be uncovered exactly when needed | **Reject as a drain bound.** Kept only as settle-later's role: a covered payment arriving above tA waits (0R.5) |
| Pricing in the joining fee | Up to q = 6.5% draining seats a seat-month at F = 20,000 within T1's 1,330 | Nothing | Keep, with signet data |

Round 1's 3.6 rejected host-only caps on B2 because B2 then promised cover to everyone. Here the promise is per payment and visible before release, so a host-only budget no longer weakens it.

**Budget B: what it counts, and the bound** (fix round 3; rev369a RC2-M1, rev369b R2-M2) [R; `model.py` M4b, `--check`]. **Superseded by 0W.7 (fix round 4, D-chat-17):** cover limits are member-checkable terms per seat; a host-side cap may exist only disclosed, and never reduces the cover the terms grant. The analysis below stays as the record of why B was bounded, and `model.py` M4b still prints it.
- **Round 3's count was wrong.** It counted the F of every pending covered payment. Settle-later holds covered arrivals unreleased for up to 46 blocks exactly in spikes. At 0.55 arrivals an hour in a 16-seat factory [A], a hold meets 4.2 other arrivals on average, so a third arrival found B full in 92% of holds and fell to "not covered". Two seats that leave self-routed payments pending denied cover to the factory for nothing, repeatably.
- **The count now.** A burn spends F only through a host-signed rung, and the host signs rungs only at release. An unreleased covered payment has no rungs, and its F returns with the host's timeout (p + F). So B counts only **covered payments whose rungs are signed and not yet settled** ("in flight"), each at its worst case F + 330, plus **what claims have actually cost the host** in the factory (counted at F + 330 while a claim is unresolved, then at its real cost). S = 1 counts the same payments.
- **The rule.** The host signs a covered payment's rungs only if spent + (in flight + 1) × (F + 330) ≤ B. If not, the release waits for an in-flight payment to settle, and the payment stays covered.
- **The bound.** Each in-flight payment can cost the host at most F + 330 (S = 1, the refund leaf). Signing never takes spent + in flight × (F + 330) above B, and settling or resolving a claim never raises it. So **the host's total loss in a factory is at most B = 2 × (F + 330)**, whatever the members do. `--check` runs the rule on random event sequences.
- **Concurrency.** An honest release settles in seconds. With no claim yet in the factory, a release waits only if two others are in flight: 1.2 × 10⁻⁶ of releases at a 10-second settle, 4 × 10⁻⁵ at 60 seconds [A], and then for seconds. After one full burn, 0.15% to 0.9% of releases wait, again for seconds.
- **Denial.** Cover ends in a factory only once claims there have cost the host more than F + 330. That needs two seats whose host commitments go on chain, and each loses its channel (once per seat). Holding payments, in a spike or to grief, costs no cover.
- **Options** [OPTIONS] D-cover10-32: (a) this count (chosen: no protocol change beyond round 3's); (b) attaching F in an update just before release (rev369b R2-M2 (b)), so held payments carry no F either: it also removes the held payments' liquidity, but adds a re-shaping update per covered payment to the spec pass; (c) count only burned F and bound in-flight F by liquidity alone (rev369b R2-M2 (a)): the factory bound becomes up to 16 × (F + 330) in flight. (b) stays open for the spec pass.

**The honest cost.**
- **A member silent before release.** The host times out as today, and F comes back with the timeout. F is locked to max(h, conf + D) at most.
- **An honest host close with a released covered payment.** The allowance pays the claim fee: up to 1,328 at 5 sat/vB and up to 13,275 at 50. At #310 1.5's crash proxy (1 in 60,000 to 1,300,000 payments, 25 a month) that is **0.55 sat a member a month at 5 sat/vB, and 5.5 at 50** (`model.py` M4).
- **A phone silent after the host signed its rungs and before the fulfil** (rev369b R2-L2). The host closes, and the tower's climb spends F. At D-cover10-15's silent rate of 1e-5 to 1e-3 a payment, that is **0.3 to 33 sat a member a month at 5 sat/vB, and 3 to 332 at 50**. Unmeasured: gated on the signet silent rate, as N's is.
- **Members with nothing to lose** keep no part of F (refund to the host).

### 0R.5 Settle-later in a spike (`model.py` M5, M6)

**The rule** [P]:
- An arriving payment waits unreleased while the current or the trailing 72-block level is above T. The readings are fail closed, the higher reading of the counted servers (#368 4.1).
- It is released at the first block where both are at or below T.
- It is failed back after H blocks.
- **H is the release deadline h − A, about 46 blocks (7.7 hours) under (b′)** [C: #359 2.3]. H = 144 needs the final-hop delta raised by 98 blocks.
- T is the payment's own L (#368's per-payment alert, "a claim would burn most of it") without cover, and the no-loss level tA with cover.

**What it removes, per window** (the best case for settle-later: the host's commitment confirms at release; the level is the lowest held from the moment the ladder reaches T to 72 blocks after release):

| 2,220 sat, 2017–2026 / 2024 / 2025–26 | Loses anything | Loses 75% or more | Failed back |
|---|---|---|---|
| Hold (+ backing) | 88.9 / 100 / 33.0 | 66.4 / 62.8 / 0.25 | 0 |
| + settle-later at L, H = 46 | 22.2 / 35.6 / 36.1 | 0.36 / 1.15 / 0.20 | **66.9 / 64.4 / 0.5** |
| + settle-later at L, H = 144 | 24.0 / 39.6 / 36.5 | 0.4 / 1.2 / 0.2 | 65.1 / 60.4 / 0.1 |
| + settle-later at tA + F = 20,000 | 0.41 / 0.75 / 0 | 0.36 / 0.75 / 0 | 15.1 / 3.4 / 0 |

- "Loses anything" stays high without cover, because T = L sits above the 1.4-sat/vB no-loss level.
- Setting T = 1.4 would fail back nearly every payment before 2025.

**What it removes, per life** (the host waits for a stretch until E):
- a 2,220-sat payment's "75% or more" goes from 84.7% to 17.3% of 2017–2026 lives (67.4% failed back), from 49.2% to 26.3% of 2024–2026's (22.9% failed back), and from 21.7% to 21.4% of 2025–2026's;
- a 20,000-sat payment's: 37.7% → 19.6% (18.1% failed back) and 19.9% → 18.5%.
- **Most of what it removes, it removes by failing the payment back.** It cannot reach a host that waits.

**Its costs:**
- **The payer waits** up to 46 blocks (7.7 hours) with its HTLC locked along the route. Routing nodes see it as a slow hold; some payer wallets show a failure long before it resolves [U].
- **Expiry.** H is bounded by h − A. Raising it to 144 lengthens every payer's lock for a 2-point gain (66.9% → 65.1% failed back).
- **Liveness.** Release needs the phone (G2, G3), so the host must wake it when fees fall. A phone that does not wake by h − A fails the payment back. The monitor needs two counted servers. Failing closed, an outage holds payments; #359's R34 (D-norefuse-8) releases on an unknown estimate, so settle-later must choose. [OPTIONS] D-cover10-34.
- **No refusals (D-norefuse-0).** Its fail-back is a refusal by delay.
  - Without cover it refuses two-thirds of 2,220-sat payments in 2017–2026 markets and 64% in 2024: against D-norefuse-0.
  - With F = 20,000 and T = tA it refuses 15.1% (2017–2026), 3.4% (2024) and none in 2025–2026.
  - Held payments also fill the four accepted slots (L3), so a fifth arrival in a long spike is refused by capacity.
  - Held payments use none of budget B and do not count against S = 1 (0R.4, fix round 3): they have no rungs. Each carries its own F in the host's commitment (liquidity only).
- **The release gates.** It is a new gate, G6 ("calm or covered"), before G1. G1 counts only released payments, so held ones block nothing. G2 and G3 run at release as before. G4 is unchanged.

**Verdict.** Alone, settle-later is not a defence against losses: the host waits. With cover, it is the complement for payments that arrive above tA or are shown not covered, where a fail-back is better than a loss. [OPTIONS] D-cover10-34 (supersedes D-cover10-12).

### 0R.6 Combinations: the residual "member loses" shares, and the true claim for each (`model.py` M5, M6)

**Per window, by arrival year**, as "loses anything / 75% or more / can be lost" (%) [failed back]. Settle-later uses H = 46:

**2,220 sat:**

| Combination | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 | 2025–26 | 2017–2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Hold (+ backing) | 100 / 100 / 100 | 100 / 86.0 / 35.4 | 100 / 90.2 / 66.3 | 100 / 95.2 / 79.8 | 100 / 63.2 / 50.6 | 100 / 60.2 / 15.4 | 100 / 94.8 / 64.6 | 100 / 62.8 / 42.8 | 33.0 / 0.25 / 0 | 88.9 / 66.4 / 46.5 |
| + settle-later at L | 0 [100] | 13.0 / 0.7 / 0.04 [87.0] | 9.2 / 0.5 / 0.04 [90.8] | 4.5 / 0.2 / 0 [95.5] | 36.3 / 0.4 / 0 [63.7] | 38.7 / 0.8 / 0 [61.3] | 5.0 / 0.2 / 0 [95.0] | 35.6 / 1.2 / 0.21 [64.4] | 36.1 / 0.2 / 0.02 [0.5] | 22.2 / 0.4 / 0.01 [66.9] |
| Capped B2 F = 20,000 alone | 89.0 / 85.5 / 55.4 | 9.8 / 9.0 / 7.4 | 6.1 / 5.9 / 1.1 | 11.1 / 10.8 / 2.5 | 12.2 / 9.5 / 2.4 | 0 | 12.0 / 11.5 / 5.8 | 2.8 / 2.5 / 1.0 | 0 | 14.7 / 13.9 / 7.9 |
| **Hold + backing + settle-later at tA + F = 20,000** | 0.55 / 0.43 / 0.06 [89.4] | 0.12 / 0.06 / 0 [10.0] | 0.56 / 0.50 / 0.06 [6.5] | 1.09 / 1.02 / 0 [12.0] | 0.90 / 0.77 / 0.13 [12.9] | 0 [0] | 0.38 / 0.38 / 0.06 [12.3] | **0.75 / 0.75 / 0.19 [3.4]** | **0 [0]** | **0.41 / 0.36 / 0.05 [15.1]** |

**20,000 sat:**

| Combination | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 | 2025–26 | 2017–2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Hold (+ backing) | 100 / 97.5 / 51.8 | 100 / 11.5 / 6.9 | 100 / 9.2 / 0.7 | 100 / 16.2 / 2.2 | 100 / 17.3 / 2.3 | 100 / 0 / 0 | 100 / 14.5 / 5.5 | 100 / 3.7 / 1.0 | 33.0 / 0 / 0 | 88.9 / 17.6 / 7.3 |
| + settle-later at L | 2.3 / 0.3 / 0 [97.7] | 88.2 / 0.2 / 0 [11.8] | 90.3 / 0.7 / 0 [9.7] | 82.8 / 1.2 / 0 [17.2] | 81.9 / 1.0 / 0.06 [18.1] | 100 / 0 / 0 [0] | 85.2 / 0.4 / 0 [14.8] | 95.6 / 0.9 / 0.12 [4.4] | 39.1 / 0 / 0 [0] | 71.2 / 0.45 / 0.01 [18.0] |
| Capped B2 F = 20,000 alone | 89.0 / 50.8 / 20.4 | 9.8 / 6.9 / 5.6 | 6.1 / 0.7 / 0 | 11.1 / 2.2 / 0.1 | 12.2 / 2.1 / 0.1 | 0 | 12.0 / 5.5 / 2.1 | 2.8 / 1.0 / 0.4 | 0 | 14.7 / 7.2 / 3.0 |
| **Hold + backing + settle-later at tA + F = 20,000** | 0.55 / 0.06 / 0 [89.4] | 0.12 / 0 / 0 [10.0] | 0.56 / 0.06 / 0 [6.5] | 1.09 / 0 / 0 [12.0] | 0.90 / 0.06 / 0 [12.9] | 0 [0] | 0.38 / 0.06 / 0 [12.3] | **0.75 / 0.19 / 0.06 [3.4]** | **0 [0]** | **0.41 / 0.04 / 0.01 [15.1]** |

**Every size, 2017–2026 / 2024 / 2025–26, loses anything [failed back]:**
- hold (+ backing): 88.9 / 100 / 33.0 for every untrimmed size, and 100 (all, to fees) for 1,000;
- hold + backing + settle-later at L: 22.2 / 35.6 / 36.1 [66.9 / 64.4 / 0.5] at 2,220; 47.9 / 60.3 / 37.9 [41.3 / 39.7 / 0] at 5,000; 60.7 / 83.4 / 38.3 [28.5 / 16.6 / 0] at 10,000; 71.2 / 95.6 / 39.1 [18.0 / 4.4 / 0] at 20,000; 84.5 / 99.2 / 40.4 [4.8 / 0.8 / 0] at 49,999;
- **+ F = 20,000: 0.41 / 0.75 / 0 [15.1 / 3.4 / 0] for every covered size**, 1,000 included if untrimmed. "75% or more" is 0.39 / 0.75 / 0 at 1,000, falling to 0.01 / 0.06 / 0 at 49,999.

**Per life, the host waiting** (M6), 2017–2026 ; 2024–2026, "loses anything / 75% or more / can be lost" [failed back]:

| Payment | Hold (+ backing) | + settle-later at L | + settle-later at tA + F = 10,000 | **+ settle-later at tA + F = 20,000** | + settle-later at tA + F = 55,950 |
|---|---|---|---|---|---|
| 1,000 | 100 (all) ; 100 (all) | 15.3 (all) [84.7] ; 56.0 (all) [44.0] | 17.3 / 17.3 / 12.8 [26.0] ; 18.8 / 18.3 / 16.1 [4.3] | 17.6 / 17.6 / 12.0 [15.2] ; 12.8 / 12.8 / 9.3 [1.2] | 9.5 / 9.5 / 5.2 [3.4] ; 6.4 / 6.4 / 6.1 [0.1] |
| 2,220 | 100 / 84.7 / 72.3 ; 99.2 / 49.2 / 29.2 | 32.6 / 17.3 / 8.5 [67.4] ; 76.4 / 26.3 / 8.4 [22.9] | 17.3 / 16.6 / 11.7 [26.0] ; 18.8 / 18.3 / 16.1 [4.3] | **17.6 / 17.6 / 9.3 [15.2] ; 12.8 / 12.8 / 9.3 [1.2]** | 9.5 / 9.1 / 5.0 [3.4] ; 6.4 / 6.4 / 6.1 [0.1] |
| 5,000 | 100 / 67.9 / 47.7 ; 99.2 / 26.8 / 25.2 | 58.3 / 26.2 / 10.3 [41.7] ; 85.5 / 13.1 / 12.5 [13.7] | 17.3 / 14.5 / 9.1 [26.0] ; 18.8 / 17.7 / 10.2 [4.3] | 17.6 / 16.8 / 7.9 [15.2] ; 12.8 / 9.6 / 8.8 [1.2] | 9.5 / 7.9 / 4.7 [3.4] ; 6.4 / 6.4 / 6.1 [0.1] |
| 10,000 | 100 / 46.9 / 37.7 ; 99.2 / 25.1 / 19.9 | 71.2 / 18.0 / 10.7 [28.9] ; 93.4 / 19.4 / 14.8 [5.9] | 17.3 / 12.7 / 6.6 [26.0] ; 18.8 / 16.1 / 7.0 [4.3] | 17.6 / 15.1 / 5.5 [15.2] ; 12.8 / 9.6 / 8.8 [1.2] | 9.5 / 7.0 / 3.9 [3.4] ; 6.4 / 6.1 / 6.1 [0.1] |
| 20,000 | 100 / 37.7 / 22.0 ; 99.2 / 19.9 / 10.3 | 81.9 / 19.6 / 7.3 [18.1] ; 97.8 / 18.5 / 9.1 [1.4] | 17.3 / 7.7 / 3.2 [26.0] ; 18.8 / 7.1 / 6.2 [4.3] | **17.6 / 8.6 / 3.7 [15.2] ; 12.8 / 9.3 / 6.0 [1.2]** | 9.5 / 5.8 / 3.0 [3.4] ; 6.4 / 6.1 / 3.0 [0.1] |
| 49,999 | 100 / 15.9 / 7.5 ; 99.2 / 9.6 / 6.1 | 95.1 / 11.0 / 4.4 [4.9] ; 99.1 / 9.5 / 6.1 [0.2] | 17.3 / 3.2 / 1.3 [26.0] ; 18.8 / 6.2 / 5.0 [4.3] | 17.6 / 4.7 / 1.8 [15.2] ; 12.8 / 6.0 / 6.0 [1.2] | 9.5 / 3.9 / 2.2 [3.4] ; 6.4 / 6.1 / 0 [0.1] |

Every 2025–2026 life is 0 from F = 5,000 up, with or without settle-later (`model.py` M6b, 687 lives). The 2024–2026 residual is 2024's spring.

**The per-life rows do not fall steadily with F** (rev369a RC2-N2, rev369b R2-Nit): with settle-later at 2,220, 15.7% at F = 5,000 and 18.8% at 10,000 in 2024–2026, and 17.3% at 10,000 and 17.6% at 20,000 in 2017–2026. A lower tA fails back more payments, and a failed-back payment cannot be lost. So the per-life rows measure the fail-back as much as the cover. The choice of F (0R.8 item 2) rests on the per-window rows of F alone.

**The cover these tables assume** (fix round 3; fix round 4: no budget B, so nothing is "not covered" through a factory count; what is not covered is set by the seat's terms or by a cover denial, and the three-mode setting of 0W.7 decides, 0W.7) [E; `model.py` M4b]. Every row with F assumes every covered-size payment is covered. With budget B counting only payments whose rungs are signed (0R.4), held payments use none of it, so a spike leaves nothing "not covered" through B. A release waits for room in 10⁻⁶ to 4 × 10⁻⁵ of releases, for seconds, and stays covered. What remains "not covered": a factory where claims have already cost the host more than F + 330 (two seats burned; unmeasured, signet counts, D-cover10-32); a channel whose host side cannot hold another F while one is held (liquidity; 15.6% of 2017–2026 arrivals and 4.6% of 2024's are held, and 3.6% and 0.9% arrive to the same member while one is held, none in 2025–2026: an upper bound, since each is "not covered" only if the host's side is full [E; `model.py` M5b]); payments above 141,930; and, without D-cover10-33, payments below 2,220.

**The strongest true member-facing claim for each combination.** The claims assume the hold and the resend. They are not for publication before their HH cases pass in CI (6.4). The wording rules are 6.2's; residuals are the economic floor.

**Above the top level a member can lose all of a payment** (fix round 3; rev369a RC2-M2, rev369b R2-M1). Above tE, held for 12 hours, the host can let the rung's window pass and time the payment out at a cost above p (0R.2's "660, or 0"; 0.1). For 2,220 sat, tE is 12.4 sat/vB without cover and 123.7 at F = 20,000. With F = 20,000 that zone is 1.0% of 2024's windows (0.19% with settle-later), 7.9% over 2017–2026 (0.05%), and none since 2024 (M2, M5). Every claim below says so.

| Combination | The claim | Shown exceptions |
|---|---|---|
| Hold + backing | 6.2's bound-based claim ("Keeping a payment you received can't earn your host more than a few hundred sats, by our estimates …"), plus: "If your host forces a payment on chain, the network fee to claim it comes out of the payment. Above about 1.4 sat/vB you lose part of it; for a 2,220-sat payment, from about 6 sat/vB for 12 hours, nearly all of it (all but 660 sats); and above about 12 sat/vB for 12 hours your host can make you lose all of it, at a cost to itself above the payment." **It cannot say members do not lose** | 6.2's |
| + settle-later | As above, plus: "A payment that arrives while fees are high waits up to about 8 hours for them to fall, or goes back to the payer. If your host later forces it on chain in a fee spike, fees can still take up to all but 660 sats of it, or all of it if your host pays more than the payment to stop your claim." | As above; the fail-back share by market |
| + capped B2 at F (allowance first) | "**If your host stops cooperating, it pays the network fee to claim a payment marked covered, up to F sats. Below about [tA] sat/vB held for 12 hours, such a payment loses nothing, whatever its size.**" (tA = 20 / 39 / 77 / 152 / 212 for F = 5,000 / 10,000 / 20,000 / 40,000 / 55,950) | Payments shown "not covered" (the seat's terms not met, such as N_s or k_c; cover denied by the host, shown and handled by the setting; the host's side of the channel full; under 2,220 sats unless untrimmed; above 330 + 7.08 F; the member's balance above the room less F); above tA for 12 hours, fees take part, up to all but 660; above tE for 12 hours (124 at 2,220 for F = 20,000), all of it, at a cost to the host above p; 6.2's no-live-rung case (towers offline or run by the host, phone off for about a day) and block buying |
| **+ capped B2 at F + settle-later** (recommended, F = 20,000) | The claim below | As above |

> **If your host stops cooperating, it pays the network fee to claim a payment marked covered, up to 20,000 sats. Below about 76 sat/vB held for 12 hours, such a payment loses nothing, whatever its size, by our estimates. Fees that high for 12 hours last came in 2024, not since: in about 3% of that year's 12-hour windows, and a host that waited for such a stretch would have found one in about 1 in 7 of 2024–2026's month-long factory lives. A covered payment that arrives while fees are above that waits up to about 8 hours for them to fall, or goes back to the payer. Above that level, network fees can take part of a payment, up to all but 660 sats. Above its top level (for a 2,220-sat payment, about 124 sat/vB for 12 hours; higher for larger payments), your host can make you lose all of it, at a cost to itself above the payment. If you choose to leave before your host settles a payment, your wallet claims it from its own copy without cover. Within about 3 hours of your host stopping, in a calm market, that costs about 140 sats of it, and it can be lost if fees then stay above about [R] sat/vB until the payment's expiry. After that, you can wait for your host or the end date, or leave and give the payment up; in a market like 2024's there was usually no calm moment in those 3 hours. [With the delay of 0W.5, once MP-21 passes: in a calm market at any time, and lost only if fees then stay above that for a day.] Shown in the app: payments that are not covered (your host declined to cover it, or your seat's cover terms are not met, or your host's side of the channel is full, above 141,930 sats[, or below 2,220 sats]), what each does under your setting (returned, or received without cover), and the cases in which your host could keep a payment at a profit: all of your watchtowers offline or run by your host, together with your phone offline for about a day; or someone buying every block for half a day. That is our economic floor.**

Every clause is checked in M1 to M6, M4b and M5b; the way-out sentence (fix round 4) in W1, W1b and W2, where [R] is the factory's fee rate R, at which the member's own copy and its claim confirm without coins (4.75 sat/vB at R = 5; 0W.2). Two parts are labelled estimates: the vsizes (HH-C9) and the 1.5 step. "Whatever its size" holds for covered payments, which at F = 20,000 is every untrimmed payment up to 141,930 and, with D-cover10-33, 1,000-sat ones too. The bracketed "below 2,220 sats" is shown only if D-cover10-33 is not taken (rev369a RC2-N3, rev369b R2-M1). "1 in 7" is 14.0% of 2024–2026 lives (M3, F = 20,000, "loses anything"), the per-life view of the same stretch (rev369b R2-L3). The member's balance above the room less F (76,465) cannot occur before #215 and G43 (0R.4), so the claim does not name it.

### 0R.7 Build cost and delay to 1.0 [E]

| | **Capped B2 (allowance first, untrimmed under cover)** | **Settle-later** |
|---|---|---|
| Spec | `channel.md` 4.3 (the 2-of-2 success leaf variant; the refund leaf), **4.5 (the output p + 330 + F)**, 4.6 (covered payments untrimmed, D-cover10-33), 5.1, CN-12 and CN-13 (timeout p + F), 9.1 (**a new message at release** carrying the host's rung signatures, 19 at F = 20,000: about 1.2 kB **per release**, not per update; fix round 4, 0W.6), 9.4 (a journal record), 10.3 and 10.3a (penalties on the larger values), 11.2 (size unchanged), 12.3 (restore: a seed alone no longer suffices); terms F, S, N_s and k_c (fix round 4: no budget B); the CSV delay on the member's copy and the fee inside for every untrimmed payment (0W.5, if taken); `CLAIM-SAFETY.md` 5.1 and 6.1 (the claim blob re-derived, about 9 kB); #359's trimmed rules | #368 4.1 to 4.3 made normative for one use; `CLAIM-SAFETY.md` 6.1 (a gate G6 before G1); `local-api.md` (the held state); #359 (the fail-back counted) |
| Code | `chan_rungs.c` (**the ladder**, rewritten, and its checker); `chan_tx.c` / `chan_htlc.c`; signer rules on both sides; journal and restore; the claim blob and towers; G2, G3, G5 extended; the host's rung signing at release and its liquidity check; the per-seat terms and the three-mode setting (0W.7); the way out and its policy (0W.1 to 0W.3); the "covered" state in the API and UI | The monitor client (two counted servers, the higher reading; no code under `core/` or `wallet/` yet); G6; the held state and its fail-back at h − A; the host waking the phone at calm; API states |
| Tests | Vectors (each rung's split, refund kept or dropped, **the refund leaf**); **HH-C1 to HH-C15 and HH-W1 to HH-W13** (6.4); **regtests in CI**: a covered rung with and without refund under TRUC, measured vsizes 220 and 177, the host's timeout p + F, a free burn, budget exhaustion, an untrimmed 1,000-sat covered payment | HH-S1 to HH-S4 (6.4); a regtest in CI with a mocked fee feed |
| Lines, code + tests | **5,000–8,000** | **1,700–3,000** |
| PRs | 3, plus a spec pass (SAFE: two reviews, mutants of the changed lines, valgrind, both sanitizers) | 1–2 (SAFE: it gates release) |
| Work | 4–6 weeks | 1–2 weeks |
| **Delay to 1.0** | **3–6 weeks**: serial behind #354's ladder and G2/G3 in the same files. Building it with the gates writes G2/G3 once for both shapes, instead of reopening them, the claim blob and the journal after 1.0 | **0–1 week**: parallel to the gates; only the hook into the release path is serial |

The cap's value does not change the build: F is a term, so one build serves every F, and a host can raise it later without code.

### 0R.8 The owner's question, and the recommendation

**Q11 [CRITICAL] D-cover10-35: capped cover in 1.0, or after?**
- **(a) Capped cover in 1.0, allowance first, with the hold, the resend, backing, and settle-later at tA for payments arriving above it or shown not covered.** Choose F: 5,000 / 10,000 / **20,000** / 40,000 / 55,950 (floor-matching).
- **(b) 1.0 with the hold, the resend, backing and settle-later (at L); capped cover as the first update.**

**Recommended: (a) at F = 20,000.** The reasons:
1. **Only host money makes "members do not lose" true in any measured band.**
   - Without it the claim fee comes out of the payment. Settle-later acts only at release, and a host that waits still makes a 2,220-sat payment lose 75% or more in 26.3% of 2024–2026 lives, and 21.4% of 2025–2026's.
   - Under (b) the 1.0 claim must say so (0R.6, rows 1–2).
   - Under (a) at F = 20,000, a covered payment loses nothing in any 2025–2026 window or life, and loses anything in 2.8% of 2024's windows (0.75% with settle-later, which fails back 3.4%).
2. **F = 20,000 is the knee:**
   - 10,000 leaves 11.1% of 2024's windows;
   - 40,000 doubles the drain (40,330 per seat) to gain 2.0 points of 2024;
   - 5,000 already covers 2025–2026 fully but leaves 27.2% of 2024.
   These are per-window figures of F alone; the per-life rows with settle-later do not fall steadily with F (0R.6). Because F is a term, a host can start at 20,000 and move later with no code.
3. **The drain is bounded and priced.** It is 20,330 per seat and factory (S = 1), once per seat, so at most seats × (F + 330) per factory (fix round 4: budget B withdrawn; terms per seat, 0W.7), and inside T1's joining-fee room up to 6.5% draining seats a month. There is no new capital.
4. **The delay is 3–6 weeks [E]**, in files the gates open anyway. Cover after 1.0 reopens the ladder, G2/G3, the claim blob, the journal and restore, with a second migration for running factories.

**(b)'s case:** 1.0 ships 3–6 weeks sooner, and in the market since mid-2024 a member's loss in a forced close is small in sats (all but 660 of a coffee payment, or all of it if the host pays more than the payment to stop the claim), spiteful, and costs the host its close. If the owner takes (b), cover should be the first SAFE item after 1.0, and 1.0's claim must be 0R.6's row 1 or 2. **Fallback:** if the spec pass puts capped B2 above 6 weeks, take (b).

This replaces 6.3's Q1 and Q10. Q2 (the hold) and Q3 (the resend) stand, and N (5.6) drops to an option after cover (D-cover10-8).

---

## 0. The answer

### 0.1 First: on the host's commitment, keeping a withheld payment already costs a host more than the payment

**Today a host that keeps a released, withheld payment through its own commitment pays more in fees than the payment, in every fee market, except in the cases listed below** [R, `model.py` J; sizes E]. Two transactions must confirm:
- **Its commitment** (about 380 vB with its anchor child, `CLAIM-SAFETY.md` 4.3 item 1), timed so that the stretch covers the ladder's top half. Confirmed inside the stretch, that alone costs at least 2.5 × (p − 330), which is more than p for every untrimmed payment.
- **Its HTLC-timeout package**, after the commitment + D and before the member's top rung confirms. The smallest package is about **332 vB** [E]: the 196-vB zero-fee timeout and a 136-vB child with an `OP_RETURN` output and no change (365 vB with change; rev369a RC1-L2).
  - While the market is above p's top rate r_top = (p − 330)/152, the package pays at least the market.
  - Once the market falls below r_top, the package must replace the member's live top rung: a higher feerate, and more than that rung's p − 330 absolute fee.
  - Either way it pays at least 332 × r_top = **2.18 × (p − 330)**. That is more than p for every p above 611, so for every untrimmed payment, even if the commitment's cost is sunk. The timeout alone at r_top, 196 × r_top = 1.29 × (p − 330), is already more than p from 1,478 up, whatever the child.

| Payment | Commitment in the stretch: host's net | Commitment already on chain: net | Halving-type spike, commitment in calm at 5 sat/vB just before: net |
|---|---|---|---|
| 2,220 | −8,303 | −1,908 | −5,478 |
| 5,000 | −18,545 | −5,200 | −8,770 |
| 20,000 | −73,808 | −22,963 | −26,533 |
| 49,999 | −184,331 | −58,489 | −62,059 |

So **on the host's commitment, today's "theft" of a small payment is spite at a loss**: the host can make it burn, or time it out at a loss to itself, but pays more than it takes. The shares in 2.3 (72% / 29% of 33-day lives for 2,220 sat) are how often a host *could* keep one. They are not how often keeping one pays.

**Precondition: the member's top rung is in miners' mempools.** In a long spike a rung below the minimum mempool fee (r_top is 12.4 sat/vB at 2,220 and 63.6 at 10,000) is refused or evicted. The towers resend every rung every block (`TOWER-BUILD.md` TB-L4), so it re-enters as soon as the minimum fee falls below r_top. This note asks 1.0 to also resend at once on every drop of the node's minimum fee and on seeing a conflicting spend (rev369a RC1-M2, rev369b R1-L1). [OPTIONS] D-cover10-28.

**The exceptions, with numbers** (`model.py` J, J2):
- **The commitment is going on chain anyway** (another dispute, a forced close). The 380 vB is sunk, but the timeout package still costs at least 2.18 × (p − 330). **Still a loss:** −1,908 at 2,220 and −58,489 at 49,999.
- **A predictable spike, such as a halving, with the member asleep.** The host confirms its commitment in calm just before the spike, and only the tower's fixed rungs are live. The timeout still has to beat the top rung. **Still a loss:** −5,478 at 2,220 and −62,059 at 49,999, with the commitment at 5 sat/vB. An awake member also re-signs at market.
- **A host that mines, or pays a pool out of band** (corrected; rev369a RC1-M1, rev369b R1-M2 and R1-Nit). It includes its own zero-fee timeout and leaves out the member's rung. If the rung would have been in that block (the block's lowest rate r_m at or below r_top), leaving it out gives up the rung's p − 330. The gain is then **330 − 44 × r_m** [R]: 286 sat at 1 sat/vB, 110 at 5, nothing from 7.5 up. If r_m is above r_top, the rung is not in the block anyway, and the timeout's 196 vB cost more than p. **At most about 290 sat, and only with the commitment already on chain**: otherwise the commitment alone (380 vB, 380 sat even at 1 sat/vB) makes it a loss. The draft-2 formula p − 196 × r_m left out the rung the miner gives up.
- **The host first in the mempool** (rev369a RC1-M2). If the rung is out of mempools (evicted) and the host's package enters first, the rung can replace it only by paying the package's absolute fee plus 152 sat (BIP 125 rules 3 and 4). To block it, the host must pay more than p − 482. **It keeps at most about 480 sat**, again only with a sunk commitment. The resend of D-cover10-28 narrows the window to the moment the minimum fee drops.
- **No live rung: every tower down or run by the host, and the phone off for about a day (D).** Then the host needs no stretch at all. It pays its commitment and a calm timeout ((380 + 332) vB × 5 sat/vB) plus the prepaid path it publishes (1,670 for the solo tree, 5,420 for the 4-member tree). **That profits above about 5,200 to 9,000 sat**, for payments of any size: +4,770 / +1,020 at 10,000, +44,769 / +41,019 at 49,999. A 2,220-sat payment loses even here (−3,010). This is tower risk, not fee risk (`CLAIM-SAFETY.md` 6.3). G3's tower acknowledgement narrows it, but cannot remove a host-run tower, and under #359 4.3a one counting tower is enough to release.
- **Buying every block** (rev369a RC1-L3). Holding blocks above the top rung for D/2 = 72 blocks costs more than the payments of about 237,000 to 473,700 members robbed at once (`CLAIM-SAFETY.md` 1.4). Theoretical, but listed.
- **The member's own commitment.** It is a real hole in today's design, and the main finding of the re-checks: see 0.1a.

[CRITICAL] D-cover10-17. The sizes are byte counts, not measurements. HH-N14 and HH-N15 measure them on regtest (in CI).

### 0.1a The member's own commitment: the hole, measured, and the fix for 1.0

**The hole** (rev369a RC1-H1, rev369b R1-H1) [C, R; `model.py` L]:
- On the **member's** commitment, the host's timeout for a payment it offered is the direct single-key leaf `<host_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY OP_VERIFY <h> OP_CHECKLOCKTIMEVERIFY` (`channel.md` 4.3, "Received payment"). Nothing is pre-signed, there is no D and no ladder.
- The member's HTLC-success carries a fixed fee at R inside, 219 vB × R (`CLAIM-SAFETY.md` 5.3). A coinless member has nothing to raise it with.
- Once P-1 publishes, the success has M_safe + M_lag = 8 blocks of margin before h (`CLAIM-SAFETY.md` 1.5). Fees above R for about 9 blocks during the path, natural or bought, leave it unconfirmed at h.
- The host then spends its direct timeout (about 139 vB [E]). To replace the success in mempools, it pays at least 219 × R + 139 (BIP 125 rules 3 and 4), or the market rate if that is higher. It already has the preimage from the fulfil and has been paid upstream. So it **keeps p less one small fee, with no outbid of any ladder**.

**What the host pays and keeps** (host's net = p − max(139 × r, 219 × R + 139); r is the market rate at h, just above R at the least):

| Payment | R = 5: r = 6 / 10 / 20 / 50 / 100 sat/vB | R = 20: r = 21 / 50 / 100 / 200 |
|---|---|---|
| 2,220 | +986 / +830 / −560 / −4,730 / −11,680 | −2,299 / −4,730 / −11,680 / −25,580 |
| 5,000 | +3,766 / +3,610 / +2,220 / −1,950 / −8,900 | +481 / −1,950 / −8,900 / −22,800 |
| 10,000 | +8,766 / +8,610 / +7,220 / +3,050 / −3,900 | +5,481 / +3,050 / −3,900 / −17,800 |
| 20,000 | +18,766 / +18,610 / +17,220 / +13,050 / +6,100 | +15,481 / +13,050 / +6,100 / −7,800 |
| 49,999 | +48,765 / +48,609 / +47,219 / +43,049 / +36,099 | +45,480 / +43,049 / +36,099 / +22,199 |

- The host's fee is 1,234 at R = 5 when the market is just above R, and 4,519 at R = 20. **Every payment above that is profit** while the market stays below p / 139.
- The prepaid tree path and the member commitment's fee at R are the host's money, lost whether or not it keeps p.
- So 0.1's "costs more than the payment" is false here, and so is "they go to miners, not to your host".

**How the member's commitment gets on chain for a released, unsettled payment** [C: `CLAIM-SAFETY.md` 1.5, 5.3, CS-23c, D-claimsafe-17, -24; R]:

| Path | When | How often |
|---|---|---|
| P-1 under (b′), h as the route hint gives it | Never for a withheld payment: the route closes about one block after release, before the 3-block grace ends | 0 |
| P-1 under (b′), **h padded**: a wider-network payer's extra blocks, **or the host's own** | The route stays open after the grace. P-1 fires at the first block with the estimate at or below R/2, before `go_on_chain_by(h)` | An honest host withholds about 1 payment in 60,000 to 1,300,000 (`CLAIM-SAFETY.md` 1.5), times the padded share (unmeasured [U]). **A dishonest host chooses it:** as the last hop it sets h, and once it has the preimage it settles upstream at once, so it needs no margin of its own. It pads h and withholds [R] |
| P-1 under (b) | About 4 blocks of route are left after the grace | Every withheld small payment that sees the estimate at or below R/2 in those blocks |
| The explicit confirm (D-claimsafe-17) | The person chooses to publish while a payment is held | Default off; unmeasured |
| An HTLC-success from the member's commitment published for another reason, for a payment not yet released | The preimage appears on chain; the host fulfils upstream and races the success the same way | Whenever the wallet claims on chain from its own commitment (`gz_chcl_package`, built, not yet wired) |

**The other routes, and the rule that closes each** (fix round 3; rev369b R2-L1) [C]:

| Route | Closed by | Test |
|---|---|---|
| Crash recovery (a restart between the release and the settle) | `channel.md` 9.4 S4: the release record is journaled, as an anchored batch, before `update_fulfill_htlc`, so a restarted wallet knows the payment is released and (A) applies | HH-O5 |
| Restore from seed and journal (`exit.md` 6.7) and behind (12.2) | CN-9 and 12.3: a restored wallet never broadcasts or completes a commitment of a channel from before the restore; the claim on the host's commitment comes from the tower's claim blob | HH-O6 |
| Tower-held copies | A tower never publishes or completes the member's commitment (`spec/watchtower.md` line 507; `TOWER-BUILD.md` line 65; `exit.md` W2). Towers hold rungs for the host's commitment only | HH-O6 |
| Revoked member states | CN-8 and S2: the member never broadcasts a revoked commitment of its own. Revoked host states: the penalties take p + 330 + F (HH-C7) | HH-C7 |
| `host_fault`, `round_unfinished`, channel failure (`channel.md` 13.3), payee restart (`payment.md` 9, PM-16), a solo-tree sibling's exit or host forcing (RS-4b) | (A)'s wording, "none of `CLAIM-SAFETY.md` 1.5's table" | HH-O2, with payments below p_min |

- **P-1 needs R of at least about 2 sat/vB.** The estimate never falls below 1 sat/vB, so at the lobby default R = 0.1 (`channel.md` 6.2) the own route never opens.
- **How often fees then rise far enough** [M, crude; `model.py` L2]: of the blocks at or below R/2, the share followed by more than 8 blocks above R within the next 12 to 14 is 0.004% to 0.37%, depending on R and the series. The series are 72- and 147-block averages, which hide swings within a day, so the true share is higher. Per-block data is needed. [UNCLEAR] D-cover10-29.
- **So per incident the hole is rare, but a dishonest host can set it up on every small payment** (pad and withhold), and it pays whenever a natural rise catches one. Each attempt also costs the host the prepaid path the drop publishes (1,670 to 5,420 at R = 5), so by these crude shares it loses on average. The claim must still be true in every case, and here it is not.

**Plain Lightning has the same exposure** [S: BOLT 3 and BOLT 5, `lightning/bolts` master, read 2026-12-22].
- In BOLT 3's "Received HTLC Outputs" script, the branch commented "# To remote node after timeout." is `OP_DROP <cltv_expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_CHECKSIG`. It is a direct single-signature spend by the offerer, with `1 OP_CHECKSEQUENCEVERIFY OP_DROP` under `option_anchors`.
- BOLT 5, "HTLC Output Handling: Remote Commitment, Local Offers": once the output "has *timed out*", the offerer "MUST *resolve* the output, by spending it to a convenient address". This is a direct spend with no second stage.
- BOLT 3's second-stage HTLC-timeout exists only on the offerer's **own** commitment. Its locktime is `cltv_expiry` and its input nSequence is 1 under `option_anchors`. Its `to_self_delay` is on its **output**, for the revocation, so it gives the payee no extra time.
- Plain Lightning's answer is that the payee goes on chain early (its fulfilment deadline) and bumps its HTLC-success from its own on-chain wallet (anchors). **A payee with no coin has the same hole in plain Lightning**, and the BOLTs do not close it.

**The fix options** [R; sizes E]:

| Option | What it is | Closes the hole? | Cost |
|---|---|---|---|
| **(A) The hold, made absolute in 1.0 (recommended)** | While any commitment of the member's own carries a released, unsettled payment, the wallet never publishes that commitment (fix round 3: "any", not "the latest"; rev369a RC2-L2): no P-1, no explicit confirm, no leave-alone, none of `CLAIM-SAFETY.md` 1.5's table. It also never publishes an HTLC-success from its own commitment for any payment the host has not settled; on that commitment such a payment times out and the payer is refunded. Leaving runs to the channel output and waits (the drop) | **Yes.** The only commitment that can carry the payment is then the host's (the ladder, 0.1), or none (the payouts at E pay it) | **About 300–700 lines inside the gates' CE-3 piece**, which already touches these paths: `CLAIM-SAFETY.md` 1.5, 5.3, CS-23c, D-claimsafe-17 and -24; `exit.md` 6.1; `local-api.md` 16.3; `chan_claim.c`; `exitslot.c`. **The member loses** P-1, which takes away the host's choice of moment below p_min. 0.1 shows that moment gives no profit on the host's commitment, only spite at a loss, and under (b′) P-1 practically never fires anyway (D-claimsafe-24). It also loses the explicit confirm while a payment is unsettled, so the balance waits for the host's commitment or E (15 days on average, at most 33 plus the end-date hold; `CLAIM-SAFETY.md` 1.6). That is already the case for every payment of p_min and up, and for most small ones under (b′). No new refusal (#359) |
| (B) A second-stage host timeout with nSequence D on the member's commitment | The received-payment timeout leaf becomes 2-of-2. The member pre-signs the host's HTLC-timeout (version 3, zero fee, anchor, lock time h, input nSequence D), as CE-1 does on the host's commitment. A `channel.md` 4.3, 5.1 and CN-12/13 change, and a new signature from the member in every update | **No, it narrows it.** The host's timeout is valid at max(h, conf + D), so it needs fees above R for D = 144 blocks instead of about 9. There is no ladder on the member's commitment (`CLAIM-SAFETY.md` 5.2, not adopted), so after that it keeps p for about 332 × r | 2,000–3,500 lines, 1 to 3 weeks on 1.0's path. A departure from simple taproot channels' scripts, and a larger blob. **Not "like BOLT 3":** BOLT 3's delay is on the HTLC-timeout's output, for the revocation, not on its input |
| (C) Limit the payer's extra blocks (final-hop CLTV) | The member fails back a payment whose h is beyond tip + its final delta + a small tolerance, so the own route always closes before the grace | Only for the padded P-1 path. Not under (b), and not the explicit confirm | 100–300 lines. **A new refusal** (against #359): it refuses wider-network payers that add random extra blocks for privacy [U on how many do]. A "clamp" variant (the route treated as closed after the grace whatever h is) is (A) for P-1 alone |
| (D) Fold it into the release gates | A gate that refuses to release a payment below p_min whose own route would still be open after the grace | As (C) | As (C), and a refusal at release. **Delivering (A) inside the gates' CE-3 piece is how (A) ships**, so (D) is a delivery choice rather than a separate rule |

> **Fix round 4 (0W, D-cover10-38):** (A)'s absolute form is superseded by the hold with a way out: trimmed payments are exempt, the member may always leave now by its own copy (cost in 0W.2), the default policy waits while fees are high and leaves when calm, and a pending leave stops new releases. 0W.5 recommends option (B)'s delay in a cheaper form, a CSV of D on the host's direct leaf (about 300 to 800 lines), with which leaving costs only the sweep in calm.

**Recommendation: (A), shipped inside the gates' CE-3 piece, with tests HH-O1 to HH-O6 (6.4) failing first.** It is the only option that closes the hole. It is small, it costs the member nothing the host can gain, and it removes rules that under (b′) almost never act. It changes merged CLAIM-SAFETY decisions (D-claimsafe-17's explicit confirm, D-claimsafe-24's P-1), so it is the owner's to approve. **[CRITICAL] D-cover10-26.** Under N (5.6), "the absolute hold" is then already in place.

### 0.2 Recommendation for 1.0

> **Superseded by section 0R (round 3).** The owner's goal is now that members do not lose. Items 1 (the hold and the resend) and 5 (backing) stand. Item 2 (no B2) is replaced by capped cover at F = 20,000, allowance first (0R.8). Item 3 (N after 1.0) becomes an option after cover. The claim below is replaced by 0R.6's. Kept as draft 3's reasoning on the old goal.

1. **Close the member's-own-commitment hole in 1.0: (A), the absolute hold, inside CE-3** (0.1a; D-cover10-26). **Make the towers resend the top rung at once when the minimum fee drops or a conflicting spend appears**, inside TB-L4 (D-cover10-28).
2. **Do not ship B2 ("full cover").** Covering the 2019–2023 peak with a 5% margin (458 sat/vB) needs **F = 79,176 sat per channel**, 79% of `channel_sat`. It turns every seat into a 79,506-sat prize for a member colluding with a pool. It does not make small payers whole either: in a stretch above the payment's own claim rate the member still receives 660 sat (sections 2 and 3).
3. **Do not put N on 1.0's path. Build it, fixed, right after 1.0** (section 5.6). N is the no-retain timeout: below a fixed cap, the host's timeout destroys the payment instead of returning it.
   - What N buys is narrow. Below its cap, it removes the profitable exceptions left after (A): a dead or host-run tower, and the few hundred sats of a mining or first-seen host. It also allows a cleaner claim.
   - What it costs is certain and not yet measured. An honest host loses p on every honest on-chain timeout (25 to 250 sat per member a month at a silent rate of 1e-4 to 1e-3, unmeasured). A griefer with one seat can make the host destroy up to its cap per factory. It is 2,000 to 4,000 lines over 2 PRs, partly behind #354.
4. **When N is built,** it is "N fixed":
   - a fixed, co-signed cap of 10,000 sat;
   - a host-side limit of one pending covered payment per seat;
   - the absolute hold, already shipped by (A);
   - an overpay fail-back;
   - the host's destroy-and-CPFP policy.
   With all five it survives both reviews' holes, and griefing is at most 10,000 sat new per seat per factory (17,225 absolute at 5 sat/vB).
5. **Settle-later is a person's setting at most. Backing and the reserve opt-in ship as planned.**

**The public claim for 1.0, valid only with (A) and the resend shipped (section 6.2):**

> **Keeping a payment you received can't earn your host more than a few hundred sats, by our estimates.** In nearly every case it costs your host more than the payment: to keep one, it would have to outbid the claim that your watchtowers and your phone keep on the network. The exceptions, shown in the app: all of your watchtowers offline or run by your host, together with your phone offline for about a day; or someone buying every block for half a day, which costs more than robbing hundreds of thousands of people at once. If your host forces a small payment on chain while fees are high (for a 2,220-sat payment, above about 6 sat/vB for half a day, as on most days of 2024), network fees can take all but a few hundred sats of it, as they would on chain; above about 12 sat/vB for half a day, your host can make you lose all of it, but only by paying more than the payment to stop your claim. Your host can't gain from either. If you choose to leave before your host settles a payment, your wallet claims it from its own copy: within about 3 hours of your host stopping, in a calm market, that costs about 140 sats of it, and it can be lost if fees then stay high until the payment's expiry; after that, you can wait for your host or the end date, or give the payment up (fix round 6: 1.0 without the delay; with the delay of 0W.5, once MP-21 passes: at any time in a calm market, lost only if fees stay high for a day). That remaining risk is our **economic floor**: at most one payment per channel at a time, shown before you receive.

### 0.3 The other answers

**Did the designer talk about full LSP cover? No, not for in-flight payments or claims** (section 1).
- He put host money at stake against host theft in two ways: the reserve clients impose on the LSP, "to prevent theft attempts from being free" [S 1242/2:142-146], and the inversion's payout of the whole channel at the end date, his "deposit insurance coverage" [S 1242/2:315-326].
- He placed the cost of exits on the host [S 1242/1:46].
- **His nearest principle for small amounts:** "If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds" [S 1242/2:673-676].
  - It is a line in his draft account terms, about the **account balance** in a forced closure.
  - The mechanism he names is that the balance "will instead go to miners" [S 1242/2:1102-1105].
  - Section 0.1 shows that today's design already makes keeping a payment through the host's commitment a loss, and 0.1a's hold (A) keeps the member's own commitment off chain while it matters. N would extend his principle to in-flight payments by a different mechanism: the value is destroyed rather than paid to miners, so no miner has a bounty to collect. [DEVIATION] D-cover10-9 and D-cover10-23.
- B2 **extends** him: host money funding the member's claim fee is nowhere in his posts. [DEVIATION] D-cover10-2.

**Can a member with 0 sat steal?**
- **Under B2:** alone, +313 sat (today's figure). With a pool, F + 330 per seat per factory (79,506 at S23). Public broadcast pays from a 1.9% hash share (section 3).
- **Under N:** nobody profits **provided the host follows its destroy policy**: it broadcasts the destroy when valid and confirms it before its upstream expiry less a margin. A host that skips the destroy hands p to a sender-member pair, who were refunded upstream. What remains is **griefing**: per seat, min(Σ pending sub-cap payments, the receiving room) + the destroy fees + the close. That is up to 98,685 sat destroyed with no concurrency limit, and 10,000 with the host-side limit at a 10,000 cap (section 5.6).

---

## 1. The designer, on the LSP paying for closes, claims, fees, small payments and cover

All quotes were read raw on 2026-12-22 from `delvingbitcoin.org/raw/1143` and `/raw/1242` (posts by ZmnSCPxj only; 1143/33, 1143/35 and 1242/3 are not his). Both reviews re-checked every quote against the raw posts and found them exact.

### 1.1 What he wrote, by theme

**The goal and the asymmetry.**
- "We must ensure that the LSP cannot steal funds, i.e. it is not sufficient to have one-honest-member security assumption, unless every end-user can be their own single honest member." [S 1143/1:12]
- "We expect that the LSP outright owns more Bitcoin than any single client … the LSP has economies of scale in moving large amounts of Bitcoin onchain" [S 1242/1:39-40].
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46]

**The LSP pays for unilateral closes.**
- "What we need is a way to force the LSP to handle unilateral closes and pay for them if the client is so unsatisfied with LSP services that it decides a unilateral close is more palatable." [S 1143/26:9]
- "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." [S 1143/26:18]
- "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client." [S 1242/1:393]
- "tree node fees are default-paid by the LSP" [S 1143/13:11].
- "Our goal is that, if the client is unsatisfied with the performance of the LSP, the client can perform a unilateral exit at the expense of the LSP." [S 1143/16:236-238]

**Costs come back to clients.**
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; the same sentence in 1242/1:919]
- Feerate futures, "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42].
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93].

**Fees on commitments, and clients with nothing.**
- "the side that holds that commitment transaction is the one whose funds are deducted from for fees of that commitment transaction. Obviously this means that clients with 0 funds in the channel cannot pay for the commitment transaction, but if the client has 0 funds, it does not matter if the client cannot unilaterally close anyway. The extended drawback, however, is that the maximum fee the client can pay is limited by how much money they have in the channel (HTLCs they offerred may be garnished similarly)." [S 1143/21:21]
- "For the LSP side commitment transaction, use a P2A output so that onchain fees are paid exogenously … This allows the LSP to reduce its reserve requirement per channel to only provide security to the client in case the LSP tries to cheat." [S 1143/21:25-26]

**HTLCs the LSP offered to the client** (incoming payments, the case here).
- "For HTLCs offered by the LSP, we have already given the assumption that the LSP is capable of paying for onchain fees to do unilateral closes via exogenous fees. Thus, even though the LSP is only a forwarder, it can enforce the timeout on HTLCs it offered to the client." [S 1143/27:9]
- On a client's outgoing HTLC, "the LSP gains no advantage; either it knows the preimage or not" [S 1143/27:5].

**A reserve the client imposes on the LSP: host money against host theft.**
- "The LSP does not impose channel reserves on the client (i.e. 0% reserve on the client side, but non-0 on the LSP side) because the main purpose of the reserve is to prevent theft attempts from being free" [S 1242/2:142-146].
- "Assuming the LSP does not impose a minimum reserve, but the clients do impose a minimum reserve on the LSP, and the channels start with all funds owned by the LSP, then the LSP always has something to lose at the timeout." [S 1242/1:386]

**Deposit insurance: limited cover by default, the client's own reserve for more.**
- "The account has deposit insurance, which can be either limited coverage (for free, and the default) or unlimited coverage." [S 1242/2:258-259]
- "the limited coverage comes from the 'Inversion of Timeout Defaults' addendum … This total amount (which is the account limit plus a share of liquidity-in-stock) is always greater than the account limit at the start of a new SuperScalar, and ***is*** the deposit insurance coverage." [S 1242/2:315-326]
- "The deposit insurance is ***NOT*** provided by some third-party entity. It is enforced by the client app directly, using the funds shared between LSP and client." [S 1242/2:345-348]
- The unlimited tier's on-chain reserve: "***it is protection against the LSP misbehaving***, and thus should really not be handled by the LSP (and thus CANNOT be hidden by the LSP in its monthly maintenance fee --- we cannot trust the LSP to implement it correctly!" [S 1242/2:356-360]
- "FWIW, this only affects larger users; smaller users can live with the default limited deposit insurance coverage" [S 1242/2:373-375].

**Small amounts: the economic floor, and the LSP must not retain.** This is from his draft account terms in a UX note he calls very rough; the line before it says closure fees are "paid by you and deducted from your recovered account".
- "Onchain operations to enforce closure require a minimum amount. If your account balance is below the minimum amount after fees, force closure will not recover any of your funds, but neither will the LSP be able to retain your funds." [S 1242/2:671-676]
- "even if the user account balance is below this practical minimum, the LSP cannot get that balance in the forced account closure flow, and the balance will instead go to miners." [S 1242/2:1102-1105]
- His incentive framing: "an assurance that the service provider has no incentive to rug their funds until they have accumulated enough to own their own unique UTXO" [S 1143/16:210-212].

**Burns as the answer to a host that would take funds.** Both are **fee** burns: the value goes to miners.
- The old liquidity stock: "The clients can then retaliate by burning the `L` output to miner fees. Thus, the LSP is incentivized to always ensure that the latest version … gets confirmed" [S 1143/13:38].
- The "burn" transaction, "with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock" [S 1143/16:259-265]. He also warns there about the minimum transaction size (1143/16:261-262), which N must meet (5.6).

### 1.2 What he did not write

- **Nothing on a client's incoming HTLC whose claim it cannot afford.** His only words on LSP-offered HTLCs are about the LSP enforcing its timeout (1143/27:9). His zero-funds remark (1143/21:21) does not consider a client with zero balance and a pending incoming payment; its "garnished" is about HTLCs the client offered. [UNCLEAR] D-cover10-3.
- **Nothing on the LSP funding a client's claim fee, a "full cover", or insurance of in-flight payments.** His cover is the end-date payout (limited) plus the client's own on-chain reserve (unlimited).
- **No sizing to fee history.** His "limited coverage" is a fixed amount set at the start of a factory (1242/2:278-281).

### 1.3 B2 and N against him

| Point | His words | B2 | N |
|---|---|---|---|
| The LSP pays for closes | 1242/1:46, 1143/26:9, :18 | **Extends**: the host also pays part of the member's claim fee | **Matches**: no change to who pays the close |
| Client-imposed host money against theft | 1242/2:142-146, 1242/1:386 | **Same family**: host money at stake while a small payment is pending | **Same family**, at no capital: the host's timeout value is at stake |
| Cover limited by default | 1242/2:258-259, :373-375 | **Extends**: cover sized to fee history | Not cover: it denies the host and does not pay the member |
| Enforced by the client app | 1242/2:345-348, :356-360 | **Matches in letter** | **Matches**: the member signs only the destroying timeout |
| "neither will the LSP be able to retain your funds" (account balance; to miners) | 1242/2:673-676, :1102-1105 | Meets it up to r_c, for in-flight payments | **The nearest principle, extended** to in-flight payments below the cap, by a **different mechanism**: value destroyed, not paid to miners. [DEVIATION] D-cover10-23 |
| His burns | 1143/13:38, 1143/16:259-265 | — | **Different**: his are fee burns; N's `OP_RETURN` carries the value so that no miner collects it |
| The LSP's timeout on HTLCs it offered | 1143/27:9 | Unchanged (it returns p + F) | **Departs**: the LSP still enforces the timeout but no longer recovers the value. [DEVIATION] D-cover10-9 |
| Costs passed to clients | 1143/1, 1242/1:42, 1242/2:92-93 | The seat fee must carry capital and the miner exposure | The joining fee carries the honest loss and the griefing (5.6) |

---

## 2. Sizing options for B2

### 2.1 The options and F

**The rule.** F(p) = ⌈177 × r_c⌉ − (p − 330), and 0 where the payment's own plain ladder already reaches r_c [C: `CLAIM-FUTURE.md` 3.1; R]. The covered top rung is 177 vB (152 plus the 2-of-2 leaf's 25) [E]. The host's liquidity per channel is F at `htlc_min` (2,220), since S = 1.

**Which level is "2023-level"** [M, `model.py` G]: the highest 72-block level by year was

| Year | 2017 | 2018 | 2019 | 2020 | 2021 | 2022 | 2023 | 2024 (72-block) | 2025 | 2026 |
|---|---|---|---|---|---|---|---|---|---|---|
| Highest L72 (sat/vB) | 932 | 458 | 163 | 226 | 244 | 27 | 436 | 504 | 11 | 6 |

- The first draft read 435 and 506 from copies fetched 2026-12-22, which are not on this server. The 2026-12-20 copies, now committed as `tools/cover10/feeseries.csv` (section 9), read 436 and 504. mempool.space's "all" series regroups as it grows.
- **Sizes now carry a 5% margin over the measured peak** (rev369a L1, rev369b L2). The 2019–2023 peak + 5% is **458**, which is also 2018's peak, so the two readings of "2023-level" now give the same size. [DEVIATION] D-cover10-24; [UNCLEAR] D-cover10-1.

**The options** [R, `model.py` A]:

| Option | r_c (sat/vB) | Same top rate as a payment of | **F at 2,220 = the host's liquidity per channel** | USD at $50k / $100k / $200k | F at 5,000 / 20,000 / 49,999 | F / `channel_sat` |
|---|---|---|---|---|---|---|
| **S50** match the 50,000 floor | 326.8 | 50,000 | **55,950** | $28 / $56 / $112 | 53,170 / 38,170 / 8,171 | 56% |
| **S23** 2019–2023 peak + 5% | 458 | 69,946 | **79,176** | $40 / $79 / $158 | 76,396 / 61,396 / 31,397 | 79% |
| **S24** 2024 halving + 5% | 530 | 80,890 | **91,920** | $46 / $92 / $184 | 89,140 / 74,140 / 44,141 | 92% |
| **SALL** all history + 5% | 979 | 149,138 | **171,393** | $86 / $171 / $343 | 168,613 / 153,613 / 123,614 | 171% |

- Without the margin, S23 at 436 needs F = 75,282. The first draft's 75,105 was at 435.
- **1,000 sat is trimmed** (below `htlc_min`), so no allowance can attach to it (D-claimfuture-9). On a confirmed host commitment its amount is fee in every market [C: `channel.md` 4.5], so **the host never keeps a trimmed payment**.

### 2.2 The four zones for small payments, by year

The member pays today's plain rung under every option, so the burn zones do not change. B2 moves only the last zone: "above the top rate", where a host *can* keep the payment, at a cost above p (0.1). Shares of 72-block windows [M, `model.py` G2]:

**5,000 sat** (L 15.4, 4L/3 20.5, 2L 30.7):

| Year | Below L | L to 4L/3 | 4L/3 to 2L | **Above 2L (can keep, at a loss)** | Above r_c: S50 / S23 / S24 / SALL |
|---|---|---|---|---|---|
| 2017 | 0% | 0% | 0% | **100%** | 5.93% / 2.26% / 0.96% / 0 |
| 2018 | 72.74% | 7.76% | 3.48% | **16.02%** | 3.41% / 0 / 0 / 0 |
| 2019 | 44.16% | 13.75% | 13.09% | **29.00%** | 0 |
| 2020 | 28.28% | 9.69% | 11.68% | **50.35%** | 0 |
| 2021 | 51.35% | 2.65% | 6.30% | **39.71%** | 0 |
| 2022 | 92.38% | 7.26% | 0.36% | **0** | 0 |
| 2023 | 50.40% | 13.36% | 9.52% | **26.72%** | 0.58% / 0 / 0 / 0 |
| 2024 (72-block) | 61.78% | 10.95% | 10.80% | **16.48%** | 0.13% / 0.11% / 0 / 0 |
| 2025–2026 | 100% | 0 | 0 | **0** | 0 |
| 2017–2026 | 59.28% | 6.38% | 5.69% | **28.64%** | 1.04% / 0.25% / 0.11% / 0 |

**20,000 sat** (L 64.7, 4L/3 86.3, 2L 129.4), above 2L by year, 2017 to 2025–26: 51.71%, 6.92%, 0.66%, 2.23%, 2.26%, 0, 5.46%, 0.98%, 0; **7.29% for 2017–2026**.

**49,999 sat** (L 163.4, 4L/3 217.8, 2L 326.8), above 2L: 2017 5.93%, 2018 3.41%, 2023 0.58%, 2024 0.13%, otherwise 0; **1.04% for 2017–2026**. Under S23: 2.26%, 0, 0, 0.11%; 0.25% for 2017–2026.

**Reading it.**
- In 2025–2026 there was nothing to remove for payments of 5,000 and up: no 72-block level above 11 sat/vB.
- The burn zones are untouched by every option. A 5,000-sat payment in 2020 was in the "75% to all burned" zones 21% of the time, with or without B2.

### 2.3 Per factory life: how often a host could keep one, and what it would pay

A host that withholds one released payment can wait for a stretch until E (`CLAIM-SAFETY.md` 1.4, 4.2). Shares of 33-day lives (one starting each day) containing a 72-block stretch above the kept level, and the host's cost to keep it [M, R; `model.py` H, J]:

| Payment | Today, 2017–2026 / 2024–2026 | Today at D = 288 | B2 S50 | **B2 S23** | B2 S24 | B2 SALL | **N, cap 10,000** | **The host's cost to keep it, at least: commitment in the stretch / sunk** |
|---|---|---|---|---|---|---|---|---|
| 2,220 | **72.32% / 29.21%** | 69.95% / 25.99% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | **0 / 0** (by construction, with the hold) | **10,523 / 4,128** |
| 5,000 | **47.68% / 25.24%** | 46.54% / 17.96% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | **0 / 0** | **23,545 / 10,200** |
| 20,000 | **22.00% / 10.30%** | 20.54% / 3.40% | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | 22.00% / 10.30% (above the cap) | 93,808 / 42,963 |
| 49,999 | **7.53% / 6.14%** | 6.49% / 0 | 7.53% / 6.14% | **3.04% / 3.02%** | 2.77% / 0 | 0 / 0 | 7.53% / 6.14% (above) | 234,330 / 108,488 |
| 67,000 | 3.23% / 3.02% | 2.23% / 0 | 3.23% / 3.02% | 3.04% / 3.02% | 2.77% / 0 | 0 / 0 | 3.23% / 3.02% (above) | 313,966 / 145,621 |

- 3,681 lives from 2017 on the whole series, and 1,058 from 2024 on the 72-block series.
- **Check:** a 50,000-sat payment gives 7.53% / 6.14% here, against 7.55% / 6.23% in `NO-REFUSALS.md` 2.5 (a different loader).
- **Both fetches** (rev369a L1):
  - The first draft's copies gave S23 (at 435) 3.37% / 3.02%, and 2,220 today 72.28% / 29.15%.
  - The 2026-12-20 copies give S23 at 436 (strict, no margin) 4.27% / 3.02%. S23 at 458 gives 3.04% / 3.02%.
  - So the strict size sits on a knife-edge, and a margin is needed.
- **Read the shares with the last column.** Every cell of "today" is a stretch in which keeping the payment through the host's commitment costs the host at least 2.18 × (p − 330), more than p (0.1). The member's own commitment is not in these shares: 0.1a, closed in 1.0 by (A).

### 2.4 Host liquidity per member (B2)

- **Dedicated.** The host funds each channel with `channel_sat` + F. At S23 the lock per member is 101,765 + 79,176 = 180,941, which is **+78% capital**.
- **Competing.** F comes from the host's side while a covered payment is pending. A member that has received more than `channel_sat` − F − the commitment floor (1,315 at R = 5, #367) leaves no room for F: 42,735 at S50, 19,509 at S23 and 6,765 at S24. At SALL there is never room. **"Full cover" then holds only for a member's first 19,500 sat or so at S23.**
- `CLAIM-FUTURE.md` 3.3 counts F as locked "only while the payment is pending", which is the competing form. This note counts dedicated F for the whole life, because the competing form lapses. [DEVIATION] D-cover10-22.

### 2.5 B2's expected host cost per member per month

16-member factory, #367's break-even 670 sat a month at 5 sat/vB and 5% a year [B: #367 3.4]. Rates marked [A] [R, `model.py` C]:

| Option | Capital, dedicated, 5% / 10% | Honest closes | Griefing g = 0.1% / 1% a seat-month (each burns F) | Miner-colluding q = 0.1% / 1% / 5% (each takes F + 330) | Sum (5%, honest worst, g = q = 0.1%) |
|---|---|---|---|---|---|
| S50 | 233 / 466 | 0.01 .. 23 | 56 / 560 | 56 / 563 / 2,814 | 369 (+55% of 670) |
| **S23** | **330 / 660** | 0.01 .. 33 | 79 / 792 | 80 / 795 / 3,975 | **522 (+78%)** |
| S24 | 383 / 766 | 0.01 .. 38 | 92 / 919 | 92 / 922 / 4,612 | 605 (+90%) |
| SALL | 714 / 1,428 | 0.01 .. 71 | 171 / 1,714 | 172 / 1,717 / 8,586 | 1,129 (+168%) |

- The joining fee (up to 2,000 per factory in T1) less #367's break-even leaves 1,330 a seat. Less S23's capital, that is 1,000, which covers miner-colluding seats only up to q = 1.26% a seat-month. q has no data.
- **Units** (rev369b L4): this note counts g and q **per seat-month**. `CLAIM-FUTURE.md` 3.3 uses 0.1% to 1% **a year**, a factor of 12 lower. D-cover10-22.

---

## 3. Can a member with 0 sat steal F (B2)?

Per seat and factory, since a host commitment on chain ends the channel. p = 2,220 is the worst case; S23 numbers [R, `model.py` D].

### 3.1 Keeping unspent F: blocked by design
- The covered output's spends are:
  - the success leaf, now 2-of-2 (host-signed rungs under `SIGHASH_ALL`);
  - the host's timeout, returning p + F;
  - the revocation key path (revoked states only) [C: `channel.md` 4.3; `CLAIM-FUTURE.md` 3.1, 3.4].
- Every rung pays the member exactly today's plain-rung amount (`model.py --check` asserts it). **Gain: 0.**

### 3.2 A self-routed payment and a withheld fulfil
- **The lowest rung** gives **+313 sat** (the host-funded 330 anchor less rung 0's 17), exactly today's figure.
- **Burning the top rung** costs the member 1,560 and burns the host's 79,176: **griefing at 51 to 1**, with no gain to the member.
- The host also pays its own close each time (5,565 at 5 sat/vB, #367), as every forced close does today.

### 3.3 A member that mines, or colludes with a pool
- **The take:** F + p − 330 in fee, plus 660 kept, less p paid upstream, which is **F + 330 = 79,506 per seat and factory** at S23 (56,280 at S50, 171,723 at SALL).
- **Odds.** The top rung is valid from D/2; the take needs a block in the 72 blocks before the host's timeout. A 2% pool finds one 77% of the time, a 5% pool 98%. If no block is found, the try costs only routing fees.
- **Public broadcast** pays from a hash share of (p − 660)/(F + p − 330) = **1.9%**.
- **No pre-signed design removes this** without a consensus change (`CLAIM-FUTURE.md` 3.4a).
- **[U]:** no pool is known to rebate private high-fee transactions today.

### 3.4 Griefing the host's capital
- **Locking F** until the release deadline: at S = 1, one F per seat at a time.
- **Inflating the floor** (D-claimfloor-7) raises F up to A_max and the miner exposure to A_max + 330 (`CLAIM-FUTURE.md` 3.6).

### 3.5 Sybil seats
- n seats take **n × (F + 330) per factory life**: 1,272,096 for 16 seats at S23, 5.1 million for 64.
- The attacker pays n joining fees (at most 2,000 each in T1) and routing fees.

### 3.6 Host-side caps on B2

| Cap | Who can check it | Verdict |
|---|---|---|
| **S = 1 slot, A_max per payment** (terms, co-signed) | The member | **Works.** The only cap a member verifies |
| A smaller A_max | The member | Works, at less protection |
| Per factory: k covered payments pending | Host only | Weak (attacks are sequential) |
| Seasoning | The member, its own history | Weak; excludes the newcomer |
| A host budget per period | Host only | **Rejected as a member-facing promise:** "budget exhausted" cannot be verified |
| Lapse after j host commitments | On chain | **Rejected:** a thief lapses it with its own Sybil seats |
| Only while calm | Both | **Rejected:** the miner attack is best in calm |
| Pricing: q × (F + 330) a seat-month | — | Works up to q ≈ 1.26% within T1's room |

**Contrast with N** (rev369a D-cover10-7). B2's caps protect the member, so only member-verifiable caps count. N's concurrency limit (5.6) protects the **host**, so a host-only limit is acceptable there. [CRITICAL] D-cover10-6.

---

## 4. Build cost for 1.0

### 4.1 What B2 needs

| Area | Change |
|---|---|
| `channel.md` 4.5, 4.3 | The covered output holds p + 330 + F. A 2-of-2 success-leaf variant. A refund leaf |
| The host-presigned ladder | About 21 host rung signatures per covered payment **at its release** (about 1.4 kB), not per update (fix round 4, rev369b R3-M1; 0W.6). The member checks every one before it sends the fulfil |
| The host's HTLC-timeout (5.1, CN-12, CN-13) | Output 0 becomes p + F |
| `chan_rungs.c` (#354) | `gz_ch_claim_ladder` rewritten; `gz_ch_claim_ladder_ok` extended |
| Signer | A member rule for the new shape; a new host rule |
| Journal, restore | One record for the host's rung signatures. A seed alone no longer suffices |
| Towers | The claim blob is about 9.8 kB against 4.2 |
| Release gates | G2, G3, G4 and G5 extended |
| Terms | A_max and S, co-signed |
| Tests | Vectors, regtest, hostile cases, signet |

### 4.2 Size against the release gates, and what each delays

| Piece | Lines, code + tests [E] | PRs [E] | Depends on |
|---|---|---|---|
| Release gates G1–G5: #354 (+3,489 / −175, GitHub's count), #361 (+3,681 / −228), CE-2, CE-3, T-1 to T-3, the climb | 12,000–14,000 | 4 | — |
| **B2** | **6,000–9,000** | 3, plus a spec pass | #354's ladder, G2, G3, G5: the same files |
| **N fixed** | **2,000–4,000** | 2, plus a spec pass | The HTLC-timeout and CE-1 code of #354 and #361, the penalties, the tower's state blob and the hold. **Partly serial behind #354** |

**N fixed touches** (rev369a L4, rev369b L3):
- the spec: `channel.md` 4.6 (the term), 5.1, 7.3, 7.4, 10.3 and 11.2; `CLAIM-SAFETY.md` 1.5 and P-1; `payment.md` PM-15;
- `core/channel/chan_tx.c` and `chan_htlc.c` (the timeout shape);
- `chan_penalty.c` (no target-2 penalty on a destroyed output);
- `signer/chan_sign.c` and `policy.c` (one rule, at every commitment number);
- the tower's state blob (`signer/tower.c`; `channel.md` 11.2);
- `chan_claim.c` (the absolute hold);
- the host's destroy-and-CPFP policy and its upstream accounting;
- the cap term and its vectors;
- the overpay fail-back;
- the host-side limit;
- the restore of the destroying shape;
- vectors, a CI regtest and the HH cases of 6.4.

**What B2 would delay:** 3 to 6 weeks on 1.0's path [E]. **N fixed** would add 1 to 3 weeks, partly serial [E]. Hence 0.2's choice to build it after 1.0.

---

## 5. Alternatives and complements

### 5.1 Settle later in a spike

> **Re-derived in 0R.5 (round 3)**, with the release deadline h − A as the hold's limit, the payment's L or the cover's no-loss level as T, and losses measured against p. The table below is draft 3's (threshold: the payment's top rate; holds of 144 and 432 blocks).

The member holds an arriving payment unreleased while the 72-block level is above its own top rate [M, `model.py` I]:

| Payment | Must wait, 2017–2026 / 2024–2026 | Failed back after 144 blocks | after 432 | Lives exposed: release any time → only when calm, 2017–2026 | 2024–2026 |
|---|---|---|---|---|---|
| 2,220 | 46.5% / 14.6% | 43.8% / 13.3% | 39.9% / 12.2% | 72.3% → 47.7% | 29.2% → 16.9% |
| 5,000 | 28.6% / 5.6% | 26.9% / 4.7% | 24.2% / 3.6% | 47.7% → 26.5% | 25.2% → 20.6% |
| 20,000 | 7.3% / 0.3% | 6.2% / 0.1% | 4.9% / 0 | 22.0% → 15.8% | 10.3% → 10.0% |
| 49,999 | 1.0% / 0.04% | 0.8% / 0 | 0.5% / 0 | 7.5% → 6.5% | 6.1% → 6.1% |

**Weak.** The host can wait until E. In 2017–2023-type markets it would fail back a quarter to two-fifths of coffee payments. And since keeping a payment is already a loss to the host on its commitment (0.1, with (A) in 1.0), it guards mostly against spite. A person's setting at most (D-cover10-12).

### 5.2 Backing, 5.3 the coin reserve, 5.4 D = 288, 5.5 Fund A
- **Backing** (#347 4.3, #359 3) protects only with a balance; a 0-sat member has none.
- **The coin reserve** (about 66,700 sat on chain, #359 5.3) is an advanced opt-in, the designer's "unlimited deposit insurance".
- **D = 288** halves the 2024–2026 exposure of mid-size payments (20,000: 10.3% → 3.4%; 49,999: 6.1% → 0). It barely changes small ones, and is not available before #354's C_EXT_MAX change and I-2.
- **Fund A** (`CLAIM-FUTURE.md` 2): after the fee-paying tower; not 1.0.

### 5.6 N, the no-retain timeout ("N fixed", after both reviews)

**The rule** [P]:
- **Shape.** For a payment the host offered the member, with `amount_msat` / 1000 (rounded down) **at most `noretain_cap`**, the host's HTLC-timeout transaction pays output 0 to an `OP_RETURN` carrying output 0's value instead of the host's second-stage script.
  - Output 0's script is exactly the one byte `6a`.
  - The 330-sat keyed anchor stays. It is needed for the 65-byte minimum: the transaction is 104 non-witness bytes with the anchor and 61 without (rev369b M3).
  - Version 3, zero fee, as today.
  - The member co-signs it under `SIGHASH_ALL` and signs only this shape [C: `channel.md` 4.3, 5.1, CN-12].
- **The cap is a fixed channel term,** `noretain_cap`, co-signed at creation like D and A_max, the same at every commitment number. **10,000 sat for 1.0's successor** (D-cover10-10; rev369a M3, rev369b M2).
  - Both sides build identical bytes from the same term (CN-13).
  - A floating "p_min − 1" cannot work. The two sides could compute different shapes, and a member could raise its announced floor to widen its griefing reach.
  - Payments between the cap and p_min are protected by neither N nor the ladder's top rung on a high day. They keep 0.1's economics: keeping one costs the host more than the payment.
- **The signer rule:** every HTLC-timeout of a covered payment, at **every** commitment number, has the destroying shape. A later update cannot turn a payment back to the returning shape.
- **The absolute hold** (rev369a M2, rev369b H1). On the **member's** commitment, the host's timeout for a received payment is a single-key leaf with no pre-signed transaction (`channel.md` 4.3), which N cannot reach.
  - **This note now asks for the hold in 1.0, for every released, unsettled payment, whatever N does** (0.1a (A), D-cover10-26). The hole exists today without N (rev369a RC1-H1, rev369b R1-H1).
  - N inherits it unchanged: the member never publishes that commitment by any path while a released payment is unsettled, and it never publishes an HTLC-success from it for a payment the host has not settled.
  - The alternative, a 2-of-2 received-payment timeout leaf with a member-signed destroying HTLC-timeout, departs from simple taproot channels' scripts and grows the blob. [OPTIONS] D-cover10-18, superseded by D-cover10-26.
  - **With the hold, N survives.** The host's commitment is covered by the signed shape, and the member's commitment never goes on chain while it matters.
- **The overpay fail-back** (rev369b M1). PM-15 accepts an HTLC `amount_msat` above `amt_to_forward`, so a host could offer a 9,000-sat invoice as a 10,001-sat HTLC to escape the cap.
  - The member fails back (does not release) any payment whose invoice amount is at most the cap but whose HTLC amount is above it.
  - An amountless invoice is covered up to the cap by the HTLC amount.
  - [DEVIATION] from PM-15, D-cover10-20.
- **The host's destroy policy** (rev369a H1 (b)). The host broadcasts the destroy as soon as it is valid, at max(h, conf + D). It raises the child's fee so the destroy confirms before its upstream expiry less a margin: about 152 blocks under (b′), from the route-hint delta 342 = 46 + 152 + 144.
  - Why the policy is needed: the member always knows the preimage, and its success leaf on the host's commitment has no expiry. A host that skips the destroy hands p to a sender-member pair who were refunded upstream.
  - A host that knows the preimage never broadcasts the destroy (a host rule; it gains nothing). [OPTIONS] D-cover10-21.
- **The host-side limit** (rev369a H1 (a)). At most **k = 1** pending covered incoming payment per seat.
  - A second sub-cap payment for the same seat waits upstream (held) until the first settles, which takes seconds, or is failed.
  - It protects only the host, so the member need not verify it.
  - It is a host term, disclosed (class F, like R22, under #359). [OPTIONS] D-cover10-19.

**What it does.**
- **On the host's commitment, no host can keep a payment below the cap, whatever the fees, and no miner can collect it.** The host can still let the member's claim confirm when fees fall, or destroy the payment at D. Neither gains it anything.
- **It removes 0.1's profitable exceptions below the cap.** A dead or host-run tower, or a mining or first-seen host's few hundred sats, now leads to destruction, not to profit.
- **No capital, no host-presigned rungs, no claim-blob change.** A small restore change: the shape is rebuilt from the term.

**What it costs: N's griefing, priced per seat** (rev369a H1, rev369b H2) [R, `model.py` E].
- **The bound per seat and factory** is min(Σ pending sub-cap payments, the receiving room) + the destroy fees + the close.
  - The member accepts up to 4 pending incoming payments (`max_accepted_htlcs`, L3). The room is 100,000 − 1,315 = **98,685** (#367).
  - Each destroy is its own 332-vB package (TRUC allows one unconfirmed parent per child).
  - **New under N is only the destroyed value.** The destroy fee replaces the timeout fee the host pays today, and the close is today's.
- **The attacker's cost is about zero:** one seat (a joining fee of at most 2,000 in T1) and routing fees. Its payment is refunded upstream, and it needs no on-chain action: going silent is enough, and that looks exactly like an honest phone.

| Cap | k | Destroyed (new) | Absolute per incident at 5 sat/vB | at 50 | at 436 (2023 peak) | 16 seats at 5 sat/vB | Per member a month, g = 0.1% / 1% | g that fills the 1,330 room |
|---|---|---|---|---|---|---|---|---|
| **10,000** | **1** | **10,000** | **17,225** | 82,250 | 640,020 | 275,600 | **17 / 172** | **7.7%** |
| 10,000 | 4 | 40,000 | 52,205 | 162,050 | 1,104,276 | 835,280 | 52 / 522 | 2.5% |
| 49,999 | 1 | 49,999 | 57,224 | 122,249 | 680,019 | 915,584 | 57 / 572 | 2.3% |
| 49,999 | 4 | 98,685 | 110,890 | 220,735 | 1,162,961 | 1,774,240 | 111 / 1,109 | 1.2% |
| 66,999 | 1 | 66,999 | 74,224 | 139,249 | 697,019 | 1,187,584 | 74 / 742 | 1.8% |
| every untrimmed | 4 | 98,685 | 110,890 | 220,735 | 1,162,961 | 1,774,240 | 111 / 1,109 | 1.2% |

- **Stretch cases for the destroy** [M, `model.py` H2]. The host confirms the destroy at the cheapest block of its 152-block window, so it pays the highest level held for 152 blocks in the life:
  - 2024–2026: median 3, p90 60 and worst 236 sat/vB, which is 78,352 per destroy at the worst;
  - 2017–2026: median 25, p90 224 and worst 831 sat/vB, which is 275,892 per destroy at the worst.
  - Today the host pays the same fee for its timeout in the same window, out of the p it recovers.
  - After the upstream expiry, deterrence costs more: the host must outbid a member willing to pay up to p − 330. Hence the policy's deadline.
- **The honest loss** (rev369b M4). A phone silent between commit and settle past the host's deadline makes the host destroy p. That is 25 payments a month × the silent rate × min(cap, 10,000) = **2.5 / 25 / 250 sat per member a month** at 1e-5 / 1e-4 / 1e-3.
  - The rate has no source. The gates lengthen the window: G3 waits up to 10 minutes for a second tower, and mobile systems suspend apps within seconds.
  - **It must be measured on signet before N is adopted** (#367 7). At 1e-3 it is 37% of #367's break-even.
- **The one-slot form** (rev369b 2): the destroying shape only in the update just before the member's fulfil, by a per-payment flag the member checks.
  - Griefing per seat is one cap, as with k = 1, and the honest window shrinks to the N mark through the fulfil, G3's wait included.
  - It needs a protocol flag and an extra update per release, so it is larger to build (3,000–5,000 lines [E]). Kept as an option (D-cover10-19).
- **Revoked host states** (rev369a L3). Under N, output 0 of a revoked state's timeout is unspendable, so the target-2 backstop is gone. After D the host can spite-destroy a payment the member is owed if the target-1 penalty has not confirmed.
  - The host gains nothing. But the spec pass must state that target 1 alone confirms within D in the profile's design market.
  - [OPTIONS] D-cover10-25; HH-N11.
- **Multi-part payments** (rev369b L5). Under PW-17 the host gathers parts and offers the member **one** payment, so parts below the cap do not arise on the member's channel. The only multi-payment case is several concurrent payments, which k bounds. MT-71's later local multipath must apply the cap per part and k per seat.

**Flaws looked for, after the reviews** [R]:

| Path | Result |
|---|---|
| Success leaf (host's commitment) | Member key + preimage: blocked |
| Member's commitment | **Closed in 1.0 by the absolute hold** (0.1a (A), D-cover10-26) |
| Overpaying past the cap | **Closed by the fail-back** |
| An older state | A revoked state without the payment brings the `to_local` penalty. With it, see revoked states above |
| Cooperative close | Needs no pending payments: blocked |
| Renegotiation | Blocked by the signer rule at every commitment number |
| Host skips the destroy | The sender-member pair collects p: **the policy is required** |
| Several sub-cap payments at once | Bounded by k (or 4 × cap without it) |
| Trimmed payments | Unchanged: fee on chain, never the host's |

### 5.7 Strict mode
Refusing everything below p_min (D-wayout-9) loses nothing and refuses the coffee payer. A person's setting only.

### 5.8 The options compared

Per seat, 5 sat/vB unless stated [R, `model.py` K, E, J]:

| Option | Can a host profit from keeping a small payment? | Member-facing claim | Host capital | Griefing per seat and factory: absolute; new | Honest cost, member-month (silent 1e-4) | Build on 1.0's path [E] |
|---|---|---|---|---|---|---|
| Today's design (gates, floor, LH-1), without (A) | **Yes, on the member's own commitment** (0.1a: p − max(139 r, 219 R + 139)); otherwise with no live rung (p above about 5,200–9,000), or a few hundred sat with a sunk commitment | Not true as worded | 0 | close + timeout fee; p recovered | 0 | the gates |
| **Today + (A) + the resend** (gates, floor, LH-1) | Only with no live rung (every tower down or host-run and the phone off for a day: p above about 5,200–9,000), or at most about 480 sat with a sunk commitment | 6.2's 1.0 claim, exceptions named | 0 | close + timeout fee; p recovered | 0 | the gates, + 300–700 lines inside CE-3 and 100–300 inside TB-L4 |
| **N fixed, cap 10,000, k = 1** | No, below the cap | "Can't keep any payment below 10,000, whatever the fees" | 0 | **17,225; 10,000** | 25 (250 at 1e-3) | +2,000–4,000, 2 PRs, partly after #354 |
| N fixed, cap 10,000, no limit | No, below the cap | As above | 0 | 52,205; 40,000 | 25 | as above |
| N fixed, cap 49,999, k = 1 | No, below the cap | Below 49,999 | 0 | 57,224; 49,999 | 25 | as above |
| N on every untrimmed payment | No | Every untrimmed payment | 0 | 110,890; 98,685 | 25 | as above |
| N one-slot, cap 10,000 | No, below the cap | As N fixed | 0 | 17,225; 10,000 | less (shorter window) [A] | +3,000–5,000, a protocol flag |
| B2 at S23 (F = 79,176) | Above r_c only; a member with a pool profits | "Covered while F fits" | +79,176 a channel | 79,506 to a pool | capital 330 | +6,000–9,000, 3 PRs |
| Settle later in a spike | As today | As today; fails back a quarter to two-fifths of small payments in 2017–2023 markets | 0 | as today | 0 | small |
| A host-side limit k = 1 alone (no N) | As today (G1 already allows one release at a time) | As today | 0 | as today | 0 | small |
| **Today + (A) + the resend + backing + reserve opt-in; N fixed after 1.0** (recommended) | As "Today + (A)" in 1.0; no below the cap once N lands | 6.2's 1.0 claim, then the N claim | 0 | as today, then 17,225; 10,000 | 0, then 25 | the gates |
| B2 + N | No below N's cap; B2 adds 660 against spite | Covered | +F | pool take + N's | 25 + capital | both |

**Reading it.**
- The host-side limit is worthless alone and essential with N.
- Settle-later protects against spite only.
- B2 buys the least per unit of cost.
- N fixed with k = 1 is the best form of N. It buys a cleaner claim and removes two narrow profitable cases, at a certain honest loss and a priced griefing cost.

---

## 6. Recommendation, the claims, the owner's questions, the tests

### 6.1 Recommendation

> **Superseded by 0R.8 (round 3):** capped cover in 1.0 at F = 20,000, allowance first, with the hold, the resend, backing and settle-later at tA. 6.1 to 6.3 below are draft 3's, on the old goal; their Q2 (the hold), Q3 (the resend) and the HH-O and HH-R tests stand.

1. **1.0 ships the gates G1–G5, LH-1, backing and the reserve opt-in, plus (A) and the resend. No B2 and no N on 1.0's path.**
   - **(A), the absolute hold, inside CE-3** (0.1a, D-cover10-26). While a released payment is unsettled, the member's own commitment is never published and no HTLC-success is ever published from it. This closes the one case in which a host keeps a payment for a small fee.
   - **The resend, inside TB-L4** (D-cover10-28). The towers resend the highest matured rung every block, at once on every drop of their node's minimum mempool fee, and on seeing a conflicting spend.
   - With both, keeping a withheld payment costs a host more than the payment in every market, except as listed: no live rung (towers down or host-run with the phone off for about a day), a few hundred sats for a mining or first-seen host whose commitment is on chain anyway, and buying every block (0.1).
2. **N fixed is the first SAFE item after 1.0.** It is a fixed, co-signed `noretain_cap` of 10,000; k = 1 host-side; the absolute hold (already in 1.0); the overpay fail-back; the destroy policy. Its preconditions:
   - signet counters for the silent-phone rate (5.6);
   - a SAFE spec pass on `channel.md` 4.6, 5.1, 7.3, 7.4, 10.3 and 11.2, and `payment.md` PM-15;
   - the CI regtest and the HH cases of 6.4;
   - two reviews.
   If the owner prefers, it can be built beside the gates and enter 1.0 only if it clears every gate before they do. It must never delay 1.0 (Q1 (b)).
3. **B2 is not a default, ever.** If offered, it is an optional host term sized at S23 (458, F = 79,176), with A_max disclosed as the host's worst case per seat.
4. **Trimmed payments stay trimmed** (D-claimfuture-9). **Settle-later** is a person's setting at most.

### 6.2 The public claims

No "trust" and no "staking"; residuals are an "economic floor".

**For 1.0, only with (A) and the resend shipped** (D-cover10-14, -27). Not for publication before HH-O1 to HH-O6, HH-N15 and HH-R1 pass in CI:

> **Keeping a payment you received can't earn your host more than a few hundred sats, by our estimates.** In nearly every case it costs your host more than the payment: to keep one, it would have to outbid the claim that your watchtowers and your phone keep on the network. The exceptions, shown in the app: all of your watchtowers offline or run by your host, together with your phone offline for about a day; or someone buying every block for half a day, which costs more than robbing hundreds of thousands of people at once. If your host forces a small payment on chain while fees are high (for a 2,220-sat payment, above about 6 sat/vB for half a day, as on most days of 2024), network fees can take all but a few hundred sats of it, as they would on chain; above about 12 sat/vB for half a day, your host can make you lose all of it, but only by paying more than the payment to stop your claim. Your host can't gain from either. If you choose to leave before your host settles a payment, your wallet claims it from its own copy: within about 3 hours of your host stopping, in a calm market, that costs about 140 sats of it, and it can be lost if fees then stay high until the payment's expiry; after that, you can wait for your host or the end date, or give the payment up (fix round 6: 1.0 without the delay; with the delay of 0W.5, once MP-21 passes: at any time in a calm market, lost only if fees stay high for a day). That remaining risk is our **economic floor**: at most one payment per channel at a time, shown before you receive.

**The claim, case by case** (every case either review listed):

| Case | True? | Why |
|---|---|---|
| The host's commitment in a stretch | Yes | At least 2.18 × (p − 330) > p (0.1) |
| The host's commitment already on chain (sunk) | Yes | The timeout package must still beat the top rung (−1,908 at 2,220) |
| A predictable spike (halving), commitment in calm | Yes | The rungs reach the top by conf + 67 < D; the timeout must still beat the top rung |
| **The member's own commitment** (P-1 under (b), a padded h from a payer or the host, the explicit confirm, an on-chain HTLC-success from it) | **Yes only with (A)** | (A) keeps it off chain while a payment is unsettled, and never puts a preimage on chain from it (0.1a). Without (A), false: the host keeps p − max(139 r, 219 R + 139) |
| Several pending payments | Yes | G1 allows one released payment per channel. An unreleased payment cannot be kept: the host has no preimage and the sender is refunded |
| Zero balance, no reserve | Yes | The ladder pays from p itself. P-1's host-funded path is gone with (A) |
| Towers with fixed rungs, phone asleep | Yes, **with the resend** | The top rung must be in miners' mempools. TB-L4 resends every block; D-cover10-28 adds a resend at every drop of the minimum fee and on a conflicting spend. A host first in the mempool keeps at most about 480 sat, only with a sunk commitment ("a few hundred sats") |
| Towers offline **or run by the host**, phone off for about a day | **Exception, shown** | No live rung: profit above about 5,200 to 9,000 sat (0.1) |
| A host that mines, or pays a pool out of band | Yes, within "a few hundred sats" | 330 − 44 r_m, at most about 290, only with a sunk commitment (0.1, `model.py` J2) |
| Buying every block | **Exception, shown** | Pays only above about 237,000 simultaneous victims (`CLAIM-SAFETY.md` 1.4) |
| Revoked states | Yes | The penalty takes everything. The target-2 backstop exists in 1.0 |
| I-2: a payment admitted without its window | Yes | No own route, so it is held and carried by the host's commitment |
| **The person leaves now** (fix round 4, 0W) | **Exception, shown**, by the person's choice or the calm policy | The claim runs on the member's own copy without cover. **In 1.0 (without the delay):** leaving from a calm block within about 20 blocks (3 hours) of the drop keeps p less about 140 sat; if fees then stay above the copy's coinless rate until h, or if the member leaves later (after h), the host takes p for 469 to 1,564 sat (`model.py` W1, W2); at R = 5 there was no such calm block after 78% of 2024's releases (W4). [With the delay, once MP-21 passes: at any time in calm, lost only if fees stay high for 144 blocks.] The claim's text says the 3-hour window first, and the delay only in brackets (fix round 6; rev369a RC5-L5) |
| Fees between L and 2L, or above 2L | Yes, as worded (fix round 3) | Fees take from about half to all but 660 sat. **Above 2L (12.4 sat/vB at 2,220) the member can lose all of p**: in the spite branch the host times out at a cost above p and the value goes back to its output **at a loss to the host**. The claim now says so ("your host can make you lose all of it, but only by paying more than the payment"; rev369a RC2-M2, rev369b R2-M1), and "goes to miners" is not said (rev369b R1-M1) |
| How often fees are that high | Yes, as worded | For 2,220 sat, L = 6.2 sat/vB. 2024: 20.1% of 72-block windows in L to 2L and 42.8% above 2L, so 63% (`model.py` G3; rev369a RC1-M3) |
| Byte counts | Labelled | "by our estimates" is in the quoted text (rev369a RC1-L1, rev369b R1-L2) |

**Without (A)**, the 1.0 claim must instead name the exception: "…or a payment your wallet claims from its own copy of the channel, which your host can keep for a fee of about 1,200 sats". This note does not recommend shipping that.

**Once N fixed is merged and tested** (bracketed figure = the cap):

> **Your host can never keep a payment below [10,000] sats that you received, whatever the network fees.** If it stops cooperating, such a payment can only be claimed by you or destroyed. For larger payments, keeping one can't earn your host more than a few hundred sats, by our estimates (exceptions shown in the app). If your host forces a small payment on chain while fees are high, network fees can take all but a few hundred sats of it, as they would on chain, or all of it if your host pays more than the payment to stop your claim. That is our **economic floor**, shown before you receive.

### 6.3 Questions for the owner

> **Fix round 4:** Q-hold and Q-setting (0W.9) replace Q2. **Round 3:** Q11 (0R.8, [CRITICAL] D-cover10-35) replaces Q1 and Q10. Q3 stands. Q4 to Q8 (N) apply only if N is taken up after cover.

1. **What ships in 1.0 against host theft of small payments?**
   - (a) Today's package, plus (A) inside CE-3 and the resend inside TB-L4, with 6.2's 1.0 claim; N fixed after 1.0. (**Recommended:** with (A), keeping costs the host more than the payment except as disclosed; N's honest loss is unmeasured; 1.0 is not delayed.)
   - (b) As (a), with N fixed built beside the gates, in 1.0 only if it clears every gate first.
   - (c) B2 at S23, F = 79,176, as a host term.
   - (d) B2 at S50, F = 55,950.
2. **The member's own commitment in 1.0** (0.1a; D-cover10-26). **[CRITICAL]**
   - (a) (A), the absolute hold: no P-1, no explicit confirm and no leave-alone publication while a released payment is unsettled, and no HTLC-success from the own commitment for an unsettled payment. Inside CE-3, 300–700 lines. (**Recommended:** the only option that closes the hole. It costs the member nothing the host can gain, and under (b′) P-1 practically never fires.)
   - (b) A 2-of-2 received-payment timeout with nSequence D on the member's commitment (2,000–3,500 lines on 1.0's path). It narrows the hole to fees above R for 144 blocks; it does not close it.
   - (c) Fail back payments with a padded h (a new refusal; leaves (b) and the explicit confirm open).
   - (d) A release gate refusing such payments (as (c), refused at release).
   - (e) Nothing, and name the exception in the claim (6.2, "Without (A)").
3. **The rung resend in 1.0** (D-cover10-28).
   - (a) In TB-L4: every block, at once on every drop of the node's minimum mempool fee, and on a conflicting spend, until the rung confirms or the output is spent. (**Recommended:** 100–300 lines; it bounds the first-seen host to a few hundred sats.)
   - (b) Every block only, as TB-L4 says today.
4. **N's cap, when built.**
   - (a) 10,000, a fixed co-signed term. (**Recommended:** coffee-size; griefing 10,000 new per seat.)
   - (b) 49,999, fixed.
   - (c) Every untrimmed payment, up to the room (98,685 per seat).
   - (d) A per-host term between 10,000 and 49,999, co-signed and shown on the join screen.
5. **N's griefing bound.**
   - (a) A host-side limit of k = 1 pending covered payment per seat, a disclosed host term. (**Recommended:** cheap, and needs no member check.)
   - (b) The one-slot protocol flag (one cap per seat, and a shorter honest window, at 3,000–5,000 lines).
   - (c) None: up to 4 × cap per seat.
6. **A payment overpaid past N's cap.**
   - (a) The member fails it back when the invoice amount is at or below the cap. (**Recommended:** closes the host's escape; rare for honest senders.)
   - (b) Accept it as uncovered and show it.
   - (c) Decide by the invoice amount through the one-slot flag.
7. **Who carries N's costs** (honest 2.5 to 250 sat per member a month; griefing 17 to 172 at k = 1)?
   - (a) The host, priced in the joining fee. (**Recommended:** fits T1's 1,330 room up to g ≈ 7.7%.)
   - (b) Members, through a seat deposit (excludes the newcomer).
8. **Towers under N.**
   - (a) Keep the climb (G-1, G-5). (**Recommended:** the member keeps at least 660 against spite, and destroys will happen.)
   - (b) A patient mode, which risks a spiteful destroy at D.
9. **The 1.0 public claim** (D-cover10-14, -27).
   - (a) 6.2's 1.0 text, bound-based ("can't earn your host more than a few hundred sats"), with (A) and the resend, published only after HH-O1 to HH-O4, HH-N15 and HH-R1 pass. (**Recommended:** true in every case both reviews listed, with the exceptions named.)
   - (b) "Your host can't make money by keeping a payment" with the mining and first-seen few hundred sats as named exceptions.
   - (c) A shorter form linking to the in-app disclosure.
   - (d) Only #359's economic-floor text, with no cost statement.
10. **B2, if it is ever offered.**
    - (a) Never as a default; an optional host term at S23 = 458 (F = 79,176). (**Recommended.**)
    - (b) S50 (55,950), smaller and cheaper, but it does not cover 2023.
    - (c) Not at all.

### 6.4 Tests, failing first (HH-O and HH-R for 1.0's CE-3 and TB-L4; HH-N for the N PRs; none is run by this note)

| ID | Case | Expected |
|---|---|---|
| HH-N1 | The host asks for the returning shape for a sub-cap payment | The member refuses to co-sign; nothing is signed; the channel fails (13.3) |
| HH-N2 | A later commitment number re-shapes a covered payment's timeout | Refused by the signer rule at every number |
| HH-N3 | `amount_msat` at cap − 1, cap and cap + 1 sat, and cap × 1000 + 999 msat | Covered, covered, returning, covered (rounded down); both sides build identical txids (CN-13) |
| HH-N4 | The member withholds its fulfil on one sub-cap payment | The host goes on chain, broadcasts the destroy at max(h, conf + D) and confirms it before the upstream expiry less the margin; then it fails upstream; its books show −p − fees |
| HH-N5 | Several sub-cap payments withheld at once | Without k: all destroyed by one close, at most min(4 × cap, room). With k = 1: the second is held upstream until the first settles, and is never offered concurrently |
| HH-N6 | The member's success claim after the host's upstream has timed out, racing the destroy | The policy confirmed the destroy first. With the destroy deliberately delayed, the member collects p: logged as the policy's failure |
| HH-N7 | The destroy package under-bid in a stretch | The host raises the child's fee before the deadline and the destroy confirms in the window |
| HH-N8 | A host that learned the preimage | The host engine never broadcasts the destroy. A tampered host can still destroy (spite at a cost), with no gain |
| HH-N9 | The member's commitment with a released covered payment | No path publishes it (P-1, override, leave-alone and every row of `CLAIM-SAFETY.md` 1.5). A tampered wallet that publishes it shows the host's direct timeout returning p: the documented residual |
| HH-N10 | Invoice 9,000 with HTLC 10,001; invoice 9,000 with HTLC 10,000; an amountless invoice with 10,000 and 10,001 | Failed back without release; covered; covered; returning |
| HH-N11 | A revoked host commitment with a sub-cap payment, target 1 delayed, the N-timeout published at conf + D | The output is destroyed; the host gains nothing; the profile's target-1 timing check holds |
| HH-N12 | Restore from seed and journal with a covered payment pending | The destroying shape is rebuilt from the term; txids match |
| HH-N13 | A phone silent past the deadline (honest) | The host destroys. Signet counters record the event by cause (the silent rate, 5.6) |
| HH-N14 | **Regtest, in CI** (no bitcoind on this server) | The builder's real bytes, on Core 28.0 and the current release, with `-acceptnonstdtxn=0`. `testmempoolaccept` of the N-timeout alone is rejected (zero fee). `submitpackage` with its anchor child is accepted and reaches a second node over p2p (1p1c). The conflict with the member's success rung follows TRUC replacement. The package is mined. Negative case: without the anchor (61 bytes), `tx-size-small`. A `-datacarrier=0` node rejects it (documented). The measured vsizes of the timeout, N's timeout and the child are checked against 196 / 163 / 169 |
| HH-N15 | **Regtest, in CI: today's outbid** (backs 0.1) | With the member's top rung in the mempool, the host's timeout package (with the smallest, 136-vB child) is rejected below the rung's feerate or below p − 330 + the incremental fee, and accepted above both. The measured vsizes of the smallest child and of the host's direct timeout on the member's commitment are checked against 136 and 139 |
| HH-N16 | The host-side limit k = 1 | The term is disclosed. The second sub-cap payment waits and settles after the first, and is never refused by the member |
| **HH-O1** | **1.0 (A); fix round 4: the hold with a way out.** Expected unchanged for every trigger of 1.5's table; only the way out (HH-W1, HH-W2) publishes the member's copy. A payment below p_min, h padded so that the own route is still open after the grace (once by a payer's extra blocks, once by the host offering h above the onion's value), released, host withholding; the estimate falls to R/2 after the grace; then fees above R for 9 blocks | The member's commitment is never published; the drop publishes the tree path only; nothing is lost in the fee rise; the payment is later paid by the host's commitment (the ladder) or at E. Fails today: P-1 publishes, and the host's direct timeout takes p for 219 R + 139 |
| **HH-O2** | **1.0 (A); fix round 4: each trigger still stops at the channel output, and each offers "leave now" with its cost.** The explicit confirm, `user` leave, `host_silent`, `close_unanswered` and `gate_failed`, each with a released, unsettled payment. Fix round 3 (rev369a RC2-L2): each again with a payment **below p_min**, and also `host_fault`, `round_unfinished`, channel failure (13.3), payee restart (PM-16), a solo-tree sibling's exit and host forcing (RS-4b), restore (6.7) and behind (12.2), each with a payment below p_min and one at p_min or above | Each runs to the channel output and waits; the response names the hold; `gz_chcl_package` returns `GZ_CHCL_E_HELD`; the own commitment never appears |
| **HH-O3** | **1.0 (A).** The member's commitment published for another reason (leave with no released payment) while an incoming payment is pending and unreleased | No HTLC-success is broadcast and the preimage never appears on chain; the payment times out to the host, which fails it upstream; the payer is refunded |
| **HH-O5** | **1.0 (A), crash recovery** (fix round 3; rev369b R2-L1). A crash after S4 journals the release and before the host settles; on restart, each leave reason in turn | The own commitment is never published; the wallet reads the release record and applies the hold; the payment is later paid by the host's commitment or at E |
| **HH-O6** | **1.0 (A), restore** (fix round 3; rev369b R2-L1). Restore from seed and journal with a released, unsettled payment; the host's commitment then confirms | No own commitment is broadcast or completed (CN-9, 12.3); the claim comes from the tower's claim blob; the tower never publishes the member's commitment |
| **HH-O4** | **1.0 (A), the documented residual.** A tampered wallet that publishes its own commitment for a released payment, with fees above R for 9 blocks | Without the delay: the host's direct timeout confirms at h with a fee of at least 219 R + 139 and keeps p: logged as the residual (0.1a). With the delay (D-cover10-40): the timeout is non-final until max(h, conf + 144); the success confirms first once fees fall to its rate within those 144 blocks |
| **HH-R1** | **1.0, the resend (D-cover10-28), regtest in CI.** A full mempool evicts the member's top rung; the host's commitment is on chain; the minimum fee then drops; the host broadcasts its timeout package first, once at a low fee and once paying p − 400 | The tower resends the rung within the same block as the drop and on seeing the conflicting spend. The rung replaces the low-fee package; it cannot replace the p − 400 package, so the host keeps at most about 480 sat less its commitment: as `model.py` J2 |
| **HH-C1** | **Round 3, capped B2 (allowance first).** Vectors for every rung at F = 5,000, 20,000 and 55,950, p = 1,000 (untrimmed), 2,220, 20,000, 49,999 | The member pays max(0, fee − F), capped at p − 330; the refund F − a when at least 330, else dropped (177 vB); `model.py --check`'s split matches the builder's to the satoshi |
| **HH-C2** | **Amended in fix round 4** (rev369b R3-M1). A host commitment carrying a covered payment without F, with a wrong F, or with a wrong timeout value, at co-signing; then, at release, the host's rung signatures for that commitment missing, late (past T_cov = 60 s) or invalid | At co-signing: the member refuses to co-sign; nothing is signed; the channel fails (13.3). At release: no rung signature is checked or expected before release (none travel with `commitment_signed`); a missing, late or invalid set is **cover denied**: the payment is not released covered, the attention code names the host, and the three-mode setting decides (HH-W6) |
| **HH-C3** | The host's HTLC-timeout of a covered payment | Output 0 is p + F; the member checks the value before signing (CN-12, CN-13) |
| **HH-C4** | A withheld covered payment; the host's commitment confirms; the market held at tA − 1 sat/vB, then at tA + 5 | The claim confirms; the member receives at least p at tA − 1, and p + 330 − (fee − F) above tA; the refund pays the host's refund script |
| **HH-C5** | **Restated per seat in fix round 5** (B withdrawn, D-cover10-42; rev369a RC4-L3, rev369b R4-L2). A free burn: a member withholds its own routed covered payment, released with signed rungs, and broadcasts the highest rung it pays nothing on | It is mined; the host's books show the allowance spent (at most F + 330) and its close; that seat's channel ends, so the host's worst case is F + 330 once per seat; no other seat's cover, terms or counts change; no factory-wide count exists or moves |
| **HH-C11** | **Restated per seat in fix round 5.** In a spike above tA, settle-later holds two covered payments of one seat unreleased; a third covered payment arrives | All three are offered covered; an unreleased payment has no rungs and counts against nothing (S counts only covered payments with signed rungs, not yet settled; k_c counts a covered release at release); when calm they release one at a time (S = 1, G1), each covered, and k_c rises by one at each release |
| **HH-C12** | **Restated per seat in fix round 5.** Two seats each receive a self-routed covered payment and leave it pending, unreleased, until h − A, repeatedly | Neither seat's S or k_c moves; every other seat's payments stay covered throughout (there is no shared count); each held payment fails back at h − A and its F returns with the timeout (HH-C15) |
| **HH-C13** | **Restated per seat in fix round 5.** S = 1 at its edge: two covered releases at once in one seat; and one covered release at once in each of 16 seats of one factory | In the one seat, the first signs rungs and the second waits until it settles (G1), then releases covered; across 16 seats, all 16 are covered at once, the host's exposure is 16 × (F + 330) = 325,280 as disclosed, and no seat's outcome depends on another's |
| **HH-C14** | **Restated per seat in fix round 5.** A payee that receives its rungs and then neither fulfils nor answers (a silent phone, or a griefer) | The host forces after its patience (I-2) and its timeout resolves the payment on chain; that seat's covered release counted once in its k_c at release, its S is freed when the claim resolves; the seat's channel ends; the host's worst case for it is F + 330; no other seat's count or cover changes |
| **HH-C15** | **Fix round 4** (rev369b R3-M1). A covered payment held unreleased (settle-later, or a member that withholds its own routed payment) when the host's commitment confirms; the member knows the preimage | No valid rung exists (the host signs rungs only at release); the member cannot spend the 2-of-2 success leaf; nothing of F is burned; the host's timeout takes p + F at max(h, conf + D); no budget or seat count moves; **late case (fix round 6, LH-1 #360 4.10; only if LH-1 (b) is adopted):** on a host commitment confirmed after E − D_late − 1 the late ladder takes p + 330 + F less a rung |
| **HH-W1** | **Fix round 4, the hold with a way out (0W).** The host stalls after release: it withholds its revocation, answers nothing, publishes nothing. Runs: (i) #368's monitor high throughout to h; (ii) calm from the drop on, more than 24 blocks before h; (iii) calm only from h − 20; (iv) with the delay of 0W.5, calm only after h | (i) The wallet waits; nothing but the drop is published; the payment stays claimable on the host's commitment and at E. (ii) The policy leaves: path, own copy, HTLC-success, all before h; the member ends with p less the sweep; the host's direct timeout is never valid. (iii) Without the delay the wallet waits (fewer than 24 blocks left) and offers "leave now and give up p"; with consent, the host's direct timeout takes p for at least 1,564 at R = 5 (`model.py` W1). (iv) The copy confirms after h; the host's direct timeout is rejected as non-final until conf + 144; the success confirms first; the member ends with p less the sweep |
| **HH-W2** | The person leaves now: once in calm before h, once after h without the delay, once after h with it, once in a spike that lasts until h, each for 2,220 and 20,000 sat | Before h in calm: p less the sweep (2,083 and 19,863 at 1 sat/vB). After h without the delay: the screen reads "give up p sat" before anything is broadcast; with consent, the host takes p (the documented cost). After h with the delay: p less the sweep. In the spike without the delay: nothing confirms until fees fall; the host takes p once its 139-vB timeout costs less than p; with the delay: p less the sweep once fees fall |
| **HH-W3** | Back-to-back payments: the host settles a withheld payment just as the person asks to leave, then offers new payments; and a pending leave across a restart | From the leave decision (journaled) no new payment is released; each unreleased one fails back with the reason "leaving" (counted apart from #359's refusals, D-cover10-46); the host cannot re-arm the hold; after a restart the decision stands |
| **HH-W4** | Trimmed payments: a 1-sat and a 2,219-sat payment released and withheld; a covered 1,000-sat payment untrimmed by D-cover10-33, withheld | No hold for any of them: leaving runs at once; on the member's copy each is trimmed and its amount goes to fees; the host gains nothing; the covered 1,000-sat payment is untrimmed only on the host's commitment, and both sides build identical txids (CN-13) |
| **HH-W5** | Each setting mode, with an uncovered untrimmed payment: Smart with locked backing of at least min(p, 50,000), Smart without it, Smart under the zero-balance gate, Always, Never; and a trimmed payment under each | Smart with backing: released, shown "backed by your balance". Smart without, and under the gate: returned with `update_fail_htlc` before the secret leaves, reason "no host cover", counted as a class F refusal (D-cover10-44). Always: released, with the notice. Never: returned. A trimmed payment: released under every mode (outside the setting) |
| **HH-W6** | Cover denied: the seat's terms say covered, and the host sends no rung signatures, sends them late (past T_cov), or sends one invalid | Never released as covered; never silently released uncovered; the attention code names the host; the setting decides as HH-W5; under Always the activity shows "your host declined to cover this payment" |
| **HH-W7** | The per-seat terms at their edges: N_s − 1 and N_s settled payments; k_c and k_c + 1 covered releases in one period; a host that signs rungs beyond the terms | Uncovered by the terms at N_s − 1 and at k_c + 1 (the setting decides), covered at N_s and at k_c; the member's count equals the journal's; extra cover beyond the terms is accepted; no other seat's state changes any outcome |
| **HH-W8** | The locked watcher with a withheld payment, the phone asleep; the calm condition then holds | The watcher never publishes the member's copy (it cannot: it needs the member's signature at broadcast); it publishes the drop and wakes the wallet; the wallet's policy leaves once the person unlocks it (the key file opens only at unlock, `exit.md` W1) |
| **HH-W9** | **Rewritten in fix rounds 5 and 6** (0W.4a; rev369a RC5-L4). Restore from seed and journal with a released, withheld payment: (a) on the same device, the guard's `own_high` equal to the journal's latest copy; (b) the same, with the journal one copy behind the guard (`own_high` > n: proven stale); (c) on a new device with no guard; (d) a guard with `own_high` < n | (a) The way out of 0W.1 is offered and the policy applies; leaving completes the journal's copy with what the journal holds (D-cover10-47; this case depends on its resolution), sends no `channel_reestablish`; the member ends with p less the sweep in calm. **(b) "Leave now" is not offered and nothing publishes copy n**, by any trigger, timer or input; the screen states the copy is older than the latest and that publishing it would lose L; the wallet sends `close_request` and waits for the host's commitment or E; asserted: no broadcast of copy n, the held payment paid by the host's commitment (ladder and cover) or at E. (c) No automatic leave; "leave now" is offered only with the "may be older" text; with consent the copy is published (if it was revoked, the host's penalty takes the balance, asserted as the documented risk); without consent the wallet waits for the host's commitment or E and says why. (d) An attention code; treated as (c), never as (a) |
| **HH-W10** | **The delay of 0W.5, vectors and a regtest in CI.** The member's commitment with a received payment, the host's commitment with a member-offered payment | On the member's commitment the timeout leaf has `144 OP_CHECKSEQUENCEVERIFY`; the host's direct spend with nSequence 143 is rejected (non-BIP68-final), and with 144 is accepted after h; on the host's commitment the member's own timeout leaf keeps `1 OP_CHECKSEQUENCEVERIFY`; both sides build identical txids. The host-side rule is tested by HH-W11 to HH-W13 (0W.5a) |
| **HH-W11** | **Rewritten in fix round 6** (rev369b R5-M1, rev369a RC5-L2): **the replacement reaches miners.** Part of MP-21 (0W.5b), CI; fails without rule (i)'s step 3. Nodes A (the miner, holding the member's copy), B (the host's) and M (the member's, connected to A only), connected only by p2p; the host never calls RPC on A. An unreleased self-paid payment under (b′) with the delay; at h the member's copy and a 1,000-vB TRUC child at 1 sat/vB below the market are submitted on M and sit in A's mempool; the host submits its package on B only. Runs: (a) A mines; (b) B mines; (c) A on the oldest supported Bitcoin Core (≥ 28.0), B current; (d) package relay to A fails or is not seen in 3 blocks: the fallback's direct submission | (a), (c) A's mempool replaces the copy with the host's package received by p2p one-parent-one-child relay, and **the block mined on A contains the host's commitment**; (b) B's block contains it and A drops the copy; (d) the host's step 5 submits to A and A's block contains it. In every run: the commitment is B deep by T_conf; the host's timeout confirms at conf + 144; the member's success never confirms; the host's upstream timeout or claim completes before h_in; the host's spend at most min(p, 1,240·a + 380) + 380·r; the attacker's spend zero; every amount asserted |
| **HH-W12** | Part of MP-21. The member's copy given to a miner privately (`generateblock` with the copy): (a) mined at T_conf − 1 while the host's package is public; (b) the host's package withheld from every miner until T_conf + 1 (an eclipse), the copy mined then; **(c) (fix round 6, rev369b R5-M2)** the payment offered at the least expiry under (b′) with `c` = 52, the host starting after a 15-block patience, a 46-block path; **(d) (fix round 6, reorgs)** the host's commitment confirmed at T_conf − B, then `invalidateblock` and the member's private copy mined instead; and a reorg of B blocks at T_conf | (a) The host's timeout is valid at t + 144 ≤ h_in − U; if the member's success confirms first, the host learns the secret and claims upstream before h_in; no loss. (b) The documented residual: the member's success confirms and the host loses p, asserted to the satoshi. (c) The host's commitment is B deep by T_conf (133 blocks to spare); the same run at (c′) is the documented negative slack: the delay is refused by configuration (D-cover10-49), asserted. (d) Within the slack the host resumes and its package wins; the B-block reorg at T_conf is the documented residual, asserted |
| **HH-W13** | Part of MP-21. Replacement cycling through node A as in HH-W11: after each host replacement the member evicts its child, re-pins and re-broadcasts its copy, for 20 blocks | The member can never evict its copy, only its child; the host re-sends after every block; its spend stays within min(p, 1,240·a + 380) + 380·r for the highest pin rate a; the attacker pays nothing unless its copy is mined; a commitment confirms B deep by T_conf |
| **HH-C6** | Restore of a covered payment's claim from seed and journal; from seed alone; from the claim blob | With the journal or the blob the host's signatures are restored and txids match; from seed alone the covered claim is impossible, and the wallet says so (documented) |
| **HH-C7** | A revoked host commitment with a covered output | The penalties take p + 330 + F (target 1) and p + F (target 2); the bound of 10.3a holds |
| **HH-C8** | A 1,000-sat covered payment (D-cover10-33) | Its output exists at 1,330 + F; both sides build identical txids; its claim confirms; an uncovered 1,000-sat payment stays trimmed |
| **HH-C9** | **Regtest, in CI** | A covered rung with and without refund, under TRUC, from a confirmed parent, is accepted and mined; measured vsizes are checked against 220 and 177 vB; the host's timeout p + F is mined after D |
| **HH-C10** | Cover lapsing: the member's balance above `channel_sat` − F − the floor − p | The payment is offered uncovered, shown "not covered" before release, and settle-later applies |
| **HH-S1** | **Round 3, settle-later.** An arrival while the counted servers' higher reading is above T | It is held unreleased; released at the first block where the current and trailing levels are at or below T; G1 to G5 run at release |
| **HH-S2** | The hold outlasting h − A | Failed back at h − A; no secret leaves; the fail-back is counted (the #359 refusal count) |
| **HH-S3** | One server reporting low, one high; both unreachable | The higher reading holds; with no reading, the D-cover10-34 choice applies (hold, or release as R34) |
| **HH-S4** | Four held arrivals, a fifth arrives | The fifth meets L3 (capacity) and is failed back as today; the four release in order when calm |

Draft 1's three cases stay: the host asking for the returning shape (HH-N1), the member withholding its fulfil (HH-N4), and a host destroying after it learned the preimage (HH-N8). B2's tests are in 4.1.

---

## 7. Decisions (none adopted)

- `D-cover10-1 [UNCLEAR] What "2023-level spikes" means — position: read literally "through 2023" includes 2017's 932 — options: the 2019–2023 peak (436 on the committed series; 435 on the first draft's copies); 2018–2023, 458; through 2023 including 2017, 932 — choice: the 2019–2023 peak + 5% = 458, which equals 2018's peak, so both readings meet; 932 shown — revisit with the owner (Q10).`
- `D-cover10-2 [DEVIATION] B2 against the designer — position: he places close costs on the LSP and host money at stake as a client-imposed reserve and the inversion's coverage, but never has the LSP fund a client's claim fee — options: within his design; an extension — choice: an extension, labelled so — revisit if B2 is ever adopted.`
- `D-cover10-3 [UNCLEAR] The designer on a zero-balance client's incoming payment — position: his only words on LSP-offered HTLCs are the LSP enforcing its timeout (1143/27:9); 1143/21:21's "garnished" is about HTLCs the client offered — options: he accepts the loss; he is silent — choice: silent; 1242/2:673-676 (account balance, to miners) is the nearest principle — revisit if a later source of his speaks to it.`
- `D-cover10-4 [OPTIONS] B2's size, if ever built — options: S50 55,950; S23 (458) 79,176; S24 (530) 91,920; SALL (979) 171,393 — choice: S23; SALL exceeds the channel, and S24 buys 2024's halving week (3.0% → 0 of 2024–2026 lives) for 12,744 more a channel — revisit after 1.0, with signet data. Round 3: superseded by D-cover10-31 (F a fixed term; 20,000 recommended).`
- `D-cover10-5 [OPTIONS] F dedicated or competing with the receiving room — options: dedicated (+78% capital at S23); competing (lapses after about 19,500 received at S23) — choice: dedicated if B2 is offered — revisit with the host's capital data (#367 6).`
- `D-cover10-6 [CRITICAL] B2's miner bounty — position: a member that mines or colludes with a pool takes F + 330 per seat and factory (79,506 at S23); public broadcast pays from a 1.9% hash share; a 2% pool succeeds 77% of the time; Sybils multiply it — options: offer with A_max disclosed and priced; a smaller A_max; seasoning; not in 1.0 — choice: not in 1.0, and never as a default — revisit with a covenant soft fork or data on pool rebates. Round 3: revised; the bounty is F + 330 per seat at the chosen F (20,330 at 20,000), reachable by any member under the allowance-first split, bounded by S = 1 and the per-factory budget (D-cover10-32); recommended for 1.0 under the new goal (D-cover10-35).`
- `D-cover10-7 [OPTIONS] Host-side caps on B2 — options: S = 1 and A_max; per-factory concurrency; seasoning; a budget; lapse after j commitments; only while calm; pricing — choice: S = 1, A_max and pricing; B2's caps must be member-verifiable, unlike N's host-protective limit (D-cover10-19) — revisit at a B2 spec pass. Round 3: superseded by D-cover10-32; cover is now promised per payment and shown before release, so a host-side per-factory budget is acceptable.`
- `D-cover10-8 [OPTIONS] [CRITICAL] N in 1.0 — position: N fixed removes a host's ability to keep a payment below the cap, which on the host's commitment is already a loss except in the cases of D-cover10-17 (the member's own commitment is closed in 1.0 by D-cover10-26), at a certain honest loss (p per honest timeout, rate unmeasured) and a priced griefing (10,000 new per seat at k = 1) — options: in 1.0 on the path; beside the gates, in 1.0 only if ready first; first SAFE item after 1.0; never — choice: first SAFE item after 1.0, after signet measures the silent rate, a spec pass, the CI regtest, the HH cases and two reviews (Q1) — revisit when signet counters exist. Round 3: N becomes an option after capped cover (D-cover10-35).`
- `D-cover10-9 [DEVIATION] N against the designer's LSP-offered HTLCs — position: "it can enforce the timeout on HTLCs it offered to the client" (1143/27:9) assumes the timeout restores the LSP's funds; under N it still enforces the timeout but destroys the value below the cap — options: keep his assumption; N — choice: N when built; it serves 1143/1:12 and extends 1242/2:673-676 — revisit with measured silent rates.`
- `D-cover10-10 [OPTIONS] N's cap — position: both sides build identical bytes, so the cap must be a fixed co-signed term, never p_min − 1 (rev369a M3, rev369b M2) — options: 10,000 fixed; 49,999 fixed; every untrimmed (up to the room); a per-host term in [10,000, 49,999] — choice: 10,000 fixed, tested on amount_msat / 1000 rounded down, with vectors at cap − 1, cap and cap + 1 — revisit with signet data (Q4).`
- `D-cover10-11 [UNCLEAR] Relay of a value-carrying OP_RETURN — position: by both reviews' reading of Bitcoin Core's source, an unspendable output has dust threshold 0 and NULL_DATA has no value rule; the transaction keeps its 330 anchor for the 65-byte minimum (104 bytes; 61 without); a "fee-only" form still needs a 0-value OP_RETURN output and is then a miner bounty — options: OP_RETURN with the value; a 0-value OP_RETURN with the value as fee — choice: with the value, script 6a; HH-N14 runs in CI on Core 28.0 and the current release — revisit if policy changes, or for -datacarrier=0 and other implementations [U].`
- `D-cover10-12 [OPTIONS] Settle later in a spike — options: a protection rule; a person's setting; not at all — choice: a person's setting at most; it fails back 24% to 44% of 2,220-sat payments in 2017–2026 markets and guards only against spite, since keeping is already a loss — revisit if the host's moment is ever taken away. Round 3: superseded by D-cover10-34.`
- `D-cover10-13 [OPTIONS] The 1.0 combination — options: today's package; + N; + B2; + N + backing + reserve opt-in — choice: the gates, LH-1, backing and the reserve opt-in in 1.0; N fixed after 1.0; B2 never by default — revisit when the owner answers 6.3. Round 3: superseded by D-cover10-35.`
- `D-cover10-14 [OPTIONS] The public claim (revised, fix round 2) — position: draft 2's "can't make money" claim was false on the member's own commitment (rev369a RC1-H1, rev369b R1-H1) and for a mining or pool-paying host by a few hundred sats (RC1-M1, R1-M2), and its fee sentence understated the loss and named miners wrongly in the spite branch (RC1-M3, R1-M1) — options: 6.2's bound-based 1.0 claim with (A) and the resend; draft 2's wording with every exception named; a shorter form; #359's floor text only; the N claim (only once N is merged) — choice: 6.2's bound-based claim, only with (A) and the resend shipped, and not published before HH-O1 to HH-O4, HH-N15 and HH-R1 pass; then the N claim — revisit at that regtest (Q9). Round 3: superseded by D-cover10-37 (the claim is now member-loss-based, 0R.6).`
- `D-cover10-15 [UNCLEAR] Rates assumed — position: 25 small payments a member a month; crashes 1/1.3M to 1/60k a payment; silent phones 1e-5 to 1e-3 a payment (widened, rev369b M4); griefing g 0.1% to 1% and miner-colluding q 0.1% to 5% a seat-month — options: these; measured — choice: these, as ranges; N waits for the signet silent rate — revisit with signet counters (#367 7, #310 1.5).`
- `D-cover10-16 [OPTIONS] Towers under N — options: keep the climb; a patient mode — choice: keep the climb (destroys will happen under the deterrence policy) — revisit with signet data.`
- `D-cover10-17 [CRITICAL] On the host's commitment, today's theft is spite at a loss (revised, fix round 2) — position: to keep p the host's timeout package (at least 332 vB [E] with the smallest child) must confirm while the market is above p's top rate or replace the member's live top rung, so it pays at least 2.18 × (p − 330), more than p for every p above 611, even with its commitment sunk; this needs the rung live in miners' mempools (TB-L4's resend, D-cover10-28); the profitable exceptions are no live rung (every tower down or host-run and the phone off for about D: p above about 5,200–9,000 at 5 sat/vB), a mining or pool-paying host (330 − 44 r_m, at most about 290) or a host first in the mempool (at most about 480), the last two only with a sunk commitment, and buying every block (above about 237,000 victims); the member's own commitment is outside this row (D-cover10-26) — options: rely on it for the 1.0 claim; do not rely on it until measured — choice: rely on it, with "by our estimates" in the quoted claim, until HH-N14/N15 and HH-R1 measure the sizes in CI — revisit at that regtest.`
- `D-cover10-18 [OPTIONS] N and the member's own commitment (rev369a M2, rev369b H1) — superseded by D-cover10-26: the hole exists without N, so the absolute hold moves into 1.0 and N inherits it — revisit only if the owner rejects D-cover10-26 (a), in which case N needs the hold or the 2-of-2 leaf itself.`
- `D-cover10-19 [OPTIONS] N's griefing bound (rev369a H1, rev369b H2) — position: up to 4 sub-cap payments pending per seat (L3), so min(4 × cap, room) per seat — options: a host-side limit k = 1 (a disclosed host term, class F); the one-slot flag (rev369b 2); none — choice: k = 1; one-slot kept for later if the honest window matters — revisit with signet data (Q5).`
- `D-cover10-20 [DEVIATION] N's overpay fail-back against PM-15 (rev369b M1) — position: PM-15 (BOLT 4) accepts an HTLC above amt_to_forward, which would let a host lift a payment past the cap — options: fail back a payment whose invoice is at or below the cap and whose HTLC is above it; accept it uncovered; the one-slot flag by invoice amount — choice: fail back; rare for honest senders — revisit with signet data (Q6).`
- `D-cover10-21 [OPTIONS] The host's destroy policy (rev369a H1 (b)) — position: under N the host loses p either way; the destroy only denies a sender-member pair the payment — options: always destroy, confirmed before upstream expiry less a margin; destroy only when cheap — choice: always, broadcast at validity and CPFP to confirm within about 152 blocks; priced with the stretch cases (78,352 per destroy at 2024–2026's worst life) — revisit at N's spec pass.`
- `D-cover10-22 [DEVIATION] Units and capital against CLAIM-FUTURE.md (#356) (rev369b L4) — position: #356 counts griefing per year and F only while pending; this note counts per seat-month and dedicated F for the whole life — options: align with #356; keep, labelled — choice: keep, labelled; the competing form lapses after about 19,500 received at S23 — revisit if B2 is ever specified.`
- `D-cover10-23 [DEVIATION] N's mechanism against the designer's small-balance promise (rev369a L2, rev369b L1) — position: his promise is about the account balance and its mechanism is "go to miners" (1242/2:1102-1105); his burns are fee burns (1143/13:38, 1143/16:263-264) — options: pay the value as fee; destroy it — choice: destroy, so no miner collects it (removing B2's bounty) — revisit with a covenant soft fork.`
- `D-cover10-24 [DEVIATION] Sizes with a 5% margin and a committed series (rev369a L1, rev369b L2) — position: the first draft's copies are lost; the 2026-12-20 copies read 436 and 504, and the strict S23 sits on a knife-edge (4.27% against 3.37%) — options: strict peaks; peak + 5% — choice: peak + 5% (458 / 530 / 979), from tools/cover10/feeseries.csv with its source hashes; both fetches quoted — revisit as the series grows.`
- `D-cover10-25 [OPTIONS] Revoked host states under N (rev369a L3) — position: a destroyed output has no target-2 backstop — options: require target 1 to confirm within D in the profile's design market; keep target 2 by a different shape — choice: state the target-1 requirement in the spec pass and test it (HH-N11) — revisit at N's spec pass.`
- `D-cover10-26 [CRITICAL] The member's own commitment in 1.0 (rev369a RC1-H1, rev369b R1-H1) — position: on the member's commitment the host's timeout is the direct single-key leaf (channel.md 4.3) and the member's HTLC-success has a fixed fee at R; P-1 (under (b), or under (b′) with h padded by a payer or by the host itself), the explicit confirm (D-claimsafe-17) or an on-chain HTLC-success from it let the host keep p for max(139 r, 219 R + 139) [E] once fees above R for about 9 blocks delay the success past h: +8,766 at 10,000 and R = 5; plain Lightning has the same exposure (BOLT 3 received-HTLC timeout branch, BOLT 5 direct resolve) and answers it with the payee's own coins — options: (A) the absolute hold in 1.0: no publication of the own commitment while a released payment is unsettled, and no HTLC-success from it for an unsettled payment (300–700 lines inside CE-3; changes D-claimsafe-17 and -24); (B) a 2-of-2 timeout with nSequence D on the member's commitment (2,000–3,500 lines; narrows to 144 blocks above R, does not close); (C) fail back padded payments (a refusal; partial); (D) a release-gate refusal (as C); (E) nothing, exception named in the claim — choice: (A), inside the gates' CE-3 piece, tests HH-O1 to HH-O4 failing first; it alone closes the hole, and it costs the member only P-1 (which under (b′) practically never fires, and whose taking of the host's moment buys no profit protection on the host's commitment) and the explicit confirm while a payment is unsettled — revisit if the owner keeps (b) or wants the explicit confirm back, or when per-block data measures the fee-rise share (Q2). Fix round 4 (rev369a RC3-L2, RC3-L3; rev369b R3-M2): the absolute form is superseded by D-cover10-38, the hold with a way out. What the owner gave up under the absolute form, stated as asked: a host could pull the hold at will with any untrimmed payment the wallet releases automatically (2,220 sat; 1,000 with D-cover10-33), the explicit confirm was the only way out and only below p_min, and the bound was the factory's lifetime_blocks term (terms.md 26: up to 52,560) plus the wind-down and E's placement margin (about 4,750 to 4,950 blocks at the 30-day term, 4,942 at signet constants). [DEVIATION] from the designer in liveness (1143/1, 1143/16), narrowed by D-cover10-38.`
- `D-cover10-27 [OPTIONS] The 1.0 claim's headline (rev369a RC1-M1, rev369b R1-M2) — position: a mining or pool-paying host gains 330 − 44 r_m (at most about 290) and a host first in the mempool at most about 480, both only with a sunk commitment, so "can't make money" is false by a few hundred sats — options: "can't earn your host more than a few hundred sats" (a bound); "can't make money" with these as named exceptions; drop the cost statement — choice: the bound, which needs no exception for these cases and holds in every case both reviews list — revisit if HH-R1 or HH-N15 measures a larger bound.`
- `D-cover10-28 [OPTIONS] The top rung must stay in miners' mempools (rev369a RC1-M2, rev369b R1-L1) — position: in a long spike a rung below the minimum mempool fee is refused or evicted; TB-L4 resends every block, but a host package that enters first and pays more than p − 482 can no longer be replaced (BIP 125 rules 3 and 4) — options: TB-L4 as is; also resend at once on every drop of the tower node's minimum mempool fee and on seeing a conflicting spend, until the rung confirms or the output is spent — choice: the stronger resend, inside TB-L4 (100–300 lines), test HH-R1; the first-seen host then keeps at most about 480 sat, only with a sunk commitment — revisit at TB-L4's review (Q3).`
- `D-cover10-29 [UNCLEAR] How often the hole of D-cover10-26 would bite, and who can open it — position: P-1 needs R of at least about 2 sat/vB (the estimate never falls below 1), the route open after the grace (under (b), or h padded), and then fees above R for more than 8 of the next 12 to 14 blocks; the saved series give 0.004% to 0.37% of trigger moments, a lower bound because 72- and 147-block averages hide swings within a day; a host as the last hop can pad h itself, since after the fulfil it settles upstream at once and needs no margin [R] — options: rely on the rarity; fix regardless — choice: fix regardless (D-cover10-26), since a dishonest host can set the case up on every small payment at will — revisit with per-block fee data.`
- `D-cover10-30 [DEVIATION] The allowance pays first (round 3) — position: CLAIM-FUTURE.md 3.1 has the member pay today's plain rung and F only the extra vbytes and the reach above p's top, so the member loses exactly what it loses today below 2L; under the owner's goal (members do not lose) the split must change — options: CLAIM-FUTURE's member-first split; allowance first (the member pays max(0, fee − F), capped at p − 330) — choice: allowance first; a covered payment loses nothing up to (F + 330)/265.5 sat/vB whatever its size; cost: any member can burn up to F at no cost (CLAIM-FUTURE charged 1,560), within the same F + 330 per seat and factory, bounded by S = 1 and the budget (D-cover10-32) — revisit at the B2 spec pass.`
- `D-cover10-31 [OPTIONS] The cap F (round 3) — position: one build serves every F (a co-signed term); no loss up to 20.1 / 38.9 / 76.6 / 151.9 / 212.0 sat/vB at F = 5,000 / 10,000 / 20,000 / 40,000 / 55,950; a forced close loses anything in 27.2 / 11.1 / 2.8 / 0.8 / 0.4% of 2024's windows and none of 2025–2026's; drain F + 330 per seat and factory — options: 5,000; 10,000; 20,000; 40,000; 55,950 (floor-matching) — choice: 20,000, the knee (10,000 leaves 11.1% of 2024; 40,000 doubles the drain for 2.0 points); payments covered up to 330 + 7.08 F (141,930) — revisit with signet data and as the market moves.`
- `D-cover10-32 [OPTIONS] Host-side caps on capped cover (round 3; amended in fix round 3) — position: B2's caps were rejected as member-facing promises when cover was promised to all (D-cover10-7); now cover is per payment, in the co-signed commitment and the host's signed rungs, and shown before release; round 3's budget counted every pending covered payment, so settle-later's holds in a spike (4.2 other arrivals per 46-block hold; a third found B full in 92% of holds) and two griefing seats holding self-routed payments denied cover for free (rev369a RC2-M1, rev369b R2-M2); a burn needs host-signed rungs, which exist only from release — options: S = 1; a per-factory budget B counting (a) only payments with signed rungs, not settled, at F + 330 each, plus what claims cost, (b) the same with F attached only in an update just before release, (c) only burned F, in-flight bounded by liquidity (up to 16 × (F + 330)); seasoning after N settled payments; calm-monitor only; pricing — choice: S = 1 and B = 2 × (F + 330) per factory (40,660 at 20,000), both counting only payments with signed rungs (a); the host signs rungs only if spent + (in flight + 1) × (F + 330) ≤ B, so its loss per factory is at most B (checked on random sequences); a release that finds no room waits seconds (10⁻⁶ to 4 × 10⁻⁵ of releases) and stays covered; cover ends only after claims cost more than F + 330 (two seats lose their channels); held payments use none of B; pricing (q up to 6.5% a seat-month in T1's room); seasoning rejected; calm-only rejected as a drain bound; (b) left open for the spec pass (it also frees held payments' F, at a re-shaping update per payment) — revisit with signet burn counts and at the B2 spec pass. Fix round 4: budget B is withdrawn (owner D-chat-17: cover limits are member-checkable terms per seat, no silent shared budget); superseded by D-cover10-42.`
- `D-cover10-33 [OPTIONS] Untrimmed under cover (round 3) — position: a trimmed payment (below htlc_min 2,220) loses all of p to fees in any host close while unsettled, at any fee level; with F its output 1,330 + F is economic and F pays its claim — options: keep payments below 2,220 trimmed and name them in the claim; untrim covered payments (channel.md 4.6; #359's trimmed rules) — choice: untrim covered payments, built with the cover (HH-C8); one output per channel at a time (S = 1) — revisit at the B2 spec pass.`
- `D-cover10-34 [OPTIONS] Settle-later's role (round 3; supersedes D-cover10-12) — position: it acts at release and cannot reach a host that waits (2,220 sat, 75% or more: 26.3% of 2024–2026 lives still, against 49.2%), and without cover it fails back 66.9% of 2,220-sat payments in 2017–2026 markets (64.4% in 2024), against D-norefuse-0; with F = 20,000 at T = tA it fails back 15.1% (3.4% in 2024, 0 since) and cuts per-window losses from 14.7% to 0.41% — options: not at all; a person's setting; on by default at T = tA for covered payments and T = L for uncovered ones, H = h − A (46 blocks), fail closed on the counted servers' higher reading, with no reading either hold or release as R34 — choice: on by default with cover (a new gate G6 before G1), H = h − A, hold on a missing reading; held payments use none of budget B (fix round 3, D-cover10-32); without cover (option (b) of D-cover10-35) a person's setting only — revisit with signet fail-back counts.`
- `D-cover10-35 [CRITICAL] Capped cover in 1.0, or after (round 3; Q11) — position: only host money makes "members do not lose" true in a measured band; with the hold alone a 2,220-sat payment loses 75% or more in 21.7% of 2025–2026 lives and in 49.2% of 2024–2026's to a host that waits; with F = 20,000 allowance first, 0 in every 2025–2026 window and life, 2.8% of 2024's windows; cost 5,000–8,000 lines, 3 PRs, 3–6 weeks of delay [E] against settle-later's 1,700–3,000 lines and 0–1 week — options: (a) capped cover in 1.0 at F (5,000 / 10,000 / 20,000 / 40,000 / 55,950) with the hold, the resend, backing and settle-later at tA; (b) 1.0 with the hold, the resend, backing and settle-later, capped cover as the first update — choice: (a) at F = 20,000; fallback (b) if the spec pass puts capped B2 above 6 weeks — revisit when the owner answers Q11. Fix round 4: the owner has taken (a) at F = 20,000, tentatively (D-chat-15, D-chat-16); this note's 0W adds the way out, rungs at release and terms per seat to it.`
- `D-cover10-36 [UNCLEAR] How a member's loss is measured (round 3) — position: "loses" = ends with less than p; the claim pays up to 1.5 × the 72-block level × the rung's vsize (#368 2.3a); per window uses #368's forward 72-block level from a random host close; settle-later's windows use the lowest level from the ladder reaching T to 72 blocks after release (its best case); per life the host picks the worst stretch in 33 days; the series are 72- and 147-block group averages and the trailing level falls with the first calm block (the monitor's 144-block hysteresis is not modelled) — options: these; per-block data with the ladder simulated rung by rung — choice: these, labelled — revisit with per-block data (D-cover10-29).`
- `D-cover10-37 [DEVIATION] The goal and the claim (round 3; supersedes D-cover10-14 and -27; amended in fix round 3) — position: draft 3's claim bounded what a host can gain; the owner's goal is that members do not lose; round 3's text said fees take "at most all but 660", false above the top level (tE: 12.4 sat/vB at 2,220 without cover, 123.7 at F = 20,000), where a host that pays more than p to time the payment out leaves the member 0 (1.0% of 2024's windows at F = 20,000, 0.19% with settle-later; rev369a RC2-M2, rev369b R2-M1) — options: keep the gain bound; a member-loss claim per combination (0R.6) — choice: the member-loss claim of the recommended combination ("loses nothing below about 76 sat/vB held for 12 hours" for a payment marked covered), now saying that above the top level (about 124 sat/vB for 12 hours at 2,220) the host can make the member lose all of it at a cost above the payment, with the per-life view (1 in 7 of 2024–2026's lives), every "not covered" reason, and "keep a payment at a profit" for the exceptions; the same correction in 0R.6's rows 1 to 3 and 6.2's claims; 6.2's gain bound kept as the statement about the host; not for publication before HH-C1 to HH-C14, HH-S1 to HH-S4, HH-O1 to HH-O6, HH-N15 and HH-R1 pass — revisit at that regtest. Fix round 4: the claim adds the way out ("if you choose to leave before your host settles … about 140 sats in calm; can be lost if fees then stay high for a day", or until the expiry without the delay) and the new "not covered" reasons (the seat's terms, cover denied) with the setting's outcome; 6.2's 1.0 claim adds the same sentence.`
- `D-cover10-38 [CRITICAL] The hold with a way out (fix round 4; supersedes D-cover10-26's absolute form; rev369a RC3-L2, RC3-L3; rev369b R3-M2) — position: the absolute hold closes the member's-own-copy hole on every route, but lets a host freeze the member's whole channel balance until E (about 4,750 to 4,950 blocks at the 30-day term) with any released payment, even a trimmed one, with no way out — options: (i) the absolute hold; (ii) the hold with a way out: only untrimmed released payments hold, the member may always leave now by its own copy with the cost shown, the default policy waits while fees are high and leaves when calm (D-cover10-39), a pending leave stops new releases, never forced; (iii) a give-up option only after HOST_SILENT_OFFER (1,008 blocks); (iv) a member-side maximum lifetime_blocks (for example 4,320), combinable — choice: (ii); with the delay (D-cover10-40) the host would keep no free lever over the member's time, but under (iv), 1.0's plan until MP-21 passes (D-cover10-48), the member keeps p only from a calm block within about 20 blocks of the drop, and otherwise waits for the host or E, or gives p up: at R = 5 that was after 78% to 100% of 2017–2024's releases (fix round 6, rev369b R5-L5); the claim names the way out's cost, (iv) first; the default wait remains a [DEVIATION] from the designer's client exit (1143/1), narrowed to a default the person can override — revisit with signet counts of withheld payments and leaves (Q-hold).`
- `D-cover10-39 [OPTIONS] The default wallet policy on a withheld payment (fix round 4) — position: after the drop's grace, leaving in calm keeps p less the sweep, and leaving in a rise that outlasts h (without the delay) or after h loses p to a host that acts (model.py W1, W2) — options: wait always (the absolute hold); leave at once; wait while #368's monitor is high, leave when calm (both readings at or below the copy's coinless rates), with M_W = 8, 24 or 48 blocks left before h without the delay, at any time with it; after h without the delay, only on the person's request with "give up p sat" shown — choice: wait while high, leave when calm with M_W = 24 (without the delay; 0.32% of 2024's calm leaves lost, 0.03% of 2025–2026's, crude), at any time with the delay; after h without the delay only on request; the locked watcher wakes the wallet and never leaves — revisit with per-block fee data (D-cover10-29).`
- `D-cover10-40 [OPTIONS] [DEVIATION] A delay on the host's timeout on the member's copy, and the fee inside for every untrimmed payment (fix round 4) — position: with today's 1 CSV the host's direct timeout on the member's copy is valid at h, so leaving after h gives p up (469 to 1,564 sat buys it) and a spike lasting until h does too; with D CSV it is valid at max(h, conf + D), as CE-1 on the host's commitment; from p_min the zero-fee success needs about 1 sat/vB (lost after 100% of 2024's calm blocks even with the delay) — options: (a) no delay; (b) the CSV form, D = 144, on the member's commitment only (one leaf constant, nothing new signed, blob unchanged, about 300 to 800 lines inside CE-3; a departure from BOLT 3 and simple taproot channels, which have 1 CSV under anchors; and from 1143/27:9's timing); (c) the second-stage form (0.1a (B), 2,000 to 3,500 lines); each with or without extending CLAIM-SAFETY.md 5.3's host-funded fee inside (219 × R, 1,095 at R = 5) to every untrimmed payment — choice: (b) with the fee inside for every untrimmed payment, in 1.0; revocation, the penalties, the tower blob, LH-1 and I-2 are unaffected; one new rule: the host's CE-1 deadline counts whichever commitment confirmed [R, to check at the spec pass]; then leaving costs only the sweep in calm and is lost only if fees stay above about R for 144 blocks after the copy confirms (0.13% of 2024's calm blocks, none of 2025–2026's, crude) — revisit at the spec pass (Q-hold). Fix round 5 (rev369a RC4-M1, rev369b R4-M1): the one rule was not enough, since the member decides when its copy confirms and the host cannot bump it; the host-side rule is now D-cover10-48 (rule (i)), and the delay is not assumed until that rule passes review (owner assumption 4); until then 1.0 is option (a), no delay.`
- `D-cover10-41 [DEVIATION] Rungs signed at release (fix round 4; rev369b R3-M1) — position: HH-C2, 0R.7 and 4.1 had the host's rung signatures travel with every commitment_signed, which would give a held payment burnable rungs and break S = 1's bound (up to 4 × (F + 330) per seat) — options: rungs with every update; rungs in a new message at release, for the one host commitment carrying the payment then (L9) — choice: at release, before the member's fulfil, checked by G2, sealed to the tower by G3, journaled in S4's batch; at co-signing the member checks F, the covered output and the timeout only; about 1.2 kB per release; an unreleased covered payment has no valid rung (HH-C15); the message type and journal record are numbered at the spec pass by the grep rule — revisit at the B2 spec pass.`
- `D-cover10-42 [OPTIONS] Cover terms per seat (fix round 4; owner D-chat-17; supersedes D-cover10-32's B) — position: cover limits must be member-checkable terms signed per seat, with no silent shared budget — options: S = 1 only; plus N_s (covered after N settled payments of this seat); plus k_c covered releases per seat per period; a host-side budget as a disclosed cap that never reduces cover the terms grant; a silent shared budget (rejected by the owner) — choice: F = 20,000, S = 1, N_s = 0 and k_c = 100 per 4,320 blocks [P], co-signed at creation and counted by the wallet from its own journal; a host-side cap only disclosed ("worst case seats × (F + 330) per factory", 325,280 at 16 seats), never reducing cover the terms grant; a payment the terms cover whose rungs do not arrive is "cover denied", shown, with an attention code, and handled by the setting; RC3-L1 and R3-L3 fall away with B — revisit with signet burn counts.`
- `D-cover10-43 [OPTIONS] The setting "payment without host cover" (fix round 4; owner D-chat-18) — position: Smart (default: accept when the member's balance can back it, else return to sender), Always accept with a notice, Never accept uncovered — options for "can back it": locked backing of at least min(p, 50,000) on the host's commitment at release (#347 k = 1, X_abs = 50,000); at least 0.38 (p − 330) (the least that adds a rung); at least F — and for trimmed payments: inside or outside the setting — choice: min(p, 50,000); trimmed payments outside the setting (no host can keep one; fees only, bounded by D_trim); under the zero-balance gate Smart acts as Never, which with N_s = 0 returns only cover denials in 1.0 — revisit once balances are allowed (#215, G43) (Q-setting).`
- `D-cover10-44 [DEVIATION] Smart's "return to sender" is a refusal in #359's sense (fix round 4) — position: #359 classes a fail-back made for an economic reason as class F, which the owner's A8 removes (NO-REFUSALS.md 1); Smart fails back a committed payment with update_fail_htlc because host money is missing — options: call it a refusal and count it; treat it as the person's choice outside the count — choice: a class F refusal by #359's definition, made by the owner's own decision D-chat-18 and the person's setting; counted by cause in #359's refusal count; "Always accept" keeps A8 exactly; frequency in 1.0 is the cover-denied rate, unmeasured — revisit with signet counts.`
- `D-cover10-45 [UNCLEAR] A covered payment untrimmed by D-cover10-33, on the member's copy (fix round 4) — position: F sits on the host's commitment only, so the covered 1,000-sat payment's output 1,330 + F exists there; on the member's copy the payment has no F — options: untrimmed on both copies (an output of 1,330 on the member's copy, which then holds); untrimmed on the host's commitment only (trimmed on the member's copy, exempt from the hold) — choice: the host's commitment only; both sides still build identical bytes from the rule (HH-W4) — revisit at the B2 spec pass.`
- `D-cover10-46 [DEVIATION] A pending leave stops new releases (fix round 4; rev369a RC3-L2) — position: without it a host can re-arm the hold with each new payment after settling the last — options: keep releasing; stop releasing and fail back unreleased payments with the reason "leaving" — choice: stop; the person's own exit is not one of #359's classes (F, S, T, C, P), so these fail-backs are counted apart from its refusals; a [DEVIATION] if #359 is read to count them — revisit with #359's owner answer.`
- `D-cover10-47 [OPTIONS] The way out after a restore (fix round 4 [UNCLEAR]; fix round 5, rev369a RC4-L2, rev369b R4-L1) — position: CN-9 and exit.md 6.7 forbid broadcasting a pre-restore commitment, since a revoked copy loses the whole balance, so fix round 4 kept the old freeze for a restored member — options: (a) keep CN-9 (wait for the host's commitment or E); (b) a same-device proof: the restore guard (safety-rule.md R6) gains own_high, the latest completed own copy, written with S1, and a restored copy n is current exactly when the device's own guard says own_high = n; (c) on a new device, "leave now" as the person's choice with the risk shown (6.7 item 4 extended); (d) tower blobs carry the latest copy, the member revoking only after one tower acknowledges the next — choice: (b) and (c) in 1.0 (0W.4a; about 100 to 200 lines in CE-3; HH-W9), (d) after 1.0 (a tower round trip before every revocation); [UNCLEAR] whether exit.md W2's completion at broadcast needs more than the journal holds — revisit at the CE-3 spec pass.`
- `D-cover10-48 [CRITICAL] The delay's host-side rule (fix round 5; rev369a RC4-M1, rev369b R4-M1) — position: with D CSV on the host's timeout on the member's copy, a self-paying member that holds a payment unreleased, pins its copy (the host has no anchor on it, D6) or gives it to a miner privately, and gets it confirmed after T_conf = h + fwd_delta − D − U (h + 144 under (b′), h + 0 under (c′)), claims with the secret after the host's upstream payment was refunded — options: (i) replace by deadline: only a confirmed commitment counts; from go_on_chain_by(h) the host publishes its own commitment as a one-parent-one-child package, replaces any unconfirmed member copy by package RBF (both spend the same channel output; TRUC bounds the pin to copy + 1,000 vB) and escalates to confirm by T_conf; (ii) a host-keyed anchor on the member's copy (same fee rules, plus a script, vector and D6 change); (iii) fwd_delta + 144 (payers lock a day more on every member-bound payment, last two hops 394 → 538 under (b′); c and the host's patience after the offer (#361 D-claim2-7) unchanged; does not close the gap alone); (iv) no delay in 1.0 (at R = 5 no keep-p window after 78% of 2024's releases, 85% to 100% of 2017–2023's, 0.6% to 4.4% of 2025–2026's, crude) — choice: (i), with the delay built as its own commit, (b′) only (D-cover10-49), and NOT assumed until (i) passes two reviews and MP-21 passes in CI (0W.5b: HH-W10 to HH-W13 on multi-node regtest, the host's package mined by a miner node that held the member's copy and received the package only by p2p); until then 1.0 is (iv); fix round 6 adds: the commitment B deep by T_conf, the fallback direct submission, Bitcoin Core ≥ 28.0 at the host and miners as an assumption [A], and the host's grief bound against a pin, min(p, 1,240·a + 380) + 380·r per seat-channel (a replaced pin costs the attacker nothing); residual: no commitment B deep by T_conf (eclipse, miners holding the copy that do not accept the package, a reorg deeper than B − 1, a failed escalation) loses the host up to p (141,930 if covered), CE-1's own residual; slack 135 under (b′) (133 at depth B) in the binding shape — revisit at the CE-3 spec pass and when MP-21 has run.`
- `D-cover10-49 [CRITICAL] The deadline's slack, and the delay only with the (b′) hint (fix round 6; rev369b R5-M2) — position: fix round 5's slack (152 under (b′), 8 under (c′) and (d′)) assumed the host starts at go_on_chain_by(h) = h − 54; it cannot start before the payment is offered and its patience has run; with CLAIM-SAFETY 9.6's merged c = 52 (offer at h − 52) and #361 D-claim2-7's 15-block patience the slack is 135 under (b′) and −9 under (c′) and (d′) (133 and −11 at depth B); under I-2 as built in #361 (c = L8a + A) it stays 152 and 8 — options: (a) the delay with any hint; (b) the delay only with (b′), where every shape keeps at least 118 blocks at depth B; (c) forbid (c′) and (d′) outright; (d) add the patience to the hint — choice: (b): a negative slack means a certain loss of p to a self-paying member with no pin needed, so (c′) and (d′) keep 1 CSV (option (iv)); (c) is not needed for the delay; [UNCLEAR] (c): with c = 52 and a 15-block patience, CE-1 on the host's own commitment is also late under (c′) and (d′), delay or not; for CLAIM-SAFETY 9.6 and #361 to settle — revisit when #361 settles c and the patience.`
- `D-cover10-50 [DEVIATION] A restored copy the guard proves stale is never offered (fix round 6; rev369a RC5-L4) — position: fix round 5's HH-W9 (b) offered "leave now" with the new-device "may be older" text when the guard's own_high > n, though the wallet then knows copy n is old and very likely revoked — options: (a) never offer it, waiting for the host's commitment or E with close_request; (b) offer it with a "known stale, very likely loses L" text — choice: (a): publishing a copy known stale can only lose L or gain nothing the host's commitment and E do not give; the "may be older" choice stays only where no guard exists; a guard with own_high < n is a fault, treated as no guard; departs from exit.md 6.7 item 4 by removing the choice in this case — revisit at the CE-3 spec pass.`

---

## 8. Honest limits

- **The fee history is two saved series** (section 9): group averages, not block minima (#368 5). 2024 uses the 72-block series.
- **The life model assumes a payment released at a life's start** (the worst case).
- **0.1's sizes are byte counts**, not measurements (HH-N14, HH-N15, HH-R1). That includes the 136-vB child, and the 139-vB direct timeout and 219-vB success of 0.1a. Its argument assumes a live top rung in miners' mempools: the dead-tower case is an exception, and the rung's resend is D-cover10-28.
- **The member's-own-commitment frequency (0.1a) is a crude lower bound.** Group averages cannot resolve a 9-block rise. Per-block fee data is needed (D-cover10-29).
- **The claim holds only with (A) and the resend.** Without them, 6.2 gives the wording the app must show instead.
- **Every rate in 2.5 and 5.6 is assumed** (D-cover10-15). No member has yet withheld a fulfil and no host has been griefed; the silent-phone rate is unmeasured.
- **B2's and N's build sizes are estimates.**
- **N is reviewed once and amended here.** A second round may find more.
- **Pool collusion has no data.**
- **Round 3's loss model** (D-cover10-36). It uses the ladder's 1.5 step at the 72-block level, not a rung-by-rung simulation. Settle-later's windows are its best case: the host closing at release. Its trailing level falls with the first calm block, and #368's 144-block hysteresis is not modelled. Fail-back shares are per arrival, assuming arrivals spread evenly over time.
- **The allowance-first split and the covered vsizes (220 and 177 vB) are estimates** (HH-C9). So are capped B2's and settle-later's build sizes and delays (0R.7).
- **The free-burn rate and the drain's real frequency are unknown.** B and the joining-fee pricing must be set from signet counts (D-cover10-32).
- **Budget B's concurrency figures assume Poisson arrivals** (16 members × 25 a month) and an honest settle of 10 to 60 seconds [A] (`model.py` M4b). The liquidity share of held payments (M5b) is an upper bound: it ignores how much the host's side holds.
- **The way out's figures (fix round 4, `model.py` W2) are crude.** They come from medians of 72- and 147-block groups: they hide swings within a day (so the loss shares are lower bounds), and they overstate what a 1.1-sat/vB transaction needs (so the waits are upper bounds). Per-block fee data is needed (D-cover10-29). The 137-vB sweep, the 139-vB direct timeout and the 219-vB success are byte counts [E].
- **The delay's host-side rule is reasoned, not checked** (0W.5a, D-cover10-48): rule (i) and its residual must pass two reviews and MP-21 in CI (0W.5b). Until then the delay is not assumed. No `bitcoind` ran for this note: the relay rules are read from the Bitcoin Core 28.0 source, and whether a parent failing a replacement on fees is reconsidered as a package over p2p is [U] until HH-W11 runs. The pin and replacement sizes (240, 1,000 and 380 vB) are [E].
- **The deadline's slack depends on which `c` #361 builds** (0W.5b, D-cover10-49): 135 / −9 with 9.6's `c` = 52 and a 15-block patience, 152 / 8 with I-2 as built. This note takes the worse.
- **The cover-denied rate, and so Smart's refusal rate in 1.0, is unmeasured** (D-cover10-44). k_c = 100 per 4,320 blocks is a proposal [P].
- **After a restore on a new device the way out cannot be proven safe** (0W.4a, D-cover10-47): it is the person's choice with the risk shown, as for every restored channel.
- **The per-life model stops at E** (rev369b R3-L4, R4-L7). It does not model the end-date hold after E, during which the host can choose its moment to publish; nor waits longer than the factory's life, which W4 counts as reaching E.
- **W4's yearly figures are crude**: medians of 72- or 147-block groups (they overstate the waits and hide swings), a fixed h = release + 53 and a 5-block path.

---

## 9. Reproducing

- `python3 -I tools/cover10/model.py` prints every table: W (fix round 4: the way out; W1 the coinless rates of the member's own copy and the host's cost to take p after h, W1b what the member keeps by size, fee level and timing; W2, with the fee data, how often leaving loses the payment with 24 or 144 blocks, and the longest coinless wait), M (round 3: capped cover's levels and what the member keeps, liquidity and the drain; M2, M3, M5, M6 with the fee data: the zones by year for each F, per-life shares, settle-later and the combinations), J (keeping costs on the host's commitment), J2 (a mining or pool-paying host; a host first in the mempool), L (the member's own commitment), A to F (sizing, rung split, B2's host cost, attack payoffs, N's griefing, build sizes), K (the options compared), and G to I (levels, zones, lives and the host's cost, the destroy's stretch, settle-later), G3 (how often fees take most of a small payment) and L2 (P-1 followed by a fee rise, crude). It reads `tools/cover10/feeseries.csv` and takes about 40 seconds. Every table of draft 3 prints unchanged; round 3 only adds rows to K and F, and the M sections.
- `tools/cover10/feeseries.csv` keeps only `avgHeight`, `timestamp` and `avgFee_50` of mempool.space's `/api/v1/mining/blocks/fee-rates/all` (from 2017) and `/3y` (from 2024), fetched 2026-12-20, the copies #368 reads. Its header carries the source files' sha256 (`ace25d4c…`, `7716ac63…`).
- `python3 -I tools/cover10/model.py <all.json> <3y.json>` runs on other saved copies. It flags peaks that differ from the committed ones.
- `python3 -I tools/cover10/model.py --check` asserts:
  - F = 55,950 / 53,170 / 48,170 at the 50,000 floor, and 75,105 at 435;
  - the options' margins;
  - the member's take equals today's plain rung;
  - that keeping costs more than p for every untrimmed payment up to 1,000,000, with the smallest 332-vB package;
  - J2's bound for a mining or pool-paying host (at most 330 − 44 r_m, nothing from 7.5 sat/vB) and the first-seen 482;
  - section L's host net (p − max(139 r, 219 R + 139)) and the L2 helper;
  - the byte arithmetic;
  - N's per-seat bound;
  - #368's zone bounds;
  - the sliding helpers;
  - fix round 4: the coinless rates (4.75 / 4.73 sat/vB at R = 5), the host's cost to take p after h (1,564 at R = 5, 491 at R = 0.1, 469 for a zero-fee success), that after h every untrimmed payment is the host's to take at R up to 5, what the member keeps in each case, and the W2 helpers on a toy series;
  - fix round 3: budget B's admission rule at its edges, and on random event sequences that the host's loss in a factory never exceeds B (40,660 at F = 20,000); the concurrency figures (M4b);
  - round 3: the floor-matching F (55,950); today's levels equal #368's L, 4L/3 and 2L; under the allowance-first split, no loss up to tA and all but 660 from tD, tA independent of p; CLAIM-FUTURE's split never charges less than today's rung; the coverage rule (49,999 not covered at F = 5,000); 21 rungs at the floor-matching F; the ladder's climb; settle-later on a toy series.
- Standard library only. Nothing is fetched.

---

## 10. Changes, fix round 1 (rev369a, rev369b)

| Finding | Fix |
|---|---|
| a-H1, b-H2: griefing bound, host indifference, unpriced | 5.6: per seat min(Σ pending, room) + destroy fees + close; host-side k = 1; the destroy policy; stretch cases (H2); priced per member-month; "nobody can profit" made conditional (0.3). D-cover10-19, -21 |
| a-M1: theft counted as opportunity | 0.1, 2.3's cost column, model J. Extended: the host's timeout must outbid the member's top rung, so even a sunk commitment leaves a loss. D-cover10-17 |
| a-M2, b-H1: the member's commitment | The absolute hold (5.6); HH-N9; the N column labelled "by construction, with the hold". D-cover10-18 |
| a-M3, b-M2: cap determinism | Fixed co-signed `noretain_cap`, 10,000; the signer rule at every number; HH-N2, HH-N3. D-cover10-10 |
| b-M1: overpaying past the cap | The fail-back; HH-N10. D-cover10-20 |
| a-L1, b-L2: knife-edge, drift | Peak + 5%; the series committed with its hashes; both fetches quoted. D-cover10-24 |
| a-L2, b-L1: the designer's words | 0.3, 1.1, 1.3 reworded: the nearest principle, an account balance, to miners; N's mechanism differs. D-cover10-23 |
| a-L3: revoked states | 5.6; HH-N11. D-cover10-25 |
| a-L4, b-L3: N's build | 2,000–4,000 lines, 2 PRs, partly serial; files listed (4.2) |
| b-M3: relay and the regtest | The anchor kept (65 bytes), script `6a`, the fee-only form is a bounty; HH-N14 in CI with every case both reviews list. D-cover10-11 |
| b-M4: the silent rate | Widened to 1e-3; N waits for signet counters. D-cover10-15 |
| b-L4: units against #356 | Labelled. D-cover10-22 |
| b-L5: multi-part payments | Restated under PW-17 and MT-71 (5.6) |
| a-N1 | `channel_sat` − F − the commitment floor (1,315) |
| a-N2 | "up to the receiving room" (98,685), not 200,000 |
| a-N3 | Output 0's script is `6a` |
| b nits | The N column is computed against the cap; #354's count cited as GitHub's +3,489 / −175 |

---

## 11. Changes, fix round 2 (re-checks of rev369a and rev369b)

| Finding | Fix |
|---|---|
| a RC1-H1, b R1-H1: the claim is false on the member's own commitment | 0.1a: the hole, the host's net by payment and fee level (`model.py` L), every path that publishes the member's commitment and how often (L2, crude), plain Lightning's same exposure (BOLT 3, BOLT 5), options (A) to (D) with costs. Recommended: (A), the absolute hold, in 1.0 inside CE-3; 5.6's hold now points to it. Tests HH-O1 to HH-O4. [CRITICAL] D-cover10-26; D-cover10-18 superseded; [UNCLEAR] D-cover10-29 |
| a RC1-M1, b R1-Nit: the mining host mis-computed | 0.1 and `model.py` J2: 330 − 44 r_m (at most about 290, nothing from 7.5 sat/vB), only with a sunk commitment; `--check` asserts it. Pools paid out of band are included. D-cover10-17, -27 |
| a RC1-M2, b R1-L1: an evicted rung is not rebroadcast | 0.1's precondition; the first-seen bound (at most about 480, J2); the resend in TB-L4 on every minimum-fee drop and conflicting spend; HH-R1; section 8. D-cover10-28 |
| a RC1-M3, b R1-M1: "long fee spike" understates; "go to miners" false in the spite branch | The claim now says "while fees are high (for 2,220 sat, above about 6 sat/vB for half a day, as on most days of 2024) … all but a few hundred sats", and "your host can't gain from that". `model.py` G3 gives the shares (2024: 20.1% and 42.8%). The miners sentence is gone |
| b R1-M2: host-run towers and paid miners missing from the exceptions | "all of your watchtowers offline or run by your host"; a miner or pool is inside the few-hundred-sats bound |
| a RC1-L1, b R1-L2: "by our estimates" missing | In the quoted claim; not for publication before HH-O1 to HH-O4, HH-N15 and HH-R1 |
| a RC1-L2: 2.4 × is not a lower bound | The smallest child (136 vB), so 332 vB and 2.18 ×; 0.1, 2.3, `model.py` J and `--check` |
| a RC1-L3: block buying | Listed in 0.1 and in the claim's exceptions |
| Both: the claim case by case | 6.2's table covers every case either review listed |
| Owner questions | 6.3: new Q2 (the member's own commitment, [CRITICAL] D-cover10-26, now D-cover10-38) and Q3 (the resend); Q1 and Q9 revised; old Q4 folded into Q2 |

---

## 12. Changes, round 3 (the owner, 2026-12-22: members do not lose)

| Request | Where |
|---|---|
| A section "Capped host cover for 1.0" and the recommendation re-derived toward "members do not lose" | Section 0R; 0.2, 5.1, 6.1 and 6.3 marked superseded where they differ; the header |
| 1) Capped B2 at F = 5,000 / 10,000 / 20,000 / 40,000 and the floor-matching 55,950: the four zones by year for 1,000 to 49,999 with the hold, what the member keeps, liquidity, the drain and its host-side caps, the honest cost | 0R.1 to 0R.4; `model.py` M1 to M4. The split decides the answer: CLAIM-FUTURE's member-first split changes no loss, allowance first does (D-cover10-30). Coverage rule, untrimmed 1,000 (D-cover10-33), budget B (D-cover10-32) |
| 2) Settle-later: what it removes, its costs, no refusals, the release gates | 0R.5; `model.py` M5, M6; H = h − A (46 blocks); D-cover10-34 |
| 3) Combinations: residual member-loss shares by size and year, and the strongest true claim for each | 0R.6; `model.py` M5 (per window by year), M6 (per life) |
| 4) Build cost and delay: capped B2 against settle-later | 0R.7; `model.py` F |
| 5) The owner's question, with a recommendation | 0R.8, Q11; [CRITICAL] D-cover10-35 |
| `model.py` and its tables | Section M; K and F gain rows; draft 3's tables unchanged; `--check` extended |
| Decisions | D-cover10-30 to -37 new; -4, -6, -7, -8, -12, -13 and -14 annotated |
| Tests | HH-C1 to HH-C10, HH-S1 to HH-S4 (6.4) |

---

## 13. Changes, fix round 3 (re-check 2 of rev369a and rev369b)

| Finding | Fix |
|---|---|
| a RC2-M2, b R2-M1: "at most all but 660" is false above the top level | 0R.6: a paragraph with the zone's frequency (M2, M5), and the recommended claim now says that above its top level (about 124 sat/vB for 12 hours at 2,220) the host can make the member lose all of it, at a cost above the payment; rows 1 to 3; 0R.8 (b)'s case; 6.2's 1.0 and N claims and its case table; "keep a payment at a profit". D-cover10-37 |
| a RC2-M1, b R2-M2: budget B counts held payments | 0R.4: B and S = 1 count only covered payments whose rungs are signed and not settled, plus what claims cost; the rule and the bound (host loss ≤ B per factory); concurrency and denial; options. 0R.1, 0R.5, 0R.6 (the cover the tables assume, [E]), 0R.8. `model.py` M4b, M5b and `--check`. HH-C5 amended; HH-C11 to HH-C14. D-cover10-32, -34 |
| a RC2-L1 | `model.py` M6b prints the 2025–2026 lives (98.84 / 21.69, 98.11 / 21.40, 0 from F = 5,000; 687 lives) |
| a RC2-L2, b R2-L1 | 0.1a: (A) reads "any commitment of its own"; a table of the other routes with the rule that closes each (S4, CN-9 and 12.3, `spec/watchtower.md` line 507, CN-8, 1.5's table); HH-O2 extended to payments below p_min and every trigger; HH-O5 (crash), HH-O6 (restore) |
| a RC2-L3, b R2-L2 | Honest cost at 5 and 50 sat/vB, and the silent-phone range (0R.0, 0R.4; `model.py` M4) |
| b R2-L3 | The claim adds the per-life view: about 1 in 7 of 2024–2026's lives |
| a RC2-N1 | M4's header: 5% a year, a member-month |
| a RC2-N2, b R2-Nit | 0R.6 and 0R.8 item 2: the per-life rows with settle-later do not fall steadily with F; the knee rests on the per-window rows |
| a RC2-N3 | The claim lists every "not covered" reason |

---

## 14. Changes, fix round 4 (re-check 3 of rev369a and rev369b; owner decisions D-chat-15 to -18, 2026-12-22)

| Request or finding | Where |
|---|---|
| 1) Rungs signed at release; HH-C2 and every place that said otherwise (rev369b R3-M1) | 0W.6; HH-C2 amended, HH-C15 new; 0R.7 spec and code rows; 4.1's ladder row; D-cover10-41 |
| 2) A hold with a way out: trimmed payments exempt, leave now by the member's own copy; what leaving costs for the pending payment (the success path, `channel.md` 4.3, 5.1, 5.3), when it is lost, by size and fee level; the default policy; the worst-case exit delay; every route (rev369a RC3-L2, RC3-L3; rev369b R3-M2) | 0W.0 to 0W.4; `model.py` W1, W1b, W2; D-cover10-38, -39, -45 to -47; 0.1a's (A) banner; D-cover10-26 amended |
| 3) A delay on the host's timeout on the member's copy: size, BOLT 3, revocation and penalties, LH-1, I-2; yes or no for 1.0 | 0W.5: yes, the CSV form with D = 144, plus the fee inside for every untrimmed payment; D-cover10-40 |
| 4) Cover terms per seat; a host-side budget only as a disclosed cap; the wallet's check before release; the three-mode setting; Smart against #359 | 0W.7; 0R.0 item 4, 0R.4 (B withdrawn), 0R.6, 0R.8 item 3; D-cover10-42 to -44; D-cover10-32 amended |
| 5) One table for the owner on D-chat-16's five questions; what the hold is for and what breaks without it | 0W.8; 0W.0 |
| 6) rev369a's three new Lows; the new HH cases | RC3-L1: no shared budget, so no seat waits on another (0W.7). RC3-L2: trimmed payments exempt and a pending leave stops releases (0W.1). RC3-L3: D-cover10-26 states what the owner gave up, with the options (Q-hold (c) to (e)). HH-W1 (host stalls after release), HH-W2 (member leaves now), HH-W3 (back-to-back), HH-W5 (each setting mode), HH-W6 (cover denied), and HH-W4, HH-W7 to HH-W10 |
| 7) The owner's questions rewritten | 0W.9: Q-hold and Q-setting, with recommendations; 6.3's banner |
| The claims | 0R.6's recommended claim and 6.2's 1.0 claim add the way out and the new "not covered" reasons; 6.2's case table gains a row; D-cover10-37 amended |
| `model.py` | Section W and its `--check` assertions; every earlier table prints unchanged |

---

## 15. Changes, fix round 5 (re-check 4 of rev369a and rev369b; owner assumption 4, 2026-12-22)

| Request or finding | Where |
|---|---|
| rev369a RC4-M1, rev369b R4-M1: the delay's host-side safety rests on an unwritten rule; a self-paying member can confirm its copy after T_conf and claim a payment refunded upstream | 0W.5 "The host's upstream timing" rewritten (T_conf = h + `fwd_delta` − D − U); new 0W.5a: options (i) replace by deadline, (ii) a host anchor, (iii) `fwd_delta` + 144 (with its cost on payers, `c` = 52 and the 15-block patience), (iv) no delay (by year, W4); the copies conflict and which wins; the pin's price (W5); the residual; choice (i); HH-W11 to HH-W13 (regtest in CI, MP-21); [CRITICAL] D-cover10-48; D-cover10-40 amended; Q-hold (a) carries the residual |
| Owner assumption 4: the delay is not assumed until its host-safety rule passes review | 0W.5's recommendation and 0W.5a: (i) does not by itself let the delay be assumed; it is built as its own commit; until (i) passes two reviews and HH-W11 to HH-W13, 1.0 is (iv), and every figure is given both ways (0W.4, 0W.8, Q-hold (b)) |
| rev369b R4-M2, rev369a RC4-L1: the exit bound leaves out the model's longest waits | 0W.4: the true bound, min(first calm block, the host's commitment, E plus the end-date hold), with W2's and W4's waits (204 days in 2024 at R = 5; no calm block at R = 0.1 in 2017–2024); what caps it (E; "leave now" removes only the host's part; a coin leaves at once); 0W.8 Q1 rated "Low in 2025-like markets; bounded by E in 2024-like ones" |
| rev369a RC4-L2, rev369b R4-L1: a restored wallet keeps the old freeze | New 0W.4a: the guard's `own_high` proves a restored copy current on the same device; on a new device "leave now" is the person's choice with the risk shown; tower copies after 1.0. 0W.1 item 3, 0W.4's route row, 0W.8, HH-W9 rewritten; D-cover10-47 now [OPTIONS] |
| rev369a RC4-L3, rev369b R4-L2: HH-C5, HH-C11 to HH-C14 test the withdrawn budget B | Restated per seat (S, N_s, k_c, no shared count) |
| rev369a (6), rev369b R4-N3: three tagged lines without an ID | 0W.5 (D-cover10-40), 0W.7 (D-cover10-44), section 11 (D-cover10-26, now -38) |
| rev369b R4-L4 to R4-L7, R4-N1; rev369a nits | HH-O4 with and without the delay; 0W.5's spec list gains the host's escalation (size re-estimated); the policy leaves once the person unlocks (0W.3, HH-W8); section 8 says the per-life model stops at E; "above the success's coinless rate (W1)"; the path takes about 4 to 6 blocks; the disclosed worst case is not a cap |
| `model.py` | W4 (by year: option (iv)'s cost, the delay's waits past the 30-day term, the longest waits) and W5 (T_conf by hint, the pin's price), with `--check` assertions; every earlier table prints unchanged |

## 16. Changes, fix round 6 (re-check 5 of rev369a and rev369b)

| Request or finding | Where |
|---|---|
| rev369b R5-M1, rev369a RC5-L2: the host's replacement is tested only in its own mempool | HH-W11 rewritten: nodes A (miner, holding the member's copy), B (host), M (member), p2p only; runs (a) to (d); the block mined on A must contain the host's commitment. Rule (i) gains step 5 (direct submission as a fallback) and the relay assumption (Bitcoin Core ≥ 28.0). The relay rules cited from the Bitcoin Core 28.0 source (0W.5b), with the one [U] HH-W11 settles |
| rev369a RC5-L6, rev369b R5-L3: MP-21 is not defined | 0W.5b defines it: what runs, the pass rule, where it runs (CI on GitHub's runners), what it decides. The delay is not assumed until it passes. Owner assumption 4 recorded with its date and wording (0W.5) |
| rev369b R5-M2: the slack assumes the host starts before the payment exists; "the 15-block patience" has no source | 0W.5b's table (`model.py` W5): 135 under (b′) and −9 under (c′)/(d′) in the binding shape (133 and −11 at depth B); 152 and 8 only under I-2 as built. The patience cited to #361 D-claim2-7. What a negative slack means, and the choice: the delay only with (b′) (D-cover10-49); HH-W12 run (c) |
| rev369a RC5-L1, rev369b R5-L1: the pin's price | A replaced pin costs the attacker nothing; the host's grief bound min(p, 1,240·a + 380) + 380·r per seat-channel, in 0W.5a, 0W.7 and D-cover10-48; "can recover" dropped; `replace_cost` uses the host commitment's own 380 vB (rev369a nit) |
| rev369a RC5-L3, rev369b R5-L2: "confirmed" has no depth | Rule (i) step 2: B deep by T_conf; deeper reorgs in the residual; HH-W12 run (d) with `invalidateblock` |
| rev369a RC5-L4: a stale restored copy offered "leave now" | 0W.4a: never offered when `own_high` > n, with its own text; 0W.3 row; HH-W9 (b) and (d) rewritten; D-cover10-50 |
| rev369b R5-L4: "the fully signed copy from the journal" | 0W.4a: completed at broadcast with what the journal holds; HH-W9 (a) depends on D-cover10-47 |
| rev369a RC5-L5, rev369b R5-L5: the claims lead with the delay | 0R.6, 0.2 and 6.2's claims, 6.2's row, 0W.0, 0W.4's columns, 0W.8 and D-cover10-38 lead with (iv); the delay in brackets |
| LH-1 (#360, `b083d3d9`) 4.10's checklist for this note | 0W.10, with each item's place: 0W.1 item 3, 0W.3, 0W.4, 0W.5, HH-C15; the spec-pass items listed |
| Nits: BIP 431 vs package RBF; revoked copies also spend the channel output; a host replacing a released payment's leave | 0W.5a step 3 and its conflict list; 0W.4's route table |
| `model.py` | W5: `host_slack` and the shapes table, the B-deep columns, the 380-vB replacement; `--check` asserts 152/152/144/135/120 and 8/8/0/−9/−24, the depth-B figures and that only (b′) keeps positive slack in every shape |
