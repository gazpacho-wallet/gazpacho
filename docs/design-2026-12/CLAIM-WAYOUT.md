# Claim safety: prior art, the reserve question and the ways out (for the owner)

Research study, 2026-12-21, job `wayout`. **SAFE lane, documents only.** It proposes rule changes (D-wayout-1 to D-wayout-12) but changes no spec, code or test. One small model script is added under `tools/claimsafe/`. Proposed, for the owner and for review.

**Built on tentative owner decisions (2026-12-07), on `CLAIM-SAFETY.md` (#310, merged) and on `REPLACEMENT-CYCLING.md` (#333, merged).** #310's pieces (CE-1 to CE-5, SG-1, SG-2, T-1 to T-3, J-1) are not built yet. Until they are, `UNPROTECTED_MAX` and today's B0 rules (B0-14, B0-15, B0-17) govern, and nothing here opens a balance above the cap.

**Scope.** As #310: the first milestone's advanceless design-2 trees (today's tree T and the solo tree of #309). The optional timed layer (`full-scope/03`) reopens the race and needs its own study (#333 D-cycle-8).

**The owner's questions.** "Everyone has this problem? How is it fixed or mitigated? Examine our design and trustless model and see if there is a way out. Is this a trustlessness killer, or only for small users with no sats? Could I keep some sats in a P2A reserve for this? What can be done to detect, mitigate or bypass these issues?"

**Marks.**
- **[S]** The SuperScalar designer's posts, read at `delvingbitcoin.org/raw/<topic>/<post>` on 2026-12-21. The repository keeps no local copy; `SOURCES.md` names these raw pages as the copy of record.
- **[V]** Read at the cited primary source on 2026-12-21: a mailing-list post, a BIP, release notes, a BOLT, or project source or docs. URLs are in section 10.
- **[V2]** Only a secondary source was read (Optech, the press, or a search summary).
- **[U]** Not verified here.
- **[C]** Spec or code on main at `8e787166`.
- **[#310]**, **[#333]** Carried over from those studies, not re-checked.
- **[M]** Measured here from public block data with `tools/claimsafe/wayout.py` (section 11).
- **[R]** Reasoned here.

---

## 0. The answer, in plain words

**Everyone has this problem.** Every system where a payment in flight must be claimed on chain before a counterparty's timeout has it. That includes Lightning (HTLC pinning since 2020, replacement cycling since 2023, fee spikes always), Ark (its Lightning receive and its exits), Phoenix-style mobile wallets and SuperScalar itself. Nobody has a deployed fix for its core. Every deployed measure **raises the attacker's cost**. The two partial fixes are full RBF (against the 2020 opt-out pin) and TRUC (against absolute-fee pins in TRUC packages); neither touches cycling or fee spikes. The proposals that would remove the race outright need a soft fork: feerate-dependent timelocks, transaction sponsors and OP_EXPIRE (OP_EXPIRE helps the forwarder, not the receiver) (section 2).

**Our design already removes two of the three attacks for our members.**
- **Pinning and cycling are gone.** The member's claim spends the host's confirmed commitment. For D blocks nobody else can spend that output, so there is nothing to pin with and nothing to cycle against (#310 1.4, #333 1.2) [C, #310].
- **What remains is the market.** A host that wants to steal must wait, until E, for a natural fee stretch in which the whole payment cannot buy the claim's 152 vB for D/2 blocks. Then it must close in that stretch, at its own cost and with the customer lost.

**It is not a trustlessness killer** (section 3).
- Above a floor, no host can keep a released payment, whatever the member does: coinless or not, asleep or awake, at any depth in the tree. The floor is about **940 to 1,250 sat at today's fee level** (the last 90 days, D = 144) [M].
- Below it the member is trusting the market, which is the same kind of trust Lightning's trimmed HTLCs ask for. Lightning implementations accept 50,000 sat of such exposure per channel by default (Core Lightning, Eclair) [V], and a coinless Phoenix user trusts its LSP's fee rate outright [V].
- What is worse than Lightning is that **the host, not the payer, picks the moment**. So small payments face the worst stretch of a whole factory life. Since 2017, a 10,000-sat payment could have been waited out in up to 37% of 30-day lives; in 2024–2026, in up to 16% [M].

**"Only for small users with no sats?" Almost.** What is exposed is **small payments to members with little in their channel**, in high-fee years, from a host willing to wait and lose the customer.
- Large payments are safe: from about 100,000 sat in 2024–2026, and from about 200,000 sat since 2017.
- A member that has sats can protect its small payments **with its own channel balance, without any coin** (D-wayout-1, below).

**The reserve.** A P2A output cannot hold a reserve: it is keyless, so the first person to see it takes it. But three things can, and one of them **is already in the factory**:
- **The member's own balance on the host's commitment.** That output (`to_remote`) is key-path only, with no CSV (`channel.md` 4.3, CN-D4) [C]. So the member can pre-sign extra claim rungs that also spend it, with the towers holding them like the rest of the ladder. That backs a payment with up to X sat of the member's own balance:
  - **X = 50,000 cuts a 10,000-sat payment's exposure from 15.8% to 5.6% of lives at D = 144 in 2024–2026, and to 0 at D = 288** [M];
  - **it costs nothing unless a host actually closes in a stretch**, and a rational thief then gains nothing, so it does not try (section 4.3).
- **A wallet coin**, the same way, for members with no balance yet (opt-in).
- **A P2A hook on the claim's top rung**, so that anyone holding a coin (the member's other wallet, a tower, a friend) can add fees beyond the payment when it matters. P2A is the right tool here: **a hook for a reserve, not the store**.

**The ways out** (section 5). No soft-fork-free change removes the race; only a soft fork could (feerate-dependent timelocks). These narrow it:
- **D = 288 instead of 144** roughly halves small-payment exposure. It costs payers about a day more of lock.
- **The balance-backed rungs** (above).
- **Taking the moment back from the host:** delay the host's timeout on the member's own commitment too (#333 D-cycle-1, a script change). The member can then publish at a calm moment of its own choosing.
- **The floor and the budget**, set per member from what it can back.

**Detection** (section 6). Every known attack leaves a signal the wallet or its towers can see, from a withheld revocation (seconds) to a claim left out of blocks that would take it (three blocks). Everything is logged always. The person is alerted on chain facts, or on two independent servers, never on one server's word.

**Recommended package** (section 7):
- build #310 as designed;
- add the balance-backed rungs (default X = the smaller of the balance and 50,000) and the top-rung P2A hook;
- D = 288 if the routing check of #310 piece I-1 passes, else 144;
- per-member p_min;
- the detection package;
- opt-in: a wallet coin and a larger X;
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

So the member's claim has **no handle** (nobody else can spend its input during D) and **no deadline before the host acts**. Depth in the tree does not matter: the host must publish the path to reach its commitment, at its own cost. What is left is:
- **the market:** fees above the top rung (p − 330)/152 sat/vB for D/2 blocks;
- **the host's choice of moment,** up to E;
- **one honest tower,** or the member's own device online once within D;
- **time:** the payment, and the channel, are held until the host closes or E.

---

## 2. Prior art: who has this problem, and every mitigation

### 2.1 Who has it

| System | Its form of the race | What it accepts or does | Source |
|---|---|---|---|
| **Lightning, HTLC pinning (2020)** | Corallo, 2020-04-21: a receiver can "use RBF Pinning to steal in-flight HTLCs", spending "using the preimage with a low-fee, RBF-disabled transaction"; "This leaves B short the HTLC value." Antoine (Riard) "pointed out that this is an issue in today's light as well" | Anchors with the CPFP carve-out (Core 0.19), then TRUC | [V] |
| **Lightning, replacement cycling (2023)** | Riard, 2023-10-16; CVE-2023-40231 to 40234 (LDK, Eclair, LND, Core Lightning). Only forwarders are at risk; anchors' `SIGHASH_SINGLE\|ANYONECANPAY` HTLC signatures made it work on both sides | Rebroadcast, mempool preimage scans, larger deltas, deadline budgets (2.2). LDK: "no mitigations which exist today are considered robust" | [V, #333 2.1, 2.2] |
| **Lightning, fee spikes** | BOLT 2's deadlines: a node MUST fail the channel when an HTLC it offered (or fulfilled) is past its deadline; a fulfilled HTLC has "a deadline of `2R+G+S` blocks before `cltv_expiry`". A receiver that cannot confirm in time loses | Fee-bumping reserves (LND 10,000 sat per anchor channel up to 100,000; Core Lightning 25,000; ldk-node 25,000); claims abandoned when uneconomic (Core Lightning: "Not spending %s in fees to get an HTLC worth %s!"; LND: no sweep while the amount is below its fees) | [V] |
| **Lightning, trimmed HTLCs** | BOLT 2: a trimmed HTLC "cannot be claimed on-chain, instead being turned into additional miner fees" | Accepted by default up to 50,000 sat per channel (Core Lightning `max_dust_htlc_exposure_msat`, Eclair `dust-tolerance.max-exposure-satoshis`), 500,000 sat of fee exposure in LND (`DefaultMaxFeeExposure`), and a rate multiplier in LDK | [V] |
| **Mobile Lightning (Phoenix-style)** | t-bast, Delving 1453 (2025-02-18): "most mobile wallets don't have on-chain utxos available"; they "will mostly rely on their peer publishing their commitment transaction"; "the wallet peer decides the feerate" | Phoenix FAQ: "trust-minimized, but not trustless". Whether today's Phoenix uses LSP-set `update_fee` with no anchor is not stated anywhere read [U] | [V] |
| **Ark** | Arkade: "a user needs some onchain bitcoin to exit"; "When fees spike, exiting a small virtual output can cost more than it holds"; the operator "can sweep a virtual output that you have not renewed". Lightning receive: "The client claims the payment, so it must be running when the payment arrives"; "If the claim window closes first, the outcome is `lapsed`". Bark: "you are trusting that the server actually deleted the ephemeral keys"; "Bark doesn't start an emergency exit automatically when a Lightning receive claim fails" | Liveness, executors that claim for the user, exit fees from an on-chain coin | [V] |
| **SuperScalar (the designer)** | 1143/13: a coinless client "cannot feebump the latest leaf node above the prevailing confirmable rate"; "The LSP waits for a high-fee period". 1143/27: "the incentive for the LSP is to respect the timeout of the HTLC". 1143/16: "participants ***MUST*** drop the construction onchain" | The burn of the LSP's stock (1143/13, /16); the inversion of timeout default (1143/26, 1242/1); P2A on tree nodes | [S] |
| **Timeout trees (John Law, 2023)** | The funder can "reclaim any channel funds that have not been put onchain after an expiry" | His feerate-dependent timelocks (2.3) | [V] |
| **Watchtowers** | LND's tower publishes only the "signed revocation transaction". No tower that claims an incoming HTLC for an offline receiver was found, in any implementation or proposal | — | [V; not found] |

### 2.2 Deployed mitigations: fix, or cost only?

| Mitigation | Where, since when | What it does | Fix or cost? | Numbers given by sources |
|---|---|---|---|---|
| Rebroadcast every block, with fresh transactions | LDK 0.0.115 and 0.0.118; Eclair 0.9.0; Core Lightning (credited by the disclosure) | Makes a cycler pay on every cycle | **Cost only.** Does not stop an attacker connected to hash rate (Corallo) | Optech 274: safe up to a bit below x·y·z (x cost per cycle, y blocks, z rebroadcasts per block) [V, #333] |
| Mempool preimage scanning | LND 0.16.1 (2023-04); Eclair "since its very early versions" | Takes the secret from a conflicting spend before it vanishes | **Cost only.** Blind to a spend fed to the victim's node directly, or sent privately to miners [V, #333; the private route I] | — |
| Larger `cltv_expiry_delta` | LND 40 → 80 in 0.16.1. Defaults today: LND 80, Core Lightning 34, Eclair 144, LDK 72. BOLT 2 suggests `3R+2G+2S`, "at least 34" | More blocks (y) to defend in | **Cost only** | Optech: at 1% honest-spend presence in miners' mempools, a 70-block delta gives the attack about a 50% chance of failing [V, #333] |
| Deadline-aware fee budgets | LND 0.18 sweeper: 50% of the HTLC by default, a linear fee function | The defender bids more as the deadline nears | **Cost only**, paid partly by the defender | Morehouse: the attacker "must generally spend at least 20x the value of the HTLC", about 200x with rebroadcast every minute [V, #333] |
| Fee-bumping reserves | LND `AnchorChanReservedValue` 10,000 sat (max 100,000); Core Lightning `min-emergency-msat` 25,000 sat; ldk-node 25,000 per channel; Eclair raises urgency below 10 UTXOs | Lets a coin-holder bid at all | **Enabler**, not a fix. Core Lightning: "may be insufficient for multiple closes at once" | [V] |
| CPFP carve-out | Core 0.19 (#15681) | One extra child for two-party contracts | Pinning mitigation; **removed in Core 31.0** with cluster mempool | [V] |
| Full RBF | Default in Core 28.0; the option removed in 29.0 | An "RBF-disabled" spend can always be replaced | **Fixes the 2020 opt-out pin** (rule 3's absolute-fee pin remains outside TRUC) | [V] |
| TRUC (v3) | Core 28.0 (BIP 431); sibling eviction (#29306) | One unconfirmed child of at most 1,000 vB; parent at most 10,000 vB | **Fixes absolute-fee pinning inside TRUC packages**, per node ("limited to the individual node's mempool"). Silent on cycling; Optech: v3 does not prevent it | [V; Optech V, #333] |
| 1p1c package relay, package RBF | Core 28.0; wider topologies in 30.0 | A low- or zero-fee parent relays with its child | Fixes the relay floor for pre-signed parents. Not cycling | [V] |
| P2A (pay-to-anchor) | Core 28.0 (BIP 433, "Deployed") | A "keyless" output anyone can spend to attach a child | **Enabler** for third-party bumping. It is itself a handle: anyone may take the child slot | [V] |
| Ephemeral dust | Core 29.0 | One dust output in a zero-fee transaction | Enabler | [V] |
| 0.1 sat/vB relay and incremental fees | Core 29.1 (#33106) | Cheaper replacements and rungs | Neither | [V] |
| Cluster mempool | Core 31.0 (2026-04-19) | Replacements must strictly improve the mempool's "feerate diagram"; clusters of 64 / 101 kvB | Better mining and eviction. BIP 431: cluster mempool "does not help resolve all problems (such as RBF Pinning through absolute fees …)". Cycling: Riard's re-test unpublished | [V] |
| Mining accelerators, direct submission | MARA Slipstream (2024-02-22); mempool.space Accelerator (beta 2024-07, out-of-band fees, launch partners about 40% of hash rate) | Skips relay policy, so pins and relay-level cycling | **Cost only, and trusted:** it works only through the pools that take part. No Lightning implementation integrates one (one open LND PR exposes raw closes "to a tx accelerator") | [V for Slipstream; V2 for mempool.space] |
| Libre Relay | 2024-06 | Replace-by-feerate at 1.25× | Helps pinned transactions on the nodes that run it; "Lightning node operators should consider running" it (Todd) | [V] |
| HTLC endorsement, then accountability | bLIP 4 (2024); LND #10919 replaced endorsement with local reputation (Optech, 2026-10-23) | Against jamming | **Not about theft** | [V2] |

### 2.3 Proposed fixes, policy and consensus

| Proposal | What it would do | Fix or cost? | Available? |
|---|---|---|---|
| A replacement cache: keep replaced transactions and retry them (Core issue #28699, 2023) | Re-mine a cycled honest spend | Would fix cycling at the node level | **Never a PR**; closed 2025-02-19 [V, #333] |
| Presigned fee variants (Todd, 2023-10-20: "pre-signing 10 different replacement transactions covers a fee range of 1024x"; Morehouse proposed applying it to HTLC spends) | No added inputs, so nothing to double-spend away | **A fix for cycling, if the spends are `SIGHASH_ALL`.** Corallo: "only is really viable for pre-anchor channels"; "the fix ultimately needs to lie with Bitcoin Core (or other parts of the mining stack)" | Our ladder is this (#310 5.1), with BIP 68 locks so nobody can skip ahead [V] |
| OP_EXPIRE (Todd, 2023; Delving 1282) | The preimage path stops before the timeout path opens: "the timeout path needs the success path to be impossible" | **A fix, for the forwarder.** It protects the side holding the timeout, which in our factories is the host, not the member | **Soft fork**; nothing merged [V, #333] |
| Transaction sponsors (Rubin, 2020-09-19) | Any transaction may pay for another by naming its txid, "not subject to traditional issues around pinning" | Fixes third-party fee payment without handles: a tower could pay for a member's claim | **Soft fork** (version bits) [V] |
| Feerate-dependent timelocks (Law, 2023-12-15) | "timelocks that automatically extend when blockchain feerates spike" | **The only proposal found that removes our residual:** the host's timeout could not mature during the fee stretch it waits for | **Consensus change**, encoded in nSequence; Optech calls it a soft fork [V; soft-fork wording V2] |
| LN-Symmetry with APO (instagibbs, 2024) | Symmetric state; "Pinning is super hard to avoid"; HTLC-success "need to be pre-signed to be pin-resistant"; longer expiry deltas | Neither, for this race | Soft fork [V] |
| A delay on one side of the HTLC race after the commitment confirms | — | — | **Not found in any BOLT or implementation.** Ours is D (#310 1.4; #333 2.5) |
| The designer's burn of the LSP's stock (1143/13: "The clients can then retaliate by burning the `L` output to miner fees") | Makes a high-fee old-state attack cost the LSP its stock | Cost, for stage 2's timed states | Available; not relevant to the advanceless trees (#333 6.3) [S] |

### 2.4 What the prior art says, in one paragraph

Every system has the race. Lightning moved it onto the forwarder and pays for it with deltas, rebroadcast and budgets. Ark asks for liveness or delegated executors. Mobile wallets trust their LSP's fee rate. **No deployed measure is a fix for cycling or for fee spikes.** Full RBF and TRUC fixed two pinning forms. Presigned `SIGHASH_ALL` variants fix cycling (our ladder). Only a soft fork (feerate-dependent timelocks) would fix "the payment is worth less than its block space for the whole window", and none is scheduled. That last case is a **floor that every layer-2 system has**, not a defect of ours [R].

---

## 3. Our model: is it a trustlessness killer?

### 3.1 What decides exposure

With the host going first, a released payment p can be waited out only if, during the factory's life, the market holds above the claim's top rate for D/2 blocks [#310 1.4, 4.2]. The top rate is:
- **coinless** (today's ladder): (p − 330)/152 sat/vB;
- **backed by X sat** of the member's balance or a coin (D-wayout-1, D-wayout-2): max((p − 330)/152, (p − 330 + X)/210), since the second input adds about 58 vB. The backed rungs are signed beside the coinless ones, so the better of the two counts. Backing helps only once X > 0.38 × (p − 330) [R].

The condition is necessary, not sufficient (it ignores the lower rungs), so every share below is an **upper bound** [#310 3]. Each also assumes a thief that closes at the worst stretch of the life, every member asleep and the towers acting.

### 3.2 Who is exposed

Share of 30-day factory lives (one a day) in which a payment of each size **could** be waited out [M, `wayout.py`; the data run to 2026-12-20, so the 2024–2026 rows differ slightly from #310's 2026-12-17 figures, for example 15.8% instead of 17% for 10,000 sat]:

| Period, D | Backing | 2,000 | 5,000 | 10,000 | 20,000 | 50,000 | 100,000 | 200,000 |
|---|---|---|---|---|---|---|---|---|
| 2024–2026, D = 144 | coinless | 38.7% | 23.9% | 15.8% | 9.8% | 5.6% | 0 | 0 |
| | X = 10,000 | 18.9% | 15.8% | 10.2% | 9.3% | 5.6% | 0 | 0 |
| | **X = 50,000** | **5.9%** | **5.9%** | **5.6%** | **5.6%** | **2.8%** | 0 | 0 |
| | X = p | 26.9% | 21.1% | 10.2% | 6.0% | 2.8% | 0 | 0 |
| 2024–2026, D = 288 | coinless | 25.8% | 17.2% | 8.4% | 3.1% | 0 | 0 | 0 |
| | **X = 50,000** | **0** | **0** | **0** | **0** | **0** | 0 | 0 |
| 2017–2026, D = 144 | coinless | 77.1% | 46.6% | 37.0% | 21.3% | 7.1% | 2.5% | 0 |
| | **X = 50,000** | **8.8%** | **8.7%** | **8.1%** | **7.1%** | **2.6%** | **1.7%** | 0 |
| 2017–2026, D = 288 | coinless | 75.3% | 45.8% | 34.0% | 19.9% | 5.4% | 0.9% | 0 |
| | **X = 50,000** | **7.8%** | **7.7%** | **6.5%** | **5.4%** | **1.8%** | **0.9%** | 0 |

**Today's level** (the last 90 days) [M]: the highest level the block median held for 72 blocks was 4 to 6 sat/vB, depending on the data's resolution (12-, 72- and about 147-block points). So the coinless floor 330 + 152 × L is **938 to 1,242 sat** at D = 144, and 634 to 938 sat at D = 288. The tables are the stressed cases: their exposure comes from the high-fee lives inside each period, and 2017–2026 adds the 2017, 2021 and 2023 fee regimes.

**Reading, by kind of member:**
- **Coinless, no balance yet** (a new member's first payments): the coinless rows. Safe from about 100,000 sat in 2024–2026 (about 200,000 since 2017); small payments trust the market.
- **With a balance in the channel** (most members after their first receipts): the backed rows, once D-wayout-1 is built. With 50,000 sat of balance behind a payment, every size is at or below 5.9% in 2024–2026, and 0 at D = 288.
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

| | Ours (#310, plus D-wayout-1) | Lightning with a coin | Lightning, coinless mobile (Phoenix-style) |
|---|---|---|---|
| Below-floor payments | Trust the market, inside `UNPROTECTED_MAX` | Trimmed HTLCs: trusted up to 50,000 sat per channel by default (Core Lightning, Eclair) | The same, plus the LSP's fee rate |
| Pinning, cycling of the receiver's claim | None possible in D | Receiver: anchors, TRUC; forwarder: rebroadcast, scans, budgets (cost only) | Relies on its peer to publish (1453) |
| Who picks the moment | **The host, up to E** (worse) | The payer's expiry | The LSP, up to the expiry |
| Fee source | The payment; with D-wayout-1, the balance | A reserved coin (10,000 to 25,000 sat per channel by default) | The HTLC, at the LSP's rate |
| Offline receiver | Two towers hold the ladder | Must be online before the expiry | Must be online before the expiry |

**Verdict on question 2.** It is **not a trustlessness killer**. Against theft, the trust left is the trust every layer-2 system leaves: the market, for payments smaller than their block space during the window. Ours is worse than Lightning on one axis (the host picks the moment) and better on three (no pin or cycle on the claim, no coin needed, offline receivers protected). The exposure is **concentrated on small payments to members with little in their channel, in high-fee years**, which is why the reserve question matters [R].

**A consequence to fix: today's floor refuses mid-sized payments.** Under #310 9.1 item 5, a payment below p_min counts toward `UNPROTECTED_MAX`, and the default p_min is max(50,000, twice the 90-day level). L6 refuses what overflows that budget (`channel.md` 7.3) [C], and `UNPROTECTED_MAX` is 1% of the channel, at most 10,000 sat. So once #310 is built, a 20,000-sat payment to a coinless member is refused whenever the budget lacks room. The member never chose that, and it is avoidable for members with a balance (D-wayout-5) [R].

---

## 4. The reserve question, precisely

### 4.1 Why a P2A output cannot be a reserve

P2A (BIP 433) is "keyless": "no signature or witness data at all are required to spend this output type" [V]. Value parked in a P2A output is free to the first spender: any node, any miner, at the next block. P2A is a **hook**: an output through which someone else's coin can pay a fee. The reserve must sit under a key the member (or its delegate) controls. **What the owner wants is a reserve reached through a hook, and that works** (4.2 (e)).

### 4.2 What can hold a reserve

| | (a) A wallet coin (opt-in) | (b) Option F: a member-keyed fee output in the factory | **(b′) The member's balance on the host's commitment (new)** | (c) A tower's coin | (e) A P2A hook on the claim's top rung |
|---|---|---|---|---|---|
| **What it is** | A confirmed coin in the member's wallet, signed into extra claim rungs as a second input (offline), or added live by CPFP on the claim's output (online) | D-clientfees-1 option F: part of the balance moved at creation into an immediately spendable keyed output | `to_remote` on the host's commitment is key-path only with no CSV (`channel.md` 4.3, CN-D4) [C]. Extra rungs spend it beside the payment output | The tower adds fees from its own coin | Each claim's top rung (or two) carries a 240-sat P2A, so anyone with a coin can CPFP it |
| **Protects which payments** | Small ones, especially before the member has a balance | As (b′) | Small ones, once the member has a balance; X > 0.38 (p − 330) needed to help | Any, beyond p | Any, beyond p, when someone with a coin acts |
| **Against which attacks** | Natural stretch, bought spike (raises its price), host's moment. Not the hold (time). Pins and cycles do not exist on the claim | As (b′) | As (a) | As (a) | As (a), when a helper is online |
| **Sats locked** | The coin, while a release is unsettled; **one coin per concurrent release**, across all factories | Value at creation, all life | **None extra**: the balance is in the channel anyway, and is burned only in a host-chosen stretch | The tower's | None; 240 sat from the payment, and only on the top rung, which is reached only when the payment alone is not enough |
| **vbytes** | +58 vB per backed rung; or the CPFP child | A new output on every commitment (≈ 43 vB) | +58 vB per backed rung | A tower-keyed anchor (+43 vB, 330 sat), or a P2A as (e) | +13 vB on the top rung |
| **UX** | Must keep a coin unspent; on-chain setup | Smaller usable balance | Invisible; a setting "back incoming payments with up to X of my balance" | A paid tower service | Invisible |
| **Trust** | None | None | None. A host-run tower can broadcast a matured rung, but only on schedule | Availability only | None: a P2A child cannot take the member's output |
| **Interaction with D and the ladder** | Backed rungs above the coinless top; the lock schedule is tightened so that the top backed rung still matures by D/2 and holds for the second half of D | — | As (a) | — | The top rung's fee is p − 570 instead of p − 330 |
| **Interaction with the floor** | Lowers p_min for this member (D-wayout-5) | — | Lowers p_min for this member | Lowers it if contracted | None by itself |
| **Verdict** | **Opt-in** | **Not needed for the claim**: (b′) is this output, already there. D-clientfees-5's record stays for the member's own commitment | **Default** (D-wayout-1) | **Not now** (D-wayout-4) | **Default** (D-wayout-3) |

**(d) Other sources, and why not:**
- **The host's funds.** The host is the adversary; a host-funded fee on the claim is what the host would stop paying.
- **Sign the rungs `SIGHASH_ALL|ANYONECANPAY`, so a tower can add inputs.** No. Any added input can be double-spent away, and that **reopens replacement cycling**: exactly the anchors-era handle Lightning could not remove (#333 2.1).
- **An accelerator paid out of band.** Works for a claim already in the accelerator's mempool, with no hook at all, but it trusts the participating pools [V2]. It is useful as the member's manual "speed up" button (D-wayout-8).

### 4.3 Why backing with the balance is rational, and what it can cost

- **Against a thief.** Say the stretch is at level L, between the coinless top and the backed top. The thief must confirm its commitment at about 380 × L, and the member's backed rung then confirms anyway. The thief gains nothing and pays more than the member burns. A rational thief does not try, so **the expected burn is zero** [R].
- **Against a griefer** (a host that pays to hurt), the member burns at most min(X, about 1.5 × 210 × L), and the griefer pays about 380 × L plus its path.
- **A pre-signed commitment.** A member that would not, in the moment, spend more than p to keep p could not deter anyone. Pre-signing the backed rungs, held by towers, makes the threat credible. The member decides X in advance, as a setting.

**Edge cases** [R]:
- **One payment at a time.** The balance backs one released payment per channel (C2 already allows only one). A wallet coin backs one release across all channels at a time.
- **Rungs still valid against a revoked commitment.** If the host later publishes commitment n as a **revoked** state, both the penalty and the backed rungs are valid. A backed rung would then spend the member's own `to_remote` on n, which is the member's money anyway; the burn is at most X. Mitigation: after settlement, replace the claim blob with the penalty blob (#310 6.1 step 7). For a wallet coin this matters more, since a coin-backed rung burns a coin outside the channel; so the coin rungs are released only on towers that support blob replacement, or the coin is moved once the payment settles.
- **The signer** must allow rungs with a second input (the member's own `to_remote` on n, or a named coin), each fee at most p − 330 + X, outputs only to the member's key (and the top rung's P2A). That is SG-2 extended.

### 4.4 Recommendation

- **Default:** the balance-backed rungs with X = min(balance on n, 50,000 sat) (D-wayout-1), and the P2A hook on the top rung (D-wayout-3).
- **Opt-in:** a wallet coin (D-wayout-2); a larger X.
- **Not now:** a tower's coin (D-wayout-4), and option F for the claim.

---

## 5. Ways out

| Way out | Removes the race, or raises its cost? | Cost | Without a soft fork? |
|---|---|---|---|
| **D itself** (#310) | **Removes pinning and cycling** from the member's claim; leaves the market | Payers' lock about +144 blocks (#310 9.6) | Yes, built on BIP 68 |
| **D = 288** (#333 D-cycle-9; D-wayout-6) | Halves the market exposure of small payments (10,000 sat: 15.8% → 8.4%; 50,000: 5.6% → 0, in 2024–2026) | About a day more of lock: 538 blocks on the last two hops under (b′) instead of 394. An LDK payer (cap 1,008) keeps 470: about 3 hops at Eclair's 144, 5 at LND's 80 [R from #310 9.6] | Yes |
| **Balance-backed rungs** (D-wayout-1) | Raises the cost: lowers the floor per member | +58 vB per backed rung; tower storage | Yes |
| **Take the moment back:** the host's direct timeout on the member's own commitment gets `<D> CSV` (#333 D-cycle-1; D-wayout-7) | **Removes the host's choice of moment** for members who publish at a calm time; their HTLC-success has D blocks after their commitment confirms, not h | A script departure, new vectors; the coinless HTLC-success has one fixed rate (R, host-funded, D-claimsafe-3), so it needs D blocks with one clearing at R. One spike against many members who all publish when fees fall, priced per host (#310 1.3 item 6) | Yes |
| **Settle released payments faster** | Already as fast as it can be: the fulfil before any `commitment_signed`, quiet channel, revocation on reestablish first (#310 6.7, CE-2). The race exists only when the host deliberately withholds | — | Yes |
| **Refuse what cannot be protected** (p_min, `UNPROTECTED_MAX`) | Turns a loss into a refusal | Mid-sized payments refused (3.3); per-member p_min (D-wayout-5) narrows it; a strict mode that refuses everything below the floor is the member's opt-in (D-wayout-9) | Yes |
| **Split large payments** | Harmful: smaller parts sit nearer the floor. The opposite (one release per channel, MPP counted by hash) is kept | — | — |
| **PTLCs** | Neither: the race is the same with an adaptor signature. They end preimage scanning (a host-side concern) and add privacy. Claim size unchanged to first order [R, U] | A protocol upgrade | Yes |
| **Reputation, endorsement** | Neither. A withheld revocation is certain to the member but **not provable** to others (no signed receipt of the fulfil); the host's close and HTLC-timeout on chain are public, but look like a failed payment | Local host score and alerts (D-wayout-10) | Yes |
| **The host's collateral, or a burn** (the designer's 1143/13 idea) | A bond paid to the member "if the host times out a released payment" cannot be written without introspection: released means the secret was given off chain | — | Not without covenants |
| **A preimage leaf on the host's HTLC-timeout output** (the member could still claim during its delay W) | Equivalent to a longer D: the host's upstream delta must grow by W, and a final recipient always knows the secret, so the host needs that time anyway | As D + W | Yes, but no better than a larger D |
| **Shorter factory lives** | Shortens the host's choice of moment and the hold | More rounds | Yes |
| **Covenant-ready interfaces** | Keep the claim's fee source pluggable (payment, balance, coin, hook, later a sponsor) so that sponsors or feerate-dependent timelocks slot in (D-wayout-11) | None now | Only the future fixes need a fork |
| **Feerate-dependent timelocks** (Law) | **Removes the residual**: the host's timeout would not mature while fees exceed what the claim can pay | Consensus change | **No** |
| **Transaction sponsors** (Rubin) | Lets a tower pay for a claim with no handle | Consensus change | **No** |
| **OP_EXPIRE** | Protects the host as forwarder, not the member | Consensus change | **No** |

**What removes the race without a soft fork: nothing.** D removes the attacks; the market's floor stays. D-cycle-1 removes the host's choice of moment, but only for members that publish themselves. Everything else raises the cost or lowers the floor [R].

---

## 6. Detection and alerting

The owner decided: every known attack is always detected, logged and alerted. The rules below carry #333 4.3's principle and extend it to every signal:
- **Act on one source.** Broadcasting a rung, pushing a fresh transaction or settling with a secret is free or bounded.
- **Log every signal, always.** The log is journaled with its evidence: txids, heights, servers, times.
- **Alert the person** on a chain fact, or on two servers outside the host's operator agreeing on the same txid, or on the member's own node. Never on one server's word.

### 6.1 Every signal, what it means, who sees it

| # | Signal | Attack it reveals | Observed by | Certainty | Log | Person-facing alert |
|---|---|---|---|---|---|---|
| S1 | No `revoke_and_ack` within 30 s of the fulfil while connected | Withheld revocation | Wallet | Certain (that it is missing) | Always | After the grace: `payment_unsettled` (#310 1.6) |
| S2 | The host goes silent or disconnects after a fulfil; reestablish fails (two counted attempts) | Withholding, or a host outage | Wallet | Certain that it is missing; the cause is uncertain | Always, each attempt | With S1: "<host> has not settled a payment you received; it stays claimable" |
| S3 | The host's commitment n confirms with a released payment on it | The host closing to race | Wallet, towers, watcher (chain) | Certain | Always | A1 (#333 4.3) |
| S4 | A revoked host commitment confirms | Theft attempt | Wallet, towers (chain) | Certain | Always | A6; the penalty runs |
| S5 | The claim is unconfirmed while blocks clear above its current rung | Market stretch, or a bought spike (cannot be told apart) | Wallet, towers (chain) | Certain that it is delayed | Always, with the stretch's rates | A2 at D/2; coin-holders get the offer to add fees; it names the backing used |
| S6 | k = 3 blocks clear at or below the highest matured rung (by package rate) and the claim is not in them | Censorship, a dead or host-run tower, an eclipse | Wallet, towers (chain) | Certain that it was left out | Always, per tower | A2b; the wallet broadcasts itself; out-of-band submission (D-wayout-8) |
| S7 | The host's HTLC-timeout confirms (after D) | Loss | Chain | Certain | Always | A3a: a loss, with the blocks, never "a bug" |
| S8 | Any other spend of the payment output, confirmed or in two independent mempools | Not valid as specified: a leaked key or a bug | Wallet, towers | Certain if confirmed | Always | A3b |
| S9 | The claim vanishes from at least two independent mempools without a confirmed conflict, while its rate is above their minimum | Eviction or relay games (cycling cannot apply in D) | Towers | Two sources | Always, with fresh push | After 3 repeats in a claim's life, with S6 |
| S10 | The wallet's servers disagree on the tip by more than 2 blocks, or the host-supplied server lags the others | Eclipse, stale view | Wallet | Two sources | Always | "Your chain view is behind" with which servers |
| S11 | Fee estimates of the counted servers differ by more than 2× | Estimate manipulation (it can mis-set p_min and the start rung) | Wallet | Two sources | Always | No alert; the maximum is used, as #310 9.1 item 6 |
| S12 | Fewer than two tower acknowledgements of the sealed blob, or of the seal | Tower down or refusing | Wallet | Certain | Always | Tower status; the release counts in `UNPROTECTED_MAX` (#310 6.1) |
| S13 | A host commitment in the mempool carrying a released payment, not yet confirmed | Early warning of S3 | Towers, wallet | One source | Always | None until S3 |
| S14 | The secret appears in a mempool spend of a payment output the host offered upstream | Cycling against the host as forwarder | Host | One source suffices to act (checked by hash) | Always | Operator: settle upstream at once |
| S15 | A conflict on the host's HTLC-timeout input, or on its anchor child, that later vanishes, seen on two servers | Replacement cycling against the host | Host | Two sources | Always | Operator metric "cycling suspected" (#333 4.3) |
| S16 | The host's commitment or tree-step anchor child evicted by a foreign child | Pinning against the host's exit | Host | Two sources | Always | Operator log; fresh push |
| S17 | Fulfil-to-revocation latency per host above its own history (p99) | A slow or flaky host, a grace about to be needed | Wallet | Local | Always | Shown in the host's detail, not as an alarm |

**What cannot be detected, stated plainly.** Whether a fee stretch is natural or bought (S5 reports the stretch, not its cause). Whether a tower is secretly the host's (S6 catches only its effect). A host's HTLC-timeout broadcast before it is final (nodes reject and do not relay non-final transactions, so nobody sees it). A spend sent privately to miners before it confirms.

### 6.2 False-alarm control

- **Known txids never count.** The member's own rungs replacing each other, and the penalty ladder, are known.
- **Reorgs.** Chain-fact alerts wait one confirmation and are re-checked after a reorg.
- **Package rates.** S6 compares the rung with the lowest included **package** rate, so a cheap parent mined with its child is no false trigger (#333 4.3).
- **Two independent servers** for every mempool-based alert, never run by the host's operator (`watchtower.md` 7.2, `exit.md` 4.6).
- **Hysteresis.** S6 needs 3 blocks, S9 three repeats, S17 the host's own history. One alert per event, raised again only when its state changes.
- **Words.** Only certain facts accuse ("has not settled", "closed your channel while"). Uncertain ones describe ("network fees are above what your claim pays"). Nothing asks a coinless member to pay.
- **Rates to measure on signet:** S1 and S2 against honest hosts (expected near #310 1.5's 1 in 60,000 to 1,300,000 payments for a drop), and S6 against normal mining variance (a block may omit a matured rung by chance: the 3-block rule).

---

## 7. The recommended package

**Default** (for the owner):
1. **Build #310's pieces as designed**: D, the ladder, the hold, the seal, two towers and the drop. This removes pinning and cycling from members' claims. Until it is built, `UNPROTECTED_MAX` governs.
2. **The balance-backed rungs** (D-wayout-1), X = min(balance on n, 50,000 sat), as a setting.
3. **The top-rung P2A hook** (D-wayout-3).
4. **Per-member p_min** from what the member can back (D-wayout-5).
5. **D = 288** if piece I-1's routing check passes for LDK payers through at least 3 hops; otherwise 144 (D-wayout-6).
6. **The detection package** S1 to S17 with the rules of 6.2 (D-wayout-10); the out-of-band "speed up" button and S6's automatic submission as an opt-in, for privacy (D-wayout-8).
7. **Towers re-push the highest matured rung every block** to at least two servers outside the host's operator (#333 7.1 item 2).

**Opt-in:** a wallet coin reserve (D-wayout-2); a larger X; strict mode (D-wayout-9).

**Later, without a soft fork:** take the moment back (D-cycle-1, D-wayout-7); PTLCs for privacy.

**Watch, needs a soft fork:** feerate-dependent timelocks and sponsors; keep the fee source pluggable (D-wayout-11).

**What remains after the package**, for whom:
- **Small payments to a member with neither balance nor coin:** the coinless rows of 3.2, inside `UNPROTECTED_MAX`.
- **A member whose two towers both fail while it stays offline for D blocks after the host's close:** the tower trust.
- **Time:** a withholding host holds the payment and the channel until it closes, at the latest E.
- **The burn** a griefing host can force: at most p − 330 + X, while the host pays more itself.
- **p_min looks backward:** it misses the life's floor in about 2–3% of lives (#310 4.6); backing narrows that for members with a balance.

---

## 8. What changes where (by later PRs; nothing changes here)

| Where | Change |
|---|---|
| `CLAIM-SAFETY.md` 5.1, 6.6, 9.7 (CE-4, SG-2, T-1) | Backed rungs (a second input: `to_remote` on n, or a named coin), their schedule above the coinless top, the top rung's P2A |
| `spec/channel.md` 7.3 (L6, L12) | p_min per member (D-wayout-5) |
| `spec/watchtower.md` | Backed rungs in the claim blob; blob replacement after settlement; re-push every block |
| `spec/local-api.md` | The backing setting; S1 to S17's attention codes and texts; the speed-up button |
| `spec/terms.md` | `claim_delay` D = 288 (if chosen) |
| `docs/THREAT-MODEL.md` 2.9 | The prior-art tables of section 2 |
| The decision register | D-wayout-1 to D-wayout-12 (the coordinator adds rows) |

No first-milestone marker is added: nothing in `spec/` changes here. The spec pass that adopts these proposals adds one with an MT number where a proposal holds only for the advanceless trees (as #310 D-claimsafe-15 did).

---

## 9. Decisions

- **D-wayout-1** `[OPTIONS] Back each released payment with the member's balance on the host's commitment — position: to_remote on the host's commitment is key-path only with no CSV (channel.md 4.3, CN-D4), so extra pre-signed rungs can spend it with the payment output; the owner rejected climbing budgets on member money (2026-12-15), but this one is fixed in advance, burns only in a host-chosen stretch, and deters a rational thief entirely — options: (a) off; (b) X = min(balance, 50,000); (c) X = min(balance, p); (d) the whole balance — choice: (b) by default, a member setting; (c) helps small payments less than (b) (section 3.2). Measured: 10,000 sat from 15.8% to 5.6% of lives at D = 144 in 2024–2026, and to 0 at D = 288 — revisit with the owner's answer on the rejection's scope, and after a regtest of a backed rung confirming beside the penalty on a revoked n.`
- **D-wayout-2** `[OPTIONS] A wallet coin reserve for members with no balance — options: none; pre-signed coin rungs (offline-capable; one coin per concurrent release; a coin rung remains valid against a later revoked n, so it needs blob replacement or the coin moved after settlement); live CPFP only (online) — choice: opt-in, pre-signed coin rungs only on towers that support blob replacement, live CPFP always — revisit when the tower's blob replacement is built.`
- **D-wayout-3** `[OPTIONS] A 240-sat P2A on the claim's top rung — position: the owner's "P2A reserve" in the place it works: a hook through which anyone's coin can pay, not a store — options: none; P2A on every rung (240 sat from every claim, +13 vB); P2A on the top rung (or two) only; a tower-keyed anchor (+43 vB, 330 sat) — choice: top rung only. It is reached only when the payment alone cannot pay, costs 240 sat of a payment then being burned anyway, and a P2A child cannot take the member's output; an occupant child costs a helper at most its fee plus the incremental fee to evict (TRUC, 1,000 vB) — revisit if signet shows occupants on claims.`
- **D-wayout-4** `[OPTIONS] A tower's own coin — options: rungs signed SIGHASH_ALL|ANYONECANPAY (rejected: an added input can be double-spent away, reopening cycling); a tower-keyed anchor; via the top-rung P2A (D-wayout-3) — choice: not now; when a paid tower service exists, it uses the top-rung P2A — revisit with a tower service design.`
- **D-wayout-5** `[OPTIONS] p_min per member — position: under #310 a payment below p_min counts toward UNPROTECTED_MAX (at most 10,000 sat), and L6 refuses what overflows it, so with p_min at 50,000 or more, mid-sized payments are refused — options: keep #310's p_min; p_min(X) = max(htlc_min, min(#310's p_min, 330 + 420L − X)), with X the backing available at commit — choice: the latter, with L as #310 9.1 item 5 — revisit with signet data on refusals.`
- **D-wayout-6** `[OPTIONS] D for real factories (restates D-cycle-9 with refreshed figures) — options: 144; 288 — choice: 288 if piece I-1's routing check reaches an LDK payer through at least 3 hops at 144-block deltas (470 blocks left under (b′)); otherwise 144. At 288 the coinless 10,000-sat exposure in 2024–2026 falls from 15.8% to 8.4% and 50,000 from 5.6% to 0; with D-wayout-1 every size is 0 — revisit with the routing check.`
- **D-wayout-7** `[OPTIONS] Take the moment back (#333 D-cycle-1) — options: defer (#333's choice); schedule it after the first milestone — choice: schedule it after the first milestone, as the only soft-fork-free change found that removes the host's choice of moment; it needs the received-payment leaf on the member's commitment to carry <D> CSV and new vectors — revisit when the hold has run on signet.`
- **D-wayout-8** `[OPTIONS] Out-of-band submission — options: none; a manual "speed up" through a public accelerator; automatic submission of the highest matured rung to pools' public endpoints on S6 — choice: both, as opt-ins: they reveal the claim to a third party and trust the pools that take part, but they bypass relay-level suppression — revisit if an endpoint proves unreliable.`
- **D-wayout-9** `[OPTIONS] Strict mode — options: none; a member setting that refuses every payment below its p_min instead of counting it — choice: an opt-in, default off — revisit with signet refusal rates.`
- **D-wayout-10** `[OPTIONS] The detection package — position: the owner's rule that every known attack is always detected, logged and alerted — options: #333 4.3's A1 to A6 only; S1 to S17 with "log always, act on one source, alert on a chain fact or two independent servers" — choice: S1 to S17; section 6.1 states what cannot be detected (a natural against a bought stretch, a hidden host-run tower, non-final or private spends) — revisit with signet false-alarm counts.`
- **D-wayout-11** `[OPTIONS] Covenant-ready claim interface — options: none; a fee-source abstraction in the claim builder (payment, balance, coin, hook; later a sponsor) — choice: the abstraction when CE-4 is built, no other work — revisit if a soft fork with sponsors or feerate-dependent timelocks is scheduled.`
- **D-wayout-12** `[UNCLEAR] "No soft-fork-free change removes the race" — position: searched (section 2.3); D removes the attacks, the market's floor stays, and only feerate-dependent timelocks would remove it — options: accept the floor (counted, refused or backed); wait for a fork — choice: accept, with D-wayout-1 to -6 narrowing it — revisit if a proposal is found or a fork is scheduled.`

---

## 10. Sources (read 2026-12-21 unless marked)

**The designer [S].** Delving topic 1143, posts 13 (2024-09-26), 16 (2024-10-02), 26 (2024-10-09) and 27 (2024-10-09); topic 1242, post 1 (2024-11-04). `https://delvingbitcoin.org/raw/1143/<n>`, `https://delvingbitcoin.org/raw/1242/1`.

**Mailing lists [V].**
- Corallo, "RBF Pinning with Counterparties and Competing Interest", 2020-04-21: https://mirror.b10c.me/lists/bitcoindev/a09f5291-e7c0-0aca-6971-03ace0c38dff@mattcorallo.com/
- Riard's disclosure (2023-10-16), the CVEs and the 2023 thread: as `REPLACEMENT-CYCLING.md` 2.1 and 2.2 (msg13005, 13007, 13008, 13028, 13048 on mail-archive.com).
- Todd, presigned variants, 2023-10-20: https://www.mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13044.html
- Corallo's reply, 2023-10-20: https://mirror.b10c.me/lists/bitcoindev/1a84a36c-ec23-43b5-9a61-1aafdc188892@mattcorallo.com/raw
- Rubin, fee sponsoring, 2020-09-19: https://mirror.b10c.me/lists/bitcoindev/20200919133716.d5ofags2tprlvpqm@ganymede/T/
- Law, feerate-dependent timelocks, 2023-12-15: https://mail-archive.com/bitcoin-dev@lists.linuxfoundation.org/msg13193.html
- Todd, Libre Relay, 2024-06-20: https://mirror.b10c.me/lists/bitcoindev/ZnRZ6zhON4oT5Sg9@petertodd.org/

**BIPs [V].** BIP 125, 331, 431 and 433, at `https://github.com/bitcoin/bips/blob/master/bip-0XXX.mediawiki`.

**Bitcoin Core [V].**
- Release notes 0.19.0.1, 28.0, 29.0, 29.1, 30.0 and 31.0: `https://github.com/bitcoin/bitcoin/blob/master/doc/release-notes/release-notes-<v>.md`.
- PRs #15681 and #29306; issue #28699.

**BOLTs [V].** BOLT 2 (deadlines, `cltv_expiry_delta` selection, trimmed HTLCs) and BOLT 3: https://github.com/lightning/bolts

**Implementations [V].**
- LND: `lnwallet/wallet.go` (`AnchorChanReservedValue`), `htlcswitch/switch.go` (`DefaultMaxFeeExposure`), `chainreg/chainregistry.go` (80), the sweeping docs, the watchtower docs.
- Core Lightning: `doc/lightningd-config.5.md`, `lightningd/options.c`, `lightningd/onchain_control.c`.
- Eclair: `eclair-core/src/main/resources/reference.conf`.
- LDK: `lightning/src/util/config.rs`, `BumpTransactionEvent`; ldk-node `src/config.rs`.
- LND PR #8751 (open).

**Other systems [V].**
- Phoenix FAQ: https://phoenix.acinq.co/content/faq.md
- Delving 1453: https://delvingbitcoin.org/raw/1453/1
- Arkade: https://docs.arkadeos.com/learn/security/unilateral-exit, https://docs.arkadeos.com/learn/core-concepts/vtxo-lifecycle-and-liveness.md, https://docs.arkadeos.com/contracts/v0.3/lightning-swaps
- Second's bark: https://second.tech/docs/learn/payments-lightning.md, https://second.tech/docs/learn/exit
- LN-Symmetry recap: https://delvingbitcoin.org/t/ln-symmetry-project-recap/359
- Optech topics: timeout trees (newsletter 270), HTLC endorsement.
- MARA Slipstream: https://ir.mara.com/news-events/press-releases/detail/1343/marathon-digital-holdings-launches-slipstream

**Secondary [V2].**
- The mempool.space Accelerator's launch: The Block, 2024-07-29.
- Optech calling feerate-dependent timelocks a soft fork.
- LND #10919 (via Optech).

## 11. What this study did not check, and reproducing

**Not checked:**
- A regtest run of a backed rung, of the top-rung P2A or of S6.
- The exact size of a backed rung (58 vB is the BIP 341 key-path input).
- Phoenix's current channel type.
- The Breez, Muun, Green, Zeus and Electrum docs.
- ViaBTC and F2Pool accelerators.
- Whether any pool's public submission endpoint accepts a TRUC transaction.
- Block data at full resolution: #310 3's limits apply, with 72-block points (2024–2026) and about 147-block points (since 2017).

**Reproducing.**
- Fetch mempool.space's `/api/v1/mining/blocks/fee-rates/{3m,3y,all}` as `fr3m.json`, `fr3y.json` and `frall.json`.
- Run `python3 -I tools/claimsafe/wayout.py fr3y.json 1704067200 2024-2026`, the same with `frall.json 1483228800 2017-2026`, and with `fr3m.json -` for the last 90 days.
- The script reuses `round1.py`'s loader unchanged.
