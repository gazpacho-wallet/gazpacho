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

static const gz_node_exit_port_t *xs_port(const gz_node_t *c)
{
    return (const gz_node_exit_port_t *)c->cfg.exit_port;
}

gz_status_t gz_xs_init(gz_node_t *c)
{
    const gz_node_exit_port_t *port = xs_port(c);
    c->exit_on = 0;
    c->xs = NULL;
    c->n_exit = 0;
    /* Host only, with a signing engine (its tree and its secp256k1 context); no memory: no engines. */
    if (!c->cfg.host || !c->cfg.exit_mem) return GZ_OK;
    if (!c->sign_on || !c->cfg.secp || !c->cfg.tree_crypto) return GZ_ERR_ARGUMENT;
    if (c->cfg.exit_slots < 1 || c->cfg.exit_slots > GZ_NODE_EXIT_SLOTS) return GZ_ERR_ARGUMENT;
    if (c->cfg.exit_mem_size < gz_node_exit_size(c->cfg.exit_slots)) return GZ_ERR_ARGUMENT;
    if (!port || !port->sweep || !port->hold || !port->take_dest) return GZ_ERR_ARGUMENT;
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

static void xs_key(const xs_slot_t *s, gz_node_exit_key_t *k);

const gz_xe_t *gz_node_exit_engine(const struct gz_node *c, const uint8_t scope[32], gz_node_exit_key_t *key,
                                uint32_t *dest, int *held)
{
    int i;
    const xs_slot_t *s;
    if (key) memset(key, 0, sizeof *key);
    if (dest) *dest = GZ_NODE_EXIT_NO_PIN;
    if (held) *held = 0;
    if (!c || !scope || !c->exit_on || (i = xs_slot_of(c, scope)) < 0) return NULL;
    s = &c->xs->slot[i];
    if (!s->x.have_plan) return NULL;
    if (key) xs_key(s, key);
    if (dest && s->have_dest) *dest = s->dest;
    if (held) *held = s->held;
    return &s->x;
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

/* ---- the port the engines see: the composite's, over the program's (node_exit.h) ------------------- */

static void xs_key(const xs_slot_t *s, gz_node_exit_key_t *k)
{
    memcpy(k->scope, s->scope, 32);
    k->epoch = s->hold.epoch;
    k->key_index = s->hold.key_index;
}

static gz_status_t xs_save1(gz_action_list_t *out, uint32_t type, const uint8_t *bytes, size_t len)
{
    gz_record_t r;
    gz_action_t a;
    memset(&a, 0, sizeof a);
    r.type = type;
    r.bytes.data = bytes;
    r.bytes.len = len;
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

/* exit_destination (exit.md 3.4): 0 scope, 2 the receive index. */
static gz_status_t xs_save_dest(gz_action_list_t *out, const uint8_t scope[32], uint32_t index)
{
    uint8_t buf[64], u[4];
    size_t at = 0;
    gz_put_u32(u, index);
    if (gz_rec_put(buf, sizeof buf, &at, 0, scope, 32) != GZ_OK || gz_rec_put(buf, sizeof buf, &at, 2, u, 4) != GZ_OK)
        return GZ_ERR_NO_SPACE;
    return xs_save1(out, GZ_XS_REC_DEST, buf, at);
}

/* The engine's sweep port: only for a tree the signer holds (fail closed), paying the factory's destination,
 * taken here before its first sweep is signed (exit.md 6.8) and saved ahead of the sweep in the same call. */
static int xs_sweep(void *ctx, const uint8_t scope[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t locktime,
                    uint32_t rate, uint8_t *tx, size_t cap, size_t *tx_len)
{
    xs_slot_t *s = ctx;
    gz_node_t *c = s->c;
    const gz_node_exit_port_t *port = xs_port(c);
    gz_node_exit_key_t k;
    (void)scope;
    *tx_len = 0;
    if (!s->held) return 0;                                                   /* RULE-NODE:EXIT_SWEEP_HELD */
    if (!s->have_dest) {
        uint32_t index = 0;
        gz_status_t st;
        if (!c->xs_out || !port->take_dest(port->ctx, s->scope, &index)) return 0;
        if ((st = xs_save_dest(c->xs_out, s->scope, index)) != GZ_OK) {       /* RULE-NODE:EXIT_DEST_SAVED */
            if (c->xs_out_st == GZ_OK) c->xs_out_st = st;
            return 0;
        }
        s->have_dest = 1;
        s->dest = index;
        s->dest_new = 1;
    }
    xs_key(s, &k);
    return port->sweep(port->ctx, &k, s->dest, in, n, locktime, rate, tx, cap, tx_len);
}

static uint32_t xs_fee(void *ctx)
{
    xs_slot_t *s = ctx;
    const gz_node_exit_port_t *port = xs_port(s->c);
    return port->fee_rate ? port->fee_rate(port->ctx) : 0;
}

/* Slot i's tree given back to the signer, if it holds it (rev2nd181 M2): the signer holds a bounded number of
 * trees for the whole run, so an ended engine, or a slot reused, must not keep one. */
static void xs_release(gz_node_t *c, int i)
{
    xs_slot_t *s = &c->xs->slot[i];
    const gz_node_exit_port_t *port = xs_port(c);
    if (!s->held) return;
    if (port && port->release) port->release(port->ctx, s->scope);          /* RULE-NODE:EXIT_RELEASE */
    s->held = 0;
}

/* Slot i, cleared, for `scope`, its engine made with the composite's port. */
static gz_status_t xs_open(gz_node_t *c, int i, const uint8_t scope[32])
{
    xs_slot_t *s = &c->xs->slot[i];
    gz_xe_port_t p;
    xs_release(c, i);
    xs_clear(c, i);
    s->used = 1;
    s->c = c;
    memcpy(s->scope, scope, 32);
    p.sweep = xs_sweep;
    p.fee_rate = xs_fee;
    p.ctx = s;
    return gz_xe_init(&s->x, scope, &p);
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

/* The build inputs of the tree of proposal p in the host lobby of slot i, as sg_tree builds it (signslot.c). */
static int xs_hold_from(const gz_terms_outer_t *terms, uint32_t epoch, uint32_t key_index, const gz_tree_proposal_t *p,
                        xs_hold_t *h)
{
    gz_tree_params_t prm;
    uint32_t n = (uint32_t)p->n_participants - 1u;
    memset(h, 0, sizeof *h);
    if (gz_tree_params(terms, n, &prm) != GZ_TREE_P_OK || prm.n_levels > GZ_TREE_MAX_LEVELS) return 0;
    h->epoch = epoch;
    h->key_index = key_index;
    memcpy(h->levels, prm.levels, prm.n_levels);
    h->n_levels = (uint8_t)prm.n_levels;
    h->fixed_levels = p->fixed_levels;
    h->n_members = n;
    memcpy(h->host_key, p->participants[0].factory_key, 33);
    for (uint32_t k = 0; k < n; k++) memcpy(h->member_keys[k], p->participants[k + 1].factory_key, 33);
    h->end_height = p->end_height;
    h->tree_feerate = p->tree_feerate;
    h->lstock_csv = p->lstock_delay;
    memcpy(h->funding.txid, p->funding_txid, 32);
    h->funding.vout = p->funding_vout;
    h->funding_amount = p->funding_amount;
    memcpy(h->funding_script, p->funding_script, 34);
    return 1;
}

/* The tree builder's inputs from a hold (pointers into it). */
static void xs_hold_in(const xs_hold_t *h, gz_tree_build_in_t *in)
{
    memset(in, 0, sizeof *in);
    in->levels = h->levels;
    in->n_levels = h->n_levels;
    in->fixed_levels = h->fixed_levels;
    in->n_members = h->n_members;
    in->host_key = h->host_key;
    in->member_keys = (const uint8_t(*)[33])h->member_keys;
    in->end_height = h->end_height;
    in->tree_feerate = h->tree_feerate;
    in->lstock_csv = h->lstock_csv;
    memcpy(in->funding_txid, h->funding.txid, 32);
    in->funding_vout = h->funding.vout;
    in->funding_amount = h->funding_amount;
    memcpy(in->funding_script, h->funding_script, 34);
}

/* exit_hold's bytes (exit.md 3.4). */
static size_t xs_hold_enc(const uint8_t scope[32], const xs_hold_t *h, uint8_t *buf, size_t cap)
{
    uint8_t e[4], ki[4], fx[1], end[4], fr[8], ls[4], op[36], amt[8];
    size_t at = 0;
    int ok;
    gz_put_u32(e, h->epoch);
    gz_put_u32(ki, h->key_index);
    fx[0] = h->fixed_levels;
    gz_put_u32(end, h->end_height);
    gz_put_u64(fr, h->tree_feerate);
    gz_put_u32(ls, h->lstock_csv);
    memcpy(op, h->funding.txid, 32);
    gz_put_u32(op + 32, h->funding.vout);
    gz_put_u64(amt, h->funding_amount);
    ok = gz_rec_put(buf, cap, &at, 0, scope, 32) == GZ_OK && gz_rec_put(buf, cap, &at, 2, e, 4) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 4, ki, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 6, h->levels, h->n_levels) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 8, fx, 1) == GZ_OK && gz_rec_put(buf, cap, &at, 10, h->host_key, 33) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 12, &h->member_keys[0][0], 33u * h->n_members) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 14, end, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 16, fr, 8) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 18, ls, 4) == GZ_OK && gz_rec_put(buf, cap, &at, 20, op, 36) == GZ_OK &&
         gz_rec_put(buf, cap, &at, 22, amt, 8) == GZ_OK && gz_rec_put(buf, cap, &at, 24, h->funding_script, 34) == GZ_OK;
    return ok ? at : 0;
}

static int xs_field(gz_bytes_t r, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(r, type, v) == 1 && (len == 0 || v->len == len);
}

static int xs_hold_dec(gz_bytes_t r, xs_hold_t *h)
{
    gz_bytes_t v;
    memset(h, 0, sizeof *h);
    if (!xs_field(r, 2, 4, &v)) return 0;
    h->epoch = gz_get_u32(v.data);
    if (!xs_field(r, 4, 4, &v)) return 0;
    h->key_index = gz_get_u32(v.data);
    if (!xs_field(r, 6, 0, &v) || v.len < 1 || v.len > GZ_TREE_MAX_LEVELS) return 0;
    memcpy(h->levels, v.data, v.len);
    h->n_levels = (uint8_t)v.len;
    if (!xs_field(r, 8, 1, &v)) return 0;
    h->fixed_levels = v.data[0];
    if (!xs_field(r, 10, 33, &v)) return 0;
    memcpy(h->host_key, v.data, 33);
    if (!xs_field(r, 12, 0, &v) || v.len == 0 || v.len % 33 || v.len / 33 > GZ_SIGN_MAX_PARTICIPANTS - 1) return 0;
    h->n_members = (uint32_t)(v.len / 33);
    memcpy(&h->member_keys[0][0], v.data, v.len);
    if (!xs_field(r, 14, 4, &v)) return 0;
    h->end_height = gz_get_u32(v.data);
    if (!xs_field(r, 16, 8, &v)) return 0;
    h->tree_feerate = gz_get_u64(v.data);
    if (!xs_field(r, 18, 4, &v)) return 0;
    h->lstock_csv = gz_get_u32(v.data);
    if (!xs_field(r, 20, 36, &v)) return 0;
    memcpy(h->funding.txid, v.data, 32);
    h->funding.vout = gz_get_u32(v.data + 32);
    if (!xs_field(r, 22, 8, &v)) return 0;
    h->funding_amount = gz_get_u64(v.data);
    if (!xs_field(r, 24, 34, &v)) return 0;
    memcpy(h->funding_script, v.data, 34);
    return 1;
}

/* Hand slot i's tree to the signer: rebuilt from its hold by the tree rules, and exactly the plan's transactions
 * (count and every txid), else not held (exit.md 6.8, "The signer's tree after a start"). */
static void xs_hold_now(gz_node_t *c, int i)
{
    xs_slot_t *s = &c->xs->slot[i];
    const gz_node_exit_port_t *port = xs_port(c);
    gz_tree_build_in_t in;
    gz_node_exit_key_t k;
    s->held = 0;
    s->hold_tried = 1;
    if (!s->have_hold || !s->x.have_plan) return;
    xs_hold_in(&s->hold, &in);
    if (gz_tree_build(&in, (const gz_tree_crypto_t *)c->cfg.tree_crypto, &c->xs->tree) != GZ_TREE_B_OK) return;
    if (c->xs->tree.n_nodes != s->x.plan.n_nodes) return;                     /* RULE-NODE:EXIT_HOLD_SAME_TREE */
    for (uint16_t j = 0; j < c->xs->tree.n_nodes; j++)
        if (memcmp(c->xs->tree.node[j].txid, s->x.plan.node[j].txid, 32) != 0) return;
    xs_key(s, &k);
    s->held = port->hold(port->ctx, &k, &in, &c->xs->tree, s->have_dest ? s->dest : GZ_NODE_EXIT_NO_PIN) == 1;
}

/* After an engine call: the lines of what the port did (outward, so after the engine's saves). */
static gz_status_t xs_after(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = c->xs_out_st;
    c->xs_out = NULL;
    c->xs_out_st = GZ_OK;
    if (st != GZ_OK) return st;
    for (uint32_t i = 0; i < c->n_exit; i++) {
        xs_slot_t *s = &c->xs->slot[i];
        if (s->dest_new) {
            s->dest_new = 0;
            if ((st = xs_line(c, out, "exit-destination", s->scope, " index=", s->dest)) != GZ_OK) return st;
        }
        if (s->used && s->x.have_plan && s->x.ended && s->held) xs_release(c, (int)i);   /* RULE-NODE:EXIT_RELEASE_ENDED */
        if (s->used && s->x.have_plan && !s->x.ended && s->hold_tried && !s->held && !s->unheld_said) {
            s->unheld_said = 1;
            if ((st = xs_line(c, out, "host_recovery_unheld", s->scope, NULL, 0)) != GZ_OK) return st;
        }
    }
    return GZ_OK;
}

static void xs_before(gz_node_t *c, gz_action_list_t *out)
{
    c->xs_out = out;
    c->xs_out_st = GZ_OK;
}

/* The open hosted lobby slot of `scope`, or -1. */
static int xs_lobby_of(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    if (i < 0 || !c->slots[i].host || c->slots[i].kind != SLOT_KIND_LOBBY) return -1;
    return i;
}

/* The plan of round r, into c->xs->plan, and the tree's build inputs into c->xs->hold: NULL, or a log word for
 * why not. ONE source of the build inputs (exit_hold's contents): `kept`, the inputs the check before funding
 * kept in the waiting slot (rev162 M1), else the open lobby's terms, key slot and the round's proposal. The tree
 * is rebuilt from those inputs and must be the round's, byte for byte. */
static const char *xs_build(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const xs_hold_t *kept)
{
    struct xs_mem *m = c->xs;
    gz_xe_tree_in_t in;
    gz_tree_build_in_t bi;
    gz_xe_plan_err_t e;
    uint32_t n;
    if (!r) return "exit-plan-refused-no-round";
    if (kept) {
        m->hold = *kept;
    } else {
        const gz_tree_proposal_t *p = NULL;
        int i = xs_lobby_of(c, scope);
        if (i < 0) return "exit-plan-refused-no-lobby";
        if (!gz_fd_proposal(c, r, &p) || p->n_participants < 2 || p->n_participants > GZ_SIGN_MAX_PARTICIPANTS)
            return "exit-plan-refused-proposal";
        if (!xs_hold_from(&c->slots[i].lobby.h.terms, c->slots[i].key_epoch, c->slots[i].key_index, p, &m->hold))
            return "exit-plan-refused-tree";
    }
    if (m->hold.n_members < 1 || m->hold.n_members > GZ_SIGN_MAX_PARTICIPANTS - 1) return "exit-plan-refused-proposal";
    xs_hold_in(&m->hold, &bi);
    if (gz_tree_build(&bi, (const gz_tree_crypto_t *)c->cfg.tree_crypto, &m->tree) != GZ_TREE_B_OK)
        return "exit-plan-refused-tree";
    /* The tree the round signed, byte for byte, every transaction with its final signature. */
    if (m->tree.n_nodes != r->def.n_items || m->tree.n_nodes > GZ_SIGN_MAX_ITEMS) return "exit-plan-refused-tree";   /* RULE-NODE:EXIT_SAME_TREE */
    for (uint16_t k = 0; k < m->tree.n_nodes; k++) {
        if (!r->have_final[k] || m->tree.node[k].tx_len != r->def.items[k].tx_len ||
            memcmp(m->tree.node[k].tx, r->def.items[k].tx, r->def.items[k].tx_len) != 0)
            return "exit-plan-refused-tree";
        memcpy(m->sigs[k], r->final_sig[k], 64);
    }
    n = m->hold.n_members;
    for (uint32_t k = 0; k < n; k++) memcpy(m->keys[k], m->hold.member_keys[k], 33);
    memset(&in, 0, sizeof in);
    memcpy(in.scope, scope, 32);
    in.tree = &m->tree;
    in.sigs = (const uint8_t(*)[64])m->sigs;
    in.member_keys = (const uint8_t(*)[33])m->keys;
    in.host_key = m->hold.host_key;
    in.n_members = n;
    in.end_height = m->hold.end_height;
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

/* exit_hold of slot i, appended to out (one save). */
static gz_status_t xs_save_hold(gz_node_t *c, int i, gz_action_list_t *out)
{
    uint8_t buf[1536];
    size_t n;
    if ((n = xs_hold_enc(c->xs->slot[i].scope, &c->xs->slot[i].hold, buf, sizeof buf)) == 0) return gz_c_bug(c, ENG_EXIT);
    return xs_save1(out, GZ_XS_REC_HOLD, buf, n);
}

const char *gz_xs_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, gz_action_list_t *out,
                        gz_status_t *st)
{
    const char *why;
    int i;
    *st = GZ_OK;
    if (!c->exit_on) return "exit-plan-refused-no-engine";                                 /* RULE-NODE:EXIT_NEEDED */
    if (!gz_xs_room(c, scope)) return "exit-plan-refused-slots";                            /* RULE-NODE:EXIT_ROOM_AT_FUNDING */
    if ((i = xs_slot_of(c, scope)) >= 0 && c->xs->slot[i].x.have_plan) return "exit-plan-refused-planned";
    if ((why = xs_build(c, scope, r, NULL)) != NULL) return why;
    if ((i = xs_take(c, scope)) < 0) return "exit-plan-refused-slots";
    /* The plan waits in its slot with the tree's build inputs it was checked with, and those inputs are journaled
     * now, as exit_hold, ahead of everything the funding's signature and broadcast save or send (rev2nd181 M1):
     * the plan at live is rebuilt from them, the lobby open or not and across any restart (rev162 M1). The
     * engine holds no plan yet. */
    if (xs_open(c, i, scope) != GZ_OK) {
        xs_clear(c, i);
        return "exit-plan-refused";
    }
    c->xs->slot[i].hold = c->xs->hold;
    c->xs->slot[i].hold_kept = 1;
    if ((*st = xs_save_hold(c, i, out)) != GZ_OK) {                         /* RULE-NODE:EXIT_HOLD_AT_CHECK */
        xs_clear(c, i);
        return "exit-plan-refused";
    }
    c->xs->slot[i].have_hold = 1;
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
    int i, refused = 0, saved = 0;
    size_t from;
    gz_status_t st;
    if (!c->exit_on) return xs_unplanned(c, scope, "exit-plan-refused-no-engine", out);
    if ((i = xs_slot_of(c, scope)) >= 0 && c->xs->slot[i].x.have_plan) return GZ_OK;   /* already planned (a replay) */
    /* The plan again, on the same bytes: the round that funded this outpoint, from the build inputs its check
     * kept (so a lobby closed since does not leave the factory unplanned; rev162 M1), else the open lobby's
     * (after a restart). They are what exit_hold saves below: one mechanism. */
    if ((why = xs_build(c, scope, xs_round_of(c, scope, funding),
                        i >= 0 && c->xs->slot[i].hold_kept ? &c->xs->slot[i].hold : NULL)) != NULL)   /* RULE-NODE:EXIT_TERMS_KEPT */
        return xs_unplanned(c, scope, why, out);
    if (memcmp(c->xs->plan.funding.txid, funding->txid, 32) != 0 || c->xs->plan.funding.vout != funding->vout)
        return xs_unplanned(c, scope, "exit-plan-refused-funding", out);
    saved = i >= 0 && c->xs->slot[i].have_hold;   /* its exit_hold journaled by the check (rev2nd181 M1) */
    if ((i = xs_take(c, scope)) < 0) return xs_unplanned(c, scope, "exit-plan-refused-slots", out);
    if ((st = xs_open(c, i, scope)) != GZ_OK) return st;
    /* The saves first: they join the funding engine's live record (fundslot.c): the plan, then the tree's build
     * inputs (exit_hold), so that the signer can hold the tree again at every start. */
    from = out->count;
    xs_before(c, out);
    st = gz_xe_set_plan(&c->xs->slot[i].x, &c->xs->plan, out, &refused);   /* RULE-NODE:EXIT_SET_PLAN */
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
    if (refused) {
        xs_clear(c, i);
        return xs_unplanned(c, scope, "exit-plan-refused-set", out);
    }
    {
        xs_slot_t *s = &c->xs->slot[i];
        s->hold = c->xs->hold;
        /* A factory checked by an older build has no exit_hold yet: saved here, in the plan's batch. */
        if (!saved && (st = xs_save_hold(c, i, out)) != GZ_OK) return st;   /* RULE-NODE:EXIT_HOLD_SAVED */
        /* The plan's save is followed by its watch: exit_hold joins it, in order, so that the plan, exit_hold and
         * the funding engine's live record are one batch (journal.md 9.1). */
        if ((st = gz_action_list_merge_saves(out, from, out->count)) != GZ_OK)   /* RULE-NODE:EXIT_HOLD_ONE_BATCH */
            return st == GZ_ERR_NO_SPACE ? gz_c_bug(c, ENG_EXIT) : st;
        s->have_hold = 1;
        xs_hold_now(c, i);
    }
    if ((st = xs_line(c, out, "exit-planned", scope, " auto_from=", gz_xe_auto_begin(&c->xs->slot[i].x.plan))) != GZ_OK)
        return st;
    /* where the build inputs came from: 1 those the check journaled (exit_hold), 0 the open lobby's */
    if ((st = xs_line(c, out, "exit-inputs", scope, " journaled=", (uint64_t)saved)) != GZ_OK) return st;
    if (c->xs->slot[i].held) return xs_line(c, out, "exit-held", scope, NULL, 0);
    xs_before(c, out);
    return xs_after(c, out);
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
        /* A factory's first record is its exit_hold (saved at the check before funding) or, checked by an older
         * build, its plan; a later one of a factory with no slot is damage. */
        if (rec->type != GZ_XE_REC_PLAN && rec->type != GZ_XS_REC_HOLD) return GZ_ERR_CORRUPT;
        if ((i = xs_take(c, v.data)) < 0) {
            /* No room for a waiting factory's inputs: every slot runs an engine or waits for a funding that can
             * still go live, so this one's funding cannot (D33 counted it at its check). Not damage. */
            if (rec->type == GZ_XS_REC_HOLD) return GZ_OK;
            return GZ_ERR_CORRUPT;   /* more unended plans than slots: D33 broken */
        }
        if (xs_open(c, i, v.data) != GZ_OK) return GZ_ERR_CORRUPT;
    }
    if (rec->type == GZ_XS_REC_HOLD) {
        xs_slot_t *s = &c->xs->slot[i];
        /* At most one once planned; before the plan a later check of the same lobby (another attempt) replaces
         * the inputs, as it does in memory. */
        if ((s->have_hold && s->x.have_plan) || !xs_hold_dec(rec->bytes, &s->hold)) return GZ_ERR_CORRUPT;
        s->have_hold = 1;
        s->hold_kept = !s->x.have_plan;   /* before the plan: the inputs the plan at live is built from */
        return GZ_OK;
    }
    if (rec->type == GZ_XS_REC_DEST) {
        xs_slot_t *s = &c->xs->slot[i];
        if (s->have_dest || !xs_field(rec->bytes, 2, 4, &v)) return GZ_ERR_CORRUPT;   /* at most one per factory */
        s->have_dest = 1;
        s->dest = gz_get_u32(v.data);
        if (s->dest != UINT32_MAX && s->dest + 1 > c->xs_dest_next) c->xs_dest_next = s->dest + 1;
        return GZ_OK;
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
    const gz_node_exit_port_t *port = xs_port(c);
    *more = 0;
    /* Before any sweep of this start: the receive floor past every saved destination (rev2nd181 L1). */
    if (!c->xs_floor_told) {
        c->xs_floor_told = 1;
        if (c->xs_dest_next && port && port->dest_floor) port->dest_floor(port->ctx, c->xs_dest_next);   /* RULE-NODE:EXIT_DEST_FLOOR */
    }
    while ((uint32_t)c->xs_resume_at < c->n_exit) {
        xs_slot_t *s = &c->xs->slot[c->xs_resume_at];
        size_t before = out->count;
        int m = 0;
        gz_status_t st;
        if (!xs_running(s)) {
            c->xs_resume_at++;
            continue;
        }
        if (!s->hold_tried) xs_hold_now(c, c->xs_resume_at);   /* once per start, before any sweep */
        xs_before(c, out);
        st = gz_xe_resume(&s->x, out, &m);
        if (st == GZ_OK) st = xs_after(c, out);
        c->xs_out = NULL;
        if (st != GZ_OK) return st;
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
    const gz_node_exit_port_t *port = xs_port(c);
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
    xs_before(c, out);
    st = gz_xe_begin(x, NULL, GZ_XE_WHY_HOST_RECOVER, rate, out, &refused);
    if (st == GZ_OK) st = xs_after(c, out);
    c->xs_out = NULL;
    if (st != GZ_OK) return st;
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
        xs_before(c, out);
        st = gz_xe_handle(&s->x, ev, out);
        if (st == GZ_OK) st = xs_after(c, out);
        c->xs_out = NULL;
        if (st != GZ_OK) return st;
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
