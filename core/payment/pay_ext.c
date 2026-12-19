/* Payments out to the wider network, piece 1: the signed quote and its
 * arithmetic (spec/payment.md PW-1, PW-3, PW-4, PW-5, PW-8 steps 2 to 6;
 * gazpacho/payment_ext.h). Built on tentative owner decisions (2026-12-07);
 * to be compared with the owner's final answers. */
#include "gazpacho/payment_ext.h"
#include "gazpacho/payment_rules.h"
#include "gazpacho/signing.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* 21e6 BTC in msat: no amount of a quote is above it, so two sum in 64 bits */
#define PW_MSAT_MAX 2100000000000000000ull

static uint8_t *put_be(uint8_t *p, uint64_t v, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8u * (n - 1u - i)));
    return p + n;
}

void gz_pw_quote_signed_bytes(const gz_pw_quote_t *q, uint8_t out[GZ_PW_QUOTE_SIGNED_LEN])
{
    uint8_t *p = out;
    memcpy(p, q->channel_id, 32);
    p += 32;
    memcpy(p, q->quote_id, 32);
    p += 32;
    memcpy(p, q->payment_hash, 32);
    p += 32;
    p = put_be(p, q->amt_out_msat, 8);
    p = put_be(p, q->route_fee_limit_msat, 8);
    p = put_be(p, q->host_fee_msat, 8);
    p = put_be(p, q->cltv_budget, 4);
    p = put_be(p, q->quote_expiry, 8);
    memcpy(p, q->ext_node_id, 33);
}

void gz_pw_quote_digest(const gz_pw_quote_t *q, uint8_t out[32])
{
    uint8_t s[GZ_PW_QUOTE_SIGNED_LEN];
    gz_sign_sha256_t h;
    gz_pw_quote_signed_bytes(q, s);
    gz_sign_tagged_init(&h, "gazpacho/ext-quote");
    gz_sign_sha256_write(&h, s, sizeof s);
    gz_sign_sha256_done(&h, out);
}

int gz_pw_quote_sig_ok(const secp256k1_context *ctx, const uint8_t host_id[33], const gz_pw_quote_t *q)
{
    secp256k1_xonly_pubkey pk;
    uint8_t d[32];
    if (!ctx || !host_id || !q || (host_id[0] != 2 && host_id[0] != 3)) return 0;
    if (!secp256k1_xonly_pubkey_parse(ctx, &pk, host_id + 1)) return 0;
    gz_pw_quote_digest(q, d);
    return secp256k1_schnorrsig_verify(ctx, q->sig, d, 32, &pk) ? 1 : 0;
}

uint32_t gz_pw_pay_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host, uint32_t K_out)
{
    return gz_pay_in_delta(n, A, B, M_host) + K_out;
}

uint32_t gz_pw_h_in(uint32_t tip, uint32_t cltv_budget, uint32_t n, uint32_t A, uint32_t B, uint32_t M_host)
{
    uint64_t h = (uint64_t)tip + cltv_budget + gz_pay_in_delta(n, A, B, M_host) + GZ_PAY_PAD;
    return h > 0xffffffffu ? 0u : (uint32_t)h;
}

/* sat to msat, saturating at PW_MSAT_MAX */
static uint64_t msat_of(uint64_t sat)
{
    return sat > PW_MSAT_MAX / 1000u ? PW_MSAT_MAX : sat * 1000u;
}

/* cltv_budget's ceiling for member c: CLTV_MAX − Δ_in(m) − PAY_PAD, or −1 when none fits */
static int64_t budget_max(const gz_pay_chan_t *c)
{
    return (int64_t)GZ_PAY_CLTV_MAX - gz_pay_in_delta(c->n, c->A, c->B, c->M_host) - GZ_PAY_PAD;
}

uint8_t gz_pw_quote_make(const gz_pay_chan_t *c, const uint8_t channel_id[32], const uint8_t quote_id[32],
                         const uint8_t ext_node_id[33], uint64_t now, const gz_pw_quote_ask_t *a, gz_pw_quote_t *q)
{
    uint64_t budget;
    if (!q) return GZ_PW_REFUSE_INVOICE;
    memset(q, 0, sizeof *q);
    if (!c || !channel_id || !quote_id || !ext_node_id || !a) return GZ_PW_REFUSE_INVOICE;
    if (!a->amt_out_msat || a->amt_out_msat < msat_of(c->payment_min_sat) || a->amt_out_msat > msat_of(c->payment_max_sat))
        return GZ_PW_REFUSE_AMOUNT;
    /* the node's limit is route_cltv + PAY_PAD less the tips' skew (≤ 2), so
     * at least c + 1 (PW-8 step 5) only from route_cltv ≥ c */
    budget = (uint64_t)a->route_cltv + a->K_out;
    if (a->route_cltv < a->c || (int64_t)budget > budget_max(c) || a->route_fee_limit_msat > PW_MSAT_MAX)
        return GZ_PW_REFUSE_NO_ROUTE;
    memcpy(q->channel_id, channel_id, 32);
    memcpy(q->quote_id, quote_id, 32);
    memcpy(q->payment_hash, a->payment_hash, 32);
    q->amt_out_msat = a->amt_out_msat;
    q->route_fee_limit_msat = a->route_fee_limit_msat;
    q->host_fee_msat = gz_pay_fee_msat(a->amt_out_msat, c->fee_base_msat, c->fee_ppm);
    q->cltv_budget = (uint32_t)budget;
    q->quote_expiry = now + GZ_PW_QUOTE_TTL;
    memcpy(q->ext_node_id, ext_node_id, 33);
    return 0;
}

uint8_t gz_pw_quote_check(const secp256k1_context *ctx, const gz_pay_chan_t *c, const uint8_t channel_id[32],
                          const gz_pay_invoice_t *inv, const gz_pw_quote_t *q, uint64_t routing_limit_msat,
                          uint64_t can_send_msat, uint64_t confirmed_msat, uint32_t tip, uint64_t now,
                          gz_pw_pay_t *out)
{
    uint64_t fees, amt_in, h_in;
    uint32_t d_in;
    if (out) memset(out, 0, sizeof *out);
    if (!c || !channel_id || !inv || !q || !out) return GZ_PAY_WHY_FAILED;
    if (!inv->amount_msat || inv->amount_msat > PW_MSAT_MAX) return GZ_PAY_WHY_NOT_AN_INVOICE;
    /* step 2: signed by the host, for this channel, this invoice */
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_SIG) && !gz_pw_quote_sig_ok(ctx, c->host_id, q)) return GZ_PW_WHY_QUOTE_MISMATCH;
    if (memcmp(q->channel_id, channel_id, 32) != 0 || memcmp(q->payment_hash, inv->hash, 32) != 0 ||
        q->amt_out_msat != inv->amount_msat)
        return GZ_PW_WHY_QUOTE_MISMATCH;
    /* step 3: host_fee is the frozen terms' fee, recomputed */
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_FEE) &&
        q->host_fee_msat != gz_pay_fee_msat(inv->amount_msat, c->fee_base_msat, c->fee_ppm))
        return GZ_PW_WHY_QUOTE_MISMATCH;
    /* step 4: both fees within the person's limit; the amount within the
     * terms; the total within what the channel can send */
    if (q->route_fee_limit_msat > PW_MSAT_MAX || q->host_fee_msat > PW_MSAT_MAX) return GZ_PAY_WHY_OVER_ROUTING_LIMIT;
    fees = q->route_fee_limit_msat + q->host_fee_msat;
    if (fees > routing_limit_msat) return GZ_PAY_WHY_OVER_ROUTING_LIMIT;
    if (q->amt_out_msat < msat_of(c->payment_min_sat)) return GZ_PAY_WHY_BELOW_PAYMENT_MIN;
    if (q->amt_out_msat > msat_of(c->payment_max_sat)) return GZ_PAY_WHY_ABOVE_PAYMENT_MAX;
    amt_in = q->amt_out_msat + fees;
    if (amt_in > can_send_msat) return GZ_PAY_WHY_NOT_ENOUGH_BALANCE;
    /* step 5: room for the invoice's c, and h_in ≤ tip + CLTV_MAX */
    d_in = gz_pay_in_delta(c->n, c->A, c->B, c->M_host);
    if ((uint64_t)q->cltv_budget < (uint64_t)inv->c + 1u || (int64_t)q->cltv_budget > budget_max(c))
        return GZ_PAY_WHY_NOT_AN_INVOICE;
    h_in = (uint64_t)tip + q->cltv_budget + d_in + GZ_PAY_PAD;
    if (h_in > 0xffffffffu) return GZ_PAY_WHY_NOT_AN_INVOICE;
    /* step 6: not within 5 s of its expiry at the wallet's clock */
    if (now + GZ_PW_MEMBER_MARGIN_S > q->quote_expiry) return GZ_PW_WHY_QUOTE_EXPIRED;
    /* D-273-2 (tentative, coordinator): and not longer than QUOTE_TTL plus
     * the clock slack: a quote the host may not honour so long is not its */
    if (now > UINT64_MAX - GZ_PW_QUOTE_TTL - GZ_PW_CLOCK_SLACK_S ||
        q->quote_expiry > now + GZ_PW_QUOTE_TTL + GZ_PW_CLOCK_SLACK_S)
        return GZ_PW_WHY_QUOTE_MISMATCH;
    /* step 7: the stop dates, the host learning the secret by h_in − Δ_in(m) */
    if (tip >= c->host_stop_credit || h_in - d_in > c->host_force_by) return GZ_PAY_WHY_TOO_CLOSE_TO_END;
    /* PW-5: never more than the total the person confirmed */
    if (GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_TOTAL) && confirmed_msat && amt_in > confirmed_msat)
        return GZ_PW_WHY_QUOTE_ABOVE_CONFIRMED;
    out->amt_in_msat = amt_in;
    out->h_in = (uint32_t)h_in;
    out->outgoing_cltv = (uint32_t)(h_in - d_in);
    return GZ_PAY_WHY_NONE;
}

uint16_t gz_pw_host_check(const gz_pay_chan_t *c, const gz_pw_issued_t *iss, int quote_used, int hash_busy,
                          const gz_pw_add_t *add, uint32_t K_out, uint32_t tip, uint32_t node_tip, uint64_t now,
                          uint32_t *node_cltv_limit)
{
    const gz_pw_quote_t *q;
    int64_t d_in, limit, k_out, cap;
    uint32_t base;
    if (node_cltv_limit) *node_cltv_limit = 0;
    if (!c || !add || !node_cltv_limit || !iss) return GZ_PW_F_PERMANENT_NODE_FAILURE;
    q = &iss->q;
    /* step 2: a quote this host issued for this channel, unused, in time */
    if (memcmp(q->channel_id, add->channel_id, 32) != 0 || quote_used) return GZ_PW_F_PERMANENT_NODE_FAILURE;
    if (q->quote_expiry > UINT64_MAX - GZ_PW_HOST_GRACE_S || now > q->quote_expiry + GZ_PW_HOST_GRACE_S)
        return GZ_PW_F_TEMPORARY_NODE_FAILURE;
    /* step 3: the add is exactly the quote (the host's own figures: each at
     * most PW_MSAT_MAX by gz_pw_quote_make and the terms) */
    if (q->amt_out_msat > PW_MSAT_MAX || q->route_fee_limit_msat > PW_MSAT_MAX || q->host_fee_msat > PW_MSAT_MAX)
        return GZ_PW_F_PERMANENT_NODE_FAILURE;
    if ((GZ_PAY_RULE(GZ_PAY_RULE_QUOTE_AMT) &&
         add->amount_msat != q->amt_out_msat + q->route_fee_limit_msat + q->host_fee_msat) ||
        memcmp(add->payment_hash, q->payment_hash, 32) != 0 || add->amt_to_forward_msat != q->amt_out_msat)
        return GZ_PW_F_PERMANENT_NODE_FAILURE;
    /* step 4: PM-10 step 4 (b), (c), h_out read as h_in − Δ_in(payer) */
    d_in = gz_pay_in_delta(c->n, c->A, c->B, c->M_host);
    if (GZ_PAY_RULE(GZ_PAY_RULE_STOP_PAYER) &&
        (tip >= c->host_stop_credit || (int64_t)add->cltv_expiry - d_in > (int64_t)c->host_force_by))
        return GZ_PAY_F_CHANNEL_DISABLED;
    /* step 5: h_in ≤ tip + CLTV_MAX; the node's tip within HN-7a's 2 blocks;
     * the node's limit counted from the later tip, at least c + 1 */
    if ((uint64_t)add->cltv_expiry > (uint64_t)tip + GZ_PAY_CLTV_MAX) return GZ_PAY_F_EXPIRY_TOO_FAR;
    if ((uint64_t)node_tip > (uint64_t)tip + GZ_PW_NODE_TIP_SKEW || (uint64_t)tip > (uint64_t)node_tip + GZ_PW_NODE_TIP_SKEW)
        return GZ_PW_F_TEMPORARY_NODE_FAILURE;
    base = GZ_PAY_RULE(GZ_PAY_RULE_NODE_TIP) && node_tip > tip ? node_tip : tip;
    k_out = GZ_PAY_RULE(GZ_PAY_RULE_PAY_DELTA) ? (int64_t)K_out : 0;
    limit = (int64_t)add->cltv_expiry - d_in - k_out - base;
    /* D-273-1 (tentative, coordinator): never more than the route room the
     * quote allowed, whatever h_in the member padded to */
    cap = (int64_t)q->cltv_budget - k_out + GZ_PAY_PAD;
    if (GZ_PAY_RULE(GZ_PAY_RULE_NODE_CAP) && limit > cap) limit = cap;
    if (limit < (int64_t)iss->inv_c + 1) return GZ_PAY_F_INCORRECT_CLTV_EXPIRY;
    /* step 6: the node never pays one hash twice */
    if (hash_busy) return GZ_PW_F_PERMANENT_NODE_FAILURE;
    *node_cltv_limit = (uint32_t)limit;
    return 0;
}

/* ---- the hold invoice's signature (PW-12 step 4, PW-V2; Slice 5 piece 3) ---- */

void gz_pw_invoice_digest(const uint8_t channel_id[32], const uint8_t payment_hash[32], uint64_t amt_ext_msat,
                          uint64_t fee_in_msat, uint16_t c_ext, const uint8_t ext_node_id[33], const char *inv,
                          uint8_t out[32])
{
    uint8_t s[32 + 32 + 8 + 8 + 2 + 33], *p = s;
    gz_sign_sha256_t h;
    memcpy(p, channel_id, 32);
    p += 32;
    memcpy(p, payment_hash, 32);
    p += 32;
    p = put_be(p, amt_ext_msat, 8);
    p = put_be(p, fee_in_msat, 8);
    p = put_be(p, c_ext, 2);
    memcpy(p, ext_node_id, 33);
    gz_sign_tagged_init(&h, "gazpacho/ext-invoice");
    gz_sign_sha256_write(&h, s, sizeof s);
    {
        size_t n = 0;   /* the core calls no libc string functions (core_isolation) */
        while (inv[n]) n++;
        gz_sign_sha256_write(&h, (const uint8_t *)inv, n);
    }
    gz_sign_sha256_done(&h, out);
}

int gz_pw_invoice_sig_ok(const secp256k1_context *ctx, const uint8_t host_id[33], const uint8_t channel_id[32],
                         const uint8_t payment_hash[32], uint64_t amt_ext_msat, uint64_t fee_in_msat, uint16_t c_ext,
                         const uint8_t ext_node_id[33], const char *inv, const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    uint8_t d[32];
    if (!ctx || !host_id || !inv || !sig) return 0;
    if (host_id[0] != 2 && host_id[0] != 3) return 0;   /* an even or odd key, as the quote's */
    if (!secp256k1_xonly_pubkey_parse(ctx, &pk, host_id + 1)) return 0;
    gz_pw_invoice_digest(channel_id, payment_hash, amt_ext_msat, fee_in_msat, c_ext, ext_node_id, inv, d);
    return secp256k1_schnorrsig_verify(ctx, sig, d, 32, &pk) ? 1 : 0;
}
