# Claim safety: future answers to the small-payment floor (proposals for the owner)

Design note, 2026-12-21, job `claimplans`; fix round 1 the same day. **SAFE lane, documents only.** It changes no spec, code or test; it adds one arithmetic script (`tools/claimsafe/future.py`) and two rows in `docs/ROADMAP-1.0.md`. **Both proposals here are PROPOSED. Neither is adopted.** Every choice is a D-claimfuture row (section 7), for the owner.

## Changes, round 1 (reviews rev356a and rev356b, both NACK)

- **Proposal B redesigned (both H1).** Round 0 recommended letting the member keep the part of the allowance F that its claim did not spend (D-claimfuture-8 (i)). That paid a member about 47,000 sat per seat for holding an incoming payment unfulfilled and forcing the host on chain. **B2 now returns the allowance:** the covered payment's success leaf is 2-of-2, the host pre-signs every claim rung, and each rung pays the member exactly what today's plain rung pays at the same rate; the allowance pays only the rest of the fee, and what it does not pay goes back to the host in the same transaction (3.1, 3.4a). Neither side gains from forcing the close; a member that mines, or colludes with a mining pool, still can (up to F + 330 per seat and factory), and no design without a consensus change removes that (3.4a, 3.9). **B is therefore weaker than round 0 said.** The cost model, the B1/B2 comparison, the verdicts and D-claimfuture-5, -6 and -8 are redone; D-claimfuture-11 and -12 are new.
- **B's signing changes listed (rev356a M2, rev356b L5):** the success leaf, the host's rung signatures, the host's HTLC-timeout transaction, the penalty ladders, the state and claim blobs, `chan_rungs.c`, the signer, the journal, restore (3.2a, section 5).
- **Proposal A's trigger is not fraud-only (rev356b M2, rev356a L4).** A member can release the seal to its towers without sending the fulfil, and frame an honest host. What a tower must see, and what is provable, is in 2.1a; A is renamed a **withheld-release fund**, its per-host sanction is dropped, and its verdict is adjusted.
- **Numbers (rev356a M1, rev356b L1):** the collusion ratio is about 16 times, not 30; with T1-4's path a colluding miner breaks even at about 13% of the hash rate, not 6% (2.4).
- **The cap (rev356b M1, rev356a L1):** "the cap holds" now states the floor's own miss rate, 1.6% to 4.0% of windows, and what B changes there (0, 1.2, 3.5).
- **D-clientfees-4 quoted with its condition (rev356b M3, rev356a H1);** B2 meets it in substance but not in letter: [DEVIATION] D-claimfuture-11.
- **Wording (rev356b M4, rev356a nit 1):** residuals are described as an economic floor, capped and disclosed, in the owner's words; the comparison's column is now "What is left, and who can cause it".
- **Smaller fixes:** the member keeps 660 sat at the top rung, not 330 (N1 of both); the register row is 852 (rev356b N3); the onset window of 1.3 (b) quantified (rev356a L2, rev356b L4); the low-rate path is linearised (rev356b N2); the crash rate is a proxy (rev356b N4); F rests on the member's announced floor (rev356b L2); capital is locked "typically seconds", at most to the release deadline (rev356b L3); the path's 1,063 vB against #310's 1,084 (rev356a nit 2); the designer's posts on host-paid closes (rev356a nit 3).

**Owner framing (2026-12-21).** A host can take at most the unprotected cap (1% of the channel, at most 10,000 sat) per incident, and only if it withholds a released payment and closes into a long high-fee stretch. Gazpacho is trustless; what remains below the floor is an **economic floor**, capped and disclosed, set by the market and the host's own costs. This note checks that framing with numbers (section 1), then works out two possible future answers that would narrow the floor further:
- **Proposal A, a withheld-release fund:** a fee-paying tower pool that pays a claim's fee only when a released payment is on a confirmed host commitment and the plain ladder cannot reach the market (section 2);
- **Proposal B, host-funded enforcement as a factory term:** a host that offers better terms pre-funds each small payment's claim fee inside its own commitments, where it cannot take it back and the member cannot take it either (section 3).

> **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. Per `NO-REFUSALS.md` 2.5 (#359, open), that one payment can be up to p_min − 1 below its protection level (49,999 if the owner picks D-norefuse-14 (b)), and up to about 141,993 sat in the floor's miss in any stretch since 2017 (`payment_max_sat` is 200,000), plus the member's own unprotected sends up to `UNPROTECTED_MAX`. Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14); the text below is kept as written for the merged rules. Section 0 below already shows the framing does not hold even under the merged rules (the floor's miss).

**Built on:**
- `CLAIM-SAFETY.md` (#310, merged): the host goes first, the claim ladder, p_min, C2 (one released payment at a time), L6 and `UNPROTECTED_MAX`.
- `CLAIM-WAYOUT.md` (#347, branch `claim-wayout` at `262f0219`): balance backing (D-wayout-1), the wallet coin (D-wayout-2), the hooked top-rung twin (D-wayout-3), strict mode (D-wayout-9), and the rejection of host funds in its 4.2 (d).
- `TOWER-FEE.md` (#348, branch `tower-fee` at `8cd70d5c`): the helper's arithmetic (1.3), pool caps and payment models (5), the claim-floor gap D-towerfee-26.
- `CLAIM-FLOOR.md` (branch `claim-floor` at `5cb316cd`): p_min by D, lifetime and backing; the join screen; announcing the coinless floor (D-claimfloor-7); the floor's miss rates (5.2).
- Claim safety part 1 (#354, branch `claim-build-1`): the host's timeout at nSequence D, the TRUC ladder with top fee p − 330 (`chan_rungs.c`).
- `PAYOUT-FEE-SETTING.md` (#344, branch `fee-study`): the host's prepaid rate R (D-feestudy-3).
- `spec/channel.md` 1.2 (`UNPROTECTED_MAX`), 4.3 (scripts), 4.4 (anchors), 4.5 (values), 5.1 and 5.2 (the HTLC transactions, CN-12, CN-13), 6.1 (who pays), 7.3 (L6, L9), 10.3 and 10.3a (penalties), 11.2 (`state_blob_size`).
- `docs/notes/client-fee-versions.md` (#293): D-clientfees-1 options E and F, D-clientfees-4 and -5, which are the register's rows 849, 852 and 853.

**Scope.** As #310: the first milestone's advanceless design-2 trees, D = 144 unless stated.

**Marks.** **[C]** spec on `main` at `360ee16c`. **[#310]**, **[#347]**, **[#348]**, **[#344]**, **[floor]** (CLAIM-FLOOR), **[#354]**: carried over from those documents, not measured again. **[R]** reasoned or computed here with `tools/claimsafe/future.py`. **[E]** a size estimated here, to be fixed at a spec pass. **[A]** an assumption, stated as such. Nothing here is newly measured on fee history.

---

## 0. The answer, in plain words

**The owner's framing holds, with two corrections.**

> **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. Per `NO-REFUSALS.md` 2.5 (#359, open), that one payment can be up to p_min − 1 below its protection level (49,999 if the owner picks D-norefuse-14 (b)), and up to about 141,993 sat in the floor's miss in any stretch since 2017 (`payment_max_sat` is 200,000), plus the member's own unprotected sends up to `UNPROTECTED_MAX`. Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14); the text below is kept as written for the merged rules.

- **The cap holds, inside the floor's own margin.** On every host commitment, L6 holds the total unprotected value at or below `UNPROTECTED_MAX` = min(1% of the channel, 10,000 sat). C2 allows one released, unsettled payment per channel. So one incident, which means one host commitment confirmed, takes at most the cap from one member, **or** one payment at or above p_min in a stretch beyond the floor's margin, which the shipped floor misses in **1.6% (lives of 30 days or less) to 4.0% (61 to 90 days)** of windows since 2017 [floor 5.2]. Such a payment is lost whole and can exceed 10,000 sat. A host that closes many channels in one stretch can take this from each of them.
- **Closing just to steal loses money**, if the host's commitment confirms inside the stretch. Its commitment with its anchor child (about 380 vB) then costs 2.1 to 2.4 times the payment, before its tree path.
- **The second correction.** A host that confirms its commitment just *before* a stretch it expects pays the calm rate, not the stretch rate. At 5 sat/vB that is 1,900 sat against a 10,000-sat take, but the stretch must start within about 13 to 21 blocks or the ladder confirms. A host that is closing anyway (shutting down, a deadline close, a forced exit) pays nothing extra to steal. So the bound is **the cap (or the floor's miss), taken where fees allow it**. The host's cost does not bound it in every case (1.3).
- **Who can see it.** The member's wallet sees it, because the revocation is withheld within seconds. The member's towers see a confirmed host commitment carrying a payment whose seal they hold, but they cannot tell a withholding host from a crash or from a member that sent the seal and never the fulfil (1.4, 2.1a). Third parties cannot: on chain it looks like any expired payment.

**Proposal A (withheld-release fund): technically possible, cheap in expectation, but a weak answer.** It is a deterrent only: in the top-rung form the member still receives 660 sat. Its trigger is a confirmed, unrevoked host commitment carrying a released payment; nothing a tower holds proves that the host had the secret, so it also fires on crashes and on members who release the seal and withhold the fulfil, and it cannot fairly sanction a host. The fund spends 14,000 to 62,000 sat per incident at 50 to 200 sat/vB, and up to about 102,000 to match the 50,000 floor. That is about 30 to 1,000 sat per member a year at the assumed 0.1% to 1% incident rates. Colluders who confirm before a stretch can make it spend about **16 times** what they pay (path not counted); with a miner of about 6% of the hash rate they break even without the path, about **13%** if they also pay T1-4's path. The wallet cannot check the fund before a release, so it lowers no floor and does not remove the refused band. **Verdict: viable only as a provider's paid deterrent, behind D-wayout-3 and the fee-paying tower. It is not the answer to the floor.**

**Proposal B (host-funded allowance, round 1): buildable with no consensus or policy change; it removes the refused band for anyone, a newcomer included, and the member cannot keep the allowance.** The recommended form (B2) puts the allowance F **inside the payment output** on the host's commitment (p + 330 + F) and makes the claim's success leaf **2-of-2**: the host pre-signs every claim rung. Each rung pays the member exactly what today's plain rung pays at the same rate; F pays only the rest of the fee, and the unspent part goes back to the host in the same transaction. The claim's top rate is that of a p_min payment. F is about 56,000 sat at the 50,000 floor and 89,000 at 78,000, locked only while a small payment is pending. Neither side profits from forcing the close: the member's take is today's to the satoshi, and the host gets F back or sees it burned as fee. **What is left, and new:** a member that mines, or colludes with a pool, can claim at the top rung and get the burned F back from its own block: up to F + 330 per seat and factory. No pre-signed transaction can make its fee depend on the market, so no design without a consensus change removes this; the host can only price it (a seat fee, a smaller allowance cap). **Verdict: B is weaker than round 0 said. It is the strongest answer against a host, but it moves a priced exposure onto the host; a SAFE spec pass and the owner's terms decision first (D-claimfuture-5, -12).**

---

## 1. The facts, verified

### 1.1 The cap

`UNPROTECTED_MAX` is "1% of the channel, at most 10,000 sat" [C: `channel.md` 1.2]. L6 counts trimmed pending payments, untrimmed ones below `htlc_safe` and L7's payments, **together**, against it on each commitment, and refuses what overflows [C: `channel.md` 7.3]. #310 adds every incoming payment below p_min to the same budget [#310 9.1 item 5; floor 2.4].

| Channel | Cap | Note |
|---|---|---|
| 1,000,000 sat and up | 10,000 | The ceiling |
| 500,000 | 5,000 | |
| 200,000 | 2,000 | Below `htlc_min` (2,220 sat): every untrimmed payment below p_min is refused, only trimmed ones are counted [R] |

### 1.2 One release at a time bounds the take per incident

> **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. Under the package a released payment below p_min is no longer refused or counted in L6; it is counted in E_rel and bounded by C2 alone (`NO-REFUSALS.md` 2.4). Per `NO-REFUSALS.md` 2.5 (#359, open), that one payment can be up to p_min − 1 below its protection level (49,999 if the owner picks D-norefuse-14 (b)), and up to about 141,993 sat in the floor's miss in any stretch since 2017 (`payment_max_sat` is 200,000), plus the member's own unprotected sends up to `UNPROTECTED_MAX`. Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14); the text below is kept as written for the merged rules.

- **C2:** one released, unsettled payment per channel; a second waits seconds, until the first settles [#310 4.5, C2].
- **Only a released payment can be taken.** For an unreleased one the member never gave the secret, so the host's timeout only fails the payment back to the payer: no member money moves.
- **A released payment below p_min fits the budget.** It is at most the cap, since a single payment between the cap and p_min is refused [floor 2.4; #347 3.3].
- **A released payment at or above p_min is protected, except in the floor's miss.** Its claim's top rate is above the market of all but the floor's accepted residual windows: **1.64% (lives of 30 days or less) to 3.96% (61 to 90 days)** of windows since 2017 [floor 5.2; #310 4.2 "about 2-3% of lives"]. In such a window it is lost whole, whatever its size.
- **The trimmed payments** pending on that commitment are inside the same budget.

So **per incident, the take is at most the cap, or one payment at or above p_min in a stretch beyond the floor's margin (1.6% to 4.0% of windows)** [R from C and floor 5.2]. An incident is one host commitment confirmed, which also ends that channel, so it is once per channel. A host closing N channels in one stretch can take this from each.

### 1.3 The host's own cost

**Sizes** [R from `channel.md` 4.2 to 4.5 and #348 1.1]. The host's commitment with one payment output is about 210 vB: the member's commitment's 197 + 43 vB, less 30 for the P2A output against a keyed one. Its child through the P2A is 153 vB, so about 363 vB in all, 406 with two payment outputs. #310 4.3 rounds this to **about 380 vB**, used here. The host also needs its tree path. T1-4 is about **1,063 vB** at the market rate, its 4 steps each with a child (`exit.md` 5.10: C_leave 10,626 sat at 10 sat/vB); #310 4.3 gives 1,084 vB for today's 4-member tree, a 2% difference that changes no conclusion. The path is **linearised** here: below 10 sat/vB `exit.md` 5.10 gives less (0 at 1 sat/vB, where the anchor-only children reach it), so the low-rate rows below overstate the host's cost. The path costs nothing where its steps are already on chain.

**A payment p can be waited out** only in a stretch above its top rate (p − 330)/152 for D/2 blocks [#310 1.4, 4.2]: 12.4 sat/vB at 2,220 sat, 30.7 at 5,000 and 63.6 at 10,000. The payment output holds p + 330 and the top rung's fee is p − 330, so the member keeps **660 sat** at the top rung [C: `channel.md` 4.5; #354 `GZ_CH_CLAIM_KEEP`]; #310 and #348 say 330.

**(a) The host closes just to steal, and its commitment confirms inside the stretch** [R]. Its commitment alone costs 380 × (p − 330)/152 = 2.5 × (p − 330). That is 4,725 sat at 2,220 (2.1 × p), 11,675 at 5,000 (2.3 × p) and 24,175 at 10,000 (2.4 × p), plus the path (13,218 / 32,659 / 67,626 at those rates). The gain is at most p − 2.5 × (p − 330), which is negative for every p above 550 sat. **A loss.**

**(b) The host confirms just before a stretch it expects** [R]. The claim's ladder starts at 0.11 sat/vB and climbs × 1.5 every 2 blocks, so the host needs the market above each rung as it matures [#310 5.1, #354], not at the moment its commitment confirms. A host that predicts a stretch's onset can confirm at the calm rate r_c:

| r_c (sat/vB) | Commitment | With T1-4's path (linearised) | Net on a 10,000-sat take (with path) |
|---|---|---|---|
| 1 | 380 | 1,443 | 9,620 (8,557) |
| 5 | 1,900 | 7,215 | 8,100 (2,785) |
| 10 | 3,800 | 14,430 | 6,200 (−4,430) |
| 26.3 | 10,000 | 37,950 | 0 (negative) |

**The onset window is short.** The ladder's rung at 1.25 sat/vB matures at block 13 and the first rung at or above 5 sat/vB (6.3) at block 21 [R, `future.py`; #310 5.1]. A host that confirmed at 1 to 5 sat/vB needs the market to rise above the maturing rungs within about **13 to 21 blocks** (2 to 3.5 hours) and then stay above the top rate to D/2, or the claim confirms. The bet can fail: if the stretch does not come, the ladder confirms, and the host has paid its close and lost the customer for nothing. **#310 4.3's "to open the window at that stretch, the host must confirm its own commitment there" is the usual case, not a bound** (D-claimfuture-1); the conclusion rests on (c).

**(c) The host is closing anyway** (it is shutting down, its deadline forces a close, it is forcing members out before E). Its commitment and path are paid in any case; stealing costs only the choice of moment, which in a stretch it may already have, and a customer it is losing anyway [#310 4.3: "members the host would force out at E anyway carry no such stake"]. **The marginal cost is about zero.** This is the case that makes the cap the real bound.

### 1.4 Who can detect it

| Who | What it sees | When |
|---|---|---|
| The member's wallet | The revocation withheld after its fulfil (#347 6.1), then the host's commitment on chain carrying the released payment | Seconds; then at confirmation |
| Its towers | Each holds the payment's claim ladder, sealed to the host's commitment txid, and the seal once the member releases (#310 6.1: the seal leaves at step 5, **before** the fulfil at step 6). A confirmed host commitment that decrypts a ladder shows a payment **released to the towers** on a commitment the host published. It does not show that the host received the fulfil. The same sight follows (i) a host withholding the revocation; (ii) an honest crash between fulfil and revocation (a proxy for its rate: #310 1.5's member tree drops, 1 in 60,000 to 1,300,000 payments); (iii) a deadline close of a settle the host never saw (#347 4.3); (iv) **a member that sent the seal and never the fulfil**, after which an honest host must close at its go-on-chain deadline; (v) a **revoked** host commitment that carried the payment, where the penalty, not the claim, must win (#347 4.3: "a tower or watcher never broadcasts claim rungs against a commitment whose revocation it holds"). It then sees the rungs fail to confirm and the host's timeout spend the output after D | At confirmation, and at D |
| Third parties | Nothing distinguishing. Payment outputs are P2TR; the hash sits in an unrevealed leaf; the host's HTLC-timeout after D looks like any expired payment. The member can show the success leaf and the secret, which proves the output was for that hash. It cannot prove the host had the secret first | Never, from the chain alone |

So a fund or a reputation service can act only on what the member's own towers report, and that report cannot tell (i) from (ii) to (iv) (2.1a).

---

## 2. Proposal A: a withheld-release fund (PROPOSED)

A narrowed form of #348's pooled cover (5.2, 5.3) and D-clientfees-1's spirit of outside funding: a tower pool, run by a wallet provider, that pays **only** for one event. Round 0 called it "fraud-only"; its trigger cannot tell fraud from a crash or from a member's own withholding (2.1a), so it is renamed.

### 2.1 Shape

- **Mechanism:** the hooked TRUC twin of the top rung (#347 4.5, D-wayout-3), held only by the fund's helper towers. Twin: 165 vB, a 240-sat P2A, fee p − 570. The helper's 153-vB child spends the P2A and one confirmed coin of the fund [#348 1.1, 1.3].
- **Trigger, the only one (2.1a):** a host commitment confirms; the helper holds a claim ladder sealed to its txid and the seal; the helper holds **no** state blob for that txid (it is not a revoked commitment) and has been told by no counting tower that it is; and the claim's plain top rung cannot reach the market. Nothing else: no payouts, no tree steps, no penalties (those are #348's other services).
- **Action:** at the market rate r, the twin plus child as a 1p1c package that replaces the plain top rung (package RBF), re-bid with a fresh child every block (#260's engine) until the claim confirms or the cap is spent [#348 2.4].
- **Prerequisites:** D-wayout-3 adopted: its pinning analysis reviewed, its regtest (an occupant, a cycled child, a re-pushed plain rung) and the v2/v3 replacement question [U] answered. Every rung TRUC (D-wayout-14, built in #354). #348's fee-paying tower built.

### 2.1a What the tower must see, and what is provable

A fair "fraud" trigger would need two facts: **(F1)** the host's commitment that confirmed carries the payment and is the host's latest (not revoked), and **(F2)** the host had received the fulfil (so it held the secret and withheld the revocation).
- **F1 is checkable.** The commitment is on chain; the ladder sealed to its txid shows the payment is on it. Whether it is revoked: the helper knows only if it is also one of the member's state-blob towers (`channel.md` 11.1: a state blob is keyed by the revoked commitment's txid), or if the member's counting towers answer a query. A fund's helper that is not a counting tower must ask one, and a missing answer must mean "do not act" (case (v) of 1.4; #347 4.3).
- **F2 is not provable today.** The fulfil travels inside the channel's encrypted session; the host signs no receipt. The host's next signed message after a fulfil (its `commitment_signed` that settles the payment) is exactly what a withholding host does not send. The upstream settlement that would show the host used the secret is between the host and its own peer, and carries no time against the commitment's confirmation. The only party that can show the fulfil was sent is the member, by its own word.
- **Could it be made provable?** A host-signed acknowledgement of each fulfil (a new message, before the member sends the secret? then it acknowledges nothing; after? then the host withholds it as it withholds the revocation) does not help: whatever the host must sign after receiving the secret, a withholding host does not sign. The narrow exception is a payer that is a member of the same host and shows a host-signed state settling the same payment hash, which proves the host used the secret, but not when; it covers few payments. [R]

**So the trigger is "a confirmed, unrevoked host commitment carrying a released payment", not fraud.** Consequences:
- the fund also pays on crashes (rare) and on **members who release the seal and withhold the fulfil**. Such a member gains nothing alone (it still receives 660 sat, against p if it had settled), but with a colluding miner it drains the fund as 2.4 describes, without any host's help;
- **no sanction against a host can rest on these counts.** Round 0's per-host bound ("the provider stops serving that host's factories and publishes the count") would let members frame honest hosts. It is dropped (2.5): the per-host bound is now a cap on the fund's own spending per host, with no publication.

### 2.2 The threshold and the cost per incident

The package confirms at r when the fund's outlay T (child fee less the 240-sat anchor) is 318 × r − (p − 330), plus about 32 sat of incremental relay fee [R]. It adds nothing until T > (318/152 − 1) × (p − 330) ≈ **1.09 × (p − 330)**, more than the payment [#348 1.3, D-wayout-18]. When the market is below the plain top rate the plain rung confirms and the fund pays nothing.

**Fund outlay per incident (sat)** [R, `future.py`]:

| Payment p | 10 sat/vB | 50 | 100 | 200 | To match the 50,000 floor (326.8 sat/vB) | To match 78,000 (511.0) |
|---|---|---|---|---|---|---|
| 2,220 (`htlc_min`) | 0 | 14,042 | 29,942 | 61,742 | 102,057 | 160,636 |
| 5,000 | 0 | 11,262 | 27,162 | 58,962 | 99,277 | 157,856 |
| 10,000 (the cap) | 0 | 0 (plain rung reaches 63.6) | 22,162 | 53,962 | 94,277 | 152,856 |

For comparison, at the same rates the host's commitment costs 3,800 / 19,000 / 38,000 / 76,000 sat (+ the path 10,630 / 53,150 / 106,300 / 212,600) **if it confirms inside the stretch** (1.3 (a)), and much less if it confirms before (1.3 (b)).

The "match the floor" columns are the per-incident cap that would give a below-floor payment the same top rate as a p_min payment, so the fund then covers every stretch the floor itself covers.

### 2.3 Yearly cost per 1,000 members

**Assumptions [A]**, since there is no data:
- the incident rate f, meaning a host commitment confirming with a released payment in a stretch above the payment's top rate, is 0.1%, 1% or 5% of members a year. 5% is a stress case: it means one host in twenty robbing every member it has, every year;
- one incident per affected member;
- the cost per incident is a table cell.

| f | At 100 sat/vB, p = 5,000 (27,162) | At 200, p = 2,220 (61,742) | At the floor cap (102,057) |
|---|---|---|---|
| 0.1% (1 incident) | 27,162 sat a year (27 per member) | 61,742 (62) | 102,057 (102) |
| 1% (10) | 271,620 (272) | 617,420 (617) | 1,020,570 (1,021) |
| 5% (50) | 1,358,100 (1,358) | 3,087,100 (3,087) | 5,102,850 (5,103) |

Honest crash-closes add little. At 300 small payments per member a year and #310 1.5's 1 drop in 60,000 to 1,300,000 payments, used as a proxy for a host commitment confirming with a released payment pending, that is 0.2 to 5 a year per 1,000 members, and the fund pays only for those that fall in a stretch [A]. **A deterrent that works should drive f toward zero for rational hosts**, so what the fund mostly pays for is griefing and collusion (2.4).

### 2.4 Abuse risks

1. **Collusion to drain the pool.** A host and a member, one person in both seats, or a member alone that releases the seal and withholds the fulfil (2.1a), get a released payment onto a confirmed host commitment in a stretch. The fund then pays 318 × r − (p − 330) to miners. The colluders get nothing back unless they mine. They pay the commitment (380 × r_c), the claim's own fee (p − 330) and, unless its steps are already on chain, the path (1,063 × r_c). At r_s = 200 and r_c = 5, p = 2,220: the pool burns 61,742 sat against 1,900 + 1,890 = 3,790, **about 16 times** what they spend (32 times the commitment alone); with the path, 9,105 sat, about 7 times [R].
2. **With a miner.** A miner with hash share α gets α of every fee back. Per incident at p = 2,220, r_s = 200, the colluders break even at:

   | r_c | Path not counted (already on chain) | With T1-4's path |
   |---|---|---|
   | 2 sat/vB | α ≈ 4.1% | α ≈ 7.2% |
   | 5 sat/vB | α ≈ 5.8% | α ≈ **12.9%** |

   A 10% miner nets about 2,763 sat per incident without the path and loses about 2,020 with it; a 15% miner nets 6,040 / 1,522 [R]. If the host confirms inside the stretch (r_c = r_s = 200), even α = 30% loses about 36,000. So the pool's real exposure is to **mining pools of 4% to 13% colluding with hosts or members who time the onset of stretches**, less where the path is already on chain (a factory's end, a host closing anyway).
3. **Sybils.** Each incident needs a real factory seat (the host's liquidity and the seat fee), a real confirmed host commitment spending a distinct channel output, and a real stretch. Sybils do not make stretches; they only multiply incidents within one.
4. **A host-run fund.** The host's operator funding the pool that is meant to punish it. As #348 5.4 (D-towerfee-19): its tower does not count, and a second independent one is required.
5. **Incentive not to pay.** Under a subscription every sat not spent is the provider's [#348 5.3]. Receipts, published counts of the fund's own payments and the member's TF-5 scoring answer it.

### 2.5 Bounds

| Bound | Proposed | Checked by |
|---|---|---|
| Per incident | A cap, reserved before acting and enough to keep bidding to the claim's deadline (#348 2.4): at most the "match the floor" column (about 102,000 at the 50,000 floor), less on cheaper tiers | The order's readable header (#348 7.2) |
| Per member | One incident per channel (it ends the channel); a period cap, e.g. one a year | The pool, per subscriber |
| Per factory output | One incident per channel output, checked on chain: the confirmed host commitment spends that output | The chain |
| Per host | A spending cap per host terms key per period: the fund stops paying above it. **No publication and no refusal to serve:** the trigger cannot tell a withholding host from a framed one (2.1a) | The pool |
| Per stretch | The pool's period cap and float floor; below the floor new incidents get nothing extra and the pool alerts (TF-9) | The pool |
| Revoked commitments | Never: the trigger requires that no counting tower holds a revocation for the txid | The helper, by query (2.1a) |
| Hash-share collusion | Not boundable by the pool beyond the caps above | — |

### 2.6 What it does not do

- **It does not make the member whole.** At the top rung the member receives 660 sat with or without the fund [1.3; #348 1.3 says 330]. The fund denies the host the payment, and nothing more.
- **It does not lower p_min, and it does not remove the refused band.** The member's wallet cannot check the pool's solvency or its willingness before a release. The floor counts only backing that is locked and present on the commitment [floor 2.2 item 5; #347 4.2 "lowers it only if contracted and locked"].
- **Above its cap it can make things slightly worse.** A helper that started and stopped leaves the claim at the twin's rate (p − 570)/165, against (p − 330)/152 [#347 3.2, "hooked twin, worst case": 10,000 sat goes from 15.8% to 18.7% of lives in 2024–2026]. So a helper must be funded to the deadline or not start.
- **It cannot sanction a host** (2.1a).

**A make-whole variant (A2), not recommended as it stands.** A twin of a *low* rung would let the member keep about p, the fund paying about 318 × r, about p − 330 more per incident. But a helper that stops leaves a low-rate twin in the mempool. An occupant on it then blocks the whole plain ladder, since the plain rungs cannot out-pay twin plus occupant in absolute fee once the occupant pays more than about p − 330. The claim is then held below the market until D. That is worse than having no fund. It needs its own pinning analysis before it is an option (D-claimfuture-4).

### 2.7 Verdict on A

**Viable only as a provider's paid deterrent**, after D-wayout-3 and #348's tower:
- about 30 to 1,000 sat per member a year at the assumed 0.1% to 1% rates;
- per-incident caps of 14,000 to 102,000 sat;
- bounded per incident, member, output and per host's spending, never against a revoked commitment.

**It is not the answer to the floor:** the member is not made whole; the wallet cannot count it; its trigger is not proof of fraud, so it pays for members' own withholding and cannot sanction a host; and colluders with 4% to 13% of the hash rate (path not counted, or counted) can drain it once they time a stretch's onset.

---

## 3. Proposal B: host-funded enforcement as a factory term (PROPOSED)

The brief's idea: a host that offers better terms pre-funds each member's claim fee on its own commitments, signed into every state, so it cannot withdraw it. This is D-clientfees-1's option E (a larger host-funded keyed output) moved from the **member's** commitment, where #293 studied it, to the **host's**, where the claim is. #347 4.2 (d) rejected host funds because "the host is the adversary; a host-funded fee on the claim is what the host would stop paying". Signed into the commitment, the host **cannot** stop paying: that is what makes B work.

**The round-1 rule: the allowance can only pay fees.** Round 0's B2 let the member keep whatever part of F its confirming rung did not spend. Both reviews showed that a member could then receive a payment (a self-routed one costs only routing fees), hold it unfulfilled until the host must go on chain, and claim p + 330 + F at the calm rate: about 47,000 sat per seat, repeatable on every seat whose seat fee is below F. Every form below therefore leaves the member **exactly what today's plain ladder leaves it at the same rate**, and returns the rest of F to the host.

**The designer.** The posts favour a host that bears unilateral closes: "the burden of unilateral close is placed on LSPs" (1242/1) and "force the LSP to handle unilateral closes and pay for them" (1143/26). They also expect such costs to come back: "the higher expenses will be passed by the LSP to its client" (1143/1). No post speaks to small in-flight payments or a host-funded claim allowance, so B is otherwise not settled by the designer ([OPTIONS], D-claimfuture-5); 3.3 counts the seat fee as where B's cost returns.

### 3.1 The forms

**B1 as briefed (round 0), rejected: a member-keyed fee output.** An extra output of F sat, key path to a member key, spent by the claim as a second input. The member can sweep it with no secret at all: a gift at every host close and an incentive to force one. Not offered.

**B1 (round 1): a separate host-signed allowance output.** An extra output of F on the host's commitment, with two leaves: 2-of-2 (member and host), and the host alone after D. The host pre-signs (`SIGHASH_ALL`) each claim rung spending the payment output and this output together, with the member's output and a host refund output fixed per rung (the split of B2 below). About 108 vB more per rung [E] and +43 vB on the commitment. It works; B2 does the same with less.

**B2 (round 1), recommended: the allowance inside the payment output, spent only through host-signed rungs.**
- **The output.** On the host's commitment the covered payment's output holds **p + 330 + F** instead of p + 330 [C: `channel.md` 4.5].
- **The success leaf becomes 2-of-2** for covered payments only: `OP_SIZE 32 OP_EQUALVERIFY OP_HASH160 <RIPEMD160(payment_hash)> OP_EQUALVERIFY <host_htlcpubkey> OP_CHECKSIGVERIFY <member_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY` (today's offered-success leaf with the host's key added, `channel.md` 4.3). The timeout leaf and the revocation key path are unchanged.
- **The host pre-signs every rung** of the claim ladder, `SIGHASH_ALL`, when it asks the member to co-sign the commitment (its txid is fixed before signing, and the sighash does not cover the secret, so the host signs without knowing it).
- **Each rung at rate r_j has up to two outputs:**
  - the member's payout script: **p + 330 − m_j**, with m_j = min(⌈r_j × 152⌉, p − 330), exactly the fee today's plain rung at r_j would charge it [#354 `chan_rungs.c`];
  - the host's refund: **F − a_j**, where the rung's fee is ⌈r_j × 220⌉ and a_j = fee − m_j is the allowance's part. The refund's script is a P2TR with the `NUMS` internal key and one leaf `<host key> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY`, like the host's `to_remote` on the member's commitment [C: `channel.md` 4.3], so nobody can attach a child to an unconfirmed rung through it (no pinning handle). When the refund would fall below 330 sat it is left out and goes to the fee; the rung is then 177 vB.
- **The ladder** runs with today's schedule (0.11 sat/vB × 1.5 every 2 blocks, the top by D/2) up to the top rate of a p_min payment, (p_min − 330)/152 [#310 5.1]. F is sized so that the top rung, 177 vB without a refund, reaches that rate: **F = ⌈177 × (p_min − 330)/152⌉ − (p − 330)**, capped by the term.
- **If the member does not claim**, the host's own HTLC-timeout after D returns p + F to the host (5.1's output 0) [#354 CE-1].

**Rung split at p = 2,220, floor 50,000, F = 55,950** [R, `future.py`; sizes E]:

| Rate (sat/vB) | Rung fee | The member pays (today's plain rung) | The allowance pays | Back to the host | The member receives |
|---|---|---|---|---|---|
| 1 | 220 | 152 | 68 | 55,882 | 2,398 |
| 5 | 1,100 | 760 | 340 | 55,610 | 1,790 |
| 12.4 (p's own top) | 2,728 | 1,885 | 843 | 55,107 | 665 |
| 50 | 11,000 | 1,890 | 9,110 | 46,840 | 660 |
| 200 | 44,000 | 1,890 | 42,110 | 13,840 | 660 |
| 326.8 (the 50,000 floor's top rate) | 57,840 | 1,890 | 55,950 | 0 | 660 |

The member's column is today's to the satoshi at every rate; `future.py` asserts it.

**Compared** [R, `future.py`; sizes E]:

| | B1 (round 1, separate output) | **B2 (round 1, in the payment output)** |
|---|---|---|
| F at p = 2,220 / 5,000 / 10,000, floor 50,000 | 83,072 / 80,292 / 75,292 | **55,950 / 53,170 / 48,170** |
| Same, floor 78,000 | 130,967 / 128,187 / 123,187 | **88,555 / 85,775 / 80,775** |
| vbytes on the commitment | +43 vB | **None** (a value) |
| vbytes on each rung, paid from F | +108 (second input) + 43 (refund) | **+25 (2-of-2) + 43 (refund)** |
| F if the member does not claim | Back to the host by its leaf after D | **Back to the host** by its timeout |
| What the member can take of F | Nothing | **Nothing** |
| New script | The allowance output's two leaves | **The 2-of-2 success leaf; the refund leaf** |
| Host signatures | Per rung per covered payment per update | **The same:** 21 rungs at the 50,000 floor (22 at 78,000), up to about 1.4 kB a covered payment and update |

B2 needs about 0.67 times B1's capital (B1 is 1.48 to 1.56 times B2's) and fewer bytes; both bind the allowance to fees. Round 0's figures (F = p_min − p, 47,780 at p = 2,220; B1 at 1.42 times) were for forms in which the member could keep F; they no longer apply. The allowance is about 17% larger than round 0's (55,950 against 47,780) because the top rung grew by 25 vB.

**Why host signatures are unavoidable.** Without a covenant (none is active on Bitcoin), the only way to fix where a pre-signed spend's value goes is a signature over the whole transaction by a party who wants the split held: the host. A separate allowance output spendable "only together with the claim" is the same requirement (B1). A host-reclaim path "after the claim" cannot tell from script whether a claim happened. A host signature with `SIGHASH_SINGLE|SIGHASH_ANYONECANPAY` binds only the refund, and the member could add an output of its own for the rest. [R]

### 3.2 Buildable without consensus or policy changes

- **No consensus change.** B2 changes an output's value and a leaf's script; the refund is an ordinary taproot output. All use opcodes both sides already use.
- **No new policy dependence.** The claim stays a confirmed-parent, anchorless TRUC rung, now with two outputs, neither spendable before the rung confirms: no package relay, no P2A, no sibling eviction [#310 1.4, #354 D-claim1-3].
- **What changes is a channel rule, with signing work.** SAFE lane: keys, signing, transaction building, the member's checks, the journal and the towers (3.2a).

### 3.2a The signing changes, and their cost

| What | Change | Cost |
|---|---|---|
| The payment output on the host's commitment (`channel.md` 4.5) | p + 330 + F for a covered payment; F taken from the host's main output | A value; 0 vB |
| The offered-success leaf (`channel.md` 4.3) | 2-of-2 for covered payments (above); two leaf variants, chosen by the term and by p < the announced floor | +25 vB per rung [E]; a script variant to vector |
| The host's rung signatures (new, `channel.md` 9.1) | Sent with the host's request to co-sign each host commitment carrying a covered payment: one 64-byte signature per rung | Up to about 1.4 kB per covered payment and update; S = 1 slot keeps it to one payment |
| The member's check before co-signing and before release (beside CN-15a; L9) | Refuse a host commitment whose covered output is not p + 330 + F(p), or without valid host signatures on every rung of the ladder the member built itself (as CN-14 for HTLC signatures) | ~21 signature checks per update with a covered payment |
| **The host's HTLC-timeout transaction** (`channel.md` 5.1, CN-12, CN-13) | Its output 0 is the payment's amount; under B it is **p + F**, and the member, who pre-signs it under `SIGHASH_ALL`, checks that value before signing | A value check; its txid and CN-13's journaling unchanged in form |
| **The penalty ladders** (`channel.md` 10.3, 10.3a) | Target 1 (the payment output, p + 330 + F) and target 2 (the timeout's output 0, p + F) are built on the larger values; the half-value cut then keeps more rungs (a covered output above 44,400 sat keeps all four target-2 rungs) | No new rung count: 10.3a's fullest shape (four target-2 rungs) is already the bound, so the penalty file's 44-rung bound per revocation holds |
| **The tower's state blob** (`channel.md` 11.2) | The same ladders on larger values | `state_blob_size` (9,216 bytes) unchanged: it is sized for the fullest shape |
| **The claim blob** (#310 6.1, sealed to two towers) | Each rung carries the host's signature, the longer leaf and the refund output (about 470 bytes against about 326 [E]), and the ladder is longer (21 or 22 rungs against 13 to 17) | About 9.8 kB against about 4.2 kB at p = 2,220 [E]; #310's claim-blob bound must be re-derived |
| **`chan_rungs.c`** (#354) | `gz_ch_claim_ladder`: the output check `value == amount + GZ_CH_HTLC_ANCHOR` becomes amount + 330 + F; the 2-of-2 leaf; the second output; the split; two rung sizes. `gz_ch_claim_ladder_ok`: `n_out == 1`, one `vsize` for all rungs and "fee ≤ p − 330, the top exactly p − 330" all change; new checks: the member's output equals today's rung at that rate, the refund pays the host's refund script, the refund dropped only below 330 | One function rewritten, one checker extended; vectors |
| **The signer** (SG-2, #354; `signer_channel.h`) | The member's signer checks the new shape and signs only rungs whose member output is today's at that rate; a host signer rule (new): sign only rungs whose refund is F − a_j to its own refund script | Two signer rules; rule ids taken at the spec pass |
| **The journal** (`channel.md` 9.4) | The member journals the host's rung signatures with the commitment, before it co-signs; without them a covered claim cannot be made | One record type (number taken at the spec pass) |
| **Restore** (`channel.md` 12.3) | A covered payment's claim needs the host's signatures: a seed alone no longer suffices; the journal backup and the claim blob carry them | A restore that lost both loses that claim; today the member can re-sign alone |
| Terms (`spec/terms.md`) | A_max and S, co-signed at creation | Two fields |
| Vectors and regtests | A host commitment with F; each rung's split; the host's timeout returning p + F; the member refusing a state without F or without a host rung signature; a covered claim at its top rate; penalties on a covered output | One vector set, one regtest |

### 3.3 What it costs the host

- **Capital per channel:** F per pending covered incoming payment, locked from the host's balance on its own commitment **only while the payment is pending**: typically seconds, at most until the payment's release deadline h − A, at the member's choice (hundreds of blocks under (b′)). Proposed term: at most S covered payments pending at once (S = 1 matches C2's single release). So at most S × F(`htlc_min`): **55,950 sat** at the 50,000 floor, **88,555** at 78,000 [E]. The host's main output must still meet its floor (`channel.md` 7.1); a host without the balance fails the payment upstream, as today.
- **vbytes per commitment:** none.
- **Paid only when the host's commitment confirms** with a covered payment pending **and** the member claims it on chain. Then the allowance pays only the fee beyond today's plain rung (the 68 extra vB at the claim's rate, plus the rate above p's own top), and the rest returns in the same transaction [R, `future.py`]:
  - a claim at a calm 1 / 5 / 10 sat/vB costs the host **68 / 340 / 680 sat** of F, and the refund output's later spend;
  - a claim in a stretch costs what the stretch needs, up to all of F: that is the protection working.
  If the member never claims, p + F returns to the host after D.
- **Per 1,000 members a year** [R, `future.py`; A: 300 below-floor payments per member a year]:
  - honest crash-closes (#310 1.5's tree-drop rate as the proxy, 1 in 60,000 to 1,300,000 payments): 0.2 to 5 closes; about **80 to 1,700 sat** at 5 sat/vB, at most **13,000 to 280,000 sat** if every one falls in a stretch;
  - griefing members without a miner (3.4a): each pays 1,560 sat of its own and its channel to burn up to F; at 0.1% to 1% a year [A], at most **56,000 to 560,000 sat**;
  - **a member that mines or colludes with a pool: up to F + 330 (56,280 at the 50,000 floor) per seat and factory** (3.4a). This is not priced here: there is no data on how many such members a host would draw. The host must price it into the seat fee, lower A_max, or not offer the term (D-claimfuture-12).
  - a host that never closes with a covered payment pending pays nothing.

### 3.4 Can a malicious host neutralise it?

1. **Omit it in a later state.** The member co-signs every host commitment (`channel.md` 3.4). New rule: before co-signing a host commitment that carries an incoming payment below its p_min, the member checks that output holds p + 330 + F(p) and that it holds the host's valid signature on every rung of the ladder it built itself; otherwise it refuses the update, as CN-15a refuses a low rate [C]. Before release, L9 requires the payment to be irrevocably committed: in the host's latest commitment, with every earlier host commitment revoked [C: `channel.md` 7.3 L9]. So when the secret leaves, **every unrevoked host commitment carrying the payment carries F and a host-signed ladder**. Later states keep it while the payment is pending, by the same check. The state that removes F is the one that settles or fails the payment, which is the end of the risk.
2. **Publish an older state without it.** Every older host commitment is revoked, so the penalty takes everything [C: `channel.md` 10.3; #310 1.4 table].
3. **Spend it first.** The output's only spends are the claim (the secret, the member's signature and the host's, already given), the host's timeout (nSequence D, by consensus [#354 CE-1]) and the revocation path (needs a secret only the member holds for a current state) [C: `channel.md` 4.3]. Nobody but the member can move it during D.
4. **Pin it.** Nothing to pin with: the claim's parent is confirmed, its rungs carry no anchor, and the refund output cannot be spent before the rung confirms [#310 1.4]. B adds no handle.
5. **Shrink it.** F is a value fixed in the co-signed state and in the signed rungs, not a rate. `update_fee` moves only the host's main output [C: `channel.md` 4.5, CN-15].
6. **Withhold or spoil its rung signatures.** The member checks every one before co-signing and again before release; a commitment without them is never co-signed, so it never exists.
7. **Stop routing small payments to the member.** That is a denial of service, not theft. The member's wallet sees it (failed payments), and the host breaks the term it advertised.
8. **Close into a stretch above the p_min-equivalent top rate.** That is the floor's own accepted residual [floor 2.2, 5.2]. B makes every covered payment exactly as exposed as a p_min payment, no more and no less (3.5).

### 3.4a Forcing the close: who profits?

The member can force the host on chain alone: it receives a small payment (its own, routed through the host, costs only routing fees), does not send the fulfil, and the host must go on chain before its upstream expiry [#310 1.4]. The host can force a close too. Against settling off chain (the member then has p) [R, `future.py`, p = 2,220, floor 50,000]:

| Who forces, and how | The member | The host | Net, the forcing side |
|---|---|---|---|
| **The member alone, claiming at the lowest rung that confirms** | p + 330 − m_j: at best p + 313 (rung 0, 17 sat) | Its close; F returns but for 68 × r | **+313 at most, exactly today's** (the host-funded 330 less rung 0). B adds 0 |
| **The member alone, burning the top rung** | 660 | Loses F (to miners) and its close | **−1,560**: the member pays p − 330 of its own to burn the host's F. Griefing, not profit |
| **The member with a miner of hash share α, top rung broadcast** | 660 + α × 57,840 | Loses F | Positive above **α ≈ 2.7%** (channel and seat fee not counted) |
| **The member with a colluding pool that mines the top rung privately** | 660 + all of 57,840 | Loses F | **Up to F + 330 = 56,280** per seat and factory. The top rung is valid from D/2 to D (72 blocks): a 2% pool finds a block in that window with 77% probability, a 5% pool 97.5% |
| **The host, closing owing a released covered payment** | Claims; receives today's amount | Gets back F − a_j by the refund, or p + F by its timeout if the claim fails (the floor's miss) | **Never more than without B**: F only ever returns to it or pays the claim's fee; the host cannot choose the rung (each needs the secret and the member's signature) |
| **The host with a miner** | — | — | No lever: the host broadcasts no rung |

**So neither side profits from forcing the close, unless the member mines or colludes with a miner.** That last row is a property of any fee a party other than the payer funds: whoever chooses a pre-signed transaction's fee, and mines it, gets the fee back. Proposal A has the same residual (2.4). **No design without a consensus change removes it**: a pre-signed rung cannot make its fee depend on the market at confirmation, and any ladder that reaches the p_min-equivalent rate by D/2 lets the member choose that rung in calm. What can be done is bound it: per seat and factory (the close ends the channel), by A_max, by S = 1, and by the seat fee (D-claimfuture-12).

### 3.5 How it removes the refused band

> **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. Under the package nothing is refused for its size, so the band and the "10,000-sat cap" this section compares B with are the merged rules' (`NO-REFUSALS.md` 2.4, 2.5).

Today, a single payment between `UNPROTECTED_MAX` + 1 and p_min is always refused, and a smaller one is refused once the budget is full [floor 2.4; #347 3.3]. Under B, a payment p ≥ `htlc_min` whose host commitment carries F with a top rate at p_min's is **protected** under L12: it is not counted in L6 and gets the ladder and the two tower acknowledgements. With a free allowance slot, **no payment from 2,220 sat up is refused for its size**, for a newcomer with nothing as much as for anyone.

**The trade, said plainly (rev356a L1).** A covered payment leaves L6. In the floor's own miss (1.6% to 4.0% of windows, 1.2), a covered released payment is lost whole, as a p_min payment is today. So under B the take per incident is still at most one released payment, but that payment can be any covered size up to p_min − 1 (about 50,000 sat), not only one counted under the 10,000-sat cap. The probability does not rise; the size that can be lost in a miss does, for payments that today are refused or counted.

What remains:
- payments below `htlc_min`: trimmed and counted, as Lightning's (or untrimmed with an allowance, D-claimfuture-9);
- payments arriving while all S slots are in use: counted or refused as today;
- a p_min that rose above what F_max covers (fee history, floor 2.3): counted as today. The wallet re-checks at release.

### 3.6 How it shows at join

- **Terms:** two new fields, the allowance cap A_max per payment and the slot count S. They are co-signed at creation like D and T [floor 3.1], so the host cannot change them during the factory. The spec pass takes the record numbers.
- **The join screen**, replacing the refused-band line of floor 4 when the term is on:

  > This host pays the fee to protect small payments. Every payment from 2,220 sats is protected as fully as a payment of X sats (up to S at a time).

  When A_max is below F(`htlc_min`), the screen names the size below which payments are again only partly protected.
- **The host needs the floor, on the member's word.** It must know p_min to size F. It uses the member's announced **coinless** floor (D-claimfloor-7), which only the member computes and the host cannot check [floor 2.3]. A member that announces a higher floor gets a larger F, up to A_max. Under round 1 that gains the member nothing (F only pays fees or returns), but it raises the host's capital lock and its exposure to a miner-colluding member, to at most A_max. The host's own bound is therefore A_max, and it should price A_max, not the announced floor (D-claimfuture-6). The member's own check governs coverage: a higher private floor than F covers means the payment is counted, as today.

### 3.7 With the owner's fee terms (the host's prepaid rate R)

- **R is a rate on pre-signed transactions.** Row 193: the host prepays R; above R, whoever wants the coins out pays. The claim pays its fee from the payment's value [C: `channel.md` 6.1]. **Raising R does nothing for a claim**, so B is independent of the fee study's R = 2 default (D-feestudy-3) and of `commit_feerate` (CN-15, CN-15a).
- **B departs from row 193 for one transaction, by the host's own offer.** Above p's own top rate, the host pays part of the claim's fee: the member wants these coins out, but the host funds it. That departure is why B is a term the host chooses and the member sees, never a default (D-claimfuture-7). `channel.md` 6.1's table row "the member's claim on the host's commitment: from the payment's value" would become "from the payment's value and, under the term, the host's allowance, which only pays fees".
- **D-clientfees-4, quoted in full** (register row 852): "keep 330: the anchor pays the member's key, so a larger one is a gift from the host at every unilateral close and an incentive to close, while its pre-signed child stays fixed bytes — revisit if the host is willing to fund a fee allowance as a term, **with the value counted against the member's balance**". Round 0 quoted the trigger without its condition. Round 1's B2 meets the objection in substance: the allowance never reaches the member's key, the member's take is today's to the satoshi, so it is no gift and no incentive to close (3.4a), except to a member that mines. It **does not meet the condition's letter**: F is the host's money, not counted against the member's balance, since a newcomer has none (counting it against a balance is balance backing, D-wayout-1). Recorded as **[DEVIATION] D-claimfuture-11**, for the owner.
- **D-clientfees-5's concern does not apply.** That was revoked-state value moved out of the penalty's reach on the member's commitment. On a revoked host commitment the penalty takes everything, F included.

### 3.8 Who keeps an unused allowance

**The host, always** (D-claimfuture-8, round 1). Round 0's options and what became of them:
- **(i) the member keeps it:** rejected. It pays a member about 47,000 sat per seat for forcing the host's close (both reviews' H1).
- **(ii) the member's own signing policy pays it back:** rejected. It binds only honest wallets.
- **(iii) host-signed rungs that return it:** adopted as B2's shape (3.1). It is a script change (the 2-of-2 leaf, the refund leaf) and needs the host's signatures per rung per covered payment (3.2a).
- **A member stake of at least F:** not needed for the member alone (it gains nothing), and it cannot answer the miner case either: a burn at the top rung is indistinguishable from an honest claim in a real stretch, so no rule could forfeit the stake fairly. A newcomer has none anyway.

### 3.9 Verdict on B

**Buildable today, with no consensus or policy change:**
- the allowance is in a co-signed state, with a host-signed ladder;
- the member checks both before releasing the secret;
- nobody else can spend it during D, and the host cannot withdraw it;
- the member cannot keep any of it: its take is today's at every rate.

It covers a newcomer with nothing. It removes the refused band. Its cost:
- capital of up to about 56,000 sat (89,000 at the 78,000 floor) per pending covered payment, typically for seconds;
- no vbytes on commitments; 68 vB more per claim rung, paid from F;
- the host's rung signatures at every update with a covered payment, a longer claim blob, and a restore that needs them (3.2a);
- money lost only when the host's commitment confirms with a covered payment pending: a few hundred sat in calm, up to F in a stretch, **and up to F + 330 per seat and factory to a member that mines or colludes with a pool**.

**B is weaker than round 0 said.** Round 0 called it the strongest answer with a rare, bounded cost; with the member's profit removed, a miner-colluding member can still turn F into fees it collects, and nothing short of a consensus change stops that. What is left: the floor's own economic residual for members (capped and disclosed), and for the host a priced exposure of at most A_max per seat and factory. **It is the strongest answer against a host, and an optional term only a host that prices that exposure should offer.** Before any build: a SAFE spec pass and the owner's decisions on D-claimfuture-5, -11 and -12.

---

## 4. Compared

> **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. The "Today" row describes the merged rules (#310 and the floor), not the package.

| | Newcomer with nothing | Member with a balance | Cost, and to whom | What is left, and who can cause it | Lowers p_min / removes the refused band? | Build order |
|---|---|---|---|---|---|---|
| **Today (#310 + floor)** | Below p_min: counted up to the cap, a single mid-size payment refused | Same | None | Per incident at most the cap, or one payment at or above p_min in the floor's miss (1.6% to 4.0% of windows); a host closing into a stretch causes it | — | Part 1 in #354; the rest of #310's pieces |
| **Strict mode** (D-wayout-9) | Refuses everything below p_min: no loss, more refusals | Same | Refused payments | The floor's miss for payments at or above p_min; a host, as today | No (more refusals) | Any time after CE-2; a setting |
| **Balance backing** (D-wayout-1) | **No**: no balance yet [#347 4.3 item 6] | Yes, up to X = min(balance, k·p, X_abs); p_min falls to 35,000 / 23,000 / 19,000 at k = 1 / 2 / 4 (≤ 30 days) [floor 5.2] | The member's own balance, up to X burned; +58 vB per backed rung | The floor's miss, at the lower p_min; a host | Lowers p_min (D-wayout-5) | After #215 and G43 (balances allowed) |
| **Wallet coin** (D-wayout-2) | Only with an on-chain coin | Yes | One confirmed coin per concurrent release, locked; +58 vB | As backing | Lowers p_min while locked | With backing |
| **A: withheld-release fund** | Deterrent only; receives 660 sat if it fires | Same | Provider: 14,000 to 102,000 sat per incident; about 30 to 1,000 sat per member a year [A]; drained by colluders with 4% to 13% of the hash rate | As today for the member; the fund's help depends on the provider being there and solvent; it cannot tell fraud from a member's own withholding | **No** (not checkable at release) | After D-wayout-3's regtest and #348's tower; after P-10 |
| **B2 (round 1): host allowance, returned unless spent as fee** | **Yes**, from 2,220 sat | Yes (and backing is then unneeded for these) | Host: about 48,000 to 56,000 sat capital per pending covered payment (81,000 to 89,000 at 78,000), typically for seconds; 0 vB on commitments, +68 vB per rung from F; rung signatures per update | For the member: the floor's miss, now for covered payments of any size below p_min; a host closing into a stretch causes it. For the host: up to F + 330 per seat and factory, caused by a member that mines or colludes with a pool | **Yes**: covered payments are protected; the band is gone while slots are free | Spec pass after #354 and CE-2; build before P-9 if the signet run should carry it, else a later term for new factories |

**Recommended order** (D-claimfuture-10):
1. Finish #310's pieces (CE-2, T-1 to T-3);
2. Strict mode;
3. B2 as an optional host term: spec pass, then build, if the owner accepts D-claimfuture-12's exposure;
4. balance backing and the wallet coin, once balances are allowed;
5. A, as a provider product after the fee-paying tower.

B does not need A, and A adds little once B is offered. A matters only for hosts that do not offer B.

---

## 5. What would change where, if adopted (nothing changes here)

| Where | B2 (round 1) | A |
|---|---|---|
| `spec/channel.md` 4.3 | The 2-of-2 offered-success leaf for covered payments; the host's refund script | — |
| `spec/channel.md` 4.5 | The payment output's value on the host's commitment: amount + 330 + F under the term | — |
| `spec/channel.md` 5.1, 5.2 (CN-12, CN-13, CN-14) | The host's HTLC-timeout output 0 = amount + F; the member's value check before signing it | — |
| `spec/channel.md` 6.1 | The claim's row: "and the host's allowance, which only pays fees"; row 193's departure recorded | — |
| `spec/channel.md` 7.3 | L12: protected if F reaches p_min's top rate; the member's checks (F and the host's rung signatures) before co-signing; S slots | — |
| `spec/channel.md` 9.1, 9.4 | The host's rung signatures in its co-sign request; journaled before the member co-signs | — |
| `spec/channel.md` 10.3, 10.3a, 11.2 | Penalties on the larger covered values (no new rung bound; `state_blob_size` unchanged) | — |
| `spec/channel.md` 12.3 | A covered claim needs the journaled host signatures; a seed alone does not suffice | — |
| `spec/terms.md` | A_max and S, co-signed; record numbers taken at the spec pass | — |
| `CLAIM-SAFETY.md` 5.1, 6.1 | The covered ladder's split and sizes; the claim blob's bound re-derived (about 9.8 kB at p = 2,220 [E]) | — |
| `core/channel/chan_rungs.c` (#354) | `gz_ch_claim_ladder` and `gz_ch_claim_ladder_ok` (3.2a) | — |
| Signer (SG-2, #354) | The member's rule for the new shape; a host rule for signing rungs; rule ids at the spec pass | — |
| The journal | One record for the host's rung signatures; number at the spec pass | — |
| `CLAIM-FLOOR.md` 4 | The join screen's line when the term is on | — |
| `spec/watchtower.md` 8, 11 | The claim blob's larger rungs | The fund's trigger (2.1a: unrevoked, released, by query to a counting tower) and caps, as #348's pooled cover narrowed to claims; no per-host publication |
| `CLAIM-WAYOUT.md` 4.2 (d) | "The host's funds" answered: pre-committed in each state, spendable only as fee | — |
| Vectors, regtests | A host commitment with F; each rung's split; the host's timeout returning p + F; the member refusing a state without F or a host rung signature; penalties on a covered output; a restore with and without the journaled signatures | D-wayout-3's regtest first; a revoked commitment that must not trigger |

---

## 6. Honest limits

- **No fee data is measured here.** The incident rates of 2.3 are assumptions, and the per-incident costs are arithmetic from carried sizes.
- **B2's sizes are estimates [E]:** the 2-of-2 leaf's 25 vB, the refund's 43 vB, B1's 108-vB second input and the claim blob's bytes. A spec pass sizes them from built transactions.
- **1.3 (b) is reasoned, not measured.** How often a stretch's onset can be predicted within 13 to 21 blocks, and at what calm rate a host's commitment confirms before it, would need block-by-block data (floor 5.3 already owes such a series).
- **B2's F follows p_min,** so it inherits the floor's thin evidence (floor 6). Where the floor is 78,000, F is up to about 88,600 per pending payment.
- **The miner-colluding member under B** (3.4a) is bounded per seat and factory and by A_max, but not priced from data.
- **A's trigger** rests on the member's own report and a revocation query (2.1a); there is no proof of fraud to build on.
- **A2** (2.6) and **B1's** second-input rule have no pinning or signer review here; B2's two-output rung has the reasoning of 3.4 item 4 only.

---

## 7. Decisions (none adopted)

- **D-claimfuture-1** `[UNCLEAR] The host's cost when it closes just to steal — position: #310 4.3 says the host must confirm its commitment in the stretch (about 380 vB at that rate, 2.1 to 2.4 times the payment); a host that predicts a stretch's onset within about 13 to 21 blocks can confirm at the calm rate before it (1,900 sat at 5 sat/vB) — options: keep #310's wording; state the cost as "380 vB at the rate the commitment confirms at, usually the stretch's" — choice: the latter; the owner's framing (cap per incident, or the floor's miss) stands, since the cap, not the host's cost, is the bound, and a host closing anyway pays nothing extra — revisit with block-by-block data on stretch onsets.`
- **D-claimfuture-2** `[OPTIONS] Proposal A, a withheld-release fund — options: (a) not at all; (b) as a provider's paid deterrent through D-wayout-3's top-rung twin, triggered only by a confirmed, unrevoked host commitment carrying a released payment (no proof of fraud exists: a member can release the seal and withhold the fulfil), with caps per incident, member, output and per host's spending, and no sanction or publication against hosts; (c) as a default service — choice: (b), PROPOSED, after D-wayout-3's regtest and #348's tower; never counted toward p_min — revisit if hosts are seen withholding on signet, or if B is not taken.`
- **D-claimfuture-3** `[OPTIONS] The fund's per-incident cap — options: the member's tier; enough to match the p_min top rate (about 94,000 to 102,000 sat at the 50,000 floor, 153,000 to 161,000 at 78,000) — choice: tiers up to the floor-matching cap, reserved before acting and funded to the claim's deadline (a helper that stops leaves the claim at the twin's lower rate) — revisit with a provider's numbers.`
- **D-claimfuture-4** `[OPTIONS] A make-whole variant (A2): a hooked twin of a low rung — options: top-rung twin only (the member receives 660); a low-rung twin (the member keeps about p, the fund pays about p − 330 more) — choice: top-rung only; a stopped helper on a low twin lets an occupant hold the whole ladder below the market until D, worse than no fund; A2 needs its own pinning analysis — revisit if that analysis is done.`
- **D-claimfuture-5** `[OPTIONS] Proposal B, host-funded enforcement as a factory term — designer: host-paid unilateral closes (1242/1, 1143/26), costs passed to clients (1143/1); nothing on small in-flight payments — options: (a) not at all; (b) B1 round 1, a separate allowance output spent only through host-signed rungs; (c) B2 round 1, the allowance inside the payment output, a 2-of-2 success leaf, host-signed rungs that pay the member today's amount and return the rest to the host; (d) B2 as a default for every host; round 0's member-keyed B1 and B2 with option (i) are rejected (the member profits from forcing the close) — choice: (c), PROPOSED, an optional term a host offers and the member sees at join: about 0.67 times B1's capital, no commitment bytes; (d) would put on every host a cost and D-claimfuture-12's exposure the owner has not chosen — revisit with the owner, after D-claimfuture-12.`
- **D-claimfuture-6** `[OPTIONS] The allowance's size and slots — options: F = ⌈177 × (p_min − 330)/152⌉ − (p − 330) up to A_max, from the member's announced coinless floor (only the member computes it); a fixed F = A_max − (p − 330) from the term; S = 1, 2 or 4 slots — choice: the floor-based F capped by A_max (an inflated announcement gains the member nothing under round 1, and the host's exposure is bounded by A_max, which it prices), S = 1 by default (C2 releases one at a time), the member's own check governing coverage — revisit with signet refusal data.`
- **D-claimfuture-7** `[OPTIONS] B and row 193 ("above R, whoever wants the coins out pays") — position: B has the host pay part of the member's claim fee — options: forbid it; allow it as a host's voluntary term, shown at join — choice: allow it as a term only; R and CN-15a unchanged — revisit with the owner (it touches a recorded owner rule).`
- **D-claimfuture-8** `[OPTIONS] Who keeps an unused allowance (B2) — options: (i) the member (round 0's choice); (ii) the member's policy returns it; (iii) a 2-of-2 success leaf with host-signed rungs that pay the member today's amount and return the rest; a member stake of F — choice: (iii): (i) pays a member about 47,000 sat per seat for forcing the close (rev356a H1, rev356b H1), (ii) binds only honest wallets, a stake cannot be forfeited fairly (a top-rung burn looks like a real stretch) and a newcomer has none — revisit at the spec pass, with the exact sizes.`
- **D-claimfuture-9** `[OPTIONS] Trimmed payments under B2 — options: keep trimming below htlc_min (counted in L6); build an output when p + F ≥ htlc_min — choice: keep trimming for now; untrimming needs penalty-ladder and vector work — revisit at the spec pass.`
- **D-claimfuture-10** `[OPTIONS] Build order of the floor's answers — options: as section 4; A before B; backing before B — choice: #310's pieces, strict mode, B2 (if taken, with D-claimfuture-12 accepted), backing and the wallet coin once balances are allowed, A last — revisit when the owner decides D-claimfuture-2, -5 and -12.`
- **D-claimfuture-11** `[DEVIATION] B2 and D-clientfees-4's condition (register row 852: "revisit if the host is willing to fund a fee allowance as a term, with the value counted against the member's balance") — position: B2 is the host's money, not counted against the member's balance; it meets the row's objection (no gift, no incentive to close: the member's take is today's at every rate) but not its condition's letter — options: count F against the member's balance (that is balance backing, D-wayout-1, and covers no newcomer); keep F the host's, spendable only as fee — choice: keep F the host's; the condition's purpose was to stop a gift, which round 1's shape stops by construction — revisit with the owner, who set row 852's revisit condition.`
- **D-claimfuture-12** `[OPTIONS] B's residual for the host: a member that mines or colludes with a pool can claim at the top rung and collect the burned allowance, up to F + 330 per seat and factory (56,280 at the 50,000 floor; public broadcast pays from about 2.7% of the hash rate, private mining by a 2% to 5% pool succeeds in 77% to 97.5% of cases) — position: no design without a consensus change removes it (a pre-signed fee cannot depend on the market); it bounds per seat and factory, by A_max and S = 1 — options: offer B with a seat fee that covers it; offer B with a lower A_max (partial protection, the join screen names the size); offer B only for members with a history (excludes newcomers, B's purpose); do not offer B — choice: tentatively the first two, the host's choice per factory, disclosed in its terms; mark B weaker than round 0 — revisit with signet data on seat take-up, or if a covenant soft fork makes a fee-bounded claim possible.`

---

## 8. Reproducing

`python3 -I tools/claimsafe/future.py` prints every number in sections 1 to 3 from the sizes in its header, including the B2 rung split (asserting that the member's amount equals today's at every rate), the collusion ratios and break-evens with and without the path, and the forcing-the-close payoffs. It reads and fetches nothing.
