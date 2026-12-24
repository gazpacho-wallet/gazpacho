/* SPDX-License-Identifier: MIT */
/* The round signer's key uses in the trace and the secret scan (spec/diagnostics.md B5, B7, 8.3; DG-T1 (6) and
 * DG-T2 after S1-A A1a moved the creation round's keys from the key port into the round signer).
 *
 * The same entry types as the key port's (5.2): every secret key the round signer uses is one signer.key entry,
 * op=secret with its (epoch, index) or op=host_secret, outcome given or none, never the key; every op=secret
 * entry is counted by the test build's key-port count (the "diag-keyport" line diag_complete.py compares), and
 * a host_secret is not. Here, over the real signer with the trace on:
 *   - a member's slot registered: its contribution key at i and factory key at i + 1, both given;
 *   - a host's: its long-term key (host_secret) and its factory key at i + 1;
 *   - an envelope signed (a member's ready, a round envelope, a host's kind): this party's own key, once;
 *   - a refused signing, or a host's round the signer refuses to open (its factory key check): none;
 *   - a nonce or partial for a handle of no signer: the signer is not called, no entry;
 * and in the secret scan (test build): each derived key reported once under the kind the key port used
 * (lobby_key, host_key), equal to the key at that path and to the public key the signer answered, and every
 * secret draw (random_secret) matched by one port.random purpose=secret entry. No reported secret's 8-byte
 * window is in any entry.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include "diag.h"
#include "diag_exec.h"
#include "diag_prog.h"
#include "gz_storage_crypto.h"
#include "gzp.h"
#include "rsigner.h"

#include "gazpacho/signer.h"
#include "../tree/tree_test.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];
static uint8_t SEED[64];

static int seed_fn(void *ctx, uint8_t out[64])
{
    (void)ctx;
    memcpy(out, SEED, 64);
    return 1;
}

#define MAXE 64
typedef struct {
    int n;
    char text[MAXE][GZD_ENTRY_MAX + 1];
} got_t;

static int collect(void *ctx, const gzd_entry_t *e)
{
    got_t *g = ctx;
    if ((e->type == GZD_T_SIGNER_KEY || e->type == GZD_T_PORT_RANDOM) && g->n < MAXE) {
        size_t n = gzd_format(e, NULL, g->text[g->n], GZD_ENTRY_MAX);
        g->text[g->n][n] = 0;
        g->n++;
    }
    return 0;
}

static int count(const got_t *g, const char *a, const char *b, const char *c)
{
    int n = 0;
    for (int i = 0; i < g->n; i++)
        if (strstr(g->text[i], a) && (!b || strstr(g->text[i], b)) && (!c || strstr(g->text[i], c))) n++;
    return n;
}

/* Every "secret KIND HEX" line the pipe holds, appended to buf. */
static size_t drain(int fd, char *buf, size_t cap, size_t at)
{
    ssize_t r;
    while (at + 1 < cap && (r = read(fd, buf + at, cap - 1 - at)) > 0) at += (size_t)r;
    buf[at] = 0;
    return at;
}

static int lines_of(const char *buf, const char *kind)
{
    char k[64];
    int n = 0;
    snprintf(k, sizeof k, "secret %s ", kind);
    for (const char *p = buf; (p = strstr(p, k)); p++)
        if (p == buf || p[-1] == '\n') n++;
    return n;
}

static int has_line(const char *buf, const char *kind, const uint8_t sec[32])
{
    char line[64 + 65];
    snprintf(line, sizeof line, "secret %s ", kind);
    for (int i = 0; i < 32; i++) snprintf(line + strlen(line), 3, "%02x", sec[i]);
    strcat(line, "\n");
    for (const char *p = buf; (p = strstr(p, line)); p++)
        if (p == buf || p[-1] == '\n') return 1;
    return 0;
}

/* No 8-byte window of any reported secret (as hex) in any entry. */
static int no_window(const got_t *g, const char *buf)
{
    for (const char *p = buf; (p = strstr(p, "secret ")); ) {
        const char *hex = strchr(p + 7, ' ');
        const char *end = hex ? strchr(hex, '\n') : NULL;
        if (!hex || !end) break;
        hex++;
        for (const char *w = hex; w + 16 <= end; w += 2) {
            char win[17];
            memcpy(win, w, 16);
            win[16] = 0;
            for (int i = 0; i < g->n; i++)
                if (strstr(g->text[i], win)) return 0;
        }
        p = end;
    }
    return 1;
}

static void keys_new(gzp_keys_t *k, int host)
{
    gzp_seed_source_t src = {seed_fn, NULL};
    gzp_keys_err_t err;
    if (!gzp_keys_init(k, test_ctx(), GZW_NET_SIGNET, &src, &err)) abort();
    gzp_keys_set_role(k, host, 0);
    gzp_keys_set_epoch(k, 8);
}

int main(void)
{
    static gzp_keys_t MK, HK;
    static gzp_rsigner_t r, h;
    static gzpd_exec_t d;
    static got_t g;
    static char buf[16384];
    gz_node_round_signer_t p;
    uint8_t a[32], b[32], c[33], f[33], sig[64], sec[32], pub[33], nonce[66], att[64], psig[32], ns[2][66];
    static const uint8_t recs[] = {0x02, 0x01, 0x07};
    static const uint8_t bad_ready[] = {0x02, 0x20, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
                                        18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
    uint64_t k0, k1, k2, k3, k4, k5;
    size_t at = 0;
    int fds[2];
    gz_event_t ev;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (gz_sc_init() != GZ_SC_OK) return 1;
    for (int i = 0; i < 64; i++) SEED[i] = (uint8_t)(0x41 + i);
    memset(a, 0xa1, 32);
    memset(b, 0xb2, 32);
    keys_new(&MK, 0);
    keys_new(&HK, 1);

    /* the trace, on */
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-rsdiag-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT)) return 1;
    {
        uint8_t msk[32], seed[64] = {0};
        gz_sc_vault_t *v = NULL;
        for (int i = 0; i < 32; i++) {
            msk[i] = (uint8_t)(i * 7 + 1);
            CHAIN[i] = (uint8_t)(0xf0 ^ i);
        }
        memset(VID, 0x11, 16);
        if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK) return 1;
        DSK = gz_sc_salloc(32);
        if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK) return 1;
        gz_sc_vault_free(v);
    }
    gzd_config_t cfg = {0};
    cfg.data_dir = ROOT;
    memcpy(cfg.chain, CHAIN, 32);
    cfg.flush_ms = 20;
    CHECK(gzd_start(&cfg, NULL) == 0);
    gzd_set_key(VID, DPK);
    gzpd_reset(&d);
    CHECK(gzpd_current == &d);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_STORAGE_CONFIRMED;
    gzpd_step_begin(&d, &ev);

    /* the secret scan's pipe */
    CHECK(pipe(fds) == 0 && fds[1] > 2);
    CHECK(fcntl(fds[0], F_SETFL, O_NONBLOCK) == 0);
    gzp_secrets_open(fds[1]);

    /* a member */
    gzp_rsigner_start(&r, test_ctx(), &MK, 0, NULL);
    gzp_rsigner_port(&r, &p);
    k0 = gzpd_test_key_secret_total();
    CHECK(p.pubs(p.ctx, 0, 8, 5, a, c, f) == 1);
    k1 = gzpd_test_key_secret_total();
    CHECK(k1 == k0 + 2);                                                     /* contribution and factory */
    at = drain(fds[0], buf, sizeof buf, at);
    CHECK(lines_of(buf, "lobby_key") == 2);
    CHECK(gzp_keys_lobby_raw(&MK, 8, 5, sec, pub, NULL) == 1 && !memcmp(pub, c, 33) && has_line(buf, "lobby_key", sec));
    CHECK(gzp_keys_lobby_raw(&MK, 8, 6, sec, pub, NULL) == 1 && !memcmp(pub, f, 33) && has_line(buf, "lobby_key", sec));
    /* the same slot again: nothing derived, nothing traced or reported */
    CHECK(p.pubs(p.ctx, 0, 8, 5, a, c, NULL) == 1 && gzpd_test_key_secret_total() == k1);
    at = drain(fds[0], buf, sizeof buf, at);
    CHECK(lines_of(buf, "lobby_key") == 2);
    /* a round envelope by the contribution key: one use */
    CHECK(p.sign_msg(p.ctx, 0, 8, 5, a, 78, recs, sizeof recs, sig) == 1);
    k2 = gzpd_test_key_secret_total();
    CHECK(k2 == k1 + 1);
    /* the signer's refusal (a round_ack of no round, C6): one use, outcome none */
    CHECK(p.sign_msg(p.ctx, 0, 8, 5, a, 76, recs, sizeof recs, sig) == 0);
    k3 = gzpd_test_key_secret_total();
    CHECK(k3 == k2 + 1);
    /* the other role's call: refused before the signer, no entry */
    CHECK(p.sign_msg(p.ctx, 1, 8, 5, a, 78, recs, sizeof recs, sig) == 0 && gzpd_test_key_secret_total() == k3);
    /* a ready (the signer refuses this one, P-2): one use of the contribution key, outcome none */
    CHECK(gzp_rsigner_ready(&r, 8, 5, a, bad_ready, sizeof bad_ready, sig) == 0);
    k4 = gzpd_test_key_secret_total();
    CHECK(k4 == k3 + 1);
    /* a handle of no signer made (its high byte): the signer is not called, no entry */
    memset(ns, 2, sizeof ns);
    CHECK(p.nonce(p.ctx, 77, 0, nonce, att) == 0 && p.partial(p.ctx, 77, 0, (const uint8_t(*)[66])ns, 2, psig) == 0);
    CHECK(gzpd_test_key_secret_total() == k4);
    /* a handle of this signer for no open round: the signer is called and refuses; factory key (and, for the
     * nonce, the contribution key) traced none, without a position */
    {
        uint32_t hd = gzp_rsigner_handle(&r, 9);
        CHECK(hd != 0 && p.nonce(p.ctx, hd, 0, nonce, att) == 0);
        CHECK(gzpd_test_key_secret_total() == k4 + 2);
        CHECK(p.partial(p.ctx, hd, 0, (const uint8_t(*)[66])ns, 2, psig) == 0);
        CHECK(gzpd_test_key_secret_total() == k4 + 3);
        k4 += 3;
    }

    /* a host */
    gzp_rsigner_start(&h, test_ctx(), &HK, 1, NULL);
    gzp_rsigner_port(&h, &p);
    CHECK(p.pubs(p.ctx, 1, 8, 5, b, c, f) == 1);
    k5 = gzpd_test_key_secret_total();
    CHECK(k5 == k4 + 1);                                                     /* the factory key; host_secret not counted */
    at = drain(fds[0], buf, sizeof buf, at);
    CHECK(lines_of(buf, "host_key") == 1 && lines_of(buf, "lobby_key") == 3);
    CHECK(gzp_keys_host(&HK, sec, pub, NULL, NULL) == 1 && !memcmp(pub, c, 33) && has_line(buf, "host_key", sec));
    CHECK(gzp_keys_lobby_raw(&HK, 8, 6, sec, pub, NULL) == 1 && !memcmp(pub, f, 33) && has_line(buf, "lobby_key", sec));
    CHECK(p.sign_msg(p.ctx, 1, 8, 5, b, 30, recs, sizeof recs, sig) == 1);   /* the host key: host_secret */
    CHECK(gzpd_test_key_secret_total() == k5);
    /* a host's round the signer refuses to open (no proposal of it): its factory key check, outcome none */
    {
        gz_node_round_open_t in;
        static gz_sign_def_t def;
        uint32_t hd = 5;
        memset(&in, 0, sizeof in);
        in.propose = recs; in.propose_len = sizeof recs;
        in.outer = recs; in.outer_len = sizeof recs; in.outer_sig = sig;
        in.current = recs; in.current_len = sizeof recs; in.current_sig = sig;
        def.purpose = 1;
        in.def = &def; in.round_id = recs; in.host_random = recs;
        CHECK(p.open(p.ctx, 1, 8, 5, b, &in, &hd) == 0 && hd == 0);
        CHECK(gzpd_test_key_secret_total() == k5 + 1);
        k5++;
    }
    memset(sec, 0, sizeof sec);

    gzpd_step_end(&d, GZ_OK, NULL, 0, 0);
    at = drain(fds[0], buf, sizeof buf, at);
    gzp_secrets_open(-1);
    gzd_stop();
    CHECK(gzd_read(ROOT, CHAIN, VID, DSK, collect, &g, &(gzd_read_stats_t){0}) == 0);
    for (int i = 0; i < g.n; i++) printf("  %s\n", g.text[i]);

    /* the entries: op=secret as counted, with their positions and outcomes */
    CHECK(count(&g, "\"op\":\"secret\"", NULL, NULL) == (int)(k5 - k0));
    CHECK(count(&g, "\"op\":\"secret\"", "\"epoch\":8,\"index\":5,", "\"given\"") == 2);   /* slot, envelope */
    CHECK(count(&g, "\"op\":\"secret\"", "\"epoch\":8,\"index\":5,", "\"none\"") == 2);    /* refusal, ready */
    CHECK(count(&g, "\"op\":\"secret\"", "\"epoch\":8,\"index\":6,", "\"given\"") == 2);   /* member and host factory */
    CHECK(count(&g, "\"op\":\"secret\"", "\"none\"", NULL) == 6);
    CHECK(count(&g, "\"op\":\"secret\"", "\"epoch\":8,\"index\":6,", "\"none\"") == 1);    /* the host's open */
    {   /* the nonce's two and the partial's one for no open round: no position */
        int nopos = 0;
        for (int i = 0; i < g.n; i++)
            if (strstr(g.text[i], "\"op\":\"secret\"") && !strstr(g.text[i], "\"epoch\"")) nopos++;
        CHECK(nopos == 3);
    }
    CHECK(count(&g, "\"op\":\"host_secret\"", "\"given\"", NULL) == 2);                     /* slot, envelope */
    /* every secret draw reported is one port.random purpose=secret entry, and there were some (aux_rand) */
    CHECK(lines_of(buf, "random_secret") > 0 &&
          count(&g, "port.random", "\"purpose\":\"secret\"", NULL) == lines_of(buf, "random_secret"));
    CHECK(no_window(&g, buf));

    gzp_rsigner_end(&r);
    gzp_rsigner_end(&h);
    free(r.sg);
    free(h.sg);
    gzp_keys_free(&MK);
    gzp_keys_free(&HK);
    close(fds[0]);
    close(fds[1]);
    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0) return 1;
    printf("program_rsigner_diag: ");
    return check_done();
}
