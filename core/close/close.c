/* The cooperative close: spec/close.md draft 3. See gazpacho/close.h.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/close.h"
#include "gazpacho/autospend.h"

#include "gazpacho/round_msg.h"

#include <string.h>

static const uint8_t P2A[4] = {0x51, 0x02, 0x4e, 0x73};

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)((unsigned)p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)(v >> 32)); wr32(p + 4, (uint32_t)v); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32; }
static void wl32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wl64(uint8_t *p, uint64_t v) { wl32(p, (uint32_t)v); wl32(p + 4, (uint32_t)(v >> 32)); }

static int p2tr(const uint8_t s[34]) { return s[0] == 0x51 && s[1] == 0x20; }

/* ---- section 3 ---- */

uint32_t gz_close_vsize(uint32_t k)
{
    /* 4 version, 1 input count, 41 input, the output count, 43 per P2TR output, 13 the anchor, 4 lock
     * time, then the witness (2 marker and flag, 1 item count, 1 length, 64): 17 vbytes */
    uint32_t count = k + 1u < 253u ? 1u : 3u;
    return 4u + 1u + 41u + count + 43u * k + 13u + 4u + 17u;
}

uint64_t gz_close_fee(uint64_t feerate, uint32_t vsize)
{
    return (feerate * vsize + 999u) / 1000u;
}

/* The sum of the members' amounts, or UINT64_MAX on overflow. */
static uint64_t members_sum(const uint64_t *a, uint32_t n)
{
    uint64_t s = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (a[i] > UINT64_MAX - 1u - s) return UINT64_MAX;
        s += a[i];
    }
    return s;
}

static size_t put_output(uint8_t *p, uint64_t amount, const uint8_t *script, size_t slen)
{
    wl64(p, amount);
    p[8] = (uint8_t)slen;
    memcpy(p + 9, script, slen);
    return 9 + slen;
}

gz_close_err_t gz_close_build(const gz_close_in_t *in, gz_close_tx_t *out)
{
    if (!in || !out || (in->n_members && !in->amounts) || in->n_members > GZ_CLOSE_MAX_MEMBERS) return GZ_CLOSE_E_ARG;
    memset(out, 0, sizeof *out);
    uint32_t paid = 0;
    for (uint32_t i = 0; i < in->n_members; i++) {
        if (!in->amounts[i]) continue;
        if (!in->payout_scripts) return GZ_CLOSE_E_ARG;
        if (in->amounts[i] < GZ_CLOSE_DUST_SAT) return GZ_CLOSE_E_DUST;   /* RULE-CLOSE:DUST_BUILD */
        paid++;
    }
    if (in->feerate > (uint64_t)1 << 40) return GZ_CLOSE_E_ARG;   /* keeps feerate x vsize far from overflow */
    uint64_t sum = members_sum(in->amounts, in->n_members);
    if (sum == UINT64_MAX || in->funding_amount < sum || in->funding_amount - sum < GZ_CLOSE_ANCHOR_SAT) return GZ_CLOSE_E_SUM;
    uint64_t left = in->funding_amount - sum - GZ_CLOSE_ANCHOR_SAT;   /* the host's share and the fee */
    uint64_t fee_with = gz_close_fee(in->feerate, gz_close_vsize(paid + 1u));
    int host = left >= fee_with && left - fee_with >= GZ_CLOSE_DUST_SAT;   /* RULE-CLOSE:HOST_SHARE_330 */
    uint32_t k = paid + (host ? 1u : 0u);
    uint32_t v = gz_close_vsize(k);
    if (v > GZ_CLOSE_MAX_VSIZE) return GZ_CLOSE_E_SIZE;   /* RULE-CLOSE:SIZE_BUILD */
    uint64_t fee = gz_close_fee(in->feerate, v);
    if (left < fee) return GZ_CLOSE_E_SUM;
    out->k = k;
    out->vsize = v;
    out->host_output = host;
    out->host_sat = host ? left - fee_with : 0;
    out->fee = host ? fee_with : left;

    uint8_t *p = out->tx;
    size_t n = 0;
    wl32(p + n, GZ_CLOSE_VERSION); n += 4;
    p[n++] = 1;                                        /* one input */
    memcpy(p + n, in->funding_txid, 32); n += 32;
    wl32(p + n, in->funding_vout); n += 4;
    p[n++] = 0;                                        /* empty scriptSig */
    wl32(p + n, GZ_CLOSE_SEQUENCE); n += 4;
    uint32_t outs = k + 1u;
    if (outs < 253u) p[n++] = (uint8_t)outs;
    else { p[n++] = 0xfd; p[n++] = (uint8_t)outs; p[n++] = (uint8_t)(outs >> 8); }
    for (uint32_t i = 0; i < in->n_members; i++)
        if (in->amounts[i]) n += put_output(p + n, in->amounts[i], in->payout_scripts[i], 34);
    if (host) n += put_output(p + n, out->host_sat, in->host_script, 34);
    n += put_output(p + n, GZ_CLOSE_ANCHOR_SAT, P2A, sizeof P2A);
    wl32(p + n, 0); n += 4;                            /* lock time 0 */
    out->len = n;
    gz_tx_txid(out->tx, n, out->txid);
    return GZ_CLOSE_OK;
}

/* ---- reading a close back (CCL-6, CCL-8 to CCL-11) ---- */

typedef struct { uint64_t amount; const uint8_t *script; size_t slen; } rd_out_t;

/* A legacy transaction with exactly one input: 1 and its parts, or 0. */
static int read_tx(const uint8_t *tx, size_t len, uint32_t *version, const uint8_t **outpoint, uint32_t *seq,
                   uint32_t *locktime, rd_out_t *outs, size_t max_outs, size_t *n_outs)
{
    size_t at = 0;
    if (!tx || len < 4 + 1 + 41 + 1 + 4) return 0;
    *version = le32(tx); at = 4;
    if (tx[at++] != 1) return 0;                      /* exactly one input, and no witness marker */
    *outpoint = tx + at; at += 36;
    if (tx[at++] != 0) return 0;                      /* empty scriptSig */
    *seq = le32(tx + at); at += 4;
    size_t no;
    if (at >= len) return 0;
    if (tx[at] < 253) no = tx[at++];
    else if (tx[at] == 0xfd && len - at >= 3) { no = (size_t)tx[at + 1] | (size_t)tx[at + 2] << 8; at += 3; if (no < 253) return 0; }
    else return 0;
    if (no == 0 || no > max_outs) return 0;
    for (size_t i = 0; i < no; i++) {
        if (len - at < 9) return 0;
        outs[i].amount = le64(tx + at);
        outs[i].slen = tx[at + 8];
        if (outs[i].slen >= 253 || len - at - 9 < outs[i].slen) return 0;
        outs[i].script = tx + at + 9;
        at += 9 + outs[i].slen;
    }
    if (len - at != 4) return 0;
    *locktime = le32(tx + at);
    *n_outs = no;
    return 1;
}

gz_cc_t gz_close_shape(const uint8_t *tx, size_t len, const gz_close_in_t *in, uint32_t me)
{
    rd_out_t o[GZ_CLOSE_MAX_MEMBERS + 2u];
    size_t no = 0;
    uint32_t version, seq, lock;
    const uint8_t *op;
    if (!in || in->n_members > GZ_CLOSE_MAX_MEMBERS || (in->n_members && !in->amounts)) return GZ_CCL_6;
    if (!read_tx(tx, len, &version, &op, &seq, &lock, o, GZ_CLOSE_MAX_MEMBERS + 2u, &no)) return GZ_CCL_6;
    if (version != GZ_CLOSE_VERSION || lock != 0 || seq != GZ_CLOSE_SEQUENCE) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_HEADER */
    if (!same(op, in->funding_txid, 32) || le32(op + 32) != in->funding_vout) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_OUTPOINT */
    /* the anchor, last, exactly 240 */
    if (o[no - 1].slen != 4 || !same(o[no - 1].script, P2A, 4) || o[no - 1].amount != GZ_CLOSE_ANCHOR_SAT) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_ANCHOR */
    /* the member outputs, in participant order, then at most one host output */
    size_t at = 0;
    uint64_t total = 0;
    for (uint32_t i = 0; i < in->n_members; i++) {
        if (!in->amounts[i]) continue;
        if (at >= no - 1 || !in->payout_scripts) return GZ_CCL_6;
        if (o[at].slen != 34 || !same(o[at].script, in->payout_scripts[i], 34)) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_ORDER */
        if (o[at].amount != in->amounts[i]) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_AMOUNT */
        at++;
    }
    int host = 0;
    if (at < no - 1) {
        if (o[at].slen != 34 || !same(o[at].script, in->host_script, 34)) return GZ_CCL_6;   /* RULE-CLOSE:CCL6_HOST */
        host = 1;
        at++;
    }
    if (at != no - 1) return GZ_CCL_6;                  /* nothing else, the anchor last */   /* RULE-CLOSE:CCL6_NOTHING_ELSE */
    /* CCL-8: its own output */
    if (me) {
        if (me > in->n_members) return GZ_CCL_8;
        const uint64_t b = in->amounts[me - 1];
        size_t pays = 0;
        for (size_t i = 0; i + 1 < no && in->payout_scripts; i++)
            if (o[i].slen == 34 && same(o[i].script, in->payout_scripts[me - 1], 34)) {
                pays++;
                if (o[i].amount != b) return GZ_CCL_8;   /* RULE-CLOSE:CCL8_AMOUNT */
            }
        if (b ? pays != 1 : pays != 0) return GZ_CCL_8;   /* RULE-CLOSE:CCL8_COUNT */
        if (in->payout_scripts && same(in->host_script, in->payout_scripts[me - 1], 34)) return GZ_CCL_8;   /* RULE-CLOSE:CCL8_HOST_OWN */
    }
    /* CCL-9: every non-anchor output P2TR and at least 330; member scripts pairwise distinct; the host's none */
    if (!p2tr(in->host_script)) return GZ_CCL_9;
    for (size_t i = 0; i + 1 < no; i++) {
        if (o[i].slen != 34 || !p2tr(o[i].script) || o[i].amount < GZ_CLOSE_DUST_SAT) return GZ_CCL_9;   /* RULE-CLOSE:DUST_SHAPE */
        total += o[i].amount;
    }
    if (in->payout_scripts)
        for (uint32_t i = 0; i < in->n_members; i++) {
            if (!in->amounts[i]) continue;
            if (same(in->payout_scripts[i], in->host_script, 34)) return GZ_CCL_9;   /* RULE-CLOSE:CCL9_HOST_MEMBER */
            for (uint32_t j = i + 1; j < in->n_members; j++)
                if (in->amounts[j] && same(in->payout_scripts[i], in->payout_scripts[j], 34)) return GZ_CCL_9;   /* RULE-CLOSE:CCL9_PAIRWISE */
        }
    /* CCL-11, then CCL-10 */
    uint32_t k = (uint32_t)(no - 1);
    uint32_t v = gz_close_vsize(k);
    if (v > GZ_CLOSE_MAX_VSIZE) return GZ_CCL_11;   /* RULE-CLOSE:SIZE_SHAPE */
    total += GZ_CLOSE_ANCHOR_SAT;
    if (total > in->funding_amount) return GZ_CCL_10;   /* RULE-CLOSE:SHAPE_SUM */
    uint64_t fee = in->funding_amount - total;
    uint64_t rule = gz_close_fee(in->feerate, v);
    if (host) {
        if (fee != rule) return GZ_CCL_10;   /* RULE-CLOSE:SHAPE_FEE */
    } else {
        /* omitted: the whole remainder is fee, and the share with a host output would have been below 330 */
        uint64_t rule_with = gz_close_fee(in->feerate, gz_close_vsize(k + 1u));
        if (fee < rule) return GZ_CCL_10;   /* RULE-CLOSE:SHAPE_FEE_OMITTED */
        if (fee >= rule_with && fee - rule_with >= GZ_CLOSE_DUST_SAT) return GZ_CCL_10;   /* RULE-CLOSE:SHAPE_OMIT_330 */
    }
    return GZ_CCL_NONE;
}

/* ---- the messages ---- */

void gz_close_outpoint(const uint8_t txid[32], uint32_t vout, uint8_t out[36])
{
    memcpy(out, txid, 32);
    wr32(out + 32, vout);
}

size_t gz_close_check_encode(const gz_close_check_t *m, uint8_t *out, size_t cap)
{
    gz_rmsg_wr_t w;
    uint8_t b[4];
    if (!m || !out) return 0;
    gz_rmsg_wr_init(&w, out, cap);
    gz_rmsg_put(&w, 2, m->funding, 36);
    gz_rmsg_put(&w, 4, m->check_id, 32);
    wr32(b, m->answer_due_ms); gz_rmsg_put(&w, 6, b, 4);
    wr32(b, m->pause_ms); gz_rmsg_put(&w, 8, b, 4);
    return gz_rmsg_wr_ok(&w) ? w.n : 0;
}

size_t gz_close_answer_encode(const gz_close_answer_t *m, uint8_t *out, size_t cap)
{
    gz_rmsg_wr_t w;
    uint8_t b[8];
    if (!m || !out || m->ready > 1 || (m->ready && m->reason) || (!m->ready && !m->reason)) return 0;
    gz_rmsg_wr_init(&w, out, cap);
    gz_rmsg_put(&w, 2, m->check_id, 32);
    gz_rmsg_put(&w, 4, &m->ready, 1);
    if (!m->ready) { wr16(b, m->reason); gz_rmsg_put(&w, 6, b, 2); }
    if (m->ready) { wr64(b, m->balance_sat); gz_rmsg_put(&w, 8, b, 8); }
    gz_rmsg_put(&w, 10, m->funding, 36);
    return gz_rmsg_wr_ok(&w) ? w.n : 0;
}

size_t gz_close_cancel_encode(const gz_close_cancel_t *m, uint8_t *out, size_t cap)
{
    gz_rmsg_wr_t w;
    uint8_t b[2];
    if (!m || !out || !m->reason) return 0;
    gz_rmsg_wr_init(&w, out, cap);
    gz_rmsg_put(&w, 2, m->check_id, 32);
    wr16(b, m->reason); gz_rmsg_put(&w, 4, b, 2);
    return gz_rmsg_wr_ok(&w) ? w.n : 0;
}

int gz_close_check_decode(const uint8_t *records, size_t len, gz_close_check_t *m, const uint8_t **sig, size_t *signed_len)
{
    static const gz_rmsg_field_t f[] = {
        {2, 1, GZ_RMSG_FIX, 36, 0, 0}, {4, 1, GZ_RMSG_FIX, 32, 0, 0}, {6, 1, GZ_RMSG_FIX, 4, 0, 0},
        {8, 1, GZ_RMSG_FIX, 4, 0, 0}, {240, 1, GZ_RMSG_FIX, 64, 0, 0}};
    gz_rmsg_got_t g[5];
    size_t sl;
    if (!m || !sig || !signed_len) return 0;
    memset(m, 0, sizeof *m);
    if (gz_rmsg_fields(records, len, f, 5, g, &sl) != GZ_RMSG_OK) return 0;
    memcpy(m->funding, g[0].v, 36);
    memcpy(m->check_id, g[1].v, 32);
    m->answer_due_ms = be32(g[2].v);
    m->pause_ms = be32(g[3].v);
    *sig = g[4].v; *signed_len = sl;
    return 1;
}

int gz_close_answer_decode(const uint8_t *records, size_t len, gz_close_answer_t *m, const uint8_t **sig, size_t *signed_len)
{
    static const gz_rmsg_field_t f[] = {
        {2, 1, GZ_RMSG_FIX, 32, 0, 0}, {4, 1, GZ_RMSG_FIX, 1, 0, 0}, {6, 0, GZ_RMSG_FIX, 2, 0, 0},
        {8, 0, GZ_RMSG_FIX, 8, 0, 0}, {10, 1, GZ_RMSG_FIX, 36, 0, 0}, {240, 1, GZ_RMSG_FIX, 64, 0, 0}};
    gz_rmsg_got_t g[6];
    size_t sl;
    if (!m || !sig || !signed_len) return 0;
    memset(m, 0, sizeof *m);
    if (gz_rmsg_fields(records, len, f, 6, g, &sl) != GZ_RMSG_OK) return 0;
    uint8_t ready = g[1].v[0];
    /* ready: a balance and no reason; not ready: a reason above 0 and no balance */
    if (ready > 1 || (ready && (!g[3].present || g[2].present)) || (!ready && (!g[2].present || g[3].present))) return 0;
    memcpy(m->check_id, g[0].v, 32);
    m->ready = ready;
    m->reason = g[2].present ? be16(g[2].v) : 0;
    if (!ready && !m->reason) return 0;
    m->balance_sat = g[3].present ? be64(g[3].v) : 0;
    memcpy(m->funding, g[4].v, 36);
    *sig = g[5].v; *signed_len = sl;
    return 1;
}

int gz_close_cancel_decode(const uint8_t *records, size_t len, gz_close_cancel_t *m, const uint8_t **sig, size_t *signed_len)
{
    static const gz_rmsg_field_t f[] = {{2, 1, GZ_RMSG_FIX, 32, 0, 0}, {4, 1, GZ_RMSG_FIX, 2, 0, 0}, {240, 1, GZ_RMSG_FIX, 64, 0, 0}};
    gz_rmsg_got_t g[3];
    size_t sl;
    if (!m || !sig || !signed_len) return 0;
    memset(m, 0, sizeof *m);
    if (gz_rmsg_fields(records, len, f, 3, g, &sl) != GZ_RMSG_OK) return 0;
    memcpy(m->check_id, g[0].v, 32);
    m->reason = be16(g[1].v);
    if (!m->reason) return 0;
    *sig = g[2].v; *signed_len = sl;
    return 1;
}

/* ---- records 90 to 96 ---- */

uint64_t gz_close_amount(const gz_close_profile_t *cp, size_t i)
{
    return cp && cp->amounts && i < cp->n_amounts ? be64(cp->amounts + 8 * i) : 0;
}

long gz_close_answers_count(const gz_close_profile_t *cp)
{
    size_t at = 0;
    long n = 0;
    if (!cp || (!cp->answers && cp->answers_len)) return -1;
    while (at < cp->answers_len) {
        if (cp->answers_len - at < 2) return -1;
        size_t l = be16(cp->answers + at);
        if (cp->answers_len - at - 2 < l) return -1;
        at += 2 + l;
        n++;
    }
    return n;
}

int gz_close_answer_at(const gz_close_profile_t *cp, size_t i, const uint8_t **rec, size_t *len)
{
    size_t at = 0, n = 0;
    if (!cp || !rec || !len || gz_close_answers_count(cp) < 0) return 0;
    while (at < cp->answers_len) {
        size_t l = be16(cp->answers + at);
        if (n == i) { *rec = cp->answers + at + 2; *len = l; return 1; }
        at += 2 + l;
        n++;
    }
    return 0;
}

size_t gz_close_answers_put(const uint8_t *const *answers, const size_t *lens, size_t n, uint8_t *out, size_t cap)
{
    size_t at = 0;
    if (!out || (n && (!answers || !lens))) return 0;
    for (size_t i = 0; i < n; i++) {
        if (lens[i] > 0xffffu || cap - at < 2 + lens[i] || cap < at) return 0;
        wr16(out + at, (uint16_t)lens[i]);
        memcpy(out + at + 2, answers[i], lens[i]);
        at += 2 + lens[i];
    }
    return at;
}

/* ---- the checks ---- */

/* CCL-14 for one answer: ready, this funding, this check, signed by `key`; its balance in *bal. */
static int answer_ok(const gz_close_member_t *m, const gz_close_proposal_t *q, const uint8_t *rec, size_t len,
                     const uint8_t key[33], uint64_t *bal)
{
    gz_close_answer_t a;
    const uint8_t *sig;
    size_t sl;
    uint8_t d[32], fund[36];
    if (!gz_close_answer_decode(rec, len, &a, &sig, &sl) || !a.ready) return 0;   /* RULE-CLOSE:CCL14_READY */
    gz_close_outpoint(m->funding_txid, m->funding_vout, fund);
    if (!same(a.funding, fund, 36) || !same(a.check_id, q->check_id, 32)) return 0;   /* RULE-CLOSE:CCL14_ANSWER */
    gz_rmsg_hash(GZ_KIND_CLOSE_ANSWER, m->scope, rec, sl, d);
    if (!m->verify || m->verify(m->verify_ctx, key, d, sig) != 1) return 0;   /* RULE-CLOSE:CCL14_SIG */
    *bal = a.balance_sat;
    return 1;
}

int gz_close_attested(const gz_close_member_t *m, const gz_close_proposal_t *q, uint32_t me)
{
    if (!m || !q || !q->check_id || !m->scope || !m->participants || m->n_participants < 2) return 0;
    size_t n_members = m->n_participants - 1;
    if (q->cp.n_amounts != n_members) return 0;   /* RULE-CLOSE:CCL14_N */
    if (gz_close_answers_count(&q->cp) != (long)n_members) return 0;      /* one per member, none missing, none more */   /* RULE-CLOSE:CCL14_COUNT */
    for (size_t j = 0; j < n_members; j++) {
        const uint8_t *rec;
        size_t len;
        uint64_t bal;
        if (!gz_close_answer_at(&q->cp, j, &rec, &len)) return 0;
        if (!answer_ok(m, q, rec, len, m->participants[j + 1].contribution_key, &bal)) return 0;
        if (gz_close_amount(&q->cp, j) != bal) return 0;                   /* RULE-CLOSE:CCL14_EQUAL */
        if (m->interim && bal != 0) return 0;   /* RULE-CLOSE:CCL14_INTERIM */
        if (me && j + 1 == me && bal != m->b) return 0;                    /* its own answer states its b */   /* RULE-CLOSE:CCL14_OWN_B */
    }
    return 1;
}

/* The close's inputs from the held factory and the proposal. */
static void close_in(const gz_close_member_t *m, const gz_close_proposal_t *q, uint64_t *amounts, gz_close_in_t *in)
{
    memset(in, 0, sizeof *in);
    memcpy(in->funding_txid, m->funding_txid, 32);
    in->funding_vout = m->funding_vout;
    in->funding_amount = m->funding_amount;
    in->n_members = (uint32_t)(m->n_participants - 1);
    for (uint32_t i = 0; i < in->n_members; i++) amounts[i] = gz_close_amount(&q->cp, i);
    in->amounts = amounts;
    in->payout_scripts = m->payout_scripts;
    memcpy(in->host_script, q->cp.host_script, 34);
    in->feerate = q->cp.feerate;
}

static int cc1(const gz_close_member_t *m) { return m->live && m->epoch_current && m->profile_ok; }   /* RULE-CLOSE:CCL1 */

/* CCL-3's time and chain part. */
static int cc3_chain(const gz_close_member_t *m)
{
    return m->have_tip && m->tip < m->end_height && m->funding_buried_unspent && !m->foreign_spend_seen && !m->tree_tx_seen;   /* RULE-CLOSE:CCL3_CHAIN */
}
/* CCL-3's approval part: from E_life on, none is needed; before, the person's approval, not declined. */
static int cc3_approval(const gz_close_member_t *m)
{
    if (m->declined) return 0;   /* RULE-CLOSE:CCL3_DECLINED */
    return m->tip >= m->e_life || m->approved;   /* RULE-CLOSE:CCL3_APPROVAL */
}

uint16_t gz_close_ready(const gz_close_member_t *m)
{
    if (!m) return GZ_CLOSE_A_RESTORED;
    if (!m->epoch_current) return GZ_CLOSE_A_RESTORED;                         /* C12: no current-epoch key */   /* RULE-CLOSE:READY_RESTORED */
    if (m->gate_failed_with_balance) return GZ_CLOSE_A_GATE_FAILED;           /* B-L1: it leaves alone */   /* RULE-CLOSE:READY_GATE_FAILED */
    if (m->recorded_balance != 0) return GZ_CLOSE_A_BALANCE_HELD;             /* the gate before balances */   /* RULE-CLOSE:READY_BALANCE_HELD */
    if (!m->live || !m->profile_ok) return GZ_CLOSE_A_CHAIN;
    if (!m->have_tip || m->tip >= m->end_height) return GZ_CLOSE_A_LATE;   /* RULE-CLOSE:READY_LATE */
    if (!m->funding_buried_unspent || m->foreign_spend_seen || m->tree_tx_seen) return GZ_CLOSE_A_CHAIN;
    if (!m->channel_quiet) return GZ_CLOSE_A_INFLIGHT;   /* RULE-CLOSE:READY_INFLIGHT */
    if (m->other_round) return GZ_CLOSE_A_BUSY;   /* RULE-CLOSE:READY_BUSY */
    if (!cc3_approval(m)) return GZ_CLOSE_A_NOT_APPROVED;
    if (!m->gate_open) return GZ_CLOSE_A_LOCKED;   /* RULE-CLOSE:READY_LOCKED */
    return 0;
}

uint16_t gz_close_member_check(const gz_close_member_t *m, const gz_close_proposal_t *q, gz_close_tx_t *built, gz_cc_t *cc)
{
    uint64_t amounts[GZ_CLOSE_MAX_MEMBERS];
    gz_close_in_t in;
    gz_cc_t dummy;
    if (!cc) cc = &dummy;
#define FAIL(c, r) do { *cc = (c); return (r); } while (0)
    /* spec/safety-rule.md 3b and 3b.1 (reviews a M1, b M-1): the close the member signs here is held by the host,
     * which can broadcast it without the member (AX-21); the member signs it only while the register admits that
     * family, before anything is checked or built */
    GZ_AX_LABEL(HELD_CLOSE);
    if (gz_ax_admit(GZ_AX_HELD_CLOSE) != GZ_AX_OK) FAIL(GZ_CCL_AX, GZ_CLOSE_R_INVALID);
    if (!m || !q || !q->p || !built || !q->check_id) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);
    /* The fail-closed gate before balances (audit of #382, M-3; [MILESTONE-ONLY] MT-26, see recorded_balance):
     * a member whose node records any balance signs no close while b and the quiet state are constants; before
     * any other content check, so that no reading of the proposal can make it pass */
    if (m->recorded_balance != 0) FAIL(GZ_CCL_BALANCE, GZ_CLOSE_R_SHAPE);                                /* RULE-CLOSE:CCL_BALANCE_HELD */
    const gz_tree_proposal_t *p = q->p;
    size_t n_members = m->n_participants ? m->n_participants - 1 : 0;
    /* CCL-1 */
    if (!cc1(m)) FAIL(GZ_CCL_1, GZ_CLOSE_R_INVALID);
    /* CCL-2: purpose 4; participants, funding outpoint, amount and script exactly the held tree's */
    if (p->purpose != GZ_CLOSE_PURPOSE || !m->participants || m->n_participants < 2 ||   /* RULE-CLOSE:CCL2_PURPOSE */
        m->n_participants - 1 > GZ_CLOSE_MAX_MEMBERS || p->n_participants != m->n_participants || !p->participants)
        FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);
    for (size_t i = 0; i < m->n_participants; i++)
        if (!same(&p->participants[i], &m->participants[i], sizeof m->participants[i])) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);   /* RULE-CLOSE:CCL2_PARTS */
    if (!same(p->funding_txid, m->funding_txid, 32) || p->funding_vout != m->funding_vout ||   /* RULE-CLOSE:CCL2_OUTPOINT */
        p->funding_amount != m->funding_amount || p->funding_script_len != 34 || !same(p->funding_script, m->funding_script, 34))   /* RULE-CLOSE:CCL2_AMOUNT_SCRIPT */
        FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);
    /* records 8 and 10: the factory's frozen terms, unchanged since creation (6.3; revclose1 L2) */
    if (p->terms_version != m->terms_version || !same(p->terms_digest, m->terms_digest, 32)) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);   /* RULE-CLOSE:CCL2_TERMS */
    if (p->n_tiers != 1 || p->tier_sizes[0] != 1 || p->funding_tx || p->funding_tx_len) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);   /* RULE-CLOSE:CCL2_TIERS */
    if (q->cp.n_amounts != n_members || !q->cp.host_script) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);   /* RULE-CLOSE:CCL2_AMOUNTS */
    if (m->me < 1 || m->me > n_members) FAIL(GZ_CCL_2, GZ_CLOSE_R_INVALID);
    /* CCL-3 */
    if (!cc3_chain(m)) FAIL(GZ_CCL_3, GZ_CLOSE_R_LATE);
    if (!cc3_approval(m)) FAIL(GZ_CCL_3, GZ_CLOSE_R_APPROVAL);
    /* CCL-4: answered ready to this check in this incarnation, still paused under it; the channel quiet */
    if (!m->answered_check || !same(m->answered_check, q->check_id, 32)) FAIL(GZ_CCL_4, GZ_CLOSE_R_QUIET);   /* RULE-CLOSE:CCL4_INCARNATION */
    if (!m->channel_quiet) FAIL(GZ_CCL_4, GZ_CLOSE_R_QUIET);   /* RULE-CLOSE:CCL4_QUIET */
    /* CCL-7: its own amount is exactly b */
    if (m->gate_failed_with_balance) FAIL(GZ_CCL_7, GZ_CLOSE_R_SHAPE);   /* RULE-CLOSE:CCL7_GATE_FAILED */
    if (gz_close_amount(&q->cp, m->me - 1) != m->b) FAIL(GZ_CCL_7, GZ_CLOSE_R_SHAPE);                    /* RULE-CLOSE:CCL7_EXACT */
    /* CCL-9's INTERIM rule: every member amount 0 */
    if (m->interim)
        for (size_t i = 0; i < n_members; i++)
            if (gz_close_amount(&q->cp, i)) FAIL(GZ_CCL_9, GZ_CLOSE_R_SHAPE);                             /* RULE-CLOSE:CCL9_INTERIM */
    /* CCL-14 */
    if (!gz_close_attested(m, q, m->me)) FAIL(GZ_CCL_14, GZ_CLOSE_R_ATTEST);                             /* RULE-CLOSE:CCL14 */
    /* CCL-5: the rebuild (the engine compares the round identifier), then CCL-6 and CCL-8 to CCL-11 */
    close_in(m, q, amounts, &in);
    if (!m->interim && !m->payout_scripts) FAIL(GZ_CCL_5, GZ_CLOSE_R_SHAPE);
    if (!p2tr(in.host_script)) FAIL(GZ_CCL_9, GZ_CLOSE_R_SHAPE);
    if (in.feerate < m->exit_feerate || in.feerate < GZ_CLOSE_MIN_FEERATE || in.feerate < m->min_tree_feerate ||   /* RULE-CLOSE:CCL10_RATE_MIN */
        in.feerate > m->max_feerate)   /* RULE-CLOSE:CCL10_RATE_MAX */
        FAIL(GZ_CCL_10, GZ_CLOSE_R_SHAPE);                                                                 /* RULE-CLOSE:CCL10_RATE */
    switch (gz_close_build(&in, built)) {
    case GZ_CLOSE_OK: break;
    case GZ_CLOSE_E_DUST: FAIL(GZ_CCL_9, GZ_CLOSE_R_SHAPE);
    case GZ_CLOSE_E_SIZE: FAIL(GZ_CCL_11, GZ_CLOSE_R_SHAPE);
    case GZ_CLOSE_E_SUM: FAIL(GZ_CCL_10, GZ_CLOSE_R_SHAPE);
    default: FAIL(GZ_CCL_5, GZ_CLOSE_R_SHAPE);
    }
    gz_cc_t s = gz_close_shape(built->tx, built->len, &in, m->me);
    if (s != GZ_CCL_NONE) FAIL(s, GZ_CLOSE_R_SHAPE);
    /* CCL-12: no other round; every unresolved earlier attempt paid it the same */
    if (m->other_round) FAIL(GZ_CCL_12, GZ_CLOSE_R_BUSY);   /* RULE-CLOSE:CCL12_OTHER */
    for (size_t i = 0; i < m->n_prior; i++) {
        const gz_close_prior_t *o = &m->prior[i];
        uint64_t b = in.amounts[m->me - 1];
        if (o->amount != b) FAIL(GZ_CCL_12, GZ_CLOSE_R_BUSY);                                              /* RULE-CLOSE:CCL12_SAME */
        if (b && (!m->payout_scripts || !same(o->script, m->payout_scripts[m->me - 1], 34))) FAIL(GZ_CCL_12, GZ_CLOSE_R_BUSY);   /* RULE-CLOSE:CCL12_SCRIPT */
    }
    /* CCL-13 */
    if (!m->gate_open) FAIL(GZ_CCL_13, GZ_CLOSE_R_APPROVAL);   /* RULE-CLOSE:CCL13 */
#undef FAIL
    *cc = GZ_CCL_NONE;
    return 0;
}

gz_cc_t gz_close_host_check(const gz_close_member_t *f, const gz_close_proposal_t *q, const uint64_t *plan, uint32_t *member)
{
    uint32_t dummy;
    if (!member) member = &dummy;
    *member = 0;
    if (!f || !q || !plan || f->n_participants < 2 || q->cp.n_amounts != f->n_participants - 1) return GZ_CCL_14;
    for (size_t j = 0; j < q->cp.n_amounts; j++)
        if (gz_close_amount(&q->cp, j) != plan[j]) { *member = (uint32_t)j + 1; return GZ_CCL_14; }   /* RULE-CLOSE:HOSTCHECK_PLAN */
    if (!gz_close_attested(f, q, 0)) {   /* RULE-CLOSE:HOSTCHECK_ATTESTED */
        /* name the first member whose answer fails */
        for (size_t j = 0; j < q->cp.n_amounts; j++) {
            const uint8_t *rec;
            size_t len;
            uint64_t bal;
            if (!gz_close_answer_at(&q->cp, j, &rec, &len) ||
                !answer_ok(f, q, rec, len, f->participants[j + 1].contribution_key, &bal) || bal != plan[j]) {
                *member = (uint32_t)j + 1;
                break;
            }
        }
        if (!*member) *member = 1;
        return GZ_CCL_14;
    }
    return GZ_CCL_NONE;
}
