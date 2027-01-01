/* The solo tree's end-date payout procedure (solo-4; spec/exit.md 6.4a as
 * amended 2026-12-20; docs/design-2026-12/SOLO-TREE.md 6). See
 * gazpacho/exit_solo.h.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. Every number is [TENTATIVE, owner to confirm] and
 * is written once, in gz_xso_params_default() below. */
#include "gazpacho/exit_solo.h"
#include "gazpacho/envelope.h"
#include "gazpacho/feecap.h"
#include "gazpacho/tree.h"

#include <string.h>

/* ---- the parameters: THE one place the numbers are written ------------------ */

void gz_xso_params_default(gz_xso_params_t *p)
{
    if (!p) return;
    memset(p, 0, sizeof *p);
    /* [TENTATIVE, owner to confirm] owner direction 2026-12-20, item 1; the
     * fee study (docs/design-2026-12/PAYOUT-FEE-SETTING.md, D-feestudy-1).
     * Owner 2026-12-21: Normal's sats 10,000, matching the default
     * automatic-spend cap (was 12,000). */
    /*                       share_bp  max_sat  ceiling  stuck  tries */
    p->preset[GZ_XSO_OFF]    = (gz_xso_limits_t){ 2500,      0,       0,     3,     1 };
    p->preset[GZ_XSO_LOW]    = (gz_xso_limits_t){  500,   5000,   20000,     6,     0 };
    p->preset[GZ_XSO_NORMAL] = (gz_xso_limits_t){ 1000,  10000,   50000,     3,     0 };
    p->preset[GZ_XSO_HIGH]   = (gz_xso_limits_t){ 2500,  50000,  200000,     2,     0 };
    p->default_preset = GZ_XSO_NORMAL;
    p->abs_max_share_bp = 2500;                 /* rule (iv)'s 25%, the absolute maximum */
    /* R, a factory term (owner item 2; D-feestudy-3): default 2 sat/vB, terms in 2 to 5 sat/vB. */
    p->r_default_sat_kvb = 2000;
    p->r_min_sat_kvb = 2000;
    p->r_max_sat_kvb = 5000;
    p->hold_servers = 2;                        /* exit.md 6.4a step 3 (revssb N-M1) */
    p->stuck_conflict_blocks = 2;               /* CLIMB (revssa RL-1) */
    p->incr_relay_sat_kvb = 1000;               /* Core 28.x and 29.0 (exit.md 5.5) */
    p->child_vsize = 111;                       /* V_c (terms.md TM-3) */
    p->anchor_child_vsize = 65;                 /* exit.md 5.2 */
    p->anchor_sat = 240;
    p->alert_unconfirmed = 0;                   /* D-solo4-3: a single server's conflict is logged, never alerted */
}

/* A share never above abs_max_share_bp, which is never above the compile-time 25%. */
static uint32_t clamp_share(const gz_xso_params_t *p, uint32_t bp)
{
    uint32_t mx = p->abs_max_share_bp > GZ_XSO_ABS_MAX_SHARE_BP ? GZ_XSO_ABS_MAX_SHARE_BP : p->abs_max_share_bp;
    return bp > mx ? mx : bp;
}

/* The servers that must agree to start or end a hold: never below two. */
static uint8_t hold_need(const gz_xso_params_t *p)
{
    return p->hold_servers < GZ_XSO_MIN_HOLD_SERVERS ? (uint8_t)GZ_XSO_MIN_HOLD_SERVERS : p->hold_servers;
}

/* a x b, saturating. */
static uint64_t mul_sat(uint64_t a, uint64_t b)
{
    return a && b > UINT64_MAX / a ? UINT64_MAX : a * b;
}

/* a + b, saturating. */
static uint64_t add_sat(uint64_t a, uint64_t b)
{
    return a > UINT64_MAX - b ? UINT64_MAX : a + b;
}

void gz_xso_limits_of(const gz_xso_params_t *p, const gz_xso_setting_t *s, gz_xso_limits_t *out)
{
    uint8_t which;
    if (!p || !out) return;
    which = p->default_preset < GZ_XSO_N_PRESETS ? p->default_preset : GZ_XSO_NORMAL;
    if (s && s->preset == GZ_XSO_ADVANCED) *out = s->advanced;
    else {
        if (s && s->preset < GZ_XSO_N_PRESETS) which = s->preset;
        *out = p->preset[which];
    }
    out->share_bp = clamp_share(p, out->share_bp);
}

int gz_xso_applies(uint8_t leaf_form)
{
    return leaf_form == GZ_TREE_LEAF_FORM_SOLO;
}

uint32_t gz_xso_r_term(const gz_xso_params_t *p, uint32_t asked)
{
    if (!p) return 0;
    if (asked == 0) return p->r_default_sat_kvb;
    return asked >= p->r_min_sat_kvb && asked <= p->r_max_sat_kvb ? asked : 0;
}

/* ---- fees ----------------------------------------------------------------------- */

static uint64_t ceil_div1000(uint64_t a)
{
    return a / 1000u + (a % 1000u != 0);
}

/* floor(bp x amount / 10,000) without overflow. */
static uint64_t share_of(uint64_t amount, uint32_t bp)
{
    return amount / 10000u * bp + amount % 10000u * bp / 10000u;
}

int gz_xso_estimate(const uint32_t *answers, size_t n, uint32_t *r)
{
    uint32_t hi = 0, second = 0;
    size_t got = 0;
    if (r) *r = 0;
    if (!answers || !r) return 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t a = answers[i];
        if (!a) continue;
        got++;
        if (a > hi) { second = hi; hi = a; }
        else if (a > second) second = a;
    }
    if (got < 2) return 0;
    *r = second;
    return 1;
}

uint64_t gz_xso_ordinary_fee(const gz_xso_params_t *p, const gz_xso_payout_t *po, uint32_t r)
{
    uint64_t need;
    if (!p || !po || r == 0) return 0;
    /* the anchor-only package reaches r: nothing from the member's output */
    if ((po->fee + p->anchor_sat) * 1000u >= (uint64_t)r * (po->vsize + p->anchor_child_vsize)) return 0;
    need = ceil_div1000((uint64_t)r * (po->vsize + p->child_vsize));
    return need > po->fee ? need - po->fee : 0;
}

uint64_t gz_xso_person_limit(const gz_xso_params_t *p, const gz_xso_payout_t *po)
{
    if (!p || !po) return 0;
    return share_of(po->own_amount, clamp_share(p, p->abs_max_share_bp));
}

uint64_t gz_xso_auto_limit(const gz_xso_params_t *p, const gz_xso_limits_t *lim, const gz_xso_payout_t *po, uint32_t r)
{
    uint32_t rr = r;
    uint64_t l, s;
    if (!p || !lim || !po || r == 0) return 0;
    if (lim->ceiling_sat_kvb && rr > lim->ceiling_sat_kvb) rr = lim->ceiling_sat_kvb;
    l = gz_xso_ordinary_fee(p, po, rr);
    s = share_of(po->own_amount, clamp_share(p, lim->share_bp));
    if (s < l) l = s;
    if (lim->max_sat && lim->max_sat < l) l = lim->max_sat;
    return l;
}

/* ---- the walk ---------------------------------------------------------------- */

int gz_xso_walk(const uint8_t *state, size_t n, size_t *at)
{
    if (!state || !at || n == 0) return GZ_XSO_WALK_BAD;
    for (size_t i = 0; i < n; i++) {
        switch (state[i]) {
        case GZ_XSO_OUT_UNSPENT: *at = i; return GZ_XSO_WALK_DUE;
        case GZ_XSO_OUT_PAID: *at = i; return GZ_XSO_WALK_PAID;
        case GZ_XSO_OUT_ELSEWHERE: *at = i; return GZ_XSO_WALK_ENDED;
        case GZ_XSO_OUT_PATH: continue;   /* go down to that transaction's output on the path */
        default: return GZ_XSO_WALK_BAD;
        }
    }
    return GZ_XSO_WALK_BAD;                /* the channel output has no "path transaction" below it */
}

/* ---- the conflict the servers report ---------------------------------------------- */

typedef struct {
    int have;                  /* hold_servers or more agree: on one competitor's txid, or on an occupant (any txid) */
    uint8_t txid[32];
    uint8_t contest;
    uint8_t servers;           /* bitmap */
    uint8_t host_commitment;   /* every agreeing server says so */
    uint8_t own_step;          /* it is the wallet's own tree step by every agreeing server's figures */
    uint64_t z;                /* the second highest package rate among them, sat/kvB */
    int single;                /* a conflict outside the agreement (the first such) */
    uint8_t single_txid[32];
} conflict_t;

static int ours(const gz_xso_state_t *st, const uint8_t txid[32])
{
    uint32_t n = st->n_own < GZ_XSO_MAX_OWN ? st->n_own : GZ_XSO_MAX_OWN;
    for (uint32_t i = 0; i < n; i++)
        if (memcmp(st->own[i], txid, 32) == 0) return 1;
    return 0;
}

/* Fix round 3 (D-350-9): no own child is ever made at a fee within the relay
 * increment of the one before (gz_xso_child_signed), so field 16 is in signing
 * order, which is fee order, and each child's package replaces every earlier
 * one's. */
static uint64_t step_of(const gz_xso_params_t *p, const gz_xso_payout_t *po)
{
    return ceil_div1000((uint64_t)p->incr_relay_sat_kvb * ((uint64_t)po->vsize + p->child_vsize));
}

/* The child the wallet holds: the highest of H, the child it pushes and the person's choice. */
static uint64_t held_of(const gz_xso_state_t *st)
{
    uint64_t h = st->h > st->child_fee ? st->h : st->child_fee;
    return st->chosen > h ? st->chosen : h;
}

/* The least fee a new own child may take: the held child's plus the relay
 * increment (1 with none held), so the new package replaces the held one. */
static uint64_t least_of(const gz_xso_params_t *p, const gz_xso_state_t *st)
{
    uint64_t h = held_of(st);
    return h ? add_sat(h, step_of(p, &st->po)) : 1u;
}

/* A server's report of a conflict it can back with figures: a contest, a
 * package with a size and a fee no larger than all the money there is. */
static int reports(const gz_xso_server_t *s)
{
    return (s->conflict == GZ_XSO_CONTEST_COMPETITOR || s->conflict == GZ_XSO_CONTEST_OCCUPANT) && s->pkg_vsize > 0
           && s->pkg_fee <= GZ_XSO_MAX_MONEY;
}

/* pkg_fee is at most GZ_XSO_MAX_MONEY (reports()), so x 1000 fits. */
static uint64_t pkg_rate(const gz_xso_server_t *s)
{
    return s->pkg_vsize ? s->pkg_fee * 1000u / s->pkg_vsize : 0;
}

/* The answering servers that report the output clear: no conflict, or only
 * one of the wallet's own children. */
static int clear_count(const gz_xso_state_t *st, const gz_xso_obs_t *o)
{
    int n = 0;
    for (uint8_t i = 0; i < o->n_servers; i++) {
        const gz_xso_server_t *s = &o->srv[i];
        if (!s->answered) continue;
        if (s->conflict == GZ_XSO_CONTEST_NONE || ours(st, s->txid)) n++;
    }
    return n;
}

/* A competitor is agreed on its txid. An occupant is agreed on the output it
 * occupies, the payout's anchor (the only output of the payout anyone else can
 * spend), whatever its txid: servers that each see a different occupant, or
 * one the attacker replaces every block, all see the output occupied (fix
 * round 4, review A M1, review B M-e). A competitor agreed comes first: it is
 * a hold whatever its figures. */
static void read_conflict(const gz_xso_params_t *p, const gz_xso_state_t *st, const gz_xso_obs_t *o, conflict_t *c)
{
    uint8_t need = hold_need(p), occ_bits = 0;
    int best = 0, n_occ = 0, first_occ = -1;
    uint64_t occ_hi = 0, occ_z = 0;
    memset(c, 0, sizeof *c);
    for (uint8_t i = 0; i < o->n_servers; i++) {
        const gz_xso_server_t *s = &o->srv[i];
        uint8_t bits = 0, hc = 1, own = 1;
        int count = 0;
        uint64_t hi = 0, z = 0;
        if (!reports(s)) continue;
        if (ours(st, s->txid)) continue;
        if (s->conflict == GZ_XSO_CONTEST_OCCUPANT) {
            uint64_t ort = pkg_rate(s);
            if (first_occ < 0) first_occ = i;
            n_occ++;
            occ_bits |= (uint8_t)(1u << i);
            if (ort > occ_hi) { occ_z = occ_hi; occ_hi = ort; }    /* Z: the second highest, as below */
            else if (ort > occ_z) occ_z = ort;
            continue;
        }
        for (uint8_t j = 0; j < o->n_servers; j++) {
            const gz_xso_server_t *t = &o->srv[j];
            uint64_t rt;
            if (!reports(t) || t->conflict != s->conflict || memcmp(t->txid, s->txid, 32) != 0) continue;
            count++;
            bits |= (uint8_t)(1u << j);
            hc = (uint8_t)(hc && t->host_commitment);
            own = (uint8_t)(own && t->own_step);
            rt = pkg_rate(t);
            if (rt > hi) { z = hi; hi = rt; }                   /* Z: the second highest, so one server */
            else if (rt > z) z = rt;                            /* can neither raise it nor hide a hold */
        }
        if (count >= need && count > best) {
            best = count;
            c->have = 1;
            memcpy(c->txid, s->txid, 32);
            c->contest = s->conflict;
            c->servers = bits;
            c->host_commitment = hc;
            c->own_step = own;
            c->z = z;
        }
    }
    if (!c->have && n_occ >= need) {
        c->have = 1;
        memcpy(c->txid, o->srv[first_occ].txid, 32);           /* the first server's, for the log */
        c->contest = GZ_XSO_CONTEST_OCCUPANT;
        c->servers = occ_bits;
        c->z = occ_z;
    }
    for (uint8_t i = 0; i < o->n_servers; i++) {                /* one server's conflict: logged only */
        const gz_xso_server_t *s = &o->srv[i];
        if (!reports(s) || ours(st, s->txid) || (c->have && (c->servers & (1u << i)))) continue;
        c->single = 1;
        memcpy(c->single_txid, s->txid, 32);
        break;
    }
}

static int occ_sized(const gz_xso_payout_t *po, const gz_xso_server_t *s);

/* Y as one server values the conflict: the least fee from the member's output
 * whose package (the payout and a child) replaces it: its whole fee plus the
 * incremental relay fee on the member's package, at a package rate above the
 * conflict's, and at least o(r). */
static uint64_t y_of(const gz_xso_params_t *p, const gz_xso_payout_t *po, const gz_xso_server_t *s, uint64_t o_r)
{
    uint64_t v = (uint64_t)po->vsize + p->child_vsize, y = o_r, a;
    a = s->pkg_fee + ceil_div1000((uint64_t)p->incr_relay_sat_kvb * v);   /* pkg_fee <= GZ_XSO_MAX_MONEY */
    a = a > po->fee ? a - po->fee : 0;
    if (a > y) y = a;
    if (s->pkg_vsize) {
        uint64_t b = add_sat(add_sat(mul_sat(s->pkg_fee / s->pkg_vsize, v), mul_sat(s->pkg_fee % s->pkg_vsize, v) / s->pkg_vsize), 1u);
        b = b > po->fee ? b - po->fee : 0;
        if (b > y) y = b;
    }
    if (occ_sized(po, s)) {
        /* An occupant is evicted by sibling eviction, which also asks the new
         * child's own rate (sat/kvB, rounded down as Bitcoin Core does) to beat
         * the occupant child's own: a small child on the anchor at a high rate of
         * its own is not replaced by a package that merely pays more (fix round
         * 4, review B M-e 1). */
        uint64_t q = (s->pkg_fee - po->fee) * 1000u / (s->pkg_vsize - po->vsize);
        uint64_t e = ceil_div1000(mul_sat(q + 1u, p->child_vsize));
        if (e > y) y = e;
    }
    return y;
}

/* An occupant's package is the payout and its one child (TRUC): a report
 * whose package is no larger than the payout cannot be split, so the child's
 * own figures are unknown. */
static int occ_sized(const gz_xso_payout_t *po, const gz_xso_server_t *s)
{
    return s->conflict == GZ_XSO_CONTEST_OCCUPANT && s->pkg_vsize > po->vsize && s->pkg_fee > po->fee;
}

/* Y: the second highest of the agreeing servers' values. */
static uint64_t y_live(const gz_xso_params_t *p, const gz_xso_state_t *st, const gz_xso_obs_t *o, const conflict_t *c,
                       uint64_t o_r)
{
    uint64_t hi = 0, second = 0;
    int got = 0;
    for (uint8_t j = 0; j < o->n_servers; j++) {
        uint64_t y;
        if (!(c->servers & (1u << j))) continue;
        y = y_of(p, &st->po, &o->srv[j], o_r);
        got++;
        if (y > hi) { second = hi; hi = y; }
        else if (y > second) second = y;
    }
    return got >= 2 ? second : hi;
}

/* An occupant the signed held child replaces, as EVERY agreeing server
 * reports it (the highest figure, not the second highest: hiding a pin takes
 * every server lying; fix round 4, review A M1, review B M-e 3). A report
 * whose child's own size is unknown is not outbid. */
static int outbid_all(const gz_xso_params_t *p, const gz_xso_state_t *st, const gz_xso_obs_t *o, const conflict_t *c,
                      uint64_t o_r)
{
    for (uint8_t j = 0; j < o->n_servers; j++) {
        const gz_xso_server_t *s = &o->srv[j];
        if (!(c->servers & (1u << j))) continue;
        if (!occ_sized(&st->po, s)) return 0;
        if (y_of(p, &st->po, s, o_r) > st->child_fee) return 0;
    }
    return 1;
}

static int obs_estimate(const gz_xso_obs_t *o, uint32_t *r)
{
    uint32_t a[GZ_XSO_MAX_SERVERS];
    for (uint8_t i = 0; i < o->n_servers; i++) a[i] = o->srv[i].answered ? o->srv[i].estimate : 0;
    return gz_xso_estimate(a, o->n_servers, r);
}

/* ---- one payout ---------------------------------------------------------------- */

static int payout_ok(const gz_xso_payout_t *po)
{
    return po && (po->kind == GZ_PAYOUT_DISTRIBUTION || po->kind == GZ_PAYOUT_TREE || po->kind == GZ_PAYOUT_CHANNEL)
           && po->own_amount > 0 && po->vsize > 0;
}

int gz_xso_init(gz_xso_state_t *st, uint8_t leaf_form, const gz_xso_payout_t *po)
{
    if (!st || !payout_ok(po) || !gz_xso_applies(leaf_form)) return GZ_XSO_ARGUMENT;
    memset(st, 0, sizeof *st);
    st->po = *po;
    return GZ_XSO_OK;
}

static void event(gz_xso_decision_t *d, const gz_xso_params_t *p, const gz_xso_state_t *st, uint8_t kind, uint32_t tip,
                  uint8_t contest, uint64_t z, uint8_t servers, uint64_t fee)
{
    gz_xso_event_t *e;
    if (d->n_ev >= GZ_XSO_MAX_EVENTS) return;
    e = &d->ev[d->n_ev++];
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->log = 1;
    e->alert = kind == GZ_XSO_EV_HOLD || kind == GZ_XSO_EV_RESOLVED || kind == GZ_XSO_EV_ASK || kind == GZ_XSO_EV_RAISED
               || (kind == GZ_XSO_EV_UNCONFIRMED && p->alert_unconfirmed);
    e->tip = tip;
    memcpy(e->payout_txid, st->po.txid, 32);
    e->contest = contest;
    e->z = z;
    e->servers = servers;
    e->fee = fee;
}

/* Every event gets the action taken at its tip (an ask keeps the fee it refused). */
static void finish(gz_xso_decision_t *d)
{
    for (uint8_t i = 0; i < d->n_ev; i++) {
        d->ev[i].action = d->action;
        if (d->ev[i].kind != GZ_XSO_EV_ASK) d->ev[i].fee = d->action == GZ_XSO_ACT_SEND ? 0 : d->fee;
    }
}

/* What the wallet sends without signing anything new: its child, or the anchor-only one. */
static void base(gz_xso_decision_t *d, const gz_xso_state_t *st)
{
    if (st->child_fee) { d->action = GZ_XSO_ACT_RESEND; d->fee = st->child_fee; }
    else { d->action = GZ_XSO_ACT_SEND; d->fee = 0; }
}

/* What `d` pushes replaces the competitor, as EVERY agreeing server reports it: a higher rate, and the whole fee plus the
 * relay increment on its own size (as outbid_all judges an occupant). */
static int replaces_all(const gz_xso_params_t *p, const gz_xso_payout_t *po, const gz_xso_obs_t *o, const conflict_t *c,
                        const gz_xso_decision_t *d)
{
    int child = d->action != GZ_XSO_ACT_SEND;                   /* else the anchor-only child */
    uint64_t v = (uint64_t)po->vsize + (child ? p->child_vsize : p->anchor_child_vsize);
    uint64_t fee = add_sat(po->fee, child ? d->fee : p->anchor_sat);
    for (uint8_t j = 0; j < o->n_servers; j++) {
        const gz_xso_server_t *s = &o->srv[j];
        if (!(c->servers & (1u << j))) continue;
        if (fee < s->pkg_fee + ceil_div1000((uint64_t)p->incr_relay_sat_kvb * v)) return 0;
        if (mul_sat(fee, s->pkg_vsize) <= mul_sat(s->pkg_fee, v)) return 0;
    }
    return 1;
}

/* One tip's decision. `own`: a competitor that is the wallet's own tree step is no hold yet: the payout goes against it as
 * with no contest, and only the stuck rule makes it a hold. *step is then that conflict (`have` 0: none), for
 * gz_xso_tip to judge the decision by. */
static int tip_as(const gz_xso_params_t *p, const gz_xso_limits_t *lim, gz_xso_state_t *st, const gz_xso_obs_t *obs,
                  gz_xso_decision_t *d, int own, conflict_t *step);

int gz_xso_tip(const gz_xso_params_t *p, const gz_xso_limits_t *lim, gz_xso_state_t *st, const gz_xso_obs_t *obs,
               gz_xso_decision_t *d)
{
    gz_xso_state_t was;
    conflict_t step;
    int r;
    if (!p || !lim || !st || !obs || !d) return GZ_XSO_ARGUMENT;
    was = *st;
    r = tip_as(p, lim, st, obs, d, 1, &step);
    if (r != GZ_XSO_OK || !step.have || replaces_all(p, &st->po, obs, &step, d)) return r;
    /* The first pass's state is put back and its events in `d` are dropped on purpose: tip_as writes `d` anew. */
    *st = was;                                                  /* RULE:SOLO_OWN_STEP_OUTBID: else a competitor as any */
    return tip_as(p, lim, st, obs, d, 0, &step);
}

static int tip_as(const gz_xso_params_t *p, const gz_xso_limits_t *lim, gz_xso_state_t *st, const gz_xso_obs_t *obs,
                  gz_xso_decision_t *d, int own, conflict_t *step)
{
    conflict_t c;
    uint32_t r = 0;
    int has_r, first, hold = 0, gone, outbid = 0;
    uint64_t o_r, l, cap, pkg;
    uint32_t since;
    uint8_t v;
    memset(step, 0, sizeof *step);
    if (obs->n_servers > GZ_XSO_MAX_SERVERS) return GZ_XSO_ARGUMENT;
    memset(d, 0, sizeof *d);
    if (st->done) return GZ_XSO_OK;
    /* A height above this tip came from a tip that is gone (a reorganisation, or a source that lied): what is counted
     * from it is counted from here, else a raise or a hold waits until the chain has grown that high (rev444a). */
    if (st->sign_tip > obs->tip) st->sign_tip = obs->tip;                               /* RULE:SOLO_SIGN_TIP_GONE */
    if (st->cand_since > obs->tip) st->cand_since = obs->tip;                           /* RULE:SOLO_CAND_TIP_GONE */
    if (st->clear_since > obs->tip) st->clear_since = obs->tip;                         /* RULE:SOLO_CLEAR_TIP_GONE */
    has_r = obs_estimate(obs, &r);
    d->estimate = has_r ? r : 0;
    o_r = has_r ? gz_xso_ordinary_fee(p, &st->po, r) : 0;
    read_conflict(p, st, obs, &c);
    own = own && c.have && c.contest == GZ_XSO_CONTEST_COMPETITOR && c.own_step;

    if (obs->confirmed) {               /* the payout, or a spend that wins: the procedure ends */
        if (st->live) {
            event(d, p, st, GZ_XSO_EV_RESOLVED, obs->tip, st->live_contest, st->z, st->live_servers, 0);
            st->live = 0;
            d->save = 1;                    /* field 18 cleared in the resolved event's batch */
        }
        st->done = 1;
        d->action = GZ_XSO_ACT_NONE;
        finish(d);
        return GZ_XSO_OK;
    }

    /* A conflict one server alone reports: logged once (D-solo4-3); it changes nothing spent. */
    if (c.single && !(st->unconf_set && memcmp(st->unconf_txid, c.single_txid, 32) == 0)) {
        event(d, p, st, GZ_XSO_EV_UNCONFIRMED, obs->tip, GZ_XSO_CONTEST_NONE, 0, 0, 0);
        memcpy(st->unconf_txid, c.single_txid, 32);
        st->unconf_set = 1;
    }

    /* The output clear: hold_servers answering servers see no conflict on it
     * and no conflict is agreed, at every tip for stuck_conflict_blocks
     * blocks. Only that (or a chain fact) ends a live hold or resets the stuck
     * clock: one server's silence, even on every other tip, never does (fix
     * round 1, review A M3, review B M3 and L2). */
    if (!c.have && clear_count(st, obs) >= hold_need(p)) {
        if (!st->clear_set) {
            st->clear_set = 1;
            st->clear_since = obs->tip;
        }
    } else
        st->clear_set = 0;
    gone = st->clear_set && obs->tip >= st->clear_since && obs->tip - st->clear_since >= p->stuck_conflict_blocks;

    if (c.have) {
        /* The host's commitment paying b, once told, is not bid against (revssb N-L4). */
        if (c.contest == GZ_XSO_CONTEST_COMPETITOR && c.host_commitment && st->po.kind == GZ_PAYOUT_CHANNEL
            && obs->owed_known && obs->owed_sat + o_r >= st->po.own_amount) {
            if (st->live) {
                event(d, p, st, GZ_XSO_EV_RESOLVED, obs->tip, st->live_contest, st->z, st->live_servers, 0);
                st->live = 0;
                d->save = 1;
            }
            if (!st->yielded) event(d, p, st, GZ_XSO_EV_YIELD, obs->tip, c.contest, c.z, c.servers, 0);
            st->yielded = 1;
            st->cand_set = 0;
            d->action = GZ_XSO_ACT_NONE;
            finish(d);
            return GZ_XSO_OK;
        }
        /* D-350-10 as narrowed in fix round 4: an occupant the signed held
         * child replaces (its package and its own rate), as every agreeing
         * server reports it, is not a hold at once (the push of the held child
         * evicts it), but it never lets the wallet raise by itself, and if the
         * output stays occupied it is a hold by the stuck rule. */
        if (c.contest == GZ_XSO_CONTEST_OCCUPANT && st->child_fee && outbid_all(p, st, obs, &c, 0)) outbid = 1;
        if (own) outbid = 1;                                    /* the wallet's own tree step: by the stuck rule alone */
        else if (c.contest == GZ_XSO_CONTEST_COMPETITOR) hold = 1;
        else if (has_r && c.z < r && !outbid) hold = 1;         /* an occupant whose package misses r */
        /* The stuck rule (RL-1), keyed on the output, not on a txid: an
         * occupant replaced by another, or gone and back, is one continuing
         * conflict; the clock restarts only once hold_servers servers report the
         * output clear for stuck_conflict_blocks blocks (fix round 4, review B
         * M-e 2). */
        if (!hold && !st->live) {
            if (!st->cand_set) {
                st->cand_since = obs->tip;
                st->cand_set = 1;
            } else if (obs->tip >= st->cand_since && obs->tip - st->cand_since >= p->stuck_conflict_blocks)
                hold = 1;
        }
    } else if (gone)
        st->cand_set = 0;
    if (st->live && !gone) hold = 1;                            /* a live hold goes on until the output is clear */

    if (hold) {
        uint64_t y = st->chosen && c.have ? y_live(p, st, obs, &c, o_r) : 0;
        if (!st->live) {                                        /* c.have: a hold starts only on agreement */
            st->live = 1;
            st->live_since = obs->tip;
            st->live_contest = c.contest;
            st->live_raised = (uint8_t)(st->chosen && y > st->chosen);
            st->recorded = 1;
            d->save = 1;                                        /* field 18 written in the hold's batch */
            event(d, p, st, GZ_XSO_EV_HOLD, obs->tip, c.contest, c.z > st->z ? c.z : st->z, c.servers, 0);
        } else if (st->chosen && y > st->chosen && !st->live_raised) {
            st->live_raised = 1;
            d->save = 1;
            event(d, p, st, GZ_XSO_EV_RAISED, obs->tip, c.contest, c.z > st->z ? c.z : st->z, c.servers, 0);
        }
        if (c.have) {
            memcpy(st->live_txid, c.txid, 32);
            st->live_servers = c.servers;
            if (c.contest == GZ_XSO_CONTEST_COMPETITOR && st->live_contest != c.contest) {
                st->live_contest = c.contest;
                d->save = 1;
            }
            /* payout_hold: the first contest (a competitor once seen stays one), Z never lowered */
            if (!st->first_contest || (c.contest == GZ_XSO_CONTEST_COMPETITOR && st->first_contest != c.contest)) {
                if (!st->first_contest) st->first_tip = obs->tip;
                st->first_contest = c.contest;
                st->recorded = 1;
                d->save = 1;
            }
            if (c.z > st->z) {
                st->z = c.z;
                st->recorded = 1;
                d->save = 1;
            }
        }
    } else if (st->live) {
        event(d, p, st, GZ_XSO_EV_RESOLVED, obs->tip, st->live_contest, st->z, st->live_servers, 0);
        st->live = 0;
        d->save = 1;
    }

    /* An agreed conflict that is no hold: never a raise by itself (fix round
     * 4). An adequate child of someone else's (a sibling's bid at or above r):
     * spend nothing more; an outbid occupant: the held child pushed again.
     * The wallet's own step is no one else's: bid as with no contest. */
    if (own && !hold) {
        *step = c;
        c.have = 0;
    }
    if (c.have && !hold) {
        if (outbid) base(d, st);
        else d->action = GZ_XSO_ACT_NONE;
        finish(d);
        return GZ_XSO_OK;
    }

    first = st->sent_tip == 0;
    if (first) {
        st->sent_tip = obs->tip;
        st->sign_tip = obs->tip;
        if (st->tries || st->child_fee) first = 0;              /* a start after a child: no new first try */
    }
    base(d, st);
    if (st->live || !obs->can_sign || !has_r) { finish(d); return GZ_XSO_OK; }

    /* blocks since the last signing; a tip below it (a reorganisation) counts none (review A L2, B L1) */
    since = obs->tip >= st->sign_tip ? obs->tip - st->sign_tip : 0;
    l = gz_xso_auto_limit(p, lim, &st->po, r);
    if (lim->max_tries && st->tries >= lim->max_tries) {        /* Off: one try, then ask */
        if (!st->asked && since >= lim->stuck_blocks) {
            event(d, p, st, GZ_XSO_EV_ASK, obs->tip, GZ_XSO_CONTEST_NONE, 0, 0, l);
            st->asked = 1;
        }
        finish(d);
        return GZ_XSO_OK;
    }
    if (l == 0 || l < least_of(p, st)) { finish(d); return GZ_XSO_OK; }   /* never cheaper than H, and a step above it */
    if (!first && since < lim->stuck_blocks) { finish(d); return GZ_XSO_OK; }

    cap = gz_fc_cap(obs->fee_cap);
    pkg = gz_fc_package(st->po.fee, l);
    v = (uint8_t)gz_fc_judge(pkg, cap, 0, 0);                   /* waiting loses no balance: no gain to rescue */
    if (v == GZ_FC_ASK) {
        d->verdict = GZ_FC_ASK;
        if (st->asked_fee != l) event(d, p, st, GZ_XSO_EV_ASK, obs->tip, GZ_XSO_CONTEST_NONE, 0, 0, l);
        st->asked_fee = l;
        finish(d);
        return GZ_XSO_OK;
    }
    d->action = GZ_XSO_ACT_CHILD;
    d->fee = l;
    d->automatic = 1;
    d->verdict = v;
    d->save = 1;
    st->h = l;                                                  /* H rises before the first broadcast */
    st->tries++;
    st->sign_tip = obs->tip;
    st->recorded = 1;
    finish(d);
    return GZ_XSO_OK;
}

int gz_xso_child_signed(const gz_xso_params_t *p, gz_xso_state_t *st, const uint8_t txid[32], uint64_t fee)
{
    if (!p || !st || !txid) return 0;
    if (ours(st, txid)) return 1;                               /* the same bytes again: nothing new */
    /* D-350-9: never a new txid within the relay increment of the child
     * already signed (no fresh same-fee child): such a child could never
     * replace its elder, so both could linger. Push the held bytes again. */
    if (st->child_fee && fee < add_sat(st->child_fee, step_of(p, &st->po))) return 0;
    if (st->n_own >= GZ_XSO_MAX_OWN) {                         /* full: the cheapest (the first) goes */
        memmove(st->own[0], st->own[1], (size_t)(GZ_XSO_MAX_OWN - 1) * 32u);
        st->n_own = GZ_XSO_MAX_OWN - 1;
    }
    memcpy(st->own[st->n_own], txid, 32);
    st->n_own++;
    st->recorded = 1;
    st->child_fee = fee;
    return 1;
}

/* ---- the person's choice ------------------------------------------------------------ */

/* The person's amount against the core's own figures: the ONE judgement the
 * preview (its `possible`) and the confirm both use (fix round 3, review A
 * RM3, review B L-c), so a preview never offers what the confirm refuses. */
static int judge(const gz_xso_preview_t *now, uint64_t amount)
{
    if (now->has_y) {
        if (amount != now->y) return GZ_XSO_MISMATCH;
        if (amount > now->limit) return GZ_XSO_NOT_POSSIBLE;
    } else if (amount < 1 || amount > now->limit)
        return GZ_XSO_MISMATCH;
    if (amount < now->least) return GZ_XSO_BELOW_HELD;         /* never cheaper than what is signed */
    return GZ_XSO_OK;
}

int gz_xso_preview(const gz_xso_params_t *p, const gz_xso_state_t *st, const gz_xso_obs_t *obs, gz_xso_preview_t *pv)
{
    conflict_t c;
    uint32_t r = 0;
    int has_r;
    uint64_t o_r, y;
    if (!p || !st || !obs || !pv || obs->n_servers > GZ_XSO_MAX_SERVERS) return GZ_XSO_ARGUMENT;
    memset(pv, 0, sizeof *pv);
    if (st->done || obs->confirmed) return GZ_XSO_NOT_HELD;
    read_conflict(p, st, obs, &c);
    if (!c.have) return GZ_XSO_NOT_HELD;                        /* the history alone is not a hold */
    has_r = obs_estimate(obs, &r);
    o_r = has_r ? gz_xso_ordinary_fee(p, &st->po, r) : 0;
    pv->tip = obs->tip;
    pv->ordinary = o_r;
    pv->limit = gz_xso_person_limit(p, &st->po);                /* never above GZ_XSO_ABS_MAX_SHARE_BP */
    pv->z = c.z;
    pv->estimate = has_r ? r : 0;
    pv->servers = c.servers;
    pv->contest = c.contest;
    pv->held = held_of(st);
    pv->least = least_of(p, st);
    if (has_r) {
        y = y_live(p, st, obs, &c, o_r);
        pv->has_y = 1;
        pv->covered = pv->held && y <= pv->held;                /* the held child already pays it */
        pv->y = y > pv->least ? y : pv->least;                  /* and a new child must replace the held one */
    }
    pv->possible = judge(pv, pv->has_y ? pv->y : pv->least) == GZ_XSO_OK;
    pv->over_cap = gz_fc_judge(gz_fc_package(st->po.fee, pv->has_y ? pv->y : pv->least), gz_fc_cap(obs->fee_cap), 0, 0)
                   != GZ_FC_WITHIN;
    return GZ_XSO_OK;
}

int gz_xso_confirm(const gz_xso_params_t *p, gz_xso_state_t *st, const gz_xso_obs_t *obs, const gz_xso_preview_t *pv,
                   uint64_t amount, const uint8_t request_id[16], gz_xso_decision_t *d)
{
    gz_xso_preview_t now;
    int v;
    if (!p || !st || !obs || !pv || !request_id || !d) return GZ_XSO_ARGUMENT;
    if (obs->tip != pv->tip) return GZ_XSO_EXPIRED;
    if (gz_xso_preview(p, st, obs, &now) != GZ_XSO_OK) return GZ_XSO_NOT_HELD;
    /* Every figure is the core's own, from the live state: the caller's
     * preview only has to agree with it (review A M1, review B H1). */
    if (pv->has_y != now.has_y || (now.has_y && pv->y != now.y)) return GZ_XSO_MISMATCH;   /* a preview of another Y */
    if ((v = judge(&now, amount)) != GZ_XSO_OK) return v;
    if (gz_fc_judge(gz_fc_package(st->po.fee, amount), gz_fc_cap(obs->fee_cap), 0, 0) != GZ_FC_WITHIN)
        return GZ_XSO_OVER_CAP;                                 /* the absolute fee cap judges it too */
    if (!obs->can_sign) return GZ_XSO_NO_SIGN;
    memset(d, 0, sizeof *d);
    d->action = GZ_XSO_ACT_CHILD;
    d->fee = amount;
    d->automatic = 0;
    d->save = 1;
    d->verdict = GZ_FC_WITHIN;
    d->estimate = now.estimate;
    st->chosen = amount;                                        /* field 12: above every earlier choice (amount >= least) */
    memcpy(st->request_id, request_id, 16);
    st->recorded = 1;
    st->live_raised = 0;
    return GZ_XSO_OK;
}

/* ---- payout_hold --------------------------------------------------------------------- */

#define F_SCOPE   0
#define F_TXID    2
#define F_CONTEST 4
#define F_FIRST   6
#define F_Z       8
#define F_H       10
#define F_CHOSEN  12
#define F_REQUEST 14
#define F_OWN     16   /* fix round 1: every own child's txid, n x 32 bytes */
#define F_LIVE    18   /* fix round 1: the live hold: contest (1), since (4), raised (1) */
#define LIVE_LEN  6

size_t gz_xso_hold_encode(const uint8_t scope[32], const gz_xso_state_t *st, uint8_t *buf, size_t cap)
{
    size_t at = 0;
    uint8_t b8[8], b4[4];
    static const uint8_t zero[16];
    if (!scope || !st || !buf) return 0;
    if (gz_rec_put(buf, cap, &at, F_SCOPE, scope, 32) != GZ_OK) return 0;
    if (gz_rec_put(buf, cap, &at, F_TXID, st->po.txid, 32) != GZ_OK) return 0;
    if (st->first_contest) {
        gz_put_u32(b4, st->first_tip);
        gz_put_u64(b8, st->z);
        if (gz_rec_put(buf, cap, &at, F_CONTEST, &st->first_contest, 1) != GZ_OK
            || gz_rec_put(buf, cap, &at, F_FIRST, b4, 4) != GZ_OK || gz_rec_put(buf, cap, &at, F_Z, b8, 8) != GZ_OK)
            return 0;
    }
    gz_put_u64(b8, st->h);
    if (gz_rec_put(buf, cap, &at, F_H, b8, 8) != GZ_OK) return 0;
    gz_put_u64(b8, st->chosen);
    if (gz_rec_put(buf, cap, &at, F_CHOSEN, b8, 8) != GZ_OK) return 0;
    if (memcmp(st->request_id, zero, 16) != 0 && gz_rec_put(buf, cap, &at, F_REQUEST, st->request_id, 16) != GZ_OK)
        return 0;
    if (st->n_own) {
        uint32_t n = st->n_own < GZ_XSO_MAX_OWN ? st->n_own : GZ_XSO_MAX_OWN;
        if (gz_rec_put(buf, cap, &at, F_OWN, &st->own[0][0], (size_t)n * 32u) != GZ_OK) return 0;
    }
    if (st->live) {
        uint8_t lv[LIVE_LEN];
        lv[0] = st->live_contest;
        gz_put_u32(lv + 1, st->live_since);
        lv[5] = st->live_raised ? 1 : 0;
        if (gz_rec_put(buf, cap, &at, F_LIVE, lv, LIVE_LEN) != GZ_OK) return 0;
    }
    return at;
}

static int fields_known(gz_bytes_t s)
{
    size_t at = 0, k;
    uint64_t type, len;
    if (!gz_rec_valid(s)) return 0;
    while (at < s.len) {
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &type))) return 0;
        at += k;
        if (!(k = gz_bigsize_get(s.data + at, s.len - at, &len))) return 0;
        at += k;
        if (len > s.len - at) return 0;
        at += (size_t)len;
        if (!(type & 1) && type > F_LIVE) return 0;             /* an unknown even field */
    }
    return 1;
}

static int fixed(gz_bytes_t s, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(s, type, v) == 1 && v->len == len;
}

int gz_xso_hold_decode(const uint8_t *bytes, size_t len, uint8_t scope[32], gz_xso_state_t *st)
{
    gz_bytes_t s, v;
    uint8_t contest = 0, rid[16], lv[LIVE_LEN];
    uint32_t first = 0;
    uint64_t z = 0, h, chosen, most;
    int has_rid = 0, has_live = 0, f;
    gz_bytes_t own = { NULL, 0 };
    if (!bytes || !scope || !st) return 0;
    s.data = bytes;
    s.len = len;
    if (!fields_known(s)) return 0;
    if (!fixed(s, F_SCOPE, 32, &v)) return 0;
    memcpy(scope, v.data, 32);
    if (!fixed(s, F_TXID, 32, &v) || memcmp(v.data, st->po.txid, 32) != 0) return 0;
    if ((f = gz_rec_find(s, F_CONTEST, &v)) == 1) {
        if (v.len != 1 || (v.data[0] != GZ_XSO_CONTEST_COMPETITOR && v.data[0] != GZ_XSO_CONTEST_OCCUPANT)) return 0;
        contest = v.data[0];
        if (!fixed(s, F_FIRST, 4, &v)) return 0;
        first = gz_get_u32(v.data);
        if (!fixed(s, F_Z, 8, &v)) return 0;
        z = gz_get_u64(v.data);
    } else if (f != 0 || gz_rec_find(s, F_FIRST, &v) != 0 || gz_rec_find(s, F_Z, &v) != 0)
        return 0;
    if (!fixed(s, F_H, 8, &v)) return 0;
    h = gz_get_u64(v.data);
    if (!fixed(s, F_CHOSEN, 8, &v)) return 0;
    chosen = gz_get_u64(v.data);
    if ((f = gz_rec_find(s, F_REQUEST, &v)) == 1) {
        if (v.len != 16) return 0;
        memcpy(rid, v.data, 16);
        has_rid = 1;
    } else if (f != 0)
        return 0;
    /* no H or choice above the compile-time 25%: such a record is not ours to re-sign (review B M4) */
    most = share_of(st->po.own_amount, GZ_XSO_ABS_MAX_SHARE_BP);
    if (h > most || chosen > most) return 0;
    if ((f = gz_rec_find(s, F_OWN, &v)) == 1) {
        if (v.len == 0 || v.len % 32u != 0 || v.len / 32u > GZ_XSO_MAX_OWN) return 0;
        own = v;
    } else if (f != 0)
        return 0;
    if ((f = gz_rec_find(s, F_LIVE, &v)) == 1) {
        if (v.len != LIVE_LEN || (v.data[0] != GZ_XSO_CONTEST_COMPETITOR && v.data[0] != GZ_XSO_CONTEST_OCCUPANT)
            || v.data[5] > 1)
            return 0;
        memcpy(lv, v.data, LIVE_LEN);
        has_live = 1;
    } else if (f != 0)
        return 0;
    /* applied only once the whole record read: never lowered */
    st->recorded = 1;
    if (contest && (!st->first_contest || contest == GZ_XSO_CONTEST_COMPETITOR)) {
        if (!st->first_contest) st->first_tip = first;
        st->first_contest = contest;
    }
    if (z > st->z) st->z = z;
    if (h > st->h) st->h = h;
    if (chosen > st->chosen) st->chosen = chosen;
    if (has_rid) memcpy(st->request_id, rid, 16);
    if (st->h && !st->tries) st->tries = 1;
    if (st->h > st->child_fee) st->child_fee = st->h;           /* the child the journal's exit_spend holds */
    if (st->chosen > st->child_fee) st->child_fee = st->chosen;
    for (size_t i = 0; i < own.len / 32u; i++)                  /* every own child remembered again */
        if (!ours(st, own.data + 32u * i) && st->n_own < GZ_XSO_MAX_OWN) memcpy(st->own[st->n_own++], own.data + 32u * i, 32);
    if (has_live) {                                             /* still live: no second alert, a resolved one at its end */
        st->live = 1;
        st->live_contest = lv[0];
        st->live_since = gz_get_u32(lv + 1);
        st->live_raised = lv[5];
    }
    return 1;
}

/* ---- the log entry ----------------------------------------------------------------- */

typedef struct {
    char *b;
    size_t cap, at;
    int ok;
} txt_t;

static void t_str(txt_t *t, const char *s)
{
    while (*s) {
        if (t->at + 1 >= t->cap) { t->ok = 0; return; }
        t->b[t->at++] = *s++;
    }
}

static void t_u64(txt_t *t, uint64_t v)
{
    char d[21];
    int n = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) {
        if (t->at + 1 >= t->cap) { t->ok = 0; return; }
        t->b[t->at++] = d[--n];
    }
}

static void t_hex(txt_t *t, const uint8_t *p, size_t n, int reversed)
{
    static const char h[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        uint8_t c = p[reversed ? n - 1 - i : i];
        if (t->at + 2 >= t->cap) { t->ok = 0; return; }
        t->b[t->at++] = h[c >> 4];
        t->b[t->at++] = h[c & 15];
    }
}

size_t gz_xso_log_text(const gz_xso_event_t *ev, char *buf, size_t cap)
{
    static const char *const kinds[] = { "exit_payout_event", "exit_payout_held", "exit_payout_hold_resolved",
                                         "exit_payout_hold_unconfirmed", "exit_payout_ask", "exit_payout_yield",
                                         "exit_payout_held_raised" };
    static const char *const contests[] = { "none", "competitor", "occupant" };
    static const char *const actions[] = { "none", "send", "child", "resend" };
    txt_t t;
    if (!ev || !buf || cap == 0) return 0;
    t.b = buf;
    t.cap = cap;
    t.at = 0;
    t.ok = 1;
    t_str(&t, kinds[ev->kind <= GZ_XSO_EV_RAISED ? ev->kind : 0]);
    t_str(&t, " tip=");
    t_u64(&t, ev->tip);
    t_str(&t, " payout=");
    t_hex(&t, ev->payout_txid, 32, 1);
    t_str(&t, " contest=");
    t_str(&t, contests[ev->contest <= GZ_XSO_CONTEST_OCCUPANT ? ev->contest : 0]);
    t_str(&t, " z=");
    t_u64(&t, ev->z);
    t_str(&t, " servers=0x");
    t_hex(&t, &ev->servers, 1, 0);
    t_str(&t, " action=");
    t_str(&t, actions[ev->action <= GZ_XSO_ACT_RESEND ? ev->action : 0]);
    t_str(&t, " fee=");
    t_u64(&t, ev->fee);
    if (!t.ok) return 0;
    buf[t.at] = 0;
    return t.at;
}
