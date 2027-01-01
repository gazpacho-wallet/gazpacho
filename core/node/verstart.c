/* The builder version at a start (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9; row 22). SAFE lane.
 *
 * A member saves, in the batch that makes a factory live, which of the trees it is (`tree_profile`: a profile and a
 * builder version). The signed proposal it holds says the same thing by its own records. Each start compares the two,
 * for every factory something can still be done with, before a record is acted on and before anything is written, sent
 * or signed: from the journal alone, never from an engine's memory (the signing engine keeps no round of an older key
 * epoch, and none past its table; the record of such a factory stands all the same).
 *
 *   - the two agree: the factory loads;
 *   - they do not, and this software can read both: the factory is locked down to its exit (gz_vs_locked). Its channel is
 *     frozen and it is not closed together with the host, so nothing new is signed in it; its penalties, its watch, the
 *     leave-alone and the payout at its end date run as ever, from transactions already signed. Every other factory of
 *     the wallet works as before. The person is told (view.h GZ_ATT_FACTORY_EXIT_ONLY). Nothing of it is saved: each
 *     start finds the same again from the same records;
 *   - either says a tree newer than this software: the whole start is refused (GZ_ERR_VERSION) and nothing is written,
 *     because this software cannot read what it would have to exit.
 *
 * Which of the last two a finding leads to is decided in vs_refuses, and nowhere else (D-switch2-2, [CRITICAL]: the
 * owner's answer is open; this is its option (d)). */
#include "internal.h"
#include "chanterms.h"
#include "gazpacho/exit_engine.h"
#include <string.h>

/* Fields read here, each as its own engine writes it. */
enum {
    FS_SCOPE = 2, FS_TXID = 4, FS_STATE = 6, FS_VOUT = 14, FS_TREE = 40,          /* funding_status */
    TP_SCOPE = 2, TP_FUNDING = 4, TP_PROFILE = 6, TP_VERSION = 10,                /* tree_profile */
    RP_ROUND = 2, RP_MESSAGE = 4,                                                 /* round_proposal */
    EX_ROUND = 2, EX_FUNDING = 6, EX_TREE = 10,                                   /* exposure */
    RE_ROUND = 2, RE_OUTCOME = 4,                                                 /* round_ended */
    XP_SCOPE = 0, XP_FUNDING = 4                                                  /* exit_plan, exit_ended */
};

/* What a start found for one factory. */
enum { VS_OK = 0, VS_OLD_WRITER, VS_MISMATCH, VS_NO_RECORDS, VS_NO_PLAN, VS_NEWER };

/* D-switch2-2's answer, the one place: 1 when this finding refuses the whole start, 0 when the factory alone is locked
 * down to its exit. Option (d), built: only what this software cannot read. Option (a): `finding >= VS_MISMATCH &&
 * finding != VS_NO_PLAN`. Option (b): `finding == VS_NEWER || (finding == VS_MISMATCH && form == GZ_TREE_FORM_SOLO)`. */
static int vs_refuses(int finding, uint8_t form)
{
    (void)form;
    return finding == VS_NEWER;                                                         /* RULE-NODE:VS_CHOICE */
}

static int vs_locks(int finding)
{
    return finding == VS_MISMATCH || finding == VS_NO_RECORDS;                          /* RULE-NODE:VS_LOCKS */
}

/* gz_tree_builder_version_check, and in the node's solo test library alone the solo tree's version 3 beside it
 * (chanterms.h GZ_CT_SOLO): the software that loads a solo tree has that number as its own maximum. */
static gz_tree_version_t vs_check(uint32_t saved, uint32_t records)
{
    gz_tree_version_t v = gz_tree_builder_version_check(saved, records);
    if (GZ_CT_SOLO && v == GZ_TREE_V_NEWER && saved <= 3u && records <= 3u)
        v = saved == records ? GZ_TREE_V_OK : GZ_TREE_V_MISMATCH;
    return v;
}

static int vs_field(gz_bytes_t r, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(r, type, v) == 1 && v->len == len;
}

/* ---- the table ------------------------------------------------------------------------ */

static vs_ent_t *vs_find(gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        vs_ent_t *e = &c->vs.ent[i];
        if (e->used && memcmp(e->scope, scope, 32) == 0 && memcmp(e->txid, txid, 32) == 0) return e;   /* RULE-NODE:VS_BY_FUNDING */
    }
    return NULL;
}

/* The entry of a factory, made if there is none. With no place free the oldest one that never went live is let go: no
 * tree_profile is due for it yet. NULL, and counted, when every place holds a live one. */
static vs_ent_t *vs_take(gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    vs_ent_t *e = vs_find(c, scope, txid), *old = NULL;
    if (e) return e;
    for (size_t i = 0; i < GZ_VS_MAX && !e; i++) {
        vs_ent_t *x = &c->vs.ent[i];
        if (!x->used) e = x;
        else if (!x->live && (!old || x->seq < old->seq)) old = x;                      /* RULE-NODE:VS_KEEPS_LIVE */
    }
    if (!e) e = old;
    if (!e) {
        c->vs.lost++;
        return NULL;
    }
    memset(e, 0, sizeof *e);
    e->used = 1;
    e->seq = ++c->vs.seq;
    memcpy(e->scope, scope, 32);
    memcpy(e->txid, txid, 32);
    return e;
}

/* A round whose tree this software cannot read, until its round or its funding is over. */
static void vs_newer_add(gz_node_t *c, const uint8_t round[32], const uint8_t scope[32], const uint8_t txid[32], uint32_t version)
{
    for (size_t i = 0; i < GZ_VS_NEWER; i++)
        if (!c->vs.newer[i].used) {
            c->vs.newer[i].used = 1;
            c->vs.newer[i].version = version;
            memcpy(c->vs.newer[i].round, round, 32);
            memcpy(c->vs.newer[i].scope, scope, 32);
            memcpy(c->vs.newer[i].txid, txid, 32);
            return;
        }
    c->vs.newer_more = version ? version : 1u;   /* more than are told apart: none of them can be shown to be over */   /* RULE-NODE:VS_NEWER_FULL */
}

/* Any of the three that is not NULL must be the round's. */
static void vs_newer_drop(gz_node_t *c, const uint8_t *round, const uint8_t *scope, const uint8_t *txid)
{
    for (size_t i = 0; i < GZ_VS_NEWER; i++)
        if (c->vs.newer[i].used && (!round || memcmp(c->vs.newer[i].round, round, 32) == 0) &&
            (!scope || memcmp(c->vs.newer[i].scope, scope, 32) == 0) && (!txid || memcmp(c->vs.newer[i].txid, txid, 32) == 0))
            c->vs.newer[i].used = 0;
}

/* ---- the walks -------------------------------------------------------------------------- */

/* Funding and exit records, in both walks: in the first they make and end the entries; in the second they end what the
 * second walk itself notes. A record that is not as its engine writes it is passed over: the load refuses it. */
static void vs_factory_rec(gz_node_t *c, const gz_record_t *rec, int first)
{
    gz_bytes_t sc, op, v, w;
    vs_ent_t *e;
    gz_bytes_t b = rec->bytes;
    if (rec->type == GZ_FUND_REC_STATUS) {
        if (!vs_field(b, FS_SCOPE, 32, &sc) || !vs_field(b, FS_TXID, 32, &op) || !vs_field(b, FS_STATE, 1, &v)) return;
        switch (v.data[0]) {
        case GZ_FUND_ST_DEAD: case GZ_FUND_ST_FAILED: case GZ_FUND_ST_DROPPED: case GZ_FUND_ST_NOT_LIVE:
            vs_newer_drop(c, NULL, sc.data, op.data);                                   /* RULE-NODE:VS_NEWER_DEAD */
            if (first && (e = vs_find(c, sc.data, op.data)) != NULL) e->used = 0;       /* RULE-NODE:VS_DEAD_NOT_COMPARED */
            return;
        case GZ_FUND_ST_ACKED: case GZ_FUND_ST_ABANDONED: case GZ_FUND_ST_LIVE: case GZ_FUND_ST_LIVE_LATE:
            if (!first || c->cfg.host || (e = vs_take(c, sc.data, op.data)) == NULL) return;
            if (v.data[0] == GZ_FUND_ST_LIVE || v.data[0] == GZ_FUND_ST_LIVE_LATE) e->live = 1;
            if (vs_field(b, FS_TREE, 32, &w)) {
                memcpy(e->tree, w.data, 32);
                e->has_tree = 1;
            }
            return;
        default: return;
        }
    }
    if (rec->type == GZ_FUND_REC_PROFILE && first && !c->cfg.host) {
        gz_bytes_t p;
        if (!vs_field(b, TP_SCOPE, 32, &sc) || !vs_field(b, TP_FUNDING, 36, &op) || !vs_field(b, TP_PROFILE, 1, &p) ||
            !vs_field(b, TP_VERSION, 4, &v) || (e = vs_take(c, sc.data, op.data)) == NULL)
            return;
        e->live = 1;
        e->has_profile = 1;
        e->profile = p.data[0];
        e->version = gz_get_u32(v.data);
        return;
    }
    if (rec->type == GZ_XE_REC_PLAN && first && !c->cfg.host) {
        if (vs_field(b, XP_SCOPE, 32, &sc) && vs_field(b, XP_FUNDING, 36, &op) && (e = vs_take(c, sc.data, op.data)) != NULL)
            e->plan = 1;
        return;
    }
    if (rec->type == GZ_XE_REC_ENDED && vs_field(b, XP_SCOPE, 32, &sc)) {
        vs_newer_drop(c, NULL, sc.data, NULL);                                          /* RULE-NODE:VS_NEWER_EXITED */
        for (size_t i = 0; first && i < GZ_VS_MAX; i++)
            if (c->vs.ent[i].used && memcmp(c->vs.ent[i].scope, sc.data, 32) == 0) c->vs.ent[i].used = 0;   /* RULE-NODE:VS_ENDED_NOT_COMPARED */
    }
}

/* A saved proposal: the tree it names, kept for its factory. The proposal of the round the member acked, told by the
 * tree digest its exposure and its first funding_status both name; until that round is seen, the newest on the funding. */
static void vs_proposal(gz_node_t *c, gz_bytes_t b)
{
    gz_bytes_t id, m;
    const gz_tree_proposal_t *p = &c->fd_prop.p;
    const uint8_t *scope = NULL, *recs = NULL;
    uint16_t kind = 0;
    size_t n = 0;
    uint8_t form;
    uint32_t version;
    vs_ent_t *e;
    if (!vs_field(b, RP_ROUND, 32, &id) || gz_rec_find(b, RP_MESSAGE, &m) != 1 ||
        gz_rmsg_open(m.data, m.len, &kind, &scope, &recs, &n) != GZ_RMSG_OK ||
        gz_rmsg_propose_decode(recs, n, &c->fd_prop) != GZ_RMSG_OK)
        return;
    if (p->purpose == GZ_SIGN_PURPOSE_CLOSE) return;              /* it shares its factory's funding, and builds no tree */   /* RULE-NODE:VS_NOT_A_CLOSE */
    /* records that name no tree this software knows are a later software's (terms.md 4.2b: none was ever written) */
    if (!gz_tree_saved_form(p, p->has_distribution ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM, &form, &version) ||
        vs_check(version, version) == GZ_TREE_V_NEWER) {                                /* RULE-NODE:VS_NEWER_RECORDS */
        vs_newer_add(c, id.data, scope, p->funding_txid, version);
        return;
    }
    if (c->cfg.host || (e = vs_find(c, scope, p->funding_txid)) == NULL || e->acked) return;   /* RULE-NODE:VS_ACKED_ROUND */
    e->form = form;
    e->records = version;
    memcpy(e->round, id.data, 32);
}

static void vs_round_rec(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t b = rec->bytes, id, v, t;
    if (rec->type == GZ_SIGN_REC_ROUND_PROPOSAL) {
        vs_proposal(c, b);
    } else if (rec->type == GZ_SIGN_REC_EXPOSURE) {
        if (!vs_field(b, EX_ROUND, 32, &id) || !vs_field(b, EX_TREE, 32, &t)) return;
        for (size_t i = 0; i < GZ_VS_MAX; i++) {
            vs_ent_t *e = &c->vs.ent[i];
            if (e->used && e->form && e->has_tree && memcmp(e->round, id.data, 32) == 0 && memcmp(e->tree, t.data, 32) == 0)
                e->acked = 1;
        }
    } else if (rec->type == GZ_SIGN_REC_ROUND_ENDED) {
        if (!vs_field(b, RE_ROUND, 32, &id) || !vs_field(b, RE_OUTCOME, 1, &v)) return;
        if (v.data[0] != GZ_SIGN_END_ABANDONED && v.data[0] != GZ_SIGN_END_LIVE)    /* RULE-NODE:VS_NEWER_ROUND_OVER */
            vs_newer_drop(c, id.data, NULL, NULL);
    }
}

/* ---- the judgement ----------------------------------------------------------------------- */

static int vs_judge(const vs_ent_t *e)
{
    uint8_t want;
    if (e->has_profile && vs_check(e->version, e->version) == GZ_TREE_V_NEWER) return VS_NEWER;   /* RULE-NODE:VS_NEWER_SAVED */
    if (!e->live) return VS_OK;                                   /* its tree_profile is not due yet */   /* RULE-NODE:VS_NOT_DUE */
    if (!e->form) return e->plan ? VS_NO_RECORDS : VS_NO_PLAN;                          /* RULE-NODE:VS_NO_RECORDS */
    if (!e->has_profile) return e->form == GZ_TREE_FORM_SOLO ? VS_MISMATCH : VS_OK;     /* RULE-NODE:VS_SOLO_HAS_ONE */
    want = e->form == GZ_TREE_FORM_INTERIM ? GZ_PROFILE_INTERIM : GZ_PROFILE_DESIGN2;
    if (e->profile != want) return VS_MISMATCH;                                         /* RULE-NODE:VS_PROFILE */
    /* every rule-1 factory saved before the writer said 2 (D-solocode-17, D-switch2-3) */
    if (e->form == GZ_TREE_FORM_D2_RULE1 && e->version == GZ_FUND_BUILDER_VERSION) return VS_OLD_WRITER;   /* RULE-NODE:VS_OLD_WRITER */
    return vs_check(e->version, e->records) == GZ_TREE_V_OK ? VS_OK : VS_MISMATCH;      /* RULE-NODE:VS_COMPARED */
}

static const char *vs_name(int finding)
{
    switch (finding) {
    case VS_OLD_WRITER: return "builder-version-old-writer";
    case VS_MISMATCH: return "builder-version-mismatch";
    case VS_NO_RECORDS: case VS_NO_PLAN: return "builder-version-no-records";
    case VS_NEWER: return "builder-version-newer";
    default: return NULL;
    }
}

gz_status_t gz_vs_scan(gz_node_t *c, const gz_storage_reader_t *storage)
{
    gz_stored_batch_t batch;
    memset(&c->vs, 0, sizeof c->vs);
    for (int first = 1; first >= 0; first--) {
        storage->rewind(storage->ctx);
        while (storage->next(storage->ctx, &batch))
            for (size_t i = 0; i < batch.n_records; i++) {
                vs_factory_rec(c, &batch.records[i], first);
                if (!first) vs_round_rec(c, &batch.records[i]);
            }
    }
    storage->rewind(storage->ctx);
    memset(&c->fd_prop, 0, sizeof c->fd_prop);   /* it pointed into the reader's records */
    for (size_t i = 0; i < GZ_VS_NEWER; i++)
        if (c->vs.newer[i].used && vs_refuses(VS_NEWER, GZ_TREE_FORM_NONE) && !c->vs.refused) {
            c->vs.refused = VS_NEWER;
            c->vs.refused_version = c->vs.newer[i].version;
            memcpy(c->vs.refused_scope, c->vs.newer[i].scope, 32);
        }
    if (c->vs.newer_more && !c->vs.refused) {
        c->vs.refused = VS_NEWER;
        c->vs.refused_version = c->vs.newer_more;
    }
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        vs_ent_t *e = &c->vs.ent[i];
        if (!e->used) continue;
        e->finding = (uint8_t)vs_judge(e);
        if (!c->vs.refused && vs_refuses(e->finding, e->form)) {
            c->vs.refused = e->finding;
            c->vs.refused_version = e->version;
            memcpy(c->vs.refused_scope, e->scope, 32);
        }
    }
    if (c->vs.refused) return GZ_ERR_VERSION;
    c->vs.done = 1;
    return GZ_OK;
}

const char *gz_node_version_factory(const gz_node_t *c, uint8_t scope[32], uint32_t *version)
{
    if (!c || !c->vs.refused) return NULL;
    if (scope) memcpy(scope, c->vs.refused_scope, 32);
    if (version) *version = c->vs.refused_version;
    return vs_name(c->vs.refused);
}

/* ---- what the findings do -------------------------------------------------------------------- */

int gz_vs_locked(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        const vs_ent_t *e = &c->vs.ent[i];
        if (e->used && vs_locks(e->finding) && memcmp(e->scope, scope, 32) == 0 && memcmp(e->txid, funding->txid, 32) == 0)   /* RULE-NODE:VS_LOCK_ONE */
            return 1;
    }
    return 0;
}

int gz_vs_acked(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, const gz_tree_proposal_t *p)
{
    uint8_t form;
    uint32_t version;
    vs_ent_t *e;
    if (!gz_tree_saved_form(p, p->has_distribution ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM, &form, &version)) return GZ_TREE_FORM_NONE;
    e = vs_take(c, scope, funding->txid);
    if (e && !e->live) {
        e->form = form;                                                                 /* RULE-NODE:VS_ACK_NOTED */
        e->records = version;
    }
    return form;
}

uint32_t gz_vs_version(void *ctx, const uint8_t scope[32], const gz_outpoint_t *funding, uint8_t profile)
{
    gz_node_t *c = ctx;
    const vs_ent_t *e = vs_find(c, scope, funding->txid);
    if (profile == GZ_PROFILE_INTERIM) return GZ_FUND_BUILDER_VERSION;                  /* RULE-NODE:VS_INTERIM_BYTES */
    if (!e || e->form == GZ_TREE_FORM_NONE || e->form == GZ_TREE_FORM_INTERIM) return 0;   /* never a number made up */   /* RULE-NODE:VS_NOT_MADE_UP */
    return e->records;
}

/* "<name> scope=<8 hex digits>", as the funding engine's lines name a factory. */
static gz_status_t vs_line(gz_node_t *c, gz_action_list_t *out, const char *name, const uint8_t *scope, const char *tail)
{
    static const char H[] = "0123456789abcdef";
    char t[120];
    size_t at = 0;
    for (const char *p = name; *p && at < 60; p++) t[at++] = *p;
    for (const char *p = " scope="; scope && *p; p++) t[at++] = *p;
    for (int i = 0; scope && i < 4; i++) { t[at++] = H[scope[i] >> 4]; t[at++] = H[scope[i] & 15]; }
    for (const char *p = tail; *p && at < sizeof t - 1; p++) t[at++] = *p;
    t[at] = 0;
    return np_log(c, out, t);
}

/* One factory a call (the start's bound, composite.c): its line, and the person's notice when it is locked down. */
gz_status_t gz_vs_resume(gz_node_t *c, gz_action_list_t *out, int *done)
{
    gz_status_t st;
    *done = 0;
    while (c->vs.said < GZ_VS_MAX) {
        const vs_ent_t *e = &c->vs.ent[c->vs.said++];
        const char *name;
        if (!e->used || (name = vs_name(e->finding)) == NULL) continue;
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = vs_line(c, out, name, e->scope, vs_locks(e->finding) ? " kept=exit_only" : e->finding == VS_OLD_WRITER ? " kept=loaded" : " kept=passed_over")) != GZ_OK) return st;
        if (vs_locks(e->finding) && (st = gz_view_attention_exit_only(c, e->scope, e->txid, out)) != GZ_OK) return st;   /* RULE-NODE:VS_TOLD */
        return gz_c_node_bracket_end(c, out);
    }
    if (c->vs.lost) {
        c->vs.lost = 0;
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = vs_line(c, out, "builder-version-not-compared", NULL, " why=no_room")) != GZ_OK) return st;
        return gz_c_node_bracket_end(c, out);
    }
    *done = 1;
    return GZ_OK;
}
