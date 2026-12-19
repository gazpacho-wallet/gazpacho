/* The host's Lightning node: the rules every adapter follows (spec/host-node.md
 * 2 to 4; gazpacho/host_node.h), Slice 5 piece 2. Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers. */
#include "gazpacho/host_node.h"
#include "gazpacho/payment.h"
#include "gazpacho/payment_ext.h"
#include "gazpacho/payment_rules.h"
#include "gazpacho/signing.h"

#include <string.h>

static int net_eq(const char a[GZ_HN_NETWORK_LEN], const char *b)
{
    size_t i;
    for (i = 0; i < GZ_HN_NETWORK_LEN; i++) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;   /* not NUL-terminated: never equal */
}

uint8_t gz_hn_start(gz_hn_t *h, const gz_hn_port_t *port, const char *network, const uint8_t known_id[33],
                    int records_current)
{
    gz_hn_info_t in;
    size_t n;
    if (!h) return GZ_HN_NODE_UNREADY;
    memset(h, 0, sizeof *h);
    if (!port || !port->info || !network) return GZ_HN_NODE_UNREADY;
    for (n = 0; n < GZ_HN_NETWORK_LEN && network[n]; n++) {
    }   /* no libc string calls in the core (node_isolation) */
    if (n == 0 || n >= GZ_HN_NETWORK_LEN) return GZ_HN_NODE_UNREADY;
    h->port = port;
    memcpy(h->network, network, n + 1u);
    h->records_current = records_current ? 1u : 0u;
    memset(&in, 0, sizeof in);
    if (port->info(port->ctx, &in) != 0) return GZ_HN_NODE_UNREADY;
    h->started = 1;
    memcpy(h->seen_id, in.node_id, 33);
    /* HN-7a: the node's network is the wallet's own, or the port stops */
    if (!net_eq(in.network, h->network)) {
        h->wrong_network = 1;
        return GZ_HN_NODE_UNREADY;
    }
    /* HN-7b: a key other than the one last confirmed stops wider payments */
    if (known_id && memcmp(known_id, in.node_id, 33) != 0) {
        memcpy(h->node_id, known_id, 33);
        h->id_changed = 1;
        return GZ_HN_NODE_UNREADY;
    }
    memcpy(h->node_id, in.node_id, 33);
    return GZ_HN_OK;
}

void gz_hn_confirm_node_id(gz_hn_t *h)
{
    if (!h || !h->started || h->wrong_network) return;
    memcpy(h->node_id, h->seen_id, 33);
    h->id_changed = 0;
}

void gz_hn_records_current(gz_hn_t *h)
{
    if (h) h->records_current = 1;
}

uint8_t gz_hn_ready(const gz_hn_t *h, uint32_t host_tip, gz_hn_info_t *info)
{
    gz_hn_info_t in;
    memset(&in, 0, sizeof in);
    if (info) memset(info, 0, sizeof *info);
    if (!h || !h->port || !h->port->info || !h->started || h->wrong_network || h->id_changed) return GZ_HN_NODE_UNREADY;
    if (h->port->info(h->port->ctx, &in) != 0) return GZ_HN_NODE_UNREADY;
    if (info) *info = in;
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_READY)) return GZ_HN_OK;
    if (!net_eq(in.network, h->network) || memcmp(in.node_id, h->node_id, 33) != 0 || !in.synced) return GZ_HN_NODE_UNREADY;
    if ((uint64_t)in.tip > (uint64_t)host_tip + GZ_HN_TIP_SKEW || (uint64_t)host_tip > (uint64_t)in.tip + GZ_HN_TIP_SKEW)
        return GZ_HN_NODE_UNREADY;
    return GZ_HN_OK;
}

static void res_failed(gz_hn_pay_res_t *out, uint8_t cls)
{
    memset(out, 0, sizeof *out);
    out->state = GZ_HN_PAY_FAILED;
    out->cls = cls;
}

/* SHA256(preimage) = hash (review B, M-b2) */
static int preimage_ok(const uint8_t preimage[32], const uint8_t hash[32])
{
    gz_sign_sha256_t s;
    uint8_t d[32];
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_PREIMAGE)) return 1;
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, preimage, 32);
    gz_sign_sha256_done(&s, d);
    return memcmp(d, hash, 32) == 0;
}

/* the node's answer to track, or NO_ANSWER; a state outside the four, or a
 * success whose preimage is not the hash's, is read as no answer (never as
 * a failure or a success) */
static void track_now(const gz_hn_t *h, const uint8_t hash[32], gz_hn_pay_res_t *out)
{
    gz_hn_pay_res_t r;
    memset(out, 0, sizeof *out);
    if (!h->port->track) return;
    memset(&r, 0, sizeof r);
    if (h->port->track(h->port->ctx, hash, &r) != 0) return;
    if (r.state != GZ_HN_PAY_SUCCEEDED && r.state != GZ_HN_PAY_FAILED && r.state != GZ_HN_PAY_IN_FLIGHT &&
        r.state != GZ_HN_PAY_UNKNOWN)
        return;
    if (r.state == GZ_HN_PAY_SUCCEEDED && !preimage_ok(r.preimage, hash)) return;
    *out = r;
}

void gz_hn_track(const gz_hn_t *h, const uint8_t payment_hash[32], gz_hn_pay_res_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!h || !h->port || !payment_hash) return;
    track_now(h, payment_hash, out);
}

static void pay_inner(const gz_hn_t *h, uint32_t host_tip, uint32_t limit_tip, const uint8_t payment_hash[32],
                      const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
                      uint32_t timeout_s, gz_hn_pay_res_t *out)
{
    gz_hn_info_t in;
    gz_hn_decoded_t d;
    gz_hn_pay_res_t r;
    int rc, drc;
    res_failed(out, GZ_HN_NODE_UNREADY);
    if (!h || !h->port || !payment_hash || !invoice || !h->port->pay || !h->port->track || !h->port->decode) return;
    /* HN-1b: an adapter that cannot make the node enforce the limits does not pay */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS) && !h->port->enforces_limits) return;
    /* host-node.md 4, H22: nothing paid until the records are proved current */
    if (!h->records_current) return;
    /* HN-7a */
    if (gz_hn_ready(h, host_tip, &in) != GZ_HN_OK) return;
    /* the node counts the limit from its tip now: lowered by any blocks it
     * moved past the tip the limit was counted from (L-2) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_READY) && in.tip > limit_tip) {
        if ((uint64_t)in.tip - limit_tip >= cltv_limit) return;
        cltv_limit -= in.tip - limit_tip;
    }
    /* HN-1a: track first, before anything else that could fail: a payment
     * the node knows is never started again, nor reported failed (M-b1) */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_TRACK)) {
        track_now(h, payment_hash, out);
        if (out->state != GZ_HN_PAY_UNKNOWN) return;   /* in flight, succeeded, failed, or no answer */
    }
    /* the string is the engine's invoice: its hash and amount, on our
     * network; a decode with no answer is no answer (M-b1) */
    memset(&d, 0, sizeof d);
    drc = h->port->decode(h->port->ctx, invoice, &d);
    if (drc < 0) {
        memset(out, 0, sizeof *out);
        return;
    }
    if (drc != 0 || !net_eq(d.network, h->network) || memcmp(d.payment_hash, payment_hash, 32) != 0 ||
        d.amount_msat != amt_msat) {
        res_failed(out, GZ_HN_INVOICE_REFUSED);
        return;
    }
    memset(&r, 0, sizeof r);
    /* HN-1b: the limits as hard limits, one part */
    if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LIMITS))
        rc = h->port->pay(h->port->ctx, invoice, amt_msat, fee_limit_msat, cltv_limit, 1, timeout_s, &r);
    else
        rc = h->port->pay(h->port->ctx, invoice, amt_msat, UINT64_MAX, UINT32_MAX, 1, timeout_s, &r);
    if (rc == 0 && ((r.state == GZ_HN_PAY_SUCCEEDED && preimage_ok(r.preimage, payment_hash)) ||
                    r.state == GZ_HN_PAY_IN_FLIGHT)) {
        *out = r;
        return;
    }
    if (rc == 0 && r.state == GZ_HN_PAY_FAILED && r.cls != GZ_HN_ALREADY_PAID && r.cls != GZ_HN_NODE_UNREADY) {
        *out = r;   /* the node's own final answer */
        return;
    }
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_NO_ANSWER)) {
        res_failed(out, GZ_HN_OTHER);
        return;
    }
    /* HN-1c: no answer, already_paid or node_unready: track decides */
    track_now(h, payment_hash, out);
    if (out->state != GZ_HN_PAY_UNKNOWN) return;
    if (rc == 0 && r.state == GZ_HN_PAY_FAILED && r.cls == GZ_HN_NODE_UNREADY)
        res_failed(out, GZ_HN_NODE_UNREADY);   /* refused before it started: nothing paid */
    else if (GZ_PAY_RULE(GZ_PAY_RULE_HN_LOST))
        memset(out, 0, sizeof *out);           /* NO_ANSWER: the request may still arrive (L-1) */
}

void gz_hn_pay(const gz_hn_t *h, uint32_t host_tip, uint32_t limit_tip, const uint8_t payment_hash[32],
               const char *invoice, uint64_t amt_msat, uint64_t fee_limit_msat, uint32_t cltv_limit,
               uint32_t timeout_s, gz_hn_pay_res_t *out)
{
    if (!out) return;
    pay_inner(h, host_tip, limit_tip, payment_hash, invoice, amt_msat, fee_limit_msat, cltv_limit, timeout_s, out);
    out->fee_over_limit = 0;
    /* L-b3: a route fee above the limit is flagged, never accounted silently */
    if (out->state == GZ_HN_PAY_SUCCEEDED && out->route_fee_msat > fee_limit_msat) out->fee_over_limit = 1;
}

int gz_hn_lost_pay_final(uint64_t sent_at, uint32_t sent_tip, uint32_t timeout_s, uint64_t inv_expires_at,
                         uint64_t now, uint32_t tip)
{
    uint64_t last = sent_at + timeout_s, blocks;
    if (last < sent_at) return 0;
    if (inv_expires_at > last) last = inv_expires_at;
    if (last > UINT64_MAX - GZ_HN_LATE_SLACK_S) return 0;
    if (now < last + GZ_HN_LATE_SLACK_S) return 0;
    /* L-b2: the chain moved on too, half the blocks of the span at least 2 */
    blocks = (last + GZ_HN_LATE_SLACK_S - sent_at) / 1200u;
    if (blocks < 2u) blocks = 2u;
    return (uint64_t)tip >= (uint64_t)sent_tip + blocks;
}

uint8_t gz_hn_hold_invoice(const gz_hn_t *h, uint32_t host_tip, uint64_t now, const uint8_t payment_hash[32],
                           uint64_t amt_msat, uint64_t expiry_s, uint32_t c_ext, const uint8_t *description_hash,
                           char *out, size_t cap)
{
    gz_hn_decoded_t d;
    gz_hn_held_t st;
    uint8_t cls = GZ_HN_OTHER, ignored;
    int bad;
    if (out && cap) out[0] = 0;
    if (!h || !h->port || !payment_hash || !out || cap < 2u || !h->port->hold_invoice || !h->port->decode ||
        !h->port->cancel)
        return GZ_HN_NODE_UNREADY;
    if (!h->records_current || gz_hn_ready(h, host_tip, NULL) != GZ_HN_OK) return GZ_HN_NODE_UNREADY;
    if (h->port->hold_invoice(h->port->ctx, payment_hash, amt_msat, expiry_s, c_ext, description_hash, out, cap, &cls) !=
        0) {
        /* no answer: the node may hold an open invoice for the hash; cancel
         * it (L-3), unless a payer has already paid one for the hash (L-b1) */
        out[0] = 0;
        memset(&st, 0, sizeof st);
        if (h->port->held_status && h->port->held_status(h->port->ctx, payment_hash, &st) == 0 &&
            (st.state == GZ_HN_HELD_OPEN || st.state == GZ_HN_HELD_UNKNOWN))
            (void)h->port->cancel(h->port->ctx, payment_hash, &ignored);
        return GZ_HN_NODE_UNREADY;
    }
    if (cls != GZ_HN_OK) {
        out[0] = 0;
        return cls;
    }
    out[cap - 1u] = 0;
    if (!GZ_PAY_RULE(GZ_PAY_RULE_HN_READBACK)) return GZ_HN_OK;
    /* HN-3b: read back; every field the engine's */
    memset(&d, 0, sizeof d);
    bad = h->port->decode(h->port->ctx, out, &d) != 0;
    bad = bad || !net_eq(d.network, h->network) || memcmp(d.payment_hash, payment_hash, 32) != 0;
    bad = bad || d.amount_msat != amt_msat || d.c != c_ext || d.expiry_s > expiry_s;
    bad = bad || now > UINT64_MAX - GZ_HN_CLOCK_SLACK_S || d.timestamp > now + GZ_HN_CLOCK_SLACK_S;
    bad = bad || memcmp(d.payee_id, h->node_id, 33) != 0;
    if (description_hash)
        bad = bad || !d.has_description_hash || memcmp(d.description_hash, description_hash, 32) != 0;
    else
        bad = bad || d.has_description_hash;
    if (!bad) return GZ_HN_OK;
    out[0] = 0;
    (void)h->port->cancel(h->port->ctx, payment_hash, &ignored);
    return GZ_HN_INVOICE_REFUSED;
}

uint8_t gz_hn_settle(const gz_hn_t *h, const uint8_t preimage[32])
{
    uint8_t cls = GZ_HN_OTHER;
    if (!h || !h->port || !h->port->settle || !preimage || !h->records_current) return GZ_HN_NODE_UNREADY;
    if (h->port->settle(h->port->ctx, preimage, &cls) != 0) return GZ_HN_NODE_UNREADY;
    return cls;
}

uint8_t gz_hn_cancel(const gz_hn_t *h, const uint8_t payment_hash[32])
{
    uint8_t cls = GZ_HN_OTHER;
    if (!h || !h->port || !h->port->cancel || !payment_hash) return GZ_HN_NODE_UNREADY;
    if (h->port->cancel(h->port->ctx, payment_hash, &cls) != 0) return GZ_HN_NODE_UNREADY;
    return cls;
}

uint8_t gz_hn_held_status(const gz_hn_t *h, const uint8_t payment_hash[32], gz_hn_held_t *out)
{
    if (out) memset(out, 0, sizeof *out);
    if (!h || !h->port || !h->port->held_status || !payment_hash || !out) return GZ_HN_NODE_UNREADY;
    if (h->port->held_status(h->port->ctx, payment_hash, out) != 0) {
        memset(out, 0, sizeof *out);
        return GZ_HN_NODE_UNREADY;
    }
    return GZ_HN_OK;
}

int gz_hn_hold_due(uint64_t accepted_at, uint64_t now, uint32_t hold_max_s, uint32_t tip, uint32_t h_ext,
                   uint32_t delta_ext, uint32_t c_m)
{
    uint32_t max_s = hold_max_s < GZ_HN_HOLD_MAX_S ? hold_max_s : GZ_HN_HOLD_MAX_S;
    /* a clock behind the acceptance ends the hold too (fail closed: a cancel is a refused receive) */
    if (now < accepted_at || now - accepted_at >= max_s) return 1;
    return (int64_t)tip > (int64_t)h_ext - (int64_t)delta_ext - (int64_t)c_m;
}

uint16_t gz_hn_fail_code(uint8_t cls)
{
    switch (cls) {
    case GZ_HN_NO_ROUTE:
    case GZ_HN_TIMEOUT:
        return GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE;
    case GZ_HN_PAYEE_REFUSED:
        return GZ_PAY_F_INCORRECT_OR_UNKNOWN;
    default:
        return GZ_PW_F_TEMPORARY_NODE_FAILURE;
    }
}
