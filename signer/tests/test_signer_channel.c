/* The signer's channel keys and secrets (SL2-B2; spec/channel.md 3.1 to 3.3,
 * docs/notes/keys.md 12): V-CH-2 (BOLT 3 appendix E), V-CH-3 (appendix D and
 * the host's flat secrets), every channel key of the test words, the
 * member's per-commitment points, and the refusals. White box: channel.c
 * and the signer's sources are compiled in. Built on tentative owner
 * decisions (2026-12-07).
 *
 * Built again as test_signer_channel_offN with rule N switched off
 * (gazpacho/channel_rules.h: 6 SECRET, 7 PCS_SEED), where it runs that
 * rule's scenario only and asserts the loss the rule prevents. */
#include "internal.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signer_channel.h"
#include "check.h"
#include "vec.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;

/* ---- the world ---- */

typedef struct { uint8_t seed[64]; int locked; } seed_t;
static int seed_fn(void *c, uint8_t out[64])
{
    seed_t *s = c;
    if (s->locked) return 0;
    memcpy(out, s->seed, 64);
    return 1;
}

/* A random port that hands out a script of 32-byte draws, then counts up. */
typedef struct {
    int calls, secret;
    int n_script, all_zero;
    uint8_t script[4][32];
    uint8_t next;
} rnd_t;
static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    rnd_t *r = c;
    size_t i;
    if (purpose == GZ_RANDOM_SECRET) r->secret++;
    if (r->all_zero) {
        memset(out, 0, len);
    } else if (r->calls < r->n_script && len == 32) {
        memcpy(out, r->script[r->calls], 32);
    } else {
        for (i = 0; i < len; i++) out[i] = (uint8_t)(r->next++ + 1u);
    }
    r->calls++;
}

static seed_t g_seed;
static rnd_t g_rnd;

/* the scope record_all records under: the callers' lobby in every per-c call */
static const uint8_t S_B9[32] = {0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9,
                                 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9,
                                 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9, 0xB9};

/* B9-4 (d2-open.md 4.1): every per-c key needs c recorded for a scope the
 * signer holds. A test signer gets a slot of its own and the indexes the
 * cases use; a frozen one gets none (the epoch is refused first). */
static int g_bare;   /* make() records nothing (index_register) */
static void record_all(gz_signer_t *sg, uint32_t epoch)
{
    static const uint32_t cs[] = {1, 2, 3, 4, 5, 6, 9, 0x7FFFFFFFu};
    gz_sg_slot_t slot;
    uint8_t cp[33], fp[33];
    size_t i;
    memset(&slot, 0, sizeof slot);
    memset(slot.scope, 0xB9, 32);
    slot.epoch = epoch;
    slot.key_index = 40;
    if (gz_sg_slot_add(sg, &slot, cp, fp) != GZ_SG_OK) {
        printf("slot add failed\n");
        exit(2);
    }
    for (i = 0; i < sizeof cs / sizeof cs[0]; i++)
        if (gz_sg_ch_index(sg, &slot, cs[i]) != GZ_SG_OK) {
            printf("index failed\n");
            exit(2);
        }
}

static gz_signer_t *make(gz_sg_role_t role, gzw_network net, uint32_t epoch, int frozen)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = role;
    c.network = net;
    c.epoch = epoch;
    c.frozen = frozen;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.seed.ctx = &g_seed;
    c.random.fill = fill;
    c.random.ctx = &g_rnd;
    if (!sg || gz_signer_init(sg, gz_signer_size(), &c) != GZ_SG_OK) {
        printf("signer init failed\n");
        exit(2);
    }
    if (!frozen && !g_bare) record_all(sg, epoch);
    return sg;
}

static void drop(gz_signer_t *sg)
{
    gz_signer_wipe(sg);
    free(sg);
}

static void load_kseed(void)
{
    size_t i;
    vec_words_t o;
    for (i = 0; i < vec_n; i++) {
        if (!vec_is(i, &o, 2, "kseed", NULL)) continue;
        if (vec_unhex(o.w[1], g_seed.seed, 64) == 64) return;
    }
    printf("no kseed line\n");
    exit(2);
}

#if GZ_CH_RULE_OFF == 0 /* used only by the vector checks below */
static inline gzw_network net_of(const char *s) { return strcmp(s, "regtest") == 0 ? GZW_NET_REGTEST : GZW_NET_SIGNET; }
#endif

static int point_of(const uint8_t sec[32], uint8_t pub[33])
{
    secp256k1_pubkey p;
    size_t len = 33;
    return secp256k1_ec_pubkey_create(ctx, &p, sec) &&
           secp256k1_ec_pubkey_serialize(ctx, pub, &len, &p, SECP256K1_EC_COMPRESSED);
}

/* A scalar from a label, as the Python reference's sk(): sha256 of
 * "gazpacho/ch-test/" + label (below N for every label used here). */
static void sk(const char *label, uint8_t out[32])
{
    char buf[128];
    snprintf(buf, sizeof buf, "gazpacho/ch-test/%s", label);
    gz_ch_sha256((const uint8_t *)buf, strlen(buf), out);
}

#if GZ_CH_RULE_OFF == 0

/* ---- V-CH-2: BOLT 3 appendix E, public and private ---- */
static void v_ch_2(void)
{
    uint8_t base[32], pcs[32], bp[33], pcp[33], want[33], got[33], priv[32], wpriv[32];
    CHECK(vec_unhex(vec_find2("v2", "base_secret"), base, 32) == 32);
    CHECK(vec_unhex(vec_find2("v2", "per_commitment_secret"), pcs, 32) == 32);
    CHECK(point_of(base, bp) && point_of(pcs, pcp));
    CHECK(vec_unhex(vec_find2("v2", "base_point"), want, 33) == 33 && memcmp(bp, want, 33) == 0);
    CHECK(vec_unhex(vec_find2("v2", "per_commitment_point"), want, 33) == 33 && memcmp(pcp, want, 33) == 0);
    CHECK(gz_ch_derive_pubkey(ctx, bp, pcp, got) == GZ_CH_OK);
    CHECK(vec_unhex(vec_find2("v2", "localpubkey"), want, 33) == 33 && memcmp(got, want, 33) == 0);
    CHECK(sg_ch_derive_priv(ctx, base, pcp, priv) == 1);
    CHECK(vec_unhex(vec_find2("v2", "localprivkey"), wpriv, 32) == 32 && memcmp(priv, wpriv, 32) == 0);
    CHECK(point_of(priv, got) && gz_ch_derive_pubkey(ctx, bp, pcp, want) == GZ_CH_OK && memcmp(got, want, 33) == 0);
    CHECK(gz_ch_revocation_pubkey(ctx, bp, pcp, got) == GZ_CH_OK);
    CHECK(vec_unhex(vec_find2("v2", "revocationpubkey"), want, 33) == 33 && memcmp(got, want, 33) == 0);
    CHECK(sg_ch_revocation_priv(ctx, base, pcs, priv) == 1);
    CHECK(vec_unhex(vec_find2("v2", "revocationprivkey"), wpriv, 32) == 32 && memcmp(priv, wpriv, 32) == 0);
    /* who can spend: the revocation private key is the revocation key's */
    CHECK(point_of(priv, want) && memcmp(want, got, 33) == 0);
    /* an invalid base secret is refused, the output wiped */
    memset(base, 0, 32);
    memset(priv, 0xAA, 32);
    CHECK(sg_ch_derive_priv(ctx, base, pcp, priv) == 0);
    memset(wpriv, 0, 32);
    CHECK(memcmp(priv, wpriv, 32) == 0);
}

/* ---- V-CH-3: shachain (appendix D) and the host's flat secrets ---- */
static void v_ch_3(void)
{
    size_t i;
    vec_words_t o;
    int sha = 0, ok = 0, bad = 0;
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
    for (i = 0; i < vec_n; i++) {
        uint8_t seed[32], want[32], got[32], sec[32], pt[33];
        if (vec_is(i, &o, 5, "v3", "shachain")) {
            vec_unhex(o.w[2], seed, 32);
            vec_unhex(o.w[4], want, 32);
            sg_ch_shachain(seed, strtoull(o.w[3], NULL, 10), got);
            CHECK(memcmp(got, want, 32) == 0);
            sha++;
        } else if (vec_is(i, &o, 5, "v3", "host_secret")) {
            gz_sg_err_t e;
            vec_unhex(o.w[2], sec, 32);
            vec_unhex(o.w[3], pt, 33);
            e = gz_sg_ch_check_secret(m, pt, sec);
            if (strcmp(o.w[4], "ok") == 0) {
                CHECK(e == GZ_SG_OK);
                ok++;
            } else {
                CHECK(e == GZ_SG_E_SECRET);
                bad++;
            }
        }
    }
    CHECK(sha == 5 && ok == 3 && bad == 3);
    drop(m);
}

/* ---- keys.md 12.5: every channel key of the test words ---- */
static void ckeys(void)
{
    size_t i;
    vec_words_t o;
    int seen = 0, payment_zero = 0;
    for (i = 0; i < vec_n; i++) {
        gz_signer_t *sg;
        gz_ch_basepoints_t bp;
        uint8_t want[33], zero[33];
        const uint8_t *got = NULL;
        int host;
        if (!vec_is(i, &o, 7, "ckey", NULL)) continue;
        host = strcmp(o.w[2], "host") == 0;
        sg = make(host ? GZ_SG_ROLE_HOST : GZ_SG_ROLE_MEMBER, net_of(o.w[1]), (uint32_t)strtoul(o.w[3], NULL, 10), 0);
        CHECK(gz_sg_ch_basepoints(sg, S_B9, (uint32_t)strtoul(o.w[4], NULL, 10), &bp) == GZ_SG_OK);
        if (strcmp(o.w[5], "revocation") == 0) got = bp.revocation;
        else if (strcmp(o.w[5], "delayed") == 0) got = bp.delayed;
        else if (strcmp(o.w[5], "htlc") == 0) got = bp.htlc;
        else if (strcmp(o.w[5], "anchor") == 0) got = bp.anchor;
        else if (strcmp(o.w[5], "payment") == 0) got = bp.payment;
        CHECK(got != NULL && vec_unhex(o.w[6], want, 33) == 33 && memcmp(got, want, 33) == 0);
        memset(zero, 0, 33);
        if (!host && memcmp(bp.payment, zero, 33) == 0) payment_zero++;
        drop(sg);
        seen++;
    }
    /* 2 networks x 2 epochs x 3 indexes x (4 member + 5 host) keys */
    CHECK(seen == 108);
    CHECK(payment_zero == 48);
    /* every key of one channel differs from every other, and across roles */
    {
        gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 0, 0), *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
        gz_ch_basepoints_t a, b;
        const uint8_t *k[9];
        int x, y, distinct = 1;
        CHECK(gz_sg_ch_basepoints(h, S_B9, 1, &a) == GZ_SG_OK && gz_sg_ch_basepoints(m, S_B9, 1, &b) == GZ_SG_OK);
        k[0] = a.revocation; k[1] = a.delayed; k[2] = a.htlc; k[3] = a.anchor; k[4] = a.payment;
        k[5] = b.revocation; k[6] = b.delayed; k[7] = b.htlc; k[8] = b.anchor;
        for (x = 0; x < 9; x++)
            for (y = x + 1; y < 9; y++) distinct &= memcmp(k[x], k[y], 33) != 0;
        CHECK(distinct);
        drop(h);
        drop(m);
    }
}

/* ---- the member's per-commitment points ---- */
static void pcps(void)
{
    size_t i;
    vec_words_t o;
    int seen = 0;
    for (i = 0; i < vec_n; i++) {
        gz_signer_t *sg;
        uint8_t txid[32], sec[32], want[33], got[33], fromsec[33];
        if (!vec_is(i, &o, 9, "pcp", NULL)) continue;
        sg = make(GZ_SG_ROLE_MEMBER, net_of(o.w[1]), (uint32_t)strtoul(o.w[2], NULL, 10), 0);
        vec_unhex(o.w[4], txid, 32);
        vec_unhex(o.w[7], sec, 32);
        vec_unhex(o.w[8], want, 33);
        CHECK(gz_sg_ch_member_point(sg, S_B9, (uint32_t)strtoul(o.w[3], NULL, 10), txid, (uint32_t)strtoul(o.w[5], NULL, 10),
                                    strtoull(o.w[6], NULL, 10), got) == GZ_SG_OK);
        CHECK(memcmp(got, want, 33) == 0);
        /* the secret the member releases later (B4a2) is this point's */
        CHECK(point_of(sec, fromsec) && memcmp(fromsec, got, 33) == 0);
        CHECK(gz_sg_ch_check_secret(sg, got, sec) == GZ_SG_OK);
        drop(sg);
        seen++;
    }
    CHECK(seen == 12);
}

/* ---- the refusals ---- */
static void refusals(void)
{
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 0, 0), *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
    gz_signer_t *fz = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 1), *hfz = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 0, 1);
    gz_ch_basepoints_t bp, zbp;
    uint8_t txid[32], pt[33], sec[32], z33[33], z32[32];
    memset(txid, 7, 32);
    memset(&zbp, 0, sizeof zbp);
    memset(z33, 0, 33);
    memset(z32, 0, 32);
    /* the index: 1 to 2^31 - 1 */
    memset(&bp, 0xAA, sizeof bp);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 0, &bp) == GZ_SG_E_ARG && memcmp(&bp, &zbp, sizeof bp) == 0);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 0x80000000u, &bp) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 0x7FFFFFFFu, &bp) == GZ_SG_OK);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 1, NULL) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_basepoints(NULL, S_B9, 1, &bp) == GZ_SG_E_ARG);
    /* frozen (C12, R3): no channel key */
    memset(&bp, 0xAA, sizeof bp);
    CHECK(gz_sg_ch_basepoints(fz, S_B9, 1, &bp) == GZ_SG_E_EPOCH && memcmp(&bp, &zbp, sizeof bp) == 0);
    memset(pt, 0xAA, 33);
    CHECK(gz_sg_ch_member_point(fz, S_B9, 1, txid, 0, 0, pt) == GZ_SG_E_EPOCH && memcmp(pt, z33, 33) == 0);
    CHECK(gz_sg_ch_host_secret(hfz, sec, pt) == GZ_SG_E_EPOCH && memcmp(sec, z32, 32) == 0);
    /* the role */
    CHECK(gz_sg_ch_member_point(h, S_B9, 1, txid, 0, 0, pt) == GZ_SG_E_KIND && memcmp(pt, z33, 33) == 0);
    memset(sec, 0xAA, 32);
    CHECK(gz_sg_ch_host_secret(m, sec, pt) == GZ_SG_E_KIND && memcmp(sec, z32, 32) == 0);
    /* n: 0 to 2^48 - 1 */
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txid, 0, GZ_SG_CH_MAX_N, pt) == GZ_SG_OK);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txid, 0, GZ_SG_CH_MAX_N + 1, pt) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, NULL, 0, 0, pt) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_member_point(m, S_B9, 0, txid, 0, 0, pt) == GZ_SG_E_ARG);
    /* locked: no seed, nothing out */
    g_seed.locked = 1;
    memset(&bp, 0xAA, sizeof bp);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 1, &bp) == GZ_SG_E_NO_SEED && memcmp(&bp, &zbp, sizeof bp) == 0);
    memset(pt, 0xAA, 33);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txid, 0, 0, pt) == GZ_SG_E_NO_SEED && memcmp(pt, z33, 33) == 0);
    g_seed.locked = 0;
    /* the epoch is the signer's own: epoch 1's keys are not epoch 0's */
    {
        gz_signer_t *m1 = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 1, 0);
        gz_ch_basepoints_t a, b;
        uint8_t p0[33], p1[33];
        CHECK(gz_sg_ch_basepoints(m, S_B9, 5, &a) == GZ_SG_OK && gz_sg_ch_basepoints(m1, S_B9, 5, &b) == GZ_SG_OK);
        CHECK(memcmp(a.revocation, b.revocation, 33) != 0 && memcmp(a.delayed, b.delayed, 33) != 0);
        CHECK(gz_sg_ch_member_point(m, S_B9, 5, txid, 0, 0, p0) == GZ_SG_OK &&
              gz_sg_ch_member_point(m1, S_B9, 5, txid, 0, 0, p1) == GZ_SG_OK && memcmp(p0, p1, 33) != 0);
        drop(m1);
    }
    /* check_secret: NULLs */
    CHECK(gz_sg_ch_check_secret(m, NULL, sec) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_check_secret(m, pt, NULL) == GZ_SG_E_ARG);
    drop(h);
    drop(m);
    drop(fz);
    drop(hfz);
}

/* ---- the host's random secrets (CH-OP-3) ---- */
static void host_secrets(void)
{
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 0, 0);
    uint8_t s1[32], s2[32], p1[33], p2[33], pt[33], z32[32], z33[33];
    memset(z32, 0, 32);
    memset(z33, 0, 33);
    memset(&g_rnd, 0, sizeof g_rnd);
    CHECK(gz_sg_ch_host_secret(h, s1, p1) == GZ_SG_OK);
    CHECK(g_rnd.calls == 1 && g_rnd.secret == 1);           /* drawn with the secret tag */
    CHECK(point_of(s1, pt) && memcmp(pt, p1, 33) == 0);      /* the point is the secret's */
    CHECK(gz_sg_ch_check_secret(h, p1, s1) == GZ_SG_OK);
    CHECK(gz_sg_ch_host_secret(h, s2, p2) == GZ_SG_OK);
    CHECK(memcmp(s1, s2, 32) != 0 && memcmp(p1, p2, 33) != 0);
    /* an invalid draw (0, then N or above) is drawn again, never reduced */
    memset(&g_rnd, 0, sizeof g_rnd);
    g_rnd.n_script = 2;
    memset(g_rnd.script[0], 0, 32);
    memset(g_rnd.script[1], 0xFF, 32);
    CHECK(gz_sg_ch_host_secret(h, s1, p1) == GZ_SG_OK);
    CHECK(g_rnd.calls == 3 && g_rnd.secret == 3);
    CHECK(point_of(s1, pt) && memcmp(pt, p1, 33) == 0);
    /* a port that only gives invalid scalars: fail closed, nothing out */
    memset(&g_rnd, 0, sizeof g_rnd);
    g_rnd.all_zero = 1;
    memset(s1, 0xAA, 32);
    memset(p1, 0xAA, 33);
    CHECK(gz_sg_ch_host_secret(h, s1, p1) == GZ_SG_E_INTERNAL);
    CHECK(memcmp(s1, z32, 32) == 0 && memcmp(p1, z33, 33) == 0);
    CHECK(g_rnd.calls == 16);
    memset(&g_rnd, 0, sizeof g_rnd);
    drop(h);
}

#endif

/* Rule 6, SECRET (3.3, CH-23): the member accepts a revealed host secret only
 * if its point is the one it holds for that number. Off: a wrong secret is
 * taken as the revocation, and the revocation key it gives is not the one in
 * the host's revoked commitment, so the member cannot take the payment
 * outputs or the host's balance if that commitment confirms: the penalty is
 * lost. */
static void rule_secret(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
    uint8_t rb_sec[32], host_sec[32], wrong[32], rb[33], host_pt[33], rev_pub[33], rev_priv[32], got[33];
    gz_sg_err_t e;
    sk("member-revocation-base", rb_sec);
    sk("host-flat-0", host_sec);
    sk("host-flat-1", wrong);
    CHECK(point_of(rb_sec, rb) && point_of(host_sec, host_pt));
    /* the revoked host commitment's revocation key, from the point held */
    CHECK(gz_ch_revocation_pubkey(ctx, rb, host_pt, rev_pub) == GZ_CH_OK);
    /* the right secret: accepted, and it opens the revocation key */
    CHECK(gz_sg_ch_check_secret(m, host_pt, host_sec) == GZ_SG_OK);
    CHECK(sg_ch_revocation_priv(ctx, rb_sec, host_sec, rev_priv) == 1 && point_of(rev_priv, got) &&
          memcmp(got, rev_pub, 33) == 0);
    /* a wrong one */
    e = gz_sg_ch_check_secret(m, host_pt, wrong);
    CHECK(sg_ch_revocation_priv(ctx, rb_sec, wrong, rev_priv) == 1 && point_of(rev_priv, got));
    if (GZ_CH_RULE(GZ_CH_RULE_SECRET)) {
        CHECK(e == GZ_SG_E_SECRET);   /* refused: the channel fails, the host's old state stays punishable */
    } else {
        CHECK(e == GZ_SG_OK);                     /* the loss: taken as the revocation ... */
        CHECK(memcmp(got, rev_pub, 33) != 0);     /* ... which cannot spend the revoked outputs */
    }
    drop(m);
}

/* Rule 7, PCS_SEED (keys.md 12.3): the member's shachain seed commits to the
 * funding outpoint. Off: two channels under one index (a leaf refunded into
 * a new channel, CH-18's case) share one chain, so the secret the member
 * reveals for number n on the old channel is also the secret of number n on
 * the new one, and the host can then spend the member's balance from the
 * new channel's revocation path. */
static void rule_pcs_seed(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
    uint8_t txa[32], txb[32], pa[33], pb[33], pa1[33];
    memset(txa, 0x11, 32);
    memset(txb, 0x22, 32);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txa, 0, 0, pa) == GZ_SG_OK);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txb, 0, 0, pb) == GZ_SG_OK);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txa, 1, 0, pa1) == GZ_SG_OK);
    if (GZ_CH_RULE(GZ_CH_RULE_PCS_SEED)) {
        CHECK(memcmp(pa, pb, 33) != 0 && memcmp(pa, pa1, 33) != 0);
    } else {
        CHECK(memcmp(pa, pb, 33) == 0 && memcmp(pa, pa1, 33) == 0);   /* the loss: one chain for both */
    }
    drop(m);
}

#if GZ_CH_RULE_OFF == 0 /* the rule-off builds run their rule's case only */
/* ---- B9-4: the channel-index register (docs/notes/d2-open.md 4.1) ---- */
static void slot_on(gz_signer_t *sg, gz_sg_slot_t *s, uint8_t fill_byte, uint32_t key_index)
{
    uint8_t cp[33], fp[33];
    memset(s, 0, sizeof *s);
    memset(s->scope, fill_byte, 32);
    s->key_index = key_index;
    CHECK(gz_sg_slot_add(sg, s, cp, fp) == GZ_SG_OK);
}

static void index_register(void)
{
    static const uint8_t G[33] = {0x02, 0x79, 0xBE, 0x66, 0x7E, 0xF9, 0xDC, 0xBB, 0xAC, 0x55, 0xA0,
                                  0x62, 0x95, 0xCE, 0x87, 0x0B, 0x07, 0x02, 0x9B, 0xFC, 0xDB, 0x2D,
                                  0xCE, 0x28, 0xD9, 0x59, 0xF2, 0x81, 0x5B, 0x16, 0xF8, 0x17, 0x98};
    gz_signer_t *m, *h, *ref, *fz;
    gz_sg_slot_t a, b, x;
    gz_ch_basepoints_t bp, want, zbp;
    uint8_t pt[33], id[33], ss[32], txid[32], z33[33], z32[32];
    uint32_t c, n;
    g_bare = 1;
    m = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);
    h = make(GZ_SG_ROLE_HOST, GZW_NET_SIGNET, 0, 0);
    g_bare = 0;
    ref = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 0);   /* the same seed, c recorded for its own scope */
    fz = make(GZ_SG_ROLE_MEMBER, GZW_NET_SIGNET, 0, 1);
    memset(&zbp, 0, sizeof zbp);
    memset(z33, 0, 33);
    memset(z32, 0, 32);
    memset(txid, 7, 32);
    /* nothing recorded: no key of any c, every output zeroed */
    memset(&bp, 0xAA, sizeof bp);
    CHECK(gz_sg_ch_basepoints(m, S_B9, 1, &bp) == GZ_SG_E_INDEX && memcmp(&bp, &zbp, sizeof bp) == 0);
    memset(&bp, 0xAA, sizeof bp);
    CHECK(gz_sg_ch_basepoints(h, S_B9, 1, &bp) == GZ_SG_E_INDEX && memcmp(&bp, &zbp, sizeof bp) == 0);
    memset(pt, 0xAA, 33);
    CHECK(gz_sg_ch_member_point(m, S_B9, 1, txid, 0, 0, pt) == GZ_SG_E_INDEX && memcmp(pt, z33, 33) == 0);
    memset(id, 0xAA, 33);
    CHECK(gz_sg_ch_node_id(m, S_B9, 1, id) == GZ_SG_E_INDEX && memcmp(id, z33, 33) == 0);
    memset(ss, 0xAA, 32);
    CHECK(gz_sg_ch_onion_ecdh(m, S_B9, 1, G, ss) == GZ_SG_E_INDEX && memcmp(ss, z32, 32) == 0);
    /* the host's node key is its long-term key: c only names the channel */
    CHECK(gz_sg_ch_node_id(h, S_B9, 1, id) == GZ_SG_OK && memcmp(id, z33, 33) != 0);

    /* recorded for scope A: the keys are the index's own, as any signer of the seed derives them */
    slot_on(m, &a, 0xA1, 10);
    slot_on(m, &b, 0xB2, 20);
    CHECK(gz_sg_ch_index(m, &a, 1) == GZ_SG_OK);
    CHECK(gz_sg_ch_index(m, &a, 1) == GZ_SG_OK);   /* again: nothing changes */
    CHECK(gz_sg_ch_basepoints(m, a.scope, 1, &bp) == GZ_SG_OK && gz_sg_ch_basepoints(ref, S_B9, 1, &want) == GZ_SG_OK);
    CHECK(memcmp(&bp, &want, sizeof bp) == 0);
    CHECK(gz_sg_ch_node_id(m, a.scope, 1, id) == GZ_SG_OK && memcmp(id, z33, 33) != 0);
    CHECK(gz_sg_ch_member_point(m, a.scope, 1, txid, 0, 0, pt) == GZ_SG_OK && memcmp(pt, z33, 33) != 0);
    CHECK(gz_sg_ch_onion_ecdh(m, a.scope, 1, G, ss) == GZ_SG_OK && memcmp(ss, z32, 32) != 0);
    CHECK(sg_ch_recorded(m, a.scope, 1) && !sg_ch_recorded(m, b.scope, 1));
    /* rev270a M-1: only for the caller's scope. Lobby B (a slot the signer
     * holds) and an unknown scope get no key of A's c, every output zeroed */
    {
        uint8_t u[32];
        memset(u, 0xC4, 32);
        memset(&bp, 0xAA, sizeof bp);
        CHECK(gz_sg_ch_basepoints(m, b.scope, 1, &bp) == GZ_SG_E_INDEX && memcmp(&bp, &zbp, sizeof bp) == 0);
        CHECK(gz_sg_ch_basepoints(m, u, 1, &bp) == GZ_SG_E_INDEX && memcmp(&bp, &zbp, sizeof bp) == 0);
        memset(pt, 0xAA, 33);
        CHECK(gz_sg_ch_member_point(m, b.scope, 1, txid, 0, 0, pt) == GZ_SG_E_INDEX && memcmp(pt, z33, 33) == 0);
        memset(id, 0xAA, 33);
        CHECK(gz_sg_ch_node_id(m, b.scope, 1, id) == GZ_SG_E_INDEX && memcmp(id, z33, 33) == 0);
        memset(ss, 0xAA, 32);
        CHECK(gz_sg_ch_onion_ecdh(m, b.scope, 1, G, ss) == GZ_SG_E_INDEX && memcmp(ss, z32, 32) == 0);
        CHECK(gz_sg_ch_basepoints(m, NULL, 1, &bp) == GZ_SG_E_ARG && memcmp(&bp, &zbp, sizeof bp) == 0);
        CHECK(gz_sg_ch_node_id(m, NULL, 1, id) == GZ_SG_E_ARG && memcmp(id, z33, 33) == 0);
        CHECK(gz_sg_ch_onion_ecdh(m, NULL, 1, G, ss) == GZ_SG_E_ARG);
        CHECK(gz_sg_ch_member_point(m, NULL, 1, txid, 0, 0, pt) == GZ_SG_E_ARG);
        /* the host's long-term node key: the scope only names the channel */
        CHECK(gz_sg_ch_node_id(h, u, 1, id) == GZ_SG_OK && memcmp(id, z33, 33) != 0);
    }

    /* one c, one scope: B cannot take A's c, and A keeps it */
    CHECK(gz_sg_ch_index(m, &b, 1) == GZ_SG_E_INDEX);
    CHECK(sg_ch_recorded(m, a.scope, 1) && !sg_ch_recorded(m, b.scope, 1));
    CHECK(gz_sg_ch_index(m, &b, 2) == GZ_SG_OK);
    CHECK(gz_sg_ch_basepoints(m, b.scope, 2, &bp) == GZ_SG_OK && gz_sg_ch_basepoints(m, a.scope, 2, &bp) == GZ_SG_E_INDEX);
    CHECK(sg_ch_recorded(m, b.scope, 2) && !sg_ch_recorded(m, a.scope, 2));
    CHECK(gz_sg_ch_index(m, &a, 2) == GZ_SG_E_INDEX);

    /* refusals, each recording nothing */
    x = a;
    x.key_index = 11;   /* not the held slot */
    CHECK(gz_sg_ch_index(m, &x, 3) == GZ_SG_E_SLOT);
    memset(x.scope, 0xC3, 32);   /* a scope it does not hold */
    x.key_index = 10;
    CHECK(gz_sg_ch_index(m, &x, 3) == GZ_SG_E_SLOT);
    x = a;
    x.epoch = 1;   /* another epoch */
    CHECK(gz_sg_ch_index(m, &x, 3) == GZ_SG_E_EPOCH);
    CHECK(gz_sg_ch_index(m, &a, 0) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_index(m, &a, 0x80000000u) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_index(m, NULL, 3) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_index(NULL, &a, 3) == GZ_SG_E_ARG);
    CHECK(gz_sg_ch_index(fz, &a, 3) == GZ_SG_E_EPOCH);   /* frozen */
    CHECK(gz_sg_ch_basepoints(m, a.scope, 3, &bp) == GZ_SG_E_INDEX && !sg_ch_recorded(m, NULL, 3));

    /* room: GZ_SG_CH_INDEX_MAX indexes in all, then refused, and nothing past it derives */
    for (c = 3, n = 2; n < GZ_SG_CH_INDEX_MAX; c++, n++) CHECK(gz_sg_ch_index(m, &a, c) == GZ_SG_OK);
    CHECK(gz_sg_ch_index(m, &a, c) == GZ_SG_E_SLOT);
    CHECK(gz_sg_ch_basepoints(m, a.scope, c, &bp) == GZ_SG_E_INDEX);
    CHECK(gz_sg_ch_basepoints(m, a.scope, c - 1, &bp) == GZ_SG_OK);
    CHECK(gz_sg_ch_index(m, &a, 1) == GZ_SG_OK);   /* a recorded one still answers */
    drop(m);
    drop(h);
    drop(ref);
    drop(fz);
}
#endif

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("usage: %s vectors.txt\n", argv[0]);
        return 2;
    }
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    vec_load(argv[1]);
    load_kseed();
#if GZ_CH_RULE_OFF == 0
    v_ch_2();
    v_ch_3();
    ckeys();
    pcps();
    refusals();
    host_secrets();
    rule_secret();
    rule_pcs_seed();
    index_register();
#else
    switch (GZ_CH_RULE_OFF) {
    case GZ_CH_RULE_SECRET: rule_secret(); break;
    case GZ_CH_RULE_PCS_SEED: rule_pcs_seed(); break;
    default: CHECK(0);
    }
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}
