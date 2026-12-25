# The Electrum-protocol backend

Chain sources, piece 1 (`docs/MILESTONE-PLAN.md` M7d, roadmap B12, track S2; `docs/SLICES.md`, "Chain sources", row 1). A `gz_chain` (`../include/gazpacho/chain.h`) that asks one server speaking the Electrum protocol (Fulcrum, ElectrumX, electrs) over TLS, or plain TCP to this machine. It has the same interface as the Esplora backend and can be either side of the comparing backend (`chain_multi.h`): an Electrum server and an Esplora server, or two Electrum servers of two operators, are compared exactly as two Esplora servers are, and only what both say counts (`docs/THREAT-MODEL.md` 2.4).

| File | What |
|---|---|
| `include/gazpacho/chain_electrum.h` | The configuration, `gz_electrum_create`, the stream transport interface `gz_stream`, the libcurl stream |
| `electrum.c` | The backend: one connection, one request at a time, the subscriptions, every check below |
| `electrum_parse.c`, `.h` | The strict reply parsers (internal; fuzzed) |
| `stream_curl.c` | The TCP/TLS stream over libcurl (`CURLOPT_CONNECT_ONLY`): the HTTPS transport's library and TLS stack, its certificate checks and its `socks5h://` proxy rule. No new dependency |
| `tests/fake_electrum.c`, `.h` | A made-up regtest chain and scripted fake servers behind `gz_stream`, in the test process |
| `tests/test_electrum.c` | ctest `chain_electrum` |
| `tests/fuzz_electrum_parse.c` | ctest `chain_fuzz_electrum`; libFuzzer with `-DGZ_LIBFUZZER=ON` |
| `tests/mutate_electrum.py` | The mutation run: 72 faults in `electrum.c` and `electrum_parse.c`, each in a scratch copy |

## The protocol calls used

Protocol versions 1.4 to 1.6 are offered (`server.version`, client name empty: it names nothing, as the HTTP transport's User-Agent does not).

| Port call | Electrum calls | Checked before the answer is given |
|---|---|---|
| `tip` | `blockchain.headers.subscribe` | The header's proof of work (network limit, own target); the hash is computed from it |
| `block_hash`, `block_header` | `blockchain.block.header` | The same proof-of-work checks |
| `script_outputs` | `blockchain.scripthash.subscribe`, `get_history`, `listunspent` | The history hashes to the status the server gave (the protocol's definition); every unspent output is in that history at the same height; every confirmed output's Merkle branch (`get_merkle`) reaches the root of its checked header, at a height not above the server's own tip |
| `script_history` | `subscribe`, `get_history` | The history hashes to the status |
| `tx_status` | `transaction.get`, `get_history` of an output's script, `headers.subscribe`, `block.header`, `get_merkle` | The bytes hash to the txid; a confirmation is believed only after its Merkle branch reaches the checked header's root |
| `merkle_proof` | as `tx_status` | The branch reaches the root (`gz_chain_confirm_tx` then adds its own checks) |
| `raw_tx` | `transaction.get` | The bytes parse and hash to the txid |
| `outspend` | `transaction.get`, `listunspent`, `get_history`, `transaction.get` of each history entry (at most 200) | The spender's input names the outpoint; its confirmation is checked as above; an output neither unspent nor spent by anything listed is a contradiction (`GZ_CHAIN_MALFORMED`) |
| `block_summary` | `block.header`, `transaction.id_from_pos` | The coinbase's branch reaches the root; the transaction count is found from the tree and held to the header (below) |
| `broadcast` | `transaction.broadcast` | The answer is the txid of what was sent; "already known" is believed only if the server then shows the transaction; never sent twice |
| `broadcast_package` | `transaction.broadcast_package` (protocol 1.6 only) | Below 1.6, or "no such method": `GZ_CHAIN_UNSUPPORTED` with the reason "package relay unavailable ...", and nothing is sent, as the Esplora path reports a missing package endpoint |
| `fee_estimates` | `blockchain.estimatefee` for 1, 2, 3, 6, 12, 24, 144, 504, 1008 | Bitcoin per kB (decimal or exponent form) converted exactly to sat/kvB, rounded up, at most 5000 sat/vB; -1 is "no estimate" |
| `mempool_min` | none | `GZ_CHAIN_UNSUPPORTED` (`blockchain.relayfee` is the node's relay floor, not the mempool minimum) |

**The transaction count of a block.** The protocol has no call for it. The coinbase's branch gives the tree's depth d; the last position that exists is found between 2^(d-1) and 2^d - 1 with `id_from_pos`; that position's own branch must reach the header's root and have the shape only the last transaction has (wherever it is a left node, its right neighbour is the copy Bitcoin makes of the last node of an odd row). A server that cuts the count short is caught (`GZ_CHAIN_BAD_PROOF`, test `test_wrong_merkle`).

**A transaction's height.** The protocol has no call giving a transaction's height by its id. The transaction is fetched and its id recomputed, and the height is read from the history of the script of one of its outputs (up to 8; `OP_RETURN` outputs are not indexed by servers and are skipped).

## Every reply is hostile input

- **Size.** One receive buffer (512 KiB by default, at most 1 MiB), allocated once; each call has a cap of its own (4 KiB for a header, 8 KiB for a branch, 160 bytes an entry for lists of at most 1000). A line longer than its cap is `GZ_CHAIN_TOO_LARGE`. Only a transaction too long for the buffer gets a buffer of its own, for that request.
- **Form.** Each reply is one line of JSON-RPC 2.0, read by the port's strict tokenizer (`../json.c`: duplicate keys, non-ASCII bytes and trailing bytes refused). Exactly the expected keys and types; hex lowercase and of the exact length; heights below 2^31, amounts at most 21 million bitcoin, no outpoint or transaction listed twice, history in the protocol's order.
- **Time.** Each request must be answered in full by its time limit (15 s by default): a stall, or a reply that drips in a byte at a time, ends at the limit.
- **The connection.** A reply that is late, too long, malformed, or for another request ends the connection, so no stale reply is ever read as the answer to a later question. The next call connects again, negotiates the version and renews every subscription (the tip and each watched script). Retries (3 by default, 0.5 s then 1 s apart) only for a connection that failed, closed or timed out; a broadcast is never sent again once any of it was written.
- **Notifications** arrive between replies and are read on the way: at most 1000 per reply, only for subscriptions the backend made; anything else is malformed. They are hints (`gz_electrum_get_state`, `gz_electrum_take_changes`), never answers.
- **Addresses.** TLS, with the certificate and host name verified, for every host but this machine's three names (`localhost`, `127.0.0.1`, `[::1]`), the same rule as the Esplora backend's https. The host goes through `gz_host_normalise`.
- **Mainnet.** The backend reads mainnet but refuses to broadcast there (`GZ_CHAIN_INVALID_ARG`, nothing sent); the program's refusal stays where it is.

What one server can still do, as for Esplora: hide a transaction or a coin, report a stale tip, refuse a package, give false fee rates. Hiding and disagreement are caught only by comparing two operators (`chain_multi.h`); `test_hides_spend` and `test_hides_coin` show the comparing backend refusing to count what one server hides and reporting the disagreement.

## Tests

`ctest -R 'chain_electrum|chain_fuzz_electrum'`. The fake server tells a made-up regtest chain (real regtest genesis, headers ground to meet the regtest target, blocks of 1 to 4 transactions, a second branch from height 4).

| Case | Test | Outcome asserted |
|---|---|---|
| Normal sync | `test_normal_sync`, `test_multi_agrees` | Every port call's answer, field by field; `gz_chain_confirm_tx` over the backend and over two Electrum servers compared |
| A server hides a spend, a confirmed coin, a transaction, a mempool coin | `test_hides_spend`, `test_hides_coin` | `GZ_CHAIN_DISAGREE`, nothing counted, the report shows each server's answer; for the mempool coin the agreed part stands, flagged `unconfirmed_differs` |
| Wrong Merkle branch; a block count cut short | `test_wrong_merkle` | `GZ_CHAIN_BAD_PROOF` from every call that relies on it; `GZ_CHAIN_NO_QUORUM` in the comparing backend |
| Headers with bad work: below their own target, at the tip, too easy for the network, from another chain | `test_bad_work` | `GZ_CHAIN_BAD_PROOF`, nothing written |
| Oversize replies | `test_oversize` | `GZ_CHAIN_TOO_LARGE`, the connection dropped, the next call reconnects |
| Malformed replies (37 kinds) | `test_malformed`, `test_parse_history` | `GZ_CHAIN_MALFORMED`, nothing written |
| Each consistency check alone (an unspent output outside the history or at another height, a branch labelled with another height, a confirmation above the announced tip, a null status with a history, a transaction listed under none of its scripts, another txid for a broadcast, another transaction's bytes, a bad coinbase branch, a cached check after the header changed, list order) | `test_each_check` | The one check's refusal, nothing written |
| A stall, a drip, a stalled broadcast, a server down | `test_stall` | `GZ_CHAIN_UNREACHABLE` within attempts x limit; the broadcast sent once |
| Reconnection and resubscription | `test_reconnect` | Both subscriptions renewed on the new connection before the request; a change while away and a change by notification are both seen |
| A reorganisation | `test_reorg` | The new block, height and hash everywhere; back to the mempool; two operators on two branches disagree |
| Packages, refusals, "already known" | `test_packages` | As in the table above |
| Configuration and mainnet | `test_config` | Refusals at creation; no request sent for a mainnet broadcast |

**Mutants:** `python3 -I ports/chain/electrum/tests/mutate_electrum.py -j 2`. Each of the 72 is killed by the tests, except `el-buffer-cap`, which is equivalent (reason in the runner's `TRIAGE`). The checks added for the mutants that survived the first run name them ("Kills NAME").

**Not tested here:** the libcurl stream against a real TLS server (`stream_curl.c` builds with the port's warnings but no test opens a socket); a live server.

## Decisions

- D-electrum1-1 [OPTIONS] The TCP/TLS transport: libcurl's `CONNECT_ONLY` (the library, TLS stack, certificate checks and proxy rule the HTTPS transport already uses) or a socket and OpenSSL of our own. Chose libcurl: no new dependency and one TLS configuration.
- D-electrum1-2 [DEVIATION] Confirmations are checked inside this backend: `tx_status`, `script_outputs`, `outspend` and `merkle_proof` report a confirmation only after its Merkle branch reaches a header that passed its proof-of-work checks. The Esplora backend passes the claim on and leaves the check to `gz_chain_confirm_tx`. Stricter; it costs a header and a branch per confirmation, kept down by a cache of checked (txid, height, block) triples.
- D-electrum1-3 [OPTIONS] A transaction's height: from the history of one of its outputs' scripts, or from `transaction.get` with `verbose` (not offered by every server, and Bitcoin Core's whole decoded transaction to parse). Chose the history.
- D-electrum1-4 [OPTIONS] A block's transaction count: found from the tree and held to the header (above), or taken as stated (the protocol states none). Chose the tree: about d + 3 requests, only for `gz_chain_confirm_tx`.
- D-electrum1-5 [OPTIONS] `outspend`: the unspent list, then the script's history scanned (at most 200 transactions), since protocol 1.4 to 1.6 has no outpoint call. Fulcrum's `blockchain.outpoint.subscribe` would answer in one request; it is not in the protocol versions offered.
- D-electrum1-6 [DEVIATION] Mainnet broadcasts and packages are refused inside this backend, before anything is sent; the Esplora backend leaves the refusal to the program.
- D-electrum1-7 [UNCLEAR] JSON-RPC error replies carry no reliable meaning across servers. An error to a lookup (`transaction.get`, `block.header`, `get_merkle`, `id_from_pos`) is read as the server's "not found"; an error to a list call or a fee estimate as `GZ_CHAIN_REJECTED`; an error to a broadcast as a refusal with the server's words.
- D-electrum1-8 [OPTIONS] A watched script's history is held to the status the server gives on subscription (asked twice before `GZ_CHAIN_MALFORMED`, as a notification may land between), and unspent outputs must appear in that history. Costs two requests a call; closes the gap where one call of a server contradicts another.
- D-electrum1-9 [UNCLEAR] `server_status` in broadcast results is 0 for this backend (the field is an HTTP status).
- D-electrum1-10 [DEVIATION] The client name sent in `server.version` is empty.
- D-electrum1-11 [UNCLEAR] Plain TCP is refused for every host but this machine's, so an onion server reached over Tor without TLS cannot be configured yet: the next piece settles it with the Tor setting.
- D-electrum1-12 [OPTIONS] Replies must carry `"jsonrpc":"2.0"`, and error objects exactly `code` and `message`. Not yet checked against live servers: a server adding `data` to errors would be refused until allowed.
- D-electrum1-13 [OPTIONS] The mutant list lives in its runner in this directory, not in `tools/deep-checks.py`'s `TOOLS` (a shared file other jobs edit, whose entries set the merge queue's shards). Registering it there is part of the next piece.

## The next piece

Wiring it into the program: a setting for Electrum servers (host, port, TLS, operator), the default list with the two signet operators of `docs/notes/chain-port.md` section 11, the screens, `gz-chain --electrum`, the chain worker's interrupt hook for `gz_stream_curl_interrupt`, onion hosts over the Tor setting (D-electrum1-11), a local TLS test of `stream_curl.c` against a server on 127.0.0.1, and the mutation runner's registration in `tools/deep-checks.py` (D-electrum1-13).
