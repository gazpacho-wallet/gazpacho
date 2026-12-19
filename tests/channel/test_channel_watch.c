/* The member's watch on its channel's outputs (gazpacho/channel_watch.h;
 * docs/SLICE-2-PLAN.md SL2-E1b) in the two-party simulator (sim_channel.h).
 * Built on tentative owner decisions (2026-12-07).
 *
 * The penalty file is what the member's S3 batches saved (the simulator's
 * journal); the chain is a report "outpoint spent by txid". Each case
 * asserts what is broadcast: which penalties, the outpoint each spends, the
 * amounts, and that each pays the member's payout script.
 *
 * Built again as test_channel_watch_off25 and _off26 with a rule off
 * (gazpacho/channel_rules.h: 25 WATCH_BREACH, 26 WATCH_SECOND), where it runs
 * that rule's scenario only and asserts the loss: the revoked commitment's
 * outputs left to the host.
 *
 * The simulator opens the gate (a design-2 factory that passed it) to run
 * payments; nothing in the program opens it. Case W-0 runs at zero member
 * balance, as the program does today. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/channel_watch.h"
#include "gazpacho/feecap.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_chw_file_t F;

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x77;
    gz_ch_sha256(pre, 32, h);
}

#if GZ_CH_RULE_OFF == 0
/* A signed penalty's one input and one output, read from its bytes:
 * version 3, segwit marker, one input, one output, a witness. */
typedef struct {
    uint8_t prev_txid[32];
    uint32_t prev_vout;
    uint64_t value;
    uint8_t script[34];
    int ok;
} parsed_t;

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static parsed_t parse(const gz_chw_pen_t *p)
{
    parsed_t r;
    const uint8_t *b = gz_chw_raw(&F, (uint32_t)(p - F.pen));
    size_t at = 0;
    int i;
    memset(&r, 0, sizeof r);
    if (p->len < 4 + 2 + 1 + 41 + 1 + 8 + 1 + 34 || le32(b) != 3 || b[4] != 0 || b[5] != 1 || b[6] != 1) return r;
    at = 7;
    memcpy(r.prev_txid, b + at, 32);
    r.prev_vout = le32(b + at + 32);
    at += 36;
    if (b[at] != 0) return r;   /* empty scriptSig */
    at += 1 + 4;                /* and nSequence */
    if (b[at] != 1) return r;
    at++;
    r.value = 0;
    for (i = 7; i >= 0; i--) r.value = r.value << 8 | b[at + (size_t)i];
    at += 8;
    if (b[at] != 34) return r;
    memcpy(r.script, b + at + 1, 34);
    r.ok = 1;
    return r;
}

/* A broadcast from `o` checked against the file: it is the file's signed
 * penalty, it spends (txid, vout) and pays its value less its fee to the
 * member's payout script. Returns its index in F.pen, or -1. */
static int check_broadcast(const gz_chw_out_t *o, uint32_t i)
{
    const gz_chw_pen_t *p;
    parsed_t r;
    if (o->act[i].kind != GZ_CHW_ACT_BROADCAST || o->act[i].pen >= F.n_pen) return -1;
    p = &F.pen[o->act[i].pen];
    r = parse(p);
    CHECK(r.ok);
    CHECK(memcmp(r.prev_txid, p->prev_txid, 32) == 0 && r.prev_vout == p->prev_vout);
    CHECK(r.value == p->out_value && p->out_value + p->fee == p->in_value && p->out_value > 0);
    CHECK(memcmp(r.script, S.w.payout, 34) == 0);   /* who can spend it: the member alone */
    /* B0-10 (revfcb L-4): the fee cap never stops this penalty. At or under the cap it is within it; over
     * it (the cap at 1 sat) it is sent all the same, its fee below the output it takes back (FC-2); only a
     * "penalty" paying the member nothing would be asked. */
    CHECK(p->fee > 1u && gz_fc_judge_penalty(p->fee, p->in_value, p->fee) == GZ_FC_WITHIN);
    CHECK(gz_fc_judge_penalty(p->fee, p->in_value, 1u) == GZ_FC_RESCUE);
    CHECK(gz_fc_judge_penalty(p->fee, p->in_value, p->fee - 1u) == GZ_FC_RESCUE);
    CHECK(gz_fc_judge_penalty(p->in_value, p->in_value, 1u) == GZ_FC_ASK);
    return (int)o->act[i].pen;
}

#endif

static void load_file(void)
{
    uint32_t i;
    gz_chw_init(&F, S.w.funding_txid, 0);
    for (i = 0; i < S.member.n_pf; i++)
        CHECK(gz_chw_add(&F, S.member.pf[i].n, S.member.pf[i].pen, S.member.pf[i].count) == GZ_CHW_OK);
    CHECK(F.n_entries == S.member.n_pf);
}

static const sim_pf_t *pf_of(uint64_t n)
{
    uint32_t i;
    for (i = 0; i < S.member.n_pf; i++)
        if (S.member.pf[i].n == n) return &S.member.pf[i];
    return NULL;
}

/* The member holds 400,000; then two payments pending in the host's
 * commitment n (one each way); then n revoked. Returns n. */
static uint64_t two_payments_revoked(void)
{
    uint8_t pre[32], hs[32], pre2[32], hs2[32];
    uint64_t n;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 1);
    CHECK(sim_call_add(&S, &S.host, 400000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    hash_of(pre, hs, 2);
    hash_of(pre2, hs2, 3);
    CHECK(sim_call_add(&S, &S.host, 60000, hs, 720) == GZ_CHE_OK);
    CHECK(sim_call_add(&S, &S.member, 45000, hs2, 730) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    n = S.host.e->p.own_n;
    CHECK(S.host.e->p.own_state.n_htlcs == 2);
    CHECK(sim_call_fulfill(&S, &S.member, 1, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.other_revoked >= n);
    return n;
}

#if GZ_CH_RULE_OFF == 0
/* W-0: at zero member balance (the gate closed, as in the program), an
 * update_fee revokes the host's commitment 0: its spend is answered with the
 * one penalty on its to_local, the whole channel less the penalty's fee. */
static void w0_zero_balance(void)
{
    static gz_ch_commit_t c0;
    const sim_pf_t *pf;
    gz_chw_out_t o;
    CHECK(sim_init(&S, ctx, 0, 0));
    CHECK(sim_open(&S));
    CHECK(sim_call_fee(&S, &S.host, 150) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.other_revoked == 0 && S.member.n_pf == 1);
    pf = pf_of(0);
    CHECK(pf != NULL && pf->count == 4);   /* 10.3a: the whole channel's to_local keeps all four rungs */
    if (!pf) return;
    load_file();
    CHECK(gz_ch_build_commitment(ctx, &pf->state, GZ_CH_SIDE_HOST, &c0) == GZ_CH_OK);
    CHECK(memcmp(c0.txid, pf->txid, 32) == 0 && c0.member_main == 0);
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, pf->txid, &o);
    CHECK(o.what == GZ_CHW_BREACH && o.n == 0 && o.n_act == 4);
    for (uint32_t i = 0; i < 4; i++) CHECK(check_broadcast(&o, i) == (int)i);   /* every rung, lowest first */
    CHECK(F.pen[0].target == 0 && F.pen[0].prev_vout < c0.tx.n_out && F.pen[0].in_value == c0.host_main);
    /* the host's latest commitment (1, not revoked) closes the channel: no penalty */
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, S.member.e->p.other_txid, &o);
    CHECK(o.what == GZ_CHW_UNKNOWN && o.n_act == 0);
    sim_free(&S);
}

/* W-1: a revoked host commitment with two payments, then its HTLC
 * transactions, then the host's latest commitment, then strangers. */
static void w1_breach_and_second_stage(void)
{
    const sim_pf_t *pf;
    gz_chw_out_t o, o2;
    uint64_t n, total = 0, swept_t0 = 0;
    uint32_t i, k, b = 0, w = 0;
    uint8_t stranger[32];
    static gz_ch_commit_t cn;
    n = two_payments_revoked();
    pf = pf_of(n);
    /* 10.3a: to_local 4 rungs; each payment (60,000 and 45,000 sat) 1 + 4 */
    CHECK(pf != NULL && pf->count == 14);
    if (!pf) {
        sim_free(&S);
        return;
    }
    load_file();
    CHECK(gz_ch_build_commitment(ctx, &pf->state, GZ_CH_SIDE_HOST, &cn) == GZ_CH_OK);
    CHECK(memcmp(cn.txid, pf->txid, 32) == 0);

    /* the funding output spent by revoked n: to_local and both payment
     * outputs swept, each payment output watched */
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, pf->txid, &o);
    CHECK(o.what == GZ_CHW_BREACH && o.n == n && o.n_act == 8);
    for (i = 0; i < o.n_act; i++) {
        if (o.act[i].kind == GZ_CHW_ACT_BROADCAST) {
            int at = check_broadcast(&o, i);
            CHECK(at >= 0);
            if (at < 0) continue;
            b++;
            CHECK(F.pen[at].target != 2 && memcmp(F.pen[at].prev_txid, cn.txid, 32) == 0);
            /* each output once: the value its ladder's rungs all spend */
            if (at == 0 || F.pen[at - 1].target != F.pen[at].target || F.pen[at - 1].htlc != F.pen[at].htlc)
                total += F.pen[at].in_value;
            if (F.pen[at].target == 0) swept_t0 = F.pen[at].in_value;
        } else if (o.act[i].kind == GZ_CHW_ACT_WATCH) {
            w++;
            CHECK(memcmp(o.act[i].txid, cn.txid, 32) == 0 && o.act[i].vout < cn.tx.n_out &&
                  cn.kind[o.act[i].vout] == GZ_CH_OUT_HTLC);
        }
    }
    CHECK(b == 4 + 2 && w == 2);
    /* what the host's commitment n holds on to_local and the payments */
    CHECK(swept_t0 == cn.host_main);
    {
        uint64_t want = cn.host_main;
        for (i = 0; i < cn.tx.n_out; i++)
            if (cn.kind[i] == GZ_CH_OUT_HTLC) want += cn.tx.out[i].value;
        CHECK(total == want);
    }

    /* the host's HTLC transaction wins the race on each payment output:
     * that output's second-stage penalty, and only it */
    for (i = 0; i < o.n_act; i++) {
        const gz_chw_pen_t *t1 = NULL, *t2 = NULL;
        if (o.act[i].kind != GZ_CHW_ACT_WATCH) continue;
        for (k = 0; k < F.n_pen; k++) {
            /* this commitment's: the file holds earlier revoked states too */
            if (F.pen[k].target == 1 && F.pen[k].prev_vout == o.act[i].vout && memcmp(F.pen[k].prev_txid, cn.txid, 32) == 0)
                t1 = &F.pen[k];
        }
        CHECK(t1 != NULL);
        if (!t1) continue;
        /* its second-stage ladder follows it (gz_ch_ladders_ok) */
        t2 = t1 + 1;
        CHECK(t2 < F.pen + F.n_pen && t2->target == 2 && t2->htlc == t1->htlc);
        if (!(t2 < F.pen + F.n_pen && t2->target == 2 && t2->htlc == t1->htlc)) continue;
        gz_chw_on_spend(&F, NULL, 0, o.act[i].txid, o.act[i].vout, t2->prev_txid, &o2);
        /* its four second-stage rungs, lowest first */
        CHECK(o2.what == GZ_CHW_SECOND_STAGE && o2.n == n && o2.n_act == 4);
        for (k = 0; k < o2.n_act; k++)
            CHECK(check_broadcast(&o2, k) == (int)(t2 - F.pen) + (int)k && t2[k].target == 2 &&
                  t2[k].htlc == t1->htlc && t2[k].prev_vout == 0 && (k == 0 || t2[k].fee > t2[k - 1].fee));
        /* our own target-1 penalty confirmed first: nothing more */
        gz_chw_on_spend(&F, NULL, 0, o.act[i].txid, o.act[i].vout, t1->txid, &o2);
        CHECK(o2.what == GZ_CHW_PENALTY_SPENT && o2.n_act == 0);
        /* someone else's spend of it: reported, nothing sent */
        memset(stranger, 0x5c, 32);
        gz_chw_on_spend(&F, NULL, 0, o.act[i].txid, o.act[i].vout, stranger, &o2);
        CHECK(o2.what == GZ_CHW_UNKNOWN && o2.n_act == 0);
    }

    /* the host's latest commitment: not a breach; a claim per payment output */
    {
        static gz_ch_commit_t cl;
        gz_chw_live_t live;
        const gz_ch_state_t *st = &S.member.e->p.other_state;
        uint32_t claims = 0, want = 0;
        CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &cl) == GZ_CH_OK);
        CHECK(memcmp(cl.txid, S.member.e->p.other_txid, 32) == 0);
        memset(&live, 0, sizeof live);
        memcpy(live.txid, cl.txid, 32);
        live.side = GZ_CH_SIDE_HOST;
        live.n = S.member.e->p.other_n;
        live.commit = &cl;
        live.state = st;
        gz_chw_on_spend(&F, &live, 1, S.w.funding_txid, 0, cl.txid, &o2);
        CHECK(o2.what == GZ_CHW_CLOSE_HOST && o2.n == live.n);
        for (i = 0; i < cl.tx.n_out; i++) want += cl.kind[i] == GZ_CH_OUT_HTLC;
        for (i = 0; i < o2.n_act; i++) {
            const gz_chw_act_t *a = &o2.act[i];
            CHECK(a->kind == GZ_CHW_ACT_CLAIM);
            if (a->kind != GZ_CHW_ACT_CLAIM) continue;
            claims++;
            CHECK(memcmp(a->txid, cl.txid, 32) == 0 && cl.kind[a->vout] == GZ_CH_OUT_HTLC &&
                  a->amount == cl.tx.out[a->vout].value && a->htlc < st->n_htlcs &&
                  memcmp(a->hash, st->htlcs[a->htlc].payment_hash, 32) == 0 &&
                  a->offered_by_host == st->htlcs[a->htlc].offered_by_host);
        }
        CHECK(claims == want);
    }

    /* a stranger spends the funding output: reported, nothing sent */
    memset(stranger, 0xa7, 32);
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, stranger, &o2);
    CHECK(o2.what == GZ_CHW_UNKNOWN && o2.n_act == 0);
    /* an outpoint the file does not hold */
    gz_chw_on_spend(&F, NULL, 0, stranger, 0, pf->txid, &o2);
    CHECK(o2.what == GZ_CHW_NONE && o2.n_act == 0);
    sim_free(&S);
}

/* W-2: the file itself: a batch loaded twice is one entry; another entry
 * for the same number, or for the same commitment, is refused; malformed
 * entries are refused; the room check stops before it is full. */
static void w2_file(void)
{
    static gz_ch_penalty_signed_t p[GZ_CH_MAX_PENALTY];
    const sim_pf_t *pf;
    uint32_t n0, i;
    uint64_t n;
    n = two_payments_revoked();
    pf = pf_of(n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    load_file();
    n0 = F.n_pen;
    for (i = 0; i < S.member.n_pf; i++)
        CHECK(gz_chw_add(&F, S.member.pf[i].n, S.member.pf[i].pen, S.member.pf[i].count) == GZ_CHW_OK);
    CHECK(F.n_pen == n0 && F.n_entries == S.member.n_pf);
    memcpy(p, pf->pen, sizeof p);
    p[0].raw[10] ^= 1;
    CHECK(gz_chw_add(&F, n, p, pf->count) == GZ_CHW_E_CONFLICT);
    p[0].raw[10] ^= 1;
    CHECK(gz_chw_add(&F, n + 100, p, pf->count) == GZ_CHW_E_CONFLICT);   /* same commitment, other n */
    CHECK(gz_chw_add(&F, n + 100, p + 1, pf->count - 1) == GZ_CHW_E_ARG); /* no to_local first */
    CHECK(p[4].target == 1);
    p[4].target = 0;
    CHECK(gz_chw_add(&F, n + 100, p, pf->count) == GZ_CHW_E_ARG);         /* two to_locals */
    CHECK(F.n_pen == n0);
    /* fill: the room check says no before an add could fail */
    gz_chw_init(&F, S.w.funding_txid, 0);
    /* each entry the fullest (10.3a): the to_local's four rungs, then eight
     * payments of one first-stage rung and four second-stage rungs, all
     * shaped from the to_local's ladder. Bounded: an add that fails ends it
     * (else the room never shrinks and the loop never ends) */
    CHECK(pf->count >= 4 && pf->pen[3].target == 0);
    for (i = 0; gz_chw_room(&F, 1) && i < GZ_CHW_MAX_PEN; i++) {
        uint32_t k, h;
        for (k = 0; k < 4; k++) p[k] = pf->pen[k];
        for (h = 0; h < GZ_CH_MAX_PENDING; h++) {
            gz_ch_penalty_signed_t *q = &p[4 + 5 * h];
            q[0] = pf->pen[0];
            q[0].target = 1;
            q[0].htlc = (uint8_t)h;
            q[0].prev_vout = 2 + h;
            for (k = 0; k < 4; k++) {
                q[1 + k] = pf->pen[k];
                q[1 + k].target = 2;
                q[1 + k].htlc = (uint8_t)h;
                memset(q[1 + k].prev_txid, 0xe0 + (int)h, 32);
                q[1 + k].prev_vout = 0;
            }
        }
        for (k = 0; k < GZ_CH_MAX_PENALTY; k++) {
            if (p[k].target == 2) {
                p[k].prev_txid[2] = (uint8_t)i;
                p[k].prev_txid[3] = (uint8_t)(i >> 8);
                continue;
            }
            memset(p[k].prev_txid, 0, 32);
            p[k].prev_txid[0] = (uint8_t)i;
            p[k].prev_txid[1] = (uint8_t)(i >> 8);
        }
        if (gz_chw_add(&F, i, p, GZ_CH_MAX_PENALTY) != GZ_CHW_OK) {
            CHECK(0);
            break;
        }
    }
    {   /* the room: it reserves the worst case for the next entry (each rung at
         * GZ_CH_PENALTY_RAW), so it says no while this entry's real bytes still fit */
        uint32_t want = 0, k;
        uint64_t per = 0;
        for (k = 0; k < GZ_CH_MAX_PENALTY; k++) per += p[k].len;
        while (want + 1u <= GZ_CHW_MAX_ENTRIES && (uint64_t)GZ_CH_MAX_PENALTY * (want + 1u) <= GZ_CHW_MAX_PEN &&
               per * want + (uint64_t)GZ_CH_MAX_PENALTY * GZ_CH_PENALTY_RAW <= GZ_CHW_RAW_BYTES)
            want++;
        CHECK(i == want && want > 0 && F.n_raw == per * i && F.n_pen == GZ_CH_MAX_PENALTY * i);
        CHECK(!gz_chw_room(&F, 1));
        /* adds past the room: taken while they truly fit; the first that does not is
         * refused, nothing written over */
        for (; i < want + 64u; i++) {
            uint32_t ne = F.n_entries, np = F.n_pen, nr = F.n_raw;
            int fits = F.n_entries + 1u <= GZ_CHW_MAX_ENTRIES && F.n_pen + GZ_CH_MAX_PENALTY <= GZ_CHW_MAX_PEN &&
                       F.n_raw + per <= GZ_CHW_RAW_BYTES;
            for (k = 0; k < GZ_CH_MAX_PENALTY; k++) {
                if (p[k].target == 2) {
                    p[k].prev_txid[2] = (uint8_t)i;
                    p[k].prev_txid[3] = (uint8_t)(i >> 8);
                    continue;
                }
                p[k].prev_txid[0] = (uint8_t)i;
                p[k].prev_txid[1] = (uint8_t)(i >> 8);
            }
            if (fits) {
                CHECK(gz_chw_add(&F, i, p, GZ_CH_MAX_PENALTY) == GZ_CHW_OK);
                continue;
            }
            CHECK(gz_chw_add(&F, i, p, GZ_CH_MAX_PENALTY) == GZ_CHW_E_FULL && F.n_entries == ne && F.n_pen == np &&
                  F.n_raw == nr && F.n_raw <= GZ_CHW_RAW_BYTES);
            break;
        }
        CHECK(i < want + 64u);   /* the refusal came */
    }
    sim_free(&S);
}
#endif

#if GZ_CH_RULE_OFF == 25
/* Rule 25 off: the breach is seen, and nothing is sent: the revoked
 * commitment's outputs are left to the host. */
static void off_breach(void)
{
    gz_chw_out_t o;
    const sim_pf_t *pf;
    uint64_t n = two_payments_revoked();
    pf = pf_of(n);
    load_file();
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, pf->txid, &o);
    CHECK(o.what == GZ_CHW_BREACH && o.n_act == 0);
    printf("rule 25 off: the host's revoked commitment %llu stands, nothing broadcast\n", (unsigned long long)n);
    sim_free(&S);
}
#endif

#if GZ_CH_RULE_OFF == 26
/* Rule 26 off: the host's HTLC transaction stands; its output's penalty is
 * never sent. */
static void off_second(void)
{
    gz_chw_out_t o;
    const sim_pf_t *pf;
    uint32_t k;
    uint64_t n = two_payments_revoked();
    pf = pf_of(n);
    load_file();
    const gz_chw_entry_t *e = gz_chw_find(&F, pf->txid);
    uint32_t hits = 0;
    CHECK(e != NULL);
    if (!e) return;
    for (k = e->first; k < e->first + e->count; k++) {
        uint32_t j;
        if (F.pen[k].target != 1) continue;
        for (j = e->first; j < e->first + e->count; j++) {
            if (F.pen[j].target != 2 || F.pen[j].htlc != F.pen[k].htlc) continue;
            hits++;
            gz_chw_on_spend(&F, NULL, 0, pf->txid, F.pen[k].prev_vout, F.pen[j].prev_txid, &o);
            CHECK(o.what == GZ_CHW_SECOND_STAGE && o.n_act == 0);
            break;   /* one spend per payment output: its whole second-stage ladder answers it */
        }
    }
    CHECK(hits == 2);
    printf("rule 26 off: the host's HTLC transactions stand, nothing broadcast\n");
    sim_free(&S);
}
#endif

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    w0_zero_balance();
    w1_breach_and_second_stage();
    w2_file();
#elif GZ_CH_RULE_OFF == 25
    off_breach();
#elif GZ_CH_RULE_OFF == 26
    off_second();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}
