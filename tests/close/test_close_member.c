/* The member's side of the cooperative close after its checks (core/close
 * close_member.c; spec/close.md draft 3, 6.1, 6.6, 7, 8). Every test asserts
 * what is saved (each close_status state, in order, with its amount and
 * height), what is broadcast (the same bytes, never another close), what is
 * watched and until when, and whether the member is paused.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/close_member.h"
#include "gazpacho/envelope.h"
#include "../check.h"

#include <string.h>

static uint8_t SCOPE[32], FUND_TXID[32], CHECK1[32], CHECK2[32], ROUND1[32], ROUND2[32];
static uint8_t TX1[200], TX2[200], TXID1[32], TXID2[32], OTHER_TXID[32];
#define B 6u

static gz_action_t slots[64];
static uint8_t bytes[1 << 17];

static void setup(void)
{
    for (int i = 0; i < 32; i++) {
        SCOPE[i] = (uint8_t)(0x10 + i); FUND_TXID[i] = (uint8_t)(0x20 + i);
        CHECK1[i] = (uint8_t)(0x30 + i); CHECK2[i] = (uint8_t)(0x40 + i);
        ROUND1[i] = (uint8_t)(0x50 + i); ROUND2[i] = (uint8_t)(0x60 + i);
        TXID1[i] = (uint8_t)(0x70 + i); TXID2[i] = (uint8_t)(0x80 + i); OTHER_TXID[i] = (uint8_t)(0x90 + i);
    }
    memset(TX1, 0xa1, sizeof TX1);
    memset(TX2, 0xa2, sizeof TX2);
}

/* the node's end hook: counts, and adds one record to the burial batch */
static int g_ends;
static uint8_t g_end_state;
static uint64_t g_end_amount;
static gz_status_t on_end(void *ctx, const uint8_t scope[32], uint8_t state, uint64_t amount, gz_action_list_t *out,
                          size_t save_at)
{
    static const uint8_t ended[1] = {6};
    gz_record_t r = {0x0007000cu, {ended, 1}};
    (void)ctx;
    CHECK(memcmp(scope, SCOPE, 32) == 0);
    g_ends++; g_end_state = state; g_end_amount = amount;
    return gz_action_list_save_append(out, save_at, &r, 1);
}

static void fresh(gz_cm_t *cm)
{
    gz_cm_init(cm, SCOPE, FUND_TXID, 1, B, on_end, NULL);
    g_ends = 0; g_end_state = 0; g_end_amount = 0;
}

static void list(gz_action_list_t *l) { gz_action_list_init(l, slots, 64, bytes, sizeof bytes); }

/* A view that passes every readiness check, b = `b`. */
static void view(gz_close_member_t *m, uint64_t b)
{
    memset(m, 0, sizeof *m);
    m->live = m->epoch_current = m->profile_ok = 1;
    m->interim = 1;
    m->have_tip = 1; m->tip = 500; m->end_height = 1000; m->e_life = 400;
    m->funding_buried_unspent = 1;
    m->approved = 1;
    m->channel_quiet = 1;
    m->gate_open = 1;
    m->b = b;
}

static void check_msg(gz_close_check_t *c, const uint8_t id[32], uint32_t pause_ms)
{
    memset(c, 0, sizeof *c);
    gz_close_outpoint(FUND_TXID, 1, c->funding);
    memcpy(c->check_id, id, 32);
    c->answer_due_ms = 1000;
    c->pause_ms = pause_ms;
}

/* The state of the close_status in SAVE `a`'s record k, or 0. */
static int status_of(const gz_action_t *a, size_t k, uint64_t *amount, uint32_t *height)
{
    gz_bytes_t v;
    if (a->kind != GZ_ACTION_SAVE || k >= a->u.save.n_records || a->u.save.records[k].type != GZ_CLOSE_REC_STATUS) return 0;
    gz_bytes_t s = a->u.save.records[k].bytes;
    if (amount && gz_rec_find(s, GZ_CS_F_AMOUNT, &v) == 1) *amount = gz_get_u64(v.data);
    if (height && gz_rec_find(s, GZ_CS_F_HEIGHT, &v) == 1) *height = gz_get_u32(v.data);
    return gz_rec_find(s, GZ_CS_F_STATE, &v) == 1 ? v.data[0] : 0;
}

static size_t count_kind(const gz_action_list_t *l, gz_action_kind_t k)
{
    size_t n = 0;
    for (size_t i = 0; i < l->count; i++) n += l->slots[i].kind == k;
    return n;
}

/* Every SAVE of the list replayed into `cm` (a restart's journal). */
static void replay(gz_cm_t *cm, const gz_action_list_t *l)
{
    for (size_t i = 0; i < l->count; i++)
        if (l->slots[i].kind == GZ_ACTION_SAVE)
            for (size_t k = 0; k < l->slots[i].u.save.n_records; k++)
                if (l->slots[i].u.save.records[k].type == GZ_CLOSE_REC_STATUS ||
                    l->slots[i].u.save.records[k].type == GZ_CLOSE_REC_APPROVAL)
                    CHECK(gz_cm_load(cm, &l->slots[i].u.save.records[k]) == GZ_OK);
}

/* 6.1: ready pauses under the check, states b; not ready changes nothing. */
static void test_answer(void)
{
    gz_cm_t cm;
    gz_close_member_t v;
    gz_close_check_t c;
    gz_close_answer_t a;
    fresh(&cm);
    view(&v, 0);
    v.approved = 0; v.declined = 1;
    check_msg(&c, CHECK1, 5000);
    gz_cm_answer(&cm, &v, &c, 100, 0, &a);
    CHECK(!a.ready && a.reason == GZ_CLOSE_A_NOT_APPROVED && !gz_cm_paused(&cm, 0) && gz_cm_answered(&cm) == NULL);
    v.approved = 1; v.declined = 0;
    v.b = 30000;
    gz_cm_answer(&cm, &v, &c, 100, 0, &a);
    CHECK(a.ready && a.reason == 0 && a.balance_sat == 30000 && memcmp(a.check_id, CHECK1, 32) == 0);
    CHECK(gz_cm_paused(&cm, 0) && gz_cm_answered(&cm) && memcmp(gz_cm_answered(&cm), CHECK1, 32) == 0);
    uint8_t fund[36];
    gz_close_outpoint(FUND_TXID, 1, fund);
    CHECK(memcmp(a.funding, fund, 36) == 0);
    /* another factory's funding: not ready, reason 5 */
    gz_close_check_t other = c;
    other.funding[0] ^= 1;
    gz_cm_answer(&cm, &v, &other, 100, 0, &a);
    CHECK(!a.ready && a.reason == GZ_CLOSE_A_CHAIN);
    /* a gate closed: reason 2, and the existing pause is not lifted by a refused answer */
    v.gate_open = 0;
    gz_cm_answer(&cm, &v, &c, 200, 0, &a);
    CHECK(!a.ready && a.reason == GZ_CLOSE_A_LOCKED && gz_cm_paused(&cm, 0));
}

/* R1 and 6.5: the same check again is answered afresh; a new check while a partial is out is busy. */
static void test_same_and_new_check(void)
{
    gz_cm_t cm;
    gz_close_member_t v;
    gz_close_check_t c1, c2;
    gz_close_answer_t a;
    fresh(&cm);
    view(&v, 12345);
    check_msg(&c1, CHECK1, 5000);
    check_msg(&c2, CHECK2, 5000);
    gz_cm_answer(&cm, &v, &c1, 0, 0, &a);
    CHECK(a.ready);
    gz_cm_answer(&cm, &v, &c1, 10, 1, &a);                     /* partial out: the same check, the same b */
    CHECK(a.ready && a.balance_sat == 12345);
    gz_cm_answer(&cm, &v, &c2, 20, 1, &a);
    CHECK(!a.ready && a.reason == GZ_CLOSE_A_BUSY && memcmp(gz_cm_answered(&cm), CHECK1, 32) == 0);
    gz_cm_answer(&cm, &v, &c2, 30, 0, &a);                     /* nothing out: the new check replaces it */
    CHECK(a.ready && memcmp(gz_cm_answered(&cm), CHECK2, 32) == 0);
}

/* 6.6 and R2: cancel, pause_ms and a round's end unpause, never while a partial signature is out
 * (T-CL-18). */
static void test_unpause_rules(void)
{
    gz_cm_t cm;
    gz_close_member_t v;
    gz_close_check_t c;
    gz_close_answer_t a;
    view(&v, 0);
    check_msg(&c, CHECK1, 1000);

    fresh(&cm);
    gz_cm_answer(&cm, &v, &c, 0, 0, &a);
    CHECK(gz_cm_cancel(&cm, CHECK2, 0) == 1);                  /* another check's cancel: still paused */
    CHECK(gz_cm_cancel(&cm, CHECK1, 1) == 1 && gz_cm_paused(&cm, 1));   /* partial out: stays paused */
    CHECK(gz_cm_cancel(&cm, CHECK1, 0) == 0 && !gz_cm_paused(&cm, 0));

    fresh(&cm);
    gz_cm_answer(&cm, &v, &c, 0, 0, &a);
    CHECK(gz_cm_tick(&cm, 999, 0) == 1);                       /* before pause_ms */
    CHECK(gz_cm_tick(&cm, 1000, 1) == 1);                      /* due, but a partial is out */
    CHECK(gz_cm_tick(&cm, 1000, 0) == 0 && !gz_cm_paused(&cm, 0));

    fresh(&cm);
    gz_cm_answer(&cm, &v, &c, 0, 0, &a);
    gz_cm_proposed(&cm, CHECK1);
    CHECK(gz_cm_tick(&cm, 50000, 0) == 1);                     /* a proposal taken: the round decides */
    CHECK(gz_cm_round_ended(&cm, 1) == 1);                     /* Aborted, but Unfinished elsewhere: paused */
    CHECK(gz_cm_round_ended(&cm, 0) == 0 && !gz_cm_paused(&cm, 0));
    /* a durable pause with nothing in memory (after a restart, MJ2): paused while the partial is out */
    fresh(&cm);
    CHECK(gz_cm_paused(&cm, 1) && !gz_cm_paused(&cm, 0));
}

/* The person's word is saved and replayed. */
static void test_approval(void)
{
    gz_cm_t cm, back;
    gz_action_list_t l;
    fresh(&cm);
    list(&l);
    CHECK(gz_cm_approve(&cm, GZ_CA_APPROVED, 1234, &l) == GZ_OK && l.count == 1 && l.slots[0].kind == GZ_ACTION_SAVE);
    CHECK(l.slots[0].u.save.records[0].type == GZ_CLOSE_REC_APPROVAL && cm.approval == GZ_CA_APPROVED);
    CHECK(gz_cm_approve(&cm, GZ_CA_DECLINED, 2000, &l) == GZ_OK);
    CHECK(gz_cm_approve(&cm, 3, 2000, &l) == GZ_ERR_ARGUMENT && l.count == 2);
    fresh(&back);
    replay(&back, &l);
    CHECK(back.approval == GZ_CA_DECLINED && back.approval_ms == 2000);
}

/* 6.4 step 6 and 8: held (in the round_signed batch), sent before the first broadcast, the watches, the
 * broadcast of exactly the signed bytes; once. */
static void test_held(void)
{
    gz_cm_t cm;
    gz_action_list_t l;
    static const uint8_t other[4] = {1, 2, 3, 4};
    gz_record_t signed_rec = {0x00020008u, {other, 4}};
    gz_action_t s;
    uint64_t amount = 0;
    fresh(&cm);
    list(&l);
    memset(&s, 0, sizeof s);
    s.kind = GZ_ACTION_SAVE; s.u.save.records = &signed_rec; s.u.save.n_records = 1;
    CHECK(gz_action_list_add(&l, &s) == GZ_OK);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 30000, &l, 0) == GZ_OK);
    /* the round_signed batch now holds close_status 1 too */
    CHECK(l.slots[0].u.save.n_records == 2 && status_of(&l.slots[0], 1, &amount, NULL) == GZ_CS_HELD && amount == 30000);
    CHECK(l.count == 5);
    CHECK(status_of(&l.slots[1], 0, NULL, NULL) == GZ_CS_SENT);
    CHECK(l.slots[2].kind == GZ_ACTION_WATCH_OUTPOINT && memcmp(l.slots[2].u.watch_outpoint.outpoint.txid, FUND_TXID, 32) == 0 &&
          l.slots[2].u.watch_outpoint.outpoint.vout == 1 && l.slots[2].u.watch_outpoint.depth == B);
    CHECK(l.slots[3].kind == GZ_ACTION_WATCH_TX && memcmp(l.slots[3].u.watch_tx.txid, TXID1, 32) == 0 && l.slots[3].u.watch_tx.depth == B);
    CHECK(l.slots[4].kind == GZ_ACTION_BROADCAST && l.slots[4].u.broadcast.tx.len == sizeof TX1 &&
          memcmp(l.slots[4].u.broadcast.tx.data, TX1, sizeof TX1) == 0);
    size_t n = l.count;
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 30000, &l, SIZE_MAX) == GZ_OK && l.count == n);   /* once */
    /* holding it is a durable pause: a cancel does not lift it */
    CHECK(gz_cm_paused(&cm, 0) && gz_cm_cancel(&cm, CHECK1, 0) == 1);
}

/* R2: a held close keeps the pause it was answered under, with no partial out: its own check's cancel, the
 * pause_ms deadline and the round's end each leave the member paused (only the chain ends it). */
static void test_held_keeps_pause(void)
{
    gz_cm_t cm;
    gz_close_member_t v;
    gz_close_check_t c;
    gz_close_answer_t a;
    gz_action_list_t l;
    view(&v, 30000);
    check_msg(&c, CHECK1, 1000);
    for (int how = 0; how < 3; how++) {
        fresh(&cm);
        list(&l);
        gz_cm_answer(&cm, &v, &c, 0, 0, &a);
        CHECK(a.ready && a.balance_sat == 30000 && gz_cm_answered(&cm) != NULL);
        if (how != 1) gz_cm_proposed(&cm, CHECK1);                 /* tick: pause_ms decides only before a proposal */
        CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 30000, &l, SIZE_MAX) == GZ_OK);
        if (how == 0) CHECK(gz_cm_cancel(&cm, CHECK1, 0) == 1);
        if (how == 1) CHECK(gz_cm_tick(&cm, 5000, 0) == 1);
        if (how == 2) CHECK(gz_cm_round_ended(&cm, 0) == 1);
        CHECK(gz_cm_paused(&cm, 0) && gz_cm_answered(&cm) != NULL && memcmp(gz_cm_answered(&cm), CHECK1, 32) == 0);
        /* a second check is busy while the close is held */
        check_msg(&c, CHECK2, 1000);
        gz_cm_answer(&cm, &v, &c, 0, 0, &a);
        CHECK(a.reason == GZ_CLOSE_A_BUSY && !a.ready);
        check_msg(&c, CHECK1, 1000);
    }
}

static gz_chain_event_t ev_tx(gz_chain_kind_t k, const uint8_t txid[32], uint32_t conf, uint32_t height)
{
    gz_chain_event_t e;
    memset(&e, 0, sizeof e);
    e.kind = k; memcpy(e.txid, txid, 32); e.confirmations = conf; e.height = height;
    return e;
}

/* 8 and R3: seen, rebroadcast at every tip until confirmed, a reorg back to sent with every watch kept,
 * then burial at depth B: close_status 5 and exit_ended in one batch, exactly once, the watches dropped. */
static void test_chain_to_burial(void)
{
    gz_cm_t cm;
    gz_action_list_t l;
    gz_chain_event_t e;
    uint32_t height = 0;
    uint64_t amount = 0;
    fresh(&cm);
    list(&l);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 0, &l, SIZE_MAX) == GZ_OK);
    list(&l);
    e = ev_tx(GZ_CHAIN_BROADCAST_RESULT, TXID1, 0, 0); e.outcome = GZ_BROADCAST_ACCEPTED;
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 1 && status_of(&l.slots[0], 0, NULL, NULL) == GZ_CS_SEEN);
    list(&l);
    e = ev_tx(GZ_CHAIN_NEW_TIP, TXID1, 0, 101);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 1 && l.slots[0].kind == GZ_ACTION_BROADCAST &&
          memcmp(l.slots[0].u.broadcast.tx.data, TX1, sizeof TX1) == 0);
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, 1, 102);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 1 && status_of(&l.slots[0], 0, NULL, &height) == GZ_CS_CONFIRMED && height == 102);
    list(&l);
    e = ev_tx(GZ_CHAIN_NEW_TIP, TXID1, 0, 103);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 0);  /* confirmed: no rebroadcast */
    /* reorganised out at depth B - 1: back to sent, broadcast again, nothing unwatched, not ended */
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, B - 1, 102);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && g_ends == 0);
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_UNCONFIRMED, TXID1, 0, 0);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 2 && status_of(&l.slots[0], 0, NULL, NULL) == GZ_CS_SENT &&
          l.slots[1].kind == GZ_ACTION_BROADCAST && count_kind(&l, GZ_ACTION_UNWATCH) == 0);
    CHECK(g_ends == 0 && cm.ended == 0 && cm.watching && gz_cm_paused(&cm, 0));
    /* mined again, to depth B */
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, B, 110);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK);
    CHECK(g_ends == 1 && g_end_state == GZ_CS_BURIED && g_end_amount == 0 && cm.ended == GZ_CS_BURIED);
    CHECK(status_of(&l.slots[0], 0, &amount, &height) == GZ_CS_BURIED && height == 110);
    CHECK(l.slots[0].u.save.n_records == 2 && l.slots[0].u.save.records[1].type == 0x0007000cu);   /* one batch */
    CHECK(count_kind(&l, GZ_ACTION_UNWATCH) == 2 && !gz_cm_paused(&cm, 0));
    /* exactly once: later confirmations and tips change nothing */
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, B + 3, 110);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 0 && g_ends == 1);
    e = ev_tx(GZ_CHAIN_NEW_TIP, TXID1, 0, 120);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 0);
}

/* The amount of the member's output is what the end reports at burial. */
static void test_burial_amount(void)
{
    gz_cm_t cm;
    gz_action_list_t l;
    gz_chain_event_t e;
    fresh(&cm);
    list(&l);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 30000, &l, SIZE_MAX) == GZ_OK);
    list(&l);
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, B, 200);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && g_ends == 1 && g_end_amount == 30000);
}

/* 7: the funding output spent by something else (the root kickoff) and buried: Dead, the pause ends;
 * not before burial. */
static void test_dead(void)
{
    gz_cm_t cm;
    gz_action_list_t l;
    gz_chain_event_t e;
    fresh(&cm);
    list(&l);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 0, &l, SIZE_MAX) == GZ_OK);
    CHECK(gz_cm_held(&cm, ROUND2, TX2, sizeof TX2, TXID2, 0, &l, SIZE_MAX) == GZ_OK);
    memset(&e, 0, sizeof e);
    e.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(e.outpoint.txid, FUND_TXID, 32); e.outpoint.vout = 1;
    memcpy(e.txid, OTHER_TXID, 32);
    e.confirmations = B - 1; e.height = 300;
    list(&l);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 0 && g_ends == 0 && gz_cm_paused(&cm, 0));
    e.confirmations = B;
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && g_ends == 1 && g_end_state == GZ_CS_DEAD && g_end_amount == 0);
    CHECK(status_of(&l.slots[0], 0, NULL, NULL) == GZ_CS_DEAD && status_of(&l.slots[1], 0, NULL, NULL) == GZ_CS_DEAD);
    CHECK(!gz_cm_paused(&cm, 0) && cm.ended == GZ_CS_DEAD);
    /* the factory over: a later check on the same funding output is answered "chain", not ready, no pause */
    {
        gz_close_member_t v;
        gz_close_check_t c;
        gz_close_answer_t a;
        view(&v, 30000);
        check_msg(&c, CHECK2, 1000);
        gz_cm_answer(&cm, &v, &c, 0, 0, &a);
        CHECK(a.reason == GZ_CLOSE_A_CHAIN && !a.ready && a.balance_sat == 0);
        CHECK(!gz_cm_paused(&cm, 0) && gz_cm_answered(&cm) == NULL);
    }
    /* the close itself spending it is no Dead: its TX_CONFIRMED decides */
    fresh(&cm);
    list(&l);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 0, &l, SIZE_MAX) == GZ_OK);
    memcpy(e.txid, TXID1, 32);
    list(&l);
    CHECK(gz_cm_chain(&cm, &e, &l) == GZ_OK && l.count == 0 && g_ends == 0);
}

/* 7.2, MJ3 to MJ6: a restart rebuilds from the records: the watches again and the same bytes broadcast while
 * not confirmed; after burial nothing. A record for another factory is refused. */
static void test_restart(void)
{
    gz_cm_t cm, back;
    gz_action_list_t l, journal;
    static gz_action_t jslots[64];
    static uint8_t jbytes[1 << 17];
    gz_chain_event_t e;
    fresh(&cm);
    gz_action_list_init(&journal, jslots, 64, jbytes, sizeof jbytes);
    CHECK(gz_cm_held(&cm, ROUND1, TX1, sizeof TX1, TXID1, 77, &journal, SIZE_MAX) == GZ_OK);
    fresh(&back);
    replay(&back, &journal);
    CHECK(back.n == 1 && back.c[0].state == GZ_CS_SENT && back.c[0].amount == 77 && back.c[0].len == sizeof TX1 &&
          memcmp(back.c[0].round_id, ROUND1, 32) == 0 && gz_cm_paused(&back, 0));
    list(&l);
    CHECK(gz_cm_start(&back, &l) == GZ_OK && count_kind(&l, GZ_ACTION_WATCH_OUTPOINT) == 1 && count_kind(&l, GZ_ACTION_WATCH_TX) == 1);
    CHECK(count_kind(&l, GZ_ACTION_BROADCAST) == 1 && memcmp(l.slots[l.count - 1].u.broadcast.tx.data, TX1, sizeof TX1) == 0);
    /* buried, then restarted: nothing to do */
    e = ev_tx(GZ_CHAIN_TX_CONFIRMED, TXID1, B, 50);
    CHECK(gz_cm_chain(&cm, &e, &journal) == GZ_OK && g_ends == 1);
    fresh(&back);
    replay(&back, &journal);
    list(&l);
    CHECK(back.ended == GZ_CS_BURIED && gz_cm_start(&back, &l) == GZ_OK && l.count == 0 && !gz_cm_paused(&back, 0));
    /* another factory's record */
    gz_cm_t other;
    uint8_t scope2[32];
    memset(scope2, 0xee, 32);
    gz_cm_init(&other, scope2, FUND_TXID, 1, B, NULL, NULL);
    CHECK(gz_cm_load(&other, &journal.slots[0].u.save.records[0]) == GZ_ERR_CORRUPT && other.n == 0);
}

int main(void)
{
    setup();
    test_answer();
    test_same_and_new_check();
    test_unpause_rules();
    test_approval();
    test_held();
    test_held_keeps_pause();
    test_chain_to_burial();
    test_burial_amount();
    test_dead();
    test_restart();
    return check_done();
}
