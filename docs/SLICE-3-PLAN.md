# Slice 3: leaving, small — the spec pass

**Proposed, 2026-12-12; fix round 1, 2026-12-13.** Reviewed once by two reviewers (revs3a, revs3b, both NACK at `cd86929f`, no High); every finding is answered in section 11; not re-reviewed. SAFE lane: it touches the host's forcing path, the member's exit triggers and the journal, so it gets two independent reviews before any code (the re-slicing plan, draft 5, section 2 rule 2). **Built on tentative owner decisions** (register row 184; every value of `spec/exit.md` 4.3 is proposed, owner to confirm); to be compared with the owner's final answers.

This is the spec step of Slice 3 in the re-slicing plan that the owner adopted on 2026-12-12 (draft 5, section 4, "Slice 3: leaving, small"). It specifies, against `spec/exit.md` and the merged design-2 rules, what Slice 3 builds; it names the owner decisions Slice 3 depends on; and it gives one outcome test per rule, asserting amounts, txids and kill points. The rule changes themselves are in `spec/exit.md` ("Changes, 2026-12-12: Slice 3"), `spec/messages.md` 14.9, `spec/journal.md` 9.1 (`force_plan`) and `spec/channel.md` CN-OP-5.

## 0. In one screen

**What you see** (the plan's words):
- `close_request` pays exactly the member's balance;
- an in-host drain (a payment to another member) and walk-away, with the payout at E shown as not owed;
- with the host stopped, the screen showed the dates correctly.

**What this pass settles:**
- **S3-R1:** the host's deadline to answer `close_request` (`exit.md` open point 39, closed): the constant `CLOSE_ANSWER_BLOCKS`, 144 on signet, at least (D + 3)·A + M_host; a commitment the member has not revoked confirmed by T_recv + `CLOSE_ANSWER_BLOCKS`.
- **S3-R2:** the member's request: a person's request lets in-flight payments settle first (at most `PREFREEZE_S`), then is saved (T_req) before "accepted" is shown; T_sent is saved once before the first send on a live connection; both never move; resent at every connection.
- **S3-R3:** when the wallet offers a request at all: up to `close_ask_by(m)` = `host_force_by(m)` − M_lag.
- **S3-R4:** an unanswered request: trigger `close_unanswered` past `close_answer_due` = T_sent + `CLOSE_ANSWER_BLOCKS` + M_lag + M_safe while the balance is still inside the factory; an offer (leave now or wait for E), never automatic.
- **S3-R5:** the answer's outcome: the member's main output is exactly max(B_m, 330) (none at B_m = 0) at its receive-chain script; the host pays every fee (row 184).
- **S3-R6:** the in-host drain and walk-away: the "drained" state, the watch duty's end and return, and the payout at E shown as not owed but still published.
- **S3-R7:** the dates on the screen with the host stopped.
- **S3-R8:** P3, the fallback armed per factory, restated for design 2.
- **S3-R9:** a stale restore never publishes from its stale journal (row 159's rule as it stands), and OD-33.
- **S3-R10:** G19 (test MuSig signing into `signer/` test helpers) and G24 (checked: already fixed on `main`).

**Owner decision at this step: OD-33** (register row 159, the held set after an old host backup), with options and a recommendation in section 8. Slice 3's code does not wait for it: unanswered, the spec stops at the question and today's rules stand (the plan's section 11.6).

**Not in Slice 3:** paying out to the wider network (external (a)) moves to Slice 5; key handover (b), the stateless leaf release (b′) and the departing output at rotation (c2) stay with the rotation build (`docs/full-scope/01-early-leave.md` 4.2 to 4.4, 10). No new transaction, message kind, record type, journal code or signer rule.

## 1. Sources

**The designer, first** (Delving Bitcoin, raw posts read 2026-12-12; cited as topic/post:line):
- 1242/1:316 (also 1143/1:165): "In a cooperative exit, the client simply sends out all its funds in the channel hosted inside the timeout tree over Lightning".
- 1242/1:318: "A unilateral exit simply means publishing the path from the root to their Lightning channel output, then unilaterally exiting the Lightning channel".
- 1242/1:390-393: a client that "*has* drained its channel" and "disappears afterward": "the LSP can always publish the timeout-tree path to that channel before the timeout. The LSP is thus obligated to publish *and pay for* the unilateral exit of the client."
- 1242/1:394-401: otherwise two cooperative exits: signing the path's outputs to the LSP, or handing over the tree key.
- 1242/1:406: "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`".
- 1242/1:421: "the hosted Poon-Dryja channels must also have limited lifetime".
- 1242/1:901 (also 1143/1:386): a mutual exit by "a perfectly normal offchain-to-onchain swap".
- 1143/26:18: "a client … can force the LSP to pay for unilateral exit by simply never performing an assisted exit from the current tree and waiting until `nLockTime`. If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes".
- 1242/2:985-992, "Assisted Account Closure": "the client requests the LSP to close the account, and the LSP must accept this request. In case the LSP declines this request or otherwise does not respond to this request, the client app provides an option to force account closure instead."
- 1242/2:994-999: a client with 0 balance "can trivially hand over the private key".
- 1242/2:1012-1045: the closure is a swap (the client's in-factory HTLCs against the LSP's on-chain HTLC); the client "is responsible for paying some of the costs involved" and "pre-pays for the onchain fees, deducting from its account balance"; if no fee rate is agreed, "the client can always fall back to forced account closure".

**SuperScalar** (upstream at the imported pin `50f7fa13`, `core/superscalar/IMPORT.md`):
- `include/superscalar/wire.h:34` defines `MSG_CLOSE_REQUEST` 0x36, and `:433-434` its body, `CLOSE_REQUEST {}` (client to LSP, empty).
- `src/lsp_channels.c:6358-6360` handles it by printing "requested close" and returning ("handled by caller"); neither `src/lsp.c` nor `tools/superscalar_lsp.c` acts on it. **Upstream has no answer and no deadline.**
- Its cooperative close (`wire.h:22-26`, `:383-397`) is the LSP-initiated close of the whole factory, as our `spec/close.md`.

**Gazpacho:** `spec/exit.md` CH-21, 4.3, 4.4, 6.1, 6.3, 6.4, 6.7, H6, H-1, U-1, O-1, 7.6 P-1, 11.3, open points 6 and 39; `spec/channel.md` 4.3, 4.5, 12.3, 13.1, 13.3, CN-OP-5; `spec/messages.md` 14.9; `spec/journal.md` 9.1 (`force_plan`, `channel_status`); `spec/watchtower.md` 2.4, 2.6; `spec/safety-rule.md` 11; `docs/full-scope/01-early-leave.md`; `docs/MULTI-FACTORY.md` P3; `docs/SLICE-2-PLAN.md` R2-10; register rows 107, 151, 159, 184, 354; gaps G19, G24.

## 2. Against the designer, point by point

| # | Designer | Gazpacho in Slice 3 | Verdict |
|---|---|---|---|
| 1 | Cooperative exit = pay out over Lightning (1242/1:316) | The in-host drain: an ordinary payment to another member (S3-R6). Out to the wider network: Slice 5 | MATCH (in-host part) |
| 2 | A drained client that disappears: the LSP must publish and pay (1242/1:390-393; 1143/26:18) | H6 forces a drained member at the host's cost; if the host does not, the payouts at E pay the member its capacity (`exit.md` 6.1, 6.4) | MATCH |
| 3 | After draining, sign the path's outputs to the LSP, or hand over the key (1242/1:394-401; 1242/2:994-999) | Neither in Slice 3 (MT-59; `exit.md` 1.1, MT-04) | DEVIATION, recorded in 01's EL-C1, EL-C2, EL-C3 |
| 4 | Unilateral exit = the path, then Poon-Dryja (1242/1:318) | U-1, and U-4 when a request goes unanswered | MATCH |
| 5 | A close request the LSP must accept, with the client's fallback of forcing the closure if it does not answer (1242/2:985-992); the closure is a swap whose on-chain costs **the client pays** from its balance (1242/2:1012-1045); the LSP pays for publishing only near the end of life (1143/26:18; 1242/1:390-393) | `close_request` with a deadline and the fallback offer (S3-R1, S3-R4) matches his request, accept and fallback shape. But the host answers by publishing the member's path at **its own** cost, on demand, at any height up to `host_force_by(m)`; the member pays nothing and receives exactly its balance | **DEVIATION** in payer and timing (D-s3spec-12): a member can make the host pay one forced exit early, and the shared kickoffs it publishes take the siblings out of the friendly and rotation close |
| 6 | Old backups are a hazard (1242/1:406) | A restored wallet recreates no nonce and publishes no commitment from its journal; it sends only `close_request` (`exit.md` 6.7, `channel.md` CN-7, CN-9) | MATCH |
| 7 | Hosted channels have a limited lifetime (1242/1:421) | `close_ask_by(m)` is derived from `host_force_by(m)`, the end of the channel's useful life | MATCH |
| 8 | Swap to chain (1242/1:901) | Not in Slice 3; register row 113 | Out of scope |

| # | SuperScalar at `50f7fa13` | Gazpacho | Verdict |
|---|---|---|---|
| 9 | `CLOSE_REQUEST {}` logged and ignored | Kind 1052 with only `channel_id`; the host answers by publishing within `CLOSE_ANSWER_BLOCKS`, or the member treats it as silent | DEVIATION: we add the answer and the deadline |

## 3. Scope

**In:**
- 01 (c1): `close_request` answered by the host publishing the member's path and its current commitment (CH-21), with its deadline (S3-R1 to S3-R5);
- row 184: who publishes and pays: the host (CH-21, as already written);
- 01 (a), its in-host part: a payment to another member until the balance is 0, then walking away (S3-R6);
- P3, the fallback armed per factory (S3-R8);
- G24 (checked) and G19 (S3-R10);
- row 159 (OD-33) decided or left at its fail-closed default (S3-R9);
- row 107, recovery without the host, shown by the Slice 2 signet run SN-5 and re-shown by S37 with the host stopped after the answer.

**Out:** external (a) (Slice 5); (b), (b′), (c2) (the rotation build); swap-out (row 113); a cooperative spend of the channel output in any form (`channel.md` 13.1, MT-13).

[MILESTONE-ONLY] MT-59, Slice 3's ways out are paying out in-host and a close request answered by forcing. Here: section 3's "In" list; no release, no departing output, no handover. Real 1.0: early leave's cooperative answer (c1), the departing output at rotation (c2), the stateless leaf release (b′), and paying out to the wider network. Designed: `docs/full-scope/01-early-leave.md` 4.4; `docs/full-scope/01-early-leave.md` 4.3.

## 4. The rules

Each rule names where it is written and its tests (section 6).

### S3-R1. The host's deadline (`exit.md` 4.3, 4.4, CH-21)

- `CLOSE_ANSWER_BLOCKS` = 144 on signet, proposed 144 on the main network; MUST be at least (D + 3)·A + M_host for the factory's deepest leaf D (32, 38, 44, 50 at D = 1 to 4 with A = 6, M_host = 8). A tree that breaks it is refused when the host builds the proposal and when the member checks the proposal at C8, before it signs (`c8_close_answer`, reason 9; over every member's leaf). With today's values the check cannot fire; it guards against a later change of A, M_host or the constant, and is a check of the proposal's tree, not a numbered signing rule. (The draft said C11; the build checks at C8, earlier and before any signature: fix round 1 of #266, rev266a L-2.)
- The host, on a valid request received at tip T_recv ≤ `host_force_by(m)`, saves m and T_recv in `force_plan` **before its first broadcast for m**, then runs H-1 for m (H-4), starting no later than min(T_recv + `CLOSE_ANSWER_BLOCKS` − M_host − n_host(m)·A, `host_force_by(m)`). No notice or lead applies (H6: a member that asked to leave needs none).
- Received after `host_force_by(m)`: the host starts nothing (H6's "no start after"). A request for a member already being forced changes nothing.
- **A member with nothing at stake:** on the host's own records balance 0 and nothing in flight. The host MAY defer the request to `host_spare_by(m)`, H6's normal forcing (D-s3spec-12). The member's wallet does not offer the person a request in that state (S3-R3). A restored wallet still sends one, since it cannot know its balance.
- **A held cooperative close:** if a `close.md` attempt holds m's partial signature, the host MAY finish that close instead; its confirmed close transaction pays m its attested b (CCL-14) and is an answer.
- **Fees:** the tree steps are fixed at signing (`local-api.md` 19.2 FC-0). The host's own fee children are chosen now from its coins and fall under its absolute fee cap (FC-3: its operator is asked). A host that refuses misses the deadline, and S3-R4 protects the member.
- **What ends a request** (CH-21): the first confirmed spend of the channel output, or a confirmed close or move of the factory, classified at one confirmation:
  - **Answered:** a host commitment for which the member holds no revocation secret. That is its current one, or the previous one when the channel froze between the member's `commitment_signed` and the host's `revoke_and_ack`.
  - **Revoked:** O-1 answers it; no trigger.
  - **The member's own commitment:** U-1 goes on.
  - **A payout, or the distribution transaction:** 6.4.
  - **A close or a move:** `close.md`.
- **A restored wallet** knows only the revocation secrets of its merged penalty record (`exit.md` 6.7). It counts as answered any host commitment it holds no secret for, which may be one revoked after its backup. That is 6.7's stated risk (`restored_channel_at_risk`); the trigger cannot see it.
- Tests: S3-T1, S3-T4, S3-T6, S3-T8, S3-T15.

### S3-R2. The member's request (CH-21)

- **Order, for a person's request:**
  1. stop adding and accepting payments;
  2. let those in flight settle or fail back, for at most `PREFREEZE_S` (60 s);
  3. save `channel_status` closing (reason `request_saved`, tip T_req);
  4. only then answer the person "accepted".

  A crash before the save leaves no request: the call reports a failure and the channel works again. A restored wallet and a failed channel skip the wait.
- **Before the first send on an established, authenticated connection:** save `channel_status` closing (reason `request_delivered`, tip T_sent), once. Neither T_req nor T_sent is ever moved: not by a resend, a reconnection or a restart.
- From the first save the channel signs nothing more (`channel.md` 13.3). **There is no way back:** the screen says so before the person confirms (D-s3spec-13).
- Resent at every connection until a spend of the channel output is confirmed. A locked wallet resends too: it needs only its transport key, as for a released secret (`local-api.md` 4.10).
- After the save the member answers every `close_check` not ready (reason 138, CCL-4), so no cooperative close starts on a closing channel.
- Tests: S3-T3, S3-T7.

### S3-R3. When the wallet offers a request (`exit.md` 4.4)

- The screen offers "ask the host to close this channel" only when all three hold:
  - the tip ≤ `close_ask_by(m)` = `host_force_by(m)` − M_lag;
  - the member's balance or a pending payment is above 0;
  - no cooperative close of the factory holds its partial signature unresolved (`close.md` C13). That close pays it its attested b, and leaving is pushed through the close first (`close.md` 8; register row 566).
- After `close_ask_by(m)` the screen says the host can no longer answer in time. It offers waiting for E (the payout that applies, no fee beyond anchors) or leaving alone (U-1, at a fee).
- The local API refuses a request after `close_ask_by(m)` with nothing saved and nothing sent.
- Tests: S3-T6.

### S3-R4. Unanswered (`exit.md` 6.1, U-4)

- **The trigger** `close_unanswered` fires at T_dl > `close_answer_due` = T_sent + `CLOSE_ANSWER_BLOCKS` + M_lag + M_safe, when the balance is still inside the factory: no confirmed spend of the channel output, and no confirmed close or move.
- **The two due dates.** The host's due date is T_recv + 144 and T_recv ≥ T_sent. The member's date is therefore never the earlier one when the host receives the first send within M_lag + M_safe = 8 blocks, which a live connection gives. The draft counted from T_req; a request saved while the host was unreachable would then have looked unanswered on arrival (revs3a M1, revs3b M1).
- **The residual case:** a first send lost with its connection, received only at a later resend. The offer then says the host may still be answering. It is only an offer, so it moves no money.
- Under design 2 the trigger is an **offer**, as `host_silent` (open point 6): leave now (U-1), or wait for E (6.4). The offer names both amounts:
  - leaving now: B_m on its own commitment's `to_local`, less the fees the person chooses;
  - waiting: the payout that applies to the path's current state (section 5's stop points), always at least its capacity.
- **Waiting only** once T_dl + n·A ≥ E (`exit.md` 6.3 step 0); step 5 forbids the commitment after E.
- **Fees.** The leave-now fee estimate is shown, and judged under the absolute fee cap (`local-api.md` 19.2) when the person confirms.
- Nothing automatic, unless a payment date needs the commitment (`payment_on_chain`, P-1).
- **A restored channel** (`exit.md` 6.7) is offered only waiting for E. It MUST NOT complete or broadcast a commitment from its journal (`channel.md` CN-9), so leaving alone is not open to it.
- Tests: S3-T4, S3-T4b, S3-T5, S3-T13.

### S3-R5. The outcome of an answer (`channel.md` 4.5; CH-21)

- Member's main output on the host's commitment: max(B_m, 330), or none at B_m = 0, at its receive-chain script (`channel.md` 4.3, CH-16), key path only, spendable at once. Never reduced by any fee; a balance below 330 is raised to 330 at the host's cost.
- Host's main output: B_h − fee_commit − 240 − 330·|H| − topup (`channel.md` 4.5).
- The member pays nothing: the tree steps are prepaid at R with anchor-only children (`exit.md` 5.9), and every child above that, and the commitment's P2A child, are the host's (H7; row 184).
- Payments still pending: the member claims what it has released before h, and reclaims its offered payments after expiry (`exit.md` 6.3 step 6). These claims are deadline-bound actions: they hold the idle lock until settled (B0-13, `local-api.md` 4.10 H3). They are automatic spends with an activity entry and a fee-cap verdict (`local-api.md` 19.2: FC-2 when the fee comes out of the payment it rescues, FC-3 when it comes from another coin).
- If the channel froze mid-update, the answering commitment may be the previous unrevoked one. The member's amounts are then that commitment's: its main output, plus the payments on it, claimed or reclaimed.
- The member records `ended_how` 9 `forced_by_host`, and its activity entry says "closed at your request".
- Tests: S3-T1, S3-T2, S3-T3.

### S3-R6. The in-host drain and walk-away (`exit.md` 6.1, 6.4)

- The payment is ordinary (`spec/payment.md`). The member pays `amt_out + fee`, with `fee = fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` from the frozen terms (0 on signet, decision S2-D7). The payee's room is bounded by CH-14.
- **Choosing the amount.** "Pay out everything" picks the largest `amt_out`, in msat, with `amt_out + fee ≤ B_m`. Because the proportional fee is rounded down, a residue of at most 1 msat can remain. The commitment counts whole satoshis, rounded down as BOLT 3 does, so that residue gives no main output.
- **Drained** means:
  - the member's main output is absent on both commitments of the current pair (B_m below 1 sat);
  - nothing is in flight in either direction.

  The screen shows the state, and the payout at E as **not owed**: "You have 0 sats here. If the host neither closes nor forces your seat before block E, your wallet still collects <amount> sats at the end date: that is the host's cost, not money you are owed." The wallet still publishes it at E (`exit.md` 6.1: "whatever the balance"; 01's EL-C6).
- **<amount>** is the payout that applies to the path's current state (section 5's stop points), recomputed at each new tip. It is not a fixed "capacity".
- **Watch duty:** once drained, no revoked host commitment can pay the member less than 0, so the penalty watch has nothing to protect, and the screen drops `watch_by` for that channel. The watcher keeps running for the payouts at E.
- **The penalty data is still written while drained.** Every revocation still updates the penalty record and the towers' blobs (CH-19), and nothing is deleted. Once the balance rises again, a revoked state from the drained period, which pays the member 0, becomes a theft the penalty must answer.
- Only an incoming payment can raise the balance again (nothing is in flight once drained), and accepting one needs the wallet running. The watch duty and `watch_by` return no later than the batch that releases the payment's secret, which is when the member's exposure starts (CH-12).
- The host may force a drained member at `host_spare_by(m)` (H6). The member then receives nothing (its main output is absent at B_m = 0), as owed.
- Tests: S3-T9, S3-T10.

### S3-R7. The dates, with the host stopped (`exit.md` 4.4, 10.2)

- The screen shows, per factory: E and `end_date_payout` (E + 1); `watch_by`; and, per channel with a request sent, `close_answer_due`. Before a request, `close_ask_by(m)` appears as "ask the host to close by".
- Each is computed from the saved `exit_plan` and the chain view, never from a host message, so it stays right with the host stopped.
- Tests: S3-T11.

### S3-R8. P3, the fallback armed per factory, under design 2

`docs/MULTI-FACTORY.md` P3's test reads "exits alone before `start_leaving_by`", which is INTERIM. Under design 2 the wallet MUST NOT leave alone for the end date (`exit.md` 6.1). Restated:
- the payouts at E are armed per factory (bundle and `payouts_held`, `journal.md` 9.1);
- the `payment_on_chain` trigger is armed per channel.

With every rule off and the host stopped, the member is paid at E at least its balance. With a released payment, it leaves alone at `go_on_chain_by(h)` and gets balance plus payment (R2-10 run as a process test).
- Tests: S3-T12.

### S3-R9. A stale restore, and OD-33 (`exit.md` 6.7; `channel.md` 12.3; `safety-rule.md` 11)

- **As it stands** (no new rule), a restored wallet:
  - assumes every channel stale;
  - never sends `channel_reestablish`;
  - never completes or broadcasts a commitment from its journal (`channel.md` CN-9, 12.3);
  - sends only `close_request` (S3-R2, without the wait);
  - if the host does not answer, is paid at E by the payouts held in its payout backup (`watchtower.md` 2.6).

  **Leaving alone (U-1) is never open to it**, with or without the tree, because U-1 ends with its own commitment.
- **What row 159 adds.** The backup the host keeps does not hold the signed tree of factories joined after it (`safety-rule.md` 11). The tower's payout backup (2.6) holds:
  - every payout of the member's payout path (`exit.md` 3.1, as amended by #215 once merged, which adds the leaf kickoff's payout);
  - the distribution transaction;
  - their anchor-only children;
  - the leaf transaction.

  It does not hold the path's kickoffs.
- **What the kickoffs would add, after a restore.** The restored member could publish, before E, path steps that the host left half-published. It still cannot publish its commitment. So its money comes, as without them, from a host commitment or from the payout of the first unspent output on its path at E. Every shared output on its path has such a payout in the 2.6 backup, so **the kickoffs add no amount** (revs3a M2). OD-33 (section 8) is restated on that basis.
- Tests: S3-T13; S3-T14 only under OD-33 option (c).

### S3-R10. G19 and G24

- **G19** (test-only MuSig signing into `signer/` test helpers; a build chore, SAFE because it touches `signer/`). Today `tools/signer-boundary-allowed.txt` holds 6 MuSig uses under `tests/` (`tests/regtest/payout_regtest.c`, `tests/signing/scenarios.h`, `tests/signing/test_bip327.c` ×2, `tests/signing/world.h`, `tests/tree/test_tree_d2.c`). **Done when** those 6 lines are gone from the allow list, the tests call a `signer/` test helper, `tools/check-signer-boundary.sh --no-growth` passes, and every touched test still asserts the same txids.
- **G24** (`exit.md` 1.1's handover rationale): **already fixed on `main`.** The paragraph was corrected on 2026-12-10, with the old sentence kept in italics, and MT-04 marks it. This pass checked it and changes nothing; the gaps register's G24 row can be closed.

## 5. Worked amounts (signet, 0.1 sat/vB, forwarding fee 0)

Every figure uses spare rule 1 and the T1 factory of 4 members, d = 2 (`terms.md` 4.2a, 11 T8); m1 is member 1. **What the payouts pay depends on how far the path is published at E** (`exit.md` 6.4; revs3b M3):

| Path state at E | Transaction that pays m1 | m1 receives |
|---|---|---|
| Nothing published (funding unspent) | The distribution transaction | **101,689** (member 1; 101,688 for the others) |
| Root kickoff confirmed, depth-1 kickoff not | The tree payout on m1's root-kickoff output | **101,562** |
| Depth-1 kickoff confirmed, leaf kickoff not | The tree payout on m1's depth-1 output | **101,309** |
| Leaf kickoff confirmed, leaf transaction not | #215's payout on the leaf kickoff's output (once #215 lands; before it, none, which is why the balance gate waits for B0-1) | **101,056** |
| Leaf transaction confirmed, channel output unspent | The channel payout and the spare payout | **100,000** and 546 |

Each amount is read from `payouts_held` and asserted against this table, and each txid against the held bytes.

**The regtest's tree (fix round 1 of #399, rev399a M-2; D-s35fix-4).** The regtests of S3-3 and S3-5 (`tests/regtest/answer_regtest.py`, `drain_regtest.py`) build the T1-4 tree under spare rule 0 (funding 804,835 at 0.1 sat/vB, DESIGN-2-BUILD's amounts), not the spare-rule-1 tree above, because their tree builder has no rule-1 mode yet. For that tree the stop points are, for m1:

| Path state at E | Transaction that pays m1 | m1 receives (spare rule 0, funding 804,835) |
|---|---|---|
| Nothing published | The distribution transaction | **201,143** (member 1; 201,142 for the others; fee 26, anchor 240) |
| Root kickoff confirmed | The tree payout on m1's root-kickoff output | **201,016** |
| Depth-1 kickoff confirmed | The tree payout on m1's depth-1 output | **200,763** |
| Leaf kickoff confirmed | The payout on the leaf kickoff's output | **200,510** |
| Leaf transaction confirmed | The channel payout | **100,000** |

and the drained member's host commitment: channel output 100,253, fee 13, host 100,000, no member output (100,253 − 13 − 240 = 100,000). `drain_regtest.py` and `tests/exit/test_exit_drain.c` assert these figures as constants. The first table stays the target for a spare-rule-1 regtest tree.

| Case | Member's balance before | What confirms | Member receives | Member pays |
|---|---|---|---|---|
| (c1) answered, d = 2 | 60,000 | 2 fixed kickoffs, the leaf kickoff, the leaf transaction (prepaid at R), then the host's current commitment | **60,000** on its main output, at its receive-chain script | 0 |
| (c1) answered, dust | 200 | as above | **330** (topup 130 from the host) | 0 |
| (c1) answered, drained | 0 | as above | **nothing** (no main output) | 0 |
| (c1) unanswered, the person leaves now | 60,000 | the path, then its own commitment with the anchor-only child; the sweep after `W_host` | **60,000** on `to_local`; the sweep pays 60,000 − ⌈0.1 · V_sweep⌉ | the sweep's fee only |
| (c1) unanswered, the person waits; the host never published | 60,000 | the distribution transaction at E | **101,689** (more than owed: the host's loss) | 0 |
| (a) in-host drain | 60,000 → 0 | nothing on chain | 0 owed; the payee +60,000 in its channel | 0 (fee 0 on signet) |
| (a) drained, host stopped, nothing published | 0 | the distribution transaction at E | **101,689**, shown as not owed | 0 |
| (a) drained, host forces at `host_spare_by` | 0 | H-1 | **nothing** | 0 |

With a forwarding fee on the main network (01 6.1's 1 sat + 1,000 ppm): the member pays `amt_out` = 59,940 and a fee of 60, so its balance falls by exactly 60,000.

## 6. Outcome tests

Every test asserts amounts to the sat and txids from the confirmed transactions, never a log line alone. "Held txid" means the txid of the bytes the member's journal holds for that step. Regtest unless marked. Each MUST of S3-R1 to S3-R5 also gets a mutant of its changed lines (S3-T15).

**Balances below the cap until the gate closes.** No test lifts `UNPROTECTED_MAX`, by switch or otherwise. Until the balance gate closes, every test runs with each member's balance plus pending incoming payments at or below the cap (1,000 sat for a 100,000-sat channel: 1% of the channel, at most 10,000). The figures below then scale: 60,000 becomes 1,000; the payment of 10,000 becomes 400 on a balance of 600; the dust case keeps 200. Once the gate has closed, the same tests run again with the figures as written. The asserted relations (output = balance to the sat, topup = 330 − B_m, payout = `channel_sat`) do not depend on the size.

| ID | Rule | Setup | Pass when |
|---|---|---|---|
| **S3-T1** (EL-11) | R1, R5 | Factory of 4, d = 2; m1 balance 60,000; m1's person asks to close at T_req | The host's current commitment confirms by T_recv + 144. Its txid equals the commitment the host last co-signed for m1 (m1's journal). Every path step's txid equals m1's held txid. m1's main output = 60,000 exactly, at its receive-chain script. No coin of m1's wallet is spent. m2 to m4's channels and balances are unchanged, and their held payouts still verify; m2, whose branch shares the published kickoffs, is shown `branch_partly_on_chain` and refuses a friendly or rotation close (U-2), and m3 and m4 are shown it for the root kickoff. The host's main output = B_h − fee_commit − 240, with V read from the confirmed bytes |
| **S3-T2** | R5 | As T1 with B_m = 200 | m1's main output = 330; the host's main output = B_h − fee_commit − 240 − 130 |
| **S3-T3** | R2, R5 | As T1 with one incoming payment of 10,000 that m1 has released and the host never removes | The person's request waits at most 60 s, then is sent; after the answer m1 claims the payment output before h; m1 ends with 60,000 + 10,000 at its scripts, less only the claim's fee. The claim holds the idle lock until it confirms and writes its activity entry with its fee-cap verdict (FC-2), asserted |
| **S3-T4** (EL-12) | R1, R4 | As T1; the host receives the request, then is stopped | At T_sent + 144 + M_lag + M_safe (not one block earlier), `close_unanswered` is raised, naming 60,000 (leave now, less the fees chosen) and 101,689 (wait: the distribution transaction, as nothing is published). Branch (a), the person leaves now: m1's own commitment's `to_local` = 60,000; the sweep after `W_host` pays 60,000 − its fee to the payout destination. Branch (b), the person waits: at E the distribution transaction confirms with its held txid and pays m1 101,689. Nothing was published automatically before the choice. Variant: the host stopped after the leaf transaction confirmed: the offer names 100,000 and the channel payout pays it |
| **S3-T4b** | R1, R4 | m1 saves a request while the host is unreachable for 200 blocks; it reconnects and sends at T_sent = T_req + 200; the host answers | `close_unanswered` is not raised before T_sent + 144 + M_lag + M_safe; the host's answer confirms by T_recv + 144 and ends the request; amounts as T1. A second run with T_dl past E − n·A at the trigger: the offer names waiting only |
| **S3-T5** (EL-13) | R1, R4 | The host answers with a commitment revoked after B_m was 30,000 (now 60,000) | The penalty confirms by `penalty_send_by`; m1 receives the revoked commitment's outputs as the penalty specifies (asserted amounts); `close_unanswered` is not raised (the channel output is spent), and the host's late current commitment is refused (input spent). Variant: m1 left by `payment_on_chain` before the deadline: its own commitment ends the request; no trigger |
| **S3-T6** | R1, R3 | Tip > `close_ask_by(m1)` | The screen offers no request; `POST` for one is refused; nothing saved; nothing sent. A request the host receives after `host_force_by(m1)` (sent by a test switch) starts nothing: no host broadcast for m1. At E the payouts pay m1 at least 60,000 |
| **S3-T7** | R2 | Kill points of the member: **K-M1** during the pre-freeze wait or before the `request_saved` save (the API has not answered "accepted"); **K-M2** after `request_saved`, before `request_delivered`; **K-M3** after `request_delivered`, before the bytes leave. A freeze-mid-update variant: the request is saved after m1 signed the host's commitment n + 1 and before the host's `revoke_and_ack` for n | K-M1: the call reported a failure; after restart no request exists, the channel works and payments are accepted again. K-M2: after restart T_req is unchanged; T_sent is saved at the next connection and the request is sent once per connection. K-M3: after restart T_sent equals the saved value (not reset) and the request is resent. Amounts as T1 in each. Mid-update: the host publishes commitment n; it counts as answered (no trigger); m1's amounts are n's (main output and n's payments claimed or reclaimed), asserted |
| **S3-T8** | R1 | Kill points of the host: **K-H1** after receipt, before `force_plan` is saved; **K-H2** after the save, before the first broadcast; **K-H3** after the leaf kickoff confirmed | K-H1: m1 resends at the reconnection and the host answers by T_recv′ + 144 (T_recv′ its new receipt tip); `close_unanswered` is not raised before T_sent + 144 + M_lag + M_safe, and, if T_recv′ > T_sent + 8 so that it is raised before the answer, the offer says the host may still be answering and nothing is published automatically. K-H2 and K-H3: after restart the host resumes from `force_plan` and the chain, broadcasts only the missing steps, with the same txids as before, and never a second version; amounts as T1 |
| **S3-T9** (EL-1) | R6 | m1 (60,000) pays m2 an in-host invoice for its whole balance | m1's balance is 0 on both commitments and m2's is +60,000 exactly. m1 shows "drained" and the payout at E as not owed, with 101,689 (nothing published; 201,143 on the regtest's spare-rule-0 tree, section 5's second table). m1's `watch_by` is gone. Host stopped: at E the distribution transaction confirms with its held txid and pays m1 101,689 (201,143 on the regtest's tree); the payouts stay watched until it is buried (B), then no duty is left. Variant: the host publishes m1's path down to the leaf transaction, then stops: the screen's amount changes to 100,000 at that tip, and at E the channel payout pays it. A drained m1 is not offered a request; a request sent by a test switch is deferred by the host to `host_spare_by(m1)`. In a second run with the host up: the host forces m1 at `host_spare_by(m1)`; m1 receives nothing; m1's payouts are refused (input spent) |
| **S3-T10** (EL-2) | R6 | As T9, but m1's last payment fails back | m1's balance returns to exactly its value before the payment, and "drained" is never entered while the payment is in flight. A third run: drained m1 receives 500; `watch_by` returns in the crediting batch; the host then publishes a commitment revoked while m1 was drained (m1 at 0); the penalty takes the channel and m1 receives at least 500 (asserted) |
| **S3-T11** | R7 | Host stopped, before and after a request | The view's E, E + 1, `watch_by`, `close_ask_by(m1)` and `close_answer_due` equal the formulas of `exit.md` 4.4, computed from `exit_plan` by `tools/spec-vectors.py` (vectors added with this test) |
| **S3-T12** (P3, R2-10) | R8 | Every rule off, the host stopped; (i) no payment; (ii) a released, unremoved payment of 10,000 | (i) At E m1 is paid at least 60,000 with held txids. (ii) At `go_on_chain_by(h)` m1 leaves alone and ends with 60,000 + 10,000 at its scripts, less its fees (asserted) |
| **S3-T13** | R9 | m1 restored from a journal older than 3 revocations; m1 has a tower's 2.6 copy | No commitment from the journal is broadcast. Only `close_request` is sent, with no `channel_reestablish`. (i) Host answers: m1 receives its current balance exactly. (ii) The host publishes a revoked commitment: the tower's penalty takes it (amounts). (iii) The host is silent: `close_unanswered` offers only waiting for E (no leave-now choice, no commitment broadcast); at E the distribution transaction from the 2.6 backup pays m1 101,689, found by the gap-limit scan (S20). (iv) The host publishes a commitment revoked after the backup, for which m1 holds no secret: it counts as answered, `restored_channel_at_risk` is shown, and the loss against the current balance is recorded (6.7's stated case) |
| **S3-T14** | R9, OD-33 (c) only | m1 restored; the host hands back m1's signed path, once correct and once with one byte changed | The changed copy is refused and nothing of it is stored; the correct copy is accepted only after every transaction equals its rebuild and every signature verifies under its aggregate key. m1 uses it to classify spends and to follow its path; it broadcasts no commitment. With the host then stopped after the depth-1 kickoff: at E the tree payout pays m1 101,309, asserted |
| **S3-T15** | R1 to R5 | Mutants of the changed lines: `CLOSE_ANSWER_BLOCKS` − 1 at the due-date check; the due date counted from T_req; T_sent re-saved on a restart; "accepted" before the save; the trigger without the "balance inside the factory" condition; a revoked commitment counted as answered; `force_plan` saved after the first broadcast; the floor check removed; the topup removed | Each is killed by a test above (named in the mutant list) |

**Simulator first:** S3-T7 and S3-T8's kill points; the arithmetic of `close_ask_by` and `close_answer_due` at the edges (tip = `close_ask_by(m)` accepted, + 1 refused; T_dl = `close_answer_due` not raised, + 1 raised); and the cooperative close against a request: a request while a close attempt holds m1's partial signature is not offered; a `close_check` after m1's save is answered not ready with reason 138; a held close that the host finishes pays m1 its attested b and ends the request (register rows 546, 563, 566).

**Signet** (in Slice 2's signet window where possible; every txid and amount in FUNDS.md; every coin recovered):
- **S37:** one `close_request` answered, with S3-T1's assertions.
- **S38:** one in-host drain, with S3-T9's first-run assertions up to the screen. The payout at E is asserted only if the factory reaches E inside the window; otherwise the host closes the seat and the member receives nothing, as owed.
- **Coin budget:** the factory's own funding; the host's fee children at 0.1 sat/vB, under 1,000 sat per close.

## 7. The pieces

| Piece | What | Lane | bd [estimate] |
|---|---|---|---|
| S3-1 | This spec, two reviews | SAFE | 1 + reviews |
| S3-2 | The host's answer path: `force_plan` entry, H-4 on H-1's engine, the start bound, "after `host_force_by` starts nothing" | SAFE | 2-3 |
| S3-3 | The member's request: pre-freeze, save, resend, T_req, `close_answer_due`, `close_unanswered` and its offer | SAFE | 2-3 |
| S3-4 | The screens and the local API: leave options, drained state, "not owed" line, dates (S3-R3, R6, R7); and the host program's wiring of H-4 (7.1, that part SAFE) | FAST; 7.1 SAFE | 2 + 1 |
| S3-5 | The watch duty's end and return when drained | SAFE | 1 |
| S3-6 | G19 | SAFE | 1 |
| S3-7 | The regtests S3-T1 to S3-T14, the mutants and the signet runs S37, S38 | SAFE | 2-3 |

Total about 12-15 bd [I]; the plan has 10-13. Order: S3-2 and S3-3 (one PR, one commit each), then S3-5, then S3-4; S3-6 at any time. **Depends on** Slice 2 (balances, the channel engine's commitments, H6's engine) and the balance gate: no test above `UNPROTECTED_MAX` before the gate closes (section 6: the tests run scaled below the cap until then).

### 7.1 The host program's wiring of H-4 (added by fix round 1 of #266, rev266a M-2)

S3-2 (#266) built H-4 as the pure core `core/exit/exit_force.c` (`gz_xf_request`, `force_plan` field 12, `gz_xf_answer_dates`), driven only by the regtest driver `tests/regtest/force_regtest.c` (`host`). Today a host program that receives `close_request` (kind 1052) only stops the channel (`channel.md` 12.2); it does not call `gz_xf_request` and runs no forcing scheduler, so a request is answered only by the member's own exit or the payouts at E. The wiring, built with S3-4 and SAFE, MUST:

1. **Bind the request to the sender's own channel.** Map a `close_request` to member m only from the authenticated connection's own channel (the channel whose `channel_id` belongs to that connection's member key), never from an index, id or `channel_id` of another leaf carried in the message; a `channel_id` that is not the sender's own is refused and changes nothing (CH-21: "a valid close_request for member m's channel").
2. **Save before forcing.** On `GZ_XF_REQ_SAVE`, encode and durably save `force_plan`, and check that the save succeeded, before the next `gz_xf_due` on that plan; on a failed save, reload the last saved plan (it holds no request) and answer nothing until a resend is saved (`exit_force.h`, rev266a L-1).
3. **Carry field 12 over.** Every rebuild of the plan (n_tree changed as the path confirms) passes the plan it replaces as `prev` to `gz_xf_plan`, which carries every notice and saved request over (rev266a M-1); a `GZ_XF_CARRY` refusal (or any other) leaves the old plan unchanged, also when rebuilding in place (rev266b M-1), and the host keeps forcing from it.
4. **Fill `zero_stake` only from the host's own records**: the balance on the host's latest co-signed commitment and its own list of payments in flight, never from anything the member sends.
5. **Pass the restore gate before answering** (added by fix round 1 of S3-4, rev421a M-5). A member that stopped its channel sends `close_request` on a new connection with no `channel_reestablish` (CH-21, `channel.md` D12), and the channel engine's host side takes it while it still waits for one (`RULE-CH:CLOSE_WITHOUT_REEST`), so the host and that member have not compared their commitment numbers. Before the host publishes or forces anything on such a request, `gz_pay_may_publish` and `gz_pay_may_force` MUST both answer yes for that channel (`safety-rule.md` H22): a host restored from old records otherwise publishes a revoked commitment. A refusal changes nothing and is told to the operator (`host_restore_unproven`).

Done when a program test (a host program and a member program on regtest) shows a request answered with S3-T1's amounts and txids, a request naming another member's channel refused with nothing saved, and a kill after the receipt and after the save resumed as K-H1 and K-H2.

[MILESTONE-ONLY] MT-72, The host's answer to a close request is a pure core not yet run by the host program. Here: H-4 is built in `core/exit/exit_force.c` and driven only by the regtest driver; the host program stops the channel on `close_request` but neither saves the request nor forces, so the member is paid by its own exit or the payouts at E; allowed only while the zero-balance gate keeps every member at or below `UNPROTECTED_MAX`. Real 1.0: the host program routes every authenticated `close_request` into `gz_xf_request`, saves `force_plan` before forcing, carries it over every rebuild, and runs H-4 on H-1's engine (section 7.1's four rules), and with the cooperative answer (c1) beside it. Designed: `docs/SLICE-3-PLAN.md` 7.1; `spec/exit.md` 7.4.

### 7.2 The member program's wiring of the request (added by S3-3)

S3-3 built the member's request as the pure core `core/exit/exit_request.c` (`gz_xq_ask`, `gz_xq_send`, `gz_xq_answer_due`, `gz_xq_unanswered`, `gz_xq_spent`, the two closing entries `gz_xq_encode`), driven only by the regtest driver `tests/regtest/force_regtest.c` (`member`) and `tests/regtest/request_regtest.py`. Today the member program sends no `close_request` through it. The wiring, built with S3-4 and SAFE, MUST:

1. **Save before answering or sending.** On `GZ_XQ_ASK_SAVE`, write `request_saved` in `channel_status` and check that the save succeeded before the local API answers "accepted"; on a failed save, `gz_xq_abandon` and report a failure (the channel works again). On `GZ_XQ_SEND_SAVE_FIRST`, write `request_delivered` and check it before the bytes leave; on a failed save, reload the last saved entries and send nothing.
2. **Live means established and authenticated.** Pass `live` = 1 only for a connection to the host that is established and authenticated (its transport handshake done), so T_sent is never saved for a send that could not reach the host.
3. **Freeze from the first call.** While `gz_xq_may_update` is 0 the channel adds and accepts no payment and signs nothing; while `GZ_XQ_ASK_WAIT` lasts, call again with the seconds waited, never more than `PREFREEZE_S` in all.
4. **Every date from the saved entries and the chain view.** `close_ask_by` from the member's own `host_force_by(m)` (design 2, `gz_xf_dates` with its exit_plan's constants), `close_answer_due` and the offer from the saved entries, `inside` and the payout that applies from the chain view and `payouts_held`, never from a host message.
5. **Classify every spend through the core.** `secret_held` from the member's own penalty record, `cosigned` only for the txid of a host commitment it co-signed and has not revoked, and the want amounts from the co-signed bytes.

Done when a program test (a host program and a member program on regtest) shows S3-T4's two branches, S3-T4b and S3-T7's kill points through the local API, with the amounts of `tests/regtest/request_regtest.py`.

**Wired by S3-4** (`core/node/leave.c`, `core/node/chanpart.c`; tests `node_leave`, `hostile_leave`, `program_close_request`). The person's request is the node command `0x0604` (the local API's `POST /channels/{id}/close-request`). Rule 1: the request's two entries are `channel_status` field 26 (`spec/journal.md` 9.5), written in every record of the channel from the request's save on, in one record with the channel engine stopped (`gz_che_closing`); the runner carries a step's actions out in order and a failed save stops the node, so the save is ahead of the command's answer and of `close_request` in the same list; a request accepted on a live connection saves both entries in that one record. Rule 2: `live` is the channel's authenticated connection to the host. Rule 3: the pre-freeze is counted on the node's monotonic clock from the first call and ends at the first event after `PREFREEZE_S` (the channel part has no timer, D-s34-3); meanwhile no payment is sent or issued and an incoming one is failed back (the channel engine's `hold`). Rule 4: `host_force_by(m)` from the member's own exit plan (`gz_xf_dates` with E, its path's tree steps and the plan's constants); a wallet with no plan refuses a person's request (fail closed). Rule 5: a spend of the channel output is named by the member's own records, by txid: the host commitment it last co-signed (or the one before it while its revocation is owed) is co-signed, with the co-signed amounts since a txid commits to every output and to the fee; one its penalty file holds is revoked; a payout it holds; its own; anything else is not co-signed. A spender that leaves the chain (a reorganisation) opens the request again with its dates unchanged (`gz_xq_reopen`; an end at one confirmation does not survive it). A revoked commitment the member is answering is not displaced that way: it stays the spender held, with its block and its date, until another spender of the channel output is six deep (`spec/channel.md` 10.3b; the merge after #423). A request of a restored wallet is saved as a restored one and one of a failed channel as a failed one, whoever asks: the origin is taken from the wallet's own marks, never from the caller, and a restored wallet is never offered "leave now" (fix round 1). A pre-freeze that ends in a refusal gives the channel back. Not wired here: the automatic requests of a restored wallet and of a failed channel (no caller yet), the HTTP route and the screens (a FAST item), and 7.1.

[MILESTONE-ONLY] MT-82, The member's close request not yet run in full by the member program. Here: since S3-4 the member program routes the request, every send, the `close_check` answer and every spend of the channel output through the core and saves the two closing entries in `channel_status` (field 26) before it answers or sends (`core/node/leave.c`, `core/node/chanpart.c`); still missing: the request a restored wallet and a failed channel make by themselves (the core takes both origins; no caller yet), the HTTP route and the screens over the node's command and view fields, and the host's answer (MT-72), so a request is answered only by the member's own exit or the payouts at E; allowed only while the zero-balance gate keeps every member at or below `UNPROTECTED_MAX`. Real 1.0: section 7.2's five rules for every origin of a request, behind the local API's route and the screens, with the host's answer (MT-72). Designed: `docs/SLICE-3-PLAN.md` 7.2; `spec/exit.md` 6.1.

### 7.3 The member program's wiring of the drained state and the watch duty (added by S3-5)

S3-5 built S3-R6's watch duty as the pure core `core/exit/exit_drain.c` (`gz_xd_drain_amount`, `gz_xd_drained`, `gz_xd_duty`, `gz_xd_may_credit`), run today by `tests/exit/test_exit_drain.c` and the regtest driver (`tests/regtest/force_regtest.c drain`, `tests/regtest/drain_regtest.py`). Nothing of it is saved: the state is derived at every call from the channel's records and the tip, so it has no save point and a restart derives it again. Until the program calls it, the member program never ends the watch duty, which is the safe side: a drained member is only asked to keep running when it need not. One caller exists since #426 (the list of factories, `spec/local-api.md` 16.1): the node asks `gz_xd_duty` for a member's channel whose output is reported spent (`gz_chp_slot_xd`, `core/node/chanpart.c`), with the spend's kind from the member's penalty file and current commitments and its depth, to say when a factory's watch has ended; it lists no revoked output, no tower and no payout at E, so only a buried commitment that is not revoked ends a duty there, and the wiring below replaces its inputs. The wiring, built with S3-4 and SAFE, MUST:

1. **Derive from the member's own records.** `own_msat` and `host_msat` from the member's current commitment and the host commitment it last co-signed, the payments on each, `pending` for any update proposed, signed and not yet revoked, or failing back, and `restored` for a channel that comes from a restore; never from a host message.
2. **Drop only the date.** While `penalty_duty` is 0, the screen shows no `watch_by` for that channel and shows the payout at E as not owed, with `payout_at_e` from `payouts_held` and the chain view. Every revocation still updates the penalty record and the towers' blobs, retention is still extended (`keep_copies`), and the watcher keeps running for the payouts at E (`payout_watch`).
3. **Return before crediting.** Release no incoming payment's secret, and sign no batch that credits the member, while `gz_xd_credit` is not `GZ_XD_CREDIT_YES` (`gz_xd_may_credit` 0). Its reason says what to do: `UNARMED`, arm the penalty watch for the channel; `NO_TOWER`, extend or re-send to a tower until one covers; `UNCOVERED`, run sooner; then ask again. `armed` is 1 only when the penalty file is durably saved with the channel's latest revocation and the watcher holds it and watches the channel output; an intent in memory is not armed (rev399a L-2). The towers (`gz_xd_tower_t`, fix round 1 of #399, rev399b M2; fix round 2, rev399c 2, 3, 6): list **every tower this channel's blobs were ever given to, counting or not** (a tower that stopped counting is listed with `counts` 0, never left out, or a sole lapsed tower would read as "no tower"). For each: `counts` is `gz_twm_counts` (live and not the host's, `watchtower.md` 7.2); `blobs` the channel's state blobs the member built for it (one per revoked host commitment, the first to the latest); `acked` how many of them have the tower's verified `stored` acknowledgement (`watchtower.md` 5) with a `retain_until` not past the tip; `retain_until` the earliest of those acknowledged values. A tower **works** (covers, `towers_covering`) only when it counts, `acked` = `blobs` (at least one), and `retain_until` − 144 is ahead of the tip. The proof of "every blob" is one signed acknowledgement per blob, kept in the journal; that the tower still holds them is sampled by liveness (`watchtower.md` 6: `blob_count` and a random `check`), which is part of `counts`. A tower re-acknowledged on the latest blob only after a lapse works again only once every journaled ciphertext is re-stored byte for byte (2.1's resend rule). The **date cap** is separate and is `watchtower.md` 2.5 exactly: every counting tower that still holds any blob of the channel (`acked` ≥ 1, `retain_until` not past) caps `watch_by` at `retain_until` − 144, working or not (in its last 144 blocks, or acknowledging late), as `gz_twm_watch_by` does; a tower holding nothing gives no cap. With towers set up, the return needs one working tower of two (at least one that covers); with none set up, the member's own armed watch (CH-20 (a)'s cap applies elsewhere). Count every payment in the state, trimmed or not (rev399a L-3, rev399b L3).
4. **A spend of the channel output ends a duty only by what spent it** (fix round 1 of #399, rev399a M-1, rev399b M1). `spend` is what the member's chain view says spent the channel output and its depth: a payout at E or a current commitment (the host's latest or the member's own) ends this core's duties (the penalty watch and the payouts at E) only once buried to B; the exit engine still sweeps the member's own outputs of a current commitment (rev399b L4). A revoked host commitment is a breach from the first sighting, buried or not: the duty goes on over its outputs (`outs`, each with its role, what spent it and its depth), per the table in `exit_drain.h` (`gz_xd_fate`): the member's own penalty buried to B, or its own claim buried, ends an output's duty; the host's HTLC transaction moves the duty to that transaction's output 0, the second stage; the host's delay leaf after W is a loss only once buried to B (`LOSING` before: still owed, escalated, the copies kept, since the member's top rung can replace an unconfirmed sweep or win after a reorg; fix round 2, rev399c 1, rev399d 1); any spend not explained escalates and keeps the duty. Pass `n_pay`, the revoked state's payment outputs (its penalty record's target-1 ladders): the breach is resolved only when the `to_local` and every payment output 0 to `n_pay` − 1 are listed, and every listed output is resolved. An output not in the chain view is **missing**, never spent: it holds the duty, is counted in `missing` (look for it), and cuts nothing short for the listed outputs (rev399c 4). Every depth is read afresh at each call, so a reorg below B brings a duty back. During a breach (or an unexplained spend) at depth d, `watch_by` is at most tip − d + 1 + `interval`, the spend's confirmation height plus the watch interval, so the date shown is always before the host's delay leaf can be spent (rev399d 2). Any other spend of the channel output escalates and keeps every duty. A channel whose output is spent in any way is never credited: `GZ_XD_CREDIT_BREACH` for a revoked commitment (also after the penalty path has resolved), `UNEXPLAINED`, or `CLOSED`.

Done when a program test (a host program and a member program on regtest) shows S3-T9 and S3-T10 through the local API, with the amounts of `tests/regtest/drain_regtest.py` and S3-T10's third run, the penalty on chain, with S3-7.

**Wired by S3-4** (`core/node/leave.c`, `core/node/chanpart.c`; tests `node_leave`, `hostile_leave`, `program_close_request`). Rule 1: the facts are the channel engine's saved state (both commitments' balances and payments, any update in its list or a revocation owed as `pending`) and the wallet's restore mark. Rule 2: the channel view carries `drained`, `watch_by` (absent when there is no duty), `not_owed` and `payout_at_e` (`GZ_VCH_*` 50 to 62); nothing else is switched off. Rule 3: before every step the channel engine is told what to hold back (`gz_che_env_t.hold`): while `gz_xd_credit` is not YES no incoming payment's secret is released and none is taken in, it fails back; a refusal never fails the channel. `armed` is the penalty file complete (rebuilt from the journal's S3 records, each saved before its message left), the channel output watched, and the chain view's answer for that watch in this run (`WATCH_SYNCED`; `WATCH_PENDING` or `WATCH_FAILED` disarms it): after a start no channel is credited until its close and breach state is back from the journal and the chain view has confirmed it (fix round 1). The gate itself also refuses a restored channel, one with a saved close request, one the journal marks on chain and one whose factory ended. The towers: the node has no tower ledger yet (SL2-B7), so a release build lists none (a wallet with no tower relies on its own armed watch) and a test build is given them by a test command (D-s34-7). Rule 4: the spender and its depth are the chain view's at each report, and the spender (kind, txid, block height) with "a revoked commitment was seen" is saved in the step that learns it (`chan_spend` field 10, `spec/journal.md` 9.2) and restored at the load; a revoked commitment once seen holds credit for good, whatever the view says later; during a breach the depth is counted from the spender's height, so the date shown does not move with the tip, while a burial that ends a duty is only ever the chain view's word; a factory the exit engine saved as ended is a closed channel (`GZ_XD_SPEND_CLOSED`); on a breach the outputs listed are those a penalty of the file spends and the chain view holds (watched or reported spent), `n_pay` the file's payment ladders; the host's delay leaf and the member's direct claim cannot be told from a txid alone, so both are UNKNOWN: the duty stays and the person is told (fail closed, D-s34-8).

### 7.4 The member's sweeps after a forced exit (added by job sweeps, 2026-12-24)

The sweeps of S3-T4 (a) and of `exit.md` 6.3 step 7 are built as the pure core `core/exit/exit_sweep.c` (`gz_xsw_next`, `gz_xsw_built`, `gz_xsw_saved`, the record `gz_xsw_encode`) and the wallet's construction `wallet/sweep` (`gzs_items`, `gzs_build`, `gzs_check`), driven only by the regtest driver `tests/regtest/sweep_regtest.c` and `tests/regtest/sweep_regtest.py`, which signs through the signer's own operation `signer/chan_sweep.c`, compiled only into tests (the drivers reach it through `signer/tests/sweep_test_hook.c`; the shipped `gz_sg_ch_sweep` refuses every request). The signer purpose 0x0612 is proposed and not allowed (D-sweeps-1): a release build builds no sweep and the exit view says the coins are waiting and safe. The wiring, built with S3-4 (the member program) and SL2-D3a, SAFE, MUST:

1. **Save before the first broadcast.** Write `member_sweep` (`journal.md` 9.1) and check the save before the sweep's bytes leave; on a failed save, send nothing.
2. **Rebuild, never keep signed bytes.** After a restart, build and sign the saved sweep again from the record (same txid) before sending it (D-sweeps-3).
3. **Pay only the member's own wallet, one address a channel.** The destination is one receive index of the member's own wallet per channel, taken from the one allocator just before the first sweep is signed and saved first (`exit.md` 3.4, register row 89; fix round 1 of #410, D-sweeps-2), and the signer derives its script itself.
4. **Every date from the chain view.** Confirmation heights, conflicts, the spends of each swept output (asked per outpoint) and the estimate come from the member's own chain view (`exit.md` 6.2), never from a host message. The view given to the sweep core is marked agreed only by the chain layer's own rule (`local-api.md` 20.3); on one source's word the core makes nothing final and spends no fee (job sweeps2, D-sweeps2-5).
5. **A lost output is an event, a taken one an alert.** The engine's `GZ_XSW_A_ALERT` becomes the exit event and the exit view's state: "already returned to your wallet in transaction T" for another copy of the wallet, an alert naming the output and the transaction for anyone else's spend or a parent that can never confirm (fix round 1 of #410).
6. **A refused signature is shown, not retried for ever** (job sweeps3). When the signer refuses a sweep, the wiring calls `gz_xsw_refused` with the reason and shows the engine's `REFUSED` state as an alert; it does not treat the refusal as an error to retry at once. The wallet and the signer use the same fee limits (`exit_sweep.h`, the limits compiled in), and the chain view keeps giving a returned sweep's confirmation until it is 144 deep. Before switching on: a refused re-fee must not hold back a first sweep (D-fix410e-1; row 19 of `docs/MILESTONE-TEMPORARY.md` section 7).
7. **One record for each funded channel, never for a lobby** (the merge of #451). A member with several completed attempts of one lobby follows the exit of the one that was funded, and may change to another; each attempt's channel has its own funding output, so the sweep's items and its `member_sweep` belong to that channel, and a change of attempt takes neither along.
8. **No alert for an exit that took another way** (D-land410-1, [UNCLEAR]). When the host's commitment or the payout at E confirms instead of the member's own commitment, the member's coins are in that transaction and none of the sweep's outputs ever exists, yet the engine gives a serious `GONE` alert for each item (`exit_sweep`, `test_beside_other_exits`). The wiring therefore either adds the items only once the member's own commitment is the confirmed spend of the channel's output, or shows `GONE` as information when the spender is the host's commitment or the payout. Which of the two is the owner's.

**Before the purpose is switched on**, every row of `docs/MILESTONE-TEMPORARY.md` section 7 must be met.

**Beside the other exits** (#449, #451). A sweep spends only outputs of the member's own commitment and of its HTLC transactions. The host's recovery publishes the path and the host's own commitment; the exit of the funded attempt publishes the path and, from E, the payouts. Those spend tree outputs, the channel's output and anchors, never an output a sweep spends (`exit_sweep_build`, `test_other_exits_apart`). They meet one step earlier, at the channel's output: one of the member's commitment, the host's and the payout confirms, and if it is not the member's the items' parent can never confirm and nothing is built (`exit_sweep`, `test_beside_other_exits`). While the purpose is off nothing asks at all: no product source names the sweep, and neither program holds a symbol of it (`sweep_unreachable`).

Done when a program test (a host program and a member program on regtest) shows R2-10's sweep and S3-T4 (a) through the local API, with the amounts of `tests/regtest/sweep_regtest.py`.

[MILESTONE-ONLY] MT-84, The member's sweeps not yet run by the member program or signed by the signer. Here: the sweep core and its construction are driven only by the regtest driver, its record is kept in the driver's file, and only a test build of the signer signs; a release build builds no sweep and its signer refuses the request; allowed only while the zero-balance gate keeps every member at or below `UNPROTECTED_MAX`. Real 1.0: the member program runs the sweep from the exit engine (SL2-D3a), saves `member_sweep` in the journal before each broadcast, and the signer signs it under purpose 0x0612 once the owner allows it (section 7.4's rules). Designed: `docs/SLICE-3-PLAN.md` 7.4; `spec/exit.md` 6.3.

## 8. Owner decisions

### OD-33 (register row 159): the held set after an old host-kept backup

- **The position.** Row 159: a member restored from the host-kept backup lacks the signed tree of later factories, which is a loss unless the host or another member hands it back (`safety-rule.md` 11). Row 354 (T2-S1): no balance above zero until an independent copy holds the held set.
- **What a restored member can use the tree for.** It may never publish its own commitment (`channel.md` CN-9, 12.3), so it can never finish U-1. Its money therefore comes from one of three places:
  - a host commitment (H-4, H6);
  - a close;
  - at E, the payout of the first unspent output on its path.

  Every such payout, and the distribution transaction, is already in the tower's payout backup (`watchtower.md` 2.6; with #215, the leaf kickoff's payout too). The kickoffs would let it publish steps the host left half-published, but that changes which payout pays it, never whether it is paid at least its capacity (section 5's stop points). The draft's claim that the kickoffs let a restored member "leave alone before E" was wrong (revs3a M2).
- **Options:**
  - **(a) The path backup.** Add the path's kickoffs, with their anchor-only children, to 2.6's backup. About 0.2 kB per level, encrypted. It adds no amount; it adds the ability to push half-published steps, and a copy of the bytes for classifying spends.
  - **(b) Accept.** The 2.6 backup is the held set's independent copy for design 2, and row 354 is read as satisfied by it. A restored member is paid by the host's commitment, by a close, or at E by the payouts it holds.
  - **(c) Verified hand-back, as (b) plus a rule.** A restored wallet accepts its signed path from any source (host, another member, a tower) once every transaction equals its rebuild and every signature verifies under its aggregate key. It uses the path to classify spends and follow the chain, never to publish a commitment. The tree is public and fully signed, so the source need not be trusted.
- **Recommendation: (c).** It gives the restored member everything the tree can give it under CN-9, at no storage cost and no new trust. (a) costs storage for no amount. Rows 151 and 354 are met by 2.6's acknowledged copy, as row 151 already requires before any credit above `UNPROTECTED_MAX`.
- **Unanswered by Slice 3's code start:** the spec stops at the question (the plan's section 11.6 for OD-28 and OD-33), and (b) is what stands. S3-T14 is not built; S3-T13 is. Slice 3 is not delayed.
- **Revisit** if a later design lets a restored member publish a commitment safely (a commitment rebuilt from a counting copy), which would give the kickoffs a use, or when the rotation build changes what a member holds per factory.

### Other decisions Slice 3 relies on, none new

- **Row 184** (the host publishes and pays for a requested close): already CH-21's text; the owner confirms with OD-2's list, now knowing who pays and when:
  - the host pays about the path's size with one child per step at the needed rate, less the prepaid R: about 1,300 vB at d = 2, so about 130 sat at 0.1 sat/vB and about 13,000 sat at 10 sat/vB [R];
  - it pays on demand at any height up to `host_force_by(m)`, where the designer has the client pay (1242/2:1012-1045);
  - the published shared kickoffs take the siblings out of the friendly and rotation close.

  D-s3spec-12 records it.
- **The values of `exit.md` 4.3** (`CLOSE_ANSWER_BLOCKS` among them): proposed, owner to confirm, as every value there.
- **Open point 6** (`host_silent` under design 2 is an offer): `close_unanswered` follows it. If the owner makes `host_silent` automatic, `close_unanswered` follows too.

## 9. Decisions in this pass

- `[OPTIONS] D-s3spec-1 The value of close_answer_blocks — exit.md open point 39; channel.md CN-OP-5: 144 on signet; full-scope 01 EL-C4: 36 on signet, 144 on the main network — options: 36; 144; a per-member value n_host(m)·A + M_host — choice: the constant 144 with the floor (D + 3)·A + M_host checked at the proposal. 01's 36 is below the floor for every D ≥ 2 (38 at D = 2, 44 at D = 3 with A = 6, M_host = 8), so a host could not meet it. A constant is simpler to show and to test than a per-member value — revisit after S37 measures the real answer time, or if the main network's A changes the floor.`
- `[OPTIONS] D-s3spec-2 What "answered" means (revised in fix round 1, revs3b M2, revs3a L1, L2) — CH-21 said "answer within close_answer_blocks by publishing" — options: the host's first broadcast; the leaf transaction confirmed; the host's current commitment confirmed; any confirmed host commitment the member holds no revocation secret for — choice: the last. The current commitment alone left the previous unrevoked one (a freeze mid-update) undefined. The member can check "no secret held" from its own records, and a restored wallet can check it against its merged penalty record. The trigger also requires the balance to be still inside the factory, so a revoked commitment, the member's own, a payout or a close ends the request instead of raising the offer — revisit never.`
- `[OPTIONS] D-s3spec-3 Where close_answer_blocks lives — options: a lobby term (a new terms type number); an answer message; a constant of exit.md 4.3 copied into exit_plan — choice: the constant. No new number is taken, the member computes every date without the host, and exit_plan already fixes such values per factory and never loosens them — revisit if hosts need different values per lobby.`
- `[OPTIONS] D-s3spec-4 An unanswered request — the plan's EL-12: "the member treats the host as silent … and exits with exactly what it is owed"; exit.md 6.1 under design 2: host_silent is an offer (open point 6) — options: leave alone at once, automatically; offer leaving now or waiting for E — choice: the offer, as host_silent, and as the designer's own fallback ("the client app provides an option to force account closure", 1242/2:990-992). Both branches pay at least B_m, less the fees the person chooses when leaving (S3-T4 asserts both), and waiting costs nothing beyond anchors — revisit with open point 6.`
- `[OPTIONS] D-s3spec-5 The pre-freeze for a person's request — options: send at once, every payment in flight resolving on chain; wait for them to settle, bounded — choice: wait at most PREFREEZE_S (60 s), only for a person's request, as exit.md 6.3 step 1. A restore or a failed channel sends at once — revisit if a host is seen stalling payments to delay requests (the wait is bounded, so it can only delay by 60 s).`
- `[UNCLEAR] D-s3spec-6 P3 under design 2 — docs/MULTI-FACTORY.md P3's test: "the app exits alone before start_leaving_by"; exit.md 6.1 under design 2: never leave alone for the end date — options: keep the INTERIM text; restate — choice: restated (S3-R8): the payouts at E armed per factory, and payment_on_chain armed per channel. The INTERIM text would make the wallet pay fees the payouts avoid — revisit if MULTI-FACTORY.md is rewritten for design 2 (its P3 row should then follow S3-R8).`
- `[UNCLEAR] D-s3spec-7 G24 — the gaps register lists G24 as open; exit.md 1.1 was corrected on 2026-12-10 (verifyscope M1), with the old sentence kept and MT-04 marking the exclusion — options: re-edit 1.1; check only — choice: check only; the coordinator closes G24 in the register — revisit never.`
- `[OPTIONS] D-s3spec-8 ended_how for an answered request — options: a new value 17 closed_on_request; the existing 9 forced_by_host — choice: 9. The transactions are H-1's exactly, no number is taken, and the member knows it asked (channel_status closing), so its activity entry can say "closed at your request" — revisit if diagnostics need to tell the two apart from exit_ended alone.`
- `[UNCLEAR] D-s3spec-9 Claiming the payout at E after a drain — 01 EL-C6; exit.md 6.1: payouts are published whatever the balance — options: claim; never claim; ask — choice: claim, as 6.1 requires, and say plainly on screen that it is not owed (S3-R6). Honest wallets that skip it would give the host design 1 back (6.1's rationale) — revisit if the owner wants a mode that never claims.`
- `[OPTIONS] D-s3spec-10 OD-33 (revised in fix round 1, revs3a M2) — row 159 recommends extending the independent copy to every signed tree and payout — options: (a) the path backup; (b) accept the 2.6 payout backup; (c) (b) plus a verified hand-back from any source — recommendation: (c). A restored wallet may not publish its commitment (CN-9), so the kickoffs add no amount, while 2.6 already holds every payout that pays it. Unanswered: (b) stands and S3-T14 is not built — revisit if a restored member is ever allowed to publish a rebuilt commitment.`
- `[DEVIATION] D-s3spec-12 The host answers a close request by publishing, at its cost, on demand (new in fix round 1, revs3a M3, revs3b M5) — designer: a close request the LSP must accept, settled by a swap whose on-chain costs the client pays from its balance, with forced closure as the client's fallback (1242/2:985-992, 1012-1045); the LSP pays for publishing only near the end of life (1143/26:18, 1242/1:390-393) — options: (i) as written, the host pays at any height up to host_force_by(m); (ii) as (i), but the host may defer a request from a member with nothing at stake (balance 0, nothing in flight) to host_spare_by(m), and the wallet offers no request in that state; (iii) a cooperative answer later (01's (c1)) — choice: (ii) for Slice 3. A member with a balance gets exactly its balance at no cost, as the plan requires. A member with nothing at stake cannot make the host pay early. The cost to the host (about 13,000 sat at 10 sat/vB at d = 2 [R]) and to the siblings (their branch partly on chain: no friendly or rotation close) is stated, and row 184 goes to the owner with it. (iii) is the real 1.0's answer (MT-60) — revisit if hosts report requests used to grief, or when the cooperative answer (c1) is built.`
- `[OPTIONS] D-s3spec-13 A way back after a request (new in fix round 1, revs3b L5) — options: a cancel before the host is known to have received it; none — choice: none. From the save the channel signs nothing (channel.md 13.3), and a cancel would need the channel's state re-agreed with a host that may already be publishing. The screen says so before the person confirms; a drain or a payment stays possible until then — revisit if people ask often to undo a request.`
- `[OPTIONS] D-s3spec-14 The member's due date (new in fix round 1, revs3a M1, revs3b M1) — the draft: T_req + CLOSE_ANSWER_BLOCKS + M_lag, with the false claim that it is never earlier than the host's — options: (a) count from T_sent, the first send on a live connection, saved once; (b) re-save the date at the first delivered send; (c) keep T_req and wait for a connection to have existed CLOSE_ANSWER_BLOCKS — choice: (a), with M_safe added for delivery: one fixed height, saved before the send, never moved, no new record type (a second channel_status reason). The residual case, a first send lost with its connection, is stated, and the trigger stays an offer — revisit if hosts are seen to miss deliveries often enough to raise false offers.`
- `[UNCLEAR] D-s3spec-11 Row 107 (recovery without the host) — the plan: "shown by SN-5", a Slice 2 signet item — options: Slice 3 re-runs it; Slice 3 relies on SN-5's result and adds S37 with the host stopped after its answer — choice: the second; if SN-5 slips, Slice 3's done-when waits for it — revisit if SN-5 is dropped from Slice 2.`

## 10. Done when

- This spec has two SAFE reviews, with their findings fixed.
- S3-T1 to S3-T13 and S3-T4b pass (S3-T14 too under OD-33 (c)). S3-T15's mutants are killed. S37 and S38 are logged in FUNDS.md with every coin recovered.
- The screens show S3-R3's offer, S3-R6's drained state and "not owed" line, and S3-R7's dates. A walkthrough and an automated run of the same steps go through the interface.
- G19's allow-list lines are gone. G24 is closed in the register.
- No piece is provisional.

## 11. Fix round 1 (2026-12-13): every finding of revs3a and revs3b

| Finding | Change | Where |
|---|---|---|
| revs3a M1, revs3b M1: the inequality between the due dates ran the wrong way | The member's date counts from T_sent (the first send on a live connection) plus M_lag + M_safe; the true bound and the residual case are stated; S3-T4b and K-H1's assertion were added | `exit.md` 4.4; S3-R2, S3-R4; S3-T4b, S3-T8; D-s3spec-14 |
| revs3b M2, revs3a L1, L2: the trigger fired on revoked commitments, the member's own commitment, the previous unrevoked one, and was undefined after a restore | A request ends at the first confirmed spend of the channel output, classified; "answered" is a host commitment the member holds no revocation secret for; the trigger needs the balance still inside the factory; what a restored wallet can know is stated | CH-21; `exit.md` 6.1, U-4; S3-R1, S3-R4, S3-R5; S3-T5, S3-T7, S3-T13; D-s3spec-2 |
| revs3a M2: OD-33 (a) and S3-T14 relied on a restored member leaving alone, which CN-9 forbids | S3-R9 and OD-33 restated: the kickoffs add no amount; recommendation now (c); S3-T14 tests (c)'s hand-back without any commitment broadcast | S3-R9; section 8; S3-T14; D-s3spec-10 |
| revs3a M3, revs3b M5: the designer's 1242/2 close request was misread; the payer, the timing and the siblings' cost were not recorded | Row 5 marked DEVIATION, citing 1242/2:985-1045; the host's cost and the siblings' loss of the friendly and rotation close stated; zero-stake requests deferrable and not offered; S3-T1 asserts the siblings' state | section 2; S3-R1, S3-R3; H-4; S3-T1, S3-T9; D-s3spec-12; row 184's note |
| revs3b M3: payouts at E asserted at "100,000" where the distribution transaction or a tree payout pays | Section 5's table of stop points (101,689; 101,562; 101,309; 101,056; 100,000); tests and the "not owed" line name the payout that applies | section 5; S3-R4, S3-R6; S3-T4, S3-T9, S3-T13, S3-T14; `exit.md` U-4 |
| revs3b M4: K-M3 contradicted the order, and the API accepted before the save | "Accepted" only after the save; the kill points are re-cut around the two saves | CH-21; S3-R2; S3-T7 |
| revs3a L3: the trigger could fire after E and still offer leaving now | Waiting only once T_dl + n·A ≥ E | `exit.md` 6.1, U-4; S3-R4; S3-T4b |
| revs3a L4, revs3b L2: the absolute fee cap and the idle lock were not mentioned | The host's children are under its cap (FC-3), the member's claims are FC-2 and B0-13 deadline-bound, the leave-now estimate is judged at confirmation, and a locked wallet resends | CH-21; S3-R1, S3-R2, S3-R4, S3-R5; S3-T3 |
| revs3b L1: the cooperative close was not re-read (register rows 546-566, 575) | Re-read. A request is not offered while a close holds the member's partial signature (rows 546, 563, 566); a `close_check` after the save is answered not ready (138); the host may finish a held close, which is an answer; rows 554 and 575 (close amounts 0 in Slice 1.5) are superseded by real balances under CCL-14, with nothing to change here | CH-21; S3-R1, S3-R2, S3-R3; simulator tests |
| revs3b L3: U-4's "at least B_m" was not true | Stated as at least B_m less the person's chosen fees; a restored channel's payments as 6.7 | `exit.md` U-4 |
| revs3b L4: "drained" might be unreachable | The wallet's choice of `amt_out` and a residue of at most 1 msat, which gives no output; drained defined by the absent main output | S3-R6 |
| revs3b L5: no way back | None, said before confirming | CH-21; S3-R2; D-s3spec-13 |
| revs3b L6: OD-33's contents list | "Every payout of the payout path (3.1, as amended by #215)" | S3-R9 |
| revs3b N1: `messages.md` said "published" | "Until a spend of the channel output is confirmed", everywhere | `messages.md` 14.9; CH-21; S3-R2 |
| revs3b N2: the floor check had no id and cannot fire | Stated: an `exit_plan` check at the proposal and at C11, guarding against changed constants | `exit.md` 4.3; S3-R1 |
| revs3a N1: S3-T2's wording; when `watch_by` returns; "not reviewed" | S3-T2 states the host's output; `watch_by` returns no later than the batch that releases the secret; the status lines say reviewed once, fix round applied | S3-T2; S3-R6; headers |

