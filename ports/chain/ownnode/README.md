# The own-node backend

Chain sources, the own-node piece (`docs/MILESTONE-PLAN.md` M7d, "a person can ... use their own chain source"; `docs/SLICES.md`, "Chain sources", row 2). A `gz_chain` (`../include/gazpacho/chain.h`) that asks the person's own Bitcoin Core node over its JSON-RPC interface, pruned nodes included. It has the same interface as the Esplora and Electrum backends.

SLICES row 2: the node validates everything itself, and nothing about the wallet leaves the machine; broadcasts go out through the node's peers; on a pruned node, blocks below the prune height are gone, so a restore that must find history older than that needs another source. This backend gives that last case its own result, `GZ_CHAIN_NEEDS_OTHER_SOURCE`, and never a "not found".

| File | What |
|---|---|
| `include/gazpacho/chain_ownnode.h` | The configuration, `gz_ownnode_create`, the state, the RPC transport interface `gz_rpc_transport`, the libcurl transport |
| `ownnode.c` | The backend: connecting, the credential, every port call, the block cache, the search memo, pruning |
| `ownnode_parse.c`, `.h` | The strict reply parsers and the block and transaction reader (internal; fuzzed) |
| `rpc_curl.c` | HTTP POST over libcurl, TCP or a Unix socket, https to a TLS front; no proxy, no redirects, the body counted as it arrives |
| `tests/fake_node.c`, `.h` | A scripted fake Bitcoin Core behind `gz_rpc_transport`: a made-up regtest chain, mempool, pruning, reorganisations, the Authorization header, scripted stalls and replies |
| `tests/test_ownnode.c` | ctest `chain_ownnode` |
| `tests/fuzz_ownnode_parse.c` | ctest `chain_fuzz_ownnode`; libFuzzer with `-DGZ_LIBFUZZER=ON` |
| `tests/ownnode_regtest.py`, `tests/ownnode_probe.c` | ctest `chain_ownnode_regtest`: a real bitcoind (`GZ_BITCOIN_BIN`), skipped (77) without one |
| `tests/mutate_ownnode.py` | The mutation run over `ownnode.c` and `ownnode_parse.c` |

## Connecting

- **Where.** `127.0.0.1` and the network's RPC port by default (signet 38332, testnet3 18332, testnet4 48332, regtest 18443), or a Unix socket that carries the node's HTTP (Bitcoin Core itself listens on TCP only; a socket is for a forwarder the person runs). Any host other than `localhost`, `127.0.0.1` or `[::1]` is refused unless `allow_remote` is set. `tls` sends https to a TLS front the person put before the node.
- **The credential.** The node's `.cookie` file (read at connection, and read once more when the node answers 401: the node writes a new cookie each time it starts), or an rpcauth user and password. It is sent only in the Authorization header; it is never logged, put in a URL, in `gz_ownnode_state`, in `gz_chain_describe`, or in any reason text, and it is wiped when the backend is destroyed. A wrong credential is `GZ_CHAIN_REJECTED` (why: `AUTH`) and is not retried; an unreadable cookie is `GZ_CHAIN_UNREACHABLE` (why: `CREDENTIAL`) with nothing sent.
- **The node.** On first use: `getnetworkinfo` (28.0 or later, else `GZ_CHAIN_UNSUPPORTED`), `getblockchaininfo` (its `chain`), `getblockhash 0` (the configured network's block 0), `getindexinfo txindex`. **A node on the main network is refused at connection**, whatever the configuration says (`GZ_CHAIN_WRONG_NETWORK`, why `MAINNET`), and so is a node on another chain or with another block 0; the refusal is sticky, so nothing more is ever sent, broadcasts included. A configuration naming the main network is refused at creation. Every later call reads `getblockchaininfo` again: the tip, the prune height, and whether the node is still in its initial block download (`GZ_CHAIN_UNREACHABLE`, why `SYNCING`, as is error -28, warming up).

## The RPC calls used

| Port call | RPC calls | Checked before the answer is given |
|---|---|---|
| `tip` | `getblockchaininfo`, `getblockheader HASH false` | The header hashes to the tip's hash and meets its proof-of-work target for the network; the tip seen last is still on the chain, or a reorganisation is counted |
| `block_hash`, `block_header` | `getblockhash`, `getblockheader` | The same header checks. Headers stay on a pruned node: answered at every height |
| `block_summary` | `getblockhash`, `getblockheader`, `getblock HASH 0` | The block is read whole: its first 80 bytes are the checked header, every transaction parses, the first and only the first is a coinbase, nothing is left over, and the Merkle root of the txids computed here is the header's (`GZ_CHAIN_BAD_PROOF` otherwise). The count and the coinbase come from the block, not from a claim |
| `tx_status` | `getmempoolentry`; then with `-txindex` `getrawtransaction TXID true` (and `getblockheader HASH true`), else the blocks searched | A confirmation is believed only when the transaction is found in a block read whole as above, on the active chain |
| `raw_tx` | `getrawtransaction TXID false` (mempool or `-txindex`), else with the block found | The bytes parse and hash to the txid |
| `merkle_proof` | as `tx_status` | The branch is computed here from the block's txids |
| `script_outputs` | `scantxoutset start [raw(SCRIPT)]`, `getblockhash` per coin, `gettxout TXID N true`, `getrawmempool` and `getrawtransaction` for the unconfirmed part | Every coin pays the script asked about, at a height not above the scan's own, no outpoint twice, amounts exact to the satoshi; its block is the active chain's at its height; a coin spent in the mempool is left out; unconfirmed coins are read from the transactions themselves |
| `script_history` | the blocks from `history_floor` to the tip, and the mempool | Counted from the blocks read whole: every transaction paying the script or spending a coin that paid it |
| `outspend` | `gettxout TXID N true`; `gettxspendingprevout`; else the blocks from the one that made the output | A mempool spender is fetched and must spend the outpoint; a confirmed spend is found in a block read whole. An output neither unspent nor spent anywhere is `GZ_CHAIN_MALFORMED` |
| `broadcast` | `sendrawtransaction HEX MAXFEERATE` | The answer is the txid of what was sent. "Already" (in the chain, known) counts only once the node is seen to have it. Never sent twice: a time-out is not retried |
| `broadcast_package` | `submitpackage [P, C] MAXFEERATE` | Each entry is found by the wtxid computed here and must name the right txid. No such method (or refused by `rpcwhitelist`): `GZ_CHAIN_UNSUPPORTED` with "package relay unavailable: ...", nothing sent, as the other backends report it |
| `fee_estimates` | `estimatesmartfee` for 1, 2, 3, 6, 12, 24, 144, 504, 1008 | Each rate exact (BTC/kvB with 8 decimals is sat/kvB), at most 5000 sat/vB; the target is the one the node says it answers for |
| `mempool_min` | `getmempoolinfo` | `mempoolminfee`, exact, at most 5000 sat/vB |

## Every reply is hostile input

The address configured may not be the node the person thinks it is, so nothing is believed unchecked.

- **The envelope** is matched exactly as Core 28 and later writes it for a JSON-RPC 2.0 request, with the request's own id, and the value inside is read by the port's strict tokenizer (`../json.c`: duplicate keys, non-ASCII bytes and trailing bytes refused). Required members must be present with exactly their type; members a parser does not read are allowed (each Core version adds some) but must still be valid JSON (D-ownnode1-6). Hex is lowercase and of the exact length; amounts are digits with at most 8 decimals, no sign or exponent, at most 21 million bitcoin.
- **Size.** One reply buffer of 1 MiB, allocated once; each call has a smaller cap of its own (256 bytes for a hash, 512 for a header). Only a whole block (up to 8 MiB of hex) gets a buffer of its own, for that request. Lists are capped (1000 coins, 1000 mempool transactions).
- **Time.** Each request has its time limit (30 s; 300 s for a UTXO scan, which reads the whole UTXO set). Up to 3 tries, 0.5 s then 1 s apart, after a refused connection (nothing was sent) or a time-out of a request that changes nothing; a broadcast or a package is never sent again once it may have arrived.
- **HTTP.** 200 only; 401 is the credential, 403 a method the node does not allow (`GZ_CHAIN_UNSUPPORTED`), 503 starting; anything else is `GZ_CHAIN_MALFORMED`.

## A pruned node

The prune height is read from `getblockchaininfo` on every call.

| Asked | Answer |
|---|---|
| The tip, headers and block hashes at any height | Answered |
| Current coins of a script | Answered (`scantxoutset` reads the UTXO set, which a pruned node keeps whole), also coins made below the prune height |
| Mempool, broadcast, packages, fees | Answered |
| A block, a transaction, a Merkle branch, a spend at or above the prune height | Answered |
| A block below the prune height (`block_summary`) | `GZ_CHAIN_NEEDS_OTHER_SOURCE`, why `PRUNED` |
| A transaction not found from the prune height up, when `history_floor` is below the prune height | `GZ_CHAIN_NEEDS_OTHER_SOURCE`: it may be in a block the node no longer has. Never `GZ_TX_UNKNOWN` |
| A script's history when `history_floor` is below the prune height | `GZ_CHAIN_NEEDS_OTHER_SOURCE`: a history with a part missing would be a wrong "never used" |
| A spend of an output made below the prune height, not found above it | `GZ_CHAIN_NEEDS_OTHER_SOURCE` |
| A block the node says is pruned when read (error -1, "pruned data") | `GZ_CHAIN_NEEDS_OTHER_SOURCE`, the node's words kept |

`history_floor` is the wallet's birthday: a wallet born at or above the prune height needs nothing the node dropped, and gets full answers ("unknown" is final for it). The same result marks a search longer than `max_scan_blocks` (why `SCAN_LIMIT`); a node with `-txindex` finds transactions without searching.

## Searching the chain

Core keeps no index by script and no index of spends, and an index of transactions only with `-txindex` (which a pruned node cannot have). A transaction or a spend is found by reading blocks, newest first for a transaction, from the output's block up for a spend. Each block is read whole and checked once and kept in a cache of 32 by default; a search that found nothing remembers the range it read and the hash at its top, so a poll reads only the blocks that came since (and starts again after a reorganisation below that top). A found answer is used again only while its block is still at its height on the active chain.

## The comparing backend

An own node is used **alone**, not as one side of the comparing backend: SLICES row 2 says the node validates everything itself, and the comparing backend's quorum counts operators, with a minimum of two (`chain_multi.h`), so a single node could never answer through it. Its `describe` still names the operator (`this-machine` for a local node), so a program may put it beside public servers as one side if a person asks for that; the comparing backend then counts `GZ_CHAIN_NEEDS_OTHER_SOURCE`, like every code other than an answer or "not found", as no reply (D-ownnode1-1).

## Tests

`ctest -R 'chain_ownnode|chain_fuzz_ownnode'`. The fake node tells a made-up regtest chain: the real regtest block 0, then blocks ground to the regtest target holding transactions the tests build.

| Case | Test | Outcome asserted |
|---|---|---|
| Configuration | `test_config` | Each refusal at creation (main network, a remote host not asked for, two or no credentials, a user with a colon, a socket with a host, numbers out of range, an operator name not canonical); nothing sent |
| Normal sync | `test_normal_sync` | Every port call's answer, field by field; `gz_chain_confirm_tx` three deep over the backend; the Authorization header; broadcasts (new, again, already in a block, a double spend refused with the node's words); a package; no package (method missing, and refused by a whitelist) |
| A pruned node | `test_pruned` | What it answers (tip, old headers, recent blocks, current coins also from below the prune height, mempool spends) and `GZ_CHAIN_NEEDS_OTHER_SOURCE` for each kind of old history, nothing written; full answers for a wallet born above the prune height; a block pruned between two looks |
| The wrong network | `test_wrong_network` | Main network, another test network, another block 0, a switch to the main network after a good connection: `GZ_CHAIN_WRONG_NETWORK`, sticky, no broadcast or package ever sent; an old node; a syncing node; a node warming up |
| Wrong credentials | `test_credentials` | `GZ_CHAIN_REJECTED`, not retried; the secret in no state or description; a cookie rewritten by a restart read again; a cookie still refused; a missing or broken cookie file: nothing sent |
| A stall | `test_stall` | `GZ_CHAIN_UNREACHABLE` after exactly 3 limits and 2 waits; a stalled broadcast and a stalled package sent once; a refused connection retried (nothing was sent); a stalled UTXO scan with its own limit; another scan running (`BUSY`); scans not allowed |
| Oversize replies | `test_oversize` | `GZ_CHAIN_TOO_LARGE`, nothing written: a reply over its call's cap, a mempool over the limit, more coins than room, a transaction longer than the buffer |
| Malformed replies | `test_malformed` | 22 envelope and chain-state cases (`GZ_CHAIN_MALFORMED`; a header for another block or with an impossible target: `GZ_CHAIN_BAD_PROOF`), a block of another header, a wrong Merkle root, a block cut short, 10 bad scans, another transaction's bytes, another txid for a broadcast, "already known" not then shown, package answers about the wrong transactions, a refusal of one side with the node's words, fees and minimum out of range, a mempool spender that spends something else, an output neither unspent nor spent |
| A reorganisation | `test_reorg` | The new tip and the count of reorganisations; a remembered confirmation not believed once its block left the chain; back in the mempool, then confirmed at the new height; a spend found, then reorganised away; the chain shorter than the tip seen last |
| The search | `test_search` | The search limit (`SCAN_LIMIT`); `-txindex` (found without a search, "unknown" final, an index naming a block that does not hold the transaction: `GZ_CHAIN_BAD_PROOF`); a poll reads only new blocks; a cache of one block |
| The parsers | `test_parse` | The envelope, error objects, amounts, the readers on junk |
| What the first mutation run found untested | `test_mutant_kills` | A good answer under HTTP 500 or 201; a tip whose header hashes right but whose target is too easy; an unconfirmed coin spent by another mempool transaction; more unconfirmed coins than room; a package refused as a whole with clean entries; a mempool-spend answer about another outpoint; the index's bytes of another transaction, and its block off the chain; a polled miss starting again when its remembered top left the chain; the block reader's rules one by one (leftover bytes, no coinbase, a coinbase second, a non-canonical count, a witness marker with the wrong flag, the last transaction of an odd row) |

**The regtest test** (`chain_ownnode_regtest`, with `GZ_BITCOIN_BIN`): a real bitcoind 29.2 started by the script, asked through the libcurl transport: sync, a broadcast seen in the mempool and in the script's outputs, mined and checked six deep, the block, the bytes and the branch, the history; a spend unspent, in the mempool, in a block; a package through `submitpackage`; a reorganisation (the spend's block invalidated, two empty blocks in its place: the spend back in the mempool, then confirmed at the new height); a wrong cookie refused; and a pruned node (`-prune=1 -fastprune`, `pruneblockchain`), set up in about 15 s: the tip, an old header, a recent block, a current coin made below the prune height, then `needs-other-source` for an old block, an old transaction, its bytes, a script's history, an unknown transaction and a spend of an old coin, and "unknown" for a wallet born above the prune height.

**Fuzzing:** `fuzz_ownnode_parse` feeds every parser, the block and transaction readers (every branch of a block it reads is checked against the header), and the whole backend fed arbitrary results, under the sanitizer build.

**Mutants:** `python3 -I ports/chain/ownnode/tests/mutate_ownnode.py -j 2`: 82 faults in `ownnode.c` and `ownnode_parse.c`. The first run killed 61; each of the 21 survivors got a test first (`test_mutant_kills` and sharpened cases elsewhere, each naming its mutant), and 19 are now killed. The run on the final code: 81 killed, 1 equivalent. `on-cache-height` is triaged in the runner's `TRIAGE` as equivalent (a block hash names one block at one height). `on-outputs-cap` is killed, but only because the list is written past its end and the corrupted heap makes the test crash, which depends on memory layout. Its `TRIAGE` entry stays as the fallback, and the dependable proof is AddressSanitizer: building the mutant with `-fsanitize=address,undefined` and running `chain_test_ownnode` (which provokes it in `test_mutant_kills`) reports "heap-buffer-overflow".

**Not tested here:** the libcurl transport over a Unix socket or https (it builds with the port's warnings; the regtest test uses it over TCP); a node older than 28.0 for real (the refusal is tested on the fake).

## Decisions

- D-ownnode1-1 [OPTIONS] The comparing backend and an own node: alone (chosen: SLICES row 2, the node validates everything itself; the quorum's minimum of two operators could never be met by one node) or one side beside public servers (still possible: the backend names its operator `this-machine`). The program's setting chooses, in the next piece.
- D-ownnode1-2 [DEVIATION] "Needs another source" is a new result, `GZ_CHAIN_NEEDS_OTHER_SOURCE` (16), declared in `chain.h` beside the enum rather than in it, with its name in `gz_chain_result_name`: other jobs' exhaustive switches over the enum (`program/diag_chain.c`) would otherwise stop compiling under `-Werror`, and `program/` is not this piece's to touch. It takes their fallback (unknown, unreachable) until the wiring adds it to the enum. The comparing backend counts it as no reply.
- D-ownnode1-3 [OPTIONS] Confirmations are checked inside the backend: a block is read whole and held to its checked header before a confirmation, a count, a coinbase or a branch from it is believed (as the Electrum backend checks, D-electrum1-2). Costs one block read per block, kept down by the cache and the memo.
- D-ownnode1-4 [OPTIONS] Finding a transaction without `-txindex`: search blocks from the tip down to `history_floor` within `max_scan_blocks` (chosen), or require `-txindex` (a pruned node cannot have it). Beyond the floor or the limit the answer is "needs another source", never "unknown".
- D-ownnode1-5 [UNCLEAR] The fee-rate ceiling: the port's `broadcast` and `broadcast_package` carry none, so the backend takes it from its configuration (`max_fee_rate_sat_per_kvb`, default 1000 sat/vB, at most the port's 5000 sat/vB limit) and passes it to the node as `maxfeerate`. The wiring sets it from the program's ceiling.
- D-ownnode1-6 [DEVIATION] Unread members of a reply are allowed (still strict JSON, no duplicate keys), where the Esplora parsers require exactly the expected fields: each Core version adds members to `getblockchaininfo`, `getnetworkinfo` and the others, and refusing them would break on every upgrade. Required members are exact.
- D-ownnode1-7 [OPTIONS] The oldest node: 28.0 (chosen: JSON-RPC 2.0 replies, `submitpackage` on every network) or older with the JSON-RPC 1.0 envelope and no packages off regtest.
- D-ownnode1-8 [OPTIONS] A remote node: refused unless `allow_remote`; plain HTTP to it is then allowed (a node on the home network), `tls` for a TLS front. A remote node over Tor is the Tor setting's, in the wiring.
- D-ownnode1-9 [OPTIONS] A node still in its initial block download answers nothing (`GZ_CHAIN_UNREACHABLE`, why `SYNCING`): its "unknown" and its coins would be wrong until it catches up.
- D-ownnode1-10 [OPTIONS] `script_history` is counted from blocks read from `history_floor` to the tip (Core has no index by script); with the floor below the prune height, or a range longer than `max_scan_blocks`, it is "needs another source".
- D-ownnode1-11 [OPTIONS] The mutant list lives in its runner in this directory, as the Electrum backend's (D-electrum1-13), not in `tools/deep-checks.py` or the shared mutant registry, which other jobs edit; registering it is part of the wiring.
- D-ownnode1-12 [UNCLEAR] `server_status` in broadcast results is the HTTP status of the node's answer (200), or 403 for a package refused by a whitelist.

## The next piece

Wiring it into the program: a setting for the own node (host or socket, port, cookie path or user, the birthday as `history_floor`), its place among the chain sources (alone, D-ownnode1-1), `GZ_CHAIN_NEEDS_OTHER_SOURCE` in the enum and in `program/diag_chain.c` (D-ownnode1-2), the fee ceiling from the program (D-ownnode1-5), `gz-chain --node`, the chain worker's interrupt hook for the transport, and the mutation runner's registration (D-ownnode1-11).
