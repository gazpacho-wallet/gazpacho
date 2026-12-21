# LH-1 study: the late-host race, the designer, and alternatives

Design study, 2026-12-21, job `lh1study`. **SAFE lane, documents only.** It changes no spec, code or test. Independent and adversarial: it checks LH-1 (`TOWER-FEE.md` 1.4, PR #348, branch `tower-fee` at `8cd70d5c`, round 3) against the designer's posts, against the alternatives, and against the things an honest host and a hostile member can do. Proposed, for the owner and for review.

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
- **[R]** Reasoned or computed here.
- **[U]** Not checked at a primary source.

---

## 0. The answer in brief

**The problem.** After the end date E the host's current commitment and the member's channel payout both spend the channel output. If the commitment confirms first, the member gets its balance b instead of the channel's capacity, and the host keeps G = capacity − b: the late-host penalty that design 2 is built on (B-28). Against an away, locked or coinless member the host pays about 240 sat extra to do it; against an awake member it pays a little more than the wallet's 25% limit (rule (iv)). The member's balance b is never at stake. What is lost is the deterrent that makes the host force silent members out on time.

**The designer.** His construction does not close this at the channel layer. He expects members to win end-date races by bumping the timeout transaction from their own outputs ("they can trivially fee-bump this alternate timeout transaction to any level", [S 1143/26:16]). For the channel he asserts that the timeout transaction "forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:441] and says nothing of a commitment published after it. Where he does close a race of this kind, he uses one of two mechanisms. **The head start:** a host spend behind a relative delay, and a client spend valid before the delay ends: the liquidity stock's `or(L&CSV)` against the poisoning or end-date split [S 1242/1:236-238, :802-816], and the burn against the host's `L & CLTV` path [S 1143/16:288-290]. **The whole-value fee:** the burn against the co-signed state transaction, which stays valid after the timeout; the burn wins only because "its fee is effectively the entire value of the liquidity stock" [S 1143/16:259-283]. Both take everything the host had there. **LH-1 is his head start applied to `to_local`.** It is not his text.

**The ranking** (section 3 gives the reasons):
1. **LH-1 (b), the member-only late leaf.** Closes B-28 on the channel output. It needs no fee money and no host signature on the late path; a returning member can sign the sweep live from its seed **plus the host's current per-commitment point**, which its channel backup or a tower blob must hold (3.1a). It costs the honest host a commitment deadline at least 161 blocks before E on signet (151 earlier than today; 3.1c), and it turns the end date into a hard deadline at E − D_late − 1. It raises the prize of a hostile member's stall to the whole `to_local`, so the host's climb budget on that step needs a floor (3.1b).
2. **LH-1 (a), a co-signed leaf with capped sweeps.** Closes B-28 the same way and is softer on a slow honest host, but only in one narrow band (a punctual commitment whose sweep missed L). It does not reduce the stall's prize. It adds host signatures to every update and to the member's backup.
3. **His burn applied to the channel payout: a member-signed bump ladder on the payout's own output, up to G** (3.9; rev360a M-1). Makes a rational late host stop with no float and no script change, but a griefing host, or any occupant if the tower fires against one, can make it burn G. **It is (iv-s), which the owner rejected on 2026-12-17** (D-solospec-4); it is listed for completeness, not kept on file.
4. **A capped fee-paying tower** ([TF] 1.4). Raises the host's price only up to the cap.
5. **A host-close kickoff** (K_h). **Does not close B-28**: a host confirms K_h early, cheaply, and publishes its commitment after E, which races K_h's payout exactly as today (rev360b H1). Closing that needs LH-1's leaf again, so K_h is dominated. Not a fallback.
6. **Status quo:** the member's own bump under rule (iv). It closes nothing for away, locked or coinless members, and nothing above 25% for awake ones.
7. **Retiring the channel state before E** (alternative (ii)). Cannot be enforced on the late host, who is exactly the one that does not act.
8. **An absolute timelock on the host's `to_local`** (alternative (i)). Delays the late host's gain without removing it, and locks every honest host's balance until after E.
9. **Literature** (eltoo, Ark expiry, Spilman, DLC refunds). Nothing usable without consensus changes. Spilman channels and DLC refunds have the same race unsolved.

Dominated, not ranked: LH-1 (c), the co-signed split (3.3); the burn leaf (3.4, his burn on `to_local`); an nSequence lock on the host's commitment counted from the member's last tree step (3.7); a hybrid co-signed then member-only leaf (3.2).

**The recommendation** (section 5): **adopt LH-1 (b)**, with six amendments:
- make S_host the host's own buffer, a lobby term with a floor of 17 blocks on signet (3.1c) and a proposed default of 72, and absorb the shift in E's placement rather than in the dying period;
- let the last rung of the pre-signed late sweep take up to the whole value less 330 sat, since the swept value is the late host's, never the member's (at a cost to a slow honest host, 5);
- state the hard deadline E − D_late − 1 as the rule, with tests at both sides of it and at the tie;
- **a floor on the host's climb budget for the forced-exit commitment step** (3.1b): never shares 0 there; default 25% / 90% with the host's `to_local` counted in the stake;
- **the member's backup and every late-sweep blob carry the host's current per-commitment point**, and the member queues the rungs for its towers before it sends its partial signature (3.1a);
- **close D-towerfee-16 (the spare) with no new mechanism, for solo trees and rule-1 saved factories only.** The solo tree has no spare. In saved leaf-pair factories, the spare's own S_spare relative delay gives the spare payout a head start like LH-1's, though its payout carries a pinnable anchor; the residual is 546 sat under rule 1.

Keep (a) on file as the fallback if the owner or host operators reject the full-loss exposure after a missed sweep.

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
  - against the co-signed **state** transaction, which is valid at any time, including after the timeout (:259-266, :276-283), it has no head start at all. It wins only because its fee is the whole stock, so the host must spend more than the stock to replace it. That is a **whole-value fee**, and it is his answer to a spend of exactly B-28's shape: a co-signed transaction still valid after the end date.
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
3. **LH-1 (b)'s full loss fits his texts.** It matches 1143/26:18 ("loss of all funds still locked"), the burn's whole-stock fee and the poisoning's "lose all its funds in the channel" [S 1242/1:234]. Option (a)'s half-value cap is softer than anything he proposes.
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
- **if c ≥ E − D_late + 1, the member moves first**, with c − E + D_late blocks alone (at least D_late when c ≥ E).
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
- **The sweep duty.** Every host `to_local` on any host commitment must be swept before L, however early it confirmed. The engine sweeps at c + W. **The exposure is correlated** (rev360b L4): a host forcing many stragglers at its deadline puts all their sweep deadlines in one S_host window, so one outage longer than the slack loses all of them. Rules: sweep at c + W; stagger forced commitments; extend TF-11's alert to the host's own unswept `to_local` count.

**New attack surface** [R]:
- **A hostile member against an honest host.** The member cannot touch the host's sweep: it spends only `to_local` and has no output of the member's, so no pin and no cycling. It can stall the host's commitment, by replacement cycling through its key-path `to_remote` output (CN-D4) or by pinning the P2A, as it can today against E (`spec/exit.md` 5.5). **LH-1 raises the stall's prize from a fee race at E + 1 to the whole `to_local`, won outright** past E − D_late. The host's defence, 5.4's climb, now runs under an operator budget with no default in the core (`gz_xc_budget_t`, D-rework260-2: "shares 0: no climb, the estimate only"). 3.1b quantifies it and proposes a bound (rev360a M-2).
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
- One more tower blob per update.
- Host engine: the deadline and the sweep duty.
- Specs: `channel.md` 4.3 and 13.1, `exit.md` 4.4 and 4.4a, `watchtower.md`, `THREAT-MODEL-2.md` B-28. Vectors. Tests: section 6.

**Fit with the designer:** high, by pattern (2.2). Not by text (2.3).

#### 3.1a What the member must store, and the towers hold, to sweep (rev360a H-1)

**Round 0 claimed a member could sweep "with nothing but its seed". That is false.** To spend the late leaf the witness needs the control block, which carries the hash of the sibling branch: the delay leaf (`<local_delayedpubkey> … W CSV`) and the revoke leaf (`<local_delayedpubkey> OP_DROP <revocation_pubkey> OP_CHECKSIG`) [C: `spec/channel.md` 4.3]. Both keys are derived with the **host's per-commitment point** for that commitment (`channel.md` 3.1), and the host's per-commitment secrets are random, not derivable from anything the member holds. The output on chain shows only the tweaked key. So from the seed alone the member cannot build the leaf hashes, the control block or the sweep [R].

**What the member must hold, per channel:**
- from its seed: its late key (a hardened family like `revocation_basepoint`'s, so it is re-derivable);
- static, from opening (already in the channel backup): the host's `delayed_payment_basepoint` and the member's own `revocation_basepoint`, W, E, D_late and therefore L;
- **per update: the host's current `per_commitment_point`** (33 bytes), or equivalently the 32-byte sibling branch hash of the current host commitment's `to_local`. It must be in the member's channel backup **before** the member sends its partial signature for that commitment, since any update may be the last;
- the commitment itself is found on chain as the spend of the channel output.

**What each late-sweep tower blob holds:** the pre-signed rungs, complete transactions (so the tower needs no point to publish them), keyed by the host commitment's txid hint. For the member's own restore, the blob also carries the point encrypted to the member, so that a member with a seed and any one tower can rebuild a live sweep.

**Ordering** (rev360b L2, rev360a L-5): the member signs the rungs for host commitment n + 1, journals them and queues them for its towers **before it sends its partial signature on commitment n + 1**, and uploads them even if the update stalls. At least one non-host tower must have acknowledged the blob before the member revokes its state n. Otherwise a host can take the partial signature, stall, and hold a complete commitment no tower can answer.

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

**The bound proposed (D-lh1study-7):**
1. **Under LH-1, the host's `to_local` is in the stake of the forced exit's commitment step, dated E − D_late − 1** (the earliest date governs "late", 5.4).
2. **That step never runs at shares 0.** The core's default for it is the recommended 25% / 90%, and an operator setting below the inequality above for the floor window (for example, an early share under 10% with no late share, or a `max_sat` under S/12 at S_host 17) is refused for LH-1 channels, with the reason shown. At 25% / 90% the stall costs more than 5 × S even at the 17-block floor.
3. **The fee reserve** (5.4 rule 6) covers the late budget for every straggler whose deadline falls in the same window.
4. **CN-D4 is due for revisit**: its trigger is "if pinning the host's forced exit becomes a practical attack", and LH-1 raises that attack's prize. Its option (b), `1 CSV` on `to_remote`, removes the member's own child slot; the P2A remains. Open item, not changed here.

**Why not (a) as the bound.** The other candidate, D-towerfee-27 (a)'s co-signed capped sweep, **does not bound this prize**: a stall that pushes c past E − D_late gives the member the first move in (a) as in (b), and its capped rungs then confirm with no competitor, so the member still takes `to_local` less a rung's fee (3.2). Only a co-signed split that returns part of `to_local` to the host ((c), 3.3) caps the prize, and it shrinks the late-host deterrent by the same share. **So the bound must be the climb budget, not the leaf.**

#### 3.1c The honest host's minimum cost: S_host derived (rev360b M3)

**What S_host buys.** With the commitment confirmed at c = E − D_late − S_host, the host's delay leaf opens at c + W and the late leaf at L + 1 = E + W − D_late, so the host's sweep has S_host blocks with no competitor. Fee level is not its constraint (the sweep pays any fee from `to_local`); outage is.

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

**Recommended default: S_host = 72**, a lobby term with the 17-block floor enforced. Reason: 9 hours of slack covers a host-wide restart, failover and re-sync with margin, while the floor alone leaves only M_safe's 6 blocks against an outage that costs the whole `to_local`; 144 doubles the members' cost for outage tolerance a staffed host does not need. Revisit with signet's measure of host sweep latency (#310). D_late stays 144 for now (amendment 3); at D_late = 72 the default costs 134 blocks.

### 3.2 LH-1 (a): the co-signed leaf with capped sweeps (D-towerfee-27 (a))

**Shape:** the leaf needs both the member's and the host's late keys, and the host co-signs the member's capped ladder with each commitment.

**Closes B-28: yes, as strongly as (b).** For c ≥ E − D_late + 1 the member moves first, and its rungs confirm with no competitor. The cap matters only when both leaves are open at once: a punctual commitment whose sweep missed L, or the tie at c = E − D_late. There a slow host can out-bid the top rung and keep about half [R]. **(a) does not soften the cliff, and it does not reduce a hostile member's stall prize** (3.1b). That corrects a reading of [TF] D-towerfee-27, which says (a) "leaves a late host about half its side": that holds only for a host whose commitment was on time and whose sweep was late.

- **Honest host's cost:** as (b), plus D_late/k host signatures per update, a host signer purpose and vectors.
- **New surface:** none beyond (b). The member's live sweep after a restore needs the host's current point, as in (b), plus the host's stored pre-signatures on the rungs (all in the member's backup; 3.1a).
- **Fit with the designer:** lower than (b). He uses whole-value forfeiture throughout (2.2).
- **When to prefer it:** if host operators find the full-loss exposure of an outage between c + W and L unacceptable.

**A hybrid, recorded and not taken** (rev360b L6): a co-signed capped leaf from L, plus a member-only leaf from L + X. A host whose sweep missed L gets about X blocks against a hostile member before the uncapped leaf opens. It costs (a)'s host signatures and a third leaf, and since neither (a) nor (b) sweeps from a seed alone (3.1a), it buys no restore property. Dominated by (a) for the host and by (b) for simplicity.

### 3.3 LH-1 (c): co-signed splits paying the host a fixed share (D-towerfee-27 (c))

It weakens B-28's deterrent by the host's share. A late host keeps that share for about 240 sat, so the deterrent shrinks by exactly what it keeps. It is dominated by (a), which keeps the full deterrent against a late host [R]. Not recommended.

### 3.4 A burn leaf instead of a member leaf: the designer's burn on `to_local`

The late leaf pays an `OP_RETURN`, co-signed in advance. **This is not new: it is his burn of 1143/16:255-290 applied to the host's `to_local`** (2.2, rev360a M-1).
- The host gains nothing by racing, so a rational host stops.
- A spiteful host is indifferent, and the member still gets only b if the host races.
- It removes a hostile member's reason to stall an honest host, but it needs the host's co-signature (as (a)), and it gives the member nothing.

Fit with the designer: his burn, strong. Dominated by (b) for the member and by (a) for the host [R]. Not recommended.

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

**Ranked below (a)** because a griefer can make it burn G, and LH-1 never lets anyone burn the member's windfall against its will. **Ranked above towers' money and K_h** because, unlike them, it does stop a rational late host, needs no float, and its bound is G itself. **Not kept on file**: it stays rejected unless the owner reopens (iv-s). Note that LH-1's own pre-signed late ladder needs the same kind of exception to owner decision 3 (amendment 2 cites Q18 (a)); the table in 3.12 charges both.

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
| 1 | LH-1 (b) | Yes (channel output) | Commitment deadline 161 blocks before E at the floor (151 earlier than today), 216 at the proposed S_host 72; sweep before L; a pre-signed late ladder (Q18 (a)-type exception to decision 3) | Whole `to_local` after an outage past the slack, or a commitment after E − D_late; a stall's prize is the whole `to_local`, so the climb budget needs a floor (3.1b) | His head start; his "all funds" |
| 2 | LH-1 (a) | Yes, as (b) | (b) + host signatures per update and in the member's backup | Same cliff and same stall prize; half kept only if the sweep alone was late, or at the tie | Softer than his texts |
| 3 | His burn on the payout: own-output ladder to G (3.9) | Rational host only | None | A griefer burns G; it is (iv-s), **rejected by the owner on 2026-12-17**; breaks decision 3 | His burn (whole-value fee) |
| 4 | Capped tower | Up to the cap | None | Float and griefing ([TF] 5) | Not his |
| 5 | K_h (3.7) | **No**: an early K_h, then a late commitment | One more transaction per forced exit | Reopens B-28 one level down; a tree change | His kickoff layering, with our KP deviation |
| 6 | Status quo, rule (iv) | No (away members); up to 25% (awake ones) | None | Deterrent gone | Departs from 1143/26:16 |
| 7 | Retirement (ii) | No | Hold-up by the member | Unenforceable on the late host | — |
| 8 | Absolute timelock (i) | No | Every `to_local` locked past E | Liquidity on the honest path | — |
| 9 | Literature | No consensus-free mechanism beyond his two patterns | — | — | — |
| — | Dominated: (c) co-signed split (3.3); burn leaf (3.4, his burn); hybrid leaf (3.2); nSequence lock from the tree step (3.7) | (c), burn leaf: yes, weaker; nSequence lock: no | — | — | — |

---

## 4. The obvious checks

### 4.1 An honest host in a fee spike at E

- **At E itself:** no effect. Under LH-1 the honest host's commitment is confirmed by E − D_late − S_host, 161 to 216 blocks before E (3.1c). Its sweep needs only block space: the host signs it live, at any rate, with the fee taken from `to_local` and no competitor before L. A spike at E does not touch it [R].
- **A spike at the host's deadline, E − 216 or so:** not today's risk made earlier (rev360a L-1). Today a host that misses `host_force_by` keeps G less a capped bid; under LH-1 it loses its whole `to_local`. The host climbs with its own coins (5.4) under a budget with a floor (3.1b), from a fee reserve covering every straggler due in the same spike, and S_host is the buffer before the hard deadline E − D_late − 1.
- **A host commitment confirmed at E − D_late** races the member's rungs in the same block; **one confirmed after E − D_late** loses its whole `to_local` in (a) and (b) alike (3.1, 3.2). That is the deadline made hard. Today the same host would merely face a bid-able race at E + 1.
- **The sweep can be uneconomic** only for a tiny `to_local`: about 146 vB at the spike's rate. Then little is at stake.

### 4.2 Window D, the claim ladder and the no-refusals package

- LH-1 touches only `to_local`. Payment outputs on a host commitment, late or not, keep `CLAIM-SAFETY.md`'s host-goes-first rules (D on the host's HTLC-timeout, the claim ladder sealed to two towers). Its "no refusals for large payments" (`CLAIM-SAFETY.md` 4.2) is unchanged [R].
- **One interaction:** `host_stop_credit(m)` moves with `host_force_by(m)` (`exit.md` 4.4), so the last payment to an unmoved member comes the shift earlier (151 to 206 blocks, 3.1c), unless E's placement absorbs it (amendment 1).
- **LH-1 helps window D** (rev360a L-6). `CLAIM-SAFETY.md` 4.2's RC3-L3 says the host's choice of moment extends past E while the payouts wait. Under LH-1 a host commitment confirmed after E − D_late − 1 costs the host its `to_local`, so that extension now has a price. Whether 4.2's window can be re-bounded is CLAIM-SAFETY's owner's call; not changed here.
- **A late commitment's payment outputs are not covered by the late leaf** (rev360b L5). The host's HTLC-timeout outputs keep the host's delay W. The member's own claims are unchanged: under the no-refusals package, payments above p_min are protected by the claim's burn, not counted in `UNPROTECTED_MAX`. But **in-flight host-offered value is outside the late-leaf penalty**: a host-offered payment the member does not claim times out to the host through a second-stage output with no late leaf. A late leaf on second-stage HTLC-timeout outputs is possible but not taken: it adds a leaf and a pre-signed sweep per payment per update, for value already bounded by `host_stop_credit` (no new payment after it). Whether every payment admitted before `host_stop_credit` has an expiry before E is not shown here [U].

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
- **Blob load:** one more blob per update, keyed by the current commitment's txid, carrying the rungs and the host's current point encrypted to the member (3.1a).
- **Privacy:** the same as penalty blobs. The txid hint reveals nothing until the commitment confirms.

### 4.6 The member who is offline

- **Covered if a tower holds the blob** for its last update before going away. The ordering rule of 3.1a applies: rungs queued before the partial signature, a non-host tower's acknowledgement before the revocation.
- **After a lost device,** a returning member can sign the sweep live under (b) only with the host's current point, from its channel backup or a tower blob (3.1a), while inside its window, or later in a race once the host's delay leaf opens. **From its seed alone it cannot**; the wallet alerts.
- Under (a) it also needs the host's stored signatures from its backup.

### 4.7 A hostile member against an honest host

Covered in 3.1 and 3.1b. It cannot touch the sweep. It can stall the commitment as today, against 5.4's climb and the S_host buffer. The prize for a stall past E − D_late is the whole `to_local`, so the stall is profitable against a host at climb budget 0 (about 1,200 to 26,100 sat against up to 100,000) and costs more than 5 × S at 25% / 90%. Hence the budget floor (D-lh1study-7), the CN-D4 revisit, and HH-7's stall cases (LS-3).

### 4.8 The host that answers a `close_request` late

[TF] 1.4 already forbids publishing after E − D_late − S_host in answer to a `close_request` (`channel.md` 13.1); from then on the payouts are the exit. `close_ask_by` moves with `host_force_by` (`exit.md` 4.4). Agreed [R].

### 4.9 Can a member publish the host's commitment itself?

**No.** The member gives only its partial signature for the host's commitment; the host aggregates it. So a hostile member cannot publish a host commitment just after E − D_late to trigger the late leaf. The only way is to rebroadcast a commitment the host itself broadcast and then abandoned (for example, replaced by a cooperative close that never confirmed).
- **Rule:** once the host broadcasts its commitment, it sees it confirmed before E − D_late − 1, or makes sure a conflicting spend (the cooperative close) confirms first.
- **Engine requirement:** an engine that abandons a broadcast commitment must keep watching it.
[R; U: the exact message flow of the host's commitment signatures in `channel.md`.]

---

## 5. Recommendation

**Adopt LH-1 (b), the member-only late leaf, with six amendments.**

1. **Price the deadline honestly, and choose where it falls.**
   - The rule is the **hard deadline E − D_late − 1** for the confirmation of any host commitment (at E − D_late a same-block race; after it, the member moves first).
   - **S_host is the host's own buffer before it:** a lobby term with an enforced **floor of 1 + (B − 1) + A + M_host = 17 blocks on signet** and a **proposed default of 72** (3.1c), so that members compute `host_force_by` and `host_stop_credit` from it.
   - **E's placement absorbs the shift** (`exit.md` 4.4 and 4.4a: E − E_wd gains D_late + S_host − (B − 1) − M_host), within record 24's bound and `terms.md`'s lifetime, so neither the dying period nor members' payments shrink, and the honest host's own exits happen when they do today.
   - The cost at the default: a vanished host's members wait 206 blocks (1.43 days) more for their payouts; at most 4.3% more ladder factory-time, an upper bound the honest path does not pay. At the floor: 151 blocks, 3.2%.
2. **The last rung of the pre-signed late sweep may take up to the swept value less 330 sat.** The earlier rungs keep [TF]'s half-value step. The swept value is the late host's penalty, never the member's balance. It brings the wait-out floor down from about 53,000 to 26,900 sat at the 90th percentile (3.1). **Its cost** (rev360b L3): pre-signed rungs cannot tell a late commitment from a punctual one whose sweep missed L, so the same last rung also fires against a slow honest host, which must then pay nearly all of `to_local` to win instead of about half. A trade for the owner, not a free gain. It extends the owner's penalty-rung exception (Q18 (a)) to decision 3.
3. **D_late = 144 stays**, pending #310's signet data ([TF] D-towerfee-24). D_late protects only the penalty, never b, so it may later shrink to 72 (`CLAIM-SAFETY.md` 4.2's D = 72 row) if signet supports it. That would cut the honest host's commitment deadline to 144 blocks before E at the default (89 at the floor).
4. **A floor on the host's climb budget for the forced-exit commitment step** (3.1b, D-lh1study-7). The host's `to_local` joins that step's stake, dated E − D_late − 1; the step never runs at shares 0; the core default for it is 25% / 90%; settings that make the floor-window stall cheaper than the stake are refused for LH-1 channels. CN-D4 is listed for revisit.
5. **Backup and blobs** (3.1a). The member's channel backup holds the host's current per-commitment point for every update; each late-sweep blob holds the rungs and that point encrypted to the member; the member queues the rungs before it sends its partial signature, and a non-host tower acknowledges the blob before the member revokes. A seed-only restore cannot sweep and alerts.
6. **The spare: close D-towerfee-16 with no new mechanism, for solo trees and rule-1 saved factories only** (4.3).
   - The solo tree has none.
   - In saved leaf-pair factories, S_spare gives the spare payout a head start like LH-1's, though its anchor can be pinned; towers publish the spare payout from E + 1, and the residual is 546 sat under rule 1 (plus the 510-sat step surplus).
   - It stays open for rule-0 saved factories; retire any that holds a balance before relying on it.

**Keep on file:**
- **LH-1 (a)**, if host operators reject the full loss after an outage between c + W and L. It does not move the cliff and does not reduce the stall's prize.
- **Not kept:** K_h (it does not close B-28, 3.7) and the own-output ladder to G (3.9: (iv-s), rejected by the owner on 2026-12-17, unless the owner reopens it).

**Why (b) over the others.**
- It is the only option that closes B-28 with no money, no host signatures and no new tree level.
- Its per-update backup is one 33-byte point, against (a)'s point plus host signatures; neither sweeps from a seed alone (3.1a).
- Its full forfeiture is the designer's head start with his whole-value loss (2.2).
- Its honest-host costs are a known, buffered deadline (161 to 216 blocks before E), a sweep the host's engine already makes, and a climb budget the host should run anyway.
- Everything left is an economic floor: small penalties in high-fee lives (3.1), the 546-sat spare (4.3) and in-flight host-offered value (4.2). None of it touches a member's balance b.

---

## 6. Tests this adds to [TF] 13.3 (each written failing first, asserting amounts)

- **LS-1. The cliff and the tie** (rev360b M1). Host commitment confirmed at E − D_late − 1: the host's sweep confirms in its 1 block alone and it receives `to_local` less its fee, to the satoshi. At **E − D_late**: both leaves open in the same block; the host's live sweep at a rate above the top rung and the tower's rungs are both sent, and the test records which confirms and the amounts (a race; no outcome asserted beyond "the host's sweep wins only by out-bidding the top rung"). At **E − D_late + 1**: the tower's late sweep confirms first, in the block the leaf opens, and the member receives b + `to_local` less the rung's fee.
- **LS-2. Late host at E + k** (HH-7l with LH-1, [TF] TF-T1a). Away and coinless member; the tower publishes; amounts exact. The same in a fee stretch where every rung but the last is below the market: the last rung (V − 330) confirms within D_late.
- **LS-3. The stall** (3.1b, 4.7; rev360a M-2). A member cycles the host's commitment through its `to_remote`, and separately through the P2A, from `host_force_by`, at S_host 17 and 72:
  - at climb budget **shares 0**: an LH-1 channel refuses the setting (the failing-first case); forced past the refusal in a test build, the stall succeeds and the attacker's cost is asserted at or below the 3.1b figure;
  - at **25% / 90%**: the host's climb confirms the commitment before E − D_late − 1, or the attacker's recorded cost exceeds `to_local`; asserted.
- **LS-4. The restore** (3.1a; rev360a H-1).
  - **Seed plus the last backup** (holding the host's current point): the member signs the late sweep live at L + 1 and receives the amounts of LS-2.
  - **Seed plus one tower's blob**, no backup: the member decrypts the point from the blob and sweeps likewise.
  - **Seed only** (the failing case): the wallet cannot build the control block, signs nothing, and raises the alert "late sweep impossible: no backup of the host's current point".
- **LS-5. The spare** (4.3). Saved leaf-pair factory, leaf transaction confirmed at E + 5: the spare payout published at E + 6 confirms before the host's S_spare path opens. Leaf transaction at E − 100: the member's window is 43 blocks, and the outcome is recorded. **Pinned variant** (rev360b L1): the host pins the spare payout's P2A, then spends through its S_spare path; the loss is asserted at 546 sat.
- **LS-6. Leaf placement** (3.1). The delay leaf at depth 1: the host's sweep weighs exactly what it weighs today (a vector). The revoke leaf's penalty grows by 8 vB.
- **LS-7. An abandoned broadcast** (4.9). The host broadcasts its commitment, then closes cooperatively at a low fee. The member rebroadcasts the commitment after E − D_late. Assert that the host's engine sees it and confirms the cooperative close or the commitment first, or the test records the loss as a failure of the engine rule.
- **LS-8. The stalled update** (3.1a; rev360b L2, rev360a L-5). The host takes the member's partial signature on commitment n + 1 and stops answering. Assert that a non-host tower already holds the rungs for n + 1, and that a late n + 1 at E + 5 is swept.
- **LS-9. Correlated sweeps** (3.1; rev360b L4). Ten host commitments mature in one S_host window; the host is absent for its slack and for its slack + 1 blocks. Assert all swept in the first case, and the alert and the exact loss in the second.
- **LS-10. K_h's hole** (3.7; rev360b H1), a design check kept in the study only: K_h confirmed at E − 300, the commitment at E + 5; the commitment and K_h's payout race, so K_h does not close B-28.

---

## 7. Decisions

- **D-lh1study-1** `[CRITICAL] B-28 closes by LH-1 (b)` — position: the designer's posts leave a commitment published after the end date unaddressed (2.3). He closes such races by a head start or by a whole-value fee (2.2, 3.11). Options: LH-1 (b); LH-1 (a); the own-output ladder to G ((iv-s), rejected 2026-12-17); a capped tower; K_h (does not close B-28); the status quo. Choice: LH-1 (b) with amendments 1 to 6. Reasoning: it closes B-28 with no money and no host signatures, its per-update backup is one point (neither (a) nor (b) sweeps from a seed alone), and it is his head start with his whole-value loss. Revisit: with the owner's answer to D-towerfee-15 and -27; take (a) if host operators reject the outage exposure.
- **D-lh1study-2** `[OPTIONS] S_host's size, and where the shift falls` — position: the shift is D_late + S_host − 10 blocks; S_host's floor is 17 on signet (3.1c). Options: S_host at the floor (151-block shift, no outage slack), 72 (206, 9 hours of slack), 144 (278, 21 hours); the shift taken from `host_force_by` with E fixed, or absorbed by E's placement. Choice: default 72, floor 17 enforced, absorbed by placement. Reasoning: the floor leaves no slack against an outage that costs the whole `to_local`, and 144 doubles the members' cost for slack a staffed host does not need; placement keeps the dying period and the payment window. Revisit: with signet's measure of host sweep latency (#310) and the laddering design.
- **D-lh1study-3** `[OPTIONS] The late sweep's last rung` — position: [TF] caps the top rung at half the value (CH-5's penalty rule), which leaves a wait-out floor of about 53,000 sat at the 90th percentile in 2024–2026 (3.1). Options: half (as [TF]); V − 330 on the last rung only; V − 330 throughout. Choice: V − 330 on the last rung only. Reasoning: the value is the late host's penalty, never b; the last rung fires only when the earlier ones failed. Cost: a slow honest host whose sweep missed L must pay nearly all of `to_local` to win, not about half. Revisit: if the owner keeps penalty rungs at half.
- **D-lh1study-4** `[UNCLEAR] D-towerfee-16, the spare, closed with no new mechanism for solo trees and rule-1 saved factories` — position: the solo tree has no spare; in saved leaf-pair factories S_spare gives the spare payout a head start, though its anchor is pinnable (4.3). Options: no new mechanism (towers publish the spare payout; a 546-sat residual under rule 1); a late leaf on the spare; a non-conflicting spare payout. Choice: no new mechanism for solo and rule-1; open for rule 0 until the inventory is checked. Revisit: if any rule-0 design-2 factory holding a balance is found live.
- **D-lh1study-5** `[DEVIATION] LH-1 is not in the designer's posts` — position: he gives the commitment's `to_local` no end-date branch (2.3). Options: record it as a deviation; record it as an extension of his head-start pattern. Choice: a deviation in the register (it changes his channel's scripts), with the pattern as the reasoning. Revisit: if he answers [TF] 10.2's upstream issue.
- **D-lh1study-6** `[OPTIONS] K_h, the host-close kickoff` — position (changed in round 1, rev360b H1): it does not close B-28; a host confirms K_h early and its commitment after E, which races K_h's payout (3.7). Options: drop it; keep it with a late leaf (which is LH-1 again). Choice: dropped, ranked fifth, not a fallback. Revisit: at the timed layer, where kickoffs return and LH-1's leaf must sit on the state's own output.
- **D-lh1study-7** `[OPTIONS] A bound on the hostile-member stall` — position (new in round 1, rev360a M-2): LH-1 raises a stall's prize to the whole `to_local` (up to 100,000 per T1 channel); at climb budget 0 the stall costs the member about 1,200 to 26,100 sat, at 25% / 90% more than 5 × S (3.1b). Options: (1) a floor on the host's climb budget for the forced-exit commitment step (default 25% / 90%, never shares 0, with `to_local` in the stake); (2) D-towerfee-27 (a)'s co-signed capped sweep, which does not bound it (the member still moves first); (3) a co-signed split returning part of `to_local` to the host ((c)), which bounds it by shrinking the late-host deterrent equally; (4) CN-D4 (b), `1 CSV` on `to_remote`, which removes one stall route (the P2A remains). Choice: (1) now, (4) as an open revisit. Reasoning: only the budget prices the stall above the prize without weakening the deterrent. Revisit: with the host's operator design (D-rework260-2) and CYC-6b's figures.

---

## 8. What this study did not check

- The weight of the late sweep (about 146 vB) and of K_h (about 125 vB) are computed here, not measured [R, U].
- The stall costs in 3.1b apply 5.4's measured per-block cost model to a commitment-only path; they are not a regtest run of LH-1 (LS-3 is).
- The wait-out floors in 3.1 reuse `CLAIM-SAFETY.md` 4.2's measured levels and are approximate; the ladder's nLockTime steps shift them slightly.
- Whether any design-2 factory saved under spare rule 0 and holding a balance is live (4.3).
- The exact signing flow of the host's commitment in `channel.md` (4.9).
- Ark, DLC and Spilman were checked from earlier reads and general knowledge, not re-read (3.11).
- The timed layer (`full-scope/03`), where states are replaced and kickoffs return: LH-1's height L and K_h's interaction with Decker-Wattenhofer delays need their own pass.

---

## 9. The owner's question

**LH-1 (b) or LH-1 (a)?** Both close B-28 at the same cliff (commitment confirmed by E − D_late − 1).
- **Costs, the same for both:** the host's commitment deadline moves from E − 10 to E − 161 at S_host's floor of 17, or to **E − 216 at the proposed default S_host = 72** (206 blocks, 1.43 days earlier; absorbed by E's placement: a vanished host's members wait 206 blocks longer, at most 4.3% more ladder factory-time).
- **(b) adds:** a per-update backup of one 33-byte point; an honest host whose sweep misses its slack (55 blocks at the default) loses its whole `to_local`.
- **(a) adds:** host signatures on every update and in the member's backup; that host keeps about half instead. (a) gives no other protection.
- **The hostile-member bound, needed under both:** the stall's prize is the whole `to_local` (up to 100,000 sat per T1 channel). At climb budget 0 it costs the member about 1,200 to 26,100 sat; at 25% / 90% more than 5 × the stake. Proposed: the forced exit's commitment step never runs at budget 0, default 25% / 90%.
- **Recommendation: (b)**, with S_host = 72 and the budget floor.
