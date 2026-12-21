# Draft upstream issue (for the owner to post himself; not posted)

Target: the upstream SuperScalar repository's issue tracker. Written 2026-12-21 against upstream `main` at `50f7fa13`. The text below the line is the proposed issue; adjust freely.

---

**Title:** Upgrade watchtowers with P2A monitoring and fee-paying: a funded tower wallet or pre-signed children

## Summary

Clients with no on-chain coins, or clients that are offline, cannot raise the fee of a pre-signed transaction above its prepaid rate. That covers end-of-life payouts, tree nodes and claims. P2A lets *anyone* pay, so a watchtower could pay with its own coins as a service to clients. This issue proposes making the watchtower a fee-paying service for clients (not only for the LSP), with budgets, caps, proof of payment and griefing defences.

## What exists today (at `50f7fa13`)

- `tools/superscalar_watchtower.c` takes `--bump-wallet NAME`: a bitcoind RPC wallet that the CPFP fee-bumper draws UTXOs from ("the design's 'client-funded bumper' realized as the WT's own RPC wallet").
- `src/watchtower.c` `watchtower_send_presigned` and `include/superscalar/cpfp.h`: a pre-signed transaction goes alone when it pays enough, else as a 1p1c package with a child on its P2A anchor funded from that wallet. Without a wallet, it falls back to an anchor-only child.
- `htlc_fee_bump` escalation toward the CSV deadline: a budget of 50% of the penalty's value (`--bump-budget-pct`), at most 50,000 sat per bump (`--max-bump-fee`).
- `docs/watchtower-trustless-schema.md`: `wt_responses.fee_bump_anchor` (a pre-signed CPFP child), `fee_bump_budget` and `fee_bump_deadline`. `wt_hydrate_row_cb` discards the budget and deadline (`(void)fee_bump_budget_sat; (void)fee_bump_deadline_height;`), so the pre-signed-child path is unused.
- The LSP writes `watchtower.db`, so the tower serves the LSP's own penalties and tree responses.
- #320 (Pre-Sign Pool) states the opposite goal: "WTs never fund a TX from their own pocket".

## Proposal

1. **P2A monitoring for client-registered parents.** A client registers a *bump order* for a parent it cares about (an end-of-life payout, a claim with a P2A hook, a tree node on its own path). The order carries:
   - the parent's txid and P2A vout, its vsize and fee;
   - dated or undated, the deadline, and the stake;
   - a per-incident fee cap and a rate ceiling.

   For privacy, a bump-only order can be encrypted under SHA256(parent txid) and located by its first 16 bytes, as BOLT 13 keys an appointment. The tower then learns nothing until the parent appears.
2. **How the tower pays.** Two forms, or both:
   - **(a) A funded tower wallet signing live.** Keep the keys in a policy signer separate from the internet-facing broadcaster. The signer signs only a child spending one registered parent's P2A plus tower coins, with change to the tower, with the fee within every cap and the rate within 2 × the second-highest of at least two fee estimates. Push a **fresh txid every block**: identical bytes are not re-announced by nodes that already saw them, which is what replacement cycling exploits.
   - **(b) Pre-signed children from the tower's own coins** at several rates. This is possible because the parent's txid is fixed. But every disclosed child can be re-sent by anyone at a bad moment: after fees fall, or after the parent confirmed with its 240-sat anchor unspent. The tower's loss is bounded by the highest disclosed rung, once per parent, since all rungs share the anchor and one coin. Pre-signed children are no defence against cycling.
   - Suggested: (a) with a short pre-signed ladder handed to the broadcaster at arming, so a signer outage does not stall an incident.
3. **Budgets and griefing.**
   - Caps per incident, per client and per operator.
   - A client's spend never above what that client funded, which defeats sybil clients working with a miner.
   - Never bump an obligation of the LSP itself (its forced exit, its commitments): the inversion of timeout default puts those fees on the LSP.
   - Known drains to defend against:
     - **the free pin:** a 1,000-vB occupant child makes ending a hold cost several times the unpinned fee;
     - **climb and release** on dated paths;
     - **re-sent pre-signed children.**
   - Detection on a chain fact or on two servers not run by the LSP's operator; every signal logged, with alerts.
4. **Two towers, one child slot.** A tower never evicts a child that already gets the parent mined at its target rate, and an order may name a primary and a backup. Otherwise two honest towers bid each other up under TRUC's single child.
5. **Proof of payment.** A receipt naming the parent, the child, the fee and the block, signed by the tower's identity key and by the key of the child's tower input. The client checks it against its own chain view before accepting a debit.
6. **Independence.** A client's fee-paying tower should never be run by its own LSP, since it defends the client against the LSP. Clients should use at least two towers of different operators.

## Where a tower's coin helps, and where it does not

- **End-of-life payouts:** most. The prepaid fee is small, the P2A is already open to anyone, and a late LSP otherwise gets to replace an absent client's payout cheaply.
- **A P2A hook on a self-paying claim:** little. A 153-vB child must pay about 93% of the claim's own fee again before it adds any rate to a 165-vB parent.
- **Penalties:** better left without an anchor. An anchor gives the cheater a child slot during its own race.

## Questions

- Should #320's "users pre-sign all fee levels" and a funded tower coexist, as two tiers?
- What accounting and payment model fits operators: a prefunded budget over Lightning, a subscription, or a per-rescue fee?
- Should `fee_bump_anchor` be completed as option (b), or replaced by a funded wallet with a policy signer?
