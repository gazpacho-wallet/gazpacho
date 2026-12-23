# Replacement cycling: the direction, reviewed, and a recommendation

Design review, draft 2 (fix round 1), 2026-12-19 (job cyclestudy). **SAFE lane, documents only.** No spec text, code or test changed. Proposed, for review and the owner.

**Built on tentative owner decisions (2026-12-07), and on the claim-safety design (`CLAIM-SAFETY.md`, PR #310, still open, not yet on main).** If #310 changes before it merges, sections 1, 3 and 5 must be re-checked. #310 merges a design: its pieces (CE-1 to CE-5, SG-1, SG-2, T-1 to T-3 and J-1, `CLAIM-SAFETY.md` 9.7) are not built. Until they are, main's member path is still the dated own route that #260 and B0-17 defend, and nothing here removes that defence (7.1 item 4).

**Scope.** The first milestone's advanceless design-2 trees (today's tree T and the solo tree of #309), as in `CLAIM-SAFETY.md`. Shared leaves and liquidity sales (`full-scope/02`) chain pseudo-Spilman steps and replace no state; they are not blocked by anything here, and 6.3 names the one surface they add near E for 02's own review. The optional timed layer (`full-scope/03`, the only part of the plan with Decker-Wattenhofer states; moved to 1.1 by the coordinator's tentative OD-4, 2026-12-14) is not covered. Section 6.3 says why it needs its own study, starting from the designer's old-state poison.

**Marks.**
- **[S]** The designer's posts. 1143/13 and 1242/1 were read first-hand (`delvingbitcoin.org/raw/`, 2026-12-19) for sections 0 and 6.3; other citations are as `CLAIM-SAFETY.md` gives them.
- Reference documents: `owner-decisions-2026-12.md`, `superscalar-win-docs-2026-12-06.md`, the trust audits and the decision register. `CORRECTIONS.md` was lost with the old build server; where this review would cite it (the burn and the poison, 6.3), it cites `KNOWLEDGE-BASE.md` 9 and 10 instead.
- **[C]** Code or spec on main at `c70275c8`, or on a named branch (`claim-safety`, `cycling-b014-b015`).
- **[V]** Prior art read at the cited URL on 2026-12-19.
- **[I]** Prior art inferred, not stated at the source.
- **[R]** Reasoned here.
- **[M]** Measured, carried over from the PR named.

---

## 0. The answer

**Most of what the direction asks for becomes true once #310's pieces (CE-1 to CE-5, SG-1, SG-2, T-1 to T-3, J-1; `CLAIM-SAFETY.md` 9.7) are built and tested, but for a different reason than the direction gives.** #310 itself is a design; until those pieces exist, the member still goes first and today's defences stay.

Cycling needs a transaction with a deadline, plus an output (its own or an unconfirmed parent's) that someone else can spend before it confirms (section 1). #310's design removes both from every member claim that still runs in the first milestone, with one exception it states itself (below):
- The member's claim spends the host's confirmed commitment, and for D blocks nobody else can spend that output.
- The member's own commitment stays off chain for released payments (the hold). Under #310's recommended (b′), no payment has an open own route in practice (`CLAIM-SAFETY.md` 9.6).
- **The exception: the own route below p_min.** Once P-1 publishes, the tree steps' keyless anchors are a handle and h is a deadline. #310 says so (1.5, RC4-L1): fees above R for about 9 blocks during the path, natural or bought, lose the payment whole. Such payments are inside `UNPROTECTED_MAX`, and under (b′) the route practically never opens for a withheld payment (1.3).
- The channel's HTLC transactions are signed `SIGHASH_ALL` and carry anchors keyed to their broadcaster (`channel.md` CN-12, 5.3). That is the structural fix Lightning could not deploy: with anchors, its HTLC signatures had to be `SIGHASH_SINGLE|ANYONECANPAY` (section 2.5).

So, layer by layer:
1. **Layer 1, extended to the member's own commitment.** Sound, but it is not needed for 1.0, and it is not cheap:
   - It needs a script change: the host's direct timeout on the member's commitment carries `1 OP_CHECKSEQUENCEVERIFY` in the script (`channel.md` 4.3), so nSequence cannot delay it.
   - It does not cover coinless members. Their HTLC transaction has one fixed fee, so a quiet window does not help them bid.
   - Defer it (D-cycle-1).
2. **Layer 2.** Only parts of it defend a member:
   - Rebroadcasting the claim every block: yes, as cheap hygiene by the towers.
   - Watching the mempool for the payment secret: not for members, who are the final recipient and already hold it. It belongs to the host as a router.
   - "Alert when two servers see a conflicting spend": as written, it would never fire for a member, because no valid conflicting spend exists during the quiet window. Alert on chain facts instead (4.3).
   - "Pay more now": a coinless member has nothing to pay with, and the claim's ladder already offers everything up to the payment.
3. **Layer 3.** Drop #260's 25% / 90% member budget once #310's pieces are built: no member path is then left for it to defend, except the own route below p_min, which is inside `UNPROTECTED_MAX`. The member needs no cycling budget. (Rule (iv), the end-date payout contest bound of `exit.md` 6.4a, is not a cycling budget and is unchanged.)

   > **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. `UNPROTECTED_MAX` is then not a budget for incoming payments below their protection level: a released one is counted in E_rel and bounded by C2 alone, and it can exceed 10,000 (`NO-REFUSALS.md` 2.4, 2.5). Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14). "Inside `UNPROTECTED_MAX`" here and elsewhere in this note (0, 1.3, 5.1, 7.1, 10) describes the merged rules; the text is kept as written.

   - **But #310's own claim ladder is a climb from the payment** (up to p − 330), and it must stay uncapped. Capping it at the 10,000-sat fee cap would let a host that waits keep any payment above 10,330 sat in up to 17% of 30-day lives in 2024–2026 and up to 37% since 2017 (upper bounds from #310's necessary condition; about 10% in 2024–2026 allowing for when the capped top rung matures; section 5).
   - The ladder is not what the owner rejected. It rises with time, never with an attack. In a calm market it pays a few hundred sat. Only the host's choice of moment can make it pay more, and that costs the host more than the member burns (#310 4.3).

**The main problems found in the direction** (each is in sections 3 to 6):
1. The anchors' 1-block CSV is not "the same idea". It is a symmetric pinning fix for the CPFP carve-out (BOLT 3), and it gives nobody a head start [V].
2. #260 does not defend coinless members at all: with no wallet coin it falls back to the fixed-byte anchor-only child. Its member-side climb defends exactly the route #310 retires.
3. **The real remaining cycling exposure is the host's**, as a router and on its own forced exit, against a payee member colluding with a payer. The host's commitment is cyclable through its keyless anchor and through the member's no-CSV output on it (`channel.md` CN-D4). The host's money defending the host's money is the host's business, so this is where #260's machinery belongs.
4. **The optional timed layer (`full-scope/03`) reopens the race** that #310 closes. An older Decker-Wattenhofer state becomes valid a fixed number of blocks after the newer one, and its answer, the old-state poison (1242/1), must itself confirm before the old state's CSV path matures while every client output on it can take its child slot (6.3, D-cycle-8, [CRITICAL]). Shared leaves and sales do not have these states: their pseudo-Spilman steps are chained, never replaced.

**Recommendation in one paragraph** (section 7). For 1.0's first milestone:
- adopt #310 as the member's whole cycling answer;
- add tower rebroadcast of the claim every block, and alerts on chain facts;
- drop the member budget and the B0-17 cap for members, in the balance gate only once #310's pieces and the hold test exist (`UNPROTECTED_MAX` governs until then);
- rework #260 into the host's defence on the host's coins: the fresh-txid push, the carried climb, the split budget and the secret scan, under a host-set budget;
- defer the script change (layer 1 extended) and covenant ideas;
- open a separate study of the timed layer, starting from its poison, before that layer is built (shared leaves and sales are not held back).

---

## 1. What cycling needs, and where it can still happen

### 1.1 The two conditions

A replacement-cycling theft needs both of these [R, from 2.1]:
1. **A deadline.** The victim's transaction must confirm by a height, or a competing spend takes the money.
2. **A spendable handle.** While the victim's transaction, or its unconfirmed parent, sits in the mempool, someone else can spend one of its outputs or inputs:
   - by a conflicting spend of the same output (Lightning's HTLC preimage-versus-timeout case), or
   - by taking a child slot (TRUC sibling eviction on a keyless anchor, or any output with no relative lock),

   and can later make that spend disappear by double-spending its other input.

Take away either condition and there is nothing to cycle. A transaction with no deadline can only be delayed. A transaction that nobody else can touch before it confirms can only be outbid by the market, which is a fee question, not cycling.

### 1.2 Every output of the first milestone, after #310

| Output (in mempool or as an unconfirmed parent) | Handle for someone else? | Deadline for whom? | Cyclable? Against whom? |
|---|---|---|---|
| A tree transaction's P2A anchor (`exit.md` P2) | **Yes, anyone** | Member: none for its balance (payout at E, `exit.md` 4.4); none for an incoming payment under #310's hold. **Host: yes** (its forced exit before E; its router deadline) | **Against the host.** Against a member only on a route #310 no longer takes (1.3) |
| The host's commitment: P2A anchor | Yes, anyone | Host (router deadline, exit before E) | **Against the host** |
| The host's commitment: the member's `to_remote`, key path, no CSV (CN-D4) | **Yes, the member** | Host | **Against the host**, by the member (CN-D4 already notes the child slot) |
| The host's commitment: payment outputs | No: the member's direct claim has `1 CSV`, and the host's HTLC-timeout needs a confirmed parent (TRUC) | — | No |
| The member's commitment: its anchor, keyed to `A_m` | No (4.4: every other output has `1 CSV`, or needs a secret for a current state) | Member (only if published: the hold forbids it for released payments) | No |
| An HTLC transaction (either side), `SIGHASH_ALL`, keyed anchor | Only by a conflicting spend of its input, the payment output | See the next two rows | Not by sibling eviction; the conflicting spend is the only handle |
| The member's claim on the host's confirmed commitment (#310 ladder) | **None for D blocks** (`CLAIM-SAFETY.md` 1.4) | Member: confirmation + D | **No** |
| The host's HTLC-timeout on its own commitment (a payment to a member), nSequence D | **Yes, the member's direct claim with the secret**, which the member can fund from its own coin and then double-spend | Host: its upstream expiry | **Against the host: the classic attack.** The member colludes with the payer |
| The host's direct timeout on the member's commitment (`1 CSV` + CLTV) | The member's HTLC-success | Host | Against the host, but only if the member publishes its own commitment (the member's choice) |
| Payouts at E (nSequence 1, anchor) | P2A as for tree steps | None for what the member is owed: if a host commitment wins after E, the member is paid by `to_remote` and the ladder. The channel payout pays capacity c and the host's commitment pays b, so the surplus c − b is contested (`exit.md` 3.4, 6.4a) | Delay only for what is owed. The surplus contest is bounded by rule (iv) (owner, 2026-12-17), which is unchanged and is not a cycling budget |
| A revoked host commitment: the member's penalty on `to_local` (`channel.md` 4.3, 5.1) | None: the host's delayed path waits `to_self_delay` W after confirmation | Member: W after confirmation | **No**: quiet window W |
| A revoked host commitment: the member's penalties on its payment outputs and on the host's second-stage outputs (#306 ladders) | None: a host HTLC transaction on a revoked state moves the race to its second-stage output, which waits W too | Member: W after each confirmation | **No**: quiet window W |

### 1.3 What #310 changes for members, stated exactly

Before #310 the member went first: its tree path, its own commitment and its HTLC-success all had to confirm before the payment's expiry h. The tree steps' keyless anchors were the handle, h was the deadline, and that is exactly what #260 and `exit.md` 5.4 were built against.

After #310:
- **Payments of at least p_min.** The member never publishes its own commitment (the hold, `CLAIM-SAFETY.md` 1.5). It may publish its tree path up to the channel output (the drop), but nothing depends on when that confirms. The deadline is gone: the member's claim waits for the host's commitment, and for an unspent channel output the payout at E pays the member.
- **Payments below p_min.** The own route exists only while it is open (window left, estimate at most R/2). Under the recommended (b′) that is almost never the case (9.6). When it is taken, see the next bullet.
- **If the own route is taken, it is a member path with both conditions.** #310 limits when P-1 fires (only while the route is open, never at or after `go_on_chain_by(h)`), but has no rule that stops a P-1 already under way before the commitment. During the path a coin-holder's bump of a tree step's keyless P2A child is a handle, and h is the deadline. #310 states the outcome (1.5, RC4-L1): fees above R for about 9 blocks during the path, natural or bought, push it past h, the host's direct timeout wins, and the payment is lost whole. This review does not add a rule against it: such payments are below p_min and inside `UNPROTECTED_MAX`, and under (b′) the route closes before the drop's grace ends, so a withheld payment practically never takes it (#310 D-claimsafe-24). Under #310's option (b) it is real. (An abort, publishing the commitment only while the tip is still before `go_on_chain_by(h)`, would close it; it is #310's to consider, not proposed here.) The member's commitment and its HTLC-success cannot themselves be cycled once published: keyed anchors, `SIGHASH_ALL`, and no other early-spendable output (4.4). The host can still replace the member's commitment in the mempool with its own. That is not cycling: the host's commitment then carries the payment into the ladder.
- **Outgoing payments** (the member pays) carry no race for the member. If the host holds the secret, the payment succeeded. If it does not, it has no competing spend, and the member's refund comes by timeout or at E.

**So, once #310's pieces are built, no first-milestone member transaction has both a deadline and a handle, except on the own route below p_min** (above; inside `UNPROTECTED_MAX`) [R]. This rests on the hold being kept in code (7.1 item 6), on #310's pieces being built and tested (9.7), and on one honest tower (#310 0). What is left is the market (fees above the claim's rung) and the host's choice of moment, both treated in `CLAIM-SAFETY.md` 4. This review checks that claim against each layer, and looks for where it fails.

---

## 2. Prior art (required section)

Everything here was read on 2026-12-19. gnusha.org refused automated fetches, so mailing-list posts were read on the mail-archive.com and mirror.b10c.me mirrors.

### 2.1 The attack as disclosed

- **Disclosure.** Antoine Riard, bitcoin-dev and lightning-dev, 16 October 2023, "All your mempool are belong to us". Found in December 2022, not seen in the wild. CVE-2023-40231 (LDK 0.0.118), -40232 (Eclair 0.9.0), -40233 (LND 0.17.0-beta) and -40234 (Core Lightning 23.08.01) [V: https://go.mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13008.html, Ziggie's reply, which quotes the disclosure in full]. The CVE records were reserved and never published (`THREAT-MODEL.md` 2.9).
- **Mechanics** [V: Optech newsletter 274, https://bitcoinops.org/en/newsletters/2023/10/25/; msg13008]:
  1. Bob forwards A → B → C, and the B–C payment goes on chain at its timeout.
  2. Bob broadcasts his HTLC-timeout.
  3. Mallory (C) replaces it with a preimage spend that also spends an unrelated unconfirmed parent.
  4. She then double-spends that parent, which evicts the preimage spend too.
  5. She repeats this until the A–B payment expires, and A's side times out upstream.
  6. Mallory claims with the preimage later, and Bob loses the amount.
- **Why anchors made it work on both sides.** With anchors, BOLT 3's HTLC signatures use `SIGHASH_SINGLE|SIGHASH_ANYONECANPAY`, so the broadcaster can add inputs. Corallo: "with anchor channels the attack can be performed by either side of the closure" [V: quoted in https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13048.html]. ZmnSCPxj described the pre-anchor asymmetry: a fixed-fee 2-of-2 timeout against a success path the receiver can bump alone [V: https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13007.html].
- **Only forwarders are at risk**, and the attacker needs a channel with the victim [V: Optech 274].
- **The cost model.**
  - Each replacement must pay more absolute fee than the one it replaces, but the attacker pays only for what confirms.
  - Optech: a payment is safe up to a bit below x·y·z, where x is the attacker's cost per cycle, y the defender's blocks and z the effective rebroadcasts per block.
  - Optech: if the honest spend sits in miners' mempools 1% of the time, a 70-block delta gives the attack about a 50% chance of failing [V: Optech 274].

### 2.2 What each implementation shipped

| Implementation | What it shipped | Verified |
|---|---|---|
| **LND** | Mempool watching for preimages in the HTLC timeout resolver, already in 0.16.1-beta (April 2023): "the HTLC timeout resolver will now monitor mempool for faster preimage extraction". Osuntokun says LND's relevant mitigations were all in 0.16.1, which conflicts with the disclosure's "0.17.0", and that 0.17.1 would use `gettxspendingprevout`. **0.18.0** rewrote the sweeper with deadline-aware budgets: by default 50% of the HTLC value, a linear fee function, an 80-block delta. Morehouse estimates the attacker "must generally spend at least 20x the value of the HTLC", nearer 200x with LND's rebroadcast every minute. He also notes that review of the new sweeper found several serious bugs | [V] release notes 0.16.1 (https://github.com/lightningnetwork/lnd/blob/master/docs/release-notes/release-notes-0.16.1.md); msg13005 (https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13005.html); https://delvingbitcoin.org/t/lnds-deadline-aware-budget-sweeper/1512; Optech 2025-03-21 |
| **Eclair** | Mempool watching for preimages "since its very early versions" via bitcoind ZMQ (Teinturier). Aggressive rebroadcast in 0.9.0 per the disclosure. The 0.9.0 release page does not mention it. Default `cltv_expiry_delta` 144 already; no change found | [V] https://mirror.b10c.me/lists/bitcoindev/CACdvm3N+R1KqQx6r-s0eBw111B7uhM=8yguSkggOsth_cZZC5w@mail.gmail.com/raw; [V] no mention at https://github.com/ACINQ/eclair/releases/tag/v0.9.0 |
| **LDK** | 0.0.115 made rebroadcasting "substantially more aggressive" (timer-based). 0.0.118 "expands mitigations against transaction cycling attacks to non-anchor channels" (re-signed before rebroadcast, #2667), and adds that "no mitigations which exist today are considered robust to prevent the class of attacks". No mempool preimage scan found | [V] https://raw.githubusercontent.com/lightningdevkit/rust-lightning/main/CHANGELOG.md |
| **Core Lightning** | Aggressive rebroadcast is credited only by the disclosure; no changelog line found. 23.08 has "We will close incoming HTLCs early if the outgoing HTLC is stuck onchain long enough", which limits the upstream exposure [I: relevant] | [V] https://github.com/ElementsProject/lightning/releases/tag/v23.08.1 and its CHANGELOG |
| **All** | Defaults at disclosure: Eclair 144, Core Lightning 34, LND 80, LDK 72. LND's 80 came in 0.16.1 ("increased from 40 blocks to 80"), the release Osuntokun says carried its mitigations; no other default change was found | [V] defaults in msg13008; [V] LND 0.16.1 release notes; [I] that no other changed, from not finding one |

**What these do and do not stop** [V unless marked]:
- **Rebroadcasting** makes the attacker pay per cycle, possibly several times per block. It does not stop an attacker well connected to hash rate (Corallo, msg13028: https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13028.html).
- **Mempool scanning** works only if the victim's own node sees the preimage spend before it is replaced. Corallo notes that an attacker can find the victim's node, which often shares the Lightning node's address, and feed it directly (msg13028). A spend sent privately to miners is never seen [I].
- **Deadline-aware fee escalation** (Ziggie, Morehouse) raises the cost, but the victim may burn a large share of the payment (msg13028). Ziggie: "When you cycle this 144 times you will be at a heavy loss" (msg13008). This is the pattern #260 adopted and the owner rejected for members.
- **Longer deltas** add blocks to y in Optech's model.
- **Corallo's view:** "the only fix for this issue will be when miners keep a history of transactions they've seen". It is "a policy bug" to fix at the Bitcoin Core layer (msg13048), and presigning many fee rates is too much overhead (msg13028). Teinturier agreed that more fundamental work "most likely needs to happen at the bitcoin layer". Optech quotes Osuntokun calling it "a rather fragile attack" (his post itself was not reachable: [V via Optech only]).
- **Peter Todd** proposed presigned fee variants from 1 to 1,024 sat/vB, so that the preimage spend cannot add inputs, and `OP_EXPIRE` ([V via Optech 274], which cites Todd's own posts; msg13046 discusses anchors only and is not their source). A "not practical" cost argument attributed to him was **not found**.

### 2.3 Bitcoin Core

| Proposal | Status (2026-12) | Verified |
|---|---|---|
| A replacement cache: keep replaced transactions and re-try them (Riard, issue #28699, "[brainstorm] replacement cache…", 21 October 2023) | **Never a PR.** Closed by its author on 19 February 2025 | [V] https://github.com/bitcoin/bitcoin/issues/28699 |
| Single conflicting transaction for RBF (Todd, #29297) | **Not a cycling mitigation:** it targeted replace-by-feerate's infinite-cycle problem. Morehouse first suggested it might help with Lightning cycling, then stated it would not. Todd closed it unmerged, saying "the exploit this was meant to solve doesn't actually exist" | [V] https://github.com/bitcoin/bitcoin/pull/29297 |
| TRUC / v3 (#28948, merged February 2024), sibling eviction (#29306, March 2024), ephemeral dust (#30239, November 2024) | Merged; **they address pinning, not cycling**. Optech: v3 relay does not prevent replacement cycling. Sibling eviction is itself the handle on a keyless anchor (1.2) | [V] Optech 274; PR pages |
| P2A (pay-to-anchor) | Merged (Core 28). It lets anyone cycle, but only the counterparty profits, and the existing Lightning mitigations work as well | [V] https://bitcoinops.org/en/newsletters/2024/08/09/ |
| Cluster mempool | Riard reports a re-test of his miner-template variant on the cluster-mempool development branch (29.0-dev, January 2025); no results published. #310 places cluster mempool in Core 31.0 | [V of the claim only] https://delvingbitcoin.org/t/full-disclosure-replacement-cycling-attacks-on-bitcoin-miners-block-templates/1405 |

No mitigation of cycling itself has been merged into Bitcoin Core as of December 2026 [V for the searches above; I for "none anywhere"]. The direction's "a proposed Core fix (keep evicted transactions and retry) was not merged" is right, with one detail: it never got past an issue.

### 2.4 Protocol-level proposals

| Proposal | What it does | Status | Verified |
|---|---|---|---|
| **Anchors' 1-block CSV** on every non-anchor output (BOLT 3, `option_anchors`) | Keeps every output but the anchors unspendable while the commitment is unconfirmed, so the CPFP carve-out cannot be pinned through them. **Symmetric:** both sides wait one block, so nobody gets a head start | Deployed. **Anti-pinning, not anti-cycling.** BOLT 3, under the anchor-pinning text: "This is also the reason that every non-anchor output on the commit tx is CSV locked" | [V] https://github.com/lightning/bolts/blob/master/03-transactions.md |
| **`SIGHASH_ALL` HTLC signatures** | No added inputs on the preimage spend, so it cannot be double-spent away | Prevents the attack, but is incompatible with anchor channels' fee model. Corallo considers walking back anchor outputs not viable (msg13048, which does not name `SIGHASH_ALL`) | [V] msg13048; Bitcoin Magazine's postmortem (the `SIGHASH_ALL` source), https://bitcoinmagazine.com/technical/postmortem-on-the-lightning-replacement-cycling-attack |
| **`OP_EXPIRE`** (Todd; mpch prototype) | Ends the preimage path before the timeout path opens | Needs a soft fork. Draft Core commit, nothing merged, encoding unresolved. instagibbs: "you can not emulate otherwise" | [V] https://delvingbitcoin.org/t/op-expire-mitigating-replacing-cycling-attacks/1282 |
| **Zero-fee commitments** (BOLTs #1228, feature 40/41) | v3 commitments with ephemeral anchors | Merged 4 May 2026. Pinning and fees; does not address cycling | [V] merge; [I] cycling, from Optech's v3 statement |
| CSV on the preimage path, an "HTLC-timeout delay", CTV/APO/CSFS fixes | — | **No BOLT PR or concrete proposal found** | Searched, not found |

### 2.5 What this means for Gazpacho

1. **Gazpacho's channel already has the fix Lightning could not deploy.** HTLC transactions are `SIGHASH_ALL` (CN-12), with fixed txids and keyed anchors (5.3). No side can add an input to the other side's HTLC transaction, and nobody but its broadcaster can attach a child [C]. The handle is left only where a party has a single-key spend: the direct claims and timeouts with `1 CSV`, and the keyless anchors.
2. **#310's nSequence D is new** [R]. The closest prior art is Lightning's `to_self_delay` on the broadcaster's own output, which is an asymmetric delay but not on an HTLC race. The anchors' 1-block CSV is not the same idea: it is symmetric and fixes pinning. No implementation or BOLT proposal delays one side of an HTLC race by a fixed number of blocks after its commitment confirms (searched, not found).
3. **The deployed Lightning mitigations protect forwarders**, and in Gazpacho the forwarder is the host. They map onto the host's defence (section 6.2), not the member's.
4. **No real-world exploitation has been reported** as of late 2026. Riard reported none at disclosure, and no later credible report was found [V; one vendor glossary, https://www.spark.money/glossary/replacement-cycling, says no verified theft as of mid-2026 (single source, not checked further)]. No peer-reviewed cost analysis was found. The only analyses are Riard's paper, Optech's x·y·z model and Morehouse's 20x to 200x estimate.

---

## 3. Layer 1 extended to the member's own commitment (question 1)

### 3.1 Which paths would need the delay

"Holder" means the side that broadcast the commitment. A payment **to the member** is offered by the host; a payment **from the member** is offered by the member.

| Commitment | Payment | Member's spend | Host's spend | Delay today | Needed for the member? |
|---|---|---|---|---|---|
| Host's | To the member | Direct claim: secret + member key + `1 CSV` | HTLC-timeout (2-of-2, lock time h) | **nSequence D, set by the member's signature (#310)**. No script change | Done |
| Member's | To the member | HTLC-success (2-of-2, `SIGHASH_ALL`, keyed anchor) | Direct timeout: `<host> CHECKSIGVERIFY 1 CSV VERIFY <h> CLTV` | `1 CSV` **in the script** | Only if the member's commitment is ever published with a released payment on it: the hold forbids that |
| Member's | From the member | HTLC-timeout (2-of-2) | Direct claim with the secret, `1 CSV` | — | No: if the host has the secret, the payment succeeded |
| Host's | From the member | Direct timeout, `1 CSV` + CLTV | HTLC-success (2-of-2) | — | No (the host's risk; 6.2) |
| Second stage, both sides | — | The member's HTLC-success output: `to_self_delay` (`W_host`) | — | Revocation window only | No: a confirmed HTLC-success is final |

So the extension is exactly one script leaf: the host's direct timeout on a payment the member received, on the member's commitment. It would become `<host> CHECKSIGVERIFY <D> CSV VERIFY <h> CLTV`.

### 3.2 Is it sound?

**For the race, yes** [R]. The host's direct timeout would become valid at max(h, t_m + D), where t_m is the height at which the member's commitment confirms. For D blocks after that, only the member's HTLC-success can spend the output: the revocation key path needs a secret the member never reveals for a current state. That is the same quiet window as #310's.

**It is not enough by itself, for three reasons:**
1. **The coinless member cannot bid in the window.**
   - The member's HTLC-success is a 2-of-2 with one signature per commitment number (CN-13). Its fee is fixed: zero plus a 330-sat anchor, about 1.1 sat/vB, or `commit_feerate` inside under #310 5.3.
   - The ladder works on the host's commitment because the member's direct claim needs only the member's key. On its own commitment the member cannot ladder without the host signing many HTLC-success versions, which owner decision 3 forbids (no multiple pre-signed rates; `CLAIM-SAFETY.md` 5.2, "considered, not adopted").
   - So the window protects a coinless member only if blocks clear at its fixed rate within D. A natural stretch above R for D blocks, or one bought spike priced per host, takes it (`CLAIM-SAFETY.md` 1.3 item 6: 6.95 BTC at R = 5 robs every such member of the host at once).
2. **A coin-holder can bid, but only by spending its own coin.** That is the climbing budget the owner rejected, unless the bid is held to the ordinary fee under the cap (section 5).
3. **The hold is still needed** for coinless members, and for coin-holders above what their capped bid covers. So the extension does not simplify the rules. It adds a second protected route beside the hold.

**What it does buy** [R]:
- **A safety net.** A member commitment published by mistake (a bug, a button, a stale device after a restore that W2 failed to stop) no longer loses the payment one block after h. It gets a D-block window at its fixed rate.
- **Liveness for coin-holders,** who could claim a released payment without waiting for the host's commitment or E, at an ordinary fee.

### 3.3 What it costs

| Cost | Figure | How |
|---|---|---|
| Route deadlines (`cltv_expiry_delta`) | **None beyond #310.** The host's route-hint delta under (b′) is 46 + 152 + 144 = 342, which already covers its tree window, margin and D (`CLAIM-SAFETY.md` 9.6). The member's commitment can confirm no later than the host's own could, because the host can broadcast its commitment as soon as the channel output confirms; the member cannot hold t_m later than that, short of pinning the channel output, which #310's ordering already faces | [R] |
| Host capital time | When the member's commitment is the one that confirms, the host's refund of a failed payment waits D − 1 = 143 more blocks than today (about a day) | [R] |
| Payers (interoperability beyond the host) | None beyond #310's 394 blocks on the last two hops under (b′). The script is internal to the factory channel, and ordinary Lightning peers see only the host's route hint and the invoice's final delta | [R]; payer caps in `CLAIM-SAFETY.md` 9.6 [P] |
| Spec | `channel.md` 4.3 (the received-payment leaf on the member's commitment), departure D15 (simple taproot channels' scripts no longer used byte for byte), new test vectors (18), CN-14's checks, and `watchtower.md` only if the tower ever builds host-side spends (it does not). The host's penalties against a revoked member commitment use the key path, so they are unchanged in form, though the output key changes with the leaf | [C] |
| Merged work | **Penalty ladders (#306):** the member's rungs spend the host's commitments, unchanged. The host's penalties against the member are built by the host from the new output key: no conflict. **Solo tree (#309):** the channel scripts are the same on the last tree transaction: no conflict | [C] |
| The designer | His posts do not specify the channel scripts beyond Poon-Dryja channels at the leaves. His MUST is about dropping the construction, not the commitment (1143/16:138-140 [S]). No conflict found [R] | [S] via `CLAIM-SAFETY.md` 1.4 |

### 3.4 Verdict on layer 1

- **Extended to the member's own commitment: sound but deferred** (D-cycle-1). It removes no rule. It does not protect coinless members, who are the ones the owner's requirement is about. It costs a script departure and test vectors. Its gain is a safety net, which a test that the hold is never broken also buys (#310's 1.5 table of every publishing path).
- **Extended to the host's side** (the mirror: the host signs the member's HTLC-timeout with nSequence D): this protects the host, not the member, and costs the member a day's wait on refunds. It is the host's option, treated in 6.2 (D-cycle-6).

---

## 4. Layer 2 in our setting (question 2)

The setting: the host is the likely attacker, members are often coinless, and members are often offline.

### 4.1 Which parts defend

| Part | Defends a member? | Defends the host? | Keep? |
|---|---|---|---|
| **Rebroadcast every block with a fresh transaction** | **Partly.** The member's claim cannot be cycled (1.2), so there is nothing to defend against. But mempools drop low-rate transactions when full, and a rung sent once may be gone. #310's ladder rungs are distinct transactions by construction; the tower should re-send the highest valid rung every block to at least two servers outside the host's operator. Re-sending the same bytes is fine where no conflict exists [R] | **Yes**: the host's HTLC-timeout and its commitment's child face the classic attack (1.2). Fresh txids matter there, because a node that already knows a txid does not announce it again (`THREAT-MODEL.md` 2.9) | Yes, both. Cheap |
| **Longer deadline margins** | Not needed: the member's deadline is the host's commitment + D, or E, not h (1.3) | **Yes**: the host's M_spike (152) in its route-hint delta under (b′) is its margin | Already in #310 (b′); (c′) removes it at the host's choice |
| **Watch the mempool for the payment secret** | **No.** The member is the final recipient and already holds the secret. When the member pays, a secret seen in a host claim is only an early proof of payment | **Yes**: the classic attack must show the secret in some mempool every cycle. Scanning several servers outside the attacker's reach catches it unless the attacker sends privately to miners (2.2) | Move to the host (B0-16 becomes host-side) |
| **Detect and alert** | Yes, but on chain facts, not on mempool conflicts (4.3) | Yes, as telemetry and an operator alert | Redesign (4.3) |
| **"Pay more now"** | **No** for a coinless member: it has nothing to pay with, and the ladder already reaches p − 330. For a coin-holder it is the climbing budget the owner rejected, unless it is an explicit, one-off ask under the fee cap (FC-3) | — | Only as an explicit ask for coin-holders (D-cycle-4) |

### 4.2 Why "two servers see a conflicting spend" never fires for a member

During the quiet window, no spend of the member's payment output other than the member's own rungs is valid (1.2). A "conflicting spend" seen there would mean one of three things:
- (a) A server lying. Host-run servers are excluded by the two-server rule, but a lie needs no valid transaction at all.
- (b) The member's revocation secret for a current state has leaked: a key compromise.
- (c) A bug.

None of these is "someone is interfering with your payment claim". After D, the host's HTLC-timeout becomes valid. By then the attack is not cycling. Either the market won: the claim's rung was below the clearing rate for D/2 or more blocks. Or the claim was suppressed: blocks cleared at or below a matured rung and still left it out, because the towers were not broadcasting (dead, or host-run: #310 6.3), miners censored or were bribed (#310 1.4), or the member was eclipsed. The member sees both in block data without any mempool watching, and in the second case its own broadcast helps (A2b below).

So as written the alert is either silent or false. A host that wanted to frighten members into paying could feed a single server's mempool a fake conflict. The two-server rule stops that only if both servers are outside the host's operator.

### 4.3 Detection and alerts, redesigned

**Principle.** A defensive action (broadcasting a rung, a fresh child, settling upstream with a secret) needs **one** source, because acting is free or bounded. A person-facing **alert** needs **two** sources outside the host's operator, or the member's own node, and a confirmed chain fact wherever one exists. Mempool observations are telemetry, never by themselves a reason to ask a person to pay.

**Member alerts (first milestone)**, each shown when the wallet runs, and through the tower's channel when the tower can reach the member:

| Event (chain fact) | Alert text (draft) | Offer |
|---|---|---|
| A1. The host's commitment confirmed with a released, unsettled payment on it | "Your host closed your channel while your payment of X sat was being settled. Your claim is being sent. It can be claimed until block N (about one day), if it confirms by then. Its fee rises from a few sat up to at most X − 330 sat if fees stay high." For p < p_min, add: "This payment is in your unprotected amount." With no tower acknowledging the ladder, add: "Keep this wallet open until it confirms." | None needed |
| A2. The claim is unconfirmed at D/2 after A1, and the clearing rate has stayed above its current rung | "Network fees are above what your claim pays. If it does not confirm by block N, your host can take back X sat." | **Coin-holder:** "Add up to F sat from your wallet" (an explicit ask; FC-3; never automatic). **Coinless:** none. The text says the claim already bids up to the whole payment |
| A2b. After A1, k blocks (k = 3) whose lowest included package rate is at or below the highest matured rung, with the claim still unconfirmed | "Your claim is not being mined although network fees allow it. Your tower may be down, or the claim is being left out. Your wallet is sending it itself." | **Action, not a person's choice:** the wallet broadcasts the highest matured rung itself to its servers outside the host's operator, every block while it runs. Counted per tower in the wallet's tower health |
| A3a. The host's HTLC-timeout confirmed after D (a valid spend) | "Your payment of X sat was lost: your claim did not confirm by block N, and your host's refund of the payment did." Then the reason the chain shows: "Network fees stayed above what your claim paid from block A to block B", or, if A2b fired, "Your claim was not mined although fees allowed it from block A to block B." Never "a bug" | None; the loss is recorded in the history with its blocks |
| A3b. Any other spend of the payment output (not one of the member's rungs, not the host's HTLC-timeout after D), seen confirmed, or in two independent mempools | "Unexpected spend of your payment output. Please report this." (not valid as specified: a bug or a leaked key) | Report |
| A6. A revoked host commitment confirmed | "Your host published an old state of your channel. Your penalty claim is being sent." | None needed; the penalty ladder (#306) runs |
| A4. The claim confirmed | "Your payment of X sat is in your wallet, less F sat in fees." | — |
| A5. A released payment stays unsettled and the drop runs (`CLAIM-SAFETY.md` 1.5) | As #310 | As #310 |

A host that withholds and never closes produces no chain fact; #310's `payment_unsettled` covers it. Nothing here can show a member that its own view of the chain is stale or eclipsed, beyond A2b's sign that its claim is left out. A3a is a real loss and is never presented as a bug: for a payment of at least the life's floor it means suppression (A2b) or a tower failure; below it, the market.

**False positives and how each is excluded:**
- **The member's own rungs replacing each other.** Rungs are known txids; they never count.
- **Reorgs.** A1 and A4 wait one confirmation and are re-checked after a reorg.
- **Servers with different policies** (full-RBF, minimum fee, mempool size). Only chain facts alert, except A3, which needs two servers.
- **A host-run server.** Never one of the two sources (`watchtower.md` 7.2, `exit.md` 4.6).
- **Ordinary fee rises.** A2 is a fee fact, not "interference", and the text does not accuse anyone.
- **A2b and package rates.** A low-rate parent mined with its child counts at the package's rate, so A2b compares the rung with the lowest package rate in the block, not the lowest single transaction. A block with spare room and no low-rate packages counts as at or below the rung. A2b accuses nobody; it acts.

**Host side.**
- A secret found in any mempool spend of a payment output is acted on at once: settle upstream. It is checked by its hash, so one source is enough.
- An eviction of the host's child, or a conflict on its HTLC-timeout, pushes a fresh txid (the #260 engine).
- A "cycling suspected" counter (a conflict that later vanished, seen on two servers) goes to the operator's log and metrics, not to members.

### 4.4 Secret-watching for members: the edge cases

- **The member as payee** (the normal case): not applicable.
- **The member as payer:** a secret seen in the host's claim settles nothing for the member's money. It can show "paid" earlier. A convenience only.
- **Members never forward** in the first milestone. If member-to-member payments through the host ever become multi-hop through a member, this must be revisited (D-cycle-5).

---

## 5. Layer 3: is any bid budget still needed? (question 3)

### 5.1 The member's cycling budget: no

#260's budget (25% of the stake, 90% once late, ×2 per block lost) defends the member's dated path: its tree steps, its commitment and its claim, before h. Once #310's pieces are built (until then that path is main's, and the budget and B0-17 stay):
- **Payments of at least p_min** never take that path (the hold).
- **Payments below p_min** take it almost never under (b′) (`CLAIM-SAFETY.md` 9.6). When they do, a cycled or spiked tree step can push the path past h and lose the payment whole, as #310 RC4-L1 states (1.3). Those payments are inside `UNPROTECTED_MAX`; a budget for them would spend the member's money on payments the design already counts as unprotected.
- **Coinless members** never had #260's protection: with no wallet coin it sends the fixed-byte anchor-only child (#260's own "Owed" paragraph).

**So no member cycling budget is needed** (D-cycle-3). Drop #260's member-side climb. With it go its theft-cost figures (156,385 with the split budget, 22,347 with one shared budget, 1,829 with no climb). They described a route that no longer runs.

### 5.2 The claim ladder of #310 is a climb from the payment: keep it uncapped

The ladder rises by half per rung from 0.11 sat/vB, each rung locked a little later, up to p − 330 (`CLAIM-SAFETY.md` 5.1). Read literally, it is "spending the member's money to defend the member's money". So it needs to be checked against the owner's 2026-12-15 rejection.

**How it differs from what was rejected** [R]:
- **It climbs with time, not with an attack.** Nobody can cycle it, so an attacker cannot make it rise. Only the market can.
- **In a calm market it costs a few hundred sat:** the first rung at or above the clearing rate, at most 1.5 times it, on 152 vB. That is about 300 to 450 sat at 2 sat/vB. The median life's bound in 2024–2026 was 1,140 sat [M, #310 4.3].
- **The worst burn needs the host to choose a high-fee moment.** That costs the host about 1.7 times the member's burn, plus its path [M, #310 4.3]. The host gains nothing from it.
- **Lightning receivers do the same:** Core Lightning and Eclair let a claim spend up to the payment, and LND's 0.18 sweeper up to 50% by default ([V] Delving 1512; [P] `CLAIM-SAFETY.md` 7).

**What a cap would cost.** With the top rung capped at fee C, the host can keep any payment, of any size, by waiting until E for a stretch of D/2 = 72 blocks above C/152 sat/vB. That is #310's small-payment exposure, now applied to every payment, read at p = C + 330 [M, #310 4.2]. Every figure is an **upper bound**: #310's condition is necessary, not sufficient (#310 3). For the capped ladder it is looser still: about 17 rungs reach the cap, so the top rung matures near block 35 of D and must then be outbid for about 109 blocks, not 72; with H = 109 the same data give about 10% (9.6%) in 2024–2026 and 36% since 2017 (reviewer A's re-derivation with #310's loader, 2026-12-19; not re-run here).

| Cap on the claim's fee | Top rate | Lives in which every payment could be waited out: 2024–2026 | Since 2017 |
|---|---|---|---|
| None (#310: p − 330) | (p − 330)/152 | 0% for 100,000 sat, 5.7% for 50,000, 17% for 10,000 | 2.5%, 7.1%, 37% |
| **The fee cap, 10,000 sat** (`local-api.md` 19.2) | 65.8 sat/vB | **up to 17% (every payment above 10,330); about 10% allowing for the top rung's maturity** | **up to 37%** (about 36%) |
| 25% of p (#260's early budget) | p/608 | as a payment of p/4: about 17% at p = 40,000; between 5.7% and 17% at p = 100,000 | 7.1% to 37% |
| 50% of p (Decision D option (a); #310 D-claimsafe-13) | p/304 | as a payment of p/2: 5.7% at p = 100,000 | 7.1% |

A bought spike against a capped ladder costs D/2 × 10⁶ × C/152 sat: 47 BTC at C = 10,000. **It can rob every member above the cap in the same window, whatever their payment sizes**, provided the host has released, withheld and closed on each of them in that window (about 300 vB of host transactions each, #310 1.4). Uncapped, the price scales with each payment.

**Recommendation** (D-cycle-2):
- Keep the ladder uncapped, as #310 recommends.
- Present it to the owner as the one place where the payment pays for its own claim, which is what a Lightning receiver does, and not as a cycling budget.
- #310's p/2 option stays the owner's alternative, at the price of doubling p_min (#310 4.3 item 3).

### 5.3 If the owner still wants the payout-fee setting ("ordinary fee, capped") everywhere

The smallest bounded rule:
- Every member spend that carries a fee chosen now (a wallet child, a live re-signed rung) bids the estimate, never a climb, under the absolute fee cap (FC-1 to FC-3), with a fresh txid every block.
- The ladder's pre-signed rungs stay as #310 has them, since they are fixed at release (FC-0's logic: refusing saves nothing).

The theft cost this leaves, by path:
- **The member's claim on the host's commitment:** not cyclable, so cycling costs the host nothing because it does not work. The exposure is the market's, 5.2's "None" row.
- **An own-route small payment** (rare under (b′)): a cycled tree step costs the attacker about one honest bid per block, and can push the path past h and take the payment (#310 RC4-L1; 1.3). Inside `UNPROTECTED_MAX`.
- **Coin-holders' balance exits:** delay only.

So in the first milestone, once #310's pieces are built, the rule leaves **no member theft by cycling outside `UNPROTECTED_MAX`**: the only cyclable member path is the own route below p_min [R]. What it leaves otherwise is the market, listed in section 6.

---

## 6. What remains exposed after all three layers (question 4)

### 6.1 Members (first milestone), plainly

1. **Small payments** (below p_min, by default at least 50,000 sat): lost whole if the host waits until E for a natural stretch above (p − 330)/152 sat/vB lasting 72 blocks. In 2024–2026 that was possible in up to 17% of 30-day lives for 10,000 sat and 5.7% for 50,000; since 2017, 37% and 7.1% (upper bounds, #310 3) [M, #310]. D = 288 would lower them (D-cycle-9). They are counted in `UNPROTECTED_MAX`. **Not cycling.**
2. **The burn:** up to p − 330 at a moment the host chooses. The worst life lost 115,368 sat in 2024–2026 and 212,496 since 2017 [M, #310 4.3]. The host cannot keep it, and pays more than the member burns. **Not cycling.**
3. **p_min looks backward:** in 1.6% (since 2017) to 3.0% (2024–2026) of lives, payments between p_min and that life's real floor are exposed like small ones [M, #310].
4. **One honest tower, or the member online once within D** after the host's commitment confirms (#310 0).
5. **Time:** a withholding host holds the money until it closes, at the latest E.
6. **A member commitment published by mistake** while a released payment is on it: the host's direct timeout wins one block after h. Closed only by the hold being kept (#310 1.5), or by layer 1 extended (D-cycle-1).
7. **A spike against many:** only if more than about 470,000 members released at once (#310 1.4).
8. **The own route below p_min, once taken:** about 9 blocks above R during the path lose the payment whole (#310 RC4-L1). Inside `UNPROTECTED_MAX`; practically never under (b′). **This one is cycling.**

### 6.2 The host (the remaining cycling exposure)

A payee member colluding with an upstream payer (or being the payer, through another node) can attack the host as a forwarder:
- **Before the host's commitment confirms.** The member cycles the child on the host's P2A anchor, or on its own no-CSV `to_remote` (CN-D4), whenever the market is above the host commitment's own rate R. It does this until the host's upstream expiry is too close for confirmation + D. The upstream then times out, the member claims with the secret later, and **the host loses p**. The member never shows the secret, so scanning cannot help.
- **After the D window.** The classic attack on the host's HTLC-timeout: the member's direct claim, with a coin input, replaces it, and is then double-spent away. Scanning several mempools catches the secret unless it goes privately to miners.
- **The host's forced exit before E** (its balance, and the spare in factories saved under spare rule 0 or 1; the solo tree of #309 has none) can be stalled by cycling its tree steps. At E the inverted timeout pays the members.

**Cost to the attacker** [M, `exit.md` CYC section]:
- With no host climb, about one honest bid per block: a flat stall of about 1,680 sat for the router path at the 0.11 start.
- With #260's carried climb and split budget on the host's coins (schedule C), the router path's theft cost is at least 5,000,000 sat in pinval's measurement, and the host's balance 7.2 to 10.4 × its size.

**The host's levers, all on its own money:**
- the #260 machinery on its coins;
- secret scanning;
- its route-hint margin (M_spike);
- `max_htlc` toward members;
- going on chain early;
- optionally a keyed anchor plus `1 CSV` on the member's output of the host's commitment (reversing CN-D4; D-cycle-6);
- optionally the mirror of #310's nSequence D on the member's HTLC-timeout (D-cycle-6).

The owner's rejection was of spending the member's money. It does not apply here: the host spends its own money, under an operator-set budget, so the host decides.

### 6.3 The rest of 1.0: what shared leaves, sales and the timed layer add (not covered; [CRITICAL] for the timed layer only)

**Shared leaves and liquidity sales replace no state.** A sale chains a pseudo-Spilman step P_{k+1} off the stock S_k with nSequence 1 and no decrementing lock (`full-scope/02` 4, C-2: "a chained ancestor is never stale"). The designer's point is that pseudo-Spilman leaves do "not require an additional decrementing-`nSequence` layer" (1242/1, quoted in `full-scope/03`). So the Decker-Wattenhofer race below does not apply to them, and nothing here holds them back.

They add one surface, for 02's own review rather than a gate: near E, a step P_{k+1} carries a P2A and competes with S_k's payout at E (02 4). A buyer's bought channel exists only if the step confirms before E, so near E the step has a deadline and a keyless handle. 02 treats a pin there as delay only ("the member has until E"); that holds far from E, not in the last blocks. Who gains from a step that misses E is the leaf's other members, sockpuppets included, through the stock's split.

**The timed layer (`full-scope/03`, optional; tentatively 1.1 by OD-4) does replace states.** A newer leaf state spends the same kickoff output as an older one with a shorter relative lock, so it has a quiet window of d blocks before the older becomes valid, the same idea as D. The designer's high-fee attack is the host bumping the older state through its P2A (1143/13, "Tree Nodes Pay Fees" [S]). His first answers there were state transactions without P2A outputs, and the `<secret> | L` burn of the host's stock. In 1242/1 he replaced the burn with **old-state poisoning** [S, read first-hand]: once an old state confirms, a poison transaction, valid before the old state's CSV path matures, gives the channels and the stock to the clients, and "any client can trivially CPFP" it; "because the poisoning is fixed, the protection it provides is limited". `full-scope/03` draft 2 already designs it: one single-input poison per output under a replaced version (TLV-3), and the commitments on a replaced anchor revoked at the update (TLV-8). (Draft 1 of this review said the burn was gone from 1.0.0, citing `KNOWLEDGE-BASE.md` 9; that section lists "1.0.0 dropped the poison and the burn" as wrong, and section 10 records the poison in place of the burn.)

**What remains, and what the study must look at.** The poison answers the host's direct incentive to publish an old state. But the poison itself has a deadline (it must confirm before the old state's CSV path matures) and handles (every client output on it can take its child slot, the host's sockpuppets' outputs included). The newer state, pre-signed n-of-n with a keyless anchor, can likewise have its fee child cycled once the market is above its own rate, and its funding cannot climb from one member's payment as #310's ladder does. **This is a real cycling surface with a deadline and a handle. Layer 1 does not remove it, and #310 does not cover it** (D-cycle-8). The study, before the timed layer is built, should look at, in order:
1. the poison's own cycling surface: its deadline, the child slots on its client outputs, and whether TLV-8's revocation plus single-input poisons leave the host anything to gain by cycling it;
2. state transactions without P2A outputs (the designer's first answer in 1143/13);
3. keyed anchors for the state's beneficiary;
4. self-paying states at a factory rate, with a ladder of states rather than of fees;
5. a #260-style climb, and whose money it would spend.

---

## 7. Final recommendation (question 5)

### 7.1 Adopt for 1.0's first milestone

1. **#310 as the member's whole answer to cycling, once its pieces are built.** Write down, in `exit.md` 5.5 and `THREAT-MODEL.md` 2.9, why it holds: no member transaction has both a deadline and a handle, except the own route below p_min, inside `UNPROTECTED_MAX` (1.3).
2. **Tower rebroadcast:** the highest valid ladder rung, every block, to at least two servers outside the host's operator. That is one sentence in `watchtower.md` beside #310's claim blob.
3. **Member alerts A1 to A6 on chain facts** (4.3), with A2b's own broadcast when a claim the fees allow is not mined, A3 split into the host's valid timeout (a loss, never "a bug") and anything else, the two-source rule for alerts and the one-source rule for actions.
4. **Drop the member's cycling budget, and the B0-17 cap for members** (for the advanceless trees only: marked MT-81 at D-cycle-3). **Sequencing:** in the balance gate, #310's pieces (CE-1 to CE-5, SG-1, SG-2, T-1 to T-3, J-1) plus the hold test (item 6) *replace* B0-14, B0-15 and B0-17 for members. Until all of them are built and tested, `UNPROTECTED_MAX` and today's B0 rules govern, and no balance above the cap opens on the strength of this document. #310 9.1 item 9 already drops A5_min, the 390,000 cap and the reserved coin above p_min. This extends the same to #260's 25% / 90%. `KNOWLEDGE-BASE.md` O7 and Q-KB-5 are then answered.
5. **The host's defence on the host's coins:** #260's fresh-txid push, carried climb, split budget and restart recovery, retargeted to the host's router path and forced exit, under a budget the operator sets. Plus secret scanning (B0-16) on the host's node.
6. **A test that the hold is never broken,** since layer 1 extended is deferred: every publishing path of #310 1.5, including restore and the leave button.

### 7.2 Defer

- **Layer 1 extended to the member's own commitment** (the script change). Revisit if the hold proves hard to keep in code or in the product (for example, the leave button), or if a coin-holder's liveness becomes a product requirement (D-cycle-1).
- **Keyed anchors on the host's commitment, reversing CN-D4, and the mirror nSequence D** on the member's HTLC-timeout: the host's choice, after the host-side regtest (D-cycle-6).
- **Push alerts through third parties.** In-app and tower alerts are enough for the first milestone.
- **Anything needing a soft fork** (`OP_EXPIRE`, covenants) or Core policy (a replacement cache). None is merged or scheduled (2.3, 2.4).

### 7.3 What #260 becomes

**Rework or close and rebuild, as equal options** (D-cycle-7). What carries over unchanged is only the pure schedule in `core/exit/exit_cycle.c` (start at the estimate, ×2 per block lost, the split budget, the rolling share, the sunk-cost room, restart recovery from the journal) and its `cyc-*` mutants. Of the 75 killed mutants, 45 (`dated-*`) test the member engine's dated path (`gz_xe_set_dated`, the anchor-only child, `exit_dated_unprotected`), which this section removes.

**#260's trigger cannot see the host's classic attack.** It reacts to a seen eviction: a foreign spend of the anchor. On the host's router path the attack is the member's direct claim, with the secret, conflicting on the payment output, which is the HTLC-timeout's input. The HTLC-timeout's anchor is keyed to the host (`A_h`, `channel.md` 5.3), so no foreign anchor spend ever happens and the trigger never fires. Reused as is, it would leave the host undefended while reporting no attack.

**What the host's defence must change to:**
- **The trigger:** a conflicting spend of the HTLC-timeout's input (the payment output) seen in any mempool, and its later disappearance. On it: settle upstream with the secret at once if the conflict shows it, and re-push the HTLC-timeout with a fresh child on its keyed anchor as a package. For the host's commitment and tree steps, the existing trigger (a foreign spend of a keyless anchor, or of the member's no-CSV `to_remote`, CN-D4) stays.
- **The levels:** the climb must cover the commitment and the HTLC-timeout (#260's `extra_levels`, "Owed" there), not only the tree steps.
- **The stake:** the host's, defined as the upstream amount at risk (and, for its forced exit, its balance and spare), not the member's.
- **The budget:** an operator setting, not 25% / 90%.
- **The dates:** the router path dated at the upstream expiry less its margin; the forced exit at `host_last_safe` and, where a spare exists (spare rule 0 or 1; not the solo tree of #309), E − S_spare.
- **New mutants** for the trigger, the levels and the stake.

**Keep:** the fresh-txid push every tip (for any wallet child, members' undated exits included, at the ordinary estimate with no climb) and the `exit_spend` what-5 journal record. **Remove from the member engine,** once #310's pieces are built (7.1 item 4): `gz_xe_set_dated` for member claims, the 25% / 90% budget on member money, `exit_dated_unprotected`, and the B0-17 plan for members. **Add:** B0-16's secret scan on the host's node.

Option (b), close #260 with a pointer here and open the host piece as a new PR that reuses `exit_cycle.c`, is equal: most of the host work above is new either way.

### 7.4 What must change, where (by later PRs; nothing changes here)

| Document | Change |
|---|---|
| `spec/exit.md`, the CYC section and 5.4, 5.5, 5.8, 12 points 48 to 50 | Scope 5.4's climb to the host's dated paths; the member's incoming payments follow #310; D-cyclefix-1, -2, -4 and -17 superseded for members; open point 48 closed for members; open point 50 becomes the host's operator-set budget |
| `spec/channel.md` | A note in 5 that HTLC transactions are not cyclable (`SIGHASH_ALL`, keyed anchors). CN-D4's revisit line: the member's no-CSV output is a cycling handle against the host's commitment (the edit CYC fix round 1 already left owed) |
| `spec/watchtower.md` | Rebroadcast the highest valid rung every block (7.1 item 2) |
| `spec/local-api.md` | Alerts A1 to A6 with A2b, A3a and A3b; A2's ask under FC-3 for coin-holders |
| `docs/full-scope/02-liquidity-sales.md` | The near-E step (6.3): a step that misses E loses the buyer's bought channel; 02's "the member has until E" is checked for the last blocks before E |
| `docs/full-scope/03-timed-levels.md` | The timed layer's cycling study (D-cycle-8), starting from the poison |
| `docs/THREAT-MODEL.md` 2.9 and section 3; `THREAT-MODEL-2.md` B-29, HO-15, LN-4 | The new mapping: members by #310; the host by #260's rework. The prior art corrected and extended (2.2 to 2.4 here): Core #28699 closed without a PR, LND 0.18's sweeper, P2A, BOLTs #1228, and the anchors' CSV as anti-pinning |
| `docs/KNOWLEDGE-BASE.md` 9, O7, Q-KB-5 | O7: the member's ladder from the payment, the host goes first, no cycling. Q-KB-5: answered, no member budget |
| `docs/design-2026-12/README.md` | An index row for this document |
| The decision register | The rows for D-cycle-1 to D-cycle-9 (the coordinator adds them); rows 442 and 531 to 543 marked as superseded for members |

---

## 8. Decisions

- **D-cycle-1** [OPTIONS] **Extend the quiet window to the member's own commitment.** Position: sound for the race, but it does not protect coinless members, whose HTLC-success has one fixed fee. Options: (a) defer; (b) change the received-payment leaf on the member's commitment to `<D> CSV` now; (c) never. Choice: (a). The hold already keeps that commitment off chain for released payments, and the extension costs a script departure and test vectors for a safety net that a hold test also gives. Revisit if the hold proves hard to keep, or if coin-holders' liveness becomes a requirement.
- **D-cycle-2** [OPTIONS] **#310's claim ladder stays uncapped, against the owner's dislike of climbing budgets.** Position: the ladder rises with time, not with an attack; it costs a few hundred sat in calm markets; its worst burn costs the host more. Options: (a) uncapped (#310); (b) p/2 (D-claimsafe-13); (c) the 10,000-sat fee cap; (d) Decision D's 25% / 90% or a flat 10%. Choice: (a). Under (c) every payment above 10,330 sat can be waited out in up to 17% of lives (2024–2026; an upper bound, about 10% allowing for the capped top rung's maturity), and one 47-BTC spike can rob every member above the cap whom the host has released, withheld and closed on in that window. Under (b) p_min doubles. (d) gives the same exposure as a cap at that share. For the owner. Revisit with the owner's answer.
- **D-cycle-3** [DEVIATION] **No member cycling budget; #260's 25% / 90% dropped for members** (advanceless trees only; see the marker below). Position: once #310's pieces are built, no member path has both a deadline and a handle except the own route below p_min, which #310 RC4-L1 already counts in `UNPROTECTED_MAX`. Options: (a) drop, once #310's pieces and the hold test exist; (b) keep as a backstop; (c) keep at a flat 10%. Choice: (a). (b) and (c) spend the member's money against an attack that no longer applies outside `UNPROTECTED_MAX`. **Sequencing:** in the balance gate, #310's pieces CE-1 to CE-5, SG-1, SG-2, T-1 to T-3, J-1 and the hold test replace B0-14, B0-15 and B0-17 for members; until then `UNPROTECTED_MAX` governs and the budget stays. Rule (iv) (the end-date payout contest, `exit.md` 6.4a) is not a cycling budget and is unchanged. This departs from `exit.md` 5.4 as merged (CYC), which assumed the member goes first. Revisit if #310 changes, or if the own route is widened (option (b) of #310 9.6).

  [MILESTONE-ONLY] MT-81, No member cycling budget. Here: the advanceless trees, where #310's pieces leave no member transaction with both a deadline and a handle outside `UNPROTECTED_MAX` (section 1.3). Real 1.0: shared leaves and sales keep it, subject to 02's check of steps near E (6.3); the timed layer, if built, takes whatever D-cycle-8's study decides for members. Designed: not yet designed.
- **D-cycle-4** [OPTIONS] **Alerts on chain facts, not mempool conflicts; "pay more now" only as an explicit ask for coin-holders.** Position: A2b covers a claim the fees allow but that is not mined (a tower down, censorship, an eclipse) by the wallet's own broadcast; A3a reports the host's valid timeout as a loss, never a bug; A1 says "can be claimed until", never "safe until". Options: (a) as 4.3; (b) the direction's two-server conflict alert with a pay button; (c) no alerts. Choice: (a). During the quiet window (b) can only fire falsely, or on a key leak, and a coinless member has nothing to pay. Revisit when the timed layer (D-cycle-8) brings a real handle back to members.
- **D-cycle-5** [OPTIONS] **Secret-watching is host-side only.** Position: members are final recipients, and do not forward in the first milestone. Options: (a) host only; (b) both. Choice: (a). Revisit if members ever forward.
- **D-cycle-6** [OPTIONS] **The host's own structural options.** Options: (a) none; (b) a keyed anchor on the host's commitment plus `1 CSV` on the member's output (reversing CN-D4); (c) the mirror nSequence D on the member's HTLC-timeout, signed by the host. Choice: leave to the host's operator design, after a regtest of the router-path attack. (b) costs a standard wallet scan of the member's output. (c) costs members a day on refunds. Revisit after CYC-6b on the reworked #260.
- **D-cycle-7** [OPTIONS] **#260: rework into the host's defence, or close and rebuild.** Position: only `exit_cycle.c`'s pure schedule and its `cyc-*` mutants carry over. #260's trigger (a foreign anchor spend) cannot see the host's classic attack, a conflicting spend of the HTLC-timeout's input under a keyed anchor; the host needs that trigger, the commitment and HTLC-timeout levels, a host stake (the upstream amount), an operator budget and new mutants (7.3). Options: (a) rework #260; (b) close it and build the host piece as a new PR reusing `exit_cycle.c`; (c) keep as is (rejected: undefended host, member money spent). Choice: (a) or (b), equal; the coordinator's call on history. Revisit when the host's forcing scheduler is built.
- **D-cycle-8** [CRITICAL] **The optional timed layer (`full-scope/03`) reopens cycling with a deadline and a handle.** Position: shared leaves and sales chain pseudo-Spilman steps and replace no state, so they are not affected; only the timed layer has Decker-Wattenhofer states. The designer's answer there is old-state poisoning (1242/1), already designed in 03 (TLV-3, TLV-8); the poison itself has a deadline and child-slot handles, and the newer state's keyless anchor can be cycled. Not covered by #310 or by layer 1. Options: (a) a study of the timed layer before it is built, starting from the poison (then state transactions without P2A, keyed anchors, a ladder of states, a funded climb); (b) accept as Lightning's inherited risk; (c) no timed layer until solved. Choice: (a), with (c) as its default until the study reports. Shared leaves and sales are not gated. Revisit before the timed layer is specified (03 TLV-1; tentatively 1.1, OD-4).
- **D-cycle-9** [OPTIONS] **The window D for real factories (#310 4.2, D-claimsafe-11).** Position: #310 picks D = 144; D = 288 roughly halves the market exposure of small payments. At 288, in 2024–2026 the share of lives in which a 10,000-sat payment could be waited out falls from 17% to 9.7%, and a 50,000-sat payment from 5.7% to 0 (since 2017: 37% to 34%, 7.1% to 5.4%); the floor p_min falls (median L_{D/2} 7 to 4 sat/vB, 90th percentile 182 to 61) and with it the burn a chosen moment can force. Cost: about a day longer for the host's refunds of failed payments, and route deadlines about 144 blocks longer (the host's route-hint delta, and payers' lock time). Options: (a) D = 144; (b) D = 288. Choice: **none; for the owner**. Revisit with the owner's answer and payers' acceptance of the longer delta.

---

## 9. What this review did not check

- **No new measurement.** Every figure marked [M] is carried from #310 or #260, and their scripts were not re-run here. The capped ladder's 9.6% / 36% at H = 109 (5.2) is reviewer A's re-derivation, not re-run here.
- The host-side figures are from the `exit.md` CYC section's models and pinval's regtest, built when the member went first. They must be re-measured on the reworked #260.
- Phoenix's trampoline time-lock budget, as #310 already notes.
- The designer's posts: 1143/13 and 1242/1 were read first-hand for round 1 (6.3); other citations are as `CLAIM-SAFETY.md` gives them.
- `CORRECTIONS.md` was lost with the old build server and could not be checked. The owner's 2026-12-15 rejection of climbing budgets is not in `owner-decisions-2026-12.md`; it is checked through the register (row 1170), #260's text and #310.
- **Prior art not found:** a changelog line for Core Lightning's rebroadcast change, Eclair or LDK release-note text on per-block rebroadcast, any default-delta change made in response, and any CSV- or covenant-based BOLT proposal.

---

## 10. Changes, round 1

| Finding | Change |
|---|---|
| rev333b H1, rev333a M1: the [CRITICAL] aimed at shared leaves and sales; the burn, not the poison | Scope, 0 item 4 and the recommendation, 6.3 rewritten: sales and shared leaves chain pseudo-Spilman steps and are not gated; only the timed layer has Decker-Wattenhofer states; the designer's poison (1242/1, 03 TLV-3, TLV-8) replaces the burn, and the study starts from the poison's own surface; state transactions without P2A added. D-cycle-8's default is now "no timed layer until solved". MT-81's columns. KNOWLEDGE-BASE citation corrected. The near-E step of sales listed for 02's review, not as a gate |
| rev333b M1, rev333a M3: the own-route fallback is not in #310; a defence not yet built | Qualified, no new rule: 0, 1.3, 5.1, 5.3, 6.1 item 8 and 7.1 item 1 state #310 RC4-L1's outcome (the own route below p_min is cyclable and inside `UNPROTECTED_MAX`). "Once #310 merges" became "once #310's pieces are built"; 7.1 item 4 and D-cycle-3 tie the removal of B0-14/15/17 for members to those pieces and the hold test |
| rev333a M2, rev333b L2: alerts | A2b (a claim the fees allow is not mined: the wallet broadcasts it itself; counted per tower); A3a (the host's valid timeout: a loss, never a bug) and A3b; A6 (a revoked host commitment); A1 "can be claimed until", with the unprotected-amount and no-tower lines; `payment_unsettled` cross-referenced; 4.2 names suppression |
| rev333a M4, rev333b N2: #260 "unchanged" | 7.3 and D-cycle-7: only `exit_cycle.c`'s schedule and `cyc-*` mutants carry over; the trigger must become a conflict on the HTLC-timeout's input; levels, host stake and new mutants; (b) equal |
| rev333a L1, rev333b L1: 17% / 37% | Upper bounds throughout; about 10% (9.6%) with the capped top rung's maturity; "at once" qualified by #310 1.4 |
| rev333a L3, rev333b L3: the table | Rows for the revoked host commitment's penalties (`to_local`; payment outputs and second stage); the payouts row's surplus contest and rule (iv), unchanged and not a cycling budget |
| rev333a L2, rev333b L4: prior art | Todd's variants via Optech 274, not msg13046; msg13048 on anchor outputs, not `SIGHASH_ALL`; LND 0.16.1's delta 40 to 80; #29297 not a cycling mitigation; cluster mempool as Riard's unpublished re-test on 29.0-dev; "policy bug" in msg13048; instagibbs' wording; msg13008 as Ziggie's reply |
| rev333a L4, nits; rev333b N1 | 1143/13 and 1242/1 read first-hand; D-cycle-5 retagged [OPTIONS]; "searched, not found"; the solo tree has no spare |
| Coordinator | D-cycle-9 [OPTIONS]: D = 144 or 288 for real factories, for the owner, not decided |
