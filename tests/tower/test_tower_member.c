/* The member's side (TB-M1, TB-M3, TB-M4, TB-M5; watchtower.md 2.4, 2.4.1, 3,
 * 5, 6, 7.2) against a real engine, every message through the wire codec
 * (encode, decode, gz_tw_serve, encode, decode). Each rule has a test that
 * fails with the rule switched off (tests/tower/tower_mutants.txt, m-*). */
#include <secp256k1.h>
#include <sodium.h>

#include "tw_test.h"
#include "tw_member_sg.h"
#include "gazpacho/tower_member.h"

static secp256k1_context *ctx;
static uint8_t tower_sk[32], tower_key[33];
static uint8_t addr[16], prefix[16];
static uint8_t wire_buf[GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64], ans_buf[GZ_TWW_HDR + GZ_TWW_WHOLE_MAX + 64];
static uint8_t blobs_buf[2 + GZ_TWW_BLOB_MAX];
static int corrupt_tower_sig;   /* the tower's answer is tampered on the way */

static gz_tw_terms terms(void)
{
    gz_tw_terms t;
    memset(&t, 0, sizeof t);
    t.network = 3;
    t.max_blob = 131072;
    t.max_blobs_per_session = 100;
    t.max_retention = 1000;
    t.max_sessions_per_connection = 4;
    t.storage_budget = 100u * 1024 * 1024;
    t.storage_reserve = 1024 * 1024;
    t.max_sessions_per_addr = 1000;
    t.max_sessions_per_prefix = 1000;
    t.empty_session_expiry = 144;
    return t;
}

/* member -> wire -> tower -> wire -> member */
static gz_tww_msg ans_m;
static const gz_tww_msg *rt(gz_tw_engine *e, const gz_tww_msg *q)
{
    size_t len, alen;
    gz_tww_msg dq, a;
    if (gz_tww_encode(q, wire_buf, sizeof wire_buf, &len) != GZ_TWW_OK) abort();
    if (gz_tww_decode(wire_buf, len, &dq) != GZ_TWW_OK) abort();
    gz_tw_serve(e, &dq, addr, prefix, &a, blobs_buf, sizeof blobs_buf);
    if (gz_tww_encode(&a, ans_buf, sizeof ans_buf, &alen) != GZ_TWW_OK) abort();
    if (corrupt_tower_sig && a.kind != GZ_TWW_K_REJECT) ans_buf[alen - 1] ^= 1;   /* the last record's last byte */
    if (gz_tww_decode(ans_buf, alen, &ans_m) != GZ_TWW_OK) abort();
    return &ans_m;
}

/* ------------------------------------------------------------- journal */

typedef struct jlog {
    int fail;
    size_t n;
    uint8_t type[256];
    uint8_t loc[256][16];
    uint32_t retain[256];
    uint8_t *blob[256];
    size_t blob_len[256];
    uint8_t kind[256];
    gz_twm_ack ack[256];
} jlog;

static int jfn(void *c, const gz_twm_jrec *r)
{
    jlog *j = c;
    if (j->fail || j->n == 256) return -1;
    j->type[j->n] = r->type;
    memcpy(j->loc[j->n], r->locator, 16);
    j->retain[j->n] = r->retain_until;
    j->kind[j->n] = r->kind;
    j->blob[j->n] = NULL;
    if (r->blob) {
        j->blob[j->n] = malloc(r->blob_len);
        memcpy(j->blob[j->n], r->blob, r->blob_len);
    }
    j->blob_len[j->n] = r->blob_len;
    if (r->ack) j->ack[j->n] = *r->ack;
    j->n++;
    return 0;
}

static void jfree(jlog *j)
{
    size_t i;
    for (i = 0; i < j->n; i++) free(j->blob[i]);
    memset(j, 0, sizeof *j);
}

static void jreplay(const jlog *j, gz_twm_ledger *l)
{
    size_t i;
    for (i = 0; i < j->n; i++) {
        gz_twm_jrec r;
        memset(&r, 0, sizeof r);
        r.type = j->type[i];
        memcpy(r.locator, j->loc[i], 16);
        r.retain_until = j->retain[i];
        r.kind = j->kind[i];
        r.blob = j->blob[i];
        r.blob_len = j->blob_len[i];
        r.ack = r.type == GZ_TWM_J_ACK ? &j->ack[i] : NULL;
        CHECK_EQ(gz_twm_ledger_replay(l, &r), 0);
    }
}

/* ------------------------------------------------------------ plaintexts */

static void test_plaintexts(void)
{
    gz_twm_fb fb, back;
    uint8_t held[300], *pt = NULL, buf[8192], root[32], loc1[16], loc2[16], *b1, *b2, n1[24], n2[24];
    size_t len, l1, l2, i;
    for (i = 0; i < sizeof held; i++) held[i] = (uint8_t)(i * 3);
    memset(&fb, 0, sizeof fb);
    fb.j = 5;
    fb.status = GZ_TWM_FB_LIVE;
    memset(fb.factory_id, 0x42, 32);
    fb.held = held;
    fb.held_len = sizeof held;
    fb.n_chan = 2;
    fb.chan[0].ref[3] = 7;
    fb.chan[0].lo = 0;
    fb.chan[0].hi = 9;
    fb.chan[1].ref[7] = 1;
    fb.chan[1].lo = 0;
    fb.chan[1].hi = 0;
    CHECK_EQ(gz_twm_pad_size(1), 1024);
    CHECK_EQ(gz_twm_pad_size(1024), 1024);
    CHECK_EQ(gz_twm_pad_size(1025), 2048);
    CHECK(gz_twm_fb_encode(&fb, buf, sizeof buf, &len) == 0 && len == 1024);
    CHECK(gz_twm_fb_decode(buf, len, &back) == 0);
    CHECK(back.j == 5 && back.status == GZ_TWM_FB_LIVE && back.held_len == sizeof held &&
          !memcmp(back.held, held, sizeof held) && back.n_chan == 2 && back.chan[0].hi == 9 &&
          back.chan[0].ref[3] == 7 && back.chan[1].ref[7] == 1 && !memcmp(back.factory_id, fb.factory_id, 32));
    /* the held bytes are returned exactly: JR-1's record and its leaf transaction */
    buf[len - 1] = 1;   /* padding not zero */
    CHECK(gz_twm_fb_decode(buf, len, &back) != 0);
    buf[len - 1] = 0;
    CHECK(gz_twm_fb_decode(buf, len - 1, &back) != 0);   /* not the padded size */
    buf[0] = 2;
    CHECK(gz_twm_fb_decode(buf, len, &back) != 0);       /* version */
    buf[0] = 1;
    buf[10 + 32] = 0xff;                                  /* held length beyond the end */
    CHECK(gz_twm_fb_decode(buf, len, &back) != 0);
    /* a big held record pads to the next power of two */
    {
        static uint8_t big[5000], bb[8192];
        fb.held = big;
        fb.held_len = sizeof big;
        CHECK(gz_twm_fb_encode(&fb, bb, sizeof bb, &len) == 0 && len == 8192);
        fb.held = held;
        fb.held_len = sizeof held;
    }
    /* the tombstone */
    {
        gz_twm_fb t;
        memset(&t, 0, sizeof t);
        t.j = 3;
        t.status = GZ_TWM_FB_ENDED;
        CHECK(gz_twm_fb_encode(&t, buf, sizeof buf, &len) == 0 && len == 1024);
        CHECK(gz_twm_fb_decode(buf, len, &back) == 0 && back.status == GZ_TWM_FB_ENDED && back.j == 3);
    }
    /* sealed: two blobs under one j (a stale restore) both decrypt; another tower or j does not */
    randombytes_buf(root, 32);
    randombytes_buf(n1, 24);
    randombytes_buf(n2, 24);
    CHECK(gz_twm_fb_seal(root, tower_key, n1, &fb, &b1, &l1, loc1) == 0);
    fb.held_len = 10;
    CHECK(gz_twm_fb_seal(root, tower_key, n2, &fb, &b2, &l2, loc2) == 0);
    CHECK(!memcmp(loc1, loc2, 16));
    CHECK(gz_twm_fb_open(root, tower_key, 5, b1, l1, &back, &pt) == 0 && back.held_len == sizeof held);
    free(pt);
    CHECK(gz_twm_fb_open(root, tower_key, 5, b2, l2, &back, &pt) == 0 && back.held_len == 10);
    free(pt);
    CHECK(gz_twm_fb_open(root, tower_key, 4, b1, l1, &back, &pt) != 0 && pt == NULL);
    {
        uint8_t other[33];
        memcpy(other, tower_key, 33);
        other[1] ^= 1;
        CHECK(gz_twm_fb_open(root, other, 5, b1, l1, &back, &pt) != 0);
    }
    /* a blob sealed under j=6's key whose plaintext says j=5: refused, the j inside must match */
    {
        uint8_t key6[32], sealed[24 + 1024 + 16];
        CHECK(gz_twm_fb_encode(&fb, buf, sizeof buf, &len) == 0 && len == 1024);
        gz_tw_fb_key(root, tower_key, 6, key6);
        gz_tw_fb_seal(key6, n1, buf, len, sealed);
        CHECK(gz_twm_fb_open(root, tower_key, 6, sealed, sizeof sealed, &back, &pt) != 0 && pt == NULL);
        fb.j = 6;   /* the control: the same bytes with j=6 inside open */
        CHECK(gz_twm_fb_encode(&fb, buf, sizeof buf, &len) == 0);
        gz_tw_fb_seal(key6, n1, buf, len, sealed);
        CHECK(gz_twm_fb_open(root, tower_key, 6, sealed, sizeof sealed, &back, &pt) == 0 && back.j == 6);
        free(pt);
        fb.j = 5;
    }
    free(b1);
    free(b2);
    /* the backup blob (2.4) */
    {
        gz_twm_secret_entry e[3], got[8];
        gz_twm_bk b, bb;
        uint8_t fixed[50], ref[8] = {0, 0, 0, 1, 0, 0, 0, 2}, loc[16], *blob;
        size_t bl;
        for (i = 0; i < 3; i++) {
            e[i].number = 10 + i;
            memset(e[i].secret, (int)(0x10 + i), 32);
        }
        memset(fixed, 0x77, sizeof fixed);
        memset(&b, 0, sizeof b);
        memcpy(b.ref, ref, 8);
        b.fixed = fixed;
        b.fixed_len = sizeof fixed;
        b.n = 3;
        b.e = e;
        b.highest = 12;
        CHECK(gz_twm_bk_seal(root, tower_key, 4, &b, &blob, &bl, loc) == 0 && bl == 1024 + 16);
        {
            uint8_t want[16];
            gz_tw_backup_locator(root, tower_key, ref, 4, want);
            CHECK(!memcmp(want, loc, 16));
        }
        CHECK(gz_twm_bk_open(root, tower_key, ref, 4, blob, bl, &bb, got, 8, &pt) == 0);
        CHECK(bb.n == 3 && bb.highest == 12 && got[2].number == 12 && got[1].secret[0] == 0x11 &&
              bb.fixed_len == 50 && !memcmp(bb.fixed, fixed, 50));
        free(pt);
        CHECK(gz_twm_bk_open(root, tower_key, ref, 5, blob, bl, &bb, got, 8, &pt) != 0);
        CHECK(gz_twm_bk_open(root, tower_key, ref, 4, blob, bl, &bb, got, 2, &pt) != 0);   /* more entries than room */
        /* a blob for another channel (ref) sealed under this ref's key: refused */
        {
            uint8_t pt2[1024], key[32], sealed[1024 + 16], ref2[8] = {0, 0, 0, 9, 0, 0, 0, 9};
            size_t pl;
            CHECK(gz_twm_bk_encode(&b, pt2, sizeof pt2, &pl) == 0 && pl == 1024);
            gz_tw_backup_key(root, tower_key, ref2, 4, key);
            gz_tw_seal_zero(key, pt2, pl, sealed);
            CHECK(gz_twm_bk_open(root, tower_key, ref2, 4, sealed, sizeof sealed, &bb, got, 8, &pt) != 0 && !pt);
            /* an entry count past the bytes there: refused */
            {
                static gz_twm_secret_entry many[64];
                pt2[1 + 8 + 32 + 4 + 2 + 50 + 3] = 24;   /* 24 x 40 bytes after offset 101: past 1,024 */
                CHECK(gz_twm_bk_decode(pt2, pl, &bb, many, 64) != 0);
                pt2[1 + 8 + 32 + 4 + 2 + 50 + 3] = 3;
                CHECK(gz_twm_bk_decode(pt2, pl, &bb, many, 64) == 0 && bb.n == 3);
            }
        }
        free(blob);
    }
}

/* ------------------------------------------- sessions, stores, acknowledgements */

static void test_store_and_ack(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_twm_session s;
    gz_tww_msg q;
    const gz_tww_msg *a;
    gz_twm_ack ack;
    jlog j;
    gz_twm_ledger l;
    uint8_t loc[16], blob[1040], tip[32] = {1};
    uint16_t reason = 0;
    gz_tw_engine_set_tip(e, 100, tip);
    memset(&j, 0, sizeof j);
    gz_twm_ledger_init(&l, jfn, &j);
    CHECK(twms_open(&s, tower_key, 1024) == 0);
    /* terms */
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_TERMS_REQUEST;
    a = rt(e, &q);
    CHECK_EQ(gz_twm_terms_ok(a, 3, 1024), 0);
    CHECK_EQ(gz_twm_terms_ok(a, 1, 1024), 1);             /* another network */
    CHECK_EQ(gz_twm_terms_ok(a, 3, 200000), 2);           /* max_blob below the session's size */
    {
        gz_tww_msg tt = *a;
        tt.max_retention = 52559;
        CHECK_EQ(gz_twm_terms_ok(&tt, 3, 1024), 0);       /* regtest */
        tt.network = 1;
        CHECK_EQ(gz_twm_terms_ok(&tt, 1, 1024), 3);       /* signet needs a year */
        tt.network = 0;
        CHECK_EQ(gz_twm_terms_ok(&tt, 0, 1024), 1);       /* the main chain: never */
    }
    /* a session on another network: wrong_network */
    gz_twm_req_open(ctx, &s, 1, &q);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_REJECT && a->reason == GZ_TW_R_WRONG_NETWORK);
    gz_twm_req_open(ctx, &s, 3, &q);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_SESSION_OPENED && !memcmp(a->session, s.pub, 32));
    /* a state blob: journaled first, acknowledged, verified, journaled */
    randombytes_buf(loc, 16);
    randombytes_buf(blob, sizeof blob);
    j.fail = 1;
    CHECK(gz_twm_ledger_add(&l, loc, 1, 150, blob, sizeof blob) != 0);   /* nothing sent without the journal */
    CHECK(l.n == 0);
    j.fail = 0;
    CHECK_EQ(gz_twm_ledger_add(&l, loc, 1, 150, blob, sizeof blob), 0);
    CHECK(j.n == 1 && j.type[0] == GZ_TWM_J_ITEM && j.blob_len[0] == sizeof blob && !memcmp(j.blob[0], blob, sizeof blob));
    CHECK(gz_twm_ledger_add(&l, loc, 1, 150, blob, sizeof blob) == 0 && l.n == 1);   /* resend: the same bytes */
    blob[0] ^= 1;
    CHECK(gz_twm_ledger_add(&l, loc, 1, 150, blob, sizeof blob) != 0);   /* never a second plaintext */
    blob[0] ^= 1;
    {
        gz_twm_item *it = gz_twm_ledger_due(&l, 0);
        CHECK(it != NULL);
        /* a tampered acknowledgement: refused, nothing journaled, not counted */
        corrupt_tower_sig = 1;
        gz_twm_req_store(ctx, &s, it->kind, it->locator, it->retain_until, it->blob, it->blob_len, &q);
        a = rt(e, &q);
        corrupt_tower_sig = 0;
        CHECK_EQ(gz_twm_check_stored(ctx, &s, it->kind, it->locator, it->retain_until, it->blob, it->blob_len, a, &ack,
                                     &reason), GZ_TWM_BAD);
        CHECK_EQ(gz_twm_ledger_live(&l, 100), 0);
        CHECK_EQ(j.n, 1);
        /* not due again at once: backoff */
        CHECK(gz_twm_ledger_due(&l, 500) == NULL);
        it = gz_twm_ledger_due(&l, 1000);
        CHECK(it != NULL);
        /* the resend is the journaled bytes: the tower acknowledges it again */
        gz_twm_req_store(ctx, &s, it->kind, it->locator, it->retain_until, it->blob, it->blob_len, &q);
        CHECK(q.blob_len == j.blob_len[0] && !memcmp(q.blob, j.blob[0], q.blob_len));
        a = rt(e, &q);
        CHECK_EQ(gz_twm_check_stored(ctx, &s, it->kind, it->locator, it->retain_until, it->blob, it->blob_len, a, &ack,
                                     &reason), GZ_TWM_OK);
        /* an acknowledgement over other bytes or another retain_until is not this item's */
        {
            gz_twm_ack bad = ack;
            bad.retain_until++;
            CHECK(gz_twm_ledger_ack(&l, &bad) != 0);
            bad = ack;
            bad.blob_hash[0] ^= 1;
            CHECK(gz_twm_ledger_ack(&l, &bad) != 0);
        }
        j.fail = 1;
        CHECK(gz_twm_ledger_ack(&l, &ack) != 0 && gz_twm_ledger_live(&l, 100) == 0);   /* counted only once journaled */
        j.fail = 0;
        CHECK_EQ(gz_twm_ledger_ack(&l, &ack), 0);
        CHECK_EQ(gz_twm_ledger_live(&l, 100), 1);
        CHECK_EQ(gz_twm_ledger_live(&l, 151), 0);       /* past retain_until */
        CHECK(gz_twm_ledger_due(&l, 99999999) == NULL);  /* nothing to resend */
    }
    /* a refused store (too large for the session): REFUSED with the reason, never counted */
    {
        static uint8_t big[140000];
        uint8_t l2[16];
        randombytes_buf(l2, 16);
        gz_twm_req_store(ctx, &s, 1, l2, 150, big, sizeof big, &q);
        a = rt(e, &q);
        CHECK_EQ(gz_twm_check_stored(ctx, &s, 1, l2, 150, big, sizeof big, a, &ack, &reason), GZ_TWM_REFUSED);
        CHECK(reason == GZ_TW_R_TOO_LARGE);
    }
    /* a crash before the acknowledgement: the replayed journal resends the same bytes */
    {
        gz_twm_ledger l2;
        jlog j2;
        uint8_t loc2[16], b2[1040];
        gz_twm_item *it;
        memset(&j2, 0, sizeof j2);
        gz_twm_ledger_init(&l2, jfn, &j2);
        randombytes_buf(loc2, 16);
        randombytes_buf(b2, sizeof b2);
        CHECK_EQ(gz_twm_ledger_add(&l2, loc2, 1, 150, b2, sizeof b2), 0);
        gz_twm_ledger_free(&l2);                 /* the crash */
        gz_twm_ledger_init(&l2, jfn, &j2);
        jreplay(&j2, &l2);
        it = gz_twm_ledger_due(&l2, 0);
        CHECK(it && it->blob_len == sizeof b2 && !memcmp(it->blob, b2, sizeof b2));
        gz_twm_ledger_free(&l2);
        jfree(&j2);
    }
    /* the replay of the first ledger holds the acknowledgement */
    {
        gz_twm_ledger l3;
        gz_twm_ledger_init(&l3, NULL, NULL);
        jreplay(&j, &l3);
        CHECK_EQ(gz_twm_ledger_live(&l3, 100), 1);
        /* a journaled acknowledgement over other bytes is refused at replay */
        {
            gz_twm_jrec r;
            gz_twm_ack bad = ack;
            gz_twm_ledger l4;
            size_t k;
            bad.blob_hash[0] ^= 1;
            gz_twm_ledger_init(&l4, NULL, NULL);
            for (k = 0; k < j.n && j.type[k] != GZ_TWM_J_ITEM; k++) {}
            memset(&r, 0, sizeof r);
            r.type = GZ_TWM_J_ITEM;
            memcpy(r.locator, j.loc[k], 16);
            r.kind = j.kind[k];
            r.retain_until = j.retain[k];
            r.blob = j.blob[k];
            r.blob_len = j.blob_len[k];
            CHECK_EQ(gz_twm_ledger_replay(&l4, &r), 0);
            memset(&r, 0, sizeof r);
            r.type = GZ_TWM_J_ACK;
            memcpy(r.locator, ack.locator, 16);
            r.ack = &bad;
            CHECK(gz_twm_ledger_replay(&l4, &r) != 0 && gz_twm_ledger_live(&l4, 100) == 0);
            r.ack = &ack;
            CHECK(gz_twm_ledger_replay(&l4, &r) == 0 && gz_twm_ledger_live(&l4, 100) == 1);
            gz_twm_ledger_free(&l4);
        }
        gz_twm_ledger_free(&l3);
    }
    /* check: our bytes match; a tower that answers over other bytes has lost data */
    {
        uint8_t ch[32];
        int rc;
        randombytes_buf(ch, 32);
        gz_twm_req_check(ctx, &s, loc, ch, &q);
        a = rt(e, &q);
        CHECK_EQ(gz_twm_check_checked(ctx, &s, loc, ch, blob, sizeof blob, a, &reason), GZ_TWM_OK);
        blob[3] ^= 1;
        rc = gz_twm_check_checked(ctx, &s, loc, ch, blob, sizeof blob, a, &reason);
        CHECK_EQ(rc, GZ_TWM_LOST);
        blob[3] ^= 1;
        /* an answer to an old challenge is not accepted */
        {
            uint8_t ch2[32];
            randombytes_buf(ch2, 32);
            CHECK_EQ(gz_twm_check_checked(ctx, &s, loc, ch2, blob, sizeof blob, a, &reason), GZ_TWM_BAD);
        }
        /* a locator the tower does not hold: "none" */
        {
            uint8_t l4[16];
            randombytes_buf(l4, 16);
            gz_twm_req_check(ctx, &s, l4, ch, &q);
            a = rt(e, &q);
            CHECK_EQ(gz_twm_check_checked(ctx, &s, l4, ch, blob, sizeof blob, a, &reason), GZ_TWM_NONE);
        }
    }
    /* status */
    {
        uint8_t ch[32], th[32];
        uint32_t h, n;
        randombytes_buf(ch, 32);
        gz_twm_req_status(ctx, &s, ch, &q);
        a = rt(e, &q);
        CHECK_EQ(gz_twm_check_status(ctx, &s, ch, a, &h, th, &n, &reason), GZ_TWM_OK);
        CHECK(h == 100 && n == 1 && !memcmp(th, tip, 32));
        ch[0] ^= 1;   /* an old challenge */
        CHECK_EQ(gz_twm_check_status(ctx, &s, ch, a, &h, th, &n, &reason), GZ_TWM_BAD);
        /* a status whose tower signature was tampered with: not believed */
        randombytes_buf(ch, 32);
        gz_twm_req_status(ctx, &s, ch, &q);
        corrupt_tower_sig = 1;
        a = rt(e, &q);
        corrupt_tower_sig = 0;
        CHECK_EQ(gz_twm_check_status(ctx, &s, ch, a, &h, th, &n, &reason), GZ_TWM_BAD);
    }
    /* extend: a new shared retain_until is unacknowledged until the tower says so */
    {
        gz_twm_item *it;
        CHECK_EQ(gz_twm_ledger_retain(&l, loc, 400), 0);
        CHECK_EQ(gz_twm_ledger_live(&l, 100), 0);
        /* the old acknowledgement does not cover the new retain_until: due for sending again */
        CHECK(gz_twm_ledger_due(&l, 99999999) == gz_twm_ledger_find(&l, loc));
        CHECK(gz_twm_ledger_retain(&l, loc, 300) != 0);   /* never lowered */
        it = gz_twm_ledger_find(&l, loc);
        gz_twm_req_extend(ctx, &s, loc, 400, &q);
        a = rt(e, &q);
        CHECK_EQ(gz_twm_check_stored(ctx, &s, it->kind, loc, 400, it->blob, it->blob_len, a, &ack, &reason), GZ_TWM_OK);
        CHECK_EQ(gz_twm_ledger_ack(&l, &ack), 0);
        CHECK_EQ(gz_twm_ledger_live(&l, 300), 1);
    }
    gz_twm_ledger_free(&l);
    jfree(&j);
    gz_twm_session_wipe(&s);
    tws_engine_free(e);
}

/* ------------------------------------------------- liveness and counting */

static uint8_t chain_hash[20][32];
static int hash_at(void *c, uint32_t h, uint8_t out[32])
{
    (void)c;
    if (h >= 20) return -1;
    memcpy(out, chain_hash[h], 32);
    return 0;
}

static void test_light(void)
{
    /* local-api.md 20.2.1: green within one interval, amber within a day, red beyond, grey never */
    CHECK_EQ(gz_twm_last_heard(0, 100000, 3600), GZ_TWM_GREY);
    CHECK_EQ(gz_twm_last_heard(100000, 100000, 3600), GZ_TWM_GREEN);
    CHECK_EQ(gz_twm_last_heard(100000 - 3600, 100000, 3600), GZ_TWM_GREEN);
    CHECK_EQ(gz_twm_last_heard(100000 - 3601, 100000, 3600), GZ_TWM_AMBER);
    CHECK_EQ(gz_twm_last_heard(100000 - 86400, 100000, 3600), GZ_TWM_AMBER);
    CHECK_EQ(gz_twm_last_heard(100000 - 86401, 100000, 3600), GZ_TWM_RED);
    CHECK_EQ(gz_twm_last_heard(100500, 100000, 3600), GZ_TWM_GREEN);   /* a clock step back */
    CHECK_EQ(gz_twm_last_heard(1000, 100000, 200000), GZ_TWM_RED);     /* an interval above a day: beyond a day is red */
    CHECK_EQ(gz_twm_last_heard(50000, 100000, 200000), GZ_TWM_GREEN);
}

static void test_liveness(void)
{
    uint8_t other[32], hosts[2][33], k[33];
    unsigned i;
    for (i = 0; i < 20; i++) memset(chain_hash[i], (int)i, 32);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_LIVE);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 17, chain_hash[17], 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_LIVE);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 16, chain_hash[16], 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_BEHIND);
    memset(other, 0xee, 32);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, other, 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_BEHIND);   /* off our chain */
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 20, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_BEHIND);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, chain_hash[19], 2, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_LOST_DATA);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_LOST), GZ_TWM_LOST_DATA);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_NONE), GZ_TWM_LOST_DATA);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_BAD, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_OK), GZ_TWM_NOT_ANSWERING);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_REFUSED, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_OK),
             GZ_TWM_NOT_ANSWERING);
    CHECK_EQ(gz_twm_liveness(GZ_TWM_OK, 19, chain_hash[19], 3, 19, hash_at, NULL, 3, GZ_TWM_BAD), GZ_TWM_NOT_ANSWERING);
    /* counting copies (7.2) */
    memcpy(k, tower_key, 33);
    memset(hosts, 0x22, sizeof hosts);
    CHECK_EQ(gz_twm_counts(GZ_TWM_LIVE, 0, k, (const uint8_t(*)[33])hosts, 2), 1);
    CHECK_EQ(gz_twm_counts(GZ_TWM_LIVE, 1, k, (const uint8_t(*)[33])hosts, 2), 0);          /* marked */
    memcpy(hosts[1], k, 33);
    hosts[1][0] = (uint8_t)(k[0] == 2 ? 3 : 2);                                              /* the other parity */
    CHECK_EQ(gz_twm_counts(GZ_TWM_LIVE, 0, k, (const uint8_t(*)[33])hosts, 2), 0);          /* the host's node key */
    CHECK_EQ(gz_twm_counts(GZ_TWM_BEHIND, 0, k, NULL, 0), 0);
    CHECK_EQ(gz_twm_counts(GZ_TWM_LOST_DATA, 0, k, NULL, 0), 0);
    /* watch_by (2.5) */
    {
        uint32_t r[3] = {5000, 4000, 9000};
        CHECK_EQ(gz_twm_watch_by(10000, r, 3), 3856);
        CHECK_EQ(gz_twm_watch_by(3000, r, 3), 3000);
        CHECK_EQ(gz_twm_watch_by(0, r, 0), 0);
    }
    /* r02 (WT-T22): a blob whose retain_until is at or below 144 makes the date 0, "run now", and
       a later blob never moves it back out, in either order */
    {
        uint32_t lo_first[3] = {100, 50000, 9000}, lo_last[3] = {50000, 9000, 144};
        CHECK_EQ(gz_twm_watch_by(0, lo_first, 3), 0);
        CHECK_EQ(gz_twm_watch_by(0, lo_last, 3), 0);
        CHECK_EQ(gz_twm_watch_by(20000, lo_first, 3), 0);
    }
}

/* ------------------------------------- factory blobs: backfill, scan (2.4.1) */

typedef struct scanctx {
    gz_tw_engine *e;
    const uint8_t *root;
    unsigned found_blobs;
    uint64_t fail_at;   /* this j is not answered (once per fails) */
    unsigned fails;
} scanctx;

static int present(void *c, uint64_t j);

/* A whole scan that must complete: the count, *next set. */
static size_t scan_all(scanctx *sc, uint64_t *found, uint64_t *next)
{
    gz_twm_scan_state st;
    memset(&st, 0, sizeof st);
    CHECK_EQ(gz_twm_scan(&st, present, sc, found, 64), GZ_TWM_SCAN_DONE);
    *next = st.next;
    return st.n;
}

static int present(void *c, uint64_t j)
{
    scanctx *s = c;
    gz_tww_msg q;
    const gz_tww_msg *a;
    int ok = 0;
    if (j == s->fail_at && s->fails) {
        s->fails--;
        return -1;   /* refused, or the connection dropped */
    }
    size_t off = 2;
    unsigned n, i;
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_BACKUP_READ;
    gz_tw_fb_locator(s->root, tower_key, j, q.locator);
    gz_tww_set(&q, GZ_TWW_R_LOCATOR);
    a = rt(s->e, &q);
    if (a->kind != GZ_TWW_K_BACKUP_BLOB || gz_tww_blobs_each(a->blobs, a->blobs_len, NULL, NULL) < 0) return 0;
    n = (unsigned)(a->blobs[0] << 8 | a->blobs[1]);
    for (i = 0; i < n; i++) {
        size_t len = (size_t)a->blobs[off] << 24 | (size_t)a->blobs[off + 1] << 16 | (size_t)a->blobs[off + 2] << 8 |
                     a->blobs[off + 3];
        gz_twm_fb fb;
        uint8_t *pt;
        if (gz_twm_fb_open(s->root, tower_key, j, a->blobs + off + 4, len, &fb, &pt) == 0) {
            ok = 1;
            s->found_blobs++;
            free(pt);
        }
        off += 4 + len;
    }
    return ok;
}

static void store_fb(gz_tw_engine *e, gz_twm_session *s, const uint8_t root[32], uint64_t j, uint8_t status,
                     uint32_t retain, uint8_t **keep, size_t *keep_len)
{
    gz_twm_fb fb;
    gz_tww_msg q;
    const gz_tww_msg *a;
    gz_twm_ack ack;
    uint8_t nonce[24], loc[16], *blob;
    size_t len;
    uint16_t reason;
    memset(&fb, 0, sizeof fb);
    fb.j = j;
    fb.status = status;
    randombytes_buf(nonce, 24);
    CHECK(gz_twm_fb_seal(root, tower_key, nonce, &fb, &blob, &len, loc) == 0);
    gz_twm_req_store(ctx, s, GZ_TW_BLOB_BACKUP, loc, retain, blob, len, &q);
    a = rt(e, &q);
    CHECK_EQ(gz_twm_check_stored(ctx, s, GZ_TW_BLOB_BACKUP, loc, retain, blob, len, a, &ack, &reason), GZ_TWM_OK);
    if (keep) {
        *keep = blob;
        *keep_len = len;
    } else {
        free(blob);
    }
}

static void test_factory_blobs(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_twm_session s, s2;
    gz_tww_msg q;
    uint8_t root[32], tip[32] = {2}, *kept1 = NULL;
    size_t kept1_len = 0;
    uint64_t found[64], next = 0;
    scanctx sc;
    gz_tw_engine_set_tip(e, 100, tip);
    randombytes_buf(root, 32);
    CHECK(twms_open(&s, tower_key, 1024) == 0);
    gz_twm_req_open(ctx, &s, 3, &q);
    CHECK(rt(e, &q)->kind == GZ_TWW_K_SESSION_OPENED);
    /* the seed-only scan: j 0 to 2 written, the scan finds them and says j 3 is next */
    store_fb(e, &s, root, 0, GZ_TWM_FB_ENDED, 500, NULL, NULL);
    store_fb(e, &s, root, 1, GZ_TWM_FB_LIVE, 500, &kept1, &kept1_len);
    store_fb(e, &s, root, 2, GZ_TWM_FB_LIVE, 500, NULL, NULL);
    sc.e = e;
    sc.root = root;
    sc.found_blobs = 0;
    sc.fail_at = 0;
    sc.fails = 0;
    CHECK_EQ(scan_all(&sc, found, &next), 3);
    CHECK(next == 3 && found[0] == 0 && found[2] == 2 && sc.found_blobs == 3);
    /* a j the tower does not answer stops the scan as incomplete, never as missing (rev2nd196 F2):
       not answered at j = 2 (present) and again at j = 6 (missing); each time resumed from that j */
    {
        gz_twm_scan_state st;
        memset(&st, 0, sizeof st);
        sc.found_blobs = 0;
        sc.fail_at = 2;
        sc.fails = 3;
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_RETRY);
        CHECK(st.n == 2 && st.i == 2);
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_RETRY);   /* still not answered */
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_RETRY);
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_DONE);
        CHECK(st.n == 3 && st.next == 3 && found[2] == 2);
        memset(&st, 0, sizeof st);
        sc.fail_at = 6;
        sc.fails = 1;
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_RETRY);
        CHECK(st.i == 6 && st.missing == 3);
        CHECK_EQ(gz_twm_scan(&st, present, &sc, found, 64), GZ_TWM_SCAN_DONE);
        CHECK(st.n == 3 && st.next == 3 && st.i == 11);
        sc.fails = 0;
    }
    /* a stale restore reused j = 1 under a new session: two blobs, both found and decrypted */
    CHECK(twms_open(&s2, tower_key, 1024) == 0);
    gz_twm_req_open(ctx, &s2, 3, &q);
    CHECK(rt(e, &q)->kind == GZ_TWW_K_SESSION_OPENED);
    store_fb(e, &s2, root, 1, GZ_TWM_FB_LIVE, 500, NULL, NULL);
    sc.found_blobs = 0;
    CHECK_EQ(scan_all(&sc, found, &next), 3);
    CHECK_EQ(sc.found_blobs, 4);
    /* the gap rule: j 0 to 2 missing then 11 present is not reached (8 consecutive missing stop it) */
    {
        uint8_t root2[32];
        randombytes_buf(root2, 32);
        store_fb(e, &s, root2, 11, GZ_TWM_FB_LIVE, 500, NULL, NULL);
        sc.root = root2;
        sc.found_blobs = 0;
        CHECK_EQ(scan_all(&sc, found, &next), 0);
        CHECK_EQ(next, 0);
        sc.root = root;
    }
    /* re-store byte for byte under a new session after a restore: the tower takes the identical bytes */
    {
        gz_tww_msg q2;
        const gz_tww_msg *a;
        gz_twm_ack ack;
        uint8_t loc[16];
        uint16_t reason;
        gz_twm_session s3;
        CHECK(twms_open(&s3, tower_key, 1024) == 0);
        gz_twm_req_open(ctx, &s3, 3, &q2);
        CHECK(rt(e, &q2)->kind == GZ_TWW_K_SESSION_OPENED);
        gz_tw_fb_locator(root, tower_key, 1, loc);
        gz_twm_req_store(ctx, &s3, GZ_TW_BLOB_BACKUP, loc, 600, kept1, kept1_len, &q2);
        a = rt(e, &q2);
        CHECK_EQ(gz_twm_check_stored(ctx, &s3, GZ_TW_BLOB_BACKUP, loc, 600, kept1, kept1_len, a, &ack, &reason),
                 GZ_TWM_OK);
        /* and s2, which holds another blob there, is refused a different one (2.1) */
        gz_twm_req_store(ctx, &s2, GZ_TW_BLOB_BACKUP, loc, 600, kept1, kept1_len, &q2);
        a = rt(e, &q2);
        CHECK_EQ(gz_twm_check_stored(ctx, &s2, GZ_TW_BLOB_BACKUP, loc, 600, kept1, kept1_len, a, &ack, &reason),
                 GZ_TWM_REFUSED);
        CHECK_EQ(reason, GZ_TW_R_DIFFERENT_BLOB);
        gz_twm_session_wipe(&s3);
    }
    /* a tower added after three factories ended: three tombstones and the live blob, counted only once all four are
     * acknowledged (TB-M4's added-tower test) */
    {
        uint8_t have[4] = {0, 0, 0, 0}, kept[4] = {0, 0, 0, 1}, act[4];
        gz_tw_fb_plan(3, have, kept, act);
        CHECK(act[0] == GZ_TW_FB_TOMBSTONE && act[1] == GZ_TW_FB_TOMBSTONE && act[2] == GZ_TW_FB_TOMBSTONE &&
              act[3] == GZ_TW_FB_RESTORE);
        CHECK(!gz_tw_fb_counts(3, have));
        have[3] = 1;
        CHECK(!gz_tw_fb_counts(3, have));
        have[0] = have[1] = 1;
        CHECK(!gz_tw_fb_counts(3, have));
        have[2] = 1;
        CHECK(gz_tw_fb_counts(3, have));
    }
    free(kept1);
    gz_twm_session_wipe(&s);
    gz_twm_session_wipe(&s2);
    tws_engine_free(e);
}

/* ------------------------------------------- the tower's own refusals over the wire */

static void test_serve_refusals(void)
{
    gz_tw_terms t = terms();
    gz_tw_engine *e = tws_engine_new(tower_sk, &t, NULL, NULL);
    gz_twm_session s, stranger;
    gz_tww_msg q;
    const gz_tww_msg *a;
    uint8_t tip[32] = {3}, loc[16], blob[1040], ch[32];
    gz_tw_engine_set_tip(e, 100, tip);
    CHECK(twms_open(&s, tower_key, 1024) == 0);
    CHECK(twms_open(&stranger, tower_key, 1024) == 0);
    gz_twm_req_open(ctx, &s, 3, &q);
    CHECK(rt(e, &q)->kind == GZ_TWW_K_SESSION_OPENED);
    randombytes_buf(loc, 16);
    randombytes_buf(blob, sizeof blob);
    gz_twm_req_store(ctx, &s, 1, loc, 150, blob, sizeof blob, &q);
    CHECK(rt(e, &q)->kind == GZ_TWW_K_STORED);
    /* a stranger who knows the session key but not its secret: check and status refused bad_signature */
    randombytes_buf(ch, 32);
    gz_twm_req_check(ctx, &stranger, loc, ch, &q);
    memcpy(q.session, s.pub, 32);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_REJECT && a->reason == GZ_TW_R_BAD_SIGNATURE && a->request_kind == GZ_TWW_K_CHECK);
    gz_twm_req_status(ctx, &stranger, ch, &q);
    memcpy(q.session, s.pub, 32);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_REJECT && a->reason == GZ_TW_R_BAD_SIGNATURE);
    /* backup_read of a state blob's locator: "none", byte for byte as an unknown locator */
    {
        uint8_t first[64], l2[16];
        size_t n1, n2;
        memset(&q, 0, sizeof q);
        q.kind = GZ_TWW_K_BACKUP_READ;
        memcpy(q.locator, loc, 16);
        gz_tww_set(&q, GZ_TWW_R_LOCATOR);
        a = rt(e, &q);
        CHECK(a->kind == GZ_TWW_K_BACKUP_BLOB && a->blobs_len == 2 && a->blobs[0] == 0 && a->blobs[1] == 0);
        CHECK(gz_tww_encode(a, first, sizeof first, &n1) == GZ_TWW_OK);
        randombytes_buf(l2, 16);
        memcpy(q.locator, l2, 16);
        a = rt(e, &q);
        {
            uint8_t second[64];
            CHECK(gz_tww_encode(a, second, sizeof second, &n2) == GZ_TWW_OK && n1 == n2);
            CHECK(!memcmp(first + GZ_TWW_HDR + 2 + 16, second + GZ_TWW_HDR + 2 + 16, n1 - GZ_TWW_HDR - 18));
        }
    }
    /* an answer kind sent to the tower: bad_request */
    memset(&q, 0, sizeof q);
    q.kind = GZ_TWW_K_DELETED;
    memcpy(q.locator, loc, 16);
    gz_tww_set(&q, GZ_TWW_R_LOCATOR);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_REJECT && a->reason == GZ_TW_R_BAD_REQUEST && !memcmp(a->locator, loc, 16));
    /* a store of an unknown blob kind: bad_request */
    gz_twm_req_store(ctx, &s, 7, loc, 150, blob, sizeof blob, &q);
    a = rt(e, &q);
    CHECK(a->kind == GZ_TWW_K_REJECT && a->reason == GZ_TW_R_BAD_REQUEST);
    gz_twm_session_wipe(&s);
    gz_twm_session_wipe(&stranger);
    tws_engine_free(e);
}

/* ------------------------------------------------------------ sessions */

static void unhex_n(const char *h, uint8_t *out, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1) abort();
        out[i] = (uint8_t)v;
    }
}

/* n - k, the other secret BIP 340 may sign with (an odd y). */
static void negate(const uint8_t k[32], uint8_t out[32])
{
    static const uint8_t N[32] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                  0xff, 0xff, 0xff, 0xff, 0xfe, 0xba, 0xae, 0xdc, 0xe6, 0xaf, 0x48,
                                  0xa0, 0x3b, 0xbf, 0xd2, 0x5e, 0x8c, 0xd0, 0x36, 0x41, 0x41};
    int i, borrow = 0;
    for (i = 31; i >= 0; i--) {
        int d = N[i] - k[i] - borrow;
        borrow = d < 0;
        out[i] = (uint8_t)(d + (borrow ? 256 : 0));
    }
}

static int all_zero(const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (p[i]) return 0;
    return 1;
}

static int holds(const void *mem, size_t n, const uint8_t k[32])
{
    const uint8_t *p = mem;
    size_t i;
    for (i = 0; i + 32 <= n; i++)
        if (!memcmp(p + i, k, 32)) return 1;
    return 0;
}

/* The KV_TOWER_SESSION row of the test seed on regtest at (epoch, t). */
static size_t kv_row(uint32_t epoch, uint32_t t)
{
    size_t i;
    for (i = 0; i < sizeof KV_TOWER_SESSION / sizeof KV_TOWER_SESSION[0]; i++)
        if (KV_TOWER_SESSION[i].seed == 0 && KV_TOWER_SESSION[i].net == GZW_NET_REGTEST &&
            KV_TOWER_SESSION[i].epoch == epoch && KV_TOWER_SESSION[i].t == t)
            return i;
    abort();
}

/* signer-process.md 5.9 (SP-8, B0-6): a session's key is the signer's
 * session key t; the program holds t and the public key, journalled before
 * first use, and never a secret byte of the key: not in the session, the
 * journal record, the requests on the wire, nor the signer's memory after
 * the call. A restore's new epoch gives other keys, and an old session does
 * not resume under it. */
static void test_sessions(void)
{
    gz_twm_session s, s2;
    gz_twm_session_rec r;
    gz_tww_msg q;
    gz_signer_t *sg = twms_signer_at(0);
    uint8_t sec[32], neg[32], want[33], loc[16], blob[64], h[32], d[32], wire[4096], sig1[64];
    size_t i, n0, len;
    size_t row = kv_row(0, 0);
    unhex_n(KV_TOWER_SESSION[row].sec, sec, 32);
    unhex_n(KV_TOWER_SESSION[row].pub, want, 33);
    negate(sec, neg);
    twms_next_t = 0;
    n0 = twms_nrec;
    /* a journal that cannot sync: no session, nothing usable */
    twms_journal_fails = -1;
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, twms_journal, NULL) == -1);
    CHECK(s.sg == NULL && twms_nrec == n0);
    CHECK(gz_twm_req_open(ctx, &s, 3, &q) != 0 && all_zero(q.signature, 64));
    /* any nonzero answer is "not synced", a positive one too (review B Low-2) */
    twms_journal_fails = 1;
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, twms_journal, NULL) == -1);
    CHECK(s.sg == NULL && twms_nrec == n0 && all_zero(s.pub, 32));
    CHECK(gz_twm_req_open(ctx, &s, 3, &q) != 0 && all_zero(q.signature, 64));
    twms_journal_fails = 0;
    /* no journal at all: refused */
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, NULL, NULL) == -1);
    /* a locked signer: no session, no record */
    twms_seed.locked = 1;
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, twms_journal, NULL) == -1 && twms_nrec == n0);
    twms_seed.locked = 0;
    /* t = 2^31: refused by the signer */
    CHECK(gz_twm_session_open(&s, sg, 0x80000000u, tower_key, 1024, twms_journal, NULL) == -1 && twms_nrec == n0);
    /* session 0: its record is t, the tower, the public key and the size */
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, twms_journal, NULL) == 0);
    CHECK(twms_nrec == n0 + 1);
    r = twms_rec[n0];
    CHECK(r.t == 0 && !memcmp(r.tower_key, tower_key, 33) && r.state_blob_size == 1024);
    CHECK(!memcmp(r.pub, want + 1, 32) && !memcmp(s.pub, want + 1, 32));
    /* requests: signed by session 0's key over their own digest; two of one store differ (K20) */
    gz_twm_req_open(ctx, &s, 3, &q);
    gz_tw_digest_session(tower_key, want + 1, 1024, d);
    CHECK(gz_tw_verify(ctx, want + 1, d, q.signature) == 0);
    CHECK(gz_tww_encode(&q, wire, sizeof wire, &len) == GZ_TWW_OK);
    CHECK(!holds(wire, len, sec) && !holds(wire, len, neg));
    memset(loc, 0x11, 16);
    memset(blob, 0x22, sizeof blob);
    gz_tw_sha256(blob, sizeof blob, h);
    gz_tw_digest_store(loc, 1, 150, h, d);
    CHECK(gz_twm_req_store(ctx, &s, 1, loc, 150, blob, sizeof blob, &q) == 0);
    CHECK(gz_tw_verify(ctx, want + 1, d, q.signature) == 0);
    memcpy(sig1, q.signature, 64);
    CHECK(gz_tww_encode(&q, wire, sizeof wire, &len) == GZ_TWW_OK);
    CHECK(!holds(wire, len, sec) && !holds(wire, len, neg));
    CHECK(gz_twm_req_store(ctx, &s, 1, loc, 150, blob, sizeof blob, &q) == 0);
    CHECK(memcmp(sig1, q.signature, 64) != 0 && gz_tw_verify(ctx, want + 1, d, q.signature) == 0);
    /* the secret is nowhere the program can read: the session, the record,
     * and the signer's own memory after the calls (derived per call, wiped) */
    CHECK(!holds(&s, sizeof s, sec) && !holds(&s, sizeof s, neg));
    CHECK(!holds(&r, sizeof r, sec) && !holds(&r, sizeof r, neg));
    CHECK(!holds(sg, gz_signer_size(), sec) && !holds(sg, gz_signer_size(), neg));
    /* session 1 toward the same tower: another key, its own record */
    CHECK(gz_twm_session_open(&s2, sg, 1, tower_key, 1024, twms_journal, NULL) == 0);
    unhex_n(KV_TOWER_SESSION[kv_row(0, 1)].pub, want, 33);
    CHECK(!memcmp(s2.pub, want + 1, 32) && memcmp(s2.pub, s.pub, 32) != 0);
    CHECK(twms_nrec == n0 + 2 && twms_rec[n0 + 1].t == 1);
    gz_twm_session_wipe(&s2);
    /* a restart resumes session 1 from its record (review A of #267, Minor-1):
     * it is t = 1 again, and a request signed after the resume verifies under
     * session 1's key, not session 0's */
    {
        gz_twm_session_rec r1 = twms_rec[n0 + 1];
        uint8_t x0[32];
        memcpy(x0, s.pub, 32);
        CHECK(gz_twm_session_resume(&s2, sg, &r1) == 0);
        CHECK(s2.t == 1 && !memcmp(s2.pub, r1.pub, 32) && !memcmp(s2.pub, want + 1, 32));
        CHECK(!memcmp(s2.tower_key, tower_key, 33) && s2.state_blob_size == 1024);
        CHECK(gz_twm_req_store(ctx, &s2, 1, loc, 150, blob, sizeof blob, &q) == 0);
        gz_tw_digest_store(loc, 1, 150, h, d);
        CHECK(gz_tw_verify(ctx, r1.pub, d, q.signature) == 0);
        CHECK(gz_tw_verify(ctx, x0, d, q.signature) != 0);
        gz_twm_req_open(ctx, &s2, 3, &q);
        gz_tw_digest_session(tower_key, r1.pub, 1024, d);
        CHECK(!memcmp(q.session, r1.pub, 32) && gz_tw_verify(ctx, r1.pub, d, q.signature) == 0);
        gz_twm_session_wipe(&s2);
    }
    /* a restart: the record gives the same session back */
    gz_twm_session_wipe(&s);
    CHECK(all_zero((const uint8_t *)&s, sizeof s));
    CHECK(gz_twm_session_resume(&s, sg, &r) == 0 && !memcmp(s.pub, r.pub, 32) && s.t == 0);
    gz_twm_session_wipe(&s);
    /* a record whose key is not the signer's: refused */
    {
        gz_twm_session_rec bad = r;
        bad.pub[0] ^= 1;
        CHECK(gz_twm_session_resume(&s, sg, &bad) == -1 && s.sg == NULL);
        bad = r;
        bad.t = 1;
        CHECK(gz_twm_session_resume(&s, sg, &bad) == -1);
    }
    /* a restore: the new epoch derives other keys; the old session does not resume */
    sg = twms_signer_at(1);
    CHECK(gz_twm_session_resume(&s, sg, &r) == -1);
    CHECK(gz_twm_session_open(&s, sg, 0, tower_key, 1024, twms_journal, NULL) == 0);
    unhex_n(KV_TOWER_SESSION[kv_row(1, 0)].pub, want, 33);
    CHECK(!memcmp(s.pub, want + 1, 32) && memcmp(s.pub, r.pub, 32) != 0);
    gz_twm_session_wipe(&s);
    twms_signer_at(0);
    for (i = 0; i < 32; i++) sec[i] = neg[i] = 0;
}

int main(void)
{
    if (sodium_init() < 0) return 1;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tw_sha256((const uint8_t *)"tower", 5, tower_sk);
    if (tws_pubkeys(tower_sk, NULL, tower_key)) return 1;
    addr[15] = 9;
    memcpy(prefix, addr, 15);
    test_plaintexts();
    test_store_and_ack();
    test_liveness();
    test_light();
    test_factory_blobs();
    test_serve_refusals();
    test_sessions();
    secp256k1_context_destroy(ctx);
    return tw_done("tower_member");
}
