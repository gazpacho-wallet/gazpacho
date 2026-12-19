# Laddering: a review of MULTI-FACTORY.md, and the user's side

**Proposed, for review. Nothing here is built yet.** A review of [`docs/MULTI-FACTORY.md`](../MULTI-FACTORY.md) (draft 1, 2026-11-12, not reviewed) against the designer's own posts. It extends that document and edits nothing in it; draft 1 stays the plan until it is reviewed. Marks: [V] verified, [U] unverified, [I] inference, [P] proposed (see `README.md`).

**Laddering is not new to Gazpacho.** It is core SuperScalar and is already planned, for later in 1.0, in `MULTI-FACTORY.md` and `docs/DESIGN.md` line 85 ("At wind-down a member pays their balance into the next factory over Lightning, or co-signs a close that funds the next factory directly") [V]. What follows is how to build it well, and when.

## 1. What the designer says

### 1.1 Topic 1143, post 1 (2024-09-16): laddering

- **The idea.** A single factory is "very much like a term deposit, from the point of view of the LSP": its money is locked until the end. Investors "ladder" term deposits so one ends every month; the host does the same with factories [V].
- **The cadence.** "the LSP can run 30 such mechanisms, all expiring on different days. When one of the mechanisms is about to expire, the LSP can invite the clients on that mechanism into a new mechanism. The LSP funds the new mechanism from the mechanism that expires today, creating a new 30-day mechanism" [V].
- **The dying period.** His worked example uses "an "active period" of 7 days, and a "dying period" of 2 days. During the dying period, clients can join one of the 2 factories built on the 2 days of the dying period" [V].
- **Being online.** "due to a lack of covenants, clients need to come online on the specific times that the LSP is constructing the new factory. If they miss the exact time, they need to try on the next day of the dying period" [V].
- **Cost.** "The longer the dying period, the more extra funds the LSP has to dedicate to the construction" [V].
- **Fees.** Moving "provides a convenient cadence for charging fees for managing liquidity to the client" [V].

**The suggested values: 30 days active, 3 dying, 33 factories.** Right after the worked example, the designer writes: "In actual deployments, I would mildly suggest an active period of 30 days and a dying period of 3 days; an LSP would then need to maintain 33 different factories at any time" [V: topic 1143 post 1; the same sentence is in topic 1242 post 1]. superscalar.win follows it ("≈33 (= 30 active + up to 3 dying)") [V: superscalar.win, core-concepts/laddering], and so do upstream's defaults, "default: 4320 = 30 days" and "default: 432 = 3 days" [V: upstream `include/superscalar/ladder.h` at `50f7fa13`]. He offers the values "mildly", so they are a starting point for Gazpacho's terms, not a rule.

### 1.2 The miss case: the inversion (topic 1143 post 26, 2024-10-09)

Post 1's rule for a client who misses every day was harsh: "if they miss the last day of the dying period they ***MUST*** exit the mechanism, with all the costs implied by the exit" [V]. Post 26, "Inversion of Timelock Default", reverses who pays. The signers instead "sign an `nLockTime`d transaction that sends the funds to the clients, with the timelock being the timeout of the tree". Near that time "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds" [V].

That is laddering's safety net. A member who misses every migration is paid out at the end date, and the host carries the cost. It is Gazpacho's design 2, chosen by the owner on 2026-12-03.

### 1.3 Topic 1143, post 21 (2024-10-07): the timelock

The tree's timelock should be "active period + dying period (i.e. a grace period for clients to move from older tree to newer trees) + maximum Decker-Wattenhofer delay" [V].

### 1.4 Topic 1242 (2024-11-04 and 2024-11-25): kept

- Post 1, the pseudo-Spilman version of SuperScalar, keeps the laddering section word for word: the cadence ("the LSP can run 30 such mechanisms…"), the 7 + 2 example and the suggested 30 + 3 days with 33 factories [V].
- It adopts the inversion for real systems: "we should use the "inversion of timeout default" technique in actual implementations" [V].
- Post 2, the designer's user-experience notes, makes the move the monthly event: "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar in the ladder, to the latest SuperScalar"; a client who misses it gets "additional opportunities to join the next SuperScalar on succeeding days, up to some limit"; and one who misses all of them is evicted "via the unilateral close mechanism, which, if we use the [Inversion of Timeout Default][] addendum, is paid for by the LSP" [V]. He calls these notes "very rough" [V].
- Post 2 wakes the app through the LSP: the LSP "can simply expose [LSPS5][]", so apps can "register webhooks via LSPS5" [V]. (LSPS5 is a Lightning service-provider standard for webhook notifications.)

## 2. Review of MULTI-FACTORY.md draft 1

| # | Where | Finding | Severity [P] | Suggested change |
|---|---|---|---|---|
| L-2 | 4.1, `factory_ends` | "about 4,320 + 432 **[V: topic 1143 post 1, `ladder.h`]**". The days (30 and 3) are the post's; the block counts (3 days × 144 = 432) are upstream's | Nit | Optionally say which source gives which. 4.4's citation of post 1 for 30 + 3 and 33 is correct (§1.1) |
| L-3 | 4.5 item 2 | Says that until the payout lands, a member "must exit before `start_leaving_by`". Since then the zero-balance gate was added: no INTERIM factory may hold a balance at all (`spec/safety-rule.md` 12) [V] | Low (draft 1 predates the gate) | Under INTERIM there is nothing to move; laddering with balances starts with design 2 |
| L-4 | 1.2, 3, 5 | Fees: the designer ties the fee to the monthly move (§1.1, §1.4). For the first milestone the owner chose "a per-payment fee plus an optional flat joining fee" [V: `docs/ux/decisions.md`, Q4, A]; a fee "Recurring, at each move to a new factory" is listed there as an option, not chosen [V]. Draft 1 does not say which applies to moves | A departure from the designer, already decided for the first milestone | State it: moves cost routing fees only in the first milestone; the per-move fee is a question for the owner before renewal (later in 1.0) |
| L-5 | 4.4, member's ladder | Holding two or three factories at once with staggered ends is ours [P], not the designer's. He has each client in one factory, moving monthly | Not an error; label it | Keep, marked as our addition; default off as draft 1 has it |
| L-6 | 4.2 | Describes upstream's rotation (key turnover, then close). Upstream's operator guide now says that rotation is "**Unsafe, testing only**": "the LSP closes the old factory with every output, members' balances included, paid to its own wallet, and the new factory reuses the same keys" [V: upstream `docs/lsp-operator-guide.md` at `50f7fa13`] | High if anyone imports it | Add: never import upstream's rotation; Gazpacho rotates by paying across (draft 1's plan), and hands over no key in 1.0 (owner decision Q4). Also: the imported upstream code under `core/superscalar/src` is all compiled, `ladder.c` included, although nothing calls it [V: `CMakeLists.txt` line 48 compiles every file there]; ban the `ladder_*` symbols outside the import, or compile only the units we use, before Slice 2 (the coordinator's trust audit, U-4) |
| L-7 | 4.1, `move_by` | At draft 1's example mainnet constants, a same-host move through an HTLC does not fit a 432-block wind-down. Draft 1 already says "Open" | Open | Keep open; decide with the mainnet terms. Post 21's timelock rule (§1.3) gives the outer bound |
| L-8 | 5.4 | Waking the member: draft 1 says a phone must be opened in the window, and a companion device is the later answer. The designer wakes apps by LSPS5 webhooks (§1.4) [V] | Gap | Add push wake-ups through the host (LSPS5 or our own) to the plan; see §5 |
| L-9 | 1.3, 4.2 | Quotes and plan match the designer: moves over Lightning, retry "on the next day", the host funding the new factory from the old [V] | — | None |

## 3. What laddering means for each user

**A member** [P, built on §1]:
1. Joins a factory and uses it normally for about a month.
2. When the move window opens, the app is woken, or the person opens it. If the host's next factory fits the member's conditions, the app joins it and moves the balance across, with no further action.
3. If the member misses the day, the app tries again on the following days.
4. If the member misses every day, nothing is lost: under design 2 the payouts pay the member at the end date, with no help from the host [V: `spec/exit.md` 3.1 and 6.6; the amount is the channel's capacity, owner decision 2a]. The member then holds coins on chain, perhaps small ones, and must rejoin to use Lightning again. A tower must still have answered any old state up to then (`WATCHTOWER.md`).

**The host:**
1. Opens a successor lobby for each ending factory, ideally daily, as the designer has it.
2. Funds the new factory from the one that ends, as the designer has it, so it needs extra capital for the overlap. A longer move window needs more [V: §1.1, "the more extra funds"].
3. Must force any silent member's path before the end date, or lose those outputs to the payouts [V: owner decision 1, design 2; forcing starts at `host_spare_by`, owner decision 2c].

## 4. How this differs from Ark's per-user renewal

In Ark, each user's coin (a VTXO) expires, and the user renews it alone in the server's next round. Arkade's wallet "Renews outputs that expire within the threshold (`vtxoThreshold`, default 3 days)", and "Renewal stops when your app stops" [V: docs.arkadeos.com, renewal]. bark's refreshed coins have a "28-day lifetime" [V: second.tech, lifetime]. If the user never returns, "the server sweeps the underlying on-chain bitcoin to its own wallet" [V: same].

| | Ark | SuperScalar laddering |
|---|---|---|
| Who moves | Each user, alone, any round | The group forms a new factory together; then each member moves alone over Lightning |
| What the user signs | Their own coin into a new batch | Their part of the new factory's tree, then a payment |
| Can someone else renew for you | Yes: Arkade's executor can, and "cannot move funds anywhere else" [V: docs.arkadeos.com, expiry-and-renewal] | Not without the member's key. A key-less tower cannot (`WATCHTOWER.md` §5) |
| If you never return | The server takes it (above) | Design 2 pays you at the end; the host pays the fees (§1.2) |

So Gazpacho cannot copy Ark's delegated renewal. It can copy Ark's user experience: automatic, early, with clear deadlines.

## 5. User-experience choices [P]

| Choice | Proposal | Borrowed from |
|---|---|---|
| **Auto-migrate on app open** | On by default for "same host, if it fits" (draft 1's MF2). Moving to another host asks first | Arkade renews while the app runs [V]; draft 1 MF2 |
| **Should and must levels** | **Should**: from the move window's opening, migrate at the next app open or wake-up. **Must**: by `move_by`, migrate now or start the fallback. Past it, the fallback runs by itself | bark's `should_refresh` ("a softer expiry window") and `must_refresh` ("within `vtxo_refresh_expiry_threshold` blocks of expiry") [V: docs.rs, bark `RefreshStrategy`] |
| **Notifications** | A wake-up through the host when the window opens, then one a day until moved, then one at the must level. In-app countdowns always | Designer: LSPS5 webhooks [V]; superscalar.win's text "Your factory is entering its dying period. Come online to migrate." [V: superscalar.win, how-it-works/client-migration]; `AWAY.md` channels |
| **"Renewed until"** | Under the balance: "Renewed until 14 January", the current factory's end date, as a calendar date, never a block height. After a move it jumps a month | Our own. Bark Wallet's coin list shows a block height: "the **Expiry** column shows **Expired** under its block height" [V: second.tech, bark-wallet/vtxos]. Most people cannot read a height [I] |
| **Missed everything** | Never show the balance as zero. Show "Paid out on 14 January, collecting" and the amount | Second's guide labels expired coins "Needs refresh" rather than hiding them [V: second.tech, patterns/expired-vtxos] |

## 6. The timing question

`MULTI-FACTORY.md` plans laddering for later in 1.0 (renewal, third in the owner's build order of 2026-12-17). On 2026-12-07 the owner gave a **tentative yes** to pulling the host's automatic rotation and the member's automatic migration forward to alongside Slice 2, to be compared with the owner's final answer after review. Details in `ROADMAP.md` §3. The advice stands: review `MULTI-FACTORY.md` first, and build only the same-host path early.

## 7. Design decisions raised here

- `[OPTIONS] Active and dying periods — designer t/1143 #1 and t/1242 #1: "I would mildly suggest an active period of 30 days and a dying period of 3 days", 33 factories; superscalar.win and upstream follow it — options: (a) adopt 30 + 3, (b) other values from capital and wake-up data — choice: start from the designer's 30 + 3; set the final values in the terms after signet runs — revisit when mainnet terms are set.`
- `[CRITICAL] Upstream's rotation — upstream guide: pays members' balances to the LSP's wallet and reuses keys — options: (a) never import, (b) import behind a switch — choice: (a); Gazpacho rotates by paying across, no key handover in 1.0 — revisit only if upstream rewrites rotation and it passes our signing checks.`
- `[DEVIATION] Fee model — designer: the fee is paid by moving monthly (t/1143 #1, t/1242 #2); owner, ux/decisions.md Q4 A: a per-payment fee plus an optional joining fee in the first milestone — options for later in 1.0: add a per-move fee, keep the first milestone's model — choice: keep the owner's first-milestone model; moves pay routing fees only; a per-move fee is a question for the owner before renewal — revisit when the rotation flow is specified.`
- `[OPTIONS] Waking the member — designer: LSPS5 webhooks through the LSP; draft 1: open the app, later a companion device — options: (a) host-relayed push, (b) app open only — choice: (a), plus in-app countdowns; a push carries no amount and no secret — revisit with the mobile app.`
- `[OPTIONS] Old leaf states and a moving member — see WATCHTOWER.md §4.2.`
