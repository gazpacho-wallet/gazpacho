/* SPDX-License-Identifier: MIT */
/* The program's pace for each chain server (program/pchain.c, gzp_chain_pacer): one pacer per
 * server, whichever client asks for it (the chain worker's, the loop's lookups, the wallet's
 * scan), so that together they keep one pace per server. A public server is asked at most once
 * every two seconds; the local test chain and a server on this machine get none: each client keeps its
 * own pace, as before (signet run 2's preparation:
 * mempool.space answered nothing for minutes after about 33 requests at four a second). */
#include <stdio.h>
#include <string.h>

#include "pchain.h"

static int failures, checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);       \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

int main(void)
{
    char again[64];
    gz_esplora_pacer *a = gzp_chain_pacer("https://mempool.space/signet/api", 0);
    gz_esplora_pacer *b = gzp_chain_pacer("https://blockstream.info/signet/api", 0);
    gz_esplora_pacer *c = gzp_chain_pacer("http://127.0.0.1:18443", 1);
    snprintf(again, sizeof again, "%s", "https://mempool.space/signet/api");
    CHECK(a != NULL && b != NULL && a != b);
    CHECK(gzp_chain_pacer(again, 0) == a);                 /* the same server: the same pace */
    CHECK(a && a->interval_ms == 2000 && b && b->interval_ms == 2000);
    CHECK(c == NULL);                                       /* the local test chain */
    CHECK(gzp_chain_pacer("http://127.0.0.1:3002", 0) == NULL);   /* a server on this machine, any network */
    CHECK(gzp_chain_pacer(NULL, 0) == NULL);
    /* B0-1 fix round 2 (revkpa L1, revkp2b M1): a refusal's class from the server's words, as Esplora and
     * its package endpoint pass on Bitcoin Core's reject reasons, and the test watcher's one word. Only a fee
     * class lets the exit engine climb a bid. */
    CHECK(gzp_refusal_class("sendrawtransaction RPC error: {\"code\":-26,\"message\":\"min relay fee not met, 0 < 189\"}")
          == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("mempool min fee not met, 253 < 940") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("insufficient fee, rejecting replacement 1234; new feerate 0.0001 <= old") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("package RBF failed: insufficient anti-DoS fees, 10252 < 11669") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("Package RBF failed: Insufficient Feerate") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("package-fee-too-low") == GZ_REFUSAL_FEE);
    /* a package's words, as Bitcoin Core 29.2 gives them for a pinned leaf transaction (RD2-15f): the
     * parent's fee refusal, then the child's missing input */
    CHECK(gzp_refusal_class("package RBF failed: insufficient anti-DoS fees, rejecting replacement f83d, less fees "
                            "than conflicting txs; 0.00000253 < 0.00009517 bad-txns-inputs-missingorspent") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("fee") == GZ_REFUSAL_FEE);
    CHECK(gzp_refusal_class("non-BIP68-final") == GZ_REFUSAL_NON_FINAL);
    CHECK(gzp_refusal_class("non-final") == GZ_REFUSAL_NON_FINAL);
    CHECK(gzp_refusal_class("nonfinal") == GZ_REFUSAL_NON_FINAL);
    CHECK(gzp_refusal_class("bad-txns-inputs-missingorspent") == GZ_REFUSAL_MISSING_INPUTS);
    CHECK(gzp_refusal_class("missing-inputs") == GZ_REFUSAL_MISSING_INPUTS);
    CHECK(gzp_refusal_class("missing") == GZ_REFUSAL_MISSING_INPUTS);
    /* not the fee: never climbed */
    CHECK(gzp_refusal_class("max-fee-exceeded") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("absurdly-high-fee") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("TRUC-violation, tx would exceed the descendant count") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("not sent: the parent was refused") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("HTTP 503") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("other") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("") == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class(NULL) == GZ_REFUSAL_OTHER);
    CHECK(gzp_refusal_class("mempool full") == GZ_REFUSAL_FEE);      /* fix round 3, revkp3b L5 */
    /* B0-1 fix round 3 (revkp3a M1): a package's class from each transaction's own words, the parent's first, then
     * the pair's message. Bitcoin Core 29.2's own answers, captured on regtest: the relay floor (R-B0-1), whose
     * message is "transaction failed"; the pinned leaf transaction (RD2-15f (ii)): the parent's fee words, the
     * child's missing input */
    CHECK(gzp_package_class("min relay fee not met, 13 < 620", "min relay fee not met, 253 < 945", "transaction failed")
          == GZ_REFUSAL_FEE);
    CHECK(gzp_package_class("min relay fee not met, 0 < 167", "", "transaction failed") == GZ_REFUSAL_FEE);
    CHECK(gzp_package_class("insufficient fee, rejecting replacement f83d, less fees than conflicting txs; 0.00000253 < "
                            "0.00009517", "bad-txns-inputs-missingorspent",
                            "package RBF failed: insufficient anti-DoS fees, rejecting replacement f83d") == GZ_REFUSAL_FEE);
    CHECK(gzp_package_class("", "insufficient fee, rejecting replacement 1234; new feerate 0.00002 <= old",
                            "transaction failed") == GZ_REFUSAL_FEE);                 /* a sibling on its P2A */
    CHECK(gzp_package_class("", "", "transaction failed") == GZ_REFUSAL_OTHER);
    CHECK(gzp_package_class("", "", "package-mempool-limits") == GZ_REFUSAL_OTHER);
    CHECK(gzp_package_class("", "", "package RBF failed: insufficient feerate: does not improve feerate diagram")
          == GZ_REFUSAL_FEE);
    CHECK(gzp_package_class("bad-txns-inputs-missingorspent", "min relay fee not met", "transaction failed")
          == GZ_REFUSAL_MISSING_INPUTS);                                                /* the parent first */
    CHECK(gzp_package_class("non-BIP68-final", "bad-txns-inputs-missingorspent", "transaction failed")
          == GZ_REFUSAL_NON_FINAL);
    CHECK(gzp_package_class("TRUC-violation, too many descendants", "min relay fee not met", "transaction failed")
          == GZ_REFUSAL_FEE);                                                          /* the parent says nothing */
    CHECK(gzp_package_class(NULL, NULL, NULL) == GZ_REFUSAL_OTHER);
    printf("program_chain_pace: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
