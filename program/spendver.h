/* SPDX-License-Identifier: MIT */
/* The verifier of a spend one chain source reports alone (fix round 3, D-chainwire-17, D-chainwire-18;
 * spec/local-api.md 20.3.1, "Verified spends from one source"): gz_multi_config.verify_spend in the program.
 *
 * It accepts exactly the form every legitimate spender of an output the wallet watches for a protective answer
 * has: a transaction with ONE input, an empty scriptSig and a witness of ONE 64-byte item, spending a P2TR output
 * (OP_1 <32-byte key>) by its key path, the item a valid BIP 340 signature by that output key over the BIP 341
 * signature hash (hash type default, no annex) computed with the output's amount and script. A channel's funding
 * output (the MuSig2 key of member and host, key path only: gz_ch_funding_script) and its commitments (revoked or
 * not), the factory's funding and every tree and kickoff output with their spenders, and a cooperative close are
 * all built that way. The check is the signing library's own (gz_sign_tx_verify), the one the engines use on
 * signed transactions; nothing here interprets a script.
 *
 * Refused, so never told (they wait for the sources to agree): a spender with more than one input (another
 * input's spent output is not known, and BIP 341's signature hash covers every input's amount and script); a
 * 65-byte signature (an explicit hash type: none of the wallet's own spenders has one); an annex; a script-path
 * spend (a tapscript leaf would have to be executed: [OPTIONS] D-chainwire-20); a P2WPKH, P2WSH or any
 * non-witness output (none of the watched outputs a protective answer depends on is one). Thread-safe: it uses
 * the library's static context, which can verify. */
#ifndef GZP_SPENDVER_H
#define GZP_SPENDVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool gzp_verify_spend(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount,
                      const uint8_t *script, size_t script_len);

#endif
