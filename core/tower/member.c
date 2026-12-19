/* The member's side of the tower. See tower_member.h. */
#include <stdlib.h>
#include <string.h>

#include <secp256k1_extrakeys.h>
#include <sodium.h>

#include "gazpacho/tower_member.h"

static void put(uint8_t *p, uint64_t v, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
}

static uint64_t get(const uint8_t *p, size_t n)
{
    uint64_t v = 0;
    size_t i;
    for (i = 0; i < n; i++) v = v << 8 | p[i];
    return v;
}

size_t gz_twm_pad_size(size_t n)
{
    size_t p = GZ_TWM_PAD_MIN;
    while (p < n) {
        if (p > ((size_t)-1) / 2) return 0;
        p *= 2;
    }
    return p;
}

static int pad_ok(const uint8_t *pt, size_t used, size_t len)
{
    size_t i;
    if (len != gz_twm_pad_size(used)) return 0;
    for (i = used; i < len; i++)
        if (pt[i]) return 0;
    return 1;
}

/* ------------------------------------------------- the factory blob (2.4.1) */

int gz_twm_fb_encode(const gz_twm_fb *fb, uint8_t *out, size_t cap, size_t *len)
{
    size_t o = 0, need, i, padded;
    if (fb->status != GZ_TWM_FB_LIVE && fb->status != GZ_TWM_FB_ENDED) return -1;
    need = 1 + 8 + 1;
    if (fb->status == GZ_TWM_FB_LIVE) {
        if (fb->n_chan > GZ_TWM_MAX_CHAN || fb->held_len > 0xffffffu || (!fb->held && fb->held_len)) return -1;
        need += 32 + 4 + fb->held_len + 2 + fb->n_chan * 24;
    }
    padded = gz_twm_pad_size(need);
    if (!padded || cap < padded) return -1;
    out[o++] = GZ_TWM_VERSION;
    put(out + o, fb->j, 8);
    o += 8;
    out[o++] = fb->status;
    if (fb->status == GZ_TWM_FB_LIVE) {
        memcpy(out + o, fb->factory_id, 32);
        o += 32;
        put(out + o, fb->held_len, 4);
        o += 4;
        if (fb->held_len) memcpy(out + o, fb->held, fb->held_len);
        o += fb->held_len;
        put(out + o, fb->n_chan, 2);
        o += 2;
        for (i = 0; i < fb->n_chan; i++) {
            memcpy(out + o, fb->chan[i].ref, 8);
            put(out + o + 8, fb->chan[i].lo, 8);
            put(out + o + 16, fb->chan[i].hi, 8);
            o += 24;
        }
    }
    memset(out + o, 0, padded - o);
    *len = padded;
    return 0;
}

int gz_twm_fb_decode(const uint8_t *pt, size_t len, gz_twm_fb *out)
{
    size_t o = 10, i, hl;
    memset(out, 0, sizeof *out);
    if (len < 10 || pt[0] != GZ_TWM_VERSION) return -1;
    out->j = get(pt + 1, 8);
    out->status = pt[9];
    if (out->status == GZ_TWM_FB_ENDED) return pad_ok(pt, o, len) ? 0 : -1;
    if (out->status != GZ_TWM_FB_LIVE || len - o < 32 + 4) return -1;
    memcpy(out->factory_id, pt + o, 32);
    o += 32;
    hl = (size_t)get(pt + o, 4);
    o += 4;
    if (hl > len - o) return -1;
    out->held = pt + o;
    out->held_len = hl;
    o += hl;
    if (len - o < 2) return -1;
    out->n_chan = (size_t)get(pt + o, 2);
    o += 2;
    if (out->n_chan > GZ_TWM_MAX_CHAN || out->n_chan * 24 > len - o) return -1;
    for (i = 0; i < out->n_chan; i++) {
        memcpy(out->chan[i].ref, pt + o, 8);
        out->chan[i].lo = get(pt + o + 8, 8);
        out->chan[i].hi = get(pt + o + 16, 8);
        o += 24;
    }
    return pad_ok(pt, o, len) ? 0 : -1;
}

int gz_twm_fb_seal(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t nonce[24], const gz_twm_fb *fb,
                   uint8_t **blob, size_t *len, uint8_t locator[16])
{
    uint8_t key[32], *pt;
    size_t cap = gz_twm_pad_size(10 + 32 + 4 + fb->held_len + 2 + fb->n_chan * 24), pl;
    *blob = NULL;
    if (!cap || !(pt = malloc(cap))) return -1;
    if (gz_twm_fb_encode(fb, pt, cap, &pl)) {
        free(pt);
        return -1;
    }
    *blob = malloc(GZ_TW_XNONCE_LEN + pl + GZ_TW_TAG_LEN);
    if (!*blob) {
        free(pt);
        return -1;
    }
    gz_tw_fb_key(root, tower_key, fb->j, key);
    gz_tw_fb_seal(key, nonce, pt, pl, *blob);
    gz_tw_fb_locator(root, tower_key, fb->j, locator);
    *len = GZ_TW_XNONCE_LEN + pl + GZ_TW_TAG_LEN;
    sodium_memzero(key, sizeof key);
    sodium_memzero(pt, pl);
    free(pt);
    return 0;
}

int gz_twm_fb_open(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, const uint8_t *blob, size_t len,
                   gz_twm_fb *out, uint8_t **pt)
{
    uint8_t key[32];
    size_t pl;
    *pt = NULL;
    if (len < GZ_TW_XNONCE_LEN + GZ_TW_TAG_LEN) return -1;
    pl = len - GZ_TW_XNONCE_LEN - GZ_TW_TAG_LEN;
    *pt = malloc(pl ? pl : 1);
    if (!*pt) return -1;
    gz_tw_fb_key(root, tower_key, j, key);
    if (gz_tw_fb_open(key, blob, len, *pt) || gz_twm_fb_decode(*pt, pl, out) || out->j != j) {
        sodium_memzero(key, sizeof key);
        free(*pt);
        *pt = NULL;
        return -1;
    }
    sodium_memzero(key, sizeof key);
    return 0;
}

/* ------------------------------------------------------ the backup blob (2.4) */

int gz_twm_bk_encode(const gz_twm_bk *b, uint8_t *out, size_t cap, size_t *len)
{
    size_t need, o = 0, i, padded;
    if (b->fixed_len > 4096 || b->n > GZ_TWM_MAX_ENTRIES || (b->n && !b->e) || (b->fixed_len && !b->fixed)) return -1;
    need = 1 + 8 + 32 + 4 + 2 + b->fixed_len + 4 + b->n * 40 + 8;
    padded = gz_twm_pad_size(need);
    if (!padded || cap < padded) return -1;
    out[o++] = GZ_TWM_VERSION;
    memcpy(out + o, b->ref, 8);
    o += 8;
    memcpy(out + o, b->factory_id, 32);
    o += 32;
    memcpy(out + o, b->channel, 4);
    o += 4;
    put(out + o, b->fixed_len, 2);
    o += 2;
    if (b->fixed_len) memcpy(out + o, b->fixed, b->fixed_len);
    o += b->fixed_len;
    put(out + o, b->n, 4);
    o += 4;
    for (i = 0; i < b->n; i++) {
        put(out + o, b->e[i].number, 8);
        memcpy(out + o + 8, b->e[i].secret, 32);
        o += 40;
    }
    put(out + o, b->highest, 8);
    o += 8;
    memset(out + o, 0, padded - o);
    *len = padded;
    return 0;
}

int gz_twm_bk_decode(const uint8_t *pt, size_t len, gz_twm_bk *out, gz_twm_secret_entry *entries, size_t cap)
{
    size_t o = 0, i, fl, n;
    memset(out, 0, sizeof *out);
    if (len < 1 + 8 + 32 + 4 + 2 || pt[0] != GZ_TWM_VERSION) return -1;
    o = 1;
    memcpy(out->ref, pt + o, 8);
    o += 8;
    memcpy(out->factory_id, pt + o, 32);
    o += 32;
    memcpy(out->channel, pt + o, 4);
    o += 4;
    fl = (size_t)get(pt + o, 2);
    o += 2;
    if (fl > 4096 || fl > len - o) return -1;
    out->fixed = pt + o;
    out->fixed_len = fl;
    o += fl;
    if (len - o < 4) return -1;
    n = (size_t)get(pt + o, 4);
    o += 4;
    if (n > GZ_TWM_MAX_ENTRIES || n > cap || n * 40 > len - o) return -1;
    for (i = 0; i < n; i++) {
        entries[i].number = get(pt + o, 8);
        memcpy(entries[i].secret, pt + o + 8, 32);
        o += 40;
    }
    out->n = n;
    out->e = entries;
    if (len - o < 8) return -1;
    out->highest = get(pt + o, 8);
    o += 8;
    return pad_ok(pt, o, len) ? 0 : -1;
}

int gz_twm_bk_seal(const uint8_t root[32], const uint8_t tower_key[33], uint64_t i, const gz_twm_bk *b,
                   uint8_t **blob, size_t *len, uint8_t locator[16])
{
    uint8_t key[32], *pt;
    size_t cap = gz_twm_pad_size(1 + 8 + 32 + 4 + 2 + b->fixed_len + 4 + b->n * 40 + 8), pl;
    *blob = NULL;
    if (!cap || !(pt = malloc(cap))) return -1;
    if (gz_twm_bk_encode(b, pt, cap, &pl) || !(*blob = malloc(pl + GZ_TW_TAG_LEN))) {
        free(pt);
        return -1;
    }
    gz_tw_backup_key(root, tower_key, b->ref, i, key);
    gz_tw_seal_zero(key, pt, pl, *blob);
    gz_tw_backup_locator(root, tower_key, b->ref, i, locator);
    *len = pl + GZ_TW_TAG_LEN;
    sodium_memzero(key, sizeof key);
    sodium_memzero(pt, pl);
    free(pt);
    return 0;
}

int gz_twm_bk_open(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8], uint64_t i,
                   const uint8_t *blob, size_t len, gz_twm_bk *out, gz_twm_secret_entry *entries, size_t cap,
                   uint8_t **pt)
{
    uint8_t key[32];
    *pt = NULL;
    if (len < GZ_TW_TAG_LEN || !(*pt = malloc(len))) return -1;
    gz_tw_backup_key(root, tower_key, ref, i, key);
    if (gz_tw_open_zero(key, blob, len, *pt) || gz_twm_bk_decode(*pt, len - GZ_TW_TAG_LEN, out, entries, cap) ||
        memcmp(out->ref, ref, 8)) {
        sodium_memzero(key, sizeof key);
        free(*pt);
        *pt = NULL;
        return -1;
    }
    sodium_memzero(key, sizeof key);
    return 0;
}

int gz_twm_scan(gz_twm_scan_state *st, int (*present)(void *ctx, uint64_t i), void *ctx, uint64_t *found, size_t cap)
{
    while (st->missing < GZ_TW_FB_GAP) {
        int r = present(ctx, st->i);
        if (r < 0) return GZ_TWM_SCAN_RETRY;   /* not answered: never counted as missing */
        if (r > 0) {
            if (st->n < cap) found[st->n] = st->i;
            st->n++;
            st->next = st->i + 1;
            st->missing = 0;
        } else {
            st->missing++;
        }
        st->i++;
    }
    return GZ_TWM_SCAN_DONE;
}

/* ---------------------------------------------------------------- sessions */

int gz_twm_session_open(gz_twm_session *s, struct gz_signer *sg, uint32_t t, const uint8_t tower_key[33],
                        uint32_t state_blob_size, gz_twm_session_journal_fn journal, void *journal_ctx)
{
    gz_twm_session_rec r;
    memset(s, 0, sizeof *s);
    if (!sg || !tower_key || !journal) return -1;
    if (gz_sg_tw_session_pub(sg, t, s->pub, NULL) != 0) {
        gz_twm_session_wipe(s);
        return -1;
    }
    memset(&r, 0, sizeof r);
    r.t = t;
    memcpy(r.tower_key, tower_key, 33);
    memcpy(r.pub, s->pub, 32);
    r.state_blob_size = state_blob_size;
    /* journalled before first use (signer-process.md 5.9) */
    if (journal(journal_ctx, &r) != 0) {
        gz_twm_session_wipe(s);
        return -1;
    }
    s->sg = sg;
    s->t = t;
    memcpy(s->tower_key, tower_key, 33);
    s->state_blob_size = state_blob_size;
    return 0;
}

int gz_twm_session_resume(gz_twm_session *s, struct gz_signer *sg, const gz_twm_session_rec *r)
{
    memset(s, 0, sizeof *s);
    if (!sg || !r) return -1;
    if (gz_sg_tw_session_pub(sg, r->t, s->pub, NULL) != 0 || memcmp(s->pub, r->pub, 32) != 0) {
        gz_twm_session_wipe(s);
        return -1;
    }
    s->sg = sg;
    s->t = r->t;
    memcpy(s->tower_key, r->tower_key, 33);
    s->state_blob_size = r->state_blob_size;
    return 0;
}

void gz_twm_session_wipe(gz_twm_session *s)
{
    sodium_memzero(s, sizeof *s);
}

/* One request's signature by the session key, in the signer (5.9). */
static int session_sign(const gz_twm_session *s, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])
{
    if (!s->sg) {
        memset(sig, 0, 64);
        return -1;
    }
    return gz_sg_tw_session_sign(s->sg, s->t, kind, pre, len, sig) == 0 ? 0 : -1;
}

int gz_twm_terms_ok(const gz_tww_msg *t, uint8_t network, uint32_t state_blob_size)
{
    if (t->kind != GZ_TWW_K_TERMS || t->network == 0 || t->network != network) return 1;
    if (t->max_blob < (uint64_t)state_blob_size + GZ_TW_TAG_LEN) return 2;
    if (network != 3 && t->max_retention < 52560) return 3;
    return 0;
}

static void msg_init(gz_tww_msg *m, uint16_t kind, const gz_twm_session *s)
{
    memset(m, 0, sizeof *m);
    m->kind = kind;
    memcpy(m->session, s->pub, 32);
    gz_tww_set(m, GZ_TWW_R_SESSION);
    gz_tww_set(m, GZ_TWW_R_SIGNATURE);
}

int gz_twm_req_open(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t network, gz_tww_msg *m)
{
    uint8_t pre[GZ_SG_TW_PRE_MAX];
    msg_init(m, GZ_TWW_K_SESSION_OPEN, s);
    m->state_blob_size = s->state_blob_size;
    m->network = network;
    gz_tww_set(m, GZ_TWW_R_STATE_BLOB_SIZE);
    gz_tww_set(m, GZ_TWW_R_NETWORK);
    (void)ctx;
    return session_sign(s, GZ_SG_TW_SESSION, pre, gz_tw_pre_session(s->tower_key, s->pub, s->state_blob_size, pre),
                         m->signature);
}

int gz_twm_req_store(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t kind, const uint8_t loc[16],
                     uint32_t retain_until, const uint8_t *blob, size_t len, gz_tww_msg *m)
{
    uint8_t h[32], pre[GZ_SG_TW_PRE_MAX];
    msg_init(m, GZ_TWW_K_STORE, s);
    memcpy(m->locator, loc, 16);
    m->retain_until = retain_until;
    m->blob_kind = kind;
    m->blob = blob;
    m->blob_len = len;
    gz_tww_set(m, GZ_TWW_R_LOCATOR);
    gz_tww_set(m, GZ_TWW_R_RETAIN_UNTIL);
    gz_tww_set(m, GZ_TWW_R_BLOB_KIND);
    gz_tww_set(m, GZ_TWW_R_BLOB);
    gz_tw_sha256(blob, len, h);
    (void)ctx;
    return session_sign(s, GZ_SG_TW_STORE, pre, gz_tw_pre_store(loc, kind, retain_until, h, pre), m->signature);
}

int gz_twm_req_extend(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                      uint32_t retain_until, gz_tww_msg *m)
{
    uint8_t pre[GZ_SG_TW_PRE_MAX];
    msg_init(m, GZ_TWW_K_EXTEND, s);
    memcpy(m->locator, loc, 16);
    m->retain_until = retain_until;
    gz_tww_set(m, GZ_TWW_R_LOCATOR);
    gz_tww_set(m, GZ_TWW_R_RETAIN_UNTIL);
    (void)ctx;
    return session_sign(s, GZ_SG_TW_EXTEND, pre, gz_tw_pre_extend(s->tower_key, s->pub, loc, retain_until, pre),
                         m->signature);
}

int gz_twm_req_check(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                     const uint8_t challenge[32], gz_tww_msg *m)
{
    uint8_t pre[GZ_SG_TW_PRE_MAX];
    msg_init(m, GZ_TWW_K_CHECK, s);
    memcpy(m->locator, loc, 16);
    memcpy(m->challenge, challenge, 32);
    gz_tww_set(m, GZ_TWW_R_LOCATOR);
    gz_tww_set(m, GZ_TWW_R_CHALLENGE);
    (void)ctx;
    return session_sign(s, GZ_SG_TW_QUERY, pre, gz_tw_pre_query(s->tower_key, s->pub, challenge, loc, pre),
                         m->signature);
}

int gz_twm_req_status(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t challenge[32],
                      gz_tww_msg *m)
{
    uint8_t pre[GZ_SG_TW_PRE_MAX], zero[16] = {0};
    msg_init(m, GZ_TWW_K_STATUS_REQUEST, s);
    memcpy(m->challenge, challenge, 32);
    gz_tww_set(m, GZ_TWW_R_CHALLENGE);
    (void)ctx;
    return session_sign(s, GZ_SG_TW_QUERY, pre, gz_tw_pre_query(s->tower_key, s->pub, challenge, zero, pre),
                         m->signature);
}

/* ----------------------------------------------------------------- answers */

static int rejected(const gz_tww_msg *ans, uint16_t want_kind, uint16_t *reason)
{
    if (ans->kind != GZ_TWW_K_REJECT) return 0;
    if (reason) *reason = ans->reason;
    return ans->request_kind == want_kind ? 1 : -1;
}

int gz_twm_check_stored(const secp256k1_context *ctx, const gz_twm_session *s, uint8_t kind, const uint8_t loc[16],
                        uint32_t retain_until, const uint8_t *blob, size_t len, const gz_tww_msg *ans,
                        gz_twm_ack *ack, uint16_t *reason)
{
    uint8_t h[32], d[32];
    if (ans->kind == GZ_TWW_K_REJECT) {
        if (reason) *reason = ans->reason;
        if (ans->request_kind == GZ_TWW_K_STORE || ans->request_kind == GZ_TWW_K_EXTEND) return GZ_TWM_REFUSED;
        return GZ_TWM_BAD;
    }
    memset(ack, 0, sizeof *ack);
    if (ans->kind != GZ_TWW_K_STORED) return GZ_TWM_BAD;
    gz_tw_sha256(blob, len, h);
    if (memcmp(ans->locator, loc, 16) || ans->blob_kind != kind || ans->retain_until != retain_until ||
        memcmp(ans->blob_hash, h, 32))
        return GZ_TWM_BAD;
    gz_tw_digest_ack(s->pub, loc, kind, retain_until, ans->start_height, h, d);
    if (gz_tw_verify_tower(ctx, s->tower_key, d, ans->tower_sig)) return GZ_TWM_BAD;
    memcpy(ack->locator, loc, 16);
    ack->kind = kind;
    ack->retain_until = retain_until;
    ack->start_height = ans->start_height;
    memcpy(ack->blob_hash, h, 32);
    memcpy(ack->sig, ans->tower_sig, 64);
    return GZ_TWM_OK;
}

int gz_twm_check_checked(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t loc[16],
                         const uint8_t challenge[32], const uint8_t *blob, size_t len, const gz_tww_msg *ans,
                         uint16_t *reason)
{
    uint8_t d[32], want[32], zero[32] = {0};
    crypto_hash_sha256_state st;
    if (rejected(ans, GZ_TWW_K_CHECK, reason)) return ans->request_kind == GZ_TWW_K_CHECK ? GZ_TWM_REFUSED : GZ_TWM_BAD;
    if (ans->kind != GZ_TWW_K_CHECKED || memcmp(ans->locator, loc, 16) || memcmp(ans->challenge, challenge, 32))
        return GZ_TWM_BAD;
    gz_tw_digest_check(s->pub, challenge, loc, ans->answer, d);
    if (gz_tw_verify_tower(ctx, s->tower_key, d, ans->tower_sig)) return GZ_TWM_BAD;
    if (!memcmp(ans->answer, zero, 32)) return GZ_TWM_NONE;
    crypto_hash_sha256_init(&st);
    crypto_hash_sha256_update(&st, challenge, 32);
    crypto_hash_sha256_update(&st, blob, (unsigned long long)len);
    crypto_hash_sha256_final(&st, want);
    return memcmp(want, ans->answer, 32) ? GZ_TWM_LOST : GZ_TWM_OK;
}

int gz_twm_check_status(const secp256k1_context *ctx, const gz_twm_session *s, const uint8_t challenge[32],
                        const gz_tww_msg *ans, uint32_t *tip_height, uint8_t tip_hash[32], uint32_t *blob_count,
                        uint16_t *reason)
{
    uint8_t d[32];
    if (rejected(ans, GZ_TWW_K_STATUS_REQUEST, reason))
        return ans->request_kind == GZ_TWW_K_STATUS_REQUEST ? GZ_TWM_REFUSED : GZ_TWM_BAD;
    if (ans->kind != GZ_TWW_K_STATUS || memcmp(ans->challenge, challenge, 32)) return GZ_TWM_BAD;
    gz_tw_digest_status(s->pub, challenge, ans->tip_height, ans->tip_hash, ans->blob_count, d);
    if (gz_tw_verify_tower(ctx, s->tower_key, d, ans->tower_sig)) return GZ_TWM_BAD;
    *tip_height = ans->tip_height;
    memcpy(tip_hash, ans->tip_hash, 32);
    *blob_count = ans->blob_count;
    return GZ_TWM_OK;
}

/* ------------------------------------------------------------------ ledger */

void gz_twm_ledger_init(gz_twm_ledger *l, gz_twm_journal_fn fn, void *ctx)
{
    memset(l, 0, sizeof *l);
    l->journal = fn;
    l->journal_ctx = ctx;
}

void gz_twm_ledger_free(gz_twm_ledger *l)
{
    size_t i;
    for (i = 0; i < l->n; i++) free(l->it[i].blob);
    free(l->it);
    memset(l, 0, sizeof *l);
}

gz_twm_item *gz_twm_ledger_find(gz_twm_ledger *l, const uint8_t loc[16])
{
    size_t i;
    for (i = 0; i < l->n; i++)
        if (!memcmp(l->it[i].locator, loc, 16)) return &l->it[i];
    return NULL;
}

static int journal(gz_twm_ledger *l, const gz_twm_jrec *r)
{
    return l->journal ? l->journal(l->journal_ctx, r) : 0;
}

static int add_item(gz_twm_ledger *l, const uint8_t loc[16], uint8_t kind, uint32_t retain, const uint8_t *blob,
                    size_t len)
{
    gz_twm_item *it;
    if (l->n == l->cap) {
        size_t nc = l->cap ? l->cap * 2 : 16;
        gz_twm_item *n = realloc(l->it, nc * sizeof *n);
        if (!n) return -1;
        l->it = n;
        l->cap = nc;
    }
    it = &l->it[l->n];
    memset(it, 0, sizeof *it);
    it->blob = malloc(len ? len : 1);
    if (!it->blob) return -1;
    memcpy(it->blob, blob, len);
    it->blob_len = len;
    memcpy(it->locator, loc, 16);
    it->kind = kind;
    it->retain_until = retain;
    l->n++;
    return 0;
}

int gz_twm_ledger_add(gz_twm_ledger *l, const uint8_t loc[16], uint8_t kind, uint32_t retain_until,
                      const uint8_t *blob, size_t len)
{
    gz_twm_jrec r;
    gz_twm_item *it = gz_twm_ledger_find(l, loc);
    if (it) return it->kind == kind && it->blob_len == len && !memcmp(it->blob, blob, len) ? 0 : -1;
    memset(&r, 0, sizeof r);
    r.type = GZ_TWM_J_ITEM;
    memcpy(r.locator, loc, 16);
    r.kind = kind;
    r.retain_until = retain_until;
    r.blob = blob;
    r.blob_len = len;
    if (journal(l, &r)) return -1;          /* journaled before it can be sent (2.4, A-L1) */
    return add_item(l, loc, kind, retain_until, blob, len);
}

int gz_twm_ledger_retain(gz_twm_ledger *l, const uint8_t loc[16], uint32_t retain_until)
{
    gz_twm_jrec r;
    gz_twm_item *it = gz_twm_ledger_find(l, loc);
    if (!it || retain_until < it->retain_until) return -1;
    if (retain_until == it->retain_until) return 0;
    memset(&r, 0, sizeof r);
    r.type = GZ_TWM_J_RETAIN;
    memcpy(r.locator, loc, 16);
    r.retain_until = retain_until;
    if (journal(l, &r)) return -1;
    it->retain_until = retain_until;
    it->next_ms = 0;
    it->tries = 0;
    return 0;
}

static int ack_fits(const gz_twm_item *it, const gz_twm_ack *a)
{
    uint8_t h[32];
    gz_tw_sha256(it->blob, it->blob_len, h);
    return a->kind == it->kind && a->retain_until == it->retain_until && !memcmp(a->blob_hash, h, 32);
}

int gz_twm_ledger_ack(gz_twm_ledger *l, const gz_twm_ack *a)
{
    gz_twm_jrec r;
    gz_twm_item *it = gz_twm_ledger_find(l, a->locator);
    if (!it || !ack_fits(it, a)) return -1;
    memset(&r, 0, sizeof r);
    r.type = GZ_TWM_J_ACK;
    memcpy(r.locator, a->locator, 16);
    r.ack = a;
    if (journal(l, &r)) return -1;          /* counted only once journaled (5) */
    it->ack = *a;
    it->acked = 1;
    return 0;
}

int gz_twm_ledger_replay(gz_twm_ledger *l, const gz_twm_jrec *r)
{
    gz_twm_item *it = gz_twm_ledger_find(l, r->locator);
    switch (r->type) {
    case GZ_TWM_J_ITEM:
        if (it) return -1;
        return add_item(l, r->locator, r->kind, r->retain_until, r->blob, r->blob_len);
    case GZ_TWM_J_RETAIN:
        if (!it || r->retain_until < it->retain_until) return -1;
        if (r->retain_until != it->retain_until) {
            it->retain_until = r->retain_until;
            it->acked = 0;
        }
        return 0;
    case GZ_TWM_J_ACK:
        if (!it || !r->ack || !ack_fits(it, r->ack)) return -1;
        it->ack = *r->ack;
        it->acked = 1;
        return 0;
    default: return -1;
    }
}

gz_twm_item *gz_twm_ledger_due(gz_twm_ledger *l, uint64_t now_ms)
{
    size_t i;
    for (i = 0; i < l->n; i++) {
        gz_twm_item *it = &l->it[i];
        int acked = it->acked && it->ack.retain_until == it->retain_until;
        if (acked || it->next_ms > now_ms) continue;
        {
            uint64_t wait = it->tries >= 12 ? 3600000u : (uint64_t)1000u << it->tries;
            if (wait > 3600000u) wait = 3600000u;
            it->next_ms = now_ms + wait;
            it->tries++;
        }
        return it;
    }
    return NULL;
}

int gz_twm_item_live(const gz_twm_item *it, uint32_t tip)
{
    return it->acked && it->ack.retain_until == it->retain_until && it->ack.retain_until >= tip;
}

size_t gz_twm_ledger_live(const gz_twm_ledger *l, uint32_t tip)
{
    size_t i, n = 0;
    for (i = 0; i < l->n; i++) n += gz_twm_item_live(&l->it[i], tip) ? 1 : 0;
    return n;
}

void gz_twm_ledger_resend_all(gz_twm_ledger *l)
{
    size_t i;
    for (i = 0; i < l->n; i++) {
        l->it[i].acked = 0;
        l->it[i].next_ms = 0;
        l->it[i].tries = 0;
    }
}

/* ---------------------------------------------------- liveness, counting */

gz_twm_state gz_twm_liveness(int status_rc, uint32_t tip_height, const uint8_t tip_hash[32], uint32_t blob_count,
                             uint32_t our_tip, int (*our_hash_at)(void *ctx, uint32_t h, uint8_t out[32]),
                             void *chain_ctx, size_t acked_live, int check_rc)
{
    uint8_t ours[32];
    if (status_rc != GZ_TWM_OK) return GZ_TWM_NOT_ANSWERING;
    if (check_rc == GZ_TWM_LOST || check_rc == GZ_TWM_NONE) return GZ_TWM_LOST_DATA;
    if (check_rc != GZ_TWM_OK) return GZ_TWM_NOT_ANSWERING;
    if (blob_count < acked_live) return GZ_TWM_LOST_DATA;
    if (tip_height > our_tip || our_tip - tip_height > 2) return GZ_TWM_BEHIND;
    if (!our_hash_at || our_hash_at(chain_ctx, tip_height, ours) || memcmp(ours, tip_hash, 32)) return GZ_TWM_BEHIND;
    return GZ_TWM_LIVE;
}

int gz_twm_counts(gz_twm_state st, int marked_host, const uint8_t tower_key[33], const uint8_t (*host_keys)[33],
                  size_t n_host_keys)
{
    size_t i;
    if (st != GZ_TWM_LIVE || marked_host) return 0;
    for (i = 0; i < n_host_keys; i++)
        if (!memcmp(host_keys[i] + 1, tower_key + 1, 32)) return 0;   /* the same x: the same key either parity */
    return 1;
}

uint32_t gz_twm_watch_by(uint32_t watch_by, const uint32_t *retain, size_t n)
{
    size_t i;
    uint32_t w = watch_by;
    int have = watch_by != 0;   /* 0 is "none", never a date: a candidate of 0 is kept as such (rev2nd196 F4) */
    for (i = 0; i < n; i++) {
        uint32_t c = retain[i] > 144 ? retain[i] - 144 : 0;
        if (!have || c < w) w = c;
        have = 1;
    }
    return w;
}

gz_twm_light gz_twm_last_heard(uint64_t last_heard, uint64_t now, uint64_t interval)
{
    uint64_t age;
    if (last_heard == 0) return GZ_TWM_GREY;
    if (last_heard >= now) return GZ_TWM_GREEN;
    age = now - last_heard;
    if (age <= interval && age <= 86400u) return GZ_TWM_GREEN;
    return age <= 86400u ? GZ_TWM_AMBER : GZ_TWM_RED;
}
