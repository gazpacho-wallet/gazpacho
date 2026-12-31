/* The member's sweeps after leaving alone (core/exit/exit_sweep.c; spec/exit.md
 * 6.3 step 7; docs/design-2026-12/UPSTREAM-COMPARE.md X-9, X-10). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * Outcomes, every amount to the sat and every height to the block, with the
 * weights of the real items (wallet/sweep: to_local 335 WU, a second stage
 * 303 WU at W_host 144; tests/exit/test_sweep_build.c checks them against the
 * signed transaction):
 *   - to_local of 60,000 confirmed at C: shown "back at C + 144"; nothing
 *     built at tip C + 142; built at C + 143 (the next block, C + 144, is the
 *     first BIP 68 allows), at 0.1 sat/vB: fee 14, paying 59,986; saved
 *     before it is sent; sent once per tip until confirmed; RETURNED with its
 *     height once buried (B = 3), "returned: 59,986 sat in transaction T";
 *   - two second stages due at one tip go in one sweep (fee 23 for two
 *     inputs), one due later in its own;
 *   - the fee: the estimate clamped to [floor, ceiling]; none: nothing built;
 *     over the absolute cap: asked, never built;
 *   - dust: 350 sat at 0.1 sat/vB is not swept (its fee 11 + 330 > 350),
 *     shown UNECONOMIC with the rate, and 341 is the smallest swept;
 *   - a restart at every save point: before the save the sweep is built again
 *     (same items, fee and amount); after it, the record brings it back and
 *     it is sent at once if due;
 *   - release builds: nothing built; "sweeping is not enabled in this
 *     release; your coins are waiting and safe";
 *   - hostile (run alone with the argument "hostile"): a reorganised
 *     commitment restarts the delay (nothing sent at the old due tip), a
 *     parent replaced or a sweep's input spent by another transaction ends
 *     the sweep DEAD and the output LOST, a view that puts a parent above the
 *     tip is not a confirmation, a stalling host (commitment or sweep kept out
 *     of blocks) gets no early or second sweep, and a corrupt or foreign
 *     record is refused.
 * The regtest outcomes are tests/regtest/sweep_regtest.py. */
#include "../check.h"
#include "gazpacho/exit_sweep.h"
#include <string.h>

#define W 144u
#define C 1000u
#define TL_W 335u
#define SS_W 303u

static gz_xsw_item_t item(uint8_t kind, uint8_t tag, uint64_t value, uint32_t weight)
{
    gz_xsw_item_t it;
    memset(&it, 0, sizeof it);
    it.kind = kind;
    memset(it.txid, tag, 32);
    it.vout = kind == GZ_XSW_TO_LOCAL ? 2u : 0u;
    it.value = value;
    it.csv = W;
    it.weight = weight;
    return it;
}

/* a channel whose one destination (receive index 7) is already taken and saved */
static void init_dest(gz_xsw_t *s)
{
    gz_xsw_init(s);
    s->dest_state = GZ_XSW_DEST_SAVED;
    s->dest_index = 7;
}

static void params(gz_xsw_params_t *p)
{
    gz_xsw_params_signet(p);
    p->enabled = 1;   /* the test builds' hook */
}

static void view_at(gz_xsw_view_t *v, uint32_t tip)
{
    memset(v, 0, sizeof *v);
    v->tip = tip;
    v->estimate = 100;   /* 0.1 sat/vB */
    v->agreed = 1;       /* the chain sources agree (test_one_source: when they do not) */
}

/* a txid never used before in this run */
static void fresh_txid(uint8_t txid[32])
{
    static uint32_t n;
    memset(txid, 0x5a, 32);
    n++;
    txid[0] = (uint8_t)n;
    txid[1] = (uint8_t)(n >> 8);
}

/* run one tip's actions as a caller would, with no crash: builds and bumps (b), sends (se), saved returns and
 * deaths (d); alerts are saved and counted in ALERTS; a lookup changes nothing (the view is fixed) */
static uint32_t ALERTS;
static gz_xsw_action_t LAST_ALERT;
static int run_tip(gz_xsw_t *s, const gz_xsw_params_t *p, const gz_xsw_view_t *v, int *built, int *sent, int *done)
{
    gz_xsw_action_t a;
    uint8_t txid[32];
    int guard = 0;
    *built = *sent = *done = 0;
    for (;;) {
        if (gz_xsw_next(s, p, v, &a) != GZ_XSW_OK) return 0;
        if (a.kind == GZ_XSW_A_NONE) return 1;
        if (++guard > 64) return 0;
        if (a.kind == GZ_XSW_A_BUILD || a.kind == GZ_XSW_A_BUMP) {
            fresh_txid(txid);
            if (gz_xsw_built(s, &a, txid, s->dest_index) != GZ_XSW_OK) return 0;
            (*built)++;
        } else if (a.kind == GZ_XSW_A_SAVE || a.kind == GZ_XSW_A_SAVE_DONE || a.kind == GZ_XSW_A_SAVE_DEST ||
                   a.kind == GZ_XSW_A_ALERT) {
            if (a.kind == GZ_XSW_A_SAVE_DONE) (*done)++;
            if (a.kind == GZ_XSW_A_ALERT) {
                ALERTS++;
                LAST_ALERT = a;
            }
            if (gz_xsw_saved(s, &a) != GZ_XSW_OK) return 0;
        } else if (a.kind == GZ_XSW_A_TAKE_DEST) {
            if (gz_xsw_dest_taken(s, &a, 7) != GZ_XSW_OK) return 0;
        } else if (a.kind == GZ_XSW_A_SEND) {
            if (!gz_xsw_may_send(s, v, a.sweep)) return 0;
            (*sent)++;
        }
    }
}

static void test_to_local(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t txid[32];
    int b, se, d;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && s.n_items == 1);   /* the same output twice is one item */
    /* the commitment in the mempool: waiting */
    view_at(&v, C - 1);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_WAITING && vi.back_at == 0);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* confirmed at C: "your coins come back to your wallet at block C + 144" */
    view_at(&v, C);
    v.conf[0] = C;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_MATURING && vi.back_at == C + W);
    /* two blocks before: nothing. Kills xsw-early-by-one. */
    view_at(&v, C + W - 2);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_MATURING);
    /* due at C + 143: built at 0.1 sat/vB, vsize ceil((214 + 335) / 4) = 138, fee ceil(13.8) = 14, paying
     * 59,986. Kills xsw-late-by-one, xsw-fee-floor, xsw-amount-plus-fee. */
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_DUE);   /* Kills xsw-view-asked. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    CHECK(a.mask == 1u && a.rate == 100 && a.fee == 14 && a.amount == 59986 && a.height == C + W - 1);
    CHECK(gz_xsw_fee(&s, 1u, 100) == 14);
    /* built, not saved: the next action is the save, never a send. Kills xsw-send-before-save. */
    memset(txid, 0xa0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && s.n_sweeps == 0);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.n_sweeps == 1 && s.dest_index == 7);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.returned == 59986);
    /* sent once at this tip. Kills xsw-send-every-call. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.sweep == 0);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* next tip, unconfirmed: sent again */
    view_at(&v, C + W);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && d == 0);
    /* confirmed at C + 145, one confirmation: not sent, not done. Kills xsw-resend-confirmed. */
    view_at(&v, C + W + 1);
    v.conf[0] = C;
    v.sweep_conf[0] = C + W + 1;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0);
    /* two confirmations: still not buried. Kills xsw-returned-early. */
    view_at(&v, C + W + 2);
    v.conf[0] = C;
    v.sweep_conf[0] = C + W + 1;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && s.sweep[0].state == GZ_XSW_S_SAVED);
    /* three: RETURNED at its height, "returned: 59,986 sat in transaction T" */
    view_at(&v, C + W + 3);
    v.conf[0] = C;
    v.sweep_conf[0] = C + W + 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_RETURNED &&
          a.height == C + W + 1 && a.amount == 59986);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_RETURNED && vi.returned == 59986 &&
          vi.height == C + W + 1 && memcmp(vi.txid, txid, 32) == 0);
    CHECK(strcmp(gz_xsw_vstate_text(GZ_XSW_V_RETURNED), "returned: X sat in transaction T") == 0);
    CHECK(strcmp(gz_xsw_vstate_text(GZ_XSW_V_MATURING), "your coins come back to your wallet at block N") == 0);
    /* nothing more, ever */
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0);
}

static void test_burial_and_batch(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), s1 = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W),
                  s2 = item(GZ_XSW_SECOND_TIMEOUT, 3, 15000, SS_W);
    uint8_t txid[32];
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK &&
          gz_xsw_add_item(&s, &s2) == GZ_XSW_OK);
    /* a delay of 1 with B = 3: due only once the parent has 3 confirmations. Kills xsw-no-burial. */
    s.item[1].csv = 1;
    view_at(&v, C + 1);
    v.conf[1] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_back_at(&s, &p, &v, 1) == C + 3);   /* max(csv, B). Kills xsw-back-at-b. */
    view_at(&v, C + 2);
    v.conf[1] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 2u);
    s.item[1].csv = W;
    /* both second stages confirmed at C + 1 and the commitment at C: to_local due at C + 143 alone */
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK &&
          gz_xsw_add_item(&s, &s2) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    v.conf[1] = C + 1;
    v.conf[2] = C + 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 1u);
    memset(txid, 0xb0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    /* at C + 144 the two second stages in ONE sweep: weight 214 + 2 x 303 = 820, vsize 205, fee 21; pays
     * 35,000 - 21 = 34,979. Kills xsw-batch-one. */
    view_at(&v, C + W);
    v.conf[0] = C;
    v.conf[1] = C + 1;
    v.conf[2] = C + 1;
    v.sweep_conf[0] = C + W;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 6u && a.fee == 21 &&
          a.amount == 34979);
    /* a live sweep's outputs are not built into another (gz_xsw_built refuses an overlap). Kills xsw-built-overlap. */
    {
        gz_xsw_action_t bad = a;
        bad.mask = 1u;
        CHECK(gz_xsw_built(&s, &bad, txid, 7) == GZ_XSW_STATE);
    }
}

static void test_fee_rules(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    /* the rate: the floor below it, the ceiling above it. Kills xsw-no-floor, xsw-no-ceiling. */
    CHECK(gz_xsw_rate(&p, 1) == 100);
    CHECK(gz_xsw_rate(&p, 2500) == 2500);
    CHECK(gz_xsw_rate(&p, 900000) == 50000);
    /* no estimate: nothing built, shown waiting for one. Kills xsw-no-estimate-floor. */
    CHECK(gz_xsw_rate(&p, 0) == 0);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    v.estimate = 0;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_NO_ESTIMATE);
    /* at the ceiling, 50 sat/vB: fee 138 x 50 = 6,900 (137 x 50 with the size rounded down). Kills xsw-vsize-floor. */
    v.estimate = 70000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 6900 && a.amount == 53100);
    /* over the absolute cap (6,899): asked, never built. Kills xsw-cap-ignored. */
    p.cap = 6899;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_ASKED);
    p.cap = 6900;   /* at the cap: within (FC-1) */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 6900);
}

static void test_dust(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    /* a second stage alone: vsize ceil(517 / 4) = 130, fee 13 at 0.1 sat/vB: swept from 13 + 330 = 343 */
    gz_xsw_item_t small = item(GZ_XSW_SECOND_SUCCESS, 4, 342, SS_W);
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &small) == GZ_XSW_OK);
    CHECK(gz_xsw_fee(&s, 1u, 100) == 13);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    /* 342: listed, never dropped. Kills xsw-economic-gt, xsw-economic-no-dust. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC && vi.value == 342 &&
          vi.rate == 100);
    /* 343: swept, paying exactly 330 */
    s.item[0].value = 343;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 13 && a.amount == 330);
    /* uneconomic at a high rate, swept again once fees fall */
    s.item[0].value = 2000;
    v.estimate = 20000;   /* 20 sat/vB: fee 2,600 */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC && vi.rate == 20000);
    v.estimate = 1000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 130 && a.amount == 1870);
}

static void test_restart(void)
{
    gz_xsw_t s, r;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a, first;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), s1 = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    uint8_t rec[GZ_XSW_REC_MAX], rec2[GZ_XSW_REC_MAX], txid[32];
    size_t len = 0, len2 = 0;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    v.conf[1] = C + 5;
    /* save point 1, before the save: a crash loses the candidate; the restart builds the same sweep */
    CHECK(gz_xsw_next(&s, &p, &v, &first) == GZ_XSW_OK && first.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xc0, 32);
    CHECK(gz_xsw_built(&s, &first, txid, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK && len == 16);   /* the destination only */
    init_dest(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK && gz_xsw_add_item(&r, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.n_sweeps == 0);
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == first.mask &&
          a.fee == first.fee && a.amount == first.amount);
    /* save point 2, after the save: the record (written with the candidate) brings it back; sent at once */
    CHECK(gz_xsw_encode(&s, 1, rec, sizeof rec, &len) == GZ_XSW_OK);
    init_dest(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK && gz_xsw_add_item(&r, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.n_sweeps == 1 && r.sweep[0].mask == 1u &&
          r.sweep[0].fee == 14 && r.sweep[0].amount == 59986 && r.dest_index == 7 &&
          r.sweep[0].built_tip == C + W - 1 && memcmp(r.sweep[0].txid, txid, 32) == 0);
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.sweep == 0);
    /* the second stage is not in it: built next, at its own due tip only (C + 5 + 143) */
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* save point 3, the return saved: the record says RETURNED; a restart sends nothing */
    view_at(&v, C + W + 3);
    v.conf[0] = C;
    v.conf[1] = C + 5;
    v.sweep_conf[0] = C + W + 1;
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && gz_xsw_saved(&r, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_encode(&r, 0, rec2, sizeof rec2, &len2) == GZ_XSW_OK);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&s, rec2, len2) == GZ_XSW_OK && s.sweep[0].state == GZ_XSW_S_RETURNED &&
          s.sweep[0].height == C + W + 1);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* the order of the items when added again does not matter: outpoints, not positions, are saved */
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &s1) == GZ_XSW_OK && gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&s, rec2, len2) == GZ_XSW_OK && s.sweep[0].mask == 2u);
}

static void test_release(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    gz_xsw_params_signet(&p);
    CHECK(p.enabled == 0 && p.B == 3 && p.floor_rate == 100);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, C + W + 50);
    v.conf[0] = C;
    /* nothing built; the screen says why, and that the coins are safe. Kills xsw-release-builds. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_NOT_ENABLED);
    CHECK(strcmp(gz_xsw_vstate_text(vi.state),
                 "sweeping is not enabled in this release; your coins are waiting and safe: only your key can spend "
                 "them") == 0);
    /* BEFORE THE DATE TOO (rev b L5): a build that cannot sweep never says "your coins come back to your wallet
     * at block N"; an enabled one does. Kills xsw-no-date-when-off. */
    view_at(&v, C + 10);
    v.conf[0] = C;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_NOT_ENABLED);
    p.enabled = 1;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_MATURING && vi.back_at == C + W);
    /* and before the commitment confirms it only waits (no date is promised there) */
    p.enabled = 0;
    view_at(&v, C - 1);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_WAITING);
}

/* ---- fix round 3 (reviews rev410a, rev410b of #410) ---- */

static void spent(gz_xsw_view_t *v, uint32_t i, uint32_t h, const uint8_t who[32], uint8_t ours);

/* A REFUSED SIGNATURE (rev b M4, M2; rev a M3): the signer refuses a sweep this core asked for honestly (a wallet
 * address ahead of the signer's own mark; a restored signer). The engine does not ask again at every call for
 * ever: it tells the member, with the reason, and asks once more a day later. */
static void test_refused(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a, none;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t txid[32];
    uint32_t t, T = C + W - 1;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.height == T);
    /* the signer refuses: the address */
    CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_ADDRESS) == GZ_XSW_OK);
    /* the member is told: an alert, the reason, and the block it is asked again. Kills xsw-refused-shown. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED && vi.alert == 1 &&
          vi.why == GZ_XSW_R_ADDRESS && vi.back_at == T + GZ_XSW_REFUSED_RETRY && vi.value == 60000);
    CHECK(strstr(gz_xsw_vstate_text(GZ_XSW_V_REFUSED), "your signer refused to sign the return of these coins") != NULL &&
          strstr(gz_xsw_vstate_text(GZ_XSW_V_REFUSED), "they are safe: only your key can spend them") != NULL);
    CHECK(strstr(gz_xsw_refused_text(GZ_XSW_R_ADDRESS), "more addresses than the signer knows of") != NULL);
    CHECK(strstr(gz_xsw_refused_text(GZ_XSW_R_RESTORED), "restored from its words") != NULL);
    CHECK(gz_xsw_refused_text(0) != NULL && gz_xsw_refused_text(99) != NULL);
    /* nothing is asked again at this tip, nor at any of the next 143. Kills xsw-refused-waits. */
    for (t = T; t < T + GZ_XSW_REFUSED_RETRY; t++) {
        view_at(&v, t);
        v.conf[0] = C;
        if (gz_xsw_next(&s, &p, &v, &a) != GZ_XSW_OK || a.kind != GZ_XSW_A_NONE) break;
        if (gz_xsw_view_item(&s, &p, &v, 0, &vi) != GZ_XSW_OK || vi.state != GZ_XSW_V_REFUSED) break;
    }
    CHECK(t == T + GZ_XSW_REFUSED_RETRY);
    /* a day later it is asked once more (Kills xsw-refused-retry-late); refused again (a restored signer this
     * time): told again, with that reason */
    view_at(&v, T + GZ_XSW_REFUSED_RETRY);
    v.conf[0] = C;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_DUE);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 14);
    CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_RESTORED) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &none) == GZ_XSW_OK && none.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED &&
          vi.why == GZ_XSW_R_RESTORED && vi.back_at == T + 2u * GZ_XSW_REFUSED_RETRY);
    /* a reason out of range is OTHER; the call fits only a BUILD, a BUMP or a SEND */
    CHECK(gz_xsw_refused(&s, &a, 0) == GZ_XSW_OK && s.refused == GZ_XSW_R_OTHER);
    CHECK(gz_xsw_refused(&s, &a, 99) == GZ_XSW_OK && s.refused == GZ_XSW_R_OTHER);
    CHECK(gz_xsw_refused(NULL, &a, 1) == GZ_XSW_ARGUMENT && gz_xsw_refused(&s, NULL, 1) == GZ_XSW_ARGUMENT);
    CHECK(gz_xsw_refused(&s, &none, 1) == GZ_XSW_STATE);
    /* then the signer signs after all: the refusal is over. Kills xsw-signed-clears. */
    view_at(&v, T + 2u * GZ_XSW_REFUSED_RETRY);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xb7, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK && s.refused == 0);
    CHECK(gz_xsw_refused(&s, &a, 1) == GZ_XSW_STATE);   /* a candidate waits to be saved */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.alert == 0);
    /* A SAVED SWEEP THE SIGNER WILL NOT SIGN AGAIN (after a signer restart its mark is lower; the record holds
     * no signed bytes): never shown as "returning"; offered again at the next tip. Kills xsw-refused-send-shown. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.height == v.tip);
    CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_ADDRESS) == GZ_XSW_OK);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED && vi.alert == 1 &&
          vi.why == GZ_XSW_R_ADDRESS && vi.returned == 59986);
    CHECK(gz_xsw_next(&s, &p, &v, &none) == GZ_XSW_OK && none.kind == GZ_XSW_A_NONE);
    view_at(&v, T + 2u * GZ_XSW_REFUSED_RETRY + 1u);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);   /* signed this time: no report */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT);   /* Kills xsw-refused-send-anew. */
    {
        gz_xsw_action_t bad = a;
        bad.sweep = 5;
        CHECK(gz_xsw_refused(&s, &bad, 1) == GZ_XSW_STATE);   /* no such saved sweep */
    }
    /* A RE-FEE REFUSED: the estimate rose, the signer refuses the new version (its fee limit): the saved version
     * is still sent at every tip, and no new version is asked again for a day. */
    s.refused = 0;
    view_at(&v, T + 2u * GZ_XSW_REFUSED_RETRY + GZ_XSW_REFEE_GAP);
    v.conf[0] = C;
    v.estimate = 5000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.fee == 690);
    CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_FEE) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &none) == GZ_XSW_OK && none.kind == GZ_XSW_A_NONE);
    view_at(&v, T + 2u * GZ_XSW_REFUSED_RETRY + GZ_XSW_REFEE_GAP + 1u);
    v.conf[0] = C;
    v.estimate = 5000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);   /* the saved version, still sent */
    CHECK(gz_xsw_next(&s, &p, &v, &none) == GZ_XSW_OK && none.kind == GZ_XSW_A_NONE);
    view_at(&v, T + 3u * GZ_XSW_REFUSED_RETRY + GZ_XSW_REFEE_GAP);
    v.conf[0] = C;
    v.estimate = 5000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.fee == 690);
}

/* A REFUSED BROADCAST HOLDS BACK NOTHING ELSE (review rev410c of #410, M1): sweep 0 (to_local) is saved and the
 * signer will not sign it again, at any tip, for a reason of its own (its fee: a signer restarted with a lower
 * limit). The second stage that comes due ten blocks later is asked for at its first tip, signed, and sent at
 * every tip, while the first is still refused at each. Before the fix each refused SEND moved the 144-block wait
 * for building to its own tip, so the second was never asked for in 1,000 tips. */
static void test_refused_send_alone(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), ss = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    uint32_t t, T = C + W - 1, built_at = 0, built = 0, refused = 0, sent = 0;
    int b, se, d, ok = 1;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &ss) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    v.conf[1] = C + 10u;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1 && s.n_sweeps == 1 && s.sweep[0].mask == 1u);
    for (t = T + 1u; ok && t <= T + 300u; t++) {
        int guard = 0;
        view_at(&v, t);
        v.conf[0] = C;
        v.conf[1] = C + 10u;
        for (;;) {
            uint8_t txid[32];
            if (gz_xsw_next(&s, &p, &v, &a) != GZ_XSW_OK || ++guard > 16) { ok = 0; break; }
            if (a.kind == GZ_XSW_A_NONE) break;
            if (a.kind == GZ_XSW_A_SEND && a.sweep == 0) {
                if (gz_xsw_refused(&s, &a, GZ_XSW_R_FEE) != GZ_XSW_OK) ok = 0;
                refused++;
            } else if (a.kind == GZ_XSW_A_SEND) {
                sent++;
            } else if (a.kind == GZ_XSW_A_BUILD) {
                if (a.mask != 2u) ok = 0;
                built++;
                built_at = t;
                fresh_txid(txid);
                if (gz_xsw_built(&s, &a, txid, 7) != GZ_XSW_OK) ok = 0;
            } else if (a.kind != GZ_XSW_A_SAVE || gz_xsw_saved(&s, &a) != GZ_XSW_OK) {
                ok = 0;
            }
        }
        /* at every tip the first shows its own reason and the next block, never a block that moves away */
        if (gz_xsw_view_item(&s, &p, &v, 0, &vi) != GZ_XSW_OK || vi.state != GZ_XSW_V_REFUSED || vi.alert != 1 ||
            vi.why != GZ_XSW_R_FEE || vi.back_at != t + 1u || vi.returned != 59986)
            ok = 0;
        /* and the second is never shown refused */
        if (gz_xsw_view_item(&s, &p, &v, 1, &vi) != GZ_XSW_OK || vi.alert != 0 ||
            vi.state != (t < T + 10u ? GZ_XSW_V_MATURING : GZ_XSW_V_SENT))
            ok = 0;
    }
    CHECK(ok && refused == 300u);
    CHECK(built == 1u && built_at == T + 10u && sent == 291u);   /* Kills xsw-refused-send-alone. */
    CHECK(s.refused == 0 && s.refused_tip == 0);
    /* THE TWO REASONS ARE KEPT APART: a refused BUILD (the address) beside a refused SEND (the fee) leaves the
     * saved sweep its own reason and the next block, and the waiting output the build's reason and a day; and a
     * refused SEND after it does not move that day. Kills xsw-refused-send-why. */
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &ss) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    v.conf[1] = C + 10u;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1);
    for (t = T + 10u; t <= T + 11u; t++) {
        view_at(&v, t);
        v.conf[0] = C;
        v.conf[1] = C + 10u;
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.sweep == 0);
        CHECK(gz_xsw_refused(&s, &a, t == T + 10u ? 99 : GZ_XSW_R_FEE) == GZ_XSW_OK);   /* out of range: OTHER */
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == (t == T + 10u ? GZ_XSW_A_BUILD : GZ_XSW_A_NONE));
        if (t == T + 10u) CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_ADDRESS) == GZ_XSW_OK);
        CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED &&
              vi.why == (t == T + 10u ? GZ_XSW_R_OTHER : GZ_XSW_R_FEE) && vi.back_at == t + 1u);
        CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED &&
              vi.why == GZ_XSW_R_ADDRESS && vi.back_at == T + 10u + GZ_XSW_REFUSED_RETRY);
    }
}

/* A REFUSED SWEEP THAT CONFIRMS AFTER ALL (rev410d L2): sent, then refused at the next tip (the signer started
 * again), and the earlier broadcast confirms. From the tip that shows it confirmed the line says "returning", not
 * "your signer refused, asked again at block N": it is not asked again. The same when the chain names the sweep, or
 * an earlier version of it, as the spender of its input. On one source's word the sweep is still offered, so the
 * refusal is still shown. */
static void test_refused_send_confirms(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint32_t T = C + W - 1, how;
    int b, se, d;
    params(&p);
    for (how = 0; how < 3; how++) {
        uint8_t who[32];
        init_dest(&s);
        CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
        view_at(&v, T);
        v.conf[0] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1);
        memcpy(who, s.sweep[0].txid, 32);
        if (how == 2) {                                    /* a second version, the first one confirms */
            view_at(&v, T + GZ_XSW_REFEE_GAP);
            v.conf[0] = C;
            v.estimate = 5000;
            CHECK(run_tip(&s, &p, &v, &b, &se, &d) && s.n_sweeps == 1 && s.sweep[0].n_old == 1);
        }
        view_at(&v, T + 10u);
        v.conf[0] = C;
        if (how == 2) v.estimate = 5000;
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
        CHECK(gz_xsw_refused(&s, &a, GZ_XSW_R_ADDRESS) == GZ_XSW_OK);
        CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_REFUSED && vi.alert == 1);
        view_at(&v, T + 11u);
        v.conf[0] = C;
        if (how == 0) v.sweep_conf[0] = T + 11u;
        else spent(&v, 0, T + 11u, who, 1);
        v.agreed = 0;
        CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK &&
              vi.state == GZ_XSW_V_REFUSED);   /* Kills xsw-refused-send-one-source. */
        v.agreed = 1;
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
        CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.alert == 0 &&
              vi.why == 0);   /* Kills xsw-refused-send-confirmed, xsw-refused-send-spent. */
    }
}

/* BESIDE THE OTHER EXITS (the merge of #449 and #451): the host's recovery publishes the host's own commitment, and
 * the exit of the funded attempt publishes the path and, from E, the channel's payout. Each spends the channel's
 * output, as the member's own commitment does, so one of the three confirms and the others never can. Switched off,
 * nothing is asked for at any tip, whichever it was: no address, no signature, no broadcast. Switched on, nothing is
 * asked for either when it was not the member's commitment. */
static void test_beside_other_exits(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), ss = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    uint32_t t, own, on, asked, alerts;
    for (own = 0; own < 2; own++) {
        for (on = 0; on < 2; on++) {
            params(&p);
            p.enabled = (uint8_t)on;
            gz_xsw_init(&s);
            CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &ss) == GZ_XSW_OK);
            asked = alerts = 0;
            for (t = C; t < C + 1000u; t++) {
                int guard = 0;
                view_at(&v, t);
                if (own) v.conf[0] = v.conf[1] = C;
                else v.gone[0] = v.gone[1] = t >= C + 2u;   /* the other spend of the channel's output is buried */
                while (guard++ < 8 && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind != GZ_XSW_A_NONE) {
                    if (a.kind != GZ_XSW_A_ALERT) {
                        asked++;
                        break;
                    }
                    alerts++;
                    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK);
                }
            }
            CHECK(alerts == (own ? 0u : 2u));
            if (own && on) CHECK(asked != 0);              /* the check can see a request */
            else CHECK(asked == 0 && s.dest_state == GZ_XSW_DEST_NONE && s.n_sweeps == 0);
        }
    }
}

/* "RETURNED" IS LOOKED AT AGAIN (rev a M4, rev b L1): a sweep recorded returned whose block is reorganised away,
 * or whose burial was a false report, is noticed at the next agreed tip, saved again and sent again. After 144
 * confirmations it is final. */
static void test_returned_recheck(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t txid[32];
    uint32_t T = C + W - 1, H = C + W + 1;
    int b, se, d;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xc3, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    /* buried at H + 2: returned */
    view_at(&v, H + 2);
    v.conf[0] = C;
    v.sweep_conf[0] = H;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && s.sweep[0].state == GZ_XSW_S_RETURNED && s.sweep[0].height == H);
    /* still confirmed at the next tip: nothing. Kills xsw-returned-conf. */
    view_at(&v, H + 3);
    v.conf[0] = C;
    v.sweep_conf[0] = H;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0);
    /* confirmed as the spender of its input (the view gives the spend, not its height): still confirmed.
     * Kills xsw-returned-by-spend. */
    view_at(&v, H + 3);
    v.conf[0] = C;
    spent(&v, 0, H, txid, 1);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0 && s.sweep[0].state == GZ_XSW_S_RETURNED);
    /* one chain source's word un-returns nothing */
    view_at(&v, H + 4);
    v.conf[0] = C;
    v.agreed = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && s.sweep[0].state == GZ_XSW_S_RETURNED);
    /* REORGANISED AWAY (or the report was false): the agreed view shows no confirmation and the output unspent.
     * Saved again, and sent again at this very tip. Kills xsw-returned-rechecked. */
    view_at(&v, H + 4);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_SAVED &&
          a.sweep == 0);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.sweep[0].state == GZ_XSW_S_SAVED && s.sweep[0].height == 0);   /* Kills xsw-unreturned-height. */
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_STATE);   /* only a returned sweep */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.sweep == 0);
    {
        /* the record round trip: it is a saved sweep again */
        gz_xsw_t r;
        uint8_t rec[GZ_XSW_REC_MAX];
        size_t len = 0;
        gz_xsw_init(&r);
        CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK);
        CHECK(gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK && gz_xsw_decode(&r, rec, len) == GZ_XSW_OK);
        CHECK(r.sweep[0].state == GZ_XSW_S_SAVED && r.sweep[0].height == 0);
    }
    /* it confirms again at H + 6 and is buried at H + 8: returned, at its new height */
    view_at(&v, H + 8);
    v.conf[0] = C;
    v.sweep_conf[0] = H + 6;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && s.sweep[0].state == GZ_XSW_S_RETURNED &&
          s.sweep[0].height == H + 6);
    /* 143 confirmations and gone: still looked at. 144: final, whatever a view says. Kills xsw-returned-deep. */
    view_at(&v, H + 6 + GZ_XSW_DEEP - 1u);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && se == 0 && s.sweep[0].state == GZ_XSW_S_RETURNED);
    view_at(&v, H + 6 + GZ_XSW_DEEP - 2u);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_SAVED);
    /* a tip that went back below the sweep's block: looked at too */
    view_at(&v, H + 5);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_SAVED);
}

/* A SWEEP RECORDED DEAD THAT CONFIRMS AFTER ALL (rev a L4, rev b L2): it was called dead on a spend report that
 * was later withdrawn, was rebuilt, and then the first one confirmed. The coins are home: it is recorded
 * returned and shown returned, not "coming back now" for ever. */
static void test_dead_confirms(void)
{
    gz_xsw_t s, r;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t first[32], other[32], rec[GZ_XSW_REC_MAX];
    size_t len = 0;
    uint32_t T = C + W - 1;
    int b, se, d;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(first, 0xd1, 32);
    CHECK(gz_xsw_built(&s, &a, first, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    /* a report: the output spent at T + 1 by a stranger, buried at T + 3: dead, and the alert */
    memset(other, 0xee, 32);
    view_at(&v, T + 3);
    v.conf[0] = C;
    spent(&v, 0, T + 1, other, 0);
    ALERTS = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && s.sweep[0].state == GZ_XSW_S_DEAD && ALERTS == 1 && s.strikes == 1);
    /* the report is withdrawn: the output is unspent; the sweep is rebuilt (another transaction) and sent */
    view_at(&v, T + 4);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1 && s.n_sweeps == 2 && s.sweep[1].state == GZ_XSW_S_SAVED);
    /* THE FIRST ONE CONFIRMS at T + 5, buried at T + 7: the rebuilt one is dead (its input is spent), the first
     * is returned with its own amount. Kills xsw-dead-confirmed-returns. */
    view_at(&v, T + 7);
    v.conf[0] = C;
    spent(&v, 0, T + 5, first, 1);
    ALERTS = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 2 && ALERTS == 0);
    CHECK(s.sweep[1].state == GZ_XSW_S_DEAD && s.sweep[0].state == GZ_XSW_S_RETURNED && s.sweep[0].height == T + 5 &&
          s.sweep[0].amount == 59986 && s.strikes == 0);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_RETURNED && vi.returned == 59986 &&
          vi.height == T + 5 && memcmp(vi.txid, first, 32) == 0 && vi.alert == 0);
    /* nothing more is built for it, and the record round trip keeps it */
    view_at(&v, T + 8);
    v.conf[0] = C;
    spent(&v, 0, T + 5, first, 1);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0);
    gz_xsw_init(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK);
    CHECK(gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK && gz_xsw_decode(&r, rec, len) == GZ_XSW_OK);
    CHECK(r.sweep[0].state == GZ_XSW_S_RETURNED && r.sweep[1].state == GZ_XSW_S_DEAD);
    /* while a live sweep still holds the output, a dead one is not made returned (the live one dies first) */
    {
        gz_xsw_action_t forged;
        memset(&forged, 0, sizeof forged);
        forged.kind = GZ_XSW_A_SAVE_DONE;
        forged.sweep = 1;
        forged.state = GZ_XSW_S_RETURNED;
        forged.height = T + 5;
        CHECK(gz_xsw_saved(&s, &forged) == GZ_XSW_STATE);   /* sweep 0 (returned) holds the same output. Kills xsw-dead-return-overlap. */
    }
}

/* THE FEE LIMITS COMPILED IN (D-sweeps3-1): the engine builds nothing the signer's check refuses: at most 7,000
 * sat an output, at most a quarter of what the output holds, at most 10,000 sat a sweep whatever the person's cap. */
static void test_compiled_limits(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t small = item(GZ_XSW_TO_LOCAL, 1, 27599, TL_W), big = item(GZ_XSW_TO_LOCAL, 1, 600000, TL_W),
                  s1 = item(GZ_XSW_SECOND_SUCCESS, 2, 200000, SS_W), s2 = item(GZ_XSW_SECOND_TIMEOUT, 3, 150000, SS_W);
    uint8_t txid[32];
    uint32_t T = C + W - 1;
    int b, se, d;
    CHECK(GZ_XSW_FEE_INPUT_MAX == 7000u && GZ_XSW_FEE_VALUE_PART == 4u && GZ_XSW_FEE_SWEEP_MAX == 10000u &&
          GZ_XSW_FEE_CHANNEL_MAX == 63000u);
    /* A QUARTER OF THE VALUE, the first version too (rev a L3): at the ceiling (50 sat/vB) a to_local alone
     * pays 6,900. An output of 27,599 would pay more than a quarter of itself: listed, not swept; 27,600 is
     * swept. Kills xsw-fee-share-first and xsw-fee-share-round-up (27,599 / 4 is
     * 6,899.75: 6,900 is above it). */
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &small) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    v.estimate = 50000;
    CHECK(gz_xsw_fee(&s, 1u, 50000) == 6900);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC && vi.rate == 50000);
    s.item[0].value = 27600;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 6900 && a.amount == 20700);
    /* once fees fall it is swept: at 0.1 sat/vB the 27,599 pay 14 */
    s.item[0].value = 27599;
    v.estimate = 100;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 14);
    /* 7,000 SAT AN OUTPUT: a caller whose ceiling is above the signer's figures (60 sat/vB: 8,280 sat for this
     * output) gets nothing built for the signer to refuse; at 50 sat/vB it is built. Kills xsw-fee-per-output. */
    params(&p);
    p.ceiling_rate = 60000;
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &big) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = C;
    v.estimate = 60000;
    CHECK(gz_xsw_fee(&s, 1u, 60000) == 8280);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC);
    v.estimate = 50000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 6900);
    /* ... and a re-fee is held to it too: built at 0.1 sat/vB, the estimate rises to 60 sat/vB: no new version
     * (8,280 sat); at 50 sat/vB the new version pays 6,900. Kills xsw-refee-per-output. */
    v.estimate = 100;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.fee == 14);
    memset(txid, 0xe5, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    view_at(&v, T + GZ_XSW_REFEE_GAP);
    v.conf[0] = C;
    v.estimate = 60000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);
    view_at(&v, T + GZ_XSW_REFEE_GAP + 1u);
    v.conf[0] = C;
    v.estimate = 50000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.fee == 6900);
    /* 10,000 SAT A SWEEP, WHATEVER THE PERSON'S CAP (rev b M4: one fee limit in both places): with the cap
     * raised to 50,000 the three outputs at 50 sat/vB (14,450 sat together) are still split, to_local alone
     * (6,900), then each second stage alone (6,500; the two together would pay 10,250). Kills
     * xsw-split-at-compiled. */
    params(&p);
    p.cap = 50000;
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &big) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK &&
          gz_xsw_add_item(&s, &s2) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = v.conf[1] = v.conf[2] = C;
    v.estimate = 50000;
    CHECK(gz_xsw_fee(&s, 7u, 50000) == 14450 && gz_xsw_fee(&s, 6u, 50000) == 10250 && gz_xsw_fee(&s, 2u, 50000) == 6500);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 1u && a.fee == 6900);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 3 && s.n_sweeps == 3);
    CHECK(s.sweep[0].fee + s.sweep[1].fee + s.sweep[2].fee == 6900u + 6500u + 6500u);
    CHECK(s.sweep[0].fee + s.sweep[1].fee + s.sweep[2].fee <= 3u * GZ_XSW_FEE_INPUT_MAX);
    /* ... and a re-fee of a batch is held to it: the three built together at 0.1 sat/vB (29 sat); the estimate
     * rises to 50 sat/vB (14,450 sat): no new version. At 30 sat/vB (8,670 sat) there is one. Kills
     * xsw-refee-compiled. */
    params(&p);
    p.cap = 50000;
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &big) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK &&
          gz_xsw_add_item(&s, &s2) == GZ_XSW_OK);
    view_at(&v, T);
    v.conf[0] = v.conf[1] = v.conf[2] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.n_sweeps == 1 && s.sweep[0].fee == 29);
    view_at(&v, T + GZ_XSW_REFEE_GAP);
    v.conf[0] = v.conf[1] = v.conf[2] = C;
    v.estimate = 50000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);
    view_at(&v, T + GZ_XSW_REFEE_GAP + 1u);
    v.conf[0] = v.conf[1] = v.conf[2] = C;
    v.estimate = 30000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 8670 && s.sweep[0].n_old == 1);
}

static void test_arguments(void)
{
    gz_xsw_t s;
    gz_xsw_item_t it = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    init_dest(&s);
    it.kind = 4;
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_ARGUMENT);
    it = item(GZ_XSW_TO_LOCAL, 1, 0, TL_W);
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_ARGUMENT);
    it = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    it.csv = 0;
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_ARGUMENT);
    it.csv = 0x10000;
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_ARGUMENT);
    it = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_OK);
    it.value = 60001;   /* the same outpoint with another value: a caller's bug */
    CHECK(gz_xsw_add_item(&s, &it) == GZ_XSW_ARGUMENT);
    CHECK(gz_xsw_fee(&s, 2u, 100) == 0);   /* a bit with no item */
}

/* ---- hostile ---- */

static void test_reorg(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t txid[32];
    int b, se, d;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    /* the commitment confirmed at C, then reorganised out and confirmed again at C + 5: at the old due tip
     * (C + 143) nothing is built, the screen shows the new date; due at C + 148. Kills xsw-early-by-one. */
    view_at(&v, C + W - 1);
    v.conf[0] = C + 5;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_MATURING && vi.back_at == C + 5 + W);
    view_at(&v, C + 5 + W - 1);
    v.conf[0] = C + 5;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xd0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
          a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    /* a saved sweep whose parent is reorganised again (back in the mempool): not sent; then confirmed at
     * C + 20: not sent until C + 20 + 143. Kills xsw-send-unconfirmed-parent, xsw-send-early. */
    view_at(&v, C + 5 + W);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && se == 0 && b == 0);
    CHECK(gz_xsw_may_send(&s, &v, 0) == 0);
    view_at(&v, C + 20 + W - 2);
    v.conf[0] = C + 20;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && se == 0 && b == 0);
    view_at(&v, C + 20 + W - 1);
    v.conf[0] = C + 20;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && se == 1 && b == 0);
    /* a parent reported above the tip is no confirmation */
    view_at(&v, C + 20 + W);
    v.conf[0] = C + 20 + W + 1;
    CHECK(gz_xsw_may_send(&s, &v, 0) == 0);
}

static void test_dead(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), s1 = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    uint8_t txid[32], foreign[32];
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xe0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
          gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    /* its broadcast refused for a conflict, nothing known spent: the engine asks the chain source per input,
     * once a tip; the sweep is NOT dead on a refusal alone (fix round 1). Kills xsw-lookup-never. */
    view_at(&v, C + W);
    v.conf[0] = C;
    v.sweep_conflict[0] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_LOOKUP && a.sweep == 0 && a.mask == 1u);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind != GZ_XSW_A_LOOKUP && a.kind != GZ_XSW_A_SAVE_DONE);
    /* the answer: a transaction of someone else's spends to_local, confirmed at C + W, one confirmation: not
     * yet dead (a reorganisation may undo it), not sent, no alert */
    memset(foreign, 0x99, 32);
    view_at(&v, C + W + 1);
    v.conf[0] = C;
    v.sweep_conflict[0] = 1;
    v.spent_h[0] = C + W;
    memcpy(v.spender[0], foreign, 32);
    {
        int b, se, d;
        ALERTS = 0;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0 && ALERTS == 0);   /* Kills xsw-dead-at-one. */
    }
    /* buried (B = 3): DEAD; then an ALERT naming the output and the spender: a penalty (rev b L6: no claim or a
     * penalty, never a quiet "lost". Kills xsw-conflict-ignored, xsw-dead-height, xsw-classify-ours. */
    view_at(&v, C + W + 2);
    v.conf[0] = C;
    v.spent_h[0] = C + W;
    memcpy(v.spender[0], foreign, 32);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_DEAD);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.sweep[0].state == GZ_XSW_S_DEAD && s.sweep[0].height == 0);
    CHECK(s.strikes == 1 && s.strike_tip == C + W + 2);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_ALERT && a.item == 0 &&
          a.cls == GZ_XSW_C_TAKEN && a.serious == 1 && a.height == C + W && memcmp(a.txid, foreign, 32) == 0);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.alerted == 1u);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_TAKEN && vi.alert == 1 &&
          memcmp(vi.txid, foreign, 32) == 0 && vi.height == C + W);
    CHECK(strstr(gz_xsw_vstate_text(GZ_XSW_V_TAKEN), "not by this wallet: a penalty") != NULL &&
          strstr(gz_xsw_vstate_text(GZ_XSW_V_TAKEN), "counterparty") == NULL);
    /* given once: not again at a later tip */
    view_at(&v, C + W + 50);
    v.conf[0] = C;
    v.spent_h[0] = C + W;
    memcpy(v.spender[0], foreign, 32);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);   /* Kills xsw-alert-every-tip. */
    /* the HTLC transaction replaced (its input spent otherwise, buried): the second stage is GONE, never built,
     * and alerted. Kills xsw-confirmed-gone. */
    view_at(&v, C + W + 200);
    v.conf[0] = C;
    v.spent_h[0] = C + W;
    memcpy(v.spender[0], foreign, 32);
    v.conf[1] = C + 1;
    v.gone[1] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_ALERT && a.item == 1 &&
          a.cls == GZ_XSW_C_GONE && a.serious == 1);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_GONE && vi.alert == 1 &&
          vi.back_at == 0);   /* no date for a parent that can never confirm */
    /* a saved sweep whose parent becomes gone ends DEAD. Kills xsw-gone-ignored. */
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W);
    v.conf[0] = C + 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
          gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    v.gone[0] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_DEAD);
}

/* ---- the reviewers' High (fix round 1 of #410): one input of a batch spent elsewhere ---- */

static gz_xsw_item_t TL3, S13, S23;

/* three items, all due from C + W - 1 on (to_local at C, the second stages at C - 10): built in one sweep */
static void three(gz_xsw_t *s, gz_xsw_params_t *p, gz_xsw_view_t *v, uint32_t tip)
{
    TL3 = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    S13 = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    S23 = item(GZ_XSW_SECOND_TIMEOUT, 3, 15000, SS_W);
    params(p);
    gz_xsw_init(s);
    gz_xsw_add_item(s, &TL3);
    gz_xsw_add_item(s, &S13);
    gz_xsw_add_item(s, &S23);
    view_at(v, tip);
    v->conf[0] = C;
    v->conf[1] = C - 10;
    v->conf[2] = C - 10;
}

/* the view at `tip` with item `i` spent at `h` by `who` (ours: another copy of this wallet) */
static void spent(gz_xsw_view_t *v, uint32_t i, uint32_t h, const uint8_t who[32], uint8_t ours)
{
    v->spent_h[i] = h;
    memcpy(v->spender[i], who, 32);
    v->spender_ours[i] = ours;
}

/* The scenario both reviewers reproduced: the batch of three is built, saved and sent at T; a transaction
 * that is not the batch spends ONE of its inputs (second stage A) and confirms at T + 1, so the batch is
 * refused. The engine asks which input is spent, waits for the spend's burial, records the batch dead,
 * gives the event, and rebuilds the OTHER TWO at the next tip it may, exactly 75,000 - 22. */
static void spent_one(uint8_t ours)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    uint8_t other[32], txid[32];
    uint32_t T = C + W - 1;
    int b, se, d;
    three(&s, &p, &v, T);
    memset(other, ours ? 0x0e : 0xf0, 32);
    ALERTS = 0;
    /* the destination taken and saved first (M2), then the batch of three: fee 29, 94,971. Kills xsw-dest-lazy,
     * xsw-dest-saved-first. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_TAKE_DEST);
    CHECK(gz_xsw_dest_taken(&s, &a, 7) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DEST && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 7u && a.fee == 29 &&
          a.amount == 95000u - 29u);
    fresh_txid(txid);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && s.n_sweeps == 1 && s.sweep[0].mask == 7u);
    /* T + 1: refused; the lookup finds A spent at T + 1 */
    view_at(&v, T + 1);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    v.sweep_conflict[0] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_LOOKUP && a.mask == 7u);
    spent(&v, 1, T + 1, other, ours);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0);   /* not buried yet: nothing */
    CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK &&
          vi.state == (ours ? GZ_XSW_V_ELSEWHERE : GZ_XSW_V_TAKEN) && memcmp(vi.txid, other, 32) == 0);
    /* T + 3: the spend buried: the batch DEAD, the event given, nothing built at this tip (backoff 1) */
    view_at(&v, T + 3);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 1, T + 1, other, ours);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && b == 0 && ALERTS == 1);
    CHECK(LAST_ALERT.item == 1 && LAST_ALERT.cls == (ours ? GZ_XSW_C_OURS_ELSEWHERE : GZ_XSW_C_TAKEN) &&
          LAST_ALERT.serious == (ours ? 0 : 1) && memcmp(LAST_ALERT.txid, other, 32) == 0);   /* Kills xsw-taken-not-serious. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_RETRY && vi.back_at == T + 4);
    /* T + 4: the other two rebuilt WITHOUT the spent input: 214 + 335 + 303 = 852 WU, vsize 213, fee 22,
     * paying 75,000 - 22 = 74,978. Kills xsw-rebuild-spent, xsw-backoff-none. */
    view_at(&v, T + 4);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 1, T + 1, other, ours);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 5u && a.fee == 22 &&
          a.amount == 74978u);
    view_at(&v, T + 4);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 1, T + 1, other, ours);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1);
    CHECK(s.n_sweeps == 2 && s.sweep[1].mask == 5u && s.sweep[1].amount == 74978u);
    /* confirmed at T + 5, buried at T + 7: RETURNED, exactly 74,978; the third output shows where it went */
    view_at(&v, T + 7);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 1, T + 1, other, ours);
    v.sweep_conf[1] = T + 5;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && b == 0 && s.sweep[1].state == GZ_XSW_S_RETURNED &&
          s.sweep[1].height == T + 5 && s.strikes == 0);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_RETURNED && vi.returned == 74978u);
    CHECK(gz_xsw_view_item(&s, &p, &v, 2, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_RETURNED && vi.returned == 74978u);
    CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK && vi.state == (ours ? GZ_XSW_V_ELSEWHERE : GZ_XSW_V_TAKEN) &&
          vi.alert == (ours ? 0 : 1) && vi.height == T + 1 && memcmp(vi.txid, other, 32) == 0);
    /* and nothing more, ever */
    view_at(&v, T + 500);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 1, T + 1, other, ours);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && d == 0 && ALERTS == 1);
}

static void test_spent_by_our_other_sweep(void)
{
    spent_one(1);
}

static void test_spent_by_foreign(void)
{
    spent_one(0);
}

/* The member restored an older backup: the record knows nothing of a sweep another copy of the wallet
 * already made of A, long buried. The engine never puts A in a sweep: the first batch is the other two. */
static void test_restored_backup(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    uint8_t other[32];
    memset(other, 0x0e, 32);
    three(&s, &p, &v, C + W + 400);
    init_dest(&s);
    gz_xsw_add_item(&s, &TL3);
    gz_xsw_add_item(&s, &S13);
    gz_xsw_add_item(&s, &S23);
    spent(&v, 1, C + W, other, 1);
    ALERTS = 0;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_ALERT && a.cls == GZ_XSW_C_OURS_ELSEWHERE &&
          a.serious == 0 && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 5u && a.amount == 74978u);
}

/* All three spent by someone else: three alerts, every sweep dead, nothing built again, no error. */
static void test_all_spent(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_vitem_t vi;
    uint8_t other[32];
    uint32_t t, builds = 0;
    int b, se, d;
    memset(other, 0xf1, 32);
    three(&s, &p, &v, C + W - 1);
    init_dest(&s);
    gz_xsw_add_item(&s, &TL3);
    gz_xsw_add_item(&s, &S13);
    gz_xsw_add_item(&s, &S23);
    ALERTS = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
    for (t = C + W; t < C + W + 600; t++) {
        view_at(&v, t);
        v.conf[0] = C;
        v.conf[1] = C - 10;
        v.conf[2] = C - 10;
        spent(&v, 0, C + W, other, 0);
        spent(&v, 1, C + W, other, 0);
        spent(&v, 2, C + W, other, 0);
        if (!run_tip(&s, &p, &v, &b, &se, &d)) break;
        builds += (uint32_t)b;
    }
    CHECK(t == C + W + 600 && builds == 0 && ALERTS == 3 && s.sweep[0].state == GZ_XSW_S_DEAD && s.alerted == 7u);
    for (t = 0; t < 3; t++)
        CHECK(gz_xsw_view_item(&s, &p, &v, t, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_TAKEN && vi.alert == 1);
}

/* A restart between the death and the rebuild, and again after the alert: the record carries the dead
 * sweep, the backoff and the alert; the rebuilt sweep is the other two, exactly; no alert twice. */
static void test_restart_middle(void)
{
    gz_xsw_t s, r;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    uint8_t other[32], rec[GZ_XSW_REC_MAX];
    size_t len = 0;
    uint32_t T = C + W - 1;
    int b, se, d;
    memset(other, 0xf2, 32);
    three(&s, &p, &v, T);
    init_dest(&s);
    gz_xsw_add_item(&s, &TL3);
    gz_xsw_add_item(&s, &S13);
    gz_xsw_add_item(&s, &S23);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
    view_at(&v, T + 3);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 2, T + 1, other, 0);
    /* the death saved, then the process stops before the alert */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_DEAD);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK);
    three(&r, &p, &v, T + 3);
    spent(&v, 2, T + 1, other, 0);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.strikes == 1 && r.strike_tip == T + 3 &&
          r.dest_state == GZ_XSW_DEST_SAVED && r.sweep[0].state == GZ_XSW_S_DEAD);   /* Kills xsw-record-strikes. */
    /* the alert comes first after the restart; saved, then the process stops again */
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_ALERT && a.item == 2);
    CHECK(gz_xsw_saved(&r, &a) == GZ_XSW_OK && gz_xsw_encode(&r, 0, rec, sizeof rec, &len) == GZ_XSW_OK);
    three(&s, &p, &v, T + 3);
    spent(&v, 2, T + 1, other, 0);
    CHECK(gz_xsw_decode(&s, rec, len) == GZ_XSW_OK && s.alerted == 4u);
    /* still inside the backoff: nothing at T + 3; at T + 4 the other two: 214 + 335 + 303 = 852, fee 22,
     * 80,000 - 22 = 79,978 */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    view_at(&v, T + 4);
    v.conf[0] = C;
    v.conf[1] = C - 10;
    v.conf[2] = C - 10;
    spent(&v, 2, T + 1, other, 0);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 3u && a.fee == 22 &&
          a.amount == 79978u && a.sweep == 1);
}

/* No give-up (the old engine stopped for good after 16 dead sweeps, after a restart too): the batch dies 24
 * times in a row (each time A's conflicting spend is buried and then reorganised away again), the dead slots
 * are reused, the backoff grows 1, 2, 4, ... 128 and then stays at 144; a restart in the middle keeps the
 * count; the 25th sweep confirms and returns exactly. */
static void test_never_gives_up(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), s1 = item(GZ_XSW_SECOND_SUCCESS, 2, 20000, SS_W);
    uint8_t other[32], rec[GZ_XSW_REC_MAX];
    size_t len = 0;
    uint32_t t = C + W - 1, round, live = 0;
    int b, se, d;
    memset(other, 0xf3, 32);
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    gz_xsw_add_item(&s, &s1);
    CHECK(gz_xsw_backoff(0) == 0 && gz_xsw_backoff(1) == 1 && gz_xsw_backoff(8) == 128 && gz_xsw_backoff(9) == 144 &&
          gz_xsw_backoff(255) == 144);   /* Kills xsw-backoff-unbounded. */
    for (round = 0; round < 24; round++) {
        uint32_t k;
        /* built at t */
        view_at(&v, t);
        v.conf[0] = C;
        v.conf[1] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
        if (b != 1) break;
        /* A spent elsewhere at t + 1, buried at t + 3: dead */
        view_at(&v, t + 3);
        v.conf[0] = C;
        v.conf[1] = C;
        spent(&v, 1, t + 1, other, 0);
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && b == 0);
        CHECK(s.strikes == round + 1u && s.n_sweeps <= GZ_XSW_MAX_SWEEPS);
        /* that spend reorganised away: A is the member's again; the next sweep waits for its backoff */
        t = t + 3 + gz_xsw_backoff(s.strikes);
        view_at(&v, t - 1);
        v.conf[0] = C;
        v.conf[1] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0);   /* one block early: nothing */
        if (round == 12) {
            /* a restart with the record of 16 slots */
            gz_xsw_t r;
            CHECK(gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK);
            gz_xsw_init(&r);
            gz_xsw_add_item(&r, &tl);
            gz_xsw_add_item(&r, &s1);
            CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.strikes == 13);
            s = r;
        }
        for (k = 0, live = 0; k < s.n_sweeps; k++) live += s.sweep[k].state != GZ_XSW_S_DEAD;
        CHECK(live == 0);
    }
    CHECK(round == 24 && s.n_sweeps == GZ_XSW_MAX_SWEEPS && s.strikes == 24);
    view_at(&v, t);
    v.conf[0] = C;
    v.conf[1] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 3u && a.fee == 21u + 1u &&
          a.amount == 80000u - 22u);   /* a dead slot reused. Kills xsw-no-slot-reuse. */
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && se == 1);
    {
        uint32_t k, at = GZ_XSW_MAX_SWEEPS;
        for (k = 0; k < s.n_sweeps; k++)
            if (s.sweep[k].state == GZ_XSW_S_SAVED) at = k;
        CHECK(at < GZ_XSW_MAX_SWEEPS);
        view_at(&v, t + 3);
        v.conf[0] = C;
        v.conf[1] = C;
        if (at < GZ_XSW_MAX_SWEEPS) v.sweep_conf[at] = t + 1;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && at < GZ_XSW_MAX_SWEEPS &&
              s.sweep[at].state == GZ_XSW_S_RETURNED && s.sweep[at].amount == 79978u && s.strikes == 0);
    }
}

/* M3: a batch whose fee would pass the cap is split; never a stall. At the ceiling (50 sat/vB) with the cap
 * at 10,000: to_local alone 6,900; with A 213 vB = 10,650 (over); so to_local, then A (130 vB, 6,500),
 * then B (6,500), three sweeps at the same tip. An item alone over the cap waits, ASKED, and holds back
 * nobody. Since fix round 3 a first version too pays at most a quarter of what it sweeps (D-sweeps3-1), so the
 * two second stages hold 26,000 sat here: the fixture's 20,000 and 15,000 would pay 6,500 each, more than a
 * quarter, and are listed UNECONOMIC at this rate (first checks below). */
static void test_split_at_cap(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    int b, se, d;
    three(&s, &p, &v, C + W - 1);
    init_dest(&s);
    gz_xsw_add_item(&s, &TL3);
    gz_xsw_add_item(&s, &S13);
    gz_xsw_add_item(&s, &S23);
    v.estimate = 50000;
    CHECK(p.cap == 10000);
    /* the fixture's own second stages (20,000 and 15,000) at this rate: 6,500 is more than a quarter of each */
    CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC);
    CHECK(gz_xsw_view_item(&s, &p, &v, 2, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_UNECONOMIC);
    s.item[1].value = 26000;
    s.item[2].value = 26000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 1u && a.fee == 6900);   /* Kills xsw-split-none. */
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 3 && se == 3);
    CHECK(s.n_sweeps == 3 && s.sweep[0].mask == 1u && s.sweep[1].mask == 2u && s.sweep[2].mask == 4u);
    CHECK(s.sweep[0].amount == 53100u && s.sweep[1].fee == 6500 && s.sweep[1].amount == 19500u &&
          s.sweep[2].amount == 19500u);
    /* the cap at 6,600: to_local alone (6,900) is over it and asked; A and B are swept */
    three(&s, &p, &v, C + W - 1);
    init_dest(&s);
    gz_xsw_add_item(&s, &TL3);
    gz_xsw_add_item(&s, &S13);
    gz_xsw_add_item(&s, &S23);
    v.estimate = 50000;
    p.cap = 6600;
    s.item[1].value = 26000;
    s.item[2].value = 26000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 2 && s.sweep[0].mask == 2u && s.sweep[1].mask == 4u);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_ASKED);
}

/* M4: re-fee by replacement of the member's own sweep. Built at T at 0.1 sat/vB (fee 14); the estimate
 * rises to 5 sat/vB at T + 1: nothing before T + 6; at T + 6 the second version at 5,000 sat/kvB (fee 690,
 * 59,310), same inputs, same destination, saved before it is sent. A day unconfirmed at a steady estimate
 * builds nothing (the clock alone never raises a fee). Then
 * the FIRST version confirms: recognised, RETURNED with its own amount, 59,986. */
static void test_refee(void)
{
    gz_xsw_t s, r;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t first[32], second[32], rec[GZ_XSW_REC_MAX];
    size_t len = 0;
    uint32_t T = C + W - 1, n;
    int b, se, d;
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 14);
    memcpy(first, s.sweep[0].txid, 32);
    view_at(&v, T + 5);
    v.conf[0] = C;
    v.estimate = 5000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);   /* Kills xsw-refee-no-wait. */
    view_at(&v, T + 6);
    v.conf[0] = C;
    v.estimate = 5000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.sweep == 0 && a.mask == 1u &&
          a.rate == 5000 && a.fee == 690 && a.amount == 59310u);   /* Kills xsw-refee-never. */
    memset(second, 0x22, 32);
    CHECK(gz_xsw_built(&s, &a, second, 8) == GZ_XSW_STATE);   /* the one destination only */
    CHECK(gz_xsw_built(&s, &a, second, 7) == GZ_XSW_OK);
    /* saved before any send: the record carries both versions */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && a.sweep == 0);
    CHECK(gz_xsw_encode(&s, 1, rec, sizeof rec, &len) == GZ_XSW_OK);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.sweep[0].n_old == 1 && memcmp(s.sweep[0].txid, second, 32) == 0 &&
          memcmp(s.sweep[0].old[0].txid, first, 32) == 0 && s.sweep[0].fee == 690);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND && a.amount == 59310u);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    gz_xsw_init(&r);
    gz_xsw_add_item(&r, &tl);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.sweep[0].n_old == 1 && r.sweep[0].fee == 690 &&
          r.sweep[0].old[0].fee == 14);
    /* the first version confirms at T + 7 (its input spent by it); buried at T + 9: RETURNED with ITS figures.
     * Kills xsw-old-version-foreign. */
    view_at(&v, T + 9);
    v.conf[0] = C;
    v.spent_h[0] = T + 7;
    memcpy(v.spender[0], first, 32);
    ALERTS = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && b == 0 && se == 0 && ALERTS == 0);
    CHECK(s.sweep[0].state == GZ_XSW_S_RETURNED && s.sweep[0].amount == 59986u && s.sweep[0].height == T + 7 &&
          memcmp(s.sweep[0].txid, first, 32) == 0 && memcmp(s.sweep[0].old[0].txid, second, 32) == 0);
    /* THE CLOCK ALONE NEVER RAISES THE FEE (D-sweeps2-4; the audit's 14 to 6,900 sat in a week): a week
     * unconfirmed at a steady estimate: the one version is sent at every tip, no other is built, the fee stays
     * 14. Kills xsw-refee-clock. */
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
    for (n = T + 1; n <= T + 7u * 144u; n++) {
        view_at(&v, n);
        v.conf[0] = C;
        if (!(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1)) break;
    }
    CHECK(n == T + 7u * 144u + 1u && s.sweep[0].n_old == 0 && s.sweep[0].fee == 14 && s.sweep[0].rate == 100);
    /* ONLY A RISEN ESTIMATE: the estimate must have risen past the version's rate by the incremental relay fee
     * (1,000) or a quarter of the rate, whichever is more: 1,099 is not enough at rate 100, 1,100 is; the new
     * rate is the estimate itself, never more: fee 152 = 14 + the increment on 138 vB. Kills
     * xsw-refee-estimate-rose. */
    view_at(&v, n);
    v.conf[0] = C;
    v.estimate = 1099;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);
    v.tip = n + 1u;
    v.estimate = 1100;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.rate == 1100 && a.fee == 152);
    /* the quarter: built at 8,000 sat/kvB (1,104); 9,999 is not a quarter more, 10,000 is (1,380). Kills
     * xsw-refee-step-quarter. */
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    v.estimate = 8000;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 1104);
    view_at(&v, T + 6);
    v.conf[0] = C;
    v.estimate = 9999;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);
    v.tip = T + 7;
    v.estimate = 10000;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.rate == 10000 && a.fee == 1380);
    /* BY WHAT THE COIN IS WORTH: a re-fee never takes more than a quarter of the swept value. 2,000 sat swept
     * at fee 14: an estimate of 3,700 would cost 511, over 500: no new version, the one in flight stays; 3,600
     * costs 497: built. Kills xsw-refee-value. */
    {
        gz_xsw_item_t small = item(GZ_XSW_TO_LOCAL, 1, 2000, TL_W);
        params(&p);
        init_dest(&s);
        gz_xsw_add_item(&s, &small);
        view_at(&v, T);
        v.conf[0] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 14);
        view_at(&v, T + 6);
        v.conf[0] = C;
        v.estimate = 3700;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && s.sweep[0].n_old == 0);
        v.tip = T + 7;
        v.estimate = 3600;
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
        CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.rate == 3600 && a.fee == 497 &&
              a.amount == 1503u);
    }
    /* the versions are bounded, and the rate stops at the ceiling: a storm of estimates gives 7 replacements
     * at most, the last at 50,000 sat/kvB (6,900), never above */
    {
        uint32_t bumps = 0;
        gz_xsw_item_t big = item(GZ_XSW_TO_LOCAL, 1, 100000000u, TL_W);   /* 1 BTC: room for every version's fee */
        init_dest(&s);
        gz_xsw_add_item(&s, &big);
        view_at(&v, T);
        v.conf[0] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
        for (n = T + 6; n < T + 6 * 40; n += 6) {
            view_at(&v, n);
            v.conf[0] = C;
            v.estimate = 900000;
            CHECK(run_tip(&s, &p, &v, &b, &se, &d));
            bumps += (uint32_t)b;
        }
        CHECK(bumps == 1 && s.sweep[0].rate == 50000 && s.sweep[0].fee == 6900);
        /* a caller's ceiling and cap far above change nothing: 6,900 sat is the last version the limits compiled
         * in allow for one output (7,000 sat), however the estimate doubles (fix round 3) */
        p.ceiling_rate = GZ_XSW_RATE_MAX;
        p.cap = 1000000000u;
        for (; n < T + 6 * 80; n += 6) {
            view_at(&v, n);
            v.conf[0] = C;
            v.estimate = 2u * s.sweep[0].rate;
            CHECK(run_tip(&s, &p, &v, &b, &se, &d));
            bumps += (uint32_t)b;
        }
        CHECK(bumps == 1 && s.sweep[0].rate == 50000 && s.sweep[0].fee == 6900 && s.sweep[0].n_old == 1);
        /* the versions are bounded: an estimate that keeps rising by the least step that counts (a quarter of
         * the rate, at least the increment) would give 11 versions below the ceiling; 7 replacements are made */
        params(&p);
        bumps = 0;
        init_dest(&s);
        gz_xsw_add_item(&s, &big);
        view_at(&v, T);
        v.conf[0] = C;
        CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].rate == 100);
        for (n = T + 6; n < T + 6 * 40; n += 6) {
            view_at(&v, n);
            v.conf[0] = C;
            v.estimate = s.sweep[0].rate + s.sweep[0].rate / 4u + 1000u;
            CHECK(run_tip(&s, &p, &v, &b, &se, &d));
            bumps += (uint32_t)b;
        }
        CHECK(bumps == GZ_XSW_MAX_VERSIONS - 1u && s.sweep[0].n_old == GZ_XSW_MAX_VERSIONS - 1u);   /* Kills xsw-versions-unbounded. */
        CHECK(s.sweep[0].rate < 50000 && s.sweep[0].fee < GZ_XSW_FEE_INPUT_MAX);
    }
    /* BIP 125 rule 4, where the rounding bites: an increment of 1,001 sat/kvB costs 139 on 138 vB; built at
     * 100 (14), an estimate of 1,101 gives 152, one short of 14 + 139: no version the nodes would refuse; 1,109
     * gives 154: built. Kills xsw-refee-bip125. */
    params(&p);
    p.incr_rate = 1001;
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 14);
    view_at(&v, T + 6);
    v.conf[0] = C;
    v.estimate = 1101;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && s.sweep[0].n_old == 0);
    v.tip = T + 7;
    v.estimate = 1109;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUMP && a.rate == 1109 && a.fee == 154);
    /* never a version at the same rate: with no incremental relay fee and a rate too small to have a quarter
     * (3 sat/kvB, fee 1), a steady estimate asks for nothing. Kills xsw-refee-only-higher. */
    params(&p);
    p.incr_rate = 0;
    p.floor_rate = 1;
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    v.estimate = 3;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1 && s.sweep[0].fee == 1);
    view_at(&v, T + 6);
    v.conf[0] = C;
    v.estimate = 3;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && s.sweep[0].n_old == 0);
    /* over the cap: no replacement (the version in flight stays) */
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
    p.cap = 600;
    view_at(&v, T + 6);
    v.conf[0] = C;
    v.estimate = 5000;   /* fee 690 > 600 */
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1);   /* Kills xsw-refee-cap. */
}

/* ONE CHAIN SOURCE (D-sweeps2-5; local-api.md 20.3: "no source's word is ever believed alone"): a view the
 * sources do not agree on (agreed 0) makes nothing final and spends no fee. The saved sweep is sent on (the
 * fund-protecting direction); a "confirmed", a "spent" or a "gone" that one source says records nothing, alerts
 * nothing and is not shown as a loss; no sweep is built and none re-feed. The agreed view then does each. */
static void test_one_source(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint8_t foreign[32], txid[32];
    uint32_t T = C + W - 1;
    int b, se, d;
    memset(foreign, 0xee, 32);
    /* nothing is built on one source's word of the parent */
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    v.agreed = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 0 && s.n_sweeps == 0);   /* Kills xsw-one-source-final. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.one_source == 1);
    v.agreed = 1;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.one_source == 0);
    /* a candidate built on the agreed view is still saved when the next view is one source's (the state stays whole) */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0x31, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK);
    v.agreed = 0;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE && gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SEND);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* one source says the sweep is confirmed and buried: not RETURNED, and it is sent on. Kills
     * xsw-one-source-sends-on. */
    view_at(&v, T + 10);
    v.conf[0] = C;
    v.sweep_conf[0] = T + 1;
    v.agreed = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && se == 1 && s.sweep[0].state == GZ_XSW_S_SAVED);
    /* one source says the estimate rose: no new version */
    view_at(&v, T + 11);
    v.conf[0] = C;
    v.estimate = 5000;
    v.agreed = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 0 && se == 1 && s.sweep[0].n_old == 0);
    /* one source says a stranger's transaction spent the output, buried: not dead, no alert, and the screen
     * does not say TAKEN: it shows the sweep in flight, marked as one source's view. Kills xsw-one-source-view. */
    view_at(&v, T + 12);
    v.conf[0] = C;
    v.spent_h[0] = T + 2;
    memcpy(v.spender[0], foreign, 32);
    v.agreed = 0;
    ALERTS = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && b == 0 && se == 1 && ALERTS == 0 &&
          s.sweep[0].state == GZ_XSW_S_SAVED && s.alerted == 0);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.alert == 0 &&
          vi.one_source == 1 && memcmp(vi.txid, txid, 32) == 0);
    /* one source says the parent is gone: no alert, not shown as gone */
    view_at(&v, T + 13);
    v.conf[0] = C;
    v.gone[0] = 1;
    v.agreed = 0;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 0 && ALERTS == 0 && s.sweep[0].state == GZ_XSW_S_SAVED);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.alert == 0);
    /* the sources agree on the stranger's spend: dead, alerted, shown */
    view_at(&v, T + 14);
    v.conf[0] = C;
    v.spent_h[0] = T + 2;
    memcpy(v.spender[0], foreign, 32);
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && ALERTS == 1 && LAST_ALERT.cls == GZ_XSW_C_TAKEN &&
          s.sweep[0].state == GZ_XSW_S_DEAD);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_TAKEN && vi.alert == 1 &&
          vi.one_source == 0);
    /* a loss already alerted stays shown when the next view is one source's (it does not turn back into "due").
     * Kills xsw-one-source-alerted-shown. */
    v.agreed = 0;
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_TAKEN && vi.alert == 1 &&
          vi.one_source == 1);
    /* and on the sweep's own burial: RETURNED */
    params(&p);
    init_dest(&s);
    gz_xsw_add_item(&s, &tl);
    view_at(&v, T);
    v.conf[0] = C;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && b == 1);
    view_at(&v, T + 10);
    v.conf[0] = C;
    v.sweep_conf[0] = T + 1;
    CHECK(run_tip(&s, &p, &v, &b, &se, &d) && d == 1 && s.sweep[0].state == GZ_XSW_S_RETURNED);
    CHECK(gz_xsw_one_source_text() != NULL && strlen(gz_xsw_one_source_text()) > 20);
}

/* A host that stalls: the member's commitment kept out of blocks for 2,000 tips (a host congesting the
 * mempool, or simply gone), then the sweep itself kept unconfirmed for 100 tips. The sweep needs nothing
 * from the host: nothing is built while the parent is unconfirmed and the screen gives no date; once due it
 * is built once, offered once a tip with the same txid, never built a second time beside itself, and never
 * counted returned before B confirmations. */
static void test_stall(void)
{
    gz_xsw_t s;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_vitem_t vi;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    uint32_t t, builds = 0, sends = 0, dones = 0;
    int b, se, d;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    for (t = C; t < C + 2000; t++) {
        view_at(&v, t);
        if (!run_tip(&s, &p, &v, &b, &se, &d)) break;
        builds += (uint32_t)b;
        sends += (uint32_t)se;
    }
    CHECK(t == C + 2000 && builds == 0 && sends == 0 && s.n_sweeps == 0);   /* Kills xsw-send-early. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_WAITING && vi.back_at == 0);
    /* confirmed at C + 2000; due at C + 2000 + 143; the sweep then sits unconfirmed for 100 tips */
    for (t = C + 2000; t < C + 2000 + W - 1 + 100; t++) {
        view_at(&v, t);
        v.conf[0] = C + 2000;
        if (!run_tip(&s, &p, &v, &b, &se, &d)) break;
        builds += (uint32_t)b;
        sends += (uint32_t)se;
        dones += (uint32_t)d;
    }
    CHECK(t == C + 2000 + W - 1 + 100);
    CHECK(builds == 1 && s.n_sweeps == 1 && dones == 0 && s.sweep[0].state == GZ_XSW_S_SAVED);   /* Kills xsw-built-overlap. */
    CHECK(sends == 100);   /* once a tip, from the due tip on. Kills xsw-send-every-call. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_SENT && vi.returned == 59986);
}

static void test_corrupt(void)
{
    gz_xsw_t s, r;
    gz_xsw_params_t p;
    gz_xsw_view_t v;
    gz_xsw_action_t a;
    gz_xsw_item_t tl = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W), other = item(GZ_XSW_TO_LOCAL, 9, 60000, TL_W);
    uint8_t rec[GZ_XSW_REC_MAX], bad[GZ_XSW_REC_MAX], txid[32];
    size_t len = 0;
    params(&p);
    init_dest(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK);
    memset(txid, 0xf0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 7) == GZ_XSW_OK && gz_xsw_encode(&s, 1, rec, sizeof rec, &len) == GZ_XSW_OK);
    /* a record of another channel's output */
    init_dest(&r);
    CHECK(gz_xsw_add_item(&r, &other) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_CORRUPT && r.n_sweeps == 0);
    init_dest(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK);
    /* a fee and amount that do not add up to the output's value. Kills xsw-record-sum-ignored. */
    memcpy(bad, rec, len);
    bad[16 + 33 + 36 + 8 + 7] ^= 1;   /* the amount's last byte */
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    /* a trailing byte (Kills xsw-record-trailing), a short record, an unknown version, a bad state */
    memcpy(bad, rec, len);
    bad[len] = 0;
    CHECK(gz_xsw_decode(&r, bad, len + 1) == GZ_XSW_CORRUPT);
    CHECK(gz_xsw_decode(&r, rec, len - 1) == GZ_XSW_CORRUPT);
    memcpy(bad, rec, len);
    bad[0] = 2;
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    memcpy(bad, rec, len);
    bad[len - 6] = 4;   /* the state: 4 is none */
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    /* a sweep in a record without a destination. Kills xsw-record-dest-first. */
    memcpy(bad, rec, len);
    bad[1] = 0;
    memset(bad + 2, 0, 4);
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    /* an alert for an item the channel does not have */
    memcpy(bad, rec, len);
    bad[14] = 2;
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    /* one output in two live sweeps. Kills xsw-record-overlap. */
    {
        uint8_t two[GZ_XSW_REC_MAX];
        size_t one = len - 16;
        memcpy(two, rec, 16);
        two[15] = 2;
        memcpy(two + 16, rec + 16, one);
        memcpy(two + 16 + one, rec + 16, one);
        CHECK(gz_xsw_decode(&r, two, 16 + 2 * one) == GZ_XSW_CORRUPT);
    }
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.n_sweeps == 1);
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    if (!hostile) {
        RUN_COUNTED(test_to_local);
        RUN_COUNTED(test_burial_and_batch);
        RUN_COUNTED(test_fee_rules);
        RUN_COUNTED(test_dust);
        RUN_COUNTED(test_restart);
        RUN_COUNTED(test_release);
        RUN_COUNTED(test_arguments);
        RUN_COUNTED(test_split_at_cap);
        RUN_COUNTED(test_refee);
        RUN_COUNTED(test_compiled_limits);
    }
    RUN_COUNTED(test_one_source);
    RUN_COUNTED(test_reorg);
    RUN_COUNTED(test_dead);
    RUN_COUNTED(test_spent_by_our_other_sweep);
    RUN_COUNTED(test_spent_by_foreign);
    RUN_COUNTED(test_restored_backup);
    RUN_COUNTED(test_all_spent);
    RUN_COUNTED(test_restart_middle);
    RUN_COUNTED(test_never_gives_up);
    RUN_COUNTED(test_stall);
    RUN_COUNTED(test_refused);
    RUN_COUNTED(test_refused_send_alone);
    RUN_COUNTED(test_refused_send_confirms);
    RUN_COUNTED(test_beside_other_exits);
    RUN_COUNTED(test_returned_recheck);
    RUN_COUNTED(test_dead_confirms);
    RUN_COUNTED(test_corrupt);
    return check_done();
}
