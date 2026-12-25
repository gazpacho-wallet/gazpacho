/* SPDX-License-Identifier: MIT */
/* The verifier of a spend one chain source reports alone (spendver.h; fix round 3). */
#include "spendver.h"

#include <secp256k1.h>

#include "gazpacho/signing.h"

bool gzp_verify_spend(void *ctx, const uint8_t *raw, size_t len, uint32_t vin, uint64_t amount,
                      const uint8_t *script, size_t script_len)
{
    (void)ctx;
    /* one input (index 0) spending a P2TR output: anything else is not verified in full */
    if (raw == NULL || script == NULL || vin != 0 || script_len != 34 || script[0] != 0x51 || script[1] != 0x20)
        return false;
    /* one input, empty scriptSig, one 64-byte witness item, BIP 340 over BIP 341's default hash */
    return gz_sign_tx_verify(secp256k1_context_static, raw, len, amount, script) == 1;
}
