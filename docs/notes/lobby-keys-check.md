# Keys for one lobby only: verification (G35, B0-5)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane (keys). This note checks `docs/SLICES.md` "Key exposure, next steps" step 1 against main as of 2026-12-12 and lists what is still owed. The tests are `tests/program/test_lobby_keys.c` (`program_lobby_keys`) and `bind_c_once` in `signer/tests/test_signer_chan_sign.c` (`signer_chan_sign`).

**Status: G35 and S2-D13 stay OPEN.** Derivation separation (reading (a) below) is verified. The owner's step 1 as written (reading (b)) is **not** met for the contribution and channel keys. Which reading the gate needs is the owner's call (D-lobbykeys-1); until then (b) applies, so the gate does not pass.

## 1. The question, in two readings

The owner's step 1 (`docs/SLICES.md:55`): "An unlock opens the keys of the lobby that needs them, not the whole wallet's."

- **(a) Derivation separation.** For one wallet, every key a member uses in a lobby is that lobby's alone:
  - two lobbies never share a member key;
  - a key from one lobby never signs in another;
  - a restart or a restore from the words derives the same keys;
  - nothing signs with the wallet master key.

  **Verified** (sections 2 to 4), with the one gap fixed here (section 5, item 1).
- **(b) Unlock scope, the owner's words.** While the wallet is unlocked, only the keys of the lobby that needs them can be derived or used. No key of a lobby the person has not opened is reachable. **Not met**:
  - the factory key: met under AT_JOIN only, where a lobby's factory secret is handed out only after that lobby's ready or join (`program/keys.c:447`, `:475`);
  - the contribution key: derivable for any known slot while unlocked, by design (composite-node.md 12.2, "AT_JOIN protects the factory key only");
  - the channel keys (basepoints, node key): derivable by the signer for any c while unlocked (section 5, item 3).

  The reason in each case is the same. The seed sits in the storage layer's memory for as long as the wallet is unlocked (keys.md 7, "What AT_JOIN protects"). Meeting (b) needs per-lobby scoping of the contribution and channel keys, or the seed out of the program (SLICES step 2, the separate signer).

## 2. Each key, where it comes from

All paths are `m/254315617'/net'/...`, hardened at every step (`docs/notes/keys.md` 1, 12.1). A per-lobby key is fixed by the lobby's pair (epoch, i), or for a channel by (epoch, c).

| Key | Path, and the code that derives it | Why it is one lobby's |
|---|---|---|
| Contribution key (BOLT 8 static key of the lobby's link; the member's envelopes) | `0'/epoch'/i'`. Key port: `program/keys.c:102` (`lobby_raw`; the index at `:116`), under the epoch policy at `:123`. Signer: `signer/signer.c:257` | The node part gives each slot a fresh pair above the highest index ever saved in the epoch (`core/node/lobbyslot.c:1644-1653`, `ls_init_next`; on load the highest index is raised at `:624`). The signer refuses a slot whose pair meets another held slot's (`signer/signer.c:206`, `pair_taken`; used at `:244`). Each CONNECT uses its own lobby's key (`program/net.c:288`) |
| Factory key (the member's key in the funding output's MuSig2 aggregate, every tree transaction, and the channel's 2-of-2, CN-2) | `0'/epoch'/(i+1)'` on a member. A host's own pairs are on `2'` (`program/keys.c:324`, `signer/signer.c:275`), so the same words as host and member share none | As above (same pair). The signing engine asks for keys by scope only: `core/node/signslot.c:160` (`gz_sg_keys`) maps the scope to its slot's (epoch, i) (`sg_scope_keys`, `:141`), and refuses an old epoch (`:184`). Under AT_JOIN only the secret readied for that scope and digest is used (`:200`). The derived key must equal the seat's saved key (`:216`, BD5) |
| Funding | A member funds nothing. The funding output's key is the aggregate of the factory keys above. The host's inputs are its BIP 86 wallet coins (`docs/notes/keys.md` 5): one wallet, not a per-lobby key | Through the factory key |
| Tree signatures | The factory key (row above). MuSig2 nonces are drawn per round, not derived: random-port secret bytes plus the incarnation and a counter (`core/signing/signing.c:1096-1110`) | A nonce belongs to one round of one lobby, and is never stored |
| Channel keys: revocation, delayed and HTLC basepoints, anchor, node key (a member has no payment basepoint: its output is K) | Member `4'/epoch'/c'/k'` and `5'/epoch'/c'`; host `6'` and `7'` (`signer/channel.c:76`; the walk at `:28`, the current epoch at `:96`). The per-commitment seed mixes in the funding outpoint (`signer/channel.c:121`, keys.md 12.3) | One c per channel (keys.md 12.2). **New here:** the signer refuses to bind a channel on a c already bound to a live channel of any lobby (`signer/chan_sign.c`, the G35 loop after the held-slot check). A bind also needs the held slot of its own scope, so a lobby's channel signs with that lobby's factory key only |
| Session (transport) | BOLT 8 ephemeral keys per handshake. A member's transport static key is its process key `3'/k'` (`program/keys.c:547`), which never goes on the wire: every CONNECT uses the lobby's contribution key | Per connection |
| Payout | A member's exit destination is a fresh BIP 86 receive index per factory (`program/exitport.c:100-108`, `gzp_wport_take_receive`). Design-2 payout scripts per member are not yet built in the program (`core/tree/checks.c:836` takes them from the caller) | A fresh index per factory |
| Master key | Never used to sign. Every derivation gets the seed from the seed source, walks from the master down hardened steps, keeps the one key and wipes the rest (`program/keys.c:34`, `master`; `:62`, `walk`; `signer/signer.c:73`) | The test checks that no derived key, public or secret, is the master's |

**The host key** (`1'/k'`, `program/keys.c:177`) is the same in every lobby of a host by design: members pin it, and a restored host is the same host (keys.md 4). It is not a member key.

## 3. Restore and restart

- **Restart, or restore from the words:** the same seed gives the same key at the same (epoch, i) or (epoch, c) on both paths, the key port and the signer. The test builds a second key port and a second signer over the same words and compares every key of two lobbies.
- **A restore draws a new epoch** (`spec/journal.md` 8.2). From then on the key port and the signer derive no key of the old epoch (`program/keys.c:123`; `signer/signer.c:234`; `signer/channel.c:66`), apart from C12's two exceptions (keys.md 12.2: branch `5'` for penalties, and the sweep of an already confirmed commitment). The new epoch's keys share nothing with the old ones. The test checks all 28 keys of two lobbies across the two epochs.

## 4. What the tests show

`program_lobby_keys` uses one wallet, lobby A on pair (1, 2) and channel 1, and lobby B on pair (3, 4) and channel 2. The test picks distinct channel indexes itself. It shows that channel keys differ when c differs, **not** that each lobby gets its own c: only an allocator can show that (precondition P-1).

- **two_lobbies:** 23 keys, compared by x coordinate, are all different. They are:
  - each lobby's contribution key, factory key, four channel keys (revocation, delayed, HTLC, anchor) and node key;
  - the process key and the host key;
  - the host's own factory keys at 2 and 4;
  - the payout and receive keys at j = 0 and 1;
  - the master key.

  The key port and the signer give the same pair for each lobby. No lobby secret equals the master secret. A third lobby's slot on any pair that meets A's or B's is refused, and the first free pair (5, 6) is accepted.
- **cross_lobby:**
  - An envelope signed in lobby A verifies under A's contribution key, but not under B's or either factory key. B's envelope works the same way.
  - A scope the signer does not hold signs nothing, and a dropped lobby signs no more. The factory key signs no envelope.
  - Under AT_JOIN, readying A hands out A's factory secret, and never B's. A closed gate takes it away.
- **restore:** the checks of section 3.

`signer_chan_sign`'s `bind_c_once` runs for the member and the host:

- A second channel of the **same** lobby, on another outpoint, is refused on the bound c. On a fresh c it binds.
- A second lobby's channel on the first lobby's c is refused, with nothing bound and no outpoint given. On a fresh c the same call binds, with its own outpoint, basepoints and node key, none of them the first channel's.
- The mutants `bind-c-once` and `bind-c-other-scope` (the check limited to other scopes) are both killed.

## 5. Gaps

1. **Fixed: two channels on one c.** Before this change the signer bound a second channel on a c that was already bound; only a repeated funding outpoint was refused. The two channels would then share every basepoint and the node key, linking the member across lobbies. The per-commitment secrets would still differ, because of the outpoint mixed in at 12.3. So this was a privacy and hygiene defect, not a loss of money. `bind_c_once` fails without the fix.
2. **Not fixed: no channel index allocator on main.** Today c comes only from the test-only command `CHP_CMD_OPEN` (`core/node/chanpart.c:2657`; compiled only under `GZ_TEST_KINDS`, `:2884`). The signer's check covers live bindings only:
   - its set is in memory, rebuilt at restart by re-binding saved channels (`chanpart.c:2960-2985`);
   - a channel whose rebind fails leaves its c free;
   - `gz_sg_ch_unbind` frees c by design.

   Uniqueness belongs to the allocator and its record (P-1). Channels journaled with a duplicate c before this fix (test data only) now fail rebind at restart (`chan-bind-refused`). Their watcher still runs.
3. **Not fixed: the refusal comes after the keys are out.** `gz_sg_ch_basepoints`, `gz_sg_ch_node_id`, `gz_sg_ch_onion_ecdh` and `gz_sg_ch_invoice` (`signer/channel.c:76`, `signer/chan_pay.c:46`, `:64`, `:99`), and `p_keys` (`program/chan_signer.c`), answer for any c, bound or not, for any caller. `cmd_open` derives c's basepoints before the bind (`chanpart.c:2691`), and the production `accept_channel` / `open_channel` sends them before the bind. A duplicate c would therefore already have shown the same basepoints and node key to two hosts by the time the bind refuses. The signer's check is defence in depth, not the guard (P-1, D-lobbykeys-4).
4. **Fenced to test builds, not replaced: the K and payout_script stand-ins** (`program/chan_signer.c`, `p_keys`; until SL2-B9):
   - The member's CH-16 key K is its delayed basepoint at c + 100. That is the same secret as the delayed basepoint of channel c + 100, which may be another lobby's channel. The host of that channel can recognise K on chain (cross-lobby linkability).
   - The member's channel `payout_script` is BIP 86 of its own factory key. This is against owner decision 16h(2) (payout destination not the factory key; register row 214) and exit.md 3.4. After a restore, C12 never derives the old factory key, so the restored wallet could not spend that output.

   `program/chan_signer.c` is compiled into the test libraries only (`program/CMakeLists.txt`). It now carries a compile-time tripwire (`#error` without `GZP_TEST_BUILD`), so neither stand-in can reach a release build by a CMake edit alone. They are not replaced here: that changes keys that tests use, and the job's rule says report first (D-lobbykeys-2; P-2, P-3).
5. **Not fixed: the key port's `port_secret` and `port_sign`** (`program/executor.c:164`, `:105`) answer any (current epoch, index) that the node names. Under AUTO they are not bound to a scope. The node only ever names a slot's own pair, as the slot's scope maps it (`core/node/signslot.c:141`). Binding them would be defence in depth for SLICES step 2 (the separate signer). It does not block the first channel.

## 6. Preconditions of the first production channel

No path outside the test build opens a channel today. The first one that does MUST NOT merge until all of these hold:

- **P-1. The channel index allocator** (keys.md 12.2):
  - c is the highest index saved in the epoch's `channel_open` records plus one, starting at 1;
  - it is saved in the journal before any key of c is derived or sent;
  - it is never reused in the epoch, even if the creation fails;
  - it is taken from the journal, never from the signer's table;
  - a node-side check compares it with every loaded `channel_open` record, bound or not.

  The test: one saved channel fails to rebind, and the next channel still gets a fresh c. As defence in depth, the signer should also refuse per-c derivation for a c that is not reserved for the caller's scope (D-lobbykeys-4).
- **P-2. Replace receive key K:** K comes from the one receive allocator (BIP 86 receive chain, keys.md 12.1 "What is not here"), never from a channel basepoint.
- **P-3. Replace the factory-key payout:** the channel's `payout_script` is the slot's own payout script, fixed before formation (exit.md 3.4, owner 16h(2)), never the factory key.
- **P-4. Remove the tripwire:** remove the tripwire in `program/chan_signer.c` only together with P-2 and P-3.

## 7. Decisions

- `[UNCLEAR] D-lobbykeys-1 What "keys for one lobby only" requires (G35, S2-D13) — owner, docs/SLICES.md:55: "an unlock opens the keys of the lobby that needs them, not the whole wallet's"; B0-5's wording reads as derivation separation — options: (a) derivation separation only (verified here); (b) unlock scope as written: no key of an unopened lobby reachable while unlocked (met only for the factory key under AT_JOIN; not for the contribution or channel keys) — no choice made here: left for the owner, with (b) applying until the owner rules, so G35 and S2-D13 stay open — revisit when the owner answers; if (b), at the per-lobby scoping of contribution and channel keys or SLICES step 2 (the separate signer).`
- `[OPTIONS] D-lobbykeys-2 The K and payout_script stand-ins of program/chan_signer.c — keys.md 12.1: K is a BIP 86 receive key from the one allocator; exit.md 3.4, owner 16h(2) (row 214) and design 2: never pay the factory key — options: (a) replace them now (this changes the keys that existing tests expect); (b) fence them to test builds now (compile-time tripwire) and replace them as preconditions P-2 and P-3 of the first production channel — (b): the job's stop-and-report rule for changing keys, and the fence keeps them out of any release build — revisit when the production channel open is built: it must not merge with either stand-in.`
- `[CRITICAL] D-lobbykeys-5 Preconditions of the first production channel — keys.md 12.2 (one fresh c per opening, saved before use, never reused), keys.md 12.1 (K from the receive allocator), exit.md 3.4 and owner 16h(2) (payout not the factory key) — options: (a) leave them to the SL2-B9 builder's judgement; (b) record them as blocking preconditions P-1 to P-4 — (b): each, if missed, links a member across lobbies (P-1, P-2) or pays an output a restored wallet cannot spend (P-3) — revisit when the first production channel open is designed.`
- `[UNCLEAR] D-lobbykeys-4 Channel-key operations keyed by raw c (revlkb) — keys.md 12.1/12.2 give c per channel; the signer binds commitments per scope but derives basepoints, node key, invoices and ECDH for any c — options: (a) scope-bind every per-c operation; (b) the allocator reserves c in the signer for a scope before p_keys runs; (c) rely on the allocator alone — (b) as the minimum with P-1, (a) at the separate signer: either fails closed if the node ever names another lobby's c — revisit when the production channel open is designed (SL2-B9).`
- `[DEVIATION] D-lobbykeys-3 G35's timing — plan v5 B0-5: "before SL2-C1 merges" (#201) — #201 merged before this check — options: (a) treat G35 as missed; (b) keep it as the condition for the first channel opened outside tests, since no production path opens a channel yet — (b): no member key has been shared in any run, because channels open only through the test command — revisit if any production path opens a channel, or if the test-build fence on program/chan_signer.c or on CHP_CMD_OPEN (GZ_TEST_KINDS) is lifted, before P-1 to P-4 hold.`
