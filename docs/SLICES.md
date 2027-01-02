# Vertical slices

Decided 2026-11-11. A slice is one complete path through every layer that a person can run and watch, on a public test network. Slices are built as soon as the engines they need have passed their simulator tests, instead of waiting until every engine exists.

Network: **signet first**, through public chain servers (`CHAIN-SERVERS.md`). A second independent testnet4 server has been found (`CHAIN-SERVERS.md`), so testnet4 can be added; no slice is scheduled on it yet.

**Milestone-only measures.** The slices build the first milestone. What exists only for it (the advanceless tree, one member per leaf, no sales, INTERIM trees, among others) is marked `[MILESTONE-ONLY]` in the documents and listed, with what replaces it in the real 1.0 and the slice or gate that removes it, in `MILESTONE-TEMPORARY.md`.

## Rules for every slice

1. A slice uses only engines that have passed their simulator tests and been reviewed.
2. Nothing in a slice skips the safe-to-sign check.
3. The slice programs refuse to start on mainnet.
4. The outer pieces (storage, connection, chain view, screens) may be thin, but they are the real ones, written to be hardened later, not demo code to throw away.
5. Each slice has a written walkthrough that a newcomer can follow, and an automated run of the same steps.

## Slice 1: form a factory

Who is building each piece, on which branch, and the merge order: `SLICE1-WORK.md`.

**What you see:** a host opens a lobby; members join; when the start rule is met their software signs; the host funds last; the funding transaction confirms on signet; the screen shows the lobby, the tree and the confirmation.

| Needs | From |
|---|---|
| Core skeleton and simulator | M1, first piece (merged; follow-up in pull request 9) |
| Signing round engine and the creation checks of the safe-to-sign rule | M1, second piece |
| Lobby with target, minimum and deadline | Lifecycle engine, first cut |
| Chain view over the HTTP explorer interface, comparing two servers | Chain port (started alongside M1) |
| On-chain wallet able to fund one output and report its confirmation | Wallet, first cut |
| A connection between programs | Transport, first cut |
| A file-based journal | Storage, first cut |
| `gazpacho` program that can host and join (no modes: everyone can do both, owner decision 2026-11-11), and the local web interface on the chosen layout | Programs, first cut |
| Signet coins for the host | A faucet, or the owner |

**Not in slice 1:** payments, liquidity changes, rotation, exits, the host's Lightning node, Nostr listings (the member is given the host's address directly), invitations, profiles beyond Standard.

**Through the interface** (owner decision 11, 2026-11-12, `ux/decisions.md`): Slice 1 ships with the local web interface in place, and every Slice 1 action is done through it: creating or restoring a wallet, the backup check of the 24 words, conditions, finding and joining a lobby, hosting a lobby, the signing moment and refusals, and the live factory. The command line is for start-up and diagnostics. The calls are in `spec/local-api.md`, section 2.1.

**Done when:** one host and at least three members on separate processes form a factory on signet from a clean start, twice in a row, by following the walkthrough **in the interface**; the automated run does the same through the same local API; and a member whose conditions are not met is seen to refuse, on the screen.

## Right after Slice 1: the idle lock (owner, 2026-11-26)

The owner: "right after, get it on the roadmap for the next slice". It goes in the slice that follows Slice 1, which is Slice 1.5 if the plan in PR #99 is adopted, and Slice 2 otherwise.

**What you see:** a setting, "Lock after N minutes without use". When the time passes with no request from the person, the wallet locks itself. That lock is the one the person can choose by hand (#54): keys are wiped from memory, the sign-in page comes back, and the locked wallet does what a locked wallet does (`spec/local-api.md` 4.7).

**Still to specify** (in `spec/local-api.md` and `spec/storage-encryption.md`, before it is built): the default N, and whether "never" is offered; what counts as use (a request from the interface counts; the engines' own background work does not); what happens if the time runs out during a signing round whose partial signatures are out. Since #81, leaving is refused then, so the lock should probably wait for the round to end. The specification pass decides. **Specified 2026-12-11** in `spec/local-api.md` 4.10 (B0-4, with B0-13's holds for deadline-bound actions): N = 15 minutes by default, only the person's marked requests count as use, and the lock waits for a round to end.

**Done when:** a wallet left alone for N minutes is locked, with its key material wiped, as the lock's own test shows for the manual lock; a request just before the limit resets the timer; and the setting survives a restart.

### Key exposure, next steps (owner, 2026-11-26)

The idle lock shortens how long keys sit in memory. These follow it, in order:

1. **Keys for one lobby only, before Slice 2.** An unlock opens the keys of the lobby that needs them, not the whole wallet's. [2026-12-21: balance-gate item B0-5, partly done (#241; D-lobbykeys-1 open for the owner); placed at `ROADMAP-1.0.md` 4.2, P-5, before the signet run P-10; `SLICE-2-PLAN.md` 0.1]
2. **A separate signer, before 1.0.0.** [1.0.0 then meant the first release; see `ROADMAP-1.0.md` 6.1] Signing keys live in their own process, and the program never holds them. The signer boundary check (`tools/check-signer-boundary.sh`) already keeps secret-key symbols inside `signer/`.

## Slice 2: a payment

**What you see:** one member pays another through the host, and both balances change on the screen.

Needs the channel engine on Lightning's standard taproot format and the payment engine (M2).

**Done when:** payments in both directions succeed, a payment with too little time before its deadline is refused, and killing either program in the middle of a payment loses nothing after restart. **On signet, through the interface, twice, with the tower's acknowledgement and the end-date payout:** the signet milestone set SN-1 to SN-5 of `SLICE-2-PLAN.md` 4.4, which is the done-when that `ROADMAP-1.0.md` P-10 cites. It runs under the balance gate (`SLICE-2-PLAN.md` 0.1).

## Slice 3: leaving alone

**What you see:** the host is stopped; a member's program publishes its own path and ends with coins only it controls, on signet.

Needs the exit, watch and schedule engines (M3).

**Done when (as first written, 2026-11-11):** the exit completes with the host gone, the amount equals what the member was owed, and the screen showed the dates correctly beforehand.

The owner's re-slicing plan (adopted 2026-12-12) narrows Slice 3 to "leaving, small": a close request paid exactly, an in-host drain, and the dates with the host stopped. Its spec pass is `docs/SLICE-3-PLAN.md`: two SAFE reviews and a fix round, with the spec merged (#244) and S3-2 merged (#266).

**Done when (in force since 2026-12-12):** `SLICE-3-PLAN.md` 10 (S3-T1 to S3-T13 and S3-T4b, the signet runs S37 and S38, and the screens), **plus** the exit with the host gone, paid exactly what was owed, on signet. That part is now **SN-5** of Slice 2's signet set (`SLICE-2-PLAN.md` 4.4; D-s3spec-11). Nothing of the first done-when is dropped: the host-gone exit moved to SN-5, and the dates with the host stopped stay in S3-T4 and S37 (`ROADMAP-1.0.md` B6, P-10).

## Later slices

**1.0 is the whole of SuperScalar** (owner, 2026-12-09, again 2026-12-17): shared leaves with a real spare the host sells from, liquidity sales, renewal, all of it. The slices above build its first milestone; the later slices build the rest of 1.0, in the owner's order (2026-12-17, `PLAN.md` "What 1.0 is, and the build order"):

1. payments (Slice 2);
2. safe exits (Slice 3);
3. renewal: rotation into the next factory (M4), then many factories and rolling forward (below);
4. the receiving-room phase (`full-scope/13-receiving-room.md`): JIT channels first, as a rare fallback every wallet and host supports, then shared leaves and liquidity sales (with timed levels only if needed; owner decision 9 kept them out of the first milestone).

The first milestone is named 0.9 "Timeout tree" (owner). The status of each feature on `main`, its gate and its place in this order: `ROADMAP-1.0.md`.

Solo leaves (K = 1) are the first stage of 1.0, not a separate mode. Alongside: paying and being paid across the wider Lightning network through the host's node; finding hosts through discovery (`spec/discovery.md`).

[MILESTONE-ONLY] MT-37, No liquidity sales; receiving room fixed for the factory's life. Here: "then shared leaves and liquidity sales", step 4 of the order above, after the first milestone. Real 1.0: liquidity sales in K > 1 leaves: chained pseudo-Spilman steps, no host-alone path on any stock output (C-1), one successor txid per stock output (C-15). Designed: `docs/full-scope/02-liquidity-sales.md` 4.

**Many factories and rolling forward** (`MULTI-FACTORY.md`; [OPTIONS] D-planfix-4: the planner and simulator (9a) are a preview in step 2, and go live with renewal in step 3, its auto-renew rule first. Live moves across factories and hosts (9b) need 4b and Slice 5, and `ROADMAP-1.0.md` 4.4 puts them in step 5. The owner confirms, or moves 9b to step 3): one member in three factories with two hosts moves its balance from an ending factory into a live one over Lightning, by a standing rule and without anyone acting, and the app settles to chain by its own deadline when no lobby is available.

## The spare (owner, 2026-12-13; OD-16 (b))

The owner decided OD-16 on 2026-12-13: (b), and asked for the spare's work to be on the roadmap. What the spare is, why it matters and how it works: `docs/design-2026-12/SPARE-LIQUIDITY.md`. The slice names after Slice 3 come from the re-slicing proposal, draft 5, which is **not in force**; they are recorded so that nothing is lost, and move with it if the owner adopts a different draft (D-sparedoc-7).

| Work | What it is | Spec | Slice |
|---|---|---|---|
| **The opt-in host reserve and the exit-cost display** | The member's `require_host_reserve` (off by default): `host_reserve` = C_leaf at its planning rate when it joins (per leaf: 2,337 sat at 10 sat/vB at any member count), declared in `join` record 10 and refused there by the host above ⌊`channel_sat` / 2⌋, carried in `accept_channel` record 34 and checked by L2a (already in the channel engine, default 0); the join screen's C_leaf, C_factory, C_leave and receiving room with and without the reserve | `spec/terms.md` 4.2a "OD-16 decided", 9, tests 33 to 39; `spec/channel.md` 7.2; `spec/messages.md` 6.3; `spec/exit.md` 5.10 | **Slice 2**, with the B0-3 / spare rule 1 code and #215's kickoff payout (`SLICE-2-PLAN.md` 0, balance gate B0-3) and the channel engine's CH-14 checks (SL2-B5). [2026-12-21: under the solo tree (`spec/terms.md` 4.2b, #309) new trees have no leaf kickoff or leaf spare; the leaf-pair rule holds for saved factories (MT-78), and the reserve's size is reopened (`SOLO-TREE.md`, D-solospec-6); `SLICE-2-PLAN.md` 0.1, "Leaf pair and solo tree"] [2026-12-29: the opt-in is built for leaf-pair factories (D-hostres-1 to D-hostres-8, `SPARE-LIQUIDITY.md` 11)] |
| **The spare as liquidity stock for K > 1 sales** | Shared leaves whose stock is sold as receiving room by chained sale steps, with no host-alone path on any stock output | `docs/full-scope/02-liquidity-sales.md`; `spec/sale.md` to write (two SAFE reviews); waits for OD-40 and OD-4 | **Slice 6a** (shared leaves without sales) and **Slice 6b** (the sale round), draft 5 |
| **The leaf release (b′)** | A drained K = 1 member co-signs, statelessly and last, its leaf kickoff's input to the host, so the host need not pay the seat's kickoff payout at E | **A spec to write** (SAFE, two reviews) from `docs/full-scope/01-early-leave.md` 4.3, EL-C3 | **Slice 4b**, draft 5 (rotation carrying balances): its spec step with 09 and F11, and its regtest set (a drained member signs the release and the host recovers the leaf before E). Slice 4a builds only the BIP 327 `DeterministicSign` primitive it uses. Refused in K > 1 leaves at 6a |
| **The assisted account closure** | The designer's cooperative exit with a balance: the host funds an on-chain HTLC, the member pays for it from its balance (1242/2:985-1065) | Not designed; register row 113; `01-early-leave.md` EL-C7 | **After 1.0** (OD-11), with an outside swap service in 1.0. The owner may pull it in |

## A stuck funding (owner, 2026-11-26)

The funding's txid is fixed before anything is signed, because the whole tree is signed against it. A replacement by fee therefore kills the factory (H16), so a funding that waits can only be helped by a child transaction (CPFP). The funding stays version 2.

| Piece | What it does |
|---|---|
| Coin selection | Prefers a plan that leaves a change output, adding a small coin if needed |
| Speed-up output | [2026-12-23, slice audit: superseded in part. `spec/safety-rule.md` H16, as built by P9 (#156), makes the change the handle on a version-2 funding: a separate host-keyed output could be no smaller than the change's dust floor, so it fits exactly when change does. No separate anchor is built, and the spec governs. `docs/MILESTONE-PLAN.md` 27, E7.] When no change is possible, the funding preview says so plainly and offers a **host-keyed speed-up anchor**: a small P2TR output to a host key, which only the host can spend, so that nobody can pin it. It is not a keyless P2A: A keyless P2A on a version-2 funding would let anyone pin it with a large, low-fee child, griefing the host's bump and its deadline spend-back (review B of #108, M-1). A TRUC (version 3) funding with a P2A is the alternative, to consider before mainnet. **A host setting only**, "Speed-up output on fundings": **Auto** (the default: on when the chosen rate is near the relay floor, 0.1 to 1 sat/vB, off otherwise), **Always** or **Never**. It is not in the lobby terms and is not sent to members, and members cannot object to it: how the host funds is the host's business. **Never** is fully allowed: a funding with no change and no anchor is a valid choice |
| Warning (host) | When the funding has no speed-up handle (no change, no anchor) and its rate is within a margin (for example 2×) of the higher of the static relay floor and the current mempool minimum fee (the higher of the two chain servers' answers), the preview says: "This funding can't be sped up if it gets stuck. If it doesn't confirm within M blocks, the lobby ends and the members are released. The coins stay yours." It never blocks; the host can go ahead |
| Chain port | A "current minimum fee" read, from Esplora's fee estimates and mempool information on each server, taking the higher answer. Part of this feature |
| "Speed up" (host) | On a funding that is waiting, a button with a preview of the child: what it spends (the change or the speed-up output), its fee and the package rate. It never replaces the funding |
| Status (host and members) | "Funding not confirmed: waited N blocks; the lobby ends in M blocks if it doesn't confirm", where M counts to the funding deadline (the tip at the acknowledgement plus 36). Amber once the wait is longer than normal; red when M is small (for example 6 or fewer) |
| Status (members) | "The host's funding is waiting; you are released automatically in M blocks." No button. For later: members could bump through a keyless anchor |
| Version 3 | Reconsidered before mainnet. A TRUC funding with a P2A is the alternative to the host-keyed anchor; otherwise it would only add zero-fee fundings, which are not needed |

**Members' safety is unaffected by the funding's shape.** Their checks read only the funding output the tree spends, plus the inputs they watch (`spec/safety-rule.md` C1). An extra change or anchor output never changes their verdict. The countdown is shown to them because it is about their seat.

**Host-side code to change before this is built.** Today two host-side checks would refuse a funding with a speed-up anchor, or one with no change:
- the funding engine's plan check, which requires exactly two outputs, the factory's and a P2TR change at output 1 (`core/funding/funding.c`, `plan_ok`);
- the signer's adopt check, which requires every other output to be change (`docs/notes/signer.md`, `gz_sg_fund_adopt` step 3).

The wallet's funding builder can already require change (`require_change`). It has no speed-up output yet.

Tested in the Slice 1.5 plan's S7 (PR #99), on regtest at 0.1 and 1 sat/vB floors.

## Chain sources (owner, 2026-11-26)

The owner: "we need all the options covered". Today's comparison of two Esplora operators stays. These are added in this order:

| # | Source | When | Trust | Privacy |
|---|---|---|---|---|
| — | **Two Esplora operators, compared** (today) | Slice 1 | Either server can hide or delay something. Headers are checked, and only what both operators agree on counts (`THREAT-MODEL.md` 2.4) | Each operator sees every script and txid asked about, and the address the query came from unless it goes over Tor |
| 1 | **Electrum-protocol servers** (Fulcrum, ElectrumX, electrs) | M5 | The same as Esplora: a server can hide or withhold, and headers can be checked. Two operators are compared, or the person runs their own server on their own node | A public server sees every script hash subscribed and the address the query came from. A server of one's own on one's own node shows nothing to anyone |
| 2 | **The person's own Bitcoin node over RPC**, pruned nodes included | M5 | The node validates everything itself, so there is nothing to trust beyond it | Nothing about the wallet leaves the machine; broadcasts go out through the node's peers. **Pruned:** blocks below the prune height are gone, so a restore that must find history older than that needs another source (the node can still list current coins, but not their history) |
| 3 | **Compact block filters** (BIP 157/158) as the **default private light mode** | Before mainnet | The wallet fetches filters from several peers and compares their filter headers, so a peer that lies is caught when the others disagree. Blocks are checked against their headers and proof of work | Peers learn which blocks the wallet downloads, not which scripts it watches, and no server sees its addresses. Cost: the filters since the wallet's birthday, plus every block that matches. There is no mempool view, so the two-Esplora comparison stays for unconfirmed spends and package broadcast |

**The single-server scan gap.** The host wallet's scan asks one server, and believes it when that server answers "never used" and also hides the coins (`THREAT-MODEL.md` 2.4, the "Reuse" row, added on `integration-slice1` by #97). Each source above closes it differently:
- Electrum-protocol servers close it when the scan goes through the comparing backend over two operators, which is the same fix the Esplora path needs before mainnet.
- One's own node closes it completely.
- Compact filters close it because the wallet matches every block's filter itself.

This decision moves compact block filters from "later" (owner decision 16g) to "before mainnet".

## Where slices run

On the project's build server at first, with the screen viewed through a secure tunnel. Running natively on Windows is tracked separately and follows slice 1. [2026-12-21: placed at `ROADMAP-1.0.md` 4.6: step 6, the release phase, unless the owner wants Windows binaries with the public signet binary in step 2 ([OPTIONS] D-planfix-7). MT-80 covers only the signer's separated mode on Windows]

## What slices do not replace

The simulator remains the main safety net. A slice on signet shows the path works once, slowly, with honest parties. Dropped messages, crashes at every save point and cheating are tested in the simulator, and the controlled-chain scenarios wait for a node of our own.

## Independent verification, 2026-12-09

An independent check of the full-scope feature list (`docs/reviews/verifyscope-2026-12-09.md`) has findings that bear on the slices:
- **Slice 3's label for the payout at E** (gap G5): `spec/exit.md` puts the payouts at E in Slice 3, while the design-2 build needs them before Slice 2's balances above the cap. A label to correct in `exit.md`'s next pass.
- **Leaving alone with a balance** (Slice 3; M2): the leaf kickoff's output has no payout, so a coinless member can be frozen in a fee spike if the host publishes the kickoff and stops (`spec/exit.md` open point 42).
- **The watch interval** (M4): from the first balance, something holding the member's penalty file must run at least once per watch interval (121 blocks on signet), far stricter than the designer's "once in the lifetime of the factory"; the release must say so (`spec/exit.md` open point 43).
- **The 1.0.0 build is a milestone** (item 12; since 2026-12-09 called the first milestone of 1.0): advanceless, one member per leaf, with the end-date payout. Liquidity sales (H1, open point 45), one timed layer at most (open point 46) and rotation make the full design; the phone question (M8) is the owner's.

[MILESTONE-ONLY] MT-38, Release names: "1.0.0" in older text is the first milestone; the rest of 1.0 follows in the owner's build order. Here: the 1.0.0 build's shape (advanceless, K = 1). Real 1.0: the full set of `docs/full-scope/README.md` 1.1, built in the owner's order ("Later slices" above). Designed: `docs/full-scope/README.md` 1.1.
