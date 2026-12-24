/* The ladder scheduler (TB-L4; spec/watchtower.md 4.2, 4.3, 11 with E5 and
 * E8): the rung sent at each height, never before the trigger or the lock,
 * reorgs, stop reasons per spender, records kept apart per session, and rung
 * 0 first across sessions in a random order. */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime, sigaction: the timed cases */
#include "tw_test.h"

#include <secp256k1.h>
#include <signal.h>
#include <sodium.h>
#include <time.h>
#include <unistd.h>

static secp256k1_context *ctx;
static uint8_t tower_sk[32], tower_key[33];

/* ------------------------------------------------------------ a fake chain */

typedef struct ctx_tx {
    uint8_t txid[32];
    uint32_t height;
    const uint8_t *raw;
    size_t len;
} ctx_tx;

typedef struct ctx_sp {
    uint8_t txid[32];
    uint32_t vout;
    uint8_t by[32];
    uint32_t height;
    const uint8_t *raw;
    size_t len;
} ctx_sp;

typedef struct chain {
    ctx_tx tx[64];
    size_t ntx;
    ctx_sp sp[64];
    size_t nsp;
} chain;

static uint32_t c_tx(void *c, const uint8_t txid[32], const uint8_t **raw, size_t *len)
{
    chain *ch = c;
    size_t i;
    for (i = 0; i < ch->ntx; i++)
        if (memcmp(ch->tx[i].txid, txid, 32) == 0) {
            *raw = ch->tx[i].raw;
            *len = ch->tx[i].len;
            return ch->tx[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

static uint32_t c_sp(void *c, const uint8_t txid[32], uint32_t vout, uint8_t by[32], const uint8_t **raw, size_t *len)
{
    chain *ch = c;
    size_t i;
    for (i = 0; i < ch->nsp; i++)
        if (memcmp(ch->sp[i].txid, txid, 32) == 0 && ch->sp[i].vout == vout) {
            memcpy(by, ch->sp[i].by, 32);
            *raw = ch->sp[i].raw;
            *len = ch->sp[i].len;
            return ch->sp[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

static const gz_tw_chain_ops OPS = {c_tx, c_sp};

static void put_tx(chain *ch, const uint8_t *raw, size_t len, uint32_t height)
{
    size_t i;
    uint8_t id[32];
    tw_txid(raw, len, id);
    for (i = 0; i < ch->ntx; i++)
        if (memcmp(ch->tx[i].txid, id, 32) == 0) {
            ch->tx[i].height = height;
            return;
        }
    memcpy(ch->tx[ch->ntx].txid, id, 32);
    ch->tx[ch->ntx].height = height;
    ch->tx[ch->ntx].raw = raw;
    ch->tx[ch->ntx].len = len;
    ch->ntx++;
}

static void put_spend(chain *ch, const uint8_t txid[32], uint32_t vout, const uint8_t *raw, size_t len, uint32_t h)
{
    ctx_sp *s = &ch->sp[ch->nsp++];
    memcpy(s->txid, txid, 32);
    s->vout = vout;
    tw_txid(raw, len, s->by);
    s->height = h;
    s->raw = raw;
    s->len = len;
}

/* ------------------------------------------------------------- the fixture */

typedef struct member {
    uint8_t sk[32], pk[32];
} member;

static void member_of(unsigned i, member *m)
{
    uint8_t b[4] = {(uint8_t)(i >> 24), (uint8_t)(i >> 16), (uint8_t)(i >> 8), (uint8_t)i};
    gz_tw_sha256(b, 4, m->sk);
    tws_pubkeys(m->sk, m->pk, NULL);
}

static gz_tw_engine *new_engine(void)
{
    gz_tw_terms t;
    gz_tw_engine *e;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 100;
    t.max_retention = 10000;
    t.storage_budget = 1ull << 34;
    t.max_sessions_per_addr = 100000;
    t.max_sessions_per_prefix = 100000;
    t.empty_session_expiry = 144;
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_tw_engine_set_tip(e, 10, NULL);
    return e;
}

/* The network address and prefix (/24 or /48) the next sessions open from:
 * all zero unless a case sets it (11: a tick's rounds go by prefix). */
static uint8_t pfx_[16];

/* Opens m's session with state blobs of session_size and stores pt, sealed
 * under T at T's state locator, as a blob of the given kind, kept until retain. */
static void upload_until(gz_tw_engine *e, const member *m, const uint8_t T[32], const uint8_t *pt, size_t size,
                         uint32_t session_size, uint8_t kind, uint32_t retain)
{
    uint8_t sig[64], h[32], loc[16];
    uint8_t *ct = malloc(size + 16);
    tws_session(m->sk, tower_key, m->pk, session_size, sig);
    CHECK_EQ(gz_tw_session_open(e, m->pk, session_size, sig, pfx_, pfx_), GZ_TW_OK);
    gz_tw_state_seal(T, pt, size, ct);
    gz_tw_state_locator(T, loc);
    gz_tw_sha256(ct, size + 16, h);
    tws_store(m->sk, loc, kind, retain, h, sig);
    CHECK_EQ(gz_tw_store(e, m->pk, kind, loc, retain, ct, size + 16, sig, NULL), GZ_TW_OK);
    free(ct);
}

/* As upload_until, retain_until 5000. */
static void upload_kind(gz_tw_engine *e, const member *m, const uint8_t T[32], const uint8_t *pt, size_t size,
                        uint32_t session_size, uint8_t kind)
{
    upload_until(e, m, T, pt, size, session_size, kind, 5000);
}

static void upload(gz_tw_engine *e, const member *m, const uint8_t T[32], const uint8_t *pt, size_t size)
{
    upload_kind(e, m, T, pt, size, (uint32_t)size, GZ_TW_BLOB_STATE);
}

/* T: two outputs, 100,000 (to_local) and 20,000 (a payment). */
static uint8_t T_raw[512];
static size_t T_len;
static uint8_t T_id[32];

static void make_T(uint8_t salt)
{
    tw_in in;
    uint64_t v[2] = {100000, 20000};
    memset(in.txid, salt, 32);
    in.vout = 0;
    in.seq = 0xffffffff;
    T_len = tw_tx(3, &in, 1, v, 2, 1, T_raw);
    tw_txid(T_raw, T_len, T_id);
}

/* A ladder of n rungs on txid:vout of `value`, locks of 2.2, fees 200 + 300k. */
static uint8_t store_[256][256];
static size_t used_;
static int small_locks_;   /* lock_k = k instead of 2.2's schedule: a host's ladder that climbs at once */
static void ladder(gz_tw_ladder *l, uint8_t target, const uint8_t txid[32], uint32_t vout, uint64_t value, unsigned n,
                   uint8_t spk_tag)
{
    unsigned k;
    memset(l, 0, sizeof *l);
    l->target = target;
    memcpy(l->spent_txid, txid, 32);
    l->spent_vout = vout;
    l->n_rungs = (uint8_t)n;
    for (k = 0; k < n; k++) {
        tw_in in;
        uint64_t out = value - 200 - 300ull * k;
        uint8_t *b = store_[used_++ % 256];
        memcpy(in.txid, txid, 32);
        in.vout = vout;
        in.seq = k == 0 ? 0xfffffffd : small_locks_ ? (uint32_t)k : gz_tw_lock(k, n, 121, 6);
        l->rung_len[k] = (uint32_t)tw_tx(3, &in, 1, &out, 1, spk_tag, b);
        l->rung[k] = b;
    }
}

static size_t sends_of(gz_tw_sched *s, uint32_t tip, chain *ch, uint64_t seed, const gz_tw_send **out)
{
    return gz_tw_sched_tick(s, tip, &OPS, ch, seed, out);
}

static gz_tw_ladder_state st(gz_tw_sched *s, size_t i)
{
    gz_tw_ladder_state x;
    memset(&x, 0, sizeof x);
    gz_tw_sched_get(s, i, &x);
    return x;
}

/* The rung sent at each height equals the schedule, for R = 1, 2, 8, 32;
 * never a rung before its trigger; never one whose lock has not passed
 * (mutant 6); a stop B deep after one of its rungs confirms (mutant 7). */
static void test_schedule(unsigned R)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[8192];
    chain ch;
    member m;
    const gz_tw_send *sends;
    uint32_t tip, c = 200;
    memset(&ch, 0, sizeof ch);
    make_T((uint8_t)R);
    member_of(1, &m);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, R, 0x77);
    CHECK(gz_tw_blob_build(&h, &rec, 1, 8192, pt) == 0);
    upload(e, &m, T_id, pt, 8192);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    /* not seen yet: nothing */
    CHECK_EQ(sends_of(s, 150, &ch, 1, &sends), 0);
    /* in the mempool: rung 0 at once (4.2) */
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
    CHECK_EQ(sends_of(s, 199, &ch, 1, &sends), 1);
    CHECK_EQ(sends[0].rung, 0);
    /* confirmed at c: at every tip the highest rung whose lock has passed */
    put_tx(&ch, T_raw, T_len, c);
    for (tip = c; tip < c + 130; tip++) {
        unsigned k, want = 0;
        size_t n = sends_of(s, tip, &ch, tip, &sends);
        for (k = 0; k < R; k++)
            if (c + gz_tw_lock(k, R, 121, 6) <= tip + 1) want = k;
        CHECK_EQ(n, 1);   /* resent every block (mutant 8) */
        if (n == 1) {
            gz_tw_tx t;
            CHECK_EQ(sends[0].rung, want);
            CHECK(gz_tw_tx_parse(sends[0].tx, sends[0].tx_len, &t) == 0);
            CHECK((uint64_t)c + (uint64_t)gz_tw_seq_blocks(t.in[0].sequence, t.version) <= (uint64_t)tip + 1);
            gz_tw_tx_free(&t);
        }
    }
    /* the top rung is due rush blocks before c + send_by_delta */
    if (R > 1) CHECK_EQ(gz_tw_lock(R - 1, R, 121, 6), 115);
    /* one of its rungs confirms at c + 130: nothing sent while shallow; done at B */
    put_spend(&ch, T_id, 0, rec.ladder.rung[R - 1], rec.ladder.rung_len[R - 1], c + 130);
    for (tip = c + 130; tip < c + 135; tip++) {
        CHECK_EQ(sends_of(s, tip, &ch, 1, &sends), 0);
        CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
    }
    sends_of(s, c + 135, &ch, 1, &sends);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_DONE);
    CHECK(!gz_tw_sched_busy(s));
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* E5: a reorg that moves c by one block moves every later rung by one
 * block (mutant 24); a trigger reorganised out becomes a mempool trigger. */
static void test_reorg(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[8192];
    chain ch;
    member m;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    make_T(0x51);
    member_of(1, &m);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, 8, 0x77);
    gz_tw_blob_build(&h, &rec, 1, 8192, pt);
    upload(e, &m, T_id, pt, 8192);
    gz_tw_sched_arm(s, e, T_raw, T_len);
    put_tx(&ch, T_raw, T_len, 300);
    /* lock_1 = 16: due at tip 315 with c = 300 */
    sends_of(s, 315, &ch, 1, &sends);
    CHECK_EQ(sends[0].rung, 1);
    /* T moves to 301: at the same tip rung 1 is not yet due */
    put_tx(&ch, T_raw, T_len, 301);
    sends_of(s, 315, &ch, 1, &sends);
    CHECK_EQ(sends[0].rung, 0);
    sends_of(s, 316, &ch, 1, &sends);
    CHECK_EQ(sends[0].rung, 1);
    /* T reorganised out, back in the mempool: rung 0 again */
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
    CHECK_EQ(sends_of(s, 316, &ch, 1, &sends), 1);
    CHECK_EQ(sends[0].rung, 0);
    /* our rung confirmed, then reorganised out before B: the ladder runs again */
    put_tx(&ch, T_raw, T_len, 301);
    put_spend(&ch, T_id, 0, rec.ladder.rung[1], rec.ladder.rung_len[1], 320);
    CHECK_EQ(sends_of(s, 322, &ch, 1, &sends), 0);
    ch.nsp = 0;
    CHECK_EQ(sends_of(s, 323, &ch, 1, &sends), 1);
    CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Targets 1 and 2, the stop reasons per spender, and a bad record among
 * good ones (WT-T6, mutant 9, mutant 11). */
/* Kills p51-second-stage-scan-one (the second stage is found among the blob's own records, not only its first). */
static void test_targets_and_stops(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[4];
    static uint8_t pt[8192], htlc[512], other[512], mine[512];
    size_t htlc_len, other_len, mine_len;
    uint8_t htlc_id[32];
    chain ch;
    member m;
    const gz_tw_send *sends;
    size_t n, i;
    memset(&ch, 0, sizeof ch);
    make_T(0x61);
    member_of(1, &m);
    /* the host's HTLC transaction on the payment output: 19,000 to its own script */
    {
        tw_in in;
        uint64_t v = 19000;
        memcpy(in.txid, T_id, 32);
        in.vout = 1;
        in.seq = 0xfffffffd;
        htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, htlc);
        tw_txid(htlc, htlc_len, htlc_id);
    }
    for (i = 0; i < 4; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x77);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x77);
    ladder(&rec[2].ladder, 2, htlc_id, 0, 19000, 1, 0x77);
    /* a bad record: its rung spends T:0 while it names T:1 */
    ladder(&rec[3].ladder, 1, T_id, 1, 20000, 1, 0x77);
    {
        tw_in in;
        uint64_t v = 99000;
        uint8_t *b = store_[used_++ % 256];
        memcpy(in.txid, T_id, 32);
        in.vout = 0;
        in.seq = 0xfffffffd;
        rec[3].ladder.rung_len[0] = (uint32_t)tw_tx(3, &in, 1, &v, 1, 0x77, b);
        rec[3].ladder.rung[0] = b;
    }
    CHECK(gz_tw_blob_build(&h, rec, 4, 8192, pt) == 0);
    upload(e, &m, T_id, pt, 8192);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 3);
    CHECK_EQ(st(s, 3).stop, GZ_TW_STOP_BAD_RECORD);
    CHECK_EQ(st(s, 3).check, GZ_TW_CHECK_OUTPOINT);
    put_tx(&ch, T_raw, T_len, 400);
    n = sends_of(s, 400, &ch, 1, &sends);
    CHECK_EQ(n, 2);   /* to_local and the payment output; the HTLC ladder waits; the bad record sends nothing */
    for (i = 0; i < n; i++) CHECK(sends[i].record == 0 || sends[i].record == 1);
    /* the host's HTLC transaction wins the payment output */
    put_tx(&ch, htlc, htlc_len, 401);
    put_spend(&ch, T_id, 1, htlc, htlc_len, 401);
    n = sends_of(s, 401, &ch, 1, &sends);
    CHECK_EQ(n, 2);   /* to_local, and the second stage on the HTLC transaction's output (mutant 9) */
    {
        int saw2 = 0;
        for (i = 0; i < n; i++)
            if (sends[i].target == 2) saw2 = 1;
        CHECK(saw2);
    }
    sends_of(s, 407, &ch, 1, &sends);
    CHECK_EQ(st(s, 1).stop, GZ_TW_STOP_SECOND_STAGE);
    CHECK_EQ(st(s, 2).stop, GZ_TW_RUNNING);
    /* to_local spent by the member's own live rung (pays the payout script) */
    {
        tw_in in;
        uint64_t v = 99500;
        memcpy(in.txid, T_id, 32);
        in.vout = 0;
        in.seq = 0;
        mine_len = tw_tx(3, &in, 1, &v, 1, 0x77, mine);
        put_spend(&ch, T_id, 0, mine, mine_len, 408);
    }
    /* the HTLC output spent by someone else (the host's delayed path) */
    {
        tw_in in;
        uint64_t v = 18000;
        memcpy(in.txid, htlc_id, 32);
        in.vout = 0;
        in.seq = 0;
        other_len = tw_tx(3, &in, 1, &v, 1, 0x48, other);
        put_spend(&ch, htlc_id, 0, other, other_len, 408);
    }
    sends_of(s, 414, &ch, 1, &sends);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_MEMBER);
    CHECK_EQ(st(s, 2).stop, GZ_TW_STOP_OTHER);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* A target-2 ladder whose fee check fails against the HTLC transaction's
 * output (it pays out more than that output holds): it never sends (b-L4). */
static void test_target2_fee(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[4096], htlc[512];
    size_t htlc_len;
    uint8_t htlc_id[32];
    chain ch;
    member m;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    make_T(0x71);
    member_of(1, &m);
    {
        tw_in in;
        uint64_t v = 5000;
        memcpy(in.txid, T_id, 32);
        in.vout = 1;
        in.seq = 0xfffffffd;
        htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, htlc);
        tw_txid(htlc, htlc_len, htlc_id);
    }
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 1, T_id, 1, 20000, 1, 0x77);
    ladder(&rec[1].ladder, 2, htlc_id, 0, 19000, 1, 0x77);   /* pays 18,800 from a 5,000 output */
    gz_tw_blob_build(&h, rec, 2, 4096, pt);
    upload(e, &m, T_id, pt, 4096);
    gz_tw_sched_arm(s, e, T_raw, T_len);
    put_tx(&ch, T_raw, T_len, 500);
    put_tx(&ch, htlc, htlc_len, 501);
    put_spend(&ch, T_id, 1, htlc, htlc_len, 501);
    CHECK_EQ(sends_of(s, 501, &ch, 1, &sends), 0);
    CHECK_EQ(st(s, 1).stop, GZ_TW_STOP_BAD_RECORD);
    CHECK_EQ(st(s, 1).check, GZ_TW_CHECK_FEE);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* WT-T7 and E8 (b-M1, mutant 25): 1,000 host sessions, each with a
 * decryptable full-size blob of well-formed ladders on the member's outputs,
 * one of which spends the member's payment output; the member's blob is armed,
 * its rung 0 of every target-0 and target-1 ladder is in the first pass of
 * rung-0 sends in each of 100 seeded orders, at varying places, and a host
 * record that takes the member's outpoint does not stop the member's record. */
/* Kills p54-already-never (never armed twice: the blob is found by its engine id). */
static void test_flood_order(void)
{
    enum { HOSTS = 1000, SIZE = 65536 };
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[SIZE];
    chain ch;
    member m;
    const gz_tw_send *sends;
    unsigned i, seed, first_pos[2] = {0, 0}, positions_seen = 0, last_pos = 0;
    size_t n, member_ladders = 0;
    memset(&ch, 0, sizeof ch);
    make_T(0x81);
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    /* the hosts' ladders: to_local and the payment output, paying the host (0x48) */
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x48);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h, rec, 2, SIZE, pt) == 0);
    for (i = 0; i < HOSTS; i++) {
        member x;
        member_of(20000 + i, &x);
        upload(e, &x, T_id, pt, SIZE);
    }
    member_of(1, &m);
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x77);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 2, SIZE, pt) == 0);
    upload(e, &m, T_id, pt, SIZE);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 2 * (HOSTS + 1));
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);   /* never armed twice */
    put_tx(&ch, T_raw, T_len, 600);
    for (seed = 0; seed < 100; seed++) {
        unsigned found = 0;
        /* each seeded order at a block of its own, 600 and 601 in turn (the same schedule: one rung each): the
           cap of 11 counts per block, over every tick at it */
        n = sends_of(s, 600 + (seed & 1), &ch, seed, &sends);
        CHECK_EQ(n, 2 * (HOSTS + 1));
        for (i = 0; i < n; i++)
            if (memcmp(sends[i].session, m.pk, 32) == 0) {
                CHECK_EQ(sends[i].rung, 0);
                if (found < 2) first_pos[found] = i;
                found++;
            }
        CHECK_EQ(found, 2);
        if (first_pos[0] != last_pos) positions_seen++;
        last_pos = first_pos[0];
    }
    CHECK(positions_seen > 50);   /* a random order, not session order */
    /* a host record's rung takes the member's payment output: the member's
     * own to_local record is untouched, and its payment record is stopped by
     * the spend alone, not replaced (state per record) */
    put_spend(&ch, T_id, 1, rec[1].ladder.rung[0], rec[1].ladder.rung_len[0], 601);   /* the member's own rung */
    sends_of(s, 607, &ch, 1, &sends);
    for (i = 0; i < gz_tw_sched_count(s); i++) {
        gz_tw_ladder_state x = st(s, i);
        if (memcmp(x.session, m.pk, 32) == 0) {
            member_ladders++;
            if (x.target == 1) CHECK_EQ(x.stop, GZ_TW_STOP_DONE);
            if (x.target == 0) CHECK_EQ(x.stop, GZ_TW_RUNNING);
        } else if (x.target == 1) {
            CHECK_EQ(x.stop, GZ_TW_STOP_OTHER);   /* the host's record: spent by another's rung */
        }
    }
    CHECK_EQ(member_ladders, 2);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* E8, the other half (qr184 F1, mutant 25b): rung 0 of every target-0 and
 * target-1 ladder goes out before everything else. 200 host sessions each
 * hold a blob whose ladders climb at once (lock_k = k, so at c + 3 their top
 * rung is due) and a target-2 ladder on the host's own HTLC transaction, in
 * the mempool; 50 honest members and the member hold ladders of 2.2's
 * schedule, still at rung 0. In each of 100 seeded orders, every rung-0
 * send of target 0 or 1 comes before every other send, the member's two
 * among them, and the rung-0 sends are themselves in a random order. */
static void test_flood_rest_after_rung0(void)
{
    enum { HOSTS = 200, HONEST = 50, SIZE = 8192 };
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[3];
    static uint8_t pt[SIZE], htlc[512];
    size_t htlc_len, n, i;
    uint8_t htlc_id[32];
    chain ch;
    member m;
    const gz_tw_send *sends;
    unsigned seed, moved = 0, last_member_pos = 0;
    const size_t first_n = 2 * (HONEST + 1), total = 2 * (HONEST + 1) + 3 * HOSTS;
    memset(&ch, 0, sizeof ch);
    make_T(0xa1);
    {
        tw_in in;
        uint64_t v = 19000;
        memcpy(in.txid, T_id, 32);
        in.vout = 1;
        in.seq = 0xfffffffd;
        htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, htlc);
        tw_txid(htlc, htlc_len, htlc_id);
    }
    rec[0].kind = rec[1].kind = rec[2].kind = GZ_TW_KIND_LADDER;
    small_locks_ = 1;
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 4, 0x48);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 4, 0x48);
    ladder(&rec[2].ladder, 2, htlc_id, 0, 19000, 1, 0x48);
    small_locks_ = 0;
    CHECK(gz_tw_blob_build(&h, rec, 3, SIZE, pt) == 0);
    for (i = 0; i < HOSTS; i++) {
        member x;
        member_of(30000 + (unsigned)i, &x);
        upload(e, &x, T_id, pt, SIZE);
    }
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 8, 0x77);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 8, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 2, SIZE, pt) == 0);
    for (i = 0; i < HONEST; i++) {
        member x;
        member_of(40000 + (unsigned)i, &x);
        upload(e, &x, T_id, pt, SIZE);
    }
    member_of(1, &m);
    upload(e, &m, T_id, pt, SIZE);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), total);
    put_tx(&ch, T_raw, T_len, 800);
    put_tx(&ch, htlc, htlc_len, GZ_TW_HEIGHT_MEMPOOL);
    for (seed = 0; seed < 100; seed++) {
        size_t last_first = 0, first_other = total, n_first = 0, n_top = 0, n_t2 = 0, member_seen = 0;
        /* each seeded order at a block of its own, 803 and 804 in turn (the same schedule: the hosts' locks
           are 1 to 3, the members' rung 1 waits for 816): the cap of 11 counts per block */
        n = sends_of(s, 803 + (seed & 1), &ch, seed, &sends);
        CHECK_EQ(n, total);
        for (i = 0; i < n; i++) {
            int is_first = sends[i].rung == 0 && sends[i].target != 2;
            if (is_first) {
                last_first = i;
                n_first++;
            } else if (first_other == total) {
                first_other = i;
            }
            if (sends[i].target != 2 && sends[i].rung == 3) n_top++;
            if (sends[i].target == 2) n_t2++;
            if (memcmp(sends[i].session, m.pk, 32) == 0) {
                CHECK_EQ(sends[i].rung, 0);
                CHECK(i < first_n);
                if (member_seen == 0 && i != last_member_pos) moved++;
                if (member_seen == 0) last_member_pos = (unsigned)i;
                member_seen++;
            }
        }
        /* the schedule is what the test means: hosts at their top rung, members at rung 0 */
        CHECK_EQ(n_first, first_n);
        CHECK_EQ(n_top, 2 * HOSTS);
        CHECK_EQ(n_t2, HOSTS);
        CHECK_EQ(member_seen, 2);
        CHECK(last_first < first_other);
    }
    CHECK(moved > 50);   /* the rung-0 sends in a random order, not session order */
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* E5, review rev2nd184 M1: an armed blob is held past its retain_until
 * while a ladder of it runs (it is still matched, and expire leaves it), and
 * once every ladder has stopped it is released and expires as any other;
 * a blob armed with no running ladder is never pinned. */
static void test_pin(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[4096];
    chain ch;
    member m;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    make_T(0xb1);
    member_of(1, &m);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&h, &rec, 1, 4096, pt) == 0);
    upload(e, &m, T_id, pt, 4096);   /* retain_until 5000 */
    gz_tw_engine_set_tip(e, 4990, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    put_tx(&ch, T_raw, T_len, 4990);
    /* past retain_until, the ladder still running: held, and matched again */
    gz_tw_engine_set_tip(e, 5010, NULL);
    CHECK_EQ(gz_tw_engine_expire(e), 0);
    CHECK_EQ(gz_tw_engine_blobs(e), 1);
    CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 1);
    CHECK_EQ(sends_of(s, 5010, &ch, 1, &sends), 1);
    CHECK_EQ(gz_tw_sched_release(s, e), 0);   /* still running */
    /* the member's rung confirms and is buried: the ladder stops, the blob is released and expires */
    put_spend(&ch, T_id, 0, rec.ladder.rung[1], rec.ladder.rung_len[1], 5011);
    sends_of(s, 5017, &ch, 1, &sends);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_DONE);
    CHECK_EQ(gz_tw_engine_expire(e), 0);      /* not before it is released */
    CHECK_EQ(gz_tw_sched_release(s, e), 1);
    CHECK_EQ(gz_tw_sched_release(s, e), 0);   /* once */
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
    /* a blob whose only ladder is a bad record: not pinned, expires on time */
    e = new_engine();
    s = gz_tw_sched_new(6, 0);
    make_T(0xb2);
    ladder(&rec.ladder, 1, T_id, 0, 100000, 1, 0x77);   /* names T:0 as a payment output: still well formed */
    rec.ladder.spent_vout = 5;                         /* an output T does not have */
    CHECK(gz_tw_blob_build(&h, &rec, 1, 4096, pt) == 0);
    upload(e, &m, T_id, pt, 4096);
    gz_tw_engine_set_tip(e, 4990, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    gz_tw_engine_set_tip(e, 5001, NULL);
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* A blob under the locator that does not decrypt under SHA256(T), and a
 * blob with 50 ladders: neither sends anything; the member's still does. */
static void test_bad_blobs(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    static gz_tw_record_in rec[50];
    static uint8_t pt[65536];
    chain ch;
    member m, x, y;
    const gz_tw_send *sends;
    unsigned i;
    memset(&ch, 0, sizeof ch);
    make_T(0x91);
    member_of(1, &m);
    member_of(2, &x);
    member_of(3, &y);
    for (i = 0; i < 50; i++) {
        rec[i].kind = GZ_TW_KIND_LADDER;
        ladder(&rec[i].ladder, 1, T_id, 1, 20000, 1, 0x48);
    }
    CHECK(gz_tw_blob_build(&h, rec, 50, 65536, pt) == 0);
    upload(e, &x, T_id, pt, 65536);
    {
        uint8_t wrong[32];
        memset(wrong, 1, 32);
        memcpy(wrong, T_id, 16);   /* same locator, another key */
        upload(e, &y, wrong, pt, 65536);
    }
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 1, 65536, pt) == 0);
    upload(e, &m, T_id, pt, 65536);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    put_tx(&ch, T_raw, T_len, 700);
    CHECK_EQ(sends_of(s, 700, &ch, 1, &sends), 1);
    CHECK(memcmp(sends[0].session, m.pk, 32) == 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}


/* ------------------------------------------------------- the pin's bound
 *
 * 4.3, "The pin's bound" (D-muttower-4): past retain_until a running ladder
 * is held while its trigger is confirmed at h and the tip is at most h +
 * send_by_delta + GZ_TW_PIN_MARGIN, or until it has been unconfirmed, in the
 * mempool or nowhere, for GZ_TW_PIN_UNSEEN blocks (counted from the first
 * block it was found so, since its last confirmation); and no longer than
 * the blob's own bound from T: c + 2 (send_by_delta + GZ_TW_PIN_MARGIN), or
 * T unconfirmed for GZ_TW_PIN_UNSEEN blocks. Each case is run at its last held
 * block (still held, still broadcast on its trigger) and at the block after
 * (released, lapsed, nothing sent, expired). Then the honest scenarios: a
 * breach seen at retain_until with reorgs and a replaced-then-reconfirmed
 * trigger loses no broadcast at any block. */

static int held_is(void *ctx, uint64_t blob_id)
{
    (void)blob_id;
    return *(const int *)ctx;
}

/* One block as the program runs it: the tip, a tick, the release, the expiry. */
static size_t step(gz_tw_sched *s, gz_tw_engine *e, chain *ch, uint32_t tip, const gz_tw_send **sends)
{
    size_t n;
    gz_tw_engine_set_tip(e, tip, NULL);
    n = sends_of(s, tip, ch, tip, sends);
    gz_tw_sched_release(s, e);
    gz_tw_engine_expire(e);
    return n;
}

/* The member's blob on T (made by make_T(salt)): to_local of 8 rungs, and
 * with `pay` its payment ladder and the second stage on htlc_id; retain_until
 * 5000; armed at 4990. */
static void bound_setup(gz_tw_engine **e, gz_tw_sched **s, uint8_t salt, int pay, const uint8_t *htlc_raw,
                        size_t *htlc_len, uint8_t htlc_id[32], gz_tw_record_in rec[3])
{
    gz_tw_header h = {1, 121, 6};
    static uint8_t pt[4096];
    member m;
    *e = new_engine();
    *s = gz_tw_sched_new(6, 0);
    make_T(salt);
    member_of(1, &m);
    rec[0].kind = rec[1].kind = rec[2].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 8, 0x77);
    if (pay) {
        tw_in in;
        uint64_t v = 19000;
        memcpy(in.txid, T_id, 32);
        in.vout = 1;
        in.seq = 0xfffffffd;
        *htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, (uint8_t *)htlc_raw);
        tw_txid(htlc_raw, *htlc_len, htlc_id);
        ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x77);
        ladder(&rec[2].ladder, 2, htlc_id, 0, 19000, 4, 0x77);
    }
    CHECK(gz_tw_blob_build(&h, rec, pay ? 3 : 1, sizeof pt, pt) == 0);
    upload(*e, &m, T_id, pt, sizeof pt);
    gz_tw_engine_set_tip(*e, 4990, NULL);
    CHECK_EQ(gz_tw_sched_arm(*s, *e, T_raw, T_len), pay ? 3u : 1u);
}

/* Kills p04-unseen-short, p05-unseen-long (cases 1 and 6), p06-bound-no-sbd, p07-bound-long, p10-held-boundary
 * (case 2), p09-t2-never-own-trigger (case 3), p11-retain-ignored, p12-retain-boundary (case 5),
 * p32-blob-bound-once (case 1, confirmed at the last block), p45-held-not-reset, p49-expiry-entry-lost,
 * p56-due-entry-not-requeued (every case: released, then expired at once). */
static void test_pin_bound(void)
{
    const uint32_t sbd = 121, unseen_last = 4990 + GZ_TW_PIN_UNSEEN, conf_last = 4990 + sbd + GZ_TW_PIN_MARGIN;
    const uint32_t s_at = 5500, t2_last = s_at + sbd + GZ_TW_PIN_MARGIN;
    gz_tw_record_in rec[3];
    static uint8_t htlc[512];
    size_t htlc_len = 0, n, i;
    uint8_t htlc_id[32];
    const gz_tw_send *sends;
    unsigned after;
    CHECK_EQ(GZ_TW_PIN_UNSEEN, 2016);
    CHECK_EQ(GZ_TW_PIN_MARGIN, 2016);
    /* 1. T seen in the mempool at 4990 and gone at 4991: held through
     * 4990 + 2,016 (unconfirmed since 4990, the mempool counting as nowhere
     * does), broadcast at once when it comes back then; released after.
     * Back in the mempool at the last held block renews nothing (rev381b
     * M-a); confirmed there (after = 2), it is held on from c. */
    for (after = 0; after < 3; after++) {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        uint32_t tip, last = unseen_last + (after == 1);
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, (uint8_t)(0xe0 + after), 0, NULL, NULL, NULL, rec);
        put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
        CHECK_EQ(step(s, e, &ch, 4990, &sends), 1);
        put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);
        for (tip = 4991; tip < last; tip++) CHECK_EQ(step(s, e, &ch, tip, &sends), 0);
        CHECK_EQ(step(s, e, &ch, last, &sends), 0);
        if (after != 1) {
            CHECK(gz_tw_sched_busy(s));
            CHECK_EQ(gz_tw_engine_blobs(e), 1);
            CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
            /* back at the last held block: rung 0 at once */
            put_tx(&ch, T_raw, T_len, after == 2 ? last : GZ_TW_HEIGHT_MEMPOOL);
            n = step(s, e, &ch, last, &sends);
            CHECK_EQ(n, 1);
            CHECK(n == 1 && sends[0].rung == 0 && sends[0].record == 0);
            CHECK_EQ(gz_tw_engine_blobs(e), 1);
            /* the block after: in the mempool still, the tick sends and the blob is released;
             * confirmed, it is held on through c + 121 + 2,016 */
            CHECK_EQ(step(s, e, &ch, last + 1, &sends), 1);
            CHECK_EQ(gz_tw_engine_blobs(e), after == 2 ? 1u : 0u);
            CHECK_EQ(st(s, 0).stop, after == 2 ? GZ_TW_RUNNING : GZ_TW_STOP_LAPSED);
            if (after == 2) {
                n = step(s, e, &ch, last + sbd + GZ_TW_PIN_MARGIN, &sends);
                CHECK(n == 1 && sends[0].rung == 7);
                CHECK_EQ(gz_tw_engine_blobs(e), 1);
            }
        } else {
            CHECK(!gz_tw_sched_busy(s));
            CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_LAPSED);
            CHECK_EQ(gz_tw_engine_blobs(e), 0);
            /* it comes back a block later: nothing is sent, nothing is matched */
            put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
            CHECK_EQ(step(s, e, &ch, last + 1, &sends), 0);
            CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 0);
        }
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
    /* 2. T confirmed at 4990, its outpoint never spent: the top rung sent at
     * every block through 4990 + 121 + 2,016, then released */
    for (after = 0; after < 2; after++) {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        uint32_t tip, last = conf_last + after;
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, (uint8_t)(0xe2 + after), 0, NULL, NULL, NULL, rec);
        put_tx(&ch, T_raw, T_len, 4990);
        for (tip = 4990; tip < last; tip++) CHECK_EQ(step(s, e, &ch, tip, &sends), 1);
        n = step(s, e, &ch, last, &sends);
        if (!after) {
            CHECK_EQ(n, 1);
            CHECK(n == 1 && sends[0].rung == 7);
            CHECK(gz_tw_sched_busy(s));
            CHECK_EQ(gz_tw_engine_blobs(e), 1);
        } else {
            CHECK_EQ(n, 1);   /* the tick of this block still sends; the release follows it */
            CHECK(!gz_tw_sched_busy(s));
            CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_LAPSED);
            CHECK_EQ(gz_tw_engine_blobs(e), 0);
            CHECK_EQ(step(s, e, &ch, last + 1, &sends), 0);
        }
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
    /* 3. target 2: T at 4990, the host's HTLC transaction confirmed at 5500,
     * past retain_until, on the payment output: the second stage runs from s
     * and is held through 5500 + 121 + 2,016 (to_local is spent by the
     * member's rung meanwhile, so the second stage alone holds the blob) */
    for (after = 0; after < 2; after++) {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        uint32_t tip, last = t2_last + after;
        size_t t2 = 0;
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, (uint8_t)(0xe4 + after), 1, htlc, &htlc_len, htlc_id, rec);
        put_tx(&ch, T_raw, T_len, 4990);
        put_spend(&ch, T_id, 0, rec[0].ladder.rung[0], rec[0].ladder.rung_len[0], 4991);
        for (tip = 4990; tip < s_at; tip++) step(s, e, &ch, tip, &sends);
        CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_DONE);
        CHECK_EQ(st(s, 1).stop, GZ_TW_RUNNING);   /* the payment rung still out, well inside the bound */
        CHECK_EQ(st(s, 2).stop, GZ_TW_RUNNING);
        put_tx(&ch, htlc, htlc_len, s_at);
        put_spend(&ch, T_id, 1, htlc, htlc_len, s_at);
        for (tip = s_at; tip < last; tip++) {
            n = step(s, e, &ch, tip, &sends);
            CHECK_EQ(n, 1);
            for (i = 0; i < n; i++) t2 += sends[i].target == 2;
        }
        CHECK_EQ(t2, last - s_at);
        CHECK_EQ(st(s, 1).stop, GZ_TW_STOP_SECOND_STAGE);
        n = step(s, e, &ch, last, &sends);
        CHECK_EQ(n, 1);
        CHECK(n == 1 && sends[0].target == 2 && sends[0].rung == 3);
        if (!after) {
            CHECK(gz_tw_sched_busy(s));
            CHECK_EQ(gz_tw_engine_blobs(e), 1);
        } else {
            CHECK(!gz_tw_sched_busy(s));
            CHECK_EQ(st(s, 2).stop, GZ_TW_STOP_LAPSED);
            CHECK_EQ(gz_tw_engine_blobs(e), 0);
        }
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
    /* 4. the same blob, the HTLC transaction never appearing and the payment
     * output never spent: both run from T and are held through T's bound */
    for (after = 0; after < 2; after++) {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        uint32_t tip, last = conf_last + after;
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, (uint8_t)(0xe6 + after), 1, htlc, &htlc_len, htlc_id, rec);
        put_tx(&ch, T_raw, T_len, 4990);
        put_spend(&ch, T_id, 0, rec[0].ladder.rung[0], rec[0].ladder.rung_len[0], 4991);
        for (tip = 4990; tip < last; tip++) step(s, e, &ch, tip, &sends);
        n = step(s, e, &ch, last, &sends);
        CHECK_EQ(n, 1);   /* the payment rung, every block to the last */
        CHECK_EQ(gz_tw_engine_blobs(e), after ? 0u : 1u);
        CHECK_EQ(st(s, 1).stop, after ? GZ_TW_STOP_LAPSED : GZ_TW_RUNNING);
        CHECK_EQ(st(s, 2).stop, after ? GZ_TW_STOP_LAPSED : GZ_TW_RUNNING);
        if (!after) {
            /* the HTLC transaction confirms at the last held block: the second stage takes over */
            put_tx(&ch, htlc, htlc_len, last);
            put_spend(&ch, T_id, 1, htlc, htlc_len, last);
            CHECK_EQ(step(s, e, &ch, last + 1, &sends), 1);
            CHECK(sends[0].target == 2);
            CHECK_EQ(step(s, e, &ch, last + 1 + 2000, &sends), 1);
            CHECK_EQ(gz_tw_engine_blobs(e), 1);
        }
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
    /* 6. target 2 on its own unconfirmed trigger: T at 4990, the HTLC
     * transaction confirmed at 5500 (the payment ladder stops second_stage),
     * then reorganised out at 5600 and stuck in the mempool: the second stage
     * sends rung 0 at every block through 5600 + 2,016 and is released the
     * block after, well inside the blob's own bound (4990 + 2 (121 + 2,016)) */
    for (after = 0; after < 2; after++) {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        uint32_t tip, last = 5600 + GZ_TW_PIN_UNSEEN + after;
        size_t t2 = 0;
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, (uint8_t)(0x98 + after), 1, htlc, &htlc_len, htlc_id, rec);
        put_tx(&ch, T_raw, T_len, 4990);
        put_spend(&ch, T_id, 0, rec[0].ladder.rung[0], rec[0].ladder.rung_len[0], 4991);
        put_tx(&ch, htlc, htlc_len, s_at);
        put_spend(&ch, T_id, 1, htlc, htlc_len, s_at);
        for (tip = 4990; tip < 5600; tip += 10) step(s, e, &ch, tip, &sends);
        CHECK_EQ(st(s, 1).stop, GZ_TW_STOP_SECOND_STAGE);
        put_tx(&ch, htlc, htlc_len, GZ_TW_HEIGHT_MEMPOOL);
        for (tip = 5600; tip < last; tip++) {
            n = step(s, e, &ch, tip, &sends);
            if (n == 1 && sends[0].target == 2 && sends[0].rung == 0) t2++;
        }
        CHECK_EQ(t2, last - 5600);
        n = step(s, e, &ch, last, &sends);
        CHECK(n == 1 && sends[0].target == 2 && sends[0].rung == 0);
        CHECK_EQ(st(s, 2).stop, after ? GZ_TW_STOP_LAPSED : GZ_TW_RUNNING);
        CHECK_EQ(gz_tw_engine_blobs(e), after ? 0u : 1u);
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
    /* 5. retain_until never passed (a member that runs extends it): no bound
     * applies, whatever the trigger does */
    {
        gz_tw_engine *e;
        gz_tw_sched *s;
        chain ch;
        member m;
        uint8_t loc[16], sig[64];
        memset(&ch, 0, sizeof ch);
        bound_setup(&e, &s, 0xe8, 0, NULL, NULL, NULL, rec);
        member_of(1, &m);
        gz_tw_state_locator(T_id, loc);
        tws_extend(m.sk, tower_key, m.pk, loc, 9000, sig);
        CHECK_EQ(gz_tw_extend(e, m.pk, loc, 9000, sig, NULL), GZ_TW_OK);
        put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
        step(s, e, &ch, 4990, &sends);
        put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);
        step(s, e, &ch, 4991, &sends);
        step(s, e, &ch, 8999, &sends);
        CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
        CHECK_EQ(gz_tw_engine_blobs(e), 1);
        step(s, e, &ch, 9000, &sends);   /* at retain_until: kept (2.5) */
        CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
        CHECK_EQ(gz_tw_engine_blobs(e), 1);
        step(s, e, &ch, 9001, &sends);   /* retain_until past, the trigger unseen far longer than the bound */
        CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_LAPSED);
        CHECK_EQ(gz_tw_engine_blobs(e), 0);
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
}

/* A header naming an absurd send_by_delta (2^32 - 1) holds its blob only to
 * h + 52,560 + 2,016 (the cap, 2.5's floor on max_retention), not for ever. */
/* Kills p14-sbd-uncapped. */
static void test_pin_bound_cap(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 0xffffffffu, 6};
    gz_tw_record_in rec;
    static uint8_t pt[4096];
    chain ch;
    member x;
    const gz_tw_send *sends;
    const uint32_t last = 4990 + GZ_TW_PIN_SBD_CAP + GZ_TW_PIN_MARGIN;
    CHECK_EQ(GZ_TW_PIN_SBD_CAP, 52560);
    memset(&ch, 0, sizeof ch);
    make_T(0xee);
    member_of(50020, &x);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h, &rec, 1, sizeof pt, pt) == 0);
    upload(e, &x, T_id, pt, sizeof pt);
    gz_tw_engine_set_tip(e, 4990, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    put_tx(&ch, T_raw, T_len, 4990);
    CHECK_EQ(step(s, e, &ch, 4990, &sends), 1);
    CHECK_EQ(step(s, e, &ch, last, &sends), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 1);
    step(s, e, &ch, last + 1, &sends);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_LAPSED);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* The honest scenarios under the bound: a revoked state seen in the mempool
 * at retain_until (5000), replaced by a conflict at 5001 (seen nowhere), the
 * conflict reorganised out and T confirmed at 5001 + 2,016 (the block the
 * bound would release it at, unconfirmed since 5000, had it not confirmed); then a reorganisation of depth 6 (the proposed B)
 * moves T three blocks later, T is reorganised out to the mempool for two
 * blocks and confirmed again, and a reorganisation of depth 144 moves it 20
 * blocks later. At every block its ladder sends exactly one rung, the
 * schedule's counted from the current c (rung 0 in the mempool), it never
 * lapses, and the member's rung buried B deep stops it and releases the blob
 * as before. */
static void test_pin_bound_honest(void)
{
    gz_tw_engine *e;
    gz_tw_sched *s;
    gz_tw_record_in rec[3];
    chain ch;
    const gz_tw_send *sends;
    uint32_t tip, c, end;
    size_t n;
    int inmp = 0;
    memset(&ch, 0, sizeof ch);
    bound_setup(&e, &s, 0xea, 0, NULL, NULL, NULL, rec);
    gz_tw_engine_set_tip(e, 5000, NULL);
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
    CHECK_EQ(step(s, e, &ch, 5000, &sends), 1);
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);   /* replaced */
    for (tip = 5001; tip < 5001 + GZ_TW_PIN_UNSEEN; tip++) CHECK_EQ(step(s, e, &ch, tip, &sends), 0);
    c = 5001 + GZ_TW_PIN_UNSEEN;                     /* reconfirmed at the last held block */
    put_tx(&ch, T_raw, T_len, c);
    end = c + 400;
    for (tip = c; tip < end; tip++) {
        unsigned k, want = 0;
        const uint32_t base = 5001 + GZ_TW_PIN_UNSEEN;
        if (tip == base + 5) {
            c += 3;   /* depth 6: T three blocks later */
            put_tx(&ch, T_raw, T_len, c);
        } else if (tip == base + 40) {
            inmp = 1;   /* reorganised out */
            put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
        } else if (tip == base + 42) {
            inmp = 0;
            c = tip;   /* back in */
            put_tx(&ch, T_raw, T_len, c);
        } else if (tip == base + 170) {
            c += 20;   /* depth 144: T 20 blocks later, still below the tip */
            put_tx(&ch, T_raw, T_len, c);
        }
        if (!inmp)
            for (k = 0; k < 8; k++)
                if (c + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        n = step(s, e, &ch, tip, &sends);
        CHECK_EQ(n, 1);
        if (n == 1) CHECK_EQ(sends[0].rung, want);
        CHECK_EQ(st(s, 0).stop, GZ_TW_RUNNING);
        CHECK_EQ(gz_tw_engine_blobs(e), 1);
    }
    /* the member's top rung confirms and is buried: done, released, expired */
    put_spend(&ch, T_id, 0, rec[0].ladder.rung[7], rec[0].ladder.rung_len[7], end);
    for (n = 0; n < 5; n++) CHECK_EQ(step(s, e, &ch, end + (uint32_t)n, &sends), 0);
    step(s, e, &ch, end + 5, &sends);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_DONE);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* A transaction with n_pay + 1 outputs: 100,000 (to_local) then n_pay
 * payments of 20,000; spends salt:0. */
static uint8_t TN_raw[4096];
static size_t TN_len;
static uint8_t TN_id[32];
static void make_TN(uint8_t salt, unsigned n_pay)
{
    tw_in in;
    uint64_t v[25];
    unsigned i;
    memset(in.txid, salt, 32);
    in.vout = 0;
    in.seq = 0xffffffff;
    v[0] = 100000;
    for (i = 1; i <= n_pay; i++) v[i] = 20000;
    TN_len = tw_tx(3, &in, 1, v, n_pay + 1, 1, TN_raw);
    tw_txid(TN_raw, TN_len, TN_id);
}

/* A one-output transaction of 19,000 spending txid:vout (an HTLC transaction
 * when txid:vout is a payment output, or any transaction of its own). */
static size_t make_spend(const uint8_t txid[32], uint32_t vout, uint8_t tag, uint8_t *raw, uint8_t id[32])
{
    tw_in in;
    uint64_t v = 19000;
    size_t len;
    memcpy(in.txid, txid, 32);
    in.vout = vout;
    in.seq = 0xfffffffd;
    len = tw_tx(3, &in, 1, &v, 1, tag, raw);
    tw_txid(raw, len, id);
    return len;
}

/* The fixed origin of the pin's bound (review rev381a H2): a blob of a
 * to_local ladder and 24 payment / second-stage pairs (49 ladders, the most
 * a blob may hold), the honest member's own. T confirms at c = 4990, ten
 * blocks before retain_until (5000); the member's to_local rung wins at
 * once. The host's 24 HTLC transactions confirm one after another on the
 * honest schedule, the last at T's own bound (c + 121 + 2,016), the latest a
 * second stage is promised to be watched. Through c + 2 (121 + 2,016), the
 * blob's bound, every second stage sends exactly the rung its schedule
 * gives, counted from its own HTLC transaction, at every block (so each top
 * rung is out by its send-by date); nothing lapses and the blob is kept. One
 * block past, the blob is released, its ladders lapse and it expires. */
/* Kills p22-blob-bound-one-stage, p24-blob-bound-no-margin, p25-blob-bound-no-sbd, p31-blob-bound-boundary. */
static void test_pin_bound_pairs(void)
{
    gz_tw_engine *e;
    gz_tw_sched *s;
    gz_tw_header h = {1, 121, 6};
    static gz_tw_record_in rec[49];
    static uint8_t pt[32768], y_raw[24][256];
    size_t y_len[24];
    uint8_t y_id[24][32];
    uint32_t s_at[24], tip, wrong = 0, missing = 0, extra = 0;
    const uint32_t c = 4990, t_last = c + 121 + GZ_TW_PIN_MARGIN, ceiling = c + 2 * (121 + GZ_TW_PIN_MARGIN);
    chain ch;
    member m;
    const gz_tw_send *sends;
    size_t n, i;
    unsigned p;
    memset(&ch, 0, sizeof ch);
    e = new_engine();
    s = gz_tw_sched_new(6, 0);
    make_TN(0xf0, 24);
    member_of(1, &m);
    for (i = 0; i < 49; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, TN_id, 0, 100000, 8, 0x77);
    for (p = 0; p < 24; p++) {
        y_len[p] = make_spend(TN_id, p + 1, 0x48, y_raw[p], y_id[p]);
        ladder(&rec[1 + 2 * p].ladder, 1, TN_id, p + 1, 20000, 1, 0x77);
        ladder(&rec[2 + 2 * p].ladder, 2, y_id[p], 0, 19000, 4, 0x77);
        s_at[p] = c + (uint32_t)((p + 1) * (121 + GZ_TW_PIN_MARGIN) / 24);
    }
    CHECK_EQ(s_at[23], t_last);
    CHECK(gz_tw_blob_build(&h, rec, 49, sizeof pt, pt) == 0);
    upload(e, &m, TN_id, pt, sizeof pt);
    gz_tw_engine_set_tip(e, c, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, TN_raw, TN_len), 49);
    put_tx(&ch, TN_raw, TN_len, c);
    put_spend(&ch, TN_id, 0, rec[0].ladder.rung[0], rec[0].ladder.rung_len[0], c + 1);
    for (tip = c; tip <= ceiling; tip++) {
        unsigned seen[24] = {0};
        for (p = 0; p < 24; p++)
            if (tip == s_at[p]) {
                put_tx(&ch, y_raw[p], y_len[p], tip);
                put_spend(&ch, TN_id, p + 1, y_raw[p], y_len[p], tip);
            }
        n = step(s, e, &ch, tip, &sends);
        for (i = 0; i < n; i++) {
            if (sends[i].target != 2) continue;
            p = (sends[i].record - 2) / 2;
            if (p >= 24 || tip < s_at[p]) {
                extra++;
                continue;
            }
            seen[p]++;
            {
                unsigned k, want = 0;
                for (k = 0; k < 4; k++)
                    if (s_at[p] + gz_tw_lock(k, 4, 121, 6) <= tip + 1) want = k;
                if (sends[i].rung != want) wrong++;
            }
        }
        for (p = 0; p < 24; p++)
            if (tip >= s_at[p] && seen[p] != 1) missing++;
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(missing, 0);
    CHECK_EQ(extra, 0);
    /* at the bound: still held, the last second stage on its top rung */
    CHECK(gz_tw_sched_busy(s));
    CHECK_EQ(gz_tw_engine_blobs(e), 1);
    for (p = 0; p < 24; p++) CHECK_EQ(st(s, 2 + 2 * p).stop, GZ_TW_RUNNING);
    /* one block past: released */
    step(s, e, &ch, ceiling + 1, &sends);
    CHECK(!gz_tw_sched_busy(s));
    CHECK_EQ(st(s, 2 + 2 * 23).stop, GZ_TW_STOP_LAPSED);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    CHECK_EQ(step(s, e, &ch, ceiling + 2, &sends), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* A trigger that leaves the chain twice (reviews rev381a M3, rev381b M-b):
 * the time it may stay out of every block counts from its latest departure,
 * not its first. T in the mempool at 4990 and gone at 4991; confirmed again
 * at 6000; then reorganised out at 6100, to the mempool (way 0) or to
 * nowhere (way 1). Held through 6100 + 2,016 and broadcast; released the
 * block after. */
/* Kills p21-reseen-confirmed-kept, p26-blob-since-kept. */
static void test_pin_bound_reseen(void)
{
    unsigned way, after;
    for (way = 0; way < 2; way++)
        for (after = 0; after < 2; after++) {
            gz_tw_engine *e;
            gz_tw_sched *s;
            gz_tw_record_in rec[3];
            chain ch;
            const gz_tw_send *sends;
            const uint32_t last = 6100 + GZ_TW_PIN_UNSEEN + after;
            uint32_t tip;
            size_t n;
            memset(&ch, 0, sizeof ch);
            bound_setup(&e, &s, (uint8_t)(0x90 + 2 * way + after), 0, NULL, NULL, NULL, rec);
            put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
            step(s, e, &ch, 4990, &sends);
            put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);
            for (tip = 4991; tip < 6000; tip += 50) step(s, e, &ch, tip, &sends);
            put_tx(&ch, T_raw, T_len, 6000);
            for (tip = 6000; tip < 6100; tip += 10) step(s, e, &ch, tip, &sends);
            put_tx(&ch, T_raw, T_len, way == 0 ? GZ_TW_HEIGHT_MEMPOOL : GZ_TW_HEIGHT_NONE);
            for (tip = 6100; tip < last; tip += 50) step(s, e, &ch, tip, &sends);
            n = step(s, e, &ch, last, &sends);
            CHECK_EQ(n, way == 0 ? 1u : 0u);
            CHECK_EQ(st(s, 0).stop, after ? GZ_TW_STOP_LAPSED : GZ_TW_RUNNING);
            CHECK_EQ(gz_tw_engine_blobs(e), after ? 0u : 1u);
            gz_tw_sched_free(s);
            tws_engine_free(e);
        }
}

/* A blob armed before a restart is pinned in the store; after the restart
 * no scheduler holds it while its trigger is not seen again. It is held
 * through the start's tip + GZ_TW_PIN_UNSEEN (and while retain_until is not
 * past), and released the block after; a blob a scheduler holds is never
 * released this way. */
/* Kills p16-unheld-boundary, p17-unheld-ignores-held, p18-unheld-ignores-retain. Not listed: the extended pin's
 * re-entry into the expiry heap (`|| b->retain_until >= e->tip` dropped) is equivalent in outcome: the pin stays in
 * the queue of parked blobs, looked at each block, and is released at the same block. */
static void test_pin_bound_restart(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[4096];
    member m;
    int yes = 1, no = 0;
    const uint32_t start = 6000;
    make_T(0xec);
    member_of(1, &m);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, 1, 0x77);
    CHECK(gz_tw_blob_build(&h, &rec, 1, sizeof pt, pt) == 0);
    upload(e, &m, T_id, pt, sizeof pt);   /* retain_until 5000 */
    CHECK_EQ(gz_tw_engine_pin(e, 0, 1), 0);
    {
        member m2;
        member_of(2, &m2);
        upload_until(e, &m2, T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);   /* not past at the end */
        CHECK_EQ(gz_tw_engine_pin(e, 1, 1), 0);
    }
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 0);
    CHECK_EQ(gz_tw_engine_expire(e), 0);
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN + 1, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &yes), 0);   /* held by a scheduler */
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 1);
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 1);   /* the other, its retain_until not past, is kept */
    tws_engine_free(e);
    /* a pin past its retain_until whose retain_until is then extended (an extend of a pinned blob, 2.5) is not
     * released before the new date, and is at the block after it (the engine looks only at the blobs due) */
    e = new_engine();
    upload(e, &m, T_id, pt, sizeof pt);   /* retain_until 5000 */
    CHECK_EQ(gz_tw_engine_pin(e, 0, 1), 0);
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 0);
    CHECK_EQ(gz_tw_engine_expire(e), 0);   /* past retain_until, pinned */
    {
        uint8_t sig[64], loc[16];
        gz_tw_state_locator(T_id, loc);
        tws_extend(m.sk, tower_key, m.pk, loc, start + GZ_TW_PIN_UNSEEN + 100, sig);
        CHECK_EQ(gz_tw_extend(e, m.pk, loc, start + GZ_TW_PIN_UNSEEN + 100, sig, NULL), GZ_TW_OK);
    }
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN + 1, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 0);
    CHECK_EQ(gz_tw_engine_expire(e), 0);
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN + 100, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 0);
    CHECK_EQ(gz_tw_engine_expire(e), 0);
    gz_tw_engine_set_tip(e, start + GZ_TW_PIN_UNSEEN + 101, NULL);
    CHECK_EQ(gz_tw_engine_unpin_unheld(e, start, held_is, &no), 1);
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    tws_engine_free(e);
}

/* The engine's indexes (reviews rev381a M4 and P-b, rev381b M-4): 60
 * strangers' blobs under one locator, one session each, with retain_until
 * in a mixed order (5,000 + 37 i mod 60) and every seventh deleted first,
 * so blobs leave the locator's list from its middle, its head and its tail
 * in no particular order. At every block the locator still matches exactly
 * the blobs whose retain_until is not past, and a session finds its own blob
 * (a resend answers OK, not different_blob or a second store). */
/* Kills m05-locator-shared-across-sessions, m14d-expire-boundary. Not listed: a mutant that leaves a dropped blob's
 * next or prev link in place is equivalent in outcome (the dead blob stays in the locator's list, and every walk
 * of it skips a dead blob): a cost, not a wrong answer. */
static void test_index_paths(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[1024], ct[1024 + 16];
    uint8_t loc[16], hsh[32], sig[64];
    unsigned i;
    uint32_t tip, retain[60];
    int deleted[60];
    make_T(0xf1);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, T_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h, &rec, 1, sizeof pt, pt) == 0);
    gz_tw_state_seal(T_id, pt, sizeof pt, ct);
    gz_tw_state_locator(T_id, loc);
    gz_tw_sha256(ct, sizeof ct, hsh);
    for (i = 0; i < 60; i++) {
        member x;
        retain[i] = 5000 + (37 * i) % 60;
        deleted[i] = i % 7 == 3;
        member_of(52000 + i, &x);
        upload_until(e, &x, T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, retain[i]);
    }
    for (i = 0; i < 60; i++)
        if (deleted[i]) {
            member x;
            member_of(52000 + i, &x);
            tws_delete(x.sk, tower_key, x.pk, loc, sig);
            CHECK_EQ(gz_tw_delete(e, x.pk, loc, sig), GZ_TW_OK);
        }
    for (tip = 4999; tip <= 5061; tip++) {
        size_t want = 0;
        gz_tw_engine_set_tip(e, tip, NULL);
        gz_tw_engine_expire(e);
        for (i = 0; i < 60; i++)
            if (!deleted[i] && retain[i] >= tip) want++;
        CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), want);
        CHECK_EQ(gz_tw_engine_blobs(e), want);
        if (tip == 5030)
            for (i = 0; i < 60; i++) {
                member x;
                member_of(52000 + i, &x);
                tws_store(x.sk, loc, GZ_TW_BLOB_STATE, 5100, hsh, sig);
                /* its own blob, found by its session: a resend under a later retain_until extends it */
                if (!deleted[i] && retain[i] >= tip) {
                    CHECK_EQ(gz_tw_store(e, x.pk, GZ_TW_BLOB_STATE, loc, 5100, ct, sizeof ct, sig, NULL), GZ_TW_OK);
                    retain[i] = 5100;
                }
            }
    }
    tws_engine_free(e);
}

/* ------------------------------------------------------- hostile sessions
 *
 * The hostile cases (ctest hostile_tower_blobs runs only these): a session,
 * any host or stranger, uploads a blob built to make the tower broadcast
 * what 4.2 forbids, or to hold the tower's storage past retain_until. Each
 * asserts what is sent (nothing, or exactly the honest member's rung), what
 * is refused and why, and whether the blob is released to expire. */

/* Sends at every tip from `from` to `to` (T confirmed at `from`), summed. */
static size_t sends_over(gz_tw_sched *s, chain *ch, uint32_t from, uint32_t to)
{
    const gz_tw_send *sends;
    size_t n = 0;
    uint32_t tip;
    for (tip = from; tip <= to; tip++) n += sends_of(s, tip, ch, tip, &sends);
    return n;
}

/* Mutant m10: ladders that pass every structure check but not the fee rules
 * of 4.2 (BIP 125 rules 3 and 4, E8): rung 1 pays no more fee than rung 0, a
 * rung pays out more than the output it spends, and a ladder names an output
 * T does not have. Armed, each would be broadcast at every block through its
 * locks; the tower refuses all three when it arms (the cheap checks on every
 * blob), sends nothing at any height, and lets the blob expire on time. */
static void test_hostile_fees_at_arm(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[3];
    static uint8_t pt[4096], flat[256], over[256], none[256];
    chain ch;
    member x;
    size_t i;
    memset(&ch, 0, sizeof ch);
    make_T(0xc1);
    member_of(50001, &x);
    for (i = 0; i < 3; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    /* to_local: rung 1 pays exactly rung 0's fee (200 sat), at its 2.2 lock */
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 2, 0x48);
    rec[0].ladder.rung_len[1] = (uint32_t)tw_rung(T_id, 0, gz_tw_lock(1, 2, 121, 6), 100000 - 200, flat);
    rec[0].ladder.rung[1] = flat;
    /* the payment output (20,000): its one rung pays out 25,000 */
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x48);
    rec[1].ladder.rung_len[0] = (uint32_t)tw_rung(T_id, 1, 0xfffffffd, 25000, over);
    rec[1].ladder.rung[0] = over;
    /* T:5, an output T does not have, spent by its own rung */
    ladder(&rec[2].ladder, 0, T_id, 5, 1000, 1, 0x48);
    rec[2].ladder.rung_len[0] = (uint32_t)tw_rung(T_id, 5, 0xfffffffd, 800, none);
    rec[2].ladder.rung[0] = none;
    for (i = 0; i < 3; i++) CHECK_EQ(gz_tw_check_structure(&rec[i].ladder, T_id), GZ_TW_CHECK_OK);
    CHECK(gz_tw_blob_build(&h, rec, 3, sizeof pt, pt) == 0);
    upload(e, &x, T_id, pt, sizeof pt);
    gz_tw_engine_set_tip(e, 4000, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    CHECK_EQ(gz_tw_sched_count(s), 3);
    for (i = 0; i < 3; i++) CHECK_EQ(st(s, i).stop, GZ_TW_STOP_BAD_RECORD);
    CHECK_EQ(st(s, 0).check, GZ_TW_CHECK_FEE);
    CHECK_EQ(st(s, 1).check, GZ_TW_CHECK_FEE);
    CHECK_EQ(st(s, 2).check, GZ_TW_CHECK_NO_OUTPUT);
    /* T in the mempool, then confirmed: nothing at any height, past every lock */
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
    CHECK_EQ(sends_over(s, &ch, 3999, 3999), 0);
    put_tx(&ch, T_raw, T_len, 4000);
    CHECK_EQ(sends_over(s, &ch, 4000, 4200), 0);
    CHECK(!gz_tw_sched_busy(s));
    /* never held: it expires at its retain_until like any blob */
    CHECK_EQ(gz_tw_sched_release(s, e), 0);
    gz_tw_engine_set_tip(e, 5001, NULL);
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Mutant m11: a ladder naming T:0 whose rungs spend another transaction's
 * output 0 (a victim's coin, same vout), and one whose rung 0 is right but
 * whose rung 1 spends that coin. The tower must never broadcast a spend of
 * an outpoint the record does not name: both are refused when armed, for
 * their outpoint, and nothing is sent at any height. */
static void test_hostile_rung_spends_other(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[4096];
    uint8_t victim[32];
    chain ch;
    member x;
    size_t i;
    memset(&ch, 0, sizeof ch);
    make_T(0xc2);
    member_of(50002, &x);
    memset(victim, 0xee, 32);
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, victim, 0, 100000, 2, 0x48);   /* rungs on victim:0 ... */
    memcpy(rec[0].ladder.spent_txid, T_id, 32);              /* ... named as T:0 */
    {
        gz_tw_ladder other;
        ladder(&rec[1].ladder, 1, T_id, 1, 20000, 2, 0x48);
        ladder(&other, 1, victim, 1, 20000, 2, 0x48);
        rec[1].ladder.rung[1] = other.rung[1];               /* rung 1 alone spends victim:1 */
        rec[1].ladder.rung_len[1] = other.rung_len[1];
    }
    for (i = 0; i < 2; i++) CHECK_EQ(gz_tw_check_structure(&rec[i].ladder, T_id), GZ_TW_CHECK_OUTPOINT);
    CHECK(gz_tw_blob_build(&h, rec, 2, sizeof pt, pt) == 0);
    upload(e, &x, T_id, pt, sizeof pt);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(st(s, i).stop, GZ_TW_STOP_BAD_RECORD);
        CHECK_EQ(st(s, i).check, GZ_TW_CHECK_OUTPOINT);
    }
    put_tx(&ch, T_raw, T_len, 1000);
    CHECK_EQ(sends_over(s, &ch, 1000, 1200), 0);
    CHECK(!gz_tw_sched_busy(s));
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Mutant m17: a session stores, under T's state locator, a blob of the
 * backup kind whose bytes are a state blob sealed under T (ladders on T's
 * outputs paying its own script), so sidestepping the session's fixed state
 * size. Only state blobs are watched (4.2): it is never matched or armed and
 * nothing of it is sent, while the honest member's state blob under the same
 * locator is armed and its rung is the only send. */
static void test_hostile_backup_as_state(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[4096];
    chain ch;
    member m, x;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    make_T(0xc3);
    member_of(1, &m);
    member_of(50003, &x);
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x48);
    ladder(&rec[1].ladder, 1, T_id, 1, 20000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h, rec, 2, sizeof pt, pt) == 0);
    upload_kind(e, &x, T_id, pt, sizeof pt, 1024, GZ_TW_BLOB_BACKUP);   /* 4,096 bytes on a 1,024 session */
    CHECK_EQ(gz_tw_engine_blobs(e), 1);
    CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 0);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    CHECK_EQ(gz_tw_sched_count(s), 0);
    put_tx(&ch, T_raw, T_len, 1000);
    CHECK_EQ(sends_over(s, &ch, 1000, 1010), 0);
    /* the member's own state blob under the same locator: armed, and the only one sent */
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 1, sizeof pt, pt) == 0);
    upload(e, &m, T_id, pt, sizeof pt);
    CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    CHECK_EQ(sends_of(s, 1011, &ch, 1, &sends), 1);
    CHECK(memcmp(sends[0].session, m.pk, 32) == 0);
    CHECK_EQ(sends[0].tx_len, rec[0].ladder.rung_len[0]);
    CHECK(memcmp(sends[0].tx, rec[0].ladder.rung[0], rec[0].ladder.rung_len[0]) == 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Mutant m29: two whole blobs that are bad records (4.2, E8): one with no
 * header first, one with 50 ladders. Each is refused as a whole when it is
 * armed (record 0xffff, bad_record, reason "empty"), before any block: the
 * tower is not busy with them, holds neither, sends nothing at any height,
 * keeps that verdict, and both expire at their retain_until. */
static void test_hostile_bad_whole_blob(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    static gz_tw_record_in rec[50];
    static uint8_t pt[65536];
    chain ch;
    member x, y;
    unsigned i;
    memset(&ch, 0, sizeof ch);
    make_T(0xc4);
    member_of(50004, &x);
    member_of(50005, &y);
    for (i = 0; i < 50; i++) {
        rec[i].kind = GZ_TW_KIND_LADDER;
        ladder(&rec[i].ladder, 1, T_id, 1, 20000, 1, 0x48);
    }
    CHECK(gz_tw_blob_build(&h, rec, 50, sizeof pt, pt) == 0);
    upload(e, &x, T_id, pt, sizeof pt);                   /* 50 ladders: one too many */
    CHECK(gz_tw_blob_build(&h, rec, 1, sizeof pt, pt) == 0);
    pt[0] = GZ_TW_KIND_LADDER;                            /* the header record is not first */
    upload(e, &y, T_id, pt, sizeof pt);
    gz_tw_engine_set_tip(e, 4000, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    CHECK_EQ(gz_tw_sched_count(s), 2);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(st(s, i).record, 0xffff);
        CHECK_EQ(st(s, i).stop, GZ_TW_STOP_BAD_RECORD);
        CHECK_EQ(st(s, i).check, GZ_TW_CHECK_EMPTY);
    }
    CHECK(!gz_tw_sched_busy(s));
    CHECK_EQ(gz_tw_sched_release(s, e), 0);
    put_tx(&ch, T_raw, T_len, 4000);
    CHECK_EQ(sends_over(s, &ch, 4000, 4150), 0);
    for (i = 0; i < 2; i++) {
        CHECK_EQ(st(s, i).stop, GZ_TW_STOP_BAD_RECORD);
        CHECK_EQ(st(s, i).check, GZ_TW_CHECK_EMPTY);
    }
    gz_tw_engine_set_tip(e, 5001, NULL);
    CHECK_EQ(gz_tw_engine_expire(e), 2);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Mutant m30: a payment ladder with its second stage (target 2 on the
 * host's HTLC transaction). The payment output is taken otherwise, by the
 * member's own payout or by a third party, and buried: the HTLC transaction
 * can no longer appear, so the second stage stops with the same reason at
 * once, the tower is no longer busy, and the blob is released and expires
 * at its retain_until instead of being held for ever (E5). This is 2.2's
 * order only; a stranger's blob in another order was held for ever until
 * fix round 1 of PR #381 (test_hostile_held_for_ever). */
/* Kills p03-pair-stop-ignored, p53-pair-propagation-off (the second stage stops at the same block). */
static void test_hostile_second_stage_orphaned(void)
{
    unsigned c;
    for (c = 0; c < 2; c++) {
        gz_tw_engine *e = new_engine();
        gz_tw_sched *s = gz_tw_sched_new(6, 0);
        gz_tw_header h = {1, 121, 6};
        gz_tw_record_in rec[2];
        static uint8_t pt[4096], htlc[512], taker[512];
        size_t htlc_len, taker_len;
        uint8_t htlc_id[32];
        chain ch;
        member m;
        memset(&ch, 0, sizeof ch);
        make_T((uint8_t)(0xc5 + c));
        member_of(1, &m);
        {
            tw_in in;
            uint64_t v = 19000;
            memcpy(in.txid, T_id, 32);
            in.vout = 1;
            in.seq = 0xfffffffd;
            htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, htlc);
            tw_txid(htlc, htlc_len, htlc_id);
        }
        rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
        ladder(&rec[0].ladder, 1, T_id, 1, 20000, 1, 0x77);
        ladder(&rec[1].ladder, 2, htlc_id, 0, 19000, 1, 0x77);
        CHECK(gz_tw_blob_build(&h, rec, 2, sizeof pt, pt) == 0);
        upload(e, &m, T_id, pt, sizeof pt);
        gz_tw_engine_set_tip(e, 4000, NULL);
        CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 2);
        put_tx(&ch, T_raw, T_len, 4000);
        CHECK_EQ(sends_over(s, &ch, 4000, 4000), 1);   /* the payment rung; the second stage waits */
        {
            /* c = 0: the member's payout script (0x77), c = 1: a third party's (0x48) */
            tw_in in;
            uint64_t v = 19500;
            memcpy(in.txid, T_id, 32);
            in.vout = 1;
            in.seq = 0;
            taker_len = tw_tx(3, &in, 1, &v, 1, c == 0 ? 0x77 : 0x48, taker);
            put_spend(&ch, T_id, 1, taker, taker_len, 4001);
        }
        CHECK_EQ(sends_over(s, &ch, 4001, 4006), 0);
        CHECK_EQ(st(s, 0).stop, c == 0 ? GZ_TW_STOP_MEMBER : GZ_TW_STOP_OTHER);
        CHECK_EQ(st(s, 1).stop, st(s, 0).stop);
        CHECK(!gz_tw_sched_busy(s));
        CHECK_EQ(gz_tw_sched_release(s, e), 1);
        gz_tw_engine_set_tip(e, 5001, NULL);
        CHECK_EQ(gz_tw_engine_expire(e), 1);
        CHECK_EQ(gz_tw_engine_blobs(e), 0);
        gz_tw_sched_free(s);
        tws_engine_free(e);
    }
}

/* Reviews rev381a H1 and rev381b H1: a stranger's blob that the tower would
 * hold for ever past retain_until, filling its storage. Each variant is
 * stored by a stranger under a transaction T it does not own (arm on store),
 * retain_until 5000, next to an honest member's blob on another transaction
 * (retain_until 9900, its trigger not yet seen). The tip runs block by block
 * from 4000 to HOLD_END, past retain_until and the pin's bound, with the
 * scheduler, the release and the expiry run at every block as the program
 * runs them. At the end the stranger's blob is released and expired, the
 * tower is not busy, storage is back to the honest blob's alone, nothing of
 * the stranger's is sent, and the honest blob is still held, matched and
 * sent at once when its own trigger confirms.
 *   0: a lone target-2 ladder on a txid that never appears;
 *   1: target 2 placed before its payment ladder, the payment output taken
 *      by a third party and buried;
 *   2: a target-0 ladder whose trigger is seen in the mempool and then
 *      replaced, never seen again (unconfirmed from the mempool on);
 *   3: target 2 after a payment ladder that fails its checks (bad_record),
 *      its HTLC transaction never appearing;
 *   4: target 2 right after a to_local ladder (not a payment ladder), the
 *      to_local output never spent;
 *   5: a target-0 ladder whose trigger stays in the tower node's mempool
 *      for ever (a stranger's own stuck transaction, or anyone's; rev381b M-a);
 *   6: a payment ladder on a confirmed T, its second stage naming as its
 *      HTLC transaction an unrelated transaction stuck in the mempool;
 *   7: a target-0 ladder whose trigger is in the mempool 500 blocks out of
 *      every 2,000 and gone in between (rebroadcast after each eviction);
 *   8: a payment ladder and its second stage on a T seen in the mempool and
 *      then gone, the second stage naming an unrelated transaction that
 *      confirms at 5,900, after T has been unconfirmed for 1,900 blocks.
 * Variants 0, 1 and 4 break 2.2's order: their second stage is a bad_record
 * when armed (4.2), so variants 0 and 1 are never held and expire at
 * retain_until; the others are held by a running ladder and released
 * exactly at the pin's bound (4.3), the block after their last: a trigger
 * unconfirmed, in the mempool or nowhere, counts from the first block it was
 * found so; and no second stage holds a blob past its T's bound. */
#define HOLD_END 9200u   /* retain_until 5000, plus twice 2,016 and a send_by_delta of 121, with room */
/* Kills p01-order-unchecked, p02-order-any-ladder (variants 0, 1, 4); p08-mempool-held-for-ever (6);
 * p27-blob-since-renewed, p28-blob-unconfirmed-short, p29-blob-unconfirmed-long,
 * p37-blob-bound-unconfirmed-ignored (8); p13-lapse-sends-on, p15-bound-never, p34-lapse-unmarked,
 * p35-lapsed-kept-pinned (every held variant). */
static void hostile_hold(unsigned which)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[4096], hon_raw[512], htlc[512], taker[512], ghost[32];
    size_t hon_len, htlc_len, taker_len, nrec = 0;
    uint8_t hon_id[32], htlc_id[32];
    uint64_t honest_bytes;
    chain ch;
    member m, x;
    const gz_tw_send *sends;
    uint32_t tip;
    size_t n, i, stranger_sends_late = 0;
    uint32_t gone_at = 0;
    /* the block it is gone at: retain_until + 1 when never held; else the bound's last + 1 */
    static const uint32_t want_gone[9] = {5001,
                                          5001,
                                          4000 + GZ_TW_PIN_UNSEEN + 1,
                                          4000 + 121 + GZ_TW_PIN_MARGIN + 1,
                                          4000 + 121 + GZ_TW_PIN_MARGIN + 1,
                                          4000 + GZ_TW_PIN_UNSEEN + 1,
                                          4000 + 121 + GZ_TW_PIN_MARGIN + 1,
                                          4000 + GZ_TW_PIN_UNSEEN + 1,
                                          4000 + GZ_TW_PIN_UNSEEN + 1};
    static uint8_t stuck_raw[256];
    size_t stuck_len = 0;
    uint8_t stuck_id[32];
    memset(&ch, 0, sizeof ch);
    member_of(1, &m);
    member_of(50010 + which, &x);
    /* the honest member's blob: to_local of its own revoked state, not yet seen */
    make_T((uint8_t)(0xd0 + which));
    memcpy(hon_raw, T_raw, T_len);
    hon_len = T_len;
    memcpy(hon_id, T_id, 32);
    rec[0].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, hon_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 1, sizeof pt, pt) == 0);
    upload_until(e, &m, hon_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    honest_bytes = gz_tw_engine_bytes(e);
    /* the stranger's blob on T */
    make_T((uint8_t)(0xd8 + which));
    memset(ghost, 0xab, 32);
    {
        uint8_t coin[32];
        memset(coin, 0x5a, 32);   /* someone else's coin */
        stuck_len = make_spend(coin, 3, 0x50, stuck_raw, stuck_id);
    }
    {
        tw_in in;
        uint64_t v = 19000;
        memcpy(in.txid, T_id, 32);
        in.vout = 1;
        in.seq = 0xfffffffd;
        htlc_len = tw_tx(3, &in, 1, &v, 1, 0x48, htlc);
        tw_txid(htlc, htlc_len, htlc_id);
    }
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    if (which == 0) {
        ladder(&rec[nrec++].ladder, 2, ghost, 0, 19000, 1, 0x48);
    } else if (which == 1) {
        ladder(&rec[nrec++].ladder, 2, htlc_id, 0, 19000, 1, 0x48);
        ladder(&rec[nrec++].ladder, 1, T_id, 1, 20000, 1, 0x48);
    } else if (which == 2) {
        ladder(&rec[nrec++].ladder, 0, T_id, 0, 100000, 8, 0x48);
    } else if (which == 3) {
        ladder(&rec[nrec].ladder, 1, T_id, 1, 20000, 1, 0x48);
        rec[nrec++].ladder.spent_vout = 5;   /* an output T does not have: a bad record */
        ladder(&rec[nrec++].ladder, 2, ghost, 0, 19000, 1, 0x48);
    } else if (which == 4) {
        ladder(&rec[nrec++].ladder, 0, T_id, 0, 100000, 1, 0x48);
        ladder(&rec[nrec++].ladder, 2, ghost, 0, 19000, 1, 0x48);
    } else if (which == 5 || which == 7) {
        ladder(&rec[nrec++].ladder, 0, T_id, 0, 100000, 8, 0x48);
    } else {
        ladder(&rec[nrec++].ladder, 1, T_id, 1, 20000, 1, 0x48);
        ladder(&rec[nrec++].ladder, 2, stuck_id, 0, 19000, 1, 0x48);
    }
    CHECK(gz_tw_blob_build(&h, rec, nrec, sizeof pt, pt) == 0);
    upload_until(e, &x, T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    CHECK_EQ(gz_tw_engine_blobs(e), 2);
    CHECK(gz_tw_engine_bytes(e) > honest_bytes);
    /* T seen at 4000 (the mempool for variants 2, 5, 7 and 8, a block otherwise): armed on store */
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, T_raw, T_len, which == 2 || which == 5 || which == 7 || which == 8 ? GZ_TW_HEIGHT_MEMPOOL : 4000);
    if (which == 6) put_tx(&ch, stuck_raw, stuck_len, GZ_TW_HEIGHT_MEMPOOL);
    gz_tw_sched_arm(s, e, T_raw, T_len);
    /* the second stage out of 2.2's order: refused when armed, for its order */
    if (which == 0 || which == 1 || which == 4) {
        size_t k = which == 0 || which == 1 ? 0 : 1;
        CHECK_EQ(st(s, k).target, 2);
        CHECK_EQ(st(s, k).stop, GZ_TW_STOP_BAD_RECORD);
        CHECK_EQ(st(s, k).check, GZ_TW_CHECK_ORDER);
    }
    for (tip = 4000; tip <= HOLD_END; tip++) {
        if ((which == 2 || which == 8) && tip == 4001) put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);   /* replaced */
        if (which == 7 && (tip - 4000) % 2000 == 0) put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
        if (which == 7 && (tip - 4000) % 2000 == 500) put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);
        if (which == 8 && tip == 5900) put_tx(&ch, stuck_raw, stuck_len, 5900);
        if (which == 1 && tip == 4001) {
            tw_in in;
            uint64_t v = 19500;
            memcpy(in.txid, T_id, 32);
            in.vout = 1;
            in.seq = 0;
            taker_len = tw_tx(3, &in, 1, &v, 1, 0x50, taker);   /* a third party's script */
            put_spend(&ch, T_id, 1, taker, taker_len, 4001);
        }
        gz_tw_engine_set_tip(e, tip, NULL);
        n = sends_of(s, tip, &ch, tip, &sends);
        if (tip + 100 > HOLD_END)
            for (i = 0; i < n; i++)
                if (memcmp(sends[i].session, x.pk, 32) == 0) stranger_sends_late++;
        gz_tw_sched_release(s, e);
        gz_tw_engine_expire(e);
        if (!gone_at && gz_tw_engine_blobs(e) == 1) gone_at = tip;
    }
    CHECK_EQ(gone_at, want_gone[which]);
    CHECK(!gz_tw_sched_busy(s));
    CHECK_EQ(stranger_sends_late, 0);
    CHECK_EQ(gz_tw_engine_match(e, T_id, NULL, NULL), 0);
    CHECK_EQ(gz_tw_engine_blobs(e), 1);
    CHECK_EQ(gz_tw_engine_bytes(e), honest_bytes);
    /* the honest blob is untouched: matched, armed, and its rung 0 sent at once on confirmation */
    CHECK_EQ(gz_tw_engine_match(e, hon_id, NULL, NULL), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, hon_raw, hon_len), 1);
    put_tx(&ch, hon_raw, hon_len, HOLD_END + 1);
    gz_tw_engine_set_tip(e, HOLD_END + 1, NULL);
    n = sends_of(s, HOLD_END + 1, &ch, 1, &sends);
    CHECK_EQ(n, 1);
    if (n == 1) {
        CHECK(memcmp(sends[0].session, m.pk, 32) == 0);
        CHECK_EQ(sends[0].rung, 0);
    }
    CHECK(gz_tw_sched_busy(s));
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

static void test_hostile_held_for_ever(void)
{
    unsigned w;
    for (w = 0; w < 9; w++) hostile_hold(w);
}

/* Review rev381a H2: a stranger's blob of a payment ladder on T and 24
 * pairs, each second stage naming a transaction of the stranger's own (its
 * rungs never confirm), confirmed one after another, each at the last block
 * the one before holds the blob. Per ladder, each confirmation started a new
 * bound: held to 57,426 with a send_by_delta of 121, and to 1,368,401 (about
 * 26 years) with one at the cap. The bound is the blob's, from T's own
 * confirmation c: gone at c + 2 (min(send_by_delta, 52,560) + 2,016) + 1,
 * storage back to the honest member's blob alone (retain_until 9,900) and
 * that blob still matched then, when the bound falls before 9,900; nothing
 * of the stranger's sent after the block past the bound. sbd_cap 0: send_by_delta 121,
 * every block run; 1: send_by_delta 2^32 - 1, run at each confirmation and
 * around the bound (every height is read again at each pass, E5). */
/* bad_pay (review rev381b M-2): no to_local, and every payment ladder names
 * an output T lacks, so it is a bad_record when armed while its second stage
 * (which needs only a payment ladder that parses before it) runs: only
 * second stages run, and the blob's bound must still apply to them (with it
 * computed for targets 0 and 1 alone, the chain held the blob to 57,426). */
/* Kills p23-blob-bound-long, p30-blob-bound-ignored, p33-pass-not-counted, p38-blob-bound-first-stages-only,
 * p57-lapse-not-own-records (every one of the blob's 49 ladders lapses). */
static void hostile_chain(int sbd_cap, int bad_pay)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, sbd_cap ? 0xffffffffu : 121u, 6};
    static gz_tw_record_in rec[49];
    static uint8_t pt[32768], hpt[4096], y_raw[24][256];
    size_t y_len[24], n, i;
    uint8_t y_id[24][32], hon_id[32];
    uint32_t y_at[24], tip, gone_at = 0, stranger_late = 0;
    uint64_t bytes_gone = 0;
    size_t honest_gone = 0;
    const uint32_t c = 4000, sbd = sbd_cap ? GZ_TW_PIN_SBD_CAP : 121u;
    const uint32_t ceiling = c + 2 * (sbd + GZ_TW_PIN_MARGIN);
    uint64_t honest_bytes;
    chain ch;
    member m, x;
    const gz_tw_send *sends;
    unsigned p;
    memset(&ch, 0, sizeof ch);
    member_of(1, &m);
    member_of(bad_pay ? 50032u : sbd_cap ? 50031u : 50030u, &x);
    /* the honest member's blob on its own T, retain_until 9,900, not yet seen */
    make_T(bad_pay ? 0x74 : sbd_cap ? 0x71 : 0x70);
    memcpy(hon_id, T_id, 32);
    {
        gz_tw_header hh = {1, 121, 6};
        rec[0].kind = GZ_TW_KIND_LADDER;
        ladder(&rec[0].ladder, 0, hon_id, 0, 100000, 8, 0x77);
        CHECK(gz_tw_blob_build(&hh, rec, 1, sizeof hpt, hpt) == 0);
        upload_until(e, &m, hon_id, hpt, sizeof hpt, sizeof hpt, GZ_TW_BLOB_STATE, 9900);
    }
    honest_bytes = gz_tw_engine_bytes(e);
    /* the stranger's: T with 24 payment outputs, 24 pairs */
    make_TN(bad_pay ? 0x75 : sbd_cap ? 0x73 : 0x72, 24);
    for (i = 0; i < 49; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, TN_id, 0, 100000, 1, 0x48);
    for (p = 0; p < 24; p++) {
        uint8_t coin[32];
        size_t at = bad_pay ? 2 * p : 1 + 2 * p;
        memset(coin, (bad_pay ? 0x60 : 0x30) + p, 32);   /* the stranger's own coins */
        y_len[p] = make_spend(coin, 0, 0x48, y_raw[p], y_id[p]);
        ladder(&rec[at].ladder, 1, TN_id, p + 1, 20000, 1, 0x48);
        if (bad_pay) rec[at].ladder.spent_vout = 30 + p;   /* an output TN lacks: a bad_record when armed */
        ladder(&rec[at + 1].ladder, 2, y_id[p], 0, 19000, 1, 0x48);
        y_at[p] = c + (p + 1) * (sbd + GZ_TW_PIN_MARGIN);   /* the last block the one before holds */
    }
    CHECK(gz_tw_blob_build(&h, rec, bad_pay ? 48 : 49, sizeof pt, pt) == 0);
    upload_until(e, &x, TN_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    gz_tw_engine_set_tip(e, c, NULL);
    put_tx(&ch, TN_raw, TN_len, c);
    CHECK_EQ(gz_tw_sched_arm(s, e, TN_raw, TN_len), bad_pay ? 24u : 49u);
    if (bad_pay)
        for (p = 0; p < 24; p++) {
            CHECK_EQ(st(s, gz_tw_sched_count(s) - 48 + 2 * p).stop, GZ_TW_STOP_BAD_RECORD);
            CHECK_EQ(st(s, gz_tw_sched_count(s) - 47 + 2 * p).stop, GZ_TW_RUNNING);
        }
    tip = c;
    for (;;) {
        for (p = 0; p < 24; p++)
            if (tip == y_at[p]) put_tx(&ch, y_raw[p], y_len[p], tip);
        gz_tw_engine_set_tip(e, tip, NULL);
        n = sends_of(s, tip, &ch, tip, &sends);
        if (tip > ceiling + 1)   /* the tick of the block past the bound still sends; the release follows it */
            for (i = 0; i < n; i++)
                if (memcmp(sends[i].session, x.pk, 32) == 0) stranger_late++;
        gz_tw_sched_release(s, e);
        gz_tw_engine_expire(e);
        if (!gone_at && gz_tw_engine_match(e, TN_id, NULL, NULL) == 0) {
            gone_at = tip;
            bytes_gone = gz_tw_engine_bytes(e);
            honest_gone = gz_tw_engine_match(e, hon_id, NULL, NULL);
        }
        if (tip >= y_at[23] + sbd + GZ_TW_PIN_MARGIN + 1) break;
        if (!sbd_cap || tip + 1 == ceiling || tip == ceiling) {
            tip++;
        } else {
            /* the next confirmation, or the block before the bound */
            uint32_t next = y_at[23] + sbd + GZ_TW_PIN_MARGIN + 1;
            for (p = 0; p < 24; p++)
                if (y_at[p] > tip && y_at[p] < next) next = y_at[p];
            if (tip < ceiling - 1 && next > ceiling - 1) next = ceiling - 1;
            tip = next;
        }
        if (!sbd_cap && tip > ceiling + 1) {
            /* past the bound, the confirmations alone */
            uint32_t next = y_at[23] + sbd + GZ_TW_PIN_MARGIN + 1;
            for (p = 0; p < 24; p++)
                if (y_at[p] >= tip && y_at[p] < next) next = y_at[p];
            tip = next;
        }
    }
    CHECK_EQ(gone_at, ceiling + 1);
    CHECK_EQ(stranger_late, 0);
    CHECK(!gz_tw_sched_busy(s));
    if (gone_at <= 9900) {
        CHECK_EQ(bytes_gone, honest_bytes);   /* when it went: the honest blob alone, still matched */
        CHECK_EQ(honest_gone, 1);
    } else {
        CHECK_EQ(bytes_gone, 0);   /* the honest blob's retain_until (9,900) passed long before */
        CHECK_EQ(honest_gone, 0);
    }
    CHECK_EQ(gz_tw_engine_match(e, TN_id, NULL, NULL), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Review rev381a L3: 2.2's order asks for a WELL-FORMED payment ladder right
 * before a second stage. A payment ladder whose record does not parse (its
 * rung count is 0; its target byte still says payment) followed by a second
 * stage on a transaction that never appears: the payment ladder is a
 * bad_record for its rungs, the second stage for its order, nothing is
 * held or sent, and the blob expires at its retain_until. */
/* Kills p36-order-ill-formed-pair. */
static void test_hostile_order_after_unparsed(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    gz_tw_record_in rec[2];
    static uint8_t pt[4096], ghost[32];
    chain ch;
    member x;
    size_t q;
    memset(&ch, 0, sizeof ch);
    make_T(0xc8);
    member_of(50040, &x);
    memset(ghost, 0xac, 32);
    rec[0].kind = rec[1].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 1, T_id, 1, 20000, 1, 0x48);
    ladder(&rec[1].ladder, 2, ghost, 0, 19000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h, rec, 2, sizeof pt, pt) == 0);
    for (q = 0; q + 37 < sizeof pt && memcmp(pt + q, T_id, 32) != 0; q++) {}
    CHECK(q + 37 < sizeof pt && pt[q - 1] == GZ_TW_TARGET_PAYMENT && pt[q + 36] == 1);
    pt[q + 36] = 0;   /* the payment ladder's rung count */
    upload(e, &x, T_id, pt, sizeof pt);
    gz_tw_engine_set_tip(e, 4000, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 0);
    CHECK_EQ(gz_tw_sched_count(s), 2);
    CHECK_EQ(st(s, 0).stop, GZ_TW_STOP_BAD_RECORD);
    CHECK_EQ(st(s, 0).check, GZ_TW_CHECK_RUNG_PARSE);
    CHECK_EQ(st(s, 1).stop, GZ_TW_STOP_BAD_RECORD);
    CHECK_EQ(st(s, 1).check, GZ_TW_CHECK_ORDER);
    CHECK(!gz_tw_sched_busy(s));
    put_tx(&ch, T_raw, T_len, 4000);
    CHECK_EQ(sends_over(s, &ch, 4000, 4010), 0);
    CHECK_EQ(gz_tw_sched_release(s, e), 0);
    gz_tw_engine_set_tip(e, 5001, NULL);
    CHECK_EQ(gz_tw_engine_expire(e), 1);
    CHECK_EQ(gz_tw_engine_blobs(e), 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

static void test_hostile_chained_second_stages(void)
{
    hostile_chain(0, 0);
    hostile_chain(1, 0);
    hostile_chain(0, 1);   /* only second stages run (rev381b M-2): gone at 8,275, not 57,426 */
}

/* Review rev381a M2: 4,000 strangers' blobs of 24 ladders each (96,000
 * records), all under one T that is seen in the mempool at 4,000 and then
 * replaced, lapse at the same block. An honest member's blob on its own T,
 * confirmed at 5,990, is climbing its ladder meanwhile. The release of all
 * of them takes one pass (it took one pass over every record per blob:
 * about 4 s here), so the scheduler's release costs about what a release
 * with none lapsing costs (one pass over the records): under 50 ms plus 20
 * times that, which holds under valgrind too, against the thousands of times
 * more a pass per blob costs. (The engine's expiry that follows is timed
 * apart from this: it is main's, untouched here.) The honest ladder sends exactly the rung its schedule gives at
 * the lapse block and the blocks around it. */
#define MASS 4000u
static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static void test_hostile_mass_release(void)
{
    gz_tw_engine *e;
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h = {1, 121, 6};
    static gz_tw_record_in rec[24];
    static uint8_t pt[4096], hpt[4096], hon_raw[512];
    size_t hon_len, n, i, r;
    uint8_t hon_id[32];
    const uint32_t hc = 5990, lapse = 4000 + GZ_TW_PIN_UNSEEN + 1;
    uint32_t tip, wrong = 0;
    double worst = 0, base = 0;
    chain ch;
    member m;
    const gz_tw_send *sends;
    gz_tw_terms t;
    memset(&ch, 0, sizeof ch);
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 100;
    t.max_retention = 10000;
    t.storage_budget = 1ull << 34;
    t.max_sessions_per_addr = 100000;
    t.max_sessions_per_prefix = 100000;
    t.empty_session_expiry = 144;
    e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_tw_engine_set_tip(e, 10, NULL);
    member_of(1, &m);
    make_T(0x7a);
    memcpy(hon_raw, T_raw, T_len);
    hon_len = T_len;
    memcpy(hon_id, T_id, 32);
    rec[0].kind = GZ_TW_KIND_LADDER;
    ladder(&rec[0].ladder, 0, hon_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&h, rec, 1, sizeof hpt, hpt) == 0);
    upload_until(e, &m, hon_id, hpt, sizeof hpt, sizeof hpt, GZ_TW_BLOB_STATE, 9900);
    make_T(0x7b);
    for (i = 0; i < 24; i++) {
        rec[i].kind = GZ_TW_KIND_LADDER;
        ladder(&rec[i].ladder, 0, T_id, 0, 100000, 1, 0x48);
    }
    CHECK(gz_tw_blob_build(&h, rec, 24, sizeof pt, pt) == 0);
    for (i = 0; i < MASS; i++) {
        member x;
        member_of(60000u + (unsigned)i, &x);
        upload_until(e, &x, T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    }
    CHECK_EQ(gz_tw_engine_blobs(e), MASS + 1);
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_MEMPOOL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), MASS * 24);
    CHECK_EQ(gz_tw_sched_arm(s, e, hon_raw, hon_len), 1);
    step(s, e, &ch, 4000, &sends);
    put_tx(&ch, T_raw, T_len, GZ_TW_HEIGHT_NONE);   /* replaced */
    step(s, e, &ch, 4001, &sends);
    put_tx(&ch, hon_raw, hon_len, hc);
    for (tip = lapse - 3; tip <= lapse + 3; tip++) {
        unsigned k, want = 0;
        double t0;
        gz_tw_engine_set_tip(e, tip, NULL);
        n = sends_of(s, tip, &ch, tip, &sends);
        for (k = 0; k < 8; k++)
            if (hc + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        if (n != 1 || memcmp(sends[0].session, m.pk, 32) != 0 || sends[0].rung != want) wrong++;
        t0 = now_ms();
        r = gz_tw_sched_release(s, e);
        t0 = now_ms() - t0;
        gz_tw_engine_expire(e);
        if (r) {
            if (t0 > worst) worst = t0;   /* the mass release */
        } else if (t0 > base) {
            base = t0;
        }
        if (tip == lapse - 1) CHECK_EQ(gz_tw_engine_blobs(e), MASS + 1);
        if (tip == lapse) CHECK_EQ(gz_tw_engine_blobs(e), 1);
    }
    CHECK_EQ(wrong, 0);
    if (worst >= 50.0 + 20.0 * base || getenv("GZ_TW_TIMES"))
        fprintf(stderr, "mass release: %.1f ms, a release with none lapsing: %.1f ms\n", worst, base);
    CHECK(worst < 50.0 + 20.0 * base);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

static int holds_cb(void *c, uint64_t blob_id)
{
    return gz_tw_sched_holds(c, blob_id);
}

/* One block as the program runs it, with the restart's bound (since 0). */
static size_t step_unheld(gz_tw_sched *s, gz_tw_engine *e, chain *ch, uint32_t tip, const gz_tw_send **sends)
{
    size_t n;
    gz_tw_engine_set_tip(e, tip, NULL);
    n = sends_of(s, tip, ch, tip, sends);
    gz_tw_sched_release(s, e);
    gz_tw_engine_unpin_unheld(e, 0, holds_cb, s);
    gz_tw_engine_expire(e);
    return n;
}

/* Review rev381a M4 and rev381b M-1, and their re-checks rev381e and rev381f
 * H-1: one block's work is capped (11, "The work per block"), and the cap's
 * places go in rounds by network prefix (the /24 or /48 the admission quotas
 * count), then by session within a prefix, each the least recently served
 * first; only within one session does the send-by date order its ladders
 * (a confirmed trigger before one in the mempool, then the nearest date).
 * Cap 8, at block 4,000, eight prefixes, so every prefix gets exactly one
 * place a block:
 * - prefix 1, the honest member: a to_local ladder on its T (send_by_delta
 *   121: send-by 4,121) and another blob of the same session on a second T
 *   (send-by 4,000 + 52,560): its place goes to the nearer, the to_local,
 *   with the rung its schedule gives, at every block;
 * - prefix 2, 20 strangers' sessions, one ladder each (send-by 56,560): one
 *   place a block, to the session served least recently, so each of the 20
 *   is served exactly once in any 20 blocks running;
 * - prefix 3, one stranger's session of 24 ladders on a T confirmed at 3,990
 *   with a send_by_delta of 1 (overdue): one place, not 24 and not first;
 * - prefix 4, one stranger's session with a ladder on a T in the mempool
 *   (send_by_delta 1) and one on a confirmed T (send-by 56,560): its place
 *   goes to the confirmed one;
 * - prefixes 5 to 8, one stranger's session each, overdue: one place each.
 * With the default cap, all 52 are sent. A ladder the cap leaves waiting
 * still has its bound counted every block: the 24 ladders and the four
 * overdue ones are released at 3,990 + 1 + 2,016 + 1, the mempool ladder
 * (never served) at 4,000 + 2,016 + 1. Each block runs the restart's bound
 * too (gz_tw_engine_unpin_unheld), which asks the scheduler, in O(1),
 * whether it holds each parked blob: the 20 strangers' blobs, past
 * retain_until (5,000) but within their bound, are kept throughout. */
/* Kills p39-cap-ignored, p41-cap-far-first, p42-cap-mempool-first, p43-cap-session-best-last, p44-holds-never,
 * p55-session-number-per-blob, f01-prefix-rounds-off, f02-rounds-by-session-only, f06-session-not-restamped,
 * f07-session-stamp-ignored, f08-session-newest-first, f15-prefix-unknown, f16-prefix-number-per-session,
 * f17-prefix-rank-across-prefixes, f20-session-ladders-mixed, f21-round-ignored, f22-session-prefix-zero,
 * f23-places-left-unserved, e01-blob-prefix-none. */
static void test_hostile_cap_order(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header hn = {1, 121, 6}, hf = {1, GZ_TW_PIN_SBD_CAP, 6}, h1 = {1, 1, 0};
    static gz_tw_record_in rec[24];
    static uint8_t pt[4096], th_raw[512], th2_raw[512], ta_raw[512], tc_raw[512], td_raw[512], te_raw[512];
    size_t th_len, th2_len, ta_len, tc_len, td_len, te_len, i, n;
    uint8_t th_id[32], th2_id[32], ta_id[32], tc_id[32], td_id[32], te_id[32], tb_id[32];
    uint64_t near_id = 0, cd_id = 0;
    unsigned a_served[20];
    member m, b, c, o[4], a[20];
    chain ch;
    const gz_tw_send *sends;
    uint32_t tip;
    memset(&ch, 0, sizeof ch);
    memset(a_served, 0, sizeof a_served);
    member_of(1, &m);
    member_of(51100, &b);
    member_of(51101, &c);
    for (i = 0; i < 4; i++) member_of(51200u + (unsigned)i, &o[i]);
    for (i = 0; i < 24; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    /* prefix 1: the honest member's two blobs */
    pfx_[0] = 1;
    make_T(0xb1);
    memcpy(th_raw, T_raw, T_len);
    th_len = T_len;
    memcpy(th_id, T_id, 32);
    ladder(&rec[0].ladder, 0, th_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&hn, rec, 1, sizeof pt, pt) == 0);
    upload_until(e, &m, th_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    near_id = gz_tw_engine_blobs(e) - 1;
    make_T(0xb2);
    memcpy(th2_raw, T_raw, T_len);
    th2_len = T_len;
    memcpy(th2_id, T_id, 32);
    ladder(&rec[0].ladder, 0, th2_id, 0, 100000, 1, 0x77);
    CHECK(gz_tw_blob_build(&hf, rec, 1, sizeof pt, pt) == 0);
    upload_until(e, &m, th2_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    /* prefix 2: 20 strangers, far send-by dates */
    pfx_[0] = 2;
    make_T(0xb3);
    memcpy(ta_raw, T_raw, T_len);
    ta_len = T_len;
    memcpy(ta_id, T_id, 32);
    ladder(&rec[0].ladder, 0, ta_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&hf, rec, 1, sizeof pt, pt) == 0);
    for (i = 0; i < 20; i++) {
        member_of(51000u + (unsigned)i, &a[i]);
        upload_until(e, &a[i], ta_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    }
    /* prefix 3: one stranger, 24 ladders, overdue */
    pfx_[0] = 3;
    make_TN(0xb4, 24);
    memcpy(tb_id, TN_id, 32);
    for (i = 0; i < 24; i++) ladder(&rec[i].ladder, 1, tb_id, (uint32_t)i + 1, 20000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, rec, 24, sizeof pt, pt) == 0);
    upload_until(e, &b, tb_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    /* prefix 4: one stranger, a ladder on a trigger in the mempool and one on a confirmed T, far */
    pfx_[0] = 4;
    make_T(0xb5);
    memcpy(tc_raw, T_raw, T_len);
    tc_len = T_len;
    memcpy(tc_id, T_id, 32);
    ladder(&rec[0].ladder, 0, tc_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, rec, 1, sizeof pt, pt) == 0);
    upload_until(e, &c, tc_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    make_T(0xb6);
    memcpy(td_raw, T_raw, T_len);
    td_len = T_len;
    memcpy(td_id, T_id, 32);
    ladder(&rec[0].ladder, 0, td_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&hf, rec, 1, sizeof pt, pt) == 0);
    upload_until(e, &c, td_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    cd_id = gz_tw_engine_blobs(e) - 1;
    /* prefixes 5 to 8: one overdue stranger each */
    make_T(0xb7);
    memcpy(te_raw, T_raw, T_len);
    te_len = T_len;
    memcpy(te_id, T_id, 32);
    ladder(&rec[0].ladder, 0, te_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, rec, 1, sizeof pt, pt) == 0);
    for (i = 0; i < 4; i++) {
        pfx_[0] = (uint8_t)(5 + i);
        upload_until(e, &o[i], te_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 5000);
    }
    memset(pfx_, 0, sizeof pfx_);
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, th_raw, th_len, 4000);
    put_tx(&ch, th2_raw, th2_len, 4000);
    put_tx(&ch, ta_raw, ta_len, 4000);
    put_tx(&ch, TN_raw, TN_len, 3990);
    put_tx(&ch, tc_raw, tc_len, GZ_TW_HEIGHT_MEMPOOL);
    put_tx(&ch, td_raw, td_len, 4000);
    put_tx(&ch, te_raw, te_len, 3990);
    CHECK_EQ(gz_tw_sched_arm(s, e, th_raw, th_len), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, th2_raw, th2_len), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, ta_raw, ta_len), 20);
    CHECK_EQ(gz_tw_sched_arm(s, e, TN_raw, TN_len), 24);
    CHECK_EQ(gz_tw_sched_arm(s, e, tc_raw, tc_len), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, td_raw, td_len), 1);
    CHECK_EQ(gz_tw_sched_arm(s, e, te_raw, te_len), 4);
    gz_tw_sched_set_cap(s, 8);
    for (tip = 4000; tip <= 4039; tip++) {
        size_t hon = 0, hon_near = 0, nb = 0, nc = 0, nc_conf = 0, na = 0, no[4] = {0, 0, 0, 0};
        unsigned k, want = 0;
        n = step_unheld(s, e, &ch, tip, &sends);
        CHECK_EQ(n, 8);
        for (k = 0; k < 8; k++)
            if (4000 + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        for (i = 0; i < n; i++) {
            size_t q;
            if (memcmp(sends[i].session, m.pk, 32) == 0) {
                hon++;
                if (sends[i].blob_id == near_id) {
                    hon_near++;
                    CHECK_EQ(sends[i].rung, want);
                }
                continue;
            }
            if (memcmp(sends[i].session, b.pk, 32) == 0) {
                nb++;
                continue;
            }
            if (memcmp(sends[i].session, c.pk, 32) == 0) {
                nc++;
                if (sends[i].blob_id == cd_id) nc_conf++;
                continue;
            }
            for (q = 0; q < 4; q++)
                if (memcmp(sends[i].session, o[q].pk, 32) == 0) no[q]++;
            for (q = 0; q < 20; q++)
                if (memcmp(sends[i].session, a[q].pk, 32) == 0) {
                    na++;
                    a_served[q]++;
                }
        }
        CHECK_EQ(hon, 1);
        CHECK_EQ(hon_near, 1);
        CHECK_EQ(nb, 1);
        CHECK_EQ(nc, 1);
        CHECK_EQ(nc_conf, 1);
        CHECK_EQ(na, 1);
        for (i = 0; i < 4; i++) CHECK_EQ(no[i], 1);
        if (tip == 4019 || tip == 4039) {
            /* the 20 sessions of prefix 2 in turn: each once in every 20 blocks */
            for (i = 0; i < 20; i++) CHECK_EQ(a_served[i], tip == 4019 ? 1 : 2);
        }
    }
    /* the default cap serves every one */
    gz_tw_sched_set_cap(s, 0);
    CHECK_EQ(step_unheld(s, e, &ch, 4040, &sends), 52);
    gz_tw_sched_set_cap(s, 8);
    /* bounds count for the ladders left waiting too */
    step_unheld(s, e, &ch, 6007, &sends);
    CHECK_EQ(gz_tw_engine_match(e, tb_id, NULL, NULL), 1);
    CHECK_EQ(gz_tw_engine_match(e, te_id, NULL, NULL), 4);
    step_unheld(s, e, &ch, 6008, &sends);
    CHECK_EQ(gz_tw_engine_match(e, tb_id, NULL, NULL), 0);
    CHECK_EQ(gz_tw_engine_match(e, te_id, NULL, NULL), 0);
    step_unheld(s, e, &ch, 6016, &sends);
    CHECK_EQ(gz_tw_engine_match(e, tc_id, NULL, NULL), 1);
    step_unheld(s, e, &ch, 6017, &sends);
    CHECK_EQ(gz_tw_engine_match(e, tc_id, NULL, NULL), 0);
    CHECK_EQ(gz_tw_engine_match(e, th_id, NULL, NULL), 1);
    CHECK_EQ(gz_tw_engine_match(e, ta_id, NULL, NULL), 20);   /* past retain_until, held by the scheduler */
    CHECK(gz_tw_sched_holds(s, near_id + 2));
    CHECK(!gz_tw_sched_holds(s, near_id + 22));   /* the 24 ladders' blob, released */
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Reviews rev381e and rev381f H-1: no stranger buys the cap. A stranger's
 * session, its send-by date and its trigger cost no coins, so none of them
 * may rank one ladder over another's across prefixes. Cap 8, every stranger
 * ladder overdue (send_by_delta 1 on a T confirmed at 3,990), the honest
 * member's to_local (send_by_delta 121) confirmed at 4,000; at each block
 * the honest rung sent must be the one its schedule gives. The bounds of
 * 11, "The work per block", with C the cap, P the prefixes with a ladder in
 * flight and S the sessions in flight in the member's prefix:
 * (a) 16 strangers' prefixes of 4 sessions each, the member alone in its
 *     own: P = 17 > C, so the member's prefix gets a place at least once in
 *     every ceil(P / C) = 3 blocks (each block the C prefixes served least
 *     recently get one): over 120 blocks, never 3 running without it;
 * (b) 7 strangers' prefixes of 20 sessions each: P = 8 = C, so every prefix
 *     gets a place at every block: the member at each of 120;
 * (c) the member shares its prefix with 20 strangers' sessions, and 3 other
 *     prefixes hold 10 each: P = 4, so its prefix gets at least floor(C / P)
 *     = 2 places a block, served to its S = 21 sessions in turn: the member
 *     at least once in every ceil(S / 2) = 11 blocks.
 * Kills f03-prefix-stamp-ignored, f04-prefix-newest-first, f05-prefix-not-restamped. */
static void cap_prefix_case(unsigned np, unsigned per, unsigned shared, unsigned bound)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header hn = {1, 121, 6}, h1 = {1, 1, 0};
    gz_tw_record_in rec;
    static uint8_t pt[1024], th_raw[512], ts_raw[512];
    size_t th_len, ts_len, n, i;
    uint8_t th_id[32], ts_id[32];
    unsigned p, q, gap = 0, worst = 0, served = 0;
    member m;
    chain ch;
    const gz_tw_send *sends;
    uint32_t tip;
    memset(&ch, 0, sizeof ch);
    rec.kind = GZ_TW_KIND_LADDER;
    member_of(1, &m);
    make_T(0xc1);
    memcpy(th_raw, T_raw, T_len);
    th_len = T_len;
    memcpy(th_id, T_id, 32);
    ladder(&rec.ladder, 0, th_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&hn, &rec, 1, sizeof pt, pt) == 0);
    pfx_[0] = 0xaa;
    upload_until(e, &m, th_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    make_T(0xc2);
    memcpy(ts_raw, T_raw, T_len);
    ts_len = T_len;
    memcpy(ts_id, T_id, 32);
    ladder(&rec.ladder, 0, ts_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, &rec, 1, sizeof pt, pt) == 0);
    for (q = 0; q < shared; q++) {   /* the member's own prefix */
        member x;
        member_of(70000u + q, &x);
        upload_until(e, &x, ts_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    }
    for (p = 0; p < np; p++)
        for (q = 0; q < per; q++) {
            member x;
            member_of(71000u + p * 100u + q, &x);
            pfx_[0] = (uint8_t)(0x10 + p);
            upload_until(e, &x, ts_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
        }
    memset(pfx_, 0, sizeof pfx_);
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, ts_raw, ts_len, 3990);
    put_tx(&ch, th_raw, th_len, 4000);
    CHECK_EQ(gz_tw_sched_arm(s, e, ts_raw, ts_len), shared + np * per);
    CHECK_EQ(gz_tw_sched_arm(s, e, th_raw, th_len), 1);
    gz_tw_sched_set_cap(s, 8);
    for (tip = 4000; tip < 4120; tip++) {
        unsigned k, want = 0, hon = 0;
        n = step_unheld(s, e, &ch, tip, &sends);
        CHECK_EQ(n, 8);
        for (k = 0; k < 8; k++)
            if (4000 + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        for (i = 0; i < n; i++)
            if (memcmp(sends[i].session, m.pk, 32) == 0) {
                hon++;
                CHECK_EQ(sends[i].rung, want);
            }
        CHECK(hon <= 1);
        gap = hon ? 0 : gap + 1;
        served += hon;
        if (gap > worst) worst = gap;
    }
    if (worst >= bound) fprintf(stderr, "cap by prefix: %u blocks running without the member (bound %u)\n", worst, bound);
    CHECK(worst < bound);   /* served at least once in every `bound` blocks */
    CHECK(served >= 120 / bound);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

static void test_hostile_cap_prefixes(void)
{
    cap_prefix_case(16, 4, 0, 3);
    cap_prefix_case(7, 20, 0, 1);
    cap_prefix_case(3, 10, 20, 11);
}

/* Review rev381e M-1: the cap is per block, as 11 says, not per tick: the
 * program ticks again whenever a watched mempool transaction changes, which
 * a stranger controls. Cap 8, 13 sessions in 13 prefixes, each with one
 * ladder in flight: block 4,000's first tick serves 8; a second and a third
 * tick at 4,000 (two mempool polls) serve none; block 4,001 serves 8 again,
 * the 5 left waiting at 4,000 among them; a prefix first seen waits its
 * turn. Kills f11-cap-per-tick, f12-places-not-counted,
 * f13-places-never-renewed, f14-block-not-noted, f18-new-prefix-first. */
static void test_hostile_cap_per_block(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h1 = {1, 1, 0};
    gz_tw_record_in rec;
    static uint8_t pt[1024];
    uint8_t got[13];
    size_t n, i, q;
    member x[13];
    chain ch;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    memset(got, 0, sizeof got);
    rec.kind = GZ_TW_KIND_LADDER;
    make_T(0xc5);
    ladder(&rec.ladder, 0, T_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, &rec, 1, sizeof pt, pt) == 0);
    for (q = 0; q < 13; q++) {
        member_of(72000u + (unsigned)q, &x[q]);
        pfx_[0] = (uint8_t)(0x20 + q);
        upload_until(e, &x[q], T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    }
    memset(pfx_, 0, sizeof pfx_);
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, T_raw, T_len, 3990);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 13);
    gz_tw_sched_set_cap(s, 8);
    n = sends_of(s, 4000, &ch, 1, &sends);
    CHECK_EQ(n, 8);
    for (i = 0; i < n; i++)
        for (q = 0; q < 13; q++)
            if (memcmp(sends[i].session, x[q].pk, 32) == 0) got[q] = 1;
    CHECK_EQ(sends_of(s, 4000, &ch, 2, &sends), 0);
    CHECK_EQ(sends_of(s, 4000, &ch, 3, &sends), 0);
    n = sends_of(s, 4001, &ch, 4, &sends);
    CHECK_EQ(n, 8);
    for (i = 0; i < n; i++)
        for (q = 0; q < 13; q++)
            if (memcmp(sends[i].session, x[q].pk, 32) == 0 && !got[q]) got[q] = 2;
    for (q = 0; q < 13; q++) CHECK(got[q] != 0);   /* the 5 left waiting went first at 4,001 */
    /* a reorganisation to a lower tip is a new block: its own places */
    CHECK_EQ(sends_of(s, 4000, &ch, 5, &sends), 8);
    /* a prefix first seen waits behind every one seen before it: a 14th session in a 14th prefix, armed
       now, gets no place at 4,001 (the 13 had theirs at 4,000 and 4,000 again, the 8 served longest ago go
       first) and one at 4,002 */
    pfx_[0] = 0x2d;
    member_of(72013u, &x[0]);
    upload_until(e, &x[0], T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    memset(pfx_, 0, sizeof pfx_);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
    n = sends_of(s, 4001, &ch, 6, &sends);
    CHECK_EQ(n, 8);
    for (i = 0; i < n; i++) CHECK(memcmp(sends[i].session, x[0].pk, 32) != 0);
    n = sends_of(s, 4002, &ch, 7, &sends);
    for (i = 0, q = 0; i < n; i++)
        if (memcmp(sends[i].session, x[0].pk, 32) == 0) q++;
    CHECK_EQ(q, 1);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Within a prefix (11): its places go one per session in each round, the
 * session served least recently first, however many ladders a session
 * holds, and a session first seen waits behind those seen before it. One
 * prefix, cap 3: a stranger's session of 24 overdue ladders and two
 * sessions of one ladder each get one place each at every block (4,000 to
 * 4,001); a fourth session armed at 4,002 gets none there (the three seen
 * before it go first) and one at 4,003, where one of the others waits. And
 * a cut round's places rotate: cap 8, three prefixes of four sessions each
 * (8 = 2 rounds of 3, then 2 places for 3 prefixes): over 30 blocks each
 * prefix gets 3 places at exactly 20 blocks and 2 at the other 10. Kills
 * p40-cap-round-robin-off, f09-session-rounds-off-in-prefix,
 * f10-restamp-in-any-order, f19-new-session-first. */
static void test_hostile_cap_sessions(void)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header h1 = {1, 1, 0};
    static gz_tw_record_in rec[24];
    static uint8_t pt[4096];
    size_t n, i, q;
    unsigned three[3] = {0, 0, 0};
    member big, one[3], r[12];
    chain ch;
    const gz_tw_send *sends;
    uint32_t tip;
    memset(&ch, 0, sizeof ch);
    for (i = 0; i < 24; i++) rec[i].kind = GZ_TW_KIND_LADDER;
    make_TN(0xc7, 24);
    for (i = 0; i < 24; i++) ladder(&rec[i].ladder, 1, TN_id, (uint32_t)i + 1, 20000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, rec, 24, sizeof pt, pt) == 0);
    pfx_[0] = 0x40;
    member_of(73000u, &big);
    upload_until(e, &big, TN_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    /* the one-ladder sessions on a T of their own, armed after the big session's (blobs under one locator
       are armed newest first): the big session is the one served longest ago */
    make_T(0xcb);
    ladder(&rec[0].ladder, 0, T_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&h1, rec, 1, sizeof pt, pt) == 0);
    for (q = 0; q < 2; q++) {
        member_of(73001u + (unsigned)q, &one[q]);
        upload_until(e, &one[q], T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    }
    gz_tw_engine_set_tip(e, 4000, NULL);
    put_tx(&ch, TN_raw, TN_len, 3990);
    put_tx(&ch, T_raw, T_len, 3990);
    CHECK_EQ(gz_tw_sched_arm(s, e, TN_raw, TN_len), 24);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 2);
    gz_tw_sched_set_cap(s, 3);
    for (tip = 4000; tip <= 4003; tip++) {
        size_t nb = 0, n1[3] = {0, 0, 0};
        if (tip == 4002) {
            member_of(73003u, &one[2]);
            upload_until(e, &one[2], T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
            CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 1);
        }
        n = sends_of(s, tip, &ch, tip, &sends);
        CHECK_EQ(n, 3);
        for (i = 0; i < n; i++) {
            if (memcmp(sends[i].session, big.pk, 32) == 0) nb++;
            for (q = 0; q < 3; q++)
                if (memcmp(sends[i].session, one[q].pk, 32) == 0) n1[q]++;
        }
        if (tip < 4003) {
            CHECK_EQ(nb, 1);
            CHECK_EQ(n1[0], 1);
            CHECK_EQ(n1[1], 1);
            CHECK_EQ(n1[2], 0);
        } else {
            CHECK_EQ(n1[2], 1);   /* the newcomer, one block late */
            CHECK_EQ(nb + n1[0] + n1[1], 2);
        }
    }
    gz_tw_sched_free(s);
    tws_engine_free(e);
    /* a cut round's places rotate */
    e = new_engine();
    s = gz_tw_sched_new(6, 0);
    for (q = 0; q < 12; q++) {
        member_of(73100u + (unsigned)q, &r[q]);
        pfx_[0] = (uint8_t)(0x50 + q / 4);
        upload_until(e, &r[q], T_id, pt, sizeof pt, sizeof pt, GZ_TW_BLOB_STATE, 9900);
    }
    memset(pfx_, 0, sizeof pfx_);
    gz_tw_engine_set_tip(e, 4000, NULL);
    CHECK_EQ(gz_tw_sched_arm(s, e, T_raw, T_len), 12);
    gz_tw_sched_set_cap(s, 8);
    for (tip = 4000; tip < 4030; tip++) {
        size_t np[3] = {0, 0, 0};
        n = sends_of(s, tip, &ch, tip, &sends);
        CHECK_EQ(n, 8);
        for (i = 0; i < n; i++)
            for (q = 0; q < 12; q++)
                if (memcmp(sends[i].session, r[q].pk, 32) == 0) np[q / 4]++;
        for (q = 0; q < 3; q++) {
            CHECK(np[q] == 2 || np[q] == 3);
            if (np[q] == 3) three[q]++;
        }
    }
    for (q = 0; q < 3; q++) CHECK_EQ(three[q], 20);
    gz_tw_sched_free(s);
    tws_engine_free(e);
}

/* Reviews rev381e and rev381f H-1, at the scale of the attack: N strangers'
 * ladders (4,352, 20,000; 100,000 in ctest hostile_tower_overdue), one per
 * session, spread over 16 network prefixes (N / 16 sessions each, more than
 * the 256 a prefix the default terms admit), every one overdue
 * (send_by_delta 1 on a T confirmed at 4,990), against the honest member's
 * to_local (send_by_delta 121) on its T confirmed at 5,000, alone in its own
 * prefix; the default cap of 4,096. P = 17 prefixes is under the cap, so the
 * member's prefix gets a place at every block (bound: 1 block; its rung's
 * deadline is 121 blocks after its trigger): at each of the 130 blocks from
 * 5,000 the member's rung is sent, exactly the rung its schedule gives, and
 * every block sends exactly the cap. The strangers' blobs go in by the
 * restart's replay path (no signatures to make). No timing is asserted. */
static int overdue_load(unsigned long N, uint32_t blocks)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header hs = {1, 1, 0}, hh = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[1024], ct[1024 + 16], hpt[4096], ta_raw[512], th_raw[512];
    size_t ta_len, th_len, n, i;
    uint8_t ta_id[32], th_id[32], loc[16];
    unsigned long j;
    uint32_t tip, missed = 0, wrong = 0, short_ = 0;
    member m;
    chain ch;
    const gz_tw_send *sends;
    memset(&ch, 0, sizeof ch);
    member_of(1, &m);
    make_T(0xd1);
    memcpy(th_raw, T_raw, T_len);
    th_len = T_len;
    memcpy(th_id, T_id, 32);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, th_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&hh, &rec, 1, sizeof hpt, hpt) == 0);
    pfx_[0] = 0xaa;
    upload_until(e, &m, th_id, hpt, sizeof hpt, sizeof hpt, GZ_TW_BLOB_STATE, 9900);
    memset(pfx_, 0, sizeof pfx_);
    make_T(0xd2);
    memcpy(ta_raw, T_raw, T_len);
    ta_len = T_len;
    memcpy(ta_id, T_id, 32);
    ladder(&rec.ladder, 0, ta_id, 0, 100000, 1, 0x48);
    CHECK(gz_tw_blob_build(&hs, &rec, 1, sizeof pt, pt) == 0);
    gz_tw_state_seal(ta_id, pt, sizeof pt, ct);
    gz_tw_state_locator(ta_id, loc);
    for (j = 0; j < N; j++) {
        gz_tw_persist_rec r;
        memset(&r, 0, sizeof r);
        r.kind = GZ_TW_P_SESSION;
        memset(r.session, 0xdd, 32);
        memcpy(r.session, &j, sizeof j);
        r.state_blob_size = 1024;
        r.opened_height = 10;
        r.addr[0] = r.prefix[0] = (uint8_t)(0x30 + j % 16);   /* 16 prefixes */
        r.addr[15] = (uint8_t)j;
        if (gz_tw_engine_replay(e, &r)) {
            CHECK(0);
            break;
        }
        r.kind = GZ_TW_P_STORE;
        memcpy(r.locator, loc, 16);
        r.blob_kind = GZ_TW_BLOB_STATE;
        r.retain_until = 9900;
        r.start_height = 10;
        r.blob = ct;
        r.blob_len = sizeof ct;
        if (gz_tw_engine_replay(e, &r)) {
            CHECK(0);
            break;
        }
    }
    gz_tw_engine_set_tip(e, 5000, NULL);
    put_tx(&ch, ta_raw, ta_len, 4990);
    put_tx(&ch, th_raw, th_len, 5000);
    CHECK_EQ(gz_tw_sched_arm(s, e, ta_raw, ta_len), N);
    CHECK_EQ(gz_tw_sched_arm(s, e, th_raw, th_len), 1);
    for (tip = 5000; tip < 5000 + blocks; tip++) {
        unsigned k, want = 0, hon = 0;
        n = step_unheld(s, e, &ch, tip, &sends);
        if (n != (N + 1 < GZ_TW_TICK_CAP ? N + 1 : GZ_TW_TICK_CAP)) short_++;
        for (k = 0; k < 8; k++)
            if (5000 + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        for (i = 0; i < n; i++)
            if (memcmp(sends[i].session, m.pk, 32) == 0) {
                hon++;
                if (sends[i].rung != want) wrong++;
            }
        if (hon != 1) missed++;
    }
    if (missed || wrong || short_)
        fprintf(stderr, "overdue N=%lu: the member missed %u of %u blocks, %u wrong rungs, %u blocks off the cap\n", N,
                missed, blocks, wrong, short_);
    CHECK_EQ(missed, 0);
    CHECK_EQ(wrong, 0);
    CHECK_EQ(short_, 0);
    gz_tw_sched_free(s);
    tws_engine_free(e);
    return tw_done("tower_sched overdue");
}

static void test_hostile_overdue(void)
{
    overdue_load(4352, 130);
    overdue_load(20000, 130);
}

/* ------------------------------------------------- the work per block, timed
 *
 * Reviews rev381a M4 (= rev381b M-1) and P-a, P-b (rev381b M-4): a stranger's
 * load must not make one block's work outlast a block. `test_tower_sched
 * perf N` (ctest tower_sched_perf, N = 100,000; tower_sched_perf_1m, N =
 * 1,000,000, label slow) builds N strangers' blobs, synthetic in this way:
 * each is a 1,024-byte state blob of its own session (the most sessions a
 * stranger may spread over), one target-0 ladder of one rung, send_by_delta
 * 52,560, sealed under its trigger like any blob, and put into the engine by
 * its replay path (gz_tw_engine_replay, the path a restart takes: the same
 * blob records without the session's signature, which only costs time to
 * make), 256 sessions a prefix (the most the default terms admit), the
 * honest member alone in its own. Half are on T1, confirmed at 4,990, so their ladders are in flight
 * (each wants a broadcast every block); half on T2, seen in the mempool at
 * 4,990 and gone the next block, so they are held through 4,990 + 2,016
 * (unconfirmed since 4,990) and send nothing after 4,990. All have retain_until 5,000, so from 5,001 every one is pinned past
 * it (the shape behind M4). The honest member's blob on its own T, confirmed
 * at 4,990, has a to_local ladder of 8 rungs (send_by_delta 121).
 *
 * Timed, each against a fixed budget (B = 5 s for N = 100,000, 30 s for N =
 * 1,000,000): arming each half (one gz_tw_sched_arm, review P-a: 38 s for
 * 100,000 before), 3 B; and each block as the program runs it (the tip, a
 * tick, the release, gz_tw_engine_unpin_unheld, the expiry) at 5,001 to 5,005,
 * at 7,006 (the last block T2's half is held) and at 7,007 (T2's half lapses
 * and expires at once, all under one locator, review P-b: 64 s for 100,000
 * before), B each. Before
 * this fix one such block took 41.7 s at 100,000 (M4) and grows with the
 * square. The budgets are fixed, about sixty times or more what this build
 * takes on a shared four-core runner, so a slow or loaded runner does not
 * fail them, while the old code exceeds them by a factor that grows with N; a
 * build under a sanitizer or valgrind skips the case (exit 77), being many
 * times slower by design (the hostile cases test the same logic there). A
 * budget overrun ends the run at once (SIGALRM), naming the step.
 *
 * At every timed block: at most GZ_TW_TICK_CAP sends, and among them the
 * honest member's, with exactly the rung its schedule gives (due at the next
 * block): 391 prefixes have ladders in flight, fewer than the cap, so the
 * member's gets a place at every block (11, "The bound"). */
static volatile const char *perf_step = "";
static void perf_alarm(int sig)
{
    static const char a[] = "\nCHECK failed: over the budget at ";
    const char *p = (const char *)perf_step;
    (void)sig;
    if (write(2, a, sizeof a - 1) < 0 || write(2, p, strlen(p)) < 0 || write(2, "\n", 1) < 0) _exit(1);
    _exit(1);
}

static void perf_budget(const char *step_name, unsigned seconds)
{
    perf_step = step_name;
    if (!getenv("GZ_TW_PERF_NO_BUDGET")) alarm(seconds);
}

static int perf_load(unsigned long N)
{
    gz_tw_engine *e = new_engine();
    gz_tw_sched *s = gz_tw_sched_new(6, 0);
    gz_tw_header hs = {1, GZ_TW_PIN_SBD_CAP, 6}, hh = {1, 121, 6};
    gz_tw_record_in rec;
    static uint8_t pt[1024], ct[2][1024 + 16], hpt[4096], t1_raw[512], t2_raw[512], th_raw[512];
    size_t t1_len, t2_len, th_len, n, i;
    uint8_t t1_id[32], t2_id[32], th_id[32], loc[2][16];
    const unsigned B = N > 200000 ? 30 : 5;
    unsigned long j;
    uint32_t tip;
    double t0, worst = 0, arm_ms[2];
    member m;
    chain ch;
    const gz_tw_send *sends;
    struct sigaction sa;
    static const uint32_t blocks[] = {5001, 5002, 5003, 5004, 5005, 7006, 7007};
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = perf_alarm;
    sigaction(SIGALRM, &sa, NULL);
    memset(&ch, 0, sizeof ch);
    member_of(1, &m);
    make_T(0xe1);
    memcpy(th_raw, T_raw, T_len);
    th_len = T_len;
    memcpy(th_id, T_id, 32);
    rec.kind = GZ_TW_KIND_LADDER;
    ladder(&rec.ladder, 0, th_id, 0, 100000, 8, 0x77);
    CHECK(gz_tw_blob_build(&hh, &rec, 1, sizeof hpt, hpt) == 0);
    pfx_[0] = 0xaa;   /* the member's own prefix */
    upload_until(e, &m, th_id, hpt, sizeof hpt, sizeof hpt, GZ_TW_BLOB_STATE, 9900);
    memset(pfx_, 0, sizeof pfx_);
    make_T(0xe2);
    memcpy(t1_raw, T_raw, T_len);
    t1_len = T_len;
    memcpy(t1_id, T_id, 32);
    make_T(0xe3);
    memcpy(t2_raw, T_raw, T_len);
    t2_len = T_len;
    memcpy(t2_id, T_id, 32);
    for (j = 0; j < 2; j++) {
        const uint8_t *id = j ? t2_id : t1_id;
        ladder(&rec.ladder, 0, id, 0, 100000, 1, 0x48);
        CHECK(gz_tw_blob_build(&hs, &rec, 1, sizeof pt, pt) == 0);
        gz_tw_state_seal(id, pt, sizeof pt, ct[j]);
        gz_tw_state_locator(id, loc[j]);
    }
    perf_budget("the replay of the strangers' blobs", 6 * B);
    for (j = 0; j < N; j++) {
        gz_tw_persist_rec r;
        memset(&r, 0, sizeof r);
        r.kind = GZ_TW_P_SESSION;
        memset(r.session, 0xee, 32);
        memcpy(r.session, &j, sizeof j);
        r.state_blob_size = 1024;
        r.opened_height = 10;
        r.prefix[0] = (uint8_t)(j >> 16);   /* 256 sessions a prefix, the default terms' most */
        r.prefix[1] = (uint8_t)(j >> 8);
        r.prefix[2] = 0xee;
        memcpy(r.addr, r.prefix, 16);
        r.addr[15] = (uint8_t)j;
        if (gz_tw_engine_replay(e, &r)) {
            CHECK(0);
            break;
        }
        r.kind = GZ_TW_P_STORE;
        memcpy(r.locator, loc[j & 1], 16);
        r.blob_kind = GZ_TW_BLOB_STATE;
        r.retain_until = 5000;
        r.start_height = 10;
        r.blob = ct[j & 1];
        r.blob_len = sizeof ct[0];
        if (gz_tw_engine_replay(e, &r)) {
            CHECK(0);
            break;
        }
    }
    alarm(0);
    CHECK_EQ(gz_tw_engine_blobs(e), N + 1);
    gz_tw_engine_set_tip(e, 4990, NULL);
    put_tx(&ch, th_raw, th_len, 4990);
    put_tx(&ch, t1_raw, t1_len, 4990);
    put_tx(&ch, t2_raw, t2_len, GZ_TW_HEIGHT_MEMPOOL);
    for (j = 0; j < 2; j++) {
        perf_budget(j ? "arming the second half" : "arming the first half", 3 * B);
        t0 = now_ms();
        CHECK_EQ(gz_tw_sched_arm(s, e, j ? t2_raw : t1_raw, j ? t2_len : t1_len), N / 2);
        arm_ms[j] = now_ms() - t0;
        alarm(0);
    }
    CHECK_EQ(gz_tw_sched_arm(s, e, th_raw, th_len), 1);
    perf_budget("block 4,990", B);
    step(s, e, &ch, 4990, &sends);
    put_tx(&ch, t2_raw, t2_len, GZ_TW_HEIGHT_NONE);   /* replaced */
    perf_budget("block 4,991", B);
    step(s, e, &ch, 4991, &sends);
    alarm(0);
    for (i = 0; i < sizeof blocks / sizeof blocks[0]; i++) {
        char name[64];
        size_t hon = 0, k2;
        unsigned k, want = 0;
        double dt;
        tip = blocks[i];
        snprintf(name, sizeof name, "block %u", (unsigned)tip);
        perf_budget(name, B);
        t0 = now_ms();
        gz_tw_engine_set_tip(e, tip, NULL);
        n = sends_of(s, tip, &ch, tip, &sends);
        gz_tw_sched_release(s, e);
        gz_tw_engine_unpin_unheld(e, 0, holds_cb, s);
        gz_tw_engine_expire(e);
        dt = now_ms() - t0;
        alarm(0);
        if (dt > worst) worst = dt;
        fprintf(stderr, "perf N=%lu: block %u: %.1f ms, %zu sends\n", N, (unsigned)tip, dt, n);
        CHECK(n <= GZ_TW_TICK_CAP);
        for (k = 0; k < 8; k++)
            if (4990 + gz_tw_lock(k, 8, 121, 6) <= tip + 1) want = k;
        for (k2 = 0; k2 < n; k2++)
            if (memcmp(sends[k2].session, m.pk, 32) == 0) {
                hon++;
                CHECK_EQ(sends[k2].rung, want);
            }
        CHECK_EQ(hon, 1);
        if (tip == 7006) CHECK_EQ(gz_tw_engine_blobs(e), N + 1);
        if (tip == 7007) CHECK_EQ(gz_tw_engine_blobs(e), N - N / 2 + 1);
    }
    fprintf(stderr, "perf N=%lu: arming %.1f ms and %.1f ms; the worst block %.1f ms (budget %u s)\n", N, arm_ms[0],
            arm_ms[1], worst, B);
    gz_tw_sched_free(s);
    tws_engine_free(e);
    return tw_done("tower_sched perf");
}

static int instrumented(void)
{
    const char *p = getenv("LD_PRELOAD");
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    return 1;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || __has_feature(thread_sanitizer)
    return 1;
#endif
#endif
    return p && strstr(p, "vgpreload") != NULL;   /* valgrind */
}

static void hostile_cases(void)
{
    test_hostile_fees_at_arm();
    test_hostile_rung_spends_other();
    test_hostile_backup_as_state();
    test_hostile_bad_whole_blob();
    test_hostile_second_stage_orphaned();
    test_hostile_held_for_ever();
    test_hostile_order_after_unparsed();
    test_hostile_chained_second_stages();
    test_hostile_mass_release();
    test_hostile_cap_order();
    test_hostile_cap_prefixes();
    test_hostile_cap_per_block();
    test_hostile_cap_sessions();
    test_hostile_overdue();
}

int main(int argc, char **argv)
{
    if (sodium_init() < 0) return 2;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tw_sha256((const uint8_t *)"tower", 5, tower_sk);
    tws_pubkeys(tower_sk, NULL, tower_key);
    if (argc > 1) {
        /* "perf N": the work per block under N strangers' blobs, timed (ctest tower_sched_perf) */
        if (argc == 3 && strcmp(argv[1], "perf") == 0) {
            int r;
            /* timing means nothing under a sanitizer or valgrind; with
             * GZ_TW_PERF_NO_BUDGET set it runs there untimed, for its memory */
            if (instrumented() && !getenv("GZ_TW_PERF_NO_BUDGET")) {
                printf("tower_sched perf: skipped under a sanitizer or valgrind\n");
                return 77;
            }
            r = perf_load(strtoul(argv[2], NULL, 10));
            secp256k1_context_destroy(ctx);
            return r;
        }
        /* "overdue N": N overdue strangers' ladders over 16 prefixes (ctest hostile_tower_overdue) */
        if (argc == 3 && strcmp(argv[1], "overdue") == 0) {
            int r = overdue_load(strtoul(argv[2], NULL, 10), 130);
            secp256k1_context_destroy(ctx);
            return r;
        }
        /* "hostile": the hostile cases alone (ctest hostile_tower_blobs) */
        if (argc != 2 || strcmp(argv[1], "hostile") != 0) {
            fprintf(stderr, "usage: test_tower_sched [hostile | perf N | overdue N]\n");
            return 2;
        }
        hostile_cases();
        secp256k1_context_destroy(ctx);
        return tw_done("tower_sched hostile");
    }
    test_schedule(1);
    test_schedule(2);
    test_schedule(8);
    test_schedule(32);
    test_reorg();
    test_targets_and_stops();
    test_target2_fee();
    test_flood_order();
    test_flood_rest_after_rung0();
    test_pin();
    test_pin_bound();
    test_pin_bound_cap();
    test_pin_bound_honest();
    test_pin_bound_pairs();
    test_pin_bound_reseen();
    test_pin_bound_restart();
    test_index_paths();
    test_bad_blobs();
    hostile_cases();
    secp256k1_context_destroy(ctx);
    return tw_done("tower_sched");
}
