/* The locked watcher (lwatch.h; SL2-D1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. */
#define _POSIX_C_SOURCE 200809L
#include "lwatch.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gazpacho/channel_engine.h"
#include "gazpacho/envelope.h"
#include "gzp.h"

#define S3_TYPE 0x0005000cu

/* Large: one set per process, the locked watcher's. */
static gz_chw_file_t FILES[GZP_LW_MAX_CH];

static void hex_rev(const uint8_t txid[32], char out[65])
{
    uint8_t r[32];
    for (int i = 0; i < 32; i++) r[i] = txid[31 - i];
    gzp_hex(r, 32, out);
}

/* ---- loading the file ------------------------------------------------------ */

static void load_one(void *ctx, const gz_chpf_entry_t *e)
{
    gzp_lwatch_t *w = ctx;
    uint32_t i;
    gz_chw_file_t *f = NULL;
    gz_chw_err_t r;
    for (i = 0; i < w->n_ch; i++)
        if (memcmp(FILES[i].funding_txid, e->funding_txid, 32) == 0 && FILES[i].funding_vout == e->funding_vout)
            f = &FILES[i];
    if (!f) {
        if (w->n_ch >= GZP_LW_MAX_CH) {
            w->reason = "penalty_file_short";   /* more channels than it can hold: some answers missing */
            return;
        }
        f = &FILES[w->n_ch++];
        gz_chw_init(f, e->funding_txid, e->funding_vout);
    }
    r = gz_chw_add(f, e->n, e->pen, e->n_pen);
    if (r == GZ_CHW_OK) w->entries++;
    else w->reason = "penalty_file_short";
}

int gzp_lwatch_start(gzp_lwatch_t *w, gzp_pfile_t *pf, gzp_chain_t *chain, int test_commands)
{
    uint32_t i;
    memset(w, 0, sizeof *w);
    w->pf = pf;
    w->chain = chain;
    w->test_commands = test_commands;
    if (!pf || pf->state == GZP_PF_OFF) {
        w->reason = "no_key_store";
        gzp_log("lwatch state=nobody_locked reason=no_key_store");
        return 0;
    }
    if (pf->state == GZP_PF_KEY_UNAVAILABLE) {
        w->reason = "bundle_key_unavailable";
        gzp_log("lwatch state=nobody_locked reason=bundle_key_unavailable");
        return 0;
    }
    /* rule 7: a short file is used for what it holds, and said */
    if (pf->state == GZP_PF_SHORT) w->reason = "penalty_file_short";
    (void)gzp_pfile_each(pf, load_one, w);
    w->running = 1;
    for (i = 0; i < w->n_ch; i++) {
        char hex[65];
        gzp_hex(FILES[i].funding_txid, 32, hex);
        gzp_log("lwatch-watch-outpoint txid=%s vout=%u", hex, (unsigned)FILES[i].funding_vout); /* internal order, as watch-outpoint */
        if (gzp_chain_watch_outpoint(chain, FILES[i].funding_txid, FILES[i].funding_vout, 1, 0) != 0) {
            w->running = 0;
            w->reason = NULL;
            gzp_log("lwatch state=nobody_locked reason=chain_refused");
            return -1;
        }
    }
    gzp_log("lwatch state=watcher_locked reason=%s channels=%u entries=%llu file_count=%llu record_count=%llu",
            w->reason ? w->reason : "null", (unsigned)w->n_ch, (unsigned long long)w->entries,
            (unsigned long long)pf->count, (unsigned long long)pf->rec_count);
    return 0;
}

void gzp_lwatch_stop(gzp_lwatch_t *w)
{
    if (w->running) gzp_log("lwatch stopped channels=%u", (unsigned)w->n_ch);
    memset(FILES, 0, sizeof FILES);
    w->running = 0;
    w->n_ch = 0;
}

/* ---- a spend --------------------------------------------------------------- */

static void act_on(gzp_lwatch_t *w, gz_chw_file_t *f, const gz_chain_event_t *ce)
{
    static gz_chw_out_t o;
    uint32_t j;
    char a[65], b[65];
    /* No live commitment: the locked watcher holds none (8.7.2), so a
     * close by a commitment that is not revoked is only reported. */
    gz_chw_on_spend(f, NULL, 0, ce->outpoint.txid, ce->outpoint.vout, ce->txid, &o);
    if (o.what == GZ_CHW_NONE) return;
    hex_rev(ce->outpoint.txid, a);
    hex_rev(ce->txid, b);
    gzp_log("lwatch-spent what=%u n=%llu outpoint=%s:%u spender=%s", (unsigned)o.what, (unsigned long long)o.n, a,
            (unsigned)ce->outpoint.vout, b);
    for (j = 0; j < o.n_act; j++) {
        const gz_chw_act_t *x = &o.act[j];
        if (x->kind == GZ_CHW_ACT_BROADCAST) {
            const gz_ch_penalty_signed_t *p = &f->pen[x->pen];
            gz_chpf_claim_t c;
            int r;
#ifdef GZP_TEST_BUILD
            {
                char *hex = malloc(2u * p->len + 1);
                if (!hex) abort();
                gzp_hex(p->raw, p->len, hex);
                gzp_log("test-broadcast-raw len=%u hex=%s", (unsigned)p->len, hex);
                free(hex);
            }
#endif
            r = gzp_chain_broadcast(w->chain, p->raw, p->len, NULL);
            hex_rev(p->txid, a);
            hex_rev(p->prev_txid, b);
            gzp_log("lwatch-penalty target=%u txid=%s spends=%s:%u in=%llu out=%llu fee=%llu sent=%d", p->target, a, b,
                    (unsigned)p->prev_vout, (unsigned long long)p->in_value, (unsigned long long)p->out_value,
                    (unsigned long long)p->fee, r == 0);
            memset(&c, 0, sizeof c);
            c.kind = o.what == GZ_CHW_SECOND_STAGE ? GZ_CHPF_CLAIM_SECOND : GZ_CHPF_CLAIM_BREACH;
            memcpy(c.funding_txid, f->funding_txid, 32);
            c.funding_vout = f->funding_vout;
            c.n = o.n;
            memcpy(c.spender, ce->txid, 32);
            memcpy(c.penalty_txid, p->txid, 32);
            c.height = w->tip;
            c.written_while_locked = 1;
            gzp_log("lwatch-claim written=%d txid=%s", gzp_pfile_log_append(w->pf, &c) == 0, a);
        } else if (x->kind == GZ_CHW_ACT_WATCH) {
            gzp_hex(x->txid, 32, a);
            gzp_log("lwatch-watch-outpoint txid=%s vout=%u", a, (unsigned)x->vout);
            if (gzp_chain_watch_outpoint(w->chain, x->txid, x->vout, 1, 0) != 0)
                gzp_log("lwatch-watch-refused txid=%s vout=%u", a, (unsigned)x->vout);
        }
    }
}

static void on_event(gzp_lwatch_t *w, const gz_event_t *ev)
{
    uint32_t i;
    if (ev->kind != GZ_EVENT_CHAIN) return;
    if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP) {
        w->tip = ev->u.chain.height;
        return;
    }
    if (ev->u.chain.kind != GZ_CHAIN_OUTPOINT_SPENT) return;
    for (i = 0; i < w->n_ch; i++) act_on(w, &FILES[i], &ev->u.chain);
}

size_t gzp_lwatch_pollfds(gzp_lwatch_t *w, struct pollfd *fds, size_t cap, int *timeout)
{
    size_t n = 0;
    if (!w->running) return 0;
    if (cap > n && gzp_chain_fd(w->chain) >= 0) {
        fds[n].fd = gzp_chain_fd(w->chain);
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        n++;
    }
#ifdef GZP_TEST_BUILD
    if (w->test_commands && cap > n) {
        fds[n].fd = 0;
        fds[n].events = POLLIN;
        fds[n].revents = 0;
        n++;
    }
#endif
    {
        int t = gzp_chain_timeout(w->chain, 0);
        if (t >= 0 && (*timeout < 0 || t < *timeout)) *timeout = t;
    }
    return n;
}

#ifdef GZP_TEST_BUILD
/* Test build: "chain-spend OUTPOINT_TXID VOUT SPENDER_TXID" and "tip H", as
 * the executor's test commands give them (display order). */
static void test_line(gzp_lwatch_t *w, char *line)
{
    gz_event_t ev;
    char *sv = NULL, *word = strtok_r(line, " ", &sv), *a1 = strtok_r(NULL, " ", &sv), *a2 = strtok_r(NULL, " ", &sv),
         *a3 = strtok_r(NULL, " ", &sv);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    if (word && !strcmp(word, "chain-spend") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
        gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.confirmations = 1;
        gzp_log("lwatch-test-chain-spend vout=%u", ev.u.chain.outpoint.vout);
        on_event(w, &ev);
    } else if (word && !strcmp(word, "tip") && a1) {
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = (uint32_t)strtoul(a1, NULL, 10);
        gzp_log("lwatch-test-tip height=%u", ev.u.chain.height);
        on_event(w, &ev);
    }
}

static void read_lines(gzp_lwatch_t *w)
{
    for (;;) {
        char *nl;
        ssize_t r = 0;
        if (w->in_len < sizeof w->in - 1) {
            r = read(0, w->in + w->in_len, sizeof w->in - 1 - w->in_len);
            if (r > 0) w->in_len += (size_t)r;
        }
        w->in[w->in_len] = 0;
        nl = memchr(w->in, '\n', w->in_len);
        if (!nl) {
            if (w->in_len == sizeof w->in - 1) w->in_len = 0;
            return;
        }
        *nl = 0;
        {
            size_t n = (size_t)(nl - w->in) + 1;
            test_line(w, w->in);
            memmove(w->in, w->in + n, w->in_len - n);
            w->in_len -= n;
        }
        if (r <= 0 && !memchr(w->in, '\n', w->in_len)) return;
    }
}
#endif

void gzp_lwatch_dispatch(gzp_lwatch_t *w, const struct pollfd *fds, size_t n)
{
    size_t i;
    if (!w->running) return;
    for (i = 0; i < n; i++) {
        if (!fds[i].revents) continue;
#ifdef GZP_TEST_BUILD
        if (fds[i].fd == 0 && w->test_commands) {
            read_lines(w);
            continue;
        }
#endif
    }
    (void)gzp_chain_retry(w->chain);
    for (;;) {
        gz_event_t ev;
        if (!gzp_chain_take(w->chain, &ev)) break;
        on_event(w, &ev);
    }
}

/* ---- the unlocked node's side ---------------------------------------------- */

int gzp_lwatch_entry_of(const gz_record_t *r, gz_chpf_entry_t *e)
{
    gz_bytes_t v;
    uint32_t flags;
    size_t cnt;
    if (r->type != S3_TYPE) return 0;
    if (gz_rec_find(r->bytes, 4, &v) != 1 || v.len != 4) return -1;
    flags = gz_get_u32(v.data);
    if (!(flags & GZ_CHE_REC_S3)) return -1;
    if (gz_rec_find(r->bytes, 10, &v) != 1) return 0;   /* the host's S3: no penalties */
    if (v.len == 0 || v.len % sizeof e->pen[0] != 0 || (cnt = v.len / sizeof e->pen[0]) > GZ_CH_MAX_PENALTY) return -1;
    memset(e, 0, sizeof *e);
    memcpy(e->pen, v.data, v.len);
    e->n_pen = (uint32_t)cnt;
    if (gz_rec_find(r->bytes, 8, &v) != 1 || v.len != 8) return -1;
    e->n = gz_get_u64(v.data);
    if (gz_rec_find(r->bytes, 2, &v) != 1 || v.len != 32) return -1;
    memcpy(e->funding_txid, v.data, 32);   /* the channel id is the leaf transaction's txid (chanpart.c) */
    e->funding_vout = 0;
    memcpy(e->trigger, e->pen[0].prev_txid, 32);
    return 1;
}

/* The claims of the last locked run, until each is proven. */
#define MAX_CLAIMS 64u
static struct {
    gz_chpf_claim_t c;
    int fact;
} CLAIMS[MAX_CLAIMS];
static uint32_t N_CLAIMS;

static void claim_one(void *ctx, const gz_chpf_claim_t *c)
{
    char a[65];
    (void)ctx;
    hex_rev(c->penalty_txid, a);
    gzp_log("lwatch-claim-loaded kind=%u n=%llu penalty=%s written_while_locked=%u chain_checked=0 "
            "shown=reported_while_locked_not_checked",
            c->kind, (unsigned long long)c->n, a, (unsigned)c->written_while_locked);
    if (N_CLAIMS < MAX_CLAIMS) {
        CLAIMS[N_CLAIMS].c = *c;
        CLAIMS[N_CLAIMS].fact = 0;
        N_CLAIMS++;
    }
}

uint64_t gzp_lwatch_claims_load(gzp_pfile_t *pf)
{
    N_CLAIMS = 0;
    if (!pf || !pf->kb) return 0;
    return gzp_pfile_log_each(pf, claim_one, NULL);
}

typedef struct {
    const gz_chpf_claim_t *c;
    const gz_chpf_seen_t *seen;
    int fact;
} check_t;

static void check_one(void *ctx, const gz_chpf_entry_t *e)
{
    check_t *k = ctx;
    if (memcmp(e->funding_txid, k->c->funding_txid, 32) != 0 || e->n != k->c->n) return;
    if (gz_chpf_claim_fact(k->c, e, k->seen)) k->fact = 1;
}

void gzp_lwatch_claims_seen(gzp_pfile_t *pf, const gz_chain_event_t *ce)
{
    uint32_t i;
    gz_chpf_seen_t seen;
    if (!pf || ce->kind != GZ_CHAIN_OUTPOINT_SPENT) return;
    memcpy(seen.txid, ce->txid, 32);
    memcpy(seen.prev_txid, ce->outpoint.txid, 32);
    seen.prev_vout = ce->outpoint.vout;
    seen.confirmations = ce->confirmations;
    for (i = 0; i < N_CLAIMS; i++) {
        check_t k;
        char a[65];
        if (CLAIMS[i].fact || memcmp(CLAIMS[i].c.penalty_txid, ce->txid, 32) != 0) continue;
        k.c = &CLAIMS[i].c;
        k.seen = &seen;
        k.fact = 0;
        /* the entries the unlocked node rebuilt from its journal, never the claim's */
        (void)gzp_pfile_each(pf, check_one, &k);
        hex_rev(CLAIMS[i].c.penalty_txid, a);
        if (k.fact) {
            CLAIMS[i].fact = 1;
            gzp_log("lwatch-claim-checked n=%llu penalty=%s written_while_locked=1 chain_checked=1 shown=fact",
                    (unsigned long long)CLAIMS[i].c.n, a);
        } else {
            gzp_log("lwatch-claim-unproven n=%llu penalty=%s confirmations=%u shown=reported_while_locked_not_checked",
                    (unsigned long long)CLAIMS[i].c.n, a, (unsigned)ce->confirmations);
        }
    }
}
