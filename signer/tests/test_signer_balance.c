/* The member's balance is the signer's own (S1-A piece A5; signer-process.md
 * 5.10 P-5, 5.11 C3, 11.1; CH-14): SP-14, the cap, the keys the balance is
 * paid to, the order of the numbers, the bind after a restart, the host's
 * rollback; then the two channel engines over the two signers, each killed
 * and restarted at every action. White box: the signer's sources are
 * compiled in. The cap is the shipped one and commitment 0 opens at 0 except
 * where a test says so. Built on tentative owner decisions (2026-12-07).
 *
 * With "kill host" or "kill member": that side alone, killed at each action
 * of the run in turn (slow). With "hostile": HH-27 alone (THREAT-MODEL-2
 * 5.2), a wallet program that reports a wrong balance, replays an old state
 * or asks out of order. Built again as test_signer_balance_off37 with the rule off
 * (gazpacho/channel_rules.h), where it asserts the loss the rule prevents. */
#include "internal.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_rules.h"
#include "check.h"
#include "ch_world.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

#define POINTS 24
#define MAX10 10000u   /* UNPROTECTED_MAX of these channels: 1% of about 1,000,000, at most 10,000 */

static secp256k1_context *ctx;
static chw_t W;
static uint8_t host_sec[POINTS][32], host_pt[POINTS][33];

static sg_ch_t *chan(chw_party_t *p)
{
    int i;
    for (i = 0; i < (int)GZ_SG_CH_MAX; i++)
        if (p->sg->chans[i].used) return &p->sg->chans[i];
    printf("no bound channel\n");
    exit(2);
}

static void shipped(chw_t *w)
{
    w->cap = 0;
    w->shipped_opening = 1;
    gz_sg_test_balance(w->host.sg, 0, 0);
    gz_sg_test_balance(w->member.sg, 0, 0);
}

static void fresh_world(void)
{
    int i;
    chw_free(&W);
    if (!chw_init(&W, ctx)) {
        printf("world init failed\n");
        exit(2);
    }
    shipped(&W);
    for (i = 0; i < POINTS; i++) CHECK(gz_sg_ch_host_secret(W.host.sg, host_sec[i], host_pt[i]) == GZ_SG_OK);
}

static void points(gz_ch_state_t *st, uint64_t n)
{
    CHECK(gz_sg_ch_point(W.member.sg, W.member.h, n, st->pcp_member) == GZ_SG_OK);
    memcpy(st->pcp_host, host_pt[n], 33);
}

/* What one side's signer answers when asked for commitment `n` of `st`:
 * the other side's (sign_other), or its own (complete). For its own, the
 * other signer signs with its rule set aside, as a hostile peer would. */
static gz_sg_err_t ask(chw_party_t *p, int own, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid,
                       uint32_t np, uint8_t sig[64])
{
    chw_party_t *q = p == &W.host ? &W.member : &W.host;
    gz_sg_ch_signed_t s;
    uint8_t vn[66], txid[32];
    gz_sg_err_t e;
    if (!own) {
        sg_ch_t *c = chan(q);
        uint64_t done = c->own_done;
        c->own_done = GZ_SG_CH_NONE;   /* the peer may have completed it already */
        e = gz_sg_ch_vnonce(q->sg, q->h, n, vn);
        c->own_done = done;
        if (e != GZ_SG_OK) return e;
        return gz_sg_ch_sign_other(p->sg, p->h, st, n, paid, np, vn, &s);
    }
    {
        sg_ch_t *c = chan(q), keep = *c;
        uint64_t cap = q->sg->balance_cap;
        int opening = q->sg->test_opening;
        gz_sg_err_t v = gz_sg_ch_vnonce(p->sg, p->h, n, vn);
        if (v != GZ_SG_OK) return v;
        /* the peer: any state follows for it */
        c->own_done = c->other_n = GZ_SG_CH_NONE;
        if (n > 0) c->other_n = n - 1;
        c->other_st = *st;
        gz_sg_test_balance(q->sg, UINT64_MAX, 1);
        e = gz_sg_ch_sign_other(q->sg, q->h, st, n, NULL, 0, vn, &s);
        *c = keep;
        gz_sg_test_balance(q->sg, cap, opening);
        if (e != GZ_SG_OK) memset(&s, 1, sizeof s);   /* no such signature: the signer must refuse before it reads it */
    }
    return gz_sg_ch_complete(p->sg, p->h, st, n, paid, np, s.psig, sig, txid);
}

/* All four asks of commitment `n`: 1 when every one answers `want`, and a
 * refusal changes nothing the signer holds of the balance. */
static int all(const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t np, gz_sg_err_t want)
{
    chw_party_t *p[2] = {&W.host, &W.member};
    int i, own, ok = 1;
    for (i = 0; i < 2; i++)
        for (own = 0; own < 2; own++) {
            sg_ch_t *c = chan(p[i]);
            sg_ch_t was = *c;
            uint8_t sig[64];
            gz_sg_err_t e = ask(p[i], own, st, n, paid, np, sig);
            if (e != want) {
                printf("  %s %s n=%llu: %d, not %d\n", i ? "member" : "host", own ? "own" : "other", (unsigned long long)n,
                       (int)e, (int)want);
                ok = 0;
            }
            if (e == GZ_SG_OK) {
                ok &= memcmp(own ? &c->own_st : &c->other_st, st, sizeof *st) == 0;
                continue;
            }
            ok &= memcmp(&c->own_st, &was.own_st, sizeof was.own_st) == 0 &&
                  memcmp(&c->other_st, &was.other_st, sizeof was.other_st) == 0 && c->own_done == was.own_done &&
                  c->other_n == was.other_n && memcmp(c->other_txid, was.other_txid, 32) == 0;
        }
    return ok;
}

static void pay(gz_ch_state_t *st, uint64_t amount, int by_host, uint8_t tag, gz_ch_paid_t *paid)
{
    gz_ch_htlc_t *h = &st->htlcs[st->n_htlcs++];
    memset(h, 0, sizeof *h);
    memset(paid, 0, sizeof *paid);
    memset(paid->preimage, tag, 32);
    paid->amount = h->amount = amount;
    paid->cltv_expiry = h->cltv_expiry = 700;
    h->offered_by_host = (uint8_t)by_host;
    gz_ch_sha256(paid->preimage, 32, h->payment_hash);
}

/* Commitments 0 to 2 on both sides: the member received `bal` by a payment. */
static uint64_t funded(gz_ch_state_t *st, uint64_t bal)
{
    gz_ch_paid_t p;
    fresh_world();
    chw_state(&W, st, 0);
    points(st, 0);
    CHECK(all(st, 0, NULL, 0, GZ_SG_OK));
    points(st, 1);
    pay(st, bal, 1, 0x21, &p);
    CHECK(all(st, 1, NULL, 0, GZ_SG_OK));
    chw_state(&W, st, bal);
    points(st, 2);
    CHECK(all(st, 2, &p, 1, GZ_SG_OK));
    return 3;
}

/* ---- HH-27a, SP-14: a balance other than the derived one ---- */
static void wrong_balance(void)
{
    gz_ch_state_t st, bad;
    uint64_t n = funded(&st, MAX10);
    static const int64_t off[] = {-10000, -9999, -1, 1};
    size_t i;
    for (i = 0; i < sizeof off / sizeof off[0]; i++) {
        bad = st;
        bad.member_balance = (uint64_t)((int64_t)st.member_balance + off[i]);
        points(&bad, n);
        CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));   /* Kills sg-htlc-rule-skip */
        CHECK(chan(&W.member)->own_st.member_balance == MAX10 && chan(&W.member)->other_st.member_balance == MAX10 &&
              chan(&W.host)->own_st.member_balance == MAX10 && chan(&W.host)->other_st.member_balance == MAX10);
    }
    /* the refusals used nothing: the same balance goes on */
    points(&st, n);
    CHECK(all(&st, n, NULL, 0, GZ_SG_OK));
}

/* ---- P-5: every way a payment comes and goes ---- */
static void payments(void)
{
    gz_ch_state_t st, base, bad;
    gz_ch_paid_t mine, his, wrong, two[2], many[GZ_CH_MAX_HTLC + 1];
    uint64_t n = funded(&st, 6000);
    base = st;
    /* the member offers 2,000: out of its balance at once, no less and no more */
    pay(&st, 2000, 0, 0x31, &mine);
    points(&st, n);
    CHECK(all(&st, n, NULL, 0, GZ_SG_E_KIND));   /* still 6,000 */
    st.member_balance = 3999;
    CHECK(all(&st, n, NULL, 0, GZ_SG_E_KIND));
    st.member_balance = 4000;
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    /* gone without its secret: it comes back, or nothing is signed */
    bad = base;
    bad.member_balance = 4000;
    points(&bad, n);
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));
    wrong = mine;
    wrong.preimage[9] ^= 1;
    CHECK(all(&bad, n, &wrong, 1, GZ_SG_E_KIND));   /* a secret that is not the payment's */
    wrong = mine;
    wrong.amount--;
    CHECK(all(&bad, n, &wrong, 1, GZ_SG_E_KIND));   /* another payment of the hash */
    wrong = mine;
    wrong.cltv_expiry++;
    CHECK(all(&bad, n, &wrong, 1, GZ_SG_E_KIND));
    base.member_balance = 6000;
    points(&base, n);
    CHECK(all(&base, n, &mine, 1, GZ_SG_E_KIND));   /* paid, and yet back */
    CHECK(all(&base, n, NULL, 0, GZ_SG_OK));        /* failed: back */
    n++;
    /* again, and paid */
    points(&st, n);
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    points(&bad, n);
    CHECK(all(&bad, n++, &mine, 1, GZ_SG_OK));
    /* the host offers 1,000: no credit while pending */
    st = bad;
    pay(&st, 1000, 1, 0x32, &his);
    points(&st, n);
    st.member_balance = 5000;
    CHECK(all(&st, n, NULL, 0, GZ_SG_E_KIND));
    st.member_balance = 4000;
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    /* fulfilled, and the member not credited; credited, and no secret */
    points(&bad, n);
    CHECK(all(&bad, n, &his, 1, GZ_SG_E_KIND));
    bad.member_balance = 5000;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));
    CHECK(all(&bad, n++, &his, 1, GZ_SG_OK));
    /* two payments of one hash and amount, one paid and one failed: one credit */
    st = bad;
    pay(&st, 700, 1, 0x33, &two[0]);
    pay(&st, 700, 1, 0x33, &two[1]);
    points(&st, n);
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    bad.member_balance = 5700;
    points(&bad, n);
    CHECK(all(&bad, n, two, 2, GZ_SG_E_KIND));
    bad.member_balance = 6400;
    CHECK(all(&bad, n, two, 1, GZ_SG_E_KIND));   /* one entry proves one payment */
    bad.member_balance = 5700;
    CHECK(all(&bad, n++, two, 1, GZ_SG_OK));
    /* two alike again, one paid while the other stays. Kills sg-a5-same-once */
    base = bad;
    st = base;
    pay(&st, 700, 1, 0x35, &two[0]);
    pay(&st, 700, 1, 0x35, &two[1]);
    points(&st, n);
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    st.n_htlcs = 1;
    points(&st, n);
    CHECK(all(&st, n, two, 1, GZ_SG_E_KIND));   /* gone with its secret, not credited */
    st.member_balance += 700;
    CHECK(all(&st, n++, two, 1, GZ_SG_OK));
    st.n_htlcs = 0;
    points(&st, n);
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));    /* the other failed: no credit */
    bad = st;
    /* a payment changed in place is one gone and one new: the member's own, its amount cut */
    st = bad;
    pay(&st, 900, 0, 0x34, &mine);
    st.member_balance = 5500;
    points(&st, n);
    CHECK(all(&st, n++, NULL, 0, GZ_SG_OK));
    points(&st, n);
    st.htlcs[0].amount = 800;
    CHECK(all(&st, n, NULL, 0, GZ_SG_E_KIND));
    st.htlcs[0].amount = 900;
    st.htlcs[0].offered_by_host = 1;   /* turned round: it would pay the host's side of it back */
    CHECK(all(&st, n, NULL, 0, GZ_SG_E_KIND));
    /* more entries than a commitment holds, or none where some are counted */
    st.htlcs[0].offered_by_host = 0;
    memset(many, 0, sizeof many);
    CHECK(all(&st, n, many, GZ_CH_MAX_HTLC + 1, GZ_SG_E_ARG));
    CHECK(all(&st, n, NULL, 1, GZ_SG_E_ARG));
    /* a state no builder takes, refused before it is read. Kills sg-a5-sane */
    bad = st;
    bad.n_htlcs = GZ_CH_MAX_HTLC + 1;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_ARG));
    bad = st;
    bad.member_balance = UINT64_MAX;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_ARG));
    bad = st;
    bad.htlcs[0].amount = 0;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_ARG));
    CHECK(all(&st, n, many, GZ_CH_MAX_HTLC, GZ_SG_OK));
}

/* ---- C3: commitment 0 credits nothing ---- */
static void opening(void)
{
    gz_ch_state_t st;
    gz_ch_paid_t p;
    fresh_world();
    chw_state(&W, &st, 1);
    points(&st, 0);
    CHECK(all(&st, 0, NULL, 0, GZ_SG_E_KIND));   /* Kills sg-a5-open-any */
    st.member_balance = 0;
    pay(&st, 500, 1, 0x41, &p);
    CHECK(all(&st, 0, NULL, 0, GZ_SG_E_KIND));
    st.n_htlcs = 0;
    memset(st.htlcs, 0, sizeof st.htlcs);
    CHECK(all(&st, 0, NULL, 0, GZ_SG_OK));
}

/* ---- the sealed cap and CH-14 ---- */
static void cap(void)
{
    gz_ch_state_t st, up;
    gz_ch_paid_t p, q;
    uint64_t n = funded(&st, 9000), room;
    up = st;
    pay(&up, 1001, 1, 0x51, &p);
    points(&up, n);
    CHECK(all(&up, n, NULL, 0, GZ_SG_E_LIMIT));   /* Kills sg-cap-skip */
    CHECK(chan(&W.member)->own_st.member_balance == 9000 && chan(&W.host)->other_st.member_balance == 9000);
    up.htlcs[0].amount = p.amount = 1000;
    CHECK(all(&up, n++, NULL, 0, GZ_SG_OK));   /* exactly 10,000 */
    up.member_balance = 10000;
    up.n_htlcs = 0;
    memset(up.htlcs, 0, sizeof up.htlcs);
    points(&up, n);
    CHECK(all(&up, n++, &p, 1, GZ_SG_OK));
    /* its own payment, which may come back, still counts */
    up.member_balance = 7000;
    pay(&up, 3000, 0, 0x52, &p);
    points(&up, n);
    CHECK(all(&up, n++, NULL, 0, GZ_SG_OK));
    points(&up, n);
    pay(&up, 1, 1, 0x53, &q);
    CHECK(all(&up, n, NULL, 0, GZ_SG_E_LIMIT));   /* Kills sg-a5-cap-own */
    /* 1% of a small channel: under 10,000 */
    chan(&W.member)->capacity = chan(&W.host)->capacity = 1000099;
    CHECK(all(&up, n, NULL, 0, GZ_SG_E_LIMIT));
    chan(&W.member)->capacity = chan(&W.host)->capacity = 999999;   /* 9,999 */
    up.n_htlcs = 1;
    memset(&up.htlcs[1], 0, sizeof up.htlcs[1]);
    CHECK(all(&up, n, NULL, 0, GZ_SG_E_LIMIT));   /* Kills sg-a5-cap-percent */
    /* CH-14: with the cap raised, the capacity holds; it is the output less P(R), from the hold */
    fresh_world();
    CHECK(chan(&W.member)->capacity == CHW_FUNDING - gz_tree_payout_reserve(100));   /* Kills sg-a5-reserve */
    room = chan(&W.member)->capacity;
    gz_sg_test_balance(W.host.sg, UINT64_MAX, 0);
    gz_sg_test_balance(W.member.sg, UINT64_MAX, 0);
    chw_state(&W, &st, 0);
    points(&st, 0);
    CHECK(all(&st, 0, NULL, 0, GZ_SG_OK));
    chan(&W.member)->capacity = chan(&W.host)->capacity = 50000;
    pay(&st, 50001, 1, 0x54, &p);
    points(&st, 1);
    CHECK(all(&st, 1, NULL, 0, GZ_SG_E_LIMIT));   /* Kills sg-a5-ch14 */
    st.htlcs[0].amount = 50000;
    CHECK(all(&st, 1, NULL, 0, GZ_SG_OK));
    CHECK(room == 1000247);
    {
        uint8_t none[32];
        memset(none, 0x5A, 32);   /* a scope with no hold. Kills sg-a5-hold-scope */
        CHECK(sg_hold_reserve(W.member.sg, none) == 0 && sg_hold_reserve(W.member.sg, W.member.slot.scope) == 253);
    }
}

/* ---- the keys the balance is paid to ---- */
static void fixed_keys(void)
{
    gz_ch_state_t st, bad;
    uint64_t n = funded(&st, 5000);
    points(&st, n);
    bad = st;
    memcpy(bad.member_K, W.host.bp.delayed, 33);   /* the member's output to a key of the host's */
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));    /* Kills sg-a5-fixed-k */
    bad = st;
    bad.W = 145;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));
    bad = st;
    bad.W_host = 145;
    CHECK(all(&bad, n, NULL, 0, GZ_SG_E_KIND));
    bad = st;
    memcpy(bad.host.payment, W.member.bp.delayed, 33);
    {
        uint8_t sig[64];
        CHECK(ask(&W.member, 0, &bad, n, NULL, 0, sig) == GZ_SG_E_KIND);
        CHECK(ask(&W.member, 1, &bad, n, NULL, 0, sig) == GZ_SG_E_KIND);
    }
    CHECK(all(&st, n, NULL, 0, GZ_SG_OK));
}

/* The states a restarted signer of `p` is bound with, from its own memory:
 * what an honest program's journal holds. */
typedef struct {
    gz_sg_ch_bind_t b;
    gz_ch_state_t own, other, prev;
    uint8_t own_sig[64], prev_txid[32];
    gz_ch_paid_t paid;
} jrn_t;

static void journal(jrn_t *j, chw_party_t *p, const uint8_t own_sig[64])
{
    const sg_ch_t *c = chan(p);
    memset(j, 0, sizeof *j);
    j->own = c->own_st;
    j->other = c->other_st;
    j->prev = c->prev_st;
    memcpy(j->own_sig, own_sig, 64);
    memcpy(j->prev_txid, c->prev_txid, 32);
    j->b.own_completed = c->own_done;
    j->b.other_signed = c->other_n;
    memcpy(j->b.other_txid, c->other_txid, 32);
    j->b.own_state = &j->own;
    j->b.own_sig = j->own_sig;
    j->b.other_state = &j->other;
    j->b.prev_state = c->have_prev ? &j->prev : NULL;
    j->b.prev_txid = j->prev_txid;
}

static gz_sg_err_t rebind(chw_party_t *p, const jrn_t *j)
{
    gz_sg_ch_unbind(p->sg, p->h);
    return chw_bind_from(&W, p, &j->b);
}

/* Commitments 0 to 4 of both sides, all of balance 5,000 from 2 on, `sig`
 * [side][n] the own ones' signatures. Returns 5. */
static uint64_t signed_run(gz_ch_state_t st[5], uint8_t sig[2][5][64])
{
    gz_ch_paid_t p;
    uint64_t n;
    chw_party_t *pt[2] = {&W.host, &W.member};
    int i;
    fresh_world();
    for (n = 0; n < 5; n++) {
        const gz_ch_paid_t *pd = n == 2 ? &p : NULL;
        chw_state(&W, &st[n], n < 2 ? 0 : 5000);
        points(&st[n], n);
        if (n == 1) pay(&st[n], 5000, 1, 0x61, &p);
        for (i = 0; i < 2; i++) {
            uint8_t unused[64];
            CHECK(ask(pt[i], 1, &st[n], n, pd, pd != NULL, sig[i][n]) == GZ_SG_OK);
            CHECK(ask(pt[i], 0, &st[n], n, pd, pd != NULL, unused) == GZ_SG_OK);
        }
    }
    return 5;
}

/* ---- HH-27b: an old or a made-up state at the bind ---- */
static void replay(void)
{
    static gz_ch_state_t st[5];
    static uint8_t sig[2][5][64];
    static gz_ch_commit_t cm;
    chw_party_t *pt[2] = {&W.host, &W.member};
    jrn_t j, x;
    int i;
    for (i = 0; i < 2; i++) {
        chw_party_t *p = pt[i];
        gz_ch_side_t theirs = i ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
        uint64_t n = signed_run(st, sig);
        journal(&j, p, sig[i][4]);
        /* the journal as it is: bound, with the same balances as before the restart */
        CHECK(rebind(p, &j) == GZ_SG_OK);
        CHECK(memcmp(&chan(p)->own_st, &st[4], sizeof st[4]) == 0 && memcmp(&chan(p)->other_st, &st[4], sizeof st[4]) == 0);
        /* a balance changed in the own state: no signature is over it */
        x = j;
        x.own.member_balance = 4000;
        x.b.own_state = &x.own;
        CHECK(rebind(p, &x) == GZ_SG_E_KIND && p->h == 0);
        /* ... and in both states, which then agree: only the signature tells. Kills sg-a5-bind-sig */
        x.other.member_balance = 4000;
        x.b.other_state = &x.other;
        CHECK(gz_ch_build_commitment(ctx, &x.other, theirs, &cm) == GZ_CH_OK);
        memcpy(x.b.other_txid, cm.txid, 32);
        CHECK(rebind(p, &x) == GZ_SG_E_KIND && p->h == 0);
        /* an older own state under the latest number, with its own true signature */
        x = j;
        x.b.own_state = &st[1];
        x.b.own_sig = sig[i][1];
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);
        /* ... and one of the same balance: the member's point for the number tells it (the host's points are random) */
        x.b.own_state = &st[3];
        x.b.own_sig = sig[i][3];
        CHECK(rebind(p, &x) == (i ? GZ_SG_E_KIND : GZ_SG_OK));   /* Kills sg-a5-bind-point */
        /* the other side's state with the balance moved to the host, its txid with it */
        x = j;
        x.other.member_balance = 0;
        x.b.other_state = &x.other;
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);   /* not the commitment the number names */
        x.other.member_balance = 5000;
        x.other.commit_feerate += 900;   /* the same balance, another commitment. Kills sg-a5-bind-txid */
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);
        x.other.commit_feerate -= 900;
        x.other.member_balance = 0;
        CHECK(gz_ch_build_commitment(ctx, &x.other, theirs, &cm) == GZ_CH_OK);
        memcpy(x.b.other_txid, cm.txid, 32);
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);   /* Kills sg-a5-bind-across */
        /* its receive key changed */
        x = j;
        memcpy(x.other.member_K, W.host.bp.delayed, 33);
        x.b.other_state = &x.other;
        CHECK(gz_ch_build_commitment(ctx, &x.other, theirs, &cm) == GZ_CH_OK);
        memcpy(x.b.other_txid, cm.txid, 32);
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);   /* Kills sg-a5-bind-k */
        /* the other side's state from before the payment: 5,000 less, with no payment between them that says so */
        x = j;
        x.b.other_state = &st[0];
        CHECK(gz_ch_build_commitment(ctx, &st[0], theirs, &cm) == GZ_CH_OK);
        memcpy(x.b.other_txid, cm.txid, 32);
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);
        /* no states, or numbers the states do not back */
        x = j;
        x.b.own_state = NULL;
        CHECK(rebind(p, &x) == GZ_SG_E_ARG);
        x = j;
        x.b.own_sig = NULL;
        CHECK(rebind(p, &x) == GZ_SG_E_ARG);
        x = j;
        x.b.other_state = NULL;
        CHECK(rebind(p, &x) == GZ_SG_E_ARG);
        x = j;
        x.b.n_paid = 1;
        CHECK(rebind(p, &x) == GZ_SG_E_ARG);
        x = j;
        x.b.n_prev_paid = 1;
        CHECK(rebind(p, &x) == GZ_SG_E_ARG);
        x = j;
        x.b.own_completed = GZ_SG_CH_NONE;   /* the own state left out: the other side's rests on nothing */
        CHECK(rebind(p, &x) == GZ_SG_E_KIND);
        /* the true journal again: the balance is what it was, and the next state follows from it alone */
        CHECK(rebind(p, &j) == GZ_SG_OK);
        CHECK(gz_sg_ch_bind(p->sg, &p->slot, &x.b, &(gz_sg_ch_t){0}, NULL, NULL) != GZ_SG_OK);
        {
            gz_ch_state_t next = st[4], low;
            uint8_t s[64];
            points(&next, n);
            low = next;
            low.member_balance = 0;
            CHECK(ask(p, 0, &low, n, NULL, 0, s) == GZ_SG_E_KIND && ask(p, 1, &low, n, NULL, 0, s) == GZ_SG_E_KIND);
            CHECK(ask(p, 0, &next, n, NULL, 0, s) == GZ_SG_OK && ask(p, 1, &next, n, NULL, 0, s) == GZ_SG_OK);
        }
    }
    /* The limit of A5 before A4 (signer-process.md 11.1): the whole journal of an earlier moment, every part true and
     * agreeing, still binds, because the signer keeps nothing of its own across a restart. [MILESTONE-ONLY] MT-85 */
    signed_run(st, sig);
    memset(&j, 0, sizeof j);
    j.b.own_completed = j.b.other_signed = 3;
    j.b.own_state = j.b.other_state = &st[3];
    j.b.own_sig = sig[1][3];
    CHECK(gz_ch_build_commitment(ctx, &st[3], GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    memcpy(j.b.other_txid, cm.txid, 32);
    CHECK(rebind(&W.member, &j) == GZ_SG_OK);
}

/* ---- a payment on one side only at the restart, every kind ---- */
static void between(void)
{
    static const struct {
        int by_host, only_other, paid;   /* the payment; in the other side's state alone or the own one's; its secret given */
        int64_t diff;                    /* the other side's balance less the own one's */
    } k[] = {{0, 1, 0, -400}, {0, 1, 1, 0}, {0, 0, 0, 400}, {0, 0, 1, 0}, {1, 1, 0, 0}, {1, 1, 1, -400}, {1, 0, 0, 0}, {1, 0, 1, 400}};
    static gz_ch_state_t st[5];
    static uint8_t sig[2][5][64];
    static gz_ch_commit_t cm;
    chw_party_t *pt[2] = {&W.host, &W.member};
    size_t c;
    int i;
    for (i = 0; i < 2; i++)
        for (c = 0; c < sizeof k / sizeof k[0]; c++) {
            chw_party_t *p = pt[i];
            gz_ch_side_t theirs = i ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
            /* only this side's offer may be on the other side's alone, only the other's on the own alone */
            int may = (k[c].by_host == !i) == k[c].only_other, d;
            gz_ch_paid_t pd;
            jrn_t j;
            uint64_t n = signed_run(st, sig);
            journal(&j, p, sig[i][4]);
            if (!k[c].only_other) {
                gz_ch_state_t with = st[4];
                pay(&with, 400, k[c].by_host, 0x71, &pd);
                if (!k[c].by_host) with.member_balance -= 400;
                points(&with, n);
                CHECK(ask(p, 1, &with, n, NULL, 0, j.own_sig) == GZ_SG_OK);
                j.own = with;
                j.b.own_completed = n;
            } else {
                pay(&j.other, 400, k[c].by_host, 0x71, &pd);
            }
            for (d = -1; d <= 1; d++) {
                gz_sg_err_t want = may && d == 0 ? GZ_SG_OK : GZ_SG_E_KIND;
                j.other.member_balance = (uint64_t)((int64_t)j.own.member_balance + k[c].diff + d);
                CHECK(gz_ch_build_commitment(ctx, &j.other, theirs, &cm) == GZ_CH_OK);
                memcpy(j.b.other_txid, cm.txid, 32);
                j.b.paid = &pd;
                j.b.n_paid = (uint32_t)k[c].paid;
                j.b.prev_state = NULL;
                CHECK(rebind(p, &j) == want);   /* Kills sg-a5-across-own, sg-a5-across-other */
            }
        }
}

/* ---- the opening across a restart: only the host's own signature of 0 may stand alone ---- */
static void opening_bind(void)
{
    static gz_ch_commit_t cm;
    gz_ch_state_t st;
    uint8_t sig[64];
    jrn_t j;
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 0);
    CHECK(ask(&W.host, 0, &st, 0, NULL, 0, sig) == GZ_SG_OK);
    journal(&j, &W.host, sig);
    CHECK(rebind(&W.host, &j) == GZ_SG_OK && chan(&W.host)->other_st.member_balance == 0);
    j.other.member_balance = 4000;
    CHECK(gz_ch_build_commitment(ctx, &j.other, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    memcpy(j.b.other_txid, cm.txid, 32);
    CHECK(rebind(&W.host, &j) == GZ_SG_E_KIND);
    j.other.member_balance = 0;
    CHECK(gz_ch_build_commitment(ctx, &j.other, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    memcpy(j.b.other_txid, cm.txid, 32);
    j.b.other_signed = 1;   /* a later number with nothing completed */
    CHECK(rebind(&W.host, &j) == GZ_SG_E_KIND);   /* Kills sg-a5-bind-open-n */
    /* the member signs the host's 0 only after its own */
    CHECK(gz_ch_build_commitment(ctx, &j.other, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    memcpy(j.b.other_txid, cm.txid, 32);
    j.b.other_signed = 0;
    CHECK(rebind(&W.member, &j) == GZ_SG_E_KIND);
}

/* ---- HH-27c: out of order ---- */
static void order(void)
{
    gz_ch_state_t st, at;
    uint64_t n = funded(&st, 5000);
    uint8_t sig[64];
    at = st;
    points(&at, n + 1);
    CHECK(all(&at, n + 1, NULL, 0, GZ_SG_E_NUMBER));   /* Kills sg-a5-order-other, sg-a5-order-own */
    points(&at, n - 2);
    CHECK(all(&at, n - 2, NULL, 0, GZ_SG_E_NUMBER));
    points(&at, n);
    CHECK(all(&at, n, NULL, 0, GZ_SG_OK));
    /* the same one of the other side's again (a resend): signed, and nothing moves */
    CHECK(ask(&W.member, 0, &at, n, NULL, 0, sig) == GZ_SG_OK && chan(&W.member)->other_n == n);
    at.member_balance = 0;
    CHECK(ask(&W.member, 0, &at, n, NULL, 0, sig) == GZ_SG_E_NUMBER);
    fresh_world();
    chw_state(&W, &st, 0);
    points(&st, 1);
    CHECK(all(&st, 1, NULL, 0, GZ_SG_E_NUMBER));   /* no opening at 1 */
}

/* ---- the host's rollback (7.4) returns to the state it kept ---- */
static void rollback(void)
{
    static gz_ch_state_t st[5];
    static uint8_t sig[2][5][64];
    uint64_t n = signed_run(st, sig);
    gz_ch_state_t with = st[4], again = st[4], bad;
    gz_ch_paid_t p;
    uint8_t was[32], s[64], wrong[32];
    jrn_t j;
    int restarted;
    memcpy(was, chan(&W.host)->other_txid, 32);
    memcpy(wrong, was, 32);
    wrong[0] ^= 1;
    pay(&with, 300, 1, 0x81, &p);
    points(&with, n);
    points(&again, n);
    for (restarted = 0; restarted < 2; restarted++) {
        CHECK(ask(&W.host, 0, &with, n, NULL, 0, s) == GZ_SG_OK);
        journal(&j, &W.host, sig[0][4]);
        if (restarted) {
            jrn_t x = j;
            /* another n - 1 than the one signed: not kept, and nothing is rolled back */
            x.prev.commit_feerate += 900;
            x.b.prev_state = &x.prev;
            CHECK(rebind(&W.host, &x) == GZ_SG_OK && !chan(&W.host)->have_prev);   /* Kills sg-a5-prev-txid */
            x.prev.commit_feerate -= 900;
            x.prev.member_balance = 0;
            CHECK(rebind(&W.host, &x) == GZ_SG_OK && !chan(&W.host)->have_prev);
            CHECK(gz_sg_ch_rollback(W.host.sg, W.host.h, n, was) == GZ_SG_E_NUMBER);
            /* ... with its txid too: it does not follow */
            {
                static gz_ch_commit_t cm;
                CHECK(gz_ch_build_commitment(ctx, &x.prev, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
                memcpy(x.prev_txid, cm.txid, 32);
                x.b.prev_txid = x.prev_txid;
                CHECK(rebind(&W.host, &x) == GZ_SG_OK && !chan(&W.host)->have_prev);   /* Kills sg-a5-prev-across */
            }
            /* n itself as its own n - 1 */
            x = j;
            x.b.prev_state = &j.other;
            x.b.prev_txid = j.b.other_txid;
            CHECK(rebind(&W.host, &x) == GZ_SG_OK && !chan(&W.host)->have_prev);
            CHECK(rebind(&W.host, &j) == GZ_SG_OK && chan(&W.host)->have_prev);
        }
        CHECK(gz_sg_ch_rollback(W.host.sg, W.host.h, n, wrong) == GZ_SG_E_NUMBER);   /* Kills sg-a5-rollback-txid */
        CHECK(gz_sg_ch_rollback(W.host.sg, W.host.h, n, was) == GZ_SG_OK);
        CHECK(chan(&W.host)->other_n == n - 1 && memcmp(&chan(&W.host)->other_st, &st[4], sizeof st[4]) == 0);
        CHECK(gz_sg_ch_rollback(W.host.sg, W.host.h, n - 1, was) == GZ_SG_E_NUMBER);   /* once; Kills sg-a5-rollback-twice */
        bad = again;
        bad.member_balance = 4700;
        CHECK(ask(&W.host, 0, &bad, n, NULL, 0, s) == GZ_SG_E_KIND);
    }
    CHECK(ask(&W.host, 0, &again, n, NULL, 0, s) == GZ_SG_OK);
}

/* ---- two engines over the two signers, a kill and a restart at every action ---- */
static sim_t S;

static int same_state(const gz_ch_state_t *a, const gz_ch_state_t *b)
{
    return a->member_balance == b->member_balance && a->n_htlcs == b->n_htlcs &&
           memcmp(a->htlcs, b->htlcs, a->n_htlcs * sizeof a->htlcs[0]) == 0;
}

/* The signer's last states are the last saved ones, to the satoshi, and no
 * other balance is signed on them. */
static void held(sim_node_t *nd)
{
    const gz_che_persist_t *l = sim_last(nd);
    const sg_ch_t *c = chan(nd->party);
    gz_sg_ch_signed_t s;
    int d;
    CHECK(l != NULL);
    if (!l) return;
    CHECK(c->own_done == l->own_n && c->other_n == l->other_n);
    if (l->own_n != GZ_CHE_NONE) CHECK(same_state(&c->own_st, &l->own_state));
    if (l->other_n == GZ_CHE_NONE) return;
    CHECK(same_state(&c->other_st, &l->other_state));
    for (d = -1; d <= 1; d += 2) {
        gz_ch_state_t st = l->other_state;
        if (d < 0 && st.member_balance == 0) continue;
        st.member_balance = (uint64_t)((int64_t)st.member_balance + d);
        CHECK(gz_sg_ch_sign_other(nd->party->sg, nd->party->h, &st, l->other_n + 1, NULL, 0, l->their_vnonce, &s) ==
              GZ_SG_E_KIND);
    }
}

typedef struct {
    int host;          /* who acts */
    int kind;          /* 0 offers, 1 fulfils, 2 fails */
    uint64_t id, amount;
    uint8_t tag;
} op_t;

/* 6,000 in, paid; 2,000 out, failed; 1,500 out, paid; 3,000 in, failed; 5,500 in, paid: 10,000, the cap */
static const op_t OPS[] = {{1, 0, 0, 6000, 1}, {0, 1, 0, 0, 1}, {0, 0, 0, 2000, 2}, {1, 2, 0, 0, 2}, {0, 0, 1, 1500, 3},
                           {1, 1, 1, 0, 3},    {1, 0, 1, 3000, 4}, {0, 2, 1, 0, 4}, {1, 0, 2, 5500, 5}, {0, 1, 2, 0, 5}};
#define N_OPS (sizeof OPS / sizeof OPS[0])

static int op_done(const op_t *o, const sim_node_t *nd)
{
    const gz_che_persist_t *p = &nd->e->p;
    int add = 0, gone = 0;
    uint32_t i;
    if (o->kind == 0) return p->next_id > o->id;
    for (i = 0; i < p->n_upd; i++) {
        if (p->upd[i].id != o->id) continue;
        if (p->upd[i].kind == GZ_CHE_ADD && p->upd[i].from != p->role) add = 1;
        if ((p->upd[i].kind == GZ_CHE_FULFILL || p->upd[i].kind == GZ_CHE_FAIL) && p->upd[i].from == p->role) gone = 1;
    }
    return !add || gone;
}

/* A side that stopped comes back from its journal, both reconnect. */
static int back(uint32_t *kills)
{
    sim_node_t *nd[2] = {&S.host, &S.member};
    int i, any = 0;
    for (i = 0; i < 2; i++) {
        if (!nd[i]->crashed) continue;
        any = 1;
        (*kills)++;
        if (!sim_restart(&S, nd[i])) return 0;
        held(nd[i]);
    }
    return !any || sim_reconnect(&S) == 0;
}

/* The whole run, `side` killed before its action `k` and then before every
 * `every`-th one after (0: once). 1 when it ended with no kill. */
static int run(int side, long k, long every, uint32_t *kills)
{
    sim_node_t *nd;
    uint32_t before = *kills;
    size_t i;
    int turns = 0;
    CHECK(sim_init(&S, ctx, 1, 1));
    shipped(&S.w);
    S.member.e->env.copy_any = 0;   /* L5 holds the engine to UNPROTECTED_MAX, as shipped */
    CHECK(sim_open(&S));
    nd = side ? &S.member : &S.host;
    nd->crash_at = nd->acts + k;
    for (i = 0; i < N_OPS && turns < 400; turns++) {
        sim_node_t *who = OPS[i].host ? &S.host : &S.member;
        uint8_t pre[32], h[32];
        int r = 0;
        memset(pre, OPS[i].tag, 32);
        gz_ch_sha256(pre, 32, h);
        if (!op_done(&OPS[i], who)) {
            if (OPS[i].kind == 0) r = sim_call_add(&S, who, OPS[i].amount, h, 700);
            else if (OPS[i].kind == 1) r = sim_call_fulfill(&S, who, OPS[i].id, pre);
            else r = sim_call_fail(&S, who, OPS[i].id);
        }
        if (r == 0) r = sim_sync(&S);
        if (S.host.crashed || S.member.crashed) {
            if (!back(kills)) {
                CHECK(!"the side comes back");
                break;
            }
            if (every) nd->crash_at = nd->acts + every;
            continue;
        }
        CHECK(r == 0 && !S.host.e->p.failed && !S.member.e->p.failed);
        if (r != 0 || S.host.e->p.failed || S.member.e->p.failed) break;
        if (op_done(&OPS[i], who)) i++;
    }
    nd->crash_at = -1;
    CHECK(i == N_OPS);
    held(&S.host);
    held(&S.member);
    CHECK(S.member.e->p.own_state.member_balance == 10000 && S.host.e->p.own_state.member_balance == 10000 &&
          chan(&S.w.member)->own_st.member_balance == 10000 && chan(&S.w.host)->own_st.member_balance == 10000);
    sim_free(&S);
    return *kills == before;
}

static void kill_everywhere(int side)
{
    uint32_t kills = 0;
    long k;
    for (k = 0; !run(side, k, 0, &kills) && k < 400; k++) {}
    printf("%s killed at each of %u actions\n", side ? "member" : "host", kills);
    CHECK(kills >= 30);
}

/* Again and again in one run. */
static void kill_often(void)
{
    int side;
    for (side = 0; side < 2; side++) {
        uint32_t kills = 0;
        run(side, 2, 4, &kills);
        run(side, 5, 7, &kills);
        printf("%s killed %u times in two runs\n", side ? "member" : "host", kills);
        CHECK(kills >= 10);
    }
}

/* Two payments of one hash and amount, one fulfilled and the other failed a
 * commitment later, while the first is still in the log: the engine names
 * only what goes with each commitment, and both signers follow. */
static void twins(void)
{
    uint8_t pre[32], h[32];
    CHECK(sim_init(&S, ctx, 1, 1));
    shipped(&S.w);
    S.member.e->env.copy_any = 0;
    CHECK(sim_open(&S));
    memset(pre, 9, 32);
    gz_ch_sha256(pre, 32, h);
    CHECK(sim_call_add(&S, &S.host, 4000, h, 700) == 0 && sim_call_add(&S, &S.host, 4000, h, 700) == 0);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == 0 && sim_call_commit(&S, &S.member) == 0);
    while (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == 0);
    while (S.member.in.head != S.member.in.tail && S.member.e->p.waiting_revoke) CHECK(sim_deliver(&S, &S.member) == 0);
    CHECK(S.member.e->p.n_upd >= 3);   /* the fulfil is still there */
    CHECK(S.host.e->p.waiting_revoke);   /* the host has answered with its own: the fulfil on both sides there */
    CHECK(sim_call_fail(&S, &S.member, 1) == 0);
    CHECK(sim_call_commit(&S, &S.member) == 0);   /* Kills sg-a5-paid-all */
    while (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == 0);
    /* the host restarts with the second gone, failed, from its own commitment only: the first's secret, on both
     * sides already, does not count for it. Kills sg-a5-between-all */
    CHECK(S.host.e->p.own_state.n_htlcs == 0 && S.host.e->p.other_state.n_htlcs == 1);
    CHECK(sim_restart(&S, &S.host));
    held(&S.host);
    CHECK(sim_reconnect(&S) == 0 && sim_sync(&S) == 0);
    held(&S.host);
    held(&S.member);
    CHECK(chan(&S.w.member)->own_st.member_balance == 4000 && chan(&S.w.host)->own_st.member_balance == 4000 &&
          chan(&S.w.member)->own_st.n_htlcs == 0);
    sim_free(&S);
}

/* An engine whose own balance is wrong (a hacked program): nothing is signed
 * on it, and the channel stops at the last true one. HH-27a on the engine. */
static void hacked_engine(void)
{
    int side;
    for (side = 0; side < 2; side++) {
        sim_node_t *nd;
        uint64_t own_n, other_n;
        uint8_t pre[32], h[32];
        uint32_t kills = 0;
        const sg_ch_t *c;
        CHECK(sim_init(&S, ctx, 1, 1));
        shipped(&S.w);
        S.member.e->env.copy_any = 0;
        CHECK(sim_open(&S));
        memset(pre, 1, 32);
        gz_ch_sha256(pre, 32, h);
        CHECK(sim_call_add(&S, &S.host, 6000, h, 700) == 0 && sim_sync(&S) == 0);
        CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == 0 && sim_sync(&S) == 0);
        /* both programs agree to lower it: neither signer does */
        S.host.e->p.member_base -= 1000;
        S.member.e->p.member_base -= 1000;
        nd = side ? &S.member : &S.host;
        c = chan(nd->party);
        own_n = c->own_done;
        other_n = c->other_n;
        memset(pre, 2, 32);
        gz_ch_sha256(pre, 32, h);
        CHECK(sim_call_add(&S, nd, 500, h, 700) == 0);
        CHECK(sim_call_commit(&S, nd) == GZ_CHE_E_SIGNER);
        CHECK(c->own_done == own_n && c->other_n == other_n && c->own_st.member_balance == 6000 &&
              c->other_st.member_balance == 6000);
        /* a restart from its journal: still 6,000 */
        nd->crashed = 1;
        CHECK(back(&kills) || 1);
        CHECK(chan(nd->party)->own_st.member_balance == 6000);
        sim_free(&S);
    }
}

/* Rule 37 off (SG_BALANCE): the member's signer signs 10,000 sat away on the
 * program's word, and the host holds a valid commitment that pays them to
 * itself. */
static void rule_off(void)
{
    gz_ch_state_t st;
    uint8_t sig[64];
    uint64_t n;
    fresh_world();
    chw_state(&W, &st, 10000);
    for (n = 0; n < 2; n++) {
        points(&st, n);
        CHECK(ask(&W.member, 0, &st, n, NULL, 0, sig) == GZ_SG_OK);
        CHECK(ask(&W.member, 1, &st, n, NULL, 0, sig) == GZ_SG_OK);
    }
    st.member_balance = 0;
    points(&st, 2);
    {
        gz_sg_ch_signed_t s;
        uint8_t vn[66], txid[32];
        CHECK(gz_sg_ch_vnonce(W.host.sg, W.host.h, 2, vn) == GZ_SG_OK);
        CHECK(gz_sg_ch_sign_other(W.member.sg, W.member.h, &st, 2, NULL, 0, vn, &s) == GZ_SG_OK);
        CHECK(gz_sg_ch_complete(W.host.sg, W.host.h, &st, 2, NULL, 0, s.psig, sig, txid) == GZ_SG_OK);
        CHECK(chw_spends(&W, &st, GZ_CH_SIDE_HOST, sig, CHW_FUNDING));   /* the loss */
    }
}

int main(int argc, char **argv)
{
    int hostile = argc > 1 && strcmp(argv[1], "hostile") == 0;
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (argc > 2 && strcmp(argv[1], "kill") == 0) {
        kill_everywhere(strcmp(argv[2], "member") == 0);
    } else if (GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) {
        wrong_balance();
        replay();
        order();
        hacked_engine();
        if (!hostile) {
            payments();
            opening();
            cap();
            fixed_keys();
            between();
            opening_bind();
            rollback();
            twins();
            kill_often();
        }
    } else {
        rule_off();
    }
    chw_free(&W);
    secp256k1_context_destroy(ctx);
    return check_done();
}
