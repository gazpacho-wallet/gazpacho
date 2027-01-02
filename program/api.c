/* SPDX-License-Identifier: MIT */
/* The local API server inside the program: see api.h. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <openssl/crypto.h>

#include "diag_chain.h"
#include "diag_prog.h"
#include "store_unlock.h"
#include "gazpacho/api_json.h"
#include "gazpacho/command.h"
#include "gazpacho/envelope.h"
#include "api.h"
#include "api_chain.h"
#include "api_lobby.h"
#include "gazpacho/view.h"
#include "gazpacho/node_lock.h"
#include "gazpacho/node_read.h"
#include "unlock_impl.h"
#include "wport.h"

/* ---- the passphrase layer behind the server's passphrase operations ---------- */

static int wallet_state(void *be)
{
    gzp_api_t *a = be;
    switch (a->unlock.state(a->unlock.ctx)) {
    case GZP_WALLET_NONE: return GZ_API_WALLET_NONE;
    case GZP_WALLET_UNLOCKED: return GZ_API_WALLET_UNLOCKED;
    default: return GZ_API_WALLET_LOCKED;
    }
}

static int op_of(int api_op)
{
    switch (api_op) {
    case GZ_API_PP_UNLOCK: return GZP_UNLOCK_OP_UNLOCK;
    case GZ_API_PP_CHECK: return GZP_UNLOCK_OP_CHECK;
    case GZ_API_PP_CREATE: return GZP_UNLOCK_OP_CREATE;
    case GZ_API_PP_RESTORE: return GZP_UNLOCK_OP_RESTORE;
    case GZ_API_PP_REVEAL: return GZP_UNLOCK_OP_REVEAL;
    case GZ_API_PP_WORDS_CHECK: return GZP_UNLOCK_OP_WORDS_CHECK;
    default: return 0;   /* start-as-restore: no files-behind state without encrypted storage */
    }
}

static void map_result(const gzp_unlock_result_t *r, gz_api_pp_job *job)
{
    job->reason = r->reason;
    job->a = job->b = 0;
    switch (r->status) {
    case GZP_UNLOCK_OK: job->result = GZ_API_PPR_OK; break;
    case GZP_UNLOCK_WRONG:
        job->result = GZ_API_PPR_WRONG;   /* the wallet's count (storage 12.3) */
        job->a = r->retry_after_s;
        job->b = r->wrong_in_row;
        break;
    case GZP_UNLOCK_NO_WALLET: job->result = GZ_API_PPR_NO_WALLET; break;
    case GZP_UNLOCK_EXISTS: job->result = GZ_API_PPR_EXISTS; break;
    case GZP_UNLOCK_WEAK:
        job->result = GZ_API_PPR_WEAK;
        job->a = r->length;
        job->b = r->minimum;
        break;
    case GZP_UNLOCK_BAD_WORDS:
        job->result = GZ_API_PPR_BAD_WORDS;
        job->a = r->position;
        break;
    case GZP_UNLOCK_FILES_BEHIND: job->result = GZ_API_PPR_FILES_BEHIND; break;
    case GZP_UNLOCK_WORDS_DIFFER: job->result = GZ_API_PPR_WORDS_DIFFER; break;
    case GZP_UNLOCK_STORAGE_FAILED:
        job->result = GZ_API_PPR_NODE_STOPPED;
        job->reason = r->reason && !strcmp(r->reason, "not_built") ? "not_built" : "storage_failed";
        break;
    case GZP_UNLOCK_BUSY:
        job->result = GZ_API_PPR_BUSY;   /* inside the attempts delay: 429 with retry_after_s, not counted */
        job->a = r->retry_after_s;
        break;
    default: job->result = GZ_API_PPR_NOT_CHECKED; break;   /* not checked: never counted */
    }
}

/* Derivation thread: only derives (api_backend.h). */
static void pp_op(void *be, gz_api_pp_job *job)
{
    gzp_api_t *a = be;
    gzp_unlock_job_t *u = calloc(1, sizeof *u);
    int i;
    job->out = u;
    if (!u) {
        job->result = GZ_API_PPR_NOT_CHECKED;
        return;
    }
    u->op = op_of(job->op);
    if (!u->op) {
        job->result = GZ_API_PPR_NOT_FILES_BEHIND;
        return;
    }
    if (u->op == GZP_UNLOCK_OP_UNLOCK && a->stopped_reason) {
        /* version_mismatch: this version opens no node on this journal, so it takes no keys (local-api.md 4.7).
         * No op: pp_done then neither finishes an unlock that never began nor maps its empty result over this
         * answer (which turned the refusal into 200 and a session; found by program_version_watch). */
        u->op = 0;
        job->result = GZ_API_PPR_NODE_STOPPED;
        job->reason = a->stopped_reason;
        return;
    }
    u->passphrase = job->passphrase;
    u->passphrase_len = job->passphrase_len;
    for (i = 0; i < GZ_API_WORDS && i < GZP_UNLOCK_WORDS; i++) memcpy(u->words[i], job->words[i], GZP_UNLOCK_WORD_MAX);
    for (i = 0; i < 3; i++) u->positions[i] = job->positions[i];
    a->unlock.begin(a->unlock.ctx, u);
    map_result(&u->result, job);
}

static void wipe_job(gzp_unlock_job_t *u)
{
    OPENSSL_cleanse(u, sizeof *u);
    free(u);
}

/* 12.3, 7.5: a check of the words that passed is saved (words_checked) before the answer says so: the node's
 * API engine saves it in its own batch, durable when the command returns (the executor delivers and drains).
 * The answer then carries the saved time (job->a). A node that is not running answers 503: nothing is saved and
 * the check's id stays usable. */
static void words_checked(gzp_api_t *a, gz_api_pp_job *job)
{
    uint8_t buf[64], c2[2], t[8];
    size_t at = 0;
    uint64_t now_s = gzp_wall_ms() / 1000u;
    int rc = -1;
    gz_put_u16(c2, GZ_CMD_API_WORDS_CHECKED);
    gz_put_u64(t, now_s);
    if (a->node_running && a->command &&
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)"wc-note", 7) == GZ_OK &&
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2) == GZ_OK &&
        gz_rec_put(buf, sizeof buf, &at, 12, t, 8) == GZ_OK)
        rc = a->command(a->command_ctx, buf, at);
    if (rc != 0) {
        gzp_log("words-check not-saved: the node is not running");
        job->result = GZ_API_PPR_NODE_STOPPED;
        job->reason = "rebuilding";
        return;
    }
    job->a = (int64_t)now_s;
}

/* Loop thread: install, then hand the words out where the call returns them. */
static void pp_done(void *be, gz_api_pp_job *job)
{
    gzp_api_t *a = be;
    gzp_unlock_job_t *u = job->out;
    int i;
    job->out = NULL;
    if (!u) return;
    u->passphrase = job->passphrase;
    u->passphrase_len = job->passphrase_len;
    if (u->op) a->unlock.finish(a->unlock.ctx, u, (int64_t)gzp_mono_ms());
    if (u->op) map_result(&u->result, job);
    if (job->result == GZ_API_PPR_OK && (u->op == GZP_UNLOCK_OP_CREATE || u->op == GZP_UNLOCK_OP_REVEAL)) {
        for (i = 0; i < GZ_API_WORDS; i++) memcpy(job->words[i], u->words[i], GZ_API_WORD_MAX);
        job->nwords = GZ_API_WORDS;
    }
    if (job->result == GZ_API_PPR_OK && u->op == GZP_UNLOCK_OP_RESTORE) a->setup_done = 0;
    if (job->result == GZ_API_PPR_OK && u->op == GZP_UNLOCK_OP_WORDS_CHECK) words_checked(a, job);
    wipe_job(u);
}

static void pp_discard(void *be, gz_api_pp_job *job)
{
    gzp_api_t *a = be;
    gzp_unlock_job_t *u = job->out;
    job->out = NULL;
    if (!u) return;
    u->passphrase = NULL;
    u->passphrase_len = 0;
    if (u->op) a->unlock.discard(a->unlock.ctx, u, (int64_t)gzp_mono_ms());
    wipe_job(u);
}

/* Words checks left in 24 hours: the program keeps none of its own yet (P6a's
 * API engine saves them, local-api.md 7.5); the server's limit applies. */
static int words_checks_left(void *be, int64_t now, int64_t *retry)
{
    (void)be;
    (void)now;
    *retry = 0;
    return 3;
}

static const char *jstr0(const gz_json *b, const char *k)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

/* ---- the wallet shown (local-api.md 18) ------------------------------------ */

/* The wallet GET /wallet and the status show: a host's, or a member's payout wallet once it is open. To look at only:
 * every call that takes an address, asks for a read or spends asks a->wport, a host's alone. */
static gzp_wport_t *shown_wallet(const gzp_api_t *a) { return a->wport ? a->wport : a->payout_wport; }

/* The API runs on the loop's one thread: the static buffers are never shared, and are wiped after each answer. */
#define COINS_SHOWN (GZP_WPORT_COINS + GZP_WPORT_WAITING)
static gzt_coin coins_at[COINS_SHOWN];
static uint32_t coins_height[COINS_SHOWN];
static uint8_t coins_held[COINS_SHOWN];   /* GZP_HELD_* */
typedef struct {
    size_t n;
    uint32_t tip;
    uint64_t free_sat, aside;     /* aside: held by a plan, and waiting */
    gzp_wport_sums_t sums;
} wallet_read_t;

/* What its last read found, set aside what a plan holds or is not buried yet. 0: it has not been read yet, and nothing is known. */
static int wallet_read(const gzp_api_t *a, wallet_read_t *r)
{
    int published = 0;
    memset(r, 0, sizeof *r);
    r->n = gzp_wport_snapshot(shown_wallet(a), coins_at, coins_height, coins_held, COINS_SHOWN, &r->tip, &published,
                              &r->sums);
    r->aside = r->sums.waiting;   /* the sum, which holds more than are listed */
    for (size_t i = 0; i < r->n; i++) {
        if (coins_held[i] == GZP_HELD_PLAN) r->aside += coins_at[i].amount;
        if (coins_held[i] == GZP_HELD_NOT) r->free_sat += coins_at[i].amount;
    }
    return published;
}

static void wipe_coins(void)
{
    OPENSSL_cleanse(coins_at, sizeof coins_at);
    OPENSSL_cleanse(coins_height, sizeof coins_height);
    OPENSSL_cleanse(coins_held, sizeof coins_held);
}

void gzp_api_wallet_facts(gzp_api_t *a, gz_api_status_facts *f)
{
    /* The wallet's coin list (11.2 coins; review of PR 88, M-1), a host's or a member's open one: its state, and
     * coins_incomplete while it cannot be read or was published without an
     * address (11.4), after the core's items. */
    f->on_chain_free_sat = f->set_aside_sat = -1;   /* null until the wallet knows (D-memwallet-2) */
    if (shown_wallet(a)) {
        gzp_wport_coins_t c;
        wallet_read_t r;
        gzp_wport_coins(shown_wallet(a), &c);
        if (wallet_read(a, &r)) {
            f->on_chain_free_sat = (int64_t)r.free_sat;
            f->set_aside_sat = (int64_t)r.aside;
        }
        wipe_coins();
        if (gzp_wport_coins_json(&c, a->coins_json, sizeof a->coins_json) > 0) {
            f->coins_json = a->coins_json;
            if (gzp_wport_coins_attention(&c) && f->nattention < GZ_API_MAX_ATTENTION) {
                gz_api_attention *t = &f->attention[f->nattention++];
                memset(t, 0, sizeof *t);
                t->id = "att_coins";
                t->code = "coins_incomplete";
                t->params_json = a->coins_json;
            }
        }
    }
}

/* ---- status (local-api.md 11) --------------------------------------------- */

static int status(void *be, gz_api_status_facts *f)
{
    gzp_api_t *a = be;
    int w = wallet_state(a);
    f->network = a->network;
    f->test_coins = 1;
    /* version_mismatch: node_stopped, with the keys dropped (local-api.md 4.7 step 3) */
    f->wallet = w == GZ_API_WALLET_NONE ? GZ_API_STW_NONE
              : a->stopped_reason ? GZ_API_STW_NODE_STOPPED
              : w == GZ_API_WALLET_LOCKED ? GZ_API_STW_LOCKED
              : !a->node_running ? GZ_API_STW_NODE_STOPPED
              : a->setup_done ? GZ_API_STW_READY : GZ_API_STW_CREATED_NOT_FINISHED;
    if (f->wallet == GZ_API_STW_NODE_STOPPED) f->wallet_reason = a->stopped_reason ? a->stopped_reason : "rebuilding";
    /* The chain view, honestly, from the sources' status (api_chain.c; 11.2's table): never "agree" without a
     * built-in server (D-chainwire-8). */
    gzp_api_chain_strip(a, &f->chain_state, &f->servers_agreeing, &f->operators);
    f->chain_height = a->chain && a->chain->have_tip ? (int64_t)a->chain->tip.height : 0;
    {
        /* The diagnostic mode's banner field (diagnostics.md 3.4). */
        uint64_t until = 0;
        f->diag_show = gzpd_status(&f->diag_on, &f->diag_source, &until, &f->diag_state);
        f->diag_until_at = (int64_t)until;
    }
    f->version = 1;
    f->pause_state = "off";
    f->memory_locked = 0;
    f->has_something_to_watch = 0;
    f->lock_since = a->lock_since ? a->lock_since : "start";
    f->locked_since_at = a->locked_since_at;
    /* The locked watcher (SL2-D1, local-api.md 4.7): watcher_locked while it
     * runs, with penalty_file_short when the file is short (rule 7);
     * otherwise nobody watches while locked, and why. */
    f->watcher_runs = a->lw_runs;
    f->watching_reason = a->lw_reason ? a->lw_reason : a->lw_runs ? NULL : "no_bundle";
    if (a->lw_runs && a->lw_watching) f->has_something_to_watch = 1;
    /* rev207b M-4: a bundle refused, damaged or gone: nothing pays at E while locked (at_risk headline) */
    if (a->lw_take_out) f->locked_flags |= GZ_API_LF_SOMETHING_TO_TAKE_OUT;
    /* the design-2 unlock_by from B10 (local-api.md 4.10 IL-8, exit.md 4.4) */
    if (a->lw_unlock_by) {
        f->unlock_by_height = a->lw_unlock_by;
        /* the time estimate at 600 s a block from the tip, when there is one */
        f->unlock_by_at = (int64_t)(gzp_wall_ms() / 1000u) +
                          (f->chain_height && a->lw_unlock_by > f->chain_height
                               ? ((int64_t)a->lw_unlock_by - f->chain_height) * 600 : 0);
        f->has_something_to_watch = 1;
    }
    /* a released payment on B10 while locked: the headline names its
     * deadline, at_risk (4.7, IL-8, IL-D17; revlba M-3). Before Q11 it is
     * the only thing that says to unlock before go_on_chain_by(h) */
    if (a->lw_payment_secret && a->lw_unlock_by) f->locked_flags |= GZ_API_LF_PAYMENT_SECRET;   /* RULE-IL:HEADLINE */
    f->as_of_height = f->chain_height;
    /* 11.2 watching: every factory not ended or dead is watched (an abandoned one while still watched), from the
     * same view the factory calls answer (factories.h) */
    gzp_api_watching_facts(a, w, f);
    /* 11.4: the core's attention items (kind 7), with their lobby's role */
    if (w == GZ_API_WALLET_UNLOCKED) {
        gzp_view_attention(&a->view, &a->attention);
        for (int i = 0; i < a->attention.n; i++) f->attention[i] = a->attention.item[i];
        f->nattention = a->attention.n;
        {   /* items left out are logged, once per change (review A of #107, L3) */
            char said[sizeof a->attention_dropped_said];
            size_t at = 0;
            said[0] = 0;
            for (int i = 0; i < a->attention.skipped && i < GZP_ATT_DROPPED_MAX && at < sizeof said; i++)
                at += (size_t)snprintf(said + at, sizeof said - at, "%s%s", i ? ", " : "", a->attention.dropped[i]);
            if (strcmp(said, a->attention_dropped_said) != 0) {
                if (a->attention.skipped) gzp_log("attention: %d item(s) left out of the status: %s%s", a->attention.skipped, said,
                                                  a->attention.skipped > GZP_ATT_DROPPED_MAX ? ", ..." : "");
                snprintf(a->attention_dropped_said, sizeof a->attention_dropped_said, "%s", said);
            }
        }
    }
    /* the idle lock (local-api.md 4.10 IL-6): its object, and its attention items */
    if (w == GZ_API_WALLET_UNLOCKED) gzp_il_facts(a, f);
    gzp_api_wallet_facts(a, f);   /* after the core's items */
    return 0;
}

/* ---- calls ------------------------------------------------------------------ */

/* GET /wallet (local-api.md 18): the confirmed coins, those not free set aside, and the sum of the unconfirmed. Before the
 * wallet is open or read its state says so and every figure is null, never a 0 (D-memwallet-1, D-memwallet-2). */
int gzp_api_wallet_json(gzp_api_t *a, gz_jw *w)
{
    static const char *const STATE[] = {"scanning", "complete", "incomplete"};
    const char *state = "not_open";
    wallet_read_t r;
    int known = 0;
    memset(&r, 0, sizeof r);
    if (shown_wallet(a)) {
        gzp_wport_coins_t c;
        gzp_wport_coins(shown_wallet(a), &c);   /* before the read: never "complete" with no figure */
        state = STATE[c.state];
        known = wallet_read(a, &r);
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "state", state);
    if (known) {
        gz_jw_kint(w, "free_sat", (int64_t)r.free_sat);
        gz_jw_kint(w, "unconfirmed_sat", (int64_t)r.sums.unconfirmed);
        gz_jw_kint(w, "set_aside_sat", (int64_t)r.aside);
        gz_jw_kint(w, "waiting_sat", (int64_t)r.sums.waiting);
    } else {
        gz_jw_knull(w, "free_sat");
        gz_jw_knull(w, "unconfirmed_sat");
        gz_jw_knull(w, "set_aside_sat");
        gz_jw_knull(w, "waiting_sat");
    }
    gz_jw_kraw(w, "set_aside_for", "[]");
    gz_jw_key(w, "coins");
    gz_jw_arr(w);
    for (size_t i = 0; i < r.n && i < 50; i++) {
        char hex[65];
        gz_hash_to_hex(coins_at[i].txid, hex);
        gz_jw_obj(w);
        gz_jw_kstr(w, "txid", hex);
        gz_jw_kint(w, "vout", coins_at[i].vout);
        gz_jw_kint(w, "amount_sat", (int64_t)coins_at[i].amount);
        gz_jw_kint(w, "confirmations", coins_height[i] && r.tip >= coins_height[i] ? (int64_t)(r.tip - coins_height[i] + 1) : 0);
        gz_jw_knull(w, "received_at");
        if (coins_held[i]) gz_jw_kstr(w, "held_for", coins_held[i] == GZP_HELD_BURIAL ? "burial" : "lobby");
        else gz_jw_knull(w, "held_for");
        gz_jw_end_obj(w);
    }
    gz_jw_end_arr(w);
    if (known) gz_jw_kint(w, "as_of_height", (int64_t)r.tip);
    else gz_jw_knull(w, "as_of_height");
    gz_jw_kstr(w, "chain_view", "in_doubt");   /* one source (11.2) */
    gz_jw_end_obj(w);
    wipe_coins();
    return 200;
}

static int not_yet(gz_api_error *err, const char *needs)
{
    gz_api_err_set(err, "not_in_this_release", NULL, "{\"release\":\"slice1\",\"needs\":\"%s\"}", needs);
    return 501;
}

/* POST /wallet/address and POST /wallet/refresh (18): a host's wallet alone. A member's open one is shown and no more
 * (D-memwallet-3, -6), so neither asks shown_wallet. */
int gzp_api_wallet_address(gzp_api_t *a, gz_jw *w, gz_api_error *err)
{
    gzp_wport_t *host = a->wport;
    char addr[GZW_ADDRESS_MAX];
    int r;
    if (!host) return not_yet(err, "wallet");   /* a host's wallet port only, in Slice 1 */
    r = gzp_wport_new_address(host, addr, sizeof addr);
    if (r == GZP_ADDR_BUSY) {
        gz_api_err_set(err, "node_busy", NULL, NULL);
        return 503;
    }
    if (r == GZP_ADDR_NO_WALLET) {
        gz_api_err_set(err, "no_wallet", NULL, NULL);
        return 409;
    }
    if (r == GZP_ADDR_UNPAID || r == GZP_ADDR_FULL) {
        gz_api_err_set(err, r == GZP_ADDR_UNPAID ? "addresses_unpaid" : "addresses_exhausted", NULL, NULL);
        return 409;
    }
    if (r != GZP_ADDR_OK) {
        gz_api_err_set(err, "internal", NULL, NULL);
        return 500;
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "address", addr);
    gz_jw_end_obj(w);
    return 200;
}

int gzp_api_wallet_refresh(gzp_api_t *a, gz_jw *w, gz_api_error *err)
{
    gzp_wport_t *host = a->wport;
    int r;
    if (!host) return not_yet(err, "wallet");
    r = gzp_wport_request_rescan(host);
    gz_jw_obj(w);
    gz_jw_kbool(w, "reading", r == 1);
    /* the truth (reviews of #139, A M4): held while a plan is live, or nothing reads */
    if (r != 1) gz_jw_kstr(w, "reason", r < 0 ? "funding_plan_live" : "no_reader");
    gz_jw_kbool(w, "pending", r < 0);
    gz_jw_end_obj(w);
    return 202;
}

static const char *jstr(const gz_json *b, const char *k)
{
    const gz_json *v = b ? gz_json_get(b, k) : NULL;
    return v && v->type == GZ_JSON_STR ? v->s : NULL;
}

/* GET /api/v1/signing (14.3), from the status object's GZ_VST_SIGNING. */
static void signing_get(gzp_api_t *a, gz_jw *w)
{
    static const char *const name[] = {"at_join", "auto", "when_unlocked"};
    const gzp_view_obj_t *o = gzp_view_find(&a->view, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    gz_bytes_t all = {o ? o->bytes : NULL, o ? o->len : 0}, v;
    int now = a->member_signing, pend = 0xff;
    uint32_t version = 0;
    if (o && gz_rec_find(all, GZ_VST_SIGNING, &v) == 1 && v.len == 7) {
        now = v.data[0];
        pend = v.data[1];
        version = gz_get_u32(v.data + 2);
    }
    gz_jw_obj(w);
    gz_jw_kstr(w, "member_signing", name[now % 3]);
    if (pend < 3) gz_jw_kstr(w, "pending", name[pend]);
    else gz_jw_knull(w, "pending");
    gz_jw_kraw(w, "available", "[\"at_join\",\"auto\"]");
    gz_jw_knull(w, "node_gate");
    gz_jw_kstr(w, "host_funding", "auto");
    gz_jw_kint(w, "version", version);
    gz_jw_end_obj(w);
}

static int call(void *be, const gz_api_call *c, gz_jw *w, gz_api_error *err, int *effect)
{
    gzp_api_t *a = be;
    int unlocked = wallet_state(a) == GZ_API_WALLET_UNLOCKED;
    switch (c->id) {
    case GZ_API_C_SETUP_GET:
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", wallet_state(a) == GZ_API_WALLET_NONE ? "none" : a->setup_done ? "ready" : "created_not_finished");
        gz_jw_kstr(w, "network", a->network);
        gz_jw_kraw(w, "networks", strcmp(a->network, "signet") == 0
                   ? "[{\"id\":\"signet\",\"available\":true},{\"id\":\"testnet4\",\"available\":false,\"reason\":\"one_operator\"},"
                     "{\"id\":\"mainnet\",\"available\":false,\"reason\":\"switched_off_in_release\"}]"
                   : "[{\"id\":\"signet\",\"available\":false,\"reason\":\"other_network\"},{\"id\":\"testnet4\",\"available\":true},"
                     "{\"id\":\"mainnet\",\"available\":false,\"reason\":\"switched_off_in_release\"}]");
        gz_jw_kint(w, "words", 24);
        gz_jw_end_obj(w);
        return 200;
    case GZ_API_C_FINISH_SETUP: {
        const char *find = jstr(c->body, "find");
        if (!unlocked) { gz_api_err_set(err, "no_wallet", NULL, NULL); return 409; }
        if (!find || strcmp(find, "browse") != 0) {
            gz_api_err_set(err, "bad_value", "/find", "{\"allowed\":[\"browse\"]}");
            return 400;
        }
        /* The preset is the API engine's to save with the conditions (P6a). */
        a->setup_done = 1;
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "ready");
        gz_jw_end_obj(w);
        gz_api_notify(a->srv, "status", NULL);
        return 200;
    }
    case GZ_API_C_RESTORE_GET:
        gz_jw_obj(w);
        gz_jw_kstr(w, "state", "done");
        gz_jw_kint(w, "on_chain_found_sat", 0);
        gz_jw_kstr(w, "factories", "none");
        gz_jw_kraw(w, "lost_seats", "[]");
        gz_jw_end_obj(w);
        return 200;
    case GZ_API_C_BACKUP_GET:
        gz_jw_obj(w);
        gz_jw_key(w, "words");
        gz_jw_obj(w);
        /* the newest words_checked record (7.5), as the journal holds it */
        if (a->words_checked_at) gz_jw_kint(w, "checked_at", (int64_t)a->words_checked_at);
        else gz_jw_knull(w, "checked_at");
        gz_jw_kint(w, "checks_left_today", 3);
        gz_jw_end_obj(w);
        gz_jw_end_obj(w);
        return 200;
    case GZ_API_C_DIAG_SETTINGS_PATCH: {
        /* 20.5: the mode now; cap_bytes and keep_days are checked, not yet
         * kept (the defaults hold). */
        const gz_json *m = c->body ? gz_json_get(c->body, "mode") : NULL;
        const gz_json *cap = c->body ? gz_json_get(c->body, "cap_bytes") : NULL;
        const gz_json *kd = c->body ? gz_json_get(c->body, "keep_days") : NULL;
        int mode = -1;
        if (m) {
            const char *mv = m->type == GZ_JSON_STR ? m->s : "";
            mode = !strcmp(mv, "off") ? GZPD_SET_OFF : !strcmp(mv, "until_restart") ? GZPD_SET_RESTART
                 : !strcmp(mv, "1h") ? GZPD_SET_1H : !strcmp(mv, "24h") ? GZPD_SET_24H : -2;
            if (mode == -2) {
                gz_api_err_set(err, "bad_value", "/mode", NULL);
                return 400;
            }
        }
        if (cap && (cap->type != GZ_JSON_INT || cap->i < 67108864LL || cap->i > 4294967296LL)) {
            gz_api_err_set(err, "bad_value", "/cap_bytes", NULL);
            return 400;
        }
        if (kd && (kd->type != GZ_JSON_INT || kd->i < 1 || kd->i > 365)) {
            gz_api_err_set(err, "bad_value", "/keep_days", NULL);
            return 400;
        }
        if (mode >= 0 && gzpd_program_set(mode, gzp_wall_ms(), gzp_mono_ms()) != 0) {
            gz_api_err_set(err, "diagnostics_failed", NULL, NULL);
            return 500;
        }
    }
    /* the answer is the settings as they are now */
        __attribute__((fallthrough));
    case GZ_API_C_DIAG_SETTINGS_GET: {
        gzpd_settings_t d;
        gzpd_settings(&d);
        gz_jw_obj(w);
        gz_jw_kint(w, "version", 1);
        gz_jw_kbool(w, "on", d.on);
        if (d.source)
            gz_jw_kstr(w, "source", d.source);
        else
            gz_jw_knull(w, "source");
        if (d.until_wall)
            gz_jw_kint(w, "until", (int64_t)(d.until_wall / 1000));
        else
            gz_jw_knull(w, "until");
        gz_jw_kstr(w, "build_default", d.build_default ? "on" : "off");
        gz_jw_kstr(w, "state", d.state);
        gz_jw_kint(w, "cap_bytes", 524288000);
        gz_jw_kint(w, "keep_days", 30);
        gz_jw_kint(w, "used_bytes", (int64_t)d.used_bytes);
        gz_jw_knull(w, "oldest_at");
        gz_jw_kint(w, "dropped_this_run", (int64_t)d.dropped);
        gz_jw_end_obj(w);
        return 200;
    }
    case GZ_API_C_DIAG_EXPORT: {
        /* 20.5: redacted with an ordinary session; full with a fresh
         * sign-in and confirm_level "full". Built now, in memory (12.4). */
        const char *level = jstr0(c->body, "level"), *cl = jstr0(c->body, "confirm_level");
        const gz_json *flt = c->body ? gz_json_get(c->body, "filters") : NULL;
        const char *comp = flt && flt->type == GZ_JSON_OBJ ? jstr0(flt, "component") : NULL;
        const gz_json *fr = c->body ? gz_json_get(c->body, "from") : NULL, *to = c->body ? gz_json_get(c->body, "to") : NULL;
        int full;
        if (!level || (strcmp(level, "redacted") && strcmp(level, "full"))) {
            gz_api_err_set(err, "bad_value", "/level", NULL);
            return 400;
        }
        full = !strcmp(level, "full");
        if (full && !c->fresh) {
            gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL);
            return 403;
        }
        if (full && (!cl || strcmp(cl, "full"))) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm_level", "{\"expected\":\"full\"}");
            return 409;
        }
        const gz_sc_vault_t *v = gzp_wallet_vault_now();
        if (!v) {
            gz_api_err_set(err, "wallet_locked", NULL, NULL);
            return 423;
        }
        /* from and to are seconds (20.5) */
        gzpd_filter_t ef;
        gzpd_filter_any(&ef);
        ef.component = comp;
        ef.from_ms = fr && fr->type == GZ_JSON_INT && fr->i > 0 ? (uint64_t)fr->i * 1000u : 0;
        ef.to_ms = to && to->type == GZ_JSON_INT && to->i > 0 ? (uint64_t)to->i * 1000u + 999u : 0;
        if (ef.from_ms && ef.to_ms && ef.from_ms > ef.to_ms) {
            gz_api_err_set(err, "bad_value", "/to", NULL);
            return 400;
        }
        /* filters.factory, .lobby, .channel: the trace's local number, as a number or as
         * text (alone or after its own prefix), as for the entries */
        static const char *const IDN[3] = {"factory", "lobby", "channel"};
        static const char *const IDF[3] = {"/filters/factory", "/filters/lobby", "/filters/channel"};
        int64_t *idp[3] = {&ef.factory, &ef.lobby, &ef.channel};
        for (int k = 0; flt && flt->type == GZ_JSON_OBJ && k < 3; k++) {
            const gz_json *x = gz_json_get(flt, IDN[k]);
            if (!x || x->type == GZ_JSON_NULL) continue;
            int ok = 0;
            if (x->type == GZ_JSON_INT && x->i >= 0) {
                *idp[k] = x->i;
                ok = 1;
            } else if (x->type == GZ_JSON_STR) {
                const char *p = x->s;
                if ((k == 0 && !strncmp(p, "fac_", 4)) || (k == 1 && !strncmp(p, "lob_", 4))) p += 4;
                char *end;
                errno = 0;
                unsigned long long n = strtoull(p, &end, 10);
                if (*p >= '0' && *p <= '9' && !*end && !errno && n <= INT64_MAX) {
                    *idp[k] = (int64_t)n;
                    ok = 1;
                }
            }
            if (!ok) {
                gz_api_err_set(err, "bad_value", IDF[k], NULL);
                return 400;
            }
        }
        char id[24];
        int rc = gzpd_export_make(v, full, &ef, gzp_mono_ms(), id);
        if (rc == GZPD_EXPORT_BUSY) {
            gz_api_err_set(err, "export_busy", NULL, NULL);
            return 429;
        }
        if (rc == GZPD_EXPORT_TOO_LARGE) {
            gz_api_err_set(err, "export_too_large", NULL, NULL);
            return 413;
        }
        if (rc == GZPD_EXPORT_EMPTY) {
            gz_api_err_set(err, "diagnostics_empty", NULL, NULL);
            return 409;
        }
        if (rc != GZPD_EXPORT_OK) {
            gz_api_err_set(err, "diagnostics_unreadable", NULL, NULL);
            return 500;
        }
        if (a->srv) gz_api_notify(a->srv, "diagnostics", id);
        gz_jw_obj(w);
        gz_jw_kstr(w, "export_id", id);
        gz_jw_kstr(w, "state", "ready");
        gz_jw_end_obj(w);
        return 202;
    }
    case GZ_API_C_DIAG_EXPORT_GET: {
        int full = 0;
        uint64_t entries = 0, bytes = 0;
        if (!c->path_id || gzpd_export_info(c->path_id, gzp_mono_ms(), &full, &entries, &bytes) != 0) {
            gz_api_err_set(err, "not_found", NULL, NULL);
            return 404;
        }
        gz_jw_obj(w);
        gz_jw_kstr(w, "export_id", c->path_id);
        gz_jw_kstr(w, "state", "ready");
        gz_jw_kstr(w, "level", full ? "full" : "redacted");
        gz_jw_kint(w, "entries", (int64_t)entries);
        gz_jw_kint(w, "bytes", (int64_t)bytes);
        gz_jw_end_obj(w);
        return 200;
    }
    case GZ_API_C_DIAG_CHAIN: {
        const char *level = "redacted", *run = NULL;
        char *end;
        for (int i = 0; i < c->nquery; i++) {
            if (!strcmp(c->query_name[i], "level")) level = c->query_value[i];
            else if (!strcmp(c->query_name[i], "run")) run = c->query_value[i];
        }
        unsigned long long corr = c->path_id ? strtoull(c->path_id, &end, 10) : 0;
        if (!c->path_id || *end || !corr) {
            gz_api_err_set(err, "not_found", NULL, NULL);
            return 404;
        }
        int full = !strcmp(level, "full");
        if (full && !c->fresh) {
            gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL);
            return 403;
        }
        const gz_sc_vault_t *v = gzp_wallet_vault_now();
        if (!v) {
            gz_api_err_set(err, "wallet_locked", NULL, NULL);
            return 423;
        }
        char **lines = NULL, run_out[33];
        size_t n = 0;
        int truncated = 0;
        if (gzpd_read_chain(v, (uint64_t)corr, run, full, 5000, &lines, &n, &truncated, run_out) != 0) {
            gz_api_err_set(err, "diagnostics_unreadable", NULL, NULL);
            return 500;
        }
        if (!n) {
            gzpd_free_lines(lines, n);
            gz_api_err_set(err, "not_found", NULL, NULL);
            return 404;
        }
        gz_jw_obj(w);
        gz_jw_kstr(w, "run", run_out);
        gz_jw_kint(w, "corr", (int64_t)corr);
        gz_jw_kstr(w, "level", full ? "full" : "redacted");
        gz_jw_key(w, "entries");
        gz_jw_arr(w);
        for (size_t i = 0; i < n; i++) gz_jw_raw(w, lines[i]);
        gz_jw_end_arr(w);
        if (truncated) gz_jw_kbool(w, "truncated", 1);
        gz_jw_end_obj(w);
        gzpd_free_lines(lines, n);
        return 200;
    }
    case GZ_API_C_DIAG_ERASE: {
        /* 20.5: a fresh sign-in (the server checked it) and the echo. */
        const gz_json *cf = c->body ? gz_json_get(c->body, "confirm") : NULL;
        if (!cf || cf->type != GZ_JSON_STR || strcmp(cf->s, "erase_diagnostics") != 0) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm", "{\"expected\":\"erase_diagnostics\"}");
            return 409;
        }
        uint64_t segs = 0, bytes = 0;
        if (gzpd_erase(&segs, &bytes) != 0) {
            gz_api_err_set(err, "diagnostics_erase_failed", NULL, NULL);
            return 500;
        }
        gz_jw_obj(w);
        gz_jw_kint(w, "segments_deleted", (int64_t)segs);
        gz_jw_kint(w, "bytes_freed", (int64_t)bytes);
        gz_jw_end_obj(w);
        return 200;
    }
    case GZ_API_C_DIAG_ENTRIES: {
#define qfield(qn) (!strcmp(qn, "factory") ? "?factory" : !strcmp(qn, "lobby") ? "?lobby" : \
                    !strcmp(qn, "channel") ? "?channel" : !strcmp(qn, "from") ? "?from" : "?to")
        /* 20.5: unlocked only (the server answers 423 while locked); redacted
         * unless level=full, which needs a fresh sign-in. The cursor is how
         * many newer entries to skip. */
        const char *level = "redacted";
        size_t skip = 0, limit = 50;
        gzpd_filter_t flt;
        gzpd_filter_any(&flt);
        for (int i = 0; i < c->nquery; i++) {
            const char *qn = c->query_name[i], *qv = c->query_value[i];
            if (!strcmp(qn, "level")) level = qv;
            else if (!strcmp(qn, "component")) flt.component = qv;
            else if (!strcmp(qn, "type")) flt.type = qv;
            else if (!strcmp(qn, "factory") || !strcmp(qn, "lobby") || !strcmp(qn, "channel")) {
                /* the trace's local number, alone or after its own prefix (fac_, lob_) */
                const char *p = qv;
                if ((qn[0] == 'f' && !strncmp(p, "fac_", 4)) || (qn[0] == 'l' && !strncmp(p, "lob_", 4))) p += 4;
                char *end;
                errno = 0;
                unsigned long long k = strtoull(p, &end, 10);
                if (!*p || *end || errno || k > INT64_MAX || *p < '0' || *p > '9') {
                    gz_api_err_set(err, "bad_value", qfield(qn), NULL);
                    return 400;
                }
                *(qn[0] == 'f' ? &flt.factory : qn[0] == 'l' ? &flt.lobby : &flt.channel) = (int64_t)k;
            } else if (!strcmp(qn, "from") || !strcmp(qn, "to")) {
                /* seconds since 1970 (UTC); to includes its whole second, as for exports */
                char *end;
                errno = 0;
                unsigned long long s = strtoull(qv, &end, 10);
                if (!*qv || *end || errno || *qv < '0' || *qv > '9' || s > 4102444800ull) {
                    gz_api_err_set(err, "bad_value", qfield(qn), NULL);
                    return 400;
                }
                if (qn[0] == 'f') flt.from_ms = s * 1000u;
                else flt.to_ms = s * 1000u + 999u;
            }
            else if (!strcmp(qn, "limit")) limit = (size_t)strtoul(qv, NULL, 10);
            else if (!strcmp(qn, "cursor")) {
                char *end;
                unsigned long k = strtoul(qv, &end, 10);
                if (*end || k > 10000) {
                    gz_api_err_set(err, "bad_value", "?cursor", NULL);
                    return 400;
                }
                skip = (size_t)k;
            }
        }
        int full = !strcmp(level, "full");
        if (full && !c->fresh) {
            gz_api_err_set(err, "fresh_sign_in_needed", NULL, NULL);
            return 403;
        }
        const gz_sc_vault_t *v = gzp_wallet_vault_now();
        if (!v) {
            gz_api_err_set(err, "wallet_locked", NULL, NULL);
            return 423;
        }
        char **lines = NULL;
        size_t n = 0;
        int more = 0;
        gzd_read_stats_t st;
        memset(&st, 0, sizeof st);
        if (flt.from_ms && flt.to_ms && flt.from_ms > flt.to_ms) {
            gz_api_err_set(err, "bad_value", "?to", NULL);
            return 400;
        }
        if (gzpd_read_lines(v, full, &flt, skip, limit, &lines, &n, &more, &st) != 0) {
            gz_api_err_set(err, "diagnostics_unreadable", NULL, NULL);
            return 500;
        }
        gz_jw_obj(w);
        gz_jw_kstr(w, "level", full ? "full" : "redacted");
        gz_jw_key(w, "entries");
        gz_jw_arr(w);
        for (size_t i = 0; i < n; i++) gz_jw_raw(w, lines[i]);
        gz_jw_end_arr(w);
        if (more) {
            char cur[24];
            snprintf(cur, sizeof cur, "%zu", skip + n);
            gz_jw_kstr(w, "next_cursor", cur);
        } else {
            gz_jw_knull(w, "next_cursor");
        }
        gz_jw_kint(w, "entries_invalid", (int64_t)st.entries_invalid);
        gz_jw_kint(w, "segments_unreadable", (int64_t)st.segments_unreadable);
        gz_jw_end_obj(w);
        gzpd_free_lines(lines, n);
        return 200;
    }
    case GZ_API_C_CONNECTIONS_GET:
    case GZ_API_C_CONNECTIONS_PATCH:
    case GZ_API_C_CHAIN_KEY_CONFIRM:
    case GZ_API_C_CHAIN_ACCEPT_ONE:
    case GZ_API_C_CHAIN_SWAP_NOW:
        return gzp_api_chain_call(a, c, w, err);   /* the chain sources (api_chain.c) */
    case GZ_API_C_FACTORIES:
        return gzp_api_factories_call(a, c, w, err);
    case GZ_API_C_ACTIVITY: {
        /* The ledger as the journal holds it (activity.h; local-api.md 19, 9). */
        const char *show = NULL, *cursor = NULL, *bad = NULL;
        int64_t limit = 0;
        for (int i = 0; i < c->nquery; i++) {
            const char *k = c->query_name[i], *v = c->query_value[i] ? c->query_value[i] : "";
            if (strcmp(k, "show") == 0) show = v;
            else if (strcmp(k, "cursor") == 0) cursor = v;
            else if (strcmp(k, "limit") == 0) {
                char *end = NULL;
                long long n = strtoll(v, &end, 10);
                if (!*v || !end || *end || n < 1) limit = -1;
                else limit = n;
            }
        }
        int code = gzp_activity_page(&a->activity, w, show, cursor, limit, &bad);
        if (code != 200) {
            /* A query field, named as the router names them. The error keeps the pointer, not a copy: a
             * string that outlives the call (never a buffer on this stack). */
            const char *at = "?query";
            if (bad && strcmp(bad, "show") == 0) at = "?show";
            else if (bad && strcmp(bad, "cursor") == 0) at = "?cursor";
            else if (bad && strcmp(bad, "limit") == 0) at = "?limit";
            gz_api_err_set(err, "bad_value", at, NULL);
        }
        return code;
    }
    case GZ_API_C_ACTIVITY_ONE:
        if (c->path_id && gzp_activity_one(&a->activity, w, c->path_id)) return 200;
        gz_api_err_set(err, "not_found", NULL, NULL);
        return 404;
    case GZ_API_C_LEAVE_PROGRESS:
        if (gzp_api_exit_progress_json(a, w, c->path_id) == 200) return 200;
        gz_api_err_set(err, "no_such_factory", NULL, NULL);
        return 404;
    case GZ_API_C_FACTORY:
    case GZ_API_C_FACTORY_DATES: {
        gzp_fac_ctx_t x;
        gzp_api_fac_ctx(a, &x);
        if (c->id == GZ_API_C_FACTORY ? gzp_facs_one(&a->facs, &x, w, c->path_id)
                                      : gzp_facs_dates(&a->facs, &x, w, c->path_id))
            return 200;
        gz_api_err_set(err, "not_found", NULL, NULL);
        return 404;
    }
    case GZ_API_C_WALLET:
        return gzp_api_wallet_json(a, w);
    case GZ_API_C_LOCK: {
        const char *cf = jstr(c->body, "confirm");
        if (!cf || strcmp(cf, "lock_wallet") != 0) {
            gz_api_err_set(err, "confirm_mismatch", "/confirm", "{\"expected\":\"lock_wallet\"}");
            return 409;
        }
        /* local-api.md 4.10 IL-5 and IL-7: freeze, check, then drop (in this
         * turn of the loop, gzp_il_turn), wait, or refuse */
        return gzp_il_manual_lock(a, err, w, effect);
    }
    case GZ_API_C_WALLET_ADDRESS:
        return gzp_api_wallet_address(a, w, err);
    case GZ_API_C_WALLET_REFRESH:
        return gzp_api_wallet_refresh(a, w, err);
    case GZ_API_C_SIGNING_GET:
        signing_get(a, w);
        return 200;
    default: {
        /* Conditions, discovery, joining, readying, hosting, pause and the
         * signing setting: the core's lobby and API engine (api_calls.c). */
        int st;
        if (!unlocked) {
            gz_api_err_set(err, "locked", NULL, NULL);
            return 409;
        }
        st = gzp_api_lobby_call(a, c, w, err);
        return st >= 0 ? st : not_yet(err, "core-view");
    }
    }
}

/* One backend per process; its network is set when the server is made. */
static int export_file(void *be, const char *id,
                       void (*emit)(void *ctx, const uint8_t *data, size_t len, const char *name), void *ctx)
{
    (void)be;
    return gzpd_export_take(id, gzp_mono_ms(), emit, ctx);
}

static gz_api_backend gzp_backend = {
    "0.1.0", "signet", wallet_state, pp_op, pp_done, status, call, NULL, words_checks_left, pp_discard, export_file,
};

/* ---- held calls and the node's notices ---------------------------------------- */

/* How long a held call waits for its object to reach the view: 2 s; under
 * --test-hold-request, until a retry was told 409, or GZP_API_HELD_MS from
 * the core's result when none comes. */
static uint64_t view_wait_ms(const gzp_api_t *a, int i)
{
    return a->held[i].hold ? GZP_API_HELD_MS : 2000;
}

int gzp_api_send_command(gzp_api_t *a, const gz_api_call *c, uint16_t code, const uint8_t *args, size_t args_len,
                         gz_api_error *err)
{
    uint8_t *buf;
    uint8_t c2[2];
    size_t at = 0, cap = args_len + 1200, n;
    int i, slot = -1, rc;
    if (!a->node_running || !a->command) {
        gz_api_err_set(err, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
        return 503;
    }
    n = c->request_id ? strlen(c->request_id) : 0;
    if (!n || n > GZ_CMD_MAX_REQUEST_ID) {
        gz_api_err_set(err, "missing_field", "/request_id", NULL);
        return 400;
    }
    /* One held call per request id (review B of #55, L-1): a retry while the
     * first is held (or waits for its view) would otherwise take the first's
     * answer and leave its own held for good; it is told to try again, and
     * that try is answered from the replay table. */
    for (i = 0; i < GZP_API_HELD; i++)
        if (a->held[i].used && !strcmp(a->held[i].request_id, c->request_id)) {
#ifdef GZP_TEST_BUILD
            if (a->held[i].hold) {        /* --test-hold-request: the first's 2 s start now */
                a->held[i].hold = 0;
                a->held[i].waiting_since = gzp_mono_ms();
            }
#endif
            gz_api_err_set(err, "request_in_progress", NULL, "{\"request_id\":\"%s\"}", c->request_id);
            return 409;
        }
    for (i = 0; i < GZP_API_HELD; i++)
        if (!a->held[i].used) { slot = i; break; }
    if (slot < 0) {
        gz_api_err_set(err, "rate_limited", NULL, "{\"retry_after_s\":1}");
        return 429;
    }
    if (!(buf = malloc(cap))) abort();
    gz_put_u16(c2, code);
    rc = gz_rec_put(buf, cap, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)c->request_id, n) == GZ_OK &&
         (!c->method || gz_rec_put(buf, cap, &at, GZ_CMD_REC_METHOD, (const uint8_t *)c->method, strlen(c->method)) == GZ_OK) &&
         (!c->path || gz_rec_put(buf, cap, &at, GZ_CMD_REC_PATH, (const uint8_t *)c->path, strlen(c->path)) == GZ_OK) &&
         (!c->digest || gz_rec_put(buf, cap, &at, GZ_CMD_REC_DIGEST, c->digest, 32) == GZ_OK) &&
         gz_rec_put(buf, cap, &at, GZ_CMD_REC_COMMAND, c2, 2) == GZ_OK;
    if (rc && args_len) {
        memcpy(buf + at, args, args_len);
        at += args_len;
    }
    a->held[slot].used = 1;
    memcpy(a->held[slot].request_id, c->request_id, n + 1);
    a->held[slot].handle = c->handle;
    a->held[slot].call = c->id;
    a->held[slot].waiting = 0;
    a->held[slot].held_since = gzp_mono_ms();
    a->held[slot].step_seq = a->held[slot].step_corr = 0;
    (void)gzpc_take_command_step();
    a->held[slot].hold = 0;
#ifdef GZP_TEST_BUILD
    /* --test-hold-request: a retry must land while this call waits for its
     * view, whatever the machine's speed; its wait starts at that retry's 409. */
    if (a->opt && a->opt->test_hold_request && !a->test_hold_done && !strcmp(c->request_id, a->opt->test_hold_request))
        a->held[slot].hold = 1;
#endif
    a->held[slot].sending = 1;
    rc = rc && a->command(a->command_ctx, buf, at) == 0;
    a->held[slot].sending = 0;
    if (!rc) {
        a->held[slot].used = 0;
        a->held[slot].hold = 0;
        free(buf);
        gz_api_err_set(err, "node_stopped", NULL, "{\"reason\":\"rebuilding\"}");
        return 503;
    }
    {
        gzd_ref_t s = gzpc_take_command_step(); /* the step the command brought (B19) */
        a->held[slot].step_seq = s.seq;
        a->held[slot].step_corr = s.corr;
    }
    if (a->held[slot].hold) a->test_hold_done = 1;   /* sent: the hook is spent */
    free(buf);
    return GZ_API_HELD;
}

/* A held call's answer; its api.request entry is caused by the step its
 * command brought (spec/diagnostics.md B19). */
static void held_done(gzp_api_t *a, int i, int status, const char *body, const gz_api_error *err)
{
    gzd_ref_t s = {a->held[i].step_seq, a->held[i].step_corr};
    if (a->held[i].sending) s = gzpc_peek_command_step(); /* answered within its own delivery */
    gzpc_api_step(a->held[i].handle, s);
    gz_api_call_done(a->srv, a->held[i].handle, status, body, err);
}

/* A held call's 2xx answer: the object it acted on, as the view holds it now. */
static void finish_held(gzp_api_t *a, int i)
{
    gz_jw w;
    char *body;
    a->held[i].used = 0;
    a->held[i].waiting = 0;
    gz_jw_init(&w);
    a->answer_rid = a->held[i].request_id;
    gzp_api_answer(a, a->held[i].call, a->held[i].object[0] ? a->held[i].object : NULL, a->held[i].params, &w);
    a->answer_rid = NULL;
    body = malloc(w.len + 1);
    if (!body) abort();
    if (w.len) memcpy(body, w.buf, w.len);
    body[w.len] = 0;
    held_done(a, i, a->held[i].status, w.err ? "{}" : body, NULL);
    free(body);
    gz_jw_free(&w);
}

static int in_view(gzp_api_t *a, const char *id)
{
    return gzp_api_find(a, GZ_VIEW_LOBBY, id) || gzp_api_find(a, GZ_VIEW_HOST_LOBBY, id) ||
           gzp_api_find(a, GZ_VIEW_DISCOVERY, id);
}

static void command_result(gzp_api_t *a, const uint8_t *bytes, size_t len)
{
    gz_bytes_t all = {bytes, len}, f;
    static char code[64];   /* the error code, kept until the next result (the answer may be written later) */
    char rid[GZ_CMD_MAX_REQUEST_ID + 1];
    int i, st;
    gz_api_error e;
    if (gz_rec_find(all, GZ_RESULT_REC_REQUEST_ID, &f) != 1 || f.len < 1 || f.len > GZ_CMD_MAX_REQUEST_ID) return;
    memcpy(rid, f.data, f.len);
    rid[f.len] = 0;
    if (gz_rec_find(all, GZ_RESULT_REC_STATUS, &f) != 1 || f.len != 2) return;
    st = gz_get_u16(f.data);
    for (i = 0; i < GZP_API_HELD; i++) {
        if (!a->held[i].used || a->held[i].waiting || strcmp(a->held[i].request_id, rid) != 0) continue;
        a->held[i].used = 0;
        {
            /* The object acted on (result field 6) and the core's params
             * (field 8): the answer is the object as the view now holds it
             * (7.4: also for a replay). */
            char object[GZ_LOCAL_ID_MAX + 1], params[700];
            object[0] = params[0] = 0;
            if (gz_rec_find(all, GZ_RESULT_REC_OBJECT, &f) == 1 && f.len <= GZ_LOCAL_ID_MAX) {
                memcpy(object, f.data, f.len);
                object[f.len] = 0;
            }
            if (gz_rec_find(all, GZ_RESULT_REC_PARAMS, &f) == 1 && f.len < sizeof params) {
                memcpy(params, f.data, f.len);
                params[f.len] = 0;
            }
            if (st >= 200 && st < 300) {
                a->held[i].used = 1;
                a->held[i].status = st;
                memcpy(a->held[i].object, object, sizeof object);
                snprintf(a->held[i].params, sizeof a->held[i].params, "%s", params);
                if (object[0] && !in_view(a, object)) {   /* its view comes next, in the same batch */
                    a->held[i].waiting = 1;
                    a->held[i].waiting_since = gzp_mono_ms();
                } else {
                    finish_held(a, i);
                }
            } else {
                memset(&e, 0, sizeof e);
                code[0] = 0;
                if (gz_rec_find(all, GZ_RESULT_REC_ERROR, &f) == 1 && f.len < sizeof code) {
                    memcpy(code, f.data, f.len);
                    code[f.len] = 0;
                }
                /* The core's missing_field is a new request that wanted the
                 * passphrase and came without it (field 28, api_calls.c). */
                gz_api_err_set(&e, code[0] ? code : "internal", strcmp(code, "missing_field") ? NULL : "/passphrase", "%s",
                               params[0] == '{' ? params : "{}");
                e.code = code[0] ? code : "internal";
                held_done(a, i, st, NULL, &e);
            }
        }
        return;
    }
}

void gzp_api_notify(void *ctx, uint32_t code, const uint8_t *bytes, size_t len)
{
    gzp_api_t *a = ctx;
    char id[GZP_VIEW_ID_MAX + 1];
    if ((code >> 16) == 1) {
        uint32_t kind = code & 0xffffu;
        a->views_received[kind < 7 ? kind : 7]++;
        if (gzp_view_apply(&a->view, kind, bytes, len, id) && a->srv && a->node_running) {
            gz_api_notify(a->srv, gzp_view_topic(kind), kind == GZ_VIEW_STATUS ? NULL : id);
            for (int i = 0; i < GZP_API_HELD; i++)
                if (a->held[i].used && a->held[i].waiting && !strcmp(a->held[i].object, id)) finish_held(a, i);
        }
    } else if (code == GZ_NOTIFY_COMMAND_RESULT) {
        if (a->srv) command_result(a, bytes, len);
    }
    /* Log notices and the lobby's own notes are shown by the test build's
     * output lines only (executor.c); the release program prints none (N1). */
}

void gzp_api_node_starting(gzp_api_t *a)
{
    int i;
    a->node_running = 0;
    gzp_view_clear(&a->view);
    for (i = 0; i < GZP_API_HELD; i++) a->held[i].used = 0;
    a->stopped_reason = NULL;
    if (a->srv) gz_api_server_node_stopped(a->srv, "rebuilding");
}

void gzp_api_node_stopped(gzp_api_t *a, const char *reason)
{
    int i;
    a->node_running = 0;
    gzp_view_clear(&a->view);
    for (i = 0; i < GZP_API_HELD; i++) a->held[i].used = 0;
    a->stopped_reason = reason;
    if (a->srv) gz_api_server_node_stopped(a->srv, reason);
}

int gzp_api_lock_pending(const gzp_api_t *a)
{
    return a->lock_pending;
}

int gzp_api_unlocked(gzp_api_t *a)
{
    if (a->unlock.state(a->unlock.ctx) != GZP_WALLET_UNLOCKED) return 0;
    a->lock_pending = 0;
    return 1;
}

void gzp_api_node_started(gzp_api_t *a)
{
    a->node_running = 1;
    if (a->srv) gz_api_notify(a->srv, "reset", NULL);
}

/* ---- the server ------------------------------------------------------------------ */

static void api_response(void *ctx, const gz_api_response_info *r)
{
    (void)ctx;
    gzpc_api_response(r);
}

static void server_log(void *ctx, const char *line)
{
    (void)ctx;
    gzp_log("api %s", line);
}

static void first_run_file(void *ctx, const char *path)
{
    (void)ctx;
    gzp_log("first-run open file://%s", path);   /* the path only: the token is inside the owner-only file (4.3) */
}

int gzp_api_open(gzp_api_t *a, const gzp_options_t *opt, gzp_datadir_t *dir, const char *network, gzp_chain_t *chain)
{
    gz_api_config cfg;
    const char *why = NULL;
    memset(a, 0, sizeof *a);
    a->opt = opt;
    a->chain = chain;
    a->network = network;
    a->data_dir = dir->dir;
    gzp_unlock_impl(&a->unlock, dir);
    a->setup_done = a->unlock.state(a->unlock.ctx) != GZP_WALLET_NONE;
    if (opt->no_interface) {
        gzp_log("interface off");
        return 0;
    }
    memset(&cfg, 0, sizeof cfg);
    cfg.data_dir = dir->dir;
    cfg.port = opt->interface_port ? opt->interface_port : strcmp(network, "testnet4") == 0 ? 39736 : 39735;
    gzp_backend.network = network;
    cfg.backend = &gzp_backend;
    cfg.backend_attempts = 1;   /* the wallet keeps attempts.gza (storage 12.3): one writer */
    cfg.backend_ctx = a;
    cfg.log = server_log;
    cfg.on_response = api_response; /* api.request (spec/diagnostics.md B19) */
    cfg.on_first_run_file = first_run_file;
#ifdef GZP_TEST_BUILD
    /* gazpacho-test only: a short idle sign-out for the Slice 1 rehearsal (tools/slice1-run.py
     * --idle-ms). The release build keeps the server's 15 minutes (local-api.md 4.7). */
    if (opt->test_idle_ms) cfg.limits.idle_sign_out_ms = opt->test_idle_ms;
#endif
    a->srv = gz_api_server_new(&cfg, &why);
    if (!a->srv) {
        /* The port is taken, or loopback refused: the interface is off, the
         * program goes on, and never picks another port (3.1). */
        gzp_log("interface refused port=%u why=%s", (unsigned)cfg.port, why ? why : "-");
        return 0;
    }
    gzp_log("interface listening http://127.0.0.1:%u/", (unsigned)gz_api_server_port(a->srv));
    return 0;
}

void gzp_api_close(gzp_api_t *a)
{
#ifdef GZP_TEST_BUILD
    /* Every view the core sent this process, by kind: tests read it to know
     * when the core emits lobby views (tests/web/check_p6a_fixme.py). */
    {
        unsigned long long n[3] = {0, 0, 0};
        uint32_t k;
        for (k = 0; k < 8; k++) {
            n[gzp_view_lobby_class(k)] += a->views_received[k];
            if (gzp_view_lobby_class(k)) n[0] += a->views_received[k];
        }
        gzp_log("views received lobby=%llu host_lobby=%llu all=%llu", n[1], n[2], n[0]);
    }
#endif
    if (a->srv) {
        gz_api_server_stop_listening(a->srv);
        gz_api_server_free(a->srv);
        a->srv = NULL;
    }
    gzp_view_clear(&a->view);
    gzp_activity_clear(&a->activity);
    gzp_facs_clear(&a->facs);
}

void gzp_api_activity_reset(gzp_api_t *a) { gzp_activity_clear(&a->activity); }

/* ---- the factories and the words check, as the journal holds them (factories.h) ---------------------------- */

static const char *fac_lobby_id(void *ctx, const uint8_t scope[32])
{
    gzp_api_t *a = ctx;
    return a->node && *a->node && a->node_running ? gz_node_lobby_id(*a->node, scope) : NULL;
}

static int64_t fac_reserve(void *ctx, const uint8_t scope[32]) { return gzp_api_lobby_reserve(ctx, scope); }

#ifdef GZ_SOLO_TEST_BUILD
static uint8_t fac_form(void *ctx, const uint8_t scope[32], const uint8_t txid[32])
{
    gzp_api_t *a = ctx;
    return a->node && *a->node && a->node_running ? gz_node_factory_form(*a->node, scope, txid) : 0;
}
#endif

static void fac_ctx(gzp_api_t *a, gzp_fac_ctx_t *x)
{
    memset(x, 0, sizeof *x);
    x->node = a->node && a->node_running ? *a->node : NULL;
    x->lobby_id = fac_lobby_id;
    x->lobby_ctx = a;
    x->reserve = fac_reserve;
#ifdef GZ_SOLO_TEST_BUILD
    x->form = fac_form;
#endif
    x->tip = a->chain && a->chain->have_tip ? a->chain->tip.height : 0;
    x->now_s = (int64_t)(gzp_wall_ms() / 1000);
    x->planning_feerate = gzp_api_planning_feerate(a);
}

/* WHEN A FACTORY STOPS BEING WATCHED is the node's word (factories.h): before anything reads the list, the
 * duties the node holds now are handed to it (gz_node_duties: the breaches its channels answer, the claims
 * owed, the exits under way, the channels the exit core's gz_xd_duty holds a duty on), and with them the
 * factories for which gz_xd_duty has ended the duty of every channel. A factory whose watch changed by it gets
 * its event (10.2). With no node running there is none to ask, and what it last said stands. */
static void fac_duties(gzp_api_t *a)
{
    gz_node_duty_t d[GZ_NODE_DUTIES_MAX];
    uint8_t sc[GZ_NODE_DUTIES_MAX][32], en[GZ_NODE_DUTIES_MAX][32];
    int changed[4 * GZP_FAC_DUTIES_MAX], unknown = 0;
    const size_t cap = sizeof changed / sizeof changed[0];
    uint32_t n, n_sc = 0, n_en = 0;
    size_t nc;
    if (!a->node || !*a->node || !a->node_running) return;
    n = gz_node_duties(*a->node, d, GZ_NODE_DUTIES_MAX, &unknown);
    for (uint32_t i = 0; i < n; i++) {
        if (d[i].why) memcpy(sc[n_sc++], d[i].scope, 32);
        else if (d[i].ended) memcpy(en[n_en++], d[i].scope, 32);
    }
    nc = gzp_facs_duties(&a->facs, (const uint8_t (*)[32])sc, n_sc, unknown, changed, cap);
    nc += gzp_facs_chan_ended(&a->facs, (const uint8_t (*)[32])en, n_en, changed + nc, cap - nc);
    if (nc && a->srv) {
        gzp_fac_ctx_t x;
        char id[GZ_LOCAL_ID_MAX + 8];
        fac_ctx(a, &x);
        for (size_t i = 0; i < nc && i < cap; i++) {
            gzp_fac_id(&x, &a->facs.f[changed[i]], id, sizeof id);
            gz_api_notify(a->srv, "factory", id);
        }
    }
}

void gzp_api_fac_ctx(gzp_api_t *a, gzp_fac_ctx_t *x)
{
    fac_duties(a);                 /* every reader of the list comes through here */
    fac_ctx(a, x);
}

/* 11.2's watching facts from the factories (factories.h): only an unlocked wallet's, since a locked one is
 * judged from the bundle (4.7). */
void gzp_api_watching_facts(gzp_api_t *a, int wallet, gz_api_status_facts *f)
{
    /* one with no place in the bundle: the others are watched, it is paid only once unlocked (bunset.h) */
    if (wallet != GZ_API_WALLET_UNLOCKED && a->lw_left_out)
        f->locked_flags |= GZ_API_LF_SOMETHING_TO_TAKE_OUT | GZ_API_LF_BEFORE_LEAVE_BY;
    if (wallet != GZ_API_WALLET_UNLOCKED) return;
    fac_duties(a);
    gzp_facs_status(&a->facs, f);
}

/* GET /api/v1/factories (16.1): the query's cursor, limit and show, as the router let them through. */
int gzp_api_factories_call(gzp_api_t *a, const gz_api_call *c, gz_jw *w, gz_api_error *err)
{
    /* 16.1: every factory this wallet is in or hosts, from the journal's records and the funding engine's
     * memory (factories.h); nothing is kept that could drift from them */
    const char *cursor = NULL, *bad = NULL, *show = NULL;
    int64_t limit = 0;
    gzp_fac_ctx_t x;
    int code;
    for (int i = 0; i < c->nquery; i++) {
        const char *k = c->query_name[i], *v = c->query_value[i] ? c->query_value[i] : "";
        if (strcmp(k, "cursor") == 0) cursor = v;
        else if (strcmp(k, "show") == 0) show = v;
        else if (strcmp(k, "limit") == 0) {
            char *end = NULL;
            long long n = strtoll(v, &end, 10);
            limit = (!*v || !end || *end || n < 1) ? -1 : n;
        }
    }
    gzp_api_fac_ctx(a, &x);
    code = gzp_facs_page(&a->facs, &x, w, cursor, limit, show, &bad);
    if (code != 200) {
        gz_api_err_set(err, bad && !strcmp(bad, "cursor") ? "cursor_expired" : "bad_value",
                       bad && !strcmp(bad, "cursor") ? "?cursor" : bad && !strcmp(bad, "show") ? "?show" : "?limit",
                       NULL);
    }
    return code;
}

void gzp_api_journal_reset(gzp_api_t *a)
{
    gzp_facs_clear(&a->facs);
    a->words_checked_at = 0;
}

void gzp_api_journal_record(gzp_api_t *a, const gz_record_t *r, int live)
{
    int i;
    if (r->type == GZ_RECORD_WORDS_CHECKED) {
        gz_bytes_t v;
        if (gz_rec_find(r->bytes, 2, &v) == 1 && v.len == 8 && gz_get_u64(v.data)) {
            a->words_checked_at = gz_get_u64(v.data);
            if (live && a->srv) gz_api_notify(a->srv, "settings", NULL);   /* backup times (10.2) */
        }
        return;
    }
    if ((i = gzp_facs_note(&a->facs, r)) >= 0 && live && a->srv) {
        gzp_fac_ctx_t x;
        char id[GZ_LOCAL_ID_MAX + 8];
        gzp_api_fac_ctx(a, &x);
        gzp_fac_id(&x, &a->facs.f[i], id, sizeof id);
        gz_api_notify(a->srv, "factory", id);
    }
}

/* At each new tip: the watched factories only, and at most GZP_FAC_WATCHED_MAX of them, the most urgent
 * (factories.h). A past factory's row no longer moves with the chain, so the pass does not grow with the
 * wallet's history (both reviews of #426). */
void gzp_api_factories_tip(gzp_api_t *a)
{
    gzp_fac_ctx_t x;
    gzp_fac_cut_t cut;
    char id[GZ_LOCAL_ID_MAX + 8];
    if (!a->srv) return;
    gzp_api_fac_ctx(a, &x);
    gzp_facs_cut(&a->facs, &cut);
    for (size_t i = 0; i < a->facs.watched; i++) {
        gzp_fac_t *f = &a->facs.f[a->facs.wl[i]];
        uint64_t sig;
        if (!gzp_fac_listed(f, &cut)) continue;
        /* what a screen shows of it that the chain moves: its state, confirmations and the tip */
        sig = gzp_fac_chain_sig(&x, f);
        if (sig == f->shown_sig) continue;
        f->shown_sig = sig;
        gzp_fac_id(&x, f, id, sizeof id);
        gz_api_notify(a->srv, "factory", id);
    }
}

void gzp_api_activity_record(gzp_api_t *a, const gz_record_t *r, int live)
{
    if (gzp_activity_note(&a->activity, r) == 1 && live && a->srv) gz_api_notify(a->srv, "activity", NULL);
}

size_t gzp_api_max_fds(const gzp_api_t *a)
{
    return a->srv ? gz_api_server_max_fds(a->srv) : 0;
}

size_t gzp_api_pollfds(gzp_api_t *a, struct pollfd *fds, size_t cap, int *timeout_ms)
{
    size_t n;
    uint64_t now = gzp_mono_ms();
    *timeout_ms = -1;
    if (!a->srv) return 0;
    n = gz_api_server_pollfds(a->srv, fds, cap, timeout_ms);
    /* The loop wakes when a waiting answer's 2 s are up (gzp_api_dispatch). */
    for (int i = 0; i < GZP_API_HELD; i++)
        if (a->held[i].used) {
            uint64_t due = a->held[i].waiting ? a->held[i].waiting_since + view_wait_ms(a, i) : a->held[i].held_since + GZP_API_HELD_MS;
            int t = due > now ? (int)(due - now) : 0;
            if (*timeout_ms < 0 || t < *timeout_ms) *timeout_ms = t;
        }
    return n;
}

void gzp_api_dispatch(gzp_api_t *a, const struct pollfd *fds, size_t n)
{
    /* A held answer whose object has not reached the view in 2 s: never a
     * 2xx without it (that silent answer sent the page to a lobby named
     * "undefined"), but 503 view_pending with the request id. The action was
     * taken; a retry with that id is answered from the replay table, with the
     * object as the view then holds it (local-api.md 7.4). */
    /* Any held call the core has not answered in GZP_API_HELD_MS: 503 node_busy
     * with its request id (the core may still act on it: a retry with that id
     * is the replay), so that no lost answer keeps its place for good and the
     * table never fills to 429 (review B of #55, L-1). */
    for (int i = 0; a->srv && i < GZP_API_HELD; i++)
        if (a->held[i].used && !a->held[i].waiting && gzp_mono_ms() - a->held[i].held_since >= GZP_API_HELD_MS) {
            gz_api_error e;
            memset(&e, 0, sizeof e);
            gz_api_err_set(&e, "node_busy", NULL, "{\"request_id\":\"%s\"}", a->held[i].request_id);
            e.code = "node_busy";
            a->held[i].used = 0;
            held_done(a, i, 503, NULL, &e);
        }
    for (int i = 0; a->srv && i < GZP_API_HELD; i++)
        if (a->held[i].used && a->held[i].waiting && gzp_mono_ms() - a->held[i].waiting_since >= view_wait_ms(a, i)) {
            gz_api_error e;
            memset(&e, 0, sizeof e);
            gz_api_err_set(&e, "view_pending", NULL, "{\"request_id\":\"%s\"}", a->held[i].request_id);
            e.code = "view_pending";
            a->held[i].used = 0;
            a->held[i].waiting = 0;
            held_done(a, i, 503, NULL, &e);
        }
    gzp_api_chain_turn(a);   /* the sources' status changed: told on "chain" and "status" */
    if (a->srv && gz_api_server_dispatch(a->srv, fds, n) != 0) {
        gzp_log("interface failed: closed");
        gz_api_server_free(a->srv);
        a->srv = NULL;
    }
}
