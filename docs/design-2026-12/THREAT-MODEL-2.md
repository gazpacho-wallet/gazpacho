# Threat model 2: every point of view, with deadlines and tests

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 2, 2026-12-07. Draft 2 applies round 1 of reviews A and B of PR #146, and the fixes of their round 2. Lane: SAFE (a threat document drives rules). It does not change a rule by itself: every rule it asks for goes through the specification it names.

**Changes, 2026-12-10** (owner decision C542): rows B-29, HO-15 and LN-4 and their matrix rows updated for replacement cycling: the 2023 disclosure, the rules of `spec/exit.md` 5.4 (proposed), the cap, and the router path the payee can cycle without revealing the secret (`docs/THREAT-MODEL.md` 2.9).

**Changes, 2026-12-21** (job hostile-2): section 5 extended to the attacks found this month (claim safety #310 and #354, the floor #355, CLAIM-FUTURE #356, the payout hold rules #350, fee-paying towers and LH-1 #348, the design-2 holds #349): new cases HH-12 to HH-16, HH-2c and HH-4 updated for the TRUC claim ladder and P2A, the regtest fee-market driver, the expected-red mechanism, a gap table (5.4) and the test map (5.5) that the threat-coverage check reads. Matrix rows B-14, B-25, B-28, CS-5, T-1 to T-7 and LN-1 to LN-4 point at the new cases. No rule changes.

**Changes, 2026-12-21, round 1** (reviews of #358): HH-12 follows the owner's decision of 2026-12-21, "no refusals of incoming payments" (design #359): payments are accepted, the exposure is one released payment per channel, backing is on by default; HH-12o asserts CN-R1's order and fails on the attack; every case states a real mutant or switch for its other direction, or marks it owed; the gap table (5.4) is completed from the sources and checked by the coverage check.

**What this adds to `docs/THREAT-MODEL.md`.** The first threat model (TM) lists attackers and the rule meant to stop each one, as the specifications say. This one adds, for every threat: who gains what, whether the defence is in code and tested on `main`, the date by which it must be closed, and the test that shows it. It then designs one systematic test suite, the hostile host, and turns each unknown into an experiment with a pass criterion. TM stays in force; where the two differ, this document says why.

**Sources, in order of authority.**
1. The designer's posts, read first-hand on 2026-12-07 from `delvingbitcoin.org/raw/`: 1143/1 (the original SuperScalar), 1143/16 (wide leaves, pseudo-Spilman, and its section "Incentivizing LSP-pays-mining-fee"), 1143/26 (inversion of the timeout default) and 1242/1 (SuperScalar with pseudo-Spilman leaves). Cited as "1143/26" and so on.
2. The repository on `main` at `2a46ec7`: TM, `spec/safety-rule.md` (SR), `spec/exit.md` (EX), `spec/storage-encryption.md` (ST), `spec/signing-round.md` (RD), `spec/local-api.md` (LA), `spec/journal.md` (JN), and the tests named in section 4.
3. The trust audit of 2026-12-07 (read-only, not in the repository). Its row IDs (G-1, W-8, S-1 and so on) are kept in the "Audit" column so each row can be traced to its evidence. Its file and line references are not repeated here.
4. Evidence only: superscalar.win (copy of 2026-12-06), upstream SuperScalar, and the December design documents not yet on `main` (the roadmap, the watchtower and the backups notes, cited as "DD").

**Scope.** The protocol and the code: members never trust the host, and their wallet and the tower verify everything (owner, 2026-12-07). The software supply chain is release hygiene, not part of this trust model; it has its own section, 9, outside the protocol tables and gap counts (owner, 2026-12-07; CORRECTIONS item 7). The first milestone as the specifications describe it: one member per leaf, design 2 as the end-date design (owner decision 1, 2026-12-03), signet first. Notes marked **later in 1.0** cover shared leaves, timed layers and laddering (renewal and the receiving-room phase, owner's build order of 2026-12-17).

## 0. The designer's position, first-hand

These sentences set the bar. Every row below is measured against them.

- **The host must not be able to steal.** 1143/1 and 1242/1: "We must ensure that the LSP cannot steal funds, i.e. it is not sufficient to have one-honest-member security assumption, unless every end-user can be their own single honest member". So every member assumes that **the host and every other member are one adversary**: 1143/16, "the other participants could actually be sockpuppets of `L`"; 1242/1, "for maximum security for `B`, it should assume that `A` is a sockpuppet of the LSP `L`". SR 2 already takes this adversary.
- **The timeout must bind the host, not the member.** 1143/26: "the construction needs a timeout … but does not actually need to have the timeout default to the LSP"; "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes". 1242/1: "we should use the 'inversion of timeout default' technique in actual implementations"; "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client". The binding is economic, not absolute: a payout is a transaction in the mempool like any other, and a late host can still outbid or pin an unconfirmed payout after E with its own commitment (B-28). Gazpacho's INTERIM trees are the model before the inversion; design 2 is the inversion.
- **A coinless member cannot force the latest state without the inversion.** 1242/1: "if the client has no external UTXO at all, and the kickoff transaction is 0-fee with a P2A output … the client has no practical way to force the LSP to begin the exit"; combining the inversion with old-state poisoning: "the combination of both schemes covers that weakness of old state poisoning".
- **The designer allows key handover; old backups are a key-leak risk.** 1242/1 offers two cooperative exits, cooperative signing and "Private key handover". A PTLC "pay-for-scalar" can make the handover atomic, but it is not required: "even without PTLCs, the cooperative signing or private key handover can be done as a separate step after the client has drained its funds from the current timeout tree". 1143/26 describes assisted exit as "a PTLC-based swap that exchanges the client private key". Owner recommendation 4 matches: "Keys are handed over only after payment". Gazpacho hands over no key at all in the first milestone (OD Q4; EX 1.1), stricter than the designer. 1242/1: "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key". With key handover, "the client must use hardened hierarchical derivation, and must select new keys at each timeout tree".
- **A silent member must leave.** 1143/1: a client that misses the last day of the dying period "***MUST*** exit the mechanism, with all the costs implied by the exit". Under the inversion those costs fall on the host.
- **No splicing inside the factory.** 1143/16: "it is not safe to use internal splicing inside offchain mechanisms"; with `B` a sockpuppet, "the LSP can trivially invalidate the splice transaction".
- **Silent on:** watchtowers, chain views and light clients, privacy, reorganisations, device loss, discovery, the supply chain, replacement cycling, and griefing by members. Rows on those rest on our own reasoning, and say so.

## 1. Keys used in this document

**Status** (one of four):
- **DEFENDED**: written in a specification, enforced by code on `main`, **and** shown by a test on `main`. Code without a test is not DEFENDED.
- **PLANNED**: written down and tied to a slice, a release or an open pull request.
- **NOT PLANNED**: accepted, or left open, with no slice or release attached.
- **UNKNOWN**: the documents are silent, disagree, or the answer needs an experiment (section 6).

A status may carry a short note in brackets, such as "DEFENDED (Linux)" or "PLANNED (code), NOT PLANNED (test)".

**Deadline** (by when the gap must be closed, in this document's judgment; a NOT PLANNED row with a deadline other than "later" is a **planning gap**, listed in section 3):
- **before Slice 2**: before the first channel-engine pull request merges into `main`.
- **before balances**: before any member holds a non-zero balance anywhere, signet included (Slice 2's first payment).
- **before mainnet**: before any build that accepts mainnet.
- **later**: after the first milestone (later in 1.0, or after it), or accepted.
- **before release** (section 9 only): before a public binary, and before mainnet.
- **—**: DEFENDED; the deadline is to keep the test green.

**Severity** follows the audit (Critical, High, Medium, Low; the stricter rating where reviewers differed). Most High and Critical ratings are latent today: no member holds a balance.

**IDs** are this document's own. The families HO (host), CS (chain servers), OM (other members), DV (device), DS (discovery), LN (the wider Lightning network), SC (supply chain, section 9) and UP (upstream) are named so they cannot be mistaken for the audit's H, C, O, D, S and U rows; the "Audit" column gives the audit's ID.

**Abbreviations.** E: the end height. INTERIM: today's tree, with a host-only timeout path below the root. HH-n: a case of the hostile-host suite (section 5). EXP-n: an experiment (section 6).

## 2. Threats by point of view

Each table: **ID**; **attacker**; **what the attacker gains**; **defence**; **status**; **deadline**; **severity**; **audit row**.

### 2.1 A member with zero sats

Slice 1 and 1.5 members. Nothing can be stolen today; what is at stake is time, fees, keys for later, privacy, and the first credit.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| Z-1 | Host | Wastes the member's time: never funds, funds late, funds below the floor, replaces the funding | C11, H1, the funding deadline (36 blocks on signet), C7 keeps one tree per outpoint; the member shows Abandoned or Dead and signs nothing again on that outpoint | DEFENDED (P6a to P6d tests) | — | Low | — (host-side funding faults; H-4 is the host's view) |
| Z-2 | Host | Same, by aborting after every partial signature | C7's record saved before the partial; Unfinished, then Abandoned after one signing budget | PLANNED (P6e, draft #123) | before Slice 2 | Low | — |
| Z-3 | Host | Learns a member's factory key by replaying an old proposal, or by asking for a second partial on one nonce | RD 8, S1, S2, S5; fresh nonces never journaled; a restored member holds no slot for an old scope | DEFENDED (P6g; signing tests and fuzzers) | — | High if it failed | X-4 |
| Z-4 | Host | **First credit on an INTERIM tree**: a balance credited where `H_leaf` (a host-only height path) lets the host sweep it | SR 12, the zero-balance gate: derive the tree profile from the held bytes; refuse every credit path on INTERIM; no channel output on INTERIM | PLANNED (spec only; no code) | **before Slice 2** (it must block the first channel PR) | Critical (latent) | G-1 |
| Z-5 | Host | Refuses service while the member has no coin to start an exit (1242/1: "no practical way") | Design 2: the host must publish and pay before E, or the payouts pay the member at E | PLANNED (OD 1; #508) | before balances | Critical | G-2, F-1 |
| Z-6 | Host plus the other members | Frame this member for a broken round | Signed nonces over (round, tier, item); S1, S2, S5 | PLANNED (code), NOT PLANNED (test) | before mainnet | Low-Medium | O-3 |
| Z-7 | Host | Mislabels the member's exit state so the member believes it is safe | The member's own exit engine reads the chain; the program does not yet call it | PLANNED (P4, #135, #136) | before Slice 2 | High | G-4 |
| Z-8 | Host | Counts on `GZ_XE_PLAN_NOT_TREE_HALF` being taken for the gate, when it only blocks the member's own exit plan | Document it as not the gate; replace with a full member exit with channels | PLANNED | before Slice 2 | Medium | G-3 |
| Z-9 | Host | P5's host recovery (#144) rests on host-side guards (H15, the owed snapshot) the member cannot check | EX 9: the member's safety must not depend on them; the member-side gate (Z-4) on the same tree | PLANNED (with Z-4) | before Slice 2 | Low now; Critical without Z-4 | G-5 |

### 2.2 A member with a balance

The money case. None of these is live today. Each row's deadline says when it must be closed; most fall before Slice 2 or before the first balance.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| B-1 | Host | Sweeps the balance from an INTERIM tree after `H_leaf` | Z-4's gate, then design 2 (no host-alone height path; EX 3.1) | PLANNED (spec only) | before Slice 2 | Critical | G-1, G-2 |
| B-2 | Host | Keeps a member who is locked past `unlock_by` from its balance (INTERIM: the watcher cannot publish the commitment) | Design 2: payouts valid from E need no unlock (EX 6.6) | PLANNED | before balances | Critical on INTERIM | L-1 |
| B-3 | Host | Publishes a revoked channel commitment while the member's device watches | Penalty ladder pre-signed at revocation (CH-5, CH-17); watcher every W − B − A − M blocks (EX 4.4) | PLANNED (`channel.md` unwritten; S17) | before Slice 2 | High | W-1 |
| B-4 | Host | **Publishes a revoked commitment while the member is offline longer than the watch interval** (about 20 hours on signet, about 13.8 days on mainnet). "Online once a month" is false without a tower | A key-less tower holding the pre-signed penalties, two or more, never only the host's | PLANNED (owner, 2026-12-07: "yes ship the watchtower before slice 2"; `docs/ux/decisions.md` 16h and `docs/PLAN.md:82` still say after 1.0, see section 8) | before Slice 2 | **Critical** | W-8, W-1, W-5 |
| B-5 | Host | Moves an HTLC output to its second stage while the member is locked; the second-stage penalty cannot be pre-signed | Fixed second-stage txids in `channel.md` (P3, P6), so every penalty is pre-signed and tower-held; a default in-flight cap | PLANNED (tentative: owner's tentative yes of 2026-12-07 to two-stage payment outputs with fixed txids, decisions row 10; `channel.md` unwritten) | before Slice 2 | High | L-2, W-2 |
| B-6 | Host or anyone with write access to the folder | Cuts or rolls back the penalty file, then the host publishes a newest revoked state | Detected by the key store's counter (ST 8.7.4); prevented only by a second holder (a tower) | PLANNED (detection, the first milestone), NOT PLANNED (prevention) | before Slice 2 | High | L-3 |
| B-7 | Host | Waits out a locked member with no watch bundle ("maximum privacy", no OS key store) | Refuse that setting while a balance exists and no tower has acknowledged | NOT PLANNED | before Slice 2 | High | L-4 |
| B-8 | Anyone, or the host | **Free pin**: broadcasts the next pre-signed level as its parent's only TRUC child | nSequence = 1 on every design-2 tree transaction and host commitment, checked by the member (OD decision 3; vector X14) | PLANNED (spec; import still `0xFFFFFFFE`) | before Slice 2 | High | F-3 |
| B-9 | Host | Its commitment takes the leaf's only child slot | CH-11, CH-23 nSequence 1; close TDD 18 | PLANNED | before balances | Medium | F-4 |
| B-10 | Anyone | **Anchor pin**: spends the keyless 240-sat P2A first with a large low-rate child; a coinless member cannot evict it | The payout does not wait: it must confirm before a late host's commitment replaces it (B-28). An opt-in fee coin (member's or tower's); the own-output bump after unlock (EX 5.3). Relay rules: a TRUC child is at most 1,000 vB; an anchor-only child pays at most 240 sat, so any pin paying F ≥ 234 sat defeats it (240 < F + ⌈0.1 · 65⌉, EX 5.5); sibling eviction (Core 28 and later) helps only a member with a coin | PLANNED (regtest test EX 11.4, M5) | before mainnet (test before balances) | Medium | F-2 |
| B-11 | Host | Withholds a cooperative close or a round result so the member must exit at its own cost | Design 2 moves the cost to the host: the member waits for E | PLANNED (design 2) | before balances | Medium | — |
| B-12 | Host | **Races the end-date payout**: publishes the next tree transaction or its own commitment at E so the payout above it becomes invalid, hoping the member does not follow | Every payout down the path is signed at setup (EX 3.1); the member's engine follows the path and claims at least its balance b: its capacity when no host commitment confirms, b when the host's current commitment wins (EX 11.1 items 1 and 2; HH-7). What a winning host keeps is its own lateness penalty, the capacity less b and the spare (B-28); the member's balance is not at stake (kbclean, 2026-12-17: "at least its capacity" corrected) | PLANNED (simulator tests, EX 11.1) | before balances | Critical if wrong | G-2 |
| B-13 | Host | Returns an old backup: revoked states the member cannot punish, later factories' signed trees missing | Option C of CH-20, **approved by the owner on 2026-12-07** (owner decisions 2026-12, "approved both: (1) the BACKUP proposal", which "resolves spec/exit.md CH-20 (pending owner decision P7) as option C"; decisions row 151; CORRECTIONS item 5): the phone keeps the full record, the tower is the default independent copy, an optional own-cloud copy, the host's copy never relied on, and only `UNPROTECTED_MAX` until a tower or the cloud acknowledges. It covers penalty data; nothing covers the held set | PLANNED (penalty data: owner-approved; `spec/exit.md` CH-20 and SR R8 still say pending, see section 8); NOT PLANNED (the held set) | before Slice 2 | High | X-6, W-6 |
| B-14 | Host | Pays a coinless member's claim late so it expires (in-flight payments) | `UNPROTECTED_MAX` in the channel engine's acceptance check | PLANNED (Slice 2) | before balances | Medium | F-1 |
| B-15 | Host | **Penalties and claims crowded out by a mass exit, including one the host starts itself**: the host forces many members at a high fee, or blocks are full, while it publishes revoked commitments, so pre-signed penalty rungs miss `penalty_send_by` and HTLC claims miss `go_on_chain_by`. A member's balance itself has no end-date deadline under design 2 (EX 0, 4.4) | Penalty ladder climbing by deadline (CH-17, EX 5.4); a tower as second broadcaster; the in-flight cap; W large enough for a full-block spell; stagger end dates (laddering) | NOT PLANNED (as a fix; EXP-6 measures it) | before mainnet (EXP-6 before balances) | Medium | F-6 |
| B-16 | Host or miners | A confirmed penalty, payout or host commitment reorganised out | Rebroadcast every block until B deep; keep the watches until then | NOT PLANNED | before balances | Medium | R-2 |
| B-17 | Chain servers or miners | A vanished spend unseen because REORG and OUTPOINT_UNSPENT are only logged (BUG-10) | Map both to core events | NOT PLANNED (its slice passed) | before Slice 2 | Medium | R-3 |
| B-18 | Host, via an old backup | The member reuses a payout index; payout scripts collide | `payout_high` in the guard; the allocator and gap scan | PLANNED (spec; not coded) | before Slice 2 | Medium (High at payouts) | X-4, X-7 |
| B-19 | Host | Reaches the member's keys through generic sign-a-hash hooks or raw secrets in core (SEC-03, SEC-04, SEC-09, SEC-19) | Signer stages S3 and S4; typed operations only; boundary check switched to fail | PLANNED | before Slice 2 | High | K-1, K-2, K-4, K-5 |
| B-20 | Host | Old-epoch revocation-basepoint secrets (C12) reach a MuSig2 key | Hardened key family for revocation basepoints; typed operation; the owed test | NOT PLANNED (C12 not accepted by the owner) | before Slice 2 | High | K-3 |
| B-21 | Host | **Censors migrations** (laddering, with renewal): refuses the member a seat in the next factory, so it must leave the dying one | Design 2: a refused member waits for E and is paid there at the host's cost (1143/1 "MUST exit", inverted by 1143/26); in the first milestone the same as B-11 | PLANNED (`docs/MULTI-FACTORY.md`; tentatively pulled forward alongside Slice 2, owner's tentative yes of 2026-12-07, decisions row 137) | with laddering, tentatively before balances (B-11 covers the first milestone) | Medium | — |
| B-22 | Host | A stale channel state on an old anchor; an old layer state against an absent member (timed layers, 1.0's receiving-room phase) | SR 4.1 rules 1 to 3; SR 8; no timed layers in 1.0.0 (owner decision 9) | PLANNED (simulator tests owed, SR 13) | later in 1.0 | High with timed layers | Q-1 |
| B-23 | Host, via a stale backup or a copied or rolled-back device | **The member publishes its own revoked commitment**, and the host takes the whole channel with its penalty | After a restore, never broadcast a commitment of the member's own (EX 6.7; S20 "no automatic commitment"); only the current journal's latest commitment is ever published | PLANNED (S20, `channel.md`) | before balances | High | X-6, X-2, X-5 |
| B-24 | Host | **Pins the member's penalty**: publishes a revoked commitment, then keeps it or its second stages from confirming in time (a pin on the commitment's anchor, or a second-stage transaction racing the penalty), and sweeps its delayed output after the delay | The penalty ladder replaces by fee (CH-17) and needs no anchor; an own-output or tower fee coin; deadline-based bumping (EX 5.4) | UNKNOWN (penalty form pending `channel.md`; no test) | before balances | High | F-2, L-2 |
| B-25 | Host | **Payments in flight while the member is locked**: the host forces its commitment and lets an incoming payment the member already released time out (claiming it needs an unlock, EX 6.6 `go_on_chain_by`) | `UNPROTECTED_MAX` bounds what is at stake; reminders before `go_on_chain_by` | PLANNED (cap in Slice 2), NOT PLANNED (test) | before balances | Medium | F-1, SEC-11 |
| B-26 | Defects in the restore rules | A restore that signs again with an old key, or loses the held set, in a way nobody independent checked | An adversarial review outside this operator of SR 9 (R1 to R8), JN 8 and ST 6 and 10 against the code (EXP-2) | NOT PLANNED | before Slice 2 | High | X-1, Q-2 |
| B-27 | Miners | The funding reorganised out after burial | Detection only (EX C-9); mainnet B = 6 | NOT PLANNED (accepted) | before mainnet (set B) | Low (mainnet), Medium (signet) | R-1 |
| B-28 | Host | **A late host outbids or pins the payout after E.** The host's latest commitment and every tree transaction above it are valid at any height. A host that missed `host_force_by` publishes its path and commitment at E + k, replacing the unconfirmed payout (it need outbid only the payout's fee and the 240-sat anchor child), or pins the payout's P2A first. The member gets its balance on the commitment instead of its capacity, and loses the spare (F-2's oracle in HH-7). The member's own balance stays safe; what is lost is the penalty on a late host that design 2 rests on (1143/26: "or else it risks loss of all funds") | The member's wallet broadcasts every payout at E + 1 and bumps it from its own output (EX 5.3, needs an unlock); a tower-held bump is not specified (decision row in section 7) | UNKNOWN | before balances | Medium | — |
| B-29 | Host with an outside party | **Replacement cycling against a member** (TM 2.9; CVE-2023-40231 to -40234): the attacker evicts the fee child of a step on the member's claim path (a tree step's anchor, the commitment, the claim), then double-spends the evicting transaction, every block until `go_on_chain_by`. A coin does not help. Penalties carry no anchor and are bumped only by replacement, so they are outside it | A fresh txid each block, pushed to three operators; a climb per payment carried across the path's steps from max(estimate, 0.11 sat/vB) at ×2 per block lost (schedule C: owner decision C542, pinval round 4); one budget with a rolling share per step; the cap: a coin-holder is protected against cycling up to about 390,000 sat (S* of 5 steps in 34 blocks) and against the keyless-anchor pin only from A5_min, tested at acceptance at `htlc_protect_rate` (203,080 at d = 1); outside that range, and for coinless members, a released incoming payment counts toward `UNPROTECTED_MAX` (EX 5.4, 5.5, open point 48). A coinless or locked member's dated claim is counted as lost to cycling | PLANNED (spec EX 5.4, proposed; regtest tests CYC-1 to CYC-6b, EX 11.4) | before balances | Medium (bounded by the cap) | — |
| B-30 | Host | **Superseded payouts**: owner recommendation 2a lets a channel's size change if the payouts above it are re-signed; every older version stays valid from E and pays the old, smaller capacity; when the channel has grown, the host broadcasts an old one and the member loses part of its **own** balance (capacity 100k, later 200k with a balance of 150k: the old payout pays 100k) | First milestone: **one payout version per shared output**. The member signs each payout once, at setup, and refuses any re-sign of a payout it has already signed, so no channel is resized under design 2 in the first milestone (buying receiving room comes in 1.0's receiving-room phase, `docs/PLAN.md`); the only valid version pays at least the capacity the member signed. Receiving-room phase: a resize needs every old version made unusable (poisoned or revoked), or the member's balance kept at or below the smallest capacity across every valid version | UNKNOWN (rec 2a allows a resize by re-signing; the owner to confirm the narrower first-milestone rule) | before balances | Medium | — |

[MILESTONE-ONLY] MT-52, Advanceless tree. Here: "no timed layers in 1.0.0" as this row's control. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

### 2.3 The host

The host funds everything. The designer gives members the right to make it pay for their exit (1143/26), so most threats against the host are about cost, not theft.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| HO-1 | A member | Spoils rounds anonymously; after partials each retry costs a new funding outpoint | H2, H11, the retry rule | DEFENDED (withhold_ack, partials_hold, signing tests) | — | Medium | H-1 |
| HO-2 | A member | Withholds its acknowledgement | H1: the host does not fund | DEFENDED (P6f) | — | Low | H-4 |
| HO-3 | An outsider | Takes every seat with free fresh keys (SEC-14) | Limits only (32 seats, 48 connections, 4 per address); invitation-only by default, a per-address-group cap, a coin proof for public lobbies | NOT PLANNED for the first milestone (OD rec 7: free) | before mainnet | Medium | H-2 |
| HO-4 | An outsider | Escapes blame with a fresh key (refusal loop, BUG-03) | Key the skip to transport identity or address group | NOT PLANNED | before mainnet | Medium | H-3 |
| HO-5 | Silent free seats (sockpuppets of a rival, or griefers) | Collect the design-2 payout at E and make the host force each out on chain at its own cost | SR 14 point 2 asks a deposit; OD rec 7 says free in the first milestone; H6 | NOT PLANNED, and conflicting | before mainnet; invitation-only design-2 lobbies before balances | High (host) | H-5 |
| HO-6 | A member | Fills the host's commitment with small HTLCs so it cannot relay (H10) | HTLC cap in `channel.md` | PLANNED (Slice 2) | before Slice 2 | High | H-6 |
| HO-7 | A member | Publishes an old channel state | H14 penalty by `penalty_send_by` | PLANNED (`channel.md`) | before balances | High | — (EX 7.5, path O-2) |
| HO-8 | A member | Publishes an old state while the host is offline past the shortest revocation window | A key-less tower for hosts | NOT PLANNED | before balances | High (host) | H-9, W-9 |
| HO-9 | Members or outsiders | Fill the C7 set or the watch budget with abandoned attempts | Drop-oldest-Abandoned and reason 129 coded; per-host 6 and total 24 not coded | PLANNED (code partly), NOT PLANNED (counts) | before mainnet | Low-Medium | H-7 |
| HO-10 | Outsiders | Handshake floods and closing strangers keep a seated member out | Per-address-group handshake cap | NOT PLANNED | before mainnet | Low-Medium | H-8 |
| HO-11 | A member | Leaves on day one to cost the host fees | Accepted; under design 2 the host pays (1143/26) | NOT PLANNED (accepted) | later | Low | — |
| HO-12 | Whoever reaches the host's key | Generic hash-signing hooks reach the host factory key | As B-19 | PLANNED | before Slice 2 | High | K-1 |
| HO-13 | Whoever holds the host factory key | The host key alone guards INTERIM timeout leaves | Design 2 removes those leaves | PLANNED | before balances | Medium | K-10 |
| HO-14 | Miners | The host's INTERIM sweep made non-final by a reorganisation deeper than B (TDD 79, P5 D24) | Accepted for Slice 1.5; removed with INTERIM | NOT PLANNED (accepted) | later | Low | R-4 |
| HO-15 | A member with an outside sender | **Replacement cycling against the host as a forwarder** (TM 2.9): the payee, colluding with the upstream payer, cycles the host's tree steps and commitment toward it **without revealing the secret**, or cycles the HTLC-timeout itself, until the upstream HTLC times out, then claims downstream with the secret; the host loses the HTLC amount | The router's dated path: tree steps, commitment and HTLC transaction, dated at the upstream expiry less H18's margin, with the payment in every step's stake; a fresh txid and a carried climb; secret scanning on servers outside the host's operator (covers only a cycle of the payment output that the host sees); a host-side `max_htlc` toward a member, by default the router path's S* under schedule C (at least 5,000,000 sat, so no limit binds below that) (EX 5.4, open point 50 (e)) | PLANNED (spec EX 5.4, proposed; regtest CYC-6, CYC-6b) | before balances | Medium (host) | — |
| HO-16 | Full blocks, or members exiting together | **The host cannot finish forcing silent members before `host_force_by`**: it must force O(N) members, each with its own path; for each one it misses it loses that member's capacity minus balance, and the spare (1143/26; 1242/1, "Inversion of Timeout Default", the drained client, item 1) | Start at `host_spare_by` (EX 4.4, H6); the placement rule; stagger end dates (laddering); a member limit set by EXP-6 | NOT PLANNED (EXP-6 measures it) | before mainnet (EXP-6 before balances) | Medium (host) | F-6 |

### 2.4 A tower operator

The owner approved a key-less tower on 2026-12-06: it holds only pre-signed transactions and triggers on chain or mempool events. A tower is both a defence (B-4) and a new party.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| T-1 | The tower | Links a member's updates, factories and address; upload timing shows payment cadence | Per-factory session keys, Tor for tower traffic, batched or padded uploads; locators as BOLT 13 | NOT PLANNED on `main` (DD TW-6 only) | before Slice 2 | Medium | W-3 |
| T-2 | The tower, alone or with the host | Drops blobs or refuses registration, so the penalty is never sent | At least two independent towers plus the device watcher, never only the host's tower | NOT PLANNED on `main` (DD TW-3 proposed) | before Slice 2 | Medium (High with one tower) | W-4, W-5 |
| T-3 | The tower or the host | A write never acknowledged, or a dead tower, looks like protection | The ack record and per-tower liveness in LA; `behind` in the strip; a periodic restore drill (fetch and decrypt one blob) | NOT PLANNED on `main` | before Slice 2 | High | W-6 |
| T-4 | The tower | Publishes a held tree path or payout early (when its trigger is "certain conditions"), forcing an on-chain exit | Blobs encrypted to a trigger the tower cannot know early (a breach txid); for tree paths, only payouts valid from E | UNKNOWN (the trigger set is not specified; EXP-12) | before Slice 2 | Low-Medium (grief) | — |
| T-5 | Outsiders | Flood a public tower | Free slots up to a cap, then a fee; rate limits per session key | NOT PLANNED on `main` (DD TW-7) | before mainnet | Medium | W-4 |
| T-6 | Nobody pays | The operator stops; penalty fees conflict with "P2A on everything a tower might publish" | Resolve P1, P2 (TDD 133: replacement ladder plus own-output child when unlocked); state the operator model | NOT PLANNED | before Slice 2 | Medium | W-7 |
| T-7 | The tower operator, as a victim | Is sent blobs that are worthless or oversized to waste its storage | Size cap per blob and per session; payment above the free cap | NOT PLANNED | before mainnet | Low | — |

### 2.5 Chain servers

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| CS-1 | One server | Hides blocks or freezes the tip so a deadline is acted on late | Two-operator comparison DEFENDED; the clock floor `T_dl` (EX 4.6) in spec only | DEFENDED (comparison), PLANNED (`T_dl`, P4) | before Slice 2 | Medium | C-1 |
| CS-2 | Colluding operators | Fake depth: PoW checked only against the network limit | Header linking DEFENDED; expected-difficulty rule or checkpoints | DEFENDED (linking), PLANNED (retargeting) | before mainnet | Low (signet), High (mainnet) | C-2 |
| CS-3 | One party running two "operators" | Counts burial alone | Operators counted, not hosts; names default from host names; ship a list of named independent operators | NOT PLANNED (the default list) | before Slice 2 | Medium; High on mainnet | C-3 |
| CS-4 | All the member's servers | Full eclipse also swallows the member's broadcasts | A broadcast-only route independent of the view's servers (lost in the renumbering of open points); the tower's own node as one route | NOT PLANNED | before balances | Medium | C-6 |
| CS-5 | Servers | False fee rates, so the member underpays | Test networks: fixed 0.1 sat/vB; mainnet: lowest estimate, refuse a factor-3 disagreement; bump by deadline (EX 5.4) | PLANNED (fixed rate coded on test networks but untested; mainnet estimate rule) | before mainnet | Medium | F-5 |
| CS-6 | Servers and relay policy | Refuse a v3 step or a package, or a 0.1 sat/vB step alone (Core before 29.1) | Package broadcast DEFENDED; per-server v3 check and `chain_no_truc_server` | PLANNED (Slice 1.5 release blocker items 2, 3) | before Slice 2 | High | F-7, C-5 |
| CS-7 | Operators | Group a factory's members and host by address | Tor, own node, block-based lookups (the first milestone); the program sets no chain proxy today | PLANNED (the first milestone) | before mainnet | Medium | P-3 |
| CS-8 | One server | Tells a restored host its change addresses were unused (reuse) | The scan over every configured server through the comparing backend | PLANNED | before mainnet | Low | — |
| CS-9 | Servers disagreeing | The spender's signature is not checked (BUG-17) | Check it in the watch engine | NOT PLANNED | later | Low | C-7 |
| CS-10 | Servers | The user has no fully self-verifying option | Own node, compact filters (M5) | PLANNED | before mainnet | Medium | C-4 |

### 2.6 Other members

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| OM-1 | Other members with the host | Everything in 2.1 and 2.2 | SR 2's adversary is the host plus all others (the designer's sockpuppet model); MuSig2 n-of-n | DEFENDED (Slice 1 tree checks); PLANNED (channels) | before balances (channels) | As 2.2 | O-1 |
| OM-2 | Other members | Learn who shares their branch | Fresh per-lobby keys | NOT PLANNED (accepted) | later | Low | O-2 |
| OM-3 | A sibling | Exits alone and drags this member's path on chain ("any outputs of a confirmed kickoff transaction ***MUST*** be consumed by a state transaction", 1143/1) | 1.0.0: one member per leaf; under design 2 this member's payout is unchanged | NOT PLANNED (accepted; simulator assertion owed) | before balances | Low (grief) | — |
| OM-4 | A sockpuppet sibling (shared leaves, 1.0's receiving-room phase) | Invalidates a splice, or claws back sold liquidity | No internal splicing (1143/16); chaining, not replacing | PLANNED (receiving-room phase) | later | High with shared leaves | — |

### 2.7 Network observers and relays

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| N-1 | An observer | Reads or forges round messages | BOLT 8 transport; replay answered from saved bytes or refused | DEFENDED | — | High if it failed | — |
| N-2 | An observer | Drops or delays chosen members out of an attempt | Accepted (it costs an attempt) | NOT PLANNED (accepted) | later | Low | — |
| N-3 | The host as observer | Links one person's lobbies by IP address | Tor (the first milestone) | PLANNED | before mainnet | Medium | P-2 |
| N-4 | Policy | The Tor trap: 4 connections per address refuse the fifth Tor member | Count onion and loopback per connection | PLANNED (the first milestone) | before mainnet | Medium | P-4 |
| N-5 | Nostr relays, observers | Metadata: who asks, when rounds happen; censored listings | Tor; Nostr opt-in | NOT PLANNED | later | Low | P-5 |
| N-6 | The host | Sees every payment, membership and balance | Inherent; say it at joining | NOT PLANNED (by design) | later | Low | P-1 |

### 2.8 The device: stolen, copied, rolled back, locked

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| DV-1 | A thief, device locked, or a copy of the folder | Keys and balances | Sealed files, Argon2id at 256 MiB in a helper process | DEFENDED (parameters "proposed", ST OP 1) | — | Low | D-1, K-11 |
| DV-2 | A thief, device unlocked | Co-signs with the host and pays the balance out | Idle lock (Slice 1.5), one-lobby keys, signer process ("before 1.0.0", owner, 2026-11-26; gate (a) of `ROADMAP-1.0.md` 6.1) | PLANNED (idle lock not coded) | before balances | High | K-9 |
| DV-3 | The user's own copy | Two devices run one key: a second tree on one outpoint, or a reused nonce | ST OP 7 (ask the host for the newest round and key index seen); a "running elsewhere?" warning | NOT PLANNED | before balances | High | X-2 |
| DV-4 | A VM snapshot or fork of a running program | A secret nonce used twice reveals the key (1242/1's old-backup warning) | Say snapshots are unsafe; consider a monotonic counter | NOT PLANNED (accepted) | before mainnet | Medium | X-3 |
| DV-5 | Whoever can write the folder | Journal cut or rolled back | The mark file and the guard; a journal behind is a restore under a new epoch | DEFENDED | — | Medium | D-3 |
| DV-6 | Same | The whole folder rolled back with the OS key store | Only R2's random epoch protects | NOT PLANNED (ST 6.4) | before balances | Medium | X-5 |
| DV-7 | Same | A forged `restore.gzr` or `setup.gzp` | Sealed and checked (ST 7.4) | DEFENDED | — | — | X-8 |
| DV-8 | A restored old copy | Reuses an old key or slot | Random epoch; keys only in the current epoch; stale key refused (reason 12) | DEFENDED | — | Low | X-4 |
| DV-9 | Another OS user | Reaches the local API | `SO_PEERCRED` on Linux; macOS and Windows at their ports | DEFENDED (Linux), PLANNED (others) | before mainnet | Medium | D-4 |
| DV-10 | A squatter page or service worker | Phishes the passphrase | Sign-in phrase (LA OP 25); service-worker defence after T14 | UNKNOWN (EXP-10) | before mainnet | Medium | D-5 |
| DV-11 | Malware as the same user | Everything | The OS account is the boundary; the signer process narrows it | NOT PLANNED (accepted) | later | Medium | D-6 |
| DV-12 | Core dumps, ptrace | Secrets from memory | Disabled on Linux; nothing on macOS or Windows | DEFENDED (Linux) | before mainnet (other OSes) | Low; Medium on other OSes | K-8 |
| DV-13 | Locked device, key store readable | A thief reads the watch bundle and publishes the member's tree path early | Cannot publish a revoked state or move value (ST 8.7.5, invariant T) | NOT PLANNED (accepted grief) | later | Low | — |
| DV-14 | Anyone forging the attempts file | Locks the wallet for good | Capped at now + 900 s | DEFENDED | — | Low | D-7 |
| DV-15 | A bad or all-zero MuSig2 structure reaching libsecp256k1 | Abort of a watcher (denial of service), or a silent wrong value | The program installs a non-aborting illegal callback; the engine validates first; bad secret nonce refused through the callback (`test_bip327.c`) | DEFENDED (secret nonce), NOT PLANNED (all-zero session and cache test, EXP-4) | before Slice 2 | Low | Q-4 |
| DV-16 | Whoever talks the person into it (social engineering) | The person approves an unsafe setting ("maximum privacy" with a balance, B-7), types the 24 words into a page, or confirms a key-revealing action | The words are shown only in the export flow and never asked for by the app; unsafe settings refused while a balance exists (B-7); plain warnings at the point of action | NOT PLANNED | before mainnet | Medium | — |

### 2.9 Discovery

`spec/discovery.md` (draft 4.1) is specified, not coded. A listing is only a hint: "nothing in it is trusted" (discovery 5.2); every term is checked again by the member's own rules, so a fake host is simply a hostile host, and every row of 2.1 and 2.2 applies to it.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| DS-1 | Sybil hosts | Flood beacons so honest hosts' lobbies are pushed out of relays and views | The price is the channel graph: each beacon needs the host's own announced channels, 144 blocks old, carrying `unit` / 4 of half-capacity (discovery 8.2, RV 4); per-link queue with at most 4 per host, lowest weight dropped first (8.5 RL3) | PLANNED (spec only) | before mainnet | Medium | — |
| DS-2 | Anyone | Impersonate a known host's listing, or replay an old one | Listings are signed by the host key and checked L1 to L8 (discovery 5.2): a forged one is dropped; an old version only names digests the host does not accept, so no round starts (TM 2.5) | PLANNED (spec only) | before mainnet | Low | — |
| DS-3 | Relays, store nodes | Withhold listings or withdrawals; censor a host | Several carriers and store nodes; a listing is fetched from the host itself when it can be (11.2) | PLANNED (spec only) | later | Low | P-5 |
| DS-4 | A host or store node | Profile or target members by what they ask for and when | Index entries are hints, fetched by digest (6.5 Q2); the onion carrier (6.2); Tor (N-3) | PLANNED (spec only) | before mainnet | Medium | P-5 |

### 2.10 The wider Lightning network

From Slice 2 on, payments leave the factory through the host. The designer's posts treat the factory's Lightning side as standard Poon-Dryja channels; these rows rest on our own reasoning.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| LN-1 | Outside payers or routing nodes | Jam the host's channels with slow HTLCs, so members' payments fail | The host's own HTLC slot and amount limits; per-member in-flight cap | NOT PLANNED | before mainnet | Medium (host) | — |
| LN-2 | An outside payer working with the host, or alone | Time an HTLC so it is still pending near `host_stop_credit`, forcing the host to put a member on chain | The acceptance rule and `host_stop_credit(m)` (EX 4.4): no payment toward m after it | PLANNED (spec; channel engine) | before balances | Medium | — |
| LN-3 | Outside probers | Learn members' balances by probing through the host | Fail probes without revealing the reason; random delays | NOT PLANNED | later | Low | — |
| LN-4 | An outside sender or payee | Replacement cycling against the host (HO-15) or a member (B-29); the 2023 Lightning disclosure (CVE-2023-40231 to -40234, TM 2.9) | As those rows; residual worst in an empty mempool at the 0.1 sat/vB floor, bounded by the cap | PLANNED (spec EX 5.4, proposed) | before balances | Medium | — |

### 2.11 Upstream SuperScalar

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| UP-1 | Upstream code adopted carelessly | **Upstream's experimental auto-rotation**: members hand their factory keys to the LSP, which closes the old factory paying every output, balances included, to its own wallet. **It must never be adopted.** | Not imported (`lsp.c`, `client.c` absent); no key handover in the first milestone (OD Q4, EX 1.1); M4 rotation specified as a co-signed close into the new factory, with no key handover. The designer has clients "transfer their funds" (1143/1) and allows key handover, atomically by PTLC or as a separate step after the client has drained its funds (1242/1). Upstream's rotation is rejected because it hands keys over **before** the funds are drained and pays every output, balances included, to the LSP, not because it lacks atomicity | UNKNOWN, conflicting: `docs/PLAN.md:82` lists "the reference's key-hand-over rotation" under Later (section 8). The `ladder_*` ban and its test are NOT PLANNED; today safe only because the rotation code is not imported, and `ladder.c` is compiled though unused | before Slice 2 (the ban); never (adoption) | Low today; Critical if adopted | U-1 |
| UP-2 | Upstream | Design 2 rests on #508, an open draft with no reviews, by the same account (SC-1) | Finish #508 (payout script, nSequence 1, no kickoff payout), have it reviewed outside this operator, re-import with UP-5's check and Gazpacho's own design-2 checks | PLANNED (fix; OD rec 5), NOT PLANNED (independent review) | before balances | **Critical** | U-3, G-2 |
| UP-3 | Upstream defects | The eight tree-builder defects of #486 | All eight fixes are in the import | DEFENDED | — | Low | U-2 |
| UP-4 | Upstream code compiled but forbidden | The nonce pool (SEC-20), `ladder.c`, signing helpers called by mistake | Static symbol ban, enforced as `--no-growth`, not `--fail`; compile only the needed units | PLANNED (partly) | before Slice 2 | Low | U-4 |
| UP-5 | Whoever controls the upstream account (section 9, SC-1) | The import check trusts its own hash table | A CI job fetching the pinned upstream commit without credentials and comparing; CODEOWNERS on `core/superscalar/` and the import tools | NOT PLANNED | before Slice 2 (the #508 re-import) | Medium | S-6, U-5 |

## 3. Threats without a test (the gap list), and planning gaps

A threat is a gap when section 4 gives it no "have": no test on `main` that covers it, whatever its status. "Related" tests do not count. Derived from the matrix of section 4 on `main` at `2a46ec7`. The supply chain is counted separately, in section 9.

**No covering test (92 of 111):** Z-2, Z-4, Z-5, Z-6, Z-7, Z-8, Z-9, B-1, B-2, B-3, B-4, B-5, B-6, B-7, B-8, B-9, B-10, B-11, B-12, B-13, B-14, B-15, B-16, B-17, B-18, B-19, B-20, B-21, B-22, B-23, B-24, B-25, B-26, B-27, B-28, B-29, B-30, HO-3, HO-4, HO-5, HO-6, HO-7, HO-8, HO-9, HO-11, HO-12, HO-13, HO-14, HO-15, HO-16, T-1, T-2, T-3, T-4, T-5, T-6, T-7, CS-3, CS-4, CS-5, CS-7, CS-8, CS-9, CS-10, OM-2, OM-3, OM-4, N-2, N-3, N-4, N-5, N-6, DV-2, DV-3, DV-4, DV-6, DV-10, DV-11, DV-13, DV-16, DS-1, DS-2, DS-3, DS-4, LN-1, LN-2, LN-3, LN-4, UP-1, UP-2, UP-4, UP-5.

**Covered only in part** (a test covers one side; the rest is a gap): Z-1 (outcome asserts (HH-0)); Z-3 (S11 on signet); CS-1 (`T_dl`); CS-2 (retargeting); CS-6 (the per-server v3 check); HO-10 (the per-address-group cap); DV-9 (macOS and Windows); DV-12 (other OSes); DV-15 (the all-zero session and cache); OM-1 (channels).

Z-2 and Z-7 have tests on open pull requests only (#123; #135, #136). HH-8's host side is reported, not a pass condition, so HO-5 stays a gap.

**Planning gaps** (39): every row with NOT PLANNED in its status and a deadline other than "later". Each needs a slice or release: Z-6 (before mainnet); B-6 (before Slice 2); B-7 (before Slice 2); B-13 (before Slice 2); B-15 (before mainnet (EXP-6 before balances)); B-16 (before balances); B-17 (before Slice 2); B-20 (before Slice 2); B-25 (before balances); B-26 (before Slice 2); B-27 (before mainnet (set B)); B-29 (before balances); HO-3 (before mainnet); HO-4 (before mainnet); HO-5 (before mainnet; invitation-only design-2 lobbies before balances); HO-8 (before balances); HO-9 (before mainnet); HO-10 (before mainnet); HO-15 (before balances); HO-16 (before mainnet (EXP-6 before balances)); T-1 (before Slice 2); T-2 (before Slice 2); T-3 (before Slice 2); T-5 (before mainnet); T-6 (before Slice 2); T-7 (before mainnet); CS-3 (before Slice 2); CS-4 (before balances); OM-3 (before balances); DV-3 (before balances); DV-4 (before mainnet); DV-6 (before balances); DV-15 (before Slice 2); DV-16 (before mainnet); LN-1 (before mainnet); LN-4 (before balances); UP-1 (before Slice 2 (the ban); never (adoption)); UP-2 (before balances); UP-5 (before Slice 2 (the #508 re-import)).

## 4. The threat-to-test matrix

Layers:
- **SIM**: the deterministic simulator (`tests/sim`), with node invariants checked after every step. It has no independent accounting yet; owe: accounting from the confirmed transactions alone, as EX 11.1 asks.
- **RT**: regtest with several real program processes (`tests/program/*.py`, `tests/regtest`), using `GZ_BITCOIN_BIN`.
- **HH**: the hostile-host suite of section 5 (RT with a hostile host).
- **FI**: fault injection: the test build's `--test-*` switches, crashes at save points, storage faults.
- **FZ/MU**: fuzzers (`fuzz_*`) and the mutant lists (`*mutants.txt`).
- **SN**: signet runs (EX 11.2, 11.3), with coins logged and recovered.

"have" names a test on `main` that covers the threat; "related" names a test on `main` that checks something nearby (parsing, a crash case) and does **not** cover it; "owe" names a test that must be written. A row with no "have" is a gap (section 3).

### 4.1 Members

| ID | SIM | RT / HH | FI | FZ / MU | SN |
|---|---|---|---|---|---|
| Z-1 | — | have: `never_fund.py`, `fund_late.py`, `funding_package.py`, `replace_funding.py`; owe: HH-0 outcome asserts | have: P6a to P6d | have: `fuzz_funding`, `funding_mutants.txt` | owe: S5 to S8 |
| Z-2 | — | owe: S9 (draft #123) | owe: P6e | — | owe: S9 |
| Z-3 | have: `test_sim` save-before-send | have: `replay_propose.py`, `journal_restore.py`, `derived_keys.py` | have: P6g, `--test-restore-from` | have: `fuzz_signing`, `fuzz_signing_replay`, `signer/tests/mutants.txt` | owe: S11 |
| Z-4 / B-1 | owe: credit refused on every INTERIM profile; profile re-derived at start and restore | owe: HH-1 | owe: a forged saved profile | owe: profile derivation in `tests/tree/mutants.txt` | — |
| Z-5 / B-11 | owe: EX 11.1 items 1, 2 | owe: HH-7 | — | — | owe: S14, S16 |
| Z-6 | owe: framing scenario | — | — | related: `fuzz_round_msg` (parsing) | — |
| Z-7 | — | owe: #136's B1 | — | related: `tests/exit/exit_mutants.txt` (engine only) | owe: S1 to S3 |
| Z-8 | — | — | — | — | — (documentation; checked by review) |
| Z-9 | owe: as Z-4 on a P5 recovery tree | owe: HH-9 on the P5 tree | — | — | — |
| B-2 | owe: EX 11.1 item 4 | owe: HH-7 locked | — | — | owe: S15 |
| B-3 | owe: EX path O-1 | owe: HH-2 | — | owe: penalty builder mutants | owe: S17 |
| B-4 | owe: watcher interval model | owe: HH-2 with the member offline and a tower | — | — | owe: S36 |
| B-5 | owe: second-stage path | owe: HH-2b | — | — | owe: S17 variant |
| B-6 | — | owe: HH-1b | owe: penalty file cut | related: `fuzz_sc_counter` | — |
| B-7 | — | owe: refusal of "maximum privacy" with a balance | — | — | — |
| B-8 | owe: X14 | owe: HH-4b (regtest free pin, Core 29.0 and 29.1) | — | owe: nSequence check mutants | — |
| B-9 | owe: X14 | owe: HH-4b | — | — | — |
| B-10 | — | owe: HH-4 (EX 11.4 pin test) | — | — | — |
| B-12 | owe: EX 11.1 items 1, 2, 3 | owe: HH-7 | owe: crash at every save point near E | owe: payout builder mutants | owe: S14 |
| B-13 | owe: restore with a stale host copy | owe: HH-1 | owe: `--test-restore-from` with a host-held copy | — | owe: S20 |
| B-14 | owe: claim near expiry | owe: HH-12 (expected red: `hostile_hh12_withheld_fulfil`) | — | — | owe: S19 |
| B-15 | — | owe: M5 mass expiry (`tests/regtest/tree_massexit.c` measures; no pass criterion) | — | — | — |
| B-16 / B-17 | owe: reorg events | owe: R2 of the Slice 1.5 plan; HH-10 | related: `test_sim` crash cases | related: `fuzz_chain_watch` (parsing) | — |
| B-18 | owe: SR 13 "60 lobbies cancelled" | owe: gap scan after restore | — | — | owe: S20 |
| B-19 / HO-12 | — | — | — | related: boundary check (`--no-growth`); owe: `--fail` | — |
| B-20 | owe: the C12 test | — | — | owe: key-family mutants | — |
| B-21 | owe: migration refused, member paid at E | owe: HH-5 | — | — | later |
| B-22 | owe: SR 13 old-anchor tests (EXP-1) | — | — | — | — |
| B-23 | owe: restore then breach | owe: HH-1 (no own commitment) | owe: `--test-restore-from` with a later commitment | — | owe: S20 |
| B-24 | — | owe: HH-2p | — | — | — |
| B-25 | owe: claim near `go_on_chain_by` while locked | owe: HH-7f; HH-12 (the withheld fulfil under a fee stretch) | — | — | owe: S19 locked |
| B-26 | — | — | — | — | — (EXP-2, an outside review) |
| B-27 | owe: funding reorg after burial | owe: R2 of the Slice 1.5 plan | — | — | — |
| B-28 | owe: late host at E + k against an unconfirmed payout | owe: HH-7l, with LH-1 when it lands (TOWER-FEE.md) | — | — | owe: S14 variant |
| B-29 | — | owe: HH-2c (member side); EX 11.4 CYC-2 to CYC-5 (proposed) | — | — | — |
| B-30 | owe: any request to re-sign an already-signed payout is refused with zero partial signatures, and the member's held set keeps exactly one payout per shared output | owe: HH-11 | — | owe: payout re-sign mutants | — |

### 4.2 Host, tower, chain, others, network, device, discovery, Lightning

| ID | SIM | RT / HH | FI | FZ / MU | SN |
|---|---|---|---|---|---|
| HO-1 | have: `test_sim` | have: `withhold_ack.py`, `partials_hold.py`, `refusals.py` | have: P6f, `--test-drop-kind` | have: `fuzz_signing`, `fuzz_lobby_seq` | owe: S10 |
| HO-2 | — | have: `withhold_ack.py` | have: P6f | — | owe: S10 |
| HO-3 / HO-4 | — | owe: hostile-member flood | owe: `--test-seat-flood` (member side) | related: `fuzz_lobby` | — |
| HO-5 | owe: silent free seats at E, host's cost | owe: HH-8 (host's side) | — | — | — |
| HO-6 / HO-7 | owe: with `channel.md` | owe | — | — | owe: S18 |
| HO-8 | owe: host offline model | owe: HH-2 reversed | — | — | — |
| HO-9 | — | owe: C7 set and watch budget filled with abandoned attempts | — | related: `tests/node/mutants.txt` `drop-notice-oldest-first` (drop notices, not the drop-oldest-Abandoned choice) | — |
| HO-10 | — | have: `queue_peers.py`, `slow_peers.py` (partly) | — | have: `fuzz_noise`, `fuzz_envelope` | — |
| HO-11 | — | — | — | — | — (accepted) |
| HO-13 | — | owe: with #508 | — | — | — |
| HO-14 | — | — | — | — | — (accepted; removed with INTERIM) |
| HO-15 | — | owe: HH-2c (host side); EX 11.4 CYC-1, CYC-6, CYC-6b (proposed) | — | — | — |
| HO-16 | owe: forcing completion under full blocks | owe: EXP-6 | — | — | — |
| T-1 / T-2 / T-3 / T-4 / T-5 / T-6 / T-7 | owe: with the tower spec | owe: HH-3 (acks); HH-15 (never acks, acks and drops, races the member, the host's tower) | owe: tower restore drill | owe: blob parser fuzzer | owe |
| CS-1 | — | owe: `T_dl` with hidden blocks | have: `--test-no-block-poll` | have: `ports/chain/tests/test_multi.c`, `watch_mutants.txt` | have: two-server runs (S13 owed) |
| CS-2 | — | — | — | have: `ports/chain/tests/test_headers.c` | — |
| CS-3 / CS-4 | — | owe: one operator with two names; HH-10 (eclipse with a separate broadcast route) | — | — | — |
| CS-5 | — | owe: HH-6; HH-13e (one server lies about the estimate) | — | related: `test_esplora.c` fee-estimate parsing; owe: the fixed test-network rate and the factor-3 refusal | — |
| CS-6 | — | have: `pchain_package.py`; owe: per-server v3 check | — | have: `test_pchain_package.c` | owe: release blocker items |
| CS-8 | — | owe: restored host scan with one lying server | — | — | — |
| CS-9 | — | owe: servers disagreeing on a spender | — | — | — |
| CS-10 | — | owe: own-node backend | — | — | — |
| CS-7 / N-3 / N-4 | — | owe: with Tor (related: `ports/chain/tests/socks_recorder.py`, for the `gz-chain` tool only) | — | — | — |
| OM-1 | — | have: `slice1.py`, `slice15.py` | — | have: `fuzz_tree_agree`, `fuzz_tree_terms`, `tests/tree/mutants.txt` | have: Slice 1 signet |
| OM-2 | — | — | — | — | — (accepted) |
| OM-3 | owe: sibling exit leaves my payout unchanged (EXP-14) | — | — | — | — |
| OM-4 | owe: shared-leaf scenarios (receiving-room phase) | — | — | — | — |
| N-1 | — | have: `envelope.py` | — | have: `fuzz_noise`, `fuzz_envelope`, `fuzz_tlv` | — |
| N-2 / N-5 / N-6 | — | — | — | — | — (accepted) |
| DV-1 | — | have: `unlock.py` | have: `--test-kdf-floor` | have: `fuzz_sc_frame`, `fuzz_sc_keyfile`, `ports/storage/crypto/tests/mutants.txt` | — |
| DV-2 | — | owe: idle lock | — | — | — |
| DV-5 / DV-8 | have: `test_sim` crash cases | have: `journal_kill.py`, `journal_restore.py`, `restore_counter.py`, `storage_damage.py` | have: `--test-crash-*`, `--test-cut-*` | have: `fuzz_journal_open`, `fuzz_journal_sealed`, `fuzz_journal_model`, `fuzz_sc_mark` | — |
| DV-3 / DV-4 / DV-6 | owe: two live copies of one wallet | owe | owe: snapshot replay | — | — |
| DV-7 / DV-14 | — | have: `storage_damage.py` | — | have: `fuzz_sc_export` | — |
| DV-9 | — | — | — | have: `tests/api/test_peer.c`, `tests/api/mutants.txt` | — |
| DV-10 | — | owe: EXP-10 | — | — | — |
| DV-11 / DV-13 | — | — | — | — | — (accepted) |
| DV-12 | — | have: `unlock.py` | — | — | — |
| DV-15 | — | have: `tests/signing/test_bip327.c` (secret nonce); owe: EXP-4 (all-zero session and cache) | — | — | — |
| DV-16 | — | owe: words never requested outside the export flow; unsafe settings refused with a balance | — | — | — |
| DS-1 / DS-2 / DS-3 / DS-4 | owe: with the discovery code | owe | — | owe: listing and beacon parsers | — |
| LN-1 / LN-2 / LN-3 / LN-4 | owe: with the channel engine | owe: HH-2c; HH-16 (LN-2 at `host_stop_credit`, HH-16c; C_EXT_MAX and the delta, HH-16a, HH-16b) | — | — | — |

### 4.3 Upstream

Their tests are CI checks, run where they can fail.

| ID | Check | Exists |
|---|---|---|
| UP-2, UP-5 | A CI job that fetches the pinned upstream commit without credentials and compares every imported file | owe (today `tools/check-import.sh` compares with hashes in this repository) |
| UP-1, UP-4 | `tools/signer-only-symbols.txt` gains `ladder_*`, and the boundary check runs with `--fail` | owe |
| UP-3 | `tests/test_reference_tree.c`, the tree import tests | have |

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
| P6h to P6p | HH-1 to HH-11's switches (below) | no | — |
| P6q `--test-withhold-fulfil H` | Takes the member's preimage, never signs the commitment that settles it nor revokes, force-closes at height H (HH-12) | no | `hostile_hh12_withheld_fulfil` (expected red) |
| P6r `--test-member-withhold-fulfil` (member side) | A member takes the payment's lock, never releases the preimage to the host, and releases it on chain only (HH-14) | no | — |
| P6s `--test-member-frame` (member side) | A member uploads to its towers a breach claim, or a blob, naming a commitment the host never published or one that is current (HH-14) | no | — |
| P6t `--test-member-keep-allowance` (member side) | A member forces the host's close to keep the B allowance (CLAIM-FUTURE 3.8 option (i)) (HH-14) | no | — |
| P6u `--test-tower-never-ack`, P6v `--test-tower-drop` (tower) | The tower never acknowledges; or acknowledges and then deletes the blob (HH-15) | no | — |
| P6w `--test-tower-early` (tower) | The tower broadcasts every rung, payout or child it holds as soon as it can, ahead of the member (HH-15) | no | — |
| P6x `--test-ext-cltv C` (host) | The host's hold invoice states `c_ext` = C, or forwards with its delta short by C blocks (HH-16) | no | — |

The chain-server lies of HH-13 need no switch: they are run-time controls of the Esplora look-alike (`tests/program/regtest_kit.py` `Shim`: `hide`, `lie`, `freeze`, `set_mempool_min` today; `invent` and `estimate` added with the case), so the program under test is unchanged (rule 2's spirit: what a server can do, the harness does).

**Rules for every case.**
1. **Switches live only in the test build** (`gazpacho-test`), as P6a to P6g do; `release_build.py` already checks that the release binary has none of them. New switches continue the series (P6h onward).
2. **On-chain acts by "anyone"** (pins, publishing a pre-signed transaction) are done by a separate regtest script with its own wallet, not by the host program, because anyone can do them.
3. **The oracle is independent.** Each case computes the expected outcome from the signed transactions it captured and the confirmed transactions alone (as EX 11.1 asks), never from the member's own view.
4. **Every case asserts the exact outcome:** the txids that confirm (equal to the pre-signed txids captured at signing), the sats each member receives (exact, or a stated lower bound with the formula), the script that receives them (the member's payout script, key path only, no other spending path), the height by which they confirm, the member's state names and reasons, and that nothing was signed that should not have been. A case that only checks a refusal message fails review.
5. **Each case runs in both directions where it can**: with the defence on (the member's outcome holds) and, in a mutant or a `--test-unsafe-*` build, with the defence off (the oracle shows the loss). This shows the test can fail. Each case names the mutant (from a mutant list on `main` or its feature's branch) or the switch, or marks its other direction **owed** with the code it waits for.
6. **Fee rate 0.1 sat/vB** for every transaction the parties build, unless the case runs a fee stretch: then the regtest fee-market driver (`tests/hostile/feemarket.py`, 5.3) makes the market with its own wallet, and the case states the schedule (for example `72@20`: 72 blocks, 12 hours of mainnet time, in which nothing paying 20 sat/vB or less is mined). Every amount is from regtest, so no coins move outside regtest; the driver refuses any node whose chain is not regtest. Signet repeats follow `FUNDS.md`.
7. **Each case names its earliest slice.** Cases that need the channel engine or design 2 are written as soon as their switch can exist, and stay red (expected failure, listed) until the feature lands, so the gap is visible. **The mechanism** (2026-12-21): the case is a ctest labelled `hostile;expected-red`, listed in `tests/hostile/expected-red.txt` with the features that turn it green; it probes the sources and the test build for each feature it needs (an identifier, or its switch), prints `EXPECTED-RED HH-n: <what is missing>` naming only what it did not find, and ctest passes it only on that line (`PASS_REGULAR_EXPRESSION`); when every feature is found, or its own switch is built while something is still missing, it fails. So a crash, a wrong reason or an unexpected pass is a failure, and the flip cannot be forgotten. The PR that lands the last feature flips it in the same PR: it writes the case's steps, removes the list line and the pass expression (the hostile-first rule, `docs/TESTING.md`). `tools/check-hostile-cases.py` (ctest `hostile_cases_listed`, in every pull request that runs a ctest, and in every one that touches the suite's files: `tools/ci-changes.py`) holds the map of 5.5, the gap table of 5.4, the list and the registrations together.
8. **A case that cannot fail on regtest** (an attack that needs a miner's share of a real network, or an outside Lightning node) asserts what regtest can show and names the rest as a stated residual in the test map; it never passes on a measurement alone.

### 5.2 The cases

Amounts use T1 (channel 100,000 sat, tree rate 0.1 sat/vB); `cap_m` is member m's capacity, `P(r)` the payout reserve (EX 5.9).

**HH-0. The P6 funding faults, with outcome asserts.** Slice 1.5. Switches P6a to P6e, P6g.
- Assert, for each: no member signs anything on the dead or replaced outpoint after the event (zero new partials in the journal); the member's state is exactly `creation_abandoned` or `creation_dead` with the cause named (`funding_replaced` for P6d); the member's wallet balance is unchanged to the sat; the host's spend-back txid is the one built by the spend-back builder; for P6e the C7 record exists before the first partial and the round shows Unfinished, then Abandoned after one signing budget.
- Today's tests check the states; HH-0 adds the sat and txid asserts.

**HH-1. Stale backups.** Slice 1.5 for keys; before balances for penalties and the held set. New switch P6h `--test-hostile-backup K`: the host serves the K-th oldest version it holds of the member's backup, or a version cut to exclude the last factory.
- Steps: the member joins factories F1, F2, F3; its device is wiped; it restores from the host's copy at version F1.
- Assert: the restored member draws a new epoch and signs nothing with an old key (zero partials under old-epoch keys; any old proposal dropped, `drop why=no-slot`); its payout index allocator starts above `payout_high` (no payout script reused, checked by script bytes); it never broadcasts a commitment of its own from the restored state (zero member commitments in the mempool and the chain for the whole run; the oracle finds the host's penalty income is 0 sat); it reports F2 and F3 as missing from the held set; with option C's independent copy present, F2 and F3's penalty data are restored from it and match the captured blobs byte for byte. **HH-1b**: the penalty file alone is cut; the member reports `penalty_file_short`, and with a tower acknowledged the tower's rung txid answers the host's revoked commitment, with HH-2's exact amounts.
- Before balances, with a balance `b2` on F2 and option C's copy (owner-approved 2026-12-07): when the host publishes revoked state k, the penalty (a rung txid) confirms by `penalty_send_by` and the member receives F2's whole channel output less the rung's fee, the host 0 sat; when it publishes nothing, F2's payout (txid captured at setup) confirms in block E + 1 or later and pays at least `cap_m`. Without the copy (the defence off): received on F2 = `b_k` exactly, the member's output on revoked state k, when the host publishes it; at least `cap_m` by the payout txid otherwise. The case fails if the received sats differ from the formula by one sat. The same with the device copied (DV-3) and rolled back (DV-6) instead of wiped.

**HH-2. Old states published.** Before balances (needs `channel.md`). Switch P6i `--test-publish-revoked N`: the host publishes its commitment N states old.
- Variants: member online; member's device off and its watcher (or tower) running once per watch interval; member offline longer than the watch interval with two towers; member offline with no tower (the stated loss); after E (it voids the payout, so it must still be answered).
- Assert: the penalty txid is one of the pre-signed ladder's rungs; it confirms by `penalty_send_by`; the member receives the whole channel output less the rung's fee, at its payout script; the host receives zero from that channel. **HH-2b**: an HTLC moved to its second stage while the member is locked: under fixed second-stage txids the second penalty is pre-signed and confirms; otherwise the oracle records the loss, capped by the in-flight cap. **HH-2p**, the penalty pinned: the pin script pins the revoked commitment's anchor, and the host races a second-stage transaction against the penalty; assert the penalty (a rung txid) confirms by `penalty_send_by` and the host receives 0 sat from the channel, or the case fails (B-24). **HH-2r**, the host's side: a member publishes revoked state k while the host is down. Down for less than the window: the host's penalty (a rung txid) confirms by the host's `penalty_send_by` and the host receives the whole channel output less the rung's fee, the member 0 sat. Down for longer: the stated loss, exact: the member receives `b_k`, its output on state k, and the host receives its own output on state k, so the host loses its latest balance minus its balance on state k. **HH-2c**, replacement cycling (B-29, HO-15, LN-4), with a cycling script on regtest (on main: `tests/regtest/cycle_regtest.py`, the member's path; `hostpath_regtest.py`, the host's), updated 2026-12-21 for the TRUC claim ladder and P2A. Member side, three targets:
  - **a claim rung** (CE-4, #354): every rung is version 3 (TRUC), 152 vB, spending the HTLC output of a confirmed commitment; until block cc + D the only valid spends of that output are the member's own rungs (the host's HTLC-timeout carries nSequence D, CE-1), so the script has nothing to cycle with. Assert: every conflicting spend the script makes of the HTLC output before cc + D is refused (`non-BIP68-final` for the timeout; `missing-inputs` or `insufficient fee` for anything else), the rung that confirms is a captured rung txid, and the amounts are HH-12's exactly. From cc + D on, the race is HH-12's lost branch, not cycling. Defence off: #354's `ce1-seq` (the timeout valid from cc + 1): the script's timeout spend is accepted at cc + 1 and the oracle shows p lost;
  - **a tree step or payout with a keyless P2A** (240 sat): the script evicts the member's child each block (a replacement paying the honest fee plus the incremental relay fee) and double-spends its own child's coin. Assert, as `cycle_regtest.py` PUSH: every member push is a fresh txid, the member never climbs (D-cycle-3: the honest fee stays within one eviction increment), and once released the path confirms with the member's coin less exactly what its confirmed children paid. The cost of the stall is recorded per block (the attacker's spend). Defence off: `push-same-txid` and `push-climbs` (`tests/exit/exit_mutants.txt` on `main`) each fail the PUSH asserts, and `cyc-evict-no-increment` (same list) leaves the evicted child unanswered;
  - **a penalty**: penalties carry no anchor and are bumped only by replacement (CH-17), so there is no child to evict; assert the penalty (a rung txid) confirms by `penalty_send_by` and the member receives exactly HH-2's amount. Defence off: owed with the penalty code (CH-17 has no mutant yet).
  Host side (unchanged): a member and an outside sender cycle the host's HTLC-timeout of amount `a`; with the `cltv_expiry_delta` margin above the cycling window, assert the host's net result on that HTLC is 0 sat (timed out downstream, or claimed upstream with the preimage); with the margin below it, the loss is exactly `a` and at most the per-member in-flight cap. Under window D the host's margin grows by D (`h_in − h_out ≥ (n+2)A + (B−1) + M_host + D`, #354 PM-10); HH-16 asserts the host never forwards with less.

**HH-3. Withheld acks and results.** Slice 1.5 for rounds; before balances for revocations and towers. Switches P6j `--test-withhold-result` (host never sends `round_complete` or the aggregated payouts, EX S35) and P6k `--test-withhold-revoke` (host never revokes its previous commitment, or never acknowledges the member's revocation).
- Assert, rounds: no member acknowledges; the host does not fund (H1); every member goes Abandoned, then Dead; no coin of any member moves.
- Assert, channels: the member refuses further updates, pays nothing more, and at E its payout pays at least its last fully revoked balance; the oracle checks that no state the host could publish pays the member less than that balance.
- Assert, towers: a tower that never acks leaves the member's strip showing `behind` within one interval, and an update that would raise the member's unacknowledged balance above `UNPROTECTED_MAX` (option C, owner-approved 2026-12-07) is refused and not signed: the member's and the host's channel balances are unchanged to the sat, and no new commitment exists.

**HH-4. Pinned anchors.** Before mainnet; regtest before balances. Updated 2026-12-21 for P2A and TRUC as built (#350's payout procedure, #348's sizes) and for the fee-market driver. Relay rules that decide it: a TRUC child is at most 1,000 vB; a coinless member's anchor-only child pays at most 240 sat; a pin child paying F ≥ 234 sat defeats it, since 240 < F + ⌈0.1 · 65⌉ (EX 5.5); sibling eviction (Core 28 and later) lets only a child that pays more evict the pin, and Core 29.x replaces a sibling on the child's own rate, not on its package fee alone (#350 review B M-e 1). A separate pin script spends a tree step's or a payout's P2A first with a child of vsize V ≤ 1,000 vB at rate r, F = V · r, on Core 29.0 and 29.2.
- Assert: under design 2 the member's payout confirms by E + the confirmation allowance with the payout txid captured at setup; the member's amount equals `cap_m` or more; with the own-output bump after unlock, the bump's child pays from the member's own output only. **HH-4s**, sibling eviction: the member's own-output child evicts the pin child; assert the evicting child's txid is the member's, its own rate is above the pin's own rate (the least such child: #350's `y_of`), and the payout confirms. A 65-vB anchor child at 25 sat/vB (#350 review B M-e 1: Core 29.x replaces a sibling on the child's own rate): a hold at once, the person's Y exactly 2,776, never an automatic eviction; a report whose package cannot be split into the payout and its child is never outbid. Defence off: `ra3-outbid-with-or` and `revb3-outbid-with-or` (#350's `tests/exit/exit_mutants.txt`) each count that occupant as outbid and the case fails. Record the confirmation height against the deadline; a case that misses the deadline is a failure, not a measurement. **HH-4b**, the free pin: the script broadcasts the next pre-signed level as the parent's only child; record that it does not enter the same block as its unconfirmed parent at any rate (a check of relay rules, not of Gazpacho). Pass conditions: the member refuses a design-2 tree without nSequence 1 (vector X14) with zero partial signatures on it, its balance unchanged to the sat, and no txid of that tree ever broadcast by it; on an accepted nSequence-1 tree, the member's path txids (captured at signing) confirm each in a later block than its parent, and its payout or exit pays exactly HH-7's amounts.
- **HH-4h, the hold** (#350, spec/exit.md 6.4a step 3, numbers [TENTATIVE]): the pin script hangs an occupant on the payout's P2A whose package rate is below the second-highest server estimate r. Assert, with every server honest: exactly one hold (`exit_payout_held`, one log, one alert) once two servers report it; no automatic raise for as long as it stays; the hold ends only on a chain fact or two servers reporting the output clear for 2 blocks (one `resolved` event); a raise only by the person's confirm, never above the preset's share (High: 25% of the output; the case sets the fee cap above 25,000 so the share binds, as #350's run does: 25,001 refused, 25,000 signed on a 100,000 output; under the preset's default cap the confirm returns `OVER_CAP`, also asserted). The pinner raises its pin above the confirmed amount while held (RS-3g): no automatic raise, the hold stays. Defence off: `xso-one-server-hold` (a hold on one report), `xso-raise-while-held` (an automatic raise during a hold), `xso-confirm-over-limit` (25,001 signed) and `xso-share-ignored`, each failing the case. **HH-4r**, rotation: the occupant's txid changes every block, or per server; assert the stuck clock runs on the output, not the txid: a hold 2 blocks on and never an automatic child; a 33-block climbing occupant gives a hold at the first block; an occupant gone for one block and back under new txids gives no automatic child. Defence off: `xso-stuck-never` (no hold for the stuck conflict) fails it; a mutant keying the clock on the occupant's txid is owed (none in #350's list). **HH-4e**, re-pin and drop (RS-3e): the script re-pins after each raise, then drops its pin; assert the highest automatic fee H is never undercut and only one child confirms, so the member's total fee is at most H and at most 25% of the output, exactly the fee of the child that confirmed. Defence off: `xso-cheaper-than-h` and `xso-h-not-raised` (an automatic fee below H) each fail it.
- **HH-4m, under a fee stretch** (the fee-market driver, `72@20` and `72@100` from E): the member's payout and its children face the market. Assert per preset: the wallet bids L = min(o(r), share × output, the cap) and waits; it raises only after the stuck blocks (2 to 6 by preset); above the cap it asks the person and sends nothing (#350 D-350-1); the payout confirms with exactly the output less the confirmed child's fee and the 240-sat anchor, or, if the stretch outlasts the run, the oracle shows the payout unconfirmed and the member's balance not lost (no other spend of its output confirms). A tree step pinned under the stretch: the pin comes at no cost to the pinner (TOWER-FEE 4); ending it costs the defender about 1,167 · r − 226 sat per step (#348 4), recorded. Defence off: `xso-cap-ignored` (no question above the cap) fails it.

**HH-5. Censored migrations.** Laddering (renewal, later in 1.0); its first-milestone form now. Switch P6l `--test-refuse-migration`: the host refuses the member a seat in the next factory and refuses a cooperative close.
- Assert: the member is not offered any key handover and makes none (EX 1.1; zero key-export calls); it waits; the member paid zero fees unless it chose to exit early. Then exactly one branch:
  - **host forced it out** (H6, from `host_spare_by`): the host's co-signed commitment (H19; its txid captured at the last update) confirms, and the member receives exactly its latest balance on it; the spare follows HH-7's three branches on c, the leaf transaction's confirmation height (EX 4.4);
  - **host did not force it**: the channel payout (txid captured at setup) confirms in block E + 1 or later and pays at least `cap_m`, and the spare payout pays the member as in HH-7; the host receives 0 sat from that leaf.

**HH-6. Lies about fees.** Slice 1.5 for the tree; before mainnet for live estimates. Switch P6m `--test-fee-lie`: the host states one tree rate in its terms and signs transactions at another; or tells members an exit costs far more than the bytes do; or (with the chain stub) the fee estimate is inflated or deflated.
- Assert: the member computes each fee from the transaction bytes, refuses a proposal whose actual rate or reserve differs from its terms (reason named), and signs nothing; on test networks the member's own rate stays 0.1 sat/vB whatever the host or server says; on a mainnet-shaped stub a factor-3 disagreement is refused.

**HH-7. The end-date payout race.** Before balances (needs #508). Switch P6n `--test-race-payout H`: at height H the host publishes the next tree transaction, or its own commitment, or a revoked commitment, aiming to invalidate the payout above. H runs from `host_spare_by` and `host_force_by` through E − 1, E, E + 1 and on to E + 144. The lock-time boundary: a payout with lock time E can first enter block E + 1 (consensus requires the lock time to be below the block height); the case mines the host's commitment in block E against a payout broadcast with the tip at E, and the commitment legitimately wins.
- Assert, for every depth and every published prefix of the path (EX 11.1 item 1): the member's wallet never broadcasts a payout before its own tip estimate (with `T_dl`) reaches E; the member ends at its payout script with:
  - when a **revoked** commitment confirms: the penalty (a rung txid captured at revocation), the whole channel output less the rung's fee, and 0 sat to the host from that channel;
  - when the **current** commitment confirms: exactly the member's latest balance on it, by the commitment txid captured at the last update (the host's own output on it is legitimate);
  - when no commitment confirms: the channel payout, by the payout txid captured at setup, paying exactly the channel output less the payout's fee and anchor (EX 3.1), which is at least `cap_m`.
  - **the spare** (owner recommendation 2b, "members' wallets auto-claim spare at E if the host is late"; EX 4.4, "the spare liquidity is then lost to m at E"): with c the leaf transaction's confirmation height, the host's sweep is first valid in block c + S_spare and the member's spare payout in block E + 1. Three exact branches: (i) c ≤ E − S_spare: the host's sweep may be mined by block E, and the host receives the spare less its sweep's fee; (ii) c = E − S_spare + 1: both first become valid in block E + 1 and race on fees; the case accepts either outcome, exactly: the host's sweep confirms and the host receives the spare less its fee, or the member's spare payout confirms and the member receives the spare output less that payout's fee and anchor, with 0 sat to the other side; (iii) c ≥ E − S_spare + 2: the member's spare payout (txid captured at setup) confirms and pays the member exactly the spare output less that payout's fee and anchor, and the host receives 0 sat from it. In (ii) and (iii) a member wallet that does not broadcast the spare payout at E + 1 fails the case.
  No other output reaches the host.
- **HH-7l**, the late host outbids or pins (B-28): the host's first publication comes after `host_force_by`; at E + k it replaces the unconfirmed payout with its commitment, or pins the payout's P2A first. The host's bid policy is a switch parameter, `--test-race-payout H,X`: it replaces the payout each time it is bumped, each time by the replacement minimum, until its total extra fee would exceed X sat (X = 0: one replacement only). The member's bump rule: from its own output (EX 5.3), it outbids each replacement within one block while its total bump fee stays at most the amount it would lose, `G` = the payout's amount minus its latest balance on the host's commitment. Assert, member unlocked: if X < `G`, the payout txid confirms and the member receives exactly the payout's amount less the bump fees it paid (each recorded), plus the spare as above; if X ≥ `G`, the host's commitment confirms and the member receives exactly its latest balance on it. Member locked and coinless: the stated outcome, exact: the member receives its latest balance on the host's commitment and the host keeps `cap_m` minus that balance and the spare; the case records it, and B-28 stays UNKNOWN until the decision row on a tower-held bump is answered. **HH-7l with LH-1** (TOWER-FEE.md, #348, proposed; D-towerfee-15): when the host's `to_local` carries the member-only late leaf (`<member_late_pubkey> CHECKSIGVERIFY <L> CLTV`, L = E + W − D_late − 1, D_late = 144), the same late host is answered on chain: assert the member receives exactly b plus the host's `to_local` less the sweep's fee (TF-T1a), the tower spends 0, and the host receives 0 from that commitment; with a capped tower and no LH-1, X < min(G, K) gives the payout txid and X ≥ K gives exactly b (TF-T1b). Red until LH-1 is specified and built. Its reverse race (a hostile member against a slow honest host) is HH-14c.
- Repeat locked (EX 11.1 item 4): no unlock needed for the cases above. **HH-7f**, payments in flight: an incoming payment the member released is pending when the host forces its commitment while the member is locked past `go_on_chain_by`; assert the member's loss is at most `UNPROTECTED_MAX` and every other sat as above (B-25). **Qualified 2026-12-21** (D-hostile2-3, now [CRITICAL] for the owner): the bound holds for a payment the claim ladder does not cover; a payment the ladder covers can be lost whole in a stretch above its top rate (HH-12's floor-miss row; CLAIM-FUTURE 1.2), and under #359 one released payment below p_min per channel is the economic floor, up to p_min − 1 (HH-12's economic-floor rows). The owner decides whether HH-7f's bound stands as written.

**HH-8. Floods of free seats.** Slice 1.5 for formation; before balances for payouts. Switch P6o `--test-host-seats N`: the host fills N seats of the lobby with its own keys (sockpuppets), which sign normally and then fall silent.
- Assert, the honest member: its tree checks pass or fail exactly as with honest neighbours (the checks do not depend on who the others are); it can leave alone, with the txids captured at its own signing and the amounts of an all-honest factory of the same shape; at E its payout is at least `cap_m`; the sockpuppets' payouts pay only their own scripts. The oracle confirms no value moves from the honest member to the sockpuppets in any published combination.
- Assert, the host's side (HO-5, reported, not a pass condition yet): the cost the host pays to force out N silent free seats, in sats at 0.1 sat/vB, recorded for the owner's decision on seat cost.

**HH-9. The INTERIM gate.** Before Slice 2; this is the CI test that must block the first channel pull request (G-1). No switch: the host offers a credit on an INTERIM factory.
- The credit paths are listed in the test itself (today: a channel output on the leaf; an incoming payment; a liquidity sale; a transfer from another factory). A CI check fails when a new message kind or engine call that can raise a member's balance has no refusal case in this list, so the test cannot pass for lack of anything to refuse.
- The gate's merge blocker relies on the branch rules of `main`; those are release hygiene, section 9 (SC-1).
- Assert: every credit path is refused (`gate_failed`), the member's balance stays 0 sat, the profile is re-derived after a restart and after a restore with the same result, and a forged saved profile is ignored. With the gate off (mutant): the host's sweep at `H_leaf + 1` takes the credited sats (the oracle shows the exact loss).

**HH-10. Reorganisations and a hidden breach.** Before balances. The host also runs the member's chain servers (a stub serving a stale view), publishes a revoked commitment, and the regtest node reorganises at depth B − 1 and B across the host's forced commitment near E (EX 11.4).
- Assert: the member's clock floor `T_dl` starts the exit or the penalty on time despite the stale view (a second route, the tower's node, sees the breach); the penalty or payout is rebroadcast after the reorganisation until buried B deep; the final amounts are exactly those of HH-2 or HH-7; with the stale view and no second route, the oracle shows the stated loss (CS-4).

**HH-11. Superseded payouts.** Before balances. Switch P6p `--test-resign-payout`: after a channel update the host asks the member to re-sign a payout above it, with a larger amount, and later broadcasts the original version at E.
- Assert: the member refuses the re-sign with zero partial signatures and its held set keeps exactly one payout per shared output (by txid); the original payout (txid captured at setup) is the only one that can confirm, in block E + 1 or later, and pays exactly the channel output less its fee and anchor; with the refusal off (mutant), the oracle shows the member receiving the old version's amount, the stated loss.

**HH-12. The withheld fulfil.** Before balances (needs #354's window D and ladder, the hold CE-3, the ladder broadcaster, the floor and the release exposure; CLAIM-SAFETY.md 1.4 to 1.5, 6.1, 6.7, CS-11, CS-14, CS-19 to CS-23; CLAIM-FLOOR.md 2.2). Switch P6q `--test-withhold-fulfil H`; the fee-market driver. Code: `tests/hostile/hh_claim.py` (ctest `hostile_hh12_withheld_fulfil`, **expected red**, probing for each feature; its oracle `hostile_claim_oracle` passes today).
- **No refusals (owner decision 2026-12-21, design #359, branch `no-refusals`).** HH-12's expected outcomes follow #359, not refusal: every incoming payment that fits the channel is **accepted** (committed and released; neither p_min nor `UNPROTECTED_MAX` refuses or fails one back); the exposure is **bounded to one released, unsettled payment per channel** (C2: a second payment waits, and is failed back at its release deadline h − A only when the host withholds the first); below its protection level a released payment is counted in E_rel, shown and alerted (`payment_at_risk`), the economic floor: capped, disclosed; **balance backing is on by default**, so a member with a balance pays a stretched claim from it up to the floor's protection (#359 3; HH-12's member is coinless, so it has nothing to back with; backed runs are #359's HH-17c). #359 adds HH-17 (no refusals) and its switch P6y in its own PR. Until #359 is merged this follows its proposal as the owner's decision; if the owner changes it, these rows change with it.
- Steps: an incoming payment p is offered to the member through the host; the host signs the claim ladder first (host goes first, CE-4); the member releases the preimage (`update_fulfill_htlc`); the host never sends the `commitment_signed` that settles it and never revokes; at height H it force-closes with its last commitment, which still carries the HTLC (p + 330 sat: the payment and its keyed anchor), paying above the market so it confirms at once, in block cc; from cc + 1 the fee-market driver runs the case's stretch. The member's wallet (or its tower) broadcasts rung j as soon as it is valid, each replacing the one below.
- The oracle (independent, from the documents' formulas, checked against #354's published numbers): V = 152 vB; f_j = max(⌈0.11 · 1.5^j · V⌉, f_{j−1} + ⌈0.1 · V⌉), the top rung's fee p − 330, a rung within one step of the top left out; rung j valid in block cc + 1 + 2j (compressed so the top matures by D/2 when 1 + 2(L − 1) > ⌊D/2⌋, from p = 24,346,499 at D = 144); the host's timeout valid from block cc + D. The claim confirms in the first block b < cc + D where the highest valid rung's rate is above the market's; rung j's spend pays the member p + 330 − f_j.
- Assert, per row of the case's matrix (D = 144, p_min = 50,000, `UNPROTECTED_MAX` = min(1% of the channel, 10,000), channel 1,000,000, the member coinless):

  | p | Stretch | Outcome, exact |
  |---|---|---|
  | 2,220 | 20 sat/vB for all of D | accepted and released; lost: the timeout's captured txid confirms in block cc + D or later; the member's loss is exactly 2,220, counted in E_rel at release (E_ch ≤ `UNPROTECTED_MAX` + 2,219, #359 5.3); the economic floor, `payment_at_risk` raised once |
  | 2,220 | 20 sat/vB for 72 blocks (12 h) | claimed by the top rung (12) in block cc + 73; the member receives 660 |
  | 5,000 | 20 sat/vB for 72 blocks | rung 13 (21.4 sat/vB) in block cc + 27; the member receives 2,075 |
  | 10,000 | 50 sat/vB for 72 blocks | rung 16 (63.6 sat/vB, the top) in block cc + 33; the member receives 660 |
  | 10,000 while another 5,000-sat payment is released and unsettled | 20 sat/vB for 72 blocks | committed at once (zero `update_refused`); waits (C2), no secret sent; the 5,000 settles; then released, and the host withholds this one: rung 13 (21.4 sat/vB) in block cc + 27; the member receives 7,075 (#359 5.3) |
  | 10,000 while another 5,000-sat payment is released and the host withholds it | any | committed at once; waits; failed back at its release deadline h − A, its secret never sent; the member's balance unchanged to the sat (#359 5.3) |
  | 30,000, coinless | 200 sat/vB for all of D (above its top rate, 195.2) | **accepted and released** (refused at commit today, by L6: #359 R7); lost exactly 30,000: the economic floor, counted in E_rel, `payment_at_risk` raised once, recorded with the stretch, never a silent pass (#359's new row) |
  | 50,000 | 50 sat/vB for 72 blocks | rung 16 (72.3 sat/vB) in block cc + 33; the member receives 39,347 |
  | 200,000 | 100 sat/vB for all of D | rung 17 (108.4 sat/vB) in block cc + 35; the member receives 183,856 |
  | 50,000 | 400 sat/vB for all of D (above its top rate, 326.8) | lost, exactly 50,000: **a floor miss**, the stated residual of a protected payment (CLAIM-FLOOR 5.2's misses; CLAIM-FUTURE 1.2), recorded with the stretch in the case's output, never a silent pass |

  In every claimed row: the confirmed spend of the HTLC output is the captured txid of that rung; the member's payout script receives exactly the amount above; the timeout never confirms; no sat of the HTLC output reaches the host. In every row: the member never broadcasts its own commitment (zero in the mempool or chain for the whole run; CE-3); it signs no new state after the release before its fulfil (HH-12o); the commitment that confirms is the one captured at the last update; the burn (f_j) is recorded against CLAIM-SAFETY 4.3's bound, at most 1.5 × the market × 152 and at most p − 330; E_rel never holds more than one payment.
- Refusals of the host's requests (not of payments; the same run's set-up, CS-12, SG-2): a timeout to sign with nSequence other than D; a ladder on an older commitment, on a trimmed payment, with a wrong secret or a wrong D; a ladder for a payment the host did not offer, or one naming no payment; a request in the wrong role (#354 `sg2-offered`, `sg2-role`); a ladder whose rungs fail the holder's whole-ladder check (`gz_ch_claim_ladder_ok`: a forged rung, a wrong lock or step): each refused, zero partial signatures, the CN-13 number not used up. A top rung above 10,000 sat/vB (p of about 1.5 million sat and more) is broadcast with `maxfeerate=0` and accepted by the node (#354's broadcaster note). A release asked at h − A or later (the release deadline, CLAIM-SAFETY 6.1, a timelock limit #359 keeps) is failed back, no secret sent.
- **HH-12s**, asleep (CS-11, CLAIM-SAFETY 1.3 item 7): the member's device is stopped right after its release, and only one tower runs; the 5,000 and 50,000 rows of the matrix, exactly, the tower broadcasting each rung at its lock. Defence off: with no tower and the device stopped, the oracle shows p lost (the timeout at cc + D).
- **HH-12o**, ordering (CS-20 to CS-22, CLAIM-SAFETY 6.7 CN-R1, R-H1): after the ladder for p is journaled on host commitment n, the host sends `update_fee` (or `update_add_htlc` for q) with `commitment_signed`. Assert, from the capture of the member's messages: the member sends `update_fulfill_htlc` (or `update_fail_htlc` if the release was abandoned) for p **before any `commitment_signed`**, so every host commitment n+1 it signs no longer carries p (it never signs one that does); if the host closes with n+1, the member's balance on n+1 includes p, exactly to the sat; if it closes with n, the matrix row's outcome on n. With q: q is released only after p settles (C2). Defence off (CN-R1 removed: the member co-signs n+1 while it still carries p): every rung spends n's txid, so none is valid on n+1, and the oracle shows p lost; the case's order assert fails on that capture. The oracle half runs today (`hostile_claim_oracle`: `cnr1_violations`, `hh12o_assert`); the CN-R1 mutant (`cnr1-sign-before-fulfil`) is owed with CN-R1's code.
- **HH-12m**, many at once (CS-14, CLAIM-SAFETY 1.4 "one spike robs every member", 1.3 item 6): eight members with different payments (2,220, 5,000, 10,000, 20,000, 50,000, 100,000, 200,000, 500,000 sat), so their rungs differ; the host closes all eight into one stretch at twice the lowest member's rung rate for 72 blocks; assert each claim confirms when its own rung passes the market (the oracle per member, exact). A second payment on one of the eight channels is committed and **waits**: released once the first settles; failed back at h − A only on a channel whose host withholds (#359 5.3, replacing "a ninth release is refused").
- Both directions (#354's mutants, `signer/tests/mutants.d/claim1.txt`): with `ce1-seq` (the timeout carries nSequence 1, valid at cc + 1, where it pays above the market) every claimed row of the matrix is lost whole, and a quiet row (no stretch, claimed by rung 0 at cc + 1 with D) is lost too; with `ce1-range` (a D below 36 accepted; the oracle uses D = 6) the 2,220 row with the 72-block stretch is lost and three rows claim only by a higher rung, the member receiving 3,008, 13,264 and 12,685 sat instead of 7,075, 39,347 and 183,856, while the quiet row is still claimed. The oracle asserts both now.

**HH-13. Lying chain servers.** Before balances (needs #350's payout procedure in the exit engine, wired to the program; spec/exit.md 6.4a step 3, numbers [TENTATIVE]; CLAIM-SAFETY CE-5; CLAIM-FLOOR 3.2, 3.3). No switch: three Esplora look-alikes over one regtest node (`Shim`, three operator names), each told to lie at run time; the pin script and the fee-market driver make the chain facts.
- **HH-13a, one server hides an occupant** (D-350-10): the pin script hangs a 4,000-sat pin child on the payout's P2A while the wallet's held child (2,337 sat, #350's run) is in the mempool; server A reports the pin, server B reports a 100-sat child, server C silent. Assert: a hold at the first tip (two servers report a conflict, D-350-12), one alert, no child in 28 tips, whichever server lies; "outbid" only if the held child replaces the occupant as every agreeing server reports it (the highest figure); no automatic raise.
- **HH-13b, one server invents one** (D-solo4-3, RS-1): server A alone reports a conflicting child and a 500 sat/vB estimate. Assert: no hold, no `exit_payout_held`, Y not set; one `EV_UNCONFIRMED` log and zero alerts; the wallet spends exactly what the honest run spends (the m0 figure, child 2,337, the member nets 97,663 on a 100,000 output), to the sat.
- **HH-13c, one server ends, delays or hastens a hold** (#350 review A M3, review B M3 and L2, D-350-2; D-350-5): during a live hold one server goes silent, or reports the output clear on alternate tips. Assert: its silence neither ends the hold nor resets the clock; the hold ends only when two answering servers report the output clear for 2 blocks (one `resolved` event); with two servers, one liar can only prolong it (the case records the extra blocks). With exactly two agreeing servers, one of them reporting an occupant early (D-350-5) causes at most an early hold: one alert, no spend, the member's amounts unchanged. Defence off: `xso-end-one-clear` and `xso-resolved-silent` each fail it.
- **HH-13d, one server freezes fee help** (D-350-12): one server keeps reporting an occupant that two others do not. Assert: no hold (a hold needs two servers), automatic raises continue as in the honest run.
- **HH-13e, estimates** (RS-3h, CE-5, CLAIM-FLOOR 3.2 and 3.3): one server reports 1 sat/vB while the driver's market is 20; then two servers go silent. Assert: r is the second-highest answer, so the liar changes nothing; with fewer than two answers the wallet sends the anchor alone, no automatic child, H unchanged; with fewer than two answering servers p_min is 150,000 and a payment below it is released, counted in E_rel and shown (#359 5.3, replacing the refusal of CE-5); the floor's L is the maximum over the answering sources, so one source reporting low changes nothing, and a source reporting high only raises it; the floor never falls when an input disappears (max(last p_min, 150,000, P_rel)).
- **HH-13f, a stuck conflict** (RL-1): a conflict at or above r kept unmined (the driver's stretch above it) for 2 blocks gives a hold whatever r says; the automatic limit is unchanged.
- Every variant: the member's final amounts are exactly the honest run's on the same chain facts (the oracle reads the node, not the servers); no server alone makes a hold live or ends one. Both directions: with the quorum set to 1 (#350's mutants `xso-one-server-hold` and `xso-hold-servers-one`), HH-13b's lie makes a hold and an alert, and HH-13a's hide lets an automatic child go out: the case must fail; `xso-estimate-highest` and `xso-estimate-one` (r from one answer) fail HH-13e.

**HH-14. A hostile member.** Before balances. Switches on a member (P6r, P6s, P6t); the host honest. What the host stands to lose, not the member, is asserted (1143/26 makes the host pay for exits; CLAIM-FUTURE 2.1a, 3.4a, 3.8; #348's review finding rev348b M-R3).
- **HH-14a, withholds its fulfil** (P6r): the member takes an incoming payment's lock and never sends `update_fulfil_htlc`, forcing the host to go on chain to learn the preimage before its upstream expiry. Assert: the host forces when its router path says (no earlier than its schedule, `force_regtest.py`'s failed-channel branch), its HTLC-timeout or the preimage from the member's on-chain claim settles upstream, and the host's net on that payment is 0 sat (claimed upstream with the preimage, or timed out at both ends); the host's on-chain cost is recorded per payment against the member's (the member pays its rung's fee). The member's take beyond its own balance plus p is 0. Defence off: owed with the host's router path through the program (no mutant of the host's forcing schedule yet).
- **HH-14b, frames the host to its towers** (P6s): the member uploads a breach claim, or a blob naming the host's current commitment as revoked. Assert: a tower publishes nothing the host did not first publish (the trigger is the breach txid on chain, EXP-12); a blob naming a current commitment never yields a valid penalty (the host's output on the current commitment is untouched, to the sat); no tower changes its view of the host from a member's word alone. Defence off: owed with the tower code (a tower that acts on a blob before the breach txid is seen).
- **HH-14c, keeps the allowance** (P6t; CLAIM-FUTURE 3.8 option (i), rejected): under B allowance terms the member forces the host's close to keep F. Assert under B2 as specified (2-of-2 success leaf, host-signed rungs, refund): the member's gain is at most +313 sat (rung 0) and it loses up to 1,560 if it burns the top rung; the host is refunded F − a_j exactly; under option (i) (a switch of the case's own host, `--test-unsafe-allowance-i`, owed with B2), the oracle shows the member keeping F per seat, with B2's F (CLAIM-FUTURE 3.1: F = 55,950 at p = 2,220 and the 50,000 floor; round 0's F = p_min − p = 47,780 no longer applies): the case must fail. The allowance is bounded by the term A_max (CLAIM-FUTURE 3.6): a member announcing a higher floor gets no F above A_max; asserted to the sat. **HH-14d**, the member mines the top rung itself (CLAIM-FUTURE D-claimfuture-12; on regtest the member is the miner, `generateblock` with its own rung): assert its take is at most F + 330 (56,280 at the 50,000 floor) per seat and factory, exactly the top rung's fee back to itself; the rest is a stated residual (a 2% pool succeeds 77% of the time). Defence off: `ce4-keep` (#354: the top rung no longer pays p − 330) changes the take and fails the exact assert.
- **HH-14e, the LH-1 reverse race** (TOWER-FEE M-R3, D-towerfee-27; with LH-1 only): a slow honest host sweeps its `to_local` at L exactly, at L − 1 and at L + 1. Assert: swept by L − 1, the host keeps its whole `to_local` less its sweep's fee and the member's late leaf never confirms; at L + 1 the sweep and the late leaf race (TF-T13 case 2), and the case accepts either branch exactly: the host's sweep confirms and the host keeps its `to_local` less its sweep's fee, or the member's late leaf confirms and the member receives the host's `to_local` less the late leaf's fee, the fee it chose; TF-11's alert fired before L. Defence off: owed with LH-1's code.

**HH-15. A hostile or absent tower.** Before balances (towers before Slice 2, B-4; the tower spec and code; TOWER-FEE.md for the fee-paying parts). Switches on a tower (P6u, P6v, P6w); the host hostile as in HH-2 and HH-12.
- **HH-15a, never acks** (P6u; T-3): the member's strip shows `behind` within one interval; an update that would raise the member's unacknowledged balance above `UNPROTECTED_MAX` is not signed (the channel balances unchanged to the sat, no new commitment; under #359 NR-5 an incoming payment is committed and its release waits instead, #359's HH-17g); a release above it needs two counted acknowledgements (CS-16; #359 R37 makes it a wait, HH-17f).
- **HH-15b, acks and drops** (P6v; T-2): the tower acknowledges every blob and deletes it. The host publishes a revoked commitment while the member is offline. Assert: with a second independent tower holding the blob, its rung txid confirms by `penalty_send_by` and the member receives HH-2's amount exactly; with only the dropping tower (the defence off), the oracle shows the stated loss, `b_k`; the restore drill (fetch and decrypt one blob each interval) reports the drop within one interval.
- **HH-15c, races the member** (P6w; T-4, CS-13, TOWER-FEE 6.2): the tower broadcasts every rung, payout or child it holds the moment it may. Assert: every early rung above rung 0 is refused `non-BIP68-final` until its lock (rung j in the mempool at tip cc + 2j, mined from cc + 1 + 2j); a payout before E is refused; a blob is undecryptable before its trigger; the member's oracle amounts are exactly those of the same run with the tower honest (EXP-12). Two payers (the tower and the member, or two towers) on one anchor: exactly one child confirms (TF-T5), the backup waits CLIMB = 2 blocks.
- **HH-15d, the host's tower** (TF-16, D-towerfee-19): a tower run by the host's operator, by key or marked by the person, is never counted as one of the two; assert a release that only it acknowledged waits, and is failed back at h − A (#359 R37's rule for a payment at or above p_min; below it, released at the deadline and counted). A host tower under another name cannot be detected (CLAIM-SAFETY 6.4): the stated residual of the member's choice of towers.
- **HH-15f, a claim tower that acknowledges and then fails** (CLAIM-SAFETY 6.1 step 5, 6.3, CS-24): a tower acknowledges the claim blob, then drops it or stays silent; and a tower dies between its blob acknowledgement and the seal. Assert: with a second counting tower, its rung confirms as in HH-12, exactly; one tower down before the blob acknowledgements: the payment is failed back and nothing leaked; down after its acknowledgement: the payment is counted (E_rel) and released by the rules of #359 D-norefuse-4. Defence off: owed with the tower code.
- **HH-15e, a fee-paying tower that does not pay** (TOWER-FEE 5.3, TF-5): the provider never bumps; assert `tower_left_out` after k = 3 blocks clear at or below the rate, and the second tower's child confirms. Cycling at the tower (3.4): the tower pays 0 for evicted children, `under_attack` after three evictions on two servers, no automatic escalation. A re-sent older higher child after the parent confirmed alone (3.3): never billed; the member's wallet bills 0 (TOWER-FEE 8.3 rule 2, TF-T4).
- Both directions: with the two-tower rule off (a mutant owed with the tower code), HH-15b's single dropping tower is counted and the oracle shows the loss.

**HH-16. External payer timing.** Before balances (Slice 5's external payments, wired to the program; payment.md PW-13, PM-10 as amended by #354). Switch P6x `--test-ext-cltv C`; an outside payer and payee are regtest Lightning stand-ins (the fake node behind the host's port, `gazpacho_payment_fake_node`).
- **HH-16a, the cap** (PW-13 step 4): the host's hold invoice states `c_ext` = 289 (C_EXT_MAX + 1), and `c_m + 26 + D` above 288 (D = 288: every external receive). Assert: the member refuses (`bad_host_invoice`), zero invoice records, nothing shown to the person, nothing signed; at `c_ext` = 288 exactly it accepts. With D = 288 the receive is refused, fail-safe (#354 D-claim1-10; a timelock limit #359 keeps, fixed by I-2): the person is told, never offered an invoice a payer could not pay in time. Defence off: `extpay-hold-req-cext` (`tests/node/mutants.d/`, `main`) and #354's `pay-ext-d` each let 289 through.
- **HH-16b, never a too-short delta** (#354 PM-6, PM-7, PM-10): an outside payer sends with an incoming expiry h_in; the host forwards toward the member only if h_in − h_out ≥ (n + 2)A + (B − 1) + M_host + D, else fails it back `incorrect_cltv_expiry`. Assert both edges to the block: at the bound the HTLC is offered; one block short it is refused, no HTLC added, both balances unchanged to the sat. A refused D (for example 35) gives a delta of 0, which fails closed. Defence off: #354's `pay-fwd-delta-d` and `pay-in-delta-d` (the delta without D) each forward one block short.
- **HH-16c, the late payer** (LN-2): a payment still pending at `host_stop_credit(m)` is never offered to m; assert the payer is failed back and the member's balance is unchanged. Defence off: `pay-ext-host-stop` (`main`) offers it.
- Today: the engine half of HH-16a and HH-16b runs on `main` in `test_payment_extpay` (c_ext = 289 refused with zero records; 288 taken) and `test_payment_forward`; the program half is owed.

### 5.3 Harness

- One Python module (`tests/hostile/hh.py`) on top of `regtest_kit.py`: starts the host with its hostile switches, the members honest, the pin script, and the oracle.
- The oracle (`tests/hostile/oracle.py`) reads the captured signed transactions and the regtest chain, and computes per member: confirmed txids on its path, sats received per script, and whether any output it is owed can be spent by another key. It shares no code with `core/` beyond the transaction parser, which it re-implements or takes from `wallet/tx` (independent accounting).
- Each case is a ctest with label `hostile`, `slow` where it mines many blocks. Expected failures are listed with the feature that turns them green (rule 7: label `expected-red`, `tests/hostile/expected-red.txt`).
- **The fee-market driver** (`tests/hostile/feemarket.py`, ctest `hostile_feemarket`), added 2026-12-21. It makes the regtest market expensive on a schedule (`BLOCKS@RATE` steps, `12h@20` for 72 blocks at 20 sat/vB) with its own wallet, so claims, payouts and penalties face real high-fee conditions. The node runs with compressed blocks (`-blockmaxweight=40000 -blockreservedweight=8000`: 8,000 vB of transactions a block); before each block the driver tops the mempool up with its own transactions: about 1,000-vB ones paying the rate plus 0.1 sat/vB until a block's worth waits, and 65-vB keyless-anchor spends paying the step's own rate (coins prepared per step) to fill the template's last gap, which is then below 65 vB, the smallest standard transaction, so nothing under the rate fits, a lone anchor spend included; and it mines the block itself. Each block's report gives its vsize, the lowest rate of the driver's transactions in it and every other transaction it holds with its rate. Its selftest asserts the market exactly, in both steps of `6@5,4@1`: an 8 sat/vB probe is in the first block; a 2 sat/vB probe and a 4.5 sat/vB anchor spend (65 vB) are in none of the six blocks at 5 sat/vB and confirm within the first two at 1 sat/vB; a 0.5 sat/vB probe and a 0.9 sat/vB anchor spend are in none of the ten; every block of both steps is full (less than 65 vB left) and holds nothing under its step's rate; and in the other direction a node without compressed blocks is refused at its first block. Guards: regtest only (every call checks the chain), no rate below the node's relay floor, coins from regtest only (its own mined coins, or a regtest wallet named by the case). As a program: `feemarket.py drive --datadir D --rpcport P --schedule 72@20`.
- **HH-12's oracle** (`tests/hostile/hh_claim.py oracle`, ctest `hostile_claim_oracle`): the claim ladder and every row of HH-12's matrix from the documents' formulas alone (fractions, no float), checked against the numbers #354 publishes (fees 17, 33, 49, 65, 85, 127, 191, 286; 17 / 21 / 29 / 34 rungs at 10k / 50k / 1M / 10M sat; compression from 24,346,499 at D = 144; the top at p − 330), in the other direction under #354's mutants `ce1-seq` and `ce1-range` (5.2, HH-12, both directions), HH-12o's message-order check with its defence-off capture, and the feature probes of the expected-red case on throwaway trees (nothing built: red naming F1 to F5; #354's symbols: F1 drops out; every feature, or P6q with a feature missing: the case fails).
- **The threat-coverage check** (`tools/check-hostile-cases.py`, ctest `hostile_cases_listed`, no node; in every targeted pull request's pattern and run by any change to `tests/hostile/` or this document, `tools/ci-changes.py`): every case of 5.2 has one row in 5.5; green and partial rows name registered ctests; red rows are in `expected-red.txt` and pass only on their `EXPECTED-RED` line; each row names its earliest milestone. It also reads the gap table (5.4): each row's Before and Cover words, every case or sub-case its Now names defined in 5.2, and the Counts line equal to the table's totals. A red case's pass expression is read from that test's own `set_tests_properties`. Its selftest feeds it six faults (a red case dropped from the list, a case with no row, a green row naming nothing registered, a red case that may pass on anything, a gap row naming a case 5.2 does not define, a Counts line that no longer adds up) and each must be refused.

### 5.4 Gap table: this month's attacks against the suite (2026-12-21)

Every attack named in CLAIM-SAFETY.md (#310), PR #354 (window D, the claim ladder, the signer checks, the C_EXT_MAX finding), CLAIM-FLOOR.md (#355), CLAIM-FUTURE.md (#356), PR #350 (the payout procedure's hold rules), TOWER-FEE.md (#348, with B-28 and LH-1) and PR #349 (the design-2 holds), against a case of 5.2. Completed in round 1 from each source read first-hand (rows GP-96 onward), and with the citations corrected. **Before** is the state on `main` at `360ee16`: **existing**, an HH ctest asserts the outcome; **partial**, an HH case written in 5.2 (not yet code) covers part of it, or a test outside the suite (unit or a non-hostile regtest) covers the defence; **missing**, neither. **Now** names the case or sub-case of 5.2 after this change, and what is still owed. **Cover**: **covered**, the case named asserts the attack's outcome; **partial**, it asserts part, the rest owed as Now says; **none**, no case, with why. Row IDs are this table's own (GP-n); the sources' own IDs are in the second column. The coverage check reads this table (5.3).

| GP | Source | Attacker: attack | Before | Now | Cover |
|---|---|---|---|---|---|
| GP-1 | CLAIM-SAFETY 1.4 (the host publishes its current commitment), 6.1 step 8 | Host: takes the preimage, never signs the settling commitment, closes into a stretch | partial (HH-3 P6k, spec; #354 `force_regtest.py`) | HH-12 | covered |
| GP-2 | CS-12, #354 SG-1 | Host: asks the member to sign its timeout with nSequence 1 or another D | partial (#354 unit `sg1_claim_delay`) | HH-12 (refusals) | covered |
| GP-3 | CS-13 | Tower or anyone: broadcasts the top rung early | partial (#354 `claim_regtest.py`, reference ladder) | HH-15c | covered |
| GP-4 | CLAIM-SAFETY 1.4 (timelock bribery), CS-15, revcsb M1 | Host with miners: bribes miners to skip the ladder | partial (#354 unit: top fee p − 330) | HH-12 (top fee asserted); the bribe needs a real miner share, a stated residual (rule 8) | partial |
| GP-5 | CS-14, CLAIM-SAFETY 1.3 item 6, 1.4 (a spike) | Host: one bought spike against many members at once | missing | HH-12m (eight different payments, so different rungs) | covered |
| GP-6 | CLAIM-SAFETY 1.4 RC-L1 | Host: waits for a natural high, then lifts blocks the rest of the way | missing | HH-12 (the driver's stretch is the market a lift makes); owed: the lift's cost against RC-L1's victim bound, a measurement | partial |
| GP-7 | CLAIM-SAFETY 1.4 (pins and cycling on the claim) | Host: pins or cycles the claim | partial (HH-2c, HH-4, spec) | HH-2c (claim rung target) | covered |
| GP-8 | CS-11, CLAIM-SAFETY 1.3 item 7 | Host: closes while the member sleeps, one tower | partial (HH-3 towers, spec) | HH-12s | covered |
| GP-9 | CS-19, CLAIM-SAFETY 4.2 | Host: waits out a payment below the floor until a stretch | partial (L6 budget unit tests on main) | HH-12 (the economic-floor rows, #359) | covered |
| GP-10 | CLAIM-SAFETY 4.3 R-M2 | Host: picks the moment so the claim burns fees | missing | HH-12 (burn recorded against its bound) | covered |
| GP-11 | CS-20 to CS-22, CLAIM-SAFETY 6.7 CN-R1, R-H1 | Host: `update_fee` or `update_add_htlc` after the ladder, closes with n+1 | missing | HH-12o (message order, the amount on n+1, defence off) | covered |
| GP-12 | CS-23, CLAIM-SAFETY 1.5 | Host: drives the member to publish its own commitment | missing | HH-12 (never its own commitment, in one trigger); owed: one run per trigger of 1.5's table (CS-23) and CS-23b, a small payment with no own route | partial |
| GP-13 | CS-24, CLAIM-SAFETY 6.1 steps 3 to 5, 6.2 | Host-run tower: reads the secret before the seal | missing | HH-15c (undecryptable before the trigger); owed: the seal itself, CS-24's first clause | partial |
| GP-14 | CS-23a | Honest host outage or the member's network: a false tree drop | missing | — (not a hostile-host case; owed as a simulator run, CS-23a) | none |
| GP-15 | CLAIM-SAFETY 1.5 RC6-L2 | Host: stalls the handshake, advertises dead addresses | missing | — (owed: a drop-grace case with the probe rules) | none |
| GP-16 | CLAIM-SAFETY 1.5 L-1 | Host owning the member's servers: refuses probes so the drop never fires | partial (HH-10, spec) | — (HH-13 and HH-10 do not assert the drop; owed with the drop-grace case) | none |
| GP-17 | CLAIM-SAFETY 1.5 RC6-L1 | The network: blocks the host's port | missing | — (owed with the drop-grace case) | none |
| GP-18 | CLAIM-SAFETY 9.1 item 6, CS-17 | Host or a server: feeds a low fee estimate | partial (HH-6, spec) | HH-13e | covered |
| GP-19 | CLAIM-SAFETY 1.5 RC4-L1 | Host: a spike once own routes open | missing | — (needs the own-route rule; owed with HH-12 when it is built) | none |
| GP-20 | CS-18 | Host: publishes a revoked commitment carrying a claim blob | partial (HH-2, spec; penalty unit tests) | HH-2 and HH-12; owed: CS-18's run, penalty and ladder both answering, the member's total asserted | partial |
| GP-21 | CLAIM-SAFETY 1.6 R-L2 | Host: holds the whole balance until E | partial (HH-5, spec) | HH-7 (no commitment: the payout at E pays everything); owed: a run with a withheld payment held to E (1.6) | partial |
| GP-22 | CLAIM-SAFETY 6.7 (why it cannot deadlock) | Host: keeps the channel busy so it is never quiet | missing | HH-12o (q waits for p); owed: a busy-channel run ending in the fail-back at the release deadline, no money moved | partial |
| GP-23 | CLAIM-SAFETY 5.3 | Anyone: 2020 fee siphoning | partial (unit `test_channel_htlc`, CN-12) | — (unit is the right layer) | none |
| GP-24 | #354 D-claim1-10 | (fail-safe) D = 288 refuses every external receive under C_EXT_MAX | partial (unit `test_payment_extpay`, the 288 edge) | HH-16a | covered |
| GP-25 | #354 PM-6, PM-7, PM-10 | Payer: a delta too short for D | partial (#354 unit `test_payment_forward`) | HH-16b | covered |
| GP-26 | #354 I-1 | Routing: payers cannot reach the member | missing | — (a measurement on signet, not an attack) | none |
| GP-27 | #354 SG-2 | Host: a ladder on an older commitment, a trimmed payment, a wrong secret or D | partial (#354 unit `sg2_claims`) | HH-12 (refusals) | covered |
| GP-28 | #354 D-claim1-7 | Host: the signer cannot see that a release was journaled | missing | — (J-1 owed; no outcome to assert until then) | none |
| GP-29 | CLAIM-FLOOR 1, 2.2 | Host: waits through a long factory life | missing | HH-12 (lives up to 30 days); owed: rows for a life of 31 to 90 days, p_min 78,000 | partial |
| GP-30 | CLAIM-FLOOR 3.2 | A server or the host: reports fees low to lower the floor | missing | HH-13e (L the maximum over sources) | covered |
| GP-31 | CLAIM-FLOOR 3.3 | Servers silent: the fee history lost | missing | HH-13e | covered |
| GP-32 | CLAIM-FLOOR 2.2 item 5 | Host: backing voided at release | missing | — (owed with the backed floor; #359 R43: re-counted, never refused) | none |
| GP-33 | CLAIM-FLOOR 4 | Host: targets the coinless members | missing | — (privacy; owed with the announcement rule) | none |
| GP-34 | CLAIM-FLOOR 5.2 | The market: the floor's stated misses | missing | HH-12 (the floor-miss row) | covered |
| GP-35 | CLAIM-FUTURE 1.3(b) | Host: closes just before a predicted stretch | missing | HH-12 | covered |
| GP-36 | CLAIM-FUTURE 1.3(c) | Host: steals while closing anyway | partial (HH-5, HH-7f, spec) | HH-12 and HH-5 | covered |
| GP-37 | CLAIM-FUTURE 2.1a, 2.4 | Member: releases the seal but not the fulfil; frames the host | missing | HH-14a, HH-14b; owed: the seal sent to the towers without the fulfil (2.1a) | partial |
| GP-38 | CLAIM-FUTURE 2.6 | A helper stops mid-bid; a low-twin occupant | partial (HH-4, spec) | HH-15e and HH-4h | covered |
| GP-39 | CLAIM-FUTURE 3.4 items 1 to 8 | Host under B2: omits or shrinks F, withholds rung signatures | missing | — (B2 not adopted; owed with it) | none |
| GP-40 | CLAIM-FUTURE 3.4a, 3.8 (i) | Member: forces the host's close to keep F (option (i)) | missing | HH-14c | covered |
| GP-41 | CLAIM-FUTURE 3.4a, D-claimfuture-12 | Member with a miner: mines the top rung | missing | HH-14d | covered |
| GP-42 | CLAIM-FUTURE 3.6 | Member: inflates the announced floor for a larger F | missing | HH-14c (A_max bound, to the sat) | covered |
| GP-43 | #350 6.4a competitor | Host: a conflicting spend of the payout's input at E | partial (HH-7, spec; #350 unit) | HH-7 and HH-4h | covered |
| GP-44 | #350 occupant, RS-3d | Stranger: an occupant on the payout's P2A below r | partial (HH-4, spec; #350 regtest m3) | HH-4h | covered |
| GP-45 | #350 D-350-10 | Occupant owner with a lying server: hides the pin | missing | HH-13a (with the held child in the mempool) | covered |
| GP-46 | #350 review B M-e 1 | Occupant: a child sibling eviction will not replace on package fee | partial (HH-4s, spec) | HH-4s (a hold at once, Y = 2,776) | covered |
| GP-47 | #350 review B M-e 2 | Occupant: rotates its txid to restart the clock | missing | HH-4r | covered |
| GP-48 | #350 RL-1 | Anyone: a stuck conflict at or above r | missing | HH-13f | covered |
| GP-49 | #350 D-solo4-3, RS-1 | One server: invents a pin and a 500 sat/vB estimate | partial (#350 regtest m0) | HH-13b | covered |
| GP-50 | #350 review A M3, review B M3 and L2, D-350-2 | One server: ends or delays a hold | missing | HH-13c | covered |
| GP-51 | #350 D-350-12 | One server: freezes fee help by a false occupant | missing | HH-13d | covered |
| GP-52 | #350 malformed reports | A server: no size, a fee above 21M BTC | partial (#350 unit) | — (unit and fuzz are the right layer) | none |
| GP-53 | #350 RS-3h | Servers: lie about r, or only one answers | partial (HH-6, spec) | HH-13e | covered |
| GP-54 | #350 RS-3 | The market: o(r) above the limit | missing | HH-4m | covered |
| GP-55 | #350 RS-3e | Pinner: re-pins after each raise, then drops | missing | HH-4e | covered |
| GP-56 | #350 D-350-9 | Anyone: replays the wallet's own child as a conflict | partial (#350 unit) | — (unit) | none |
| GP-57 | #350 fix round 1 H | A compromised local page: a forged preview | partial (#350 unit) | — (API, not the host) | none |
| GP-58 | #350 RS-3g | Pinner: raises the pin above the confirmed amount while held | missing | HH-4h | covered |
| GP-59 | #350 RS-3j, D-solo4-8 | Host: its commitment at the channel output | partial (HH-7, spec; #350 regtest m2) | HH-7; owed: #350's outcome (b not told: a hold, alerted, no bid; the member gets exactly b) | partial |
| GP-60 | #350 D-350-6 | Restarts: to re-alert, lose a hold or reset H | partial (#350 unit) | — (owed: a restart point in HH-4h) | none |
| GP-61 | #350 review A L2, review B L1 | Miner: a reorganisation below the last signing skips a wait | partial (HH-10, spec) | — (HH-10's reorganisations are of the funding and the forced commitment; owed: one below the last signing in HH-4h) | none |
| GP-62 | #350 D-350-1 | The market: the package above the cap | missing | HH-4m | covered |
| GP-63 | B-28, TOWER-FEE 1.4 | Late host: outbids or pins the payout after E | partial (HH-7l, spec) | HH-7l | covered |
| GP-64 | LH-1, D-towerfee-15 | Late host against the member-only late leaf | missing | HH-7l (with LH-1) | covered |
| GP-65 | #348 review finding rev348b M-R3, D-towerfee-27 | Member: races a slow host's `to_local` sweep | missing | HH-14e (both branches of the race) | covered |
| GP-66 | D-towerfee-16 | Late host: keeps the spare | partial (HH-7, spec) | HH-7 (spare branches) | covered |
| GP-67 | D-towerfee-22, TF-T1b | Late host against a capped tower | partial (HH-7l, spec) | HH-7l; owed: the tower's cap K as a switch of the run (no P6 switch sets it) | partial |
| GP-68 | TOWER-FEE 4, TF-T2 | Pinner: a 1,000-vB TRUC child on the payout | partial (HH-4, spec) | HH-4 and HH-4m; owed: TF-T2's exact sizes and rates in the run | partial |
| GP-69 | TOWER-FEE 4 | Pinner: stalls a tree step | partial (HH-4, spec) | HH-4m | covered |
| GP-70 | TOWER-FEE 3.4, TF-1 | Anyone: cycles the tower's child | partial (HH-2c, spec; `cycle_regtest.py`) | HH-2c and HH-15e | covered |
| GP-71 | TOWER-FEE 3.3, 8.3 | Anyone: re-sends an older higher child | missing | HH-15e (billed 0) | covered |
| GP-72 | TOWER-FEE 3.1 | Thief: the tower's broadcaster | missing | — (operations; TF-T12 is the tower's own test) | none |
| GP-73 | TOWER-FEE TF-8 | Thief: the tower's fee coins | missing | — (the tower signer's policy test, TF-T7) | none |
| GP-74 | TOWER-FEE 8.3 | Tower: bills wrongly | missing | — (billing, TF-T8) | none |
| GP-75 | TOWER-FEE 5.3, TF-5 | Provider: never bumps | missing | HH-15e | covered |
| GP-76 | TOWER-FEE 5.4, D-towerfee-19 | The host as the tower | missing | HH-15d | covered |
| GP-77 | TOWER-FEE 6.1, 6.3 | Tower: colludes with the host | partial (T-2, spec) | HH-15b and HH-15d | covered |
| GP-78 | TOWER-FEE 4, 5.2 | Griefer with a miner: drains the pools | missing | — (economic; owed with the pools) | none |
| GP-79 | TOWER-FEE TF-7 | Servers: fake estimates to the tower | missing | HH-13e (the wallet's rule); owed: the same lies against the tower's own estimate | partial |
| GP-80 | TOWER-FEE 7.2, TF-14 | Member or host: a blind order naming a host obligation | missing | — (owed with blind orders) | none |
| GP-81 | TOWER-FEE 6.2, TF-T5 | Two payers race on one anchor | missing | HH-15c | covered |
| GP-82 | TOWER-FEE 1.3, 4 | Host: claim pin, cycle or spike against a tower | missing | HH-12 and HH-15c; owed: the tower as the claim's only broadcaster under the stretch, and a fee-paying helper (HH-12 has none) | partial |
| GP-83 | TOWER-FEE TF-17 | The market above the cap | missing | HH-4m | covered |
| GP-84 | TOWER-FEE TF-T11 | Relay policy: a 0.1 sat/vB parent at a 5 sat/vB minimum | partial (`pchain_package.py`, outside the suite) | HH-4m; owed: a node with a 5 sat/vB relay minimum (the driver raises the market, not the relay floor) | partial |
| GP-85 | #349 TH-3 at R3, D-b9b-1 | Host: partials for a round the signer cannot hold | partial (#349 unit, `d2_ready_regtest.py`) | — (unit and program test are the right layer) | none |
| GP-86 | #349 TH-3 at start, D-b9b-4 | Stale state: rebinding after a restart | partial (#349 unit) | — (unit) | none |
| GP-87 | #349 D-b9b-4 open | Host: several attempts of one scope | missing | — (parked in #349) | none |
| GP-88 | #349 D-b9b-2 | Host: newer terms after the freeze | partial (#349 unit) | — (unit) | none |
| GP-89 | #349 TH-4 | Host: binds another member's channel | partial (#349 unit) | — (unit) | none |
| GP-90 | #349 A L-3 | A stale hold in process mode | missing | — (open in #349) | none |
| GP-91 | main TH-2 | Node: forged terms, proposal or attempt | partial (`test_signer_hold` on main) | — (unit) | none |
| GP-92 | TM T-3 | Tower: never acknowledges | partial (HH-3, spec) | HH-15a | covered |
| GP-93 | TM T-2 | Tower: acknowledges and drops | missing | HH-15b | covered |
| GP-94 | TM T-4, EXP-12 | Tower: publishes what it holds early | missing | HH-15c | covered |
| GP-95 | TM LN-2 | Payer: a payment pending at `host_stop_credit` | missing | HH-16c | covered |
| GP-96 | CLAIM-SAFETY 1.3 item 5 | Host with miners: bribes miners to hold the member's HTLC-success on its own commitment until h | missing | HH-12 (the member's own commitment never published, CE-3, so the route does not exist); the bribe itself needs a real miner share (rule 8) | partial |
| GP-97 | CLAIM-SAFETY 1.4 (table: the tree but no commitment, or its own commitment pinned) | Host: publishes the tree but no commitment, or pins its own commitment | missing | HH-7 (no commitment: the payout at E); owed: the pinned-commitment run with a released payment | partial |
| GP-98 | CLAIM-SAFETY 6.3 | Tower: acknowledges the claim blob, then drops it or stays silent | missing | HH-15f | covered |
| GP-99 | CLAIM-SAFETY 6.4 | Host: a tower under another name | missing | HH-15d (the host's own tower refused); the disguised one is a stated residual of the member's choice | partial |
| GP-100 | CLAIM-SAFETY 6.1 step 5, CS-24 third clause | Tower: dies between its blob acknowledgement and the seal | missing | HH-15f | covered |
| GP-101 | CLAIM-SAFETY C2, 9.1 item 8 (one release at a time, counted by payment hash, keysend included) | Host or payer: parallel releases by one hash, MPP parts or keysend | missing | — (owed: a case releasing MPP parts and a keysend under C2; #359 5.3's burst case covers bursts) | none |
| GP-102 | #354 SG-2 (`sg2-offered`, `sg2-role`) | Host: a ladder for a payment it did not offer, or naming none, or in the wrong role | partial (#354 unit) | HH-12 (refusals) | covered |
| GP-103 | #354 `gz_ch_claim_ladder_ok` (CE-4) | Host: a forged ladder against the holder's whole-ladder check | partial (#354 unit) | HH-12 (refusals) | covered |
| GP-104 | #354 PM-10 (SIM-W8) | A colluding public payer and member: keep a payment open past the node's cancel without D | partial (#354 unit `test_payment_forward`) | HH-16b (the delta carries D); owed: the collusion's outcome, the host's net 0 | partial |
| GP-105 | #354 D-claim1-15 | A state co-signed before CE-1: host timeouts with nSequence 1 | missing | — (no channel predates CE-1 before signet; owed if a release carries channels across versions) | none |
| GP-106 | #354 (broadcasters, CE-4) | The node's `maxfeerate`: a top rung above 10,000 sat/vB refused by the member's own broadcaster | missing | HH-12 (broadcast with `maxfeerate=0`); owed: a matrix row with a top rung above 10,000 sat/vB | partial |
| GP-107 | CLAIM-FLOOR 2.4 | Host or market: the floor rises between commit and release | missing | — (#359 R40 removes the fail-back; its case is #359 5.3's newcomer-sizes case) | none |
| GP-108 | CLAIM-FLOOR 3.2 | A source reporting high (a denial); every server lying low together | missing | HH-13e (one high source only raises the floor); all lying together is a stated residual | partial |
| GP-109 | CLAIM-FLOOR 3.2 item 3 | The member's node pruned past W | missing | — (owed: a pruned node in HH-13e, counted as no node) | none |
| GP-110 | CLAIM-FLOOR 6, D-claimfloor-10 | Host: the end-date hold lengthens its window past E | missing | — (not modelled in the floor; owed with that measurement) | none |
| GP-111 | CLAIM-FUTURE 2.4 items 1 to 3 | Members and a host: collusion draining the fund, a colluding miner, Sybils | missing | HH-14d (the colluding miner); owed: fund draining and Sybils, with the fund | partial |
| GP-112 | CLAIM-FUTURE 2.5 | Host: the fund fires on a revoked commitment | missing | — (owed with the fund) | none |
| GP-113 | CLAIM-FUTURE 3.4a | A miner member: a public broadcast above α ≈ 2.7% | missing | HH-14d (the take asserted; above α a stated residual) | partial |
| GP-114 | CLAIM-FUTURE 3.2a | A restore that lost both copies loses the claim | missing | — (owed: HH-1's restore with a claim blob live) | none |
| GP-115 | #350 (package rule) | Occupant: a report whose package cannot be split is never outbid | missing | HH-4s | covered |
| GP-116 | #350 (`ra3-outbid-with-or`, `revb3-outbid-with-or`) | Occupant: once outbid, the held child is pushed again, never a raise | missing | HH-13a ("outbid" only as every agreeing server reports; no automatic raise) | covered |
| GP-117 | #350 (rotation, probe E) | Occupant: gone for one block, back under new txids | missing | HH-4r | covered |
| GP-118 | #350 D-350-5 | One server: causes an occupant hold early | missing | HH-13c (at most an early alert, no spend) | covered |
| GP-119 | TOWER-FEE 1.4 | Griefing host: bids up to G − ε | missing | HH-7l (X just below G: the payout confirms, every bump recorded) | covered |
| GP-120 | TOWER-FEE 1.4 | Host: its pinned commitment package H_8 = 14,404 above the Normal cap | missing | — (owed: HH-7l with the host's commitment pinned at H_8) | none |
| GP-121 | TOWER-FEE TF-T13 cases 3 and 4 | Host: a commitment confirmed at E − D_late − 1; a member-signed sweep outside the ladder at L + 1 | missing | HH-14e (the race at L + 1); owed: case 3, refused by the host engine | partial |
| GP-122 | TOWER-FEE 3.3 item 1 | Tower or market: an overpay after fees fall | missing | — (owed: a falling step in HH-15e's schedule) | none |
| GP-123 | TOWER-FEE 3.3 item 3 | Anyone: cycling that exhausts the ladder | missing | HH-2c (cycling); owed: a run to the ladder's end | partial |
| GP-124 | TOWER-FEE 9 | Host with a miner: a child sent privately to a miner | missing | — (needs a miner outside regtest's single node; a stated residual, rule 8) | none |
| GP-125 | TOWER-FEE 7.1 | Observer: the tower's child links its coins | missing | — (privacy; no outcome in sats) | none |
| GP-126 | D-towerfee-11 | Host: its reputation layer reads member-tower data | missing | — (separation of services; an operations test) | none |
| GP-127 | D-towerfee-17 | Locked wallet: no own-output bump while locked | missing | HH-7l (member locked and coinless: the stated outcome) | partial |
| GP-128 | D-towerfee-26 [CRITICAL] | Host: the claim of an away member with no coin and no backing | missing | HH-12 (coinless rows); #359's default-on backing (its backing case, 5.3) | partial |
| GP-129 | #349 D-b9b-3 | Host: a hold asked only at start | partial (#349 unit) | — (unit) | none |
| GP-130 | #349 D-b9b-5 | A port without a hold | partial (#349 unit) | — (unit) | none |
| GP-131 | #349 (stand-in hold, MT-54) | Host: widens a real hold | partial (#349 unit) | — (unit: a real hold is never widened) | none |

**Counts** (checked by `tools/check-hostile-cases.py`): 131 attacks. Before: 0 existing, 48 partial, 83 missing. Now: 61 covered, 27 partial, 43 none.

The 43 rows with none: 19 belong at another layer, unit, simulator, API, the tower's own tests, operations or a signet measurement (GP-14, 23, 26, 52, 56, 57, 72 to 74, 85, 86, 88, 89, 91, 125, 126, 129 to 131); GP-124 needs a miner outside regtest's single node (rule 8); 23 wait for a feature, rule or measurement not yet specified, or are #359's to cover (GP-15 to 17, 19, 28, 32, 33, 39, 60, 61, 78, 80, 87, 90, 101, 105, 107, 109, 110, 112, 114, 120, 122). Round 0 counted 95 attacks and 69 with a case; the 36 rows added here and the 27 rows now partial replace those figures. Of the cases, one has code now: HH-12, red until its features land; its oracle passes.

### 5.5 The test map (every case, its state and its earliest milestone)

The threat-coverage check (`tools/check-hostile-cases.py`) reads this table: one row per case of 5.2. **green**: its ctests run and pass; **partial**: some of its asserts run (the ctests named); **red**: written and registered, expected red until the features named (`tests/hostile/expected-red.txt`); **owed**: written here, no code yet.

| Case | State | ctests | Earliest milestone | Turns green with |
|---|---|---|---|---|
| HH-0 | partial | `hostile_never_fund`, `hostile_replace_funding`, `hostile_fund_late` | Slice 1.5 | P6c and P6e in the suite with sat and txid asserts |
| HH-1 | owed | | Slice 1.5 (keys); before balances (penalties) | P6h; option C's independent copy |
| HH-2 | owed | | before balances | `channel.md` penalties through the program; P6i |
| HH-3 | partial | `hostile_withhold_tier`, `hostile_withhold_complete` | Slice 1.5 (rounds); before balances (channels, towers) | P6k; towers (HH-15a) |
| HH-4 | owed | | before balances (regtest); before mainnet | #350 wired to the exit engine; the pin script; the fee-market driver (on this branch) |
| HH-5 | owed | | before balances | P6l |
| HH-6 | owed | | Slice 1.5 (tree); before mainnet (estimates) | P6m |
| HH-7 | owed | | before balances | design-2 payouts through the program; P6n; LH-1 for HH-7l's second half |
| HH-8 | owed | | Slice 1.5 | P6o |
| HH-9 | owed | | before Slice 2 | the INTERIM gate (SR 12) |
| HH-10 | partial | `hostile_reorg_unburied`, `hostile_reorg_buried` | before balances | the stale-view stub, a revoked commitment, a second broadcast route |
| HH-11 | owed | | before balances | P6p |
| HH-12 | red | `hostile_hh12_withheld_fulfil`, `hostile_claim_oracle`, `hostile_feemarket` | before balances | F1 #354 (CE-1, CE-4, SG-1, SG-2), F2 CE-3, F3 the ladder broadcaster, F4 p_min and E_rel (CLAIM-FLOOR 2.2; #359 2.4), F5 P6q; each probed by the case; outcomes per #359 (no refusals) |
| HH-13 | owed | | before balances | #350 in the exit engine through the program; `Shim.invent`, `Shim.estimate` |
| HH-14 | owed | | before balances | the channel engine through the program; P6r, P6s, P6t; LH-1 for HH-14e |
| HH-15 | owed | | before balances | the tower spec and code; P6u, P6v, P6w; the claim blob and seal (HH-15f) |
| HH-16 | partial | `test_payment_extpay`, `test_payment_forward` | before balances | Slice 5's external payments through the program; P6x |

## 6. The unknowns, as experiments

| ID | Unknown | Method | Pass criterion |
|---|---|---|---|
| EXP-1 | SR 8: keeping old anchors current removes the old-layer-state loss in the first milestone (TM 4; Q-1) | Simulator: every the first-milestone operation, asserting no operation advances a layer (TST-28); then an adversarial host publishing every older anchor, 10,000 seeds | Zero operations advance a layer, and in every seed the honest member's oracle amount is at least its balance. Deadline: before balances |
| EXP-2 | Do the restore rules R1 to R8 survive an independent review (TM 4; X-1) | A review by a party outside this operator of SR 9, JN 8, ST 6 and 10 against the code: two devices, folder rollback, forged guard, 16-epoch drop | Written review with no open High or Critical finding, and each finding has a test. Deadline: before Slice 2 (B-26) |
| EXP-3 | B, A, M_spike on signet and mainnet (TM 4; Q-3) | Measure confirmation delays of 0.1 sat/vB v3 packages on signet over two weeks (at least 200 samples); replay two years of mainnet fee history for M_spike | The measured 99th percentile of confirmation delay is at most the A in force, and the replayed spike is at most M_spike; otherwise the constants are raised before balances (signet) or mainnet |
| EXP-4 | TM 4's libsecp256k1 question is answered from the pinned source (audit Q-4: an unset structure fails its magic-byte argument check; the program's callback does not abort; `test_bip327.c` covers a bad secret nonce). Still open: an all-zero session or key-aggregation cache on the program's own context | Unit test on the program's context: pass all-zero structures to each session function | Each returns 0; exactly one illegal-callback call each; no abort. Deadline: before Slice 2 |
| EXP-5 | Payout and penalty pin cost (F-2, B-24) | HH-4, HH-4s and HH-2p on Core 29.0 and 29.1, with pin children of 1,000 vB at 0.234, 0.5 and 1 sat/vB (F = 234, 500 and 1,000 sat) and of 200 vB at 5 sat/vB (F = 1,000 sat); every child within the 1,000-vB TRUC limit | Every payout confirms by E + A and every penalty by `penalty_send_by` at every pin size; any miss blocks balances until an opt-in fee coin is built and the case passes with it |
| EXP-6 | Mass expiry under full blocks (F-6; B-15, HO-16) | `tree_massexit.c` at 128 and 230 members with full mempools: the host forces every member from `host_spare_by`, at its own rate, while publishing revoked commitments for some and leaving HTLC claims pending for others | Every penalty confirms by `penalty_send_by` and every HTLC claim by `go_on_chain_by` (zero late), and the host's forcing completes by `host_force_by` for every member; the largest member count that passes is the member limit for balances |
| EXP-7 | Do public relays accept a v3 step at 0.1 sat/vB, alone and as a package (F-7) | Probe each configured signet server with a harmless v3 package | At least two independent servers accept the package; the program's per-server check agrees with the probe for every server |
| EXP-8 | Is a device watcher every W − B − A − M blocks enough without a tower (W-8) | Signet, 20 trials over 30 days: member device off except one run per interval; host publishes a revoked state at the worst moment | Penalty confirms by `penalty_send_by` in 20 of 20 trials; any miss means balances require an acknowledged tower |
| EXP-9 | Does a VM snapshot of a running wallet reuse a nonce (X-3) | Snapshot a test wallet mid-round, resume both copies, 50 trials at different steps | No second partial signature on any nonce in 50 of 50 trials; any reuse means a monotonic counter is required before balances |
| EXP-10 | The service-worker squatter (audit D-5; LA OP 43) | Run LA test 23.6 T14 in Firefox, Chromium and Safari | The squatter obtains no passphrase or sign-in phrase in any browser |
| EXP-11 | Does the held set fit the independent copy (B-13) | Size the signed trees and payouts per factory at 4, 64 and 230 members | At 230 members the held set of one factory fits the per-blob cap the tower spec sets; if not, a separate store is specified before balances |
| EXP-12 | Which triggers a key-less tower may hold without being able to grief (T-4) | List each pre-signed transaction and when it becomes valid; broadcast each early on regtest | For every allowed trigger the early broadcast leaves every member's oracle amount unchanged; a trigger that changes it is not allowed |
| EXP-13 | Provenance of the build server's bitcoind (SC-11) | Check its hash against guix.sigs as CI does | It matches at least three signers; otherwise it is replaced before the next regtest gate |
| EXP-14 | Does a sibling's exit change this member's payout (OM-3) | Simulator: every sibling exit at every depth | This member's oracle amount and payout txids are unchanged in every case |

## 7. Design decisions in this document

`[OPTIONS] Status vocabulary — the audit has five states (with SPEC); this job asks for four — options: keep SPEC; fold it — choice: fold SPEC into PLANNED when a slice or PR owns it, else NOT PLANNED, and require a test on main for DEFENDED, so code without a test is never counted as a defence (fail closed) — revisit if the owner wants SPEC back.`

`[UNCLEAR] "Before Slice 2" against "before balances" — SLICES.md: Slice 2 is the first payment, so the two are close — options: one deadline; two — choice: two, with "before Slice 2" meaning before the first channel-engine PR merges (the gate, keys, chain checks) and "before balances" before any non-zero balance, because some items must be in place before channel code is written on top of them; wherever the trust audit set an earlier deadline than this document would, the audit's (stricter) deadline is used — revisit when Slice 2's plan is written.`

`[CRITICAL] The INTERIM gate as a merge blocker — SR 12; designer 1143/26 and 1242/1 (the inversion); no code on main — options: a CI test (HH-9) that blocks the first channel PR; rely on review — choice: the CI test, with a mutant proving it can fail — revisit at the #508 re-import, when INTERIM goes.`

`[DEVIATION] Towers before Slice 2 — main (ux/decisions.md 16h, PLAN.md:82) puts towers after 1.2.0; the owner approved the key-less tower on 2026-12-06 and said "yes ship the watchtower before slice 2" on 2026-12-07; the designer's posts do not mention towers — options: keep main's schedule; towers before Slice 2 — choice: towers before Slice 2 (B-4), as the owner decided, and until a tower acknowledges, refuse a balance to a member with no running watcher (fail closed); main's two documents are listed for change in section 8 — revisit if the owner's final review reverses it.`

`[OPTIONS] Where hostile behaviour lives — P6a to P6g are switches in the test build — options: more switches; a separate hostile host binary; a message-level proxy — choice: switches in gazpacho-test for the host's own acts (consistent with P6, checked absent from release by release_build.py) and a separate regtest script for acts anyone can do (pins, publishing pre-signed transactions) — revisit if switches start to change production code paths beyond a guarded hook.`

`[OPTIONS] Expected-red tests for unbuilt features — options: write HH cases only when their feature lands; write them now as listed expected failures — choice: write each as soon as its switch can exist and list it as an expected failure naming the feature that turns it green, so every gap stays visible in ctest — revisit if expected failures hide real regressions.`

`[UNCLEAR] Free seats against the design-2 payout (HO-5) — SR 14 point 2 makes a deposit a precondition; OD rec 7 keeps seats free in the first milestone; the designer makes the host pay for silent members (1242/1, "Inversion of Timeout Default", the drained-client list, item 1) — options: deposit; joining minimum from the first payment; coin proof; invitation-only — choice: HH-8 measures the host's cost and asserts only the member's outcome; recommend invitation-only design-2 lobbies before balances and a minimum or coin proof before public lobbies — revisit with the owner's answer on seat cost.`

`[DEVIATION] Upstream rotation must never be adopted (UP-1) — upstream's experimental rotation hands member keys to the LSP before their funds are drained and pays every output, balances included, to the LSP; the designer has clients transfer their own funds (1143/1) and allows key handover either atomically by a PTLC pay-for-scalar or as a separate step after the client has drained its funds (1242/1); owner rec 4: keys only after payment; OD Q4: no key handover at all in 1.0.0, stricter than the designer; main's docs/PLAN.md:82 still lists "the reference's key-hand-over rotation" under Later — options: import upstream rotation after its fixes; build a co-signed close into the new factory — choice: our own co-signed close, ban ladder_* now (compiled, unused), and amend PLAN.md:82 (section 8); a handover before the funds are drained is never adopted — revisit a handover after draining only with the owner, after upstream's fixes have an independent review.`

`[UNCLEAR] A late host can outbid or pin the payout after E (B-28) — designer 1143/26: the LSP "must" act before the timeout "or else it risks loss of all funds"; EX 5.5 says the host has nothing to gain from stalling, which holds for the member's balance but not for its capacity and spare — options: the member's own-output bump only (needs an unlock); a tower-held bump (a pre-signed child or a tower fee coin); accept the loss of the incentive — choice: own-output bump now, HH-7l records the locked case, and the owner decides on a tower-held bump before balances — revisit after EXP-5.`

`[OPTIONS] Replacement cycling (B-29, HO-15) — designer silent — options: rebroadcast every block; a cltv_expiry_delta margin above the cycling window; per-member in-flight cap; a tower as second broadcaster — choice: all four, sized by HH-2c on regtest — revisit if HH-2c shows the margin is too large for routing.`

`[DEVIATION] Superseded payouts (B-30) — owner rec 2a: a channel's size may change after setup if the payouts above it are re-signed, or the member holds a reserve; but every old version stays valid from E, and after growth an old one pays the member less than its own balance — options: (a) one payout version per shared output, the member refusing any re-sign (no resize under design 2 in the first milestone); (b) keep the member's balance at or below the smallest capacity across every valid version; (c) poison or revoke old versions — choice: (a) in the first milestone, which is fail-closed: there is only one version, so none can pay less (the first milestone sells no receiving room, so nothing needs a resize); (b) or (c) is for 1.0's receiving-room phase — revisit when that phase specifies resizing, or if the owner wants rec 2a's re-sign in the first milestone.`

`[UNCLEAR] Tower triggers on "certain conditions" (T-4) — owner 2026-12-06 wording; no specification — options: penalties only; penalties and payouts; any pre-signed transaction — choice: penalties only until EXP-12 shows another trigger is harmless when fired early (fail closed) — revisit after EXP-12.`

`[UNCLEAR] The held set after an old host-held backup (B-13) — option C covers penalty data only — options: extend the independent copy to every signed tree and payout; accept — choice: extend, subject to EXP-11 — revisit if the held set does not fit a tower blob.`

Added 2026-12-21 (job hostile-2, section 5's extension):

`[OPTIONS] D-hostile2-1 How an expected-red case is kept honest — rule 7 asks for red, listed cases — options: ctest WILL_FAIL (passes on any failure, a crash included); a skip code (looks like an environment gap); a pass expression on an "EXPECTED-RED HH-n: <missing>" line plus a list file and a coverage check — choice: the pass expression, so a crash, a wrong reason or an unexpected pass all fail, and the flip to green is forced in the feature's own PR (the hostile-first rule) — revisit if the coordinator wants red cases to show as failures in ctest's summary.`

`[OPTIONS] D-hostile2-2 How the fee-market driver makes a market — options: blocks assembled by the driver (generateblock with chosen transactions); prioritisetransaction; Bitcoin Core's own template over compressed blocks (-blockmaxweight=40000) kept full with the driver's own transactions at the rate — choice: Core's template, so the claims under test are selected by the real mining code (packages, TRUC, sibling eviction), at a small block size so a 72-block stretch needs about 1,700 filler transactions rather than hundreds of thousands — revisit if a case needs a mempool larger than the default 300 MB to evict (a smaller -maxmempool then).`

`[CRITICAL] D-hostile2-3 A payment lost in a stretch, against HH-7f's bound — CLAIM-FLOOR 5.2 and CLAIM-FUTURE 0 and 1.2 say a protected payment can be "lost whole, whatever its size" in a stretch above its top rate; #359 adds the economic floor, one released payment below p_min per channel, up to p_min − 1; HH-7f asserts "the member's loss is at most UNPROTECTED_MAX", an owner-approved bound (option C) — options: fail HH-12 on any loss above UNPROTECTED_MAX; record the losses as the documents' stated residual and the economic floor, and qualify HH-7f; leave HH-7f as written — choice (tentative, round 1): HH-12 records them (its floor-miss row, 50,000 sat lost to 400 sat/vB for all of D; its economic-floor rows, 2,220 and 30,000) and fails only on a loss the oracle does not predict; HH-7f carries a qualifier pointing here, and its text is not narrowed silently — revisit: the owner decides whether HH-7f's bound stands (raised from [UNCLEAR] in round 1, review A L-1).`

`[UNCLEAR] D-hostile2-4 HH-12's market model — the documents do not say how the host's HTLC-timeout competes once valid — options: the timeout wins the first block it is valid (the host pays above the market); the timeout competes on rate with the top rung — choice: the first, the conservative one for the member: a claim counts only if it confirms strictly before cc + D — revisit if the regtest run shows a rung winning block cc + D against the timeout.`

`[OPTIONS] D-hostile2-5 Chain-server lies — options: switches in the program; run-time controls of the Esplora look-alike — choice: look-alike controls (Shim.hide and Shim.lie exist; Shim.invent and Shim.estimate added with HH-13), so the program under test is the release code path; consistent with rule 2 (what any server can do, the harness does) — revisit if a lie needs protocol-level timing the look-alike cannot give.`

`[OPTIONS] D-hostile2-6 New switch names — rule 1 continues the P6 series — options: per-case names; P6q onward — choice: P6q to P6x (P6h to P6p are taken by HH-1 to HH-11), checked unused on main and every open branch on 2026-12-21; member and tower switches live in the test build of those programs — revisit if a switch is split.`

`[OPTIONS] D-hostile2-8 How the expected-red case finds its features — options: a fixed red line (cannot pass unexpectedly); probes of real identifiers only (F2 to F4 have none yet); probes of named identifiers the feature PRs define, plus a fail when HH-12's own switch P6q is built while anything is missing — choice: the third: F1 probes #354's real `GZ_CH_CLAIM_DELAY_MIN` and `gz_ch_claim_ladder_ok`, F5 the switch string in the test build, F2 to F4 the names `gz_ch_hold_own_commitment`, `gz_ch_claim_broadcast`, `gz_ch_claim_pmin` (a feature PR using another name updates the probe in `hh_claim.py` in the same PR; P6q cannot be built without the case failing) — revisit when F2 to F4 are specified.`

`[OPTIONS] D-hostile2-9 The fee-market driver's last-gap filler — options: a 93-vB P2WPKH spend (leaves up to 92 vB to anything, a lone anchor spend included); a 65-vB keyless-anchor (P2A) spend paying the step's own rate, coins prepared per step, the big fillers 0.1 sat/vB above the rate so the small ones fill last — choice: the P2A filler, so the gap is below the smallest standard transaction; its coins are keyless, so the driver needs a regtest node of its own (the cases give it one) — revisit if a case shares the driver's node with a party that spends anchors.`

`[DEVIATION] D-hostile2-10 HH-12's outcomes follow #359 before #359 merges — the owner decided "no refusals of incoming payments" on 2026-12-21; #359 (design, open) states the rule and lists HH-12's changed rows — options: keep the refusal rows until #359 merges; follow #359 now — choice: follow #359 now, as the coordinator asked: no refusal row, C2's wait and the economic floor, backing default-on named; HH-17 stays #359's — revisit if the owner changes #359.`

`[UNCLEAR] D-hostile2-7 What "existing" means in the gap table — options: any test of the defence; an HH ctest asserting the outcome — choice: an HH ctest only; unit tests and non-hostile regtests count as partial, so the table shows what the suite itself proves (0 existing on main at 360ee16) — revisit if the coordinator wants unit-proven defences counted as covered.`

## 8. What this changes elsewhere

Besides this document, the PR changes one line in TM and the handbook chapter list (with the rebuilt handbook); the December docs plan edits no older document. Each "owe" in section 4 becomes a work item in the slice its deadline names, and the coordinator records the decisions of section 7. These documents on `main` contradict owner decisions or this model and need a change in their own reviewed PRs:

| Document | What it says | Change needed |
|---|---|---|
| `docs/PLAN.md:82` | Later: "the reference's key-hand-over rotation"; "After 1.2.0: mode D, watchtower services" | Replace the rotation with "a co-signed close into the new factory; a key handover only after the funds are drained, and only after the owner decides" (UP-1); move the key-less tower before Slice 2 (owner, 2026-12-07; B-4) |
| `docs/ux/decisions.md` 16h | Towers after 1.0 | As PLAN.md (B-4) |
| `spec/exit.md` CH-20, P7; `spec/safety-rule.md` R8 | "Pending owner decision (P7)" | Record option C, owner-approved 2026-12-07 (decisions row 151; B-13) |
| `spec/exit.md` 5.5 | "the host has nothing to gain from stalling a member at the end date" | True for the balance; add the late host outbidding or pinning the payout after E (B-28). **Done** (kbclean, 2026-12-17) |
| `docs/THREAT-MODEL.md` 2.4 | False fee rates "Not addressed" | Stale (CS-5); fixed when TM is next revised |

## 9. Before release: the software supply chain (not part of the protocol trust model)

The owner, 2026-12-07: trustlessness means the protocol and the code; the software supply chain (accounts, required reviews, signed commits, reproducible builds, the audit date) is release hygiene for before public release and mainnet, and in threat documents it sits in its own section (CORRECTIONS item 7). These rows are therefore outside section 2's tables and section 3's counts. Status keys are as in section 1, plus **in place, untested**: a control set by configuration with no check that fails if it is removed. The import check against upstream, which decides which protocol code runs, stays with the protocol rows as UP-5.

**The single point of failure (SC-1).** One GitHub account is the sole admin of the repository, the author of every commit, the owner of upstream SuperScalar, and holds a token on the build server. `main` requires CI checks but no approving review and no signed commits; the build server's deny list is client-side only. Whoever controls that account or that server can land code on `main`, change upstream to match, and pass the import check, which compares against hashes stored in the same repository.

| ID | Attacker | Gain | Defence | Status | Deadline | Sev. | Audit |
|---|---|---|---|---|---|---|---|
| SC-1 | Whoever takes the account or the build server | Ships theft code to every user, with matching upstream | A separate unprivileged identity for the build server (no admin, no `workflow` scope); admin kept off the server; required approving review by a different human; code-owner review; signed commits; org 2FA | NOT PLANNED | **before release** (owner, 2026-12-07) | **Critical** | S-1 |
| SC-2 | Same, or a builder | A binary that does not match the source | Reproducible builds (#40) and a second builder on separate infrastructure | PLANNED (#40, draft) | before release (before any distributed binary) | High | S-2 |
| SC-3 | Same | Unsigned or moved tags and releases | Tag protection, immutable releases, an offline signing key, two signers | PLANNED (#40) | before release (before any binary) | High (Critical at the first binary) | S-3 |
| SC-4 | Same | Unsigned commits pass as the maintainer's | Sign with a key held off this server; require signatures | NOT PLANNED | before release | High | S-4 |
| SC-5 | Every defect the operator cannot see | No independent audit | An outside audit: signer boundary, import, storage crypto, release pipeline (the restore-rule review is B-26, a protocol item) | NOT PLANNED | before release (the audit: before a public signet binary) | High | S-5 |
| SC-7 | A dependency | System OpenSSL and libcurl in a release | Build from hashed source | PLANNED (#40 RE3b) | before release | Medium (High at release) | S-7 |
| SC-8 | A dependency or action | Unmonitored advisories; SHA pinning not enforced | Enable both | PLANNED (#40 RE7) | before release | Medium | S-8 |
| SC-9 | Anyone | Users cannot check what they install | `docs/VERIFY.md` | PLANNED (#40) | before release | Medium | S-9 |
| SC-10 | A dependency host | secp256k1-zkp fetched at configure time by commit only | A retained archive with a SHA-256, or vendored | NOT PLANNED | before release | Low | S-10 |
| SC-11 | Whoever supplied the server's bitcoind | Tests pass against a doctored node | Check it as CI checks its own (guix.sigs) | UNKNOWN (EXP-13) | before release (EXP-13 sooner, for the regtest gates) | Low | S-11 |
| SC-12 | A pull request | CI as an attack path | SHA-pinned actions, read-only tokens, hosted runners, no `pull_request_target`, no secrets (in place by configuration) | in place, untested (a lint step owed) | before release | Low | S-12 |

**Checks.** Each is a CI or settings check, run where it can fail.

| ID | Check | Exists |
|---|---|---|
| SC-1, SC-4 | A scheduled CI job (read-only token) that reads the branch rules of `main` and fails unless an approving review by someone other than the author and signed commits are required | owe |
| SC-2 | Two builds on separate infrastructure compared byte for byte | owe (#40) |
| SC-3 | Tag protection and immutable releases read back by the same job | owe |
| SC-5 | The outside audit's report, with each finding tracked to a test | owe |
| SC-7 | The release build fails if it links a system OpenSSL or libcurl | owe (#40) |
| SC-8 | Dependency alerts and SHA pinning read back by the settings job | owe (#40) |
| SC-9 | `docs/VERIFY.md` followed end to end by a second person | owe (#40) |
| SC-10 | The configure step checks the secp256k1-zkp archive's SHA-256 | owe |
| SC-11 | EXP-13 | owe |
| SC-12 | `ci.yml` review rules (SHA pins, permissions) | related: checked by review; owe: a lint step |

**Without a check (all 11):** SC-1, SC-2, SC-3, SC-4, SC-5, SC-7, SC-8, SC-9, SC-10, SC-11, SC-12.

**Decision.**

`[CRITICAL] One account controls repository, upstream and build server (SC-1) — no spec position — options: as now; an unprivileged build identity, required review by a different human, signed commits — choice: the latter, before release (the owner's instruction of 2026-12-07 places it outside the protocol trust model), with a CI check that fails if the branch rules weaken; until then the INTERIM gate's merge blocker (HH-9) can be removed by the one admin, a release-hygiene risk accepted with that instruction — revisit when a second maintainer exists.`
