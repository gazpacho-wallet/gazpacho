/* A channel's terms and dates, from its factory (chanterms.h; SL2-B9 B9c; docs/notes/d2-open.md 8). */
#include "internal.h"
#include "gazpacho/channel_standin.h"
#include "gazpacho/exit_force.h"
#include <string.h>

/* ---- the pure part -------------------------------------------------------- */

void gz_ct_constants(gz_ct_t *t)
{
    gz_exit_consts_t k = gz_exit_signet();
    memset(t, 0, sizeof *t);
    t->W = t->W_host = GZ_CT_DELAY;
    t->A = (uint8_t)k.A;
    t->B = (uint8_t)k.B;
    t->M = (uint8_t)k.M;
    t->M_host = (uint8_t)k.M_host;
}

int gz_ct_finish(gz_ct_t *t)
{
    gz_xf_consts_t k;
    uint32_t notice, spare;
    uint64_t before;
    if (t->d == 0 || t->D < t->d || t->D > GZ_NODE_EXIT_MAX_DEPTH) return 0;             /* RULE-NODE:CT_DEPTH */
    if (t->path_seq1 != 1) return 0;                                                      /* RULE-NODE:CT_SEQ1 */
    if (t->end_height == 0 || t->end_height >= GZ_CT_HEIGHTS) return 0;                   /* a height, never a time */
    if (t->W < GZ_CT_DELAY || t->W_host < GZ_CT_DELAY) return 0;                          /* RULE-NODE:CT_DELAYS */
    if (t->claim_delay == 0 || gz_ch_claim_delay(t->claim_delay) != t->claim_delay) return 0;
    if (t->A == 0 || t->B == 0 || t->M_host == 0 || t->M < t->M_host) return 0;
    t->payout_reserve = gz_tree_payout_reserve(t->rate);
    if (t->rate == 0 || t->payout_reserve == GZ_TREE_FEE_INVALID || t->capacity > GZ_TREE_CAPACITY_MAX ||
        t->capacity <= t->payout_reserve + GZ_CH_DUST)
        return 0;
    t->n = t->d + 3u;
    t->min_expiry_delta = gz_ch_final_delta(t->d, t->A, t->B, t->M);                      /* RULE-NODE:CT_OWN_DEPTH */
    t->accept_delta = gz_ch_accept_delta(t->d, t->A, t->B, t->M_host);
    if (t->accept_delta > t->min_expiry_delta) return 0;
    t->fwd_delta = gz_pay_fwd_delta_min(t->D, t->A, t->B, t->M_host, t->claim_delay);     /* RULE-NODE:CT_DEEPEST */
    /* exit.md 4.4 with the whole path missing: n - 1 tree steps, then the commitment. The spare's own date is the
     * host's alone, so it is not worked out here (S_spare 0, the shortest notice) */
    memset(&k, 0, sizeof k);
    k.B = t->B;
    k.A = t->A;
    k.M_host = t->M_host;
    k.pay_stop = GZ_CT_PAY_STOP;
    k.notice_lead = 1;
    if (gz_xf_dates(t->end_height, (uint8_t)(t->n - 1u), &k, &notice, &spare, &t->force_by, &t->stop_credit) != GZ_XF_OK)
        return 0;
    before = (uint64_t)t->B - 1u + (uint64_t)t->n * t->A + t->M + GZ_CT_PAY_STOP;
    if (before >= t->end_height) return 0;
    t->stop_bound = (uint32_t)(t->end_height - before);                                   /* RULE-NODE:CT_STOP_BOUND */
    t->factory = 1;
    return 1;
}

uint16_t gz_ct_claim_delay(const gz_terms_outer_t *o, uint16_t saved)
{
    if (saved == 0) return gz_claim_delay_ok(o) ? o->claim_delay : 0;                     /* RULE-NODE:CT_CLAIM_DELAY */
    return o->claim_delay ? o->claim_delay : GZ_CLAIM_DELAY_BEFORE_TERM;                  /* RULE-NODE:CT_CLAIM_DELAY_OLD */
}

uint32_t gz_ct_stop(const gz_ct_t *t, int member)
{
    if (member && t->stop_bound < t->stop_credit) return t->stop_bound;                   /* RULE-NODE:CT_CLAMP */
    return t->stop_credit;
}

const char *gz_ct_of_tree(const gz_tree_t *t, const gz_tree_proposal_t *p, const gz_tree_params_t *prm, uint32_t m,
                          gz_ct_t *out, int *leaf, int *kick)
{
    uint32_t steps = 0;
    int at = -1;
    *leaf = *kick = -1;
    if (!p->has_distribution) return "not_design2";                                       /* RULE-NODE:CT_DESIGN2 */
    if (m >= t->n_members || m >= GZ_TREE_MAX_MEMBERS) return "member";
    for (uint16_t i = 0; i < t->n_nodes; i++)
        if (t->node[i].kind == GZ_NODE_LEAF_STATE && t->node[i].first == m && t->node[i].count == 1) at = (int)i;
    if (at < 0 || t->node[at].parent < 0 || t->node[at].out_kind[0] != GZ_OUT_CHANNEL) return "leaf";
    *leaf = at;
    *kick = t->node[at].parent;
    out->path_seq1 = 1;
    for (int i = at; i >= 0; i = t->node[i].parent) {   /* the path's own bytes, never a constant (PW-2) */
        gz_tx_info_t info;
        const uint8_t *op;
        size_t sl;
        uint32_t seq = 0;
        if (++steps > GZ_NODE_EXIT_MAX_DEPTH + 2u) return "depth";
        if (!gz_tx_parse(t->node[i].tx, t->node[i].tx_len, &info) ||
            !gz_tx_input(t->node[i].tx, t->node[i].tx_len, &info, 0, &op, &sl, &seq))
            return "leaf";
        if (info.n_in != 1 || seq != GZ_TREE_D2_NSEQUENCE) out->path_seq1 = 0;            /* RULE-NODE:CT_PATH_BYTES */
    }
    out->d = prm->depth[m];
    out->D = prm->D;
    if (steps != out->d + 2u) return "depth";                                             /* the leaf pair's path */
    out->end_height = p->end_height;                                                      /* RULE-NODE:CT_END_HEIGHT */
    if (p->tree_feerate != prm->tree_feerate || p->tree_feerate > UINT32_MAX) return "rate";
    out->rate = (uint32_t)p->tree_feerate;
    out->capacity = t->node[at].out_amount[0];                                            /* RULE-NODE:CT_CAPACITY */
    if (out->capacity != prm->capacity) return "capacity";
    return gz_ct_finish(out) ? NULL : "bounds";
}

#define CT_VERSION 1u

void gz_ct_encode(const gz_ct_t *t, uint8_t b[GZ_CT_RECORD])
{
    memset(b, 0, GZ_CT_RECORD);
    b[0] = CT_VERSION;
    b[1] = t->d;
    b[2] = t->D;
    b[3] = t->path_seq1;
    gz_put_u32(b + 4, t->end_height);
    gz_put_u32(b + 8, t->rate);
    gz_put_u64(b + 12, t->capacity);
    gz_put_u16(b + 20, t->W);
    gz_put_u16(b + 22, t->W_host);
    gz_put_u16(b + 24, t->claim_delay);
    b[26] = t->A;
    b[27] = t->B;
    b[28] = t->M;
    b[29] = t->M_host;
}

int gz_ct_decode(const uint8_t *b, size_t len, gz_ct_t *t)
{
    memset(t, 0, sizeof *t);
    if (len != GZ_CT_RECORD || b[0] != CT_VERSION || b[30] != 0 || b[31] != 0) return 0;
    t->d = b[1];
    t->D = b[2];
    t->path_seq1 = b[3];
    t->end_height = gz_get_u32(b + 4);
    t->rate = gz_get_u32(b + 8);
    t->capacity = gz_get_u64(b + 12);
    t->W = gz_get_u16(b + 20);
    t->W_host = gz_get_u16(b + 22);
    t->claim_delay = gz_get_u16(b + 24);
    t->A = b[26];
    t->B = b[27];
    t->M = b[28];
    t->M_host = b[29];
    return gz_ct_finish(t);
}

int gz_ct_same_factory(const gz_ct_t *a, const gz_ct_t *b)
{
    return a->factory && b->factory && a->d == b->d && a->D == b->D && a->path_seq1 == b->path_seq1 &&
           a->end_height == b->end_height && a->rate == b->rate && a->capacity == b->capacity &&
           a->claim_delay == b->claim_delay;
}

/* ---- from the round the node holds ---------------------------------------- */

const gz_sign_round_t *gz_ct_round(const gz_node_t *c, const chp_idx_t *x)
{
    for (size_t k = 0; c->sign_on && c->sign && k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *q = &c->sign->rounds[k];
        if (q->state == GZ_SIGN_ROUND_FREE || q->state == GZ_SIGN_ROUND_ABORTED || q->state == GZ_SIGN_ROUND_DEAD ||
            q->state == GZ_SIGN_ROUND_FAILED)
            continue;
        if (memcmp(q->id, x->round_id, 32) == 0 && memcmp(q->def.outer_digest, x->scope, 32) == 0) return q;
    }
    return NULL;
}

/* Round r's tree rebuilt into c->sg_tree, its proposal in c->sg_d2->prop.p and its parameters in *prm. */
static int ct_rebuild(gz_node_t *c, const gz_sign_round_t *r, gz_tree_params_t *prm, const slot_t **slot, const char **why)
{
    const gz_terms_outer_t *o;
    const gz_tree_proposal_t *p;
    const slot_t *s;
    uint8_t rule;
    int i;
    *why = "round";
    if (!r || r->proposal_len == 0) return GZ_CT_NOT_HELD;
    *why = "lobby";
    i = gz_route_slot_by_scope(c, r->def.outer_digest);
    if (i < 0) return GZ_CT_NOT_HELD;
    s = &c->slots[i];
    if (s->kind != SLOT_KIND_LOBBY || s->host != c->cfg.host || (!s->host && !s->lobby.m.have_terms)) return GZ_CT_NOT_HELD;
    *why = "busy";
    if (c->busy[ENG_SIGN] || !c->sg_d2 || !c->sg_tree || !c->cfg.tree_crypto) return GZ_CT_NOT_HELD;
    o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
    *why = "proposal";
    if (!gz_sign_decode(r->proposal, r->proposal_len, &c->sg_d2->msg) || c->sg_d2->msg.kind != GZ_KIND_ROUND_PROPOSE ||
        memcmp(c->sg_d2->msg.scope, r->def.outer_digest, 32) != 0 ||
        gz_rmsg_propose_decode(c->sg_d2->msg.records, c->sg_d2->msg.records_len, &c->sg_d2->prop) != GZ_RMSG_OK)
        return GZ_CT_WRONG;
    p = &c->sg_d2->prop.p;
    *why = "not_design2";
    if (!p->has_distribution) return GZ_CT_WRONG;
    *why = "tree";
    if (p->n_participants < 2 || p->n_participants > GZ_NODE_MAX_PARTICIPANTS ||
        !gz_tree_proposal_rule(p, GZ_TREE_PROFILE_D2, &rule) ||
        gz_tree_params_rule(o, (uint32_t)p->n_participants - 1u, GZ_TREE_PROFILE_D2, rule, prm) != GZ_TREE_P_OK ||
        !gz_sg_tree(c, o, p, c->sg_tree))
        return GZ_CT_WRONG;
    *slot = s;
    return GZ_CT_OK;
}

int gz_ct_leaf_id(gz_node_t *c, const gz_sign_round_t *r, uint32_t m, uint8_t id[32])
{
    const slot_t *s;
    gz_tree_params_t prm;
    const char *why;
    if (ct_rebuild(c, r, &prm, &s, &why) != GZ_CT_OK || m < 1 || m >= c->sg_d2->prop.p.n_participants) return 0;
    for (uint16_t k = 0; k < c->sg_tree->n_nodes; k++)
        if (c->sg_tree->node[k].kind == GZ_NODE_LEAF_STATE && c->sg_tree->node[k].first == m - 1u) {
            gz_tx_txid(c->sg_tree->node[k].tx, c->sg_tree->node[k].tx_len, id);
            return 1;
        }
    return 0;
}

int gz_ct_from_round(gz_node_t *c, const chp_idx_t *x, gz_ct_t *out, gz_ct_leaf_t *lf, const char **why)
{
    const gz_sign_round_t *r = gz_ct_round(c, x);
    const gz_terms_outer_t *o;
    const gz_tree_proposal_t *p;
    const slot_t *s;
    gz_tree_params_t prm;
    uint8_t id[32];
    uint32_t m;
    int leaf, kick, st;
    if ((st = ct_rebuild(c, r, &prm, &s, why)) != GZ_CT_OK) return st;
    p = &c->sg_d2->prop.p;
    /* CE-1's D from the signed terms, before anything that is worked out from it */
    *why = "claim_delay";
    o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
    if ((out->claim_delay = gz_ct_claim_delay(o, out->claim_delay)) == 0) return GZ_CT_WRONG;
    /* whose channel: this member's own place in the round, or the one the host's reservation records */
    m = s->host ? x->pos : r->me;
    *why = "member";
    if (m < 1 || m >= p->n_participants) return GZ_CT_WRONG;
    if ((*why = gz_ct_of_tree(c->sg_tree, p, &prm, m - 1u, out, &leaf, &kick)) != NULL) return GZ_CT_WRONG;
    gz_tx_txid(c->sg_tree->node[leaf].tx, c->sg_tree->node[leaf].tx_len, id);
    *why = "leaf";
    if (memcmp(id, x->channel_id, 32) != 0) return GZ_CT_WRONG;                           /* RULE-NODE:CT_OWN_LEAF */
    *why = "depth";
    if (!s->host && x->d != out->d) return GZ_CT_WRONG;                                   /* RULE-NODE:CT_SAVED_DEPTH */
    lf->leaf = c->sg_tree->node[leaf].tx;
    lf->leaf_len = c->sg_tree->node[leaf].tx_len;
    lf->kick = c->sg_tree->node[kick].tx;
    lf->kick_len = c->sg_tree->node[kick].tx_len;
    memcpy(lf->funding.txid, r->def.funding_txid, 32);
    lf->funding.vout = r->def.funding_vout;
    *why = "payout";
    if (!p->payout_scripts || m > p->n_payout_scripts) return GZ_CT_WRONG;
    memcpy(lf->payout, p->payout_scripts[m - 1u], 34);
    *why = NULL;
    return GZ_CT_OK;
}

int gz_ct_ack_depth(const gz_node_t *c, const gz_sign_round_t *r, uint8_t depth)
{
    if (!c->chp) return 0;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        const chp_idx_t *x = &c->chp->idx[i];
        if (!x->used || x->role != 2u || memcmp(x->round_id, r->id, 32) != 0 ||
            memcmp(x->scope, r->def.outer_digest, 32) != 0)
            continue;
        return x->d == depth;
    }
    return 0;
}
