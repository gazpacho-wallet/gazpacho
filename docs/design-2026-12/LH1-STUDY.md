# LH-1 study: the late-host race, the designer, and alternatives

Design study, 2026-12-21, job `lh1study`. **SAFE lane, documents only.** It changes no spec, code or test. Independent and adversarial: it checks LH-1 (`TOWER-FEE.md` 1.4, PR #348, branch `tower-fee` at `8cd70d5c`, round 3) against the designer's posts, against the alternatives, and against the things an honest host and a hostile member can do. Proposed, for the owner and for review.

**Built on tentative owner decisions (2026-12-07), to be compared with the owner's final answers**, and on the owner's end-date decision 1 (2026-12-03): "At the end date, payouts signed at setup pay the members, and the host gets nothing. The host must force silent members out before the end date."

**Scope.** The first milestone's advanceless design-2 trees: the solo tree of `spec/terms.md` 4.2b (every new design-2 factory), and the leaf-pair trees kept for factories saved under spare rules 0 and 1 (MT-78). The timed layer (`full-scope/03`) needs its own pass. No figure here needs a run; heights and amounts are arithmetic on the cited constants.

**Marks.**
- **[S]** The designer's posts, fetched raw for this study on 2026-12-21 from `delvingbitcoin.org/raw/<topic>/<post>` and cited as [S topic/post:line] (the same raw files and line numbers as `KNOWLEDGE-BASE.md` 9 and `CLAIM-SAFETY.md`).
- **[C]** Spec or document on main at `360ee16c`.
- **[TF]** `TOWER-FEE.md` at `8cd70d5c` (PR #348, round 3), not yet merged.
- **[C-up]** Upstream SuperScalar pull requests #487 (merged 2026-11-12) and #508 (open draft, last updated 2026-11-14), read from their descriptions on 2026-12-21. Evidence only (`SOURCES.md` 1, rank 3); no upstream code is copied or proposed for import.
- **[R]** Reasoned or computed here.
- **[U]** Not checked at a primary source.

---

## 0. The answer in brief

**The problem.** After the end date E the host's current commitment and the member's channel payout both spend the channel output. If the commitment confirms first, the member gets its balance b instead of the channel's capacity, and the host keeps G = capacity − b: the late-host penalty that design 2 is built on (B-28). Against an away, locked or coinless member the host pays about 240 sat extra to do it; against an awake member it pays a little more than the wallet's 25% limit (rule (iv)). The member's balance b is never at stake. What is lost is the deterrent that makes the host force silent members out on time.

**The designer.** His construction does not close this at the channel layer. He expects members to win end-date races by bumping the timeout transaction from their own outputs ("they can trivially fee-bump this alternate timeout transaction to any level", [S 1143/26:16]). For the channel he asserts that the timeout transaction "forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:441] and says nothing of a commitment published after it. Where he does close a race of this kind, he uses the same mechanism as LH-1: a host spend behind a relative delay, and a client spend valid before the delay ends. That is the liquidity stock's `or(L&CSV)` against the poisoning or end-date split [S 1242/1:236-238, :802-816], and the burn [S 1143/16:255-290]. Both take everything the host had there. **LH-1 is his pattern applied to `to_local`.** It is not his text.

**The ranking** (section 3 gives the reasons):
1. **LH-1 (b), the member-only late leaf.** Closes B-28 on the channel output. It needs no fee money, and a returning member can sign the sweep live with no host and no backup. It costs the honest host D_late + S_host blocks on its forced exits, and it turns the end date into a hard deadline at E − D_late.
2. **LH-1 (a), a co-signed leaf with capped sweeps.** Closes B-28 the same way and is softer on a slow honest host, but only in one narrow band. It adds host signatures to every update.
3. **A host-close kickoff** (K_h, new here). The host's commitment spends a kickoff with a relative delay that carries its own end-date payout. Closes B-28 with a smaller deadline cost and no sweep duty. It costs a tree-level change and a second member commitment per update.
4. **A member-signed bump ladder on the payout's own output, re-signed up to G at each update** (new here). Makes a rational late host stop with no float and no script change, but a griefing host can make it burn G. Needs an exception to owner decision 3.
5. **A capped fee-paying tower** ([TF] 1.4). Raises the host's price only up to the cap.
6. **Status quo:** the member's own bump under rule (iv). It closes nothing for away, locked or coinless members, and nothing above 25% for awake ones.
7. **Retiring the channel state before E** (alternative (ii)). Cannot be enforced on the late host, who is exactly the one that does not act.
8. **An absolute timelock on the host's `to_local`** (alternative (i)). Delays the late host's gain without removing it, and locks every honest host's balance until after E.
9. **Literature** (eltoo, Ark expiry, Spilman, DLC refunds). Nothing usable without consensus changes. Spilman channels and DLC refunds have the same race unsolved.

**The recommendation** (section 5): **adopt LH-1 (b)**, with four amendments:
- make S_host the host's own buffer, a lobby term with a floor, and absorb D_late + S_host in E's placement rather than in the dying period;
- let the last rung of the pre-signed late sweep take up to the whole value less 330 sat, since the swept value is the late host's, never the member's;
- state the hard deadline E − D_late as the rule, with tests at both sides of it;
- **close D-towerfee-16 (the spare) with no new mechanism.** The solo tree has no spare. In saved leaf-pair factories, the spare's own S_spare relative delay already gives the spare payout the same head start LH-1 gives `to_local`; the residual is 546 sat under rule 1.

Keep (a) and K_h on file as fallbacks if the owner or host operators reject the full-loss exposure or the sweep duty.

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

- **The liquidity stock under poisoning** [S 1242/1:236-238]: "The LSP liquidity stock cannot be spent unilaterally by the LSP until the `CSV` condition is met. However, the 'poisoning' transaction which splits the LSP liquidity stock amongst all the clients is valid before the `CSV` condition is met. Further, because each client has unilateral control of an output, any client can trivially CPFP the 'poisoning' transaction."
- **The stock at the end date** [S 1242/1:799-816]: the stock output is `A&B&L or(L&CSV)`, and "the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients".
- **The burn** [S 1143/16:255-290]: a pre-signed `nLockTime`d transaction "with a single `OP_RETURN` output", "its fee is effectively the entire value of the liquidity stock". If the host stalls, "the clients can retaliate by simply publishing the burn transaction". The host can replace it "only by effectively spending more than the actual original liquidity stock". He also orders the heights: "the actual `L & CLTV` locktime should be a little later than the formal end of the timeout tree, while the burn transaction should have the `nLockTime` of the timeout tree" (:288-290).
- **The old-state attack** [S 1143/13:15-40]: a secret path on the host's stock lets clients burn it if an older state confirms.

**Every one of these is a host path behind a relative or later delay, raced by a client spend valid earlier, and every one takes all of the host's value there** (to the clients, or to miners) [R].

### 2.3 Verdict

1. **His posts leave the channel layer's late commitment unaddressed.** He asserts that the timeout forces the commitment out before the end of life (1242/1:441). For the case where it comes after, he relies only on the client out-bidding it from its own output (1143/26:16). That needs:
   - an online client holding its keys, which excludes an away, locked or coinless member;
   - in Gazpacho, a person willing to spend above rule (iv)'s 25% limit, which the owner's rule does not allow automatically.
   He gives the host's `to_local` no end-date branch. The commitment in his channel diagram is plain Poon-Dryja [S 1242/1:427-439].
2. **LH-1 is not in his posts, but it is his own pattern** (2.2): the host's existing relative delay W becomes the member's head start, and an absolute height decides which commitments count as late.
3. **LH-1 (b)'s full loss fits his texts.** It matches 1143/26:18 ("loss of all funds still locked"), the burn's whole-stock fee and the poisoning's "lose all its funds in the channel" [S 1242/1:234]. Option (a)'s half-value cap is softer than anything he proposes.
4. **Upstream does not close it either** [C-up]:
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
- **if c ≥ E − D_late, the member moves first**, with c − E + D_late blocks alone (at least D_late when c ≥ E).
- So the hard deadline for the host's commitment is **E − D_late − 1**, and S_host is a buffer before it. The cliff is the same in (a) and (b) (3.2). [TF]'s arithmetic agrees.

**Does it close B-28? Yes, on the channel output.**
- A host commitment confirmed at c ≥ E pays the member b, and gives the member at least D_late blocks alone on `to_local`. Nothing can compete: the delay leaf is not yet valid, the revoke leaf needs a secret the host never gave for its current state, and the sweep is anchorless, so it has nothing to pin and no output another party can spend for cycling.
- The member receives b plus the host's side less the sweep's fee. Winning the race gains the host nothing.
- The tower's job is to publish, at no cost to itself [R; TF 1.4].
- **Residual: a fee stretch the host chose.** The host chooses c, so it can confirm late into a stretch of high fees and hope every pre-signed rung stays below the market until c + W. The sweep is about 146 vB [R: one P2TR script-path input at control-block depth 2 with a 40-byte leaf, one P2TR output]. With the top rung at half the value, a sweep of value V waits out a 144-block window only if the market stays above V/292 sat/vB.
  - Using `CLAIM-SAFETY.md` 4.2's measured levels at D = 144 (2024–2026: L_{D/2} about 7, 182 and 506 sat/vB in a median, 90th-percentile and worst 30-day life), that is V below about 2,000, 53,000 and 148,000 sat [R, approximate].
  - With the last rung at V − 330 (amendment 2, section 5), the bound falls to `CLAIM-SAFETY.md`'s p_min: about 1,400, 28,000 and 77,000 sat.
  - Even then the host does not keep G by default: at c + W it races the member's last rung. This residual is an economic floor on small penalties in high-fee lives, never b.

**Honest host's cost** [R]:
- **Time.** Forced exits must be confirmed D_late + S_host earlier: 288 blocks, about 2 days, with 144 + 144.
- **Capital.** No new fees: the same transactions, sooner. Its `to_local` is swept at c + W as today, and must now be swept before L.
- **Liquidity.**
  - `host_stop_credit(m)` = `host_force_by(m)` − PAY_STOP moves with it, so payments to a member who has not moved stop about 2 days earlier, unless E's placement absorbs the shift (amendment 1).
  - Laddering: cooperative moves, closes and rotation closes publish no commitment, so LH-1 is inert for every member who renews. Only stragglers are forced. If placement absorbs the shift, a factory's nominal life grows by about 2 days. In the designer's ladder of "30 days active, 3 days dying" (33 factories at once [S 1242/1:872]), that is at most 35 factories at once, and only while factories still hold stragglers (about 6% more capital-time in the worst case). If the shift comes out of the dying period instead, stragglers lose 2 of their 3 renewal days.
- **The sweep duty.** Every host `to_local` on any host commitment must be swept before L, however early it confirmed. That is trivial for an engine that sweeps at maturity.

**New attack surface** [R]:
- **A hostile member against an honest host.** The member cannot touch the host's sweep: it spends only `to_local` and has no output of the member's, so no pin and no cycling. It can stall the host's commitment, by replacement cycling through its key-path `to_remote` output (CN-D4) or by pinning the P2A, as it can today against E (`spec/exit.md` 5.5). LH-1 changes two things:
  - **the prize.** Today a member that stalls the host past E must still win a fee race; under LH-1, a stall past E − D_late − 1 wins outright.
  - **the buffer.** The S_host blocks before the cliff are a stall the attacker must sustain against 5.4's climb (×2 per block lost). Over 144 blocks that costs more than any stake [C: `spec/exit.md` 5.4 table].
  So the change raises the reward of a stall that was already uneconomic. It needs HH-7 cases (section 6), not a new rule.
- **A host slightly late through no fault** (a fee spike at its deadline):
  - c in (E − D_late − S_host, E − D_late − 1]: it has fewer than S_host blocks alone but still moves first;
  - c ≥ E − D_late: it loses its whole `to_local` under (b), and also under (a), because the member moves first (3.2).
  The host's 5.4 climb with its own coins, S_host of margin and TF-11's alert are its defence. The designer assumes the host "has large amounts of funds available onchain to pay for onchain fees" [S 1143/26:9].
- **A host whose sweep misses L** (an outage of at least S_host blocks after a punctual commitment): under (b) a hostile member can take the whole `to_local` at any fee. This is the case where (a) differs (3.2).

**Script, spec and test cost** [R]:
- One more leaf. Placed at depth 2 beside the revoke leaf, with the delay leaf kept at depth 1, **the honest host's sweep is unchanged in size**, and a penalty through the revoke leaf grows by 8 vB.
- A member late key per channel, sent at opening. It needs a record number, taken at build time under the numbers rule.
- The member checks the leaf on every host commitment it co-signs.
- A member-side signer purpose: the late-sweep rungs, D_late/k signatures per update, member only.
- One more tower blob per update.
- Host engine: the deadline and the sweep duty.
- Specs: `channel.md` 4.3 and 13.1, `exit.md` 4.4 and 4.4a, `watchtower.md`, `THREAT-MODEL-2.md` B-28. Vectors. Tests: section 6.

**Fit with the designer:** high, by pattern (2.2). Not by text (2.3).

**A property [TF] does not state** [R]: because the leaf needs only the member's key, **a member returning after a lost phone, or with no tower, can sign the sweep live** from L + 1 with nothing but its seed and the commitment on chain. It needs no stored pre-signature and no host. Option (a) loses this: the member needs the host's stored signatures.

### 3.2 LH-1 (a): the co-signed leaf with capped sweeps (D-towerfee-27 (a))

**Shape:** the leaf needs both the member's and the host's late keys, and the host co-signs the member's capped ladder with each commitment.

**Closes B-28: yes, as strongly as (b).** For c ≥ E − D_late the member moves first, and its rungs confirm with no competitor. The cap matters only when both leaves are open at once: a punctual commitment whose sweep missed L. There a slow host can out-bid the top rung and keep about half [R]. **(a) does not soften the cliff at E − D_late.** That corrects a reading of [TF] D-towerfee-27, which says (a) "leaves a late host about half its side": that holds only for a host whose commitment was on time and whose sweep was late.

- **Honest host's cost:** as (b), plus D_late/k host signatures per update, a host signer purpose and vectors.
- **New surface:** none beyond (b). The member's live sweep after a restore needs the host's stored pre-signatures (they go into the member's backup).
- **Fit with the designer:** lower than (b). He uses whole-value forfeiture throughout (2.2).
- **When to prefer it:** if host operators find the full-loss exposure of an outage between c + W and L unacceptable.

### 3.3 LH-1 (c): co-signed splits paying the host a fixed share (D-towerfee-27 (c))

It weakens B-28's deterrent by the host's share. A late host keeps that share for about 240 sat, so the deterrent shrinks by exactly what it keeps. It is dominated by (a), which keeps the full deterrent against a late host [R]. Not recommended.

### 3.4 A burn leaf instead of a member leaf (variant, new here)

The late leaf pays an `OP_RETURN` (the burn of 1143/16), co-signed in advance.
- The host gains nothing by racing, so a rational host stops.
- A spiteful host is indifferent, and the member still gets only b if the host races.
- It removes a hostile member's reason to stall an honest host, but it needs the host's co-signature (as (a)), and it gives the member nothing.

Dominated by (b) for the member and by (a) for the host [R]. Not recommended.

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

- **A host-close kickoff, K_h (new here; ranked third).**
  - **Shape.** The host's commitment no longer spends the channel output directly. It spends the output of a co-signed one-input, one-output kickoff K_h, with nSequence = CSV_k on the commitment's input (BIP 68 enforces this on the key path because the member checks the field before co-signing). K_h's output carries its own end-date payout to the member at lock time E, signed once at setup. The member's own commitment still spends the channel output directly.
  - **What a late host gets.** If K_h confirms at c_k ≥ E − CSV_k, the payout on K_h's output is valid before the host's commitment can spend it, so the member has a head start of CSV_k blocks and receives the channel's capacity. This is the designer's kickoff-then-state shape with a payout on the kickoff output.
  - **Closes B-28: yes**, for the whole channel output, with one static payout per channel. There is no per-update late-sweep signature and no per-update tower blob.
  - **Honest host's cost.** K_h confirmed by E − CSV_k − A, then the commitment confirmed by E. That is CSV_k + A earlier, not D_late + S_host: about 150 blocks against 288. **There is no sweep duty**: once the commitment confirms, `to_local` is the host's as today. One more transaction (about 125 vB [R, U]) on every host forced exit.
  - **New surface.**
    - A host that publishes K_h and withholds the commitment holds the channel output for at least CSV_k blocks. A payment released to the host is then stuck off chain for that time. Under the host-goes-first claim design (`CLAIM-SAFETY.md`) the member does not race on chain anyway, but `go_on_chain_by` and the claim window D must absorb CSV_k (needs analysis).
    - To keep a member close after a host's K_h, the member needs a second version of its own commitment spending K_h's output. That doubles the co-signed commitments and HTLC signatures per update, or the member accepts the hold until the host's commitment or E.
    - This re-adds a per-member level the solo tree just removed (`SOLO-TREE.md`).
  - **Script, spec and test cost:** high. Tree shape, C8 payouts row, CN-1b nSequence, the claim windows, vectors and HH-7.
  - **Fit with the designer:** good (his kickoff and state layering, [S 1242/1:662-692]), but heavier than LH-1 for the same closure.
  - **Keep on file:** if the sweep duty or the 288 blocks are judged worse than a second commitment per update.

### 3.8 Alternative (iv): relying on penalties, or on towers' money

- **Penalties:** only a revoked commitment can be penalised, and the late host's is current (1.4). Rejected.
- **Towers' money:** a cap K below G only raises the host's price to K. A pool of G per member is exposed to a griefer who burns it at no cost [TF 1.4]. **Mitigation only.**

### 3.9 A member-signed bump ladder on the payout's own output, re-signed up to G (new here; ranked fourth)

**The observation.** The designer's own answer, out-bidding "to any level" from the client's output (1143/26:16), fails in Gazpacho only because the member may be away and because rule (iv) caps it at 25%. **The payout's own output already holds exactly G's worth to bid with.** No float is needed.

**Shape.**
- At each update the member signs a short ladder of children spending its own output on the channel payout. The payout pays the member's BIP 86 payout script (`exit.md` 3.4), so the member can sign them. The top rung's fee is G − ε, where G = payout − b is the current host share.
- The member hands the ladder to towers. A tower publishes rungs against a competitor through the payout's single TRUC child slot. Sibling eviction ends a pin.

**What it does.**
- A rational late host would have to pay more than G to win, so it stops. The member gets the payout less the rung that confirmed.
- A griefing host bids to G − ε, and the top rung pays G − ε to miners. The member is then left with about b: no worse than losing, but the deterrent costs the host nothing.

**Cost.**
- No script change.
- It breaks owner decision 3, "no multiple pre-signed rates", unless that decision gets an exception like the penalty ladders' (Q18 (a)).
- Rule (iv)'s 25% cap must be lifted for this ladder. It is the host's share being spent, never b, so it is justified, but it is the owner's call.
- One blob per update.
- Signer policy: never a rung above payout − b.

**Ranked below K_h** because a griefer can make it burn G, and LH-1 never lets anyone burn the member's windfall against its will. **Ranked above towers' money** because it needs no float and its bound is G itself.

### 3.10 Alternative (v): what upstream does

[C-up] #508: the member's payout package with a child "that pays enough to replace that spend", from the member's coin. That is money, and only for a member with a coin. #487: unrelated to the channel layer. Nothing to adopt. [TF] 10.2's draft upstream issue should carry this study's finding: LH-1 (b), and that 1242/1:441 is an assertion with no mechanism behind it.

### 3.11 Alternative (vi): the literature, without consensus changes

- **eltoo / LN-Symmetry:** needs ANYPREVOUT. Its updates are ordered by state number, not by an end date, so even with the soft fork it does not express "late is forfeit" without an extra CLTV branch. Excluded by the designer's rule against consensus changes [S 1242/1:14].
- **Ark expiry:** the server sweeps expired VTXOs, the timeout default the inversion reverses. Users must refresh before expiry. Ark has no late-server case because the server is the one favoured at expiry [U: `SOURCES.md` 2.4, Arkade and Second docs read 2026-12-07]. Nothing to borrow.
- **Spilman channels:** the payee must close before the payer's nLockTime refund. A late payee races the refund, and the standard answer is discipline only. This is the same race, unsolved [R].
- **DLC refund transactions:** the CETs stay valid after the refund's lock time, and the race is accepted [U].
- **Lightning HTLCs:** `cltv_expiry_delta` and the second-stage CSV give the claimant a head start. That is the same head-start principle LH-1 uses [R].

**None offers a consensus-free mechanism other than the head-start pattern** (a relative delay on the host's path against an absolute height on the member's), which is LH-1 or K_h.

### 3.12 The ranking, with the reasons in one line each

| Rank | Option | Closes B-28? | Honest host's cost | Main risk | Fit |
|---|---|---|---|---|---|
| 1 | LH-1 (b) | Yes (channel output) | 288 blocks; sweep before L | Whole `to_local` after an outage past L, or a commitment after E − D_late − 1 | His pattern; his "all funds" |
| 2 | LH-1 (a) | Yes, as (b) | (b) + host signatures per update | Same cliff; half kept only if the sweep alone was late | Softer than his texts |
| 3 | K_h | Yes (whole output) | About 150 blocks; one more transaction; no sweep duty | Tree change; second member commitment, or a CSV_k hold | His kickoff and state shape |
| 4 | Own-output ladder to G | Rational host only | None | A griefer burns G; breaks decision 3 and rule (iv) unless excepted | His "to any level", automated |
| 5 | Capped tower | Up to the cap | None | Float and griefing ([TF] 5) | Not his |
| 6 | Status quo, rule (iv) | No (away members); up to 25% (awake ones) | None | Deterrent gone | Departs from 1143/26:16 |
| 7 | Retirement (ii) | No | Hold-up by the member | Unenforceable on the late host | — |
| 8 | Absolute timelock (i) | No | Every `to_local` locked past E | Liquidity on the honest path | — |
| 9 | Literature | No consensus-free mechanism | — | — | — |

---

## 4. The obvious checks

### 4.1 An honest host in a fee spike at E

- **At E itself:** no effect. Under LH-1 the honest host's commitment is confirmed by E − D_late − S_host, about 2 days before E. Its sweep needs only block space: the host signs it live, at any rate, with the fee taken from `to_local` and no competitor before L. A spike at E does not touch it [R].
- **A spike at the host's deadline, E − 288 or so:** the same kind of risk as `host_force_by` today, just earlier. The host climbs with its own coins (5.4), and S_host is the buffer before the hard deadline E − D_late − 1.
- **A host still unconfirmed at E − D_late** loses its whole `to_local` in (a) and (b) alike (3.2). That is the deadline made hard. Today the same host would merely face a bid-able race at E + 1.
- **The sweep can be uneconomic** only for a tiny `to_local`: about 146 vB at the spike's rate. Then little is at stake.

### 4.2 Window D, the claim ladder and the no-refusals package

- LH-1 touches only `to_local`. Payment outputs on a host commitment, late or not, keep `CLAIM-SAFETY.md`'s host-goes-first rules (D on the host's HTLC-timeout, the claim ladder sealed to two towers). Its "no refusals for large payments" (`CLAIM-SAFETY.md` 4.2) is unchanged [R].
- **One interaction:** `host_stop_credit(m)` moves with `host_force_by(m)` (`exit.md` 4.4), so the last payment to an unmoved member comes D_late + S_host earlier, unless E's placement absorbs it (amendment 1).
- **A late commitment's payment outputs are not covered by the late leaf.** The host's HTLC-timeout outputs keep the host's delay W. After `host_stop_credit` no new payment is offered, so at E they hold only payments already in flight, and those are bounded by `UNPROTECTED_MAX` and the claim rules [R]. No change proposed.

### 4.3 Design 2's spare (D-towerfee-16)

**In the solo tree there is no spare** [C: `spec/exit.md` 3.1a: "There is no leaf kickoff, leaf transaction, spare …, and no output any party can spend alone"]. Every new design-2 factory is a solo tree, so **D-towerfee-16 applies only to saved leaf-pair factories (MT-78).**

**In a saved leaf-pair factory the spare already has its own LH-1** [C: `spec/exit.md` 3.1 table; R]. The host's only lone spend of the spare is its 144-block relative delay from the leaf transaction's confirmation (S_spare), and the spare payout is valid from E + 1. A late host must first beat the kickoff payout (101,056 in T1-4) with its leaf transaction at the leaf kickoff's output. If its leaf transaction confirms at c_leaf ≥ E, the spare payout has c_leaf + S_spare − E − 1 ≥ 143 blocks alone. **That is exactly LH-1's head start, from the designer's own `or(L&CSV)`** (2.2).

The only gap is a leaf transaction confirmed in (E − S_spare, E): a host late against its own `host_spare_by`, which leaves the member a shorter window. The amount at stake is the spare: **546 sat at its payout under rule 1** [C: `KNOWLEDGE-BASE.md` 9 row O5]. Under rule 0 it would be a whole channel copy (100,000 in T1), so any saved rule-0 design-2 factory holding a balance should be retired before LH-1 is relied on [U: whether any such factory is live].

**What to do about the spare:** no new mechanism.
- Towers must hold and publish the spare payout (a 2.6 payout blob) at E + 1 as they do the channel's.
- The 546-sat residual under rule 1 is an economic floor.
- D-towerfee-16 can be closed on that basis (D-lh1study-4).

### 4.4 Renewal and laddering

LH-1 is inert for every member who renews: cooperative moves, closes and rotation closes publish no commitment. It binds only forced exits of stragglers. The effect on overlap is in 3.1: at most about 2/33 more factory-time in the designer's ladder, and only while factories hold stragglers, if placement absorbs the shift. Otherwise stragglers lose 2 of the 3 dying-period days [R; S 1242/1:872].

### 4.5 Towers: who publishes the late sweep

- **Any tower** holding the member's blob for the current commitment publishes at L + 1 (or once the commitment is seen confirmed, whichever is later). The sweep is anchorless and needs no money [TF 1.4].
- **A tower run by the host will not.** As with penalties, the member needs one tower that is not the host's (`CLAIM-SAFETY.md` D-claimsafe-27's independence rule applies).
- **Blob load:** one more blob per update, keyed by the current commitment's txid.
- **Privacy:** the same as penalty blobs. The txid hint reveals nothing until the commitment confirms.

### 4.6 The member who is offline

- **Covered if it sent the blob** for its last update before going away. Every update must send it, since any update can be the last.
- **Without a tower, or after a lost device,** a returning member can still sign the sweep live under (b) (3.1) while inside its window, or later in a race once the host's delay leaf opens.
- Under (a) it needs the host's stored signatures from its backup.

### 4.7 A hostile member against an honest host

Covered in 3.1. It cannot touch the sweep. It can stall the commitment as today, against 5.4's climb and the S_host buffer. The prize for a stall past E − D_late − 1 is larger than today's, so HH-7 gains a stall case.

### 4.8 The host that answers a `close_request` late

[TF] 1.4 already forbids publishing after E − D_late − S_host in answer to a `close_request` (`channel.md` 13.1); from then on the payouts are the exit. `close_ask_by` moves with `host_force_by` (`exit.md` 4.4). Agreed [R].

### 4.9 Can a member publish the host's commitment itself?

**No.** The member gives only its partial signature for the host's commitment; the host aggregates it. So a hostile member cannot publish a host commitment just after E − D_late to trigger the late leaf. The only way is to rebroadcast a commitment the host itself broadcast and then abandoned (for example, replaced by a cooperative close that never confirmed).
- **Rule:** once the host broadcasts its commitment, it sees it confirmed before E − D_late − 1, or makes sure a conflicting spend (the cooperative close) confirms first.
- **Engine requirement:** an engine that abandons a broadcast commitment must keep watching it.
[R; U: the exact message flow of the host's commitment signatures in `channel.md`.]

---

## 5. Recommendation

**Adopt LH-1 (b), the member-only late leaf, with four amendments.**

1. **Price the deadline honestly, and choose where it falls.**
   - The rule is the **hard deadline E − D_late − 1** for the confirmation of any host commitment.
   - **S_host is the host's own buffer before it:** a lobby term with a floor of (B − 1) + A + M_host and a default of 144, so that members compute `host_force_by` and `host_stop_credit` from it.
   - **E's placement absorbs D_late + S_host** (`exit.md` 4.4 and 4.4a: E − E_wd gains D_late + S_host), so neither the dying period nor members' payments shrink.
   - The cost: a vanished host's members wait about 2 more days for their payouts, and a ladder holds at most about 6% more factory-time while factories hold stragglers.
2. **The last rung of the pre-signed late sweep may take up to the swept value less 330 sat.** The earlier rungs keep [TF]'s half-value step. The swept value is the late host's penalty, never the member's balance. Spending it to miners costs the member only a windfall, and it brings the wait-out floor down from about 53,000 to 28,000 sat at the 90th percentile (3.1). This extends the owner's penalty-rung exception (Q18 (a)) and needs the owner.
3. **D_late = 144 stays**, pending #310's signet data ([TF] D-towerfee-24). D_late protects only the penalty, never b, so it may later shrink to 72 (`CLAIM-SAFETY.md` 4.2's D = 72 row) if signet supports it. That would cut the honest host's cost to 216 blocks.
4. **The spare: close D-towerfee-16 with no new mechanism** (4.3).
   - The solo tree has none.
   - In saved leaf-pair factories, S_spare is already the spare's late leaf; towers publish the spare payout from E + 1, and the residual is 546 sat under rule 1.
   - Retire any saved rule-0 design-2 factory that holds a balance before relying on it.

**Keep on file:**
- **LH-1 (a)**, if host operators reject the full loss after an outage between c + W and L. It does not move the cliff.
- **K_h**, if the sweep duty and 288 blocks prove worse than a second member commitment per update.
- **The own-output ladder to G (3.9)**, as a no-script-change stopgap only if the owner will not change commitment scripts before P-9. It also needs the decision-3 and rule (iv) exceptions.

**Why (b) over the others.**
- It is the only option that closes B-28 with no money, no host signatures and no new tree level.
- A member can still use it with nothing but its seed.
- Its full forfeiture is what the designer prescribes for every other late or cheating host move (2.2).
- Its only honest-host costs are a known, buffered deadline and a sweep the host's engine already makes.
- Everything left is an economic floor: small penalties in high-fee lives (3.1), the 546-sat spare (4.3) and payments in flight bounded by `UNPROTECTED_MAX` (4.2). None of it touches a member's balance b.

---

## 6. Tests this adds to [TF] 13.3 (each written failing first, asserting amounts)

- **LS-1. The cliff.** Host commitment confirmed at E − D_late − 1: the host's sweep confirms in its 1 block alone and it receives `to_local` less its fee, to the satoshi. At E − D_late: the tower's late sweep confirms first and the member receives b + `to_local` less the rung's fee.
- **LS-2. Late host at E + k** (HH-7l with LH-1, [TF] TF-T1a). Away and coinless member; the tower publishes; amounts exact. The same in a fee stretch where every rung but the last is below the market: the last rung (V − 330) confirms within D_late.
- **LS-3. The stall** (4.7). A member cycles the host's commitment through its `to_remote` from `host_force_by`. Assert that the host's 5.4 climb confirms it before E − D_late − 1, and record the attacker's burn.
- **LS-4. The restore** (3.1, 4.6). The member has no blobs and no tower. After a restore from the seed it signs the late sweep live at L + 1 and receives the amounts of LS-2.
- **LS-5. The spare** (4.3). Saved leaf-pair factory, leaf transaction confirmed at E + 5: the spare payout published at E + 6 confirms before the host's S_spare path opens. Leaf transaction at E − 100: the member's window is 43 blocks, and the outcome is recorded.
- **LS-6. Leaf placement** (3.1). The delay leaf at depth 1: the host's sweep weighs exactly what it weighs today (a vector). The revoke leaf's penalty grows by 8 vB.
- **LS-7. An abandoned broadcast** (4.9). The host broadcasts its commitment, then closes cooperatively at a low fee. The member rebroadcasts the commitment after E − D_late. Assert that the host's engine sees it and confirms the cooperative close or the commitment first, or the test records the loss as a failure of the engine rule.

---

## 7. Decisions

- **D-lh1study-1** `[CRITICAL] B-28 closes by LH-1 (b)` — position: the designer's posts leave a commitment published after the end date unaddressed (2.3). Every consensus-free closure is a head start: a host path behind a relative delay against a member path at an absolute height (3.11). Options: LH-1 (b); LH-1 (a); K_h; an own-output ladder to G; a capped tower; the status quo. Choice: LH-1 (b) with amendments 1 to 4. Reasoning: it closes B-28 with no money and no host signatures, a member can use it from its seed alone, and it matches the designer's whole-value forfeitures. Revisit: with the owner's answer to D-towerfee-15 and -27; take (a) if host operators reject the outage exposure; take K_h if the sweep duty is rejected.
- **D-lh1study-2** `[OPTIONS] Where D_late + S_host falls` — position: the honest host's 288 blocks must come from somewhere. Options: `host_force_by` earlier, with E fixed (stragglers lose 2 dying days and payments to them stop 2 days earlier); E's placement later (a vanished host's members wait 2 more days; at most about 6% more factory-time); split. Choice: placement, with S_host a lobby term (default 144, floor (B − 1) + A + M_host). Reasoning: it keeps the dying period and the payment window, and costs only the vanished-host case. Revisit: with the laddering design and signet's measure of host sweep latency.
- **D-lh1study-3** `[OPTIONS] The late sweep's last rung` — position: [TF] caps the top rung at half the value (CH-5's penalty rule), which leaves a wait-out floor of about 53,000 sat at the 90th percentile in 2024–2026 (3.1). Options: half (as [TF]); V − 330 on the last rung only; V − 330 throughout. Choice: V − 330 on the last rung only. Reasoning: the value is the late host's penalty, never b; the last rung fires only when the earlier ones failed. Revisit: if the owner keeps penalty rungs at half.
- **D-lh1study-4** `[UNCLEAR] D-towerfee-16, the spare, closed with no new mechanism` — position: the solo tree has no spare; in saved leaf-pair factories S_spare already gives the spare payout LH-1's head start when the leaf transaction is late (4.3). Options: no new mechanism (towers publish the spare payout; a 546-sat residual under rule 1); a late leaf on the spare; a non-conflicting spare payout. Choice: no new mechanism, and retire saved rule-0 design-2 factories that hold a balance. Revisit: if any rule-0 design-2 factory holding a balance is found live.
- **D-lh1study-5** `[DEVIATION] LH-1 is not in the designer's posts` — position: he gives the commitment's `to_local` no end-date branch (2.3). Options: record it as a deviation; record it as an extension of his `or(L&CSV)` pattern. Choice: a deviation in the register (it changes his channel's scripts), with the pattern as the reasoning. Revisit: if he answers [TF] 10.2's upstream issue.
- **D-lh1study-6** `[OPTIONS] A host-close kickoff (K_h) as the fallback` — position: it closes B-28 with about 150 blocks of deadline and no sweep duty, at the cost of a tree level and a second member commitment per update (3.7). Options: keep it on file; study it now. Choice: on file. Revisit: if LH-1's sweep duty or deadline is rejected, or at the timed layer, where kickoffs return anyway.

---

## 8. What this study did not check

- The weight of the late sweep (about 146 vB) and of K_h (about 125 vB) are computed here, not measured [R, U].
- The wait-out floors in 3.1 reuse `CLAIM-SAFETY.md` 4.2's measured levels and are approximate; the ladder's nLockTime steps shift them slightly.
- Whether any design-2 factory saved under spare rule 0 and holding a balance is live (4.3).
- The exact signing flow of the host's commitment in `channel.md` (4.9).
- Ark, DLC and Spilman were checked from earlier reads and general knowledge, not re-read (3.11).
- The timed layer (`full-scope/03`), where states are replaced and kickoffs return: LH-1's height L and K_h's interaction with Decker-Wattenhofer delays need their own pass.
