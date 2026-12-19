# 9. Host life-cycle notices (kinds 256 to 319) and the notice before forcing

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Over a factory's life the host has many things to tell a member. Some are already on the wire: the lobby's status, the ready check, the hint that the funding was broadcast. The rest have a reserved number range (kinds 256 to 319, "factory life cycle after creation", `spec/PROTOCOL.md` 10.1) and no message: the rotation window, low liquidity, maintenance, a change of fees, the end of the ladder, "I will force you out at height H unless you move", "forcing has started", "your payout is due at E". The owner adopted two rules on 2026-12-08: **members are told before a host forces them out**, and **safety never depends on a notification** (decisions register rows 240 and 241). Open PR #205 already makes the host's forcing scheduler wait `FORCE_NOTICE_LEAD` blocks after "telling" the member, but defines no wire message for the telling. This file designs every notice as an **odd, optional** kind in 257 to 319. A notice may wake the app and put words on the screen. It never moves a date, never starts a signature and never starts a spend. Every date the wallet acts on is computed from data it already holds, and the wallet warns on its own when no notice comes. The only on-chain transactions involved are those of the forced exit that one notice announces. Lane: **SAFE** for the wallet's own warning dates and the host rule; FAST for the message plumbing and screens (see section 13).

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

A factory runs for weeks. In that time the host makes decisions the member should hear about: today's rotation window is open; the host will be down for an hour; next month's move fee changes; the host is shutting its ladder down; and, under design 2, the host will close the member's channel itself unless the member moves first. A **notice** is a short message from the host that says one of these things.

The member gains warning time. A person who hears "renew today or your channel is closed on Friday" can open the app and renew. The host gains too. Every member who moves instead of being forced out saves the host the on-chain cost of pushing it out (section 6 works one out), and the host collects its move fee. The designer's whole monthly cycle runs on the host waking the app at the right time (section 2).

What a notice is not: an instruction. The wallet already knows every date that matters from the tree and terms it signed. A notice can be late, missing, wrong or a lie. So the design has two halves:

- **The wallet's own warnings** [P], computed from its held data, which fire whether or not any notice arrives. They carry the safety duty of the owner's rule "advance notice before host forcing" (register row 240) without trusting the host.
- **The host's notices** [P], which add what only the host knows: the exact window time, a planned outage, a future fee, the host's intent.

## 2. The designer's version

The designer expects the host to wake the member's app, and says plainly that he leaves the wire format open.

- **Phones can be woken.** "It turns out that software running on mobile phones can be made to come online via Android or iOS application notification mechanisms, thus in practice the onlineness of mobile clients can be reasonably high." (Delving 1242/1, section Introduction) [V].
- **The host wakes the app for each maintenance.** "The LSP sets particular times at which the monthly maintenance fee may be paid. The device must have Internet connectivity at those times, and the app must have notification permission at those times. The LSP will automatically awaken the app at those times, at which point the app authorizes the payment of the monthly maintenance fee." (Delving 1242/2, section Monthly Maintenance Fee Flow) [V].
- **More chances, and the app shows them.** "If the user misses the given time, the LSP also gives the user a few more given times, on succeeding days, at which they can pay the monthly maintenance fee. The app can display the time at which it will be asked to pay the monthly maintenance fee, as well as the grace period the LSP allows." (Delving 1242/2, same section) [V].
- **What missing every window means.** The designer's sample terms: "If you miss all the above payment windows, your account will be closed and funds will be moved onchain, as protected by your deposit insurance." (Delving 1242/2, section Onboarding Flow) [V]. Under the inversion: "if the user completely misses the given times, the LSP has to evict them via the unilateral close mechanism, which, if we use the Inversion of Timeout Default addendum, is paid for by the LSP." (same section) [V].
- **Ignoring the host is a legitimate way out.** "the client app simply disconnects from the LSP and ignores requests from the LSP to wake up and connect, so that the LSP is forced to evict the unresponsive client by paying for the publication of the path to their unilateral exit." (Delving 1242/2, section The User Concepts) [V].
- **The host must act, and pay, near the end.** "If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." (Delving 1143/26) [V].
- **Fixed times.** "due to a lack of covenants, clients need to come online on the specific times that the LSP is constructing the new factory. If they miss the exact time, they need to try on the next day of the dying period" (Delving 1242/1, section Laddering) [V].
- **The push path.** "From the point of view of the LSP, the LSP can simply expose LSPS5. Any Bitcoin Lightning wallet app which can afford to run a webserver can register webhooks via LSPS5 that then cause messages to be sent to the specific client mobile app" (Delving 1242/2, section Preface: The Mobile Phone Environment) [V]. The push path is file `08-phone-wake.md`.
- **The wire is left open.** "How the above are communicated between the app and the LSP are left as an exercise to the reader." (Delving 1242/2, section Standard Account Open) [V].

**Where the designer is silent:** which notices exist, whether they are signed, what the app does when one is missing or false, and any advance notice before eviction. His eviction is the host's duty at the end; he does not say the host warns first. The owner's row 240 adds that warning; it is ours.

## 3. Where Gazpacho stands today

**The number range.** `spec/PROTOCOL.md` 10.1 reserves kinds 256 to 319 for layer 3, "Factory life cycle after creation (status on reconnect, wind-down notices)", state "Reserved". Its family table lists the range under "Creation": "256 to 319 for life-cycle messages after creation" [V: `spec/PROTOCOL.md` 10.1, at `main` 9814e522]. Kinds 1 to 15 are a separate reservation for envelope-level "factory-level notices" (errors), not for these [V: same table].

**Checked free (2026-12-10).** After `git fetch`, the 214 remote branches and `main` were searched in `spec/` and `docs/` for a table row or "kind N" naming any number from 256 to 319, and in C, header and Python files for a kind constant in that range. Apart from tables where 256 is a member count or a size, the only hits are the reservation row itself, `docs/LIFECYCLE.md` (and its handbook rendering) saying the range is reserved, and one test probe: `tests/lobby/test_lobby_vectors.c` sets the envelope's high byte to make **kind 278** and expects it refused as "unknown, even". So the range is free on `main` and every open branch, with one caveat: kind 278 must stay unassigned or that test must change. The proposal below uses **odd** kinds only, which never collide with 278 [V: repository search, 2026-12-10].

**Messages that already exist for the early life** [V: `spec/messages.md` 4.1]:

| Moment | Kind | Signed | Member's use |
|---|---|---|---|
| Lobby status (counts, seat state) | 28 `lobby_status`, even | No | Screen only; "nothing that touches money depends on it" (6.7) |
| Ready check | 30 `ready_check`, even | Yes, host's long-term key | Freezes the terms; the member answers `ready` after its own checks (6.8) |
| Funding broadcast | 81 `factory_funded`, odd | No | "a hint that the host has broadcast. The member never relies on it." (7.11) |
| Close check (open PR #210) | 518 `close_check`, 520 `close_answer` | Yes | Pause and say whether you can sign a close (`close.md` 6.1, 6.2, on `origin/coop-close-spec`) |

Kind 81 is the model for this file: odd, optional, never relied on.

**Owner decisions in force** (owner decisions record, 2026-12-08, 7:30 pm and 7:50 pm ET; decisions register rows 236 to 245):
- Q11 (a): desktop notifications sent by the program itself, asked once with the reason; browser notifications as the fallback; nothing leaves the computer (row 236).
- Standing consents re-confirm on material term changes and expire (row 238).
- **Members are notified before a host forces them out under design 2, not only told after** (row 240).
- **Safety never depends on a notification**: the watcher and tower handle money deadlines; notifications are extra (row 241).
- Notifications say only "Gazpacho needs you" by default; amounts and details only inside the app (row 242).
- Never auto-renew with a host that has misbehaved (poisoned marker, missed obligations, forced exits): ask instead (row 244).
- Register row 255 records this gap: "Host life-cycle notices (kinds 256-319) reserved but not specified (L-4)" [V: decisions register].

**The forcing notice on the host's side (open PR #205, branch `d2-g2h2`).** The PR adds to `spec/exit.md` 4.4 `host_notice_at(m) = host_spare_by(m) − FORCE_NOTICE_LEAD`, with `FORCE_NOTICE_LEAD` a lobby term, default 144, at least 1, and to H6: "from `host_notice_at(m)`, or at once when m's channel failed, the host MUST tell m that it will be forced out unless it moves, leaves or closes first, and MUST save the notice's height ... before it sends it. Unless m asked to leave, the host MUST NOT start forcing m out in the block it saved the notice in, nor before `FORCE_NOTICE_LEAD` blocks after it; the lead is never shortened." Its scheduler emits a `GZ_XF_ACT_NOTICE` action and journals the height in `force_plan` [V: `git diff origin/main...origin/d2-g2h2`, 2026-12-10]. **It defines no wire message** for that notice. This file supplies it.

**The lead must not apply to a failed channel** (independent review of the 2026-12-09 decisions, row 250, High). As written, the 144-block lead also runs when m's channel has failed. Under design 2 forcing is the host's only way to put a member's channel on chain, and its deltas toward members (H18: (n + 1)·A + (B − 1) + M_host, 40 to 52 blocks; PM-7 `fwd_delta_min`) assume it can start at once. A member that withholds a preimage until an HTLC the host forwarded expires, and so fails the channel, would hold the host off for 144 blocks while the upstream HTLC (about 58 blocks above) times out back to the sender: the host pays downstream and is paid nothing upstream. **This design therefore applies `FORCE_NOTICE_LEAD` only to end-of-life forcing** (from `host_spare_by(m)`). When the channel has failed, the host sends `force_warning` and forces **in the same block**; the notice is then information, not a delay. PR #205 needs the same change before it merges (decision N-10).

**The wallet's side today.** `spec/exit.md` 4.3 has `WARN_LEAD` (36 on signet, proposed 432 for the main network), a "heads-up before a date"; earlier drafts used it for "Leaving alone at block X unless you move", a design-1 date that design 2 retired [V: `docs/specs-history/exit-d2.md`]. `HOST_SILENT_OFFER` (1,008) and `HOST_SILENT_WD` (36) drive `host_silent` (6.1). `spec/local-api.md` 11.4 has `date_near`, `host_not_answering` and `forced_by_host` (after the fact) [V]. `LADDERING-DESIGN.md` 6.3 lists the app's own rotation reminders and leaves phone push for later [V]. `docs/LIFECYCLE.md` gap 9c and L-4 say none of the host-to-member notices is specified [V].

## 4. Transactions and who signs each

Notices themselves put nothing on chain. The one notice that announces a chain event is the **forcing notice**; the transactions it announces are path H-1 of `spec/exit.md` 7.4, unchanged here. They are listed so that the accounting in section 6 can be checked.

| Transaction | Inputs | Outputs | Signers | Lock time / nSequence | Fee source |
|---|---|---|---|---|---|
| Each fixed kickoff on m's path (d of them) | The parent's output (the root kickoff spends the funding output) | One output per child, one 240-sat P2A last | Everyone under it, MuSig2, pre-signed at creation | Lock time 0; nSequence 1; version 3 | Pre-signed fee at rate R from the funding (host's money, `exit.md` 5.9); any child on the anchor from the host's wallet (H7) |
| m's leaf kickoff | Its parent's output | The output into the leaf transaction, one P2A | The leaf's signers, pre-signed | Same | Same |
| m's leaf transaction | The leaf kickoff's output | Channel output, spare-liquidity output, one P2A | The leaf's signers, pre-signed | Same | Same |
| The host's latest commitment for m's channel | The channel output | m's balance, the host's balance (delayed by m's window W), one keyed anchor | Host and m; m co-signed it at the last update (H19) | Per `channel.md` (BOLT 3 obscured number) | The commitment's own fee at `commit_feerate` ≥ R, from the host's side; a child on its anchor from the host's wallet |
| Spare-liquidity sweep | The spare-liquidity output | The host's wallet | Host alone | Relative delay S_spare (144 by default) after the leaf transaction confirms | From the swept value |
| Host's own output | The host's output on its commitment | The host's wallet | Host alone | After m's window W | From the swept value |
| m's sweep of its balance | m's output on the host's commitment | m's payout destination | m alone | Per `channel.md` [U: delay not re-checked here] | From m's own value |

**Messages instead of transactions.** Every notice is a message in type 52791 (`messages.md` 3), an odd kind, on the member's per-lobby connection, with `scope` the factory's lobby identifier. The list is in section 5.2.

## 5. States and paths

### 5.1 Rules for every notice [P]

- **N-1. Odd, optional, ignored if unknown.** Every notice kind is odd. A wallet that does not know it ignores it, as BOLT 1 and `messages.md` 4.1 say. A notice never ends a connection, even malformed: it is dropped (as discovery kinds are, `messages.md` 4.1).
- **N-2. A hint, never a trigger.** No safety check (`safety-rule.md` C-rules), no exit trigger (`exit.md` 6.1), no payment rule and no date reads a notice. A notice may: wake the app, make it connect and fetch, write an activity entry, show text. It may not: sign, spend, broadcast, change a date, change a fee cap, accept terms, or keep the app from doing anything its own rules call for.
- **N-3. Own dates first.** Every date the wallet shows comes from its held tree, its frozen terms and its `exit_plan` constants, with provenance (`local-api.md` 16.2). A date that a notice names is shown, if at all, as "the host says", next to the wallet's own.
- **N-4. Signed when it is a promise.** A notice that states the host's intent, a date or an amount it binds itself to carries record 240, signed by the host's long-term key (`messages.md` 4.3, which puts `kind` and `scope` inside the hash). A pure status notice is unsigned. Signing costs the host one Schnorr signature and gives the member evidence a third party can check.
- **N-5. Per factory.** A notice concerns one factory and carries that factory's lobby identifier as `scope`. A host-wide notice (maintenance, a change of fees, the end of the ladder) is sent once per factory the member is in. No all-zero scope is added (`messages.md` 4 allows it only for `hello` and discovery).
- **N-6. Bounded.** At most one notice per kind per factory per 144 blocks, except the forcing notices and status answers; at most 1,024 bytes; anything above is dropped and counted. The wallet keeps, per factory, the newest notice of each kind and every signed forcing notice, at most 32 in all (evidence for row 244), in the journal.
- **N-7. Stored before sent.** The host saves each signed notice (or, for the forcing notice, its height, as PR #205's `force_plan` does) before sending it, and resends the newest of each kind after every reconnect, until the factory ends. Resending is idempotent: each notice has a 32-byte `notice_id`.

### 5.2 The notices [P]

"Kind" below is a proposed **odd** kind in 257 to 319, number assigned at spec time (the range was checked free in section 3). Notices for the moments before a factory exists use the kinds that already exist.

| # | Moment | Kind | Fields (records) | Signed | What the member's wallet does | If it never arrives | If it lies |
|---|---|---|---|---|---|---|---|
| 1 | Lobby opened | Existing discovery kinds 141 `lobby_beacon`, 131 `lobby_index` (`discovery.md`); no new kind | as `discovery.md` | as `discovery.md` | Lists the lobby; joins only by the person's choice or a standing rule that fits (`local-api.md` 13) | The person finds no lobby; nothing at risk | Terms are checked from the signed terms record (`terms.md` 7), never from the beacon |
| 2 | Ready check | Existing 30 `ready_check`, even | as `messages.md` 6.8 | Yes | Answers `ready` only if its own checks pass | Not ready; the seat stays; no money moves | Frozen values are compared with the accepted ones; a mismatch is a fault (`messages.md` 6.8) |
| 3 | Funding broadcast | Existing 81 `factory_funded`, odd | `funding_txid` | No | Nothing; watches its own funding output (C11) | Learns from its chain view | A false txid changes nothing; the watch is on the held tree's output |
| 4 | Funding buried, factory live | New: `factory_status` (answer), and `factory_status_request` from the member | Status: state, funding outpoint, the host's view of E_life, E_wd and E, the next rotation days, the newest `notice_id` of each kind | Yes (dates are promises) | Compares each date with its own; on a difference, raises `host_notice_mismatch` and keeps its own | Learns "live" from its own burial check (C11); the request is optional | Its own dates win; the signed status is evidence |
| 5 | Rotation window opens | New: `rotation_window` | Dying factory's funding outpoint; window start and end (host clock, Unix seconds) with height bounds; the day's lobby identifier; `move_fee_sat` | Yes | If its own dates put the factory at "should" or "must" migrate and auto-renew is on, it connects, fetches the day's terms and runs the fit check, then checks in (`LADDERING-DESIGN.md` 6.1). The signing that follows is judged on the round's own messages | The app, when running in its own computed dying period, asks with `factory_status_request`; if it learns nothing, the member is left behind: paid its capacity at E or its balance if forced; time lost, not money | Fit is judged on the signed terms, never on the notice's fee. A window that is not there costs a reconnect |
| 6 | Rotation window closes | New: `rotation_result` | Dying factory; the day; outcome for this member (`carried`, `not_seen`, `no_room`, `terms_changed`, `round_failed`) | Yes | Records it; "no room" twice for a member that checked in feeds the misbehaviour marker of row 244 (censored migration, `THREAT-MODEL-2.md` B-21) | Learns the outcome from the round or the chain | A false `carried` changes nothing: the wallet believes only a tree it holds signed and a chain it sees |
| 7 | Liquidity stock low | New: `liquidity_low` | Which stock (receiving room for sale, the next rung's capacity); a rough level | No | Shows "the host may not be able to add receiving room now". Nothing else | Nothing | Harmless: no action depends on it |
| 8 | Maintenance | New: `maintenance` | From, until (Unix seconds, at most 24 hours apart); what is affected (payments, rotation, all) | Yes | Changes wording only: `host_not_answering` reads "planned maintenance until 14:00". **It never stretches `HOST_SILENT_OFFER`, a payment date, an exit date or any watch** | `host_not_answering` as today | A host that stays silent past `until` is treated as silent from the notice's start; the wallet's timers never paused |
| 9 | Fee-term change | New: `terms_change` | Effective from (height); the new outer terms digest for lobbies after that height; a summary: `move_fee_sat`, forwarding fee base and rate | Yes | Live factories keep their frozen terms (`terms.md` 8); the wallet re-runs the fit check on the next rung's signed terms; a material change re-asks standing consent (row 238) | The change is found at the next `terms_offer`; auto-renew does not check in if it no longer fits | Only the signed terms record counts; a notice that understates a fee is evidence against the host |
| 10 | Planned shutdown: the host stops the ladder | New: `ladder_stop` | Last rung's height; height after which no new rung forms; the host's plan for each live factory (close offer days, else forcing from `host_notice_at`) | Yes | Shows it; turns auto-renew off for this host; offers a cooperative close when one comes (PR #210); points to other hosts (`07-discovery.md`) | Members see no new rung; the wallet's own dates still run to E, where it is paid | Nothing the host says can shorten a factory: E and the payouts are fixed in the tree |
| 11 | "I will force you out at height H unless you move" | New: `force_warning` | Factory; m's channel (leaf index); `notified_at` (the height the host saved, PR #205); H = the earliest height the host will start (at least `notified_at` + `FORCE_NOTICE_LEAD` and at least `host_spare_by(m)`); the windows and the close offer still open before H | Yes | Raises `forcing_announced` (important); shows "Your host will close your channel itself from about <date> unless you renew before then. You lose nothing either way." Tries the next rotation window if auto-renew allows. **No exit, no spend, no signature** | The wallet's own warning (5.3) fires at `host_notice_at(m)` computed from held data | H earlier than the wallet's own lawful start: shown as "the host says"; if the host then forces before `notified_at` + lead or before E_wd without a request, the marker of row 244 is set, with the signed notice and the txids as evidence |
| 12 | Forced exit started | New: `force_started` | Factory; m's channel; the txid of the first step published; the commitment number the host will publish | Yes | Records it; the watch engine already follows the path (S1, S4); stops new payments (as `host_forcing`); `forced_by_host` when the commitment confirms | The watch engine sees the path on chain | The chain decides: a false txid is ignored; an old commitment is answered by the penalty (O-1) |
| 13 | Payout due at E | New: `payout_due` | Factory; E; the outputs still unspent on m's path as the host sees them | No | Nothing: the `payout` action runs at E by its own rule (`exit.md` 6.1) | Same: the payout goes out at E | Ignored; E is the payouts' lock time, held by the wallet |
| 14 | The member saw a notice | New: `notice_seen`, member → host | `notice_id` | Yes, member's contribution key | Sent once per signed notice, after it is journaled | Host resends at reconnect (N-7) | — (the member's own statement) |

So the proposal needs **12 new odd kinds**: `factory_status_request`, `factory_status`, `rotation_window`, `rotation_result`, `liquidity_low`, `maintenance`, `terms_change`, `ladder_stop`, `force_warning`, `force_started`, `payout_due`, `notice_seen`. Twelve of the 32 odd numbers in 257 to 319 [P].

### 5.3 The wallet's own warnings [P]

These need no message. They fire from data the wallet holds since signing: the tree (so d and n_tree(m)), the frozen terms (lifetime, wind-down, `FORCE_NOTICE_LEAD` once PR #205 makes it a term), E (the payouts' lock time) and the `exit_plan` constants.

| Date kind (new, for `local-api.md` 7.2) | Height | Text, inside the app (row 242: the desktop notification says only "Gazpacho needs you") |
|---|---|---|
| `renew_window_opens` | `E_life` | "Your account renews between <dates>." (exists as `move_window_opens`) |
| `host_may_force_from` | `host_notice_at(m)` = `host_spare_by(m)` − `FORCE_NOTICE_LEAD` | "If you do not renew by <date>, your host will close your channel itself. You get your balance of <b> sats either way." |
| `host_must_force_by` | `host_force_by(m)` | "If your host has not closed your channel by <date>, you are paid <capacity> sats at the end date, about <date>." |
| `payout_from` | E + 1 | "Your end-date payout can be sent from <date>. Gazpacho sends it by itself." |

A heads-up `date_near` fires `WARN_LEAD` blocks before each (36 on signet, proposed 432 on the main network, `exit.md` 4.3). These satisfy row 240 even when the host sends nothing.

### 5.4 Paths

| Path | Trigger | Who acts | End state | Worst loss, member | Worst loss, host |
|---|---|---|---|---|---|
| NT-1 Normal renewal | `rotation_window` arrives; app running, renew on | Member checks in, signs the new rung | Carried; old rung closed or cut | 0 (pays the agreed move fee) | 0 |
| NT-2 Notice missed, app open | No notice; app running in its own dying period | Member asks `factory_status_request`, checks in | Same as NT-1 | 0 | 0 |
| NT-3 Every window missed | App closed through the dying period | Host sends `force_warning` at `host_notice_at(m)`, then forces from H (H-1) | m's balance on chain in its own output | Its channel; the sweep fee from its own output (about 11 to 14 sat at 0.1 sat/vB [I]); no balance | The forcing cost (section 6) |
| NT-4 Notice ignored on purpose | The designer's "ignores requests from the LSP to wake up" | Host forces, as NT-3 | Same | Same | Same |
| NT-5 Host sends no forcing notice and forces at once | Host bug or malice | Host publishes H-1 without `force_warning` | Same as NT-3; wallet's own `host_may_force_from` had fired | Same | Same, plus a broken MUST of PR #205's H6; marker set (row 244) |
| NT-6 Host announces H, forces earlier than the lead | Malice | Host | Same | Same; the signed notice proves the early start | Its reputation; auto-renew stops for it |
| NT-7 Host never forces | Host offline or careless | Nobody until E; members' wallets run `payout` (6.4) | m paid at least its capacity at E | 0; the anchor-bump fee of its payout if it needs one (`exit.md` 5.10 C_E) | Capacity less balance, plus spare liquidity (H20) |
| NT-8 False `payout_due`, false E | Malice or bug | Wallet ignores it | Unchanged | 0 | 0 |
| NT-9 "Maintenance" used to hide a disappearance | Malice | Host goes silent after a `maintenance` notice | `host_silent` counted from the notice's start | 0 | — |
| NT-10 Notice flood | Malice | Host sends hundreds | Dropped beyond N-6; counted | 0 (some CPU) | — |
| NT-11 Old signed notice replayed | Anyone on the connection (only the host, BOLT 8) | — | Newest `notified_at` per kind kept; older dropped | 0 | — |
| NT-12 Crash after receiving, before journaling | Wallet crash | Host resends at reconnect (N-7) | Notice received again | 0 | 0 |
| NT-13 Host crash after saving, before sending | Host crash | Host resends after restart; PR #205's lead counts from the saved height | m may get less real warning than the lead | 0; the wallet's own warning fired | 0 |
| NT-14 Reorganisation | Chain reorg across `notified_at` or H | — | Heights are re-read; the wallet's own dates are heights, unaffected; a forced step that leaves the chain is resent by the host (`exit.md` 6.8) | 0 | Re-broadcast fees |
| NT-15 Restored wallet | Restore from words | Fetches `factory_status`; rebuilds dates from the backed-up tree (`BACKUPS.md`) | Notices before the restore are lost; the dates are not | 0 | 0 |
| NT-16 `ladder_stop` with live factories | Host leaving the business | Host offers closes; forces the rest from `host_notice_at` | Every member paid its balance (close or forced) or capacity (E) | 0 | The forcing or end-date cost for each member who does not close |

## 6. Accounting to the satoshi

**Notices move no money.** What is counted for them instead: the host's messages (12 kinds, at most one per kind per factory per 144 blocks, at most 1,024 bytes each) and the member's journal (at most 32 stored notices per factory). No satoshi can be lost through a notice, because no code path that signs or spends reads one (N-2); the tests in section 11 prove that by changing every field and checking that every date and every transaction stay byte for byte the same.

**The forcing the notice announces.** Worked example: T1 at 4 members (`exit.md` 5.9), every member at depth d = 2, so m's path is n = d + 3 = 5 transactions. Tree rate R = 0.1 sat/vB; `channel_sat` = 100,000 sat; so each channel output is 100,000 + P(r) = 100,253 sat and each spare-liquidity output 100,253 sat (`terms.md` 4.4). The funding output is R(root) = 804,835 sat (`exit.md` 11.5, the figure named for vector X13, still owed). m's balance is 42,000 sat. Sizes from `exit.md` 4.2 and 5.9 and `channel.md` 6.4 (V_cm(0) = 197 vB).

| Transaction | Size | Input | Outputs | Pre-signed fee | Anchor |
|---|---|---|---|---|---|
| Root kickoff (2 outputs) | 167 vB | 804,835 | 402,289 + 402,289 | 17 | 240 |
| Depth-1 kickoff (2 outputs) | 167 vB | 402,289 | 201,016 + 201,016 | 17 | 240 |
| m's leaf kickoff | 124 vB | 201,016 | 200,763 | 13 | 240 |
| m's leaf transaction | 167 vB | 200,763 | channel 100,253 + spare 100,253 | 17 | 240 |
| Host's commitment | 197 vB | 100,253 | m 42,000 + host 57,903 | 20 | 330 (keyed, host's) |
| **Total** | **822 vB** | | | **84** | **960 keyless + 330 keyed** |

Each row balances: 402,289·2 + 17 + 240 = 804,835; 201,016·2 + 17 + 240 = 402,289; 200,763 + 13 + 240 = 201,016; 100,253·2 + 17 + 240 = 200,763; 42,000 + 57,903 + 20 + 330 = 100,253.

**Conservation of the funding output after the forcing** (before any sweep):

```
804,835 = 402,289   the other depth-1 output, unpublished (members 3 and 4)
        + 201,016   member 2's leaf-kickoff output, unpublished
        +  42,000   m's balance, in an output only m can spend
        +  57,903   the host's balance on its commitment (after W)
        + 100,253   m's leaf's spare liquidity (host, after S_spare)
        +     330   the commitment's keyed anchor (host)
        +     960   four keyless P2A anchors
        +      84   pre-signed fees to miners
```

**The host's cost of forcing m, at a 0.1 sat/vB market** [I, from the sizes above; vectors owed]:

| Case | Paid to miners or left to anyone | Later sweeps (host's spare 100,253 and its own 57,903) | Total |
|---|---|---|---|
| A. Every server relays 0.1 sat/vB alone (Bitcoin Core 29.1 and later, `exit.md` 5.8) | 84 sat fees + 960 sat of keyless anchors, which anyone may sweep (counted as lost) | About 12 + 14 sat [I: V_sw ≈ 137 vB, `channel.md` 6.4] | **about 1,070 sat** |
| B. Servers need a package (a 1 sat/vB floor) | 84 + 960 (each tree step with a 65-vB anchor-only child spending its 240 sat) + 330 (the commitment's anchor-only child) | About 26 sat | **about 1,400 sat** |

Package check for case B: (17 + 240) / (167 + 65) = 1.11 sat/vB and (13 + 240) / (124 + 65) = 1.34 sat/vB, both above 1 sat/vB [I]. On top: the host's capital is held for S_spare (144) blocks after the leaf transaction confirms (100,253 sat) and for W after the commitment confirms (57,903 sat); and the root and depth-1 kickoffs are now on chain, so the other three members can no longer be closed in one transaction: at least one more close later [I].

**Moving m instead** (close-into-next on a rotation day, `LADDERING-DESIGN.md` 5.3): m's 42,000 sat is carried as its opening balance in the new rung. m adds no output to the day's combined transaction, which the host makes anyway; its on-chain cost for m is about 0 sat [I]. The host is paid the move fee from the carried balance: with `move_fee_sat` = 300 (the example in `LADDERING-DESIGN.md` 6.3), m opens the new rung with 41,700 sat and the host gains 300 sat. Nothing of the old tree is published.

**Doing neither** (H20): the funding output is unspent at E; the distribution transaction pays m at least its capacity, 100,000 sat, for a balance of 42,000, **plus its leaf's stock share**: with this example's spare of 100,253, the capacity branch of `spec/exit.md` 3.1 pays m about 201,000 sat [I: the exact figure depends on the distribution's fee share]. The host loses **about 159,000 sat** on m alone (at least 58,000 even with no spare).

| m's fate | m receives | Host's outcome for m |
|---|---|---|
| Moved (notice heeded) | 41,700 in the new rung (42,000 less a 300-sat move fee) | +300 sat |
| Forced (notice ignored) | 42,000 on chain, less its own sweep (about 11 to 14 sat [I]) | −1,070 to −1,400 sat |
| Left to E | About 201,000 (capacity plus the stock share) | about −159,000 sat (−58,000 with no spare) |

So a notice that gets one member to move is worth about 1,370 to 1,700 sat to the host at 0.1 sat/vB, more at higher rates, and costs nothing on chain. The member is never worse off for ignoring it: 42,000 either way.

## 7. What must be online when

| Party | When | Why |
|---|---|---|
| Host | At each notice's time, and at each member's reconnect | To send or resend notices (N-7) |
| Member's app | Optional for notices. For renewal: in a rotation window, unlocked | Notices are hints; renewal needs a signature |
| Member's app or a watcher | At least once per watch interval (`exit.md` 4.3) | The penalty duty, unchanged; notices add none |
| Push service (`08-phone-wake.md`) | When a notice should wake a closed app | Optional; a content-free wake only (row 242) |
| Desktop notification service | When the app is running and the person allowed notifications | Q11 (a); nothing leaves the computer |
| Tower | Never for notices | Towers hold pre-signed transactions only; a notice gives them nothing to do |

## 8. Threat model

| Attacker | What it can do with notices | Answer |
|---|---|---|
| Hostile host | Lie about a date, a window, a fee, an outage; send none; flood | N-2 and N-3: no date or action reads a notice. Own warnings (5.3) fire without them. Signed lies are evidence (row 244). N-6 bounds a flood |
| Hostile host | Use "maintenance" to make members wait while it disappears | Maintenance changes wording only; `host_silent` counts from the notice's start |
| Hostile host | Send `force_warning` with a far-off H, then force early, so the member does not hurry | The wallet's own `host_may_force_from` shows the lawful earliest date; early forcing still pays m its balance (H-1); the signed notice proves the broken promise |
| Hostile host | Censor migrations while announcing "no room" | `rotation_result` is signed; repeated refusals set the marker; m waits for E or is forced, losing nothing (B-21) |
| Hostile host | Learn when a device is awake from `notice_seen` | The member is connected anyway when it sends it; `notice_seen` is optional and may be turned off [P] |
| Sockpuppet members | None: notices go host to member; a member's `notice_seen` concerns only its own seat | — |
| Hostile third party | Forge a notice | BOLT 8 authenticates the host's key; signed notices bind kind and scope (`messages.md` 4.3); a push wake carries no content |
| Hostile third party (push service) | Read notice contents | Pushes carry no content (`08-phone-wake.md`); the app fetches over its own connection |
| Stealing operator of the build or release | Ship a wallet that obeys notices | Out of the protocol's trust model (owner, 2026-12-07); see `11-release.md`. Tests in section 11 check N-2 in every build |
| Censoring operator (network) | Block notices | Same as "never arrives": own warnings fire |

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| `spec/PROTOCOL.md` 10.1 | Range 256 to 319: "12 odd kinds specified (`messages.md` 15); the rest reserved". Note that kind 278 is the unknown-even test probe |
| `spec/messages.md` 4.1 | Rows for the 12 kinds; "notices are never refused" rule (as discovery) |
| `spec/messages.md` new section 15 "Life-cycle notices" | Rules N-1 to N-7; one table per kind; receiver rules; vectors |
| `spec/exit.md` 4.3 | `WARN_LEAD` reused for the new date kinds; `FORCE_NOTICE_LEAD` as PR #205 adds it |
| `spec/exit.md` 6.1 and 6.2 | "No trigger reads a notice"; `host_silent` is not paused by `maintenance` |
| `spec/exit.md` 9, H6 (as PR #205) | "Tell m" means send `force_warning` with `notified_at` = the saved height, and resend it at every reconnect until m moves, leaves, closes or is forced |
| `spec/safety-rule.md` (general) | One sentence: no check reads a notice |
| `spec/local-api.md` 7.2 | Date kinds `host_may_force_from`, `host_must_force_by`, `payout_from` |
| `spec/local-api.md` 11.4 | Attention codes `forcing_announced`, `host_notice_mismatch`, `host_maintenance`, `host_ladder_stopping` |
| `spec/local-api.md` 19 | Activity kinds for each received notice; "the host says" provenance |
| `spec/journal.md` | A record for stored signed notices (new record code, assigned at spec time); bound 32 per factory |
| `spec/terms.md` | `FORCE_NOTICE_LEAD` as a term (from PR #205) and the member's own floor for it in its conditions [P] |
| `spec/diagnostics.md` | Trace entries for notices received, dropped and mismatched |
| `docs/design-2026-12/LADDERING-DESIGN.md` 6.3 | Point its reminders at section 5.3's dates; `rotation_window` as the wake |

## 10. Options and recommendation

- `[OPTIONS] Odd notices, never refused — messages.md 4.1: even kinds must be understood; factory_funded (81) is an odd hint; PROTOCOL.md 10.1 numbers even first only for messages a party depends on — options: (a) even kinds, so a wallet must understand them; (b) odd kinds, ignored if unknown, never a reason to disconnect — (b): nothing may depend on a notice (row 241), so no wallet should be forced to understand one — revisit if a later notice must be understood for safety, which this design says cannot happen.`
- `[OPTIONS] One kind per notice or one generic kind — PROTOCOL.md reserves a range, no format — options: (a) 12 kinds; (b) one "notice" kind with a type field — (a): each has its own record table and odd/even meaning, as the rest of messages.md; 12 of 32 odd numbers leave room — revisit if more than about 25 notice types are needed.`
- `[OPTIONS] Which notices are signed — messages.md signs ready_check, not lobby_status or factory_funded — options: sign all; sign none; sign the ones that state the host's intent, a date or an amount — the last: a signature costs one Schnorr signature and turns a broken promise into evidence for row 244; pure status needs none — revisit if signing load matters at 230 members.`
- `[OPTIONS] Per-factory copies of host-wide notices — messages.md 4: an all-zero scope only in hello and discovery — options: (a) one copy per factory with its scope; (b) allow an all-zero scope for host-wide notices — (a): no change to the envelope's rules, and the per-factory copy can carry that factory's own dates — revisit if a member is in many factories of one host and the copies become noise.`
- `[DEVIATION] An advance notice before eviction — designer: the host evicts members who miss every window and pays for it (1242/2, 1143/26); no warning is described — options: no notice; a host notice only; a host notice plus the wallet's own warning — the last, as owner row 240 asks and row 241 requires: the wallet warns from its own data at host_notice_at(m), and the host's signed force_warning adds the exact height — revisit never for the wallet's own warning; the host's message could be dropped if PR #205's lead is dropped.`
- `[UNCLEAR] What the wallet's own warning uses as the date — PR #205: host_notice_at(m) = host_spare_by(m) − FORCE_NOTICE_LEAD; H6: no forcing before E_wd unless m asked to leave or its channel failed — options: warn at host_notice_at(m); warn at E_wd − WARN_LEAD — host_notice_at(m), plus the WARN_LEAD heads-up before it, since that is when an honest host tells; fail closed by showing the earlier of the two when they differ — revisit when PR #205 merges and FORCE_NOTICE_LEAD's default is final.`
- `[OPTIONS] Maintenance and the silence timer — exit.md 6.1: host_silent after HOST_SILENT_OFFER — options: pause the timer during announced maintenance; change wording only — wording only: a pause would let a host buy silence with a notice; fail closed — revisit never.`
- `[OPTIONS] notice_seen from the member — no spec position — options: none; optional and signed — optional and signed: it lets the host stop resending and gives it evidence it told the member; the member may turn it off; it reveals nothing a connected member does not already show — revisit if it is found to help a host time anything against the member.`
- `[UNCLEAR] Whether a missed forcing notice should delay forcing — PR #205: the lead counts from the saved height, not from delivery — options: count from delivery (needs notice_seen); count from the saved height — the saved height, as PR #205 has it: counting from delivery would let a member delay forcing past host_force_by by staying offline, which costs the host the capacity (H20) and changes nothing for the member's safety — revisit if the owner wants delivery-based warning for people.`

- `[CRITICAL] N-10 The forcing lead never delays a failed channel — PR #205 H6: "the lead is never shortened", applied also when m's channel failed; review of decision row 250: that defeats H18's 40-52-block delta and lets a colluding member take an in-flight HTLC — options: (a) lead only for end-of-life forcing, a failed channel notified and forced in the same block; (b) add 144 blocks to H18 and PM-7 (about four times the deltas) — choice: (a); the notice before a failed-channel force is information only — revisit never.`

## 11. Tests and signet proofs

**Unit and simulator** (each asserts outcomes):
- T-NT-1: every notice kind round-trips; each unknown odd kind is ignored and the connection kept; a malformed notice is dropped, not refused.
- T-NT-2 (**N-2 proof**): for each of the 12 kinds, every field set to a hostile value (dates far earlier and later, wrong E, wrong txid, wrong fee): the wallet's date list, its `exit_plan`, every pre-signed transaction it holds and every transaction it broadcasts in the following 1,000 simulated blocks are byte for byte the same as in a run with no notices. Mutants: a mutant that lets `force_warning`'s H set `host_may_force_from` must fail this test.
- T-NT-3: no notice at all; the simulator reaches `host_notice_at(m)`; the wallet raises `date_near` and then its own `host_may_force_from` warning; the host forces at `notified_at` + `FORCE_NOTICE_LEAD`; m's output holds exactly 42,000 sat; the host's sweeps hold exactly 100,253 less fee and 57,903 less fee.
- T-NT-4: `maintenance` from t to t + 1 h; the host goes silent for good; `host_silent` fires `HOST_SILENT_OFFER` blocks after the notice's start, not after `until`.
- T-NT-5: replay of an older `force_warning`; the newest `notified_at` is kept.
- T-NT-6: flood of 500 notices of one kind in one block; 1 kept, 499 dropped and counted.
- T-NT-7: crash between receipt and journal; the host resends at reconnect; the stored notice's `notice_id` matches.

**Regtest** (needs `GZ_BITCOIN_BIN`):
- R-NT-1 (heeded): 4-member factory, short terms; the host sends `rotation_window` and then `force_warning`; m's app renews; asserts m's opening balance in the new rung = 42,000 − `move_fee_sat`, no tree transaction of the old rung on chain, the old funding spent by the day's transaction (txid recorded).
- R-NT-2 (ignored): m's app is stopped; the host sends `force_warning`, then forces; asserts the five txids of section 6's table are on chain in order, m's output = 42,000, the four keyless anchors as computed, and that the forcing started no earlier than `notified_at` + `FORCE_NOTICE_LEAD`.
- R-NT-3 (lying host): the host announces H = `host_spare_by(m)` + 50 and forces at `notified_at` + 1; asserts m still receives 42,000, `host_notice_mismatch` and the row-244 marker are set, and auto-renew with that host is off.
- R-NT-4 (host never forces): asserts the distribution transaction at E + 1 pays m at least 100,000.
- R-NT-5 (row 250): m's channel fails with a host-offered HTLC in flight; the host sends `force_warning` and starts forcing in the same block; regtest asserts the host's HTLC timeout confirms before the upstream HTLC's expiry and that the host's sweep holds the HTLC's amount less fees exactly.

**Signet milestone:** two factories of one host at 0.1 sat/vB: in one, every member heeds the notice and moves; in the other, one member ignores it and is forced. Every txid and amount logged in the funds log; every coin recovered.

## 12. Dependencies

- Open PR #205 (`FORCE_NOTICE_LEAD`, `host_notice_at`, H6's notice, `force_plan`): this file is its wire half.
- Open PR #210 (`close.md`): the close offer named in `ladder_stop` and `force_warning`.
- `04-rotation-laddering.md`: the rotation window and result notices; auto-renew.
- `08-phone-wake.md`: waking a closed app; content-free pushes.
- `07-discovery.md`: lobby-opened notices and other hosts after `ladder_stop`.
- `02-liquidity-sales.md`: what "liquidity stock low" refers to (receiving room for sale, in the receiving-room phase of 1.0).
- `01-early-leave.md`: a member that asked to leave needs no forcing notice (PR #205).
- `11-release.md`: the mainnet values of `WARN_LEAD` and `FORCE_NOTICE_LEAD`.
- Owner decisions: Q10 to Q12 and refinements, register rows 236 to 245; design 2 (owner decision 1); laddering pulled forward (row 137, tentative).

## 13. Effort estimate

| Piece | Lane | Builder-days |
|---|---|---|
| Spec: `messages.md` 15, `PROTOCOL.md`, `exit.md`, `local-api.md`, `journal.md`, vectors | SAFE (touches the host rule and the exit spec) | 3 |
| Host sender: notices from the scheduler of PR #205 and the ladder; resend at reconnect | FAST | 2 |
| Member receiver: parse, bound, journal signed notices, activity, attention codes | FAST | 2.5 |
| Wallet's own warning dates (5.3) from held data, with provenance | SAFE | 2 |
| Screens and desktop notifications (row 242 wording) | FAST | 1.5 |
| Tests: T-NT-1 to 7, R-NT-1 to 5, mutants of N-2 | SAFE | 3 |
| Reviews (two for the SAFE parts, one for the FAST) | — | 2 |
| **Total** | | **16** |
