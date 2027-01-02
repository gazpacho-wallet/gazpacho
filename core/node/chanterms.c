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
    uint32_t notice, spare, fewer;
    uint64_t before;
    /* CN-1a: the leaf pair, whose channel is its leaf's output 0, or the solo tree, whose channel is an output of
     * the last tree transaction; no other form, and no index a tree transaction cannot have */
    if (t->leaf_form != GZ_TREE_LEAF_FORM_PAIR && t->leaf_form != GZ_TREE_LEAF_FORM_SOLO) return 0;   /* RULE-NODE:CT_FORM */
    if (t->leaf_form == GZ_TREE_LEAF_FORM_PAIR ? t->vout != 0 : t->vout >= GZ_TREE_MAX_OUTPUTS - 1u) return 0;   /* RULE-NODE:CT_VOUT */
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
    /* exit.md 4.4a: a solo tree's member has d tree transactions on its path and no leaf kickoff or leaf
     * transaction, so n = d + 1 where the leaf pair's is d + 3; every delta below counts n + 1 steps of A, so the
     * solo tree's are two steps shorter, at the member's own depth and at the deepest */
    t->n = t->d + (t->leaf_form == GZ_TREE_LEAF_FORM_SOLO ? 1u : 3u);                     /* RULE-NODE:CT_SOLO_N */
    fewer = t->leaf_form == GZ_TREE_LEAF_FORM_SOLO ? 2u * t->A : 0u;                      /* RULE-NODE:CT_SOLO_STEPS */
    t->min_expiry_delta = gz_ch_final_delta(t->d, t->A, t->B, t->M) - fewer;              /* RULE-NODE:CT_OWN_DEPTH */
    t->accept_delta = gz_ch_accept_delta(t->d, t->A, t->B, t->M_host) - fewer;
    if (t->accept_delta > t->min_expiry_delta) return 0;
    t->fwd_delta = gz_pay_fwd_delta_min(t->D, t->A, t->B, t->M_host, t->claim_delay);     /* RULE-NODE:CT_DEEPEST */
    if (t->fwd_delta <= fewer) return 0;
    t->fwd_delta -= fewer;
    /* exit.md 4.4 with the whole path missing: n - 1 tree steps, then the commitment. The spare's own date is the
     * host's alone, so it is not worked out here (S_spare 0, the shortest notice); a solo tree has no spare, and
     * 4.4a's dates are these with its own n */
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
    const int solo = t->leaf_form == GZ_TREE_LEAF_FORM_SOLO;
    uint8_t txid[32];
    uint32_t steps = 0, vout = 0;
    uint64_t amount = 0;
    int at = -1;
    *leaf = *kick = -1;
    if (!p->has_distribution) return "not_design2";                                       /* RULE-NODE:CT_DESIGN2 */
    if (m >= t->n_members || m >= GZ_TREE_MAX_MEMBERS) return "member";
    /* the tree's form is the signed proposal's (record 54), and the parameters were worked out for it */
    if (solo != (p->has_leaf_form && p->leaf_form == GZ_TREE_LEAF_FORM_SOLO) ||
        solo != (prm->leaf_form == GZ_TREE_LEAF_FORM_SOLO))
        return "form";                                                                    /* RULE-NODE:CT_FORM_SIGNED */
    if (!gz_ct_place(t, m, &at, txid, &vout, &amount)) return "leaf";
    *leaf = at;
    if (!solo) *kick = t->node[at].parent;
    out->leaf_form = solo ? GZ_TREE_LEAF_FORM_SOLO : GZ_TREE_LEAF_FORM_PAIR;
    out->vout = (uint8_t)vout;                                                            /* RULE-NODE:CT_SOLO_VOUT */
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
    /* the leaf pair's path: d tree transactions, the leaf kickoff and the leaf; the solo tree's: d */
    if (steps != out->d + (solo ? 0u : 2u)) return "depth";                               /* RULE-NODE:CT_SOLO_PATH */
    out->end_height = p->end_height;                                                      /* RULE-NODE:CT_END_HEIGHT */
    if (p->tree_feerate != prm->tree_feerate || p->tree_feerate > UINT32_MAX) return "rate";
    out->rate = (uint32_t)p->tree_feerate;
    out->capacity = amount;                                                               /* RULE-NODE:CT_CAPACITY */
    if (out->capacity != prm->capacity) return "capacity";
    return gz_ct_finish(out) ? NULL : "bounds";
}

#define CT_VERSION 1u        /* a leaf pair's: bytes 30 and 31 zero, as every record written before the solo tree */
#define CT_VERSION_SOLO 2u   /* channel.md CN-1a: byte 30 the channel's output index on the last tree transaction */

/* ---- which output, and its names (channel.md CN-1a, CN-6) ------------------ */

int gz_ct_place(const gz_tree_t *t, uint32_t m, int *node, uint8_t txid[32], uint32_t *vout, uint64_t *amount)
{
    int at = -1;
    *node = -1;
    *vout = 0;
    *amount = 0;
    memset(txid, 0, 32);
    if (m >= t->n_members || m >= GZ_TREE_MAX_MEMBERS) return 0;
    if (t->leaf_form == GZ_TREE_LEAF_FORM_SOLO) {
        /* CN-1a: the output the tree itself records for m on the last transaction m signs, never output 0 by habit */
        if (!gz_tree_solo_channel(t, m, txid, vout, amount)) return 0;                    /* RULE-NODE:CT_SOLO_PLACE */
        *node = (int)t->leaf_state[m];
        return 1;
    }
    if (t->leaf_form != GZ_TREE_LEAF_FORM_PAIR) return 0;
    for (uint16_t i = 0; i < t->n_nodes; i++)
        if (t->node[i].kind == GZ_NODE_LEAF_STATE && t->node[i].first == m && t->node[i].count == 1) at = (int)i;
    if (at < 0 || t->node[at].parent < 0 || t->node[at].out_kind[0] != GZ_OUT_CHANNEL) return 0;
    gz_tx_txid(t->node[at].tx, t->node[at].tx_len, txid);
    *amount = t->node[at].out_amount[0];
    *node = at;
    return 1;
}

int gz_ct_channel_id(const uint8_t txid[32], uint32_t vout, uint8_t id[32])
{
    if (vout > 0xffffu) {
        memset(id, 0, 32);
        return 0;
    }
    memcpy(id, txid, 32);
    id[30] ^= (uint8_t)(vout >> 8);
    id[31] ^= (uint8_t)vout;                                                              /* RULE-NODE:CT_ID_INDEX */
    return 1;
}

void gz_ct_outpoint(const gz_ct_t *t, const uint8_t id[32], uint8_t txid[32], uint32_t *vout)
{
    *vout = t->factory && t->leaf_form == GZ_TREE_LEAF_FORM_SOLO ? t->vout : 0u;          /* RULE-NODE:CT_OUTPOINT */
    (void)gz_ct_channel_id(id, *vout, txid);   /* XOR again: the index out of the id */
}

uint64_t gz_ct_alias(const gz_ct_t *t, const uint8_t id[32])
{
    static const char TAG[] = "gazpacho/solo-alias";
    uint8_t b[sizeof TAG - 1 + 36], h[32];
    uint32_t vout;
    if (!t->factory || t->leaf_form != GZ_TREE_LEAF_FORM_SOLO) return gz_get_u64(id);     /* RULE-NODE:CT_ALIAS_PAIR */
    memcpy(b, TAG, sizeof TAG - 1);
    gz_ct_outpoint(t, id, b + sizeof TAG - 1, &vout);
    gz_put_u32(b + sizeof TAG - 1 + 32, vout);                                            /* RULE-NODE:CT_ALIAS_INDEX */
    gz_ch_sha256(b, sizeof b, h);
    return gz_get_u64(h);
}

void gz_ct_encode(const gz_ct_t *t, uint8_t b[GZ_CT_RECORD])
{
    memset(b, 0, GZ_CT_RECORD);
    b[0] = t->leaf_form == GZ_TREE_LEAF_FORM_SOLO ? CT_VERSION_SOLO : CT_VERSION;
    if (t->leaf_form == GZ_TREE_LEAF_FORM_SOLO) b[30] = t->vout;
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

int gz_ct_newer(const uint8_t *b, size_t len)
{
    return len > 0 && b[0] > CT_VERSION_SOLO;
}

int gz_ct_decode(const uint8_t *b, size_t len, gz_ct_t *t)
{
    memset(t, 0, sizeof *t);
    if (len != GZ_CT_RECORD || b[31] != 0) return 0;
    if (b[0] == CT_VERSION_SOLO) {
        t->leaf_form = GZ_TREE_LEAF_FORM_SOLO;                                            /* RULE-NODE:CT_SOLO_SAVED */
        t->vout = b[30];
    } else if (b[0] != CT_VERSION || b[30] != 0) {
        return 0;
    }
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
           /* RULE-NODE:CT_SAME_PLACE */ a->leaf_form == b->leaf_form && a->vout == b->vout &&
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

int gz_ct_solo_terms(const gz_terms_outer_t *o, uint32_t n, uint64_t rate, uint32_t fixed_levels, uint64_t funding_amount,
                     gz_tree_params_t *prm)
{
    if (gz_tree_params_solo(o, n, prm) != GZ_TREE_P_OK) return GZ_CT_TERMS_NONE;
    if (rate != prm->tree_feerate) return GZ_CT_TERMS_DIFFER;                             /* RULE-NODE:SOLO_TERMS_RATE */
    if (fixed_levels != prm->D) return GZ_CT_TERMS_DIFFER;                                /* RULE-NODE:SOLO_TERMS_LEVELS */
    if (funding_amount != prm->funding_amount) return GZ_CT_TERMS_DIFFER;                 /* RULE-NODE:SOLO_TERMS_FUNDING */
    return GZ_CT_TERMS_SAME;
}

/* The solo tree of proposal p (terms.md 4.2b) into *t, as the signer's own rebuild makes it (signer/hold.c
 * rebuild_solo): the records of step 1, the frozen terms' figures, the solo builder under c and R_S(root), step 4 on
 * the bytes. 1; 0; or GZ_CT_HELD_TERMS, its figures are not the terms'. */
static int ct_solo_tree(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_params_t *prm,
                        gz_tree_t *t)
{
    const gz_tree_crypto_t *cr = (const gz_tree_crypto_t *)c->cfg.tree_crypto;
    const uint32_t n = (uint32_t)p->n_participants - 1u;
    gz_tree_build_in_t bi;
    int32_t at = -1;
    int same;
    if (gz_tree_solo_records(p) != GZ_CHK_OK) return 0;
    same = gz_ct_solo_terms(o, n, p->tree_feerate, p->fixed_levels, p->funding_amount, prm);
    if (same == GZ_CT_TERMS_DIFFER) return GZ_CT_HELD_TERMS;                              /* RULE-NODE:CT_SOLO_TERMS */
    if (same != GZ_CT_TERMS_SAME) return 0;
    if (n > GZ_NODE_MAX_PARTICIPANTS - 1u || !p->payout_scripts || p->n_payout_scripts != n) return 0;
    for (uint32_t i = 0; i < n; i++) memcpy(c->sg_keys[i], p->participants[i + 1].factory_key, 33);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm->levels;
    bi.n_levels = prm->n_levels;
    bi.fixed_levels = p->fixed_levels;
    bi.n_members = n;
    bi.host_key = p->participants[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])c->sg_keys;
    bi.end_height = 0;   /* as under design 2: E enters only the payouts */
    bi.tree_feerate = p->tree_feerate;
    bi.lstock_csv = p->lstock_delay;
    memcpy(bi.funding_txid, p->funding_txid, 32);
    bi.funding_vout = p->funding_vout;
    bi.funding_amount = p->funding_amount;
    memcpy(bi.funding_script, p->funding_script, 34);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.capacity = prm->capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    return gz_tree_build(&bi, cr, t) == GZ_TREE_B_OK && gz_tree_solo_tree_check(t, &bi, cr, &at) == GZ_CHK_OK;
}

int gz_ct_solo_held(gz_node_t *c, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, gz_tree_t *t)
{
    gz_tree_params_t prm;
    uint8_t form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
    int got;
    if (!gz_tree_saved_form(p, GZ_TREE_PROFILE_D2, &form, &version) || form != GZ_TREE_FORM_SOLO) return GZ_CT_HELD_NOT_SOLO;
    if (!GZ_CT_SOLO) return 0;                                                            /* RULE-NODE:XS_SOLO_SWITCH */
    if (!p->has_distribution || !c->sg_d2 || !c->cfg.tree_crypto) return 0;
    if ((got = ct_solo_tree(c, o, p, &prm, t)) != 1) return got;
    return gz_tree_payouts(t, p->end_height, p->tree_feerate, &c->sg_d2->ps) == GZ_PAYOUT_OK;
}

/* Round r's tree rebuilt into c->sg_tree, its proposal in c->sg_d2->prop.p and its parameters in *prm. */
static int ct_rebuild(gz_node_t *c, const gz_sign_round_t *r, gz_tree_params_t *prm, const slot_t **slot, const char **why)
{
    const gz_terms_outer_t *o;
    const gz_tree_proposal_t *p;
    const slot_t *s;
    uint8_t rule, form = GZ_TREE_FORM_NONE;
    uint32_t version = 0;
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
    if (p->n_participants < 2 || p->n_participants > GZ_NODE_MAX_PARTICIPANTS) return GZ_CT_WRONG;
    if (gz_tree_saved_form(p, GZ_TREE_PROFILE_D2, &form, &version) && form == GZ_TREE_FORM_SOLO) {
        /* CN-1a: the solo tree, by the saved records alone; refused until this build loads one (GZ_CT_SOLO) */
        *why = "solo_not_loaded";
        if (!GZ_CT_SOLO) return GZ_CT_WRONG;                                              /* RULE-NODE:CT_SOLO_SWITCH */
        *why = "tree";
        int got = ct_solo_tree(c, o, p, prm, c->sg_tree);
        if (got == GZ_CT_HELD_TERMS) *why = "terms";
        if (got != 1) return GZ_CT_WRONG;
    } else if (!gz_tree_proposal_rule(p, GZ_TREE_PROFILE_D2, &rule) ||
               gz_tree_params_rule(o, (uint32_t)p->n_participants - 1u, GZ_TREE_PROFILE_D2, rule, prm) != GZ_TREE_P_OK ||
               !gz_sg_tree(c, o, p, c->sg_tree)) {
        return GZ_CT_WRONG;
    }
    *slot = s;
    return GZ_CT_OK;
}

#ifdef GZ_SOLO_TEST_BUILD
uint8_t gz_node_factory_form(gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    if (!c || !scope || !txid || !c->sign_on || !c->sg_d2 || c->busy[ENG_SIGN]) return GZ_TREE_FORM_NONE;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        const gz_tree_proposal_t *p;
        uint8_t form = GZ_TREE_FORM_NONE;
        uint32_t version = 0;
        if (r->state == GZ_SIGN_ROUND_FREE || r->def.purpose != GZ_SIGN_PURPOSE_CREATION || r->proposal_len == 0 ||
            memcmp(r->def.outer_digest, scope, 32) != 0 || memcmp(r->def.funding_txid, txid, 32) != 0)
            continue;
        if (!gz_sign_decode(r->proposal, r->proposal_len, &c->sg_d2->msg) || c->sg_d2->msg.kind != GZ_KIND_ROUND_PROPOSE ||
            memcmp(c->sg_d2->msg.scope, scope, 32) != 0 ||
            gz_rmsg_propose_decode(c->sg_d2->msg.records, c->sg_d2->msg.records_len, &c->sg_d2->prop) != GZ_RMSG_OK)
            return GZ_TREE_FORM_NONE;
        p = &c->sg_d2->prop.p;
        if (!p->has_distribution || !gz_tree_saved_form(p, GZ_TREE_PROFILE_D2, &form, &version)) return GZ_TREE_FORM_NONE;
        return form;
    }
    return GZ_TREE_FORM_NONE;
}
#endif

int gz_ct_leaf_id(gz_node_t *c, const gz_sign_round_t *r, uint32_t m, uint8_t id[32])
{
    const slot_t *s;
    gz_tree_params_t prm;
    const char *why;
    uint8_t txid[32];
    uint32_t vout;
    uint64_t amount;
    int node;
    if (ct_rebuild(c, r, &prm, &s, &why) != GZ_CT_OK || m < 1 || m >= c->sg_d2->prop.p.n_participants) return 0;
    if (c->sg_tree->leaf_form == GZ_TREE_LEAF_FORM_SOLO) {
        /* CN-1a, CN-6: the id of the member's own output of its last tree transaction, never the transaction's
         * alone, which its neighbour's channel shares */
        return gz_ct_place(c->sg_tree, m - 1u, &node, txid, &vout, &amount) && gz_ct_channel_id(txid, vout, id);
    }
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
    uint8_t id[32], txid[32];
    uint32_t m;
    int leaf, kick, st, opening = !out->factory;   /* at a start the saved terms are the channel's (ct_at_start) */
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
    /* the reservation names this member's own output: the id of (the transaction's txid, the index the tree
     * gives), so that the neighbour's output of the same transaction, or any other index, is not it */
    gz_tx_txid(c->sg_tree->node[leaf].tx, c->sg_tree->node[leaf].tx_len, txid);
    *why = "leaf";
    if (!gz_ct_channel_id(txid, out->vout, id) || memcmp(id, x->channel_id, 32) != 0) return GZ_CT_WRONG;   /* RULE-NODE:CT_OWN_LEAF */
    *why = "depth";
    if (!s->host && x->d != out->d) return GZ_CT_WRONG;                                   /* RULE-NODE:CT_SAVED_DEPTH */
    {
        /* terms.md 4.2a: the value declared in the join of the seat this round signed with, never the setting or the
         * planning rate now. A seat that is not this round's has none to give: refused, never taken for 0. At a start
         * the saved value is the channel's, and the seat must still say the same */
        const uint64_t saved = out->host_reserve;
        *why = "seat";
        if (s->host) {
            const gz_lobby_host_t *h = &s->lobby.h;
            const gz_lobby_seat_t *q = NULL;
            for (uint16_t j = 0; j < h->n_seats && !q; j++)
                if (memcmp(h->seats[j].ckey, p->participants[m].contribution_key, 33) == 0) q = &h->seats[j];
            if (!q) return GZ_CT_WRONG;                                                   /* RULE-NODE:CT_RESERVE_SEAT */
            out->host_reserve = q->host_reserve;
        } else {
            if (memcmp(s->lobby.m.ckey, p->participants[m].contribution_key, 33) != 0) return GZ_CT_WRONG;
            out->host_reserve = s->lobby.m.host_reserve;
            /* a seat given up with its key epoch (BD2) has no join left to compare: the saved value stands */
            if (!opening && !s->lobby.m.joined) out->host_reserve = saved;                /* RULE-NODE:CT_RESERVE_NO_SEAT */
        }
        *why = "reserve";
        if (out->host_reserve > o->channel_sat / 2) return GZ_CT_WRONG;                   /* RULE-NODE:CT_RESERVE_CAP */
        if (!opening && out->host_reserve != saved) return GZ_CT_WRONG;                   /* RULE-NODE:CT_RESERVE_SAME */
    }
    lf->leaf = c->sg_tree->node[leaf].tx;
    lf->leaf_len = c->sg_tree->node[leaf].tx_len;
    lf->kick = kick >= 0 ? c->sg_tree->node[kick].tx : NULL;   /* a solo tree's channel has no kickoff (CN-1a) */
    lf->kick_len = kick >= 0 ? c->sg_tree->node[kick].tx_len : 0;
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

/* ---- the host's fee ------------------------------------------------------- */

#ifdef GZ_TEST_KINDS   /* a release opens no payment, so it charges none */
int gz_ct_fee(const gz_node_t *c, const gz_sign_round_t *r, uint32_t *base_msat, uint32_t *ppm)
{
    const gz_terms_outer_t *o;
    gz_terms_current_t v;
    const slot_t *s;
    const uint8_t *cur;
    uint8_t d[32];
    size_t len;
    int i;
    *base_msat = *ppm = 0;
    if (!r || (i = gz_route_slot_by_scope(c, r->def.outer_digest)) < 0) return 0;
    s = &c->slots[i];
    if (s->kind != SLOT_KIND_LOBBY) return 0;
    o = s->host ? &s->lobby.h.terms : &s->lobby.m.terms;
    cur = s->host ? s->lobby.h.current : s->lobby.m.current;
    len = s->host ? s->lobby.h.current_len : s->lobby.m.current_len;
    /* the bytes the round's signers froze (record 10 of the proposal they signed), never the lobby's latest */
    gz_terms_current_digest(cur, len, d);
    if (memcmp(d, r->def.terms_digest, 32) != 0) return 0;                                /* RULE-NODE:CT_FEE_FROZEN */
    if (gz_terms_decode_current(cur, len, o, &v) != GZ_TERMS_OK) return 0;
    for (uint8_t k = 0; k < v.n_values && k < GZ_TERMS_MAX_ADJ; k++) {
        if (v.val[k].type != GZ_TT_FEE_BASE && v.val[k].type != GZ_TT_FEE_PROP) continue;
        if (v.val[k].value > UINT32_MAX) return 0;
        *(v.val[k].type == GZ_TT_FEE_BASE ? base_msat : ppm) = (uint32_t)v.val[k].value;  /* RULE-NODE:CT_FEE_TERMS */
    }
    return 1;
}
#endif
