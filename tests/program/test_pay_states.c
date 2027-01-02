/* SPDX-License-Identifier: MIT */
/* Every state a channel, a payment and an invoice can have in the node's view (gazpacho/view.h kinds 11 to 13), through
 * the payment calls' own code: one line of output for each, its number and the API's answer, which
 * tests/program/pay_states.py holds against the table of docs/ux/PAYMENT-STATES.md and the page's words. And what the
 * calls keep for a request the node has not answered: a request id the node forgot, whose payment is in view, is
 * answered with that payment (rev473a L-2), and one the API gave up on leaves nothing behind (L-3). */
#include <stdio.h>
#include <string.h>

/* The command to the node goes to this file: nothing is sent. */
#define gzp_api_send_command stub_send_command
#include "../../program/api_pay.c"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static gzp_api_t A;
static uint16_t last_command;
static int commands;

int stub_send_command(gzp_api_t *a, const gz_api_call *c, uint16_t code, const uint8_t *args, size_t args_len, gz_api_error *err)
{
    (void)a; (void)c; (void)args; (void)args_len; (void)err;
    last_command = code;
    commands++;
    return GZ_API_HELD;
}

typedef struct { uint8_t b[2048]; size_t at; } obj_t;

static void f_bytes(obj_t *o, uint64_t type, const void *v, size_t n) { CHECK(gz_rec_put(o->b, sizeof o->b, &o->at, type, v, n) == GZ_OK); }
static void f_text(obj_t *o, uint64_t type, const char *s) { f_bytes(o, type, s, strlen(s)); }
static void f8(obj_t *o, uint64_t type, uint8_t v) { f_bytes(o, type, &v, 1); }
static void f64(obj_t *o, uint64_t type, uint64_t v)
{
    uint8_t b[8];
    gz_put_u64(b, v);
    f_bytes(o, type, b, 8);
}

static void show(uint32_t kind, const obj_t *o)
{
    char id[GZP_VIEW_ID_MAX + 1];
    CHECK(gzp_view_apply(&A.view, kind, o->b, o->at, id) == 1);
}

static void clear(void)
{
    gzp_view_clear(&A.view);
    gzp_pay_reset(&A);
}

static void chan(const char *id, int state, int amounts)
{
    obj_t o = {{0}, 0};
    f_text(&o, GZ_VIEW_REC_ID, id);
    f8(&o, GZ_VCH_ROLE, 0);
    if (amounts) {
        f64(&o, GZ_VCH_CAN_SEND, 4000);
        f64(&o, GZ_VCH_CAN_RECEIVE, 6000);
    }
    f8(&o, GZ_VCH_LIVE, 1);
    f8(&o, GZ_VCH_STATE, (uint8_t)state);
    if (amounts) f64(&o, GZ_VCH_BALANCE, 4075);   /* more than it can send, as once the gate failed (rev473b H-1) */
    show(GZ_VIEW_CHANNEL, &o);
}

static void sent(int state, int why, int saved, const uint8_t hash[32])
{
    obj_t o = {{0}, 0};
    f_text(&o, GZ_VIEW_REC_ID, "pay_0000000000000001");
    f8(&o, GZ_VPY_STATE, (uint8_t)state);
    f64(&o, GZ_VPY_AMOUNT, 2500);
    f64(&o, GZ_VPY_TAKEN, 2502);
    if (why) f8(&o, GZ_VPY_WHY, (uint8_t)why);
    f_bytes(&o, GZ_VPY_HASH, hash, 32);
    f_text(&o, GZ_VPY_CHANNEL, "ch_0000000000000001");
    if (saved) f8(&o, GZ_VPY_AS_SAVED, 1);
    show(GZ_VIEW_PAYMENT, &o);
}

static void received(int state, int saved, uint64_t expires)
{
    obj_t o = {{0}, 0};
    uint8_t hash[32] = {7};
    f_text(&o, GZ_VIEW_REC_ID, "inv_0000000000000001");
    f8(&o, GZ_VIN_STATE, (uint8_t)state);
    f64(&o, GZ_VIN_AMOUNT, 300);
    f64(&o, GZ_VIN_EXPIRES, expires);
    f_text(&o, GZ_VIN_INVOICE, "lntbs3u1fake");
    f_bytes(&o, GZ_VIN_HASH, hash, 32);
    f_text(&o, GZ_VIN_CHANNEL, "ch_0000000000000001");
    if (saved) f8(&o, GZ_VIN_AS_SAVED, 1);
    show(GZ_VIEW_INVOICE, &o);
}

/* One call that only reads, its answer printed after `what`. */
static void answer(const char *what, int id, const char *path_id)
{
    gz_api_call c;
    gz_api_error e;
    gz_jw w;
    int st;
    memset(&c, 0, sizeof c);
    memset(&e, 0, sizeof e);
    gz_jw_init(&w);
    c.id = id;
    c.path_id = path_id;
    st = gzp_pay_call(&A, &c, &w, &e);
    printf("%s %d %.*s\n", what, st, st == 200 ? (int)w.len : 2, st == 200 ? w.buf : "{}");
    gz_jw_free(&w);
}

static void walk(void)
{
    static const uint8_t HASH[32] = {9};
    char what[64];
    for (int s = 0; s < GZ_CST_END; s++)
        for (int amounts = 0; amounts < 2; amounts++) {
            clear();
            chan("ch_0000000000000001", s, amounts);
            snprintf(what, sizeof what, "channel %d %d", s, amounts);
            answer(what, GZ_API_C_PAYMENTS, NULL);
        }
    for (int s = GZ_PAY_ST_PENDING; s <= GZ_PAY_ST_STUCK + 1; s++)   /* and one more than there are */
        for (int saved = 0; saved < 2; saved++) {
            clear();
            chan("ch_0000000000000001", saved ? GZ_CST_HELD : GZ_CST_LIVE, 1);
            sent(s, 0, saved, HASH);
            snprintf(what, sizeof what, "sent %d %d", s, saved);
            answer(what, GZ_API_C_PAYMENT, "pay_0000000000000001");
            received(s, saved, now_s() + 600);
            snprintf(what, sizeof what, "received %d %d", s, saved);
            answer(what, GZ_API_C_PAYMENT, "inv_0000000000000001");
        }
    for (int s = 0; s <= GZ_PAY_ST_STUCK + 1; s++)
        for (int late = 0; late < 2; late++) {
            clear();
            chan("ch_0000000000000001", GZ_CST_LIVE, 1);
            received(s, 0, late ? 1 : now_s() + 600);
            snprintf(what, sizeof what, "invoice %d %d", s, late);
            answer(what, GZ_API_C_INVOICE, "inv_0000000000000001");
            snprintf(what, sizeof what, "invoices %d %d", s, late);
            answer(what, GZ_API_C_PAYMENTS, NULL);
        }
    for (int why = 0; why <= GZ_PAY_WHY_MAYBE_PAID; why++) {
        clear();
        chan("ch_0000000000000001", GZ_CST_LIVE, 1);
        sent(GZ_PAY_ST_FAILED, why, 0, HASH);
        snprintf(what, sizeof what, "why %d 0", why);
        answer(what, GZ_API_C_PAYMENT, "pay_0000000000000001");
    }
    /* two channels: the one that pays first, the other listed (rev473a L-4) */
    clear();
    chan("ch_0000000000000001", GZ_CST_ON_CHAIN, 0);
    chan("ch_0000000000000002", GZ_CST_LIVE, 1);
    answer("two 0 0", GZ_API_C_PAYMENTS, NULL);
    clear();
    answer("none 0 0", GZ_API_C_PAYMENTS, NULL);
}

/* 2,500 sat, signed by tests/program/pay_api.py bolt11(2500, b"x", at=1798000000); long expired, which only the node minds. */
static const char INVOICE[] =
    "lntbs25000n1p4jknvqpp594c3vs4hy6cygqtz0j5lhtpj7hy9xra3jq7vfkczykr30ys6fzqssp5qurswpc8qursw"
    "pc8qurswpc8qurswpc8qurswpc8qurswpc8qursdqz0qxqrrsscqzz79qrsgq090wkejcutwm0t9hzs6xr5v2aukk9"
    "phh9qzwupfpdlrw7d0d7yvqd70979s9su3a0y7wn0z0cyqy0l890xg5afy7st9zdaenu8ercqcq9pwu7q";

static int kept(void)
{
    int n = 0;
    for (int i = 0; i < CALLS; i++) n += A.pay->held[i].kind != K_FREE;
    return n;
}

/* A POST /payments with no review, under `rid`, of the invoice `inv` and `amount`. */
static int ask(const char *rid, const char *inv, long long amount, gz_json_doc *doc)
{
    char body[GZ_PAY_INV_STR + 400];
    gz_api_call c;
    gz_api_error e;
    memset(&c, 0, sizeof c);
    memset(&e, 0, sizeof e);
    snprintf(body, sizeof body, "{\"request_id\":\"%s\",\"invoice\":\"%s\",\"review_id\":\"rv_0\",\"confirm_amount_sat\":%lld,"
             "\"confirm_total_max_sat\":2502,\"passphrase\":\"x\"}", rid, inv, amount);
    CHECK(gz_json_parse((const uint8_t *)body, strlen(body), doc) == 0);
    c.id = GZ_API_C_PAY_SEND;
    c.phase = GZ_API_PHASE_ACT;
    c.body = doc->root;
    c.request_id = rid;
    return gzp_pay_call(&A, &c, NULL, &e);
}

/* The node does not know the request id; its refusal of the check, as gzp_pay_result gets it. */
static void forgotten(const char *rid, int *st, char code[64], char params[700])
{
    *st = 409;
    snprintf(code, 64, "refused");
    snprintf(params, 700, "{\"reason\":\"not_an_invoice\"}");
    gzp_pay_result(&A, GZ_API_C_PAY_SEND, rid, st, code, params);
}

static void retries(void)
{
    static const char RID[] = "a-request-of-before";
    static shown_t shown;
    const char *inv = INVOICE;
    char id[24], code[64], params[700];
    gz_json_doc doc;
    obj_t o = {{0}, 0};
    gz_jw w;
    int st;
    read_shown(inv, &shown);
    CHECK(shown.read && shown.amount_msat == 2500000);
    clear();
    chan("ch_0000000000000001", GZ_CST_LIVE, 1);
    pay_id(RID, id);
    f_text(&o, GZ_VIEW_REC_ID, id);
    f8(&o, GZ_VPY_STATE, GZ_PAY_ST_DONE);
    f64(&o, GZ_VPY_AMOUNT, 2500);
    f64(&o, GZ_VPY_TAKEN, 2502);
    f_bytes(&o, GZ_VPY_HASH, shown.hash, 32);
    show(GZ_VIEW_PAYMENT, &o);
    /* L-2. That very payment is in view: it is the answer, never "look again, then pay". Kills paystate-made-forgotten. */
    CHECK(ask(RID, inv, 2500, &doc) == GZ_API_HELD && last_command == GZ_CMD_PAY_CHECK);
    gz_json_free(&doc);
    forgotten(RID, &st, code, params);
    CHECK(st == 200 && !code[0]);
    gz_jw_init(&w);
    CHECK(gzp_pay_answer(&A, GZ_API_C_PAY_SEND, RID, NULL, 0, &w) == 1);
    CHECK(w.len && strstr(w.buf, id) && strstr(w.buf, "\"state\":\"done\"") && strstr(w.buf, "\"replayed\":true"));
    gz_jw_free(&w);
    CHECK(kept() == 0);
    /* the id of another amount: refused as another request's, with no word of paying again. Kills paystate-made-any. */
    CHECK(ask(RID, inv, 2499, &doc) == GZ_API_HELD);
    gz_json_free(&doc);
    forgotten(RID, &st, code, params);
    CHECK(st == 409 && strcmp(code, "request_id_reused") == 0);
    CHECK(kept() == 0);
    /* no such payment: the missing review is said */
    CHECK(ask("a-new-request", inv, 2500, &doc) == GZ_API_HELD);
    gz_json_free(&doc);
    forgotten("a-new-request", &st, code, params);
    CHECK(st == 409 && strcmp(code, "review_expired") == 0);
    /* L-3. The API gives a call up: nothing of it is left for the same id sent again. Kills paystate-given-up-kept. */
    CHECK(ask("a-slow-request", inv, 2500, &doc) == GZ_API_HELD && kept() == 1);
    gz_json_free(&doc);
    gzp_pay_give_up(&A, GZ_API_C_PAY_SEND, "a-slow-request");
    CHECK(kept() == 0);
    CHECK(ask("a-slow-request", inv, 2500, &doc) == GZ_API_HELD && kept() == 1);
    gz_json_free(&doc);
    CHECK(commands == 5);
}

int main(void)
{
    A.pay = gzp_pay_new(0);
    A.node_running = 1;
    walk();
    retries();
    gzp_view_clear(&A.view);
    gzp_pay_free(A.pay);
    fflush(stdout);
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? 1 : 0;
}
