# The UX plan for Slice 1.5 and Slice 2

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 2, 2026-12-08 (fix round 1: reviews revuxa and revuxb of PR #182; each fix names its finding, as `a-M1` or `b-L3`, in section 9). **Proposed, for the owner.** Docs only: this plan changes no specification and no code. Where it needs a rule or a call that does not exist, it proposes a spec edit (section 4) and says which slice must build it. Lane: FAST (docs that change no rule). The spec edits it proposes are rule-changing and go through the SAFE lane when they are made.

**What this plan is for.** Slice 1.5 and Slice 2 add things the app does by itself: the host's automatic recovery, the funding spend-back, the locked watcher's answers, payouts at the end date, and (if laddering is pulled forward) renewal. Each of those spends coins or ends a factory without a click. This plan says how a person sees them before, while and after they happen, and which screens, calls and tests that takes.

**Inputs read first-hand** (2026-12-08): the UI audit of today (`uiaudit-2026-12-08`, local, outside the repository, cited as *audit*); `spec/local-api.md` (draft 6, on `main` at `927dde6`); `web/` and `tests/web/`; concept H (`concept-h-recommended.html`, local) and `docs/ux/decisions.md`; the UX prior-art explainer of 6 Dec (`ux-prior-art-2026-12-06.html`, local, cited as *prior art*, its seven mock-ups as *PA-M1* to *PA-M7*, its seven recommendations as *PA-R1* to *PA-R7*); `docs/SLICE-1.5-PLAN.md`; `docs/SLICE-2-PLAN.md` (draft 3); `docs/design-2026-12/DESIGN-2-BUILD.md`, `EXIT-FEES.md`, `LADDERING-DESIGN.md`; the decisions register (local, rows cited by number); the owner-decisions file (local); P5's design note (local, `p5-design.md`); `spec/watchtower.md` and the tower build plan in open PR #163. The designer's posts, Delving topic 1143 posts 1, 16 and 26 and topic 1242 post 1, fetched raw on 2026-12-08 (1242/1 read verbatim for its first half only; nothing here rests on its second half). superscalar.win is read from the 2026-12-06 copy (cited as *docs*, with its route) and is evidence only (owner, 2026-12-06).

**Marks.** **[S]** a primary source read first-hand; **[C]** code (file:line on `main` at `927dde6` unless a PR is named); **[R]** our reasoning; **[P]** proposed here. Classes: **MATCH**, **DEVIATION** (deliberate, with its row, or by accident), **GAP** (a source describes something we have no plan for), **CONFLICT** (one of our decisions or drafts contradicts a source or another decision of ours).

## Contents

0. The short answer
1. The automation policy (proposal)
2. Journeys
3. Screens and states
4. API needs and proposed spec edits
5. The build list
6. The sources compared, point by point
7. Decisions, tagged
8. Questions for the owner
9. Self-review against the specs and the owner's decisions
10. What this plan did not check

---

## 0. The short answer

1. **The app may act alone only on an earlier consent or a fixed safety rule, and every act leaves an Activity entry in the same journal batch as the act** (section 1). Today none does: `GET /activity` answers an empty page [C: `program/api.c:386-390`, comment "activity entries (P6b) are not in the view yet"]. **CRITICAL: no member balance is credited (Slice 2) until every spend the app makes by itself writes its entry with a saved copy** (decision UX-D1).
2. **Home gets a card "What the app will do by itself"**, listing every armed automatic act with its date first, its condition ("while the program is unlocked") and, for a spend, the most it may pay; the host's acts are listed apart, as the host's, fed by the reserved `GET /schedule`, pulled forward to Slice 1.5 (UX-S5). It is concept H's card [S: concept H, Home, "What the app will do by itself"], not built [C: `web/js/home.js:43-119` has To do, lobbies, activity and restoring cards only].
3. **Dates first, block heights second, everywhere**, and an estimated date errs on the safe side: early for a date to act by, late for a date something happens from (UX-S9, UX-D13). This includes including the one place the spec makes a height the headline: 15.6's MUST "Coins come back automatically from block X (about <date>)" becomes "from about Sat 12 Dec, 14:00 (block 334,175)" (CONFLICT, UX-D4; spec edit UX-S9).
4. **Slice 1.5 screens to build now:** the host's recovery (P5 step 6), leave-alone (P4), the stuck funding and its speed-up (P9), the lying-server and never-funded states, and the factories view they all hang from (audit G3). **Slice 2 screens** come with their engines: join with R and the worst-case exit cost, receive, pay, refusal for too little time, a payment across a restart, locking with a balance, the locked watcher's answer, the host forcing a silent member out, the payout at the end date, protection (towers and copies), and renewal if laddering is pulled forward.
5. **Trustlessness.** Two drafts of ours would teach members to rely on the host: PA-M6's "Tomato Garden must move your part on chain … It pays the fees" contradicts row 193 and D2B-21's open question (CONFLICT, UX-D6), and the tower list must never count a tower the host runs (`spec/watchtower.md` 7.2). Both are fixed in the wording below.
6. **Counts** (section 6): 35 points: MATCH 15, DEVIATION 3 (all deliberate), GAP 10, CONFLICT 4 (two already decided in earlier plans, two new: UX-D4, UX-D6), CRITICAL 1 (UX-D1), UNCLEAR 2. **Code that must change now:** the activity ledger writes (UX-B1), the factories view (UX-B2), the reserved routes for recover (UX-B4a), and the Slice 1.5 screens (UX-B3 to UX-B7).

---

## 1. The automation policy (proposal for the owner)

**[P] PROPOSAL.** Tightened from the audit's section 5. It governs every act the program performs without a click in the moment, in every slice. It adds no automatic act; it says what each one owes the person.

### 1.1 Principle

The app acts by itself only (a) on a consent the person gave earlier, with the amount or rule echoed at the time, or (b) under a fixed safety rule. Every act leaves a permanent, checkable trace. The person can always see what will happen next, why, by when, and what it depends on.

### 1.2 What may act alone

| Class | Acts (audit section 2 numbering; A16 and A17 added here) | Why no click | Can it be switched off? | How much it may spend |
|---|---|---|---|---|
| **S. Safety duties** | Refusing to sign (A4); answering an old state (A10, A11); publishing pre-signed payouts at E (A9 `payout`); the exit triggers of `exit.md` 6.1 (A9); the funding-deadline spend-back (A6); the host's INTERIM recovery at its timeout (A8, D28 row 83); **the design-2 host forcing a silent member out** between `host_spare_by(m)` and `host_force_by(m)` (A16, H6; owner decision 1: "The host must force silent members out before the end date"; designer 1143/26: "the LSP must initiate the unilateral exit itself"); **the spare-liquidity sweeps**: the host's after S_spare, and the member's spare payout at E if the host is late (A17, owner decision 2b) | Waiting for a person can lose money, or the rule exists so that nobody has to be there | **Never** while anything is at stake (`local-api.md` 20: "Nothing in any scope switches off a safety check … answering an old state, leaving before the end") | The fee climb of `exit.md` 6.4: never above the fee budget, by default 25% of the amount it expects to recover, 90% once a step is late (`exit.md` open point 8). Pre-signed transactions pay R; anything above R comes from that budget. Shown beside each armed spend on the Home card (1.4) |
| **C. Consented, inside the echoed bound** | Host funding after opening, amount echoed (A1); lobby start at the start rule (A2); signing a lobby joined and readied (A3, digest echoed); renewal with the same host inside conditions and the move-fee ceiling, confirmed once at the first join (A13, row 137 tentative); automatic joining inside its budget (A12, off by default) | The person said yes to exactly this, with the numbers, before | Yes: each by its own setting or by leaving; switching any of them **on** or loosening a bound is kind B or A (4.8), never automatic | The echoed amount (A1), the move fee under `max_move_fee_sat` (A13), the joining budget (A12); nothing else |
| **H. Housekeeping that moves no coin** | Re-reading coins (A15); leaving an abandoned lobby to free watch room (A5); rebroadcasting a transaction already decided | No coin moves; nothing is signed that was not signed before | No setting; each still leaves a trace when it changes what the person sees (A5) | Nothing |

### 1.3 What every automatic act must record

One Activity entry per act, written **in the same journal batch** as the act's own record (as `local-api.md` 19 already requires: "in the same batch as the record of the event they describe"), with:

- `kind` (section 4 adds the missing ones);
- `who_decided`: `the_app`, and two new values: **`the_watcher`** (the locked watcher, A10) and **`a_tower`** (a third party, A11, recorded when the wallet sees the tower's transaction confirm);
- `rule.code` with its params: the trigger (`exit.md` 6.1), the setting and its version, the instruction id, the height that made it due;
- **a saved copy that never changes**: for a signature, the terms, fit and conditions (as today); **for a spend, the txids, the amounts in and out, the fee and its rate, and the destination index** (`saved_copy.spend`, new); for a refusal, both numbers (as today).

Entries the locked watcher writes are marked `written_while_locked: true` and are shown as fact only once the wallet has checked them against the chain (`chain_checked_at`), because anyone who holds the bundle key can forge them (audit G7; storage review F5). Until then they show as "Reported while locked, not yet checked".

### 1.4 What must be shown before

1. **On Home, the card "What the app will do by itself"**: every armed automatic act, **date first**, then what it does, then its condition, and for a spend the most it may pay (1.2's last column). Sorted soonest first. Acts the **host** will do that touch this person's factory (the host's INTERIM recovery, the host forcing members out) are listed in a separate part, "What your host should do", and never as the app's own acts. Empty state: "Nothing is planned. The app does nothing by itself until you join or host a lobby."
2. **An attention item** at the right tier once an act is near (`due` set), and a **desktop notification** if the act needs the person or the program running and the person allowed notifications (UX-S7).
3. **A way to act earlier** wherever the act spends: "Recover now" (host), "Leave now" (member), "Renew now" (laddering), each a preview then a kind-A confirm (4.8).

### 1.5 What must be shown after

1. The Activity entry, which for acts of class C and H is the whole "after" (as 11.4 uses tier `record`: "Silent; in Activity"); for acts of class S that move coins, also an attention item (`by_app_done`, UX-S6, tier `heads_up`, or a higher code when it changed the person's money); and the factory's progress object until the last transaction is buried.
2. **A failure or stall is never only a log line**: held, below the fee floor, unheld by the signer, late, outbid. Each is an attention item that says what to do, or "Nothing to do; it retries by itself at <date>".

### 1.6 What is never automatic

- Any spend from the on-chain wallet that no lobby, recovery or exit plan consented to: sending, or speeding up a transaction the app did not make for a plan.
- Loosening conditions, switching signing to `auto`, raising a budget, a host limit or a fee ceiling, turning watching off, removing a tower, changing network, servers or hosts.
- Handing over or exporting a key, the 24 words or a backup, or showing the words.
- Joining a lobby that "fits only now"; a move above the member's fee ceiling; renewing with a different host.
- Starting to leave alone from a design-2 factory merely because E is near (`exit.md` 4.4: the payout pays at E).
- **Starting to spend for a member on the host's word.** A trigger that starts a member's spend comes from the member's own chain view and records (two operators, `local-api.md` 20.3), never from a host message (trust principle, owner 2026-12-07).

### 1.7 The gate this policy sets

**No member balance until every spend the app makes by itself writes an entry with a saved copy** (UX-D1, CRITICAL). The gate is defined by property, not by list: **every act of class S or C that spends, signs a spend of, or moves coins or a balance** must have its writer and its test. Today that is A1, A3, A6, A8, A9, A10, A13, A16 and A17 (A11 is recorded when the wallet sees the tower's transaction, so it is A10's writer with `who_decided = a_tower`). Concretely: the zero-balance gate (SL2-A4, #153) stays shut until each has its activity write and a test that it is written, and a new automatic spend added later reopens the gate until it has one. Slice 1.5 has no member balance, so this blocks nothing in Slice 1.5; it orders Slice 2.

---

## 2. Journeys

Each journey: who, the steps as the person lives them, what the app does by itself (policy class), and the screens of section 3 it uses (`SC-` numbers). Slice 1.5 members hold no balance; every Slice 1.5 factory is INTERIM.

### 2.1 Slice 1.5

**J1. A factory ends normally (INTERIM, nobody leaves).**
- *Member:* joins, signs, sees "Live" (Slice 1). Home's card shows "From about Sat 12 Dec: your host takes back the factory's coins. Nothing of yours is inside." At the end, the factory shows "Ended: your host took back its coins at the end date. You were owed nothing, and nothing was lost" (`ended_how = host_timeout`, `local-api.md` 16.1). Screens SC-1, SC-2, SC-12.
- *Host:* sees the hosted factory with "Coins come back by themselves from about Sat 12 Dec, 14:00 (block 334,175), while the program is unlocked", the schedule in the Home card, then the automatic start (class S), each sweep in Activity, and "Ended: 82,528 sats back in this wallet, 43 in fees, 240 left in an anchor" (`host_timeout_recovered`). SC-1, SC-3, SC-4, SC-5.

**J2. The host recovers at timeout, automatically.** As J1, host side, with the failure states: the program locked at the due height (the lock answer's `host_recovery_pending`, 15.6); a sweep refused for its fee (`host_sweep_below_floor`); outputs held for an owed member (`host_recovery_held`, never in Slice 1.5 but specified); the signer refusing to sign a held tree (`host_recovery_unheld`, #177, not in spec, UX-S6); a factory with no plan (`host_recovery_unplanned`). SC-3 to SC-6.

**J3. The host recovers by "Recover now".** The host opens the factory, presses "Recover now", reads the preview (each transaction, heights, fees, total back, address, "This ends the factory for every member. It cannot be undone."), types the password, and watches the progress. Errors: `preview_expired` (the address moved), `not_yet`, `member_owed`, `chain_in_doubt`, `payout_tree`. SC-4, SC-5.

**J4. A member leaves alone (P4).** The member opens a live factory, presses "Leave alone", reads the preview: in Slice 1.5 "Nothing of yours is inside, so nothing comes back. Leaving puts your branch of the tree on chain"; the time, the steps, what it needs; confirms with the password; watches each step (`pending` to `buried`). Neighbours see `branch_partly_on_chain` (important, never at risk). SC-7, SC-8.

**J5. A stuck funding and its speed-up (P9, decision 17c).**
- *Host:* the funding preview warns when it cannot be sped up; after broadcast the lobby shows "Waiting for the first confirmation" with a countdown to the funding deadline (amber, then red); "Speed up" opens a preview (a child on the change or on the speed-up output; never a replacement), password, done. If the deadline passes, the spend-back runs by itself (class S, A6) and is recorded.
- *Member:* sees "The host's funding is waiting to confirm. If it does not by about Thu 10 Dec, 09:00, the lobby ends and you are released. You put in nothing." The member cannot speed it up and needs nothing. SC-9.

**J6. A lying chain server (S13).** One server hides the funding or freezes its tip. *Member and host* see the at-risk bar "The chain servers disagree" on every screen; the factory stays "Not live yet"; dates move early, never late; nothing is signed. When the server is fixed or replaced, "Live" follows. SC-10.

**J7. A lobby that never funds (S5).** *Member:* after the funding deadline, "The host did not fund this lobby in time. Nothing of yours is in it. Gazpacho keeps watching in case the funding still appears." Never "over" while `still_watched` (16.1). When an input is spent elsewhere and buried: "This lobby can never be funded now." *Host:* the planned coins return to free; the spend-back, if it ran, is recorded. SC-11.

### 2.2 Slice 2

**J8. Join with fee rate R and the worst-case exit cost.** The lobby screen shows the capacity, R ("The host pre-pays fees at 0.1 sat/vB"), and what getting out could cost at the member's planning rate: "At 10 sat/vB: if the host is gone at the end, about 5,100 sats in fees to collect your money. To leave alone before the end, about 10,626 sats, or up to 46,626 if someone deliberately delays it. If fees are higher when it matters, Gazpacho may spend more to keep your money safe. If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing." (DESIGN-2-BUILD 3.3, TM-3; the last sentence is its own.) A lobby above the member's `max_exit_cost` is refused by the app with both numbers (TM-4); a lobby below the member's floor on R does not fit. SC-13.

**J9. Receive.** "Receive" asks for the amount and how long; shows the invoice; says "Keep the app open to receive" (17: `needs: ["app_running"]`); shows the balance cap until a copy off this device is acknowledged. SC-14.

**J10. Pay.** Paste or scan; the review (amount, host fee, most for routing, total, can send); password; pending then done or failed. SC-15.

**J11. A payment too close to its deadline, refused.** The review says "This payment can't be sent: it could still be unsettled when this factory ends on about Sat 2 Jan. Nothing was sent." (`too_close_to_end`). SC-15.

**J12. A payment in flight when a program is killed.** The payer's app restarts; the payment shows "Pending: 12,000 sats to Corner Bakery … should arrive or come back by about Thu 10 Dec, 09:00." It ends done or failed, never both, never sent twice (Slice 2 plan 4.2). A short "While the app was closed" note says what changed (UX-S14). If the payee's app went past `go_on_chain_by`, it says "Gazpacho is taking this payment on chain" and records it (S2-D3). SC-15, SC-16.

**J13. The locked watcher answers an old state.** While the wallet is locked, the host publishes a revoked commitment; the watcher broadcasts the penalty. At the next unlock: an at-risk item until seen, "Your host published an old state of your channel on Wed 9 Dec. Gazpacho answered it while locked. Checked on chain: you received 99,050 sats in block 334,020." Activity: `old_state_answered`, `who_decided = the_watcher`, its saved copy, `written_while_locked`, `chain_checked_at`. SC-17.

**J14. Backup and tower status.** Settings › Protection (and a strip chip): "Protected by 2 towers" counts towers that answered; each with its last answer; the folder copy; "Host's copy: kept for convenience, not counted"; the balance cap until a counting copy acknowledges; warnings for a quiet tower. SC-18.

**J15. Renewal (laddering), if pulled forward (row 137, track G).** The member's Home shows "Renewed until Thu 7 Jan 2027" under the balance; the renewal window opens with a notification; "Renew now" with the fee and the member's cap; after it, the three things that happened. Missing all tries: "Your money is still yours … collecting it may cost you up to 5,100 sats in fees. Keep Gazpacho or a tower watching until then." A missed renewal costs time and up to C_E in fees, never the balance; it is not free (`spec/exit.md` section 0: "doing nothing at all is not" safe). SC-19.

**J16. The host forces a silent member out (design 2, H6).**
- *Host:* the hosted factory lists, per member still in, "Force out from about Mon 28 Dec (`host_spare_by`), at the latest by Wed 30 Dec, 09:00 (`host_force_by`)", and the Home card's host part says "Force out 2 silent members of factory 12 by Wed 30 Dec; you pay the fees". At `host_spare_by` the program starts by itself (class S, A16): the member's path, then the host's latest co-signed commitment. Progress and Activity (`member_forced_out`, rule `host_force_by`); at the end "Ended for member 3: forced out on chain. Fees 2,840 sats." A start that failed or ran late is an attention item, never a log line. After S_spare blocks the host's spare sweep follows (A17, `spare_swept`).
- *Member:* the factory shows "Ended Tue 29 Dec: your host closed your channel on chain. 98,400 sats are in this wallet (txid …)." (`ended_how = forced_by_host`, `d2:JR-4`). The member did nothing and needed nothing. SC-2, SC-3.

**J17. The factory ends at E with the member still in (design 2, A9 `payout`).** Before: the Home card "Sat 2 Jan 2027 · If you are still in factory 12, the payout signed at the start pays you at least your channel, 100,000 sats. Needs this app or a tower running; Gazpacho may pay up to <budget> in fees above what the host pre-paid." At E the wallet (or the locked watcher, or a tower holding the payouts) publishes the payout with its anchor-only child. After: "Ended Sat 2 Jan 2027: the payout signed at the start paid you 100,000 sats (txid …, block 335,880). Collecting it cost 2,337 sats in fees, paid from it." (`ended_how = paid_at_end_date`; Activity `payouts_published`, then `factory_ended`.) The spare payout follows if the host had not swept it (A17, decision 2b). SC-1, SC-2, SC-8.

**J18. Locking the wallet while holding a balance (Slice 2).** The member locks; the lock dialog says what keeps running and what stops (`local-api.md` 4.7): "While locked, Gazpacho keeps watching and answers old states. It cannot finish leaving, claim a payment on chain, move to the next factory, pay or receive. Unlock by about Thu 31 Dec, 09:00 (block 335,700); after that a locked wallet cannot finish leaving in time." The echo `confirm_unlock_by_height` is required (4.7 D4). Home then shows the `unlock_by` date first in the card. SC-1, SC-6b.

---

## 3. Screens and states

**Rules for every screen here** (adding to `docs/ux/slice1-screens.md`):
- **Dates first.** A date reads "Sat 12 Dec, about 14:00" (from `due_at_estimate`, 7.2); the height follows in brackets or under "Where this date comes from". Relative time ("in 3 days") may follow the date, never replace it. [PA-R1; audit G10; today `web/js/ui.js:248-250` leads with "block N, in N blocks (≈time)".]
- **Which way an estimated date may err** [P] (UX-S9, UX-D13). Blocks often come faster than one every 10 minutes, so a date worked out at the average rate can be hours late. For a date the person must act **by** (`unlock_by`, `open_app_by`, `start_leaving_by`, `move_by`, a renewal try, `host_force_by`), the screen shows the **earlier** end of the estimate. For a date something happens **from** (coins come back from, a payout from E), it shows the **later** end. Both say "about". The height stays the authority, one tap away.
- **The year** is shown when the date is not in the current year ("Sat 2 Jan 2027"), and always in past records.
- **Every countdown says what happens at zero and what it depends on** (`at_zero.code`, `at_zero.needs`, 7.2).
- **"Nothing to do" is a state.** Every screen below has one, said plainly.
- **Plain style.** Short sentences; amounts in sats with thousands separators; no "staking"; the host's own text only as a labelled quotation [C: `web/js/ui.js:240`].
- **The program decides; the screens show** (slice1-screens.md): every sentence comes from a code and numbers; a code without words shows "unknown state".

Each table: state, what it shows (wording draft), calls, prior art adopted.

### SC-1. Home: "What the app will do by itself" (S1.5)

| State | Wording draft | Calls |
|---|---|---|
| Nothing armed | "Nothing is planned. The app does nothing by itself until you join or host a lobby." | `GET /schedule` (UX-S5) |
| Member in a lobby | "Today about 14:00 · Sign for Tomato Garden's lobby when it starts, if the terms still match what you joined. Keep the app open." | same |
| Member in an INTERIM factory | Under "What your host should do" (1.4), not as the app's act: "From about Sat 12 Dec · Your host takes back this factory's coins. Nothing of yours is inside." | same |
| Host, lobby open | "Today 18:00 · Start the lobby if 30 or more are ready, then fund it from this wallet: 802,811 sats." | same |
| Host, factory live | "From about Sat 12 Dec, 14:00 · Take back the factory's coins, about 82,528 sats, while the program is unlocked. Recover now" | same |
| Host, funding unconfirmed | "If the funding is not confirmed by about Thu 10 Dec, 09:00 · Spend its coins back to this wallet, so the lobby ends." | same |
| Slice 2 member | "While locked too · Answer an old state if your host publishes one. Fees: pre-paid." "Sat 2 Jan 2027 · If you are still in factory 12, publish the payout signed at the start: at least 100,000 sats to this wallet. May pay up to 25,000 sats in fees above what the host pre-paid (a quarter of it); more only if a deadline is close." | same |
| Slice 2 member holding a balance | First line, date first: "Unlock by about Thu 31 Dec, 09:00 (block 335,700) · After that a locked wallet can't finish leaving or claim payments in time." (date kind `unlock_by`, 7.2; its earlier end, as the rule above says) | same; `GET /status` → `watching.unlock_by` |
| Slice 2 member, host should act | Under "What your host should do": "By about Wed 30 Dec · Tomato Garden should move you or close your channel on chain. If it doesn't, the payout above pays you." | same |
| Host, design 2 | "From about Mon 28 Dec · Force out members of factory 12 who have not moved (2 now), at the latest by Wed 30 Dec, 09:00. You pay the fees above the pre-paid rate." | same |
| Item needs the program running and it is locked | the item's condition in amber: "Needs the program unlocked. It is locked now." | `GET /status` → `wallet` |

Below the card, the **Checks** card (concept H): backup, watching cover, conditions, connections, each ✓ or ! with one line and a link. Calls: `GET /backup`, `GET /status`, `GET /conditions`, `GET /settings/connections`. Prior art: concept H's two Home cards (from F); the audit's "before" half of the policy (G11).

### SC-2. The factory screen, member (S1.5 additions)

Today `web/js/factory.js:1-57` shows funding, "What is yours here", dates, tree, host, terms. Adds:

| State | Wording draft | Calls |
|---|---|---|
| Live, INTERIM, nothing inside | "Nothing of yours is inside: this build has no channels yet. At the end your host takes back its coins. You owe nothing and are owed nothing." + "Leave alone" (SC-7) | `GET /factories/{id}`, `…/dates` |
| A neighbour left alone | "Part of your branch is on chain because another member left alone. Nothing of yours is at risk. Moving to the next factory with the whole group is no longer possible for this branch." (`branch_partly_on_chain`) | same; attention |
| Ended, host's timeout | "Ended Sat 12 Dec: your host took back the factory's coins at its end date. You were owed nothing, and nothing was lost." | same |
| Ended, left alone | "Ended Thu 10 Dec: you left alone. Your branch is on chain." | same |
| Ended, a lobby that was no longer watched | see SC-11 | |

**Slice 2 states** (design 2; `ended_how` from `d2:JR-4`):

| State | Wording draft | Calls |
|---|---|---|
| Live, with a balance | "Your channel: 72,400 sats of 100,000. Ends Sat 2 Jan 2027." "Getting out now would cost about 10,626 sats at 10 sat/vB; your balance is worth more than that." When the balance is smaller than the cost: "Leaving alone would cost more than your balance. Waiting for the end date costs you less." (UX-S12) | `GET /factories/{id}` |
| Payout published at E | "Sat 2 Jan 2027: Gazpacho published the payout signed at the start (txid …). Waiting for a confirmation." | same; `exit_progress` |
| Payout confirmed, buried | "Ended Sat 2 Jan 2027: the payout paid you 100,000 sats in block 335,880. Collecting it cost 2,337 sats in fees." (`paid_at_end_date`) | same |
| Forced out by the host | "Ended Tue 29 Dec: your host closed your channel on chain. 72,400 sats are in this wallet (txid …). It paid the fees above the pre-paid rate." (`forced_by_host`) | same |
| Old state answered | "Ended Wed 9 Dec: your host published an old state; Gazpacho's answer took the whole channel, 99,050 sats after fees." (`penalty_taken`) | same |
| Started leaving by itself | one sentence per trigger of `exit.md` 6.1: `deadline` "A deadline of this factory came, so Gazpacho started leaving alone."; `host_fault` "Your host broke the factory's rules (evidence saved), so Gazpacho started leaving alone."; `round_unfinished` "A round with your host never finished in time, so Gazpacho started leaving alone to keep your money safe."; `payment_on_chain` "A payment was not settled in time, so Gazpacho is taking it on chain." | `exit_progress.trigger` (UX-S10) |

### SC-3. The hosted factory: recovery planned (S1.5, P5 step 6)

| State | Wording draft | Calls |
|---|---|---|
| `recovery.state = planned` | "Coins come back by themselves from about Sat 12 Dec, 14:00 (block 334,175), while the program is unlocked. About 82,528 sats." [Recover now] | `GET /factories/{id}` → `host_view.recovery` |
| Locked | amber: "The program is locked. Recovery waits until you unlock it; the members are not affected." | `GET /status` |
| No plan (`recovery = null`, live before S1.5) | "This factory went live before automatic recovery existed. Recover it by hand." (`no_recovery_plan`) | same |
| `host_recovery_unplanned` | at risk: "This factory went live without a recovery plan (reason: bad tree). Gazpacho cannot take back its coins by itself. Ask for help before the end date." | attention |
| Design-2 factory, forcing (A16) | Per member still in: "Member 3: has not moved. Force out from about Mon 28 Dec (block 335,560); at the latest by Wed 30 Dec, 09:00 (block 335,690). Gazpacho starts it by itself while the program is unlocked; you pay the fees above the pre-paid rate." Then progress per member, "Forced out Tue 29 Dec. Fees 2,840 sats.", and "Spare liquidity of member 3 swept to this wallet: 100,240 sats" after S_spare (A17). Late: at risk, "Forcing member 3 out has not started and the last start is about 09:00. If it does not finish before the end date, the payout pays member 3 and you lose your part of that channel." (H20) | `GET /factories/{id}` → `host_view.force` (UX-S16) |
| Design-2 factory | nothing about coming back; "At the end, the payouts pay the members." (`payout_tree`; 15.6: "MUST NOT say that coins come back automatically at the end for such a factory") | same |

### SC-4. "Recover now": preview and confirm (S1.5)

| State | Wording draft | Calls |
|---|---|---|
| Preview | Title "Take back this factory's coins now". Rows: each transaction ("1. Opens the tree · valid now · fee 17 sats, paid in the tree · leaves 240 sats in an anchor"; "2. Takes back 82,554 sats · from about Sat 12 Dec, 14:00 (block 334,175) · fee 26 sats"). Totals: "Back to this wallet: 82,528 sats. Fees: 43. Left on chain: 240." Address in full with "a new address of this wallet (index 7)". **"This ends the factory for every member. It cannot be undone."** "This plan assumes no member leaves first and the program is unlocked at each date. If something changes, it takes back what is then due." [Recover] [Not now] | `POST …/recover/preview` |
| Held outputs | "Not taken back: 1 output, because a member below it is owed." | same, `held[]` |
| Confirm | password field; echo of 82,528 sats | `POST …/recover` (kind A) |
| `preview_expired` | "The plan changed (a new block or a new address). Here is the new one." Re-preview, never resend | |
| `not_yet` | "Nothing to take back yet. The next output is due about Sat 12 Dec, 14:00." | |
| `member_owed` | "Every output left has a member below it who is owed. Nothing can be taken back by you." | |
| `chain_in_doubt` | "Gazpacho cannot check the chain now. Try again when the chain servers agree." | |
| `nothing_to_recover` | "Nothing is left to take back. This factory is done." | |
| `payout_tree` | "This factory pays its members at the end. There is nothing for you to take back by a timeout." | |
| `no_recovery_plan` | "This factory went live before automatic recovery existed. Recover it by hand." | |
| `not_live` | "This factory is not live (it is waiting for its funding, or it has ended). Nothing to take back." | |
| `not_host_factory` | "You do not host this factory." | |
| `wrong_passphrase` | "That password is not right. Nothing was sent." | |
| `confirm_mismatch` | "The amount confirmed is not the one in the plan. Nothing was sent; look at the plan again." | |
| `bad_value` (release rate) | "That rate is below what this recovery already used, or above what the signer allows." | |

Prior art: preview → kind-A confirm with an echo (Phoenix-style "fee first"; concept H's leave-alone preview); dates first (PA-R1).

### SC-5. Recovery in progress and done (S1.5)

Nothing to do between steps: "Nothing to do. The next step is due about Sat 12 Dec, 14:00; keep the program unlocked then." Step list with `recover_progress.steps[]`: "Sent Wed 9 Dec 14:02 · confirmed 14:20 · buried 14:50". "Back so far: 0 of about 82,528 sats." Waiting steps: "Next: about Sat 12 Dec, 14:00. The program must be unlocked then." Done: "Ended Sat 12 Dec. 82,528 sats back in this wallet. Fees 43. 240 left in an anchor." Started by: "You started this on Wed 9 Dec" or "Started by itself on Fri 11 Dec at the factory's timeout". Calls: `GET …/recover`, `GET /activity?factory_id=` (UX-S4). Activity entries: `host_recovery_started` (`started_by`), `host_recovery_swept`, `host_recovery_done`.

### SC-6. Recovery trouble (S1.5)

| Code | Tier | Wording draft | Action |
|---|---|---|---|
| `host_sweep_below_floor` | important | "Every chain server refused to relay the take-back of 2 outputs at 0.1 sat/vB. They are held. Release them at a higher rate." | Opens SC-4 with `releases[]` and a rate field, filled with the lowest rate every server relays (the servers' current minimum, as P9's read), never higher by default |
| `host_recovery_held` | important | "1 output is not taken back because a member below it is owed." | Factory |
| `host_recovery_unheld` [P] | at risk | "Gazpacho's signer refused to sign this factory's take-back: it no longer holds the tree it signed. Nothing was sent. Ask for help." | Factory |
| `host_recovery_pending` (lock answer) | — | On the lock dialog: "2 factories are due to come back. Locking pauses that until you unlock." | Lock dialog |

### SC-6b. The lock dialog for a member holding a balance (Slice 2)

| State | Wording draft | Calls |
|---|---|---|
| Something to take out (`unlock_by` set) | "While locked, Gazpacho keeps watching your factories and answers old states. It cannot finish leaving alone, claim a payment on chain, move to the next factory, pay or receive. **Unlock by about Thu 31 Dec, 09:00** (block 335,700). After that, a locked wallet cannot finish leaving in time." Type the block number shown to confirm. (4.7 wording, dates first; echo `confirm_unlock_by_height`) | `POST /wallet/lock` |
| Payments in flight | adds: "2 payments are not settled yet. If your host does not settle them, Gazpacho must take them on chain, which it cannot do while locked." | same; `GET /payments?state=pending` |
| Nothing to take out | "Gazpacho keeps watching while locked. Nothing needs you." (`confirm_locked` alone) | same |
| No watcher (watching off) | at risk: "Nobody will watch while locked. An old state published now would not be answered." (`confirm_locked: "nobody_watching"`) | same |

### SC-7. Leave alone: preview and confirm (S1.5, P4)

| State | Wording draft | Calls |
|---|---|---|
| Preview, Slice 1.5 | "**Leaving gets you nothing back: nothing of yours is inside.**" Then, above the button: "Cheaper: wait. At the end your host takes back its coins and you need do nothing." Then: "You can leave without the host and without the other members. It puts your branch of the tree on chain: 4 transactions, one per block, done by about Wed 9 Dec, 15:00. Fees are paid from the tree's own anchors; you pay nothing. Other members under your branch (3) can then no longer move with the group." [Leave factory 12 alone] [Not now] "This cannot be undone once the first transaction is sent." | `POST /factories/{id}/leave-alone/preview` (#136) |
| Preview, Slice 2 | concept H's version: "You get, on chain: about 98,800 sats … It costs about 1,200 sats … It takes about 6 days, done by about Tue 15 Dec … Where the coins go: this wallet … What stops at once: paying and receiving in factory 12 … What the app needs: to be running …; coins for fees: 48,000 sats, enough at today's rates." | same |
| `fee_cover = short` / `none` | "You have 3,000 sats on chain for fees; leaving may need about 12,000 at today's rates. Steps wait until fees fall or you add coins." | same |
| `host_factory` | "You host this factory. Use Recover instead." | |
| `already_exiting` | opens SC-8 | |
| `wallet_restoring` | "Wait until the restore has finished." | |

Prior art: concept H's leave-alone screen; Arkade's "show the exit delay before anyone needs it" (audit section 4).

### SC-8. Leaving alone: progress (S1.5)

Started by: "You started this Wed 9 Dec 12:20" or one of SC-2's "started by itself" sentences. Nothing to do while waiting: "Nothing to do. Keep the app running; the next step goes out by itself." Per step (`tree`, `leaf_kickoff`, `leaf`; Slice 2 adds `channel`, `sweep`, `payout`): "Sent Wed 9 Dec 12:21, confirmed 13:05." Waiting: "Waits until the step before is confirmed." Late (`exit_step_late`, at risk): "Step 3 was due by about 15:00 and is not confirmed. Keep the app running; Gazpacho rebroadcasts each block." Outbid (`exit_step_held_back`): "Someone else attached a higher fee to step 2's anchor. Gazpacho cannot outbid it; the step confirms when they pay." Done: "Done Wed 9 Dec. Your branch is on chain. This factory shows as Ended." Calls: `GET /factories/{id}/leave-alone`. Activity: `leave_alone_started`, `_step`, `_done` (re-marked S1.5, UX-S10).

### SC-9. A stuck funding (S1.5, P9)

| Who | State | Wording draft | Calls |
|---|---|---|---|
| Host | Preview, no handle | "This funding can't be sped up if it gets stuck. If it doesn't confirm within 36 blocks (about Thu 10 Dec, 09:00), the lobby ends and the members are released. The coins stay yours." (decision 17c's sentence, with M filled in; it never blocks) | `POST /host/preview` (P9 field) |
| Host | Waiting, amber (half the window left) | "Waiting for the funding's first confirmation, sent Wed 9 Dec 08:55 at 0.1 sat/vB. Deadline about Thu 10 Dec, 09:00. [Speed up]" | `GET /host/lobbies/{id}` → `waiting` (#156) |
| Host | Red (under a quarter left) | same, red: "If it is not confirmed by then, Gazpacho spends its coins back to this wallet by itself, so the lobby ends." | same |
| Host | Speed up preview | "Adds a child that pays 320 sats so both transactions together pay 1 sat/vB (the rate you choose; it starts at the lowest rate the servers relay now). It spends this wallet's change of 17,173 sats. The funding itself does not change." [Speed up] | `POST /host/lobbies/{id}/speed-up/preview` |
| Host | No handle | "This funding has no output Gazpacho can use to speed it up. Wait, or let the deadline release everyone." | same, error |
| Host | Spend-back sent, not confirmed | "The deadline passed. Gazpacho sent the spend-back (txid …); it is not confirmed yet. The lobby has not ended until it is. Gazpacho rebroadcasts each block." |  `GET /host/lobbies/{id}` |
| Host | Spent back | record: "Funding not confirmed by the deadline. Gazpacho spent its coins back to this wallet (txid …). The lobby ended; nothing was signed again." | Activity `funding_spent_back` [P] |
| Member | Waiting | "The host's funding is waiting to confirm. If it does not by about Thu 10 Dec, 09:00, the lobby ends and you are released. You put in nothing and need do nothing." | `GET /lobbies/{id}` → `waiting` |
| Member | Spend-back not confirmed yet | "The host's funding did not confirm in time and is being replaced by the host's spend-back. Until one of them confirms, the lobby has not ended. You put in nothing." | `GET /lobbies/{id}` |
| Member | Released | "The funding never confirmed in time. You were released. Gazpacho keeps watching in case it still appears." | |

### SC-10. A lying or hiding chain server (S1.5)

Already built for Slice 1 [C: `web/js/words.js:229-232`; `tests/web/flows.spec.mjs:380`]. Adds to the factory screen: "Not live yet: the chain servers do not agree that the funding is confirmed. Gazpacho goes Live only when two operators agree." And under each date: "Dates are worked out from the clock while the servers disagree, so they may come early, never late." Prior art: concept H's at-risk bar on every screen.

### SC-11. A lobby that never funds (S1.5)

`creation_abandoned` with `still_watched`: "The host did not fund this lobby in time. Nothing of yours is in it, and nothing was lost. Gazpacho keeps watching in case the funding still appears." `creation_dead`: "This lobby can never be funded now: one of the host's coins was spent elsewhere. Nothing of yours is in it." Never "over" or "ended" while `still_watched` (16.1). **No longer watched** (`still_watched: false` after A5, from the `lobby_dropped_for_room` entry): "Gazpacho stopped watching this lobby on Thu 10 Dec to make room for newer ones. Nothing of yours was in it; if the host funds it after all, nothing in it is yours." Exists in part as strip sentences (slice1-screens.md).

### SC-12. Activity (S1.5 and Slice 2 additions)

The list exists [C: `web/js/settings.js:190-240`]. Adds: the S1.5 and Slice 2 kinds; `who_decided` words "the watcher, while locked", "a tower"; the **"Done by the app alone" filter must include `the_watcher` and `a_tower`** [C: today `settings.js:210` keeps only `the_app`]; the saved copy of a spend ("Txid …, 82,554 in, 82,528 out to index 7, fee 26 at 0.1 sat/vB"); the mark "Reported while locked · checked on chain Thu 10 Dec" or "… not yet checked". Server-side `show=` instead of client filtering, and the `payments` filter for Slice 2. Empty state: "Nothing has happened yet. Everything you do, and everything the app does by itself, appears here."

### SC-13. Join with R and the worst-case exit cost (Slice 2, `d2:F2`)

On the lobby screen, under "What you get": capacity "100,000 sats"; "Fees pre-paid by the host: 0.1 sat/vB on every pre-signed transaction"; then:

> **What getting out could cost in fees, at 10 sat/vB (your planning rate)**
> If the host disappears before the end: about **5,100 sats** to collect your money at the end. Part of it is paid when you collect the payout, from the payout; the rest is for a transaction before it, which needs a coin of yours on chain or waits until fees are low.
> If you leave alone before the end: about **10,626 sats**, from coins you hold on chain; up to **46,626 sats** if someone deliberately delays it. Not yet included: your channel's own closing transaction (its size is still being fixed).
> If fees are higher when it matters, Gazpacho may spend more to keep your money safe: up to a quarter of what it recovers, or most of it if a deadline is close.
> If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing.

States: fits; **refused by your limit** ("At 10 sat/vB, leaving could cost 10,626 sats, above your limit of 8,000. Gazpacho will not join." with both numbers, TM-4); R below the member's floor ("This host pre-pays 0.1 sat/vB; you asked for at least 1."); no on-chain coins ("You have no coins on chain. You can still join; leaving alone before the end would then have to wait for low fees.") Calls: `GET /lobbies/{id}` → `worst_case_exit` (UX-S12); `GET /conditions` → `min_tree_feerate`, `max_exit_cost`, `planning_rate` (TM-2). Conditions gains three rows: "Lowest pre-paid fee rate I accept", "Most I would pay in fees to get out", "Fee rate to plan for".

### SC-14. Receive (Slice 2)

Amount, note, expiry (1 h, 1 day, 1 week); the invoice and QR; "Keep the app open until it is paid." States: `no_channel` ("Join a factory to receive."), `host_offline` ("Your host is not answering, so nobody can pay you now."), `above_receivable` (both numbers), `not_live`; **capped** ("You can receive up to 1,000 sats until a copy of your channel is saved somewhere other than this computer. Set up protection." with the cap from UX-S13). After payment: "Received 5,000 sats from … at 14:02." Calls: `POST /invoices`, `GET /invoices/{id}`, `GET /payments`. Prior art: PA-R3 one balance with the limit under it.

### SC-15. Pay, and the refusals (Slice 2)

Review: amount; "Host's fee: 0 sats"; "Most for routing: 5 sats"; total; "You can send 72,400". Password. Pending: "Sent 14:02. Not confirmed by the far end yet. The 12,000 sats are held. They should arrive or come back by about Thu 10 Dec, 09:00. If the host does not cooperate, getting them back may need the chain and take longer." (concept H, verbatim in substance.) States of `reason` (17), each one sentence and "Nothing was sent.": `too_close_to_end` ("… it could still be unsettled when this factory ends on about Sat 2 Jan"), `over_routing_limit` (both numbers), `payments_paused_by_host`, `round_unfinished`, `chain_in_doubt`, `host_offline`, `not_enough_balance`, `expired`, `wrong_network`. Done, failed, stuck. Calls: `POST /payments/decode`, `POST /payments`, `GET /payments/{id}`.

### SC-16. After a restart (Slice 2)

"While the app was closed (Wed 9 Dec 14:05 to 14:20): checked every block. 1 payment finished: 12,000 sats to Corner Bakery arrived." Never "nothing is lost" (11.5). Payment claimed on chain: important, "Your host did not settle a payment of 5,000 sats in time. Gazpacho is taking it on chain; it arrives in this wallet by about Fri 11 Dec." Activity `payment_claimed_on_chain` [P]. Nothing changed: "While the app was closed (… to …): checked every block. Nothing was found that needs you." (11.5's `nothing_found`, with what was checked; never "nothing is lost"). Calls: `GET /while-closed/{id}` (UX-S14), `GET /payments`.

### SC-17. The locked watcher answered an old state (Slice 2)

| State | Wording draft |
|---|---|
| Seen while unlocked | at risk until seen: "Your host published an old state of your channel at 14:02. Gazpacho is answering: sent, waiting for a confirmation." (`old_state_published`, `answer`) |
| Answered while locked, checked | "On Wed 9 Dec, while the wallet was locked, your host published an old state. Gazpacho's watcher answered it. Checked on chain: you received 99,050 sats in block 334,020." |
| Answered while locked, not yet checked | "Reported while locked: an old state was answered. Gazpacho is checking this against the chain before showing it as fact." (`activity_unverified` [P]) |
| Answered by a tower | "… Your tower 'Gazpacho public tower' answered it." `who_decided = a_tower` |
| Late (penalty not confirmed and the host's delay near) | at risk: "The answer to an old state is not confirmed yet, and your host could take the money in about 6 hours. Keep the app running." |

The host's card then carries "Gazpacho caught this host publishing an old state on Wed 9 Dec. It will not join this host's lobbies again." (`host_caught_cheating`, the poisoned marker, SL2-B6d.)

### SC-18. Protection: towers, copies, the cap (Slice 2)

Settings › Protection, and a strip chip "Protected · 2 towers".

| State | Wording draft |
|---|---|
| Two towers live | "Protected by 2 towers." Each: "Gazpacho public tower · last answered 2 min ago · holds 37 of 37 updates". "Folder copy · written after the last payment". "Host's copy · kept for convenience, **not counted**". "All 37 payments are covered. If you restore this wallet, Gazpacho can still answer an old state." |
| One quiet | "Sam's tower hasn't answered since Mon 7 Dec. You're still covered by the other one. Check it" (`tower_behind`) |
| None live | at risk while a balance is above the cap: "No tower has answered since 09:00. Payments above 1,000 sats wait until one does." (`no_live_tower`; `watchtower.md` 7.2) |
| Tower lost data | "Gazpacho public tower no longer holds your updates. Gazpacho is sending them again." (`tower_lost_data`) |
| Host-run tower | listed "Run by your host · not counted" (`watchtower.md` 7.2; TB WTB-17) |
| Only a folder on this computer | "Your only copy is on this computer. It does not count: it would be lost with the computer." (Slice 2 plan SL2-D2) |
| Away limit | "Safe to be away: about 20 hours while no tower answers; longer while one does." (`safe_absence_blocks`) |
| Penalty fee note (row 209) | under the fail-closed default, one rung at `htlc_protect_rate` (10 sat/vB proposed in the Slice 2 plan, Q2 (b); a rate the specs set for penalties, not a rate the program chooses to pay elsewhere): "Answers to old states are pre-paid at 10 sat/vB. If fees rise far above that while you are away, an answer could be late." Under the owner's option (a): "… pre-paid at several rates, the highest <top rung>." with the top rung from `channel.md` once the ladder's rates are set |
| Notifications off | recommended: "Desktop notifications are off. Gazpacho cannot tell you when it needs you. Turn on" (UX-S7) |

Prior art: PA-M7 (backup status), PA-R6 (towers with a "last heard" light), docs `#deep-dives/watchtower` ("only one needs to be alive").

### SC-19. Renewal (Slice 2 track G, if pulled forward)

PA-M2 and PA-M3: "Renewed until Thu 7 Jan 2027" under the balance; nothing to do between windows: "Nothing to do. The next renewal opens about Tue 5 Jan 2027 (earlier end of the estimate)"; "Renew now · your factory is in its last 3 days · Today 14:00 renewal (keep the app open) · Fri 11 Dec backup day · Sat 12 Dec last backup day · Fee for the month 120 sats · Your limit 500 · fits"; after: "Moved 72,280 sats into factory 74. Fee 120. Towers updated (2 of 2). Old factory 41 ends 12 Dec; you owe nothing there." **Corrected wording** for missing every try (UX-D6): "If you miss all three days, your money is still yours. Before Sat 2 Jan 2027 your host should pay you out on chain; if it doesn't, the payout signed at the start pays you, and collecting it may cost you up to 5,100 sats in fees. Keep Gazpacho or a tower watching until then. It is slower and you rejoin later." (Never "nothing is lost", 11.5; UX-D6, review revuxb M1.) While a balance is in a factory past its should-renew date, Home shows it as "72,400 sats · needs renewing by Fri 11 Dec", never as zero and never hidden (`needs_move_sat`, UX-S15). Calls: `GET /factories/{id}/move` (the first milestone) and UX-S15.

### SC-20. "What if I disappear?" (Slice 2)

PA-M6, with the wording corrected (UX-D6): three cards: "While you're away: your 2 towers watch the chain … They hold no keys and can't spend." "If you miss your renewal: your host should pay you out on chain before Sat 2 Jan. You can't count on it." "If it doesn't: a payout signed when the factory was built pays you at least your whole channel, 100,000 sats, and the host gets nothing. Collecting it may cost you up to 5,100 sats in fees." Calls: `GET /factories` → `worst_case_exit` and the payout amount (UX-S12), `GET /settings/watching` → `towers`. Plus "Either way the money lands in your own wallet. To spend it, you need your recovery words."

---

## 4. API needs and proposed spec edits

### 4.1 Calls per screen

| Screen | Calls (existing) | New or changed [P] |
|---|---|---|
| SC-1 | `GET /status` | `GET /schedule` pulled to S1.5 with `by_itself` items (UX-S5) |
| SC-2 | `GET /factories`, `/factories/{id}`, `/dates` (S1, unbuilt: audit G3) | Slice 2: `worst_case_exit` on the factory (UX-S12); `exit_progress.trigger` and step kind `payout` (UX-S10) |
| SC-3 to SC-6 | — | the three recover calls routed (UX-S8); attention `host_recovery_unheld` (UX-S6); design 2: `host_view.force`, `host_view.spare` (UX-S16), `force_out_late` |
| SC-6b | `POST /wallet/lock` (4.5, 4.7) | `unlock_by` as a schedule item (UX-S5) |
| SC-7, SC-8 | `leave-alone` calls (#136) | release mark S1.5; `affects_members` (UX-S10) |
| SC-9 | `GET /host/lobbies/{id}`, `GET /lobbies/{id}` | `waiting`, `speed_up`, speed-up preview and call (UX-S11) |
| SC-12 | `GET /activity`, `/activity/{id}` (S1, unbuilt) | kinds, rules, `who_decided`, `saved_copy.spend`, `written_while_locked` (UX-S1 to S4) |
| SC-13 | `GET /lobbies/{id}`, `GET /conditions` | `worst_case_exit`; TM-2's conditions (UX-S12) |
| SC-14, SC-15 | 17 (the first milestone) | `unprotected_max_sat`, `capped_by` (UX-S13) |
| SC-16 | — | `while-closed` pulled to Slice 2 (UX-S14) |
| SC-17 | `old_state_published` (11.4) | `host_caught_cheating`, `activity_unverified` (UX-S6) |
| SC-18 | `GET /settings/watching` (the first milestone) | `towers[]`, tower calls, codes WT-5, `notifications` (UX-S7) |
| SC-19 | `GET /factories/{id}/move` (the first milestone) | UX-S15 |
| SC-20 | `GET /factories`, `GET /settings/watching` | `worst_case_exit` (UX-S12), `towers` (UX-S7) |

### 4.2 Proposed spec edits to `spec/local-api.md`

Each is a proposal for the SAFE-lane spec pass; the slice that needs it is given.

- **UX-S1. Activity kinds** (19). Add: `funding_spent_back` (host, S1.5, A6); `funding_sped_up` (host, S1.5, P9); `lobby_dropped_for_room` (member, S1.5, A5; today only the attention item `watch_dropped`); `host_recovery_released` (host, S1.5, the release path of 15.6); `host_recovery_unheld` (host, S1.5, #177); `payouts_published` (member, Slice 2, A9 `payout`); `payment_claimed_on_chain` (member, Slice 2, S2-D3); `tower_answered` (member, Slice 2: a tower's transaction seen confirmed, A11); `member_forced_out` (host and member, Slice 2, A16; host side per member, member side the end of its channel); `spare_swept` (host) and `spare_claimed` (member), Slice 2, A17. Re-mark `leave_alone_started`, `_step`, `_done` and `old_state_answered` from the first milestone to S1.5 and Slice 2, and `paid`, `received`, `payment_failed`, `invoice_made`, `factory_ended`, `moved` and the `show=payments` filter from the first milestone to Slice 2. `moved` with rule `auto_renew` covers renewal (A13). `penalty_taken` stays a value of `exit_ended.ended_how` (`d2:JR-4`), not an activity kind; the activity kind is `old_state_answered` with `params.result`.
- **UX-S2. Rule codes** (19). Add: `host_funding_auto` (A1); `exit_trigger` with `params.trigger` from `exit.md` 6.1 (A9); `watch_budget` (A5); `interim_timeout` (A8, with `auto_from_height`); `funding_deadline` (A6); `auto_renew` (A13, with the setting's version); `old_state` (A10, A11); `host_force_by` (A16, with `host_spare_by` and `host_force_by` heights); `spare_delay` (A17, host side, with S_spare) and `end_date` (A9 `payout` and A17 member side, with E).
- **UX-S3. `who_decided`** (19). Add `the_watcher` and `a_tower`. The interface's "Done by the app alone" filter (`show=by_app`) covers `the_app`, `the_watcher` and `a_tower`.
- **UX-S4. The saved copy of a spend, and the locked mark** (19). `saved_copy.spend`: `{ "txids", "in_sat", "out_sat", "fee_sat", "fee_rate_sat_per_kvb", "destination_index" }`. Entry fields `written_while_locked` (bool) and `chain_checked_at` (a time or `null`). The interface shows an entry with `written_while_locked: true` and `chain_checked_at: null` as "Reported while locked, not yet checked". `GET /activity` gains `?factory_id=` and `?lobby_id=`.
- **UX-S5. `GET /api/v1/schedule` to S1.5, with automatic acts** (16.2). Each item a date (7.2) plus `by_itself: true|false`, `act` (`sign_at_start`, `fund`, `start_lobby`, `spend_back`, `host_recover`, `force_out`, `sweep_spare`, `payout`, `answer_old_state`, `leave_alone`, `renew`, `auto_join`), `actor` (`this_app` or `host`: a host act that touches the person's factory is listed, marked as the host's), `factory_id` or `lobby_id`, `amount_sat` where known, `fee_budget_sat` for a spend (1.2's last column), `stops_while_locked` (bool: the act pauses while the wallet is locked, 4.7), and `condition` (`while_unlocked`, `app_running`, `if_terms_fit`, `fee_coins`, `none`). Dates of kind `unlock_by` are items too. `most_urgent` as specified. The answer is computed from the same plans the engines run, never from separate state.
- **UX-S6. Attention codes** (11.4). Add: `host_recovery_unheld` (at_risk, host, S1.5); `funding_waiting` (host: important, `act_now` in the last quarter with `due`; member: heads_up; S1.5, P9); `exit_step_late` and `exit_step_held_back` re-marked S1.5 (P4); `payment_on_chain` (important, Slice 2); `host_caught_cheating` (at_risk until seen, Slice 2, the poisoned marker, row 114); `activity_unverified` (important, Slice 2); `notifications_off` (recommended, Slice 2); `by_app_done` (heads_up, `activity_id`; raised for a class-S act that moved coins, cleared when seen; policy 1.5); `force_out_late` (at_risk, host, Slice 2, A16 not started or not confirmed by `host_force_by`); `renewal_window_open` and `renewal_last_chance` (LADDERING-DESIGN, with UX-S15); the three tower codes of WT-5 (`no_live_tower`, `tower_behind`, `tower_lost_data`). Interface words owed today for codes the program already raises: `funding_unwatched`, `watch_dropped`, `watch_budget_full` [C: raised at `program/view.c:115-127`; no entry in `web/js/words.js:228-248`].
- **UX-S7. Towers and notifications** (20.2, 20.4). `GET /settings/watching` gains `towers: [ { "id", "name", "address", "run_by": "project"|"you"|"host"|"other", "counting": bool, "state": "live"|"behind"|"not_answering"|"lost_data", "last_live_at", "blobs_held", "blobs_sent" } ]`; `POST`/`DELETE /settings/watching/towers` (fresh sign-in; removing the last counting tower while a balance is above the cap needs `confirm: "unprotected"`). `GET /settings/application` gains `notifications: { "desktop": "on"|"off"|"unavailable", "asked_at" }` and `POST /settings/application/notifications/test`. **A notification says only "Gazpacho needs you: open it"**, with no amount, address, factory or host name, because it can show on a locked desktop (the rule of the locked status, storage 8.6 item 3). The strip's `watching` part gains `towers_live`.
- **UX-S8. Route the recover calls now** (15.6): `RES(…, S1.5)` until P5 step 6, so the interface shows "not in this build" rather than a 404 (audit 1.3). And the lock answer's `host_recovery_pending` with the factories and their next due date.
- **UX-S9. Dates first in 15.6's MUST, and which way an estimate errs** (7.2, 15.6). "Coins come back automatically from block X (about <date>) while the program is unlocked" becomes "Coins come back by themselves from about <date> (block X) while the program is unlocked". 7.2 gains `due_at_earliest` and `due_at_latest` beside `due_at_estimate` (the time at a fast and a slow block rate from the counted tip; the rates are the program's, proposed: one block per 5 and per 15 minutes), and the rule: the interface shows `due_at_earliest` for a must-act-by kind (`unlock_by`, `open_app_by`, `start_leaving_by`, `move_by`, `move_try`, `host_force_by`, the renewal dates) and `due_at_latest` for a from kind (`factory_ends`, coins back, payouts from E).
- **UX-S10. Leave-alone** (16.3). Mark the calls and kinds S1.5 (they are routed `S1` in #136 and #171, audit G4); the preview gains `affects_members` (the members under the leaver's branch who lose the group move) and, in Slice 1.5, `amount_sat_estimate: 0` with `nothing_inside: true` so the screen can say so without inventing it. `exit_progress` gains `started_by` (`you` or `automatic`) and `trigger` (`exit.md` 6.1), and step kind `payout` (DESIGN-2-BUILD 3.4).
- **UX-S11. The stuck funding** (15.2, 15.3, 14.1). Specify what #156 adds: the lobby objects' `waiting` (`{ "since_at", "rate_sat_per_kvb", "deadline": a date, "level": "ok"|"amber"|"red" }`) and the host's `speed_up` (`"handle": "change"|"anchor"|"none"`); `POST /host/lobbies/{id}/speed-up/preview` and `/speed-up` (kind A) answering with the child's fee, rate and the coin spent; the preview warning as a field, `no_speed_up_handle`. `PUT /host/setup` `speed_up_output` stays `not_in_this_release` until the host setup call exists.
- **UX-S12. The worst case on the lobby** (14.1; TM-3). `worst_case_exit: { "planning_rate_sat_per_kvb", "c_e_sat", "c_leave_sat", "with_pins_sat", "commitment_included": false, "fee_budget_share", "tree_rate_sat_per_kvb", "depth_assumed" }` on `GET /lobbies/{id}` and `GET /factories/{id}`, and the fit row `max_exit_cost` (13.4). The conditions (13.1) gain `planning_rate_sat_per_kvb` (TM-3's r, default 1,000 sat/kvB = 10 sat/vB) beside TM-2's `min_tree_feerate` and `max_exit_cost`; `max_exit_cost` is compared with `max(C_E, C_leave)` at that rate (TM-4), which the screen says, since it is not a cap on what the safety duties may spend (1.2). On the factory as well as the lobby: the prior art's "warn when a balance is worth less than its exit" (audit section 4).
- **UX-S13. The cap, said by the program** (17). `GET /payments` `channel` gains `unprotected_max_sat` and `capped_by`: `null`, `no_counting_copy`, `copy_incomplete`, `no_live_tower`, `coinless_claims` (P-1).
- **UX-S14. While-closed for Slice 2** (11.5). `GET /while-closed/{id}` moves from the first milestone to Slice 2, with `found` including payments that finished or went on chain while closed.
- **UX-S15. Laddering in `local-api.md`, if row 137 is confirmed** (from LADDERING-DESIGN's `local-api.md` row, :529). The factory's dates gain kinds `should_migrate_from`, `must_migrate_from`, `renewed_until` and `next_window` (7.2, with the bias rule of UX-S9); attention `renewal_window_open` and `renewal_last_chance` (UX-S6); conditions gain the per-host `auto_renew` (`on`/`off`, with its version, confirmed once at the first join with that host and saved before first use, kind B to turn on) and the fit row `max_move_fee_sat` against the new rung's `move_fee_sat` (13.4); the balance gains `needs_move_sat`, the part of the balance in factories past `should_migrate_from`, shown with its date and never as zero (prior art, Second; audit section 4).
- **UX-S16. The host's forcing in the factory object** (16.1, design 2). `host_view.force: [ { "member", "state": "planned"|"running"|"done"|"late", "from": a date (host_spare_by), "by": a date (host_force_by), "fee_sat_so_far", "progress" } ]` and `host_view.spare: [ { "member", "from": a date, "state" } ]`, from `d2:JR-5` `force_plan`.

### 4.3 Gaps the interface fills without a spec edit

- Words for every code above, in `web/js/words.js`.
- Dates first in `web/js/ui.js` `dates()`.
- The "Done by the app alone" filter widened (SC-12).

---

## 5. The build list

Lanes per the build server's lane rules: SAFE for the journal and anything that spends; FAST for screens and wiring. Every screen piece brings its Playwright tests against `gz-api-fake` (`tests/web/`), with new story lines in the fake backend (`ports/api/fake/fake_backend.c`), and, where a program exists, one case in the real-program walkthrough.

### 5.1 Slice 1.5, now

| Piece | What | Lane | Depends on | Browser and program tests (outcomes asserted) |
|---|---|---|---|---|
| **UX-B1** | **The activity ledger:** a journal record type for entries (closes W3 for the S1 and S1.5 kinds), written in the same batch as each event; `GET /activity` and `/activity/{id}` from the journal; the S1 kinds for A1 to A6, the S1.5 kinds of 15.6 and UX-S1; `saved_copy.spend` | SAFE (journal) | UX-S1 to S4 spec pass | Program: each automatic act yields exactly one entry with its rule and saved copy; a crash between the act's record and the entry is impossible (one batch), shown by `--test-crash-after-record` at that batch: after restart both or neither exist; the saved copy is byte-identical after the lobby and conditions change. Browser: `activity.spec.mjs`: the S1.5 kinds, the filter including `the_watcher`/`a_tower`, a spend's saved copy |
| **UX-B2** | **Factories in the view** (audit G3): `GET /factories`, `/factories/{id}`, `/dates` from the journal, `host_view.recovery` | FAST (views) | — | Program: a live factory listed with its funding and dates; an ended one with `ended_how`. Browser: the existing factory screen against the real program in the walkthrough |
| **UX-B3** | **Home cards and dates first:** "What the app will do by itself" (from `GET /schedule`, UX-S5), Checks, dates first in `ui.js`; words for the missing attention codes (UX-S6, audit G5); `lobby_starts_soon` and `refused_to_sign` raised by the program (audit G5, A4); the date bias of UX-S9 | FAST | UX-S5, UX-S9; UX-B2 | Browser: `home.spec.mjs`: the empty state; a member in a lobby; a host with a factory (the recover line with its date before its height); the host's acts listed apart from the app's; the locked amber condition; each date reads weekday, day, month, time, then block, with the year when not this year; with a fixed tip and clock, a must-act-by date shows the earlier end and a from date the later end. Program: a refusal raises `refused_to_sign` whose `activity_id` opens the matching entry |
| **UX-B4a** | `RES(…, S1.5)` for the three recover routes and `host_recovery_pending` in the lock answer | FAST | — | API: the paths answer 501 `not_in_this_release`, not 404 |
| **UX-B4** | **P5 step 6:** the recover calls (preview binding, kind A, release path), `host_view.recovery`, the host's screens SC-3 to SC-6, the activity writes `host_recovery_*` through UX-B1 | SAFE for the handlers (two reviewers, p5-design step 6); FAST for the screens | P5 steps 4 and 5 (#162, #177); UX-B1; UX-B2 | Program (regtest, `tests/program/recover.py`): Recover now's txids equal the preview's, the ledger balances (82,811 = 17 + 240 + 26 + 82,528 for S1); a stale preview refused; the automatic start writes `host_recovery_started` with `started_by: automatic`. Browser: `recover.spec.mjs`: planned, preview, confirm, progress, done; `preview_expired` re-previews and never resends; `not_yet` shows the date; locked amber; design-2 factory says nothing about coming back |
| **UX-B5** | **P4's screen:** SC-7, SC-8; `leave_alone_*` entries; words for `exit_step_late`, `exit_step_held_back`, `branch_partly_on_chain` | FAST (screen); entries via UX-B1 | #135, #136; UX-B1 | Browser: `leave-alone.spec.mjs`: preview with nothing inside and `affects_members`; confirm with the password; steps through `buried`; late and outbid items; the neighbour's important (never at-risk) item. Program: the S2 walkthrough through the interface (SLICE-1.5-PLAN 1.1 "written walkthrough") |
| **UX-B6** | **P9's screens:** SC-9 for host and member; the speed-up preview and call; `funding_spent_back` and `funding_sped_up` entries | SAFE for the speed-up call (it builds a transaction); FAST for screens | #156; UX-S11; UX-B1 | Program (S7 runs): the child spends only the change; the funding txid unchanged. Browser: `stuck-funding.spec.mjs`: amber then red; the warning never blocks; member wording says "You put in nothing"; spent back recorded |
| **UX-B7** | **S5 and S13 states** on the factory and lobby screens (SC-10, SC-11) | FAST | UX-B2 | Browser: `never-funded.spec.mjs`, `lying-server.spec.mjs`: never "over" while `still_watched`; never Live on one server's word |

**The gate (UX-D1, section 1.7):** before SL2-A4 credits any balance, UX-B1 must carry the writers of every class S or C act that spends or moves coins: A1, A3, A6, A8 (Slice 1.5), and A9, A10, A13, A16, A17 (with their Slice 2 engines). SL2-A4's tests gain "no credit while any such act lacks its writer".

### 5.2 Slice 2, with its engines

| Piece | What | Lane | Depends on | Tests |
|---|---|---|---|---|
| **UX-B8** | Join with R and the worst case (SC-13); the three conditions rows | FAST (`d2:F2`); the refusal is `d2:F1`'s (SAFE) | `d2:F1`, `d2:F2`, UX-S12 | Browser: the T1-4 figures shown exactly (5,100, 10,626 and, with pins, 46,626 sats), with the planning rate beside them; the words "most" or "at most" never appear next to a cost without the rate; the line that the channel's own close is not yet included; a `max_exit_cost` one sat below refused with both numbers |
| **UX-B9** | Receive, pay, payment list and states, refusals (SC-14, SC-15). **This is SL2-E3's screen half**: SL2-E3 owns these screens and builds them to this plan; UX-B8 likewise is `d2:F2`'s screen, not a second piece | FAST | SL2-E2 | Browser: every `reason` of 17 has words; `too_close_to_end` shows the end date; the cap message while no counting copy. Program: SN-1, SN-2 through the interface |
| **UX-B10** | After a restart (SC-16): while-closed for payments; `payment_claimed_on_chain` | FAST (view); entries SAFE | UX-S14, SL2-D3 | Program: SN-3's kills, the restarted party's screen shows the payment done or failed, never both |
| **UX-B11** | The locked watcher's entries (SC-17): `written_while_locked`, the chain check before showing as fact, `host_caught_cheating` | SAFE (the check decides what is shown as fact) | SL2-D1, SL2-B6d, UX-B1 | Program: R2-9 and R2-16 assert the entry's amounts equal the confirmed transaction's; a forged entry (written with the bundle key, no matching transaction) is shown as unverified, never as fact |
| **UX-B12** | Protection (SC-18), the strip's tower chip, notifications | FAST (screens); tower calls SAFE where they change what counts | Tower track (TB-M5, TB E4), UX-S7 | Browser: the headline counts live towers only; a host-run tower listed and not counted; quiet tower warning after a day; notifications off item. Program: a desktop notification's text holds no amount, address, factory or host name |
| **UX-B13** | "What if I disappear?" (SC-20) with the corrected wording | FAST | design 2 credited (`d2:C4`) | Browser: the page names the worst-case fee and never says the host "pays the fees" |
| **UX-B14** | Renewal (SC-19), if row 137 is confirmed | FAST (screens); laddering engines SAFE | track G | Browser: PA-M3's states with dates first; the "miss all three days" text names the C_E figure and never contains "nothing is lost"; a balance past `should_migrate_from` shown with `needs_move_sat`, never as zero |
| **UX-B15** | **Design-2 endings** (SC-2 Slice 2 states, SC-3's forcing card, SC-8's triggers): payout at E, forced out, the spare, `member_forced_out`, `spare_swept`, `spare_claimed`, `payouts_published` written through UX-B1 | FAST (screens); entries SAFE | `d2:W1` to `d2:W3`, H6 (`d2:JR-5`), UX-S10, UX-S16 | Program (regtest, as RD2-4 and SN-4): the payout amount on screen equals the signed payout's output, its txid shown; `ended_how` `paid_at_end_date` and `forced_by_host` each shown with the amount from the confirmed transaction; the host's late forcing raises `force_out_late`. Browser: one sentence per `exit.md` 6.1 trigger |
| **UX-B16** | **The member's lock dialog and `unlock_by`** (SC-6b, SC-1) | FAST | SL2-D1; UX-S5 | Browser: for a member with a balance, the lock dialog shows `unlock_by` with its date first (the earlier end) and what stops; with payments in flight, the extra line; the lock is not sent without `confirm_unlock_by_height` |

---

## 6. The sources compared, point by point

Each row: the source's words (route, at most 15 words) [S]; ours (spec, plan or code); class; the decision row of section 7 where one is needed.

| # | Source | Ours | Class |
|---|---|---|---|
| 1 | 1143/1: clients "can be made to come online via Android or iOS application notification mechanisms" | No notification permission or channel in `local-api.md`; LADDERING-DESIGN 6.3 "desktop notification if allowed" | **GAP** (UX-D7; UX-S7; Slice 2) |
| 2 | docs `#how-it-works/client-migration`: "Your factory is entering its dying period. Come online to migrate." | Renewal window attention codes in LADDERING-DESIGN only, not in `local-api.md` (audit section 4) | **GAP** (with laddering; UX-S7, SC-19) |
| 3 | 1143/1: "they have another chance on the succeeding day" | PA-M3's backup days; LADDERING-DESIGN's should/must dates | MATCH (planned, track G) |
| 4 | docs `#deep-dives/security-model`: "Client comes online once/month · Funds are always safe" | The watch interval, 121 blocks on signet (`exit.md` 4.3); SC-18 says the real away limit | **CONFLICT**, already recorded (Slice 2 plan point 25, rows 106, 156), open until the tower lands. UX consequence: never say "once a month" while no tower is live |
| 5 | 1143/1: "the LSP can simply claim the entire UTXO" (INTERIM-style timeout) | 15.6: the host's automatic recovery at E − 5 − A, preview and "Recover now" (rows 56, 83) | MATCH (INTERIM only) |
| 6 | 1143/26: "the LSP MUST initiate the unilateral exit itself, and pay for the confirmation" | Row 193: the host pays up to R; above R the payee from E; D2B-21 (host reserve) open | DEVIATION, deliberate (row 193) |
| 7 | Our own PA-M6: "Tomato Garden must move your part on chain … It pays the fees." | Row 193 and D2-5: the host may leave fees above R to the member, up to C_E | **CONFLICT** (our draft vs our decision; UX-D6) |
| 8 | 1143/1: if they miss the dying period they "MUST exit the mechanism" | Design 2: the payout pays at E with no action (decision 1; the designer's own 1143/26 inversion) | MATCH (with 1143/26) |
| 9 | docs `#deep-dives/watchtower`: "a client can run several independent watchtowers; only one needs to be alive" | `watchtower.md` 7.2; TB E4; no tower in `local-api.md` (audit G12) | **GAP** in `local-api.md` (UX-S7; Slice 2) |
| 10 | docs `#deep-dives/watchtower`: "a SuperScalar watchtower surfaces a liveness signal" | `watchtower.md` 7.2: "MUST show each tower's state … with the time it was last live" | MATCH in spec (its `local-api.md` half is point 9) |
| 11 | docs `#how-it-works/client-recovery`: "Self-custody is only real if a client can recover without the LSP." | Backup proposal (owner, 2026-12-07): host's copy "never relied on"; SC-18 lists it "not counted" | MATCH |
| 12 | docs `#deep-dives/lsp-misbehavior`: "detection writes a persistent 'poisoned' marker for that LSP" | Row 114: close, plus the marker (SL2-B6d); `trouble[]` has `host_caught_cheating`; no attention code | DEVIATION, deliberate (close, not halt; row 114); its missing attention item is proposed in UX-S6 |
| 13 | docs `#blip-56/overview`: "all HTLCs must resolve before the factory's CLTV timeout expires" | Design 2 resolves in the member's favour at E (Slice 2 plan point 14) | CONFLICT already decided (ours); the UX shows `too_close_to_end` with the end date |
| 14 | 1143/16: "participants MUST drop the construction onchain" | S2-D3 (row 206): SL2-D3 in Slice 2; no activity kind or attention item for it | **GAP** in `local-api.md` (UX-S1, UX-S6); the plan itself MATCHes |
| 15 | 1143/1: after a sibling exits, members "can no longer cheaply purchase additional inbound liquidity" | `branch_partly_on_chain` for neighbours; nothing on the leaver's preview | **GAP** (UX-S10 `affects_members`; S1.5) |
| 16 | docs `#how-it-works/force-close`: "Force-close is the last resort." | 16.3 `cheaper_ways`; SC-7's "Cheaper: wait" | MATCH |
| 17 | 1143/1: "it is only O(log N) transactions for a single client to exit" | 16.1 `exit.transactions`, `blocks`; SC-7 shows both | MATCH |
| 18 | 1143/16: clients "may not have onchain UTXOs with which to pay for unilateral exit" | `fee_cover`; anchor-only children; P-1 cap; SC-7, SC-13 say it | MATCH |
| 19 | Prior art PA-R1: "Show 'Renew by Tue 9 Dec, 14:00' … never a block height" | 15.6 MUST: "from block X (about <date>)"; `ui.js:248` height first | **CONFLICT** (our spec vs our UX decision; UX-D4) |
| 20 | Concept H: "Each automatic act names who decided and the rule that allowed it" | 19 specifies it; nothing written [C: `program/api.c:386-390`] | **CRITICAL** (UX-D1) |
| 21 | Concept H: Home "What the app will do by itself" | Not built [C: `web/js/home.js`]; no call lists armed acts | **GAP** (UX-S5, UX-B3; S1.5) |
| 22 | Storage review F5: locked-watcher entries forgeable with KB | No rule for showing them (audit G7) | **GAP** (UX-D3; UX-S4; Slice 2) |
| 23 | `watchtower.md` 7.2: a counting copy is not the host's | TB WTB-17; SC-18 | MATCH |
| 24 | Decision 17c: the member sees "a waiting status" for a stuck funding | #156: no view field; no screen (audit G8) | **GAP** (UX-S11, UX-B6; S1.5) |
| 25 | `local-api.md` 15.6: "MUST NOT say that coins come back automatically at the end" for design 2 | SC-3 design-2 state | MATCH |
| 26 | Row 193: "show each member its worst-case exit cost before joining, and let it refuse" | `d2:F1`, `d2:F2`; SC-13 | MATCH (planned) |
| 27 | Prior art: "warn when a balance is worth less than its exit" (bark's should_refresh) | Only on the join screen (TM-3) | **GAP** (UX-S12 on the factory; Slice 2) |
| 28 | Prior art PA-R3; designer 1242/2 via prior art: balance and limit "in close proximity" | 17 `can_send_sat`, `can_receive_sat`; SC-14 | MATCH (planned) |
| 29 | Owner 2026-12-07: "every user is verifying everything on chain" | SC-17: an answer shown as fact only after the chain check; SC-10: Live only on two operators | MATCH |
| 30 | `local-api.md` 4.7: "A locked Slice 1 wallet watches nothing"; SL2-D1 changes it | SC-17, SC-18 | DEVIATION deliberate (S2-D5, row 208: the watcher runs while locked) |
| 31 | `local-api.md` 16.3 marks leave-alone the first milestone; #136 routes it S1 | P4 is Slice 1.5 | **UNCLEAR** (UX-D8; spec re-mark) |
| 32 | P5 #177 adds `host_recovery_unheld`; spec has no such code | — | **UNCLEAR** (UX-D9; UX-S6) |
| 33 | Arkade (prior art): "Renewal stops when your app stops." | SC-1's condition "Keep the app open"; the notification (UX-D7) | MATCH |
| 34 | 1143/26: "the LSP must initiate the unilateral exit itself, and pay for the confirmation" (the host's forcing duty); owner decision 1: "The host must force silent members out before the end date" | H6 and `d2:JR-5` build it; draft 1 of this plan and the audit's A1-A15 left it out of the policy, the screens and the spec edits (revuxa M1) | **GAP** (UX-D14; A16, J16, SC-3, UX-S16, UX-B15; Slice 2) |
| 35 | `spec/exit.md` section 0: "The end date is safe for a member; doing nothing at all is not." | Draft 1 said a missed renewal loses "nothing" (revuxb M1); now J15, SC-19, Q3 name C_E and ask for a watcher until the end | MATCH (after fix round 1) |

**Counts over 35 points**, each counted once, under the class that needs action: **MATCH 15** (3, 5, 8, 10, 11, 16, 17, 18, 23, 25, 26, 28, 29, 33, 35); **DEVIATION 3**, all deliberate with their rows (6 row 193, 12 row 114, 30 row 208); **GAP 10** (1, 2, 9, 14, 15, 21, 22, 24, 27, 34); **CONFLICT 4** (4 and 13 already decided in earlier plans; 7 and 19 new, UX-D6 and UX-D4); **CRITICAL 1** (20, UX-D1); **UNCLEAR 2** (31, 32). None of the deviations is by accident.

---

## 7. Decisions, tagged

Form: `[TAG] title — designer/docs position (route, quote) — our position (spec/code ref) — options — recommendation and reasoning — revisit — code: now / later (which slice) / never`.

- **UX-D1.** `[CRITICAL] No member balance until every automatic spend writes its entry — concept H: "Each automatic act names who decided and the rule that allowed it"; local-api.md 19: entries "in the same batch as the record of the event they describe" — built: none [C: program/api.c:386-390]; A1 to A6 run today unrecorded, A8 in #162/#177 logs only (audit section 2) — options: (a) build the ledger now (UX-B1) and keep the zero-balance gate shut until every act of class S or C that spends or moves coins writes its entry (1.7: today A1, A3, A6, A8, A9, A10, A13, A16, A17), defined by that property so a later act is covered too; (b) accept log lines until 1.0.0; (c) record only spends, not signatures — (a): a person who cannot see what the app spent alone cannot check it, and the owner's principle is that members verify everything; (b) leaves Slice 2's money paths without a trace; (c) drops the saved copy a refusal and a signature need — revisit if journal record numbering (W3) blocks UX-B1 (then the gate waits, nothing ships unrecorded) — code: now (UX-B1, S1.5); the gate in SL2-A4 (Slice 2).`
- **UX-D2.** `[OPTIONS] Where the "before" list comes from — concept H's Home card; no call lists armed acts — local-api.md 16.2 reserves GET /schedule (1.0.0) "every date across all factories" — options: (a) pull /schedule to S1.5 with by_itself items, computed from the engines' plans; (b) a new /automatic call; (c) the interface derives it from factories and lobbies — (a): one call, already reserved, and computed from the same plans the engines run so the card cannot promise what the engine will not do; (c) would make the interface invent rules, against "the program decides; the screens show" — revisit if /schedule's 1.0.0 shape conflicts — code: now (UX-B3).`
- **UX-D3.** `[OPTIONS] Showing what the locked watcher reports — storage review F5: entries written while locked can be forged with KB — local-api.md: no rule (audit G7) — options: (a) show as "reported while locked, not yet checked" until the wallet finds the matching confirmed transaction, then as fact; (b) hide until unlock and check; (c) show as fact — (a): the person learns at once that something happened (an at-risk event must not wait), and nothing unverified is presented as fact; (c) lets a thief with KB plant a false story — revisit if the watcher gains a key of its own that KB cannot reach — code: Slice 2 (UX-B11).`
- **UX-D4.** `[CONFLICT] Dates first in 15.6's MUST — prior art PA-R1: "Show 'Renew by Tue 9 Dec, 14:00' … never a block height"; audit G10 — local-api.md 15.6: "Coins come back automatically from block X (about <date>)"; web/js/ui.js:248 leads with the height — options: (a) date first, height in brackets, spec edit UX-S9; (b) keep the spec's order — (a): the date is what a person plans by; the height stays one tap away under "Where this date comes from" — revisit never — code: now (UX-B3, UX-B4).`
- **UX-D5.** `[OPTIONS] "Recover now" and the automatic start on one screen — P5 D28 (row 83): automatic recovery always on, no setting; 15.6: a preview and kind-A confirm — options: (a) one card: the planned date with "Recover now"; (b) a separate "automatic recovery" toggle — (a): there is no setting to show (D28), and a toggle that does nothing would mislead — revisit at #508's re-import, when 15.6 is removed — code: now (UX-B4).`
- **UX-D6.** `[CONFLICT] Our own draft says the host "pays the fees" — designer 1143/26: "the LSP MUST initiate the unilateral exit itself, and pay"; our row 193: the host pays up to R, above R the payee from E; DESIGN-2-BUILD D2-5 and D2B-21: a host can leave C_E to the member — prior art PA-M6: "Tomato Garden must move your part on chain … It pays the fees." — options: (a) correct the wording: the host "should", the member "can't count on it", the payout pays, "you may pay up to <C_E> in fees"; (b) keep the designer's wording — (a): a member must not plan on the host's good behaviour (trust principle, owner 2026-12-07); the number is the member's own worst case, shown at join — revisit if the owner answers D2B-21 (a), host reserve ≥ C_E: then the sentence can say the host's reserve covers it — code: Slice 2 (UX-B13, UX-B14); no code before.`
- **UX-D7.** `[OPTIONS] How the app tells a person it needs them — designer 1143/1: "can be made to come online via Android or iOS application notification mechanisms"; docs client-migration: a push notification — local-api.md: none; 4.3 already has the program send a desktop notification over the session D-Bus for the first-run code — options: (a) the program sends desktop notifications itself (works while no tab is open), with a permission state in settings/application; (b) the browser's Notification API (only while a tab is open); (c) both — (a), with (b) as a fallback where D-Bus is absent: the program runs without a tab, and the moments that matter (a renewal window, a late step) come when no tab is open; nothing leaves the machine — revisit with a phone build (then the platform's push, through no third party that learns the wallet's factories) — code: Slice 2 (UX-B12).`
- **UX-D8.** `[UNCLEAR] Leave-alone's release mark — local-api.md 16.3: 1.0.0; SLICE-1.5-PLAN P4 and #136/#171: built and routed now — options: re-mark S1.5; keep 1.0.0 and route as RES — re-mark S1.5 (UX-S10), the safer reading since the code already serves them — revisit never — code: spec only.`
- **UX-D9.** `[UNCLEAR] host_recovery_unheld — #177 logs it; local-api.md has no code — options: an at_risk attention code and activity kind; a log line only — attention plus activity (UX-S1, UX-S6): a stalled recovery is the host's money, and the policy says a stall is never only a log line — revisit never — code: now with UX-B4.`
- **UX-D10.** `[OPTIONS] The leaver's effect on its branch — designer 1143/1: branch members "can no longer cheaply purchase additional inbound liquidity" — 16.3 preview says nothing of it — options: (a) affects_members on the preview, one sentence; (b) nothing — (a): the leaver should know it costs others something; it changes nothing the leaver may do — revisit never — code: now, small (UX-B5).`
- **UX-D11.** `[OPTIONS] The penalty fee note on Protection — row 209 (owner's call): penalty ladders or one rung — options: say what is pre-paid and what a fee spike would do, under whichever answer; say nothing — say it (SC-18): under the fail-closed one rung, a spike while away can make an answer late, which loses money; the person should know — revisit at the owner's answer — code: Slice 2 (UX-B12).`
- **UX-D13.** `[OPTIONS] Which way an estimated date errs — designer: silent; prior art PA-R1: a date, not a height; revuxb M4 and its decision report — local-api.md 7.2: one due_at_estimate, method unstated — options: (a) one average-rate estimate; (b) the earlier end for a date to act by, the later end for a date something happens from, both "about"; (c) show a range — (b): blocks often come faster than ten minutes apart, so an average date for a deadline can be hours late, and the person plans by the date; (b) fails closed (the person acts early, never late); (c) is honest but harder to read — revisit if testers find the ranges of (c) clear, or if the owner prefers average dates — code: now (UX-S9 spec edit, UX-B3).`
- **UX-D14.** `[GAP] The design-2 host's forcing and the spare — designer 1143/26: "the LSP must initiate the unilateral exit itself, and pay for the confirmation"; owner decision 1; decision 2b (members' wallets claim the spare at E if the host is late) — ours: H6, d2:JR-5 force_plan, ended_how forced_by_host (d2:JR-4); no local-api object, activity kind or screen — options: (a) treat forcing (A16) and the spare sweeps (A17) as class S acts with their own kinds, rule codes, schedule items, host_view.force and a late item; (b) leave them to the exit engine's progress only — (a): they spend coins and end members' channels without a click, so the policy's record and before/after rules apply; the host must see who it must force and by when, because a late start costs it its part of the channel (H20) — revisit never — code: Slice 2 with H6 (UX-S16, UX-B15).`
- **UX-D15.** `[OPTIONS] Money in a factory that must be renewed — prior art (Second, via the audit): "needs refresh" money never shown as zero — LADDERING-DESIGN 6.3 shows both amounts for left_behind only — options: (a) needs_move_sat on the balance with its date; (b) count it in the balance without a mark — (a): the balance stays whole and the person sees which part needs action and by when — revisit with LADDERING-DESIGN's local-api pass — code: with track G (UX-S15, UX-B14).`
- **UX-D12.** `[OPTIONS] Slice 1.5 wording for a member's ending — local-api.md 16.1: ended_how = host_timeout for a member — options: "Your host took back the factory's coins at its end date. You were owed nothing, and nothing was lost."; or a technical "host timeout" — the plain sentence, only while the factory is INTERIM; under design 2 the same ending cannot happen — revisit at #508 — code: now (UX-B2, UX-B3).`

---

## 8. Questions for the owner

Short, each with options and a recommendation. Two questions already open elsewhere are listed only for what they change on screen.

1. **Adopt the automation policy (section 1)?** It lets the app act alone only on an earlier yes or a fixed safety rule, records every act with who decided and a saved copy, shows armed acts on Home with their dates, and keeps member balances off until every automatic spend is recorded.
   (a) Adopt as written. (b) Adopt, but allow Slice 2's signet runs to credit balances while only log lines record automatic spends. (c) Not now.
   **Recommendation: (a).** It costs one Slice 1.5 piece (the ledger) and nothing a person sees as friction.
2. **How should Gazpacho tell you it needs you?** (a) Desktop notifications sent by the program itself, asked for once with the reason, works with no browser tab open. (b) Browser notifications only, while a tab is open. (c) No notifications; the Home card and the strip only.
   **Recommendation: (a)**, with (b) where the desktop has no notification service. Nothing leaves your computer.
3. **Renewal by itself, if laddering is pulled forward** (row 137). (a) On by default per host, confirmed once at your first join with that host, only inside your conditions and fee cap (LADDERING-DESIGN 6.2). (b) Ask every month. (c) Off by default.
   **Recommendation: (a)**: under design 2 a missed renewal never costs the balance, but it does cost time and up to C_E in fees (5,100 sats in the example), and the wallet or a tower must keep watching until the end date; asking every month is what the designer's laddering tries to avoid.
4. **Already open, here for the screens only.** *Several pre-signed rates on the member's own transactions* (Slice 2 plan Q2, which covers both row 209, penalty ladders, and row 218, the member's commitment at several rates): the Protection screen states what answers to old states are pre-paid at, and that a spike while away could make one late under one rung. *Tower timing* (row 204, Slice 2 plan Q1): until a tower or an off-device copy acknowledges, receive screens say "You can receive up to 1,000 sats until a copy is saved off this computer". The screens work under every answer; no new choice is asked.

---

## 9. Self-review against the specs and the owner's decisions

Read against `spec/local-api.md`, the two slice plans, DESIGN-2-BUILD, the register rows cited, and every owner decision in the owner-decisions file. Found and fixed in this draft:

1. **PA-M6's wording relied on the host paying** (owner's trust principle, row 193, D2B-21). Corrected in SC-19, SC-20; UX-D6.
2. **The first outline let the Home card be built from the interface's own reading of lobbies and factories.** That breaks "the program decides; the screens show" and could promise acts the engine will not do. Changed to `/schedule` from the engines' plans (UX-D2).
3. **The first outline named the activity kind `penalty_taken`** (from the Slice 2 plan). `penalty_taken` is `exit_ended.ended_how` in `d2:JR-4`; the activity kind is `old_state_answered` (19). Fixed in UX-S1.
4. **The first outline offered a host toggle for automatic recovery.** D28 (row 83) says always on, no setting. Removed (UX-D5).
5. **A member speed-up button for a stuck funding** was considered. Decision 17c makes speed-up host-only, and members bring no coin. Not offered; the member's screen says they need do nothing.
6. **"Once a month"** from the docs' security model was close to entering SC-18. It conflicts with the watch interval (point 4). SC-18 states the real away limit instead.
7. **Fee rates.** Every pre-signed transaction and every wallet transaction drafted here pays 0.1 sat/vB (the project rule; owner). Three figures are above it, each on purpose: the member's *planning rate* of 10 sat/vB for the worst case (DESIGN-2-BUILD 3.3); a penalty's one rung at `htlc_protect_rate` (10 sat/vB proposed by the Slice 2 plan, a spec value, not the program's choice); and the speed-up of a stuck funding and the release of a held sweep, which by definition pay above the rate that got stuck, and start at the lowest rate the servers relay (SC-6, SC-9; draft 1's example of 5 sat/vB is gone, a-L5, b-N2).
8. **Mainnet.** No screen offers it (`local-api.md` 20.1).
9. **No key handover, no "staking"** (owner decision 3 Q4; 15.6). None in any wording.
10. **Owner decision 3, no multiple pre-signed rates.** The Protection note under option (a) of row 209 describes a ladder only as the owner's possible answer, not as built.

Checked and consistent: decision 4 (no role question; hosting screens are ordinary areas); decision 5 (`covered_sat` stays reserved for 1.0's receiving-room phase; no coverage figure shown in Slice 2); 16.1's rule never to say "over" while `still_watched`; 17's "receiving needs the app open". **Draft 1 claimed to keep 11.5's rule never to say "nothing is lost" and broke it twice** (J15, SC-19; revuxb M1). Fixed: no screen of this plan says it for a member who holds or held a balance. The remaining uses of "nothing was lost" (J1, SC-2, SC-11, UX-D12) are Slice 1.5 cases where nothing of the member's was ever inside, so they are literally true.

### 9.1 Fix round 1 (reviews revuxa and revuxb of `b25d012`)

Every Medium is fixed; every Low and Nit is taken. One is taken in a different form, as noted.

| Finding | Fix |
|---|---|
| a-M1 host forcing, spare sweeps not covered | A16 and A17 in 1.2; J16; SC-1 and SC-3 host rows; UX-S1, S2, S5 (`force_out`, `sweep_spare`), S6 (`force_out_late`), S16; UX-B15; point 34; UX-D14 |
| a-M2 payout at E and other triggers have no "after" | J17; SC-2's Slice 2 table (payout published, confirmed, forced out, old state answered, one sentence per `exit.md` 6.1 trigger); SC-8 "started by"; UX-S10 `exit_progress.trigger`, `payout` steps; UX-B15 with outcome tests |
| a-M3 gate narrower than its principle | 1.7 and UX-D1 define the gate by property (every class S or C act that spends or moves coins), list A1, A3, A6, A8, A9, A10, A13, A16, A17; 5.1's gate line |
| a-M4 "after" items not specified | 1.5.1 reworded: the Activity entry is the whole "after" for classes C and H (11.4's `record`); class S acts that moved coins raise `by_app_done` (UX-S6) |
| a-M5 join screen understates the worst case | SC-13 shows the pin figure (46,626 sats) and says the channel's own close is not yet included; `commitment_included` in UX-S12; UX-B8 asserts 46,626 |
| a-M6 renewal has no spec edits; `needs_move_sat` dropped | UX-S15 (dates, attention codes, per-host `auto_renew`, `max_move_fee_sat` fit row, `needs_move_sat`); SC-19; UX-D15 |
| b-M1 "nothing is lost" on a missed renewal | J15, SC-19, Q3 and this section reworded; UX-B14 test; point 35 |
| b-M2 "the most you might pay" is not a cap | SC-13 retitled with the planning rate and the safety duties' fee budget; 1.2's "How much it may spend" column (`exit.md` 6.4, open point 8); the Home card shows it (1.4, `fee_budget_sat`); UX-B8 test; UX-S12 says `max_exit_cost` is not a cap on safety spends |
| b-M3 member lock: `unlock_by` and what stops | SC-1 row; SC-6b lock dialog; J18; `stops_while_locked` and `unlock_by` items in UX-S5; UX-B16 |
| b-M4 no rule for which way an estimate errs | Section 3 rule; UX-S9 (`due_at_earliest`, `due_at_latest`); UX-D13; UX-B3 test |
| a-L1 `refused_to_sign` not raised | UX-B3, with a test that its `activity_id` resolves |
| a-L2 G9 and `payout-indexes/clear` | Out of scope, said in section 10 |
| a-L3 SC-4 errors | One line each in SC-4 |
| a-L4 missing "nothing to do" states | SC-5, SC-8, SC-12, SC-16, SC-19 |
| a-L5, b-N2 rates above 0.1 | Item 7 above; SC-9 and SC-6 examples |
| a-L6 overlap with SL2-E3, `d2:F2` | UX-B9 is SL2-E3's screen half; UX-B8 is `d2:F2`'s screen |
| a-L7 the first-milestone payment kinds | Re-marked for Slice 2 in UX-S1 |
| a-L8 example channel sizes | One channel size throughout: T1's 100,000 sats (Slice 2 plan S2-D10), so the cap of 1,000 sats is consistent; concept H's larger example amounts scaled down |
| a-L9 "nothing is lost" next to a fee | As b-M1 |
| a-L10 C_E "taken from the payout" | **Taken as a rewording**: SC-13 now says part is paid from the payout when it is collected and the leaf transaction's part needs a coin on chain or waits for low fees (DESIGN-2-BUILD D2-5 and TM-3: the leaf transaction comes before the payout exists) |
| a-L11 planning rate has no spec edit | `planning_rate_sat_per_kvb` in UX-S12 |
| a-L12 Q2's scope; "200 sat/vB" unsourced | Q4 names rows 209 and 218; the number is gone from SC-18 |
| a-Nits `auto_join`, `force_out` in UX-S5; SC-20 calls | Added |
| b-L1 Slice 1.5 leave-alone gains nothing | SC-7 leads with it; "Cheaper: wait" above the button |
| b-L2 SC-11 "keeps watching" vs A5 | SC-11's "No longer watched" state |
| b-L3 notification contents | UX-S7: "Gazpacho needs you: open it" only; UX-B12 test |
| b-L4 stalled spend-back | SC-9 rows for host and member |
| b-L5 host acts in the app's card | 1.4 item 1, SC-1, UX-S5 `actor` |
| b-N1 two heights for one moment | SC-4 now block 334,175, as SC-3 |
| b-N3 no year | Section 3 rule; dates in 2027 carry the year |

---

## 10. What this plan did not check

- Nothing was built or run. The browser tests are named, not written.
- 1242/1 was read verbatim only for its first half; nothing here depends on its second half. 1242/2 is cited only through the prior-art explainer.
- The fake backend's story lines needed for each new browser test were not designed.
- Whether `GET /schedule` can be computed cheaply from the engines' plans at every status refresh.
- The exact P9 fields (#156 is open and may change them); UX-S11 follows its description, not its final diff.
- Tower fields follow open PR #163 (TOWER-BUILD draft 3), not a merged spec.
- **Out of scope** (a-L2): audit G9 (`POST /wallet/passphrase/suggest`, S1, no route; the interface draws the words itself) and audit 1.3's unrouted `POST /payout-indexes/clear` (the first milestone). Neither is a Slice 1.5 or Slice 2 journey; both stay with the audit's Slice 1 Lows.
- The fast and slow block rates of UX-S9 (5 and 15 minutes) are proposed, not measured.
