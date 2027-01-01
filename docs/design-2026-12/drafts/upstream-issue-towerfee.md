# Draft upstream issue (for the owner to post; not posted)

Target: the upstream SuperScalar repository's issue tracker. Written 2026-12-21 against upstream `main` at `50f7fa13`, revised the same day (round 1). The text below the line is the proposed issue; adjust freely.

---

**Title:** Fee-paying watchtowers for clients: P2A children from a tower wallet, publication for absent clients, and budgets

## Summary

Clients with no on-chain coins, or clients that are offline, cannot raise the fee of a pre-signed transaction above its prepaid rate. That covers end-of-life payouts, tree nodes and claims. P2A lets *anyone* pay, so a watchtower could pay with its own coins as a service to clients. This issue proposes making the watchtower a fee-paying service for clients (not only for the LSP), with budgets, caps, proof of payment and griefing defences. For an absent client the tower must also **publish**, not only bump: nobody else will publish that client's payouts.

## What exists today (at `50f7fa13`)

- `tools/superscalar_watchtower.c` takes `--bump-wallet NAME`: a bitcoind RPC wallet that the CPFP fee-bumper draws UTXOs from ("the design's 'client-funded bumper' realized as the WT's own RPC wallet").
- `src/watchtower.c` `watchtower_send_presigned` and `include/superscalar/cpfp.h`: a pre-signed transaction goes alone when it pays enough, else as a 1p1c package with a child on its P2A anchor funded from that wallet. Without a wallet, it falls back to an anchor-only child. `cpfp.h` also outbids a child someone else attached, with a coin of its own.
- `htlc_fee_bump` escalation toward the CSV deadline: a budget of 50% of the penalty's value (`--bump-budget-pct`), at most 50,000 sat per bump (`--max-bump-fee`). Each escalation replaces the tower's own earlier child with a new txid.
- `docs/watchtower-trustless-schema.md` has `wt_responses.fee_bump_anchor` (a pre-signed CPFP child), `fee_bump_budget` and `fee_bump_deadline`. The pre-signed-child path is unused because the writer always stores `fee_bump_anchor` as NULL (`src/persist_wt.c`) and nothing reads it back. The budget and deadline columns are unused for a separate reason: the loader takes the budget basis from `parent_value_sat` and the deadline from `csv_delay`.
- The LSP writes `watchtower.db`, so the standalone tower serves the LSP's own penalties and tree responses. The client binary embeds a watchtower that bumps from the client's own HD wallet. Neither is a fee service for other clients.
- When a parent has left the mempool, the bump is skipped ("CPFP skipped: parent … not in mempool"); the parent is not re-sent.
- #320 (Pre-Sign Pool) states the opposite goal: "WTs never fund a TX from their own pocket".

## Proposal

1. **Publish and bump for client-registered parents.** A client registers a *bump order* for a parent it cares about (an end-of-life payout, a tree node on its own path, a claim with a P2A hook). The order carries:
   - the parent's bytes and P2A vout, its vsize and fee;
   - dated or undated, the deadline, and the stake;
   - a per-incident fee cap and a rate ceiling.

   The tower submits **parent and child together** as a package, so a parent below the mempool minimum in a fee spike still relays. For an absent client this is the only trigger: a blind order keyed by the parent's txid never fires if nobody publishes the parent.
2. **What the tower can read.** An order needs a small readable header (kind, role, cap, a coarse end-height bucket) so the tower can check it and reserve coins and budget. Payout orders are readable anyway, since publishing them reveals them. Orders whose body stays encrypted are checked when decrypted, and refused (never paid) if they fail.
3. **How the tower pays.** Two forms, or both:
   - **(a) A funded tower wallet signing live.** Keep the keys in a policy signer separate from the internet-facing broadcaster. The signer signs only a child spending one registered parent's P2A plus tower coins, with change to the tower, with the fee within every cap and the rate within 2 × the second-highest of at least two fee estimates. Push a **fresh txid every block**, also at a constant rate: identical bytes are not re-announced by nodes that already saw them, which is what replacement cycling exploits.
   - **(b) Pre-signed children from the tower's own coins** at several rates. This is possible because the parent's txid is fixed. Pre-signed children are no defence against cycling.
   - **Re-sends, either way.** Every child the tower ever broadcast or disclosed can be re-sent by anyone at a bad moment: after fees fall, or after the parent confirmed alone with its 240-sat anchor unspent. All children of one parent share the anchor and one coin, so the loss per parent is the highest fee ever broadcast. Moving that coin as soon as the parent confirms limits it. A breach of the broadcaster burns the top child of every armed parent at once.
   - Suggested: (a) with a short pre-signed ladder handed to the broadcaster at arming, so a signer outage does not stall an incident.
4. **Budgets, models and griefing.**
   - Caps per incident, per client and per operator.
   - Two payment models, with different guarantees. Under a strict prefund, a client's spend never exceeds what it paid in. Under pooled cover (a subscription), a client's spend can exceed what it paid; that is what cover is. There the drain by sybil clients working with a miner is bounded by the pool's caps times the miner's share, not by each client's payment.
   - A free tier counted per on-chain payout outpoint, not per session, so fresh identities do not multiply it.
   - Never bump an obligation of the LSP itself (its forced exit, its commitments): the inversion of timeout default puts those fees on the LSP.
   - Known drains to defend against:
     - **the free pin:** a 1,000-vB occupant child makes ending a hold cost several times the unpinned fee, at no cost to the pinner;
     - **climb and release** on dated paths;
     - **re-sent children** (the tower's loss; a client should be billed only for a child that confirmed in the same block as its parent);
     - **free-tier exhaustion** at moments when many lifetimes end together.
   - Detection on a chain fact or on two servers not run by the LSP's operator; every signal logged, with alerts.
5. **Several payers, one child slot.** A payer never evicts a child that already gets the parent mined at its target rate, and an order may name a primary and a backup. Otherwise two honest towers bid each other up under TRUC's single child (as `cpfp.h`'s outbid would do today).
6. **Proof of payment.** A receipt naming the parent, the child, the fee and the block, signed by the tower's identity key and by the key of the child's tower input, with the tower's log of every child it signed for that parent. The client checks it against its own chain view before accepting a debit, and nets out the anchor's value.
7. **Independence.** A client's fee-paying tower should never be run by its own LSP, since it defends the client against the LSP. A wallet maker that also runs the client's LSP may run a tower, but the client then needs a second, independent fee-paying tower.

## Where a tower's coin helps, and where it does not

- **Holds and pins on end-of-life payouts:** most. The prepaid fee is small, the P2A is already open to anyone, and a tower with about the TRUC package's worth ready (roughly 1,167 vB at the market rate) ends a hold outright.
- **A late LSP replacing an absent client's payout with its own commitment:** a capped tower only raises the LSP's price to the cap. The LSP's gain is its whole side of the channel, so money is the wrong tool. A script element closes it: for example, a client-only leaf on the LSP's own commitment output that becomes valid at a fixed height after the end of life, so that a late commitment pays the client that output as well. Any tower can publish the client's pre-signed sweep without paying a fee.
- **A P2A hook on a self-paying claim:** little. With a hooked variant beside the plain top claim, a 153-vB child spends the 240-sat anchor and must pay about 1.09 × (the claim's prepaid fee) before its package beats the plain claim. That is more than the payment, and it adds no value for the receiver at the top rate; it only denies the payer.
- **Penalties:** better left without an anchor. An anchor gives the cheater a child slot during its own race.

## Questions

- Should #320's "users pre-sign all fee levels" and a funded tower coexist, as two tiers?
- What accounting and payment model fits operators: a strict prefund over Lightning, a subscription with pooled cover, or a per-rescue fee?
- Should `fee_bump_anchor` be completed as option (b), or replaced by a funded wallet with a policy signer?
- Would a late-commitment leaf, as above, fit upstream's commitment scripts?
