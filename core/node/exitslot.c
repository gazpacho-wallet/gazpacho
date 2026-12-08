/* The host's exit engines in the composite (spec/exit.md 6.8, "The host's
 * recovery in the program"; Slice 1.5 P5 build step 4; INTERIM): core/exit's
 * engine behind the composite's engine interface (area Exit, 0x0007, and its
 * spend_seen records in Watch, 0x0008), one instance per hosted factory, in a
 * few slots in the caller's memory (node.h exit_mem; D22).
 *
 *   THE SLOT INVARIANT (D33). Open hosted lobbies, funded factories that can
 *   still go live, and recoveries not yet ended, each counted once by scope,
 *   never pass the slot count: checked when the host opens a lobby
 *   (lobbyslot.c, 409 exit_slots_full) and again before a funding is signed.
 *
 *   THE PLAN BEFORE FUNDING (D33). Before the host's Funding outcome reaches
 *   its lobby (signslot.c, before H1, which signs in AUTO mode), the plan is
 *   made from the round's signed tree: the tree rebuilt from the lobby's
 *   terms and the saved proposal, compared with the round's items byte for
 *   byte, each final signature verified, the host-side profile derived
 *   (D32). A refusal fails the lobby and drops the funding's plan (released,
 *   Failed): the funding is never signed (rev162 H1). The plan waits in its
 *   slot with the terms it was checked with, so that a lobby closed since
 *   (D33 holds its slot) does not leave the factory unplanned at live
 *   (rev162 M1; memory only until P5 step 5's record).
 *
 *   THE PLAN AT LIVE (exit.md 6.8). The funding engine's Live report
 *   (fundslot.c) saves the plan right after the live record, before any
 *   other action, so the two saves are one batch; from then on the planned
 *   engine watches the funding outpoint and starts by itself (D1). A plan
 *   refused there (it should never be) is counted and logged
 *   `host_recovery_unplanned`; the live record stands.
 *
 *   ROUTING. Tips, watch reports and broadcast results go to every planned
 *   or started engine; each ignores what is not its own. The engines may
 *   BROADCAST (handoff.c). The owed snapshot comes from the configured hook,
 *   else Slice 1.5's "no channels" (D2).
 *
 *   THE RECOVER COMMAND (GZ_CMD_EXIT_RECOVER): gz_xe_begin with reason
 *   host_recover, in the engine's own bracket. The preview's binding and the
 *   local API's records are P5 step 6.
 *
 * THE ENGINE RULE. Nothing a peer, the chain or the person can cause is an
 * error here: a refusal is a refusal, a line, a count. */
#include "internal.h"
#include <string.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

size_t gz_node_exit_size(uint32_t slots)
{
    if (slots < 1 || slots > GZ_NODE_EXIT_SLOTS) return 0;
    return sizeof(struct xs_mem) + (size_t)slots * sizeof(xs_slot_t);
}

static const gz_xe_port_t *xs_port(const gz_node_t *c)
{
    return (const gz_xe_port_t *)c->cfg.exit_port;
}

gz_status_t gz_xs_init(gz_node_t *c)
{
    const gz_xe_port_t *port = xs_port(c);
    c->exit_on = 0;
    c->xs = NULL;
    c->n_exit = 0;
    /* Host only, with a signing engine (its tree and its secp256k1 context); no memory: no engines. */
    if (!c->cfg.host || !c->cfg.exit_mem) return GZ_OK;
    if (!c->sign_on || !c->cfg.secp || !c->cfg.tree_crypto) return GZ_ERR_ARGUMENT;
    if (c->cfg.exit_slots < 1 || c->cfg.exit_slots > GZ_NODE_EXIT_SLOTS) return GZ_ERR_ARGUMENT;
    if (c->cfg.exit_mem_size < gz_node_exit_size(c->cfg.exit_slots)) return GZ_ERR_ARGUMENT;
    if (!port || !port->sweep) return GZ_ERR_ARGUMENT;
    c->xs = (struct xs_mem *)c->cfg.exit_mem;
    memset(c->xs, 0, gz_node_exit_size(c->cfg.exit_slots));
    c->n_exit = c->cfg.exit_slots;
    c->exit_on = 1;
    return GZ_OK;
}

static gz_status_t xs_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope, const char *k,
                           uint64_t v)
{
    char line[160];
    size_t at = 0;
    static const char H[] = "0123456789abcdef";
    for (const char *p = what; *p && at < 80; p++) line[at++] = *p;
    if (scope) {
        for (const char *p = " scope="; *p; p++) line[at++] = *p;
        for (int i = 0; i < 4; i++) { line[at++] = H[scope[i] >> 4]; line[at++] = H[scope[i] & 15]; }
    }
    if (k) {
        char num[24];
        int n = 0;
        for (const char *p = k; *p && at < 120; p++) line[at++] = *p;
        do num[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 20);
        while (n) line[at++] = num[--n];
    }
    line[at] = 0;
    return np_log(c, out, line);
}

/* ---- the slots -------------------------------------------------------------- */

static int same32(const uint8_t *a, const uint8_t *b)
{
    return memcmp(a, b, 32) == 0;
}

/* The slot of `scope` (planned, started, ended, or a plan waiting for its funding), or -1. */
static int xs_slot_of(const gz_node_t *c, const uint8_t scope[32])
{
    for (uint32_t i = 0; i < c->n_exit; i++)
        if (c->xs->slot[i].used && same32(c->xs->slot[i].scope, scope)) return (int)i;
    return -1;
}

gz_xe_t *gz_xs_find(gz_node_t *c, const uint8_t scope[32])
{
    int i = c && c->exit_on ? xs_slot_of(c, scope) : -1;
    return i < 0 ? NULL : &c->xs->slot[i].x;
}

/* A slot that holds an engine still to follow its factory: planned or started, not ended. */
static int xs_running(const xs_slot_t *s)
{
    return s->used && s->x.have_plan && !s->x.ended;
}

/* The scopes D33 counts, each once, into `set` (at most `cap`); their number. */
static size_t xs_scopes(const gz_node_t *c, const uint8_t (**set)[32], size_t cap)
{
    size_t n = 0;
#define XS_ADD(sc)                                                     \
    do {                                                               \
        const uint8_t *s_ = (sc);                                      \
        size_t k_ = 0;                                                 \
        while (k_ < n && !same32(*set[k_], s_)) k_++;                  \
        if (k_ == n && n < cap) set[n++] = (const uint8_t (*)[32])s_;  \
    } while (0)
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++) {
        const slot_t *s = &c->slots[i];
        if (s->state == SLOT_OPEN && s->kind == SLOT_KIND_LOBBY && s->host) XS_ADD(s->scope);   /* RULE-NODE:EXIT_COUNT_LOBBY */
    }
    if (c->fund_on)
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
            const gz_fund_factory_t *f = &c->fund->fac[k];
            /* A funding that can still go live: planned, awaiting, broadcast, or abandoned with its
             * spend-back not yet the end of it (only Dead, Failed or Live end its count here). */
            if (!f->used || f->state == GZ_FUND_ST_LIVE || f->state == GZ_FUND_ST_LIVE_LATE ||
                f->state == GZ_FUND_ST_DEAD || f->state == GZ_FUND_ST_FAILED)
                continue;
            XS_ADD(f->scope);                                                                     /* RULE-NODE:EXIT_COUNT_FUNDED */
        }
    if (c->exit_on)
        for (uint32_t i = 0; i < c->n_exit; i++)
            if (xs_running(&c->xs->slot[i])) XS_ADD(c->xs->slot[i].scope);                      /* RULE-NODE:EXIT_COUNT_RUNNING */
#undef XS_ADD
    return n;
}

#define XS_MAX_SCOPES (GZ_NODE_MAX_SLOTS + GZ_FUND_MAX_FACTORIES + GZ_NODE_EXIT_SLOTS + 1)

int gz_xs_room(const gz_node_t *c, const uint8_t *scope)
{
    const uint8_t (*set[XS_MAX_SCOPES])[32];
    size_t n;
    if (!c->exit_on) return 0;                                   /* no engine: no room (fail closed) */
    n = xs_scopes(c, set, XS_MAX_SCOPES);
    if (scope) {
        for (size_t k = 0; k < n; k++)
            if (same32(*set[k], scope)) return n <= c->n_exit;  /* already counted */
    }
    return n + 1 <= c->n_exit;                                   /* RULE-NODE:EXIT_ROOM */
}

/* A slot for `scope`: its own, else a free one, an ended engine's, or a waiting plan's whose
 * factory can no longer go live (its scope no longer counted). -1 if none. */
static int xs_take(gz_node_t *c, const uint8_t scope[32])
{
    const uint8_t (*set[XS_MAX_SCOPES])[32];
    size_t n;
    int i = xs_slot_of(c, scope);
    if (i >= 0) return i;
    for (uint32_t k = 0; k < c->n_exit; k++)
        if (!c->xs->slot[k].used) return (int)k;
    for (uint32_t k = 0; k < c->n_exit; k++)
        if (c->xs->slot[k].x.have_plan && c->xs->slot[k].x.ended) return (int)k;
    n = xs_scopes(c, set, XS_MAX_SCOPES);
    for (uint32_t k = 0; k < c->n_exit; k++) {
        const xs_slot_t *s = &c->xs->slot[k];
        size_t j = 0;
        if (s->x.have_plan) continue;
        while (j < n && !same32(*set[j], s->scope)) j++;
        if (j == n) return (int)k;
    }
    return -1;
}

static void xs_clear(gz_node_t *c, int i)
{
    memset(&c->xs->slot[i], 0, sizeof c->xs->slot[i]);
}

/* ---- the plan ------------------------------------------------------------------ */

/* The engine's verifier (exit_engine.h): a signed one-input tree transaction, its one witness item a
 * 64-byte BIP 340 signature (SIGHASH_DEFAULT, key path), over the BIP 341 message for (amount, script). */
static int xs_verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    gz_node_t *c = ctx;
    secp256k1_xonly_pubkey pk;
    uint8_t msg[32];
    size_t ul = 0;
    int had = 0;
    const uint8_t *w;
    if (script[0] != 0x51 || script[1] != 0x20 || len < 4u + 66u) return 0;
    /* The witness read from the end: right for a one-input transaction whose witness is one 64-byte item (a
     * tree node, key path), the only kind the plan verifies; gz_xe_strip_witness below fails anything else
     * that does not parse (rev162 L5). */
    w = tx + len - 4u - 66u;
    if (w[0] != 0x01 || w[1] != 0x40) return 0;                  /* one item, 64 bytes, before the lock time */
    if (!gz_xe_strip_witness(tx, len, c->xs->work, sizeof c->xs->work, &ul, &had) || !had) return 0;
    if (!gz_tx_sighash1(c->xs->work, ul, amount, script, 34, msg)) return 0;
    if (!secp256k1_xonly_pubkey_parse((const secp256k1_context *)c->cfg.secp, &pk, script + 2)) return 0;
    return secp256k1_schnorrsig_verify((const secp256k1_context *)c->cfg.secp, w + 2, msg, 32, &pk);   /* RULE-NODE:EXIT_VERIFY */
}

/* The host's Complete round of `scope` whose funding is `funding` (NULL: any). */
static const gz_sign_round_t *xs_round_of(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    if (!c->sign_on) return NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE || !same32(r->def.outer_digest, scope)) continue;
        if (funding && (!same32(r->def.funding_txid, funding->txid) || r->def.funding_vout != funding->vout)) continue;
        if (r->state == GZ_SIGN_ROUND_COMPLETE || r->state == GZ_SIGN_ROUND_DONE) return r;   /* the host's signed rounds */
    }
    return NULL;
}

/* The open hosted lobby's terms of `scope`, or NULL. */
static const gz_terms_outer_t *xs_lobby_terms(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    if (i < 0 || !c->slots[i].host || c->slots[i].kind != SLOT_KIND_LOBBY) return NULL;
    return &c->slots[i].lobby.h.terms;
}

/* The plan of round r under `terms`, into c->xs->plan: NULL, or a log word for why not. The proposal is decoded
 * into the composite's shared c->fd_prop (fundslot.c): p points there until the next decode. */
static const char *xs_build(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const gz_terms_outer_t *terms)
{
    struct xs_mem *m = c->xs;
    const gz_tree_proposal_t *p = NULL;
    gz_xe_tree_in_t in;
    gz_xe_plan_err_t e;
    uint32_t n;
    if (!r) return "exit-plan-refused-no-round";
    if (!terms) return "exit-plan-refused-no-lobby";
    if (!gz_fd_proposal(c, r, &p) || p->n_participants < 2 || p->n_participants > GZ_SIGN_MAX_PARTICIPANTS)
        return "exit-plan-refused-proposal";
    if (!gz_sg_tree(c, terms, p, &m->tree)) return "exit-plan-refused-tree";
    /* The tree the round signed, byte for byte, every transaction with its final signature. */
    if (m->tree.n_nodes != r->def.n_items || m->tree.n_nodes > GZ_SIGN_MAX_ITEMS) return "exit-plan-refused-tree";   /* RULE-NODE:EXIT_SAME_TREE */
    for (uint16_t k = 0; k < m->tree.n_nodes; k++) {
        if (!r->have_final[k] || m->tree.node[k].tx_len != r->def.items[k].tx_len ||
            memcmp(m->tree.node[k].tx, r->def.items[k].tx, r->def.items[k].tx_len) != 0)
            return "exit-plan-refused-tree";
        memcpy(m->sigs[k], r->final_sig[k], 64);
    }
    n = (uint32_t)p->n_participants - 1u;
    for (uint32_t k = 0; k < n; k++) memcpy(m->keys[k], p->participants[k + 1].factory_key, 33);
    memset(&in, 0, sizeof in);
    memcpy(in.scope, scope, 32);
    in.tree = &m->tree;
    in.sigs = (const uint8_t(*)[64])m->sigs;
    in.member_keys = (const uint8_t(*)[33])m->keys;
    in.host_key = p->participants[0].factory_key;
    in.n_members = n;
    in.end_height = p->end_height;
    in.c = gz_exit_signet();
    in.verify = xs_verify;
    in.verify_ctx = c;
    /* The owed snapshot, failing closed (D2): the configured hook, else "no channels". */
    gz_xe_owed_snapshot(c->cfg.exit_owed ? c->cfg.exit_owed : gz_xe_owed_no_channels, c->cfg.exit_owed_ctx, n, m->owed);
    e = gz_xe_plan_host(&in, m->owed, &m->plan);
    switch (e) {
    case GZ_XE_PLAN_OK: return NULL;
    case GZ_XE_PLAN_PAYOUT_TREE: return "exit-plan-refused-payout-tree";
    case GZ_XE_PLAN_BAD_SIGNATURE: return "exit-plan-refused-signature";
    case GZ_XE_PLAN_BAD_TREE: return "exit-plan-refused-bad-tree";
    default: return "exit-plan-refused";
    }
}

const char *gz_xs_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r)
{
    const char *why;
    const gz_terms_outer_t *terms;
    int i;
    if (!c->exit_on) return "exit-plan-refused-no-engine";                                 /* RULE-NODE:EXIT_NEEDED */
    if (!gz_xs_room(c, scope)) return "exit-plan-refused-slots";                            /* RULE-NODE:EXIT_ROOM_AT_FUNDING */
    if ((i = xs_slot_of(c, scope)) >= 0 && c->xs->slot[i].x.have_plan) return "exit-plan-refused-planned";
    terms = xs_lobby_terms(c, scope);
    if ((why = xs_build(c, scope, r, terms)) != NULL) return why;
    if ((i = xs_take(c, scope)) < 0) return "exit-plan-refused-slots";
    /* The plan waits in its slot with the terms it was checked with (memory; rev162 M1): the plan at live is
     * rebuilt from them, the lobby open or not. The engine holds no plan yet. */
    xs_clear(c, i);
    c->xs->slot[i].used = 1;
    memcpy(c->xs->slot[i].scope, scope, 32);
    c->xs->slot[i].terms = *terms;
    c->xs->slot[i].have_terms = 1;
    if (gz_xe_init(&c->xs->slot[i].x, scope, xs_port(c)) != GZ_OK) {
        xs_clear(c, i);
        return "exit-plan-refused";
    }
    return NULL;
}

static gz_status_t xs_unplanned(gz_node_t *c, const uint8_t scope[32], const char *why, gz_action_list_t *out)
{
    gz_status_t st;
    c->xs_unplanned++;
    if ((st = xs_line(c, out, "host_recovery_unplanned", scope, NULL, 0)) != GZ_OK) return st;
    return why ? xs_line(c, out, why, scope, NULL, 0) : GZ_OK;
}

gz_status_t gz_xs_live(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding, gz_action_list_t *out)
{
    const char *why;
    const gz_terms_outer_t *terms;
    int i, refused = 0;
    gz_status_t st;
    if (!c->exit_on) return xs_unplanned(c, scope, "exit-plan-refused-no-engine", out);
    if ((i = xs_slot_of(c, scope)) >= 0 && c->xs->slot[i].x.have_plan) return GZ_OK;   /* already planned (a replay) */
    /* The plan again, on the same bytes: the round that funded this outpoint, under the terms its check saw
     * (kept in the waiting slot, so a lobby closed since does not leave the factory unplanned; rev162 M1),
     * else the open lobby's (after a restart). */
    terms = i >= 0 && c->xs->slot[i].have_terms ? &c->xs->slot[i].terms : xs_lobby_terms(c, scope);   /* RULE-NODE:EXIT_TERMS_KEPT */
    if ((why = xs_build(c, scope, xs_round_of(c, scope, funding), terms)) != NULL) return xs_unplanned(c, scope, why, out);
    if (memcmp(c->xs->plan.funding.txid, funding->txid, 32) != 0 || c->xs->plan.funding.vout != funding->vout)
        return xs_unplanned(c, scope, "exit-plan-refused-funding", out);
    if ((i = xs_take(c, scope)) < 0) return xs_unplanned(c, scope, "exit-plan-refused-slots", out);
    xs_clear(c, i);
    c->xs->slot[i].used = 1;
    memcpy(c->xs->slot[i].scope, scope, 32);
    if ((st = gz_xe_init(&c->xs->slot[i].x, scope, xs_port(c))) != GZ_OK) return st;
    /* The save first: it joins the funding engine's live record (fundslot.c). */
    if ((st = gz_xe_set_plan(&c->xs->slot[i].x, &c->xs->plan, out, &refused)) != GZ_OK) return st;   /* RULE-NODE:EXIT_SET_PLAN */
    if (refused) {
        xs_clear(c, i);
        return xs_unplanned(c, scope, "exit-plan-refused-set", out);
    }
    return xs_line(c, out, "exit-planned", scope, " auto_from=", gz_xe_auto_begin(&c->xs->slot[i].x.plan));
}

/* ---- the engine interface ------------------------------------------------------- */

gz_status_t gz_xs_load(gz_node_t *c, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_bytes_t v;
    int i;
    if (!c->exit_on) return GZ_ERR_CORRUPT;
    if (!gz_rec_valid(rec->bytes) || gz_rec_find(rec->bytes, 0, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    i = xs_slot_of(c, v.data);
    if (i < 0) {
        /* A factory's first record is its plan; a later one of a factory with no slot is damage. */
        if (rec->type != GZ_XE_REC_PLAN) return GZ_ERR_CORRUPT;
        if ((i = xs_take(c, v.data)) < 0) return GZ_ERR_CORRUPT;   /* more unended plans than slots: D33 broken */
        xs_clear(c, i);
        c->xs->slot[i].used = 1;
        memcpy(c->xs->slot[i].scope, v.data, 32);
        if (gz_xe_init(&c->xs->slot[i].x, v.data, xs_port(c)) != GZ_OK) return GZ_ERR_CORRUPT;
    }
    return gz_xe_load(&c->xs->slot[i].x, rec, at);
}

static gz_status_t xs_ops_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    return gz_xs_load((gz_node_t *)e, rec, at);
}

/* One slot a call: each engine sends again what it had sent and sets its watches (exit.md 6.8). */
static gz_status_t xs_ops_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    *more = 0;
    while ((uint32_t)c->xs_resume_at < c->n_exit) {
        xs_slot_t *s = &c->xs->slot[c->xs_resume_at];
        size_t before = out->count;
        int m = 0;
        gz_status_t st;
        if (!xs_running(s)) {
            c->xs_resume_at++;
            continue;
        }
        if ((st = gz_xe_resume(&s->x, out, &m)) != GZ_OK) return st;
        if (!m) c->xs_resume_at++;
        if (m || out->count > before) {
            *more = (uint32_t)c->xs_resume_at < c->n_exit;
            return GZ_OK;
        }
    }
    return GZ_OK;
}

static gz_status_t xs_recover(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t sc, rv;
    const gz_xe_port_t *port = xs_port(c);
    uint32_t rate = 0;
    int i, refused = 0, fr;
    gz_xe_t *x;
    gz_status_t st;
    const char *err = NULL;
    if (gz_rec_find(cmd, 12, &sc) != 1 || sc.len != 32) return np_command_result(out, cmd, 400, "bad_request");
    if ((fr = gz_rec_find(cmd, 14, &rv)) < 0 || (fr == 1 && rv.len != 4)) return np_command_result(out, cmd, 400, "bad_request");
    if (fr == 1) rate = gz_get_u32(rv.data);
    i = xs_slot_of(c, sc.data);
    if (i < 0 || !c->xs->slot[i].x.have_plan) return np_command_result(out, cmd, 404, "no_recovery_plan");
    x = &c->xs->slot[i].x;
    if (x->ended) return np_command_result(out, cmd, 409, "nothing_to_recover");          /* RULE-NODE:RECOVER_ENDED */
    if (x->started) return np_command_result(out, cmd, 409, "not_yet");                    /* RULE-NODE:RECOVER_STARTED */
    if (!rate && port->fee_rate) rate = port->fee_rate(port->ctx);
    if (!rate) rate = GZ_XE_RATE_DEFAULT;
    if ((st = gz_xe_begin(x, NULL, GZ_XE_WHY_HOST_RECOVER, rate, out, &refused)) != GZ_OK) return st;
    switch (refused) {
    case 0: break;
    case GZ_XE_REFUSED_NO_TIP: err = "chain_in_doubt"; break;
    case GZ_XE_REFUSED_PROFILE: err = "payout_tree"; break;
    case GZ_XE_REFUSED_STARTED: err = "not_yet"; break;
    default: err = "no_recovery_plan"; break;
    }
    if (err) return np_command_result(out, cmd, refused == GZ_XE_REFUSED_NO_PLAN ? 404 : 409, err);
    if ((st = xs_line(c, out, "host_recovery_started", sc.data, " rate=", rate)) != GZ_OK) return st;
    return np_command_result(out, cmd, 202, NULL);
}

static gz_status_t xs_ops_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    if (ev->kind == GZ_EVENT_USER_COMMAND) {
        gz_bytes_t v;
        uint16_t code = 0;
        if (gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
        if (code == GZ_CMD_EXIT_RECOVER) return xs_recover(c, ev->u.user.bytes, out);
        return np_command_result(out, ev->u.user.bytes, 400, "bad_request");
    }
    if (ev->kind != GZ_EVENT_CHAIN) return GZ_OK;
    /* Every engine with a plan: each takes its own reports and drops the rest (exit_engine.c). */
    for (uint32_t i = 0; i < c->n_exit; i++) {
        xs_slot_t *s = &c->xs->slot[i];
        int was_ended = s->x.ended;
        if (!xs_running(s)) continue;
        if ((st = gz_xe_handle(&s->x, ev, out)) != GZ_OK) return st;
        if (!was_ended && s->x.ended && (st = xs_line(c, out, "host_recovery_done", s->scope, " how=", s->x.ended_how)) != GZ_OK)
            return st;
    }
    return GZ_OK;
}

static const gz_engine_ops_t XS_OPS = {
    GZ_AREA_EXIT, xs_ops_load, xs_ops_resume, xs_ops_handle,
    GZ_NODE_EXIT_SLOTS * XS_STEP_ACTIONS, GZ_NODE_EXIT_SLOTS * XS_STEP_BYTES, 0,
};

const gz_engine_ops_t *gz_xs_ops(void)
{
    return &XS_OPS;
}

gz_status_t gz_xs_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_event_t ev;
    gz_status_t st;
    (void)code;
    if (!c->exit_on) {
        if ((st = gz_c_node_bracket_begin(c, out)) != GZ_OK) return st;
        if ((st = np_command_result(out, cmd, 503, "exit_unavailable")) != GZ_OK) return st;
        return gz_c_node_bracket_end(c, out);
    }
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes = cmd;
    return gz_c_bracket(c, ENG_EXIT, &ev, out);
}
