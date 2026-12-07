# Threat model 2: every point of view, with deadlines and tests

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1, 2026-12-07. Not reviewed. Lane: SAFE (a threat document drives rules). It does not change a rule by itself: every rule it asks for goes through the specification it names.

**What this adds to `docs/THREAT-MODEL.md`.** The first threat model (TM) lists attackers and the rule meant to stop each one, as the specifications say. This one adds, for every threat: who gains what, whether the defence is in code and tested on `main`, the date by which it must be closed, and the test that shows it. It then designs one systematic test suite, the hostile host, and turns each unknown into an experiment with a pass criterion. TM stays in force; where the two differ, this document says why.

**Sources, in order of authority.**
1. The designer's posts, read first-hand on 2026-12-07 from `delvingbitcoin.org/raw/`: 1143/1 (the original SuperScalar), 1143/16 (wide leaves, pseudo-Spilman, "LSP pays mining fee"), 1143/26 (inversion of the timeout default) and 1242/1 (SuperScalar with pseudo-Spilman leaves). Cited as "1143/26" and so on.
2. The repository on `main` at `2a46ec7`: TM, `spec/safety-rule.md` (SR), `spec/exit.md` (EX), `spec/storage-encryption.md` (ST), `spec/signing-round.md` (RD), `spec/local-api.md` (LA), `spec/journal.md` (JN), and the tests named in section 4.
3. The trust audit of 2026-12-07 (read-only, not in the repository). Its row IDs (G-1, W-8, S-1 and so on) are kept in the "Audit" column so each row can be traced to its evidence. Its file and line references are not repeated here.
4. Evidence only: superscalar.win (copy of 2026-12-06), upstream SuperScalar, and the December design documents not yet on `main` (the roadmap, the watchtower and the backups notes, cited as "DD").

**Scope.** 1.0.0 as the specifications describe it: one member per leaf, design 2 as the end-date design (owner decision 1, 2026-12-03), signet first. Notes marked **1.1.0** cover shared leaves, timed layers and laddering.

## 0. The designer's position, first-hand

These sentences set the bar. Every row below is measured against them.

- **The host must not be able to steal.** 1143/1 and 1242/1: "We must ensure that the LSP cannot steal funds, i.e. it is not sufficient to have one-honest-member security assumption, unless every end-user can be their own single honest member". So every member assumes that **the host and every other member are one adversary**: 1143/16, "the other participants could actually be sockpuppets of `L`"; 1242/1, "for maximum security for `B`, it should assume that `A` is a sockpuppet of the LSP `L`". SR 2 already takes this adversary.
- **The timeout must bind the host, not the member.** 1143/26: "the construction needs a timeout … but does not actually need to have the timeout default to the LSP"; "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes". 1242/1: "we should use the 'inversion of timeout default' technique in actual implementations"; "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client". Gazpacho's INTERIM trees are the model before the inversion; design 2 is the inversion.
- **A coinless member cannot force the latest state without the inversion.** 1242/1: "if the client has no external UTXO at all, and the kickoff transaction is 0-fee with a P2A output … the client has no practical way to force the LSP to begin the exit"; the inversion "covers that weakness of old state poisoning".
- **Old backups are a key-leak risk.** 1242/1: "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key". With key handover, "the client must use hardened hierarchical derivation, and must select new keys at each timeout tree".
- **A silent member must leave.** 1143/1: a client that misses the last day of the dying period "***MUST*** exit the mechanism, with all the costs implied by the exit". Under the inversion those costs fall on the host.
- **No splicing inside the factory.** 1143/16: "it is not safe to use internal splicing inside offchain mechanisms"; a sockpuppet "can trivially invalidate the splice transaction".
- **Silent on:** watchtowers, chain views and light clients, privacy, reorganisations, device loss, the supply chain, and griefing by members. Rows on those rest on our own reasoning, and say so.

## 1. Keys used in this document

**Status** (one of four):
- **DEFENDED**: written in a specification, enforced by code on `main`, **and** shown by a test on `main`. Code without a test is not DEFENDED.
- **PLANNED**: written down and tied to a slice, a release or an open pull request.
- **NOT PLANNED**: accepted, or left open, with no slice or release attached.
- **UNKNOWN**: the documents are silent, disagree, or the answer needs an experiment (section 6).

A status may carry a short note in brackets, such as "DEFENDED (Linux)" or "PLANNED (code), NOT PLANNED (test)".

**Deadline** (by when the gap must be closed, in this document's judgment; a NOT PLANNED row with a deadline is a planning gap):
- **before Slice 2**: before the first channel-engine pull request merges into `main`.
- **before balances**: before any member holds a non-zero balance anywhere, signet included (Slice 2's first payment).
- **before mainnet**: before any build that accepts mainnet.
- **later**: 1.1.0 or after, or accepted.
- **—**: DEFENDED; the deadline is to keep the test green.

**Severity** follows the audit (Critical, High, Medium, Low; the stricter rating where reviewers differed). Most High and Critical ratings are latent today: no member holds a balance.

**Abbreviations.** E: the end height. INTERIM: today's tree, with a host-only timeout path below the root. HH-n: a case of the hostile-host suite (section 5). EXP-n: an experiment (section 6).

## 2. Threats by point of view

Each table: **ID**; **attacker**; **what the attacker gains**; **defence**; **status**; **deadline**; **severity**; **audit row**.

### 2.1 A member with zero sats

Slice 1 and 1.5 members. Nothing can be stolen today; what is at stake is time, fees, keys for later, privacy, and the first credit.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| Z-1 | Host | Wastes the member's time: never funds, funds late, funds below the floor, replaces the funding | C11, H1, the funding deadline (36 blocks on signet), C7 keeps one tree per outpoint; the member shows Abandoned or Dead and signs nothing again on that outpoint | DEFENDED (P6a to P6d tests) | — | Low | H-4 |
| Z-2 | Host | Same, by aborting after every partial signature | C7's record saved before the partial; Unfinished, then Abandoned after one signing budget | PLANNED (P6e, draft #123) | before Slice 2 | Low | — |
| Z-3 | Host | Learns a member's factory key by replaying an old proposal, or by asking for a second partial on one nonce | RD 8, S1, S2, S5; fresh nonces never journaled; a restored member holds no slot for an old scope | DEFENDED (P6g; signing tests and fuzzers) | — | High if it failed | X-4 |
| Z-4 | Host | **First credit on an INTERIM tree**: a balance credited where `H_leaf` (a host-only height path) lets the host sweep it | SR 12, the zero-balance gate: derive the tree profile from the held bytes; refuse every credit path on INTERIM; no channel output on INTERIM | PLANNED (spec only; no code) | **before Slice 2** (it must block the first channel PR) | Critical (latent) | G-1 |
| Z-5 | Host | Refuses service while the member has no coin to start an exit (1242/1: "no practical way") | Design 2: the host must publish and pay before E, or the payouts pay the member at E | PLANNED (OD 1; #508) | before balances | Critical | G-2, F-1 |
| Z-6 | Host plus the other members | Frame this member for a broken round | Signed nonces over (round, tier, item); S1, S2, S5 | PLANNED (code), NOT PLANNED (test) | before mainnet | Low-Medium | O-3 |
| Z-7 | Host | Mislabels the member's exit state so the member believes it is safe | The member's own exit engine reads the chain; the program does not yet call it | PLANNED (P4, #135, #136) | before Slice 2 | High | G-4 |
| Z-8 | Host | Counts on `GZ_XE_PLAN_NOT_TREE_HALF` being taken for the gate, when it only blocks the member's own exit plan | Document it as not the gate; replace with a full member exit with channels | PLANNED | before Slice 2 | Medium | G-3 |

### 2.2 A member with a balance

The money case. None of these is live today, and every one must be closed before the first balance.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| B-1 | Host | Sweeps the balance from an INTERIM tree after `H_leaf` | Z-4's gate, then design 2 (no host-alone height path; EX 3.1) | PLANNED (spec only) | before Slice 2 | Critical | G-1, G-2 |
| B-2 | Host | Keeps a member who is locked past `unlock_by` from its balance (INTERIM: the watcher cannot publish the commitment) | Design 2: payouts valid from E need no unlock (EX 6.6) | PLANNED | before balances | Critical on INTERIM | L-1 |
| B-3 | Host | Publishes a revoked channel commitment while the member's device watches | Penalty ladder pre-signed at revocation (CH-5, CH-17); watcher every W − B − A − M blocks (EX 4.4) | PLANNED (`channel.md` unwritten; S17) | before balances | High | W-1 |
| B-4 | Host | **Publishes a revoked commitment while the member is offline longer than the watch interval** (about 20 hours on signet, about 13.8 days on mainnet). "Online once a month" is false without a tower | A key-less tower holding the pre-signed penalties, two or more, never only the host's | NOT PLANNED on `main` (owner approved the tower 2026-12-06; `docs/ux/decisions.md` 16h and `docs/PLAN.md` still put towers after 1.2.0) | before balances | **Critical** | W-8, W-1, W-5 |
| B-5 | Host | Moves an HTLC output to its second stage while the member is locked; the second-stage penalty cannot be pre-signed | Fixed second-stage txids in `channel.md` (P3, P6), so every penalty is pre-signed and tower-held; a default in-flight cap | NOT PLANNED (P3 pending; no slice) | before balances | High | L-2, W-2 |
| B-6 | Host or anyone with write access to the folder | Cuts or rolls back the penalty file, then the host publishes a newest revoked state | Detected by the key store's counter (ST 8.7.4); prevented only by a second holder (a tower) | PLANNED (detection, 1.0.0), NOT PLANNED (prevention) | before balances | High | L-3 |
| B-7 | Host | Waits out a locked member with no watch bundle ("maximum privacy", no OS key store) | Refuse that setting while a balance exists and no tower has acknowledged | NOT PLANNED | before balances | High | L-4 |
| B-8 | Anyone, or the host | **Free pin**: broadcasts the next pre-signed level as its parent's only TRUC child | nSequence = 1 on every design-2 tree transaction and host commitment, checked by the member (OD decision 3; vector X14) | PLANNED (spec; import still `0xFFFFFFFE`) | before balances | High | F-3 |
| B-9 | Host | Its commitment takes the leaf's only child slot | CH-11, CH-23 nSequence 1; close TDD 18 | PLANNED | before balances | Medium | F-4 |
| B-10 | Anyone | **Anchor pin**: spends the keyless 240-sat P2A first with a large low-rate child; a coinless member cannot evict it | Under design 2 the payout waits and the host must act first; an opt-in fee coin (member's or tower's) for deadlines | PLANNED (regtest test EX 11.4, M5) | before mainnet (test before balances) | Medium | F-2 |
| B-11 | Host | Withholds a cooperative close or a round result so the member must exit at its own cost | Design 2 moves the cost to the host: the member waits for E | PLANNED (design 2) | before balances | Medium | — |
| B-12 | Host | **Races the end-date payout**: publishes the next tree transaction or its own commitment at E so the payout above it becomes invalid, hoping the member does not follow | Every payout down the path is signed at setup (EX 3.1); the member's engine follows the path and claims at least its capacity (EX 11.1 item 2) | PLANNED (simulator tests, EX 11.1) | before balances | Critical if wrong | G-2 |
| B-13 | Host | Returns an old backup: revoked states the member cannot punish, later factories' signed trees missing | Option C (independent copy, small cap before an ack) approved 2026-12-07 for penalty data; nothing for the held set | NOT PLANNED on `main` (P7 still "pending"); NOT PLANNED for the held set | before balances | High | X-6, W-6 |
| B-14 | Host | Pays a coinless member's claim late so it expires (in-flight payments) | `UNPROTECTED_MAX` in the channel engine's acceptance check | PLANNED (Slice 2) | before balances | Medium | F-1 |
| B-15 | Host, under full blocks | Mass forced expiry: many members' exits cannot all confirm by their deadlines | Measure (M5), record as an accepted limit, stagger end dates (laddering) | NOT PLANNED (as a fix) | before mainnet | Medium | F-6 |
| B-16 | Host or miners | A confirmed penalty, payout or host commitment reorganised out | Rebroadcast every block until B deep; keep the watches until then | NOT PLANNED | before balances | Medium | R-2 |
| B-17 | Chain servers or miners | A vanished spend unseen because REORG and OUTPOINT_UNSPENT are only logged (BUG-10) | Map both to core events | NOT PLANNED (its slice passed) | before Slice 2 | Medium | R-3 |
| B-18 | Host, via an old backup | The member reuses a payout index; payout scripts collide | `payout_high` in the guard; the allocator and gap scan | PLANNED (spec; not coded) | before balances | Medium (High at payouts) | X-4, X-7 |
| B-19 | Host | Reaches the member's keys through generic sign-a-hash hooks or raw secrets in core (SEC-03, SEC-04, SEC-09, SEC-19) | Signer stages S3 and S4; typed operations only; boundary check switched to fail | PLANNED | before Slice 2 | High | K-1, K-2, K-4, K-5 |
| B-20 | Host | Old-epoch revocation-basepoint secrets (C12) reach a MuSig2 key | Hardened key family for revocation basepoints; typed operation; the owed test | NOT PLANNED (C12 not accepted by the owner) | before Slice 2 | High | K-3 |
| B-21 | Host | **Censors migrations** (1.1.0 laddering): refuses the member a seat in the next factory, so it must leave the dying one | Design 2: a refused member waits for E and is paid there at the host's cost (1143/1 "MUST exit", inverted by 1143/26); in 1.0.0 the same as B-11 | PLANNED (1.1.0, `docs/MULTI-FACTORY.md`) | later (B-11 covers 1.0.0) | Medium | U-1 |
| B-22 | Host | A stale channel state on an old anchor; an old layer state against an absent member (1.1.0 timed layers) | SR 4.1 rules 1 to 3; SR 8; no timed layers in 1.0.0 (owner decision 9) | PLANNED (simulator tests owed, SR 13) | later (1.1.0) | High in 1.1.0 | Q-1 |

### 2.3 The host

The host funds everything. The designer gives members the right to make it pay for their exit (1143/26), so most threats against the host are about cost, not theft.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| H-1 | A member | Spoils rounds anonymously; after partials each retry costs a new funding outpoint | H2, H11, the retry rule | DEFENDED (withhold_ack, partials_hold, signing tests) | — | Medium | H-1 |
| H-2 | A member | Withholds its acknowledgement | H1: the host does not fund | DEFENDED (P6f) | — | Low | H-4 |
| H-3 | An outsider | Takes every seat with free fresh keys (SEC-14) | Limits only (32 seats, 48 connections, 4 per address); invitation-only by default, a per-address-group cap, a coin proof for public lobbies | NOT PLANNED for 1.0 (OD rec 7: free) | before mainnet | Medium | H-2 |
| H-4 | An outsider | Escapes blame with a fresh key (refusal loop, BUG-03) | Key the skip to transport identity or address group | NOT PLANNED | before mainnet | Medium | H-3 |
| H-5 | Silent free seats (sockpuppets of a rival, or griefers) | Collect the design-2 payout at E and make the host force each out on chain at its own cost | SR 14.2 asks a deposit; OD rec 7 says free in 1.0; H6 | NOT PLANNED, and conflicting | before mainnet; invitation-only design-2 lobbies before balances | High (host) | H-5 |
| H-6 | A member | Fills the host's commitment with small HTLCs so it cannot relay (H10) | HTLC cap in `channel.md` | PLANNED (Slice 2) | before balances | High | H-6 |
| H-7 | A member | Publishes an old channel state | H14 penalty by `penalty_send_by` | PLANNED (`channel.md`) | before balances | High | O-2 (EX) |
| H-8 | A member | Publishes an old state while the host is offline past the shortest revocation window | A key-less tower for hosts | NOT PLANNED | before balances | High (host) | H-9, W-9 |
| H-9 | Members or outsiders | Fill the C7 set or the watch budget with abandoned attempts | Drop-oldest-Abandoned and reason 129 coded; per-host 6 and total 24 not coded | PLANNED (code partly), NOT PLANNED (counts) | before mainnet | Low-Medium | H-7 |
| H-10 | Outsiders | Handshake floods and closing strangers keep a seated member out | Per-address-group handshake cap | NOT PLANNED | before mainnet | Low-Medium | H-8 |
| H-11 | A member | Leaves on day one to cost the host fees | Accepted; under design 2 the host pays (1143/26) | NOT PLANNED (accepted) | later | Low | — |
| H-12 | Whoever reaches the host's key | Generic hash-signing hooks reach the host factory key | As B-19 | PLANNED | before Slice 2 | High | K-1 |
| H-13 | Whoever holds the host factory key | The host key alone guards INTERIM timeout leaves | Design 2 removes those leaves | PLANNED | before balances | Medium | K-10 |

### 2.4 A tower operator

The owner approved a key-less tower on 2026-12-06: it holds only pre-signed transactions and triggers on chain or mempool events. A tower is both a defence (B-4) and a new party.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| T-1 | The tower | Links a member's updates, factories and address; upload timing shows payment cadence | Per-factory session keys, Tor for tower traffic, batched or padded uploads; locators as BOLT 13 | NOT PLANNED on `main` (DD TW-6 only) | before balances | Medium | W-3 |
| T-2 | The tower, alone or with the host | Drops blobs or refuses registration, so the penalty is never sent | At least two independent towers plus the device watcher, never only the host's tower | NOT PLANNED on `main` (DD TW-3 proposed) | before balances | Medium (High with one tower) | W-4, W-5 |
| T-3 | The tower or the host | A write never acknowledged, or a dead tower, looks like protection | The ack record and per-tower liveness in LA; `behind` in the strip; a periodic restore drill (fetch and decrypt one blob) | NOT PLANNED on `main` | before balances | High | W-6 |
| T-4 | The tower | Publishes a held tree path or payout early (when its trigger is "certain conditions"), forcing an on-chain exit | Blobs encrypted to a trigger the tower cannot know early (a breach txid); for tree paths, only payouts valid from E | UNKNOWN (the trigger set is not specified; EXP-12) | before balances | Low-Medium (grief) | — |
| T-5 | Outsiders | Flood a public tower | Free slots up to a cap, then a fee; rate limits per session key | NOT PLANNED on `main` (DD TW-7) | before mainnet | Medium | W-4 |
| T-6 | Nobody pays | The operator stops; penalty fees conflict with "P2A on everything a tower might publish" | Resolve P1, P2 (TDD 133: replacement ladder plus own-output child when unlocked); state the operator model | NOT PLANNED | before balances | Medium | W-7 |
| T-7 | The tower operator, as a victim | Is sent blobs that are worthless or oversized to waste its storage | Size cap per blob and per session; payment above the free cap | NOT PLANNED | before mainnet | Low | — |

### 2.5 Chain servers

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| C-1 | One server | Hides blocks or freezes the tip so a deadline is acted on late | Two-operator comparison DEFENDED; the clock floor `T_dl` (EX 4.6) in spec only | DEFENDED (comparison), PLANNED (`T_dl`, P4) | before Slice 2 | Medium | C-1 |
| C-2 | Colluding operators | Fake depth: PoW checked only against the network limit | Header linking DEFENDED; expected-difficulty rule or checkpoints | DEFENDED (linking), PLANNED (retargeting) | before mainnet | Low (signet), High (mainnet) | C-2 |
| C-3 | One party running two "operators" | Counts burial alone | Operators counted, not hosts; names default from host names; ship a list of named independent operators | NOT PLANNED (the default list) | before balances | Medium | C-3 |
| C-4 | All the member's servers | Full eclipse also swallows the member's broadcasts | A broadcast-only route independent of the view's servers (lost in the renumbering of open points); the tower's own node as one route | NOT PLANNED | before balances | Medium | C-6 |
| C-5 | Servers | False fee rates, so the member underpays | Test networks: fixed 0.1 sat/vB; mainnet: lowest estimate, refuse a factor-3 disagreement; bump by deadline (EX 5.4) | DEFENDED (test networks), PLANNED (mainnet) | before mainnet | Medium | F-5 |
| C-6 | Servers and relay policy | Refuse a v3 step or a package, or a 0.1 sat/vB step alone (Core before 29.1) | Package broadcast DEFENDED; per-server v3 check and `chain_no_truc_server` | PLANNED (Slice 1.5 release blocker items 2, 3) | before Slice 2 | High | F-7, C-5 |
| C-7 | Operators | Group a factory's members and host by address | Tor, own node, block-based lookups (1.0.0); the program sets no chain proxy today | PLANNED (1.0.0) | before mainnet | Medium | P-3 |
| C-8 | One server | Tells a restored host its change addresses were unused (reuse) | The scan over every configured server through the comparing backend | PLANNED | before mainnet | Low | — |
| C-9 | Servers disagreeing | The spender's signature is not checked (BUG-17) | Check it in the watch engine | NOT PLANNED | later | Low | C-7 |
| C-10 | Servers | The user has no fully self-verifying option | Own node, compact filters (M5) | PLANNED | before mainnet | Medium | C-4 |

### 2.6 Other members

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| O-1 | Other members with the host | Everything in 2.1 and 2.2 | SR 2's adversary is the host plus all others (the designer's sockpuppet model); MuSig2 n-of-n | DEFENDED (Slice 1 tree checks); PLANNED (channels) | before balances (channels) | As 2.2 | O-1 |
| O-2 | Other members | Learn who shares their branch | Fresh per-lobby keys | NOT PLANNED (accepted) | later | Low | O-2 |
| O-3 | A sibling | Exits alone and drags this member's path on chain (all kickoff outputs MUST be consumed, 1143/1) | 1.0.0: one member per leaf; under design 2 this member's payout is unchanged | NOT PLANNED (accepted; simulator assertion owed) | before balances | Low (grief) | — |
| O-4 | A sockpuppet sibling (1.1.0 shared leaves) | Invalidates a splice, or claws back sold liquidity | No internal splicing (1143/16); chaining, not replacing | PLANNED (1.1.0) | later | High in 1.1.0 | — |

### 2.7 Network observers and relays

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| N-1 | An observer | Reads or forges round messages | BOLT 8 transport; replay answered from saved bytes or refused | DEFENDED | — | High if it failed | — |
| N-2 | An observer | Drops or delays chosen members out of an attempt | Accepted (it costs an attempt) | NOT PLANNED (accepted) | later | Low | — |
| N-3 | The host as observer | Links one person's lobbies by IP address | Tor (1.0.0) | PLANNED | before mainnet | Medium | P-2 |
| N-4 | Policy | The Tor trap: 4 connections per address refuse the fifth Tor member | Count onion and loopback per connection | PLANNED (1.0.0) | before mainnet | Medium | P-4 |
| N-5 | Nostr relays, observers | Metadata: who asks, when rounds happen; censored listings | Tor; Nostr opt-in | NOT PLANNED | later | Low | P-5 |
| N-6 | The host | Sees every payment, membership and balance | Inherent; say it at joining | NOT PLANNED (by design) | later | Low | P-1 |

### 2.8 The device: stolen, copied, rolled back, locked

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| D-1 | A thief, device locked, or a copy of the folder | Keys and balances | Sealed files, Argon2id at 256 MiB in a helper process | DEFENDED (parameters "proposed", ST OP 1) | — | Low | D-1, K-11 |
| D-2 | A thief, device unlocked | Co-signs with the host and pays the balance out | Idle lock (Slice 1.5), one-lobby keys, signer process (1.0.0) | PLANNED (idle lock not coded) | before balances | High | K-9 |
| D-3 | The user's own copy | Two devices run one key: a second tree on one outpoint, or a reused nonce | ST OP 7 (ask the host for the newest round and key index seen); a "running elsewhere?" warning | NOT PLANNED | before mainnet (warning before balances) | High | X-2 |
| D-4 | A VM snapshot or fork of a running program | A secret nonce used twice reveals the key (1242/1's old-backup warning) | Say snapshots are unsafe; consider a monotonic counter | NOT PLANNED (accepted) | before mainnet | Medium | X-3 |
| D-5 | Whoever can write the folder | Journal cut or rolled back | The mark file and the guard; a journal behind is a restore under a new epoch | DEFENDED | — | Medium | D-3 |
| D-6 | Same | The whole folder rolled back with the OS key store | Only R2's random epoch protects | NOT PLANNED (ST 6.4) | before mainnet | Medium | X-5 |
| D-7 | Same | A forged `restore.gzr` or `setup.gzp` | Sealed and checked (ST 7.4) | DEFENDED | — | — | X-8 |
| D-8 | A restored old copy | Reuses an old key or slot | Random epoch; keys only in the current epoch; stale key refused (reason 12) | DEFENDED | — | Low | X-4 |
| D-9 | Another OS user | Reaches the local API | `SO_PEERCRED` on Linux; macOS and Windows at their ports | DEFENDED (Linux), PLANNED (others) | before mainnet | Medium | D-4 |
| D-10 | A squatter page or service worker | Phishes the passphrase | Sign-in phrase (LA OP 25); service-worker defence after T14 | UNKNOWN (EXP-10) | before mainnet | Medium | D-5 |
| D-11 | Malware as the same user | Everything | The OS account is the boundary; the signer process narrows it | NOT PLANNED (accepted) | later | Medium | D-6 |
| D-12 | Core dumps, ptrace | Secrets from memory | Disabled on Linux; nothing on macOS or Windows | DEFENDED (Linux) | before mainnet (other OSes) | Low | K-8 |
| D-13 | Locked device, key store readable | A thief reads the watch bundle and publishes the member's tree path early | Cannot publish a revoked state or move value (ST 8.7.5, invariant T) | NOT PLANNED (accepted grief) | later | Low | — |
| D-14 | Anyone forging the attempts file | Locks the wallet for good | Capped at now + 900 s | DEFENDED | — | Low | D-7 |

### 2.9 The supply chain

**The single point of failure (S-1).** One GitHub account is the sole admin of the repository, the author of every commit, the owner of upstream SuperScalar, and holds a token on the build server. `main` requires CI checks but no approving review and no signed commits; the build server's deny list is client-side only. Whoever controls that account or that server can land code on `main`, change upstream to match, and pass the import check, which compares against hashes stored in the same repository.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| S-1 | Whoever takes the account or the build server | Ships theft code to every user, with matching upstream | A separate unprivileged identity for the build server (no admin, no `workflow` scope); admin kept off the server; required approving review by a different human; code-owner review; signed commits; org 2FA | NOT PLANNED | **before balances** (and before the first public binary) | **Critical** | S-1 |
| S-2 | Same, or a builder | A binary that does not match the source | Reproducible builds (#40) and a second builder on separate infrastructure | PLANNED (#40, draft) | before mainnet (before any distributed binary) | High | S-2 |
| S-3 | Same | Unsigned or moved tags and releases | Tag protection, immutable releases, an offline signing key, two signers | PLANNED (#40) | before mainnet (before any binary) | High | S-3 |
| S-4 | Same | Unsigned commits pass as the maintainer's | Sign with a key held off this server; require signatures | NOT PLANNED | before balances | High | S-4 |
| S-5 | Every defect the operator cannot see | No independent audit | An outside audit: signer boundary, import, storage crypto, release pipeline, restore rules | NOT PLANNED | before mainnet (audit: before a public signet binary) | High | S-5, X-1 |
| S-6 | Same as S-1 | The import check trusts its own hash table | A CI job fetching the pinned upstream commit without credentials and comparing; CODEOWNERS on `core/superscalar/` and the import tools | NOT PLANNED | before Slice 2 (the #508 re-import) | Medium | S-6, U-5 |
| S-7 | A dependency | System OpenSSL and libcurl in a release | Build from hashed source | PLANNED (#40 RE3b) | before mainnet | Medium | S-7 |
| S-8 | A dependency or action | Unmonitored advisories; SHA pinning not enforced | Enable both | PLANNED (#40 RE7) | later | Medium | S-8 |
| S-9 | Anyone | Users cannot check what they install | `docs/VERIFY.md` | PLANNED (#40) | before mainnet | Medium | S-9 |
| S-10 | A dependency host | secp256k1-zkp fetched at configure time by commit only | A retained archive with a SHA-256, or vendored | NOT PLANNED | later | Low | S-10 |
| S-11 | Whoever supplied the server's bitcoind | Tests pass against a doctored node | Check it as CI checks its own (guix.sigs) | UNKNOWN (EXP-13) | before balances | Low | S-11 |
| S-12 | A pull request | CI as an attack path | SHA-pinned actions, read-only tokens, hosted runners, no `pull_request_target`, no secrets | DEFENDED | — | Low | S-12 |

### 2.10 Upstream SuperScalar

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| U-1 | Upstream code adopted carelessly | **Upstream's experimental auto-rotation**: members hand their factory keys to the LSP, which closes the old factory paying every output, balances included, to its own wallet. **It must never be adopted.** | Not imported (`lsp.c`, `client.c` absent); no key handover in 1.0.0 (OD Q4, EX 1.1); M4 rotation specified as a co-signed close into the new factory, as the designer has clients "transfer their funds" (1143/1) | DEFENDED today by absence; NOT PLANNED: the static ban on `ladder_*` (`ladder.c` is compiled though unused) | before Slice 2 (the ban); never (adoption) | Low today; Critical if adopted | U-1 |
| U-2 | Upstream | Design 2 rests on #508, an open draft with no reviews, by the same account (S-1) | Finish #508 (payout script, nSequence 1, no kickoff payout), have it reviewed outside this operator, re-import with S-6's check and Gazpacho's own design-2 checks | PLANNED (fix; OD rec 5), NOT PLANNED (independent review) | before balances | **Critical** | U-3, G-2 |
| U-3 | Upstream defects | The eight tree-builder defects of #486 | All eight fixes are in the import | DEFENDED | — | Low | U-2 |
| U-4 | Upstream code compiled but forbidden | The nonce pool (SEC-20), `ladder.c`, signing helpers called by mistake | Static symbol ban, enforced as `--no-growth`, not `--fail`; compile only the needed units | PLANNED (partly) | before Slice 2 | Low | U-4 |

## 3. Threats without a test (the gap list)

A threat whose test does not exist on `main` is a gap, whatever its status. Section 4 gives each one its test layer. On `main` at `2a46ec7` these have **no test at all**:

Z-4, Z-5, Z-6, Z-8, B-1 to B-22 (every balance threat), H-5 to H-8, H-13, T-1 to T-7, C-1 (`T_dl`), C-3, C-4, C-5 (mainnet), C-6 (per-server v3), C-7, C-9, C-10, O-3, O-4, N-3, N-4, D-2, D-3, D-4, D-6, D-10, S-1 to S-11 (process controls: their "test" is a CI or settings check, section 4.3), U-1 (the ban), U-2, U-4 (with `--fail`).

Z-2 and Z-7 have tests on open pull requests only (#123; #135, #136).

## 4. The threat-to-test matrix

Layers:
- **SIM**: the deterministic simulator (`tests/sim`), with invariants checked after every step and independent accounting from the confirmed transactions alone (EX X-I6).
- **RT**: regtest with several real program processes (`tests/program/*.py`, `tests/regtest`), using `GZ_BITCOIN_BIN`.
- **HH**: the hostile-host suite of section 5 (RT with a hostile host).
- **FI**: fault injection: the test build's `--test-*` switches, crashes at save points, storage faults.
- **FZ/MU**: fuzzers (`fuzz_*`) and the mutant lists (`*mutants.txt`).
- **SN**: signet runs (EX 11.2, 11.3), with coins logged and recovered.

"have" names a test on `main`; "owe" names a test that must be written. A row with only "owe" entries is a gap (section 3).

### 4.1 Members

| ID | SIM | RT / HH | FI | FZ / MU | SN |
|---|---|---|---|---|---|
| Z-1 | — | have: `never_fund.py`, `fund_late.py`, `funding_package.py`, `replace_funding.py`; owe: HH-0 outcome asserts | have: P6a to P6d | have: `fuzz_funding`, `funding_mutants.txt` | owe: S5 to S8 |
| Z-2 | — | owe: S9 (draft #123) | owe: P6e | — | owe: S9 |
| Z-3 | have: `test_sim` save-before-send | have: `replay_propose.py`, `journal_restore.py`, `derived_keys.py` | have: P6g, `--test-restore-from` | have: `fuzz_signing`, `fuzz_signing_replay`, `signer/tests/mutants.txt` | owe: S11 |
| Z-4 / B-1 | owe: credit refused on every INTERIM profile; profile re-derived at start and restore | owe: HH-1 | owe: a forged saved profile | owe: profile derivation in `tests/tree/mutants.txt` | — |
| Z-5 / B-11 | owe: EX 11.1 items 1, 2 | owe: HH-7 | — | — | owe: S14, S16 |
| Z-6 | owe: framing scenario | — | — | have: `fuzz_round_msg` (parsing only) | — |
| Z-7 | — | owe: #136's B1 | — | have: `tests/exit/exit_mutants.txt` (engine only) | owe: S1 to S3 |
| Z-8 | — | — | — | — | — (documentation) |
| B-2 | owe: EX 11.1 item 4 | owe: HH-7 locked | — | — | owe: S15 |
| B-3 | owe: O-1 paths | owe: HH-2 | — | owe: penalty builder mutants | owe: S17 |
| B-4 | owe: watcher interval model | owe: HH-2 with the member offline and a tower | — | — | owe: S36 |
| B-5 | owe: second-stage path | owe: HH-2b | — | — | owe: S17 variant |
| B-6 | — | owe: HH-1b | owe: penalty file cut | have: `fuzz_sc_counter` | — |
| B-7 | — | owe: refusal of "maximum privacy" with a balance | — | — | — |
| B-8 | owe: X14 | owe: HH-4b (regtest free pin, Core 29.0 and 29.1) | — | owe: nSequence check mutants | — |
| B-9 | owe: X14 | owe: HH-4b | — | — | — |
| B-10 | — | owe: HH-4 (EX 11.4 pin test) | — | — | — |
| B-12 | owe: EX 11.1 items 1, 2, 3 | owe: HH-7 | owe: crash at every save point near E | owe: payout builder mutants | owe: S14 |
| B-13 | owe: restore with a stale host copy | owe: HH-1 | owe: `--test-restore-from` with a host-held copy | — | owe: S20 |
| B-14 | owe: claim near expiry | owe: with the channel engine | — | — | owe: S19 |
| B-15 | — | owe: M5 mass expiry (`tests/regtest/tree_massexit.c` measures; no pass criterion) | — | — | — |
| B-16 / B-17 | owe: reorg events | owe: R2 of the Slice 1.5 plan | have: `test_sim` crash cases (not reorgs) | have: `fuzz_chain_watch` (parsing) | — |
| B-18 | owe: SR 13 "60 lobbies cancelled" | owe: gap scan after restore | — | — | owe: S20 |
| B-19 / H-12 | — | — | — | have: boundary check (`--no-growth`); owe: `--fail` | — |
| B-20 | owe: the C12 test | — | — | owe: key-family mutants | — |
| B-21 | owe: migration refused, member paid at E | owe: HH-5 | — | — | later |
| B-22 | owe: SR 13 old-anchor tests | — | — | — | — |

### 4.2 Host, tower, chain, others, network, device

| ID | SIM | RT / HH | FI | FZ / MU | SN |
|---|---|---|---|---|---|
| H-1 | have: `test_sim` | have: `withhold_ack.py`, `partials_hold.py`, `refusals.py` | have: P6f, `--test-drop-kind` | have: `fuzz_signing`, `fuzz_lobby_seq` | owe: S10 |
| H-2 | — | have: `withhold_ack.py` | have: P6f | — | owe: S10 |
| H-3 / H-4 | — | owe: hostile-member flood | owe: `--test-seat-flood` (member side) | have: `fuzz_lobby` | — |
| H-5 | owe: silent free seats at E, host's cost | owe: HH-8 (host's side) | — | — | — |
| H-6 / H-7 | owe: with `channel.md` | owe | — | — | owe: S18 |
| H-8 | owe: host offline model | owe: HH-2 reversed | — | — | — |
| H-9 | — | — | — | have: `funding_mutants.txt` (drop-oldest) | — |
| H-10 | — | have: `queue_peers.py`, `slow_peers.py` (partly) | — | have: `fuzz_noise`, `fuzz_envelope` | — |
| H-13 | — | owe: with #508 | — | — | — |
| T-1 to T-7 | owe: with the tower spec | owe: HH-3 (acks), tower down | owe: tower restore drill | owe: blob parser fuzzer | owe |
| C-1 | — | owe: `T_dl` with hidden blocks | have: `--test-no-block-poll` | have: `ports/chain/tests/test_multi.c`, `watch_mutants.txt` | have: two-server runs (S13 owed) |
| C-2 | — | — | — | have: `ports/chain/tests/test_headers.c` | — |
| C-3 / C-4 | — | owe: one operator with two names; eclipse with a separate broadcast route | — | — | — |
| C-5 | — | owe: HH-6 | — | have: chain fee tests (test networks) | — |
| C-6 | — | have: `pchain_package.py`; owe: per-server v3 check | — | have: `test_pchain_package.c` | owe: release blocker items |
| C-7 / N-3 / N-4 | — | owe: with Tor (have: `ports/chain/tests/socks_recorder.py` for the tool only) | — | — | — |
| O-1 | — | have: `slice1.py`, `slice15.py` | — | have: `fuzz_tree_agree`, `fuzz_tree_terms`, `tests/tree/mutants.txt` | have: Slice 1 signet |
| O-3 | owe: sibling exit leaves my payout unchanged | — | — | — | — |
| N-1 | — | have: `envelope.py` | — | have: `fuzz_noise`, `fuzz_envelope`, `fuzz_tlv` | — |
| D-1 | — | have: `unlock.py` | have: `--test-kdf-floor` | have: `fuzz_sc_frame`, `fuzz_sc_keyfile`, `ports/storage/crypto/tests/mutants.txt` | — |
| D-2 | — | owe: idle lock | — | — | — |
| D-5 / D-8 | have: `test_sim` crash cases | have: `journal_kill.py`, `journal_restore.py`, `restore_counter.py`, `storage_damage.py` | have: `--test-crash-*`, `--test-cut-*` | have: `fuzz_journal_open`, `fuzz_journal_sealed`, `fuzz_journal_model`, `fuzz_sc_mark` | — |
| D-3 / D-4 / D-6 | owe: two live copies of one wallet | owe | owe: snapshot replay | — | — |
| D-7 / D-14 | — | have: `storage_damage.py` | — | have: `fuzz_sc_export` | — |
| D-9 | — | — | — | have: `tests/api/test_peer.c`, `tests/api/mutants.txt` | — |
| D-12 | — | have: `unlock.py` | — | — | — |

### 4.3 Supply chain and upstream

Their tests are checks on settings and on CI, run where they can fail.

| ID | Check | Exists |
|---|---|---|
| S-1, S-4 | A scheduled CI job (read-only token) that reads the branch rules of `main` and fails unless an approving review by someone other than the author and signed commits are required | owe |
| S-2 | Two builds on separate infrastructure compared byte for byte | owe (#40) |
| S-3 | Tag protection and immutable releases read back by the same job | owe |
| S-6, U-2, U-5 | A CI job that fetches the pinned upstream commit without credentials and compares every imported file | owe (today `tools/check-import.sh` compares with hashes in this repository) |
| U-1, U-4 | `tools/signer-only-symbols.txt` gains `ladder_*`, and the boundary check runs with `--fail` | owe |
| U-3 | `tests/test_reference_tree.c`, the tree import tests | have |
| S-12 | `ci.yml` review rules (SHA pins, permissions) | have, by review; owe: a lint step |

## 5. The hostile-host test suite

### 5.1 Purpose and rules

One suite that plays a host doing every wrong thing within its power, and checks **the honest member's exact outcome**, not only that a defence fired. It extends the fault switches P6a to P6g of the Slice 1.5 plan:

| Switch | What the host does | On `main` | Test today |
|---|---|---|---|
| P6a `--test-never-fund` (with `--test-spend-coin`) | Holds every ack, never funds; spends a planned input to itself | yes | `never_fund.py` |
| P6b `--test-fund-after-blocks N` | Funds N blocks after the last ack | yes | `fund_late.py` |
| P6c `--test-funding-rate`, `--test-funding-child` | Funds below the floor; funds at the floor with a child | yes | `funding_package.py` |
| P6d `--test-replace-funding` | Replaces the funding with a spend-back | yes | `replace_funding.py` |
| P6e `--test-abort-after-partials` | Cancels after every partial | draft #123 | — |
| P6f `--test-withhold-ack` (member side) | A member signs and never acks | yes | `withhold_ack.py` |
| P6g `--test-replay-propose` | Resends an old proposal to a restored member | yes | `replay_propose.py` |

**Rules for every case.**
1. **Switches live only in the test build** (`gazpacho-test`), as P6a to P6g do; `release_build.py` already checks that the release binary has none of them. New switches continue the series (P6h onward).
2. **On-chain acts by "anyone"** (pins, publishing a pre-signed transaction) are done by a separate regtest script with its own wallet, not by the host program, because anyone can do them.
3. **The oracle is independent.** Each case computes the expected outcome from the signed transactions it captured and the confirmed transactions alone (EX X-I6), never from the member's own view.
4. **Every case asserts the exact outcome:** the txids that confirm (equal to the pre-signed txids captured at signing), the sats each member receives (exact, or a stated lower bound with the formula), the script that receives them (the member's payout script, key path only, no other spending path), the height by which they confirm, the member's state names and reasons, and that nothing was signed that should not have been. A case that only checks a refusal message fails review.
5. **Each case runs in both directions where it can**: with the defence on (the member's outcome holds) and, in a mutant or a `--test-unsafe-*` build, with the defence off (the oracle shows the loss). This shows the test can fail.
6. **Fee rate 0.1 sat/vB**; every amount is from regtest, so no coins move outside regtest. Signet repeats follow `FUNDS.md`.
7. **Each case names its earliest slice.** Cases that need the channel engine or design 2 are written as soon as their switch can exist, and stay red (expected failure, listed) until the feature lands, so the gap is visible.

### 5.2 The cases

Amounts use T1 (channel 100,000 sat, tree rate 0.1 sat/vB); `cap_m` is member m's capacity, `P(r)` the payout reserve (EX 5.9).

**HH-0. The P6 funding faults, with outcome asserts.** Slice 1.5. Switches P6a to P6e, P6g.
- Assert, for each: no member signs anything on the dead or replaced outpoint after the event (zero new partials in the journal); the member's state is exactly `creation_abandoned` or `creation_dead` with the cause named (`funding_replaced` for P6d); the member's wallet balance is unchanged to the sat; the host's spend-back txid is the one built by the spend-back builder; for P6e the C7 record exists before the first partial and the round shows Unfinished, then Abandoned after one signing budget.
- Today's tests check the states; HH-0 adds the sat and txid asserts.

**HH-1. Stale backups.** Slice 1.5 for keys; before balances for penalties and the held set. New switch P6h `--test-hostile-backup K`: the host serves the K-th oldest version it holds of the member's backup, or a version cut to exclude the last factory.
- Steps: the member joins factories F1, F2, F3; its device is wiped; it restores from the host's copy at version F1.
- Assert: the restored member draws a new epoch and signs nothing with an old key (zero partials under old-epoch keys; any old proposal dropped, `drop why=no-slot`); its payout index allocator starts above `payout_high` (no payout script reused, checked by script bytes); it reports F2 and F3 as missing from the held set; with option C's independent copy present, F2 and F3's penalty data are restored from it and match the captured blobs byte for byte. **HH-1b**: the penalty file alone is cut; the member reports `penalty_file_short` and, with a tower acknowledged, the tower's blob answers HH-2.
- Before balances, with a balance on F2: the oracle shows the member's loss without option C and no loss with it.

**HH-2. Old states published.** Before balances (needs `channel.md`). Switch P6i `--test-publish-revoked N`: the host publishes its commitment N states old.
- Variants: member online; member's device off and its watcher (or tower) running once per watch interval; member offline longer than the watch interval with two towers; member offline with no tower (the stated loss); after E (it voids the payout, so it must still be answered).
- Assert: the penalty txid is one of the pre-signed ladder's rungs; it confirms by `penalty_send_by`; the member receives the whole channel output less the rung's fee, at its payout script; the host receives zero from that channel. **HH-2b**: an HTLC moved to its second stage while the member is locked: under fixed second-stage txids the second penalty is pre-signed and confirms; otherwise the oracle records the loss, capped by the in-flight cap. **HH-2r**, the host's side: a member publishes an old state while the host is down for less, then more, than the revocation window.

**HH-3. Withheld acks and results.** Slice 1.5 for rounds; before balances for revocations and towers. Switches P6j `--test-withhold-result` (host never sends `round_complete` or the aggregated payouts, EX S35) and P6k `--test-withhold-revoke` (host never revokes its previous commitment, or never acknowledges the member's revocation).
- Assert, rounds: no member acknowledges; the host does not fund (H1); every member goes Abandoned, then Dead; no coin of any member moves.
- Assert, channels: the member refuses further updates, pays nothing more, and at E its payout pays at least its last fully revoked balance; the oracle checks that no state the host could publish pays the member less than that balance.
- Assert, towers: a tower that never acks leaves the member's strip showing `behind` within one interval, and a balance-raising update is refused above option C's cap.

**HH-4. Pinned anchors.** Before mainnet; regtest before balances. A separate pin script spends a tree step's or a payout's P2A first with a large low-rate child (the 234-sat threshold on TRUC), on Core 29.0 and 29.1.
- Assert: under design 2 the member's payout confirms by E + the confirmation allowance with the payout txid captured at setup; the member's amount equals `cap_m` or more; with the own-output bump after unlock, the bump's child pays from the member's own output only. Record the confirmation height against the deadline; a case that misses the deadline is a failure, not a measurement. **HH-4b**, the free pin: the script broadcasts the next pre-signed level as the parent's only child; assert it is not in the same block as its unconfirmed parent at any rate (nSequence 1) and that the member refuses a design-2 tree without nSequence 1 (vector X14).

**HH-5. Censored migrations.** 1.1.0 (laddering); its 1.0.0 form now. Switch P6l `--test-refuse-migration`: the host refuses the member a seat in the next factory and refuses a cooperative close.
- Assert: the member is not offered any key handover and makes none (EX 1.1; zero key-export calls); it waits; at E the host must force it out (H19) or the payout confirms; the member's received amount is at least `cap_m` + its share, at its payout script; the member paid zero fees for it unless it chose to exit early.

**HH-6. Lies about fees.** Slice 1.5 for the tree; before mainnet for live estimates. Switch P6m `--test-fee-lie`: the host states one tree rate in its terms and signs transactions at another; or tells members an exit costs far more than the bytes do; or (with the chain stub) the fee estimate is inflated or deflated.
- Assert: the member computes each fee from the transaction bytes, refuses a proposal whose actual rate or reserve differs from its terms (reason named), and signs nothing; on test networks the member's own rate stays 0.1 sat/vB whatever the host or server says; on a mainnet-shaped stub a factor-3 disagreement is refused.

**HH-7. The end-date payout race.** Before balances (needs #508). Switch P6n `--test-race-payout`: at E − 1, E and E + 1 the host publishes the next tree transaction, or its own commitment, or a revoked commitment, aiming to invalidate the payout above.
- Assert, for every depth and every published prefix of the path (EX 11.1 item 1): a payout broadcast at tip E − 1 is refused as not final, accepted at E; the member ends with at least `cap_m` (tree) or its output less fee and anchor (channel), at its payout script, by a payout or commitment txid captured at setup; no output reaches the host except the spare liquidity after its 144-block delay. Repeat locked (EX 11.1 item 4): no unlock needed.

**HH-8. Floods of free seats.** Slice 1.5 for formation; before balances for payouts. Switch P6o `--test-host-seats N`: the host fills N seats of the lobby with its own keys (sockpuppets), which sign normally and then fall silent.
- Assert, the honest member: its tree checks pass or fail exactly as with honest neighbours (the checks do not depend on who the others are); it can leave alone with the same txids and amounts as in an all-honest factory; at E its payout is at least `cap_m`; the sockpuppets' payouts pay only their own scripts. The oracle confirms no value moves from the honest member to the sockpuppets in any published combination.
- Assert, the host's side (H-5, reported, not a pass condition yet): the cost the host pays to force out N silent free seats, in sats at 0.1 sat/vB, recorded for the owner's decision on seat cost.

**HH-9. The INTERIM gate.** Before Slice 2; this is the CI test that must block the first channel pull request (G-1). No switch: the host offers a credit on an INTERIM factory.
- Assert: every credit path is refused (`gate_failed`), the member's balance stays 0 sat, the profile is re-derived after a restart and after a restore with the same result, and a forged saved profile is ignored. With the gate off (mutant): the host's sweep at `H_leaf + 1` takes the credited sats (the oracle shows the exact loss).

### 5.3 Harness

- One Python module (`tests/hostile/hh.py`) on top of `regtest_kit.py`: starts the host with its hostile switches, the members honest, the pin script, and the oracle.
- The oracle (`tests/hostile/oracle.py`) reads the captured signed transactions and the regtest chain, and computes per member: confirmed txids on its path, sats received per script, and whether any output it is owed can be spent by another key. It shares no code with `core/` beyond the transaction parser, which it re-implements or takes from `wallet/tx` (independent accounting).
- Each case is a ctest with label `hostile`, `slow` where it mines many blocks. Expected failures are listed with the feature that turns them green.

## 6. The unknowns, as experiments

| ID | Unknown | Method | Pass criterion |
|---|---|---|---|
| EXP-1 | SR 8: keeping old anchors current removes the old-layer-state loss in 1.0.0 (TM 4; Q-1) | Simulator: every 1.0.0 operation, asserting no operation advances a layer (TST-28); then an adversarial host publishing every older anchor | No 1.0.0 operation advances a layer; the honest member's oracle amount never drops below its balance |
| EXP-2 | Do the restore rules R1 to R8 survive an independent review (TM 4; X-1) | A review by a party outside this operator of SR 9, JN 8, ST 6 and 10 against the code: two devices, folder rollback, forged guard, 16-epoch drop | Written review with no open High or Critical finding; each finding has a test |
| EXP-3 | B, A, M_spike on signet and mainnet (TM 4; Q-3) | Measure confirmation delays for 0.1 sat/vB v3 packages on signet over two weeks; replay mainnet fee history for M_spike | Owner confirms the Slice 1 values; mainnet B = 6 recorded; each deadline formula has measured inputs |
| EXP-4 | libsecp256k1 with an all-zero session, cache or secret nonce on the program's own context (TM 4; Q-4) | Unit test on the program's context: pass all-zero structures to each session function | Return 0; exactly one illegal-callback call; no abort |
| EXP-5 | Payout anchor pin cost (F-2) | HH-4 on Core 29.0 and 29.1 with pins of 100 to 100,000 sat | Payout confirms by its deadline in every case, or the threshold above which it does not is recorded as an accepted limit in SR 11 |
| EXP-6 | Mass expiry under full blocks (F-6) | `tree_massexit.c` at 128, 230 and 512 members with full mempools | All payouts confirm by E + allowance, or the shortfall is quantified and stated at joining |
| EXP-7 | Do public relays accept a v3 step at 0.1 sat/vB, alone and as a package (F-7) | Probe each configured signet server with a harmless v3 package | Each server classified; the program's check matches the classification |
| EXP-8 | Is a device watcher every W − B − A − M blocks enough without a tower (W-8) | Signet for 30 days: member device off except one run per interval; host publishes a revoked state at the worst moment | Penalty confirms by `penalty_send_by` in every trial; else balances require a tower |
| EXP-9 | Does a VM snapshot of a running wallet reuse a nonce (X-3) | Snapshot a test wallet mid-round, resume both copies | Either no second partial is produced, or the risk is shown at joining and in the backup guide |
| EXP-10 | The service-worker squatter (D-5; LA OP 43) | Run LA test 23.6 T14 | A defence chosen and its test passes |
| EXP-11 | Does the held set fit in a tower blob (decision row 6) | Size the signed trees and payouts per factory at 4, 64 and 230 members | Fits the tower's per-blob cap, or a separate store is specified |
| EXP-12 | Which triggers a key-less tower may hold without being able to grief (T-4) | List each pre-signed transaction and when it becomes valid; test whether an early broadcast harms the member | Every allowed trigger is harmless when fired early, or is encrypted to its breach |
| EXP-13 | Provenance of the build server's bitcoind (S-11) | Check its hash against guix.sigs as CI does | Matches three signers; else replace it |
| EXP-14 | Does a sibling's exit change this member's payout (O-3) | Simulator: every sibling exit at every depth | This member's oracle amount and payout txids unchanged |

## 7. Design decisions in this document

`[OPTIONS] Status vocabulary — the audit has five states (with SPEC); this job asks for four — options: keep SPEC; fold it — choice: fold SPEC into PLANNED when a slice or PR owns it, else NOT PLANNED, and require a test on main for DEFENDED, so code without a test is never counted as a defence (fail closed) — revisit if the owner wants SPEC back.`

`[UNCLEAR] "Before Slice 2" against "before balances" — SLICES.md: Slice 2 is the first payment, so the two are close — options: one deadline; two — choice: two, with "before Slice 2" meaning before the first channel-engine PR merges (the gate, keys, chain checks) and "before balances" before any non-zero balance, because some items must be in place before channel code is written on top of them — revisit when Slice 2's plan is written.`

`[CRITICAL] The INTERIM gate as a merge blocker — SR 12; designer 1143/26 and 1242/1 (the inversion); no code on main — options: a CI test (HH-9) that blocks the first channel PR; rely on review — choice: the CI test, with a mutant proving it can fail — revisit at the #508 re-import, when INTERIM goes.`

`[DEVIATION] Towers before balances — main (ux/decisions.md 16h, PLAN.md) puts towers after 1.2.0; the owner approved the key-less tower on 2026-12-06; the designer's posts do not mention towers — options: keep the main schedule and refuse balances to members without a running watcher; towers before balances — choice: towers before balances (B-4 deadline), and until then refuse a balance to a member with no acknowledged tower and no running watcher (fail closed) — revisit when main's plan is amended or the owner keeps 16h's order.`

`[OPTIONS] Where hostile behaviour lives — P6a to P6g are switches in the test build — options: more switches; a separate hostile host binary; a message-level proxy — choice: switches in gazpacho-test for the host's own acts (consistent with P6, checked absent from release by release_build.py) and a separate regtest script for acts anyone can do (pins, publishing pre-signed transactions) — revisit if switches start to change production code paths beyond a guarded hook.`

`[OPTIONS] Expected-red tests for unbuilt features — options: write HH cases only when their feature lands; write them now as listed expected failures — choice: write each as soon as its switch can exist and list it as an expected failure naming the feature that turns it green, so every gap stays visible in ctest — revisit if expected failures hide real regressions.`

`[UNCLEAR] Free seats against the design-2 payout (H-5) — SR 14.2 makes a deposit a precondition; OD rec 7 keeps seats free in 1.0; the designer makes the host pay for silent members (1242/1, case 1) — options: deposit; joining minimum from the first payment; coin proof; invitation-only — choice: HH-8 measures the host's cost and asserts only the member's outcome; recommend invitation-only design-2 lobbies before balances and a minimum or coin proof before public lobbies — revisit with the owner's answer on seat cost.`

`[CRITICAL] One account controls repository, upstream and build server (S-1) — no spec position — options: as now; an unprivileged build identity, required review by a different human, signed commits — choice: the latter, deadline before balances, with a CI check that fails if the branch rules weaken — revisit when a second maintainer exists.`

`[DEVIATION] Upstream rotation must never be adopted (U-1) — upstream's experimental rotation hands member keys to the LSP and pays every output to the LSP; the designer has clients transfer their own funds (1143/1); OD Q4: no key handover in 1.0.0 — options: import upstream rotation after its fixes; build a co-signed close into the new factory — choice: our own co-signed close, and ban ladder_* now (compiled, unused) — revisit only after upstream's fixes have an independent review, and never for the key-handover form.`

`[UNCLEAR] Tower triggers on "certain conditions" (T-4) — owner 2026-12-06 wording; no specification — options: penalties only; penalties and payouts; any pre-signed transaction — choice: penalties only until EXP-12 shows another trigger is harmless when fired early (fail closed) — revisit after EXP-12.`

`[UNCLEAR] The held set after an old host-held backup (B-13) — option C covers penalty data only — options: extend the independent copy to every signed tree and payout; accept — choice: extend, subject to EXP-11 — revisit if the held set does not fit a tower blob.`

## 8. What this changes elsewhere

Nothing yet: this is a design document. Each "owe" in section 4 becomes a work item in the slice its deadline names. The coordinator records the decisions of section 7. TM gains one line linking here.
