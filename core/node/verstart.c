/* The builder version at a start (spec/journal.md 9.4; docs/design-2026-12/SOLO-SWITCHES.md 9; row 22). SAFE lane.
 *
 * A member saves, in the batch that makes a factory live, which of the trees it is (`tree_profile`: a profile and a
 * builder version). The signed proposal it holds says the same thing by its own records. Each start compares the two,
 * for every factory something can still be done with, before a record is acted on and before anything is written, sent
 * or signed: from the journal alone, never from an engine's memory (the signing engine keeps no round of an older key
 * epoch, and none past its table; the record of such a factory stands all the same).
 *
 * THE OWNER'S RULE (2027-01-01, D-switch2-2 option (d)): nothing found here refuses a start. A factory whose records do
 * not agree, or are of software newer than this, is locked down to its exit (gz_vs_locked), and that factory alone:
 *
 *   - its channel is frozen (a member's) or not set up (a host's) and it is not closed together, so nothing new is
 *     signed in it; its penalties, its watch, the leave-alone and the start at its end date run as ever, from
 *     transactions already signed;
 *   - every other factory of the wallet works as before;
 *   - the person is told (view.h GZ_ATT_FACTORY_EXIT_ONLY).
 *
 * Nothing of it is saved: each start finds the same again from the same records. The one thing it cannot give is an
 * exit whose own saved records are of a newer form (a solo tree's plan in a release): those are passed over
 * (gz_vs_pass_exit), the journal keeps them for the software that reads them, and the line says so. */
#include "internal.h"
#include "chanterms.h"
#include "gazpacho/exit_engine.h"
#include <string.h>

/* Fields read here, each as its own engine writes it. */
enum {
    FS_SCOPE = 2, FS_TXID = 4, FS_STATE = 6, FS_TREE = 40,          /* funding_status */
    RP_ROUND = 2, RP_MESSAGE = 4,                                                 /* round_proposal */
    PR_PURPOSE = 6, PR_FUNDING = 12,                                              /* the proposal's own (round_msg.c) */
    EX_ROUND = 2, EX_FUNDING = 6, EX_TREE = 10,                                   /* exposure */
    XP_SCOPE = 0, XP_FUNDING = 4, XH_FUNDING = 2                                  /* exit_plan and every exit record; payouts_held */
};

/* What a start found for one factory. NEWER: its proposal or its exit's records are of a form this
 * software does not know. */
/* NO_EXIT: a record of its exit is damaged. */
/* NO_GUARD: a record of its funding's guard is. */
enum { VS_OK = 0, VS_OLD_WRITER, VS_MISMATCH, VS_NO_RECORDS, VS_NO_PLAN, VS_NEWER, VS_NO_EXIT, VS_NO_GUARD };

static int vs_locks(int finding)
{
    if (finding == VS_NO_EXIT || finding == VS_NO_GUARD) return 1;                      /* RULE-NODE:VS_LOCKS_NO_EXIT */
    return finding == VS_MISMATCH || finding == VS_NO_RECORDS || finding == VS_NEWER;   /* RULE-NODE:VS_LOCKS */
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

/* The entry of a factory, made if there is none. With no place free one that is over is let go, else the oldest that
 * never went live: no tree_profile is due for it yet. NULL when every place holds a live one: counted, and the first is
 * kept by name. What was not compared is not known to agree, so it is locked down too (gz_vs_locked). */
static vs_ent_t *vs_take(gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    vs_ent_t *e = vs_find(c, scope, txid), *old = NULL;
    if (e) {
        e->over = 0;
        return e;
    }
    for (size_t i = 0; i < GZ_VS_MAX && !e; i++) {
        vs_ent_t *x = &c->vs.ent[i];
        if (!x->used || x->over) e = x;
        else if (!x->live && (!old || x->seq < old->seq)) old = x;                      /* RULE-NODE:VS_KEEPS_LIVE */
    }
    if (!e) e = old;
    if (!e) {
        if (!c->vs.lost++) {
            memcpy(c->vs.lost_scope, scope, 32);
            memcpy(c->vs.lost_txid, txid, 32);
        }
        return NULL;
    }
    memset(e, 0, sizeof *e);
    e->used = 1;
    e->seq = ++c->vs.seq;
    memcpy(e->scope, scope, 32);
    memcpy(e->txid, txid, 32);
    return e;
}

/* ---- the walks -------------------------------------------------------------------------- */

/* tree_profile's fields 2 to 12, all even (journal.md, the funding records). */
enum { TP_SCOPE = 0, TP_FUNDING, TP_PROFILE, TP_PIN, TP_VERSION, TP_TIP, TP_N };
/* Reads one field by field, as far as it can be read: no engine judges its shape (the funding engine loads any), so that
 * a record cut short, or of software that added an even field, still names its factory here. What is not there, or is of
 * another size, stays NULL. 1 when it is as this software writes them (an odd field more is for who knows it). */
static int vs_profile_read(gz_bytes_t b, gz_bytes_t f[TP_N])
{
    static const uint8_t size[TP_N] = {32, 36, 1, 20, 4, 4};
    uint64_t type, len, last = 0;
    size_t at = 0, k;
    int fit = 1;
    memset(f, 0, TP_N * sizeof *f);
    while (at < b.len) {
        const int first = at == 0;
        if (!(k = gz_bigsize_get(b.data + at, b.len - at, &type)) || (!first && type <= last)) return 0;   /* RULE-NODE:VS_SHAPE_ORDER */
        at += k;
        if (!(k = gz_bigsize_get(b.data + at, b.len - at, &len)) || len > b.len - at - k) return 0;        /* RULE-NODE:VS_SHAPE_CUT */
        at += k;
        last = type;
        if (!(type & 1)) {
            if (type < 2 || type > 2 * TP_N) fit = 0;                                   /* RULE-NODE:VS_SHAPE_UNKNOWN */
            else if (len != size[type / 2 - 1]) fit = 0;                                /* RULE-NODE:VS_SHAPE_SIZE */
            else { f[type / 2 - 1].data = b.data + at; f[type / 2 - 1].len = (size_t)len; }
        }
        at += (size_t)len;
    }
    for (k = 0; k < TP_N; k++) if (!f[k].data) fit = 0;                                 /* RULE-NODE:VS_SHAPE_MISSING */
    return fit;
}

enum { VS_OVER_EXIT = 2 };              /* vs_ent_t.over: by its exit's end, and not by its funding's */
/* The exit that ended is the one of the plan saved last: another attempt of the lobby, live too, is not over by it. */
static void vs_exit_ended(gz_node_t *c, const uint8_t scope[32])
{
    const vs_ent_t *last = NULL;
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        const vs_ent_t *e = &c->vs.ent[i];
        if (e->used && e->plan_seq && memcmp(e->scope, scope, 32) == 0 && (!last || e->plan_seq > last->plan_seq)) last = e;
    }
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        vs_ent_t *e = &c->vs.ent[i];
        if (e->used && !e->over && memcmp(e->scope, scope, 32) == 0 && (!last || e == last)) e->over = VS_OVER_EXIT;   /* RULE-NODE:VS_ENDED_NOT_COMPARED */
    }
}

/* A tree_profile. One that is not as this software writes them keeps its factory to its exit as a wrong number does. One
 * that does not say whose it is counts for every live factory that has none of its own (vs_judge): it may be theirs. */
static void vs_profile_rec(gz_node_t *c, gz_bytes_t b)
{
    gz_bytes_t f[TP_N];
    vs_ent_t *e;
    uint32_t version;
    int pin;
    const int fit = vs_profile_read(b, f);
    if (c->cfg.host || !f[TP_SCOPE].data || !f[TP_FUNDING].data) {                      /* RULE-NODE:VS_STRAY */
        int its = 0;
        for (size_t i = 0; !c->cfg.host && f[TP_SCOPE].data && i < GZ_VS_MAX; i++)
            if (c->vs.ent[i].used && memcmp(c->vs.ent[i].scope, f[TP_SCOPE].data, 32) == 0) its = c->vs.ent[i].stray = 1;   /* one of this lobby's, then */   /* RULE-NODE:VS_STRAY_ITS_LOBBY */
        if (!its) c->vs.stray++;
        return;
    }
    if ((e = vs_take(c, f[TP_SCOPE].data, f[TP_FUNDING].data)) == NULL) return;
    e->live = 1;
    if (!fit) {
        e->unfit = 1;                                                                   /* RULE-NODE:VS_UNFIT */
        return;
    }
    version = gz_get_u32(f[TP_VERSION].data);
    /* the builder pin of every one this software writes (funding.c): another one is another import's */
    pin = memcmp(f[TP_PIN].data, gz_fund_builder_pin(), 20) == 0;
    /* one a factory, never replaced (journal.md 9): two that differ are damage, whichever came last */
    if (e->has_profile && (e->profile != f[TP_PROFILE].data[0] || e->version != version || e->pin != pin)) e->doubled = 1;   /* RULE-NODE:VS_DOUBLED */
    e->has_profile = 1;
    e->profile = f[TP_PROFILE].data[0];
    e->version = version;
    e->pin = (uint8_t)pin;
}

/* Funding and exit records: they make the entries and end them. A record that is not as its engine writes it is passed
 * over: the load refuses it. */
static void vs_factory_rec(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t sc, op, v, w;
    vs_ent_t *e;
    gz_bytes_t b = rec->bytes;
    if (rec->type == GZ_FUND_REC_STATUS) {
        if (!vs_field(b, FS_SCOPE, 32, &sc) || !vs_field(b, FS_TXID, 32, &op) || !vs_field(b, FS_STATE, 1, &v)) return;
        switch (v.data[0]) {
        case GZ_FUND_ST_DEAD: case GZ_FUND_ST_FAILED: case GZ_FUND_ST_DROPPED: case GZ_FUND_ST_NOT_LIVE:
            if ((e = vs_find(c, sc.data, op.data)) != NULL) e->over = 1;                /* RULE-NODE:VS_DEAD_NOT_COMPARED */
            return;
        case GZ_FUND_ST_ACKED: case GZ_FUND_ST_ABANDONED: case GZ_FUND_ST_LIVE: case GZ_FUND_ST_LIVE_LATE:
        case GZ_FUND_ST_AWAITING: case GZ_FUND_ST_BROADCAST:
            if ((e = vs_take(c, sc.data, op.data)) == NULL) return;
            e->known = 1;
            if (v.data[0] == GZ_FUND_ST_LIVE || v.data[0] == GZ_FUND_ST_LIVE_LATE) e->live = 1;
            if (vs_field(b, FS_TREE, 32, &w)) {
                memcpy(e->tree, w.data, 32);
                e->has_tree = 1;
            }
            return;
        default: return;
        }
    }
    if (rec->type == GZ_FUND_REC_PROFILE) {
        vs_profile_rec(c, b);
        return;
    }
    if (rec->type == GZ_XE_REC_PLAN || rec->type == GZ_XE_REC_PAYOUTS_HELD) {
        if (!vs_field(b, XP_SCOPE, 32, &sc) || !vs_field(b, rec->type == GZ_XE_REC_PLAN ? XP_FUNDING : XH_FUNDING, 36, &op) ||
            (e = vs_take(c, sc.data, op.data)) == NULL)
            return;
        if (!gz_xe_form_known(rec, GZ_CT_SOLO)) e->unread = 1;                          /* RULE-NODE:VS_EXIT_UNREAD */
        else if (rec->type == GZ_XE_REC_PLAN) e->plan = 1;
        if (rec->type == GZ_XE_REC_PLAN) e->plan_seq = ++c->vs.seq;
        return;
    }
    if (rec->type == GZ_XE_REC_ENDED && vs_field(b, XP_SCOPE, 32, &sc)) vs_exit_ended(c, sc.data);
}

/* A saved proposal: the tree it names, kept for its factory. The proposal of the round the member acked, told by the
 * tree digest its exposure and its first funding_status both name; until that round is seen, the newest on the funding.
 * One with a record this software does not know, or whose records name no tree it knows (terms.md 4.2b: none was ever
 * written), is a later software's: of it only the factory is read. */
static void vs_proposal(gz_node_t *c, gz_bytes_t b)
{
    gz_bytes_t id, m, r, v;
    const gz_tree_proposal_t *p = &c->fd_prop.p;
    const uint8_t *scope = NULL, *recs = NULL;
    uint16_t kind = 0;
    size_t n = 0;
    uint8_t form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
    int newer = 0;
    gz_rmsg_err_t err;
    vs_ent_t *e;
    if (!vs_field(b, RP_ROUND, 32, &id) || gz_rec_find(b, RP_MESSAGE, &m) != 1 ||
        gz_rmsg_open(m.data, m.len, &kind, &scope, &recs, &n) != GZ_RMSG_OK)
        return;
    r.data = recs;
    r.len = n;
    err = gz_rmsg_propose_decode(recs, n, &c->fd_prop);
    if (!vs_field(r, PR_PURPOSE, 1, &v) || v.data[0] == GZ_SIGN_PURPOSE_CLOSE) return;   /* it shares its factory's funding, and builds no tree */   /* RULE-NODE:VS_NOT_A_CLOSE */
    if (!vs_field(r, PR_FUNDING, 36, &v) || (e = vs_find(c, scope, v.data)) == NULL || e->acked) return;   /* RULE-NODE:VS_ACKED_ROUND */
    if (err != GZ_RMSG_OK && err != GZ_RMSG_E_UNKNOWN_EVEN) version = 0;                /* damage: it says no tree */   /* RULE-NODE:VS_DAMAGED_PROPOSAL */
    else if (err != GZ_RMSG_OK) newer = 1;                                                   /* RULE-NODE:VS_NEWER_UNKNOWN_RECORD */
    else if (!gz_tree_saved_form(p, p->has_distribution ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM, &form, &version)) newer = 1;   /* RULE-NODE:VS_NEWER_NO_FORM */
    else if (vs_check(version, version) == GZ_TREE_V_NEWER) newer = 1;                  /* RULE-NODE:VS_NEWER_RECORDS */
    e->seen = 1;
    e->newer = (uint8_t)newer;
    e->form = newer ? (uint8_t)GZ_TREE_FORM_NONE : form;
    e->records = version;
    memcpy(e->round, id.data, 32);
}

static void vs_round_rec(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t b = rec->bytes, id, t;
    if (rec->type == GZ_SIGN_REC_ROUND_PROPOSAL) {
        vs_proposal(c, b);
    } else if (rec->type == GZ_SIGN_REC_EXPOSURE) {
        if (!vs_field(b, EX_ROUND, 32, &id) || !vs_field(b, EX_TREE, 32, &t)) return;
        for (size_t i = 0; i < GZ_VS_MAX; i++) {
            vs_ent_t *e = &c->vs.ent[i];
            if (e->used && e->seen && e->has_tree && memcmp(e->round, id.data, 32) == 0 && memcmp(e->tree, t.data, 32) == 0)
                e->acked = 1;
        }
    }
}

/* ---- the judgement ----------------------------------------------------------------------- */

/* `stray`: a tree_profile of this member's journal does not say whose it is. */
static int vs_judge(const vs_ent_t *e, int host, int stray)
{
    uint8_t want;
    if (e->over) return VS_OK;                                    /* nothing of it can be acted on */   /* RULE-NODE:VS_OVER */
    if (e->newer || e->unread) return VS_NEWER;                                         /* RULE-NODE:VS_NEWER */
    if (host) return VS_OK;                                       /* it saves no tree_profile: its proposal is all it has */   /* RULE-NODE:VS_HOST */
    if (!e->live) return VS_OK;                                   /* its tree_profile is not due yet */   /* RULE-NODE:VS_NOT_DUE */
    if (!e->form) return e->plan ? VS_NO_RECORDS : VS_NO_PLAN;                          /* RULE-NODE:VS_NO_RECORDS */
    if (e->unfit) return VS_MISMATCH;                                                   /* RULE-NODE:VS_UNFIT_LOCKS */
    if (!e->has_profile && (stray || e->stray)) return VS_MISMATCH;                                   /* RULE-NODE:VS_STRAY_LOCKS */
    if (!e->has_profile) return e->form == GZ_TREE_FORM_SOLO ? VS_MISMATCH : VS_OK;     /* RULE-NODE:VS_SOLO_HAS_ONE */
    if (e->doubled || !e->pin) return VS_MISMATCH;                                      /* RULE-NODE:VS_ONE_RECORD */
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
    case VS_NO_EXIT: return "exit-records-damaged";
    case VS_NO_GUARD: return "funding-guard-damaged";
    default: return NULL;
    }
}

void gz_vs_scan(gz_node_t *c, const gz_storage_reader_t *storage)
{
    gz_stored_batch_t batch;
    memset(&c->vs, 0, sizeof c->vs);
    for (int first = 1; first >= 0; first--) {
        storage->rewind(storage->ctx);
        while (storage->next(storage->ctx, &batch))
            for (size_t i = 0; i < batch.n_records; i++) {
                if (first) vs_factory_rec(c, &batch.records[i]);
                else vs_round_rec(c, &batch.records[i]);
            }
    }
    storage->rewind(storage->ctx);
    memset(&c->fd_prop, 0, sizeof c->fd_prop);   /* it pointed into the reader's records */
    /* a tree_profile of a factory no other record knows: its name is damaged, and it is one that names none */
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        const vs_ent_t *e = &c->vs.ent[i];
        if (e->used && !e->known && (e->has_profile || e->unfit)) c->vs.stray++;   /* RULE-NODE:VS_STRAY_UNKNOWN */
    }
    for (size_t i = 0; i < GZ_VS_MAX; i++)
        if (c->vs.ent[i].used) c->vs.ent[i].finding = (uint8_t)vs_judge(&c->vs.ent[i], c->cfg.host != 0, c->vs.stray != 0);
}

/* ---- what the findings do -------------------------------------------------------------------- */

int gz_vs_locked(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        const vs_ent_t *e = &c->vs.ent[i];
        if (e->used && memcmp(e->scope, scope, 32) == 0 && memcmp(e->txid, funding->txid, 32) == 0)   /* RULE-NODE:VS_LOCK_ONE */
            return vs_locks(e->finding);
    }
    return c->vs.lost != 0;                                       /* no place for it: not compared */   /* RULE-NODE:VS_LOST_LOCKED */
}

/* ---- records that are damaged (rev474b H-1b) ------------------------------------------------ */

/* The lobby of an exit's record: its first field, read alone, whatever follows it. */
static int vs_exit_scope(const gz_record_t *rec, gz_bytes_t *sc)
{
    if (rec->bytes.len < 34 || rec->bytes.data[0] != XP_SCOPE || rec->bytes.data[1] != 32) return 0;
    sc->data = rec->bytes.data + 2;
    sc->len = 32;
    return 1;
}

int gz_vs_dropped(const gz_node_t *c, const uint8_t scope[32])
{
    for (uint32_t i = 0; i < c->vs.n_dropped; i++)
        if (memcmp(c->vs.dropped[i], scope, 32) == 0) return 1;
    return 0;
}

/* Locks each factory of a lobby that is not over. 0: this wallet has none of that name. */
static int vs_lock_lobby(gz_node_t *c, const uint8_t scope[32], int finding, int no_exit)
{
    int its = c->vs.lost != 0;                                    /* one no place was left for is locked as it is */
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        vs_ent_t *e = &c->vs.ent[i];
        if (!e->used || memcmp(e->scope, scope, 32) != 0) continue;                     /* RULE-NODE:VS_DROP_ITS_OWN */
        its = 1;
        if (e->over) continue;                                                          /* RULE-NODE:VS_DROP_NOT_OVER */
        if (no_exit) e->no_exit = 1;
        if (!vs_locks(e->finding)) e->finding = (uint8_t)finding;                       /* RULE-NODE:VS_DROP_LOCKS */
    }
    return its;
}

/* The live-funding guard's record: its lobby is its first field. What the guard knew before it stays and is watched. */
int gz_vs_guard_damaged(gz_node_t *c, const gz_record_t *rec)
{
    if (rec->type != GZ_FUND_REC_GUARD || rec->bytes.len < 34 || rec->bytes.data[0] != 2 || rec->bytes.data[1] != 32) return 0;   /* RULE-NODE:VS_GUARD_ALONE */
    return vs_lock_lobby(c, rec->bytes.data + 2, VS_NO_GUARD, 0);
}

int gz_vs_live_funding(const gz_node_t *c, const uint8_t scope[32], uint8_t txid[32])
{
    int n = 0;
    for (size_t i = 0; i < GZ_VS_MAX; i++) {
        const vs_ent_t *e = &c->vs.ent[i];
        if (!e->used || e->over || !e->live || memcmp(e->scope, scope, 32) != 0) continue;
        n++;
        memcpy(txid, e->txid, 32);
    }
    return n == 1;                                                                      /* RULE-NODE:VS_LIVE_ONE */
}

/* A step of an exit whose plan is held is passed over alone: what goes out is signed already, so that it may go out again,
 * and what the record said comes back from the chain view. An exit is one a lobby: with its plan or its payouts damaged
 * none of the lobby's factories has one here. */
int gz_vs_drop_exit(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t sc;
    const gz_xe_t *x;
    int step = 1;
    if (!gz_xs_on(c)) return 0;                                   /* a node that reads no exit at all: no damage of one */
    if (rec->type == GZ_XS_REC_LIVE) {
        if (!vs_exit_scope(rec, &sc) || !vs_lock_lobby(c, sc.data, VS_NO_EXIT, 0)) return 0;   /* RULE-NODE:VS_LIVE_DAMAGED */
        gz_xs_live_damaged(c, sc.data);                                                 /* RULE-NODE:VS_LIVE_AGAIN */
        return 1;
    }
    if (c->cfg.host) return 0;                                    /* its recovery holds coins back by them */   /* RULE-NODE:VS_DROP_MEMBER */
    switch (rec->type) {
    case GZ_XE_REC_PLAN: case GZ_XE_REC_PAYOUTS_HELD:
        step = 0;
        break;
    case GZ_XE_REC_STARTED: case GZ_XE_REC_STEP: case GZ_XE_REC_SWEEP: case GZ_XE_REC_SWEEP_DONE: case GZ_XE_REC_ENDED:
    case GZ_XE_REC_SEEN: case GZ_XE_REC_SPEND:
        break;
    default:
        return 0;
    }
    if (!vs_exit_scope(rec, &sc)) return 0;                       /* whose it is, and so which exit may go on, is not known */
    if (step && (x = gz_xs_find(c, sc.data)) != NULL && x->have_plan) {                 /* RULE-NODE:VS_STEP_ALONE */
        for (size_t i = 0; rec->type == GZ_XE_REC_ENDED && i < GZ_VS_MAX; i++) {        /* the scan took its exit for ended */
            vs_ent_t *e = &c->vs.ent[i];
            if (e->used && e->over == VS_OVER_EXIT && memcmp(e->scope, sc.data, 32) == 0) e->over = 0;   /* RULE-NODE:VS_END_UNREAD */
        }
        (void)vs_lock_lobby(c, sc.data, VS_NO_EXIT, 0);
        return 1;
    }
    if (!gz_vs_dropped(c, sc.data)) {
        if (c->vs.n_dropped == GZ_NODE_EXIT_PLANS) return 0;
        memcpy(c->vs.dropped[c->vs.n_dropped++], sc.data, 32);
    }
    gz_xs_forget(c, sc.data);                                                           /* RULE-NODE:VS_DROP_FORGETS */
    (void)vs_lock_lobby(c, sc.data, VS_NO_EXIT, 1);
    return 1;
}

/* A factory of a damaged proposal is kept to its exit, live or not yet, a member's and a host's; not when the proposal it
 * acked is another one, that reads. */
static void vs_round_lock(vs_ent_t *e, int close, const uint8_t *id)
{
    if (e->over || (!close && e->acked && memcmp(e->round, id, 32) != 0)) return;       /* RULE-NODE:VS_DAMAGED_ACKED */
    if (!vs_locks(e->finding)) e->finding = VS_NO_RECORDS;                              /* RULE-NODE:VS_DAMAGED_LOCKS */
}

/* A proposal that cannot be read is known by its round_started alone, which names its funding (`records` is that outpoint,
 * there is no scope). One that reads and is refused all the same (its signature, its tree) names its lobby too. */
int gz_vs_round_damaged(void *ctx, const uint8_t *scope, const uint8_t *records, size_t len, const uint8_t *id)
{
    gz_node_t *c = ctx;
    gz_bytes_t r, op, pu;
    vs_ent_t *e;
    if (!scope) {
        for (size_t i = 0; i < GZ_VS_MAX; i++)
            if (c->vs.ent[i].used && memcmp(c->vs.ent[i].txid, records, 32) == 0) vs_round_lock(&c->vs.ent[i], 0, id);   /* RULE-NODE:VS_DAMAGED_FUNDING */
        return 1;
    }
    r.data = records;
    r.len = len;
    if (!vs_field(r, PR_FUNDING, 36, &op) || !vs_field(r, PR_PURPOSE, 1, &pu)) return 0;
    if ((e = vs_find(c, scope, op.data)) != NULL) vs_round_lock(e, pu.data[0] == GZ_SIGN_PURPOSE_CLOSE, id);
    return 1;
}

/* The load's question about an exit's record: 1 when it is of an exit this software cannot read, and is passed over. A
 * plan and a set of payouts name their factory; what follows a plan is that plan's. */
int gz_vs_pass_exit(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t sc, op;
    const int plan = rec->type == GZ_XE_REC_PLAN, held = rec->type == GZ_XE_REC_PAYOUTS_HELD;
    vs_ent_t *e;
    const gz_xe_t *x;
    int placed = 0;
    if (vs_exit_scope(rec, &sc) && gz_vs_dropped(c, sc.data)) return 1;                 /* RULE-NODE:VS_PASS_DROPPED */
    if (!vs_field(rec->bytes, XP_SCOPE, 32, &sc)) return 0;
    if (plan || held) {
        for (size_t i = 0; plan && i < GZ_VS_MAX; i++)
            if (memcmp(c->vs.ent[i].scope, sc.data, 32) == 0) c->vs.ent[i].passed = 0;  /* RULE-NODE:VS_PASS_LAST_PLAN */
        if (gz_xe_form_known(rec, GZ_CT_SOLO) || !vs_field(rec->bytes, plan ? XP_FUNDING : XH_FUNDING, 36, &op)) return 0;
        e = vs_find(c, sc.data, op.data);
        if (!e) return c->vs.lost != 0;                           /* one no place was left for (vs_take) */   /* RULE-NODE:VS_PASS_LOST */
        if (plan) e->passed = 1;
        return 1;                                                                       /* RULE-NODE:VS_PASS_UNREAD */
    }
    for (size_t i = 0; i < GZ_VS_MAX; i++)
        if (c->vs.ent[i].used && memcmp(c->vs.ent[i].scope, sc.data, 32) == 0) {
            if (c->vs.ent[i].passed) return 1;                                          /* RULE-NODE:VS_PASS_ITS_STEPS */
            placed = 1;
        }
    if (placed || !c->vs.lost) return 0;
    x = gz_xs_find(c, sc.data);
    return !x || !x->have_plan;                                   /* the steps of a plan passed over above */   /* RULE-NODE:VS_PASS_LOST_STEPS */
}

int gz_vs_acked(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, const gz_tree_proposal_t *p)
{
    uint8_t form;
    uint32_t version;
    vs_ent_t *e;
    if (!gz_tree_saved_form(p, p->has_distribution ? GZ_TREE_PROFILE_D2 : GZ_TREE_PROFILE_INTERIM, &form, &version)) return GZ_TREE_FORM_NONE;
    e = vs_take(c, scope, funding->txid);
    if (e && !e->live) {
        e->newer = 0;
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

/* What becomes of it: the exit held, or none this software can read or has. A host's own way out is its recovery, from
 * records of its own (recslot.c). */
static const char *vs_kept(const vs_ent_t *e, int host)
{
    if (!vs_locks(e->finding)) return e->finding == VS_OLD_WRITER ? " kept=loaded" : " kept=passed_over";
    if (e->no_exit) return " kept=exit_only exit=unreadable";
    if (e->finding == VS_NO_RECORDS && !e->plan && !e->unread && !host) return " kept=exit_only exit=none_saved";
    return e->finding == VS_NEWER && (e->unread || !e->plan) && !host ? " kept=exit_only exit=needs_newer_software" : " kept=exit_only";
}

/* One factory a call (the start's bound, composite.c): its line, and the person's notice when it is locked down. */
gz_status_t gz_vs_resume(gz_node_t *c, gz_action_list_t *out, int *done)
{
    gz_status_t st;
    *done = 0;
    while (c->vs.said < GZ_VS_MAX) {
        vs_ent_t *e = &c->vs.ent[c->vs.said++];
        const char *name;
        if (!e->used || (name = vs_name(e->finding)) == NULL) continue;
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = vs_line(c, out, name, e->scope, vs_kept(e, c->cfg.host != 0))) != GZ_OK) return st;
        if (vs_locks(e->finding) && (st = gz_view_attention_exit_only(c, e->scope, e->txid, 0, out)) != GZ_OK) return st;   /* RULE-NODE:VS_TOLD */
        e->told = vs_locks(e->finding) != 0;
        return gz_c_node_bracket_end(c, out);
    }
    if (c->vs.lost && !c->vs.lost_said) {
        c->vs.lost_said = 1;
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = vs_line(c, out, "builder-version-not-compared", c->vs.lost_scope, " why=no_room kept=exit_only")) != GZ_OK) return st;
        if ((st = gz_view_attention_exit_only(c, c->vs.lost_scope, c->vs.lost_txid, 0, out)) != GZ_OK) return st;   /* RULE-NODE:VS_LOST_TOLD */
        return gz_c_node_bracket_end(c, out);
    }
    if (c->vs.stray && !c->vs.stray_said) {                       /* whom it may concern was told above */   /* RULE-NODE:VS_STRAY_SAID */
        c->vs.stray_said = 1;
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = vs_line(c, out, "builder-version-stray", NULL, " why=names_no_factory kept=passed_over")) != GZ_OK) return st;
        return gz_c_node_bracket_end(c, out);
    }
    *done = 1;
    return GZ_OK;
}

/* Its exit has ended: nothing is kept any more, and the notice goes. Once. */
gz_status_t gz_vs_over(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out)
{
    vs_ent_t *e = vs_find(c, scope, funding->txid);
    if (!e || !e->told) return GZ_OK;
    e->told = 0;
    return gz_view_attention_exit_only(c, scope, funding->txid, 1, out);                /* RULE-NODE:VS_WITHDRAWN */
}
