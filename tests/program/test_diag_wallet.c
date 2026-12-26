/* SPDX-License-Identifier: MIT */
/* wallet.call (spec/diagnostics.md B11): every call through the traced
 * wallet port is exactly one entry, in call order, with its op, its outcome
 * as the inner port returned it, and the amounts it was given; the inner
 * port's answers reach the caller unchanged; no transaction bytes are
 * recorded; and a port is never wrapped twice. A call begun with the mode
 * off and ended with it on records 0 us (its start was never read: DG-T6a);
 * the same for the file forwarders (diag_file.c: gzpf_us is 0 with the mode
 * off, and gzpf_op reports 0 for a call begun then). */
#include "diag.h"
#include "diag_file.h"
#include "diag_wallet.h"
#include "gz_storage_crypto.h"
#include "gzp.h"

#include "../check.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static uint8_t CHAIN[32], VID[16], DPK[32];
static uint8_t *DSK;
static char ROOT[256];

/* The fake inner port: each function records that it ran and answers a value
 * of its own, so a wrong mapping shows. */
static int ran[9];
static const uint8_t TX[6] = {0xde, 0xad, 0xbe, 0xef, 0x51, 0x7a};
static uint8_t TXID[32];

static int f_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must,
                  uint8_t *tx, size_t cap, size_t *tx_len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    (void)ctx, (void)amount, (void)script, (void)feerate, (void)must, (void)prev, (void)max_prev;
    ran[0]++;
    if (cap >= sizeof TX) memcpy(tx, TX, sizeof TX);
    *tx_len = sizeof TX;
    *n_prev = 3;
    return 1;
}
static int f_sign_plan(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *out_len)
{
    (void)ctx, (void)txid, (void)out, (void)cap;
    ran[1]++;
    *out_len = 0;
    return -4;
}
static int f_adopt(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t script[34], uint64_t amount)
{
    (void)ctx, (void)tx, (void)tx_len, (void)script, (void)amount;
    ran[2]++;
    return 0;
}
static void f_release(void *ctx, const uint8_t *tx, size_t tx_len)
{
    (void)ctx, (void)tx, (void)tx_len;
    ran[3]++;
}
static int f_spend_back(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee, uint8_t *out, size_t cap,
                        size_t *out_len)
{
    (void)ctx, (void)txid, (void)index, (void)fee, (void)out, (void)cap;
    ran[4]++;
    *out_len = 0;
    return 7;
}
static int f_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    (void)ctx, (void)amount, (void)feerate;
    ran[5]++;
    *have_sat = 182400;
    *n_coins = 4;
    return 0;
}
static gzd_config_t *start_inside; /* set: the next note_tx starts the writer inside the call */
static void f_note_tx(void *ctx, const uint8_t *tx, size_t tx_len)
{
    (void)ctx, (void)tx, (void)tx_len;
    ran[6]++;
    if (start_inside) {
        CHECK(!gzd_on() && gzd_start(start_inside, NULL) == 0 && gzd_on());
        gzd_set_key(VID, DPK);
        start_inside = NULL;
    }
}
static int f_adopt_plan(void *ctx, const uint8_t *tx, size_t tx_len, const gz_fund_prevout_t *prev, size_t n_prev,
                        const uint8_t script[34], uint64_t amount, uint64_t feerate)
{
    (void)ctx, (void)tx, (void)tx_len, (void)prev, (void)n_prev, (void)script, (void)amount, (void)feerate;
    ran[7]++;
    return 1;
}
static void f_forget(void *ctx, const uint8_t *tx, size_t tx_len, const uint8_t *spent, size_t n_in)
{
    (void)ctx, (void)tx, (void)tx_len, (void)spent, (void)n_in;
    ran[8]++;
}

typedef struct {
    int n;
    char lines[16][GZD_ENTRY_MAX + 1];
} got_t;

static got_t file_ops;

static int collect(void *ctx, const gzd_entry_t *e)
{
    got_t *g = ctx;
    if (e->type == GZD_T_FILE_OP)
        g = &file_ops;
    else if (e->type != GZD_T_WALLET_CALL)
        return 0;
    if (g->n >= 16)
        return 0;
    size_t n = gzd_format(e, NULL, g->lines[g->n], GZD_ENTRY_MAX);
    g->lines[g->n][n] = 0;
    g->n++;
    return 0;
}

static int has(const char *line, const char *want)
{
    if (!strstr(line, want)) {
        printf("missing %s in %s\n", want, line);
        return 0;
    }
    return 1;
}

int main(void)
{
    if (gz_sc_init() != GZ_SC_OK)
        return 1;
    const char *tmp = getenv("TMPDIR");
    snprintf(ROOT, sizeof ROOT, "%s/gz-diagwallet-XXXXXX", tmp ? tmp : "/tmp");
    if (!mkdtemp(ROOT))
        return 1;
    uint8_t msk[32], seed[64] = {0};
    for (int i = 0; i < 32; i++) {
        msk[i] = (uint8_t)(i * 7 + 1);
        CHAIN[i] = (uint8_t)(0xf0 ^ i);
        TXID[i] = (uint8_t)(0x40 + i);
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

    gz_wallet_port_t inner = {.plan = f_plan, .sign_plan = f_sign_plan, .adopt = f_adopt, .release = f_release,
                              .spend_back = f_spend_back, .can_plan = f_can_plan, .note_tx = f_note_tx,
                              .adopt_plan = f_adopt_plan, .forget = f_forget, .ctx = NULL};
    const gz_wallet_port_t *w = gzpd_wallet_wrap(&inner);
    CHECK(w != &inner);
    CHECK(gzpd_wallet_wrap(w) == w); /* never wrapped twice */

    /* Begun with the mode off (no clock read), ended with it on: one entry,
     * 0 us, never the clock's whole reading. */
    uint64_t file_t0 = gzpf_us(); /* a file call begun with the mode off */
    CHECK(file_t0 == 0);
    start_inside = &c;
    w->note_tx(w->ctx, TX, sizeof TX);
    CHECK(gzd_on() && !start_inside);
    ran[6] = 0;
    gzpf_op(GZPF_TABLE_STORAGE, GZPF_WRITE, GZPF_OTHER, 12, 1, 0, file_t0); /* and ended with it on */

    uint8_t script[34] = {0}, buf[64], txb[64];
    size_t len = 0, np = 0, coins = 0;
    uint64_t have = 0;
    gz_outpoint_t must;
    gz_fund_prevout_t prev[4];
    memset(&must, 0, sizeof must);
    memset(prev, 0, sizeof prev);
    must.vout = 2;
    memcpy(must.txid, TXID, 32);
    CHECK(w->plan(w->ctx, 150000, script, 100, &must, txb, sizeof txb, &len, prev, 4, &np) == 1 && np == 3 &&
          len == sizeof TX && !memcmp(txb, TX, sizeof TX));
    CHECK(w->sign_plan(w->ctx, TXID, buf, sizeof buf, &len) == -4);
    CHECK(w->adopt(w->ctx, TX, sizeof TX, script, 90000) == 0);
    w->release(w->ctx, TX, sizeof TX);
    CHECK(w->spend_back(w->ctx, TXID, 5, 210, buf, sizeof buf, &len) == 7);
    CHECK(w->can_plan(w->ctx, 50000, 100, &have, &coins) == 0 && have == 182400 && coins == 4);
    w->note_tx(w->ctx, TX, sizeof TX);
    CHECK(w->adopt_plan(w->ctx, TX, sizeof TX, prev, 2, script, 70000, 100) == 1);
    w->forget(w->ctx, TX, sizeof TX, NULL, 2);
    for (int i = 0; i < 9; i++)
        CHECK(ran[i] == 1);

    gzd_stop();
    static got_t all;
    gzd_read_stats_t st;
    CHECK(gzd_read(ROOT, CHAIN, VID, DSK, collect, &all, &st) == 0);
    CHECK(all.n == 10);
    if (all.n >= 1) {
        const char *u = strstr(all.lines[0], "\"us\":");
        CHECK(has(all.lines[0], "\"op\":\"note_tx\"") && u && u[5] == '0' && (u[6] == ',' || u[6] == '}'));
        if (!u || u[5] != '0') printf("the late call's time: %s\n", all.lines[0]);
    }
    CHECK(file_ops.n == 1);
    if (file_ops.n == 1) {
        const char *u = strstr(file_ops.lines[0], "\"us\":");
        CHECK(u && u[5] == '0' && (u[6] == ',' || u[6] == '}'));
        if (!u || u[5] != '0') printf("the late file call's time: %s\n", file_ops.lines[0]);
    }
    static got_t g;
    g.n = all.n > 0 ? all.n - 1 : 0;
    for (int i = 0; i < g.n; i++)
        memcpy(g.lines[i], all.lines[i + 1], sizeof g.lines[i]);
    if (g.n == 9) {
        CHECK(has(g.lines[0], "\"op\":\"plan\"") && has(g.lines[0], "\"amount_sat\":150000") &&
              has(g.lines[0], "\"feerate_sat_per_kvb\":100") && has(g.lines[0], "\"n_inputs\":3") &&
              has(g.lines[0], "\"outcome\":1") && has(g.lines[0], "\"must_spend\":"));
        CHECK(has(g.lines[1], "\"op\":\"sign_plan\"") && has(g.lines[1], "\"outcome\":-4") &&
              has(g.lines[1], "\"txid\":"));
        CHECK(has(g.lines[2], "\"op\":\"adopt\"") && has(g.lines[2], "\"amount_sat\":90000") &&
              has(g.lines[2], "\"outcome\":0"));
        CHECK(has(g.lines[3], "\"op\":\"release\""));
        CHECK(has(g.lines[4], "\"op\":\"spend_back\"") && has(g.lines[4], "\"index\":5") &&
              has(g.lines[4], "\"fee_sat\":210") && has(g.lines[4], "\"outcome\":7"));
        CHECK(has(g.lines[5], "\"op\":\"can_plan\"") && has(g.lines[5], "\"have_sat\":182400") &&
              has(g.lines[5], "\"n_coins\":4") && has(g.lines[5], "\"amount_sat\":50000"));
        CHECK(has(g.lines[6], "\"op\":\"note_tx\""));
        CHECK(has(g.lines[7], "\"op\":\"adopt_plan\"") && has(g.lines[7], "\"n_inputs\":2") &&
              has(g.lines[7], "\"amount_sat\":70000"));
        CHECK(has(g.lines[8], "\"op\":\"forget\"") && has(g.lines[8], "\"n_inputs\":2"));
        /* no transaction bytes anywhere: neither the tx nor its hex */
        for (int i = 0; i < 9; i++)
            CHECK(!strstr(g.lines[i], "deadbeef517a") && !strstr(g.lines[i], "DEADBEEF517A"));
    }

    gz_sc_sfree(DSK);
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0)
        return 1;
    return check_done();
}
