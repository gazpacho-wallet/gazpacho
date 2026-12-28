/* SPDX-License-Identifier: MIT */
/* The chain sources in the running program: the monitor, the swap rule and the settings store (csrc.h). */
#include "csrc.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gazpacho/chain.h"
#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_electrum.h"
#endif
#include "datadir.h"
#include "gzp.h"

#define CSRC_MONITOR_MS 15000u   /* how often each source is read */

struct gzp_csrc {
    gzp_chain_t *c;
    pthread_t th;
    int started;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int stop;
    int poke;              /* read again now (a new pending set, a tip that moved under a ready swap) */
    gz_network network;
    gzp_chain_opts_t opts;
    uint32_t monitor_ms;
    /* the active set: what the worker asks */
    size_t n;
    gz_source_spec act[GZP_CHAIN_SERVERS];
    gzp_src_status_t st[GZP_CHAIN_SERVERS];
    uint32_t set_gen;
    /* the pending set */
    size_t n_pend;
    gz_source_spec pend[GZP_CHAIN_SERVERS];
    gzp_src_status_t pst[GZP_CHAIN_SERVERS];
    uint32_t pend_gen;
    int pend_state;
    char pend_why[200];
    /* the pending set's clients, made by the monitor once every pending source synced to the told tip */
    int prepared;
    uint32_t prepared_gen;
    gz_chain_tip prepared_tip;
    int busy;              /* the loop is swapping: the clients are out */
    gzp_chain_client_t pw, pl;
    int tips_disagree;
    uint32_t version;
    int accept_one;
    int from_settings;
    uint32_t gen;
    /* waiting (csrc.h), the person's acceptance of the others alone, a confirmed forced swap */
    int waiting;
    uint64_t waiting_since;
    char unreachable[200];
    uint64_t accepted_at;
    uint32_t ended_count;  /* acceptances ended (c->acc.ended_count) when last shown */
    uint32_t force_gen;    /* the pending set whose swap the person confirmed (pend_gen + 1: none) */
    int forced;
    /* the mempool minimum the loop asked for (csrc.h): asked, and answered, so many times */
    uint32_t mm_asked, mm_done, mm_taken;
    int mm_answered;
    uint64_t mm_value;
};

const char *gzp_src_state_name(int s)
{
    switch (s) {
    case GZP_SRC_CHECKING: return "checking";
    case GZP_SRC_OK: return "ok";
    case GZP_SRC_LAGGING: return "lagging";
    case GZP_SRC_UNREACHABLE: return "unreachable";
    case GZP_SRC_KEY_UNCONFIRMED: return "key_unconfirmed";
    case GZP_SRC_KEY_CHANGED: return "key_changed";
    case GZP_SRC_WRONG_NETWORK: return "wrong_network";
    case GZP_SRC_REFUSED: return "refused";
    default: return "unknown";
    }
}

/* ---- the monitor thread ------------------------------------------------------------------------------------- */

/* One probe: a client over one source, the monitor's own. */
typedef struct {
    gzp_chain_client_t k;
    int open;
    int net_ok;            /* its block 0 was checked */
    int lag_runs;
    int dis_runs;
    char open_why[160];
} probe_t;

static void probes_close(probe_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (p[i].open) gzp_chain_client_close(&p[i].k);
        memset(&p[i], 0, sizeof p[i]);
    }
}

static void probes_open(struct gzp_csrc *cs, probe_t *p, const gz_source_spec *src, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        memset(&p[i], 0, sizeof p[i]);
        p[i].open = gzp_chain_client_open(&p[i].k, &src[i], 1, cs->network, 0, &cs->opts, p[i].open_why,
                                          sizeof p[i].open_why) == 0;
        if (!p[i].open) gzp_chain_client_close(&p[i].k);
    }
}

/* Reads one source: its network once, its tip, and (Electrum over TLS) the key it showed. */
static void probe_read(struct gzp_csrc *cs, probe_t *p, const gz_source_spec *s, gzp_src_status_t *out)
{
    gz_chain_result r;
#ifdef GZP_HAVE_CURL
    gz_electrum_state es;
#endif
    memset(out, 0, sizeof *out);
    out->spec = *s;
    out->checked_ms = gzp_mono_ms();
    if (!p->open) {
        out->state = GZP_SRC_REFUSED;
        snprintf(out->error, sizeof out->error, "%s", p->open_why);
        return;
    }
    if (!p->net_ok) {
        gz_network seen = GZ_NET_INVALID;
        r = gz_chain_identify_network(p->k.view, &seen);
        if (r == GZ_CHAIN_OK && seen != cs->network) r = GZ_CHAIN_WRONG_NETWORK;
        if (r == GZ_CHAIN_OK) p->net_ok = 1;
    } else {
        r = GZ_CHAIN_OK;
    }
    if (r == GZ_CHAIN_OK) {
        gz_chain_tip t;
        if ((r = gz_chain_tip_get(p->k.view, &t)) == GZ_CHAIN_OK) {
            out->have_tip = 1;
            out->tip_height = t.height;
            memcpy(out->tip_hash, t.hash, 32);
        }
    }
#ifdef GZP_HAVE_CURL
    if (s->kind == GZ_SOURCE_ELECTRUM && s->tls && gz_electrum_get_state(p->k.view, &es) && es.cert_seen_known) {
        out->key_known = 1;
        memcpy(out->key, es.cert_seen, 32);
        if (!s->pinned) {
            out->state = GZP_SRC_KEY_UNCONFIRMED;
            snprintf(out->error, sizeof out->error, "its key is not confirmed yet");
            return;
        }
        if (es.cert_refused) {
            out->state = GZP_SRC_KEY_CHANGED;
            snprintf(out->error, sizeof out->error, "it showed another key than the one confirmed: refused");
            return;
        }
    }
#endif
    if (r == GZ_CHAIN_WRONG_NETWORK) {
        out->state = GZP_SRC_WRONG_NETWORK;
        snprintf(out->error, sizeof out->error, "it is not on %s: refused", gz_network_name(cs->network));
    } else if (r != GZ_CHAIN_OK) {
        out->state = GZP_SRC_UNREACHABLE;
        snprintf(out->error, sizeof out->error, "no answer: %s", gz_chain_result_name(r));
    } else {
        out->state = GZP_SRC_OK;
    }
}

/* Reads a set: lagging (behind the highest tip on two reads running) and disagreement (two blocks at the lowest
 * common height, on two reads running). Returns 1 when they disagree. */
static int set_read(struct gzp_csrc *cs, probe_t *p, const gz_source_spec *src, size_t n, gzp_src_status_t *out)
{
    uint32_t top = 0, low = UINT32_MAX;
    uint8_t at_low[GZP_CHAIN_SERVERS][32];
    int have_low[GZP_CHAIN_SERVERS] = {0}, dis = 0;
    size_t i, j;
    for (i = 0; i < n; i++) {
        probe_read(cs, &p[i], &src[i], &out[i]);
        if (out[i].have_tip) {
            if (out[i].tip_height > top) top = out[i].tip_height;
            if (out[i].tip_height < low) low = out[i].tip_height;
        }
    }
    for (i = 0; i < n; i++) {
        if (!out[i].have_tip) continue;
        out[i].behind = top - out[i].tip_height;
        if (out[i].behind > 0) {
            if (++p[i].lag_runs >= 2 && out[i].state == GZP_SRC_OK) {
                out[i].state = GZP_SRC_LAGGING;
                snprintf(out[i].error, sizeof out[i].error, "%u blocks behind the other sources", out[i].behind);
            }
        } else {
            p[i].lag_runs = 0;
        }
        if (out[i].tip_height == low) {
            memcpy(at_low[i], out[i].tip_hash, 32);
            have_low[i] = 1;
        } else if (gz_chain_block_hash(p[i].k.view, low, at_low[i]) == GZ_CHAIN_OK) {
            have_low[i] = 1;
        }
    }
    for (i = 0; i < n && !dis; i++)
        for (j = i + 1; j < n; j++)
            if (have_low[i] && have_low[j] && memcmp(at_low[i], at_low[j], 32) != 0) dis = 1;
    for (i = 0; i < n; i++) p[i].dis_runs = dis ? p[i].dis_runs + 1 : 0;
    return n && p[0].dis_runs >= 2;
}

/* Every pending source synced to the told tip: at or above its height, the same block there. */
static int pending_ready(probe_t *p, const gzp_src_status_t *ps, size_t n, const gz_chain_tip *told, char *why,
                         size_t cap)
{
    char addr[GZ_SOURCE_URL_MAX + 16];
    for (size_t i = 0; i < n; i++) {
        uint8_t h[32];
        gz_source_address(&ps[i].spec, addr, sizeof addr);
        if (ps[i].state != GZP_SRC_OK && ps[i].state != GZP_SRC_LAGGING) {
            snprintf(why, cap, "%.80s: %.110s", addr, ps[i].error[0] ? ps[i].error : gzp_src_state_name(ps[i].state));
            return 0;
        }
        if (!ps[i].have_tip || ps[i].tip_height < told->height) {
            snprintf(why, cap, "%.80s: catching up to block %u", addr, told->height);
            return 0;
        }
        if (gz_chain_block_hash(p[i].k.view, told->height, h) != GZ_CHAIN_OK || memcmp(h, told->hash, 32) != 0) {
            snprintf(why, cap, "%.80s: its block %u is not the one the wallet follows (if the sources in use are wrong, "
                           "you can confirm the change: swap now)", addr, told->height);
            return 0;
        }
    }
    why[0] = 0;
    return 1;
}

static int status_differs(const gzp_src_status_t *a, const gzp_src_status_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        gzp_src_status_t x = a[i], y = b[i];
        x.checked_ms = y.checked_ms = 0;
        if (memcmp(&x, &y, sizeof x) != 0) return 1;
    }
    return 0;
}

static int answering(int state) { return state == GZP_SRC_OK || state == GZP_SRC_LAGGING; }

/* Waiting: a set of two operators or more, every source of one operator not answering, a source of another
 * answering. The addresses of those not answering into names[0..cap). */
static int set_waiting(const gz_source_spec *src, const gzp_src_status_t *st, size_t n, char *names, size_t cap)
{
    int some = 0, gone = 0;
    size_t used = 0;
    names[0] = 0;
    if (gzp_chain_operators(src, n) < 2) return 0;
    for (size_t i = 0; i < n; i++) {
        int op_answers = 0;
        for (size_t j = 0; j < n; j++) {
            gz_source_spec pair[2];
            pair[0] = src[i];
            pair[1] = src[j];
            if (gzp_chain_operators(pair, 2) == 1 && answering(st[j].state)) op_answers = 1;
        }
        if (answering(st[i].state)) some = 1;
        if (!op_answers) {
            char addr[GZ_SOURCE_URL_MAX + 16];
            int k;
            gone = 1;
            gz_source_address(&src[i], addr, sizeof addr);
            k = snprintf(names + used, cap - used, "%s%s", used ? ", " : "", addr);
            if (k > 0 && (size_t)k < cap - used) used += (size_t)k;
        }
    }
    return some && gone;
}

/* The acceptance's case is over (High A, fix round 2): nobody unreachable; a partner absent at the acceptance
 * answers; a source accepted to answer alone does not answer, or shows another key than it showed then; or the set
 * is not the one it was given for. Ends it (gzp_chain_accept_end) and returns 1. */
int gzp_csrc_acc_over(gzp_chain_t *c, const gz_source_spec *act, const gzp_src_status_t *st, size_t n, int w)
{
    const char *why = NULL;
    char id[GZ_SOURCE_URL_MAX + 160];
    if (!c->have_accept_mu || !__atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE)) return 0;
    pthread_mutex_lock(&c->accept_mu);
    if (c->acc.n != n) why = "swap";
    for (size_t i = 0; i < n && !why; i++) {
        gzp_chain_source_id(&act[i], id, sizeof id);
        if (strcmp(id, c->acc.id[i]) != 0) why = "swap";
    }
    for (size_t i = 0; i < n && !why; i++) {
        uint32_t bit = 1u << i;
        if ((c->acc.absent & bit) && answering(st[i].state)) why = "back";
        else if ((c->acc.answering & bit) &&
                 (st[i].state == GZP_SRC_KEY_CHANGED ||
                  (c->acc.key_known[i] && st[i].key_known && memcmp(st[i].key, c->acc.key[i], 32) != 0)))
            why = "identity_changed";
        else if ((c->acc.answering & bit) && !answering(st[i].state) && st[i].state != GZP_SRC_CHECKING)
            why = "accepted_source_unreachable";
    }
    if (!why && !w) why = "back";
    pthread_mutex_unlock(&c->accept_mu);
    return why ? gzp_chain_accept_end(c, why) : 0;
}

static int stopping(struct gzp_csrc *cs)
{
    int r;
    pthread_mutex_lock(&cs->mu);
    r = cs->stop;
    pthread_mutex_unlock(&cs->mu);
    return r;
}

/* The minimum fee of each source of the active set, for the loop: how many answered, and the higher answer. Nothing
 * more is asked once the program ends. */
static int mempool_read(struct gzp_csrc *cs, probe_t *p, size_t n, uint64_t *high)
{
    int answered = 0;
    *high = 0;
    for (size_t i = 0; i < n && !stopping(cs); i++) {
        uint64_t m = 0;
        gz_chain_result r = p[i].open ? gz_chain_mempool_min(p[i].k.view, &m) : GZ_CHAIN_UNREACHABLE;
        gzp_log("chain-mempool-min server=%zu result=%s sat_per_kvb=%llu", i, gz_chain_result_name(r),
                (unsigned long long)m);
        if (r != GZ_CHAIN_OK) continue;
        answered++;
        if (m > *high) *high = m;
    }
    return answered;
}

static void wait_turn(struct gzp_csrc *cs)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    ts.tv_sec += cs->monitor_ms / 1000u;
    ts.tv_nsec += (long)(cs->monitor_ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    while (!cs->stop && !cs->poke)
        if (pthread_cond_timedwait(&cs->cv, &cs->mu, &ts) == ETIMEDOUT) break;
    cs->poke = 0;
}

static void *monitor(void *arg)
{
    struct gzp_csrc *cs = arg;
    probe_t pa[GZP_CHAIN_SERVERS], pp[GZP_CHAIN_SERVERS];
    gz_source_spec act[GZP_CHAIN_SERVERS], pend[GZP_CHAIN_SERVERS];
    gzp_src_status_t st[GZP_CHAIN_SERVERS], pst[GZP_CHAIN_SERVERS];
    size_t n = 0, n_pend = 0, my_n = 0, my_np = 0;
    uint32_t set_gen, pend_gen, my_set = UINT32_MAX, my_pend = UINT32_MAX;
    memset(pa, 0, sizeof pa);
    memset(pp, 0, sizeof pp);
    pthread_mutex_lock(&cs->mu);
    while (!cs->stop) {
        int dis, ready = 0;
        uint32_t mm = cs->mm_asked;
        int mm_due = mm != cs->mm_done;
        char why[200] = "";
        gz_chain_tip told;
        memset(&told, 0, sizeof told);
        n = cs->n;
        memcpy(act, cs->act, sizeof act);
        set_gen = cs->set_gen;
        n_pend = cs->n_pend;
        memcpy(pend, cs->pend, sizeof pend);
        pend_gen = cs->pend_gen;
        pthread_mutex_unlock(&cs->mu);

        if (set_gen != my_set) {
            probes_close(pa, my_n);
            probes_open(cs, pa, act, n);
            my_n = n;
            my_set = set_gen;
        }
        if (pend_gen != my_pend) {
            probes_close(pp, my_np);
            probes_open(cs, pp, pend, n_pend);
            my_np = n_pend;
            my_pend = pend_gen;
        }
        if (mm_due) {
            uint64_t high = 0;
            int answered = mempool_read(cs, pa, n, &high);
            pthread_mutex_lock(&cs->mu);
            cs->mm_answered = answered;
            cs->mm_value = high;
            cs->mm_done = mm;
            if (cs->stop) break;   /* the status is not read once more for an end that waits */
            pthread_mutex_unlock(&cs->mu);
        }
        dis = set_read(cs, pa, act, n, st);
        if (n_pend) {
            set_read(cs, pp, pend, n_pend, pst);
            pthread_mutex_lock(&cs->mu);
            int forced = cs->force_gen == pend_gen;
            pthread_mutex_unlock(&cs->mu);
            if (forced) {
                /* the person confirmed the swap without the same-tip rule (rev415a M2): every new source answering */
                ready = 1;
                for (size_t i = 0; i < n_pend && ready; i++)
                    if (!answering(pst[i].state)) {
                        char addr[GZ_SOURCE_URL_MAX + 16];
                        gz_source_address(&pend[i], addr, sizeof addr);
                        snprintf(why, sizeof why, "%.80s: %.110s", addr,
                                 pst[i].error[0] ? pst[i].error : gzp_src_state_name(pst[i].state));
                        ready = 0;
                    }
                (void)gzp_chain_told_tip(cs->c, &told);
            } else if (!gzp_chain_told_tip(cs->c, &told)) {
                snprintf(why, sizeof why, "the wallet has no tip yet: if the sources in use are gone or wrong, you "
                                          "can confirm the change (swap now)");
            } else {
                ready = pending_ready(pp, pst, n_pend, &told, why, sizeof why);
            }
        }

        pthread_mutex_lock(&cs->mu);
        if (cs->stop) break;
        if (set_gen == cs->set_gen) {
            if (status_differs(cs->st, st, n) || cs->tips_disagree != dis) cs->gen++;
            for (size_t i = 0; i < n; i++)
                if (cs->st[i].state != st[i].state)
                    gzp_log("chain-source-state index=%zu state=%s", i, gzp_src_state_name(st[i].state));
            memcpy(cs->st, st, n * sizeof *st);
            if (dis && !cs->tips_disagree) gzp_log("chain-sources-disagree by=monitor");
            cs->tips_disagree = dis;
            {
                char names[200];
                int w = set_waiting(act, st, n, names, sizeof names);
                if (w && (!cs->waiting || strcmp(names, cs->unreachable) != 0)) {
                    if (!cs->waiting) cs->waiting_since = gzp_wall_ms() / 1000u;
                    snprintf(cs->unreachable, sizeof cs->unreachable, "%s", names);
                    gzp_log("chain-waiting on unreachable=\"%s\" accepted=%d", names,
                            __atomic_load_n(&cs->c->accept_now, __ATOMIC_ACQUIRE));
                    cs->waiting = 1;
                    cs->gen++;
                } else if (!w && cs->waiting) {
                    gzp_log("chain-waiting off");
                    cs->waiting = 0;
                    cs->waiting_since = 0;
                    cs->unreachable[0] = 0;
                    cs->gen++;
                }
                /* the acceptance ends by itself once its case is over (High A, fix round 2) */
                if (gzp_csrc_acc_over(cs->c, act, st, n, w)) cs->gen++;
                if (cs->accepted_at && !__atomic_load_n(&cs->c->accept_now, __ATOMIC_ACQUIRE)) {
                    cs->accepted_at = 0;   /* ended here, or by the worker (another source alone, the partner back) */
                    cs->gen++;
                }
                if (cs->ended_count != cs->c->acc.ended_count) {
                    cs->ended_count = cs->c->acc.ended_count;
                    cs->gen++;
                }
            }
        }
        if (n_pend && pend_gen == cs->pend_gen && set_gen == cs->set_gen) {
            int was = cs->pend_state;
            if (status_differs(cs->pst, pst, n_pend) || strcmp(cs->pend_why, why) != 0) cs->gen++;
            memcpy(cs->pst, pst, n_pend * sizeof *pst);
            snprintf(cs->pend_why, sizeof cs->pend_why, "%s", why);
            if (!ready) {
                cs->pend_state = GZP_PEND_HELD;
                if (cs->prepared && !cs->busy) {
                    /* not ready any more (a source fell behind, or went away): its clients are dropped */
                    gzp_chain_client_close(&cs->pw);
                    gzp_chain_client_close(&cs->pl);
                    cs->prepared = 0;
                }
            } else if (cs->prepared) {
                cs->prepared_tip = told;   /* read again at this tip */
            } else if (!cs->busy) {
                gzp_chain_client_t w, l;
                char ow[200] = "";
                int ok;
                pthread_mutex_unlock(&cs->mu);
                /* made here, on this thread, then handed over whole (never used by two threads at once, B11) */
                ok = gzp_chain_client_open(&w, pend, n_pend, cs->network, 1, &cs->opts, ow, sizeof ow) == 0;
                if (!ok) gzp_chain_client_close(&w);
                if (ok && gzp_chain_client_open(&l, pend, n_pend, cs->network, 0, &cs->opts, ow, sizeof ow) != 0) {
                    gzp_chain_client_close(&l);
                    gzp_chain_client_close(&w);
                    ok = 0;
                }
                pthread_mutex_lock(&cs->mu);
                if (cs->stop || pend_gen != cs->pend_gen || set_gen != cs->set_gen) {
                    if (ok) {
                        gzp_chain_client_close(&w);
                        gzp_chain_client_close(&l);
                    }
                } else if (ok) {
                    cs->pw = w;
                    cs->pl = l;
                    cs->prepared = 1;
                    cs->prepared_gen = pend_gen;
                    cs->prepared_tip = told;
                    cs->pend_state = GZP_PEND_READY;
                    cs->gen++;
                    gzp_log("chain-swap-ready sources=%zu tip=%u", n_pend, told.height);
                } else {
                    cs->pend_state = GZP_PEND_HELD;
                    snprintf(cs->pend_why, sizeof cs->pend_why, "%s", ow);
                    cs->gen++;
                }
                if (cs->stop) break;
            }
            if (was != cs->pend_state) gzp_log("chain-swap-state %d why=%s", cs->pend_state, cs->pend_why);
        }
        wait_turn(cs);
    }
    pthread_mutex_unlock(&cs->mu);
    probes_close(pa, my_n);
    probes_close(pp, my_np);
    return NULL;
}

/* ---- the loop's side ---------------------------------------------------------------------------------------- */

int gzp_csrc_start(gzp_chain_t *c)
{
    struct gzp_csrc *cs;
    pthread_condattr_t ca;
    if (c->cs) return 0;
    if (!(cs = calloc(1, sizeof *cs))) return -1;
    cs->c = c;
    cs->network = c->network;
    cs->opts = c->opts;
    cs->monitor_ms = c->opts.monitor_ms ? c->opts.monitor_ms : CSRC_MONITOR_MS;
    cs->n = c->n_src;
    memcpy(cs->act, c->src, c->n_src * sizeof *c->src);
    for (size_t i = 0; i < cs->n; i++) cs->st[i].spec = cs->act[i];
    pthread_mutex_init(&cs->mu, NULL);
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&cs->cv, &ca);
    pthread_condattr_destroy(&ca);
    c->cs = cs;
    if (pthread_create(&cs->th, NULL, monitor, cs) != 0) return -1;   /* status stays "checking"; swaps unavailable */
    cs->started = 1;
    return 0;
}

void gzp_csrc_stop(gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    if (!cs) return;
    pthread_mutex_lock(&cs->mu);
    cs->stop = 1;
    pthread_cond_broadcast(&cs->cv);
    pthread_mutex_unlock(&cs->mu);
    if (cs->started) pthread_join(cs->th, NULL);
    if (cs->prepared) {
        gzp_chain_client_close(&cs->pw);
        gzp_chain_client_close(&cs->pl);
    }
    pthread_cond_destroy(&cs->cv);
    pthread_mutex_destroy(&cs->mu);
    free(cs);
    c->cs = NULL;
}

static int same_tip(const gz_chain_tip *a, const gz_chain_tip *b)
{
    return a->height == b->height && memcmp(a->hash, b->hash, 32) == 0;
}

void gzp_csrc_turn(gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    gzp_chain_client_t w, l;
    gz_source_spec src[GZP_CHAIN_SERVERS];
    gz_chain_tip told;
    size_t n;
    int rc;
    if (!cs) return;
    pthread_mutex_lock(&cs->mu);
    if (!cs->prepared || cs->busy || cs->prepared_gen != cs->pend_gen) {
        pthread_mutex_unlock(&cs->mu);
        return;
    }
    /* the tip moved since the pending sources were read at it: read again first (the rule is the same tip), unless
     * the person confirmed the swap without it (rev415a M2) */
    cs->forced = cs->force_gen == cs->pend_gen;
    if (!cs->forced && (!gzp_chain_told_tip(c, &told) || !same_tip(&told, &cs->prepared_tip))) {
        cs->poke = 1;
        pthread_cond_broadcast(&cs->cv);
        pthread_mutex_unlock(&cs->mu);
        return;
    }
    w = cs->pw;
    l = cs->pl;
    n = cs->n_pend;
    memcpy(src, cs->pend, sizeof src);
    cs->busy = 1;
    cs->prepared = 0;
    pthread_mutex_unlock(&cs->mu);

    rc = gzp_chain_swap(c, &w, &l, src, n);

    pthread_mutex_lock(&cs->mu);
    cs->busy = 0;
    if (rc == 1) {
        if (cs->forced) gzp_log("chain-swap-forced sources=%zu (confirmed by the person)", n);
        cs->forced = 0;
        cs->force_gen = 0;
        /* a new set: an acceptance of one source while another was unreachable does not carry over */
        if (gzp_chain_accept_end(c, "swap")) cs->accepted_at = 0;
        cs->waiting = 0;
        cs->waiting_since = 0;
        cs->unreachable[0] = 0;
        cs->n = n;
        memcpy(cs->act, src, sizeof src);
        memcpy(cs->st, cs->pst, sizeof cs->st);
        cs->n_pend = 0;
        memset(cs->pst, 0, sizeof cs->pst);
        cs->pend_state = GZP_PEND_NONE;
        cs->pend_why[0] = 0;
        cs->tips_disagree = 0;
        cs->from_settings = 1;   /* a pending set comes from the settings (the API's PATCH or key confirmation) */
        cs->set_gen++;
        cs->pend_gen++;
        cs->gen++;
        cs->poke = 1;
        pthread_cond_broadcast(&cs->cv);
    } else if (rc == 0 && cs->prepared_gen == cs->pend_gen) {
        cs->pw = w;   /* something still waits on the old worker: at a later turn */
        cs->pl = l;
        cs->prepared = 1;
    } else {
        gzp_chain_client_close(&w);
        gzp_chain_client_close(&l);
    }
    pthread_mutex_unlock(&cs->mu);
}

int gzp_csrc_mempool_ask(gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    if (!cs || !cs->started) return -1;
    pthread_mutex_lock(&cs->mu);
    cs->mm_asked++;
    cs->poke = 1;
    pthread_cond_broadcast(&cs->cv);
    pthread_mutex_unlock(&cs->mu);
    return 0;
}

int gzp_csrc_mempool_take(gzp_chain_t *c, int *answered, uint64_t *sat_per_kvb)
{
    struct gzp_csrc *cs = c->cs;
    int got;
    if (!cs) return 0;
    pthread_mutex_lock(&cs->mu);
    got = cs->mm_done == cs->mm_asked && cs->mm_taken != cs->mm_done;   /* an ask made since is answered by itself */
    if (got) {
        cs->mm_taken = cs->mm_done;
        *answered = cs->mm_answered;
        *sat_per_kvb = cs->mm_value;
    }
    pthread_mutex_unlock(&cs->mu);
    return got;
}

int gzp_csrc_mempool_waiting(const gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    int r;
    if (!cs) return 0;
    pthread_mutex_lock(&cs->mu);
    r = cs->mm_taken != cs->mm_asked;
    pthread_mutex_unlock(&cs->mu);
    return r;
}

int gzp_csrc_swap_waiting(const gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    int r;
    if (!cs) return 0;
    pthread_mutex_lock(&cs->mu);
    r = cs->prepared && !cs->busy;
    pthread_mutex_unlock(&cs->mu);
    return r;
}

void gzp_csrc_changed(gzp_chain_t *c)
{
    struct gzp_csrc *cs = c->cs;
    if (!cs) return;
    pthread_mutex_lock(&cs->mu);
    cs->gen++;
    pthread_mutex_unlock(&cs->mu);
}

void gzp_csrc_view(gzp_chain_t *c, gzp_csrc_view_t *out)
{
    struct gzp_csrc *cs = c->cs;
    memset(out, 0, sizeof *out);
    out->worker = c->dg_state;
    if (!cs) return;
    pthread_mutex_lock(&cs->mu);
    out->n = cs->n;
    memcpy(out->src, cs->st, sizeof out->src);
    for (size_t i = 0; i < cs->n; i++) out->src[i].spec = cs->act[i];
    out->tips_disagree = cs->tips_disagree || c->dg_state == GZ_CHAIN_DISAGREE;
    out->n_pend = cs->n_pend;
    out->pend = cs->n_pend ? (cs->pend_state ? cs->pend_state : GZP_PEND_SYNCING) : GZP_PEND_NONE;
    memcpy(out->pending, cs->pst, sizeof out->pending);
    for (size_t i = 0; i < cs->n_pend; i++) out->pending[i].spec = cs->pend[i];
    snprintf(out->pend_why, sizeof out->pend_why, "%s", cs->pend_why);
    out->version = cs->version;
    out->accept_one = cs->accept_one;
    out->from_settings = cs->from_settings;
    out->operators = gzp_chain_operators(cs->act, cs->n);
    out->waiting = cs->waiting;
    out->waiting_since = cs->waiting_since;
    snprintf(out->unreachable, sizeof out->unreachable, "%s", cs->unreachable);
    out->accept_now = __atomic_load_n(&c->accept_now, __ATOMIC_ACQUIRE);
    out->accepted_at = out->accept_now ? cs->accepted_at : 0;
    if (c->have_accept_mu) {
        size_t ua = 0, ub = 0;
        pthread_mutex_lock(&c->accept_mu);
        for (size_t i = 0; out->accept_now && i < cs->n && i < c->acc.n; i++) {
            char addr[GZ_SOURCE_URL_MAX + 16];
            int k;
            gz_source_address(&cs->act[i], addr, sizeof addr);
            if (c->acc.answering & (1u << i)) {
                k = snprintf(out->accepted_source + ua, sizeof out->accepted_source - ua, "%s%s", ua ? ", " : "",
                             addr);
                if (k > 0 && (size_t)k < sizeof out->accepted_source - ua) ua += (size_t)k;
            } else if (c->acc.absent & (1u << i)) {
                k = snprintf(out->accepted_absent + ub, sizeof out->accepted_absent - ub, "%s%s", ub ? ", " : "",
                             addr);
                if (k > 0 && (size_t)k < sizeof out->accepted_absent - ub) ub += (size_t)k;
            }
        }
        snprintf(out->accept_ended, sizeof out->accept_ended, "%s", c->acc.ended);
        pthread_mutex_unlock(&c->accept_mu);
    }
    out->forced = cs->n_pend && cs->force_gen == cs->pend_gen;
    out->gen = cs->gen + (uint32_t)c->dg_state;
    pthread_mutex_unlock(&cs->mu);
}

void gzp_csrc_set_meta(gzp_chain_t *c, uint32_t version, int accept_one, int from_settings)
{
    struct gzp_csrc *cs = c->cs;
    if (!cs) return;
    pthread_mutex_lock(&cs->mu);
    if (cs->version != version || cs->accept_one != !!accept_one || cs->from_settings != !!from_settings) cs->gen++;
    cs->version = version;
    cs->accept_one = !!accept_one;
    cs->from_settings = !!from_settings;
    /* the comparing backend of a one-operator set reads it (pchain.c, chain_accepted) */
    __atomic_store_n(&c->accept_one, cs->accept_one, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&cs->mu);
}

int gzp_csrc_accept_now(gzp_chain_t *c, const char *confirm_unreachable)
{
    struct gzp_csrc *cs = c->cs;
    int rc = 0;
    if (!cs) return -1;
    pthread_mutex_lock(&cs->mu);
    if (!cs->waiting) {
        rc = -1;
    } else if (!confirm_unreachable || strcmp(confirm_unreachable, cs->unreachable) != 0) {
        rc = -2;
    } else {
        /* High A, fix round 2: the acceptance names its case: the sources answering now (one operator's) and the
         * absent partner, and each source's key now. Any other case needs a new acceptance. */
        uint32_t ans = 0, gone = 0;
        int kk[GZP_CHAIN_SERVERS] = {0};
        uint8_t key[GZP_CHAIN_SERVERS][32];
        memset(key, 0, sizeof key);
        for (size_t i = 0; i < cs->n; i++) {
            if (answering(cs->st[i].state)) ans |= 1u << i;
            else gone |= 1u << i;
            kk[i] = cs->st[i].key_known;
            memcpy(key[i], cs->st[i].key, 32);
        }
        if (!ans || !gone) {
            rc = -1;
        } else {
            gzp_chain_accept_record(c, cs->act, cs->n, ans, gone, kk, (const uint8_t (*)[32])key);
            cs->accepted_at = gzp_wall_ms() / 1000u;
            gzp_log("chain-one-source-accepted unreachable=\"%s\" answering=0x%x absent=0x%x limit=\"%s\"",
                    cs->unreachable, (unsigned)ans, (unsigned)gone, GZP_ONE_SOURCE_LIMIT);
            cs->gen++;
        }
    }
    pthread_mutex_unlock(&cs->mu);
    return rc;
}

int gzp_csrc_swap_now(gzp_chain_t *c, uint32_t version)
{
    struct gzp_csrc *cs = c->cs;
    int rc = 0;
    if (!cs) return -1;
    pthread_mutex_lock(&cs->mu);
    if (!cs->n_pend) {
        rc = -1;
    } else if (version != cs->version) {
        rc = -2;
    } else {
        for (size_t i = 0; i < cs->n_pend && rc == 0; i++)
            if (!answering(cs->pst[i].state)) rc = -3;
        if (rc == 0) {
            cs->force_gen = cs->pend_gen;
            snprintf(cs->pend_why, sizeof cs->pend_why, "confirmed by you: put in use at the next turn");
            gzp_log("chain-swap-confirmed sources=%zu", cs->n_pend);
            cs->gen++;
            cs->poke = 1;
            pthread_cond_broadcast(&cs->cv);
        }
    }
    pthread_mutex_unlock(&cs->mu);
    return rc;
}

const gz_source_spec *gzp_csrc_scan_source(const gz_source_spec *src, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (src[i].kind == GZ_SOURCE_OWN_NODE) return &src[i];
    for (size_t i = 0; i < n; i++)
        if (src[i].kind == GZ_SOURCE_ESPLORA) return &src[i];
    return n ? &src[0] : NULL;
}

static int same_set(const gz_source_spec *a, size_t na, const gz_source_spec *b, size_t nb)
{
    char x[GZ_SOURCE_TEXT_MAX], y[GZ_SOURCE_TEXT_MAX];
    if (na != nb) return 0;
    for (size_t i = 0; i < na; i++) {
        if (a[i].kind != b[i].kind || !gz_source_format(&a[i], x, sizeof x) || !gz_source_format(&b[i], y, sizeof y) ||
            strcmp(x, y) != 0)
            return 0;
    }
    return 1;
}

int gzp_csrc_propose(gzp_chain_t *c, const gz_source_spec *src, size_t n)
{
    struct gzp_csrc *cs = c->cs;
    if (!cs || n == 0 || n > GZP_CHAIN_SERVERS) return -1;
    pthread_mutex_lock(&cs->mu);
    if (cs->prepared && !cs->busy) {
        gzp_chain_client_close(&cs->pw);
        gzp_chain_client_close(&cs->pl);
        cs->prepared = 0;
    }
    cs->pend_gen++;
    cs->force_gen = 0;   /* a confirmed swap was for the set it replaced */
    if (same_set(src, n, cs->act, cs->n)) {
        cs->n_pend = 0;   /* back to what runs: nothing to change */
        cs->pend_state = GZP_PEND_NONE;
    } else {
        cs->n_pend = n;
        memcpy(cs->pend, src, n * sizeof *src);
        memset(cs->pst, 0, sizeof cs->pst);
        for (size_t i = 0; i < n; i++) cs->pst[i].spec = src[i];
        cs->pend_state = GZP_PEND_SYNCING;
        snprintf(cs->pend_why, sizeof cs->pend_why, "checking the new sources");
        gzp_log("chain-swap-pending sources=%zu", n);
    }
    cs->gen++;
    cs->poke = 1;
    pthread_cond_broadcast(&cs->cv);
    pthread_mutex_unlock(&cs->mu);
    return 0;
}

int gzp_csrc_confirm_key(gzp_chain_t *c, const char *address, const uint8_t key[32], gz_source_spec *out, size_t *n)
{
    struct gzp_csrc *cs = c->cs;
    char a[GZ_SOURCE_URL_MAX + 16];
    int rc = -1;
    if (!cs) return -1;
    pthread_mutex_lock(&cs->mu);
    /* the pending set first: a new source's key is confirmed there */
    for (int pass = 0; pass < 2 && rc == -1; pass++) {
        size_t m = pass == 0 ? cs->n_pend : cs->n;
        const gz_source_spec *set = pass == 0 ? cs->pend : cs->act;
        const gzp_src_status_t *st = pass == 0 ? cs->pst : cs->st;
        for (size_t i = 0; i < m; i++) {
            gz_source_address(&set[i], a, sizeof a);
            if (set[i].kind != GZ_SOURCE_ELECTRUM || !set[i].tls || strcmp(a, address) != 0) continue;
            if (!st[i].key_known || memcmp(st[i].key, key, 32) != 0) {
                rc = -2;   /* only a key the source showed, and the person was shown */
                break;
            }
            memcpy(out, set, m * sizeof *set);
            out[i].pinned = true;
            memcpy(out[i].pin, key, 32);
            *n = m;
            rc = 0;
            break;
        }
    }
    pthread_mutex_unlock(&cs->mu);
    return rc;
}

/* ---- the settings store ------------------------------------------------------------------------------------- */

static int store_path(const char *dir, const char *name, char *out, size_t cap)
{
    int k = snprintf(out, cap, "%s/%s", dir, name);
    return k > 0 && (size_t)k < cap ? 0 : -1;
}

int gzp_csrc_load(const char *dir, const char *network, gz_source_spec *src, size_t *n, int *accept_one,
                  uint32_t *version, char *why, size_t cap)
{
    char path[GZP_PATH_MAX], line[GZ_SOURCE_TEXT_MAX + 64];
    struct stat sb;
    FILE *f;
    int fd, lineno = 0, have_net = 0, rc = 0;
    *n = 0;
    *accept_one = 0;
    *version = 0;
    if (store_path(dir, GZP_CSRC_FILE, path, sizeof path) != 0) {
        snprintf(why, cap, "the data folder's name is too long");
        return -1;
    }
    if ((fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC)) < 0) {
        if (errno == ENOENT) return 1;
        snprintf(why, cap, "cannot read %s: %s", GZP_CSRC_FILE, strerror(errno));
        return -1;
    }
    if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode) || sb.st_size > 16384) {
        close(fd);
        snprintf(why, cap, "%s is not a settings file", GZP_CSRC_FILE);
        return -1;
    }
    if (!(f = fdopen(fd, "r"))) {
        close(fd);
        snprintf(why, cap, "cannot read %s", GZP_CSRC_FILE);
        return -1;
    }
    while (rc == 0 && fgets(line, sizeof line, f)) {
        size_t len = strlen(line);
        lineno++;
        if (len == 0 || line[len - 1] != '\n') {
            snprintf(why, cap, "%s line %d: too long or unfinished", GZP_CSRC_FILE, lineno);
            rc = -1;
            break;
        }
        line[len - 1] = 0;
        if (lineno == 1) {
            if (strcmp(line, "gazpacho-chain-sources 1") != 0) {
                snprintf(why, cap, "%s: not a chain sources file of this version", GZP_CSRC_FILE);
                rc = -1;
            }
        } else if (strncmp(line, "network ", 8) == 0) {
            if (strcmp(line + 8, network) != 0) {
                snprintf(why, cap, "the saved chain sources are for %.20s, and this program runs on %s: refused",
                         line + 8, network);
                rc = -1;
            }
            have_net = 1;
        } else if (strncmp(line, "version ", 8) == 0) {
            char *end;
            unsigned long v = strtoul(line + 8, &end, 10);
            if (*end || end == line + 8 || v > UINT32_MAX) {
                snprintf(why, cap, "%s line %d: a bad version", GZP_CSRC_FILE, lineno);
                rc = -1;
            }
            *version = (uint32_t)v;
        } else if (strcmp(line, "one-source accepted") == 0) {
            *accept_one = 1;
        } else if (strncmp(line, "source ", 7) == 0) {
            char *kind = line + 7, *sp = strchr(kind, ' ');
            gz_source_kind k;
            char w[160];
            if (!sp || *n >= GZP_CHAIN_SERVERS) {
                snprintf(why, cap, "%s line %d: a bad source line", GZP_CSRC_FILE, lineno);
                rc = -1;
                break;
            }
            *sp = 0;
            if (!gz_source_kind_from_name(kind, &k) || !gz_source_parse(k, sp + 1, &src[*n], w, sizeof w)) {
                snprintf(why, cap, "%s line %d: %s", GZP_CSRC_FILE, lineno,
                         gz_source_kind_from_name(kind, &k) ? w : "an unknown kind of source");
                rc = -1;
                break;
            }
            (*n)++;
        } else {
            snprintf(why, cap, "%s line %d: not understood", GZP_CSRC_FILE, lineno);
            rc = -1;
        }
    }
    fclose(f);
    if (rc == 0 && (!have_net || *n == 0)) {
        snprintf(why, cap, "%s: no network or no source", GZP_CSRC_FILE);
        rc = -1;
    }
    return rc;
}

int gzp_csrc_save(const char *dir, const char *network, const gz_source_spec *src, size_t n, int accept_one,
                  uint32_t version)
{
    char path[GZP_PATH_MAX], tmp[GZP_PATH_MAX], text[GZ_SOURCE_TEXT_MAX];
    char buf[GZP_CHAIN_SERVERS * (GZ_SOURCE_TEXT_MAX + 32) + 256];
    size_t used = 0;
    int fd, k, dfd, ok;
    if (n == 0 || n > GZP_CHAIN_SERVERS || store_path(dir, GZP_CSRC_FILE, path, sizeof path) != 0 ||
        store_path(dir, GZP_CSRC_FILE ".new", tmp, sizeof tmp) != 0)
        return -1;
    k = snprintf(buf, sizeof buf, "gazpacho-chain-sources 1\nnetwork %s\nversion %u\n%s", network, version,
                 accept_one ? "one-source accepted\n" : "");
    if (k < 0 || (size_t)k >= sizeof buf) return -1;
    used = (size_t)k;
    for (size_t i = 0; i < n; i++) {
        if (!gz_source_format(&src[i], text, sizeof text)) return -1;
        k = snprintf(buf + used, sizeof buf - used, "source %s %s\n", gz_source_kind_name(src[i].kind), text);
        if (k < 0 || (size_t)k >= sizeof buf - used) return -1;
        used += (size_t)k;
    }
    (void)unlink(tmp);
    if ((fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)) < 0) return -1;
    ok = write(fd, buf, used) == (ssize_t)used && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    if (!ok || rename(tmp, path) != 0) {
        (void)unlink(tmp);
        return -1;
    }
    if ((dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) {
        ok = fsync(dfd) == 0;
        close(dfd);
        if (!ok) return -1;
    }
    return 0;
}
