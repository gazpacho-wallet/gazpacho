/* SPDX-License-Identifier: MIT */
/* BROADCAST_PACKAGE through the chain adapter (action.h, PACKAGES; the review
 * of #104, M6), against a local Esplora stub run by
 * tests/program/pchain_package.py: the pair goes as one package where the
 * server has a package endpoint, and as two broadcasts, the parent first,
 * where it has none. Either way the node is handed two BROADCAST_RESULT
 * events, the parent's first.
 *
 *   test_pchain_package URL PARENT_HEX CHILD_HEX [FIRST_HEX | xN]
 * With FIRST_HEX, that transaction is broadcast alone first; with xN the
 * package is sent N times at once. Prints one line
 * per result: "result txid=<display hex> outcome=<n>". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>

#include "gzp.h"
#include "pchain.h"

static size_t unhex(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    unsigned v;
    while (s[0] && s[1] && n < cap && sscanf(s, "%2x", &v) == 1) {
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

int main(int argc, char **argv)
{
    static uint8_t txs[2 * 4096];
    gzp_chain_t c;
    const char *urls[1];
    size_t pl, cl;
    int got = 0, want = argc == 5 ? 3 : 2, repeat = 1;
    static uint8_t first[4096];
    size_t fl = 0;
    if (argc != 4 && argc != 5) {
        fprintf(stderr, "usage: test_pchain_package URL PARENT_HEX CHILD_HEX [FIRST_HEX]\n");
        return 2;
    }
    urls[0] = argv[1];
    pl = unhex(argv[2], txs, 4096);
    cl = unhex(argv[3], txs + pl, 4096);
    if (!pl || !cl) return 2;
    if (gzp_chain_open(&c, urls, NULL, 1, GZ_NET_SIGNET, 50, NULL) != 0) {
        fprintf(stderr, "FAIL: the chain did not open\n");
        return 1;
    }
    if (argc == 5 && argv[4][0] == 'x') {
        repeat = atoi(argv[4] + 1);
        want = 2 * repeat;
        argc = 4;
    }
    if (argc == 5 && (!(fl = unhex(argv[4], first, sizeof first)) || gzp_chain_broadcast(&c, first, fl, NULL) != 0)) {
        fprintf(stderr, "FAIL: the first broadcast was refused\n");
        return 1;
    }
    for (int r = 0; r < repeat; r++)
        if (gzp_chain_broadcast_package(&c, txs, pl + cl, pl) != 0) {
            fprintf(stderr, "FAIL: package %d was refused\n", r);
            return 1;
        }
    for (int i = 0; i < 2400 && got < want; i++) {
        gz_event_t ev;
        if (gzp_chain_retry(&c) < 0) return 1;
        while (got < want && gzp_chain_take(&c, &ev)) {
            char hex[65];
            if (ev.kind != GZ_EVENT_CHAIN || ev.u.chain.kind != GZ_CHAIN_BROADCAST_RESULT) continue;
            gz_hash_to_hex(ev.u.chain.txid, hex);
            printf("result txid=%s outcome=%d\n", hex, (int)ev.u.chain.outcome);
            fflush(stdout);
            got++;
        }
        poll(NULL, 0, 50);
    }
    gzp_chain_close(&c);
    if (got != want) {
        fprintf(stderr, "FAIL: %d results, not %d\n", got, want);
        return 1;
    }
    return 0;
}
