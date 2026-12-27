/* SPDX-License-Identifier: MIT */
/* chain.broadcast's vsize (spec/diagnostics.md B17): gzpc_tx_vsize against
 * Bitcoin Core's own answer (bitcoin-tx -json) for recorded signet
 * transactions, with and without witness data, and 0 for bytes that are not
 * one transaction (cut short, a byte too many, a count past the end); the
 * hook gzpc_vsize answers 0 with the mode off (DG-T6a) and the parse with
 * it on. */
#include "diag_chain.h"

#include "../check.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* signet 8690387a...6c9a (ports/chain/tests/data/tx_a_hex.txt): size 244, vsize 163 */
static const char *TX_A =
    "020000000001011b966982cbdfb0c2d93239eaf2bf7181a7d15593d0190c17070a3ed9a1fc72c80200000000fdffffff"
    "0388a5b30101000000160014bd484b70bac323af0e2b7cbf242a146ffa68199100000000000000000d6a0b636f696e62"
    "696e2e6f7267f8a7000000000000160014ea6f435d306838385ae16fa43b0cebb6c2f0cdb902473044022028a06b8775"
    "32ce05f9601fa818f9686454951173418d5a4eb7b515ffdc42f4b20220640bc9802771f8ac8256f3d370a5f839a7c566"
    "905a9fc4f02dafbd82c5254d4d0121035816e06e6967e6c51ed8b1ae2d39a886dc33a5dc17bf99305fda569b4b48750b"
    "00000000";
/* the same without its witness data: size 135, vsize 135 */
static const char *TX_A_LEGACY =
    "02000000011b966982cbdfb0c2d93239eaf2bf7181a7d15593d0190c17070a3ed9a1fc72c80200000000fdffffff0388"
    "a5b30101000000160014bd484b70bac323af0e2b7cbf242a146ffa68199100000000000000000d6a0b636f696e62696e"
    "2e6f7267f8a7000000000000160014ea6f435d306838385ae16fa43b0cebb6c2f0cdb900000000";
/* signet coinbase f5b99c0f...8f54 (tx_coinbase_hex.txt): size 261, vsize 234 */
static const char *TX_CB =
    "020000000001010000000000000000000000000000000000000000000000000000000000000000ffffffff0f03de0605"
    "0a2f7369676e65743a332ffeffffff02a1ad2a95000000001600141ebfbc64c4d28f44c7afac95df51b1281986e6de00"
    "00000000000000776a24aa21a9ed374f6a5cbedf14c8db09940073a4cc9885530c68fa5db904021361699ff0600d4c4f"
    "ecc7daa249004730440220280123fab0afe120adefd0a3498447e564a4e144fd4dcf292782805027c972320220187538"
    "6e601d0aea57dfafe1a75554a551d62b09295bc8b9c0da6f7db0d16e1c01000120000000000000000000000000000000"
    "0000000000000000000000000000000000dd060500";

static size_t unhex(const char *h, uint8_t *out, size_t cap)
{
    size_t n = strlen(h) / 2;
    if (n > cap)
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1)
            return 0;
        out[i] = (uint8_t)v;
    }
    return n;
}

int main(void)
{
    static uint8_t b[1024], c[1024];
    size_t n;

    n = unhex(TX_A, b, sizeof b);
    CHECK(n == 244 && gzpc_tx_vsize(b, n) == 163);
    n = unhex(TX_A_LEGACY, b, sizeof b);
    CHECK(n == 135 && gzpc_tx_vsize(b, n) == 135);
    n = unhex(TX_CB, b, sizeof b);
    CHECK(n == 261 && gzpc_tx_vsize(b, n) == 234);

    /* not one transaction: every cut is 0, a byte too many is 0 */
    n = unhex(TX_A, b, sizeof b);
    for (size_t cut = 0; cut < n; cut++)
        CHECK(gzpc_tx_vsize(b, cut) == 0);
    memcpy(c, b, n);
    c[n] = 0;
    CHECK(gzpc_tx_vsize(c, n + 1) == 0);
    /* an input count far past the end (0xff and eight bytes) */
    memcpy(c, b, n);
    c[6] = 0xff;
    memset(c + 7, 0xff, 8);
    CHECK(gzpc_tx_vsize(c, n) == 0);
    /* a script length past the end */
    n = unhex(TX_A_LEGACY, b, sizeof b);
    memcpy(c, b, n);
    c[4 + 1 + 36] = 0xfe;
    CHECK(gzpc_tx_vsize(c, n) == 0);
    CHECK(gzpc_tx_vsize(NULL, 10) == 0);

    /* The hook the broadcast calls: no parse with the mode off (DG-T6a). */
    n = unhex(TX_A, b, sizeof b);
    CHECK(!gzd_on() && gzpc_vsize(b, n) == 0);
    /* With the mode on (its flag alone: no writer needed for a parse), the parse. */
    atomic_store(&gzd_live, 1);
    CHECK(gzd_on() && gzpc_vsize(b, n) == 163);
    atomic_store(&gzd_live, 0);
    return check_done();
}
