/* The funding engine in the composite (docs/notes/composite-node.md 9 and 14;
 * docs/notes/funding.md 7): core/funding's engine behind the composite's
 * engine interface (area 0x0003, node-wide, both roles), and its hand-offs.
 * Written on integration-slice1 (P4.6), for #56 to fold in.
 *
 *   HOST, the attempt (9.2 step 1). The signing slot's begin asks for the
 *   attempt's plan first (gz_fd_plan); the proposal carries the plan's
 *   unsigned bytes and outpoint. `released` is the previous attempt's, from
 *   its signing outcome (H11).
 *
 *   HOST, the Funding outcome (14.2). Before the lobby saves Funding, H1
 *   (gz_fd_h1); a failed H1 gives the lobby Failed instead. After the lobby's
 *   save, gz_fund_host_apply in the same bracket: AUTO signs, saves and
 *   broadcasts; CONFIRM waits for the person.
 *
 *   MEMBER, the Complete outcome: gz_fund_member_acked, with what the round
 *   holds (the funding transaction from the proposal's record 18).
 *
 *   THE REPORT HOOK: Live gives the lobby Active (both roles) and, on a
 *   member, gz_sign_resolve live; Dead and abandoned resolve the member's
 *   round; the lobby has no Failed with cancel reason 4 yet (integration.md
 *   W13), so the lobby is told nothing for them.
 *
 * Every call into another engine from here is nested as in signslot.c: the
 * callee's actions are its own, and no engine is entered from its own hook. */
#include "internal.h"
#include "gazpacho/node_read.h"
#ifdef GZ_TEST_KINDS
#include "gazpacho/test_engine.h"
#endif
#include <string.h>

/* A funding transaction the signing engine takes is one the funding engine follows (review B of #137, L2). */
typedef char fd_inputs_match[GZ_SIGN_MAX_FUNDING_INPUTS == GZ_FUND_MAX_INPUTS ? 1 : -1];
/* fd_acked_done has a bit per round slot (re-review B of #137, Low). */
typedef char fd_rounds_fit[GZ_SIGN_MAX_ROUNDS <= 32 ? 1 : -1];

static gz_status_t fd_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope,
                           const char *k1, uint64_t v1)
{
    char line[160];
    size_t at = 0;
    static const char H[] = "0123456789abcdef";
    (void)c;
    for (const char *p = what; *p && at < 60; p++) line[at++] = *p;
    if (scope) {
        const char *s = " scope=";
        for (const char *p = s; *p; p++) line[at++] = *p;
        for (int i = 0; i < 4; i++) { line[at++] = H[scope[i] >> 4]; line[at++] = H[scope[i] & 15]; }
    }
    if (k1) {
        char num[24];
        int n = 0;
        for (const char *p = k1; *p && at < 120; p++) line[at++] = *p;
        do num[n++] = (char)('0' + v1 % 10); while ((v1 /= 10) && n < 20);
        while (n) line[at++] = num[--n];
    }
    line[at] = 0;
    return np_log(c, out, line);
}

/* A call into an engine other than the one running: busy, owner of what it appends, nested bytes. */
static gz_status_t fd_nested(gz_node_t *c, int eng, gz_status_t (*fn)(gz_node_t *, void *, gz_action_list_t *), void *arg,
                             gz_action_list_t *out)
{
    size_t start = out->count, used = out->used;
    gz_status_t st;
    if (c->busy[eng]) return gz_c_bug(c, eng);
    c->busy[eng] = 1;
    st = fn(c, arg, out);
    c->busy[eng] = 0;
    if (st != GZ_OK) {
        if (!c->err_area) c->err_area = gz_c_area(c, eng);
        return st;
    }
    for (size_t k = start; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, eng);
        if (c->owner[k - c->base] < 0) c->owner[k - c->base] = (int8_t)eng;
    }
    c->nested_bytes += out->used - used;
    if (eng >= ENG_SLOT0 && eng < ENG_N) c->sg_touched |= 1u << (eng - ENG_SLOT0);
    return GZ_OK;
}

/* ---- the host's plan (9.2 step 1) ----------------------------------------- */

typedef struct {
    const gz_fund_plan_in_t *in;
    gz_fund_plan_out_t *res;
} fd_plan_arg_t;

static gz_status_t fd_plan_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    fd_plan_arg_t *p = a;
    return gz_fund_host_plan(c->fund, p->in, out, p->res);
}

gz_status_t gz_fd_plan(gz_node_t *c, const gz_fund_plan_in_t *in, gz_action_list_t *out, gz_fund_plan_out_t *res)
{
    fd_plan_arg_t a = {in, res};
    memset(res, 0, sizeof *res);
    if (!c->fund_on) return GZ_OK;   /* res->ok 0: the begin is refused */
    return fd_nested(c, ENG_FUNDING, fd_plan_call, &a, out);
}

/* ---- the round the signing engine holds for an outcome -------------------- */

const gz_sign_round_t *gz_fd_round(const gz_node_t *c, const uint8_t *round_id, const uint8_t scope[32])
{
    if (!c->sign_on) return NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE) continue;
        if (round_id ? memcmp(r->id, round_id, 32) == 0 : scope && memcmp(r->def.outer_digest, scope, 32) == 0) return r;
    }
    return NULL;
}

/* A state gz_sign_resolve takes an end in (signing.c): Complete, Unfinished, Abandoned. The two lookups
 * below never take a cooperative close's round (purpose 4): it shares the funding outpoint and the lobby
 * with its factory's creation round, and ends only by the chain, through closeslot.c (Closed or Dead), never
 * by a funding report (close.md 2, R2; revclose1 L1). The engine holds no purpose but 1 and 4. */
static int fd_resolvable(uint8_t state)
{
    return state == GZ_SIGN_ROUND_COMPLETE || state == GZ_SIGN_ROUND_UNFINISHED || state == GZ_SIGN_ROUND_ABANDONED;
}

/* The member's round whose funding is this outpoint, in this scope: a lobby can hold two acked
 * attempts (the host gave the first up, #122), so a funding report names its round by its
 * outpoint, never by the scope alone (review of #122, H1). Only a round the report can resolve:
 * an attempt Aborted before any partial signature may share its outpoint with the next attempt
 * (funding.c allows the reuse), and must not take that attempt's report (reviews of #124, M1). */
const gz_sign_round_t *gz_fd_round_of_funding(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op)
{
    if (!c->sign_on) return NULL;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (!fd_resolvable(r->state) || memcmp(r->def.outer_digest, scope, 32) != 0) continue;   /* RULE-NODE:REPORT_RESOLVABLE */
        if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE) continue;      /* RULE-NODE:REPORT_NOT_CLOSE: a close ends by the chain */
        if (memcmp(r->def.funding_txid, op->txid, 32) == 0 && r->def.funding_vout == op->vout) return r;   /* RULE-NODE:REPORT_BY_OUTPOINT */
    }
    return NULL;
}

/* A round that left memory with its partial signatures out: its exposure entry, by the funding
 * outpoint and the lobby, gives its identifier, and gz_sign_resolve reaches it there (review B
 * of #122, L2). Only an entry the report can resolve (as gz_fd_round_of_funding): two entries can
 * share an outpoint (two attempts of one tree), and the one already ended must not take the
 * report. An entry of no known lobby (a record saved before the lobby was kept) matches any
 * lobby's report of its outpoint, which is harmless: C7 lets this party hold one tree per funding
 * outpoint, so the report is about this entry's funding; Live and Dead are facts of the outpoint
 * itself, whichever lobby reports them; and Abandoned keeps the entry in C7 (only Dead removes
 * it), while a later burial still makes it Live, or funded, not live, which keeps the entry too.
 * NULL if none. */
const uint8_t *gz_fd_exposed_of_funding(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op)
{
    if (!c->sign_on) return NULL;
    for (size_t i = 0; i < c->sign->n_exposures; i++) {
        const gz_sign_exposed_t *x = &c->sign->exposed[i];
        if (!fd_resolvable(x->state) || (x->has_scope && memcmp(x->scope, scope, 32) != 0)) continue;   /* held (Free): by its slot */
        if (x->purpose == GZ_SIGN_PURPOSE_CLOSE) continue;         /* RULE-NODE:REPORT_NOT_CLOSE_EXPOSED */
        if (memcmp(c->sign->exposures[i].funding.txid, op->txid, 32) == 0 && c->sign->exposures[i].funding.vout == op->vout)
            return x->round_id;
    }
    return NULL;
}

/* The member's round a funding report resolves: by the report's funding outpoint, held in memory,
 * else by its exposure entry. 1 and its identifier in `id`, or 0 (a host's report, or no such
 * round). The one place fd_report chooses (review of #122, M1). */
int gz_fd_report_round(const gz_node_t *c, const gz_fund_report_t *rep, uint8_t id[32])
{
    const gz_sign_round_t *r;
    const uint8_t *x;
    if (c->cfg.host || !c->sign_on) return 0;
    if ((r = gz_fd_round_of_funding(c, rep->scope, &rep->funding)) != NULL) { memcpy(id, r->id, 32); return 1; }   /* RULE-NODE:REPORT_ROUND */
    if ((x = gz_fd_exposed_of_funding(c, rep->scope, &rep->funding)) != NULL) { memcpy(id, x, 32); return 1; }
    return 0;
}

/* Record 18 (the funding transaction, without witnesses) of the round's saved proposal. */
static int fd_proposed_tx(gz_node_t *c, const gz_sign_round_t *r, gz_bytes_t *tx)
{
    uint16_t kind = 0;
    const uint8_t *scope = NULL, *recs = NULL;
    size_t n = 0;
    /* The saved round_propose: its envelope, else its records alone. */
    if (gz_rmsg_open(r->proposal, r->proposal_len, &kind, &scope, &recs, &n) != 0 ||
        gz_rmsg_propose_decode(recs, n, &c->fd_prop) != 0) {
        if (gz_rmsg_propose_decode(r->proposal, r->proposal_len, &c->fd_prop) != 0) return 0;
    }
    tx->data = c->fd_prop.p.funding_tx;
    tx->len = c->fd_prop.p.funding_tx_len;
    return tx->data && tx->len > 0;
}

int gz_fd_proposal(gz_node_t *c, const gz_sign_round_t *r, const gz_tree_proposal_t **p)
{
    gz_bytes_t tx;
    if (!r || !fd_proposed_tx(c, r, &tx)) return 0;
    *p = &c->fd_prop.p;
    return 1;
}

/* ---- the host's Funding outcome (14.2) --------------------------------------- */

/* H1 before the lobby's save: 0 (GZ_H1_OK) or the failing check. */
int gz_fd_h1(gz_node_t *c, const gz_sign_outcome_t *o)
{
    const gz_sign_round_t *r = gz_fd_round(c, o->round_id, o->scope);
    gz_fund_h1_in_t in;
    gz_bytes_t tx;
    uint8_t acked[GZ_SIGN_MAX_PARTICIPANTS], ok[GZ_SIGN_MAX_ITEMS];
    if (!c->fund_on) return GZ_FUND_H1_NO_PLAN;
    if (!r || !fd_proposed_tx(c, r, &tx) || r->def.n_participants < 2) return GZ_FUND_H1_NO_PLAN;
    memset(&in, 0, sizeof in);
    memcpy(in.scope, o->scope, 32);
    in.n_members = (size_t)r->def.n_participants - 1;
    for (size_t j = 0; j < in.n_members; j++) acked[j] = (uint8_t)gz_pset_has(&r->acked, (unsigned)(j + 1));
    in.acked = acked;
    in.n_nodes = r->def.n_items;
    for (size_t i = 0; i < in.n_nodes; i++) ok[i] = r->have_final[i] ? 1 : 0;
    in.signed_ok = ok;
    in.proposed_tx = tx.data;
    in.proposed_len = tx.len;
    return gz_fund_host_h1(c->fund, &in);
}

static gz_status_t fd_apply_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_fund_host_apply(c->fund, (const uint8_t *)a, out);
}

/* After the lobby's save, in the same bracket. */
gz_status_t gz_fd_apply(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out)
{
    if (!c->fund_on) return GZ_OK;
    return fd_nested(c, ENG_FUNDING, fd_apply_call, (void *)scope, out);
}

static gz_status_t fd_host_drop_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_fund_host_drop(c->fund, (const uint8_t *)a, out);
}

/* The host's funding whose exit plan was refused (D33, rev162 H1): its plan released and Failed, never signed. */
gz_status_t gz_fd_host_drop(gz_node_t *c, const uint8_t scope[32], gz_action_list_t *out)
{
    if (!c->fund_on) return GZ_OK;
    return fd_nested(c, ENG_FUNDING, fd_host_drop_call, (void *)scope, out);
}

/* Host (B9b): can the funding of this attempt still be buried? A lobby's attempts share funding input 0 (H11), and
 * the wallet signs only the last one's, at its Funding outcome. -1: this one was signed, or waits for the person to
 * let it be: it can. 1: none of the lobby's can, for good: its last funding ended Failed (the plan released, never
 * signed or sent) or Dead (an input spent elsewhere and buried), and none is planned since. 0: the funding engine
 * cannot say. */
int gz_fd_host_funding(const gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32])
{
    const gz_fund_t *f = c->fund;
    int any = 0;
    if (!c->fund_on || !f || !c->cfg.host) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        if (!f->fac[i].used || memcmp(f->fac[i].scope, scope, 32) != 0) continue;
        any = 1;
        if (txid && memcmp(f->fac[i].funding.txid, txid, 32) == 0 && (f->fac[i].state != 0 || f->fac[i].signed_len)) return -1;
    }
    for (size_t k = 1; !any && k <= f->n_ended; k++) {   /* the newest end of the lobby */
        const gz_fund_ended_t *e = &f->ended[(f->ended_next + GZ_FUND_MAX_ENDED - k) % GZ_FUND_MAX_ENDED];
        if (memcmp(e->scope, scope, 32) == 0) return e->state == GZ_FUND_ST_FAILED || e->state == GZ_FUND_ST_DEAD;
    }
    return 0;
}

#ifdef GZ_TEST_KINDS   /* its one caller, the host's recovery (recslot.c), is in no release */
/* Host: 1 if the funding `op` is the one planned now for this lobby, and neither it nor any funding ever planned for the
 * lobby was saved as signed or handed to a broadcast: the one entry stands before its outcome, and every end of the lobby
 * is a Failed one. A Failed one may have been signed: with automatic funding gz_fund_host_h1 has the wallet sign while the
 * entry still stands before its outcome, and a plan refused after that ends it Failed (gz_fund_host_drop). Those bytes
 * never left the engine's memory: commit_signed alone saves and sends them, and it leaves Broadcast, which never ends
 * Failed (tests/node/test_node_hostrec.c, test_attempts_real). 0 also when that cannot be shown: no such entry, or a list
 * of ends that is full and may have dropped one. */
int gz_fd_host_never_sent(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op)
{
    const gz_fund_t *f = c->fund;
    int planned = 0;
    if (!c->fund_on || !f || !c->cfg.host || f->n_ended >= GZ_FUND_MAX_ENDED) return 0;      /* RULE-NODE:UNSENT_ALL_KNOWN */
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || memcmp(x->scope, scope, 32) != 0) continue;
        if (x->state != 0 || x->signed_len) return 0;                                      /* RULE-NODE:UNSENT_UNSIGNED */
        if (memcmp(x->funding.txid, op->txid, 32) != 0 || x->funding.vout != op->vout) return 0;   /* RULE-NODE:UNSENT_THIS_ONE */
        planned = 1;
    }
    for (size_t k = 0; k < f->n_ended; k++)
        if (memcmp(f->ended[k].scope, scope, 32) == 0 && f->ended[k].state != GZ_FUND_ST_FAILED) return 0;   /* RULE-NODE:UNSENT_NO_END */
    return planned;
}

/* Host: 1 if every attempt of this lobby is over and none was signed, so no funding of it can reach the chain: it has an
 * end, no funding of it was ever saved as signed, and the only entry it may still have is one the person never confirmed,
 * given up at its deadline (that one is never signed after: command()). A funding still planned, or waiting for the person,
 * is not over. An end the full list has dropped is not known, and a lobby with no end known is not over. */
int gz_fd_host_over(const gz_node_t *c, const uint8_t scope[32])
{
    const gz_fund_t *f = c->fund;
    int over = 0;
    if (!c->fund_on || !f || !c->cfg.host) return 0;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || memcmp(x->scope, scope, 32) != 0) continue;
        if (x->state != GZ_FUND_ST_ABANDONED) return 0;                                    /* RULE-NODE:OVER_NOT_OPEN */
        if (x->signed_len) return 0;                                                       /* RULE-NODE:OVER_NOT_SIGNED */
        over = 1;
    }
    for (size_t k = 0; k < f->n_ended; k++) {
        if (memcmp(f->ended[k].scope, scope, 32) != 0) continue;
        if (f->ended[k].sent) return 0;                                                    /* RULE-NODE:OVER_NEVER_SENT */
        over = 1;
    }
    return over;                                                                           /* RULE-NODE:OVER_SHOWN */
}
#endif

/* ---- the member's Complete outcome --------------------------------------------- */

static gz_status_t fd_acked_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_fund_member_acked(c->fund, (const gz_fund_acked_in_t *)a, out);
}

/* What the funding engine takes of a member's acked round r, into *in (its funding transaction borrowed
 * from c->fd_prop); NULL, or the line that says why not. */
static const char *fd_acked_of(gz_node_t *c, const gz_sign_round_t *r, gz_fund_acked_in_t *in)
{
    gz_bytes_t tx;
    uint16_t have = 0, want = 0;
    uint8_t depth = 0;
    if (!r || !fd_proposed_tx(c, r, &tx)) return "fund-acked-no-round";
    /* The member's own leaf depth d (review B of PR 52, M1), which C11's leave-by reads (E - 2*d*STEP): the
     * one its ack was judged with, saved with the ack (round_completed field 12), so it is had also with the
     * lobby gone (cancelled after the ack, or after its Retry and then revived and acked); else, the lobby
     * held, from its terms and the member's place. Never a guess: B is a burial count, not a depth, and a
     * depth below the real one judges an on-time burial Abandoned, one above it Live past the real leave-by
     * (re-reviews of #137, round 3, High 1). With none, nothing is given: the round is passed over, its
     * exposure entry stays followed, and the person is told (fd_unwatched). */
    if (r->has_ack_depth) depth = r->ack_depth;                                    /* RULE-NODE:ACKED_DEPTH_SAVED */
    else if (!gz_sg_own_depth(c, r, &depth)) return "fund-acked-no-depth";        /* RULE-NODE:ACKED_DEPTH_FAIL_CLOSED */
    memset(in, 0, sizeof *in);
    memcpy(in->scope, r->def.outer_digest, 32);
    in->funding_tx = tx.data;
    in->funding_tx_len = tx.len;
    memcpy(in->funding.txid, r->def.funding_txid, 32);
    in->funding.vout = r->def.funding_vout;
    in->amount = r->def.funding_amount;
    memcpy(in->script, r->def.funding_script, 34);
    in->ack_tip = r->ack_tip;
    in->end_height = r->def.end_height;
    in->own_depth = depth;
    /* The whole signed tree as a member holds it (safety-rule.md C11): the final of every item it signs. The host
     * sends a member the finals of its own items only (messages.md 7.6, "per member item"), and those "are everything
     * the member's exit relies on" (7.7). At least one; any missing: not held (C11's late branch: funded, not live). */
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        int mine = 0;
        for (uint8_t s = 0; s < r->def.items[i].n_signers; s++) mine |= r->def.items[i].signers[s] == r->me;
        if (!mine) continue;                                                            /* RULE-NODE:WHOLE_TREE_OWN_ITEMS */
        want++;
        have += r->have_final[i] ? 1 : 0;
    }
    in->whole_tree = want > 0 && have == want;                                          /* RULE-NODE:WHOLE_TREE_ALL_OWN */
    in->exit = gz_exit_signet();
    in->deadline_blocks = 36;   /* Slice 1 (terms.md; safety-rule.md 12) */
    memcpy(in->tree_digest, r->def.tree_digest, 32);   /* the tree acked: one factory per outpoint and tree (round 4) */
    in->has_tree = 1;
    {   /* C4: the zero-balance gate's profile of the held set, derived at the ack and saved at Live
         * (tree_profile); UNKNOWN saves none. Every later credit derives it again (gz_c_zb_credit). */
        gz_tree_profile_t p = GZ_PROFILE_UNKNOWN;
        (void)gz_c_zb_credit(c, in->scope, &in->funding, 0, 0, &p);
        in->profile = (p == GZ_PROFILE_INTERIM || p == GZ_PROFILE_DESIGN2) ? (uint8_t)p : 0;
        if (p == GZ_PROFILE_SOLO) in->profile = GZ_PROFILE_DESIGN2;   /* saved as 2; the version says solo (journal.md 9.4) */   /* RULE-NODE:VS_SOLO_IS_2 */
    }
    /* Which tree, for the version its tree_profile saves. A solo tree that saved none could not be told from a damaged
     * one at the next start, so without a profile it is not followed to Live at all. */
    if (gz_vs_acked(c, in->scope, &in->funding, &c->fd_prop.p) == GZ_TREE_FORM_SOLO && !in->profile)
        return "fund-acked-no-profile";                                                 /* RULE-NODE:VS_SOLO_NEEDS_PROFILE */
    return NULL;
}

/* The tree digest of what a member acked, held or with an exposure entry, and what it needs to be told apart. */
typedef struct {
    uint8_t state;
    uint32_t ack_tip;
    const uint8_t *scope;                   /* NULL: no known lobby */
    gz_outpoint_t op;
    const uint8_t *tree;
    const uint8_t *id;                      /* its round */
} fd_acked_t;

static void fd_facts_of_round(const gz_sign_round_t *r, fd_acked_t *a)
{
    a->state = r->state;
    a->id = r->id;
    a->ack_tip = r->ack_tip;
    a->scope = r->def.outer_digest;
    memcpy(a->op.txid, r->def.funding_txid, 32);
    a->op.vout = r->def.funding_vout;
    a->tree = r->def.tree_digest;
}

static void fd_facts_of_entry(const gz_node_t *c, size_t i, fd_acked_t *a)
{
    const gz_sign_exposed_t *x = &c->sign->exposed[i];
    a->state = x->state;
    a->id = x->round_id;
    a->ack_tip = x->ack_tip;
    a->scope = x->has_scope ? x->scope : NULL;
    memcpy(a->op.txid, c->sign->exposures[i].funding.txid, 32);
    a->op.vout = c->sign->exposures[i].funding.vout;
    a->tree = c->sign->exposures[i].tree_digest;
}

/* A round the member acked, by its identifier: held, else by its exposure entry. 0 if neither (Dead: C4(d)
 * dropped its entry; or wiped). */
static int fd_facts_of(const gz_node_t *c, const uint8_t id[32], fd_acked_t *a)
{
    const gz_sign_round_t *r = gz_fd_round(c, id, NULL);
    if (r) {
        fd_facts_of_round(r, a);
        return 1;
    }
    for (size_t i = 0; i < c->sign->n_exposures; i++)
        if (memcmp(c->sign->exposed[i].round_id, id, 32) == 0) {
            fd_facts_of_entry(c, i, a);
            return 1;
        }
    return 0;
}

/* 1 if the funding engine follows this acked factory as a watched one, in its table: an entry on its funding
 * outpoint with its tree digest, so that a burial makes it Live. Never the outpoint alone: a later attempt of the
 * lobby on the outpoint of one acked before is another factory, with its own ack and deadline (re-review B of
 * #137, round 4, Blocker and M1). Past the table (pending) is not followed: to its deadline only, never Live
 * (round 3, High 2). */
static int fd_followed_at(const gz_node_t *c, const gz_outpoint_t *op, const uint8_t tree[32])
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &c->fund->fac[i];
        if (x->used && memcmp(x->funding.txid, op->txid, 32) == 0 && x->funding.vout == op->vout &&   /* RULE-NODE:FOLLOWED_IN_TABLE */
            x->has_tree && memcmp(x->tree_digest, tree, 32) == 0)                                   /* RULE-NODE:FOLLOWED_SAME_TREE */
            return 1;
    }
    return 0;
}

static int fd_acked_followed(const gz_node_t *c, const gz_sign_round_t *r)
{
    fd_acked_t a;
    fd_facts_of_round(r, &a);
    return fd_followed_at(c, &a.op, a.tree);
}

/* A state of a round the member acked that the funding engine should follow as a factory: Complete (acked,
 * not yet resolved), or Abandoned after an ack (its funding can still be buried late: C11 revives it). */
static int fd_acked_state(uint8_t state, uint32_t ack_tip)
{
    return state == GZ_SIGN_ROUND_COMPLETE || (state == GZ_SIGN_ROUND_ABANDONED && ack_tip != 0);
}

/* 1 while an acked round needs the person's attention: acked (Complete, or Abandoned after its ack) and not
 * followed as a watched factory. The alert ends once the round is Live, funded, not live or Dead (no longer acked, or its
 * entry gone), followed after all, or, Abandoned, once archived by its lobby's drop under the watch budget, when the
 * person was told watch_dropped instead (re-reviews of #137, round 4, ruling 4). Per attempt (#141, round 3): one
 * made in the lobby after the drop, by a later seat, is alerted on as any other. */
static int fd_needs_alert(const gz_node_t *c, const fd_acked_t *a)
{
    if (!fd_acked_state(a->state, a->ack_tip) || fd_followed_at(c, &a->op, a->tree)) return 0;
    if (a->state == GZ_SIGN_ROUND_ABANDONED && gz_sign_archived(c->sign, a->id)) return 0;   /* RULE-NODE:ALERT_ENDS_ARCHIVED */
    return 1;
}

/* The open lobby slot of a scope, or NULL. */
static const slot_t *fd_slot(const gz_node_t *c, const uint8_t *scope)
{
    int si = scope ? gz_route_slot_by_scope(c, scope) : -1;
    if (si < 0 || c->slots[si].state != SLOT_OPEN || c->slots[si].kind != SLOT_KIND_LOBBY) return NULL;
    return &c->slots[si];
}

/* 1 if lobby `scope` has a creation in progress (safety-rule.md section 2 and C7; re-reviews of #137, round 5,
 * ruling 1) that the funding engine's table cannot show: a round of it held Active (its result may still come and be
 * acked), or one, held or with an exposure entry, Active, Unfinished or Complete with partial signatures out
 * (gz_sign_partials_out), or one of no known lobby so (fail closed). Such a lobby is never dropped for room (its
 * leave would abandon partial signatures out: the person's own leave is refused then, Slice 1 blocker C1), and its
 * Abandoned factories are no place for another lobby's creation (gz_sg_may_take). */
int gz_fd_scope_busy(void *ctx, const uint8_t scope[32])
{
    const gz_node_t *c = ctx;
    if (!c->sign_on) return 0;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (c->sign->rounds[i].state == GZ_SIGN_ROUND_ACTIVE && memcmp(c->sign->rounds[i].def.outer_digest, scope, 32) == 0)
            return 1;                                                                   /* RULE-NODE:DROP_NOT_ACTIVE */
    return gz_sign_partials_out(c->sign, scope) != GZ_SIGN_OUT_NONE;                   /* RULE-NODE:DROP_NOT_PARTIALS_OUT */
}

/* An attention id: `pre` ("att_fu_", "att_wd_") and 16 hex digits of `p` (a round identifier, a txid): never the
 * lobby's fingerprint (local-api.md 7.3; round 4, review A, B1), and one item per round, so that one of no known
 * lobby is raised and withdrawn by itself (review A, L2; review B, L1). */
static void fd_att_id(char id[24], const char *pre, const uint8_t *p)
{
    static const char H[] = "0123456789abcdef";
    size_t k = 0;
    while (*pre) id[k++] = *pre++;
    for (int i = 0; i < 8; i++) { id[k++] = H[p[i] >> 4]; id[k++] = H[p[i] & 15]; }
    id[k] = 0;
}

/* The attention item funding_unwatched (local-api.md 11.4; re-reviews of #137, round 4, ruling 3): a round the
 * member acked whose factory the funding engine does not follow as a watched one (refused, past its table,
 * another output of a funding transaction it follows, another ack of its outpoint, no depth or no proposal to
 * give it from, one of the seat's earlier keys, or a round that left memory). Its exposure entry is still
 * followed for a spend of its inputs (fd_exposure_open), but nothing makes it Live when its funding is buried:
 * the person is told, in /status (re-review B of #137, M1; round 3, M1). It names the lobby while its slot is
 * open. The round is remembered (memory only: after a start the pass raises it again while it still needs it) so
 * that the item can be withdrawn. */
static gz_status_t fd_attention(gz_node_t *c, gz_action_list_t *out, const uint8_t round_id[32], const uint8_t *scope)
{
    char id[24];
    size_t k;
    for (k = 0; k < c->fd_att_n; k++)
        if (memcmp(c->fd_att_round[k], round_id, 32) == 0) break;
    if (k == c->fd_att_n) {
        /* Full: raised all the same and not remembered, never one remembered forgotten; it stays up until the next
         * start at the latest (round 5) */
        if (c->fd_att_n < GZ_NODE_FD_ATTENTION) memcpy(c->fd_att_round[c->fd_att_n++], round_id, 32);
        else c->fd_att_lost++;                                                          /* RULE-NODE:ATTENTION_FULL_KEPT */
    }
    fd_att_id(id, "att_fu_", round_id);
    return gz_view_attention_item(c, id, GZ_ATT_FUNDING_UNWATCHED, fd_slot(c, scope), 0, out);
}

/* A line and the person's attention: every round acked whose factory is not followed (fd_acked_after_start,
 * gz_fd_member_acked), never a line alone (re-reviews of #137, round 3, M1). */
static gz_status_t fd_unwatched(gz_node_t *c, gz_action_list_t *out, const char *why, const uint8_t round_id[32],
                                const uint8_t *scope)
{
    static const uint8_t no_scope[32];
    gz_status_t st = fd_line(c, out, why, scope ? scope : no_scope, NULL, 0);
    return st != GZ_OK ? st : fd_attention(c, out, round_id, scope);                 /* RULE-NODE:UNWATCHED_ATTENTION */
}

/* Withdraw at most one item raised in this incarnation whose round no longer needs it (fd_needs_alert): Live,
 * Dead, followed after all, or of a dropped lobby (round 3, Low 2; round 4, ruling 4). One a call: the item's
 * NOTIFY counts in the funding engine's step bound. */
static gz_status_t fd_attention_sweep(gz_node_t *c, gz_action_list_t *out)
{
    fd_acked_t a;
    char id[24];
    for (size_t k = 0; k < c->fd_att_n; k++) {
        if (fd_facts_of(c, c->fd_att_round[k], &a) && fd_needs_alert(c, &a)) continue;
        fd_att_id(id, "att_fu_", c->fd_att_round[k]);
        c->fd_att_n--;
        memmove(c->fd_att_round[k], c->fd_att_round[k + 1], (c->fd_att_n - k) * 32);
        return gz_view_attention_item(c, id, GZ_ATT_FUNDING_UNWATCHED, NULL, 1, out);   /* RULE-NODE:ATTENTION_WITHDRAWN */
    }
    return GZ_OK;
}

/* ---- the watch budget at the ack (safety-rule.md C7; re-reviews of #137, round 4, ruling 2) ---------------- */

typedef struct {
    uint8_t scope[32];
    gz_outpoint_t funding;
} fd_drop_arg_t;

static gz_status_t fd_drop_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    fd_drop_arg_t *d = a;
    return gz_fund_member_drop_lobby(c->fund, d->scope, out, NULL);
}

static gz_status_t fd_leave_inline(gz_node_t *c, int eng, gz_action_list_t *out)
{
    return gz_lobby_member_watch_dropped(&c->slots[eng - ENG_SLOT0].lobby.m, c->ports.clock.now_ms(c->ports.clock.ctx), out);
}

/* The node's question for the drops cache (gz_fund_member_set_drop_needed; re-reviews of #137, round 6, ruling 49): a
 * dropped lobby of which the signing engine still holds a round or an exposure entry stays in the cache, so that the
 * watch_dropped notice still names it (what is followed, fd_exposure_open, or alerted on, fd_needs_alert, is decided
 * per attempt by its archive mark, not by this cache: #141, round 3); one of which it holds nothing has nothing left
 * to follow, and its drop is still in the journal. */
int gz_fd_drop_needed(void *ctx, const uint8_t scope[32])
{
    const gz_node_t *c = ctx;
    if (!c->sign_on) return 0;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++)
        if (c->sign->rounds[i].state != GZ_SIGN_ROUND_FREE && memcmp(c->sign->rounds[i].def.outer_digest, scope, 32) == 0)
            return 1;                                                                   /* RULE-NODE:DROP_NEEDED_HELD */
    for (size_t i = 0; i < c->sign->n_exposures; i++)
        if (c->sign->exposed[i].has_scope && memcmp(c->sign->exposed[i].scope, scope, 32) == 0)
            return 1;                                                                   /* RULE-NODE:DROP_NEEDED_EXPOSED */
    return 0;
}

/* A drop's host key (NULL: none) and time, for the notice's newest lobbies; by lobby, the oldest let go when full. */
static void fd_wd_note(gz_node_t *c, const uint8_t scope[32], const uint8_t *host_key, uint64_t at_ms)
{
    size_t k, old = 0;
    for (k = 0; k < GZ_NODE_FD_WD; k++) {
        if (c->fd_wd[k].used && memcmp(c->fd_wd[k].scope, scope, 32) == 0) break;
        if (!c->fd_wd[k].used) break;
        if (c->fd_wd[k].seq < c->fd_wd[old].seq) old = k;
    }
    if (k == GZ_NODE_FD_WD) k = old;
    c->fd_wd[k].used = 1;
    c->fd_wd[k].seq = ++c->fd_wd_seq;
    memcpy(c->fd_wd[k].scope, scope, 32);
    c->fd_wd[k].has_hk = host_key != NULL;
    if (host_key) memcpy(c->fd_wd[k].host_key, host_key, 33);
    c->fd_wd[k].at_ms = at_ms;
}

/* The watch_dropped notice, one item for every lobby dropped (re-reviews of #137, round 6, ruling 50): how many the
 * journal holds, and the newest GZ_NODE_FD_RECENT by their local ids (while kept) and host keys, the newest named as the
 * item's lobby, since the newest drop. Raised again at each drop and at every start; nothing withdraws it. */
static gz_status_t fd_dropped_notice(gz_node_t *c, gz_action_list_t *out)
{
    const gz_fund_t *f = c->fund;
    const char *lob[GZ_NODE_FD_RECENT];
    const uint8_t *hk[GZ_NODE_FD_RECENT];
    size_t n = 0, pick[GZ_NODE_FD_RECENT];
    uint64_t since = c->ports.clock.now_ms(c->ports.clock.ctx);
    if (!f->drop_count) return GZ_OK;
    while (n < GZ_NODE_FD_RECENT) {   /* the newest cache entries, newest first */
        size_t best = f->n_drops;
        for (size_t i = 0; i < f->n_drops; i++) {
            int taken = 0;
            for (size_t j = 0; j < n; j++) taken |= pick[j] == i;
            if (!taken && (best == f->n_drops || f->drops[i].seq > f->drops[best].seq)) best = i;
        }
        if (best == f->n_drops) break;
        pick[n] = best;
        lob[n] = gz_api_local_id(c, f->drops[best].scope);
        hk[n] = NULL;
        for (size_t k = 0; k < GZ_NODE_FD_WD; k++)
            if (c->fd_wd[k].used && memcmp(c->fd_wd[k].scope, f->drops[best].scope, 32) == 0) {
                if (c->fd_wd[k].has_hk) hk[n] = c->fd_wd[k].host_key;
                if (n == 0) since = c->fd_wd[k].at_ms;
            }
        n++;
    }
    return gz_view_attention_dropped(c, GZ_NODE_FD_WD_ID, f->drop_count, lob, hk, n, since, out);   /* RULE-NODE:DROP_NOTICE_ONE */
}

/* ---- a drop's archive (safety-rule.md C7 "Watch budget"; reviews of #141, round 2: B R2-1, A L1) ------------------ */

/* A lobby dropped in this bracket: the signing engine archives its Abandoned attempts once its own call is over (the
 * drop can come from its outcome hook, and no engine is entered from its own hook: U1), in the same bracket. `from`:
 * the drop's first action, so that the archive joins the drop's batch (gz_fd_archive_dropped). */
static gz_status_t fd_archive_note(gz_node_t *c, const uint8_t scope[32], size_t from)
{
    if (c->fd_arch_n == GZ_NODE_FD_ARCH) return gz_c_bug(c, ENG_NODE);
    memcpy(c->fd_arch[c->fd_arch_n].scope, scope, 32);
    c->fd_arch[c->fd_arch_n].from = from;
    c->fd_arch_n++;
    return GZ_OK;
}

static gz_status_t fd_archive_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_sign_archive_scope(c->sign, a, out);
}

/* After the signing or the funding engine's call (gz_sg_after), before the slots' ends: each lobby dropped in it has
 * its Abandoned attempts archived (gz_sign_archive_scope), and the exposure_archived saved goes into the drop's batch
 * (its leave's lobby_ended and watch_dropped, or the funding engine's "dropped" alone when no seat was open), with
 * every save after it: a restart never keeps the drop and forgets the archive, or the reverse. Moving a later save
 * earlier only makes a send between them wait longer (handoff.c). */
gz_status_t gz_fd_archive_dropped(gz_node_t *c, gz_action_list_t *out)
{
    size_t n = c->fd_arch_n, from = (size_t)-1, before = out->count, first;
    gz_status_t st = GZ_OK;
    if (!n) return GZ_OK;
    c->fd_arch_n = 0;
    for (size_t k = 0; k < n && st == GZ_OK; k++) {
        if (c->fd_arch[k].from < from) from = c->fd_arch[k].from;
        st = fd_nested(c, ENG_SIGN, fd_archive_call, c->fd_arch[k].scope, out);
    }
    if (st != GZ_OK || out->count == before) return st;
    for (first = from; first < before && out->slots[first].kind != GZ_ACTION_SAVE; first++) {}
    return first < before ? gz_ls_merge_saves(c, out, first) : GZ_OK;                 /* RULE-NODE:DROP_ARCHIVE_ONE_BATCH */
}

/* The ack is never refused for room. With the funding engine's table full, its oldest Abandoned factory of the
 * oldest lobby none of whose creations is in progress (every factory of it Abandoned, none waiting past the table,
 * and none of its rounds in progress in the signing engine: gz_fd_scope_busy, round 5, ruling 1), never the acking
 * lobby's, is dropped first, never silently, in this batch, and only for a factory the funding engine will take into
 * the place freed (gz_fund_member_would_take, by the callers; round 5, ruling 47): the lobby is dropped whole, every
 * factory of it given funding_status "dropped" and its watches given up (the funding engine; round 6, ruling 49); its lobby left, while its slot is open, with watch_dropped saved beside the leave's
 * lobby_ended (leave reason 1; the slot's after-step adds slot_closed); its Abandoned attempts archived in the
 * signing engine, in the same batch (gz_fd_archive_dropped; #141, round 3); the person told (watch_dropped). With
 * none to drop the new factory waits past the table and the person is told (fd_unwatched): the proposal's check
 * (gz_sg_may_take) keeps that from happening but after a damaged journal. Implemented on the funding engine's
 * one table of 16; the per-host (6) and overall (24) lobby counts of C7 come with the v6 code. *dropped: 1 if
 * one was dropped. `own`: called in the funding engine's own step (the pass), not nested in another's. */
static gz_status_t fd_make_room(gz_node_t *c, const uint8_t keep[32], gz_action_list_t *out, int own, int *dropped)
{
    fd_drop_arg_t d;
    const slot_t *s;
    uint8_t hk[33];
    gz_status_t st;
    size_t from = out->count;   /* the drop's first action: its archive joins the drop's batch */
    *dropped = 0;
    if (gz_fund_member_room(c->fund) || !gz_fund_member_victim_if(c->fund, keep, gz_fd_scope_busy, c, d.scope, &d.funding))
        return GZ_OK;                                                                   /* RULE-NODE:ACK_MAKES_ROOM */
    s = fd_slot(c, d.scope);
    if (s && s->host) s = NULL;
    if (s) memcpy(hk, s->host_key.key, 33);
    /* The leave first: its save (watch_dropped, lobby_ended) is the one the slot's end merges every later save of
     * the bracket into (slot_closed, lobbyslot.c), the funding engine's "dropped" status among them: one batch. */
    if (s && !s->lobby.m.ended) {
        int si = (int)(s - c->slots);
        if ((st = gz_c_slot_inline(c, ENG_SLOT0 + si, fd_leave_inline, out)) != GZ_OK) return st;   /* RULE-NODE:DROP_LEAVES */
        c->sg_touched |= 1u << si;   /* its after-step (gz_sg_after): slot_closed in the batch of its end */
    }
    st = own ? gz_fund_member_drop_lobby(c->fund, d.scope, out, NULL) : fd_nested(c, ENG_FUNDING, fd_drop_call, &d, out);
    if (st != GZ_OK) return st;
    *dropped = 1;
    if ((st = fd_archive_note(c, d.scope, from)) != GZ_OK) return st;                  /* RULE-NODE:DROP_ARCHIVES */
    fd_wd_note(c, d.scope, s ? hk : NULL, c->ports.clock.now_ms(c->ports.clock.ctx));
    if ((st = fd_line(c, out, "watch-dropped", d.scope, NULL, 0)) != GZ_OK) return st;
    return fd_dropped_notice(c, out);                                                 /* RULE-NODE:DROP_TOLD */
}

/* The ack's own step (the member's Funding outcome, in its batch): room made if needed (fd_make_room), the acked
 * factory given to the funding engine, and checked at once: one it does not follow as a watched factory
 * (refused, past its table, another output of a funding transaction it follows, another ack of its outpoint), or
 * one that cannot be given (no proposal, no depth), is brought to the person's attention now, not at the next
 * start (re-reviews of #137, round 3, M3), and is not counted followed (round 4, ruling 4). */
gz_status_t gz_fd_member_acked(gz_node_t *c, const gz_sign_outcome_t *o, gz_action_list_t *out)
{
    gz_fund_acked_in_t in;
    const gz_sign_round_t *r;
    const char *why;
    int area, dropped;
    gz_status_t st;
    if (!c->fund_on) return GZ_OK;
    r = gz_fd_round(c, o->round_id, o->scope);
    if ((why = fd_acked_of(c, r, &in)) != NULL) return fd_unwatched(c, out, why, o->round_id, o->scope);   /* RULE-NODE:ACKED_NOW_UNUSABLE */
    /* room only for a factory the funding engine will take into the place freed (round 5, ruling 47) */
    if (gz_fund_member_would_take(c->fund, &in) &&                                     /* RULE-NODE:DROP_ONLY_IF_TAKEN */
        (st = fd_make_room(c, o->scope, out, 0, &dropped)) != GZ_OK)
        return st;
    area = c->err_area;
    st = fd_nested(c, ENG_FUNDING, fd_acked_call, &in, out);
    if (st == GZ_ERR_ARGUMENT) {   /* refused (nothing appended): told, and not followed */
        c->err_area = area;
        return fd_unwatched(c, out, "fund-acked-refused", o->round_id, o->scope);   /* RULE-NODE:ACKED_NOW_REFUSED */
    }
    if (st != GZ_OK) return st;
    if (!fd_acked_followed(c, r)) return fd_unwatched(c, out, "fund-acked-not-followed", o->round_id, o->scope);   /* RULE-NODE:ACKED_NOW_CHECKED */
    return GZ_OK;
}

/* Arms fd_acked_after_start's pass: at each start, and when a member's Funding outcome did not reach its
 * slot at once (its lobby gone, or the outcome queued for a busy slot), so its acked factory may be
 * missing (review A of #137, M1). */
void gz_fd_acked_arm(gz_node_t *c)
{
    if (c->cfg.host) return;
    if (c->fd_acked_scan) {   /* a pass under way is not begun again (each round once a pass): one more after it */
        c->fd_acked_again = 1;                                                    /* RULE-NODE:ARM_PASS_KEPT */
        return;
    }
    c->fd_acked_scan = 1;
    c->fd_acked_done = 0;
    c->fd_acked_xnext = 0;
}

/* After a start (or gz_fd_acked_arm), at each new tip until none is left: a held round the member acked
 * (Complete) whose acked factory the funding engine does not follow is given to it again, from the
 * round, one per tip (the funding engine's step bound). The ack and the lobby's Funding are saved in one
 * batch, the funding engine's funding_status in the next (its own area): a node stopped between the two
 * holds the round Complete and its lobby Funding, and without this nothing would follow the factory, so
 * its burial would never make it Live (C11 from the member's own ack; review of #133). Never a round not
 * acked. Each round is taken at most once a pass (review B of #137, H1): one the funding engine cannot
 * take (no proposal, no depth saved with its ack and none from a lobby held), one of its seat's earlier
 * keys (#115: the lobby joined again with a new pair), one it refuses, one it does not follow after all
 * (past its table, another output of a funding transaction it follows, another ack of its outpoint), and one
 * Abandoned after its ack without a factory followed are each passed over with a line and the person's
 * attention (fd_unwatched; re-reviews of #137, round 3, M1), and every one passed over keeps its exposure entry
 * followed (fd_exposure_open: a Complete round not followed is open; re-review B of #137, M1). With the table
 * full, a round the funding engine will take (new, or waiting past the table) has an Abandoned factory dropped for
 * it under the watch budget (fd_make_room) and is given the place in the same step, also after a start that finds
 * the drop saved and the round not yet given (re-reviews of #137, round 5, ruling 47).
 * An Abandoned round archived by its lobby's drop is passed over in silence: the person was told watch_dropped
 * (round 4, ruling 4). Then the acked rounds that left memory, from their exposure entries (round 3, M2).
 * Re-given after a stop between the funding engine's end of a factory (Live, Dead, Abandoned, funded, not live) and the round's
 * resolution, the factory comes to the same end again from the chain, and the round is resolved then (review A,
 * L1). 1 in *given if the funding engine acted this tip. */
static gz_status_t fd_acked_after_start(gz_node_t *c, gz_action_list_t *out, int *given)
{
    gz_fund_acked_in_t in;
    fd_acked_t a;
    gz_status_t st;
    gz_link_t l;
    const char *why;
    int si, dropped;
    *given = 0;
    if (!c->fd_acked_scan) return GZ_OK;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (c->fd_acked_done >> i & 1u) continue;                                         /* RULE-NODE:ACKED_ONCE */
        fd_facts_of_round(r, &a);
        if (!fd_needs_alert(c, &a)) continue;                                              /* RULE-NODE:ACKED_AFTER_START */
        c->fd_acked_done |= 1u << i;
        /* Abandoned after its ack: the funding engine ended it (its deadline) without following it as a
         * factory (past its table), so a late burial would be seen by nothing: told, not given again. */
        if (r->state != GZ_SIGN_ROUND_COMPLETE)
            return fd_unwatched(c, out, "fund-acked-abandoned", r->id, r->def.outer_digest);   /* RULE-NODE:ACKED_ABANDONED_ATTENTION */
        si = gz_route_slot_by_scope(c, r->def.outer_digest);
        if (si >= 0 && r->me < r->def.n_participants && gz_route_slot_link(c, si, &l) &&
            memcmp(l.local.key, r->def.participants[r->me].contribution_key, 33) != 0)            /* RULE-NODE:ACKED_OWN_SEAT */
            return fd_unwatched(c, out, "fund-acked-other-seat", r->id, r->def.outer_digest);
        if ((why = fd_acked_of(c, r, &in)) != NULL) return fd_unwatched(c, out, why, r->id, r->def.outer_digest);   /* RULE-NODE:ACKED_UNUSABLE_ATTENTION */
        if (gz_fund_member_would_take(c->fund, &in) &&                                    /* RULE-NODE:PASS_DROP_ONLY_IF_TAKEN */
            (st = fd_make_room(c, r->def.outer_digest, out, 1, &dropped)) != GZ_OK)
            return st;
        st = gz_fund_member_acked(c->fund, &in, out);   /* the place freed, taken in the same step (round 5, ruling 47) */
        if (st == GZ_ERR_ARGUMENT) return fd_unwatched(c, out, "fund-acked-refused", r->id, r->def.outer_digest);   /* RULE-NODE:ACKED_REFUSED_ATTENTION */
        if (st != GZ_OK) return st;
        *given = 1;   /* the funding engine acted this tip: no exposure is followed beside it (its step bound) */
        if (!fd_acked_followed(c, r)) return fd_unwatched(c, out, "fund-acked-not-followed", r->id, r->def.outer_digest);   /* RULE-NODE:ACKED_UNFOLLOWED_ATTENTION */
        return GZ_OK;
    }
    /* An acked round that left memory (an eviction, a start that no longer holds it, a dropped scope) keeps
     * only its exposure entry: no funding transaction to give the funding engine again. One whose acked
     * factory it does not follow is brought to the person's attention (re-reviews of #137, round 3, M2),
     * one a tip, each once a pass. */
    while (c->fd_acked_xnext < c->sign->n_exposures) {
        size_t i = c->fd_acked_xnext++;
        const gz_sign_exposed_t *x = &c->sign->exposed[i];
        if (x->state == GZ_SIGN_ROUND_FREE) continue;   /* held: by its round above */
        fd_facts_of_entry(c, i, &a);
        if (!fd_needs_alert(c, &a)) continue;                                               /* RULE-NODE:ACKED_EVICTED */
        return fd_unwatched(c, out, "fund-acked-evicted", x->round_id, a.scope);
    }
    if (c->fd_acked_again) {   /* armed while this pass ran: one more, from the next tip, over both */
        c->fd_acked_again = 0;
        c->fd_acked_done = 0;
        c->fd_acked_xnext = 0;                                                              /* RULE-NODE:AGAIN_EVICTED_TOO */
        return GZ_OK;
    }
    c->fd_acked_scan = 0;   /* none left: until the next start */
    return GZ_OK;
}

/* ---- the report hook ------------------------------------------------------------- */

typedef struct {
    int slot;
    const uint8_t *round_id;
    uint8_t end;
    int lobby;   /* give the lobby Active */
    const uint8_t *scope;
    const gz_outpoint_t *funding;
} fd_report_arg_t;

/* The member's exit at Live (P4): the plan from the signing engine's records,
 * in the exit engines' nested bracket, while the lobby still holds its terms. */
static gz_status_t fd_exit_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_c_exit_live_scope(c, ((fd_report_arg_t *)a)->scope, ((fd_report_arg_t *)a)->funding, out);
}

static gz_status_t fd_resolve_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    fd_report_arg_t *p = a;
    return gz_sign_resolve(c->sign, p->round_id, p->end, out);
}

static gz_status_t fd_lobby_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    fd_report_arg_t *p = a;
    slot_t *s = &c->slots[p->slot];
    if (s->host) return gz_lobby_host_round_result(&s->lobby.h, GZ_LOBBY_ROUND_ACTIVE, NULL, 0, out);
    return gz_lobby_member_round_result(&s->lobby.m, GZ_LOBBY_ROUND_ACTIVE, NULL, out);
}

typedef struct {
    const uint8_t *scope;
    const gz_outpoint_t *funding;
} fd_live_arg_t;

static gz_status_t fd_live_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    fd_live_arg_t *p = a;
    return gz_xs_live(c, p->scope, p->funding, out);
}

/* The funding engine's seat question (gz_fund_hooks_t.seat_open; safety-rule.md C7 "Closed seat", C11): 1 only while
 * a member lobby slot of the scope is open and its seat is held: joined, not left, not ended, not stale after a
 * restore. A later seat of the same lobby cannot exist while this attempt is followed (closed_seat_followed refuses
 * the join), so the scope names the seat. Anything else is closed (fail closed: funded, not live). */
static int fd_seat_open(void *ctx, const uint8_t scope[32])
{
    const gz_node_t *c = ctx;
    const slot_t *s = fd_slot(c, scope);
    if (!s || s->host) return 0;                                                        /* RULE-NODE:SEAT_SLOT_OPEN */
    return s->lobby.m.joined && !s->lobby.m.left && !s->lobby.m.ended && !s->lobby.m.stale_seat &&
           !s->lobby.m.never_joined;                                                    /* RULE-NODE:SEAT_HELD */
}

/* The funding engine's question of a funding output (gz_fund_hooks_t.output_closed; safety-rule.md C7): the signing
 * engine's exposure records, which keep every creation that ended funded, not live, over any start. */
typedef char fd_unknown_match[(int)GZ_SIGN_OUTPUT_UNKNOWN == (int)GZ_FUND_OUTPUT_UNKNOWN ? 1 : -1];
static int fd_output_closed(void *ctx, const gz_outpoint_t *funding)
{
    const gz_node_t *c = ctx;
    return c->sign_on ? gz_sign_output_closed(c->sign, funding->txid, funding->vout) : 1;   /* RULE-NODE:OUTPUT_CLOSED */
}

/* funded_not_live (local-api.md 11.4; safety-rule.md section 2, C11): a creation whose own funding is buried but is not
 * live for this member. A line, and the person's attention, "att_nl_" and 16 hex digits of the funding txid (never
 * the fingerprint), naming the lobby while its slot is open, with the funding txid and why. Terminal: never withdrawn
 * by the node (the person dismisses it). */
static gz_status_t fd_not_live(gz_node_t *c, const gz_fund_report_t *rep, gz_action_list_t *out)
{
    char id[24];
    gz_status_t st = fd_line(c, out, "funded-not-live", rep->scope, " why=", rep->why);
    if (st != GZ_OK) return st;
    fd_att_id(id, "att_nl_", rep->funding.txid);
    return gz_view_attention_not_live(c, id, fd_slot(c, rep->scope), rep->funding.txid, rep->why, out);   /* RULE-NODE:NOT_LIVE_TOLD */
}

/* ---- the live-funding guard's reports (spec/exit.md C-9; register row 232) ---------------------------------- */

int gz_fd_payments_stopped(const gz_node_t *c, const uint8_t scope[32])
{
    int g;
    if (!c->fund_on || !c->fund || !scope) return 0;
    g = gz_fund_guard_state(c->fund, scope, NULL);
    return g == GZ_FUND_G_REORGED || g == GZ_FUND_G_VOID || g == GZ_FUND_G_UNGUARDED;  /* RULE-NODE:GUARD_STOPS_PAY */
}

/* After a start, a Live factory's guard has not yet heard from the chain this incarnation: the person's own
 * payments wait for that first answer (the credit gate does not, so a slow chain source never fails a channel;
 * D-c9reorg-11). */
int gz_fd_payments_unsure(const gz_node_t *c, const uint8_t scope[32])
{
    if (!c->fund_on || !c->fund || !scope) return 0;
    return !gz_fund_guard_answered(c->fund, scope);                                     /* RULE-NODE:GUARD_UNSURE_WAITS */
}

/* What the live-funding guard says of this one funding output, never of its lobby alone: a lobby's attempts have one
 * each. GZ_FD_W_NONE also once the guard has let it go, 100 blocks deep (or for room). */
int gz_fd_funding_word(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op)
{
    const gz_fund_t *f = c->fund;
    if (!c->fund_on || !f) return GZ_FD_W_NONE;
    for (size_t i = 0; i < GZ_FUND_MAX_STOPPED; i++)
        if (f->stopped[i].used && memcmp(f->stopped[i].scope, scope, 32) == 0 &&
            memcmp(f->stopped[i].funding.txid, op->txid, 32) == 0 && f->stopped[i].funding.vout == op->vout)
            return GZ_FD_W_STOPPED;                                                     /* RULE-NODE:FUNDING_WORD_STOPPED */
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &f->guard[i];
        if (!g->used || memcmp(g->scope, scope, 32) != 0 || memcmp(g->funding.txid, op->txid, 32) != 0 ||
            g->funding.vout != op->vout)                                                /* RULE-NODE:FUNDING_WORD_OWN */
            continue;
        if (g->state != GZ_FUND_G_LIVE) return GZ_FD_W_STOPPED;                         /* RULE-NODE:FUNDING_WORD_REORG */
        return g->conf_known ? GZ_FD_W_LIVE : GZ_FD_W_UNSURE;                           /* RULE-NODE:FUNDING_WORD_ANSWERED */
    }
    return GZ_FD_W_NONE;
}

int gz_fd_funding_void(const gz_node_t *c, const uint8_t scope[32])
{
    if (!c->fund_on || !c->fund || !scope) return 0;
    return gz_fund_guard_state(c->fund, scope, NULL) == GZ_FUND_G_VOID;
}

/* The guard's `lost` hook: what this side holds in the factory's channels (a member's balances; a host is owed
 * nothing by its own void factory). */
static uint64_t fd_lost(void *ctx, const uint8_t scope[32])
{
    gz_node_t *c = ctx;
    return c->cfg.host ? 0 : gz_chp_member_held(c, scope);
}

static gz_status_t fd_void_call(gz_node_t *c, void *a, gz_action_list_t *out)
{
    return gz_xs_end_void(c, (const uint8_t *)a, out);
}

/* REORGANISED: payments stop (chanpart.c asks gz_fd_payments_stopped), a line and the person's funding_reorganised.
 * BURIED AGAIN: payments may run, the item withdrawn. VOID: a line with the amount lost, funding_double_spent (the
 * reorganised item withdrawn), and the factory's exit engine ended void_funding. */
static gz_status_t fd_guard_report(gz_node_t *c, const gz_fund_report_t *rep, gz_action_list_t *out)
{
    char fr[24], ds[24];
    gz_status_t st;
    const slot_t *s = fd_slot(c, rep->scope);
    fd_att_id(fr, "att_fr_", rep->funding.txid);
    fd_att_id(ds, "att_ds_", rep->funding.txid);
    if ((st = fd_line(c, out, "fund-report", rep->scope, " kind=", (uint64_t)rep->kind)) != GZ_OK) return st;
    if (rep->kind == GZ_FUND_R_REORGED) {
        if ((st = fd_line(c, out, "funding-reorganised payments=stopped", rep->scope, " height=", rep->height)) != GZ_OK)
            return st;
        return gz_view_attention_funding(c, fr, GZ_ATT_FUNDING_REORGANISED, s, rep->funding.txid, 0, 0, out);
    }
    if (rep->kind == GZ_FUND_R_REBURIED) {
        if ((st = fd_line(c, out, "funding-buried-again payments=resumed", rep->scope, " height=", rep->height)) != GZ_OK)
            return st;
        return gz_view_attention_funding(c, fr, GZ_ATT_FUNDING_REORGANISED, s, rep->funding.txid, 0, 1, out);
    }
    if ((st = fd_line(c, out, "void_funding funding_double_spent", rep->scope, " lost=", rep->lost)) != GZ_OK) return st;
    if ((st = gz_view_attention_funding(c, fr, GZ_ATT_FUNDING_REORGANISED, s, rep->funding.txid, 0, 1, out)) != GZ_OK ||
        (st = gz_view_attention_funding(c, ds, GZ_ATT_FUNDING_DOUBLE_SPENT, s, rep->funding.txid, rep->lost, 0, out)) != GZ_OK)
        return st;
    if (!gz_xs_on(c)) return fd_line(c, out, "void-no-exit-engine", rep->scope, NULL, 0);
    return fd_nested(c, ENG_EXIT, fd_void_call, (void *)rep->scope, out);
}

/* At every start: the guard's items again, from its entries read back (a restart never hides them). */
gz_status_t gz_fd_guard_view(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st;
    char id[24];
    if (!c->fund_on) return GZ_OK;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &c->fund->guard[i];
        if (!g->used || (g->state != GZ_FUND_G_REORGED && g->state != GZ_FUND_G_VOID)) continue;
        fd_att_id(id, g->state == GZ_FUND_G_VOID ? "att_ds_" : "att_fr_", g->funding.txid);
        st = gz_view_attention_funding(c, id, g->state == GZ_FUND_G_VOID ? GZ_ATT_FUNDING_DOUBLE_SPENT : GZ_ATT_FUNDING_REORGANISED,
                                       fd_slot(c, g->scope), g->funding.txid, g->lost, 0, out);   /* RULE-NODE:GUARD_VIEW_KEPT */
        if (st != GZ_OK) return st;
    }
    for (size_t i = 0; i < GZ_FUND_MAX_STOPPED; i++) {   /* the VOID and UNGUARDED factories outside the table */
        const gz_fund_stopped_t *t = &c->fund->stopped[i];
        if (!t->used) continue;
        fd_att_id(id, t->state == GZ_FUND_G_VOID ? "att_ds_" : "att_fu_", t->funding.txid);
        st = gz_view_attention_funding(c, id, t->state == GZ_FUND_G_VOID ? GZ_ATT_FUNDING_DOUBLE_SPENT : GZ_ATT_FUNDING_UNGUARDED,
                                       fd_slot(c, t->scope), t->funding.txid, t->lost, 0, out);   /* RULE-NODE:STOPPED_VIEW_KEPT */
        if (st != GZ_OK) return st;
    }
    return GZ_OK;
}

/* At a start, one per tip: a VOID factory whose exit engine is still armed (a crash between the guard's VOID record
 * and the exit engine's exit_ended, which are separate batches; revcrb M-1) is ended void_funding now. Ending is
 * idempotent; the scan stops when none is left. */
static gz_status_t fd_void_rescan(gz_node_t *c, gz_action_list_t *out)
{
    uint8_t scope[32];
    for (size_t i = 0; gz_fund_guard_void_at(c->fund, i, scope); i++)
        if (gz_xs_void_pending(c, scope))
            return fd_nested(c, ENG_EXIT, fd_void_call, scope, out);                    /* RULE-NODE:VOID_REENDED_AT_START */
    c->fd_void_scan = 0;
    return GZ_OK;
}

static gz_status_t fd_report(void *ctx, const gz_fund_report_t *rep, gz_action_list_t *out)
{
    gz_node_t *c = ctx;
    fd_report_arg_t a;
    gz_status_t st;
    if (rep->kind == GZ_FUND_R_REORGED || rep->kind == GZ_FUND_R_REBURIED || rep->kind == GZ_FUND_R_VOID)
        return fd_guard_report(c, rep, out);
    uint8_t idbuf[32];
    int have = gz_fd_report_round(c, rep, idbuf);   /* a copy: resolving can move the exposure entries */
    memset(&a, 0, sizeof a);
    a.slot = -1;
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++)
        if (c->slots[i].state == SLOT_OPEN && c->slots[i].kind == SLOT_KIND_LOBBY &&
            memcmp(c->slots[i].scope, rep->scope, 32) == 0)
            a.slot = i;
    /* The host's factory is live: its recovery plan (exit.md 6.8), saved right after the funding engine's
     * live record, before any line, so that the two saves are one batch (D33). */
    if (c->cfg.host && (rep->kind == GZ_FUND_R_LIVE || rep->kind == GZ_FUND_R_FUNDED_LATE)) {   /* RULE-NODE:EXIT_PLAN_AT_LIVE */
        fd_live_arg_t la = {rep->scope, &rep->funding};
        if ((st = fd_nested(c, ENG_EXIT, fd_live_call, &la, out)) != GZ_OK) return st;
    }
    /* The channels of this very funding: their channel_live, in the live record's batch too (d2-open.md 3.2 R9). They
     * say channel_ready after this event, in the channel engine's own bracket (gz_op_drain). */
    if ((rep->kind == GZ_FUND_R_LIVE || rep->kind == GZ_FUND_R_FUNDED_LATE) && c->chp_on) {     /* RULE-NODE:OP_LIVE_TOLD */
        op_gone_t live = {rep->scope, &rep->funding, NULL};
        if ((st = fd_nested(c, ENG_CHAN, gz_op_live, &live, out)) != GZ_OK) return st;
    }
    st = fd_line(c, out, "fund-report", rep->scope, " kind=", (uint64_t)rep->kind);
    if (st != GZ_OK) return st;
    /* Dead: the member's channel of that attempt can never exist, so its place is free (d2-open.md 6). Before the
     * round is resolved: until that is saved the exposure is followed, and the report made again after a crash. */
    if (rep->kind == GZ_FUND_R_DEAD && c->chp_on && !c->cfg.host) {
        op_gone_t gone = {rep->scope, &rep->funding, have ? idbuf : NULL};
        if ((st = fd_nested(c, ENG_CHAN, gz_op_gone, &gone, out)) != GZ_OK) return st;   /* RULE-NODE:OP_DEAD_FREES */
    }
    /* The member's round: resolved by its own chain view (C11, C4(d)); held, or by its exposure entry. */
    if (have && (rep->kind == GZ_FUND_R_LIVE || rep->kind == GZ_FUND_R_DEAD || rep->kind == GZ_FUND_R_ABANDONED ||
                 rep->kind == GZ_FUND_R_FUNDED_LATE || rep->kind == GZ_FUND_R_NOT_LIVE)) {
        a.round_id = idbuf;
        a.end = rep->kind == GZ_FUND_R_DEAD ? GZ_SIGN_END_DEAD
              : rep->kind == GZ_FUND_R_ABANDONED ? GZ_SIGN_END_ABANDONED
              : rep->kind == GZ_FUND_R_NOT_LIVE ? GZ_SIGN_END_NOT_LIVE : GZ_SIGN_END_LIVE;   /* RULE-NODE:NOT_LIVE_RESOLVED */
        if ((st = fd_nested(c, ENG_SIGN, fd_resolve_call, &a, out)) != GZ_OK) return st;
    }
    /* A member's factory Live, or funded late: Live kept with the funding outpoint that went Live, and its
     * exit plan from the round of that funding (a plan made at an older attempt's ack is made again; review
     * of #137, H2), before the lobby closes when it is still open (P4; RULE-NODE:EXIT_AT_LIVE). */
    if ((rep->kind == GZ_FUND_R_LIVE || rep->kind == GZ_FUND_R_FUNDED_LATE) && !c->cfg.host && gz_xs_on(c)) {
        a.scope = rep->scope;
        a.funding = &rep->funding;
        if ((st = fd_nested(c, ENG_EXIT, fd_exit_call, &a, out)) != GZ_OK) return st;
    }
    if (!c->cfg.host && rep->kind == GZ_FUND_R_NOT_LIVE && (st = fd_not_live(c, rep, out)) != GZ_OK) return st;
    if ((rep->kind == GZ_FUND_R_LIVE || rep->kind == GZ_FUND_R_FUNDED_LATE) &&
        gz_fund_guard_state(c->fund, rep->scope, NULL) == GZ_FUND_G_UNGUARDED) {        /* RULE-NODE:UNGUARDED_TOLD */
        char fu[24];
        fd_att_id(fu, "att_fu_", rep->funding.txid);
        if ((st = fd_line(c, out, "funding-unguarded payments=stopped", rep->scope, NULL, 0)) != GZ_OK ||
            (st = gz_view_attention_funding(c, fu, GZ_ATT_FUNDING_UNGUARDED, a.slot >= 0 ? &c->slots[a.slot] : NULL,
                                            rep->funding.txid, 0, 0, out)) != GZ_OK)
            return st;
    }
    if (!c->cfg.host && c->sign_on && (st = fd_attention_sweep(c, out)) != GZ_OK) return st;   /* its alert, if it had one */
    /* Live, on time or (a member's) late with its seat open (C11): the lobby goes Active */
    if ((rep->kind == GZ_FUND_R_LIVE || (!c->cfg.host && rep->kind == GZ_FUND_R_FUNDED_LATE)) && a.slot >= 0)
        return fd_nested(c, ENG_SLOT0 + a.slot, fd_lobby_call, &a, out);               /* RULE-NODE:LATE_LIVE_ACTIVE */
    return GZ_OK;
}

/* ---- the engine interface ------------------------------------------------------- */

static gz_status_t fd_ops_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    return gz_fund_load(((gz_node_t *)e)->fund, rec, at);
}

/* At a start, one line a call, *said 1 while there may be more: each creation of this member's that is Live on an
 * output which funded another of its trees (safety-rule.md C7): that one ended funded, not live, and a version that
 * then forgot it signed this one. Whoever holds the first tree complete can publish it, and the live factory's
 * transactions are void. Only said: nothing is ended or stopped here. And one line if exposure records were lost:
 * a creation buried now stays as it is until they are whole (RULE:CLOSED_LOST_WAITS). */
static gz_status_t fd_live_twice(gz_node_t *c, gz_action_list_t *out, int *said)
{
    *said = 0;
    if (c->cfg.host || !c->sign_on) return GZ_OK;
    if (c->sign->exposures_lost && !c->fd_lost_said) {
        c->fd_lost_said = 1;
        *said = 1;
        return fd_line(c, out, "exposure-records-lost burials=not-judged", NULL, NULL, 0);   /* RULE-NODE:LOST_SAID */
    }
    while (c->fd_twice_next < c->sign->n_exposures) {
        size_t i = c->fd_twice_next++;
        const gz_sign_exposed_t *x = &c->sign->exposed[i];
        const gz_tree_outpoint_t *o = &c->sign->exposures[i].funding;
        const gz_sign_round_t *r = x->state == GZ_SIGN_ROUND_FREE ? gz_fd_round(c, x->round_id, NULL) : NULL;
        if ((r ? r->state : x->state) != GZ_SIGN_ROUND_LIVE ||
            gz_sign_output_closed(c->sign, o->txid, o->vout) != GZ_SIGN_OUTPUT_CLOSED) continue;
        *said = 1;
        return fd_line(c, out, "live-output-signed-for-another-tree", x->has_scope ? x->scope : NULL, NULL, 0);   /* RULE-NODE:LIVE_TWICE_SAID */
    }
    return GZ_OK;
}

static gz_status_t fd_ops_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_status_t st = fd_live_twice(e, out, more);
    if (st != GZ_OK || *more) return st;
    return gz_fund_resume(((gz_node_t *)e)->fund, out, more);
}

/* Exposure i of the signing engine, if the funding engine should follow it: held Unfinished or
 * Abandoned, or left memory so, with inputs kept (#124); or Complete (acked), held or not, while the
 * funding engine follows no acked factory of its outpoint (its lobby gone, one of the seat's earlier keys,
 * refused, not followed; re-review B of #137, Blocker 1), so that a buried spend of its inputs by another
 * transaction still makes it Dead (C4(d)). Never an Abandoned attempt archived by its lobby's drop under the watch
 * budget (gz_sign_archive_scope): the wallet stopped following that lobby and left it (C7, C11), so it is let go and
 * its place freed for the attempts of lobbies still followed (re-reviews of #137, round 5, ruling 48). An attempt of
 * the lobby made after the drop, by a later seat, is followed as any other (#141, round 3). Its funding outpoint
 * into *o. */
static int fd_exposure_open(const gz_node_t *c, size_t i, const gz_sign_round_t **r, gz_outpoint_t *o)
{
    const gz_sign_exposed_t *x = &c->sign->exposed[i];
    uint8_t st;
    *r = x->state == GZ_SIGN_ROUND_FREE ? gz_fd_round(c, x->round_id, NULL) : NULL;
    st = *r ? (*r)->state : x->state;
    memcpy(o->txid, c->sign->exposures[i].funding.txid, 32);
    o->vout = c->sign->exposures[i].funding.vout;
    if (st == GZ_SIGN_ROUND_COMPLETE && !fd_followed_at(c, o, c->sign->exposures[i].tree_digest)) return x->n_fin > 0;   /* RULE-NODE:EXPOSURE_ACKED_UNFOLLOWED */
    if (st == GZ_SIGN_ROUND_ABANDONED && x->archived) return 0;                       /* RULE-NODE:EXPOSURE_ARCHIVED */
    return (st == GZ_SIGN_ROUND_UNFINISHED || st == GZ_SIGN_ROUND_ABANDONED) && x->n_fin > 0;   /* RULE-NODE:EXPOSURE_OPEN */
}

/* C4(d) for the exposures a member never acked (#123's S9): an attempt it released partial
 * signatures for that ended Unfinished (the host gave it up, or a deadline) and then Abandoned is
 * followed by no acked factory, so nothing would see a buried spend of its funding's inputs, the
 * next attempt's funding among them (H11). Each tip, within the funding engine's step bound:
 *  - one exposure it follows whose round has left those states some other way (resolved, taken up
 *    again) is let go (review B of #128);
 *  - the next exposure it neither follows nor has settled is given, while it has room; those that
 *    wait for room are counted, each once (fd_exposed_waiting; review B of #128).
 * After a start the same, from the journal's exposures. A Complete round is followed here only while the
 * funding engine follows no acked factory of its outpoint (fd_exposure_open); once it does, it is let go.
 * RULE-NODE:EXPOSURE_FOLLOWED */
static gz_status_t fd_follow_exposures(gz_node_t *c, gz_action_list_t *out)
{
    static const uint8_t no_scope[32];
    gz_fund_exposed_in_t in;   /* function scope: no ASan use-after-scope calls (isolation) */
    gz_outpoint_t o;
    const gz_sign_round_t *r;
    gz_status_t s;
    int added, given = 0;
    size_t waiting = 0, room;
    for (size_t e = 0; e < GZ_FUND_MAX_EXPOSED; e++) {
        const gz_fund_exposed_t *fx = &c->fund->exposed[e];
        int open = 0;
        if (!fx->used) continue;
        for (size_t i = 0; i < c->sign->n_exposures && !open; i++)
            open = fd_exposure_open(c, i, &r, &o) && memcmp(o.txid, fx->funding.txid, 32) == 0 && o.vout == fx->funding.vout;
        if (open) continue;
        o = fx->funding;
        if ((s = gz_fund_member_unexpose(c->fund, &o, out)) != GZ_OK) return s;   /* RULE-NODE:EXPOSURE_LET_GO */
        break;
    }
    room = gz_fund_exposed_room(c->fund);
    size_t n = c->sign->n_exposures, start = n ? c->fd_exposure_next % n : 0;
    for (size_t j = 0; j < n; j++) {
        size_t i = (start + j) % n;   /* after the one given last: none starves the others (follow-up to #128) */
        if (!fd_exposure_open(c, i, &r, &o) || gz_fund_exposed_known(c->fund, &o)) continue;
        if (given || !room) {
            waiting++;
            continue;
        }
        const gz_sign_exposed_t *x = &c->sign->exposed[i];
        memset(&in, 0, sizeof in);
        memcpy(in.scope, r ? r->def.outer_digest : x->has_scope ? x->scope : no_scope, 32);
        in.funding = o;
        in.ins = (const uint8_t (*)[36])x->fin;
        in.n_in = x->n_fin;
        in.depth = gz_exit_signet().B;   /* the burial its watches wait for (a confirmation count, never a leaf depth) */
        added = 0;
        if ((s = gz_fund_member_exposed(c->fund, &in, out, &added)) != GZ_OK) return s;
        given = 1;
        c->fd_exposure_next = i + 1;   /* RULE-NODE:EXPOSURE_ROTATE */
        if (!added) waiting++;
    }
    c->fd_exposed_waiting = waiting;
    return GZ_OK;
}

#ifdef GZ_TEST_KINDS
/* GZ_TE_CMD_FUND_ACKED (test builds only): a member's acked factory given to the funding engine as the round's
 * Complete outcome gives it (gz_fund_member_acked), so that a program test without a real round can bring a factory
 * Live through the chain reports and the live-funding guard (spec/exit.md C-9). 12 scope (32), 14 the funding
 * transaction without witnesses, 16 vout (u32), 18 amount (u64), 20 the script (34). The ack tip is the node's tip,
 * the exit constants signet's, the whole tree held, an end height far away. 400 when the engine would not take it. */
static gz_status_t fd_test_acked(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_fund_acked_in_t in;
    gz_bytes_t sc, tx, vo, am, sp;
    if (c->cfg.host || !c->tip || gz_rec_find(cmd, 12, &sc) != 1 || sc.len != 32 || gz_rec_find(cmd, 14, &tx) != 1 ||
        tx.len == 0 || tx.len > GZ_FUND_MAX_TX || gz_rec_find(cmd, 16, &vo) != 1 || vo.len != 4 ||
        gz_rec_find(cmd, 18, &am) != 1 || am.len != 8 || gz_rec_find(cmd, 20, &sp) != 1 || sp.len != 34)
        return np_command_result(out, cmd, 400, "bad_value");
    memset(&in, 0, sizeof in);
    memcpy(in.scope, sc.data, 32);
    in.funding_tx = tx.data;
    in.funding_tx_len = tx.len;
    gz_tx_txid(tx.data, tx.len, in.funding.txid);
    in.funding.vout = gz_get_u32(vo.data);
    in.amount = gz_get_u64(am.data);
    memcpy(in.script, sp.data, 34);
    in.ack_tip = c->tip;
    in.end_height = c->tip + 100000u;
    in.own_depth = 1;
    in.whole_tree = 1;
    in.exit = gz_exit_signet();
    in.deadline_blocks = 36;
    memset(in.tree_digest, 0x7e, 32);
    in.has_tree = 1;
    if (!gz_fund_member_would_take(c->fund, &in)) return np_command_result(out, cmd, 400, "not_taken");
    gz_status_t st = gz_fund_member_acked(c->fund, &in, out);
    if (st != GZ_OK) return st;
    return np_command_result(out, cmd, 200, NULL);
}
#endif

static gz_status_t fd_ops_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    int given = 0;
#ifdef GZ_TEST_KINDS
    if (ev->kind == GZ_EVENT_USER_COMMAND) {
        gz_bytes_t v;
        if (gz_rec_find(ev->u.user.bytes, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2 &&
            gz_get_u16(v.data) == GZ_TE_CMD_FUND_ACKED)
            return fd_test_acked(c, ev->u.user.bytes, out);
    }
#endif
    if (c->fd_void_scan && ev->kind == GZ_EVENT_CHAIN && ev->u.chain.kind == GZ_CHAIN_NEW_TIP &&
        (st = fd_void_rescan(c, out)) != GZ_OK)
        return st;
    if (!c->cfg.host && c->sign_on && ev->kind == GZ_EVENT_CHAIN && ev->u.chain.kind == GZ_CHAIN_NEW_TIP) {
        if ((st = fd_acked_after_start(c, out, &given)) != GZ_OK) return st;
        if (!given && (st = fd_follow_exposures(c, out)) != GZ_OK) return st;   /* one change per tip */
        if ((st = fd_attention_sweep(c, out)) != GZ_OK) return st;            /* an alert that has ended: withdrawn */
    }
    return gz_fund_handle(c->fund, ev, out);
}

static const gz_engine_ops_t FD_OPS = {
    GZ_AREA_FUNDING, fd_ops_load, fd_ops_resume, fd_ops_handle, GZ_NODE_FD_STEP_ACTIONS, GZ_NODE_FD_STEP_BYTES,
    GZ_FUND_MAX_TIMERS,
};

/* ---- the watch_dropped notices at a start (re-reviews of #137, round 5, ruling 46) ------------------------------ */

void gz_fd_note_watch_dropped(gz_node_t *c, const uint8_t scope[32], const gz_record_t *rec)
{
    gz_bytes_t hk, at;
    if (c->cfg.host || gz_rec_find(rec->bytes, 4, &hk) != 1 || hk.len != 33 || gz_rec_find(rec->bytes, 6, &at) != 1 || at.len != 8)
        return;   /* the lobby engine's restore refuses it */
    fd_wd_note(c, scope, hk.data, gz_get_u64(at.data));
}

/* At every start: the watch_dropped notice, from the journal's drops (the funding engine's count and cache) and the
 * watch_dropped records read; a restart never hides it (local-api.md 11.4). */
gz_status_t gz_fd_dropped_view(gz_node_t *c, gz_action_list_t *out)
{
    if (c->cfg.host || !c->fund_on) return GZ_OK;
    return fd_dropped_notice(c, out);                                                   /* RULE-NODE:DROPPED_NOTICE_KEPT */
}

const gz_engine_ops_t *gz_fd_ops(void)
{
    return &FD_OPS;
}

/* The engine, at the node's init: with the signing engine only (a node that never signs funds nothing). */
gz_status_t gz_fd_init(gz_node_t *c)
{
    gz_fund_config_t fc;
    c->fund_on = 0;
    const gz_wallet_port_t *wp = c->cfg.wallet;
    /* A host funds only with a wallet port (the program's); without one, a test build keeps the
     * stand-in plan of signslot.c and a release build begins no round. A port with the funds
     * check alone (can_plan, no plan: #55's node tests) is the same here: no funding engine. */
    if (!c->sign_on || !c->cfg.sign_mem || (c->cfg.host && (!wp || !wp->plan))) return GZ_OK;
    c->fund = &((sg_mem_t *)c->cfg.sign_mem)->fund;
    gz_fund_config_default(&fc, c->cfg.host);
    fc.mode = c->cfg.host_funding;
    if (c->cfg.host) fc.wallet = *wp;
    if (c->cfg.funding_burial) fc.burial = c->cfg.funding_burial;
    fc.hooks.ctx = c;
    fc.hooks.report = fd_report;
    fc.hooks.seat_open = fd_seat_open;
    fc.hooks.output_closed = fd_output_closed;
    fc.hooks.lost = fd_lost;
    fc.hooks.builder_version = gz_vs_version;
    if (gz_fund_init(c->fund, &fc, &c->ports) != GZ_OK) return GZ_ERR_ARGUMENT;
    gz_fund_member_set_drop_needed(c->fund, gz_fd_drop_needed, c);   /* before the load: the drops cache (round 6) */
    c->fund_on = 1;
    gz_fd_acked_arm(c);   /* each start: fd_acked_after_start */
    c->fd_void_scan = 1;  /* each start: fd_void_rescan */
    c->fd_twice_next = 0; /* each start: fd_live_twice */
    c->fd_lost_said = 0;
    return GZ_OK;
}

/* ---- the local API's read of a funding (node_read.h; local-api.md 16.1) -------------------------------------- */

int gz_node_funding_read(const gz_node_t *c, const uint8_t scope[32], const uint8_t txid[32], gz_node_funding_t *out)
{
    const gz_fund_t *f;
    int found = 0;
    memset(out, 0, sizeof *out);
    if (!c || !c->fund_on || !(f = c->fund) || !scope || !txid) return 0;
    out->tip = f->tip_known ? f->tip : 0;
    out->needed = f->cfg.burial;
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++) {
        const gz_fund_factory_t *x = &f->fac[i];
        if (!x->used || memcmp(x->scope, scope, 32) != 0 || memcmp(x->funding.txid, txid, 32) != 0) continue;
        found = 1;
        if (!c->cfg.host && x->exit.B > out->needed) out->needed = x->exit.B;
        if (x->conf) {                          /* a confirmation reported this run */
            out->seen = 1;
            out->conf_height = x->conf_height;
        } else if (x->reported & 1u) {          /* answered: not confirmed */
            out->seen = 1;
        }
        break;
    }
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {
        const gz_fund_guard_t *g = &f->guard[i];
        if (!g->used || memcmp(g->scope, scope, 32) != 0 || memcmp(g->funding.txid, txid, 32) != 0) continue;
        found = 1;
        out->guard = g->state;
        if (g->depth) out->needed = g->depth;
        if (g->conf_known) {
            out->seen = 1;
            out->conf_height = g->conf ? g->conf_height : 0;
        }
        break;
    }
    return found;
}
