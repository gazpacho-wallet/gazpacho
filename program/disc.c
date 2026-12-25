/* SPDX-License-Identifier: MIT */
/* Discovery in the running program: see disc.h. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <openssl/evp.h>

#include "gazpacho/chain.h"
#include "gazpacho/envelope.h"
#include "gazpacho/listing.h"
#include "gazpacho/lobby.h"
#include "gazpacho/query.h"
#include "gazpacho/terms.h"
#include "gazpacho/view.h"
#include "net.h"
#include "pchain.h"
#include "disc.h"
#include "disc_coins.h"
#include "api.h"
#include "gzp.h"

/* A lobby the host follows. */
enum { HL_NONE = 0, HL_WAITING, HL_LISTED, HL_WD_WAITING, HL_WITHDRAWN, HL_NOT_ENABLED };

typedef struct {
    int used, state, seen;
    uint8_t digest[32];
    uint32_t expiry;
    int had_listing;
} host_lobby_t;

/* A record waiting for its signature. */
typedef struct {
    int used, what, lobby;
    uint8_t digest[32];
    size_t body_len;
    uint32_t as_of, expiry;
    uint8_t buf[GZ_DISC_LISTING_MAX];
} pend_t;

/* A host a member polls. */
enum { MH_IDLE = 0, MH_CONNECTING, MH_UP };

typedef struct {
    int used, chosen, state, now;
    int permanent;                  /* the built-in list or --disc-host: never expires */
    uint64_t until_ms;              /* else: forgotten after this (GZP_DISC_QUERIED_S after the person's last query) */
    uint8_t key[33];
    char addr[80];
    uint8_t req[GZ_DISC_INDEX_REQ_MAX];
    size_t req_len;
} mhost_t;

/* The bytes of a listing the reader holds, by listing_digest. */
typedef struct {
    uint8_t digest[32];
    uint8_t *b;
    size_t n;
} kept_t;

struct gzp_disc {
    int host;
    gzp_net_t *net;
    gzp_chain_t *chain;
    gz_tree_crypto_t crypto;
    gz_disc_chain_t chain_view;
    gz_disc_ctx_t ctx;
    uint32_t tip;
    int have_tip;
    /* host */
    uint8_t host_key[33];
    gz_disc_host_t *h;
    host_lobby_t lobbies[GZ_DISC_HOST_LOBBIES];
    pend_t *pend;                   /* GZP_DISC_PENDING */
    uint32_t index_tip;             /* the tip of the last index asked for */
    int not_enabled_said;
    /* member */
    gz_disc_asker_t *ask;
    gz_disc_reader_t *rd;
    mhost_t hosts[GZP_DISC_HOSTS];
    kept_t kept[GZ_DISC_READER_ALL];
    uint8_t shown_hash[32];
    int busy;                       /* a request pending or a connection open: turns every second */
    gzp_coins_t *coins;             /* the coin desk (disc_coins.h): the reader's chain view, memory only */
    const uint8_t *cur_host;        /* the host whose listing the reader is checking, or NULL */
#ifdef GZP_DISC_SIG_INPUT
    char lie[16];
    uint8_t anchor[GZ_DISC_ANCHOR_MAX];
    size_t anchor_len;
    uint8_t lie_listing[GZ_DISC_LISTING_MAX];
    size_t lie_len;
    uint8_t lie_index[GZ_DISC_INDEX_MAX];
    size_t lie_index_len;
    gz_disc_entry_hint_t lie_hint;
    int have_lie_hint;
    uint32_t lie_index_tip;
#endif
};

/* The wall clock in seconds, through the program's clock helper (B20,
 * spec/diagnostics.md 6.3): listings and their deadlines are in Unix seconds. */
static uint64_t now_s(void) { return gzp_wall_ms() / 1000u; }

static void hex_of(const uint8_t *p, size_t n, char *out) { gzp_hex(p, n, out); }

/* ---- the ports -------------------------------------------------------------- */

static int c_point(void *ctx, const uint8_t pub[33])
{
    return gzp_net_point_ok(ctx, pub);
}

static int c_verify(void *ctx, const uint8_t msg[32], const uint8_t pub[33], const uint8_t sig[64])
{
    return gzp_net_verify(ctx, pub, msg, sig);
}

/* The host of a coin-backed listing the reader holds for `outpoint`, or NULL. */
static const uint8_t *holder(const gzp_disc_t *d, const uint8_t outpoint[36])
{
    for (size_t i = 0; d->rd && i < d->rd->n_listings; i++)
        if (d->rd->listings[i].coin && !memcmp(d->rd->listings[i].outpoint, outpoint, 36))
            return d->rd->listings[i].host_key;
    return NULL;
}

/* The reader's chain view (A1, A2): answered from the coin desk only, never
 * from the network (review of #404: this runs on the program's one loop). A
 * coin not known at this tip is put on the desk's list; the chain worker is
 * asked for it at a later turn (coin_turn) and its answer comes back as an
 * event (on_coin). 0 meanwhile: the reader fails closed. */
static int c_coin(void *ctx, const uint8_t outpoint[36], gz_disc_coin_t *out)
{
    gzp_disc_t *d = ctx;
    memset(out, 0, sizeof *out);
    if (!d->coins) return 0;
    return gzp_coins_get(d->coins, outpoint, d->cur_host ? d->cur_host : holder(d, outpoint), d->tip, gzp_mono_ms(),
                         out);
}

/* The chain worker's answer to a lookup (pchain.h, coin_answer). */
static void on_coin(void *ctx, const gz_chainw_event *ev)
{
    gzp_disc_t *d = ctx;
    gz_disc_coin_t coin;
    int taken;
    memset(&coin, 0, sizeof coin);
    if (ev->coin.known && ev->coin.script_len <= sizeof coin.script) {
        coin.spent = ev->coin.spent ? 1 : 0;
        coin.confirmations = ev->coin.confirmations;
        coin.value_sat = ev->coin.value;
        memcpy(coin.script, ev->coin.script, ev->coin.script_len);
        coin.script_len = ev->coin.script_len;
        taken = gzp_coins_answer(d->coins, ev->coin.id, &coin, d->tip, gzp_mono_ms());
    } else {
        taken = gzp_coins_answer(d->coins, ev->coin.id, NULL, d->tip, gzp_mono_ms());
    }
    gzp_log("disc-coin-answer id=%llu known=%d spent=%d conf=%u taken=%d", (unsigned long long)ev->coin.id,
            ev->coin.known ? 1 : 0, coin.spent, coin.confirmations, taken);
}

/* The signature port (disc.h). The release program: not enabled
 * (D-disc1-1). The test build's hook (D-disc3-1; gazpacho-test only): the
 * digest goes to the output and the signature comes back through
 * gzp_disc_sig_in. */
static int sig_ask(gzp_disc_t *d, int what, const uint8_t digest[32])
{
#ifdef GZP_DISC_SIG_INPUT
    char hex[65];
    (void)d;
    hex_of(digest, 32, hex);
    gzp_log("disc-sig-wanted what=%s digest=%s",
            what == GZP_DISC_WHAT_LISTING ? "listing" : what == GZP_DISC_WHAT_WITHDRAWAL ? "withdrawal" : "index", hex);
    return GZP_DISC_SIG_LATER;
#else
    (void)what;
    (void)digest;
    if (!d->not_enabled_said) gzp_log("disc listing signing is not enabled (the signer has no purpose for it yet)");
    d->not_enabled_said = 1;
    return GZP_DISC_SIG_NOT_ENABLED;
#endif
}

/* ---- the transport's hooks ---------------------------------------------------- */

static mhost_t *mhost(gzp_disc_t *d, const uint8_t key[33])
{
    for (size_t i = 0; i < GZP_DISC_HOSTS; i++)
        if (d->hosts[i].used && !memcmp(d->hosts[i].key, key, 33)) return &d->hosts[i];
    return NULL;
}

static void on_up(void *ctx, const uint8_t key[33])
{
    gzp_disc_t *d = ctx;
    mhost_t *m = mhost(d, key);
    if (!m) return;
    m->state = MH_UP;
    if (m->req_len) (void)gzp_net_disc_send(d->net, key, 1, GZ_DISC_KIND_INDEX_REQ, m->req, m->req_len);
    m->req_len = 0;
}

static void on_down(void *ctx, const uint8_t key[33], int outbound)
{
    gzp_disc_t *d = ctx;
    mhost_t *m;
    if (!outbound) {
        if (d->h) gz_disc_host_gone(d->h, key);
        return;
    }
    if ((m = mhost(d, key)) != NULL) m->state = MH_IDLE;
}

static void keep_listing(gzp_disc_t *d, const uint8_t *b, size_t n);

#ifdef GZP_DISC_SIG_INPUT
static void lie_receive(gzp_disc_t *d, const uint8_t key[33], uint16_t kind);
static void lie_index(gzp_disc_t *d);
#endif

static void on_message(void *ctx, const uint8_t key[33], int outbound, const uint8_t *group, size_t group_len,
                       uint16_t kind, const uint8_t scope[32], const uint8_t *rec, size_t len)
{
    gzp_disc_t *d = ctx;
    uint64_t ms = gzp_mono_ms();
    gz_disc_err_t e;
    char pid[17];
    hex_of(key, 8, pid);
    if (d->host && !outbound) {
        gz_disc_source_t src;
        if (gz_disc_native_check(kind, scope, GZ_DISC_AT_HOST) != GZ_DISC_OK || !d->h) return;
#ifdef GZP_DISC_SIG_INPUT
        if (d->lie[0]) {
            lie_receive(d, key, kind);
            return;
        }
#endif
        memset(&src, 0, sizeof src);
        memcpy(src.conn, key, 33);
        if (group && group_len <= sizeof src.group) memcpy(src.group, group, group_len);
        /* No Tor transport and no resource proof yet (D-disc3-5): every
         * asker is a clearnet stranger counted by its address group.
         * Setting src.tor needs docs/MILESTONE-TEMPORARY.md section 6
         * cleared first (TOR-1, TOR-2). */
        e = gz_disc_host_receive(d->h, &src, kind, rec, len, ms);
        gzp_log("disc-request kind=%u peer=%s result=%d", (unsigned)kind, pid, (int)e);
        return;
    }
    if (d->host || !outbound || gz_disc_native_check(kind, scope, GZ_DISC_AT_ASKER) != GZ_DISC_OK) return;
    if (kind == GZ_DISC_KIND_INDEX) {
        gz_disc_entry_hint_t hints[GZ_DISC_ENTRIES_MAX];
        size_t nh = 0;
        e = gz_disc_on_index(d->ask, key, rec, len, d->tip, ms, hints, &nh);
        gzp_log("disc-index peer=%s result=%d entries=%zu", pid, (int)e, nh);
        for (size_t i = 0; e == GZ_DISC_OK && i < nh; i++) {
            uint8_t q[GZ_DISC_LISTING_REQ_MAX];
            size_t ql = 0;
            if (gz_disc_ask_listing(d->ask, key, hints[i].outer_digest, ms, q, sizeof q, &ql) == GZ_DISC_OK)
                (void)gzp_net_disc_send(d->net, key, 1, GZ_DISC_KIND_LISTING_REQ, q, ql);
        }
        /* A lobby of this host held but no longer in its index: asked again,
         * so a withdrawal (W3) or a newer version reaches the reader. */
        for (size_t i = 0; e == GZ_DISC_OK && i < d->rd->n_listings; i++) {
            const gz_disc_entry_t *x = &d->rd->listings[i];
            uint8_t q[GZ_DISC_LISTING_REQ_MAX];
            size_t ql = 0, j;
            if (memcmp(x->host_key, key, 33)) continue;
            for (j = 0; j < nh && memcmp(hints[j].outer_digest, x->listing_id, 32); j++) {
            }
            if (j == nh && gz_disc_ask_listing(d->ask, key, x->listing_id, ms, q, sizeof q, &ql) == GZ_DISC_OK)
                (void)gzp_net_disc_send(d->net, key, 1, GZ_DISC_KIND_LISTING_REQ, q, ql);
        }
    } else if (kind == GZ_DISC_KIND_LISTING) {
        gz_disc_ans_kind_t ak = (gz_disc_ans_kind_t)0;
        gz_disc_answer_t ans;
        gz_disc_listing_t l;
        const mhost_t *m = mhost(d, key);
        d->cur_host = key;
        e = gz_disc_on_listing(d->ask, d->rd, key, rec, len, d->tip, now_s(), ms, &ak);
        d->cur_host = NULL;
        gzp_log("disc-listing peer=%s kind=%d result=%d", pid, (int)ak, (int)e);
        if (ak != GZ_DISC_ANS_LISTING || gz_disc_answer_parse(rec, len, &ans) != GZ_DISC_OK) return;
        if (e == GZ_DISC_OK) {
            keep_listing(d, ans.rec, ans.rec_len);
        } else if (e == GZ_DISC_E_ANCHOR_UNKNOWN && gz_disc_listing_parse(ans.rec, ans.rec_len, &l) == GZ_DISC_OK &&
                   l.anchor.kind == GZ_DISC_ANCHOR_COIN) {
            /* Its coin is not known yet: kept until the chain worker answers (coin_turn). */
            int r = gzp_coins_park(d->coins, key, m && m->chosen ? GZ_DISC_DIRECT | GZ_DISC_CHOSEN : GZ_DISC_DIRECT,
                                   l.anchor.outpoint, ans.rec, ans.rec_len, ms);
            gzp_log("disc-parked peer=%s result=%d", pid, r);
        }
    }
}

/* ---- making and freeing ------------------------------------------------------- */

gzp_disc_t *gzp_disc_new(int host, gzp_net_t *net, gzp_chain_t *chain, const uint8_t host_key[33])
{
    gzp_disc_t *d = calloc(1, sizeof *d);
    gzp_net_disc_t hooks = {on_up, on_down, on_message, NULL};
    uint8_t f[GZ_DISC_FEATURE_BYTES];
    size_t fl = 0;
    if (!d) return NULL;
    d->host = host;
    d->net = net;
    d->chain = chain;
    d->crypto.ctx = net;
    d->crypto.point_valid = c_point;
    d->crypto.verify = c_verify;
    d->chain_view.ctx = d;
    d->chain_view.coin = c_coin;
    memcpy(d->ctx.chain, gz_terms_signet(), 32);  /* the lobbies' chain (terms.md 3), on every network */
    d->ctx.policy = *gz_lobby_policy();
    d->ctx.crypto = &d->crypto;
    d->ctx.chain_view = &d->chain_view;
    if (host) {
        memcpy(d->host_key, host_key, 33);
        d->h = calloc(1, sizeof *d->h);
        d->pend = calloc(GZP_DISC_PENDING, sizeof *d->pend);
        if (!d->h || !d->pend || gz_disc_host_init(d->h, &d->ctx, host_key) != GZ_DISC_OK) goto fail;
    } else {
        d->ask = calloc(1, sizeof *d->ask);
        d->rd = calloc(1, sizeof *d->rd);
        d->coins = calloc(1, sizeof *d->coins);
        if (!d->ask || !d->rd || !d->coins || gz_disc_asker_init(d->ask, &d->ctx) != GZ_DISC_OK ||
            gz_disc_reader_init(d->rd, &d->ctx) != GZ_DISC_OK)
            goto fail;
        gzp_coins_init(d->coins);
        if (chain) {
            chain->coin_answer = on_coin;
            chain->coin_ctx = d;
        }
    }
    if (gz_disc_feature_set(f, &fl, sizeof f) != GZ_DISC_OK) goto fail;
    hooks.ctx = d;
    if (gzp_net_disc_enable(net, &hooks, f, fl) != 0) goto fail;
    return d;
fail:
    gzp_disc_free(d);
    return NULL;
}

void gzp_disc_free(gzp_disc_t *d)
{
    if (!d) return;
    if (d->chain && d->chain->coin_ctx == d) {
        d->chain->coin_answer = NULL;
        d->chain->coin_ctx = NULL;
    }
    for (size_t i = 0; i < GZ_DISC_READER_ALL; i++) free(d->kept[i].b);
    free(d->h);
    free(d->pend);
    free(d->ask);
    free(d->rd);
    free(d->coins);
    free(d);
}

void gzp_disc_tip(gzp_disc_t *d, uint32_t height)
{
    if (!d) return;
    d->tip = height;
    d->have_tip = 1;
}

/* ---- host ------------------------------------------------------------------------ */

static pend_t *pend_new(gzp_disc_t *d)
{
    for (size_t i = 0; i < GZP_DISC_PENDING; i++)
        if (!d->pend[i].used) {
            memset(&d->pend[i], 0, sizeof d->pend[i]);
            return &d->pend[i];
        }
    return NULL;
}

static int pend_has(const gzp_disc_t *d, int what, int lobby)
{
    for (size_t i = 0; i < GZP_DISC_PENDING; i++)
        if (d->pend[i].used && d->pend[i].what == what && d->pend[i].lobby == lobby) return 1;
    return 0;
}

/* Ask for the signature of what `p` holds; frees it if signing is not enabled. */
static int pend_ask(gzp_disc_t *d, pend_t *p)
{
    if (sig_ask(d, p->what, p->digest) == GZP_DISC_SIG_LATER) {
        p->used = 1;
        return 1;
    }
    p->used = 0;
    return 0;
}

static void make_listing(gzp_disc_t *d, int li, const uint8_t *outer, size_t outer_len)
{
    host_lobby_t *l = &d->lobbies[li];
    gz_disc_listing_in_t in;
    pend_t *p = pend_new(d);
    gz_disc_err_t e;
    if (!p) return;
    memset(&in, 0, sizeof in);
    in.outer = outer;
    in.outer_len = outer_len;
    in.start_height = d->tip;
    in.expiry_height = d->tip + GZP_DISC_LIFETIME;
#ifdef GZP_DISC_SIG_INPUT
    if (!strcmp(d->lie, "expired") && d->tip > 10) {
        in.start_height = d->tip - 10; /* the lying host: expired at the tip */
        in.expiry_height = d->tip;
    }
    if (d->anchor_len) {
        in.anchor = d->anchor;
        in.anchor_len = d->anchor_len;
    }
#endif
    e = gz_disc_listing_prepare(&in, p->buf, sizeof p->buf, &p->body_len, p->digest);
    if (e != GZ_DISC_OK) {
        gzp_log("disc-listing-refused result=%d", (int)e);
        return;
    }
    p->what = GZP_DISC_WHAT_LISTING;
    p->lobby = li;
    p->expiry = in.expiry_height;
    l->state = pend_ask(d, p) ? HL_WAITING : HL_NOT_ENABLED;
}

static void make_withdrawal(gzp_disc_t *d, int li)
{
    host_lobby_t *l = &d->lobbies[li];
    pend_t *p = pend_new(d);
    if (!p) return;
    if (gz_disc_withdrawal_prepare(d->host_key, l->digest, d->tip, &d->crypto, p->buf, sizeof p->buf, &p->body_len,
                                   p->digest) != GZ_DISC_OK)
        return;
    p->what = GZP_DISC_WHAT_WITHDRAWAL;
    p->lobby = li;
    l->state = pend_ask(d, p) ? HL_WD_WAITING : HL_NOT_ENABLED;
}

static void make_index(gzp_disc_t *d)
{
    pend_t *p;
    if (pend_has(d, GZP_DISC_WHAT_INDEX, -1) || !(p = pend_new(d))) return;
    if (gz_disc_host_index_prepare(d->h, d->tip, now_s(), p->buf, sizeof p->buf, &p->body_len, p->digest) !=
        GZ_DISC_OK)
        return;
    p->what = GZP_DISC_WHAT_INDEX;
    p->lobby = -1;
    p->as_of = d->tip;
    d->index_tip = d->tip;
    (void)pend_ask(d, p);
}

static host_lobby_t *lobby_of(gzp_disc_t *d, const uint8_t digest[32], int make, int *li)
{
    size_t i, free_i = GZ_DISC_HOST_LOBBIES;
    for (i = 0; i < GZ_DISC_HOST_LOBBIES; i++) {
        if (d->lobbies[i].used && !memcmp(d->lobbies[i].digest, digest, 32)) break;
        if (!d->lobbies[i].used && free_i == GZ_DISC_HOST_LOBBIES) free_i = i;
    }
    if (i == GZ_DISC_HOST_LOBBIES) {
        if (!make || free_i == GZ_DISC_HOST_LOBBIES) return NULL;
        i = free_i;
        memset(&d->lobbies[i], 0, sizeof d->lobbies[i]);
        d->lobbies[i].used = 1;
        memcpy(d->lobbies[i].digest, digest, 32);
    }
    *li = (int)i;
    return &d->lobbies[i];
}

/* The host's lobbies, as its view shows them (GZ_VIEW_HOST_LOBBY): listed
 * and Open (stage 1) -> a listing; no longer Open -> no longer served;
 * started or ended (stage 4 to 7) after a listing -> its withdrawal (W7). */
static void host_follow(gzp_disc_t *d, const gzp_view_t *view)
{
    size_t i;
    for (i = 0; i < GZ_DISC_HOST_LOBBIES; i++) d->lobbies[i].seen = 0;
    for (i = 0; view && i < view->n; i++) {
        const gzp_view_obj_t *o = &view->obj[i];
        gz_bytes_t all = {o->bytes, o->len}, fp, st, outer, ls;
        host_lobby_t *l;
        int li, listed, stage;
        if (o->kind != GZ_VIEW_HOST_LOBBY || gz_rec_find(all, GZ_VHL_FINGERPRINT, &fp) != 1 || fp.len != 32 ||
            gz_rec_find(all, GZ_VHL_STAGE, &st) != 1 || st.len != 1 || gz_rec_find(all, GZ_VHL_OUTER, &outer) != 1)
            continue;
        listed = gz_rec_find(all, GZ_VHL_LISTED, &ls) == 1 && ls.len == 1 && ls.data[0] == 1;
        stage = st.data[0];
        if (!(l = lobby_of(d, fp.data, listed && stage == 1, &li))) continue;
        l->seen = 1;
        if (stage == 1 && listed) {
            if (l->state == HL_NONE || (l->state == HL_LISTED && d->tip + GZP_DISC_RENEW >= l->expiry))
                make_listing(d, li, outer.data, outer.len);
        } else if (stage <= 3) {
            if (l->state == HL_LISTED) gz_disc_host_unlist(d->h, l->digest);
            if (l->state == HL_LISTED || l->state == HL_NOT_ENABLED) l->state = HL_NONE;
        } else if (l->had_listing && l->state != HL_WD_WAITING && l->state != HL_WITHDRAWN &&
                   l->state != HL_NOT_ENABLED) {
            make_withdrawal(d, li);
        }
    }
    /* A lobby gone from the view (forgotten): no longer served. */
    for (i = 0; i < GZ_DISC_HOST_LOBBIES; i++)
        if (d->lobbies[i].used && !d->lobbies[i].seen && !pend_has(d, GZP_DISC_WHAT_LISTING, (int)i) &&
            !pend_has(d, GZP_DISC_WHAT_WITHDRAWAL, (int)i)) {
            if (d->lobbies[i].state == HL_LISTED) gz_disc_host_unlist(d->h, d->lobbies[i].digest);
            if (d->lobbies[i].state != HL_WITHDRAWN) memset(&d->lobbies[i], 0, sizeof d->lobbies[i]);
        }
}

static void host_serve(gzp_disc_t *d)
{
    uint8_t conn[33];
    static uint8_t buf[GZ_DISC_ANSWER_MAX];
    uint16_t kind;
    size_t len;
    int k;
    for (k = 0; k < 64; k++) {
        if (gz_disc_host_next(d->h, gzp_mono_ms(), d->tip, now_s(), conn, &kind, buf, sizeof buf, &len) != GZ_DISC_OK)
            break;
        (void)gzp_net_disc_send(d->net, conn, 0, kind, buf, len);
    }
}

const char *gzp_disc_listed_state(const gzp_disc_t *d, const uint8_t outer_digest[32])
{
    if (!d || !d->host) return NULL;
    for (size_t i = 0; i < GZ_DISC_HOST_LOBBIES; i++) {
        const host_lobby_t *l = &d->lobbies[i];
        if (!l->used || memcmp(l->digest, outer_digest, 32)) continue;
        switch (l->state) {
        case HL_WAITING: return "waiting";
        case HL_LISTED: return "listed";
        case HL_WD_WAITING: return "waiting";
        case HL_WITHDRAWN: return "withdrawn";
        case HL_NOT_ENABLED: return "not_enabled";
        default: return NULL;
        }
    }
    return NULL;
}

/* ---- member -------------------------------------------------------------------- */

int gzp_disc_add_host(gzp_disc_t *d, const uint8_t key[33], const char *address, int chosen, int permanent)
{
    mhost_t *m;
    if (!d || d->host || !address || !address[0] || strlen(address) >= sizeof m->addr || !gzp_net_point_ok(d->net, key))
        return -1;
    if ((m = mhost(d, key)) == NULL) {
        for (size_t i = 0; i < GZP_DISC_HOSTS && !m; i++)
            if (!d->hosts[i].used) m = &d->hosts[i];
        if (!m) return -1;
        memset(m, 0, sizeof *m);
        m->used = 1;
        memcpy(m->key, key, 33);
    }
    snprintf(m->addr, sizeof m->addr, "%s", address);
    if (chosen) m->chosen = 1;
    if (permanent) m->permanent = 1;
    m->until_ms = gzp_mono_ms() + (uint64_t)GZP_DISC_QUERIED_S * 1000u;   /* a queried host: forgotten a day after the last query */
    return 0;
}

void gzp_disc_ask_now(gzp_disc_t *d, const uint8_t key[33])
{
    mhost_t *m = d && !d->host ? mhost(d, key) : NULL;
    if (m) m->now = 1;
}

static const gz_disc_ask_node_t *ask_node(const gzp_disc_t *d, const uint8_t key[33])
{
    for (size_t i = 0; i < GZ_DISC_ASK_NODES; i++)
        if (d->ask->nodes[i].used && !memcmp(d->ask->nodes[i].node, key, 33)) return &d->ask->nodes[i];
    return NULL;
}

static int held_by_reader(const gzp_disc_t *d, const uint8_t digest[32])
{
    for (size_t i = 0; i < d->rd->n_listings; i++)
        if (!memcmp(d->rd->listings[i].listing_digest, digest, 32)) return 1;
    return 0;
}

/* The bytes of a listing the reader just took, under its listing_digest;
 * bytes of versions the reader no longer holds are let go first. */
static void keep_listing(gzp_disc_t *d, const uint8_t *b, size_t n)
{
    gz_disc_listing_t l;
    kept_t *k = NULL;
    size_t i;
    if (gz_disc_listing_parse(b, n, &l) != GZ_DISC_OK || !held_by_reader(d, l.listing_digest)) return;
    for (i = 0; i < GZ_DISC_READER_ALL; i++)
        if (d->kept[i].b && !held_by_reader(d, d->kept[i].digest)) {
            free(d->kept[i].b);
            memset(&d->kept[i], 0, sizeof d->kept[i]);
        }
    for (i = 0; i < GZ_DISC_READER_ALL; i++) {
        if (d->kept[i].b && !memcmp(d->kept[i].digest, l.listing_digest, 32)) return;
        if (!d->kept[i].b && !k) k = &d->kept[i];
    }
    if (!k || !(k->b = malloc(n))) return;
    memcpy(k->b, b, n);
    k->n = n;
    memcpy(k->digest, l.listing_digest, 32);
}

static const kept_t *kept_of(const gzp_disc_t *d, const uint8_t digest[32])
{
    for (size_t i = 0; i < GZ_DISC_READER_ALL; i++)
        if (d->kept[i].b && !memcmp(d->kept[i].digest, digest, 32)) return &d->kept[i];
    return NULL;
}

static void member_poll(gzp_disc_t *d)
{
    uint64_t ms = gzp_mono_ms();
    size_t i, open = 0;
    d->busy = 0;
    for (i = 0; i < GZP_DISC_HOSTS; i++)
        if (d->hosts[i].used && d->hosts[i].state != MH_IDLE) open++;
    gz_disc_asker_tick(d->ask, ms);
    for (i = 0; i < GZP_DISC_HOSTS; i++) {
        mhost_t *m = &d->hosts[i];
        const gz_disc_ask_node_t *x;
        if (!m->used) continue;
        if (!m->permanent && m->state == MH_IDLE && ms >= m->until_ms) {
            char pid[17];
            hex_of(m->key, 8, pid);
            gzp_log("disc-host-expired peer=%s", pid);
            memset(m, 0, sizeof *m);
            continue;
        }
        x = ask_node(d, m->key);
        if (m->state == MH_IDLE && d->have_tip) {
            size_t len = 0;
            /* A host is asked only with an asker's connection free for it
             * (net.h, GZP_DISC_CONNS): a request that could not be sent
             * would lapse and leave the host alone for 10 minutes (F3). */
            if (open >= GZP_DISC_CONNS) {
                d->busy = 1;
                continue;
            }
            gz_disc_err_t e = m->now ? gz_disc_ask_index_now(d->ask, m->key, 0, ms, m->req, sizeof m->req, &len)
                                     : gz_disc_ask_index(d->ask, m->key, 0, ms, m->req, sizeof m->req, &len);
            m->now = 0;
            if (e != GZ_DISC_OK) continue;
            if (m->chosen) gz_disc_asker_choose(d->ask, m->key);
            m->req_len = len;
            if (gzp_net_disc_connect(d->net, m->key, m->addr) != 0) {
                m->req_len = 0; /* the request lapses: F3 leaves the host alone */
                continue;
            }
            m->state = MH_CONNECTING;
            open++;
            d->busy = 1;
        } else if (m->state != MH_IDLE) {
            /* Nothing pending any more (answered, or lapsed after 30 s): closed. */
            if (!x || (!x->idx_pending && !x->n_lst)) gzp_net_disc_close(d->net, m->key);
            d->busy = 1;
        }
    }
}

/* What the reader shows now, and a digest of it (the listing digests in order). */
static size_t shown(gzp_disc_t *d, gz_disc_entry_t *out, uint8_t hash[32])
{
    size_t n = gz_disc_reader_shown(d->rd, d->tip, now_s(), out, GZP_DISC_SHOWN, NULL), i;
    uint8_t all[GZP_DISC_SHOWN * 32 + 1];
    unsigned int hl = 0;
    all[0] = 0;
    for (i = 0; i < n; i++) memcpy(all + 32 * i, out[i].listing_digest, 32);
    if (!EVP_Digest(all, n ? 32 * n : 1, hash, &hl, EVP_sha256(), NULL)) memset(hash, 0, 32);
    return n;
}

/* The coin desk's share of a turn (disc_coins.h), the whole of discovery's
 * chain work, none of it waiting: lookups past their time counted failed, at
 * most GZP_DISC_COIN_ASKS_TURN coins handed to the chain worker, and at most
 * GZP_DISC_REOFFER_TURN parked listings offered to the reader again now that
 * their coin is known (or dropped: coin given up, or parked too long). */
static void coin_turn(gzp_disc_t *d)
{
    gzp_coin_t *due[GZP_DISC_COIN_ASKS_TURN];
    uint64_t ms = gzp_mono_ms();
    size_t n = gzp_coins_due(d->coins, ms, due, GZP_DISC_COIN_ASKS_TURN), i;
    for (i = 0; i < n; i++) {
        gzp_coin_t *c = due[i];
        uint32_t vout = (uint32_t)c->outpoint[32] << 24 | (uint32_t)c->outpoint[33] << 16 |
                        (uint32_t)c->outpoint[34] << 8 | c->outpoint[35];
        char coin[17], pid[17];
        hex_of(c->outpoint, 8, coin);
        hex_of(c->host, 8, pid);
        if (!d->chain) {   /* no chain source: every coin fails closed */
            (void)gzp_coins_answer(d->coins, c->id, NULL, d->tip, ms);
            continue;
        }
        if (gzp_chain_coin(d->chain, c->id, c->outpoint, vout) != 0) {
            gzp_coins_refused(d->coins, c, ms);
            gzp_log("disc-coin-refused coin=%s:%u", coin, vout);
            continue;
        }
        gzp_log("disc-coin-ask id=%llu coin=%s:%u host=%s try=%u", (unsigned long long)c->id, coin, vout, pid,
                c->tries + 1);
    }
    for (i = 0; i < GZP_DISC_REOFFER_TURN; i++) {
        int drop = 0;
        gzp_parked_t *p = gzp_coins_ready(d->coins, d->tip, ms, &drop);
        char pid[17];
        if (!p) break;
        hex_of(p->host, 8, pid);
        if (drop) {
            gzp_log("disc-parked-dropped peer=%s", pid);
        } else {
            gz_disc_err_t e;
            d->cur_host = p->host;
            e = gz_disc_reader_add_listing(d->rd, p->b, p->n, (gz_disc_carrier_t)p->carrier, d->tip, now_s());
            d->cur_host = NULL;
            gzp_log("disc-listing peer=%s kind=%d result=%d reoffer=1", pid, (int)GZ_DISC_ANS_LISTING, (int)e);
            if (e == GZ_DISC_OK) keep_listing(d, p->b, p->n);
        }
        gzp_coins_unpark(p);
    }
}

void gzp_disc_turn(gzp_disc_t *d, const gzp_view_t *view, void (*changed)(void *ctx), void *ctx)
{
    if (!d) return;
    if (d->host) {
        if (!d->have_tip) return;
        host_follow(d, view);
        if (d->index_tip != d->tip) make_index(d);
#ifdef GZP_DISC_SIG_INPUT
        if (d->lie[0]) lie_index(d);
#endif
        host_serve(d);
        return;
    }
    member_poll(d);
    if (d->have_tip) coin_turn(d);
    if (d->have_tip) {
        gz_disc_entry_t out[GZP_DISC_SHOWN];
        uint8_t h[32];
        (void)shown(d, out, h);
        if (memcmp(h, d->shown_hash, 32)) {
            memcpy(d->shown_hash, h, 32);
            gzp_log("disc-shown-changed");
            if (changed) changed(ctx);
        }
    }
}

int gzp_disc_timeout(const gzp_disc_t *d)
{
    if (!d) return -1;
    if (d->host) return 1000;   /* requests are answered in turn, within H2's windows */
    return d->busy || gzp_coins_busy(d->coins) ? 1000 : 10000;
}

/* ---- the API's items ------------------------------------------------------------ */

/* A found lobby's id: the route's lobby form (lob_), never one the core gives (lob_ and hex). */
#define ID_PREFIX "lob_listing_"

static void item_json(gzp_disc_t *d, gz_jw *w, const gz_disc_entry_t *e)
{
    const kept_t *k = kept_of(d, e->listing_digest);
    const mhost_t *m = mhost(d, e->host_key);
    gz_disc_listing_t l;
    gz_terms_outer_t t;
    char hex[67], id[32], host[160], alias[33];
    if (!k || gz_disc_listing_parse(k->b, k->n, &l) != GZ_DISC_OK ||
        gz_terms_decode_outer(l.outer, l.outer_len, gz_lobby_policy(), &t) != GZ_TERMS_OK)
        return;
    gz_jw_obj(w);
    memcpy(id, ID_PREFIX, sizeof ID_PREFIX - 1);
    hex_of(e->listing_id, 8, id + sizeof ID_PREFIX - 1);
    gz_jw_kstr(w, "id", id);
    gz_jw_kstr(w, "source", "listing");
    gz_jw_kbool(w, "verified", 1);
    hex_of(e->host_key, 33, hex);
    gz_jw_kstr(w, "host_key", hex);
    if (m) {
        snprintf(host, sizeof host, "%s@%s", hex, m->addr);
        gz_jw_kstr(w, "host", host);
    } else {
        gz_jw_knull(w, "host");
    }
    hex_of(e->listing_id, 32, hex);
    gz_jw_kstr(w, "lobby_digest", hex);
    gz_jw_key(w, "listing");
    gz_jw_obj(w);
    gz_jw_kint(w, "start_height", e->start_height);
    gz_jw_kint(w, "expiry_height", e->expiry_height);
    gz_jw_kbool(w, "coin_backed", e->coin);
    gz_jw_kint(w, "coin_value_sat", e->coin ? (int64_t)e->value : 0);
    gz_jw_kstr(w, "from", (e->carriers & GZ_DISC_CHOSEN) ? "host_you_added" : "host_list");
    gz_jw_end_obj(w);
    gz_jw_key(w, "terms");
    gz_jw_obj(w);
    if (t.alias_len) {
        memcpy(alias, t.alias, t.alias_len);
        alias[t.alias_len] = 0;
        gz_jw_text(w, "alias", alias, "host", sizeof alias);
    } else {
        gz_jw_knull(w, "alias");
    }
    gz_jw_kint(w, "profile", t.profile);
    gz_jw_kint(w, "target", t.target);
    gz_jw_kint(w, "minimum", t.minimum);
    gz_jw_kint(w, "deadline", (int64_t)t.deadline);
    gz_jw_kint(w, "channel_sat", (int64_t)t.channel_sat);
    gz_jw_kint(w, "lifetime_blocks", t.lifetime_blocks);
    gz_jw_kint(w, "tree_feerate", t.tree_feerate);
    gz_jw_end_obj(w);
    gz_jw_kstr(w, "join_by", "discovery_query");
    gz_jw_end_obj(w);
}

void gzp_disc_items(gzp_disc_t *d, gz_jw *w)
{
    gz_disc_entry_t out[GZP_DISC_SHOWN];
    uint8_t h[32];
    size_t n, i;
    if (!d || d->host || !d->have_tip) return;
    n = shown(d, out, h);
    for (i = 0; i < n; i++) item_json(d, w, &out[i]);
}

int gzp_disc_item(gzp_disc_t *d, const char *id, gz_jw *w)
{
    gz_disc_entry_t out[GZP_DISC_SHOWN];
    uint8_t h[32];
    char want[32];
    size_t n, i;
    if (!d || d->host || !d->have_tip || !id || strncmp(id, ID_PREFIX, sizeof ID_PREFIX - 1) != 0 ||
        strlen(id) != sizeof ID_PREFIX - 1 + 16)
        return 0;
    n = shown(d, out, h);
    for (i = 0; i < n; i++) {
        memcpy(want, ID_PREFIX, sizeof ID_PREFIX - 1);
        hex_of(out[i].listing_id, 8, want + sizeof ID_PREFIX - 1);
        if (!strcmp(want, id)) {
            item_json(d, w, &out[i]);
            return 1;
        }
    }
    return 0;
}

/* ---- the test build's hook -------------------------------------------------------- */

#ifdef GZP_DISC_SIG_INPUT
int gzp_disc_sig_in(gzp_disc_t *d, const uint8_t digest[32], const uint8_t sig[64])
{
    size_t i, len = 0;
    if (!d || !d->host) return -1;
    for (i = 0; i < GZP_DISC_PENDING; i++) {
        pend_t *p = &d->pend[i];
        host_lobby_t *l;
        if (!p->used || memcmp(p->digest, digest, 32)) continue;
        p->used = 0;
        l = p->lobby >= 0 ? &d->lobbies[p->lobby] : NULL;
        if (p->what == GZP_DISC_WHAT_LISTING) {
            if (gz_disc_listing_seal(p->buf, sizeof p->buf, p->body_len, sig, &d->crypto, &len) != GZ_DISC_OK) return -1;
            if (d->lie[0]) {
                gz_disc_listing_t pl;
                gz_disc_entry_hint_t hint;
                gz_terms_outer_t t;
                memcpy(d->lie_listing, p->buf, len);
                d->lie_len = len;
                if (l) l->state = HL_LISTED, l->had_listing = 1, l->expiry = p->expiry;
                /* its own index naming it (the module would not list an expired one) */
                if (gz_disc_listing_parse(p->buf, len, &pl) != GZ_DISC_OK ||
                    gz_terms_decode_outer(pl.outer, pl.outer_len, gz_lobby_policy(), &t) != GZ_TERMS_OK)
                    return -1;
                memset(&hint, 0, sizeof hint);
                memcpy(hint.outer_digest, pl.listing_id, 32);
                hint.deadline = t.deadline;
                hint.profile = t.profile;
                hint.channel_sat = t.channel_sat;
                d->lie_hint = hint;
                d->have_lie_hint = 1;
                d->lie_index_tip = d->tip - 1; /* asked at the next turn (lie_index below) */
                return 0;
            }
            if (gz_disc_host_list(d->h, p->buf, len) != GZ_DISC_OK) return -1;
            if (l) {
                l->state = HL_LISTED;
                l->had_listing = 1;
                l->expiry = p->expiry;
            }
            gzp_log("disc-listed");
        } else if (p->what == GZP_DISC_WHAT_WITHDRAWAL) {
            if (gz_disc_withdrawal_seal(p->buf, sizeof p->buf, p->body_len, sig, &d->crypto, &len) != GZ_DISC_OK ||
                gz_disc_host_withdraw(d->h, p->buf, len, d->tip) != GZ_DISC_OK)
                return -1;
            if (l) l->state = HL_WITHDRAWN;
            gzp_log("disc-withdrawn");
        } else if (p->lobby == -2) {
            if (gz_disc_index_seal(p->buf, sizeof p->buf, p->body_len, sig, &d->crypto, &len) != GZ_DISC_OK) return -1;
            memcpy(d->lie_index, p->buf, len);
            d->lie_index_len = len;
            gzp_log("disc-lie-index");
        } else {
            if (gz_disc_host_index_seal(d->h, p->buf, sizeof p->buf, p->body_len, sig, &len) != GZ_DISC_OK) return -1;
            gzp_log("disc-index-signed as_of=%u", (unsigned)p->as_of);
        }
        return 0;
    }
    return -1;
}

void gzp_disc_test_lie(gzp_disc_t *d, const char *how)
{
    if (d) snprintf(d->lie, sizeof d->lie, "%s", how);
}

int gzp_disc_test_anchor(gzp_disc_t *d, const uint8_t *anchor, size_t len)
{
    if (!d || len > sizeof d->anchor) return -1;
    memcpy(d->anchor, anchor, len);
    d->anchor_len = len;
    return 0;
}

/* The lying host's own index naming its one listing, signed again at each
 * tip like an honest one (Q1's 6 blocks). */
static void lie_index(gzp_disc_t *d)
{
    pend_t *q;
    if (!d->have_lie_hint || d->lie_index_tip == d->tip || pend_has(d, GZP_DISC_WHAT_INDEX, -2) || !(q = pend_new(d)))
        return;
    if (gz_disc_index_prepare(d->ctx.chain, d->host_key, d->tip, &d->lie_hint, 1, q->buf, sizeof q->buf, &q->body_len,
                              q->digest) != GZ_DISC_OK)
        return;
    q->what = GZP_DISC_WHAT_INDEX;
    q->lobby = -2;
    d->lie_index_tip = d->tip;
    (void)pend_ask(d, q);
}

/* The lying host answers by itself, past the module's checks and budgets:
 * its index names its one listing; a listing request gets that listing
 * (with a flipped signature bit for "badsig"), or a record over the limit
 * ("oversize"); "flood" adds 64 unasked answers. */
static void lie_receive(gzp_disc_t *d, const uint8_t key[33], uint16_t kind)
{
    static uint8_t out[GZ_DISC_ANSWER_MAX + 2048];
    size_t len = 0;
    if (kind == GZ_DISC_KIND_INDEX_REQ && d->lie_index_len &&
        gz_disc_index_msg_build(d->lie_index, d->lie_index_len, out, sizeof out, &len) == GZ_DISC_OK)
        (void)gzp_net_disc_send(d->net, key, 0, GZ_DISC_KIND_INDEX, out, len);
    if (kind == GZ_DISC_KIND_LISTING_REQ && d->lie_len) {
        uint8_t l[GZ_DISC_LISTING_MAX];
        memcpy(l, d->lie_listing, d->lie_len);
        if (!strcmp(d->lie, "badsig") || !strcmp(d->lie, "flood")) l[d->lie_len - 1] ^= 1;
        if (!strcmp(d->lie, "oversize")) {
            /* record 2 of 4,817 + 1,000 bytes: past the answer's limit */
            size_t n = GZ_DISC_LISTING_MAX + 1000;
            out[0] = 2;
            out[1] = 0xfd;
            out[2] = (uint8_t)(n >> 8);
            out[3] = (uint8_t)n;
            memset(out + 4, 0x42, n);
            memcpy(out + 4, l, d->lie_len);
            (void)gzp_net_disc_send(d->net, key, 0, GZ_DISC_KIND_LISTING, out, n + 4);
        } else if (gz_disc_answer_build(GZ_DISC_ANS_LISTING, l, d->lie_len, out, sizeof out, &len) == GZ_DISC_OK) {
            (void)gzp_net_disc_send(d->net, key, 0, GZ_DISC_KIND_LISTING, out, len);
        }
    }
    if (!strcmp(d->lie, "flood") && d->lie_len) {
        uint8_t l[GZ_DISC_LISTING_MAX];
        memcpy(l, d->lie_listing, d->lie_len);
        l[d->lie_len - 1] ^= 1;
        if (gz_disc_answer_build(GZ_DISC_ANS_LISTING, l, d->lie_len, out, sizeof out, &len) == GZ_DISC_OK)
            for (int i = 0; i < 64; i++) (void)gzp_net_disc_send(d->net, key, 0, GZ_DISC_KIND_LISTING, out, len);
    }
}
#endif

void gzp_disc_api_changed(void *api)
{
    gzp_api_t *a = api;
    if (a && a->srv) gz_api_notify(a->srv, "lobby", NULL);
}

#ifdef GZP_TEST_BUILD
void gzp_disc_test_line(gzp_disc_t *d, const char *w, const char *a1, const char *a2)
{
#ifdef GZP_DISC_SIG_INPUT
    uint8_t dg[32], sig[64], an[GZ_DISC_ANCHOR_MAX];
    if (!strcmp(w, "disc-sig") && a1 && a2 && strlen(a1) == 64 && strlen(a2) == 128 && gzp_unhex(a1, 64, dg, 32) &&
        gzp_unhex(a2, 128, sig, 64)) {
        gzp_log("disc-sig-in result=%d", gzp_disc_sig_in(d, dg, sig));
        return;
    }
    if (!strcmp(w, "disc-lie") && a1) {
        gzp_disc_test_lie(d, a1);
        gzp_log("disc-lie how=%s", a1);
        return;
    }
    if (!strcmp(w, "disc-anchor") && a1 && strlen(a1) % 2 == 0 && strlen(a1) / 2 <= sizeof an &&
        gzp_unhex(a1, strlen(a1), an, strlen(a1) / 2)) {
        gzp_log("disc-anchor result=%d", gzp_disc_test_anchor(d, an, strlen(a1) / 2));
        return;
    }
#else
    (void)d;
    (void)a1;
    (void)a2;
    if (!strcmp(w, "disc-sig")) {
        gzp_log("disc listing signing is not enabled (the signer has no purpose for it yet)");
        return;
    }
#endif
    gzp_log("test-command bad line");
}
#endif
