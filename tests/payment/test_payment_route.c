/* I-1's routing check (CLAIM-SAFETY.md 9.6 and 9.7 piece I-1, revcsa RC3-L2;
 * payment.md's change of 2026-12-21): with the host going first (CE-1), the
 * host's route hint carries D, so a payer's whole route locks longer. Does a
 * payer at its implementation's default route cap still reach a member
 * through at least 3 hops before the host, at D = 144 and at D = 288?
 *
 * The time lock a payer spends on a route is the sum of every hop's delta:
 * k intermediate hops of delta `delta` each, the host's route hint, and the
 * invoice's final delta c. So the hops left are
 *     floor((cap - hint - c) / delta).
 * Computed twice:
 *   - with this code's own formulas at the signet constants it builds with
 *     (gz_pay_invoice_c, gz_pay_fwd_delta_min: what invoices carry today);
 *   - at CLAIM-SAFETY 9.6's real-factory constants (tree window 46, M = 152,
 *     FINAL_SLACK 6), under (a) PM-2 as on main (c with M) and (b') the
 *     recommended c without M, which needs piece I-2 first (L8 then gates
 *     only the member's own route; D-claim1-8).
 * Payers' caps and deltas are 9.6's, read from each project's main branch on
 * 2026-12-18 (LDK DEFAULT_MAX_TOTAL_CLTV_EXPIRY_DELTA 1,008 and
 * cltv_expiry_delta 72; Eclair max-cltv 2,016 and expiry-delta-blocks 144;
 * LND MaxTotalTimelock 2,016 and DefaultBitcoinTimeLockDelta 80; Core
 * Lightning xpay maxdelay 2,016 and cltv-delta 34). Phoenix pays through its
 * LSP's trampoline, whose budget is not known: not checked (owed with a live
 * routing run). This is arithmetic, not a network run: no LDK, LND, Core
 * Lightning or Eclair node is available here (owed, D-claim1-9).
 * Built on tentative owner decisions (2026-12-07). */
#include "gazpacho/payment.h"
#include "../check.h"

#include <stdio.h>

typedef struct {
    const char *name;
    uint32_t cap, delta;
} payer_t;

static const payer_t PAYERS[] = {
    {"LDK", 1008u, 72u}, {"Eclair", 2016u, 144u}, {"LND", 2016u, 80u}, {"Core Lightning", 2016u, 34u}};
static const uint32_t HOP_DELTAS[] = {144u, 80u, 72u, 34u};   /* Eclair, LND, LDK, Core Lightning defaults */
#define N_PAYERS (sizeof PAYERS / sizeof PAYERS[0])
#define N_DELTAS (sizeof HOP_DELTAS / sizeof HOP_DELTAS[0])

/* Hops of `delta` left under `cap` after the hint and c; -1 when even the
 * last two hops do not fit. */
static int hops(uint32_t cap, uint32_t hint, uint32_t c, uint32_t delta)
{
    if ((uint64_t)hint + c > cap) return -1;
    return (int)((cap - hint - c) / delta);
}

/* The fewest hops any payer has, over every payer and every node delta;
 * prints the table. */
static int table(const char *label, uint32_t D, uint32_t hint, uint32_t c, int want[N_PAYERS][N_DELTAS])
{
    size_t i, j;
    int least = 1 << 30;
    printf("%s, D = %u: hint %u + c %u = %u on the last two hops\n", label, D, hint, c, hint + c);
    for (i = 0; i < N_PAYERS; i++) {
        printf("  %-15s cap %4u: left %4d; hops at", PAYERS[i].name, PAYERS[i].cap, (int)PAYERS[i].cap - (int)(hint + c));
        for (j = 0; j < N_DELTAS; j++) {
            int h = hops(PAYERS[i].cap, hint, c, HOP_DELTAS[j]);
            printf(" %u: %d", HOP_DELTAS[j], h);
            if (want) CHECK(h == want[i][j]);
            if (h < least) least = h;
        }
        printf("\n");
    }
    return least;
}

int main(void)
{
    /* CLAIM-SAFETY 9.6's real-factory constants */
    const uint32_t W = 46u, M = 152u, SLACK = 6u;
    uint32_t D;
    /* the formulas: the hint carries D, nothing else moves */
    CHECK(gz_pay_fwd_delta_min(3, 6, 3, 8, 144) == gz_pay_fwd_delta_min(3, 6, 3, 8, 0));
    CHECK(gz_pay_fwd_delta_min(3, 6, 3, 8, 288) == gz_pay_fwd_delta_min(3, 6, 3, 8, 144) + 144u);
    CHECK(gz_pay_fwd_delta_min(3, 6, 3, 8, 144) == 58u + 144u);   /* PM-7's 58 on signet, plus D; Kills pay-fwd-delta-d */
    CHECK(gz_pay_fwd_delta_min(3, 6, 3, 8, 35) == 0 && gz_pay_fwd_delta_min(3, 6, 3, 8, 1) == 0);   /* refused D; Kills pay-fwd-d-refused */
    CHECK(gz_pay_in_delta_member(5, 6, 3, 8, 0) == gz_pay_in_delta(5, 6, 3, 8) + 144u);
    CHECK(gz_pay_in_delta_member(5, 6, 3, 8, 288) == gz_pay_in_delta(5, 6, 3, 8) + 288u);
    CHECK(gz_pay_in_delta_member(5, 6, 3, 8, 2) == 0);   /* Kills pay-in-d-refused */
    {
        /* critic round of #354 (LT-04): CLAIM-SAFETY 9.6's vectors through the code's own formulas, with the tree
         * window 46 written as 7·6 + 4 (n = 6, or d_max = 2, with A = 6, B = 5), M = 152, D = 144: (b')'s hint 342
         * and final delta c = 52. This code still builds (D-354-8, [DEVIATION]) the hint with M_host (198, the
         * (c') shape) and c with M (204, PM-2 as on main, the (a) shape); I-1's c and I-2 come with #361.
         * Since I-2 (claim safety part 2, payment.md D-claim2-1, [DEVIATION]) gz_pay_invoice_c takes M_host, not M,
         * and builds c = L8a + FINAL_SLACK, neither (b')'s 52 nor (a)'s 204: at 9.6's constants (M_safe + M_lag
         * = 8) L8a = 46 + 8 + 6 = 60 and c = 66; with M_host 0 or 152 the same formula gives 58 and 210 */
        CHECK(gz_pay_fwd_delta_min(2, 6, 5, 152, 144) == 342u);
        CHECK(gz_pay_fwd_delta_min(2, 6, 5, 8, 144) == 198u);
        CHECK(gz_pay_accept_delta(6, 6, 5, 8) == 60u);
        CHECK(gz_pay_invoice_c(6, 6, 5, 8) == 66u);
        CHECK(gz_pay_invoice_c(6, 6, 5, 0) == 58u);
        CHECK(gz_pay_invoice_c(6, 6, 5, 152) == 210u);
    }
    {
        /* 9.6's figures, to the block: (a) 546 and (b') 394 on the last two hops at D = 144 */
        CHECK(W + M + 144u + (W + M + SLACK) == 546u);
        CHECK(W + M + 144u + (W + SLACK) == 394u);
    }
    for (D = 144u; D <= 288u; D += 144u) {
        uint32_t hint_signet = gz_pay_fwd_delta_min(3, 6, 3, 8, D), c_signet = gz_pay_invoice_c(5, 6, 3, 8);   /* M_host 8 */
        /* I-2 as built (fix round 1), the real factory (A 6, B 3, M_host 8;
         * M_spike no longer in c, the release margin A in it): the host's PM-7
         * hint at D_max = 2 and the code's own c
         * for T1-4 (n = 5) and the solo tree (n = d + 1 = 3) */
        uint32_t hint_built = gz_pay_fwd_delta_min(2, 6, 3, 8, D), c_t14 = gz_pay_invoice_c(5, 6, 3, 8),
                 c_solo = gz_pay_invoice_c(3, 6, 3, 8);
        int least_t14, least_solo;
        uint32_t hint = W + M + D, c_a = W + M + SLACK, c_b = W + SLACK;
        int least_signet, least_a, least_b;
        /* the expected hops: LDK through Eclair-default nodes is the binding pair */
        static int a144[N_PAYERS][N_DELTAS] = {{3, 5, 6, 13}, {10, 18, 20, 43}, {10, 18, 20, 43}, {10, 18, 20, 43}};
        static int b144[N_PAYERS][N_DELTAS] = {{4, 7, 8, 18}, {11, 20, 22, 47}, {11, 20, 22, 47}, {11, 20, 22, 47}};
        static int a288[N_PAYERS][N_DELTAS] = {{2, 3, 4, 9}, {9, 16, 18, 39}, {9, 16, 18, 39}, {9, 16, 18, 39}};
        static int b288[N_PAYERS][N_DELTAS] = {{3, 5, 6, 13}, {10, 18, 20, 43}, {10, 18, 20, 43}, {10, 18, 20, 43}};
        CHECK(c_signet == 58u);   /* PM-2 at T1 d = 2 on signet: window + M_host + 2A (as before I-2) */
        CHECK(c_t14 == 58u && c_solo == 46u && hint_built == 52u + D);
        least_signet = table("signet, this code (PM-2 c, PM-7 hint + D)", D, hint_signet, c_signet, NULL);
        least_t14 = table("real factory as built (I-2), T1-4", D, hint_built, c_t14, NULL);
        least_solo = table("real factory as built (I-2), solo tree", D, hint_built, c_solo, NULL);
        /* the last two hops, to the block: 254 and 242 at D = 144, 398 and 386 at D = 288 */
        CHECK(hint_built + c_t14 == (D == 144u ? 254u : 398u));
        CHECK(hint_built + c_solo == (D == 144u ? 242u : 386u));
        CHECK(least_t14 >= 3 && least_solo >= 3);
        least_a = table("real factory (a): PM-2 as on main, c with M", D, hint, c_a, D == 144u ? a144 : a288);
        least_b = table("real factory (b'): c without M (I-2)", D, hint, c_b, D == 144u ? b144 : b288);
        /* the question: at least 3 hops for every payer at every node delta */
        CHECK(least_signet >= 3);
        CHECK(least_b >= 3);
        if (D == 144u) CHECK(least_a >= 3);
        else CHECK(least_a == 2);   /* (a) at D = 288: an LDK payer through Eclair-default nodes has 2 */
        printf("I-1 at D = %u: signet %s; real factory (a) %s; (b') %s (fewest hops %d, %d, %d)\n", D,
               least_signet >= 3 ? "reaches" : "fails", least_a >= 3 ? "reaches" : "fails",
               least_b >= 3 ? "reaches" : "fails", least_signet, least_a, least_b);
    }
    return check_done();
}
