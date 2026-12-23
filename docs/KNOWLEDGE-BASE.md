# Gazpacho knowledge base

The single place to start. It gathers what has been learned and decided, says how sure we are of each thing, and points to the document that holds the detail. Updated 2026-11-12; sections 9 and 10 added 2026-12-17; section 9a added 2026-12-21. Update it whenever a decision is made or a fact is checked.

## 1. Where everything is

| Need | Document |
|---|---|
| The short plan and milestones | `PLAN.md` |
| The design currently in force | `DESIGN.md` |
| The dated record of findings, reviews and decisions | `RECORD.md` |
| What every piece of work must satisfy before review | `ENGINEERING-CHECKLIST.md` |
| What runs today, and the testing plan | `TESTING.md` |
| The vertical slices | `SLICES.md`; Slice 1's work table and merge order in `SLICE1-WORK.md` |
| Specifications: protocol map, safe-to-sign rule, signing round, messages, host terms, journal, discovery (transport on branch `transport`) | `../spec/`, starting at `PROTOCOL.md` |
| Threat model | `THREAT-MODEL.md` |
| Reviews, and the ledger of every review round | `reviews/README.md` |
| What is still undecided | `OPEN-QUESTIONS.md` |
| The spare (the host's liquidity stock in a leaf): what it is for, how it works, who pays on every path, OD-16 (b) | `design-2026-12/SPARE-LIQUIDITY.md` |
| End-date races: which outputs two parties can spend after the end date, what is at stake, and what each fee bid risks | Section 9 below |
| The small in-flight payment problem compared with plain Lightning: trimmed HTLCs, dust-exposure defaults, anchors, cycling, and what differs in Gazpacho | Section 9a below |
| The designer's sources, dated by era (Decker-Wattenhofer only, pseudo-Spilman, the inversion, the full write-up, the UX notes, later), the deep-dive podcast summarised, and what he says about a member with no on-chain coin | Section 10 below |
| How a factory forms | `LOBBY.md`, with research in `LOBBY-research.md` |
| Lightning nodes a host can link to | `HOST-NODES.md` |
| Public chain servers found to answer, and how they are used | `CHAIN-SERVERS.md` |
| What existed at the start | `ASSESSMENT.md` |
| Notes for the SuperScalar repo session, and the ledger of every request | `handoff/`, `handoff/README.md` |
| Illustrated pages (versioned) | `design.html`, `gazpacho-overview.html`, older versions in `history/` |
| Everything in one file | `handbook.html`: a list of contents when closed, the full text of every document when opened. Rebuild with `tools/build-handbook.py` after editing any document |
| Questionnaires put to the owner | `design-review-1.html`, `questions-2.html`, `questions-4-release.html` (answered: decisions 9 and 10), `questions-5-decisions.html` (decisions made for the owner, awaiting answers). Questions 3 is on branch `ux-concepts` |
| Owner decisions 1 to 10 | `ux/decisions.md` |
| Imported code and its manifest | `../core/superscalar/IMPORT.md` |
| How rules and features are proposed and decided (SIPs) | `sips/`, with a rule-request template and a worked example |
| Meeting a member's duties while they are away | `AWAY.md` |
| Deferred features | GitHub issues 1 (swap-in and swap-out), 2 (watching service), 3 (lobby deposit), 4 (reminders and acting while away) |

## 2. Words we use

| Word | Meaning |
|---|---|
| Factory | One on-chain output shared by a host and many members, from which each member gets a Lightning channel |
| Host | The party that funds a factory, co-signs everything in it and links it to the rest of Lightning. The SuperScalar papers call this the LSP |
| Member | Someone with a channel in a factory. The papers call this the client |
| Tree | The pre-signed transactions that divide the shared output down to each member's channel |
| Leaf | The last transaction on a member's branch, holding their channel and some of the host's spare liquidity |
| Layer | A level of the tree whose state can be replaced, using shrinking timelocks (Decker-Wattenhofer). Each adds about three days to an exit at mainnet settings |
| Pseudo-Spilman leaf | A leaf whose states are chained, each spending the last, so it needs no timelock |
| Host's spare liquidity (L-stock) | Funds on a leaf that the host can sell to a member as receiving capacity. In one-member leaves it is only the 799-sat minimum (spare rule 1; OD-16 (b), 2026-12-13). All of it in one place: `design-2026-12/SPARE-LIQUIDITY.md` |
| Exit | Leaving a factory. Cooperative: everyone signs one transaction. Alone (unilateral): the member publishes their branch |
| Rotation | Moving members from a factory near its end into a new one |
| Ladder | Running many factories with staggered end dates, a new one starting each day |
| Signing round | One group signature: propose, exchange nonces, exchange partial signatures, combine |
| Lobby | The waiting room where members gather before a factory is created |
| Terms | The rules a host publishes for a factory |
| Safety rule | The member-side check before every signature: "after this, can I still leave alone with at least what I am owed?" |
| Core | Gazpacho's library that decides everything and touches nothing outside itself |
| Port | A replaceable connection from the core to the outside: storage, chain view, network |
| Engine | One of the core's decision-makers: signing round, channel, payment, exit, watch, lifecycle, schedule |
| Held payment | An incoming Lightning payment a node accepts but does not settle until told to |
| SIP | SuperScalar Improvement Proposal: the written request, discussion and decision record for a rule or feature. Categories: Rule, Protocol, Process, Informational |
| Target, minimum, deadline | A lobby's start rule: start at once at the target; at the deadline start if the minimum is met, otherwise cancel |
| Never say | "Staking". Say hosting, providing liquidity, fees |

## 3. How SuperScalar is meant to work

From ZmnSCPxj's posts on Delving Bitcoin (topics 1143 and 1242) as read in earlier research. Not re-read today. Every designer source, dated and re-read first-hand on 2026-12-17, with the Bitcoin Optech deep-dive podcast, is in section 10.

- One host and many members share one on-chain output that needs everyone's signature.
- The host funds everything. Members start at zero and are paid in over Lightning.
- A tree of pre-signed transactions gives each member an exit that needs nobody's help.
- Upper layers can be re-signed to move the host's spare liquidity between members. Leaves near the bottom need only a few members online to change.
- When a factory expires, members are meant to receive everything and the host nothing ("inversion of the timeout default"), which makes keeping the service running the host's financial duty. That applies to what the host has not resolved by then: an on-time host closes, rotates or forces members out before the end date and keeps its money. After the end date a late host's transactions and the members' payouts are both valid on the same outputs. The designer signs both on purpose; the race is his penalty on a late host, not a contest over a member's balance (section 9, checked first-hand 2026-12-17).
- Factories last about 30 days plus about 3 days of winding down. A new one starts daily. Members move to a new factory by paying across over Lightning.
- A payment's final deadline must be at least the tree's total exit delay plus a margin.
- Arity 2 is suggested near the leaves, wider higher up, and fixed (stateless) near the root.
- Pseudo-Spilman leaves were designed for several members per leaf sharing the host's liquidity. The reference code builds that shape too (corrected 2026-11-11): `factory_set_ps_subfactory_arity(K)` gives K members per sub-factory sharing the spare liquidity and K sub-factories per leaf (K² members), and `factory_subfactory_chain_advance_unsigned` sells liquidity by extending the chain, with a penalty for a stale chain. Both are in Gazpacho's import (`core/superscalar/src/factory.c:1059`, `:2971`). The default is K = 1, and the SuperScalar programs switch sales and advances off for now (#478, #481). Known divergence (corrected again 2026-11-11 by the SuperScalar shared-leaf study, and confirmed in our copy at `factory.c` around line 3007): every sale, the first included, spends all K+1 outputs of the previous step and grows the buyer's existing channel, so every channel on that sub-factory moves. The designer's shape, planned upstream for a later release (Gazpacho builds it in 1.0's receiving-room phase), is one input (the spare liquidity) and two outputs: a new channel for the buyer and the remaining stock. Channels then never move, and a member can hold several channels. Also found by the study, all to fix before shared leaves: the stale-chain penalty probably fires on honest exits; the exit-time check ignores K; the member-to-leaf mapping is wrong for K = 3 at 64 to 512 members; no second-spend guard on the shared stock; a host "funding reorged" message resets sale state without the member checking the chain. The orchestration around it (`lsp_subfactory_chain_advance`) is program code Gazpacho does not import.

## 4. What the reference code does today

Tested or read; see `RECORD.md` sections 16 and 18 and the hand-off note.

| Fact | How we know |
|---|---|
| Creation, payments and cooperative close work for 4 members on regtest | Run on 2026-11-11 |
| It has run 127 members on signet | The project's own published record; not re-run by us |
| A member cannot complete an exit alone on main: the channel transaction's fee is below the relay minimum. The SuperScalar session reports that its draft pull request 476 fixes this (the exit relays as a package with a fee-paying child) | Run on 2026-11-11; fix reported by the other session, not re-run by us |
| Factories above 16 members in the reference code use several users per leaf on an older leaf type. One-member pseudo-Spilman leaves under wide upper levels have not been shown to work at 64, 127 or 512 members | Reported by the SuperScalar session on 2026-11-11 from its own runs |
| The size figures in the shared headers (256 signers, 256 leaves, 512 tree transactions) are only defaults at the current import: the tree grows past them. One member per pseudo-Spilman leaf under wide upper levels builds, signs and verifies at 64, 127, 255, 512 and 1000 members, in one process with all keys | Built and run by us on 2026-11-11; under independent review |
| Exit delay is 432 blocks (3 days) per timed level on a member's path; the leaf adds none. At 512 members: 3,888 blocks with two-way levels, 1,296 with two 16-way levels, 432 with those two levels fixed | Same run |
| Limits that remain in the shared code: a level is at most 16 wide (15 if the node keeps its fee anchor); at most 8 levels; at most 8 timed layers; a pre-made nonce pool of 256 | Same run |
| The shared code silently turns a small subtree under a wide level into one multi-member leaf, so small factories need different shapes from large ones | Same run |
| The host funds before the tree is signed | Read in the code by the earlier session |
| Only the funding output pays members at expiry; every tree node still has a host-only timeout branch | Read in the code by the earlier session |
| Payment deadlines are fixed at 80, 40 and 18 blocks, far shorter than an exit | Read in the code by the earlier session |
| About 100 message types, in a private format | Read on 2026-11-11 |
| 16 low-level files build and run alone and reproduce real transaction IDs | Built and tested on 2026-11-11 |
| Member order in the tree can depend on the C library's sort | Read on 2026-11-11 |
| Individual partial signatures are never verified | Read on 2026-11-11 |
| Randomness is read directly from the operating system, including for signing nonces | Read on 2026-11-11 |
| The earlier session found and fixed several ways for a host to take members' funds (close paying only the host, liquidity change emptying a balance, and others) | That session's work; fixes are being merged there |

## 5. Decisions in force

Newest first within each area. The date is when the owner decided.

### Product
- **Build order and names** (owner, 2026-12-17): payments, safe exits, renewal, then receiving room, then shared leaves and liquidity sales. In the receiving-room phase on-chain JIT channels come first; every wallet and host supports them and the wallet shows them, but they stay a rare fallback that only adds receiving room; a JIT channel does nothing for a stuck exit step or payout (that is the job of `guides/get-unstuck.md`). Shared-leaf balances are meant to replace them. The first milestone is **0.9 "Timeout tree"**; **1.0 is the whole of SuperScalar**; there is no "1.1" (`ROADMAP-1.0.md` 0, 1 and 4).
- Gazpacho is both host and member software, self-contained, C, signet first, quality before dates. (11 Nov)
- Soup wallet is mothballed, kept for reference. The SuperScalar repo is maintained by another session. (11 Nov)
- Home is `github.com/gazpacho-wallet/gazpacho`, MIT, public since 11 Nov 2026.
- The screens are a local web interface served by the C program. No wallet-in-a-web-page. (11 Nov)
- No role question; everyone can host; hosting always visible. Fees in the first milestone (0.9) (proposed, owner to confirm): per payment, plus an optional joining fee from the first payment received. Payout to one wallet in the first milestone, derived per-factory addresses later in 1.0, outside wallet later. Receiving room (JIT channels first, a rare fallback), then shared leaves with sales, come later in 1.0, in its receiving-room phase after renewal (owner, 2026-12-17; there is no 1.1). Splicing: `ROADMAP-1.0.md` G2. Detail in `ux/decisions.md`, summary in `DESIGN.md` and `PLAN.md`. (11 Nov)
- Interface: layout concept H is the base, with the critique's fixes and the owner's answers still to apply. (12 Nov)

### Construction
- **First-milestone trees are advanceless** (owner, 2026-11-12, questions 4): every interior level fixed, no timed (Decker-Wattenhofer) levels; timed levels and layer updates arrive later in 1.0, with liquidity sales in its receiving-room phase. This replaces the earlier "full layered tree in the first release". First-milestone (0.9) seats are free (protected by invitation-only lobbies, host removal and standbys), then a proof of a coin or channel, then a per-lobby choice of options. Pseudo-Spilman leaves, one member per leaf. JIT channels off in 0.9. Target 512 members, tested at 128 or 256.
- One funder per factory: the host, who signs funding only after the whole tree is signed. Members start at zero.
- The factory key always needs everyone's signature. No threshold key.
- Lightning's standard taproot channel format for the channel; the old format archived and recoverable.
- Our own odd envelope (type 52791) is the message specification; bLIP-56 is an adapter; signatures are always over our native bytes (owner chose "option 3" after a comparison, 12 Nov; `spec/messages.md`). The 4-byte tag stays for Slice 1; the 32-byte protocol id is signed only together with renaming the tags, once the shared name is agreed with SuperScalar.
- The standard is layered: transport, envelope, group coordination (a separate library), SuperScalar operations, channels, discovery, each with formats, state machines, acceptance rules and vectors (12 Nov; `spec/PROTOCOL.md`).
- Long-term aim: factories as a core part of Lightning. Path: our odd type now, bLIP-56's even type via the adapter, our own feature bit, then a BOLT, as dual funding and splicing went (12 Nov; `PLAN.md`).
- Lightning's own wire language; factory messages inside one custom message type.
- Members adding their own coins, several hosts per factory, swap-in and swap-out: after the first release.

[MILESTONE-ONLY] MT-44, Advanceless tree. Here: "First-milestone trees are advanceless" in the construction list. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

### Safety
- One member-side rule before every signature. Save before send. Signing secrets never stored. A restored backup never publishes its own state.
- Exit fees are built in from the host's side, and tree transactions carry pay-to-anchor outputs so anyone can raise a fee. No on-chain reserve is required or recommended in the first milestone; only a member who chooses to leave alone pays fees (owner decision 6, 11 Nov). Once sales arrive (1.0's receiving-room phase), a member holding more than its coverage keeps a small on-chain coin (decision 5).
- About two weeks to respond to an old state in the first milestone: the channel's revocation window, set by the terms; the design's figure, not measured (`spec/safety-rule.md` section 7). It holds below a timed layer only if the channel engine keeps every old anchor current; once sales arrive, a member above its coverage may have under a day. The watch engine can also run as a separate process.
- New joining or safety rules are normally changes to the safe-to-sign code itself, which is kept as one small, tested module.

[MILESTONE-ONLY] MT-45, No on-chain reserve; old-state window equal to the revocation window. Here: no on-chain reserve and the two-week window of the two bullets above. Real 1.0: a member above its coverage keeps a small on-chain coin (decision 5); under a timed layer such a member may have about a day (03). Designed: `docs/full-scope/02-liquidity-sales.md` 6.3; `docs/full-scope/03-timed-levels.md` 7.

### Forming a factory
- A lobby like a game server, with member conditions that are locked in. Gathering is long; signing is short at a scheduled start; the host sets both timers.
- Newcomers with no funds are the main audience; each host sets their share of seats.
- A lobby is listed or unlisted, and open or by invitation (QR invitations).
- Names, chat and rule-change requests can each be switched off by the host. A member may attach a proven or free-text identity; identity is new per lobby by default.
- Listings carry fixed terms, ranges, size and start time; live details come from the host. Hosts may publish a track record.
- All four rule profiles ship: Safety, Standard, Starter, Circle. Deposits come in the release after the first.
- No voting and no vote-to-remove. The host removes people; each member has a personal block list; history is kept locally.
- Discovery over Lightning first, Nostr as an optional annex (12 Nov; `spec/discovery.md` draft 2): one odd feature bit, no host card; a host is whoever sends lobby beacons; beacons relayed among factory-capable nodes; opt-in store nodes serve listings; a pool request for catch-up and light clients. Proofs (anchors) are needed only on Nostr. The demo ships the bit, direct queries and Nostr; beacons and store nodes next. Live state, joining and signing stay direct.
- The lobby and signing coordination are written so they can become their own library.

### Hosts
- A host links to a regular Lightning node through an adapter: LND first, then Core Lightning, then others. Later the built-in node holds ordinary channels itself.

- Work proceeds in vertical slices on signet as soon as the engines they need are tested: form a factory, then a payment, then leaving alone. (11 Nov)

### Working method
- The owner handles outside review. This session's job is to bring the software to release candidates fit for review.
- New rules and features go through SIPs (SuperScalar Improvement Proposals), modelled on BIPs and bLIPs. Approval and shipping are separate; the record of ACKs and NACKs is kept.
- Review: several different AI models on every engine as it is built; outside human reviewers and red-teamers before real funds.
- Hand-off notes are local documents the owner points the other session to.
- Chain servers: well-known public ones first (checked list in `CHAIN-SERVERS.md`); our own around launch. No Bitcoin node of our own for now.
- Reminders: in-app countdowns first; Nostr, email and phone notifications later.
- Imported SuperScalar files are never edited here. Changes are requested from the SuperScalar repo.
- Every safety rule has a test and a run with the rule removed that must fail.
- Illustrated pages keep earlier versions behind a version switch.
- Claims are checked against primary sources where money depends on them, and marked when they are not.

## 6. How sure we are

### Checked today against a primary source or by running it
- Lightning's message format, type ranges, typed fields and the odd/even rule (the messaging specification).
- Peer-storage messages exist in the specification.
- Core Lightning's dual-funding code received security fixes in four releases from August to November 2026 (its release notes).
- LND has hold, settle and cancel for invoices built in (its interface definition).
- Everything in section 4 marked as run, built or read on 2026-11-11.

### From secondary sources only
- Lightning's taproot channel format was merged into the specification in 2026 and ships in LND and Eclair.
- LND is about 90% of public nodes; Core Lightning about 5%.
- Core Lightning holds payments through a community plugin.
- A WebSocket carrier for Lightning connections is not standardised.

### Our own reasoning, not yet reviewed
- The scheme for proving who broke a signing round.
- That a member adding coins to their own leaf leaves other members unaffected.
- That swap-in is safe under three conditions (confirmations first, on-chain timeout after the channel deadline, refund after timeout). The technique is long established; our statement of it was not re-checked against sources.
- Estimates of size and effort.

### Not yet known
- Whether Eclair, LDK-based nodes and Nostr Wallet Connect can hold payments open in a way we can use.
- The timelock and deadline numbers for the first milestone's advanceless trees, and later for the timed levels of 1.0's receiving-room phase.
- How members who are offline at rotation are reached.

## 7. Risks we are carrying

0. **The chosen leaf design is proven only for building and one-process signing.** One member per pseudo-Spilman leaf works at up to 1000 members in that test. Still untested at size: signing by separate parties, state changes, a member building its own copy, and anything on a chain. The SuperScalar session is running the whole-program test.
1. The channel update routine must be exactly right through crashes and reconnects.
2. Channel state cannot be rebuilt from a recovery phrase.
3. Members must be reachable at rotation and must watch the chain.
4. Deadlines, timelocks and factory lifetime must agree for every tree shape.
5. Public chain servers can hide a transaction.
6. The imported tree code still has open design issues upstream.
7. Gathering many people to sign at once, with people who join and never sign.
8. Privacy: a host sees all of its members' payments.
9. **Replacement cycling** (Antoine Riard's disclosure of 16 October 2023, which gives CVE-2023-40231 to CVE-2023-40234; those records are reserved, never published). An attacker evicts a deadline transaction's fee child, then double-spends the evicting transaction, every block until the deadline passes. Our defence: a fresh txid every block, a fee climb per payment across all its steps, starting at max(estimate, 0.11 sat/vB) and doubling per block lost (schedule C), with the budget split per step and each dated step held to its share; secret scanning; deadline margins; and a cap. A coin-holder's claim is protected against cycling up to about 390,000 sat (with a thin margin at that size), and against the keyless-anchor pin only from about 203,000 sat at d = 1, tested when the payment is accepted at `htlc_protect_rate` (10 sat/vB). Outside that range, and for any member without a coin, a claim counts toward `UNPROTECTED_MAX`. Griefing is cheap: it costs the attacker only about 0.3 to 0.4 times the fees it makes the honest party burn. Unattacked, a 4-step path costs about 126 sat. The risk is worst in an empty mempool at the 0.1 sat/vB floor and for a path started late. See `docs/THREAT-MODEL.md` 2.9 and `spec/exit.md` 5.4; for builders, `docs/ENGINEERING-CHECKLIST.md` items 35 to 37.
10. **Public chain servers stop answering.** On 2026-12-10 one stopped answering the build server mid-run (apparently a rate limit) and ended a signet run. Every network call retries, resumes and fails over (`docs/ENGINEERING-CHECKLIST.md` items 33 and 34).

## 8. Practical facts

- Builds and tests run on Gazpacho's own build server, in one folder. The server used earlier is left to the SuperScalar session.
- The project runs no Bitcoin node of its own for now. It uses public chain servers, on signet (`CHAIN-SERVERS.md`).
- Commits are authored as `8144225309 <8144225309@users.noreply.github.com>`.
- Automated checks run on GitHub for every push: a normal build and one with memory-error checkers.
- The owner's machine is sometimes short of memory; long-running local helpers may be stopped. Pages open from disk without them.
- Test transactions use a fee rate of 0.1 satoshi per virtual byte to preserve test coins (owner's instruction, 11 Nov). Anchor outputs for adding fees later are an accepted option. If a transaction at that rate does not spread, find out why before paying more.
- Nothing is posted publicly, and nothing public is started, without the owner's say.
- The build server allows each agent one SSH connection per 60 seconds. Long jobs (mutation runs, scale checks) are started detached and their results read later, not held open over a connection. (Found 12 Nov)

## 9. End-date races: who can spend what, and what is at stake

Added 2026-12-17 (job kbclean). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Checked first-hand against the designer's posts (`delvingbitcoin.org/raw/1143/26`, `/1143/16`, `/1242/1`, fetched 2026-12-17, cited as [S topic/post:line]) and against the exit engine on main (`core/exit/exit_engine.c`, `core/gazpacho/include/gazpacho/feecap.h`). Nothing here changes a rule; the rules are in `spec/exit.md` 3.1, 5.4, 6.4 and `spec/terms.md` 4.2a.

**The short version.**
- **Two valid spends of one output after the end date E are the designer's intent, not an accident.** Instead of the host's `L & CLTV` branch, "the signatories sign an `nLockTime`d transaction that sends the funds to the clients", so each such output has "***two*** transactions signed" [S 1143/26:11-14]. He applies the same to the channel itself: the timeout transaction competes with the host's commitment and so "forces the LSP to publish its commitment transaction before the end-of-lifetime" [S 1242/1:424-442].
- **The race is a penalty on a late host.** "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree" [S 1143/26:18]. He expects members to win it from their own outputs: "they can trivially fee-bump this alternate timeout transaction to any level" [S 1143/26:16]. A punctual host has finished before block E + 1 (`spec/exit.md` 4.4), and then nothing overlaps.
- **A member's balance b is safe whoever wins an end-date race**, before its own fees: the host's path ends in its current commitment, which pays b, and the payouts pay at least the capacity. What changes hands is the late host's penalty: the capacity less b, the spare, and the pre-signed fees saved [R; `spec/exit.md` 4.4 "Whom the end date deters"; `THREAT-MODEL-2.md` B-28].
- **Only two contests are over the member's own money**, and both are Lightning's own: a revoked host commitment (answered by the penalty within the watch interval) and an incoming payment's output on chain (the claim against the host's timeout, where replacement cycling applies).
- **The spare is the host's money in substance**, its liquidity stock [S 1242/1:173]. A member receives it only as part of a late host's penalty. Under spare rule 1 it is 799 sat, of which its payout pays 546 (`spec/terms.md` 4.2a); under rule 0, which the builder still uses until B0-3 is built, it copies the channel (100,253 sat in T1-4), which is what made its race worth fighting.

**The table.** T1-4 (4 members, `channel_sat` 100,000, depth 2, R = 0.1 sat/vB), spare rule 1 unless stated. "Bids against" says what a member's fee bid in that race can cost it, from the code on main.

| # | Output | Spend 1 (who, from when) | Spend 2 (who, from when) | Both valid when | At stake | Designer has it? | Member's bid on main | Bids against |
|---|---|---|---|---|---|---|---|---|
| O1 | Funding output | Root kickoff (anyone holding it, any time) | Distribution transaction (any member, block E + 1) | After E, nothing published | The members' surplus above their capacities: the host's penalty | Yes [S 1242/1:331-332, :351-384] | The distribution or payout package; its child at most the gain over the next payout down (`pay_gain`), a few hundred sat | The penalty only |
| O2 | A kickoff output into a child kickoff | Child kickoff (any time) | Its payout (block E + 1) | After E, the host stopped part way | The same | Yes on fixed levels, "at each transaction output of the tree" [S 1242/1:351]; no `L & CLTV` where a kickoff feeds a replaceable state [S 1242/1:692], and by our inference no payout there either [R]. The first milestone (0.9) has no replaceable states | As O1 | The penalty only |
| O3 | Leaf kickoff output (K = 1) | Leaf transaction (host or member, any time) | Kickoff payout (the member, block E + 1; OD-1 (a), `KICKOFF-PAYOUT.md`) | After E, the host published down to the leaf kickoff and stopped, or races late | 101,056 − b, the host's penalty: if the leaf transaction wins the member still gets at least b | His words: kickoff outputs "do not need the timeout branch `L & CLTV`", for two reasons [S 1242/1:692], a sentence kept from before the inversion (1143/1:331); the inverted combined tree is "left as an exercise" [S 1242/1:615-616]; a plain timeout tree has an `nLockTime`d alternative "at each transaction output" [S 1242/1:351]. He treats a host stopping above a leaf only as a theft attempt through an older state (1143/13:17-25, 2024-09-26), and a coinless client's inability to start an exit as covered by the inversion [S 1242/1:700-705]. Our inference [R]: :692's first reason does not hold for the first milestone's never-replaced leaf transaction; a pure stall there is a case he does not treat. Section 10.3; Q-KB-4 | Ceiling a quarter of the **whole** payout, 25,264 (`pay_vs_leaf`); the fee cap judges it against 101,056 − b (D-b012-14) | **The penalty, and in two cases the member's own balance:** with b known to the engine, only when b > 91,069 (the penalty is then below the 9,987-sat bid the fee cap allows), by at most the cap less the penalty; for 75,792 < b ≤ 91,069 a bid above the penalty is over the cap and the person is asked. With b unknown to the engine (after a start, until the channel tells it), when b > 75,792, up to 25,264, over the cap too. Q-KB-1 |
| O4 | Channel output | Host's current commitment (any time) | Channel payout (the member, block E + 1) | After E, the host forces late | 100,000 − b, the host's penalty: the commitment pays b | Yes [S 1242/1:424-442] | At most the gain, payout less b (`pay_gain`, K_CHAN); none while b is unknown | The penalty only (up to all of it, unasked over the cap: Q-KB-3) |
| O5 | The spare | Host alone, 144 blocks after the leaf transaction confirms | Spare payout (the member, block E + 1) | Only when the leaf transaction confirmed after E − 144: a late host | The spare: 546 (rule 1); 100,000 (rule 0) | Yes: the stock is `A&B&L or (L&CSV)` and a timeout transaction splits it among clients [S 1242/1:722-731, :802-816; 1242/1:615] | From the spare payout's own output, at most a tenth of it (`pay_stuck`; D-b012-26 to 28): 9,999 under rule 0, never under rule 1 (its cap, 54, is below the 351-sat floor of `pay_stuck`) | The spare only, never b. Q-KB-2 |
| O6 | Channel output, old state | A revoked host commitment (any time) | The member's penalty | Whenever the host cheats | **The member's own money** | Lightning itself | Pre-signed penalty rungs; live re-sign when unlocked (`spec/exit.md` 5.4 P1) | Its own money, by necessity |
| O7 | An incoming payment's output on chain | Member's claim with the secret | Host's timeout claim, after the payment's deadline | When a payment in flight goes on chain | **The member's own money** (the payment); replacement cycling | Lightning itself | Proposed only (#260, open): 25% of the stake, 90% once late (`spec/exit.md` 5.4) | Its own money, by necessity (Q-KB-5) |
| O8 | Every 240-sat P2A anchor | Anyone | Anyone | Always | No value; time (a pin delays) | Yes, the design relies on keyless anchors | The anchor-only child, or the own-output bump | Time only |

A cooperative close or a rotation before E needs everyone's signature, so it is never signed against anyone.

**Misreadings to avoid** (each corrected where it appeared, listed in the pull request that added this section):
- "The designer intends no two valid spends of one output." Wrong: see O1, O2, O4, O5. What he excludes, in his words, is the `L & CLTV` branch on a kickoff output that feeds a replaceable state [S 1242/1:692]; that the inverted end-date transaction is excluded there too is our inference [R] (section 10.3, point 8).
- "Fee wars over the member's own balance are inherent to the design." Wrong: end-date races are over the host's penalty; only O6 and O7 contest the member's money. One of our own rules can still spend the member's balance at O3 (Q-KB-1).
- "The spare is the member's money." Wrong: it is the host's stock; a member gets it only from a late host. Under rule 1 it is 546 sat at its payout.
- "The host has nothing to gain from stalling at the end date." Wrong: it keeps its penalty if its own transactions confirm first (`spec/exit.md` 5.5, corrected).
- "The member then claims at least its capacity" when the host races (`THREAT-MODEL-2.md` B-12, corrected): at least b; the capacity only if no host commitment confirms.
- "The designer accepts the coinless member's freeze at a kickoff output." Wrong (kbpodcast and kbsources, 2026-12-17): he names the coinless weakness and says the combination of his schemes "covers" it [S 1242/1:700-705]. He treats a host that confirms down to a leaf's parent only as a theft attempt, made unprofitable [S 1143/13:17-40]; a stall that gains the host nothing he does not discuss. Section 10.3.
- "Our gap exists because the first milestone dropped the poison and the burn." Wrong (kbsources, 2026-12-17): the first milestone (0.9) never replaces a state, so a poison has nothing to act on; the burn spends the stock below the leaf transaction and is gone from his own 1242/1, where the stock gets an end-date split, as our spare payout does. The gap came from no end-date spend on the leaf kickoff's output while the leaf transaction's value outputs need the host's key. Section 10.3.
- "A destitute client can have a competitor host pay for its exit." Overstated: a hedged aside about a timed-out HTLC [S 1143/27:5, 2024-10-09]; three weeks later he says a client cannot trustlessly pay anyone else for its exit (the deep dive, 2024-10-31). Section 10.3.

**Open questions for the owner (rule level; nothing changed here).**
- **Q-KB-1.** The kickoff payout's bid ceiling is a quarter of its whole value (`spec/exit.md` 6.4 step 2; `KICKOFF-PAYOUT.md` 4 (a)), not of the host's penalty (101,056 − b). It spends the member's own balance unasked in two cases. With b known to the engine: only for b > 91,069 (101,056 less the 9,987-sat bid the 10,000-sat fee cap leaves after the payout's 13-sat fee), and by at most 9,987 − (101,056 − b); for 75,792 < b ≤ 91,069 any bid above the penalty is over the cap and not below it, so the person is asked (FC-3). With b unknown to the engine (after a start, until the channel tells it): for b > 75,792, up to 25,264, over the cap too, since the fee cap then judges against the whole payout. (Corrected in review rev288a M1.) Bound it by the penalty (the owner page's A1 (a))?
- **Q-KB-2.** The spare's climbing bid (D-b012-26, -27, -28) spends up to 9,999 sat unasked to win a rule-0 spare and is inert under rule 1. Remove it once rule 1 is built (Decision C on the owner's page), or bound it by A1?
- **Q-KB-3.** At O4 (and O1, O2) the bid may reach the whole penalty, unasked over the fee cap while below it (FC-2): up to 69,999 sat to win a 70,000 penalty at b = 30,000, leaving the member about b. No member money is lost, but sats are burned for little. A share limit (A1)?
- **Q-KB-4.** Is the kickoff payout a deviation from the designer or his rule for a fixed leaf? `KICKOFF-PAYOUT.md` 2 and `INVERSION-PLACEMENT.md` 0 read it differently; the mechanics do not depend on it. (Restated by kbpodcast and kbsources, 2026-12-17, after every designer source was re-read first-hand; section 10.) **His words** settle neither reading: kickoff outputs get no `L & CLTV`, for two reasons [S 1242/1:692], in a sentence written before the inversion (1143/1:331, 2024-09-16) and kept in 1242/1; the inverted combined tree is "left as an exercise" [S 1242/1:615-616]; a plain timeout tree has an `nLockTime`d alternative "at each transaction output" [S 1242/1:351]; and the inversion "covers" the coinless client's inability to start an exit [S 1242/1:705]. A host stopping above a leaf he treats only as a theft attempt [S 1143/13:17-40]. **Our inference** [R]: :692's first reason does not apply to the first milestone's never-replaced leaf transaction, so on its fixed tree (a) fills a case he did not treat rather than overriding a choice he made; under a timed leaf a plain payout there is unsafe (`INVERSION-PLACEMENT.md` 5). Which tag the deviation record keeps is the owner's to decide; a neutral question the owner could put to him is in the pull request that added section 10.
- **Q-KB-5.** #260's 25% / 90% budget for payment claims is the one deliberate bid against the member's own money (Decision D on the owner's page).

## 9a. The same problem in plain Lightning

Added 2026-12-21 (job lncompare, owner request of 2026-12-21). Docs only; nothing here changes a rule, an amount or a check. It sets O7 above, and the small-payment floor of `design-2026-12/CLAIM-SAFETY.md` (merged #310), beside the same problem in an ordinary two-party Lightning channel. Every Lightning fact was read first-hand on 2026-12-21 in the source linked, on its default branch that day, and is marked **[P]**; **[P, from #310]** marks a fact taken from `CLAIM-SAFETY.md` 10 and not re-read here; **[M]** is measured from public block data in #310; **[R]** is our reasoning; **unverified** says so. Gazpacho items are marked by status: **in spec** (on main in `spec/`), **proposed, merged study** (#310, no spec text yet), or **proposed, open** (a pull request still open).

**The problem, in one line.** A receiver has released a payment's secret, and the peer never settles it off chain. The payment is then worth only what the receiver can claim on chain before the peer's timeout claim becomes valid, less the claim's fee. Small payments are where the fee can exceed the value. Lightning has this problem too; it is not an artefact of factories.

**In plain Lightning.**
- **The receiver must claim on chain before the expiry.** BOLT 2 asks a fulfilling node to "estimate a fulfillment deadline" and, if a fulfilled HTLC is still on a commitment past it, to "fail the channel"; its worked deadline is `2R+G+S` blocks before `cltv_expiry`, of which it says "18 blocks is reasonable" [P: [BOLT 2, `cltv_expiry_delta` Selection](https://github.com/lightning/bolts/blob/master/02-peer-protocol.md)]. On chain, a forwarding node that holds the preimage of a received HTLC, and has committed to the matching outgoing HTLC, "MUST *resolve* the output by spending it, using the HTLC-success transaction" on its own commitment, or "to a convenient address" on the peer's [P: [BOLT 5](https://github.com/lightning/bolts/blob/master/05-onchain.md), "HTLC Output Handling"]. BOLT 5 states no such MUST for a final recipient; that it must claim the same way to be paid is our reading [R], and BOLT 2's fulfillment deadline above is the rule that applies to it. Once the HTLC has expired, the offerer's timeout is valid too and the two race [P: BOLT 5, "it is the responsibility of the recipient to spend it before this occurs"].
- **The claim pays its own fee.** On the peer's commitment the claim's fee comes from the HTLC itself. With anchors, the HTLC-success transaction on the receiver's own commitment has fee "MUST be 0" and is signed `SIGHASH_SINGLE|SIGHASH_ANYONECANPAY`, so it "MUST be combined with other inputs to arrive at a reasonable fee" [P: [BOLT 3](https://github.com/lightning/bolts/blob/master/03-transactions.md), "Fee Calculation"; BOLT 5, "Generation of HTLC Transactions"]. **When the fee the market asks before the deadline exceeds the HTLC, claiming is a loss and the peer's timeout wins** [R]. Implementations cap the claim's fee by the payment: up to the whole value (Core Lightning, Eclair) or half of it (LND's sweeper budget) [P, from #310].
- **Below the dust limit there is nothing to claim.** An HTLC under the trimming threshold gets no output: "the output MUST NOT be produced (thus the funds add to fees)" [P: BOLT 3, "Commitment Transaction Outputs", "Trimmed Outputs"]. BOLT 2 says such an HTLC "cannot be claimed on-chain, instead being turned into additional miner fees if either party unilaterally closes the channel" [P: BOLT 2, "Bounding exposure to trimmed in-flight HTLCs"]. A trimmed payment is never enforceable on chain; its only protection is a limit on how much of it a channel carries.

**How deployed implementations bound it.**

| Implementation | Setting | Default, as read | Source |
|---|---|---|---|
| BOLT 2 | `max_dust_htlc_exposure_msat`: a node "SHOULD fail this HTLC once it's committed" and "SHOULD NOT reveal a preimage for this HTLC" when it would raise the trimmed balance above the limit | "The exact value used is a matter of node policy" | [P: BOLT 2](https://github.com/lightning/bolts/blob/master/02-peer-protocol.md) |
| Core Lightning | `max-dust-htlc-exposure-msat` | 50,000,000 msat (50,000 sat), the same on mainnet and test networks; the man page states no default, the source does: "Max amount of dust allowed per channel (50ksat)" | [P: `lightningd/options.c`](https://github.com/ElementsProject/lightning/blob/master/lightningd/options.c); [man page](https://github.com/ElementsProject/lightning/blob/master/doc/lightningd-config.5.md) |
| Eclair | `on-chain-fees.feerate-tolerance.dust-tolerance.max-exposure-satoshis` (Eclair's name for BOLT 2's `max_dust_htlc_exposure_msat`) | 50,000 sat: "dust htlcs cannot be claimed on-chain and will instead go to miners if the channel is force-closed" | [P: `reference.conf`](https://github.com/ACINQ/eclair/blob/master/eclair-core/src/main/resources/reference.conf) |
| LND | `channel-max-fee-exposure`, which replaced `dust-threshold` in v0.19.0 ("The underlying functionality between those two options remain the same") | 500,000 sat of fees a commitment may carry, dust HTLCs included, per channel whatever its size | [P: `sample-lnd.conf`](https://github.com/lightningnetwork/lnd/blob/master/sample-lnd.conf); [release notes 0.19.0](https://github.com/lightningnetwork/lnd/blob/master/docs/release-notes/release-notes-0.19.0.md) |
| LDK | `ChannelConfig::max_dust_htlc_exposure` | `FeeRateMultiplier(10_000)`: 10,000 × the `MaximumFeeEstimate` rate in sat/kw, in msat. 2,530 sat at 1 sat/vB, 25,000 sat at 10 sat/vB [R, from the formula]; a fixed 250 sat/kw (2,500 sat) on zero-fee-commitment channels. The doc's 30 sat/vB example multiplies by 50,000, not 10,000, which we read as an error in that doc [R]. The doc also says this variant "is primarily intended for use with pre-anchor channels" | [P: `lightning/src/util/config.rs`](https://github.com/lightningdevkit/rust-lightning/blob/main/lightning/src/util/config.rs) |

- **Anchors let a holder of an on-chain coin raise the fee; a coinless wallet cannot.** The anchor output is "fixed at 330 sats" [P: BOLT 3, `to_local_anchor` and `to_remote_anchor` Output] and HTLC transactions are zero-fee (above), so bumping needs a coin. ldk-node keeps a per-channel on-chain reserve, `per_channel_reserve_sats` = 25,000, "to successfully spend the Anchor output and have the HTLC transactions confirmed", and warns that "this reserve amount might or might not suffice"; peers in `trusted_peers_no_reserve` are left to close for the wallet, which "is potentially insecure as the channel may not be closed if they refuse to do so" [P: [ldk-node `src/config.rs`](https://github.com/lightningdevkit/ldk-node/blob/main/src/config.rs)].
- **Pinning and replacement cycling still affect HTLCs.** Riard's disclosure (bitcoin-dev and lightning-dev, 16 October 2023) says the attack "immediately exposed lightning routing hops carrying HTLC traffic to loss of funds security risks, both legacy and anchor output channels", and lists mitigations in LDK v0.0.118, Eclair v0.9.0, LND v0.17.0-beta and Core Lightning v23.08.01 [P: [the post](https://gnusha.org/pi/bitcoindev/CALZpt+GdyfDotdhrrVkjTALg5DbxJyiS8ruO2S7Ggmi9Ra5B9g@mail.gmail.com/)]. LDK's notes for 0.0.118 add that "no mitigations which exist today are considered robust to prevent the class of attacks" [P: [release](https://github.com/lightningdevkit/rust-lightning/releases/tag/v0.0.118)]. On pinning, BIP 431 (TRUC) is motivated by it: "Pinning is consequential to contracting protocols in which untrusted parties construct and sign time-sensitive transactions" [P: [BIP 431](https://github.com/bitcoin/bips/blob/master/bip-0431.mediawiki)]. The specific mitigation lines in the LND, Eclair and Core Lightning release notes were **unverified** here (not found in LND's 0.17.1 or Eclair's 0.9.0 notes; Core Lightning's page did not load).
- **Mobile wallets rely on their LSP for small amounts.** Phoenix (lightning-kmp) pays its HTLC-success from the HTLC at the commitment rate, has no anchor of its own for CPFP, and its LSP sets the rate by `update_fee` [P, from #310]. That such wallets in practice depend on the LSP settling small payments off chain is our reading of those facts and of ldk-node's reserve above [R]; no wallet document saying so was found (**unverified**: Phoenix's FAQ did not load).

**What is different in Gazpacho.**

*Worse.*
- **The host picks the moment.** In Lightning the payer's expiry fixes the window. Here the claim's window opens when the host publishes its commitment, which it may do at any time up to the end date E, so a small payment faces the worst natural fee stretch of the factory's life, not of one window: 10,000 sat was exposed in 17% of 30-day lives in 2024 to 2026 and 37% since 2017 [M, `CLAIM-SAFETY.md` 4.2] (proposed, merged study).
- **The tree path must reach the chain first.** The host's commitment confirms only after its path down the factory tree, so the claim waits for more transactions than a plain channel's one commitment (`CLAIM-SAFETY.md` 1.4, 2).
- **A higher floor.** A Lightning receiver with a coin enforces any payment worth more than its claim at its own window's rate; Gazpacho counts every payment below p_min, 50,000 sat or more for a coinless member, as unprotected (`CLAIM-SAFETY.md` 4.6, 11) (proposed, merged study).
- **The host chooses the burn.** Because the host picks the moment, a withholding host can make any payment's claim pay at the worst 72-block stretch of the rest of the life, up to the whole payment less 330 sat: up to 19,380 sat in a 90th-percentile life of 2024 to 2026, and for a payment near p_min about 75% of it. The burn goes to miners, not the host, and costs the host more (`CLAIM-SAFETY.md` 4.3, 11 item 4a) (proposed, merged study). A Lightning receiver's claim can also spend up to the payment (Core Lightning, Eclair) or half of it (LND), but in a window the payer fixed.
- **A withholding host can hold the money for weeks.** It keeps the payment, and the whole channel balance, out of reach until it publishes its commitment, at the latest the end date E, plus the end-date hold if fees are above R: 15 days on average for a payment at a random time in a 30-day life. The money is delayed, not lost. A Lightning peer's force-close resolves in hours to days (`CLAIM-SAFETY.md` 1.6, 11 item 4) (proposed, merged study).
- **p_min can miss the life's floor.** p_min is set from the last 90 days at the factory's start; in about 2 to 3% of lives (1.6% over 2017 to 2026, 3.0% over 2024 to 2026) the life needs more, and a payment between p_min and that life's floor can be waited out (`CLAIM-SAFETY.md` 4.6, 11) (proposed, merged study).
- **Payers lock longer.** About 394 blocks on the last two hops, against 52 to 288 with today's wallets' defaults (`CLAIM-SAFETY.md` 9.6, option (b′)) (proposed, merged study).

*Better.*
- **No coin needed.** The member's claim pays its own fee from the payment and needs no child or added input, so a member without an on-chain coin can claim; a Lightning receiver with anchors needs a coin to pay the HTLC-success fee on its own commitment (`CLAIM-SAFETY.md` 0, 1.1, 11) (proposed, merged study).
- **Window D is parity, not an advantage.** The member co-signs the host's HTLC-timeout only with nSequence D (144 on real factories), so for D blocks after the host's commitment confirms only the member can spend the payment's output, and neither pinning nor replacement cycling can hold its claim back (`CLAIM-SAFETY.md` 1.1, 1.4). A Lightning receiver's preimage claim is likewise the only valid spend until the HTLC's expiry. D only restores that uncontested window, which the host's choice of moment would otherwise shorten; it gives nothing a Lightning receiver lacks (`CLAIM-SAFETY.md` 11) (proposed, merged study). The cost of buying blocks against it is in `CLAIM-SAFETY.md` 0.
- **The claim ladder.** At release the member signs a ladder of claims whose fee rises from 0.11 sat/vB up to the whole payment less 330 sat, each rung BIP 68-locked, held by at least two towers, so a sleeping member still claims (`CLAIM-SAFETY.md` 5.1, 6) (proposed, merged study). No deployed Lightning tower claims an incoming payment [P, from #310].

  > **Superseded in part by NO-REFUSALS (PR #359), 4.3a:** under the owner's package one counting tower's acknowledgement of blob and seal is enough to release; the second is sought, not awaited. What bounds a payment held by one tower only is the owner's open question in the critic triage (Q1); until it is answered "held by at least two towers" describes the merged study, not the package.

- **A tighter cap on counted payments.** `UNPROTECTED_MAX` is 1% of the channel and at most 10,000 sat, and trimmed payments and payments below `htlc_safe` count toward it (`spec/channel.md` 1.2 and 7.3 L6, in spec); counting every payment below p_min in it is C1 (`CLAIM-SAFETY.md` 4.5) (proposed, merged study). The Lightning limits it is compared with bound trimmed HTLCs only, not untrimmed ones that are uneconomic to claim: 50,000 sat of trimmed value in Core Lightning and Eclair, and in LND 500,000 sat of fees a commitment may carry, dust HTLCs included, not a dust value. One released, unsettled payment per channel at a time (C2, `CLAIM-SAFETY.md` 4.5) (proposed, merged study).

  > **Superseded in part by NO-REFUSALS (PR #359):** under the owner's no-refusals package the per-incident bound is one payment per channel, not 10,000; see NO-REFUSALS 2.5. Under the package a payment below p_min is no longer counted in `UNPROTECTED_MAX` or refused (C1 is replaced by E_rel, `NO-REFUSALS.md` 2.4). Per `NO-REFUSALS.md` 2.5 (#359, open), that one payment can be up to p_min − 1 below its protection level (49,999 if the owner picks D-norefuse-14 (b)), and up to about 141,993 sat in the floor's miss in any stretch since 2017 (`payment_max_sat` is 200,000), plus the member's own unprotected sends up to `UNPROTECTED_MAX`. Which bound is disclosed waits on the owner's answers in #359 (D-norefuse-14); the text below is kept as written for the merged rules.
  >
  > *Pending, the owner's answer (job spec359, 2026-12-23):* the per-incident figures in the specs are `spec/channel.md` NF-1, per channel and per state of LH-1's protection (270,436 protected, 368,876 with protection off, 118,876 to 218,874 with no tower; upper bounds by summation). They exceed both the 10,000 cap and A9's 49,999; which bound the product states is the owner's (the pull request's D-spec359-6, with ruling 6 and #359 Q3). Until the owner answers, the line above stands as written.

- **Detection and alerts.** The wallet sees a withheld revocation within seconds and says so (`CLAIM-SAFETY.md` 1.6); the detection package S1 to S21 of `CLAIM-WAYOUT.md` (#347, proposed, open).
- **Fee sources for a member without a coin.** Balance backing: locked balance raising the claim's top rate (#347 4.3, #355; proposed, open). Fee-paying towers through a P2A hook (#348; proposed, open).

**What this is, and what it is not.** Gazpacho is trustless: every protection a member relies on is enforced by its own wallet, its towers' broadcasts and the chain, never by the host. What also needs a tower's broadcast, or the member's device to run in time, is **tower- or device-dependent**: for an incoming payment, its claim ladder, disclosed, one released payment per channel (C2), whose size while only one tower holds it is open (Q1) (`CLAIM-SAFETY.md` 4.5, 6.4, 11 item 1) (proposed, merged study); for the balance, the penalty against a revoked host commitment, which a watcher or tower must broadcast in time and which C2 does not bound (`CLAIM-SAFETY.md` 11, first list; `spec/exit.md` CH-19). What is left for incoming payments is an economic floor, the same kind Lightning has for trimmed and uneconomic HTLCs, and only part of it is capped:
- **Capped:** payments below p_min (and trimmed payments, and payments below `htlc_safe`) are counted per payment toward `UNPROTECTED_MAX` (in spec for trimmed and below-`htlc_safe` payments; C1 for below p_min, proposed, merged study), so a member loses at most that budget to them (`CLAIM-SAFETY.md` 4.5, 11 item 2).

  > **Superseded in part by NO-REFUSALS (PR #359):** see the banner at "A tighter cap on counted payments" above; "loses at most that budget" describes the merged rules.

- **Not capped by `UNPROTECTED_MAX`:** above p_min, a withholding host can delay a payment and the whole balance up to E plus the end-date hold (`CLAIM-SAFETY.md` 1.6, 11 item 4); it can make the claim burn up to the payment less 330 sat, to miners and never to itself (`CLAIM-SAFETY.md` 4.3, 11 item 4a); and in about 2 to 3% of lives p_min misses the life's floor, so a payment between the two can be waited out (`CLAIM-SAFETY.md` 4.6, 11).

The join screen of #355 (proposed, open) shows the person where protection stops.

## 10. The designer's sources, dated

Added 2026-12-17 (jobs kbpodcast and kbsources). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Docs only; nothing here changes a rule, an amount or a check. Every source below was read in full, first-hand, on 2026-12-17.

**Marks and rules.**
- **[S]** marks the designer's own words: posts cited as topic/post:line of `delvingbitcoin.org/raw/<topic>/<post>` (first line = 1), podcasts by their section title. **[R]** marks our inference.
- **The later source wins** where two of his sources differ (`design-2026-12/SOURCES.md` 1). Dates below are **publication** dates: a post's timestamp, a podcast page's date. The deep-dive page does not state when it was recorded; its content (the inversion, and Dave Harding's "the later design, the pseudo-Spillman channels") places the recording after 2024-10-09 [R], and Optech's #327 recap of 2024-11-05 calls it "released last week".
- **The podcasts are designer sources** (he speaks), but spoken and informal; where a post is more precise on the same point, the post wins. Optech newsletters, superscalar.win and other wallets are evidence only. Posts by 8144225309 (1143/33, 1143/35, 1242/3, 2705/1) are not the designer.

### 10.1 The timeline

Eras: **DW** = Decker-Wattenhofer timeout trees, the end date defaulting to the host; **+PS** = pseudo-Spilman leaves added; **+INV** = the inversion of the timeout default added; **FULL** = the consolidated write-up; **UX** = his user-experience notes; **LATER** = after the design posts.

| Published | Source | What changed | Era |
|---|---|---|---|
| before 2024-09 (not public) | Described in 1143/29:5-7 | "The initial SuperScalar was lousy --- it was just laddered timeout trees, without the Decker-Wattenhofer", developed inside Block; he says he mused on laddered timeout trees on Twitter in the six months before | timeout trees only |
| 2024-09-16 | 1143/1 | First public design: laddered timeout-sig-trees with Decker-Wattenhofer layers, kickoff and state transactions alternating, an `L & CLTV` host branch on state outputs and the funding output; kickoff outputs get none (:331); a fixed "root timeout-sig-tree" allowed above the timed part (:456) | DW |
| 2024-09-16 to 09-30 | 1143/3, 5, 7, 9, 11, 12, 15 | Replies: come online once per factory life (3:7); the host bears most exit costs, so it is picky about clients (5:1); on-chain JIT channel as the fallback (7, 9); assisted exit by private key handover (12, 15) | DW |
| 2024-09-26 | 1143/13 | Every tree node pays a non-zero fee, "default-paid by the LSP" (:7-11); the attack where the host confirms down to the leaf's parent and a coinless client cannot bump the newest leaf (:17-25); the `<secret> \| L` revocation of old stock (:35-40) | DW |
| 2024-10-02 | 1143/16 | Wide leaves with a "not-really-Spilman" stock, chained not replaced; its state transaction 0-fee with P2A (:256-257); the **burn** transaction at the end date, against a host that does not bump the newest stock state (:251-291) | **+PS** |
| 2024-10-07 | 1143/21 | HTLC deadlines extended by the Decker-Wattenhofer delays; the tree's timeout = active + dying period + the maximum delay (:7-9); 0-fee commitments "not good" for coinless clients; asymmetric Poon-Dryja fee schemes (:17-27) | +PS |
| 2024-10-09 | 1143/26 | **The inversion:** instead of `L & CLTV` on state outputs, an `nLockTime`d transaction paying the clients their channels and splitting the stock evenly (:11-16); the host "***must***" exit and pay before the end date (:18) | **+INV** |
| 2024-10-09 | 1143/27 | Passive exit and HTLC timeouts; the "truly destitute client" aside (:5) | +INV |
| 2024-10-09, 10-14 | 1143/29, 31 | The design's history; Block claims no patent | +INV |
| 2024-10-31 | Bitcoin Optech, *SuperScalar Deep Dive Podcast* (<https://bitcoinops.org/en/podcast/2024/10/31/>) | No change of design; the inversion explained for no-coiners, its drawbacks conceded (10.2) | +PS +INV, before FULL |
| 2024-11-04 | 1242/1 | **The full write-up:** four ingredients; old-state **poisoning** (:149-269) in place of the 1143/13 secret; the inversion adopted "in actual implementations" with the combined shape "left as an exercise" (:614-616); the stock gets an end-date split to its clients and poisons (:799-850); **no burn** anywhere; the coinless weakness "covered" (:698-705) | **FULL** |
| 2024-11-11 to 12-02 | 1252/1, 3, 4 | Pluggable channel factories: protocol plumbing (openv1 TLV, splicing-like funding changes); 1252/4 links bLIP 56 | LATER (plumbing) |
| 2024-11-25 | 1242/2 | **UX notes**, "very rough", written "as of October->November 2024" (:3): account limit, deposit insurance, forced closure by timeout or by publication | **UX** |
| 2024-11-26 | Bitcoin Optech, *Newsletter #330 Recap Podcast* (<https://bitcoinops.org/en/podcast/2024/11/26/>) | Asked whether SuperScalar had changed since the deep dive: no; he is "not even sure that SuperScalar will work" and works on pluggable factories | LATER |
| 2025-11-11, 11-12 | 2098/1, 2 | Private key handover as a general building block; calls SuperScalar "theoretical" (2098/1:326) | LATER |
| 2026-02-13 | 1143/34 | Nobody is working on it, "not even myself"; suggests storing all revocation keys instead of shachain | LATER |
| 2026-07-27 | 2705/2 | Thanks; the next step is LSPs running it | LATER |

Optech newsletters #327 (2024-11-01), #330 (2024-11-22) and #419 (2026-08-21) summarise these posts and the implementation announcement; they add nothing of his.

**Fees across the eras** (the clearest case of the later source winning): 1143/13 gives every node a non-zero fee; 1143/16 makes its new state transaction 0-fee with P2A; the deep dive says the off-chain transactions are planned to pay zero fee with one P2A output; 1242/1 speaks of "putting a fee for the kickoff transaction that is reasonable for most times" (:701) and 1242/2 of P2A outputs on the tree nodes (:1094-1097). The latest reading is therefore a pre-signed fee reasonable most of the time **and** P2A, which is what our trees do (a pre-signed fee at R and one P2A output).

### 10.2 The deep-dive podcast (2024-10-31), in our words

- **The design.** Decker-Wattenhofer factories nested in a tree, so liquidity can move inside a small group near the leaves by waking few clients, and up a level by waking more. The end date lets the host periodically recover the funding output and change who is in the tree.
- **Liquidity.** A plain timeout tree cannot sell liquidity mid-life, and a host cannot afford a new tree every block, so liquidity moves off-chain first and an on-chain JIT channel is the fallback. (His fallback for receiving room only; Gazpacho keeps it rare, section 5.) The host promises a constant monthly fee and hedges fee spikes with on-chain feerate futures bought from miners. Asked why the host does not overload channels at the start, or rely on many hosts opening trees every block: that needs many hosts to coordinate; the aim is what one host can do alone. His first design was just laddered timeout trees.
- **No-coiner clients and the end-date default.** The worst case is a client that starts with no coins; the off-chain transactions are planned to pay zero fee with a P2A output, so such a client cannot pay for its exit. Hence the inversion: an `nLockTime`d transaction on the funding output pays each client its whole channel capacity whatever its balance (his example: 10 and 20 mBTC). With a reserve the clients require of the host, the host always has something to lose, so the onus of exit is on it; a client with nothing left can hand the host control of its share so the host need not publish; a client the host refuses to serve simply waits, and the host must publish the path to its channel.
- **The host's drawbacks.** A competitor posing as a client and doing nothing forces the host to pay to publish that leaf and its ancestors, so hosts must charge more or screen clients. He calls this "one of the drawbacks of this inversion of timeout default" and keeps it for the no-coiner's sake.
- **Fees, other ways.** Endogenous fees through many versions of the tree, each charging the exiting client, are possible but rejected: every client would store every path for every order of exits, and channels would have several funding outpoints. A client cannot trustlessly pay someone else to fee-bump its exit, because a host refusing all service also refuses to forward that payment. A small unencumbered client output does not help at the root, where every client would need one. P2A matters because one anchor serves any number of participants; without it he had shelved Decker-Wattenhofer and sidepools.
- **Tunable penalties.** Dave Harding proposes John Law's tunable-penalty protocol (unlimited states, no relative delays). He replies that before P2A it needed an output per client at the root, asks how a coinless client reaches its leaf, and agrees it would be better if it worked with timeout trees and the inversion.
- **HTLC delays.** The limited number of Decker-Wattenhofer states matters little (only liquidity moves use them; payments use Poon-Dryja). The real cost is the summed relative delays, maybe a week, which every payment to a client must allow for, plus a margin.
- **Waking clients and size.** Only the clients under the changed node must be online. Harding puts the practical limit, without consensus changes, at a few hundred clients per tree; he agrees.
- **Trust.** The protocol is asymmetric (a large host, small clients), but each client holds keys to the root and refuses to sign anything that loses it money. He contrasts Spark, clArk and BitVM bridges, which need a federation ("why not just use Liquid").
- **Ark.** Without covenants Ark needs everyone to sign each round, or trust; SuperScalar needs everyone only at creation. Ark could be degraded to k-of-n, but that is not trustless.
- **Protocol changes and the fallback.** No prototype exists. Nodes must accept a channel whose funding output changes: an openv1 TLV naming the factory protocol and instance, and messages close to splicing's. The JIT fallback leaves a client with two channels, so local multipath is needed for an HTLC that fits neither alone.
- **Not in the podcast:** kickoff transactions, poisoning, the burn, and a host that publishes part of the tree and stops.

### 10.3 What the designer says about a member with no on-chain coin

In date order. **[S]** is his; **[R]** is ours.

1. **2024-09-16, 1143/1 (DW).** [S] The end date defaults to the host (`L & CLTV`); clients must exit before it (:163-171). [R] Under this default a coinless client is at its worst: no word on it yet.
2. **2024-09-26, 1143/13 (DW).** [S] Every tree node pays a non-zero fee, "default-paid by the LSP", because 0-fee transactions "require exogenous funds" and the goal is to onboard people without a UTXO (:7-11). He then describes a host that confirms "tree nodes until the parent of the leaf containing the victim" while the client, "because it has no external funds, it cannot feebump the latest leaf node", so that an **older** leaf confirms (:17-25). His answer makes that theft unprofitable: the old stock is revocable by a revealed secret and clients burn it, giving the host an "incentive … to always assist in confirming the latest version" (:35-40). [R] This is the one place he treats a host stopping just above a leaf (in 1143/1's tree the leaf's parent is a kickoff). He treats it as a theft attempt; a stop that gains the host nothing, and the coinless client's wait during it, he does not treat.
3. **2024-10-02, 1143/16 (+PS).** [S] "If clients do not have an existing onchain UTXO … the clients will not be able to have the newer states confirmed" (:244-247), answered at once by the burn: a host that does not bump the newest stock state loses the stock at the end date (:276-286). [R] The burn spends the stock, an output below the leaf; it acts only once the leaf is on chain.
4. **2024-10-07, 1143/21.** [S] "If our base assumption is that clients do not afford their own UTXO … then 0-fee commitment transactions are not good for clients" (:19).
5. **2024-10-09, 1143/26 (+INV).** [S] The inversion: on state outputs an `nLockTime`d transaction pays the clients (:11-14); "the clients … can trivially fee-bump this alternate timeout transaction" (:16); the host "***must***" exit and pay or lose the funds (:18). [R] 1143/26 never mentions the burn. That the stock's split among clients takes the burn's place is visible only in 1242/1, which has no burn and gives the stock an end-date split (point 8).
6. **2024-10-09, 1143/27.** [S] A client forced out passively recovers its funds; "the client ***might*** still have onchain funds … (a truly destitute client might go to a competitor LSP, give them the signatures of the tree nodes, and let the competitor LSP punish the misbehaving LSP)" (:5). [R] A hedged aside about a host that sits on a timed-out HTLC; no payment is involved and the competitor acts for its own reasons. It is not offered as a guarantee.
7. **2024-10-31, deep dive.** [S, in our words] The no-coiner is the reason for the inversion; the client cannot trustlessly pay anyone else for its exit, since the host may refuse all service (10.2). [R] Later than 1143/27 and the stronger statement: no route for a coinless client to buy its exit from a third party is claimed. The two do not strictly contradict each other (1143/27 involves no payment), but the competitor route is not repeated anywhere later.
8. **2024-11-04, 1242/1 (FULL).** [S] "if we assume that clients will most likely not have an external UTXO … then clients have no practical ability to publish the latest state" (:155), hence the poison: once the host "sees the Decker-Wattenhofer kickoff transaction", it has "a strong incentive to ensure that the latest, unpoisoned state is confirmed" (:240). A client above the poison's fixed protection moves funds on-chain, "deposit insurance" (:244-266). If the kickoff is 0-fee with P2A and the host refuses service, a coinless client "has no practical way to force the LSP to begin the exit … This weakness is acknowledged, as adding the next ingredient removes this weakness" (:268-269). Under the inversion the host "is thus obligated to publish *and pay for* the unilateral exit of the client" (:392-393). With a pre-set kickoff fee "reasonable for most times", in a spike a coinless client "cannot initiate a unilateral exit"; the inversion "forces the LSP to publish tree nodes … before the end of its lifetime", kickoffs are tree nodes, so "the combination of both schemes covers that weakness" (:700-705). Kickoff outputs "do not need the timeout branch `L & CLTV`", for two reasons (:692); the sentence is 1143/1:331 kept word for word from before the inversion, and the inverted combined tree is "left as an exercise to the reader" (:615-616). [R] The weakness he covers is the client's inability to **start** an exit. That kickoff outputs also get no inverted end-date transaction is our reading (with 1143/26:11), not his words. After a host publishes a kickoff and stops, his push is the poison, which works only where an older state exists to poison.
9. **2024-11-25, 1242/2 (UX), his latest design text on this point.** [S] Under the inversion "the LSP has to lock in funds equal to *or greater than* the account limit … Provided the client does not ever upgrade its account limit (expected for most clients) then it does **not** need an external UTXO to pay for onchain fees on unilateral close" (:215-225), as long as the host keeps no "fractional reserve" (:226-257). Above that coverage the client needs an on-chain reserve (:250-253, :327-341). Forced closure "by timeout" is "really waiting for the LSP to perform forced account closure by publication" and takes 1-2 months (:1109-1131). A balance below the practical minimum is not recovered, "but neither will the LSP be able to retain your funds" (:673-676). [R] His route for a coinless client is to wait for the end date and let the host's loss force publication. A host that publishes part way and then stops at a kickoff output, losing nothing more at the end date, is not discussed.
10. **Later (2024-11-26 to 2026-07-27).** [S] Nothing new on coinless clients: no design change by 2024-11-26; 2098 is about key handover; 1143/34 says nobody, "not even myself", is working on it.

**What follows for Gazpacho 0.9 "Timeout tree"** [R].
- **The gap is not there because we dropped the poison and the burn.** 0.9 never replaces a state (no state transactions, K = 1, no sales), so a poison has nothing to act on (`MILESTONE-TEMPORARY.md` MT-05). The burn spends the stock below the leaf transaction, so it could not act above it; and the first milestone's spare payout at E already does what his latest design gives the stock, a split to the member at the end date.
- **The gap is there because** the leaf kickoff's output had no end-date spend (owner Q1, D2-13R) while the leaf transaction's value outputs need the host's key, so a coinless member could not pull it through a fee spike. OD-1 (a), the kickoff payout, closes it for K = 1.
- **For the real 1.0** (timed leaf, sales) a plain payout at E on the leaf kickoff's output is unsafe: it can be valid before the newest state can be (`INVERSION-PLACEMENT.md` 0 and 5; `REAL-PAYOUT.md`). That needs its own design; nothing here decides it.

### 10.4 Where we looked

- **Read in full:** every post by ZmnSCPxj in Delving topics 1143 (1, 3, 5, 7, 9, 11, 12, 13, 15, 16, 19, 21, 22, 25, 26, 27, 29, 31, 34; post 10 is not in the topic's raw text) and 1242 (1, 2); topics 1252 (his posts 1, 3, 4), 2098 (1, 2) and 2705 (his post 2); the Optech podcasts of 2024-10-31 and 2024-11-26; Optech newsletters #327, #330 and #419; bLIP 56 (the pluggable-factories spec he linked, plumbing only).
- **Checked and found nothing of his on this subject:** the Optech #327 recap (2024-11-05) and #334 year-in-review (2024-12-23) podcasts, where SuperScalar is discussed but he does not speak; web searches for other talks, interviews, slides and conference appearances; the bitcoindev and lightning-dev mailing lists (no SuperScalar post by him found); his GitHub accounts (no SuperScalar repository).
- **Not searched:** his Twitter posts, which he names as where he mused on laddered timeout trees (1143/29:7); they are not reachable from this server.
