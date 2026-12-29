# The host's recovery in a design-2 factory (solo tree)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane. 2026-12-28, job hostrec; 2026-12-29, first fix round after two reviews (rev443a, rev443b); D-b9b3-9, taken as yes by D-chat-57: no design-2 factory is funded until its host can always get its own coins back. It answers `docs/LIFECYCLE.md` E5, 4.3 and L-8, roadmap G4 and `spec/exit.md` E-5 and open point 40 for the solo tree. The specifications govern; where this note departs from one, a row in section 7 says so.

**In one paragraph.** Under design 2 nothing of the host's comes back by waiting: from the end date E every shared output still unspent pays the members their whole capacity. The host gets its own coins back by closing with everyone, or, member by member, by publishing the tree path and then **its own latest commitment** of that member's channel, before E. Every one of those transactions is already signed and held when the factory goes Live. The commitment puts the host's part in an output only the host can spend, with no end date. Spending that output needs a signing purpose the signer does not have yet (section 6).

## 1. Sources

- **The designer.** The host "***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree" [1143/26:18]. "If the client disappears afterward, the LSP can always publish the timeout-tree path to that channel before the timeout" [1242/1:392]; reaching into the channel "also forces the LSP to publish its commitment transaction before the end-of-lifetime" [1242/1:441]. With every member's cooperation the host reclaims at once, "even before the timeout", and "partial unilateral exit" reclaims "subsets" [1143/16:229-233].
- **Our specifications.** `exit.md` 3.1a (spend rules), 4.4a (dates), 7.2 to 7.4 (E-5, H-1), section 9 (H6, H7, H15, H19, H20); `safety-rule.md` H22; `channel.md` 4; `UPSTREAM-COMPARE.md` X-12 (upstream has no automatic host sweep either); `SPARE-LIQUIDITY.md`.
- **Races.** A race at E is over the host's penalty only, never the member's balance b (`KNOWLEDGE-BASE.md` 9, O1 to O4). So a late host loses capacity less b, and a member loses nothing.

## 2. Every output that holds the host's money

T1-4: 4 members, `channel_sat` 100,000, R = 0.1 sat/vB, depth 2, member balances b.

| # | Output | Host's part | Host's way to it, before E | From E |
|---|---|---|---|---|
| R0 | The funding's own wallet inputs, while the funding is unconfirmed or was replaced (a funding that ended without members) | all | the wallet's key; the spend back (built, 0x0403) | the same |
| R1 | Funding output, 401,783 | 401,783 less every b | the cooperative close (built, `core/close`); else the root | the distribution pays the members everything |
| R2 | Each root or node output into a node, 200,763 | that less the b's below | that node | its tree payout pays the members below |
| R3 | Each channel output, 100,253 | that less b | **the host's latest commitment** (held, co-signed, H19) | the channel payout: 100,000 to the member |
| R4 | The host's commitment, its delayed output: 100,000 less b | all | the host alone, W = 144 blocks after the commitment confirms | the same: **no end date** |
| R5 | The host's commitment, a payment it offered | the payment, if it times out | HTLC-timeout, then as R4 | the same |
| R6 | The host's commitment, a payment it received | the payment, with the secret | HTLC-success before the member's timeout, then as R4 | the same |
| R7 | A member's **latest** commitment: the host's `to_remote` | all of it | the host alone, one block after it confirms, no deadline | the same |
| R7a | A member's **latest** commitment, a payment **the host offered** | the payment and its 330, if the member never shows the secret | the host alone, directly (no second-stage transaction), from `cltv_expiry`. **Deadline: at once from there**, since until that claim confirms the member can still take the output with the secret. If it does, the host reads the secret from the member's transaction; for a payment it had forwarded it needs the one or the other before the incoming payment's own expiry | the same: E does not touch it |
| R7b | A member's **latest** commitment, a payment **the host received** | the payment and its 330, with the secret | the host alone, directly, with the secret, one block after the commitment confirms. **Deadline: confirmed before `cltv_expiry`**; from there the member's timeout can take it | the same |
| R8 | A member's **revoked** commitment | everything on it, its payments too | R7's output, and the penalty on the rest before the member's delay W_host | the same |
| R9 | The cooperative close's host output | all | already in the host's wallet | the same |
| R10 | Each 240-sat anchor | none, once published | anyone; the anchor-only child spends it as fee | the same |

- **The spare liquidity does not exist in the solo tree** (`exit.md` 3.1a). Only leaf-pair factories have it (host alone, 144 blocks after the leaf transaction, before E). None was ever funded under design 2, so its sweep is not planned (D-hostrec-10).
- **After the members are paid at E nothing is left for the host:** a payout has no host output; the rounding goes to the first member or to the fee.
- **The member's output** on the host's commitment is the member's; the host never touches it. It is max(b, 330) for b > 0; at b = 0 there is none.
- **Who claims a payment, and in which part.** Always the host, by its own key: on its own commitment through a second-stage transaction the member has already signed (R5, R6), on the member's by one direct spend (R7a, R7b; `channel.md` 4.3, 4.4). All four are **part 4** and need 0x0615's payment half. **The member chooses which commitment confirms**, so part 4 is not done until it covers both pairs. None of the four has to do with E: their dates are the payments' own, and they can fall long before it. `gz_xhr_where` says how many payment outputs are on the commitment that confirmed, and its `value` never counts them.

**What a full recovery costs.** Members gone, b = 0, T1-4: 401,783 funded; three tree transactions at 17 sat, four commitments at 13 sat, seven anchors of 240: **1,783**. The host's four delayed outputs hold **400,000**. Less the later sweep's own fee, that is every satoshi of the host's.

## 3. What the host publishes, and by when

For member m, with n_host missing transactions (its tree steps and the commitment), signet constants B 3, A 6, M_host 8 (`exit.md` 4.4a):

| Date | Height | At depth 2 |
|---|---|---|
| Notice due (D-hostrec-3) | E_wd − 144 − 1,008, or at once | |
| **Last notice that still allows a start**, for a host first awake late | `host_force_by(m)` − 144 | **E − 172** |
| First start: the wind-down's end, the notice 144 blocks old | E_wd | at most E − 28 |
| **Last start**, `host_force_by(m)` | E − (B − 1) − n_host·A − M_host | **E − 28** |
| The commitment confirmed, to be buried before any payout can be mined | E − (B − 1) | E − 2 |

**Every date above is judged by T_dl** (`exit.md` 4.6), never by one server's tip. The engine does not compute it: the caller gives it (`gz_xhr_view_t.t_dl`), beside the counted tip, which is used for depth only. Without it nothing is decided and an alert is raised at every round for each member not yet started; a recovery that has started goes on.

1. The notice, saved before it is sent. That it was sent is saved too: a host cut off between the two gives it again, and the lead counts from then. No end-of-life start comes before it.
2. The start, saved before the first broadcast. The channel stops, saved, before its commitment goes.
3. The root; then each node on m's path once its parent is confirmed (TRUC allows one level at a time). Members share steps.
4. The commitment, once its last tree transaction is confirmed, checked against the journal at every send (section 4).
5. The same bytes again at every block until the commitment is 144 deep.

**The last start holds only for a host whose notice is 144 blocks old by then.** One that is first awake after E − 172 (depth 2) cannot start at all, since the lead is never shortened in T_dl, and loses the capacity less b of every member still in, though the last start itself has not passed (D-hostrec-3).

**If the host is late, it loses the penalty only:** at `host_force_by(m)` without a start it records `end_loss` (capacity less b) and starts nothing for m (H6). The record is withdrawn if it proves false (D-hostrec-12). A recovery started in time and still unconfirmed at E goes on: from E it races m's payout for the same penalty, and m gets at least b either way.

**The start has almost no slack (D-hostrec-2).** 4.4a starts forcing *at* `host_force_by`, and no later: one block. The placement allows E_wd to equal it. A host that is off for that block loses every capacity. This part starts at E_wd; E must be placed later than the minimum for that to give room.

## 4. What goes wrong, and the answer

| Case | Answer |
|---|---|
| Every member vanishes | Nothing needs a member: all of section 3 is signed and held |
| A member never signs (a close, a move) | The same; it cannot stop the path or the commitment |
| A restart at any point | State saved before each send; the bytes come from the tree and the journal; a start re-reads both and sends again |
| A reorganisation | Heights are read again at every tip; an unconfirmed step is sent again; nothing is settled below 144 blocks |
| A dropped or replaced broadcast | The same bytes at every block |
| A source that is late or lies about the tip | It moves no date: those follow T_dl. It never causes a wrong spend, and a "confirmed" step is still sent again. A lie about a spend can cost blocks, and one that holds past the last start costs the penalty. A host should ask its own node |
| T_dl itself was wrong for a while | Too high before the last start: the notice, or the start, comes early. Too high past the last start: a loss is recorded, and withdrawn when T_dl comes back; the notice is then given with its whole lead. Below the notice's height: D-hostrec-13. No case leaves the notice out. **What the engine cannot repair by itself**, three cases: it is low at the notice; it is low twice running, at two heights; it is too high in every second block. The first two shorten the true lead, the third holds the start back. The caller's contract (section 4.1) lets none of them reach the engine |
| Fees above the prepaid rate | The anchor-only child (no signature): 257 sat for a 167 vB step and its 65 vB child. Above it, a child from the host's wallet: part 5. The engine reports the shortfall. A pre-signed fee is never refused by the fee cap (FC-0) |
| The host's own revoked commitment | Never sent. The journal is read again before every send: the commitment must be the latest completed, above every number whose secret left, the channel stopped and not behind, and H22's answer yes |
| A member publishes its latest state | R7: the host's main part is in `to_remote`, out of reach of E, and part 1 ends there. **Its payments do not end there:** R7a and R7b, each with its own deadline (part 4) |
| A member publishes an old state | R7 of that state is still the host's; the penalty on the rest is part 6. An alert at the first sight, however deep it is by then. Not possible while the zero-balance gate holds: only commitment 0 exists |
| The host's journal cannot show its commitment is the latest (H22) | Nothing starts for that member, with an alert at every tip; the loss is recorded after the last start |
| The funding is replaced | R0 |
| Someone else's spend of a tree output | Only a payout from E is possible; the loss is recorded once it is 144 deep |

### 4.1 What the program passes as T_dl

`core/exit/exit_tdl.c`, held by `tests/exit/test_exit_tdl.c`. It is the program's only source of a date.

**From what.** (1) The tip the program's chain view counts: two servers of different operators agree, or the host's own node answers; the header's hash and proof of work are checked. (2) The time in that header. (3) The host's clock. (4) The saved highest counted tip, when it was seen, and how far headers are known to be behind the clock. Never one server's word, never a height from a member.

| Situation | What the engine gets |
|---|---|
| Running, the view at the tip | The formula of `exit.md` 4.6: the tip, and a block per 300 s since |
| After a start or a wake | 0 until the view has reached the saved height again with a fresh header; then the view alone. After GRACE_S (1,800 s) without that, the clock from the saved height: early, never late |
| **Silent servers** | The clock's blocks. By the clock alone the date is brought up to the last start and never past it (`gz_tdl_cap`): what can start, starts; no start is called missed |
| **Lagging servers**, or an own node catching up | A height below the saved one, or one whose header is over two hours old, moves nothing |
| **Lying servers**, too high | One ahead of the clock's own pace and 12 blocks is taken only when it is said again after 1,800 s with nothing else said between. Smaller steps gain no more than the clock would |
| A high lie that was taken | Given up after a day in which every tip said was lower |
| Clock set back | It adds nothing: the view |
| Clock set forward | Too high, so early, for at most a day of blocks that all show the same age; then the view again. Saved, so a restart does not begin the day again |

**The three cases the engine cannot repair** (section 4) are thereby excluded for any lie of one operator, and for lies of all of them that a true word contradicts. **What is left:** all counted sources lying together, undisputed, for 1,800 s (too high) or a day (too low).

**A lead in T_dl is not a lead in blocks.** While servers are silent the clock counts a block in 300 s, twice the true pace, so a 144-block lead can be about 72 true blocks (12 hours). `exit.md` 4.6 chooses that; no money depends on the lead.

## 5. The parts, smallest useful first

Each is about 1,500 to 2,000 lines with its tests, and safe alone. No part turns on funding; the zero-balance gate stays until its own conditions are met.

1. **This part: the coins move out of reach of E.** **Built, #443.** `core/exit/exit_hostrec.c`: the plan from the held solo tree, the dates, the notice, the start, the path, the check of the commitment at every send, the saved state, alerts, the list of the host's outputs with the height each can be spent from. `core/channel/chan_hostpub.c`: the signed commitment rebuilt from the channel's saved state, its signature verified. The chain model and a regtest (section 5.1). **No program calls it** (ctest `hostrec_unreachable`).
   [MILESTONE-ONLY] MT-86, part 1 of the host's design-2 recovery, built as pure cores. Here: this item. Real 1.0: the host's node runs the engine for every design-2 factory it funds, then the sweeps. Designed: `docs/design-2026-12/HOST-RECOVERY.md` section 5, parts 2 to 6.
2. **The program.** The host's engine in the node; the channel's stop on the host's side; the record in the journal; the notice on the wire; the exit plan `exit.md` 6.8 asks for before funding. The zero-balance gate and switch S-A are not touched.
3. **The sweep of R4 and R7** into the host's wallet: needs section 6's purpose. It reuses the sweep engine of #410.
4. **R5, R6, R7a and R7b**, payments in flight, on the host's commitment and on the member's: needs the same purpose's payment half. It must be in place before a design-2 channel carries a payment.
5. **A child from the host's wallet** for fees above the anchor-only child, with the climb of `exit_hostpath.h`: needs the same purpose's child half.
6. **R8's penalty:** 0x0611, planned as S1-16.

**With #440** (`solo4-end-date-walk`, the member's side at E): no shared code. Both touch `core/exit/CMakeLists.txt`, `tools/mutate-exit.py` (its table of tests per file) and `tests/hostile/ctest-manifest.json`, as one added block each. #440 changes `exit_engine.c`; this part does not. The two meet on chain only: a late host commitment against the member's channel payout. #440 lets the commitment through when it pays b and still pushes the payout. **With #410** (the member's sweeps): no shared code until part 3.

### 5.1 What the tests show

- **The model** (`tests/exit/test_exit_hostrec.c`, HH-35): random worlds of T1-4, half with trouble inside the dates' allowances, half with anything at all: reorganisations, a restart around any save or send, lost broadcasts, sources that are late or lie about spends and the tip, a T_dl that is too high, low or missing for a round, an older journal restored, members publishing any transaction of theirs. After each, every satoshi has one owner, read from the chain and computed by hand. Inside the allowances the host lost nothing in any world; outside them it lost capacity less b at most, and no member had less than its b. In the end a loss is on record exactly where a payout took the output, or an unknown spend is on chain (a loss recorded by a wrong height may then still stand; the model counts those apart). With neither a wrong T_dl nor a lie, inside the allowances, no loss was ever recorded. Nobody was forced out at the end of life untold, and wherever T_dl was the truth at the notice the true lead was at least 144 blocks.
- **On regtest** (`tests/regtest/hostrec_regtest.py`), every round a fresh process: 400,000 in the host's four delayed outputs, 103 in fees, 1,680 in anchors, 401,783 in all; a two-block reorganisation repaired; the seven signed payouts refused at E; the delayed outputs spendable in the 144th block after they confirmed, not before.
- **Two facts found on the way.** A member with b = 0 has the same commitment, byte for byte, at every number, so a "revoked" one can be its latest: the host must not call that cheating. And a payout must be known by its txid, not by its height: a member's commitment can confirm after E too.

## 6. The signing purpose that is missing

**None is needed for part 1.** The tree is signed by everyone in the creation round; the host's commitment is completed when the member's signature arrives (`gz_sg_ch_complete`, built), and its signature is in the journal.

**One is needed for part 3**, and the work on it stops here for the owner: **0x0615**, reserved in `docs/notes/signer-process.md` as "the host's mirror of 0x0612 to 0x0614". Its smallest useful piece signs one thing: a spend of the delayed output of **the host's own latest completed commitment**, by the host's delayed-payment key, nSequence exactly W, version 2, lock time 0, one output to a script the signer derives from the host's own receive chain, the fee within the signer's own ceilings. Without it the 400,000 above sit in outputs that only the host's seed can spend: safe, with no date, but not in the wallet. R7 needs the same purpose with the host's payment key.

## 7. Rows

- `[CRITICAL] D-hostrec-1 The sweep needs signer purpose 0x0615 — section 6 — options: (a) the narrow purpose for the host's own latest commitment, then to_remote; (b) one general purpose for all delayed outputs; (c) a software key outside the signer — (a), nothing built until the owner says yes; the allow list does not grow — revisit: the owner, before part 3.`
- `[CRITICAL] D-hostrec-2 The solo tree gives the host one block to start — exit.md 4.4a starts at host_force_by "and no later", and the placement lets E_wd equal it — options: (a) start from E_wd, and place E later by a margin (proposed: 144 blocks); (b) keep the single block; (c) allow a late start — (a) for the start, built here; the margin is a change to 4.4a's placement and is only proposed — revisit: before any factory is funded.`
- `[DEVIATION] D-hostrec-3 The notice goes out early — H6 gives it at host_force_by less 144, and never shortens the lead, so a host off at that block could not start in time — options: (a) due 1,008 blocks earlier, naming E_wd as the first forcing height; (b) H6's date; (c) waive the lead when it would pass the last start — (a): it keeps the owner's lead whole — revisit: with (c), which would save a host that was off for the whole week.`
- `[OPTIONS] D-hostrec-4 No start after host_force_by — H6 says so — options: (a) follow H6 and record the loss; (b) start anyway while the commitment can still confirm before E: it can only save the host's money, and the member gets at least b — (a) — revisit: the owner, with D-hostrec-2.`
- `[DEVIATION] D-hostrec-5 Every unspent channel is forced, whatever became of its member — exit_force.c forces only members still in the factory; one that moved or left by another way still has a payout of its whole capacity at E — options: (a) judge by the chain: the channel output unspent; (b) the member's status — (a). So a member that co-signed a close (H6 exempts it) is forced too, at E_wd, while that close still waits in a mempool, and the root competes with it: nothing is lost, b is paid either way, only fees are spent; (c) wait for the close while the dates allow, which needs the program's knowledge of it — revisit: part 2, with (c); exit_force.c should follow.`
- `[OPTIONS] D-hostrec-6 When a channel's recovery is settled — options: (a) at B = 3; (b) 144 deep, sent again until then — (b): a reorganisation or a lying source then costs blocks only — revisit: signet.`
- `[OPTIONS] D-hostrec-7 The anchor-only child — options: (a) with every step; (b) only when the estimate is above the step's own rate, or it is one block late — (b): the default stays 0.1 sat/vB — revisit: none planned.`
- `[UNCLEAR] D-hostrec-8 Fees above the anchor-only child — the engine reports it; the wallet child needs 0x0615's child half — options: (a) part 5; (b) a higher prepaid R — (a), and R's default of 2 sat/vB (D-solo4-6) already helps — revisit: before balances.`
- `[OPTIONS] D-hostrec-9 The saved record — options: (a) a new record, host_recovery; (b) widen force_plan — (a): force_plan's reader refuses unknown fields and carries the leaf-pair dates; the journal does not take the new type until part 2 — revisit: part 2.`
- `[OPTIONS] D-hostrec-10 Leaf-pair factories — options: (a) not recovered here: the plan refuses any tree but the solo tree; (b) add the spare's sweep — (a): none is funded — revisit: only if one ever is.`
- `[OPTIONS] D-hostrec-11 A journal that cannot show its commitment is the latest (H22) — options: (a) nothing starts for that member, an alert at every tip, the loss on record after the last start; (b) publish the path and hold only the commitment, ready if the proof comes — (a): a path without its commitment costs its fees and gives nothing back — revisit: part 2, with the guard's wiring.`
- `[OPTIONS] D-hostrec-12 A recorded loss that proves false — H20 records end_loss at host_force_by, by a height that can be wrong for a while — options: (a) record it at once, and withdraw it (LOSS_VOID) when T_dl is back at or before the last start, or the chain shows the host's part safe; (b) record it only once a payout is 144 deep, against H20 — (a); a loss stands while a payout or an unknown spend is on chain — revisit: part 2, where the journal needs the withdrawal's form.`
- `[OPTIONS] D-hostrec-13 T_dl falls below the notice's height — one of the two was wrong — options: (a) let the next T_dl that differs decide: back at the notice's height, the lead counts from the notice; between the two, from the lower one; the member is told the right dates again; (b) always from the lower: one low word shortens the lead (rev443a); (c) always from the higher: one high word can cost the start, and the host its penalty — (a) — revisit: none planned.`
- `[UNCLEAR] D-hostrec-14 A source that is not at the tip delays no notice and no start — exit.md 4.6: silent servers "make actions start early, never late" — options: (a) as 4.6 says: only a loss and a depth wait for it; the caller gives T_view as T_dl for GRACE_S after a start; (b) wait for the source: one server could then hold the start back past the last block — (a) — revisit: part 2, with the program's chain view.`
