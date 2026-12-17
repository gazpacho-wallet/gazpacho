/* Resource limits, the deterministic half (docs/full-scope/05-member-cap.md
 * 11.4; docs/TESTING.md, "Resource limits"). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * What a program holds whatever it does (the node's static parts), what one
 * save writes at most, how many payments a member's penalty file holds, and
 * how much memory a tower spends on each blob it stores (measured: blobs are
 * stored through the real tower engine and the heap is read before and
 * after). Each figure is printed, projected to 3, 16, 32 and 64 members and
 * to 1,000 and 10,000 payments per member, and checked against the limits
 * proposed in 05 11.4 ([P], owner to confirm).
 *
 * Three kinds of line:
 *   checked      the limit holds today; a change that passes it fails here;
 *   known over   the code is known not to meet it (each names the fix); the
 *                test asserts it is STILL over, so a fix fails here until the
 *                entry is moved to "checked" (here and in 05 11.4), and no
 *                worse than its ratchet, the value recorded plus about 10 %
 *                (rev300a H1): above it the test fails; raise a ratchet only
 *                in a PR that says why;
 *   projected    for sizes the code cannot run yet (the host holds
 *                GZ_NODE_MAX_CHANNELS = 4 channels; 64-member factories
 *                wait for Slice 2b piece 5), the formula is printed and
 *                checked, and the test says it is a projection.
 *
 * The per-payment rates (revocations a payment, bytes a payment) are not
 * guessed here: the program test resource_pay measures them on the real
 * programs. This test uses only the code's own constants and sizes, and the
 * one rate the channel protocol fixes: a payment is two commitment rounds
 * (the add, then the fulfil), so the host revokes two of its states on each
 * member channel it crosses (spec/channel.md 11.1; resource_pay checks the
 * measured rate against REV_PER_PAYMENT). */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "internal.h"
#include "gazpacho/tower.h"
#include "tw_sg.h"

#include <secp256k1.h>
#include <sodium.h>

static int failures;
#define CHECK(c, ...)                                                   \
    do {                                                                \
        if (!(c)) {                                                     \
            failures++;                                                 \
            printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c);         \
            printf(__VA_ARGS__);                                        \
            printf("\n");                                               \
        }                                                               \
    } while (0)

#define KiB 1024ull
#define MiB (1024ull * 1024ull)
#define GiB (1024ull * 1024ull * 1024ull)

/* the one protocol rate (above) */
#define REV_PER_PAYMENT 2u
/* spec/channel.md 11.2 (the Slice 2 profile, R_rungs 1) and watchtower.md 2.4 */
#define STATE_BLOB_SIZE 11264u
#define BACKUP_BLOB_MIN 1024u
#define TOWER_BLOBS_PER_SESSION 20000u

static const unsigned MEMBERS[] = {3, 16, 32, 64};
static const unsigned PAYMENTS[] = {1000, 10000};

/* ---- the proposed limits (05 11.4) ---- */
#define LM_1 (256ull * MiB)   /* member program, peak resident memory */
#define LM_2 (1ull * GiB)     /* host program at 64 members */
#define LM_3 (1ull * GiB)     /* tower program, resident memory, whatever it stores */
#define LS_1 (256ull * KiB)   /* the records one payment-engine call appends (two channels and the payment record) */
#define LP_1 10000u           /* payments a member channel carries before its penalty file is full */
#define LR_1 (64ull * KiB)    /* tower bytes a member uploads per payment */

/* ---- the ratchets of the known-over limits (rev300a H1): recorded 2026-12-17, plus about 10 % ---- */
#define RATCHET_LP_1 1843u                  /* floor: recorded 2,048 payments */
#define RATCHET_LM_3 9450000000ull          /* recorded 8 GiB (8,589,934,592), the tower's default budget */
#define RATCHET_LM_3_64 1760000000ull       /* recorded 1,596,416,000 (glibc, 11,432 B of heap a state blob) */

static void row(const char *name, const char *what, unsigned long long bound, unsigned long long value,
                const char *result)
{
    printf("| %s | %s | %llu | %llu | %s |\n", name, what, bound, value, result);
}

/* a limit today's code meets */
static void checked(const char *name, const char *what, unsigned long long bound, unsigned long long value)
{
    CHECK(value <= bound, "%s: %s = %llu, over %llu", name, what, value, bound);
    row(name, what, bound, value, value <= bound ? "within" : "OVER");
}

/* a limit the code is known not to meet: assert it is still over, and no
 * worse than its ratchet (a ceiling; a floor where lower is worse) */
static void known_over(const char *name, const char *what, unsigned long long bound, unsigned long long value,
                       unsigned long long ratchet, int lower_is_worse, const char *fix)
{
    int over = lower_is_worse ? value < bound : value > bound;
    int worse = lower_is_worse ? value < ratchet : value > ratchet;
    char res[320];
    CHECK(over, "%s (%s) is now met (%llu against %llu): move it to the checked limits here and in "
                "05-member-cap.md 11.4", name, what, value, bound);
    CHECK(!worse, "%s (%s) is worse than recorded: %llu against the ratchet %llu; find the cause, or raise the "
                  "ratchet in the same PR with the reason", name, what, value, ratchet);
    snprintf(res, sizeof res, "%s (ratchet %llu)", !over ? "NOW MET: move it to checked" :
             worse ? "WORSE THAN RECORDED" : fix, ratchet);
    row(name, what, bound, value, res);
}

/* ---- the tower's default budget, read from the program itself (rev300a H1) ---- */

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *b;
    long n;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    if (b) b[n] = 0;
    fclose(f);
    return b;
}

/* program/tower/main.c's default: "c->terms.storage_budget = <n>ull << <s>;" (0: not found) */
static unsigned long long budget_in_source(const char *path)
{
    char *b = slurp(path), *q;
    unsigned long long n = 0, sh = 0, v = 0;
    if (!b) return 0;
    q = strstr(b, "c->terms.storage_budget = ");
    if (q && sscanf(q, "c->terms.storage_budget = %llu ull << %llu;", &n, &sh) == 2 && sh < 63) v = n << sh;
    else if (q && sscanf(q, "c->terms.storage_budget = %llu;", &n) == 1) v = n;
    free(b);
    return v;
}

/* a deploy example's "storage_budget=<n>" line (0: not found) */
static unsigned long long budget_in_config(const char *path)
{
    char *b = slurp(path), *q;
    unsigned long long v = 0;
    if (!b) return 0;
    q = strstr(b, "\nstorage_budget=");
    if (q && sscanf(q + 1, "storage_budget=%llu", &v) != 1) v = 0;
    free(b);
    return v;
}

/* ---- the node: what each program holds whatever it does ---- */

static unsigned long long program_static(void)
{
    return (unsigned long long)gz_node_size() + gz_node_sign_size() + gz_node_exit_size() + gz_node_close_size();
}

static void test_node_sizes(void)
{
    unsigned long long st = program_static();
    unsigned long long chan = sizeof(chp_chan_t);
    printf("\n## The node's static parts (bytes)\n\n");
    printf("| Part | Bytes |\n|---|---|\n");
    printf("| gz_node_size() | %zu |\n", gz_node_size());
    printf("| gz_node_sign_size() (the signing engine, the channel part in it) | %zu |\n", gz_node_sign_size());
    printf("| gz_node_exit_size() | %zu |\n", gz_node_exit_size());
    printf("| gz_node_close_size() | %zu |\n", gz_node_close_size());
    printf("| total, every program | %llu |\n", st);
    printf("| one channel slot (chp_chan_t, its penalty file %zu of it) | %llu |\n", sizeof(gz_chw_file_t), chan);
    printf("| channel slots today (GZ_NODE_MAX_CHANNELS) | %u |\n", (unsigned)GZ_NODE_MAX_CHANNELS);
    printf("| gz_pay_persist_t (the payment record, saved whole) | %zu |\n", sizeof(gz_pay_persist_t));
    printf("| gz_che_persist_t (a channel record, saved whole) | %zu |\n", sizeof(gz_che_persist_t));
    printf("| CHP_REC_MAX, CHP_PAY_REC_MAX | %zu, %zu |\n", (size_t)CHP_REC_MAX, (size_t)CHP_PAY_REC_MAX);
    printf("| the signing engine's items, slots (GZ_SIGN_MAX_ITEMS, GZ_SIGN_MAX_SLOTS) | %u, %u |\n",
           (unsigned)GZ_SIGN_MAX_ITEMS, (unsigned)GZ_SIGN_MAX_SLOTS);

    printf("\n## Limits\n\n| Limit | What | Bound | Value | Result |\n|---|---|---|---|---|\n");
    /* LM-1's static share: the member program's fixed memory, before any
     * journal is read; resource_pay measures the whole program's peak. */
    checked("LM-1 static", "member program, static parts (half of LM-1 at most)", LM_1 / 2, st);
    /* LS-1: one payment-engine call's records: a record for each of the two
     * channels a payment crosses at the host, and the payment record. */
    checked("LS-1", "records one payment call appends (2 x CHP_REC_MAX + CHP_PAY_REC_MAX)", LS_1,
            2ull * CHP_REC_MAX + CHP_PAY_REC_MAX);
    /* LM-2, projected: the host with a channel slot per member. */
    for (size_t i = 0; i < sizeof MEMBERS / sizeof MEMBERS[0]; i++) {
        unsigned n = MEMBERS[i];
        unsigned long long extra = n > GZ_NODE_MAX_CHANNELS ? (n - GZ_NODE_MAX_CHANNELS) * chan : 0;
        unsigned long long v = st + extra;
        char what[128];
        snprintf(what, sizeof what, "host static parts with %u channel slots (projected)", n);
        CHECK(v <= LM_2, "LM-2 at %u members: %llu over %llu", n, v, LM_2);
        row("LM-2", what, LM_2, v, v <= LM_2 ? "projected, within (waits for 64-member factories)" : "OVER");
    }
}

/* ---- the member's penalty file ---- */

static void test_penalty_file(void)
{
    unsigned cap = GZ_CHW_MAX_ENTRIES / REV_PER_PAYMENT;
    /* every revoked state carries at least the to_local penalty */
    unsigned cap_pen = GZ_CHW_MAX_PEN / REV_PER_PAYMENT;
    unsigned v = cap < cap_pen ? cap : cap_pen;
    printf("| LP-1 detail | entries %u, penalties %u, bytes %u: %u payments by entries, %u by penalties | | | |\n",
           (unsigned)GZ_CHW_MAX_ENTRIES, (unsigned)GZ_CHW_MAX_PEN, (unsigned)GZ_CHW_RAW_BYTES, cap, cap_pen);
    known_over("LP-1", "payments a member channel carries before its penalty file is full", LP_1, v, RATCHET_LP_1, 1,
               "known over: penalty-file compaction or a larger file (channel_watch.h)");
    CHECK(v == 2048u, "the cap is 4,096 revoked states, 2,048 payments (%u): resource_pay's long run asserts it", v);
}

/* ---- the tower: memory per stored blob, measured ---- */

static uint8_t tower_sk[32], tower_key[33];

static void secret_of(unsigned i, uint8_t sk[32])
{
    uint8_t b[4] = {(uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i};
    gz_tw_sha256(b, 4, sk);
}

static int persist_discard(void *c, const gz_tw_persist_rec *r)
{
    (void)c;
    (void)r;
    return 0;   /* "synced": the record is dropped */
}

static void locator_of(unsigned i, uint8_t loc[16])
{
    memset(loc, 0, 16);
    loc[0] = 0x77;
    loc[12] = (uint8_t)(i >> 24);
    loc[13] = (uint8_t)(i >> 16);
    loc[14] = (uint8_t)(i >> 8);
    loc[15] = (uint8_t)i;
}

#define TW_BLOBS 64u

/* The tower's memory for n members making P payments each: half the blobs
 * are state blobs, half backup blobs (one of each a revocation). */
static unsigned long long tower_mem(unsigned n, unsigned P, unsigned long long state_heap)
{
    unsigned long long revs = (unsigned long long)REV_PER_PAYMENT * n * P;
    return revs * (state_heap + BACKUP_BLOB_MIN + GZ_TW_TAG_LEN);
}

static void test_tower_memory(int nfiles, char **files)
{
    gz_tw_terms t;
    gz_tw_engine *e;
    uint8_t msk[32], mpk[32], sig[64], tsig[64], a[16], p[16], loc[16], h[32], chal[32], ans[32], want[32];
    static uint8_t blob[STATE_BLOB_SIZE + GZ_TW_TAG_LEN], pre[32 + sizeof blob];
    gz_tw_ack ack;
    struct mallinfo2 m0, m1;
    unsigned long long heap = 0, state_heap, upload, mem;
    unsigned stored = 0, read_back = 0;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = TOWER_BLOBS_PER_SESSION;
    t.max_retention = 52560;
    t.max_sessions_per_connection = 4;
    t.storage_budget = 1ull * GiB;
    t.storage_reserve = 1 * MiB;
    t.max_sessions_per_addr = 1000;
    t.max_sessions_per_prefix = 1000;
    t.empty_session_expiry = 144;
    secret_of(7, tower_sk);
    CHECK(tws_pubkeys(tower_sk, NULL, tower_key) == 0, "the tower's key");
    /* the persist callback keeps nothing: whatever the tower can answer
     * afterwards, it holds in its own memory */
    e = tws_engine_new(tower_sk, &t, persist_discard, NULL);
    CHECK(e != NULL, "the tower engine");
    if (!e) return;
    gz_tw_engine_set_tip(e, 100, NULL);
    secret_of(1001, msk);
    CHECK(tws_pubkeys(msk, mpk, NULL) == 0, "a member's session key");
    memset(a, 0, 16);
    memset(p, 0, 16);
    a[15] = 1;
    tws_session(msk, tower_key, mpk, STATE_BLOB_SIZE, sig);
    CHECK(gz_tw_session_open(e, mpk, STATE_BLOB_SIZE, sig, a, p) == GZ_TW_OK, "the session opens");
    memset(blob, 0x5a, sizeof blob);
    m0 = mallinfo2();
    for (unsigned i = 0; i < TW_BLOBS; i++) {
        locator_of(i, loc);
        blob[0] = (uint8_t)i;
        blob[sizeof blob - 1] = (uint8_t)(i * 7u);
        gz_tw_sha256(blob, sizeof blob, h);
        tws_store(msk, loc, GZ_TW_BLOB_STATE, 1000, h, sig);
        if (gz_tw_store(e, mpk, GZ_TW_BLOB_STATE, loc, 1000, blob, sizeof blob, sig, &ack) == GZ_TW_OK) stored++;
    }
    m1 = mallinfo2();
    CHECK(stored == TW_BLOBS, "every blob stored (%u of %u)", stored, TW_BLOBS);
    /* each blob's exact bytes come back (SHA256(challenge || blob)), with
     * nothing persisted: the engine holds every byte of every blob */
    memset(chal, 0xc3, 32);
    for (unsigned i = 0; i < TW_BLOBS; i++) {
        locator_of(i, loc);
        blob[0] = (uint8_t)i;
        blob[sizeof blob - 1] = (uint8_t)(i * 7u);
        memcpy(pre, chal, 32);
        memcpy(pre + 32, blob, sizeof blob);
        gz_tw_sha256(pre, sizeof pre, want);
        tws_query(msk, tower_key, mpk, chal, loc, sig);
        if (gz_tw_check_blob(e, mpk, loc, chal, sig, ans, tsig) == GZ_TW_OK && memcmp(ans, want, 32) == 0)
            read_back++;
    }
    CHECK(read_back == TW_BLOBS, "every stored blob is held in the tower's memory, byte for byte (%u of %u)",
          read_back, TW_BLOBS);
    /* the heap's own count where the allocator gives one (not under the
     * sanitizers or valgrind, which replace it): information only */
    if (m1.uordblks > m0.uordblks) heap = (unsigned long long)(m1.uordblks - m0.uordblks) / TW_BLOBS;
    state_heap = heap > sizeof blob ? heap : sizeof blob;
    printf("\n## The tower\n\n");
    printf("| Measure | Value |\n|---|---|\n");
    printf("| state blob, bytes (state_blob_size + tag) | %zu |\n", sizeof blob);
    printf("| blobs read back byte for byte with nothing persisted | %u of %u |\n", read_back, TW_BLOBS);
    printf("| heap per stored state blob (0: not reported by this allocator) | %llu |\n", heap);
    upload = REV_PER_PAYMENT * (unsigned long long)(STATE_BLOB_SIZE + GZ_TW_TAG_LEN + BACKUP_BLOB_MIN);
    printf("| tower bytes a member uploads per payment (%u revocations x (state + backup blob)) | %llu |\n",
           REV_PER_PAYMENT, upload);
    printf("| payments one session holds (%u blobs, 2 a revocation) | %u |\n", TOWER_BLOBS_PER_SESSION,
           TOWER_BLOBS_PER_SESSION / (2u * REV_PER_PAYMENT));
    printf("\n| Members | Payments each | tower blobs | tower memory (MiB) |\n|---|---|---|---|\n");
    for (size_t j = 0; j < sizeof PAYMENTS / sizeof PAYMENTS[0]; j++)
        for (size_t i = 0; i < sizeof MEMBERS / sizeof MEMBERS[0]; i++)
            printf("| %u | %u | %llu | %llu |\n", MEMBERS[i], PAYMENTS[j],
                   2ull * REV_PER_PAYMENT * MEMBERS[i] * PAYMENTS[j],
                   tower_mem(MEMBERS[i], PAYMENTS[j], state_heap) / MiB);
    printf("\n| Limit | What | Bound | Value | Result |\n|---|---|---|---|---|\n");
    checked("LR-1", "tower bytes a member uploads per payment", LR_1, upload);
    /* LM-3: a tower's memory at its own default budget, every byte held.
     * The budget is read from the program (files[0], program/tower/main.c)
     * and every deploy example (the rest), which must agree with it. */
    mem = nfiles > 0 ? budget_in_source(files[0]) : 0;
    CHECK(mem > 0, "the tower's default storage_budget read from program/tower/main.c (%s)",
          nfiles > 0 ? files[0] : "no file given");
    CHECK(nfiles > 1, "at least one deploy example config given (%d)", nfiles - 1);
    for (int i = 1; i < nfiles; i++) {
        unsigned long long c = budget_in_config(files[i]);
        CHECK(c == mem, "%s: storage_budget=%llu, the program's default %llu", files[i], c, mem);
    }
    known_over("LM-3", "tower memory at the default storage budget (read from program/tower/main.c; all held in "
                       "memory)", LM_3, mem, RATCHET_LM_3, 0,
               "known over: blobs held in memory (core/tower/engine.c); a disk-backed store, or a budget at most LM-3");
    mem = tower_mem(64, 1000, state_heap);
    known_over("LM-3 at 64 x 1,000", "tower memory, one 64-member factory, 1,000 payments each", LM_3, mem,
               RATCHET_LM_3_64, 0, "known over: the same");
    tws_engine_free(e);
}

/* argv[1]: program/tower/main.c; argv[2...]: the tower's deploy example configs (CMakeLists.txt) */
int main(int argc, char **argv)
{
    if (sodium_init() < 0) return 2;
    printf("# resource_sizes (05-member-cap.md 11.4)\n");
    test_node_sizes();
    test_penalty_file();
    test_tower_memory(argc - 1, argv + 1);
    printf("\n%s: %d failure(s)\n", failures ? "FAIL" : "ok", failures);
    return failures ? 1 : 0;
}
