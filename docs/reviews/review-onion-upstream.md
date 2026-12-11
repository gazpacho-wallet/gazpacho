# Review of upstream's onion code against BOLT 4 (SL2-C4a)

Piece SL2-C4a of `docs/SLICE-2-PLAN.md`: a read-only review, decision S2-D6 (`spec/payment.md` PM-6). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

**What was read.** SuperScalar at the pinned commit `50f7fa138b437af9b7a10acae8cd65986356810f` (the pin of `core/superscalar/IMPORT.md`):

- `src/onion.c` (435 lines) and `include/superscalar/onion.h`;
- `src/onion_last_hop.c` (253 lines) and `include/superscalar/onion_last_hop.h`;
- what they call: `hmac_sha256` (`include/superscalar/noise.h`, in `src/noise.c`), `sha256`, and OpenSSL's `EVP_chacha20`.

`onion_message.c`, `onion_msg.c` and `onion_msg_relay.c` are BOLT 4's onion messages and BOLT 12's, which Slice 2 does not use. They were not reviewed.

**Read against** BOLT 4 (`04-onion-routing.md`) and BOLT 1's TLV rules (`01-messaging.md`) from `lightning/bolts` at `191462825ae341f0a27098765c075f01ca9bc6c2` (2026-10-19), with its test vector `bolt04/onion-test.json`. Nothing was run against upstream's code; every finding below is from reading.

## Verdict

**Fails.** Upstream's onion does not produce or accept BOLT 4 packets:

- the HMACs commit to the wrong associated data;
- the filler and the starting padding are not BOLT 4's;
- the amounts and the expiry are written and read at fixed width, where BOLT 4 has truncated integers;
- the final-hop decryption checks no HMAC at all.

So it cannot reproduce BOLT 4's test vector, and it could not exchange onions with any other implementation. The two findings marked **money** let a party change a payment's amount or expiry, or replay an onion under another payment, without the receiving node noticing.

Fixing it would mean rewriting most of both files. S2-D6 names the fallback for this case: option (b), Gazpacho's own BOLT 4 onion. SL2-C4b builds that (`core/onion`), and holds it to BOLT 4's test vector.

## Every difference

Line numbers are at the pin. "BOLT 4" means `04-onion-routing.md` unless another file is named.

### A. Authentication

| # | Where | Upstream | BOLT 4 | Effect | Severity |
|---|---|---|---|---|---|
| A1 | `onion.c:283-286` (build), `:324-328` (peel) | The HMAC covers `hop_payloads ‖ ephemeral_pubkey` | `HMAC256(mu, hop_payloads ‖ associated_data)`, the associated data being the `payment_hash` (Packet Construction; Onion Decryption) | The onion is not bound to the payment. An onion taken from one payment verifies under any other `update_add_htlc`, so the hash an HTLC carries is not authenticated. Any packet built to the standard fails upstream's check, and the other way round | **Money**, interop |
| A2 | `onion_last_hop.c:220-253` (`onion_last_hop_decrypt`) | Decrypts and parses the final layer **without checking its HMAC** | The reader MUST compute and compare the HMAC first, and abort if it differs | Anyone on the path can flip bits in the final payload's amount, expiry or `payment_secret`; the payee reads whatever results. A caller of this function has no integrity at all | **Money** |
| A3 | `onion.c:329` | HMAC compared with `memcmp` | "MUST use a constant time comparison" | Timing leak of the expected HMAC | Low |
| A4 | Not present | No replay check | "if `hmac` has previously been received … MUST abort … unless the preimage is known" | Left to the caller; upstream's API does not expose the HMAC to make it possible | Low (caller's) |

### B. The packet's construction

| # | Where | Upstream | BOLT 4 | Effect | Severity |
|---|---|---|---|---|---|
| B1 | `onion.c:242-243` | The mix header starts as 1,300 zero bytes | 1,300 bytes from ChaCha20 keyed by `generate_key("pad", session_key)` | Wrong packet bytes (the vector fails). The unused tail is zeros, which leaks how much of the packet the route uses | Interop, privacy |
| B2 | `onion.c:237-240`, `:274-280` | No filler. After encrypting each layer it **zeroes** the last `outer_shift[i]` bytes of the ciphertext, then computes the HMAC over that | The filler: the bytes each hop's own padding (1,300 zeros, obfuscated by its `rho` stream) will produce, written over the tail at the innermost layer only (Filler Generation) | Not BOLT 4. Each hop sees a tail of zeros in place of the filler, which tells it its position and the route's length. For three or more hops upstream's own peel and build disagree: hop 2 receives bytes of hop 1's stream where hop 2's HMAC was computed over zeros, so its HMAC fails. Two hops happen to agree with each other, but not with any other implementation | Interop, privacy, correctness at 3+ hops |
| B3 | `onion.c:248-262` | Shifts and writes each hop's data, then XORs the whole 1,300 bytes | The same, but the filler goes in at the innermost iteration (B2) | Follows from B2 | Interop |
| B4 | `onion.c:209-227`, `:258` | Each hop's payload is checked against 1,300 bytes on its own, not the sum | The sum of every `shift_size` must fit in 1,300 bytes | A route whose payloads exceed 1,300 bytes is built silently truncated (the `memmove` drops the end) and fails at a later hop | Correctness |
| B5 | `onion.c:204` | Each hop's payload capped at 256 bytes | Payloads up to 1,300 bytes less the HMACs; the vector has one of 275 bytes | Valid routes refused | Interop (low) |
| B6 | `onion.c:152-157`, `:160` | Session key, ephemeral private keys and shared secrets left on the stack; no wipe | — (hygiene) | Secrets linger in memory | Low |

### C. The hop payload (TLV)

| # | Where | Upstream | BOLT 4, BOLT 1 | Effect | Severity |
|---|---|---|---|---|---|
| C1 | `onion.c:101`, `:104`, `:114` (write); `onion_last_hop.c:160-188` (read) | `amt_to_forward` and `total_msat` always 8 bytes, `outgoing_cltv_value` always 4 bytes | `tu64` and `tu32`: truncated, minimal (no leading zero byte). BOLT 1: a reader MUST fail on a non-minimal truncated integer | Upstream's onions are invalid to a reader that follows BOLT 1. A standard writer's minimal fields are not found by upstream's reader, so it fails, or worse misses the field (C3) | Interop |
| C2 | `onion_last_hop.c:142-213` | Unknown types skipped whatever their parity; types not checked to increase; a type may repeat (the last wins) | BOLT 1: fail on an unknown **even** type; types MUST strictly increase; fail otherwise | A payload with a mandatory feature this node does not know is accepted as if it were absent | Medium |
| C3 | `onion_last_hop.c:147-154`, `:161`, `:171`, `:179`, `:190` | A truncated or malformed record ends the loop with success. A known type of the wrong length is silently ignored | BOLT 1: a malformed stream MUST fail | A `payment_data` of the wrong length looks like no `payment_data` at all | Medium |
| C4 | `onion_last_hop.c:108-132` | BigSize decoded without the minimal-encoding check | BOLT 1: a non-minimal BigSize MUST fail | Two encodings of one payload | Low |
| C5 | `onion.c:340-346` | The payload length: BigSize `0xfd` at most; no check that it is at least 2 | Lengths 0 and 1 are reserved: "If the `payload_length` is less than two: MUST abort" | Legacy-format payloads not refused | Low |
| C6 | `onion.c:116-131` | The keysend record (type 5482373484) is written **before** the AMP record (type 14), and AMP is dropped silently when there is no room | Types strictly increasing; nothing dropped silently | Invalid payloads (not used by Slice 2) | Low |
| C7 | `onion_last_hop.c:206-207` | Type `0x0e` named "nested trampoline onion"; types 10, 12, 16 and 18 (route blinding, metadata) ignored | BOLT 4 assigns 10, 12, 16, 18; trampoline is not in BOLT 4 | Route blinding read as absent (not used by Slice 2) | Low |

### D. Peeling and the final hop

| # | Where | Upstream | BOLT 4 | Effect | Severity |
|---|---|---|---|---|---|
| D1 | `onion.c:354` | The final hop is detected by **the presence of `payment_data`** | The final hop is the one whose `next_hmac` is all zeros | A payer can make a relay believe it is the final hop by adding `payment_data` to the relay's payload, and the other way round. The node then applies the wrong set of checks | Medium (**money** for a relay that settles as final) |
| D2 | `onion.c:356-361` | The next packet is the plaintext shifted left with **zeros** appended | The 1,300 bytes are XORed with a 2,600-byte stream over `hop_payloads ‖ 1,300 zeros`, so the appended tail is stream bytes (Filler Generation) | The next hop's HMAC, computed by a standard builder over the filler, fails. This is B2 seen from the peeling side | Interop |
| D3 | `onion.c:339-345` | A BigSize `0xfe` or `0xff` length fails the peel | Allowed by BigSize (it cannot fit 1,300 bytes anyway) | None in practice | None |
| D4 | `onion_last_hop.c:248` | Requires 32 bytes after the payload, but never reads them | The final hop's `next_hmac` must be all zeros | No check that this is really the final layer | Low |

### E. Failure messages

| # | Where | Upstream | BOLT 4 | Effect | Severity |
|---|---|---|---|---|---|
| E1 | `onion.c:392-435` | A 256-byte failure packet, its HMAC over 224 bytes | `hmac(32) ‖ failure_len(2) ‖ failuremsg ‖ pad_len(2) ‖ pad`, with the failure message padded so that the packet is at least 292 bytes; the `um` HMAC covers everything after it; `attribution_data` (BOLT 4 "Returning Errors") | Wrong size, so it decrypts no standard failure | Interop |
| E2 | `onion.c:392-410`, `onion.h:73-85` | Takes `session_keys` and treats them as the shared secrets ("The session key IS the shared secret already") | Uses each hop's shared secret, which `onion_build` neither returns nor keeps | The API cannot be used as documented | Correctness |
| E3 | Not present | No way for an erring node to build a failure packet | "Erring node", "Intermediate nodes" | Not implemented | — |

Slice 2 carries the failure code beside the message (`spec/payment.md` decision; `messages.md` 14), so E1 to E3 do not affect it yet.

### F. Dependencies and fit with Gazpacho's core

| # | Where | Upstream | Gazpacho's core | Effect |
|---|---|---|---|---|
| F1 | `onion.c:21`, `onion_last_hop.c:21` | OpenSSL's `EVP_chacha20`, a cipher context created per call | The core calls nothing outside itself but the memory routines and listed secp256k1 calls (`tools/check-core-isolation.sh`) | Could not run in the core |
| F2 | `onion.c:264`, `onion_last_hop.c:36`, `:89` | `malloc`, `calloc` per layer | The core does not allocate | As F1 |
| F3 | `onion.c:15` | `hmac_sha256` from `noise.c`, the BOLT 8 transport, which the import does not take | — | The import would grow by the transport's file |
| F4 | `onion.h:49-53`, `:62-67`; `onion_last_hop.h:79-82` | `onion_peel` and `onion_last_hop_decrypt` take the node's **private key** | The core holds no key (`signer/`); a peel needs ECDH with the node key, which only the signer can do | The node key would have to leave the signer |
| F5 | `onion.h:21-46` | The hop structure carries keysend, AMP and trampoline fields | Slice 2 uses none (PM-6) | More code to review than Slice 2 needs |

### G. What matches BOLT 4

- The shared secret: `secp256k1_ecdh` with its default hash, SHA-256 of the compressed point (`onion_last_hop.c:72`, `onion.c:172`). The comment at `:71` says "x coordinate"; the code is right and the comment wrong.
- The key derivation: `HMAC256(key type, ss)` with the type's bytes and no terminating zero (`onion.c:29-33`).
- The stream: ChaCha20 with a zero 96-bit nonce and counter 0 (`onion.c:41`).
- The blinding: `SHA256(epk ‖ ss)`, the private key multiplied on build, the public key on peel (`onion.c:179-190`, `:363-376`).
- The version byte 0, checked on peel (`onion.c:308`).
- The innermost `next_hmac` all zeros (`onion.c:246`).

## What SL2-C4b does instead

Gazpacho's own BOLT 4 onion in `core/onion`, pure C11 like the rest of the core:

- the stream: its own ChaCha20 (RFC 8439's vectors);
- the HMAC: its own HMAC-SHA256 over the core's SHA-256 (RFC 4231's vectors);
- the ECDH for the build: secp256k1's;
- the ECDH for the peel: a port, so the node key stays in the signer (F4).

It answers every row above that touches a payment:

| Row | How SL2-C4b answers it |
|---|---|
| A1 | The payment hash is the associated data |
| A2, D1, D4 | Every layer's HMAC is checked, in constant time (A3), and the final hop is the one whose `next_hmac` is zero |
| B1, B2, D2 | The `pad` key and BOLT 4's filler |
| B4 | The payloads' total is checked |
| C1 to C5 | Strict BOLT 1 TLV and `tu64`/`tu32` |

It passes `bolt04/onion-test.json`: the packet byte for byte, and each of the five hops peeled with its key.

**Not built, and left with the caller:**

- failure packets (E1 to E3); the code beside the message stands in for them;
- route blinding;
- the replay check of A4. The channel engine refuses a payment id it has seen, but not an `hmac` seen before. In Slice 2's two hops, the host would only see a replay from the payer itself, which pays twice for it.
