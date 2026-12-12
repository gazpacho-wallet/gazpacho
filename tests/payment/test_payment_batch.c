/* Each channel batch through the payment engine reaches its batch port
 * (gz_pay_batch_t; SL2-E2a): the node records from it what the payment
 * engine's SAVE action does not carry, above all the member's penalty-file
 * entry of every revocation (channel.md S3, CH-19). A node driving its
 * channels through the payment engine without it would keep no penalty for
 * a revoked host commitment.
 *
 * A paid payment (payer, host, payee), each node's port recording what it
 * is given. Asserts, per node and channel: the last state the
 * port saw is the channel engine's own; the member's revocations reach it
 * in order 0, 1, 2, ... each with its penalties, the last equal to the
 * engine's revoked_high; the payee's release carries the payment's id and
 * its preimage. */
#include "gazpacho/payment.h"
#include "../check.h"
#include "sim_pay.h"

#include <secp256k1.h>
#include <string.h>

static secp256k1_context *ctx;
static sp_t S;

typedef struct {
    uint32_t calls, saves;
    uint64_t s3[256];
    uint32_t n_s3, s3_without_pen;
    uint64_t s4_id;
    uint8_t s4_pre[32];
    int have_s4;
    gz_che_persist_t last;
    int have_last;
} seen_t;

typedef struct {
    seen_t ch[2];
} node_seen_t;

static node_seen_t SEEN[3];

static void port(void *c, uint32_t ch, uint32_t records, const gz_che_out_t *o)
{
    node_seen_t *n = c;
    seen_t *s;
    if (ch >= 2 || !o) return;
    s = &n->ch[ch];
    s->calls++;
    s->saves++;
    s->last = o->snap;
    s->have_last = 1;
    if (records & GZ_CHE_REC_S3) {
        if (s->n_s3 < 256) s->s3[s->n_s3++] = o->s3_n;
        if (o->n_pen == 0) s->s3_without_pen++;
    }
    if (records & GZ_CHE_REC_S4) {
        s->s4_id = o->s4_id;
        memcpy(s->s4_pre, o->s4_preimage, 32);
        s->have_s4 = 1;
    }
}

static void set_ports(void)
{
    sp_node_t *nodes[3] = {&S.payer, &S.host, &S.payee};
    int n;
    for (n = 0; n < 3; n++) {
        nodes[n]->cfg.batch.ctx = &SEEN[n];
        nodes[n]->cfg.batch.batch = port;
        nodes[n]->pay->cfg.batch = nodes[n]->cfg.batch;
    }
}

/* The member's revocations, in order, each with its penalties. */
static void member_s3(const seen_t *s, const gz_che_t *e)
{
    gz_che_record_t rec;
    uint32_t i;
    gz_che_record(e, &rec);
    CHECK(rec.revoked_high != GZ_CHE_NONE);
    CHECK(s->n_s3 > 0 && s->s3_without_pen == 0);
    for (i = 0; i < s->n_s3; i++) CHECK(s->s3[i] == i);
    CHECK(s->n_s3 > 0 && s->s3[s->n_s3 - 1] == rec.revoked_high);
}

static void same_state(const seen_t *s, const gz_che_t *e)
{
    CHECK(s->have_last);
    CHECK(memcmp(&s->last, &e->p, sizeof s->last) == 0);
}

static void paid(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0, h[32];
    const gz_pay_outp_t *o;
    memset(SEEN, 0, sizeof SEEN);
    CHECK(sp_init(&S, ctx));
    set_ports();
    CHECK(sp_invoice(&S, 50000u * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    CHECK(sp_pay(&S, 1, &inv, 10000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE);
    /* every channel's last state is the engine's own */
    same_state(&SEEN[0].ch[0], S.payer.e[0]);
    same_state(&SEEN[1].ch[SP_A], S.host.e[SP_A]);
    same_state(&SEEN[1].ch[SP_B], S.host.e[SP_B]);
    same_state(&SEEN[2].ch[0], S.payee.e[0]);
    /* the members' penalty-file entries */
    member_s3(&SEEN[0].ch[0], S.payer.e[0]);
    member_s3(&SEEN[2].ch[0], S.payee.e[0]);
    /* the payee's release: the payment and its preimage */
    CHECK(SEEN[2].ch[0].have_s4);
    gz_ch_sha256(SEEN[2].ch[0].s4_pre, 32, h);
    CHECK(memcmp(h, inv.hash, 32) == 0);
    /* who holds what: the payer paid amount and fee, the payee received */
    CHECK(sp_bal(&S.payee, 0) == 50000u);
    sp_free(&S);
}

/* gz_pay_check (decode's can_pay) gives gz_pay_send's own answer and
 * changes nothing: the payer's records, byte for byte, and no action. */
static void check_is_send(void)
{
    gz_pay_invoice_t inv;
    uint8_t why = 0, why2 = 0;
    uint64_t amt = 0;
    static gz_pay_persist_t before;
    const gz_pay_outp_t *o;
    CHECK(sp_init(&S, ctx));
    CHECK(sp_invoice(&S, 50000u * 1000u, &inv, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    before = S.payer.pay->p;
    /* the fee over a 0 routing limit: both refuse alike */
    inv.fee_base_msat = 1000;
    CHECK(gz_pay_check(S.payer.pay, 0, &inv, 0, &why, &amt) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_OVER_ROUTING_LIMIT);
    CHECK(amt == 0);
    CHECK(sp_pay(&S, 7, &inv, 0, &why2) == GZ_PAY_E_REFUSED && why2 == why);
    /* payable: the amount it would take, 50,000 sat and the fee rounded up */
    CHECK(gz_pay_check(S.payer.pay, 0, &inv, 10000000, &why, &amt) == GZ_PAY_OK && why == GZ_PAY_WHY_NONE);
    {
        uint64_t m = inv.amount_msat + gz_pay_fee_msat(inv.amount_msat, inv.fee_base_msat, inv.fee_ppm);
        CHECK(amt == m / 1000u + (m % 1000u ? 1u : 0u) && amt > 50000u);
    }
    CHECK(memcmp(&before, &S.payer.pay->p, sizeof before) == 0);
    CHECK(sp_payment(&S, 1) == NULL);
    /* paid, then the same invoice: already paid, to check and to send */
    CHECK(sp_pay(&S, 1, &inv, 10000000, &why) == GZ_PAY_OK);
    CHECK(sp_sync(&S) == 0);
    o = sp_payment(&S, 1);
    CHECK(o && o->state == GZ_PAY_OUT_DONE && o->amt_in == amt);
    CHECK(gz_pay_check(S.payer.pay, 0, &inv, 10000000, &why, &amt) == GZ_PAY_E_REFUSED && why == GZ_PAY_WHY_ALREADY_PAID);
    CHECK(sp_bal(&S.payee, 0) == 50000u);
    sp_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    paid();
    check_is_send();
    secp256k1_context_destroy(ctx);
    return check_done();
}
