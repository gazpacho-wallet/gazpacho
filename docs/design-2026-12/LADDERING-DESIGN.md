# Laddering: the host's daily rotation and the member's automatic migration

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design note, draft 2, 2026-12-07. For two reviews before any code. Nothing here is in force until reviewed and accepted.

**Changes in draft 2** (reviews rev148a and rev148b of PR #148):

| Finding | Change | Sections |
|---|---|---|
| A H1 | The pause after a released tier 2 lasts until every tier-2 transaction in the exposed set is Dead: one of **its own** inputs spent by a different transaction buried B deep. A kickoff no longer un-pauses unless it spends such an input. Test R2e | 5.3, 8.6, T-8, X7, D14 |
| A M1, B M-2 | A departing output pays exactly the balance; the host pays every fee; leaving pays no move fee. Test R2c | 5.3, 9, T-19, D16 |
| A M2, B N-4 | The carried balance must fit Y: at most the member's capacity in Y, and Y's channel output at least max(`channel_sat`, own minimum) + P(r). Test R2d | 5.3, 6.1, T-18 |
| A M3 | Every existing MUST and rule the design contradicts is listed with its amendment (X1 to X12); E-2 step 4's MUST is a `[DEVIATION]` for the owner (D17) | 12.1, D17 |
| A M4 | Adversarial tests R2a to R2h, one per refusal, each asserting the refusal, that nothing was released, and exact amounts; every "≥" replaced by the exact amount | 13, D2 |
| A M5 | What this note supersedes in `docs/MULTI-FACTORY.md`, section by section | 1.1 |
| B M-1 | The day's transaction is at most 10,000 vB (BIP 431); the host splits; the member refuses a larger one. Test R2g | 5.3, T-11b, D18 |
| B M-3, A L6 | Carrying on **every** rotation day, by a full close or a cut; the host must cut deep enough to carry every present member; the unreachable Lightning fallback in 7.2 removed; D4, D11, D12 reconciled, D11 and D12 now `[DEVIATION]`. Tests R16, R17 | 4.2, 4.3, 5.2, 6.4, 7.2, D4, D11, D12 |
| A L1, B L-1 | Slots per (signing key, tier), bound with a check-in number; maps to another key's item refused | 8.2 |
| A L2 | Co-sign-only only after the Lightning move has settled. Test R2f | 5.3 |
| A L3 | "Left behind" shows both amounts: capacity at E, or the balance if pushed out | 4.3, 4.4, 6.3 |
| A L4 | Timing for a cut, (L + 1)·A + B before `E_wd`; the cut never publishes a leaf kickoff. Test R2h | 5.3, 7.2 |
| A L5 | 8.5 restated per member: every two non-Dead tier-2 transactions share an input | 8.5, X3 |
| A L7 | Pre-shared secrets live for hours; late check-in and short windows by default | 8.2, T-14 |
| B L-2 | `DeterministicSign`'s `rand` omitted | 8.3 |
| B L-3 | Sibling eviction through the anchor or change when a departing member takes the TRUC child slot | 5.3, T-11c |
| B L-4 | Hard deadline E + 1 for the combined transaction (H20); un-pause waits for burial B | 5.3, 8.6, T-11 |
| B L-5 | INTERIM timing for PR 5 and R1 | 5.3, R1 |
| B L-6 | The window is defined by the host's clock with height bounds | 5.1, D15 |
| A N1 to N3, B N-1 to N-3 | Size bound stated; placement wording; no move when the balance is at most the fee; cost with the anchor and package relay; regtest timeline includes E's placement; the designer cited for the close rebate | 4.1, 5.3, 6.1, 9, 13 |

**What this is.** The owner's tentative decision (register row 137, option b) pulls two things forward from later in 1.0 to sit alongside Slice 2: **host auto-rotation** (the host runs a ladder of factories and forms one a day) and **member auto-migration** (the member's app moves its balance from a dying factory into a new one without the person having to act). `docs/MULTI-FACTORY.md` (draft 1, 2026-11-12, unreviewed) planned both for after the first milestone (it said "1.1.0"; there is no 1.1: 1.0 is the whole SuperScalar, owner 2026-12-09 and 2026-12-17), together with many hosts, standing rules and cross-host moves. This note takes only the same-host ladder out of it, makes it concrete, and settles what that plan left open for it: the combined close-and-fund transaction, a dying factory with members who never come back, the signing ceremony, and the fee. Cross-host moves, standing rules, caps and spread stay in `MULTI-FACTORY.md` for later in 1.0.

**How claims are marked.**

- **[S]** the designer's own words, read first-hand on 2026-12-07 as raw Markdown: `delvingbitcoin.org/raw/1143/1`, `/1143/16`, `/1143/26`, `/1242/1`. Where a claim comes from another of the designer's posts (`/1242/2`, `/1143/3`), it was read first-hand in the 2026-12-06 research notes and is marked **[S, notes]**.
- **[V]** this repository's specifications or documents, at `main` on 2026-12-07.
- **[E]** evidence only: superscalar.win (saved copy of 2026-12-06), the upstream reference code and its documents, other wallets.
- **[I]** our inference, not yet reviewed or tested.
- **[P]** proposed here, for the reviewers and the owner.

Words as in the rest of the project: **host** (the designer's LSP), **member** (his client), **factory** (one funding output and its tree). A **rung** is one factory of the ladder. The **closing rung** of a day is the factory whose dying period ends that day.

---

## Contents

1. Summary
2. What the designer says
3. What we never adopt
4. Dates and lengths
5. The host's rotation
6. Member auto-migration
7. Partial cooperation: members who do not come
8. The signing ceremony
9. The fee cadence
10. Trust analysis
11. Threats
12. Specification changes
13. End-to-end tests
14. Ordered PR plan
15. Design decisions
16. Questions for the reviewers
17. Sources

---

## 1. Summary

- **The host runs a ladder**: one new factory a day, each with an active period and a dying period, about 30 + 3 days, so about 33 factories alive at once [S: 1143/1]. In Gazpacho every rung is a design-2 factory: at its end height E, pre-signed payouts pay each member at least its capacity and the host nothing [V: `spec/exit.md` 0, 3.1].
- **Each day has one rotation window** at a fixed time of day. Members whose factory is dying, and new members, **check in** at any moment inside the window. At the window's close the host forms **that day's factory** from the members who checked in and are still connected [P].
- **One on-chain transaction a day, when everyone comes.** If every signer of a dying rung checked in, one transaction spends that rung's funding output and creates the new rung's funding output, carrying its members' balances as opening balances in their new channels, with outputs for members leaving to the chain (exactly their balances) and the host's change; the host pays the fee; at most 10,000 vB [P; S: 1143/1, "Ideally, there would be a single 1-input 1-output transaction per day"].
- **Two ways for a member to move.** The **close-into-next path**: be carried by the day's combined transaction (E-3), on any day of the dying period, the main path. The **Lightning path**: join a day's factory with a zero balance and pay the old balance across through the host (`spec/exit.md` E-2), only on request or where its route timelock fits [P].
- **A member who never shows up loses nothing.** Design 2 pays it its capacity at E, which is at least its balance. The host may instead push it out earlier, at the host's cost, which pays its real balance (H6) [V: `spec/exit.md` E-4, H6]. If a dying rung has absent signers, the host publishes just enough of its tree to carry every member who came, closes the rest together, and leaves the absent members' outputs to their payouts, so no member's move depends on another's attendance [P].
- **The signing ceremony is a window, not a meeting.** Members pre-share their MuSig2 nonces at check-in and keep the secrets in memory only. The host signs last, as BIP 327's stateless deterministic signer, so it keeps no secret nonce. After the window closes, each member needs only one more exchange per tier [P].
- **The fee is charged at each move.** The designer ties the monthly fee to the move [S: 1242/1, "a convenient cadence for charging fees"]. Each move pays a flat `move_fee_sat` frozen in the new factory's terms, under a ceiling the member set. It is taken from the carried balance or from the payment across, never from a payout [P].
- **The host never holds a member's key**, never reuses one, and nothing moves without the member's own signature or payment [P; row 148].

### 1.1 What this supersedes in `docs/MULTI-FACTORY.md`

`MULTI-FACTORY.md` stays as written (older documents are not edited); this note records here where it replaces it for the same-host ladder. Cross-host moves, standing rules, caps, spread and the member's own ladder of several hosts stay there, for later in 1.0.

| MULTI-FACTORY section | Status | Reason |
|---|---|---|
| 1.1, 1.2, 1.3, 1.4 (goals, non-goals, why Lightning beats the chain, when the chain is right) | Kept | Background; still true |
| 2 (many memberships, limits, the stack, its spec changes) | Kept for later in 1.0; **changed** for the ladder: a member holds its balance in one rung, with a second only during a move (P1) | One balance in one rung keeps the ladder even (5.2) |
| 3.1 paths A to E | **Changed**: path D (closing into the next factory) is now the main same-host path, not "later"; path B (paying across) is a fallback | Path B's route timelock does not fit the mainnet constants (D12); D carries with none |
| 3.4 move fees | **Changed**: `move_fee_sat` is taken from the carried balance or inside the payment across, not "from the first payment received there"; `internal_fee_*` and `successor_of` kept | Section 9 |
| 4.1 dates | Kept, with **changes**: `move_by` follows design 2 (`host_spare_by`), and the two levels and "Renewed until" are added (4.3, 4.4) | Design 2 |
| 4.2 same-host rotation flow | **Superseded** by sections 5 to 8 | — |
| 4.4 the member's ladder (2 or 3 factories) | Kept for later in 1.0 (several hosts); **not** the default for the same-host ladder | 5.2 |
| 4.5 item 3 and 4.6, the automatic exit before `start_leaving_by` "whatever the rules say" | **Superseded** for design-2 factories: the wallet "MUST NOT start an exit merely because E is near" [V: `spec/exit.md` 4.4]; it still applies to INTERIM factories, which hold no balance | 4.3 |
| 5.2 "Roll forward" rule | **Superseded** for the same host by auto-renew (6.2); kept for other hosts later in 1.0 | 6.2 |
| 5.1, 5.3 to 5.6 (the planner, rule bounds, unattended signing, interface, logging) | Kept for later in 1.0; auto-renew follows 5.3 and 5.4's consent rules | 6.2 |
| 6.1 items 1 and 2 (successor lobbies, standing invitations) | **Superseded** by the day's lobby (5.2) | — |
| 6.1 items 3 to 6, 6.2, 6.3 | Kept; 6.1 item 6 (closing the old factory) is replaced by 5.3 and 7.2 | — |
| 7 (threats) | Kept; this note's section 11 adds the ladder's own | — |
| 8.1 P1 to P3 | Kept; P2 (paying across) becomes the fallback path | — |
| 8.3 L1 (closing into the next factory, later) | **Pulled forward** and made the main path | D11, D12 |
| 9 MF7 (closing into: later) | **Superseded**: recommended now as the main path | D11, D12 |
| 9 MF2, MF4 (defaults, rule-made consent) | Kept, as auto-renew | 6.2 |

---

## 2. What the designer says

| Topic | The designer's words | Where |
|---|---|---|
| Why a ladder | "a single timeout-tree-structured Decker-Wattenhofer mechanism ... is very much like a term deposit, from the point of view of the LSP"; "The LSP itself can run multiple ... mechanisms ... with overlapping terms, as in a ladder of term deposits" | 1242/1, Laddering |
| Cadence | "the LSP can run 30 such mechanisms, all expiring on different days"; "The LSP funds the new mechanism from the mechanism that expires today, creating a new 30-day mechanism" | 1242/1 (also 1143/1) |
| Lengths | "an 'active period' of 7 days, and a 'dying period' of 2 days" (example); "In actual deployments, I would mildly suggest an active period of 30 days and a dying period of 3 days; an LSP would then need to maintain 33 different factories at any time" | 1242/1 |
| Moving | "During the dying period, clients can join one of the 2 factories built on the 2 days of the dying period, and transfer their funds to a new channel inside the new factory. This allows clients a little leeway; if they miss the first day they can transfer, they have another chance on the succeeding day" | 1242/1 |
| One transaction a day | "Ideally, there would be a single 1-input 1-output transaction per day, although if a client never comes online, the LSP would need to publish the path to its output, which increases the number of transactions needed onchain" | 1242/1 |
| Specific times | "due to a lack of covenants, clients need to come online on the specific times that the LSP is constructing the new factory. If they miss the exact time, they need to try on the next day of the dying period; if they miss the last day of the dying period they ***MUST*** exit the mechanism" | 1242/1 |
| Fees | "inviting the clients in the terminating mechanism to transfer their funds to the new mechanism, including charges for the transfer"; "The requirement to move funds regularly from old factories to new ones also provides a convenient cadence for charging fees for managing liquidity to the client"; "a fixed monthly subscription fee" | 1242/1 |
| Capital | "The longer the dying period, the more extra funds the LSP has to dedicate to the construction. These funds need to earn" | 1242/1 |
| Inversion | "we should use the 'inversion of timeout default' technique in actual implementations"; the timeout transaction "distributes the funds among the clients, without any funds going to the LSP" | 1242/1 |
| Who pays for absent members | "If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes" | 1143/26 |
| Assisted exit | "a PTLC-based swap that exchanges the client private key used in the tree for onchain funds, or for funds in next laddered timeout-tree"; with it the LSP "only needs to publish enough nodes until it reaches an output ... where it already got the client private keys" | 1143/26 |
| A drained client that disappears | "If the client disappears afterward, the LSP can always publish the timeout-tree path to that channel before the timeout. The LSP is thus obligated to publish *and pay for* the unilateral exit of the client" | 1242/1, Inversion of Timeout Default |
| Releasing a node without key handover | "The exiting client can provide a signature for transactions that puts the transaction outputs along the path to its channel to an output controlled solely by the LSP `L` ... Once all clients in a particular node have done this cooperative exit, the LSP has a fully-signed transaction that replaces that node"; "even without PTLCs, the cooperative signing or private key handover can be done as a separate step after the client has drained its funds" | 1242/1, same section |
| Nonces for that release | "For MuSig2 Taproot multisignatures, the client has to persistently retain the scalars behind the `R` shares it provides"; "client bugs or attempts to recover from old backups ... may cause the client to reuse `R`, which can leak a private key"; "As the transaction is fixed, some form of hashing of the private key and the transaction data may allow the client to never have to persistently retain the scalar behind the `R`s" | 1242/1, same section |
| Phones | "software running on mobile phones can be made to come online via Android or iOS application notification mechanisms" | 1242/1, Introduction |
| Monthly maintenance as the move | "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar in the ladder, to the latest SuperScalar"; the LSP "gives them additional opportunities to join the next SuperScalar on succeeding days, up to some limit" | [S, notes] 1242/2 (rss C20, C21) |
| In-flight payments during a move | with a limit of 10 and 1 unit still being sent from the old factory, an incoming unit "***MUST*** reject it until the pending send of 1 unit (on the old SuperScalar) has resolved" | [S, notes] 1242/2 (rss C25) |

Two places where the designer's text and Gazpacho part, both known:

- **Design 1 wording inside design 2's post.** The laddering section of 1242/1 still says the LSP "can recover the funds from the terminating mechanism via the timeout branch" and "claim the entire UTXO". Under the inversion that the same post adopts, there is no such branch. The host recovers a dying factory only with its members' signatures or by pushing them out at its own cost [V: `spec/exit.md` E-5, design-2 bullet]. This note follows design 2.
- **Assisted exit by key handover.** The designer offers it; Gazpacho does not (section 3). That is the main reason a dying factory needs all its signers at once, or a partial close (section 7).

---

## 3. What we never adopt

**Upstream's automatic rotation (row 148).** The upstream operator guide says that when it rotates, "the LSP closes the old factory with every output, members' balances included, paid to its own wallet, and the new factory reuses the same keys" [E: upstream `docs/lsp-operator-guide.md`, at `50f7fa13`, quoted in the rss notes, C27]. Gazpacho never does either, and the member's wallet refuses both:

1. **No member balance is ever paid to the host.** A combined transaction is signed by a member only if every output it creates for that member's value goes to the new tree, under that member's own fresh key, with the carried amount in an opening channel state the member holds, or to the member's own payout script (`spec/exit.md` 3.4). The safety rule's owed check already refuses anything else [V: `spec/safety-rule.md` 5, "Rotation by closing into the new factory": "The same balance, carried as the opening balance in the new tree"].
2. **No key is ever reused.** Every new rung gets fresh seat keys under a new (epoch, index) [V: `spec/safety-rule.md` C7, "Fresh funding output"; `signing-round.md` S5, BD5]. The member refuses a proposal that names any key of its own other than the current one for that lobby.
3. **No key is ever handed over.** Gazpacho never hands over a key [V: `spec/exit.md` 1.1, "Out"]. This departs from the designer's assisted exit (1143/26) and is recorded as a deviation (section 15, D3).

---

## 4. Dates and lengths

### 4.1 One rung

For a factory X funded on ladder day N (heights; one day = 144 blocks on mainnet):

| Date | Meaning | Mainnet suggestion |
|---|---|---|
| `E_life(X)` | End of the active period; the dying period begins. Exists today as `move_window_opens` [V: `MULTI-FACTORY.md` 4.1] | funding + 4,320 |
| `E_wd(X)` | End of the dying period (wind-down). The closing day's window ends before it | `E_life` + 432 |
| `E(X)` | End height, with E − `E_wd` at least the placement of `spec/exit.md` 4.4, so that every `host_spare_by(m)` falls at or after `E_wd` [V: decision of 2026-11-17] | `E_wd` + placement |
| `host_spare_by(m)`, `host_force_by(m)` | The host's dates for each member m (H6) [V: `spec/exit.md` 4.4] | from the constants |
| `move_by(m)` | Last start of a Lightning move out of X: `host_spare_by(m)` − route allowance [V: `spec/exit.md` 4.4] | |

The lengths are terms. Upstream's defaults are 4,320 active and 432 dying blocks [E: `ladder.h`, identical in Gazpacho's import]. Regtest and signet runs use short terms (a "day" of a few dozen blocks) so that a whole ladder turns over within one run [P].

### 4.2 The days of a dying period

With a dying period of D days, X has D **rotation days**. **On every one of them a member of X who comes is carried into that day's rung** (close-into-next, by a full close or a partial cut, 5.3 and 7.2), so a member has D chances, as the designer intends: "if they miss the first day they can transfer, they have another chance on the succeeding day" [S: 1242/1]. Day D is X's **closing day**: after it nothing of X is carried, and what is left of X stays to its payouts or the host's push-out. Every day is a rotation day for D rungs and the closing day of exactly one.

### 4.3 The member's two levels [P]

The rss and rark notes found the same pattern in Ark wallets: bark's `should_refresh` and `must_refresh` [E: rark S8, S9]. Gazpacho uses two levels per factory:

| Level | From | Until | What it means |
|---|---|---|---|
| **Should migrate** | `E_life(X)`, the first window of the dying period | the start of the last window in which a migration can still finish | The app migrates the next time it is open in a window. Reminders are gentle |
| **Must migrate** | the start of the last such window | the close of that window | The last chance to move without being left behind. Reminders are urgent |
| **Left behind** | after it | E and after | Nothing to do for safety. The member is paid its capacity at E, or, if the host pushes it out earlier (H6), its real balance (E-4). The app says which, with both amounts |

"The last window in which a migration can still finish" is X's closing-day window (close-into-next). The Lightning path adds no later window: it must settle before `move_by(m)` = `host_spare_by(m)` − route allowance, and the placement of E puts `host_spare_by` at about `E_wd` for the deepest member, so `move_by` falls before the closing day's rung is live (6.4, D12).

**"Must migrate" never starts an on-chain exit.** Under design 2 the wallet "MUST NOT start an exit merely because E is near" [V: `spec/exit.md` 4.4]. Missing every window costs the member time, not money.

### 4.4 "Renewed until"

The person sees one date per balance [P]:

- **"Renewed until 6 January"**: the `E_life` of the factory that now holds the balance. Until then nothing needs the person.
- **"Next renewal: 6 to 9 January, best 6 January 18:00 to 20:00"**: the dying period, with the first window in the person's time zone.
- **"If you miss it: you are paid 100,000 sats around 12 January without doing anything, or your balance of 42,000 sats earlier if the host closes you out"**: the capacity at E's estimated date, and the balance under a push-out (H6), which can be lower. For a factory without payouts (INTERIM), this line is replaced by the INTERIM exit date, and INTERIM factories hold no balance anyway [V: `spec/exit.md` 1.2].

This follows the designer's banking model: an account that is renewed each month, with the account limit next to the balance [S, notes: 1242/2, rss C8, C9]. It also avoids two habits the rark notes flagged: block heights shown to people, and a balance at risk shown as zero [E: rark 4.2 items 1 and 2].

---

## 5. The host's rotation

### 5.1 Cadence

- **One rotation window a day**, at a time of day the host sets in its terms (`rotation_window_start`, `rotation_window_length`; default length 2 hours) [P]. **The window is defined by the host's clock**, checked against median time past, **with height bounds for safety**: it may not open before a stated height, and it must close by the height of 5.3's timing rule whatever the clock says. Block times vary too much for "18:00 to 20:00" to be a height range: a 2-hour window is anywhere from well under an hour to several hours of blocks. The app shows the clock window; the dates that protect money stay heights.
- **One new rung a day.** That day's factory is formed at the window's close. A host may also fund a second rung on a busy day, when more members check in than one factory takes (the size cap: 230 members with a distribution transaction [V: `spec/exit.md` 3.1]; about 128 until the import's defects are fixed [V: `signing-round.md` 11]). The second rung's funding is another output of the same combined transaction, or of another one (5.3, size bound) [P].
- **The ladder's length** follows from the terms: about (active + dying) / day rungs alive at once, 33 at 30 + 3 [S].

### 5.2 Who is in a day's factory

At the window's close the host takes every member that checked in during the window, is still connected, and is ready (its conditions hold against the day's terms) [V: `LOBBY.md` "Only members whose software is connected and ready count"]:

1. members of **any dying rung** (its D rotation days): carried by the close-into-next path, or leaving to the chain (a departing output), or, with a zero balance already moved, co-signing only;
2. members of a dying rung who chose the **Lightning path** (6.4): joining with a zero balance, then paying across;
3. **new members**, joining with a zero balance [S: 1242/1, "New users should be able to start out with 0 Bitcoins"].

Members of active rungs, not yet dying, are not offered a seat by default. That keeps one balance in one rung and the ladder even. A member may still join a day's lobby as any new member does [P].

**The day's lobby** is an ordinary lobby [V: `LOBBY.md`] with three additions [P]:

- **Its start is the window's close.** A target reached early does not start it, so that a member who comes late in the window is not left out. The minimum still applies.
- **Seats for the host's own dying members are reserved** up to the cap, as standing invitations [V: `MULTI-FACTORY.md` 6.1 item 2]. The listing shows `successor_of` [V: `MULTI-FACTORY.md` 3.4].
- **Below the minimum**, the host funds no rung that day. Members who came to move are told "no factory today, try tomorrow". On a closing day with no rung, nobody can be carried: what can be closed is closed only for members who chose to leave to the chain (departing outputs) or have a zero balance; the rest of the closing rung is left as it is, and its members are left behind (7.1). A host that opens no rung on a closing day leaves its own capital to E; that is its cost (T-2).

### 5.3 The combined close-and-fund transaction

**When every signer of a dying rung X checked in**, on any of its rotation days [P]:

```
inputs:   0  X's funding output                (key path: every signer of X, host first)
          1… optional host coins                (if the day's rungs need more than X returns)
outputs:  0  the new rung Y's funding output    (key path: every signer of Y)
          1… further rungs funded that day      (optional)
          …  departing outputs: one per member of X leaving to the chain,
             exactly its balance, to its own payout script
          …  the host's change                  (to the host's wallet)
          last  P2A anchor, 240 sat
fee:      at least the tree fee rate (default 0.1 sat/vB), all of it from the host's share
lock time 0; version 3 (TRUC); input nSequence 1; at most 10,000 vB
```

- **Members of X moving to Y** are not outputs of this transaction. Their balances become their opening balances in Y's channels, less the move fee (section 9). Y's tree, its payouts and each channel's commitment 0, with the carried balance, are signed **before** the combined transaction (tier 1) [V: `signing-round.md` 5, rotation tiers].
- **Departing members pay no fee.** A departing output pays exactly the member's balance, as the friendly close pays "each member its balance" [V: `spec/exit.md` E-1]. Every on-chain fee comes from the host's share, as `spec/exit.md` 5.1 says for a rotation close ("it recovers or redeploys its capital early; members could wait for E"). Leaving is not a move, so no move fee is taken either [P; D16].
- **Members of X with a zero balance** (moved earlier by the Lightning path) sign it too, **only once their move has settled**: no HTLC in flight in X, the move's payment fulfilled, and the destination rung live (C11) [P]. They lose nothing: the safety rule passes for an owed amount of zero [V: `spec/safety-rule.md` 5]. They give up X's capacity payout at E, which they were not owed. Honest wallets co-sign a close that passes the safety rule, as in the friendly close [V: `spec/exit.md` E-1, design 2 note].
- **The host's share** is everything else: the host's capital in X (channel capacity not owed to members, spare liquidity, the payout reserves) [V: `spec/exit.md` 5.9], less every fee.
- **What each member checks before signing**, all from transactions it rebuilt itself [P; these are C2, C3, C7, C8 and C13 of the safety rule applied to purpose 5, and new rows in 12]:
  1. its own departing output, if any, pays its own payout script **exactly its balance**; one satoshi less is refused;
  2. it holds Y's tier-1 results fully signed and verified, its commitment 0 stored;
  3. its carried balance in Y's commitment 0 equals its balance in X less the frozen move fee, exactly;
  4. **the carried balance fits Y**: it is at most the member's capacity in Y, and Y's channel output is at least max(`channel_sat`, the member's own minimum) + P(r), as `spec/exit.md` 5.9 requires at creation, so that Y's payout at E still covers the balance (CH-14) [V: `spec/exit.md` 0, 5.9]. If it does not fit, the member refuses the carry; it may leave to the chain instead, or stay;
  5. no output pays its value to a script it did not derive, and no key of its own appears except its current one for each lobby (section 3);
  6. Y's funding output is the script and amount of output 0 (or of the output named for Y);
  7. **the transaction's size is at most 10,000 vB** (below).
- **Payments in X stop** from the moment the member snapshots its balance for the proposal. They resume only when the combined transaction is buried B deep, or when every tier-2 transaction in the member's exposed set is Dead in the safety rule's sense (8.6) [V: `spec/safety-rule.md` section 2, C13; S, notes: 1242/2 in-flight rule]. A member with a payment in flight in X does not check in for carrying until it has resolved.
- **The host broadcasts** after tier 2 completes [V: `spec/exit.md` 5.1, "Friendly close, rotation close": the host pays].

**Size: the TRUC bound.** A version-3 transaction may be at most 10,000 vB (BIP 431). At about 43 vB per output and 57.5 vB per key-path input, 230 departing members alone come to about 10,057 vB, over the limit, and a partial cut with many closable inputs reaches it sooner [I: arithmetic from rev148b M-1]. So [P]:

- a combined or partial combined transaction **MUST be at most 10,000 vB**, measured on the transaction with its signatures;
- the host **splits** a day's work across several transactions when needed: disjoint sets of inputs (the funding output, or closable outputs of a cut), each transaction with its own anchor, each funding its own rung or paying only departures and change. A full close has one input and cannot be split; if its departures do not fit, the excess departing members are carried instead or told to leave the next day;
- **the member refuses** any tier-2 transaction over the bound: it rebuilt it and can measure it (reason 9);
- a vector at the bound goes with the signing-round PR.

**Fee bumping, and the child slot.** A departing output pays the member's key-path payout script with no relative lock, so a departing member can attach a version-3 child to the unconfirmed combined transaction and take its only child slot. The host then bumps by **sibling eviction**: its own child on the anchor or on its change output, paying more than the member's child, within the bounds of `spec/exit.md` 5.5. The P2A anchor stays, because a carried member of Y, who needs Y's funding confirmed, may also bump it [P].

**Timing.** For a full close, the window ends at least B + A blocks before `E_wd(X)`. For a partial close, the window ends at least (L + 1)·A + B blocks before `E_wd(X)`, where L is the number of tree levels the cut publishes (7.2). The placement of E puts every `host_spare_by(m)` at or after `E_wd(X)` [V: `spec/exit.md` 4.4], so the combined transaction is buried before the host could start pushing anyone out. **The hard deadline is E + 1**: from E, X's distribution transaction (or, after a cut, the payouts below it) becomes valid and pays members everything still unspent, including the host's capital. The host MUST get its combined transaction confirmed before E + 1 (H20), bumping as fees require. Members are safe either way: each holds Y fully, or X's payouts pay it [P; V: `spec/exit.md` 3.1, H20].

**Under INTERIM rules** (PR 5 and R1, before the design-2 re-import), the binding dates are design 1's: every tree output carries a host-only timeout, and the leaf's timeout is H_leaf = E − 10·d [V: `spec/exit.md` 0, 4.5]. There the window ends at least B + A blocks before the first H_leaf of X, less the levels a cut publishes, and the host's timeout branch is never used by the ladder. INTERIM factories hold no balance [V: `spec/exit.md` 1.2], so nothing is carried and only the mechanics are exercised.

**When some signer of X did not check in**, there is no key-path spend of X's funding output. Section 7 gives the partial close.

**Cost.** A 1-input, 3-output transaction with a P2A anchor is about 165 vB: about 17 sat at 0.1 sat/vB, plus the 240-sat anchor the host funds [I: arithmetic; rss C75 gives 154 vB without the anchor]. At 0.1 sat/vB, servers of Bitcoin Core 28.x and 29.0 need it relayed as a package with an anchor child (`spec/exit.md` 5.9). One such transaction a day for the whole ladder when everyone comes.

### 5.4 Capital

The host funds Y from its own coins only for the members who come by the Lightning path or join new. For carried members, the closed part of X funds Y directly, which is the designer's model [S: "The LSP funds the new mechanism from the mechanism that expires today"]. The host's extra capital is the dying period's overlap: about D rungs' worth, D = 3 [S: "The longer the dying period, the more extra funds the LSP has to dedicate"]. The host's ladder page shows it [V: `MULTI-FACTORY.md` 6.3].

---

## 6. Member auto-migration

### 6.1 When the app opens in a window

Whenever the app is running and unlocked inside a rotation window, for each factory at **should** or **must** level [P]:

1. **Fit.** It fetches the day's terms from the host and runs the fit check against the member's conditions, whole range [V: `local-api.md` conditions; `MULTI-FACTORY.md` 5.3]. Moving is allowed by the **auto-renew** setting (below). If the day's terms do not fit, it does not check in, and tells the person why ("today's factory has a move fee of 900 sats; your ceiling is 500").
2. **Path.** Close-into-next, on any rotation day (6.4). If the balance is at most the move fee, it does not check in to move: being left behind pays more (capacity at E). If the carried balance would not fit the day's rung (5.3 check 4), it does not check in to be carried, and says why.
3. **Check in.** It sends the check-in with its pre-shared nonces (8.2), and stays connected until the window closes and the round ends. The interface shows "Renewing your account. Keep Gazpacho open until about 20:10."
4. **Sign** when the proposal comes, after every check in sections 5.3 and 8.
5. **Lightning path only:** when the new factory is buried (C11), pay the balance across in one or more parts, with an invoice the app made in its own new channel [V: `MULTI-FACTORY.md` 4.2 steps 4 and 5].
6. **Record and tell:** "Renewed until 5 February".

If it misses the window (closed app, no connection, no room in the factory, the round failed), the factory stays at its level and the next window is tried. The designer's "try on the next day" [S].

**Locked wallet.** A locked program signs nothing; the keys of one lobby open only at an unlock [V: `SLICES.md`, keys for one lobby only]. Migration therefore needs an unlock in the window. The locked watcher keeps watching [V: `spec/exit.md` 6.6]. Nothing about migration runs while locked except the reminders.

### 6.2 Consent

- **Auto-renew**, per host, default **on** for the same host and inside the member's conditions. It is confirmed once, at the first join, with a preview: "Each month Gazpacho will move your balance into the host's new factory. Each move costs at most 500 sats (your ceiling). You can turn this off." The confirmation is saved in the journal before it is first used [P; V: `MULTI-FACTORY.md` MF2, MF4; `local-api.md` "Joining is consent"].
- **Fits only now** is never joined automatically [V: `MULTI-FACTORY.md` 5.3].
- With auto-renew off, the app reminds, and moves only when the person presses "Renew now".

### 6.3 Notifications

| When | Channel | Text (example) |
|---|---|---|
| 3 days before `E_life` | in-app strip; desktop notification if allowed | "Your account renews between 6 and 9 January. Gazpacho will do it if it is open between 18:00 and 20:00." |
| Each window of the should level, at its start | same | "Renewal window open now, until 20:00." |
| Must level, its start | same, marked urgent | "Last chance to renew: today until about 20:00. If you miss it, you are paid 100,000 sats around 12 January, or your balance of 42,000 sats earlier if the host closes you out." |
| Left behind | in-app | "Not renewed. Nothing to do: you will be paid 100,000 sats around 12 January, or your balance of 42,000 sats earlier if the host closes you out." |
| Done | in-app, Activity | "Renewed until 5 February. Fee 300 sats." |

Phone push (the designer's notification mechanism, LSPS5-style webhooks [S, notes: 1242/2, rss C15]) needs a mobile app and a wake-up service. It stays later, with AWAY.md's channels [V: `docs/AWAY.md`]. A push through the host would also tell the host when the device wakes; that is weighed when it is designed.

### 6.4 The two paths

| | Close-into-next path (E-3, E-8) | Lightning path (E-2) |
|---|---|---|
| When | **any rotation day** of the member's dying rung | any rotation day before `move_by(m)`, into a rung that is already live |
| What the member signs | the new rung's tree with its carried opening state (tier 1), then the combined or partial combined transaction (tier 2) | the new rung's tree (as any new member), then a payment |
| Needs | the member present; a full close, or a cut that makes an output above it closable (7.2); opening channel states with a balance (`signing-round.md` 14.2) | Slice 2 payments; the new rung buried; room to receive |
| Depends on other members | **no**: the host must cut deep enough to carry every present, ready member (7.2) | no |
| On chain for the member | nothing; the day's transaction | nothing |
| Route timelock | none | yes: `move_by` must leave the route's CLTV allowance [V: `MULTI-FACTORY.md` 4.1]. At the example mainnet constants a one-hop move does not fit before a 432-block wind-down |
| Fee | the move fee, from the carried balance | the move fee, inside the payment |
| If it fails | nothing moves; retry the next rotation day | the payment fails back; retry or stay |
| Leaves the member with | nothing in the old rung | a zero-balance channel in the old rung, whose close still needs its signature |

**The app's choice** [P]: close-into-next, on the first rotation day it is open in a window. The Lightning path only when the person asks for it, or on test chains where `move_by` leaves room. This keeps the designer's D chances at every constant set, because close-into-next has no route timelock (D11, D12).

**After a Lightning move**, the member has a zero balance in the old rung but is still one of its signers. The app checks in on the following rotation days, at low priority, to co-sign the close, once the move has settled (5.3). Missing it costs the member nothing; it costs the host a push-out or the capacity payout (section 7.3).

---

## 7. Partial cooperation: members who do not come

### 7.1 What the absent member gets

**Design 2's payout at E**: its full channel capacity, which is at least its balance, to its own payout script, with nothing to sign and no fee beyond what the host prepaid [V: `spec/exit.md` 0, E-4, E-6, E-7]. Its balance never exceeds its capacity in the first milestone [V: `spec/exit.md` 0, CH-14]. The host may instead push it out before E (H6), paying its real balance on the host's co-signed commitment, at the host's cost [V: `spec/exit.md` 7.4, H6, H20]. Either way the member loses nothing and needs to do nothing except have its penalty file watched (the watch interval) [V: `spec/exit.md` 4.4].

### 7.2 Closing a rung with absent signers: the cut [P]

The funding output needs every signer, so a rung with one absent signer cannot be closed in one transaction. The designer foresaw this: the LSP "would need to publish the path to its output" [S: 1242/1]. Gazpacho's tree is advanceless: every interior output is the key-path MuSig2 of its signers, with a payout at E [V: `spec/exit.md` 3.1]. So a subtree whose members all came can still be spent together. Register row 134 already says this is buildable.

On each rotation day of X, after the window closes, if not every signer of X came, the host computes a **cut**:

1. Start at the highest output of X still unspent. If every signer under it came, it is **closable**.
2. If not, its own pre-signed kickoff is published (or already is), and each child output is examined in turn.
3. **The host MUST cut deep enough that every present, ready member of X who asked to be carried is under a closable output.** That is always possible: the output into a member's leaf kickoff has only that member and the host as signers (one member per leaf), so it is closable whenever the member came [I: from `spec/exit.md` 3.1's shape; to confirm against the builder in PR 4]. The host may stop higher wherever every signer below came. It may stop at outputs that hold only absent members.
4. **Invariant: the cut never publishes a leaf kickoff.** The leaf kickoff's output into the leaf transaction has no payout (`spec/exit.md` 3.1); every output the cut leaves unspent therefore keeps its payout at E. The member checks this from the cut in the proposal and refuses a cut that names a leaf kickoff (reason 9).

The rotation round then has, in tier 2, a **partial combined transaction**: its inputs are the closable outputs (each signed by its own signers and the host), its outputs as in 5.3, within the same size bound and split rule. Members under a closable output are carried or leave as in 5.3. Outputs left uncut keep their payouts: members under them are absent, and are paid at E or pushed out.

**Later days.** Kickoffs once published stay published. On the next rotation day the cut starts from the outputs still unspent, so members who come later are carried from deeper outputs. On the closing day, what is still uncut stays to its payouts or the host's push-out.

**Order on chain.** The published kickoffs are TRUC transactions with nSequence 1, one level per block [V: `spec/exit.md` 3.1]. A TRUC child may not have several unconfirmed parents, so the host broadcasts the partial combined transaction after the kickoffs it spends from have confirmed: L levels take about L·A blocks [I: to measure on regtest]. The day's rung Y, funded by it, goes live that much later; 5.3's timing rule leaves room for it. Members' tier-1 results are held before tier 2 starts, so the delay costs nobody safety.

**The host's choice of when to cut.** Publishing the root kickoff on day 1 gives up a cheap full close on a later day if the absent member comes back. It is the host's cost either way; the member only needs to be carried on a day it came. The host's software picks by cost (H20 accounting) [P].

### 7.3 The host's cost, and the free seat

Each absent signer costs the host one of: the kickoffs that isolate it plus its push-out (H6), or the difference between capacity and balance plus the spare liquidity under it, at E (H20) [V: `spec/exit.md` H6, H20]. A zero-balance member who moved by payment and then skipped the close is the worst case: the host pays to push out a member owed nothing, or loses that member's whole capacity at E. This is the free-seat problem [V: `spec/exit.md` open point 7; `safety-rule.md` 14]. The designer accepts this cost for a client that disappears after draining: the LSP "is thus obligated to publish *and pay for*" its exit [S: 1242/1].

The designer offers two releases that avoid it [S: 1242/1]: **key handover**, which Gazpacho never does (section 3), and **cooperative signing**, in which each exiting client signs its share of a fixed transaction that sends each node's outputs to the LSP, so that once every client of a node has signed, the LSP holds a fully signed replacement for that node. That is exactly the release of `spec/exit.md` open point 11. Its obstacle is the one the designer names: with MuSig2 the client must keep the secret nonce of its share from the nonce exchange until it signs, possibly weeks, and a restored backup can then reuse it and leak the key. Gazpacho never stores a secret nonce [V: `signing-round.md` 8]. The designer's way out, a nonce derived by "hashing of the private key and the transaction data", is a deterministic nonce for a signer that is not last, which BIP 327 warns against [V: `signing-round.md` 8]; it would be new cryptography and needs its own design and review. So this note does not adopt either. It does what the designer allows "as a separate step after the client has drained its funds": the zero-balance member co-signs the close on a later rotation day. The app checks in for that by default (6.4), and the host may pay a **close rebate** for it (section 9). The rest of the cost is the host's. Recorded as D10.

### 7.4 Partial cooperation versus refresh in place

Refresh in place ("the same clients stay together") is never used [V: `MULTI-FACTORY.md` 1.2; register row 132]. A partial close always moves value to a new funding output.

---

## 8. The signing ceremony

### 8.1 Windows, not meetings

Today a creation round needs two exchanges after the proposal: nonces, then partial signatures, with every member present for both [V: `signing-round.md` 6]. A rotation round has two tiers. With 33 rungs and phones, a "meeting" at one instant fails often. The design keeps the round engine but changes what each member must do at the moment of signing [P]:

- **During the window** a member checks in at any time and pre-shares its public nonces (8.2). It must then stay connected, with the app running, until its round ends.
- **At the window's close** the host proposes. Each member answers each tier with one message: its partial signatures. No nonce exchange happens after the close.
- **Attempts.** If a member fails to sign, the host removes it and reruns within the window's signing budget, using the remaining members' unused pre-shared nonces [V: `signing-round.md` 11, time budget].

The member's presence is still needed from check-in to the end of its round. The window lets it choose when to arrive; it does not let it leave. The app tells the person how long to stay. Checking in near the window's close shortens the stay.

### 8.2 Pre-shared nonces, in memory only

`signing-round.md` 11 keeps "nonces at the ready check" **off**, because "there is no proposal, hence no round identifier and no item digests, so the nonces cannot be bound to a round, rule S1 has nothing to save, and the library's misuse-resistance inputs are unavailable", and says it "would need its own pre-round identifier fixed by the ready check, with its own refusal record" [V]. This design supplies both [P]:

- **The window identifier.** `window_id = TH("gazpacho/window", host key ‖ terms digest ‖ ladder day ‖ window start height ‖ host random)`, sent signed by the host when the window opens.
- **Slots, per signing key.** A rotation member signs with at least two keys: its fresh seat key in Y (tier 1) and its seat key in each dying rung X it is leaving (tier 2). `secp256k1_musig_nonce_gen` binds each secret nonce to one public key, and the library refuses to sign for another. So at check-in the member generates its slots **per (signing key, tier)**: enough for its items in that tier, for up to `a` attempts, from the shape's upper bound on items per member (about 20 per tier at the 230-member cap [I: from `signing-round.md` 11's estimate of 17 to 20 at 512]). Each public nonce is sent with a signature by its contribution key over `TH("gazpacho/prenonce", window_id ‖ checkin_no ‖ signing key ‖ tier ‖ slot index ‖ public nonce)`. `checkin_no` counts the member's check-ins in this window, so slots of an earlier check-in can never be mistaken for a later one's.
- **Inputs to the nonce function.** `secp256k1_musig_nonce_gen` with fresh randomness from the port as today, the signing key, no message (it is unknown), and `extra_input32 = TH("gazpacho/prenonce-extra", window_id ‖ checkin_no ‖ tier ‖ slot index)`. BIP 327 allows a nonce without the message; the misuse-resistance inputs are, in its words, defence in depth [V: `signing-round.md` 8].
- **Memory only.** Secret nonces are never written to disk, as today [V: `signing-round.md` 8]. The journal saves, before the public nonces are sent, a record that this seat pre-shared these slots under (`window_id`, `checkin_no`) (the new S1), and a record each time a slot is consumed (12, `journal.md`).
- **Use.** The proposal maps each of the member's items to one of its slots. The member rebuilds every item itself and refuses a proposal that: maps two items to one slot; maps an item to a slot made for another signing key or another tier; names a slot it never shared, or one of an earlier `checkin_no`; names a `window_id` other than the current one; or names a slot already consumed. A slot is consumed when the member produces a partial signature with it, and its secret is erased at once [V: rule S2, applied per slot]. The member does not need to sign the slot map: it checks it.
- **Restart.** After a restart the secrets are gone. The member answers any proposal naming its slots of that check-in with `round_abort` for those items, as rule S2 does today. It may check in again in the same window, under the next `checkin_no`, with new slots.
- **End of window.** Every unconsumed slot is erased when the window's last round ends or the window closes.
- **Longer life in memory.** Pre-shared secrets live from check-in to the end of the round, up to the window's length plus the round: hours, not seconds. That widens the window in which a copy of the running program (a machine or virtual-machine snapshot) could repeat a slot (T-14). The app therefore checks in late in the window by default, and the window's default length stays short (2 hours).
- **Why this is safe.** MuSig2's two-nonce design is meant to allow nonces to be exchanged before the message is known [I: to be quoted from BIP 327 and the MuSig2 paper in the signing-round PR]. The member never signs twice with one slot because the secret is erased on first use and never stored. The designer's warning about reusing R after a restore (1242/1) cannot apply, because no secret nonce exists in any backup.

### 8.3 The host as BIP 327's stateless last signer

BIP 327 gives a signer that contributes its nonce last, after every other nonce is fixed, a deterministic way to make its nonce and partial signature from its secret key, the other signers' aggregate nonce and the message [I: BIP 327 `DeterministicSign`; to be re-read first-hand in the signing-round PR]. `signing-round.md` 17 item 8 recorded this and did not adopt it, to keep the rule "no secret nonce is ever reproducible", and because the host's crash then cost only an attempt [V].

This design adopts it **for the host only** [P]:

- In a rotation round the host is, by construction, the last signer: it proposes after every member's pre-shared nonce is fixed.
- The host keeps no secret nonce across messages. After a crash it recomputes the same nonce and the same partial signature from the same inputs, so a restart mid-attempt costs no attempt. That matters more now: a rotation attempt is bounded by a window, not by an open-ended budget.
- If any other signer's nonce changes, the aggregate changes and so does the host's nonce. The host's nonce is published in `round_all_nonces` with its signature, as today, so section 9's evidence is unchanged.
- **Members never use it.** A member is never last, and its nonces are pre-shared.
- **`rand` is omitted.** BIP 327's `DeterministicSign` takes an optional `rand`. With it omitted the same inputs give byte-identical output after a restart, which R11 asserts. A fresh `rand` would also be safe (the nonce would change) but would make a restart start a new attempt, losing the point. Kept [I] until BIP 327 is quoted first-hand (PR 3).
- **Open:** whether the pinned secp256k1-zkp exposes deterministic signing. If not, the host needs our own implementation over the library's primitives, which is a new piece of cryptographic code and needs its own review and vectors. Until it exists the host uses ordinary nonces and the cost is an attempt per host crash (D7).

### 8.4 The rotation round's tiers

| Tier | Items | Who signs |
|---|---|---|
| 1 | Y's tree transactions, Y's distribution transaction and payouts, each Y channel's commitment 0, with a carried balance where there is one (by the channel engine, under its own nonce rules [V: `signing-round.md` 14.2]) | every signer of Y |
| 2 | The combined transaction (5.3), or the partial combined transaction (7.2) | every signer of X under the spent outputs, and the host |

Tier 2's partial signatures are released only after the member holds tier 1's results fully signed and verified and its commitment 0 is stored [V: `signing-round.md` 5]. A member of Y who is not a member of X takes part in tier 1 only. Y's funding outpoint is output 0 of the tier-2 transaction; its members check that from the transaction's bytes in tier 1, before signing.

### 8.5 A new attempt after any release

An attempt after one in which any partial signature was released must not be able to confirm beside it. For creation, H11 makes every attempt share input 0 [V: `signing-round.md` 11; `safety-rule.md` H11]. A rotation's attempts can have different cuts, so "input 0" cannot be kept: the closable output listed first in one attempt may be cut deeper in the next. The rule is stated per member instead [P]:

- **Every two tier-2 transactions in one member's exposed set that are not Dead must share an input.** A member refuses a tier-2 transaction that shares no input with a tier-2 transaction it already released and that is not Dead (reason 6).
- It holds naturally: a member's own closable output (or an output above it) is an input of every tier-2 transaction that carries it. If the next attempt cuts deeper, the kickoff it publishes spends the earlier attempt's input, which makes that earlier transaction Dead once buried B deep; until then the member does not release tier 2 for the deeper attempt (it may still sign tier 1), so a deeper retry waits for that burial.
- `safety-rule.md` C10 (one open round per output) gets a purpose-5 exception on these terms (12).

### 8.6 A stale tier 2

If the host gathered some tier-2 partial signatures and the attempt did not complete, the stale transaction could still be finished later, with every missing signature, possibly from the host's own sockpuppet seats. In a partial close it spends closable child outputs, which exist after the root kickoff is published; so the root kickoff does not kill it. A member who released its tier-2 signature therefore [P]:

- keeps its channel in X **paused** (`signing_unfinished`), its balance counted in flight between X and Y at the snapshot amount [V: `spec/safety-rule.md` 5, rotation rows; C13];
- holds Y's tree fully (tier 1 is complete), so whichever spend confirms it holds what it is owed: its carried balance in Y if the stale transaction confirms, its X channel at the snapshot balance otherwise;
- **un-pauses only when every tier-2 transaction in its exposed set that spends an output on its path is Dead**: one of **that transaction's own inputs** is spent by a different transaction buried B deep (`safety-rule.md` section 2's meaning of Dead). A kickoff counts only if it spends an input of that transaction. A retry, a deeper cut, a friendly close or the member's own payouts at E can each make it Dead; nothing else does.

Why it must be this strict (rev148a H1): if the member un-paused when the root kickoff confirmed, received payments, and the host then completed the stale partial transaction with a sockpuppet's signature, the member's value would move to Y carrying only the snapshot, and the payments received since would be lost.

If the host never makes it Dead, the member stays paused until E; from E its payouts spend its path's outputs and make the stale transaction Dead, so it is paid by design 2. It may instead publish the kickoff that spends the stale transaction's input on its path, at its own fee, as the person's choice (D14). This is a liveness cost, not a loss (section 11, T-8).

---

## 9. The fee cadence

**The designer's model** (row 149): the move is where the fee is charged, "including charges for the transfer", "a convenient cadence for charging fees", "a fixed monthly subscription fee" [S: 1242/1]; "paying the monthly maintenance fee is actually moving" [S, notes: 1242/2]. Gazpacho's fee table already lists "Recurring, at each move to a new factory: agreed again at each move, like a joining fee; enforceable at each move" [V: `ux/decisions.md`, 2026-11-11].

**Proposed** [P]:

- **`move_fee_sat`**, a flat amount in the new rung's terms, frozen at signing [V: `MULTI-FACTORY.md` 3.4 proposes the type]. With a 30-day active period it is the monthly fee.
- **Collected** from the carried balance (close-into-next: the opening state is the X balance less the fee) or inside the payment across (Lightning path: the host's fee on that internal payment, bounded by the frozen fee). Never from a payout, never from capacity, never without the member's signature [V: `ux/decisions.md`, "a host cannot take any charge the member has not signed"].
- **The member's ceiling** is `max_move_fee_sat`, already reserved in the conditions [V: `local-api.md` conditions]. Above it, auto-renew does not check in.
- **A member whose balance is at most the move fee** does not move: auto-renew does not check in, because being left behind pays it more (its capacity at E). Moving by hand, it is told so first. A new member pays the joining fee, if any, instead of the move fee.
- **The close rebate** (optional term `close_rebate_sat`): a host may pay a zero-balance member that co-signs a dying rung's close, at most once per seat per rung. It is paid in Y as an opening balance, or by payment. It answers part of D10. The designer supports paying an online helper: "for simply participating, `B` can be paid some small fraction of the price that the LSP charges" [S: 1143/1, 1242/1].
- **Leaving to the chain** pays no move fee and no on-chain fee: the departing output is exactly the balance (5.3, D16).
- **The tree's on-chain fees** (the combined transaction, tree transactions, payouts) are the host's, from its share, at no less than the tree fee rate of 0.1 sat/vB [V: `spec/exit.md` 5.1, 5.9].
- **The per-payment fee** stays as decided for the first milestone [V: `ux/decisions.md` Q4, A]. The move fee is in addition, as the designer's "maintenance".

---

## 10. Trust analysis

| Question | Answer |
|---|---|
| Does the host ever hold a member's key? | **No.** Seat keys, contribution keys and payout keys are derived by the member's wallet. The host sees only public keys. There is no key handover (section 3) |
| Can the host move a member's balance without it? | **No.** The Lightning path is a payment the member makes. The close-into-next path is a transaction the member signs, checked by the safety rule. Every shared output is n-of-n MuSig2 with the member's key, and the member's payouts pay its own scripts [V: `spec/exit.md` 3.1] |
| Can the host keep a member's balance by refusing to rotate it? | No. Refusal leaves the member in X, paid its capacity at E or pushed out with its balance [V: `spec/exit.md` E-4] |
| Can the host charge more than agreed? | No. The move fee is frozen in the signed terms; the member checks the carried amount and the payment's fee against it |
| Can the host reuse a member's keys in the next rung? | No. The member refuses any proposal naming one of its keys other than the current one for that lobby [V: C7, S5] |
| Can the host make a member sign two different things with one nonce? | No. A slot is erased on first use and never stored (8.2) |
| Does the host learn anything new? | That the member moves, when, and its balance. It already sees every payment [V: `THREAT-MODEL.md` 2.1] |
| What can the host do? | Deny service: refuse check-ins, leave a member out of every proposal, refuse to form a rung, refuse to route a Lightning move, delay funding. Each costs the member time and the host money (section 11) |
| What must the member trust? | Nothing for its money. For convenience, that the host keeps forming rungs |
| What does migration need from the member? | Its signature on the new rung's tree, and either its payment across or its signature on the combined transaction. Both require the app running and unlocked in a window |

The owner's principle stands: never trust the host; each member's wallet verifies everything (restated by the owner, 2026-12-06).

The designer's cooperative-signing option says the client "can reuse keys across trees" [S: 1242/1]. Gazpacho does not, whatever the option (section 3, item 2).

---

## 11. Threats

| # | Threat | Effect | Answer |
|---|---|---|---|
| T-1 | **The host censors one member's migration**: accepts its check-in but leaves it out of every proposal, or refuses its check-in | The member cannot renew with this host | The app records each exclusion and sets host health to `refusing` after two windows. Fallbacks in order: another host's factory by a Lightning move (later in 1.0); stay to E and be paid its capacity, or its balance if pushed out earlier. The host pays for its refusal (H20). Exclusion cannot be proven to others (silence is not provable [V: `LOBBY.md`]); it stays in local history |
| T-2 | **The host refuses to form the next factory** (stops the ladder) | No member can renew | Every member is left behind and paid by design 2 at E, or pushed out by the host at its own cost. Nothing is lost. The app says "your host has not opened a renewal window for 2 days" |
| T-3 | **The host forms a rung but never funds it** | Members signed a tree for an output that never exists | Nothing is at stake until funding is buried [V: `LOBBY.md`]. When the combined transaction is the funding, the stale-tier rule (8.6) keeps the member paused until every stale tier-2 transaction is Dead |
| T-4 | **The host completes a stale combined transaction later** | Funds move at a time the host chooses | Every member holds Y fully before releasing tier 2 (8.4), so each holds what it is owed whichever spend confirms (8.6) |
| T-5 | **The host charges more than the frozen move fee** | Overcharge | Refused at signing (carried amount) or at payment (fee check) |
| T-6 | **The host pays a balance to itself or reuses keys** (row 148) | Theft | Refused by the member's own rebuild and the owed check (section 3) |
| T-7 | **Sockpuppets fill a day's rung**, or check in and never sign | Real members are left out or the round restarts | Standby seats, removal of non-signers, attempts in the window [V: `LOBBY.md`]; reserved seats for the host's own dying members. Sockpuppets in a closing rung are the host's own seats, so absence costs only the host |
| T-8 | **The host freezes X after a stale release**, or **completes a stale partial close after a kickoff** | The member's X channel is paused; if it were un-paused early, payments received since would be lost (rev148a H1) | The pause lasts until every stale tier-2 transaction is Dead: one of its own inputs spent by a different buried transaction (8.6). Liveness only: payouts at E end it, or the person publishes the kickoff that spends the stale input, at its own fee |
| T-9 | **A member checks in and drops** | Attempt fails | Removed; rerun within the window with pre-shared nonces |
| T-10 | **Mass absence on a rotation day** (an outage, a holiday) | Many kickoffs and closable inputs; a fee event for the host; a partial combined transaction near the TRUC size limit | The cut must still carry every present member (7.2); the host splits across transactions under 10,000 vB each (5.3) and may leave subtrees of absent members to E. Members unaffected |
| T-11 | **A fee spike or full blocks** | The combined transaction confirms slowly | The host bumps through the anchor or its change, by sibling eviction if a departing member took the child slot (5.3). The window ends B + A (full close) or (L + 1)·A + B (cut) blocks before `E_wd`. The hard deadline is E + 1: after it X's payouts pay members everything still unspent, the host's capital included (H20). Members' tier-1 results are already held, so members are safe either way |
| T-11b | **An oversized tier-2 transaction** | Over BIP 431's 10,000 vB the transaction cannot be relayed, and this shows only after tier 2 is signed | The member measures its rebuilt transaction and refuses over 10,000 vB (5.3); the host splits |
| T-11c | **A departing member takes the TRUC child slot** | The host's own bump is blocked | Sibling eviction through the anchor or change (5.3) |
| T-12 | **A reorg drops the combined transaction** | Y's funding disappears briefly | Members treat Y as live only after burial (C11), and keep X watched until then |
| T-13 | **A restored backup re-uses a nonce** | Key leak (the designer's warning, 1242/1) | No secret nonce is ever stored, so none is restored |
| T-14 | **A copy of a running program** (machine snapshot) | Two copies could sign with one slot | Not defended in software, as today [V: `signing-round.md` 8]. Pre-shared slots live for hours, not seconds, which widens this (8.2); late check-in and short windows by default. Stated as a limit |
| T-15 | **On-chain linkage** | The combined transaction links X and Y and shows departing outputs | Accepted: both fundings are the host's; carried balances stay inside the tree; departing outputs pay fresh payout scripts per factory [V: decision 6] |
| T-16 | **A member's app is not open in any window** (a phone asleep) | Left behind | Reminders (6.3); payout at E; a companion device later [V: `MULTI-FACTORY.md` L4] |
| T-17 | **The host shortens windows to exclude a time zone** | Some members can never renew | The window's time is a frozen term of each rung; the member sees it before joining and can decline |
| T-18 | **The host offers a smaller channel in Y than the carried balance** | At E the member would be paid Y's capacity, less than its balance | Refused: carried balance ≤ capacity in Y and Y's channel output ≥ max(`channel_sat`, own minimum) + P(r) (5.3 check 4) |
| T-19 | **The host takes a fee share from a departing output** | An unsigned charge | Refused: a departing output pays exactly the balance (5.3 check 1) |

---

## 12. Specification changes

### 12.1 Existing MUSTs and rules this design contradicts

Each of these, unchanged, would make the design unsafe or unbuildable. Each needs the stated amendment in the named PR (section 14), reviewed as a rule change (SAFE lane).

| # | Where | What it says now | Conflict | Amendment |
|---|---|---|---|---|
| X1 | `spec/exit.md` E-2 step 4 | Open point 11 (a release the member can co-sign alone after paying across) "MUST be settled before rotation is built, not with it" | This design builds rotation with open point 11 unsolved (7.3, D10) | Amend to: rotation may be built with open point 11 open, provided the main path is close-into-next (no zero-balance member left in X by design), the Lightning path's zero-balance members are asked to co-sign on later rotation days, and the host carries the remaining cost (H20). **`[DEVIATION]` for the owner: D17.** PR 4 |
| X2 | `spec/exit.md` 6.1, `round_unfinished` | Under design 2 the action is "Leave alone" | A stale tier 2 would send every affected member into a unilateral exit at its own cost; 8.6 waits instead | For purpose 5 under design 2: no automatic action; stay paused until every stale tier-2 transaction is Dead (8.6); the payouts at E end it; leaving alone only if a payment date (`go_on_chain_by`) needs it, or as the person's choice. PR 4 |
| X3 | `spec/safety-rule.md` C10 | One open round per output; an Unfinished round counts as in progress; the only exception is a creation attempt under H11 | The retry of 8.5 touches the same outputs as the stale attempt and would be refused (reason 6) | Purpose-5 exception: a new rotation attempt may touch an output of an Unfinished rotation attempt if its tier-2 transaction shares an input with every non-Dead tier-2 transaction in the member's exposed set (8.5); otherwise reason 6. PR 3 |
| X4 | `spec/exit.md` U-2 | "Once the root kickoff is buried it can no longer take part in a friendly close or rotation close" | The cut (7.2, E-8) carries members from outputs below a published root kickoff | Amend to: it can still take part in a partial close (E-8) of an unspent output on its path; it cannot take part in a close of the funding output. PR 4 |
| X5 | `spec/exit.md` 8, class S6 | S6 lists a friendly close, a rotation close, or a cooperative close of the leaf channel spending an output on or above the path | A partial combined transaction spending a closable child output is not listed, so its spend would fall into S8 (`unexplained_spend`, `at_risk`) | Add the partial combined transaction (E-8) to the member's exposed set and to S6 ("owed under that transaction: the carried balance in Y, or the departing output"). PR 4 |
| X6 | `spec/safety-rule.md` 5, row "Rotation by closing into the new factory" | "Needs every signer of the old root. If some members do not rotate, it falls back to paying across" | The cut replaces the fallback: carrying needs only the signers under a closable output above the member | Amend the row: "the same balance, less the frozen move fee, carried as the opening balance in the new tree, by a full close of the funding output or a partial close of a closable output above the member (E-8); never more than the member's capacity in the new tree". PR 3 |
| X7 | `spec/safety-rule.md` C13 and section 2 ("Dead") | A co-signed close in the exposed set pauses payments until it is buried or Dead | Consistent, but the un-pause must name the tier-2 transaction's own inputs, not "X's funding output" | State for purpose 5: Dead means one of **that** transaction's own inputs is spent by a different transaction buried B deep (8.6). PR 3 |
| X8 | `spec/signing-round.md` 11 | Nonces at the ready check: "incompatible with this specification ... It stays off" | 8.2 pre-shares nonces | Replace with 8.2's window identifier, per-(key, tier) slots, `checkin_no`, S1 and S2 per slot. **`[DEVIATION]`: D6.** PR 3 |
| X9 | `spec/signing-round.md` 17 item 8 | Deterministic last-signer nonce: "Not adopted" | 8.3 adopts it for the host | Adopt for the host only, `rand` omitted, conditional on library support or a reviewed implementation. **`[DEVIATION]`: D7.** PR 3 |
| X10 | `spec/journal.md` | Records for creation rounds only (`round_started`, exposure) | The 8.6 pause must survive a restart; slots must not be reused across a restart | New records: `tier2_released` (the transaction, its inputs, saved before the partial signatures are sent; the pause is rebuilt from it at start-up); `slot_shared` (window id, check-in number, key, tier, slot indices: the new S1) and `slot_consumed`. PR 4 |
| X11 | `spec/exit.md` 5.1 fee row; E-1 | The host pays a rotation close; a friendly close pays each member its balance | Draft 1 of this note took a fee share from departing outputs | No change to `exit.md`: this note now follows it (5.3, rev148a M1, rev148b M-2) |
| X12 | `spec/exit.md` 4.4, the placement of E | Placement covers `host_spare_by` after `E_wd` | The cut needs (L + 1)·A + B before `E_wd` for its window (5.3) | No change to the placement: the window moves earlier instead. Stated in E-8. PR 4 |

### 12.2 New and changed text

| Document | Change |
|---|---|
| `docs/LOBBY.md` | The **day's lobby**: start at the window's close; reserved seats for the host's dying members; check-in; who is eligible (5.2); below the minimum (5.2); the window defined by the host's clock with height bounds (5.1) |
| `spec/terms.md` | New even adjustable types: `active_blocks`, `dying_blocks`, `rotation_window_start`, `rotation_window_length`, the window's height bounds, `move_fee_sat`, `close_rebate_sat` (optional); `successor_of` [from `MULTI-FACTORY.md` 3.4] |
| `spec/messages.md` | `window_open` (host → member, signed: `window_id`, terms digest, the window's clock times and height bounds); `window_checkin` (member → host: `checkin_no`, its seat keys, the rungs it is rotating out of, intent: carry, pay across, leave, or co-sign only; the pre-shared slots per key and tier, each signed); `window_status`. Purpose 5's `round_propose` fields: the dying rung, the cut, the slot map, carried balances per channel, the split of the day's transactions. Records in the session family and kinds 448 to 511 [V: `PROTOCOL.md` 8.1] |
| `spec/signing-round.md` | Purpose 5 tiers (8.4); X8; X9; 8.5's per-member rule; fault table: a member that signs one slot twice is equivocation, provable as today |
| `spec/safety-rule.md` | Purpose 5 checks, the seven of 5.3 (exact departing balance; tier 1 held; carried balance exact; carried balance fits Y's capacity and P(r); no foreign script, no reused key; Y's output; the 10,000 vB bound); co-sign-only only after a settled move (5.3); the cut never publishes a leaf kickoff (7.2); X3, X6, X7 |
| `spec/exit.md` | E-2: dates by `move_by(m)` and the two levels; E-3: the combined transaction on any rotation day, its size bound, its timing and the E + 1 deadline; **new E-8, partial close** (7.2); open point 11 restated (7.3); open point 12 answered by E-8; X1, X2, X4, X5, X12 |
| `spec/journal.md` | X10; and `rotation_intent` (path, rungs); `carry` (old balance, move fee, carried balance, saved before tier 2); `move` (Lightning path: payment hashes, state); `auto_renew` (the confirmation, saved before first use); `close_duty` (a rung still to co-sign) |
| `spec/local-api.md` | Factory dates: `should_migrate_from`, `must_migrate_from`, `renewed_until`, `next_window` (clock estimate and height bounds). Attention items: `renewal_window_open` (info), `renewal_last_chance` (act_now), `left_behind` (important, never `at_risk`; both amounts), `host_not_rotating` (important), `renewal_refused_fit` (info; includes "does not fit Y's capacity" and "balance below the move fee"). Settings: `auto_renew` per host, `prefer_lightning_path`. Host: `GET /api/v1/host/ladder` (rungs, their days, attendance, absent signers, cut cost, overlap capital) |
| `spec/PROTOCOL.md` | Registry: purpose 5 moves from Reserved to Specified; the window messages' kinds |
| `docs/THREAT-MODEL.md` | Section 11's rows |
| Later, `channel.md` | Opening states with a carried balance (needed by close-into-next) [V: `signing-round.md` 14.2] |

---

## 13. End-to-end tests

All on **regtest, multi-process**: one host program, at least four member programs, each its own process with its own data folder, and Bitcoin Core on regtest (`GZ_BITCOIN_BIN`). Short terms: a "day" of 20 blocks, active 4 days, dying 2 days, so a rung's active and dying periods take about 6 days (120 blocks). Its E then comes the placement later (178 to 190 blocks on the signet constants of `spec/exit.md` 4.4, about 9 more 20-block days), so tests that wait for E (R5, R6, R7, R8, R16) mine those blocks too. Every test asserts outcomes (amounts to the satoshi, txids, who can spend), not only that a defence fired; "the payout amount" below means the exact value `spec/exit.md` 3.1 gives (the output's value less the payout's fee and anchor), computed by the test from the signed proposal. A crash variant of each kills one process at every journal save and checks the same outcomes after restart.

| # | Test | Asserts |
|---|---|---|
| R1 | **Zero-balance ladder**, INTERIM factories (before design 2): three consecutive days, every member present | Exactly one transaction per day spends a dying rung's funding output; its output 0 is the new rung's funding (same txid as in tier 1); the host's change equals funding − new funding − fee − anchor exactly; fee rate is 0.1 sat/vB; the window closed B + A blocks before the first H_leaf (5.3, INTERIM) |
| R2 | **Key freshness across rotations** (honest host) | Across 3 rotations no seat key, contribution key or payout script repeats for any member; no output of any combined transaction pays a member's value to a script the member did not derive |
| R2a | **Adversarial: the host routes a member's value to its change** (row 148) | A proposal whose combined transaction omits a carried member's balance from Y and adds it to the host's change is refused (reason 9) by that member; no tier-2 partial signature is released (exposed set unchanged); X's funding output is unspent; the member's X balance is unchanged to the satoshi |
| R2b | **Adversarial: a reused key** (row 148) | A proposal naming the member's X seat key, X contribution key or X payout script in Y is refused; nothing released; the member's later carry (honest attempt) succeeds with fresh keys |
| R2c | **Adversarial: a fee share from a departing output** | A departing output one satoshi below the balance is refused; nothing released; with the honest proposal the departing output equals the balance exactly and the host's change pays the whole fee |
| R2d | **Adversarial: carried balance above Y's capacity** | X balance 90,000, Y `channel_sat` 80,000: the proposal is refused (reason 9); nothing released; nothing moves; the member's X balance is 90,000 |
| R2e | **Adversarial: a stale partial close completed after the root kickoff** (rev148a H1, R9b) | Partial transaction A over {o1, o2} stale (a sockpuppet under o1 withholds); the host publishes the root kickoff; member m under o2 stays paused (no payment accepted); the host completes A with the sockpuppet's signature; m's X balance never changed after the snapshot b, and m's opening balance in Y equals b − `move_fee_sat` exactly |
| R2f | **Adversarial: co-sign-only with an unsettled move** | A zero-balance member whose Lightning move has an HTLC in flight in X refuses to co-sign X's close; after the HTLC is fulfilled and the destination is live it co-signs; its totals equal its start less the frozen fee exactly |
| R2g | **Adversarial: an oversized tier-2 transaction** | A combined transaction of 10,001 vB (a vector at the bound) is refused by every member; one of 10,000 vB is accepted; the host's split into two transactions each under the bound confirms both |
| R2h | **Adversarial: a cut that publishes a leaf kickoff** | Refused (reason 9) by every member under it; nothing released |
| R3 | **Close-into-next with balances** (design 2) | Member balance 40,000 in X becomes exactly 40,000 − `move_fee_sat` in Y's commitment 0, held by the member before tier 2; X's funding spent by the combined transaction (txid asserted); Y's payout for the member at E would pay exactly the payout amount |
| R4 | **Lightning path** | Member pays 40,000 across; its total equals its start less the frozen fee exactly; X balance 0; killing the member mid-payment loses nothing and pays nothing twice |
| R5 | **Absent member, partial close** | One member offline throughout; the cut publishes exactly the kickoffs above it (txids asserted); the others' outputs spent by the partial combined transaction; at E + 1 the absent member's payout confirms paying exactly the payout amount to its own payout script; the host holds no key that can spend it (script inspected) |
| R6 | **Absent member pushed out** (H6) | Host pushes it out from `host_spare_by`; the member's output on the host's commitment equals its balance exactly, to the member's key; no payout for that leaf confirms |
| R7 | **The host stops the ladder** | No window opens; every member reaches `left_behind`; at E each member's payout confirms with exactly its payout amount; no member signed anything after the last window |
| R8 | **The host censors one member** | Member checks in every window and is never proposed; its health becomes `refusing`; at E it is paid exactly its payout amount; every other member renews with its balance less the move fee exactly |
| R9 | **Stale tier 2, full close** | Host killed after collecting part of tier 2; members stay paused; retry with a new combined transaction sharing an input with the stale one; exactly one spend of X's funding confirms (txid asserted); each member's balance under it equals its snapshot less the move fee (if carried) exactly |
| R10 | **Pre-shared nonces** | A member restarted after check-in answers `round_abort` for its old slots; a proposal mapping two items to one slot, a slot to another key's item, or a slot of an earlier `checkin_no` is refused; across all logs, no two partial signatures by one key share a nonce |
| R11 | **Host deterministic last signer** | Host killed after collecting nonces; on restart its partial signatures are byte-identical and the attempt completes without a new attempt (if 8.3 is adopted) |
| R12 | **Move fee** | Fee above the frozen `move_fee_sat` refused (carried and payment); at the value accepted, amounts exact; above the member's `max_move_fee_sat` auto-renew does not check in; a balance at most the fee does not check in |
| R13 | **In-flight payment at check-in** | A member with an HTLC in flight in X does not check in for carrying until it resolves; then carries the resolved balance less the fee exactly |
| R14 | **Dates and levels** | `should_migrate_from`, `must_migrate_from`, `renewed_until` equal the formulas; attention items appear at those heights; "must" never starts an exit |
| R15 | **Full day, many rungs** | 3 rungs dying at once, 12 members, one member absent: every member's final total equals its start less agreed fees exactly; one partial and two full closes on chain, each under 10,000 vB |
| R16 | **A present member whose sibling is absent** (rev148b M-3) | Member m present, its sibling under the same interior kickoff absent: the cut publishes the kickoff above them and spends m's own output; m's opening balance in Y equals its X balance less the move fee exactly; at E the sibling's payout pays it exactly its payout amount; no Lightning payment was needed |
| R17 | **Retry on the next day** | Member absent on rotation day 1, present on day 2: carried on day 2 from the outputs left uncut on day 1, balance exact |

Signet runs follow at milestones, logged in `FUNDS.md`, with every coin recovered.

---

## 14. Ordered PR plan

| # | PR | Depends on | Tests |
|---|---|---|---|
| 1 | **This note**, two reviews | — | — |
| 2 | Spec: `terms.md`, `LOBBY.md`, `messages.md`, `PROTOCOL.md` registry (windows, check-in, purpose 5 encoding) | 1 | vectors |
| 3 | Spec: `signing-round.md` (purpose 5, pre-shared nonces, host last signer) and `safety-rule.md` purpose 5 checks; amendments X3, X6, X7, X8, X9 (12.1). Re-read BIP 327 first-hand; decide 8.3 on whether the library supports it | 1 | vectors, including the 10,000 vB bound; simulator |
| 4 | Spec: `exit.md` (E-2, E-3, E-8, 8.6), `journal.md`, `local-api.md`; amendments X1 (with the owner's answer to D17), X2, X4, X5, X10, X12 (12.1) | 1 | X-vectors for the dates and the window timing |
| 5 | Code: the host's ladder scheduler and the zero-balance combined transaction on INTERIM factories | 2, 3, 4 | R1, R2, R2b, R2g |
| 6 | Code: pre-shared nonces in the round engine; host deterministic signer if adopted | 3 | R10, R11; valgrind; mutants |
| 7 | Code: the member's migration engine, dates, attention items, reminders | 4, 5 | R14 |
| 8 | Code: the Lightning path (needs Slice 2 payments and the design-2 re-import) | Slice 2, 7 | R4, R12, R13, R2f |
| 9 | Code: close-into-next with carried balances (needs the channel engine's opening states) | `channel.md`, 8 | R3, R9, R2a, R2c, R2d |
| 10 | Code: partial close, censorship and stopped-ladder handling | 9 | R5 to R8, R15 to R17, R2e, R2h |
| 11 | Signet run at the milestone | 10 | logged in `FUNDS.md` |

PRs 2 to 7 can start alongside Slice 2. 8 to 10 need payments and balances, so they follow Slice 2 and the design-2 re-import [V: `spec/exit.md` 1.2: no balance in an INTERIM factory].

---

## 15. Design decisions

- **D1** `[OPTIONS] When to build the ladder — designer: core to SuperScalar (1143/1, 1242/1); MULTI-FACTORY.md: 1.1.0 — options: (a) 1.1.0; (b) alongside Slice 2 (row 137, tentative) — choice: (b) as instructed, but staged: the zero-balance mechanics, specs and member engine now (PRs 2 to 7), the balance paths after Slice 2 and the design-2 re-import, because a balance needs design 2 — revisit if the owner's final answer is (a).` (History: option (a)'s "1.1.0" is superseded; there is no 1.1, and renewal comes third in the owner's build order of 2026-12-17.)
- **D2** `[CRITICAL] Upstream's rotation pays members to the host and reuses keys (row 148) — upstream operator guide — options: import, import behind a switch, never — choice: never; the member's wallet refuses any such proposal by its own rebuild and owed check, tested by the adversarial tests R2a and R2b (a host that proposes it, refused with nothing released) as well as R2 — revisit only if upstream rewrites rotation and it passes our signing checks.`
- **D3** `[DEVIATION] No assisted exit by key handover — designer: 1143/26 offers a PTLC swap of the client's tree key — options: adopt; never — choice: never (exit.md 1.1); consequence: a dying rung needs every signer at once, or a partial close (section 7) — revisit if a key-handover design is shown to leave the member nothing to lose and the owner asks.`
- **D4** `[OPTIONS] When a dying rung is closed and members carried — designer: "another chance on the succeeding day"; the LSP claims the UTXO once all clients have left — options: (a) only on its last day; (b) a full close any day all its signers come, a partial close only on the last day; (c) on every rotation day, a full close if all came, else a cut that carries every present member — choice: (c), so each member has the designer's D chances and no member depends on another's attendance (rev148b M-3; 4.2, 6.4, 7.2 now agree) — revisit after R15 to R17 measure the host's cost of cutting early.`
- **D5** `[OPTIONS] The absent member — designer: the LSP must push it out and pay (1143/26) — options: (a) payout at E only; (b) host pushes out (H6); (c) the host chooses per member by cost — choice: (c); the member is guaranteed at least design 2's payout at E either way — revisit if the owner wants a fixed host policy.`
- **D6** `[DEVIATION] Pre-shared nonces — signing-round.md 11 keeps nonces at the ready check off — options: keep off (two exchanges at a fixed time); pre-share under a window identifier, in memory only — choice: pre-share, with the window identifier, per-slot S1 and S2, erase on use — revisit if a review finds a binding gap or BIP 327's text forbids the use.`
- **D7** `[DEVIATION] The host as BIP 327's deterministic last signer — signing-round.md 17 item 8: not adopted — options: keep random host nonces; adopt for the host only — choice: adopt for the host only, conditional on library support or a reviewed implementation; until then random nonces — revisit at PR 3.`
- **D8** `[OPTIONS] Windows rather than meetings — designer: clients come online "on the specific times" — options: an instant; a daily window with signing at its close — choice: a daily window, length a frozen term (default 2 hours), start at its close regardless of the target — revisit after phone testing.`
- **D9** `[OPTIONS] Fee cadence (row 149) — designer: a fee at each move, monthly — options: per-move flat fee; per-payment only; both — choice: both: a frozen move_fee_sat per move under the member's max_move_fee_sat, plus the 1.0.0 per-payment fee; taken from the carried balance or the payment, never from a payout — revisit with the owner's fee decision.`
- **D10** `[UNCLEAR] The zero-balance member who skips the close (free seat; exit.md open points 7 and 11) — designer (1242/1): the LSP is "obligated to publish and pay for" a drained client's exit; avoidable by key handover or by cooperative signing with persistently retained nonces — options: key handover (never, D3); cooperative signing with stored secret nonces (refused: the designer's own reuse warning, and signing-round.md 8); a deterministic member nonce (new cryptography, unreviewed); close duty on later rotation days plus an optional rebate; proof of coin at join — choice: close duty by default plus an optional rebate; the host carries the rest — revisit if a reviewed nonce scheme for a fixed release transaction appears, when the proof-of-coin step lands, or with a covenant.`
- **D11** `[DEVIATION] The member's default path — designer: clients "join one of the ... factories built on the ... days of the dying period, and transfer their funds to a new channel inside the new factory", each client's move independent of the others — options: Lightning payment on the first day; carry by the combined transaction on the first day — choice: carry (close-into-next) on the first rotation day the app is open, with a cut so no other member's absence blocks it; the Lightning path only on request or where move_by allows. It departs from the designer in mechanism, not in outcome: the member still moves on any of the D days, alone — revisit after R15 to R17, or if the Lightning path fits the mainnet constants.`
- **D12** `[DEVIATION] The Lightning path at mainnet constants — designer: transfer funds to the new factory during the dying period; MULTI-FACTORY.md 4.1: a one-hop move does not fit before a 432-block wind-down at the example mainnet constants — options: smaller margins; a longer dying period; E placed later by the route allowance; close-into-next as the main path — choice: close-into-next on every rotation day (D4, D11) keeps the D chances with no route timelock; the Lightning path is used only where move_by allows — revisit when the mainnet constants are set, or if E's placement is extended by the route allowance.`
- **D13** `[OPTIONS] Notifications — designer: phone push — options: in-app and desktop now; push later — choice: in-app and desktop now; push with the mobile app, after weighing what a push through the host reveals — revisit with the mobile app.`
- **D14** `[OPTIONS] A stale tier 2 — options: un-pause when X's funding is spent; un-pause only when every stale tier-2 transaction is Dead (one of its own inputs spent by a different buried transaction); leave alone — choice: the second (rev148a H1); wait by default, with the payouts at E as the end; publishing the kickoff that spends the stale input offered as the person's choice, at its own fee; exit.md 6.1 amended (X2) — revisit after R9 and R2e.`
- **D15** `[UNCLEAR] Day length and window time — options: a height range; the host's clock with height bounds — choice: the host's clock (checked against median time past) with height bounds for safety; the app shows the clock window as an estimate; regtest days of 20 blocks — revisit at the signet milestone (rev148b L-6).`
- **D16** `[OPTIONS] Who pays the combined transaction's fee for departing members — designer: the LSP pays its on-chain costs (1143/26, 1242/1); exit.md 5.1: the host pays a rotation close — options: a fee share from each departing output; the host pays all — choice: the host pays all; a departing output is exactly the balance, and leaving is not a move, so no move fee either (rev148a M1, rev148b M-2) — revisit only on an owner decision that leaving is charged.`
- **D17** `[DEVIATION] Building rotation with exit.md open point 11 unsolved — exit.md E-2 step 4: open point 11 "MUST be settled before rotation is built, not with it" — options: settle it first (key handover, refused; stored nonces, refused; a new deterministic-nonce scheme, unreviewed); build with it open, with close-into-next as the main path so no zero-balance member is normally left in a dying rung — choice: the second, amending the MUST (X1); the host carries the residual cost of zero-balance members who skip the close — revisit with the owner's answer; this is the owner's to accept.`
- **D18** `[OPTIONS] The TRUC size of the day's transaction — BIP 431: 10,000 vB — options: no bound (fails after signing); the host splits and the member refuses oversized ones — choice: the second (rev148b M-1) — revisit if the day's transaction moves to version 2, which would lose TRUC's pinning bounds.`

---

## 16. Questions for the reviewers

Draft 1's five questions were answered by both reviews (rev148a, rev148b): the cut is safe for members under an uncut output; the slot scheme needed a key and a check-in number in its binding (now in 8.2); deterministic host signing is consistent with the evidence; waiting is enough once the pause is keyed to the stale transaction's own inputs (now 8.6); the rebate is the host's money, limited to once per seat per rung. New questions:

1. Does the per-member rule of 8.5 (every two non-Dead tier-2 transactions share an input) hold for every sequence of cuts a host can propose, including a cut that goes deeper on a later day?
2. Is "the host MUST cut deep enough to carry every present member" (7.2) enforceable, or only observable by the member as T-1 censorship?
3. Is the split rule of 5.3 complete when a full close's single input cannot be split?

---

## 17. Sources

**The designer, first-hand, 2026-12-07:** delvingbitcoin.org/raw/1143/1 (SuperScalar), /raw/1143/16 (wide leaves, pseudo-Spilman), /raw/1143/26 (inversion of timelock default), /raw/1242/1 (laddered factories with pseudo-Spilman leaves; read in full, including the Laddering section and the Inversion of Timeout Default section). /1242/2 and /1143/3 through the 2026-12-06 research notes (rss), which read them first-hand.

**This repository** (`main`, 2026-12-07): `docs/MULTI-FACTORY.md`, `docs/DESIGN.md` 7 ("At wind-down a member pays their balance into the next factory over Lightning, or co-signs a close that funds the next factory directly"), `docs/AWAY.md`, `docs/LOBBY.md`, `docs/KNOWLEDGE-BASE.md`, `docs/SLICES.md`, `docs/ux/decisions.md`, `spec/exit.md`, `spec/signing-round.md`, `spec/safety-rule.md`, `spec/messages.md`, `spec/PROTOCOL.md`, `spec/local-api.md`, `spec/journal.md`.

**Research notes** (private, 2026-12-06): rss (SuperScalar's own user experience: laddering, migration), rark (Ark wallets' expiry renewal), the corrections list for the docs build, and the decision register rows 132, 134 and 137.

**Evidence only:** superscalar.win (saved copy, 2026-12-06); upstream SuperScalar at `50f7fa13` (`ladder.h`, `docs/lsp-operator-guide.md`, `docs/rotation-ceremony.md`, `docs/trustless-offline-tolerant-rollover-plan.md`), as quoted in the notes; Arkade, bark and Wavelength documentation, as quoted in the rark notes.
