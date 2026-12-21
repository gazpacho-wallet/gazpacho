# Claim safety: prior art, the reserve question and the ways out (for the owner)

Research study, 2026-12-21, job `wayout`, revised the same day after two reviews (section 12) and a re-check (section 13). **SAFE lane, documents only.** It proposes rule changes (D-wayout-1 to D-wayout-18) but changes no spec, code or test. One small model script is added under `tools/claimsafe/`. Proposed, for the owner and for review.

**Built on tentative owner decisions (2026-12-07), on `CLAIM-SAFETY.md` (#310, merged) and on `REPLACEMENT-CYCLING.md` (#333, merged).** #310's pieces (CE-1 to CE-5, SG-1, SG-2, T-1 to T-3, J-1) are not built yet. Until they are, `UNPROTECTED_MAX` and today's B0 rules (B0-14, B0-15, B0-17) govern, and nothing here opens a balance above the cap.

**Owner decisions this study must respect** (`owner-decisions-2026-12.md` and the register):
- **2026-12-17, question 2:** the trust limit for payments in flight was rejected: "Do not re-offer a trust allowance as the answer; find the design that makes a received payment enforceable on chain, the coinless member included, and state honestly what is left". `UNPROTECTED_MAX` appears below only as what #310 already counts, reported as the owner asked, not re-offered.
- **2026-12-17, question 7 (c):** the wallet "automatically pays up to the ordinary fee it would pay with nobody attacking; more only when the person chooses, by a button that shows the cost".
- **2026-12-08, Q10 (a) and its refinements:** "The app acts alone only on an earlier consent with the amount or rule echoed then, or under a fixed safety rule"; absolute fee caps on automatic spends.
- **2026-12-17:** the spare's automatic climbing bids were removed. **2026-12-18 (register row 1170):** the owner's direction drops #260's climbing budgets.
- **2026-12-14, OD-35:** "P2A plus rungs (c) only after its own pinning analysis". Section 4.5 is that analysis for the claim's hook, offered for review; nothing here adopts the hook before it is reviewed and tested.

**Scope.** As #310: the first milestone's advanceless design-2 trees (today's tree T and the solo tree of #309). The optional timed layer (`full-scope/03`) reopens the race and needs its own study (#333 D-cycle-8).

**The owner's questions.** "Everyone has this problem? How is it fixed or mitigated? Examine our design and trustless model and see if there is a way out. Is this a trustlessness killer, or only for small users with no sats? Could I keep some sats in a P2A reserve for this? What can be done to detect, mitigate or bypass these issues?"

**Marks.**
- **[S]** The SuperScalar designer's posts, read at `delvingbitcoin.org/raw/<topic>/<post>` on 2026-12-21. The repository keeps no local copy; `SOURCES.md` names these raw pages as the copy of record.
- **[V]** Read at the cited primary source on 2026-12-21: a mailing-list post, a BIP, release notes, a BOLT, or project source or docs. URLs are in section 10. Quotes marked [V] are verbatim.
- **[V2]** Only a secondary source was read (Optech, the press, or a search summary).
- **[U]** Not verified here: a paraphrase, or a fact reported by a reviewer that this study did not re-read.
- **[C]** Spec or code on main at `8e787166`.
- **[#310]**, **[#333]**, **[#348]** Carried over from those studies, not re-checked.
- **[M]** Measured here from public block data with `tools/claimsafe/wayout.py` (section 11).
- **[R]** Reasoned here.

---

## 0. The answer, in plain words

**Everyone has this problem.** Every system where a payment in flight must be claimed on chain before a counterparty's timeout has it. That includes Lightning (HTLC pinning since 2020, replacement cycling since 2023, fee spikes always), Ark (its Lightning receive and its exits), Phoenix-style mobile wallets and SuperScalar itself. **Nobody has a deployed fix for its core; every deployed measure raises the attacker's cost or bounds it.** Full RBF removed only the opt-out-flag form of the 2020 pin; the absolute-fee (rule 3) pin remains outside TRUC. TRUC bounds that pin inside TRUC packages (a child of at most 1,000 vB, "a factor of 100" lower, per node and depending on adoption); it does not remove it. Neither touches cycling or fee spikes. Lightning has specified TRUC commitments with a shared P2A (`zero_fee_commitments`), but the implementations that ship it leave it off by default (section 2).

**Our design already removes two of the three attacks from the member's claim.**
- **No pinning or cycling of the claim itself.** The member's claim spends the host's confirmed commitment. For D blocks nobody else can spend that output, so there is nothing to pin with and nothing to cycle against (#310 1.4, #333 1.2) [C, #310]. This holds for the claim as signed today. Any third-party fee hook added to it brings back a bounded pin and cost-only cycling **on the added fee** (section 4.5).
- **What remains is the market.** A host that wants to steal must wait, until E, for a natural fee stretch in which the whole payment cannot buy the claim's 152 vB for D/2 blocks. Then it must close in that stretch, at its own cost and with the customer lost.

**It is not a trustlessness killer** (section 3).
- Above a floor, no host can keep a released payment by waiting, whatever the member does: coinless or not, asleep or awake, at any depth in the tree. At today's level the floor is about **940 sat** (the last 90 days at 12-block resolution, D = 144), with **about 1,250 sat** as a coarse upper bound from averaged data [M]. **This is today's level, not a forward guarantee:** a future life can be harsher, and #310's p_min, set from the past with a margin, still misses the life's floor in about 2–3% of lives (#310 4.6).
- Below the floor the member depends on the market, as Lightning's trimmed HTLCs do. Lightning implementations accept 50,000 sat of such exposure per channel by default (Core Lightning, Eclair) [V], and a coinless mobile user depends on its peer to publish and to pay fees (Delving 1453) [V].
- What is worse than Lightning is that **the host, not the payer, picks the moment**. So small payments face the worst stretch of a whole factory life. Since 2017, a 10,000-sat payment could have been waited out in up to 37% of 30-day lives; in 2024–2026, in up to 16% [M].

**"Only for small users with no sats?" Almost.** What is exposed is **small payments to members with little in their channel**, in high-fee years, from a host willing to wait and lose the customer.
- Large payments are safe: from about 100,000 sat in 2024–2026, and from about 200,000 sat since 2017.
- A member that has sats can protect its small payments **with its own channel balance, without any coin** (D-wayout-1, below), if the person chooses to.

**The reserve.** A P2A output cannot hold a reserve: it is keyless, so the first person to see it takes it. But three things can, and one of them **is already in the factory**:
- **The member's own balance on the host's commitment.** That output (`to_remote`) is key-path only, with no CSV (`channel.md` 4.3, CN-D4) [C]. So the member can pre-sign extra claim rungs that also spend it. Delving 1453/1 already proposed the same idea for mobile Lightning wallets: use "their main output (or any HTLC output) to CPFP" the peer's commitment [V]. Ours is the pre-signed form of it. Because this spends the person's money above the ordinary fee, it is **off by default**, and when the person turns it on it is **capped relative to the payment** (X at most k × p, and at most an absolute cap): with k = 1 a 10,000-sat payment's exposure falls from 15.8% to 10.2% of lives (2024–2026, D = 144), and its worst-case extra burn is the payment's amount again; with k = 4, to 5.9%, at up to four times the payment [M] (section 4.3).
- **A wallet coin**, the same way, for members with no balance yet (opt-in).
- **A P2A hook**, through which a coin held by someone else (a fee-paying tower, #348; the member's other wallet; a friend) can add fees beyond the payment. P2A is the right tool here: **a hook for a reserve, not the store**. It must be TRUC, must not lower the coinless member's own top rate, and reopens a bounded pin and cost-only cycling on the helper's bump, so it is **not in the default package** until its analysis (4.5) is reviewed and regtested (OD-35).

**The ways out** (section 5). **For a claim funded only by the payment, no policy change removes the floor.** External funding (the member's balance, a coin, a tower's budget through a hook, an accelerator) removes it for a given funded member today, at the cost of pinning and cycling exposure on the funding path. A consensus change (feerate-dependent timelocks) would remove the host's ability to wait out a stretch for every member, though not the floor set by the FDT's own feerate bound (330 + 152 × that bound, 2.3). Whether anything else exists is an open search, not a proof (D-wayout-12, [UNCLEAR]). These narrow it now:
- **D = 288 instead of 144** roughly halves small-payment exposure. It costs payers about a day more of lock.
- **Balance-backed rungs**, the person's choice, capped relative to the payment.
- **Taking the moment back from the host:** delay the host's timeout on the member's own commitment too (#333 D-cycle-1, a script change). The member can then publish at a calm moment of its own choosing.

**Detection** (section 6). Most known attacks leave a signal the wallet or its towers can see, from a withheld revocation (seconds) to a claim left out of blocks that would take it (three blocks). Some cannot be detected at all (6.1 says which). Everything is logged always. The person is alerted on chain facts, under #333 4.3's rule; every place this study departs from that rule, or does not alert on a known attack, is a decision row (D-wayout-15 to D-wayout-17).

**Recommended package** (section 7):
- build #310 as designed, with every claim rung TRUC (nVersion 3);
- D = 288 if the routing check of #310 piece I-1 passes, else 144;
- the detection package, with the departures labelled;
- opt-in, by the person's consent with the amount echoed: balance-backed rungs (X ≤ k × p, k = 1 proposed, at most 50,000 sat); a wallet coin; strict mode;
- per-member p_min only for members whose backing is locked, never lower for coinless members;
- after its own review and a regtest: the hooked top-rung twin for fee-paying towers (#348);
- later: the own-commitment delay (D-cycle-1).

---

## 1. The problem, and what our design already does

**The race.** The member released the secret (the preimage) of a payment the host offered it, and the host does not revoke the commitment that still carries the payment. On chain, the payment output can be spent two ways: by the member's claim, with the secret, or by the host's HTLC-timeout after the expiry h. Whoever confirms first wins.

**How it is attacked** [V, #333 2.1]:
- **Pinning.** Keep the honest spend out of mempools with a conflicting transaction that is hard to replace: the 2020 opt-out pin, or BIP 125 rule 3's absolute fee.
- **Replacement cycling.** Replace the honest spend with a conflicting one, then remove that one by double-spending its other input, block after block.
- **A fee spike,** natural or bought, that the honest spend cannot outbid in time.

Who is hardest hit: receivers with **no on-chain coin** (they cannot bid), **offline** receivers (they cannot act), and receivers at the **bottom of a tree** (their path must confirm first).

**What our design already does** (#310, #333) [C, #310]:
1. **The host goes first.** The member co-signs the host's HTLC-timeout only with nSequence D (D = 144 on real factories). BIP 68 then keeps the host from timing out until D blocks after its own commitment confirms.
2. **The claim ladder.** At release the member signs a fee ladder for its direct claim on the host's commitment: from 0.11 sat/vB up to the whole payment less 330 sat. Each rung carries a BIP 68 lock, so nobody can skip ahead. At least two towers and the locked watcher hold it, sealed until two have acknowledged.
3. **The hold.** The member's own commitment never goes on chain while a released, unsettled payment is on it. So the host cannot drive the member onto a route where it has a deadline.
4. **The drop.** The designer's MUST: after a grace, the member publishes its tree path as far as the channel output.
5. **At E,** the channel output's payout pays the member everything, the payment included, if the host never closes.

So the member's claim has **no handle** (nobody else can spend its input during D, and the rungs carry no anchor) and **no deadline before the host acts**. Depth in the tree does not matter: the host must publish the path to reach its commitment, at its own cost. What is left is:
- **the market:** fees above the top rung (p − 330)/152 sat/vB for D/2 blocks;
- **the host's choice of moment,** up to E;
- **one honest tower,** or the member's own device online once within D;
- **time:** the payment, and the channel, are held until the host closes or E.

---

## 2. Prior art: who has this problem, and every mitigation

### 2.1 Who has it

| System | Its form of the race | What it accepts or does | Source |
|---|---|---|---|
| **Lightning, HTLC pinning (2020)** | Corallo, 2020-04-21: an "ability for a user to use RBF Pinning to steal in-flight HTLCs which are being enforced on-chain. Sadly, Antoine pointed out that this is an issue in today's light as well, though see [2] for qualifications"; "the practicality of exploitation today seems incredibly low". The receiver spends "using the preimage with a low-fee, RBF-disabled transaction"; "This leaves B short the HTLC value." Footnote [2]: "its pretty hard to argue its really in the scope of the security model of lightning today" | Anchors with the CPFP carve-out (Core 0.19, #15681). TRUC commitments are specified (`zero_fee_commitments`, below) but off by default where implemented | [V] |
| **Lightning, replacement cycling (2023)** | Riard, 2023-10-16: "Both for legacy and anchor output channels, a HTLC-preimage on a counterparty commitment transaction is malleable, i.e additional inputs or outputs can be added." CVE-2023-40231 to 40234 (LDK, Eclair, LND, Core Lightning). The theft disclosed targets forwarders; the disclosure also lists other possibly affected protocols (on-chain DLCs, coinjoins, payjoins and more), with "no immediate security risk exposure as severe as the ones affecting lightning". Corallo, 2023-10-20: "With anchor channels the attack can be performed by either side of the closure, as the HTLCs are now, at max, only signed SIGHASH_SINGLE\|ANYONECANPAY" | Rebroadcast, mempool preimage scans, larger deltas, deadline budgets (2.2). Riard: "it is yet to be determined if the mitigations deployed are robust enough in face of advanced replacement cycling attackers" | [V, #333 2.1, 2.2] |
| **Lightning, fee spikes** | BOLT 2's deadlines: a node MUST fail the channel when an HTLC it offered (or fulfilled) is past its deadline; a fulfilled HTLC has "a deadline of `2R+G+S` blocks before `cltv_expiry`". A receiver that cannot confirm in time loses | Fee-bumping reserves (LND 10,000 sat per anchor channel up to 100,000; Core Lightning 25,000; ldk-node 25,000); claims abandoned when uneconomic (Core Lightning: "Not spending %s in fees to get an HTLC worth %s!"; LND: no sweep while the amount is below its fees) | [V] |
| **Lightning, trimmed HTLCs** | BOLT 2: a trimmed HTLC "cannot be claimed on-chain, instead being turned into additional miner fees" | Accepted by default up to 50,000 sat per channel (Core Lightning `max_dust_htlc_exposure_msat`, Eclair `dust-tolerance.max-exposure-satoshis`), 500,000 sat of fee exposure in LND (`DefaultMaxFeeExposure`), and a rate multiplier in LDK | [V] |
| **Mobile Lightning (Phoenix-style)** | t-bast, Delving 1453/1 (2025-02-18), **a proposal** built on zero-fee commitments: "most mobile wallets don't have on-chain utxos available"; "mobile wallets will mostly rely on their peer publishing their commitment transaction. This way the mobile wallet can use their main output (or any HTLC output) to CPFP that commitment transaction"; and the peer should "always sign two versions of HTLC transactions", one "at a high feerate that matches the currently observed feerate". 1453/4 (2025-02-19), on the risk those fee-paying HTLC transactions put on the peer: "the wallet peer decides the feerate, and could cap it to X% of the HTLC amount" | Phoenix FAQ: "trust-minimized, but not trustless". **Prior art for this study:** 1453/1 is fees from the receiver's own channel output (D-wayout-1) and pre-signed fee-paying claims (a two-rung ladder); 1453/4 is a fee capped relative to the payment (D-wayout-13). Whether today's Phoenix uses LSP-set `update_fee` with no anchor is not stated anywhere read [U] | [V] |
| **Ark** | Arkade: "a user needs some onchain bitcoin to exit"; "When fees spike, exiting a small virtual output can cost more than it holds"; the operator "can sweep a virtual output that you have not renewed". Lightning receive: "The client claims the payment, so it must be running when the payment arrives"; "If the claim window closes first, the outcome is `lapsed`". Bark: "you are trusting that the server actually deleted the ephemeral keys"; "Bark doesn't start an emergency exit automatically when a Lightning receive claim fails" | Liveness, executors that claim for the user, exit fees from an on-chain coin | [V] |
| **SuperScalar (the designer)** | 1143/13: a coinless client "cannot feebump the latest leaf node above the prevailing confirmable rate"; "The LSP waits for a high-fee period". 1143/27: "the incentive for the LSP is to respect the timeout of the HTLC". 1143/16: "participants ***MUST*** drop the construction onchain" | The burn of the LSP's stock (1143/13, /16); the inversion of timeout default (1143/26, 1242/1). P2A: 1143/13, "We can add P2A outputs to each tree node as well. However, by itself it is unsafe." (it goes on to an attack); 1242/1 discusses a kickoff that "is 0-fee with a P2A output (i.e. exogenous fees)". The reserve: 1242/1, "the simple solution is for `B` to move some funds onchain and reserve it for paying for unilateral close fees", presented as "deposit insurance" (4.2) | [S] |
| **Timeout trees (John Law, 2023)** | The funder can "reclaim any channel funds that have not been put onchain after an expiry" | His feerate-dependent timelocks (2.3) | [V] |
| **Watchtowers** | LND's tower publishes only the "signed revocation transaction". No tower that claims an incoming HTLC for an offline receiver was found, in any implementation or proposal | — | [V; not found] |

### 2.2 Deployed mitigations: fix, bound, or cost only?

| Mitigation | Where, since when | What it does | Fix, bound or cost? | Numbers given by sources |
|---|---|---|---|---|
| Rebroadcast every block, with fresh transactions | LDK 0.0.115 and 0.0.118; Eclair 0.9.0; Core Lightning (credited by the disclosure) | Makes a cycler pay on every cycle | **Cost only.** An attacker with privileged access to miners is not stopped by relay-level measures [R, #333] | Optech 274: safe up to a bit below x·y·z (x cost per cycle, y blocks, z rebroadcasts per block) [V, #333] |
| Mempool preimage scanning | LND 0.16.1 (2023-04; Osuntokun: "all of lnd's relevant mitigations were in place by lnd v0.16.1-beta"); Eclair "since its very early versions" | Takes the secret from a conflicting spend before it vanishes | **Cost only.** Blind to a spend fed to the victim's node directly, or sent privately to miners [V, #333; the private route R] | — |
| Larger `cltv_expiry_delta` | LND 40 → 80 [#333]. Defaults (Riard's disclosure): "Eclair 144, Core-Lightning 34, LND 80 and LDK 72" (Eclair's key is `expiry-delta-blocks`). BOLT 2 suggests `3R+2G+2S`, "at least 34" | More blocks (y) to defend in | **Cost only** | Optech: at 1% honest-spend presence in miners' mempools, a 70-block delta gives the attack about a 50% chance of failing [V, #333] |
| Deadline-aware fee budgets | LND 0.18 sweeper: 50% of the HTLC by default, a linear fee function | The defender bids more as the deadline nears | **Cost only**, paid partly by the defender | Morehouse: the attacker "must generally spend at least 20x the value of the HTLC", about 200x with rebroadcast every minute [V, #333] |
| Fee-bumping reserves | LND `AnchorChanReservedValue` 10,000 sat (max 100,000); Core Lightning `min-emergency-msat` 25,000 sat; ldk-node 25,000 per channel; Eclair raises urgency below 10 UTXOs | Lets a coin-holder bid at all | **Enabler**, not a fix. Core Lightning: "may be insufficient for multiple closes at once" | [V] |
| CPFP carve-out | Core 0.19 (#15681; the release notes describe it as allowing one extra single-ancestor transaction per package [U, paraphrase]) | One extra child for two-party contracts | Pinning mitigation; **removed in Core 31.0** with cluster mempool | [V] |
| Full RBF | Default in Core 28.0; the option removed in 29.0 | An "RBF-disabled" spend can always be replaced | **Removes the opt-out-flag variant of the 2020 pin only.** The same steal still works through rule 3's absolute fee outside TRUC. Corallo 2020 doubted it alone: "Strategies involving full-RBF for transactions not at the top of the mempool, (slow-)full-mempool-sync allowing mempool-total-fee decreases and relaxations of the RBF rules would be welcome, but without a ton of legwork to include things like package relay I'm not convinced they would suffice." | [V] |
| TRUC (v3) | Core 28.0 (BIP 431); sibling eviction (#29306) | One unconfirmed child of at most 1,000 vB; parent at most 10,000 vB | **Bounds absolute-fee pinning inside TRUC packages; not a fix.** BIP 431: TRUC "helps minimize the potential pinning problems"; "Restricting all children to 1000 vB reduces the upper bound of the additional fees by a factor of 100"; "The scope of the policy's anti-pinning benefits is limited to the individual node's mempool, and the degree to which a user's transaction is safe from pinning depends how much of the network has adopted this policy." Silent on cycling; Optech: v3 does not prevent it | [V; Optech V, #333] |
| BOLT `zero_fee_commitments` (TRUC commitments plus a shared P2A) | BOLTs master: feature bit 40 (BOLT 2's `channel_type` list); BOLT 3. LDK `negotiate_anchor_zero_fee_commitments`, default `false`. Eclair ships it off by default; no option found in LND or Core Lightning [U, per a reviewer] | BOLT 3: commitment "version: 3 when using `zero_fee_commitments`"; a `shared_anchor` P2A that "prevents pinning attacks on the commitment transaction" (240 sat, or less under the ephemeral-dust rule) | **Bounds pinning of the commitment** (as TRUC). HTLC transactions still use `SIGHASH_SINGLE\|SIGHASH_ANYONECANPAY`, so cycling against them is unchanged. **The closest precedent for the hook in 4.5** | [V] |
| 1p1c package relay, package RBF | Core 28.0; in 30.0, 1p1c packages also propagate when connected to wider topologies (#31385) [paraphrase] | A low- or zero-fee parent relays with its child | Fixes the relay floor for pre-signed parents. Not cycling | [V] |
| P2A (pay-to-anchor) | Core 28.0 (BIP 433, "Deployed") | A "keyless" output anyone can spend to attach a child | **Enabler** for third-party bumping. It is itself a handle: anyone may take the child slot | [V] |
| Ephemeral dust | Core 29.0 | One dust output in a zero-fee transaction | Enabler | [V] |
| 0.1 sat/vB relay and incremental fees | Core 29.1 (#33106) | Cheaper replacements and rungs | Neither | [V] |
| Cluster mempool | Core 31.0 | Replacements must strictly improve the mempool's "feerate diagram"; clusters of 64 / 101 kvB | Better mining and eviction. BIP 431: cluster mempool "does not help resolve all problems (such as RBF Pinning through absolute fees and number of conflicts)". Cycling: Riard's re-test unpublished | [V] |
| Mining accelerators, direct submission | MARA Slipstream (2024-02-22); mempool.space Accelerator (beta 2024-07, out-of-band fees, launch partners about 40% of hash rate) | Skips relay policy, so pins and relay-level cycling | **Cost only, and trusted:** it works only through the pools that take part. No Lightning implementation integrates one (one open LND PR exposes raw closes "to a tx accelerator") | [V for Slipstream; V2 for mempool.space] |
| Libre Relay | 2024-06 | Replace-by-feerate at 1.25× | Helps pinned transactions on the nodes that run it; "Lightning node operators should consider running" it (Todd) | [V] |
| HTLC endorsement, then accountability | bLIP 4 (2024); LND #10919 replaced endorsement with local reputation (Optech, 2026-10-23) | Against jamming | **Not about theft** | [V2] |

### 2.3 Proposed fixes, policy and consensus

| Proposal | What it would do | Fix or cost? | Available? |
|---|---|---|---|
| A replacement cache: keep replaced transactions and retry them (Core issue #28699, 2023) | Re-mine a cycled honest spend | Would fix cycling at the node level | **Never a PR**; closed 2025-02-19 [V, #333] |
| Presigned fee variants (Todd, 2023-10-20: "pre-signing 10 different replacement transactions covers a fee range of 1024x"; Morehouse proposed applying it to HTLC spends) | No added inputs, so nothing to double-spend away | **A fix for cycling, if the spends are `SIGHASH_ALL`.** Corallo: "Sadly this only is really viable for pre-anchor channels"; "the fix ultimately needs to lie with Bitcoin Core (or other parts of the mining stack)" | Our ladder is this (#310 5.1), with BIP 68 locks so nobody can skip ahead [V] |
| OP_EXPIRE (Todd, 2023; Delving 1282) | The preimage path stops before the timeout path opens: "the timeout path needs the success path to be impossible" | **A fix, for the forwarder.** It protects the side holding the timeout, which in our factories is the host, not the member | **Consensus change**; nothing merged [V, #333] |
| Transaction sponsors (Rubin, 2020-09-19) | Any transaction may pay for another by naming its txid, "not subject to traditional issues around pinning" | **Removes the handle a third party needs**: a tower could pay for a member's claim with no hook. **Does not remove the floor**: someone must still pay above the payment | **Consensus change** (the post gives a "Consensus Specification", deployed by version bits) [V] |
| Feerate-dependent timelocks (Law, 2023-12-15) | "timelocks that automatically extend when blockchain feerates spike" | **The one proposal found that would remove the host's ability to wait out a stretch:** the host's timeout could not mature during the fee stretch it waits for. It does not remove an absolute floor: a payment smaller than its claim's block space even at the FDT's feerate bound is still unclaimable, like a trimmed HTLC [R] | **Consensus change** ("This post proposes a change to Bitcoin's consensus rules"), encoded in nSequence; Optech calls it a soft fork [V; soft-fork wording V2] |
| LN-Symmetry with APO (instagibbs, 2024) | Symmetric state; "Pinning is super hard to avoid"; HTLC-success "need to be pre-signed to be pin-resistant"; longer expiry deltas | Neither, for this race | Consensus change [V] |
| A delay on one side of the HTLC race after the commitment confirms | — | — | **Not found in any BOLT or implementation.** Ours is D (#310 1.4; #333 2.5) |
| The designer's burn of the LSP's stock (1143/13: "The clients can then retaliate by burning the `L` output to miner fees") | Makes a high-fee old-state attack cost the LSP its stock | Cost, for stage 2's timed states | Available; not relevant to the advanceless trees (#333 6.3) [S] |

### 2.4 What the prior art says, in one paragraph

Every system has the race. Lightning moved it onto the forwarder and pays for it with deltas, rebroadcast and budgets. Ark asks for liveness or delegated executors. Mobile wallets rely on their peer to publish and to set fees, and t-bast's proposal (1453) would let them pay from their own channel outputs. **No deployed measure is a fix for cycling or for fee spikes.** Full RBF removed the opt-out-flag pin; TRUC bounds the absolute-fee pin, per node; neither removes pinning. Presigned `SIGHASH_ALL` variants fix cycling (our ladder). For a claim funded only by its payment, "the payment is worth less than its block space for the whole window" is a floor no policy change removes; outside funding removes it for the member who has it (4.2), and only a consensus change such as feerate-dependent timelocks would remove the host's power to wait for it for everyone. That floor is **one every layer-2 system has**, not a defect of ours [R].

---

## 3. Our model: is it a trustlessness killer?

### 3.1 What decides exposure

With the host going first, a released payment p can be waited out only if, during the factory's life, the market holds above the claim's top rate for D/2 blocks [#310 1.4, 4.2]. The top rate is:
- **coinless** (today's ladder): (p − 330)/152 sat/vB;
- **backed by X sat** of the member's balance or a coin (D-wayout-1, D-wayout-2): max((p − 330)/152, (p − 330 + X)/210), since the second input adds about 58 vB. The backed rungs are signed beside the coinless ones, so the better of the two counts. Backing helps only once X > 0.38 × (p − 330) [R].
- **the hooked twin, worst case** (4.5): (p − 570)/165, if a 240-sat P2A sits on the rung that holds the mempool slot and no helper's child is attached.

The condition is necessary, not sufficient (it ignores the lower rungs), so every share below is an **upper bound** [#310 3]. Each also assumes a thief that closes at the worst stretch of the life, every member asleep and the towers acting.

### 3.2 Who is exposed

Share of 30-day factory lives (one a day) in which a payment of each size **could** be waited out [M, `wayout.py`, output pasted as printed; mempool.space data fetched 2026-12-20, the same files as #344; the 2024–2026 rows differ slightly from #310's 2026-12-17 figures, for example 15.8% instead of 17% for 10,000 sat]. The rows X = k·p assume the balance covers k·p and ignore the absolute cap X_abs of 4.3 (with X_abs = 50,000 they apply up to p = 50,000/k).

| Period, D | Backing | 2,000 | 5,000 | 10,000 | 20,000 | 50,000 | 100,000 | 200,000 |
|---|---|---|---|---|---|---|---|---|
| 2024–2026, D = 144 | coinless | 38.7% | 23.9% | 15.8% | 9.8% | 5.7% | 0 | 0 |
| | X = p | 27.0% | 21.1% | 10.2% | 6.0% | 2.8% | 0 | 0 |
| | X = 2p | 24.9% | 15.8% | 9.3% | 5.7% | 0 | 0 | 0 |
| | X = 4p | 21.1% | 9.8% | 5.9% | 2.8% | 0 | 0 | 0 |
| | X = 10,000 | 19.0% | 15.8% | 10.2% | 9.3% | 5.7% | 0 | 0 |
| | X = 50,000 | 5.9% | 5.9% | 5.7% | 5.7% | 2.8% | 0 | 0 |
| | hooked twin, worst case | 42.7% | 25.0% | 18.7% | 9.8% | 5.7% | 0 | 0 |
| 2024–2026, D = 288 | coinless | 25.8% | 17.3% | 8.4% | 3.1% | 0 | 0 | 0 |
| | X = p | 20.4% | 12.0% | 8.1% | 3.1% | 0 | 0 | 0 |
| | X = 2p | 18.9% | 8.4% | 3.1% | 0 | 0 | 0 | 0 |
| | X = 4p | 12.0% | 3.1% | 0 | 0 | 0 | 0 | 0 |
| | X = 50,000 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| | hooked twin, worst case | 27.5% | 19.3% | 11.3% | 3.1% | 0 | 0 | 0 |
| 2017–2026, D = 144 | coinless | 77.1% | 46.7% | 37.0% | 21.3% | 7.1% | 2.5% | 0 |
| | X = p | 63.4% | 40.6% | 29.1% | 14.0% | 2.6% | 0 | 0 |
| | X = 2p | 51.0% | 33.9% | 19.9% | 8.1% | 1.7% | 0 | 0 |
| | X = 4p | 40.6% | 24.2% | 9.7% | 2.6% | 0 | 0 | 0 |
| | X = 50,000 | 8.8% | 8.7% | 8.1% | 7.1% | 2.6% | 1.7% | 0 |
| | hooked twin, worst case | 79.8% | 52.4% | 38.4% | 24.2% | 7.7% | 2.5% | 0 |
| 2017–2026, D = 288 | coinless | 75.3% | 45.9% | 34.0% | 19.9% | 5.4% | 0.9% | 0 |
| | X = p | 61.0% | 40.0% | 28.8% | 13.1% | 1.8% | 0 | 0 |
| | X = 2p | 47.2% | 32.3% | 18.8% | 6.5% | 0.9% | 0 | 0 |
| | X = 4p | 40.0% | 22.5% | 8.7% | 1.8% | 0 | 0 | 0 |
| | X = 50,000 | 7.8% | 7.7% | 6.5% | 5.4% | 1.8% | 0.9% | 0 |
| | hooked twin, worst case | 78.9% | 48.1% | 36.7% | 22.5% | 5.9% | 0.9% | 0 |

**Today's level** (the last 90 days) [M]: the highest level the block median held for D/2 blocks was **4 sat/vB on the 12-block data** (`/3m`), 5 on `/all` and 6 on `/3y` at D = 144. The higher two are an averaging artefact: when D/2 equals the point width (72 blocks), one averaged point counts as a sustained level. So the coinless floor 330 + 152 × L is **about 940 sat** at D = 144 (938), with 1,242 as a coarse upper bound; at D = 288, 634 to 938 sat. That is today's level, not a forward guarantee (section 0). The tables are the stressed cases: their exposure comes from the high-fee lives inside each period, and 2017–2026 adds the 2017, 2021 and 2023 fee regimes.

**Reading, by kind of member:**
- **Coinless, no balance yet** (a new member's first payments): the coinless rows. Safe from about 100,000 sat in 2024–2026 (about 200,000 since 2017); small payments depend on the market.
- **With a balance in the channel, backing turned on** (D-wayout-1): the X = k·p rows. Backing narrows exposure in proportion to what the person agrees to risk: at k = 1 a 10,000-sat payment goes from 15.8% to 10.2% (2024–2026, D = 144), at k = 4 to 5.9%. The flat X = 50,000 rows are kept for comparison only: they burn up to 25 times a 2,000-sat payment, which the owner's fee decisions rule out as an automatic default (4.3).
- **With a wallet coin** (opt-in, D-wayout-2): the same as the backed rows, for a member with no balance.
- **Online or offline:** the amounts are the same, because the ladder is pre-signed. Online, the member does not depend on a tower, and can re-sign a rung live at the estimate, which avoids the ladder's up-to-1.5× overshoot (#310 4.3 item 2). Offline, it needs one honest tower among two, or its own device online once within D.
- **At the bottom of a tree:** no difference for an incoming payment. The host must publish the path to reach its own commitment, at the host's cost.
- **Large payments:** above the floor of the life, any member, coinless or not, asleep or not. The host cannot buy a spike against them (about 46 BTC to deny one payment of 10,000 sat, or more than about 470,000 simultaneous victims), nor bribe miners (the bribe must exceed p/α) [#310 1.4].

**What a host must do to take a small payment** [#310 4.3, R]:
- withhold a revocation, which the member sees within seconds (6.1);
- lose the customer and the routing fee;
- wait, possibly for weeks, for a natural stretch;
- confirm its own commitment in that stretch, about 380 vB at the stretch's rate. That is at least about 1.7 times what the member's claim burns, plus the host's tree path.

The gain is p, at most one payment per channel at a time (one release at a time, C2).

### 3.3 Compared with the trust Lightning accepts

| | Ours (#310) | Lightning with a coin | Lightning, coinless mobile (Phoenix-style) |
|---|---|---|---|
| Below-floor payments | Depend on the market; counted in `UNPROTECTED_MAX` (#310) | Trimmed HTLCs: up to 50,000 sat per channel by default (Core Lightning, Eclair) | The same, plus the peer's fee rate |
| Pinning, cycling of the receiver's claim | None possible in D on the claim as signed (a fee hook brings back a bounded pin and cost-only cycling on the added fee, 4.5) | Receiver: anchors with the carve-out (removed in Core 31.0); TRUC commitments specified (`zero_fee_commitments`), off by default; forwarder: rebroadcast, scans, budgets (cost only) | Relies on its peer to publish (1453) |
| Who picks the moment | **The host, up to E** (worse) | The payer's expiry | The peer, up to the expiry |
| Fee source | The payment; opt-in, the balance (D-wayout-1) or a coin | A reserved coin (10,000 to 25,000 sat per channel by default) | The HTLC, at the peer's rate |
| Offline receiver | Two towers hold the ladder | Must be online before the expiry | Must be online before the expiry |

**Verdict on question 2.** It is **not a trustlessness killer**. Against theft, what is left is what every layer-2 system leaves: the market, for payments smaller than their block space during the window. Ours is worse than Lightning on one axis (the host picks the moment) and better on three (no pin or cycle on the claim, no coin needed, offline receivers protected). The exposure is **concentrated on small payments to members with little in their channel, in high-fee years**, which is why the reserve question matters [R].

**A consequence to fix: today's floor refuses mid-sized payments.** Under #310 9.1 item 5, a payment below p_min counts toward `UNPROTECTED_MAX`, and the default p_min is max(50,000, twice the 90-day level). L6 refuses what overflows that budget (`channel.md` 7.3) [C]. `UNPROTECTED_MAX` is 1% of the channel and at most 10,000 sat (`channel.md` 1.2). So once #310 is built, a single payment between 10,001 sat and p_min to a coinless member is **always refused**, and a smaller one whenever the budget lacks room. The member never chose that. Section 4.6 (D-wayout-5) narrows it only for members whose backing is locked; for coinless members it stays as #310 set it.

---

## 4. The reserve question, precisely

### 4.1 Why a P2A output cannot be a reserve

P2A (BIP 433) is "keyless": "no signature or witness data at all are required to spend this output type" [V]. Value parked in a P2A output is free to the first spender: any node, any miner, at the next block. P2A is a **hook**: an output through which someone else's coin can pay a fee. The reserve must sit under a key the member (or its delegate) controls. **What the owner wants is a reserve reached through a hook, and that can work, with the limits of 4.5.**

### 4.2 What can hold a reserve

| | (a) A wallet coin (opt-in) | (b) Option F: a member-keyed fee output in the factory | **(b′) The member's balance on the host's commitment** (prior art: Delving 1453/1) | (c) A tower's coin (#348) | (e) A P2A hook: a hooked twin of the top rung |
|---|---|---|---|---|---|
| **What it is** | A confirmed coin in the member's wallet, signed into extra claim rungs as a second input (offline), or added live by CPFP on the claim's output (online) | D-clientfees-1 option F: part of the balance moved at creation into an immediately spendable keyed output | `to_remote` on the host's commitment is key-path only with no CSV (`channel.md` 4.3, CN-D4) [C]. Extra rungs spend it beside the payment output | The tower adds fees from its own coin, through (e) | A second, TRUC version of the top rung with a 240-sat P2A, signed **beside** the plain top rung at the same lock; held only by named helpers (4.5) |
| **Protects which payments** | Small ones, especially before the member has a balance | As (b′) | Small ones, once the member has a balance; X > 0.38 (p − 330) needed to help | Any, beyond p, if the tower pays | Any, beyond p, when a helper with a coin acts |
| **Against which attacks** | Natural stretch, bought spike (raises its price), host's moment. Not the hold (time). The backed rungs are `SIGHASH_ALL`, so nothing can be pinned on or cycled out of them | As (b′) | As (a) | As (e) | As (a), while a helper acts; the helper's child can be pinned (bounded) and cycled (cost only) (4.5) |
| **Sats at stake** | The coin, while a release is unsettled; **one coin per concurrent release**, across all factories | Value at creation, all life | Up to X of the balance, burned only if the host's commitment confirms in a stretch above the coinless top; X ≤ k·p and an absolute cap (4.3) | The tower's budget | The helper's child fee. The coinless top rate is unchanged until a helper acts; worst case afterwards, (p − 570)/165 (3.2) |
| **vbytes** | +58 vB per backed rung; or the CPFP child | A new output on every commitment (≈ 43 vB) | +58 vB per backed rung, at most 4 rungs (4.3) | The child, 153 vB [#348] | +13 vB on the twin only |
| **UX** | Must keep a coin unspent; on-chain setup | Smaller usable balance | A setting, off by default, turned on by a consent that echoes the cap: "Allow up to [k × payment, at most N sat] of your balance to pay fees for a payment you received, only if your host closes while fees are high" | A paid tower service | A tower option |
| **Trust** | None | None | None. A host-run tower can broadcast a matured rung, but only on schedule | Availability, and the tower's budget rule | None for the member's output (a P2A child cannot take it); the helper's budget is exposed to griefing |
| **Interaction with D and the ladder** | Backed rungs above the coinless top, continuing its locks (4.3) | — | As (a) | — | Same lock as the plain top rung; every rung TRUC (D-wayout-14) |
| **Interaction with the floor** | Lowers p_min for this member while the coin is locked (4.6) | — | Lowers p_min for this member while the backing is locked (4.6) | Lowers it only if contracted and locked | None while unused; worst case after use is the hooked row of 3.2 |
| **Verdict** | **Opt-in** | **Not needed for the claim**: (b′) is this output, already there. D-clientfees-5's record stays for the member's own commitment | **Opt-in, off by default** (D-wayout-1, D-wayout-13) | **With #348**, through (e) (D-wayout-4) | **Not default; after this analysis is reviewed and regtested** (D-wayout-3) |

**(d) Other sources, and why not:**
- **The host's funds.** The host is the adversary; a host-funded fee on the claim is what the host would stop paying.
- **Sign the rungs `SIGHASH_ALL|ANYONECANPAY`, so a tower can add inputs.** No. Any added input can be double-spent away, and that **reopens replacement cycling of the claim itself**: exactly the anchors-era handle Lightning could not remove (#333 2.1). The P2A twin of 4.5 has the same weakness for the **helper's bump**, but not for the claim: the twin pays its own fee and stays valid when the bump is removed.
- **An accelerator paid out of band.** Works for a claim already in the accelerator's mempool, with no hook at all, but it trusts the participating pools [V2]. It is useful as the member's manual "speed up" button (D-wayout-8).

The designer's own reserve (1242/1) is a coin the client moves on chain "and reserve[s] it for paying for unilateral close fees", "presented to end-users as 'deposit insurance'" [S]. That is (a), for the designer's unilateral-close case.

### 4.3 Balance backing: what it can cost, and what building it needs

**What it can burn.** A backed rung spends the payment output (p) and `to_remote` on n (balance B), and pays the member p + B − fee. Its fee is at most p − 330 + X. So:
- the **total fee** is at most p − 330 + X;
- the member's **extra loss** against an unbacked claim that loses the payment is at most X − 330.

**Why it is capped relative to the payment.** A flat X = 50,000 would let a 2,000-sat payment burn up to 51,670 sat. That is the opposite of the practice the prior art cites (Core Lightning's "Not spending %s in fees to get an HTLC worth %s!", LND's 50% budget, t-bast's "cap it to X% of the HTLC amount"), and of the owner's fee decisions: question 7 (c) pays automatically only up to the ordinary fee; Q10 lets the app act alone only on an earlier consent with the amount echoed; the 12-17 and 12-18 decisions removed climbing bids on member money. So (D-wayout-1, D-wayout-13):
- **X = min(balance on n, k × p, X_abs)**, with k and X_abs set by the person within limits (proposed k = 1, X_abs = 50,000, k at most 4);
- **off by default**; the person turns it on through a consent screen that echoes the cap (Q10). It is pre-signed, so it is a standing consent under Q10, re-confirmed when its terms change;
- the 4.2 UX text, and the activity entry when it is used (S20).

**Worst case per payment size** [M, `wayout.py`]: the top backed rung's fee (1 + k)p − 330.

| Payment | Coinless top fee | k = 1 | k = 2 | k = 4 |
|---|---|---|---|---|
| 2,000 | 1,670 | 3,670 | 5,670 | 9,670 |
| 5,000 | 4,670 | 9,670 | 14,670 | 24,670 |
| 10,000 | 9,670 | 19,670 | 29,670 | 49,670 |
| 20,000 | 19,670 | 39,670 | 59,670 | 50,000 cap: 69,670 |
| 50,000 | 49,670 | 50,000 cap: 99,670 | 99,670 | 99,670 |

The rung that confirms in a stretch at level L pays at most about 1.5 × 210 × L, so the worst case needs a stretch near the top rate.

**When it burns.**
- **A rational thief** in a stretch between the coinless and the backed top gains nothing: the backed rung confirms anyway, and the thief pays about 380 × L for its own commitment. So against theft it is a deterrent and should rarely burn [R].
- **An honest close also burns it.** A host that crashes between the fulfil and the revocation and is then closed by its own watcher, or a deadline-driven close of an HTLC it never saw settled (S2), triggers the ladder exactly as a thief does. #310 1.5 puts such drops at about 1 in 60,000 to 1,300,000 payments; the backed rungs burn above the coinless top only when such a close also falls in a stretch above the coinless top rate (the 3.2 shares). Rare, but not zero.
- **A griefer** (a host that pays to hurt) can make the member burn up to X − 330 more than a coinless member would, while paying about 380 × L plus its path.
- **Against a revoked n.** If the host publishes commitment n after revoking it, the backed rungs and the penalty both spend the payment output. A backed rung that wins pays up to p − 330 + X in fees that the penalty would have recovered (the `to_local` penalty is unaffected; penalties are one per output, `channel.md` 1). Rule: **a tower or watcher never broadcasts claim rungs against a commitment whose revocation it holds**; both blobs decrypt from the same commitment txid, so the tower can tell. A tower that never received the revocation cannot apply the rule, so this bound stands for a stale tower.

**What building it needs** (each a stated rule for the spec pass; section 8):
1. **The backing must not be spendable while it backs a claim.** `to_remote` on the host's commitment is a BIP 86 receive-chain output that the wallet finds by its gap scan (`channel.md` 4.3, D5); ordinary coin selection, a sweep or a restored wallet would spend it and silently void every backed rung. Rule: **the wallet never selects `to_remote` of a confirmed host commitment while an HTLC output on that commitment paying the member is unspent and its D window is open.** A wallet restored from words alone cannot apply this rule as written: without the channel backup it has neither the payment hash nor the channel state, so it cannot tell that an output of a confirmed host commitment is an HTLC paying the member. So the restored wallet applies the conservative form, which is chain-derivable: **it never selects `to_remote` of a confirmed host commitment while any other output of that commitment is unspent and fewer than D blocks have passed since it confirmed**; with the channel backup it applies the exact rule. A journaled lock records it for the activity view. A person who overrides it (a spend from another wallet holding the same words) is warned by S21.
2. **One set per commitment.** #310 6.7 allows one ladder per host commitment, so the backed rungs, and the `to_remote` value they commit to, are per commitment n.
3. **The signer: SG-2 extended explicitly.** SG-2 signs a backed rung only if: the second input is the outpoint (txid of host commitment n, the `to_remote` index) recomputed by the signer from its own channel state; its value is n's `to_remote` value from that state; the key is the receive-chain key at that output's derivation; the fee is at most p − 330 + X with X ≤ min(balance on n, k × p, X_abs) read from the person's recorded consent; the only output pays the member's key and is at least B − X + 330; the nSequence follows the schedule below; nVersion is 3; `SIGHASH_ALL`. A coin-backed rung (D-wayout-2) is the same with a named confirmed coin. **The safety rule also changes:** today the receive-chain key does not sign claim rungs; the spec pass adds that key use as a new safety-rule row (the reviewers place it near C2 and C12) and takes its number then.
4. **The schedule.** The backed rungs continue the coinless ladder above its top, at its ×1.5 step and its locks 1 + 2j (#310 5.1). With k ≤ 4 that adds at most 4 rungs (1 for k = 1 from 5,000 sat up, 2 at 2,000 sat). Backing is offered only for payments below the coinless p_min (at most 150,000 sat), where the ladder has at most 24 rungs, so the top backed rung matures by block 55, before D/2 = 72 at D = 144 [R, computed with #310's formula]. At D = 288 there is more room.
5. **Storage.** A backed rung is about 210 vB, about 430 bytes. At most 4 add about 1.7 KB per payment, within #310's 5.5 to 11 MB per 1,000 payments and the owner's 20 MB.
6. **The gates.** Under today's zero-balance gate, backing does nothing: a new member's first payments, the most exposed, have no balance by definition. It matters only once balances are allowed (the #215 and G43 gates).
7. **Warnings when backing is voided or smaller.** The release screen shows "backed by Y sat" when the balance on n covers less than k × p; S21 when the backing output is spent while live; and the setting's status when backing is off for this payment (below 0.38 (p − 330) it adds nothing and is not signed).
8. **Regtest checks** owed before any build: a backed rung confirming in a stretch; a backed rung against the penalty on a revoked n (the member's total asserted, as CS-18); the wallet refusing to spend the backing output; a restored wallet refusing it too.

### 4.4 Recommendation

- **Opt-in, off by default:** balance-backed rungs, X = min(balance on n, k × p, X_abs), k = 1 and X_abs = 50,000 proposed (D-wayout-1, D-wayout-13); a wallet coin (D-wayout-2).
- **With #348, not by default:** the hooked top-rung twin, for fee-paying towers, after the analysis of 4.5 is reviewed and regtested (D-wayout-3, D-wayout-4).
- **Not now:** option F for the claim.

### 4.5 The hook: the pinning and cycling analysis (OD-35)

OD-35 allows P2A plus rungs "only after its own pinning analysis". This is that analysis for the claim, for review. It also answers #348 (`TOWER-FEE.md`), which builds its fee-paying tower's claim option on this hook.

**The shape** (changed in round 1):
- **Every claim rung is TRUC (nVersion 3)** (D-wayout-14). Without TRUC a P2A child can pin up to the cluster limits under rule 3 (BIP 433 needs no TRUC). With TRUC, any child of the unconfirmed rung must be TRUC, there can be only one, and it is at most 1,000 vB (BIP 431 rules 2, 3 and 5). Making every rung v3, not only the hooked one, avoids mixing versions in the replacements; whether a v3 transaction may replace a v2 one was not checked here [U].
- **The plain top rung stays** at (p − 330)/152 with no anchor. **A hooked twin** of the top rung (same lock, a 240-sat P2A, fee p − 570, 165 vB) is signed beside it. So the coinless member's own top rate is unchanged as long as nobody uses the hook.
- **The twin goes only to named helpers** (a fee-paying tower under #348, the member's other wallet), never to the towers that only hold the ladder. A host-run tower that holds only the ladder therefore cannot put the twin in mempools.
- **A helper broadcasts the twin only with its child, as a 1p1c package that replaces the plain top rung** (package RBF, Core 28.0), and only when the market is above the plain top rate, so that the twin's lower rate costs nothing at that moment.

**What a helper must pay** [R]. The child (153 vB, #348) spends the 240-sat P2A and a confirmed coin, with T sat net from the helper's coin. The package rate is (p − 570 + 240 + T)/318 = (p − 330 + T)/318. It beats the plain top rung only when T > (p − 330) × (318/152 − 1) ≈ **1.09 × (p − 330)**, plus the incremental fee on the package. #348's "about 93% of the payment before its child adds anything" compares with a 165-vB rung paying p − 330; with a 240-sat P2A the rung's fee is p − 570, and the rate the package must beat is the plain top rung's. #348's package-rate figures (for example 22,130 sat for 100 sat/vB at 10,000 sat) are unchanged; only the break-even moves from 0.93 to about 1.09 × (p − 330) (D-wayout-18).

**Pinning** [R, BIP 431]:
- **Before any helper acts:** none. The twin is not in mempools, and the plain rungs carry no anchor.
- **After a helper acts, an occupant child.** Anyone who sees the twin can attach a child to it. TRUC bounds that child to 1,000 vB. A helper evicts it by sibling eviction at the occupant's fee plus the incremental fee on its own size. A low-rate occupant does not drag the twin below its own rate (chunk mining).
- **An occupant also blocks the plain rung.** To re-push the plain top rung over a twin carrying an occupant, the plain rung must out-pay the package: p − 330 > p − 570 + the occupant's fee, which fails once the occupant pays more than 240 sat. So after a helper has acted, a host can hold the claim at the **twin's own rate (p − 570)/165** at almost no cost (an occupant that is not mined costs nothing), until the helper evicts it. That is the "hooked twin, worst case" row of 3.2: for example 10,000 sat goes from 15.8% to 18.7% of lives (2024–2026, D = 144). It applies only to a claim whose helper started and then stopped.

**Cycling** [R]. The host can replace the helper's child with its own higher-fee child, then double-spend that child's other input, so the twin is left alone in mempools without the bump.
- The claim is not lost: the twin pays its own fee and stays; towers re-push the plain top rung, which replaces a lone twin (higher rate and higher absolute fee).
- The helper's coin is not spent by an evicted child (it is never mined). The helper must re-bid with a fresh child every block, which needs #260's fresh-txid-every-block engine and a per-incident budget (#348 D-towerfee-6).
- Each block the host stalls costs it at least about the helper's child fee, if a miner takes its replacement [#348 3.1].
- So cycling returns on the **added fee**, cost-only, as with Lightning's anchors. "No pinning or cycling" (section 0) holds for the claim as signed, not for the bump.

**Who can grief the helper.** A host can close at a moment it picks so that a helper spends, as it can make the member burn backing. The helper's per-incident and per-member caps (#348 3.3) bound it.

**Detection.** S18 and S19 (6.1) watch the hook.

**Verdict.** The hook can serve a fee-paying tower without lowering the coinless member's protection before it is used, and with bounded harm after. It costs a helper more than the payment to beat the plain top rung, so it is worth it only as paid insurance for small payments (as #348 concludes) or as a deterrent. Not in the default package; owed before adoption: this analysis reviewed, a regtest of the twin with an occupant, a cycled child and a re-pushed plain rung, and an answer to the [U] on v2/v3 replacement (D-wayout-3).

### 4.6 The per-member floor (D-wayout-5)

**Rule** (changed in round 1). For a coinless member, or one whose backing is not locked (4.3 item 1), **p_min stays #310's**: max(50,000, 330 + 152 × 2L), or 150,000 without server history. Nothing here lowers it.

For a member whose locked backing at commit covers its whole capped amount X = min(k × p, X_abs) for its chosen k and X_abs (changed in round 2: the cap is now in the formula), p_min may be lowered to

  p_min(k, X_abs) = min(#310's p_min, max(htlc_min, P(k, X_abs), (420L + 330)/(1 + k), 420L + 330 − X_abs)),

where:
- **P(k, X_abs)** replaces #310's 50,000 term. It is the smallest payment whose measured exposure with X = min(k × p, X_abs) is at most what #310 accepts for a coinless payment at 50,000 sat, in both periods [M, `wayout.py` `p_equiv`, round 2: the cap applied]. For the proposed X_abs = 50,000:

| D | Reference (coinless 50,000) | k = 1 | k = 2 | k = 4 |
|---|---|---|---|---|
| 144 | 5.7% (2024–2026), 7.1% (2017–2026) | 35,000 | 23,000 | 19,000 |
| 288 | 0 (2024–2026), 5.4% (2017–2026) | 34,000 | 23,000 | 18,000 |

  (each is the larger of the two periods' values: at D = 144, 2024–2026 gives 30,000 / 20,000 / 12,000; at D = 288, 25,000 / 17,000 / 10,000.) The check, at each table value, the exposure `wayout.py` prints [M]: since 2017, 7.06% at D = 144 against #310's 7.1%, and 5.40% at D = 288 against 5.4%; in 2024–2026, 5.66% at D = 144 against 5.7%, and 0 at D = 288. So every cell is at or below #310's accepted exposure in both periods. Round 1's k = 4 value, 14,000, ignored X_abs: 4 × 14,000 = 56,000 is above the cap, and with the backing capped at 50,000 a 14,000-sat payment is exposed in 7.7% of lives since 2017 at D = 144, above #310's 7.1% (reviewer A, M-R1). k = 1 and k = 2 are unchanged, because k × P(k) ≤ 50,000 there. With a smaller cap the reduction shrinks: at X_abs = 10,000, P(k, X_abs) = 50,000 for every k since 2017, so backing then lowers nothing.
- **(420L + 330)/(1 + k) and 420L + 330 − X_abs** are #310's second term for the backed rate: the top backed rate (p − 330 + min(k × p, X_abs))/210 is at least twice the 90-day level L. The first holds while k × p ≤ X_abs, the second once the cap binds. At today's L both are far below P(k, X_abs).
- **The backing only counts if locked** (4.3 item 1) and present on n at commit. If it is voided (S21), the payment is re-counted against #310's p_min and, if that overflows `UNPROTECTED_MAX`, the person is told.

This loosens `UNPROTECTED_MAX`'s scope only for backed members, and only to a point no more exposed than #310 already accepts, with the backing as actually capped. It is a [CRITICAL] row for the owner because it moves a merged safety bound.

---

## 5. Ways out

| Way out | Removes the race, or raises its cost? | Cost | Without a consensus change? |
|---|---|---|---|
| **D itself** (#310) | **Removes pinning and cycling** from the member's claim as signed; leaves the market | Payers' lock about +144 blocks (#310 9.6) | Yes, built on BIP 68 |
| **D = 288** (#333 D-cycle-9; D-wayout-6) | Halves the market exposure of small payments (10,000 sat: 15.8% → 8.4%; 50,000: 5.7% → 0, in 2024–2026) | About a day more of lock: 538 blocks on the last two hops under (b′) instead of 394. An LDK payer (cap 1,008) keeps 470: about 3 hops at Eclair's 144, 5 at LND's 80 [R from #310 9.6] | Yes |
| **Balance-backed rungs** (D-wayout-1) | **Removes the floor for a given member up to its backing**; raises the thief's cost | Up to X ≤ k × p of the member's balance, burned only in a stretch; +58 vB per backed rung | Yes |
| **A paid helper through the hook** (D-wayout-3, #348) | **Removes the floor for a given member up to the helper's budget** | More than the payment from the helper; bounded pin and cost-only cycling on the bump (4.5) | Yes |
| **Take the moment back:** the host's direct timeout on the member's own commitment gets `<D> CSV` (#333 D-cycle-1; D-wayout-7) | **Removes the host's choice of moment** for members who publish at a calm time; their HTLC-success has D blocks after their commitment confirms, not h | A script departure, new vectors; the coinless HTLC-success has one fixed rate (R, host-funded, D-claimsafe-3), so it needs D blocks with one clearing at R. One spike against many members who all publish when fees fall, priced per host (#310 1.3 item 6) | Yes |
| **Settle released payments faster** | Already as fast as it can be: the fulfil before any `commitment_signed`, quiet channel, revocation on reestablish first (#310 6.7, CE-2). The race exists only when the host deliberately withholds | — | Yes |
| **Refuse what cannot be protected** (p_min, `UNPROTECTED_MAX`) | Turns a loss into a refusal | Mid-sized payments refused (3.3); the per-member p_min (4.6) narrows it for backed members only; a strict mode that refuses everything below the floor is the member's opt-in (D-wayout-9) | Yes |
| **Split large payments** | Harmful: smaller parts sit nearer the floor. The opposite (one release per channel, MPP counted by hash) is kept | — | — |
| **PTLCs** | Neither: the race is the same with an adaptor signature. They end preimage scanning (a host-side concern) and add privacy. Claim size unchanged to first order [R, U] | A protocol upgrade | Yes |
| **Reputation, endorsement** | Neither. A withheld revocation is certain to the member but **not provable** to others (no signed receipt of the fulfil); the host's close and HTLC-timeout on chain are public, but look like a failed payment | Local host score and alerts (D-wayout-10) | Yes |
| **The host's collateral, or a burn** (the designer's 1143/13 idea) | A bond paid to the member "if the host times out a released payment" cannot be written without introspection: released means the secret was given off chain | — | Not without covenants |
| **A preimage leaf on the host's HTLC-timeout output** (the member could still claim during its delay W) | Equivalent to a longer D: the host's upstream delta must grow by W, and a final recipient always knows the secret, so the host needs that time anyway | As D + W | Yes, but no better than a larger D |
| **Shorter factory lives** | Shortens the host's choice of moment and the hold | More rounds | Yes |
| **Covenant-ready interfaces** | Keep the claim's fee source pluggable (payment, balance, coin, hook, later a sponsor) so that sponsors or feerate-dependent timelocks slot in (D-wayout-11) | None now | Only the future fixes need a consensus change |
| **Feerate-dependent timelocks** (Law) | **Would remove the host's ability to wait out a stretch, for every member**: the host's timeout would not mature while fees exceed what the claim can pay. Not the floor set by the FDT's own feerate bound (330 + 152 × that bound) | Consensus change | **No** |
| **Transaction sponsors** (Rubin) | Would let a helper pay for a claim with no hook; does not remove the floor by itself | Consensus change | **No** |
| **OP_EXPIRE** | Protects the host as forwarder, not the member | Consensus change | **No** |

**What removes the floor.** For a claim funded only by its payment, no policy change does. Outside funding removes it for the member who has it: the member's own backing, a coin, or a paid helper through the hook, each at the costs above. A consensus change (feerate-dependent timelocks) would remove the host's power to wait for every member at once. D-cycle-1 removes the host's choice of moment, but only for members that publish themselves. That nothing else exists is a search result, not a proof (D-wayout-12) [R].

---

## 6. Detection and alerting

The owner decided: every known attack is always detected, logged and alerted. The rules below carry #333 4.3's principle unchanged:
- **Act on one source.** Broadcasting a rung, pushing a fresh transaction or settling with a secret is free or bounded.
- **Log every signal, always.** The log is journaled with its evidence: txids, heights, servers, times.
- **Alert the person** only on two sources outside the host's operator, or the member's own node, **and** a confirmed chain fact wherever one exists (#333 4.3: "Only chain facts alert, except A3"). Mempool observations are telemetry. Never on one server's word.

Where a signal below alerts the person without a chain fact, or a known attack has no person-facing alert, the row says so and points to its decision (D-wayout-15 to D-wayout-17).

### 6.1 Every signal, what it means, who sees it

| # | Signal | Attack it reveals | Observed by | Certainty | Log | Person-facing alert |
|---|---|---|---|---|---|---|
| S1 | No `revoke_and_ack` within 30 s of the fulfil while connected | Withheld revocation | Wallet | Certain (that it is missing) | Always | After the grace: `payment_unsettled` (#310 1.6; #333 4.3 keeps it: "#310's `payment_unsettled` covers it") |
| S2 | The host goes silent or disconnects after a fulfil; reestablish fails (two counted attempts) | Withholding, or a host outage | Wallet | Certain that it is missing; the cause is uncertain | Always, each attempt | With S1: "<host> has not settled a payment you received; it stays claimable" (as S1) |
| S3 | The host's commitment n confirms with a released payment on it | The host closing to race | Wallet, towers, watcher (chain) | Certain | Always | A1 (#333 4.3) |
| S4 | A revoked host commitment confirms | Theft attempt | Wallet, towers (chain) | Certain | Always | A6; the penalty runs; claim rungs for n are not broadcast (4.3) |
| S5 | The claim is unconfirmed while blocks clear above its current rung | Market stretch, or a bought spike (cannot be told apart) | Wallet, towers (chain) | Certain that it is delayed | Always, with the stretch's rates | A2 at D/2; coin-holders get the offer to add fees; it names the backing used |
| S6 | k = 3 blocks clear at or below the highest matured rung (by package rate) and the claim is not in them | Censorship, a dead or host-run tower, an eclipse | Wallet, towers (chain) | Certain that it was left out | Always, per tower | A2b; the wallet broadcasts itself; out-of-band submission (D-wayout-8) |
| S7 | The host's HTLC-timeout confirms (after D) | Loss | Chain | Certain | Always | A3a: a loss, with the blocks, never "a bug" |
| S8 | Any other spend of the payment output, confirmed or in two independent mempools | Not valid as specified: a leaked key or a bug | Wallet, towers | Certain if confirmed | Always | A3b (#333's one exception, A3) |
| S9 | The claim vanishes from at least two independent mempools without a confirmed conflict, while its rate is above their minimum | Eviction or relay games; with the hook, cycling of a helper's bump (S19) | Towers | Two sources | Always, with fresh push | **None by itself** (mempool only, #333 4.3). It reaches the person only through the chain fact A2b (S6). Changed in round 1 (D-wayout-15) |
| S10 | The wallet's servers disagree on the tip by more than 2 blocks, or the host-supplied server lags the others | Eclipse, stale view | Wallet | Two sources | Always | "Your chain view is behind", with which servers. **A departure from #333 4.3** (no chain fact; none can exist for a stale view) (D-wayout-16) |
| S11 | Fee estimates of the counted servers differ by more than 2× | Estimate manipulation (it can mis-set p_min and the start rung) | Wallet | Two sources | Always | **No alert**: the maximum is used, as #310 9.1 item 6; shown in the server status. **A known attack without an alert** (D-wayout-17) |
| S12 | Fewer than two tower acknowledgements of the sealed blob, or of the seal | Tower down or refusing | Wallet | Certain | Always | Tower status; the release counts in `UNPROTECTED_MAX` (#310 6.1) |
| S13 | A host commitment in the mempool carrying a released payment, not yet confirmed | Early warning of S3 | Towers, wallet | One source | Always | None until S3 (the chain fact). **Not alerted by design** (D-wayout-17) |
| S14 | The secret appears in a mempool spend of a payment output the host offered upstream | Cycling against the host as forwarder | Host | One source suffices to act (checked by hash) | Always | Operator: settle upstream at once |
| S15 | A conflict on the host's HTLC-timeout input, or on its anchor child, that later vanishes, seen on two servers | Replacement cycling against the host | Host | Two sources | Always | Operator metric "cycling suspected" (#333 4.3) |
| S16 | The host's commitment or tree-step anchor child evicted by a foreign child | Pinning against the host's exit | Host | Two sources | Always | Operator log; fresh push |
| S17 | Fulfil-to-revocation latency per host above its own history (p99) | A slow or flaky host, a grace about to be needed | Wallet | Local | Always | Shown in the host's detail, not as an alarm (D-wayout-17) |
| **S18** | A foreign child on the hooked twin's P2A (not the helper's), seen on two servers | An occupant: pinning the helper's bump, or holding the claim at the twin's rate (4.5) | Helper, towers | Two sources | Always | Helper: sibling-evict within its budget; tower and operator metric. Person: none by itself (mempool only); the chain facts A2b or A3a carry it (#333 4.3) |
| **S19** | The helper's child replaced by a foreign child that then vanishes, seen on two servers | Cycling of the helper's bump (4.5) | Helper | Two sources | Always | Helper: a fresh child every block within budget; "cycling suspected" metric (#333 4.3's host-side counter, applied to helpers). Person: none by itself; A2b if the claim is then left out |
| **S20** | A backed rung confirms | The balance paid fees above the payment (a stretch, a griefer or an honest close) | Wallet (chain) | Certain | Always | "Your claim confirmed. Y sat of your balance paid fees to protect your payment of p sat (your setting allows up to X)." An activity entry under Q10 |
| **S21** | `to_remote` of n is spent, other than by a rung, while backed rungs are live | Backing voided: another wallet with the same words, or an override | Wallet, towers (chain) | Certain | Always | "The balance backing your payment of p sat was spent. The payment is now protected by its own value only." The payment is re-counted against #310's p_min (4.6) |

**What cannot be detected, stated plainly.** Whether a fee stretch is natural or bought (S5 reports the stretch, not its cause). Whether a tower is secretly the host's (S6 catches only its effect). A host's HTLC-timeout broadcast before it is final (nodes reject and do not relay non-final transactions, so nobody sees it). A spend or a child sent privately to miners before it confirms.

### 6.2 False-alarm control

- **Known txids never count.** The member's own rungs replacing each other (the plain ones, the backed ones and the hooked twin), the helper's own children, and the penalty ladder, are known.
- **Reorgs.** Chain-fact alerts wait one confirmation and are re-checked after a reorg.
- **Package rates.** S6 compares the rung with the lowest included **package** rate, so a cheap parent mined with its child is no false trigger (#333 4.3).
- **Two independent servers** for every mempool-based signal, never run by the host's operator (`watchtower.md` 7.2, `exit.md` 4.6).
- **Hysteresis.** S6 needs 3 blocks, S9 three repeats, S17 the host's own history. One alert per event, raised again only when its state changes.
- **Words.** Only certain facts accuse ("has not settled", "closed your channel while"). Uncertain ones describe ("network fees are above what your claim pays"). Nothing asks a coinless member to pay.
- **Rates to measure on signet:** S1 and S2 against honest hosts (expected near #310 1.5's 1 in 60,000 to 1,300,000 payments for a drop), and S6 against normal mining variance (a block may omit a matured rung by chance: the 3-block rule).

---

## 7. The recommended package

**Default** (for the owner):
1. **Build #310's pieces as designed**: D, the ladder, the hold, the seal, two towers and the drop, with **every claim rung TRUC** (D-wayout-14). This removes pinning and cycling from members' claims as signed. Until it is built, `UNPROTECTED_MAX` governs.
2. **D = 288** if piece I-1's routing check passes for LDK payers through at least 3 hops; otherwise 144 (D-wayout-6).
3. **The detection package** S1 to S21 with the rules of 6.2 and the labelled departures (D-wayout-10, D-wayout-15 to -17); the out-of-band "speed up" button and S6's automatic submission as an opt-in, for privacy (D-wayout-8).
4. **Towers re-push the highest matured rung every block** to at least two servers outside the host's operator (#333 7.1 item 2).
5. **p_min stays #310's for every member without locked backing** (D-wayout-5).

**Opt-in, by the person's consent with the amount echoed (Q10):**
- balance-backed rungs, X = min(balance on n, k × p, X_abs), proposed k = 1 and X_abs = 50,000 (D-wayout-1, D-wayout-13), with the per-member p_min of 4.6 while the backing is locked;
- a wallet coin reserve (D-wayout-2);
- strict mode (D-wayout-9).

**After review and a regtest:** the hooked top-rung twin for fee-paying towers (D-wayout-3, #348 D-towerfee-2).

**Later, without a consensus change:** take the moment back (D-cycle-1, D-wayout-7); PTLCs for privacy.

**Watch, needs a consensus change:** feerate-dependent timelocks and sponsors; keep the fee source pluggable (D-wayout-11).

**What remains after the package**, for whom:
- **Small payments to a member with neither backing nor coin nor helper:** the coinless rows of 3.2, counted in `UNPROTECTED_MAX` as #310 does. This is the honest residual the owner asked for (2026-12-17); it is not offered as a trust allowance.
- **A member whose two towers both fail while it stays offline for D blocks after the host's close:** the tower trust.
- **Time:** a withholding host holds the payment and the channel until it closes, at the latest E.
- **The burn** a host can force: up to p − 330 without backing; with backing, up to (1 + k)p − 330, capped by X_abs, while a thief gains nothing and pays more itself.
- **p_min looks backward:** it misses the life's floor in about 2–3% of lives (#310 4.6).

---

## 8. What changes where (by later PRs; nothing changes here)

| Where | Change |
|---|---|
| `CLAIM-SAFETY.md` 5.1, 6.6, 9.7 (CE-4, SG-2, T-1) | Every rung nVersion 3; backed rungs (a second input: `to_remote` on n, or a named coin) continuing the ladder's locks, at most 4; the hooked twin, if adopted; SG-2's checks of 4.3 item 3 |
| The safety rule | A row allowing the receive-chain key to sign backed claim rungs, with 4.3 item 3's checks (number taken by the spec pass) |
| `spec/channel.md` 7.3 (L6, L12) | p_min per member, only for locked backing (4.6) |
| `spec/channel.md` 4.3 and the wallet's coin selection | The lock on `to_remote` of a host commitment while a member's HTLC output on it is unspent and its D window open, and, for a wallet restored from words without the channel backup, the chain-derivable conservative form (any other output unspent and fewer than D blocks since confirmation) (4.3 item 1) |
| `spec/watchtower.md` | Backed rungs in the claim blob; never broadcast claim rungs against a commitment whose revocation the tower holds; re-push every block; the twin only to named helpers |
| `spec/local-api.md` | The backing setting and its consent screen (Q10), S1 to S21's attention codes and texts, the speed-up button |
| `spec/terms.md` | `claim_delay` D = 288 (if chosen) |
| `docs/THREAT-MODEL.md` 2.9 | The prior-art tables of section 2 |
| `TOWER-FEE.md` (#348) | The break-even of 4.5 (about 1.09 × (p − 330) against the plain top rung) and the twin's shape |
| The decision register | D-wayout-1 to D-wayout-18 (the coordinator adds rows) |

No first-milestone marker is added: nothing in `spec/` changes here. The spec pass that adopts these proposals adds one with an MT number where a proposal holds only for the advanceless trees (as #310 D-claimsafe-15 did).

---

## 9. Decisions

- **D-wayout-1** `[CRITICAL] Back each released payment with the member's balance on the host's commitment — position: to_remote on the host's commitment is key-path only with no CSV (channel.md 4.3, CN-D4), so extra pre-signed rungs can spend it with the payment output (prior art: Delving 1453/1, the receiver's main output as a fee source). It spends member money above the ordinary fee, so it meets the owner's question 7 (c) (automatic only up to the ordinary fee), Q10 (an earlier consent with the amount echoed) and the 12-17/12-18 removals of climbing bids. It burns in honest closes and for griefers too, not only against thieves — options: (a) off; (b) on by default with a cap relative to p (D-wayout-13); (c) opt-in with that cap; (d) a flat X = min(balance, 50,000) (the round-0 default: up to 25 times a 2,000-sat payment) — choice: (c), off by default, a consent screen that echoes the cap, a standing consent under Q10. Measured (2024–2026, D = 144): 10,000 sat from 15.8% to 10.2% at k = 1, 5.9% at k = 4 — revisit with the owner's answer, and after the regtests of 4.3 item 8.`
- **D-wayout-2** `[OPTIONS] A wallet coin reserve for members with no balance — options: none; pre-signed coin rungs (offline-capable; one coin per concurrent release; a coin rung remains valid against a later revoked n); live CPFP only (online) — choice: opt-in, under the same cap and consent as D-wayout-1; pre-signed coin rungs only on towers that apply the revoked-commitment rule of 4.3; the coin locked while its rungs are live; live CPFP always — revisit when the tower's revoked-commitment rule is built.`
- **D-wayout-3** `[OPTIONS] A P2A hook on the claim — position: the owner's "P2A reserve" in the place it works, a hook through which a helper's coin can pay; OD-35 requires its own pinning analysis first (4.5) — options: none; P2A on every rung (240 sat from every claim, lowers every rate); a 240-sat P2A on the top rung instead of the plain one (round 0: lowers the coinless top rate, 3.2's hooked row); a hooked TRUC twin beside the plain top rung, held only by named helpers; a tower-keyed anchor (+43 vB, 330 sat) — choice: the twin, NOT in the default package; adopted only after 4.5 is reviewed, a regtest shows an occupant, a cycled child and a re-pushed plain rung behaving as stated, and the v2/v3 replacement [U] is answered. A helper must spend about 1.09 × (p − 330) to beat the plain top rung; after a helper acts and stops, a host can hold the claim at (p − 570)/165 — revisit with the regtest and #348's review.`
- **D-wayout-4** `[OPTIONS] A tower's own coin — options: rungs signed SIGHASH_ALL|ANYONECANPAY (rejected: an added input can be double-spent away, reopening cycling of the claim); a tower-keyed anchor; via the hooked twin (D-wayout-3) — choice: reopened against the owner's 2026-12-20 direction: via the hooked twin, as #348 D-towerfee-2 proposes, under that study's budgets and with #260's fresh-child engine; not before D-wayout-3 is adopted — revisit with #348.`
- **D-wayout-5** `[CRITICAL] p_min per member — position: under #310 a payment below p_min counts toward UNPROTECTED_MAX (at most 10,000 sat), so a single coinless payment between 10,001 and p_min is always refused; round 0's formula min(#310's p_min, 330 + 420L − X) dropped the 50,000 term for every member, coinless ones included (2,850 sat at L = 6), which loosened a merged bound — options: keep #310's p_min for all; lower it only for members with locked backing ≥ min(k × p, X_abs), to min(#310's p_min, max(htlc_min, P(k, X_abs), (420L + 330)/(1 + k), 420L + 330 − X_abs)), with P(k, X_abs) the measured equivalent of #310's 50,000 term with the backing capped at X_abs (35,000 / 23,000 / 19,000 sat for k = 1 / 2 / 4 at D = 144, 34,000 / 23,000 / 18,000 at D = 288, X_abs = 50,000; since 2017 their exposure is 7.06% and 5.40%, at or below #310's 7.1% and 5.4%; round 1's 14,000 for k = 4 ignored the cap and gave 7.7%) — choice: the latter; coinless and unlocked members keep #310's p_min unchanged; voided backing re-counts the payment — revisit with signet refusal data and if the fee data are refreshed.`
- **D-wayout-6** `[OPTIONS] D for real factories (restates D-cycle-9 with refreshed figures) — options: 144; 288 — choice: 288 if piece I-1's routing check reaches an LDK payer through at least 3 hops at 144-block deltas (470 blocks left under (b′)); otherwise 144. At 288 the coinless 10,000-sat exposure in 2024–2026 falls from 15.8% to 8.4% and 50,000 from 5.7% to 0 (since 2017: 37.0% to 34.0%, and 7.1% to 5.4%) — revisit with the routing check.`
- **D-wayout-7** `[OPTIONS] Take the moment back (#333 D-cycle-1) — options: defer (#333's choice); schedule it after the first milestone — choice: schedule it after the first milestone, as the only change without a consensus change found that removes the host's choice of moment; it needs the received-payment leaf on the member's commitment to carry <D> CSV and new vectors — revisit when the hold has run on signet.`
- **D-wayout-8** `[OPTIONS] Out-of-band submission — options: none; a manual "speed up" through a public accelerator; automatic submission of the highest matured rung to pools' public endpoints on S6 — choice: both, as opt-ins: they reveal the claim to a third party and trust the pools that take part, but they bypass relay-level suppression — revisit if an endpoint proves unreliable.`
- **D-wayout-9** `[OPTIONS] Strict mode — options: none; a member setting that refuses every payment below its p_min instead of counting it — choice: an opt-in, default off — revisit with signet refusal rates.`
- **D-wayout-10** `[OPTIONS] The detection package — position: the owner's rule that every known attack is always detected, logged and alerted, under #333 4.3's confirmed-events rule — options: #333 4.3's A1 to A6 only; S1 to S21 with "log always, act on one source, alert on a confirmed chain fact with two sources" and the departures labelled (D-wayout-15 to -17) — choice: S1 to S21; section 6.1 states what cannot be detected (a natural against a bought stretch, a hidden host-run tower, non-final or private spends) — revisit with signet false-alarm counts.`
- **D-wayout-11** `[OPTIONS] Covenant-ready claim interface — options: none; a fee-source abstraction in the claim builder (payment, balance, coin, hook; later a sponsor) — choice: the abstraction when CE-4 is built, no other work — revisit if a consensus change with sponsors or feerate-dependent timelocks is scheduled.`
- **D-wayout-12** `[UNCLEAR] What removes the floor — position: for a claim funded only by its payment, no policy change found removes it (section 2.3 is a search, not a proof); outside funding (backing, a coin, a paid helper through the hook) removes it for a given member today; a consensus change (feerate-dependent timelocks) would remove the host's ability to wait for every member, though not the floor set by the FDT's own feerate bound (330 + 152 × that bound) — options: accept the floor (counted, refused, or backed by the person's choice); wait for a consensus change — choice: accept, with D-wayout-1 to -6 narrowing it — revisit if a proposal is found or a consensus change is scheduled.`
- **D-wayout-13** `[OPTIONS] The backing cap — position: a flat cap burns many times a small payment (51,670 sat for 2,000 at X = 50,000), against the owner's fee decisions; t-bast's 1453/4 caps the fee "to X% of the HTLC amount" — options: k = 1 (worst extra ≈ p; 10,000 sat: 15.8% → 10.2%, 2024–2026, D = 144); k = 2 (≈ 2p; → 9.3%); k = 4 (≈ 4p; → 5.9%); each with an absolute cap X_abs (10,000; 50,000) — choice: X = min(balance on n, k × p, X_abs), the person picks k up to 4, proposed k = 1 and X_abs = 50,000, echoed at consent — revisit with the owner's answer to D-wayout-1.`
- **D-wayout-14** `[DEVIATION] Every claim rung TRUC (nVersion 3) — position: #310's rungs are not required to be TRUC; the hook needs TRUC to bound a child to 1,000 vB (BIP 431), and mixing versions among replacements was not checked [U] — options: v3 only on the hooked twin; v3 on every rung; no TRUC — choice: v3 on every rung (no cost: each rung's parent is confirmed and is far below 10,000 vB) — revisit if a v3 rung relays worse on signet.`
- **D-wayout-15** `[DEVIATION] S9 (claim vanished from two mempools) — position: round 0 alerted the person on mempool evidence alone, changing #333 4.3's "and" into "or"; register row 1170's direction mentions two-server conflict alerts, but #333's D-cycle-4 chose chain facts — options: alert on two servers (row 1170's wording); no person alert, telemetry plus fresh push, the person hears through A2b's chain fact (#333) — choice: #333's rule; S9 is telemetry — revisit if the owner prefers row 1170's two-server alert.`
- **D-wayout-16** `[DEVIATION] S10 "your chain view is behind" — position: it alerts on server disagreement with no chain fact, a departure from #333 4.3; for a stale or eclipsed view no chain fact can exist ("wherever one exists") — options: alert (two sources, one of them may be the member's own node); log only — choice: alert, worded as a fact about the servers, accusing nobody — revisit with signet false-alarm counts.`
- **D-wayout-17** `[DEVIATION] Known attacks without a person-facing alert — position: the owner's rule says every known attack is alerted; S11 (estimate manipulation) is defended by using the maximum estimate, S13 (a host commitment in the mempool) is followed by S3's chain fact, S17 (a slow host) is not an attack by itself — options: alert on each; log and show in status (S11 in server status, S17 in host detail), S13 silent until S3 — choice: the latter, since an alert would ask nothing of the person and would rest on mempool or one-server evidence — revisit if the owner wants them as alerts.`
- **D-wayout-18** `[UNCLEAR] Reconciling with #348 (TOWER-FEE.md) — position: #348 1.3 takes the hooked top rung as 165 vB paying p − 330 and gives the helper's break-even as about 0.93 × (p − 330); with a 240-sat P2A the rung's fee is p − 570, and with the plain top rung kept (4.5) the package must beat (p − 330)/152, so the break-even is about 1.09 × (p − 330); its package-rate figures are unchanged — options: #348 adopts this study's twin and figure; #348 keeps a single hooked top rung (then the coinless top rate drops, 3.2's hooked row) — choice: the twin; #348's 1.2 claim row and 1.3 should be updated in its own PR — revisit when #348 is next revised.`

---

## 10. Sources (read 2026-12-21 unless marked)

**The designer [S].** Delving topic 1143, posts 13 (2024-09-26), 16 (2024-10-02), 26 (2024-10-09) and 27 (2024-10-09); topic 1242, post 1 (2024-11-04). `https://delvingbitcoin.org/raw/1143/<n>`, `https://delvingbitcoin.org/raw/1242/1`.

**Mailing lists [V].**
- Corallo, "RBF Pinning with Counterparties and Competing Interest", 2020-04-21: https://mirror.b10c.me/lists/bitcoindev/a09f5291-e7c0-0aca-6971-03ace0c38dff@mattcorallo.com/
- Riard's disclosure (2023-10-16), with Osuntokun's reply quoted: https://www.mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13005.html; the rest of the 2023 thread as `REPLACEMENT-CYCLING.md` 2.1 and 2.2 (msg13007, 13008, 13028, 13048).
- Todd, presigned variants, 2023-10-20: https://www.mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13044.html
- Corallo's reply, 2023-10-20: https://mirror.b10c.me/lists/bitcoindev/1a84a36c-ec23-43b5-9a61-1aafdc188892@mattcorallo.com/raw
- Rubin, fee sponsoring, 2020-09-19: https://mirror.b10c.me/lists/bitcoindev/20200919133716.d5ofags2tprlvpqm@ganymede/T/
- Law, feerate-dependent timelocks, 2023-12-15: https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13193.html
- Todd, Libre Relay, 2024-06-20: https://mirror.b10c.me/lists/bitcoindev/ZnRZ6zhON4oT5Sg9@petertodd.org/

**BIPs [V].** BIP 125, 331, 431 and 433, at `https://github.com/bitcoin/bips/blob/master/bip-0XXX.mediawiki`.

**Bitcoin Core [V].**
- Release notes 0.19, 28.0, 29.0, 29.1, 30.0 and 31.0: `https://github.com/bitcoin/bitcoin/blob/master/doc/release-notes/release-notes-<v>.md`.
- PRs #15681, #29306 and #31385; issue #28699.

**BOLTs [V].** BOLT 2 (deadlines, `cltv_expiry_delta` selection, trimmed HTLCs), BOLT 3 (`zero_fee_commitments`, `shared_anchor`) and the feature bit 40 entry in BOLT 2: https://github.com/lightning/bolts

**Implementations [V].**
- LND: `lnwallet/wallet.go` (`AnchorChanReservedValue`), `htlcswitch/switch.go` (`DefaultMaxFeeExposure`), `chainreg/chainregistry.go` (80), the sweeping docs, the watchtower docs.
- Core Lightning: `doc/lightningd-config.5.md`, `lightningd/options.c`, `lightningd/onchain_control.c`.
- Eclair: `eclair-core/src/main/resources/reference.conf`.
- LDK: `lightning/src/util/config.rs` (`negotiate_anchor_zero_fee_commitments`), `BumpTransactionEvent`; ldk-node `src/config.rs`.
- LND PR #8751 (open).

**Other systems [V].**
- Phoenix FAQ: https://phoenix.acinq.co/content/faq.md
- Delving 1453, posts 1 and 4: https://delvingbitcoin.org/t/1453 (raw: `https://delvingbitcoin.org/raw/1453`)
- Arkade: https://docs.arkadeos.com/learn/security/unilateral-exit, https://docs.arkadeos.com/learn/core-concepts/vtxo-lifecycle-and-liveness.md, https://docs.arkadeos.com/contracts/v0.3/lightning-swaps
- Second's bark: https://second.tech/docs/learn/payments-lightning.md (both Bark quotes)
- LN-Symmetry recap: https://delvingbitcoin.org/t/ln-symmetry-project-recap/359
- Optech topics: timeout trees (newsletter 270), HTLC endorsement.
- MARA Slipstream: https://ir.mara.com/news-events/press-releases/detail/1343/marathon-digital-holdings-launches-slipstream

**Secondary [V2].**
- The mempool.space Accelerator's launch: The Block, 2024-07-29.
- Optech calling feerate-dependent timelocks a soft fork.
- LND #10919 (via Optech).

**Companion study.** `TOWER-FEE.md` (#348, branch `tower-fee`, open), sections 1.2, 1.3 and 3.

## 11. What this study did not check, and reproducing

**Not checked:**
- A regtest run of a backed rung, of the hooked twin (an occupant, a cycled child, a re-pushed plain rung) or of S6.
- Whether a v3 transaction may replace a v2 one in Core's policy (moot if every rung is v3).
- The exact size of a backed rung (58 vB is the BIP 341 key-path input).
- Eclair's and LND's `zero_fee_commitments` status first-hand (a reviewer's reading is cited).
- Phoenix's current channel type.
- The Breez, Muun, Green, Zeus and Electrum docs.
- ViaBTC and F2Pool accelerators.
- Whether any pool's public submission endpoint accepts a TRUC transaction.
- Block data at full resolution: #310 3's limits apply, with 72-block points (2024–2026) and about 147-block points (since 2017).

**Reproducing.**
- Fetch mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}` as `fr3m.json`, `fr3y.json` and `frall.json`.
- Run `python3 -I tools/claimsafe/wayout.py fr3y.json 1704067200 2024-2026`, the same with `frall.json 1483228800 2017-2026`, and with `fr3m.json -` for the last 90 days.
- The script reuses `round1.py`'s loader unchanged. It prints the 3.2 rows (including X = 2p, 4p and the hooked worst case), P(k, X_abs) of 4.6 with X_abs = 50,000 and the exposure at each P(k), today's level and the worst-case fees of 4.3.

---

## 12. Changes, round 1

Both reviews (A and B) reproduced the numbers and found the problems in claims and recommendations. Every High and Medium is addressed:

| Finding | Fix |
|---|---|
| A-H1, B-H1: TRUC called a fix; full RBF "fixes the 2020 pin"; Lightning "deployed" TRUC; Antoine quoted without his caveat | 0, 2.1, 2.2, 2.4, 3.3: TRUC bounds rule-3 pinning (BIP 431 quoted), per node and by adoption; full RBF removed the opt-out-flag variant only, with Corallo 2020's doubt quoted; Lightning's TRUC is specified, off by default; Corallo 2020 quoted with "though see [2] for qualifications", "incredibly low" and footnote [2] |
| B-M1: `zero_fee_commitments` missing | New 2.2 row (BOLT 3 quoted, LDK default `false`), cited as the hook's precedent |
| A-H2, B-H2: "only a soft fork removes the floor"; sponsors and OP_EXPIRE listed as removing the race | 0, 2.3, 2.4, 5, D-wayout-12: for payment-only funding no policy change removes it; backing or a paid helper removes it for a given member; feerate-dependent timelocks would remove the host's waiting power for all, not a dust-level floor; sponsors remove the handle, not the floor; OP_EXPIRE protects the host. "Consensus change" where the sources say so |
| A-H3, B-M2, B-L2, B-L3: the invented 1453 quote; SIGHASH wording and "only forwarders" misattributed to Riard; P2A beside 1143/26; LDK and Corallo citations not at source; 1453/1 as prior art | 2.1: 1453/1 quoted as a proposal, 1453/4's sentence placed in its post and context; 1453/1 credited as prior art for D-wayout-1 and the ladder, "(new)" dropped; Riard's "malleable" sentence and his list of other protocols quoted, the SIGHASH sentence given to Corallo 2023; P2A cited to 1143/13 (with "by itself it is unsafe") and 1242/1 (verbatim); Riard's "yet to be determined" replaces the LDK quote; the hash-rate remark is no longer attributed to Corallo; 1242/1's reserve cited in 4.2 |
| A-H4, B-M4: D-wayout-5 removed #310's 50,000 term for coinless members | 4.6, D-wayout-5 [CRITICAL]: coinless and unlocked members keep #310's p_min; backed members only, from the measured equivalent P(k) |
| A-H6, B-M3: backing default burns far above p; "costs nothing"; owner decisions not cited | 4.3, D-wayout-1 [CRITICAL], D-wayout-13: off by default, X ≤ min(balance, k·p, X_abs), consent with the cap echoed; worst case per payment size; honest-close, griefer and revoked-n burns stated; Q7 (c), Q10, 12-17, 12-18 and OD-35 cited |
| A-M2, B-M4: not buildable (wallet can spend the backing; SG-2; revoked n; gates; schedule) | 4.3 items 1 to 8: a chain-derivable coin lock; SG-2's checks listed and a new safety-rule row; the tower's revoked-commitment rule; at most 4 rungs maturing by block 55; storage; gates; warnings (S21); regtests |
| A-H5, A-M1, B-M5: the hook skipped OD-35, needs TRUC, reopens cycling of the bump, lowers the coinless top rate | 4.5: the analysis; every rung TRUC (D-wayout-14); a hooked twin beside the plain top rung, held only by named helpers; pinning and cycling bounded and stated; the worst-case rate modelled (3.2); not in the default package (D-wayout-3); #348 reconciled (D-wayout-18) |
| A-M3, B-M6: the alert rule changed in transcription; known attacks not alerted; the hook unwatched | 6: #333's "and" restored; S9 is telemetry (D-wayout-15); S10 (D-wayout-16) and S11, S13, S17 (D-wayout-17) labelled; S18 to S21 added; section 0 no longer says every attack leaves a signal |
| Low and nits | A-L1: floor about 940 sat with 1,250 as the coarse bound; A-L2: "always refused"; A-L3: Eclair's key, 0.19's wording paraphrased, Bark quotes on one page; B-L1: the table is the script's output; B-L4: "not a forward guarantee"; B-L5: the 12-17 rejection cited; B-L6: periods named in D-wayout-6; B-N1: 30.0 paraphrased, 31.0's date dropped |

## 13. Changes, round 2

Reviewer A's re-check of round 1 found one Medium and two Lows; reviewer B acknowledged round 1. Nothing else changed.

| Finding | Fix |
|---|---|
| A-M-R1: P(4) = 14,000 ignored the absolute cap X_abs = 50,000, so a backed 14,000-sat payment was exposed in 7.7% of lives since 2017, above #310's 7.1% | `wayout.py` `p_equiv` now uses X = min(k × p, X_abs) and prints the exposure at each P(k). 4.6 and D-wayout-5: the cap is explicit in the formula, p_min(k, X_abs) = min(#310's p_min, max(htlc_min, P(k, X_abs), (420L + 330)/(1 + k), 420L + 330 − X_abs)); P(4) = 19,000 at D = 144 and 18,000 at D = 288; since 2017 the exposure is 7.06% (D = 144) and 5.40% (D = 288), at or below #310's 7.1% and 5.4%. k = 1 and k = 2 are unchanged. Same data files as round 1 |
| A-L-R1: the backing lock called chain-derivable | 4.3 item 1 and section 8: a wallet restored from words without the channel backup applies the conservative, chain-derivable form (never select `to_remote` of a confirmed host commitment while any other output of it is unspent and fewer than D blocks have passed); with the backup, the exact rule |
| A-L-R2: "not an absolute dust-level floor" under feerate-dependent timelocks | 0, 5 and D-wayout-12: "not the floor set by the FDT's own feerate bound (330 + 152 × that bound)", as 2.3 already says |
