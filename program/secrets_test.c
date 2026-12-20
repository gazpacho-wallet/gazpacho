/* SPDX-License-Identifier: MIT */
/* The secret scan's recorder (spec/diagnostics.md 8.3): in the test build
 * only, every secret the run handles is written, as hex, to the pipe given
 * by --test-secrets-out (checked a pipe, regtest only, in options.c). The
 * release build has none of it. */
#include "gzp.h"

#ifdef GZP_TEST_BUILD
#include "gazpacho/api.h"
#include "gz_storage_crypto.h"
#include "gz_storage_crypto_test.h"
#include "noise.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int secrets_fd = -1;
static pthread_mutex_t secrets_mu = PTHREAD_MUTEX_INITIALIZER;

void gzp_secrets_open(int fd)
{
    secrets_fd = fd > 2 ? fd : -1;
    if (secrets_fd < 0) return;
    /* The libraries' own reports (tools/secret-kinds.txt): their test builds only. */
    gz_sc_test_set_secret_hook(gzp_secret_note);
    gz_net_test_set_secret_hook(gzp_secret_note);
    gz_api_test_set_secret_hook(gzp_secret_note);
}

void gzp_secret_note(const char *what, const void *p, size_t n)
{
    static const char HX[] = "0123456789abcdef";
    char line[64 + 2 * 512 + 2];
    size_t w, i;
    if (secrets_fd < 0 || !p || !n || n > 512)
        return;
    w = (size_t)snprintf(line, 64, "secret %.40s ", what);
    for (i = 0; i < n; i++) {
        line[w++] = HX[((const unsigned char *)p)[i] >> 4];
        line[w++] = HX[((const unsigned char *)p)[i] & 15];
    }
    line[w++] = '\n';
    pthread_mutex_lock(&secrets_mu);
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
