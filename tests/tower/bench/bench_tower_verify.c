/* The cost of the rung verifier (tower piece T-1; gazpacho/tower_verify.h),
 * per class, on this machine: each call timed on its own, so the worst case
 * is seen, with the machine's steal time and the container's throttling over
 * the run. Benchmark code only: built with -DGZ_TOWER_BENCH=ON, never
 * registered with CTest (tests/tower/bench/run.sh runs it).
 *
 * The rungs are the fuzz target's seeds (tests/tower/fuzz_tower_verify_seeds.h:
 * the first honest rung of each class, real signatures). Per class:
 *   valid        the honest rung: every stage, the signature, the ids
 *   decoy        the same with one signature byte changed: every stage, the
 *                signature fails (what a stranger's well-formed decoy costs)
 *   outpoint     the same named against another outpoint: refused in stage 1
 *   garbage      the rung's bytes reversed: refused in stage 1
 * Asserted on every call: the verdict, and the work (hash calls, bytes
 * hashed, curve operations) equal to the class's constant and inside the
 * header's bounds. Exits 1 if any differs.
 *
 * usage: bench_tower_verify [--calls N] (20,000 per row) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench_common.h"
#include "gazpacho/tower_verify.h"
#include "../fuzz_tower_verify_seeds.h"

static secp256k1_context *ctx;
static int CALLS = 20000;
static int FAILED;

typedef struct row {
    const char *name;
    gz_twv_input in;
    gz_twv_verdict want;
    gz_twv_work work;   /* the first call's, every later call must equal it */
} row;

static void run_row(const char *cls, row *r, double *t)
{
    bn_cpu a, b;
    bn_stats s;
    int i;
    double p999;
    gz_twv_work w;
    bn_cpu_read(&a);
    for (i = 0; i < CALLS; i++) {
        double t0 = bn_now();
        gz_twv_verdict v = gz_twv_verify(ctx, &r->in, NULL, &w);
        t[i] = (bn_now() - t0) * 1e6;
        if (v != r->want || (i && memcmp(&w, &r->work, sizeof w) != 0) || w.hash_calls > GZ_TWV_MAX_HASH_CALLS ||
            w.hashed > GZ_TWV_MAX_HASHED || w.ec > GZ_TWV_MAX_EC) {
            printf("FAIL %s %s: %s, work %u/%u/%u\n", cls, r->name, gz_twv_verdict_name(v), w.hash_calls, w.hashed, w.ec);
            FAILED = 1;
            return;
        }
        if (!i) r->work = w;
    }
    bn_cpu_read(&b);
    s = bn_stats_of(t, CALLS);
    p999 = t[(CALLS * 999 + 999) / 1000 - 1];
    printf("| %-12s | %-8s | %-17s | %8.2f | %8.2f | %8.2f | %8.2f | %2u / %4u / %u | %5.1f%% | %7.1f |\n", cls, r->name,
           gz_twv_verdict_name(r->want), s.median, s.p95, p999, s.max, r->work.hash_calls, r->work.hashed,
           r->work.ec, bn_steal_pct(&a, &b), (double)(b.throttled_us - a.throttled_us) / 1000.0);
}

int main(int argc, char **argv)
{
    static const char *const NAMES[4] = {"pen_to_local", "pen_payment", "pen_second", "claim"};
    double *t;
    size_t c;
    if (argc == 3 && strcmp(argv[1], "--calls") == 0) CALLS = atoi(argv[2]);
    if (CALLS < 100) return 2;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    t = malloc(sizeof *t * (size_t)CALLS);
    if (!ctx || !t) return 2;
    printf("Each call timed alone, %d calls a row, microseconds; work = hash calls / bytes hashed / curve "
           "operations; steal over the row (machine-wide); throttled = the container's CPU throttling over the "
           "row, ms.\n\n",
           CALLS);
    printf("| class        | row      | verdict           |   median |      p95 |    p99.9 |      max | work          "
           "|  steal | throttled |\n");
    printf("|---|---|---|---|---|---|---|---|---|---|\n");
    for (c = 0; c < TWV_N_SEEDS; c++) {
        const twv_seed *sd = &TWV_SEEDS[c];
        static uint8_t decoy[400], rev[400];
        row r[4];
        size_t i, k;
        memset(r, 0, sizeof r);
        for (k = 0; k < 4; k++) {
            r[k].in.rung = sd->raw;
            r[k].in.rung_len = sd->len;
            r[k].in.cls = sd->cls;
            memcpy(r[k].in.prev_txid, sd->txid, 32);
            r[k].in.prev_vout = sd->vout;
            r[k].in.prev_amount = sd->amount;
            r[k].in.prev_spk = sd->spk;
            r[k].in.prev_spk_len = 34;
            r[k].in.height = 500;
        }
        r[0].name = "valid";
        r[0].want = GZ_TWV_VALID;
        memcpy(decoy, sd->raw, sd->len);
        decoy[6 + 1 + 41 + 1 + 43 + 1 + 1 + 10] ^= 1;   /* a byte of the signature: after the counts, input, output, items */
        r[1].name = "decoy";
        r[1].in.rung = decoy;
        r[1].want = GZ_TWV_R_SIGNATURE;
        r[2].name = "outpoint";
        r[2].in.prev_vout ^= 1;
        r[2].want = GZ_TWV_R_OUTPOINT;
        for (i = 0; i < sd->len; i++) rev[i] = sd->raw[sd->len - 1 - i];
        r[3].name = "garbage";
        r[3].in.rung = rev;
        r[3].want = gz_twv_verify(ctx, &r[3].in, NULL, NULL);   /* whichever stage-1 refusal the bytes meet */
        if (r[3].want < GZ_TWV_R_SIZE || r[3].want > GZ_TWV_R_WITNESS) FAILED = 1;
        for (k = 0; k < 4; k++) run_row(NAMES[sd->cls], &r[k], t);
    }
    free(t);
    secp256k1_context_destroy(ctx);
    printf("\n%s\n", FAILED ? "RESULT: FAIL" : "RESULT: PASS (every verdict and every call's work as its class's)");
    return FAILED;
}
