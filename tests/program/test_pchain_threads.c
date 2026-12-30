/* SPDX-License-Identifier: MIT */
/* The chain adapter's lookups while its worker runs (docs/notes/integration.md
 * B11): gzp_chain_open starts the worker, which polls the tip every few
 * milliseconds, and this thread, as the loop would, asks for a script's
 * outputs again and again. Built with ThreadSanitizer by
 * tools/pchain-tsan.sh and run against a local Esplora stub by
 * tests/program/pchain_threads.py: any data race between the two threads, on
 * a backend or on the transport, stops it with a report.
 *
 * With a second server its guards run too (ports/chain/guard.c): between the
 * lookups this thread sets and drops a channel's watch, broadcasts, asks for
 * the minimum fee, and starts the worker's incarnation again.
 *
 *   test_pchain_threads URL ROUNDS [URL2] */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gzp.h"
#include "pchain.h"

/* The program's output lines (options.c), here plain. */
void gzp_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    gzp_chain_t c;
    const char *urls[2], *ops[2] = {"a", "b"};
    /* one input, one output of nothing: enough for a txid */
    static const uint8_t tx[61] = {2, 0, 0, 0, 1, [5] = 0x33, [42] = 0xff, [43] = 0xff, [44] = 0xff, [45] = 0xff, [46] = 1, [55] = 1, [56] = 0x51};
    uint8_t id[32];
    int two = argc == 4;
    uint8_t script[34];
    int rounds, i, failed = 0;
    if (argc != 3 && !two) {
        fprintf(stderr, "usage: test_pchain_threads URL ROUNDS [URL2]\n");
        return 2;
    }
    urls[0] = argv[1];
    urls[1] = two ? argv[3] : NULL;
    rounds = atoi(argv[2]);
    if (gzp_chain_open(&c, urls, two ? ops : NULL, two ? 2 : 1, GZ_NET_SIGNET, 5, NULL) != 0) {
        fprintf(stderr, "FAIL: the chain did not open\n");
        return 1;
    }
    memset(script, 0x5a, sizeof script);
    script[0] = 0x51; /* a P2TR output script: OP_1 PUSH32 */
    script[1] = 0x20;
    for (i = 0; i < rounds; i++) {
        gz_event_t ev;
        uint64_t v;
        if (gzp_chain_show_outputs(&c, script, sizeof script) != 0) failed++;
        if (!two) continue;
        memset(id, 0x33 + i % 4, sizeof id);
        if (c.n_guards != 2 || gzp_chain_watch_channel(&c, id, 0, 1, 1) != 0 || gzp_chain_broadcast(&c, tx, 57 + 4, NULL) != 0 ||
            (i % 3 == 1 && gzp_chain_unwatch(&c, 0, id, 0) != 0) || gzp_chain_retry(&c) != 0)
            failed++;
        (void)gzp_chain_mempool_min(&c, &v);
        while (gzp_chain_take(&c, &ev) == 1) {
        }
        if (i % 5 == 4) gzp_chain_restart(&c);
    }
    gzp_chain_close(&c);
    if (failed) {
        fprintf(stderr, "FAIL: %d of %d lookups failed\n", failed, rounds);
        return 1;
    }
    printf("lookups=%d\n", rounds);
    return 0;
}
