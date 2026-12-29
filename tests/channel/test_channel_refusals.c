/* A refused payment never closes an honest channel (spec/channel.md 7.4, 12.1; rule 38, REFUSE_OPEN): the four ways it
 * did, each a fixed history of two honest engines over their signers, that history cut or crashed at every message and
 * action, and what a cheating peer tries with the same rules. Built with the rule off too (test_channel_refusals_off38):
 * there every path must close the channel, and the host must lose the payment a taken-back version lacks or holds.
 * The random histories are signer/tests/test_refusal_histories.c. */
#include "../check.h"
#include "ch_world.h"
#include "gazpacho/channel_rules.h"
#include "sim_channel.h"

#define BASE 50000u     /* the member's balance before each history */
#define SMALL 5000u     /* a payment the member takes */
#define LARGE 70000u    /* one it refuses: above its in-flight cap (L4) */
#define ON GZ_CH_RULE(GZ_CH_RULE_REFUSE_OPEN)

static secp256k1_context *ctx;
static sim_t S;
static uint32_t tag;                    /* every payment's own secret */
static uint64_t paid_in, paid_out;      /* what the histories settled, sat */
static uint8_t first_hash[32];   /* the member's payment F fulfilled */
static int first_paid;

static void secret_of(uint32_t t, uint8_t pre[32], uint8_t h[32])
{
    memset(pre, 0x52, 32);
    memcpy(pre, &t, sizeof t);
    gz_ch_sha256(pre, 32, h);
}

/* The secret of a payment by its hash: every tag tried. */
static int secret_for(const uint8_t h[32], uint8_t pre[32])
{
    uint32_t t;
    uint8_t x[32];
    for (t = 1; t <= tag; t++) {
        secret_of(t, pre, x);
        if (memcmp(x, h, 32) == 0) return 1;
    }
    return 0;
}

static int alive(void) { return !S.host.e->p.failed && !S.member.e->p.failed && !S.host.e->p.stopped && !S.member.e->p.stopped; }

static const gz_che_upd_t *add_in(const sim_node_t *nd, gz_ch_side_t from, uint64_t id)
{
    uint32_t i;
    for (i = 0; i < nd->e->p.n_upd; i++) {
        const gz_che_upd_t *u = &nd->e->p.upd[i];
        if (u->kind == GZ_CHE_ADD && u->from == (uint8_t)from && u->id == id) return u;
    }
    return NULL;
}

/* An open channel, the member holding BASE, nothing pending. */
static void begin(void)
{
    uint8_t pre[32], h[32];
    tag = 1;
    paid_in = paid_out = 0;
    CHECK(sim_init(&S, ctx, 1, 1));
    S.member.e->cfg.max_in_flight = S.member.cfg.max_in_flight = 60000;   /* L4 */
    CHECK(sim_open(&S));
    secret_of(tag, pre, h);
    CHECK(sim_call_add(&S, &S.host, BASE, h, 700) == GZ_CHE_OK && sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK && sim_sync(&S) == 0);
    paid_in = BASE;
    first_paid = 0;
    CHECK(alive() && S.host.e->p.n_upd == 0 && S.member.e->p.n_upd == 0);
}

static int offer(sim_node_t *nd, uint64_t amount)
{
    uint8_t pre[32], h[32];
    int r;
    secret_of(++tag, pre, h);
    r = sim_call_add(&S, nd, amount, h, 700);
    if (r != GZ_CHE_E_WAIT) return r;
    /* the host waits (7.4): the member answers, and the offer is made then */
    if ((r = sim_sync(&S)) != 0) return r;
    return sim_call_add(&S, nd, amount, h, 700);
}

/* Both processes back up after a crash, and a new connection. */
static int recover(void)
{
    int turns;
    for (turns = 0; turns < 8; turns++) {
        if (S.host.crashed && !sim_restart(&S, &S.host)) return 0;
        if (S.member.crashed && !sim_restart(&S, &S.member)) return 0;
        if (sim_reconnect_send(&S) != 0) return 0;
        if (!S.host.crashed && !S.member.crashed) return 1;
    }
    return 0;
}

/* The member's payment is paid: once, also when a crash undid the first fulfil. */
static void count_out(const gz_che_upd_t *u)
{
    if (first_paid && memcmp(first_hash, u->hash, 32) == 0) return;
    paid_out += u->amount;
}

static int fulfil_first(void)
{
    uint8_t pre[32];
    uint32_t i;
    for (i = 0; i < S.host.e->p.n_upd; i++) {
        gz_che_upd_t u = S.host.e->p.upd[i];
        if (u.kind != GZ_CHE_ADD || u.from != GZ_CH_SIDE_MEMBER || !secret_for(u.hash, pre)) continue;
        count_out(&u);
        memcpy(first_hash, u.hash, 32);
        first_paid = 1;
        return sim_call_fulfill(&S, &S.host, u.id, pre);
    }
    return -1;
}

/* One letter each: R, A the host offers a payment the member refuses, takes; M the member pays; c, C the host, the
 * member signs; h, m the host, the member reads one message; x a new connection; r the host restarts; e, E the
 * member's view of the chain is gone, is back (without it, it refuses every payment); F the host gives the secret of
 * the member's first payment; . both run
 * until nothing moves. With cut_at >= 0 the connection is lost before that letter and the history ends there; a crash
 * set on a side ends it too. 0 when a side failed the channel. */
static int play(const char *s, int cut_at)
{
    int i, r;
    for (i = 0; s[i] && alive(); i++) {
        if (i == cut_at) return recover() && alive();
        r = 0;
        switch (s[i]) {
        case 'R': r = offer(&S.host, LARGE); break;
        case 'A': r = offer(&S.host, SMALL); break;
        case 'M': r = offer(&S.member, SMALL); break;
        case 'c': r = sim_call_commit(&S, &S.host); break;
        case 'C': r = sim_call_commit(&S, &S.member); break;
        case 'h': r = sim_deliver(&S, &S.host); break;
        case 'm': r = sim_deliver(&S, &S.member); break;
        case 'x': r = sim_reconnect_send(&S); break;
        case 'r': S.host.crashed = 1; break;
        case 'e': S.member.e->env_set = 0; break;
        case 'F': r = fulfil_first(); break;
        case 'E': S.member.e->env_set = 1; break;
        case '.': r = sim_sync(&S); break;
        default: r = -99; break;
        }
        if (S.host.crashed || S.member.crashed) {
            if (!recover()) return 0;
            if (s[i] != 'r') return alive();   /* a crash of the sweep: the rest of the letters no longer fits */
            continue;
        }
        /* a letter that has nothing to do (no message, nothing to sign) does nothing */
        if (r > 0 && r != GZ_CHE_E_STATE) return 0;
    }
    return alive();
}

/* What is left settles: every payment that stands is fulfilled, a new one is paid, and both sides hold the same. */
static int settles(void)
{
    uint32_t i, turns;
    uint64_t want;
    S.member.e->env_set = 1;
    S.host.crash_at = S.member.crash_at = -1;
    if (sim_sync(&S) != 0 || !alive()) return 0;
    for (turns = 0; turns < 2; turns++) {
        sim_node_t *side[2] = {&S.member, &S.host};
        uint32_t k;
        for (k = 0; k < 2; k++)
            for (i = 0; i < side[k]->e->p.n_upd; i++) {
                gz_che_upd_t u = side[k]->e->p.upd[i];
                uint8_t pre[32];
                if (u.kind != GZ_CHE_ADD || u.from == side[k]->e->p.role) continue;
                if (u.refused || !secret_for(u.hash, pre)) return 0;
                if (sim_call_fulfill(&S, side[k], u.id, pre) != GZ_CHE_OK) return 0;
                if (k == 0) paid_in += u.amount;
                else count_out(&u);
            }
        if (sim_sync(&S) != 0 || !alive() || S.host.e->p.n_upd || S.member.e->p.n_upd) return 0;
        if (turns == 0 && (offer(&S.host, SMALL) != GZ_CHE_OK || sim_sync(&S) != 0)) return 0;
    }
    want = paid_in - paid_out;
    return !gz_che_offer_waits(S.host.e) && S.host.e->p.own_state.member_balance == want &&
           S.host.e->p.other_state.member_balance == want && S.member.e->p.own_state.member_balance == want &&
           S.member.e->p.other_state.member_balance == want && S.host.e->p.other_n == S.member.e->p.own_n &&
           S.member.e->p.other_n == S.host.e->p.own_n && S.host.e->p.next_id == S.member.e->p.their_next_id;
}

/* ---- the paths ---- */

static const struct {
    const char *name, *play;
} PATHS[] = {
    {"(a) two refused payments, one after the other", "RcmmhRcmmhA"},
    {"(a) two refused in one signed batch, the refusals apart", "RARcmmmmhchc"},
    {"(a) six refused payments in a row", "RcmmhRcmmhRcmmhRcmmhRcmmhRcmmh"},
    {"(a) four refused in one signed batch, one at a time", "RRRRcmmmmmhchchchc"},
    {"(b) a refusal lost, the payment never signed", "Rmx.A"},
    {"(b) a refusal lost, the payment signed", "RAcmmmx.A"},
    {"(b) the host restarts after a refusal", "RmhrA"},
    {"(c) a version taken back, the connection lost before the next", "ARcmmmhx.A"},
    {"(c) a gap in the payments sent again", "ARmmhAcx"},
    {"(c) a gap read, then the host back at its last save", "RmhAmrA"},
    {"(d) two refusals lost, the commitment sent again", "RRAcmmmmxhmmmmmhchc"},
    {"(d) a refusal lost, the commitment overtaken by the member's payment", "MCeAcmmhhmEx"},
    {"(d) the same, and refused again", "MCeAcmmhhmx.E"},
    {"(d) the same with a fulfil of the host's in the version", "M.MCFeAcmmmhhmEx"},
};
#define N_PATHS (sizeof PATHS / sizeof PATHS[0])

static void test_paths(void)
{
    size_t i;
    for (i = 0; i < N_PATHS; i++) {
        int ok;
        begin();
        ok = play(PATHS[i].play, -1) && settles();
        if (ok != ON) printf("path %s: %s\n", PATHS[i].name, ok ? "open" : "closed");
        /* Kills chr-id-exact, chr-count-flag, chr-count-any-refused, chr-one-version, chr-floor-raised,
         * chr-not-overtaken, chr-overtaken-fulfil */
        CHECK(ok == ON);
        if (!ON && alive()) printf("path %s: open, but unsettled\n", PATHS[i].name);
        CHECK(ON || !alive());   /* the loss is the closed channel itself */
        sim_free(&S);
    }
}

/* 70 refusals on one connection, nothing signed: the member keeps none of them. */
static void test_many_refused(void)
{
    uint32_t i;
    int ok = 1;
    begin();
    for (i = 0; i < 70 && ok; i++) {
        ok = play("Rmh", -1);
        if (ON) CHECK(S.member.e->p.n_upd == 0 && S.host.e->p.n_upd == 0);   /* Kills chr-refused-kept */
    }
    ok = ok && play("x", -1) && settles();
    CHECK(ok == ON);
    sim_free(&S);
}

#if GZ_CH_RULE_OFF == 0
/* Each path with the connection lost before every letter, and with each side crashed before each of its actions. */
static void test_paths_broken(uint32_t part, uint32_t parts)
{
    size_t i;
    uint32_t runs = 0;
    for (i = 0; i < N_PATHS; i++) {
        int cut, n = (int)strlen(PATHS[i].play), who;
        if (i % parts != part) continue;
        for (cut = 0; cut <= n; cut++) {
            char s[64];
            snprintf(s, sizeof s, "%s.", PATHS[i].play);
            begin();
            if (!(play(s, cut) && settles())) {
                printf("path %s, cut at %d\n", PATHS[i].name, cut);
                CHECK(0);
            }
            sim_free(&S);
            runs++;
        }
        for (who = 0; who < 2; who++) {
            long at;
            int hit = 1;
            for (at = 0; hit && at < 200; at++) {
                sim_node_t *nd = who ? &S.member : &S.host;
                int ok;
                begin();
                nd->crash_at = nd->acts + at;
                ok = play(PATHS[i].play, -1) && (sim_sync(&S) == 0 || S.host.crashed || S.member.crashed);
                if (S.host.crashed || S.member.crashed) ok = recover();
                hit = nd->crash_at < 0;
                ok = ok && settles();
                if (!ok) {
                    printf("path %s, %s crashed at %ld\n", PATHS[i].name, who ? "member" : "host", at);
                    CHECK(0);
                }
                sim_free(&S);
                runs++;
            }
            CHECK(!hit);   /* the sweep went past the path's last action */
        }
    }
    CHECK(runs > 20 * (uint32_t)N_PATHS / parts);
    printf("paths cut or crashed: %u runs\n", (unsigned)runs);
}

/* ---- the rule, piece by piece ---- */

static int inject(sim_node_t *nd, const gz_che_msg_t *m)
{
    gz_che_err_t r = gz_che_recv(nd->e, m, &S.out);
    if (r == GZ_CHE_OK) sim_run(&S, nd);
    return (int)r;
}

/* A refused payment on an idle channel: the host waits with offers, signs n without it, then n + 1 with nothing new,
 * and offers again once n is revoked. The payment leaves its log only then. */
static void test_closing_round(void)
{
    uint8_t pre[32], h[32];
    uint64_t n, id;
    begin();
    n = S.member.e->p.own_n + 1;
    id = S.host.e->p.next_id;
    CHECK(!gz_che_offer_waits(S.host.e) && !gz_che_pending(S.host.e));
    CHECK(play("Rcmmh", -1));
    CHECK(S.host.e->p.held_n == n && gz_che_offer_waits(S.host.e) && gz_che_pending(S.host.e));   /* Kills chr-no-closing-round */
    secret_of(99, pre, h);
    CHECK(sim_call_add(&S, &S.host, SMALL, h, 700) == GZ_CHE_E_WAIT && S.out.n == 0 && S.host.e->p.next_id == id + 1);   /* Kills chr-offers-on */
    CHECK(!gz_che_offer_waits(S.member.e) && !gz_che_offer_waits(NULL));
    CHECK(sim_call_commit(&S, &S.host) == GZ_CHE_OK && sim_settle(&S) == 0);
    /* n complete, n - 1 revoked: still held, still waiting */
    CHECK(S.member.e->p.own_n == n && S.host.e->p.other_revoked == n - 1 && gz_che_held(S.host.e, id));
    CHECK(sim_call_add(&S, &S.host, SMALL, h, 700) == GZ_CHE_E_WAIT && gz_che_pending(S.host.e));
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.own_n == n + 1 && S.host.e->p.other_revoked == n && !add_in(&S.host, GZ_CH_SIDE_HOST, id));
    CHECK(!gz_che_offer_waits(S.host.e) && !gz_che_pending(S.host.e));   /* two rounds, no more */
    CHECK(settles());
    sim_free(&S);
}

/* Four versions of one number: every refused payment stays in the host's log until that number is revoked, though the
 * marks of the later versions come after the first's; the version kept is the first. */
static void test_versions_of_one_number(void)
{
    uint64_t n, id, k;
    uint8_t first[32];
    begin();
    n = S.member.e->p.own_n + 1;
    id = S.host.e->p.next_id;
    CHECK(play("RRRRc", -1));
    memcpy(first, S.host.e->p.other_txid, 32);
    CHECK(play("mmmmmhchchchc", -1));
    CHECK(S.host.e->p.held_n == n && memcmp(S.host.e->p.held_txid, first, 32) == 0 && S.host.e->p.held_state.n_htlcs == 4);
    for (k = 0; k < 4; k++) CHECK(gz_che_held(S.host.e, id + k));   /* Kills chr-marks-cleared */
    CHECK(play("mmmm", -1));   /* v2 to v4 ignored, v5 completes n: n - 1 is revoked */
    CHECK(S.member.e->p.own_n == n && play("h", -1) && S.host.e->p.other_revoked == n - 1);
    for (k = 0; k < 4; k++) CHECK(gz_che_held(S.host.e, id + k));
    CHECK(settles());
    sim_free(&S);
}

/* ---- a cheating host against the member ---- */

static gz_che_msg_t add_msg(uint64_t id, uint64_t amount)
{
    gz_che_msg_t m;
    uint8_t pre[32];
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_ADD;
    m.id = id;
    m.amount = amount;
    m.cltv = 700;
    secret_of(++tag, pre, m.hash);
    return m;
}

static void test_host_ids(void)
{
    static const struct {
        int64_t from_next;      /* the id, from the one expected; INT64_MAX: `id` as it is */
        uint64_t id;
        int ok;
    } T[] = {
        {0, 0, 1}, {1, 0, 1}, {1000, 0, 1},              /* a gap is no breach */
        {-1, 0, 0},                                      /* the id of a payment already committed and gone from the
                                                          * log; Kills chr-id-below */
        {INT64_MAX, GZ_CHE_MAX_ID, 1},                   /* Kills chr-id-bound-low */
        {INT64_MAX, GZ_CHE_MAX_ID + 1, 0},               /* Kills chr-id-unbounded */
        {INT64_MAX, UINT64_MAX, 0},
    };
    size_t i;
    for (i = 0; i < sizeof T / sizeof T[0]; i++) {
        gz_che_msg_t m;
        uint64_t next;
        begin();
        next = S.member.e->p.their_next_id;
        CHECK(next == 1);   /* Kills chr-floor-kept, chr-floor-low */
        m = add_msg(T[i].from_next == INT64_MAX ? T[i].id : next + (uint64_t)T[i].from_next, SMALL);
        CHECK(inject(&S.member, &m) == (T[i].ok ? GZ_CHE_OK : GZ_CHE_E_FAILED));
        CHECK(S.member.e->p.failed == !T[i].ok);
        if (T[i].ok) {
            CHECK(S.member.e->p.their_next_id == next);   /* a floor: raised by a completed commitment only */
            CHECK(inject(&S.member, &m) == GZ_CHE_E_FAILED);   /* the same id twice on a connection; Kills chr-id-repeat */
        }
        sim_free(&S);
    }
    /* a completed id never comes again after a reconnection, also when a refused one follows it */
    begin();
    CHECK(play("ARcmmmh.", -1) && alive());
    CHECK(S.member.e->p.own_state.n_htlcs == 1 && play("x", -1) && play("hm", -1));
    {
        gz_che_msg_t m = add_msg(1, SMALL);
        CHECK(S.member.e->p.their_next_id > 1 && inject(&S.member, &m) == GZ_CHE_E_FAILED);
    }
    sim_free(&S);
    /* the member's own payments do not raise the floor */
    begin();
    CHECK(play("M.M.M.A.", -1) && S.member.e->p.their_next_id == 2);   /* Kills chr-floor-own */
    sim_free(&S);
    /* a log saved before rule 38: it holds the refused payment, and the id expected next is above it */
    begin();
    {
        gz_che_upd_t *u = &S.member.e->p.upd[0];
        gz_che_msg_t m = add_msg(1, LARGE);
        CHECK(S.member.e->p.n_upd == 0 && S.member.e->p.their_next_id == 1);
        u->kind = GZ_CHE_ADD;
        u->from = GZ_CH_SIDE_HOST;
        u->id = m.id;
        u->amount = m.amount;
        u->cltv = m.cltv;
        memcpy(u->hash, m.hash, 32);
        u->refused = 1;
        S.member.e->p.n_upd = 1;
        S.member.e->p.their_next_id = 2;
        CHECK(play("x.A", -1) && settles());   /* Kills chr-rewind-past */
    }
    sim_free(&S);
    /* the member's own ids have no gap */
    begin();
    {
        gz_che_msg_t m = add_msg(S.host.e->p.their_next_id + 1, SMALL);
        CHECK(inject(&S.host, &m) == GZ_CHE_E_FAILED);   /* Kills chr-gap-both-ways */
    }
    sim_free(&S);
}

/* One signature that does not verify is ignored for each refusal, none more; a completed commitment and a reconnection
 * clear what is left. Nothing is signed or revoked for an ignored one. */
static void test_count(void)
{
    gz_che_msg_t bad;
    uint32_t sent;
    memset(&bad, 0, sizeof bad);
    bad.type = GZ_CHE_MSG_COMMIT;
    begin();
    CHECK(inject(&S.member, &bad) == GZ_CHE_E_FAILED);   /* no refusal: none */
    sim_free(&S);
    begin();
    CHECK(play("RRmm", -1));
    sent = S.member.n_sent;
    CHECK(inject(&S.member, &bad) == GZ_CHE_OK && inject(&S.member, &bad) == GZ_CHE_OK && S.member.n_sent == sent);
    CHECK(inject(&S.member, &bad) == GZ_CHE_E_FAILED);   /* Kills chr-count-not-spent */
    sim_free(&S);
    begin();
    CHECK(play("RAmhmcm", -1) && S.member.e->p.own_state.n_htlcs == 1);
    CHECK(inject(&S.member, &bad) == GZ_CHE_E_FAILED);   /* cleared at the completed commitment */
    sim_free(&S);
    begin();
    CHECK(play("Rmxhm", -1) && inject(&S.member, &bad) == GZ_CHE_E_FAILED);   /* and at the reconnection */
    sim_free(&S);
}

static int limit_complete(void *c, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                          const uint8_t psig[98], uint8_t sig[64], uint8_t txid[32])
{
    (void)c, (void)st, (void)n, (void)paid, (void)n_paid, (void)psig, (void)sig, (void)txid;
    return GZ_CHE_SIGNER_LIMIT;
}

/* The member's signer refuses a commitment for a limit: every payment new in it is refused, and that commitment uses one
 * of the counts. The host may have taken a version back for each of the others only. */
static void test_count_signer_limit(void)
{
    uint32_t k;
    for (k = 1; k <= 2; k++) {
        gz_che_msg_t bad;
        memset(&bad, 0, sizeof bad);
        bad.type = GZ_CHE_MSG_COMMIT;
        begin();
        S.member.e->cfg.signer.complete = limit_complete;
        CHECK(play(k == 1 ? "Acmm" : "AAcmmm", -1) && S.member.e->p.own_state.n_htlcs == 0);
        CHECK(S.host.in.tail - S.host.in.head == k);   /* the refusals */
        if (k == 2) CHECK(inject(&S.member, &bad) == GZ_CHE_OK);
        CHECK(inject(&S.member, &bad) == GZ_CHE_E_FAILED);   /* Kills chr-count-own-commit */
        sim_free(&S);
    }
}

/* ---- a cheating member against the host ---- */

/* A refusal of anything but a payment in the latest unanswered version fails the channel. */
static void test_member_refusals(void)
{
    gz_che_msg_t m;
    uint64_t id;
    memset(&m, 0, sizeof m);
    m.type = GZ_CHE_MSG_REFUSED;
    m.amount = GZ_CHE_WHY_BUDGET;
    begin();
    m.id = S.host.e->p.next_id;   /* never offered */
    CHECK(inject(&S.host, &m) == GZ_CHE_E_FAILED);
    sim_free(&S);
    begin();
    m.id = id = S.host.e->p.next_id;
    CHECK(play("Rcmmh", -1) && inject(&S.host, &m) == GZ_CHE_E_FAILED);   /* refused twice */
    CHECK(gz_che_held(S.host.e, id));                                       /* kept all the same */
    sim_free(&S);
    begin();
    m.id = S.host.e->p.next_id;
    CHECK(play("A.", -1) && inject(&S.host, &m) == GZ_CHE_E_FAILED);      /* taken, n - 1 revoked, then refused */
    sim_free(&S);
    /* another number than the one held: only a host that offers meanwhile (one saved before rule 38) can get here */
    begin();
    CHECK(play("Rcmmhcmh", -1) && S.host.e->p.other_revoked == S.host.e->p.held_n - 1);
    {
        uint64_t held = S.host.e->p.held_n;
        S.host.e->p.held_n = GZ_CHE_NONE;
        m.id = S.host.e->p.next_id;
        CHECK(play("Rc", -1));
        S.host.e->p.held_n = held;
        CHECK(S.host.e->p.other_n == held + 1 && inject(&S.host, &m) == GZ_CHE_E_FAILED);   /* Kills chr-any-number */
        CHECK(gz_che_held(S.host.e, m.id - 1) && add_in(&S.host, GZ_CH_SIDE_HOST, m.id));
    }
    sim_free(&S);
}

/* A version overtaken (12.1): taken back at the reconnection and saved so before anything is sent; every other time the
 * same commitment is sent again. */
static void test_overtaken(void)
{
    uint8_t txid[32];
    uint64_t n;
    begin();
    n = S.member.e->p.own_n + 1;
    CHECK(play("MCeAcmmhhmEx", -1));
    memcpy(txid, S.host.e->p.other_txid, 32);
    CHECK(play("h", -1));
    CHECK(S.host.e->p.held_n == n && memcmp(S.host.e->p.held_txid, txid, 32) == 0 && S.host.e->p.other_n == n - 1);
    CHECK(S.host.saves[S.host.n_saves - 1].records & GZ_CHE_REC_S1);   /* Kills chr-overtaken-unsaved */
    CHECK(gz_che_pending(S.host.e) && settles());
    sim_free(&S);
    /* the version and the revocation after it both lost: the same two again, in their order */
    begin();
    CHECK(play("MCAchhx", -1));
    memcpy(txid, S.host.e->p.other_txid, 32);
    CHECK(play("h", -1) && S.host.e->p.held_n == GZ_CHE_NONE);   /* Kills chr-overtaken-early */
    CHECK(memcmp(S.host.e->p.other_txid, txid, 32) == 0 && settles());
    sim_free(&S);
}

/* The member's four payments, failed back by the host in the versions after the first: the member sees them gone from both
 * commitments and pays again, while the host still keeps them (n is not revoked). They hold no slot of the four then. */
static void test_slot_free(void)
{
    uint32_t i;
    int again = 0;
    begin();
    CHECK(play("M.M.M.M.", -1) && gz_che_pending_way(S.host.e, GZ_CH_SIDE_MEMBER) == 4);
    CHECK(play("Rc", -1));
    for (i = 0; i < 4; i++) CHECK(sim_call_fail(&S, &S.host, i) == GZ_CHE_OK);
    for (i = 0; i < 80 && alive(); i++) {
        if (!again && gz_che_pending_way(S.member.e, GZ_CH_SIDE_MEMBER) == 0) {
            again = 1;
            CHECK(gz_che_offer_waits(S.host.e) && add_in(&S.host, GZ_CH_SIDE_MEMBER, 0));
            CHECK(offer(&S.member, SMALL) == GZ_CHE_OK);
        }
        if (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == 0);   /* Kills chr-slot-kept */
        else if (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == 0);
        else if (gz_che_pending(S.host.e) && !S.host.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.host) == 0);
        else if (gz_che_pending(S.member.e) && !S.member.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.member) == 0);
        else break;
    }
    CHECK(again && settles());
    sim_free(&S);
}
#endif

/* The member's own payment, in the second version of n and not in the first. The first is still good for the member
 * until it revokes n, and pays it as if it had never paid: the host does not call the payment irrevocable (so forwards
 * nothing) before then. */
static void test_payment_a_version_lacks(void)
{
    gz_ch_state_t v1;
    gz_che_msg_t cs;
    uint8_t sig[64], txid[32];
    uint64_t n;
    int i;
    begin();
    n = S.member.e->p.own_n + 1;
    CHECK(play("Rc", -1));
    v1 = S.host.e->p.other_state;
    cs = S.host.sent[S.host.n_sent - 1];
    CHECK(play("MCmmhhh", -1));   /* the member pays and signs, then reads and refuses; the host reads all three */
    CHECK(S.host.e->p.other_n == n - 1 && S.host.e->p.own_state.n_htlcs == 1);
    CHECK(gz_sg_ch_complete(S.w.member.sg, S.w.member.h, &v1, n, NULL, 0, cs.psig, sig, txid) == GZ_SG_OK);
    CHECK(chw_spends(&S.w, &v1, GZ_CH_SIDE_MEMBER, sig, CHW_FUNDING) && v1.member_balance == BASE);
    sim_free(&S);
    /* the same with an honest signer, step by step until n is revoked */
    begin();
    CHECK(play("RcMCmmhhh", -1));
    if (!ON) {   /* rule 38 off: the host signs v2 for the payment it has acknowledged */
        CHECK(gz_che_pending(S.host.e));
    }
    for (i = 0; i < 40 && alive(); i++) {
        int irr = gz_che_irrevocable(S.host.e, GZ_CH_SIDE_MEMBER, 0);
        int live = S.host.e->p.other_revoked < n;
        gz_che_htlc_t info;
        if (irr) CHECK(live != ON);   /* the loss with the rule off: forwarded while v1 can be published;
                                         * Kills chr-final, chr-final-edge, chr-final-irrevocable */
        CHECK(gz_che_htlc(S.host.e, GZ_CH_SIDE_MEMBER, 0, &info) && info.irrevocable == irr);   /* Kills chr-final-forward */
        if (irr) break;
        if (live) {
            uint8_t pre[32], h[32];
            secret_of(3, pre, h);
            CHECK(sim_call_fulfill(&S, &S.host, 0, pre) == GZ_CHE_E_REFUSED);   /* Kills chr-final-secret */
            CHECK(sim_call_fail(&S, &S.host, 0) == GZ_CHE_E_REFUSED);           /* Kills chr-final-fail */
        }
        if (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == 0);
        else if (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == 0);
        else if (gz_che_pending(S.host.e) && !S.host.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.host) == 0);
        else if (gz_che_pending(S.member.e) && !S.member.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.member) == 0);
        else break;
    }
    CHECK(gz_che_irrevocable(S.host.e, GZ_CH_SIDE_MEMBER, 0));
    if (ON) CHECK(settles());
    sim_free(&S);
}

/* A payment the member fails back after the first version of n, which still holds it: the member could publish that
 * version and take the payment with its secret, so it stays in the host's log (nothing failed upstream) until n is
 * revoked. */
static void test_payment_a_version_holds(void)
{
    uint64_t n, id;
    int i;
    begin();
    id = S.host.e->p.next_id;
    CHECK(play("A.", -1) && gz_che_irrevocable(S.member.e, GZ_CH_SIDE_HOST, id));
    n = S.member.e->p.own_n + 1;
    CHECK(play("Rc", -1) && S.host.e->p.other_state.n_htlcs == 2);
    CHECK(sim_call_fail(&S, &S.member, id) == GZ_CHE_OK);
    CHECK(play("Cmmhhh", -1) && S.host.e->p.other_n == n - 1);
    for (i = 0; i < 40 && alive() && add_in(&S.host, GZ_CH_SIDE_HOST, id); i++) {
        if (S.host.in.head != S.host.in.tail) CHECK(sim_deliver(&S, &S.host) == 0);
        else if (S.member.in.head != S.member.in.tail) CHECK(sim_deliver(&S, &S.member) == 0);
        else if (gz_che_pending(S.host.e) && !S.host.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.host) == 0);
        else if (gz_che_pending(S.member.e) && !S.member.e->p.waiting_revoke) CHECK(sim_call_commit(&S, &S.member) == 0);
        else break;
    }
    CHECK(!add_in(&S.host, GZ_CH_SIDE_HOST, id));
    CHECK((S.host.e->p.other_revoked >= n) == ON);   /* the loss with the rule off: failed upstream while v1 pays it;
                                                         * Kills chr-final-prune */
    if (ON) CHECK(settles());
    sim_free(&S);
}

/* No argument: everything but the broken paths. `broken PART PARTS`: that share of them. */
int main(int argc, char **argv)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
#if GZ_CH_RULE_OFF == 0
    if (argc == 4 && strcmp(argv[1], "broken") == 0) {
        uint32_t parts = (uint32_t)strtoul(argv[3], NULL, 10);
        CHECK(parts > 0);
        if (parts) test_paths_broken((uint32_t)strtoul(argv[2], NULL, 10), parts);
        secp256k1_context_destroy(ctx);
        return check_done();
    }
#endif
    (void)argv;
    CHECK(argc == 1);
    test_paths();
    test_many_refused();
    test_payment_a_version_lacks();
    test_payment_a_version_holds();
#if GZ_CH_RULE_OFF == 0
    test_closing_round();
    test_versions_of_one_number();
    test_host_ids();
    test_count();
    test_count_signer_limit();
    test_overtaken();
    test_slot_free();
    test_member_refusals();
#endif
    secp256k1_context_destroy(ctx);
    return check_done();
}
