/* The cooperative close's MuSig2 round (spec/close.md draft 3, sections 6.3
 * to 6.6) through the signing engine, purpose 4: a host and three members,
 * every message carried by the test harness, the members' C40 the close
 * library's (gz_close_member_check) at the proposal and again at signing.
 *
 * Every test asserts outcomes: the close every party signs (its bytes, its
 * outputs and amounts), the final signature against the funding output's
 * key, who released a partial signature, and what stays held unresolved.
 *
 * The engine's source is compiled in (as test_signing_wb), so a test can read
 * a round's state; nothing here calls a signing function (the boundary
 * check): partial signatures and the final one are the engine's own, and the
 * answers in record 96 are signed through world.h's w_resign.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. THE KEYS ARE TEST KEYS. */
#include "../../core/signing/signing.c"
#include "world.h"
#include "../check.h"
#include "harness.h"
#include "gazpacho/close.h"

#include <secp256k1_schnorrsig.h>

#ifndef CM                      /* the paid-close variants build with more (CMakeLists: close_round_paid16, 64) */
#define CM 3                    /* members */
#endif
_Static_assert(CM + 1 <= H_MAX && CM + 1 <= W_MAX_NODES, "the harness holds every party");
#define CP (CM + 1)

/* The factory as every party holds it. */
static gz_tree_participant_t C_PARTS[CP];
static uint8_t C_SCOPE[32], C_CHECK[32], C_FUND_TXID[32], C_FUND_SCRIPT[34], C_HOST_SCRIPT[34];
static uint8_t C_PAYOUT[CM][34];
static const uint64_t C_FUNDING = 82811;   /* V-CL-2's funding */

/* What the host proposes (records 90 to 96), and whether it checks its own (H40 item 10). */
static uint64_t C_AMOUNTS_SAID[CM];       /* what the answers state */
static uint64_t C_AMOUNTS_PROPOSED[CM];   /* record 90 */
static uint8_t C_AMOUNTS_BE[CM * 8];
static uint8_t C_ANSWERS[CM * 256];
static size_t C_ANSWERS_LEN;
static uint64_t C_FEERATE = 100;
static int C_HOST_CHECKS = 1;
static int C_DESIGN2;                     /* 0: INTERIM (Slice 1.5), 1: members owed balances */
static int C_REPLAY_REFUSE = -1;           /* revclose1: a member's builder no longer rebuilds its close at a start */
static int C_BAD_DEF;                     /* tests: 1, every builder leaves the last participant out of the signers,
                                           * on a funding script of the others' keys; 2, every builder adds a
                                           * second item, spending the close's host output (paid to the
                                           * participants' aggregate), every participant signing it. Both
                                           * without the member checks */
static uint8_t C_FUND_SCRIPT_BAD[34];

/* Each member's own view (gz_close_member_t), and what its hooks saw. */
typedef struct {
    gz_close_member_t m;
    gz_close_prior_t prior[GZ_SIGN_MAX_ROUNDS];
    uint16_t refuse_at_sign;              /* may_sign refuses with this (the view changed since the proposal) */
    uint64_t builds, may_signs;
    size_t last_n_prior;
    uint8_t prior0[GZ_SIGN_MAX_TX];
    size_t prior0_len;
    uint16_t last_refusal;
    gz_cc_t last_cc;
} view_t;
static view_t V[CP];

static int c_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    (void)ctx;
    return (pub[0] == 2 || pub[0] == 3) && secp256k1_xonly_pubkey_parse(w_ctx(), &pk, pub + 1) &&
           secp256k1_schnorrsig_verify(w_ctx(), sig, msg, 32, &pk);
}

static void wr64(uint8_t *p, uint64_t v) { for (int i = 7; i >= 0; i--) { p[i] = (uint8_t)v; v >>= 8; } }

/* Member j's signed close_answer (records with 240), stating `bal` for `check`. */
static size_t c_answer(uint32_t j, const uint8_t check[32], uint64_t bal, uint8_t *out, size_t cap)
{
    gz_close_answer_t a;
    uint8_t env[GZ_RMSG_HEADER + 256];
    memset(&a, 0, sizeof a);
    memcpy(a.check_id, check, 32);
    a.ready = 1;
    a.balance_sat = bal;
    gz_close_outpoint(C_FUND_TXID, 0, a.funding);
    memset(env, 0, sizeof env);
    size_t n = gz_close_answer_encode(&a, env + GZ_RMSG_HEADER, sizeof env - GZ_RMSG_HEADER - 66);
    if (!n) abort();
    env[4] = (uint8_t)(GZ_KIND_CLOSE_ANSWER >> 8); env[5] = (uint8_t)GZ_KIND_CLOSE_ANSWER;
    memcpy(env + 6, C_SCOPE, 32);
    gz_rmsg_wr_t w;
    uint8_t zero64[64] = {0};
    gz_rmsg_wr_init(&w, env + GZ_RMSG_HEADER + n, sizeof env - GZ_RMSG_HEADER - n);
    gz_rmsg_put(&w, 240, zero64, 64);
    if (!gz_rmsg_wr_ok(&w) || w.n != 66 || n + 66 > cap) abort();
    w_resign(env, GZ_RMSG_HEADER + n + 66, j);   /* member j's contribution key over (kind, scope, records) */
    memcpy(out, env + GZ_RMSG_HEADER, n + 66);
    return n + 66;
}

/* The world: keys, funding, the answers. b: each member's balance (all 0 in INTERIM). */
static void c_world(const uint64_t *b, int design2)
{
    uint8_t fkeys[CP][33], t[32];
    C_DESIGN2 = design2;
    for (uint32_t g = 0; g < CP; g++) {
        memset(&C_PARTS[g], 0, sizeof C_PARTS[g]);
        memcpy(C_PARTS[g].factory_key, w_keys(g)->f, 33);
        memcpy(C_PARTS[g].contribution_key, w_keys(g)->c, 33);
        memcpy(fkeys[g], w_keys(g)->f, 33);
    }
    if (!w_agg_script((const uint8_t (*)[33])fkeys, CP, C_FUND_SCRIPT)) abort();
    w_outer(C_SCOPE);
    w_tag32("test/close check", C_CHECK);
    w_tag32("test/close funding", C_FUND_TXID);
    C_HOST_SCRIPT[0] = 0x51; C_HOST_SCRIPT[1] = 0x20; w_tag32("test/close host payout", t); memcpy(C_HOST_SCRIPT + 2, t, 32);
    for (int i = 0; i < CM; i++) { C_PAYOUT[i][0] = 0x51; C_PAYOUT[i][1] = 0x20; memset(C_PAYOUT[i] + 2, 0xa0 + i, 32); }
    for (int i = 0; i < CM; i++) C_AMOUNTS_SAID[i] = C_AMOUNTS_PROPOSED[i] = b[i];
    C_FEERATE = 100;
    C_HOST_CHECKS = 1;
    C_BAD_DEF = 0;
    if (!w_agg_script((const uint8_t (*)[33])fkeys, CP - 1, C_FUND_SCRIPT_BAD)) abort();
    memset(V, 0, sizeof V);
    for (uint32_t g = 1; g < CP; g++) {
        gz_close_member_t *m = &V[g].m;
        m->live = m->epoch_current = m->profile_ok = 1;
        m->interim = !design2;
        m->scope = C_SCOPE;
        memcpy(m->funding_txid, C_FUND_TXID, 32);
        m->funding_vout = 0;
        m->funding_amount = C_FUNDING;
        memcpy(m->funding_script, C_FUND_SCRIPT, 34);
        m->terms_version = 1;                  /* as c_begin proposes: the factory's frozen terms */
        w_terms(m->terms_digest);
        m->participants = C_PARTS;
        m->n_participants = CP;
        m->payout_scripts = design2 ? (const uint8_t (*)[34])C_PAYOUT : NULL;
        m->me = g;
        m->b = b[g - 1];
        m->exit_feerate = 100; m->min_tree_feerate = 100; m->max_feerate = 5000;
        m->have_tip = 1; m->tip = 500; m->end_height = 1000; m->e_life = 400;
        m->funding_buried_unspent = 1;
        m->approved = 1;
        m->answered_check = C_CHECK;
        m->channel_quiet = 1;
        m->gate_open = 1;
        m->verify = c_verify;
    }
}

/* Records 66 and 72 from the amounts and the answers as they stand. */
static void c_records(void)
{
    const uint8_t *recs[CM];
    size_t lens[CM];
    static uint8_t buf[CM][256];
    for (int i = 0; i < CM; i++) wr64(C_AMOUNTS_BE + 8 * i, C_AMOUNTS_PROPOSED[i]);
    for (uint32_t j = 1; j <= CM; j++) {
        lens[j - 1] = c_answer(j, C_CHECK, C_AMOUNTS_SAID[j - 1], buf[j - 1], sizeof buf[j - 1]);
        recs[j - 1] = buf[j - 1];
    }
    C_ANSWERS_LEN = gz_close_answers_put(recs, lens, CM, C_ANSWERS, sizeof C_ANSWERS);
    if (!C_ANSWERS_LEN) abort();
}

static void c_proposal(const gz_rmsg_propose_t *pr, gz_close_proposal_t *q)
{
    memset(q, 0, sizeof *q);
    q->p = &pr->p;
    q->check_id = pr->check_id;
    q->cp.amounts = pr->close_amounts; q->cp.n_amounts = pr->n_close_amounts;
    q->cp.host_script = pr->close_host_script; q->cp.feerate = pr->close_feerate;
    q->cp.answers = pr->close_answers; q->cp.answers_len = pr->close_answers_len;
}

/* The close the proposal's records give, built without any member check (the host's, a replay's). */
static int c_build_plain(const gz_rmsg_propose_t *pr, gz_close_tx_t *t)
{
    uint64_t amounts[CM];
    gz_close_in_t in;
    if (pr->n_close_amounts != CM || !pr->close_host_script) return 0;
    for (int i = 0; i < CM; i++) amounts[i] = w_be32(pr->close_amounts + 8 * i) * (uint64_t)0x100000000ull + w_be32(pr->close_amounts + 8 * i + 4);
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, pr->p.funding_txid, 32);
    in.funding_vout = pr->p.funding_vout;
    in.funding_amount = pr->p.funding_amount;
    in.n_members = CM;
    in.amounts = amounts;
    in.payout_scripts = C_DESIGN2 ? (const uint8_t (*)[34])C_PAYOUT : NULL;
    memcpy(in.host_script, pr->close_host_script, 34);
    in.feerate = pr->close_feerate;
    return gz_close_build(&in, t) == GZ_CLOSE_OK;
}

/* The definition of a close: one tier, one item every participant signs. */
static uint16_t c_def(const gz_rmsg_propose_t *pr, const gz_close_tx_t *t, gz_sign_def_t *out)
{
    if (t->len > GZ_SIGN_MAX_TX) return 9;
    w_chain(out->chain);
    w_outer(out->outer_digest);
    memcpy(out->host_key, w_keys(0)->c, 33);
    out->n_tiers = 1;
    out->n_items = 1;
    gz_sign_item_t *it = &out->items[0];
    memset(it, 0, sizeof *it);
    it->tier = 0;
    it->mode = GZ_SIGN_MODE_KEYPATH;
    it->n_signers = (uint8_t)(pr->p.n_participants - (C_BAD_DEF == 1 ? 1 : 0));
    for (uint8_t s = 0; s < it->n_signers; s++) it->signers[s] = s;
    it->spent_amount = pr->p.funding_amount;
    memcpy(it->spent_script, pr->p.funding_script, 34);
    if (!gz_sign_item_set_tx(out, 0, t->tx, t->len)) return 9;
    if (C_BAD_DEF == 2) {
        /* a second transaction for everyone to sign: it spends the close's output 0 */
        gz_close_in_t in2;
        gz_close_tx_t t2;
        uint64_t none[CM] = {0};
        memset(&in2, 0, sizeof in2);
        memcpy(in2.funding_txid, t->txid, 32);
        in2.funding_vout = 0;
        in2.funding_amount = t->host_sat;
        in2.n_members = CM; in2.amounts = none;
        memcpy(in2.host_script, C_HOST_SCRIPT, 34);
        in2.feerate = 100;
        if (gz_close_build(&in2, &t2) != GZ_CLOSE_OK || t2.len > GZ_SIGN_MAX_TX) return 9;
        gz_sign_item_t *i2 = &out->items[1];
        *i2 = *it;
        i2->spent_amount = t->host_sat;
        memcpy(i2->spent_script, pr->close_host_script, 34);
        if (!gz_sign_item_set_tx(out, 1, t2.tx, t2.len)) return 9;
        out->n_items = 2;
    }
    return 0;
}

/* What an earlier attempt paid member g (CCL-12's input): the output to its payout script. */
static void c_prior_of(uint32_t g, const uint8_t *tx, size_t len, gz_close_prior_t *p)
{
    gz_sign_tx_t t;
    memset(p, 0, sizeof *p);
    if (!C_DESIGN2 || !gz_sign_tx_parse(tx, len, &t)) return;
    for (uint32_t v = 0;; v++) {
        uint64_t a;
        const uint8_t *s;
        size_t sl;
        if (!gz_sign_tx_output(&t, v, &a, &s, &sl)) break;
        if (sl == 34 && memcmp(s, C_PAYOUT[g - 1], 34) == 0) { p->amount = a; memcpy(p->script, s, 34); }
    }
}

static uint16_t c_build(void *ctx, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    const gz_rmsg_propose_t *pr = in->msg;
    gz_close_tx_t t;
    (void)ctx;
    if (pr->p.purpose != GZ_SIGN_PURPOSE_CLOSE) return 9;
    int g = in->own_contribution_key ? w_party_of(in->own_contribution_key) : -1;
    if (g < 0 || g >= CP) return 9;
    if (in->replay && g == C_REPLAY_REFUSE) return 9;
    if (g == 0 || in->replay || C_BAD_DEF) {
        if (!c_build_plain(pr, &t)) return 9;
        if (g == 0 && !in->replay && C_HOST_CHECKS && !C_BAD_DEF) {
            /* H40 item 10: the host's own check against its plan and the answers */
            gz_close_proposal_t q;
            gz_close_member_t f = V[1].m;
            uint32_t who = 0;
            c_proposal(pr, &q);
            f.me = 0;
            if (gz_close_host_check(&f, &q, C_AMOUNTS_SAID, &who) != GZ_CCL_NONE) return 141;
        }
        return c_def(pr, &t, out);
    }
    view_t *v = &V[g];
    gz_close_proposal_t q;
    v->builds++;
    v->last_n_prior = in->n_prior;
    if (in->n_prior) { v->prior0_len = in->prior_len[0]; memcpy(v->prior0, in->prior_tx[0], in->prior_len[0]); }
    for (size_t i = 0; i < in->n_prior; i++) c_prior_of((uint32_t)g, in->prior_tx[i], in->prior_len[i], &v->prior[i]);
    v->m.prior = v->prior; v->m.n_prior = in->n_prior;
    c_proposal(pr, &q);
    uint16_t why = gz_close_member_check(&v->m, &q, &t, &v->last_cc);
    v->last_refusal = why;
    if (why) return why;
    return c_def(pr, &t, out);
}

/* At signing: the checks again, on the proposal the round holds (close.md 5: "at signing"). */
static uint16_t c_may_sign(void *ctx, const gz_sign_round_t *r)
{
    const w_hctx_t *hc = ctx;
    uint32_t g = hc->g;
    gz_sign_msg_t m;
    static gz_rmsg_propose_t pr;
    gz_close_proposal_t q;
    gz_close_tx_t t;
    gz_cc_t cc;
    if (g == 0 || g >= CP) return 9;
    V[g].may_signs++;
    if (V[g].refuse_at_sign) return V[g].refuse_at_sign;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &m) || gz_rmsg_propose_decode(m.records, m.records_len, &pr) != GZ_RMSG_OK)
        return 9;
    c_proposal(&pr, &q);
    uint16_t why = gz_close_member_check(&V[g].m, &q, &t, &cc);
    if (why) return why;
    if (t.len != r->def.items[0].tx_len || memcmp(t.tx, gz_sign_item_tx(&r->def, 0), t.len) != 0) return 2;
    return 0;
}

static void c_config(harness_t *h, uint32_t g)
{
    h->p[g].e->cfg.build = c_build;
    h->p[g].e->cfg.retry = NULL;
    h->p[g].e->cfg.may_sign = g ? c_may_sign : NULL;
}

static void c_init(harness_t *h)
{
    h_init(h, CM);
    for (uint32_t g = 0; g < h->n; g++) c_config(h, g);
}

/* A crash of party g: memory gone, the journal kept; built again (with the close hooks) and started. */
static gz_status_t c_restart(harness_t *h, uint32_t g)
{
    gz_sign_wipe(h->p[g].e);
    h_build(h, g);
    c_config(h, g);
    return h_start(h, g);
}

static gz_tree_proposal_t C_P;
static gz_status_t c_begin(harness_t *h, uint16_t attempt)
{
    gz_sign_begin_t b;
    gz_action_list_t list;
    c_records();
    memset(&C_P, 0, sizeof C_P);
    C_P.purpose = GZ_SIGN_PURPOSE_CLOSE;
    C_P.terms_version = 1;
    w_terms(C_P.terms_digest);
    memcpy(C_P.funding_txid, C_FUND_TXID, 32);
    C_P.funding_vout = 0;
    C_P.funding_amount = C_FUNDING;
    memcpy(C_P.funding_script, C_BAD_DEF == 1 ? C_FUND_SCRIPT_BAD : C_FUND_SCRIPT, 34);
    C_P.funding_script_len = 34;
    C_P.participants = C_PARTS;
    C_P.n_participants = CP;
    C_P.n_tiers = 1;
    C_P.tier_sizes[0] = C_BAD_DEF == 2 ? 2 : 1;
    C_P.nonces_due_ms = h->builder.nonces_due_ms;
    C_P.sigs_due_ms = 30000;
    memset(&b, 0, sizeof b);
    b.p = &C_P; b.scope = C_SCOPE; b.check_id = C_CHECK; b.has_attempt = 1; b.attempt = attempt;
    b.close_amounts = C_AMOUNTS_BE; b.n_close_amounts = CM;
    b.close_host_script = C_BAD_DEF == 2 ? C_FUND_SCRIPT : C_HOST_SCRIPT; b.close_feerate = C_FEERATE;
    b.close_answers = C_ANSWERS; b.close_answers_len = C_ANSWERS_LEN;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    gz_status_t st = gz_sign_begin(h->p[0].e, &b, &list);
    if (st == GZ_OK) h_apply(h, 0, &list);
    return st;
}

/* Party g's round of attempt `attempt`, or NULL. */
static gz_sign_round_t *c_round(harness_t *h, uint32_t g, uint16_t attempt)
{
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        gz_sign_round_t *r = &h->p[g].e->rounds[k];
        if (r->state != GZ_SIGN_ROUND_FREE && r->attempt == attempt && memcmp(r->check_id, C_CHECK, 32) == 0) return r;
    }
    return NULL;
}

static int has_outcome(const int *o, size_t n, int kind)
{
    for (size_t i = 0; i < n; i++) if (o[i] == kind) return 1;
    return 0;
}
static int member_outcome(const harness_t *h, uint32_t g, int kind, int *released)
{
    size_t n = h->builder.m_n_outcomes[g] < 8 ? h->builder.m_n_outcomes[g] : 8;
    for (size_t i = 0; i < n; i++)
        if (h->builder.m_outcomes[g][i] == kind) { if (released) *released = h->builder.m_released[g][i]; return 1; }
    return 0;
}

/* The abort reason party g last sent, or -1. */
static int last_abort(const harness_t *h, uint32_t g)
{
    int reason = -1;
    for (size_t i = 0; i < h->n_sent; i++) {
        gz_sign_msg_t m;
        if (h->sent[i].party == g && h->sent[i].kind == GZ_SIGN_MSG_ABORT && gz_sign_decode(h->sent[i].b, h->sent[i].len, &m))
            reason = (int)m.reason;
    }
    return reason;
}

/* The host's final signature on attempt `attempt`, as a signed transaction: its length, or 0. */
static size_t c_signed(harness_t *h, uint16_t attempt, uint8_t *out, size_t cap)
{
    gz_sign_round_t *r = c_round(h, 0, attempt);
    if (!r || r->state != GZ_SIGN_ROUND_DONE) return 0;
    return gz_sign_tx_attach(gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, r->final_sig[0], out, cap);
}

/* Output v of a transaction's bytes. */
static int c_output(const uint8_t *tx, size_t len, uint32_t v, uint64_t *amount, uint8_t script[34], size_t *slen)
{
    gz_sign_tx_t t;
    const uint8_t *s;
    if (!gz_sign_tx_parse(tx, len, &t) || !gz_sign_tx_output(&t, v, amount, &s, slen) || *slen > 34) return 0;
    memcpy(script, s, *slen);
    return 1;
}

/* Every member's partial signature is out on the scope (T-CL-18: no unpause). */
static int all_out(harness_t *h)
{
    for (uint32_t g = 1; g < h->n; g++) if (gz_sign_partials_out(h->p[g].e, C_SCOPE) == GZ_SIGN_OUT_NONE) return 0;
    return 1;
}

/* ---- the tests ---- */

/* S14a, INTERIM: all sign and close. The close is V-CL-2's: the host's 82,558 and the anchor of 240,
 * fee 13; the final signature spends the funding output; every party held it, nothing acked;
 * each member stays paused (its partial out) until the close is resolved, through any number of
 * ticks: an unresolved close is never Abandoned (6.5, T-CL-18). */
static void test_all_sign_interim(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    uint8_t stx[1024], spk[34];
    uint64_t a;
    size_t sl;
    c_world(zero, 0);
    c_init(&h);
    h.p[1].e->cfg.unfinished_ticks = h.p[2].e->cfg.unfinished_ticks = h.p[3].e->cfg.unfinished_ticks = 3;
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    size_t n = c_signed(&h, 1, stx, sizeof stx);
    CHECK(n > 0 && gz_sign_tx_verify(w_ctx(), stx, n, C_FUNDING, C_FUND_SCRIPT));
    CHECK(c_output(stx, n, 0, &a, spk, &sl) && a == 82558 && sl == 34 && memcmp(spk, C_HOST_SCRIPT, 34) == 0);
    CHECK(c_output(stx, n, 1, &a, spk, &sl) && a == 240 && sl == 4 && memcmp(spk, "\x51\x02\x4e\x73", 4) == 0);
    CHECK(!c_output(stx, n, 2, &a, spk, &sl));
    CHECK(has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_CLOSE_HELD));
    for (uint32_t g = 1; g < CP; g++) {
        gz_sign_round_t *r = c_round(&h, g, 1);
        int rel = 0;
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
        CHECK(member_outcome(&h, g, GZ_SIGN_OUTCOME_CLOSE_HELD, &rel) && rel);
        CHECK(V[g].builds == 1 && V[g].may_signs == 1);
        /* every member signed the host's close byte for byte */
        CHECK(r && r->def.items[0].tx_len == c_round(&h, 0, 1)->def.items[0].tx_len &&
              memcmp(gz_sign_item_tx(&r->def, 0), gz_sign_item_tx(&c_round(&h, 0, 1)->def, 0), r->def.items[0].tx_len) == 0);
        CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_ACK) == 0);   /* a close waits on no ack */
    }
    CHECK(all_out(&h));
    h_ticks(&h, 40);
    for (uint32_t g = 1; g < CP; g++) { gz_sign_round_t *r = c_round(&h, g, 1); CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE); }
    CHECK(all_out(&h));
    /* a reconnect to the host: a held close misses nothing, so nothing is sent (no status request, no
     * partial signature again); still held, still out */
    for (uint32_t g = 1; g < CP; g++) {
        size_t sent = h.n_sent;
        CHECK(h_connect(&h, g, 0) == GZ_OK);
        CHECK(h.n_sent == sent);
        gz_sign_round_t *r = c_round(&h, g, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    }
    CHECK(all_out(&h) && h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED] == 0);
    /* a restart keeps it held: the signed record replays to Complete, still out */
    CHECK(c_restart(&h, 2) == GZ_OK);
    {
        gz_sign_round_t *r = c_round(&h, 2, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && gz_sign_partials_out(h.p[2].e, C_SCOPE) != GZ_SIGN_OUT_NONE);
    }
    h_ticks(&h, 20);
    CHECK(all_out(&h));
    /* resolved from the chain (the close buried): the pause may end */
    for (uint32_t g = 1; g < CP; g++) {
        gz_action_list_t list;
        gz_sign_round_t *r = c_round(&h, g, 1);
        uint8_t id[32];
        if (!r) continue;
        memcpy(id, r->id, 32);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[g].e, id, GZ_SIGN_END_LIVE, &list) == GZ_OK);
        h_apply(&h, g, &list);
        CHECK(gz_sign_partials_out(h.p[g].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
    }
    h_free(&h);
}

/* Design 2's form: each member paid exactly its own balance at its own payout script, and the
 * host the remainder (fee 21 at k = 3). */
static void test_all_sign_design2(void)
{
    harness_t h;
    uint64_t b[CM] = {1000, 2000, 0}, a;
    uint8_t stx[1024], spk[34];
    size_t sl;
    c_world(b, 1);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    size_t n = c_signed(&h, 1, stx, sizeof stx);
    CHECK(n > 0 && gz_sign_tx_verify(w_ctx(), stx, n, C_FUNDING, C_FUND_SCRIPT));
    CHECK(c_output(stx, n, 0, &a, spk, &sl) && a == 1000 && memcmp(spk, C_PAYOUT[0], 34) == 0);
    CHECK(c_output(stx, n, 1, &a, spk, &sl) && a == 2000 && memcmp(spk, C_PAYOUT[1], 34) == 0);
    CHECK(c_output(stx, n, 2, &a, spk, &sl) && a == C_FUNDING - 1000 - 2000 - 240 - 21 && memcmp(spk, C_HOST_SCRIPT, 34) == 0);
    CHECK(c_output(stx, n, 3, &a, spk, &sl) && a == 240);
    CHECK(!c_output(stx, n, 4, &a, spk, &sl));
    for (uint32_t g = 1; g < CP; g++) CHECK(member_outcome(&h, g, GZ_SIGN_OUTCOME_CLOSE_HELD, NULL));
    h_free(&h);
}

/* Review A of #281, M-pre-1 (D-s2b-3-1): a cooperative close paying every one of CM members (the paid-close
 * builds: 16, the first count whose close, 64 + 43 x 17 = 795 bytes, was past an item's old 720, and 64, the
 * engine's most, 64 + 43 x 65 = 2,859 bytes) is one item, and it signs. Asserted: the round Done at the host
 * and the close held at every member; the signed close is the rules' close (gz_close_build of the same
 * amounts, scripts and rate) byte for byte with one 64-byte witness, its final signature verifies against
 * the funding output, its length is past the old limit, and it pays each member exactly its balance to its
 * own payout script, the host the rest less the anchor's 240 and the fee. */
static void test_all_sign_paid(void)
{
    harness_t h;
    uint64_t b[CM], a, sum = 0;
    uint8_t spk[34], bare[GZ_SIGN_MAX_TX];
    static uint8_t stx[GZ_SIGN_MAX_TX + 80];
    gz_close_in_t in;
    gz_close_tx_t want;
    size_t sl;
    for (int i = 0; i < CM; i++) { b[i] = 400u + (uint64_t)i; sum += b[i]; }
    c_world(b, 1);
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, C_FUND_TXID, 32);
    in.funding_vout = 0; in.funding_amount = C_FUNDING; in.n_members = CM; in.amounts = b;
    in.payout_scripts = (const uint8_t (*)[34])C_PAYOUT;
    memcpy(in.host_script, C_HOST_SCRIPT, 34);
    in.feerate = 100;
    CHECK(gz_close_build(&in, &want) == GZ_CLOSE_OK);
    printf("  paid close at %d members: %zu bytes (an item's old limit 720, now %d)\n", CM, want.len, GZ_SIGN_MAX_TX);
    CHECK(want.len == 64u + 43u * (CM + 1u) && want.len > 720u && want.len <= GZ_SIGN_MAX_TX);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 4000000);
    size_t n = c_signed(&h, 1, stx, sizeof stx);
    CHECK(n == want.len + 68u && gz_sign_tx_verify(w_ctx(), stx, n, C_FUNDING, C_FUND_SCRIPT));
    if (n == want.len + 68u) {
        /* version, marker and flag, the body, the witness (1, 64, the signature), the lock time */
        CHECK(stx[4] == 0 && stx[5] == 1 && stx[n - 70] == 1 && stx[n - 69] == 64);
        memcpy(bare, stx, 4);
        memcpy(bare + 4, stx + 6, n - 76);
        memcpy(bare + (n - 72), stx + (n - 4), 4);
        CHECK(memcmp(bare, want.tx, want.len) == 0);
    }
    for (int i = 0; i < CM; i++)
        CHECK(c_output(stx, n, (uint32_t)i, &a, spk, &sl) && a == b[i] && sl == 34 && memcmp(spk, C_PAYOUT[i], 34) == 0);
    CHECK(c_output(stx, n, CM, &a, spk, &sl) && a == want.host_sat && sl == 34 && memcmp(spk, C_HOST_SCRIPT, 34) == 0);
    CHECK(want.k == CM + 1u && want.vsize == 81u + 43u * (CM + 1u) && want.fee == (want.vsize * 100u + 999u) / 1000u &&
          want.host_sat + sum + 240u + want.fee == C_FUNDING);                         /* the fee: 0.1 sat/vB */
    CHECK(c_output(stx, n, CM + 1, &a, spk, &sl) && a == 240u && sl == 4);
    CHECK(!c_output(stx, n, CM + 2, &a, spk, &sl));
    for (uint32_t g = 1; g < CP; g++) CHECK(member_outcome(&h, g, GZ_SIGN_OUTCOME_CLOSE_HELD, NULL));
    h_free(&h);
}

/* A close that underpays one member by 1 sat (record 90 says 999 where its answer says 1000) is
 * refused by every member before any partial signature (the underpaid one at CCL-7, reason 137; the
 * others at CCL-14, 141): no final signature,
 * no member paused. The host's own check (H40 item 10) is off here, as a hostile host's would be;
 * with it on, the host refuses to propose at all. */
static void test_underpay_refused(void)
{
    harness_t h;
    uint64_t b[CM] = {1000, 2000, 0};
    c_world(b, 1);
    c_init(&h);
    C_AMOUNTS_PROPOSED[0] = 999;
    uint64_t rejected = h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED];
    CHECK(c_begin(&h, 1) == GZ_OK);                   /* the honest host's own check: refused, as the outcome Failed */
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1 && h.n_sent == 0 && h.nq == 0);
    CHECK(has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_FAILED));
    C_HOST_CHECKS = 0;
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    CHECK(!has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_CLOSE_HELD));
    for (uint32_t g = 1; g < CP; g++) {
        /* the member underpaid finds its own amount wrong first (CCL-7, before CCL-14 in 5's order) */
        CHECK(last_abort(&h, g) == (int)(g == 1 ? GZ_CLOSE_R_SHAPE : GZ_CLOSE_R_ATTEST));
        CHECK(V[g].last_cc == (g == 1 ? GZ_CCL_7 : GZ_CCL_14));
        CHECK(h.p[g].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_NONCES) == 0);
        CHECK(gz_sign_partials_out(h.p[g].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
        CHECK(h.p[g].e->n_exposures == 0);
    }
    h_free(&h);
}

/* S14b: one member refuses (the person declined: CCL-3, reason 139). It sends only the abort; the
 * others release nothing (the host never sends every nonce); nothing is held, nobody is paused. */
static void test_member_refuses(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    V[2].m.approved = 0; V[2].m.declined = 1;
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    h_ticks(&h, 30);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    CHECK(last_abort(&h, 2) == GZ_CLOSE_R_APPROVAL && V[2].last_cc == GZ_CCL_3);
    CHECK(!has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_CLOSE_HELD));
    for (uint32_t g = 1; g < CP; g++) {
        CHECK(h.p[g].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        CHECK(gz_sign_partials_out(h.p[g].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
        CHECK(!member_outcome(&h, g, GZ_SIGN_OUTCOME_CLOSE_HELD, NULL));
    }
    h_free(&h);
}

/* The checks again at signing: a member whose view changed between the proposal and its partial
 * signature (here: a foreign spend of the funding output seen, reason 140) signs nothing. */
static void test_refused_at_signing(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    V[3].refuse_at_sign = GZ_CLOSE_R_LATE;
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    h_ticks(&h, 30);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    CHECK(V[3].may_signs == 1 && h.p[3].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    CHECK(gz_sign_partials_out(h.p[3].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
    CHECK(last_abort(&h, 3) >= 0);
    h_free(&h);
}

/* Without the may_sign hook a member takes no close at all (an embedding that has not wired the
 * close never signs one): reason 9, nothing released. */
static void test_no_hook_no_close(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    h.p[1].e->cfg.may_sign = NULL;
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(last_abort(&h, 1) == 9);
    CHECK(V[1].builds == 0 && h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    h_free(&h);
}

/* The hook gone between the proposal and the signing (an embedding that unwired the close, restarted
 * without it): at signing the member has nothing to check with, refuses with reason 9 and releases no
 * partial signature; the close is not signed. Control (gone 0): the hook kept, the same member signs. */
static void test_no_hook_at_signing(int gone)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    uint8_t stx[1024];
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    size_t guard = 0;
    while (h.nq && guard++ < 100000 &&
           !(h.q[0].to == 2 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_KIND_ROUND_ALL_NONCES)) h_deliver(&h, 0, 0);
    CHECK(h.nq > 0);
    CHECK(V[2].builds == 1 && h.p[2].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 1 && V[2].may_signs == 0);
    if (gone) h.p[2].e->cfg.may_sign = NULL;
    h_flush(&h, 100000);
    h_ticks(&h, 30);
    if (gone) {
        CHECK(last_abort(&h, 2) == 9 && V[2].may_signs == 0);
        CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        CHECK(gz_sign_partials_out(h.p[2].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
        CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    } else {
        CHECK(last_abort(&h, 2) < 0 && V[2].may_signs == 1);
        CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);
        CHECK(c_signed(&h, 1, stx, sizeof stx) > 0);
    }
    h_free(&h);
}

/* The host's round_propose to member `to`, with record 28 (a creation record: the anchors) of one byte put in
 * its place (creation 1), or with an odd record no reader knows before the signature (creation 0), signed by
 * the host again; queued in place of the one it sent. */
static void c_edit_propose(harness_t *h, uint32_t to, int creation)
{
    static uint8_t out[GZ_SIGN_MAX_MSG + 512];
    size_t i, len, at = GZ_RMSG_HEADER;
    for (i = 0; i < h->nq; i++)
        if (h->q[i].from == 0 && h->q[i].to == to && h_kind_of(h->q[i].b, h->q[i].len) == GZ_KIND_ROUND_PROPOSE) break;
    CHECK(i < h->nq);
    if (i >= h->nq) return;
    const uint8_t *b = h->q[i].b;
    len = h->q[i].len;
    if (!creation) len = w_pad(b, len, 5, 0, out);
    else {
        /* the records' types increase: record 28 goes before the first of a greater type */
        while (at < len - 66) {
            size_t l, hl;
            if (b[at + 1] < 253) { l = b[at + 1]; hl = 2; }
            else if (b[at + 1] == 0xfd) { l = (size_t)b[at + 2] << 8 | b[at + 3]; hl = 4; }
            else { l = (size_t)b[at + 2] << 24 | (size_t)b[at + 3] << 16 | (size_t)b[at + 4] << 8 | b[at + 5]; hl = 6; }
            if (b[at] > 28) break;
            at += hl + l;
        }
        memcpy(out, b, at);
        out[at] = 28; out[at + 1] = 1; out[at + 2] = 1;
        memcpy(out + at + 3, b + at, len - at);
        len += 3;
        w_resign(out, len, 0);
    }
    free(h->q[i].b);
    h->q[i].b = malloc(len);
    if (!h->q[i].b) abort();
    memcpy(h->q[i].b, out, len);
    h->q[i].len = len;
}

/* A close proposal carrying a creation record, signed by the host, is refused with reason 9 by the member
 * that receives it before anything is built: no nonce, no partial signature, nothing out, and no close.
 * Control (creation 0): the same proposal with an unknown odd record instead is built and signed by that
 * member, and the close is signed. */
static void test_close_with_creation_record(int creation)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    uint8_t stx[1024];
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    c_edit_propose(&h, 2, creation);
    h_flush(&h, 100000);
    h_ticks(&h, 30);
    if (creation) {
        CHECK(last_abort(&h, 2) == 9);
        CHECK(V[2].builds == 0 && V[2].may_signs == 0);
        CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0 && h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        CHECK(gz_sign_partials_out(h.p[2].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
        CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    } else {
        CHECK(last_abort(&h, 2) < 0);
        CHECK(V[2].builds == 1 && h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);
        CHECK(c_signed(&h, 1, stx, sizeof stx) > 0);
    }
    h_free(&h);
}

/* Deliver everything but what `from` sends of `kind` (lost: it went silent there). */
static void flush_silent(harness_t *h, uint32_t from, uint8_t kind)
{
    for (size_t guard = 0; h->nq && guard < 100000; guard++) {
        if (h->q[0].from == from && h_kind_of(h->q[0].b, h->q[0].len) == kind) { h_drop_msg(h, 0); continue; }
        h_deliver(h, 0, 0);
    }
}

/* S14c: a member goes silent mid-round, after the others released their partial signatures. The
 * attempt fails at the host; the members holding a partial stay Unfinished and paused through
 * every tick (never Abandoned: a close is resolved only from the chain), and nobody holds a final
 * signature. A second attempt with identical outputs is signed by them (CCL-12: the builder is
 * handed the first attempt's close) and closes. */
static void test_silent_then_identical_retry(void)
{
    harness_t h;
    uint64_t b[CM] = {1000, 2000, 0};
    c_world(b, 1);
    c_init(&h);
    for (uint32_t g = 1; g < CP; g++) h.p[g].e->cfg.unfinished_ticks = 3;
    CHECK(c_begin(&h, 1) == GZ_OK);
    h.drop_to = 0;
    /* member 3 never sends its partial signatures */
    flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    CHECK(h.p[3].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);
    for (int t = 0; t < 40; t++) {
        for (uint32_t g = 0; g < h.n; g++) h_tick(&h, g);
        flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    }
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    CHECK(!has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_CLOSE_HELD));
    for (uint32_t g = 1; g < CP; g++) {
        gz_sign_round_t *r = c_round(&h, g, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED);
        CHECK(gz_sign_partials_out(h.p[g].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    }
    /* attempt 2, the same outputs: the members are handed attempt 1's close and sign */
    CHECK(c_begin(&h, 2) == GZ_OK);
    h_flush(&h, 100000);
    size_t n = c_signed(&h, 2, stx, sizeof stx);
    CHECK(n > 0 && gz_sign_tx_verify(w_ctx(), stx, n, C_FUNDING, C_FUND_SCRIPT));
    for (uint32_t g = 1; g < CP; g++) {
        gz_sign_round_t *r1 = c_round(&h, g, 1), *r2 = c_round(&h, g, 2);
        CHECK(V[g].last_n_prior == 1 && r1 && V[g].prior0_len == r1->def.items[0].tx_len &&
              memcmp(V[g].prior0, gz_sign_item_tx(&r1->def, 0), V[g].prior0_len) == 0);
        CHECK(r2 && r2->state == GZ_SIGN_ROUND_COMPLETE);
        CHECK(r1 && r1->state == GZ_SIGN_ROUND_UNFINISHED);   /* still held: either may confirm */
    }
    /* both attempts pay every member identically (6.5) */
    {
        gz_sign_round_t *a1 = c_round(&h, 1, 1), *a2 = c_round(&h, 1, 2);
        uint64_t x1, x2;
        uint8_t s1[34], s2[34];
        size_t l1, l2;
        for (uint32_t v = 0; a1 && a2 && v < 3; v++) {
            CHECK(c_output(gz_sign_item_tx(&a1->def, 0), a1->def.items[0].tx_len, v, &x1, s1, &l1) &&
                  c_output(gz_sign_item_tx(&a2->def, 0), a2->def.items[0].tx_len, v, &x2, s2, &l2) && x1 == x2 && memcmp(s1, s2, 34) == 0);
        }
    }
    h_free(&h);
}

/* RULE:CLOSE_PRIOR_LIST, which earlier attempts the builder is handed (CCL-12, close.md 6.5): every one that
 * may hold this member's partial signature, and no other. (1) Attempt 1 with the members' partial signatures
 * out and its result withheld: still Active, it is handed over with attempt 2. (2) Attempt 1 still in its nonce
 * step (Active, no partial out): attempt 2 is handed nothing. The host's attempt 1 fails at its own deadline
 * while the members, untouched by time, hold theirs as they were. (test_silent_then_identical_retry has the
 * Unfinished case.) */
static void test_prior_list_active(void)
{
    static const char *const how[2] = {"partials out", "nonce step"};
    for (int k = 0; k < 2; k++) {
        harness_t h;
        uint64_t b[CM] = {1000, 2000, 0};
        c_world(b, 1);
        c_init(&h);
        CHECK(c_begin(&h, 1) == GZ_OK);
        h.drop_to = 0;
        for (size_t guard = 0; h.nq && guard < 100000; guard++) {
            uint8_t kind = h_kind_of(h.q[0].b, h.q[0].len);
            int keep = k == 0 ? !(h.q[0].from == 0 && (kind == GZ_SIGN_MSG_RESULT || kind == GZ_SIGN_MSG_COMPLETE))
                              : (h.q[0].from == 0 && kind == GZ_SIGN_MSG_PROPOSE);
            if (keep) h_deliver(&h, 0, 0); else h_drop_msg(&h, 0);
        }
        for (uint32_t g = 1; g < CP; g++) {
            gz_sign_round_t *r = c_round(&h, g, 1);
            CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial == (k == 0));
        }
        for (int t = 0; t < 200 && c_round(&h, 0, 1) && c_round(&h, 0, 1)->state == GZ_SIGN_ROUND_ACTIVE; t++) {
            h_tick(&h, 0);
            while (h.nq) h_drop_msg(&h, 0);
        }
        CHECK(c_round(&h, 0, 1) && c_round(&h, 0, 1)->state != GZ_SIGN_ROUND_ACTIVE);
        for (uint32_t g = 1; g < CP; g++) V[g].last_n_prior = 99;
        CHECK(c_begin(&h, 2) == GZ_OK);
        for (size_t guard = 0; h.nq && guard < 100000; guard++) {
            if (h.q[0].from == 0 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_PROPOSE) h_deliver(&h, 0, 0);
            else h_drop_msg(&h, 0);
        }
        for (uint32_t g = 1; g < CP; g++) {
            gz_sign_round_t *r1 = c_round(&h, g, 1);
            if (k == 0) {
                CHECK(V[g].last_n_prior == 1 && r1 && V[g].prior0_len == r1->def.items[0].tx_len &&
                      memcmp(V[g].prior0, gz_sign_item_tx(&r1->def, 0), V[g].prior0_len) == 0);   /* Kills core/signing/signing.c:1167 ==->!= */ /* Kills core/signing/signing.c:1167 !(?=[a-z(])-> */
            } else {
                CHECK(V[g].last_n_prior == 0);                           /* Kills core/signing/signing.c:1167 &&->|| */
            }
            CHECK(c_round(&h, g, 2) != NULL);
            if (V[g].last_n_prior != (k == 0 ? 1u : 0u)) printf("  %s: member %u handed %zu earlier attempts\n", how[k], (unsigned)g, V[g].last_n_prior);
        }
        h_free(&h);
    }
}

/* A round of a member that released its partial signature and then left memory (evicted, or
 * restarted before the result) cannot be compared with a new attempt: the new attempt is refused
 * with busy (6) until it is resolved (RULE:CLOSE_PRIOR_UNHELD). */
static void test_unheld_prior_busy(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    /* member 1's round leaves memory, its exposure kept */
    gz_sign_round_t *r = c_round(&h, 1, 1);
    CHECK(r != NULL);
    if (r) {
        keep_exposed_state(h.p[1].e, r);                 /* as a slot taken for another round does */
        memset(r, 0, sizeof *r);
    }
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) != GZ_SIGN_OUT_NONE);
    /* left memory, it is still never Abandoned: only the chain resolves a close (6.5) */
    h.p[1].e->cfg.unfinished_ticks = 3;
    for (int t = 0; t < 20; t++) h_tick(&h, 1);
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    h_host_settle(&h);
    CHECK(c_begin(&h, 2) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(last_abort(&h, 1) == 6 && h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 2, stx, sizeof stx) == 0);
    h_free(&h);
}

/* A close's earlier attempts (CCL-12, RULE:CLOSE_PRIOR_LIST) and its unheld ones (RULE:CLOSE_PRIOR_UNHELD) are
 * read from the engine's slots and exposure entries only:
 * (a) member 1's first attempt, its partial signature out, copied to the place just past the slots (the
 *     start of the host's compact area, which a member never uses) and its slot cleared: the second attempt
 *     hands the builder no earlier attempt;
 * (b) the attempt left memory with its exposure entry (as in test_unheld_prior_busy), the entry made to name
 *     another funding output: it does not hold the second attempt back, which member 1 signs;
 * (c) the same entry left in place just past the count of entries: the same. */
static void sv_deliver_proposals(harness_t *h)
{
    for (size_t guard = 0; h->nq && guard < 100000; guard++) {
        if (h->q[0].from == 0 && h_kind_of(h->q[0].b, h->q[0].len) == GZ_SIGN_MSG_PROPOSE) h_deliver(h, 0, 0);
        else h_drop_msg(h, 0);
    }
}
static void test_sv_close_prior_bounds(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = c_round(&h, 1, 1);
    int fits = offsetof(gz_sign_t, kept) == offsetof(gz_sign_t, rounds) + sizeof e->rounds && sizeof e->kept >= sizeof(gz_sign_round_t);
    CHECK(r && r->ever_partial && fits);
    for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) CHECK(!e->kept[k].used);
    if (r && fits) {
        gz_sign_round_t *past = (gz_sign_round_t *)(void *)e->kept;
        memcpy(past, r, sizeof *r);
        memset(r, 0, sizeof *r);
        h_host_settle(&h);
        V[1].last_n_prior = 99;
        CHECK(c_begin(&h, 2) == GZ_OK);
        sv_deliver_proposals(&h);
        CHECK(V[1].last_n_prior == 0);   /* (a) Kills core/signing/signing.c:1163 (?<![<>=!-])<(?![<=])-><= */
        memset(past, 0, sizeof *past);
    }
    h_free(&h);
    for (int k = 0; k < 2; k++) {
        c_world(zero, 0);
        c_init(&h);
        CHECK(c_begin(&h, 1) == GZ_OK);
        flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
        e = h.p[1].e;
        r = c_round(&h, 1, 1);
        CHECK(r != NULL);
        if (r) { keep_exposed_state(e, r); memset(r, 0, sizeof *r); }
        size_t n = e->n_exposures;
        CHECK(n > 0 && e->exposed[n - 1].purpose == GZ_SIGN_PURPOSE_CLOSE && e->exposed[n - 1].state != GZ_SIGN_ROUND_FREE);
        if (n > 0 && k == 0) e->exposures[n - 1].funding.vout ^= 1;   /* (b) */
        if (n > 0 && k == 1) e->n_exposures = n - 1;                  /* (c) */
        h_host_settle(&h);
        CHECK(c_begin(&h, 2) == GZ_OK);
        h_flush(&h, 100000);
        /* (b) Kills core/signing/signing.c:1174 &&->|| ; (c) Kills core/signing/signing.c:1170 (?<![<>=!-])<(?![<=])-><= */
        CHECK(last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 2);
        h_free(&h);
    }
}

/* The close's C10 guards (RULE:CLOSE_C10, RULE:CLOSE_C10_EXPOSED) read the slots and the entries only: a
 * creation round Unfinished on the close's funding output, put at the place just past the slots (the start of
 * the host's compact area, which a member never uses), does not hold the close back, nor does such an exposure
 * entry just past the count of entries; the control: the same round in a slot refuses it busy (6). */
static void test_sv_close_c10_slots(void)
{
    for (int k = 0; k < 3; k++) {
        harness_t h;
        uint64_t zero[CM] = {0};
        c_world(zero, 0);
        c_init(&h);
        CHECK(c_begin(&h, 1) == GZ_OK);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *hr = c_round(&h, 0, 1);
        if (k == 2) {
            size_t n = e->n_exposures;
            CHECK(hr && n < GZ_SIGN_MAX_EXPOSURES);
            if (!hr || n >= GZ_SIGN_MAX_EXPOSURES) { h_free(&h); continue; }
            gz_sign_exposed_t *x = &e->exposed[n];
            memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
            x->state = GZ_SIGN_ROUND_UNFINISHED; x->purpose = GZ_SIGN_PURPOSE_CREATION; memset(x->round_id, 0x72, 32);
            memcpy(e->exposures[n].funding.txid, hr->def.funding_txid, 32); e->exposures[n].funding.vout = hr->def.funding_vout;
            h_flush(&h, 100000);
            CHECK(last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);   /* Kills core/signing/signing.c:1213 (?<![<>=!-])<(?![<=])-><= */
            memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
            h_free(&h);
            continue;
        }
        int fits = offsetof(gz_sign_t, kept) == offsetof(gz_sign_t, rounds) + sizeof e->rounds && sizeof e->kept >= sizeof(gz_sign_round_t);
        CHECK(hr && fits && e->rounds[0].state == GZ_SIGN_ROUND_FREE);
        for (int i = 0; i < GZ_SIGN_MAX_KEPT; i++) CHECK(!e->kept[i].used);
        if (!hr || !fits) { h_free(&h); continue; }
        gz_sign_round_t *o = k == 0 ? (gz_sign_round_t *)(void *)e->kept : &e->rounds[0];
        memset(o, 0, sizeof *o);
        o->state = GZ_SIGN_ROUND_UNFINISHED; o->def.purpose = GZ_SIGN_PURPOSE_CREATION;
        memset(o->id, 0x71, 32);
        memcpy(o->def.funding_txid, hr->def.funding_txid, 32); o->def.funding_vout = hr->def.funding_vout;
        h_flush(&h, 100000);
        if (k == 0) CHECK(last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);   /* Kills core/signing/signing.c:1206 (?<![<>=!-])<(?![<=])-><= */
        else CHECK(last_abort(&h, 1) == 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        memset(o, 0, sizeof *o);
        h_free(&h);
    }
}

/* The close's C10 guard over the exposure entries (RULE:CLOSE_C10_EXPOSED) matches the funding outpoint whole:
 * an unresolved creation entry on another transaction's output of the same index, or on another output of the
 * same transaction, does not hold the close back; the control: the same outpoint refuses it busy (6). */
static void test_sv_close_c10_outpoint_whole(void)
{
    for (int k = 0; k < 3; k++) {
        harness_t h;
        uint64_t zero[CM] = {0};
        c_world(zero, 0);
        c_init(&h);
        CHECK(c_begin(&h, 1) == GZ_OK);
        gz_sign_t *e = h.p[1].e;
        const gz_sign_round_t *hr = c_round(&h, 0, 1);
        size_t n = e->n_exposures;
        CHECK(hr && n < GZ_SIGN_MAX_EXPOSURES);
        if (!hr || n >= GZ_SIGN_MAX_EXPOSURES) { h_free(&h); continue; }
        gz_sign_exposed_t *x = &e->exposed[n];
        memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
        x->state = GZ_SIGN_ROUND_UNFINISHED; x->purpose = GZ_SIGN_PURPOSE_CREATION; memset(x->round_id, 0x73, 32);
        memcpy(e->exposures[n].funding.txid, hr->def.funding_txid, 32); e->exposures[n].funding.vout = hr->def.funding_vout;
        if (k == 0) e->exposures[n].funding.txid[5] ^= 1;               /* another transaction, the same index */
        if (k == 1) e->exposures[n].funding.vout ^= 1;                  /* the same transaction, another output */
        e->n_exposures = n + 1;
        h_flush(&h, 100000);
        if (k < 2) CHECK(last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1);   /* Kills core/signing/signing.c:1216 \|\|->&& */
        else CHECK(last_abort(&h, 1) == 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        memset(x, 0, sizeof *x); memset(&e->exposures[n], 0, sizeof e->exposures[n]);
        e->n_exposures = n;
        h_free(&h);
    }
}

/* Restarts at the journal points (close.md 6.4):
 * MJ1, after the nonce and before the partial signature: the secret nonce is memory only, so the
 *   restarted member never signs that round (reason 3) and the attempt fails; nothing is held.
 * MJ2, after the partial signature: the restarted member keeps it out (paused) and sends it again,
 *   byte for byte; the round completes and every member holds the close. */
static void test_restart_j1(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    /* deliver until member 2 has sent its nonces, then crash it before the host's every-nonce message */
    while (h.nq && h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == 0) h_deliver(&h, 0, 0);
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == 1);
    CHECK(c_restart(&h, 2) == GZ_OK);
    h_flush(&h, 100000);
    h_ticks(&h, 30);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    CHECK(gz_sign_partials_out(h.p[2].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
    CHECK(last_abort(&h, 2) == 3);
    h_free(&h);
}

static void test_restart_j2(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    /* member 2's partial signatures are sent and lost; it crashes */
    while (h.nq && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0) {
        h_deliver(&h, 0, 0);
    }
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 1);
    for (size_t i = 0; i < h.nq;) if (h.q[i].from == 2) h_drop_msg(&h, i); else i++;
    const h_sent_t *first = h_sent_kind(&h, 2, GZ_SIGN_MSG_PARTIALS, 0);
    uint8_t copy[GZ_SIGN_MAX_MSG];
    size_t clen = first ? first->len : 0;
    if (first) memcpy(copy, first->b, clen);
    CHECK(c_restart(&h, 2) == GZ_OK);
    CHECK(gz_sign_partials_out(h.p[2].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    for (int t = 0; t < 10 && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) < 2; t++) {
        for (uint32_t g = 0; g < h.n; g++) h_tick(&h, g);
        h_connect(&h, 2, 0);
        h_flush(&h, 100000);
    }
    const h_sent_t *again = h_sent_kind(&h, 2, GZ_SIGN_MSG_PARTIALS, 1);
    CHECK(again && again->len == clen && memcmp(again->b, copy, clen) == 0);
    CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);   /* no second partial: the saved one resent */
    h_flush(&h, 100000);
    h_ticks(&h, 5);
    uint8_t stx[1024];
    size_t n = c_signed(&h, 1, stx, sizeof stx);
    CHECK(n > 0 && gz_sign_tx_verify(w_ctx(), stx, n, C_FUNDING, C_FUND_SCRIPT));
    for (uint32_t g = 1; g < CP; g++) {
        gz_sign_round_t *r = c_round(&h, g, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    }
    CHECK(all_out(&h));
    h_free(&h);
}

/* A close is one item every participant signs (6.3). A definition that leaves one out (bad 1: on a
 * funding output of the others' keys), or that adds a second transaction for everyone to sign (bad 2:
 * one spending the close's own output), is refused where it is read, the host's own read-back
 * included: nothing is proposed, the attempt Failed, no member asked. */
static void test_one_item_all_signers(int bad)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    C_BAD_DEF = bad;
    uint64_t rejected = h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED];
    CHECK(c_begin(&h, 1) == GZ_OK);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED] == rejected + 1);
    CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_PROPOSE) == 0 && h.nq == 0);
    CHECK(has_outcome(h.builder.outcomes, h.builder.n_outcomes, GZ_SIGN_OUTCOME_FAILED));
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    h_free(&h);
}

/* C10 with the close's exception (close.md 6.5): a member with an unresolved creation round on the
 * funding output, in memory or only as its exposure record, takes no close on it (busy, 6). */
static void test_c10_creation_round(int evicted)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    gz_sign_t *e = h.p[1].e;
    if (evicted) {
        size_t n = e->n_exposures;
        memset(&e->exposures[n], 0, sizeof e->exposures[n]);
        memset(&e->exposed[n], 0, sizeof e->exposed[n]);
        memcpy(e->exposures[n].funding.txid, C_FUND_TXID, 32);
        e->exposures[n].funding.vout = 0;
        e->exposed[n].round_id[0] = 0xc1;
        e->exposed[n].state = GZ_SIGN_ROUND_UNFINISHED;
        e->exposed[n].purpose = GZ_SIGN_PURPOSE_CREATION;
        e->exposed[n].has_scope = 1;
        memset(e->exposed[n].scope, 0x5c, 32);
        e->n_exposures = n + 1;
    } else {
        gz_sign_round_t *r = &e->rounds[GZ_SIGN_MAX_ROUNDS - 1];
        CHECK(r->state == GZ_SIGN_ROUND_FREE);
        memset(r, 0, sizeof *r);
        r->state = GZ_SIGN_ROUND_UNFINISHED;
        r->def.purpose = GZ_SIGN_PURPOSE_CREATION;
        memcpy(r->def.funding_txid, C_FUND_TXID, 32);
        r->def.funding_vout = 0;
        memset(r->def.outer_digest, 0x5c, 32);
        r->id[0] = 0xc1;
    }
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(last_abort(&h, 1) == 6);
    CHECK(e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    uint8_t stx[1024];
    CHECK(c_signed(&h, 1, stx, sizeof stx) == 0);
    if (!evicted) memset(&e->rounds[GZ_SIGN_MAX_ROUNDS - 1], 0, sizeof e->rounds[0]);
    h_free(&h);
}

/* A host restart after the close is held (MJ3 at the host): the completed record replays to Done,
 * and the final signature is still there to broadcast. */
static void test_host_restart_done(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    h_flush(&h, 100000);
    uint8_t before[1024], after[1024];
    size_t n1 = c_signed(&h, 1, before, sizeof before);
    CHECK(n1 > 0);
    CHECK(c_restart(&h, 0) == GZ_OK);
    size_t n2 = c_signed(&h, 1, after, sizeof after);
    CHECK(n2 == n1 && memcmp(before, after, n1) == 0 && gz_sign_tx_verify(w_ctx(), after, n2, C_FUNDING, C_FUND_SCRIPT));
    h_free(&h);
}

/* revclose1 F1 (L1): a close round with this member's partial signature out ends only by the chain (Closed =
 * LIVE, Dead = DEAD; close.md 2, R2). An ABANDONED or NOT_LIVE end handed to gz_sign_resolve, or a stale
 * scope dropped (outcome 0: the round held; DROP_LEFT: the round had already left memory), must not end the
 * pause; the close buried then does. */
#define DROP_LEFT 0xffu
static void test_rev_close_only_chain_resolves(uint8_t outcome)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    for (int t = 0; t < 40; t++) { for (uint32_t g = 0; g < h.n; g++) h_tick(&h, g); flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS); }
    gz_sign_round_t *r = c_round(&h, 1, 1);
    CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED);
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    if (r) {
        uint8_t id[32];
        gz_action_list_t list;
        memcpy(id, r->id, 32);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        uint64_t ignored = h.p[1].e->counters[GZ_SIGN_COUNT_IGNORED];
        if (outcome == DROP_LEFT) {
            keep_exposed_state(h.p[1].e, r);                 /* it leaves memory, as a slot taken for another round */
            memset(r, 0, sizeof *r);
            gz_sign_drop_scope(h.p[1].e, C_SCOPE);
            gz_sign_exposed_t *x = exposed_of(h.p[1].e, id);
            CHECK(x && x->purpose == GZ_SIGN_PURPOSE_CLOSE && x->state == GZ_SIGN_ROUND_UNFINISHED && !x->save_abandoned);
        } else if (outcome) {
            CHECK(gz_sign_resolve(h.p[1].e, id, outcome, &list) == GZ_OK);
            CHECK(list.count == 0 && h.p[1].e->counters[GZ_SIGN_COUNT_IGNORED] == ignored + 1);   /* nothing saved */
            h_apply(&h, 1, &list);
            CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED);
        } else {
            gz_sign_drop_scope(h.p[1].e, C_SCOPE);
            gz_sign_exposed_t *x = exposed_of(h.p[1].e, id);
            CHECK(x && x->purpose == GZ_SIGN_PURPOSE_CLOSE && x->state == GZ_SIGN_ROUND_UNFINISHED && !x->save_abandoned);
        }
        CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);   /* still paused: partial out */
        /* the chain ends it: the close buried (Closed, LIVE) */
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_LIVE, &list) == GZ_OK && list.count >= 1);
        h_apply(&h, 1, &list);
        CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
    }
    h_free(&h);
}

/* revclose1 F2: a member restarts with its close partial out and its round not taken up again (the
 * builder no longer rebuilds it): the exposure must read back as a close (purpose 4), so that the
 * unfinished deadline never makes it Abandoned and the member stays paused (close.md 2, R2; 7.2 J2). */
static void test_rev_unheld_close_after_restart(void)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    CHECK(c_begin(&h, 1) == GZ_OK);
    flush_silent(&h, 3, GZ_SIGN_MSG_PARTIALS);
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    C_REPLAY_REFUSE = 1;
    CHECK(c_restart(&h, 1) == GZ_OK);
    C_REPLAY_REFUSE = -1;
    CHECK(c_round(&h, 1, 1) == NULL);                                   /* not held: only its exposure */
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
    h.p[1].e->cfg.unfinished_ticks = 3;
    for (int t = 0; t < 30; t++) h_tick(&h, 1);
    CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);  /* never Abandoned: still paused */
    /* its exposure entry: a close's, Unfinished; an Abandoned or not-live end is no end of a close (revclose1 L1);
     * the chain's Dead is */
    gz_sign_exposed_t *x = NULL;
    for (size_t i = 0; i < h.p[1].e->n_exposures; i++)
        if (h.p[1].e->exposed[i].has_scope && memcmp(h.p[1].e->exposed[i].scope, C_SCOPE, 32) == 0) x = &h.p[1].e->exposed[i];
    CHECK(x && x->purpose == GZ_SIGN_PURPOSE_CLOSE && x->state == GZ_SIGN_ROUND_UNFINISHED);
    if (x) {
        uint8_t id[32];
        gz_action_list_t list;
        memcpy(id, x->round_id, 32);
        for (uint8_t end = GZ_SIGN_END_ABANDONED;; end = GZ_SIGN_END_NOT_LIVE) {
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_resolve(h.p[1].e, id, end, &list) == GZ_OK && list.count == 0);
            CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_THIS);
            if (end == GZ_SIGN_END_NOT_LIVE) break;
        }
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, id, GZ_SIGN_END_DEAD, &list) == GZ_OK && list.count >= 1);
        h_apply(&h, 1, &list);
        CHECK(gz_sign_partials_out(h.p[1].e, C_SCOPE) == GZ_SIGN_OUT_NONE);
    }
    h_free(&h);
}

/* H11 is creation's rule (RULE:H11_CREATION_ONLY): a close of the lobby holding this member's partial signature,
 * held in memory or left memory, has no funding inputs a later creation of that lobby could double, so it does not
 * refuse that creation. The same entry as a creation attempt's does (the rule is live). */
static void test_h11_skips_close(int exposed)
{
    harness_t h;
    uint64_t zero[CM] = {0};
    c_world(zero, 0);
    c_init(&h);
    gz_sign_t *e = h.p[1].e;
    gz_sign_round_t *r = &e->rounds[GZ_SIGN_MAX_ROUNDS - 1], *o = &e->rounds[GZ_SIGN_MAX_ROUNDS - 2];
    CHECK(r->state == GZ_SIGN_ROUND_FREE && o->state == GZ_SIGN_ROUND_FREE);
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_ACTIVE;                         /* a creation of the lobby on another funding */
    r->def.purpose = GZ_SIGN_PURPOSE_CREATION;
    memcpy(r->def.outer_digest, C_SCOPE, 32);
    memset(r->def.funding_txid, 0x2f, 32);
    memset(r->fin[0], 0x3a, 36); r->n_fin = 1;
    r->id[0] = 0xd2;
    size_t n = e->n_exposures;
    if (exposed) {
        memset(&e->exposures[n], 0, sizeof e->exposures[n]);
        memset(&e->exposed[n], 0, sizeof e->exposed[n]);
        memcpy(e->exposures[n].funding.txid, C_FUND_TXID, 32);
        e->exposed[n].round_id[0] = 0xc4;
        e->exposed[n].state = GZ_SIGN_ROUND_UNFINISHED;
        e->exposed[n].purpose = GZ_SIGN_PURPOSE_CLOSE;
        e->exposed[n].has_scope = 1;
        memcpy(e->exposed[n].scope, C_SCOPE, 32);
        e->n_exposures = n + 1;
    } else {
        memset(o, 0, sizeof *o);
        o->state = GZ_SIGN_ROUND_COMPLETE;                   /* the close held */
        o->def.purpose = GZ_SIGN_PURPOSE_CLOSE;
        memcpy(o->def.outer_digest, C_SCOPE, 32);
        memcpy(o->def.funding_txid, C_FUND_TXID, 32);
        o->id[0] = 0xc4;
    }
    CHECK(h11_refuses(e, r) == 0);
    if (exposed) e->exposed[n].purpose = GZ_SIGN_PURPOSE_CREATION;
    else o->def.purpose = GZ_SIGN_PURPOSE_CREATION;
    CHECK(h11_refuses(e, r) == 1);
    memset(r, 0, sizeof *r);
    memset(o, 0, sizeof *o);
    if (exposed) { memset(&e->exposed[n], 0, sizeof e->exposed[n]); e->n_exposures = n; }
    h_free(&h);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef C_PAID_ONLY
    test_all_sign_paid();
#else
    test_all_sign_interim();
    test_all_sign_design2();
    test_underpay_refused();
    test_member_refuses();
    test_refused_at_signing();
    test_no_hook_no_close();
    test_close_with_creation_record(0);
    test_close_with_creation_record(1);
    test_no_hook_at_signing(0);
    test_no_hook_at_signing(1);
    test_silent_then_identical_retry();
    test_prior_list_active();
    test_unheld_prior_busy();
    test_sv_close_prior_bounds();
    test_sv_close_c10_slots();
    test_sv_close_c10_outpoint_whole();
    test_restart_j1();
    test_restart_j2();
    test_host_restart_done();
    test_one_item_all_signers(1);
    test_one_item_all_signers(2);
    test_c10_creation_round(0);
    test_c10_creation_round(1);
    test_rev_unheld_close_after_restart();
    test_rev_close_only_chain_resolves(GZ_SIGN_END_ABANDONED);
    test_rev_close_only_chain_resolves(GZ_SIGN_END_NOT_LIVE);
    test_rev_close_only_chain_resolves(0);
    test_rev_close_only_chain_resolves(DROP_LEFT);
    test_h11_skips_close(0);
    test_h11_skips_close(1);
#endif
#ifdef W_ROUTE
    /* Routing by purpose (signing.h, close_on_keys; INTERIM until A1b): every party's engine had the signer
     * port (its stand-in) beside the key hook, and every close above signed through the key hook alone: no
     * stand-in opened, refused or signed anything, every abort and proposal included. */
    printf("  key hook calls: %lu, stand-in operations: %llu\n", W_KEY_HOOK_CALLS, (unsigned long long)w_port_total());
    CHECK(W_KEY_HOOK_CALLS > 0 && w_port_total() == 0);
#endif
    printf("  illegal-argument callbacks: %d\n", g_illegal);
    CHECK(g_illegal == 0);
    if (g_ctx) secp256k1_context_destroy(g_ctx);
    return check_done();
}
