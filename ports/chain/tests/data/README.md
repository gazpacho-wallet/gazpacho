# Recorded chain server answers

Response bodies saved byte for byte from public chain servers on 2026-11-11, from the project's build server, with `curl`. The unit tests feed them to the Esplora backend through a fake transport, so no test in the default run touches the network. They are also the starting corpus for the mutation tests and for a real fuzzer later.

Unless a file name says otherwise, mempool.space and blockstream.info returned exactly the same bytes for the request (compared with `cmp` when recorded), so one copy is kept.

## Signet

Base addresses: `https://mempool.space/signet/api` and `https://blockstream.info/signet/api`.

The subject is transaction A, `8690387a65262437580d45b77f1cb0792faff46cecb72c5ee22390e5193a6c9a`, at position 1 of block 329438. Its output 0 is spent by input 0 of the "spender", `ee18add119d09dc5b01cde93367391947495b656c30c5935cbde8374aa9d944b`, in block 329439. Its output 2 pays 43000 sat to the script `0014ea6f435d306838385ae16fa43b0cebb6c2f0cdb9` and was unspent when recorded. Transaction B, `a8f29683fcf6687b0944580cca8ee91b44c7ce3fa79fddcafc3c33334e5f411f`, is at position 2 of the same block.

| File | Request |
|---|---|
| `block_hash_329437.txt`, `..38`, `..39` | `GET /block-height/{height}` |
| `header_329437.txt`, `..38`, `..39` | `GET /block/{hash}/header` |
| `tx_a_status.json`, `tx_b_status.json`, `tx_spender_status.json` | `GET /tx/{txid}/status` |
| `tx_a_hex.txt`, `tx_spender_hex.txt` | `GET /tx/{txid}/hex` |
| `tx_a_merkle_proof.json`, `tx_b_merkle_proof.json`, `tx_spender_merkle_proof.json` | `GET /tx/{txid}/merkle-proof` |
| `tx_a_outspend_0.json` (spent), `tx_a_outspend_2.json` (unspent) | `GET /tx/{txid}/outspend/{vout}` |
| `utxo_script_a2.json` | `GET /scripthash/c7ecf6689f2f6ac8edddcd98b48ab7ab6283d59ccf1c692124f86ba503387cd0/utxo`. The key is SHA-256 of the script, not reversed. The reversed key returned `[]` on both servers |
| `fee_estimates_mempool.json` | `GET /fee-estimates` on mempool.space (HTTP status 203) |
| `fee_estimates_blockstream.json` | `GET /fee-estimates` on blockstream.info (HTTP status 200) |
| `post_known_mempool.txt`, `post_known_blockstream.txt` | Body of the HTTP 400 answer to `POST /tx` with transaction A, which was already confirmed. The two operators word the refusal differently |

## Package answers (POST /txs/package)

The pair is signet run 2's F3 root kickoff, `007eb1735bda195614e251db66d7cfc1f9ad8a169f3fdfd1841053de2ff00ab6` (wtxid `c47686307c3a330cef3a2066de6aef3357e0d186263c0ea34f7479b42d3f2fcd`), and its anchor-only child, `eaacd193074f7dc9b474dbac131fa0f7111bdcd89bee4c8a0d81f4d0fbe472bb` (no witness), both mined in block 334752 (`package_f3_parent_hex.txt`, `package_f3_child_hex.txt`, no trailing newline).

At `/txs/package` both operators run Esplora's electrs (Blockstream's and mempool.space's forks), which read Core's `submitpackage` result into their own record (`SubmitPackageResult`, `TxResult`, `MempoolFeesSubmitPackage` in `src/daemon.rs` of both) and write it out again with `serde_json`: every key always present, an absent optional field written `null`, amounts as floats in shortest form (`0.0`, `2.4e-6`), the `tx-results` keys in no fixed order. Core itself leaves absent fields out. Answered with HTTP 200 whenever Core's RPC call succeeds, whatever the result.

mempool.space also answers at `/api/v1/txs/package` with its own backend (`backend/src/api/bitcoin/bitcoin.routes.ts`, `$submitPackage`: `res.send(result)` of the RPC client's parsed answer): Core's keys in Core's order, absent fields left out, no nulls, every number written again by JavaScript (`0`, `0.0000024`, `0.0000103`). The chain port asks `/txs/package` first, so on signet it reads electrs' shape; the parser takes both. electrs writes amounts as serde_json writes an f64 (ryu): decimals while the point falls within 5 places left of the first digit (`0.00001`, `0.0000103`), an exponent past that (`2.4e-6`); Python's `repr` turns to an exponent a decade sooner, so `tools/electrs_format.py` lays the digits out itself (`tests/tools/test_electrs_format.py` pins each fixture byte for byte).

Core 28 to 30 leave a transaction they never evaluated out of `tx-results` (the map can be partial or `{}`); Core's master branch lists it with `"error":"package-not-validated"`.

| File | What |
|---|---|
| `package_confirmed_blockstream.json` | Recorded on 2026-12-11 byte for byte: blockstream.info's answer to the pair sent again after it was mined (no coin moved). mempool.space could not be reached from the build server that day |
| `package_accepted_electrs.json` | Written: the answer for the pair accepted (Core's `VALID` result, as electrs writes it), what both servers sent at `/txs/package` on 2026-12-11 at 16:05 UTC and the old parser refused |
| `package_in_mempool_electrs.json` | Written: both already in the mempool (Core's `MEMPOOL_ENTRY`: no effective fee rate, so two more nulls) |
| `package_other_witness_electrs.json` | Written: the parent there under another witness (Core's `DIFFERENT_WITNESS`: only `other-wtxid`; the wtxid is made up) |
| `package_refused_electrs.json` | Written: refused as Core 28 to 30 write it, the parent with Core's words, the unevaluated child left out |
| `package_not_validated_electrs.json` | Written: the same as Core's master branch writes it, the child as `package-not-validated` |
| `package_policy_electrs.json` | Written: the whole package refused by a package rule before any transaction result (`"tx-results":{}`) |
| `package_mixed_electrs.json` | Written: the parent already in the mempool (`MEMPOOL_ENTRY`), the child refused |
| `package_accepted_mempool_v1.json` | Written: the accepted answer as mempool.space's own backend sends it at `/api/v1/txs/package` |

## Other networks (header and transaction checks only)

| File | Request |
|---|---|
| `mainnet_header_0.txt`, `mainnet_header_1.txt` | `GET https://blockstream.info/api/block/{hash}/header` for mainnet blocks 0 and 1 |
| `mainnet_legacy_tx_hex.txt` | `GET https://blockstream.info/api/tx/f4184fc596403b9d638783cf57adfe4c75c605f6356fbc91338530e9831e9e16/hex`, a transaction with no witness data |
| `testnet4_header_a.txt`, `testnet4_header_b.txt` | `GET https://mempool.space/testnet4/api/block/{hash}/header` for testnet4 blocks 160697 and 160698 |

Answers that are short fixed strings (`{"confirmed":false}`, `{"spent":false}`, `Block not found`, `Transaction not found`) are written in the tests directly; they were observed on both servers the same day.
