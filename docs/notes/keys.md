# Keys: the derivation tree and the key port (P8)

Draft 1, 2026-11-17, contract v2 step P8 (`docs/notes/contract-v2.md` sections 13 and 17). **This note is not itself reviewed.** It proposes the whole derivation tree for the owner's open item (the key path, all hardened, and a check that on-chain coins follow BIP 86), says what the program holds in memory in each state, and how the key port replaces the stand-in keys. Code: `program/keys.h`, `program/keys.c`, the key port in `program/executor.c` and the transport keys in `program/net.c`; tests in `tests/program/`.

**2026-12-08 (SL2-A5c):** section 12 adds the channel keys (branches 4' to 7'), the channel index and the per-commitment seed; built on tentative owner decisions (2026-12-07), not itself reviewed. Everything here marked **proposed** waits for the owner. Draft 2 (2026-11-18): a host's own pairs move to `2'` (K2). Draft 3: the integration branch's findings (W4, W14, F1, F4, B1, B10). Draft 4: merged with #52; one-shot scopes, the join gate (#79), the contribution key by slot. Nothing in it changes a message, a record or the core.

## 1. The tree

One BIP 39 seed (64 bytes, empty BIP 39 passphrase) gives every key the wallet signs with. Storage keys are not in this tree: they are HKDF over the seed or over the storage key (`storage-encryption.md` 4.4), a different function and key.

```
m                                     BIP 32 master: HMAC-SHA512("Bitcoin seed", seed)
├── 254315617'                        Gazpacho's purpose P (section 2)
│   └── net'                          network level: 1 testnet4, 2 signet, 3 testnet3, 4 regtest;
│       │                             0 mainnet, reserved, never derived while mainnet is refused
│       ├── 0'                        a member's per-lobby keys
│       │   └── epoch'                restore epoch: 0 for the installation, else 31 random bits (R2)
│       │       ├── i'                contribution key = the member's BOLT 8 static key for that lobby
│       │       └── (i + 1)'          factory key (the MuSig2 key that signs the tree)
│       ├── 1'                        the host's long-term key
│       │   └── k'                    k the first valid of 0, 1, 2, ...
│       ├── 2'                        a host's own per-lobby pairs: the same shape as 0' (K2)
│       │   └── epoch' / i', (i + 1)'
│       ├── 3'                        a member's process key (the transport's own key; never on the wire)
│       │   └── k'                    k the first valid of 0, 1, 2, ...
│       ├── 4' to 7'                  channel keys, revocation basepoints and node keys (section 12, Slice 2)
│       ├── 8'                        the tower backup root (section 13): never a signing key
│       │   └── 0'                    backup_root = TH("gazpacho/tower-backup-root", this node's 32-byte secret)
│       ├── 9'                        a member's tower session keys (section 14): sign tower requests only
│       │   └── epoch' / t'           the session key toward one tower and one factory; t the session number
│       └── 10'                       a member's late keys (section 12.1, LH-1, TENTATIVE): late rungs only
│           └── epoch' / c'           the late key of channel c
└── 86'                               BIP 86: the on-chain wallet
    └── coin'                         0 mainnet, 1 every test network (BIP 44 coin type)
        └── 0'                        account 0
            ├── 0 / j                 receive chain: ordinary addresses and payout scripts (section 5)
            └── 1 / j                 change chain
```

| Key | Path | Hardened | Who holds the secret, and when (section 7) |
|---|---|---|---|
| Contribution and BOLT 8 key of a member's lobby | `m/254315617'/net'/0'/epoch'/i'` | every step | the transport, for one `CONNECT`'s life |
| Factory key of that lobby (member) | `m/254315617'/net'/0'/epoch'/(i+1)'` | every step | nobody between uses; per round (AUTO, WHEN_UNLOCKED) or scoped to one check (AT_JOIN) |
| A host's own factory key in a lobby | `m/254315617'/net'/2'/epoch'/(i+1)'` | every step | nobody between uses; per round |
| Host's long-term key | `m/254315617'/net'/1'/k'` | every step | the host's transport, for the node's life |
| A member's tower session key (session t) | `m/254315617'/net'/9'/epoch'/t'` | every step | the signer only, for one call (section 14) |
| A member's late key of channel c (LH-1, TENTATIVE) | `m/254315617'/net'/10'/epoch'/c'` | every step | the signer only, per late rung (section 12.1) |
| Receive address and payout script | `m/86'/coin'/0'/0/j` | three hardened, then BIP 86's two public steps | nobody; derived per spend |
| Change address | `m/86'/coin'/0'/1/j` | as above | as above |

**All hardened, except where BIP 86 says otherwise.** Every key below the Gazpacho purpose is hardened at every level: they are secret keys used one at a time, never an account whose public children anyone needs, so a leaked child secret reveals nothing about its siblings or its parent. The on-chain wallet is plain BIP 86 so that any BIP 86 wallet restored from the 24 words finds its coins: its last two levels (change, index) are public derivation, as BIP 86 requires. Making them hardened would break that recovery, so the owner's "all hardened" is read as "all of Gazpacho's own keys". No Gazpacho key is a child of `m/86'`, and nothing under `m/86'` reaches a Gazpacho key: the two subtrees share only the master.

**Following BIP 86** (the owner's check). The program's on-chain coins are only ever paid to scripts of section 1's `m/86'` branch: `OP_1 <Q>` with Q the BIP 341 output key of the BIP 86 internal key and no script tree (`wallet_keys.h`, `gzw_bip86_output_from_master`). That is shown three ways: BIP 86's own published vectors (the wallet's official vectors, `wallet/vectors/`), the same derivation for coin type 1 checked against embit (an independent BIP 32 and BIP 86 implementation) for the test words, and the program's `wallet first-address` line equal to that vector (test T13, section 10).

**The network level.** `net` separates the networks, because BIP 44's coin type is 1 on all of them: with a coin-type level, one seed would have the same host key and member keys on signet and testnet4, linkable across networks. Values: 0 mainnet (reserved), 1 testnet4, 2 signet, 3 testnet3, 4 regtest (**proposed**: contract v2 left regtest out; the program runs only signet and testnet4 today, and the level is defined so that a regtest build never shares keys with signet). `gzw_network`'s own numbering (testnet3 1, testnet4 2, signet 3, regtest 4) is a different enum and is mapped, never cast.

## 2. The purpose number

254315617 is the first four bytes of `SHA256("gazpacho keys")`, `8f 28 8c 61`, with the top bit cleared (rechecked here). It is not one of BIP 43's purposes in use (44, 45, 48, 49, 84, 86, 87), nor LND's 1017 or Eclair's 46 and 47.

**SLIP-0043 (review of PR 28, deferred to P8).** Checked on 2026-11-17: the SLIP repository (`satoshilabs/slips`, default branch at commit `7a2abdd1e8`) has no `slip-0043.md`, its index lists no SLIP-0043, and its history as served has no commit naming the file. So the number **could not be checked against a registry**: the file is gone from `satoshilabs/slips`. The number stays **proposed**. Registering a purpose is a public step; the owner decides whether and when (contract v2 section 18 item 1). Nothing in the program depends on it.

## 3. Factory and contribution keys per (epoch, index)

- **Pairs.** The node part allocates indexes in pairs (contract v2 section 13): the contribution key at i, the factory key at i + 1, and `key_index` records i + 1. Its first pair is (1, 2), not (0, 1): `np_save_pair` allocates above `highest_index`, which starts at 0, so index 0 is never used. Contract v2's test T13 says "(epoch 0, index 0)"; this note's T13 (section 10) uses the core as built: the first link at index 1, `key_index` 2, the second `CONNECT` at index 3.
- **The host's pair, on its own branch.** A host allocates a pair per lobby as a member does, and signs with its factory key at i + 1. Its i is never used (the host's BOLT 8 key is its long-term key), so it is burned, which costs nothing. The host's pairs are on `2'`, not `0'`. The key port chooses the branch by the data folder's role, which is fixed at the folder's first start (`gzp_keys_set_role`), so the core allocates indexes as before.
- **K2, resolved (2026-11-18).** Found by test T13: with host pairs on `0'`, one set of words used for a host folder and for a member folder gave the host's factory key (0, 2) to the member's first lobby too. The host then refused the member's join (seat state 7); across two hosts it would have put one key in two factories. With the host's pairs on `2'`, the same words can run a host and a member: T13 step 6 has a member made from the host's own words join that host's lobby with two others, and the lobby reaches Funding. Set-up checks all three branches, so a seed works in either role.
- **Only the current epoch.** The key port derives a per-lobby key only for the **current** epoch: the epoch of the newest `key_epoch` record the node has read or saved, 0 before there is one. For any other epoch `pub` and `secret` return 0, which the node already treats as "an epoch this wallet cannot derive" (`lobbyslot.c`: the slot is kept as a placeholder and left out). This is C12 and R3 enforced at the port as well as by the core: a restored node never derives a key of an earlier epoch, whatever a saved slot or a request names.
- **A restore start derives nothing until the new epoch is saved.** With the restore marker, the node loads the backup's slots (under the old epoch) before it saves the restore batch. Until the program carries out the SAVE that holds the new `key_epoch`, the port refuses every per-lobby key, so the old slots load as left out and their seats are lost, as R3 says ("a member restored while in an open lobby loses its seat there and must join again with a new key").
- **Audit M3.** The node derives a loaded slot's keys under the epoch saved in its `slot_opened` record. A port that derives any epoch (#52's stand-in) therefore lets a restored member reconnect with its old key and keep its seat and readiness. With this port that cannot happen: an old slot gets no key and loads as left out. T13 step 4 checks it as separate processes: no old key on the wire, and neither seat nor readiness in the backup's lobbies. The same test fails with the policy and the freeze removed. The node-side check (refuse a slot whose saved epoch is not the current one) is the core's, and would be a second line.
- **How the port learns the epoch.** The program sees every `key_epoch` record twice: when the node reads it back at a start (the executor wraps the storage reader it hands to `gz_node_start`) and when it carries out a SAVE holding one. The record's layout is `node.h`'s (`GZ_RECORD_KEY_EPOCH`, field 2, `u32`). No new action or port is needed.
- **Invalid children.** About 1 in 2^127 per step, so the rule only has to be total and safe:
  - at `i'` or `(i+1)'`: the port returns 0 for that key. Today the node part answers `503 no_key` and saves nothing, and the next try allocates the same pair again, so that one lobby can never be opened. Contract v2 asks the node part to skip the pair and allocate the next; **a core change (node part), which the P6a step makes**.
  - at `epoch'`: review R2-8 asks the epoch to be checked when it is drawn, before `key_epoch` is saved. The key port answers it: `gzp_keys_epoch_ok(k, epoch)` is 1 when m/254315617'/net'/branch'/epoch' is a valid child under this role's branch (integration W14). #55 adds the port field `epoch_ok`; the merge with #55 sets it to this function. The draw is in the node part (`np_restore_batch`), which cannot see the key port's derivation; **a core change, which the P6a step makes**: the key port gains `epoch_ok(epoch)` and the draw retries on 0 as it does for epoch 0. Until then an invalid epoch makes every per-lobby key of that installation return 0 (safe: no key is ever used twice; the wallet cannot open lobbies until a new restore).
  - at `net'` or `0'` (or `1'`, `86'`, `coin'`, `0'`): the seed cannot be used. The program refuses to start with it ("these words cannot be used with Gazpacho: make a new wallet"); set-up should refuse such words before they are shown (storage side).
  - the host key: k is the first valid of 0, 1, 2, ..., found at every start, so nothing is stored.

## 4. Per-lobby contribution and transport keys

- **The member's transport key is the contribution key.** A member never listens. Each `CONNECT` names (epoch, index); the program derives that contribution secret, hands it to the transport for the connection's handshakes (`gz_peers_connect`), keeps it in the target table for reconnects under the same `CONNECT` (`messages.md` 2: reconnects reuse the key), and wipes it at `DISCONNECT`, at a restart from storage and at shutdown. A fresh pair per `CONNECT` is the node part's (contract v2 section 3).
- **The member's process key.** The transport's configuration needs a static key even on a member, used only by a listener, and a member never listens, so it is never on the wire and never shown. Since #54 the lock wipes the transport's key and the unlock gives it back only if it is the same key (`gzp_net_rekey`), so it is derived, not random (a random key would add no privacy, since nobody sees it, and would break the wipe at the lock): `m/254315617'/net'/3'/k'`, k the first valid, on a branch of its own, with no epoch and no lobby index by construction (`gzp_keys_member_process`; crypto review of #53, M1). `main.c`'s `transport_key` gives it at the start and at every re-key. A member's output names no transport key (L1). `gzp_keys_lobby` refuses index 0, which the core never allocates, as a second line.
- **The host's transport key is the host key** (section 1), derived at start and held in the transport's configuration for the node's life, because every inbound handshake needs it. It does not change with the restore epoch: members pin it, and a restored host is the same host.
- **Where the contribution secret comes from while the wallet is locked** (composite 12.2's P8 matter). Nowhere: a locked program runs no node (`storage-encryption.md` 8.1), so nothing needs a handshake. While storage is unlocked the contribution key is derived from the seed on demand, under every signing setting, including AT_JOIN with its gate closed (12.2: "available whenever the node runs"). No separate key or key file is needed.

## 5. Payout receive indexes (`exit.md` 3.4)

- **The script.** For receive index j: the BIP 86 internal key at `m/86'/coin'/0'/0/j`, its output key Q, and `51 20 <Q>`, 34 bytes. It needs no secret: the port computes it from the account's public key (`m/86'/coin'/0'` neutered) and may cache that public key. It does not hold the account's private key.
- **One allocator.** Payout scripts and ordinary receive addresses share one counter, the receive chain's next unused j, so an index is never given twice. The allocation must be saved (journal) before the script is sent, as `key_index` is before a key is shown, and never reused even if the creation fails.
- **Port interface (proposed).** `payout_script(j, spk34)`: 1, or 0 if there is none (an invalid child at j: the allocator skips j as BIP 32 says). The allocation itself, the record that holds it and the `payout_script` record in `ready` are the core's and `messages.md`'s, not P8's; this note proposes the allocation rule below for them.
- **Open point 32 (proposed answer).** One receive index **per lobby** (per slot), allocated in the slot's first batch beside `key_index`, reused across that lobby's checks and attempts (they compete to make one factory; at most one is funded, R5), and burned when the lobby ends without a factory. The receive chain's highest allocated index goes into the guard, as key indexes do, so a restore that finds the guard scans at least that far. Without a guard, the restored wallet scans with the gap limit of 3.4 (20 plus 8 open slots). A run of burned indexes longer than that can still hide coins from a guardless restore; the wallet counts the run of consecutive unused receive indexes and, once a new allocation would make it longer than 28, warns the person before joining (owner to choose between warning and refusing).

## 6. The wallet's own BIP 86 chain

Account 0 of BIP 86 on the network's coin type. Receive at `0/j`, change at `1/j`, the standard gap limit of 20 plus section 5's allowance. Spending keys are derived per input when a transaction is signed (`gzw_bip86_tweaked_keypair`) and wiped right after the signature; no account private key is held across a session (`wallet-keys.md` 9 item 8 left this to the node layer: this is the decision, **proposed**). The host's funding signs this way too.

## 7. What is held in memory

The seed source is the storage layer while storage is unlocked (`storage-encryption.md` 8.1: its own copy of the seed in guarded memory) and, until storage lands, the stand-in `wallet-seed.standin` read at start (section 9). The key port itself keeps **no seed, no master key and no intermediate node**: each derivation asks the seed source for the seed, walks the path, keeps the one result and wipes everything else before it returns.

| State | Gate (`member_signing`) | The key port and the transport hold | Factory secrets |
|---|---|---|---|
| No wallet, Locked | any | nothing: no node runs (storage 8.1). The seed source answers 0, so every derivation returns 0 | none |
| Unlocked | AUTO | host: the host secret (transport). Member: one contribution secret per `CONNECT` (transport target table). Public keys may be cached | derived by the key hook per round (`secret(epoch, i + 1)`), wiped by the signing engine as soon as the operation is done |
| Unlocked | WHEN_UNLOCKED, gate open | as AUTO | as AUTO |
| Unlocked | WHEN_UNLOCKED, gate closed | as AUTO | none handed out: the gate is the core's (`may_answer`); a round already answered keeps its keys to its end (12.2) |
| Unlocked | AT_JOIN | as AUTO, and the scoped table: per open per-lobby gate, the lobby's factory and contribution secrets, bound to (scope, values digest) | `secret()` returns 0 for every index: factory keys come only from the scoped table, filled when the person readies with the passphrase and wiped at `forget(scope)`, at every start (the table starts empty) and at lock |

- **What AT_JOIN protects, exactly.** The key port holds no lobby's factory key before the person readies, and none after its check's last attempt ends (12.2, F2). It does not protect against a same-user attacker while storage is unlocked: the seed is in the storage layer's memory then (`local-api.md` 14.3 rule 4's words say so).
- **Open point K1: the join binding (owner to decide).** The member's `join` carries a binding signed with the factory key (`core/lobby/member.c`, `evaluate`), and under AT_JOIN a join without `ready: true` carries no passphrase. So at such a join the program derives the factory key, signs the binding and wipes the key at once. The key port never holds it, but "the factory key is derived only at ready" (`local-api.md` 14.3 rule 1) is not what happens. The two options:
  - (a) sign `join` with the per-lobby contribution key, and send the factory public key (with its proof) with `ready`. This needs a `messages.md` change.
  - (b) keep it as it is, and correct `local-api.md` 14.3 to say that the passphrase is needed at join under AT_JOIN.

  Until the owner decides, the lobby is unchanged and P8 implements today's behaviour: a transient derivation for the binding, wiped at once, never held.
- **Routing #52's key hook (audit M2; integration W4, F1, F4; #79).** #52's node asks the key port for a secret by position only (`keys.secret(epoch, index)`): the factory key once, when the person's ready opens the lobby's gate (it then keeps the gate's secret itself, `gate_secret`), and the contribution key at every nonce signature, abort and ack. So:
  - **only a member under AT_JOIN is scoped** (`gzp_keys_set_role(k, host, at_join)`). A host derives its own pairs for every round it proposes, whatever `--member-signing` says (integration F4);
  - under AT_JOIN, `port_secret` is `gzp_keys_at_join_secret`. A **factory key** comes only from a scope, by position (`gzp_keys_scoped_at`), current epoch, not frozen, so a key the person has not readied for is never handed out, and the one-byte ready flag (audit M4) opens nothing by itself. The **contribution key** of a member slot the key port knows is derived under the policy without a scope, as composite-node.md 12.2 says ("AT_JOIN protects the factory key only");
  - **the ready with the passphrase opens the scope for that one command** (integration W4). The key port keeps the member slots that the node's `slot_opened` and `slot_closed` records name, both saved and read back at start (`gzp_keys_note_slot`, `gzp_keys_drop_slot`). When a `LOBBY_READY` with the passphrase flag (record 14 = 1) reaches the program, the key port opens that slot's scope (`gzp_keys_open_ready`) before the node gets the command, and wipes it as soon as the command has been handled: the node holds the gate's secret from then on, so **the key port holds no factory key outside a ready or a join**. The local API checks the passphrase before it issues the command. The hook runs in the executor's `deliver()` for **every USER_COMMAND**, the local API's and the test command line's alike, and the scope is wiped on every path out of it, a node error included (review of PR 53, H1; T13 step 9). `program_release_build` checks that the hook is in the release build;
  - **a join with the passphrase** (#79: `LOBBY_JOIN` record 24, with the reviewed digest in 26) opens the gate at the join. The node allocates the join's pair inside the command and asks for its factory key there, before `slot_opened` is saved, so the key port cannot know the pair in advance. The join therefore **arms** the key port for that one command (`gzp_keys_arm_join`): it answers one request for a factory key of a **fresh** pair, above every `key_index` seen under the current epoch (`gzp_keys_note_index`), opens the join's scope with it, and the slot that the join saves must name that pair, or the scope is wiped. The arm answers only a pair the core can choose: the first after the highest index, or one of the next `GZP_KEYS_JOIN_TRIES - 1` (8, #55's `LS_KEY_TRIES`, held equal by `tests/program/join_window.py`; review of PR 53, L1). Disarmed and wiped after the command. Since #55 (review B, L-4) the node asks for nothing at a join: it derives a join ready's factory key only once the lobby's terms are here and are the ones joined for, in a later host message, so the armed join opens nothing (T13 step 8);
  - **B25: the join's grant.** So that this later ask is answered with nothing held in between, a join the node took whose arm was not used leaves **a grant** on its own slot (`gzp_keys_grant_join`): the slot with the join's scope, under the current epoch, whose pair is above the highest index seen at the arm (so one this command allocated). The grant is a flag, no secret. `gzp_keys_at_join_secret` answers it **once**, for that slot's factory key (index + 1), derived then and not kept; the node keeps the gate's secret itself as after a ready. Only the program's command gate makes a grant, for a `LOBBY_JOIN` with record 24 that the local API passed with the passphrase (the test command line in the test build); no host message can. A node that asked for another slot, index or epoch gets nothing, as before. The grant goes when the gate closes (the node's `forget` of that scope, which `port_forget` passes on as `gzp_keys_drop_grant`; the join command's own scope wipe keeps it), at a restart or a lock (`forget_all`), with the slot, or if its pair changes; a frozen port neither grants nor answers. The alternative, keeping the armed scope open until the terms came, would have held the pair's two secrets for that time, which L-4 avoids. T13 step 8 joins ready and becomes ready through the grant;
  - **`host_secret`**, #52's port for the host's long-term secret, is `gzp_keys_host`, never the lobby path at (0, 0) (integration F1, folded in at the merge of #52);
  - the join under AT_JOIN still signs its binding with the factory key through `gz_node_crypto_t.sign` (`port_sign`, not the key hook), the derivation K1 found. #59 decided to move the binding to the first ready; its code is not on `main` yet.
- **The scoped table.** At most `GZ_NODE_MAX_SLOTS` (8) entries; opening a gate for a scope that has one replaces it (the old secrets wiped first); the values digest is compared in constant time; a lookup for another digest gets nothing.
- **Protecting keys at rest for WHEN_UNLOCKED** (composite 12.2). The key port writes nothing to disk. At rest the seed is sealed in `keys.gzk` (storage 4.5); in memory while unlocked it is the storage layer's.

## 8. Wiping, constant time, memory locking

- **Wiping.** Every buffer that held a seed, an extended private key, a secret key, a `secp256k1_keypair` or an HMAC state is wiped before the function returns, on success and on every error path, with a wipe the compiler cannot remove (`gzw_wipe`). Every output holding key material is zeroed on failure. The scoped table and the transport's secrets are wiped at `forget`, at lock, at a restart from storage and at `gzp_keys_free`. Tests: a link-time wrap that records every wipe and checks each secret buffer was wiped (as `tests/net/test_wipes.c` does), plus ASan and valgrind runs.
- **Constant time.** Derivation goes through libsecp256k1's constant-time scalar and point code and libcrypto's HMAC-SHA512. No branch or index depends on a secret except the validity results of BIP 32 (secret key zero or above the order), which are public by nature (they change the path taken by every implementation). The scoped table compares values digests with `gzw_ct_equal`. Checked with valgrind's memcheck: the seed is marked undefined and every derivation run; any conditional jump or memory index on secret-dependent data is reported, and each report must be one of the listed points where a value is public by design (a public key, a validity result).
- **Memory locking.** The program's own key buffers are ordinary memory, as storage 8.3 says for keys derived outside the storage layer; core dumps are already off.

## 9. Where the seed comes from, and the unlock interface

`program/keys.h` defines a seed source: `int seed(void *ctx, uint8_t out[64])`, 1 with the BIP 39 seed (the caller wipes it) or 0 while there is none.

- **The program (since #54):** the wallet's unlocked seed through `program/unlock.h`'s `seed()`: `gzp_keys_seed_from_unlock(gzp_wallet_unlock_api(wallet))`. The program comes up locked and derives no key until the unlock (`program.md` 2); a lock wipes the transport's key and the unlock derives it again from the same source.
- **The unit tests:** `program/keys_standin.c`, in the test build only, makes a seed from fixed entropy.

## 10. Tests

| Test | What it shows |
|---|---|
| `tests/program/test_keys.c` | Vectors for every key of section 1 from the BIP 32 test seed and from the test words (24 × `abandon` ... `art`, entropy all zero): host key on signet and testnet4 (different), lobby keys at epochs 0, 1 and 2^31 - 1 and indexes 1, 2, 2^31 - 1, payout scripts j 0 and 1, receive and change addresses. Argument refusals (epoch or index at 2^31, mainnet, a network out of range). Only the current epoch; nothing in a restore start until the new epoch; the scoped table (open, digest match in constant time, replace, forget, forget all, a full table); every invalid-child level forced as in `wallet/tests/test_wallet_rare.c` |
| `tools/keys-vectors.py` | Recomputes every vector with embit (independent BIP 32, BIP 86 and BIP 341) and with a second, standard-library implementation; the C test's table is generated from it and both must agree |
| ct check | Section 8: valgrind with the seed marked secret |
| wipes | Section 8: the wrap test |
| sanitizers, valgrind | The unit tests and the fuzz run under ASan and UBSan, and under valgrind |
| fuzz | `keys.c` parses nothing it is sent (its inputs are numbers from the node and a seed from storage). The fuzz target drives the port with random seeds, epochs, indexes, networks and scoped-table operations, and checks the invariants: deterministic, public key equals the secret's, no key for another epoch, nothing after `forget` |
| mutation | `tools/mutate-keys.py` over `program/keys.c`, every survivor triaged in the pull request |
| T13 `program_derived_keys` | Host and member from the test words: the host key printed at start equals the vector, before and after a restart, and differs between a signet and a testnet4 folder; the member's first link is index 1's key and its `key_index` record says 2; a second `CONNECT` uses index 3; restarted, the same keys; after a restore the epoch changes and the host sees a new key |
| T2 step 3 | A member with two `CONNECT`s to one host: two links, a reply on one never arrives on the other |

## 11. What P8 does not do

- The core changes of section 3 (skip a pair with an invalid child; `epoch_ok` at the draw): the P6a step makes both. Section 5's receive allocator, its record and `payout_script` in `ready`: reported.
- The key hook and `scoped_secret` in `gz_key_port_t` (P4.3, `core/node` signing): P8 provides `gzp_keys_scope_open`, `gzp_keys_scoped` and `gzp_keys_forget` in `program/keys.h` for P4.3 to call, and wires the existing `forget` to them.
- `keys.gzk`, the storage layer's seed and the unlock flow: S6 and P5.
- Registering the purpose number: the owner.

## 12. Channel keys (Slice 2; SL2-A5c, 2026-12-08)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Draft 1 of this section; not itself reviewed. **SAFE lane** (keys). It fixes the branches that `spec/channel.md` 3.1 (open point CN-OP-2) and `spec/exit.md` CH-18 ask to be fixed "before any code". It also fixes the member's node key for invoices (`spec/payment.md` PM-2, PM-D1). **A marked, dated exception to the frozen proto specs (2026-12-08):** this note sits beside `spec/` and governs `signer/` and `program/keys.c`; the edit follows `docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19's recommendation (register row 227, the owner's call pending), to be carried into the new spec set. Nothing here is in code yet. `program/keys.h:46-49` defines branches 0 to 3, and this section adds 4 to 7.

### 12.1 The branches

```
m/254315617'/net'
├── 4'                     a member's channel family (channel.md 3.1)
│   └── epoch'/c'          restore epoch, channel index (12.2)
│       ├── 0'             delayed_payment_basepoint
│       ├── 1'             htlc_basepoint
│       ├── 2'             anchor key A_m (channel.md 3.2)
│       ├── 3'             per-commitment base: the per-commitment seed's input (12.3)
│       └── 4'             node key: signs the channel's invoices, decrypts its onions (payment.md PM-2)
├── 5'                     a member's revocation basepoints: CH-18's own family, used for nothing else
│   └── epoch'/c'          revocation_basepoint secret
├── 6'                     a host's channel family
│   └── epoch'/c'
│       ├── 0'             delayed_payment_basepoint
│       ├── 1'             htlc_basepoint
│       ├── 2'             anchor key A_h
│       └── 3'             payment_basepoint (the host's static to_remote key, channel.md 4.3)
├── 7'                     a host's revocation basepoints
│   └── epoch'/c'
└── 10'                    a member's late keys (LH-1; 2026-12-22; TENTATIVE): used for nothing but late rungs
    └── epoch'/c'          late_key of channel c (spec/channel.md 4.7)
```

| Key | Path | Who uses it, for what | May sign (the signer's rule, `docs/notes/signer.md` 3, to be added with SL2-B2) |
|---|---|---|---|
| Member delayed-payment basepoint | `…/4'/epoch'/c'/0'` | Its `to_local` and second-stage outputs, per-commitment tweaked (BOLT 3) | Sweeps of its own `to_local` and second-stage outputs, `SIGHASH_DEFAULT`, paying its own scripts |
| Member HTLC basepoint | `…/4'/epoch'/c'/1'` | Its HTLC keys, per-commitment tweaked | HTLC transactions under `SIGHASH_ALL` only (`channel.md` CN-12) and its direct claims |
| Member anchor key `A_m` | `…/4'/epoch'/c'/2'` | The keyed anchors of its commitment and HTLC transactions (BIP 86 form) | Anchor children only: the anchor-only child, a wallet-funded child |
| Member per-commitment base | `…/4'/epoch'/c'/3'` | Input to the per-commitment seed (12.3); never a signing key | Nothing |
| Member node key | `…/4'/epoch'/c'/4'` | Invoice signatures (BOLT 11's recoverable ECDSA, the import's `bolt11_encode`); the BOLT 4 final hop's ECDH | BOLT 11 invoice hashes of its own invoices; ECDH for onions on this channel. No transaction |
| Member revocation basepoint | `…/5'/epoch'/c'` | Combined with the host's per-commitment points (BOLT 3) | Penalties only, paying the member's `payout_script` (`spec/exit.md` CH-17, CH-OP-1); after a restore only under C12's exception (`spec/safety-rule.md` C12) |
| Member late key (LH-1, TENTATIVE) | `…/10'/epoch'/c'` | The member-only late leaf on the host's `to_local` and host-offered payment outputs (`spec/channel.md` 4.7), static for the channel, sent as `accept_channel` record 38 | Late rungs only, as `docs/notes/signer.md` 3.1's late-key row; after a restore only under C12's third exception (12.2) |
| Host channel keys | `…/6'/epoch'/c'/k'`, `…/7'/epoch'/c'` | The same roles for the host; `A_h`; its static `payment_basepoint` | As the member's, mirrored; its penalties pay the host's own script |

**Hardened at every step**, as every Gazpacho key (section 1). Channel keys are secrets used one at a time, and no one needs their public children.

**What is not here.**
- The member's output on the host's commitment is not a basepoint. It is the CH-16 key K, a BIP 86 receive-chain key from section 5's one allocator, sent as `to_remote_key` (`spec/messages.md` 14.2), never tweaked.
- The host's per-commitment secrets are random (`spec/exit.md` CH-OP-3), so the host has no per-commitment seed.
- The commitment's own signature uses the factory keys (`spec/channel.md` CN-2), branches 0' and 2', unchanged.
- No channel key is ever a MuSig2 key, and none signs a tree item.

### 12.2 The channel index c

- **One fresh index per opening**, never per seat: a lobby's attempts each open a channel inside their own creation round, with their own funding outpoint, and each gets its own c. The member's and the host's counters are separate, one per role, per epoch.
- **Allocated and saved before use.** c is the highest index saved in the current epoch plus one, starting at 1. **It is reserved in its own record, `channel_index`** (`spec/journal.md` 9.2, `0x0005001c`; `docs/notes/d2-open.md` 4.1; SL2-B9 spec pass, 2026-12-12), saved before any key of c is derived: in the member's `round_signed` batch, before its first partial signature, and in the host's tier-result batch, before its first `open_channel`. This text said "in the `channel_open` record … before the opening message", but the host cannot fill `channel_open` before it has the member's keys (planning review sl2b9plan, M-1). The reservation names one `channel_id`, so a resend for the same channel is not a reuse. A crash before that batch is confirmed loses nothing: no key of c was derived or sent. It is never reused in the epoch, even if the creation fails: a failed attempt's reservations are retired, and a channel whose rebind fails keeps its c. One in-memory allocator per (epoch, role) is seeded at start from the epoch's `channel_index` and `channel_open` records and advanced when a reservation enters a batch, so concurrent rounds of two lobbies never share a c (fix round 1 of #243, 2026-12-13, revbsb M-1). It never reads the signer's table. A reservation is retired only when its attempt is Dead, never at Abandoned: a late-Live channel needs its keys (revbsa M-2). The signer refuses to record an (epoch, role, c) already recorded for another scope, and derives per-c keys only for a c recorded for the caller's scope whose reservation is not ended by Dead (D-lobbykeys-4 (b)). Either refusal is a storage fault.
- **Only the current epoch**, as section 3: the key port derives a channel key of the current epoch only. The one exception is branch 5' under C12's exception: after a restore, a member's revocation basepoint secret of an earlier epoch may be derived at the (epoch, c) its penalty record names (`spec/exit.md` CH-19), only to sign a penalty against a confirmed host commitment (`spec/safety-rule.md` C12). That is why the revocation basepoints have a branch of their own: the exception's code path takes `5'` and an (epoch, c) and can reach no other branch. A test MUST show that it cannot derive any key under `0'`, `2'`, `4'` or `6'` except as the second exception allows, and cannot produce a MuSig2 nonce or partial signature (CH-18).
- **The second exception: sweeping a confirmed commitment after a restore** (fix round 1, review rev178b H1; [CRITICAL], 12.6). Within C12's recovery procedure, which `spec/safety-rule.md` C12 gives to the exit engine alone, a restored member's exit engine MAY derive `4'/epoch'/c'/0'`, `/1'` and `/3'` at the (epoch, c) of the channel's `channel_open` record, or of its penalty record's header (`spec/exit.md` CH-19), which names the same pair (`spec/channel.md` 3.1) and is also kept in the tower and folder copies. It uses `/3'` only to rebuild `pcs_seed` (12.3). It may do so only to sign single-key spends of outputs of a commitment of that channel, the member's or the host's, that is already confirmed with B confirmations: the sweep of its `to_local`; an HTLC-success, or an HTLC-timeout whose other signature it holds from the record or a counting copy; a direct claim of a released payment on the host's commitment, only when the host's per-commitment point for that commitment is known from the journal (otherwise that output is outside what a restore protects, `spec/channel.md` 12.3, CN-OP-13); and second-stage sweeps. Each such spend pays the member's receive chain or its `payout_script`. It never derives the anchor key (`/2'`) or the node key (`/4'`), nothing under `0'`, `2'` or `6'`, and never a MuSig2 nonce or partial signature. **Finding n.** Gazpacho commitments carry no obscured commitment number: lock time 0, nSequence 0xFFFFFFFE (`spec/channel.md` 4.1, D3; `spec/exit.md` CH-23). So the number n of the member's confirmed commitment is found as CH-23 finds a commitment after a restore, by its outputs. For n = 0, 1, 2, … the exit engine derives the per-commitment point from `pcs_seed` at shachain index 2^48 − 1 − n (BOLT 3), builds the `to_local` script, and matches it against the confirmed transaction's outputs. When the commitment has no `to_local`, it builds and matches each payment output's script instead. The scan runs up to the largest commitment number any record or copy holds, plus `PCS_SCAN_GAP` (proposed 2^16). It then continues in further steps of the same size until it finds a match or the person stops it. The wallet shows the scan's progress. A commitment with no `to_local` and no payment output has nothing to sweep. The match fixes n, and with it the per-commitment point used for every key of the sweep (fix round 2, review rev178a R2-M1). Without this exception, the member's `to_local` and every released payment on its own confirmed commitment could never be spent, by anyone: revocation needs a secret the host never received, and the design-2 payout cannot help once the channel output is spent. A restored wallet still publishes no commitment of its own (`spec/exit.md` 6.7, 5.7). This exception only spends one already confirmed. If that commitment was revoked, the host's penalty is valid until the delay ends, and the sweep spends only what the script allows after it. A channel opened after the backup has no `channel_open` record, so its keys are unknown (`spec/safety-rule.md` R7).
- **The third exception: the late sweep** (LH-1, 2026-12-22, TENTATIVE; owner ruling 9, D-lh1spec-10; `spec/safety-rule.md` C12). A restored wallet MAY derive `10'/epoch'/c'` at the (epoch, c) of the channel's `channel_open` record or its penalty record's header, solely to sign a late sweep of a host commitment of that channel confirmed with B confirmations, through a late leaf it rebuilt itself from that key and the host's point (from its backup or a tower's late blob), lock time at least the late height, one input, every output to the current `payout_script`, fee at most V − 330. The code path takes `10'` and an (epoch, c) and can reach no other branch; a test MUST show it cannot derive any key under another branch, nor produce a MuSig2 nonce or partial signature. Branch `10'` exists only for this reason: it is the late key's own family, as `5'` is the revocation basepoints'.
- **The host's mirror** (an [UNCLEAR], 12.6). A restored host MAY derive `6'/epoch'/c'/0'` and `/1'` under the same conditions, for its own confirmed commitment. Its per-commitment points are random (`spec/exit.md` CH-OP-3) and kept in `local_secret`. If its restored journal lacks the point of the confirmed commitment, the host's own `to_local` on it is lost. That is the host's money only, and no member relies on it.
- **c is not in the guard.** A restore starts a new epoch (`spec/journal.md` 8.2), so an old c is never reused after one. A rolled-back journal without a restore could reuse c. 12.3 makes that harmless for the per-commitment secrets, which are the only keys whose reuse could cost money.

### 12.3 The per-commitment seed

`channel.md` 3.3 gives the member BOLT 3's shachain from a 32-byte seed. The seed is

```
pcs_seed = TH("gazpacho/chan-pcs", s3 ‖ funding_txid ‖ u32le(funding_vout))
```

with `s3` the 32-byte secret key at `…/4'/epoch'/c'/3'` and the funding outpoint of `spec/channel.md` CN-1 (index 0 in the first milestone). Both are known when `accept_channel` is built: the member rebuilds the tree before the channel opens inside the creation round. The tag is new, to be registered in `spec/PROTOCOL.md` 8.2 with the code. The seed is derived when needed and wiped after use, never stored.

**Why the funding outpoint is mixed in.** BOLT 3's per-commitment secret n revokes commitment n. If two of the member's channels shared a seed, revoking commitment n on one would hand the host the secret of commitment n on the other. If that is the member's current commitment there, the host could take the member's `to_local` by the revocation path as soon as the member published it. Mixing in the funding outpoint makes the seeds differ whenever the channels differ, even if c were reused after an undetected rollback, or across a lobby's attempts. The other basepoints may repeat across channels without loss: every key they make is tweaked by a per-commitment point (BOLT 3), and the revocation key combines the host's random points (CH-OP-3).

### 12.4 After a restore, and in memory

- **After a restore** the wallet derives no key of an earlier epoch except under the exceptions of 12.2: branch 5' for penalties, the sweep of an already confirmed commitment, and (LH-1 channels, TENTATIVE) branch 10' for a late sweep. It never derives the anchor key or the node key of a pre-restore channel, and re-derives `pcs_seed` and the delayed-payment and HTLC keys only for that sweep. It completes and broadcasts no commitment of such a channel (`spec/channel.md` CN-9, 12.3). Its penalties are pre-signed in the counting copy (`spec/watchtower.md`) or signed from the penalty record with branch 5'.
- **In memory** (section 7's table). Channel secrets are derived per operation by the signer (`signer/`, SL2-B2) and wiped after it, as factory keys are. A locked wallet derives none: its watcher (SL2-D1) broadcasts only pre-signed transactions. The node key is derived per invoice and per incoming onion, while unlocked. A locked wallet issues no invoice and receives no payment (`spec/local-api.md` 17: receiving needs the app open).

### 12.5 Tests owed

- `tools/keys-vectors.py` and `tests/program/test_keys.c`: vectors for every key of 12.1 from the test words, at epochs 0 and 1 and c = 1, 2 and 2^31 − 1, on signet and regtest; `pcs_seed` for two funding outpoints under one c, which must differ; and the first three BOLT 3 per-commitment secrets of each.
- The C12 exception's boundary: a request for branch 5' at an old epoch succeeds only in the penalty operation. A request for `4'/epoch'/c'/0'`, `/1'` or `/3'` at an old epoch succeeds only in the confirmed-commitment sweep, and only against a commitment with B confirmations. Every other branch, and `/2'` and `/4'`, at an old epoch returns 0. Run with the check removed, the same test must show a factory key derived.
- Outcome test for the second exception (regtest): the member's own commitment confirms with a `to_local` balance and one released payment, at a commitment number n ≥ 2 that the restored journal does not record (the backup predates it); the wallet is restored before `W_host` ends. The restored wallet finds n by the scan of 12.2, and the test asserts the n found. A second case gives the wallet only the penalty-record header from a tower copy, with no `channel_open`, and must sweep the same way. A third case is a commitment with no `to_local`, whose n is found from its payment output. The restored wallet sweeps the `to_local` and the payment's second-stage output to its receive chain, with the amounts asserted to the satoshi and the txids recorded. With the exception removed, both outputs stay unspent past the delay, and the test asserts the loss.
- Invalid children at `4'`, `5'`, `6'`, `7'`, `c'` or `k'`: as section 3 (skip the index; at a branch level the seed cannot be used).

### 12.6 Decisions (fix round 1, 2026-12-08)

- `[CRITICAL] A restored wallet sweeping its own confirmed commitment — spec/safety-rule.md C12: the recovery procedure, in the exit engine, "alone may ever derive old keys"; draft 1 of this note allowed only branch 5' — options: (a) only branch 5' (the member's to_local and released payments on a confirmed commitment are lost after a restore); (b) a second, narrow exception for 4'/epoch'/c'/0', /1' and /3', spends of a commitment with B confirmations only, paying the member's own scripts — (b) (12.2): (a) loses money that nobody else can take; (b) signs nothing a host could replay, since it touches no MuSig2 key, nonce, anchor or tree item — revisit if C12 is narrowed further, or if a restore must ever publish a commitment (review rev178b H1).`
- `[OPTIONS] Finding a confirmed commitment's number after a restore (fix round 2, review rev178a R2-M1) — channel.md 4.1 and D3: no obscured commitment number; CH-23: found by txid or by to_local — options: (a) the obscured number (the format does not carry one); (b) a scan over n matching the to_local or payment-output script; (c) store n in a host-independent copy only — (b), with (c)'s copies used as the scan's starting bound: it needs nothing the restore may have lost, and fails only to a longer scan — revisit if a commitment ever carries its number.`
- `[UNCLEAR] C12 and CH-18 still name one exception — safety-rule.md C12 lists the branch-5' exception only; exit.md CH-18 and 6.7 say "the one exception" — options: (a) amend C12 and CH-18 here; (b) owe it to the next safety-rule pass — (b): this fixup stays within the keys pass. Until C12 is amended, keys.md 12.2's second exception is the governing text, and it sits inside C12's own "recovery procedure … alone may ever derive old keys" (review rev178a R2-L2) — revisit at the safety-rule pass.`
- `[UNCLEAR] The host's own sweep after a restore — its per-commitment points are random and journaled, not derived (exit.md CH-OP-3) — options: (a) mirror the exception on 6'; (b) derive the host's points from a seed as the member's — (a) for now: the host's money only — revisit with the host's backup design (SL2-C3c, safety-rule.md H22).`

## 13. The tower backup root (`spec/watchtower.md` 2.4, open point WT-2)

**2026-12-09, the tower build plan's E2 (TB-S2). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Proposed, not reviewed.**

```
k            = the 32-byte BIP 32 secret key at m / 254315617' / net' / 8' / 0'   (every step hardened)
backup_root  = TH("gazpacho/tower-backup-root", k)
```

- **Its own family.** `8'` sits apart from every factory and contribution branch (`0'`, `2'`), the host key (`1'`), the process key (`3'`) and the channel, revocation and node keys that Slice 2 places at `4'` to `7'` (section 12, on the channel engine's branch; numbered 13 here so the two merge). Nothing else is ever derived under `8'`. It has **no restore epoch**: a seed-only restore must find the same `backup_root` (watchtower.md 2.4.1), so the epoch that separates lobby keys after a restore (`safety-rule.md` R2) cannot be part of it.
- **Never a signing key.** `k` is only ever an input to the tagged hash; `backup_root` is only ever an input to the locator and key tags of watchtower.md 2.4 and 2.4.1. LH-1 (TENTATIVE, 2026-12-22) adds one more such tag: `gazpacho/late-point`, the key that encrypts the host's per-commitment point in a late blob to the member (`spec/watchtower.md` 2.7). Neither is passed to a signing, tweaking or public-key function. The hash makes the root a symmetric secret: no point on the curve is ever computed from it, so it cannot be confused with or turned into a key of any coin (`safety-rule.md` C12 untouched). A unit test checks that the derivation never calls a signing function and that the root differs from `k` and from the same path on another network.
- **Per network.** `net'` separates signet, testnet4 and regtest, so one seed's towers see unrelated locators on each.
- **Held.** Derived when needed (a backup blob, a factory blob, the restore scan) and wiped after; never stored, never shown, never in a log.
- **An invalid child** at `8'` or `0'` (about 1 in 2^127 per step): no tower backups can be made from this seed; the wallet says so and counts no tower copy, so CH-20's cap holds (fail closed).

## 14. A member's tower session keys (`spec/watchtower.md` 3.1; `docs/notes/signer-process.md` 5.9)

**2026-12-15, B0-6. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** The derivation is the one fixed by `docs/notes/signer-process.md` 5.9 (decision D-s1design-2), which its reviews accepted.

```
session key (member, toward one tower and one factory) = the BIP 32 secret key at
    m / 254315617' / net' / 9' / epoch' / t'          (every step hardened)
t: the session number, 0 to 2^31 - 1
```

- **Its own family.** `9'` is apart from every other branch, `8'` included: nothing else is derived under `9'`, and a session key is never a key of any coin. It signs only the five member kinds of `watchtower.md` 3.2 (`gazpacho/tower-session`, `-store`, `-extend`, `-delete`, `-query`), typed by kind and exact preimage length in the signer (`gz_sg_tw_session_sign`, `signer/tower_session.c`); a tower kind is refused under it.
- **The epoch.** The signer's own restore epoch (`safety-rule.md` R2). A restore starts a new epoch, so it derives new session keys, and no session key of the new epoch can `extend` or `delete` the old blobs (`watchtower.md` 2.4.1); the backup blobs are still read without a session (2.4).
- **Held.** Only by the signer, derived per call and wiped. The program and its journal hold t and the public key (`core/tower` `gz_twm_session_rec`), never a secret byte.
- **Vectors.** `tools/keys_ref.py` `tower_session`, written to `tests/program/keys_vectors.h` (`KV_TOWER_SESSION`) by `tools/keys-vectors.py` and checked against embit; `signer/tests/test_signer_tower_session.c` checks the signer against them.

[MILESTONE-ONLY] MT-73, The program allocates the tower session number t. Here: the program allocates t, journals it before first use and never reuses it in an epoch, so a rolled-back journal can hand out a t already used and one session key then speaks to two towers, or to one tower for two factories, which links them (privacy, not money: the key signs only tower requests; at one tower the reused session also keeps its old state_blob_size, so stores of another size fail and the factory's acknowledgement never comes, which fails closed). Real 1.0: the signer allocates t per tower and factory and keeps its high-water mark in `signer.gzs` (request 0x0804, piece S1-7). Designed: `docs/notes/signer-process.md` 5.9; `docs/notes/signer-process.md` 6.1.
