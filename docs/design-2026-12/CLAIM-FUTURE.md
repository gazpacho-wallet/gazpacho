# Claim safety: future answers to the small-payment floor (proposals for the owner)

Design note, 2026-12-21, job `claimplans`. **SAFE lane, documents only.** It changes no spec, code or test; it adds one arithmetic script (`tools/claimsafe/future.py`) and two rows in `docs/ROADMAP-1.0.md`. **Both proposals here are PROPOSED. Neither is adopted.** Every choice is a D-claimfuture row (section 7), for the owner.

**Owner framing (2026-12-21).** A host can take at most the unprotected cap (1% of the channel, at most 10,000 sat) per incident, and only if it withholds a released payment and closes into a long high-fee stretch. Gazpacho is trustless; what remains below the floor is an **economic floor**, set by the market and the host's own costs. This note checks that framing with numbers (section 1), then works out two possible future answers that would narrow the floor further:
- **Proposal A, a fraud-only enforcement fund:** a fee-paying tower pool that pays a claim's fee only when a released payment is being withheld (section 2);
- **Proposal B, host-funded enforcement as a factory term:** a host that offers better terms pre-funds each small payment's claim fee inside its own commitments, where it cannot take it back (section 3).

**Built on:**
- `CLAIM-SAFETY.md` (#310, merged): the host goes first, the claim ladder, p_min, C2 (one released payment at a time), L6 and `UNPROTECTED_MAX`.
- `CLAIM-WAYOUT.md` (#347, branch `claim-wayout` at `262f0219`): balance backing (D-wayout-1), the wallet coin (D-wayout-2), the hooked top-rung twin (D-wayout-3), strict mode (D-wayout-9), and the rejection of host funds in its 4.2 (d).
- `TOWER-FEE.md` (#348, branch `tower-fee` at `8cd70d5c`): the helper's arithmetic (1.3), pool caps and payment models (5), the claim-floor gap D-towerfee-26.
- `CLAIM-FLOOR.md` (branch `claim-floor` at `5cb316cd`): p_min by D, lifetime and backing; the join screen; announcing the coinless floor (D-claimfloor-7).
- Claim safety part 1 (#354, branch `claim-build-1`): the host's timeout at nSequence D, the TRUC ladder with top fee p − 330.
- `PAYOUT-FEE-SETTING.md` (#344, branch `fee-study`): the host's prepaid rate R (D-feestudy-3).
- `spec/channel.md` 1.2 (`UNPROTECTED_MAX`), 4.3 (`to_remote` on the host's commitment), 4.4 (anchors), 4.5 (values), 6.1 (who pays), 7.3 (L6, L9).
- `docs/notes/client-fee-versions.md` (#293): D-clientfees-1 options E and F, D-clientfees-4 and -5, which are the register's rows 849 and 853.

**Scope.** As #310: the first milestone's advanceless design-2 trees, D = 144 unless stated.

**Marks.** **[C]** spec on `main` at `360ee16c`. **[#310]**, **[#347]**, **[#348]**, **[#344]**, **[floor]** (CLAIM-FLOOR), **[#354]**: carried over from those documents, not measured again. **[R]** reasoned or computed here with `tools/claimsafe/future.py`. **[A]** an assumption, stated as such. Nothing here is newly measured on fee history.

---

## 0. The answer, in plain words

**The owner's framing holds, with one correction.**
- **The cap holds.** On every host commitment, L6 holds the total unprotected value at or below `UNPROTECTED_MAX` = min(1% of the channel, 10,000 sat). C2 allows one released, unsettled payment per channel. So one incident, which means one host commitment confirmed, can take at most the cap from one member. A host that closes many channels in one stretch can take up to the cap from each of them.
- **Closing just to steal loses money**, if the host's commitment confirms inside the stretch. Its commitment with its anchor child (about 380 vB) then costs 2.1 to 2.4 times the payment, before its tree path.
- **The correction.** A host that confirms its commitment just *before* a stretch it expects pays the calm rate, not the stretch rate. At 5 sat/vB that is 1,900 sat against a 10,000-sat take. A host that is closing anyway (shutting down, a deadline close, a forced exit) pays nothing extra to steal. So the real bound is **the cap, taken where fees allow it**. The host's cost does not bound it in every case (1.3).
- **Who can see it.** The member's wallet sees it, because the revocation is withheld within seconds. The member's towers see it, because the ladder they hold is keyed to the host's commitment txid. Third parties cannot: on chain it looks like any expired payment.

**Proposal A (fraud-only fund): technically possible, cheap in expectation, but a weak answer.** It is a deterrent only: in the top-rung form the member still receives 330 sat. The fund spends 14,000 to 62,000 sat per incident at 50 to 200 sat/vB, and up to about 102,000 to match the 50,000 floor. That is about 30 to 1,000 sat per member a year at the assumed 0.1% to 1% incident rates. Colluders who confirm before a stretch can make it spend about 30 times what they pay; with a miner of about 6% of the hash rate they come out ahead. The wallet cannot check the fund before a release, so it lowers no floor and does not remove the refused band. **Verdict: viable as a provider's paid deterrent, behind D-wayout-3 and the fee-paying tower. It is not the answer to the floor.**

**Proposal B (host-funded allowance): buildable now with no consensus or policy change, and it removes the refused band for anyone, a newcomer included.** The recommended form (B2) puts the allowance **inside the payment output** on the host's commitment: the output holds p + 330 + F, with F = p_min − p. The claim's top rate is then that of a p_min payment, so the payment has the floor's own protection. The member's wallet checks this before it releases the secret. B2 adds no vbytes to commitments or claims. It locks the host's capital only while a small payment is pending: up to 47,780 sat per pending payment at the 50,000 floor, 75,780 at 78,000. The host loses F only if it closes while such a payment is pending and the member claims. Otherwise its own timeout returns F. The host cannot take the allowance back: the member signs no state without it, and nobody else can spend the output during D. The briefed form (B1, a separate member-keyed output spent as a second input) also works, but it costs about 1.4 times the capital and 101 vB more, and the member can take it without claiming. **Verdict: the strongest future answer; a SAFE-lane spec pass and the owner's terms decision first.**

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

- **C2:** one released, unsettled payment per channel; a second waits seconds, until the first settles [#310 4.5, C2].
- **Only a released payment can be taken.** For an unreleased one the member never gave the secret, so the host's timeout only fails the payment back to the payer: no member money moves.
- **A released payment below p_min fits the budget.** It is at most the cap, since a single payment between the cap and p_min is refused [floor 2.4; #347 3.3]. A payment at or above p_min is protected: its claim's top rate is above the market of all but the floor's accepted residual windows [#310 4.2].
- **The trimmed payments** pending on that commitment are inside the same budget.

So **per incident, the take is at most the cap**, whatever the member's other pending payments [R from C]. An incident is one host commitment confirmed, which also ends that channel, so it is once per channel. A host closing N channels in one stretch can take up to N × cap, still at most the cap from each.

### 1.3 The host's own cost

**Sizes** [R from `channel.md` 4.2 to 4.5 and #348 1.1]. The host's commitment with one payment output is about 210 vB: the member's commitment's 197 + 43 vB, less 30 for the P2A output against a keyed one. Its child through the P2A is 153 vB, so about 363 vB in all, 406 with two payment outputs. #310 4.3 rounds this to **about 380 vB**, used here. The host also needs its tree path. T1-4 is about **1,063 vB** at the market rate, its 4 steps each with a child (`exit.md` 5.10: C_leave 10,626 sat at 10 sat/vB). The path costs nothing where its steps are already on chain.

**A payment p can be waited out** only in a stretch above its top rate (p − 330)/152 for D/2 blocks [#310 1.4, 4.2]: 12.4 sat/vB at 2,220 sat, 30.7 at 5,000 and 63.6 at 10,000.

**(a) The host closes just to steal, and its commitment confirms inside the stretch** [R]. Its commitment alone costs 380 × (p − 330)/152 = 2.5 × (p − 330). That is 4,725 sat at 2,220 (2.1 × p), 11,675 at 5,000 (2.3 × p) and 24,175 at 10,000 (2.4 × p), plus the path (13,218 / 32,659 / 67,626 at those rates). The gain is at most p − 2.5 × (p − 330), which is negative for every p above 550 sat. **A loss.**

**(b) The host confirms just before a stretch it expects** [R]. The claim's ladder starts at 0.11 sat/vB and climbs × 1.5 every 2 blocks, so the host needs the market above each rung as it matures [#310 5.1, #354], not at the moment its commitment confirms. A host that predicts a stretch's onset can confirm at the calm rate r_c:

| r_c (sat/vB) | Commitment | With T1-4's path | Net on a 10,000-sat take (with path) |
|---|---|---|---|
| 1 | 380 | 1,443 | 9,620 (8,557) |
| 5 | 1,900 | 7,215 | 8,100 (2,785) |
| 10 | 3,800 | 14,430 | 6,200 (−4,430) |
| 26.3 | 10,000 | 37,950 | 0 (negative) |

The bet can fail: if the stretch does not come, the ladder confirms, and the host has paid its close and lost the customer for nothing. **#310 4.3's "to open the window at that stretch, the host must confirm its own commitment there" is the usual case, not a bound** (D-claimfuture-1).

**(c) The host is closing anyway** (it is shutting down, its deadline forces a close, it is forcing members out before E). Its commitment and path are paid in any case; stealing costs only the choice of moment, which in a stretch it may already have, and a customer it is losing anyway [#310 4.3: "members the host would force out at E anyway carry no such stake"]. **The marginal cost is about zero.** This is the case that makes the cap the real bound.

### 1.4 Who can detect it

| Who | What it sees | When |
|---|---|---|
| The member's wallet | The revocation withheld after its fulfil (#347 6.1), then the host's commitment on chain carrying the released payment | Seconds; then at confirmation |
| Its towers | Each holds the payment's ladder, sealed to the host's commitment txid; a confirmed host commitment that decrypts a ladder **is** a withheld release (or an honest crash between fulfil and revocation, about 1 in 60,000 to 1,300,000 payments, #310 1.5). It then sees the rungs fail to confirm and the host's timeout spend the output after D | At confirmation, and at D |
| Third parties | Nothing distinguishing. Payment outputs are P2TR; the hash sits in an unrevealed leaf; the host's HTLC-timeout after D looks like any expired payment. The member can show the success leaf and the secret, which proves the output was for that hash. It cannot prove the host had the secret first | Never, from the chain alone |

So a fund or a reputation service can act only on what the member's own towers report (2.2).

---

## 2. Proposal A: a fraud-only enforcement fund (PROPOSED)

A narrowed form of #348's pooled cover (5.2, 5.3) and D-clientfees-1's spirit of outside funding: a tower pool, run by a wallet provider, that pays **only** for one event.

### 2.1 Shape

- **Mechanism:** the hooked TRUC twin of the top rung (#347 4.5, D-wayout-3), held only by the fund's helper towers. Twin: 165 vB, a 240-sat P2A, fee p − 570. The helper's 153-vB child spends the P2A and one confirmed coin of the fund [#348 1.1, 1.3].
- **Trigger, the only one:** a host commitment confirms, the helper holds a ladder sealed to its txid (so a payment was released on it), and the claim's plain top rung cannot reach the market. Nothing else: no payouts, no tree steps, no penalties (those are #348's other services).
- **Action:** at the market rate r, the twin plus child as a 1p1c package that replaces the plain top rung (package RBF), re-bid with a fresh child every block (#260's engine) until the claim confirms or the cap is spent [#348 2.4].
- **Prerequisites:** D-wayout-3 adopted: its pinning analysis reviewed, its regtest (an occupant, a cycled child, a re-pushed plain rung) and the v2/v3 replacement question [U] answered. Every rung TRUC (D-wayout-14, built in #354). #348's fee-paying tower built.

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

Honest crash-closes add little. At 300 small payments per member a year and #310 1.5's 1 drop in 60,000 to 1,300,000 payments, that is 0.2 to 5 drops a year per 1,000 members, and the fund pays only for those that fall in a stretch [A]. **A deterrent that works should drive f toward zero for rational hosts**, so what the fund mostly pays for is griefing (2.4).

### 2.4 Abuse risks

1. **Collusion with the host, to drain the pool.** A host and a member, or one person in both seats, fabricate a "payment", release it, and close into a stretch. The fund then pays 318 × r − (p − 330) to miners. The coalition gets nothing back unless it mines. It pays its commitment (380 × r_c) and the claim's own fee (p − 330). Confirming before the stretch (1.3 (b)), it makes the pool burn **about 30 times what it spends**: 61,742 sat against 1,900 + 1,890 at r_s = 200 and r_c = 5 [R].
2. **With a miner.** A miner with hash share α gets α of every fee back. Per incident at p = 2,220, r_s = 200: the coalition breaks even at **α ≈ 4.1%** (r_c = 2) to **5.8%** (r_c = 5), path not counted. A 10% miner nets about 2,763 sat per incident [R]. If the host confirms inside the stretch (r_c = r_s = 200), even α = 30% loses about 36,000. So the pool's real exposure is to **mining pools of a few percent colluding with hosts who time the onset of stretches**.
3. **Sybils.** Each incident needs a real factory seat (the host's liquidity and the seat fee), a real confirmed host commitment spending a distinct channel output, and a real stretch. Sybils do not make stretches; they only multiply incidents within one.
4. **A host-run fund.** The host's operator funding the pool that is meant to punish it. As #348 5.4 (D-towerfee-19): its tower does not count, and a second independent one is required.
5. **Incentive not to pay.** Under a subscription every sat not spent is the provider's [#348 5.3]. Receipts, published counts and the member's TF-5 scoring answer it.

### 2.5 Bounds

| Bound | Proposed | Checked by |
|---|---|---|
| Per incident | A cap, reserved before acting and enough to keep bidding to the claim's deadline (#348 2.4): at most the "match the floor" column (about 102,000 at the 50,000 floor), less on cheaper tiers | The order's readable header (#348 7.2) |
| Per member | One incident per channel (it ends the channel); a period cap, e.g. one a year | The pool, per subscriber |
| Per factory output | One incident per channel output, checked on chain: the confirmed host commitment spends that output | The chain |
| Per host | Incidents per factory and per host terms key in a period. Above it the provider stops serving that host's factories and publishes the count | The pool; the factory's terms are public to its members |
| Per stretch | The pool's period cap and float floor; below the floor new incidents get nothing extra and the pool alerts (TF-9) | The pool |
| Hash-share collusion | Not boundable by the pool beyond the caps above | — |

### 2.6 What it does not do

- **It does not make the member whole.** At the top rung the member receives 330 sat with or without the fund [#348 1.3]. The fund denies the host the payment, and nothing more.
- **It does not lower p_min, and it does not remove the refused band.** The member's wallet cannot check the pool's solvency or its willingness before a release. The floor counts only backing that is locked and present on the commitment [floor 2.2 item 5; #347 4.2 "lowers it only if contracted and locked"].
- **Above its cap it can make things slightly worse.** A helper that started and stopped leaves the claim at the twin's rate (p − 570)/165, against (p − 330)/152 [#347 3.2, "hooked twin, worst case": 10,000 sat goes from 15.8% to 18.7% of lives in 2024–2026]. So a helper must be funded to the deadline or not start.

**A make-whole variant (A2), not recommended as it stands.** A twin of a *low* rung would let the member keep about p, the fund paying about 318 × r, about p − 330 more per incident. But a helper that stops leaves a low-rate twin in the mempool. An occupant on it then blocks the whole plain ladder, since the plain rungs cannot out-pay twin plus occupant in absolute fee once the occupant pays more than about p − 330. The claim is then held below the market until D. That is worse than having no fund. It needs its own pinning analysis before it is an option (D-claimfuture-4).

### 2.7 Verdict on A

**Viable as a provider's paid deterrent**, after D-wayout-3 and #348's tower:
- about 30 to 1,000 sat per member a year at the assumed 0.1% to 1% rates;
- per-incident caps of 14,000 to 102,000 sat;
- bounded per incident, member, output and host.

**It is not the answer to the floor:** the member is not made whole, the wallet cannot count it, and colluders with a few percent of the hash rate can drain it once they time a stretch's onset.

---

## 3. Proposal B: host-funded enforcement as a factory term (PROPOSED)

The brief's idea: a host that offers better terms pre-funds each member's claim fee on its own commitments, signed into every state, so it cannot withdraw it. This is D-clientfees-1's option E (a larger host-funded keyed output) moved from the **member's** commitment, where #293 studied it, to the **host's**, where the claim is. #347 4.2 (d) rejected host funds because "the host is the adversary; a host-funded fee on the claim is what the host would stop paying". Signed into the commitment, the host **cannot** stop paying: that is what makes B work.

### 3.1 Two forms

**B1, as briefed: a member-keyed fee output.** On every host commitment carrying an incoming payment below p_min, an extra output of F sat, key path only, to a member key, like `to_remote` [C: `channel.md` 4.3]. The member's claim spends it as a second input, signed `SIGHASH_ALL`, like a balance-backed rung (#347 4.3, D-wayout-1): 210 vB, top rate (p − 330 + F)/210. To match a p_min payment's top rate, F = 210 × (p_min − 330)/152 − (p − 330).

**B2, recommended: the allowance inside the payment output.** On the host's commitment, the payment output to the member holds **p + 330 + F** instead of p + 330 [C: `channel.md` 4.5], with F = max(0, p_min − p), capped by the term. The claim is the same one-input, 152-vB TRUC rung as today. Its ladder runs to a top fee of p + F − 330 instead of p − 330, which is exactly the ladder of a p_min payment [#354 `chan_rungs.c`; #310 5.1]. If the member does not claim, the host's own HTLC-timeout after D returns p + 330 + F to the host.

| | B1 (separate output) | **B2 (in the payment output)** |
|---|---|---|
| F at p = 2,220 / 5,000 / 10,000, floor 50,000 | 66,734 / 63,954 / 58,954 | **47,780 / 45,000 / 40,000** |
| Same, floor 78,000 | 105,418 / 102,638 / 97,638 | **75,780 / 73,000 / 68,000** |
| vbytes added | +43 vB on each such commitment, +58 vB on each backed rung | **None** |
| F if the member does not claim | The member's anyway: it can sweep a key-path output with no secret | **Back to the host** by its timeout |
| New script | None (a key-path output) | **None** (only the output's value changes) |
| New signer rule | A second input on claim rungs (as SG-2's backed rungs) | A higher top fee on the same rung |

B2 needs about 0.7 times B1's capital, adds no bytes, and gives the member nothing it did not claim. Both are analysed below. Where they differ, B2 is stated first.

### 3.2 Buildable without consensus or policy changes

- **No consensus change.** B2 changes an output's value; B1 adds a key-path P2TR output. Both are ordinary taproot outputs that both sides already build.
- **No new policy dependence.** The claim stays a confirmed-parent, anchorless TRUC rung: no package relay, no P2A, no sibling eviction [#310 1.4, #354 D-claim1-3].
- **What changes is a channel rule.** The commitment's values (`channel.md` 4.5), a member check before co-signing (beside CN-15a), the claim ladder's top fee (#354 SG-2 and `gz_ch_claim_ladder_ok`), a terms field, and vectors. SAFE lane: keys, signing and transaction building.

### 3.3 What it costs the host

- **Capital per channel:** F per pending small incoming payment, locked from the host's balance on its own commitment **only while the payment is pending**, typically seconds. Proposed term: at most S allowance-carrying payments pending at once (S = 1 matches C2's single release). So at most S × (p_min − `htlc_min`): 47,780 sat at the 50,000 floor, 75,780 at 78,000. The host's main output must still meet its floor (`channel.md` 7.1); a host without the balance fails the payment upstream, as today.
- **vbytes per commitment:** none (B2); +43 vB on commitments carrying it, at the host's `commit_feerate` (B1).
- **Paid only when the host closes** while such a payment is pending **and** the member claims it on chain. In B2, F then goes to the claim's fee, and whatever the confirming rung leaves goes to the member (3.8). If the member never claims, F returns to the host after D.
- **Expected cost per 1,000 members a year** [R, `future.py`; A: 300 small payments per member a year]:
  - honest crash-closes (1 in 60,000 to 1,300,000 payments, #310 1.5): 0.2 to 5 closes, at most **11,000 to 239,000 sat**;
  - griefing members (3.4 item 7) at 0.1% to 1% a year [A]: at most **48,000 to 478,000 sat**;
  - a host that never closes with a pending payment pays nothing.

### 3.4 Can a malicious host neutralise it?

1. **Omit it in a later state.** The member co-signs every host commitment (`channel.md` 3.4). New rule: before co-signing a host commitment that carries an incoming payment below its p_min, the member checks that output holds at least p + 330 + F(p) (B2), or that the F output is present (B1); otherwise it refuses the update, as CN-15a refuses a low rate [C]. Before release, L9 requires the payment to be irrevocably committed: in the host's latest commitment, with every earlier host commitment revoked [C: `channel.md` 7.3 L9]. So when the secret leaves, **every unrevoked host commitment carrying the payment carries F**. Later states keep it while the payment is pending, by the same check. The state that removes F is the one that settles or fails the payment, which is the end of the risk.
2. **Publish an older state without it.** Every older host commitment is revoked, so the penalty takes everything [C: `channel.md` 10.3; #310 1.4 table].
3. **Spend it first.** B2: the output's only spends are the member's claim (needs the secret), the host's timeout (nSequence D, by consensus [#354 CE-1]) and the revocation path (needs a secret only the member holds for a current state) [C: `channel.md` 4.3]. Nobody but the member can move it during D. B1: key path to the member's key only.
4. **Pin it.** Nothing to pin with: the claim's parent is confirmed and its rungs carry no anchor [#310 1.4]. B adds no handle.
5. **Shrink it.** F is a value both sides compute from the state and the term, not a rate. `update_fee` moves only the host's main output [C: `channel.md` 4.5, CN-15].
6. **Stop routing small payments to the member.** That is a denial of service, not theft. The member's wallet sees it (failed payments), and the host breaks the term it advertised.
7. **Grief it, by a member.** A member that holds an incoming payment unsettled until the host's go-on-chain deadline forces the host's close, then claims p + F. In B2 that claim reveals the secret on chain, so the host settles upstream in time, since its deltas grow by D [#354 CE-1]. The member gains at most F less the claim's fee, once, and loses its channel. The host loses at most F plus its close. In B1 the member can take F without claiming anything: one more reason for B2.
8. **Close into a stretch above the p_min-equivalent top rate.** That is the floor's own accepted residual [floor 2.2, 5.2]. B makes every covered payment exactly as exposed as a p_min payment, no more and no less.

### 3.5 How it removes the refused band

Today, a single payment between `UNPROTECTED_MAX` + 1 and p_min is always refused, and a smaller one is refused once the budget is full [floor 2.4; #347 3.3]. Under B, a payment p ≥ `htlc_min` whose host commitment carries F with p + F ≥ p_min is **protected** under L12: it is not counted in L6 and gets the ladder and the two tower acknowledgements. With a free allowance slot, **no payment from 2,220 sat up is refused for its size**, for a newcomer with nothing as much as for anyone. What remains:
- payments below `htlc_min`: trimmed and counted, as Lightning's (or untrimmed with an allowance, D-claimfuture-9);
- payments arriving while all S slots are in use: counted or refused as today;
- a p_min that rose above p + F_max (fee history, floor 2.3): counted as today. The wallet re-checks at release.

### 3.6 How it shows at join

- **Terms:** two new fields, the allowance cap A_max per payment and the slot count S. They are co-signed at creation like D and T [floor 3.1], so the host cannot change them during the factory. The spec pass takes the record numbers.
- **The join screen**, replacing the refused-band line of floor 4 when the term is on:

  > This host pays the fee to protect small payments. Every payment from 2,220 sats is protected as fully as a payment of X sats (up to S at a time).

  When A_max is below p_min − `htlc_min`, the screen names the size below which payments are again only partly protected.
- **The host needs the floor.** It must know p_min to fund F. It uses the member's announced **coinless** floor (D-claimfloor-7), capped by A_max. The member's own check governs: a higher private floor means the payment is counted, as today.

### 3.7 With the owner's fee terms (the host's prepaid rate R)

- **R is a rate on pre-signed transactions.** Row 193: the host prepays R; above R, whoever wants the coins out pays. The claim pays its fee from the payment's value [C: `channel.md` 6.1]. **Raising R does nothing for a claim**, so B is independent of the fee study's R = 2 default (D-feestudy-3) and of `commit_feerate` (CN-15, CN-15a).
- **B departs from row 193 for one transaction, by the host's own offer.** Above R, the host pays part of the claim's fee: the member wants these coins out, but the host funds it. That departure is why B is a term the host chooses and the member sees, never a default (D-claimfuture-7). `channel.md` 6.1's table row "the member's claim on the host's commitment: from the payment's value" would become "from the payment's value and, under the term, the host's allowance".
- **D-clientfees-4's objection does not apply.** It rejected a larger host-funded keyed anchor on the **member's** commitment as "a gift from the host at every unilateral close and an incentive to close". B sits on the **host's** commitment, which only the host can complete and publish [C: `channel.md` 3.4]. In B2 the allowance returns to the host unless the member claims a payment it was owed. D-clientfees-4's own revisit trigger was "if the host is willing to fund a fee allowance as a term".
- **D-clientfees-5's concern does not apply.** That was revoked-state value moved out of the penalty's reach on the member's commitment. On a revoked host commitment the penalty takes everything.

### 3.8 Who keeps an unused allowance (B2)

When the claim confirms at a rung below the top, the member's output is p + 330 + F − fee, so it receives part of F. Options (D-claimfuture-8):
- **(i) the member keeps it:** simplest, and in effect a penalty on a host that goes on chain owing a payment;
- **(ii) the member's own signing policy pays the unused part back to a host output:** +43 vB per rung, and it does not bind a modified wallet;
- **(iii) a 2-of-2 success leaf with host-signed rungs that return it:** binding, but it is a script change and needs host signatures per rung per payment.

Tentatively (i). It costs the host only on closes with a payment pending, which is rare for an honest host and bounded by F.

### 3.9 Verdict on B

**Buildable today, with no consensus or policy change. It is trust-free in the full sense:**
- the allowance is in a co-signed state;
- the member checks it before releasing the secret;
- nobody else can spend it during D;
- the host cannot withdraw it.

It covers a newcomer with nothing. It removes the refused band. Its cost:
- capital of up to 47,780 sat (75,780 at the 78,000 floor) per pending small payment, for seconds;
- no vbytes (B2);
- money lost only when the host closes owing a payment and the member claims.

What is left is the floor's own economic residual. **The strongest of the future answers; B2 over B1.** Before any build: a SAFE spec pass and the owner's decision that a host may offer it.

---

## 4. Compared

| | Newcomer with nothing | Member with a balance | Cost, and to whom | Trust-free? | Lowers p_min / removes the refused band? | Build order |
|---|---|---|---|---|---|---|
| **Today (#310 + floor)** | Below p_min: counted up to the cap, a single mid-size payment refused | Same | None | Yes; the residual is the economic floor | — | Part 1 in #354; the rest of #310's pieces |
| **Strict mode** (D-wayout-9) | Refuses everything below p_min: no loss, more refusals | Same | Refused payments | Yes | No (more refusals) | Any time after CE-2; a setting |
| **Balance backing** (D-wayout-1) | **No**: no balance yet [#347 4.3 item 6] | Yes, up to X = min(balance, k·p, X_abs); p_min falls to 35,000 / 23,000 / 19,000 at k = 1 / 2 / 4 (≤ 30 days) [floor 5.2] | The member's own balance, up to X burned; +58 vB per backed rung | Yes | Lowers p_min (D-wayout-5) | After #215 and G43 (balances allowed) |
| **Wallet coin** (D-wayout-2) | Only with an on-chain coin | Yes | One confirmed coin per concurrent release, locked; +58 vB | Yes | Lowers p_min while locked | With backing |
| **A: fraud-only fund** | Deterrent only; receives 330 sat if it fires | Same | Provider: 14,000 to 102,000 sat per incident; about 30 to 1,000 sat per member a year [A] | Takes nothing from the member; its help depends on the provider being there | **No** (not checkable at release) | After D-wayout-3's regtest and #348's tower; after P-10 |
| **B2: host allowance** | **Yes**, from 2,220 sat | Yes (and backing is then unneeded for these) | Host: up to about 48,000 to 76,000 sat capital per pending payment, for seconds; 0 vB; F lost only on a close with a payment pending | **Yes**: co-signed, checked before release | **Yes**: covered payments are protected; the band is gone while slots are free | Spec pass after #354 and CE-2; build before P-9 if the signet run should carry it, else a later term for new factories |

**Recommended order** (D-claimfuture-10):
1. Finish #310's pieces (CE-2, T-1 to T-3);
2. Strict mode;
3. B2 as an optional host term: spec pass, then build;
4. balance backing and the wallet coin, once balances are allowed;
5. A, as a provider product after the fee-paying tower.

B does not need A, and A adds little once B is offered. A matters only for hosts that do not offer B.

---

## 5. What would change where, if adopted (nothing changes here)

| Where | B2 | A |
|---|---|---|
| `spec/channel.md` 4.5 | The payment output's value on the host's commitment: amount + 330 + F under the term | — |
| `spec/channel.md` 6.1 | The claim's row: "and the host's allowance under the term"; row 193's departure recorded | — |
| `spec/channel.md` 7.3 | L12: protected if p + F ≥ p_min; the member's check before co-signing; S slots | — |
| `spec/terms.md` | A_max and S, co-signed; record numbers taken at the spec pass | — |
| Signer (SG-2, #354) | The ladder's top fee p + F − 330, F read from the signer's own state | — |
| `CLAIM-FLOOR.md` 4 | The join screen's line when the term is on | — |
| `spec/watchtower.md` 8, 11 | — | The fund's trigger and caps, as #348's pooled cover narrowed to claims |
| `CLAIM-WAYOUT.md` 4.2 (d) | "The host's funds" answered: pre-committed in each state | — |
| Vectors, regtests | A host commitment with F; the claim at its top fee; the host's timeout returning F; the member refusing a state without F | D-wayout-3's regtest first |

---

## 6. Honest limits

- **No fee data is measured here.** The incident rates of 2.3 are assumptions, and the per-incident costs are arithmetic from carried sizes.
- **1.3 (b) is reasoned, not measured.** How often a stretch's onset can be predicted, and at what calm rate a host's commitment confirms before it, would need block-by-block data (floor 5.3 already owes such a series).
- **B2's F follows p_min,** so it inherits the floor's thin evidence (floor 6). Where the floor is 78,000, F is up to 75,780 per pending payment.
- **Griefing under B** (3.4 item 7) is bounded per channel but not priced from data.
- **A2** (2.6) and **B1's** second-input signer rule have no pinning or signer review here.

---

## 7. Decisions (all [OPTIONS] or [UNCLEAR], none adopted)

- **D-claimfuture-1** `[UNCLEAR] The host's cost when it closes just to steal — position: #310 4.3 says the host must confirm its commitment in the stretch (about 380 vB at that rate, 2.1 to 2.4 times the payment); a host that predicts a stretch's onset can confirm at the calm rate before it (1,900 sat at 5 sat/vB) — options: keep #310's wording; state the cost as "380 vB at the rate the commitment confirms at, usually the stretch's" — choice: the latter; the owner's framing (cap per incident) stands, since the cap, not the host's cost, is the bound — revisit with block-by-block data on stretch onsets.`
- **D-claimfuture-2** `[OPTIONS] Proposal A, a fraud-only enforcement fund — options: (a) not at all; (b) as a provider's paid deterrent through D-wayout-3's top-rung twin, triggered only by a confirmed host commitment that decrypts a held ladder, with caps per incident, member, output and host; (c) as a default service — choice: (b), PROPOSED, after D-wayout-3's regtest and #348's tower; never counted toward p_min — revisit if hosts are seen withholding on signet, or if B is not taken.`
- **D-claimfuture-3** `[OPTIONS] The fund's per-incident cap — options: the member's tier; enough to match the p_min top rate (about 94,000 to 102,000 sat at the 50,000 floor, 153,000 to 161,000 at 78,000) — choice: tiers up to the floor-matching cap, reserved before acting and funded to the claim's deadline (a helper that stops leaves the claim at the twin's lower rate) — revisit with a provider's numbers.`
- **D-claimfuture-4** `[OPTIONS] A make-whole variant (A2): a hooked twin of a low rung — options: top-rung twin only (the member receives 330); a low-rung twin (the member keeps about p, the fund pays about p − 330 more) — choice: top-rung only; a stopped helper on a low twin lets an occupant hold the whole ladder below the market until D, worse than no fund; A2 needs its own pinning analysis — revisit if that analysis is done.`
- **D-claimfuture-5** `[OPTIONS] Proposal B, host-funded enforcement as a factory term — options: (a) not at all; (b) B1, a member-keyed fee output spent as a second input; (c) B2, the allowance inside the payment output on the host's commitment; (d) B2 as a default for every host — choice: (c), PROPOSED, an optional term a host offers and the member sees at join: no new script, no added bytes, the host recovers F unless the member claims; (d) would put a cost on every host that the owner has not chosen — revisit with the owner.`
- **D-claimfuture-6** `[OPTIONS] The allowance's size and slots — options: F = p_min − p up to A_max; a fixed F; S = 1, 2 or 4 slots — choice: F = min(A_max, p_min − p) from the announced coinless floor (D-claimfloor-7), S = 1 by default (C2 releases one at a time), the member's own check governing — revisit with signet refusal data.`
- **D-claimfuture-7** `[OPTIONS] B and row 193 ("above R, whoever wants the coins out pays") — position: B has the host pay part of the member's claim above R — options: forbid it; allow it as a host's voluntary term, shown at join — choice: allow it as a term only; R and CN-15a unchanged — revisit with the owner (it touches a recorded owner rule).`
- **D-claimfuture-8** `[OPTIONS] Who keeps an unused allowance (B2) — options: (i) the member; (ii) the member's policy returns it to a host output; (iii) a 2-of-2 success leaf with host-signed rungs — choice: (i): simplest, only on a close owing a payment, bounded by F; (iii) if hosts find the exposure too high — revisit with the spec pass.`
- **D-claimfuture-9** `[OPTIONS] Trimmed payments under B2 — options: keep trimming below htlc_min (counted in L6); build an output when p + F ≥ htlc_min — choice: keep trimming for now; untrimming needs penalty-ladder and vector work — revisit at the spec pass.`
- **D-claimfuture-10** `[OPTIONS] Build order of the floor's answers — options: as section 4; A before B; backing before B — choice: #310's pieces, strict mode, B2 (if taken), backing and the wallet coin once balances are allowed, A last — revisit when the owner decides D-claimfuture-2 and -5.`

---

## 8. Reproducing

`python3 -I tools/claimsafe/future.py` prints every number in sections 1 to 3 from the sizes in its header. It reads and fetches nothing.
