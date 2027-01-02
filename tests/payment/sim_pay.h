/* A three-node simulator for the payment engine (SL2-C1 to SL2-C3b): the
 * payer and the payee, each a member with one channel, and the host with
 * both channels (A: host and payer; B: host and payee). Each channel has its
 * own pair of signers (ch_world.h); each node its payment engine, its
 * channel engines, and a journal holding its last saved batch (the payment
 * records and every channel engine's state, as one batch). A node crashes
 * before any action it executes; it restarts from its journal, loses every
 * message in flight to it, and reconnects its channels.
 *
 * Every action is checked as it runs against what is on record:
 *   P2: the payer's update_add_htlc has its payment_out on record;
 *   P3: the host's outgoing update_add_htlc has its forward on record;
 *   P4: no host batch records a payee's fulfil of a forward whose preimage
 *       is not on record in the same batch or an earlier one;
 *   P5: the payee's update_fulfill_htlc has its release on record;
 *   the host's update_fulfill_htlc upstream has its preimage on record.
 *
 * The onion is a stand-in (SL2-C4b brings BOLT 4's): each layer names the
 * node it is for, carries the payload in the clear, and is tagged with a
 * hash of both and the payment hash; a layer for another node, or altered,
 * does not peel. Every helper is static inline. */
#ifndef GZ_TEST_PAYMENT_SIM_PAY_H
#define GZ_TEST_PAYMENT_SIM_PAY_H

#include "gazpacho/payment.h"
#include "sim_channel.h"

#define SP_QUEUE 64u
#define SP_LOG 8192u
#define SP_A 0u   /* the host's channel slot with the payer */
#define SP_B 1u   /* ... with the payee */

/* the constants of the tests: signet's (exit.md 4.3), depth 2 (n = 5) */
#define SP_A_ 6u
#define SP_B_ 3u
#define SP_M 14u
#define SP_MH 8u
#define SP_N 5u
#define SP_HFB 1006u        /* host_force_by, either member */
#define SP_HSC 1000u        /* host_stop_credit = host_force_by − PAY_STOP */
#define SP_D GZ_CH_CLAIM_DELAY_DEFAULT   /* the claim delay D (CE-1), the program default */
#define SP_FWD (58u + SP_D)  /* fwd_delta at D_max = 3 (PM-7), plus D (CE-1) */
#define SP_TIP 100u
#define SP_NOW 1000000u
#ifndef SP_FUND
#define SP_FUND 200000u     /* the payer's opening balance (tests only); a test may set its own before the include */
#endif
#ifndef SP_PAY_MIN
#define SP_PAY_MIN 1000u    /* payment_min_sat on every channel; a test may set its own before the include */
#endif
/* The balance cap of every signer and engine (ch_world.h: 0 is the shipped UNPROTECTED_MAX), and whether
 * commitment 0 must open at zero as the shipped signer asks; a test may set its own before the include */
#ifndef SP_CAP
#define SP_CAP UINT64_MAX
#endif
#ifndef SP_SHIPPED
#define SP_SHIPPED 0
#endif

typedef struct {
    gz_pay_wire_t *m;
    uint32_t head, tail;
} sp_q_t;

typedef struct {
    uint8_t kind;          /* GZ_PAY_ACT_* */
    uint32_t ch, records;
    uint8_t type;
    uint64_t id;
    uint16_t fail_code;
} sp_log_t;

typedef struct sp_node sp_node_t;
struct sp_node {
    const char *name;
    gz_ch_side_t role;
    gz_pay_t *pay;
    gz_pay_config_t cfg;
    uint32_t n_ch;
    gz_che_t *e[2];
    gz_che_config_t ccfg[2];
    chw_t *w[2];
    chw_party_t *party[2];
    sp_node_t *peer[2];
    uint32_t peer_ch[2];
    sp_q_t in[2];
    /* the journal: the last batch */
    int saved;
    gz_pay_persist_t *jp;
    gz_che_persist_t *jc[2];
    uint32_t n_saves;
    /* crashes */
    long crash_at, acts;
    int crashed, restarts;
    int silent;              /* gone for good: not a crash the test restarts */
    /* the channels (bits) this run's signer did not bind: an engine with no commitment stands in their place
     * (sp_restart_without) */
    uint32_t unbound;
    gz_che_t *dead;
    /* GZ_PAY_ACT_FORCE: how often each channel was signalled, the first tip */
    uint32_t forced[GZ_PAY_MAX_CH], force_tip[GZ_PAY_MAX_CH];
    uint64_t rnd;
    sp_log_t *log;
    uint32_t n_log;
};

typedef struct {
    const secp256k1_context *ctx;
    chw_t wA, wB;
    sp_node_t payer, host, payee;
    gz_pay_out_t *out;
    gz_che_out_t *cout;
    uint32_t tip;
    uint64_t now;
    int returned;               /* an invoice RETURN was executed */
    /* what was on record when each action ran */
    int v_p2, v_p3, v_p4, v_p5, v_up, v_failup, v_early;
    /* a node that goes silent for good once the host has forwarded (the
     * others run on without it) */
    sp_node_t *silent_on_forward;
    /* the host's guard copy (H22, SL2-C3c): written with every host batch,
     * each number the larger of what it held and the batch's */
    gz_pay_guard_t hguard;
    int hguard_set;
    /* the payee's next revoke_and_ack stays queued (sp_deliver) */
    int hold_payee_revoke;
    /* Part 2: GZ_PAY_ACT_EXT actions run (a hold invoice's answer ready),
     * and what was on record when each wider payment's action ran */
    int ext_ready;
    int v_p9, v_p11;
    /* the host's own payments (payment.md 15a): an add sent with no payment_out on record (HP-1); a host
     * batch that records a member's fulfil of one without its preimage (HP-8) */
    int v_hp1, v_hp8;
    /* a hostile member: the host's incoming update_fulfill_htlc on channel B stays queued (withheld, or
     * delayed until the test lets it through) */
    int hold_fulfill_b;
    /* a crash of `crash_rec_nd` before its first SAVE carrying a record of `crash_rec` */
    uint32_t crash_rec;
    sp_node_t *crash_rec_nd;
    /* J-1: calls whose actions held two claim ladders (GZ_CHE_REC_J1); the payment engine holds one a call
     * (journal.md 9.2a, pay_payee.c) */
    uint32_t j1_twice;
} sp_t;

/* ---- the onion stand-in ---- */

#define SP_LAYER 200u
#define SP_PL 99u   /* payload bytes: Part 1's 66, then the quote TLV's flag and id (payment.md PW-6) */

static inline void sp_tag(const uint8_t id[33], const uint8_t *payload, const uint8_t hash[32], uint8_t tag[32])
{
    uint8_t buf[16 + 33 + SP_PL + 32];
    memcpy(buf, "sp-onion-layer-1", 16);
    memcpy(buf + 16, id, 33);
    memcpy(buf + 49, payload, SP_PL);
    memcpy(buf + 49 + SP_PL, hash, 32);
    gz_ch_sha256(buf, sizeof buf, tag);
}

static inline void sp_put64(uint8_t *b, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++) b[i] = (uint8_t)(v >> (56 - 8 * i));
}
static inline uint64_t sp_get64(const uint8_t *b)
{
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; i++) v = (v << 8) | b[i];
    return v;
}

/* a layer: version, the node id it is for, the payload, the tag */
static inline void sp_layer(uint8_t *out, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32])
{
    uint8_t *pl = out + 34;
    out[0] = 0;
    memcpy(out + 1, id, 33);
    sp_put64(pl, h->amt_msat);
    sp_put64(pl + 8, h->cltv);
    sp_put64(pl + 16, h->scid);
    pl[24] = h->final;
    pl[25] = h->has_secret;
    memcpy(pl + 26, h->secret, 32);
    sp_put64(pl + 58, h->total_msat);
    pl[66] = h->has_quote;
    memcpy(pl + 67, h->quote_id, 32);
    sp_tag(id, pl, hash, out + 34 + SP_PL);
}

static inline int sp_build(void *c, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33],
                           const gz_pay_hop_t *h2, const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)c;
    memset(onion, 0, GZ_PAY_ONION_LEN);
    sp_layer(onion, host_id, h1, hash);
    sp_layer(onion + SP_LAYER, payee_id, h2, hash);
    return 0;
}

/* Part 2: one layer (the member's to the host with the quote id, PW-6; the
 * host's offer of a held payment to node_key(ch), PW-14) */
static inline int sp_build1(void *c, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32],
                            uint8_t onion[GZ_PAY_ONION_LEN])
{
    (void)c;
    memset(onion, 0, GZ_PAY_ONION_LEN);
    sp_layer(onion, id, h, hash);
    return 0;
}

static inline uint16_t sp_peel(void *c, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                               gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN])
{
    sp_node_t *nd = c;
    const uint8_t *id = nd->role == GZ_CH_SIDE_HOST ? nd->cfg.ch[0].host_id : nd->cfg.ch[ch].node_id;
    const uint8_t *pl = onion + 34;
    uint8_t tag[32];
    if (onion[0] != 0) return GZ_PAY_F_INVALID_ONION_VERSION;
    if (memcmp(onion + 1, id, 33) != 0) return GZ_PAY_F_INVALID_ONION_KEY;
    sp_tag(id, pl, hash, tag);
    if (memcmp(tag, onion + 34 + SP_PL, 32) != 0) return GZ_PAY_F_INVALID_ONION_HMAC;
    memset(hop, 0, sizeof *hop);
    hop->amt_msat = sp_get64(pl);
    hop->cltv = (uint32_t)sp_get64(pl + 8);
    hop->scid = sp_get64(pl + 16);
    hop->final = pl[24];
    hop->has_secret = pl[25];
    memcpy(hop->secret, pl + 26, 32);
    hop->total_msat = sp_get64(pl + 58);
    hop->has_quote = pl[66];
    memcpy(hop->quote_id, pl + 67, 32);
    memset(next, 0, GZ_PAY_ONION_LEN);
    memcpy(next, onion + SP_LAYER, GZ_PAY_ONION_LEN - SP_LAYER);
    return 0;
}

static inline int sp_secret(void *c, uint8_t *out, size_t len)
{
    sp_node_t *nd = c;
    size_t i;
    for (i = 0; i < len; i++) {
        nd->rnd ^= nd->rnd >> 12;
        nd->rnd ^= nd->rnd << 25;
        nd->rnd ^= nd->rnd >> 27;
        out[i] = (uint8_t)((nd->rnd * 2685821657736338717ull) >> 56);
    }
    return 0;
}

/* ---- the worlds: one per channel, signers of their own ---- */

static inline int sp_world(chw_t *w, const secp256k1_context *ctx, const char *tag)
{
    char hl[64], ml[64];
    memset(w, 0, sizeof *w);
    w->ctx = ctx;
    w->incarnation = 1;
    w->cap = SP_CAP;
    w->shipped_opening = SP_SHIPPED;
    snprintf(hl, sizeof hl, "host-signer-%s", tag);
    snprintf(ml, sizeof ml, "member-signer-%s", tag);
    if (!chw_signer(w, &w->host, GZ_SG_ROLE_HOST, hl) || !chw_signer(w, &w->member, GZ_SG_ROLE_MEMBER, ml)) return 0;
    if (gz_ch_funding_script(ctx, w->host.factory, w->member.factory, w->spk) != GZ_CH_OK) return 0;
    if (gz_ch_bip86_script(ctx, w->member.factory, w->payout) != GZ_CH_OK) return 0;
    if (!chw_path(w, w->spk, w->spk)) return 0;
    {
        gz_ch_basepoints_t other;
        if (gz_sg_ch_basepoints(w->member.sg, w->member.slot.scope, CHW_C + 100u, &other) != GZ_SG_OK) return 0;
        memcpy(w->member_K, other.delayed, 33);
    }
    if (chw_bind(w, &w->host, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) != GZ_SG_OK ||
        chw_bind(w, &w->member, GZ_SG_CH_NONE, GZ_SG_CH_NONE, NULL) != GZ_SG_OK)
        return 0;
    if (gz_sg_ch_basepoints(w->host.sg, w->host.slot.scope, CHW_C, &w->host.bp) != GZ_SG_OK ||
        gz_sg_ch_basepoints(w->member.sg, w->member.slot.scope, CHW_C, &w->member.bp) != GZ_SG_OK)
        return 0;
    return 1;
}

static inline void sp_id(const char *label, uint8_t id[33])
{
    id[0] = 0x02;
    chw_label(label, id + 1);
}

/* The simulator's zero-balance gate (14, C538: the engine credits a member
 * nothing without a callback). These channels are a design-2 factory's that
 * passed it (gate_passed = 1), so every credit is let through, as the node's
 * live gate does for such a factory. */
static inline int sp_gate(void *ctx, uint64_t owed_held, uint64_t owed_new)
{
    (void)ctx;
    (void)owed_held;
    (void)owed_new;
    return 1;
}

static inline void sp_ccfg(chw_t *w, chw_party_t *party, gz_che_config_t *c, gz_ch_side_t role)
{
    memset(c, 0, sizeof *c);
    c->role = role;
    chw_state(w, &c->base, 0);
    c->base.claim_delay = 144;   /* D, named as a factory's terms name it: the engine takes no 0 from a factory */
    c->gate_passed = 1;
    c->gate = sp_gate;
    c->gate_ctx = NULL;
    c->ctx = w->ctx;
    c->signer.ctx = party;
    c->signer.vnonce = simp_vnonce;
    c->signer.sign_other = simp_sign_other;
    c->signer.complete = simp_complete;
    c->signer.check_secret = simp_check;
    c->signer.point = simp_point;
    c->signer.member_secret = simp_msecret;
    c->signer.host_pcs = simp_hsecret;
    c->signer.rollback = simp_rollback;
    c->signer.drop_nonces = simp_drop;
    c->signer.penalties = simp_penalties;
    c->signer.claims = simp_claims;
    c->balance_cap = w->cap;   /* the signers' (A5) */
    c->tree_rate = 100;
    c->host_stop_credit = SP_HSC;
    c->min_expiry_delta = gz_pay_final_delta(SP_N, SP_A_, SP_B_, SP_M);   /* L8b, the own route */
    c->accept_delta = gz_pay_accept_delta(SP_N, SP_A_, SP_B_, SP_MH);      /* L8a, the floor (I-2): 52, = L8b at signet's M */
    c->fee_ceiling = 1000000;    /* CN-15: the member's update_fee ceiling, 1,000 sat/vB, as sim_channel.h; the engine refuses none (rev2nd197 L-3) */
    c->chan_index = CHW_C;
    memcpy(c->payout_script, w->payout, 34);
    c->payout_len = 34;
}

static inline void sp_chan(gz_pay_chan_t *c, gz_che_t *e, uint64_t alias, const char *member)
{
    memset(c, 0, sizeof *c);
    c->e = e;
    c->alias = alias;
    c->n = SP_N;
    c->A = SP_A_;
    c->B = SP_B_;
    c->M = SP_M;
    c->M_host = SP_MH;
    c->host_stop_credit = SP_HSC;
    c->host_force_by = SP_HFB;
    c->fwd_delta = SP_FWD;
    c->fee_base_msat = 1000;    /* 1 sat */
    c->fee_ppm = 1000;          /* 0.1 % */
    c->payment_min_sat = SP_PAY_MIN;
    c->payment_max_sat = 500000;
    c->max_in_flight_sat = 900000;
    c->design2 = 1;
    c->path_seq1 = 1;
    c->connected = 1;
    sp_id(member, c->node_id);
    sp_id("host", c->host_id);
}

static inline void sp_env(sp_t *S, sp_node_t *nd)
{
    uint32_t k;
    gz_pay_set_env(nd->pay, S->tip, S->now);
    for (k = 0; k < nd->n_ch; k++)
        if (nd->role == GZ_CH_SIDE_MEMBER) {
            gz_che_env_t env;
            memset(&env, 0, sizeof env);
            env.tip = S->tip;
            env.pkg_ok = 1;
            env.copy_any = 1;
            env.copy_through = GZ_CHE_NONE - 1u;   /* every record entry acknowledged */
            gz_che_set_env(nd->e[k], &env);
        }
}

static inline void sp_set_tip(sp_t *S, uint32_t tip)
{
    S->tip = tip;
    sp_env(S, &S->payer);
    sp_env(S, &S->host);
    sp_env(S, &S->payee);
}

static inline int sp_node_init(sp_t *S, sp_node_t *nd, const char *name, gz_ch_side_t role)
{
    uint32_t k;
    nd->name = name;
    nd->role = role;
    nd->crash_at = -1;
    nd->pay = calloc(1, sizeof(gz_pay_t));
    nd->jp = calloc(1, sizeof(gz_pay_persist_t));
    nd->log = calloc(SP_LOG, sizeof(sp_log_t));
    if (!nd->pay || !nd->jp || !nd->log) return 0;
    for (k = 0; k < 2; k++) {
        nd->e[k] = calloc(1, sizeof(gz_che_t));
        nd->jc[k] = calloc(1, sizeof(gz_che_persist_t));
        nd->in[k].m = calloc(SP_QUEUE, sizeof(gz_pay_wire_t));
        if (!nd->e[k] || !nd->jc[k] || !nd->in[k].m) return 0;
    }
    nd->rnd = (uint64_t)(uintptr_t)name | 1u;
    if (role == GZ_CH_SIDE_HOST) {
        /* each simulated host draws its own randomness, as a real one does:
         * two hosts of one process (the same keys) still get different
         * instances, so one's guard cannot pass for the other's (H22) */
        static uint64_t hosts;
        nd->rnd ^= ++hosts * 0x9e3779b97f4a7c15ull;
        if (!nd->rnd) nd->rnd = 1;
    }
    (void)S;
    return 1;
}

static inline int sp_pay_init(sp_t *S, sp_node_t *nd)
{
    uint32_t k;
    nd->cfg.role = nd->role;
    nd->cfg.onion.ctx = nd;
    nd->cfg.onion.build = sp_build;
    nd->cfg.onion.peel = sp_peel;
    nd->cfg.onion.build1 = sp_build1;
    nd->cfg.random.ctx = nd;
    nd->cfg.random.fill = sp_secret;
    nd->cfg.n_ch = nd->n_ch;
    for (k = 0; k < nd->n_ch; k++) {
        if (gz_che_init(nd->e[k], &nd->ccfg[k]) != GZ_CHE_OK) return 0;
        nd->cfg.ch[k].e = nd->e[k];
    }
    if (gz_pay_init(nd->pay, &nd->cfg) != GZ_PAY_OK) return 0;
    sp_env(S, nd);
    return 1;
}

/* ---- running actions ---- */

static inline int sp_has_fwd(const gz_pay_persist_t *p, uint32_t ch_out, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (p->fwd[i].used && p->fwd[i].state == GZ_PAY_FWD_OUT && p->fwd[i].ch_out == ch_out && p->fwd[i].id_out == id)
            return 1;
    return 0;
}

static inline int sp_has_pre_in(const gz_pay_persist_t *p, uint32_t ch_in, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (p->fwd[i].used && p->fwd[i].ch_in == ch_in && p->fwd[i].id_in == id && p->fwd[i].has_preimage) return 1;
    return 0;
}

static inline int sp_has_pre_out(const gz_pay_persist_t *p, uint32_t ch_out, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_FWD; i++)
        if (p->fwd[i].used && p->fwd[i].ch_out == ch_out && p->fwd[i].id_out == id && p->fwd[i].has_preimage) return 1;
    return 0;
}

/* Part 2 (payment.md 25): the host's hold offer (P11) and the preimages it
 * holds for a payment out (P9) or a held payment in (P12) */
static inline int sp_has_xh_add(const gz_pay_persist_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++)
        if (p->xhold[i].used && p->xhold[i].state >= GZ_PAY_XH_OFFERED && p->xhold[i].ch == ch && p->xhold[i].id == id)
            return 1;
    return 0;
}

static inline int sp_has_xh_pre(const gz_pay_persist_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_XHOLD; i++)
        if (p->xhold[i].used && p->xhold[i].has_preimage && p->xhold[i].ch == ch && p->xhold[i].id == id) return 1;
    return 0;
}

static inline int sp_has_ext_pre(const gz_pay_persist_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->ext[i].used && p->ext[i].state == GZ_PAY_EXT_DONE && p->ext[i].result == GZ_HN_PAY_SUCCEEDED &&
            p->ext[i].ch == ch && p->ext[i].id == id)
            return 1;
    return 0;
}

/* The host's own payment (payment.md 15a): its record for the add `id` on `ch` paying `hash` (ids come
 * again after a reconnection, so the id alone does not name it) */
static inline const gz_pay_outp_t *sp_hp(const gz_pay_persist_t *p, uint32_t ch, uint64_t id, const uint8_t hash[32])
{
    uint32_t i;
    if (p->role != (uint8_t)GZ_CH_SIDE_HOST) return NULL;
    for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
        if (p->outp[i].used && p->outp[i].ch == ch && p->outp[i].id == id && memcmp(p->outp[i].hash, hash, 32) == 0)
            return &p->outp[i];
    return NULL;
}

/* The hash of the host's add `id` in a channel's log, or NULL. */
static inline const uint8_t *sp_host_add_hash(const gz_che_persist_t *l, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < l->n_upd; i++)
        if (l->upd[i].kind == GZ_CHE_ADD && l->upd[i].from == GZ_CH_SIDE_HOST && l->upd[i].id == id) return l->upd[i].hash;
    return NULL;
}

static inline int sp_has_ext_fail(const gz_pay_persist_t *p, uint32_t ch, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_EXT; i++)
        if (p->ext[i].used && p->ext[i].ch == ch && p->ext[i].id == id && p->ext[i].state != GZ_PAY_EXT_DONE) return 0;
    return 1;
}

/* The checks of each action against the journal (the header's list). */
static inline void sp_check_act(sp_t *S, sp_node_t *nd, const gz_pay_act_t *a)
{
    uint32_t i;
    if (a->kind == GZ_PAY_ACT_SAVE && nd->role == GZ_CH_SIDE_HOST) {
        /* P4: the batch being written records ch_out's log; a payee's
         * fulfil in it needs its preimage in this batch */
        const gz_che_persist_t *c = &nd->e[SP_B]->p;
        uint32_t k;
        for (i = 0; i < c->n_upd; i++)
            if (c->upd[i].kind == GZ_CHE_FULFILL && c->upd[i].from == GZ_CH_SIDE_MEMBER && c->upd[i].m_sig &&
                !sp_has_pre_out(&nd->pay->p, SP_B, c->upd[i].id) && !sp_has_xh_pre(&nd->pay->p, SP_B, c->upd[i].id) &&
                !(sp_host_add_hash(c, c->upd[i].id) &&
                  sp_hp(&nd->pay->p, SP_B, c->upd[i].id, sp_host_add_hash(c, c->upd[i].id))))
                S->v_p4++;   /* P4, or P12 for a held payment's offer */
        /* HP-8: on either channel, a member's fulfil of the host's own payment in the batch has its preimage there */
        for (k = 0; k < nd->n_ch; k++) {
            const gz_che_persist_t *l = &nd->e[k]->p;
            for (i = 0; i < l->n_upd; i++) {
                const uint8_t *h = sp_host_add_hash(l, l->upd[i].id);
                const gz_pay_outp_t *o = h ? sp_hp(&nd->pay->p, k, l->upd[i].id, h) : NULL;
                if (l->upd[i].kind == GZ_CHE_FULFILL && l->upd[i].from == GZ_CH_SIDE_MEMBER && o && !o->has_preimage)
                    S->v_hp8++;
            }
        }
    }
    if (a->kind != GZ_PAY_ACT_SEND) return;
    if (a->w.m.type == GZ_CHE_MSG_ADD && nd->role == GZ_CH_SIDE_MEMBER) {
        int ok = 0;
        for (i = 0; i < GZ_PAY_MAX_OUTP; i++)
            if (nd->jp->outp[i].used && nd->jp->outp[i].state == GZ_PAY_OUT_PENDING && nd->jp->outp[i].ch == a->ch &&
                nd->jp->outp[i].id == a->w.m.id)
                ok = 1;
        if (!nd->saved || !ok) S->v_p2++;
    }
    if (a->w.m.type == GZ_CHE_MSG_ADD && nd->role == GZ_CH_SIDE_HOST && sp_hp(&nd->pay->p, a->ch, a->w.m.id, a->w.m.hash)) {
        /* HP-1: the host's own payment has its payment_out on record, pending, before its add */
        const gz_pay_outp_t *o = sp_hp(nd->jp, a->ch, a->w.m.id, a->w.m.hash);
        if (!nd->saved || !o || o->state != GZ_PAY_OUT_PENDING) S->v_hp1++;
        return;
    }
    if (a->w.m.type == GZ_CHE_MSG_ADD && nd->role == GZ_CH_SIDE_HOST && sp_has_xh_add(&nd->pay->p, a->ch, a->w.m.id)) {
        /* P11: a hold's offer has its ext_hold_add on record */
        if (!nd->saved || !sp_has_xh_add(nd->jp, a->ch, a->w.m.id)) S->v_p11++;
        return;
    }
    /* P9: the host's answer about a payment out has its ext_pay_result on record */
    if (a->w.m.type == GZ_CHE_MSG_FULFILL && nd->role == GZ_CH_SIDE_HOST && sp_has_ext_pre(&nd->pay->p, a->ch, a->w.m.id)) {
        if (!sp_has_ext_pre(nd->jp, a->ch, a->w.m.id)) S->v_p9++;
        return;
    }
    if (a->w.m.type == GZ_CHE_MSG_FAIL && nd->role == GZ_CH_SIDE_HOST && !sp_has_ext_fail(nd->jp, a->ch, a->w.m.id))
        S->v_p9++;
    if (a->w.m.type == GZ_CHE_MSG_ADD && nd->role == GZ_CH_SIDE_HOST && (!nd->saved || !sp_has_fwd(nd->jp, a->ch, a->w.m.id)))
        S->v_p3++;
    /* BOLT 2: the host forwards only a payment irrevocably committed on
     * ch_in (asked of the channel engine directly) */
    if (a->w.m.type == GZ_CHE_MSG_ADD && nd->role == GZ_CH_SIDE_HOST) {
        int linked = 0;
        for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
            const gz_pay_fwd_t *f = &nd->pay->p.fwd[i];
            if (f->used && f->ch_out == a->ch && f->id_out == a->w.m.id) {
                linked = 1;
                if (!gz_che_irrevocable(nd->e[f->ch_in], GZ_CH_SIDE_MEMBER, f->id_in)) S->v_early++;
            }
        }
        if (!linked) S->v_early++;
    }
    if (a->w.m.type == GZ_CHE_MSG_FULFILL && nd->role == GZ_CH_SIDE_MEMBER) {
        int ok = 0;
        for (i = 0; i < GZ_PAY_MAX_IN; i++)
            if (nd->jp->in[i].used && nd->jp->in[i].state == GZ_PAY_IN_RELEASED && nd->jp->in[i].ch == a->ch &&
                nd->jp->in[i].id == a->w.m.id)
                ok = 1;
        if (!ok) S->v_p5++;
    }
    if (a->w.m.type == GZ_CHE_MSG_FULFILL && nd->role == GZ_CH_SIDE_HOST && !sp_has_pre_in(nd->jp, a->ch, a->w.m.id))
        S->v_up++;
    /* the host fails a forwarded payment back only once its outgoing
     * payment has left ch_out's log (removed, irrevocably), or was never
     * added */
    if (a->w.m.type == GZ_CHE_MSG_FAIL && nd->role == GZ_CH_SIDE_HOST && a->ch == SP_A) {
        for (i = 0; i < GZ_PAY_MAX_FWD; i++) {
            const gz_pay_fwd_t *f = &nd->pay->p.fwd[i];
            gz_che_htlc_t info;
            if (f->used && f->ch_in == SP_A && f->id_in == a->w.m.id && f->state != GZ_PAY_FWD_DONE && f->out_committed &&
                gz_che_htlc(nd->e[SP_B], GZ_CH_SIDE_HOST, f->id_out, &info))
                S->v_failup++;
        }
    }
}

static inline void sp_logit(sp_node_t *nd, const gz_pay_act_t *a)
{
    sp_log_t *l;
    if (nd->n_log == SP_LOG) return;
    l = &nd->log[nd->n_log++];
    l->kind = a->kind;
    l->ch = a->ch;
    l->records = a->records;
    l->type = a->w.m.type;
    l->id = a->w.m.id;
    l->fail_code = a->w.fail_code;
}

static inline void sp_run(sp_t *S, sp_node_t *nd)
{
    uint32_t i, k, j1 = 0;
    for (i = 0; i < S->out->n; i++) {
        const gz_pay_act_t *a = &S->out->act[i];
        if (a->kind != GZ_PAY_ACT_SAVE || !(a->records & GZ_CHE_REC_J1)) continue;
        if (j1++) S->j1_twice++;
    }
    for (i = 0; i < S->out->n; i++) {
        const gz_pay_act_t *a = &S->out->act[i];
        if (nd->crash_at >= 0 && nd->acts == nd->crash_at) {
            nd->crashed = 1;
            nd->crash_at = -1;
            return;
        }
        if (S->crash_rec && nd == S->crash_rec_nd && a->kind == GZ_PAY_ACT_SAVE && (a->records & S->crash_rec)) {
            nd->crashed = 1;
            S->crash_rec = 0;
            return;
        }
        nd->acts++;
        sp_check_act(S, nd, a);
        sp_logit(nd, a);
        if (a->kind == GZ_PAY_ACT_SAVE) {
            *nd->jp = nd->pay->p;
            for (k = 0; k < nd->n_ch; k++) *nd->jc[k] = nd->e[k]->p;
            nd->saved = 1;
            nd->n_saves++;
            if (nd->role == GZ_CH_SIDE_HOST) {
                gz_pay_guard_t g;
                if (!gz_pay_guard(nd->pay, &g)) {
                    /* not proved current: writes no guard */
                } else if (!S->hguard_set) {
                    S->hguard = g;
                    S->hguard_set = 1;
                } else {
                    if (g.seq > S->hguard.seq) S->hguard.seq = g.seq;
                    for (k = 0; k < GZ_PAY_MAX_CH; k++)
                        if (g.own_n[k] != GZ_CHE_NONE && (S->hguard.own_n[k] == GZ_CHE_NONE || g.own_n[k] > S->hguard.own_n[k]))
                            S->hguard.own_n[k] = g.own_n[k];
                }
            }
        } else if (a->kind == GZ_PAY_ACT_EXT) {
            S->ext_ready++;
        } else if (a->kind == GZ_PAY_ACT_FORCE) {
            if (a->ch < GZ_PAY_MAX_CH && nd->forced[a->ch]++ == 0) nd->force_tip[a->ch] = S->tip;
        } else if (a->kind == GZ_PAY_ACT_SEND) {
            sp_node_t *peer = nd->peer[a->ch];
            sp_q_t *q = &peer->in[nd->peer_ch[a->ch]];
            q->m[q->tail++ % SP_QUEUE] = a->w;
        } else {
            S->returned = 1;
        }
    }
}

static inline int sp_deliver(sp_t *S, sp_node_t *nd, uint32_t k)
{
    gz_che_err_t ce;
    gz_pay_err_t r;
    sp_q_t *q = &nd->in[k];
    if (nd->crashed || q->head == q->tail) return -1;
    if (nd->unbound & (1u << k)) {   /* no channel takes it: lost, as the node drops it */
        q->head = q->tail;
        return -1;
    }
    /* the test holds the payee's next revoke_and_ack back: the payment it
     * makes irrevocable is then committed at a moment of the test's choice */
    if (nd == &S->payee && S->hold_payee_revoke && q->m[q->head % SP_QUEUE].m.type == GZ_CHE_MSG_REVOKE) return -1;
    if (nd == &S->host && k == SP_B && S->hold_fulfill_b && q->m[q->head % SP_QUEUE].m.type == GZ_CHE_MSG_FULFILL) return -1;
    r = gz_pay_recv(nd->pay, k, &q->m[q->head++ % SP_QUEUE], &ce, S->out);
    sp_run(S, nd);
    if (r == GZ_PAY_E_CHANNEL) return (int)ce;
    return (int)r;
}

/* The actions of one tick, a FORCE signal not counted (it repeats at every
 * step while its deadline holds; nothing moves) */
static inline int sp_tick(sp_t *S, sp_node_t *nd)
{
    uint32_t i;
    int n = 0;
    if (nd->crashed) return 0;
    if (gz_pay_tick(nd->pay, S->out) != GZ_PAY_OK) return -1;
    sp_run(S, nd);
    for (i = 0; i < S->out->n; i++)
        if (S->out->act[i].kind != GZ_PAY_ACT_FORCE) n++;
    return n;
}

/* A crash (not a node gone silent) stops the run, for the test to restart it. */
static inline int sp_stop(const sp_t *S)
{
    return (S->payer.crashed && !S->payer.silent) || (S->host.crashed && !S->host.silent) ||
           (S->payee.crashed && !S->payee.silent);
}

/* Run everything until nothing moves (or a node crashed): deliver, sign
 * what is pending, tick. Returns 0, a channel error, or -2 if it never
 * settled. */
static inline int sp_sync(sp_t *S)
{
    sp_node_t *nodes[3] = {&S->payer, &S->host, &S->payee};
    int guard;
    for (guard = 0; guard < 4000; guard++) {
        int moved = 0, n, r;
        uint32_t k;
        if (S->silent_on_forward) {
            for (k = 0; k < GZ_PAY_MAX_FWD; k++)
                if (S->host.pay->p.fwd[k].used && S->host.pay->p.fwd[k].state == GZ_PAY_FWD_OUT) {
                    S->silent_on_forward->crashed = 1;
                    S->silent_on_forward->silent = 1;
                    S->silent_on_forward = NULL;
                    break;
                }
        }
        for (n = 0; n < 3; n++)
            for (k = 0; k < nodes[n]->n_ch; k++)
                if (!nodes[n]->crashed && nodes[n]->in[k].head != nodes[n]->in[k].tail) {
                    r = sp_deliver(S, nodes[n], k);
                    if (r == -1) continue;   /* held back by the test (hold_payee_revoke) */
                    if (r > 0) return r;
                    moved = 1;
                }
        if (sp_stop(S)) return 0;
        if (moved) continue;
        for (n = 0; n < 3; n++)
            for (k = 0; k < nodes[n]->n_ch; k++) {
                gz_che_t *e = nodes[n]->e[k];
                if (nodes[n]->crashed || (nodes[n]->unbound & (1u << k)) || !gz_che_pending(e) || e->p.waiting_revoke || !e->p.have_vnonce || e->p.reest)
                    continue;
                if (gz_pay_commit(nodes[n]->pay, k, S->out) == GZ_PAY_OK) {
                    sp_run(S, nodes[n]);
                    moved = 1;
                }
            }
        if (sp_stop(S)) return 0;
        if (moved) continue;
        for (n = 0; n < 3; n++)
            if (sp_tick(S, nodes[n]) > 0) moved = 1;
        if (!moved) return 0;
    }
    return -2;
}

/* ---- opening ---- */

static inline void sp_take_che(sp_t *S, uint32_t ch)
{
    uint32_t i;
    S->out->n = 0;
    for (i = 0; i < S->cout->n; i++) {
        gz_pay_act_t *a = &S->out->act[S->out->n++];
        memset(a, 0, sizeof *a);
        a->ch = ch;
        a->kind = S->cout->act[i].kind == GZ_CHE_ACT_SAVE ? GZ_PAY_ACT_SAVE : GZ_PAY_ACT_SEND;
        a->records = S->cout->act[i].records;
        a->w.m = S->cout->act[i].msg;
    }
}

static inline int sp_start(sp_t *S, sp_node_t *nd, uint32_t k)
{
    if (gz_che_start(nd->e[k], S->cout) != GZ_CHE_OK) return 0;
    sp_take_che(S, k);
    sp_run(S, nd);
    return 1;
}

static inline void sp_link(sp_node_t *a, uint32_t ka, sp_node_t *b, uint32_t kb)
{
    a->peer[ka] = b;
    a->peer_ch[ka] = kb;
    b->peer[kb] = a;
    b->peer_ch[kb] = ka;
}

/* Three nodes, both channels open, the payer holding SP_FUND (a test-only
 * opening balance on both sides of channel A). */
static inline int sp_init(sp_t *S, const secp256k1_context *ctx)
{
    memset(S, 0, sizeof *S);
    S->ctx = ctx;
    S->tip = SP_TIP;
    S->now = SP_NOW;
    S->out = calloc(1, sizeof(gz_pay_out_t));
    S->cout = calloc(1, sizeof(gz_che_out_t));
    if (!S->out || !S->cout) return 0;
    if (!sp_world(&S->wA, ctx, "A") || !sp_world(&S->wB, ctx, "B")) return 0;
    if (!sp_node_init(S, &S->payer, "payer", GZ_CH_SIDE_MEMBER) || !sp_node_init(S, &S->host, "host", GZ_CH_SIDE_HOST) ||
        !sp_node_init(S, &S->payee, "payee", GZ_CH_SIDE_MEMBER))
        return 0;
    S->payer.n_ch = 1;
    S->payee.n_ch = 1;
    S->host.n_ch = 2;
    S->payer.w[0] = S->host.w[SP_A] = &S->wA;
    S->payee.w[0] = S->host.w[SP_B] = &S->wB;
    S->payer.party[0] = &S->wA.member;
    S->host.party[SP_A] = &S->wA.host;
    S->payee.party[0] = &S->wB.member;
    S->host.party[SP_B] = &S->wB.host;
    sp_ccfg(&S->wA, &S->wA.member, &S->payer.ccfg[0], GZ_CH_SIDE_MEMBER);
    sp_ccfg(&S->wA, &S->wA.host, &S->host.ccfg[SP_A], GZ_CH_SIDE_HOST);
    sp_ccfg(&S->wB, &S->wB.member, &S->payee.ccfg[0], GZ_CH_SIDE_MEMBER);
    sp_ccfg(&S->wB, &S->wB.host, &S->host.ccfg[SP_B], GZ_CH_SIDE_HOST);
    sp_chan(&S->payer.cfg.ch[0], NULL, 0xA1, "payer-node-key");
    sp_chan(&S->host.cfg.ch[SP_A], NULL, 0xA1, "payer-node-key");
    sp_chan(&S->payee.cfg.ch[0], NULL, 0xB2, "payee-node-key");
    sp_chan(&S->host.cfg.ch[SP_B], NULL, 0xB2, "payee-node-key");
    sp_link(&S->payer, 0, &S->host, SP_A);
    sp_link(&S->payee, 0, &S->host, SP_B);
    if (!sp_pay_init(S, &S->payer) || !sp_pay_init(S, &S->host) || !sp_pay_init(S, &S->payee)) return 0;
    /* the payer's opening balance: tests only */
    S->payer.e[0]->p.member_base = SP_FUND;
    S->host.e[SP_A]->p.member_base = SP_FUND;
    if (!sp_start(S, &S->host, SP_A) || !sp_start(S, &S->payer, 0) || !sp_start(S, &S->host, SP_B) ||
        !sp_start(S, &S->payee, 0))
        return 0;
    return sp_sync(S) == 0;
}

static inline void sp_node_free(sp_node_t *nd)
{
    uint32_t k;
    free(nd->pay);
    free(nd->jp);
    free(nd->log);
    free(nd->dead);
    for (k = 0; k < 2; k++) {
        free(nd->e[k]);
        free(nd->jc[k]);
        free(nd->in[k].m);
    }
}

static inline void sp_free(sp_t *S)
{
    sp_node_free(&S->payer);
    sp_node_free(&S->host);
    sp_node_free(&S->payee);
    chw_free(&S->wA);
    chw_free(&S->wB);
    free(S->out);
    free(S->cout);
}

/* ---- crashes, restarts, reconnections ---- */

static inline int sp_signer_restart(chw_t *w, chw_party_t *p, const gz_che_persist_t *last)
{
    gz_sg_config_t c;
    memset(&c, 0, sizeof c);
    gz_signer_wipe(p->sg);
    c.secp = w->ctx;
    c.role = p->role;
    c.network = GZW_NET_REGTEST;
    c.max_feerate = 1000;
    c.seed.seed = chw_seed_fn;
    c.seed.ctx = &p->seed;
    c.random.fill = chw_fill;
    c.random.ctx = &p->rnd;
    if (gz_signer_init(p->sg, gz_signer_size(), &c) != GZ_SG_OK ||
        gz_sg_slot_add(p->sg, &p->slot, p->contribution, p->factory) != GZ_SG_OK ||
        gz_sg_ch_index(p->sg, &p->slot, CHW_C) != GZ_SG_OK || gz_sg_ch_index(p->sg, &p->slot, CHW_C + 100u) != GZ_SG_OK)
        return 0;
    w->incarnation++;
    return sim_bind(w, p, last) == GZ_SG_OK;
}

/* A new connection on the link of `nd`'s channel k: what was in flight is
 * lost both ways; both ends send channel_reestablish. */
static inline int sp_reconnect(sp_t *S, sp_node_t *nd, uint32_t k)
{
    sp_node_t *peer = nd->peer[k];
    uint32_t pk = nd->peer_ch[k];
    nd->in[k].head = nd->in[k].tail;
    peer->in[pk].head = peer->in[pk].tail;
    if (gz_pay_reconnect(nd->pay, k, S->out) == GZ_PAY_OK) sp_run(S, nd);
    else if (!gz_pay_attention(nd->pay)) return 0;   /* a host blocked by H22 refuses: the peer still tries */
    if (gz_pay_reconnect(peer->pay, pk, S->out) == GZ_PAY_OK) sp_run(S, peer);
    else if (!gz_pay_attention(peer->pay)) return 0;
    return 1;
}

/* A crashed node comes back from its last batch: new signers (memory
 * lost), the engines restored, every channel reconnected. */
static inline int sp_restart(sp_t *S, sp_node_t *nd)
{
    uint32_t k;
    if (!nd->saved) return 0;
    for (k = 0; k < nd->n_ch; k++) {
        if (!sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k])) return 0;
        if (gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) != GZ_CHE_OK) return 0;
        nd->cfg.ch[k].e = nd->e[k];
    }
    nd->unbound = 0;
    if (gz_pay_restore(nd->pay, &nd->cfg, nd->jp) != GZ_PAY_OK) return 0;
    nd->crashed = 0;
    nd->restarts++;
    sp_env(S, nd);
    /* the host shows its guard copy before anything else (H22): a restore
     * is blocked until it does */
    if (nd->role == GZ_CH_SIDE_HOST) {
        if (gz_pay_restored(nd->pay, S->hguard_set ? &S->hguard : NULL, S->out) != GZ_PAY_OK) return 0;
        sp_run(S, nd);
    }
    for (k = 0; k < nd->n_ch; k++) {
        nd->in[k].head = nd->in[k].tail;
        if (!sp_reconnect(S, nd, k)) return 0;
    }
    return 1;
}

/* A start whose signer does not bind the channels of `without` (bits) again, as chanpart.c pay_setup makes it: each has
 * an engine with no commitment in its place, which is failed and knows no payment, and of its configuration only the
 * dates are there. The records are this node's own journal's (gz_pay_reload). The journal keeps those channels' states as
 * they were, and a later sp_restart binds them again. */
static inline int sp_restart_without(sp_t *S, sp_node_t *nd, uint32_t without)
{
    gz_pay_config_t cfg;
    uint32_t k;
    if (!nd->saved) return 0;
    if (!nd->dead && !(nd->dead = calloc(1, sizeof *nd->dead))) return 0;
    nd->dead->cfg.role = nd->role;
    nd->dead->p.failed = 1;
    nd->dead->p.own_n = nd->dead->p.other_n = GZ_CHE_NONE;
    for (k = 0; k < nd->n_ch; k++) {
        if (!sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k])) return 0;
        if (gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) != GZ_CHE_OK) return 0;
        nd->cfg.ch[k].e = nd->e[k];
    }
    cfg = nd->cfg;
    for (k = 0; k < nd->n_ch; k++) {
        const gz_pay_chan_t *was = &nd->cfg.ch[k];
        gz_pay_chan_t *c = &cfg.ch[k];
        if (!(without & (1u << k))) continue;
        memset(c, 0, sizeof *c);
        c->e = nd->dead;
        c->n = was->n;
        c->A = was->A;
        c->B = was->B;
        c->M = was->M;
        c->M_host = was->M_host;
    }
    nd->unbound = without;
    if (gz_pay_reload(nd->pay, &cfg, nd->jp) != GZ_PAY_OK) return 0;
    nd->crashed = 0;
    nd->restarts++;
    sp_env(S, nd);
    for (k = 0; k < nd->n_ch; k++) {
        nd->in[k].head = nd->in[k].tail;
        if (!(without & (1u << k)) && !sp_reconnect(S, nd, k)) return 0;
    }
    return 1;
}

/* The host restored from a backup (its journal lost): the backup's batch in
 * place of its own, new signers, then gz_pay_restored against the guard
 * copy (NULL: none found) before anything else, then every channel
 * reconnected, unless the members are offline (`reconnect` 0: nothing yet
 * tells the host it is behind) (H22, R2-13). */
static inline int sp_restore_backup(sp_t *S, sp_node_t *nd, const gz_pay_persist_t *bp, gz_che_persist_t *const *bc,
                                    const gz_pay_guard_t *guard, int reconnect)
{
    uint32_t k;
    *nd->jp = *bp;
    for (k = 0; k < nd->n_ch; k++) *nd->jc[k] = *bc[k];
    nd->crashed = 1;
    for (k = 0; k < nd->n_ch; k++) {
        if (!sp_signer_restart(nd->w[k], nd->party[k], nd->jc[k])) return 0;
        if (gz_che_restore(nd->e[k], &nd->ccfg[k], nd->jc[k]) != GZ_CHE_OK) return 0;
        nd->cfg.ch[k].e = nd->e[k];
    }
    if (gz_pay_restore(nd->pay, &nd->cfg, nd->jp) != GZ_PAY_OK) return 0;
    nd->crashed = 0;
    nd->restarts++;
    sp_env(S, nd);
    if (gz_pay_restored(nd->pay, guard, S->out) != GZ_PAY_OK) return 0;
    sp_run(S, nd);
    for (k = 0; k < nd->n_ch && reconnect; k++) {
        nd->in[k].head = nd->in[k].tail;
        if (!sp_reconnect(S, nd, k)) return 0;
    }
    return 1;
}

/* ---- the calls ---- */

static inline gz_pay_err_t sp_invoice(sp_t *S, uint64_t amount_msat, gz_pay_invoice_t *inv, uint8_t *why)
{
    gz_pay_err_t r = gz_pay_invoice(S->payee.pay, 0, amount_msat, 3600, inv, why, S->out);
    S->returned = 0;
    if (r == GZ_PAY_OK) sp_run(S, &S->payee);
    return r;
}

/* An invoice of member `nd` (the payer or the payee) for its one channel. */
static inline gz_pay_err_t sp_invoice_of(sp_t *S, sp_node_t *nd, uint64_t amount_msat, gz_pay_invoice_t *inv, uint8_t *why)
{
    gz_pay_err_t r = gz_pay_invoice(nd->pay, 0, amount_msat, 3600, inv, why, S->out);
    S->returned = 0;
    if (r == GZ_PAY_OK) sp_run(S, nd);
    return r;
}

/* The host's own local command: it pays `inv` over its channel slot `ch` (payment.md 15a). */
static inline gz_pay_err_t sp_host_pay(sp_t *S, uint32_t ch, uint8_t req, const gz_pay_invoice_t *inv, uint8_t *why)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    gz_pay_err_t r;
    memset(rid, req, sizeof rid);
    r = gz_pay_host_send(S->host.pay, ch, rid, inv, why, S->out);
    if (r == GZ_PAY_OK) sp_run(S, &S->host);
    return r;
}

static inline const gz_pay_outp_t *sp_host_payment(sp_t *S, uint8_t req)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    memset(rid, req, sizeof rid);
    return gz_pay_payment(S->host.pay, rid);
}

static inline gz_pay_err_t sp_pay(sp_t *S, uint8_t req, const gz_pay_invoice_t *inv, uint64_t limit, uint8_t *why)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    gz_pay_err_t r;
    memset(rid, req, sizeof rid);
    r = gz_pay_send(S->payer.pay, 0, rid, inv, limit, why, S->out);
    if (r == GZ_PAY_OK) sp_run(S, &S->payer);
    return r;
}

static inline const gz_pay_outp_t *sp_payment(sp_t *S, uint8_t req)
{
    uint8_t rid[GZ_PAY_REQ_LEN];
    memset(rid, req, sizeof rid);
    return gz_pay_payment(S->payer.pay, rid);
}

/* The member's balance of channel slot k of `nd`, the same on both ends'
 * latest commitments, else ~0. */
static inline uint64_t sp_bal(sp_node_t *nd, uint32_t k)
{
    sp_node_t *peer = nd->peer[k];
    uint64_t a = gz_che_member_balance(nd->e[k]), b = gz_che_member_balance(peer->e[nd->peer_ch[k]]);
    return a == b ? a : ~0ull;
}

/* Messages of `type` that `nd` sent on channel k. */
static inline uint32_t sp_sent(const sp_node_t *nd, uint32_t k, uint8_t type)
{
    uint32_t i, c = 0;
    for (i = 0; i < nd->n_log; i++)
        if (nd->log[i].kind == GZ_PAY_ACT_SEND && nd->log[i].ch == k && nd->log[i].type == type) c++;
    return c;
}

/* Distinct payment ids in the messages of `type` `nd` sent on k (a
 * retransmission at a reconnection repeats one). */
static inline uint32_t sp_distinct(const sp_node_t *nd, uint32_t k, uint8_t type)
{
    uint32_t i, j, c = 0;
    for (i = 0; i < nd->n_log; i++) {
        int seen = 0;
        if (nd->log[i].kind != GZ_PAY_ACT_SEND || nd->log[i].ch != k || nd->log[i].type != type) continue;
        for (j = 0; j < i && !seen; j++)
            seen = nd->log[j].kind == GZ_PAY_ACT_SEND && nd->log[j].ch == k && nd->log[j].type == type &&
                   nd->log[j].id == nd->log[i].id;
        c += !seen;
    }
    return c;
}

/* update_fail_htlc messages `nd` sent on k with `code`. */
static inline uint32_t sp_fails_with(const sp_node_t *nd, uint32_t k, uint16_t code)
{
    uint32_t i, c = 0;
    for (i = 0; i < nd->n_log; i++)
        if (nd->log[i].kind == GZ_PAY_ACT_SEND && nd->log[i].ch == k && nd->log[i].type == GZ_CHE_MSG_FAIL &&
            nd->log[i].fail_code == code)
            c++;
    return c;
}

#endif
