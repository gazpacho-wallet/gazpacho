/* SPDX-License-Identifier: MIT */
/* signer.tree (spec/diagnostics.md B9): the tree crypto provider the core is
 * given is a wrapper around the program's; inside a step every call is
 * counted and the step ends with one signer.tree entry caused by the step,
 * with point_valid_calls, verify_ok, verify_failed, agg_tweak_calls and
 * agg_tweak_failed exactly as the calls went; the inner answers and outputs
 * reach the caller unchanged; a step with no tree call has no such entry,
 * and the counts start again at each step. */
#include "diag.h"
#include "diag_exec.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"

#include <stdlib.h>
#include <string.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

/* The fake provider: points valid when the prefix is 2 or 3; a signature
 * verifies when its first byte is 1; agg_tweak fails with no rest keys. */
static int ran_point, ran_verify, ran_agg;
static int f_point(void *ctx, const uint8_t pub[33])
{
    (void)ctx;
    ran_point++;
    return pub[0] == 2 || pub[0] == 3;
}
static int f_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    (void)ctx, (void)msg, (void)pub;
    ran_verify++;
    return sig[0] == 1;
}
static int f_agg(void *ctx, const uint8_t first[33], const uint8_t (*rest)[33], size_t n_rest, const uint8_t *merkle,
                 uint8_t internal[32], uint8_t output[32])
{
    (void)ctx, (void)first, (void)rest, (void)merkle;
    ran_agg++;
    memset(internal, 0xaa, 32);
    memset(output, 0xbb, 32);
    return n_rest > 0;
}

typedef struct {
    int n_tree, n_steps;
    uint64_t step_seq[4];
    char tree[4][GZD_ENTRY_MAX + 1];
    uint64_t tree_cause[4];
} got_t;

static int collect(void *ctx, const gzd_entry_t *e)
{
    got_t *g = ctx;
    if (e->type == GZD_T_ENGINE_STEP_BEGIN && g->n_steps < 4)
        g->step_seq[g->n_steps++] = e->seq;
    if (e->type == GZD_T_SIGNER_TREE && g->n_tree < 4) {
        size_t n = gzd_format(e, NULL, g->tree[g->n_tree], GZD_ENTRY_MAX);
        g->tree[g->n_tree][n] = 0;
        g->tree_cause[g->n_tree] = e->cause;
        g->n_tree++;
    }
    return 0;
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diagtree-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 7 + 1);
        CHAIN[i] = (uint8_t)(0xf0 ^ i);
    }
    memset(VID, 0x11, 16);
    gz_sc_vault_t *v = NULL;
    if (gz_sc_vault_new(CHAIN, VID, msk, seed, &v) != GZ_SC_OK)
        return 1;
    DSK = gz_sc_salloc(32);
    if (gz_sc_diag_keypair(v, DSK, DPK) != GZ_SC_OK)
        return 1;
    gz_sc_vault_free(v);

    gzd_config_t c = {0};
    c.data_dir = ROOT;
    memcpy(c.chain, CHAIN, 32);
    c.flush_ms = 20;
    CHECK(gzd_start(&c, NULL) == 0);
    gzd_set_key(VID, DPK);

    static gzpd_exec_t d;
    gzpd_reset(&d);
    gz_tree_crypto_t inner = {.ctx = NULL, .point_valid = f_point, .verify = f_verify, .agg_tweak = f_agg}, w;
    gzpd_tree_wrap(&d, &inner, &w);
    CHECK(w.point_valid != f_point && w.verify != f_verify && w.agg_tweak != f_agg);

    uint8_t good[33] = {2}, bad[33] = {9}, msg[32] = {0}, sig_ok[64] = {1}, sig_bad[64] = {0}, in[32], out[32];
    uint8_t rest[2][33] = {{3}, {2}};
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_STORAGE_CONFIRMED;

    /* step 1: 3 point checks, 2 good and 1 bad signature, 2 aggregations, 1 failing */
    gzpd_step_begin(&d, &ev);
    CHECK(w.point_valid(w.ctx, good) == 1);
    CHECK(w.point_valid(w.ctx, bad) == 0);
    CHECK(w.point_valid(w.ctx, good) == 1);
    CHECK(w.verify(w.ctx, msg, good, sig_ok) == 1);
    CHECK(w.verify(w.ctx, msg, good, sig_ok) == 1);
    CHECK(w.verify(w.ctx, msg, good, sig_bad) == 0);
    memset(in, 0, 32);
    memset(out, 0, 32);
    CHECK(w.agg_tweak(w.ctx, good, (const uint8_t(*)[33])rest, 2, NULL, in, out) == 1);
    CHECK(in[0] == 0xaa && in[31] == 0xaa && out[0] == 0xbb && out[31] == 0xbb);
    CHECK(w.agg_tweak(w.ctx, good, (const uint8_t(*)[33])rest, 0, NULL, in, out) == 0);
    gzpd_step_end(&d, GZ_OK, NULL, 0, 0);
    CHECK(ran_point == 3 && ran_verify == 3 && ran_agg == 2);

    /* step 2: no tree call, no signer.tree */
    gzpd_step_begin(&d, &ev);
    gzpd_step_end(&d, GZ_OK, NULL, 0, 0);

    /* step 3: one verify only; the counts started again */
    gzpd_step_begin(&d, &ev);
    CHECK(w.verify(w.ctx, msg, good, sig_bad) == 0);
    gzpd_step_end(&d, GZ_OK, NULL, 0, 0);

    gzd_stop();
    static got_t g;
    gzd_read_stats_t st;
    CHECK(gzd_read(ROOT, CHAIN, VID, DSK, collect, &g, &st) == 0);
    CHECK(g.n_steps == 3);
    CHECK(g.n_tree == 2);
    if (g.n_tree == 2 && g.n_steps == 3) {
        CHECK(strstr(g.tree[0], "\"point_valid_calls\":3") && strstr(g.tree[0], "\"verify_ok\":2") &&
              strstr(g.tree[0], "\"verify_failed\":1") && strstr(g.tree[0], "\"agg_tweak_calls\":2") &&
              strstr(g.tree[0], "\"agg_tweak_failed\":1"));
        CHECK(g.tree_cause[0] == g.step_seq[0]);
        CHECK(strstr(g.tree[1], "\"point_valid_calls\":0") && strstr(g.tree[1], "\"verify_ok\":0") &&
              strstr(g.tree[1], "\"verify_failed\":1") && strstr(g.tree[1], "\"agg_tweak_calls\":0"));
        CHECK(g.tree_cause[1] == g.step_seq[2]);
    }

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}
