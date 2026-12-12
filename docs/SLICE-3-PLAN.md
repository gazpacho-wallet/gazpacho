# Slice 3: leaving, small — the spec pass

**Proposed, 2026-12-12. Not reviewed.** SAFE lane: it touches the host's forcing path, the member's exit triggers and the journal, so it gets two independent reviews before any code (the re-slicing plan, draft 5, section 2 rule 2). **Built on tentative owner decisions** (register row 184; every value of `spec/exit.md` 4.3 is proposed, owner to confirm); to be compared with the owner's final answers.

This is the spec step of Slice 3 in the re-slicing plan that the owner adopted on 2026-12-12 (draft 5, section 4, "Slice 3: leaving, small"). It specifies, against `spec/exit.md` and the merged design-2 rules, what Slice 3 builds; it names the owner decisions Slice 3 depends on; and it gives one outcome test per rule, asserting amounts, txids and kill points. The rule changes themselves are in `spec/exit.md` ("Changes, 2026-12-12: Slice 3"), `spec/messages.md` 14.9, `spec/journal.md` 9.1 (`force_plan`) and `spec/channel.md` CN-OP-5.

## 0. In one screen

**What you see** (the plan's words):
- `close_request` pays exactly the member's balance;
- an in-host drain (a payment to another member) and walk-away, with the payout at E shown as not owed;
- with the host stopped, the screen showed the dates correctly.

**What this pass settles:**
- **S3-R1:** the host's deadline to answer `close_request` (`exit.md` open point 39, closed): the constant `CLOSE_ANSWER_BLOCKS`, 144 on signet, at least (D + 3)·A + M_host; the host's answer confirmed by T_recv + `CLOSE_ANSWER_BLOCKS`.
- **S3-R2:** the member's request: saved with its tip T_req before it is sent, never moved, resent at every connection; a person's request lets in-flight payments settle first, for at most `PREFREEZE_S`.
- **S3-R3:** when the wallet offers a request at all: up to `close_ask_by(m)` = `host_force_by(m)` − M_lag.
- **S3-R4:** an unanswered request: trigger `close_unanswered` at `close_answer_due`, an offer (leave now or wait for E), never automatic.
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
- 1242/2:985-998, "Assisted Account Closure": a client with 0 balance "can trivially hand over the private key".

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
| 3 | After draining, sign the path's outputs to the LSP, or hand over the key (1242/1:394-401; 1242/2:985-998) | Neither in Slice 3 (MT-59; `exit.md` 1.1, MT-04) | DEVIATION, recorded in 01's EL-C1, EL-C2, EL-C3 |
| 4 | Unilateral exit = the path, then Poon-Dryja (1242/1:318) | U-1, and U-4 when a request goes unanswered | MATCH |
| 5 | No "ask the LSP to publish" message; the client's lever is waiting until `nLockTime` (1143/26:18) | `close_request` asks the host to do early, at its own cost, what H6 makes it do at the end; ignoring it leaves the member with the designer's lever (wait for E) | ADDITION, not a departure: the payer is the same |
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

- `CLOSE_ANSWER_BLOCKS` = 144 on signet, proposed 144 on the main network; MUST be at least (D + 3)·A + M_host for the factory's deepest leaf D (32, 38, 44, 50 at D = 1 to 4 with A = 6, M_host = 8). A factory whose `exit_plan` breaks it is refused at the proposal check.
- The host, on a valid request received at tip T_recv ≤ `host_force_by(m)`, saves m and T_recv in `force_plan` **before its first broadcast for m**, then runs H-1 for m (H-4), starting no later than min(T_recv + `CLOSE_ANSWER_BLOCKS` − M_host − n_host(m)·A, `host_force_by(m)`). No notice or lead applies (H6: a member that asked to leave needs none).
- Received after `host_force_by(m)`: the host starts nothing (H6's "no start after"). A request for a member already being forced changes nothing.
- **Answered** = the host's current commitment of that channel confirmed. A revoked commitment is no answer; O-1 answers it.
- Tests: S3-T1, S3-T4, S3-T6, S3-T8, S3-T15.

### S3-R2. The member's request (CH-21)

- Order: (person's request only) stop adding and accepting payments; let those in flight settle or fail back, at most `PREFREEZE_S` (60 s); then save `channel_status` closing with the tip T_req; then send. A restored wallet and a failed channel skip the wait.
- From the save the channel signs nothing more (`channel.md` 13.3). T_req is never moved: not by a resend, a reconnection or a restart.
- Resent at every connection until the host's current commitment is confirmed.
- Tests: S3-T3, S3-T7.

### S3-R3. When the wallet offers a request (`exit.md` 4.4)

- The screen offers "ask the host to close this channel" only while the tip ≤ `close_ask_by(m)` = `host_force_by(m)` − M_lag. After it the screen says the host can no longer answer in time and offers waiting for E (paid at least the capacity, no fee beyond anchors) or leaving alone (U-1, at a fee).
- The local API refuses a request after `close_ask_by(m)` with nothing saved and nothing sent.
- Tests: S3-T6.

### S3-R4. Unanswered (`exit.md` 6.1, U-4)

- At T_dl > `close_answer_due` = T_req + `CLOSE_ANSWER_BLOCKS` + M_lag with the host's current commitment unconfirmed: trigger `close_unanswered`.
- Under design 2 an **offer**, as `host_silent` (open point 6): leave now (U-1), or wait for E (6.4). The offer names both amounts: leaving now, B_m on its own commitment's `to_local`, less the sweep's fee; waiting, at least its capacity.
- Nothing automatic, unless a payment date needs the commitment (`payment_on_chain`, P-1).
- **A restored channel** (`exit.md` 6.7) is offered only waiting for E. It MUST NOT complete or broadcast a commitment from its journal (`channel.md` CN-9), so leaving alone is not open to it.
- Tests: S3-T4, S3-T5, S3-T13.

### S3-R5. The outcome of an answer (`channel.md` 4.5; CH-21)

- Member's main output on the host's commitment: max(B_m, 330), or none at B_m = 0, at its receive-chain script (`channel.md` 4.3, CH-16), key path only, spendable at once. Never reduced by any fee; a balance below 330 is raised to 330 at the host's cost.
- Host's main output: B_h − fee_commit − 240 − 330·|H| − topup (`channel.md` 4.5).
- The member pays nothing: the tree steps are prepaid at R with anchor-only children (`exit.md` 5.9), and every child above that, and the commitment's P2A child, are the host's (H7; row 184).
- Payments still pending: the member claims what it has released before h, and reclaims its offered payments after expiry (`exit.md` 6.3 step 6).
- The member records `ended_how` 9 `forced_by_host`, and its activity entry says "closed at your request".
- Tests: S3-T1, S3-T2, S3-T3.

### S3-R6. The in-host drain and walk-away (`exit.md` 6.1, 6.4)

- The payment is ordinary (`spec/payment.md`). The member pays `amt_out + fee`, with `fee = fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` from the frozen terms (0 on signet, decision S2-D7). The payee's room is bounded by CH-14.
- **Drained:** balance 0 on both commitments of the current pair, and nothing in flight in either direction. The screen shows the state, and the payout at E as **not owed**: "You have 0 sats here. If the host neither closes nor forces your seat before block E, your wallet still collects <capacity> sats at the end date: that is the host's cost, not money you are owed." The wallet still publishes it at E (`exit.md` 6.1: "whatever the balance"; 01's EL-C6).
- **Watch duty:** once drained, no revoked host commitment can pay the member less than 0, so the penalty watch has nothing to protect, and the screen drops `watch_by` for that channel. The watcher keeps running for the payouts at E.
- **The penalty data is still written while drained.** Every revocation still updates the penalty record and the towers' blobs (CH-19), and nothing is deleted. Once the balance rises again, a revoked state from the drained period, which pays the member 0, becomes a theft the penalty must answer.
- Only an incoming payment can raise the balance again (nothing is in flight once drained), and accepting one needs the wallet running. The watch duty and `watch_by` return in the batch that credits it.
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

- **As it stands** (no new rule): a restored wallet assumes every channel stale. It never sends `channel_reestablish`, never completes or broadcasts a commitment from its journal (CN-9), sends only `close_request` (S3-R2, without the wait), and is paid at E by the payouts from its payout backup (`watchtower.md` 2.6) if the host does not answer.
- **What row 159 adds:** the backup the host keeps does not hold the signed tree of factories joined after it (`safety-rule.md` 11). The tower's payout backup (2.6) holds the payouts, the distribution transaction and the leaf transaction, but **not the kickoffs of the member's path**. So a restored member cannot leave alone before E unless someone hands the kickoffs back. OD-33 (section 8) decides whether that gap is closed.
- Tests: S3-T13; S3-T14 only under OD-33 option (a).

### S3-R10. G19 and G24

- **G19** (test-only MuSig signing into `signer/` test helpers; a build chore, SAFE because it touches `signer/`). Today `tools/signer-boundary-allowed.txt` holds 6 MuSig uses under `tests/` (`tests/regtest/payout_regtest.c`, `tests/signing/scenarios.h`, `tests/signing/test_bip327.c` ×2, `tests/signing/world.h`, `tests/tree/test_tree_d2.c`). **Done when** those 6 lines are gone from the allow list, the tests call a `signer/` test helper, `tools/check-signer-boundary.sh --no-growth` passes, and every touched test still asserts the same txids.
- **G24** (`exit.md` 1.1's handover rationale): **already fixed on `main`.** The paragraph was corrected on 2026-12-10, with the old sentence kept in italics, and MT-04 marks it. This pass checked it and changes nothing; the gaps register's G24 row can be closed.

## 5. Worked amounts (signet, 0.1 sat/vB, forwarding fee 0)

Every figure uses spare rule 1 (`terms.md` 4.2a): `channel_sat` = 100,000; the channel payout pays exactly 100,000.

| Case | Member's balance before | What confirms | Member receives | Member pays |
|---|---|---|---|---|
| (c1) answered, d = 2 | 60,000 | 2 fixed kickoffs, the leaf kickoff, the leaf transaction (prepaid at R), then the host's current commitment | **60,000** on its main output, at its receive-chain script | 0 |
| (c1) answered, dust | 200 | as above | **330** (topup 130 from the host) | 0 |
| (c1) answered, drained | 0 | as above | **nothing** (no main output) | 0 |
| (c1) unanswered, the person leaves now | 60,000 | the path, then its own commitment with the anchor-only child; the sweep after `W_host` | **60,000** on `to_local`; the sweep pays 60,000 − ⌈0.1 · V_sweep⌉ | the sweep's fee only |
| (c1) unanswered, the person waits | 60,000 | the payouts at E | **100,000** from the channel payout (more than owed: the host's loss) | 0 |
| (a) in-host drain | 60,000 → 0 | nothing on chain | 0 owed; the payee +60,000 in its channel | 0 (fee 0 on signet) |
| (a) drained, host stopped | 0 | the payouts at E | **100,000**, shown as not owed | 0 |
| (a) drained, host forces at `host_spare_by` | 0 | H-1 | **nothing** | 0 |

With a forwarding fee on the main network (01 6.1's 1 sat + 1,000 ppm): the member pays `amt_out` = 59,940 and a fee of 60, so its balance falls by exactly 60,000.

## 6. Outcome tests

Every test asserts amounts to the sat and txids from the confirmed transactions, never a log line alone. "Held txid" means the txid of the bytes the member's journal holds for that step. Regtest unless marked. Each MUST of S3-R1 to S3-R5 also gets a mutant of its changed lines (S3-T15).

**Balances below the cap until the gate closes.** No test lifts `UNPROTECTED_MAX`, by switch or otherwise. Until the balance gate closes, every test runs with each member's balance plus pending incoming payments at or below the cap (1,000 sat for a 100,000-sat channel: 1% of the channel, at most 10,000). The figures below then scale: 60,000 becomes 1,000; the payment of 10,000 becomes 400 on a balance of 600; the dust case keeps 200. Once the gate has closed, the same tests run again with the figures as written. The asserted relations (output = balance to the sat, topup = 330 − B_m, payout = `channel_sat`) do not depend on the size.

| ID | Rule | Setup | Pass when |
|---|---|---|---|
| **S3-T1** (EL-11) | R1, R5 | Factory of 4, d = 2; m1 balance 60,000; m1's person asks to close at T_req | The host's current commitment confirms by T_recv + 144. Its txid equals the commitment the host last co-signed for m1 (m1's journal). Every path step's txid equals m1's held txid. m1's main output = 60,000 exactly, at its receive-chain script. No coin of m1's wallet is spent. m2 to m4's channels and balances are unchanged. The host's main output = B_h − fee_commit − 240, with V read from the confirmed bytes |
| **S3-T2** | R5 | As T1 with B_m = 200 | m1's main output = 330; the host's main output is smaller by exactly the topup of 130 |
| **S3-T3** | R2, R5 | As T1 with one incoming payment of 10,000 that m1 has released and the host never removes | The person's request waits at most 60 s, then is sent; after the answer m1 claims the payment output before h; m1 ends with 60,000 + 10,000 at its scripts, less only the claim's fee |
| **S3-T4** (EL-12) | R1, R4 | As T1; the host receives the request, then is stopped | At T_req + 144 + M_lag, `close_unanswered` is raised, naming 60,000 (leave now, less the sweep fee) and 100,000 (wait). Branch (a), the person leaves now: m1's own commitment's `to_local` = 60,000; the sweep after `W_host` pays 60,000 − its fee to the payout destination. Branch (b), the person waits: at E, m1's channel payout confirms with its held txid and pays 100,000 to m1's payout script. Nothing was published automatically before the choice |
| **S3-T5** (EL-13) | R1, R4 | The host answers with a commitment revoked after B_m was 30,000 (now 60,000) | The penalty confirms by `penalty_send_by`; m1 receives the revoked commitment's outputs as the penalty specifies (asserted amounts); `close_unanswered` is not raised for a revoked answer, and the host's late current commitment is refused (input spent) |
| **S3-T6** | R1, R3 | Tip > `close_ask_by(m1)` | The screen offers no request; `POST` for one is refused; nothing saved; nothing sent. A request the host receives after `host_force_by(m1)` (sent by a test switch) starts nothing: no host broadcast for m1. At E the payouts pay m1 at least 60,000 |
| **S3-T7** | R2 | Kill points of the member: **K-M1** after the API accepts, before `channel_status` is saved; **K-M2** after the save, before the send; **K-M3** during the pre-freeze wait | K-M1: after restart no request exists and the channel works. K-M2: after restart the request is sent once per connection, T_req equals the saved value (the deadline is not reset), and T1's outcome follows. K-M3: no payment is added after the restart; the request goes out; amounts as T1 |
| **S3-T8** | R1 | Kill points of the host: **K-H1** after receipt, before `force_plan` is saved; **K-H2** after the save, before the first broadcast; **K-H3** after the leaf kickoff confirmed | K-H1: m1 resends at the reconnection and the host answers by T_recv′ + 144 (T_recv′ its new receipt tip). K-H2 and K-H3: after restart the host resumes from `force_plan` and the chain, broadcasts only the missing steps, with the same txids as before, and never a second version; amounts as T1 |
| **S3-T9** (EL-1) | R6 | m1 (60,000) pays m2 an in-host invoice for its whole balance | m1's balance is 0 on both commitments and m2's is +60,000 exactly. m1 shows "drained" and the payout at E as not owed, with 100,000. m1's `watch_by` is gone. Host stopped: at E m1's channel payout confirms with its held txid and pays 100,000 to m1's payout script. In a second run with the host up: the host forces m1 at `host_spare_by(m1)`; m1 receives nothing; m1's payouts are refused (input spent) |
| **S3-T10** (EL-2) | R6 | As T9, but m1's last payment fails back | m1's balance returns to exactly its value before the payment, and "drained" is never entered while the payment is in flight. A third run: drained m1 receives 500; `watch_by` returns in the crediting batch; the host then publishes a commitment revoked while m1 was drained (m1 at 0); the penalty takes the channel and m1 receives at least 500 (asserted) |
| **S3-T11** | R7 | Host stopped, before and after a request | The view's E, E + 1, `watch_by`, `close_ask_by(m1)` and `close_answer_due` equal the formulas of `exit.md` 4.4, computed from `exit_plan` by `tools/spec-vectors.py` (vectors added with this test) |
| **S3-T12** (P3, R2-10) | R8 | Every rule off, the host stopped; (i) no payment; (ii) a released, unremoved payment of 10,000 | (i) At E m1 is paid at least 60,000 with held txids. (ii) At `go_on_chain_by(h)` m1 leaves alone and ends with 60,000 + 10,000 at its scripts, less its fees (asserted) |
| **S3-T13** | R9 | m1 restored from a journal older than 3 revocations | No commitment from the journal is broadcast. Only `close_request` is sent, with no `channel_reestablish`. (i) Host answers: m1 receives its current balance exactly. (ii) The host publishes a revoked commitment: the tower's penalty takes it (amounts). (iii) The host is silent: `close_unanswered` offers only waiting for E (no leave-now choice, no commitment broadcast); at E the payouts from the 2.6 backup pay m1, found by the gap-limit scan (S20) |
| **S3-T14** | R9, OD-33 (a) only | m1's device lost, the host stopped after publishing the root kickoff | The restored wallet reads its path backup from the tower, checks every kickoff byte for byte against the rebuild and its signature against the aggregate key, and finishes its path; amounts as U-1 |
| **S3-T15** | R1 to R5 | Mutants of the changed lines: `CLOSE_ANSWER_BLOCKS` − 1 at the due-date check; T_req re-saved on a restart; `force_plan` saved after the first broadcast; the floor check removed; the topup removed | Each is killed by a test above (named in the mutant list) |

**Simulator first:** S3-T7 and S3-T8's kill points, and the arithmetic of `close_ask_by` and `close_answer_due` at the edges (tip = `close_ask_by(m)` accepted, + 1 refused; T_dl = `close_answer_due` not raised, + 1 raised).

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
| S3-4 | The screens and the local API: leave options, drained state, "not owed" line, dates (S3-R3, R6, R7) | FAST | 2 |
| S3-5 | The watch duty's end and return when drained | SAFE | 1 |
| S3-6 | G19 | SAFE | 1 |
| S3-7 | The regtests S3-T1 to S3-T14, the mutants and the signet runs S37, S38 | SAFE | 2-3 |

Total about 11-14 bd [I]; the plan has 10-13. Order: S3-2 and S3-3 (one PR, one commit each), then S3-5, then S3-4; S3-6 at any time. **Depends on** Slice 2 (balances, the channel engine's commitments, H6's engine) and the balance gate: no test above `UNPROTECTED_MAX` before the gate closes (section 6: the tests run scaled below the cap until then).

## 8. Owner decisions

### OD-33 (register row 159): the held set after an old host-kept backup

- **The position.** Row 159: a member restored from the host-kept backup lacks the signed tree of later factories, which is a loss unless the host or another member hands it back (`safety-rule.md` 11). Row 354 (T2-S1): no balance above zero until an independent copy holds the held set. Today's copy (`watchtower.md` 2.6, row 151) holds the payouts, the distribution transaction and the leaf transaction, not the path's kickoffs.
- **Options:**
  - **(a) The path backup.** Add the member's path kickoffs (d fixed kickoffs and the leaf kickoff, with their anchor-only children) to 2.6's payout backup, written in the same blob before `round_ack`. About 0.2 kB per level, encrypted, no new trust or privacy cost. A restored member can then leave alone before E (S3-T14).
  - **(b) Accept.** The 2.6 backup is the held set's independent copy. A restored member without its device journal is paid at E (at least its capacity) or by the host's answer to `close_request`, and cannot leave alone before E. Row 354 is read as satisfied by 2.6.
  - **(c) Verified hand-back.** As (b), plus the rule that a restored wallet accepts a signed tree from any source (host, another member, a tower) once every transaction is byte-equal to its rebuild and its signature verifies under the aggregate key. The tree is public and fully signed, so the source need not be trusted; only its availability is in question.
- **Recommendation: (a) with (c)'s rule.** Cheap, fail-closed, and it removes the only before-E dependency on the host after a restore. The designer warns that old backups are where clients go wrong (1242/1:406). (c)'s rule costs nothing and helps when the tower is lost too.
- **Unanswered by Slice 3's code start:** the spec stops at the question (the plan's section 11.6 for OD-28 and OD-33). Rows 151 and 354 stand as written: no credit above `UNPROTECTED_MAX` without an acknowledged 2.6 copy. S3-T14 is not built; S3-T13 is. Slice 3 is not delayed.
- **Revisit** if towers cannot hold the extra data, or when the rotation build changes what a member holds per factory.

### Other decisions Slice 3 relies on, none new

- **Row 184** (the host publishes and pays for a requested close): already CH-21's text; the owner confirms with OD-2's list.
- **The values of `exit.md` 4.3** (`CLOSE_ANSWER_BLOCKS` among them): proposed, owner to confirm, as every value there.
- **Open point 6** (`host_silent` under design 2 is an offer): `close_unanswered` follows it. If the owner makes `host_silent` automatic, `close_unanswered` follows too.

## 9. Decisions in this pass

- `[OPTIONS] D-s3spec-1 The value of close_answer_blocks — exit.md open point 39; channel.md CN-OP-5: 144 on signet; full-scope 01 EL-C4: 36 on signet, 144 on the main network — options: 36; 144; a per-member value n_host(m)·A + M_host — choice: the constant 144 with the floor (D + 3)·A + M_host checked at the proposal. 01's 36 is below the floor for every D ≥ 2 (38 at D = 2, 44 at D = 3 with A = 6, M_host = 8), so a host could not meet it. A constant is simpler to show and to test than a per-member value — revisit after S37 measures the real answer time, or if the main network's A changes the floor.`
- `[OPTIONS] D-s3spec-2 What "answered" means — CH-21 said "answer within close_answer_blocks by publishing" — options: the host's first broadcast; the leaf transaction confirmed; the host's current commitment confirmed — choice: the commitment confirmed. It is the only one the member can see on chain without the host, and the only one that puts its balance in an output it alone controls — revisit never.`
- `[OPTIONS] D-s3spec-3 Where close_answer_blocks lives — options: a lobby term (a new terms type number); an answer message; a constant of exit.md 4.3 copied into exit_plan — choice: the constant. No new number is taken, the member computes every date without the host, and exit_plan already fixes such values per factory and never loosens them — revisit if hosts need different values per lobby.`
- `[OPTIONS] D-s3spec-4 An unanswered request — the plan's EL-12: "the member treats the host as silent … and exits with exactly what it is owed"; exit.md 6.1 under design 2: host_silent is an offer (open point 6) — options: leave alone at once, automatically; offer leaving now or waiting for E — choice: the offer, as host_silent. Both branches pay at least B_m (S3-T4 asserts both), and waiting costs nothing beyond anchors — revisit with open point 6.`
- `[OPTIONS] D-s3spec-5 The pre-freeze for a person's request — options: send at once, every payment in flight resolving on chain; wait for them to settle, bounded — choice: wait at most PREFREEZE_S (60 s), only for a person's request, as exit.md 6.3 step 1. A restore or a failed channel sends at once — revisit if a host is seen stalling payments to delay requests (the wait is bounded, so it can only delay by 60 s).`
- `[UNCLEAR] D-s3spec-6 P3 under design 2 — docs/MULTI-FACTORY.md P3's test: "the app exits alone before start_leaving_by"; exit.md 6.1 under design 2: never leave alone for the end date — options: keep the INTERIM text; restate — choice: restated (S3-R8): the payouts at E armed per factory, and payment_on_chain armed per channel. The INTERIM text would make the wallet pay fees the payouts avoid — revisit if MULTI-FACTORY.md is rewritten for design 2 (its P3 row should then follow S3-R8).`
- `[UNCLEAR] D-s3spec-7 G24 — the gaps register lists G24 as open; exit.md 1.1 was corrected on 2026-12-10 (verifyscope M1), with the old sentence kept and MT-04 marking the exclusion — options: re-edit 1.1; check only — choice: check only; the coordinator closes G24 in the register — revisit never.`
- `[OPTIONS] D-s3spec-8 ended_how for an answered request — options: a new value 17 closed_on_request; the existing 9 forced_by_host — choice: 9. The transactions are H-1's exactly, no number is taken, and the member knows it asked (channel_status closing), so its activity entry can say "closed at your request" — revisit if diagnostics need to tell the two apart from exit_ended alone.`
- `[UNCLEAR] D-s3spec-9 Claiming the payout at E after a drain — 01 EL-C6; exit.md 6.1: payouts are published whatever the balance — options: claim; never claim; ask — choice: claim, as 6.1 requires, and say plainly on screen that it is not owed (S3-R6). Honest wallets that skip it would give the host design 1 back (6.1's rationale) — revisit if the owner wants a mode that never claims.`
- `[OPTIONS] D-s3spec-10 OD-33 — row 159 recommends extending the independent copy to every signed tree and payout — options: (a) the path backup; (b) accept the 2.6 payout backup; (c) verified hand-back from any source — recommendation: (a) with (c)'s rule; unanswered, today's rules stand and S3-T14 is not built — revisit if towers cannot hold the data.`
- `[UNCLEAR] D-s3spec-11 Row 107 (recovery without the host) — the plan: "shown by SN-5", a Slice 2 signet item — options: Slice 3 re-runs it; Slice 3 relies on SN-5's result and adds S37 with the host stopped after its answer — choice: the second; if SN-5 slips, Slice 3's done-when waits for it — revisit if SN-5 is dropped from Slice 2.`

## 10. Done when

- This spec has two SAFE reviews, with their findings fixed.
- S3-T1 to S3-T13 pass (S3-T14 too under OD-33 (a)). S3-T15's mutants are killed. S37 and S38 are logged in FUNDS.md with every coin recovered.
- The screens show S3-R3's offer, S3-R6's drained state and "not owed" line, and S3-R7's dates. A walkthrough and an automated run of the same steps go through the interface.
- G19's allow-list lines are gone. G24 is closed in the register.
- No piece is provisional.
