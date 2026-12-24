/* The tower's session and store engine (spec/watchtower.md 2, 3, 5, 6, 11;
 * TB-L5, TB-L6). Pure: durability comes through the persist callback. */
#include "gazpacho/tower.h"

#include <stdlib.h>
#include <string.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>

/* ------------------------------------------------------------ a small map */

/* An empty slot holds EMPTY; any other value, -1 included, occupies its
 * slot, so a key whose list became empty never breaks another key's probe. */
#define EMPTY INT64_MIN

typedef gz_tw_map map;   /* tower.h: keys of keylen bytes, vals EMPTY in an empty slot */

static uint64_t h64(const uint8_t *k, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    size_t i;
    for (i = 0; i < n; i++) h = (h ^ k[i]) * 1099511628211ull;
    return h;
}

static int map_init(map *m, size_t keylen)
{
    size_t i;
    m->keylen = keylen;
    m->cap = 64;
    m->used = 0;
    m->keys = calloc(m->cap, keylen);
    m->vals = malloc(m->cap * sizeof *m->vals);
    if (!m->keys || !m->vals) return -1;
    for (i = 0; i < m->cap; i++) m->vals[i] = EMPTY;
    return 0;
}

static void map_free(map *m)
{
    free(m->keys);
    free(m->vals);
}

static size_t map_slot(const map *m, const uint8_t *k)
{
    size_t i = (size_t)h64(k, m->keylen) & (m->cap - 1);
    while (m->vals[i] != EMPTY && memcmp(m->keys + i * m->keylen, k, m->keylen) != 0) i = (i + 1) & (m->cap - 1);
    return i;
}

static int64_t map_get(const map *m, const uint8_t *k)
{
    int64_t v = m->vals[map_slot(m, k)];
    return v == EMPTY ? -1 : v;
}

static int map_put(map *m, const uint8_t *k, int64_t v)
{
    size_t i;
    if ((m->used + 1) * 2 > m->cap) {
        map n;
        size_t j;
        n.keylen = m->keylen;
        n.cap = m->cap * 2;
        n.used = 0;
        n.keys = calloc(n.cap, n.keylen);
        n.vals = malloc(n.cap * sizeof *n.vals);
        if (!n.keys || !n.vals) {
            map_free(&n);
            return -1;
        }
        for (j = 0; j < n.cap; j++) n.vals[j] = EMPTY;
        for (j = 0; j < m->cap; j++)
            if (m->vals[j] != EMPTY) {
                size_t s = map_slot(&n, m->keys + j * m->keylen);
                memcpy(n.keys + s * n.keylen, m->keys + j * m->keylen, n.keylen);
                n.vals[s] = m->vals[j];
                n.used++;
            }
        map_free(m);
        *m = n;
    }
    i = map_slot(m, k);
    if (m->vals[i] == EMPTY) {
        memcpy(m->keys + i * m->keylen, k, m->keylen);
        m->used++;
    }
    m->vals[i] = v;
    return 0;
}

int gz_tw_map_init(gz_tw_map *m, size_t keylen)
{
    return map_init(m, keylen);
}

void gz_tw_map_free(gz_tw_map *m)
{
    map_free(m);
}

int64_t gz_tw_map_get(const gz_tw_map *m, const uint8_t *k)
{
    return map_get(m, k);
}

int gz_tw_map_put(gz_tw_map *m, const uint8_t *k, int64_t v)
{
    return v < -1 ? -1 : map_put(m, k, v);
}

void gz_tw_map_clear(gz_tw_map *m)
{
    size_t i;
    for (i = 0; i < m->cap; i++) m->vals[i] = EMPTY;
    m->used = 0;
}

/* ----------------------------------------------------- a heap of heights
 *
 * The blobs by retain_until and the sessions by the block they expire at
 * empty, so a block's expiry visits only what is due (reviews rev381a M4 and
 * P-b, rev381b M-1 and M-4): a key may be stale (lower than the item's
 * date now, after an extend or a session opened again); the item is looked
 * at when its key comes due and put back if it is not. */
typedef struct hent {
    uint32_t key;
    size_t idx;
} hent;

typedef struct heap {
    hent *v;
    size_t n, cap;
} heap;

static void heap_push(heap *h, uint32_t key, size_t idx)
{
    size_t i;
    if (h->n == h->cap) {
        size_t nc = h->cap ? h->cap * 2 : 64;
        hent *nv = realloc(h->v, nc * sizeof *nv);
        if (!nv) abort();
        h->v = nv;
        h->cap = nc;
    }
    i = h->n++;
    while (i > 0) {
        size_t up = (i - 1) / 2;
        if (h->v[up].key <= key) break;
        h->v[i] = h->v[up];
        i = up;
    }
    h->v[i].key = key;
    h->v[i].idx = idx;
}

static hent heap_pop(heap *h)
{
    hent top = h->v[0], last = h->v[--h->n];
    size_t i = 0;
    for (;;) {
        size_t c = 2 * i + 1;
        if (c >= h->n) break;
        if (c + 1 < h->n && h->v[c + 1].key < h->v[c].key) c++;
        if (h->v[c].key >= last.key) break;
        h->v[i] = h->v[c];
        i = c;
    }
    if (h->n) h->v[i] = last;
    return top;
}

static void list_push(size_t **v, size_t *n, size_t *cap, size_t x)
{
    if (*n == *cap) {
        size_t nc = *cap ? *cap * 2 : 64;
        size_t *nv = realloc(*v, nc * sizeof *nv);
        if (!nv) abort();
        *v = nv;
        *cap = nc;
    }
    (*v)[(*n)++] = x;
}

/* ---------------------------------------------------------------- engine */

typedef struct sess {
    uint8_t pk[32];
    uint32_t state_blob_size;
    uint32_t opened;
    uint8_t addr[16], prefix[16];
    uint32_t n_blobs;
    uint8_t alive;
    uint8_t used;          /* has held a blob: never forgotten as empty */
} sess;

typedef struct blob {
    uint32_t sess;
    uint8_t kind;
    uint8_t alive;
    uint8_t pinned;        /* armed: held past retain_until until its ladders stop (E5) */
    uint8_t inheap;        /* has an entry in the expiry heap */
    uint8_t parked;        /* pinned and past retain_until when its entry came due: in parkq, not the heap */
    uint8_t locator[16];
    uint32_t retain_until;
    uint32_t start_height;
    uint8_t hash[32];
    uint8_t *data;
    size_t len;
    int64_t next;          /* the next blob under the same locator, any session */
    int64_t prev;          /* the one before it, -1 for the first: an unlink is O(1) (review P-b) */
} blob;

struct gz_tw_engine {
    secp256k1_context *ctx;
    const gz_sg_tw_key *key;   /* borrowed: signer/ holds the secret */
    uint8_t tower_key[33];
    gz_tw_terms terms;
    gz_tw_persist_fn persist;
    void *persist_ctx;
    uint32_t tip;
    uint8_t tip_hash[32];
    sess *s;
    size_t ns, cap_s;
    blob *b;
    size_t nb, cap_b;
    size_t live_blobs;
    uint64_t bytes;
    map by_pk;        /* session key -> session index */
    map by_loc;       /* locator -> first blob index */
    map by_sl;        /* session index and locator -> its blob (a store, extend, delete or check is O(1)) */
    map per_addr;     /* address -> live sessions */
    map per_prefix;   /* prefix -> live sessions */
    heap xh;          /* blobs by retain_until */
    heap sh;          /* sessions by the block they expire at if still empty */
    size_t *parkq;    /* parked blobs, for gz_tw_engine_unpin_unheld */
    size_t nparkq, cap_parkq;
    size_t *ready;    /* blobs found due by advance(), dropped by the next expiry */
    size_t nready, cap_ready;
};

static void be32(uint32_t v, uint8_t *p)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* ---- digests (3.2, 5, 6) */

size_t gz_tw_pre_session(const uint8_t tower_key[33], const uint8_t session[32], uint32_t size, uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, tower_key, 33);
    memcpy(p + 33, session, 32);
    be32(size, p + 65);
    return 33 + 32 + 4;
}

void gz_tw_digest_session(const uint8_t tower_key[33], const uint8_t session[32], uint32_t size, uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-session", p, gz_tw_pre_session(tower_key, session, size, p), out);
}

size_t gz_tw_pre_store(const uint8_t locator[16], uint8_t kind, uint32_t retain_until, const uint8_t blob_hash[32],
                        uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, locator, 16);
    p[16] = kind;
    be32(retain_until, p + 17);
    memcpy(p + 21, blob_hash, 32);
    return 16 + 1 + 4 + 32;
}

void gz_tw_digest_store(const uint8_t locator[16], uint8_t kind, uint32_t retain_until, const uint8_t blob_hash[32],
                        uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-store", p, gz_tw_pre_store(locator, kind, retain_until, blob_hash, p), out);
}

size_t gz_tw_pre_extend(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint32_t retain_until, uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, tower_key, 33);
    memcpy(p + 33, session, 32);
    memcpy(p + 65, locator, 16);
    be32(retain_until, p + 81);
    return 33 + 32 + 16 + 4;
}

void gz_tw_digest_extend(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint32_t retain_until, uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-extend", p, gz_tw_pre_extend(tower_key, session, locator, retain_until, p), out);
}

size_t gz_tw_pre_delete(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, tower_key, 33);
    memcpy(p + 33, session, 32);
    memcpy(p + 65, locator, 16);
    return 33 + 32 + 16;
}

void gz_tw_digest_delete(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t locator[16],
                         uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-delete", p, gz_tw_pre_delete(tower_key, session, locator, p), out);
}

size_t gz_tw_pre_query(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t challenge[32],
                        const uint8_t locator[16], uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, tower_key, 33);
    memcpy(p + 33, session, 32);
    memcpy(p + 65, challenge, 32);
    memcpy(p + 97, locator, 16);
    return 33 + 32 + 32 + 16;
}

void gz_tw_digest_query(const uint8_t tower_key[33], const uint8_t session[32], const uint8_t challenge[32],
                        const uint8_t locator[16], uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-query", p, gz_tw_pre_query(tower_key, session, challenge, locator, p), out);
}

size_t gz_tw_pre_ack(const uint8_t session[32], const uint8_t locator[16], uint8_t kind, uint32_t retain_until,
                      uint32_t start_height, const uint8_t blob_hash[32], uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, session, 32);
    memcpy(p + 32, locator, 16);
    p[48] = kind;
    be32(retain_until, p + 49);
    be32(start_height, p + 53);
    memcpy(p + 57, blob_hash, 32);
    return 32 + 16 + 1 + 4 + 4 + 32;
}

void gz_tw_digest_ack(const uint8_t session[32], const uint8_t locator[16], uint8_t kind, uint32_t retain_until,
                      uint32_t start_height, const uint8_t blob_hash[32], uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-ack", p, gz_tw_pre_ack(session, locator, kind, retain_until, start_height, blob_hash, p), out);
}

size_t gz_tw_pre_check(const uint8_t session[32], const uint8_t challenge[32], const uint8_t locator[16],
                        const uint8_t answer[32], uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, session, 32);
    memcpy(p + 32, challenge, 32);
    memcpy(p + 64, locator, 16);
    memcpy(p + 80, answer, 32);
    return 32 + 32 + 16 + 32;
}

void gz_tw_digest_check(const uint8_t session[32], const uint8_t challenge[32], const uint8_t locator[16],
                        const uint8_t answer[32], uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-check", p, gz_tw_pre_check(session, challenge, locator, answer, p), out);
}

size_t gz_tw_pre_status(const uint8_t session[32], const uint8_t challenge[32], uint32_t tip_height,
                         const uint8_t tip_hash[32], uint32_t blob_count, uint8_t p[GZ_SG_TW_PRE_MAX])
{
    memcpy(p, session, 32);
    memcpy(p + 32, challenge, 32);
    be32(tip_height, p + 64);
    memcpy(p + 68, tip_hash, 32);
    be32(blob_count, p + 100);
    return 32 + 32 + 4 + 32 + 4;
}

void gz_tw_digest_status(const uint8_t session[32], const uint8_t challenge[32], uint32_t tip_height,
                         const uint8_t tip_hash[32], uint32_t blob_count, uint8_t out[32])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    gz_tw_tagged("gazpacho/tower-status", p, gz_tw_pre_status(session, challenge, tip_height, tip_hash, blob_count, p), out);
}

/* ---- BIP 340: signing is signer/'s (gazpacho/signer_tower.h, WT-8); verifying is here */

int gz_tw_verify(const secp256k1_context *ctx, const uint8_t xonly[32], const uint8_t digest[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    if (!secp256k1_xonly_pubkey_parse(ctx, &pk, xonly)) return -1;
    return secp256k1_schnorrsig_verify(ctx, sig, digest, 32, &pk) ? 0 : -1;
}

int gz_tw_verify_tower(const secp256k1_context *ctx, const uint8_t tower_key[33], const uint8_t digest[32],
                       const uint8_t sig[64])
{
    /* the x-only form of the static key: its x coordinate (1) */
    if (tower_key[0] != 2 && tower_key[0] != 3) return -1;
    return gz_tw_verify(ctx, tower_key + 1, digest, sig);
}

static int sess_verify(const gz_tw_engine *e, const uint8_t session[32], const uint8_t digest[32],
                       const uint8_t sig[64])
{
    return gz_tw_verify(e->ctx, session, digest, sig);
}

static void tower_sign(const gz_tw_engine *e, gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])
{
    if (gz_sg_tw_sign(e->key, kind, pre, len, sig)) abort();
}

/* ---- life */

gz_tw_engine *gz_tw_engine_new(const gz_sg_tw_key *tower_key, const gz_tw_terms *terms, gz_tw_persist_fn persist,
                               void *persist_ctx)
{
    gz_tw_engine *e;
    /* 1 signet, 2 testnet, 3 regtest: mainnet (0) is refused while Gazpacho refuses it */
    if (!terms || terms->network < 1 || terms->network > 3) return NULL;
    if (gz_sg_tw_key_role(tower_key) != GZ_SG_TW_ROLE_TOWER) return NULL;
    if (sodium_init() < 0) return NULL;
    e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    e->key = tower_key;
    if (!e->ctx || gz_sg_tw_key_pubkeys(tower_key, NULL, e->tower_key) ||
        map_init(&e->by_pk, 32) || map_init(&e->by_loc, 16) || map_init(&e->by_sl, 20) ||
        map_init(&e->per_addr, 16) ||
        map_init(&e->per_prefix, 16)) {
        gz_tw_engine_free(e);
        return NULL;
    }
    e->terms = *terms;
    e->persist = persist;
    e->persist_ctx = persist_ctx;
    return e;
}

void gz_tw_engine_free(gz_tw_engine *e)
{
    size_t i;
    if (!e) return;
    for (i = 0; i < e->nb; i++) free(e->b[i].data);
    free(e->b);
    free(e->s);
    map_free(&e->by_pk);
    map_free(&e->by_loc);
    map_free(&e->by_sl);
    map_free(&e->per_addr);
    map_free(&e->per_prefix);
    free(e->xh.v);
    free(e->sh.v);
    free(e->parkq);
    free(e->ready);
    if (e->ctx) secp256k1_context_destroy(e->ctx);
    free(e);
}

void gz_tw_engine_tower_key(const gz_tw_engine *e, uint8_t out[33])
{
    memcpy(out, e->tower_key, 33);
}

const gz_tw_terms *gz_tw_engine_terms(const gz_tw_engine *e)
{
    return &e->terms;
}

void gz_tw_engine_set_tip(gz_tw_engine *e, uint32_t height, const uint8_t hash[32])
{
    e->tip = height;
    if (hash) memcpy(e->tip_hash, hash, 32);
}

size_t gz_tw_engine_sessions(const gz_tw_engine *e)
{
    size_t i, n = 0;
    for (i = 0; i < e->ns; i++) n += e->s[i].alive;
    return n;
}

size_t gz_tw_engine_blobs(const gz_tw_engine *e)
{
    return e->live_blobs;
}

uint64_t gz_tw_engine_bytes(const gz_tw_engine *e)
{
    return e->bytes;
}

static int64_t find_sess(const gz_tw_engine *e, const uint8_t pk[32])
{
    int64_t i = map_get(&e->by_pk, pk);
    return (i >= 0 && e->s[i].alive) ? i : -1;
}

static void sl_key(uint32_t si, const uint8_t loc[16], uint8_t k[20])
{
    memcpy(k, &si, sizeof si);
    memcpy(k + 4, loc, 16);
}

/* O(1), not a walk of every session's blobs under the locator (a store, and
 * a restart's replay of N blobs under one locator, were quadratic). */
static int64_t find_blob(const gz_tw_engine *e, uint32_t si, const uint8_t loc[16])
{
    uint8_t k[20];
    int64_t i;
    sl_key(si, loc, k);
    i = map_get(&e->by_sl, k);
    if (i >= 0 && e->b[i].alive && e->b[i].sess == si) return i;
    return -1;
}

static int live(const gz_tw_engine *e, const blob *b)
{
    /* kept until the tip passes retain_until (2.5), or while armed (E5) */
    return b->alive && (b->pinned || b->retain_until >= e->tip);
}

static void count_adj(map *m, const uint8_t k[16], int d)
{
    int64_t v = map_get(m, k);
    if (v < 0) v = 0;
    v += d;
    if (v < 0) v = 0;
    if (map_put(m, k, v)) abort();
}

static int64_t count_of(const map *m, const uint8_t k[16])
{
    int64_t v = map_get(m, k);
    return v < 0 ? 0 : v;
}

static int add_session(gz_tw_engine *e, const uint8_t pk[32], uint32_t size, uint32_t opened, const uint8_t addr[16],
                       const uint8_t prefix[16])
{
    int64_t old = map_get(&e->by_pk, pk);
    sess *s;
    if (old >= 0) {
        s = &e->s[old];   /* a session forgotten when empty, opened again */
    } else {
        if (e->ns == e->cap_s) {
            size_t nc = e->cap_s ? e->cap_s * 2 : 16;
            sess *ns = realloc(e->s, nc * sizeof *ns);
            if (!ns) return -1;
            e->s = ns;
            e->cap_s = nc;
        }
        s = &e->s[e->ns];
        memset(s, 0, sizeof *s);
        if (map_put(&e->by_pk, pk, (int64_t)e->ns)) return -1;
        e->ns++;
    }
    memcpy(s->pk, pk, 32);
    s->state_blob_size = size;
    s->opened = opened;
    memcpy(s->addr, addr, 16);
    memcpy(s->prefix, prefix, 16);
    s->alive = 1;
    s->used = 0;
    count_adj(&e->per_addr, addr, 1);
    count_adj(&e->per_prefix, prefix, 1);
    {
        uint64_t due = (uint64_t)opened + e->terms.empty_session_expiry;
        heap_push(&e->sh, due > 0xffffffffu ? 0xffffffffu : (uint32_t)due, (size_t)(s - e->s));
    }
    return 0;
}

static int64_t add_blob(gz_tw_engine *e, uint32_t si, uint8_t kind, const uint8_t loc[16], uint32_t retain,
                        uint32_t start, const uint8_t *data, size_t len)
{
    blob *b;
    int64_t head;
    if (e->nb == e->cap_b) {
        size_t nc = e->cap_b ? e->cap_b * 2 : 64;
        blob *nbp = realloc(e->b, nc * sizeof *nbp);
        if (!nbp) return -1;
        e->b = nbp;
        e->cap_b = nc;
    }
    b = &e->b[e->nb];
    memset(b, 0, sizeof *b);
    b->data = malloc(len ? len : 1);
    if (!b->data) return -1;
    memcpy(b->data, data, len);
    b->len = len;
    b->sess = si;
    b->kind = kind;
    b->alive = 1;
    memcpy(b->locator, loc, 16);
    b->retain_until = retain;
    b->start_height = start;
    gz_tw_sha256(data, len, b->hash);
    head = map_get(&e->by_loc, loc);
    b->next = head;
    b->prev = -1;
    if (map_put(&e->by_loc, loc, (int64_t)e->nb)) {
        free(b->data);
        return -1;
    }
    if (head >= 0) e->b[head].prev = (int64_t)e->nb;
    {
        uint8_t k[20];
        sl_key(si, loc, k);
        if (map_put(&e->by_sl, k, (int64_t)e->nb)) abort();
    }
    heap_push(&e->xh, retain, e->nb);
    b->inheap = 1;
    e->s[si].n_blobs++;
    e->s[si].used = 1;
    e->live_blobs++;
    e->bytes += len;
    return (int64_t)e->nb++;
}

static void drop_blob(gz_tw_engine *e, int64_t i)
{
    blob *b = &e->b[i];
    if (!b->alive) return;
    /* unlink from its locator's list, in O(1) (review P-b: a walk per blob made an expiry of many blobs under
       one locator quadratic) */
    if (b->prev >= 0) e->b[b->prev].next = b->next;
    else if (map_put(&e->by_loc, b->locator, b->next)) abort();
    if (b->next >= 0) e->b[b->next].prev = b->prev;
    {
        uint8_t k[20];
        sl_key(b->sess, b->locator, k);
        if (map_put(&e->by_sl, k, -1)) abort();
    }
    b->alive = 0;
    e->s[b->sess].n_blobs--;
    e->live_blobs--;
    e->bytes -= b->len;
    free(b->data);
    b->data = NULL;
}

static int do_persist(gz_tw_engine *e, const gz_tw_persist_rec *r)
{
    return e->persist ? e->persist(e->persist_ctx, r) : 0;
}

static void make_ack(const gz_tw_engine *e, const blob *b, gz_tw_ack *ack)
{
    uint8_t pre[GZ_SG_TW_PRE_MAX];
    if (!ack) return;
    memcpy(ack->locator, b->locator, 16);
    ack->kind = b->kind;
    ack->retain_until = b->retain_until;
    ack->start_height = b->start_height;
    memcpy(ack->blob_hash, b->hash, 32);
    tower_sign(e, GZ_SG_TW_ACK, pre,
               gz_tw_pre_ack(e->s[b->sess].pk, b->locator, b->kind, b->retain_until, b->start_height, b->hash, pre),
               ack->sig);
}

/* ---- requests */

int gz_tw_session_open(gz_tw_engine *e, const uint8_t session[32], uint32_t state_blob_size, const uint8_t sig[64],
                       const uint8_t addr[16], const uint8_t prefix[16])
{
    uint8_t d[32];
    gz_tw_persist_rec r;
    int64_t si;
    gz_tw_digest_session(e->tower_key, session, state_blob_size, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    if (state_blob_size == 0 || state_blob_size % 1024 != 0) return GZ_TW_R_WRONG_SIZE;
    if ((uint64_t)state_blob_size + GZ_TW_TAG_LEN > e->terms.max_blob) return GZ_TW_R_TOO_LARGE;
    si = find_sess(e, session);
    if (si >= 0) return e->s[si].state_blob_size == state_blob_size ? GZ_TW_OK : GZ_TW_R_WRONG_SIZE;
    /* admission (E6): a reserve kept for existing sessions, caps per address and prefix */
    if (e->bytes > e->terms.storage_budget || e->terms.storage_budget - e->bytes < e->terms.storage_reserve)
        return GZ_TW_R_QUOTA_FULL;
    if (count_of(&e->per_addr, addr) >= e->terms.max_sessions_per_addr) return GZ_TW_R_QUOTA_FULL;
    if (count_of(&e->per_prefix, prefix) >= e->terms.max_sessions_per_prefix) return GZ_TW_R_QUOTA_FULL;
    memset(&r, 0, sizeof r);
    r.kind = GZ_TW_P_SESSION;
    memcpy(r.session, session, 32);
    r.state_blob_size = state_blob_size;
    r.opened_height = e->tip;
    memcpy(r.addr, addr, 16);
    memcpy(r.prefix, prefix, 16);
    if (do_persist(e, &r)) return GZ_TW_R_STORAGE;
    if (add_session(e, session, state_blob_size, e->tip, addr, prefix)) abort();
    return GZ_TW_OK;
}

int gz_tw_store(gz_tw_engine *e, const uint8_t session[32], uint8_t kind, const uint8_t locator[16],
                uint32_t retain_until, const uint8_t *data, size_t len, const uint8_t sig[64], gz_tw_ack *ack)
{
    uint8_t h[32], d[32];
    int64_t si, bi;
    gz_tw_persist_rec r;
    si = find_sess(e, session);
    if (si < 0) return GZ_TW_R_UNKNOWN_SESSION;
    if (kind != GZ_TW_BLOB_STATE && kind != GZ_TW_BLOB_BACKUP) return GZ_TW_R_BAD_REQUEST;
    if (len > e->terms.max_blob) return GZ_TW_R_TOO_LARGE;
    if (kind == GZ_TW_BLOB_STATE && len != (size_t)e->s[si].state_blob_size + GZ_TW_TAG_LEN) return GZ_TW_R_WRONG_SIZE;
    gz_tw_sha256(data, len, h);
    gz_tw_digest_store(locator, kind, retain_until, h, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    if ((uint64_t)retain_until > (uint64_t)e->tip + e->terms.max_retention) return GZ_TW_R_RETENTION_TOO_LONG;
    if (retain_until <= e->tip) return GZ_TW_R_RETENTION_LOWERED;
    bi = find_blob(e, (uint32_t)si, locator);
    if (bi >= 0) {
        blob *b = &e->b[bi];
        /* a resend under a held locator of the same session (2.1) */
        if (b->kind != kind || b->len != len || memcmp(b->hash, h, 32) != 0) return GZ_TW_R_DIFFERENT_BLOB;
        if (retain_until > b->retain_until) {
            memset(&r, 0, sizeof r);
            r.kind = GZ_TW_P_EXTEND;
            memcpy(r.session, session, 32);
            memcpy(r.locator, locator, 16);
            r.retain_until = retain_until;
            if (do_persist(e, &r)) return GZ_TW_R_STORAGE;
            b->retain_until = retain_until;
        }
        make_ack(e, b, ack);
        return GZ_TW_OK;
    }
    /* quotas: per session and the whole budget; never a cap per locator (11) */
    if (e->s[si].n_blobs >= e->terms.max_blobs_per_session) return GZ_TW_R_QUOTA_FULL;
    if (e->bytes + len > e->terms.storage_budget) return GZ_TW_R_QUOTA_FULL;
    memset(&r, 0, sizeof r);
    r.kind = GZ_TW_P_STORE;
    memcpy(r.session, session, 32);
    memcpy(r.locator, locator, 16);
    r.blob_kind = kind;
    r.retain_until = retain_until;
    r.start_height = e->tip;
    r.blob = data;
    r.blob_len = len;
    if (do_persist(e, &r)) return GZ_TW_R_STORAGE;   /* acknowledged only once durable (5) */
    bi = add_blob(e, (uint32_t)si, kind, locator, retain_until, e->tip, data, len);
    if (bi < 0) abort();
    make_ack(e, &e->b[bi], ack);
    return GZ_TW_OK;
}

int gz_tw_extend(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16], uint32_t retain_until,
                 const uint8_t sig[64], gz_tw_ack *ack)
{
    uint8_t d[32];
    int64_t si, bi;
    gz_tw_persist_rec r;
    si = find_sess(e, session);
    if (si < 0) return GZ_TW_R_UNKNOWN_SESSION;
    gz_tw_digest_extend(e->tower_key, session, locator, retain_until, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    bi = find_blob(e, (uint32_t)si, locator);
    if (bi < 0 || !live(e, &e->b[bi])) return GZ_TW_R_NOT_FOUND;
    if (retain_until < e->b[bi].retain_until) return GZ_TW_R_RETENTION_LOWERED;
    if ((uint64_t)retain_until > (uint64_t)e->tip + e->terms.max_retention) return GZ_TW_R_RETENTION_TOO_LONG;
    if (retain_until > e->b[bi].retain_until) {
        memset(&r, 0, sizeof r);
        r.kind = GZ_TW_P_EXTEND;
        memcpy(r.session, session, 32);
        memcpy(r.locator, locator, 16);
        r.retain_until = retain_until;
        if (do_persist(e, &r)) return GZ_TW_R_STORAGE;
        e->b[bi].retain_until = retain_until;
    }
    make_ack(e, &e->b[bi], ack);
    return GZ_TW_OK;
}

int gz_tw_delete(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16], const uint8_t sig[64])
{
    uint8_t d[32];
    int64_t si, bi;
    gz_tw_persist_rec r;
    si = find_sess(e, session);
    if (si < 0) return GZ_TW_R_UNKNOWN_SESSION;
    gz_tw_digest_delete(e->tower_key, session, locator, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    bi = find_blob(e, (uint32_t)si, locator);
    if (bi < 0) return GZ_TW_R_NOT_FOUND;
    memset(&r, 0, sizeof r);
    r.kind = GZ_TW_P_DELETE;
    memcpy(r.session, session, 32);
    memcpy(r.locator, locator, 16);
    if (do_persist(e, &r)) return GZ_TW_R_STORAGE;
    drop_blob(e, bi);
    return GZ_TW_OK;
}

int gz_tw_check_blob(gz_tw_engine *e, const uint8_t session[32], const uint8_t locator[16],
                     const uint8_t challenge[32], const uint8_t sig[64], uint8_t answer[32], uint8_t tower_sig[64])
{
    uint8_t d[32], pre[GZ_SG_TW_PRE_MAX];
    int64_t si, bi;
    si = find_sess(e, session);
    if (si < 0) return GZ_TW_R_UNKNOWN_SESSION;
    gz_tw_digest_query(e->tower_key, session, challenge, locator, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    bi = find_blob(e, (uint32_t)si, locator);
    if (bi >= 0 && live(e, &e->b[bi])) {
        /* over the bytes themselves: a stored hash cannot answer a fresh challenge (6) */
        crypto_hash_sha256_state st;
        crypto_hash_sha256_init(&st);
        crypto_hash_sha256_update(&st, challenge, 32);
        crypto_hash_sha256_update(&st, e->b[bi].data, (unsigned long long)e->b[bi].len);
        crypto_hash_sha256_final(&st, answer);
    } else {
        memset(answer, 0, 32);
    }
    tower_sign(e, GZ_SG_TW_CHECK, pre, gz_tw_pre_check(session, challenge, locator, answer, pre), tower_sig);
    return GZ_TW_OK;
}

int gz_tw_status(gz_tw_engine *e, const uint8_t session[32], const uint8_t challenge[32], const uint8_t sig[64],
                 uint32_t *tip_height, uint8_t tip_hash[32], uint32_t *blob_count, uint8_t tower_sig[64])
{
    static const uint8_t zero16[16];
    uint8_t d[32], pre[GZ_SG_TW_PRE_MAX];
    int64_t si;
    size_t i;
    uint32_t n = 0;
    si = find_sess(e, session);
    if (si < 0) return GZ_TW_R_UNKNOWN_SESSION;
    gz_tw_digest_query(e->tower_key, session, challenge, zero16, d);
    if (sess_verify(e, session, d, sig)) return GZ_TW_R_BAD_SIGNATURE;
    for (i = 0; i < e->nb; i++)
        if (e->b[i].sess == (uint32_t)si && live(e, &e->b[i])) n++;
    *tip_height = e->tip;
    memcpy(tip_hash, e->tip_hash, 32);
    *blob_count = n;
    tower_sign(e, GZ_SG_TW_STATUS, pre, gz_tw_pre_status(session, challenge, e->tip, e->tip_hash, n, pre), tower_sig);
    return GZ_TW_OK;
}

size_t gz_tw_backup_read(const gz_tw_engine *e, const uint8_t locator[16],
                         void (*fn)(void *ctx, const uint8_t *blob, size_t len), void *ctx)
{
    int64_t i = map_get(&e->by_loc, locator);
    size_t n = 0;
    for (; i >= 0; i = e->b[i].next) {
        const blob *b = &e->b[i];
        /* kind 2 only: a state blob is never returned nor its presence told (2.4) */
        if (b->kind != GZ_TW_BLOB_BACKUP || !live(e, b)) continue;
        if (fn) fn(ctx, b->data, b->len);
        n++;
    }
    return n;
}

/* An entry in the expiry heap for blob i, unless it has one. */
static void xpush(gz_tw_engine *e, size_t i)
{
    blob *b = &e->b[i];
    if (b->inheap || !b->alive) return;
    heap_push(&e->xh, b->retain_until, i);
    b->inheap = 1;
}

static void set_pinned(gz_tw_engine *e, size_t i, int on)
{
    blob *b = &e->b[i];
    b->pinned = on ? 1 : 0;
    if (!on && b->parked) {
        b->parked = 0;
        xpush(e, i);
    }
}

/* A retain_until the tip has passed (2.5): the one place the expiry's boundary is drawn. */
static int past(const gz_tw_engine *e, uint32_t retain_until)
{
    return retain_until < e->tip;
}

/* Every blob whose expiry entry is due at the tip, with those found due
 * before and not yet dropped: back in the heap at its retain_until now if
 * that is not past; parked if pinned (E5); else kept ready for the expiry.
 * Visits only the entries due (review rev381a M4). */
static void advance(gz_tw_engine *e)
{
    size_t k, keep = 0;
    while (e->xh.n && past(e, e->xh.v[0].key)) {
        hent t = heap_pop(&e->xh);
        e->b[t.idx].inheap = 0;
        list_push(&e->ready, &e->nready, &e->cap_ready, t.idx);
    }
    for (k = 0; k < e->nready; k++) {
        size_t i = e->ready[k];
        blob *b = &e->b[i];
        if (!b->alive || b->inheap || b->parked) continue;
        if (!past(e, b->retain_until)) {
            xpush(e, i);   /* extended, or stored again, since its entry was made */
        } else if (b->pinned) {
            b->parked = 1;
            list_push(&e->parkq, &e->nparkq, &e->cap_parkq, i);
        } else {
            e->ready[keep++] = i;
        }
    }
    e->nready = keep;
}

int gz_tw_engine_replay(gz_tw_engine *e, const gz_tw_persist_rec *r)
{
    int64_t si, bi;
    switch (r->kind) {
    case GZ_TW_P_SESSION:
        if (find_sess(e, r->session) >= 0) return -1;
        if (add_session(e, r->session, r->state_blob_size, r->opened_height, r->addr, r->prefix)) return -1;
        if (r->used) e->s[find_sess(e, r->session)].used = 1;
        return 0;
    case GZ_TW_P_STORE:
        si = find_sess(e, r->session);
        if (si < 0 || find_blob(e, (uint32_t)si, r->locator) >= 0) return -1;
        return add_blob(e, (uint32_t)si, r->blob_kind, r->locator, r->retain_until, r->start_height, r->blob,
                        r->blob_len) < 0
                   ? -1
                   : 0;
    case GZ_TW_P_EXTEND:
        si = find_sess(e, r->session);
        if (si < 0 || (bi = find_blob(e, (uint32_t)si, r->locator)) < 0) return -1;
        if (r->retain_until > e->b[bi].retain_until) e->b[bi].retain_until = r->retain_until;
        return 0;
    case GZ_TW_P_DELETE:
        si = find_sess(e, r->session);
        if (si < 0 || (bi = find_blob(e, (uint32_t)si, r->locator)) < 0) return -1;
        drop_blob(e, bi);
        return 0;
    case GZ_TW_P_ARM:
    case GZ_TW_P_DISARM:
        si = find_sess(e, r->session);
        if (si < 0 || (bi = find_blob(e, (uint32_t)si, r->locator)) < 0) return -1;
        set_pinned(e, (size_t)bi, r->kind == GZ_TW_P_ARM);
        return 0;
    default:
        return -1;
    }
}

int gz_tw_engine_pin(gz_tw_engine *e, uint64_t blob_id, int on)
{
    gz_tw_persist_rec r;
    blob *b;
    if (blob_id >= e->nb) return -1;
    b = &e->b[blob_id];
    if (!b->alive || b->kind != GZ_TW_BLOB_STATE) return -1;
    if (b->pinned == (on ? 1 : 0)) return 0;
    memset(&r, 0, sizeof r);
    r.kind = on ? GZ_TW_P_ARM : GZ_TW_P_DISARM;
    memcpy(r.session, e->s[b->sess].pk, 32);
    memcpy(r.locator, b->locator, 16);
    if (do_persist(e, &r)) return -1;
    set_pinned(e, (size_t)blob_id, on);
    return 0;
}

int gz_tw_engine_retain(const gz_tw_engine *e, uint64_t blob_id, uint32_t *retain_until)
{
    if (blob_id >= e->nb || !e->b[blob_id].alive) return -1;
    *retain_until = e->b[blob_id].retain_until;
    return 0;
}

int gz_tw_engine_blob_prefix(const gz_tw_engine *e, uint64_t blob_id, uint8_t prefix[16])
{
    if (blob_id >= e->nb) return -1;
    memcpy(prefix, e->s[e->b[blob_id].sess].prefix, 16);
    return 0;
}

/* Looks only at the parked blobs (pinned, past retain_until), each in O(1)
 * when held() is (review rev381a M4: it scanned every blob, and held()
 * every armed one). */
size_t gz_tw_engine_unpin_unheld(gz_tw_engine *e, uint32_t since, int (*held)(void *ctx, uint64_t blob_id),
                                 void *ctx)
{
    size_t k, keep = 0, n = 0;
    if ((uint64_t)e->tip <= (uint64_t)since + GZ_TW_PIN_UNSEEN) return 0;
    advance(e);
    for (k = 0; k < e->nparkq; k++) {
        size_t i = e->parkq[k];
        blob *b = &e->b[i];
        if (!b->parked) continue;   /* unpinned since: back in the heap */
        if (b->alive && b->pinned && b->retain_until < e->tip && !held(ctx, i) && gz_tw_engine_pin(e, i, 0) == 0) {
            n++;
            continue;
        }
        if (!b->alive || !b->pinned || b->retain_until >= e->tip) {
            /* gone, or extended while parked: its entry goes back to the heap */
            b->parked = 0;
            xpush(e, i);
            continue;
        }
        e->parkq[keep++] = i;   /* held by a scheduler, or the pin could not be undone: looked at again */
    }
    e->nparkq = keep;
    return n;
}

/* Visits only the blobs and sessions whose date is due (reviews rev381a M4
 * and P-b, rev381b M-4). */
size_t gz_tw_engine_expire(gz_tw_engine *e)
{
    size_t k, n = 0;
    advance(e);
    for (k = 0; k < e->nready; k++) {   /* each alive, unpinned and past its retain_until, as advance() left it */
        drop_blob(e, (int64_t)e->ready[k]);
        n++;
    }
    e->nready = 0;
    while (e->sh.n && e->sh.v[0].key <= e->tip) {
        sess *s = &e->s[heap_pop(&e->sh).idx];
        if (s->alive && !s->used && e->tip >= s->opened &&
            e->tip - s->opened >= e->terms.empty_session_expiry) {
            s->alive = 0;
            count_adj(&e->per_addr, s->addr, -1);
            count_adj(&e->per_prefix, s->prefix, -1);
        }
    }
    return n;
}

int gz_tw_engine_has_locator(const gz_tw_engine *e, const uint8_t loc[16])
{
    int64_t i = map_get(&e->by_loc, loc);
    for (; i >= 0; i = e->b[i].next)
        if (e->b[i].kind == GZ_TW_BLOB_STATE && live(e, &e->b[i])) return 1;
    return 0;
}

size_t gz_tw_engine_match(const gz_tw_engine *e, const uint8_t txid[32], gz_tw_match_fn fn, void *ctx)
{
    uint8_t loc[16];
    int64_t i;
    size_t n = 0;
    gz_tw_state_locator(txid, loc);
    for (i = map_get(&e->by_loc, loc); i >= 0; i = e->b[i].next) {
        const blob *b = &e->b[i];
        if (b->kind != GZ_TW_BLOB_STATE || !live(e, b)) continue;
        if (fn) fn(ctx, e->s[b->sess].pk, (uint64_t)i, b->data, b->len);
        n++;
    }
    return n;
}

int gz_tw_engine_export(const gz_tw_engine *e, int (*fn)(void *ctx, const gz_tw_persist_rec *rec), void *ctx)
{
    size_t i;
    int r;
    gz_tw_persist_rec rec;
    for (i = 0; i < e->ns; i++) {
        const sess *s = &e->s[i];
        if (!s->alive) continue;
        memset(&rec, 0, sizeof rec);
        rec.kind = GZ_TW_P_SESSION;
        memcpy(rec.session, s->pk, 32);
        rec.state_blob_size = s->state_blob_size;
        rec.opened_height = s->opened;
        memcpy(rec.addr, s->addr, 16);
        memcpy(rec.prefix, s->prefix, 16);
        rec.used = s->used;
        if ((r = fn(ctx, &rec)) != 0) return r;
    }
    for (i = 0; i < e->nb; i++) {
        const blob *b = &e->b[i];
        if (!live(e, b) || !e->s[b->sess].alive) continue;
        memset(&rec, 0, sizeof rec);
        rec.kind = GZ_TW_P_STORE;
        memcpy(rec.session, e->s[b->sess].pk, 32);
        memcpy(rec.locator, b->locator, 16);
        rec.blob_kind = b->kind;
        rec.retain_until = b->retain_until;
        rec.start_height = b->start_height;
        rec.blob = b->data;
        rec.blob_len = b->len;
        if ((r = fn(ctx, &rec)) != 0) return r;
        if (b->pinned) {
            memset(&rec, 0, sizeof rec);
            rec.kind = GZ_TW_P_ARM;
            memcpy(rec.session, e->s[b->sess].pk, 32);
            memcpy(rec.locator, b->locator, 16);
            if ((r = fn(ctx, &rec)) != 0) return r;
        }
    }
    return 0;
}
