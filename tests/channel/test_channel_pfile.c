/* The penalty file's entries and the locked watcher's claims
 * (gazpacho/channel_pfile.h; docs/SLICE-2-PLAN.md SL2-D1) in the two-party
 * simulator (sim_channel.h). Built on tentative owner decisions (2026-12-07).
 *
 * The locked watcher holds only what the penalty file gives it: no journal,
 * no live commitment, no key. Each case goes through the file's bytes (the
 * entry encoded, then decoded into a fresh in-memory file) and asserts what
 * the chain is sent: which penalties, the outpoint each spends, the amounts,
 * and that each pays the member's payout script.
 *
 *   PF-1  A revoked host commitment with two payments, through the file's
 *         bytes: the breach is answered with to_local and both payment
 *         outputs swept, every satoshi of them less the penalty fees to the
 *         member; a second stage with its penalty. The same answer at any
 *         tip: the watch does not end at E (D2B-13).
 *   PF-2  An entry whose bytes are not the penalty they name is refused:
 *         one byte of a penalty, its outpoint, its amounts, a field out of
 *         order, a trailing byte, a short entry.
 *   PF-3  A claim written while locked is a fact only once the chain shows
 *         the claimed penalty confirmed, spending what it spends: a forged
 *         claim, an unconfirmed one and one naming another outpoint stay
 *         "not yet checked".
 *
 * Built again as test_channel_pfile_off29 with rule 29 (LOCKED_FACT) off,
 * where it asserts the loss: a forged claim shown as fact. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/channel_watch.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_chpf_entry_t E;
#if GZ_CH_RULE_OFF == 0
static gz_chw_file_t F;
static gz_chpf_entry_t E2;
static uint8_t buf[GZ_CHPF_MAX_ENTRY], buf2[GZ_CHPF_MAX_ENTRY];
#endif

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x55;
    gz_ch_sha256(pre, 32, h);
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

static const sim_pf_t *pf_of(uint64_t n)
{
    uint32_t i;
    for (i = 0; i < S.member.n_pf; i++)
        if (S.member.pf[i].n == n) return &S.member.pf[i];
    return NULL;
}

/* S3's entry as the penalty file holds it. */
static void entry_of(const sim_pf_t *pf, gz_chpf_entry_t *e)
{
    memset(e, 0, sizeof *e);
    memset(e->journal_file_id, 0x4a, 16);
    e->journal_offset = 4096 + pf->n;
    memcpy(e->funding_txid, S.w.funding_txid, 32);
    e->funding_vout = 0;
    e->n = pf->n;
    memcpy(e->trigger, pf->txid, 32);
    e->n_pen = pf->count;
    memcpy(e->pen, pf->pen, pf->count * sizeof pf->pen[0]);
}

#if GZ_CH_RULE_OFF == 0
/* Every entry through its bytes into a fresh file: what the locked
 * watcher holds. */
static void file_from_bytes(void)
{
    uint32_t i;
    size_t len;
    gz_chw_init(&F, S.w.funding_txid, 0);
    for (i = 0; i < S.member.n_pf; i++) {
        entry_of(&S.member.pf[i], &E);
        CHECK(gz_chpf_encode(&E, buf, sizeof buf, &len) == GZ_CHPF_OK && len > 0);
        CHECK(gz_chpf_decode(buf, len, &E2) == GZ_CHPF_OK);
        CHECK(E2.n == E.n && E2.n_pen == E.n_pen && memcmp(E2.trigger, E.trigger, 32) == 0 &&
              E2.journal_offset == E.journal_offset && memcmp(E2.funding_txid, S.w.funding_txid, 32) == 0);
        CHECK(memcmp(E2.pen, E.pen, E.n_pen * sizeof E.pen[0]) == 0);
        CHECK(gz_chw_add(&F, E2.n, E2.pen, E2.n_pen) == GZ_CHW_OK);
    }
}

static uint64_t le64(const uint8_t *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = v << 8 | p[i];
    return v;
}

/* The one output of a signed penalty: its value and script. */
/* Penalty i of the watch file as the signed penalty it holds: its fields
 * and its bytes (gz_chw_raw). */
static const gz_ch_penalty_signed_t *as_signed(const gz_chw_file_t *f, uint32_t i, gz_ch_penalty_signed_t *o)
{
    const gz_chw_pen_t *q = &f->pen[i];
    const uint8_t *raw = gz_chw_raw(f, i);
    memset(o, 0, sizeof *o);
    o->target = q->target;
    o->htlc = q->htlc;
    memcpy(o->txid, q->txid, 32);
    memcpy(o->prev_txid, q->prev_txid, 32);
    o->prev_vout = q->prev_vout;
    o->in_value = q->in_value;
    o->out_value = q->out_value;
    o->fee = q->fee;
    o->vsize = q->vsize;
    CHECK(raw != NULL && q->len <= sizeof o->raw);
    if (raw && q->len <= sizeof o->raw) {
        o->len = q->len;
        memcpy(o->raw, raw, q->len);
    }
    return o;
}

static int pays_member(const gz_ch_penalty_signed_t *p, uint64_t *value)
{
    /* version 4, marker 2, one input (1 + 36 + 1 + 4), one output */
    const uint8_t *o = p->raw + 4 + 2 + 1 + 36 + 1 + 4 + 1;
    *value = le64(o);
    return o[8] == 34 && memcmp(o + 9, S.w.payout, 34) == 0;
}

static void pf1_through_the_file(void)
{
    static gz_ch_commit_t cn;
    const sim_pf_t *pf;
    gz_chw_out_t o, o2;
    uint64_t n, swept = 0, paid = 0, fees = 0, want;
    uint32_t i, k, b = 0, w = 0, tip;
    n = two_payments_revoked();
    pf = pf_of(n);
    CHECK(pf != NULL && pf->count == 14);   /* 10.3a: 4 on the to_local, 1 + 4 per payment */
    if (!pf) {
        sim_free(&S);
        return;
    }
    file_from_bytes();
    CHECK(gz_ch_build_commitment(ctx, &pf->state, GZ_CH_SIDE_HOST, &cn) == GZ_CH_OK);
    want = cn.host_main;
    for (i = 0; i < cn.tx.n_out; i++)
        if (cn.kind[i] == GZ_CH_OUT_HTLC) want += cn.tx.out[i].value;
    /* The locked watcher has no live commitment (it holds none, 8.7.2). The
     * watch takes no tip: before E, at E and long after it, the same
     * answer (D2B-13: a revoked commitment stays valid until the channel
     * output is spent). */
    for (tip = 0; tip < 3; tip++) {
        gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, pf->txid, &o);
        CHECK(o.what == GZ_CHW_BREACH && o.n == n && o.n_act == 8);
    }
    for (i = 0; i < o.n_act; i++) {
        if (o.act[i].kind == GZ_CHW_ACT_BROADCAST) {
            gz_ch_penalty_signed_t P;
            const gz_ch_penalty_signed_t *p = as_signed(&F, o.act[i].pen, &P);
            uint64_t v;
            b++;
            CHECK(pays_member(p, &v) && v == p->out_value && v + p->fee == p->in_value);
            CHECK(gz_chpf_penalty_check(p) == GZ_CHPF_OK);
            CHECK(memcmp(p->prev_txid, cn.txid, 32) == 0 && p->target != 2);
            CHECK(p->fee <= p->in_value / 2);   /* whichever rung confirms: at most half */
            /* rung 0 of each output's ladder: what a market at 10 sat/vB pays */
            if (o.act[i].pen == 0 || F.pen[o.act[i].pen - 1].target != p->target || F.pen[o.act[i].pen - 1].htlc != p->htlc) {
                swept += p->in_value;
                paid += v;
                fees += p->fee;
            }
        } else if (o.act[i].kind == GZ_CHW_ACT_WATCH) {
            w++;
        }
    }
    CHECK(b == 4 + 2 && w == 2);
    /* who ends with which sats: every satoshi of the host's to_local and of
     * both payment outputs goes to the member, less the three rung-0 fees */
    CHECK(swept == want && paid + fees == want && paid > want - 3 * 2000);
    printf("PF-1: breach answered from the file's bytes: %llu swept, %llu to the member, %llu in fees\n",
           (unsigned long long)swept, (unsigned long long)paid, (unsigned long long)fees);
    /* the host's HTLC transaction wins one race: its second-stage penalty */
    for (i = 0; i < o.n_act; i++) {
        const gz_chw_pen_t *t1 = NULL;
        const gz_ch_penalty_signed_t *t2 = NULL;
        gz_ch_penalty_signed_t T2;
        uint32_t k2 = 0;
        uint64_t v;
        if (o.act[i].kind != GZ_CHW_ACT_WATCH) continue;
        /* this commitment's (the file holds earlier revoked states too); its
         * second-stage ladder follows it (gz_ch_ladders_ok) */
        for (k = 0; k < F.n_pen; k++)
            if (F.pen[k].target == 1 && F.pen[k].prev_vout == o.act[i].vout && memcmp(F.pen[k].prev_txid, cn.txid, 32) == 0)
                t1 = &F.pen[k];
        if (t1 && t1 + 1 < F.pen + F.n_pen && t1[1].target == 2 && t1[1].htlc == t1->htlc) {
            k2 = (uint32_t)(t1 - F.pen) + 1u;
            t2 = as_signed(&F, k2, &T2);
        }
        CHECK(t1 != NULL && t2 != NULL);
        if (!t2) continue;
        gz_chw_on_spend(&F, NULL, 0, o.act[i].txid, o.act[i].vout, t2->prev_txid, &o2);
        CHECK(o2.what == GZ_CHW_SECOND_STAGE && o2.n_act == 4);
        for (k = 0; k < o2.n_act; k++)
            CHECK(o2.act[k].kind == GZ_CHW_ACT_BROADCAST && o2.act[k].pen == k2 + k);
        CHECK(pays_member(t2, &v) && v == t2->out_value && v + t2->fee == t2->in_value);
        break;
    }
    sim_free(&S);
}

static void pf2_refusals(void)
{
    const sim_pf_t *pf;
    size_t len, i;
    uint64_t n = two_payments_revoked();
    pf = pf_of(n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    entry_of(pf, &E);
    CHECK(gz_chpf_encode(&E, buf, sizeof buf, &len) == GZ_CHPF_OK);
    /* one byte of each penalty's bytes the txid commits to (its version,
     * the outpoint it spends, its output's value and script, its lock
     * time): the txid no longer matches, or the shape breaks. gz_chpf_encode runs gz_chpf_entry_check, so
     * this kills jwm-entry-rung-bytes-unchecked. */
    for (i = 0; i < E.n_pen; i++) {
        size_t cut[5], j;
        cut[0] = 0;
        cut[1] = 7;
        cut[2] = 50;
        cut[3] = 60;
        cut[4] = (size_t)E.pen[i].len - 1;
        for (j = 0; j < 5; j++) {
            gz_chpf_entry_t *t = &E2;
            size_t l2;
            *t = E;
            t->pen[i].raw[cut[j]] ^= 0x01;
            CHECK(gz_chpf_encode(t, buf2, sizeof buf2, &l2) == GZ_CHPF_E_FORMAT && l2 == 0);
        }
    }
    {   /* the outpoint, the amounts, the trigger, target 0 not first. Kills jwm-entry-ladder-unchecked (the
         * ladders, through gz_chpf_entry_check). */
        size_t l2;
        E2 = E;
        E2.pen[1].prev_vout ^= 1;
        CHECK(gz_chpf_encode(&E2, buf2, sizeof buf2, &l2) != GZ_CHPF_OK);
        E2 = E;
        E2.pen[0].out_value += 1;
        CHECK(gz_chpf_encode(&E2, buf2, sizeof buf2, &l2) != GZ_CHPF_OK);
        E2 = E;
        E2.pen[2].fee -= 1;
        CHECK(gz_chpf_encode(&E2, buf2, sizeof buf2, &l2) != GZ_CHPF_OK);
        E2 = E;
        E2.trigger[5] ^= 1;
        CHECK(gz_chpf_encode(&E2, buf2, sizeof buf2, &l2) != GZ_CHPF_OK);
        E2 = E;
        E2.pen[0] = E.pen[1];
        E2.pen[1] = E.pen[0];
        CHECK(gz_chpf_encode(&E2, buf2, sizeof buf2, &l2) != GZ_CHPF_OK);
        CHECK(gz_chpf_encode(&E, buf2, 100, &l2) == GZ_CHPF_E_SPACE && l2 == 0);
    }
    /* the bytes themselves: a trailing byte, every shorter prefix, a field
     * moved, a byte of a penalty's raw inside the stream */
    memcpy(buf2, buf, len);
    buf2[len] = 0;
    CHECK(gz_chpf_decode(buf2, len + 1, &E2) == GZ_CHPF_E_FORMAT && E2.n_pen == 0);
    for (i = 0; i < len; i++)
        if (gz_chpf_decode(buf, i, &E2) != GZ_CHPF_E_FORMAT) CHECK(0 && "a shorter prefix decoded");
    memcpy(buf2, buf, len);
    buf2[0] = 4;   /* the journal file id's type changed */
    CHECK(gz_chpf_decode(buf2, len, &E2) == GZ_CHPF_E_FORMAT);
    memcpy(buf2, buf, len);
    buf2[len - 2] ^= 0x80;   /* the last penalty's lock time */
    CHECK(gz_chpf_decode(buf2, len, &E2) == GZ_CHPF_E_FORMAT);
    CHECK(gz_chpf_decode(buf, len, &E2) == GZ_CHPF_OK && E2.n_pen == E.n_pen);
    /* the same checks for an entry read some other way (the stopped member's journal read, program/lwatch.c):
     * the decoded ladders pass, and no entry at all is refused, not read */
    CHECK(gz_chpf_entry_check(&E2) == GZ_CHPF_OK);
    CHECK(gz_chpf_entry_check(NULL) == GZ_CHPF_E_ARG);   /* Kills jwm-entry-null. */
    sim_free(&S);
}
#endif

/* PF-3: the breach claim for commitment n and the chain's view of it. */
static void pf3_claims(void)
{
    const sim_pf_t *pf;
    gz_chpf_claim_t c, d;
    gz_chpf_seen_t seen;
    uint8_t raw[GZ_CHPF_CLAIM_LEN];
    uint64_t n = two_payments_revoked();
    pf = pf_of(n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    entry_of(pf, &E);
    memset(&c, 0, sizeof c);
    c.kind = GZ_CHPF_CLAIM_BREACH;
    memcpy(c.funding_txid, S.w.funding_txid, 32);
    c.n = n;
    memcpy(c.spender, pf->txid, 32);
    memcpy(c.penalty_txid, E.pen[0].txid, 32);
    c.height = 334020;
    c.written_while_locked = 1;
    gz_chpf_claim_encode(&c, raw);
    CHECK(gz_chpf_claim_decode(raw, sizeof raw, &d) == GZ_CHPF_OK && memcmp(&c, &d, sizeof c) == 0);
    CHECK(gz_chpf_claim_decode(raw, sizeof raw - 1, &d) == GZ_CHPF_E_FORMAT);
    raw[GZ_CHPF_CLAIM_LEN - 1] = 0;   /* a claim not marked written while locked */
    CHECK(gz_chpf_claim_decode(raw, sizeof raw, &d) == GZ_CHPF_E_FORMAT);

    /* a forged claim: a penalty txid no entry holds, which the chain shows
     * (the forger's own transaction, confirmed) */
    {
        gz_chpf_claim_t f = c;
        memset(f.penalty_txid, 0xf0, 32);
        memcpy(seen.txid, f.penalty_txid, 32);
        memcpy(seen.prev_txid, E.pen[0].prev_txid, 32);
        seen.prev_vout = E.pen[0].prev_vout;
        seen.confirmations = 6;
#if GZ_CH_RULE_OFF == 0
        CHECK(gz_chpf_claim_fact(&f, &E, &seen) == 0);
        CHECK(gz_chpf_claim_fact(&f, NULL, NULL) == 0);
#else
        /* rule 29 off: the loss, a forged story shown as fact */
        CHECK(gz_chpf_claim_fact(&f, &E, &seen) == 1);
        CHECK(gz_chpf_claim_fact(&f, NULL, NULL) == 1);
        printf("rule 29 off: a forged claim with no matching penalty is shown as fact\n");
#endif
    }
#if GZ_CH_RULE_OFF == 0
    /* the real penalty, not yet confirmed: not a fact */
    memcpy(seen.txid, E.pen[0].txid, 32);
    memcpy(seen.prev_txid, E.pen[0].prev_txid, 32);
    seen.prev_vout = E.pen[0].prev_vout;
    seen.confirmations = 0;
    CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 0);
    /* confirmed, but spending another output: not a fact */
    seen.confirmations = 1;
    seen.prev_vout ^= 1;
    CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 0);
    /* a claim about another commitment number */
    seen.prev_vout ^= 1;
    {
        gz_chpf_claim_t f = c;
        f.n = n + 1;
        CHECK(gz_chpf_claim_fact(&f, &E, &seen) == 0);
    }
    /* confirmed, spending what the file's penalty spends: a fact */
    CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 1);
    /* 10.3a: the claim names rung 0, and a higher rung of the same ladder
     * confirmed (the watcher sent every rung): still the member's penalty, a fact */
    CHECK(E.n_pen > 1 && E.pen[1].target == 0 && memcmp(E.pen[1].txid, E.pen[0].txid, 32) != 0);
    memcpy(seen.txid, E.pen[1].txid, 32);
    CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 1);
    /* the same output spent by a transaction that is none of its rungs (the
     * host's delayed path, say): not a fact, the member was not paid */
    memset(seen.txid, 0xd1, 32);
    CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 0);
    /* a rung of another ladder in the entry, said to spend this output: not a fact */
    {
        uint32_t i, other = E.n_pen;
        for (i = 0; i < E.n_pen; i++)
            if (E.pen[i].target != 0) {
                other = i;
                break;
            }
        CHECK(other < E.n_pen);
        if (other < E.n_pen) {
            memcpy(seen.txid, E.pen[other].txid, 32);
            CHECK(gz_chpf_claim_fact(&c, &E, &seen) == 0);
        }
    }
#endif
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    pf1_through_the_file();
    pf2_refusals();
    pf3_claims();
#elif GZ_CH_RULE_OFF == 29
    pf3_claims();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}
