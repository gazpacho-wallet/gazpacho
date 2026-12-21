# Gazpacho wallet: plan

Updated 2026-11-12. This is the short plan. The reasoning and detail live in the documents listed at the end.

## Mission

Get SuperScalar into people's hands. Gazpacho is a professional proof-of-concept wallet and the flagship way into SuperScalar: one program that lets anyone join a channel factory or host one, with no Bitcoin node, no separate Lightning node and no modified node software required.

## What it is

- **Member and host in one program.** "Host" is what the SuperScalar design calls the LSP; "member" is its client.
- **Self-contained.** Its own small Lightning node for the factory channel, an ordinary on-chain wallet, and a chain view through public Electrum-style servers or the user's own node.
- **C throughout**, with a local web interface as the screens.
- **Signet first.** Mainnet code paths exist but are switched off in releases until the bar for real funds is met.
- **Quality first, no deadline.**

## Decisions in force

| Area | Decision |
|---|---|
| Source | SuperScalar's low-level files imported unchanged as a pinned copy; everything above them written new |
| Structure | A core library with no outside access (events in, actions out), ports for storage, chain and network, thin programs on top |
| Tree | The first milestone's trees are advanceless: every interior level fixed, no timed levels (owner decision 9, 2026-11-12). Timed levels and layer updates come later in 1.0, in the receiving-room phase with liquidity sales ("Build order" below). Extending a factory always means rotation. Pseudo-Spilman leaves, one member per leaf. JIT channels off |
| Funding | One funder per factory, the host, who signs funding only after the whole tree is signed. Members start at zero. Funding is automatic and on by default: once H1 passes, the host broadcasts without asking; consent is at opening the lobby and at the start. Before real money it becomes a setting that still defaults to automatic (owner decision 16a, 2026-11-13). A stuck funding is bumped by a child on its change (today), or on a planned host-keyed speed-up anchor, never replaced, since the tree is signed against its txid. The speed-up output is a host setting only: not in the terms, not sent to members, not checked by them. The funding stays version 2 (owner, 2026-11-26, decision 17c; `SLICES.md`, "A stuck funding") |
| Lobbies per wallet | Several at once from Slice 1; every lobby record carries a lobby field (owner decision 16b) |
| Member signing | Modes selectable by members and hosts: A automatic; B passphrase when the lobby fills; C keys unlocked once at join for that factory only, then wiped (the default, owner confirmed); D watchtower services, after 1.0, variants D1 to D4, where third-party keyed D4 is custody and never a default. "Not unlocked" counts as not answering the ready check (owner decision 16d) |
| Host accountability | The first milestone: signed seat receipts, the signer-choice rule in the outer terms, signed removals with a reason, signed lobby-wide counts without identities (owner decision 16c) |
| Privacy | Slice 1: a generic user agent, an explicit chain proxy, no addresses in logs. The first milestone: one Tor setting (`socks5h` only, no silent clearnet fallback), onion-service hosts, the chain server over Tor or your own node, block-based chain lookups. Later: built-in Tor (owner decision 16g). Compact block filters move earlier: before mainnet, as the default private light mode (owner, 2026-11-26; row "Chain sources") |
| Idle lock | The wallet locks itself after N minutes without use. N is a setting. The lock wipes keys from memory as the manual lock of #54 does. It goes in the slice right after Slice 1 (owner, 2026-11-26: "right after, get it on the roadmap for the next slice"). Then, to cut key exposure further: keys unlocked for one lobby only, before Slice 2; a separate signer process, before 1.0.0 [1.0.0 then meant the first release; see `ROADMAP-1.0.md` 6.1] (`SLICES.md`, "Key exposure") |
| Chain sources | All the options covered (owner, 2026-11-26: "we need all the options covered"), in this order: Electrum-protocol servers (Fulcrum, ElectrumX, electrs); the person's own Bitcoin node over RPC, pruned nodes included; compact block filters (BIP 157/158) as the default private light mode before mainnet. Today's comparison of two Esplora operators stays. Trust and privacy of each: `SLICES.md`, "Chain sources" |
| Messages | Lightning's own wire language; factory messages inside one custom odd message type (52791), which is the specification; bLIP-56 through an adapter |
| Channel | Lightning's standard taproot channel format; the old format archived and recoverable |
| Safety | One member-side rule before every signature; save before send; signing secrets never stored; a restored backup never publishes |
| Forming a factory | A lobby: long gathering, short signing at a scheduled start; listed or unlisted, open or by invitation; member conditions locked in; no voting; host removal and personal block lists; four rule profiles |
| Changing the rules later | A public proposal process modelled on BIPs and bLIPs |
| Host's link to Lightning | An adapter to a regular node: LND first, then Core Lightning, then others. Later the built-in node does it alone |
| Away protection | About two weeks to open the app; the watch engine can also run as a separate process |
| Reminders | The core knows every date by which the user must act |
| Finding hosts | Discovery over Lightning first: one feature bit, direct queries, signed beacons and opt-in store nodes; Nostr as an optional annex, where listings need a coin or channel anchor (`spec/discovery.md`). Live state, joining and signing stay direct. Slice 1 uses none of it: the member is given the host's address |
| Seats | Free in the first milestone, protected by invitation-only lobbies, host removal before the start, standby seats and the signing time budget. Next a proof of control of a coin or channel for public lobbies, with a share of newcomer seats that need none. Later the host chooses per lobby in its terms (owner decision 10) |
| Protocol id | `factory_protocol_id` = SHA-256 of `SuperScalar/1`, shared with the SuperScalar projects (owner decision 8) |
| Not in the first milestone | Swap-in and swap-out, members adding their own coins, several hosts per factory. (The watching service, once listed here, ships before Slice 2 as the key-less tower.) What 1.0 adds: `ROADMAP-1.0.md` |
| Old projects | Soup wallet is mothballed and kept for reference. The SuperScalar repo is maintained by another session |

## Milestones

| | Outcome | State |
|---|---|---|
| M0 | Reference code run end to end; foundations shown to separate; reference values recorded | Done |
| M0b | Foundations imported into this repo with a build and a reference test | Done |
| M1 | Core skeleton and simulator (merged 11 Nov; a follow-up, pull request 9, hardens restart and adds faults the engines need); signing round engine; a fixed-tree factory created in the simulator with funding signed last | In progress. The signing round engine is built on the build server but not yet in a pull request (`SLICE1-WORK.md`) |
| **Slice 1** | **Form a factory on signet:** lobby, signing, funding last, shown in the local web interface | After M1 |
| M2 | Channel engine on the standard taproot format; payment engine; invariants on | |
| **Slice 2** | **A payment** between two members through the host, on signet | After M2 |
| M3 | Exit, watch and schedule engines; crash and cheating runs pass | |
| **Slice 3** | **Leaving alone:** a member exits on signet with the host stopped | After M3 |
| M4 | Rotation into the next factory (the first milestone's trees are advanceless: fixed levels only). Timed levels and layer updates come in the receiving-room phase of 1.0, with liquidity sales | |
| M5 | Hardening of storage, transport and chain view; the Electrum-protocol backend (Fulcrum, ElectrumX, electrs); the person's own node over RPC, pruned included; a node of our own for controlled-chain tests | |
| M6 | First release candidate on signet: lobby listings, host service, LND adapter, full local web interface, our public host | Its done-when is the first milestone's (`ROADMAP-1.0.md` 1.1). Placed 2026-12-21 (`ROADMAP-1.0.md` 4.6): lobby listings = B9; the LND adapter = B7; the host service, the full local web interface and our public host, each a 0.9 item in step 2 |

Slices are defined in `SLICES.md`. Each pulls a thin, real version of the outer pieces forward so there is something to run early; the simulator stays the main safety net.

## After the release candidate

More node adapters and a browser of hosts; swap-in and swap-out; a watching service; the self-contained host.

**Towards a Lightning standard** (owner, 2026-11-12). The long-term aim is factories as a core part of Lightning. The path, as dual funding and splicing went: our own odd message type now (`spec/messages.md`); bLIP-56's even type through the adapter; a feature bit of our own; then a BOLT (`spec/PROTOCOL.md`). The designer's `channel_factory_identifier` TLV in `open_channel` (1242/1) belongs on this path: [OPTIONS] reserve its number in `spec/messages.md` now and build it after 1.0 (`ROADMAP-1.0.md` G13).

## Steps towards real funds

1. Remaining design fixes, including the SuperScalar requests marked "before real funds".
2. **Legal advice before anyone hosts on mainnet.** Whether running a host, or publishing host software, brings duties under money-transmission or similar law in the places it is used. Prosecutors in the Samourai case treated developers of non-custodial software as money transmitters. Gazpacho does not give legal advice; this step is advice from a lawyer, for the project and for hosts (`OPEN-QUESTIONS.md`).
3. An outside audit.
4. A capped beta.

## Releases

One name for the whole and one for today's milestone (`ROADMAP-1.0.md` 1): **1.0** is the whole of SuperScalar; today's scope is **the first milestone** (named by the owner 0.9 "Timeout tree"; never "1.1").

| Release | In it |
|---|---|
| 1.0, first milestone (older text: "1.0.0") | The milestones above except M4: M0 to M3, M5 and M6, that is, the slices of build-order steps 1 and 2 (payments, safe exits), without renewal (`ROADMAP-1.0.md` 1.1, its done-when). M4 (rotation) is renewal, step 3, and is part of 1.0 after the first milestone. One member per leaf. Fees (proposed, owner to confirm): per payment, and an optional joining fee from the first payment received. Payout to one wallet. No on-chain reserve. Host accountability: signed seat receipts, the signer-choice rule in the terms, signed removals, signed counts. Member signing modes A to C. Understudies: standby seats that answered the ready check are swapped in automatically, at the ready check for a no-show or mid-signing for a member who drops, as a new attempt with fresh nonces and every member's limits re-checked (owner decision 16e). One Tor setting, onion-service hosts, the chain server over Tor or your own node, block-based chain lookups (owner decision 16). Compact block filters (BIP 157/158) as the default private light mode, the two-Esplora comparison kept beside them (owner, 2026-11-26) |
| 1.0 | **The whole of SuperScalar** (owner, 2026-12-09 and 2026-12-17; the full list, its status and its order: `ROADMAP-1.0.md`). Everything in the row above, plus: renewal by rotation and laddering, **closing into the next factory** (in 1.0: the owner's build order of 2026-12-17, step 3, "rotation into the next factory"; `ROADMAP-1.0.md` F1); leaving early cooperatively; shared leaves (K > 1), built on solo leaves as their first stage (owner, 2026-12-17; the solo leaf taken, `docs/notes/solo-leaf.md` #295, its spec #309), with sales of receiving room under "limited coverage", each sale a new channel, so several channels per member; at most one replaceable (timed) leaf, the owner to decide (`ROADMAP-1.0.md`, D-roadmap-4); derived payout addresses per factory (`ROADMAP-1.0.md` F9, 4b); **many factories at once** (same or different hosts) shown as a stack, moving funds between channels and factories over Lightning, successor lobbies and standing invitations from hosts, move fees in the terms, and standing rules that roll a member's funds forward before a factory closes instead of settling on chain (`MULTI-FACTORY.md`, `full-scope/12-many-factories.md`); 64 members; payments to the wider Lightning network; finding hosts by direct query and Nostr; host notices and the host side of waking; the separate signer process; the release gate of `full-scope/11-release.md`. Channels opened on demand (JIT) are in 1.0: after renewal, one receiving-room phase builds JIT first, then shared leaves and sales; every wallet and host supports JIT and the wallet shows it, as a rare fallback (owner, 2026-12-17; `full-scope/13-receiving-room.md`; `ROADMAP-1.0.md`, D-roadmap-11). **Out of 1.0 (proposed, D-roadmap-6): splicing inside a factory.** The designer: "it is not safe to use internal splicing inside offchain mechanisms" (1143/16). Each sale opens a new channel instead (`DESIGN.md` 7) |
| After 1.0 | Payout to an outside or cold wallet. The reference's key-hand-over rotation (excluded until revisited at the rotation build, owner Q17 (a); `ROADMAP-1.0.md` 2.2). A host-run swap-out, the assisted account closure (after 1.0 by OD-11, with an outside swap service in 1.0; `SLICES.md`, "The spare"). A companion device for unattended moves. A phone client (`ROADMAP-1.0.md` 1, "After 1.0"; F4 builds only the host side in 1.0). The 127-member stage. Built-in Tor (for example Arti), automatic onion creation and DNS-name hosts (owner decision 16g). Accountability proofs published to Nostr from fresh keys after a lobby ends. PTLCs in place of HTLCs (proposed, `ROADMAP-1.0.md` G12). Mode D, watchtower services, as the fourth way to take part: D2 first, then D1 (opt-in, at least two services, built-in watcher stays on); D3 off by default; D4 never offered (decision 16h). Splicing an on-chain (JIT) channel (proposed, `13-receiving-room.md` 3.7, D-liqplan-9) |

[MILESTONE-ONLY] MT-39, Release names: "1.0.0" in older text is the first milestone; the rest of 1.0 follows in the owner's build order. Here: the first-milestone and 1.0 rows (restored 2026-12-21 from #294's text, which the merge 6b9f27d5 dropped) (and "the first milestone's trees are advanceless" in the Tree row and M4). Real 1.0: the full set of `docs/full-scope/README.md` 1.1, built in the owner's order ("What 1.0 is, and the build order" below). Designed: `docs/full-scope/README.md` 1.1.

### What 1.0 is, and the build order (owner, 2026-12-09 and 2026-12-17)

**1.0 is the whole of SuperScalar**: shared leaves with a real spare the host sells from, liquidity sales, renewal, and the rest of `full-scope/README.md` 1.1. Today's build is its **first milestone**. There is no "1.1": the features older documents put there are part of 1.0, and are placed by order and milestone, not by version. Where an older review or decision says "1.1", it is history, superseded by this.

The owner's build order (2026-12-17):

1. **Payments** (Slice 2).
2. **Safe exits** (Slice 3).
3. **Renewal**: rotation into the next factory (M4), with many factories and rolling forward (`MULTI-FACTORY.md`, `full-scope/12-many-factories.md`). [OPTIONS] D-planfix-4 (2026-12-21): the planner (9a) goes live here, its auto-renew rule first; live moves across factories and hosts (9b) need 4b and Slice 5, and `ROADMAP-1.0.md` 4.4 puts them in step 5. The owner confirms, or moves 9b into this step.
4. **The receiving-room phase** (`full-scope/13-receiving-room.md`): JIT channels first, as a rare fallback every wallet and host supports; then shared leaves (K > 1) and liquidity sales from the host's spare (`full-scope/02-liquidity-sales.md`), with at most one timed layer if needed (`full-scope/03-timed-levels.md`).

Solo leaves (one member per leaf, K = 1) are the first stage of 1.0, not a separate mode: shared leaves grow out of them.

Every feature of 1.0, with its status on `main`, its gate and its place in this order: `ROADMAP-1.0.md`.

## Work list

Items decided by the owner that are not yet tied to a milestone (`ux/decisions.md`).

| Item | Source |
|---|---|
| A "speed up a stuck transaction" action, using the pay-to-anchor outputs. Document the alternatives (fee tiers signed in advance, paying the fee from the member's own output, a paid helper) and prepare A/B samples for testers later | Decision 6, on-chain reserve |
| The dedication: About > Dedication, Credits, Licences; one line on the last first-run screen; one line under `gazpacho --version` | Decision 7 (proposed, owner to confirm) |
| The interface starts from layout concept H, with the critique's fixes and the owner's answers still to apply | Interface critique, 2026-11-12 |
| Core holds several factories per member from the first milestone (rotation needs two at once); lift Slice 1's one-lobby limit to the stack limits; generalise the safety rule's owed row to any move between the member's factories | `MULTI-FACTORY.md` 2, P1; owner 2026-11-12 |
| Write `move.md` (paying across, same host and other hosts) and `planner.md` (standing rules, budgets, logging); add safety checks G1 to G3; journal stack, rule and move records; local API stack, moves and rules calls | `MULTI-FACTORY.md` 2.5, 3, 5 |
| Terms draft 3: `internal_fee_base_msat`, `internal_fee_ppm`, `move_fee_sat` (even, ranges) and `successor_of` (even, fixed); an invitation message for standing invitations | `MULTI-FACTORY.md` 3.4, 6 |
| The first-milestone requirements so watchtowers are not blocked later: hardened per-lobby factory and channel keys on their own branch, no stored parent key; payout destination not the factory key, fixed before formation (E2); HTLC second-stage txids fixed in `channel.md`; no revocable or superseded data in watch data; status fields for more than one watcher; P2A anchors on everything a tower might publish | Decision 16h |
| A UI/UX review pass after the first milestone, to add the signing modes and the other settings gracefully | Decision 16f |
| Lift the one-lobby limit in `spec/local-api.md` (open point 9, `already_in_lobby`, `already_hosting`) and `MULTI-FACTORY.md`: several lobbies at once from Slice 1 | Decision 16b |
| Idle auto-lock: lock after N minutes without use, a setting, wiping keys as the manual lock does (#54). In the slice right after Slice 1 | Owner, 2026-11-26 |
| Keys unlocked for one lobby only (the rest stay sealed), before Slice 2; a separate signer process, before 1.0.0 [1.0.0 then meant the first release; see `ROADMAP-1.0.md` 6.1]. [2026-12-21: the first is balance-gate item B0-5 (`SLICE-2-PLAN.md` 0.1), placed at `ROADMAP-1.0.md` P-5; the second is B10, P-6 and gate (a)] | Owner, 2026-11-26 (follow-ons of the idle lock) |
| A stuck funding (decision 17c): coin selection that prefers leaving change; the host-keyed speed-up anchor (a small P2TR output only the host can spend; not a keyless P2A, which anyone could pin) when no change is possible (setting Auto, Always, Never; Auto turns it on near the relay floor, 0.1 to 1 sat/vB); "Never" (no change, no anchor) fully allowed, with a non-blocking warning when the rate is within a margin (for example 2×) of the higher of the relay floor and the servers' current mempool minimum; the chain port's "current minimum fee" read for it; the host's "Speed up" button with a preview (CPFP only); the waiting status for host and members, with amber and red; version 3 for fundings reconsidered before mainnet | Owner, 2026-11-26 |
| Chain sources, in order: Electrum-protocol servers; the person's own node over RPC, pruned included; compact block filters as the default light mode before mainnet. Each closes the host wallet's single-server scan gap (`THREAT-MODEL.md` 2.4 on `integration-slice1`, from #97) as `SLICES.md` says | Owner, 2026-11-26 |
| Measure on signet: route timelock totals for moves across hosts, funding burial times, and the lead times for "move by" and "give up by" | `MULTI-FACTORY.md` 4.1, MF6 |

## How work proceeds

1. **Specification**, written before code.
2. **Review of the specification** by an agent that did not write it.
3. **Build**, against `ENGINEERING-CHECKLIST.md`, including the builder's own mutation testing.
4. **Pull request**, kept small; automated checks must pass.
5. **Review of the code** by an agent that did not write it, which tries to break it.
6. **Fixes**, then a second review of what changed.
7. **Merge**, then the knowledge base and handbook are updated.

Work that does not depend on the server (specifications, research, reviews of text) runs alongside work that does (building and testing), so the critical path is never waiting for a document.

## How work is checked

- Every safety rule has a test, and a run with the rule removed that must fail.
- A simulator runs whole factories in one process with dropped messages, crashes at every save point and scripted cheating, checking the invariants after every step.
- The real programs run on regtest, then signet and testnet.
- Each engine gets an independent review before it is built on.

## Documents

| File | What it holds |
|---|---|
| `KNOWLEDGE-BASE.md` | Start here: glossary, facts, decisions in force, how sure we are of each claim |
| `ROADMAP-1.0.md` | 1.0 as the whole of SuperScalar: every feature with its status on `main`, what it needs, its gate and its place in the order |
| `DESIGN.md` | The design currently in force |
| `RECORD.md` | The dated record of findings, reviews and decisions |
| `design.html`, `gazpacho-overview.html` | Illustrated versions, with earlier versions under `history/` |
| `LOBBY.md`, `LOBBY-research.md` | The lobby design and the research behind it |
| `HOST-NODES.md` | Lightning nodes a host can link to, and how hard each is |
| `CHAIN-SERVERS.md` | Public chain servers found to answer, and how they are used |
| `TESTING.md` | What runs today, and the testing plan with the milestone of each item |
| `../spec/` | Specifications: the protocol map (`PROTOCOL.md`), the safe-to-sign rule, the signing round, messages, host terms, the journal, discovery; the transport is on branch `transport` |
| `SLICES.md` | The vertical slices: what each shows, needs, and when it is done |
| `SLICE1-WORK.md` | Slice 1's work table (piece, spec, branch, state) and merge order |
| `OPEN-QUESTIONS.md` | What is still undecided |
| `sips/` | How rules and features are proposed and decided |
| `AWAY.md` | Meeting a member's duties while they are away |
| `ASSESSMENT.md` | What existed at the start and what has to be built |
| `handoff/` | Notes sent to the SuperScalar repo session; `handoff/README.md` is the ledger of every request and its state |
| `reviews/` | Independent reviews; `reviews/README.md` is the ledger of every review round |
| `THREAT-MODEL.md` | Who can attack what, and which rule answers each attack |
