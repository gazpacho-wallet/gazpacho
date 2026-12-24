/* bench_tower_check: what it costs a tower to CHECK one candidate rung, step
 * by step, and what the store costs in memory (T-7 measurements;
 * docs/design-2026-12/TOWER-MEASUREMENTS.md, design TOWER-SCHEDULING.md
 * sections 4 and 6.2).
 *
 *   bench_tower_check [--reps R] [--threads 1,2,4] [--quick]   (--quick: a smoke run for
 *                                       sanitizers and valgrind, not a measurement)
 *   bench_tower_check --mem N BLOB_SIZE        memory of the engine at N blobs
 *   bench_tower_check --arm M                  memory and time of arming M blobs
 *
 * Every row: R repetitions (default 31) of a batch sized to about 20 ms;
 * median, 95th percentile, min and max of the per-operation time over the
 * repetitions, and the machine's steal time during the row.
 *
 * Benchmark only: built with -DGZ_TOWER_BENCH=ON, never registered with
 * CTest. The verifier here is a measuring stand-in for T-1 (BIP 341 sighash
 * plus BIP 340 verification), not T-1 itself. */
#define _GNU_SOURCE
#include "bench_common.h"
#include "gazpacho/tower.h"

#include <malloc.h>
#include <pthread.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

static secp256k1_context *vctx;
static int REPS = 31;
static double REP_SECONDS = 0.02;

/* ---------------------------------------------------------- the fixture */

#define AMOUNT 1000000u
#define MAXR 160

typedef struct ladder_fx {
    gz_tw_ladder l;
    uint64_t amount;
    const bn_key *key;
} ladder_fx;

typedef struct blob_fx {
    uint8_t T_raw[4096];
    size_t T_len;
    gz_tw_tx T;
    size_t n_ladders, n_rungs, size;
    ladder_fx lad[GZ_TW_MAX_LADDERS];
    uint8_t *pt, *ct;
    uint8_t rung_buf[MAXR][400];
} blob_fx;

static bn_key KEY_KP, KEY_SP;
static uint8_t PAYOUT_SPK[34];

/* A trigger T with n P2TR outputs of AMOUNT each, legacy serialization. */
static void make_T(blob_fx *b, unsigned n_out, uint32_t salt)
{
    size_t o = 0;
    unsigned i;
    uint8_t *r = b->T_raw;
    o += bn_put_le(r + o, 2, 4);
    r[o++] = 1;
    memset(r + o, 0x33, 32);
    bn_put_le(r + o, salt, 4);
    o += 32;
    o += bn_put_le(r + o, 1, 4);
    r[o++] = 0;
    o += bn_put_le(r + o, 0xfffffffdu, 4);
    r[o++] = (uint8_t)n_out;
    for (i = 0; i < n_out; i++) {
        o += bn_put_le(r + o, AMOUNT, 8);
        r[o++] = 34;
        memcpy(r + o, KEY_KP.spk, 34);
        o += 34;
    }
    o += bn_put_le(r + o, 0, 4);
    b->T_len = o;
    if (gz_tw_tx_parse(b->T_raw, b->T_len, &b->T)) abort();
}

/* Ladders: 1 target-0 of 4 rungs, n1 target-1 of 1 rung, n2 target-2 of 4
 * rungs (on outputs of stand-in HTLC transactions). Penalty profile PP:
 * 10, 20, 50, 200 sat/vB; target 1 at 10. sign = 0 leaves signatures zero
 * (arming checks structure only). */
static size_t rbuf_used;
static int make_ladders(blob_fx *b, unsigned n1, unsigned n2, const bn_key *key, int sign)
{
    static const unsigned rate[4] = {10, 20, 50, 200};
    unsigned li = 0, i, k;
    rbuf_used = 0;
    b->n_rungs = 0;
    for (i = 0; i < 1 + n1 + n2; i++) {
        ladder_fx *L = &b->lad[li++];
        unsigned nr = (i >= 1 && i <= n1) ? 1 : 4;
        uint8_t spent[32];
        memset(L, 0, sizeof *L);
        L->amount = AMOUNT;
        L->key = key;
        if (i <= n1) {
            memcpy(spent, b->T.txid, 32);
            L->l.target = i == 0 ? GZ_TW_TARGET_TO_LOCAL : GZ_TW_TARGET_PAYMENT;
            L->l.spent_vout = i;
        } else {
            memset(spent, (uint8_t)i, 32);   /* the HTLC transaction's txid */
            L->l.target = GZ_TW_TARGET_SECOND;
            L->l.spent_vout = 0;
        }
        memcpy(L->l.spent_txid, spent, 32);
        L->l.n_rungs = (uint8_t)nr;
        for (k = 0; k < nr; k++) {
            uint8_t *raw = b->rung_buf[rbuf_used++];
            uint32_t seq = k == 0 ? 0 : gz_tw_lock(k, nr, 121, 3);
            uint64_t fee = (uint64_t)rate[k] * (key->script_path ? 155 : 111);
            size_t len;
            bn_nosign = !sign;
            len = bn_rung(key, spent, L->l.spent_vout, AMOUNT, 2, seq, AMOUNT - fee, PAYOUT_SPK, raw);
            bn_nosign = 0;
            if (!len) return -1;
            L->l.rung[k] = raw;
            L->l.rung_len[k] = (uint32_t)len;
            b->n_rungs++;
        }
    }
    b->n_ladders = li;
    return 0;
}

static int seal_blob(blob_fx *b, size_t min_size)
{
    gz_tw_header h = {1, 121, 3};
    gz_tw_record_in rec[GZ_TW_MAX_LADDERS];
    size_t i, size;
    for (i = 0; i < b->n_ladders; i++) {
        rec[i].kind = GZ_TW_KIND_LADDER;
        rec[i].ladder = b->lad[i].l;
    }
    for (size = min_size; size <= 65536; size += 1024) {
        free(b->pt);
        b->pt = malloc(size);
        if (gz_tw_blob_build(&h, rec, b->n_ladders, size, b->pt) == 0) break;
    }
    if (size > 65536) return -1;
    b->size = size;
    b->ct = malloc(size + GZ_TW_TAG_LEN);
    gz_tw_state_seal(b->T.txid, b->pt, size, b->ct);
    return 0;
}

static void blob_fx_free(blob_fx *b)
{
    free(b->pt);
    free(b->ct);
    b->pt = b->ct = NULL;
    gz_tw_tx_free(&b->T);
}

/* ---------------------------------------------------------- the checker */

/* The full check of one rung against its spent output (the T-1 stand-in):
 * parse it as the tower does, locate the witness, compute the BIP 341
 * sighash, verify BIP 340 (and, on the script path, the taproot commitment).
 * pk: X's output key, parsed once per X. 1 valid, 0 invalid. */
static int check_rung(const uint8_t *raw, size_t len, uint64_t amount, const uint8_t spk[34],
                      const secp256k1_xonly_pubkey *pk, const uint8_t want_prevout[36])
{
    gz_tw_tx tx;
    bn_view v;
    uint8_t sh[32];
    int ok;
    if (gz_tw_tx_parse_rung(raw, len, &tx)) return 0;
    ok = tx.n_in == 1 && tx.n_out == 1 && memcmp(tx.in[0].prev_txid, want_prevout, 32) == 0 &&
         tx.in[0].prev_vout == (uint32_t)bn_get_le(want_prevout + 32, 4) && tx.out[0].value < amount;
    gz_tw_tx_free(&tx);
    if (!ok || bn_view_of(raw, len, &v)) return 0;
    if (v.n_wit == 1) {
        if (v.wit_len[0] != 64) return 0;
        bn_sighash(&v, amount, spk, 34, NULL, sh);
        return secp256k1_schnorrsig_verify(vctx, v.wit[0], sh, 32, pk);
    }
    if (v.n_wit == 3) {   /* <sig> <32-byte key> CHECKSIG, control block of depth 0 */
        uint8_t leaf[32], buf[64], tweak[32];
        secp256k1_xonly_pubkey lk, ik;
        if (v.wit_len[0] != 64 || v.wit_len[1] != 34 || v.wit[1][0] != 0x20 || v.wit[1][33] != 0xac ||
            v.wit_len[2] != 33 || (v.wit[2][0] & 0xfe) != 0xc0)
            return 0;
        bn_leaf_hash(v.wit[1], 34, leaf);
        if (!secp256k1_xonly_pubkey_parse(vctx, &ik, v.wit[2] + 1)) return 0;
        memcpy(buf, v.wit[2] + 1, 32);
        memcpy(buf + 32, leaf, 32);
        bn_tagged(&BN_TAPTWEAK, buf, 64, tweak);
        if (!secp256k1_xonly_pubkey_tweak_add_check(vctx, spk + 2, v.wit[2][0] & 1, &ik, tweak)) return 0;
        if (!secp256k1_xonly_pubkey_parse(vctx, &lk, v.wit[1] + 1)) return 0;
        bn_sighash(&v, amount, spk, 34, leaf, sh);
        return secp256k1_schnorrsig_verify(vctx, v.wit[0], sh, 32, &lk);
    }
    return 0;
}

/* The whole blob: open, parse, then every rung of every ladder fully. */
static uint8_t *thr_pt_buf(void);
static int check_blob(const blob_fx *b)
{
    uint8_t *pt = thr_pt_buf();
    gz_tw_parsed *p = malloc(sizeof *p);
    size_t i, k;
    int good = 0;
    if (gz_tw_state_open(b->T.txid, b->ct, b->size + GZ_TW_TAG_LEN, pt)) abort();
    if (gz_tw_blob_parse(pt, b->size, p) != GZ_TW_PARSE_OK) abort();
    for (i = 0; i < p->n_ladders; i++) {
        secp256k1_xonly_pubkey pk;
        uint8_t prev[36];
        const bn_key *key = b->lad[i].key;
        if (!secp256k1_xonly_pubkey_parse(vctx, &pk, key->spk + 2)) abort();
        memcpy(prev, p->ladder[i].spent_txid, 32);
        bn_put_le(prev + 32, p->ladder[i].spent_vout, 4);
        for (k = 0; k < p->ladder[i].n_rungs; k++)
            good += check_rung(p->ladder[i].rung[k], p->ladder[i].rung_len[k], b->lad[i].amount, key->spk, &pk, prev);
    }
    free(p);
    return good;
}

/* ---------------------------------------------------------- the harness */

typedef void (*op_fn)(void *ctx);

typedef struct row {
    const char *name;
    bn_stats s;
    double steal, thr_ms;
    long m;
} row;

static volatile uint64_t sink;

/* ops per repetition so that one repetition takes about REP_SECONDS */
static long calibrate(op_fn f, void *ctx)
{
    long m = 1;
    for (;;) {
        double t0 = bn_now(), dt;
        long i;
        for (i = 0; i < m; i++) f(ctx);
        dt = bn_now() - t0;
        if (dt > REP_SECONDS / 4 || m > (1L << 26)) return dt > 0 ? (long)(m * REP_SECONDS / dt) + 1 : m;
        m *= 4;
    }
}

static void print_row(const char *name, const bn_stats *s, double steal, double thr_ms, long m)
{
    printf("| %s | %.3f | %.3f | %.3f | %.3f | %.0f%% | %ld | %.1f | %.1f |\n", name, s->median, s->p95, s->min,
           s->max, s->median > 0 ? 100.0 * (s->max - s->min) / s->median : 0.0, m, steal, thr_ms);
    fflush(stdout);
}

static void row_header(const char *title)
{
    printf("\n### %s\n\n", title);
    printf("| step | median µs | p95 µs | min µs | max µs | spread (max-min)/median | ops per rep | steal %% | "
           "throttled ms |\n");
    printf("|---|---|---|---|---|---|---|---|---|\n");
}

static bn_stats run_row(const char *name, op_fn f, void *ctx)
{
    double v[1000];
    long m = calibrate(f, ctx), i;
    int r;
    bn_cpu a, b;
    bn_stats s;
    bn_cpu_read(&a);
    for (r = 0; r < REPS; r++) {
        double t0 = bn_now();
        for (i = 0; i < m; i++) f(ctx);
        v[r] = (bn_now() - t0) * 1e6 / (double)m;
    }
    bn_cpu_read(&b);
    s = bn_stats_of(v, REPS);
    print_row(name, &s, bn_steal_pct(&a, &b), (double)(b.throttled_us - a.throttled_us) / 1000.0, m);
    return s;
}

/* --- threads */
static __thread uint8_t *tl_pt;
static uint8_t *thr_pt_buf(void)
{
    if (!tl_pt) tl_pt = malloc(65536);
    return tl_pt;
}

static __thread gz_tw_parsed *tl_parsed;
/* frees what this thread allocated lazily */
static void thread_cleanup(void)
{
    free(tl_pt);
    tl_pt = NULL;
    free(tl_parsed);
    tl_parsed = NULL;
    EVP_MD_CTX_free(bn_evp);
    bn_evp = NULL;
}

typedef struct mt {
    op_fn f;
    void *ctx;
    long m;
    int nthr;
    pthread_barrier_t bar;
    double t_start[1000], t_end[1000][16];
} mt;

typedef struct mt_arg {
    mt *g;
    int id;
} mt_arg;

static void *mt_main(void *va)
{
    mt_arg *a = va;
    mt *g = a->g;
    int r;
    long i;
    for (r = 0; r < REPS; r++) {
        pthread_barrier_wait(&g->bar);
        if (a->id == 0) g->t_start[r] = bn_now();
        pthread_barrier_wait(&g->bar);
        for (i = 0; i < g->m; i++) g->f(g->ctx);
        g->t_end[r][a->id] = bn_now();
    }
    thread_cleanup();
    return NULL;
}

/* T threads at once; per repetition: throughput of all threads together. */
static void run_mt(const char *name, op_fn f, void *ctx, int nthr)
{
    mt *g = calloc(1, sizeof *g);
    pthread_t th[16];
    mt_arg args[16];
    double thru[1000], lat[1000];
    int r, t;
    bn_cpu a, b;
    bn_stats s1, s2;
    g->f = f;
    g->ctx = ctx;
    g->m = calibrate(f, ctx);
    g->nthr = nthr;
    pthread_barrier_init(&g->bar, NULL, (unsigned)nthr);
    bn_cpu_read(&a);
    for (t = 0; t < nthr; t++) {
        args[t].g = g;
        args[t].id = t;
        pthread_create(&th[t], NULL, mt_main, &args[t]);
    }
    for (t = 0; t < nthr; t++) pthread_join(th[t], NULL);
    bn_cpu_read(&b);
    for (r = 0; r < REPS; r++) {
        double end = 0, sum = 0;
        for (t = 0; t < nthr; t++) {
            if (g->t_end[r][t] > end) end = g->t_end[r][t];
            sum += g->t_end[r][t] - g->t_start[r];
        }
        thru[r] = (double)nthr * (double)g->m / (end - g->t_start[r]);
        lat[r] = sum / nthr * 1e6 / (double)g->m;
    }
    s1 = bn_stats_of(thru, REPS);
    s2 = bn_stats_of(lat, REPS);
    printf("| %s | %d | %.0f | %.0f | %.0f | %.3f | %.3f | %.1f | %.1f |\n", name, nthr, s1.median, s1.min, s1.max,
           s2.median, s2.p95, bn_steal_pct(&a, &b), (double)(b.throttled_us - a.throttled_us) / 1000.0);
    fflush(stdout);
    pthread_barrier_destroy(&g->bar);
    free(g);
}

/* ---------------------------------------------------------- the ops */

static blob_fx B17, B49, B17S;
static gz_tw_engine *ENG;
static uint8_t RUNG_KP[400], RUNG_SP[400], RUNG_BAD[400];
static size_t RUNG_KP_LEN, RUNG_SP_LEN;
static secp256k1_xonly_pubkey PK_KP, PK_SP;
static uint8_t PREV_KP[36], PREV_SP[36], PREV_WRONG[36];
static uint8_t SH_KP[32];
static uint8_t SIGS[256][64], MSGS[256][32];
static secp256k1_xonly_pubkey PKS[256];

static void match_cb(void *c, const uint8_t s[32], uint64_t id, const uint8_t *b, size_t l)
{
    (void)s;
    (void)b;
    *(uint64_t *)c += id + l;
}
static void op_locate(void *c)
{
    uint64_t acc = 0;
    (void)c;
    gz_tw_engine_match(ENG, B17.T.txid, match_cb, &acc);
    sink += acc;
}
static void op_decrypt(void *c)
{
    blob_fx *b = c;
    if (gz_tw_state_open(b->T.txid, b->ct, b->size + GZ_TW_TAG_LEN, thr_pt_buf())) abort();
}
static uint8_t CT1K[1024 + 16];
static void op_decrypt1k(void *c)
{
    (void)c;
    if (gz_tw_state_open(B17.T.txid, CT1K, sizeof CT1K, thr_pt_buf())) abort();
}
static void op_blob_parse(void *c)
{
    blob_fx *b = c;
    gz_tw_parsed *p;
    if (!tl_parsed) tl_parsed = malloc(sizeof *tl_parsed);
    p = tl_parsed;
    if (gz_tw_blob_parse(b->pt, b->size, p) != GZ_TW_PARSE_OK) abort();
    sink += p->n_ladders;
}
static void op_tx_parse(void *c)
{
    gz_tw_tx tx;
    (void)c;
    if (gz_tw_tx_parse_rung(RUNG_KP, RUNG_KP_LEN, &tx)) abort();
    sink += tx.vsize;
    gz_tw_tx_free(&tx);
}
static void op_view(void *c)
{
    bn_view v;
    (void)c;
    if (bn_view_of(RUNG_KP, RUNG_KP_LEN, &v)) abort();
    sink += v.n_wit;
}
static void op_sighash_kp(void *c)
{
    bn_view v;
    uint8_t sh[32];
    (void)c;
    bn_view_of(RUNG_KP, RUNG_KP_LEN, &v);
    bn_sighash(&v, AMOUNT, KEY_KP.spk, 34, NULL, sh);
    sink += sh[0];
}
static void op_sighash_sp(void *c)
{
    bn_view v;
    uint8_t sh[32], leaf[32];
    (void)c;
    bn_view_of(RUNG_SP, RUNG_SP_LEN, &v);
    bn_leaf_hash(v.wit[1], 34, leaf);
    bn_sighash(&v, AMOUNT, KEY_SP.spk, 34, leaf, sh);
    sink += sh[0];
}
static void op_pk_parse(void *c)
{
    secp256k1_xonly_pubkey pk;
    (void)c;
    sink += (uint64_t)secp256k1_xonly_pubkey_parse(vctx, &pk, KEY_KP.spk + 2);
}
static void op_verify(void *c)
{
    bn_view v;
    (void)c;
    bn_view_of(RUNG_KP, RUNG_KP_LEN, &v);
    if (!secp256k1_schnorrsig_verify(vctx, v.wit[0], SH_KP, 32, &PK_KP)) abort();
}
static void op_verify_bad(void *c)
{
    static const uint8_t z[32] = {1};
    bn_view v;
    (void)c;
    bn_view_of(RUNG_KP, RUNG_KP_LEN, &v);
    if (secp256k1_schnorrsig_verify(vctx, v.wit[0], z, 32, &PK_KP)) abort();
}
static void op_commit(void *c)
{
    bn_view v;
    uint8_t leaf[32], buf[64], tweak[32];
    secp256k1_xonly_pubkey ik;
    (void)c;
    bn_view_of(RUNG_SP, RUNG_SP_LEN, &v);
    bn_leaf_hash(v.wit[1], 34, leaf);
    if (!secp256k1_xonly_pubkey_parse(vctx, &ik, v.wit[2] + 1)) abort();
    memcpy(buf, v.wit[2] + 1, 32);
    memcpy(buf + 32, leaf, 32);
    bn_tagged(&BN_TAPTWEAK, buf, 64, tweak);
    if (!secp256k1_xonly_pubkey_tweak_add_check(vctx, KEY_SP.spk + 2, v.wit[2][0] & 1, &ik, tweak)) abort();
}
static int BATCH_K;
static void op_batch(void *c)
{
    int i;
    (void)c;
    for (i = 0; i < BATCH_K; i++)
        if (!secp256k1_schnorrsig_verify(vctx, SIGS[i], MSGS[i], 32, &PKS[i])) abort();
}
static void op_reject_peek(void *c)
{
    (void)c;
    /* the input's outpoint sits at bytes 7..42 of a one-input segwit rung */
    sink += RUNG_KP_LEN > 43 && RUNG_KP[4] == 0 && RUNG_KP[6] == 1 && memcmp(RUNG_KP + 7, PREV_WRONG, 36) != 0;
}
static void op_reject_parse_prevout(void *c)
{
    (void)c;
    if (check_rung(RUNG_KP, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &PK_KP, PREV_WRONG)) abort();
}
static void op_reject_amount(void *c)
{
    (void)c;   /* an output above the spent amount: refused before the sighash */
    if (check_rung(RUNG_KP, RUNG_KP_LEN, 1000, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
}
static void op_reject_malformed(void *c)
{
    (void)c;
    if (check_rung(RUNG_KP, RUNG_KP_LEN - 5, AMOUNT, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
}
static void op_decoy(void *c)
{
    (void)c;   /* right outpoint and shape, signature over another amount: costs a full check */
    if (check_rung(RUNG_BAD, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
}
static void op_full_kp(void *c)
{
    (void)c;
    if (!check_rung(RUNG_KP, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
}
static void op_full_kp_pk(void *c)
{
    secp256k1_xonly_pubkey pk;
    (void)c;
    if (!secp256k1_xonly_pubkey_parse(vctx, &pk, KEY_KP.spk + 2)) abort();
    if (!check_rung(RUNG_KP, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &pk, PREV_KP)) abort();
}
static void op_full_sp(void *c)
{
    (void)c;
    if (!check_rung(RUNG_SP, RUNG_SP_LEN, AMOUNT, KEY_SP.spk, &PK_SP, PREV_SP)) abort();
}
static void op_blob(void *c)
{
    blob_fx *b = c;
    if (check_blob(b) != (int)b->n_rungs) abort();
}

/* ---------------------------------------------------------- memory */

static size_t heap_used(void)
{
    struct mallinfo2 mi = mallinfo2();
    return mi.uordblks + mi.hblkhd;
}

static long rss_kb(void)
{
    FILE *f = fopen("/proc/self/statm", "r");
    long pages = 0, res = 0;
    if (f) {
        if (fscanf(f, "%ld %ld", &pages, &res) != 2) res = 0;
        fclose(f);
    }
    return res * 4;
}

static uint8_t TOWER_SK[32];
static gz_sg_tw_key *TK;
static gz_tw_engine *new_engine(uint32_t max_blob)
{
    gz_tw_terms t;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = max_blob;
    t.max_blobs_per_session = 20000;
    t.max_retention = 52560;
    t.max_sessions_per_connection = 4;
    t.storage_budget = 1ull << 40;
    t.storage_reserve = 0;
    t.max_sessions_per_addr = 1u << 30;
    t.max_sessions_per_prefix = 1u << 30;
    t.empty_session_expiry = 144;
    if (!TK) {
        memset(TOWER_SK, 0x42, 32);
        TK = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, TOWER_SK);
        if (!TK) abort();
    }
    return gz_tw_engine_new(TK, &t, NULL, NULL);
}

/* N blobs of size sz under N distinct locators, 20,000 per session (the
 * per-session quota), loaded through replay as at a restart. */
static gz_tw_engine *fill_engine(size_t n, size_t sz, const uint8_t *data, double *secs)
{
    gz_tw_engine *e = new_engine((uint32_t)sz + 16);
    gz_tw_persist_rec r;
    size_t i;
    double t0 = bn_now();
    uint8_t *blob = malloc(sz);
    if (data) memcpy(blob, data, sz);
    else memset(blob, 0xab, sz);
    gz_tw_engine_set_tip(e, 100, (const uint8_t[32]){0});
    for (i = 0; i < n; i++) {
        if (i % 20000 == 0) {
            memset(&r, 0, sizeof r);
            r.kind = GZ_TW_P_SESSION;
            bn_put_le(r.session, i / 20000 + 1, 8);
            r.session[31] = 0x77;
            r.state_blob_size = (uint32_t)sz - 16;
            r.opened_height = 1;
            r.addr[0] = (uint8_t)(i / 20000);
            r.prefix[0] = (uint8_t)(i / 20000);
            if (gz_tw_engine_replay(e, &r)) abort();
        }
        r.kind = GZ_TW_P_STORE;
        memset(r.locator, 0, 16);
        bn_put_le(r.locator, (uint64_t)i * 0x9e3779b97f4a7c15ull, 8);
        bn_put_le(r.locator + 8, i, 8);
        r.blob_kind = GZ_TW_BLOB_STATE;
        r.retain_until = 50000;
        r.start_height = 1;
        bn_put_le(blob, i, 8);   /* distinct contents */
        r.blob = blob;
        r.blob_len = sz;
        if (gz_tw_engine_replay(e, &r)) abort();
    }
    free(blob);
    if (secs) *secs = bn_now() - t0;
    return e;
}

static int mem_mode(size_t n, size_t sz)
{
    size_t h0, h1;
    long r0, r1;
    double secs;
    gz_tw_engine *e;
    bn_cpu a, b;
    h0 = heap_used();
    r0 = rss_kb();
    bn_cpu_read(&a);
    e = fill_engine(n, sz, NULL, &secs);
    bn_cpu_read(&b);
    h1 = heap_used();
    r1 = rss_kb();
    printf("| %zu | %zu | %.1f | %.1f | %.1f | %.1f | %.2f | %.1f |\n", n, sz, (double)(h1 - h0) / 1048576.0,
           (double)(h1 - h0) / (double)n, (double)(h1 - h0) / (double)n - (double)sz,
           (double)(r1 - r0) * 1024.0 / (double)n, secs, bn_steal_pct(&a, &b));
    gz_tw_engine_free(e);
    return 0;
}

/* M state blobs, each under its own trigger, each with 17 ladders (44
 * rungs); arm them all and report the scheduler's memory per armed ladder. */
static int arm_mode(size_t m)
{
    blob_fx *b = calloc(1, sizeof *b);
    gz_tw_engine *e = new_engine(9216 + 16);
    gz_tw_sched *s = gz_tw_sched_new(3, 100);
    uint8_t (*Traw)[4096] = malloc(m * sizeof *Traw);
    size_t *Tlen = malloc(m * sizeof *Tlen);
    size_t i, h0, h1, added = 0;
    long r0, r1;
    double t0, t_half = 0, t1;
    gz_tw_persist_rec r;
    bn_cpu a, c;
    gz_tw_engine_set_tip(e, 100, (const uint8_t[32]){0});
    for (i = 0; i < m; i++) {
        if (i % 20000 == 0) {
            memset(&r, 0, sizeof r);
            r.kind = GZ_TW_P_SESSION;
            bn_put_le(r.session, i / 20000 + 1, 8);
            r.state_blob_size = 9216;
            r.opened_height = 1;
            if (gz_tw_engine_replay(e, &r)) abort();
        }
        make_T(b, 17, (uint32_t)i);
        if (make_ladders(b, 8, 8, &KEY_KP, 0)) abort();
        free(b->ct);
        b->ct = NULL;
        if (seal_blob(b, 9216) || b->size != 9216) abort();
        memcpy(Traw[i], b->T_raw, b->T_len);
        Tlen[i] = b->T_len;
        r.kind = GZ_TW_P_STORE;
        gz_tw_state_locator(b->T.txid, r.locator);
        r.blob_kind = GZ_TW_BLOB_STATE;
        r.retain_until = 50000;
        r.start_height = 1;
        r.blob = b->ct;
        r.blob_len = b->size + 16;
        if (gz_tw_engine_replay(e, &r)) abort();
        gz_tw_tx_free(&b->T);
    }
    h0 = heap_used();
    r0 = rss_kb();
    bn_cpu_read(&a);
    t0 = bn_now();
    for (i = 0; i < m; i++) {
        added += gz_tw_sched_arm(s, e, Traw[i], Tlen[i]);
        if (i + 1 == m / 2) t_half = bn_now() - t0;
    }
    t1 = bn_now() - t0;
    bn_cpu_read(&c);
    h1 = heap_used();
    r1 = rss_kb();
    printf("| %zu | %zu | %.1f | %.0f | %.0f | %.2f | %.2f | %.1f |\n", m, added, (double)(h1 - h0) / 1048576.0,
           (double)(h1 - h0) / (double)added, (double)(r1 - r0) * 1024.0 / (double)added, t_half, t1 - t_half,
           bn_steal_pct(&a, &c));
    gz_tw_sched_free(s);
    gz_tw_engine_free(e);
    free(Traw);
    free(Tlen);
    blob_fx_free(b);
    free(b);
    return 0;
}

/* ---------------------------------------------------------- main */

static void teardown(void)
{
    blob_fx_free(&B17);
    blob_fx_free(&B49);
    blob_fx_free(&B17S);
    gz_sg_tw_key_free(TK);
    TK = NULL;
    thread_cleanup();
    secp256k1_context_destroy(vctx);
}

static void setup(void)
{
    blob_fx tmp;
    bn_view v;
    size_t i;
    vctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (sodium_init() < 0) abort();
    bn_tags_init();
    if (bn_key_init(&KEY_KP, 7, 0) || bn_key_init(&KEY_SP, 9, 1)) abort();
    {
        bn_key pay;
        if (bn_key_init(&pay, 11, 0)) abort();
        memcpy(PAYOUT_SPK, pay.spk, 34);
    }
    if (!secp256k1_xonly_pubkey_parse(vctx, &PK_KP, KEY_KP.spk + 2) ||
        !secp256k1_xonly_pubkey_parse(vctx, &PK_SP, KEY_SP.spk + 2))
        abort();
    /* the realistic blob: 4 pending payments each way (channel.md 7.5), 17 ladders, 44 rungs, 9,216 bytes */
    make_T(&B17, 17, 1);
    if (make_ladders(&B17, 8, 8, &KEY_KP, 1) || seal_blob(&B17, 9216)) abort();
    /* the old parse bound: 24 HTLCs, 49 ladders, 124 rungs */
    make_T(&B49, 49, 2);
    if (make_ladders(&B49, 24, 24, &KEY_KP, 1) || seal_blob(&B49, 9216)) abort();
    /* the 17-ladder blob with script-path rungs */
    {
        static const unsigned n1 = 8, n2 = 8;
        make_T(&B17S, 17, 3);
        /* T's outputs carry the key-path key; script-path rungs check against KEY_SP's script, so
           point the fixture's amounts and keys at KEY_SP */
        if (make_ladders(&B17S, n1, n2, &KEY_SP, 1) || seal_blob(&B17S, 9216)) abort();
    }
    /* single rungs */
    memset(&tmp, 0, sizeof tmp);
    make_T(&tmp, 2, 9);
    memcpy(PREV_KP, tmp.T.txid, 32);
    bn_put_le(PREV_KP + 32, 0, 4);
    memcpy(PREV_SP, tmp.T.txid, 32);
    bn_put_le(PREV_SP + 32, 1, 4);
    memcpy(PREV_WRONG, PREV_KP, 36);
    PREV_WRONG[5] ^= 1;
    RUNG_KP_LEN = bn_rung(&KEY_KP, tmp.T.txid, 0, AMOUNT, 2, 39, AMOUNT - 2220, PAYOUT_SPK, RUNG_KP);
    RUNG_SP_LEN = bn_rung(&KEY_SP, tmp.T.txid, 1, AMOUNT, 2, 39, AMOUNT - 3100, PAYOUT_SPK, RUNG_SP);
    gz_tw_tx_free(&tmp.T);
    /* a decoy: signed over another amount */
    if (bn_rung(&KEY_KP, tmp.T.txid, 0, AMOUNT + 1, 2, 39, AMOUNT - 2220, PAYOUT_SPK, RUNG_BAD) != RUNG_KP_LEN) abort();
    if (!RUNG_KP_LEN || !RUNG_SP_LEN) abort();
    bn_view_of(RUNG_KP, RUNG_KP_LEN, &v);
    bn_sighash(&v, AMOUNT, KEY_KP.spk, 34, NULL, SH_KP);
    /* sanity: both backends agree, valid rungs verify, the decoy does not */
    {
        uint8_t a[32], b[32];
        bn_backend = 0;
        bn_sighash(&v, AMOUNT, KEY_KP.spk, 34, NULL, a);
        bn_backend = 1;
        bn_sighash(&v, AMOUNT, KEY_KP.spk, 34, NULL, b);
        bn_backend = 0;
        if (memcmp(a, b, 32)) abort();
    }
    if (!check_rung(RUNG_KP, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
    if (!check_rung(RUNG_SP, RUNG_SP_LEN, AMOUNT, KEY_SP.spk, &PK_SP, PREV_SP)) abort();
    if (check_rung(RUNG_BAD, RUNG_KP_LEN, AMOUNT, KEY_KP.spk, &PK_KP, PREV_KP)) abort();
    if (check_blob(&B17) != (int)B17.n_rungs || check_blob(&B49) != (int)B49.n_rungs ||
        check_blob(&B17S) != (int)B17S.n_rungs)
        abort();
    /* 256 distinct signatures for the batch rows */
    for (i = 0; i < 256; i++) {
        uint8_t sk[32];
        memset(sk, (uint8_t)(i + 1), 32);
        sk[0] = 0x03;
        memset(MSGS[i], (uint8_t)i, 32);
        {
            uint8_t x[32];
            if (bk_xonly(sk, NULL, x, NULL) || bk_sign(sk, NULL, MSGS[i], SIGS[i])) abort();
            if (!secp256k1_xonly_pubkey_parse(vctx, &PKS[i], x)) abort();
        }
    }
    /* a 1,024-byte blob for the smallest decryption */
    {
        uint8_t pt[1024];
        memset(pt, 0, sizeof pt);
        gz_tw_state_seal(B17.T.txid, pt, sizeof pt, CT1K);
    }
}

int main(int argc, char **argv)
{
    int i, quick = 0, nthr[8] = {1, 2, 4}, n_nthr = 3;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--reps") && i + 1 < argc) REPS = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--quick")) quick = 1;
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) {
            char *p = argv[++i];
            n_nthr = 0;
            while (*p && n_nthr < 8) {
                nthr[n_nthr++] = atoi(p);
                while (*p && *p != ',') p++;
                if (*p) p++;
            }
        } else if (!strcmp(argv[i], "--mem") && i + 2 < argc) {
            setup();
            int rc = mem_mode((size_t)atol(argv[i + 1]), (size_t)atol(argv[i + 2]));
            teardown();
            return rc;
        } else if (!strcmp(argv[i], "--arm") && i + 1 < argc) {
            setup();
            int rc = arm_mode((size_t)atol(argv[i + 1]));
            teardown();
            return rc;
        } else {
            fprintf(stderr, "usage: %s [--reps R] [--threads 1,2,4] [--quick] | --mem N SIZE | --arm M\n", argv[0]);
            return 2;
        }
    }
    if (REPS < 3 || REPS > 1000) REPS = 31;
    if (quick) REP_SECONDS = 0.004;
    setup();
    {
        double secs;
        ENG = fill_engine(quick ? 2000 : 100000, 1024, NULL, &secs);
        /* and the real blob under its real locator */
        gz_tw_persist_rec r;
        memset(&r, 0, sizeof r);
        r.kind = GZ_TW_P_SESSION;
        memset(r.session, 0x99, 32);
        r.state_blob_size = (uint32_t)B17.size;
        gz_tw_engine_replay(ENG, &r);
        r.kind = GZ_TW_P_STORE;
        gz_tw_state_locator(B17.T.txid, r.locator);
        r.blob_kind = GZ_TW_BLOB_STATE;
        r.retain_until = 50000;
        r.blob = B17.ct;
        r.blob_len = B17.size + 16;
        if (gz_tw_engine_replay(ENG, &r)) abort();
    }
    printf("Fixture: key-path rung %zu bytes, script-path rung %zu bytes; blob of 17 ladders/%zu rungs = %zu bytes; "
           "blob of 49 ladders/%zu rungs = %zu bytes; repetitions %d\n",
           RUNG_KP_LEN, RUNG_SP_LEN, B17.n_rungs, B17.size, B49.n_rungs, B49.size, REPS);

    row_header("(1a) Each step of checking one candidate rung, one core");
    bn_backend = 0;
    run_row("locate: engine match by locator (100,000 blobs held)", op_locate, NULL);
    run_row("decrypt: open a 1,024-byte state blob (key = SHA256(T), ChaCha20-Poly1305)", op_decrypt1k, NULL);
    run_row("decrypt: open a 9,216-byte state blob (the ladder profile)", op_decrypt, &B17);
    run_row("decrypt: open the 49-ladder blob", op_decrypt, &B49);
    run_row("decode: parse the 17-ladder plaintext (gz_tw_blob_parse)", op_blob_parse, &B17);
    run_row("decode: parse the 49-ladder plaintext", op_blob_parse, &B49);
    run_row("parse one rung (gz_tw_tx_parse_rung, txid included, libsodium SHA-256)", op_tx_parse, NULL);
    run_row("locate the witness and sighash fields", op_view, NULL);
    run_row("sighash, key path, libsodium SHA-256", op_sighash_kp, NULL);
    run_row("sighash, script path (with leaf hash), libsodium SHA-256", op_sighash_sp, NULL);
    bn_backend = 1;
    run_row("sighash, key path, OpenSSL SHA-256 (SHA-NI)", op_sighash_kp, NULL);
    run_row("sighash, script path, OpenSSL SHA-256 (SHA-NI)", op_sighash_sp, NULL);
    bn_backend = 0;
    run_row("parse X's output key (x-only lift, once per outpoint)", op_pk_parse, NULL);
    run_row("verify one BIP 340 signature (valid)", op_verify, NULL);
    run_row("verify one BIP 340 signature (invalid)", op_verify_bad, NULL);
    run_row("script path only: taproot commitment check (tweak_add_check)", op_commit, NULL);

    row_header("(1b) Batch verification: k signatures, cost per signature (no batch API in the pinned library: "
               "k single verifications)");
    {
        static const int ks[5] = {1, 4, 16, 64, 256};
        int j;
        for (j = 0; j < 5; j++) {
            char name[96];
            double v[1000];
            long m, x;
            int r;
            bn_cpu a, b;
            bn_stats s;
            BATCH_K = ks[j];
            m = calibrate(op_batch, NULL);
            bn_cpu_read(&a);
            for (r = 0; r < REPS; r++) {
                double t0 = bn_now();
                for (x = 0; x < m; x++) op_batch(NULL);
                v[r] = (bn_now() - t0) * 1e6 / (double)m / ks[j];
            }
            bn_cpu_read(&b);
            s = bn_stats_of(v, REPS);
            snprintf(name, sizeof name, "k = %d, per signature", ks[j]);
            print_row(name, &s, bn_steal_pct(&a, &b), (double)(b.throttled_us - a.throttled_us) / 1000.0, m);
        }
    }

    row_header("(1c) Rejecting an invalid candidate, cheapest first");
    run_row("wrong prevout, seen in the raw bytes before any parse", op_reject_peek, NULL);
    run_row("wrong prevout, after the full parse", op_reject_parse_prevout, NULL);
    run_row("output above the spent amount, after the parse", op_reject_amount, NULL);
    run_row("malformed (truncated), parse fails", op_reject_malformed, NULL);
    run_row("decoy: right outpoint and shape, signed over another amount (full check, fails)", op_decoy, NULL);

    row_header("(1d) A full check: one rung, one blob");
    run_row("full rung, key path, libsodium (X's key cached)", op_full_kp, NULL);
    run_row("full rung, key path, libsodium, X's key parsed each time", op_full_kp_pk, NULL);
    bn_backend = 1;
    run_row("full rung, key path, OpenSSL SHA-256", op_full_kp, NULL);
    run_row("full rung, script path, OpenSSL SHA-256", op_full_sp, NULL);
    bn_backend = 0;
    run_row("full rung, script path, libsodium", op_full_sp, NULL);
    run_row("whole blob: 17 ladders, 44 key-path rungs (open, parse, check all)", op_blob, &B17);
    run_row("whole blob: 17 ladders, 44 script-path rungs", op_blob, &B17S);
    run_row("whole blob: 49 ladders, 124 key-path rungs", op_blob, &B49);

    printf("\n### (1e) N cores: threads at once, aggregate throughput (ops/s) and per-op latency\n\n");
    printf("| op | threads | ops/s median | ops/s min | ops/s max | latency median µs | latency p95 µs | steal %% | "
           "throttled ms |\n|---|---|---|---|---|---|---|---|---|\n");
    for (i = 0; i < n_nthr; i++) run_mt("verify one signature", op_verify, NULL, nthr[i]);
    for (i = 0; i < n_nthr; i++) run_mt("full rung, key path, libsodium", op_full_kp, NULL, nthr[i]);
    for (i = 0; i < n_nthr; i++) run_mt("whole 17-ladder blob (44 rungs)", op_blob, &B17, nthr[i]);
    printf("\nsink %llu\n", (unsigned long long)(sink & 1));
    gz_tw_engine_free(ENG);
    teardown();
    return 0;
}
