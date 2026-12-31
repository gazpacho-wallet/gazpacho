/* A two-party simulator for the channel engine (SL2-B4a1, SL2-B4a2): the
 * host's and the member's engines, each with its signer (ch_world.h), a
 * journal per side (every saved batch kept, in order), a message queue per
 * direction, and crashes: a side stops before any action of a call, loses
 * its memory (engine and signer: every secret nonce), and restarts from its
 * journal's last batch. Every helper is static inline. */
#ifndef GZ_TEST_CHANNEL_SIM_CHANNEL_H
#define GZ_TEST_CHANNEL_SIM_CHANNEL_H

#include "gazpacho/channel_engine.h"
#include "ch_world.h"

#define SIM_MAX_SAVES 512
#define SIM_QUEUE 64

typedef struct {
    uint32_t records;
    gz_che_persist_t snap;
    uint64_t s3_n, s4_id;
    uint8_t s3_secret[32], s4_preimage[32];
} sim_save_t;

/* A penalty-file entry (S3): the revoked host commitment's number, the
 * state the member co-signed for it (S1), its txid and its HTLC
 * transactions' txids, and every signed penalty. */
typedef struct {
    uint64_t n;
    gz_ch_state_t state;
    uint8_t txid[32];
    uint32_t n_htlc_txid;
    uint8_t htlc_txid[GZ_CH_MAX_HTLC][32];
    uint32_t count;
    gz_ch_penalty_signed_t pen[GZ_CH_MAX_PENALTY];
} sim_pf_t;
#define SIM_MAX_PF 64

typedef struct {
    gz_che_msg_t m[SIM_QUEUE];
    uint32_t head, tail;
} sim_q_t;

typedef struct sim_node sim_node_t;
struct sim_node {
    chw_party_t *party;
    gz_che_t *e;
    gz_che_config_t cfg;
    sim_save_t *saves;
    uint32_t n_saves;
    sim_q_t in;                      /* messages to this node */
    sim_node_t *peer;
    /* a crash: before the action numbered `crash_at` (counting every action
     * this node executes), it stops; -1 never */
    long crash_at, acts;
    int gate_answer;                 /* what this node's gate callback answers (sim_gate) */
    int crashed, restarts;
    /* a program that restarts the engine and never tells it the chain (qr197 M1) */
    int forget_env;
    /* the guard record's revoked_high (safety-rule.md R6), from S3 */
    uint64_t guard;
    /* the member's penalty file, from S3 */
    sim_pf_t *pf;
    uint32_t n_pf;
    /* every message this node sent, for transcript checks */
    gz_che_msg_t sent[SIM_MAX_SAVES];
    uint32_t n_sent;
};

typedef struct {
    chw_t w;
    sim_node_t host, member;
    gz_che_out_t out;                /* the current call's actions */
    gz_che_ladder_t j1;              /* J-1: out.j1's storage, the claim ladder of a release */
    /* the member's counting copy acknowledges every record entry at once
     * (L5, L9); a test of those limits turns it off and sets the engine's
     * environment itself */
    int auto_ack;
} sim_t;

/* ---- the signer port over signer_channel.h ---- */

/* Bind from a saved state, as the node does (chanpart.c activate; A5: the
 * last states and secrets the signer proves). */
static inline gz_sg_err_t sim_bind(chw_t *w, chw_party_t *p, const gz_che_persist_t *last)
{
    gz_ch_paid_t paid[GZ_CHE_MAX_UPD], prev_paid[GZ_CHE_MAX_UPD];
    gz_sg_ch_bind_t b;
    memset(&b, 0, sizeof b);
    b.own_completed = b.other_signed = GZ_SG_CH_NONE;
    if (last) {
        b.own_completed = last->own_n;
        b.other_signed = last->other_n;
        memcpy(b.other_txid, last->other_txid, 32);
        if (last->own_n != GZ_CHE_NONE) {
            b.own_state = &last->own_state;
            b.own_sig = last->own_sig;
        }
        if (last->other_n != GZ_CHE_NONE) {
            b.other_state = &last->other_state;
            b.prev_state = &last->prev_state;
            b.prev_txid = last->prev_txid;
        }
        b.n_paid = gz_che_paid_between(last, 0, paid);
        b.paid = paid;
        b.n_prev_paid = gz_che_paid_between(last, 1, prev_paid);
        b.prev_paid = prev_paid;
    }
    return chw_bind_from(w, p, &b);
}

static inline int simp_vnonce(void *c, uint64_t n, uint8_t pub[66])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_vnonce(p->sg, p->h, n, pub);
}
static inline int simp_sign_other(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid,
                                  uint32_t n_paid, const uint8_t vn[66], gz_che_signed_t *out)
{
    chw_party_t *p = c;
    static gz_sg_ch_signed_t s;
    int r = (int)gz_sg_ch_sign_other(p->sg, p->h, st, n, paid, n_paid, vn, &s);
    memset(out, 0, sizeof *out);
    if (r == 0) {
        memcpy(out->psig, s.psig, sizeof out->psig);
        memcpy(out->txid, s.txid, 32);
        out->n_htlc = s.n_htlc;
        memcpy(out->htlc_txid, s.htlc_txid, sizeof out->htlc_txid);
        memcpy(out->htlc_sig, s.htlc_sig, sizeof out->htlc_sig);
    }
    return r;
}
static inline int simp_complete(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid,
                                uint32_t n_paid, const uint8_t psig[98], uint8_t sig[64], uint8_t txid[32])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_complete(p->sg, p->h, st, n, paid, n_paid, psig, sig, txid);
}
static inline int simp_check(void *c, const uint8_t pt[33], const uint8_t sec[32])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_check_secret(p->sg, pt, sec);
}
static inline int simp_point(void *c, uint64_t n, uint8_t pt[33])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_point(p->sg, p->h, n, pt);
}
static inline int simp_msecret(void *c, uint64_t n, uint8_t s[32])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_member_secret(p->sg, p->h, n, s);
}
static inline int simp_hsecret(void *c, uint8_t s[32], uint8_t pt[33])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_host_secret(p->sg, s, pt);
}

static inline int simp_rollback(void *c, uint64_t n, const uint8_t prev[32])
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_rollback(p->sg, p->h, n, prev);
}

static inline int simp_penalties(void *c, const gz_ch_state_t *st, const uint8_t secret[32],
                                 gz_ch_penalty_signed_t *out, uint32_t *n)
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_penalties(p->sg, p->h, st, secret, out, n);
}

/* J-1: the claim ladder (gz_sg_ch_claims), each rung copied out */
static inline int simp_claims(void *c, const gz_ch_state_t *st, uint64_t n, uint32_t htlc, const uint8_t secret[32],
                              gz_che_rung_t *out, uint32_t *count)
{
    static gz_sg_ch_claim_t cl[GZ_CH_CLAIM_MAX_RUNGS];
    chw_party_t *p = c;
    uint32_t k = 0, i;
    int r = (int)gz_sg_ch_claims(p->sg, p->h, st, n, htlc, secret, cl, &k);
    *count = 0;
    for (i = 0; r == 0 && i < k; i++) {
        if (cl[i].len > GZ_CHE_RUNG_RAW) return -1;
        out[i].len = cl[i].len;
        memcpy(out[i].raw, cl[i].raw, cl[i].len);
    }
    if (r == 0) *count = k;
    return r;
}

static inline int simp_drop(void *c)
{
    chw_party_t *p = c;
    return (int)gz_sg_ch_drop_nonces(p->sg, p->h);
}

/* The simulator's own zero-balance gate (the engine credits nothing without
 * one): it answers what the test set, for every amount. */
static inline int sim_gate(void *c, uint64_t owed_held, uint64_t owed_new)
{
    (void)owed_held;
    (void)owed_new;
    return ((const sim_node_t *)c)->gate_answer;
}

static inline void sim_cfg(sim_t *s, sim_node_t *nd, gz_ch_side_t role, int gate)
{
    memset(&nd->cfg, 0, sizeof nd->cfg);
    nd->cfg.role = role;
    chw_state(&s->w, &nd->cfg.base, 0);
    nd->cfg.base.claim_delay = 144;   /* D, named as a factory's terms name it: the engine takes no 0 from a factory */
    nd->cfg.gate_passed = gate;
    nd->gate_answer = gate;
    nd->cfg.gate = sim_gate;
    nd->cfg.gate_ctx = nd;
    nd->cfg.ctx = s->w.ctx;
    nd->cfg.signer.ctx = nd->party;
    nd->cfg.signer.vnonce = simp_vnonce;
    nd->cfg.signer.sign_other = simp_sign_other;
    nd->cfg.signer.complete = simp_complete;
    nd->cfg.signer.check_secret = simp_check;
    nd->cfg.signer.point = simp_point;
    nd->cfg.signer.member_secret = simp_msecret;
    nd->cfg.signer.host_pcs = simp_hsecret;
    nd->cfg.signer.rollback = simp_rollback;
    nd->cfg.signer.drop_nonces = simp_drop;
    nd->cfg.signer.penalties = simp_penalties;
    nd->cfg.signer.claims = simp_claims;
    nd->cfg.balance_cap = s->w.cap;   /* the signers' (A5) */
    nd->cfg.tree_rate = 100;   /* R: 0.1 sat/vB */
    nd->cfg.host_stop_credit = 1000000;   /* L8: far off; the tip stays 0 */
    nd->cfg.min_expiry_delta = 40;
    nd->cfg.fee_ceiling = 1000000;   /* CN-15: 1,000 sat/vB */
    nd->cfg.chan_index = CHW_C;
    memcpy(nd->cfg.payout_script, s->w.payout, 34);
    nd->cfg.payout_len = 34;
}

static inline int sim_init(sim_t *s, const secp256k1_context *ctx, int gate_host, int gate_member)
{
    memset(s, 0, sizeof *s);
    if (!chw_init(&s->w, ctx)) return 0;
    s->host.party = &s->w.host;
    s->member.party = &s->w.member;
    s->host.peer = &s->member;
    s->member.peer = &s->host;
    s->host.crash_at = s->member.crash_at = -1;
    s->out.j1 = &s->j1;
    s->host.guard = s->member.guard = GZ_CHE_NONE;
    s->host.e = calloc(1, sizeof(gz_che_t));
    s->member.e = calloc(1, sizeof(gz_che_t));
    s->host.saves = calloc(SIM_MAX_SAVES, sizeof(sim_save_t));
    s->member.saves = calloc(SIM_MAX_SAVES, sizeof(sim_save_t));
    s->member.pf = calloc(SIM_MAX_PF, sizeof(sim_pf_t));
    if (!s->host.e || !s->member.e || !s->host.saves || !s->member.saves || !s->member.pf) return 0;
    sim_cfg(s, &s->host, GZ_CH_SIDE_HOST, gate_host);
    sim_cfg(s, &s->member, GZ_CH_SIDE_MEMBER, gate_member);
    s->auto_ack = 1;
    if (gz_che_init(s->host.e, &s->host.cfg) != GZ_CHE_OK || gz_che_init(s->member.e, &s->member.cfg) != GZ_CHE_OK)
        return 0;
    {
        /* the wallet's environment: tip 0, the package check held, a copy */
        gz_che_env_t env;
        memset(&env, 0, sizeof env);
        env.pkg_ok = 1;
        env.copy_any = 1;
        env.copy_through = GZ_CHE_NONE;
        gz_che_set_env(s->member.e, &env);
    }
    return 1;
}

static inline void sim_free(sim_t *s)
{
    free(s->host.e);
    free(s->member.e);
    free(s->host.saves);
    free(s->member.saves);
    free(s->member.pf);
    chw_free(&s->w);
}

/* Execute a call's actions in order; a crash stops before its action. */
static inline void sim_run(sim_t *s, sim_node_t *nd)
{
    uint32_t i;
    for (i = 0; i < s->out.n; i++) {
        const gz_che_act_t *a = &s->out.act[i];
        if (nd->crash_at >= 0 && nd->acts == nd->crash_at) {
            nd->crashed = 1;
            nd->crash_at = -1;
            return;
        }
        nd->acts++;
        if (a->kind == GZ_CHE_ACT_SAVE) {
            sim_save_t *sv = &nd->saves[nd->n_saves++];
            sv->records = a->records;
            sv->snap = s->out.snap;
            sv->s3_n = s->out.s3_n;
            sv->s4_id = s->out.s4_id;
            memcpy(sv->s3_secret, s->out.s3_secret, 32);
            memcpy(sv->s4_preimage, s->out.s4_preimage, 32);
            if ((a->records & GZ_CHE_REC_S3) && s->out.revoked_high != GZ_CHE_NONE) nd->guard = s->out.revoked_high;
            if ((a->records & GZ_CHE_REC_S3) && s->out.n_pen && nd->n_pf < SIM_MAX_PF) {
                sim_pf_t *f = &nd->pf[nd->n_pf++];
                f->n = s->out.s3_n;
                f->state = s->out.snap.prev_state;
                memcpy(f->txid, s->out.snap.prev_txid, 32);
                f->n_htlc_txid = s->out.snap.prev_n_htlc;
                memcpy(f->htlc_txid, s->out.snap.prev_htlc_txid, sizeof f->htlc_txid);
                f->count = s->out.n_pen;
                memcpy(f->pen, s->out.pen, sizeof f->pen);
            }
        } else {
            sim_q_t *q = &nd->peer->in;
            q->m[q->tail++ % SIM_QUEUE] = a->msg;
            if (nd->n_sent < SIM_MAX_SAVES) nd->sent[nd->n_sent++] = a->msg;
        }
    }
}

/* Deliver one message to `nd`; returns the engine's result, or -1 if none. */
static inline int sim_deliver(sim_t *s, sim_node_t *nd)
{
    gz_che_err_t r;
    if (nd->crashed || nd->in.head == nd->in.tail) return -1;
    r = gz_che_recv(nd->e, &nd->in.m[nd->in.head++ % SIM_QUEUE], &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}

/* Deliver until both queues are empty or a side crashed or failed. */
static inline int sim_settle(sim_t *s)
{
    int moved = 1, r = 0;
    while (moved) {
        moved = 0;
        if (s->host.in.head != s->host.in.tail && !s->host.crashed) {
            r = sim_deliver(s, &s->host);
            moved = 1;
            if (r > 0) return r;
        }
        if (s->member.in.head != s->member.in.tail && !s->member.crashed) {
            r = sim_deliver(s, &s->member);
            moved = 1;
            if (r > 0) return r;
        }
    }
    return 0;
}

static inline int sim_call_start(sim_t *s, sim_node_t *nd)
{
    gz_che_err_t r = gz_che_start(nd->e, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}
static inline int sim_call_add(sim_t *s, sim_node_t *nd, uint64_t amount, const uint8_t hash[32], uint32_t cltv)
{
    gz_che_err_t r = gz_che_add(nd->e, amount, hash, cltv, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}
static inline int sim_call_commit(sim_t *s, sim_node_t *nd)
{
    gz_che_err_t r = gz_che_commit(nd->e, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}

static inline int sim_call_fail(sim_t *s, sim_node_t *nd, uint64_t id)
{
    gz_che_err_t r = gz_che_fail(nd->e, id, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}
static inline int sim_call_fee(sim_t *s, sim_node_t *nd, uint64_t rate)
{
    gz_che_err_t r = gz_che_update_fee(nd->e, rate, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}

static inline int sim_call_fulfill(sim_t *s, sim_node_t *nd, uint64_t id, const uint8_t pre[32])
{
    gz_che_err_t r;
    if (s->auto_ack) nd->e->env.copy_through = nd->e->p.other_revoked;
    r = gz_che_fulfill(nd->e, id, pre, &s->out);
    if (r == GZ_CHE_OK) sim_run(s, nd);
    return (int)r;
}

/* Run the protocol until nothing moves: deliver everything, and a side
 * with updates the other's commitment lacks signs when it may. */
static inline int sim_sync(sim_t *s)
{
    int guard, r;
    for (guard = 0; guard < 64; guard++) {
        int moved = 0;
        r = sim_settle(s);
        if (r) return r;
        if (s->host.crashed || s->member.crashed) return 0;
        if (gz_che_pending(s->host.e) && !s->host.e->p.waiting_revoke && s->host.e->p.have_vnonce) {
            if ((r = sim_call_commit(s, &s->host)) != 0) return r;
            moved = 1;
        }
        if (gz_che_pending(s->member.e) && !s->member.e->p.waiting_revoke && s->member.e->p.have_vnonce) {
            if ((r = sim_call_commit(s, &s->member)) != 0) return r;
            moved = 1;
        }
        if (!moved && s->host.in.head == s->host.in.tail && s->member.in.head == s->member.in.tail) return 0;
    }
    return -2;
}

/* As sim_sync, until the member's commitment n is complete and the host holds its revocation of n - 1. A host that took
 * back a version of n still holds it then (7.4); sim_sync goes on until n is revoked too. */
static inline int sim_sync_to(sim_t *s, uint64_t n)
{
    int guard, r;
    for (guard = 0; guard < 256; guard++) {
        const gz_che_persist_t *h = &s->host.e->p, *m = &s->member.e->p;
        if (m->own_n == n && h->other_revoked != GZ_CHE_NONE && h->other_revoked == n - 1) return 0;
        if (s->host.in.head != s->host.in.tail) r = sim_deliver(s, &s->host);
        else if (s->member.in.head != s->member.in.tail) r = sim_deliver(s, &s->member);
        else if (gz_che_pending(s->host.e) && !h->waiting_revoke && h->have_vnonce) r = sim_call_commit(s, &s->host);
        else if (gz_che_pending(s->member.e) && !m->waiting_revoke && m->have_vnonce) r = sim_call_commit(s, &s->member);
        else return -2;
        if (r) return r;
    }
    return -2;
}

/* Open: both sides' commitment 0, then the nonces for 1. */
static inline int sim_open(sim_t *s)
{
    return sim_call_start(s, &s->host) == 0 && sim_call_start(s, &s->member) == 0 && sim_settle(s) == 0;
}

/* The last saved state, or NULL. */
static inline const gz_che_persist_t *sim_last(const sim_node_t *nd)
{
    return nd->n_saves ? &nd->saves[nd->n_saves - 1].snap : NULL;
}

/* A restart after a crash: a new signer process (memory lost; the random
 * generator goes on), the channel bound again from the journal, the engine
 * restored from the last batch. */
static inline int sim_restart(sim_t *s, sim_node_t *nd)
{
    chw_party_t *p = nd->party;
    const gz_che_persist_t *last = sim_last(nd);
    if (!chw_new_life(&s->w, p)) return 0;   /* B9-4: c recorded again at the start */
    s->w.incarnation++;
    if (sim_bind(&s->w, p, last) != GZ_SG_OK)
        return 0;
    nd->crashed = 0;
    nd->restarts++;
    {
        gz_che_env_t env = nd->e->env;   /* the wallet's knowledge outlives the engine */
        int ok = last ? gz_che_restore(nd->e, &nd->cfg, last) == GZ_CHE_OK : gz_che_init(nd->e, &nd->cfg) == GZ_CHE_OK;
        if (!nd->forget_env) gz_che_set_env(nd->e, &env);
        return ok;
    }
}

/* A new connection: what was in flight is lost; both sides send
 * channel_reestablish (12.1). */
static inline int sim_reconnect_send(sim_t *s)
{
    gz_che_err_t r;
    s->host.in.head = s->host.in.tail;
    s->member.in.head = s->member.in.tail;
    r = gz_che_reconnect(s->host.e, &s->out);
    if (r != GZ_CHE_OK) return (int)r;
    sim_run(s, &s->host);
    r = gz_che_reconnect(s->member.e, &s->out);
    if (r != GZ_CHE_OK) return (int)r;
    sim_run(s, &s->member);
    return 0;
}

/* ... and everything delivered. */
static inline int sim_reconnect(sim_t *s)
{
    int r = sim_reconnect_send(s);
    return r ? r : sim_settle(s);
}

/* A side comes back from its journal as of `keep` batches: a rolled-back
 * journal, not a restore (SIM-CH-16). */
static inline int sim_rollback(sim_t *s, sim_node_t *nd, uint32_t keep)
{
    if (keep == 0 || keep > nd->n_saves) return 0;
    nd->n_saves = keep;
    return sim_restart(s, nd);
}

#endif
