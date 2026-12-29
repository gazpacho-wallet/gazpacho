/* Random histories of refused payments (spec/channel.md 7.4, 12.1; rule 38): the two channel engines, each over its
 * signer, with tiny payments around the limits a host cannot see (L6's budget above all), crossing payments of both
 * sides, refusals, fee changes, lost connections and crashes before any save or send.
 *
 *   test_refusal_histories honest FROM TO   both honest: no channel fails, both sides end equal, every sat accounted for
 *   test_refusal_histories host FROM TO     the host's program and signer hacked: the member never loses
 *   test_refusal_histories member FROM TO   the member's program and signer hacked: the host never loses
 *
 * The money is judged by a model of its own, from the payments alone (who gave which secret, who was told what), against
 * every commitment the other side could publish: not only the last, but each version the host ever signed and the member
 * has not revoked. */
#include "internal.h"
#include "check.h"
#include "ch_world.h"
#include "gazpacho/channel_rules.h"
#include "sim_channel.h"

#define STEPS 220u
#define MAX_PAY 400u
#define MAX_VER 64u
#define MAX_NONCE 2048u

static secp256k1_context *ctx;
static sim_t S;
static uint64_t R;

static uint32_t rnd(uint32_t m)
{
    R ^= R >> 12;
    R ^= R << 25;
    R ^= R >> 27;
    return (uint32_t)(((R * 2685821657736338717ull) >> 32) % m);
}

/* ---- the model ---- */

typedef struct {
    uint8_t hash[32];
    uint64_t amount;
    int by_host;
    int released;        /* its receiver gave the secret away (or was about to): it is paid */
    int refused_back;    /* its receiver failed it back, for good */
    /* the host's dealings with the rest of the network */
    int host_knows;      /* the host holds the secret of its own offer: it is paid upstream */
    int dropped;         /* the host's offer left its log without the secret: failed upstream, for good */
    int offered;         /* the host's offer was signed in some version */
    int forwarded;       /* the member's payment was irrevocable to the host: it may be paid on */
} pay_t;

static pay_t pays[MAX_PAY];
static uint32_t n_pays;

/* Every member commitment the host signed and sent, until the host holds its revocation. */
typedef struct {
    uint64_t n;
    gz_ch_state_t st;
} ver_t;
static ver_t vers[MAX_VER];
static uint32_t n_vers;

/* The nonces: the member's completed with, the host's signed with. */
static uint8_t used_nonce[MAX_NONCE][66];
static uint32_t n_used;
static uint8_t member_pub[66];
static uint64_t member_pub_n;

typedef struct {
    uint64_t steps, restarts, cuts, offers, waits, refusals, taken_back, repeated, overtaken, fees, forged, stopped, most;
} count_t;
static count_t C;
static uint32_t versions_of_held;

static void secret_of(uint32_t t, uint8_t pre[32], uint8_t h[32])
{
    memset(pre, 0x6b, 32);
    memcpy(pre + 5, &t, sizeof t);
    gz_ch_sha256(pre, 32, h);
}

static pay_t *pay_of(const uint8_t h[32])
{
    uint32_t i;
    for (i = 0; i < n_pays; i++)
        if (memcmp(pays[i].hash, h, 32) == 0) return &pays[i];
    return NULL;
}

static sg_ch_t *chan_of(chw_party_t *p)
{
    uint32_t i;
    for (i = 0; i < GZ_SG_CH_MAX; i++)
        if (p->sg->chans[i].used) return &p->sg->chans[i];
    return NULL;
}

static int nonce_new(const uint8_t pub[66])
{
    uint32_t i;
    for (i = 0; i < n_used; i++)
        if (memcmp(used_nonce[i], pub, 66) == 0) return 0;
    if (n_used == MAX_NONCE) return 0;
    memcpy(used_nonce[n_used++], pub, 66);
    return 1;
}

static int nonce_reused;

/* The member's signer port: which public nonce each completion spends. */
static int watch_vnonce(void *c, uint64_t n, uint8_t pub[66])
{
    int r = simp_vnonce(c, n, pub);
    if (r == 0) {
        memcpy(member_pub, pub, 66);
        member_pub_n = n;
    }
    return r;
}

static int watch_complete(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                          const uint8_t psig[98], uint8_t sig[64], uint8_t txid[32])
{
    int r = simp_complete(c, st, n, paid, n_paid, psig, sig, txid);
    if (r == 0 && (member_pub_n != n || !nonce_new(member_pub))) nonce_reused = 1;
    return r;
}

/* The state behind the host's next commitment_signed on the wire. */
static gz_ch_state_t signed_st;
static uint64_t signed_n;

static int watch_sign(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                      const uint8_t vn[66], gz_che_signed_t *out)
{
    int r = simp_sign_other(c, st, n, paid, n_paid, vn, out);
    if (r == 0) {
        signed_st = *st;
        signed_n = n;
        if (!nonce_new(out->psig + 32)) nonce_reused = 1;
    }
    return r;
}

static int same_state(const gz_ch_state_t *a, const gz_ch_state_t *b)
{
    return a->member_balance == b->member_balance && a->n_htlcs == b->n_htlcs && a->commit_feerate == b->commit_feerate &&
           memcmp(a->htlcs, b->htlcs, a->n_htlcs * sizeof a->htlcs[0]) == 0;
}

/* After each step of the host: what it signed and sent is kept, what the member revoked is dropped, and what the host
 * did on the strength of its log is noted. 0: no room. */
static uint32_t sent_seen;
static int host_moved(void)
{
    const gz_che_persist_t *p = &S.host.e->p;
    uint32_t i, k;
    for (; sent_seen < S.host.n_sent; sent_seen++) {
        uint8_t t = S.host.sent[sent_seen].type;
        if (t != GZ_CHE_MSG_COMMIT && t != GZ_CHE_MSG_CREATED) continue;
        for (i = 0; i < n_vers; i++)
            if (vers[i].n == signed_n && same_state(&vers[i].st, &signed_st)) break;
        if (i < n_vers) continue;
        if (n_vers == MAX_VER) return 0;
        vers[n_vers].n = signed_n;
        vers[n_vers++].st = signed_st;
        for (k = 0; k < signed_st.n_htlcs; k++) {
            pay_t *y = pay_of(signed_st.htlcs[k].payment_hash);
            if (y && y->by_host) y->offered = 1;
        }
    }
    for (i = 0; i < n_vers;) {
        if (p->other_revoked != GZ_CHE_NONE && vers[i].n <= p->other_revoked) vers[i] = vers[--n_vers];
        else i++;
    }
    for (i = 0; i < n_pays; i++) {
        pay_t *y = &pays[i];
        const gz_che_upd_t *a = NULL;
        for (k = 0; k < p->n_upd; k++)
            if (p->upd[k].kind == GZ_CHE_ADD && (p->upd[k].from == GZ_CH_SIDE_HOST) == y->by_host &&
                memcmp(p->upd[k].hash, y->hash, 32) == 0)
                a = &p->upd[k];
        if (y->by_host) {
            for (k = 0; a && k < p->n_upd; k++)
                if (p->upd[k].kind == GZ_CHE_FULFILL && p->upd[k].from == GZ_CH_SIDE_MEMBER && p->upd[k].id == a->id)
                    y->host_knows = 1;   /* saved on receipt (payment.md P4) */
            if (!a && y->offered && !y->host_knows) y->dropped = 1;
        } else if (a && gz_che_irrevocable(S.host.e, GZ_CH_SIDE_MEMBER, a->id)) {
            y->forwarded = 1;
        }
    }
    if (p->held_n != GZ_CHE_NONE && gz_che_offer_waits(S.host.e) && versions_of_held > C.most) C.most = versions_of_held;
    return 1;
}

/* The host's loss: a version the member can publish pays it a payment the host has failed upstream, or more than the
 * payments the host was paid for less those it paid on. */
static int host_loses(void)
{
    uint32_t i, k;
    for (i = 0; i < n_vers; i++) {
        const gz_ch_state_t *st = &vers[i].st;
        uint64_t takes = st->member_balance, in = 0, out = 0;
        for (k = 0; k < st->n_htlcs; k++) {
            const pay_t *y = pay_of(st->htlcs[k].payment_hash);
            if (!y) return 1;
            if (y->by_host) {
                if (y->dropped) return 1;
            } else if (!y->forwarded && !y->released) {
                takes += y->amount;   /* it comes back to the member */
            }
        }
        for (k = 0; k < n_pays; k++) {
            if (pays[k].by_host) in += pays[k].host_knows ? pays[k].amount : 0;
            else if (!pays[k].refused_back && (pays[k].forwarded || pays[k].released)) out += pays[k].amount;
        }
        if (takes + out > in) return 1;
    }
    return 0;
}

/* The member's loss: a commitment that can be published, its own last or the host's not yet revoked, on which it cannot
 * get what it was paid less what it paid; or a secret of it out for a payment the state lacks. */
static uint64_t member_worth(const gz_ch_state_t *st)
{
    uint64_t w = st->member_balance;
    uint32_t i;
    for (i = 0; i < st->n_htlcs; i++) {
        const pay_t *y = pay_of(st->htlcs[i].payment_hash);
        if (y && y->by_host && y->released) w += y->amount;
        if (y && !y->by_host && !y->released) w += y->amount;
    }
    return w;
}

static int member_loses(void)
{
    const sg_ch_t *c = chan_of(&S.w.member);
    uint64_t in = 0, out = 0;
    uint32_t i;
    for (i = 0; i < n_pays; i++) {
        if (!pays[i].released) continue;
        if (pays[i].by_host) in += pays[i].amount;
        else out += pays[i].amount;
    }
    if (!c || c->own_done == GZ_SG_CH_NONE) return 0;
    if (member_worth(&c->own_st) + out < in) return 1;
    /* the host's commitment before the last it holds a signature on: good until the host revokes it */
    if (S.member.e->p.waiting_revoke && S.member.e->p.other_n > 0 && member_worth(&S.member.e->p.prev_state) + out < in)
        return 1;
    return c->other_n != GZ_SG_CH_NONE && member_worth(&c->other_st) + out < in;
}

/* ---- the players ---- */

/* The four worlds: which limit refuses. 0 the shipped cap of 10,000 at both sides, L6 beside it; 1 every payment under
 * L6's budget (no package check), the cap out of the way; 2 the cap known to the member's signer alone; 3 as 1, and the
 * member's chain view missing now and then. */
static int world(uint64_t seed)
{
    int k = (int)(seed & 3);
    uint64_t cap = k == 1 || k == 3 ? 200000 : 0;
    if (!sim_init(&S, ctx, 1, 1)) return 0;
    S.w.cap = cap;
    S.w.shipped_opening = 1;
    gz_sg_test_balance(S.w.host.sg, cap, 0);
    gz_sg_test_balance(S.w.member.sg, cap, 0);
    S.host.cfg.balance_cap = S.host.e->cfg.balance_cap = k == 2 ? UINT64_MAX : cap;
    S.member.cfg.balance_cap = S.member.e->cfg.balance_cap = k == 2 ? UINT64_MAX : cap;
    S.member.e->env.copy_any = k != 0 || (seed >> 2 & 1);
    S.member.e->env.pkg_ok = !(k == 1 || k == 3);
    S.host.cfg.signer.sign_other = S.host.e->cfg.signer.sign_other = watch_sign;
    S.member.cfg.signer.vnonce = S.member.e->cfg.signer.vnonce = watch_vnonce;
    S.member.cfg.signer.complete = S.member.e->cfg.signer.complete = watch_complete;
    n_pays = n_vers = n_used = sent_seen = versions_of_held = 0;
    member_pub_n = GZ_CHE_NONE;
    nonce_reused = 0;
    memset(pays, 0, sizeof pays);
    return sim_open(&S) && host_moved();
}

/* An answer that means "not now", never a fault. */
static int calm(int r)
{
    return r == GZ_CHE_E_ARG || r == GZ_CHE_E_STATE || r == GZ_CHE_E_REFUSED || r == GZ_CHE_E_WAIT || r == GZ_CHE_E_FULL ? 0 : r;
}

static int do_add(sim_node_t *x)
{
    uint8_t pre[32];
    pay_t *y = &pays[n_pays];
    int r;
    if (n_pays == MAX_PAY) return 0;
    memset(y, 0, sizeof *y);
    secret_of(n_pays, pre, y->hash);
    y->by_host = x == &S.host;
    if (y->by_host) {
        static const uint32_t top[4] = {60, 600, 2500, 11000};
        y->amount = 1 + rnd(top[rnd(4)]);
    } else {
        y->amount = 1 + rnd((uint32_t)(x->e->p.own_state.member_balance < 4000 ? x->e->p.own_state.member_balance : 4000) + 1);
    }
    n_pays++;   /* first: a crash may come after the send */
    r = sim_call_add(&S, x, y->amount, y->hash, 700 + rnd(3));
    if (r != 0) memset(&pays[--n_pays], 0, sizeof *y);
    else C.offers++;
    C.waits += r == GZ_CHE_E_WAIT;
    return calm(r);
}

/* Fulfil or fail payments offered to x: a random one, or (`all`) every one. A payment once failed is never paid. */
static int do_settle(sim_node_t *x, int all)
{
    gz_che_upd_t log[GZ_CHE_MAX_UPD];
    uint32_t n = x->e->p.n_upd, k;
    int r = 0;
    memcpy(log, x->e->p.upd, sizeof log);
    for (k = 0; k < n && r == 0 && !x->crashed; k++) {
        uint8_t pre[32], h[32];
        pay_t *y;
        if (log[k].kind != GZ_CHE_ADD || log[k].from == x->e->p.role || log[k].refused) continue;
        if (!all && rnd(3)) continue;
        y = pay_of(log[k].hash);
        if (!y) return 99;
        secret_of((uint32_t)(y - pays), pre, h);
        if (y->released || (!y->refused_back && rnd(2))) {
            r = sim_call_fulfill(&S, x, log[k].id, pre);
            if (r == 0) {
                y->released = 1;
                y->amount = log[k].amount;   /* what it was offered for: a hacked host may offer it again for less */
            }
        } else {
            r = sim_call_fail(&S, x, log[k].id);
            if (r == 0) y->refused_back = 1;
        }
        r = calm(r);
        if (!all) break;
    }
    return r;
}

static int deliver(sim_node_t *x)
{
    uint64_t held = S.host.e->p.held_n;
    uint32_t back = S.host.e->p.waiting_revoke;
    uint8_t type;
    int r;
    if (x->in.head == x->in.tail) return 0;
    type = x->in.m[x->in.head % SIM_QUEUE].type;
    r = sim_deliver(&S, x);
    if (type == GZ_CHE_MSG_REFUSED && x == &S.host && r == 0) {
        C.refusals++;
        if (back && !S.host.e->p.waiting_revoke && !S.host.crashed) {   /* a crash before the save undid it */
            C.taken_back++;
            if (S.host.e->p.held_n != held) versions_of_held = 0;
            else C.repeated++;
            versions_of_held++;
        }
    }
    if (type == GZ_CHE_MSG_REESTABLISH && x == &S.host && r == 0 && back && !S.host.e->p.waiting_revoke) C.overtaken++;
    return r;
}

static int recover(void)
{
    int r = 0;
    while (S.host.crashed || S.member.crashed) {
        sim_node_t *side[2] = {&S.host, &S.member};
        uint32_t i;
        for (i = 0; i < 2; i++)
            if (side[i]->crashed) {
                C.restarts++;
                if (!sim_restart(&S, side[i])) return 98;
            }
        S.host.e->cfg.signer.sign_other = S.host.cfg.signer.sign_other;
        if ((r = sim_reconnect_send(&S)) != 0) break;
    }
    return r;
}

/* Until nothing moves, one message or signature at a time, the money judged after each. */
static int quiet(void)
{
    uint32_t guard;
    for (guard = 0; guard < 4000; guard++) {
        const gz_che_persist_t *h = &S.host.e->p, *m = &S.member.e->p;
        int r;
        if (S.host.in.head != S.host.in.tail) r = deliver(&S.host);
        else if (S.member.in.head != S.member.in.tail) r = deliver(&S.member);
        else if (gz_che_pending(S.host.e) && !h->waiting_revoke && h->have_vnonce) r = sim_call_commit(&S, &S.host);
        else if (gz_che_pending(S.member.e) && !m->waiting_revoke && m->have_vnonce) r = sim_call_commit(&S, &S.member);
        else return 0;
        if (r) return r;
        if (!host_moved()) return 97;
        if (nonce_reused) return 96;
        if (host_loses()) return 95;
        if (member_loses()) return 94;
    }
    return -2;
}

static int room(void)
{
    return S.host.n_saves < SIM_MAX_SAVES - 60 && S.member.n_saves < SIM_MAX_SAVES - 60 && S.member.n_pf < SIM_MAX_PF - 12 &&
           S.host.n_sent < SIM_MAX_SAVES - 60 && S.member.n_sent < SIM_MAX_SAVES - 60 && n_pays < MAX_PAY - 4 &&
           n_used < MAX_NONCE - 60;
}

static int bad(const char *who, uint64_t seed, uint32_t step, const char *what, int r)
{
    printf("%s, seed %llu, step %u: %s (%d), failed %d/%d\n", who, (unsigned long long)seed, (unsigned)step, what, r,
           S.host.e->p.failed, S.member.e->p.failed);
    return 0;
}

static void start(uint64_t seed)
{
    uint32_t i;
    R = (seed + 1) * 0x9E3779B97F4A7C15ull;
    for (i = 0; i < 8; i++) rnd(2);
}

/* ---- both honest ---- */

static int honest(uint64_t seed)
{
    sim_node_t *x;
    uint32_t s, burst = 0, turns;
    uint64_t want = 0;
    int r = 0;
    start(seed);
    if (!world(seed)) return bad("honest", seed, 0, "no channel", 0);
    x = &S.host;
    for (s = 0; s < STEPS && room(); s++) {
        uint32_t w = rnd(1000);
        C.steps++;
        if (!burst) {   /* one side runs ahead of the other */
            x = rnd(2) ? &S.host : &S.member;
            burst = 1 + rnd(5);
        }
        burst--;
        if ((seed & 3) == 3 && rnd(12) == 0) S.member.e->env_set = !S.member.e->env_set;
        if (x->crash_at < 0 && rnd(30) == 0) x->crash_at = x->acts + (long)rnd(4);
        if (w < 440) r = deliver(x);
        else if (w < 620) r = calm(sim_call_commit(&S, x));
        else if (w < 800) r = do_add(x);
        else if (w < 955) r = do_settle(x, 0);
        else if (w < 970) {
            r = calm(sim_call_fee(&S, &S.host, 100 + rnd(400)));
            C.fees += r == 0;
        } else if (!S.host.crashed && !S.member.crashed) {
            C.cuts++;
            r = sim_reconnect_send(&S);
        }
        if (S.host.crashed || S.member.crashed) r = recover();
        if (r == GZ_CHE_E_LIMIT) r = 0;   /* the other side's commitment waits (7.4) */
        if (r || S.host.e->p.failed || S.member.e->p.failed) return bad("honest", seed, s, "a channel failed", r);
        if (!host_moved()) return bad("honest", seed, s, "too many versions", 0);
        if (nonce_reused) return bad("honest", seed, s, "a nonce signed twice", 0);
        if (host_loses()) return bad("honest", seed, s, "the host can lose", 0);
        if (member_loses()) return bad("honest", seed, s, "the member can lose", 0);
    }
    S.host.crash_at = S.member.crash_at = -1;
    S.member.e->env_set = 1;
    r = sim_reconnect_send(&S);
    if (r == 0) r = quiet();
    if (r) return bad("honest", seed, s, "does not settle", r);
    if (!same_state(&S.host.e->p.own_state, &S.member.e->p.other_state) ||
        !same_state(&S.member.e->p.own_state, &S.host.e->p.other_state) ||
        !same_state(&S.host.e->p.own_state, &S.member.e->p.own_state) || S.host.e->p.other_n != S.member.e->p.own_n ||
        S.member.e->p.other_n != S.host.e->p.own_n || S.host.e->p.next_id < S.member.e->p.their_next_id ||
        S.member.e->p.next_id != S.host.e->p.their_next_id || gz_che_offer_waits(S.host.e))
        return bad("honest", seed, s, "the sides differ", 0);
    for (turns = 0; turns < 6 && r == 0; turns++) {
        r = do_settle(&S.member, 1);
        if (r == 0) r = do_settle(&S.host, 1);
        if (r == 0) r = quiet();
    }
    if (r) return bad("honest", seed, s, "does not drain", r);
    if (!host_moved() || host_loses() || member_loses()) return bad("honest", seed, s, "a loss at the end", 0);
    for (turns = 0; turns < n_pays; turns++)
        if (pays[turns].released) want += pays[turns].by_host ? pays[turns].amount : (uint64_t)0 - pays[turns].amount;
    if (S.host.e->p.n_upd || S.member.e->p.n_upd || S.host.e->p.own_state.member_balance != want ||
        S.host.e->p.other_state.member_balance != want || S.member.e->p.own_state.member_balance != want ||
        S.member.e->p.other_state.member_balance != want || chan_of(&S.w.member)->own_st.member_balance != want)
        return bad("honest", seed, s, "the money is wrong", (int)S.host.e->p.n_upd);
    return 1;
}

/* ---- a hacked host: its program changes its own state and what it sends; its signer signs and completes anything ---- */

static int any_sign(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                    const uint8_t vn[66], gz_che_signed_t *out)
{
    sg_ch_t *ch = chan_of((chw_party_t *)c);
    (void)paid;
    (void)n_paid;
    if (!ch) return -1;   /* no channel bound after its own tampering */
    ch->capacity = GZ_CH_MAX_AMOUNT * 2;
    ch->have_prev = 1;
    ch->other_st = *st;
    ch->own_st = *st;
    return simp_sign_other(c, st, n, NULL, 0, vn, out);
}

static int any_complete(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                        const uint8_t psig[98], uint8_t sig[64], uint8_t txid[32])
{
    sg_ch_t *ch = chan_of((chw_party_t *)c);
    (void)paid;
    (void)n_paid;
    if (!ch) return -1;   /* no channel bound after its own tampering */
    ch->capacity = GZ_CH_MAX_AMOUNT * 2;
    ch->own_st = *st;
    ch->other_st = *st;
    return simp_complete(c, st, n, NULL, 0, psig, sig, txid);
}

static void drop_at(gz_che_persist_t *p, uint32_t k)
{
    memmove(&p->upd[k], &p->upd[k + 1], (p->n_upd - k - 1) * sizeof p->upd[0]);
    p->n_upd--;
}

/* A message on its way to `x`, altered or doubled by the peer that sent it. */
static void forge_message(sim_node_t *x)
{
    sim_q_t *q = &x->in;
    gz_che_msg_t *m = &q->m[q->head % SIM_QUEUE], copy;
    if (q->head == q->tail) return;
    C.forged++;
    switch (rnd(7)) {
    case 0: m->amount += 1 + rnd(3000); break;
    case 1: m->id = rnd(8); break;
    case 2: m->id += 1 + rnd(3); break;
    case 3: m->type = GZ_CHE_MSG_FAIL; break;
    case 4: m->type = GZ_CHE_MSG_REFUSED; m->id = rnd(8); break;
    case 5: m->id = m->id ? m->id - 1 : 0; break;
    default:
        copy = *m;
        if (q->tail - q->head < SIM_QUEUE - 8) q->m[q->tail++ % SIM_QUEUE] = copy;
    }
}

static int hacked_host(uint64_t seed)
{
    uint32_t s;
    start(seed);
    if (!world(seed)) return bad("host", seed, 0, "no channel", 0);
    S.host.e->cfg.signer.sign_other = any_sign;
    S.host.e->cfg.signer.complete = any_complete;
    for (s = 0; s < STEPS && room(); s++) {
        sim_node_t *x = rnd(2) ? &S.host : &S.member;
        gz_che_persist_t *p = &S.host.e->p;
        uint32_t w = rnd(1000), k = p->n_upd ? rnd(p->n_upd) : 0;
        C.steps++;
        if ((seed & 3) == 3 && rnd(12) == 0) S.member.e->env_set = !S.member.e->env_set;
        if (S.member.crash_at < 0 && rnd(40) == 0) S.member.crash_at = S.member.acts + (long)rnd(4);
        if (w < 460) {
            if (x == &S.member && rnd(40) == 0) forge_message(x);
            (void)deliver(x);
        } else if (w < 640) (void)sim_call_commit(&S, x);
        else if (w < 790) (void)do_add(x);
        else if (w < 930) (void)do_settle(x, 0);
        else if (w < 950) {
            C.cuts++;
            (void)sim_reconnect_send(&S);
        } else {
            C.forged++;
            switch (rnd(12)) {
            case 0: p->member_base -= p->member_base ? 1 + rnd((uint32_t)p->member_base) : 0; break;
            case 1: p->member_base += 1 + rnd(5000); break;
            case 2: if (p->n_upd) p->upd[k].amount = 1 + rnd(9000); break;
            case 3: if (p->n_upd && p->upd[k].kind == GZ_CHE_FULFILL) p->upd[k].kind = GZ_CHE_FAIL; break;
            case 4: if (p->n_upd) drop_at(p, k); break;
            case 5: if (p->n_upd) p->upd[k].refused = 1; break;
            case 6: p->waiting_revoke = 0; p->have_vnonce = 1; break;
            case 7: if (p->n_upd) p->upd[k].m_ack = p->upd[k].o_ack = 1; break;
            case 8: p->held_n = GZ_CHE_NONE; break;                              /* offers on, forgets what it holds */
            case 9: p->next_id = rnd(6); break;                                  /* old ids again */
            case 10: p->next_id += rnd(1000); break;                             /* gaps */
            default:                                                              /* a refused payment put in again */
                if (p->n_upd) p->upd[k].refused = p->upd[k].o_sig = p->upd[k].held_var = 0;
            }
        }
        while (S.member.crashed) {   /* the member comes back from what it saved; the host answers as it likes */
            C.restarts++;
            if (!sim_restart(&S, &S.member)) return bad("host", seed, s, "the member does not restart", 0);
            (void)sim_reconnect_send(&S);
        }
        S.host.e->p.failed = S.host.e->p.stopped = 0;
        if (nonce_reused) return bad("host", seed, s, "a member nonce signed twice", 0);
        if (member_loses()) return bad("host", seed, s, "the member can lose", 0);
        if (S.member.e->p.failed || S.member.e->p.stopped) {
            C.stopped++;
            break;
        }
    }
    return 1;
}

/* ---- a hacked member: it refuses what it took, answers for commitments it lacks, forgets and repeats; its signer signs
 * and completes anything. The host is judged against every version it ever signed and holds no revocation of, whether or
 * not this member would think of publishing it. ---- */

static int hacked_member(uint64_t seed)
{
    uint32_t s;
    start(seed);
    if (!world(seed)) return bad("member", seed, 0, "no channel", 0);
    S.member.e->cfg.signer.sign_other = any_sign;
    S.member.e->cfg.signer.complete = any_complete;
    for (s = 0; s < STEPS && room(); s++) {
        sim_node_t *x = rnd(2) ? &S.host : &S.member;
        gz_che_persist_t *p = &S.member.e->p;
        uint32_t w = rnd(1000), k = p->n_upd ? rnd(p->n_upd) : 0;
        int r;
        C.steps++;
        if (S.host.crash_at < 0 && rnd(40) == 0) S.host.crash_at = S.host.acts + (long)rnd(4);
        if (w < 460) {
            if (x == &S.host && rnd(60) == 0) forge_message(x);
            (void)deliver(x);
        } else if (w < 640) (void)sim_call_commit(&S, x);
        else if (w < 790) (void)do_add(x);
        else if (w < 910) (void)do_settle(x, 0);
        else if (w < 930) {
            C.cuts++;
            (void)sim_reconnect_send(&S);
        } else if (w < 975) {   /* a payment of the host's refused after all, taken or not, completed or not */
            gz_che_msg_t m;
            sim_q_t *q = &S.host.in;
            if (!p->n_upd || p->upd[k].kind != GZ_CHE_ADD || p->upd[k].from != GZ_CH_SIDE_HOST) continue;
            memset(&m, 0, sizeof m);
            m.type = GZ_CHE_MSG_REFUSED;
            m.id = p->upd[k].id;
            m.amount = GZ_CHE_WHY_BUDGET;
            C.forged++;
            if (q->tail - q->head < SIM_QUEUE - 8) q->m[q->tail++ % SIM_QUEUE] = m;
            p->upd[k].refused = 1;
            p->crossed = (uint8_t)(p->crossed + 1);
        } else {
            C.forged++;
            switch (rnd(7)) {
            case 0: p->member_base += 1 + rnd(5000); break;
            case 1: if (p->n_upd) drop_at(p, k); break;
            case 2: if (p->n_upd) p->upd[k].refused = 0; break;
            case 3: p->crossed = 9; break;
            case 4: if (p->n_upd) p->upd[k].m_ack = p->upd[k].o_ack = p->upd[k].m_sig = p->upd[k].o_sig = 1; break;
            case 5: if (S.member.n_saves > 3 && !S.member.crashed) (void)sim_rollback(&S, &S.member, S.member.n_saves - 1);
                    S.member.e->cfg.signer.sign_other = any_sign;
                    S.member.e->cfg.signer.complete = any_complete;
                    break;                                                        /* it claims to lack a commitment */
            default: p->waiting_revoke = 0;
            }
        }
        S.member.e->p.failed = S.member.e->p.stopped = 0;
        if (S.host.crashed) {
            r = recover();
            if (r == 98) return bad("member", seed, s, "the host does not restart", r);
            if (S.host.crashed) S.host.crashed = 0;
        }
        nonce_reused = 0;   /* its own */
        if (!host_moved()) break;   /* as many versions as this member liked: judged up to here */
        if (host_loses()) return bad("member", seed, s, "the host can lose", 0);
        if (S.host.e->p.failed || S.host.e->p.stopped) {
            C.stopped++;
            break;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    uint64_t from, to, i, good = 0;
    int (*one)(uint64_t) = NULL;
    if (argc == 4 && strcmp(argv[1], "honest") == 0) one = honest;
    if (argc == 4 && strcmp(argv[1], "host") == 0) one = hacked_host;
    if (argc == 4 && strcmp(argv[1], "member") == 0) one = hacked_member;
    if (!one) {
        printf("usage: test_refusal_histories honest|host|member FROM TO\n");
        return 2;
    }
    from = strtoull(argv[2], NULL, 10);
    to = strtoull(argv[3], NULL, 10);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    for (i = from; i < to; i++) {
        int ok = one(i);
        CHECK(ok);
        good += (uint64_t)ok;
        sim_free(&S);
    }
    CHECK(to > from && (to - from < 50 || (C.refusals > 0 && C.taken_back > 0)));   /* they met what they are for */
    if (one == honest) CHECK(C.most <= GZ_CHE_MAX_EACH_WAY);
    if (one == honest && from <= 458 && to > 458) CHECK(C.overtaken > 0);   /* seed 458 meets an overtaken version */
    if (to - from >= 50) CHECK(C.waits > 0 && C.restarts > 0 && C.cuts > 0);
    printf("%s: %llu of %llu histories good, %llu steps, %llu offers, %llu waits, %llu refusals, %llu versions taken back "
           "(%llu of a number already held, at most %llu of one), %llu more at a reconnection, %llu restarts, %llu lost connections, %llu fee changes, "
           "%llu forgeries, %llu stopped by the honest side\n",
           argv[1], (unsigned long long)good, (unsigned long long)(to - from), (unsigned long long)C.steps,
           (unsigned long long)C.offers, (unsigned long long)C.waits, (unsigned long long)C.refusals,
           (unsigned long long)C.taken_back, (unsigned long long)C.repeated, (unsigned long long)C.most, (unsigned long long)C.overtaken,
           (unsigned long long)C.restarts, (unsigned long long)C.cuts, (unsigned long long)C.fees,
           (unsigned long long)C.forged, (unsigned long long)C.stopped);
    secp256k1_context_destroy(ctx);
    return check_done();
}
