# Get unstuck: a member with no on-chain coin, waiting on fees

Design note, draft 1, 2026-12-17. **Design and docs only: no code, no new fee rule, budget or amount.** Every choice that would set one is a question for the owner (section 9). The user guide is `docs/guides/get-unstuck.md` (DRAFT: not available in the program yet).

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Changes, review A (rev290a, 2026-12-17).** M1: the guide no longer promises that money is never lost; it names the three cases where it can be (a dated payment, nothing watching within the watch interval, the late-host penalty) and retitles "If you do nothing" to "If you can only wait". M2: MT-74 now holds a shared transaction as **published** for good, not only checked at the moment of sharing; 5.7 lists what must be decided before sales or replaceable leaves; the guide's promise is marked MT-75. L1: the guide's coin figures are ranges, per step, "at least", and the sender is told to pay a current fee. L2: concrete scam cases. L3: co-members' amounts and addresses are named on the confirmation page. L4: the designer's dated context and D-get-unstuck-9 [DEVIATION]; outgoing payments added as row 5b. L5: the helper's note names Core 29.2 and the wallet's anchor-only child. L6: the guide explains its terms. L7: the 1 sat/vB own-output figure is 0, as `local-api.md` 14.1.

Owner idea, 2026-12-17: "do we need a destitute client's guide or something as well?". Marks as in `docs/design-2026-12/README.md`: [S] source read first-hand, [R] reasoning or arithmetic done here, [P] proposed.

## Contents

1. In brief
2. What the designer says
3. Every stage where a coinless member can wait on fees
4. A small on-chain coin: how much, and why it must confirm first
5. A helper: what it needs, what it learns, why sharing cannot lose money
6. The "Get unstuck" screen (mock text)
7. The API it needs (proposed)
8. Decisions, tagged
9. Questions for the owner (money-rule hold)
10. Tests

## 1. In brief

- Under design 2 a coinless member's **balance is never lost to fees**. A stall is a **delay**, with three exceptions: an incoming payment whose claim has a date (counted inside `UNPROTECTED_MAX` already, `spec/exit.md` 5.1 item 3); the late-host penalty at E, where the member may get its balance instead of its capacity (B-28, `spec/exit.md` 4.4 "Whom the end date deters"); and the watch interval, which is not about fees at all (O-1).

  > **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. `UNPROTECTED_MAX` is then not a budget for incoming payments below their protection level: a released one is counted in E_rel and bounded by C2 alone, and it can exceed 10,000 (`NO-REFUSALS.md` 2.4, 2.5). Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14). "Counted inside `UNPROTECTED_MAX`" here and in row 5 of the table below describes the merged rules; it is kept as written.

- Four kinds of help exist: **wait**; **the host returns** (it pays every fee before E, H6); **a small confirmed coin** in the member's wallet; **a helper** who receives one fully signed transaction and pays its fee through its keyless P2A anchor.
- The helper path is the designer's "destitute client" remedy, a competitor LSP that is given the tree signatures (1143/27 [S]). It is **not trustless for timing**: the helper may simply not do it, and paying a helper in advance cannot be made safe (Optech podcast, 2024-10-31 [S]). It is **trustless for money**: the shared bytes pay the member whatever the helper does.
- What a member may share is **only** a transaction that can never become old: the tree transactions of its own path and the payouts of its payout path (the bundle's kinds 1 to 5). **Never** a commitment, an HTLC transaction, a penalty or a sweep. In 1.0.0 nothing in kinds 1 to 5 is ever superseded, so sending "an old one" is impossible by construction; the screen's allow-list and txid check make it impossible to pick anything else (a first-milestone measure, MT-74 in 5.3: sales and timed leaves change this).
- A new screen, **Get unstuck**, says in plain words what is stuck, whether it is late or at risk, the amounts, any date, and offers the two actions: show an address for a small coin, or share this one transaction.

## 2. What the designer says

- **The destitute client** (1143/27 [S]): "the client ***might*** still have onchain funds to pay for exogenous fees, and the nodes have P2A outputs that the client can use (a truly destitute client might go to a competitor LSP, give them the signatures of the tree nodes, and let the competitor LSP punish the misbehaving LSP)." And: "The LSP can only lose a customer if it misbehaves this way." The post does not say how the competitor is paid or how that could be made trustless.
- **Not trustless** (Bitcoin Optech podcast, 2024-10-31 [S]): "The problem here is that you can't really trustlessly ask someone else to pay for the unilateral exit", and "this client can't really pay anybody else for the unilateral exit precisely because the LSP is refusing all service." He calls it "one of the drawbacks of this inversion of timeout default".
- **The client bumps its own end-date transaction** (1143/26 [S]): "As the clients have unilateral control of the outputs, they can trivially fee-bump this alternate timeout transaction to any level." That is `spec/exit.md` 5.3's own-output bump.
- **The host pays before the end date** (1143/26 [S]): "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes".
- **The owner** (`docs/handoff/2026-11-12-tree-fees.md`): "if any person who is receiving sats has economic incentive to unstuck the closing tx, then they will do so, if not, they won't."

**Reading** [R]. In 1143/27 the competitor-LSP remedy answers one dated case: the LSP keeps forwarding after the client's offered HTLC has timed out, and the client needs its exit confirmed. Gazpacho uses the same idea more widely, as a fallback for any coinless member the host has abandoned, mostly for **undated** steps, since a helper is too slow to rely on before a date (row 5): D-get-unstuck-9 [DEVIATION]. He also says himself that it rests on trust. Gazpacho can make the **money** part of it safe (section 5); it cannot make the **timing** part trustless, and the screen says so.

## 3. Every stage where a coinless member can wait on fees

Shapes and sizes from `spec/exit.md` 3.1, 4.2 and 5.9 (T1, one member per leaf, R = 0.1 sat/vB, 240-sat P2A on every tree transaction and payout). "Anchor-only" is `spec/exit.md` 5.2's keyless 65-byte child (240 sat, no key, no coin), which reaches a package rate of about 0.84 to 1.34 sat/vB (section 4). "Coin" is a wallet child spending the anchor and one coin of the member (5.3). "Helper" is section 5. "Own output" is the payout bump from the member's own output (5.3), which needs the unlocked wallet and no coin.

| # | Stage | What is stuck | Money | Deadline | Wait | Host returns | Coin | Helper |
|---|---|---|---|---|---|---|---|---|
| 1 | Before E, host present | Nothing: the host moves, closes or forces the member out and pays (H6, H7) | — | — | — | — | — | — |
| 2 | Before E, the member leaves alone (host silent), **each tree level**: fixed kickoffs (167 vB, root 253 vB), the leaf kickoff (124 vB) | The next level of its path: TRUC lets each level take one child, so each must confirm before the next is sent (4.2) | **Delayed only.** If it stays stuck, the payouts pay the member from E | None for the balance | Yes: anchor-only confirms when blocks clear to its rate; or stop and wait for E | Yes: the host's forced exit pays every step | Yes, confirmed first (4) | **Yes**: P2A |
| 3 | Before E, **the leaf transaction** (167 vB) | Same | Delayed only. From E the kickoff payout (K = 1) pays the member without the leaf transaction (`KICKOFF-PAYOUT.md`) | None | Yes | Yes | Yes | **Yes**: P2A |
| 4 | Before E, **the member's own commitment** (after it left alone) | The commitment: one pre-signed rate (`commit_feerate`), a **member-keyed** 330-sat anchor with a pre-signed anchor-only child (CH-2) | Delayed only, unless a payment is in flight (row 5) | None for the balance | Yes | The host can publish **its own** commitment, which pays the member its balance (H19) | Yes: a keyed child on its anchor and the coin | **No**: the anchor is keyed; no stranger can attach a child (that is the point of CH-2). Not shareable: it is revocable (5.3) |
| 5 | Before E, **claims of payments in flight**: the member's HTLC-success, after its tree steps and commitment | The claim path | **At risk**: the payment returns to the payer if not claimed by `go_on_chain_by(h)` (4.4). Counted inside `UNPROTECTED_MAX` for a coinless or locked member (5.1, 5.4) | `go_on_chain_by(h)` | No: the date passes | Only if the host settles off chain | Yes, and only an unlocked wallet can use it (5.4 rule 6: a coin reserved for the path) | **Partly**: the tree steps above (rows 2 and 3); never the commitment or the HTLC transaction (keyed anchors, CH-25). Too slow to rely on before a date |
| 5b | Before E, **outgoing payments in flight** (the member paid someone; the HTLC is on the member's commitment) | The amount stays locked until the payment's expiry; then the member's HTLC-timeout (keyed anchor, CH-25) returns it, unless the payee's secret settles it first | **Delayed only** [R]: either the payment completes (the member got what it paid for) or the amount returns. The host taking it with the secret is the payment succeeding, not a loss | The expiry is the host's date, not the member's | Yes | Yes | Yes, for the HTLC-timeout's keyed child | **Partly**: the tree steps above only (keyed anchors below) |
| 6 | Before E, **the host forces the member out** (H6) | Nothing of the member's: the host pays. Its commitment pays the member its balance on a key-path output to the member's receive script (CN-D4) | — | — | — | — | — | — |
| 7 | From E, **the payouts**: the distribution transaction (81 + 43·m vB), the payouts on the path, the kickoff payout and the channel payout (124 vB), the spare payout | Whichever payout is next on the member's payout path | **Delayed only** for the balance; the **late-host penalty** (capacity less balance, and the spare) is at risk if the host's commitment wins the race (B-28) | None for the balance | Yes: the locked watcher rebroadcasts with the anchor-only child every block | Yes: the host's commitment pays the balance | Not needed when unlocked: the own-output bump pays from the payout itself (2,337 sat at 10 sat/vB for a one-member payout) | **Yes**: P2A. Useful while the member is locked or away, or for the 16-member distribution transaction, whose anchor-only rate is only 0.38 sat/vB |
| 8 | From E, **the leaf transaction** if the member's path was left there | Nothing needs it under K = 1: the kickoff payout replaces it (`KICKOFF-PAYOUT.md`) | — | — | — | — | — | — |
| 9 | **Penalty** against a revoked host commitment (O-1) | Fee from the swept value, a pre-signed ladder of locked rungs (CH-17) | At risk only if nothing runs within the watch interval | `c + W − B − A − M` | No | — | No: no anchor | **No**: no anchor, by design (P2). The tower holds it already |
| 10 | **Sweeps** of the member's own outputs (its `to_local` after the delay, a payout output) | Fee from the swept value | — | None | Yes | — | — | No: needs the key |
| 11 | **The funding**, unconfirmed | The host's (H16); the member never bumps it | — | — | — | — | — | — |
| 12 | INTERIM factories | Hold no balance (zero-balance gate) | — | — | — | — | — | — |

**What this shows** [R]. Rows 2, 3 and 7 are where both kinds of help work, and where nothing but time is lost. Row 5 is the only row where fees decide whether a member loses money it was owed, and there only the member's own unlocked wallet and a coin help; the guide says so. Rows 4, 9 and 10 need the member's key; a helper cannot touch them.

## 4. A small on-chain coin: how much, and why it must confirm first

**It must be confirmed first** [S: BIP 431; R]. Every tree transaction and payout is version 3 (TRUC). A TRUC transaction may have at most one unconfirmed ancestor, and its unconfirmed ancestors must themselves be version 3. A child that spends an unconfirmed tree step's anchor already uses that one ancestor, so the coin it also spends must be confirmed; and a coin sent by an ordinary version-2 transaction could not be spent unconfirmed by a TRUC child anyway. So the member's coin (and a helper's) needs **one confirmation** before it can pay. The wallet already counts only confirmed coins (`local-api.md` 18) and gives each concurrent child its own coin (`exit.md` 5.1 item 2).

**How much** [R]. A child spending the anchor (240 sat, which also goes to the fee) and one P2TR coin, with P2TR change, is 153 vB (`exit.md` 5.3, X7). Its fee must lift the package to the rate r: `F = ⌈r × (V_p + 153)⌉ − f_p`. The coin must cover F − 240, and in practice at least 330 sat, since nobody can send a smaller P2TR output. The figures below use `exit.md` 5.4's incremental relay of 1 sat/vB for the worst pin (EXIT-FEES 1.2's bound: a pinner's child of up to 1,000 vB paying just under r). They are **display arithmetic from existing formulas, not a new rule**: which figure the screen asks for is question Q1.

| Stuck transaction (pre-signed fee) | Anchor-only reaches | 1 sat/vB: child fee / coin | 10 sat/vB | 50 sat/vB | 200 sat/vB | Coin at 10 / 50 / 200 under the worst pin |
|---|---|---|---|---|---|---|
| Leaf kickoff, or a one-member payout, 124 vB (13 sat) | 1.34 sat/vB | none needed | 2,757 / 2,517 | 13,837 / 13,597 | 55,387 / 55,147 | 11,140 / 56,100 / 224,700 |
| Two-output kickoff or leaf transaction, 167 vB (17 sat) | 1.11 sat/vB | none needed | 3,183 / 2,943 | 15,983 / 15,743 | 63,983 / 63,743 | 11,566 / 58,246 / 233,296 |
| Four-output root kickoff, 253 vB (26 sat) | 0.84 sat/vB | 380 / 330 | 4,034 / 3,794 | 20,274 / 20,034 | 81,174 / 80,934 | 12,417 / 62,537 / 250,487 |
| 16-member distribution transaction, 769 vB (77 sat) | 0.38 sat/vB | 845 / 605 | 9,143 / 8,903 | 46,023 / 45,783 | 184,323 / 184,083 | 17,526 / 88,286 / 353,636 |

All amounts in sat. A coin covers **one step**. A whole path is the sum over its missing steps, one confirmation each; `exit.md` 5.10's C_leave (10,626 sat at 10 sat/vB for T1-4, with a 111-vB child) is the same sum with the keyed child's size. For comparison, a payout bumped from its own output (no coin, unlocked) costs **0** at 1 sat/vB (the anchor-only child already reaches 1.34 sat/vB, as `local-api.md` 14.1's C_leaf = 0), and 2,337, 11,737 and 46,987 sat at 10, 50 and 200 sat/vB, paid from the payout. (The formula alone would give 222 sat at 1 sat/vB; the wallet does not send that child when the anchor-only child suffices.)

**Not a coin for the commitment or a claim here.** The member's commitment and HTLC transactions have keyed anchors and their own figures (`channel.md` 6.4, C_commit and C_sweep; `local-api.md` 14.1 `leave_now_sat`). The screen shows those figures from `exit_cost`; this note does not recompute them.

The address is the existing `POST /api/v1/wallet/address` (`local-api.md` 18): a fresh receive index, never a payout-pool index (`exit.md` 3.4), so the coin links nothing new.

## 5. A helper: what it needs, what it learns, why sharing cannot lose money

### 5.1 Which transactions the member holds fully signed

| Transaction | Fully signed in the member's hands? | Where | Shareable |
|---|---|---|---|
| Fixed kickoffs, leaf kickoff, leaf transaction of its own path | **Yes**, before its funding acknowledgement (`exit.md` 3.3, reader's rule) | Journal and bundle, kinds 1 to 3 | **Yes** |
| Payouts of its payout path (tree payouts, the kickoff payout, the channel payout, the spare payout) and the distribution transaction | **Yes**, same rule; lock time E | Bundle kinds 4 and 5 | **Yes, from tip E** (before E no node accepts them: `exit.md` 4.1) |
| Its own commitment | **No**: it holds the host's partial signature and completes the commitment with its own key (`channel.md`, terms: "Each side holds the other's partial signature on its own commitment and completes it itself"). Never in the bundle (`local-api.md` 16.3) | — | **Never** |
| Its HTLC transactions | Signed by both sides, but the HTLC-success needs the payment secret in its witness; keyed anchor (CH-25) | — | **Never** |
| Penalties | Fully, a pre-signed ladder (CH-17) | Penalty file, towers | **Never** through this screen: no anchor, so a helper adds nothing; the tower already holds them |
| A signed cooperative close not yet buried (`close.md` 8) | Yes | Journal | Not in this draft (D-get-unstuck-6) |

### 5.2 What the helper needs

Exactly: the transaction's bytes (hex), which output is the P2A anchor (`51 02 4e 73`, 240 sat; it is the last output), and a confirmed coin of its own. With them it builds a version-3 child spending the anchor (empty witness) and its coin, of at most 1,000 vB, at the package rate it chooses, and sends both as a package (`submitpackage`), or the parent alone where a node relays 0.1 sat/vB (Core 29.1 or later) and then the child. It needs Bitcoin Core 28.0 or later for TRUC and P2A (29.2 or later per `exit.md` 5.8's floor), or a service that accepts packages. **It needs no Gazpacho software, no key of the member's and no signature from the member.** The exact Core RPC sequence (in particular whether its wallet signs the funded child with the anchor input in place) is to be confirmed by test GU-R1 and then written into the helper note (D-get-unstuck-5).

### 5.3 Why sharing reveals no key and cannot lose the member money

- **No key.** A transaction carries signatures and public keys only. Its Schnorr signatures (MuSig2 aggregates on key-path inputs) reveal no private key and no nonce secret [R]. The member's commitment, which needs the member's key to complete, is never shared.
- **No other recipient.** Each signature commits to every input and output (key-path signatures under `SIGHASH_DEFAULT`, `exit.md` 4.2 for payouts). Any change to an amount or a script makes the transaction invalid. The helper can only add a child; the one output it can spend without a key is the 240-sat anchor, which any mempool observer can already spend [R]. Test GU-U3 asserts this on the bytes (a changed output fails verification).
- **Never old, never wrong.** A transaction that is valid now but would cost the member money if sent later is exactly a **revoked commitment**: the host's penalty would then take the member's side of the channel. So:
  1. The share call reads **only** bundle kinds 1 to 5 (tree transactions and payouts). The member's commitment, HTLC transactions, penalties and sweeps are not in that set, and the call has no parameter that could name them; it takes a step of `exit_progress` (`local-api.md` 16.3) by txid, and refuses any step whose kind is not `tree`, `leaf_kickoff`, `leaf`, `payout` or `distribution` (`not_shareable`).
  2. **In 1.0.0 only** (MT-74), nothing in kinds 1 to 5 is ever superseded: the tree is advanceless with one version per output (no tree penalty, `exit.md` 1.1), and a payout, once signed, stays valid for good (the payout invariant, `exit.md` 3.1). There is no old version to send.
  3. The call re-reads the bytes from the journal and checks that their txid equals the one the member verified at signing (`exit.md` 3.3) and that they spend an output on the member's own path or payout path; any mismatch answers `not_verified` and raises nothing new: it is a storage fault, which the existing checks already report.
  4. It refuses a step whose parent is not confirmed in the trusted view (`waiting`), and a payout before tip E (`not_valid_yet`). So the member hands out at most the one step the network can take now, not its whole path.
- **Publishing early costs the member nothing.** Kinds 1 to 3 are the member's own exit path; anyone in the factory holds them already, and publishing one only moves the tree on chain, which the payouts still cover at E. Kinds 4 and 5 cannot confirm before E + 1.

  5. **A shared transaction is held as published, for good** (review A, M2; fail closed by design, not only at the moment of sharing). The helper keeps the bytes and can send them at any later time, so the check of point 3 alone is not enough once states can be replaced. Before the bytes are shown, the wallet journals the shared txid (a new record, its number taken under the numbering rule when built) in the same batch as the activity row. From then on the member MUST refuse to co-sign any transaction that would spend the same output as a shared transaction, or the output of any of its ancestors, while leaving the shared one valid (a newer leaf state, a sale step, a re-signed payout). A spend that makes the shared transaction **invalid** (a cooperative close, a rotation close, or the shared transaction's own parent spent another way that the member already holds) stays allowed: invalid bytes cost nothing. The mark is cleared only when the shared transaction is confirmed and buried, or its input is spent by a transaction other than it and buried. In 1.0.0 nothing ever supersedes kinds 1 to 5 (point 2), so the rule costs nothing today; it exists so that sales or a timed leaf cannot quietly turn a shared transaction into an old one.

[MILESTONE-ONLY] MT-74, Only never-replaced transactions are shareable. Here: 5.3 point 2's statement that nothing in bundle kinds 1 to 5 is ever superseded. Real 1.0: sales and a timed leaf create replaceable leaf states; point 5's hold then binds (a shared state blocks every superseding co-signature until it is spent or dead), no payout the payout invariant fails to cover (K ≥ 2, the `exit.md` 3.1 BLOCKER) is ever shareable, and the questions of 5.7 are decided first. Designed: `docs/notes/get-unstuck.md` 5.7; `docs/design-2026-12/INVERSION-PLACEMENT.md` 5.2.

### 5.4 What the helper learns (the privacy cost)

The bytes show: the amounts of every output; the member's **payout script**, which is an address of its own on-chain wallet (`exit.md` 3.4) and which its later sweeps reuse; the outpoint it spends, so the funding and the whole factory it came from; for a shared kickoff or the distribution transaction, the co-members' amounts and scripts. Once confirmed, all of this is public on chain anyway. **What the helper learns beyond the chain is the link: that this person owns this output.** A helper who is also an LSP learns that the member is a customer of the stuck host. The screen says this before it shows the bytes.

### 5.5 What rests on the helper

- **To act.** Nothing makes it. It can also send the parent with a low-rate pinning child, which any mempool observer can do once the parent is out; the member's wallet then shows `exit_step_held_back` as for any pin (`exit.md` 5.5).
- **To keep quiet.** Section 5.4.
- **If paid in advance, to deliver.** Payment on confirmation cannot be enforced (section 2). The guide says: pay afterwards, or ask a friend.
- **Not for money.** It cannot take or redirect anything (5.3).

### 5.6 Where it does not help

- A dated payment claim (row 5): the last steps have keyed anchors.
- The member's own commitment and sweeps (rows 4 and 10): keyed.
- Penalties (row 9): no anchor; the watch interval is a running-program duty, not a fee problem.
- Pinning and replacement cycling: a helper with a coin is in the same place as a member with a coin (`exit.md` 5.5); it can out-pay a bounded pin, and cycling of an undated step is only a delay.
- A step whose parent is not confirmed: TRUC allows one child per unconfirmed parent; the helper must wait for the level above, as the member would.

### 5.7 What must be decided before sales or replaceable leaves

Before the share call is allowed on any factory with K ≥ 2, sales or a timed leaf, the owner and the design for those features MUST decide [P]:
1. **Whether leaf states may be shared at all.** Point 5's hold means sharing a leaf state freezes that leaf for the member: no sale, no advance, until the shared state is on chain or dead. The alternative is to allow only the fixed upper kickoffs and payouts that no state replaces, and none of a replaceable leaf.
2. **Who else is frozen.** A shared state in a leaf with K ≥ 2 blocks co-members' sales in that leaf too. Whether one member may do that, and whether the host may refuse a member who has shared, is a fairness and griefing question.
3. **Which payouts stay shareable.** Only those the payout invariant still covers (`exit.md` 3.1, the BLOCKER for shared leaves with sales); a creation-time kickoff payout in a leaf with sales is not.
4. **Old-state poison.** With poison, an old state sent by a helper costs the member its share (`INVERSION-PLACEMENT.md` 5.2). Point 5 prevents the member from making a shared state old; the design must confirm no other path (the host's advance alone, a timed decay) can.
5. **The guide's promise** (MT-75) is rewritten to say what sharing holds back.

## 6. The "Get unstuck" screen (mock text)

Reached from the factory page and from the attention items `exit_needs_fee_coin` and `exit_step_held_back` (`local-api.md` 11.4). Words follow `docs/guides/get-unstuck.md`; the interface says "password" for the passphrase (`docs/ux/SLICE-1.5-2-UX.md`).

**State: nothing to do.** "Your money is on its way. Nothing is waiting on fees."

**State: waiting for the end date.** "The host has not answered since {date}. From {end date, about date} your money can be paid out without the host. Keep Gazpacho running, or open it at least once every {watch interval as time}."

**State: waiting on fees.**
> **{amount} sats are late, not lost.**
> {only when `at_risk_sat` > 0:} **{at_risk} sats are at risk:** {reason in words: "a payment that must be claimed by {date}"; "the host's late bonus, not your balance"}.
> A transaction that pays you ({step in words: "step 2 of 4 of your way out"; "your end-date payout"}) needs a fee of about {rate} sat/vB to confirm now. It carries {rate it reaches}.
> When the network gets cheaper, it will confirm by itself while Gazpacho is running. Last time fees were this low: {date, if known}.
> **You can speed it up:**
> [Show an address for a small coin] needs about {coin_sat} sats, confirmed once.
> [Share this transaction with a helper]

**State: waiting on fees, with a deadline.**
> **{amount} sats could go back to the sender after {date}.** A payment on its way to you must be claimed on chain by then.
> Only Gazpacho, unlocked, can claim it. A helper can push only the first {k} steps.
> [Show an address for a small coin] needs about {coin_sat} sats, confirmed by {date − margin}.

**Action 1: show an address.**
> Send at least **{coin_sat} sats** to:
> {address} [Copy] [QR]
> It must be confirmed once before Gazpacho can use it. Gazpacho shows you the fee before it spends anything; what is left stays in your wallet.
> This amount is for fees of about {rate} sat/vB now. If fees rise, more may be needed.

**Action 2: share this transaction.** First a confirmation page:
> **Before you share**
> The helper will see the amounts, where your money goes, and that it is yours.
> {only when `reveals` holds `co_member_amounts`:} This transaction also shows **{n} other members'** amounts and addresses. The helper learns those too.
> The helper **cannot** change who gets paid, take your money, or sign anything.
> The helper **can** send it to the network, with or without a fee. You trust them to do it.
> Paying a helper in advance is not safe. Pay afterwards, or ask someone you know.
> [Show the transaction] (asks for your password)

Then:
> {hex} [Copy] [QR] [Save the helper's note]
> **Helper's note** (plain text, saved with the transaction): "This is a fully signed Bitcoin {network} transaction, version 3 (TRUC). Its last output is a pay-to-anchor (P2A) of 240 sat. To speed it up, spend that output (empty witness) and one confirmed coin of yours in a version-3 child of at most 1,000 vB, and send both with `submitpackage` (Bitcoin Core 29.2 or later). The anchor may already carry a small 240-sat child from the owner's wallet; yours replaces it if it pays more. It pays only its listed outputs; you cannot change them."

**Always on the screen, in a box:**
> **Nobody needs your 24 words or your password to help you. Ever.** Nobody needs to control your computer, or to be paid first to "unlock" your money. The only thing a helper ever needs is the one transaction shown here.

## 7. The API it needs (proposed)

New calls, release 1.0.0, under `local-api.md` 16 (a new 16.6). Wording strings go to `local-api.md` 22 when this is specified.

| Call | Request | Answer | Errors |
|---|---|---|---|
| `GET /api/v1/factories/{id}/unstuck` | | `{ "state": "nothing"\|"end_date"\|"fees"\|"fees_dated", "late_sat", "at_risk_sat", "deadline": { a date, kind `go_on_chain_by` }\|null, "step": { "kind", "txid", "state", "rate_needed_sat_per_kvb", "rate_carried_sat_per_kvb", "anchor_only_sat_per_kvb", "shareable": true\|false, "why_not": "keyed"\|"no_anchor"\|"parent_unconfirmed"\|"not_valid_yet"\|null }, "coin": { "needed_sat", "needed_pinned_sat", "for_rate_sat_per_kvb", "confirmed_free_sat", "enough": true\|false }\|null, "watch_interval": { a date }, "plain": [ sentences ] }` | `host_factory`, `no_fee_estimate` (the coin object is then `null`, never a guess) |
| `POST /api/v1/wallet/address` | unchanged (`local-api.md` 18) | | |
| `POST /api/v1/factories/{id}/unstuck/share/preview` | `{ "txid" }` | `{ "preview_id", "kind", "reveals": ["amounts", "payout_address", "factory_link", "co_member_amounts"?] }` | `not_shareable` (kind not in 1 to 5, or not on the member's path), `parent_unconfirmed`, `not_valid_yet`, `already_confirmed` |
| `POST /api/v1/factories/{id}/unstuck/share` | `{ "request_id", "preview_id", "confirm": "share_transaction", "passphrase": "…" }` (4.8, kind A) | `{ "txid", "hex", "anchor_vout", "anchor_sat": 240, "network", "note" }` | as the preview; `not_verified` (journal bytes do not match the txid verified at signing), `preview_expired`, `wrong_passphrase` |

Rules [P]:
- **The hex is a response body only.** It never enters a log, the activity record's text, diagnostics or an event (DG-R4 forbids raw transactions at every level; `local-api.md` 5.5 forbids bodies in logs). The activity record gets one row: "Shared transaction {txid} with a helper", kind `shared_for_fee`, so the person can see later that they did.
- **The coin object** uses the fee estimate the wallet already reads; with none it is `null` and the screen says "fee estimate unavailable" (fail closed, never a made-up figure).
- **No automatic spend is added.** Using the coin is today's `exit.md` 5.3 wallet child under the existing fee budget and `local-api.md` 19.2's absolute cap. Whether the arrival of a coin for this purpose may start that spend without a fresh confirmation is question Q3.
- **Attention.** No new code is needed: `exit_needs_fee_coin` and `exit_step_held_back` link to this screen. A stuck payout from E, which no code covers today, would need one (Q4).

## 8. Decisions, tagged

- **D-get-unstuck-1 [OPTIONS] What may be shared** — designer: hand "the signatures of the tree nodes" to a competitor (1143/27) — (a) tree transactions and payouts only (bundle kinds 1 to 5); (b) also the member's commitment; (c) the whole bundle at once — **(a)**: the commitment is revocable and keyed, so sharing it can lose the member its channel and cannot help anyway; the whole bundle hands out the full path and every link at once for no gain, since TRUC allows one level per block — revisit with sales or timed leaves (MT-74), or if a helper protocol needs more than one step at a time.
- **D-get-unstuck-2 [DEVIATION] The helper is a fee payer, not a punisher** — designer: the competitor LSP "punish[es] the misbehaving LSP" — Gazpacho's helper only bumps the member's own path and payouts; in 1.0.0 there is no tree penalty to give it (`exit.md` 1.1), and channel penalties stay with the member's watcher and towers — revisit when old-state poison exists (real 1.0).
- **D-get-unstuck-3 [UNCLEAR] Paying the helper** — designer: "you can't really trustlessly ask someone else to pay for the unilateral exit" (podcast) — (a) say nothing; (b) tell the person to pay afterwards or use a friend; (c) build a reimbursement output (EXIT-FEES option F, rejected) — **(b)**: honest, no new mechanism, no money rule — revisit if a trustless reimbursement design appears.
- **D-get-unstuck-4 [OPTIONS] Share one step at a time, and only when it can be sent** — (a) only the current `due` step; (b) any step on the path — **(a)**, fail closed: least exposure, and the next step cannot be sent before this one confirms (TRUC, nSequence 1) — revisit if helpers ask to pre-load the path.
- **D-get-unstuck-5 [UNCLEAR] The helper's exact tool steps** — none in the designer's text — the Core RPC sequence for a P2A child funded by a Core wallet is written only after test GU-R1 runs it; until then the helper's note names `submitpackage` and the child's shape only — revisit when GU-R1 passes.
- **D-get-unstuck-6 [OPTIONS] A held cooperative close** — `close.md` 8 — (a) exclude it from sharing; (b) allow it — **(a)**: its fee is the host's, it is not on the exit path, and its interplay with the channel state is not analysed here — revisit if a held close is ever found stuck on signet.
- **D-get-unstuck-7 [OPTIONS] Ask for the password before showing the bytes** — (a) kind A fresh sign-in; (b) a plain confirm — **(a)**: the bytes are not secret, but showing them is a privacy act a remote "helper" might try to rush; the password step slows that down at no cost — revisit if it proves a barrier in user tests.
- **D-get-unstuck-8 [CRITICAL] The money-rule hold** — owner, 2026-12-17: no new fee rule, budget or amount — the coin figures in 4 and the screen are display arithmetic of `exit.md` 5.3's formula; which figure is asked for, and any automatic spend, are Q1 to Q3 — chosen: nothing decided here — revisit at the owner's answers.

- **D-get-unstuck-9 [DEVIATION] The helper beyond the designer's dated case** (review A, L4) — designer: the competitor-LSP remedy answers a client whose offered HTLC the LSP keeps forwarding after its timeout (1143/27) — (a) offer it only for dated claims; (b) offer it for any stuck tree step or payout — **(b)**, for undated steps mainly: a helper is too slow to rely on before a date, and the guide says so; the money side is safe either way (5.3) — revisit if helpers prove useless in practice or harmful to privacy.
- **D-get-unstuck-10 [OPTIONS] Hold a shared transaction as published** (review A, M2) — (a) check only at the moment of sharing; (b) journal the share and refuse every superseding co-signature until it is spent or dead — **(b)**, fail closed: the helper keeps the bytes — revisit with 5.7's questions.

## 9. Questions for the owner (money-rule hold)

- **Q1. Which coin amount the screen asks for**: the no-pin figure at the current estimate (smaller; may be short under a pin), the worst-pin figure (4 to 5 times larger at 10 sat/vB), or the whole missing path at once.
- **Q2. A suggested coin before joining.** `exit_cost.coin_for_end_date` already shows whether the wallet holds C_E. Should the join screen also link to this guide for members with none?
- **Q3. May a coin that arrives after "Show an address" be spent on the child automatically**, under `local-api.md` 19.2's cap, or only after a fresh confirmation?
- **Q4. A new attention code for a stuck payout from E** (no code covers it today), and its level.
- **Q5. The default rate R.** EXIT-FEES option I (a host-paid R above 0.1 sat/vB) removes most of rows 2, 3 and 7 below R; it stays the owner's, and the project rule keeps 0.1 sat/vB.

## 10. Tests

To be written first when this is built (`ENGINEERING-CHECKLIST.md`: outcome tests). Every test asserts amounts and txids, not only that a refusal fired.

**Regtest (needs GZ_BITCOIN_BIN, Core 29.2 or later).**
- **GU-R1, a third party with no Gazpacho software bumps the shared transaction and the member is paid exactly.** T1-4, a design-2 factory at R = 0.1 sat/vB, spare rule 1; the host is stopped before E and never forces the member out; the member has no on-chain coin. The node's mempool floor is raised above the anchor-only package rate (`-minrelaytxfee`, or a filled mempool), so the member's kickoff payout with its anchor-only child neither relays nor confirms. From tip E the member calls `share` for the kickoff payout; a separate bitcoind wallet (`helper`, one confirmed coin, no Gazpacho code or library on its path, driven only by Core RPC) builds a version-3 child spending the P2A anchor and its coin and sends `submitpackage`. Assert: the payout confirms with exactly the shared txid; the member's payout script receives exactly **101,056 sat** (`exit.md` 3.1, T1-4 at R = 100 under spare rule 1); the helper's coin is spent and only its change returns to it; no confirmed output pays the helper anything else; the member's wallet sent no child of its own (the payout is undated, `exit.md` 5.4).
- **GU-R2, before E, a tree step.** The same factory; the member leaves alone; the helper bumps the next `due` tree step. Assert: that step confirms with exactly the shared txid and outputs byte-identical to the journaled ones; the member's wallet then continues its path (the next step reaches `due`); the helper spent exactly its child's fee beyond its change.
- **GU-R3, the coin must be confirmed.** The member receives a coin and, before it confirms, the wallet builds no child (assert no child txid in the mempool); after one block it does, and the step confirms; assert the change returned to the member equals coin − (child fee − 240).
- **GU-R4, a helper who pins instead of bumping.** The helper sends the parent with a low-rate 1,000-vB child. Assert the member's wallet shows `exit_step_held_back`, the member's balance is unchanged, and from E the payout still pays the member exactly.

**Unit (no chain).**
- **GU-U1, the allow-list.** For each step kind of `local-api.md` 16.3: `channel` and `sweep` answer `not_shareable` and produce no bytes; kinds 1 to 5 in state `due` produce bytes whose txid equals the journaled one.
- **GU-U2, a corrupted journal copy** (one byte changed) answers `not_verified` and returns no bytes.
- **GU-U3, signatures cover the outputs.** For a shared tree transaction and a payout, changing any output amount or script makes the transaction fail verification against its input's key.
- **GU-U4, timing refusals.** A payout before tip E answers `not_valid_yet`; a step whose parent is unconfirmed answers `parent_unconfirmed`.
- **GU-U5, no leak.** After a `share`, no log line, diagnostics entry, event or activity text contains the hex (the existing 23.3 secret-leak search, with the hex added as a secret).
