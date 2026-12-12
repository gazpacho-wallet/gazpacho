# Keys for one lobby only: verification (G35, B0-5)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane (keys). This note checks `docs/SLICES.md` "Key exposure, next steps" step 1 against main as of 2026-12-12, closes decision S2-D13 (`docs/SLICE-2-PLAN.md`), and lists what is still owed. The tests are `tests/program/test_lobby_keys.c` (`program_lobby_keys`) and `bind_c_once` in `signer/tests/test_signer_chan_sign.c` (`signer_chan_sign`).

## 1. The question

For one wallet, every key a member uses in a lobby must be that lobby's alone:

- two lobbies never share a member key;
- a key from one lobby never signs in another;
- a restart or a restore from the words derives the same keys;
- nothing signs with the wallet master key.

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

`program_lobby_keys` uses one wallet, lobby A on pair (1, 2) and channel 1, and lobby B on pair (3, 4) and channel 2:

- **two_lobbies:** 23 keys, compared by x coordinate, are all different. They are each lobby's contribution key, factory key, four channel keys (revocation, delayed, HTLC, anchor) and node key; the process key and the host key; the host's own factory keys at 2 and 4; the payout and receive keys at j = 0 and 1; and the master key. The key port and the signer give the same pair for each lobby. No lobby secret equals the master secret. A third lobby's slot on any pair that meets A's or B's is refused, and the first free pair (5, 6) is accepted.
- **cross_lobby:**
  - An envelope signed in lobby A verifies under A's contribution key, but not under B's or either factory key. B's envelope works the same way.
  - A scope the signer does not hold signs nothing, and a dropped lobby signs no more. The factory key signs no envelope.
  - Under AT_JOIN, readying A hands out A's factory secret, and never B's. A closed gate takes it away.
- **restore:** the checks of section 3.

`signer_chan_sign`'s `bind_c_once` runs for the member and the host. A second lobby's channel on the first lobby's c is refused, with nothing bound and no outpoint given. On a fresh c the same call binds, with its own outpoint, basepoints and node key, none of them the first channel's.

## 5. Gaps

1. **Fixed:** two lobbies' channels on one c. Before this change the signer bound a second channel on a c that was already bound (only a repeated funding outpoint was refused). The two channels would then share every basepoint and the node key. The per-commitment secrets would still differ, because of the outpoint mixed in at 12.3. `bind_c_once` fails without the fix.
2. **Not fixed: no channel index allocator on main.** Today c comes only from the test-only command `CHP_CMD_OPEN` (`core/node/chanpart.c:2657`; compiled only under `GZ_TEST_KINDS`, `:2884`). keys.md 12.2's allocator ("highest saved in the epoch plus one", saved in `channel_open` before use) has to arrive with the production channel open. The signer's new check covers live channels only. Uniqueness across restarts belongs to the allocator and its record.
3. **Not fixed, stand-ins with cross-channel reuse** (`program/chan_signer.c:12`, `:117-119`; until SL2-B9):
   - The member's CH-16 key K is its delayed basepoint at c + 100. That is the same secret as the delayed basepoint of channel c + 100, which may be another lobby's channel.
   - The member's channel `payout_script` is BIP 86 of its own factory key.

   Replacing either changes keys that tests use. Under this job's rule, that is reported, not done (D-lobbykeys-2).
4. **Not fixed: the key port's `port_secret` and `port_sign`** (`program/executor.c:164`, `:105`) answer any (current epoch, index) that the node names. Under AUTO they are not bound to a scope. The node only ever names a slot's own pair, as the slot's scope maps it (`core/node/signslot.c:141`). Under AT_JOIN the factory key is bound to a scope. Binding the contribution key too would be defence in depth. It can come with SLICES step 2 (the separate signer), which holds keys per scope already.

## 6. Decisions

- `[UNCLEAR] D-lobbykeys-1 What "keys for one lobby only" means — docs/SLICES.md step 1: "an unlock opens the keys of the lobby that needs them, not the whole wallet's"; B0-5 and the job read it as "keys derived for one lobby only" — options: (a) derivation separation (verified here); (b) also, while unlocked, no key of a lobby the person has not opened can be derived, which needs the seed out of the program's memory — (a) is verified and closed; (b) holds today only for the factory key under AT_JOIN (program/keys.c:447, :475): the contribution and channel keys are derived from the seed, which the storage layer holds while unlocked (keys.md 7, "What AT_JOIN protects") — revisit at SLICES step 2 (the separate signer), or if the owner reads step 1 as (b).`
- `[OPTIONS] D-lobbykeys-2 The K and payout_script stand-ins of program/chan_signer.c — keys.md 12.1: K is a BIP 86 receive key from the one allocator; exit.md 3.4 and design 2: payouts pay the payout script, not the factory key — options: (a) replace them now (this changes the keys that existing tests expect); (b) leave them for SL2-B9 and make their replacement a condition of the production channel open — (b), as the job asks: stop and report before changing existing keys — revisit when the production channel open (the c allocator) is built: it must not merge with either stand-in.`
- `[DEVIATION] D-lobbykeys-3 G35's timing — plan v5 B0-5: "before SL2-C1 merges" (#201) — #201 merged before this check — options: (a) treat G35 as missed; (b) keep it as the condition for the first channel opened outside tests, since no production path opens a channel yet — (b): no member key has been shared in any run, because channels open only through the test command — revisit if any production path opens a channel before gaps 2 and 3 close.`
