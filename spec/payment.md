# Payments through the host

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1, 2026-12-08** (`docs/SLICE-2-PLAN.md` piece SL2-A5a; `channel.md` open point CN-OP-10). Not itself reviewed. It moves money, so it is SAFE-lane work: two reviews before any code is built from it.

**A marked, dated exception to the frozen proto specs (2026-12-08).** The owner keeps `spec/` as the proto specs while a new set is written (owner, 2026-12-07). Whether new rules go here or only into the new set is the owner's open call (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227). This document follows D2B-19's recommendation: write it in `spec/`, which governs the code, and carry it into the new set.

**What it builds on, and what it does not redo.** The channel between the host and one member is `channel.md` (draft 1.2 on `main`; draft 1.3 in its further review round, piece SL2-A5g, pull request #176). The design-2 records, the host's restore rule (`safety-rule.md` H22) and the tower's payout backup are DESIGN-2-BUILD's spec piece S4 (pull request #167). This document cites both and restates neither. Its rule numbers carry the prefix PM-.

**Sources.** The designer's posts are the authority: Delving Bitcoin topic 1143 posts 1, 16 and 26, and topic 1242 post 1, read first-hand on 2026-12-08 as raw Markdown [S]. Topic 1242 post 1 came back only in part verbatim. Quotes from its later sections are taken through `channel.md`, which read it in full on 2026-12-07, and are marked so. superscalar.win (the copy of 2026-12-06), upstream SuperScalar at the pinned `50f7fa13`, and the BOLTs are evidence only. Where a BOLT 4 failure code or requirement is cited from memory and not re-read against the merged text, it is marked [U]. Each [U] is re-checked by piece SL2-C4a, the read-only review of the onion against BOLT 4.

**Marks.** As `exit.md`: **[S]** checked in a primary source; **[C]** read in code (file:line); **[R]** reasoning; **[U]** from a source, not re-verified.

**Requirement words.** MUST, MUST NOT, SHOULD and MAY as in BOLT 0. "The payer", "the payee" and "the host" are the three programs. Two members of one host pay each other through it. The host's link to the wider Lightning network is out of scope (1.1).

## Contents

1. Scope and terms
2. Invoices
3. The route and the onion
4. The payer
5. The host forwarding
6. The payee
7. Failure codes
8. What is saved before what is sent
9. Restart rules, by role
10. Payment states
11. Who publishes a requested close; the host's restore rule
12. The designer, the docs and our code, point by point
13. Design decisions
14. Open points
15. Tests

## 1. Scope and terms

### 1.1 Scope

In: a payment from one member of a host to another member of the same host, through the host as the single hop. It covers the invoice, the route, the onion, every party's checks, the records each journals, and the restart rules, for all three roles.

Out:
- the channel's own transactions, messages and limits: `channel.md`;
- message numbers and encodings: `messages.md` 14 (SL2-A5b);
- record types: `journal.md` 9.2 (SL2-A5d);
- on-chain claims of a payment: `exit.md` P-1 and 5.1 (SL2-A5e; moved into Slice 2 by decision S2-D3, register row 206);
- payments to or from the wider Lightning network: a later slice (`docs/SLICES.md`);
- multipath, keysend, BOLT 12 offers, trampoline, blinded paths, PTLCs: not in Slice 2.

### 1.2 Terms

| Term | Meaning |
|---|---|
| Payer, payee | Members of the same host. The payer's channel is `ch_in`, the payee's `ch_out` |
| `h_in`, `h_out` | The `cltv_expiry` of the payer's payment on `ch_in` and of the host's payment on `ch_out` |
| `c` | The invoice's `min_final_cltv_expiry_delta` (BOLT 11 tagged field `c`) |
| `fwd_delta` | The host's forwarding delta, sent to each member at channel opening (`messages.md` 14, `open_channel` record 32) and written by the payee in the route hint |
| `n(m)` | For member m at depth d: d + 3, the transactions on m's path plus the commitment (`exit.md` 4.4, H18) |
| `D_max` | The depth of the deepest leaf in any live factory of the host |
| `alias(ch)` | An 8-byte short channel id the host assigns at random to each member channel. The member learns it in `channel_ready` (`messages.md` 14). The channel is never announced (`channel.md` CN-6) |
| `node_key(ch)` | The member's per-channel node key, which signs its invoices and decrypts its onions (`docs/notes/keys.md` 12) |
| A, B, M, `M_host`, `PAY_STOP` | `exit.md` 4.3 |
| `host_stop_credit(m)`, `host_force_by(m)`, `go_on_chain_by(h)` | `exit.md` 4.4 |
| L1 to L10, S1 to S5 | `channel.md` 7.3 and 9.4 |

## 2. Invoices

**PM-1. One BOLT 11 codec: the imported `bolt11.c`.** Invoices are encoded and decoded by the import's `bolt11_encode` and `bolt11_decode` [C: `core/superscalar/include/superscalar/bolt11.h:72-87`; `core/superscalar/src/bolt11.c`]. No second codec is written. Three facts of that code bind the rules below:
- the decoder fills `min_final_cltv_expiry` with 18 when field `c` is absent [C: `bolt11.c:303`], and the encoder omits `c` when it equals 18 [C: `bolt11.c:609`];
- the decoder accepts an invoice without `payment_secret` and only reports `has_payment_secret` [C: `bolt11.c:422`];
- the decoder accepts the network prefixes `bc`, `bs`, `tb`, `tbs`, `tb4` and `bcrt` [C: `bolt11.c:209`].

So the payer's checks of PM-4 are Gazpacho's, outside the import.

**PM-2. The payee's invoice.** The payee's wallet (writer) builds every invoice as follows:
- **the preimage**: 32 bytes from the randomness port's **secret** class; `payment_hash` = SHA256(preimage);
- **`payment_secret`** (field `s`): 32 further secret random bytes, a different value for every invoice;
- **the amount**: present. An invoice without an amount is not issued in Slice 2 (PM-D5);
- **`c`**: at least `(n(payee) + 1)·A + (B − 1) + M`, at the payee's own depth and constants (`exit.md` 4.4; `channel.md` L8), and always above 18, so the encoder always writes it. 52 blocks in T1 at d = 2 on signet. The payee (writer) MUST check after encoding that decoding the string gives back its own `c`, and refuses to return the invoice otherwise;
- **expiry** (field `x`): the request's `expires_in_s` (`local-api.md` 17);
- **features** (field `9`): `var_onion_optin` and `payment_secret` set as required (bits 8 and 14); `basic_mpp` not set (decision S2-D8: no multipath);
- **route hint** (field `r`): exactly one hint of one hop: the host's node id (its long-term key, `docs/notes/keys.md` 1), `short_channel_id` = `alias(ch_out)`, `fee_base_msat` and `fee_proportional_millionths` = the frozen terms' values (`terms.md` types 66 and 68; decision S2-D7: 0 on signet), and `cltv_expiry_delta` = `fwd_delta`;
- **network**: the BOLT 11 prefix of the wallet's own network: `lntbs` on signet, `lntb` on testnet, `lnbcrt` on regtest; never `lnbs` or `lntb4`;
- **signed** with `node_key(ch_out)`. The payee's node id is that key, not the member's BOLT 8 key, so invoices from two of its channels cannot be linked by node id.

**PM-3. Before the invoice is returned.** The payee journals the `invoice` record (`journal.md` 9.2: preimage, `payment_secret`, amount, `c`, expiry, channel) in an anchored batch, and only then returns the string. An invoice lost in a crash before that batch is confirmed was never shown, so it cannot be paid. One issued after it can always be fulfilled, whatever restarts follow.

The payee MUST NOT issue an invoice for a channel that fails L1 (not a design-2 factory, `channel.md` 14) or when the amount plus its balance and pending incoming payments would break L2, L2a or L5 at the time of issue (`local-api.md` 17 `above_receivable`). These checks are repeated when the payment arrives (PM-14); the early one only spares the payer a failure.

**Rationale.** The import's codec is already pinned and fuzzed with the tree code. The two facts that would bite are a missing `payment_secret`, which BOLT 11 makes mandatory, and the silent default of 18 blocks for `c`, far below L8. Both are closed at the edges: the payer refuses the first (PM-4), and the payee checks its own `c` (PM-2). The per-channel node key keeps the factory-level BOLT 8 key out of invoices, which a payer may pass on.

## 3. The route and the onion

**PM-5. The host is the single hop.** Every Slice 2 payment has exactly two hops: the payer → the host over `ch_in`, and the host → the payee over `ch_out`. The payer finds `ch_out` only through the invoice's route hint (PM-2). There is no gossip and no path finding.

**PM-6. The onion is BOLT 4's** (decision S2-D6, option (a)). The payer builds a BOLT 4 onion of 1,300 bytes for two hops, with TLV payloads [U: BOLT 4 "Packet Structure", "Payload Format"]:

| Hop | Node id the layer is encrypted to | Payload |
|---|---|---|
| 1, the host | the host's long-term key | `amt_to_forward` = the amount the payee receives; `outgoing_cltv_value` = `h_out`; `short_channel_id` = `alias(ch_out)` |
| 2, the payee | `node_key(ch_out)`, the invoice's payee | `amt_to_forward` = the invoice amount; `outgoing_cltv_value` = `h_out`; `payment_data` = (`payment_secret`, `total_msat` = the invoice amount) |

The amounts: the payer offers `amt_in = amt_out + fee`, with `fee = fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` from the hint. The expiries: `h_out = tip + c` at the payer's tip, and `h_in = h_out + fwd_delta`. The payer adds no "shadow" delay in Slice 2: there is one possible route, so a shadow hides nothing from the host.

**The code.** There is no onion code in Gazpacho or in the import: upstream's `onion.c` and `onion_last_hop.c` are not taken [C: `core/superscalar/IMPORT.md:62` lists the parts not taken; no file outside the import mentions an onion]. Pieces SL2-C4a (read-only review of upstream's onion against BOLT 4) and SL2-C4b (the pinned import and its glue, with BOLT 4's test vectors) supply it.

**PM-7. `fwd_delta`.** The host (writer) MUST send, in every `open_channel`, a `fwd_delta` of at least `(D_max + 4)·A + (B − 1) + M_host`. That is H18's largest value: n = `D_max` + 3 for the deepest payer it might forward from, so 52 blocks on signet with `D_max` = 3. It MUST NOT change it for the channel. It is the host's own protection (PM-12), sent so that the payee can write it into its invoices.

**Rationale.** BOLT 4's onion keeps the payee's identity and the amount it receives from the payer's own view of the route, and it is what a later "wider network" slice needs in any case (S2-D6). Two hops is what Lightning already does for a private channel with a route hint. `fwd_delta` sits in the channel, not in the lobby terms, because it depends on the host's other factories, which the terms of one lobby cannot know.

## 4. The payer

**PM-4. Decoding.** The payer's wallet (reader) MUST refuse an invoice, with the `local-api.md` 17 reason in brackets, unless:
- it decodes with `bolt11_decode`, and its signature verifies against the payee key it names or recovers [C: `bolt11.c:508-527`] (`not_an_invoice`);
- its prefix is the wallet's own network's, as PM-2 lists (`wrong_network`). `lnbs` and `lntb4` are refused on every network;
- it is not expired at the wallet's clock (`expired`);
- it carries `payment_secret` (`has_payment_secret` = 1) and an amount (`not_an_invoice`);
- it sets no feature bit the wallet does not know as required (`not_an_invoice`);
- its route hint names the payer's own host as the one hop (open point PM-OP-1: the reason for an invoice that does not, until `local-api.md` 17 gains one, is `no_channel`);
- the amount plus the fee is at most the payer's `can_send_sat` (`not_enough_balance`), at least the host's `payment_min_sat` and at most its `payment_max_sat` (`terms.md` 4.6; `below_payment_min`, `above_payment_max`), and the fee is within the person's routing limit (`over_routing_limit`);
- `tip < host_stop_credit(payer)`, computed from the payer's own `exit_plan` (`exit.md` 4.4). Past it the host refuses the payment (PM-12), so the payer refuses first (`too_close_to_end`).

**PM-8. Sending.** For a `POST /api/v1/payments` that passed PM-4 and its confirmations (`local-api.md` 17):
1. The payer journals the `payment_out` record (`journal.md` 9.2): its `request_id`, the invoice, `payment_hash`, `amt_in`, `h_in`, the channel and state `pending`. This is **before** it sends `update_add_htlc`. A second request with the same `request_id` returns the same payment and sends nothing (SL2-C2).
2. It sends `update_add_htlc` and runs the update as `channel.md` 9, mirrored: the payer's S1 to S3. The payer's own outgoing payment needs no cap of its own (`channel.md` 7.3, final paragraph).
3. On the host's `update_fulfill_htlc`, it checks SHA256(preimage) = `payment_hash`, journals the preimage in `payment_out`, and runs the removal round. The payment is `done` once the removal is irrevocably committed. The preimage is the payer's proof of payment.
4. On `update_fail_htlc`, it decodes the failure (PM-15) and marks the payment `failed` with that reason once the removal is irrevocably committed.

**PM-9. The payer has no on-chain deadline.** If `ch_in` goes on chain with the payment pending, the payer reclaims it after `h_in` by the timeout path (`exit.md` P-1 step 5). If nothing is on chain at E, the design-2 payout pays the payer its whole channel output, pending payment included (P-1 step 6). Either way the payer loses at most what it chose to pay. The point 9 narrowing of `docs/SLICE-2-PLAN.md` (S2-D16) applies.

## 5. The host forwarding

**PM-10. The host's checks**, in this order, on an `update_add_htlc` from the payer that is irrevocably committed on `ch_in`. Nothing is forwarded before that, as BOLT 2 requires [U: BOLT 2, "Normal Operation"]. Each failure fails the payment back on `ch_in` with the BOLT 4 code in brackets (7):
1. the onion decrypts and its HMAC verifies (`invalid_onion_hmac`, `invalid_onion_key`, `invalid_onion_version`, through `update_fail_malformed_htlc`); its payload is a valid hop-1 payload (`invalid_onion_payload`);
2. `short_channel_id` is the alias of a live member channel of this host (`unknown_next_peer`);
3. `ch_out` is in a design-2 factory, its channel engine is not frozen, failed or leaving, and the payee is connected (`temporary_channel_failure`);
4. **the stop dates:** `tip < host_stop_credit(payee)` and `tip < host_stop_credit(payer)` (`channel_disabled`). The first is `exit.md` 4.4's rule. The second is PM-12;
5. **the payment limits** of the frozen terms: `payment_min_sat ≤ amt_out ≤ payment_max_sat` (`amount_below_minimum`, `temporary_channel_failure`), and the payee's pending incoming value, with this payment, at most `max_in_flight_sat` (`temporary_channel_failure`) (`terms.md` 4.6, register row 171);
6. **the fee:** `amt_in − amt_out ≥ fee_base_msat + ⌊amt_out · fee_proportional_millionths / 10^6⌋` (`fee_insufficient`);
7. **the deltas** (decision S2-D9, option (a)): `h_in − h_out ≥ (n(payer) + 1)·A + (B − 1) + M_host` (`incorrect_cltv_expiry`); and `h_out ≥ tip + (n(payee) + 1)·A + (B − 1) + M_host`, H18 (`expiry_too_soon`);
8. **the channel limits toward the payee**, which the host (writer) MUST keep so that the payee never has to refuse (`channel.md` 7.3, 7.4): L2, L2a, L3, L4, L6 and L10 as the payee will compute them, and CH-14's host floor (`temporary_channel_failure`).

**PM-11. Forwarding.** When every check passes:
1. The host journals the `forward` record (`journal.md` 9.2): `ch_in` and its HTLC id, `ch_out` and the HTLC id it will use, `payment_hash`, `amt_in`, `amt_out`, `h_in`, `h_out`. The batch is anchored. This is **before** the outgoing `update_add_htlc` (decision S2-D4, register row 207).
2. It sends `update_add_htlc` on `ch_out` with the onion's next layer and runs the update (`channel.md` 9.3).
3. **On the payee's `update_fulfill_htlc`**, the host checks the preimage against `payment_hash` and journals `forward_preimage` (`journal.md` 9.2), in an anchored batch, **on receipt**. That is before it sends any `revoke_and_ack` or `commitment_signed` on `ch_out`, and before anything on `ch_in` (S2-D4). After either message the payee no longer retransmits the fulfil (BOLT 2 retransmission), so a preimage not on record by then could be lost to a crash.
4. It then sends `update_fulfill_htlc` on `ch_in` and runs both removal rounds. It never removes the payment from `ch_out` before `forward_preimage` is on record.
5. **On the payee's `update_fail_htlc`** (or `update_fail_malformed_htlc`), it runs the removal on `ch_out`. Once that is irrevocably committed, it fails the payment on `ch_in`, wrapping the payee's failure as BOLT 4's intermediate node does [U: BOLT 4 "Returning Errors"], and journals `forward_resolved`.

**PM-12. Why the host checks the payer's side too.** These rules protect the host's own money only. A member's safety MUST NOT depend on them (`exit.md` 9, "its safety MUST NOT depend on them").
- *The incoming delta* (S2-D9). Once the payee releases the secret, at the latest on chain by `h_out`, the host must be able to claim the payment from a silent payer on chain before `h_in`. That needs the payer's whole path, `n(payer) + 1` confirmations. Without it, the host pays the payee and cannot collect from the payer (scenario R2-4 of `docs/SLICE-2-PLAN.md`, the host's loss).
- *The payer's stop date* (new here; decision PM-D3). Under design 2, if `ch_in`'s output is still unspent at E, the payout pays the payer its whole channel output, pending payments included (`exit.md` P-1 step 6). So a payment the host forwarded from a payer whose factory reaches E unresolved is paid to the payee by the host and kept by the payer. `host_stop_credit(payer)` bounds it as it bounds credit toward a member. The host MUST also not forward when `h_out > host_force_by(payer)`: a secret learned at `h_out` must leave time to force the payer out with the claim before E.

**PM-13. The host never keeps a payment it can resolve.** The host MUST fail back on `ch_in` any payment it does not forward. It MUST fulfil upstream at once a payment whose secret it holds (PM-11 step 4), and it MUST go on chain for `ch_in` by `go_on_chain_by(h_in)`, computed at its own `M_host`, when the payer neither fulfils nor removes it (`channel.md` 7.3, "The host's own timing"). That last case is the host's own money.

## 6. The payee

**PM-14. Final-hop checks**, on an `update_add_htlc` from the host, before the payee commits it (signs a commitment that contains it), in this order. "Fail back" and "refuse" are `channel.md` 7.4's.
1. **The channel's limits**: L1 to L7 and L10 (`channel.md` 7.3). A failure **refuses** (`update_refused`), except as 7.3 says;
2. **the onion** (on the committed payment): it decrypts with `node_key(ch_out)`, its HMAC verifies, and it is a valid final payload (`invalid_onion_*`, `invalid_onion_payload`);
3. **the invoice**: `payment_hash` names an `invoice` record of this channel that is not expired and not already paid (`incorrect_or_unknown_payment_details`). A second payment for the same hash after one was fulfilled fails, so an invoice is paid once;
4. **`payment_secret`**: present, and equal to the invoice's, compared in constant time (`incorrect_or_unknown_payment_details`);
5. **the amount**: `total_msat` = the invoice amount (no multipath); the received amount at least the invoice amount and at most twice it; `amt_to_forward` at most the received amount (`incorrect_or_unknown_payment_details`; `final_incorrect_htlc_amount` for the last) [U: BOLT 4, final node requirements];
6. **the expiry**: `outgoing_cltv_value` at most the HTLC's `cltv_expiry` (`final_incorrect_cltv_expiry`); and **L8**, `h ≥ tip + (n(payee) + 1)·A + (B − 1) + M`, with the tip before `host_stop_credit(payee)` (`incorrect_or_unknown_payment_details`, as R2-3 expects). L8 is the payee's own rule. It never relies on the host's H18 or on PM-10.

Checks 2 to 6 run once the payment is irrevocably committed, and a failure **fails back** (`update_fail_htlc`). Check 1 runs at commit, as `channel.md` 7.3 says.

**PM-15 is in section 7.**

**PM-16. Releasing the secret.** The payee sends `update_fulfill_htlc` only when:
- checks 2 to 6 have passed and L1 to L10 hold again at release, L9 included: irrevocably committed, every earlier host commitment revoked, and above `UNPROTECTED_MAX` a counting copy's acknowledgement (`channel.md` 7.3, 9.2 CH-12);
- **and** the `release` record (S4) is journaled in an anchored batch (`channel.md` 9.4).

If L9 cannot be met before L8's date, it fails the payment back. Once released, the payment is the payee's to claim on chain by `go_on_chain_by(h)` if the host does not remove it (`exit.md` P-1 step 4, moved into Slice 2 by S2-D3).

**PM-17. Credit.** The payee's balance counts the payment once the fulfil's removal round is irrevocably committed. Its screen shows the payment `pending` until then.

## 7. Failure codes

**PM-15.** The BOLT 4 failure codes used, who sends each, and what the payer's API shows [U: code values from BOLT 4's failure-message table, re-checked in SL2-C4a]. Failure messages carry no `channel_update`: the channels are unannounced (`channel.md` CN-6).

| Code | Value | Sent by | Case | Payer's `reason` (`local-api.md` 17) |
|---|---|---|---|---|
| `invalid_onion_version`, `invalid_onion_hmac`, `invalid_onion_key` | 0xc004, 0xc005, 0xc006 | host or payee, by `update_fail_malformed_htlc` | Unreadable onion | `failed` (no reason shown beyond "the route failed") |
| `invalid_onion_payload` | 0x4016 | host or payee | Bad payload | as above |
| `unknown_next_peer` | 0x400a | host | No such alias | `no_channel` |
| `temporary_channel_failure` | 0x1007 | host | Payee offline, channel not usable, limits | `host_offline` when the payee is offline, else `above_payment_max` or `failed` |
| `channel_disabled` | 0x1014 | host | Past a stop date (PM-10 step 4) | `too_close_to_end` |
| `amount_below_minimum` | 0x100b | host | Below `payment_min_sat` | `below_payment_min` |
| `fee_insufficient` | 0x100c | host | Fee short | `failed` (a payer bug) |
| `incorrect_cltv_expiry` | 0x100d | host | Incoming delta short | `failed` (a payer bug) |
| `expiry_too_soon` | 0x100e | host | H18 short | `too_close_to_end` |
| `incorrect_or_unknown_payment_details` | 0x400f | payee | Unknown, paid or expired invoice; wrong secret or amount; L8 | `failed` |
| `final_incorrect_cltv_expiry`, `final_incorrect_htlc_amount` | 0x0012, 0x0013 | payee | Payload and HTLC disagree | `failed` |

`update_refused` (`channel.md` 7.4) is a channel message, not a BOLT 4 failure. A payment the payee refused is never committed toward it, so the host fails the payer's payment back with `temporary_channel_failure`.

## 8. What is saved before what is sent

In addition to the channel's S1 to S5 on each channel (`channel.md` 9.4). Every record is in `journal.md` 9.2.

| # | Role | Before | Journals | Anchored |
|---|---|---|---|---|
| P1 | Payee | returning the invoice | `invoice`: preimage, `payment_secret`, amount, `c`, expiry, channel | Yes |
| P2 | Payer | `update_add_htlc` on `ch_in` | `payment_out` with its `request_id` | Yes |
| P3 | Host | `update_add_htlc` on `ch_out` | `forward`: the in → out link | Yes |
| P4 | Host | its next `revoke_and_ack` or `commitment_signed` on `ch_out`, and anything on `ch_in`, after receiving `update_fulfill_htlc` | `forward_preimage` | Yes |
| P5 | Payee | `update_fulfill_htlc` | `release`: the channel's S4 | Yes (`channel.md` 9.4) |
| P6 | Payer | showing `done` | the preimage in `payment_out` | No |
| P7 | Host | failing back on `ch_in` after a downstream failure | `forward_resolved` | No |

**Why P2 to P4 are anchored.** A journal rolled back without a restore (a copied data folder) must not make the payer send one `request_id` twice, or the host forget a link or a learned secret. The mark file detects that rollback, and the wallet then treats its channels as restored (`channel.md` CN-9).

## 9. Restart rules, by role

The matrix of `docs/SLICE-2-PLAN.md` 4.2 is the test list for these rules. A program killed at any point, then restarted, follows them, and BOLT 2's retransmission at `channel_reestablish` does the rest [U: BOLT 2, "Message Retransmission"].

**The payer.**
- A `payment_out` that no journaled commitment contains (no S1 or S2 with its add) was never committed. Both sides forget uncommitted updates at reconnection, so the payer re-adds it **once**, with a fresh onion, if PM-4's checks still pass. Otherwise it marks it `failed`. It never adds a second payment for one `request_id` while the first is in any commitment.
- A `payment_out` whose add is committed waits for the host's fulfil or fail, which the host retransmits.
- A preimage received but not yet journaled is received again: the host retransmits its `update_fulfill_htlc` until the payer's `revoke_and_ack` acknowledges it.

**The host.**
- An incoming payment committed on `ch_in` with no `forward` record was never forwarded (P3 is saved before the send). The host runs PM-10 again, at the current tip, and forwards or fails it back.
- A `forward` whose outgoing add is in no journaled commitment of `ch_out` is re-added once, with the same link, if PM-10 still passes. Otherwise it is failed back on `ch_in`.
- A `forward_preimage` on record is fulfilled upstream at once (PM-11 step 4), and retransmitted on `ch_out`'s removal as BOLT 2 requires.
- A fulfil received on `ch_out` but not journaled is received again: P4 holds the host's next message on `ch_out`, so the payee has seen no acknowledgement and retransmits it.
- After a **restore**, `safety-rule.md` H22 applies (#167): the host publishes no commitment of its own, and forces no member out, until its guard proves its records current (register row 183; piece SL2-C3c).

**The payee.**
- An `invoice` on record survives; one not on record was never returned (P1).
- A committed incoming payment with no `release` record is checked again (PM-14 checks 2 to 6) and released under PM-16, or failed back by L8's date.
- A `release` on record whose payment is not yet removed: the payee retransmits `update_fulfill_htlc`. If the host has not removed the payment by `go_on_chain_by(h)`, the payee goes on chain at once (`exit.md` P-1 step 4; the late cell of 4.2).

**Every role** completes no commitment twice under different nonces and keeps the channel's S1 to S5 rules (`channel.md` CN-7 to CN-9, 9.4).

## 10. Payment states

`local-api.md` 17's states, as each role derives them from its journal alone (piece SL2-C5):

| State | Payer | Payee | `back_by` shown |
|---|---|---|---|
| `pending` | `payment_out` saved; not yet fulfilled or failed, irrevocably | A committed incoming payment not yet credited (PM-17) | Payer: `h_in`. Payee, once released: `go_on_chain_by(h)` |
| `done` | Fulfil received and its removal irrevocably committed | Fulfil's removal irrevocably committed | — |
| `failed` | Failure received and its removal irrevocably committed, or refused before any add | Failed back, or refused | — |
| `stuck` | Pending with `tip ≥ h_in − A`, the host neither fulfilling nor failing | Released, with `tip ≥ go_on_chain_by(h) − A` and not removed | As `pending`, with `may_need_chain: true` |

The host's forwarding states are internal (`forward` and its resolution). The host's API shows them only in its own history.

## 11. Who publishes a requested close; the host's restore rule

- **A member's `close_request`** (`exit.md` CH-21; `channel.md` 13.1): the host answers within `close_answer_blocks` by publishing the member's path and its current commitment, and pays for it, as for a forced exit (register row 184, "the host, as for a forced exit"). `channel.md` draft 1.3 (#176) already says there is no cooperative close of the channel output in 1.0.0. This document adds nothing to that except the payments: payments pending on the published commitment resolve as `exit.md` P-1, and the host fails back upstream every payment it forwarded toward that member and cannot resolve on chain before `h_in`.
- **The host's restore rule** (register row 183) is `safety-rule.md` H22, specified by DESIGN-2-BUILD S4 (SR-10, #167). For payments it means one thing: a restored host forwards nothing and fulfils nothing until its guard proves its records current, since a `forward` or `forward_preimage` it lost may be newer than its backup. Members never rely on H22.

## 12. The designer, the docs and our code, point by point

Classes as `docs/SLICE-2-PLAN.md` 2: MATCH, DEVIATION (deliberate with its row, or by accident), GAP, CONFLICT. Quotes are at most 15 words.

| # | Designer or docs (route: words) | Ours (spec; code) | Class |
|---|---|---|---|
| 1 | 1242/1: "the LSP is effectively always a sender, while the client is always a receiver" | Payments both ways between members, through the host (PM-5). The designer's sentence is about the pseudo-Spilman leaf's liquidity, not payment direction | MATCH (our channel is bidirectional, `channel.md` 9) |
| 2 | 1242/1: the LSP "provides access to the rest of the Lightning Network to its clients" | Member to member only in Slice 2 (1.1) | GAP, planned: a later slice (`docs/SLICES.md`) |
| 3 | 1143/1: "forces HTLCs terminating at the client to have their minimum final CLTV delta" raised | `c ≥ (n + 1)·A + (B − 1) + M` (PM-2), checked again at the final hop (PM-14 step 6, L8); `bolt11.c:303` and `:609` default `c` to 18 | MATCH; the import's default is closed by PM-2's own check |
| 4 | superscalar.win `#blip-56/overview`: "inflates both: min_final_cltv_expiry in BOLT 11 invoices" via `factory_early_warning_time` | Path-based `c`, no early-warning time; design 2 pays a pending payment to the member at E (`exit.md` P-1 step 6) | CONFLICT between the docs page's LSP-timeout model and design 2, already decided: ours (rows 1, 109; `docs/SLICE-2-PLAN.md` point 14); no code change |
| 5 | 1143/16: "participants ***MUST*** drop the construction onchain" when an HTLC's time runs short | The payee goes on chain by `go_on_chain_by(h)` for a released payment (PM-16; `exit.md` P-1, moved into Slice 2 by S2-D3); the host for its own (PM-13) | MATCH, with S2-D16's narrowing for the member |
| 6 | 1143/16: "forwarded HTLCs from the LSP to client may need to be split at that hop" | No multipath: one channel per member per factory, `basic_mpp` not set (PM-2) | DEVIATION, deliberate (S2-D8) |
| 7 | 1143/1: "The LSP gets earnings from routing fees" | The host's fee from the terms (types 66, 68), in the route hint (PM-2), checked by the host (PM-10 step 6) | MATCH |
| 8 | Designer and docs silent on invoices, route hints, aliases and onions | BOLT 11 through the import (PM-1), one route hint (PM-2), BOLT 4 onion (PM-6); no onion code yet (`IMPORT.md:62`) | GAP in code, specified here; code now (SL2-C4) |
| 9 | Designer silent on the host's incoming-side delta; BOLT 4 has it [U] | PM-10 step 7 (S2-D9) | GAP closed here, host's money only |
| 10 | Designer silent on a payer's in-flight payment at E | PM-12: under design 2 the payout pays it to the payer; the host stops forwarding from it at `host_stop_credit(payer)` and when `h_out > host_force_by(payer)` | GAP found here, host's money only (PM-D3) |
| 11 | Designer silent on persistence of forwards; lnd's circuit map and Eclair's pending commands keep them (`docs/SLICE-2-PLAN.md` points 31, 32) | P3, P4 (S2-D4) | MATCH with the implementations; GAP in code |
| 12 | `bolt11.c:422`: an invoice without `payment_secret` decodes | PM-4 refuses it | DEVIATION from the import, deliberate (BOLT 11 makes it mandatory) |
| 13 | `bolt11.c:209`: `bs` and `tb4` accepted as prefixes | PM-2 and PM-4 allow only `lntbs`, `lntb`, `lnbcrt` | DEVIATION from the import, deliberate (PM-D6) |

**Trustlessness.** No member check in this document relies on the host. The payee's acceptance rests on L1 to L10 and PM-14. Its release rests on L9 and S4. Its claim rests on `exit.md` P-1 and SL2-D3. The payer's worst case is the amount it chose to send. Every host rule here (PM-7, PM-10 to PM-13) protects the host's own money.

## 13. Design decisions

- **PM-D1 [OPTIONS] The member's node id in invoices** — designer silent; BOLT 4 encrypts the final layer to the invoice's node id — options: (a) the member's per-lobby BOLT 8 key; (b) a per-channel node key; (c) one wallet-wide node key — **(b)**: (a) would put the key that names the member's seat into every invoice a payer may pass on, and (c) links every factory of the wallet; (b) costs one derivation (`docs/notes/keys.md` 12) — revisit with laddering (track G), where an invoice for an old channel stops being payable after a move — code: now (SL2-C1, SL2-B2).
- **PM-D2 [OPTIONS] Where `fwd_delta` lives** — BOLT 7 announces `cltv_expiry_delta` in `channel_update`; our channels are unannounced (CN-6) — options: (a) a lobby term; (b) a channel term in `open_channel`; (c) computed by the payee — **(b)**: it depends on the host's deepest live factory, which no one lobby's terms can know, and the payee cannot see the host's other factories — revisit if hosts run factories of very different depths, where a per-payer delta would shorten payments from shallow members — code: now (SL2-C1, SL2-C3a).
- **PM-D3 [UNCLEAR] The host's exposure on a payer's channel at E** — designer silent; `exit.md` P-1 step 6: a channel output unspent at E pays the member everything, "payments in flight are resolved in the member's favour" — `exit.md` 4.4 stops credit **toward** a member only — options: (a) the host also stops forwarding **from** a member at `host_stop_credit(payer)` and when `h_out > host_force_by(payer)`; (b) accept the loss as the host's risk — **(a)**: it is the host's money, and without it a payer near E could pay a colluding payee for free at the host's cost; no member relies on it — revisit never — code: now (SL2-C3a); a host-side test in the simulator: a payment forwarded at `host_stop_credit(payer)` refused, one block before accepted.
- **PM-D4 [OPTIONS] The payer's own `too_close_to_end`** — `local-api.md` 17: "the deadline would pass the exit time plus margin"; the payer has no deadline of its own (PM-9) — options: (a) predict the host's refusal from the payer's `exit_plan` (PM-4); (b) no payer check; the host's `channel_disabled` maps to it — **both (a) and (b)**: (a) spares a round trip; (b) covers the payee's side, which the payer cannot see — revisit never — code: SL2-C2.
- **PM-D5 [OPTIONS] Invoices without an amount** — BOLT 11 allows them — options: allow; refuse in Slice 2 — **refuse**: L2, L5 and L6 are checked against an amount at issue, and an open amount makes the early check meaningless — revisit when a use needs them (donations, LNURL-style) — code: none now.
- **PM-D6 [DEVIATION] Network prefixes** — BOLT 11 [U]: `lntbs` signet, `lntb` testnet, `lnbcrt` regtest; the import also accepts `lnbs` and `lntb4` [C: `bolt11.c:209`] — options: accept the import's set; only BOLT 11's — **only BOLT 11's, for the wallet's own network**: a prefix that does not name one network can be read on two — revisit if BOLT 11 assigns testnet4 its own prefix — code: SL2-C2 (decode), SL2-C1 (encode).
- **PM-D7 [UNCLEAR] Final-hop amount bounds** — BOLT 4 [U]: the final node "SHOULD fail" an amount above twice the expected — options: fail above twice; accept any overpayment — **fail above twice**, as BOLT 4 — revisit never — code: SL2-C1.

Decisions this document applies and does not re-open: S2-D3, S2-D4, S2-D6, S2-D7, S2-D8, S2-D9, S2-D16 (`docs/SLICE-2-PLAN.md` 7); register rows 171, 183, 184, 206, 207.

## 14. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| PM-OP-1 | `local-api.md` 17 has no reason for an invoice whose route hint does not name the payer's host | `local-api.md` (FAST) | Add `not_through_host`; until then `no_channel` |
| PM-OP-2 | Every [U] above: BOLT 4 code values and final-node rules, BOLT 2 retransmission, BOLT 11 prefixes | SL2-C4a | Re-read against the merged BOLTs before SL2-C4b |
| PM-OP-3 | Payments to and from the wider network (the host's own node, PM-5) | A later slice | Not before the wider-network slice |
| PM-OP-4 | Invoices of a channel left by laddering (PM-D1) | Track G | Fail them with `incorrect_or_unknown_payment_details` after the move |

## 15. Tests

The simulator first, as `channel.md` 19. Each asserts outcomes: balances to the satoshi, the payment's state, and txids where anything reaches the chain. Each rule's test also runs with the rule switched off and must then show the loss or the double payment.

| # | Scenario | Pass when |
|---|---|---|
| SIM-PM-1 | An invoice paid once; the same invoice paid a second time | First `done` (payer −(amount + fee), payee +amount, host +fee); second failed `incorrect_or_unknown_payment_details`, balances unchanged |
| SIM-PM-2 | Paid short; paid with a wrong `payment_secret`; paid with `h` one block short of L8; paid above twice the amount | Each failed back with its PM-15 code; balances unchanged. At exactly L8: `done` |
| SIM-PM-3 | An invoice without `payment_secret`, one with `lnbs`, one with `c` absent (decodes to 18) | The payer refuses each (PM-4); nothing sent. The payee's own encoder never produces `c` < L8's delta (PM-2 check) |
| SIM-PM-4 | The host receives an add with `h_in − h_out` one block short of S2-D9's delta; with `h_out` one block short of H18 | Failed back (`incorrect_cltv_expiry`, `expiry_too_soon`); nothing offered on `ch_out` |
| SIM-PM-5 | PM-D3: a payment from a payer at `host_stop_credit(payer)`; nobody acts to E | Refused. With the check removed: the host pays the payee, and at E the payer's payout returns the amount to the payer: the host's loss, asserted to the satoshi |
| SIM-PM-6 | A repeated `request_id`; the payer killed after P2 and after its S1 | One add only, ever; the payment ends `done` or `failed`, never both |
| SIM-PM-7 | The host killed after receiving the payee's fulfil, before P4; after P4 | Before: the payee retransmits, the host journals and fulfils upstream. After: the host fulfils upstream on restart. With P4 moved after the host's `revoke_and_ack` (the rule switched off): the host loses the payment upstream (the payer reclaims after `h_in`) |
| SIM-PM-8 | The host killed after P3, before the outgoing add | On restart the add is sent once or the incoming payment failed back; never two outgoing adds for one `forward` |
| SIM-PM-9 | The payee killed after P1, before returning the invoice; after P5, before the fulfil | The invoice is payable once returned; after P5 the fulfil is retransmitted and the payment credited once |
| SIM-PM-10 | Every cell of `docs/SLICE-2-PLAN.md` 4.2 | As that table says |

Regtest: R2-1 to R2-8, R2-13 of `docs/SLICE-2-PLAN.md` 4.1, with this document's codes.
