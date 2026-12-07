# Laddering: the host's daily rotation and the member's automatic migration

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design note, draft 1, 2026-12-07. For two reviews before any code. Nothing here is in force until reviewed and accepted.

**What this is.** The owner's tentative decision (register row 137, option b) pulls two things forward from 1.1.0 to sit alongside Slice 2: **host auto-rotation** (the host runs a ladder of factories and forms one a day) and **member auto-migration** (the member's app moves its balance from a dying factory into a new one without the person having to act). `docs/MULTI-FACTORY.md` (draft 1, 2026-11-12, unreviewed) planned both for 1.1.0, together with many hosts, standing rules and cross-host moves. This note takes only the same-host ladder out of it, makes it concrete, and settles what that plan left open for it: the combined close-and-fund transaction, a dying factory with members who never come back, the signing ceremony, and the fee. Cross-host moves, standing rules, caps and spread stay in `MULTI-FACTORY.md` for 1.1.0.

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
- **One on-chain transaction a day, when everyone comes.** If every signer of the closing rung checked in, one transaction spends the closing rung's funding output and creates the new rung's funding output, carrying the balances of the closing rung's members as opening balances in their new channels, with outputs for members leaving to the chain and the host's change [P; S: 1143/1, "Ideally, there would be a single 1-input 1-output transaction per day"].
- **Two ways for a member to move.** The **Lightning path**: join any day's factory with a zero balance and pay the old balance across through the host (`spec/exit.md` E-2). The **close-into-next path**: be carried by the combined transaction (E-3). The app picks the close-into-next path when the member's old factory is closing that day, and the Lightning path otherwise [P].
- **A member who never shows up loses nothing.** Design 2 pays it at least its capacity at E. The host may instead push it out earlier, at the host's cost, which pays its real balance (H6) [V: `spec/exit.md` E-4, H6]. If a closing rung has absent signers, the host publishes just enough of its tree to separate them, closes the rest together, and leaves the absent members' outputs to their payouts [P].
- **The signing ceremony is a window, not a meeting.** Members pre-share their MuSig2 nonces at check-in and keep the secrets in memory only. The host signs last, as BIP 327's stateless deterministic signer, so it keeps no secret nonce. After the window closes, each member needs only one more exchange per tier [P].
- **The fee is charged at each move.** The designer ties the monthly fee to the move [S: 1242/1, "a convenient cadence for charging fees"]. Each move pays a flat `move_fee_sat` frozen in the new factory's terms, under a ceiling the member set. It is taken from the carried balance or from the payment across, never from a payout [P].
- **The host never holds a member's key**, never reuses one, and nothing moves without the member's own signature or payment [P; row 148].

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
| `E(X)` | End height. Placed at least `host_spare_by` after `E_wd` [V: `spec/exit.md` 4.4, decision of 2026-11-17] | `E_wd` + placement |
| `host_spare_by(m)`, `host_force_by(m)` | The host's dates for each member m (H6) [V: `spec/exit.md` 4.4] | from the constants |
| `move_by(m)` | Last start of a Lightning move out of X: `host_spare_by(m)` − route allowance [V: `spec/exit.md` 4.4] | |

The lengths are terms. Upstream's defaults are 4,320 active and 432 dying blocks [E: `ladder.h`, identical in Gazpacho's import]. Regtest and signet runs use short terms (a "day" of a few dozen blocks) so that a whole ladder turns over within one run [P].

### 4.2 The days of a dying period

With a dying period of D days, X has D **rotation days**. Days 1 to D − 1 are **move days**; day D is X's **closing day**. Every day is a move day for some rungs and the closing day of exactly one rung.

### 4.3 The member's two levels [P]

The rss and rark notes found the same pattern in Ark wallets: bark's `should_refresh` and `must_refresh` [E: rark S8, S9]. Gazpacho uses two levels per factory:

| Level | From | Until | What it means |
|---|---|---|---|
| **Should migrate** | `E_life(X)`, the first window of the dying period | the start of the last window in which a migration can still finish | The app migrates the next time it is open in a window. Reminders are gentle |
| **Must migrate** | the start of the last such window | the close of that window | The last chance to move without being left behind. Reminders are urgent |
| **Left behind** | after it | E and after | Nothing to do for safety. The member is paid at least its capacity at E, or pushed out earlier by the host with its real balance (E-4). The app says so plainly |

"The last window in which a migration can still finish" is the later of: X's closing-day window (close-into-next), and the last window whose factory is buried and paid into before `move_by(m)` (Lightning path).

**"Must migrate" never starts an on-chain exit.** Under design 2 the wallet "MUST NOT start an exit merely because E is near" [V: `spec/exit.md` 4.4]. Missing every window costs the member time, not money.

### 4.4 "Renewed until"

The person sees one date per balance [P]:

- **"Renewed until 6 January"**: the `E_life` of the factory that now holds the balance. Until then nothing needs the person.
- **"Next renewal: 6 to 9 January, best 6 January 18:00 to 20:00"**: the dying period, with the first window in the person's time zone.
- **"If you miss it: you are still paid at least 100,000 sats around 12 January, without doing anything"**: the capacity and E's estimated date. For a factory without payouts (INTERIM), this line is replaced by the INTERIM exit date, and INTERIM factories hold no balance anyway [V: `spec/exit.md` 1.2].

This follows the designer's banking model: an account that is renewed each month, with the account limit next to the balance [S, notes: 1242/2, rss C8, C9]. It also avoids two habits the rark notes flagged: block heights shown to people, and a balance at risk shown as zero [E: rark 4.2 items 1 and 2].

---

## 5. The host's rotation

### 5.1 Cadence

- **One rotation window a day**, at a time of day the host sets in its terms (`rotation_window_start`, `rotation_window_length`; default length 2 hours) [P]. Heights decide; the clock time is shown for people. The window repeats every 144 blocks on mainnet, or every term "day" on test chains.
- **One new rung a day.** That day's factory is formed at the window's close. A host may also fund a second rung on a busy day, when more members check in than one factory takes (the size cap: 230 members with a distribution transaction [V: `spec/exit.md` 3.1]; about 128 until the import's defects are fixed [V: `signing-round.md` 11]). The second rung's funding is another output of the same combined transaction [P].
- **The ladder's length** follows from the terms: about (active + dying) / day rungs alive at once, 33 at 30 + 3 [S].

### 5.2 Who is in a day's factory

At the window's close the host takes every member that checked in during the window, is still connected, and is ready (its conditions hold against the day's terms) [V: `LOBBY.md` "Only members whose software is connected and ready count"]:

1. members of the **closing rung**: moving by the close-into-next path, or leaving to the chain (a departing output), or, with a zero balance already moved, co-signing the close only;
2. members of rungs on a **move day**: joining with a zero balance, then paying across (the Lightning path);
3. **new members**, joining with a zero balance [S: 1242/1, "New users should be able to start out with 0 Bitcoins"].

Members of active rungs, not yet dying, are not offered a seat by default. That keeps one balance in one rung and the ladder even. A member may still join a day's lobby as any new member does [P].

**The day's lobby** is an ordinary lobby [V: `LOBBY.md`] with three additions [P]:

- **Its start is the window's close.** A target reached early does not start it, so that a member who comes late in the window is not left out. The minimum still applies.
- **Seats for the host's own dying members are reserved** up to the cap, as standing invitations [V: `MULTI-FACTORY.md` 6.1 item 2]. The listing shows `successor_of` [V: `MULTI-FACTORY.md` 3.4].
- **Below the minimum**, the host funds no rung that day. Members who came to move are told "no factory today, try tomorrow". On a closing day with no rung, nobody can be carried: the closing rung closes only if every member still holding a balance in it chose to leave to the chain (departing outputs) or has a zero balance; otherwise it is left as it is, and its members are left behind (7.1).

### 5.3 The combined close-and-fund transaction

**When every signer of the closing rung X checked in** [P]:

```
inputs:   0  X's funding output                (key path: every signer of X, host first)
          1… optional host coins                (if the day's rungs need more than X returns)
outputs:  0  the new rung Y's funding output    (key path: every signer of Y)
          1… further rungs funded that day      (optional)
          …  departing outputs: one per member of X leaving to the chain,
             its balance less its share of the fee, to its own payout script
          …  the host's change                  (to the host's wallet)
          last  P2A anchor, 240 sat
fee:      at least the tree fee rate (default 0.1 sat/vB), paid by the host
lock time 0; version 3; input nSequence 1
```

- **Members of X moving to Y** are not outputs of this transaction. Their balances become their opening balances in Y's channels, less the move fee (section 9). Y's tree, its payouts and each channel's commitment 0, with the carried balance, are signed **before** the combined transaction (tier 1) [V: `signing-round.md` 5, rotation tiers].
- **Members of X with a zero balance** (moved earlier by the Lightning path) sign it too. They lose nothing: the safety rule passes for an owed amount of zero [V: `spec/safety-rule.md` 5]. They give up X's capacity payout at E, which they were not owed. Honest wallets co-sign a close that passes the safety rule, as in the friendly close [V: `spec/exit.md` E-1, design 2 note].
- **The host's share** is everything else: the host's capital in X (channel capacity not owed to members, spare liquidity, the payout reserves) [V: `spec/exit.md` 5.9].
- **What each member checks before signing**: that it rebuilt this transaction itself; its own departing output, if any, pays its own payout script exactly its balance less its stated share of the fee; it holds Y's tier-1 results fully signed and verified; its carried balance in Y's commitment 0 equals its balance in X less the frozen move fee; no output pays its value to a script it did not derive; Y's funding output is output 0's script and amount. These are C2, C3, C7 and C13 of the safety rule applied to purpose 5 [V: `spec/safety-rule.md`; P for the exact list].
- **Payments in X stop** from the moment the member snapshots its balance for the proposal until the combined transaction is buried, or the attempt is dead (section 8.6) [V: `spec/safety-rule.md` C13; S, notes: 1242/2 in-flight rule]. A member with a payment in flight in X does not check in for carrying until it has resolved.
- **The host broadcasts** after tier 2 completes and bumps through the anchor if needed [V: `spec/exit.md` 5.1, "Friendly close, rotation close": the host pays].

**The window must leave room to confirm.** The closing day's window ends at least B + A blocks before `E_wd(X)`. The placement of E puts every `host_spare_by(m)` at or after `E_wd(X)` [V: `spec/exit.md` 4.4], so the combined transaction is buried before the host could start pushing anyone out [P].

**When some signer of X did not check in**, there is no key-path spend of X's funding output. Section 7 gives the partial close. The day's rung Y is then funded by a combined transaction whose inputs are the outputs the partial close frees, or the host's own coins.

**Cost.** At 0.1 sat/vB, a funding of about 154 vB costs about 15 sat [E: rss C75; I: our arithmetic]. One such transaction a day for the whole ladder.

### 5.4 Capital

The host funds Y before X's capital returns only on move days. On a closing day with full attendance, X's capital funds Y directly, which is the designer's model [S: "The LSP funds the new mechanism from the mechanism that expires today"]. The host's extra capital is the dying period's overlap: about D rungs' worth, D = 3 [S: "The longer the dying period, the more extra funds the LSP has to dedicate"]. The host's ladder page shows it [V: `MULTI-FACTORY.md` 6.3].

---

## 6. Member auto-migration

### 6.1 When the app opens in a window

Whenever the app is running and unlocked inside a rotation window, for each factory at **should** or **must** level [P]:

1. **Fit.** It fetches the day's terms from the host and runs the fit check against the member's conditions, whole range [V: `local-api.md` conditions; `MULTI-FACTORY.md` 5.3]. Moving is allowed by the **auto-renew** setting (below). If the day's terms do not fit, it does not check in, and tells the person why ("today's factory has a move fee of 900 sats; your ceiling is 500").
2. **Path.** Close-into-next if this is the factory's closing day, otherwise the Lightning path (6.4).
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
| Must level, its start | same, marked urgent | "Last chance to renew: today until 20:00. If you miss it, you are still paid at least 100,000 sats around 12 January." |
| Left behind | in-app | "Not renewed. Nothing to do: you will be paid at least 100,000 sats around 12 January, or earlier by the host." |
| Done | in-app, Activity | "Renewed until 5 February. Fee 300 sats." |

Phone push (the designer's notification mechanism, LSPS5-style webhooks [S, notes: 1242/2, rss C15]) needs a mobile app and a wake-up service. It stays later, with AWAY.md's channels [V: `docs/AWAY.md`]. A push through the host would also tell the host when the device wakes; that is weighed when it is designed.

### 6.4 The two paths

| | Lightning path (E-2) | Close-into-next path (E-3) |
|---|---|---|
| When | any rotation day before `move_by(m)`, into a rung that is already live or formed that day | the closing day of the member's factory |
| What the member signs | the new rung's tree (as any new member), then a payment | the new rung's tree with its carried opening state (tier 1), then the combined transaction (tier 2) |
| Needs | Slice 2 payments; the new rung buried; room to receive | every signer of the old rung present, or a partial close covering the member's subtree (section 7); opening channel states with a balance (`signing-round.md` 14.2) |
| On chain for the member | nothing | nothing; the day's one transaction |
| Route timelock | yes: `move_by` must leave the route's CLTV allowance [V: `MULTI-FACTORY.md` 4.1]. At the example mainnet constants a one-hop move does not fit before a 432-block wind-down; this is open there | none |
| Fee | the move fee, inside the payment | the move fee, from the carried balance |
| If it fails | the payment fails back; retry or stay | nothing moves; retry the next day or take the Lightning path |
| Leaves the member with | a zero-balance channel in the old rung, whose close still needs its signature | nothing in the old rung |

**The app's choice** [P]: on the closing day, close-into-next. On a move day, the Lightning path, unless the person chose "wait for the closing day" (cheaper for the host and needs one ceremony, but leaves no retry day). At the must level, whichever can still finish.

**After a Lightning move**, the member has a zero balance in the old rung but is still one of its signers. The app checks in on the old rung's closing day, at low priority, to co-sign its close. Missing it costs the member nothing; it costs the host a push-out or the capacity payout (section 7.3).

---

## 7. Partial cooperation: members who do not come

### 7.1 What the absent member gets

**At least design 2's payout at E**: its full channel capacity to its own payout script, with nothing to sign and no fee beyond what the host prepaid [V: `spec/exit.md` 0, E-4, E-6, E-7]. Its balance never exceeds its capacity in 1.0.0 [V: `spec/exit.md` 0, CH-14]. The host may instead push it out before E (H6), paying its real balance on the host's co-signed commitment, at the host's cost [V: `spec/exit.md` 7.4, H6, H20]. Either way the member loses nothing and needs to do nothing except have its penalty file watched (the watch interval) [V: `spec/exit.md` 4.4].

### 7.2 Closing a rung with absent signers [P]

The funding output needs every signer, so a closing rung with one absent signer cannot be closed in one transaction. The designer foresaw this: the LSP "would need to publish the path to its output" [S: 1242/1]. Gazpacho's tree is advanceless: every interior output is the key-path MuSig2 of its signers, with a payout at E [V: `spec/exit.md` 3.1]. So a subtree whose members all came can still be spent together. Register row 134 already says this is buildable [V: register row 134].

On the closing day, after the window closes, the host computes a **cut**:

1. Start at the funding output. If every signer under an output came, the output is **closable**.
2. If not, the output's own pre-signed kickoff is published, and each child output is examined in turn.
3. Stop at outputs that hold only absent members, or where publishing one more level costs the host more than it would recover (the host's choice; section 7.3).

The rotation round then has, in tier 2, a **partial combined transaction**: its inputs are the closable outputs (each signed by its own signers and the host), its outputs as in 5.3. Members under a closable output are carried or leave as in 5.3. Outputs left uncut keep their payouts: members under them, absent or present, are paid at E or pushed out.

**Order on chain.** The published kickoffs are TRUC transactions with nSequence 1, one level per block [V: `spec/exit.md` 3.1]. A TRUC child may not have several unconfirmed parents, so the host broadcasts the partial combined transaction after the kickoffs it spends from have confirmed: a few blocks [I: to measure on regtest]. The day's rung Y, funded by it, goes live that much later. Members' tier-1 results are held before tier 2 starts, so the delay costs nobody safety.

**Who signs what.** A present member under an uncut output is not carried (its old output is not being spent). It is told "Your old factory could not be closed today because another member did not come. Moving your balance by payment instead." and takes the Lightning path into Y once Y is live, if `move_by` allows; otherwise it is left behind (7.1).

### 7.3 The host's cost, and the free seat

Each absent signer costs the host one of: the kickoffs that isolate it plus its push-out (H6), or the difference between capacity and balance plus the spare liquidity under it, at E (H20) [V: `spec/exit.md` H6, H20]. A zero-balance member who moved by payment and then skipped the close is the worst case: the host pays to push out a member owed nothing, or loses that member's whole capacity at E. This is the free-seat problem [V: `spec/exit.md` open point 7; `safety-rule.md` 14]. The designer accepts this cost for a client that disappears after draining: the LSP "is thus obligated to publish *and pay for*" its exit [S: 1242/1].

The designer offers two releases that avoid it [S: 1242/1]: **key handover**, which Gazpacho never does (section 3), and **cooperative signing**, in which each exiting client signs its share of a fixed transaction that sends each node's outputs to the LSP, so that once every client of a node has signed, the LSP holds a fully signed replacement for that node. That is exactly the release of `spec/exit.md` open point 11. Its obstacle is the one the designer names: with MuSig2 the client must keep the secret nonce of its share from the nonce exchange until it signs, possibly weeks, and a restored backup can then reuse it and leak the key. Gazpacho never stores a secret nonce [V: `signing-round.md` 8]. The designer's way out, a nonce derived by "hashing of the private key and the transaction data", is a deterministic nonce for a signer that is not last, which BIP 327 warns against [V: `signing-round.md` 8]; it would be new cryptography and needs its own design and review. So this note does not adopt either. It does what the designer allows "as a separate step after the client has drained its funds": the zero-balance member co-signs the close on the closing day. The app checks in for that by default (6.4), and the host may pay a **close rebate** for it (section 9). The rest of the cost is the host's. Recorded as D10.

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
- **Slots.** At check-in the member generates **k slots** of secret nonces: enough for its items in both tiers of up to `a` attempts, from the shape's upper bound on items per member (about 20 per tier at 512 members [V: `signing-round.md` 11]). It sends each public nonce with a signature by its contribution key over `TH("gazpacho/prenonce", window_id ‖ seat key ‖ slot index ‖ public nonce)`.
- **Inputs to the nonce function.** `secp256k1_musig_nonce_gen` with fresh randomness from the port as today, no message (it is unknown), and `extra_input32 = TH("gazpacho/prenonce-extra", window_id ‖ slot index)`. BIP 327 allows a nonce without the message; the misuse-resistance inputs are, in its words, defence in depth [V: `signing-round.md` 8].
- **Memory only.** Secret nonces are never written to disk, as today [V: `signing-round.md` 8]. The journal saves, before the public nonces are sent, a record that this seat pre-shared slots 0 to k − 1 under `window_id` (the new S1).
- **Use.** The proposal maps each of the member's items to one of its slots. The member refuses a proposal that maps two items to one slot, names a slot it never shared, names a `window_id` other than the current one, or names a slot it has already used to sign. A slot is consumed when the member produces a partial signature with it, and its secret is erased at once [V: rule S2, applied per slot].
- **Restart.** After a restart the secrets are gone. The member answers any proposal naming its slots of that window with `round_abort` for those items, as rule S2 does today. It may check in again in the same window with new slots under a new check-in.
- **End of window.** Every unconsumed slot is erased when the window's last round ends or the window closes.
- **Why this is safe.** MuSig2's two-nonce design is meant to allow nonces to be exchanged before the message is known [I: to be quoted from BIP 327 and the MuSig2 paper in the signing-round PR]. The member never signs twice with one slot because the secret is erased on first use and never stored. The designer's warning about reusing R after a restore (1242/1) cannot apply, because no secret nonce exists in any backup.

### 8.3 The host as BIP 327's stateless last signer

BIP 327 gives a signer that contributes its nonce last, after every other nonce is fixed, a deterministic way to make its nonce and partial signature from its secret key, the other signers' aggregate nonce and the message [I: BIP 327 `DeterministicSign`; to be re-read first-hand in the signing-round PR]. `signing-round.md` 17 item 8 recorded this and did not adopt it, to keep the rule "no secret nonce is ever reproducible", and because the host's crash then cost only an attempt [V].

This design adopts it **for the host only** [P]:

- In a rotation round the host is, by construction, the last signer: it proposes after every member's pre-shared nonce is fixed.
- The host keeps no secret nonce across messages. After a crash it recomputes the same nonce and the same partial signature from the same inputs, so a restart mid-attempt costs no attempt. That matters more now: a rotation attempt is bounded by a window, not by an open-ended budget.
- If any other signer's nonce changes, the aggregate changes and so does the host's nonce. The host's nonce is published in `round_all_nonces` with its signature, as today, so section 9's evidence is unchanged.
- **Members never use it.** A member is never last, and its nonces are pre-shared.
- **Open:** whether the pinned secp256k1-zkp exposes deterministic signing. If not, the host needs our own implementation over the library's primitives, which is a new piece of cryptographic code and needs its own review and vectors. Until it exists the host uses ordinary nonces and the cost is an attempt per host crash (D7).

### 8.4 The rotation round's tiers

| Tier | Items | Who signs |
|---|---|---|
| 1 | Y's tree transactions, Y's distribution transaction and payouts, each Y channel's commitment 0, with a carried balance where there is one (by the channel engine, under its own nonce rules [V: `signing-round.md` 14.2]) | every signer of Y |
| 2 | The combined transaction (5.3), or the partial combined transaction (7.2) | every signer of X under the spent outputs, and the host |

Tier 2's partial signatures are released only after the member holds tier 1's results fully signed and verified and its commitment 0 is stored [V: `signing-round.md` 5]. A member of Y who is not a member of X takes part in tier 1 only. Y's funding outpoint is output 0 of the tier-2 transaction; its members check that from the transaction's bytes in tier 1, before signing.

### 8.5 A new funding outpoint after any release

An attempt after one in which any partial signature was released uses a new funding transaction whose input 0 is the previous one's input 0 [V: `signing-round.md` 11; `safety-rule.md` H11]. In a rotation round, input 0 is X's funding output (or the first closable output), so the retry conflicts with the stale attempt, as H11 needs.

### 8.6 A stale tier 2

If the host gathered some tier-2 partial signatures and the attempt did not complete, the stale combined transaction could still be finished later, but only with every missing signature. A member who released its tier-2 signature therefore [P]:

- keeps X's channel **paused** (`signing_unfinished`) and its balance counted in flight between X and Y [V: `spec/safety-rule.md` 5, rotation rows];
- holds Y's tree fully (tier 1 is complete), so whichever spend of X's funding output confirms, it holds what it is owed: its carried balance in Y if the stale transaction confirms, its X channel otherwise;
- un-pauses X only when X's funding output is spent by something else: the retry, the partial close's kickoff, or a friendly close.

If the host never spends it, the member stays paused until E and is paid by design 2, or may publish X's root kickoff itself, at its own fee, as the person's choice. This is a liveness cost, not a loss (section 11, T-8).

---

## 9. The fee cadence

**The designer's model** (row 149): the move is where the fee is charged, "including charges for the transfer", "a convenient cadence for charging fees", "a fixed monthly subscription fee" [S: 1242/1]; "paying the monthly maintenance fee is actually moving" [S, notes: 1242/2]. Gazpacho's fee table already lists "Recurring, at each move to a new factory: agreed again at each move, like a joining fee; enforceable at each move" [V: `ux/decisions.md`, 2026-11-11].

**Proposed** [P]:

- **`move_fee_sat`**, a flat amount in the new rung's terms, frozen at signing [V: `MULTI-FACTORY.md` 3.4 proposes the type]. With a 30-day active period it is the monthly fee.
- **Collected** from the carried balance (close-into-next: the opening state is the X balance less the fee) or inside the payment across (Lightning path: the host's fee on that internal payment, bounded by the frozen fee). Never from a payout, never from capacity, never without the member's signature [V: `ux/decisions.md`, "a host cannot take any charge the member has not signed"].
- **The member's ceiling** is `max_move_fee_sat`, already reserved in the conditions [V: `local-api.md` conditions]. Above it, auto-renew does not check in.
- **A member with a balance below the move fee** pays only what it has, and is not refused. A new member pays the joining fee, if any, instead of the move fee.
- **The close rebate** (optional term `close_rebate_sat`): a host may pay a zero-balance member that co-signs the closing rung's close. It is paid in Y as an opening balance, or by payment. It answers part of D10.
- **The tree's on-chain fees** (the combined transaction, tree transactions, payouts) are the host's, from its share, at no less than the tree fee rate of 0.1 sat/vB [V: `spec/exit.md` 5.1, 5.9].
- **The per-payment fee** stays as decided for 1.0.0 [V: `ux/decisions.md` Q4, A]. The move fee is in addition, as the designer's "maintenance".

---

## 10. Trust analysis

| Question | Answer |
|---|---|
| Does the host ever hold a member's key? | **No.** Seat keys, contribution keys and payout keys are derived by the member's wallet. The host sees only public keys. There is no key handover (section 3) |
| Can the host move a member's balance without it? | **No.** The Lightning path is a payment the member makes. The close-into-next path is a transaction the member signs, checked by the safety rule. Every shared output is n-of-n MuSig2 with the member's key, and the member's payouts pay its own scripts [V: `spec/exit.md` 3.1] |
| Can the host keep a member's balance by refusing to rotate it? | No. Refusal leaves the member in X, paid at least capacity at E or pushed out with its balance [V: `spec/exit.md` E-4] |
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
| T-1 | **The host censors one member's migration**: accepts its check-in but leaves it out of every proposal, or refuses its check-in | The member cannot renew with this host | The app records each exclusion and sets host health to `refusing` after two windows. Fallbacks in order: another host's factory by a Lightning move (1.1.0); stay to E and be paid at least capacity. The host pays for its refusal (H20). Exclusion cannot be proven to others (silence is not provable [V: `LOBBY.md`]); it stays in local history |
| T-2 | **The host refuses to form the next factory** (stops the ladder) | No member can renew | Every member is left behind and paid by design 2 at E, or pushed out by the host at its own cost. Nothing is lost. The app says "your host has not opened a renewal window for 2 days" |
| T-3 | **The host forms a rung but never funds it** | Members signed a tree for an output that never exists | Nothing is at stake until funding is buried [V: `LOBBY.md`]. On the closing day the combined transaction is the funding; the stale-tier rule (8.6) keeps X paused until resolved |
| T-4 | **The host completes a stale combined transaction later** | Funds move at a time the host chooses | Every member holds Y fully before releasing tier 2 (8.4), so each holds what it is owed whichever spend confirms (8.6) |
| T-5 | **The host charges more than the frozen move fee** | Overcharge | Refused at signing (carried amount) or at payment (fee check) |
| T-6 | **The host pays a balance to itself or reuses keys** (row 148) | Theft | Refused by the member's own rebuild and the owed check (section 3) |
| T-7 | **Sockpuppets fill a day's rung**, or check in and never sign | Real members are left out or the round restarts | Standby seats, removal of non-signers, attempts in the window [V: `LOBBY.md`]; reserved seats for the host's own dying members. Sockpuppets in a closing rung are the host's own seats, so absence costs only the host |
| T-8 | **The host freezes X after a stale release** | The member's X channel is paused | Liveness only: payout at E, or the person publishes X's root kickoff at its own fee (8.6) |
| T-9 | **A member checks in and drops** | Attempt fails | Removed; rerun within the window with pre-shared nonces |
| T-10 | **Mass absence on a closing day** (an outage, a holiday) | Many kickoffs published; a fee event for the host | Partial cut chosen by cost (7.2); the host may leave whole subtrees to E. Members unaffected |
| T-11 | **A fee spike** | The combined transaction confirms slowly | The host bumps through the anchor; the window ends B + A blocks before `E_wd` (5.3). Members' tier-1 results are already held |
| T-12 | **A reorg drops the combined transaction** | Y's funding disappears briefly | Members treat Y as live only after burial (C11), and keep X watched until then |
| T-13 | **A restored backup re-uses a nonce** | Key leak (the designer's warning, 1242/1) | No secret nonce is ever stored, so none is restored |
| T-14 | **A copy of a running program** (machine snapshot) | Two copies could sign with one slot | Not defended in software, as today [V: `signing-round.md` 8]. Stated as a limit |
| T-15 | **On-chain linkage** | The combined transaction links X and Y and shows departing outputs | Accepted: both fundings are the host's; carried balances stay inside the tree; departing outputs pay fresh payout scripts per factory [V: decision 6] |
| T-16 | **A member's app is not open in any window** (a phone asleep) | Left behind | Reminders (6.3); payout at E; a companion device later [V: `MULTI-FACTORY.md` L4] |
| T-17 | **The host shortens windows to exclude a time zone** | Some members can never renew | The window's time is a frozen term of each rung; the member sees it before joining and can decline |

---

## 12. Specification changes

| Document | Change |
|---|---|
| `docs/LOBBY.md` | The **day's lobby**: start at the window's close; reserved seats for the host's dying members; check-in; who is eligible (5.2); below the minimum (5.2) |
| `spec/terms.md` | New even adjustable types: `active_blocks`, `dying_blocks`, `rotation_window_start`, `rotation_window_length`, `move_fee_sat`, `close_rebate_sat` (optional); `successor_of` [from `MULTI-FACTORY.md` 3.4] |
| `spec/messages.md` | `window_open` (host → member, signed: `window_id`, terms digest, the window's heights); `window_checkin` (member → host: seat key, the rungs it is rotating out of, intent: carry, pay across, leave, or co-sign only; the pre-shared nonce slots, each signed); `window_status`. Purpose 5's `round_propose` fields: the closing rung, the cut, the slot map, carried balances per channel. Records in the session family and kinds 448 to 511 [V: `PROTOCOL.md` 8.1] |
| `spec/signing-round.md` | Purpose 5 tiers (8.4). Section 11, "nonces at the ready check": replaced by pre-shared nonces under a window identifier (8.2), with rules S1 and S2 per slot. Section 17 item 8: the host's deterministic last-signer nonce, adopted for the host only (8.3). Fault table: a member that signs one slot twice is equivocation, provable as today |
| `spec/safety-rule.md` | Purpose 5 checks (5.3), including: carried balance equals the old balance less the frozen move fee; no output for the member's value except Y's funding (its opening state) or its own payout script; tier 1 held before tier 2; X paused from snapshot to burial or conflict (8.6). A zero-balance member may sign a close of X that pays it nothing |
| `spec/exit.md` | E-2: dates by `move_by(m)` and the two levels; E-3: the combined transaction and its window placement; **new E-8, partial close** (7.2); open point 11 restated as unsolved without key handover (7.3); open point 12 answered by E-8; the stale tier-2 rule (8.6). Section 5.1 fee row unchanged (the host pays) |
| `spec/journal.md` | Records: `window_checkin` (window id, slots shared, saved before sending: the new S1); `rotation_intent` (path, rungs); `carry` (old balance, move fee, carried balance, saved before tier 2); `move` (Lightning path: payment hashes, state); `auto_renew` (the confirmation, saved before first use); `close_duty` (the old rung still to co-sign) |
| `spec/local-api.md` | Factory dates: `should_migrate_from`, `must_migrate_from`, `renewed_until`, `next_window` (start, end). Attention items: `renewal_window_open` (info), `renewal_last_chance` (act_now), `left_behind` (important, never `at_risk`), `host_not_rotating` (important), `renewal_refused_fit` (info). Settings: `auto_renew` per host, `prefer_closing_day`. Host: `GET /api/v1/host/ladder` (rungs, their days, attendance, absent signers, cut cost, overlap capital) |
| `spec/PROTOCOL.md` | Registry: purpose 5 moves from Reserved to Specified; the window messages' kinds |
| `docs/THREAT-MODEL.md` | Section 11's rows |
| Later, `channel.md` | Opening states with a carried balance (needed by close-into-next) [V: `signing-round.md` 14.2] |

---

## 13. End-to-end tests

All on **regtest, multi-process**: one host program, at least four member programs, each its own process with its own data folder, and Bitcoin Core on regtest (`GZ_BITCOIN_BIN`). Short terms: a "day" of 20 blocks, active 4 days, dying 2 days, so a rung lives about 6 days and a whole ladder turns over in a run. Every test asserts outcomes (amounts, txids, who can spend), not only that a defence fired. A crash variant of each kills one process at every journal save and checks the same outcomes after restart.

| # | Test | Asserts |
|---|---|---|
| R1 | **Zero-balance ladder**, INTERIM factories (before design 2): three consecutive days, every member present | Exactly one transaction per day spends the closing rung's funding output; its output 0 is the new rung's funding (same txid as in tier 1); the host's change equals funding − new funding − fee − anchor; fee rate is 0.1 sat/vB |
| R2 | **Key freshness across rotations** | Across 3 rotations no seat key, contribution key or payout script repeats for any member; no output of any combined transaction pays a member's value to a script the member did not derive (row 148) |
| R3 | **Close-into-next with balances** (design 2) | Member balance 40,000 in X becomes 40,000 − `move_fee_sat` in Y's commitment 0, held by the member before tier 2; X's funding spent by the combined transaction; Y's payouts pay the member ≥ its capacity at E |
| R4 | **Lightning path** | Member pays 40,000 across; totals equal less the frozen fee; X balance 0; killing the member mid-payment loses nothing and pays nothing twice |
| R5 | **Absent member, partial close** | One member offline throughout; the cut publishes exactly the kickoffs above it; the others' subtrees spent by the partial combined transaction; at E + 1 the absent member's payout confirms paying ≥ capacity to its own payout script; the host holds no key that can spend it (script inspected) |
| R6 | **Absent member pushed out** (H6) | Host pushes it out from `host_spare_by`; member's balance arrives on the host's commitment to the member's key; no payout for that leaf confirms |
| R7 | **The host stops the ladder** | No window opens; every member reaches `left_behind`; at E every member's payout confirms with ≥ capacity; no member signed anything after the last window |
| R8 | **The host censors one member** | Member checks in every window and is never proposed; its health becomes `refusing`; it is paid at E; every other member renews |
| R9 | **Stale tier 2** | Host killed after collecting part of tier 2; members keep X paused; retry with a new combined transaction sharing input 0; exactly one spend of X's funding confirms; each member holds what it is owed under it |
| R10 | **Pre-shared nonces** | A member restarted after check-in answers `round_abort` for its old slots; a proposal mapping two items to one slot is refused; across all logs, no two partial signatures by one key share a nonce |
| R11 | **Host deterministic last signer** | Host killed after collecting nonces; on restart its partial signatures are byte-identical and the attempt completes without a new attempt (if 8.3 is adopted) |
| R12 | **Move fee** | Fee above the frozen `move_fee_sat` refused (carried and payment); at the value accepted; above the member's `max_move_fee_sat` auto-renew does not check in |
| R13 | **In-flight payment at check-in** | A member with an HTLC in flight in X does not check in for carrying until it resolves; then carries the resolved balance |
| R14 | **Dates and levels** | `should_migrate_from`, `must_migrate_from`, `renewed_until` equal the formulas; attention items appear at those heights; "must" never starts an exit |
| R15 | **Full day, many rungs** | 3 rungs dying at once, 12 members, mixed paths, one member absent: every member's final total across rungs equals its start less agreed fees; one partial and two full closes on chain |

Signet runs follow at milestones, logged in `FUNDS.md`, with every coin recovered.

---

## 14. Ordered PR plan

| # | PR | Depends on | Tests |
|---|---|---|---|
| 1 | **This note**, two reviews | — | — |
| 2 | Spec: `terms.md`, `LOBBY.md`, `messages.md`, `PROTOCOL.md` registry (windows, check-in, purpose 5 encoding) | 1 | vectors |
| 3 | Spec: `signing-round.md` (purpose 5, pre-shared nonces, host last signer) and `safety-rule.md` purpose 5 checks. Re-read BIP 327 first-hand; decide 8.3 on whether the library supports it | 1 | vectors; simulator |
| 4 | Spec: `exit.md` (E-2, E-3, E-8, 8.6), `journal.md`, `local-api.md` | 1 | X-vectors for the dates |
| 5 | Code: the host's ladder scheduler and the zero-balance combined transaction on INTERIM factories | 2, 3, 4 | R1, R2 |
| 6 | Code: pre-shared nonces in the round engine; host deterministic signer if adopted | 3 | R10, R11; valgrind; mutants |
| 7 | Code: the member's migration engine, dates, attention items, reminders | 4, 5 | R14 |
| 8 | Code: the Lightning path (needs Slice 2 payments and the design-2 re-import) | Slice 2, 7 | R4, R12, R13 |
| 9 | Code: close-into-next with carried balances (needs the channel engine's opening states) | `channel.md`, 8 | R3, R9 |
| 10 | Code: partial close, censorship and stopped-ladder handling | 9 | R5 to R8, R15 |
| 11 | Signet run at the milestone | 10 | logged in `FUNDS.md` |

PRs 2 to 7 can start alongside Slice 2. 8 to 10 need payments and balances, so they follow Slice 2 and the design-2 re-import [V: `spec/exit.md` 1.2: no balance in an INTERIM factory].

---

## 15. Design decisions

- **D1** `[OPTIONS] When to build the ladder — designer: core to SuperScalar (1143/1, 1242/1); MULTI-FACTORY.md: 1.1.0 — options: (a) 1.1.0; (b) alongside Slice 2 (row 137, tentative) — choice: (b) as instructed, but staged: the zero-balance mechanics, specs and member engine now (PRs 2 to 7), the balance paths after Slice 2 and the design-2 re-import, because a balance needs design 2 — revisit if the owner's final answer is (a).`
- **D2** `[CRITICAL] Upstream's rotation pays members to the host and reuses keys (row 148) — upstream operator guide — options: import, import behind a switch, never — choice: never; the member's wallet refuses any such proposal by its own rebuild and owed check, tested by R2 — revisit only if upstream rewrites rotation and it passes our signing checks.`
- **D3** `[DEVIATION] No assisted exit by key handover — designer: 1143/26 offers a PTLC swap of the client's tree key — options: adopt; never — choice: never (exit.md 1.1); consequence: a dying rung needs every signer at once, or a partial close (section 7) — revisit if a key-handover design is shown to leave the member nothing to lose and the owner asks.`
- **D4** `[OPTIONS] When a dying rung is closed — designer: the LSP claims the UTXO once all clients have left — options: (a) only on its last day; (b) any day all its signers come, with a partial close on the last day — choice: (b): full close any dying day on which every signer checked in; partial close on the closing day — revisit after R15 measures attendance and cost.`
- **D5** `[OPTIONS] The absent member — designer: the LSP must push it out and pay (1143/26) — options: (a) payout at E only; (b) host pushes out (H6); (c) the host chooses per member by cost — choice: (c); the member is guaranteed at least design 2's payout at E either way — revisit if the owner wants a fixed host policy.`
- **D6** `[DEVIATION] Pre-shared nonces — signing-round.md 11 keeps nonces at the ready check off — options: keep off (two exchanges at a fixed time); pre-share under a window identifier, in memory only — choice: pre-share, with the window identifier, per-slot S1 and S2, erase on use — revisit if a review finds a binding gap or BIP 327's text forbids the use.`
- **D7** `[DEVIATION] The host as BIP 327's deterministic last signer — signing-round.md 17 item 8: not adopted — options: keep random host nonces; adopt for the host only — choice: adopt for the host only, conditional on library support or a reviewed implementation; until then random nonces — revisit at PR 3.`
- **D8** `[OPTIONS] Windows rather than meetings — designer: clients come online "on the specific times" — options: an instant; a daily window with signing at its close — choice: a daily window, length a frozen term (default 2 hours), start at its close regardless of the target — revisit after phone testing.`
- **D9** `[OPTIONS] Fee cadence (row 149) — designer: a fee at each move, monthly — options: per-move flat fee; per-payment only; both — choice: both: a frozen move_fee_sat per move under the member's max_move_fee_sat, plus the 1.0.0 per-payment fee; taken from the carried balance or the payment, never from a payout — revisit with the owner's fee decision.`
- **D10** `[UNCLEAR] The zero-balance member who skips the close (free seat; exit.md open points 7 and 11) — designer (1242/1): the LSP is "obligated to publish and pay for" a drained client's exit; avoidable by key handover or by cooperative signing with persistently retained nonces — options: key handover (never, D3); cooperative signing with stored secret nonces (refused: the designer's own reuse warning, and signing-round.md 8); a deterministic member nonce (new cryptography, unreviewed); close duty on the closing day plus an optional rebate; proof of coin at join — choice: close duty by default plus an optional rebate; the host carries the rest — revisit if a reviewed nonce scheme for a fixed release transaction appears, when the proof-of-coin step lands, or with a covenant.`
- **D11** `[OPTIONS] The member's default path — designer: join one of the dying-period factories and transfer — options: Lightning on the first day; wait for the closing day and carry — choice: carry on the closing day, Lightning on a move day; the person may prefer the closing day — revisit after R15.`
- **D12** `[UNCLEAR] The Lightning path at mainnet constants — MULTI-FACTORY.md 4.1: a one-hop move does not fit before a 432-block wind-down — options: smaller margins; longer dying period; close-into-next only — choice: close-into-next is the main path; the Lightning path is used where move_by allows — revisit when the mainnet constants are set.`
- **D13** `[OPTIONS] Notifications — designer: phone push — options: in-app and desktop now; push later — choice: in-app and desktop now; push with the mobile app, after weighing what a push through the host reveals — revisit with the mobile app.`
- **D14** `[OPTIONS] A stale tier 2 — options: the member waits for a conflicting spend or E; the member publishes X's root kickoff — choice: wait by default; publishing offered as the person's choice, at its own fee — revisit after R9.`
- **D15** `[UNCLEAR] Day length and window time on test chains — options: fixed blocks; the host's choice within bounds — choice: terms, with regtest defaults of 20-block days — revisit at the signet milestone.`

---

## 16. Questions for the reviewers

1. Is the cut of 7.2 safe for present members under an uncut output: is there any order of kickoffs and partial combined transaction in which they hold less than they are owed?
2. Does 8.2's slot scheme bind each nonce tightly enough that the host cannot use a slot in a round the member did not intend? Is the window identifier enough, or must the slot map also be signed by the member?
3. Is the host's deterministic signing (8.3) consistent with section 9's evidence, in particular a host that equivocates by changing the message?
4. Is the stale-tier rule (8.6) enough, or must a member refuse tier 2 unless the host shows a conflicting spend is ready?
5. Is the close rebate an incentive a sockpuppet can farm?

---

## 17. Sources

**The designer, first-hand, 2026-12-07:** delvingbitcoin.org/raw/1143/1 (SuperScalar), /raw/1143/16 (wide leaves, pseudo-Spilman), /raw/1143/26 (inversion of timelock default), /raw/1242/1 (laddered factories with pseudo-Spilman leaves; read in full, including the Laddering section and the Inversion of Timeout Default section). /1242/2 and /1143/3 through the 2026-12-06 research notes (rss), which read them first-hand.

**This repository** (`main`, 2026-12-07): `docs/MULTI-FACTORY.md`, `docs/DESIGN.md` 7 ("At wind-down a member pays their balance into the next factory over Lightning, or co-signs a close that funds the next factory directly"), `docs/AWAY.md`, `docs/LOBBY.md`, `docs/KNOWLEDGE-BASE.md`, `docs/SLICES.md`, `docs/ux/decisions.md`, `spec/exit.md`, `spec/signing-round.md`, `spec/safety-rule.md`, `spec/messages.md`, `spec/PROTOCOL.md`, `spec/local-api.md`, `spec/journal.md`.

**Research notes** (private, 2026-12-06): rss (SuperScalar's own user experience: laddering, migration), rark (Ark wallets' expiry renewal), the corrections list for the docs build, and the decision register rows 132, 134 and 137.

**Evidence only:** superscalar.win (saved copy, 2026-12-06); upstream SuperScalar at `50f7fa13` (`ladder.h`, `docs/lsp-operator-guide.md`, `docs/rotation-ceremony.md`, `docs/trustless-offline-tolerant-rollover-plan.md`), as quoted in the notes; Arkade, bark and Wavelength documentation, as quoted in the rark notes.
