# Gazpacho design

The current design, consolidated. 2026-11-11; owner decisions of 11 and 12 Nov added 2026-11-12; contradictions found by the gap review corrected 2026-11-12; three stale statements corrected 2026-12-10 after the independent verification (section 18).

How it got here, with dates, findings and superseded ideas, is in `RECORD.md`. Where the two differ, this file is the one in force. The illustrated version is `design.html`.

**The first milestone is not the real 1.0.** Several measures below exist only because of today's build (the advanceless tree, one member per leaf, no sales, INTERIM trees, among others). Each is marked `[MILESTONE-ONLY]` where it is stated, with what replaces it in the real 1.0; the list is `MILESTONE-TEMPORARY.md`, the real 1.0's designs are in `full-scope/`.

## 1. What Gazpacho is

One program that lets a person join a SuperScalar channel factory as a **member** or run one as a **host**. It carries its own small Lightning node for factory channels and an ordinary on-chain wallet, and reads the chain through Electrum-style servers or the user's own node. It needs no modified node software. First releases are signet-only; the code for mainnet exists and is switched off.

## 2. Where the code comes from

- **Imported unchanged** from SuperScalar, pinned to a known version under `core/superscalar/`: tree building, group signing, timelock counter, ladder, transaction and script building, adaptor signatures, key derivation, recovery phrases, address and invoice encoding, fee helpers. 38 files. A manifest records each file's checksum, and a script refreshes the copy.
- **Written new:** everything above that. SuperScalar's host and member code is the reference for behaviour, not a source of code.
- **Not edited here:** a change to an imported file is requested from the SuperScalar repo. If it cannot wait it goes in a short, listed patch queue.
- **Reference results** recorded from real SuperScalar runs catch any drift when the import is updated.

## 3. Layers

| Layer | Contents | Source |
|---|---|---|
| L5 Programs | `gazpacho` command line, host service, local web interface | new |
| L4 Ports | storage, chain view, network, clock, randomness, host's Lightning node | new |
| L3 Node | sessions, journal, timers, on-chain wallet, host terms, member and host roles | new |
| L2 Engines | signing round, channel, payment, exit, watch, lifecycle, schedule | new |
| L1 Factory model | tree, timelocks, leaves, exits, ladder | imported |
| L0 Primitives | signatures, hashing, transactions, scripts, group signing | imported |

L0 to L3 are the **core**: portable C with no system calls. Everything is C except the screens of the local web interface.

The lobby, the signing round engine and the proof-of-fault scheme are written without dependence on the factory code so they can be split out as a coordination library.

## 4. The core contract

An **event** goes in and a list of **actions** comes out. The core never waits and never touches the outside world.

- Events: a message arrived, a timer fired, something happened on chain, the user asked for something, storage confirmed a save.
- Actions: save records as one atomic batch, send a message, broadcast a transaction, watch a script, set a timer, tell the user.
- **Save before send.** The program around the core carries out actions in order and sends nothing until the save before it is safely stored. Enforced in one place for every engine.
- **Storage is a journal.** Saves go to storage at once, in the order they were made, and become durable in that order. A send, broadcast or notification waits until every save made before it is durable. Confirmations arrive in order; one out of order is an error.
- **A save's identity is never reused.** Each is numbered by the runner with the program's start count and a sequence. A late confirmation from before a restart is ignored and can never release anything.
- **A refused step is fatal for that node.** If the runner cannot accept a step, the node's memory is ahead of what was saved, so the program stops the node and rebuilds it from storage. A storage failure does the same.
- **A node has a start step** that returns actions, so after a restart it can re-arm timers, watch again and resend what was saved but never sent.
- **A timer that times out a message comes after that message** in the list of actions, so a slow save cannot make a deadline pass before the request has left.
- Randomness and time are handed to the core, so a whole factory can be simulated repeatably.

## 5. Engines

| Engine | Job | Specification |
|---|---|---|
| Signing round | Every group signature: propose, nonces, partial signatures, combine. One engine for creation, leaf changes, layer updates, rotation and close | `spec/signing-round.md` |
| Channel | One update routine: save, sign, verify the other side's cancellation of the old state, save, release our own. Updates arriving mid-update are queued | To write |
| Payment | Invoices; incoming and outgoing payments; deadlines derived from exit time | To write |
| Exit | Plans leaving alone: which transactions, in what order, when each is valid, how fees are paid | To write |
| Watch | Knows every output that matters and the response if it is spent. Can run as a separate process | To write |
| Lifecycle | Lobby, creation, liquidity changes, rotation, close | `docs/LOBBY.md` for the lobby; rest to write |
| Schedule | Computes every date by which the user must act | To write |

## 6. Safety

The full definition is `spec/safety-rule.md`. In brief:

- **One rule before every signature:** sign only if, afterwards, the member can still leave alone, in time, with at least what they are owed, whatever everyone else does.
- A member's software signs only transactions it rebuilt itself, recognises its outputs by its own keys, and never helps create an output without already holding its signed exit from it.
- **The factory key always needs everyone's signature.** No threshold key.
- **Sign before fund:** the host signs funding only after the whole tree is signed and verified.
- **Every partial signature is verified** as it arrives.
- **Signing secrets are never stored.** An interrupted round is abandoned.
- **A restored backup never publishes its own channel state automatically.** It asks the host to prove the latest and waits for the host to close. If the host has not closed by its forcing date, publishing is offered as the person's own choice, with the risk stated (`spec/exit.md` 5.7). *Proposed change, under audit (`docs/reviews/deviation-audit-2026-11-18.md`): after a restore the wallet assumes every channel stale and asks for a close with a message that alone does not say it is behind; it does not ask the host to prove the latest, which would tell the host it is behind (`spec/exit.md` 6.7, CH-21).*
- **The end height pays the member; the binding deadline is the watch interval** (design 2, `spec/exit.md` 0 and 4.4). At the end height E, pre-signed lock-time payouts on every shared output pay each member at least its channel capacity and pay the host nothing; before E the host must move, close with or force out each member, at its own cost. What a member must not miss is the **watch interval**: every revoked host commitment stays a valid spend of the channel output before and after E, so the wallet, its locked watcher or a tower must run at least once every W − B − A − M blocks until the channel output is spent (`spec/exit.md` O-1). The host-only timeouts (the leaf's at E − 10·d, and a start 50 to 82 blocks before E at Slice 1's signet constants; `spec/exit.md` 4.5, `spec/safety-rule.md` C5) belong to the INTERIM import only, under which no member holds a balance (`spec/exit.md` 1.2). *Changed 2026-12-10 (independent verification, L2): this line described the INTERIM host timeouts as the exit deadline.*
- **A locked wallet keeps watching** (from Slice 3): a watcher publishes the member's tree path and answers old host states from already-signed transactions, but the last step, the member's own commitment, needs the passphrase by a stated `unlock_by` (`spec/exit.md` 5.6). Its files never hold a commitment of the member's own.
- **Exit fees** are built in from the host's side, with pay-to-anchor outputs so anyone can raise a fee. No on-chain reserve is required or recommended in the first milestone (owner decision 6); once shared leaves and sales come (the receiving-room phase of 1.0), a member above its coverage keeps a small on-chain coin (decision 5).
- **Away protection:** about two weeks to respond to an old state in the first milestone, the channel's revocation window (the design's figure, not measured; `spec/safety-rule.md` sections 7 and 8). Once sales come (the receiving-room phase of 1.0), a member above its coverage may have under a day.
- A new safety or joining rule is normally a reviewed change to the safe-to-sign module, proposed through a SIP.

[MILESTONE-ONLY] MT-33, No on-chain reserve; old-state window equal to the revocation window. Here: no on-chain reserve, and about two weeks to answer an old state. Real 1.0: a member above its coverage keeps a small on-chain coin (decision 5); under a timed layer such a member may have about a day (03). Designed: `docs/full-scope/02-liquidity-sales.md` 6.3; `docs/full-scope/03-timed-levels.md` 7.

## 7. The factory

- **The first milestone's trees are advanceless** (owner decision 9, 2026-11-12): every interior level is fixed, with no timed (Decker-Wattenhofer) levels. Timed levels and layer updates come later in 1.0, in the receiving-room phase, together with liquidity sales. Extending a factory's life always means rotation to a new funding output; refresh in place is never used. This replaces the earlier "full layered tree in the first release".
- One member per leaf (K = 1). The designer's pseudo-Spilman leaf shares the host's liquidity among several members; with one member it is a plain leaf, and the pseudo-Spilman form arrives with shared leaves and sales, in the receiving-room phase of 1.0 (`spec/exit.md` open point 45). *Changed 2026-12-10 (independent verification, N1): this line said "Pseudo-Spilman leaves, one member per leaf".* Payments never change the tree. In the first milestone nothing changes the tree after creation; liquidity changes arrive in the receiving-room phase of 1.0.
- One funder per factory: the host. Members start at zero and are paid in over Lightning.
- The tree's shape for each size is fixed by the host's terms; members are placed in an agreed order, host first.
- Shape rules, from the scale check: a level is at most 15 wide; a wide level is used only where every subtree under it has more members than the width; two-way trees are not used at size (27 days to exit at 512 members); each timed level adds 3 days to an exit, so in the first milestone every level is fixed. Small factories (4, 8, 32) have their own shapes.
- Payment deadlines are computed from the factory's exit time plus a margin; payments with less headroom are refused.
- A member's software exits automatically before expiry if nothing else has happened.
- At wind-down a member pays their balance into the next factory over Lightning, or co-signs a close that funds the next factory directly.
- Size: tens of members, the designer's scale. Today the program forms factories of at most 23 members (the signing engine's limits, `docs/notes/big-factory.md`); raising that is staged, 64 first. The code's bounds still differ (design 2's distribution transaction caps at 230, the tree builder at 256), and one stated maximum is an open point (`spec/exit.md` open points 16 and 47). Routine tests at smaller sizes. *Changed 2026-12-10 (independent verification, L2): this line said "Target size 512 members", which no bound in the code allows.*
- Not in the first release: JIT channels, swap-in and swap-out, members adding their own coins, several hosts per factory.
- **Shared leaves come with sales, in the receiving-room phase of 1.0** (agreed with SuperScalar, 11 Nov; placed in the owner's build order of 2026-12-17, `PLAN.md`). The first milestone has one member per leaf (K = 1): solo leaves are the first stage of 1.0, not a separate mode. After renewal, and after JIT channels as the rare fallback, shared leaves (K > 1) arrive with sales of receiving room under the design's "limited coverage": each member's coverage is fixed when the factory is built and shown beside the balance. Each sale spends only the host's spare liquidity and makes a **new channel** for the buyer; existing channels never move, so a member can hold several channels in one factory (`ux/decisions.md` 5).

- **The spare** (the designer's liquidity stock) in one place: what it is for, K = 1 against K > 1, spare rules 0 and 1, owner decision OD-16 (b) of 2026-12-13 (no host reserve by default, a member's opt-in reserve), and who pays in every way a member leaves: `docs/design-2026-12/SPARE-LIQUIDITY.md`.

[MILESTONE-ONLY] MT-31, Advanceless tree. Here: section 7's first two bullets (advanceless, K = 1) and its last (shared leaves "in the receiving-room phase of 1.0"). Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

[MILESTONE-ONLY] MT-32, Member cap of 23 (about 10 with payouts). Here: the 23-member limit of the size bullet above. Real 1.0: 64 members, 127 after signet measurements. Designed: `docs/full-scope/05-member-cap.md` 6.2.

## 8. Messages and channel format

- A Gazpacho connection is an ordinary Lightning peer connection that also carries factory messages.
- Lightning's encrypted transport with the host's key pinned; over TCP, and over WebSocket where needed.
- Lightning's message shape, session start and feature flags. No version numbers: unknown odd fields are skipped, unknown even ones refused.
- Lightning's standard channel messages, and a taproot channel for the channel inside a leaf that departs from Lightning's standard taproot format in two places (`spec/exit.md` 10.1): its funding output is the leaf's output, tweaked with the host's timeout leaf (CH-3), not a BIP 86 key; and the member's commitment pays a fee fixed in advance and carries an anchor a member without coins can use, preferably as a TRUC transaction with a member-keyed anchor (CH-2). The old SuperScalar channel format is archived and can be reinstated behind the channel engine's format interface.
- Factory messages travel inside one custom message type, with an envelope naming the protocol, the factory and the message kind.
- Large signing data is split across messages with a completion marker.
- A member's backup is held by the host using Lightning's peer-storage messages.
- Encoders and decoders are to be generated from tables in `spec/`, with test vectors and fuzzing. No generator exists yet: `tools/spec-vectors.py` only prints vectors, and the transport's code is written by hand.
- The message specification is `spec/messages.md`. **Our own odd envelope (type 52791) is the specification**; bLIP-56 is carried by an adapter, and signatures are always over our native bytes (owner's choice, 2026-11-12). It is offered to the SuperScalar repo as the shared format.
- **A layered standard** (`spec/PROTOCOL.md`): transport, envelope, group coordination (a separate library), SuperScalar operations, channels and discovery are separate layers, each with its formats, state machines, acceptance rules and test vectors (owner, 2026-11-12).

## 9. Storage and backup

- An append-only journal of typed records with periodic snapshots, encrypted at rest.
- The encrypted journal is also the backup: one copy with the host, one the user can export. *Proposed, under audit (`docs/reviews/deviation-audit-2026-11-18.md`): the host's copy is never the only copy of the channel penalty data (`spec/safety-rule.md` R8; `spec/exit.md` CH-19, CH-20, options A, B and C, pending the owner).*
- A restored copy is never used to publish a channel state.

## 10. Chain view

- Three choices: public Electrum-style servers (default), the user's own server, the user's own Bitcoin node.
- Gazpacho checks every confirmation against block headers and a Merkle proof, and counts confirmations along linked headers. On testnet and mainnet that makes an invented confirmation cost proof of work at the difficulty it claims (whether that difficulty is the one the network required is not checked). On signet, where blocks are signed and the signature is not checked, servers that collude can still invent one; what protects the user there is comparing servers of different operators. Detail in `notes/chain-port.md` section 6.
- A server can hide a transaction, so Gazpacho asks more than one. Hosts should use their own node.
- Default list: well-known public servers; one of ours is added around launch.

## 11. Forming a factory

Full detail in `docs/LOBBY.md`.

- A lobby, like a game server. **Start rule:** a target, a minimum and a deadline. Reaching the target starts at once; at the deadline it starts if the minimum is met, and otherwise quits or carries members over.
- Gathering is long; signing is short and automatic within each member's conditions.
- A member's conditions are locked in, and are checked against the real tree at signing.
- Listed or unlisted; open or by invitation (QR codes). A listing is one signed record, the same bytes on every path (`spec/discovery.md` draft 2): asked of the host over Lightning; announced by a small signed beacon relayed among factory-capable nodes and served by opt-in store nodes; and, optionally, on Nostr. One odd feature bit marks a factory-capable node; a host is whoever sends beacons. The signet demo wallet ships the bit, direct queries and Nostr; beacons and store nodes come next. Slice 1 uses none of these: the member is given the host's address directly (`SLICES.md`). Which release the demo wallet is remains open (`OPEN-QUESTIONS.md`).
- No voting. The host removes people; each member has a personal block list; history is kept locally.
- Host switches for names, chat and rule-change requests. Optional self-identification. Identity is new per lobby by default.
- Four rule profiles: Safety, Standard, Starter, Circle.
- Listings carry fixed terms, ranges, size and start time. Live details come from the host.
- **Terms** (owner decision 1, `spec/terms.md`): a lobby's outer rules are fixed when it opens; adjustable terms move only inside signed ranges; values freeze at the ready check; the outer rules' digest is the rules fingerprint and the lobby's identity. Changing an outer rule makes a new lobby.
- **Several lobbies at once** per wallet from Slice 1 (owner decision 16b).
- **Member signing modes** (owner decision 16d): A signs automatically; B asks for the passphrase when the lobby fills; C unlocks that lobby's keys once at join, signs only that factory within the approved terms, then wipes them (the default, owner confirmed; members and hosts can still choose A or B); D, watchtower services, is the fourth way to take part, after 1.0: D1 passive third party with no keys, D2 passive run yourself, D3 a keyed home node run yourself, D4 keyed third party, which is custody and is never offered, since today's Bitcoin cannot restrict a key to one destination. The built-in locked watcher stays in the first milestone. The first-milestone meets six requirements so D is not blocked later (`ux/decisions.md` 16h). In B and C, "not unlocked" counts as not answering the ready check. The ready check closes as soon as every seat has answered.
- **Understudies** in the first milestone (owner decision 16e): standby seats that answered the ready check replace a no-show, or a member who drops mid-signing. A mid-signing swap is a new attempt with fresh nonces from everyone, and every member's limits are re-checked against the new set.

## 12. The host

- Runs Gazpacho continuously, with its own Bitcoin node recommended.
- Links its factory to the rest of Lightning through a regular node, by an adapter with four operations: pay an invoice; create an invoice whose secret the node does not know and hold the payment; settle it; cancel it. LND first, then Core Lightning, then others. See `docs/HOST-NODES.md`.
- Later the built-in node holds ordinary channels itself and no separate node is needed.
- Publishes signed, versioned terms. May publish its funded factories as a track record.
- **Fees in 1.0.0** (proposed after the owner's direction, decision 2; owner to confirm): a per-payment fee (a base amount plus a proportion), and an optional joining fee taken from the first payment received. The fee for extra receiving room comes with the receiving-room phase of 1.0. A host cannot take any charge the member has not signed.
- **Funding is automatic** (owner decision 16a): once H1 passes, the host broadcasts the funding transaction without asking. Consent is given at opening the lobby and at the start.
- **Accountability in the first milestone** (owner decision 16c): signed seat receipts; the signer-choice rule in the outer terms; removals always signed, with a reason; signed lobby-wide counts, including seats it removed, with no identities.

## 13. The user's side

- **No role question** (owner decision 4): everyone can be member and host. The app never asks "member or host?"; hosting is always visible, with a calm starting page until the person hosts something.
- **Where coins go** (owner decision 6): the first milestone pays out to one wallet; later in 1.0, derived addresses of the same wallet per factory; an outside or cold wallet comes later. A destination is fixed before the factory forms, because pre-signed transactions fix it, and an outside address is proven before use. The tree builder must accept a destination per member (a request to SuperScalar, `handoff/2026-11-12-to-superscalar.md`, E2).
- **Screens:** a local web interface served by the C program on the local machine only, with sign-in by the wallet passphrase, which also decrypts the files (owner decisions 13 and 14; first run protected by a one-use start token the program opens itself), a session token kept out of cookies, and refusal of requests from other sites (`spec/local-api.md`). Slice 1 ships with it, and every Slice 1 action is done through it (owner decision 11). Keys and channel state never enter the browser, with one exception: the 24 words may be shown in it, and typed into it for the backup check and a restore, under fixed key-handling rules (owner decision 12, 2026-11-12, which replaces the earlier "never"): loopback only; shown at creation and on reveal after a fresh sign-in; never in URLs, logs, events, caches or page storage; no clipboard copy by default; cleared from the page after display; the check never says which position is wrong; attempt limits; the program wipes its copies after use (`spec/local-api.md` section 12.7).
- **Upgrades never pull the rug** (owner decision, 2026-12-18): the promise to users is written in `docs/guides/updates.md`, with its open question on security fixes; the design is `docs/design-2026-12/COMPATIBILITY.md` 5, Q3 and Q4.
- **Reminders:** countdowns in the app first. Other channels and ways to act while away are in `docs/AWAY.md`.

[MILESTONE-ONLY] MT-34, Payout to one wallet. Here: payout to one wallet. Real 1.0: derived addresses of the same wallet per factory (decision 6; in 1.0 since the owner's 2026-12-09 and 2026-12-17 decisions). Designed: not yet designed.

## 14. Changing the rules

SuperScalar Improvement Proposals, `docs/sips/`. Request in a set format, open discussion, ACK or NACK on record, then separate decisions on approval and on shipping.

## 15. Testing

`docs/TESTING.md`, in two parts. What runs today: reference values, wallet key vectors, the core and simulator tests with four invariants, sanitizer builds on GitHub. Planned: seven levels, a simulator that injects network faults, crashes and cheating, nine invariants checked after every step, and two tests for every safety rule.

## 16. Milestones

| | Outcome | State |
|---|---|---|
| M0 | Reference code run end to end | Done |
| M0b | Foundations imported with a test and automated checks | Done |
| M1 | Core skeleton, simulator and signing round engine; a fixed-tree factory in the simulator | In progress: core skeleton merged; follow-up in pull request 9; the signing round engine is built on the build server but not yet in a pull request (`SLICE1-WORK.md`) |
| Slice 1 | Form a factory on signet, shown in the local web interface | After M1 |
| M2 | Channel and payment engines | |
| Slice 2 | A payment on signet | After M2 |
| M3 | Exit, watch and schedule engines | |
| Slice 3 | A member leaves alone on signet | After M3 |
| M4 | Rotation; advanceless trees in the first milestone (timed levels and layer updates in the receiving-room phase of 1.0) | |
| M5 | Hardening of the outer pieces; Electrum backend; a node of our own for controlled-chain tests | |
| M6 | First release candidate on signet | |

[MILESTONE-ONLY] MT-35, Release names: "1.0.0" in older text is the first milestone; the rest of 1.0 follows in the owner's build order. Here: this table's "first milestone" in M4. Real 1.0: the full set of `docs/full-scope/README.md` 1.1, built in the owner's order (`docs/PLAN.md`, "What 1.0 is, and the build order"). Designed: `docs/full-scope/README.md` 1.1.

Slices are defined in `docs/SLICES.md`. **1.0 is the whole of SuperScalar** (owner, 2026-12-09 and 2026-12-17); every feature of it, with its status on `main`, its gate and its place in the order, is in `docs/ROADMAP-1.0.md`. This table's milestones build the first milestone, which the owner named 0.9 "Timeout tree" (`ROADMAP-1.0.md` 1).

## 17. Not designed yet

See `docs/OPEN-QUESTIONS.md` and the open points at the end of each specification.

## 18. Independent verification, 2026-12-09

An independent check of the full-scope feature list (`docs/reviews/verifyscope-2026-12-09.md`) found three stale statements here, corrected on 2026-12-10: the INTERIM host timeouts described as the exit deadline (L2, section 6), "pseudo-Spilman leaves" for one member per leaf (N1, section 7), and the 512-member target (L2, section 7). Its other findings that bear on this document:
- **The 1.0.0 build is a milestone, not full SuperScalar** (item 12): an advanceless, one-member-per-leaf tree with the end-date payout, without in-factory liquidity sales.
- **Sales, in the receiving-room phase of 1.0** (section 7's shared leaves) are blocked until the stock's host path is settled (H1, `spec/exit.md` open point 45), with at most one timed layer, and only with them (open point 46).
- **Phones** (M8): the designer's liveness model assumes phones woken by push; Gazpacho is desktop-first. An owner decision.
- **No key handover** (M1): the decision stands; the reasoning given for it was corrected in `spec/exit.md` 1.1 (open point 41).

[MILESTONE-ONLY] MT-36, No key handover. Here: "No key handover". Real 1.0: still excluded until revisited at the rotation build (owner Q17 (a), choice EL-C2), with the stateless leaf release (b') added beside cooperative signing. Designed: `docs/full-scope/01-early-leave.md` 4.3; `docs/full-scope/01-early-leave.md` 10.
