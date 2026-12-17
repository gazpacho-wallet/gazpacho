# The host's Lightning node: the port

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1, 2026-12-15** (job s5spec; plan draft 5, Slice 5 spec step: "`payment.md` and `host-node.md`, two reviews"). **Fix round 1, 2026-12-15** (review rev264, NACK at `2d500031`): `K_out` beside `K_node` (H-1); the fake node's guards a separate switch (M-3); the network check names the host's own network only (L-3); tips 2 ahead and 2 behind tested (L-4). Not itself reviewed again. It decides when the host's own node pays, holds, settles and cancels, so it is SAFE-lane work: two reviews before any code is built from it. Rule numbers carry the prefix HN-.

**What it is.** The host's Gazpacho program drives an ordinary Lightning node (LND first, `docs/HOST-NODES.md`) to pay and receive on the public network for its members (`payment.md` Part 2). This document fixes that link as a port of the host's program, alongside the chain and storage ports (`docs/notes/composite-node.md`): the operations, their inputs and outputs, idempotency, error classes, restart behaviour, and the first adapter's mapping onto LND. Only the host runs it. A member never talks to the node and never relies on it: every member check is in `payment.md` (PM-14, PM-16, PW-4, PW-13).

**Sources.** The designer is silent on the node software and on hold invoices; he expects "base" node software with a plugin or "side-daemon (LND)" handling the factory (1242/1:980) [S], which is this port's shape. LND's interface (`lnrpc`, `routerrpc`, `invoicesrpc`) is cited from its published definitions as `docs/HOST-NODES.md` checked them; every LND name and behaviour below is [U] until the adapter's code checks it against the pinned LND release (HN-OP-1). Marks as `payment.md`.

## Contents

1. The operations
2. Rules every adapter follows
3. Errors and classes
4. Restart and restore
5. The LND adapter
6. The fake node for tests
7. Design decisions
8. Open points
9. Tests

## 1. The operations

Every operation is called by the host's payment engine only after the record named in `payment.md` 25 is journaled. Amounts are msat, heights are block heights, times are Unix seconds.

| # | Operation | Inputs | Output |
|---|---|---|---|
| HN-1 | `pay` | invoice string; `amt_msat`; `fee_limit_msat`; `cltv_limit` (blocks from the node's tip); `max_parts` = 1; `timeout_s` | `succeeded(preimage, route_fee_msat)`, `failed(class)` or `in_flight` |
| HN-2 | `track` | `payment_hash` | `succeeded(preimage, route_fee_msat)`, `failed(class)`, `in_flight` or `unknown` |
| HN-3 | `hold_invoice` | `payment_hash`; `amt_msat`; `expiry_s`; `min_final_cltv_expiry_delta` (`c_ext`); description hash or none; private route hints: the node's choice | invoice string, or `failed(class)` |
| HN-4 | `settle` | preimage | `settled`, or `failed(class)` |
| HN-5 | `cancel` | `payment_hash` | `cancelled`, or `failed(class)` |
| HN-6 | `held_status` | `payment_hash` | `open`, `accepted(amt_msat, h_ext)`, `settled`, `cancelled` or `unknown`; `h_ext` the lowest `cltv_expiry` of the accepted parts |
| HN-7 | `info` | — | `ext_node_id`, the node's network, its tip, whether it is synced |
| HN-8 | `decode` | invoice string | the decoded fields, as BOLT 11 (used by `payment.md` PW-3; the host's own check stays `payment.md` PM-4's) |

HN-6 is also a stream: the adapter reports every change of a held invoice's state as it happens, and HN-6 by call answers the same question after a restart.

## 2. Rules every adapter follows

**HN-1a. One payment per hash, ever.** The adapter MUST NOT start a second `pay` for a `payment_hash` while `track` reports `in_flight` or `succeeded`, or after a `failed` that the engine has journaled (`payment.md` PW-9, PW-23). It MUST call `track` before any `pay` made after a restart. A node that itself refuses a second payment for one hash is a second guard, never the only one.

**HN-1b. Limits are hard.** `pay` MUST pass `fee_limit_msat` and `cltv_limit` to the node as limits the node enforces, and `max_parts` = 1. An adapter that cannot make the node enforce a limit MUST NOT offer `pay` (fail closed). The route fee actually paid is reported and journaled (`ext_pay_result`).

**HN-1c. No final answer, no failure.** `in_flight` is never turned into `failed` by the adapter, by a timeout of its own or of the call. A call that returns nothing (a lost connection, a crash) means "unknown" and is answered only by `track`.

**HN-3a. The secret never reaches the node before release.** `hold_invoice` takes the hash only. The preimage reaches the node only in `settle`, after the member has released it and the host has journaled it (`payment.md` P12).

**HN-3b. The hold invoice's fields are the engine's.** `min_final_cltv_expiry_delta` is exactly `c_ext`; the amount exactly `amt_ext`; the expiry at most the member's. The adapter reads the string back with `decode` and refuses to return one whose fields differ.

**HN-5a. Cancel is idempotent and prompt.** The engine calls `cancel` at once on every failure of a held payment (`payment.md` PW-16). Cancelling an unknown, cancelled or settled invoice is not an error.

**HN-4a. Settle is idempotent.** `settle` on an already settled invoice returns `settled`. On a cancelled invoice it returns `failed(cancelled)`, which the engine journals as the host's loss (`payment.md` 25).

**HN-7a. The node must match the wallet.** At start and before every `pay` and `hold_invoice`, the adapter checks with `info`: the node's network is the host's own network, as the wallet's network setting names it (any other stops the port); the node is synced; and its tip is within 2 blocks of the host's counted tip (`exit.md` 4.6). Otherwise every operation but `track`, `held_status`, `settle` and `cancel` returns `failed(node_unready)`. This rule adds no refusal of its own for any network: which networks a host may run on is the wallet-wide bar alone (fix round 1, rev264 L-3; placed after the list in fix round 2, rev264b L-b3). The host never pays or holds against a node that disagrees with its own chain view.

**HN-7b. `ext_node_id` is stable.** The adapter reports the node key it finds. A change between two starts stops wider payments until the host operator confirms it; members refuse a changed key until it is signed anew (`payment.md` PW-OP-5).

**HN-9a. Credentials.** The node's credentials (for LND, a macaroon and a TLS certificate) are read from files named in the host's configuration, with owner-only permissions. They are never passed as command arguments or environment variables, never logged, and never sent to a member. The adapter asks for the least rights its operations need (for LND, a macaroon limited to the calls of section 5).

**HN-9b. Holding is short.** No held payment is kept past `hold_max_s` from acceptance (`payment.md` PW-16), whatever the node would allow.

**HN-B1. How the engine's side applies these rules** (Slice 5 piece 2, `gazpacho/host_node.h`; tentative with the rest). The rules above are applied once, in a layer between the payment engine and any adapter, so no adapter has to get them right alone:
- HN-1a: `track` is called before **every** `pay`, not only after a restart; a payment the node knows (in flight, succeeded or failed) is reported and never started again (`payment.md` PW-23);
- HN-1c: "the node did not answer" is a state of its own, distinct from `track`'s `unknown` (the node has no payment for the hash). A `pay` that returns nothing, or returns `already_paid` or `node_unready`, is settled by `track`; only `track`'s `unknown` after a `node_unready` answer is reported as a failure (nothing started);
- before `pay` (after the HN-1a `track`), the invoice string is decoded by the node (HN-8) and must name the engine's hash and amount on the wallet's network (`invoice_refused` otherwise, nothing asked of the node);
- HN-3b: the read-back also checks the payee is the confirmed `ext_node_id`, the description hash (present and equal, or absent when none was asked) and the network; a refused hold invoice is cancelled at once;
- HN-7a, HN-7b: a node on another network stops the port at start; a node reporting another key than the one last confirmed is refused until the operator confirms it; both are re-checked before every `pay` and `hold_invoice`;
- section 4, H22: `pay`, `hold_invoice` and `settle` wait until the restore guard proves the records current; `cancel`, `track` and `held_status` are always served;
- HN-9b: a hold ends at `hold_max_s` (held to 600 s), at `tip > h_ext − Δ_ext − c_m`, or when the clock reads before its acceptance.
- **Fix round 1 (review A of #279).**
  - L-1: a `pay` that got no answer, followed by `track`'s `unknown`, is still "no answer", never "never started": the request may reach the node late. The engine must neither fail the member back nor pay again until `track` gives a final answer, or until the node can no longer start it: GZ_HN_LATE_SLACK_S (600 s) past both the invoice's expiry and the call's timeout (`gz_hn_lost_pay_final`; a node refuses an expired invoice [U, HN-OP-1]). Section 3's "track answers `unknown`" is read as: `unknown` when no `pay` was sent, or after that bound. `payment.md` 25's restart rule "unknown to the node: pay once more" is open on the same point (D-s5p2-7).
  - *Slice 5 piece 3 applied D-s5p2-7:* the engine calls `pay` only from the run that saved P8, and only once. Every later look, and every one after a restart, is `track`. `unknown` fails the member back (class `timeout`) only once `gz_hn_lost_pay_final` holds; `in_flight` never does. Rules 30 and 32 of `gazpacho/payment_rules.h`, proved by `test_payment_extpay` and its rule-off builds (the guard off: rule 30 off pays the hash twice when the first request lands late, a loss of 49,974,000 msat in the test's figures).
  - L-2: `pay` is given the tip its limit was counted from (PW-8 step 5's `max(tip, node tip)`); if the node's tip has moved past it by the call, the limit is lowered by the difference.
  - L-3: a `hold_invoice` whose answer was lost is cancelled at once.
  - L-4: the read-back refuses an invoice dated more than 30 s after the host's clock.
- **Fix round 2 (review B of #279).**
  - M-b1: the HN-1a `track` runs before the invoice is decoded, so a payment the node knows is reported whatever `decode` does. A `decode` that gives no answer is "no answer", never `invoice_refused` (the request may be a repeat of one the node is still making). The decode check above therefore happens after `track`, and only for a hash the node does not know.
  - M-b2: a `succeeded` answer, from `pay` or `track`, counts only when SHA256(preimage) is the payment hash. Otherwise it is read as no answer, never as a success or a failure; the engine asks `track` again. A wrong preimage journaled as final would let the member refuse while the node has paid.
  - M-b3: the L-2 recount is tested at a move of 1 and 2 blocks, at the limit and one under.
  - L-b1: a `hold_invoice` whose answer was lost is cancelled only when `held_status` shows the hold OPEN or unknown; an accepted hold (a payer's money locked) is left alone. The engine never asks again for a hash whose string it delivered.
  - L-b2: `gz_hn_lost_pay_final` also needs the chain to have moved: the tip at least one block per 20 minutes of the span past the tip at the send (half the expected rate), and at least 2 blocks, so a forward jump of the wall clock alone never makes a lost request final. A request that arrives late is counted by the node from its tip at arrival, so its expiry can land past `h_in − Δ_pay` by the blocks it was late; L-2 covers only the tip at the call, and Δ_in's extra A is what absorbs a late arrival.
  - L-b3: a `succeeded` route fee above the fee limit is flagged (`fee_over_limit`) for the engine to log; the success itself stands, since the preimage is real.

## 3. Errors and classes

The adapter maps every node error to one class. The engine maps classes to the member's failure codes (`payment.md` PW-22).

| Class | Meaning |
|---|---|
| `no_route` | No route within the fee and CLTV limits, or the node's own liquidity is short |
| `timeout` | The node gave up before any part left it |
| `payee_refused` | The outside payee failed it as unknown or wrong details |
| `already_paid` | The node reports a payment for this hash in flight or done (HN-1a's second guard) |
| `node_unready` | HN-7a failed, or the node is unreachable |
| `invoice_refused` | The node will not pay or create this invoice (wrong network, expired, bad fields) |
| `cancelled` | A held invoice was cancelled (by the engine, or by the node near its expiry) |
| `other` | Anything else; treated as a final failure only for `pay` answers the node itself marks final |

`node_unready` for `pay` is not final: the engine fails the member's payment back only if no `pay` was started (its `ext_pay` record shows no call, or `track` answers `unknown`); after a `pay` with no answer, `unknown` counts only once the request can no longer start, HN-B1 L-1).

## 4. Restart and restore

- After a restart of the host's program, the engine calls `track` for every `ext_pay` without a result, and `held_status` for every `ext_hold` without an end, before anything else on the member's channels (`payment.md` 25).
- After a restart of the node alone, the adapter reconnects and re-subscribes to held-invoice changes; nothing is assumed about the time in between: `held_status` is asked again for every open hold.
- **A held payment across a node restart** is the node's behaviour to measure (HN-OP-2). Until measured, the engine treats a node restart as possibly cancelling every held payment: it does not offer a held payment to a member after a node restart until `held_status` reports it accepted again.
- After a **restore** of the host's program, `safety-rule.md` H22 applies: no `pay`, `hold_invoice` or `settle` until the guard proves the records current. `cancel` of a held invoice the host has no record of is always allowed.

## 5. The LND adapter

First adapter (`docs/HOST-NODES.md` order). Every name is LND's published interface [U, HN-OP-1].

| Operation | LND call | Notes |
|---|---|---|
| HN-1 `pay` | `routerrpc.Router.SendPaymentV2` | `payment_request`; `amt_msat` only when the invoice has none (never: amountless invoices are refused, PM-D5); `fee_limit_msat`; `cltv_limit`; `max_parts` = 1; `timeout_seconds`; `no_inflight_updates`; `allow_self_payment` false; `amp` false |
| HN-2 `track` | `routerrpc.Router.TrackPaymentV2` | Status `IN_FLIGHT`, `SUCCEEDED`, `FAILED`; "payment not found" is `unknown` |
| HN-3 `hold_invoice` | `invoicesrpc.Invoices.AddHoldInvoice` | `hash`, `value_msat`, `expiry`, `cltv_expiry` = `c_ext`, `description_hash`, `private` true |
| HN-4 `settle` | `invoicesrpc.Invoices.SettleInvoice` | `preimage` |
| HN-5 `cancel` | `invoicesrpc.Invoices.CancelInvoice` | `payment_hash` |
| HN-6 `held_status` | `invoicesrpc.Invoices.LookupInvoiceV2`; `SubscribeSingleInvoice` for the stream | States `OPEN`, `ACCEPTED`, `SETTLED`, `CANCELED`; `h_ext` from the accepted HTLCs' `expiry_height` |
| HN-7 `info` | `lnrpc.Lightning.GetInfo` | `identity_pubkey`, `chains`, `block_height`, `synced_to_chain` |
| HN-8 `decode` | `lnrpc.Lightning.DecodePayReq` | — |

**Failure reasons** (`lnrpc.PaymentFailureReason`) [U]: `FAILURE_REASON_NO_ROUTE` and `FAILURE_REASON_INSUFFICIENT_BALANCE` → `no_route`; `FAILURE_REASON_TIMEOUT` → `timeout`; `FAILURE_REASON_INCORRECT_PAYMENT_DETAILS` → `payee_refused`; `FAILURE_REASON_ERROR` and `FAILURE_REASON_CANCELED` → `other`. A `SendPaymentV2` refused as already in flight or already succeeded → `already_paid`.

**`K_out` for LND** is the node's outgoing broadcast delta (how many blocks before or after an outgoing HTLC's expiry LND goes on chain for it) plus the blocks its commitment and HTLC-timeout take to confirm at its fee policy; the next hop can claim with the secret until then [U]. `payment.md` PW-D12 uses 24 as a placeholder.

**`K_node` for LND** is the margin at which LND stops holding an accepted HTLC of a hold invoice near its expiry, and goes on chain for it [U]. It is measured on regtest before code (HN-OP-2); `payment.md` uses 10 as a placeholder.

## 6. The fake node for tests

**HN-9. A fake node implements the port** for the simulator: it keeps a ledger of the node's balance, the outside payee's and the route's, answers each operation from a script (success after n blocks, failure with a class, in flight forever, unknown, a cancel at `h_ext − K_node`, a crash between call and answer), and has its own copies of HN-1a and HN-1b as a **guard switch**, separate from the engine's rules (fix round 1, rev264 M-3):
- **guard on** (the default, and every rule-on run): the fake refuses a second payment for one hash and any route above the fee or CLTV limit, as a real node is expected to;
- **guard off** (every rule-off run: SIM-W2, SIM-W3, SIM-W4, SIM-W17, SIM-W18, HN-T1, HN-T2, HN-T3): the fake pays whatever it is asked, records each violation (a second payment for a hash, a fee or CLTV above the limit) in its ledger, and the test asserts the loss there. A rule-off run with the guard on proves nothing and is not a valid run of that test.

The same tests run against LND on regtest (`payment.md` 28), where the node's own guards stay as LND has them.

## 7. Design decisions

- **HN-D1 [OPTIONS] Where the node link lives** — designer: a plugin or "side-daemon (LND)" handles the factory (1242/1:980) — options: (a) a port of the host's program with one adapter per node; (b) a plugin inside each node; (c) the built-in node only — **(a)** now, LND first: no code inside the node, and the engine's rules stay in one place; (c) later removes the adapter — revisit when the built-in node lands.
- **HN-D2 [OPTIONS] What the adapter may decide** — options: (a) the adapter decides retries and failures; (b) the adapter only reports; the engine decides — **(b)**: every money decision (fail back, settle, cancel) follows a journaled record in the engine (`payment.md` 25); the adapter never fails an in-flight payment (HN-1c) — revisit never.
- **HN-D3 [UNCLEAR] A held payment across a node restart** — `docs/HOST-NODES.md` lists it as to verify — options: assume it survives; assume it may be cancelled — **assume it may be cancelled** (fail closed, section 4) — revisit when HN-OP-2 measures it.

## 8. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| HN-OP-1 | Every LND name and behaviour of section 5 [U] | The adapter's code piece | Check against the pinned LND release's `.proto` files and a regtest run before merging the adapter |
| HN-OP-2 | `K_node`, `K_out` (with LND's broadcast deltas and confirmation at the host's fee policy), the longest hold, and held payments across an LND restart | Regtest measurement | Measure first; `Δ_ext` and `Δ_pay` use the measured `K_node` and `K_out` plus 2 |
| HN-OP-3 | Core Lightning adapter (a hold plugin), Nostr Wallet Connect, Eclair, LDK | Later | As `docs/HOST-NODES.md`'s order |

## 9. Tests

Each against the fake node in the simulator and, where marked, LND on regtest. Each asserts outcomes (balances in the fake's ledger, the journaled records, the invoice's state), and each rule switched off shows the loss.

| # | Rule | Scenario | Pass when | Rule off shows |
|---|---|---|---|---|
| HN-T1 | HN-1a | `pay` called again after a restart for a hash in flight (fake and LND) | One payment; `track` consulted first | Engine rule off and the fake's guard off (HN-9): two payments in the fake's ledger; the host's loss of one `amt_out` + route fee |
| HN-T2 | HN-1b | Route needs fee limit + 1 msat; CLTV limit + 1 block | `failed(no_route)`; nothing paid | Limits not passed and the fake's guard off: paid above the quote, the violation recorded; the host's loss of the excess |
| HN-T3 | HN-1c | The call's connection drops while the fake pays | Engine gets `unknown`, calls `track`, ends as the fake's answer | A failure while in flight: the host's loss (as `payment.md` SIM-W4) |
| HN-T4 | HN-3b | The fake returns a hold invoice with `c_ext` − 1, another amount | Refused by the adapter; `ext_hold` ends cancelled | The member refuses it (PW-13); no loss, a refused receive |
| HN-T5 | HN-4a, HN-5a | `settle` twice; `cancel` of unknown, settled, cancelled; `settle` after the fake's own cancel | Idempotent answers; the late settle reported `failed(cancelled)` and journaled as the host's loss | — |
| HN-T6 | HN-7a | Node on another network; node 3 blocks behind; 3 ahead; not synced; then 2 ahead and 2 behind (fix round 1, rev264 L-4) | Off by 3 or unsynced: `pay` and `hold_invoice` refused `node_unready`, `track`, `settle`, `cancel` still served. Off by 2 either way: served, and `pay`'s CLTV limit counted from the later of the two tips (`payment.md` PW-8 step 5; SIM-W18) | Payment against a chain view 3 blocks off; with the later-tip rule off and the node 2 ahead, the node's expiry 2 blocks late (SIM-W18) |
| HN-T7 | HN-9a | Credentials file world-readable; credentials given in the environment | The port refuses to start; nothing logged | — |
| HN-T8 | HN-9b, section 4 | Member silent: the hold kept `hold_max_s` + 1 s; node restart with a held payment (LND regtest) | Cancelled at `hold_max_s`; after the restart nothing offered until `held_status` reports accepted | — |
