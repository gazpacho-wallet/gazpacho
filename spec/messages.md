# Factory messages

Specification draft 3, 2026-12-03. **Draft 3 applies the signing checks (section "Changes in draft 3") and is not itself reviewed.** Draft 2, 2026-11-12, amended 2026-11-17 (BD: the binding moves to `ready`; the amendment is not itself reviewed). Status of draft 2: draft 1 brought fully in line with `signing-round.md` and `safety-rule.md` draft 4 after the third, joint review (`docs/reviews/spec-review-3.md`). Draft 2 has not itself been reviewed. Written for slice 1 (form a factory on signet). It gives the exact encoding of every message of `signing-round.md` section 4 for the creation round, and the lobby's messages. Items marked **(open)** are listed at the end. Draft 1's "(prov.)" marks are gone: every one is now settled by `signing-round.md` draft 4. Values marked **proposed, owner to confirm** are Slice 1 choices the owner has not objected to and has not yet confirmed.

## Changes, 2026-12-23: invitation-only lobbies, the host's checks (M7d track L, piece invite1)

SAFE lane (who may take a seat). Not itself reviewed. Builds the invitation of 6.11 as specified there (a host-signed, single-use, expiring token for one lobby, carried in `join` record 9) and settles what 6.3 and 6.11 left to the host. Code: `core/lobby` (`gz_lobby_host_invite`, the join checks), tests `tests/lobby/test_lobby_invite.c` and the hostile case HH-17 (`THREAT-MODEL-2.md` 5.2).

| Change | Where |
|---|---|
| A join in an invitation-only lobby is checked in a fixed order, and each failure has its own reason: 16 none, 23 not 88 bytes, 22 issued by this host for another lobby, 21 not an invitation this lobby issued (unknown, altered, or its signature fails), 18 spent by another seat, 17 expired. The host takes only invitations it issued **and saved**; a guess costs a table lookup, never a signature check | 6.3, section 10's reason table |
| The host saves each invitation it issues before anyone is given it (journal record `invite_issued`, `0x00010022`), at most 64 a lobby; the spent `invite_id` is field 24 of the seat record, in the batch that creates the seat | 6.11; `journal.md` 9.1; `docs/notes/lobby.md` |
| A seat keeps the invitation it was first seated with: after a `leave` it comes back on that one only | 6.3 |
| An invitation refusal counts as an invalid join: the third on a connection closes it | 6.3 |
| Expiry: valid while the host's clock is before `expires_at` | 6.11 |
| Not yet built: `join_answer` (36) and admission by approval (seat state 8): a join without a good invitation is refused, as for a host that takes no join requests | 6.3, 6.11 |

Reasons 21, 22 and 23, seat field 24, `lobby_opened` field 12 and record `0x00010022` were free on main and on every open branch on 2026-12-23.

- `[OPTIONS] D-invite1-3 Distinct reasons for a bad invitation — 6.3 named 16, 17 and 18 only; a forged, foreign or truncated invitation had no reason of its own — options: (a) reason 5 "invalid" for all three; (b) three new reasons 21 to 23 — (b): the member's side shows what went wrong (a link for another lobby is a person's mistake, a forged one is not), at no cost to the host — revisit with join_answer's build.`
- `[OPTIONS] D-invite1-4 Only invitations the lobby issued and saved — 6.11 says valid when the signature verifies — options: (a) the signature alone; (b) the signature and the lobby's saved list — (b): a stranger's guess costs a lookup and never a signature check, the list gives the bound and later revocation (AF-85), and an invitation the host signed but never saved (a crash before the save) was never given to anyone — revisit if invitations must outlive the host's journal.`
- `[OPTIONS] D-invite1-5 At most 64 invitations a lobby, for its life — options: (a) 64; (b) a multiple of target plus standbys; (c) a bound on unexpired ones only — (a): twice the largest seat count (32), a fixed table, and enough to invite again after no-shows — revisit when lobbies grow past 32 seats.`
- `[OPTIONS] D-invite1-6 A seat's invitation is fixed — a member that left may join again with the same key — options: (a) it comes back on its own invitation only; (b) on any valid one, spending each (a list per seat); (c) no return in an invitation-only lobby — (a): one spent invitation per seat key, as the spec's "not used by another seat" asks, with no list to bound — revisit with approval (state 8).`
- `[OPTIONS] D-invite1-7 Spent before expired; the refusal counts against the invalid-join limit — options: order spent/expired either way; a limit of its own — the spent reason first (spent is final, expired is not news), and the existing limit of 3 invalid joins a connection — revisit with measurements of the limits (13 point 11).`
- `[DEVIATION] D-invite1-8 join_answer (36) and approval (state 8) are not built yet — 6.3 answers every join of an invitation-only lobby with join_answer as well — the refusal travels in lobby_status record 13, which the member saves in lobby_ended and shows; join_answer is the next piece — revisit in that piece.`

## Changes, 2026-12-24: `claim_rung_sigs` (1062), the host's rung signatures at release (CE-2; TENTATIVE)

**Tentative: follows the release-gates draft (#376); the owner's rulings may change it (D-ce2-8 [UNCLEAR]).** SAFE lane; not itself reviewed. New **14.12**: kind 1062, host → member, the host's signature on every rung of a covered payment's claim ladder, read by the member before it releases the payment (`channel.md` 5.5a, CE-2). The text restates #376's 14.12 (at `65fa6a3a`), brought in with the code that reads it; 1062 is the number #376 gives it, in the reserved 1053 to 1151, and was unused on `main` and on every other open branch on 2026-12-24.

## Changes, 2026-12-13: the opt-in host reserve declared at join (OD-16 (b); fix round 1 of #249)

SAFE lane. Not itself reviewed. From `terms.md` 4.2a "The opt-in host reserve" (owner decision OD-16 (b), 2026-12-13; the spare and the decision in full: `docs/design-2026-12/SPARE-LIQUIDITY.md`).

| Change | Where |
|---|---|
| New `join` record 10 `host_reserve` (`u64`, even): present exactly when the member's `require_host_reserve` is on; the host refuses a value above ⌊`channel_sat` / 2⌋ before any seat exists | 6.3 |
| New `lobby_status` reason 20: the declared host reserve is above half the channel | 7.9 |
| `accept_channel` record 34 equals the seat's record 10 (0 when absent); the host never aborts on it | 14.2 |

Join record 10 and reason 20 were free on main, on every open branch and in every local clone on 2026-12-13.

## Changes, 2026-12-12: the design-2 lobby and the opening inside the round (SL2-B9 spec pass)

**SAFE lane. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Source: `docs/notes/d2-open.md` (planning review sl2b9plan, H-2, M-2, M-3, S-1, S-3, S-4).

| Change | Where |
|---|---|
| `ready` record 64 is sent exactly when the lobby's outer terms carry `tree_design` = 2 (`terms.md` 3, type 40). Without it in a design-2 lobby, or with it in an INTERIM lobby: `lobby_status` reason 5 | 6.4 |
| Records 44, 52 and 64 of `round_propose` are present exactly when the lobby is design 2. A proposal that does not match its lobby's term 40 is refused, reason 9, before any nonce | 7.2 |
| Reason **131**: the channel opening failed this party's checks (`channel.md` 8.3) | 7.9 |
| `open_channel` gains records **36 `host_force_by`** and **38 `host_stop_credit`**, which the member bounds (`docs/notes/d2-open.md` 8, SD-1). The opening's order is strict (1024, 1026, 1028, 1030). Commitment 0 is never signed in 1044. The member's S5 is saved before `funding_signed`, not before its first partial signature, which contradicted `channel.md` 8.1. The engine's stand-in opening is withdrawn: the code changes to match this section (D-sl2b9spec-4) | 14.2 |

Reason 131 and `open_channel` records 36 and 38 were free on main and on every open branch on 2026-12-12.

**Fix round 1 of #243 (2026-12-13; reviews revbsa and revbsb).** An opening interrupted after `open_channel` is aborted, never resumed: messages carrying a verification nonce are never resent after their sender lost the nonce (`channel.md` CN-7, CN-9), so the earlier "resend byte for byte" rule is withdrawn (revbsa H-1). Records 36 and 38 are clamped by the member, not refused (revbsa L-1). Record 64 and records 44, 52 and 64 follow term 40 for purpose-1 proposals only (revbsa L-8).

## Changes, 2026-12-12: the minimum spare (balance gate B0-3)

**Built on tentative owner decisions (OD-16, 2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** SAFE lane. A marked, dated exception to the frozen proto specs (D2B-19). Source: `terms.md` 4.2a. **Built 2026-12-17** (B0-3's rule-1 pull request): record 52 is encoded after record 50, decoded for purpose 1, and marks a purpose-4 stream as carrying creation records; test 65 is in `tests/signing/test_round_msg.c` (the wire) and `tests/tree/test_tree_checks.c` (the member's refusals).

| Change | Where |
|---|---|
| New `round_propose` record 52 `spare_rule` (`u8`): required with value 1 in every design-2 proposal, refused in an INTERIM or purpose-4 proposal; absent in a saved design-2 proposal means rule 0. Number 52 was free on main and every open branch (2026-12-12) | 7.2 |
| The leaf split is no longer always half each: it follows the named rule (`terms.md` 4.2a) | 7.2 |
| Test 65 | 12 |
| Fix round 1 (revspa N-1 and N-3, revspb nit 3): record 52 is covered by the record-240 signature; where the two rules build the same bytes it binds nothing signed; only purpose 1 carries it | 7.2 |

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs (D2B-19).

| Change | Where |
|---|---|
| Kinds 518 `close_check` (host → member), 520 `close_answer` (member → host), 522 `close_cancel` (host → member), in `PROTOCOL.md` 10.1's cooperative-close range; their records in `close.md` 6.1, 6.2, 6.6 | 4.1 |
| `round_propose` with purpose 4: the close profile, records 90 `close_amounts`, 92 `close_host_script`, 94 `close_feerate`, 96 `close_answers` (every member's signed `close_answer`, draft 2); records 18 and 24 to 64 absent (`close.md` 6.3) | 7.2 |
| `round_abort` reasons 137 to 141 for the close; 142 reserved (`close.md` 6.7; 135, CCL-14, added in draft 3, reviews A-M3, B-M3) | 7.9 |
| Draft 3 of `close.md`: 7.2 gains the purpose-4 note and rows 90 to 96 (review A-L2); 7.9's reasons in numeric order, 129 before 130 (review B-N4) | 7.2, 7.9 |

## Changes, 2026-12-08: payouts in the creation round (DESIGN-2-BUILD S2)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19: the note recommends editing `spec/`, which governs the code, and carrying each edit into the new set).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Record 44 `distribution`: required in a design-2 proposal (absent: reason 1), equal to the member's rebuild; refused in an INTERIM one. It had said the record is removed under design 2 | 7.2 | SG-2 |
| Record 64 `payout_scripts`: the member that refuses it for not understanding it is an INTERIM-only member; from Slice 2 every member signs payouts (D2B-14) | 7.2 | SG-4 |
| `round_tier_result` of the creation tier carries the aggregated payout signatures, only after every commitment 0 is stored | 7.6 | SG-3 |
| Fix round 1 (revd2sa L3, made in S4): record 30 names the member's floor on R | 7.2 | SR-5 |

- [DEVIATION] A design-2 proposal without record 44 is refused with reason 1, not DESIGN-2-BUILD SG-2's reason 9 — record 64 already refuses missing payouts with reason 1 ("the payouts are missing") — options: 9, 1 — chose 1, one reason per cause — revisit with the reason table's next pass (fix round 1, revd2sa L4, revd2sb N1).

## Changes in draft 3 (2026-12-03): the signing checks

Not itself reviewed.

| Change | Where |
|---|---|
| Record 24's meaning split into INTERIM and design 2; the member's design-2 lower bound, and (review of #138) an upper bound from the frozen terms | 7.2 |
| Record 44 under design 2 | 7.2 |
| The creation tier's result waits for commitment 0; the payouts arrive in it | 7 |
| `ready` record 64 `payout_script`; `round_propose` record 64 `payout_scripts`; duplicate scripts refused; reasons 128 and 129. Numbered in the application ranges of `PROTOCOL.md` 4.1 and 10.6 (review of #138; first published as records 16 and 52 and reasons 13 and 15) | 6.4, 7.2, 7.9 |
| `leave` (reason 1) when the member stops following a lobby under the watch budget | 6.6 |
| The member watches input 0 of `funding_tx`; H11's common input 0 | 7, 7.9 |
| Second confirmation of #138: `unready` reason 4; a reason 130 on a script only this host has seen is a host fault | 6.4, 6.5 |
| Confirmation reviews of #138: reason 130, a payout script used by two seats; the seat's script fixed from its first accepted `ready` | 6.4, 7.2, 7.9 |
| Reviews of #138: reason 129 also when an earlier attempt of the lobby is Abandoned; a member with partial signatures out may leave; record 24's upper bound | 6.6, 7.2, 7.9 |

## Changes, 2026-11-26: cancel reason 5

| Change | Where |
|---|---|
| `cancel` reason 5, "the host could not fund it by the deadline": the start rule asked for a ready check at or after the deadline and the host's wallet was short, or could not tell. Before, such a lobby ended with reason 2 (the host's choice), which told members the host walked away. Pre-launch, no old client reads reason 2 for it (review B of #106, L-1). Vector M4 | 6.10, 11 |

## Changes, 2026-11-17: BD, the binding moves from `join` to `ready`

**Naming.** BD is the binding decision of 2026-11-17, and BD1 to BD6 are its rules. The binding check called them K1 and K1-1 to K1-6; they were renamed so as not to clash with K1 of `docs/DECISIONS-WITHOUT-OWNER.md` (the chain lag limits) or with the journal's vectors J1 to J6.

**Not itself reviewed.** Owner decision of 2026-11-17 on the check `docs/notes/k1-join-binding-check.md` (option c with its five additions). No new draft number. Only the lobby's `join` and `ready` and the participant entry of `round_propose` change. The round identifier, the binding hash and the contribution key's binding signature are unchanged byte for byte.

| Change | Where |
|---|---|
| `join` carries no keys and no signatures. Records 2, 4, 6 are retired; they are even, so a `join` carrying them is refused | 6.3 |
| `ready` carries `factory_key` (12) and `bind_by_contribution` (14) in every copy. The first `ready` fixes the seat's factory key | 6.4 |
| `bind_by_factory` dropped: the factory key signs only group-signature items | 4.3, 6.4, 7.2 |
| BD1: one (contribution key, factory key) pair per seat for the lobby's whole life. A key any other seat ever used is refused | 6.3, 6.4 |
| BD2: the factory key is derived at the first `ready`, under the seat's saved epoch. No `ready` is sent for a seat of an older epoch | 6.4 |
| BD3: the factory public key is saved (`seat_key`) before the first `ready` is sent | 6.4, `journal.md` 9 |
| BD6: a seat with no factory key is never chosen | 6.4 |
| Participant entry 194 → 130 bytes | 5, 7.2 |
| Vectors M1 and M3 regenerated; M1 is now 281 bytes. `binding` and `bind_by_contribution` are unchanged | 11 |
| Tests 22, 30 and 43 restated; tests 57 to 62 added; open point 8 restated | 12, 13 |
| What the code must change, after PR #52: `docs/notes/k1-join-binding-check.md` section 6 | — |
| Review of 2026-11-18, H1: `seat_key` keeps the first `bind_by_contribution` (field 10); every later `ready` sends those bytes; the host accepts any valid signature over the same `binding` and keeps the first it saved | 6.4, `journal.md` 9.1, test 60 |
| Review M1: a stale seat sends nothing, `leave` included; the member may join again with a fresh key pair of the current epoch | 6.4 BD2, test 64 |
| Review M2: the factory key's rule is "within the protocol"; outputs the import pays to it are outside it until `exit.md` 3.4 and `channel.md` remove them | 4.3, 6.4 |
| Review M3: BD5a, compare with `seat_key` at every derivation; at a `ready` a difference sends no `ready` | 6.4, test 63 |
| Review M4: rules renamed BD1 to BD6 (formerly K1-1 to K1-6) | All |
| Review L1, L2, L4, L6: standbys and understudies named in BD6; the host's entry key equals the terms' `host_key`; host-binding vector owed; a refused later `ready` is answered with reason 5 and the seat keeps its state | 6.4, 7.2 |

## Changes after draft 2

| Change | Why | Where |
|---|---|---|
| A member sends `hello` again when it gets no answer: after 1.5 s, every 1.5 s, at most 5 times per connection | 2026-11-18: `program_lobby` case 3 failed now and then. A member restarted in process reconnected within a second of its first `hello`; the host's one-a-second limit ignored the second, and the member, which sends `hello` only on connect, never asked again, so the join it had saved but not sent never reached the host. Test: `test_hello_again` in `tests/lobby/test_lobby_v2.c` | 6.1 |

## Changes after review 3

| Finding | How it was handled | Where |
|---|---|---|
| F1, F4, F17 shape, amounts, fixed levels | `funding_amount`, `fee_per_tx_sat` and `fixed_levels` must equal the values `terms.md` section 4.2 derives; T1-dependent vectors M1 and M3 regenerated | 7.2, 11 |
| F3 restore | Member keys under the 31-bit restore epoch; reason 12 has one meaning, "the proposal lacks my current key for this lobby"; no fresh-start confirmation | 2, 7.2, 7.9, test 52 |
| F5 placement | Record 26 removed: placement is fixed by `signing-round.md` 4.1, value 0, and is never sent | 7.2, 9 |
| F6 names | "Dead" for a funding input spent elsewhere, "Abandoned" for a passed deadline, everywhere | 7.9, test 35 |
| F7 tree digest | Defined, for C7's record | 7.12 |
| F9 lost `start` | `start` is signed, saved by both sides and resent after `hello`; a valid proposal for an answered check stands on its own | 6, 6.9, 7.2 |
| F10 same identifier, other bytes | The case table is keyed on `round_id`; a differing copy is kept as evidence; contribution keys are inside the identifier | 7.1, 7.2 |
| F11 keep-alive | 30 s against a step timeout of at least 60 s (`terms.md` section 3) | 2 |
| F12 key before the lobby | Fresh key index per new connection, bound at `join` | 2 |
| F13 forced writes | Limits on seat changes per seat and per connection; a seat change returning to a saved state is not saved; a global limit on scope-zero `hello` answers | 6.1, 6.3 to 6.6 |
| F14 `round_abort` items | Optional odd records `tier` and `items`; Slice 1 aborts whole rounds only | 7.9 |
| F18 512 limit | One wording, with `safety-rule.md` C8; Slice 1 sends no hashes | 7.2, test 39 |
| F19 stale text | 4.3's discussion of draft 2 removed; 7.2's "provisional" removed; open points 4, 5, 13, 15 closed | 4.3, 7, 13 |
| F20 signer selection | Restated as repeated removal | 6.9 |
| F24 anchors | `tree_anchors` must be 1 | 7.2 |
| F26 resend after reconnect | The member resends saved `round_partial_sigs` after `hello` | 6, 7.10 |
| F28 protocol id | The 4-byte tag stays in Slice 1, stated as a fixed alias of the protocol id | 4.3 |
| Missing tags | A table of every tag, including `nonce-extra` and the new `tree` | 1 |
| Slice 1 values | No distribution transaction (record 44 refused); layer step and states fixed at 144 and 4 (**proposed, owner to confirm**) | 7.2, 9 |

## Changes from contract v2 (`docs/notes/contract-v2.md`, 2026-11-12)

| Item | Change | Where |
|---|---|---|
| 15 networks | `init` names one chain, signet or testnet4; terms checked against the member's own network | 2, 6.2, test 18 |
| 13 member keys | Derivation path proposed (owner to confirm), with a network level and index pairs; a fresh index pair per `CONNECT`, not per TCP connection | 2, open point 3 |
| 7 test traffic | Kind 32767 reserved for test builds | 4.1 |
| 3 reconnect limits | `hello` duplicates, the 20-`hello` limit and status answers counted per link (per member key), not per connection | 6.1, 7.10 |
| Standby seats (lobby engine) | `join` accepted during a ready check or Signing when the host keeps standby seats, up to the target plus those seats | 6.3 |
| Review A of PR 30 | The lobby-state table names standby joins; a seat that joins during a check is not sent that check; creations are a bucket of `target` refilled at one a second (a burst of honest joins passes); a connection is closed after 3 joins refused as invalid or 32 refused for a limit; the creation limit's weakness against throwaway keys recorded | 6, 6.8, open point 11 |
| Confirmation review of PR 30 | The signing engine's Retry names its check (the hand-off's `check_id`); a member takes it only for the check of the start it holds, so a late Retry for an older check never spends the next check's start or answer. A local report (`lobby_handoff.h`), not a message: no wire format changes | 7.2 |
| Review B of PR 30 | Moves that take a seat out (`unready`, `leave`) are never limited; a seat chosen in the running attempt does not join again until the round is resolved; a seat whose `min_members` exceeds the target is left out of the choice; the signing budget's owner is the signing engine once a round is handed over, and a completed creation is never refused | 6, 6.3, 6.9, 6.10 |

Related: `terms.md` (the host terms record carried by `terms_offer`), `signing-round.md` (what the round messages mean), `safety-rule.md` (what a member checks before it contributes), `journal.md` (what is saved before each message is sent).

## Changes, 2026-12-08: channel messages, and invitations and approval (SL2-A5b)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. SAFE lane (the channel messages carry signatures and revocation secrets). **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether new rules go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227), and this pass follows D2B-19's recommendation to edit `spec/`, which governs the code, and to carry each edit into the new set. Source: `docs/SLICE-2-PLAN.md` piece SL2-A5b; `channel.md` open point CN-OP-1; register row 173. The design-2 records of the creation round are DESIGN-2-BUILD S2's (pull request #167) and are not touched here.

| Change | Where | Source |
|---|---|---|
| Channel messages: kinds 1024 to 1052 in the native channel range of `PROTOCOL.md` 10.1, with every record: opening, updates, `commitment_signed` with its partial signature and nonce, `revoke_and_ack`, `channel_reestablish`, `update_refused`, `close_request` | 4.1, 14 | CN-OP-1; `channel.md` 8.2, 9.1, 7.4, 12.1, 13.1 |
| The host's forwarding delta `fwd_delta` and the channel's alias, for invoices | 14.3, 14.4 | `payment.md` PM-2, PM-7 |
| Invitation-only lobbies: a host-signed invitation carried in `join` (record 9), the seat state 8 "waiting for approval", and `join_answer` (36), a signed answer to every join in such a lobby | 4.1, 6, 6.3, 6.11, 9 | Register row 173 ("the joiner must receive a signed answer"); owner decision 10; `terms.md` type 38 |

- `[OPTIONS] Channel messages inside Gazpacho's message type, not as BOLT 2 message types — channel.md D20: "BOLT 2 messages inside Gazpacho's own type"; the designer (1242/1, through channel.md D20) extends BOLT 2's own messages with a factory TLV — options: (a) BOLT 2 types 32 to 136 with TLV extensions; (b) kinds 1024 and up in type 52791, records named after BOLT 2's fields — (b): the range is reserved for exactly this (PROTOCOL.md 10.1), one program sits on both sides, and a node that sees type 52791 and does not know it ignores it, where an unknown even BOLT 2 field fails the connection — revisit when the host's channels must interoperate with another implementation (bLIP-56, section 10).`
- `[UNCLEAR] The member's payment_basepoint — BOLT 2 has every side send one; channel.md 3.1 gives the member none (its output on the host's commitment is the CH-16 key K, not a basepoint) — options: (a) send K as payment_basepoint; (b) no payment_basepoint from the member, K in a record of its own — (b): K is a receive-chain key, not a basepoint, and naming it one would invite a code path that tweaks it — revisit with channel.md's further review round (SL2-A5g, #176).`
- `[OPTIONS] What an invitation is — LOBBY.md: invitations are links and QR codes; local-api.md 15: their form and expiry (open); the designer: the LSP "can invite the clients on that mechanism into a new mechanism" (1143/1) — options: (a) the lobby identifier alone (a capability: unlisted lobbies are reached only with it, 6.1); (b) a host-signed token per invitation, single use, with an expiry; (c) admission by approval only — (b), with (c) as the fallback for a join without a token: a token can be revoked by expiry and counted, an identifier cannot; approval lets a host admit someone it knows without a link — revisit when identities (Nostr keys) are specified.`
- `[OPTIONS] The host's penalty rungs under the Slice 2 profile (fix round 1, review rev178a M-3) — channel.md 10.3a: "Neither side sends or accepts more rungs"; owner decision 3: no multiple pre-signed fee rates — options: (a) one rung on both sides until the owner answers Q2; (b) one rung for the member only, the host free — (a): decision 3 holds under any reading of Q2, and the member (reader) refuses a host ladder it would otherwise co-sign — revisit at the owner's answer to Q2 (register rows 209, 218).`
- Fix round 1 (2026-12-08) also bounds `cltv_expiry` below 500,000,000 and sets `reason`'s minimum to 292 bytes (14.4; review rev178b L5, N2).

## 1. Conventions

- All integers are unsigned and big-endian, as in BOLT 1. `u8`, `u16`, `u32`, `u64` are 1, 2, 4 and 8 bytes.
- `point`: a 33-byte compressed public key. Used for every key that is also a Lightning node key or a MuSig2 participant key (BIP 327 takes 33-byte individual keys).
- `sig`: a 64-byte BIP 340 signature. A `point` signs as its x coordinate (BIP 340 ignores parity).
- `sha256`: 32 bytes. `txid`: 32 bytes in the order they appear inside a spending input (internal order, not the order a block explorer shows).
- `outpoint`: `txid` then `u32` output index. 36 bytes. The index is big-endian here, unlike inside a transaction, so that one rule holds for the whole document.
- `TH(tag, bytes)` is the BIP 340 tagged hash: `SHA256(SHA256(tag) || SHA256(tag) || bytes)`. Every tag starts with `gazpacho/`. A tag is never reused for a second meaning. The tags in use:

| Tag | Over | Defined in |
|---|---|---|
| `gazpacho/msg` | A signed message | 4.3 |
| `gazpacho/part` | The body of a split message | 5 |
| `gazpacho/bind` | Lobby, factory key, contribution key (signed by the contribution key only) | 6.4 |
| `gazpacho/round_id` | The round identifier's preimage | 7.1 |
| `gazpacho/tree` | The tree digest's preimage | 7.12 |
| `gazpacho/nonce` | Round, tier, index, public nonce | 7.3 |
| `gazpacho/nonce-extra` | Round, tier, index: the extra input of the nonce function | `signing-round.md` section 8 |
| `gazpacho/nonceset` | One item's nonces in signer order | 7.5 |
| `gazpacho/held` | The member's final signatures | 7.8 |
| `gazpacho/terms/outer`, `gazpacho/terms/current` | The two terms records | `terms.md` section 6 |
- "Refuse" means: do not act on the message, send a BOLT 1 `warning` (channel_id all zero, a short ASCII reason), and close the connection. This matches BOLT 1, which closes the connection on an unknown even message and on a known message that is too short.
- "Ignore" means: do not act on it, send nothing, keep the connection.

## 2. Connection

| Item | Rule | Why |
|---|---|---|
| Transport | BOLT 8 (Noise XK) over TCP | Decided in `RECORD.md` section 6. XK needs the responder's static key before the handshake, which is exactly a pinned host key |
| Host key | The host's long-term key is its BOLT 8 static key. The member is given `<host point, 66 hex>@<address>:<port>` and refuses a handshake that does not match | One key to pin, check and show. The same key signs the terms (`terms.md`) and every host message, so the key the member connected to is the key that bound itself to the terms |
| Member key | A BOLT 8 static key derived from the member's seed, its current restore epoch (31 bits; 0 for the original installation, `safety-rule.md` R2) and a key index (`journal.md` section 8), at `m / 254315617' / net' / 0' / epoch' / index'`, every step hardened, `net` 1 for testnet4 and 2 for signet (so one seed's keys differ between networks); the factory key is at `index + 1`, so indexes are **allocated in pairs** (i, i + 1) and `key_index` records i + 1; the host's long-term key is at `m / 254315617' / net' / 1' / k'`, k the first valid of 0, 1, 2, …. 254315617 is `SHA256("gazpacho keys")[0..4]` with the top bit cleared; every invalid-child case is in `docs/notes/contract-v2.md` section 13 (**proposed, owner to confirm**). **Which index:** a connection for a lobby where the member has a seat uses that seat's key; any other connection the member asks for (each `CONNECT`, contract v2 section 3) gets a fresh index pair, saved (with the guard) before the handshake; the program's automatic reconnects under one standing `CONNECT` reuse its key. If the member joins a lobby on a fresh key, that key becomes the lobby's key (`signing-round.md` section 2). It is also the member's **contribution key** | Identity is new per lobby by default (`LOBBY.md`). Deriving it means a restarted member reconnects with the same key and finds its seat. A restored member derives under a new epoch, so it has no old seat: it joins again |
| First message | BOLT 1 `init`. `networks` must contain exactly one chain hash, that of the network this party was set up for: **signet or testnet4**. A party whose peer names another chain, several, or none closes the connection. The chain hash is BOLT 0's, the hash of the network's block 0 | Slices refuse to start on mainnet (`SLICES.md` rule 3). A party runs one network per data folder, so it lists one. Slice 1 runs on either test network (`docs/notes/contract-v2.md` section 15) |
| Feature bit | The factory messages need none: a member that sends them to a node that does not speak them is simply ignored, because the message type is odd. A build that includes discovery (`discovery.md` design C, the demo wallet) sets `factory_capable`, candidate bit 449, in `init` (`discovery.md` 3); a build without discovery sets nothing. Bit 271 of bLIP-56 is set only by builds that offer the adapter of section 10 | Slice 1 needs no negotiation. The adapter, when offered, uses bLIP-56's bit (bLIP 2: bits 0 to 255 are kept for BOLTs) |
| Keep-alive | BOLT 1 `ping`/`pong`, a `ping` every 15 seconds of silence. A side that gets no `pong` within 30 seconds closes the connection | BOLT 1 allows closing. The shortest step timeout a host may set is 60 s (`terms.md` section 3), twice this, so a dead connection is noticed and replaced within one step (review 3, F11) |
| Size | A Lightning message is at most 65,535 bytes, its 2-byte type included (BOLT 1 and BOLT 8) | Hence section 5 |

BOLT 8 delivers messages in order and without loss while a connection lasts. Every duplicate this document deals with therefore comes from a reconnect or a restart, never from the transport.

## 3. The custom message type

All factory messages use one Lightning message type: **52791** (0xce37).

- Derivation: the first two bytes of `SHA256("gazpacho factory message")` are 0x4e37; OR-ing with 0x8001 puts the value in the custom range (32,768 to 65,535) and makes it odd. BOLT 1 says a custom type should be picked at random to avoid collisions; this is a reproducible random pick. `tools/spec-vectors.py` prints it.
- Odd, so a node that does not know it ignores it (BOLT 1: "MUST ignore the received message") instead of closing the connection. A Gazpacho connection stays an ordinary Lightning connection.
- Checked on 2026-11-11 against the bLIP 2 registry of custom types: not assigned (37913 belongs to bLIP 50, 63497 to 65535 to bLIP 17). Not checked against unregistered experiments **(open)**.
- For peers that speak bLIP-56, the same messages can travel inside its `factory_piggyback` instead (section 10). Slice 1 does not use that.
- The watchtower's messages are **not** factory messages: they use a type of their own, **47999** (0xbb7f), derived the same way from `SHA256("gazpacho tower message")`, with their own envelope, kinds and records (`watchtower.md` 3.4). Their parts follow section 5's rules, except that members send parts too (a state blob can exceed 65,535 bytes). Built on tentative owner decisions (2026-12-07).

## 4. The envelope

The payload of a type-52791 message:

| Offset | Field | Size | Rule |
|---|---|---|---|
| 0 | `protocol` | 4 | The bytes `67 7a 66 01` ("gzf" and 1). Anything else: ignore, and send a `warning` once per connection |
| 4 | `kind` | `u16` | Section 4.1 |
| 6 | `scope` | 32 | The lobby identifier: the outer terms digest (`terms.md` section 6). All zero only in `hello` and in the discovery kinds 128 to 159 (`discovery.md`), which belong to no lobby |
| 38 | `records` | rest | A BOLT 1 TLV stream (section 4.2) |

Sizes: the envelope is at most 65,533 bytes (65,535 less the 2-byte type), so `records` is at most **65,495 bytes**.

Why a `protocol` field when Lightning uses no version numbers: it is not a version that is negotiated. Changes are made the Lightning way, with odd and even kinds and records. The four bytes exist so that another application that happened to pick type 52791 is told apart from us with certainty 1 in 2^32, and so that a future format that cannot be expressed with the odd/even rule gets a clean refusal (`67 7a 66 02`) instead of a misparse.

### 4.1 Kinds, and the odd/even rule

`kind` follows BOLT 1's rule for message types. **Even: the receiver must understand it.** An unknown even kind is refused. **Odd: optional.** An unknown odd kind is ignored. Every kind slice 1 depends on is even.

| Kind | Name | From → to | Section | Slice 1 |
|---|---|---|---|---|
| 2 | `part` | either | 5 | Host → member only |
| 16 | `hello` | member → host | 6.1 | Yes |
| 18 | `terms_offer` | host → member | 6.2 | Yes |
| 20 | `join` | member → host | 6.3 | Yes |
| 22 | `ready` | member → host | 6.4 | Yes |
| 24 | `unready` | member → host | 6.5 | Yes |
| 26 | `leave` | member → host | 6.6 | Yes |
| 28 | `lobby_status` | host → member | 6.7 | Yes |
| 30 | `ready_check` | host → member | 6.8 | Yes |
| 32 | `start` | host → member | 6.9 | Yes |
| 34 | `cancel` | host → member | 6.10 | Yes |
| 36 | `join_answer` | host → member | 6.11 | No (Slice 2: invitation-only lobbies) |
| 64 | `round_propose` | host → member | 7.2 | Yes |
| 66 | `round_nonces` | member → host | 7.3 | Yes |
| 68 | `round_all_nonces` | host → member | 7.4 | Yes |
| 70 | `round_partial_sigs` | member → host | 7.5 | Yes |
| 72 | `round_tier_result` | host → member | 7.6 | Yes |
| 74 | `round_complete` | host → member | 7.7 | Yes |
| 76 | `round_ack` | member → host | 7.8 | Yes |
| 78 | `round_abort` | either | 7.9 | Yes |
| 80 | `round_status_request` | member → host | 7.10 | Yes |
| 81 | `factory_funded` | host → member | 7.11 | Optional hint |
| 257 | `force_notice` | host → member | 15.1 | Optional hint (design 2) |
| 518 | `close_check` | host → member | `close.md` 6.1 | No (the cooperative close, 2026-12-09) |
| 520 | `close_answer` | member → host | `close.md` 6.2 | No |
| 522 | `close_cancel` | host → member | `close.md` 6.6 | No |
| 1024 to 1052, even | the channel messages | as 14.1 | 14 | No (Slice 2) |
| 32767 | `test` | either | below | Test builds only |

Kinds 128 to 159 are reserved for discovery and defined in `discovery.md`; they always carry an all-zero `scope`. **Discovery is never worth a disconnect:** for kinds 128 to 159 every case this document would "refuse" (a nonzero `scope`, malformed records, an unknown even record, the wrong direction) is **ignored** instead, and `discovery.md` 8.7 says what else a receiver may do. This overrides sections 1, 4.2 and 4.1's direction rule for those kinds only.

Numbering: lobby kinds from 16, round kinds from 64, discovery kinds from 128, so each group has room for more than twenty additions without interleaving. 0 is never used, so an all-zero envelope is invalid.

A kind sent in the wrong direction (for example `ready` from the host) is refused, except a discovery kind, which is ignored (above).

**Kind 32767, `test`**, is reserved for test traffic (the core's placeholder node and the program's multi-process tests; `docs/notes/contract-v2.md` section 7): `scope` all zero, any valid record stream, either direction, never split. A release build never sends it and, since it is odd, ignores it like any unknown kind; only a build made with the test kinds delivers it.

### 4.2 Records

`records` is a BOLT 1 TLV stream, read with BOLT 1's rules:

- `type` and `length` are BigSize and must be minimally encoded; otherwise refuse.
- Types strictly increase; a repeat or a decrease is refused.
- A `length` past the end of the stream is refused.
- **An unknown even type is refused. An unknown odd type is skipped.**

Gazpacho adds:

- **Every field is a record.** There are no fixed fields after the envelope header, so the odd/even rule applies to every field.
- Every record listed as **required** for a message must be present; a missing one is refused.
- A record's value has the exact size given in its table, or, for a list, a whole number of entries between the stated bounds. Anything else is refused.
- **Record type 240 is the signature**, when a message has one. It must be the last record. Nothing may follow it, even odd records; a message with records after 240 is refused. 240 is the start of BOLT 12's signature range, so the number is familiar; Gazpacho uses one signature only.
- Odd record types 1 to 239 are free for optional extensions. They are covered by the signature.

### 4.3 Signatures on messages

For a signed message, the signer signs

```
msg_hash = TH("gazpacho/msg", protocol || kind || scope || every record byte before record 240)
```

as a BIP 340 message of 32 bytes, and puts the 64-byte signature in record 240. `kind` and `scope` are inside the hash, so a signed `ready` can never be replayed as another kind or into another lobby.

Which key signs:

| Sender | Key |
|---|---|
| Host | The host's long-term key (= its BOLT 8 key). Also the host's contribution key: it signs the host's own nonces (section 7.4). It is never a factory key |
| Member | The member's contribution key (= its BOLT 8 key for this lobby) |
| Factory key | Within the protocol, signs group-signature items only (`signing-round.md`). It signs no protocol message and no binding (BD, 6.4). Outputs the import still pays to it are outside this rule (`signing-round.md` section 2) |

The contribution key signs the binding statement under the tag `gazpacho/bind` (6.4), which keeps it apart from every other signed message and from every transaction digest. Draft 2 also had the factory key sign it; BD removed that (`signing-round.md` section 2).

**The 4-byte tag is a fixed alias of the protocol identifier.** `protocol` (`67 7a 66 01`) stands for exactly one protocol and major version, the one section 10.3 names `factory_protocol_id`; the mapping is one to one (section 10.2). It is **not a security parameter**: domain separation comes from the tags of `TH`, and a short field in a preimage gives a forger nothing. Slice 1 signs the 4-byte tag, here and in the round identifier (7.1). Signing the 32-byte `factory_protocol_id` instead is deferred: it will be done in one change together with renaming every `gazpacho/…` tag to the agreed namespace, with new vectors, once the shared tag namespace is agreed with SuperScalar (review 3, F28). The protocol id itself is decided (owner, 2026-11-12; 10.3). Until the rename, nothing about the protocol name enters any signature.

## 5. Splitting a large message

A message whose `records` would exceed 65,495 bytes is sent as **parts**. Splitting is done below the meaning of the message: the receiver puts the parts back together and then reads the result exactly as if it had arrived whole, signature included.

The whole message is the triple (`kind`, `scope`, `body`), where `body` is the TLV stream it would have carried.

`part` (kind 2) records, all required:

| Type | Field | Size | Meaning |
|---|---|---|---|
| 2 | `transfer_id` | 32 | `TH("gazpacho/part", u16 inner_kind || body)` |
| 4 | `inner_kind` | `u16` | The kind of the whole message. Must not be 2 |
| 6 | `total_len` | `u32` | Length of `body` |
| 8 | `index` | `u16` | 0 to `count` − 1 |
| 10 | `count` | `u16` | ceil(`total_len` / 65,000), at least 2 |
| 12 | `data` | 1 to 65,000 | Bytes `index` × 65,000 up to (`index` + 1) × 65,000 of `body`, or to its end |

The part's `scope` equals the whole message's `scope`.

**Why 65,000.** A part's records other than `data` take 56 bytes (34 + 4 + 6 + 4 + 4, plus 4 bytes of type and BigSize length for `data`). 65,495 − 56 = 65,439 bytes are free; 65,000 is a round figure that leaves 439 bytes for future odd records. Requiring every part but the last to be full makes `count` a function of `total_len`, so it can be checked.

**Bounds.**

| Bound | Value | Why |
|---|---|---|
| Largest whole message, host → member | 1,048,576 bytes (1 MiB), so `count` ≤ 17 | The largest slice 1 messages are `round_propose` (130 bytes per participant plus node hashes and the funding transaction: under 400 KB at 1,001 participants, section 7.2) and `round_all_nonces` (130 bytes per signer per item; `signing-round.md` estimates 130 KB per member at 512 members, so about 260 KB at 1,000). 1 MiB is about two and a half times the larger, at the 1,000-member size that has been built |
| Largest whole message, member → host | 65,495 bytes: **members send no parts in slice 1** | A member's largest message is `round_nonces`: 134 bytes per item, at most 256 items, 34,304 bytes. A host refuses a `part` from a member. Evidence in `round_abort` will need parts later **(open)** |
| Transfers in progress | One per direction per connection | The sender sends every part of one transfer before it starts the next. Other messages may come between parts |
| Reassembly memory | At most 1 MiB per connection, freed when the transfer completes, fails or the connection drops | Follows from the two bounds above |

**Receiving.**

1. A part with `count` or `total_len` outside the bounds, `count` not equal to ceil(`total_len` / 65,000), `index` ≥ `count`, or `data` of the wrong length for its index: refuse.
2. The first part seen opens the transfer. It need not be index 0.
3. A part with the transfer's `transfer_id` and an index already held: if `data` is byte-for-byte the same, ignore it; if not, refuse.
4. A part with another `transfer_id` while a transfer is open: drop the open transfer (the sender restarted it) and open the new one.
5. When every index is held: check that the joined length is `total_len` and that `TH("gazpacho/part", inner_kind || body)` equals `transfer_id`. On a mismatch, refuse. Otherwise handle (`inner_kind`, `scope`, `body`) as one message.
6. Parts are never saved. A transfer left incomplete when the connection drops is gone; the sender sends the whole message again after reconnecting.

`transfer_id` gives integrity for the joined bytes and a name for the transfer. It is not authentication: the message inside carries its own signature, or the signatures of what it carries.

A message that fits in one envelope is never split.

## 6. Lobby messages

### Seats and reconnects

- A member's **seat** in a lobby is named by its contribution key, which is its BOLT 8 key for that lobby. A member that reconnects with the same key finds the same seat.
- Lobby messages state a **state**, not a change: "I am ready for version 3", "I have left". Receiving one twice changes nothing. This is how every lobby message survives a reconnect or a restart, as `ENGINEERING-CHECKLIST.md` item 16 requires.
- After every (re)connect the member sends `hello` with the lobby's scope, and the host answers with the full current state (`terms_offer`, `lobby_status`, and, while the lobby is Signing and the seat was chosen, the saved signed `start`). Nothing in the lobby relies on a message from an earlier connection having arrived.
- A member with an unresolved round also, after `hello`: resends its saved `round_partial_sigs` bytes if it has sent partial signatures and lacks the result (rule S3; review 3, F26), then sends `round_status_request` (7.10).
- **Limits on state changes** (review 3, F13; first guesses, open point 11). The host saves a seat change only when the seat's state actually changes; a message that returns a seat to the state it already has saved (a duplicate `ready` for the same version, `unready` when Joined) is answered and not saved. Per seat, at most 10 saved changes in any 10 minutes; past that the host ignores the seat's moves into Ready and may remove it (state 6). A move that takes the seat out (`unready`, `leave`) is never limited: it is always applied, so a seat that withdrew is never chosen and a chosen seat's `leave` always reaches the signing round. Per connection, at most one `join`; per lobby, at most 4 × `target` seats ever created, and at most one creation per second on average: a bucket of `target` creations, refilled at one a second, so that a burst of honest joins passes. A `leave` then `join` with the same key counts against both. A connection whose `join`s are refused 3 times as invalid, or 32 times for a limit, is closed; the host checks the cheap conditions (lobby state, seats taken, one `join` per connection, the creation limits) before it verifies any signature.

Lobby states (host side; shown to members in `lobby_status`):

| Value | State | Joins | Values may change |
|---|---|---|---|
| 0 | Unknown (no such lobby) | | |
| 1 | Open | Yes | Until the first ready check |
| 2 | Ready check | Standby seats only (6.3) | No |
| 3 | Signing | Standby seats only (6.3) | No |
| 4 | Funding | No | No |
| 5 | Active | No | No |
| 6 | Cancelled | No | No |
| 7 | Failed | No | No |

After a ready check that does not lead to a start, the lobby returns to Open. Its values stay frozen (`terms.md` section 8).

Seat states, as the host reports them to the seat's owner:

| Value | State |
|---|---|
| 0 | None (this key has no seat) |
| 1 | Joined, not ready |
| 2 | Ready (for the latest version) |
| 3 | Chosen to sign |
| 4 | Not chosen in this start |
| 5 | Left |
| 6 | Removed by the host |
| 7 | Refused |
| 8 | Waiting for the host's approval (invitation-only lobbies, 6.3; Slice 2) |

### 6.1 `hello` (16), member → host

Sent first after `init`, and after every reconnect.

| Type | Field | Size | Required |
|---|---|---|---|
| — | none | | |

- `scope` all zero: the host answers with one `terms_offer` for each **listed** lobby it has open, at most 4 (the same cap as a host's live listings in `discovery.md`). An unlisted lobby is never named in this answer; a member reaches it only with its identifier, from an invitation. A slice 1 host has one. Finding lobbies without connecting first is specified in `discovery.md` (beacons, store nodes, the pool request, the Nostr annex); this answer serves a member already connected to the host.
- `scope` a lobby identifier: the host answers with that lobby's `terms_offer`, then `lobby_status` for this key's seat. For an unknown lobby, `lobby_status` with lobby state 0 alone.
- Duplicates: answered again, at most once per second **per link (per member key)**, counted across that key's connections, so reconnecting does not reset the limit; more are ignored. A member key that sends more than 20 ignored `hello`s within 10 minutes, across its connections, has its connection closed. One `hello` per connection is normal; the limits stop a peer from making the host send terms in a loop. **A `hello` with no answer is sent again**: a member whose `hello` gets no message of that lobby on that connection within 1.5 s sends it again, every 1.5 s, at most 5 times on that connection; the count starts again on each new connection. A reconnect within a second of the last answered `hello`, as after a restart in process, falls inside the limit above and is ignored; without the second `hello` the member would wait for an answer that never comes, and a join it saved but never sent would never reach the host. Answers to scope-zero `hello`s are also limited across all connections to 4 per second (review 3, F13: up to 16 offers of about 5 KB each per small request).

### 6.2 `terms_offer` (18), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `outer` | 1 to 4,096 | Yes. The outer rules record (`terms.md` section 3) |
| 4 | `outer_sig` | 64 | Yes |
| 6 | `current` | 1 to 1,024 | Yes. The current values record (`terms.md` section 5) |
| 8 | `current_sig` | 64 | Yes |

Unsigned as a message: each record carries its own signature, made over its digest (`terms.md` section 6), so it can be shown to anyone later.

Valid when: `TH("gazpacho/terms/outer", outer)` equals `scope`; both records decode under `terms.md`'s rules; both signatures verify under the record's `host_key`; that key equals the pinned BOLT 8 key; the chain is the member's own network.

When sent: in answer to `hello`, and to every connected seat whenever the host signs a new current version.

Receiver:

| Case | Action |
|---|---|
| A new lobby | Show it; compare it with the member's conditions (`terms.md` section 9) |
| Same version, same bytes | Duplicate: ignore |
| Higher version, lobby not frozen | Accept. If the member is ready and the new values fail its conditions, send `unready` |
| Lower version than one already accepted | Out of order or replayed: ignore |
| Same version, different bytes, both validly signed | The host signed two values under one version. Keep both as evidence, send `leave`, record it in the history |
| Any new version after the lobby froze | The host broke the freeze. Keep it as evidence, send `leave`, record it |
| Invalid | Refuse |

### 6.3 `join` (20), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 7 | `display_name` | 1 to 32 bytes UTF-8 | No. Not used in slice 1; the host drops it if names are switched off |
| 9 | `invitation` | 88 | No. An invitation to this lobby (6.11): `invite_id` (16), `expires_at` (`u64`, Unix seconds), the host's signature (64). Slice 2 |
| 10 | `host_reserve` | `u64` | Present exactly when the member's `require_host_reserve` is on (`terms.md` 4.2a, 9): the reserve the member will impose on the host, C_leaf at its `planning_feerate` when it sends this `join`, at most ⌊`channel_sat` / 2⌋. Saved with the seat; repeated as `accept_channel` record 34 (14.2). Even: a host that predates it refuses the `join`, and nothing is signed (OD-16 (b), 2026-12-13) |

Records 2, 4 and 6 (draft 2's `factory_key`, `bind_by_factory`, `bind_by_contribution`) are **retired** (BD, 2026-11-17). A `join` that carries any of them is refused: they are even, and this draft does not know them. They are never reused for another meaning. The factory key and the contribution key's binding signature now travel in the seat's first `ready` (6.4). Nothing is signed at `join`: the seat is named by the BOLT 8 key of the connection, whose possession the handshake proved to the host. The member's wallet derives no factory key and needs no seed to join (`docs/notes/composite-node.md` 12.2, AT_JOIN: the money key is unlocked only at Ready).

Requirements (MUST, MUST NOT, SHOULD and MAY as in BOLT 0; the writer sends, the reader receives):

The writer (member):
- MUST NOT put records 2, 4 or 6 in a `join`.
- MUST NOT derive its factory key, or ask for the seed, to send a `join`.
- With `require_host_reserve` on, MUST put record 10, computed and saved with the seat before sending, and MUST NOT send a `join` whose record 10 would exceed ⌊`channel_sat` / 2⌋ (the lobby does not fit, `terms.md` 9).

The reader (host):
- MUST refuse a `join` (seat state 7) whose contribution key (the connection's BOLT 8 key) is the host's long-term key, or is a factory key or contribution key of **any seat this lobby has ever had**, other than a seat with this same contribution key (rule BD1 in 6.4).
- MUST accept a `join` only when the lobby is Open, or, for a host that keeps **standby seats**, in a ready check or Signing; only when seats taken are fewer than the target plus the host's standby seats; and not for a seat chosen in the running attempt (a chosen seat keeps the keys it was chosen with until the round is resolved, also after its `leave`). A standby seat joined during a check or an attempt can fill a gap in the next attempt (owner decision 10, `LOBBY.md` "standbys"); without standby seats a join is accepted only while Open. From Funding on, no join is accepted.
- **In an invitation-only lobby** (terms type 38 = 1, `terms.md` 3; Slice 2, SL2-A5b): MUST accept a `join` into state Joined only with a valid `invitation` record (6.11) that is unexpired at the host's clock and not used by another seat of this lobby, and MUST then save the `invite_id` as used in the seat's batch. The host checks, in this order, and refuses at the first failure with seat state 7 and the reason given, creating no seat and saving nothing (piece invite1, 2026-12-23): record 9 absent, 16; not exactly 88 bytes, 23; an `invite_id` this lobby never issued and saved (6.11), 22 if another lobby of this host issued these 88 bytes, otherwise 21; `expires_at` or the signature other than the saved ones, 21; for a seat that was already seated with another invitation, 21 (a seat keeps its first invitation for the lobby's life, also after a `leave`); spent by another seat, 18; the host's clock at or after `expires_at`, 17; the signature does not verify under the lobby's host key, 21. Only the last step verifies a signature. Each such refusal counts as an invalid join (the third on one connection closes it). A `join` in a lobby that is not invitation-only never reads record 9, whatever its length. A `join` without one, or with one that fails, is put in state 8 (waiting for approval) if the host takes join requests for this lobby (`local-api.md` 15, `requests`), otherwise refused (state 7, reason 16 "invitation needed"). Every such `join` is answered with `join_answer` as well as `lobby_status`. A seat in state 8 has no seat in the lobby's counts, is never asked to be ready, and moves to Joined (approved) or 7 (refused) only by the host's decision, each sent as a new `join_answer`.
- MUST refuse a `join` whose record 10 is above ⌊`channel_sat` / 2⌋ (seat state 7, reason 20), creating no seat; MUST otherwise accept a `join` on that record's ground, save its value with the seat, and route that member by it (`terms.md` 4.2a). It MUST NOT refuse, remove or deprioritise a seat for a value within the bound.
- MUST create the seat in state Joined with **no factory key**, save it before it answers (within the limits of "Seats and reconnects"), and send `lobby_status`. If the join is invalid it sends `lobby_status` with seat state 7 and a reason, and keeps the connection.

Duplicates: a `join` from a contribution key that already has a seat changes nothing and is answered with `lobby_status`. A member that wants a new factory key needs a new seat: it leaves, and joins on a new connection with a fresh key pair (`signing-round.md` section 2). The same contribution key always comes back with the same factory key (rule BD1).

### 6.4 `ready` (22), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `outer_digest` | 32 | Yes. Must equal `scope` |
| 4 | `current_version` | `u32` | Yes |
| 6 | `current_digest` | 32 | Yes |
| 8 | `check_id` | 32 | Only in answer to a `ready_check`, then required |
| 11 | `min_members` | `u16` | No. The member's own smallest acceptable number of members, host not counted |
| 12 | `factory_key` | 33 | Yes. The member's MuSig2 key for this factory (`point`) |
| 14 | `bind_by_contribution` | 64 | Yes. By the contribution key over `binding = TH("gazpacho/bind", scope || factory_key || contribution_key)`, the contribution key as a 33-byte `point`. The same hash and the same signature as draft 2's record 6 of `join` |
| 64 | `payout_script` | 34 | Sent exactly when the lobby's outer terms carry `tree_design` = 2 (`terms.md` 3, type 40; SL2-B9 spec pass, 2026-12-12); otherwise absent. A host refuses a `ready` in a design-2 lobby without it, and one in an INTERIM lobby with it (`lobby_status` reason 5, the seat keeps its state); a host that does not know it refuses it, as an unknown even record. Exactly `OP_1 0x20 <32 bytes>`: the BIP 86 output key at the lobby's payout index (`exit.md` 3.4). Even |
| 240 | `sig` | 64 | Yes. Contribution key |

The member names both digests (owner decision 1): the outer rules it accepted and the exact values it is ready for. Its signature lets the host, and anyone the host shows it to, see what this seat agreed to.

**The binding is one way** (BD, 2026-11-17; `docs/notes/k1-join-binding-check.md`). The seat's contribution key vouches for its factory key; the factory key signs no binding and no protocol message. Within the protocol it signs only the group-signature items of `signing-round.md`. Outputs the import still pays to it (`signing-round.md` section 2) are outside this rule until `exit.md` 3.4 (payout scripts) and `channel.md` (penalty destination) remove them. Record 14 is a separate signature, not only the envelope's record 240, so that `round_propose` can carry 64 bytes per participant and a third party can check it without the whole `ready` (7.2).

`min_members` is odd: a host that ignores it loses nothing safety-wise, because the member's app checks the real member count at signing and refuses there. A slice 1 host honours it when it chooses the signers (`LOBBY.md`: "each member's own minimum is respected").

Requirements:

The writer (member):
- **BD2. Epoch and index.** At the seat's first `ready` the member MUST derive the factory key at the seat's saved key index plus one (the pair's second key, section 2 "Member key"), under the **restore epoch saved with the seat** (`journal.md` record `slot_opened`). If the saved epoch is not the node's current epoch (`key_epoch`), the seat is stale: the member MUST NOT send `ready` for it and MUST NOT derive a key under the saved epoch (`safety-rule.md` R3, C12); it MUST NOT connect, sign or send anything for that seat, `leave` included. It tells the user that the seat was lost, and may join the lobby again with a fresh key pair of the current epoch once no attempt of the old seat is followed any more (`safety-rule.md` C7 "Closed seat", `exit.md` 3.4); until then the join is refused (`closed_seat_followed`, `local-api.md`). The host sees a seat that never readies.
- **BD2, at a restart (this wallet).** The start knows the journal's final epoch before it loads anything, and whether the journal was restored. While it loads, the signing engine is given no member key except of that final epoch, and none at all for a restored journal (its restore batch draws a new epoch before anything else resumes); after it loads, none except of the current epoch. A member seat of another epoch, or any member seat of a restored journal, is left out when its `slot_opened` is loaded, before anything is derived for it, not even its contribution public key, at the first start after the restore and at every later one. Its rounds are dropped from the signing engine before that resumes: an Active or Unfinished one becomes Abandoned (`signing-round.md` section 7, "Names"), saved as `round_ended` (abandoned, reason 12), so that no later start resumes it; a Complete one stays Complete for its funding deadline. While any of those rounds is followed (an Abandoned one until it is Dead, input 0's spender buried; a Complete one until it is resolved), a join of the lobby is refused at once with `closed_seat_followed` and the old seat stays left out. Once none is, joining the lobby again makes a new seat of the current epoch, which closes the old one.
- **BD3. Save before sending.** The member MUST save the factory public key with the seat (record `seat_key`, `journal.md` section 9) together with its `bind_by_contribution` in the same batch as, or before, the `ready_sent` record of its first `ready`, and MUST NOT send that `ready` until the batch is confirmed. The record is never replaced.
- **BD5a. Compare at every derivation.** Whenever the member derives the seat's factory key again (at a later `ready` under AT_JOIN, or at signing), it MUST compare it with `seat_key`. On a difference at a `ready`, it MUST NOT send that `ready`, MUST keep `seat_key` unchanged, and tells the user that the passphrase differs from the one used at the seat's first `ready`. In this wallet the passphrase only unlocks the sealed storage (`storage-encryption` 4): a wrong one fails the unlock and never derives another factory key, so at a `ready` the difference cannot arise and the rule is a check, kept as defence in depth. Later `ready`s derive nothing (they send `seat_key`'s bytes); the compare that matters is the one at signing (BD5).
- Every later `ready` of the seat MUST carry the saved factory key and the saved `bind_by_contribution` (`seat_key` fields 4 and 10), byte for byte. Neither the seed nor the factory secret is needed for it.
- MUST sign record 14 with the contribution key over the `binding` above, and record 240 as section 4.3 says.

The reader (host):
- MUST verify record 14 under the connection's contribution key and record 240 as section 4.3 says, and MUST check that `factory_key` is a valid point.
- **BD1. One pair per lobby, for good.** For the whole life of the lobby, including seats that left or were removed, the host MUST keep every (contribution key, factory key) pair it accepted, and MUST refuse a `ready` whose factory key is (answered with `lobby_status` reason 5, invalid; the seat keeps its state): different from the factory key this seat already has; the host's own factory key or long-term key; the seat's own contribution key; or a factory key or contribution key of any other seat, past or present. So a contribution key is bound to at most one factory key, and a factory key to at most one contribution key, in each lobby. The host MUST NOT delete a seat record while its lobby exists (the 4 × `target` limit on seats ever created bounds them).
- **The first `ready` fixes the seat's factory key.** The host saves it with the seat before it answers. A later `ready` with another factory key is refused (answered with `lobby_status` reason 5, invalid, section 7.9's codes; the seat keeps its state) and changes nothing. A later `ready` whose `bind_by_contribution` differs in bytes but verifies over the same `binding` is accepted, and the host keeps the first one it saved. A writer MUST still send the saved bytes.
- **Payout scripts.** The host refuses a `ready` whose `payout_script` (record 64) equals one another seat of the lobby already sent (first come), answering `lobby_status` reason 130 (the seat keeps its state), and keeps a seat's script fixed from its first **accepted** `ready`. On reason 130 the member retires that index and readies again with a fresh one, or, when only this host has seen the script, leaves and avoids the host (`exit.md` 3.4); the refused script never binds the seat. A member that finds two equal scripts in record 64 of a proposal refuses with reason 130, the fault the host's, and retires its own index if one of the two is its own.
- **BD6. No factory key, never chosen.** A seat that has no factory key (one that has only joined) is never counted Ready, never sent a `start`, and never placed in a participant list. In this draft that follows from the rules above, because a seat becomes Ready only by a valid `ready`; it is stated so that an implementation never relies on a default. This holds for standby seats and understudies too.

Valid when: the seat is Joined or Ready; `current_version` and `current_digest` are the host's latest (after a freeze, the frozen ones); both signatures verify; rule BD1 holds.

Rationale. The check in `docs/notes/k1-join-binding-check.md` found that the factory key's half of draft 2's two-way binding protected nothing the other rules do not: BIP 327 key aggregation needs no proof of possession; Lightning itself binds a `funding_pubkey` only through the authenticated connection (BOLT 2, simple taproot channels) and asks a funding key to sign only for gossip (BOLT 7); and every fault of `signing-round.md` section 9 is proven by the accused's contribution-key signatures. What draft 2 gained from the factory key's signature (no seat can claim another's factory key) is kept by BD1, by the duplicate rules and by the member's own check in `safety-rule.md` C7, which refuses any list without its own pair exactly once. What it cost was the seed at Join, which broke AT_JOIN. BD2 stops a factory key of the current epoch from being bound to a contribution key of an older one. BD3 lets the wallet notice, at signing, a factory key derived with a mistyped passphrase (`signing-round.md` section 2) before it sends a nonce, instead of being blamed for partial signatures it could never make.

Host:

| Case | Action |
|---|---|
| Names the latest values | Seat becomes Ready (saved). Answer `lobby_status` |
| Names an older version | A race with a new `terms_offer`. Seat stays or becomes Joined. Answer `lobby_status`, which carries the latest version |
| Carries a `check_id` that is the open check's | Recorded as this seat's answer to the check |
| Carries another `check_id` | Late or stale: treated as a `ready` without `check_id` |
| Duplicate | No change; answer `lobby_status` |

### 6.5 `unready` (24), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 1 | `reason` | `u16` | No. 1 conditions no longer met, 2 user's choice, 3 locked: the member's app may not sign now (its signing gate is closed, `docs/notes/composite-node.md` 12.2), 4 watch budget: the member takes part in no further attempt of this lobby until every attempt it signed is Dead (`safety-rule.md` C7) |

Valid while the seat exists and no round is under way for it. Host: seat becomes Joined; answer `lobby_status`. Duplicate: no change.

A member whose signing gate is closed is not Ready: it sends `unready` with reason 3 at once when the gate closes (unless a check it answered is still in flight, which runs to its end), again when a `ready_check` arrives, and after a restart. So a host never runs a check that locked seats would make fail. Neither that `unready` nor the `ready` that follows it counts against the limit on state changes, once per check window; a further pair in the same window counts as usual. A seat past the limit is ignored when it readies, never removed for it.

During a ready check, an `unready` withdraws the seat from that check. Once the member has received `round_propose`, `unready` is ignored; it uses `round_abort` instead.

### 6.6 `leave` (26), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 1 | `reason` | `u16` | No. 1 conditions, 2 user, 3 host fault seen |

Host: seat becomes Left (saved); answer `lobby_status`. A later `join` from the same key while the lobby is Open creates the seat again. Duplicate: no change.

A member in a round sends `round_abort` before `leave`. A member also sends `leave` (reason 1) when it stops following the lobby under `safety-rule.md` C7's watch budget; no attempt of that lobby is then in progress for it, and it takes no further part under that seat (a later `join` is a new seat with a new key pair, 6.4). No new message or reason value is needed: `leave` is never limited and always applied (section 6, "Limits on state changes"). A member that has sent partial signatures may still leave the lobby (the person may always leave, `local-api.md`): `leave` closes its seat, so it takes part in no further attempt, and a creation it signed whose funding is buried later is funded, not live (`safety-rule.md` section 2, C11). Its rounds stay as `signing-round.md` section 7 says: nothing moves them to Aborted, and they stay followed within the watch budget until resolved.

### 6.7 `lobby_status` (28), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `lobby_state` | `u8` | Yes. Table above |
| 4 | `seat_state` | `u8` | Yes. Table above, for the receiving connection's key |
| 6 | `current_version` | `u32` | Yes. Latest, or frozen |
| 8 | `joined` | `u16` | Yes. Seats in Joined or Ready |
| 10 | `ready` | `u16` | Yes. Seats in Ready |
| 13 | `reason` | `u16` | No. Why a seat was refused or removed, or why the lobby ended (section 7.9's codes) |

Unsigned. It tells the member where it stands; nothing that touches money depends on it.

Sent: in answer to `hello`, `join`, `ready`, `unready`, `leave`; to every seat when a count or the lobby state changes, at most once per second per seat (counts change often in a busy lobby; one a second is enough for a screen).

Receiver: the newest wins. BOLT 8 keeps order inside a connection; after a reconnect the first status follows the new `hello`, so an older one cannot arrive later. A `current_version` higher than the member's accepted version makes the member send `hello` to fetch the terms.

Even though unsigned, it is kind 28 (even): a member that cannot read its seat state cannot take part.

### 6.8 `ready_check` (30), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes. Fresh random bytes from the host |
| 4 | `current_version` | `u32` | Yes |
| 6 | `current_digest` | 32 | Yes |
| 8 | `answer_within_ms` | `u32` | Yes. Must equal the terms' ready window |
| 240 | `sig` | 64 | Yes. Host's long-term key |

**This message freezes the current values** (`terms.md` section 8). The host saves the freeze before it sends the first `ready_check` of a lobby. Signed so the member holds the host's own statement of what was frozen.

Sent when the start rule is met: to every seat in Joined or Ready. A seat that joins during the check (a standby seat, 6.3) is not sent that check; a later check may choose it.

Member: if the version and digest are the latest it accepted (or its frozen ones) and its conditions hold, it saves the freeze and answers `ready` with `check_id`, within `answer_within_ms` on its own clock. If they are not the latest it accepted, it sends `hello` to fetch terms, then answers or not. If the lobby was already frozen at other values, that is a fault: keep the evidence, `leave`.

Duplicates: the same `check_id` again: answer again with the same saved `ready` bytes. A new `check_id` with the same frozen values: a new attempt; answer it. 32 random bytes so that an answer to an old check is never taken for an answer to a new one.

### 6.9 `start` (32), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes. The check this start follows |
| 4 | `role` | `u8` | Yes. 1 chosen to sign, 2 not chosen |
| 6 | `signers` | `u16` | Yes. Number of participants, host included |
| 240 | `sig` | 64 | Yes. Host's long-term key |

**Signed, saved and resent** (draft 2; review 3, F9). The host saves every `start` of a check (`journal.md` record `start_sent`) before sending the first, and resends a chosen seat's saved bytes after that seat's `hello` while the lobby is Signing. The member saves a received `start` (`start_received`) and keeps it with the check it answered. So a reconnect or a member restart between `start` and `round_propose` costs nothing. In addition, a member accepts a validly signed `round_propose` whose `check_id` it answered even without a `start`: the proposal is signed and carries everything (7.2).

Sent after the ready window closes, to every seat that answered the check. The host chooses the signers: every seat that answered, except one whose `min_members` exceeds the target (it can never be met), cut to the target in order of joining; then, **repeatedly, every chosen seat whose `min_members` exceeds the current number of chosen seats is dropped**, until no such seat remains (dropping seats can only lower the count, so this ends). If fewer than the minimum remain, the host sends no `start`; the lobby goes back to Open, or is cancelled if the deadline has passed.

Member with role 1: waits for `round_propose`, up to the terms' step timeout. Member with role 2: back to Ready; a later check may choose it. Duplicate: ignore.

### 6.10 `cancel` (34), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `reason` | `u16` | Yes. 1 deadline below the minimum, 2 host's choice, 3 signing failed within its time budget, 4 the funding did not confirm: the host's funding deadline passed, or a funding input was spent elsewhere and buried (step P4.5), 5 the host could not fund it by the deadline: the start rule asked for a ready check at or after the deadline and the host's wallet was short, or could not tell (vector M4) |
| 240 | `sig` | 64 | Yes. Host's long-term key |

Ends the lobby. Signed so that a member's history can show the host's own reason. The member saves the end, erases any secret nonces, and keeps every round identifier it saved (they stay refused). Duplicate: ignore.

Reason 4 comes after `Funding`: the creation was signed, but the host gives it up (`docs/notes/composite-node.md` 9.3, 14.3). A member that never gets it reaches the same end at its own funding deadline (Abandoned), or when a funding input is spent elsewhere and buried (Dead).

A `cancel` does not undo partial signatures already sent. A member with an unresolved creation round keeps watching that round's funding outpoint, as section 7.9 says.

**The signing budget** (`terms.md` 3: one budget for all attempts, from the lobby's first `start`). Once the host hands a round to its signing engine, the signing round alone owns the budget: it ends the attempt when the budget is spent, and the lobby then sends `cancel` reason 3. The lobby itself cancels for the budget (reason 3) only between attempts, while Open or in a ready check after a retry; it never cancels a round that is signing. A creation the signing round completed is never refused: if the lobby ended by a `cancel` meanwhile (the host's own), the lobby moves on to Funding all the same, and a member does too.

### 6.11 `join_answer` (36), host → member

(Slice 2, SL2-A5b; register row 173: "the joiner must receive a signed answer".) The host's answer to a `join` in an invitation-only lobby, signed so the joiner can show later what it was told.

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `seat_key` | 33 | Yes. The joiner's contribution key (its BOLT 8 key for this lobby) |
| 4 | `answer` | `u8` | Yes. 1 admitted (seat Joined), 2 waiting for approval (seat state 8), 3 refused (seat state 7) |
| 6 | `reason` | `u16` | Yes. 0 none; for 3, the `lobby_status` reason (16 invitation needed, 17 invitation expired, 18 invitation used, 19 refused by the host) |
| 8 | `answered_at` | `u64` | Yes. Unix seconds at the host |
| 11 | `invite_id` | 16 | No. The invitation the answer is about |
| 240 | `sig` | 64 | Yes. The host's long-term key (4.3) |

**The invitation** carried in `join` record 9 is made by the host when it issues an invitation (`local-api.md` 15, `POST /host/lobbies/{id}/invitations`): `invite_id`, 16 random bytes; `expires_at`; and the host's BIP 340 signature with its long-term key over `TH("gazpacho/invite", scope ‖ invite_id ‖ u64(expires_at))`. The link or QR text carries the lobby's address and identifier (`discovery.md` 12, "Invitation or QR") and these 88 bytes; its exact text is `local-api.md`'s **(open)**. The tag is new and is registered in `PROTOCOL.md` 8.2 with the code.

The host issues an invitation only for an invitation-only lobby it has open (Open, a ready check or Signing), with `expires_at` after its clock, and at most 64 for one lobby's life; it saves the invitation (journal record `invite_issued`: `invite_id`, `expires_at`, the signature) before anyone is given it, and takes in a `join` only invitations it saved (6.3). An invitation is valid while the host's clock is before `expires_at`. Seated with it, a seat spends it for the lobby's life. Which key signs it is the signer's to allow: the signer has no purpose for this tag yet (`[CRITICAL] D-invite1-1`, `docs/notes/lobby.md`), so no build issues one until the owner adds it.

Valid when: `seat_key` is the connection's BOLT 8 key, the signature verifies under the pinned host key, and `answer` and `reason` agree.

When sent: in answer to every `join` in an invitation-only lobby; again whenever the host decides a waiting seat; and after `hello`, for a seat in state 8, with the latest answer.

Receiver (member): saves the newest answer per lobby with its signature (`local-api.md` lobby history) and shows it. A later answer with an older `answered_at` is ignored. Two different answers with one `answered_at` are both kept as evidence. An answer is never a reason to sign anything: readiness, keys and signing follow the seat state in `lobby_status`, as for any lobby.

## 7. Signing round messages

These encode the messages of `signing-round.md` section 4 for slice 1's one purpose, **creation**, as a "creation, tree only" profile: one tier (index 0) holding the tree transactions and nothing else. Slice 1 has no channel engine, so the creation tier holds no channel states (`signing-round.md` section 15). Slice 1 signs no distribution transaction (record 44 below; **proposed, owner to confirm**). When the creation tier creates channel outputs (from Slice 2), the host sends `round_tier_result` only after the channel engine reports commitment 0 stored for every channel, and the first channel exchange takes place between the partial signatures and that result (`safety-rule.md` 4.3; `signing-round.md` section 6, step 8). Under design 2 the profile's one tier also holds every payout and the distribution transaction (`exit.md` 3.3); `round_complete` record 3 `payouts` is not used: the payouts arrive in the tier result.

General rules:

- Every round message carries `round_id`. A message whose `round_id` the receiver does not know is ignored, with the exceptions in 7.2 and 7.9.
- **Item indices are unique within a round**, across all tiers: 0, 1, 2 … in tier order. Nonces and partial signatures are always named by (round, tier, item).
- **A party never sends two different nonces, or two different partial signatures, for one (round, item).** Saved messages are resent byte for byte.
- **A member's state is kept per tier.** A member reaches Aborted only if it has sent no partial signature in the round; otherwise the round is Unfinished, with its exposure recorded. Slice 1 has one tier, so per-round and per-tier coincide, but the encoding carries `tier` everywhere so that later rounds need no new format.
- **After any partial signature has been released in an attempt, the next attempt uses a new funding outpoint** (the host builds a new, unbroadcast funding transaction whose input 0 is the previous one's input 0, `safety-rule.md` H11). A member refuses a different tree on an outpoint for which it holds an exposure record (`safety-rule.md` C7): one whose tree digest (7.12) differs from the recorded one.
- **Every case is keyed on `round_id`** (`signing-round.md` rule S6), never on a message's bytes alone.

### 7.1 The round identifier

`round_id = TH("gazpacho/round_id", preimage)`, where the preimage is these fields in this order:

| Field | Size | From |
|---|---|---|
| `protocol` | 4 | `67 7a 66 01` ("protocol name and version") |
| `chain` | 32 | The outer terms' chain hash |
| `host_key` | 33 | The outer terms' host key |
| `outer_digest` | 32 | The lobby identifier |
| `terms_digest` | 32 | The frozen current-values digest (`terms.md` section 6). It already includes the outer digest; both are listed, as `signing-round.md` section 3 decides, at a cost of 32 bytes once |
| `funding` | 36 | `outpoint` |
| `funding_amount` | `u64` | Satoshis |
| `n_participants` | `u16` | 2 to 1,001 |
| `participants` | 33 each | Factory keys in tree order, host first |
| `contribution_keys` | 33 each | The participants' contribution keys, in the same order (draft 2; review 3, F10) |
| `purpose` | `u8` | 1 creation (2 leaf change, 3 layer update, 4 close, 5 rotation: later) |
| `n_tiers` | `u8` | 1 in slice 1 |
| `tier_sizes` | `u32` each | Number of items in each tier, in tier order |
| `n_items` | `u32` | Sum of `tier_sizes` |
| per item, in index order | | |
| — `index` | `u32` | 0, 1, 2 …, unique in the round |
| — `spent` | 36 | `outpoint` the item's input spends |
| — `sighash` | 32 | The BIP 341 signature digest the member computed itself |
| — `mode` | `u8` | 0 key path, 1 script path |
| — `mode_data` | 32 | Key path: the taproot tweak applied to the aggregate key. Script path: the tapleaf hash |
| — `n_signers` | `u16` | |
| — `signers` | `u16` each | Positions in `participants`, increasing |
| `host_random` | 32 | From `round_propose` |

Each party computes it from transactions it built itself. The proposal parameters of 7.2 are not listed separately: every one that can change the transactions' bytes does so through the signature digests, which are inside; those that change no byte (layer step and states under fixed levels) are fixed in Slice 1. Signers are named by position, which is equivalent to listing keys because the participant list is inside the hash, and is 31 bytes shorter per signer. The fields of 7.2 outside the identifier (`check_id`, `attempt`, `terms_version`, the deadlines, the bindings) can differ between two copies of one proposal; rule S6 treats such copies as the same proposal and keeps the second as evidence.

A useful property, kept from draft 2 (review 2, "What draft 2 gets right"): a member whose tree differs from another signer's computes a different identifier, so the other signers' nonce signatures fail against its identifier at step 5, before any partial signature.

Vectors: **(open)** until the tree builder runs in the signing engine; a round identifier vector needs real items.

### 7.2 `round_propose` (64), host → member

The proposal carries every parameter the member rebuilds the tree from, as `signing-round.md` section 4.1 lists them; record numbers are kept stable so that rows can be added as new even types. A field whose value section 4.1 fixes, or `terms.md` section 4.2 derives from the terms, must have exactly that value; otherwise the member refuses with reason 9.

| Type | Field | Size | Required | Member's check |
|---|---|---|---|---|
| 2 | `round_id` | 32 | Yes | Equals its own computation |
| 4 | `check_id` | 32 | Yes | A check it answered, for which it holds no saved `start` with role 2 (6.9) |
| 6 | `purpose` | `u8` | Yes | 1; or 4, a cooperative close of a factory the member is Live in, whose records are `close.md` 6.3's close profile (2026-12-09) |
| 7 | `attempt` | `u16` | No | Display only |
| 8 | `terms_version` | `u32` | Yes | Its frozen version |
| 10 | `terms_digest` | 32 | Yes | Its frozen current digest, the one named in its own `ready` (N11's check C8a) |
| 12 | `funding` | 36 | Yes | Its txid equals the txid of `funding_tx`; no exposure record for this outpoint with another tree (C7, N6) |
| 14 | `funding_amount` | `u64` | Yes | Equals that output's amount in `funding_tx`, and the terms' funding rule R(root) for this tree (`terms.md` section 4.2) |
| 16 | `funding_script` | 34 | Yes | `OP_1 0x20 <32 bytes>`: the BIP 86 key of the MuSig2 aggregate of the participant keys in order. The imported `factory_set_funding` takes it on trust, so the member checks it |
| 18 | `funding_tx` | 60 to 100,000 | Yes | The host's unsigned funding transaction, no witnesses. It fixes the txid before signing and lets the member see its inputs spent elsewhere (N16). 100,000 bytes: a standard transaction is at most 400,000 weight units, and a witness-free transaction weighs 4 units per byte |
| 20 | `participants` | 130 each, 2 to 1,001 | Yes | Per participant: factory key (33), contribution key (33), `bind_by_contribution` (64). Host first. The host's entry is its factory key, its long-term key and a binding signed by the long-term key; that key MUST equal the outer terms' `host_key`. Every key distinct. Its own pair present exactly once, and neither of its keys beside another key (`safety-rule.md` C7, BD4). Every binding verifies (6.4) |
| 22 | `tier_sizes` | `u32` each, 1 to 8 | Yes | Equals its own rebuild |
| 24 | `end_height` | `u32` | Yes | The tree's absolute end height (the import's `cltv_timeout`). **INTERIM:** every host-only timeout derives from it; within 6 blocks of the member's counted tip + `lifetime_blocks` + `winddown_blocks`; C8: the leaf's timeout leaves the exit time plus margin. **Design 2:** the lock time of every payout and of the distribution transaction. The member checks E ≠ 0, E < 500,000,000 and E > T + X + 6, where T is its counted tip (refusing when it has none) and X = (B − 1) + (D + 3)·A + M, with B, A and M the constants of `exit.md` 4.3 at the member's own values and D the depth of the deepest leaf (record 36), as #508's `cli_validate_proposed_cltv`. It also checks an upper bound from the frozen terms (review of #138): E ≤ T + F + `lifetime_blocks` + `winddown_blocks` + (B − 1) + S + (D + 3)·A + M + 6, where F is its funding deadline (`exit.md` 4.3) and S the proposal's `lstock_delay` (record 32). That is the latest E that `exit.md` 4.4's placement gives for a funding buried within the member's own deadline, with its own margin M (at least the host's M_host) and 6 blocks for tips that differ; a later E keeps its capacity committed longer than the terms it signed. **Solo tree** (record 54, `terms.md` 4.2b): X = (B − 1) + (D + 1)·A + M and the upper bound has (D + 1)·A and no S, since no spare delay exists (`exit.md` 4.4a). Either bound failed: reason 9. **The upper bound costs liveness only, and can cost it with an honest host:** it uses the member's own F, B and A, while the host places E with its own; a host whose funding allowance, burial depth or allowance per transaction is larger than the member's (by enough to use up the bound's slack of M − M_host + 6 blocks, 12 on signet) places E above every such member's bound, and those members refuse its every proposal. No money is at risk either way; publishing the host's constants in the terms (`exit.md` open point 2) would let the member bound E with them instead. The placement of `exit.md` 4.4 (at least that far after the wind-down) is the host's rule (H6), not the member's |
| 28 | `tree_anchors` | `u8` | Yes | **1**: anchors are always on in 1.0.0 (`signing-round.md` 4.1, owner decision 6) |
| 30 | `tree_feerate` | `u64` | Yes | The tree fee rate, satoshis per 1,000 vbytes: exactly the frozen terms' `tree_feerate` (term 32); at least its own floor `max(100, min_tree_feerate)` and at most its own rate ceiling, else reason 9 (`safety-rule.md` C8; fix round 1, revd2sa L3). Every tree transaction pays it for its own signed size (`terms.md` section 4.2). Until the re-import of SuperScalar `50f7fa13` this record carried a derived fee per transaction (`fee_per_tx_sat`); the type and width are unchanged, the meaning is not (owner, 2026-11-16) |
| 32 | `lstock_delay` | `u32` | Yes | The spare-liquidity delay, in blocks. Inside its conditions |
| 34 | `lstock_hashes` | 36 each, 0 to 4,096 | Yes | Per tree node: node index (`u32`), the host's spare-liquidity hash (32). Each hash used once (C8). A tree in which any node with index 512 or more carries a hash is refused, because the import ignores the hash there (`safety-rule.md` C8, same wording). **Slice 1: empty** (no penalties) |
| 36 | `fixed_levels` | `u8` | Yes | The import's `static_threshold_depth`: tree depths 0 to `fixed_levels` − 1 are fixed (kickoff-only, no relative timelock; they keep the host-only absolute timeout). Must equal **D**, the depth of the deepest leaf by `terms.md` section 4.2's split rule, so that every interior node is fixed (1.0.0) |
| 38 | `k` | `u8` | Yes | Members per sub-factory. 1 (owner decision 5) |
| 40 | `layer_step` | `u16` | Yes | Blocks per state step of a timed layer. Slice 1: **144** (changes no byte while every level is fixed; fixed so that one tree has one encoding) |
| 42 | `layer_states` | `u16` | Yes | States per timed layer. Slice 1: **4**, as above |
| 44 | `distribution` | | Design 2: yes. INTERIM: no | The funding-level distribution transaction: lock time (`u32`), then outputs, each amount (`u64`), script length (`u8`, at most 34), script. "Present" means the distribution transaction is in the proposal (S2, 2026-12-08; it said "Under design 2 the record is removed"). **In a design-2 proposal** it MUST be present, else the member refuses (reason 1, the payouts are missing, as record 64); every script is exactly 34 bytes (`safety-rule.md` C8 payouts row); and its lock time and outputs MUST equal the member's own rebuild (C1) byte for byte, else the member refuses (reason 1). The member signs its own rebuild, never these bytes. **In an INTERIM proposal** its presence is refused (`safety-rule.md` 12 value 1). Even: a member that does not understand it refuses |
| 46 | `host_random` | 32 | Yes | Fresh per attempt |
| 48 | `nonces_due_ms` | `u32` | Yes | At most the terms' step timeout |
| 50 | `sigs_due_ms` | `u32` | Yes | At most the terms' step timeout |
| 52 | `spare_rule` | `u8` | Design 2: yes. INTERIM: no | The leaf split the tree uses (`terms.md` 4.2a): **1**, spare rule 1 (channel exactly c, spare exactly S_min(R), the tree sized bottom-up). In a new design-2 proposal it MUST be present with value 1; absent or any other value, the member refuses (reason 9). **From the solo tree's code on** (record 54, 2026-12-17) a new design-2 proposal carries record 54 instead, and record 52 appears only in a saved rule-1 proposal that is rebuilt; a new proposal with record 52 is then refused (reason 9). In an INTERIM proposal its presence is refused (reason 9). A design-2 proposal saved before this record existed has none, and its factory is rebuilt under rule 0, the half split, for its whole life. Covered by the host's record-240 signature, so a saved or tower-held copy cannot be altered without detection. Bound into `round_id` through `funding_amount` and the items' signature digests (7.1) wherever the two rules build different trees; where they build the same bytes (a balanced shape with `channel_sat` 546, where c = S_min), the record changes nothing signed. Only purpose 1 carries it: later rounds on a held factory inherit its saved rule, and a rotation carries its own (`terms.md` 4.2a). Even: a member that does not understand it refuses (B0-3, 2026-12-12) |
| 54 | `leaf_form` | `u8` | New design-2 creation proposals: yes. Otherwise: no | The tree's leaf form (`terms.md` 4.2b, 2026-12-17): **1**, the solo tree, each member's channel an output of its last tree transaction. In a new design-2 creation proposal it MUST be present with value 1, and record 52 MUST then be absent; absent, any other value, or beside record 52: the member refuses (reason 9). In an INTERIM proposal, and in purposes 2 to 4, its presence is refused (reason 9). Purpose 5 (rotation) is left to the rotation specification, which carries its own tree form as record 52 does; a slot's kind may change at renewal, so a rotated design-2 factory is expected to carry record 54 like a creation (revssa L2, revssb L2). A design-2 proposal saved before this record has none, and its factory is rebuilt under its saved record 52 (rule 1) or rule 0 for its whole life (`docs/design-2026-12/SOLO-TREE.md` 2). Covered by the host's record-240 signature. Bound into `round_id` through `funding_amount` and every item's digest. Even: a member that does not understand it refuses |
| 56 | `slot_kinds` | `u8` each, one per member | No | The kind of each member's slot, in participant order, the host excluded: 0 solo, g ≥ 1 a member of shared group g (`terms.md` 4.2b; reservation 1 of `docs/design-2026-12/SOLO-TREE.md` 3). **Absent means every member is solo.** Until shared slots are specified its presence is refused (reason 9), even with every entry 0, so an all-solo tree has one encoding (MT-79, `terms.md` 4.2b). Present only beside record 54. Even: a member that does not understand it refuses |
| 64 | `payout_scripts` | 34 each, 1 to 230 | Present exactly when the host proposes a design-2 tree, which is exactly when the lobby's outer terms carry `tree_design` = 2 (`terms.md` 3, type 40); otherwise absent. A member whose software signs design-2 factories refuses a proposal without it (reason 1: the payouts are missing) | One script per member, in participant order (participant 1 first), the host excluded: exactly participants − 1 of them, each `OP_1 0x20 <32 bytes>`. The one at the member's own position equals the `payout_script` of its `ready` (else reason 128); the scripts are pairwise distinct (else reason 130, the fault the host's). Bound into `round_id` through the payout items' signature digests (7.1). Even: a member that does not understand it refuses (an INTERIM-only member, which signs no payouts; from Slice 2 every member signs them; S2, 2026-12-08, it said "a Slice 1 or 2 member") |
| 90 | `close_amounts` | `u64` each | Purpose 4 only: yes | `close.md` 6.3; CCL-7, CCL-14 |
| 92 | `close_host_script` | 34 | Purpose 4 only: yes | `close.md` 6.3; CCL-9 |
| 94 | `close_feerate` | `u64` | Purpose 4 only: yes | `close.md` 6.3; CCL-10 |
| 96 | `close_answers` | each `u16`-prefixed | Purpose 4 only: yes | Every member's latest ready `close_answer` for this `check_id`; `close.md` 6.3, CCL-14 |
| 240 | `sig` | 64 | Yes | Host's long-term key |

**Which profile a proposal is** (SL2-B9 spec pass, 2026-12-12; `docs/notes/d2-open.md` 2). A purpose-1 proposal is design 2 exactly when the lobby's outer terms carry `tree_design` = 2 (`terms.md` 3, type 40), and INTERIM otherwise. The member takes its profile from the terms (`gz_tree_member_profile`), never from the proposal. Records 44 and 64 are present exactly in a design-2 proposal, and with them record 54 (every new one, the solo tree) or record 52 (a saved rule-1 proposal rebuilt), never both (`terms.md` 4.2b; 2026-12-17). A **new** proposal, on receipt, that carries any of them in an INTERIM lobby, or lacks any in a design-2 lobby, is refused with reason 9 before any nonce (reason 1 as above when the payouts themselves are missing or wrong). A **saved** proposal (a restart, a rebuild, a restored copy) is not judged by that rule: it is classified by `docs/design-2026-12/SOLO-TREE.md` 2's table, under which a saved design-2 proposal with neither record 52 nor 54 is rule 0 (revssa L7).

**Purpose 4** (the cooperative close, `close.md` 6.3; draft 3, review A-L2). Records 90 to 96 are present exactly when `purpose` is 4. A close proposal carries the records the member compares with its held tree (2 to 16, 20, 22 as [1], 46 to 50, 240) and none of the tree-building ones (18, 24 to 44, 52 to 56, 64): a purpose-4 proposal carrying one is refused (reason 9; `close.md` 6.3). A purpose-1 proposal carrying any of 90 to 96 is refused (reason 1).

Record 26 (`placement` in draft 1) is not used: placement is fixed by `signing-round.md` section 4.1 at the import's `PLACEMENT_SEQUENTIAL` (value 0) and written by the engine; it is never sent (review 3, F5). A proposal carrying record 26 is refused as an unknown even record.

The tree's shape is not repeated: the member takes the shape table's entry for the number of members from the outer rules (`terms.md` section 4). The split of each leaf between channel and spare liquidity follows record 52's spare rule (`terms.md` 4.2a): rule 1's exact amounts in every new design-2 tree, checked by two rebuilds and on the bytes (`safety-rule.md` C8 split row); rule 0, the import's half each, in INTERIM trees and in design-2 factories saved before record 52, checked by rebuilding. After building, the member checks that every leaf is a one-member pseudo-Spilman leaf (`safety-rule.md` C8).

Size: 130 bytes × 1,001 participants is 130,130 bytes; with 2,000 node hashes (72,000 bytes) and a large funding transaction the proposal stays under 400 KB, inside the 1 MiB bound of section 5. A proposal is a single envelope up to roughly 300 participants.

Vectors: **(open)**, like 7.1's. Owed with them: the host's own binding by its long-term key, and one 130-byte participant entry.

Member, in this order: verify the host's signature; look up `round_id` (the table below, first row that applies); verify everything above; compute `round_id`; run the safe-to-sign checks; **save the round identifier with the proposal's bytes** (`journal.md`); then generate nonces and send `round_nonces`. If `round_id` differs: `round_abort` reason 2, nothing saved that allows a contribution. If a check fails: reason 1, 9, 11, 12, 128 or 129.

Every row is keyed on `round_id` (`signing-round.md` rule S6). "Saved" means the member holds a `round_started` record for it.

| Case | Action |
|---|---|
| A saved `round_id`, **whatever the other bytes**, member in Nonces sent | Resend the same `round_nonces` bytes it holds in memory. If the proposal's bytes differ from the saved ones, keep the new copy as evidence; never a new nonce |
| A saved `round_id`, holding no secret nonces and having sent no partial signature (it restarted) | `round_abort` reason 3. Never contribute again to that identifier |
| A saved `round_id` the member has sent partial signatures for | Resend the saved `round_partial_sigs` bytes; state stays Unfinished |
| A saved `round_id` in any other state (Complete, Awaiting funding, Abandoned, Dead, Aborted) | Answer as the state requires (resend the saved ack, or `round_abort` with the recorded reason); nothing new |
| A new `round_id` whose participant list lacks, exactly once, the member's **current** key for this lobby (factory and contribution key), or for a lobby where it has no current-epoch seat | `round_abort` reason 12. This is how a replayed proposal after a restore is refused (`safety-rule.md` C7, R4) |
| A new `round_id` touching an output in a round in progress (C10, `safety-rule.md` section 2: for creation, the same funding outpoint or tree) | `round_abort` reason 6 |
| A new `round_id` on a funding outpoint with an exposure record and another tree digest | `round_abort` reason 11 (C7) |
| A new `round_id` whose `check_id` the member never answered | Ignore |

### 7.3 `round_nonces` (66), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `tier` | `u8` | Yes |
| 6 | `nonces` | 134 each, 1 to 256 | Yes. Per item: `index` (`u32`), public nonce (66, BIP 327 form), `nonce_sig` (64) |

`nonce_sig` is by the member's contribution key over

```
TH("gazpacho/nonce", round_id || u8 tier || u32 index || public nonce)
```

The tier is inside (`signing-round.md` section 4). It is the signature the host forwards and the evidence of `signing-round.md` section 9. Because indices are unique in the round, two different nonces under one (round, index) are always equivocation, never an honest tier 2. The message has no signature record: each entry is signed, and the connection is authenticated.

The entries are exactly the member's items in the tier (those whose signers include it), in increasing index. 256 is far above the 17 to 20 items a member signs at 512 members and leaves room for the eight-level limit of the imported code plus channel and payout items later.

Host: checks the round, the tier, the item set, each nonce's form (parsed before it reaches the signature library, `signing-round.md` section 12) and each `nonce_sig`. Fills one slot per (member, item); a filled slot is never filled again.

| Case | Action |
|---|---|
| Duplicate, same bytes | Ignore |
| A different nonce for a filled slot, both validly signed | Proof that the member signed two nonces. Remove it from the attempt; keep the evidence |
| After `round_all_nonces` went out | Ignore |
| Invalid | Remove the member from the attempt; `round_abort` reason 5 to it |

### 7.4 `round_all_nonces` (68), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `tier` | `u8` | Yes |
| 6 | `items` | blocks, 1 to 256 | Yes. Per item: `index` (`u32`), `n_signers` (`u16`), then per signer in the item's signer order: public nonce (66) and `nonce_sig` (64) |

No signature record: what it carries is signed by each nonce's owner. The host's own nonces are signed by its long-term key in the same way. So a member that receives a malformed set cannot show a third party that the host sent it (review 2, N15); it can only refuse.

Sent when every chosen signer's nonces for the tier have arrived. If someone failed, the host sends `round_abort` reason 4 to everyone and starts a new attempt without them. No partial signature has been released yet, so the new attempt may reuse the funding outpoint (N6 applies only after partial signatures).

Member: checks that the blocks cover exactly its items; that `n_signers` and the order match its own rebuild; that every `nonce_sig` verifies under the signer's contribution key; and that its own nonces are present and unchanged. Then it runs the checks again, **saves the exposure record (C7) together with the `round_partial_sigs` bytes, as one batch**, and sends them only when that batch is confirmed (`journal.md`). This is the record N6 asks for: made durably before the first partial signature for that funding outpoint.

| Case | Action |
|---|---|
| The member is in Nonces sent | Proceed as above |
| A second copy with the same bytes | Resend the saved `round_partial_sigs` bytes |
| A second copy with different bytes | Rejected (`signing-round.md` section 4). Keep it; stay in the current state |
| A nonce of the member's own changed, or a signature fails | `round_abort` reason 5; erase secret nonces; Aborted (no partial signature was sent) |
| Before the member sent its nonces | Ignore |

### 7.5 `round_partial_sigs` (70), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `tier` | `u8` | Yes |
| 6 | `partials` | 68 each, 1 to 256 | Yes. Per item: `index` (`u32`), partial signature (32), `nonce_set_digest` (32) |
| 240 | `sig` | 64 | Yes. Contribution key |

`nonce_set_digest = TH("gazpacho/nonceset", every signer's public nonce for the item, in signer order, 66 bytes each)` (`signing-round.md` section 4).

Host: verifies each partial signature as it arrives (`musig_verify_partial_sig`, H2). It tracks one slot per (member, item), because the import's partial-signature counter double-counts as its nonce counter does (review 2, N13.1).

| Case | Action |
|---|---|
| Duplicate, same bytes | Ignore |
| Different bytes for the same round and tier | Keep the first valid one; keep the other as evidence |
| Invalid | Remove the member; new attempt **on a new funding outpoint** (others have released partial signatures) |

### 7.6 `round_tier_result` (72), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `tier` | `u8` | Yes |
| 6 | `finals` | 68 each, 1 to 256 | Yes. Per member item: `index` (`u32`), final signature (64) |
| 7 | `all_partials` | | No. Every signer's partial signatures for the last tier of a layer update (`signing-round.md` section 5). **Not in slice 1**; encoding **(open)** |
| 240 | `sig` | 64 | Yes. Host's long-term key |

**The creation tier under design 2** (S2, 2026-12-08). `finals` carries the aggregated signature of every item the member signs, the payouts and the distribution transaction included. The host sends it only after the channel engine reports commitment 0 stored for every member's channel (`exit.md` 3.3; `signing-round.md` 5); before that it releases no final signature of the tier. A member that receives a creation `round_tier_result` without a final for any payout of its payout path or for the distribution transaction treats it as invalid (below): it does not ack (`exit.md` 3.3).

The host saves these bytes for each member and keeps them until the factory's funding output is spent or the creation is Dead (`safety-rule.md` H12), so it can answer `round_status_request`.

Member: checks each final signature against the transaction it built, from the transaction's bytes (the import does not verify, review 2 N13.8); saves the signed items. Duplicate, same bytes: ignore. Different and valid: impossible for the same nonces and message, so it is a fault; keep the evidence. Invalid: record the host's fault; the round stays Unfinished. For creation nothing is at stake until the funding is buried (C11).

### 7.7 `round_complete` (74), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 3 | `payouts` | | No. **Not in slice 1** |
| 5 | `penalties` | | No. **Not in slice 1** |
| 240 | `sig` | 64 | Yes. Host's long-term key |

For a one-tier creation round without channels, the final signatures in `round_tier_result` are everything the member's exit relies on, so `round_complete` closes the round and asks for the acknowledgement. `payouts` and `penalties` are odd only because slice 1 never sends them; when defined they must become even types, since a member must not ignore them **(open)**. Review 2 (N16) suggests carrying the unsigned funding transaction here; this draft carries it in `round_propose` instead, so the member checks the txid before it contributes.

Valid only after a valid `round_tier_result` for every tier. Saved by the host with the tier results. Member: saves Complete, then sends `round_ack`. Duplicate: resend the saved ack.

### 7.8 `round_ack` (76), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `held_digest` | 32 | Yes. `TH("gazpacho/held", for each of the member's items in index order: u32 index || final signature)` |
| 240 | `sig` | 64 | Yes. Contribution key |

Sent after the member has verified and stored `round_complete` and every tier result (`signing-round.md` section 6, step 9). It is the host's trigger to fund last: `safety-rule.md` H1 lets the host fund only after every member has acknowledged holding the result. Signed, and naming what the member holds, so the host can show that each member held its signed path before the funding was signed.

Host: checks `held_digest` against the finals it sent that member; records the ack (saved). When every chosen member has acked, it signs and broadcasts the funding transaction from `round_propose`, unchanged. Duplicate: ignore. A digest that does not match: the member holds something else; resend the saved results and wait.

### 7.9 `round_abort` (78), either way

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |
| 4 | `reason` | `u16` | Yes |
| 5 | `evidence` | | No. **Not in slice 1**; encoding **(open)**. Ignored if received |
| 7 | `detail` | 1 to 256 bytes ASCII | No. For logs only; never shown as fact |
| 9 | `tier` | `u8` | No. The tier the abort concerns, if not the whole round (`signing-round.md` section 4). **Not sent in Slice 1**, which aborts whole rounds only |
| 11 | `items` | `u32` each, 1 to 256 | No. The item indices it concerns, with `tier`. Not sent in Slice 1. Odd: a receiver that ignores them treats the abort as one for the whole round, which is the safe reading for the sender's own items |
| 240 | `sig` | 64 | Yes. Sender's contribution or long-term key |

Reasons:

| Code | Meaning |
|---|---|
| 1 | The safe-to-sign checks failed |
| 2 | The rebuilt round identifier differs from the host's |
| 3 | Restarted: this identifier was saved and its nonces are gone |
| 4 | A deadline passed |
| 5 | An invalid message (signature, nonce, partial signature) |
| 6 | Another round touches the same output |
| 7 | The member was removed from this attempt |
| 8 | The lobby was cancelled |
| 9 | The tree does not meet the member's conditions |
| 10 | Too few signers remain |
| 11 | The funding outpoint already carries another tree this party signed for (another tree digest, `safety-rule.md` C7) |
| 12 | The participant list lacks this member's current key for this lobby (`safety-rule.md` C7, "Fresh funding output"); among other cases, a proposal replayed to a restored member |
| 16 | Invitation-only lobby: the `join` carried no invitation, and the host takes no join requests (6.3; Slice 2) |
| 17 | The invitation has expired |
| 18 | The invitation was used by another seat |
| 19 | The host refused the join request |
| 21 | Invitation-only lobby: not an invitation this lobby issued and saved: unknown, altered, failing its signature under the host key, or other than the one this seat was first seated with (6.3; piece invite1) |
| 22 | Invitation-only lobby: an invitation this host issued for another of its lobbies (6.3) |
| 23 | Invitation-only lobby: record 9 is not 88 bytes (6.3) |
| 20 | The `join`'s declared host reserve (record 10) is above ⌊`channel_sat` / 2⌋ (6.3; `terms.md` 4.2a) |
| 128 | The payout script carried for this member differs from the one it sent in `ready` |
| 129 | Watch budget full: the member already follows 6 unresolved lobbies of this host, or 24 in all, none of which it can stop following yet; or this lobby already has 16 creations with partial signatures out that are not Dead; or an earlier attempt of this lobby is Abandoned, or its 17th was refused, so the member takes part in no further attempt of it (`safety-rule.md` C7) |
| 130 | A payout script is used by two seats: the host's answer (`lobby_status`) to a `ready` whose script another seat sent first, or a member's refusal of a proposal carrying two equal scripts. The member retires that index and takes a fresh one (`exit.md` 3.4) |
| 131 | The channel opening failed this party's checks (`channel.md` 8.3; `docs/notes/d2-open.md` 6, OF-2): sent by a member that refuses the host's `open_channel` or `funding_created`, or by the host to a member whose `accept_channel` it refuses. The member is then Unfinished (its partial signatures are out) and never acks; the host releases no result of the attempt (`safety-rule.md` H9) (SL2-B9 spec pass, 2026-12-12) |
| 137 | Cooperative close: the close's shape, amounts or fee fail `safety-rule.md` C40 (`close.md` CCL-6 to CCL-11) |
| 138 | Cooperative close: the channel is not quiet (an HTLC pending, an update or revocation outstanding; CCL-4) |
| 139 | Cooperative close: not approved by the person before E_life, or the signing gate is closed (CCL-3, CCL-13) |
| 140 | Cooperative close: too late (T_dl ≥ E), or the funding output is spent or a tree transaction is seen (CCL-3) |
| 141 | Cooperative close: an amount differs from its member's signed `close_answer`, or an answer in record 96 is missing, for another check or factory, or badly signed (CCL-14; `close.md` draft 3, reviews A-M3, B-M3). 142 reserved |

Codes 13 to 127 are kept for generic (layer 2) reasons and 128 to 255 for reasons of one operation (`PROTOCOL.md` 10.6); 128 to 131 are the creation round's; 137 to 140 the cooperative close's, 141 and 142 reserved for it (`close.md` 6.7). An unknown code is read as "other". Codes are listed, not open-ended, so that a history can count them. Sent to a `round_id` the receiver does not know, a `round_abort` is ignored.

| Member's state | On a host's `round_abort` |
|---|---|
| No partial signature sent in this round | Erase secret nonces; Aborted; the identifier stays refused |
| A partial signature sent | Signed (partial signatures out, the tier result not come), or the last tier's result held and `round_complete` not come: **Unfinished at once**, as the step timeout would make it later (`signing-round.md` section 7). Never Aborted; no abort is sent back; the lobby hears Retry once. This Unfinished is not saved, as the step timeout's is not: after a restart the round is Signed again and sends `round_status_request`, which the host answers with this `round_abort` (H12), or the step timeout makes it Unfinished. Already Unfinished: nothing changes (its reason stays). For creation the member keeps watching input 0 of `funding_tx`, common to every attempt of the lobby, and its spender (`signing-round.md` section 12.1; `safety-rule.md` C4(d) and C7's watch budget). If input 0 is spent by another buried transaction, the funding can never exist and the round is **Dead**; if the unfinished deadline passes first, it is **Abandoned** |
| Acked (Complete or Awaiting funding), its funding not yet seen | Recorded (saved with the round, so it is acted on once, also after a restart); the round **stays Awaiting funding**, with its own exits (`signing-round.md` section 7: buried → Live, funding deadline from the ack's tip → Abandoned, an input spent elsewhere and buried → Dead). The host gave this attempt up (another member withheld its ack, `signing-round.md` section 10), so the member's lobby leaves Funding for this check, once, and takes the host's next one: an unresolved attempt of the same lobby does not block the next (`safety-rule.md` C10). Before signing that next attempt, the member checks H11 itself: its funding has this one's input 0 (reason 6 otherwise; `safety-rule.md` H11, C10). An abort for a round no longer held in memory is not acted on. It is not checked here: an evicted round keeps no host key in the signing engine (the lobby keeps one, but the engine does not ask it), and the round's funding deadline ends it. The consequence is liveness only, and rare: the member's lobby stays in Funding for this check, and the host may blame and drop the member from its next attempt. This replaces "never Unfinished" (review A of PR 81) for this case |

The host, on a member's `round_abort`: removes the member from the attempt and runs a new attempt within the signing budget, on a new funding outpoint if any partial signature was released. Duplicates: ignore.

### 7.10 `round_status_request` (80), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `round_id` | 32 | Yes |

Sent by a member whose round is Unfinished or Complete-but-unfunded, after every reconnect, after `hello` and after resending any saved `round_partial_sigs` (section 6, "Seats and reconnects"). The host answers with the saved bytes it holds for that member and round: every `round_tier_result`, then `round_complete`. If the round failed, it answers `round_abort` with the reason. If it knows no such round, it ignores the request. Unsigned: it asks for nothing new. At most one answer per round per 10 seconds **per link (per member key)**, counted across that key's connections; a member needs one.

### 7.11 `factory_funded` (81), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `funding_txid` | 32 | Yes. Must equal the round's funding txid |

Odd and unsigned: a hint that the host has broadcast. The member never relies on it. It learns that the funding confirmed from its own chain view (C11), watching the exact output, amount and script of its held tree. Duplicate: ignore.

### 7.12 The tree digest

C7's record names a tree by this digest (`safety-rule.md` C7; `journal.md` record `exposure`). Two trees are the same if and only if their digests are equal.

`tree_digest = TH("gazpacho/tree", preimage)`, where the preimage is these fields of 7.1, in 7.1's order and encoding: `chain`, `funding`, `funding_amount`, `n_participants`, `participants` (factory keys), `n_items`, and for every item `index`, `spent`, `sighash`, `mode`, `mode_data`, `n_signers`, `signers`.

Left out on purpose: the protocol tag, the host key, both terms digests, the contribution keys, the purpose, the tier structure and `host_random`. None of them changes a transaction; `host_random` changes with every attempt, so the round identifier cannot serve as C7's name for a tree. The sighashes commit to every amount, script, output, lock time and sequence (BIP 341), so equal digests mean equal transactions with equal signer sets and modes.

Vectors: **(open)**, like 7.1's, until the tree builder runs in the engine.

## 8. Duplicates and order, in one table

| Message | Duplicate (same bytes) | Out of order |
|---|---|---|
| `hello` | Answered, rate-limited | Not possible: always first |
| `terms_offer` | Ignore | Older version ignored; same version with other bytes is a fault |
| `join` | Answered with status | Before the terms are known: host refuses an unknown scope |
| `ready` | Answered with status | Names an older version: seat Joined. A factory key other than the seat's first: refused (BD1) |
| `unready`, `leave` | No change | Applied whenever the seat exists |
| `lobby_status` | Newest wins | Not possible within a connection |
| `ready_check` | Same saved `ready` bytes resent | A new `check_id` is a new attempt |
| `start` | Ignore (already saved) | Unknown `check_id`: ignore. Resent by the host after `hello` while Signing |
| `cancel` | Ignore | Always applies |
| `round_propose` | Keyed on `round_id`, whatever the other bytes: resend nonces from memory; after a restart abort reason 3, or resend saved partial signatures if any were sent; a differing copy is kept as evidence | For a check the member never answered: ignore. Without `start` but for an answered check: accepted (6.9) |
| `round_nonces` | Ignore | After distribution: ignore |
| `round_all_nonces` | Resend saved partial signatures | Before nonces were sent: ignore; different bytes: evidence |
| `round_partial_sigs` | Ignore | Keep the first valid |
| `round_tier_result` | Ignore | Before partial signatures were sent: ignore |
| `round_complete` | Resend the ack | Before the tier result: ignore |
| `round_ack` | Ignore | Before `round_complete`: ignore; a wrong `held_digest`: results resent |
| `round_status_request` | Answered, rate-limited | Answered with whatever saved results exist |
| `round_abort` | Ignore | See 7.9 |
| `factory_funded` | Ignore | Hint only |

## 9. Not needed in slice 1

- Kinds: none of the above is unused, but `part` flows host → member only, and `factory_funded` is optional.
- Records: `display_name` (6.3); `evidence` (7.9); `all_partials` (7.6); `payouts` and `penalties` (7.7); `distribution` (7.2) unless the owner decides the creation round signs it.
- Parameters that are fixed at one value in slice 1 but still carried, so the format does not change later: `k` = 1, `tree_anchors` = 1, `lstock_hashes` empty, `layer_step` = 144 and `layer_states` = 4 (no byte depends on them while every level is fixed). Placement is not carried at all (7.2).
- Purposes other than creation; tiers other than 0.
- Invitations and admission by approval: Slice 2 (6.3, 6.11). Identities, chat, rule-change requests, carry-over: no messages yet. Standby seats: joins during a ready check or Signing exist (6.3, 6.8). No messages exist yet for the swap of an understudy into an attempt, its notice to the member, or the signed receipts that cover standby order (owner decision 16c; `spec/local-api.md` 14.5).
- Peer storage (`peer_storage`, `peer_storage_retrieval`) for member backups: standard BOLT messages, not factory messages, and not in slice 1.

## 10. bLIP-56 adapter (not used in slice 1)

Sections 3 and 4 are the specification: factory messages travel in Lightning message type 52791, with the 38-byte header. This section defines a second **carrier** for exactly the same messages, for peers that speak the pluggable channel factories proposal, bLIP-56 (open pull request lightning/blips#56 by ZmnSCPxj, one commit, December 2024; read in full on 2026-11-12). Slice 1 never uses it: a slice 1 node does not set bit 271 and never sends a `supported_factory_protocols` message, so the condition below is never met.

### 10.1 When the adapter is used

On one connection, the adapter is used **if and only if** all of these hold:

1. both sides set feature bit 271 (`pluggable_channel_factories`) in `init`, or the peer sets the compulsory bit 270;
2. both sides have sent `supported_factory_protocols` (submessage 2, TLV 512), as bLIP-56 requires after `init`;
3. each side's list contains our `factory_protocol_id` (10.3).

Otherwise type 52791 is used. A sender sends nothing in either carrier before it knows which applies: on a connection where both set bit 271, that means waiting for the peer's `supported_factory_protocols`.

| Peer | Carrier |
|---|---|
| Sets neither 270 nor 271 | Native, type 52791 |
| Sets 271, and lists our id | Adapter |
| Sets 271, but its list lacks our id (or is empty) | **Native, type 52791.** The peer speaks bLIP-56 for other factory protocols, or none; bLIP-56 forbids sending it a piggyback with our id. If the peer does not speak Gazpacho's messages either, it ignores 52791 (odd), and the member's `hello` times out with "host does not speak this factory protocol" |
| Sets 270 (compulsory) and lists our id | Adapter |

A receiver accepts a message in either carrier on any connection where that carrier is valid under bLIP-56 or BOLT 1 (a `factory_piggyback` only where it advertised our id). Both carriers yield the same bytes, so accepting both costs nothing and avoids a failure during an upgrade.

### 10.2 The mapping

A native message is `type (52791) || tag (67 7a 66 01) || kind || scope || records`. Its **inner bytes** are `kind || scope || records`.

| Direction | Rule |
|---|---|
| Native → adapter | Drop the type and the 4-byte tag. Send a Lightning message of type 32800, `factory_submessage_id` 4 (`factory_piggyback`), and the TLV stream: TLV 0 = `factory_protocol_id` (32 bytes), TLV 1024 = the inner bytes |
| Adapter → native | Check TLV 0 equals our `factory_protocol_id` and TLV 1024 is present (bLIP-56: otherwise `warning` and close). Prepend the tag `67 7a 66 01` to TLV 1024's value. The result is the native envelope, read by sections 4 to 7 unchanged |

`factory_protocol_id` and the tag stand for the same thing, the protocol and its major version, so the mapping is one to one. A future tag `67 7a 66 02` would map to the id of "SuperScalar/2".

**Signatures do not change.** Every signature in this document (section 4.3's `msg_hash`, the binding, nonce signatures, the round identifier of 7.1, the terms digests) is computed over the **native** form, with the 4-byte tag, whichever carrier delivered the message. The adapter only re-wraps bytes; it never signs, and a receiver always rebuilds the native form before it checks anything. Vector M3 (section 11) is vector M1 through the adapter, with the same signature.

Saved bytes (`journal.md`) are always the native envelope. The carrier is chosen when sending, per connection, so a message saved on one connection can be resent byte for byte on a later connection in the other carrier.

### 10.3 Our `factory_protocol_id`: decided (owner, 2026-11-12)

```
factory_protocol_id = SHA256("SuperScalar/1")
                    = c3a082d0fcb768d76999f4f8ad672f7110fbef6a13a1697686c7073961c842f1
```

- bLIP-56 recommends "the SHA-256 of the concatenation of the channel factory protocol name and major version".
- The name proposed is **SuperScalar**, not Gazpacho: this document is meant to be offered to the SuperScalar repository as the shared format (`DESIGN.md` section 8), and a factory protocol named for the factory lets every program that speaks the format interoperate.
- Major version **1**, matching the tag's last byte.
- The `/` separator is our choice; bLIP-56 says only "concatenation", and a separator keeps "Name1" + "2" apart from "Name" + "12".
- **Decided (owner, 2026-11-12; `docs/ux/decisions.md` decision 8):** the shared protocol identifier is SHA-256 of the UTF-8 bytes "SuperScalar/1", the value above. superscalar-cln currently uses a different value and will be updated. It interoperates only if the reference also uses this payload format; today it speaks its own private format of about 100 message types. The tag rename and the switch of signed preimages to the 32-byte id (4.3) remain a separate change, done together, with new vectors.

### 10.4 Sizes inside the piggyback

The adapter costs 44 bytes around the inner bytes: type (2), submessage id (2), TLV 0 (1 + 1 + 32), and TLV 1024's header (3 bytes of BigSize type `fd 04 00`, 3 bytes of BigSize length for 253 bytes or more). So:

| | Native (type 52791) | Adapter (bLIP-56) |
|---|---|---|
| Overhead before `kind` | 6 bytes (type, tag) | 44 bytes |
| Largest `records` in one message | 65,495 bytes | **65,457 bytes** (65,535 − 44 − 34) |
| Free for `data` in one `part` | 65,439 bytes | 65,401 bytes |

`part`'s 65,000-byte data size (section 5) fits both, so a part's bytes are the same in either carrier. Only the threshold differs: through the adapter, a message whose records are between 65,458 and 65,495 bytes is split into parts, where natively it would travel whole. Since a split message is put back together before anything is checked, this changes nothing above section 5.

### 10.5 Relation to bLIP-56

**Taken as written, for the adapter:** message type 32800 (`factory_message_id`); the `u16` submessage id with "it's okay to be odd"; submessages 2 (`supported_factory_protocols`, TLV 512) and 4 (`factory_piggyback`, TLV 0 and TLV 1024) with their requirements; feature bit 271; the rule for forming the protocol id.

**Not used in slice 1:** the adapter itself; the `open_channel` TLV `channel_in_factory` (65600: protocol id, `factory_instance_id`, `factory_early_warning_time`) and its changes to `funding_created`, `channel_ready` and `update_add_htlc`; the factory change flow (submessages 6 `factory_change_init`, 8 `factory_change_ack`, 10 `factory_change_funding`, 12 `factory_change_continue`, 14 `factory_change_locked`, and the batched `commitment_signed` around them); the early-warning time.

**From slice 2,** the channel engine may use `channel_in_factory` to open each member's channel on its leaf, and the change flow for every change that moves a channel's funding outpoint, which a layer update does for every channel below it (`safety-rule.md` section 4). The multiparty round that produces the new tree stays a factory message, as bLIP-56 intends ("the plugin MAY use `factory_piggyback` messages to exchange the necessary cryptographic data"). What `factory_instance_id` is for Gazpacho (the lobby identifier, or a digest of the funding outpoint) is decided then **(open)**.

**Gaps, for later amendment proposals** (nothing is to be posted; the owner decides):

1. **Taproot channel nonces.** The change flow reuses splicing's `commitment_signed` with `batch`, one signature per funding outpoint. Lightning's taproot channel format, which Gazpacho uses, signs commitments with MuSig2 and needs nonces per commitment and per outpoint. bLIP-56 predates that format and does not say how nonces for post-change outpoints are exchanged (around `factory_change_funding`, and on `channel_reestablish`). Review 2's N9 is the same problem from the round's side.
2. **Factory creation and multiparty rounds** are not covered; bLIP-56 handles two-party channels inside a factory and leaves everything multiparty to the plugin payload. That is by design, and it is why sections 4 to 7 exist; it also means two implementations of "SuperScalar/1" agree only if they share this payload format.
3. **The even message type.** 32800 is even, so a node that does not know it closes the connection (BOLT 1), and it may only be sent after the feature bit is negotiated. Our native type is odd so that it can be sent to anyone and ignored by those who do not understand it. The adapter therefore depends on the negotiation of 10.1; the native carrier does not.
4. **The "forget a channel" instruction.** bLIP-56 lets the plugin tell the node to forget a channel at any time, after which the node "MUST treat the forgotten channel as successfully closed with deep confirmation" and should erase its revocation data. For Gazpacho that is safe only when every anchor of that channel is dead in the sense of `safety-rule.md` C4(d). The channel engine must never issue it otherwise, and the amendment should say that the plugin carries this duty.
5. **Numbers reserved only in the open pull request.** 32800, bits 270/271 and TLV 65600 appear in the pull request's change to bLIP 2, not in the merged registry (read on 2026-11-11). They may change before merging **(open)**.
6. Smaller: a second `supported_factory_protocols` on one connection is unspecified (this document reads it as replacing the first); the relation of `factory_early_warning_time` to a factory's exit time is not stated.

## 11. Test vectors

Computed by `tools/spec-vectors.py`. **All keys are test keys** derived from public strings (`terms.md` section 11). Never use them for coins. M1 and M3 changed after review 3, because they depend on T1's digest; M0 and M2 did not.

**M1. A `ready` for the lobby of vector T1 at the values of T2, without a ready check.** Member 1's contribution key `024322bd904fa9770421b0b48f08e961d473f3ee9a36a5bc85fa3cac30fa2e15ae`, factory key `0223a26c411e719d542783e3bb05fa00a467fb73227d495ab89734fef0ecec3974`, auxiliary randomness 32 zero bytes. Regenerated 2026-11-17 for BD: the `ready` now carries records 12 and 14. `binding` and `bind_by_contribution` are the values draft 2 printed; draft 2's `bind_by_factory` no longer exists.

```
binding               = 47cc4207f628d147d528abc4dfab2c393e208dfcfa550789540bddd09259007e
bind_by_contribution  = 20e17a88512a7899a72ecfa56bc456a12a71012cc2a1f2b5b77bc2c4143b3eb8
                        676168a973998b2fdb71d2d8284b9a9e0adf8f2927815ae965398cf4c8184813
msg_hash              = 35296630cb14a6dec24fa4750eda07d6fcd7c20978537e5d68e079360c5d1994
Lightning message, 281 bytes (type, protocol, kind, scope, records 2, 4, 6, 12, 14, 240):
ce37 677a6601 0016 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
0220 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
0404 00000001
0620 d1db6ddfd5a2c12ae197036f285457ae6ceaf468c2a47fb71691dde4b1153942
0c21 0223a26c411e719d542783e3bb05fa00a467fb73227d495ab89734fef0ecec39
     74
0e40 20e17a88512a7899a72ecfa56bc456a12a71012cc2a1f2b5b77bc2c4143b3eb8
     676168a973998b2fdb71d2d8284b9a9e0adf8f2927815ae965398cf4c8184813
f040 c9aeb5be67136054edb4f5870f539aaf15cf2b4e9e4f6b3da9055cc6294c13fc
     28bd272cb8dad7914e7283c1057bd7514d8657ebbf4a9b23852ccc5b0980ca55
```

**M2. Splitting.** A body of 76,800 bytes (the bytes 0 to 255 repeated 300 times) of kind 68 becomes 2 parts: 65,000 and 11,800 bytes of data, Lightning messages of 65,096 and 11,896 bytes. `transfer_id = fcb2c91358d5559e25feace2ed8a1562324ec95032f4c514435b5bd2f152a668`.

**M3. M1 through the bLIP-56 adapter** (section 10). Same signature as M1; 319 bytes:

```
8020 0004                    type 32800, factory_piggyback
00 20 c3a082d0fcb768d76999f4f8ad672f7110fbef6a13a1697686c7073961c842f1
                             TLV 0: factory_protocol_id = SHA256("SuperScalar/1")
fd0400 fd0113                TLV 1024, length 275: M1 without its type and tag
  0016 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
  0220 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
  0404 00000001
  0620 d1db6ddfd5a2c12ae197036f285457ae6ceaf468c2a47fb71691dde4b1153942
  0c21 0223a26c411e719d542783e3bb05fa00a467fb73227d495ab89734fef0ecec39
       74
  0e40 20e17a88512a7899a72ecfa56bc456a12a71012cc2a1f2b5b77bc2c4143b3eb8
       676168a973998b2fdb71d2d8284b9a9e0adf8f2927815ae965398cf4c8184813
  f040 c9aeb5be67136054edb4f5870f539aaf15cf2b4e9e4f6b3da9055cc6294c13fc
       28bd272cb8dad7914e7283c1057bd7514d8657ebbf4a9b23852ccc5b0980ca55
```

M2's two parts are 65,134 and 11,934 bytes through the adapter. `supported_factory_protocols` naming only our id is 40 bytes: `8020 0002 fd0200 20 c3a082d0…61c842f1`.

**M4. The host's `cancel` of T1's lobby with reason 5**, the host could not fund it by the deadline (6.10). Signed by the host's test key; 110 bytes:

```
signed hash = e3b33a2a4d8309214228413c8639024f972669984f877500f67cf9bed5a0c6a7
ce37 677a6601 0022 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
0202 0005
f040 82dd1591760bcd62361b9608ac5e7cd35901f41ba229b2efb4890409d1856c7bd2
     1470570b9fcdd2aa050d1c79b1d253971d3d9371581f6009aa705d395aaf38
```

**M5. The host's invitation to T1's lobby** (6.11; join record 9; piece invite1, 2026-12-23): `invite_id` the bytes 1 to 16, `expires_at` 1,794,441,600 (T1's deadline), signed by the host's test key, auxiliary randomness 32 zero bytes. `tests/lobby/test_lobby_invite.c` checks the engine's hash and a signature it accepts against these bytes; 88 bytes:

```
signed hash = TH("gazpacho/invite", scope || invite_id || u64(expires_at))
            = 09556ce827a06fe7e9f6c106b403faddcca1e76a83ae19aed8a7db6c080bf9a6
0102030405060708090a0b0c0d0e0f10 000000006af50180
35383e979afc0f4d8822541cedb005978f03f7717ffb639d841d8f8370c0313b
aa43642571b970f436fdf021ee364b5982d7aafa83c0bec5fc991ee3568b9e8b
```

## 12. Tests

Decoders are generated from the tables in this document (`DESIGN.md` section 8), and every decoder is fuzzed.

**Encoding**
1. Every vector in section 11 encodes and decodes to the same bytes.
2. Round trip of every kind with every optional record present and absent.
3. Non-minimal BigSize type or length; types repeated or decreasing; length past the end; empty stream where records are required: each refused.
4. Unknown even record in each kind: refused. Unknown odd record: skipped, and covered by the signature (a changed odd record fails the signature).
5. A record after 240: refused. Record 240 missing from a signed kind: refused.
6. Each fixed-size field one byte short and one byte long; a list one byte off a whole entry; a list above its bound.
7. Unknown even kind: refused. Unknown odd kind: ignored and the connection kept. Wrong `protocol`: ignored with one warning. A kind in the wrong direction: refused (a discovery kind 128 to 159: ignored, connection kept).
8. A message of exactly 65,535 bytes is accepted; the sender never builds one larger.

**Splitting**
9. Parts in order, reverse order and random order reassemble. A message just under the limit is not split; one byte over is split into 2.
10. `count` inconsistent with `total_len`; `index` ≥ `count`; a short middle part; a long last part; `total_len` above 1 MiB; `inner_kind` 2: each refused.
11. The same part twice: ignored. The same index with different data: refused. A wrong `transfer_id` at completion: refused.
12. A new transfer while one is open: the old one dropped. A connection dropped mid-transfer: nothing kept; the resent whole message is accepted.
13. A host receiving a `part` from a member: refused.
14. Memory: a peer that opens a transfer and never finishes holds at most 1 MiB, released on disconnect.

**Lobby, honest**
15. One host, three members: hello, terms, join, ready, ready check, start, round, funded, active. Twice in a row from a clean start.
16. The host moves the joining fee inside its range; a member whose limit covers the whole range stays ready; a "fits only now" member is unreadied when the value leaves its limit.
17. A member restarts in every lobby state and reconnects with the same derived key: it finds its seat, and receiving every lobby message again changes nothing.

**Lobby, hostile**
18. Terms signed by a key other than the pinned one; scope not equal to the outer digest; chain not the member's own network; current value outside its range: each refused, nothing saved.
19. Two different current records with the same version: the member leaves with both as evidence.
20. A new version after the first ready check: the member leaves with evidence.
21. `ready_check` with values other than the latest accepted: the member fetches terms and does not answer with the unchecked values.
22. A first `ready` with another seat's factory key (present or past, BD1), the host's factory key, or a bad `bind_by_contribution`: refused. A `join` carrying record 2, 4 or 6: refused.
23. A `ready` naming an old version during a version change: seat stays Joined; never counted ready for the new version.
24. A stale `check_id`: not counted in the current check.
25. `hello` flood: answered at most once a second; closed after 20 ignored.
26. A `start` that names a check the member did not answer: ignored.

**Round, honest and hostile**
27. Every message of section 7 dropped, delayed, duplicated and reordered at each step (`signing-round.md` section 16, test 2).
28. Host's `round_id` differs from the member's rebuild: member sends reason 2 and saves nothing that lets it contribute.
29. A proposal whose frozen digest differs from the member's: refused before saving.
30. Duplicate participant keys; a participant without a valid binding; the member's pair missing or twice; its factory key beside another contribution key, or its contribution key beside another factory key: refused (BD4).
31. A second `round_all_nonces` with one nonce changed: rejected, kept as evidence. The member's own nonce changed: abort reason 5.
32. A member sends two validly signed different nonces for one item: the host removes it and the evidence verifies with a separate checker.
33. A bad partial signature: the host names that member; the evidence verifies; an honest member cannot be framed.
34. `round_abort` sent to a member after it sent partial signatures: in Signed, or holding the last tier's result before `round_complete`, the round becomes Unfinished (never Aborted), with no abort sent back and exactly one Retry to the lobby; in Unfinished nothing changes and its reason stays; an abort not signed by the host, signed by another key, or on another link changes nothing.
35. A host that never sends `round_complete`, or never funds: the member loses nothing and stays watching; at the unfinished or funding deadline the round is Abandoned; when an input of `funding_tx` is spent elsewhere and buried, the round is Dead. Neither blocks the next attempt (C10).
36. The host funds before every ack: caught by the simulator's H1 invariant. An ack with a wrong `held_digest`: the host does not count it.
37. Each proposal parameter of 7.2 changed in turn on one member's copy (end height, anchors, fee, delay, one node hash, fixed levels, K, layer step and states, funding amount, funding script, funding transaction): the member's identifier differs, or its check refuses, before any partial signature. A proposal carrying record 26: refused.
38. A funding script that is not the BIP 86 key of the ordered aggregate, with everything else consistent: refused.
39. A tree in which a node with index 512 or more carries a spare-liquidity hash: refused while the imported hash limit stands. A Slice 1 proposal with any hash: refused.
40. Two nonces for items with the same index in different tiers cannot occur: indices are unique in a round, and the tier is inside the signed nonce hash. A test builds a two-tier round and checks that no two signed nonce hashes of one member coincide.
41. A failure in the partial-signature step, then a retry: the host uses a new funding outpoint; a retry on the old outpoint with another tree is refused with reason 11 (review 2, N6).
42. A member whose round is Unfinished reconnects and sends `round_status_request`: it receives the saved tier result and `round_complete` byte for byte, and acks.
43. A `join` whose contribution key is a key of either kind of another seat, present or past: refused. A `ready` whose `bind_by_contribution` fails: refused.

**bLIP-56 adapter (when built; not slice 1)**
44. Vector M3 maps to M1 and back, byte for byte, and M1's signature verifies on the message rebuilt from M3.
45. Carrier choice for each row of the table in 10.1, including a peer with bit 271 and an empty list, and one with bit 271 whose list lacks our id: the native type is used.
46. A `factory_piggyback` without TLV 0 or TLV 1024, or with an id we did not advertise: `warning` and close.
47. A message with records of 65,458 to 65,495 bytes: whole natively, in parts through the adapter; the same message is read either way.
48. A message saved on a native connection is resent on an adapter connection after a reconnect, and the other way round: the receiver sees identical native bytes.
49. A slice 1 build never sets bit 271 and never sends type 32800.

**Crash**
50. Member crashes after saving the round identifier and before sending nonces; after sending nonces; after saving the exposure and before sending partial signatures; after the tier result and before the ack. On restart: reason 3 where it holds no nonces; the saved partial signature bytes resent where it has them; never a second contribution to one identifier.
51. Host crashes at each step: a new attempt with a new `host_random`, so a new identifier, and a new funding outpoint if any partial signature had been released.
52. A member restored from a backup older than an unfinished creation round receives that round's proposal again, and a second tree on the same outpoint: both refused with reason 12, because neither names its current key; no second nonce is signed for the old identifier (review 2, N1, test 4b).
53. A second `round_propose` with a saved `round_id` and other `check_id`, deadlines or attempt, sent to a member in Nonces sent: the same `round_nonces` bytes are resent, no new nonce is generated, and the copy is kept as evidence (F10).
54. The connection drops between `start` and `round_propose`, and the member restarts: after `hello` the host resends the saved `start`, the member takes part. With `start` withheld, a signed proposal for the answered check is still accepted (F9).
55. A member reconnects while the host still collects partial signatures: it resends its saved `round_partial_sigs`, and the round completes (F26).
56. A seat loops `ready`/`unready` and `leave`/`join` as fast as it can: the host's journal grows by at most the stated limits (F13).
57. BD: a member joins with its signing gate closed and no access to the seed. The wallet derives no factory key until the first `ready`, and the `join` carries no key and no signature.
58. BD1: a second `ready` of a seat with another factory key is refused, and the seat keeps its first. A seat that left and joins again with the same contribution key keeps its factory key. A new seat that claims the factory key of a seat that left is refused.
59. BD2: a restore between `join` and the first `ready`. The old seat sends no `ready`; the member joins again with a key of the new epoch.
60. BD3: a crash after `seat_key` is saved and before `ready` is sent. After the restart the same factory key and the saved `bind_by_contribution` (`seat_key` field 10) are sent, byte for byte. Also: `ready`, `unready`, then `ready` for a new version sends the saved bytes with no seed and no new signature; a host given a different valid signature over the same `binding` accepts it and keeps the first it saved, and one over another `binding` is refused. A crash before the save: nothing was sent, and the restart derives the same key.
61. BD5: the factory key derived at signing differs from `seat_key` (for example, a different passphrase at Ready): `round_abort` reason 12, and no nonce is sent.
62. BD6: a lobby with Joined seats that never sent `ready`. None of them is sent a `start` or placed in a participant list. The same for standby seats and understudies.
63. BD5a: under AT_JOIN, a later `ready` with a passphrase that derives another factory key: no `ready` is sent, `seat_key` is unchanged, and the user is told.
64. BD2 (stale seat): a restored member holding a seat of an older epoch connects to nothing and sends nothing for it, `leave` included.
65. Spare rule (B0-3; `terms.md` 12, tests 21 to 29 assert the amounts). A design-2 proposal without record 52, with record 52 = 0, or with record 52 = 2: refused with reason 9, no nonce sent and nothing saved. An INTERIM proposal carrying record 52 = 1: refused with reason 9. A purpose-4 proposal carrying record 52: refused with reason 9. A T1-4 design-2 proposal with record 52 = 1 and `funding_amount` 407,019: accepted and signed; the same proposal with `funding_amount` 804,835 (rule 0's): refused with reason 9.

## 13. Open points

1. Closed: **feature bit.** The factory messages need none; the adapter (section 10) uses bLIP-56's bit 271. Discovery uses one bit of our own, `factory_capable` (candidate 448/449, sent odd 449), set in `init` by every build that includes discovery (section 2; `discovery.md` section 3, rule 1); a build without discovery sets no bit. There is no separate hosting bit.
2. **Custom type collisions** with unregistered experiments: check the list BOLT 1 points to, and consider registering 52791 in bLIP 2.
3. **Member key derivation path**: proposed in section 2 (`docs/notes/contract-v2.md` section 13), owner to confirm; the wallet's functions and vectors follow. Its inputs were already settled: seed, restore epoch (31 bits, a hardened BIP 32 index) and key index.
4. Closed: Slice 1 signs the tree only (`signing-round.md` section 15).
5. Closed: `round_ack` and `round_status_request` match `signing-round.md` draft 4.
6. **Evidence encoding** in `round_abort`, and parts from members once evidence exists.
7. **`all_partials`, `payouts`, `penalties`**: encodings, and making them even when defined.
8. **The host's own binding**: the host is a participant with its own factory key. This document makes the host's long-term key (its contribution key) sign a binding to it, like any member's contribution key; the factory key signs nothing else (BD). Confirm.
9. **Using the BOLT 8 key for BIP 340 signatures.** Lightning already signs with node keys (BOLT 7 with ECDSA, BOLT 12 with BIP 340). No proof was looked for that ECDH in Noise and Schnorr signatures under one key are safe together. A separate host signing key bound by a statement is the alternative.
10. **Signers chosen in order of joining** (6.9) is a simple fair rule, not decided.
11. **Rate and size limits** (one status a second, 4 lobbies, 20 hellos, 4 scope-zero answers a second, 10 seat changes per 10 minutes, 4 × target seats) are first guesses to be measured. Known weakness (confirmation review): seats cost nothing and a member key is fresh per connection, so one peer can use up the lobby-wide seat cap (32 creations for T1) in about half a minute and block joining. Money is not at risk; liveness is. It ties to the open owner question of a seat cost or deposit; until then a host may run invitation-only lobbies. Known weakness of the creation limit (review A of PR 30, S4): keys cost nothing, so one outsider joining and leaving with new keys can spend the 4 × `target` creations in about as many seconds, after which the lobby seats nobody; counting creations per address or per connection age, or exempting keys that readied, would close it.
12. **bLIP-56.** Read in full on 2026-11-12 from the open pull request; the native envelope is kept and bLIP-56 is an adapter (section 10). Its numbers are reserved only in the open pull request, and its gaps (10.5) are candidates for amendment proposals at the owner's decision; nothing is to be posted on the pull request.
13. Closed: the parameter table (7.2) follows `signing-round.md` draft 4 section 4.1. Lobby-constant values stay proposal fields; the fee rule is `terms.md` section 4.2's.
14. **The distribution transaction** is not signed in Slice 1 and the host recovers its coins by its timeouts (`safety-rule.md` section 12) — **proposed, owner to confirm**. Record 44 is reserved and even.
15. Closed: both digests are in the round identifier (`signing-round.md` section 3).
16. **The 512-node limit** comes from a defect in the import (N13.3). It matters only when the optional hashlock penalty is on (`use_hashlock_poison`; SuperScalar's reply of 2026-11-12, `docs/handoff/README.md` requests 3 to 6): then it caps a factory at roughly 128 members until fixed upstream (their pull request 486). Without the penalty this cap does not apply; the other limits of `signing-round.md` section 12 still do. Slice 1 sets no hashes and needs only four participants.
17. **The funding transaction travels in `round_propose`**, not in `round_complete` as review 2 N16 suggests, so the txid is checked before any contribution.
18. Closed: **the protocol id** is SHA-256 of "SuperScalar/1", decided (owner, 2026-11-12) (10.3); superscalar-cln currently uses a different value and will be updated. Still open: renaming the tags and switching signed preimages from the 4-byte tag to the 32-byte id, in one change (4.3).
19. **`factory_instance_id`** for slice 2's `channel_in_factory`.
20. **Pending: a per-member capacity in the proposal** (SuperScalar's reply to request 7, 2026-11-12). Section 7.2 will carry each member's capacity and each member will check its own (`terms.md` open point 6). Not written yet.

## 14. Channel messages (Slice 2)

(SL2-A5b, 2026-12-08; built on tentative owner decisions (2026-12-07); not itself reviewed. `channel.md` open point CN-OP-1. The meaning of every field is `channel.md`'s, and BOLT 2's where `channel.md` keeps it; this section fixes only numbers and encodings.)

### 14.1 Carrier, scope and the rules every channel message follows

- **Kinds** 1024 to 1052, even, in the native channel range of `PROTOCOL.md` 10.1 ("Channel inside a factory, native carrier"). Kinds 1054 to 1060, even, are the wider-network messages (14.11, Slice 5); 1062 is `claim_rung_sigs` (14.12, release gates, TENTATIVE: D-ce2-8); 1053, 1061 and 1063 to 1151 stay reserved. They travel in type 52791 like every factory message, on the member's per-lobby connection (its contribution key, 2).
- **`scope`** is the lobby identifier of the factory the channel is in. Record 2 of every channel message is `channel_id`. In 1.0.0 that is the leaf transaction's txid, since BOLT 2's "funding txid XOR output index" with index 0 is the txid itself (`channel.md` CN-1, CN-6). A solo tree's channel can be another output of its transaction: its `channel_id` is then not a txid (`channel.md` CN-1a, CN-1d). A receiver refuses a channel message whose `channel_id` is not a channel of that scope.
- **Unsigned as messages** (no record 240): the BOLT 8 link authenticates the sender, as in BOLT 2. The signatures inside (`partial_signature_with_nonce`, `htlc_signatures`, the revocation secret) are what the channel relies on.
- **Never split** (5): the largest, `update_add_htlc` with its 1,366-byte onion and `commitment_signed` with 24 HTLC signatures, are below 2 KB.
- **Direction.** A kind sent in the wrong direction is refused (4.1). "Either" kinds go both ways.
- **Duplicates, order and retransmission** are BOLT 2's ("Message Retransmission"), as `channel.md` 12.1 applies them. They are not section 8's lobby rules: an update message is a change, not a state, and is applied once, in order. After a reconnection only `channel_reestablish` decides what is resent.
- **Units.** Amounts in millisatoshis where BOLT 2 uses them (`amount_msat`). Commitment outputs are whole satoshis, the msat part rounded down as BOLT 3 does [U]. Fee rates in satoshis per 1,000 vbytes (`commit_feerate`), not BOLT 2's `feerate_per_kw`: the whole of Gazpacho counts in vbytes (`channel.md` 6.2).
- **Sizes.** `point`: 33 bytes, compressed. `sig`: 64 bytes, BIP 340. `nonce`: 66 bytes, a MuSig2 public nonce (BIP 327). `psig_nonce`: 98 bytes, a 32-byte MuSig2 partial signature followed by the signer's 66-byte public nonce (simple taproot channels' `partial_signature_with_nonce` [S: groundwork 1.1]).

| Kind | Name | From → to | `channel.md` |
|---|---|---|---|
| 1024 | `open_channel` | host → member | 8.2 |
| 1026 | `accept_channel` | member → host | 8.2 |
| 1028 | `funding_created` | host → member | 8.2 |
| 1030 | `funding_signed` | member → host | 8.2 |
| 1032 | `channel_ready` | either | 8.2 |
| 1034 | `update_add_htlc` | either | 9.1 |
| 1036 | `update_fulfill_htlc` | either | 9.1 |
| 1038 | `update_fail_htlc` | either | 9.1 |
| 1040 | `update_fail_malformed_htlc` | either | 9.1 |
| 1042 | `update_fee` | host → member | 6.2 |
| 1044 | `commitment_signed` | either | 9.1, 5.2 |
| 1046 | `revoke_and_ack` | either | 9.1, 10.1 |
| 1048 | `channel_reestablish` | either | 12.1 |
| 1050 | `update_refused` | member → host | 7.4 |
| 1052 | `close_request` | member → host; host → member only after the host's restore (14.9) | 13.1; 12.3; `exit.md` CH-21 |

BOLT 2's `shutdown`, `closing_complete`, `closing_sig`, `tx_*` and splicing messages have no kind: there is no channel-level close or splice in 1.0.0 (`channel.md` 13.1, D21).

[MILESTONE-ONLY] MT-25, No cooperative close of a channel's output; `close_request` answered by forcing. Here: no channel-level close or splice message. Real 1.0: early leave: pay out over Lightning (a), `close_request` with a cooperative answer (c1), a departing output at rotation (c2). Designed: `docs/full-scope/01-early-leave.md` 4.4.

### 14.2 Opening

**`open_channel` (1024), host → member.**

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes. Equal to the member's own computation (CN-1) |
| 4 | `revocation_basepoint` | `point` | Yes |
| 6 | `payment_basepoint` | `point` | Yes. The host's static `to_remote` key on the member's commitments (`channel.md` 4.3) |
| 8 | `delayed_payment_basepoint` | `point` | Yes |
| 10 | `htlc_basepoint` | `point` | Yes |
| 12 | `first_per_commitment_point` | `point` | Yes |
| 14 | `second_per_commitment_point` | `point` | Yes (`channel.md` 3.3: the first two at opening) |
| 16 | `anchor_key` | `point` | Yes. `A_h` (3.2) |
| 18 | `next_local_nonce` | `nonce` | Yes. The host's verification nonce for its commitment 0 |
| 20 | `to_self_delay` | `u16` | Yes. `W_host` |
| 22 | `commit_feerate` | `u32` | Yes. sat/kvB, at least R (CN-15) |
| 24 | `max_accepted_htlcs` | `u16` | Yes. At most 12 (7.5) |
| 26 | `max_htlc_value_in_flight_msat` | `u64` | Yes. The host's limit on payments the member offers |
| 30 | `penalty_terms` | 5 to 41 | Yes. The host's own ladder for its penalties against the member's commitments: `R_rungs` (`u8`), then one rate (`u32`, sat/kvB) per rung, rising. Under `channel.md` 10.3a's ladder profile (2026-12-17) exactly 17 bytes: `R_rungs` = 4, then 10,000, 20,000, 50,000 and 200,000; the member (reader) refuses any other bytes, the one-rung profile's 5 among them. The encoding allows up to 8 rungs for a later profile |
| 32 | `fwd_delta` | `u16` | Yes. The host's forwarding delta (`payment.md` PM-7), at least H18's largest value. As built (B9c, D-b9c-2): exactly H18's value for the factory's deepest leaf |
| 34 | `channel_reserve_satoshis` | `u64` | Yes. **0**: the host imposes no reserve on the member (7.1) |
| 36 | `host_force_by` | `u32` | Yes. The host's `host_force_by(m)` for this member, a height (`exit.md` 4.4), from its `force_plan`. The member refuses no value for its date: it clamps its L8 to its own bound (`docs/notes/d2-open.md` 8, SD-1; fix round 1, revbsa L-1, which withdrew a refusal) (SL2-B9 spec pass, 2026-12-12). **As built (B9c, 2026-12-28; D-b9c-1, a departure):** in a factory's channel a value other than the factory's own is refused, and the clamp stays |
| 38 | `host_stop_credit` | `u32` | Yes. The host's `host_stop_credit(m)`, a height. The member's L8 uses the earlier of this and its own bound (SD-1). As built (B9c, D-b9c-1): refused when it is not the factory's own |

**`accept_channel` (1026), member → host.**

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `revocation_basepoint` | `point` | Yes. CH-18's family (`docs/notes/keys.md` 12) |
| 8 | `delayed_payment_basepoint` | `point` | Yes |
| 10 | `htlc_basepoint` | `point` | Yes |
| 12 | `first_per_commitment_point` | `point` | Yes |
| 14 | `second_per_commitment_point` | `point` | Yes |
| 16 | `anchor_key` | `point` | Yes. `A_m` |
| 18 | `next_local_nonce` | `nonce` | Yes |
| 20 | `to_self_delay` | `u16` | Yes. W, at least the member's own minimum (CH-15) |
| 24 | `max_accepted_htlcs` | `u16` | Yes. At most 12 |
| 26 | `max_htlc_value_in_flight_msat` | `u64` | Yes. L4 |
| 30 | `penalty_terms` | 5 to 41 | Yes. The member's own ladder (CN-D14). Under `channel.md` 10.3a's ladder profile (2026-12-17) exactly the 17 bytes of the host's record 30 above (the payment-output penalty's one rung is the profile's, not a term); the host (reader) refuses any other bytes |
| 34 | `channel_reserve_satoshis` | `u64` | Yes. `host_reserve` (`channel.md` 7.2): exactly the seat's `join` record 10, 0 when that record was absent (OD-16 (b), 2026-12-13; `terms.md` 4.2a "The opt-in host reserve"; `docs/design-2026-12/SPARE-LIQUIDITY.md` 6). Sent after every partial signature, so the host never aborts on it; a value other than record 10 is saved as evidence and routed by the larger |
| 36 | `to_remote_key` | `point` | Yes. K, the CH-16 receive-chain key the member's output on the host's commitment pays to (4.3). Record 6 is **absent** from the member: K is not a basepoint and is never tweaked (UNCLEAR, changes section) |

**`funding_created` (1028), host → member; `funding_signed` (1030), member → host.**

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `psig_nonce` | 98 | Yes. The partial signature on the other side's commitment 0, with the signing nonce (CN-10) |

Commitment 0 has no payment, so no HTLC signature. The member journals S5 (`channel.md` 9.4: its commitment 0 complete, the host's partial signature on it verified, and the `funding_signed` bytes) before it sends `funding_signed`. (It said "and before its first partial signature in the creation round", which `channel.md` 8.1 contradicts: the exchange starts only after every partial signature. The channel index is reserved in that slot instead, `journal.md` 9.2 `channel_index`; SL2-B9 spec pass, 2026-12-12.)

**Order, and no resends** (SL2-B9 spec pass, 2026-12-12; fix round 1, 2026-12-13, revbsa H-1; `docs/notes/d2-open.md` 5 and 6). The opening's messages go strictly in the order 1024, 1026, 1028, 1030. One out of order, or a second, different 1024 for one channel, is refused, and the opening fails (inside the creation round: `safety-rule.md` H9; reason 131). Commitment 0 is signed only in 1028 and 1030: a `commitment_signed` (1044) that would complete commitment 0 is refused, and 1044 starts at commitment 1, after both sides have sent `channel_ready`. 1024 and 1026 carry verification nonces that live in memory only (`channel.md` CN-7), and 1028 and 1030 are partial signatures against them. So once 1024 has been sent, a restart, a lock or a reconnection of either side before both commitment 0s are journaled fully signed (CN-8) **aborts that opening**. No opening message is resent after it, no nonce is recreated, and the channel is never opened again (the next attempt opens a new channel with a new index). Within one connection no resend is needed. **An `open_channel` that names no opening the member waits for** (before its partial signatures, another round, scope, leaf or key, a retired reservation, a round it refused) is dropped with no answer: it is not this opening's message, so it cannot end it (D-b9b3-4).

### 14.3 `channel_ready` (1032), either

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `next_per_commitment_point` | `point` | Yes. As BOLT 2 |
| 6 | `next_local_nonce` | `nonce` | Yes. The verification nonce for the sender's commitment 1 |
| 8 | `alias` | 8 | From the host: yes; from the member: absent. `alias(ch)`, a random short channel id the host never reuses, which the payee writes into its invoices' route hint (`payment.md` PM-2) |

Sent when `channel.md` 8.2 allows. Payments start after both sides have sent it.

**When, and how often** (2026-12-30, SL2-B9 B9b; tentative, D-openpart2-1). For a channel opened in its creation round, `channel_ready` answers the other side's `channel_reestablish` (1048) at every re-establishment where both sides are at commitment 0: first once the factory is Live, and again on a later connection until commitment 1. Each side sends its 1048 once a connection, as soon as its own factory is Live. A 1048 that comes before that is kept, the latest only, and taken after the own one. A 1032 is kept in the same way when the own 1048 is out and the funding was reorganised away before the 1032 came; it is taken once the funding is buried again. Everything else that comes before is dropped, but for `close_request` (14.9). Record 4 is the point, and record 6 the nonce, that the sender's 1048 of the same connection stands for; another point or nonce, or a second 1032 for one 1048, is not taken. Record 8 is the same for the life of the channel: a member keeps the first one it takes, and does not take a 1032 with another, with 0, or with one another channel of its has. Record 8 from a member is malformed.

### 14.4 Updates

| Kind | Type | Field | Size | Required |
|---|---|---|---|---|
| `update_add_htlc` (1034) | 2 | `channel_id` | 32 | Yes |
| | 4 | `id` | `u64` | Yes. BOLT 2's HTLC id, counted per sender from 0 |
| | 6 | `amount_msat` | `u64` | Yes |
| | 8 | `payment_hash` | 32 | Yes |
| | 10 | `cltv_expiry` | `u32` | Yes. Below 500,000,000 (a block height); a receiver treats a larger value as a protocol violation and fails the channel (`channel.md` 13.3), as BOLT 2 requires [U] |
| | 12 | `onion_routing_packet` | 1,366 | Yes. BOLT 4 (`payment.md` PM-6) |
| `update_fulfill_htlc` (1036) | 2, 4 | `channel_id`, `id` | 32, `u64` | Yes |
| | 6 | `payment_preimage` | 32 | Yes |
| `update_fail_htlc` (1038) | 2, 4 | `channel_id`, `id` | 32, `u64` | Yes |
| | 6 | `reason` | 292 to 4,096 | Yes. BOLT 4's encrypted failure: a 32-byte HMAC, then the failure message padded to at least 256 bytes with its length and padding-length fields [U: BOLT 4, "Returning Errors"; SL2-C4a] |
| `update_fail_malformed_htlc` (1040) | 2, 4 | `channel_id`, `id` | 32, `u64` | Yes |
| | 6 | `sha256_of_onion` | 32 | Yes |
| | 8 | `failure_code` | `u16` | Yes. With BOLT 4's `BADONION` bit set |
| `update_fee` (1042) | 2 | `channel_id` | 32 | Yes |
| | 4 | `commit_feerate` | `u32` | Yes. sat/kvB, within `channel.md` CN-15's bounds |

### 14.5 `commitment_signed` (1044), either

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `psig_nonce` | 98 | Yes. The sender's partial signature on the receiver's next commitment, with its signing nonce (CN-10). BOLT 2's 64-byte `signature` field has no record: under MuSig2 it would be all zero (`channel.md` 9.1) |
| 6 | `htlc_signatures` | 64 each, 0 to 24 | Yes (empty when there is no payment output). One BIP 340 signature per HTLC transaction of the receiver's commitment, in output order, under `SIGHASH_ALL`, sent without the sighash byte: the receiver appends 0x01 (CN-12) |

A receiver refuses a count that differs from the number of untrimmed payment outputs of the commitment it built itself.

### 14.6 `revoke_and_ack` (1046), either

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `per_commitment_secret` | 32 | Yes. The secret of the sender's commitment being revoked |
| 6 | `next_per_commitment_point` | `point` | Yes |
| 8 | `next_local_nonce` | `nonce` | Yes. The verification nonce for the sender's next commitment (`channel.md` 9.1: one entry; the funding txid is `channel_id`, or in a solo tree the transaction of `channel.md` CN-1d) |

### 14.7 `channel_reestablish` (1048), either

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `next_commitment_number` | `u64` | Yes. As BOLT 2 |
| 6 | `next_revocation_number` | `u64` | Yes. As BOLT 2 |
| 8 | `your_last_per_commitment_secret` | 32 | Yes |
| 10 | `my_current_per_commitment_point` | `point` | Yes |
| 12 | `next_local_nonce` | `nonce` | Yes. **Freshly drawn**; every secret nonce held for the channel erased first (CN-9) |

A restored wallet never sends it for a pre-restore channel (`channel.md` 12.3, CH-21); it sends `close_request`.

### 14.8 `update_refused` (1050), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `update` | `u8` | Yes. 1 an `update_add_htlc`, 2 an `update_fee` |
| 6 | `id` | `u64` | Yes for 1 (the HTLC id); absent for 2 |
| 8 | `limit` | `u16` | Yes. Which check failed: 1 to 10 for L1 to L10 (`channel.md` 7.3; 21 for L2a), 11 CN-15a (the commitment's own rate or its anchor), 12 CN-15's `update_fee` bounds |

The host removes the update from both commitments and re-sends `commitment_signed` for the same number (`channel.md` 7.4). It is not sent again after a reconnection: the refused payment is reversed with the connection, and is offered again (`channel.md` 12.1). It is informational for the host: the member's safety is that it never signs the refused update.

### 14.9 `close_request` (1052), member → host, and a restored host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |

Nothing else, by design: CH-21 forbids any commitment or revocation number in it, so the message alone does not say whether the wallet is behind. The host answers by publishing the member's path and its current commitment and pays for it (register row 184; `channel.md` 13.1; `payment.md` 11). Sent again at every connection until a spend of the channel output is confirmed. The member saves it (tip T_req) before telling the person it is accepted, and saves the tip T_sent once, before the first send on a live connection; neither is ever moved. A commitment of that channel the member has not revoked is due confirmed by the tip it received the request at plus `CLOSE_ANSWER_BLOCKS` (`exit.md` 4.3, 4.4, CH-21; Slice 3, 2026-12-12, proposed). No answer message exists: the answer is the confirmed commitment, which the member sees on chain.

**From the host** (2026-12-31, fix458; tentative, D-fix458-1): a host that came back from a backup sends the same message, once a connection, for each channel opened in its creation round that existed before the restore (`channel.md` 12.3). It asks for nothing and sets no date: it says only that the host has stopped the channel. The member stops the channel, saves that and why, pays nothing more into it, shows `channel_not_usable`, and answers nothing. The host publishes nothing because of its own message (`safety-rule.md` H22). Either side takes a 1052 for such a channel at any time after commitment 0, also before `channel_reestablish`, and while the funding is not buried or was reorganised away. When it comes for a channel the signer has not bound yet (an earlier attempt's), it is kept, and the channel is stopped as it is bound. A second one changes nothing.

### 14.10 Test vectors and tests owed

- Vectors (`tools/spec-vectors.py`, section CH-MSG): one envelope of every kind with every record, its bytes and length, including `commitment_signed` with 0 and 24 HTLC signatures and an `open_channel` with `penalty_terms` of 1 rung. One `open_channel` with 8 rungs is kept as an encoding vector, marked "not valid under the Slice 2 profile".
- Tests: an unknown even record, a wrong direction, a `channel_id` of another scope, an `htlc_signatures` count off by one, an `accept_channel` with record 6, one under the Slice 2 profile with `penalty_terms` of 2 rungs, an `open_channel` with `penalty_terms` of 2 rungs, an `update_add_htlc` with `cltv_expiry` 500,000,000, and an `update_fail_htlc` with a 291-byte `reason`. Each is refused and changes no state. A `close_request` with any extra even record is refused, and one with an extra odd record is accepted with the record ignored.

### 14.11 Wider-network messages (1054 to 1060; Slice 5)

(`payment.md` Part 2, 2026-12-15; built on tentative owner decisions (2026-12-07); not itself reviewed. Numbered after 14.1's last kind, 1052, in the reserved 1053 to 1151, checked unused on `main` and every open branch on 2026-12-15. They follow 14.1's rules: type 52791 on the member's per-lobby connection; `scope` the lobby; record 2 `channel_id`; unsigned as messages, with their own signatures inside.)

| Kind | Name | From → to | `payment.md` |
|---|---|---|---|
| 1054 | `ext_quote_request` | member → host | PW-3 |
| 1056 | `ext_quote` | host → member | PW-3, PW-4 |
| 1058 | `ext_invoice_request` | member → host | PW-11 |
| 1060 | `ext_invoice` | host → member | PW-12, PW-13 |

| Kind | Type | Field | Size | Required |
|---|---|---|---|---|
| `ext_quote_request` (1054) | 2 | `channel_id` | 32 | Yes |
| | 4 | `invoice` | 1 to 2,048 | Yes. The BOLT 11 string, ASCII |
| | 6 | `fee_ceiling_msat` | `u64` | Yes. The most the person will pay in fees on this amount, covering `route_fee_limit + host_fee` together (`payment.md` PW-4 step 4); the host may refuse a quote above it |
| `ext_quote` (1056) | 2 | `channel_id` | 32 | Yes |
| | 4 | `payment_hash` | 32 | Yes |
| | 6 | `refusal` | `u16` | Present instead of fields 8 to 22: 1 no route, 2 invoice refused, 3 wider payments paused, 4 outside the host's limits |
| | 8 | `quote_id` | 32 | Yes unless `refusal` |
| | 10 | `amt_out` | `u64` | Yes unless `refusal`. msat |
| | 12 | `route_fee_limit` | `u64` | Yes unless `refusal`. msat |
| | 14 | `host_fee` | `u64` | Yes unless `refusal`. msat |
| | 16 | `cltv_budget` | `u32` | Yes unless `refusal`. Blocks |
| | 18 | `quote_expiry` | `u64` | Yes unless `refusal`. Unix seconds |
| | 20 | `ext_node_id` | `point` | Yes unless `refusal` |
| | 22 | `quote_sig` | `sig` | Yes unless `refusal`. BIP 340 by the host's long-term key over `TH("gazpacho/ext-quote", …)` as PW-3 lists |
| `ext_invoice_request` (1058) | 2 | `channel_id` | 32 | Yes |
| | 4 | `payment_hash` | 32 | Yes |
| | 6 | `amt_ext` | `u64` | Yes. msat, what the payer pays |
| | 8 | `expiry_s` | `u32` | Yes |
| | 10 | `c_m` | `u16` | Yes. The member's own final delta (PM-2) |
| | 12 | `payment_secret` | 32 | Yes |
| | 13 | `description_hash` | 32 | No |
| `ext_invoice` (1060) | 2 | `channel_id` | 32 | Yes |
| | 4 | `payment_hash` | 32 | Yes |
| | 6 | `refusal` | `u16` | Present instead of fields 8 to 16: 1 channel not usable, 2 above what the channel can take, 3 wider payments paused, 4 the node failed |
| | 8 | `invoice` | 1 to 2,048 | Yes unless `refusal`. The node's BOLT 11 hold invoice |
| | 10 | `fee_in` | `u64` | Yes unless `refusal`. msat |
| | 12 | `c_ext` | `u16` | Yes unless `refusal` |
| | 14 | `ext_node_id` | `point` | Yes unless `refusal` |
| | 16 | `invoice_sig` | `sig` | Yes unless `refusal`. BIP 340 by the host's long-term key over `TH("gazpacho/ext-invoice", …)` as PW-12 lists |

**Vectors** (fix round 1 of #264, review rev264 M-2): `tools/spec-vectors.py` section PW prints PW-V3 (1054), PW-V4 (1056) and PW-V4r (1056 with `refusal` 1), PW-V5 (1058) and PW-V6 (1060) as whole messages on the native carrier, and PW-V1 and PW-V2, the two signed byte strings (165 bytes; 115 bytes plus the invoice string), their tagged hashes and the signatures by the host's test key, each with a refused variant (one field changed under the same signature). The invoice strings in them are ASCII stand-ins, not valid BOLT 11.

Tests owed (with the code): each refused with no state change for a wrong direction, an unknown even record, `refusal` together with any of the figures, and a `quote_sig` or `invoice_sig` over other bytes.

### 14.12 `claim_rung_sigs` (1062), host → member (release gates; TENTATIVE)

**Tentative: follows the release-gates draft (#376); the owner's rulings may change it (D-ce2-8 [UNCLEAR]).** Brought in with CE-2 (2026-12-24) so that the code that reads this message does not reach `main` without its text; it restates #376's 14.12 (at `65fa6a3a`) and adds nothing to it but the "As built" paragraph. If #376 merges with other text, the two are reconciled then. (`channel.md` 5.5a; #376's `channel.md` 7.6, RG-11 step 2; `docs/design-2026-12/COVER-1.0.md` 0W.6 and 0W.7, D-cover10-41, ruling 50 assumed. Sent only for a payment the seat's cover terms say is covered. It follows 14.1's rules: type 52791 on the member's per-lobby connection, `scope` the lobby, record 2 `channel_id`, unsigned as a message; records ascending, each once; an unknown even record refused, an unknown odd one skipped.)

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `channel_id` | 32 | Yes |
| 4 | `id` | `u64` | Yes. The HTLC id of the payment the host offered (14.4) |
| 6 | `commitment_number` | `u64` | Yes. The number n of the host commitment that carries the payment at release: the only unrevoked host commitment once L9 holds |
| 8 | `commitment_txid` | 32 | Yes. Its txid, internal byte order; equal to the member's own computation (CN-13's record S1) |
| 10 | `rung_signatures` | 64 each, 1 to 40 | Yes. One BIP 340 signature by **the host's key in the covered payment's 2-of-2 success leaf on n** (`COVER-1.0.md` 0W.6; its key fixed with that leaf when M8 builds it), per rung of the claim ladder of that payment on n, lowest rung first, under SIGHASH_DEFAULT, over each rung as the member builds it (`channel.md` 5.5, with the covered leaf once M8 builds it). A length of 0 or not a multiple of 64, or more than 40 signatures, is refused |

- **When.** There is no request message. **The host sends it when it proposes the payment's release step:** for a covered payment that is irrevocably committed, on a quiet channel (n the only unrevoked host commitment), with no other released payment unsettled on the channel (G1), and that is the next to release (the lowest HTLC id among the pending, irrevocably committed, unreleased payments; D-gatespec-20). It sends one for that (payment, n), and again only if the payment's commitment changes to a new number before its release. A covered payment waiting its turn under G1 is waiting, never cover denied: the member's T_cov (60 s, #376) runs only from the moment the payment's turn comes at the member, and the member withholds the fulfil until a valid 1062 arrives.
- **The member's checks** (G2, extended; `channel.md` CE2-3). Refused, with no state change: a 1062 received by the host's side (wrong direction); an `id` that is no pending payment the host offered; a payment the seat's terms do not cover, or one trimmed on n; a `commitment_txid` other than n's as the member co-signed it; a count other than the number of rungs of the ladder the member builds itself; any signature that does not verify against its own rung by the cover key. A refused 1062 does not cover the payment.
- **Duplicates and stale copies.** A second 1062 for the same (`channel_id`, `id`, `commitment_number`) with the same bytes is ignored; with other bytes it is refused, and the first is kept. One for a pending payment on a number other than the current host commitment's (stale), while an earlier host commitment is unrevoked, or for a payment not yet irrevocably committed or not next to release, is **ignored** with no state change: it neither covers the payment nor ends T_cov (the host sends a fresh one when the turn comes on the current number).
- **The release** (`channel.md` CE2-2). For a payment marked covered, the member releases only after every rung signature of a 1062 for the current n verifies; without one the release waits.
- **Saved** in the release's `release_ladder` record (`journal.md` 9.2a field 18) in the release batch, before the fulfil (D-ce2-3: a 1062 read but not yet used is not journaled). #376 also seals it into the claim blob (`host_sigs`, its `watchtower.md` 2.8); that is not brought in here.
- **As built (CE-2, #409).** `core/channel/chan_cover.c` encodes and decodes the records above; `gz_che_rung_sigs` applies the checks and the duplicate and stale rules; `gz_che_fulfill` applies the release rule. The pending and covered checks come before the duplicate rule, and a payment being failed back is not pending (2026-12-25, second-opinion audit L-409-3): a copy of a kept message for a payment no longer pending is refused, as the text above says. The engine still does not compare record 2, `channel_id`, with its own channel: it holds no channel id, and 14.1 leaves that to the node's routing of kind 1062, which must compare it when it is built (a replay from another channel fails the signatures meanwhile). Not built: the host's sending (a signer purpose that does not exist, D-ce2-2), the cover terms and the covered leaf (M8, D-ce2-1: until then the cover key comes from an engine hook no build sets), T_cov and the person's "payment without host cover" setting, the attention code for a refused 1062, and the node's routing of kind 1062.
- **Vector** RG-V1 is #376's (`tools/spec-vectors.py` section RG) and comes with it; no vector is added here.
- **Tests owed** (with the code): as #376's 14.12. Built in `tests/channel/test_channel_ce2.c`: wrong direction, unknown even record, a count off by one, a signature over another rung, an uncovered payment, a wrong outpoint, a duplicate with other bytes; a stale `commitment_number` and a 1062 before the payment's turn ignored.

## 15. Factory life cycle after creation (kinds 256 to 319)

(2026-12-10, decision review row 250; built on tentative owner decisions (2026-12-07); not itself reviewed. `PROTOCOL.md` 10.1 reserves 256 to 319 for "status on reconnect, wind-down notices"; 257 is the first kind numbered there.)

### 15.1 `force_notice` (257), host → member

The host's notice that it will force the member out (`exit.md` H6, design 2). `scope` is the lobby identifier of the factory; the member is the peer on that per-lobby connection.

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `force_from` | u32 | Yes. The first height at which the host may start forcing: the notice's height + `FORCE_NOTICE_LEAD` at end of life, the notice's own height for a failed channel |
| 4 | `force_by` | u32 | Yes. `host_force_by(m)`: the host never starts later; after it the member's own exit and payouts decide. Not below `force_from` |
| 6 | `why` | u8 | Yes. 0: end of life (the factory nears E and the member has not moved, left or closed); 1: the channel failed. Any other value: the message is refused |

Odd and unsigned: a hint. The member never relies on it (the lead is the host's courtesy, which it cannot enforce); its wallet tells the person what the host said, as the host's word (`forcing_announced`, `local-api.md` 11.4), and that nothing need be done but to keep the wallet running as usual; it will suggest moving, leaving or closing before `force_from` once the wallet can do those before the end date. The host sends it after saving the notice (`force_plan`, `journal.md` 9.1) and again at every connection until the member is forced out, moved, left or closed. Duplicate: ignore. Unknown odd records are ignored and unknown even records refused (4.2). Code: `core/exit/exit_force.h`, `gz_xf_notice_msg_encode` and `_decode`; sent and taken by test builds (`core/node/recslot.c`, solo tree; the save is `host_recovery`, 9.1), and by a release for an unknown kind until the solo switch: the transport's table (`ports/net/envelope.c`) knows the kind in exactly the builds whose node takes it. The transport refuses a wrong direction, a missing record or one of another size; `why` above 1 and `force_from` after `force_by` are the node's to refuse, which drops the message with a line and keeps the connection. A member takes it only from the host of its own channel in the factory of `scope`, on that connection; from anyone else it is dropped.
