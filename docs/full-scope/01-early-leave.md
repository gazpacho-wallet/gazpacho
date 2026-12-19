# 1. Cooperative early leave

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** A member who wants out before its factory ends, while the others stay, has today only two ways that cost it nothing: pay its balance out over Lightning and wait, or send `close_request` and let the host publish its path (`spec/exit.md` CH-21). Leaving alone works too but the member pays the path's fees above the prepaid rate. This document designs three cooperative ways, (a) pay out and walk away, (b) the designer's verify-then-key-handover under strict conditions, and (c) `close_request` or a departing output at the next rotation day, and says exactly what each costs, who signs what, and what the member must still watch. **Recommendation:** ship (a) and (c) with the real 1.0, both of which need no new signature from the member beyond what exists; add a narrower **stateless leaf release** (b′), which gives the host most of the benefit of key handover without any key leaving the wallet; keep key handover itself excluded (owner decision Q4) and record the exact conditions under which it could later be enabled.

---

## 1. What it is and why

Early leave is a member getting its money out of a factory before the end date, by agreement with the host, without forcing the tree on chain. It matters because:

- **For the member:** people leave services. A wallet that can only be left by publishing transactions, or by waiting up to a month, feels like a trap. The designer's account model promises "assisted account closure" (1242/2).
- **For the host:** a member who has left but still holds signed payouts at E costs the host either a forced exit (its path on chain at the host's expense) or the member's whole capacity at E (`spec/exit.md` H20, open point 7, "the free seat"). A cooperative leave lets the host recover that capital early and cheaply.
- **For the other members:** nothing changes for them in any of the three ways; no shared level of the tree is published unless the host chooses to.

## 2. The designer's version

**Paying out is the normal cooperative exit** (1242/1, "Timeout Trees") [V]:
> "In a cooperative exit, the client simply sends out all its funds in the channel hosted inside the timeout tree over Lightning, possibly using a swap service to get onchain funds, or to a new timeout tree with the same LSP, or to another LSP."

**After draining, two ways to release the tree** (1242/1, "Inversion of Timeout Default") [V]:
> "The exiting client can provide a signature for transactions that puts the transaction outputs along the path to its channel to an output controlled solely by the LSP `L`, without any `nLockTime`. Once all clients in a particular node have done this cooperative exit, the LSP has a fully-signed transaction that replaces that node"
>
> "The exiting client can simply hand over the private key it used for the tree. Once all clients in a particular node have done this cooperative exit and handed over the private key, the LSP can generate the signatures for an arbitrary spend of the funding outpoint or tree node outpoint."

He weighs them: cooperative signing needs the client "to persistently retain the scalars behind the `R` shares", with the risk that "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key"; key handover is "More blockspace efficient" but "the client must use hardened hierarchical derivation, and must select new keys at each timeout tree".

**Atomicity** (same section) [V]:
> "To provide atomicity, the LSP and client can use a PTLC to create a pay-for-signature (for the cooperative signing option) or pay-for-scalar (for the private key handover option) in the destination (onchain or new timeout tree), to drain the funds the client has in the current timeout tree. However, even without PTLCs, the cooperative signing or private key handover can be done as a separate step after the client has drained its funds from the current timeout tree."

**Why the host wants it** (1143/15) [V]:
> "Private key handover is ***AWESOME***."

and (1143/12) [V]: with the departed client's key "the LSP can, with `B` and its private key copy of `A`, sign a new leaf state, without `A` ever talking to the LSP ever again", and once all clients have left "the LSP is now in possession of all the private keys and can claim using the `A & B & ... & G & H` branch". The client initiates; "the client can choose to ***not*** initiate an assisted exit during high-fee times" (1143/15).

**The inversion makes the host pay for absent clients** (1143/26) [V]: "If a client has performed assisted exit … then the LSP does not need to fully perform a unilateral exit; it only needs to publish enough nodes until it reaches an output with `(A & ... & M & L)` where it already got the client private keys `A`...`M` via assisted exit."

**Assisted closure in the UX notes** (1242/2, "Assisted Account Closure") [V]: the client offers HTLCs of all its funds to the LSP, the LSP puts equivalent funds into an on-chain HTLC, the client claims it once buried, and "On completion of this phase, the client hands over the private key to the SuperScalar it just exited from." "In the case that the client has absolutely 0 account balance, the account can be trivially closed. Under the hood: if the client has 0 account balance, it can trivially hand over the private key used in the current SuperScalar."

**Swap to chain** (1242/1, "Laddering") [V]: "the LSP can offer a mutual exit where the client swaps funds inside the mechanism for onchain funds using standard HTLCs, i.e. a perfectly normal offchain-to-onchain swap."

## 3. Where Gazpacho stands today

- **Owner decision 4 (2026-12-03):** the ways out are cooperative close, rotation, leaving alone, swap-out and passive waiting; "Keys are handed over only after payment."
- **Owner decision Q4 (2026-12-03):** no key handover in 1.0; `spec/exit.md` 1.1 stands, "Gazpacho never hands over a key"; decision 4 is met by handing over none. X-6's conditions stay as spec text for a later version (spec edit E17, defer branch). Since the owner redefined "the real 1.0" as the full set (2026-12-09), Q4's "1.0" means **the first milestone** (today's scope); handover in the real 1.0 is open again under Q17 (a).
- **`spec/exit.md` 1.1, the conditions for a later version:** hand over "only the factory key, never the contribution key, and only when every factory and record under that key is Dead or closed with the member paid and buried (4.6's proof), the channel output is spent paying the member at least its balance plus every pending incoming amount, no incoming HTLC is in flight, and no old channel output from a rotation is unspent; after it, the member refuses C11 and any credit under that key."
- **`close_request`** (`spec/exit.md` CH-21; `spec/messages.md` 14.9, kind 1052): the host answers by publishing the member's path and its current commitment, and pays. There is no cooperative close of the channel output: the member MUST NOT co-sign any spend of the channel output other than a commitment (`spec/channel.md` 13.1, CN-3a). The host's deadline `close_answer_blocks` is missing (`spec/exit.md` open point 39). No screen (`docs/LIFECYCLE.md` 4.4).
- **The release a member co-signs after being paid** is `spec/exit.md` open point 11, the same point that blocks rotation by paying across (E-2 step 4). `docs/LIFECYCLE.md` L-3 recommends the designer's route (d) as the target and (a) as the fallback.
- **The cooperative close** (`spec/close.md`, PR #210, D17) leaves early leave out and recommends LIFECYCLE L-3 option (a): `close_request` plus a departing output on the next rotation day.
- **Swap-out:** listed in owner decision 4, excluded by `docs/DESIGN.md` 7 ("Not in the first release: … swap-in and swap-out"); register row 113 asks the owner which.
- **Keys:** every Gazpacho key is hardened at every level; the factory key is per seat, `m/254315617'/net'/0'/epoch'/(i+1)'` (`docs/notes/keys.md`). The channel output's key is `KeyAgg(host factory key, member factory key)` with the BIP 86 tweak (`spec/channel.md` CN-2), and the leaf kickoff's output into the leaf transaction carries the same key (CN-3a).

## 4. Transactions and who signs each

### 4.1 (a) Pay out over Lightning, then walk away

No new transaction. The member sends ordinary payments (`spec/payment.md`) until its balance is 0. The tree, the payouts and the commitments it holds are unchanged.

### 4.2 (b) Verify, then hand over the factory key

| Step | What | Signers | Notes |
|---|---|---|---|
| 1 | The member is paid: its whole balance leaves the factory by Lightning (a), or by an on-chain HTLC from the host's own coins (the designer's assisted closure) | Ordinary payment; the on-chain HTLC is the host's | Not a factory transaction |
| 2 | The member verifies the conditions of section 6.2 from its own records | — | Fails closed |
| 3 | The member sends its **factory key's secret** for factory X to the host, in a new message (number at spec time) | — | Never the contribution key; never any other factory's key |
| 4 | The host can now sign, as the member, any MuSig2 spend in X whose other signers it controls or that are present | — | E.g. its share of the day's full close of X on a rotation day; a spend of the member's leaf outputs |

No pre-signed transaction is created by the handover itself. What changes is who can sign.

### 4.3 (b′) The stateless leaf release (proposed alternative to the handover)

*On the roadmap as a spec to write, before rotation (`docs/SLICES.md` "The spare"); what the release saves the host, against the other ways out: `docs/design-2026-12/SPARE-LIQUIDITY.md` 7.*

This is the designer's second option, cooperative signing (1242/1: the client signs the path's outputs to the LSP), narrowed to one output and made stateless. One member's release by itself saves the host nothing: the host gains only by publishing the kickoffs down to the released output before E (the cut, LADDERING-DESIGN 9), or when every member under a shared node has released or closed.

| Transaction | Input | Outputs | Signers | Lock time, nSequence | Fee |
|---|---|---|---|---|---|
| **Release R_m** | The output into member m's leaf kickoff (key path, signers host and m only, K = 1) | One output to the host's script; P2A 240 sat | Host and m, MuSig2. The host sends its public nonce; the member signs **last and stateless** (BIP 327 `DeterministicSign`), returning its public nonce and partial signature in one message; the host completes | Version 3, lock time 0, nSequence 1 | From the output, at rate ≥ R |

The member keeps no secret nonce: `DeterministicSign` derives it from its secret key, the aggregate other nonce and the message, and is allowed for exactly one signer, the last. This avoids the designer's warning about retained `R` scalars. The host keeps its own secret nonce in memory for seconds.

The release replaces the member's leaf kickoff, leaf transaction and channel for the host: once the host publishes the kickoffs above it, the release takes everything under m (channel output, stock, payout reserves) without the commitment, the 144-block spare delay or a co-signed commitment race at E.

The release spends the output **into** the leaf kickoff, not the channel output. That output's signers are the host and the member only when K = 1 (`docs/design-2026-12/LADDERING-DESIGN.md` 7.2), and it very likely carries the **same** aggregate key as the channel output, `KeyAgg(host factory key, member factory key)` [I: to confirm against the tree builder before the spec]. `spec/channel.md` CN-3a and CN-4 say nothing but the channel signs under that key, so the release **does** touch them: both must be amended to admit exactly one more purpose, the release, with its own nonce rule (the member signs last and deterministically, never with a nonce of the channel's pool) and its own message (a spend of a different outpoint, so no channel signature can be replayed as a release or the reverse). It does need a new signing purpose (number at spec time) in `spec/safety-rule.md`, with its own checks (section 6.2's conditions 2, 3 and 5, and the release's bytes rebuilt).

### 4.4 (c) `close_request`, or a departing output at the next rotation day

**(c1) `close_request` now.** No new transaction. The host publishes the member's path (d kickoffs, the leaf kickoff, the leaf transaction) and its own latest commitment co-signed by the member (H19), paying every fee (CH-21, register row 184). The member's main output on that commitment is its balance (`spec/channel.md` 4.5: max(B_m, 330), never reduced by any fee), on a key only the member can spend.

**(c2) A departing output on the next rotation day.** One output of that day's combined close-and-fund transaction (`docs/design-2026-12/LADDERING-DESIGN.md` 5.3; `spec/close.md` 1.1):

| Transaction | Input | The member's output | Signers | Fee |
|---|---|---|---|---|
| Combined close-and-fund (purpose 5), or a close (purpose 4) | X's funding output, key path (or the closable outputs of a cut) | Exactly its balance b, to its own `payout_script` | Every signer of the spent output | All from the host's share; leaving pays no move fee (LADDERING-DESIGN D16) |

It exists only on a **rotation day of the member's own rung**, that is in X's dying period. A member of an active rung waits for it, up to one active period (about 30 days with the designer's 30 + 3).

## 5. States and paths

### 5.1 The member's leave states

| State | Meaning |
|---|---|
| Staying | Normal |
| Paying out | (a) payments in flight; balance falling |
| Drained | Balance 0, nothing in flight, channel still open |
| Released | (b′) the member signed R_m; its channel in X is closed for credit forever |
| Handed over | (b) the factory key of X sent; every channel of X closed for credit forever |
| Leave requested | (c1) `close_request` sent; waiting for the host to publish |
| Leaving at renewal | (c2) checked in for a departing output on a rotation day |
| Left | Balance on chain buried B deep, or 0 and released |

### 5.2 Paths

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| EL-1 | Pay out, walk away (a) | Person pays out | Member | Drained; payouts at E pay the capacity unless the host forces, closes or rotates first | 0 / the capacity at E, or forcing fees |
| EL-2 | (a) with a payment failing back | An outgoing HTLC fails | Member | Balance > 0 again; the watch duty resumes | 0 / 0 |
| EL-3 | (a) then the host goes silent | — | Member (wallet or watcher) | Payouts at E | 0 / all its capital in that leaf |
| EL-4 | (a) then co-sign the rotation close (zero balance) | A rotation day | Member co-signs; LADDERING-DESIGN 5.3 | Left; the host recovers | 0 / 0, plus an optional close rebate |
| EL-5 | (b) handover, conditions hold | Person asks; member checks 6.2 | Member sends key | Handed over | 0 / 0 |
| EL-6 | (b) attempted while a payment is in flight | — | Member refuses (6.2) | Drained or Paying out | 0 / 0 |
| EL-7 | (b) attempted after a restore | — | Member refuses: after a restore it cannot know that no later channel state or seat used the key (`spec/safety-rule.md` C12) | No handover | 0 / 0 |
| EL-8 | (b) then an incoming payment for that channel | A sender pays | Member refuses any credit under the handed-over key | Payment fails back | 0 / 0 |
| EL-9 | (b′) release signed, host publishes later | Host chooses | Host publishes kickoffs above, then R_m | Left | 0 / kickoff fees |
| EL-10 | (b′) release signed, host never publishes, E arrives | — | Member's wallet would publish payouts at E | Member paid its capacity again | 0 / the capacity (the host's fault); see 6.3 |
| EL-11 | (c1) host answers in time | `close_request` | Host publishes path and commitment | Balance on chain | 0 / path fees |
| EL-12 | (c1) host does not answer within `close_answer_blocks` | — | Member treats the host as silent (`spec/exit.md` 6.1): leaves alone, or waits for E | Balance on chain or paid at E | Path fees above R if it leaves alone; 0 if it waits / — |
| EL-13 | (c1) host publishes a revoked commitment instead | Host cheats | Member or tower penalises (O-1) | Member takes the channel | 0 if watched / its side |
| EL-14 | (c2) rung's rotation day, member checks in | — | Day's round | Left with exactly b | 0 / its fee share |
| EL-15 | (c2) member misses every rotation day | — | — | Left behind: paid capacity at E or forced (H6) | 0 / as H20 |
| EL-16 | Any of these interrupted by a crash or restart | — | Member restarts; payments resolve as Lightning; a round attempt is aborted (reason 3) | Previous state | 0 / 0 |
| EL-17 | Reorg of the member's buried on-chain leg (assisted closure's HTLC) | Reorg < B | Member waits for burial before any release or handover | Unchanged | 0 / 0; a reorg past B is undefended (X-1) |

## 6. Accounting to the satoshi

### 6.1 (a) Pay out, worked example (0.1 sat/vB)

Member m: channel capacity 100,000, channel output 100,253 (P(R) = 253), balance B_m = 60,000, host's per-payment fee 1 sat + 1,000 ppm (`docs/DESIGN.md` 12, proposed).

The member pays an invoice of x to an outside wallet with x + 1 + ⌊x/1000⌋ = 60,000, so **x = 59,940**, fee 1 + 59 = **60**.

| While in flight | Member | Host | Payment output |
|---|---|---|---|
| Commitment outputs (`spec/channel.md` 4.5) | 0 (no output) | 40,000 − fee_commit − anchor − 330 | 60,000 + 330 |

The 330-sat payment anchor is the host's and returns to it on settle. After settlement: member 0, host 100,000 in the channel; the host's node has forwarded 59,940 outward and kept 60, from which it pays the route beyond it. The recipient's wallet +59,940. Sum of changes: −60,000 (member) + 60 (host) + 59,940 (recipient) = 0.

**What the member still holds:** the payouts on its path, which at E pay it at least its capacity, 100,000, which it is no longer owed. This is the host's risk, not a gift the member engineered: the host can close, rotate or force before E. Gazpacho's wallet publishes those payouts at E like any other (`spec/exit.md` 6.4); the person sees it as "paid at the end date because the host did not close your seat" [P].

### 6.2 (b) The handover conditions, each checkable

The member's wallet hands over the factory key of X only when **every** one holds, each from its own records, failing closed:

1. **Factory key only.** The secret sent is X's seat factory key; never the contribution key (it signs `ready`, `round_abort` and the binding, and the transport uses it, `spec/local-api.md`; handing it over would let the host speak as the member), never a key of any other seat or factory. Keys are hardened at every level (`docs/notes/keys.md`), so the secret reveals nothing else.
2. **Paid.** The balance in every channel of X under that key is 0 on both commitments of the current pair, and every outgoing payment that left it is settled (fulfilled), not failed or pending. If the leave went to chain (assisted closure), the host's on-chain payment to a script the member derived is **buried B deep**.
3. **Nothing in flight.** No HTLC in either direction on any channel of X; no round of X with the member's partial signature unresolved (`spec/safety-rule.md` C13).
4. **No old channel output unspent.** No channel of the member, in X or in a rung it moved from or to, whose output under this key is still a spend the member counts a balance in (`spec/exit.md` 1.1). In practice: no move into or out of X is unsettled.
5. **Not restored since X's creation.** A restored wallet cannot prove 2 to 4 (`spec/safety-rule.md` C12, 9).
6. **After it:** X's channels are closed for credit for good; the wallet refuses C11 for X and any credit under the key; the factory moves to "Handed over" and is watched only for payouts at E (which still pay the member's payout script, 6.3).

**Why the channel's balance must be 0.** The channel output's key is `KeyAgg(host factory key, member factory key)` (CN-2). With the member's factory key, the host holds both keys and can sign any spend of the channel output, including one that pays itself everything. So the handover is safe only for a channel with nothing in it for the member, and only if the member never again lets value in.

**What the host gains, in sats.** Take a two-member factory with K = 1 leaves, where A's leaf holds a channel output of 100,253 sat and a spare of 200,000 sat, plus 257 sat for the leaf transaction's fee and anchor (300,510 in all). Member A has left with a 0 balance. (With the minimum spare that `02-liquidity-sales.md` proposes for K = 1 leaves, the figure falls to 100,506 with no spare output, or 101,309 with a spare of 799 sat.) Without handover or release, at E the payout of the output into A's leaf kickoff pays A **300,510** sat that the host funded: channel capacity, stock and reserves. With the handover the host signs its share of X's full close on a rotation day as A, paying A nothing (A is owed 0), and recovers those 300,510 sat, less only the close's fee (a share of 17 sat for one key-path input and a few outputs at 0.1 sat/vB).

### 6.3 (b′) The release, worked

R_m spends the output into A's leaf kickoff, 300,763 sat. One P2TR output and a P2A: 68 + 43 + 13 = 124 vB, fee 13. The host receives 300,763 − 13 − 240 = **300,510**. To use it the host publishes the root kickoff first (167 vB, prepaid in the tree: 17 + 240). The release must confirm **before E + 1**: from E the same output's payout (lock time E) pays A 300,510. Whichever confirms first wins; the member owed 0 is indifferent, the host must not be late. Unlike forcing, it needs no commitment, no spare-liquidity delay and no co-signed commitment race (`spec/exit.md` H-2).

### 6.4 (c1) `close_request`, worked

Member balance 60,000, depth d = 2. The host publishes 2 fixed kickoffs, the leaf kickoff and the leaf transaction (each prepaid at R from the funding: 17 + 240, 17 + 240, 13 + 240, 17 + 240 sat) and its own commitment, paying any child above R. On chain the member receives **60,000** on its main output, never reduced by any fee (`spec/channel.md` 4.5). The host keeps 40,000 less the commitment fee and anchor, and later sweeps the leaf's stock after 144 blocks.

### 6.5 (c2) Departing output, worked

The day's combined transaction pays the member exactly b = 60,000 on its payout script; every fee is from the host's share (LADDERING-DESIGN 5.3 check 1).

## 7. What must be online when

| Way | Member | Host | Tower or watcher |
|---|---|---|---|
| (a) | While paying; then until every outgoing payment is resolved; then only for payouts at E (or a later rotation close, EL-4) | To forward | Until the last revoked host state with a member balance above 0 can no longer matter: once the balance is 0 and nothing is in flight, a revoked host commitment pays the member at least what it is owed (0), so the watch duty ends; it resumes if a payment fails back |
| (b) | Once, to send the key | Once | None after it for X's channels (nothing owed) |
| (b′) | Once, to sign | Once; then before E to publish | None |
| (c1) | To send `close_request`; then to sweep its output | Within `close_answer_blocks` | Until the commitment is buried: a revoked one is still answerable (O-1) |
| (c2) | On one rotation day of its rung | That day | As (a) until the combined transaction is buried |

## 8. Threat model

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Takes the key before the member is paid | Conditions 6.2 (2, 3, 5), checked by the member's wallet from its own records |
| Hostile host | After handover, credits the member's old channel and steals it | The wallet refuses any credit under the key (6.2 condition 6); the host cannot credit without the member's channel engine |
| Hostile host | Fails the outgoing payment, then claims "paid" | "Paid" is the payment's fulfilment seen by the member's own channel engine, not the host's word |
| Hostile host | Uses the handed-over key in another factory | Keys are per seat and hardened; the key signs nothing outside X |
| Hostile host | Ignores `close_request` | `close_answer_blocks`, then the member treats the host as silent; payouts at E stay |
| Hostile host | Publishes a revoked commitment on `close_request` | Penalty (O-1) by wallet or tower |
| Hostile host | Asks for the release (b′) before payment | The release's checks require balance 0, nothing in flight, payment fulfilled |
| Hostile host with sockpuppets | Combines a handed-over key with sockpuppets to sign a spend that hurts a remaining member | Every remaining member is a signer of every output it has value under; a handed-over key of a departed member adds nothing the sockpuppets did not already give (1143/12: the other members already assume sockpuppets) |
| Third party | Steals the key in transit | Sent only inside the encrypted Lightning transport to the pinned host key; and it controls nothing of value (balance 0) |
| Bug in the member's wallet | Hands over with a balance | Fail-closed checks, a mutation test per condition, and the owner's exclusion until reviewed (choice EL-C2) |

## 9. Spec changes

| Spec, section | Change |
|---|---|
| `spec/exit.md` 1.1 | Keep "never hands over a key" for the first milestone, relabelled from "1.0" (choice EL-C2), but **replace its rationale**: the payout script is not the reason; a handed-over key lets the host spend a node before E (EL-C2 reason 1); add (b′) as a new cooperative release with its conditions; close open point 11 with (b′) |
| `spec/exit.md` CH-21, open point 39 | Add `close_answer_blocks` (proposed 36 on signet, 144 on mainnet) |
| `spec/exit.md` 7 | Paths EL-1 to EL-17 |
| `spec/safety-rule.md` | A row for the release purpose: balance 0 on both commitments, nothing in flight, the outgoing payments fulfilled, not restored since creation, the release's bytes rebuilt, only the output into its own leaf kickoff spent, paying the host; then no credit in X's channel |
| `spec/channel.md` CN-3a, CN-4 | Admit the release as the one other purpose under the K = 1 channel's aggregate key (L1 of the 2026-12-10 review), with its deterministic last-signer nonce rule |
| `spec/signing-round.md` 8 | Allow BIP 327 `DeterministicSign` for the member as last signer of a two-party release (it is the only stateless option; secret nonces stay unstored) |
| `spec/messages.md` | `release_request`, `release_signed` (numbers at spec time); `close_answer_blocks` |
| `spec/local-api.md` | "Leave this factory": options (pay out and wait; ask the host to close now; leave at renewal on date D), each with its cost and date; states of 5.1 |
| `spec/close.md` (PR #210) | Point to (c2) as the departing output of purpose 5 |
| `docs/LIFECYCLE.md` 4.4, L-3 | Update when specified |

## 10. Options and recommendation

- `[DEVIATION] EL-C1 Cooperative early leave without key handover — designer: drain, then hand over the key or sign the path's outputs to the LSP (1242/1); assisted closure ends with the key handed over (1242/2) — options: (a) pay out and wait; (b) key handover with conditions; (b′) stateless leaf release; (c1) close_request; (c2) departing output at renewal — choice: offer (a), (c1) and (c2) at once, add (b′) as the cooperative release of open point 11; the person picks by date and cost — revisit if hosts report the free-seat cost is still high.`
- `[OPTIONS] EL-C2 Key handover — owner decision Q4: none in the first milestone (its "1.0", relabelled); Q17 (a), tentative 2026-12-09: revisit with rotation; exit.md 1.1 lists conditions for later — options: keep excluded; enable under 6.2's conditions — choice: keep excluded until the rotation build, where Q17 revisits it; until then (b′) and the rotation close carry the host's recovery. Reasons: (1) the reason exit.md 1.1 gives today ("every payout pays the member's payout_script, so a handed-over tree key would not move the payouts anyway") is **wrong** and is not used here (independent review of 2026-12-10, M1): with every key under a node, the host can spend that node's output by key path **before E** and so pre-empt the payouts ("the LSP can generate the signatures for an arbitrary spend of the funding outpoint or tree node outpoint", 1242/1); that is exactly the handover's value to the host, and exactly why it is safe only once everything under the node is Dead or closed and paid for that member; the payout script is irrelevant, and handover could be added later without changing exit.md 3.4; (2) the factory key also controls the channel output (CN-2), so a single wrong check gives away a balance, irreversibly; (3) a restored wallet can never prove the conditions; (4) Lightning has no PTLCs today, so it cannot be atomic and must come after payment anyway (1242/1 allows that separate step); (5) its main extra gain, signing the full close for an absent departed member, is a host convenience, which (b′), the cooperative-signing option of 1242/1, gives for K = 1 without any key leaving the wallet — revisit when laddering is built (handover is the designer's primary exit and the main cost driver of our ladder), with the corrected reasoning, a fresh hardened factory key per factory never shared with the channel, an independent review of the conditions and a mutation test per condition.`
- `[OPTIONS] EL-C3 The stateless leaf release (b′) — designer: cooperative signing with retained nonces (1242/1); LADDERING-DESIGN D10: a deterministic member nonce is "new cryptography" — options: none; per-node releases with stored nonces (refused); a two-party release with the member as BIP 327's stateless last signer — choice: the two-party release on the output into the member's own leaf kickoff (K = 1 only): two signers, so the member is always last, which BIP 327 allows, and nothing is stored. It does not release upper nodes; the rotation close does that — revisit if BIP 327's DeterministicSign is found unsuitable for this use in review, or for K > 1 leaves (the leaf kickoff's input then has more signers and the trick fails).`
- `[OPTIONS] EL-C4 close_answer_blocks — exit.md open point 39 — options: none; a fixed term — choice: 36 blocks on signet, 144 proposed on mainnet, a term the member's conditions bound — revisit after signet runs.`
- `[UNCLEAR] EL-C5 Who pays the path for close_request — CH-21: the host (register row 184); exit.md 5.1: the beneficiary pays — choice: the host, as the spec says; the member asked only to be closed — revisit never.`
- `[UNCLEAR] EL-C6 Claiming the capacity payout at E after paying out (a) — design 2 pays the capacity whatever the balance; a member owed 0 receives it if the host does nothing — options: claim; never claim; ask the person — choice: claim, as the protocol intends (the host's incentive to close); say so plainly to the person and to hosts — revisit if the owner wants a "good citizen" mode that co-signs closes but never claims.`
- (2026-12-13) The assisted account closure stays after 1.0 (OD-11), noted on the roadmap with the owner's option to pull it in: `docs/SLICES.md` "The spare"; `docs/design-2026-12/SPARE-LIQUIDITY.md` 7, D-sparedoc-9.
- `[OPTIONS] EL-C7 Swap-out to chain (the designer's mutual exit by HTLC swap) — owner decision 4 lists it; DESIGN.md 7 excludes it; register row 113 — options: build as part of early leave; leave to an outside swap service paid over Lightning (a) — choice: (a) with any outside swap service for the real 1.0; an in-host swap later — revisit on the owner's answer to row 113.`

## 11. Tests and signet proofs

- Unit: each condition of 6.2 has a test that flips only it and shows the handover (when enabled in a test build) is refused, with nothing sent. Same for the release (b′).
- Unit: the release's bytes against a vector; the member's `DeterministicSign` output reproducible from the vector; the host's partial verifies.
- Simulator: EL-2 (payment fails back after "Drained"): the wallet raises the watch duty again and refuses the release.
- Regtest: EL-9: release signed, host publishes the root kickoff and R_m; the host receives exactly 300,510 (the example); A's payouts at E are invalid (input spent).
- Regtest: EL-10: release signed, host never publishes; at E A's payout pays exactly 300,510 to A's payout script.
- Regtest: EL-11 and EL-12: `close_request` answered (member's output exactly its balance) and unanswered (member treats the host as silent after `close_answer_blocks`).
- Regtest: EL-14: departing output exactly b; the host's change equals the funding less b, less the carried balances, less fee and anchor.
- Signet milestone: one member of a live factory pays out, signs a release, and the host recovers its leaf before E; one member uses `close_request`; all coins recovered and logged.

## 12. Dependencies

- Slice 2 (payments, the channel engine) for (a) and (c1); design 2 in code.
- Feature 4 (rotation) for (c2) and for the release of upper nodes.
- `spec/close.md` (PR #210) for the departing output's rules.
- Feature 6 for paying out to the wider network.
- Owner: Q4 stands (handover) for the first milestone; Q17 (a) (tentative, 2026-12-09): handover is revisited with rotation (EL-C2); row 113 (swap-out).
- **The deterministic signer.** The pinned secp256k1-zkp offers no BIP 327 `DeterministicSign`: its MuSig2 module has only the random `secp256k1_musig_nonce_gen`, and `signer/` records "there is no deterministic mode" (decision K20). (b′) therefore needs `DeterministicSign` implemented inside `signer/` from BIP 327's algorithm, checked against BIP 327's own DeterministicSign vectors, and a reversal of K20 for this one purpose. LADDERING-DESIGN's host-as-last-signer (its D10) needs the same piece; it is built once.

## 13. Effort estimate

| Piece | Lane | Builder-days |
|---|---|---|
| (a) screen and the drained state, watch-duty end and resume | FAST | 2 |
| (c1) `close_answer_blocks`, screen, host's answer path (spec exists) | SAFE (host forcing path) | 4 |
| (c2) the departing output (comes with feature 4) | SAFE | counted in 04 |
| (b′) spec, checks, round, vectors, tests; CN-3a and CN-4 amendments | SAFE | 10 |
| BIP 327 `DeterministicSign` inside `signer/` (not in the pinned library), its vectors and mutation tests; shared with 04's host signer | SAFE | 6 |
| (b) conditions as spec text and mutation tests only, feature off | SAFE | 3 |
| **Total** | | **about 25** |
