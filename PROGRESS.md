# B9b's rest, part one: the opening O1 to O4 at R5

SAFE lane. Stacked on #434 and #435. Source: `docs/notes/d2-open.md` 3 to 7; `spec/channel.md` 8 and 9.4;
`spec/messages.md` 14.2. Written before any code, 2026-12-28, and corrected to what was built; kept current until the PR leaves draft.

## What main and the two branches below have already

| Piece | Where |
|---|---|
| The channel engine's O1 to O4, S1 and S5 saves, the strict order | `core/channel/chan_engine.c:685` (start), `:710` (abort), `recv_open`, `recv_accept`, `recv_created`, `recv_signed` |
| Kinds 1024 to 1030, encode, decode, the check of every term | `core/node/chanpart.c:2042`, `:2118`, `:2248`, `:2375` |
| The channel index c: reserve, save, load, one allocator | `core/node/chanpart.c:646`, `:687`, `:716`, `:764` |
| The member's hold and reservation at R3 | `core/node/signslot.c:537`; `gz_chp_hold` `core/node/chanpart.c:864`; again at a start `:912` |
| The signer binds only through its own hold | `signer/chan_sign.c:85` (TH-4) |
| Terms and dates from the factory (#435) | `core/node/chanterms.h`, `core/node/chanterms.c` |
| The release waits for every commitment 0 | `core/node/signslot.c:1640`, `core/node/chanpart.c:3864`, `core/signing/signing.c:2536`, `:3747` |
| One receive allocator for payout scripts, with its guard mark | `core/node/lobbyslot.c:136`, `:153`; `program/executor.c:116` |

What was missing: only a **test command** opens a channel (`cmd_open`, `core/node/chanpart.c:5201`). It was told the other
side's keys and K in advance; `save_open` is compiled in test builds only; the production port has no K
(`program/chan_port.c`, `p_keys`). Nothing started O1, answered it, or failed the round when an opening fails.

## Can O1 to O4 stand without the host's R4 resume?

Yes. A host that restarts at any point before the release fails the attempt today, releases nothing, and the next
attempt takes a new funding outpoint (H11). R4's save and K-H3 only turn one of those failures into a resume. They stay in
part two. So "resumed after a restart" means here: a commitment 0 stored on either side is there again after a restart, and
an opening cut short is failed for good (OF-5), never continued.

## This PR

1. Host, once every partial signature is verified: its own tree hold, one c for each member, one channel each, then O1.
2. Member: O1 opens the channel at its own reservation, with the terms of the round it signed; the host's keys are learned
   from O1; K is a new index of the one receive allocator, saved with the guard mark; then O2.
3. Host: the member's keys and K are learned from O2, once; then O3. Member: S5, then O4. Host: its commitment 0, then the
   release, through the hook that exists.
4. Failure: a refused, repeated, early, late or changed message; a link lost, a restart or a lock partway. One opening that
   fails fails the attempt for all (OF-1); a member that refuses sends `round_abort` 131 (OF-2); nothing is sent again (OF-5).
5. The step timeout counts from the last opening message, not from the first (D-sl2b9spec-11).
6. A channel slot is used again only where its commitment can never matter: the member's with no commitment 0 on either
   side, the host's of an attempt it failed before any release.
7. `channel_ready` is not sent by a channel opened in a round: its funding is not buried yet (`spec/channel.md` 8.2).

**Left to part two:** the host's saved result (R4) and its resume (K-H3, OF-6); retirement of a member's c at Dead; D-b92-10;
`channel_ready` at Live; regtests T2 to T5 and T-S; the last test-command users of the stand-in hold (MT-54's removal).
**Waits on another item of M4:** the host's design-2 recovery. Until it is built the host refuses to fund a design-2 factory
(`spec/exit.md` 6.8), so T1 ends after the complete, acked opening (D-b9b3-9 in `docs/notes/d2-open.md` 15).
**Untouched:** S-A, S-B, S-C, the zero-balance gate, `signer/`, `signer/chan_balance.c`.

## Saves and sends, and what each side holds if the power goes

| # | Side | Saved | Then sent | Power lost after the save, before or after the send |
|---|---|---|---|---|
| 1 | Host | `channel_index` state 1, one for each member | O1 1024 | Host: a reservation only; the attempt fails, no result was released. Member: partial signatures out, Unfinished at its timeout |
| 2 | Member | `channel_index` state 2, `channel_open` (host's keys, K and its index), `guard` | O2 1026 | Member: a channel with no commitment, failed at the start; it never acks. K's index is never given again |
| 3 | Host | `channel_index` state 2, `channel_open` with the member's keys and K; S1 (the member's commitment 0 it signs) | O3 1028 | Host: as 1. Member: may hold a full commitment 0 of a factory that cannot exist: harmless |
| 4 | Member | S5: its commitment 0 complete, and the host's that it signs, in one batch | O4 1030 | Member: commitment 0 is there after the start; a late result is still taken and acked. Host: not stored, so the attempt fails |
| 5 | Host | its commitment 0 | the results, once every member's is stored | Host: attempt failed until part two adds K-H3. Members: Unfinished, then Abandoned |

Nonces live in memory only. No step sends anything whose save is not confirmed first.

## What a hostile side can do at each step

| Step | Hostile host | Hostile member |
|---|---|---|
| 1, O1 | Send it early, for another round, another leaf or from another key: dropped, no answer. Twice, or with a term changed: refused, 131, no ack. Never send it: Unfinished, then Abandoned | Say nothing: the step timeout fails the attempt and names it |
| 2, O2 | Take K and stay silent: one unused receive index | Send it before O1: dropped. Twice, with a changed term or a bad key: the attempt fails for all, nothing released, that member named |
| 3, O3 | Send a bad signature, or one over another commitment: not completed, 131. Stop after it: the member holds a commitment to a tree that cannot confirm | Stop: as above |
| 4, O4 | Claim it never came: the attempt fails; the member is Unfinished and watches the outpoint as today | Send a bad signature: the attempt fails |
| 5 | Release without a stored commitment 0: the member does not ack; its own exit does not depend on the host's word | Open, then never ack: the host does not fund (H9) |
| Any | Tell two members different things: each checks only its own signed round and its own leaf | Fail every attempt: named each time; the lobby's own limits apply |

An opening that failed with no commitment 0 completed or signed retires its reservation at once (`channel_index` state 3), so
its channel place is free and its index is never given again (D-b9b3-3).
