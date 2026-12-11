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

/* The penalties sent and not yet seen buried (M-2, rev2nd203 M-R2-1): each
 * is sent again at every new tip until the outpoint it spends is spent by a
 * transaction LW_BURIAL blocks deep. A spend seen in a mempool, or in fewer
 * blocks, is not the end: a mempool may drop it and a reorganisation may undo
 * it, and the chain port does not tell the watcher when a spend goes away. */
#define LW_BURIAL 3u   /* B's default (gz_node_config_t.funding_burial); no option sets B today. Below the
                          * channel part's CHP_BURY (6), which releases the node's watches (C486 (3)) */
#define LW_MAX_PENDING (GZP_LW_MAX_CH * 2u * GZ_CH_MAX_PENALTY)
static struct {
    uint32_t ch, pen;
    uint8_t txid[32], prev_txid[32];
    uint32_t prev_vout;
    int done;
} PENDING[LW_MAX_PENDING];

static int is_pending(const gzp_lwatch_t *w, const uint8_t txid[32])
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++)
        if (!memcmp(PENDING[i].txid, txid, 32)) return 1;
    return 0;
}

static uint32_t still_pending(const gzp_lwatch_t *w)
{
    uint32_t i, n = 0;
    for (i = 0; i < w->n_pending; i++) n += !PENDING[i].done;
    return n;
}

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
    /* rev2nd203 M-1: no chain port, nobody watches. A test build with test
     * commands still reads the file and takes injected reports (the penalty
     * bytes are checked), and reports every broadcast not sent. */
    if (!chain || !chain->active) {
        w->no_chain = 1;
        w->reason = "no_chain";
        if (!test_commands) {
            gzp_log("lwatch state=nobody_locked reason=no_chain");
            return 0;
        }
    }
    /* rule 7: a short file is used for what it holds, and said */
    if (w->no_chain) {
    } else if (pf->state == GZP_PF_SHORT) w->reason = "penalty_file_short";
    /* rule 4 (rev2nd203 H-1): a file was found newer than the journal; it
     * was kept and merged, and the journal is behind until the person acts */
    else if (pf->newer_kept) w->reason = "bundle_kept_as_newer";
    (void)gzp_pfile_each(pf, load_one, w);
    w->running = 1;
    for (i = 0; i < w->n_ch && !w->no_chain; i++) {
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
    gzp_log("lwatch state=%s reason=%s channels=%u entries=%llu file_count=%llu record_count=%llu file=%s newer=%d",
            w->no_chain ? "nobody_locked" : "watcher_locked", w->reason ? w->reason : "null", (unsigned)w->n_ch,
            (unsigned long long)w->entries, (unsigned long long)pf->count, (unsigned long long)pf->rec_count,
            gzp_pfile_state_name(pf->state), pf->newer_kept);
    return 0;
}

void gzp_lwatch_stop(gzp_lwatch_t *w)
{
    if (w->running)
        gzp_log("lwatch stopped channels=%u pending=%u rebroadcasts=%llu", (unsigned)w->n_ch, (unsigned)still_pending(w),
                (unsigned long long)w->rebroadcasts);
    memset(FILES, 0, sizeof FILES);
    memset(PENDING, 0, sizeof PENDING);
    w->running = 0;
    w->n_ch = 0;
    w->n_pending = 0;
}

/* ---- sending, and sending again (exit.md 5.4) ------------------------------ */

/* 1 when the bytes went to a chain port that takes them (not "no chain"). */
static int send_pen(gzp_lwatch_t *w, const gz_chw_file_t *f, uint32_t i)
{
    const gz_chw_pen_t *p = &f->pen[i];
    const uint8_t *raw = gz_chw_raw(f, i); /* the file's bytes for penalty i */
    if (!raw) {
        gzp_log("lwatch-penalty-no-bytes pen=%u", (unsigned)i);
        return 0;
    }
#ifdef GZP_TEST_BUILD
    {
        char *hex = malloc(2u * p->len + 1);
        if (!hex) abort();
        gzp_hex(raw, p->len, hex);
        gzp_log("test-broadcast-raw len=%u hex=%s", (unsigned)p->len, hex);
        free(hex);
    }
#endif
    if (w->no_chain) return 0;
    return gzp_chain_broadcast(w->chain, raw, p->len, NULL) == 0;
}

static void pend(gzp_lwatch_t *w, uint32_t ch, uint32_t pen, const gz_chw_pen_t *p)
{
    char a[65];
    if (is_pending(w, p->txid)) return;
    if (w->n_pending == LW_MAX_PENDING) {
        gzp_log("lwatch-pending-full");
        return;
    }
    PENDING[w->n_pending].ch = ch;
    PENDING[w->n_pending].pen = pen;
    memcpy(PENDING[w->n_pending].txid, p->txid, 32);
    memcpy(PENDING[w->n_pending].prev_txid, p->prev_txid, 32);
    PENDING[w->n_pending].prev_vout = p->prev_vout;
    PENDING[w->n_pending].done = 0;
    w->n_pending++;
    if (w->no_chain) return;
    gzp_hex(p->prev_txid, 32, a);
    gzp_log("lwatch-watch-outpoint txid=%s vout=%u", a, (unsigned)p->prev_vout);
    /* watched to LW_BURIAL: its spend is reported at each depth up to buried */
    if (gzp_chain_watch_outpoint(w->chain, p->prev_txid, p->prev_vout, LW_BURIAL, 0) != 0)
        gzp_log("lwatch-watch-refused txid=%s vout=%u", a, (unsigned)p->prev_vout);
}

/* A new tip: every pending penalty again. */
static void resend_all(gzp_lwatch_t *w)
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++) {
        const gz_chw_pen_t *p;
        char a[65];
        int sent;
        if (PENDING[i].done) continue;
        p = &FILES[PENDING[i].ch].pen[PENDING[i].pen];
        sent = send_pen(w, &FILES[PENDING[i].ch], PENDING[i].pen);
        w->rebroadcasts++;
        hex_rev(p->txid, a);
        gzp_log("lwatch-penalty-rebroadcast txid=%s tip=%u sent=%d", a, (unsigned)w->tip, sent);
    }
}

/* The outpoint a pending penalty spends is spent. Buried (LW_BURIAL deep):
 * by the penalty, confirmed; by anything else, nothing left to send. Not
 * yet buried (in a mempool, or fewer blocks): only reported, and the
 * penalty stays pending, sent again at every new tip (rev2nd203 M-R2-1). */
static void pending_spent(gzp_lwatch_t *w, const gz_chain_event_t *ce)
{
    uint32_t i;
    for (i = 0; i < w->n_pending; i++) {
        char a[65], b[65];
        int own;
        if (PENDING[i].done || memcmp(PENDING[i].prev_txid, ce->outpoint.txid, 32) != 0 ||
            PENDING[i].prev_vout != ce->outpoint.vout)
            continue;
        own = memcmp(PENDING[i].txid, ce->txid, 32) == 0;
        hex_rev(PENDING[i].txid, a);
        hex_rev(ce->txid, b);
        if (ce->confirmations < LW_BURIAL) {
            gzp_log("lwatch-penalty-spend txid=%s spender=%s own=%d confirmations=%u buried=0", a, b, own,
                    (unsigned)ce->confirmations);
            continue;
        }
        PENDING[i].done = 1;
        gzp_log("lwatch-penalty-%s txid=%s spender=%s confirmations=%u", own ? "confirmed" : "outpoint-taken", a, b,
                (unsigned)ce->confirmations);
    }
}

/* ---- a spend --------------------------------------------------------------- */

static void act_on(gzp_lwatch_t *w, uint32_t fi, const gz_chain_event_t *ce)
{
    gz_chw_file_t *f = &FILES[fi];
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
            const gz_chw_pen_t *p = &f->pen[x->pen];
            gz_chpf_claim_t c;
            int sent;
            /* the same spend reported again (a mempool, then each block): already answered;
             * sending again is resend_all's (rev2nd203 M-R2-1) */
            if (is_pending(w, p->txid)) continue;
            sent = send_pen(w, f, x->pen);
            hex_rev(p->txid, a);
            hex_rev(p->prev_txid, b);
            gzp_log("lwatch-penalty target=%u txid=%s spends=%s:%u in=%llu out=%llu fee=%llu sent=%d", p->target, a, b,
                    (unsigned)p->prev_vout, (unsigned long long)p->in_value, (unsigned long long)p->out_value,
                    (unsigned long long)p->fee, sent);
            pend(w, fi, x->pen, p);
            memset(&c, 0, sizeof c);
            c.kind = o.what == GZ_CHW_SECOND_STAGE ? GZ_CHPF_CLAIM_SECOND : GZ_CHPF_CLAIM_BREACH;
            memcpy(c.funding_txid, f->funding_txid, 32);
            c.funding_vout = f->funding_vout;
            c.n = o.n;
            memcpy(c.spender, ce->txid, 32);
            memcpy(c.penalty_txid, p->txid, 32);
            c.height = w->tip;
            c.written_while_locked = 1;
            gzp_log("lwatch-claim written=%d txid=%s sent=%d", gzp_pfile_log_append(w->pf, &c) == 0, a, sent);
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
        int newer = ev->u.chain.height > w->tip;
        w->tip = ev->u.chain.height;
        if (newer) resend_all(w);   /* exit.md 5.4: every block until it confirms */
        return;
    }
    if (ev->u.chain.kind != GZ_CHAIN_OUTPOINT_SPENT) return;
    pending_spent(w, &ev->u.chain);
    for (i = 0; i < w->n_ch; i++) act_on(w, i, &ev->u.chain);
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
/* Test build: "chain-spend OUTPOINT_TXID VOUT SPENDER_TXID [CONFIRMATIONS]"
 * and "tip H", as the executor's test commands give them (display order). */
static void test_line(gzp_lwatch_t *w, char *line)
{
    gz_event_t ev;
    char *sv = NULL, *word = strtok_r(line, " ", &sv), *a1 = strtok_r(NULL, " ", &sv), *a2 = strtok_r(NULL, " ", &sv),
         *a3 = strtok_r(NULL, " ", &sv), *a4 = strtok_r(NULL, " ", &sv);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    if (word && !strcmp(word, "chain-spend") && a1 && a2 && a3 && strlen(a1) == 64 && strlen(a3) == 64 &&
        gzp_unhex(a1, 64, ev.u.chain.outpoint.txid, 32) && gzp_unhex(a3, 64, ev.u.chain.txid, 32)) {
        ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
        ev.u.chain.outpoint.vout = (uint32_t)strtoul(a2, NULL, 10);
        ev.u.chain.confirmations = a4 ? (uint32_t)strtoul(a4, NULL, 10) : 1;
        gzp_log("lwatch-test-chain-spend vout=%u confirmations=%u", ev.u.chain.outpoint.vout,
                ev.u.chain.confirmations);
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

/* The claims of the last locked run, read at unlock and given to the node
 * (rev2nd203 M-6), which records and checks them. */
#define MAX_CLAIMS 64u
static gz_chpf_claim_t CLAIMS[MAX_CLAIMS];
static uint32_t N_CLAIMS;

static void claim_one(void *ctx, const gz_chpf_claim_t *c)
{
    char a[65];
    (void)ctx;
    hex_rev(c->penalty_txid, a);
    gzp_log("lwatch-claim-loaded kind=%u n=%llu penalty=%s written_while_locked=%u chain_checked=0 "
            "shown=reported_while_locked_not_checked",
            c->kind, (unsigned long long)c->n, a, (unsigned)c->written_while_locked);
    if (N_CLAIMS < MAX_CLAIMS) CLAIMS[N_CLAIMS++] = *c;
    else gzp_log("lwatch-claims-full");
}

uint64_t gzp_lwatch_claims_load(gzp_pfile_t *pf)
{
    N_CLAIMS = 0;
    if (!pf || !pf->kb) return 0;
    return gzp_pfile_log_each(pf, claim_one, NULL);
}

uint32_t gzp_lwatch_claims_n(void)
{
    return N_CLAIMS;
}

const gz_chpf_claim_t *gzp_lwatch_claim(uint32_t i)
{
    return i < N_CLAIMS ? &CLAIMS[i] : NULL;
}
