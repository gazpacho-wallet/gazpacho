/* Discovery, piece 2: the direct queries of design C (spec/discovery.md 3,
 * 6.1, 6.3 to 6.5, 14). See gazpacho/query.h. */
#include "gazpacho/query.h"
#include <string.h>
#include "disc_internal.h"

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)(v >> 32));
    put32(p + 4, (uint32_t)v);
}

static int all_zero(const uint8_t *p, size_t n)
{
    uint8_t acc = 0;
    size_t i;
    for (i = 0; i < n; i++) acc |= p[i];
    return acc == 0;
}

/* ------------------------------------------------------------ the bit */

gz_disc_err_t gz_disc_feature_set(uint8_t *f, size_t *n, size_t cap)
{
    size_t len, add;
    if (!f || !n) return GZ_DISC_E_ARGUMENT;
    len = *n < GZ_DISC_FEATURE_BYTES ? GZ_DISC_FEATURE_BYTES : *n;
    if (len > cap) return GZ_DISC_E_ARGUMENT;
    add = len - *n;
    if (add) {
        memmove(f + add, f, *n);
        memset(f, 0, add);
    }
    *n = len;
    f[len - 1 - GZ_DISC_FEATURE_BIT / 8] |= (uint8_t)(1u << (GZ_DISC_FEATURE_BIT % 8));
    return GZ_DISC_OK;
}

static int bit_set(const uint8_t *f, size_t n, unsigned b)
{
    return n > b / 8 && (f[n - 1 - b / 8] >> (b % 8)) & 1u;
}

int gz_disc_feature_has(const uint8_t *f, size_t n)
{
    if (!f) return 0;
    return bit_set(f, n, GZ_DISC_FEATURE_BIT) || bit_set(f, n, GZ_DISC_FEATURE_BIT - 1);
}

/* ------------------------------------------------------------ the table */

gz_disc_err_t gz_disc_native_check(uint16_t kind, const uint8_t scope[32], gz_disc_side_t at)
{
    gz_disc_side_t to;
    if (!scope) return GZ_DISC_E_ARGUMENT;
    switch (kind) {
    case GZ_DISC_KIND_INDEX_REQ: case GZ_DISC_KIND_LISTING_REQ: to = GZ_DISC_AT_HOST; break;
    case GZ_DISC_KIND_INDEX: case GZ_DISC_KIND_LISTING: to = GZ_DISC_AT_ASKER; break;
    default: return GZ_DISC_E_KIND;
    }
    if (!all_zero(scope, 32)) return GZ_DISC_E_SCOPE;
    if (at != to) return GZ_DISC_E_DIRECTION;
    return GZ_DISC_OK;
}

/* ------------------------------------------------------------ records */

/* The next record of a canonical stream: types strictly increasing, nothing
 * after record 240 once `sig_last` is set. */
typedef struct {
    const uint8_t *b;
    size_t n, at;
    uint64_t last;
    int first, after_sig;
} walk_t;

static gz_disc_err_t walk_next(walk_t *w, uint64_t *type, size_t *start, const uint8_t **v, size_t *len)
{
    gz_disc_err_t e = gz_disc_tlv_next(w->b, w->n, &w->at, type, start, v, len);
    if (e != GZ_DISC_OK) return e;
    if (!w->first && *type <= w->last) return GZ_DISC_E_ORDER;
    if (w->after_sig) return GZ_DISC_E_AFTER_SIG;
    w->first = 0;
    w->last = *type;
    return GZ_DISC_OK;
}

static void walk_init(walk_t *w, const uint8_t *b, size_t n)
{
    w->b = b; w->n = n; w->at = 0; w->last = 0; w->first = 1; w->after_sig = 0;
}

gz_disc_err_t gz_disc_index_req_build(const gz_disc_index_req_t *q, uint8_t *out, size_t cap, size_t *len)
{
    size_t at;
    if (!q || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (q->has_profiles && (q->profiles & 0xf8u)) return GZ_DISC_E_ARGUMENT;
    at = gz_disc_tlv_put(out, 0, cap, 2, q->chain, 32);
    if (at && q->has_profiles) at = gz_disc_tlv_put(out, at, cap, 3, &q->profiles, 1);
    if (!at) return GZ_DISC_E_ARGUMENT;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_index_req_parse(const uint8_t *b, size_t n, gz_disc_index_req_t *out)
{
    walk_t w;
    uint64_t t;
    size_t st, len;
    const uint8_t *v;
    int seen = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_INDEX_REQ_MAX) return GZ_DISC_E_TOO_LONG;
    walk_init(&w, b, n);
    while (w.at < w.n) {
        if ((e = walk_next(&w, &t, &st, &v, &len)) != GZ_DISC_OK) return e;
        if (t == 2) {
            if (len != 32) return GZ_DISC_E_LENGTH;
            memcpy(out->chain, v, 32);
            seen = 1;
        } else if (t == 3) {
            if (len != 1 || (v[0] & 0xf8u)) return GZ_DISC_E_LENGTH;
            out->profiles = v[0];
            out->has_profiles = 1;
        } else if (t % 2 == 0) {
            return GZ_DISC_E_UNKNOWN_EVEN;
        }
    }
    return seen ? GZ_DISC_OK : GZ_DISC_E_MISSING;
}

gz_disc_err_t gz_disc_index_parse(const uint8_t *b, size_t n, gz_disc_index_t *out)
{
    walk_t w;
    uint64_t t;
    size_t st, len, sig_at = 0, i;
    const uint8_t *v;
    unsigned seen = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_INDEX_MAX) return GZ_DISC_E_TOO_LONG;
    walk_init(&w, b, n);
    while (w.at < w.n) {
        if ((e = walk_next(&w, &t, &st, &v, &len)) != GZ_DISC_OK) return e;
        switch (t) {
        case 2:
            if (len != 32) return GZ_DISC_E_LENGTH;
            memcpy(out->chain, v, 32); seen |= 1u << 1;
            break;
        case 4:
            if (len != 33) return GZ_DISC_E_LENGTH;
            memcpy(out->host_key, v, 33); seen |= 1u << 2;
            break;
        case 6:
            if (len != 4) return GZ_DISC_E_LENGTH;
            out->as_of_height = be32(v); seen |= 1u << 3;
            break;
        case 8:
            if (len % GZ_DISC_ENTRY_LEN != 0 || len / GZ_DISC_ENTRY_LEN > GZ_DISC_ENTRIES_MAX) return GZ_DISC_E_ENTRIES;
            out->n_entries = (uint8_t)(len / GZ_DISC_ENTRY_LEN);
            for (i = 0; i < out->n_entries; i++) {
                const uint8_t *p = v + i * GZ_DISC_ENTRY_LEN;
                gz_disc_entry_hint_t *h = &out->entries[i];
                memcpy(h->outer_digest, p, 32);
                h->deadline = be64(p + 32);
                h->profile = p[40];
                h->channel_sat = be64(p + 41);
                /* distinct digests, increasing */
                if (i > 0 && memcmp(out->entries[i - 1].outer_digest, h->outer_digest, 32) >= 0) return GZ_DISC_E_ENTRIES;
            }
            break;
        case 10:
            return GZ_DISC_E_RESERVED;
        case 240:
            if (len != 64) return GZ_DISC_E_LENGTH;
            memcpy(out->sig, v, 64); sig_at = st; seen |= 1u << 7;
            w.after_sig = 1;
            break;
        default:
            if (t % 2 == 0) return GZ_DISC_E_UNKNOWN_EVEN;
        }
    }
    if ((seen & 0x8eu) != 0x8eu) return GZ_DISC_E_MISSING;   /* 2, 4, 6 and 240 */
    gz_disc_th("gazpacho/index", b, sig_at, out->digest);
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_index_prepare(const uint8_t chain[32], const uint8_t host_key[33], uint32_t as_of,
                                    const gz_disc_entry_hint_t *entries, size_t n_entries, uint8_t *out,
                                    size_t cap, size_t *body_len, uint8_t digest[32])
{
    gz_disc_entry_hint_t s[GZ_DISC_ENTRIES_MAX];
    uint8_t ev[GZ_DISC_ENTRIES_MAX * GZ_DISC_ENTRY_LEN], h[4];
    size_t i, j, at;
    if (!chain || !host_key || (n_entries && !entries) || !out || !body_len || !digest) return GZ_DISC_E_ARGUMENT;
    *body_len = 0;
    if (n_entries > GZ_DISC_ENTRIES_MAX) return GZ_DISC_E_ARGUMENT;
    /* sorted by digest, an insertion sort; a repeated digest is refused */
    for (i = 0; i < n_entries; i++) {
        j = i;
        while (j > 0 && memcmp(entries[i].outer_digest, s[j - 1].outer_digest, 32) < 0) {
            s[j] = s[j - 1];
            j--;
        }
        s[j] = entries[i];
    }
    for (i = 1; i < n_entries; i++)
        if (memcmp(s[i - 1].outer_digest, s[i].outer_digest, 32) == 0) return GZ_DISC_E_ARGUMENT;
    for (i = 0; i < n_entries; i++) {
        uint8_t *p = ev + i * GZ_DISC_ENTRY_LEN;
        memcpy(p, s[i].outer_digest, 32);
        put64(p + 32, s[i].deadline);
        p[40] = s[i].profile;
        put64(p + 41, s[i].channel_sat);
    }
    put32(h, as_of);
    at = gz_disc_tlv_put(out, 0, cap, 2, chain, 32);
    if (at) at = gz_disc_tlv_put(out, at, cap, 4, host_key, 33);
    if (at) at = gz_disc_tlv_put(out, at, cap, 6, h, 4);
    if (at) at = gz_disc_tlv_put(out, at, cap, 8, ev, n_entries * GZ_DISC_ENTRY_LEN);
    if (!at || cap - at < 66 || at + 66 > GZ_DISC_INDEX_MAX) return GZ_DISC_E_ARGUMENT;
    gz_disc_th("gazpacho/index", out, at, digest);
    *body_len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_index_seal(uint8_t *buf, size_t cap, size_t body_len, const uint8_t sig[64],
                                 const gz_tree_crypto_t *crypto, size_t *len)
{
    gz_disc_index_t x;
    size_t at;
    if (!buf || !sig || !crypto || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    at = gz_disc_tlv_put(buf, body_len, cap, 240, sig, 64);
    if (!at || gz_disc_index_parse(buf, at, &x) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
    if (!gz_disc_verify(crypto, x.digest, x.host_key, sig)) return GZ_DISC_E_SIG_IN;
    *len = at;
    return GZ_DISC_OK;
}

/* A message of one record `type`: unknown odd records skipped, none even,
 * within `max` bytes. */
static gz_disc_err_t one_record(const uint8_t *b, size_t n, size_t max, uint64_t type, const uint8_t **v,
                                size_t *len)
{
    walk_t w;
    uint64_t t;
    size_t st, l;
    const uint8_t *x;
    int seen = 0;
    gz_disc_err_t e;
    if (n > max) return GZ_DISC_E_TOO_LONG;
    walk_init(&w, b, n);
    while (w.at < w.n) {
        if ((e = walk_next(&w, &t, &st, &x, &l)) != GZ_DISC_OK) return e;
        if (t == type) { *v = x; *len = l; seen = 1; }
        else if (t % 2 == 0) return GZ_DISC_E_UNKNOWN_EVEN;
    }
    return seen ? GZ_DISC_OK : GZ_DISC_E_MISSING;
}

gz_disc_err_t gz_disc_index_msg_build(const uint8_t *index, size_t n, uint8_t *out, size_t cap, size_t *len)
{
    size_t at;
    if (!index || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (n < 1 || n > GZ_DISC_INDEX_MAX) return GZ_DISC_E_ARGUMENT;
    if (!(at = gz_disc_tlv_put(out, 0, cap, 2, index, n))) return GZ_DISC_E_ARGUMENT;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_index_msg_parse(const uint8_t *b, size_t n, const uint8_t **index, size_t *index_len)
{
    gz_disc_err_t e;
    if (!b || !index || !index_len) return GZ_DISC_E_ARGUMENT;
    *index = NULL;
    *index_len = 0;
    if ((e = one_record(b, n, GZ_DISC_INDEX_MSG_MAX, 2, index, index_len)) != GZ_DISC_OK) return e;
    if (*index_len < 1 || *index_len > GZ_DISC_INDEX_MAX) return GZ_DISC_E_LENGTH;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_listing_req_build(const gz_disc_listing_req_t *q, uint8_t *out, size_t cap, size_t *len)
{
    size_t at;
    if (!q || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    at = gz_disc_tlv_put(out, 0, cap, 2, q->chain, 32);
    if (at) at = gz_disc_tlv_put(out, at, cap, 4, q->outer_digest, 32);
    if (!at) return GZ_DISC_E_ARGUMENT;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_listing_req_parse(const uint8_t *b, size_t n, gz_disc_listing_req_t *out)
{
    walk_t w;
    uint64_t t;
    size_t st, len;
    const uint8_t *v;
    unsigned seen = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_LISTING_REQ_MAX) return GZ_DISC_E_TOO_LONG;
    walk_init(&w, b, n);
    while (w.at < w.n) {
        if ((e = walk_next(&w, &t, &st, &v, &len)) != GZ_DISC_OK) return e;
        if (t == 2 || t == 4) {
            if (len != 32) return GZ_DISC_E_LENGTH;
            memcpy(t == 2 ? out->chain : out->outer_digest, v, 32);
            seen |= t == 2 ? 1u : 2u;
        } else if (t % 2 == 0) {
            return GZ_DISC_E_UNKNOWN_EVEN;
        }
    }
    return seen == 3u ? GZ_DISC_OK : GZ_DISC_E_MISSING;
}

static int answer_len_ok(uint64_t t, size_t len)
{
    switch (t) {
    case GZ_DISC_ANS_LISTING: return len >= 1 && len <= GZ_DISC_LISTING_MAX;
    case GZ_DISC_ANS_UNKNOWN: return len == 32;
    case GZ_DISC_ANS_WITHDRAWN: return len >= 1 && len <= GZ_DISC_WITHDRAWAL_MAX;
    case GZ_DISC_ANS_TOO_LARGE: return len == 2;
    }
    return 0;
}

gz_disc_err_t gz_disc_answer_build(gz_disc_ans_kind_t kind, const uint8_t *v, size_t vlen, uint8_t *out,
                                   size_t cap, size_t *len)
{
    size_t at;
    if (!v || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (!answer_len_ok((uint64_t)kind, vlen)) return GZ_DISC_E_ARGUMENT;
    if (!(at = gz_disc_tlv_put(out, 0, cap, (uint8_t)kind, v, vlen))) return GZ_DISC_E_ARGUMENT;
    *len = at;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_answer_parse(const uint8_t *b, size_t n, gz_disc_answer_t *out)
{
    walk_t w;
    uint64_t t;
    size_t st, len;
    const uint8_t *v;
    int count = 0;
    gz_disc_err_t e;
    if (!b || !out) return GZ_DISC_E_ARGUMENT;
    memset(out, 0, sizeof *out);
    if (n > GZ_DISC_ANSWER_MAX) return GZ_DISC_E_TOO_LONG;
    walk_init(&w, b, n);
    while (w.at < w.n) {
        if ((e = walk_next(&w, &t, &st, &v, &len)) != GZ_DISC_OK) return e;
        if (t == 2 || t == 4 || t == 6 || t == 8) {
            if (!answer_len_ok(t, len)) return GZ_DISC_E_LENGTH;
            count++;
            out->kind = (gz_disc_ans_kind_t)t;
            out->rec = v;
            out->rec_len = len;
            if (t == 4) memcpy(out->digest, v, 32);
            if (t == 8) out->too_large = (uint16_t)((v[0] << 8) | v[1]);
        } else if (t % 2 == 0) {
            return GZ_DISC_E_UNKNOWN_EVEN;
        }
    }
    if (count != 1) {
        memset(out, 0, sizeof *out);
        return GZ_DISC_E_ONE_OF;
    }
    return GZ_DISC_OK;
}

/* ------------------------------------------------------------ the host */

gz_disc_err_t gz_disc_host_init(gz_disc_host_t *h, const gz_disc_ctx_t *ctx, const uint8_t host_key[33])
{
    if (!h || !ctx || !ctx->crypto || !host_key) return GZ_DISC_E_ARGUMENT;
    memset(h, 0, sizeof *h);
    if (memcmp(ctx->chain, gz_terms_signet(), 32) != 0) return GZ_DISC_E_CHAIN;
    if (!gz_disc_point_ok(ctx->crypto, host_key)) return GZ_DISC_E_ARGUMENT;
    h->ctx = *ctx;
    memcpy(h->host_key, host_key, 33);
    return GZ_DISC_OK;
}

static int host_wd_find(const gz_disc_host_t *h, const uint8_t id[32])
{
    int i;
    for (i = 0; i < (int)h->n_wd; i++)
        if (memcmp(h->wd[i].listing_id, id, 32) == 0) return i;
    return -1;
}

static int host_lobby_find(const gz_disc_host_t *h, const uint8_t id[32])
{
    int i;
    for (i = 0; i < (int)h->n_lobbies; i++)
        if (memcmp(h->lobbies[i].outer_digest, id, 32) == 0) return i;
    return -1;
}

static void host_lobby_drop(gz_disc_host_t *h, int i)
{
    h->n_lobbies--;
    if (i != (int)h->n_lobbies) h->lobbies[i] = h->lobbies[h->n_lobbies];
    memset(&h->lobbies[h->n_lobbies], 0, sizeof h->lobbies[0]);
}

static void host_wd_drop(gz_disc_host_t *h, int i)
{
    h->n_wd--;
    if (i != (int)h->n_wd) h->wd[i] = h->wd[h->n_wd];
    memset(&h->wd[h->n_wd], 0, sizeof h->wd[0]);
}

gz_disc_err_t gz_disc_host_list(gz_disc_host_t *h, const uint8_t *listing, size_t n)
{
    gz_disc_listing_t l;
    gz_terms_outer_t o;
    gz_disc_host_lobby_t *x;
    gz_disc_err_t e;
    int i;
    if (!h || !listing) return GZ_DISC_E_ARGUMENT;
    if ((e = gz_disc_listing_parse(listing, n, &l)) != GZ_DISC_OK) return e;
    if (memcmp(l.host_key, h->host_key, 33) != 0) return GZ_DISC_E_WRONG_HOST;
    if (gz_terms_parse_outer(l.outer, l.outer_len, &o) != GZ_TERMS_OK) return GZ_DISC_E_OUTER;
    if (memcmp(o.host_key, h->host_key, 33) != 0) return GZ_DISC_E_HOST_KEY;
    if (memcmp(o.chain, h->ctx.chain, 32) != 0) return GZ_DISC_E_CHAIN;
    if (o.profile == 4) return GZ_DISC_E_CIRCLE;
    if (!gz_disc_verify(h->ctx.crypto, l.listing_digest, l.host_key, l.sig)) return GZ_DISC_E_SIG;
    if (host_wd_find(h, l.listing_id) >= 0) return GZ_DISC_E_WITHDRAWN;
    i = host_lobby_find(h, l.listing_id);
    if (i < 0) {
        if (h->n_lobbies == GZ_DISC_HOST_LOBBIES) return GZ_DISC_E_FULL;
        i = h->n_lobbies++;
    }
    x = &h->lobbies[i];
    memset(x, 0, sizeof *x);
    memcpy(x->outer_digest, l.listing_id, 32);
    memcpy(x->b, listing, n);
    x->len = (uint16_t)n;
    x->start_height = l.start_height;
    x->expiry_height = l.expiry_height;
    memcpy(x->hint.outer_digest, l.listing_id, 32);
    x->hint.deadline = o.deadline;
    x->hint.profile = o.profile;
    x->hint.channel_sat = o.channel_sat;
    return GZ_DISC_OK;
}

void gz_disc_host_unlist(gz_disc_host_t *h, const uint8_t outer_digest[32])
{
    int i;
    if (!h || !outer_digest) return;
    if ((i = host_lobby_find(h, outer_digest)) >= 0) host_lobby_drop(h, i);
}

/* W2 on the host's side: a withdrawal is served until withdrawn_height + 1,014. */
static void host_wd_expire(gz_disc_host_t *h, uint32_t tip)
{
    int i = 0;
    while (i < (int)h->n_wd) {
        if ((uint64_t)tip >= (uint64_t)h->wd[i].withdrawn_height + GZ_DISC_WD_KEEP) host_wd_drop(h, i);
        else i++;
    }
}

gz_disc_err_t gz_disc_host_withdraw(gz_disc_host_t *h, const uint8_t *withdrawal, size_t n, uint32_t tip)
{
    gz_disc_withdrawal_t w;
    gz_disc_host_wd_t *x;
    gz_disc_err_t e;
    int i;
    if (!h || !withdrawal) return GZ_DISC_E_ARGUMENT;
    if ((e = gz_disc_withdrawal_check(withdrawal, n, &h->ctx, tip, &w)) != GZ_DISC_OK) return e;
    if (memcmp(w.host_key, h->host_key, 33) != 0) return GZ_DISC_E_WRONG_HOST;
    host_wd_expire(h, tip);
    gz_disc_host_unlist(h, w.listing_id);
    i = host_wd_find(h, w.listing_id);
    if (i >= 0 && h->wd[i].withdrawn_height >= w.withdrawn_height) return GZ_DISC_OK;
    if (i < 0) {
        if (h->n_wd == GZ_DISC_HOST_WD) {
            int j, old = 0;
            for (j = 1; j < (int)h->n_wd; j++)
                if (h->wd[j].withdrawn_height < h->wd[old].withdrawn_height) old = j;
            host_wd_drop(h, old);
        }
        i = h->n_wd++;
    }
    x = &h->wd[i];
    memset(x, 0, sizeof *x);
    memcpy(x->listing_id, w.listing_id, 32);
    x->withdrawn_height = w.withdrawn_height;
    memcpy(x->b, withdrawal, n);
    x->len = (uint16_t)n;
    return GZ_DISC_OK;
}

static int lobby_live(const gz_disc_host_lobby_t *x, uint32_t tip, uint64_t now)
{
    return tip < x->expiry_height && now < x->hint.deadline;
}

/* A5's order between two lobbies: the later start, then the smaller digest. */
static int lobby_before(const gz_disc_host_lobby_t *a, const gz_disc_host_lobby_t *b)
{
    if (a->start_height != b->start_height) return a->start_height > b->start_height;
    return memcmp(a->outer_digest, b->outer_digest, 32) < 0;
}

gz_disc_err_t gz_disc_host_index_prepare(const gz_disc_host_t *h, uint32_t as_of, uint64_t now, uint8_t *out,
                                         size_t cap, size_t *body_len, uint8_t digest[32])
{
    gz_disc_entry_hint_t e[GZ_DISC_ENTRIES_MAX];
    size_t n = 0, i, j;
    if (!h || !out || !body_len || !digest) return GZ_DISC_E_ARGUMENT;
    /* H1: listed, Open (the program lists only those), live; the 4 latest starts */
    for (i = 0; i < h->n_lobbies; i++) {
        size_t rank = 0;
        if (!lobby_live(&h->lobbies[i], as_of, now)) continue;
        for (j = 0; j < h->n_lobbies; j++)
            if (j != i && lobby_live(&h->lobbies[j], as_of, now) && lobby_before(&h->lobbies[j], &h->lobbies[i])) rank++;
        if (rank < GZ_DISC_ENTRIES_MAX) e[n++] = h->lobbies[i].hint;
    }
    return gz_disc_index_prepare(h->ctx.chain, h->host_key, as_of, e, n, out, cap, body_len, digest);
}

gz_disc_err_t gz_disc_host_index_seal(gz_disc_host_t *h, uint8_t *buf, size_t cap, size_t body_len,
                                      const uint8_t sig[64], size_t *len)
{
    gz_disc_index_t x;
    gz_disc_err_t e;
    if (!h || !len) return GZ_DISC_E_ARGUMENT;
    if ((e = gz_disc_index_seal(buf, cap, body_len, sig, h->ctx.crypto, len)) != GZ_DISC_OK) return e;
    if (gz_disc_index_parse(buf, *len, &x) != GZ_DISC_OK || memcmp(x.host_key, h->host_key, 33) != 0 ||
        memcmp(x.chain, h->ctx.chain, 32) != 0) {
        *len = 0;
        return GZ_DISC_E_WRONG_HOST;
    }
    memcpy(h->index, buf, *len);
    h->index_len = (uint16_t)*len;
    h->index_as_of = x.as_of_height;
    return GZ_DISC_OK;
}

static gz_disc_host_conn_t *conn_find(gz_disc_host_t *h, const uint8_t key[33])
{
    size_t i;
    for (i = 0; i < GZ_DISC_HOST_CONNS; i++)
        if (h->conns[i].used && memcmp(h->conns[i].src.conn, key, 33) == 0) return &h->conns[i];
    return NULL;
}

static int conn_waiting(const gz_disc_host_conn_t *c)
{
    return c->idx_pending || c->n_lst;
}

/* M-1 (review of #396): who a place counts against. Every free Tor
 * connection (no resource) is one source together, since Tor keys cost
 * nothing; a clearnet connection counts against its address group; a
 * connection that proved a resource is its own source. */
static int same_source(const gz_disc_source_t *a, const gz_disc_source_t *b)
{
    if (a->resource || b->resource) return a->resource && b->resource && memcmp(a->conn, b->conn, 33) == 0;
    if (a->tor || b->tor) return a->tor && b->tor;
    return memcmp(a->group, b->group, 16) == 0;
}

/* Places with requests waiting held by the source of `src`. */
static size_t places_of(const gz_disc_host_t *h, const gz_disc_source_t *src)
{
    size_t i, n = 0;
    for (i = 0; i < GZ_DISC_HOST_CONNS; i++)
        if (h->conns[i].used && conn_waiting(&h->conns[i]) && same_source(&h->conns[i].src, src)) n++;
    return n;
}

/* Room for a new connection (M-1, review of #396). Caps: free Tor
 * connections hold at most 32 places together, a clearnet address group at
 * most 4. A newcomer takes, in order: a free place; the place of a
 * connection with nothing waiting (seen longest ago); for a resource
 * connection, the place of one without a resource; else the place of the
 * newest connection of the source holding the most places, if that source
 * holds at least two more places than the newcomer's source does now.
 * Bound: a newcomer whose source holds no place is refused only while the
 * 64 places are held by 64 different sources, one each, and free Tor keys
 * are one source; so a stranger without a resource needs 64 address groups
 * (IPv4 /16, IPv6 /32) to refuse a newcomer of a group not yet in the
 * table, and free Tor keys alone can never refuse a clearnet newcomer. */
static gz_disc_host_conn_t *conn_new(gz_disc_host_t *h, const gz_disc_source_t *src)
{
    size_t i, k, mine = places_of(h, src), most = 0;
    gz_disc_host_conn_t *v = NULL;
    if (!src->resource && src->tor && mine >= GZ_DISC_HOST_CONNS / 2) return NULL;
    if (!src->resource && !src->tor && mine >= GZ_DISC_GROUP_PLACES) return NULL;
    for (i = 0; i < GZ_DISC_HOST_CONNS && !v; i++)
        if (!h->conns[i].used) v = &h->conns[i];
    if (!v) {
        for (i = 0; i < GZ_DISC_HOST_CONNS; i++)
            if (!conn_waiting(&h->conns[i]) && (!v || h->conns[i].seen_ms < v->seen_ms)) v = &h->conns[i];
    }
    if (!v && src->resource) {
        for (i = 0; i < GZ_DISC_HOST_CONNS; i++)
            if (!h->conns[i].src.resource && (!v || h->conns[i].seen_ms < v->seen_ms)) v = &h->conns[i];
    }
    if (!v) {
        /* the source holding the most places; among its connections the newest */
        for (i = 0; i < GZ_DISC_HOST_CONNS; i++) {
            k = places_of(h, &h->conns[i].src);
            if (k > most || (k == most && v && h->conns[i].seen_ms > v->seen_ms)) {
                most = k;
                v = &h->conns[i];
            }
        }
        if (most < mine + 2) v = NULL;
    }
    if (!v) return NULL;
    memset(v, 0, sizeof *v);
    v->used = 1;
    v->src = *src;
    return v;
}

/* M-1: what a source has waiting, over all its connections: index requests
 * (listing 0) or listing requests (listing 1). A source's budget counts
 * these with what it has used, so four connections of one group cannot
 * queue four budgets. */
static size_t src_waiting(const gz_disc_host_t *h, const gz_disc_source_t *src, int listing)
{
    size_t i, n = 0;
    for (i = 0; i < GZ_DISC_HOST_CONNS; i++) {
        const gz_disc_host_conn_t *c = &h->conns[i];
        if (!c->used || !same_source(&c->src, src)) continue;
        if (src->tor && !src->resource && memcmp(c->src.conn, src->conn, 33) != 0) continue; /* Tor: per connection */
        n += listing ? c->n_lst : c->idx_pending;
    }
    return n;
}

static gz_disc_host_group_t *group_get(gz_disc_host_t *h, const uint8_t g[16], uint64_t window, int make)
{
    size_t i;
    gz_disc_host_group_t *v = NULL;
    for (i = 0; i < GZ_DISC_HOST_GROUPS; i++)
        if (h->groups[i].used && memcmp(h->groups[i].group, g, 16) == 0) {
            v = &h->groups[i];
            break;
        }
    if (!v && make) {
        for (i = 0; i < GZ_DISC_HOST_GROUPS && !v; i++)
            if (!h->groups[i].used || h->groups[i].window != window) v = &h->groups[i];
        if (v) {
            memset(v, 0, sizeof *v);
            v->used = 1;
            memcpy(v->group, g, 16);
            v->window = window;
        }
    }
    if (v && v->window != window) {
        v->window = window;
        v->idx_used = v->lst_used = 0;
    }
    return v;
}

/* What the connection's source has used in this window: its group's
 * counters on clearnet, its own over Tor. NULL: no room to count it. */
static uint8_t *used_of(gz_disc_host_t *h, gz_disc_host_conn_t *c, uint64_t window, int listing, int make)
{
    if (c->src.tor) {
        if (c->window != window) {
            c->window = window;
            c->idx_used = c->lst_used = 0;
        }
        return listing ? &c->lst_used : &c->idx_used;
    } else {
        gz_disc_host_group_t *g = group_get(h, c->src.group, window, make);
        if (!g) return NULL;
        return listing ? &g->lst_used : &g->idx_used;
    }
}

gz_disc_err_t gz_disc_host_receive(gz_disc_host_t *h, const gz_disc_source_t *src, uint16_t kind,
                                   const uint8_t *records, size_t n, uint64_t now_ms)
{
    gz_disc_host_conn_t *c;
    uint64_t window = now_ms / GZ_DISC_WINDOW_MS;
    uint8_t *used;
    gz_disc_err_t e;
    size_t i;
    if (!h || !src || !records) return GZ_DISC_E_ARGUMENT;
    if (kind == GZ_DISC_KIND_INDEX_REQ) {
        gz_disc_index_req_t q;
        if ((e = gz_disc_index_req_parse(records, n, &q)) != GZ_DISC_OK) return e;
        if (memcmp(q.chain, h->ctx.chain, 32) != 0) return GZ_DISC_E_CHAIN;   /* H6 */
        if (!(c = conn_find(h, src->conn)) && !(c = conn_new(h, src))) return GZ_DISC_E_FULL;
        c->src.tor = src->tor; c->src.resource = src->resource;
        memcpy(c->src.group, src->group, 16);
        c->seen_ms = now_ms;
        used = used_of(h, c, window, 0, 1);
        if (c->idx_pending || !used || *used + src_waiting(h, &c->src, 0) >= GZ_DISC_SRC_INDEX) return GZ_DISC_E_BUDGET;
        c->idx_pending = 1;
        c->idx_at_ms = now_ms;
        return GZ_DISC_OK;
    }
    if (kind == GZ_DISC_KIND_LISTING_REQ) {
        gz_disc_listing_req_t q;
        if ((e = gz_disc_listing_req_parse(records, n, &q)) != GZ_DISC_OK) return e;
        if (memcmp(q.chain, h->ctx.chain, 32) != 0) return GZ_DISC_E_CHAIN;   /* H6 */
        if (!(c = conn_find(h, src->conn)) && !(c = conn_new(h, src))) return GZ_DISC_E_FULL;
        c->src.tor = src->tor; c->src.resource = src->resource;
        memcpy(c->src.group, src->group, 16);
        c->seen_ms = now_ms;
        used = used_of(h, c, window, 1, 1);
        if (c->n_lst == GZ_DISC_PEND_LISTING || !used || *used + src_waiting(h, &c->src, 1) >= GZ_DISC_SRC_LISTING)
            return GZ_DISC_E_BUDGET;
        for (i = 0; i < c->n_lst; i++)
            if (memcmp(c->lst[i].outer_digest, q.outer_digest, 32) == 0) return GZ_DISC_E_BUDGET;
        memcpy(c->lst[c->n_lst].outer_digest, q.outer_digest, 32);
        c->lst[c->n_lst].at_ms = now_ms;
        c->n_lst++;
        return GZ_DISC_OK;
    }
    return GZ_DISC_E_KIND;
}

void gz_disc_host_gone(gz_disc_host_t *h, const uint8_t conn[33])
{
    gz_disc_host_conn_t *c;
    if (!h || !conn) return;
    if ((c = conn_find(h, conn)) != NULL) memset(c, 0, sizeof *c);
}

static void drop_lst(gz_disc_host_conn_t *c, size_t i)
{
    for (; i + 1 < c->n_lst; i++) c->lst[i] = c->lst[i + 1];
    c->n_lst--;
    memset(&c->lst[c->n_lst], 0, sizeof c->lst[0]);
}

/* 1 if connection a is served before connection b: a resource first, then
 * one never served, then the one served longest ago, then the older request. */
static int turn_before(const gz_disc_host_conn_t *a, uint64_t at_a, const gz_disc_host_conn_t *b, uint64_t at_b)
{
    if (a->src.resource != b->src.resource) return a->src.resource > b->src.resource;
    if (a->served_ever != b->served_ever) return a->served_ever < b->served_ever;
    if (a->served_ever && a->last_served_ms != b->last_served_ms) return a->last_served_ms < b->last_served_ms;
    return at_a < at_b;
}

gz_disc_err_t gz_disc_host_next(gz_disc_host_t *h, uint64_t now_ms, uint32_t tip, uint64_t now, uint8_t conn[33],
                                uint16_t *kind, uint8_t *out, size_t cap, size_t *len)
{
    uint64_t window = now_ms / GZ_DISC_WINDOW_MS, second = now_ms / 1000u;
    gz_disc_host_conn_t *best = NULL;
    uint64_t best_at = 0;
    int best_lst = -1;
    int index_ok;
    size_t i, k;
    if (!h || !conn || !kind || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (cap < GZ_DISC_ANSWER_MAX) return GZ_DISC_E_ARGUMENT;
    if (h->tor_window != window) {
        h->tor_window = window;
        h->tor_idx_used = h->tor_lst_used = 0;
    }
    if (h->second != second) {
        h->second = second;
        h->second_used = 0;
    }
    host_wd_expire(h, tip);
    /* Q5 on the host's side: a request waiting 30 s is not answered. */
    for (i = 0; i < GZ_DISC_HOST_CONNS; i++) {
        gz_disc_host_conn_t *c = &h->conns[i];
        if (!c->used) continue;
        if (c->idx_pending && now_ms - c->idx_at_ms >= GZ_DISC_ANSWER_WAIT_MS) c->idx_pending = 0;
        k = 0;
        while (k < c->n_lst) {
            if (now_ms - c->lst[k].at_ms >= GZ_DISC_ANSWER_WAIT_MS) drop_lst(c, k);
            else k++;
        }
    }
    if (h->second_used >= GZ_DISC_PER_SECOND) return GZ_DISC_E_NONE;
    /* An index older than 6 blocks would be dropped by the asker (Q1): wait for a fresh one. */
    index_ok = h->index_len > 0 && (uint64_t)tip <= (uint64_t)h->index_as_of + GZ_DISC_AS_OF_SLACK &&
               h->index_as_of <= (uint64_t)tip + GZ_DISC_AS_OF_SLACK;
    for (i = 0; i < GZ_DISC_HOST_CONNS; i++) {
        gz_disc_host_conn_t *c = &h->conns[i];
        uint8_t *used;
        if (!c->used || !conn_waiting(c)) continue;
        if (c->idx_pending && index_ok) {
            used = used_of(h, c, window, 0, 1);
            if (used && *used < GZ_DISC_SRC_INDEX && (!c->src.tor || h->tor_idx_used < GZ_DISC_TOR_INDEX) &&
                (!best || turn_before(c, c->idx_at_ms, best, best_at))) {
                best = c; best_at = c->idx_at_ms; best_lst = -1;
            }
        }
        if (c->n_lst) {
            used = used_of(h, c, window, 1, 1);
            if (used && *used < GZ_DISC_SRC_LISTING && (!c->src.tor || h->tor_lst_used < GZ_DISC_TOR_LISTING) &&
                (!best || turn_before(c, c->lst[0].at_ms, best, best_at))) {
                best = c; best_at = c->lst[0].at_ms; best_lst = 0;
            }
        }
    }
    if (!best) return GZ_DISC_E_NONE;
    if (best_lst < 0) {
        if (gz_disc_index_msg_build(h->index, h->index_len, out, cap, len) != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
        *kind = GZ_DISC_KIND_INDEX;
        best->idx_pending = 0;
        (*used_of(h, best, window, 0, 1))++;
        if (best->src.tor) h->tor_idx_used++;
    } else {
        const uint8_t *id = best->lst[0].outer_digest;
        int w = host_wd_find(h, id), l = host_lobby_find(h, id);
        gz_disc_err_t e;
        if (w >= 0) e = gz_disc_answer_build(GZ_DISC_ANS_WITHDRAWN, h->wd[w].b, h->wd[w].len, out, cap, len);
        else if (l >= 0 && lobby_live(&h->lobbies[l], tip, now))
            e = gz_disc_answer_build(GZ_DISC_ANS_LISTING, h->lobbies[l].b, h->lobbies[l].len, out, cap, len);
        else e = gz_disc_answer_build(GZ_DISC_ANS_UNKNOWN, id, 32, out, cap, len);
        if (e != GZ_DISC_OK) return GZ_DISC_E_ARGUMENT;
        *kind = GZ_DISC_KIND_LISTING;
        drop_lst(best, 0);
        (*used_of(h, best, window, 1, 1))++;
        if (best->src.tor) h->tor_lst_used++;
    }
    h->second_used++;
    best->served_ever = 1;
    best->last_served_ms = now_ms;
    memcpy(conn, best->src.conn, 33);
    return GZ_DISC_OK;
}

/* ------------------------------------------------------------ the asker */

gz_disc_err_t gz_disc_asker_init(gz_disc_asker_t *a, const gz_disc_ctx_t *ctx)
{
    if (!a || !ctx || !ctx->crypto) return GZ_DISC_E_ARGUMENT;
    memset(a, 0, sizeof *a);
    if (memcmp(ctx->chain, gz_terms_signet(), 32) != 0) return GZ_DISC_E_CHAIN;
    a->ctx = *ctx;
    return GZ_DISC_OK;
}

static gz_disc_ask_node_t *node_find(gz_disc_asker_t *a, const uint8_t key[33])
{
    size_t i;
    for (i = 0; i < GZ_DISC_ASK_NODES; i++)
        if (a->nodes[i].used && memcmp(a->nodes[i].node, key, 33) == 0) return &a->nodes[i];
    return NULL;
}

/* A place for a node: a free one, or the one with nothing pending, not left
 * alone (F3) and asked longest ago. The DQ2 count of the hour is kept apart
 * (asked_ms), so forgetting a node never lets the asker exceed 32 an hour. */
static gz_disc_ask_node_t *node_new(gz_disc_asker_t *a, const uint8_t key[33], uint64_t now_ms)
{
    size_t i;
    gz_disc_ask_node_t *v = NULL;
    for (i = 0; i < GZ_DISC_ASK_NODES && !v; i++)
        if (!a->nodes[i].used) v = &a->nodes[i];
    for (i = 0; i < GZ_DISC_ASK_NODES && !v; i++) {
        const gz_disc_ask_node_t *x = &a->nodes[i];
        if (x->idx_pending || x->n_lst || x->quiet_until_ms > now_ms) continue;
        if (x->asked_ever && now_ms - x->last_asked_ms < GZ_DISC_POLL_NODE_MS) continue;
        v = &a->nodes[i];
    }
    if (!v) return NULL;
    memset(v, 0, sizeof *v);
    v->used = 1;
    memcpy(v->node, key, 33);
    return v;
}

void gz_disc_asker_choose(gz_disc_asker_t *a, const uint8_t node[33])
{
    gz_disc_ask_node_t *x;
    if (a && node && (x = node_find(a, node)) != NULL) x->chosen = 1;
}

void gz_disc_asker_tick(gz_disc_asker_t *a, uint64_t now_ms)
{
    size_t i, k;
    if (!a) return;
    for (i = 0; i < GZ_DISC_ASK_NODES; i++) {
        gz_disc_ask_node_t *x = &a->nodes[i];
        uint64_t quiet = 0;   /* F3: 10 minutes from when a request lapsed, however late that is noticed */
        if (!x->used) continue;
        if (x->idx_pending && now_ms - x->idx_at_ms >= GZ_DISC_ANSWER_WAIT_MS) {
            x->idx_pending = 0;
            quiet = x->idx_at_ms + GZ_DISC_ANSWER_WAIT_MS + GZ_DISC_GIVE_UP_MS;
        }
        k = 0;
        while (k < x->n_lst) {
            if (now_ms - x->lst[k].at_ms >= GZ_DISC_ANSWER_WAIT_MS) {
                uint64_t q = x->lst[k].at_ms + GZ_DISC_ANSWER_WAIT_MS + GZ_DISC_GIVE_UP_MS;
                if (q > quiet) quiet = q;
                for (; k + 1 < x->n_lst; k++) x->lst[k] = x->lst[k + 1];
                x->n_lst--;
                memset(&x->lst[x->n_lst], 0, sizeof x->lst[0]);
                k = 0;
            } else {
                k++;
            }
        }
        if (quiet > x->quiet_until_ms) x->quiet_until_ms = quiet;
    }
}

gz_disc_err_t gz_disc_ask_index(gz_disc_asker_t *a, const uint8_t node[33], uint8_t profiles, uint64_t now_ms,
                                uint8_t *out, size_t cap, size_t *len)
{
    gz_disc_ask_node_t *x;
    gz_disc_index_req_t q;
    size_t i, in_hour = 0, slot = 0;
    gz_disc_err_t e;
    if (!a || !node || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (profiles & 0xf8u) return GZ_DISC_E_ARGUMENT;
    gz_disc_asker_tick(a, now_ms);
    x = node_find(a, node);
    if (x && (x->idx_pending || x->quiet_until_ms > now_ms ||
              (x->asked_ever && now_ms - x->last_asked_ms < GZ_DISC_POLL_NODE_MS)))
        return GZ_DISC_E_RATE;
    /* DQ2: at most 32 nodes an hour (each ask is a node's one ask of its hour) */
    for (i = 0; i < GZ_DISC_POLL_NODES; i++) {
        if (a->asked_ms[i] && now_ms + 1 - a->asked_ms[i] < GZ_DISC_POLL_NODE_MS) in_hour++;
        else slot = i;
    }
    if (in_hour >= GZ_DISC_POLL_NODES) return GZ_DISC_E_RATE;
    memset(&q, 0, sizeof q);
    memcpy(q.chain, a->ctx.chain, 32);
    q.profiles = profiles;
    q.has_profiles = profiles != 0;
    if ((e = gz_disc_index_req_build(&q, out, cap, len)) != GZ_DISC_OK) return e;
    if (!x && !(x = node_new(a, node, now_ms))) {
        *len = 0;
        return GZ_DISC_E_RATE;
    }
    a->asked_ms[slot] = now_ms + 1;   /* 0 marks a free slot */
    x->idx_pending = 1;
    x->idx_at_ms = now_ms;
    memcpy(x->idx_chain, a->ctx.chain, 32);
    x->last_asked_ms = now_ms;
    x->asked_ever = 1;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_ask_index_now(gz_disc_asker_t *a, const uint8_t node[33], uint8_t profiles, uint64_t now_ms,
                                    uint8_t *out, size_t cap, size_t *len)
{
    gz_disc_ask_node_t *x;
    gz_disc_index_req_t q;
    gz_disc_err_t e;
    if (!a || !node || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    if (profiles & 0xf8u) return GZ_DISC_E_ARGUMENT;
    gz_disc_asker_tick(a, now_ms);
    x = node_find(a, node);
    if (x && (x->idx_pending || x->quiet_until_ms > now_ms ||
              (x->person_ever && now_ms - x->person_ms < GZ_DISC_PERSON_MS)))
        return GZ_DISC_E_RATE;
    memset(&q, 0, sizeof q);
    memcpy(q.chain, a->ctx.chain, 32);
    q.profiles = profiles;
    q.has_profiles = profiles != 0;
    if ((e = gz_disc_index_req_build(&q, out, cap, len)) != GZ_DISC_OK) return e;
    if (!x && !(x = node_new(a, node, now_ms))) {
        *len = 0;
        return GZ_DISC_E_RATE;
    }
    x->idx_pending = 1;
    x->idx_at_ms = now_ms;
    memcpy(x->idx_chain, a->ctx.chain, 32);
    x->person_ms = now_ms;
    x->person_ever = 1;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_on_index(gz_disc_asker_t *a, const uint8_t node[33], const uint8_t *records, size_t n,
                               uint32_t tip, uint64_t now_ms, gz_disc_entry_hint_t hints[GZ_DISC_ENTRIES_MAX],
                               size_t *n_hints)
{
    gz_disc_ask_node_t *x;
    gz_disc_index_t ix;
    const uint8_t *ib;
    size_t il, i;
    gz_disc_err_t e;
    if (!a || !node || !records || !hints || !n_hints) return GZ_DISC_E_ARGUMENT;
    *n_hints = 0;
    x = node_find(a, node);
    if (!x || !x->idx_pending) return GZ_DISC_E_UNASKED;
    if (now_ms - x->idx_at_ms >= GZ_DISC_ANSWER_WAIT_MS) {
        gz_disc_asker_tick(a, now_ms);
        return GZ_DISC_E_LATE;
    }
    /* From here the answer is the node's: whatever it holds, the request is over. */
    x->idx_pending = 0;
    if ((e = gz_disc_index_msg_parse(records, n, &ib, &il)) != GZ_DISC_OK) return e;
    if ((e = gz_disc_index_parse(ib, il, &ix)) != GZ_DISC_OK) return e;
    if (memcmp(ix.chain, x->idx_chain, 32) != 0) return GZ_DISC_E_CHAIN;
    if (memcmp(ix.host_key, node, 33) != 0) return GZ_DISC_E_WRONG_HOST;
    if (!gz_disc_verify(a->ctx.crypto, ix.digest, ix.host_key, ix.sig)) return GZ_DISC_E_SIG;
    if ((uint64_t)ix.as_of_height + GZ_DISC_AS_OF_SLACK < tip || ix.as_of_height > (uint64_t)tip + GZ_DISC_AS_OF_SLACK)
        return GZ_DISC_E_AS_OF;
    for (i = 0; i < ix.n_entries; i++) hints[i] = ix.entries[i];
    *n_hints = ix.n_entries;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_ask_listing(gz_disc_asker_t *a, const uint8_t node[33], const uint8_t outer_digest[32],
                                  uint64_t now_ms, uint8_t *out, size_t cap, size_t *len)
{
    gz_disc_ask_node_t *x;
    gz_disc_listing_req_t q;
    size_t i;
    gz_disc_err_t e;
    if (!a || !node || !outer_digest || !out || !len) return GZ_DISC_E_ARGUMENT;
    *len = 0;
    gz_disc_asker_tick(a, now_ms);
    x = node_find(a, node);
    if (x && (x->quiet_until_ms > now_ms || x->n_lst == GZ_DISC_ASK_PENDING)) return GZ_DISC_E_RATE;
    for (i = 0; x && i < x->n_lst; i++)
        if (memcmp(x->lst[i].outer_digest, outer_digest, 32) == 0) return GZ_DISC_E_RATE;
    memcpy(q.chain, a->ctx.chain, 32);
    memcpy(q.outer_digest, outer_digest, 32);
    if ((e = gz_disc_listing_req_build(&q, out, cap, len)) != GZ_DISC_OK) return e;
    if (!x && !(x = node_new(a, node, now_ms))) {
        *len = 0;
        return GZ_DISC_E_RATE;
    }
    memcpy(x->lst[x->n_lst].outer_digest, outer_digest, 32);
    x->lst[x->n_lst].at_ms = now_ms;
    x->n_lst++;
    return GZ_DISC_OK;
}

gz_disc_err_t gz_disc_on_listing(gz_disc_asker_t *a, gz_disc_reader_t *reader, const uint8_t node[33],
                                 const uint8_t *records, size_t n, uint32_t tip, uint64_t now, uint64_t now_ms,
                                 gz_disc_ans_kind_t *kind)
{
    gz_disc_ask_node_t *x;
    gz_disc_answer_t ans;
    const uint8_t *id, *hk = NULL;
    gz_disc_listing_t l;
    gz_disc_withdrawal_t w;
    size_t i, k;
    gz_disc_err_t e;
    if (!a || !reader || !node || !records || !kind) return GZ_DISC_E_ARGUMENT;
    *kind = (gz_disc_ans_kind_t)0;
    x = node_find(a, node);
    if (!x || !x->n_lst) return GZ_DISC_E_UNASKED;
    if ((e = gz_disc_answer_parse(records, n, &ans)) != GZ_DISC_OK) return e;
    *kind = ans.kind;
    switch (ans.kind) {
    case GZ_DISC_ANS_LISTING:
        if ((e = gz_disc_listing_parse(ans.rec, ans.rec_len, &l)) != GZ_DISC_OK) return e;
        id = l.listing_id; hk = l.host_key;
        break;
    case GZ_DISC_ANS_WITHDRAWN:
        if ((e = gz_disc_withdrawal_parse(ans.rec, ans.rec_len, &w)) != GZ_DISC_OK) return e;
        id = w.listing_id; hk = w.host_key;
        break;
    case GZ_DISC_ANS_UNKNOWN:
        id = ans.digest;
        break;
    default:
        return GZ_DISC_E_KIND;   /* too_large: onion only (Q4) */
    }
    for (k = 0; k < x->n_lst; k++)
        if (memcmp(x->lst[k].outer_digest, id, 32) == 0) break;
    if (k == x->n_lst) return GZ_DISC_E_NOT_ASKED;
    {
        uint64_t at = x->lst[k].at_ms;
        for (i = k; i + 1 < x->n_lst; i++) x->lst[i] = x->lst[i + 1];
        x->n_lst--;
        memset(&x->lst[x->n_lst], 0, sizeof x->lst[0]);
        if (now_ms - at >= GZ_DISC_ANSWER_WAIT_MS) return GZ_DISC_E_LATE;
    }
    if (hk && memcmp(hk, node, 33) != 0) return GZ_DISC_E_WRONG_HOST;
    if (ans.kind == GZ_DISC_ANS_LISTING)
        return gz_disc_reader_add_listing(reader, ans.rec, ans.rec_len,
                                          x->chosen ? (gz_disc_carrier_t)(GZ_DISC_DIRECT | GZ_DISC_CHOSEN) : GZ_DISC_DIRECT,
                                          tip, now);
    if (ans.kind == GZ_DISC_ANS_WITHDRAWN) return gz_disc_reader_add_withdrawal(reader, ans.rec, ans.rec_len, tip);
    return GZ_DISC_OK;
}
