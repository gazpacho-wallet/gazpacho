/* SPDX-License-Identifier: MIT */
/* The secret scan's recorder (spec/diagnostics.md 8.3): in the test build
 * only, every secret the run handles is written, as hex, to the pipe given
 * by --test-secrets-out (checked a pipe, regtest only, in options.c). The
 * release build has none of it. */
#include "gzp.h"

#ifdef GZP_TEST_BUILD
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int secrets_fd = -1;
static pthread_mutex_t secrets_mu = PTHREAD_MUTEX_INITIALIZER;
static const char *leak_kind;   /* --test-diag-leak: the scan's planted leak */
static int leaked;

void gzp_secrets_open(int fd) { secrets_fd = fd > 2 ? fd : -1; }
void gzp_secrets_leak(const char *kind) { leak_kind = kind; }

void gzp_secret_note(const char *what, const void *p, size_t n)
{
    static const char HX[] = "0123456789abcdef";
    char line[64 + 2 * 512 + 2];
    size_t w, h, i;
    if (secrets_fd < 0 || !p || !n || n > 512)
        return;
    w = h = (size_t)snprintf(line, 64, "secret %.40s ", what);
    for (i = 0; i < n; i++) {
        line[w++] = HX[((const unsigned char *)p)[i] >> 4];
        line[w++] = HX[((const unsigned char *)p)[i] & 15];
    }
    line[w++] = '\n';
    pthread_mutex_lock(&secrets_mu);
    if (leak_kind && !leaked && !strcmp(what, leak_kind)) {
        /* the planted leak (8.3): this secret, as hex, in the output, once */
        leaked = 1;
        fprintf(stderr, "test-diag-leak %.*s\n", (int)(w - 1 - h), line + h);
    }
    for (size_t off = 0; off < w;) {
        ssize_t r = write(secrets_fd, line + off, w - off);
        if (r <= 0)
            break;
        off += (size_t)r;
    }
    pthread_mutex_unlock(&secrets_mu);
    memset(line, 0, sizeof line);
}

void gzp_secret_note_str(const char *what, const char *s)
{
    if (s)
        gzp_secret_note(what, s, strlen(s));
}
#endif
