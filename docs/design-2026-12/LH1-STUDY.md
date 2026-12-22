# LH-1 study: the late-host race, the designer, and alternatives

Design study, 2026-12-21, job `lh1study`; round 2, 2026-12-22. **SAFE lane, documents only.** It changes no spec, code or test; round 2 adds one read-only script, `tools/lh1/slack.py`, which prints 3.1d's tables. Independent and adversarial: it checks LH-1 (`TOWER-FEE.md` 1.4, PR #348, branch `tower-fee` at `8cd70d5c`, round 3) against the designer's posts, against the alternatives, and against the things an honest host and a hostile member can do. Proposed, for the owner and for review.

**Changes, round 2** (an adversarial critic of `bee099d8`: NACK, "adopt (b) with changes"; the owner's D-chat-20: adopt (b) only if it is clear, and it was not, so the study is corrected and the owner is asked again). Section 10 has the table of what changed since `bee099d8`, the version both reviewers approved.
- **H-1 (FAIR):** no S_host saves a host that caps its sweep's fee: a 1-in-1,000 miss needs 61 to 60,947 blocks of slack. New rule, amendment 7: the host's `to_local` sweep is a dated step, never deferred, and may spend all of `to_local` but 330 sat on fees; the commitment step climbs under the floor at every monitor level. FEE-TIMING's (#368, `6f0a1eda`) level-3 row is the side that changes (D-lh1study-8). New 3.1d: what an honest host then loses, by fee regime and year. S_host is an outage buffer only.
- **M-1 (CORRECT):** the member's own broadcast copy still lets a late host win, and COVER-1.0's (#369, `bff58fd6`) "leave now" can trigger it near E. Closed by amendment 9: from `host_force_by(m)` the wallet never publishes its own copy unasked, "leave now" shows the payout given up, and a pending own copy is confirmed from the member's coin before the cliff or the person is warned. Extending the late leaf to the member's copy was examined and rejected (4.9b, D-lh1study-9). Every ordering is shown again (4.11).
- **M-2:** 2.3 item 3 reworded: within the designer's allocation of risk, stricter than his text in three ways; those three are D-lh1study-5's content.
- **M-3:** a graduated co-signed split (new 3.2b) replaces (a) as the fallback; 3.1b and D-lh1study-7 option 3 corrected.
- **M-4:** the member sends its partial signature only after a non-host tower acknowledges the late-sweep blob; with no non-host tower the wallet shows "late-host protection off" (amendment 5; LS-8).
- **M-5:** host-side pre-signed sweeps, handed to two or more broadcasters of the host's own (new 3.1e, amendment 8); S_host re-derived, kept at 72 until measured.
- **M-6:** record 24's solo upper bound would refuse every proposal under amendment 1. The bound is fixed (amendment 11, D-lh1study-13): it adds D_late + S_host − (B − 1) − M_host, and the member checks S_host against the floor and its own maximum (default 144).
- **SAFE conditions:** the 25% / 90% budget floor is now a rule, with the inequality as the refusal test and a reserve formula (amendment 4, L-3); CN-D4 decided now: (b), `1 CSV` on the member's `to_remote` (amendment 10, D-lh1study-12).
- **Lows:** L-1 (the band is a race against the rungs valid at that height; LS-1 records it), L-2 (the burn: the same mechanism, aimed at a different move), L-4 (a withheld co-signed close named as a residual), L-5 (COVER-1.0's delays grow by 206 blocks; 4.2's [U] answered), L-6 (CN-D4 above), N-1 (heads cited), N-2 (LS-6 measures the 146-vB sweep). rev360a's RL-1 (README row), RL-2 (a tower fetch-by-hint request) and RN-1 (the tie) too.
- **The critic's 2.7** measurements are listed as MP-1 to MP-8 (section 6a).
- **Section 9** restates the recommendation and the owner's question A6 in plain language.

**Changes, round 1** (reviews rev360a and rev360b, both NACK, both agreeing on LH-1 (b)):
- rev360a H-1: a seed alone cannot sweep the late leaf; what the member and the towers must hold is stated (3.1a), LS-4 rewritten with a seed-only failing case.
- rev360a M-1: the designer has two patterns, the head start and the whole-value fee (the burn); 3.4 and 3.9 are re-attributed to his burn (2.2, 3.11).
- rev360a M-2: the hostile-member stall is quantified at climb budget 0 and at 25% / 90%, and a bound is proposed (3.1b, D-lh1study-7).
- rev360b H1: K_h does not close B-28 (an early K_h, then a late commitment); re-ranked from 3rd to 5th and dropped as a fallback (3.7).
- rev360b M1: at c = E − D_late both leaves open in the same block (a race); the heights, 4.1 and LS-1 are fixed.
- rev360b M2: 3.9 is (iv-s), rejected by the owner on 2026-12-17 (D-solospec-4); cited, and no longer kept on file.
- rev360b M3: the honest host's minimum cost is derived (3.1c): the floor of S_host is 17 blocks on signet, the commitment deadline 161 blocks before E, 151 earlier than today; a table for the owner.
- Also: rev360b L3 (amendment 2's cost to a slow honest host), rev360b L2 and rev360a L-5 (blob before partial signature), rev360a L-7 and rev360b L6 (two options recorded), and the nits (a [sic], a paraphrase, the 146-vB floors, K_h's fit).

**Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers**, and on the owner's end-date decision 1 (2026-12-03): "At the end date, payouts signed at setup pay the members, and the host gets nothing. The host must force silent members out before the end date."

**Scope.** The first milestone's advanceless design-2 trees: the solo tree of `spec/terms.md` 4.2b (every new design-2 factory), and the leaf-pair trees kept for factories saved under spare rules 0 and 1 (MT-78). The timed layer (`full-scope/03`) needs its own pass. No figure here needs a run; heights and amounts are arithmetic on the cited constants.

**Marks.**
- **[S]** The designer's posts, fetched raw for this study on 2026-12-21 from `delvingbitcoin.org/raw/<topic>/<post>` and cited as [S topic/post:line] (the same raw files and line numbers as `KNOWLEDGE-BASE.md` 9 and `CLAIM-SAFETY.md`).
- **[C]** Spec or document on main at `360ee16c`.
- **[TF]** `TOWER-FEE.md` at `8cd70d5c` (PR #348, round 3), not yet merged.
- **[C-up]** Upstream SuperScalar pull requests #487 (merged 2026-11-12) and #508 (open draft, last updated 2026-11-14), read from their descriptions on 2026-12-21. Evidence only (`SOURCES.md` 1, rank 3); no upstream code is copied or proposed for import.
- **[FT]** `FEE-TIMING.md` at `6f0a1eda` (PR #368, branch `fee-timing`), not yet merged.
- **[CV]** `COVER-1.0.md` at `bff58fd6` (PR #369, branch `cover-1-0`, fix round 4: the hold with a way out), not yet merged.
- **[M]** Measured here by `tools/lh1/slack.py` over #369's `tools/cover10/feeseries.csv` (mempool.space group medians: the "all" series to 2023, the 72-block "3y" series from 2024, repeated per block). Group medians are crude in both directions ([FT] 5). The script reproduces the critic's 55-block figures exactly.
- **[R]** Reasoned or computed here.
- **[U]** Not checked at a primary source.

---

## 0. The answer in brief

**The problem.** After the end date E the host's current commitment and the member's channel payout both spend the channel output. If the commitment confirms first, the member gets its balance b instead of the channel's capacity, and the host keeps G = capacity − b: the late-host penalty that design 2 is built on (B-28). Against an away, locked or coinless member the host pays about 240 sat extra to do it; against an awake member it pays a little more than the wallet's 25% limit (rule (iv)). The member's balance b is never at stake. What is lost is the deterrent that makes the host force silent members out on time.

**The designer.** His construction does not close this at the channel layer. He expects members to win end-date races by bumping the timeout transaction from their own outputs ("they can trivially fee-bump this alternate timeout transaction to any level", [S 1143/26:16]). For the channel he asserts that the timeout transaction "forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:441] and says nothing of a commitment published after it. Where he does close a race of this kind, he uses one of two mechanisms. **The head start:** a host spend behind a relative delay, and a client spend valid before the delay ends: the liquidity stock's `or(L&CSV)` against the poisoning or end-date split [S 1242/1:236-238, :802-816], and the burn against the host's `L & CLTV` path [S 1143/16:288-290]. **The whole-value fee:** the burn against the co-signed state transaction, which stays valid after the timeout; the burn wins only because "its fee is effectively the entire value of the liquidity stock" [S 1143/16:259-283]. There it deters the host from *withholding* the clients' state, a different move from a late publication that pays the host (L-2). Both take everything the host had there. **LH-1 is his head start applied to `to_local`.** It is not his text, and it is stricter than his text in three ways (2.3 item 3, D-lh1study-5).

**The ranking** (section 3 gives the reasons):
1. **LH-1 (b), the member-only late leaf.** Closes B-28 for the host's commitment in every ordering, provided a non-host tower or the member itself holds the late sweep; without one the wallet says protection is off (4.11). It needs no fee money and no host signature on the late path; a returning member can sign the sweep live from its seed **plus the host's current per-commitment point**, which its channel backup or a tower blob must hold (3.1a). It costs the honest host a commitment deadline at least 161 blocks before E on signet (151 earlier than today; 3.1c), and it turns the end date into a hard deadline at E − D_late − 1. It raises the prize of a hostile member's stall to the whole `to_local`, so the host's climb budget on that step needs a floor, now a rule (3.1b). **It is fair to an honest host only if the host's sweep is never deferred and may spend all of `to_local` on fees** (H-1; 3.1d): no buffer protects a host that caps its fees. Two other routes need their own rules: the member's own copy near E (4.9b) and a withheld co-signed close (a residual, 4.9).
2. **A graduated co-signed split** (new in round 2, M-3; 3.2b). Closes B-28 as (b) does, and a host a few blocks past the hard deadline loses a share that grows with its lateness instead of everything. Costs (a)'s host signatures per update, a ladder in two dimensions (share by height, and fee) and a larger backup. **The fallback, in place of (a).**
3. **His burn applied to the channel payout: a member-signed bump ladder on the payout's own output, up to G** (3.9; rev360a M-1). Makes a rational late host stop with no float and no script change, but a griefing host, or any occupant if the tower fires against one, can make it burn G. **It is (iv-s), which the owner rejected on 2026-12-17** (D-solospec-4); it is listed for completeness, not kept on file.
4. **A capped fee-paying tower** ([TF] 1.4). Raises the host's price only up to the cap.
5. **A host-close kickoff** (K_h). **Does not close B-28**: a host confirms K_h early, cheaply, and publishes its commitment after E, which races K_h's payout exactly as today (rev360b H1). Closing that needs LH-1's leaf again, so K_h is dominated. Not a fallback.
6. **Status quo:** the member's own bump under rule (iv). It closes nothing for away, locked or coinless members, and nothing above 25% for awake ones.
7. **Retiring the channel state before E** (alternative (ii)). Cannot be enforced on the late host, who is exactly the one that does not act.
8. **An absolute timelock on the host's `to_local`** (alternative (i)). Delays the late host's gain without removing it, and locks every honest host's balance until after E.
9. **Literature** (eltoo, Ark expiry, Spilman, DLC refunds). Nothing usable without consensus changes. Spilman channels and DLC refunds have the same race unsolved.

Dominated, not ranked: **LH-1 (a), the co-signed leaf with capped sweeps** (3.2; dominated in round 2 by the graduated split on everything (a) was kept for, M-3); LH-1 (c), the fixed-share split (3.3); the burn leaf (3.4, his burn on `to_local`); an nSequence lock on the host's commitment counted from the member's last tree step (3.7); a hybrid co-signed then member-only leaf (3.2).

**The recommendation** (section 5): **adopt LH-1 (b) only with all eleven amendments**, and ask the owner again (A6, section 9):
1. S_host is the host's own buffer, a lobby term with a floor of 17 blocks on signet and a default of 72 (3.1c), the shift absorbed in E's placement;
2. the last rung of the pre-signed late sweep may take the whole value less 330 sat;
3. the hard deadline E − D_late − 1 is the rule, tested at both sides and at the tie;
4. **the budget floor is a rule:** the forced exit's commitment step never runs at shares 0, defaults to 25% / 90% with `to_local` in the stake, and settings below the stall inequality are refused (3.1b);
5. **backup and blobs:** the host's current point in the backup and the blobs; the partial signature only after a non-host tower's acknowledgement, else "late-host protection off" (3.1a, 4.5);
6. the spare: D-towerfee-16 closed with no new mechanism for solo trees and rule-1 saved factories only (4.3);
7. **the host's sweep is never deferred and may spend all of `to_local` but 330 sat on fees; FEE-TIMING's level-3 deferral excepts it** (3.1d);
8. **the host pre-signs its sweeps and hands them to two or more broadcasters of its own** (3.1e);
9. **the member's own copy near E:** never published unasked from `host_force_by(m)`, the payout given up shown, a pending copy confirmed from the member's coin or the person warned (4.9b);
10. **CN-D4 (b):** `1 CSV` on the member's `to_remote` on the host's commitment, which removes one stall route (3.1b);
11. **record 24's upper bound** gains the shift, and the member checks S_host between the floor and its own maximum (3.1c).

Keep the **graduated co-signed split** (3.2b) on file as the fallback, in place of (a).

---

## 1. The problem, exactly (B-28)

### 1.1 Who can spend the channel output, and when

[C: `spec/exit.md` 3.1, 3.1a, 4.4, 5.5, 6.4a; `spec/channel.md` 4.3; `THREAT-MODEL-2.md` B-12, B-28; `KNOWLEDGE-BASE.md` 9 row O4]
- **The channel payout.** Version 3, lock time E (first block E + 1), nSequence 1, one key-path input, one output to the member's payout script and a 240-sat keyless P2A. In the solo tree it pays `channel_sat`: 100,000 sat in T1.
- **The host's current commitment.** Co-signed at the last update. It is valid at any height and pays the member b on a key-path `to_remote`, plus the host's balance on `to_local` (the delay leaf: the host after W blocks; the revoke leaf: the member with the revocation key). It carries a keyless P2A paid by the host.
- **Revoked host commitments.** Answered by the penalty (O6). They are not part of B-28.

From block E + 1 both the payout and the current commitment are valid, and the first to confirm wins. Bitcoin has no transaction expiry. Nothing signed before E can stop being valid after E: lock times and BIP 68 locks set only earliest heights. **This is the root fact every option below has to live with** [R].

### 1.2 What the late host does

The host missed `host_force_by(m)` for a silent member m. It publishes the member's missing tree steps, then its current commitment, at E + k:
- Each tree step leads to further payouts below it (B-12). It costs the member a little time and the surplus above its capacity, a few hundred sat [C: `spec/exit.md` 3.1a, T1-4: 100,380 / 100,253 / 100,000].
- At the channel output the commitment replaces the unconfirmed payout. To do so it must pay more than the payout's fee and any child on its anchor, at a higher package rate. Against an away, locked or coinless member, whose only child is the 240-sat anchor-only child, that is about 240 sat on top of the commitment's own fee, which an honest forced exit pays anyway [TF 0; `spec/exit.md` 5.2].
- Against an **awake member** the wallet bids at most L = min(o(r), 25% of the member's output) by itself, and the person may confirm at most 25% too [C: `spec/exit.md` 6.4a rule (iv)]. **So in Gazpacho even an awake member loses B-28 whenever G exceeds about 25,000 sat in T1 and the host outbids the limit.** The designer's "to any level" is deliberately not Gazpacho's rule [R].
- A host may also **pin the payout's P2A first** (B-10), then publish its commitment when it chooses.

### 1.3 What is at stake, for whom

- **The member's balance b: nothing.** The commitment pays b. The loss is the late-host penalty G = (channel payout's amount) − b, plus the spare where a leaf-pair tree has one (section 4.4) [C: `KNOWLEDGE-BASE.md` 9].
- **The deterrent: everything.** Without it, a host loses about 240 sat per away member by being late. Lateness then becomes a choice. A host can let `host_force_by` pass and **force out at a cheaper fee after E**, saving the difference between the market at its deadline and a later dip on every forced path. Or it can treat forced exits as optional work. The inversion "forces the LSP to publish … before the end-of-lifetime" only if lateness costs more than punctuality [R; S 1242/1:441].

**Numbers** (T1: `channel_sat` 100,000; payout 100,000; R = 0.1 sat/vB) [R]:

| Member's balance b | G (host keeps by racing late) | Host's extra cost, away member | Host's extra cost, awake member (rule (iv)) | Host's extra cost against a Normal-preset tower (cap 12,000, [TF] 5) |
|---|---|---|---|---|
| 0 (new member, all inbound) | 100,000 | about 240 | about 25,000 (keeps 75,000) | about 12,000 (keeps 88,000) |
| 30,000 | 70,000 | about 240 | about 25,000 (keeps 45,000) | about 12,000 (keeps 58,000) |
| 90,000 | 10,000 | about 240 | below the limit: the member wins | below the cap: the member wins |

- **Per factory.** T1-4 (4 members, all at b = 0): up to **400,000 sat** kept for about 1,000 sat of extra fees.
- **Illustrative large factory.** 64 members ([4, 4, 3]) with 100,000-sat channels at b = 0: up to **6,400,000 sat** of penalty unenforced [R; the shape from `spec/exit.md` 3.1a].
- **Pinned commitment package.** A host that keeps its commitment in mempools with a 1,000-vB child makes any outside bidder beat H_8: 14,404 sat at 10 sat/vB, 71,084 at 50 [TF 1.4; `exit.md` 5.10a].

### 1.4 Why penalties and money do not reach it

- **Lightning's penalty** answers only a revoked commitment. The late host publishes its **current** one, which is valid [R].
- **Money** can only make the member's side bid. The host's evicted bids cost it nothing, so a tower capped at K raises the host's price to about K and the host keeps G − K. A tower with G ready makes a rational host stop. But a host that will lose G anyway can bid to G − ε and stop, so the tower pays about G to miners at no cost to the host. **Money matches G only by exposing G to griefing** [TF 1.4; checked here, agreed].

---

## 2. What the designer says, and where he stops

### 2.1 What he builds

- **The inversion** [S 1143/26:11-18]: instead of the host's `L & CLTV`, "the signatories sign an `nLockTime`d transaction that sends the funds to the clients". If the host does not act before the timeout it "risks loss of all funds still locked in that part of the sub-tree" (:18).
- **How he expects members to win the overlap** [S 1143/26:16]: "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level."
- **The channel** [S 1242/1:419-442]: the same technique "can be applied to the channel funding outpoints". His diagram shows the `nLockTime`d transaction and the commitment both spending `A&L`. Then: "reaching into the hosted channel also forces the LSP to publish its commitment transaction before the end-of-lifetime. Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest*** commitment transaction" (:441-442).
- **The obligation** [S 1242/1:392-393]: "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client."

### 2.2 Where he closes a race of this shape, and how

- **The liquidity stock under poisoning** [S 1242/1:236-238]: "The LSP liquidity stock cannot be spent unilaterally by the LSP until the `CSV` condition is met. However, the 'poisoning' transaction which splits the LSP liquidity stock amongst all the clients is valid ebfore [sic] the `CSV` condition is met. Further, because each client has unilateral control of an output, any client can trivially CPFP the 'poisoning' transaction."
- **The stock at the end date** [S 1242/1:799-816]: the stock output is `A&B&L or(L&CSV)`, and "the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients".
- **The burn** [S 1143/16:255-290]: a pre-signed `nLockTime`d transaction "with a single `OP_RETURN` output", "its fee is effectively the entire value of the liquidity stock". If the host stalls, "the clients can retaliate by simply publishing the burn transaction". The host can replace it "only by effectively spending more than the actual original liquidity stock". He also orders the heights: "the actual `L & CLTV` locktime should be a little later than the formal end of the timeout tree, while the burn transaction should have the `nLockTime` of the timeout tree" (:288-290). **The burn answers two different host spends** (rev360a M-1):
  - against the host's `L & CLTV` path it is a **head start**: the burn is valid some blocks earlier (:288-290);
  - against the co-signed **state** transaction, which is valid at any time, including after the timeout (:259-266, :276-283), it has no head start at all. It wins only because its fee is the whole stock, so the host must spend more than the stock to replace it. That is a **whole-value fee**. **It is the same mechanism B-28 would need, aimed at a different move** (critic L-2): in 1143/16:274-283 the burn deters the host from *withholding* the clients' favourable state ("claw back the original state by simply not feebumping"), not from a late publication that pays the host. The shape matches B-28's (a co-signed transaction still valid after the end date); the move does not.
- **The old-state attack** [S 1143/13:15-40]: a secret path on the host's stock lets clients burn it if an older state confirms.

**So he closes such races with two consensus-free patterns** [R]:
1. **The head start:** a host path behind a relative or later delay, raced by a client spend valid earlier (`or(L&CSV)` against the poisoning or end-date split; the burn against `L & CLTV`).
2. **The whole-value fee:** a pre-signed spend whose fee is everything the host had there, so that replacing it costs the host more than it gains (the burn against the state transaction).

Both take all of the host's value there (to the clients, or to miners). **He also leaves one such race open:** in 1242/1:799-816 the co-signed pseudo-Spilman factory transaction spends `A&B&L` with no relative lock, so it stays valid after the redistribution's nLockTime, and only the `L&CSV` path is behind a head start (rev360a L-3). This supports 2.3.

### 2.3 Verdict

1. **His posts leave the channel layer's late commitment unaddressed.** He asserts that the timeout forces the commitment out before the end of life (1242/1:441). For the case where it comes after, he relies only on the client out-bidding it from its own output (1143/26:16). That needs:
   - an online client holding its keys, which excludes an away, locked or coinless member;
   - in Gazpacho, a person willing to spend above rule (iv)'s 25% limit, which the owner's rule does not allow automatically.
   He gives the host's `to_local` no end-date branch. The commitment in his channel diagram is plain Poon-Dryja [S 1242/1:427-439].
2. **LH-1 is not in his posts, but it is his own head-start pattern** (2.2, pattern 1): the host's existing relative delay W becomes the member's head start, and an absolute height decides which commitments count as late. His second pattern, the whole-value fee, is what 3.4 and 3.9 apply to the channel.
3. **LH-1 (b)'s full loss is within his allocation of risk, and stricter than his text in three ways** (round 2, critic M-2; checked first-hand by the critic in 1143/26, 1143/31-35, 1242/1 and 1242/2).
   - **Who carries the risk: the host, by his text.** 1143/26:18: the LSP "***must*** initiate the unilateral exit itself … or else it **risks** loss of all funds still locked in that part of the sub-tree", which covers any failure to initiate before nLockTime, deliberate or not. 1242/2:224-225: "the LSP is the one at risk of loss if it does not unilaterally exit before timeout". 1242/1:46: LSPs bear "the risk inherent in onchain operation (varying feerates)"; 1242/2:98-101: the LSP "can manage the risk of actual onchain fee variance by purchasing onchain feerate futures"; 1242/1:240: "if the LSP has a high-enough uptime". The owner's end-date decision 1 ("the host gets nothing") says the same.
   - **But he wrote a race, at the timeout, on the liquidity stock.** He says *risks*, because his clients win the overlap by out-bidding "to any level" (1143/26:16). His head start exists only on the stock (`or(L&CSV)`, 1242/1:236-240, :802-816; the burn against `L & CLTV`, 1143/16:278-290); he covers no channel commitment published after the timeout. 1242/2:327-332 even prices deliberate non-exit: the LSP "has an incentive to not pay for unilateral exit … as its liability … is smaller". (ariard's 1143/32, that the LSP "must have on-chain amounts available to confirm … when mempool networks might be full", got no technical reply: 1143/31 had ended the exchange.)
   - **What (b) adds beyond him:** (1) the cliff falls before his timeout, not at it: the hard deadline is E − D_late − 1 (145 blocks before E), and with S_host the host's target is E − 216, 206 blocks earlier than today's; (2) a host whose commitment was **on time** but whose sweep is late also loses everything; (3) the loss after the cliff is **certain**, not a race "risked".
   - **For FAIR:** his stance and the owner's decision settle **who** carries an honest slow host's risk. They do not settle **how early** the cliff may fall, nor the cliff on the sweep. Those are this project's choices, and D-lh1study-5 registers the three as its content. Option (a)'s half-value cap and the graduated split (3.2b) are softer than anything he proposes.
4. **He leaves the same race open one layer up** (2.2, 1242/1:799-816), which confirms that his channel text has no mechanism for it.
5. **Upstream does not close it either** [C-up]:
   - #508 keeps the LSP's commitment "valid after T0, where it and the channel payout both spend the channel output". Against a spend in the mempool the member sends the payout "as a package whose child on the anchor pays enough to replace that spend (an alert is logged when the member's wallet has no coin for the child)". That is money, from the member's coin.
   - #487 makes members publish the distribution transaction without the LSP. It does not touch the channel layer.
   - No upstream pull request or issue on a late commitment was found (searched 2026-12-21).

---

## 3. The options

For each option: whether it closes B-28; the honest host's cost (time, capital, liquidity); new attack surface (a hostile member against an honest host, and a host slightly late through no fault); script, spec and test cost; and fit with the designer.

### 3.1 LH-1 (b): the member-only late leaf ([TF] 1.4, D-towerfee-15, D-towerfee-27 (b))

**Shape** [TF]:
- `to_local` on every host commitment gains `<member_late_pubkey> OP_CHECKSIGVERIFY <L> OP_CHECKLOCKTIMEVERIFY`, with L = E + W − D_late − 1.
- The member pre-signs an anchorless sweep ladder, stepped by nLockTime from L, for each host commitment. Towers hold it keyed by the current commitment's txid.
- The host must have its commitment confirmed by E − D_late − S_host and its sweep confirmed by L.

**The heights, checked** [R]. A host commitment confirmed in block c:
- the host's delay leaf is valid in blocks ≥ c + W;
- the late leaf is valid in blocks ≥ L + 1 = E + W − D_late;
- **if c ≤ E − D_late − 1, the host moves first**, with E − D_late − c blocks alone;
- **if c = E − D_late, both leaves open in the same block** (c + W = L + 1). Neither moves first: the host signs its sweep live at any fee, the member's rungs are pre-signed and capped, so the host can out-bid them. **A race, not a member win** (rev360b M1);
- **if c ≥ E − D_late + 1, the member's leaf opens first**, c − E + D_late blocks before the host's. **What the member can use in that band depends on how it signs** (round 2, critic L-1). The rungs step by nLockTime from L ([TF] 1.4), so at a lateness λ = c − (E − D_late) only the rungs locked at or below L + λ − 1 are valid before the host's leaf opens at c + W. An online member signing live at any fee wins outright. A member with towers only wins only if one of those early rungs clears the market in time; otherwise it races the host from c + W with the rungs then valid. So the band (E − D_late, E) is **a race against the rungs valid at that height**, gentler on a slow honest host than round 1 said. **For c ≥ E (B-28) every rung is valid inside the member's window of at least D_late blocks**, and the last rung (V − 330, amendment 2) leaves a host that out-bids it nothing.
- So the hard deadline for the host's commitment is **E − D_late − 1**, and S_host is a buffer before it (3.1c derives its floor). The cliff is the same in (a) and (b) (3.2). [TF]'s arithmetic agrees.

**Does it close B-28? Yes, on the channel output.**
- A host commitment confirmed at c ≥ E pays the member b, and gives the member at least D_late blocks alone on `to_local`. Nothing can compete: the delay leaf is not yet valid, the revoke leaf needs a secret the host never gave for its current state, and the sweep is anchorless, so it has nothing to pin and no output another party can spend for cycling.
- The member receives b plus the host's side less the sweep's fee. Winning the race gains the host nothing.
- The tower's job is to publish, at no cost to itself [R; TF 1.4].
- **Residual: a fee stretch the host chose.** The host chooses c, so it can confirm late into a stretch of high fees and hope every pre-signed rung stays below the market until c + W. The sweep is about 146 vB [R: one P2TR script-path input at control-block depth 2 with a 40-byte leaf, one P2TR output]. With the top rung at half the value, a sweep of value V waits out a 144-block window only if the market stays above V/292 sat/vB.
  - Using `CLAIM-SAFETY.md` 4.2's measured levels at D = 144 (2024–2026: L_{D/2} about 7, 182 and 506 sat/vB in a median, 90th-percentile and worst 30-day life), that is V below about 2,000, 53,000 and 148,000 sat [R, approximate].
  - With the last rung at V − 330 (amendment 2, section 5), the bound falls to 330 + 146 × L: about 1,350, 26,900 and 74,200 sat (`CLAIM-SAFETY.md`'s p_min uses 152 vB and gives 1,400, 28,000 and 77,000).
  - Even then the host does not keep G by default: at c + W it races the member's last rung. This residual is an economic floor on small penalties in high-fee lives, never b.

**Honest host's cost** [R]:
- **Time.** The commitment deadline moves from E − (B − 1) − M_host (E − 10 on signet, today) to E − D_late − S_host. **At the floor S_host = 17 that is 161 blocks before E, 151 earlier than today** (3.1c, which gives the table for other values). The round-0 figure of 288 assumed S_host = 144 without arguing it (rev360b M3).
- **Capital.** No new fees: the same transactions, sooner. Its `to_local` is swept at c + W as today, and must now be swept before L.
- **Liquidity.**
  - `host_stop_credit(m)` = `host_force_by(m)` − PAY_STOP moves with it, so payments to a member who has not moved stop the shift earlier (151 blocks at the floor), unless E's placement absorbs the shift (amendment 1).
  - Laddering: cooperative moves, closes and rotation closes publish no commitment, so LH-1 is inert for every member who renews. Only stragglers are forced. If placement absorbs the shift, `host_force_by` and `host_stop_credit` keep their positions relative to E_wd, so **the honest host's own exits and closes happen exactly when they do today** (rev360a L-2); in design 2 the host holds nothing that waits for E (end-date decision 1). The factory's nominal life grows by the shift, an upper bound on extra capital-time of shift / (33 × 144) in the designer's ladder of an active period of 30 days and a dying period of 3 [S 1242/1:872]: 3.2% at the floor, 4.3% at S_host = 72. The real cost is the vanished-host case: its members wait the shift longer for their payouts. If the shift comes out of the dying period instead, stragglers lose that much of their 3 renewal days. Placement must also fit `messages.md` record 24's bound and `terms.md`'s lifetime (`exit.md` 4.4a).
- **The sweep duty.** Every host `to_local` on any host commitment must be swept before L, however early it confirmed. The engine sweeps at c + W. **The exposure is correlated** (rev360b L4): a host forcing many stragglers at its deadline puts all their sweep deadlines in one S_host window, so one outage longer than the slack loses all of them. Rules: sweep at c + W; stagger forced commitments; extend TF-11's alert to the host's own unswept `to_local` count; **the sweep is a dated step that no monitor level defers and whose fee may rise to `to_local` − 330, signed live** (amendment 7, 3.1d); **pre-signed sweeps with two or more broadcasters of the host's own** (amendment 8, 3.1e).

**New attack surface** [R]:
- **A hostile member against an honest host.** The member cannot touch the host's sweep: it spends only `to_local` and has no output of the member's, so no pin and no cycling. It can stall the host's commitment, by replacement cycling through its key-path `to_remote` output (CN-D4 (a), today) or by pinning the P2A, as it can today against E (`spec/exit.md` 5.5). Amendment 10 takes CN-D4 (b), which removes the first route; the P2A remains. **LH-1 raises the stall's prize from a fee race at E + 1 to the whole `to_local`, won outright** past E − D_late. The host's defence, 5.4's climb, now runs under an operator budget with no default in the core (`gz_xc_budget_t`, D-rework260-2: "shares 0: no climb, the estimate only"). 3.1b quantifies it and proposes a bound (rev360a M-2).
- **A host slightly late through no fault** (a fee spike at its deadline):
  - c in (E − D_late − S_host, E − D_late − 1]: it has fewer than S_host blocks alone but still moves first;
  - c = E − D_late: a same-block race between its live sweep and the member's capped rungs;
  - c ≥ E − D_late + 1: it loses its whole `to_local` under (b), and also under (a), because the member moves first (3.2).
  The host's 5.4 climb with its own coins, S_host of margin and TF-11's alert are its defence. This is not "today's risk, earlier" (rev360a L-1): today a host that misses `host_force_by` in a spike still keeps G less a capped bid; under LH-1 it loses its whole `to_local`. The host can always buy its way out (a package of a few hundred vB against a stake up to the capacity), so the real requirement is a fee reserve and a climb budget (3.1b) covering every straggler whose deadline falls in the same spike. The designer places exactly this risk on the host: "LSPs are more capable of handling the risk inherent in onchain operation (varying feerates)" and "the burden of unilateral close is placed on LSPs" [S 1242/1:45-46]; he assumes the host "has large amounts of funds available onchain to pay for onchain fees" [S 1143/26:9].
- **A host whose sweep misses L** (an outage of at least S_host blocks after a punctual commitment): under (b) a hostile member can take the whole `to_local` at any fee. This is the case where (a) differs (3.2).

**Script, spec and test cost** [R]:
- One more leaf. Placed at depth 2 beside the revoke leaf, with the delay leaf kept at depth 1, **the honest host's sweep is unchanged in size**, and a penalty through the revoke leaf grows by 8 vB.
- A member late key per channel, sent at opening. It needs a record number, taken at build time under the numbers rule.
- The member checks the leaf on every host commitment it co-signs.
- A member-side signer purpose: the late-sweep rungs, D_late/k signatures per update, member only.
- One more tower blob per update, and **a fetch-by-hint request** in `watchtower.md` so that a restoring member can get the blob (and the encrypted point) back from a tower by the commitment's txid hint, with its own abuse limits (rev360a RL-2).
- Host engine: the deadline, the sweep duty, the never-deferred sweep (amendment 7) and the pre-signed delegated sweeps (amendment 8).
- Member wallet: the own-copy rules near E (amendment 9), the non-host tower gate (amendment 5), and the S_host checks (amendment 11).
- Specs: `channel.md` 4.3 (including CN-D4 (b), amendment 10) and 13.1, `exit.md` 4.4 and 4.4a, **`messages.md` record 24** (amendment 11; critic M-6), `watchtower.md`, `THREAT-MODEL-2.md` B-28; and the two unmerged notes that must change with it: FEE-TIMING's level-3 row (D-lh1study-8) and COVER-1.0's 0W.3 policy and 0W.5 line on LH-1 (D-lh1study-9). Vectors. Tests: section 6.
- **No numbers are taken here.** The late key's record, S_host's term and any new reason are numbered at build time under the numbers rule.

**Fit with the designer:** high, by pattern (2.2). Not by text (2.3).

#### 3.1a What the member must store, and the towers hold, to sweep (rev360a H-1)

**Round 0 claimed a member could sweep "with nothing but its seed". That is false.** To spend the late leaf the witness needs the control block, which carries the hash of the sibling branch: the delay leaf (`<local_delayedpubkey> … W CSV`) and the revoke leaf (`<local_delayedpubkey> OP_DROP <revocation_pubkey> OP_CHECKSIG`) [C: `spec/channel.md` 4.3]. Both keys are derived with the **host's per-commitment point** for that commitment (`channel.md` 3.1), and the host's per-commitment secrets are random, not derivable from anything the member holds. The output on chain shows only the tweaked key. So from the seed alone the member cannot build the leaf hashes, the control block or the sweep [R].

**What the member must hold, per channel:**
- from its seed: its late key (a hardened family like `revocation_basepoint`'s, so it is re-derivable);
- static, from opening (already in the channel backup): the host's `delayed_payment_basepoint` and the member's own `revocation_basepoint`, W, E, D_late and therefore L;
- **per update: the host's current `per_commitment_point`** (33 bytes), or equivalently the 32-byte sibling branch hash of the current host commitment's `to_local`. It must be in the member's channel backup **before** the member sends its partial signature for that commitment, since any update may be the last;
- the commitment itself is found on chain as the spend of the channel output.

**What each late-sweep tower blob holds:** the pre-signed rungs, complete transactions (so the tower needs no point to publish them), keyed by the host commitment's txid hint. For the member's own restore, the blob also carries the point encrypted to the member, so that a member with a seed and any one tower can rebuild a live sweep.

**Ordering** (rev360b L2, rev360a L-5): the member signs the rungs for host commitment n + 1, journals them and queues them for its towers **before it sends its partial signature on commitment n + 1**, and uploads them even if the update stalls. **Round 2 (critic M-4): at least one non-host tower must have acknowledged the blob before the member sends that partial signature** (round 1 required it only before the revocation of state n). Otherwise a host can take the partial signature, stall, and hold a complete commitment no tower can answer, and an away member whose only tower is the host's has no late-host protection at all. **With no non-host tower configured, the wallet shows "late-host protection off"** and goes on updating; it does not refuse payments for it. The cost is a tower round trip in each update's critical path (an acknowledgement, not a publish), and a non-host tower that is down makes the update wait for its acknowledgement up to a timeout, then marks protection off for that update.

**What this changes between (a) and (b).** Both need backup state per update: (b) one point, 33 bytes; (a) that point plus the host's D_late/k signatures on the rungs. **A seed-only restore sweeps under neither**: the wallet must alert ("late sweep impossible: no backup of the host's current point") and fall back to its towers. The real difference is the size of the per-update backup and that (b) needs nothing signed by the host.

#### 3.1b The hostile-member stall, quantified, and a bound (rev360a M-2)

**The attack.** From the host's start on its forced exit, the member keeps the host's commitment out of blocks, by cycling through its key-path `to_remote` (CN-D4) or the P2A, until c ≥ E − D_late + 1. It then takes the whole `to_local` through the late leaf. **The prize is up to capacity − b: 100,000 sat per T1 channel at b = 0, 400,000 for T1-4.**

**The window it must hold.** For a commitment-only path (n = 1) started at its deadline: A + S_host + 1 blocks, about 24 at the floor S_host = 17, 79 at 72, 151 at 144 [R].

**Its cost, by the host's budget** [R, from `spec/exit.md` 5.4's measured cost model: each stalled block costs the attacker about the honest child's fee plus 29 sat, and once the host is at its share, at least the share per block (5.4 rule 5)]:

| Host's budget on the commitment step | Attacker's cost per block | Over 24 blocks (S_host 17) | Over 79 blocks (S_host 72) | Against the prize |
|---|---|---|---|---|
| **Shares 0** (no climb, the estimate only; allowed today) | e + 29: about 48 sat at 0.11 sat/vB (e_floor 19), about 331 at 1 sat/vB (e = 302) | about 1,200 / 7,900 | about 3,800 / 26,100 | **Profitable**: up to 100,000 per channel |
| **25% / 90%** of a stake that includes `to_local` (S = 100,000) | climbs ×2 per block from e to the share in about 11 blocks (about 60,000 in all), then at least 25,000 per block, 90,000 in the last A/2 blocks | above 500,000 | far above | **Theft costs more than 5 × S** |
| Shares s, ceiling `max_sat` | about min(s·S, max_sat) per block once at the share | — | — | Theft costs at least S when (window − log2(s·S/e)) × min(s·S, max_sat) ≥ S |

**How small a bid already makes theft unprofitable** (critic L-3) [R]. Against a rational thief over the 79-block window at S_host 72, a per-block bid of about S / (window − climb blocks), roughly S / 68 or 1.5% of S, already makes the stall cost more than the prize. 25% / 90% is far above that; at the 24-block floor window the minimum is about S / 13.

**The rule (D-lh1study-7; round 2 makes it a rule, the critic's SAFE condition):**
1. **Under LH-1, the host's `to_local` MUST be in the stake of the forced exit's commitment step, dated E − D_late − 1** (the earliest date governs "late", 5.4).
2. **That step MUST NOT run at shares 0, at any monitor level.** The core's default for it is 25% / 90%. **The refusal test is the inequality**: an operator setting with (window − log2(s·S/e)) × min(s·S, `max_sat`) < S for the channel's own window (A + S_host + 1) is refused for LH-1 channels, with the reason shown. 25% / 90% stays the default because it is far above the test and covers a mis-estimated e; a host may choose lower shares that pass the test, to cut its reserve.
3. **The fee reserve** (5.4 rule 6) MUST cover, for the k stragglers whose windows overlap, **reserve ≥ Σ over those k of min(s_late × S_m, `max_sat`)**, which is k × min(0.9 × S, `max_sat`) at the default (5,760,000 sat for 64 stragglers of 100,000 in one window, 90,000 for one). Evicted bids cost the host nothing, so this is liquidity held, not money spent; only the bid that confirms is paid. A host that cannot hold it must stagger its forced exits so that fewer windows overlap, or choose lower shares that still pass the test (#367 omits this reserve; it is owed there).
4. **CN-D4 is decided now: (b)** (amendment 10, D-lh1study-12). The member's output on the host's commitment becomes `<key> CHECKSIGVERIFY 1 CSV` under the NUMS internal key, as the extension's script, with a receive-chain key and a scan that knows the script. Options: (a) keep the key-path `to_remote` (a standard gap-limit scan finds it; the member keeps a child slot on the host's commitment, a cycling route whose prize LH-1 raises to the whole `to_local`, up to about 400 times today's at an away member: 100,000 sat against about 240); (b) `1 CSV` (the member's output cannot be spent unconfirmed, so it has no child slot; one of the two stall routes is gone; the restore scan must derive the script, and `exit.md` open point 33 and CH-16 reopen). **Chosen: (b).** The budget floor prices the stall, but it depends on operator settings and on the climb engine being right; removing a route is structural and costs only a scan rule. The P2A route remains, TRUC-bounded and answered by the floor.

**Why not (a) as the bound.** D-towerfee-27 (a)'s co-signed capped sweep **does not bound this prize**: a stall that pushes c past E − D_late gives the member the first move in (a) as in (b), and its capped rungs then confirm with no competitor, so the member still takes `to_local` less a rung's fee (3.2). **Corrected in round 2 (critic M-3):** round 1 said that only a co-signed split returning part of `to_local` to the host caps the prize, "and it shrinks the late-host deterrent by the same share". That holds for the fixed share (c) (3.3), **not for a graduated split** (3.2b): its share s(λ) rises with lateness to 1 by the end date, so B-28's deterrent stays whole while a stall near the cliff wins only a small share. The graduated split is a trade, not strictly better than (b) (it needs the host's signatures and a ladder in two dimensions), so **the bound stays the climb budget**, and the graduated split is the fallback.

#### 3.1c The honest host's minimum cost: S_host derived (rev360b M3)

**What S_host buys.** With the commitment confirmed at c = E − D_late − S_host, the host's delay leaf opens at c + W and the late leaf at L + 1 = E + W − D_late, so the host's sweep has S_host blocks with no competitor. **Round 1 said "fee level is not its constraint (the sweep pays any fee from `to_local`); outage is". That was an assumption, not a rule** (critic H-1). It holds only under amendment 7: the sweep is never deferred and may pay up to `to_local` − 330. **Under that rule S_host is an outage buffer only, and the fee risk is carried by the host paying**, as the designer puts it (1242/1:46). For a host that caps its fee, no S_host works (3.1d). The 55-block slack is also shared: a commitment that confirms k blocks late leaves its sweep 55 − k.

**The floor**, by the same rule as `host_force_by` (`exit.md` 4.4: confirm within A, buried B deep before the competing claim opens, plus M_host): the sweep must confirm by L − (B − 1) − M_host after an allowance A from c + W, so c ≤ L − W − (B − 1) − A − M_host = E − D_late − 1 − (B − 1) − A − M_host. **S_host ≥ 1 + (B − 1) + A + M_host = 17 on signet** (B 3, A 6, M_host 8). Round 0's floor omitted the 1 of the tie (3.1).

**The table for the owner** [R; today the host's commitment must confirm by E − (B − 1) − M_host = E − 10]:

| D_late | S_host | Commitment deadline before E | Shift from today | Host's outage slack beyond the floor | Upper bound on extra ladder capital-time (30 + 3) | Vanished-host members' extra wait |
|---|---|---|---|---|---|---|
| 144 | **17 (floor)** | **161** | **151** (1.05 days) | 0 (M_safe's 6 only) | 3.2% | 151 blocks |
| 144 | **72 (proposed default)** | **216** | **206** (1.43 days) | 55 blocks (about 9 hours) | 4.3% | 206 blocks |
| 144 | 144 (round 0) | 288 | 278 (1.93 days) | 127 blocks (about 21 hours) | 5.9% | 278 blocks |
| 72 | 17 | 89 | 79 | 0 | 1.7% | 79 blocks |
| 72 | 72 | 144 | 134 | 55 blocks | 2.8% | 134 blocks |
| 72 | 144 | 216 | 206 | 127 blocks | 4.3% | 206 blocks |

**An honest host's loss in an outage longer than its slack is its whole `to_local`** on every commitment in that window (3.1, correlated).

**Recommended default: S_host = 72**, a lobby term with the 17-block floor enforced. Reason: 9 hours of slack covers a host-wide restart, failover and re-sync with margin, while the floor alone leaves only M_safe's 6 blocks against an outage that costs the whole `to_local`; 144 doubles the members' cost for outage tolerance a staffed host does not need. Revisit with signet's measure of host sweep latency (#310, MP-8) and after the delegated sweeps of 3.1e (which may let it drop). D_late stays 144 for now (amendment 3); at D_late = 72 the default costs 134 blocks.

**No earlier start for the host** (critic 2.1). With the shift absorbed in E's placement, E − E_wd = 28 + 206 = 234 at d = 2, so **E_wd = `host_force_by`**: the host has no discretionary start before its last one. Room for a longer slack at high monitor levels can only come out of stragglers' wind-down, which is why no "fee-aware" slack is offered (3.12).

**Record 24's bound (round 2, critic M-6; amendment 11).** Round 1 said the shift is absorbed "within record 24's bound". **It is not.** `messages.md` record 24's solo upper bound is E ≤ T + F + `lifetime_blocks` + `winddown_blocks` + (B − 1) + (D + 1)·A + M + 6, and its slack over the host's placement is only M − M_host + 6 = 12 blocks on signet. A placement grown by D_late + S_host − (B − 1) − M_host = 206 blocks fails reason 9, so **every member would refuse every proposal**. The fix:
- **The bound becomes** E ≤ T + F + `lifetime_blocks` + `winddown_blocks` + (D + 1)·A + D_late + S_host + (M − M_host) + 6, which is the old bound plus D_late + S_host − (B − 1) − M_host. S_host is read from the terms; D_late and M_host are `exit.md` 4.3's constants for the network (M_host 8 on signet), so the slack stays 12 blocks. The lower bound X is unchanged: it bounds the exit time, which LH-1 does not change.
- **The member checks S_host** against the floor 1 + (B − 1) + A + M_host at its own B and A, and against **a maximum of its own, default 144** (round 0's value, 21 hours of slack). Without a maximum a host could push E arbitrarily late within the bound. Either failed: reason 9.
- The same change is owed in `exit.md` 4.4a's placement line and in the host's rule H6.

#### 3.1d The host's sweep is never deferred, and what an honest host then loses, by fee regime and year (round 2, critic H-1)

**The gap.** Round 1 never made "the host's sweep is never deferred and may spend up to all of `to_local`" a rule, and [FT] 4.3's level-3 row has the host "defer its own sweeps". [FT]'s D-feetime-3 says to act at once with under 24 hours of slack, which covers the LH-1 sweep (55 blocks, about 9 hours), but the level-3 row does not repeat that limit.

**No S_host saves a host that caps its fee** [M; the critic's table, reproduced]. Take a host whose sweep pays at most X sat/vB. The share of start heights at which every block of the next N blocks stays above X (so the sweep misses its window):

| X (sat/vB) | 55-block slack: 2017–26 / 2019–26 / 2024–26 | N for a 1-in-1,000 miss: 2017–26 / 2019–26 / 2024–26 | N for a 1-in-10,000 miss |
|---|---|---|---|
| 50 (Normal preset) | 21.5% / 12.4% / 2.7% | 60,947 / 4,658 / 939 | 61,428 / 5,040 / 1,081 |
| 100 | 10.8% / 2.9% / 0.6% | 13,168 / 1,336 / 508 | 13,649 / 1,679 / 650 |
| 300 | 1.5% / 0.11% / 0.06% | 1,683 / 61 / 27 | 1,925 / 269 / 118 |
| 800 | 0.05% / 0 / 0.01% | 1 / 1 / 1 | 238 / 24 / 51 |

A 1-in-1,000 miss for a capped host needs 61 to 60,947 blocks of slack. S_host = 72 moves the 55-block column by under half a point. **So the fee risk cannot be bought with slack; it is carried by paying.**

**The rule (amendment 7, D-lh1study-8):**
1. **The host's `to_local` sweep is a dated step.** No monitor level defers it, and no nightly or weekly window ([FT] D-feetime-3) delays it. It is signed live, and its fee may rise to `to_local` − 330 sat.
2. **The forced exit's commitment step climbs under amendment 4's floor at every monitor level.**
3. **Which side changes: FEE-TIMING.** Its level-3 row becomes "defers its own sweeps **except LH-1 sweeps and any step with a deadline**", and its level-4 row's "any host-initiated close waits unless a deadline forces it" is read the same way. LH-1's side does not change, because a deferral of a dated step forfeits the whole `to_local`, and [FT]'s own D-feetime-3 already exempts work with under 24 hours of slack; the level-3 row only failed to repeat it. FEE-TIMING's levels 1 and 2 defer only optional work and need no change. This is a proposal to #368, recorded as D-lh1study-8; this branch does not edit #368.
4. **S_host is an outage buffer only** (3.1c).

**What an honest host then loses** [M]. A host whose sweep may spend up to V − 330 of a `to_local` worth V on a 146-vB sweep misses only when the market stays above (V − 330) / 146 sat/vB for the whole slack. **Missed sweeps (the whole V lost), share of start heights, 55-block slack:**

| Year | V = 15,000 (above 100 sat/vB) | V = 50,000 (above 340) | V = 100,000 (above 683) | For comparison: capped at 50 | capped at 300 |
|---|---|---|---|---|---|
| 2017 | 72.8% | 5.1% | 0.78% | 100% | 9.4% |
| 2018 | 8.5% | 3.5% | 0 | 12.1% | 4.6% |
| 2019 | 2.9% | 0 | 0 | 16.2% | 0 |
| 2020 | 6.0% | 0 | 0 | 28.1% | 0 |
| 2021 | 4.5% | 0 | 0 | 27.5% | 0 |
| 2022 | 0 | 0 | 0 | 0 | 0 |
| 2023 | 8.0% | 0.35% | 0 | 18.4% | 0.64% |
| 2024 | 1.8% | 0.19% | 0.02% | 8.0% | 0.19% |
| 2025 | 0 | 0 | 0 | 0 | 0 |
| 2026 | 0 | 0 | 0 | 0 | 0 |
| 2017–26 / 2019–26 / 2024–26 | 10.8% / 2.9% / 0.6% | 0.94% / 0.07% / 0.06% | 0.08% / 0 / 0.01% | 21.5% / 12.4% / 2.7% | 1.5% / 0.11% / 0.06% |

**The fee it pays instead**, in the regimes where it does sweep: the cheapest block of its 55-block window × 146 vB, which is what an engine bidding at the market pays at best [M]:

| Year | Median | 90th percentile | 99th percentile | Highest |
|---|---|---|---|---|
| 2017 | 19,418 | 42,632 | 95,192 | 136,072 |
| 2018 | 1,314 | 11,096 | 60,882 | 66,868 |
| 2019 | 2,628 | 9,198 | 18,542 | 23,798 |
| 2020 | 4,526 | 12,118 | 27,448 | 32,996 |
| 2021 | 2,044 | 12,118 | 27,302 | 35,624 |
| 2022 | 1,168 | 2,190 | 2,774 | 3,942 |
| 2023 | 2,336 | 12,702 | 38,690 | 63,656 |
| 2024 | 1,460 | 6,424 | 20,294 | 173,740 |
| 2025 | 292 | 438 | 876 | 1,898 |
| 2026 | 146 | 146 | 438 | 876 |

**In plain terms, by regime:**
- **Calm years (2022, 2025, 2026):** the honest host loses nothing it would not pay anyway: a sweep of 146 to 3,942 sat, and no miss for any V.
- **Ordinary busy years (2018 to 2021, 2023, 2024):** a median sweep of 1,300 to 4,500 sat and a 90th percentile of 6,400 to 12,700. A small `to_local` (15,000) is lost in 1.8% to 8.5% of windows, but most of it would have gone to fees anyway; 50,000 is lost in at most 3.5% (2018) and usually never; 100,000 in at most 0.02% (2024's halving block).
- **A 2017-like year:** median sweep 19,418 sat; 15,000 is lost in 73% of windows, 50,000 in 5.1%, 100,000 in 0.78%.
- **Against today:** today the same host waits a fee stretch out and sweeps later with no competitor, so these are costs LH-1 adds: the sweep's premium over a later, cheaper block, and the rare whole-V loss. With 17 blocks (the floor) instead of 55 the uncapped shares rise by at most 1.3 points (2017, V = 15,000) [M].
- A host with a capped policy instead loses 21.5% of its `to_local` windows since 2017 at a cap of 50: that is why amendment 7 is a rule.

**Who carries it.** The designer and the owner put this risk on the host (2.3 item 3). The study's point is that it is then carried **by paying**, never by deferring, and the tables are what paying costs.

#### 3.1e Host-side pre-signed sweeps (round 2, critic M-5; amendment 8)

**The remaining unfairness** is a host outage longer than the slack (55 blocks, about 9 hours at the default): one outage loses every `to_local` in that window (3.1, correlated). Cloud-wide outages longer than 9 hours have happened [U: public incident reports].

**The mitigation, free.** The host's delay-leaf sweep spends a known txid with nSequence W, so the host can **pre-sign a fee ladder of sweeps, paid from `to_local`, the moment it broadcasts each forced commitment**, and hand the ladder to **two or more independent broadcasters of its own** (the host's own towers). The same works for the CPFP child of the commitment step, pre-signed from fee coins the host sets aside.
- No protocol change and no member signature: the sweep pays only the host.
- "The host is up" becomes "any one broadcaster is up".
- **A pre-signed ladder needs no exception to owner decision 3** ("no multiple pre-signed rates"), which binds what members and the host co-sign; this is the host signing its own single-key spend.
- **The live sweep stays first**: the ladder is a fallback, and the engine replaces it with a live sweep at a higher fee whenever it is up (rule 1 of 3.1d).

**Rule:** a host-engine SHOULD, and a **MUST for LH-1 channels**: before its forced commitment is broadcast, the host has handed the sweep ladder (rungs up to `to_local` − 330) to at least two broadcasters, at least one outside its own failure domain.

**S_host re-derived.** With delegation, S_host has to cover the commitment's overrun (in a spike the commitment confirms k blocks late) plus the broadcasters' publish latency, not a host restart. The floor (17) already counts the sweep's allowance A, burial and margin. **The default stays 72** until signet measures the broadcasters' publish latency at c + W and an outage drill (MP-6, MP-8); if those show the sweep confirming within A of c + W with one broadcaster down, the default can drop toward 36 (a 170-block shift instead of 206). Members gain from a lower S_host and the host carries its risk, so S_host stays a host-chosen lobby term between the floor and the member's maximum (amendment 11).

### 3.2 LH-1 (a): the co-signed leaf with capped sweeps (D-towerfee-27 (a))

**Shape:** the leaf needs both the member's and the host's late keys, and the host co-signs the member's capped ladder with each commitment.

**Closes B-28: yes, as strongly as (b).** For c ≥ E − D_late + 1 the member moves first, and its rungs confirm with no competitor. The cap matters only when both leaves are open at once: a punctual commitment whose sweep missed L, or the tie at c = E − D_late. There a slow host can out-bid the top rung and keep about half [R]. **(a) does not soften the cliff, and it does not reduce a hostile member's stall prize** (3.1b). That corrects a reading of [TF] D-towerfee-27, which says (a) "leaves a late host about half its side": that holds only for a host whose commitment was on time and whose sweep was late.

- **Honest host's cost:** as (b), plus D_late/k host signatures per update, a host signer purpose and vectors.
- **New surface:** none beyond (b). The member's live sweep after a restore needs the host's current point, as in (b), plus the host's stored pre-signatures on the rungs (all in the member's backup; 3.1a).
- **Fit with the designer:** lower than (b). He uses whole-value forfeiture throughout (2.2).
- **When to prefer it:** round 1 said "if host operators find the full-loss exposure of an outage between c + W and L unacceptable". **Round 2: never.** The graduated split (3.2b) gives that host the same protection, also softens the cliff for a host a few blocks late, and shrinks the stall's prize, at the same signature cost (critic M-3). (a) is dominated and no longer kept on file.

**A hybrid, recorded and not taken** (rev360b L6): a co-signed capped leaf from L, plus a member-only leaf from L + X. A host whose sweep missed L gets about X blocks against a hostile member before the uncapped leaf opens. It costs (a)'s host signatures and a third leaf, and since neither (a) nor (b) sweeps from a seed alone (3.1a), it buys no restore property. Dominated by the graduated split (3.2b) for the host and by (b) for simplicity.

### 3.2b A graduated co-signed split: the fallback (new in round 2, critic M-3)

**Shape.**
- The late leaf is 2-of-2 (the member's and the host's late keys), with **no member-only path**.
- At each update the host and the member pre-sign a set of co-signed splits S_j, each with **nLockTime L + j − 1**, each paying the member a share s_j of `to_local` and the host 1 − s_j. **s_j rises with j and reaches 1 by j = D_late − m**, for a margin m of a few blocks. Each split also needs its fee rungs, so the set is a ladder in two dimensions: share by height, and fee.
- **Why absolute locks.** The member's window runs from L + 1 to c + W − 1; the host's delay leaf closes it at c + W. In that window the best split valid is S_λ, where λ = c − (E − D_late) is the commitment's lateness: later splits are not yet valid. So the member receives s(λ), and cannot pick a more favourable split. Relative locks could not do this: every split would be valid at once, and the member would take the best.

**Properties** [R]:
- **B-28 stays closed.** c ≥ E means λ ≥ D_late, so s = 1: a commitment published after the end date forfeits the whole `to_local`, as in (b).
- **The cliff is graduated.** A host slipping a few blocks past the hard deadline loses s(λ), not everything.
- **The stall's prize is small near the cliff.** To take the whole prize, a hostile member must stall the commitment to about E: roughly D_late + S_host = 216 more blocks against the budget floor, instead of 79.
- **A host whose sweep missed L** after a punctual commitment races only the splits valid then, which pay the member a share; it keeps the rest, as in (a).

**Costs:** (a)'s host signatures on every update (now D_late/k splits × the fee rungs per split), a host signer purpose, the larger member backup (the host's signatures as well as the point), and the members' checks of the share schedule. It also needs the same exception to owner decision 3 as (b)'s ladder.

**Assessment.** **Not strictly better than (b)**: it adds the host signatures, a two-way ladder and more backup, and (b) with amendments 4, 7 and 8 already makes the stall unprofitable and the sweep miss rare. **It dominates (a) on everything (a) was kept for**: the same protection for a punctual host whose sweep missed L, plus a softer cliff and a smaller stall prize, at the same signature cost. **So it replaces (a) as the fallback** (D-lh1study-11): take it if the owner or host operators reject (b)'s certain full loss for a host slightly past the deadline.

### 3.3 LH-1 (c): co-signed splits paying the host a fixed share (D-towerfee-27 (c))

It weakens B-28's deterrent by the host's share. A late host keeps that share for about 240 sat, so the deterrent shrinks by exactly what it keeps. It is dominated by the graduated split (3.2b), whose share reaches 1 by the end date and so keeps the full deterrent against a host published after E [R]. Not recommended.

### 3.4 A burn leaf instead of a member leaf: the designer's burn on `to_local`

The late leaf pays an `OP_RETURN`, co-signed in advance. **This is not new: it is his burn of 1143/16:255-290 applied to the host's `to_local`** (2.2, rev360a M-1).
- The host gains nothing by racing, so a rational host stops.
- A spiteful host is indifferent, and the member still gets only b if the host races.
- It removes a hostile member's reason to stall an honest host, but it needs the host's co-signature (as (a)), and it gives the member nothing.

Fit with the designer: his burn, strong. Dominated by (b) for the member and by the graduated split (3.2b) for the host [R]. Not recommended.

### 3.5 Alternative (i): an absolute timelock on the host's `to_local`

**Shape:** the delay leaf becomes `… W CSV` and `E + X CLTV`, so a late host gains nothing before the member's window closes.

**Does not close B-28.** The late commitment has already beaten the payout, so the member has b. The host still collects G, only later. It also locks **every honest host's** `to_local` until E + X, including on forced exits long before E and on any mid-life failure. That is a liquidity cost on the honest path, and no deterrent on the late one. Add a member branch in the window and it becomes LH-1 [R]. **Worst of the options.**

### 3.6 Alternative (ii): retiring the channel state before E

**Shape:** at a deadline before E the host revokes its last commitment, so any host commitment after it is a revoked one and the penalty takes it.

**Does not close B-28.**
- Revoking is the host's act. The late host is the one that does not act, so it simply keeps its current commitment unrevoked [R].
- Made mandatory by protocol, an honest host that revokes keeps no unilateral exit. It must then get a cooperative close from a member who may be offline or hostile, or lose its side at E. That gives a hostile member a hold-up over the host.
- If instead the retirement exchanges the commitment for a co-signed split, that split is one more transaction valid after E: the same race.

What survives of the idea is the cooperative close or rotation before E, which already exists (`close.md`; E-1, E-3) and needs the member online. **If the host refuses,** nothing changes: the payouts at E apply, and B-28 is the case where the host then races them. **(ii) is LH-1 without its automation.** LH-1 is exactly a time-locked revocation of every host commitment at L [R].

### 3.7 Alternative (iii): payouts that do not conflict with the host's commitment

- **A separate end-date bond output** (host-funded, member from E). It needs a host path to return the bond to a punctual host. No script can make that path stop at E, so the bond has the same race, unless the host's path sits behind a relative delay and the member's at an absolute height: LH-1 again, on a fixed amount that cannot track b. It also costs the host up to a whole channel's capacity in extra capital [R]. **Rejected.**

- **A host-close kickoff, K_h (new here; ranked fifth: it does not close B-28, rev360b H1).**
  - **Shape.** The host's commitment no longer spends the channel output directly. It spends the output of a co-signed one-input, one-output kickoff K_h, with nSequence = CSV_k on the commitment's input (BIP 68 enforces this on the key path because the member checks the field before co-signing). K_h's output carries its own end-date payout to the member at lock time E, signed once at setup. The member's own commitment still spends the channel output directly.
  - **What a careless late host gets.** If K_h confirms at c_k ≥ E − CSV_k, the payout on K_h's output is valid before the host's commitment can spend it, so the member has a head start of CSV_k blocks and receives the channel's capacity.
  - **What a deliberate late host does: closes nothing** (rev360b H1). The head start runs from K_h's confirmation, but the race that matters is the commitment's against K_h's payout. A host confirms K_h at any c_k < E − CSV_k (about 125 vB, cheap) and withholds its commitment. The commitment becomes valid at c_k + CSV_k < E and stays valid for good. From E + 1 K_h's payout and the commitment are both valid and conflict: **exactly B-28, one level down.** LH-1 has no such hole because its late leaf sits on the commitment's own output, so its head start is counted from the commitment's confirmation.
  - **Closing that hole** needs a member path on K_h's output behind a relative delay against the commitment's spend, or a late leaf on the commitment: LH-1 again. **So K_h is dominated by LH-1**, and its round-0 deadline comparison (about 150 blocks against 288) is withdrawn: it compared a mechanism that closes B-28 with one that does not.
  - **New surface.**
    - A host that publishes K_h and withholds the commitment holds the channel output for at least CSV_k blocks. A payment released to the host is then stuck off chain for that time. Under the host-goes-first claim design (`CLAIM-SAFETY.md`) the member does not race on chain anyway, but `go_on_chain_by` and the claim window D must absorb CSV_k (needs analysis).
    - To keep a member close after a host's K_h, the member needs a second version of its own commitment spending K_h's output. That doubles the co-signed commitments and HTLC signatures per update, or the member accepts the hold until the host's commitment or E.
    - This re-adds a per-member level the solo tree just removed (`SOLO-TREE.md`).
  - **Script, spec and test cost:** high. Tree shape, C8 payouts row, CN-1b nSequence, the claim windows, vectors and HH-7.
  - **Fit with the designer:** his kickoff and state layering [S 1242/1:662-692], with a payout on a kickoff output as in our KP deviation (`exit.md` 3.1 records the kickoff payout as departing from 1242/1:692, which says kickoff outputs need no timeout branch; rev360a L-4). His own CLTV-to-CSV variant on a kickoff-like output for Spilman is 1242/1:465.
  - **Not a fallback.** Dropped from "keep on file" (D-lh1study-6).

- **A relative lock on the host's commitment counted from the member's last tree step (recorded and rejected;** rev360a L-7**).** nSequence CSV_k on every host commitment's input, so a commitment cannot confirm until CSV_k blocks after the tree transaction it spends. It is K_h without the extra transaction: no new transaction and no second commitment. It closes B-28 only when the tree step is also late; a host that confirms the tree step on time and its commitment after E defeats it, as with K_h. **Rejected.**

### 3.8 Alternative (iv): relying on penalties, or on towers' money

- **Penalties:** only a revoked commitment can be penalised, and the late host's is current (1.4). Rejected.
- **Towers' money:** a cap K below G only raises the host's price to K. A pool of G per member is exposed to a griefer who burns it at no cost [TF 1.4]. **Mitigation only.**

### 3.9 His burn applied to the channel payout: a member-signed bump ladder on the payout's own output, up to G (ranked third; (iv-s), rejected by the owner on 2026-12-17)

**Not new** (rev360a M-1, rev360b M2). It is the designer's whole-value fee, the burn against the state transaction (1143/16:259-283, 2.2), applied to the channel payout: a pre-signed fee up to the host's share, so that replacing the payout costs the host more than it gains. It is also his "to any level" (1143/26:16), automated. **The payout's own output already holds exactly G's worth to bid with.** No float is needed.

**The owner has already decided against its 25% form.** `spec/exit.md` 6.4a rule (iv), decided on 2026-12-17 (D-solospec-4): the automatic limit "is **never raised by the host's share** … that is (iv-s), not chosen". `docs/notes/solo-leaf.md` (iv-s) gives the reason: a free decoy can make the wallet burn the host's share. 3.9 is (iv-s) without the 25% bound, pre-signed and handed to towers. **Reopening it needs the owner.**

**Shape.**
- At each update the member signs a short ladder of children spending its own output on the channel payout. The payout pays the member's BIP 86 payout script (`exit.md` 3.4), so the member can sign them. The top rung's fee is G − ε, where G = payout − b is the current host share.
- The member hands the ladder to towers. A tower publishes rungs **only against a competitor**: the host's commitment seen in at least two servers' mempools, never against an **occupant** on the payout's P2A. Fired against an occupant, any third party could make it burn up to G: the decoy case the owner weighed. Sibling eviction through the payout's single TRUC child slot ends a pin.

**What it does.**
- A rational late host would have to pay more than G to win, so it stops. The member gets the payout less the rung that confirmed.
- A griefing host bids to G − ε, and the top rung pays G − ε to miners. The member is then left with about b: no worse than losing, but the deterrent costs the host nothing.

**Cost.**
- No script change.
- It breaks owner decision 3, "no multiple pre-signed rates", unless that decision gets an exception like the penalty ladders' (Q18 (a)).
- Rule (iv)'s 25% cap must be lifted for this ladder. It is the host's share being spent, never b, so it is justified, but it is the owner's call.
- One blob per update.
- Signer policy: never a rung above payout − b.

**Ranked below the graduated split** (3.2b) because a griefer can make it burn G, and LH-1 never lets anyone burn the member's windfall against its will. **Ranked above towers' money and K_h** because, unlike them, it does stop a rational late host, needs no float, and its bound is G itself. **Not kept on file**: it stays rejected unless the owner reopens (iv-s). Note that LH-1's own pre-signed late ladder needs the same kind of exception to owner decision 3 (amendment 2 cites Q18 (a)); the table in 3.12 charges both.

### 3.10 Alternative (v): what upstream does

[C-up] #508: the member's payout package with a child "that pays enough to replace that spend", from the member's coin. That is money, and only for a member with a coin. #487: unrelated to the channel layer. Nothing to adopt. [TF] 10.2's draft upstream issue should carry this study's finding: LH-1 (b), and that 1242/1:441 is an assertion with no mechanism behind it.

### 3.11 Alternative (vi): the literature, without consensus changes

- **eltoo / LN-Symmetry:** needs ANYPREVOUT. Its updates are ordered by state number, not by an end date, so even with the soft fork it does not express "late is forfeit" without an extra CLTV branch. Excluded by the designer's rule against consensus changes [S 1242/1:14].
- **Ark expiry:** the server sweeps expired VTXOs, the timeout default the inversion reverses. Users must refresh before expiry. Ark has no late-server case because the server is the one favoured at expiry [U: `SOURCES.md` 2.4, Arkade and Second docs read 2026-12-07]. Nothing to borrow.
- **Spilman channels:** the payee must close before the payer's nLockTime refund. A late payee races the refund, and the standard answer is discipline only. This is the same race, unsolved [R]. The designer's variant puts the refund's lock as a CSV on the output of a kickoff-like transaction (1242/1:465), which has K_h's hole above.
- **DLC refund transactions:** the CETs stay valid after the refund's lock time, and the race is accepted [U].
- **Lightning HTLCs:** `cltv_expiry_delta` and the second-stage CSV give the claimant a head start. That is the same head-start principle LH-1 uses [R].

**None offers a consensus-free mechanism other than the designer's two patterns** (2.2): **the head start** (a relative delay on the host's path against an absolute height on the member's: LH-1) **or the whole-value fee** (a pre-signed spend whose fee is everything the host would gain: 3.4 and 3.9). The head start pays the member; the whole-value fee pays miners and can be griefed.

### 3.12 The ranking, with the reasons in one line each

| Rank | Option | Closes B-28? | Honest host's cost | Main risk | Fit |
|---|---|---|---|---|---|
| 1 | LH-1 (b) with amendments 1 to 11 | Yes, for the host's commitment in every ordering (4.11); the member's own copy by amendment 9's rules; a withheld co-signed close is a residual | Commitment deadline 161 blocks before E at the floor (151 earlier than today), 216 at the proposed S_host 72; a sweep never deferred, paying up to `to_local` − 330 (3.1d: median 146 to 4,526 sat a year, 19,418 in 2017); pre-signed delegated sweeps; the fee reserve of 3.1b; a pre-signed late ladder (Q18 (a)-type exception to decision 3) | Whole `to_local` after an outage past the slack and every broadcaster, a market above (V − 330)/146 for the whole slack (0.08% of windows since 2017 at V = 100,000), or a commitment after E − D_late; a stall's prize is the whole `to_local`, priced by the floor rule (3.1b) | His head start and his allocation of risk; stricter than his text in three ways (2.3) |
| 2 | Graduated co-signed split (3.2b), the fallback | Yes, as (b) (s = 1 from E) | (b) + host signatures per update (splits × fee rungs) and in the member's backup | A share s(λ) lost a few blocks past the deadline instead of all; the stall's full prize needs a stall to about E | Softer than his texts |
| 3 | His burn on the payout: own-output ladder to G (3.9) | Rational host only | None | A griefer burns G; it is (iv-s), **rejected by the owner on 2026-12-17**; breaks decision 3 | His burn (whole-value fee) |
| 4 | Capped tower | Up to the cap | None | Float and griefing ([TF] 5) | Not his |
| 5 | K_h (3.7) | **No**: an early K_h, then a late commitment | One more transaction per forced exit | Reopens B-28 one level down; a tree change | His kickoff layering, with our KP deviation |
| 6 | Status quo, rule (iv) | No (away members); up to 25% (awake ones) | None | Deterrent gone | Departs from 1143/26:16 |
| 7 | Retirement (ii) | No | Hold-up by the member | Unenforceable on the late host | — |
| 8 | Absolute timelock (i) | No | Every `to_local` locked past E | Liquidity on the honest path | — |
| 9 | Literature | No consensus-free mechanism beyond his two patterns | — | — | — |
| — | Dominated: **(a) co-signed capped leaf** (3.2; by the graduated split, round 2); (c) fixed-share split (3.3); burn leaf (3.4, his burn); hybrid leaf (3.2); nSequence lock from the tree step (3.7); **a longer or fee-aware slack** (E_wd = `host_force_by` leaves no room for an earlier start, and no slack covers a capped fee policy: 3.1c, 3.1d); a bond (3.7) | (a), (c), burn leaf: yes, weaker; nSequence lock, bond: no; slack: not a mechanism | — | — | — |

---

## 4. The obvious checks

### 4.1 An honest host in a fee spike at E

- **At E itself:** no effect. Under LH-1 the honest host's commitment is confirmed by E − D_late − S_host, 161 to 216 blocks before E (3.1c). Its sweep needs only block space: the host signs it live, at any rate, with the fee taken from `to_local` and no competitor before L, **provided nothing defers it** (amendment 7). A spike at E does not touch it [R].
- **A spike between c + W and L:** the sweep pays the market, up to `to_local` − 330. 3.1d gives what that costs by year, and how rarely it misses.
- **A spike at the host's deadline, E − 216 or so:** not today's risk made earlier (rev360a L-1). Today a host that misses `host_force_by` keeps G less a capped bid; under LH-1 it loses its whole `to_local`. The host climbs with its own coins (5.4) under a budget with a floor (3.1b), from a fee reserve covering every straggler due in the same spike, and S_host is the buffer before the hard deadline E − D_late − 1.
- **A host commitment confirmed at E − D_late** races the member's rungs in the same block; **one confirmed after E − D_late** races the rungs valid at that height and, unless it out-bids them, loses its whole `to_local` in (a) and (b) alike (3.1, L-1; 3.2), or the share s(λ) under the graduated split (3.2b). That is the deadline made hard. Today the same host would merely face a bid-able race at E + 1.
- **The sweep can be uneconomic** only for a tiny `to_local`: about 146 vB at the spike's rate. Then little is at stake.

### 4.2 Window D, the claim ladder and the no-refusals package

- LH-1 touches only `to_local`. Payment outputs on a host commitment, late or not, keep `CLAIM-SAFETY.md`'s host-goes-first rules (D on the host's HTLC-timeout, the claim ladder sealed to two towers). Its "no refusals for large payments" (`CLAIM-SAFETY.md` 4.2) is unchanged [R].
- **One interaction:** `host_stop_credit(m)` moves with `host_force_by(m)` (`exit.md` 4.4), so the last payment to an unmoved member comes the shift earlier (151 to 206 blocks, 3.1c), unless E's placement absorbs it (amendment 1).
- **LH-1 helps window D** (rev360a L-6). `CLAIM-SAFETY.md` 4.2's RC3-L3 says the host's choice of moment extends past E while the payouts wait. Under LH-1 a host commitment confirmed after E − D_late − 1 costs the host its `to_local`, so that extension now has a price. Whether 4.2's window can be re-bounded is CLAIM-SAFETY's owner's call; not changed here.
- **A late commitment's payment outputs are not covered by the late leaf** (rev360b L5). The host's HTLC-timeout outputs keep the host's delay W. The member's own claims are unchanged: under the no-refusals package, payments above p_min are protected by the claim's burn, not counted in `UNPROTECTED_MAX`. But **in-flight host-offered value is outside the late-leaf penalty**: a host-offered payment the member does not claim times out to the host through a second-stage output with no late leaf. A late leaf on second-stage HTLC-timeout outputs is possible but not taken: it adds a leaf and a pre-signed sweep per payment per update, for value already bounded by `host_stop_credit` (no new payment after it). **Whether every payment admitted before `host_stop_credit` has an expiry before E: no** (critic L-5). With the 342-block route-hint delta, a payment admitted at `host_stop_credit` (E − 240 at d = 2) can expire about E + 100. It is harmless here: on a punctual host's commitment the member claims at conf + D, as `CLAIM-SAFETY.md` sets.

### 4.3 Design 2's spare (D-towerfee-16)

**In the solo tree there is no spare** [C: `spec/exit.md` 3.1a: "There is no leaf kickoff, leaf transaction, spare …, and no output any party can spend alone"]. Every new design-2 factory is a solo tree, so **D-towerfee-16 applies only to saved leaf-pair factories (MT-78).**

**In a saved leaf-pair factory the spare already has a head start like LH-1's** [C: `spec/exit.md` 3.1 table; R]. The host's only lone spend of the spare is its 144-block relative delay from the leaf transaction's confirmation (S_spare), and the spare payout is valid from E + 1. A late host must first beat the kickoff payout (101,056 in T1-4) with its leaf transaction at the leaf kickoff's output. If its leaf transaction confirms at c_leaf ≥ E, the spare payout has c_leaf + S_spare − E − 1 ≥ 143 blocks alone. **That is the same head start, from the designer's own `or(L&CSV)`** (2.2), **with one difference** (rev360b L1): the spare payout is a v3 transaction with a 240-sat P2A, while LH-1's sweep is anchorless. In its window the host can pin the spare payout's anchor (B-10) and then take the spare through its CSV path.

The only gap is a leaf transaction confirmed in (E − S_spare, E): a host late against its own `host_spare_by`, which leaves the member a shorter window. The amount at stake, pinned or not, is the spare: **546 sat at its payout under rule 1** [C: `KNOWLEDGE-BASE.md` 9 row O5], beside the per-step surplus the leaf transaction's race against the kickoff payout already loses (101,056 against 100,546: about 510 sat in T1-4; rev360a Nit-5). Under rule 0 it would be a whole channel copy (100,000 in T1), so any saved rule-0 design-2 factory holding a balance should be retired before LH-1 is relied on [U: whether any such factory is live].

**What to do about the spare:** no new mechanism.
- Towers must hold and publish the spare payout (a 2.6 payout blob) at E + 1 as they do the channel's.
- The 546-sat residual under rule 1 (pinnable, plus the 510-sat step surplus) is an economic floor.
- D-towerfee-16 can be closed on that basis **for solo trees and rule-1 saved factories only**. It stays open for rule-0 saved factories until the inventory is checked (D-lh1study-4).

### 4.4 Renewal and laddering

LH-1 is inert for every member who renews: cooperative moves, closes and rotation closes publish no commitment. It binds only forced exits of stragglers. The effect on overlap is in 3.1 and 3.1c: at most 3.2% (floor) to 4.3% (S_host 72) more factory-time in the designer's ladder, an upper bound the honest path does not pay, if placement absorbs the shift. Otherwise stragglers lose about 1 to 1.4 of the 3 dying-period days [R; S 1242/1:872].

### 4.5 Towers: who publishes the late sweep

- **Any tower** holding the member's blob for the current commitment publishes at L + 1 (or once the commitment is seen confirmed, whichever is later). The sweep is anchorless and needs no money [TF 1.4].
- **A tower run by the host will not.** As with penalties, the member needs one tower that is not the host's. This is stated here as a requirement for late-sweep blobs (rev360a Nit-2: D-claimsafe-27 is about the online witness, not towers; `watchtower.md` must carry the rule).
- **Round 2: a gate, not a wish** (critic M-4; amendment 5, D-lh1study-14). If a member's only tower is the host's, (b) leaves B-28 open for exactly the away members it was built for. So: the partial signature goes only after a non-host tower's acknowledgement (3.1a), and with none configured the wallet shows **"late-host protection off"**. The owner's Q16 (a) ships "a default watchtower"; who runs it is not stated in the documents read [U]. **If the default tower is the host's, every member with defaults has protection off**, so the default tower must be run by someone other than the host, or the onboarding must ask for one. This is part of the A6 question (section 9).
- **Fetch-by-hint** (rev360a RL-2): a restoring member gets the blob back from a tower by the commitment's txid hint; a new `watchtower.md` request with its own abuse limits.
- **Blob load:** one more blob per update, keyed by the current commitment's txid, carrying the rungs and the host's current point encrypted to the member (3.1a).
- **Privacy:** the same as penalty blobs. The txid hint reveals nothing until the commitment confirms.

### 4.6 The member who is offline

- **Covered if a non-host tower holds the blob** for its last update before going away. The ordering rule of 3.1a applies: rungs queued, and a non-host tower's acknowledgement received, before the partial signature (round 2).
- **After a lost device,** a returning member can sign the sweep live under (b) only with the host's current point, from its channel backup or a tower blob (3.1a), while inside its window, or later in a race once the host's delay leaf opens. **From its seed alone it cannot**; the wallet alerts.
- Under (a) or the graduated split it also needs the host's stored signatures from its backup.

### 4.7 A hostile member against an honest host

Covered in 3.1 and 3.1b. It cannot touch the sweep. It can stall the commitment as today, against 5.4's climb and the S_host buffer. The prize for a stall past E − D_late is the whole `to_local`, so the stall is profitable against a host at climb budget 0 (about 1,200 to 26,100 sat against up to 100,000) and costs more than 5 × S at 25% / 90%. Hence the budget floor, now a rule (D-lh1study-7), CN-D4 (b), which removes the `to_remote` route (D-lh1study-12), and HH-7's stall cases (LS-3). **The critic's check** [R]: a colluding pool with hashrate share h gets back h of the fees, so at 25% / 90% it needs h > 0.8 for theft to pay, and censoring 79 blocks needs a majority. Going silent at the right moment gains nothing beyond the stall: requests after `host_force_by` start nothing (H6), and 4.9's abandoned-broadcast rule covers rebroadcasts.

### 4.8 The host that answers a `close_request` late

[TF] 1.4 already forbids publishing after E − D_late − S_host in answer to a `close_request` (`channel.md` 13.1); from then on the payouts are the exit. `close_ask_by` moves with `host_force_by` (`exit.md` 4.4). Agreed [R].

### 4.9 Can a member publish the host's commitment itself?

**No.** The member gives only its partial signature for the host's commitment; the host aggregates it. So a hostile member cannot publish a host commitment just after E − D_late to trigger the late leaf. The only way is to rebroadcast a commitment the host itself broadcast and then abandoned (for example, replaced by a cooperative close that never confirmed).
- **Rule:** once the host broadcasts its commitment, it sees it confirmed before E − D_late − 1, or makes sure a conflicting spend (the cooperative close) confirms first.
- **Engine requirement:** an engine that abandons a broadcast commitment must keep watching it.
[R; U: the exact message flow of the host's commitment signatures in `channel.md`.]

**Residual: a withheld co-signed close or rotation tier 2** (critic L-4; `close.md` T-CL-6, D3). A host holding all partial signatures of a cooperative close or of a rotation's tier 2 that never confirmed can publish it after E and keep G. It is another transaction valid after E with no late leaf. The members consented to b in it, so it is a residual of the penalty G, never a loss of b. **Mitigation, not a close:** the member's wallet treats an unconfirmed close or tier 2 it signed as pending; from `host_force_by(m)` it warns the person, and it bumps the close from its coin where the close has an output the member can spend [U: the close's fee outputs, `close.md`]. Not closed by this study; listed in 4.11 and for the owner.

### 4.9b The member's own copy near E (round 2, critic M-1; amendment 9)

**The route.** On the member's own commitment the host's `to_remote` is `<host payment_basepoint> CHECKSIGVERIFY 1 CSV` (`channel.md` 4.3), with no late leaf. Suppose the member broadcast its copy before E and the copy did not confirm: [CV]'s default policy publishes it when fees are calm (D-cover10-39), and a fee rise can follow. After E the host holds that fully signed copy and can have a pool mine it out of band. The copy beats the channel payout, and the host keeps its balance on `to_remote` with no late-leaf exposure. The member-keyed anchor stops only an in-mempool child (`channel.md` 4.4).

**The unfair half.** Near E a member waiting on a pending payment is better off waiting: if the host is late, the payout pays the whole `channel_sat`, payment included (end-date decision 1), or (b) pays b plus `to_local`. [CV] 0W.3 has no row for the period after `host_force_by(m)`. So a host that withholds a payment near its own deadline can get the member to exit by itself, at the member's cost, and skip both its forcing fees and the LH-1 cliff.

**Two ways to close it, and the choice** [R]:
- **(i) Extend the late leaf to the member's copy.** The host's `to_remote` on the member's copy would need a relative delay W_r and a member late leaf at an absolute height L_r. The member moves first only for copies confirmed after L_r + 1 − W_r. **The member chooses when its own copy is broadcast**, so a cliff before E is a weapon for a hostile member: it publishes its copy at E − 100 and takes the host's balance. Putting the cliff at E removes the weapon but gives the member a head start of only c − E blocks (3 blocks for a copy mined at E + 3), which a host out-bids. And every honest host would wait W_r for its balance on every member-initiated close (1 block today). **Rejected.**
- **(ii) Rules in the member's wallet, which the member enforces on itself.** Chosen (D-lh1study-9):
  1. **From `host_force_by(m)`, the wallet's policy never publishes the member's own copy by itself.** [CV] 0W.3 gains that row. "Leave now" stays available (the person's exit is never removed), but its screen reads "Leave now and give up the end-date payout of X sat?", with consent per use, where X is the payout less what the copy pays the member.
  2. **An own copy that is broadcast but unconfirmed** at E − D_late − S_host is bumped through the member's own anchor from the member's coin, if it has one, so that it confirms before E; otherwise the person is warned ("your exit may let the host keep X sat after the end date").
  3. **After E the wallet never broadcasts its own copy**: the payout is always better, and the wallet broadcasts the payout and bids on its own output as today (rule (iv)).
  4. A restored wallet never broadcasts a copy from before the restore (CN-9; [CV] 0W.4), so restores add nothing here.
  5. [CV] 0W.5's line "LH-1 … Independent … the member's copy is untouched" changes to name this interaction; the change is [CV]'s to make (D-lh1study-9).

**Residuals** [R]:
- A coinless member whose copy was broadcast in calm before `host_force_by(m)` and then stuck through a fee rise lasting to E: the host can mine the copy after E. The member's payout still bids on its own output up to rule (iv)'s limit, so this residual is B-28's status quo on a narrow route (a copy broadcast, then about 234 blocks of fees above its rate). Not measured here: MP-4.
- A person who chooses "leave now" after `host_force_by(m)` gives up the payout by consent, having been told the amount.

### 4.10 What changes in the two unmerged notes

| Note | Its text now | The change this study asks | Row |
|---|---|---|---|
| [FT] 4.3, level 3 | "defers its own sweeps" | "defers its own sweeps **except LH-1 sweeps and any step with a deadline**"; level 4's "any host-initiated close waits unless a deadline forces it" read the same way | D-lh1study-8 |
| [FT] D-feetime-3 | routine actions with slack in the nightly window, at once under 24 hours of slack | the LH-1 sweep and the forced commitment are never routine work, whatever their slack | D-lh1study-8 |
| [CV] 0W.3 | calm leaves by default; no row after `host_force_by(m)` | from `host_force_by(m)`, no own copy unasked; "leave now" shows the payout given up; a pending own copy bumped from coin or warned | D-lh1study-9 |
| [CV] 0W.5 | "LH-1 … Independent … the member's copy is untouched" | names 4.9b's interaction | D-lh1study-9 |
| [CV] 0W.4 | worst-case delay "about 4,750 to 4,950 blocks" | grows by the shift (206 blocks at the default), since E moves later relative to E_wd (critic L-5) | — (a figure) |

### 4.11 Every ordering, again (round 2)

Signet constants (B 3, A 6, M_host 8, D_late 144, S_host 72): today's target E − 10; LH-1's target E − 216; hard deadline E − 145. Amendments are those of section 5.

| # | Ordering | Who wins | What the member gets | Closed? |
|---|---|---|---|---|
| 1 | Host commitment confirmed at c ≤ E − 216 | The host moves first with ≥ S_host blocks; its sweep is never deferred (7) and pre-signed to its broadcasters (8) | b | Yes (the honest path) |
| 2 | E − 216 < c ≤ E − 145 | The host moves first with E − 144 − c blocks; a reorg within B is covered by the floor's (B − 1) | b | Yes |
| 3 | c = E − 144 (the tie) | A same-block race: the host wins only by out-bidding the valid rungs | b, or b + `to_local` less a rung | Yes (a race, by design) |
| 4 | E − 143 ≤ c < E | The member's leaf opens first. An online member signing live wins; with towers only, a race against the rungs valid at that height (L-1) | b + `to_local` less a rung, or b if the host out-bids the valid rungs | Yes (a graduated race) |
| 5 | **c ≥ E (B-28)** | Every rung valid within the member's ≥ D_late window; the last rung (V − 330) leaves an out-bidding host nothing | b + `to_local` less a rung | **Yes**, given a non-host tower's blob (5) or the member online with the host's point (3.1a); otherwise "protection off" is shown |
| 6 | A stall by the member pushing c past E − 145 | The floor rule (4) makes the stall cost more than the prize; CN-D4 (b) (10) removes the `to_remote` route; the P2A remains | b (the stall fails) | Yes, under the rule |
| 7 | Reorg of up to B − 1 blocks at the cliff | The floor counts (B − 1); MP-2 measures it | as 2 to 4 | Yes |
| 8 | A revoked host commitment | The penalty | everything | Yes (unaffected) |
| 9 | Member offline, a non-host tower holds the blob | The tower publishes from L + 1 | as 4 and 5 | Yes |
| 10 | Member offline, no non-host tower | Wins only if it returns within its window with its backup's point; otherwise the host sweeps at c + W | b at least | **No**: "protection off" shown (5) |
| 11 | Member restores with its backup or a tower's blob | Signs live with the host's point (3.1a; fetch-by-hint) | as 4 and 5 | Yes |
| 12 | Member restores from its seed only | Cannot build the control block; alerts | b | No (alerted) |
| 13 | **The member's own copy broadcast before `host_force_by(m)`, unconfirmed at E** | Amendment 9: bumped from the member's coin before E, or the person warned; after E the payout bids on its own output | the payout, or (coinless, fees high to E) its copy's amounts | **Closed for a member with a coin**; residual for a coinless one (4.9b, MP-4) |
| 14 | The member's own copy after `host_force_by(m)` | Never by the policy; "leave now" only with the payout-given-up consent | its copy's amounts, by consent | Yes (by consent) |
| 15 | The member's own copy after E | Never: the wallet uses the payout | the payout | Yes |
| 16 | A withheld co-signed close or rotation tier 2 published after E | The host, if it confirms first | b, as consented | **No: residual** (L-4, 4.9) |
| 17 | The host rebroadcasting an abandoned commitment | 4.9's rule and engine requirement; LS-7 | as 1 to 5 | Yes |
| 18 | The spare (saved leaf-pair factories) | S_spare's head start; pinnable | the spare less 546 sat at worst (rule 1) | Solo and rule 1: yes; rule 0: open (4.3) |

---

## 5. Recommendation

**Adopt LH-1 (b), the member-only late leaf, only with all eleven amendments** (round 2: amendments 7 to 11 are new, and 1, 4 and 5 changed). Without amendment 7 it is unfair to an honest host (3.1d); without 9 it is not closed for the member's own copy (4.9b); without 11 every member refuses every proposal (3.1c). If the owner does not want all eleven, the answer is the fallback (3.2b) or the status quo, not (b) alone.

1. **Price the deadline honestly, and choose where it falls.**
   - The rule is the **hard deadline E − D_late − 1** for the confirmation of any host commitment (at E − D_late a same-block race; after it, the member moves first).
   - **S_host is the host's own buffer before it:** a lobby term with an enforced **floor of 1 + (B − 1) + A + M_host = 17 blocks on signet** and a **proposed default of 72** (3.1c), so that members compute `host_force_by` and `host_stop_credit` from it.
   - **E's placement absorbs the shift** (`exit.md` 4.4 and 4.4a: E − E_wd gains D_late + S_host − (B − 1) − M_host), with record 24's bound changed to match (amendment 11) and within `terms.md`'s lifetime, so neither the dying period nor members' payments shrink, and the honest host's own exits happen when they do today.
   - The cost at the default: a vanished host's members wait 206 blocks (1.43 days) more for their payouts; at most 4.3% more ladder factory-time, an upper bound the honest path does not pay. At the floor: 151 blocks, 3.2%.
2. **The last rung of the pre-signed late sweep may take up to the swept value less 330 sat.** The earlier rungs keep [TF]'s half-value step. The swept value is the late host's penalty, never the member's balance. It brings the wait-out floor down from about 53,000 to 26,900 sat at the 90th percentile (3.1). **Its cost** (rev360b L3): pre-signed rungs cannot tell a late commitment from a punctual one whose sweep missed L, so the same last rung also fires against a slow honest host, which must then pay nearly all of `to_local` to win instead of about half. A trade for the owner, not a free gain. It extends the owner's penalty-rung exception (Q18 (a)) to decision 3.
3. **D_late = 144 stays**, pending #310's signet data ([TF] D-towerfee-24). D_late protects only the penalty, never b, so it may later shrink to 72 (`CLAIM-SAFETY.md` 4.2's D = 72 row) if signet supports it. That would cut the honest host's commitment deadline to 144 blocks before E at the default (89 at the floor).
4. **The budget floor is a rule** (3.1b, D-lh1study-7; round 2). The host's `to_local` MUST be in the forced exit's commitment-step stake, dated E − D_late − 1; that step MUST NOT run at shares 0 at any monitor level; the core default is 25% / 90%; a setting failing the stall inequality for the channel's own window is refused for LH-1 channels, with the reason shown; the fee reserve covers k × min(s_late × S, `max_sat`) for the k stragglers whose windows overlap.
5. **Backup and blobs** (3.1a, 4.5; round 2 tightens it). The member's channel backup holds the host's current per-commitment point for every update; each late-sweep blob holds the rungs and that point encrypted to the member; **the member sends its partial signature only after a non-host tower has acknowledged the blob**, and with no non-host tower the wallet shows "late-host protection off". A tower answers a fetch-by-hint for a restoring member. A seed-only restore cannot sweep and alerts.
6. **The spare: close D-towerfee-16 with no new mechanism, for solo trees and rule-1 saved factories only** (4.3).
   - The solo tree has none.
   - In saved leaf-pair factories, S_spare gives the spare payout a head start like LH-1's, though its anchor can be pinned; towers publish the spare payout from E + 1, and the residual is 546 sat under rule 1 (plus the 510-sat step surplus).
   - It stays open for rule-0 saved factories; retire any that holds a balance before relying on it.
7. **The host's sweep is never deferred** (3.1d, D-lh1study-8; new). The `to_local` sweep is a dated step: no monitor level or routine window defers it, it is signed live, and its fee may rise to `to_local` − 330. The commitment step climbs under amendment 4 at every level. FEE-TIMING's level-3 row excepts LH-1 sweeps and any step with a deadline. S_host is an outage buffer only.
8. **Host-side pre-signed sweeps** (3.1e, D-lh1study-10; new). A MUST for LH-1 channels: before a forced commitment is broadcast, the host hands a pre-signed sweep ladder (up to `to_local` − 330), and the commitment step's CPFP children from set-aside coins, to at least two broadcasters of its own, one outside its failure domain. S_host stays 72 until MP-6 and MP-8 measure; it may then drop toward 36.
9. **The member's own copy near E** (4.9b, D-lh1study-9; new). From `host_force_by(m)` the wallet never publishes its own copy unasked; "leave now" shows "give up the end-date payout of X sat"; an own copy broadcast but unconfirmed at E − D_late − S_host is bumped from the member's coin, or the person is warned; never after E. COVER-1.0's 0W.3 and 0W.5 change to match.
10. **CN-D4 (b)** (3.1b, D-lh1study-12; new). The member's output on the host's commitment becomes `<key> CHECKSIGVERIFY 1 CSV` under NUMS, with a scan that knows the script; one stall route goes. `channel.md` 4.3 and CN-D4, CH-16 and `exit.md` open point 33 change.
11. **Record 24** (3.1c, D-lh1study-13; new). The solo upper bound gains D_late + S_host − (B − 1) − M_host; the member checks S_host against the floor at its own constants and against its own maximum (default 144), else reason 9. `exit.md` 4.4a and H6 change to match.

**Keep on file:**
- **The graduated co-signed split** (3.2b), in place of (a), if the owner or host operators reject (b)'s certain full loss for a host slightly past the deadline. It keeps B-28 closed (s = 1 from E), softens the cliff and shrinks the stall's prize, at the cost of host signatures and a ladder in two dimensions.
- **Not kept:** LH-1 (a) (dominated by the graduated split, 3.2), K_h (it does not close B-28, 3.7) and the own-output ladder to G (3.9: (iv-s), rejected by the owner on 2026-12-17, unless the owner reopens it).

**Why (b) over the others.**
- It is the only option that closes B-28 with no money, no host signatures and no new tree level.
- Its per-update backup is one 33-byte point, against the fallback's point plus host signatures; neither sweeps from a seed alone (3.1a).
- Its full forfeiture is the designer's head start, within his allocation of risk, though stricter than his text in three ways (2.3, D-lh1study-5).
- Its honest-host costs are a known, buffered deadline (161 to 216 blocks before E), a sweep that pays the market and is never deferred (3.1d: in calm years 146 to 3,942 sat, in busy years a median of 1,300 to 4,500, a whole `to_local` of 100,000 lost in at most 0.78% of a 2017-like year's windows and 0.08% since 2017), pre-signed sweeps with two broadcasters, and a climb budget and reserve the host should run anyway.
- Everything left is an economic floor or a named residual: small penalties in high-fee lives (3.1), the 546-sat spare (4.3), in-flight host-offered value (4.2), a coinless member's stuck own copy (4.9b), a withheld co-signed close (4.9), and members with no non-host tower, who are told (4.5). None of it touches a member's balance b.

---

## 6. Tests this adds to [TF] 13.3 (each written failing first, asserting amounts)

- **LS-1. The cliff and the tie** (rev360b M1). Host commitment confirmed at E − D_late − 1: the host's sweep confirms in its 1 block alone and it receives `to_local` less its fee, to the satoshi. At **E − D_late**: both leaves open in the same block; the host's live sweep at a rate above the top rung and the tower's rungs are both sent, and the test records which confirms and the amounts (a race; no outcome asserted beyond "the host's sweep wins only by out-bidding the top rung"). At **E − D_late + 1**: round 2 (critic L-1) makes this a recorded outcome, not an assertion: only the rungs locked at or below L + λ − 1 are valid before the host's leaf opens, so the test runs it twice, **towers only** (record which sweep confirms and the amounts) and **a live member** signing at a rate above the host's (assert the member's sweep confirms first and b + `to_local` less its fee). The same three heights with **a reorg of B − 1 blocks** at the cliff (MP-2).
- **LS-2. Late host at E + k** (HH-7l with LH-1, [TF] TF-T1a). Away and coinless member; the tower publishes; amounts exact. The same in a fee stretch where every rung but the last is below the market: the last rung (V − 330) confirms within D_late.
- **LS-3. The stall** (3.1b, 4.7; rev360a M-2). A member cycles the host's commitment through its `to_remote` (with CN-D4 (a); under (b), assert the member's `to_remote` cannot be spent unconfirmed, so that route fails), and separately through the P2A, from `host_force_by`, at S_host 17 and 72:
  - at climb budget **shares 0**: an LH-1 channel refuses the setting (the failing-first case); forced past the refusal in a test build, the stall succeeds and the attacker's cost is asserted at or below the 3.1b figure;
  - at **25% / 90%**: the host's climb confirms the commitment before E − D_late − 1, or the attacker's recorded cost exceeds `to_local`; asserted;
  - **at the inequality's edge** (a share just passing the refusal test, and one just failing it): the passing one is accepted and the attack's recorded cost is at least S; the failing one is refused with the reason;
  - **at monitor level 3 and 4**: the commitment step still climbs (amendment 7).
- **LS-4. The restore** (3.1a; rev360a H-1).
  - **Seed plus the last backup** (holding the host's current point): the member signs the late sweep live at L + 1 and receives the amounts of LS-2.
  - **Seed plus one tower's blob**, no backup: the member decrypts the point from the blob and sweeps likewise.
  - **Seed only** (the failing case): the wallet cannot build the control block, signs nothing, and raises the alert "late sweep impossible: no backup of the host's current point".
- **LS-5. The spare** (4.3). Saved leaf-pair factory, leaf transaction confirmed at E + 5: the spare payout published at E + 6 confirms before the host's S_spare path opens. Leaf transaction at E − 100: the member's window is 43 blocks, and the outcome is recorded. **Pinned variant** (rev360b L1): the host pins the spare payout's P2A, then spends through its S_spare path; the loss is asserted at 546 sat.
- **LS-6. Leaf placement and weights** (3.1; critic N-2). The delay leaf at depth 1: the host's sweep weighs exactly what it weighs today (a vector, measured). The late sweep's weight (claimed 146 vB) measured as a vector. The revoke leaf's penalty grows by 8 vB (measured).
- **LS-7. An abandoned broadcast** (4.9). The host broadcasts its commitment, then closes cooperatively at a low fee. The member rebroadcasts the commitment after E − D_late. Assert that the host's engine sees it and confirms the cooperative close or the commitment first, or the test records the loss as a failure of the engine rule.
- **LS-8. The stalled update** (3.1a; rev360b L2, rev360a L-5; critic M-4). The host takes the member's partial signature on commitment n + 1 and stops answering. Assert that a non-host tower already acknowledged the rungs for n + 1 **before** the partial signature was sent, and that a late n + 1 at E + 5 is swept. **Host's tower only:** assert the partial signature is still sent after the timeout, "late-host protection off" is shown, and no non-host acknowledgement is claimed.
- **LS-9. Correlated sweeps** (3.1; rev360b L4; critic M-5). 64 host commitments mature in one S_host window; the host is absent for S_host − 17 + 1 blocks. **Without delegation:** assert the alert and the exact loss. **With pre-signed delegated sweeps** held by two broadcasters, one of them down: assert all swept.
- **LS-10. K_h's hole** (3.7; rev360b H1), a design check kept in the study only: K_h confirmed at E − 300, the commitment at E + 5; the commitment and K_h's payout race, so K_h does not close B-28.
- **LS-11. The member's own copy near E** (4.9b; critic M-1). (a) A member's copy broadcast at E − 50 and mined at E + 3 by a block template that includes it: with amendment 9 and a member coin, assert the copy was bumped and confirmed before E; coinless, assert the warning was shown and record the loss. (b) The wallet's policy at a calm tip after `host_force_by(m)`: assert no copy is published unasked; "leave now" shows the payout given up. (c) After E: assert the wallet publishes the payout, never its copy.
- **LS-12. The sweep is never deferred** (3.1d; critic H-1). At monitor levels 3 and 4, and inside and outside the routine window: assert the host's LH-1 sweep is broadcast at c + W and bumped up to `to_local` − 330 while the market stays above it, and that other sweeps are deferred as [FT] says.
- **LS-13. Record 24** (3.1c; critic M-6). A proposal whose E is placed with the absorbed shift (S_host 72): assert the member accepts it under the new bound, and that the old bound would have refused it (reason 9). S_host 16 and S_host 145 (against a maximum of 144): refused, reason 9.

## 6a. What to measure before locking it (the critic's 2.7, as MP items)

On regtest here through the heavy wrapper, except MP-8 (signet, elsewhere). None is run by this study.

| Item | What | Sizes or checks |
|---|---|---|
| **MP-1** | Weights: the late sweep (claimed 146 vB) and the host's delay-leaf sweep with the new leaf at depth 2 (claimed unchanged), as vectors (LS-6) | 3.1d's thresholds, 3.1's wait-out floors |
| **MP-2** | The cliff: LS-1 at E − D_late − 1, E − D_late and E − D_late + 1, with towers only and with a live member (L-1), and a reorg of B − 1 at the cliff | 4.11 rows 2 to 4 and 7 |
| **MP-3** | The stall (LS-3) through `to_remote` (CN-D4 (a) and (b)) and through the P2A, at shares 0, at 25% / 90% and at the S / 68 inequality; the attacker's cost against `to_local` | amendment 4's refusal test |
| **MP-4** | The member's-copy route (LS-11): a copy broadcast before E and mined after E with a block template that includes it; [CV]'s policy after `host_force_by(m)`; and, from the fee series, how often a calm-broadcast coinless copy stays unconfirmed to E | 4.9b's residual |
| **MP-5** | M-4: a partial signature withheld until a non-host tower's acknowledgement; "protection off" with the host's tower only; the acknowledgement's latency in an update | amendment 5's cost |
| **MP-6** | M-5: a host outage of S_host − 17 + 1 blocks, with and without pre-signed delegated sweeps (LS-9 with 64 stragglers) | 3.1e's S_host |
| **MP-7** | Record 24 accepts a proposal with the absorbed placement and refuses S_host outside [floor, maximum] (LS-13) | amendment 11 |
| **MP-8** | **On signet** (#310): the host's restart-to-sweep latency distribution, the tower's publish latency at L + 1, the delegated broadcasters' latency at c + W, and an outage drill | S_host's size, the only job left to it after amendment 7 |

---

## 7. Decisions

Rows changed in round 2 say so; rows 8 to 14 are new in round 2.

- **D-lh1study-1** `[CRITICAL] B-28 closes by LH-1 (b), only with amendments 1 to 11` (changed in round 2) — position: the designer's posts leave a commitment published after the end date unaddressed (2.3). He closes such races by a head start or by a whole-value fee (2.2, 3.11). (b) alone is not enough: it is unfair to a host that caps or defers its sweep (H-1), it leaves the member's own copy open near E (M-1), and record 24 would refuse it (M-6). Options: LH-1 (b) with amendments 1 to 11; the graduated co-signed split (3.2b); LH-1 (a) (dominated); the own-output ladder to G ((iv-s), rejected 2026-12-17); a capped tower; K_h (does not close B-28); the status quo. Choice: (b) with all eleven, tentatively, for the owner's A6 (section 9). Reasoning: it closes B-28 for the host's commitment in every ordering with no money and no host signatures, its per-update backup is one point, and its residuals are named (4.11). Revisit: with the owner's answer to A6, D-towerfee-15 and -27; take the graduated split if the owner or host operators reject the certain full loss past the deadline.
- **D-lh1study-2** `[OPTIONS] S_host's size, and where the shift falls` (changed in round 2) — position: the shift is D_late + S_host − 10 blocks; S_host's floor is 17 on signet (3.1c); under amendment 7 S_host is an outage buffer only, and with amendment 8 the outage is "every broadcaster down" (3.1e). Options: the floor (151-block shift), 36 (170), 72 (206, 9 hours of slack), 144 (278); the shift taken from `host_force_by` with E fixed, or absorbed by E's placement. Choice: default 72, floor 17 and the member's maximum (default 144) enforced, absorbed by placement with record 24 changed (D-lh1study-13). Reasoning: until MP-6 and MP-8 measure the delegated broadcasters, 72 is the cautious default; placement keeps the dying period and the payment window. Revisit: with MP-6 and MP-8; drop toward 36 if they support it.
- **D-lh1study-3** `[OPTIONS] The late sweep's last rung` — position: [TF] caps the top rung at half the value (CH-5's penalty rule), which leaves a wait-out floor of about 53,000 sat at the 90th percentile in 2024–2026 (3.1). Options: half (as [TF]); V − 330 on the last rung only; V − 330 throughout. Choice: V − 330 on the last rung only. Reasoning: the value is the late host's penalty, never b; the last rung fires only when the earlier ones failed. Cost: a slow honest host whose sweep missed L must pay nearly all of `to_local` to win, not about half. Revisit: if the owner keeps penalty rungs at half.
- **D-lh1study-4** `[UNCLEAR] D-towerfee-16, the spare, closed with no new mechanism for solo trees and rule-1 saved factories` — position: the solo tree has no spare; in saved leaf-pair factories S_spare gives the spare payout a head start, though its anchor is pinnable (4.3). Options: no new mechanism (towers publish the spare payout; a 546-sat residual under rule 1); a late leaf on the spare; a non-conflicting spare payout. Choice: no new mechanism for solo and rule 1; open for rule 0 until the inventory is checked. Revisit: if any rule-0 design-2 factory holding a balance is found live.
- **D-lh1study-5** `[DEVIATION] LH-1 is stricter than the designer's text in three ways` (changed in round 2, critic M-2) — position: his posts give the commitment's `to_local` no end-date branch, and they put the host's on-chain risk on the host (1143/26:18, 1242/1:46, 1242/2:98-101, :224-225), as does the owner's end-date decision 1 (2.3 item 3). Content: (1) the cliff falls before his timeout (hard deadline E − 145, target E − 216), not at it; (2) a host whose commitment was on time but whose sweep is late loses everything; (3) the loss after the cliff is certain, not a race "risked". Options: record it as a deviation with these three; soften (1) to (3) with the graduated split (3.2b). Choice: a deviation in the register, (b)'s form, with the head-start pattern and his allocation of risk as the reasoning; who carries the risk is settled by him and the owner, how early and on the sweep is this project's choice, for the owner (A6). Revisit: if he answers [TF] 10.2's upstream issue, or the owner prefers the graduated split.
- **D-lh1study-6** `[OPTIONS] K_h, the host-close kickoff` — position (changed in round 1, rev360b H1): it does not close B-28; a host confirms K_h early and its commitment after E, which races K_h's payout (3.7). Options: drop it; keep it with a late leaf (which is LH-1 again). Choice: dropped, ranked fifth, not a fallback. Revisit: at the timed layer, where kickoffs return and LH-1's leaf must sit on the state's own output.
- **D-lh1study-7** `[OPTIONS] A bound on the hostile-member stall: the budget floor as a rule` (changed in round 2: a rule; option 3 corrected) — position: LH-1 raises a stall's prize to the whole `to_local` (up to 100,000 per T1 channel); at climb budget 0 the stall costs the member about 1,200 to 26,100 sat, at 25% / 90% more than 5 × S; a bid of about S / 68 per block over the 79-block window already makes it unprofitable (3.1b). Options: (1) a floor on the host's climb budget for the forced-exit commitment step; (2) D-towerfee-27 (a)'s co-signed capped sweep, which does not bound it (the member still moves first); (3) a co-signed split: a **fixed** share (c) bounds it by shrinking the deterrent equally, but a **graduated** split (3.2b) shrinks the prize near the cliff and keeps the deterrent whole from E, at the cost of host signatures and a two-way ladder; (4) CN-D4 (b), which removes one stall route. Choice: (1) as a rule (MUST be in the stake, MUST NOT run at shares 0 at any level, default 25% / 90%, refusal by the inequality for the channel's window, the reserve k × min(s_late × S, `max_sat`)), with (4) taken (D-lh1study-12) and (3)'s graduated form as the fallback (D-lh1study-11). Reasoning: only the budget prices the stall above the prize without host signatures. Revisit: with the host's operator design (D-rework260-2), #367's reserve and CYC-6b's figures.
- **D-lh1study-8** `[DEVIATION] The host's LH-1 sweep is never deferred, and FEE-TIMING's level 3 changes` (new in round 2, critic H-1) — position: no S_host saves a host that caps its sweep's fee (a 1-in-1,000 miss needs 61 to 60,947 blocks of slack), and [FT] 4.3's level-3 row defers the host's sweeps (3.1d). Options: (a) change FEE-TIMING: level 3 "defers its own sweeps except LH-1 sweeps and any step with a deadline", and the LH-1 sweep is never routine work; (b) change LH-1: a longer S_host at high levels (impossible: E_wd = `host_force_by`, and no slack covers a capped policy); (c) leave both and accept the conflict. Choice: (a); LH-1's sweep is a dated step, signed live, its fee up to `to_local` − 330, and the commitment step climbs under the floor at every level. A deviation from #368's level-3 row as written, consistent with its own D-feetime-3. The honest host's cost by year is 3.1d's. Revisit: with #368's next round and the owner (A6).
- **D-lh1study-9** `[OPTIONS] The member's own copy near E` (new in round 2, critic M-1) — position: a member's own copy broadcast before E and unconfirmed lets a late host have it mined after E and keep its balance; [CV]'s calm-leave policy can trigger it near E and has no row after `host_force_by(m)` (4.9b). Options: (i) extend the late leaf to the member's copy (a member-timed cliff before E is a weapon against the host; a cliff at E gives only c − E blocks; every honest host waits W_r on member closes); (ii) wallet rules: from `host_force_by(m)` no own copy unasked, "leave now" shows the payout given up, a pending copy bumped from the member's coin or the person warned, never after E; (iii) both. Choice: (ii), with [CV] 0W.3 and 0W.5 changed to match. Residual: a coinless member's calm-broadcast copy stuck through fees to E (MP-4). Revisit: with #369's next round and MP-4's measure.
- **D-lh1study-10** `[OPTIONS] Host-side pre-signed sweeps` (new in round 2, critic M-5) — position: an outage longer than the slack loses every `to_local` in the window; the host can pre-sign its own sweeps and commitment-step children and hand them to its own broadcasters, with no protocol change (3.1e). Options: none; a SHOULD; a MUST for LH-1 channels. Choice: a MUST for LH-1 channels, at least two broadcasters, one outside the host's failure domain; the live sweep stays first. Not an exception to owner decision 3 (the host signs its own single-key spend). Revisit: with MP-6 and MP-8, and S_host (D-lh1study-2).
- **D-lh1study-11** `[OPTIONS] The fallback: a graduated co-signed split instead of (a)` (new in round 2, critic M-3) — position: (a) neither softens the cliff nor bounds the stall; a 2-of-2 late leaf with co-signed splits S_j at nLockTime L + j − 1 paying the member s_j rising to 1 by D_late − m does both and keeps B-28 closed (3.2b). Options: keep (a) on file; keep the graduated split; keep none. Choice: the graduated split, in place of (a). Reasoning: it dominates (a) on everything (a) was kept for, at the same signature cost; it is not strictly better than (b). Revisit: if the owner rejects (b)'s certain full loss (A6 option 2).
- **D-lh1study-12** `[DEVIATION] CN-D4 decided now: (b), 1 CSV on the member's to_remote on the host's commitment` (new in round 2, critic L-6 and the SAFE condition) — position: CN-D4 (a), on main, keeps a key-path `to_remote` that a member can spend unconfirmed, a cycling route whose prize LH-1 raises up to about 400 times (3.1b). Options: (a) keep (standard scan; the budget floor alone answers the route); (b) `<key> CHECKSIGVERIFY 1 CSV` under NUMS with a receive-chain key and a scan that knows the script. Choice: (b): removing a route is structural, the floor depends on operator settings and engine correctness, and the cost is one scan rule; the P2A route remains, under the floor. A deviation from CN-D4 (a) as decided on main; `channel.md` 4.3, CN-D4, CH-16 and `exit.md` open point 33 change. Revisit: if the restore scan proves costly, or with the owner (A6).
- **D-lh1study-13** `[OPTIONS] Record 24's upper bound, and a maximum on S_host` (new in round 2, critic M-6) — position: under amendment 1 the placement grows by 206 blocks, against a bound with 12 blocks of slack, so every member would refuse every proposal (3.1c). Options: (a) the bound gains D_late + S_host − (B − 1) − M_host, S_host read from the terms; (b) keep the bound and take the shift from `host_force_by` (stragglers lose about 1.4 of 3 dying-period days); for the maximum: none, 144, the member's choice. Choice: (a), with the member checking S_host against the floor at its own B and A and a maximum of its own, default 144; `exit.md` 4.4a and H6 change to match. Revisit: with `exit.md` open point 2 (publishing the host's constants in the terms).
- **D-lh1study-14** `[OPTIONS] Late-host protection needs a non-host tower` (new in round 2, critic M-4) — position: a host-run tower will not publish the late sweep, so an away member whose only tower is the host's has no protection (4.5). Options: (a) the partial signature only after a non-host tower's acknowledgement, "late-host protection off" when none is configured; (b) refuse to update without a non-host tower; (c) no gate. Choice: (a): the member's balance b is never at stake, so payments go on and the person is told; an update waits for the acknowledgement up to a timeout. The default watchtower of the owner's Q16 (a) must be run by someone other than the host, or onboarding asks for one (A6). Revisit: with the default tower's operator and `watchtower.md`.

---

## 8. What this study did not check

- The weight of the late sweep (about 146 vB) and of K_h (about 125 vB) are computed here, not measured [R, U]; MP-1 measures the first.
- The stall costs in 3.1b apply 5.4's measured per-block cost model to a commitment-only path; they are not a regtest run of LH-1 (LS-3, MP-3 are).
- The wait-out floors in 3.1 reuse `CLAIM-SAFETY.md` 4.2's measured levels and are approximate; the ladder's nLockTime steps shift them slightly.
- 3.1d's tables are on group medians repeated per block, crude in both directions ([FT] 5); the "fee paid" column assumes the engine bids at the window's cheapest block.
- How often a coinless member's calm-broadcast copy stays unconfirmed until E (4.9b; MP-4).
- Who runs the owner's default watchtower (Q16 (a); 4.5).
- Whether any design-2 factory saved under spare rule 0 and holding a balance is live (4.3).
- The exact signing flow of the host's commitment in `channel.md` (4.9), and the fee outputs of a cooperative close a member could bump (4.9).
- Ark, DLC and Spilman were checked from earlier reads and general knowledge, not re-read (3.11).
- The timed layer (`full-scope/03`), where states are replaced and kickoffs return: LH-1's height L and K_h's interaction with Decker-Wattenhofer delays need their own pass.

---

## 9. The owner's question (A6), restated in round 2

**Why you are asked again.** You said (D-chat-20): adopt LH-1 (b) only if it is clear. An independent critic found that it was not: as written, (b) was unfair to an honest host whose software caps or postpones its fees, left one way open for a late host (the member's own copy), and would have made every wallet refuse every proposal. All three are fixed above, but the fixes add rules, so the choice is yours again.

**The problem in one paragraph.** At the end date, members are meant to collect their whole channel and the host nothing, unless the host forced them out on time. Today a host that is late can still publish its old channel state after the end date and keep the members' unused capacity (up to 100,000 sat per member in T1, 400,000 in a 4-member factory) for a few hundred sat of fees, against any member who is away or has no coins. So nothing makes the host punctual.

**The options.**
1. **LH-1 (b) with all eleven rules (recommended).** A host whose channel state confirms late loses its own balance in that channel to the member. The member signs this in advance and its watchtower publishes it; no money is needed. What it costs:
   - **the host** must have each straggler's channel state confirmed about 1.5 days before the end date (216 blocks instead of 10), must pay whatever fee the market asks to collect its balance afterwards, never postponing it (in calm years a few hundred sat; in busy years a median of 1,300 to 4,500; it loses a 100,000-sat balance outright in fewer than 1 in 1,000 windows since 2017, more often for small balances, most of which would have gone to fees anyway), must keep a fee reserve, and must give its collection transactions, signed in advance, to two separate services of its own;
   - **members of a vanished host** wait about 1.4 days longer for their end-date payouts;
   - **every member** needs a watchtower not run by the host, or the wallet says "late-host protection off". So the default watchtower must not be the host's;
   - **a member who leaves on its own near the end date** is shown what it gives up, and its wallet no longer leaves by itself after the host's deadline;
   - **the residuals that remain:** a member with no coins whose own exit gets stuck in a fee spike until the end date, and a cooperative close the member signed that never confirmed. Neither touches the member's own balance.
2. **A graduated split (the fallback).** The same protection after the end date, but a host only a few blocks late loses a share that grows with its lateness instead of everything. It needs the host to sign extra transactions on every payment and makes backups larger. Choose it if you think losing everything for being a few blocks late is too harsh on a host.
3. **Keep today's design.** No new rules; the late host keeps the members' unused capacity whenever they are away, have no coins, or it outbids the wallet's 25% limit. The end-date rule "the host gets nothing" is then not enforced.

**Recommendation: option 1**, with S_host = 72 (the host's own buffer, about 12 hours), D_late = 144, and the default watchtower run by someone other than the host. Option 2 if you find the full loss a few blocks past the deadline too harsh; it costs signatures on every payment.

**Your decisions needed:** (A6) option 1, 2 or 3; and, under option 1, (i) that FEE-TIMING's level 3 never postpones these collections (D-lh1study-8), (ii) that the member's `to_remote` gets the one-block delay (CN-D4 (b), D-lh1study-12), and (iii) who runs the default watchtower (D-lh1study-14).

---

## 10. What changed since the version both reviewers approved (`bee099d8`)

rev360a ACKed `bee099d8` (with RL-1, RL-2, RN-1 as lows); rev360b agreed on (b). The critic then NACKed `bee099d8`.

| Item | At `bee099d8` | Now (round 2) | Why |
|---|---|---|---|
| Recommendation | (b) with six amendments | (b) only with eleven; otherwise the fallback or the status quo | H-1, M-1, M-6 |
| The host's sweep | "pays any fee from `to_local`", assumed | A rule: never deferred by any monitor level or window, fee up to `to_local` − 330; FEE-TIMING's level 3 excepts it (D-lh1study-8) | H-1 |
| What an honest host loses | Only "its whole `to_local`" after an outage | 3.1d: by fee regime and year, missed sweeps and fees paid | H-1 |
| S_host | An outage and fee buffer, default 72 | An outage buffer only; default 72 until measured, may drop toward 36 with delegation; a member maximum (144) | H-1, M-5, M-6 |
| Host-side pre-signed sweeps | Absent | Amendment 8, a MUST for LH-1 channels (3.1e) | M-5 |
| The member's own copy | Not treated | 4.9b: wallet rules near E; extending the leaf rejected; COVER-1.0's 0W.3 and 0W.5 change (D-lh1study-9) | M-1 |
| Orderings | 4.9 for the host's commitment only | 4.11: eighteen orderings, two residuals named | M-1, L-4 |
| Record 24 | "within record 24's bound" (false) | The bound gains the shift; S_host checked against floor and maximum (D-lh1study-13) | M-6 |
| Budget floor | Proposed | A rule (MUST), the inequality as refusal test, a reserve formula | SAFE condition, L-3 |
| CN-D4 | "due for revisit" | Decided: (b), `1 CSV` on the member's `to_remote` (D-lh1study-12) | L-6, SAFE condition |
| Non-host tower | Its acknowledgement before revocation | Before the partial signature; "late-host protection off" otherwise; the default tower must not be the host's (D-lh1study-14) | M-4 |
| The fallback | (a), co-signed capped | The graduated co-signed split (3.2b); (a) dominated (D-lh1study-11) | M-3 |
| The designer | "(b)'s full loss fits his texts" | Within his allocation of risk, stricter than his text in three ways (D-lh1study-5) | M-2 |
| The band (E − D_late, E) | "The member moves first" | A race against the rungs valid at that height; LS-1 records it | L-1 |
| The burn | "His answer to a spend of exactly B-28's shape" | The same mechanism, aimed at a different move | L-2 |
| COVER-1.0's figures; payment expiry | Not noted; 4.2's [U] | 0W.4's delay grows by the shift; payments can expire about E + 100, harmless | L-5 |
| Tests | LS-1 to LS-10 | LS-1, -3, -6, -8, -9 changed; LS-11 to LS-13 new; MP-1 to MP-8 (6a) | 2.7, N-2 |
| Tower fetch, README row, section 9's tie | — | Fetch-by-hint named (3.1, amendment 5); README row updated; RN-1 is moot, since (a) is no longer in section 9 | rev360a RL-1, RL-2, RN-1 |
