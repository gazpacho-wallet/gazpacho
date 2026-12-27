/* The rung verifier (tower piece T-1; gazpacho/tower_verify.h;
 * spec/watchtower.md 4.4; docs/design-2026-12/TOWER-SCHEDULING.md 14).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 *   1. honest rows: one rung per row of the pre-signing map a tower holds,
 *      built by the repository's own builders with real signatures: every
 *      penalty (targets 0, 1, 2; row 12) of a revoked host commitment the
 *      two-party simulator's member signed through its signer, and every
 *      claim rung (row 14) of vector V-CH-15 (the reference's signatures);
 *      each is valid for its class with the path, delay, fee and ids the
 *      builder recorded, never more than its class's weight, and a 34-byte
 *      payout reaches that weight exactly;
 *   2. refusals: each rule of each stage, with the exact verdict;
 *   3. properties: every single-byte change of every honest rung is refused
 *      or keeps every fact; every prefix and every extension is refused;
 *      the same call twice gives the same answer; the work stays inside the
 *      constant bounds on every call this test makes.
 *
 * Usage: test_tower_verify VECTORS (tests/channel/vectors.txt). */
#define _POSIX_C_SOURCE 200809L   /* strtok_r (vec.h), also under the mutation runner's -std=c11 */
#include "gazpacho/channel_engine.h"
#include "gazpacho/tower_verify.h"
#include "../check.h"
#include "sim_channel.h"
#include "vec.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;

/* ---------------------------------------------------------------- helpers */

typedef struct honest {
    uint8_t cls;
    uint8_t raw[400];
    size_t len;
    uint8_t prev_txid[32];
    uint32_t prev_vout;
    uint64_t amount;
    uint8_t spk[34];
    /* what the builder recorded */
    uint32_t lock;
    uint64_t fee, vsize, out_value;
    uint8_t txid[32];
    int rung;
} honest;

#define MAX_HONEST 400
static honest H[MAX_HONEST];
static size_t NH, N_BY_CLASS[GZ_TWV_N_CLASSES];
static uint32_t MAX_WORK_CALLS, MAX_WORK_BYTES, MAX_WORK_EC;

static void input_of(const honest *h, gz_twv_input *in)
{
    memset(in, 0, sizeof *in);
    in->rung = h->raw;
    in->rung_len = h->len;
    in->cls = h->cls;
    memcpy(in->prev_txid, h->prev_txid, 32);
    in->prev_vout = h->prev_vout;
    in->prev_amount = h->amount;
    in->prev_spk = h->spk;
    in->prev_spk_len = 34;
    in->height = 500;
}

/* Every call goes through here: the work bounds and determinism are
 * asserted on each. */
static gz_twv_verdict run(const gz_twv_input *in, gz_twv_facts *f)
{
    gz_twv_facts f1, f2;
    gz_twv_work w1, w2;
    gz_twv_verdict v1 = gz_twv_verify(ctx, in, &f1, &w1), v2 = gz_twv_verify(ctx, in, &f2, &w2);
    CHECK(v1 == v2 && memcmp(&f1, &f2, sizeof f1) == 0 && memcmp(&w1, &w2, sizeof w1) == 0);
    CHECK((int)v1 >= 0 && v1 < GZ_TWV_N_VERDICTS);
    CHECK(w1.hash_calls <= GZ_TWV_MAX_HASH_CALLS && w1.hashed <= GZ_TWV_MAX_HASHED && w1.ec <= GZ_TWV_MAX_EC);
    if (w1.hash_calls > MAX_WORK_CALLS) MAX_WORK_CALLS = w1.hash_calls;
    if (w1.hashed > MAX_WORK_BYTES) MAX_WORK_BYTES = w1.hashed;
    if (w1.ec > MAX_WORK_EC) MAX_WORK_EC = w1.ec;
    if (f) *f = f1;
    return v1;
}

static gz_twv_verdict run_raw(const honest *h, const uint8_t *raw, size_t len, gz_twv_facts *f)
{
    gz_twv_input in;
    input_of(h, &in);
    in.rung = raw;
    in.rung_len = len;
    return run(&in, f);
}

static void dsha(const uint8_t *p, size_t n, uint8_t out[32])
{
    uint8_t h[32];
    gz_ch_sha256(p, n, h);
    gz_ch_sha256(h, 32, out);
}

/* A test-side transaction: a small independent parser and serializer, to
 * build the refusal cases (no length checks: it reads only the test's own
 * honest rungs). */
typedef struct titem {
    uint8_t b[128];
    size_t len;
} titem;
typedef struct ttx {
    uint32_t version, locktime;
    size_t n_in, n_out;
    struct {
        uint8_t txid[32];
        uint32_t vout, seq;
        uint8_t ss[8];
        size_t ss_len, n_wit;
        titem wit[6];
    } in[3];
    struct {
        uint64_t value;
        uint8_t spk[40];
        size_t spk_len;
    } out[3];
} ttx;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void tparse(const uint8_t *r, size_t len, ttx *t)
{
    size_t o = 4, i, k;
    memset(t, 0, sizeof *t);
    t->version = rd32(r);
    if (r[4] != 0 || r[5] != 1) abort();
    o = 6;
    t->n_in = r[o++];
    for (i = 0; i < t->n_in; i++) {
        memcpy(t->in[i].txid, r + o, 32);
        t->in[i].vout = rd32(r + o + 32);
        o += 36;
        t->in[i].ss_len = r[o++];
        memcpy(t->in[i].ss, r + o, t->in[i].ss_len);
        o += t->in[i].ss_len;
        t->in[i].seq = rd32(r + o);
        o += 4;
    }
    t->n_out = r[o++];
    for (i = 0; i < t->n_out; i++) {
        t->out[i].value = (uint64_t)rd32(r + o) | (uint64_t)rd32(r + o + 4) << 32;
        o += 8;
        t->out[i].spk_len = r[o++];
        memcpy(t->out[i].spk, r + o, t->out[i].spk_len);
        o += t->out[i].spk_len;
    }
    for (i = 0; i < t->n_in; i++) {
        t->in[i].n_wit = r[o++];
        for (k = 0; k < t->in[i].n_wit; k++) {
            t->in[i].wit[k].len = r[o++];
            memcpy(t->in[i].wit[k].b, r + o, t->in[i].wit[k].len);
            o += t->in[i].wit[k].len;
        }
    }
    t->locktime = rd32(r + o);
    if (o + 4 != len) abort();
}

static void w32(uint8_t *p, size_t *o, uint32_t v)
{
    p[(*o)++] = (uint8_t)v;
    p[(*o)++] = (uint8_t)(v >> 8);
    p[(*o)++] = (uint8_t)(v >> 16);
    p[(*o)++] = (uint8_t)(v >> 24);
}

static size_t tser(const ttx *t, uint8_t *p)
{
    size_t o = 0, i, k;
    w32(p, &o, t->version);
    p[o++] = 0;
    p[o++] = 1;
    p[o++] = (uint8_t)t->n_in;
    for (i = 0; i < t->n_in; i++) {
        memcpy(p + o, t->in[i].txid, 32);
        o += 32;
        w32(p, &o, t->in[i].vout);
        p[o++] = (uint8_t)t->in[i].ss_len;
        memcpy(p + o, t->in[i].ss, t->in[i].ss_len);
        o += t->in[i].ss_len;
        w32(p, &o, t->in[i].seq);
    }
    p[o++] = (uint8_t)t->n_out;
    for (i = 0; i < t->n_out; i++) {
        w32(p, &o, (uint32_t)t->out[i].value);
        w32(p, &o, (uint32_t)(t->out[i].value >> 32));
        p[o++] = (uint8_t)t->out[i].spk_len;
        memcpy(p + o, t->out[i].spk, t->out[i].spk_len);
        o += t->out[i].spk_len;
    }
    for (i = 0; i < t->n_in; i++) {
        p[o++] = (uint8_t)t->in[i].n_wit;
        for (k = 0; k < t->in[i].n_wit; k++) {
            p[o++] = (uint8_t)t->in[i].wit[k].len;
            memcpy(p + o, t->in[i].wit[k].b, t->in[i].wit[k].len);
            o += t->in[i].wit[k].len;
        }
    }
    w32(p, &o, t->locktime);
    return o;
}

/* The verdict on h's rung after edit(t) changed its parsed form. */
static gz_twv_verdict edited(const honest *h, const ttx *t)
{
    static uint8_t buf[1024];
    size_t n = tser(t, buf);
    return run_raw(h, buf, n, NULL);
}

static const honest *first_of(uint8_t cls, int rung)
{
    size_t i;
    for (i = 0; i < NH; i++)
        if (H[i].cls == cls && (rung < 0 || H[i].rung == rung)) return &H[i];
    return NULL;
}

/* ------------------------------------------------- 1. the honest rows */

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x71;
    gz_ch_sha256(pre, 32, h);
}

/* A channel whose host commitment n holds two payments each way, then n
 * revoked: the member's penalty file holds every target's ladders. */
static const sim_pf_t *revoked_state(void)
{
    uint8_t pre[4][32], hs[32];
    uint32_t i, best = 0;
    const sim_pf_t *pf = NULL;
    int k;
    if (!sim_init(&S, ctx, 1, 1) || !sim_open(&S)) return NULL;
    hash_of(pre[0], hs, 1);
    if (sim_call_add(&S, &S.host, 400000, hs, 700) != GZ_CHE_OK || sim_sync(&S) != 0) return NULL;
    if (sim_call_fulfill(&S, &S.member, 0, pre[0]) != GZ_CHE_OK || sim_sync(&S) != 0) return NULL;
    for (k = 0; k < 2; k++) {
        hash_of(pre[k], hs, 10 + k);
        if (sim_call_add(&S, &S.host, 60000 + 1000u * (uint32_t)k, hs, 720 + (uint32_t)k) != GZ_CHE_OK) return NULL;
        hash_of(pre[2 + k], hs, 20 + k);
        if (sim_call_add(&S, &S.member, 45000 + 1000u * (uint32_t)k, hs, 740 + (uint32_t)k) != GZ_CHE_OK) return NULL;
        if (sim_sync(&S) != 0) return NULL;
    }
    /* one more update: the commitment with four payments is revoked */
    if (sim_call_fulfill(&S, &S.member, 1, pre[0]) != GZ_CHE_OK || sim_sync(&S) != 0) return NULL;
    for (i = 0; i < S.member.n_pf; i++)
        if (S.member.pf[i].count > best) best = S.member.pf[i].count, pf = &S.member.pf[i];
    return pf;
}

static void add_penalties(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    const sim_pf_t *pf = revoked_state();
    gz_ch_state_t st;
    uint32_t nh = 0, i, x;
    CHECK(pf != NULL);
    if (!pf) return;
    st = pf->state;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK && memcmp(c.txid, pf->txid, 32) == 0);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 4);
    /* the ladder profile: to_local 4, then per payment 1 + 4 */
    CHECK(pf->count == 4 + 4 * 5);
    for (i = 0; i < pf->count && NH < MAX_HONEST; i++) {
        const gz_ch_penalty_signed_t *p = &pf->pen[i];
        const gz_ch_out_t *o = NULL;
        honest *h = &H[NH];
        uint32_t k = 0;
        while (k < i && pf->pen[i - k - 1].target == p->target && pf->pen[i - k - 1].htlc == p->htlc) k++;
        if (p->target == 2) {
            for (x = 0; x < nh; x++)
                if (memcmp(ht[x].txid, p->prev_txid, 32) == 0) o = &ht[x].tx.out[0];
        } else {
            CHECK(memcmp(p->prev_txid, c.txid, 32) == 0);
            if (p->prev_vout < c.tx.n_out) o = &c.tx.out[p->prev_vout];
        }
        CHECK(o != NULL && o->len == 34 && o->value == p->in_value);
        if (!o) continue;
        memset(h, 0, sizeof *h);
        h->cls = p->target;   /* targets 0, 1, 2 are classes 0, 1, 2 */
        memcpy(h->raw, p->raw, p->len);
        h->len = p->len;
        memcpy(h->prev_txid, p->prev_txid, 32);
        h->prev_vout = p->prev_vout;
        h->amount = o->value;
        memcpy(h->spk, o->script, 34);
        {
            ttx t;
            tparse(p->raw, p->len, &t);
            h->lock = t.in[0].seq == 0xFFFFFFFFu ? 0 : t.in[0].seq;
            CHECK(k == 0 ? t.in[0].seq == 0xFFFFFFFFu : h->lock > 0);
        }
        h->fee = p->fee;
        h->vsize = p->vsize;
        h->out_value = p->out_value;
        memcpy(h->txid, p->txid, 32);
        h->rung = (int)k;
        NH++;
    }
    sim_free(&S);
}

/* V-CH-15: every claim rung the reference signed, on its host commitment. */
static void add_claims(void)
{
    static vec_words_t o, s;
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    char last[16] = "";
    size_t l, m;
    for (l = 0; l < vec_n && NH < MAX_HONEST; l++) {
        honest *h = &H[NH];
        uint32_t i, j, vout;
        if (!vec_is(l, &o, 13, "claim", NULL)) continue;
        i = (uint32_t)strtoul(o.w[2], NULL, 10);
        j = (uint32_t)strtoul(o.w[3], NULL, 10);
        vout = (uint32_t)strtoul(o.w[5], NULL, 10);
        if (strcmp(last, o.w[1]) != 0) {
            snprintf(last, sizeof last, "%s", o.w[1]);
            CHECK(vec_case(o.w[1], "host", &st) && gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        }
        for (m = 0; m < vec_n; m++)
            if (vec_is(m, &s, 5, "claimsigned", o.w[1]) && strtoul(s.w[2], NULL, 10) == i &&
                strtoul(s.w[3], NULL, 10) == j)
                break;
        CHECK(m < vec_n && vout < c.tx.n_out);
        if (m == vec_n || vout >= c.tx.n_out) continue;
        memset(h, 0, sizeof *h);
        h->cls = GZ_TWV_CLAIM;
        h->len = vec_unhex(s.w[4], h->raw, sizeof h->raw);
        memcpy(h->prev_txid, c.txid, 32);
        h->prev_vout = vout;
        h->amount = c.tx.out[vout].value;
        CHECK(c.tx.out[vout].len == 34);
        memcpy(h->spk, c.tx.out[vout].script, 34);
        h->lock = (uint32_t)strtoul(o.w[6], NULL, 10);
        h->fee = strtoull(o.w[7], NULL, 10);
        h->vsize = strtoull(o.w[8], NULL, 10);
        h->out_value = h->amount - h->fee;
        CHECK(vec_unhex(o.w[10], h->txid, 32) == 32);
        {
            /* the vectors print txids in display order */
            uint8_t r[32];
            int b;
            for (b = 0; b < 32; b++) r[b] = h->txid[31 - b];
            memcpy(h->txid, r, 32);
        }
        h->rung = (int)j;
        NH++;
    }
}

static void honest_rows(void)
{
    size_t i;
    uint32_t at_max[GZ_TWV_N_CLASSES] = {0};
    add_penalties();
    add_claims();
    for (i = 0; i < NH; i++) {
        const honest *h = &H[i];
        gz_twv_input in;
        gz_twv_facts f;
        gz_twv_work w;
        gz_twv_verdict v;
        uint8_t wtxid[32];
        input_of(h, &in);
        v = run(&in, &f);
        (void)gz_twv_verify(ctx, &in, NULL, &w);
        /* Kills v18-sequence-final, v40-revoke-key-offset, v41-success-key-offset, v44-leaf-csv (the delay),
         * v47-ripemd-length, v48-branch-order, v49-tweak-parity, v61-sighash-index, v62-sighash-codesep,
         * v63-sighash-spk-length, v64-sighash-spend-type, v65-script-path-as-key. */
        CHECK(v == GZ_TWV_VALID);
        if (v != GZ_TWV_VALID) printf("  honest %u (class %u rung %d): %s\n", (unsigned)i, h->cls, h->rung, gz_twv_verdict_name(v));
        N_BY_CLASS[h->cls] += v == GZ_TWV_VALID;
        CHECK(f.cls == h->cls);
        /* Kills v69-path-fact. */
        CHECK(f.path == (h->cls == GZ_TWV_PEN_TO_LOCAL ? GZ_TWV_PATH_REVOKE_LEAF
                         : h->cls == GZ_TWV_CLAIM      ? GZ_TWV_PATH_OFFERED_SUCCESS
                                                       : GZ_TWV_PATH_KEY));
        /* the delay read from the bytes is the builder's lock; the leaf's CSV its template's */
        CHECK(f.delay == h->lock);   /* Kills v19-delay-fact. */
        CHECK(f.leaf_csv == (h->cls == GZ_TWV_CLAIM ? 1u : 0u));   /* Kills v44-leaf-csv. */
        CHECK(f.lock_time == 0 && f.abs_final == 1);   /* Kills v21-abs-final. */
        /* amounts: the builder's fee and output, computed here from the node's amount */
        CHECK(f.in_amount == h->amount && f.fee == h->fee && f.out_total == h->out_value);   /* Kills v52-fee. */
        CHECK(f.vsize == h->vsize && f.vsize == (f.weight + 3) / 4);   /* Kills v34-weight-scale, v35-weight-marker. */
        CHECK(f.feerate == h->fee * 1000u / h->vsize);   /* Kills v53-feerate. */
        CHECK(f.below_floor == 0);
        CHECK(f.weight <= gz_twv_class_max_weight(h->cls) && h->len <= gz_twv_class_max_bytes(h->cls));
        at_max[h->cls] += f.weight == gz_twv_class_max_weight(h->cls) && h->len == gz_twv_class_max_bytes(h->cls);
        /* the ids against the builder's txid and an independent double SHA-256 */
        CHECK(memcmp(f.txid, h->txid, 32) == 0);   /* Kills v66-txid-locktime. */
        dsha(h->raw, h->len, wtxid);
        CHECK(memcmp(f.wtxid, wtxid, 32) == 0);   /* Kills v67-wtxid. */
        /* a key-path or script-path leaf hash only where a leaf is */
        {
            static const uint8_t zero[32];
            CHECK((memcmp(f.leaf_hash, zero, 32) == 0) == (f.path == GZ_TWV_PATH_KEY));
            if (f.path != GZ_TWV_PATH_KEY) {
                /* the leaf hash against the channel's own BIP 341 code, from the witness's leaf */
                ttx t;
                uint8_t lh[32];
                tparse(h->raw, h->len, &t);
                gz_ch_tapleaf(t.in[0].wit[t.in[0].n_wit - 2].b, t.in[0].wit[t.in[0].n_wit - 2].len, lh);
                CHECK(memcmp(f.leaf_hash, lh, 32) == 0);   /* Kills v68-leaf-hash-fact. */
            }
        }
        /* the exact work of a valid rung of each class (constant: the template fixes it) */
        CHECK(w.ec == (f.path == GZ_TWV_PATH_KEY ? 2u : 4u));
        CHECK(w.hash_calls == (f.path == GZ_TWV_PATH_KEY ? 11u : f.path == GZ_TWV_PATH_REVOKE_LEAF ? 17u : 19u));
        /* the relay floor: the same rung under a floor above its rate is valid, below the floor, with the same facts */
        {
            gz_twv_facts g;
            in.relay_floor = f.feerate + 1000u;
            CHECK(run(&in, &g) == GZ_TWV_VALID_BELOW_FLOOR);   /* Kills v59-below-verdict. */
            CHECK(g.below_floor == 1);   /* Kills v70-below-fact. */
            g.below_floor = 0;
            CHECK(memcmp(&f, &g, sizeof f) == 0);
            in.relay_floor = 0;
        }
    }
    printf("honest rows: %u to_local, %u payment, %u second stage, %u claim rungs valid\n",
           (unsigned)N_BY_CLASS[0], (unsigned)N_BY_CLASS[1], (unsigned)N_BY_CLASS[2], (unsigned)N_BY_CLASS[3]);
    CHECK(N_BY_CLASS[0] == 4 && N_BY_CLASS[1] == 4 && N_BY_CLASS[2] == 16);
    CHECK(N_BY_CLASS[3] > 14 * 10);
    /* the sim pays a 34-byte P2TR payout: every rung is at its class's ceiling */
    CHECK(at_max[0] == 4 && at_max[1] == 4 && at_max[2] == 16);
    printf("at the class ceiling: %u claim rungs (a 34-byte payout)\n", at_max[3]);
    CHECK(at_max[3] >= 1);
}

/* ------------------------------------------------- 2. the refusals */

static void refusals_call(void)
{
    const honest *h = first_of(GZ_TWV_PEN_PAYMENT, 0);
    gz_twv_input in;
    gz_twv_facts f;
    uint8_t spk[34];
    int c;
    CHECK(h != NULL);
    if (!h) return;
    input_of(h, &in);
    CHECK(gz_twv_verify(NULL, &in, NULL, NULL) == GZ_TWV_R_ARG);   /* Kills v01-arg-no-ctx. */
    CHECK(gz_twv_verify(ctx, NULL, NULL, NULL) == GZ_TWV_R_ARG);
    in.rung = NULL;
    CHECK(run(&in, NULL) == GZ_TWV_R_ARG);
    input_of(h, &in);
    in.prev_spk = NULL;
    CHECK(run(&in, NULL) == GZ_TWV_R_ARG);   /* Kills v02-arg-spk-null. */
    /* an unknown class; a reserved one (rows 5, 15, 20): never verified */
    for (c = 0; c < 256; c++) {
        input_of(h, &in);
        in.cls = (uint8_t)c;
        if (c >= GZ_TWV_N_CLASSES) CHECK(run(&in, NULL) == GZ_TWV_R_CLASS_UNKNOWN);   /* Kills v03-class-unknown-edge. */
        else if (c >= GZ_TWV_PAYOUT) CHECK(run(&in, &f) == GZ_TWV_R_CLASS_UNSUPPORTED && f.cls == c);   /* Kills v04-reserved-verified. */
    }
    CHECK(gz_twv_class_max_weight(GZ_TWV_PAYOUT) == 0 && gz_twv_class_max_weight(GZ_TWV_N_CLASSES) == 0);
    CHECK(gz_twv_class_max_bytes(GZ_TWV_LATE) == 0 && gz_twv_class_max_bytes(200) == 0);
    /* the node's outpoint: not a 34-byte P2TR, or a amount above 21e6 BTC */
    input_of(h, &in);
    memcpy(spk, h->spk, 34);
    spk[0] = 0x00;   /* P2WSH */
    in.prev_spk = spk;
    CHECK(run(&in, NULL) == GZ_TWV_R_PREVOUT);   /* Kills v06-prevout-not-v1. */
    spk[0] = 0x51;
    spk[1] = 0x21;
    CHECK(run(&in, NULL) == GZ_TWV_R_PREVOUT);   /* Kills v07-prevout-push. */
    input_of(h, &in);
    in.prev_spk_len = 33;
    CHECK(run(&in, NULL) == GZ_TWV_R_PREVOUT);
    {
        uint8_t spk35[35];
        memcpy(spk35, h->spk, 34);
        spk35[34] = 0;
        in.prev_spk = spk35;
        in.prev_spk_len = 35;
        CHECK(run(&in, NULL) == GZ_TWV_R_PREVOUT);   /* Kills v05-prevout-len. */
    }
    input_of(h, &in);
    in.prev_amount = GZ_TWV_MAX_MONEY + 1;
    CHECK(run(&in, NULL) == GZ_TWV_R_PREVOUT);   /* Kills v08b-prevout-money-off. */
    in.prev_amount = GZ_TWV_MAX_MONEY;   /* the bound itself is an amount: the signature then fails (it commits to it) */
    CHECK(run(&in, NULL) == GZ_TWV_R_SIGNATURE);   /* Kills v08-prevout-money. */
    CHECK(strcmp(gz_twv_verdict_name(GZ_TWV_VALID), "valid") == 0 &&
          strcmp(gz_twv_verdict_name(GZ_TWV_R_SIGNATURE), "r_signature") == 0 &&
          strcmp(gz_twv_verdict_name(GZ_TWV_N_VERDICTS), "?") == 0 && strcmp(gz_twv_verdict_name(-1), "?") == 0);
}

static void refusals_structure(void)
{
    static uint8_t big[100000];
    const honest *h = first_of(GZ_TWV_PEN_SECOND, 1), *tl = first_of(GZ_TWV_PEN_TO_LOCAL, 0);
    gz_twv_input in;
    ttx t, t0, tw;
    size_t n;
    CHECK(h && tl);
    if (!h || !tl) return;
    tparse(h->raw, h->len, &t0);
    /* the honest key-path rung is at its class's ceiling (a 34-byte payout): edits that lengthen it start from tw,
     * the same rung paying a 22-byte P2WPKH (12 bytes of room; its signature no longer holds, which only the last
     * stage sees) */
    tw = t0;
    tw.out[0].spk[0] = 0x00;
    tw.out[0].spk[1] = 0x14;
    tw.out[0].spk_len = 22;
    CHECK(edited(h, &tw) == GZ_TWV_R_SIGNATURE);
    /* sizes: below the least transaction, above the class's ceiling, huge */
    CHECK(run_raw(h, h->raw, GZ_TWV_MIN_RUNG - 1, NULL) == GZ_TWV_R_SIZE);   /* Kills v09-size-min. */
    CHECK(run_raw(h, h->raw, 0, NULL) == GZ_TWV_R_SIZE);
    memcpy(big, h->raw, h->len);
    CHECK(run_raw(h, big, gz_twv_class_max_bytes(h->cls) + 1, NULL) == GZ_TWV_R_SIZE);   /* Kills v10-size-max. */
    {
        /* each class's ceiling: its honest rung at the ceiling, one byte more */
        uint8_t c;
        for (c = 0; c <= GZ_TWV_CLAIM; c++) {
            size_t i;
            for (i = 0; i < NH; i++)
                if (H[i].cls == c && H[i].len == gz_twv_class_max_bytes(c)) {
                    memcpy(big, H[i].raw, H[i].len);
                    big[H[i].len] = 0;
                    CHECK(run_raw(&H[i], big, H[i].len + 1, NULL) == GZ_TWV_R_SIZE);   /* Kills v10b-class-bytes, v10c-claim-bytes. */
                    break;
                }
            CHECK(i < NH);
        }
    }
    CHECK(run_raw(h, big, sizeof big, NULL) == GZ_TWV_R_SIZE);
    /* truncated, one byte short: parsed and refused */
    CHECK(run_raw(h, h->raw, h->len - 1, NULL) == GZ_TWV_R_PARSE);
    /* version */
    t = t0;
    t.version = 2;
    CHECK(edited(h, &t) == GZ_TWV_R_VERSION);   /* Kills v11-version. */
    t.version = 4;
    CHECK(edited(h, &t) == GZ_TWV_R_VERSION);
    /* the segwit flag: only 0x01 */
    memcpy(big, h->raw, h->len);
    big[5] = 0x02;
    CHECK(run_raw(h, big, h->len, NULL) == GZ_TWV_R_PARSE);   /* Kills v30-parse-flag. */
    /* an extra input (no class takes an anchor or fee input), an extra output: refused for the shape, before
     * anything is hashed (the to_local's room, its leaf and control block cut short to fit) */
    {
        ttx u, u0;
        gz_twv_work w;
        static uint8_t buf[1024];
        tparse(tl->raw, tl->len, &u0);
        u0.in[0].wit[1].len = 1;
        u0.in[0].wit[2].len = 1;
        input_of(tl, &in);
        in.rung = buf;
        u = u0;
        u.n_in = 2;
        u.in[1] = u.in[0];
        u.in[1].vout ^= 1;
        u.in[1].n_wit = 1;
        u.in[1].wit[0].len = 1;
        in.rung_len = tser(&u, buf);
        CHECK(in.rung_len <= gz_twv_class_max_bytes(tl->cls));
        CHECK(run(&in, NULL) == GZ_TWV_R_SHAPE);   /* Kills v12-shape-inputs. */
        CHECK(gz_twv_verify(ctx, &in, NULL, &w) == GZ_TWV_R_SHAPE && w.hash_calls == 0 && w.ec == 0);
        u.n_in = 3;   /* more inputs than any class: refused while parsing */
        u.in[2] = u.in[1];
        in.rung_len = tser(&u, buf);
        CHECK(in.rung_len <= gz_twv_class_max_bytes(tl->cls));
        CHECK(run(&in, NULL) == GZ_TWV_R_SHAPE);
        u = u0;
        u.n_out = 2;
        u.out[1] = u.out[0];
        in.rung_len = tser(&u, buf);
        CHECK(run(&in, NULL) == GZ_TWV_R_SHAPE);   /* Kills v13-shape-outputs. */
        u.n_out = 3;
        u.out[2] = u.out[1];
        in.rung_len = tser(&u, buf);
        CHECK(in.rung_len <= gz_twv_class_max_bytes(tl->cls));
        CHECK(run(&in, NULL) == GZ_TWV_R_SHAPE);
    }
    /* the wrong outpoint: another txid (another channel, another network's chain), another vout */
    t = t0;
    t.in[0].txid[7] ^= 1;
    CHECK(edited(h, &t) == GZ_TWV_R_OUTPOINT);
    t = t0;
    t.in[0].txid[31] ^= 1;
    CHECK(edited(h, &t) == GZ_TWV_R_OUTPOINT);   /* Kills v14-outpoint-txid. */
    t = t0;
    t.in[0].vout += 1;
    CHECK(edited(h, &t) == GZ_TWV_R_OUTPOINT);   /* Kills v15-outpoint-vout. */
    input_of(h, &in);
    in.prev_vout ^= 1;
    CHECK(run(&in, NULL) == GZ_TWV_R_OUTPOINT);
    /* a scriptSig */
    t = tw;
    t.in[0].ss_len = 1;
    t.in[0].ss[0] = 0x51;
    CHECK(edited(h, &t) == GZ_TWV_R_SCRIPTSIG);   /* Kills v16-scriptsig. */
    /* nSequence: a time-based lock, the disable flag with a value, the type flag, above 16 bits */
    {
        static const uint32_t bad[] = {0x00400005u, 0x80000005u, 0xFFFFFFFEu, 0xFFFFFFFDu, 0x00010000u, 0x7FFFFFFFu};
        size_t b;
        for (b = 0; b < sizeof bad / sizeof bad[0]; b++) {
            t = t0;
            t.in[0].seq = bad[b];
            CHECK(edited(h, &t) == GZ_TWV_R_SEQUENCE);   /* Kills v17-sequence-bits (0x00010000). */
        }
        /* the edges a class may carry: 0xFFFF and 0 pass stage 1 (the signature then fails) */
        t = t0;
        t.in[0].seq = 0xFFFFu;
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
        t.in[0].seq = 0;
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    }
    /* lock time */
    t = t0;
    t.locktime = 1;
    CHECK(edited(h, &t) == GZ_TWV_R_LOCKTIME);   /* Kills v20-locktime. */
    t.locktime = 500000001u;
    CHECK(edited(h, &t) == GZ_TWV_R_LOCKTIME);
    /* output scripts: OP_RETURN, a bare OP_TRUE, a witness v2 program, a 33-byte P2TR-like, each standard one passes */
    {
        static const uint8_t opret[5] = {0x6a, 0x03, 0, 0, 0};
        t = t0;
        memcpy(t.out[0].spk, opret, 5);
        t.out[0].spk_len = 5;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);   /* Kills v22-output-script. */
        t.out[0].spk[0] = 0x51;
        t.out[0].spk_len = 1;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t = t0;
        t.out[0].spk[0] = 0x52;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t = t0;
        t.out[0].spk_len = 33;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t = t0;
        t.out[0].spk[1] = 0x14;   /* P2TR's prefix with a 20-byte push */
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t = t0;
        t.out[0].spk[0] = 0x00;
        t.out[0].spk[1] = 0x21;   /* a 34-byte v0 script that is no P2WSH */
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);   /* Kills v27-p2wsh-push. */
        t = t0;
        t.out[0].spk[0] = 0x00;   /* P2WSH: standard, so only the signature refuses it */
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
        t.out[0].spk[1] = 0x14;
        t.out[0].spk_len = 22;   /* P2WPKH */
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
        t.out[0].spk[0] = 0xa9;
        t.out[0].spk[22] = 0x87;
        t.out[0].spk_len = 23;   /* P2SH */
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
        t.out[0].spk[22] = 0x88;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);   /* Kills v26-p2sh-end. */
        t.out[0].spk[0] = 0x76;
        t.out[0].spk[1] = 0xa9;
        t.out[0].spk[2] = 0x14;
        t.out[0].spk[23] = 0x88;
        t.out[0].spk[24] = 0xac;
        t.out[0].spk_len = 25;   /* P2PKH */
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
        t.out[0].spk[24] = 0xad;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);   /* Kills v25-p2pkh-end. */
        t.out[0].spk[24] = 0xac;
        t.out[0].spk[23] = 0x87;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t.out[0].spk[23] = 0x88;
        t.out[0].spk[2] = 0x15;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t.out[0].spk[2] = 0x14;
        t.out[0].spk[1] = 0xaa;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t = t0;
        t.out[0].spk[0] = 0xa9;
        t.out[0].spk[1] = 0x15;
        t.out[0].spk[22] = 0x87;
        t.out[0].spk_len = 23;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
        t.out[0].spk[0] = 0x00;
        t.out[0].spk[1] = 0x15;
        t.out[0].spk_len = 22;
        CHECK(edited(h, &t) == GZ_TWV_R_OUTPUT_SCRIPT);
    }
    /* the witness: a 65-byte signature (SIGHASH_ALL: another sighash), two items, an annex, none */
    t = tw;
    t.in[0].wit[0].len = 65;
    t.in[0].wit[0].b[64] = 0x01;
    CHECK(edited(h, &t) == GZ_TWV_R_WITNESS);   /* Kills v29-witness-lengths. */
    t = t0;
    t.in[0].wit[0].len = 63;
    CHECK(edited(h, &t) == GZ_TWV_R_WITNESS);
    t = tw;
    t.in[0].n_wit = 2;
    t.in[0].wit[1].len = 1;
    t.in[0].wit[1].b[0] = 0x50;   /* an annex */
    CHECK(edited(h, &t) == GZ_TWV_R_WITNESS);   /* Kills v28-witness-count. */
    t = t0;
    t.in[0].n_wit = 5;   /* more items than any class: refused while parsing */
    {
        size_t k;
        for (k = 0; k < 5; k++) t.in[0].wit[k].len = 1;
    }
    CHECK(edited(h, &t) == GZ_TWV_R_WITNESS);
    /* no witness at all: the legacy serialization */
    {
        uint8_t buf[200];
        size_t o = 0;
        memcpy(buf, h->raw, 4);
        o = 4;
        memcpy(buf + o, h->raw + 6, 1 + 41 + 1 + 43);   /* inputs and outputs (a 34-byte payout) */
        o += 86;
        memcpy(buf + o, h->raw + h->len - 4, 4);
        o += 4;
        CHECK(run_raw(h, buf, o, NULL) == GZ_TWV_R_WITNESS);
        buf[4] = 0;   /* no input: then 0x00 is read as a marker with a bad flag */
        CHECK(run_raw(h, buf, o, NULL) == GZ_TWV_R_PARSE);
    }
    /* a segwit form whose witnesses are all empty is not canonical */
    t = t0;
    t.in[0].n_wit = 0;
    CHECK(edited(h, &t) == GZ_TWV_R_PARSE);   /* Kills v33-parse-empty-witness. */
    /* a trailing byte inside the size bound */
    {
        uint8_t buf[200];
        ttx u = t0;
        u.out[0].spk_len = 22;
        u.out[0].spk[0] = 0x00;
        u.out[0].spk[1] = 0x14;
        n = tser(&u, buf);
        CHECK(run_raw(h, buf, n, NULL) == GZ_TWV_R_SIGNATURE);
        buf[n] = 0;
        CHECK(run_raw(h, buf, n + 1, NULL) == GZ_TWV_R_PARSE);   /* Kills v32-parse-trailing. */
    }
    /* a non-minimal count: the output count 1 written as 0xfd 0x01 0x00 */
    {
        uint8_t buf[200];
        size_t at = 6 + 1 + 41;   /* after version, marker, flag, the input count and the input */
        memcpy(buf, h->raw, at);
        buf[at] = 0xfd;
        buf[at + 1] = 0x01;
        buf[at + 2] = 0x00;
        memcpy(buf + at + 3, h->raw + at + 1, h->len - at - 1);
        CHECK(run_raw(h, buf, h->len + 2, NULL) == GZ_TWV_R_SIZE);   /* at its ceiling already */
        CHECK(run_raw(tl, buf, h->len + 2, NULL) == GZ_TWV_R_PARSE);   /* in a larger class's room. Kills v31-parse-minimal. */
    }
}

/* A key-path rung of the given class's room: the right outpoint, any witness. */
static void refusals_path(void)
{
    const honest *tl = first_of(GZ_TWV_PEN_TO_LOCAL, 1), *cl = first_of(GZ_TWV_CLAIM, 3);
    const honest *kp = first_of(GZ_TWV_PEN_PAYMENT, 0);
    ttx t0, t, c0;
    gz_twv_facts f;
    CHECK(tl && cl && kp);
    if (!tl || !cl || !kp) return;
    tparse(tl->raw, tl->len, &t0);
    tparse(cl->raw, cl->len, &c0);
    /* a rung filed under another class: the class decides the shape */
    {
        honest x = *tl;
        x.cls = GZ_TWV_PEN_PAYMENT;
        CHECK(run_raw(&x, x.raw, x.len, NULL) == GZ_TWV_R_SIZE);   /* a script-path witness is longer than a key path's room */
        x.cls = GZ_TWV_CLAIM;
        CHECK(run_raw(&x, x.raw, x.len, NULL) == GZ_TWV_R_WITNESS);
        x = *cl;
        x.cls = GZ_TWV_PEN_TO_LOCAL;
        CHECK(run_raw(&x, x.raw, x.len, NULL) == GZ_TWV_R_SIZE);
        x = *kp;
        x.cls = GZ_TWV_PEN_TO_LOCAL;
        CHECK(run_raw(&x, x.raw, x.len, NULL) == GZ_TWV_R_WITNESS);
        x.cls = GZ_TWV_CLAIM;
        CHECK(run_raw(&x, x.raw, x.len, NULL) == GZ_TWV_R_WITNESS);
    }
    /* the wrong leaf: the host's delay leaf on the to_local (<key> CHECKSIGVERIFY <144> CSV, padded to the
     * revoke leaf's length), every byte of the revoke template */
    {
        static const size_t at[] = {0, 33, 34, 67};
        size_t k;
        t = t0;
        t.in[0].wit[1].b[33] = 0xad;   /* OP_CHECKSIGVERIFY where OP_DROP stands */
        CHECK(edited(tl, &t) == GZ_TWV_R_LEAF);   /* Kills v36-leaf-revoke-drop. */
        for (k = 0; k < sizeof at / sizeof at[0]; k++) {
            t = t0;
            t.in[0].wit[1].b[at[k]] ^= 0x01;
            CHECK(edited(tl, &t) == GZ_TWV_R_LEAF);   /* Kills v37-leaf-revoke-end (67). */
        }
        /* the delayed key the leaf drops is not checked here, but it is committed: the commitment fails */
        t = t0;
        t.in[0].wit[1].b[5] ^= 0x01;
        CHECK(edited(tl, &t) == GZ_TWV_R_COMMITMENT);
        /* a forged revocation key in a well-formed leaf: the commitment fails before any signature */
        t = t0;
        t.in[0].wit[1].b[40] ^= 0x01;
        CHECK(edited(tl, &t) == GZ_TWV_R_COMMITMENT);
    }
    {
        static const size_t at[] = {0, 1, 2, 3, 4, 5, 26, 27, 60, 61, 62};
        size_t k;
        for (k = 0; k < sizeof at / sizeof at[0]; k++) {
            t = c0;
            t.in[0].wit[2].b[at[k]] ^= 0x01;
            CHECK(edited(cl, &t) == GZ_TWV_R_LEAF);   /* Kills v38-leaf-success-head (5), v39-leaf-success-tail (62). */
        }
    }
    /* the control block: leaf version, NUMS, sibling, parity */
    t = t0;
    t.in[0].wit[2].b[0] = 0xc2;
    CHECK(edited(tl, &t) == GZ_TWV_R_CONTROL);   /* Kills v42-leaf-version. */
    t = t0;
    t.in[0].wit[2].b[0] ^= 0x01;   /* the parity: still leaf version 0xc0 */
    CHECK(edited(tl, &t) == GZ_TWV_R_COMMITMENT);   /* Kills v49-tweak-parity. */
    t = t0;
    t.in[0].wit[2].b[5] ^= 0x01;   /* not NUMS: someone could hold the key path */
    CHECK(edited(tl, &t) == GZ_TWV_R_CONTROL);
    {
        /* Not NUMS but a point on the curve, so the refusal is the NUMS rule's,
           not the parse's (most one-bit changes leave the curve). */
        int found = 0;
        size_t bit;
        for (bit = 8; bit < 256 && !found; bit++) {
            secp256k1_xonly_pubkey p;
            t = t0;
            t.in[0].wit[2].b[1 + bit / 8] ^= (uint8_t)(1u << (bit % 8));
            if (!secp256k1_xonly_pubkey_parse(ctx, &p, t.in[0].wit[2].b + 1)) continue;
            found = 1;
            CHECK(edited(tl, &t) == GZ_TWV_R_CONTROL);   /* Kills v43-nums. */
        }
        CHECK(found);
    }
    t = t0;
    t.in[0].wit[2].b[40] ^= 0x01;  /* the sibling: a forged path (no signature covers it) */
    CHECK(edited(tl, &t) == GZ_TWV_R_COMMITMENT);   /* Kills v50-commitment-off. */
    t = c0;
    t.in[0].wit[3].b[64] ^= 0x01;
    CHECK(edited(cl, &t) == GZ_TWV_R_COMMITMENT);
    t = c0;
    t.in[0].wit[3].b[0] = 0xc4;
    CHECK(edited(cl, &t) == GZ_TWV_R_CONTROL);
    t = c0;
    memset(t.in[0].wit[3].b + 1, 0xff, 32);   /* an internal key above the field size: no point */
    CHECK(edited(cl, &t) == GZ_TWV_R_CONTROL);
    t = c0;
    t.in[0].wit[3].b[3] ^= 0x01;   /* another internal key */
    CHECK(edited(cl, &t) == GZ_TWV_R_COMMITMENT || edited(cl, &t) == GZ_TWV_R_CONTROL);
    /* the delay: the uploader cannot state it; the bytes are read. A claim through the CSV-1 leaf at nSequence 0,
     * or with the lock disabled, is refused before any signature; the facts show what the bytes say */
    t = c0;
    t.in[0].seq = 0;
    CHECK(edited(cl, &t) == GZ_TWV_R_DELAY);   /* Kills v45-delay. */
    t.in[0].seq = 0xFFFFFFFFu;
    CHECK(edited(cl, &t) == GZ_TWV_R_DELAY);
    t.in[0].seq = 1;   /* at the leaf's CSV: passes the path, the signature (over rung 3's nSequence) fails */
    CHECK(edited(cl, &t) == GZ_TWV_R_SIGNATURE);
    CHECK(run_raw(tl, tl->raw, tl->len, &f) == GZ_TWV_VALID && f.delay == tl->lock && tl->lock > 0);
    /* the hash lock: another secret */
    t = c0;
    t.in[0].wit[1].b[9] ^= 0x01;
    CHECK(edited(cl, &t) == GZ_TWV_R_HASHLOCK);   /* Kills v46-hashlock (the signature does not cover the secret). */
    /* another channel's rung for this outpoint: the input rewritten to name it; the leaf commits to another key */
    {
        const honest *other = NULL;
        size_t i;
        for (i = 0; i < NH; i++)
            if (H[i].cls == GZ_TWV_CLAIM && memcmp(H[i].spk, cl->spk, 34) != 0) other = &H[i];
        CHECK(other != NULL);
        if (other) {
            ttx u;
            tparse(other->raw, other->len, &u);
            memcpy(u.in[0].txid, cl->prev_txid, 32);
            u.in[0].vout = cl->prev_vout;
            CHECK(edited(cl, &u) == GZ_TWV_R_COMMITMENT);
            CHECK(run_raw(cl, other->raw, other->len, NULL) == GZ_TWV_R_OUTPOINT);
        }
        for (i = 0; i < NH; i++)
            if (H[i].cls == GZ_TWV_PEN_SECOND && memcmp(H[i].spk, kp->spk, 34) != 0) {
                ttx u;
                tparse(H[i].raw, H[i].len, &u);
                memcpy(u.in[0].txid, kp->prev_txid, 32);
                u.in[0].vout = kp->prev_vout;
                CHECK(edited(kp, &u) == GZ_TWV_R_SIGNATURE);   /* the key path: only the signature can tell */
                break;
            }
    }
}

static void refusals_amounts_sigs(void)
{
    const honest *h = first_of(GZ_TWV_PEN_SECOND, 2), *h3 = first_of(GZ_TWV_PEN_SECOND, 3);
    const honest *tl = first_of(GZ_TWV_PEN_TO_LOCAL, 0);
    gz_twv_input in;
    gz_twv_facts f;
    ttx t, t0;
    CHECK(h && h3 && tl);
    if (!h || !h3 || !tl) return;
    tparse(h->raw, h->len, &t0);
    /* outputs above the input: the node reports less than the rung pays out */
    input_of(h, &in);
    in.prev_amount = h->out_value - 1;
    CHECK(run(&in, &f) == GZ_TWV_R_AMOUNT && f.out_total == h->out_value && f.fee == 0);   /* Kills v51-amount-total. */
    in.prev_amount = h->out_value;   /* a zero fee is an amount, below any floor; the signature then fails */
    CHECK(run(&in, NULL) == GZ_TWV_R_SIGNATURE);
    /* an output above 21e6 BTC, and the largest value a field holds */
    t = t0;
    t.out[0].value = GZ_TWV_MAX_MONEY + 1;
    CHECK(edited(h, &t) == GZ_TWV_R_AMOUNT);
    t.out[0].value = UINT64_MAX;
    CHECK(edited(h, &t) == GZ_TWV_R_AMOUNT);
    t.out[0].value = h->amount + 1;
    CHECK(edited(h, &t) == GZ_TWV_R_AMOUNT);
    t.out[0].value = h->amount;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    /* dust: below 330 at a P2TR, 294 at a P2WPKH; at the threshold it passes to the signature */
    t = t0;
    t.out[0].value = 329;
    CHECK(edited(h, &t) == GZ_TWV_R_DUST);   /* Kills v23-p2tr-dust. */
    t.out[0].value = 330;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);   /* Kills v54-dust-edge. */
    t.out[0].spk[0] = 0x00;
    t.out[0].spk[1] = 0x14;
    t.out[0].spk_len = 22;
    t.out[0].value = 293;
    CHECK(edited(h, &t) == GZ_TWV_R_DUST);   /* Kills v24-p2wpkh-dust. */
    t.out[0].value = 294;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    t.out[0].spk[0] = 0xa9;
    t.out[0].spk[1] = 0x14;
    t.out[0].spk[22] = 0x87;
    t.out[0].spk_len = 23;
    t.out[0].value = 539;
    CHECK(edited(h, &t) == GZ_TWV_R_DUST);
    t.out[0].value = 540;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    t.out[0].spk[0] = 0x76;
    t.out[0].spk[1] = 0xa9;
    t.out[0].spk[2] = 0x14;
    t.out[0].spk[23] = 0x88;
    t.out[0].spk[24] = 0xac;
    t.out[0].spk_len = 25;
    t.out[0].value = 545;
    CHECK(edited(h, &t) == GZ_TWV_R_DUST);
    t.out[0].value = 546;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    t = t0;
    t.out[0].spk[0] = 0x00;   /* P2WSH */
    t.out[0].value = 329;
    CHECK(edited(h, &t) == GZ_TWV_R_DUST);
    /* the relay floor at its edge: fee = ceil(floor x vsize / 1000) is at the floor, one sat less below it */
    input_of(h, &in);
    in.relay_floor = h->fee * 1000u / h->vsize;
    while ((in.relay_floor * h->vsize + 999u) / 1000u <= h->fee) in.relay_floor++;
    CHECK(run(&in, NULL) == GZ_TWV_VALID_BELOW_FLOOR);
    in.relay_floor--;
    CHECK(run(&in, NULL) == GZ_TWV_VALID);   /* Kills v57-floor-edge. */
    {
        /* the default floor (0.1 sat/vB) on a fee the node's amount sets: below_floor is decided in stage 3, so it
         * shows on a rung whose signature then fails (the amount is under the signature) */
        uint64_t need = (GZ_TWV_RELAY_FLOOR * h->vsize + 999u) / 1000u;
        in.relay_floor = 0;
        in.prev_amount = h->out_value + need;
        CHECK(run(&in, &f) == GZ_TWV_R_SIGNATURE && f.below_floor == 0 && f.fee == need);
        in.prev_amount = h->out_value + need - 1;
        CHECK(run(&in, &f) == GZ_TWV_R_SIGNATURE && f.below_floor == 1);   /* Kills v55-floor-default, v56-floor-round. */
        CHECK(GZ_TWV_RELAY_FLOOR * h->vsize % 1000u != 0);   /* the rounding is seen at this size */
        input_of(h, &in);
    }
    in.relay_floor = UINT64_MAX;
    CHECK(run(&in, NULL) == GZ_TWV_VALID_BELOW_FLOOR);   /* Kills v58-floor-overflow. */
    in.relay_floor = 0;   /* the default, 0.1 sat/vB */
    CHECK(run(&in, NULL) == GZ_TWV_VALID && GZ_TWV_RELAY_FLOOR == 100u);
    in.relay_floor = 1;
    CHECK(run(&in, NULL) == GZ_TWV_VALID);
    /* a bad signature: each half */
    t = t0;
    t.in[0].wit[0].b[3] ^= 0x01;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);   /* Kills v60-sig-ignored. */
    t = t0;
    t.in[0].wit[0].b[40] ^= 0x01;
    CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    /* a signature for another sighash: rung 3's on rung 2 (same outpoint, its own nSequence and output) */
    {
        ttx u;
        tparse(h3->raw, h3->len, &u);
        t = t0;
        t.in[0].wit[0] = u.in[0].wit[0];
        CHECK(edited(h, &t) == GZ_TWV_R_SIGNATURE);
    }
    /* the node reports another amount: the signature commits to it */
    input_of(h, &in);
    in.prev_amount = h->amount + 1;
    CHECK(run(&in, NULL) == GZ_TWV_R_SIGNATURE);
    input_of(h, &in);
    {
        uint8_t spk[34];
        memcpy(spk, h->spk, 34);
        spk[20] ^= 1;
        in.prev_spk = spk;
        CHECK(run(&in, NULL) == GZ_TWV_R_SIGNATURE);
        memset(spk + 2, 0xff, 32);   /* an output key that is no point */
        CHECK(run(&in, NULL) == GZ_TWV_R_SIGNATURE);
    }
    /* script path: the signature is checked against the leaf's key; a bad one */
    {
        ttx u;
        tparse(tl->raw, tl->len, &u);
        u.in[0].wit[0].b[1] ^= 0x01;
        CHECK(edited(tl, &u) == GZ_TWV_R_SIGNATURE);
    }
}

/* ------------------------------------------------- 3. properties */

static int same_facts(const gz_twv_facts *a, const gz_twv_facts *b)
{
    return a->cls == b->cls && a->path == b->path && memcmp(a->leaf_hash, b->leaf_hash, 32) == 0 &&
           a->delay == b->delay && a->leaf_csv == b->leaf_csv && a->lock_time == b->lock_time &&
           a->abs_final == b->abs_final && a->sequence == b->sequence && a->weight == b->weight &&
           a->in_amount == b->in_amount && a->out_total == b->out_total && a->fee == b->fee &&
           a->feerate == b->feerate && a->below_floor == b->below_floor && memcmp(a->txid, b->txid, 32) == 0 &&
           memcmp(a->wtxid, b->wtxid, 32) == 0;
}

static void single_bytes(void)
{
    static const uint8_t X[] = {0x01, 0x02, 0x10, 0x80, 0xff};
    size_t i, p, x, calls = 0, kept = 0, refused[GZ_TWV_N_VERDICTS] = {0};
    for (i = 0; i < NH; i++) {
        const honest *h = &H[i];
        gz_twv_facts f0, f;
        uint8_t buf[400];
        /* every rung of the penalties, and every fifth claim rung */
        if (h->cls == GZ_TWV_CLAIM && i % 5) continue;
        CHECK(run_raw(h, h->raw, h->len, &f0) == GZ_TWV_VALID);
        for (p = 0; p < h->len; p++)
            for (x = 0; x < sizeof X; x++) {
                gz_twv_verdict v;
                memcpy(buf, h->raw, h->len);
                buf[p] ^= X[x];
                v = run_raw(h, buf, h->len, &f);
                calls++;
                if (v == GZ_TWV_VALID || v == GZ_TWV_VALID_BELOW_FLOOR) {
                    kept++;
                    /* still the same outpoint, class and facts: only a byte no fact depends on */
                    CHECK(same_facts(&f, &f0));
                } else {
                    refused[v]++;
                }
            }
        /* every prefix, and one extra byte of each value at the end */
        for (p = 0; p < h->len; p++) {
            gz_twv_verdict v = run_raw(h, h->raw, p, NULL);
            CHECK(v == GZ_TWV_R_SIZE || v == GZ_TWV_R_PARSE);
        }
        memcpy(buf, h->raw, h->len);
        for (x = 0; x < 256; x += 51) {
            gz_twv_verdict v;
            buf[h->len] = (uint8_t)x;
            v = run_raw(h, buf, h->len + 1, NULL);
            CHECK(v == GZ_TWV_R_SIZE || v == GZ_TWV_R_PARSE);
        }
    }
    printf("single-byte changes: %u calls, %u kept every fact, refusals:", (unsigned)calls, (unsigned)kept);
    for (x = 0; x < GZ_TWV_N_VERDICTS; x++)
        if (refused[x]) printf(" %s %u", gz_twv_verdict_name((int)x), (unsigned)refused[x]);
    printf("\n");
    CHECK(calls > 20000);
    /* the refusals came from every stage */
    CHECK(refused[GZ_TWV_R_PARSE] && refused[GZ_TWV_R_OUTPOINT] && refused[GZ_TWV_R_LEAF] &&
          refused[GZ_TWV_R_COMMITMENT] && refused[GZ_TWV_R_SIGNATURE] && refused[GZ_TWV_R_HASHLOCK]);
}

/* GZ_TWV_SEEDS=1: print the first honest rung of each class as the fuzz
 * target's seeds (fuzz/corpus/tower_verify, tests/tower/fuzz_tower_verify.c):
 * class, txid, vout, amount, the outpoint's script, the rung, in hex. */
static void seeds(void)
{
    uint8_t c;
    if (!getenv("GZ_TWV_SEEDS")) return;
    for (c = 0; c <= GZ_TWV_CLAIM; c++) {
        const honest *h = first_of(c, -1);
        size_t i;
        if (!h) continue;
        printf("SEED %u ", c);
        for (i = 0; i < 32; i++) printf("%02x", h->prev_txid[i]);
        printf(" %u %llu ", (unsigned)h->prev_vout, (unsigned long long)h->amount);
        for (i = 0; i < 34; i++) printf("%02x", h->spk[i]);
        printf(" ");
        for (i = 0; i < h->len; i++) printf("%02x", h->raw[i]);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: test_tower_verify VECTORS\n");
        return 2;
    }
    vec_load(argv[1]);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    RUN_COUNTED(honest_rows);
    seeds();
    RUN_COUNTED(refusals_call);
    RUN_COUNTED(refusals_structure);
    RUN_COUNTED(refusals_path);
    RUN_COUNTED(refusals_amounts_sigs);
    RUN_COUNTED(single_bytes);
    printf("work: at most %u hash calls, %u bytes hashed, %u EC operations in one call (bounds %u, %u, %u)\n",
           MAX_WORK_CALLS, MAX_WORK_BYTES, MAX_WORK_EC, GZ_TWV_MAX_HASH_CALLS, GZ_TWV_MAX_HASHED, GZ_TWV_MAX_EC);
    secp256k1_context_destroy(ctx);
    return check_done();
}
