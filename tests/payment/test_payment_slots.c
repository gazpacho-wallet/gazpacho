/* Invoice slots (job invslots; #300's LP-2): a member's invoice table holds
 * GZ_PAY_MAX_INV invoices, and the slot of one whose payment is over for good
 * is taken by a new invoice: paid (PM-17: credited, the fulfil's removal
 * irrevocably committed) or expired unpaid, and no payment for its hash on
 * record. Never a held one (a secret released or about to be, needed for a
 * resend after a reconnection or a claim on chain), never an open one before
 * its expiry. A later payment of a taken invoice's hash finds no invoice: it
 * is failed back incorrect_or_unknown_payment_details (PM-14 check 3), never
 * credited and never answered with the secret. Every case asserts who ends
 * with which satoshis. Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/payment.h"
#include "../check.h"

/* 1,000 receipts of AMT on one channel: the payer holds enough for them, and
 * AMT sits below signet's payment minimum, which this test lowers */
#define SP_FUND 600000u
#define SP_PAY_MIN 1u
#include "sim_pay.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

#define AMT 500u      /* sat */
#define AMT_IN 502u   /* the payer's add: 500,000 + 1,000 + 500 msat of fee, rounded up to the satoshi */
#define HOST_FEE (AMT_IN - AMT)
#define MAX_N 1000u
#define F_UNKNOWN GZ_PAY_F_INCORRECT_OR_UNKNOWN

static uint8_t hashes[MAX_N + 8][32];
static gz_pay_invoice_t invs[MAX_N + 8];   /* every invoice of the run, by receipt */

static void start(void) { CHECK(sp_init(&S, ctx)); }

static void logs_reset(void)
{
    S.payer.n_log = S.host.n_log = S.payee.n_log = 0;
}

/* n receipts of AMT: the payer, the payee and the host's gain, exact */
static void balances(uint32_t n)
{
    uint64_t a = sp_bal(&S.payer, 0), b = sp_bal(&S.payee, 0);
    CHECK(a == SP_FUND - (uint64_t)n * AMT_IN);
    CHECK(b == (uint64_t)n * AMT);
    CHECK(SP_FUND - a - b == (uint64_t)n * HOST_FEE);
}

static int slot_of(const gz_pay_persist_t *p, const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_INV; i++)
        if (p->inv[i].used && memcmp(p->inv[i].hash, hash, 32) == 0) return (int)i;
    return -1;
}

static uint32_t slots_in(const gz_pay_persist_t *p, uint8_t state)
{
    uint32_t i, n = 0;
    for (i = 0; i < GZ_PAY_MAX_INV; i++) n += p->inv[i].used && p->inv[i].state == state;
    return n;
}

static int in_record(const uint8_t hash[32])
{
    uint32_t i;
    for (i = 0; i < GZ_PAY_MAX_IN; i++)
        if (S.payee.pay->p.in[i].used && memcmp(S.payee.pay->p.in[i].hash, hash, 32) == 0) return 1;
    return 0;
}

/* The payer forgets a payment: a second wallet holding the same invoice, and
 * the payer's own table (GZ_PAY_MAX_OUTP, a cap of its own) kept from filling
 * over a long run. The payee's rules are under test. */
static void forget_payment(uint8_t req)
{
    const gz_pay_outp_t *o = sp_payment(&S, req);
    if (o) memset((void *)o, 0, sizeof *o);
}

/* The payer pays `inv` under `req`, then forgets it: its state */
static uint8_t pay_state(uint8_t req, const gz_pay_invoice_t *inv, uint16_t *code)
{
    uint8_t why = 0, st = 0;
    const gz_pay_outp_t *o;
    CHECK(sp_pay(&S, req, inv, 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, req);
    CHECK(o != NULL);
    if (o) {
        st = o->state;
        if (code) *code = o->fail_code;
        if (o->state == GZ_PAY_OUT_DONE) {
            uint8_t h[32];
            gz_ch_sha256(o->preimage, 32, h);
            CHECK(memcmp(h, inv->hash, 32) == 0 && o->amt_in == AMT_IN);   /* the proof of payment */
        }
    }
    forget_payment(req);
    return st;
}

static void issue(gz_pay_invoice_t *inv)
{
    uint8_t why = 0;
    CHECK(sp_invoice(&S, AMT * 1000u, inv, &why) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE && S.returned);
}

/* Receipt i (0-based) of the run: issued, paid, credited; exactly one fulfil,
 * no fail */
static void receive(uint32_t i, gz_pay_invoice_t *keep)
{
    gz_pay_invoice_t inv;
    logs_reset();
    issue(&inv);
    memcpy(hashes[i], inv.hash, 32);
    invs[i] = inv;
    CHECK(pay_state((uint8_t)(1u + i % 200u), &inv, NULL) == GZ_PAY_OUT_DONE);
    CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1 && sp_sent(&S.payee, 0, GZ_CHE_MSG_FAIL) == 0);
    if (keep) *keep = inv;
}

/* ---- 17, 100 and 1,000 sequential receipts on one channel ---- */
static void receipts(uint32_t n)
{
    uint32_t i, bad = 0;
    int f0 = check_failures;
    gz_pay_view_t v;
    start();
    for (i = 0; i < n; i++) {
        uint64_t a, b;
        receive(i, NULL);
        a = sp_bal(&S.payer, 0);
        b = sp_bal(&S.payee, 0);
        if (a != SP_FUND - (uint64_t)(i + 1) * AMT_IN || b != (uint64_t)(i + 1) * AMT) bad++;
        if (check_failures > f0) break;   /* one failure is enough: not a thousand lines of it */
    }
    CHECK(i == n && bad == 0);
    balances(n);
    /* the table: the 16 newest, every one paid; nothing on record for any */
    CHECK(slots_in(&S.payee.pay->p, GZ_PAY_INV_PAID) == GZ_PAY_MAX_INV);
    CHECK(slots_in(S.payee.jp, GZ_PAY_INV_PAID) == GZ_PAY_MAX_INV);
    for (i = n - GZ_PAY_MAX_INV; i < n; i++) {
        CHECK(slot_of(S.payee.jp, hashes[i]) >= 0);
        CHECK(gz_pay_view_received(S.payee.pay, hashes[i], &v) == GZ_PAY_OK && v.state == GZ_PAY_ST_DONE &&
              v.amount_msat == AMT * 1000u);
    }
    for (i = 0; i < n - GZ_PAY_MAX_INV; i++) CHECK(slot_of(S.payee.jp, hashes[i]) < 0);
    CHECK(gz_pay_unreleased_in(S.payee.pay) == 0 && gz_pay_holds(S.payee.pay, NULL, 0) == 0);
    /* a restart from the journal, then one more */
    S.payee.crashed = 1;
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    receive(n, NULL);
    balances(n + 1);
    sp_free(&S);
}

/* ---- a late duplicate: the invoice whose slot was taken, paid again by a
 * wallet with no record of the first payment; and one still in its slot ---- */
static void late_duplicate(void)
{
    gz_pay_invoice_t inv[GZ_PAY_MAX_INV + 1];
    uint16_t code = 0;
    uint32_t i;
    start();
    for (i = 0; i <= GZ_PAY_MAX_INV; i++) receive(i, &inv[i]);
    balances(GZ_PAY_MAX_INV + 1);
    CHECK(slot_of(S.payee.jp, inv[0].hash) < 0);   /* the 17th took the first's slot */
    CHECK(slot_of(S.payee.jp, inv[GZ_PAY_MAX_INV].hash) >= 0);
    /* the first again: unknown now, failed back, no secret sent */
    logs_reset();
    CHECK(pay_state(201, &inv[0], &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0 && sp_fails_with(&S.payee, 0, F_UNKNOWN) == 1);
    balances(GZ_PAY_MAX_INV + 1);
    /* the 17th again, still in its slot: paid, failed back likewise */
    logs_reset();
    CHECK(pay_state(202, &inv[GZ_PAY_MAX_INV], &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(GZ_PAY_MAX_INV + 1);
    /* and after the payee's restart, both once more */
    S.payee.crashed = 1;
    CHECK(sp_restart(&S, &S.payee));
    CHECK(sp_sync(&S) == 0);
    logs_reset();
    CHECK(pay_state(203, &inv[0], &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(pay_state(204, &inv[GZ_PAY_MAX_INV], &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(GZ_PAY_MAX_INV + 1);
    sp_free(&S);
}

/* ---- a payment on record pins its invoice's slot: a duplicate of the first
 * invoice is held at the payee, not yet irrevocable, while a new invoice is
 * issued. The new one takes another paid slot; once the duplicate is failed
 * back and gone, the first's slot is free to take ---- */
static void pending_pins_slot(void)
{
    gz_pay_invoice_t inv[GZ_PAY_MAX_INV], x, y;
    uint8_t why = 0;
    uint32_t i;
    const gz_pay_outp_t *o;
    start();
    for (i = 0; i < GZ_PAY_MAX_INV; i++) receive(i, &inv[i]);
    logs_reset();
    S.hold_payee_revoke = 1;
    CHECK(sp_pay(&S, 201, &inv[0], 1000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(in_record(inv[0].hash));
    issue(&x);
    CHECK(slot_of(&S.payee.pay->p, inv[0].hash) >= 0);   /* kept while its payment is on record */
    CHECK(slot_of(&S.payee.pay->p, inv[1].hash) < 0);    /* the next paid one taken instead */
    CHECK(slot_of(S.payee.jp, x.hash) >= 0);
    S.hold_payee_revoke = 0;
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 201);
    CHECK(o && o->state == GZ_PAY_OUT_FAILED && o->fail_code == F_UNKNOWN);
    forget_payment(201);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(!in_record(inv[0].hash));
    balances(GZ_PAY_MAX_INV);
    CHECK(pay_state(202, &x, NULL) == GZ_PAY_OUT_DONE);
    balances(GZ_PAY_MAX_INV + 1);
    /* the payment gone, the first's slot is taken next */
    issue(&y);
    CHECK(slot_of(S.payee.jp, inv[0].hash) < 0 && slot_of(S.payee.jp, y.hash) >= 0);
    CHECK(pay_state(203, &y, NULL) == GZ_PAY_OUT_DONE);
    balances(GZ_PAY_MAX_INV + 2);
    sp_free(&S);
}

/* ---- an expired invoice paid late, its slot taken or not. An expired unpaid
 * invoice's slot is taken before any paid one's ---- */
static void expired_paid_late(void)
{
    gz_pay_invoice_t inv[GZ_PAY_MAX_INV], late, x, y;
    uint16_t code = 0;
    uint32_t i;
    gz_pay_view_t v;
    start();
    for (i = 0; i < GZ_PAY_MAX_INV - 1u; i++) receive(i, &inv[i]);
    issue(&late);   /* the 16th slot: issued, never paid in time */
    gz_pay_set_env(S.payee.pay, S.tip, late.expires_at);   /* the payee's clock only: the payer would refuse it */
    logs_reset();
    CHECK(pay_state(201, &late, &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    balances(GZ_PAY_MAX_INV - 1u);
    /* a new invoice takes the expired one's slot; every paid one is kept */
    issue(&x);
    CHECK(slot_of(S.payee.jp, late.hash) < 0);
    for (i = 0; i < GZ_PAY_MAX_INV - 1u; i++) CHECK(slot_of(S.payee.jp, inv[i].hash) >= 0);
    /* paid late again, its slot gone: the same failure, nothing credited */
    logs_reset();
    CHECK(pay_state(202, &late, &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
    CHECK(sp_sent(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 0);
    CHECK(gz_pay_view_received(S.payee.pay, late.hash, &v) == GZ_PAY_E_STATE);
    balances(GZ_PAY_MAX_INV - 1u);
    CHECK(pay_state(203, &x, NULL) == GZ_PAY_OUT_DONE);
    balances(GZ_PAY_MAX_INV);
    /* every slot paid now: the next takes the oldest payment received */
    issue(&y);
    CHECK(slot_of(S.payee.jp, inv[0].hash) < 0 && slot_of(S.payee.jp, x.hash) >= 0);
    CHECK(pay_state(204, &y, NULL) == GZ_PAY_OUT_DONE);
    balances(GZ_PAY_MAX_INV + 1u);
    sp_free(&S);
}

/* One move of the simulator, as sp_sync makes them: a message delivered, else
 * a commitment signed, else a tick. 0: nothing moved. */
static int step_once(void)
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    int n;
    uint32_t k;
    for (n = 0; n < 3; n++)
        for (k = 0; k < nodes[n]->n_ch; k++)
            if (!nodes[n]->crashed && nodes[n]->in[k].head != nodes[n]->in[k].tail) {
                CHECK(sp_deliver(&S, nodes[n], k) <= 0);
                return 1;
            }
    for (n = 0; n < 3; n++)
        for (k = 0; k < nodes[n]->n_ch; k++) {
            gz_che_t *e = nodes[n]->e[k];
            if (nodes[n]->crashed || !gz_che_pending(e) || e->p.waiting_revoke || !e->p.have_vnonce || e->p.reest)
                continue;
            if (gz_pay_commit(nodes[n]->pay, k, S.out) == GZ_PAY_OK) {
                sp_run(&S, nodes[n]);
                return 1;
            }
        }
    for (n = 0; n < 3; n++)
        if (sp_tick(&S, nodes[n]) > 0) return 1;
    return 0;
}

/* ---- 16 open invoices, none expired or paid: the 17th is refused, nothing
 * saved or returned, and every one of the 16 stays payable ---- */
static void open_full(void)
{
    gz_pay_invoice_t inv[GZ_PAY_MAX_INV], x;
    gz_pay_persist_t *before = calloc(1, sizeof *before);
    uint8_t why = 0;
    uint32_t i;
    start();
    CHECK(before != NULL);
    if (!before) return;
    for (i = 0; i < GZ_PAY_MAX_INV; i++) issue(&inv[i]);
    *before = *S.payee.jp;
    S.now = inv[0].expires_at - 1u;   /* one second before any expires */
    sp_set_tip(&S, S.tip);
    S.returned = 0;
    CHECK(gz_pay_invoice(S.payee.pay, 0, AMT * 1000u, 3600, &x, &why, S.out) == GZ_PAY_E_FULL);
    CHECK(S.out->n == 0 && !S.returned);
    CHECK(memcmp(before, S.payee.jp, sizeof *before) == 0);
    CHECK(slots_in(&S.payee.pay->p, GZ_PAY_INV_OPEN) == GZ_PAY_MAX_INV);
    for (i = 0; i < GZ_PAY_MAX_INV; i++) CHECK(pay_state((uint8_t)(1u + i), &inv[i], NULL) == GZ_PAY_OUT_DONE);
    balances(GZ_PAY_MAX_INV);
    /* a payment held (its secret released, the removal not yet irrevocable)
     * keeps its slot as well: 15 open and 1 held refuse the 17th too */
    sp_free(&S);
    start();
    for (i = 0; i < GZ_PAY_MAX_INV; i++) issue(&inv[i]);
    CHECK(sp_pay(&S, 1, &inv[0], 1000000, &why) == GZ_PAY_OK);
    for (i = 0; i < 400 && S.payee.pay->p.inv[slot_of(&S.payee.pay->p, inv[0].hash)].state != GZ_PAY_INV_HELD; i++)
        if (!step_once()) break;
    CHECK(S.payee.pay->p.inv[slot_of(&S.payee.pay->p, inv[0].hash)].state == GZ_PAY_INV_HELD);
    S.returned = 0;
    CHECK(gz_pay_invoice(S.payee.pay, 0, AMT * 1000u, 3600, &x, &why, S.out) == GZ_PAY_E_FULL);
    CHECK(S.out->n == 0 && !S.returned);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_payment(&S, 1) && sp_payment(&S, 1)->state == GZ_PAY_OUT_DONE);
    forget_payment(1);
    balances(1);
    free(before);
    sp_free(&S);
}

/* The hash of the oldest paid invoice in the payee's table (one channel: the
 * lowest payment id) */
static void oldest_paid(uint8_t hash[32])
{
    uint32_t i;
    const gz_pay_inv_t *best = NULL;
    for (i = 0; i < GZ_PAY_MAX_INV; i++) {
        const gz_pay_inv_t *v = &S.payee.pay->p.inv[i];
        if (v->used && v->state == GZ_PAY_INV_PAID && (!best || v->held_id < best->held_id)) best = v;
    }
    CHECK(best != NULL);
    if (best) memcpy(hash, best->hash, 32);
}

/* ---- a reconnection at every step of a receipt that takes a paid slot, with
 * another invoice issued at that very step: the receipt's own slot (held
 * while its secret is out) is never the one taken, and both are credited
 * exactly once. One simulator throughout: every slot is paid before each
 * step's receipt ---- */
static void reconnect_around_free(void)
{
    int f0 = check_failures, ended = 0;
    uint32_t k, j, n = 0;
    start();
    for (j = 0; j < GZ_PAY_MAX_INV; j++) receive(n++, NULL);
    for (k = 0; !ended && k < 400; k++) {
        gz_pay_invoice_t x, y;
        uint8_t why = 0, old[32];
        const gz_pay_outp_t *o;
        logs_reset();
        oldest_paid(old);
        issue(&x);
        CHECK(slot_of(S.payee.jp, old) < 0);   /* x took the oldest paid slot */
        CHECK(sp_pay(&S, 201, &x, 1000000, &why) == GZ_PAY_OK);
        for (j = 0; j < k; j++)
            if (!step_once()) break;
        ended = j < k;
        CHECK(sp_reconnect(&S, &S.payee, 0));
        issue(&y);
        CHECK(slot_of(&S.payee.pay->p, x.hash) >= 0);   /* never x's */
        CHECK(sp_sync(&S) == 0);
        o = sp_payment(&S, 201);
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
        forget_payment(201);
        CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
        invs[n++] = x;
        balances(n);
        CHECK(pay_state(202, &y, NULL) == GZ_PAY_OUT_DONE);
        invs[n++] = y;
        balances(n);
        CHECK(pay_state(203, &x, NULL) == GZ_PAY_OUT_FAILED);   /* x once more: never twice */
        balances(n);
        if (check_failures > f0) break;
    }
    CHECK(ended);
    sp_free(&S);
}

/* ---- a crash of the payee before each of its actions from an invoice's
 * issue (which takes the oldest paid slot) to its payment's end, then a
 * restart from the journal: that payment credited exactly once, the taken
 * invoice never again. One simulator throughout ---- */
static void restart_around_free(void)
{
    int f0 = check_failures, ended = 0;
    uint32_t k, j, n = 0;
    start();
    for (j = 0; j < GZ_PAY_MAX_INV; j++) receive(n++, NULL);
    for (k = 0; !ended && k < 400; k++) {
        gz_pay_invoice_t x;
        uint8_t why = 0, old[32];
        uint16_t code = 0;
        const gz_pay_outp_t *o;
        int guard;
        logs_reset();
        oldest_paid(old);
        S.returned = 0;
        S.payee.crash_at = S.payee.acts + (long)k;
        CHECK(sp_invoice(&S, AMT * 1000u, &x, &why) == GZ_PAY_OK);
        if (S.payee.crashed) {
            CHECK(sp_restart(&S, &S.payee));
            CHECK(sp_sync(&S) == 0);
            /* the journal holds the new invoice in the oldest's slot, or the
             * table as it was: never a mix */
            CHECK(slot_of(S.payee.jp, x.hash) >= 0 ? slot_of(S.payee.jp, old) < 0 : slot_of(S.payee.jp, old) >= 0);
            if (!S.returned) issue(&x);   /* never returned: the person asks again */
        }
        CHECK(slot_of(S.payee.jp, old) < 0);
        CHECK(sp_pay(&S, 201, &x, 1000000, &why) == GZ_PAY_OK);
        for (guard = 0; guard < 8; guard++) {
            CHECK(sp_sync(&S) == 0);
            if (!S.payee.crashed) break;
            CHECK(sp_restart(&S, &S.payee));
        }
        ended = S.payee.crash_at >= 0;   /* the crash point was never reached: every point is done */
        S.payee.crash_at = -1;
        o = sp_payment(&S, 201);
        CHECK(o && o->state == GZ_PAY_OUT_DONE);
        forget_payment(201);
        CHECK(sp_distinct(&S.payee, 0, GZ_CHE_MSG_FULFILL) == 1);
        balances(++n);
        invs[n - 1u] = x;
        for (j = 0; j < n - 1u; j++)
            if (memcmp(invs[j].hash, old, 32) == 0) break;
        CHECK(j < n - 1u);   /* the taken invoice, as its payer holds it: paid again, a late duplicate */
        if (j < n - 1u) CHECK(pay_state(202, &invs[j], &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
        CHECK(pay_state(203, &x, &code) == GZ_PAY_OUT_FAILED && code == F_UNKNOWN);
        balances(n);
        if (check_failures > f0) break;
    }
    CHECK(ended);
    sp_free(&S);
}

/* "long": 1,000 receipts, or the number given after it (17 to 1,000). Memcheck gives 200
 * (tools/ci-valgrind.py): the same code, receipt after receipt, about 36 times slower there. */
static uint32_t long_n = MAX_N;
static void receipts_1000(void) { receipts(long_n); }

/* The parts of the default run, one CTest entry each (core/payment/CMakeLists.txt registers
 * test_payment_slots_<part>, "-" as "_", for every name in this line, read from this file): in one piece the
 * run took up to 36 minutes under valgrind, longer than any other test and than a valgrind shard's budget.
 * No argument runs every part, in this order. Keep the list on one line. */
static const char *const PARTS[] = {"receipts", "late-duplicate", "pending-pins-slot", "expired-paid-late", "open-full", "reconnect-around-free", "restart-around-free"};
static unsigned parts_run;

/* Whether to run part `name`. A part missing from PARTS would have no CTest entry and so never run: every
 * run fails then, whatever its argument. */
static int part(int argc, char **argv, const char *name)
{
    int listed = 0, on;
    size_t i;
    for (i = 0; i < sizeof PARTS / sizeof PARTS[0]; i++) listed |= strcmp(name, PARTS[i]) == 0;
    CHECK(listed);
    on = argc < 2 || strcmp(argv[1], name) == 0;
    parts_run += (unsigned)on;
    return on;
}

int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (argc > 1 && strcmp(argv[1], "long") == 0) {
        if (argc > 2) {
            char *end = NULL;
            unsigned long n = strtoul(argv[2], &end, 10);
            CHECK(end != argv[2] && *end == 0 && n > GZ_PAY_MAX_INV && n <= MAX_N);
            if (check_failures) return check_done();
            long_n = (uint32_t)n;
        }
        RUN_COUNTED(receipts_1000);
    } else {
        if (part(argc, argv, "receipts")) {
            receipts(GZ_PAY_MAX_INV + 1u);
            receipts(100);
        }
        if (part(argc, argv, "late-duplicate")) late_duplicate();
        if (part(argc, argv, "pending-pins-slot")) pending_pins_slot();
        if (part(argc, argv, "expired-paid-late")) expired_paid_late();
        if (part(argc, argv, "open-full")) open_full();
        if (part(argc, argv, "reconnect-around-free")) reconnect_around_free();
        if (part(argc, argv, "restart-around-free")) restart_around_free();
        /* an unknown argument, or a listed part with no code of its own, ran nothing: a failure, not a pass */
        printf("  parts run: %u\n", parts_run);
        CHECK(parts_run == (argc < 2 ? sizeof PARTS / sizeof PARTS[0] : 1u));
    }
    secp256k1_context_destroy(ctx);
    return check_done();
}
