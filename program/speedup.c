/* SPDX-License-Identifier: MIT */
/* A stuck funding through the local API: see speedup.h. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <openssl/rand.h>
#include <openssl/sha.h>

#include "gazpacho/api_json.h"
#include "gazpacho/chain.h"
#include "gazpacho/funding.h"
#include "gazpacho/node_fund.h"
#include "gazpacho/tree.h"
#include "gazpacho/wallet_tx.h"
#include "api.h"
#include "api_lobby.h"
#include "speedup.h"
#ifdef GZP_TEST_BUILD
#include "sweep.h"
#endif

/* ---- small helpers ------------------------------------------------------------ */

static void disp(const uint8_t t[32], char out[65])
{
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", t[31 - i]);
}

static int zero32(const uint8_t *b)
{
    for (int i = 0; i < 32; i++)
        if (b[i]) return 0;
    return 1;
}

static gzp_speedup_t *su(gzp_api_t *a) { return a ? a->speedup : NULL; }

/* ---- what the funding engine knows of a lobby's funding ------------------------- */

typedef struct {
    int have, host, state;
    uint8_t txid[32];                  /* the funding's, internal order */
    uint32_t vout;                     /* the factory's output */
    uint32_t tip, deadline, basis, conf, waited, left;
    gz_fund_wait_t level;
    int waiting;                       /* broadcast (host) or acked (member), not yet Live, deadline known */
    int unconfirmed;                   /* no confirmation seen */
    int past_deadline;
    /* host only */
    const uint8_t *stx;                /* the signed funding, as the engine sent it */
    size_t slen;
    uint64_t fee, vsize, rate, planned_rate, ceiling;
    int has_change, handle;
    uint32_t handle_vout;
    uint64_t change_sat;
    uint8_t change_script[34];
} facts_t;

static int facts(gzp_api_t *a, const uint8_t scope[32], facts_t *f)
{
    const gz_fund_factory_t *x;
    memset(f, 0, sizeof *f);
    if (!a->node || !*a->node || !a->node_running) return 0;
    x = gz_node_fund_factory(*a->node, scope, &f->tip, &f->host);
    if (!x) return 0;
    f->have = 1;
    f->state = x->state;
    memcpy(f->txid, x->funding.txid, 32);
    f->vout = x->funding.vout;
    f->deadline = x->deadline;
    f->conf = x->conf;
    f->unconfirmed = x->conf == 0;
    if (f->host) {
        f->basis = x->plan_tip_known ? x->plan_tip : (x->deadline > 36 ? x->deadline - 36 : 0);
        f->waiting = x->state == GZ_FUND_ST_BROADCAST && x->signed_len > 0 && x->deadline && !x->deadline_pending;
    } else {
        f->basis = x->ack_tip;
        f->waiting = x->state == GZ_FUND_ST_ACKED && x->deadline;
    }
    f->level = gz_fund_wait_level(f->tip, f->basis, f->deadline, &f->waited, &f->left);
    f->past_deadline = f->tip >= f->deadline;
    if (f->host && x->signed_len > 0) {
        static uint8_t bare[GZ_FUND_MAX_TX];
        size_t n = 0;
        gz_tx_info_t info;
        uint64_t in_sum = 0, out_sum = 0;
        f->stx = x->signed_tx;
        f->slen = x->signed_len;
        if (!gz_fund_tx_strip(x->signed_tx, x->signed_len, bare, sizeof bare, &n) || !gz_tx_parse(bare, n, &info) ||
            !gz_fund_tx_vsize(x->signed_tx, x->signed_len, &f->vsize, NULL) || info.n_in != x->n_in)
            return 1;   /* known, but its numbers are not: no speed-up offered */
        for (size_t i = 0; i < x->n_in; i++) in_sum += x->prev[i].amount;
        for (size_t i = 0; i < info.n_out; i++) {
            uint64_t v;
            const uint8_t *s;
            size_t sl;
            if (!gz_tx_output(bare, n, &info, i, &v, &s, &sl)) return 1;
            out_sum += v;
            if (info.n_out == 2 && i != f->vout && sl == 34 && s[0] == 0x51 && s[1] == 0x20) {
                f->has_change = 1;
                f->handle_vout = (uint32_t)i;
                f->change_sat = v;
                memcpy(f->change_script, s, 34);
            }
        }
        if (in_sum < out_sum || !f->vsize) {
            f->has_change = 0;
            return 1;
        }
        f->fee = in_sum - out_sum;
        f->rate = f->fee * 1000 / f->vsize;
        f->planned_rate = x->feerate ? x->feerate : f->rate;
        f->ceiling = f->planned_rate * GZP_SU_CEILING_TIMES;
        if (f->ceiling > GZT_FEERATE_MAX_SAT_PER_KVB) f->ceiling = GZT_FEERATE_MAX_SAT_PER_KVB;
        f->handle = f->has_change &&
                    f->change_sat >= gzt_funding_handle_min((gzt_feerate){f->ceiling}, f->vsize, f->fee);
    }
    return 1;
}

/* The servers' estimate for GZP_SU_ESTIMATE_TARGET blocks, sat/kvB, read at most
 * once a tip (and a minute); 0 when none answers. An opinion, never a fact. */
static uint64_t estimate(gzp_api_t *a, uint32_t tip)
{
    gzp_speedup_t *s = su(a);
    gz_fee_estimates e;
    uint64_t now = gzp_mono_ms();
    if (!s || !a->chain || !a->chain->active || !a->chain->lookup.view) return 0;
    if (s->est_ms && s->est_tip == tip && now - s->est_ms < 60000) return s->est_kvb;
    s->est_ms = now;
    s->est_tip = tip;
    s->est_kvb = 0;
    memset(&e, 0, sizeof e);
    if (gz_chain_fee_estimates(a->chain->lookup.view, &e) == GZ_CHAIN_OK && e.count > 0) {
        s->est_kvb = e.entries[e.count - 1].sat_per_kvb;
        for (size_t i = 0; i < e.count; i++)
            if (e.entries[i].target >= GZP_SU_ESTIMATE_TARGET) {
                s->est_kvb = e.entries[i].sat_per_kvb;
                break;
            }
    }
    return s->est_kvb;
}

static gzp_su_child_t *child_of(gzp_speedup_t *s, const uint8_t scope[32], const uint8_t funding[32])
{
    for (int i = 0; s && i < GZP_SU_CHILDREN; i++)
        if (s->ch[i].used && memcmp(s->ch[i].scope, scope, 32) == 0 &&
            (!funding || memcmp(s->ch[i].funding_txid, funding, 32) == 0))
            return &s->ch[i];
    return NULL;
}

/* ---- the child file: written and synced before a child is sent ---------------- */

static void put64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

#define SU_MAGIC "GZCHILD1"
#define SU_ENTRY_MAX (32 + 32 + 1 + 8 + 8 + 8 + 1 + GZ_CMD_MAX_REQUEST_ID + 2 + GZP_SU_CHILD_MAX)

static int file_write(gzp_speedup_t *s)
{
    static uint8_t b[8 + 1 + GZP_SU_CHILDREN * SU_ENTRY_MAX + 32];
    size_t at = 9;
    int n = 0, fd;
    char tmp[4300], dirp[4200];
    char *slash;
    memcpy(b, SU_MAGIC, 8);
    for (int i = 0; i < GZP_SU_CHILDREN; i++) {
        const gzp_su_child_t *c = &s->ch[i];
        size_t rl;
        if (!c->used) continue;
        rl = strlen(c->rid);
        memcpy(b + at, c->scope, 32);
        memcpy(b + at + 32, c->funding_txid, 32);
        at += 64;
        b[at++] = (uint8_t)c->sent;
        put64(b + at, c->fee);
        put64(b + at + 8, c->package_rate);
        put64(b + at + 16, c->change_sat);
        at += 24;
        b[at++] = (uint8_t)rl;
        memcpy(b + at, c->rid, rl);
        at += rl;
        b[at++] = (uint8_t)(c->len & 0xff);
        b[at++] = (uint8_t)(c->len >> 8);
        memcpy(b + at, c->tx, c->len);
        at += c->len;
        n++;
    }
    b[8] = (uint8_t)n;
    SHA256(b, at, b + at);
    at += 32;
    snprintf(tmp, sizeof tmp, "%s.tmp", s->path);
    if ((fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600)) < 0) return -1;
    if (write(fd, b, at) != (ssize_t)at || fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    close(fd);
    if (rename(tmp, s->path) != 0) {
        unlink(tmp);
        return -1;
    }
    snprintf(dirp, sizeof dirp, "%s", s->path);
    if ((slash = strrchr(dirp, '/')) != NULL) {
        *slash = 0;
        if ((fd = open(dirp, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) {
            int r = fsync(fd);
            close(fd);
            if (r != 0) return -1;
        }
    }
    return 0;
}

static int file_read(gzp_speedup_t *s)
{
    static uint8_t b[8 + 1 + GZP_SU_CHILDREN * SU_ENTRY_MAX + 32 + 1];
    uint8_t d[32];
    size_t len = 0, at = 9;
    ssize_t r;
    int fd = open(s->path, O_RDONLY | O_CLOEXEC), n;
    if (fd < 0) return errno == ENOENT ? 0 : -1;
    while ((r = read(fd, b + len, sizeof b - len)) > 0) len += (size_t)r;
    close(fd);
    if (r < 0 || len < 9 + 32 || len == sizeof b || memcmp(b, SU_MAGIC, 8) != 0) return -1;
    SHA256(b, len - 32, d);
    if (memcmp(d, b + len - 32, 32) != 0 || (n = b[8]) > GZP_SU_CHILDREN) return -1;
    len -= 32;
    for (int i = 0; i < n; i++) {
        gzp_su_child_t *c = &s->ch[i];
        size_t rl, tl;
        if (at + 64 + 1 + 24 + 1 > len) return -1;
        memcpy(c->scope, b + at, 32);
        memcpy(c->funding_txid, b + at + 32, 32);
        at += 64;
        c->sent = b[at++] ? 1 : 0;
        c->fee = get64(b + at);
        c->package_rate = get64(b + at + 8);
        c->change_sat = get64(b + at + 16);
        at += 24;
        rl = b[at++];
        if (rl > GZ_CMD_MAX_REQUEST_ID || at + rl + 2 > len) return -1;
        memcpy(c->rid, b + at, rl);
        c->rid[rl] = 0;
        at += rl;
        tl = (size_t)b[at] | (size_t)b[at + 1] << 8;
        at += 2;
        if (tl == 0 || tl > GZP_SU_CHILD_MAX || at + tl > len || !gz_txid_from_raw(b + at, tl, c->txid)) return -1;
        memcpy(c->tx, b + at, tl);
        c->len = tl;
        at += tl;
        c->used = 1;
    }
    return at == len ? n : -1;
}

int gzp_speedup_open(gzp_speedup_t *s, const char *datadir)
{
    int n;
    memset(s, 0, sizeof *s);
    snprintf(s->path, sizeof s->path, "%s/%s", datadir, GZP_SU_FILE);
    n = file_read(s);
    if (n < 0) {
        char bad[4300];
        memset(s->ch, 0, sizeof s->ch);
        snprintf(bad, sizeof bad, "%s.bad", s->path);
        (void)rename(s->path, bad);
        gzp_log("speedup-file damaged kept=%s.bad", GZP_SU_FILE);
        return -1;
    }
    s->resume_due = n > 0;
    if (n > 0) gzp_log("speedup-resume children=%d", n);
    return 0;
}

/* ---- sending ------------------------------------------------------------------ */

/* The funding and its child as one package; where the servers have no package
 * route, the child alone (the funding is already out). The outcome is logged. */
static void send_child(gzp_api_t *a, gzp_su_child_t *c, const facts_t *f, const char *why, const char **how,
                       char *reason, size_t cap)
{
    gz_package_result r;
    char ft[65], ct[65];
    *how = "not_sent";
    if (reason && cap) reason[0] = 0;
    disp(c->funding_txid, ft);
    disp(c->txid, ct);
    if (!a->chain || !a->chain->active || !a->chain->lookup.view || !gz_network_is_test(a->chain->network)) {
        gzp_log("speedup-sent funding=%s child=%s why=%s how=not_sent reason=no_chain", ft, ct, why);
        return;
    }
    memset(&r, 0, sizeof r);
    gz_chain_broadcast_package(a->chain->lookup.view, f->stx, f->slen, c->tx, c->len, &r);
    if (r.result == GZ_CHAIN_UNSUPPORTED) {
        gz_broadcast_result b;
        memset(&b, 0, sizeof b);
        gz_chain_broadcast(a->chain->lookup.view, c->tx, c->len, &b);
        *how = b.result == GZ_CHAIN_OK ? "alone" : "refused";
        if (reason && cap) snprintf(reason, cap, "%s", b.reason);
    } else {
        *how = r.result == GZ_CHAIN_OK ? "package" : "refused";
        if (reason && cap) snprintf(reason, cap, "%s", r.child.reason[0] ? r.child.reason : r.reason);
    }
    c->sent = 1;
    c->sent_tip = f->tip;
    gzp_log("speedup-sent funding=%s child=%s why=%s how=%s result=%s reason=%s", ft, ct, why, *how,
            gz_chain_result_name(r.result), reason && reason[0] ? reason : "-");
}

void gzp_speedup_turn(gzp_api_t *a)
{
    gzp_speedup_t *s = su(a);
    uint32_t tip;
    int changed = 0;
    if (!s || !a->wport || !a->node_running || !a->chain || !a->chain->have_tip) return;
    tip = a->chain->tip.height;
    if (tip == s->last_tip && !s->resume_due) return;
    s->last_tip = tip;
    s->resume_due = 0;
    for (int i = 0; i < GZP_SU_CHILDREN; i++) {
        gzp_su_child_t *c = &s->ch[i];
        facts_t f;
        const char *how;
        if (!c->used) continue;
        if (!facts(a, c->scope, &f) || memcmp(f.txid, c->funding_txid, 32) != 0 || f.state == GZ_FUND_ST_LIVE ||
            f.state == GZ_FUND_ST_LIVE_LATE || f.state == GZ_FUND_ST_ABANDONED || f.state == GZ_FUND_ST_DEAD ||
            f.state == GZ_FUND_ST_FAILED) {
            /* buried, ended, or another funding now: the child has done its work or never can */
            char ct[65];
            disp(c->txid, ct);
            gzp_log("speedup-forget child=%s state=%d", ct, f.state);
            memset(c, 0, sizeof *c);
            changed = 1;
            continue;
        }
        if (!f.waiting || !f.unconfirmed || f.past_deadline || !f.stx) continue;
        send_child(a, c, &f, "block", &how, NULL, 0);
        changed = 1;
    }
    if (changed && file_write(s) != 0) gzp_log("speedup-file write-failed");
}

/* ---- JSON ----------------------------------------------------------------------- */

static void waiting_json(gzp_api_t *a, gz_jw *w, const facts_t *f)
{
    char t[65];
    uint64_t est;
    int stuck_low, stuck_long;
    gz_jw_obj(w);
    disp(f->txid, t);
    gz_jw_kstr(w, "funding_txid", t);
    gz_jw_kint(w, "waited_blocks", f->waited);
    gz_jw_kint(w, "ends_in_blocks", f->left);
    gz_jw_kstr(w, "level", f->level == GZ_FUND_WAIT_RED ? "red" : f->level == GZ_FUND_WAIT_AMBER ? "amber" : "normal");
    gz_jw_kint(w, "counted_from_height", f->basis);
    gz_jw_kint(w, "deadline_height", f->deadline);
    gz_jw_kint(w, "confirmations", f->conf);
    est = f->unconfirmed ? estimate(a, f->tip) : 0;
    if (f->host && f->vsize) gz_jw_kint(w, "rate_sat_per_kvb", (int64_t)f->rate);
    else gz_jw_knull(w, "rate_sat_per_kvb");   /* a member does not know the funding's inputs */
    if (est) gz_jw_kint(w, "network_rate_sat_per_kvb", (int64_t)est);
    else gz_jw_knull(w, "network_rate_sat_per_kvb");
    /* D-speedup-4: stuck when unconfirmed after a block while paying less than the servers' estimate, or
     * unconfirmed past the normal wait (the amber line) */
    stuck_low = f->unconfirmed && f->waited >= GZP_SU_STUCK_BLOCKS && est && f->host && f->vsize && f->rate < est;
    stuck_long = f->unconfirmed && f->waited > GZ_FUND_WAIT_NORMAL;
    gz_jw_kbool(w, "stuck", stuck_low || stuck_long);
    if (stuck_low) gz_jw_kstr(w, "stuck_rule", "below_network_rate");
    else if (stuck_long) gz_jw_kstr(w, "stuck_rule", "waited_long");
    else gz_jw_knull(w, "stuck_rule");
    gz_jw_knull(w, "spend_back");
    gz_jw_end_obj(w);
}

static int signing_built(void)
{
#ifdef GZP_TEST_BUILD
    return 1;
#else
    return 0;   /* D-speedup-1: no signer purpose for the child in the release program */
#endif
}

static void speed_up_json(gzp_api_t *a, gz_jw *w, const uint8_t scope[32], const facts_t *f)
{
    gzp_su_child_t *c = child_of(su(a), scope, f->txid);
    char t[65];
    const char *why = NULL;
    gz_jw_obj(w);
    gz_jw_kstr(w, "handle", f->handle ? "change" : "none");
    if (f->has_change) gz_jw_kint(w, "change_sat", (int64_t)f->change_sat);
    else gz_jw_knull(w, "change_sat");
    if (!f->handle)
        gz_jw_kraw(w, "warning", "{\"code\":\"no_speed_up_handle\",\"blocks\":36,\"text\":\"This funding can't be sped up "
                                 "if it gets stuck. If it doesn't confirm within 36 blocks, the lobby ends and the members are "
                                 "released. The coins stay yours.\"}");
    else gz_jw_knull(w, "warning");
    if (!f->handle) why = "no_speed_up_handle";
    else if (!f->unconfirmed) why = "confirming";
    else if (f->past_deadline) why = "deadline_passed";
    else if (!signing_built()) why = "signer_purpose_pending";
    gz_jw_kbool(w, "available", why == NULL);
    if (why) gz_jw_kstr(w, "unavailable", why);
    else gz_jw_knull(w, "unavailable");
    gz_jw_kint(w, "ceiling_sat_per_kvb", (int64_t)f->ceiling);
    {   /* where the rate box starts: the servers' estimate when it is above the funding's rate, else twice it */
        uint64_t est = f->unconfirmed ? estimate(a, f->tip) : 0, lo = est > f->rate ? est : f->rate * 2;
        if (lo > f->ceiling) lo = f->ceiling;
        gz_jw_kint(w, "lowest_rate_sat_per_kvb", (int64_t)lo);
    }
    gz_jw_kbool(w, "sent", c != NULL && c->sent);
    if (c) {
        gz_jw_key(w, "child");
        gz_jw_obj(w);
        disp(c->txid, t);
        gz_jw_kstr(w, "txid", t);
        gz_jw_kint(w, "fee_sat", (int64_t)c->fee);
        gz_jw_kint(w, "package_rate_sat_per_kvb", (int64_t)c->package_rate);
        gz_jw_kbool(w, "sent", c->sent);
        gz_jw_end_obj(w);
    } else {
        gz_jw_knull(w, "child");
    }
    gz_jw_end_obj(w);
}

void gzp_speedup_lobby_json(gzp_api_t *a, gz_jw *w, const uint8_t scope[32], int host)
{
    facts_t f;
    int ok = facts(a, scope, &f) && f.host == host && f.waiting;
    gz_jw_key(w, "waiting");
    if (ok) waiting_json(a, w, &f);
    else gz_jw_null(w);
    if (host) {
        gz_jw_key(w, "speed_up");
        if (ok) speed_up_json(a, w, scope, &f);
        else gz_jw_null(w);
    }
}

void gzp_speedup_factory_json(gzp_api_t *a, gz_jw *w, const uint8_t scope[32], int host)
{
    facts_t f;
    gz_jw_key(w, "funding_wait");
    if (!(facts(a, scope, &f) && f.host == host && f.waiting)) {
        gz_jw_null(w);
        return;
    }
    gz_jw_obj(w);
    gz_jw_key(w, "waiting");
    waiting_json(a, w, &f);
    if (host) {
        gz_jw_key(w, "speed_up");
        speed_up_json(a, w, scope, &f);
    }
    gz_jw_end_obj(w);
}

/* ---- the calls ------------------------------------------------------------------ */

static int err_at(gz_api_error *err, int status, const char *code, const char *field, const char *params)
{
    gz_api_err_set(err, code, field, params ? "%s" : NULL, params);
    return status;
}

/* {id} to the hosted lobby's scope: 0, or the status with err set. A member's own
 * lobby is 403 host_only (D-speedup-7): the call is the host's alone. */
static int scope_of(gzp_api_t *a, const gz_api_call *c, uint8_t scope[32], gz_api_error *err)
{
    if (c->path_id && gzp_api_scope_of(a, c->path_id, 1, scope, NULL)) return 0;
    if (c->path_id && gzp_api_scope_of(a, c->path_id, 0, scope, NULL))
        return err_at(err, 403, "host_only", NULL, "{\"reason\":\"member\"}");
    return err_at(err, 404, "not_found", NULL, NULL);
}

/* The facts of a funding that may be sped up now: 0, or the status with err set. */
static int speedable(gzp_api_t *a, const uint8_t scope[32], facts_t *f, gz_api_error *err)
{
    char p[300];
    if (!a->node_running) return err_at(err, 503, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
    if (!facts(a, scope, f) || !f->host) return err_at(err, 409, "not_waiting", NULL, "{\"reason\":\"not_broadcast\"}");
    if (!f->waiting) return err_at(err, 409, "not_waiting", NULL, f->state == GZ_FUND_ST_LIVE || f->state == GZ_FUND_ST_LIVE_LATE
                                                                    ? "{\"reason\":\"buried\"}" : "{\"reason\":\"not_broadcast\"}");
    if (!f->unconfirmed) return err_at(err, 409, "not_waiting", NULL, "{\"reason\":\"confirming\"}");
    if (f->past_deadline) return err_at(err, 409, "not_waiting", NULL, "{\"reason\":\"deadline_passed\"}");
    if (!f->stx || !f->vsize) return err_at(err, 409, "chain_in_doubt", NULL, "{\"reason\":\"funding_unread\"}");
    if (!f->has_change) {
        snprintf(p, sizeof p, "{\"reason\":\"no_change\",\"ends_in_blocks\":%u}", (unsigned)f->left);
        return err_at(err, 409, "no_speed_up_handle", NULL, p);
    }
    if (!signing_built())
        return err_at(err, 501, "not_in_this_release", NULL, "{\"release\":\"owner\",\"needs\":\"signer_cpfp_purpose\"}");
    return 0;
}

/* The child's plan at `rate`: 0, or the status with err set. */
static int plan(gzp_api_t *a, const uint8_t scope[32], const facts_t *f, uint64_t rate, gzt_cpfp_plan *p,
                const gzp_su_child_t **old, gz_api_error *err)
{
    gzt_cpfp_request r;
    gzt_cpfp_err e;
    char q[300];
    const gzp_su_child_t *c = child_of(su(a), scope, f->txid);
    memset(&r, 0, sizeof r);
    r.parent_fee = f->fee;
    r.parent_vsize = f->vsize;
    r.change_sat = f->change_sat;
    r.target.sat_per_kvb = rate;
    r.ceiling.sat_per_kvb = f->ceiling;
    r.replaces_fee = c ? c->fee : 0;
    r.incremental.sat_per_kvb = GZP_SU_INCREMENTAL;
    *old = c;
    e = gzt_cpfp_plan_child(&r, p);
    switch (e) {
    case GZT_CPFP_OK: return 0;
    case GZT_CPFP_ABOVE_CEILING:
        snprintf(q, sizeof q, "{\"asked_sat_per_kvb\":%llu,\"ceiling_sat_per_kvb\":%llu,\"funding_rate_sat_per_kvb\":%llu}",
                 (unsigned long long)rate, (unsigned long long)f->ceiling, (unsigned long long)f->rate);
        return err_at(err, 400, "fee_above_ceiling", "/fee_rate_sat_per_kvb", q);
    case GZT_CPFP_NOT_HIGHER:
        snprintf(q, sizeof q, "{\"asked_sat_per_kvb\":%llu,\"funding_rate_sat_per_kvb\":%llu}", (unsigned long long)rate,
                 (unsigned long long)f->rate);
        return err_at(err, 409, "rate_not_higher", "/fee_rate_sat_per_kvb", q);
    case GZT_CPFP_SHORT:
        snprintf(q, sizeof q, "{\"reason\":\"change_too_small\",\"change_sat\":%llu,\"ends_in_blocks\":%u}",
                 (unsigned long long)f->change_sat, (unsigned)f->left);
        return err_at(err, 409, "no_speed_up_handle", NULL, q);
    default:
        return err_at(err, 400, "bad_value", "/fee_rate_sat_per_kvb", NULL);
    }
}

static int preview(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gzp_speedup_t *s = su(a);
    const gz_json *rv = c->body ? gz_json_get(c->body, "fee_rate_sat_per_kvb") : NULL;
    uint8_t scope[32], rnd[16];
    facts_t f;
    gzt_cpfp_plan p;
    const gzp_su_child_t *old;
    gzp_su_preview_t *pv = NULL;
    char ft[65], ot[65];
    int st;
    if ((st = scope_of(a, c, scope, err)) != 0) return st;
    if ((st = speedable(a, scope, &f, err)) != 0) return st;
    if (!rv || rv->type != GZ_JSON_INT || rv->i <= 0 || (uint64_t)rv->i > GZT_FEERATE_MAX_SAT_PER_KVB)
        return err_at(err, 400, "bad_value", "/fee_rate_sat_per_kvb", NULL);
    if ((st = plan(a, scope, &f, (uint64_t)rv->i, &p, &old, err)) != 0) return st;
    for (int i = 0; i < GZP_SU_PREVIEWS && !pv; i++)
        if (!s->pv[i].used || s->pv[i].spent || gzp_mono_ms() - s->pv[i].made_ms > GZP_SU_PREVIEW_MS) pv = &s->pv[i];
    if (!pv) pv = &s->pv[0];
    memset(pv, 0, sizeof *pv);
    if (RAND_bytes(rnd, sizeof rnd) != 1) return err_at(err, 500, "internal", NULL, "{\"ref\":\"speedup-rand\"}");
    memcpy(pv->id, "pv_", 3);
    gzp_hex(rnd, sizeof rnd, pv->id + 3);
    pv->used = 1;
    memcpy(pv->scope, scope, 32);
    memcpy(pv->funding_txid, f.txid, 32);
    pv->made_ms = gzp_mono_ms();
    pv->rate = (uint64_t)rv->i;
    pv->fee = p.child_fee;
    pv->package_rate = p.package_rate.sat_per_kvb;
    pv->change_sat = f.change_sat;
    if (old) memcpy(pv->replaces, old->txid, 32);
    disp(f.txid, ft);
    gz_jw_obj(w);
    gz_jw_kstr(w, "preview_id", pv->id);
    gz_jw_kstr(w, "spends", "change");
    gz_jw_kstr(w, "funding_txid", ft);
    gz_jw_kint(w, "change_sat", (int64_t)f.change_sat);
    gz_jw_kint(w, "child_vsize", (int64_t)p.child_vsize);
    gz_jw_kint(w, "child_fee_sat", (int64_t)p.child_fee);
    gz_jw_kint(w, "child_out_sat", (int64_t)p.child_out);
    gz_jw_kint(w, "package_rate_sat_per_kvb", (int64_t)p.package_rate.sat_per_kvb);
    gz_jw_kint(w, "funding_rate_sat_per_kvb", (int64_t)f.rate);
    gz_jw_kint(w, "ceiling_sat_per_kvb", (int64_t)f.ceiling);
    if (old) {
        disp(old->txid, ot);
        gz_jw_kstr(w, "replaces_child_txid", ot);
    } else {
        gz_jw_knull(w, "replaces_child_txid");
    }
    gz_jw_kint(w, "expires_at", c->now + GZP_SU_PREVIEW_MS / 1000);
    gz_jw_end_obj(w);
    gzp_log("speedup-preview funding=%s id=%s rate=%llu fee=%llu package_rate=%llu replaces=%s", ft, pv->id,
            (unsigned long long)pv->rate, (unsigned long long)pv->fee, (unsigned long long)pv->package_rate,
            old ? ot : "none");
    return 200;
}

static void answer(gz_jw *w, const gzp_su_child_t *c, const uint8_t *replaces, const char *how, const char *reason,
                   int replayed)
{
    char t[65];
    gz_jw_obj(w);
    disp(c->txid, t);
    gz_jw_kstr(w, "child_txid", t);
    disp(c->funding_txid, t);
    gz_jw_kstr(w, "funding_txid", t);
    gz_jw_kint(w, "child_fee_sat", (int64_t)c->fee);
    gz_jw_kint(w, "package_rate_sat_per_kvb", (int64_t)c->package_rate);
    if (replaces && !zero32(replaces)) {
        disp(replaces, t);
        gz_jw_kstr(w, "replaces_child_txid", t);
    } else {
        gz_jw_knull(w, "replaces_child_txid");
    }
    gz_jw_kstr(w, "sent", how);
    if (reason && reason[0]) gz_jw_kstr(w, "reason", reason);
    if (replayed) gz_jw_kbool(w, "replayed", 1);
    gz_jw_end_obj(w);
}

#ifdef GZP_TEST_BUILD
/* The child, signed by the test build's spend path (D-speedup-1): the change
 * whole, back to its own script, paying exactly `fee`. 0 on success. */
static int sign_child(gzp_api_t *a, const facts_t *f, uint64_t fee, uint8_t *out, size_t cap, size_t *len)
{
    gzp_wport_t *wp = a->wport;
    char spec[200], ft[65], sc[69];
    uint64_t r, vs = gzt_funding_child_vsize();
    gz_tx_info_t info;
    uint8_t bare[GZP_SU_CHILD_MAX];
    size_t n = 0;
    uint64_t v;
    const uint8_t *s;
    size_t sl;
    /* the rate on the child's own size that pays exactly `fee` (each step of 1 sat/kvB moves it by at most 1 sat) */
    r = fee * 1000 / vs;
    while ((vs * r + 999) / 1000 < fee) r++;
    while (r > 1 && (vs * (r - 1) + 999) / 1000 >= fee) r--;
    if ((vs * r + 999) / 1000 != fee) return -1;
    disp(f->txid, ft);
    gzp_hex(f->change_script, 34, sc);
    snprintf(spec, sizeof spec, "%s:%u:%llu:%s", ft, (unsigned)f->handle_vout, (unsigned long long)f->change_sat, sc);
    {
        gzp_spend_in_t in = {&wp->unlock, (secp256k1_context *)wp->secp, wp->wnet, spec, f->change_script, 34, r, NULL};
        if (gzp_spend_make(&in, out, cap, len) != 0) return -1;
    }
    /* what was signed is what was previewed: one output, the change less exactly `fee`, to the change's script */
    if (!gz_fund_tx_strip(out, *len, bare, sizeof bare, &n) || !gz_tx_parse(bare, n, &info) || info.n_out != 1 ||
        !gz_tx_output(bare, n, &info, 0, &v, &s, &sl) || sl != 34 || memcmp(s, f->change_script, 34) != 0 ||
        v + fee != f->change_sat)
        return -1;
    return 0;
}

/* --test-speedup-replace: the program offers the gate a replacement of the
 * funding (its input 0 spent back to the host, as an RBF bump would, by the
 * wallet's own spend-back builder): the gate must refuse it. */
static int replacement(gzp_api_t *a, const facts_t *f, uint64_t fee, uint8_t *out, size_t cap, size_t *len)
{
    gzp_wport_t *wp = a->wport;
    uint64_t bump = f->fee + fee;
    if (!wp->port.spend_back || !wp->port.spend_back(wp->port.ctx, f->txid, 0, bump, out, cap, len)) return -1;
    return 0;
}
#endif

static int confirm(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    gzp_speedup_t *s = su(a);
    const gz_json *pid = c->body ? gz_json_get(c->body, "preview_id") : NULL;
    const gz_json *cf = c->body ? gz_json_get(c->body, "confirm_fee_sat") : NULL;
    uint8_t scope[32];
    facts_t f;
    gzt_cpfp_plan p;
    const gzp_su_child_t *old;
    gzp_su_preview_t *pv = NULL;
    gzp_su_child_t *slot, keep;
    char q[200], ft[65], ct[65], reason[256];
    const char *how;
    int st;
    gz_fund_su_t g;
    if ((st = scope_of(a, c, scope, err)) != 0) return st;
    /* 7.4: a request id already answered is answered again, whatever the state now */
    if (c->request_id && c->request_id[0])
        for (int i = 0; i < GZP_SU_CHILDREN; i++)
            if (s->ch[i].used && strcmp(s->ch[i].rid, c->request_id) == 0 && memcmp(s->ch[i].scope, scope, 32) == 0) {
                answer(w, &s->ch[i], NULL, s->ch[i].sent ? "sent" : "not_sent", NULL, 1);
                return 202;
            }
    if ((st = speedable(a, scope, &f, err)) != 0) return st;
    for (int i = 0; i < GZP_SU_PREVIEWS && pid && pid->type == GZ_JSON_STR; i++)
        if (s->pv[i].used && strcmp(s->pv[i].id, pid->s) == 0) pv = &s->pv[i];
    if (!pv || pv->spent || gzp_mono_ms() - pv->made_ms > GZP_SU_PREVIEW_MS || memcmp(pv->scope, scope, 32) != 0)
        return err_at(err, 409, "preview_expired", NULL, NULL);
    /* the state the preview was bound to: the same funding, the same child to replace, the same fee now */
    if ((st = plan(a, scope, &f, pv->rate, &p, &old, err)) != 0) return st;
    if (memcmp(pv->funding_txid, f.txid, 32) != 0 || p.child_fee != pv->fee || f.change_sat != pv->change_sat ||
        (old ? memcmp(old->txid, pv->replaces, 32) != 0 : !zero32(pv->replaces)))
        return err_at(err, 409, "preview_expired", NULL, NULL);
    if (!cf || cf->type != GZ_JSON_INT || cf->i < 0 || (uint64_t)cf->i != pv->fee) {
        snprintf(q, sizeof q, "{\"expected\":%llu,\"given\":%lld}", (unsigned long long)pv->fee,
                 cf && cf->type == GZ_JSON_INT ? (long long)cf->i : -1LL);
        return err_at(err, 409, "confirm_mismatch", "/confirm_fee_sat", q);
    }
    if (c->phase == GZ_API_PHASE_CHECK) return 0;
    pv->spent = 1;
    memset(&keep, 0, sizeof keep);
#ifdef GZP_TEST_BUILD
    if (a->opt && a->opt->test_speedup_replace) {
        if (replacement(a, &f, p.child_fee, keep.tx, sizeof keep.tx, &keep.len) != 0)
            return err_at(err, 500, "internal", NULL, "{\"ref\":\"speedup-replacement\"}");
    } else if (sign_child(a, &f, p.child_fee, keep.tx, sizeof keep.tx, &keep.len) != 0) {
        return err_at(err, 500, "internal", NULL, "{\"ref\":\"speedup-sign\"}");
    }
#else
    return err_at(err, 501, "not_in_this_release", NULL, "{\"release\":\"owner\",\"needs\":\"signer_cpfp_purpose\"}");
#endif
    disp(f.txid, ft);
    if (!gz_txid_from_raw(keep.tx, keep.len, keep.txid)) return err_at(err, 500, "internal", NULL, "{\"ref\":\"speedup-txid\"}");
    disp(keep.txid, ct);
    /* THE GATE (H16): only a child of the handle, never a replacement of the funding. In the core. */
    g = gz_fund_speedup_check(f.stx, f.slen, f.vout, f.handle_vout, keep.tx, keep.len);
    if (g != GZ_FUND_SU_CHILD) {
        gzp_log("speedup-refused why=%s cand=%s funding=%s", gz_fund_su_name(g), ct, ft);
        snprintf(q, sizeof q, "{\"reason\":\"%s\"}", gz_fund_su_name(g));
        return err_at(err, 409, "speed_up_refused", NULL, q);
    }
    keep.used = 1;
    memcpy(keep.scope, scope, 32);
    memcpy(keep.funding_txid, f.txid, 32);
    keep.fee = p.child_fee;
    keep.package_rate = p.package_rate.sat_per_kvb;
    keep.change_sat = f.change_sat;
    snprintf(keep.rid, sizeof keep.rid, "%s", c->request_id ? c->request_id : "");
    /* kept and synced before it is sent: the child of this funding replaces the slot of the one it replaces */
    slot = child_of(s, scope, NULL);
    for (int i = 0; i < GZP_SU_CHILDREN && !slot; i++)
        if (!s->ch[i].used) slot = &s->ch[i];
    if (!slot) return err_at(err, 409, "too_many_children", NULL, NULL);
    {
        gzp_su_child_t was = *slot;
        *slot = keep;
        if (file_write(s) != 0) {
            *slot = was;
            return err_at(err, 503, "node_stopped", NULL, "{\"reason\":\"storage_failed\"}");
        }
    }
    gzp_log("speedup-kept funding=%s child=%s fee=%llu package_rate=%llu replaces=%s", ft, ct,
            (unsigned long long)keep.fee, (unsigned long long)keep.package_rate, zero32(pv->replaces) ? "none" : "child");
#ifdef GZP_TEST_BUILD
    if (a->opt && a->opt->test_crash_before_child_send) {
        gzp_log("speedup-crash before-send child=%s", ct);
        fflush(NULL);
        _exit(3);
    }
#endif
    send_child(a, slot, &f, "confirm", &how, reason, sizeof reason);
    if (file_write(s) != 0) gzp_log("speedup-file write-failed");
    answer(w, slot, pv->replaces, how, reason, 0);
    return 202;
}

int gzp_speedup_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    if (c->id != GZ_API_C_SPEED_UP_PREVIEW && c->id != GZ_API_C_SPEED_UP) return -1;
    if (!su(a)) {
        uint8_t scope[32];
        int st = scope_of(a, c, scope, err);
        if (st) return st;
        return err_at(err, 403, "host_only", NULL, "{\"reason\":\"not_host\"}");
    }
    return c->id == GZ_API_C_SPEED_UP_PREVIEW ? preview(a, c, w, err) : confirm(a, c, w, err);
}
