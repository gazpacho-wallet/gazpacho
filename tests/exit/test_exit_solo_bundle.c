/* The locked watcher and the bundle of a solo tree's factory (solo-4 part 2b; spec/exit.md 6.4a, 6.6; SOLO-TREE.md 6,
 * its pull request). `hostile` runs the suite's HH-37 alone (docs/design-2026-12/THREAT-MODEL-2.md 5.2), `model` the
 * random worlds alone, no argument everything.
 *
 * The world is the walk's (solo_walk_world.h) with up to three factories on one chain. The wallet is unlocked (an
 * engine from the journal, a key and three fee servers) or locked (an engine from the bundle, which has none of them).
 * The outcome is judged by the amounts on the pretend chain and by who can spend them. */
#include "solo_walk_world.h"
#include "gazpacho/exit_bundle.h"

#define DIST_OWN 100380u
#define TREE_OWN 100253u
#define CHAN_OWN 100000u
#define B_DEPTH 3u                                      /* gz_exit_signet's B: a payout this deep is over */

static const uint8_t LOBBY_A[32] = { 0x50, 0x10, 0x04 }, LOBBY_B[32] = { 0x51, 0x77 };

/* ---- the bundle file ------------------------------------------------------------------ */

static uint8_t FILE_B[200000];                          /* watch.gzw's contents, written whole or not at all */
static size_t FILE_N;
static int IN_FILE;                                     /* the entries in it */

static gz_record_t jrec(size_t i)
{
    gz_record_t r;
    r.type = J[i].type; r.bytes.data = JB + J[i].off; r.bytes.len = J[i].len;
    return r;
}

/* The contents from the journal's first `upto` records, as the program makes them at every start and before a save. */
static void write_file(size_t upto)
{
    static gz_xb_set_t set[16];
    static uint8_t ent[8][30000];
    gz_bytes_t bytes[16][2], e[8];
    size_t n = 0, at, len, k = 0;
    memset(bytes, 0, sizeof bytes);
    for (size_t i = 0; i < upto; i++) {
        gz_record_t r = jrec(i);
        switch (gz_xb_note(set, &n, 16, &r, &at)) {
        case GZ_XB_NOTE_PUT:
            if (r.type == GZ_XE_REC_PLAN) bytes[at][0] = r.bytes; else bytes[at][1] = r.bytes;
            break;
        case GZ_XB_NOTE_DROP:
            memcpy(bytes[at], bytes[n], sizeof bytes[0]);
            memset(bytes[n], 0, sizeof bytes[0]);
            break;
        case GZ_XB_NOTE_FULL: abort();
        default: break;
        }
    }
    for (int rank = 0; rank < 3; rank++)
        for (size_t i = 0; i < n; i++) {
            if (gz_xb_rank(&set[i]) != rank || !set[i].has_plan || !set[i].has_held) continue;
            CHECK(k < 8 && gz_xb_entry(set[i].scope, bytes[i][0], bytes[i][1], ent[k], sizeof ent[k], &len) == GZ_XB_OK);
            e[k].data = ent[k]; e[k].len = len;
            k++;
        }
    CHECK(gz_xb_contents(e, k, FILE_B, sizeof FILE_B, &FILE_N) == GZ_XB_OK);
    IN_FILE = (int)k;
}

/* The entry of factory CI in the file: 1, or 0. */
static int entry_of(gz_bytes_t *e)
{
    gz_bytes_t c = { FILE_B, FILE_N };
    for (size_t i = 0; gz_xb_contents_get(c, i, e) == 1; i++) {
        gz_bytes_t p, f;
        if (gz_rec_find(*e, 2, &p) == 1 && gz_rec_find(p, 4, &f) == 1 && memcmp(f.data, PLAN.funding.txid, 32) == 0) return 1;
    }
    return 0;
}

/* ---- the program: locked and unlocked --------------------------------------------------- */

static int NC;                                          /* the factories in this world */
static int RUNS[NCX];                                   /* factory k has an engine now */

static int hand(const uint8_t *txs, size_t len, size_t parent_len) { return gz_xb_may_send(&X, txs, len, parent_len); }

/* A start with the wallet locked: the bundle's entries, no key, no coin, no journal, no fee server. */
static void lock_start(void)
{
    static const gz_xe_port_t none;
    AWAY = 1; DEAD = 0; NRES = 0; ASK = hand;
    for (CI = 0; CI < NC; CI++) {
        gz_bytes_t e;
        int more = 0;
        memset(W, 0, sizeof W);
        NW = 0;
        if (!(RUNS[CI] = entry_of(&e))) continue;
        CHECK_EQ(gz_xb_load_solo(&X, &SOLO, &none, e), GZ_XB_OK);
        gz_action_list_reset(&L);
        CHECK(gz_xe_resume(&X, &L, &more) == GZ_OK && !more);
        run_list();
    }
    CI = 0;
}

/* A start unlocked: the file again from the journal, then the engines from the journal alone. */
static void unlock_start(void)
{
    AWAY = 0; ASK = NULL;
    write_file(NJ);
    for (CI = 0; CI < NC; CI++) { restart(); RUNS[CI] = 1; }
    CI = 0;
}

static void start_again(void) { if (AWAY) lock_start(); else unlock_start(); }

static void hear_all(void)
{
    for (CI = 0; CI < NC; CI++) {
        if (!RUNS[CI]) continue;
        hear();
        if (DEAD) { start_again(); CI = -1; }
    }
    CI = 0;
}

static void next_all(void) { mine(); hear_all(); }

/* One more factory of the wallet in lobby `scope`, its plan and payouts saved. */
static void factory(const uint8_t scope[32], uint32_t member)
{
    int ref = 0;
    CI = NC++;
    memcpy(SCOPE, scope, 32);
    if (!CX[CI].built) { build_tree(); CX[CI].built = 1; }
    make_member(member);
    CHECK(engine_on(1) == GZ_OK);
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_plan(&X, &PLAN, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    gz_action_list_reset(&L);
    CHECK(gz_xe_set_payouts(&X, &HELD, &L, &ref) == GZ_OK && ref == 0);
    run_list();
    RUNS[CI] = 1;
    CI = 0;
}

/* One factory, at tip `tip`, unlocked. */
static void one(uint32_t member, uint32_t tip)
{
    world(member, tip);
    memset(UNFUNDED, 0, sizeof UNFUNDED);
    ASK = NULL;
    NC = 1;
    RUNS[0] = 1;
    write_file(NJ);
}

/* An empty world at tip `tip`: factory() fills it. */
static void none_yet(uint32_t tip)
{
    one(0, tip);
    NC = 0; NJ = JU = 0;
}

static int ended(uint8_t how)
{
    uint8_t h = 0;
    return gz_xe_has_ended(&X, &h) && h == how;
}

static uint64_t got_of(int c) { uint64_t g; CI = c; g = got(); CI = 0; return g; }

/* ---- the entry --------------------------------------------------------------------------- */

static int p_child(void *c, const uint8_t s[32], const uint8_t t[32], uint32_t v, uint64_t a, uint64_t f, uint32_t l,
                   uint8_t *tx, size_t cap, size_t *n, uint64_t *coin)
{ (void)c; (void)s; (void)t; (void)v; (void)a; (void)f; (void)l; (void)tx; (void)cap; (void)n; (void)coin; return 0; }
static int p_sweep(void *c, const uint8_t s[32], const gz_xe_sweep_in_t *in, size_t n, uint32_t l, uint32_t r, uint8_t *tx,
                   size_t cap, size_t *len)
{ (void)c; (void)s; (void)in; (void)n; (void)l; (void)r; (void)tx; (void)cap; (void)len; return 0; }
static uint32_t p_fee_rate(void *c) { (void)c; return 1000; }
static uint32_t p_estimate(void *c, uint32_t b) { (void)c; (void)b; return 1000; }

static void test_entry(void)
{
    static uint8_t buf[60000], two[60000], rec[30000];
    gz_bytes_t e, plan = { NULL, 0 }, held = { NULL, 0 };
    gz_xe_port_t p;
    uint32_t end = 0;
    size_t n, k;
    one(1, E0 - 10);
    CHECK_EQ(IN_FILE, 1); CHECK(entry_of(&e));
    CHECK(gz_rec_find(e, 2, &plan) == 1 && gz_rec_find(e, 4, &held) == 1);
    CHECK(gz_rec_find(held, 10, &(gz_bytes_t){ NULL, 0 }) == 0);          /* no leaf transaction */
    /* never a lobby id (storage-encryption.md 8.7.2 B3) */
    for (k = 0, n = 0; k + 32 <= FILE_N; k++) n += memcmp(FILE_B + k, LOBBY_A, 32) == 0;
    CHECK_EQ(n, 0);
    /* a caller that does not run the walk: another version's entry, and nothing of it held */
    /* mutant xsb-version-corrupt */
    CHECK_EQ(gz_xb_load(&X, NULL, e), GZ_XB_VERSION); CHECK(!X.have_plan && !X.have_held);
    CHECK_EQ(gz_xb_load_solo(&X, &SOLO, NULL, e), GZ_XB_OK);
    CHECK(X.plan.solo && X.have_held); CHECK_EQ(X.held.n, 3); CHECK_EQ(X.held.leaf_len, 0);
    CHECK(gz_xb_entry_end(e, &end)); CHECK_EQ(end, E0);
    /* no walk memory, or a port with a key, a coin or a fee of its own */
    CHECK_EQ(gz_xb_load_solo(&X, NULL, NULL, e), GZ_XB_ARGUMENT);
    for (int i = 0; i < 5; i++) {
        memset(&p, 0, sizeof p);
        p.verify = p_verify;
        if (i == 0) p.bump = p_bump;
        if (i == 1) p.child = p_child;
        if (i == 2) p.sweep = p_sweep;
        if (i == 3) p.estimate = p_estimate;
        if (i == 4) p.fee_rate = p_fee_rate;
        /* mutant xsb-keyed-port, xsb-port-bump, xsb-port-child, xsb-port-sweep, xsb-port-estimate, xsb-port-rate */
        CHECK_EQ(gz_xb_load_solo(&X, &SOLO, &p, e), GZ_XB_ARGUMENT);
    }
    /* torn anywhere: refused */
    memcpy(buf, e.data, e.len);
    for (k = 0; k < e.len; k++) {
        gz_bytes_t t = { buf, k };
        CHECK(gz_xb_load_solo(&X, &SOLO, NULL, t) != GZ_XB_OK);
    }
    CHECK(!gz_xb_entry_end((gz_bytes_t){ buf, 3 }, &end));
    /* doubled, or with a field of a newer version */
    memcpy(buf + e.len, e.data, e.len);
    CHECK_EQ(gz_xb_load_solo(&X, &SOLO, NULL, (gz_bytes_t){ buf, 2 * e.len }), GZ_XB_CORRUPT);
    buf[e.len] = 6; buf[e.len + 1] = 1; buf[e.len + 2] = 0;
    CHECK_EQ(gz_xb_load_solo(&X, &SOLO, NULL, (gz_bytes_t){ buf, e.len + 3 }), GZ_XB_CORRUPT);
    for (uint8_t f = 40; f < 42; f++) {                 /* in the plan itself: an even one refused, an odd one passed over */
        size_t at = 0;
        memcpy(rec, plan.data, plan.len);
        rec[plan.len] = f; rec[plan.len + 1] = 1; rec[plan.len + 2] = 0;
        CHECK(gz_rec_put(two, sizeof two, &at, 2, rec, plan.len + 3) == GZ_OK && gz_rec_put(two, sizeof two, &at, 4, held.data, held.len) == GZ_OK);
        CHECK_EQ(gz_xb_load_solo(&X, &SOLO, NULL, (gz_bytes_t){ two, at }), f == 40 ? GZ_XB_CORRUPT : GZ_XB_OK);
    }
}

/* The contents of two factories cut anywhere, and doubled: each entry that reads is a whole one, never a mixture. */
static void test_contents(void)
{
    static uint8_t buf[200000];
    gz_bytes_t e[2], g;
    size_t whole = 0;
    none_yet(E0 - 10);
    factory(LOBBY_A, 0);
    factory(LOBBY_B, 3);
    write_file(NJ);
    CHECK_EQ(IN_FILE, 2);
    for (size_t i = 0; i < 2; i++) CHECK(gz_xb_contents_get((gz_bytes_t){ FILE_B, FILE_N }, i, &e[i]) == 1);
    for (size_t k = 0; k < FILE_N; k++) {
        gz_bytes_t c = { FILE_B, k };
        for (size_t i = 0; i < 3 && gz_xb_contents_get(c, i, &g) == 1; i++) {
            CHECK(i < 2 && g.len == e[i].len && memcmp(g.data, e[i].data, g.len) == 0);
            whole++;
        }
    }
    CHECK_EQ(whole, 1);                                 /* cut at the end of the first */
    memcpy(buf, FILE_B, FILE_N);
    memcpy(buf + FILE_N, FILE_B, FILE_N);
    CHECK(gz_xb_contents_get((gz_bytes_t){ buf, 2 * FILE_N }, 0, &g) < 0);
}

/* What the watcher's hand lets through: a held payout with its own anchor-only child, synced, at or above E. */
static void test_hand(void)
{
    static uint8_t b[20000];
    const gz_xe_held_payout_t *h;
    gz_chain_event_t c;
    size_t n;
    one(0, E0 - 1);
    lock_start();
    hear_all();
    h = &HELD.p[pay_on(0)];
    n = h->len;
    memcpy(b, h->tx, n);
    memcpy(b + n, h->child, GZ_XE_CHILD_LEN);
    /* mutant xsb-hand-below-e, xsb-hand-e-plus-1 */
    CHECK(!gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, n));                /* E - 1 */
    next_all();
    CHECK_EQ(TIP, E0);
    CHECK(gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, n));
    /* mutant xsb-hand-open */
    CHECK(!gz_xb_may_send(&X, b, n, n) && !gz_xb_may_send(&X, b, n, 0) && !gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, 0));
    /* another child than its own, one byte of the payout, a child of the wallet's */
    b[n + 20] ^= 1;
    /* mutant xsb-hand-any-child */
    CHECK(!gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, n));
    b[n + 20] ^= 1; b[n - 30] ^= 1;
    /* mutant xsb-hand-any-parent */
    CHECK(!gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, n));
    b[n - 30] ^= 1;
    {
        size_t cl = make_child(ME, h->txid, h->own_index, h->own_amount, 1000, b + n);
        CHECK(!gz_xb_may_send(&X, b, n + cl, n));
    }
    /* the tree's own transactions, with their anchor's child or alone */
    for (size_t k = 0; k < PLAN.n_steps; k++) {
        const gz_xe_step_t *s = &PLAN.step[k];
        memcpy(b, s->tx, s->len);
        memcpy(b + s->len, s->child, GZ_XE_CHILD_LEN);
        CHECK(!gz_xb_may_send(&X, b, (size_t)s->len + GZ_XE_CHILD_LEN, s->len));
        CHECK(!gz_xb_may_send(&X, b, s->len, 0));
    }
    /* a new block told and the view not yet synced to it */
    memcpy(b, h->tx, n);
    memcpy(b + n, h->child, GZ_XE_CHILD_LEN);
    TIP++; FORK++;
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_NEW_TIP; c.height = TIP;
    block_id(&c);
    feed(&c);
    /* mutant xsb-hand-unsynced */
    CHECK(!gz_xb_may_send(&X, b, n + GZ_XE_CHILD_LEN, n));
}

/* ---- which records make the entries -------------------------------------------------------- */

static gz_record_t mk(uint8_t *b, uint32_t type, const uint8_t scope[32], uint8_t fund, int how)
{
    gz_record_t r;
    uint8_t op[36] = { 0 }, h = (uint8_t)how;
    size_t at = 0;
    op[0] = fund;
    CHECK(gz_rec_put(b, 200, &at, 0, scope, 32) == GZ_OK);
    if (type == GZ_XE_REC_ENDED) { if (how >= 0) CHECK(gz_rec_put(b, 200, &at, 2, &h, 1) == GZ_OK); }
    else if (fund) CHECK(gz_rec_put(b, 200, &at, type == GZ_XE_REC_PLAN ? 4 : 2, op, 36) == GZ_OK);
    r.type = type; r.bytes.data = b; r.bytes.len = at;
    return r;
}

static void test_note(void)
{
    static uint8_t b[200];
    gz_xb_set_t s[3];
    gz_record_t r;
    size_t n = 0, at = 9;
#define NOTE(type, lobby, fund, how) (r = mk(b, type, lobby, fund, how), gz_xb_note(s, &n, 3, &r, &at))
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_A, 1, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 0);
    CHECK_EQ(NOTE(GZ_XE_REC_PAYOUTS_HELD, LOBBY_A, 1, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 0); CHECK_EQ(n, 1);
    /* the lobby starts again: a place of its own, the first one's kept */
    /* mutant xsb-by-scope */
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_A, 2, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 1); CHECK_EQ(n, 2);
    CHECK(!s[1].has_held && s[0].has_held && s[0].has_plan);
    /* mutant xsb-newest-kept, xsb-rank-newest */
    CHECK_EQ(gz_xb_rank(&s[0]), 2); CHECK_EQ(gz_xb_rank(&s[1]), 1);
    /* another lobby with the same funding bytes is another set */
    /* mutant xsb-by-funding, xsb-newest-all */
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_B, 1, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 2); CHECK_EQ(gz_xb_rank(&s[1]), 1);
    /* no room: nothing changed */
    /* mutant xsb-full-over */
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_B, 7, 0), GZ_XB_NOTE_FULL); CHECK_EQ(n, 3); CHECK_EQ(gz_xb_rank(&s[2]), 1);
    /* the first attempt's funding is the one that confirmed */
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_A, 1, 0), GZ_XB_NOTE_MARK); CHECK_EQ(at, 0);
    /* mutant xsb-live-unranked, xsb-live-any, xsb-rank-live-last */
    CHECK_EQ(gz_xb_rank(&s[0]), 0); CHECK_EQ(gz_xb_rank(&s[1]), 1); CHECK_EQ(gz_xb_rank(&s[2]), 1);
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_A, 1, 0), GZ_XB_NOTE_NONE);
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_A, 9, 0), GZ_XB_NOTE_NONE);       /* an outpoint of no attempt */
    /* mutant xsb-live-unnamed */
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_B, 0, 0), GZ_XB_NOTE_MARK); CHECK_EQ(at, 2);   /* none named: the newest */
    /* ends that are not one: nothing dropped */
    /* mutant xsb-end-any, xsb-end-newer */
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_A, 0, -1), GZ_XB_NOTE_NONE);
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_A, 0, 0), GZ_XB_NOTE_NONE);
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_A, 0, GZ_XE_END_MAX + 1), GZ_XB_NOTE_NONE);
    CHECK_EQ(n, 3);
    /* the funding of the attempt that was live is void: that one goes, and the lobby's newest plan stays */
    /* mutant xsb-end-wrong, xsb-end-kept, xsb-end-by-newest */
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_A, 0, GZ_XE_END_VOID_FUNDING), GZ_XB_NOTE_DROP); CHECK_EQ(at, 0); CHECK_EQ(n, 2);
    CHECK(memcmp(s[0].scope, LOBBY_B, 32) == 0); CHECK(s[1].local[0] == 2 && memcmp(s[1].scope, LOBBY_A, 32) == 0);
    /* any other end is the end of the attempt the engine holds: the one that went live, not a plan made before or since */
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_B, 2, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 2);
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_B, 1, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 0);
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_B, 2, 0), GZ_XB_NOTE_MARK); CHECK_EQ(at, 2);
    /* mutant xsb-end-by-newest, xsb-live-both, xsb-live-not-current */
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_B, 0, GZ_XE_END_DISTRIBUTION), GZ_XB_NOTE_DROP); CHECK_EQ(at, 2); CHECK_EQ(n, 2);
    CHECK(s[0].local[0] == 1 && s[0].newest && !s[0].current);
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_B, 0, GZ_XE_END_DISTRIBUTION), GZ_XB_NOTE_NONE); CHECK_EQ(n, 2);
    /* another lobby's live attempt stands before this lobby's: the end takes this lobby's own, and with none of its
     * own live it takes nothing */
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_A, 2, 0), GZ_XB_NOTE_MARK); CHECK_EQ(at, 1);
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_B, 3, 0), GZ_XB_NOTE_PUT); CHECK_EQ(at, 2);
    CHECK_EQ(NOTE(GZ_XS_REC_LIVE, LOBBY_B, 3, 0), GZ_XB_NOTE_MARK); CHECK_EQ(at, 2);
    /* mutant xsb-end-other-lobby */
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_B, 0, GZ_XE_END_DISTRIBUTION), GZ_XB_NOTE_DROP); CHECK_EQ(at, 2); CHECK_EQ(n, 2);
    CHECK(s[1].local[0] == 2 && s[1].current && memcmp(s[1].scope, LOBBY_A, 32) == 0);
    CHECK_EQ(NOTE(GZ_XE_REC_ENDED, LOBBY_B, 0, GZ_XE_END_DISTRIBUTION), GZ_XB_NOTE_NONE); CHECK_EQ(n, 2);
    CHECK(s[1].local[0] == 2 && s[1].current && memcmp(s[1].scope, LOBBY_A, 32) == 0);
    /* not a record of these, or one that does not read */
    CHECK_EQ(NOTE(GZ_XE_REC_STARTED, LOBBY_A, 1, 0), GZ_XB_NOTE_NONE);
    CHECK_EQ(NOTE(GZ_XE_REC_PLAN, LOBBY_A, 0, 0), GZ_XB_NOTE_NONE);
    r = mk(b, GZ_XE_REC_PLAN, LOBBY_A, 3, 0); r.bytes.len--;
    CHECK_EQ(gz_xb_note(s, &n, 3, &r, &at), GZ_XB_NOTE_NONE); CHECK_EQ(n, 2);
#undef NOTE
}

/* ---- HH-37: the wallet is locked over the end date --------------------------------------------- */

/* The lobby started twice, the wallet signed both times, and either funding may be the one that confirms. The payouts
 * of both are in the bundle, each with its own plan: whichever it is, the member has the whole payout. */
static void hh_two_attempts(int funded)
{
    none_yet(E0 - 5);
    factory(LOBBY_A, 0);
    factory(LOBBY_A, 0);
    UNFUNDED[!funded] = 1;
    write_file(NJ);
    /* mutant xsb-by-scope */
    CHECK_EQ(IN_FILE, 2);
    lock_start();
    for (int k = 0; k < 12; k++) next_all();
    CHECK_EQ(got_of(funded), DIST_OWN);
    CHECK_EQ(got_of(!funded), 0);
    /* the two sets crossed (one attempt's plan, the other's payouts) are no entry at all */
    {
        static uint8_t ent[30000];
        size_t len;
        gz_record_t p1 = jrec(0), h2 = jrec(3);
        CHECK(p1.type == GZ_XE_REC_PLAN && h2.type == GZ_XE_REC_PAYOUTS_HELD);
        CHECK_EQ(gz_xb_entry(LOBBY_A, p1.bytes, h2.bytes, ent, sizeof ent, &len), GZ_XB_OK);
        CHECK_EQ(gz_xb_load_solo(&X, &SOLO, NULL, (gz_bytes_t){ ent, len }), GZ_XB_CORRUPT);
    }
    sound();
}

/* The host is silent, or put `path` transactions of the tree on chain: nothing below E, then the one payout that is
 * due, whole, with a child that takes nothing from the member. */
static void hh_quiet(size_t path)
{
    static const uint64_t want[3] = { DIST_OWN, TREE_OWN, CHAN_OWN };
    one(0, E0 - 6);
    lock_start();
    hear_all();
    for (size_t i = 0; i < path; i++) { host_node(i, 5000); next_all(); }
    while (TIP < E0 - 1) next_all();
    CHECK_EQ(NPU, 0);
    next_all();
    CHECK_EQ(NPU, 1); CHECK_EQ(pushes_now(pay_on(path)), 1); CHECK_EQ(PU[0].own, 0);
    for (int k = 0; k < 5; k++) next_all();
    CHECK_EQ(got(), want[path]); CHECK(X.ended);
    CHECK_EQ(jcount(GZ_XE_REC_ENDED), 0); CHECK_EQ(jcount(GZ_XE_REC_STARTED), 0);   /* the journal knows of nothing */
    sound();
}

/* The host's transaction confirms after the payout went out: the walk goes one down. Then the chain goes back below E:
 * nothing is sent there, and at E again the payout that is due then goes. */
static void hh_back_below(void)
{
    size_t np;
    one(0, E0 - 1);
    lock_start();
    MARKET = 60000;                                     /* the payout with its bare child does not confirm yet */
    next_all();
    CHECK_EQ(pushes_now(pay_on(0)), 1);
    host_node(0, 20000);
    next_all();
    CHECK_EQ(pushes_now(pay_on(1)), 1); CHECK_EQ(pushes_now(pay_on(0)), 0);
    np = NPU;
    reorg_to(E0 - 3, 0);
    hear_all();
    next_all();                                         /* E - 2 */
    lock_start(); hear_all();                           /* and a start of the watcher there */
    next_all();                                         /* E - 1 */
    CHECK_EQ(NPU, np);
    MARKET = 0;
    next_all();
    CHECK_EQ(TIP, E0); CHECK_EQ(NPU, np + 1); CHECK_EQ(pushes_now(pay_on(0)), 1);
    next_all(); next_all(); next_all();
    CHECK_EQ(got(), DIST_OWN);
    sound();
}

/* A source that says E has come when it has not: the payout goes out early and no chain takes it (its lock); told the
 * truth again, nothing more is sent before E, and at E the member is paid. */
static void hh_false_tip(void)
{
    gz_chain_event_t c;
    size_t np;
    uint32_t t = E0 - 4;
    one(0, t);
    lock_start();
    hear_all();
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHAIN_NEW_TIP; c.height = E0 + 2; c.block_hash[5] = 0x77;
    feed(&c);
    c.kind = GZ_CHAIN_TIP_SYNCED;
    feed(&c); answer(); results();
    CHECK(tx_by(HELD.p[pay_on(0)].txid) == NULL);       /* refused: not final */
    BAD_EARLY = 0;                                      /* what it was told, not what is true */
    np = NPU;
    while (TIP < E0 - 1) next_all();
    CHECK_EQ(NPU, np);
    next_all(); next_all(); next_all(); next_all();
    CHECK_EQ(got(), DIST_OWN);
    sound();
}

/* A source that says a stranger's transaction spends the funding, blocks deep: the payout goes out all the same, since
 * nothing proves it. One that says nothing at all: the payout goes once it answers. */
static void hh_source(void)
{
    one(0, E0 - 1);
    lock_start();
    FAKE_ON = 1; FAKE_OP = PLAN.funding;
    for (int k = 0; k < 4; k++) next_all();
    CHECK_EQ(got(), DIST_OWN); CHECK(!X.ended);
    FAKE_ON = 0;
    for (int k = 0; k < 4; k++) next_all();
    CHECK(X.ended); CHECK_EQ(got(), DIST_OWN);
    one(0, E0 - 1);
    lock_start();
    LATE = 1;
    for (int k = 0; k < 8; k++) next_all();
    CHECK_EQ(NPU, 0);
    LATE = 0;
    next_all(); next_all(); next_all(); next_all();
    CHECK_EQ(got(), DIST_OWN);
    sound();
}

/* The host's last commitment takes the channel output: the locked watcher sends the channel payout against it, with a
 * child that costs the member nothing, and ends when the commitment is deep. */
static void hh_commitment(void)
{
    uint8_t op[36];
    one(0, E0 - 4);
    host_node(0, 5000); mine(); host_node(1, 5000); mine();
    lock_start();
    hear_all();
    next_all();
    CHECK_EQ(NPU, 0);
    op36(PLAN.node[1].txid, PLAN.chan_vout, op);
    other_tx(op, 60000, 9000, 200);
    MARKET = 40000;
    next_all();                                         /* E: the commitment is in the block */
    for (int k = 0; k < 4; k++) next_all();
    CHECK_EQ(got(), 0); CHECK(ended(GZ_XE_END_HOST_AFTER_END) || ended(GZ_XE_END_FORCED_BY_HOST));
    for (size_t i = 0; i < NPU; i++) CHECK_EQ(PU[i].own, 0);
    sound();
}

/* Unlocked while the watcher runs, and locked again: the unlocked engine decides from its journal and the chain and
 * finds the watcher's payout there. One payout, its bytes the same, whoever sent it; the wallet's child is replaced by
 * nobody, and the locked watcher sends the bare one again. */
static void hh_unlock(int at_e)
{
    size_t d, nj;
    one(0, E0 - 1);
    d = pay_on(0);
    MARKET = 5000;                                      /* above the bare package, below the wallet's child */
    lock_start();
    next_all();
    CHECK_EQ(pushes_now(d), 1); CHECK_EQ(PU[NPU - 1].own, 0);
    if (!at_e) { next_all(); next_all(); }
    nj = NJ;
    unlock_start();
    hear_all();                                         /* the same block: the payout again, now with the wallet's child */
    CHECK_EQ(PU[NPU - 1].own, 1); CHECK(memcmp(PU[NPU - 1].par, HELD.p[d].txid, 32) == 0); CHECK(NJ > nj);
    lock_start();
    hear_all();                                         /* locked before it confirms: the bare child does not displace it */
    CHECK_EQ(PU[NPU - 1].own, 0); CHECK_EQ(child_of(tx_by(HELD.p[d].txid))->fee > 240, 1);
    next_all(); next_all(); next_all();
    CHECK(X.ended); CHECK_EQ(got(), DIST_OWN - 3614u);
    /* the next unlock learns it from the chain: nothing more is sent */
    nj = NPU;
    unlock_start();
    hear_all(); next_all(); next_all();
    CHECK(X.ended);
    for (size_t i = nj; i < NPU; i++) CHECK(memcmp(PU[i].par, HELD.p[d].txid, 32) == 0);
    CHECK_EQ(got(), DIST_OWN - 3614u);
    sound();
}

/* The person began to leave before E (part 2c) and `done` steps of the path confirmed; then the wallet locks. The file
 * written from that journal still holds the factory, but no transaction of the tree: the path stops where it is, and
 * from E the watcher sends the payout below it, whole. With `stuck` the next step was sent and never mined: a bare payout
 * does not replace it, so the watcher only offers it, and the next unlock pays with the wallet's child. */
static void hh_left_locked(size_t done, int stuck)
{
    static const uint64_t want[3] = { DIST_OWN, TREE_OWN, CHAN_OWN };
    size_t n;
    int ref = 0;
    one(0, E0 - 40);
    RATE = 100;
    hear_all();
    LEAVERS |= 1u;
    gz_action_list_reset(&L);
    CHECK(gz_xe_begin(&X, NULL, GZ_XE_WHY_USER, 0, &L, &ref) == GZ_OK && ref == 0);
    run_list(); answer(); results();
    for (size_t i = 0; i < done; i++) next_all();
    CHECK(tx_by(PLAN.node[done < 2 ? done : 1].txid) != NULL);
    if (stuck) MARKET = 5000;
    else if (done < 2) evict(tx_by(PLAN.node[done].txid));     /* the step on its way was dropped by every mempool */
    write_file(NJ);
    CHECK_EQ(IN_FILE, 1); CHECK_EQ(jcount(GZ_XE_REC_STARTED), 1);
    n = NPU;
    lock_start();
    hear_all();
    while (TIP < E0 - 1) next_all();
    CHECK_EQ(NPU, n);
    next_all();
    CHECK_EQ(pushes_now(pay_on(done)), 1); CHECK_EQ(PU[NPU - 1].own, 0);
    if (stuck) {
        for (int k = 0; k < 3; k++) next_all();
        CHECK_EQ(got(), 0); CHECK(tx_by(PLAN.node[done].txid) != NULL);
        RATE = 5000;
        unlock_start();
        hear_all();
    }
    for (int k = 0; k < 5; k++) next_all();
    CHECK(X.ended);
    CHECK(got() <= want[done] && got() + want[done] / 4u >= want[done]);
    if (!stuck) CHECK_EQ(got(), want[done]);
    sound();
}

/* Two factories in one bundle: the source lies about the one, the host puts the other's tree on chain. Each has the
 * payout that is due to it, whole; neither holds the other back, nor sends the other's. */
static void hh_two_factories(void)
{
    none_yet(E0 - 2);
    factory(LOBBY_A, 0);
    factory(LOBBY_B, 0);
    write_file(NJ);
    CHECK_EQ(IN_FILE, 2);
    lock_start();
    hear_all();
    FAKE_ON = 1; FAKE_OP = PLAN.funding;
    CI = 1; host_node(0, 9000); CI = 0;
    next_all(); next_all();
    CHECK_EQ(NPU, 2); CHECK_EQ(pushes_now(pay_on(0)), 1);
    CI = 1; CHECK_EQ(pushes_now(pay_on(1)), 1); CI = 0;
    for (int k = 0; k < 6; k++) next_all();
    CHECK_EQ(got_of(0), DIST_OWN); CHECK_EQ(got_of(1), TREE_OWN);
    sound();
}

/* ---- the model -------------------------------------------------------------------------------- */

static uint64_t RS;
static uint32_t rnd(uint32_t n)
{
    RS ^= RS << 13; RS ^= RS >> 7; RS ^= RS << 17;
    return (uint32_t)((RS >> 11) % n);
}

/* What spec/exit.md 6.4a says is due for factory CI, worked out from the pretend chain alone: the output (0 the
 * funding, i the one below path transaction i) nobody's confirmed transaction spends; -1 when the money is out. */
static int due_now(void)
{
    uint8_t op[36];
    const tx_t *s;
    size_t i = 0;
    if (UNFUNDED[CI]) return 0;                         /* unspent as far as any source knows */
    op36(PLAN.funding.txid, PLAN.funding.vout, op);
    for (;;) {
        s = spender(op);
        if (!s || !s->height) return (int)i;
        if (i >= PLAN.n_nodes || memcmp(s->txid, PLAN.node[i].txid, 32) != 0) return -1;
        i++;
        op36(s->txid, i == PLAN.n_nodes ? PLAN.chan_vout : PLAN.node[i].parent_vout, op);
    }
}

static int is_paid(void)
{
    for (size_t j = 0; j < HELD.n; j++) if (tx_by(HELD.p[j].txid) && tx_by(HELD.p[j].txid)->height) return 1;
    return 0;
}

/* The journal holds an end of factory CI: the unlocked engine's, since the watcher writes none. */
static int ended_saved(void)
{
    for (size_t i = 0; i < NJ; i++) {
        gz_bytes_t v;
        if (J[i].type == GZ_XE_REC_ENDED && gz_rec_find(jrec(i).bytes, 0, &v) == 1 && memcmp(v.data, SCOPE, 32) == 0) return 1;
    }
    return 0;
}

/* Random worlds: one or two factories (or two attempts of one lobby, one of them funded), the wallet locked and
 * unlocked, killed at any save, the file written whole or left as it was; reorganisations across E; sources that lie or
 * are late; the host's transactions. In every block with an honest source two blocks long the locked watcher sends the
 * payout due_now() names and no other; at the end every funded factory paid the member in full, less only what a child
 * signed while unlocked took, or the host's commitment took the channel output. One exception, the depth rule of every
 * walk: an end the UNLOCKED engine recorded at depth B (3) stands when a deeper reorganisation undoes it. */
static void model(uint64_t seed)
{
    int honest = 0, twice, was_open = 0, deep = 0, commit[NCX] = { 0 };
    uint32_t top = 0;
    RS = seed * 0x9e3779b97f4a7c15ull + 7;
    none_yet(E0 - 1 - rnd(6));
    factory(LOBBY_A, rnd(NM));
    twice = rnd(4) == 0;
    if (twice) { factory(LOBBY_A, ME); UNFUNDED[rnd(2)] = 1; }
    else if (rnd(2)) factory(LOBBY_B, rnd(NM));
    write_file(NJ);
    lock_start();
    for (int b = 0; b < 56; b++) {
        int quiet = b >= 30, all = 1;
        size_t np = NPU;
        if (quiet) { LATE = DROP = FAKE_ON = LIAR = MUTE = 0; RATE = MARKET = 200; }
        else {
            RATE = rnd(5) ? 300 + rnd(40000) : 0;
            MARKET = rnd(3) ? 300 + rnd(9000) : 0;
            DROP = rnd(6) == 0; LATE = rnd(6) == 0; FAKE_ON = rnd(6) == 0;
            CI = (int)rnd((uint32_t)NC); FAKE_OP = PLAN.funding;
            if (rnd(6) == 0) CUT = 1 + (int)rnd(3);
            if (!UNFUNDED[CI] && rnd(5) == 0) host_node(0, 200 + rnd(20000));
            if (rnd(5) == 0 && tx_by(PLAN.node[0].txid) && tx_by(PLAN.node[0].txid)->height) host_node(1, 200 + rnd(20000));
            if (rnd(6) == 0 && tx_by(PLAN.node[1].txid) && tx_by(PLAN.node[1].txid)->height) {
                uint8_t op[36];
                op36(PLAN.node[1].txid, PLAN.chan_vout, op);
                if (!spender(op) || !spender(op)->height) { other_tx(op, 50000, 500 + rnd(9000), 200); commit[CI] = 1; }
            }
            CI = 0;
        }
        if (!quiet && rnd(8) == 0) {
            uint32_t back = rnd(4);
            top = TIP > top ? TIP : top;
            reorg_to(TIP - back, (int)rnd(2));
            deep |= top - TIP >= B_DEPTH;               /* two short ones in a row count together */
        }
        if (rnd(7) == 0) {
            /* two sets of payouts in one scope stop the unlocked engine's load (the start-up fix's part, not this one's) */
            if (AWAY && !twice && !quiet) { unlock_start(); was_open = 1; }
            else lock_start();
        } else if (quiet && !AWAY) lock_start();
        if (b == 40) lock_start();                      /* a start: a walk a deep reorganisation undid begins again */
        next_all();
        if (LATE || DROP || FAKE_ON) honest = 0; else honest++;
        for (CI = 0; CI < NC; CI++) {
            int due = due_now();
            size_t n = 0, other = 0;
            for (size_t i = np; i < NPU; i++)
                for (size_t j = 0; j < HELD.n; j++)
                    if (memcmp(PU[i].par, HELD.p[j].txid, 32) == 0) {
                        if (due >= 0 && j == pay_on((size_t)due)) n++; else other++;
                        if (AWAY) CHECK(!PU[i].own);
                    }
            if (TIP < E0) CHECK_EQ(n + other, 0);
            else if (AWAY && honest >= 2 && !X.ended) {
                CHECK_EQ(other, 0);
                CHECK_EQ(n > 0, due >= 0);
            }
            all &= UNFUNDED[CI] || is_paid() || due_now() < 0 || (deep && ended_saved());
        }
        CI = 0;
        if (quiet && b > 48) CHECK(all);
    }
    for (CI = 0; CI < NC; CI++) {
        uint64_t whole = 0;
        for (size_t j = 0; j < HELD.n; j++)
            if (tx_by(HELD.p[j].txid) && tx_by(HELD.p[j].txid)->height) whole = HELD.p[j].own_amount;
        if (UNFUNDED[CI]) { CHECK_EQ(got(), 0); continue; }
        if (!whole) { CHECK(commit[CI] || (deep && ended_saved())); continue; }
        if (was_open) CHECK(got() >= whole - whole / 4); else CHECK_EQ(got(), whole);
    }
    CI = 0;
    sound();
}

/* The sets of gz_xb_note against a list kept the plain way: every record seen, looked up backwards. */
static void model_note(uint64_t seed)
{
    static uint8_t b[60][200];
    struct { uint32_t type; uint8_t lobby, fund; int how, marks; } h[60];
    gz_xb_set_t s[60];
    size_t n = 0, at;
    RS = seed * 0x9e3779b97f4a7c15ull + 3;
    for (int k = 0; k < 60; k++) {
        static const uint32_t types[6] = { GZ_XE_REC_PLAN, GZ_XE_REC_PLAN, GZ_XE_REC_PAYOUTS_HELD, GZ_XE_REC_PAYOUTS_HELD,
                                           GZ_XS_REC_LIVE, GZ_XE_REC_ENDED };
        gz_record_t r;
        size_t want = 0;
        h[k].type = types[rnd(6)]; h[k].lobby = (uint8_t)rnd(3); h[k].fund = (uint8_t)(1 + rnd(4)); h[k].how = (int)rnd(18);
        {
            uint8_t scope[32] = { 0 };
            scope[3] = (uint8_t)(h[k].lobby + 1);
            r = mk(b[k], h[k].type, scope, h[k].fund, h[k].how);
        }
        h[k].marks = gz_xb_note(s, &n, 60, &r, &at) == GZ_XB_NOTE_MARK;   /* funded now, and not before */
        for (uint8_t lo = 0; lo < 3; lo++)
            for (uint8_t f = 1; f < 5; f++) {
                int plan = 0, held = 0, live = 0, newest = 0, current = 0, found = 0;
                for (int q = 0; q <= k; q++) {
                    if (h[q].lobby != lo) continue;
                    if (h[q].type == GZ_XE_REC_ENDED) {
                        if (h[q].how >= 1 && h[q].how <= 15 && current)
                            plan = held = live = newest = current = 0;
                        continue;
                    }
                    if (h[q].type == GZ_XE_REC_PLAN) newest = current = h[q].fund == f;
                    if (h[q].marks) current = h[q].fund == f;
                    if (h[q].fund != f) continue;
                    if (h[q].type == GZ_XE_REC_PLAN) plan = 1;
                    if (h[q].type == GZ_XE_REC_PAYOUTS_HELD) held = 1;
                    if (h[q].type == GZ_XS_REC_LIVE && (plan || held)) live = 1;
                }
                for (size_t i = 0; i < n; i++)
                    if (s[i].scope[3] == lo + 1 && s[i].local[0] == f) {
                        found++;
                        CHECK(s[i].has_plan == plan && s[i].has_held == held && s[i].live == live && s[i].newest == newest &&
                              s[i].current == current);
                    }
                CHECK_EQ(found, plan || held);
                want += plan || held;
            }
        CHECK_EQ(n, want);
    }
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0, only = argc > 1 && strcmp(argv[1], "model") == 0;
    unsigned worlds = argc > 2 ? (unsigned)strtoul(argv[2], NULL, 10) : 400;
    if (!hostile && !only) {
        test_entry();
        test_contents();
        test_hand();
        test_note();
    }
    if (!only) {
        hh_two_attempts(0);
        hh_two_attempts(1);
        hh_quiet(0);
        hh_quiet(1);
        hh_quiet(2);
        hh_back_below();
        hh_false_tip();
        hh_source();
        hh_commitment();
        hh_unlock(1);
        hh_unlock(0);
        hh_two_factories();
        for (size_t done = 0; done < 3; done++) hh_left_locked(done, 0);
        for (size_t done = 0; done < 2; done++) hh_left_locked(done, 1);
    }
    if (!hostile)
        for (unsigned k = 0; k < worlds; k++) { model(k + 1); model_note(k + 1); }
    return check_done();
}
