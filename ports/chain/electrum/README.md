# The Electrum-protocol backend

Chain sources, pieces 1 and 2 (`docs/MILESTONE-PLAN.md` M7d, roadmap B12, track S2; `docs/SLICES.md`, "Chain sources", row 1). A `gz_chain` (`../include/gazpacho/chain.h`) that asks one server speaking the Electrum protocol (Fulcrum, ElectrumX, electrs) over TLS, or plain TCP to this machine. It has the same interface as the Esplora backend and can be either side of the comparing backend (`chain_multi.h`): an Electrum server and an Esplora server, or two Electrum servers of two operators, are compared exactly as two Esplora servers are, and only what both say counts (`docs/THREAT-MODEL.md` 2.4).

| File | What |
|---|---|
| `include/gazpacho/chain_electrum.h` | The configuration, `gz_electrum_create`, the stream transport interface `gz_stream`, the libcurl stream |
| `electrum.c` | The backend: one connection, one request at a time, the subscriptions, every check below |
| `electrum_parse.c`, `.h` | The strict reply parsers (internal; fuzzed) |
| `stream_curl.c` | The TCP/TLS stream over libcurl (`CURLOPT_CONNECT_ONLY`): the HTTPS transport's library and TLS stack, its certificate checks and its `socks5h://` proxy rule. No new dependency |
| `tests/fake_electrum.c`, `.h` | A made-up regtest chain and scripted fake servers behind `gz_stream`, in the test process |
| `tests/test_electrum.c` | ctest `chain_electrum`; its lying, stalling and refused servers again as `hostile_electrum_servers` (the hostile suite, `tests/hostile/ctest-manifest.json`) |
| `tests/fuzz_electrum_parse.c` | ctest `chain_fuzz_electrum`; libFuzzer with `-DGZ_LIBFUZZER=ON` |
| `tests/mutate_electrum.py` | The mutation run: the faults in `electrum.c` and `electrum_parse.c`, each in a scratch copy |

## The protocol calls used

Protocol versions 1.4 to 1.6 are offered (`server.version`, client name empty: it names nothing, as the HTTP transport's User-Agent does not).

| Port call | Electrum calls | Checked before the answer is given |
|---|---|---|
| `tip` | `blockchain.headers.subscribe`, `blockchain.block.headers` | The header's proof of work (network limit, own target); it must be the last of a chain of headers, each meeting its own proof of work and naming the one before, that links to the held chain (below) and has more work than the branch held |
| `block_hash`, `block_header` | `blockchain.block.header`, `blockchain.block.headers` | The header must be the held chain's at that height (below the held chain: linked down to it, and block 0 is the network's genesis) |
| `script_outputs` | `blockchain.scripthash.subscribe`, `get_history`, `listunspent` | The history hashes to the status the server gave (the protocol's definition); every unspent output is in that history at the same height; every coin's transaction is fetched (`transaction.get`) and must hash to the txid and have output `vout` paying exactly this script and exactly the listed value (M1 of the piece 1 review); every confirmed coin's Merkle branch (`get_merkle`) reaches the root of the held header at its height, with exactly the depth the block's tree has (the coinbase's branch, `id_from_pos`), so an inner node of the tree never passes as a txid |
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

**The held header chain (piece 2).** On every connection, before any script of the wallet is sent, the server's block 0 must be the network's genesis block (another network: `GZ_CHAIN_WRONG_NETWORK`, nothing else asked), and its tip must link, header by header (`blockchain.block.headers`, 2016 at a time), to the chain the backend holds: from the genesis block, or from a checkpoint the configuration names (`has_checkpoint`). A branch that leaves the held chain replaces it only with more work than the held branch has (work counted from each header's `bits`, as Bitcoin Core does); as much work or less is `GZ_CHAIN_BAD_PROOF`, and the first branch seen is kept. A tip below a checkpoint, or another block at its height, is refused. Every confirmation is then checked against the held header at its height, never against a header fetched alone. So a server that serves a fork with less work, lies about the tip, or answers for another network gets no answer believed; it can still withhold.

**The leaf rule (the known Merkle ambiguity).** A 64-byte "transaction" is refused wherever a transaction is read (`gz_txid_from_raw`), and a branch must have exactly the depth of its block's tree, read from the coinbase's own branch (which must reach the same root, at position 0). An inner node of the tree, 64 bytes hashed, therefore cannot stand in for a txid.

**More scripts than the subscription table (M2 of the piece 1 review).** At most `max_subscriptions` scripts (1024 by default) are subscribed. A script asked about once the table is full is never subscribed: each ask polls it (history and unspent outputs, every coin checked as for the others), so no notification for it can arrive and the connection is never dropped because of it. The wallet sees a change to such a script at its next ask, that is at the caller's polling interval, never by a change hint; `gz_electrum_get_state` counts these asks (`polled`). A reconnection renews only the kept subscriptions. Tested at 1,025 and 5,000 scripts (`test_many_scripts`).

**Certificates (piece 2).** With a pin (`cert_pinned`, the SHA-256 of the server's public key, SubjectPublicKeyInfo DER), the key alone decides: any other key is refused, even one a public authority signed, until the person confirms the new one; the key is read back from the handshake and compared before any byte is sent. Without a pin, the certificate must be valid for the host name under the trust store. A refused certificate ends the call with `GZ_CHAIN_BAD_PROOF`, is not retried, and `gz_electrum_get_state` reports the key the server showed (`cert_seen`), read over a second handshake that sends nothing; an accepted TLS server's key is reported too, so the program can show it and pin it on first use (D-electrum2-3). Plain TCP only to this machine's three names, set by the person for a server of their own; an onion host only through the stream's proxy and with TLS (never looked up here).

**A transaction's height.** The protocol has no call giving a transaction's height by its id. The transaction is fetched and its id recomputed, and the height is read from the history of the script of one of its outputs (up to 8; `OP_RETURN` outputs are not indexed by servers and are skipped).

## Every reply is hostile input

- **Size.** One receive buffer (512 KiB by default, at most 1 MiB), allocated once; each call has a cap of its own (4 KiB for a header, 8 KiB for a branch, 160 bytes an entry for lists of at most 1000). A line longer than its cap is `GZ_CHAIN_TOO_LARGE`. Only a transaction too long for the buffer gets a buffer of its own, for that request.
- **Form.** Each reply is one line of JSON-RPC 2.0, read by the port's strict tokenizer (`../json.c`: duplicate keys, non-ASCII bytes and trailing bytes refused). Exactly the expected keys and types; hex lowercase and of the exact length; heights below 2^31, amounts at most 21 million bitcoin, no outpoint or transaction listed twice, history in the protocol's order.
- **Time.** Each request must be answered in full by its time limit (15 s by default): a stall, or a reply that drips in a byte at a time, ends at the limit.
- **The connection.** A reply that is late, too long, malformed, or for another request ends the connection, so no stale reply is ever read as the answer to a later question. The next call connects again, negotiates the version and renews every subscription (the tip and each watched script). Retries (3 by default, 0.5 s then 1 s apart) only for a connection that failed, closed or timed out; a broadcast is never sent again once any of it was written.
- **Notifications** arrive between replies and are read on the way: at most 1000 per reply, only for subscriptions the backend made (a script past the table is never subscribed, so none can come for it); anything else is malformed. They are hints (`gz_electrum_get_state`, `gz_electrum_take_changes`), never answers.
- **Addresses.** TLS for every host but this machine's three names (`localhost`, `127.0.0.1`, `[::1]`), the same rule as the Esplora backend's https, with the certificate rule above. The host goes through `gz_host_normalise`.
- **Mainnet.** The backend reads mainnet but refuses to broadcast there (`GZ_CHAIN_INVALID_ARG`, nothing sent); the program's refusal stays where it is.

The wallet verifies what a server says; a server can withhold but not forge. What one server can still do, as for Esplora: hide a transaction or a coin, report a stale tip (one its chain holds), refuse a package, give false fee rates. A coin whose transaction it withholds is no answer (`GZ_CHAIN_MALFORMED`), never a coin taken on its word. Hiding and disagreement are caught only by comparing two operators (`chain_multi.h`); `test_hides_spend` and `test_hides_coin` show the comparing backend refusing to count what one server hides and reporting the disagreement.

## Tests

`ctest -R 'chain_electrum|chain_fuzz_electrum|hostile_electrum_servers'`. The fake server tells a made-up regtest chain (real regtest genesis, headers ground to meet the regtest target, blocks of 1 to 4 transactions, a second branch from height 4).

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
| Lying coins (piece 2): a value 1 sat high or low, a vout the transaction lacks, an output paying another script (mempool and confirmed), an inner Merkle node with a correct shorter branch and its 64 bytes as the "transaction", a coinbase branch that misses the root, a withheld transaction; one liar against an honest operator | `test_coin_lies` | `GZ_CHAIN_BAD_PROOF` or `GZ_CHAIN_MALFORMED`, no coin written; `GZ_CHAIN_NO_QUORUM` compared |
| 1,025 and 5,000 scripts (piece 2) | `test_many_scripts` | 1,024 subscriptions, the rest polled; a change to a polled script never drops the connection and is found by polling, confirmations included; a reconnection renews only the 1,024 |
| The header chain (piece 2): another network's block 0, a tip that does not link, a tip header that is not the chain's last, scripts held back on a failing connection, a fork with less, equal and more work, a block that is not the held one, a checkpoint (held from it, down from it, a server without it, below it, another block at it), headers short of the count, protocol 1.6's header list | `test_chain_lies` | `GZ_CHAIN_WRONG_NETWORK` or `GZ_CHAIN_BAD_PROOF` and no script sent; more work replaces the branch |
| Certificates (piece 2): not valid and not pinned, pinned, the pinned key changed to one the trust store accepts, plain TCP to this machine | `test_certs` | Refused before anything is sent, once, with the key shown; accepted when pinned; refused again until the new key is confirmed |
| Real servers' error objects (ElectrumX, Fulcrum) | `test_error_forms` | "Not found" and a broadcast refusal read as such; an error with `data` still refused (D-electrum1-12) |

**Mutants:** `python3 -I ports/chain/electrum/tests/mutate_electrum.py -j 2`. Each is killed by the tests, except those the runner's `TRIAGE` explains as equivalent (`el-buffer-cap`; and checks piece 2 keeps as early refusals behind a stronger one: `el-tip-pow`, `el2-connect-pow`, `el2-depth-pinned`, `el2-coinbase-pos`, `el2-depth-coinbase`). The checks added for the mutants that survived the first run name them ("Kills NAME").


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
- D-electrum1-11 [UNCLEAR] Plain TCP is refused for every host but this machine's, so an onion server reached over Tor without TLS cannot be configured. Piece 2 keeps this: an onion host needs TLS and the stream's proxy (D-electrum2-5).
- D-electrum1-12 [OPTIONS] Replies must carry `"jsonrpc":"2.0"`, and error objects exactly `code` and `message`. Not yet checked against live servers: a server adding `data` to errors would be refused until allowed.
- D-electrum1-13 [OPTIONS] The mutant list lives in its runner in this directory, not in `tools/deep-checks.py`'s `TOOLS` (a shared file other jobs edit, whose entries set the merge queue's shards). Registering it there is part of the next piece.

Piece 2:

- D-electrum2-1 [OPTIONS] Scripts past the subscription table (M2). Options: never subscribe them and poll on each ask; subscribe, answer, then `blockchain.scripthash.unsubscribe` (protocol 1.4.2 and later only); evict the least recently used. Chose never subscribing: it works on every version offered, no notification for such a script can arrive, so nothing drops the connection, and the table never churns. The cost: a change to one of them is seen at the caller's next ask (its polling interval), not by a hint. Revisit if wallets routinely watch more than 1024 live scripts.
- D-electrum2-2 [OPTIONS] Tying a coin to its transaction (M1). Options: fetch every listed coin's transaction (mempool coins included) and hold output `vout` to the listed script and value, plus the leaf rule (64-byte transactions refused, the branch depth held to the coinbase's); or only hold the depth to the block's count; or narrow the claim to "txid inclusion only". Chose the full check: one `transaction.get` per coin (cached) and one coinbase branch per block. Replaces piece 1's D-electrum1-2 wording: a confirmed coin is now the transaction's real output, in a block of the held chain.
- D-electrum2-3 [OPTIONS] Certificates; the chain-source documents say nothing. Options: (a) a pin per server, the key's SHA-256 shown to the person and confirmed on first use, a changed key refused until confirmed; (b) the trust store and host name only (most Electrum servers' certificates are their own, so this refuses most of them); (c) the trust store, then pin what was accepted. Built: with a pin, the key alone (a); without, the trust store (b), with the key of a refused or an accepted server reported so the program can offer (a) or (c). The safest default, a changed key refused until the person confirms, holds whenever a pin is set. For the owner: whether the program pins automatically on the first connection a trust store accepts (c), or always asks (a). Revisit with the settings screen.
- D-electrum2-4 [DEVIATION] The held header chain starts at the genesis block unless a checkpoint is configured, so the first connection on signet downloads about 330,000 headers (about 26 MB, 2016 a request); they are held in memory (at most 600,000, about 36 bytes each). Difficulty changes are not recomputed (each header's `bits` within the network limit and met by its hash); work is still counted from `bits`, so a cheaper fork cannot outweigh the held one without as much work. Revisit with a checkpoint list shipped with the program.
- D-electrum2-5 [DEVIATION] An onion host is reached only through the stream's proxy and only with TLS; the name is never looked up without a proxy (`GZ_STREAM_E_CONNECT`). Plain TCP stays limited to this machine (D-electrum1-11).
- D-electrum2-6 [UNCLEAR] A coin, or a confirmation's transaction, that a server lists but withholds is `GZ_CHAIN_MALFORMED` (no answer), not a new result code; the comparing backend makes it `GZ_CHAIN_NO_QUORUM`. Revisit if the program needs to tell withholding from a broken reply.

## The next piece

Wiring it into the program: a setting for Electrum servers (host, port, TLS, pin, checkpoint, operator), the screen that shows a server's key and asks the person to confirm it (D-electrum2-3), the default list with the two signet operators of `docs/notes/chain-port.md` section 11, `gz-chain --electrum`, the chain worker's interrupt hook for `gz_stream_curl_interrupt`, onion hosts over the Tor setting, and the mutation runner's registration in `tools/deep-checks.py` (D-electrum1-13).
