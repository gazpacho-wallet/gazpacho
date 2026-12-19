/* The activity ledger (spec/local-api.md 19; journal.md 9.1, record
 * 0x000d0012 activity_entry; the UI audit's gap 1).
 *
 * ONE PLACE WRITES EVERY ENTRY. When a bracket closes (handoff.c,
 * bracket_end), after its saves are merged, gz_act_bracket reads every record
 * those saves hold. Each record that IS an act (a join, a ready, a refusal, a
 * lobby's end, a start, a signature released, a funding broadcast, a
 * spend-back, a factory gone live, a pause) gets its entry appended to that
 * very SAVE action: the entry and its act are one batch, durable together or
 * gone together (store.h). No engine has to remember to write one, and an act
 * whose entry cannot be written is not done either: the bracket fails
 * (GZ_ERR_BUG), and nothing of it is saved or sent.
 *
 * ONE ENTRY PER ACT. Each entry carries a key (GZ_ACTF_KEY): the kind, the
 * lobby and what makes the act one act (a transaction, a check, a version).
 * A record saved again for the same act (a status written twice, a resume)
 * finds its key among the newest ACT_KEYS and writes nothing. The keys and
 * the next number are read back at a start (gz_act_load): replay rebuilds
 * them, and the program rebuilds its list from the same records.
 *
 * THE SAVED COPY is the entry's own bytes, taken from the act's own records
 * where they hold it (the terms a join was for, a funding's txid, a
 * spend-back's fee), else from the engine's memory at that step: never
 * rebuilt later. */
#include "internal.h"
#include "gazpacho/feecap.h"
#include <string.h>

/* ---- keys ------------------------------------------------------------------ */

static uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

static uint64_t key_of(uint8_t kind, const uint8_t *scope, const uint8_t *d, size_t dn)
{
    uint64_t h = fnv(0xcbf29ce484222325ull, &kind, 1);
    if (scope) h = fnv(h, scope, 32);
    if (dn) h = fnv(h, d, dn);
    return h;
}

static int key_seen(const act_t *a, uint64_t k)
{
    for (size_t i = 0; i < a->n_keys; i++)
        if (a->keys[i] == k) return 1;
    return 0;
}

/* The kinds whose act's record may be saved again with the act unchanged: a funding status saved again (a
 * deadline set, a re-broadcast), a round's release, a start, a values version, a pause asked again. Their key
 * is the act's identity (txid and status, spend-back bytes, round id, check id, version), and an entry is
 * written once per identity. Every other kind is the lobby's or the member's own act, whose record is saved
 * once, only for that act: one entry per record, never merged with an earlier one however alike (review
 * qr186 H1: a second "locked" unready, a refusal after a rejoin). */
static int kind_dedupes(uint8_t kind)
{
    switch (kind) {
    case GZ_ACT_VALUES_MOVED: case GZ_ACT_READY_CHECK_RUN: case GZ_ACT_SIGNED: case GZ_ACT_PAUSED:
    case GZ_ACT_RESUMED: case GZ_ACT_FUNDED: case GZ_ACT_FUNDING_SPENT_BACK: case GZ_ACT_CREATION_ABANDONED:
    case GZ_ACT_CREATION_DEAD: case GZ_ACT_FACTORY_LIVE:
    /* B0-10: each spend's key is its txid; its record may come again (an exit_spend after a restart) */
    case GZ_ACT_OLD_STATE_ANSWERED: case GZ_ACT_EXIT_STEP_SENT: case GZ_ACT_PAYOUT_SENT: case GZ_ACT_FEE_BUMPED:
    case GZ_ACT_HOST_RECOVERY_SWEPT: case GZ_ACT_SPEND_ASKED:
        return 1;
    default:
        return 0;
    }
}

static void key_add(act_t *a, uint64_t k)
{
    if (a->n_keys < ACT_KEYS) a->keys[a->n_keys++] = k;
    else {
        a->keys[a->key_at] = k;
        a->key_at = (a->key_at + 1) % ACT_KEYS;
    }
}

/* A lobby in which a partial signature was sent, by its local id (NULL or empty: not known). */
static void signed_add(act_t *a, const uint8_t *lid, size_t n)
{
    if (!lid || !n || a->n_signed == ACT_SIGNED_MAX) {
        a->signed_lost = 1;
        return;
    }
    a->signed_in[a->n_signed++] = fnv(0xcbf29ce484222325ull, lid, n);
}

/* local-api.md 14.1: 1 if a partial signature was ever sent in lobby `scope`, 0 if never, -1 if not known. */
static int signed_any(gz_node_t *c, const uint8_t *scope)
{
    const char *lid = scope ? gz_api_local_id(c, scope) : NULL;
    size_t n = 0;
    if (!scope) return -1;
    int out = gz_ls_partials_out(c, scope);
    if (out == GZ_SIGN_OUT_THIS) return 1;
    if (out != GZ_SIGN_OUT_NONE) return -1;     /* partials out in a round whose lobby is not known */
    if (!lid || !lid[0]) return -1;
    while (n < GZ_LOCAL_ID_MAX && lid[n]) n++;
    uint64_t h = fnv(0xcbf29ce484222325ull, (const uint8_t *)lid, n);
    for (size_t k = 0; k < c->act.n_signed; k++)
        if (c->act.signed_in[k] == h) return 1;
    return c->act.signed_lost ? -1 : 0;
}

/* ---- reading records ---------------------------------------------------- */

static int fld(gz_bytes_t b, uint64_t t, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(b, t, v) == 1 && (!len || v->len == len);
}

/* The newest record of `type` for `scope` among the bracket's saves, or 0. */
static int bracket_find(const gz_action_list_t *out, size_t from, uint32_t type, const uint8_t scope[32],
                        gz_bytes_t *rec)
{
    int found = 0;
    for (size_t i = from; i < out->count; i++) {
        const gz_action_t *x = &out->slots[i];
        if (x->kind != GZ_ACTION_SAVE) continue;
        for (size_t k = 0; k < x->u.save.n_records; k++) {
            gz_bytes_t s;
            if (x->u.save.records[k].type != type) continue;
            if (!fld(x->u.save.records[k].bytes, 2, 32, &s) || memcmp(s.data, scope, 32) != 0) continue;
            *rec = x->u.save.records[k].bytes;
            found = 1;
        }
    }
    return found;
}

/* A transaction's outputs (segwit or not): their total and output 0's value. 0 if it does not parse. */
static int varint(const uint8_t *p, size_t n, size_t *at, uint64_t *v)
{
    if (*at >= n) return 0;
    uint8_t b = p[(*at)++];
    size_t w = b < 0xfd ? 0 : b == 0xfd ? 2 : b == 0xfe ? 4 : 8;
    if (!w) { *v = b; return 1; }
    if (n - *at < w) return 0;
    *v = 0;
    for (size_t i = 0; i < w; i++) *v |= (uint64_t)p[*at + i] << (8 * i);
    *at += w;
    return 1;
}

static int tx_outputs(const uint8_t *p, size_t n, uint64_t *total, uint64_t *first)
{
    size_t at = 4;
    uint64_t nin, nout, len;
    if (n < 10) return 0;
    if (p[4] == 0 && p[5] == 1) at = 6;   /* the segwit marker and flag */
    if (!varint(p, n, &at, &nin) || nin == 0 || nin > 10000) return 0;
    for (uint64_t i = 0; i < nin; i++) {
        if (n - at < 36) return 0;
        at += 36;
        if (!varint(p, n, &at, &len) || len > n - at || n - at - len < 4) return 0;
        at += (size_t)len + 4;
    }
    if (!varint(p, n, &at, &nout) || nout == 0 || nout > 10000) return 0;
    *total = 0;
    for (uint64_t i = 0; i < nout; i++) {
        uint64_t v = 0;
        if (n - at < 8) return 0;
        for (int b = 0; b < 8; b++) v |= (uint64_t)p[at + (size_t)b] << (8 * b);
        at += 8;
        if (i == 0) *first = v;
        if (v > UINT64_MAX - *total) return 0;
        *total += v;
        if (!varint(p, n, &at, &len) || len > n - at) return 0;
        at += (size_t)len;
    }
    return 1;
}

/* ---- building one entry -------------------------------------------------- */

typedef struct {
    uint8_t kind, who, rule;
    const uint8_t *scope;           /* the lobby, or NULL */
    uint64_t key;                   /* the act's identity, for an act whose record may be saved again */
    gz_bytes_t outer, current, cond;
    size_t facts;                   /* bytes in act.facts */
    int own;                        /* an act of its own: its record is saved once, and only for it */
    int bad;
} ent_t;

static void ent_init(gz_node_t *c, ent_t *e, uint8_t kind, uint8_t who, uint8_t rule, const uint8_t *scope)
{
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->who = who;
    e->rule = rule;
    e->scope = scope;
    (void)c;
}

static void fact(gz_node_t *c, ent_t *e, uint64_t t, const uint8_t *v, size_t n)
{
    if (gz_rec_put(c->act.facts, sizeof c->act.facts, &e->facts, t, v, n) != GZ_OK) e->bad = 1;
}
static void fact8(gz_node_t *c, ent_t *e, uint64_t t, uint8_t v) { fact(c, e, t, &v, 1); }
static void fact16(gz_node_t *c, ent_t *e, uint64_t t, uint16_t v)
{
    uint8_t b[2];
    gz_put_u16(b, v);
    fact(c, e, t, b, 2);
}
static void fact32(gz_node_t *c, ent_t *e, uint64_t t, uint32_t v)
{
    uint8_t b[4];
    gz_put_u32(b, v);
    fact(c, e, t, b, 4);
}
static void fact64(gz_node_t *c, ent_t *e, uint64_t t, uint64_t v)
{
    uint8_t b[8];
    gz_put_u64(b, v);
    fact(c, e, t, b, 8);
}

/* The member slot of `scope`, open or not yet reused (its lobby's memory stays until then), or NULL. */
static slot_t *member_slot(gz_node_t *c, const uint8_t scope[32])
{
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++) {
        slot_t *s = &c->slots[i];
        if (s->kind == SLOT_KIND_LOBBY && !s->host && memcmp(s->scope, scope, 32) == 0) return s;
    }
    return NULL;
}

/* The person's conditions as the member slot copied them, encoded for the saved copy. */
static void copy_conditions(gz_node_t *c, ent_t *e, slot_t *s, uint8_t *buf, size_t cap)
{
    size_t n;
    if (!s) return;
    n = gz_ls_cond_encode(&s->cond, buf, cap);
    if (n) {
        e->cond.data = buf;
        e->cond.len = n;
    }
    fact32(c, e, GZ_ACTX_COND_VERSION, s->cond_seen);
}

/* The member's terms as it holds them now, for a saved copy made at this step. */
static void copy_terms(ent_t *e, const slot_t *s)
{
    if (!s || !s->lobby.m.have_terms) return;
    e->outer.data = s->lobby.m.outer;
    e->outer.len = s->lobby.m.outer_len;
    if (s->lobby.m.current_len) {
        e->current.data = s->lobby.m.current;
        e->current.len = s->lobby.m.current_len;
    }
}

/* The fit against the lobby's own copy of the conditions (cond NULL), or against the person's new ones. */
static void fit(gz_node_t *c, ent_t *e, const slot_t *s, const gz_lobby_conditions_t *cond)
{
    uint8_t f[18];
    if (s && gz_view_fit18(&s->lobby.m, cond, f)) fact(c, e, GZ_ACTX_FIT, f, 18);
}

/* The person's saved conditions, as the change that made this act saved them. */
static void copy_saved_conditions(gz_node_t *c, ent_t *e)
{
    if (c->api.cond_len) {
        e->cond.data = c->api.cond_bytes;
        e->cond.len = c->api.cond_len;
    }
    fact32(c, e, GZ_ACTX_COND_VERSION, c->api.have_cond ? c->api.cond_version : 0);
}

/* The facts in increasing type order, as a TLV stream must be (envelope.h): each act adds them in the order its
 * code finds them. 0 if a type comes twice (a bug). */
static int facts_sorted(gz_node_t *c, ent_t *e)
{
    struct { uint64_t t; size_t at, n; } f[24];
    uint8_t tmp[ACT_FACTS_MAX];
    size_t nf = 0, at = 0, out = 0;
    while (at < e->facts) {
        uint64_t t, l;
        size_t h = gz_bigsize_get(c->act.facts + at, e->facts - at, &t), h2;
        if (!h || nf == 24) return 0;
        h2 = gz_bigsize_get(c->act.facts + at + h, e->facts - at - h, &l);
        if (!h2 || l > e->facts - at - h - h2) return 0;
        f[nf].t = t;
        f[nf].at = at;
        f[nf].n = h + h2 + (size_t)l;
        for (size_t k = nf; k > 0 && f[k - 1].t >= f[k].t; k--) {
            if (f[k - 1].t == f[k].t) return 0;
            uint64_t tt = f[k].t; size_t ta = f[k].at, tn = f[k].n;
            f[k] = f[k - 1];
            f[k - 1].t = tt; f[k - 1].at = ta; f[k - 1].n = tn;
        }
        nf++;
        at += h + h2 + (size_t)l;
    }
    for (size_t k = 0; k < nf; k++) {
        memcpy(tmp + out, c->act.facts + f[k].at, f[k].n);
        out += f[k].n;
    }
    if (out) memcpy(c->act.facts, tmp, out);
    return 1;
}

/* Build entry `e` into the save's build space, unless its act has one already. */
static gz_status_t emit(gz_node_t *c, ent_t *e)
{
    act_t *a = &c->act;
    uint8_t v[8];
    size_t at = 0;
    gz_status_t st = GZ_OK;
    const char *lid = e->scope ? gz_api_local_id(c, e->scope) : NULL;
    if (e->bad || !facts_sorted(c, e) || e->own == kind_dedupes(e->kind)) return gz_c_bug(c, ENG_NODE);
    if (e->own) {                   /* its own act: keyed by its own number, never matched to another */
        gz_put_u64(v, a->next ? a->next : 1);
        e->key = key_of(e->kind, e->scope, v, 8);
    } else if (key_seen(a, e->key)) {
        return GZ_OK;               /* the same act's record saved again: its entry is written already */
    }
    if (a->n_bracket >= ACT_MAX_BRACKET || a->n_recs >= ACT_MAX_BRACKET || ACT_BUF - a->used < ACT_REC_MAX)
        return gz_c_bug(c, ENG_NODE);   /* never: an act without its entry is not done */
    uint8_t *b = a->buf + a->used;
    size_t cap = ACT_REC_MAX;
    gz_put_u64(v, a->next ? a->next : 1);
    st = gz_rec_put(b, cap, &at, GZ_ACTF_NUMBER, v, 8);
    gz_put_u64(v, c->ports.clock.now_ms(c->ports.clock.ctx));
    if (st == GZ_OK) st = gz_rec_put(b, cap, &at, GZ_ACTF_AT, v, 8);
    if (st == GZ_OK) st = gz_rec_put(b, cap, &at, GZ_ACTF_KIND, &e->kind, 1);
    if (st == GZ_OK) st = gz_rec_put(b, cap, &at, GZ_ACTF_WHO, &e->who, 1);
    if (st == GZ_OK && e->rule) st = gz_rec_put(b, cap, &at, GZ_ACTF_RULE, &e->rule, 1);
    if (st == GZ_OK && lid && lid[0]) {
        size_t n = 0;
        while (n < GZ_LOCAL_ID_MAX && lid[n]) n++;
        st = gz_rec_put(b, cap, &at, GZ_ACTF_LOBBY, (const uint8_t *)lid, n);
    }
    gz_put_u64(v, e->key);
    if (st == GZ_OK) st = gz_rec_put(b, cap, &at, GZ_ACTF_KEY, v, 8);
    if (st == GZ_OK && e->facts) st = gz_rec_put(b, cap, &at, GZ_ACTF_FACTS, a->facts, e->facts);
    if (st == GZ_OK && e->outer.len) st = gz_rec_put(b, cap, &at, GZ_ACTF_OUTER, e->outer.data, e->outer.len);
    if (st == GZ_OK && e->current.len) st = gz_rec_put(b, cap, &at, GZ_ACTF_CURRENT, e->current.data, e->current.len);
    if (st == GZ_OK && e->cond.len) st = gz_rec_put(b, cap, &at, GZ_ACTF_CONDITIONS, e->cond.data, e->cond.len);
    if (st != GZ_OK) return gz_c_bug(c, ENG_NODE);
    a->recs[a->n_recs].type = GZ_RECORD_ACTIVITY;
    a->recs[a->n_recs].bytes.data = b;
    a->recs[a->n_recs].bytes.len = at;
    a->n_recs++;
    a->used += at;
    a->n_bracket++;
    a->next = (a->next ? a->next : 1) + 1;
    a->written++;
    if (!e->own) key_add(a, e->key);
    if (e->kind == GZ_ACT_SIGNED) {
        size_t ln = 0;
        while (lid && ln < GZ_LOCAL_ID_MAX && lid[ln]) ln++;
        signed_add(a, (const uint8_t *)lid, ln);
    }
    return GZ_OK;
}

/* A member's refusal: whether anything was ever signed in the lobby (local-api.md 14.1), computed now. */
static void signed_fact(gz_node_t *c, ent_t *e, const uint8_t *scope)
{
    int any = signed_any(c, scope);
    if (any >= 0) fact8(c, e, GZ_ACTX_SIGNED_ANY, (uint8_t)any);
}

/* ---- the acts, record by record ----------------------------------------- */

static gz_status_t lobby_act(gz_node_t *c, const gz_record_t *r, const gz_action_list_t *out, size_t from)
{
    gz_bytes_t b = r->bytes, sc, v, w;
    ent_t e;
    uint8_t cond[COND_MAX];
    slot_t *s;
    if (!fld(b, 2, 32, &sc)) return GZ_OK;
    const uint8_t *scope = sc.data;
    s = c->cfg.host ? NULL : member_slot(c, scope);
    switch (r->type) {
    case GZ_REC_JOINED: {        /* member: the person's join, its terms and conditions as they were */
        gz_bytes_t tr;
        ent_init(c, &e, GZ_ACT_JOINED, GZ_WHO_YOU, 0, scope);
        if (bracket_find(out, from, GZ_REC_TERMS_RECEIVED, scope, &tr)) {
            (void)fld(tr, 4, 0, &e.outer);
            (void)fld(tr, 8, 0, &e.current);
        } else copy_terms(&e, s);
        copy_conditions(c, &e, s, cond, sizeof cond);
        fit(c, &e, s, NULL);
        e.own = 1;
        return emit(c, &e);
    }
    case GZ_REC_READY_SENT: {  /* each ready or unready saved is one sent: an act each time */
        if (fld(b, 4, 0, &v)) {  /* a ready: the person's, or the app's under the join's consent */
            int you = c->act.cmd == GZ_CMD_LOBBY_READY;
            ent_init(c, &e, GZ_ACT_READIED, you ? GZ_WHO_YOU : GZ_WHO_THE_APP, you ? 0 : GZ_RULE_JOINING_WAS_CONSENT,
                     scope);
            fact32(c, &e, GZ_ACTX_COND_VERSION, s ? s->cond_seen : 0);
            fact8(c, &e, GZ_ACTX_SIGNING, (uint8_t)c->cfg.member_signing);
            e.own = 1;
            return emit(c, &e);
        }
        if (!fld(b, 6, 2, &v)) return GZ_OK;
        uint16_t why = gz_get_u16(v.data);
        if (why == 1) {          /* unready by the person's conditions: a refusal, its saved copy */
            ent_init(c, &e, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_MY_CONDITIONS, scope);
            copy_terms(&e, s);
            copy_conditions(c, &e, s, cond, sizeof cond);
            fit(c, &e, s, NULL);
            signed_fact(c, &e, scope);
        } else {
            int you = why == 2;
            ent_init(c, &e, GZ_ACT_UNREADIED, you ? GZ_WHO_YOU : GZ_WHO_THE_APP, 0, scope);
        }
        fact16(c, &e, GZ_ACTX_REASON, why);
        e.own = 1;
        return emit(c, &e);
    }
    case GZ_REC_LOBBY_ENDED: {
        uint8_t state = fld(b, 4, 1, &v) ? v.data[0] : 0;
        uint16_t reason = fld(b, 6, 2, &v) ? gz_get_u16(v.data) : 0;
        int how = fld(b, 10, 1, &w) ? w.data[0] : -1;
        gz_bytes_t dr;
        if (c->cfg.host) {
            /* The person's cancel; else the host's own end: at the deadline by the lobby's start rule (1, and 5:
             * not funded by it), while paused (2), or a spent budget or a failed round (3). */
            int you = c->act.cmd == GZ_CMD_LOBBY_CANCEL;
            uint8_t rule = you ? 0 : reason == 2 ? GZ_RULE_PAUSE : reason == 3 ? GZ_RULE_FIXED_SAFETY_CHECK : GZ_RULE_START_RULE;
            ent_init(c, &e, GZ_ACT_LOBBY_CANCELLED, you ? GZ_WHO_YOU : GZ_WHO_THE_APP, rule, scope);
        } else if (bracket_find(out, from, GZ_REC_WATCH_DROPPED, scope, &dr)) {
            return GZ_OK;        /* the drop's own entry tells this leave */
        } else if (state == GZ_LOBBY_CANCELLED || state == GZ_LOBBY_FAILED) {
            ent_init(c, &e, GZ_ACT_LOBBY_CANCELLED, GZ_WHO_THE_HOST, 0, scope);
        } else if (how == 1 || how == 2) {
            ent_init(c, &e, GZ_ACT_REMOVED_BY_HOST, GZ_WHO_THE_HOST, 0, scope);
        } else if (how == 3) {   /* the terms refused before any seat (terms.md 7) */
            ent_init(c, &e, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_FIXED_SAFETY_CHECK, scope);
            copy_terms(&e, s);
            copy_conditions(c, &e, s, cond, sizeof cond);
            signed_fact(c, &e, scope);
        } else if (state == 0 && how < 0 && reason == 1) {
            /* The leave by the person's tighter conditions (gz_lobby_member_tighten, the only member leave with
             * reason 1), in the conditions command or later, at a reconnect or a start, from the saved record
             * (cond_apply): always against the person's saved conditions (second review of #186, M1). */
            if (!c->api.have_cond) return gz_c_bug(c, ENG_NODE);
            ent_init(c, &e, GZ_ACT_REFUSED, GZ_WHO_THE_APP, GZ_RULE_MY_CONDITIONS, scope);
            copy_terms(&e, s);
            fit(c, &e, s, &c->api.cond);
            copy_saved_conditions(c, &e);
            signed_fact(c, &e, scope);
        } else if (c->act.cmd == GZ_CMD_API_PAUSE) {
            ent_init(c, &e, GZ_ACT_LEFT, GZ_WHO_THE_APP, GZ_RULE_PAUSE, scope);
        } else if (c->act.cmd == GZ_CMD_LOBBY_LEAVE) {
            ent_init(c, &e, GZ_ACT_LEFT, GZ_WHO_YOU, 0, scope);
        } else {                 /* the app's own leave: a host fault, a stale seat, a bad message */
            gz_bytes_t hf;
            int fault = bracket_find(out, from, GZ_REC_HOST_FAULT, scope, &hf);
            ent_init(c, &e, GZ_ACT_LEFT, GZ_WHO_THE_APP, fault ? GZ_RULE_FIXED_SAFETY_CHECK : 0, scope);
        }
        fact16(c, &e, GZ_ACTX_REASON, reason);
        if (how >= 0) fact8(c, &e, GZ_ACTX_HOW, (uint8_t)how);
        e.own = 1;               /* one end per seat: a lobby joined again ends again */
        return emit(c, &e);
    }
    case GZ_REC_WATCH_DROPPED:
        ent_init(c, &e, GZ_ACT_DROPPED_FOR_ROOM, GZ_WHO_THE_APP, GZ_RULE_WATCH_BUDGET, scope);
        e.own = 1;
        return emit(c, &e);
    case GZ_REC_HOST_FAULT:
        ent_init(c, &e, GZ_ACT_HOST_FAULT_EVIDENCE, GZ_WHO_THE_APP, GZ_RULE_FIXED_SAFETY_CHECK, scope);
        if (fld(b, 4, 1, &v)) fact8(c, &e, GZ_ACTX_FAULT, v.data[0]);
        e.own = 1;
        return emit(c, &e);
    case GZ_REC_LOBBY_OPENED:    /* host: the person's lobby, its terms as opened */
        ent_init(c, &e, GZ_ACT_LOBBY_OPENED, GZ_WHO_YOU, 0, scope);
        (void)fld(b, 4, 0, &e.outer);
        (void)fld(b, 8, 0, &e.current);
        e.own = 1;
        return emit(c, &e);
    case GZ_REC_TERMS_VERSION:   /* host: the person moved the values */
        if (!fld(b, 4, 0, &v)) return GZ_OK;
        ent_init(c, &e, GZ_ACT_VALUES_MOVED, GZ_WHO_YOU, 0, scope);
        e.current = v;
        e.key = key_of(e.kind, scope, v.data, v.len);
        return emit(c, &e);
    case GZ_REC_START_SENT: {    /* host: the ready check, by the start rule or the person's early start */
        int you = c->act.cmd == GZ_CMD_LOBBY_START;
        if (!fld(b, 4, 32, &v)) return GZ_OK;
        ent_init(c, &e, GZ_ACT_READY_CHECK_RUN, you ? GZ_WHO_YOU : GZ_WHO_THE_APP, you ? 0 : GZ_RULE_START_RULE, scope);
        e.key = key_of(e.kind, scope, v.data, 32);
        return emit(c, &e);
    }
    default:
        return GZ_OK;
    }
}

/* The member's partial signatures released (the C7 record): the app signed under the join's consent. */
static gz_status_t round_act(gz_node_t *c, const gz_record_t *r)
{
    gz_bytes_t b = r->bytes, id, op;
    const gz_sign_round_t *rd;
    ent_t e;
    if (c->cfg.host || r->type != GZ_SIGN_REC_EXPOSURE || !fld(b, 2, 32, &id)) return GZ_OK;
    rd = gz_fd_round(c, id.data, NULL);
    ent_init(c, &e, GZ_ACT_SIGNED, GZ_WHO_THE_APP, GZ_RULE_JOINING_WAS_CONSENT, rd ? rd->def.outer_digest : NULL);
    if (fld(b, 6, 36, &op)) {
        fact(c, &e, GZ_ACTX_TXID, op.data, 32);
    }
    fact8(c, &e, GZ_ACTX_SIGNING, (uint8_t)c->cfg.member_signing);
    e.key = key_of(e.kind, NULL, id.data, 32);
    return emit(c, &e);
}

static const gz_fund_factory_t *factory_of(const gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    if (!c->fund_on || !c->fund) return NULL;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &c->fund->fac[i];
        if (x->used && memcmp(x->scope, scope, 32) == 0 && memcmp(x->funding.txid, txid, 32) == 0) return x;
    }
    return NULL;
}

static gz_status_t funding_act(gz_node_t *c, const gz_record_t *r)
{
    gz_bytes_t b = r->bytes, sc, tx, st, h, sb, v;
    const gz_fund_factory_t *x;
    uint8_t d[33];
    ent_t e;
    if (r->type != GZ_FUND_REC_STATUS || !fld(b, 2, 32, &sc) || !fld(b, 4, 32, &tx) || !fld(b, 6, 1, &st)) return GZ_OK;
    x = factory_of(c, sc.data, tx.data);
    switch (st.data[0]) {
    case GZ_FUND_ST_BROADCAST: {   /* host: the funding signed and broadcast, by AUTO or the person's confirm */
        int you = c->act.cmd == GZ_CMD_FUNDING_CONFIRM;
        uint64_t in = 0, total = 0, first = 0;
        ent_init(c, &e, GZ_ACT_FUNDED, you ? GZ_WHO_YOU : GZ_WHO_THE_APP, you ? 0 : GZ_RULE_HOST_FUNDING_AUTO, sc.data);
        fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
        if (x) {
            fact64(c, &e, GZ_ACTX_AMOUNT, x->amount);
            for (size_t k = 0; k < x->n_in && k < GZ_FUND_MAX_INPUTS; k++) in += x->prev[k].amount;
            if (tx_outputs(x->tx, x->tx_len, &total, &first) && in >= total) fact64(c, &e, GZ_ACTX_FEE, in - total);
            fact64(c, &e, GZ_ACTX_FEERATE, x->feerate);
        }
        break;
    }
    case GZ_FUND_ST_ABANDONED:
        if (c->cfg.host && fld(b, 32, 0, &sb) && sb.len) {   /* the spend-back, made by the deadline rule */
            uint64_t total = 0, first = 0;
            ent_init(c, &e, GZ_ACT_FUNDING_SPENT_BACK, GZ_WHO_THE_APP, GZ_RULE_FUNDING_DEADLINE, sc.data);
            if (x && x->sb_len == sb.len && memcmp(x->sb, sb.data, sb.len) == 0) fact(c, &e, GZ_ACTX_TXID, x->sb_txid, 32);
            if (tx_outputs(sb.data, sb.len, &total, &first)) fact64(c, &e, GZ_ACTX_AMOUNT, first);
            if (fld(b, 34, 8, &v)) fact64(c, &e, GZ_ACTX_FEE, gz_get_u64(v.data));
            fact(c, &e, GZ_ACTX_REPLACES, tx.data, 32);
            if (fld(b, 36, 1, &v)) fact8(c, &e, GZ_ACTX_LEVEL, v.data[0]);
            /* one entry per spend-back made: a replacement at a higher level is an act of its own */
            e.key = key_of(e.kind, sc.data, sb.data, sb.len);
            if (fld(b, 8, 4, &h)) fact32(c, &e, GZ_ACTX_HEIGHT, gz_get_u32(h.data));
            return emit(c, &e);
        }
        ent_init(c, &e, GZ_ACT_CREATION_ABANDONED, GZ_WHO_THE_APP, GZ_RULE_FUNDING_DEADLINE, sc.data);
        fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
        break;
    case GZ_FUND_ST_FAILED:        /* host: H1 failed, the plan released, never funded */
        ent_init(c, &e, GZ_ACT_CREATION_ABANDONED, GZ_WHO_THE_APP, GZ_RULE_FIXED_SAFETY_CHECK, sc.data);
        fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
        break;
    case GZ_FUND_ST_LIVE:
    case GZ_FUND_ST_LIVE_LATE:
        ent_init(c, &e, GZ_ACT_FACTORY_LIVE, GZ_WHO_THE_CHAIN, GZ_RULE_CONFIRMATIONS, sc.data);
        fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
        break;
    case GZ_FUND_ST_DEAD:
        ent_init(c, &e, GZ_ACT_CREATION_DEAD, GZ_WHO_THE_CHAIN, 0, sc.data);
        fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
        break;
    default:
        return GZ_OK;
    }
    if (fld(b, 8, 4, &h)) fact32(c, &e, GZ_ACTX_HEIGHT, gz_get_u32(h.data));
    d[0] = st.data[0];
    memcpy(d + 1, tx.data, 32);
    e.key = key_of(e.kind, sc.data, d, 33);
    return emit(c, &e);
}

/* ---- B0-10: the automatic spends (rows 234 and 239; local-api.md 19.2) ---- */

#define ACT_REC_CHAN_SPEND 0x00050016u   /* chan_spend (chanpart.c save_spend) */
#define ACT_SPEND_ITEM     101u          /* its field 9: one penalty judged by the fee cap */

/* The kind, rule and cap facts of one judged spend: a refused one is spend_asked, naming what it would have
 * been; one over the cap names the cap as its rule. */
static void spend_head(gz_node_t *c, ent_t *e, uint8_t kind, uint8_t rule, uint8_t verdict, const uint8_t *scope)
{
    int asked = verdict == GZ_FC_ASK;
    ent_init(c, e, asked ? GZ_ACT_SPEND_ASKED : kind, GZ_WHO_THE_APP, verdict == GZ_FC_WITHIN ? rule : GZ_RULE_FEE_CAP,
             scope);
    fact8(c, e, GZ_ACTX_VERDICT, verdict);
    if (asked) fact8(c, e, GZ_ACTX_SPEND_KIND, kind);
}

/* chan_spend: one entry per penalty judged (field 9), sent or refused; a
 * ladder's further rungs (10.3a: they follow rung 0 and spend the same
 * output, and only one of them can confirm) add none: the entry is rung 0's. */
static gz_status_t chan_act(gz_node_t *c, const gz_record_t *r)
{
    gz_bytes_t v;
    ent_t e;
    gz_status_t st = GZ_OK;
    if (c->cfg.host || r->type != ACT_REC_CHAN_SPEND || gz_rec_find(r->bytes, 9, &v) != 1) return GZ_OK;
    if (v.len % ACT_SPEND_ITEM != 0) return gz_c_bug(c, ENG_NODE);
    for (size_t at = 0; at < v.len && st == GZ_OK; at += ACT_SPEND_ITEM) {
        const uint8_t *x = v.data + at;
        if (x[100] > GZ_FC_ASK) return gz_c_bug(c, ENG_NODE);
        if (at && memcmp(x + 32, x - ACT_SPEND_ITEM + 32, 36) == 0) continue;   /* a further rung of the same ladder */
        spend_head(c, &e, GZ_ACT_OLD_STATE_ANSWERED, GZ_RULE_BREACH_PENALTY, x[100], NULL);
        fact(c, &e, GZ_ACTX_TXID, x, 32);
        fact64(c, &e, GZ_ACTX_AMOUNT, gz_get_u64(x + 68));
        fact64(c, &e, GZ_ACTX_FEE, gz_get_u64(x + 76));
        fact(c, &e, GZ_ACTX_SPENDS, x + 32, 36);
        fact64(c, &e, GZ_ACTX_AT_RISK, gz_get_u64(x + 84));
        fact64(c, &e, GZ_ACTX_FEE_CAP, gz_get_u64(x + 92));
        e.key = key_of(e.kind, NULL, x, 32);
        st = emit(c, &e);
    }
    return st;
}

/* revfca N-3: the automatic spends' entries fit one bracket beside its other entries: a breach's penalties
 * (one channel's spend event), and the started member exits' steps along their paths with a payout and its
 * bump each at one tip (the host's sweeps, one an engine a tip, are fewer). */
_Static_assert(GZ_CHW_MAX_ACT + 16u <= ACT_MAX_BRACKET, "a breach's penalty entries fit one bracket");
_Static_assert(GZ_NODE_MAX_EXITS * (XS_PATH + 2u) + 16u <= ACT_MAX_BRACKET, "one tip's exit spends fit one bracket");

/* exit_spend (exit_engine.h): one entry. A kind this build does not know (a newer build's) writes none. */
static gz_status_t exit_act(gz_node_t *c, const gz_record_t *r)
{
    static const uint8_t KIND[] = {0, GZ_ACT_EXIT_STEP_SENT, GZ_ACT_PAYOUT_SENT, GZ_ACT_FEE_BUMPED, GZ_ACT_HOST_RECOVERY_SWEPT};
    gz_bytes_t b = r->bytes, sc, w, tx, am, fe, cap, vd, ar, tp, ca;
    ent_t e;
    if (r->type != GZ_XE_REC_SPEND) return GZ_OK;
    if (fld(b, 2, 1, &w) && w.data[0] >= sizeof KIND) return GZ_OK;          /* revfcb nit: not this build's */
    if (!fld(b, 0, 32, &sc) || !fld(b, 2, 1, &w) || !w.data[0] || !fld(b, 4, 32, &tx) ||
        !fld(b, 6, 8, &am) || !fld(b, 8, 8, &fe) || !fld(b, 10, 8, &cap) || !fld(b, 12, 1, &vd) ||
        vd.data[0] > GZ_FC_ASK || !fld(b, 14, 8, &ar) || !fld(b, 16, 4, &tp))
        return gz_c_bug(c, ENG_NODE);
    spend_head(c, &e, KIND[w.data[0]], GZ_RULE_EXIT_PROCEDURE, vd.data[0], sc.data);
    fact(c, &e, GZ_ACTX_TXID, tx.data, 32);
    fact64(c, &e, GZ_ACTX_AMOUNT, gz_get_u64(am.data));
    fact64(c, &e, GZ_ACTX_FEE, gz_get_u64(fe.data));
    fact32(c, &e, GZ_ACTX_HEIGHT, gz_get_u32(tp.data));
    fact64(c, &e, GZ_ACTX_AT_RISK, gz_get_u64(ar.data));
    fact64(c, &e, GZ_ACTX_FEE_CAP, gz_get_u64(cap.data));
    if (fld(b, 18, 32, &ca)) fact(c, &e, GZ_ACTX_CARRIES, ca.data, 32);
    e.key = key_of(e.kind, sc.data, tx.data, 32);
    return emit(c, &e);
}

/* The wallet locked (local-api.md 19, 4.10 IL-1): only the program's lock
 * note makes one, an act of its own each time. */
static gz_status_t lock_act(gz_node_t *c)
{
    ent_t e;
    ent_init(c, &e, GZ_ACT_WALLET_LOCKED, c->api.lock_note_who, c->api.lock_note_rule, NULL);
    e.own = 1;
    return emit(c, &e);
}

/* The person's pause or resume (local-api.md 11.3): only the person's own command makes one. */
static gz_status_t api_act(gz_node_t *c, const gz_record_t *r)
{
    gz_bytes_t v, ver;
    ent_t e;
    if (r->type == GZ_RECORD_SETTINGS && c->act.cmd == GZ_CMD_API_LOCK_NOTE) return lock_act(c);
    if (r->type != GZ_RECORD_PAUSE || c->act.cmd != GZ_CMD_API_PAUSE || !fld(r->bytes, 2, 1, &v) ||
        !fld(r->bytes, 8, 4, &ver))
        return GZ_OK;
    ent_init(c, &e, v.data[0] == GZ_PAUSE_OFF ? GZ_ACT_RESUMED : GZ_ACT_PAUSED, GZ_WHO_YOU, 0, NULL);
    e.key = key_of(e.kind, NULL, ver.data, 4);
    return emit(c, &e);
}

gz_status_t gz_act_bracket(gz_node_t *c, size_t from, gz_action_list_t *out)
{
    act_t *a = &c->act;
    gz_status_t st = GZ_OK;
    a->n_bracket = 0;
    for (size_t i = from; i < out->count && st == GZ_OK; i++) {
        if (out->slots[i].kind != GZ_ACTION_SAVE) continue;
        size_t n = out->slots[i].u.save.n_records;
        a->n_recs = 0;
        a->used = 0;
        for (size_t k = 0; k < n && st == GZ_OK; k++) {
            const gz_record_t *r = &out->slots[i].u.save.records[k];
            switch (r->type >> 16) {
            case GZ_AREA_LOBBY: st = lobby_act(c, r, out, from); break;
            case GZ_AREA_ROUND: st = round_act(c, r); break;
            case GZ_AREA_FUNDING: st = funding_act(c, r); break;
            case GZ_AREA_API: st = api_act(c, r); break;
            case GZ_AREA_CHANNEL: st = chan_act(c, r); break;
            case GZ_AREA_EXIT: st = exit_act(c, r); break;
            default: break;
            }
        }
        if (st == GZ_OK && a->n_recs) {
            st = gz_action_list_save_append(out, i, a->recs, a->n_recs);
            if (st != GZ_OK) st = gz_c_bug(c, ENG_NODE);
        }
    }
    a->n_recs = 0;
    a->used = 0;
    return st;
}

/* ---- the start: the entries read back ----------------------------------- */

static int only_fields(gz_bytes_t b, uint32_t known)
{
    size_t at = 0;
    while (at < b.len) {
        uint64_t t, l;
        size_t n = gz_bigsize_get(b.data + at, b.len - at, &t);
        if (!n) return 0;
        at += n;
        n = gz_bigsize_get(b.data + at, b.len - at, &l);
        if (!n || l > b.len - at - n) return 0;
        at += n + (size_t)l;
        if (!(t & 1) && (t >= 32 || !(known & (1u << (t / 2))))) return 0;
    }
    return 1;
}

gz_status_t gz_act_load(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t b = rec->bytes, n, at, k, w, key;
    /* Any kind and any who: a later build's new value (funding_speed_up, a watcher) is still an entry, its number
     * and its key counted; the program shows what it knows and counts the rest (second review of #186, L2). */
    if (!gz_rec_valid(b) || !only_fields(b, 0xffeu) || !fld(b, GZ_ACTF_NUMBER, 8, &n) || !fld(b, GZ_ACTF_AT, 8, &at) ||
        !fld(b, GZ_ACTF_KIND, 1, &k) || !fld(b, GZ_ACTF_WHO, 1, &w) || !fld(b, GZ_ACTF_KEY, 8, &key))
        return GZ_ERR_CORRUPT;
    uint64_t num = gz_get_u64(n.data);
    if (!num || num == UINT64_MAX) return GZ_ERR_CORRUPT;
    if (num >= c->act.next) c->act.next = num + 1;
    if (kind_dedupes(k.data[0])) key_add(&c->act, gz_get_u64(key.data));   /* an own act's key matches nothing */
    if (k.data[0] == GZ_ACT_SIGNED) {
        gz_bytes_t lob;
        if (fld(b, GZ_ACTF_LOBBY, 0, &lob)) signed_add(&c->act, lob.data, lob.len);
        else signed_add(&c->act, NULL, 0);
    }
    return GZ_OK;
}
