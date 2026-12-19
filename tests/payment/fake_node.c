/* The fake host's node (spec/host-node.md HN-9; tests/payment/fake_node.h).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "fake_node.h"
#include "gazpacho/signing.h"
#include "fake_node_keys.h"
#include "superscalar/bolt11.h"

#include <string.h>

#define FN_TIMESTAMP 1800000000u

static void sha(const uint8_t in[32], uint8_t out[32])
{
    gz_sign_sha256_t s;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, in, 32);
    gz_sign_sha256_done(&s, out);
}


/* copy a network name into an 8-byte field, always NUL-terminated */
static void copy_net(char dst[8], const char *src)
{
    size_t i;
    for (i = 0; i < 7u && src[i]; i++) dst[i] = src[i];
    for (; i < 8u; i++) dst[i] = 0;
}

static void log_call(fake_node_t *f, uint32_t what)
{
    if (f->n_log < sizeof f->calls_log / sizeof f->calls_log[0]) f->calls_log[f->n_log++] = what;
}

void fn_init(fake_node_t *f, secp256k1_context *ctx, const uint8_t node_sec[32], const char *network, uint32_t tip)
{
    memset(f, 0, sizeof *f);
    f->ctx = ctx;
    memcpy(f->node_sec, node_sec, 32);
    (void)gzst_fn_pub(ctx, node_sec, f->info.node_id);
    copy_net(f->info.network, network);
    f->info.tip = tip;
    f->info.synced = 1;
    f->guard = 1;
    f->K_node = 10;
}

static int encode(fake_node_t *f, const uint8_t sec[32], const uint8_t hash[32], uint64_t amt, uint32_t c,
                  uint64_t expiry, const uint8_t *dh, char *out, size_t cap)
{
    uint64_t ts = FN_TIMESTAMP + (f->hold_future_ts ? 31u : 0u);
    return gzst_fn_invoice(f->ctx, sec, f->info.network, hash, amt, c, ts, expiry, dh, out, cap);
}

int fn_add_payee(fake_node_t *f, const uint8_t payee_sec[32], const uint8_t preimage[32], uint64_t amt_msat,
                 uint32_t c, uint64_t route_fee_msat, uint32_t route_cltv, uint8_t script, uint8_t fail_cls,
                 const char **inv)
{
    fn_payee_t *p;
    if (f->n_payees >= FN_MAX) return -1;
    p = &f->payees[f->n_payees];
    memset(p, 0, sizeof *p);
    memcpy(p->preimage, preimage, 32);
    sha(preimage, p->hash);
    p->amt_msat = amt_msat;
    p->route_fee_msat = route_fee_msat;
    p->route_cltv = route_cltv;
    p->script = script;
    p->fail_cls = fail_cls;
    if (!encode(f, payee_sec, p->hash, amt_msat, c, 3600, NULL, p->inv, sizeof p->inv)) return -1;
    if (inv) *inv = p->inv;
    return f->n_payees++;
}

static fn_pay_t *last_pay(fake_node_t *f, const uint8_t hash[32])
{
    int i;
    for (i = f->n_pays - 1; i >= 0; i--)
        if (memcmp(f->pays[i].hash, hash, 32) == 0) return &f->pays[i];
    return NULL;
}

static void money_moves(fake_node_t *f, fn_pay_t *p)
{
    const fn_payee_t *e = &f->payees[p->payee];
    f->node -= (int64_t)(e->amt_msat + p->route_fee_msat);
    f->payee += (int64_t)e->amt_msat;
    f->route += (int64_t)p->route_fee_msat;
}

static void res_of(const fake_node_t *f, const fn_pay_t *p, gz_hn_pay_res_t *out)
{
    memset(out, 0, sizeof *out);
    out->state = p->state;
    out->cls = p->cls;
    if (p->state == GZ_HN_PAY_SUCCEEDED) {
        memcpy(out->preimage, f->payees[p->payee].preimage, 32);
        out->route_fee_msat = p->route_fee_msat;
    }
}

static int op_pay(void *ctx, const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
                  uint32_t max_parts, uint32_t timeout_s, gz_hn_pay_res_t *out)
{
    fake_node_t *f = ctx;
    fn_pay_t *prev, *p;
    int i, payee = -1, lose_after;
    (void)timeout_s;
    memset(out, 0, sizeof *out);
    if (f->unreachable) return -1;
    if (f->lose_before) {
        f->lose_before = 0;
        return -1;
    }
    if (f->pay_late) {
        /* the request is in transit: no answer now, its effect later */
        f->pay_late = 0;
        if (strlen(invoice) >= sizeof f->late.inv) return -1;
        f->late.pending = 1;
        memcpy(f->late.inv, invoice, strlen(invoice) + 1u);
        f->late.amt_msat = amt_msat;
        f->late.fee_limit_msat = fee_limit_msat;
        f->late.cltv_limit = cltv_limit;
        f->late.max_parts = max_parts;
        return -1;
    }
    lose_after = f->lose_after;
    f->lose_after = 0;
    f->pay_calls++;
    log_call(f, 1);
    if (f->answer_node_unready) {
        f->answer_node_unready = 0;
        out->state = GZ_HN_PAY_FAILED;
        out->cls = GZ_HN_NODE_UNREADY;
        return 0;
    }
    for (i = 0; i < f->n_payees; i++)
        if (strcmp(f->payees[i].inv, invoice) == 0) payee = i;
    if (payee < 0 || amt_msat != f->payees[payee].amt_msat) {
        out->state = GZ_HN_PAY_FAILED;
        out->cls = GZ_HN_INVOICE_REFUSED;
        return lose_after ? -1 : 0;
    }
    prev = last_pay(f, f->payees[payee].hash);
    if (prev && (prev->state == GZ_HN_PAY_IN_FLIGHT || prev->state == GZ_HN_PAY_SUCCEEDED)) {
        if (f->guard) {
            out->state = GZ_HN_PAY_FAILED;
            out->cls = GZ_HN_ALREADY_PAID;
            return lose_after ? -1 : 0;
        }
        f->violations++;
    }
    if (f->n_pays >= (int)(sizeof f->pays / sizeof f->pays[0])) return -1;
    p = &f->pays[f->n_pays++];
    memset(p, 0, sizeof *p);
    memcpy(p->hash, f->payees[payee].hash, 32);
    p->payee = payee;
    p->route_fee_msat = f->payees[payee].route_fee_msat;
    p->expiry = f->info.tip + f->payees[payee].route_cltv;
    if (p->route_fee_msat > fee_limit_msat || f->payees[payee].route_cltv > cltv_limit || max_parts != 1) {
        if (f->guard) {
            p->state = GZ_HN_PAY_FAILED;
            p->cls = GZ_HN_NO_ROUTE;
            p->expiry = 0;
            res_of(f, p, out);
            return lose_after ? -1 : 0;
        }
        f->violations++;
    }
    switch (f->payees[payee].script) {
    case FN_SUCCEED:
        p->state = GZ_HN_PAY_SUCCEEDED;
        money_moves(f, p);
        break;
    case FN_FAIL:
        p->state = GZ_HN_PAY_FAILED;
        p->cls = f->payees[payee].fail_cls;
        p->expiry = 0;
        break;
    default:
        p->state = GZ_HN_PAY_IN_FLIGHT;
        break;
    }
    res_of(f, p, out);
    if (f->pay_lie && out->state == GZ_HN_PAY_SUCCEEDED) {
        f->pay_lie = 0;
        out->preimage[0] ^= 1;
    }
    return lose_after ? -1 : 0;
}

int fn_deliver_late(fake_node_t *f)
{
    gz_hn_pay_res_t r;
    char inv[FN_INV_LEN];
    if (!f->late.pending) return 0;
    f->late.pending = 0;
    memcpy(inv, f->late.inv, sizeof inv);
    (void)op_pay(f, inv, f->late.amt_msat, f->late.fee_limit_msat, f->late.cltv_limit, f->late.max_parts, 60, &r);
    return 1;
}

static int op_track(void *ctx, const uint8_t hash[32], gz_hn_pay_res_t *out)
{
    fake_node_t *f = ctx;
    const fn_pay_t *p;
    memset(out, 0, sizeof *out);
    if (f->unreachable) return -1;
    if (f->track_lost) {
        f->track_lost = 0;
        return -1;
    }
    f->track_calls++;
    log_call(f, 2);
    if (f->track_blind) {
        f->track_blind = 0;
        out->state = GZ_HN_PAY_UNKNOWN;
        return 0;
    }
    p = last_pay(f, hash);
    /* as LND: a later attempt's state; a success anywhere wins */
    {
        int i;
        for (i = 0; i < f->n_pays; i++)
            if (memcmp(f->pays[i].hash, hash, 32) == 0 && f->pays[i].state == GZ_HN_PAY_SUCCEEDED) p = &f->pays[i];
    }
    if (!p) {
        out->state = GZ_HN_PAY_UNKNOWN;
        return 0;
    }
    res_of(f, p, out);
    if (f->track_lie && out->state == GZ_HN_PAY_SUCCEEDED) {
        f->track_lie = 0;
        out->preimage[31] ^= 0x80;
    }
    return 0;
}

void fn_resolve(fake_node_t *f, const uint8_t hash[32], int succeed, uint8_t cls)
{
    int i;
    for (i = 0; i < f->n_pays; i++) {
        fn_pay_t *p = &f->pays[i];
        if (memcmp(p->hash, hash, 32) != 0 || p->state != GZ_HN_PAY_IN_FLIGHT) continue;
        if (succeed) {
            p->state = GZ_HN_PAY_SUCCEEDED;
            money_moves(f, p);
        } else {
            p->state = GZ_HN_PAY_FAILED;
            p->cls = cls;
        }
    }
}

int fn_paid_count(const fake_node_t *f, const uint8_t hash[32])
{
    int i, n = 0;
    for (i = 0; i < f->n_pays; i++)
        if (memcmp(f->pays[i].hash, hash, 32) == 0 && f->pays[i].state == GZ_HN_PAY_SUCCEEDED) n++;
    return n;
}

static fn_hold_t *hold_of(fake_node_t *f, const uint8_t hash[32])
{
    int i;
    for (i = 0; i < f->n_holds; i++)
        if (memcmp(f->holds[i].hash, hash, 32) == 0) return &f->holds[i];
    return NULL;
}

const fn_hold_t *fn_hold(const fake_node_t *f, const uint8_t hash[32])
{
    return hold_of((fake_node_t *)f, hash);
}

static int op_hold_invoice(void *ctx, const uint8_t hash[32], uint64_t amt_msat, uint64_t expiry_s, uint32_t c_ext,
                           const uint8_t *dh, char *out, size_t cap, uint8_t *cls)
{
    fake_node_t *f = ctx;
    fn_hold_t *h;
    uint8_t hh[32], odh[32];
    *cls = GZ_HN_OTHER;
    if (f->unreachable) return -1;
    if (f->lose_before) {
        f->lose_before = 0;
        return -1;
    }
    if (hold_of(f, hash) && f->hold_lose_after) {
        f->hold_lose_after = 0;
        return -1;   /* a repeated request, its answer lost */
    }
    if (hold_of(f, hash) || f->n_holds >= FN_MAX) {
        *cls = GZ_HN_INVOICE_REFUSED;
        return 0;
    }
    h = &f->holds[f->n_holds++];
    memset(h, 0, sizeof *h);
    memcpy(h->hash, hash, 32);
    h->amt_msat = amt_msat;
    h->c_ext = c_ext;
    h->state = GZ_HN_HELD_OPEN;
    memcpy(hh, hash, 32);
    if (f->hold_bad_hash) hh[0] ^= 1;
    if (f->hold_add_dh || f->hold_other_dh) {
        memset(odh, 0xee, 32);
        dh = odh;
    }
    if (!encode(f, f->node_sec, hh, amt_msat + (f->hold_bad_amt ? 1000u : 0u), c_ext - (f->hold_bad_c ? 1u : 0u),
                expiry_s + (f->hold_long_expiry ? 1u : 0u), dh, h->inv, sizeof h->inv) ||
        strlen(h->inv) + 1u > cap)
        return -1;
    f->hold_bad_hash = f->hold_bad_amt = f->hold_bad_c = f->hold_long_expiry = f->hold_future_ts = 0;
    if (f->hold_lose_after) {
        f->hold_lose_after = 0;
        return -1;   /* made, the answer lost */
    }
    f->hold_add_dh = f->hold_other_dh = 0;
    memcpy(out, h->inv, strlen(h->inv) + 1u);
    *cls = GZ_HN_OK;
    return 0;
}

void fn_hold_paid(fake_node_t *f, const uint8_t hash[32], uint64_t amt_msat, uint32_t h_ext)
{
    fn_hold_t *h = hold_of(f, hash);
    if (!h || h->state != GZ_HN_HELD_OPEN) return;
    f->payer -= (int64_t)amt_msat;
    h->paid_msat = amt_msat;
    h->h_ext = h_ext;
    if (amt_msat >= h->amt_msat) h->state = GZ_HN_HELD_ACCEPTED;
}

static void refund(fake_node_t *f, fn_hold_t *h)
{
    f->payer += (int64_t)h->paid_msat;
    h->paid_msat = 0;
    h->state = GZ_HN_HELD_CANCELLED;
}

void fn_tip(fake_node_t *f, uint32_t tip)
{
    int i;
    f->info.tip = tip;
    for (i = 0; i < f->n_holds; i++)
        if (f->holds[i].state == GZ_HN_HELD_ACCEPTED && tip + f->K_node >= f->holds[i].h_ext) refund(f, &f->holds[i]);
}

static int op_settle(void *ctx, const uint8_t preimage[32], uint8_t *cls)
{
    fake_node_t *f = ctx;
    uint8_t hash[32];
    fn_hold_t *h;
    if (f->unreachable) return -1;
    sha(preimage, hash);
    h = hold_of(f, hash);
    *cls = GZ_HN_OTHER;
    if (!h) return 0;
    if (h->state == GZ_HN_HELD_SETTLED) {
        *cls = GZ_HN_OK;
    } else if (h->state == GZ_HN_HELD_CANCELLED) {
        *cls = GZ_HN_CANCELLED;
    } else if (h->state == GZ_HN_HELD_ACCEPTED) {
        f->node += (int64_t)h->paid_msat;
        h->state = GZ_HN_HELD_SETTLED;
        *cls = GZ_HN_OK;
    }
    return 0;
}

static int op_cancel(void *ctx, const uint8_t hash[32], uint8_t *cls)
{
    fake_node_t *f = ctx;
    fn_hold_t *h;
    if (f->unreachable) return -1;
    f->cancel_calls++;
    h = hold_of(f, hash);
    if (h && (h->state == GZ_HN_HELD_OPEN || h->state == GZ_HN_HELD_ACCEPTED)) refund(f, h);
    *cls = GZ_HN_OK;   /* HN-5a: unknown, cancelled or settled is not an error */
    return 0;
}

static int op_held_status(void *ctx, const uint8_t hash[32], gz_hn_held_t *out)
{
    fake_node_t *f = ctx;
    const fn_hold_t *h;
    memset(out, 0, sizeof *out);
    if (f->unreachable) return -1;
    h = hold_of(f, hash);
    if (!h) return 0;
    out->state = h->state;
    if (h->state == GZ_HN_HELD_ACCEPTED) {
        out->amt_msat = h->paid_msat;
        out->h_ext = h->h_ext;
    }
    return 0;
}

static int op_info(void *ctx, gz_hn_info_t *out)
{
    fake_node_t *f = ctx;
    if (f->unreachable) return -1;
    *out = f->info;
    return 0;
}

static int op_decode(void *ctx, const char *invoice, gz_hn_decoded_t *out)
{
    fake_node_t *f = ctx;
    bolt11_invoice_t b;
    memset(out, 0, sizeof *out);
    if (f->unreachable) return -1;
    if (f->decode_lost) {
        f->decode_lost = 0;
        return -1;
    }
    if (!bolt11_decode(f->ctx, invoice, &b)) return 1;
    copy_net(out->network, b.network);
    memcpy(out->payment_hash, b.payment_hash, 32);
    out->amount_msat = b.has_amount ? b.amount_msat : 0;
    out->c = b.min_final_cltv_expiry < 0 ? 0u : (uint32_t)b.min_final_cltv_expiry;
    out->timestamp = b.timestamp;
    out->expiry_s = b.expiry;
    memcpy(out->payee_id, b.payee_pubkey, 33);
    out->has_description_hash = (uint8_t)(b.has_description_hash != 0);
    if (b.has_description_hash) memcpy(out->description_hash, b.description_hash, 32);
    return 0;
}

gz_hn_port_t fn_port(fake_node_t *f)
{
    gz_hn_port_t p;
    memset(&p, 0, sizeof p);
    p.ctx = f;
    p.enforces_limits = 1;
    p.pay = op_pay;
    p.track = op_track;
    p.hold_invoice = op_hold_invoice;
    p.settle = op_settle;
    p.cancel = op_cancel;
    p.held_status = op_held_status;
    p.info = op_info;
    p.decode = op_decode;
    return p;
}
