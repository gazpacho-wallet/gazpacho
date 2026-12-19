/* The signing engine's signer port, a stand-in for the engine's tests
 * (sign_standin.h). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "sign_standin.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <secp256k1_schnorrsig.h>
#include <stdlib.h>
#include <string.h>

#include "gazpacho/round_msg.h"

typedef struct {
    uint8_t own, tier, has_secnonce, has_nonce, final_ok;
    uint64_t serial;                 /* the secret nonce's, for gz_sst_inspect */
    uint8_t digest[32];
    secp256k1_musig_keyagg_cache cache;
    secp256k1_musig_secnonce secnonce;
    uint8_t nonce[66];
} sst_item_t;

typedef struct {
    uint32_t handle;                 /* 0: free */
    uint8_t scope[32], td[32], id[32], me;
    uint8_t made;                    /* a partial made in this round (C6) */
    uint16_t n_items;
    sst_item_t *items;
} sst_round_t;

struct gz_sst {
    const secp256k1_context *ctx;
    gz_sst_key_fn key;
    void *key_ctx;
    void (*rnd)(void *ctx, uint8_t *out, size_t n);
    void *rnd_ctx;
    uint32_t next;
    uint64_t serial;
    int refuse, fault, strict_ack;
    gz_sst_counts_t n;
    sst_round_t r[GZ_SIGN_MAX_ROUNDS];
};

static void wipe(void *p, size_t n)
{
    volatile uint8_t *q = p;
    while (n--) *q++ = 0;
}

static void drop(sst_round_t *r)
{
    if (r->items) {
        wipe(r->items, sizeof *r->items * r->n_items);
        free(r->items);
    }
    memset(r, 0, sizeof *r);
}

static sst_round_t *find(gz_sst_t *s, uint32_t h)
{
    for (unsigned i = 0; h && i < GZ_SIGN_MAX_ROUNDS; i++)
        if (s->r[i].handle == h) return &s->r[i];
    return NULL;
}

static int keypair(gz_sst_t *s, int factory, const uint8_t scope[32], const uint8_t *td, secp256k1_keypair *kp)
{
    uint8_t sk[32];
    int ok = s->key(s->key_ctx, factory, scope, td, sk) == 1 && secp256k1_keypair_create(s->ctx, kp, sk);
    wipe(sk, sizeof sk);
    return ok;
}

static int pub33(gz_sst_t *s, const secp256k1_keypair *kp, uint8_t out[33])
{
    secp256k1_pubkey pk;
    size_t l = 33;
    return secp256k1_keypair_pub(s->ctx, &pk, kp) &&
           secp256k1_ec_pubkey_serialize(s->ctx, out, &l, &pk, SECP256K1_EC_COMPRESSED);
}

static int p_pubs(void *ctx, const uint8_t scope[32], const uint8_t *td, uint8_t c[33], uint8_t *f)
{
    gz_sst_t *s = ctx;
    secp256k1_keypair kp;
    int ok;
    s->n.pubs++;
    ok = keypair(s, 0, scope, td, &kp) && pub33(s, &kp, c);
    if (ok && f) ok = keypair(s, 1, scope, td, &kp) && pub33(s, &kp, f);
    wipe(&kp, sizeof kp);
    if (!ok) { memset(c, 0, 33); if (f) memset(f, 0, 33); }
    return ok;
}

static int sign32(gz_sst_t *s, const uint8_t scope[32], const uint8_t d[32], uint8_t sig[64])
{
    secp256k1_keypair kp;
    uint8_t aux[32];
    int ok;
    s->rnd(s->rnd_ctx, aux, sizeof aux);
    ok = keypair(s, 0, scope, NULL, &kp) && secp256k1_schnorrsig_sign32(s->ctx, sig, d, &kp, aux);
    wipe(&kp, sizeof kp);
    if (!ok) memset(sig, 0, 64);
    return ok;
}

/* C6, as the signer's (signer/round.c, sg_ack_ok), when strict (gz_sst_strict_ack): a round_ack only for an
 * open round of the scope whose partials this stand-in made, with every final of its own items taken. A round
 * rebuilt at a start, its partials made before, has none (D-s1a1b-5, D-s1a1b-19). */
static int ack_ok(const gz_sst_t *s, const uint8_t scope[32], const uint8_t *records, size_t len)
{
    uint8_t buf[256];
    gz_rmsg_small_t m;
    const sst_round_t *r = NULL;
    if (len > sizeof buf - 66 || (!records && len)) return 0;
    if (len) memcpy(buf, records, len);
    buf[len] = 0xf0;                                 /* the decoder needs record 240: a zero stand-in */
    buf[len + 1] = 64;
    memset(buf + len + 2, 0, 64);
    if (gz_rmsg_ack_decode(buf, len + 66, &m) != GZ_RMSG_OK || !m.round_id) return 0;
    for (unsigned i = 0; i < GZ_SIGN_MAX_ROUNDS && !r; i++)
        if (s->r[i].handle && !memcmp(s->r[i].id, m.round_id, 32) && !memcmp(s->r[i].scope, scope, 32)) r = &s->r[i];
    if (!r || !r->made) return 0;
    for (uint16_t i = 0; i < r->n_items; i++)
        if (r->items[i].own && !r->items[i].final_ok) return 0;
    return 1;
}

static int p_sign_msg(void *ctx, const uint8_t scope[32], uint16_t kind, const uint8_t *records, size_t len, uint8_t sig[64])
{
    gz_sst_t *s = ctx;
    uint8_t d[32];
    s->n.signs++;
    if (s->strict_ack && kind == GZ_SIGN_MSG_ACK && !ack_ok(s, scope, records, len)) { s->n.acks_refused++; memset(sig, 0, 64); return 0; }
    gz_rmsg_hash(kind, scope, records, len, d);
    return sign32(s, scope, d, sig) && s->fault != GZ_SST_REFUSE_SIGN_FILLED;     /* a good signature, refused */
}

static int p_open(void *ctx, const gz_sign_round_t *rr, uint32_t *handle)
{
    gz_sst_t *s = ctx;
    sst_round_t *r = NULL;
    *handle = 0;
    if (s->refuse) { s->n.refused++; return 0; }
    for (unsigned i = 0; i < GZ_SIGN_MAX_ROUNDS && !r; i++)
        if (!s->r[i].handle) r = &s->r[i];
    if (!r || !rr->def.n_items) { s->n.refused++; return 0; }
    r->items = calloc(rr->def.n_items, sizeof *r->items);
    if (!r->items) return 0;
    r->n_items = rr->def.n_items;
    for (uint16_t i = 0; i < r->n_items; i++) {
        const gz_sign_item_t *it = &rr->def.items[i];
        sst_item_t *x = &r->items[i];
        x->tier = it->tier;
        for (uint8_t k = 0; k < it->n_signers; k++) x->own |= it->signers[k] == rr->me;
        memcpy(x->digest, rr->digest[i], 32);
        x->cache = rr->cache[i];
    }
    memcpy(r->scope, rr->def.outer_digest, 32);
    memcpy(r->td, rr->def.terms_digest, 32);
    memcpy(r->id, rr->id, 32);
    r->me = rr->me;
    r->handle = ++s->next ? s->next : ++s->next;
    *handle = r->handle;
    s->n.opened++;
    s->n.open_now++;
    return 1;
}

static int p_nonce(void *ctx, uint32_t h, uint16_t item, uint8_t pubnonce[66], uint8_t att[64])
{
    gz_sst_t *s = ctx;
    sst_round_t *r = find(s, h);
    sst_item_t *x;
    secp256k1_keypair kp;
    secp256k1_pubkey fpk;
    secp256k1_musig_pubnonce pn;
    uint8_t sid[32], sk[32], d[32];
    int ok;
    memset(pubnonce, 0, 66); memset(att, 0, 64);
    if (!r || item >= r->n_items || !(x = &r->items[item])->own || x->has_nonce || s->fault == GZ_SST_REFUSE_NONCE) return 0;
    s->rnd(s->rnd_ctx, sid, sizeof sid);
    ok = keypair(s, 1, r->scope, r->td, &kp) && secp256k1_keypair_sec(s->ctx, sk, &kp) &&
         secp256k1_keypair_pub(s->ctx, &fpk, &kp) &&
         secp256k1_musig_nonce_gen(s->ctx, &x->secnonce, &pn, sid, sk, &fpk, x->digest, &x->cache, NULL) &&
         secp256k1_musig_pubnonce_serialize(s->ctx, pubnonce, &pn);
    wipe(&kp, sizeof kp); wipe(sk, sizeof sk); wipe(sid, sizeof sid);
    if (!ok) { wipe(&x->secnonce, sizeof x->secnonce); memset(pubnonce, 0, 66); return 0; }
    gz_rmsg_nonce_hash(r->id, x->tier, item, pubnonce, d);
    if (!sign32(s, r->scope, d, att)) { wipe(&x->secnonce, sizeof x->secnonce); memset(pubnonce, 0, 66); return 0; }
    if (s->fault == GZ_SST_REFUSE_NONCE_FILLED) { wipe(&x->secnonce, sizeof x->secnonce); return 0; }   /* outputs kept */
    memcpy(x->nonce, pubnonce, 66);
    if (s->fault == GZ_SST_BAD_ATTEST) att[5] ^= 1;
    x->has_nonce = x->has_secnonce = 1;
    x->serial = ++s->serial;
    s->n.nonces++;
    return 1;
}

static int p_partial(void *ctx, uint32_t h, uint16_t item, const uint8_t (*nonces)[66], uint8_t n, uint8_t psig[32])
{
    gz_sst_t *s = ctx;
    sst_round_t *r = find(s, h);
    sst_item_t *x;
    secp256k1_musig_pubnonce pn[GZ_SIGN_MAX_SIGNERS];
    const secp256k1_musig_pubnonce *pp[GZ_SIGN_MAX_SIGNERS];
    secp256k1_musig_aggnonce agg;
    secp256k1_musig_session session;
    secp256k1_musig_partial_sig ps;
    secp256k1_keypair kp;
    int ok = 1, mine = 0;
    memset(psig, 0, 32);
    if (!r || item >= r->n_items || !(x = &r->items[item])->has_secnonce || n < 2 || n > GZ_SIGN_MAX_SIGNERS ||
        s->fault == GZ_SST_REFUSE_PARTIAL) return 0;
    for (uint8_t k = 0; k < n && ok; k++) {
        ok = secp256k1_musig_pubnonce_parse(s->ctx, &pn[k], nonces[k]);
        pp[k] = &pn[k];
        mine |= memcmp(nonces[k], x->nonce, 66) == 0;
    }
    ok = ok && mine && secp256k1_musig_nonce_agg(s->ctx, &agg, pp, n) &&
         secp256k1_musig_nonce_process(s->ctx, &session, &agg, x->digest, &x->cache, NULL) &&
         keypair(s, 1, r->scope, r->td, &kp) &&
         secp256k1_musig_partial_sign(s->ctx, &ps, &x->secnonce, &kp, &x->cache, &session) &&
         secp256k1_musig_partial_sig_serialize(s->ctx, psig, &ps);
    wipe(&kp, sizeof kp);
    wipe(&x->secnonce, sizeof x->secnonce);
    x->has_secnonce = 0;
    if (!ok) { memset(psig, 0, 32); return 0; }
    if (s->fault == GZ_SST_REFUSE_PARTIAL_FILLED) return 0;                          /* a good partial, refused */
    if (s->fault == GZ_SST_BAD_PARTIAL) psig[31] ^= 1;
    r->made = 1;
    s->n.partials++;
    return 1;
}

static int p_final(void *ctx, uint32_t h, uint16_t item, const uint8_t sig[64])
{
    gz_sst_t *s = ctx;
    sst_round_t *r = find(s, h);
    secp256k1_pubkey agg;
    secp256k1_xonly_pubkey xo;
    if (!r || item >= r->n_items || !r->items[item].own || s->fault == GZ_SST_REFUSE_FINAL) return 0;
    if (!secp256k1_musig_pubkey_get(s->ctx, &agg, &r->items[item].cache) ||
        !secp256k1_xonly_pubkey_from_pubkey(s->ctx, &xo, NULL, &agg) ||
        !secp256k1_schnorrsig_verify(s->ctx, sig, r->items[item].digest, 32, &xo)) return 0;
    r->items[item].final_ok = 1;
    s->n.finals++;
    return 1;
}

static void p_close(void *ctx, uint32_t h)
{
    gz_sst_t *s = ctx;
    sst_round_t *r = find(s, h);
    if (!r) return;
    drop(r);
    s->n.open_now--;
    s->n.closed++;
}

gz_sst_t *gz_sst_new(const secp256k1_context *ctx, gz_sst_key_fn key, void *key_ctx,
                     void (*rnd)(void *ctx, uint8_t *out, size_t n), void *rnd_ctx)
{
    gz_sst_t *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->ctx = ctx; s->key = key; s->key_ctx = key_ctx; s->rnd = rnd; s->rnd_ctx = rnd_ctx;
    return s;
}

void gz_sst_reset(gz_sst_t *s)
{
    for (unsigned i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) drop(&s->r[i]);
    s->n.open_now = 0;
}

void gz_sst_free(gz_sst_t *s)
{
    if (!s) return;
    gz_sst_reset(s);
    free(s);
}

void gz_sst_port(gz_sst_t *s, gz_sign_signer_t *out)
{
    out->pubs = p_pubs; out->sign_msg = p_sign_msg; out->open = p_open; out->nonce = p_nonce;
    out->partial = p_partial; out->final = p_final; out->close = p_close; out->ctx = s;
}

gz_sst_counts_t gz_sst_counts(const gz_sst_t *s) { return s->n; }

size_t gz_sst_inspect(const gz_sst_t *s, uint8_t *out, size_t cap)
{
    size_t n = 0;
    for (unsigned k = 0; s && k < GZ_SIGN_MAX_ROUNDS; k++)
        for (uint16_t i = 0; s->r[k].handle && i < s->r[k].n_items; i++) {
            const sst_item_t *x = &s->r[k].items[i];
            if (!x->has_secnonce) continue;
            if (cap - n < 140) return 0;
            for (int b = 0; b < 8; b++) out[n + (size_t)b] = (uint8_t)(x->serial >> (8 * b));
            memcpy(out + n + 8, x->secnonce.data, 132);
            n += 140;
        }
    return n;
}
void gz_sst_refuse_open(gz_sst_t *s, int refuse) { s->refuse = refuse; }
void gz_sst_fault(gz_sst_t *s, int fault) { s->fault = fault; }
void gz_sst_strict_ack(gz_sst_t *s, int strict) { s->strict_ack = strict; }
