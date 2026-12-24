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
}

/* run one tip's actions as a caller would, with no crash; returns the last BUILD/SEND seen */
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
        if (a.kind == GZ_XSW_A_BUILD) {
            memset(txid, 0xa0 + s->n_sweeps, 32);
            if (gz_xsw_built(s, &a, txid, 7) != GZ_XSW_OK) return 0;
            (*built)++;
        } else if (a.kind == GZ_XSW_A_SAVE || a.kind == GZ_XSW_A_SAVE_DONE) {
            if (a.kind == GZ_XSW_A_SAVE_DONE) (*done)++;
            if (gz_xsw_saved(s, &a) != GZ_XSW_OK) return 0;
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
    gz_xsw_init(&s);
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
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.n_sweeps == 1 && s.sweep[0].dest_index == 7);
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
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK &&
          gz_xsw_add_item(&s, &s2) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    v.conf[1] = C + 1;
    v.conf[2] = C + 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == 1u);
    memset(txid, 0xb0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 1) == GZ_XSW_OK);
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
        CHECK(gz_xsw_built(&s, &bad, txid, 1) == GZ_XSW_STATE);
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
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    v.conf[1] = C + 5;
    /* save point 1, before the save: a crash loses the candidate; the restart builds the same sweep */
    CHECK(gz_xsw_next(&s, &p, &v, &first) == GZ_XSW_OK && first.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xc0, 32);
    CHECK(gz_xsw_built(&s, &first, txid, 3) == GZ_XSW_OK);
    CHECK(gz_xsw_encode(&s, 0, rec, sizeof rec, &len) == GZ_XSW_OK && len == 2);   /* nothing saved yet */
    gz_xsw_init(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK && gz_xsw_add_item(&r, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.n_sweeps == 0);
    CHECK(gz_xsw_next(&r, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD && a.mask == first.mask &&
          a.fee == first.fee && a.amount == first.amount);
    /* save point 2, after the save: the record (written with the candidate) brings it back; sent at once */
    CHECK(gz_xsw_encode(&s, 1, rec, sizeof rec, &len) == GZ_XSW_OK);
    gz_xsw_init(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK && gz_xsw_add_item(&r, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_OK && r.n_sweeps == 1 && r.sweep[0].mask == 1u &&
          r.sweep[0].fee == 14 && r.sweep[0].amount == 59986 && r.sweep[0].dest_index == 3 &&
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
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&s, rec2, len2) == GZ_XSW_OK && s.sweep[0].state == GZ_XSW_S_RETURNED &&
          s.sweep[0].height == C + W + 1);
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    /* the order of the items when added again does not matter: outpoints, not positions, are saved */
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, C + W + 50);
    v.conf[0] = C;
    /* nothing built; the screen says why, and that the coins are safe. Kills xsw-release-builds. */
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_NONE);
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_NOT_ENABLED);
    CHECK(strcmp(gz_xsw_vstate_text(vi.state),
                 "sweeping is not enabled in this release; your coins are waiting and safe: only your key can spend "
                 "them") == 0);
}

static void test_arguments(void)
{
    gz_xsw_t s;
    gz_xsw_item_t it = item(GZ_XSW_TO_LOCAL, 1, 60000, TL_W);
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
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
    CHECK(gz_xsw_built(&s, &a, txid, 0) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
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
    uint8_t txid[32];
    params(&p);
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK && gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    memset(txid, 0xe0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 0) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
          gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    /* another transaction spent the sweep's input (buried): the sweep is DEAD, the output LOST, nothing sent.
     * Kills xsw-conflict-ignored. */
    view_at(&v, C + W);
    v.conf[0] = C;
    v.sweep_conflict[0] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_DEAD);
    CHECK(gz_xsw_saved(&s, &a) == GZ_XSW_OK && s.sweep[0].state == GZ_XSW_S_DEAD && s.sweep[0].height == 0);   /* Kills xsw-dead-height. */
    CHECK(gz_xsw_view_item(&s, &p, &v, 0, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_LOST);
    /* the HTLC transaction replaced (its input spent otherwise, buried): the second stage is LOST, never built.
     * Kills xsw-confirmed-gone. */
    view_at(&v, C + W + 200);
    v.conf[1] = C + 1;
    v.gone[1] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && (a.kind == GZ_XSW_A_NONE || !(a.mask & 2u)));
    CHECK(gz_xsw_view_item(&s, &p, &v, 1, &vi) == GZ_XSW_OK && vi.state == GZ_XSW_V_LOST);
    /* a saved sweep whose parent becomes gone ends DEAD. Kills xsw-gone-ignored. */
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &s1) == GZ_XSW_OK);
    view_at(&v, C + W);
    v.conf[0] = C + 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_BUILD);
    CHECK(gz_xsw_built(&s, &a, txid, 0) == GZ_XSW_OK && gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK &&
          gz_xsw_saved(&s, &a) == GZ_XSW_OK);
    v.gone[0] = 1;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK && a.kind == GZ_XSW_A_SAVE_DONE && a.state == GZ_XSW_S_DEAD);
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
    gz_xsw_init(&s);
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
    gz_xsw_init(&s);
    CHECK(gz_xsw_add_item(&s, &tl) == GZ_XSW_OK);
    view_at(&v, C + W - 1);
    v.conf[0] = C;
    CHECK(gz_xsw_next(&s, &p, &v, &a) == GZ_XSW_OK);
    memset(txid, 0xf0, 32);
    CHECK(gz_xsw_built(&s, &a, txid, 0) == GZ_XSW_OK && gz_xsw_encode(&s, 1, rec, sizeof rec, &len) == GZ_XSW_OK);
    /* a record of another channel's output */
    gz_xsw_init(&r);
    CHECK(gz_xsw_add_item(&r, &other) == GZ_XSW_OK);
    CHECK(gz_xsw_decode(&r, rec, len) == GZ_XSW_CORRUPT && r.n_sweeps == 0);
    gz_xsw_init(&r);
    CHECK(gz_xsw_add_item(&r, &tl) == GZ_XSW_OK);
    /* a fee and amount that do not add up to the output's value. Kills xsw-record-sum-ignored. */
    memcpy(bad, rec, len);
    bad[2 + 33 + 36 + 8 + 7] ^= 1;   /* the amount's last byte */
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
    bad[len - 5] = 4;
    CHECK(gz_xsw_decode(&r, bad, len) == GZ_XSW_CORRUPT);
    /* one output in two live sweeps. Kills xsw-record-overlap. */
    {
        uint8_t two[GZ_XSW_REC_MAX];
        size_t one = len - 2;
        two[0] = 1;
        two[1] = 2;
        memcpy(two + 2, rec + 2, one);
        memcpy(two + 2 + one, rec + 2, one);
        CHECK(gz_xsw_decode(&r, two, 2 + 2 * one) == GZ_XSW_CORRUPT);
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
    }
    RUN_COUNTED(test_reorg);
    RUN_COUNTED(test_dead);
    RUN_COUNTED(test_stall);
    RUN_COUNTED(test_corrupt);
    return check_done();
}
