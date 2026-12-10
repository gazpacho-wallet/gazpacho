# 6. Paying the wider Lightning network through the host's node

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Today a member can pay, and be paid by, another member of the same host. Nothing more. That is Slice 2 (`spec/payment.md`, merged; code in open PRs #201, #202 and #206). This file designs the next step. A member pays any BOLT 11 invoice on the public network, and is paid from anywhere, through the host's own ordinary Lightning node. The host's node is LND first (`docs/DESIGN.md` 12, `docs/HOST-NODES.md`). The member's channel, its rules and its transactions do not change. What is new: an adapter on the host's side that drives four node operations, a fee quote, a delta toward the public network, a rule for payments in several parts, and the member's checks that keep each of these trustless. BOLT 12 waits for a node that speaks it. Lane: **SAFE** (it moves money, and it adds a forwarding path).

Marks: [V] verified first-hand, with the source; [U] unverified; [I] our inference; [P] proposed here.

## 1. What it is and why

A wallet that can pay only people inside its own factory is a demo. A member wants to pay a shop's invoice, and to be paid by anyone. The designer's host exists for that: it "provides access to the rest of the Lightning Network to its clients" (Delving 1242/1, quoted through `spec/payment.md` 12 row 2) [V].

The host already runs a normal Lightning node with public channels. The factory channels live inside Gazpacho, not inside that node. So the host's Gazpacho program sits between them:

- **Paying out.** The member offers a payment to the host over its factory channel. The host's Gazpacho tells its node to pay the invoice. When the node gets the payment secret, the host claims the member's payment with it.
- **Receiving.** The host's node accepts a payment from the public network and holds it open. The host's Gazpacho offers the same payment to the member. When the member reveals the secret, the host settles the held payment with it.

**Who gains.** The member gains a real wallet. The host earns routing fees, which the designer names as one of its incomes: "The LSP gets earnings from routing fees, selling offchain liquidity, and the privelege of transferring to a new mechanism" (Delving 1242/1, section Laddering; typo as in the source) [V]. The public network gains members who need no on-chain coin of their own.

## 2. The designer's version

**Deltas grow by the factory's relative delays.** "A side-effect of Decker-Wattenhofer use is that HTLCs hosted (directly or indirectly, as in the channel factory case) have a minimum CLTV-delta that is equal to the current Decker-Wattenhofer `nSequence` state delay, plus any safety margin needed by the node for downtime or forwarding purposes." (Delving 1143/21, section CLTV Locktime Extended By Decker-Wattenhofer Relative Delays) [V]. The same post: the host "has to unilaterally close 'early' if clients have not done an assisted exit" as the tree nears that delay [V].

**Outgoing versus incoming.** "In particular, HTLCs (and in the future, PTLCs) need to have, at minimum, a timelock that is the current blockheight plus the total Decker-Wattenhofer `nSequence` locktimes. This has less impact for outgoing payments from clients; if the route already requires a timelock that is larger than that, then nothing needs to be changed. However, for incoming payments *to* clients, the total Decker-Wattenhofer `nSequence` locktimes, plus margin, would have to be specified as the `final_cltv_delta`." (Delving 1242/1, section Pseudo-Spilman Factories At Leaves) [V]. And: a larger number of layers "impacts the public network, and reduces the ability of clients to receive from users that are distant (in terms of `cltv_delta`) from it" [V].

**The public network pays for long deltas.** "this delay is also the worst case that an HTLC on the public network ends up locking funds on unresolved HTLCs, reducing public network capacity." (Delving 1242/1, section Arity and Tree Structuring Decisions) [V].

**HTLC timeouts under the inversion.** The designer asks how a client "can enforce HTLC timeouts for outgoing payments" when it waits passively for the end date, and answers: "it does not have to (as long as the client is not secretly a forwarder, i.e. if the client is really just an end-user that never forwards payments)!" If the host neither forwards nor fails, "this is equivalent to the LSP refusing service to the client; then the client can simply force a passive unilateral exit and recover its funds, including the outgoing HTLC." "The LSP can only lose a customer if it misbehaves this way." "This is risky if the client is forwarding" (Delving 1143/27) [V].

**Local multipath.** A disadvantage of pseudo-Spilman leaves: "the LSP and client now have to implement local multipath, to protect against edge cases where the client-LSP channels individually have insufficient capacity for a large incoming HTLC, but the total capacity can fit the large incoming HTLC." (Delving 1242/1, section Pseudo-Spilman Factories At Leaves) [V]. Earlier: "forwarded HTLCs from the LSP to client may need to be split at that hop (i.e. local multipath)" (Delving 1143/16, section Wide Leaves With Pseudo-Spilman Multiparty (N>2) Channel Factories) [V].

**How early to close.** The designer's proposed BOLT extension carries `csv_delta`: "how early to close the channel factory if an HTLC is about to time out", "the sum of all the Decker-Wattenhofer maximum `nSequence` from a root to a leaf node" (Delving 1242/1, section Necessary BOLT Extensions) [V].

**Fees.** Two models: "LSP sells inbound liquidity, charges 0 LN routing fees to clients" or "the LSP charges non-0 LN routing fees to clients, and determines where to point its liquidity" (Delving 1242/1, section Why Take The `L`?) [V].

**Pending payments in the UI.** "a SuperScalar-based app has to show outgoing payments as 'pending' with the corresponding funds locked until the payment completes." (Delving 1242/2, section Send And Receive Flow) [V].

**The phone.** A BOLT payment "requires a grand total of at least 3.5 round trips (2 roundtrips to irrevocably commit to the HTLC, then 1.5 roundtrips to resolve the HTLC)" (Delving 1242/2, section Preface: The Mobile Phone Environment) [V]. See `08-phone-wake.md`.

**Where the designer is silent.** Which node software the host runs; hold invoices; how the host quotes a fee for an unknown route; BOLT 12; payment privacy toward the host; what a host that censors destinations costs the member beyond leaving.

## 3. Where Gazpacho stands today

- **`spec/payment.md` (draft 1 with fix round 1, merged)** covers member-to-member payments only. Its scope: "payments to or from the wider Lightning network: a later slice"; "multipath, keysend, BOLT 12 offers, trampoline, blinded paths, PTLCs: not in Slice 2" (1.1) [V]. PM-OP-3 leaves "Payments to and from the wider network (the host's own node, PM-5)" to "a later slice" [V].
- **Invoices.** The payee writes `c` ≥ `(n(payee) + 1)·A + (B − 1) + M + FINAL_SLACK`, 58 blocks at d = 2 on signet (PM-2) [V]. It "MUST NOT issue an invoice ... on a channel whose path holds any larger relative delay" than nSequence 1 (PM-2) [V]. One route hint, through the host, with a random alias (PM-2). The invoice is signed by a per-channel node key (PM-D1) [V].
- **The onion** is BOLT 4's (PM-6, S2-D6). PR #202 builds it in `core/onion`, after its review found upstream's onion unfit [V: PR #202 body].
- **The payer's and host's deltas.** `h_in = h_out + max(fwd_delta, (n(payer) + 2)·A + (B − 1) + M_host)` (PM-6). The host checks the same (PM-10 step 7) [V]. `CLTV_MAX` = 2,016 (PM-D12).
- **No multipath** (decision S2-D8; PM-2 leaves `basic_mpp` unset; PM row 6 marks it a deliberate DEVIATION) [V].
- **Fees.** The host's per-payment fee is a term (`terms.md` types 66 and 68), 0 on signet (S2-D7) [V]. `docs/DESIGN.md` 12: "a per-payment fee (a base amount plus a proportion)", owner to confirm [V].
- **The node adapter.** `docs/HOST-NODES.md` lists the four operations: pay an invoice with a limit and a deadline; create an invoice for a hash whose secret the node does not know, and hold it; settle; cancel. LND has all four built in (`AddHoldInvoice`, `SettleInvoice`, `CancelInvoice`) [V: HOST-NODES, checked against LND's interface definition]. Order: LND, then Core Lightning (through a plugin), then Nostr Wallet Connect, then Eclair and LDK, then a built-in node [V].
- **Open PRs.** #201 builds the payment engine (payee, payer, host forwarding). #202 adds the host's restore guard, the onion and the payment states. #206 adds the signer's node key, signer rule 26 (invoices only on the wallet's own network) and payments in the node [V: PR bodies, read 2026-12-10]. None touches the wider network.
- **The composite node** (`docs/notes/composite-node.md`) is where the adapter would plug in: one more port of the host's program, alongside the chain and storage ports [I].
- **Owner decisions in force.** Design 2 (2026-12-03): a channel output unspent at E pays the member everything, "payments in flight included" (`spec/exit.md` 4.4) [V]. Register row 193: whoever wants coins out pays above R (`spec/channel.md` 6.1) [V]. The host pays every HTLC anchor (CH-25, tentative 2026-12-07) [V]. Fee rate 0.1 sat/vB on test chains.

## 4. Transactions and who signs each

**No new transaction.** A wider payment is, on the factory side, an ordinary payment on the member's channel. Every transaction below is `spec/channel.md` 4 and 5 unchanged. On the public side, the host's node uses its own channels; those are the node's business and outside Gazpacho.

| Transaction | Inputs | Outputs | Signers | Lock time / nSequence | Fee source |
|---|---|---|---|---|---|
| Host's commitment (`channel.md` 4.1) | The channel's funding output | `to_local` (host), `to_remote` (member), one payment output per untrimmed payment (amount + 330), P2A 240 | Host and member, one MuSig2 signature | 0 / 0x00000001 | `commit_feerate` from the host's output; above it, the host's child on the P2A before E |
| Member's commitment | The same | `to_local` (member), `to_remote` (host), payment outputs, member-keyed anchor 330 | Host and member, one MuSig2 signature | 0 / 0xFFFFFFFE | `commit_feerate` from the host's output; above it, the member's anchor child |
| HTLC-timeout (the offerer's own commitment) | One payment output | Payment amount to the second-stage script; 330-sat anchor keyed to the broadcaster | Both, `SIGHASH_ALL` (CN-12) | `cltv_expiry` / 1 | 0; the broadcaster's anchor child (CH-25) |
| HTLC-success (the receiver's own commitment) | One payment output | The same | Both, `SIGHASH_ALL`; witness carries the preimage | 0 / 1 | The same |
| Direct claim on the other side's commitment | One payment output | The claimer's address | The claimer alone (after `1 OP_CHECKSEQUENCEVERIFY`; with the preimage, or after `cltv_expiry`) | `cltv_expiry` for timeout / 1 | From the payment's value |
| Penalties (one per output; second stage) | Revoked outputs | The member | The member, pre-signed at revocation; a tower may broadcast | Ladder locks (CH-17) | From the swept value |

**What changes for wider payments.** Only who the payment's secret comes from. Paying out, the host learns it from its own node, not from a second member. Receiving, the member releases it and the host settles a held payment in its node. The host's public channels and their on-chain claims are its node's, at the host's cost.

**Messages (new).** All Gazpacho messages on the member's BOLT 8 connection, each a new kind (numbers assigned at spec time) [P]:

| Message | From | Carries |
|---|---|---|
| `ext_quote_request` | Member | The invoice (BOLT 11 string), the member's fee ceiling |
| `ext_quote` | Host | `amt_out`, `route_fee_limit`, `host_fee`, `quote_expiry`, `cltv_limit_budget`, signed by the host's key |
| `ext_invoice_request` | Member | `payment_hash`, amount, expiry, the member's `c` |
| `ext_invoice` | Host | The BOLT 11 invoice its node made for that hash (a hold invoice) |

The payment itself is an ordinary `update_add_htlc` with the BOLT 4 onion of PM-6. The host's hop payload gains one odd TLV pointing at the quote or at the external invoice [P].

## 5. States and paths

### 5.1 Paying out (member → public network)

1. **Quote.** The member sends the invoice. The host's node decodes it and probes or estimates a route. The host answers with `route_fee_limit` (what its node may spend on routing), `host_fee` (its own fee, by its terms) and `quote_expiry` [P].
2. **Member checks** (PM-4's list, widened): own network; not expired; amount present; `payment_secret` present; `amt_out + route_fee_limit + host_fee` within the person's routing limit and `can_send_sat`; the external `c` plus the host's budget within `CLTV_MAX`; `too_close_to_end` from its own `exit_plan` [P].
3. **Journal** `payment_out` with the invoice and the quote (P2 of `spec/payment.md` 8), then `update_add_htlc` of `amt_in = amt_out + route_fee_limit + host_fee` with expiry `h_in`.
4. **Host checks** PM-10 steps 1, 4, 5, 5a, 7 and 8 (the payer's side). It journals an `ext_pay` record (a new record kind, assigned at spec time) **before** it calls its node [P].
5. **Node pays.** Operation 1 of HOST-NODES: pay `amt_out` with fee limit `route_fee_limit` and a CLTV limit of `h_in − Δ_in − tip`, where `Δ_in = (n(payer) + 2)·A + (B − 1) + M_host` (PM-10 step 7's incoming delta). LND's `SendPaymentV2` has `fee_limit_sat` and `cltv_limit` [U].
6. **Success.** The node returns the preimage. The host journals it (as P4) and fulfils on the member's channel. The member checks SHA256(preimage) = `payment_hash`, journals it, and shows `done`.
7. **Failure.** The node reports failure. The host fails the payment back with `temporary_channel_failure` or a new code for "no route within the quote" [P].

### 5.2 Receiving (public network → member)

1. **The member makes the secret.** It draws the preimage and `payment_secret` as PM-2, and journals an `invoice` record (P1).
2. **The member asks** the host for a hold invoice for that `payment_hash`, amount and expiry, and its own `c`.
3. **The host's node creates the hold invoice** (operation 2) with `min_final_cltv_expiry_delta` = `c_ext` (5.4) and its own route hints. It journals the link and returns the string.
4. **The member checks the invoice** before showing it: it decodes; the hash, amount and expiry are its own; the payee is the host's announced node id (named in the terms); `c_ext` ≥ its own `c` + `Δ_ext` (5.4). Otherwise it refuses and shows nothing [P].
5. **A payer pays.** The host's node accepts the payment and holds it. The host offers `update_add_htlc` to the member with `h_out = h_ext − Δ_ext` and an onion it builds for the member's node key.
6. **The member's final-hop checks** are PM-14 in full, L8 included. It releases the secret only under PM-16 (L9; S4 journaled).
7. **The host settles.** It journals the preimage (P4), then calls operation 3 (settle). The public payer is paid.
8. **Cancel.** If the member fails or refuses, or the host cannot forward, the host calls operation 4 (cancel) at once.

### 5.3 Several parts (local multipath): a later step

**First step: one channel per payment; a payment larger than the room of any one of the member's channels is refused** (`02-liquidity-sales.md` C-6, the same words). Splitting one payment across a member's channels, below, is a later step, after sales work; the first wider-Lightning build keeps S2-D8. During a ladder move the member pays from one channel at a time, as LADDERING-DESIGN 6.4 already does.

Paying out with several channels of one member (during a ladder move, `04-rotation-laddering.md`; or after a liquidity sale makes a second channel, `02-liquidity-sales.md`): the member offers one part per channel, all with the same `payment_hash` and quote id. The host pays out only when the parts sum to `amt_in`, and fails every part back if they do not all arrive within `MPP_WAIT` (proposed 60 s) [P].

Receiving into several channels: the member's invoice sets `basic_mpp`; the host splits the held payment over the member's channels; the member checks `total_msat` across parts and releases the secret only when every part is irrevocably committed and passes L1 to L10 on its own channel [P]. This lifts S2-D8 for wider payments only, in the later step.

### 5.4 Deltas

- **Member's own `c`:** unchanged, `(n + 1)·A + (B − 1) + M + FINAL_SLACK`, 58 at d = 2 on signet [V: PM-2, PR #201 body].
- **The host's delta toward the public side, receiving:** `Δ_ext = A + (B − 1) + M_host + K_node`, where `K_node` is the margin at which the host's node cancels a held payment by itself near its expiry [P; `K_node` per node, U]. The `A` is PM-D8's race: the member can claim with the secret until the host's own timeout confirms. With A = 6, B = 3, M_host = 8 and `K_node` = 10 (placeholder, to measure): `Δ_ext` = 26, so `c_ext` = 84 blocks at d = 2 on signet [I].
- **Paying out:** `h_in − (route CLTV) ≥ Δ_in`, so the node's `cltv_limit` = `h_in − tip − Δ_in` [P].
- **Decker-Wattenhofer delays.** Design-2 trees use nSequence 1 on every tree transaction (`safety-rule.md` C8), so the designer's "total Decker-Wattenhofer `nSequence` locktimes" are one block per step, already inside `(n + 1)·A`. Timed levels (`03-timed-levels.md`) would add real delays; `c` and `Δ_in` must then add the path's largest `nSequence` total, as the designer says. Until a spec adds them, PM-2's refusal stands (fail closed) [V: PM-2; I].

### 5.5 Path table

| # | Trigger | Who acts | End state | Worst loss per party |
|---|---|---|---|---|
| W1 | Pay out, node succeeds | Host | Member −`amt_in`; payee +`amt_out`; host +(`amt_in` − `amt_out` − actual route fee) | None |
| W2 | Pay out, no route within the quote | Host fails back | Balances unchanged | None |
| W3 | Pay out; host crashes after `ext_pay`, before the node's answer | Host on restart asks its node by hash (LND `TrackPaymentV2` [U]) | As W1 or W2; never a second payment for one hash | None, if the record is anchored before the call |
| W4 | Pay out; host crashes after the node pays, before journaling the preimage | Host on restart reads the preimage from its node | W1 | Host: `amt_out` + route fee if its node lost the record too (host's money) |
| W5 | Pay out; host silent with the member's payment pending | Member waits; at `h_in` the timeout path; under design 2, at E the payout | Member reclaims `amt_in` on chain, or is paid its whole channel output at E (1143/27) | Member: none of the payment; time; its own claim fee above the anchor-only rate if it goes on chain before E |
| W6 | Pay out; node pays after the host already failed back | Host | Payee paid, member refunded | Host: `amt_out` + route fee (host's own bug; the adapter MUST NOT fail back while its node's payment is in flight) |
| W7 | Pay out; host learns the secret late, member silent | Host goes on chain for the member's path by `go_on_chain_by(h_in)` (PM-13) | Host claims with the secret | Host: its exit fees; member: none |
| R1 | Receive, all good | Host settles | Member +`amt`; payer −`amt` − route fees | None |
| R2 | Receive; member offline | Host holds, then cancels before `K_node` | Payer's payment fails | None (the payer retries) |
| R3 | Receive; member releases, host crashes before settle | Host on restart: P4 on record, settle | R1 | Host: `amt` if its node cancelled during the crash (host's money) |
| R4 | Receive; host never forwards | — | Payer's payment times out | None for the member (it released nothing) |
| R5 | Receive; host forwards, member releases, host never removes | Member goes on chain by `go_on_chain_by(h_out)` (PM-16) | Member claims on chain | Member: its claim fee above the anchor-only rate; a coinless member's payment is capped by L7 |
| R6 | Receive with a fake invoice from the host (wrong hash or amount) | Member refuses at step 4 | Nothing shown | None |
| M1 | Multipath out, one part missing | Host fails every part after `MPP_WAIT` | Unchanged | None |
| M2 | Multipath in, one channel refuses its part | Member releases nothing | Host cancels | None |
| G1 | A reorg removes the block that confirmed a claim | Both re-broadcast; dates are heights | As before the reorg | As the non-reorged path, by `exit.md` 7.7 |
| G2 | The member restores from backup with a payment in flight | `exit.md` 6.7; the wallet treats channels as stale | Pending payments resolve as P-1 | As `spec/payment.md` 9 |
| E1 | Payment pending at E (design 2) | Nobody | Payout pays the member its whole channel output | Host: the forwarded `amt_out` (bounded by `host_stop_credit(payer)`, PM-D3) |

## 6. Accounting to the satoshi

**Conservation.** For one wider payment: (member's change) + (host's net) + (payee's gain) + (route nodes' fees) = 0. On each commitment: member main + host main + Σ(payment outputs) + anchor + fee = funding amount (`channel.md` 4.5).

**Worked example: 50,000 sat out, on signet, at 0.1 sat/vB.** One member channel, funding output 200,000 sat; member balance 120,000; host balance 80,000. The member pays a public invoice for 50,000 sat. The host's quote: `route_fee_limit` 60 sat, `host_fee` 50 sat (1,000 ppm, an example term). So `amt_in` = 50,110 sat. Commitment sizes from `channel.md` 6.4: `V_cm(0)` = 197 vB, `V_cm(1)` = 240 vB; fee at 0.1 sat/vB = 20 and 24 sat [R: `channel.md` 6.4, sizes owed by vector V-CH-14]. Shown on the member's commitment (anchor 330); the host's commitment has a 240-sat P2A and its own size.

| State | Member main | Payment output (amount + 330) | Host main | Anchor | Fee | Sum |
|---|---|---|---|---|---|---|
| 0, before | 120,000 | — | 80,000 − 20 − 330 = 79,650 | 330 | 20 | 200,000 |
| 1, in flight | 120,000 − 50,110 = 69,890 | 50,110 + 330 = 50,440 | 80,000 − 24 − 330 − 330 = 79,316 | 330 | 24 | 200,000 |
| 2a, fulfilled | 69,890 | — | 130,110 − 20 − 330 = 129,760 | 330 | 20 | 200,000 |
| 2b, failed | 120,000 | — | 79,650 | 330 | 20 | 200,000 |

Check, state 1: 69,890 + 50,440 + 79,316 + 330 + 24 = 200,000. The HTLC anchor's 330 sat leave the host's output while the payment is pending and return when it settles (CH-25, "the anchor's settlement") [V].

**Outside the factory (state 2a).** The host's node pays 50,000 to the payee and, say, 42 sat to routing nodes: 50,042 out of the node's own channels. The host's net: 50,110 − 50,042 = **+68 sat** (its 50-sat fee plus 18 sat of unused route budget). The payee: +50,000. Routing nodes: +42. The member: −50,110. Sum: −50,110 + 68 + 50,000 + 42 = 0.

**What the member is shown.** "Pay 50,000 sats. Fees at most 110 sats. Total 50,110 sats." The member pays the quote, not the actual route fee: the host keeps the unused part, and bears any shortfall by failing the payment. (Option (c) of the fee decision, section 10.)

**Limits checked in the example.** The payment is above `htlc_safe` (about 3,000 sat), so it is protected on chain (`channel.md` 4.6) and does not count toward `UNPROTECTED_MAX` (2,000 sat here: 1% of 200,000). The host's main output stays far above its floor (P(r) = 253 at 0.1 sat/vB, plus the fee, anchor and 330 per payment; `channel.md` 7.1).

**If it goes on chain in state 1 (W5).** The member's balance and its pending 50,110 are safe: the host can take the payment output only with the secret, which it has only if the payee was paid. Under design 2, at E the payout pays the member the whole channel output it is owed, "payments in flight included" [V: `exit.md` 4.4].

**Receiving 30,000 sat (R1), short.** Before: member 120,000, host 80,000. The host's node takes 30,000 from the public payer and holds it. In flight on the member's commitment: member main 120,000; payment output 30,330; host main 80,000 − 30,000 − 24 − 330 − 330 = 49,316; anchor 330; fee 24; sum 200,000. After: member 150,000; host 50,000 − 20 − 330 = 49,650. The host is +30,000 in its node and −30,000 in the factory: net 0, plus any receive fee its terms set (none on signet).

## 7. What must be online when

| Party | When |
|---|---|
| Member, paying out | From the quote to the fulfil: seconds. If it then goes away, the payment still completes or fails; it sees the result later |
| Member, receiving | While the payer's payment is held: the host can hold it only up to its node's limit, minutes in practice [U]. A phone must be woken (`08-phone-wake.md`) |
| Host's Gazpacho and node | Always. The adapter must reach the node for every payment |
| Tower | As today: within the watch interval (`exit.md` 4.3), for penalties of revoked states with payment outputs (`watchtower.md` 2.2) |
| Member's watcher | For its own claims: a released payment not removed by `go_on_chain_by(h)` (PM-16) |

## 8. Threat model

| Actor | What it can do | The answer |
|---|---|---|
| Hostile host, paying out | Fail every payment (censor) | The member loses nothing but service. It leaves: early leave (`01-early-leave.md`), a Lightning move to another host (`docs/MULTI-FACTORY.md`), or waits for E. The designer: "The LSP can only lose a customer" (1143/27) [V]. Gazpacho counts failures per host and shows them [P] |
| Hostile host, paying out | Hold the payment to its expiry (griefing) | The member's money is locked until `h_in`, at most `CLTV_MAX` = 2,016 blocks. At E it is paid to the member. The member caps its own `cltv_limit_budget` [P] |
| Hostile host, paying out | Pay a different invoice, or a smaller amount | It cannot claim without the preimage of the member's `payment_hash`, which only the real payee has. The member holds the invoice and the preimage as proof [V: PM-8] |
| Hostile host, paying out | Overcharge the fee | The member saw and accepted the total; it sets a ceiling [P] |
| Hostile host, receiving | Give the member a hold invoice for another hash or amount | The member checks hash, amount and payee before showing it (5.2 step 4) [P] |
| Hostile host, receiving | Take the payer's money and never forward | It cannot settle without the preimage. The payer's payment times out |
| Hostile host, receiving | Forward, then not remove after release | The member claims on chain (PM-16; R5). Bounded for a coinless member by L7 |
| Hostile host | Learn what the member pays and from whom (privacy) | See below. Not preventable with an adapter on an ordinary node |
| Sockpuppet members | Pay each other through the host to grief its node's liquidity | Host's money; its terms' limits (PM-10 step 5) and stop dates (PM-D3) |
| Hostile third party | Send many tiny payments to a member's hold invoices | Each invoice is for one hash; a second payment fails (PM-14 step 3) |
| Payer and payee colluding | Race the host's timeout on chain | PM-D8's extra A and PM-D10's deadline protect the host; `Δ_ext` carries the same A |

**Payment privacy toward the host.** With the adapter, the host sees for each payment out: the destination node, the amount and the time, because its node must pay the invoice. For each payment in: the amount, the time and which member. It does not learn who paid. This is worse than an ordinary channel, where the first hop sees only the next hop [I]. It matches custodial-free LSP wallets that pay through their LSP by trampoline [U]. Options in section 10. The member's per-channel node key (PM-D1) keeps its factory key out of invoices [V]. Hold invoices name the host's node as payee, so a public payer learns the host, not the member [I].

## 9. Spec changes

| Spec file and section | Change |
|---|---|
| `spec/payment.md` 1.1 | Widen scope: payments to and from the public network through the host's node. Keep member-to-member as is |
| `spec/payment.md` 2 (new PM rules) | The member's check of a host-made hold invoice (hash, amount, expiry, payee, `c_ext ≥ c + Δ_ext`) |
| `spec/payment.md` 3 | Hop-1 payload for a wider payment: an odd TLV naming the quote id; how `h_in` is chosen against the quote's CLTV budget |
| `spec/payment.md` 5 | Host rules: journal `ext_pay` before calling the node; never fail back while the node's payment is in flight; settle only after P4; cancel at once on any downstream failure; `Δ_in`, `Δ_ext`; `MPP_WAIT` |
| `spec/payment.md` 7 | A failure code for "no route within the quote" (BOLT 4 `temporary_channel_failure` or a Gazpacho reason) |
| `spec/payment.md` 9 | Restart rules for the adapter: ask the node by hash; never pay a hash twice |
| `spec/payment.md` 13 | Later step, after sales: lift S2-D8 for wider payments (multipath across one member's channels). The first step keeps S2-D8 |
| `spec/messages.md` 14 | `ext_quote_request`, `ext_quote`, `ext_invoice_request`, `ext_invoice` (new kinds, numbers at spec time) |
| `spec/journal.md` 9.2 | `ext_pay`, `ext_hold` records (new types, numbers at spec time); both anchored |
| `spec/terms.md` | The host's node id for wider payments; its outbound and inbound fee terms; its `K_node`; `MPP_WAIT` |
| `spec/local-api.md` 17 | Accept public invoices; show the quote; reasons `no_route_in_quote`, `not_through_host` (PM-OP-1) |
| `docs/HOST-NODES.md` | Mark the LND items verified when measured: held-payment survival across a restart, maximum hold time, `K_node` |
| New `spec/host-node.md` | The adapter's four operations as a port: inputs, outputs, idempotency, error mapping; LND first |

## 10. Options and recommendation

- `[OPTIONS] How the host's node sees a member's payment out — designer silent; HOST-NODES: "Pay an invoice with a spending limit and a deadline" — options: (a) the host's node pays the invoice itself (the adapter); (b) the member builds the onion past the host's node and the node forwards it raw (needs a node call that sends a ready onion, not confirmed for LND [U]); (c) trampoline — choice: (a) now, the only path every listed node supports; (b) with the built-in node — revisit when the built-in node lands or a node exposes raw-onion sending.`
- `[OPTIONS] How the host's node takes a payment for a member — HOST-NODES operations 2 to 4 (hold, settle, cancel); LND also has an HTLC interceptor for unknown short channel ids [U] — options: (a) hold invoices made by the host's node for the member's hash; (b) member-signed invoices with a route hint to a fake channel, caught by the interceptor — choice: (a): HOST-NODES verified it for LND, and the member keeps the secret; (b) hides the host as payee but depends on an interface not checked — revisit when building the Core Lightning adapter.`
- `[OPTIONS] The fee for a payment out — designer: two models, "0 LN routing fees" with liquidity sales, or non-zero routing fees (1242/1); DESIGN.md 12: a base plus a proportion, owner to confirm — options: (a) the host's fixed schedule covers any route (host's risk); (b) member sets a limit, host keeps the surplus; (c) a signed quote per payment: route budget plus host fee, the member pays the quoted total, a route above budget fails — choice: (c): the member sees the exact total before paying, and the host cannot charge more — revisit if quotes cost a round trip too many on phones.`
- `[CRITICAL] The host's delta toward the public network — designer: incoming payments need "the total Decker-Wattenhofer nSequence locktimes, plus margin" as final_cltv_delta (1242/1) — options: (a) reuse fwd_delta; (b) Δ_ext = A + (B − 1) + M_host + K_node, measured per node — choice: (b), fail closed: without the A and the node's own cancel margin, a colluding payer and member take the host's money — revisit once K_node is measured on LND.`
- `[UNCLEAR] Decker-Wattenhofer delays in c — designer: c must include them; PM-2: refuses any path above nSequence 1 — options: (a) keep refusing until timed levels; (b) add the path's nSequence total to c now — choice: (a), fail closed; 03-timed-levels.md adds them — revisit with timed levels.`
- `[DEVIATION] Multipath for wider payments — S2-D8: no multipath in Slice 2; designer: "local multipath" is needed once a member has several channels (1242/1, 1143/16) — options: keep none; local multipath across one member's channels — choice: in two steps: first one channel per payment, larger payments refused (as 02 C-6); then local multipath, wider payments only, all parts or none (MPP_WAIT), once sales give members several channels — revisit if a member never holds two channels at once in practice.`
- `[OPTIONS] BOLT 12 — designer silent; LND lacks BOLT 12 offers today [U]; CLN, LDK and Eclair have them [U] — options: (a) BOLT 11 only with the LND adapter; (b) BOLT 12 through the CLN adapter; (c) BOLT 12 with the built-in node, with blinded paths through the host — choice: (a) first, (c) later; (b) only if a CLN host asks — revisit when LND ships offers.`
- `[OPTIONS] Payment privacy toward the host — designer silent — options: (a) accept and say plainly in the interface what the host sees; (b) wait for raw-onion forwarding; (c) BOLT 12 blinded paths (hide the member from payers, not from the host) — choice: (a) with plain words at joining; (b) later — revisit when (b) is possible.`
- `[OPTIONS] A member that forwards — designer: "This is risky if the client is forwarding" (1143/27) — options: forbid; allow — choice: forbid: a member is an end user; the host never routes a public payment through a member, and the member refuses any HTLC that is not for its own invoice (PM-14 step 3 already does) — revisit never without the owner.`

## 11. Tests and signet proofs

Unit and simulator (`tests/payment`, the three-node simulator plus a fake node adapter); each asserts balances to the satoshi and each rule switched off shows the loss:

| # | Scenario | Pass when |
|---|---|---|
| SIM-W1 | Pay out 50,000 with quote 110, actual route 42 | Member −50,110; host +68; fake payee +50,000; fake route +42 |
| SIM-W2 | Route above quote | Failed back; balances unchanged |
| SIM-W3 | Host killed after `ext_pay`, before the node's answer, for each node answer | One payment by hash; result as the node's |
| SIM-W4 | Adapter fails back while the node's payment is still in flight (rule off) | The host's loss of 50,042 asserted; with the rule on, no failure until the node's answer |
| SIM-W5 | Host silent with the member's payment pending, to `h_in` and to E | Member reclaims 50,110 on chain (txid of the timeout) or is paid its whole channel output at E |
| SIM-W6 | Hold invoice with a wrong hash, a wrong amount, `c_ext` one block short | Member refuses each; nothing shown |
| SIM-W7 | Receive 30,000; host killed after the member's release, before settle | Settled on restart; member +30,000 |
| SIM-W8 | Receive with `Δ_ext` one A short, payer and member colluding | Host's loss asserted (rule off); none with the rule on |
| SIM-W9 | Multipath out over two channels, one part missing | Every part failed after `MPP_WAIT`; balances unchanged |
| SIM-W10 | Multipath in over two channels, one refuses | No secret released; host cancels |

Regtest (needs `GZ_BITCOIN_BIN` and an LND binary): a host Gazpacho with an LND node in a three-node public network; pay out and receive; kill each program at each step; force the member's commitment on chain with a payment in flight and assert the claim txids and who spends each output.

Signet milestone: a member pays a public signet invoice from a node outside the project and is paid back, at 0.1 sat/vB, every coin recovered and logged in the funds record.

## 12. Dependencies

- Slice 2 merged: PRs #201, #202, #206; `spec/payment.md`; `spec/channel.md` draft 1.3 (#176).
- `docs/HOST-NODES.md` items to verify (held payments across a restart, maximum hold time).
- `02-liquidity-sales.md` and `04-rotation-laddering.md`: they create a member's second channel, which is when multipath matters.
- `03-timed-levels.md`: adds Decker-Wattenhofer delays to `c` and `Δ_in`.
- `08-phone-wake.md`: receiving on a phone.
- `01-early-leave.md`: the member's answer to a censoring host.
- Owner decisions: design 2 (2026-12-03); CH-25's host-paid anchors (tentative 2026-12-07); register row 193; the fee terms of `DESIGN.md` 12 (owner to confirm).

## 13. Effort estimate

Lane: **SAFE** (moves money; new forwarding path).

| Part | Builder-days |
|---|---|
| Spec: `payment.md` widening, `host-node.md`, messages, journal, terms, local API | 4 |
| Two spec reviews and fixes | 3 |
| Host adapter port and LND adapter (quote, pay, hold, settle, cancel, track) | 6 |
| Host forwarding rules, restart rules, `Δ_ext`, `MPP_WAIT` | 5 |
| Member checks, quote screen, hold-invoice check (multipath, the later step: +3, counted with 02) | 5 |
| Simulator tests (SIM-W1 to W10) and a fake adapter | 4 |
| Regtest with LND, crash cases | 5 |
| Reviews of code, mutants of changed lines, sanitizers | 4 |
| Signet proof | 1 |
| **Total** | **about 37** |

BOLT 12, the Core Lightning adapter and raw-onion privacy are not in this estimate.
