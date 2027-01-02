/* The opt-in host reserve in the lobby (spec/terms.md 4.2a and 9, messages.md 6.3 record 10, 14.2): both halves,
 * on whole lobby engines. In a design-2 lobby (term 40 = 2) of 100,000-sat channels at R = 0.1 sat/vB, where C_leaf
 * is 0, 2,337 and 11,737 at 1, 10 and 50 sat/vB.
 *
 *   1. The amount and its cap against this file's own model of them: the smallest fee that brings the package to the
 *      rate, found by search, and none where the anchor-only child already does.
 *   2. The wire: record 10 is 8 bytes or the message is refused; an unknown even record is refused, which is what a
 *      host from before record 10 does with it: no seat, so nothing is ever signed with it.
 *   3. The member: off, its join and its saved record are the bytes they were; on, record 10 is there, saved before
 *      it is sent; it fits exactly to half the channel, and one sat more sends no join and names the reason.
 *   4. The value is the join's: a changed planning rate, a changed setting, a reconnect and a restart leave it.
 *   5. The host: half the channel seats, one sat more is refused with seat state 7 and reason 20, no seat, nothing
 *      saved or counted; a join with the record is handled as one without, but for the seat's field 26; a member that
 *      left and joins again brings its new value; restarts and damaged records. */
#include "../check.h"
#include "lobby_test.h"
#include "rng.h"
#include <stdlib.h>

typedef struct { gz_action_list_t l; gz_action_t s[256]; uint8_t b[1 << 19]; } acts_t;
static acts_t A;
static unsigned long OVERSIZE;

static void acts_reset(void) { gz_action_list_init(&A.l, A.s, 256, A.b, sizeof A.b); }

#define NM 12
static lt_signer_t HOST, MEM[NM];
static uint8_t T1[512], T2[128], SCOPE[32], I1[512], I2[128], ISCOPE[32];   /* the design-2 lobby; T1 as it is, INTERIM */
static size_t T1N, T2N, I1N, I2N;
static uint64_t CLOCK;
static uint64_t RAND_CTR = 1;
static uint64_t c_now(void *ctx) { (void)ctx; return CLOCK; }
/* Distinct draws (a counter), so invite_ids differ. */
static void c_rand(void *ctx, gz_random_purpose_t p, uint8_t *o, size_t n)
{
    (void)ctx; (void)p;
    for (size_t i = 0; i < n; i++) o[i] = (uint8_t)(RAND_CTR >> (8 * (i % 8))) ^ (uint8_t)(i * 37);
    RAND_CTR++;
}

#define T0 1794441000000ull          /* 10 minutes before T1's deadline (Unix ms) */

static gz_ports_t ports(void)
{
    gz_ports_t p;
    p.random.fill = c_rand; p.random.ctx = NULL;
    p.clock.now_ms = c_now; p.clock.ctx = NULL;
    return p;
}

/* ---- kept records: a journal for a restore ---- */

typedef struct { gz_record_t r[1024]; size_t n; } journal_t;

static void keep(journal_t *j)
{
    for (size_t i = 0; i < A.l.count; i++)
        if (A.s[i].kind == GZ_ACTION_SAVE)
            for (size_t k = 0; k < A.s[i].u.save.n_records && j->n < 1024; k++) {
                gz_record_t r = A.s[i].u.save.records[k];
                uint8_t *b = malloc(r.bytes.len + 1);
                if (!lt_rec_fits(r.type, r.bytes.len)) OVERSIZE++;
                memcpy(b, r.bytes.data, r.bytes.len);
                r.bytes.data = b;
                j->r[j->n++] = r;
            }
}

static void journal_free(journal_t *j)
{
    for (size_t i = 0; i < j->n; i++) free((void *)j->r[i].bytes.data);
    j->n = 0;
}

static int saves_any(void)
{
    for (size_t i = 0; i < A.l.count; i++) if (A.s[i].kind == GZ_ACTION_SAVE) return 1;
    return 0;
}

static const gz_record_t *saved(uint32_t type, int *at)
{
    for (size_t i = 0; i < A.l.count; i++)
        if (A.s[i].kind == GZ_ACTION_SAVE)
            for (size_t j = 0; j < A.s[i].u.save.n_records; j++)
                if (A.s[i].u.save.records[j].type == type) {
                    if (at) *at = (int)i;
                    return &A.s[i].u.save.records[j];
                }
    return NULL;
}

/* The last lobby_status sent to member `who`: 1 and `g` set. */
static int status_to(int who, gz_lobby_msg_t *g)
{
    int found = 0;
    for (size_t i = 0; i < A.l.count; i++)
        if (A.s[i].kind == GZ_ACTION_SEND && memcmp(A.s[i].u.send.link.remote.key, MEM[who].key[2].pub, 33) == 0 &&
            lt_send_decode(&A.s[i], g) == GZ_DEC_OK && g->kind == GZ_KIND_LOBBY_STATUS)
            found = 1;
    if (found) {   /* decode again: `g` must be the last one */
        for (size_t i = A.l.count; i-- > 0;)
            if (A.s[i].kind == GZ_ACTION_SEND && memcmp(A.s[i].u.send.link.remote.key, MEM[who].key[2].pub, 33) == 0 &&
                lt_send_decode(&A.s[i], g) == GZ_DEC_OK && g->kind == GZ_KIND_LOBBY_STATUS)
                break;
    }
    return found;
}

static int refused_conn(int who)
{
    for (size_t i = 0; i < A.l.count; i++) if (lt_is_refusal(&A.s[i], MEM[who].key[2].pub)) return 1;
    return 0;
}

static gz_link_t hlink(int who) { return lt_link(HOST.key[1].pub, MEM[who].key[2].pub); }

static gz_status_t hin(gz_lobby_host_t *h, int kind, int who, const uint8_t *b, size_t n)
{
    gz_lobby_input_t in;
    gz_link_t l = hlink(who);
    acts_reset();
    if (kind != GZ_LIN_MESSAGE) lt_in(&in, kind, &l);
    else if (!lt_in_env(&in, &l, b, n)) return GZ_ERR_BUG;
    return gz_lobby_host_handle(h, &in, &A.l);
}

static gz_lobby_seat_t *seat(gz_lobby_host_t *h, int who)
{
    for (uint16_t i = 0; i < h->n_seats; i++)
        if (memcmp(h->seats[i].ckey, MEM[who].key[2].pub, 33) == 0) return &h->seats[i];
    return NULL;
}

static int seats_in(const gz_lobby_host_t *h)
{
    int c = 0;
    for (uint16_t i = 0; i < h->n_seats; i++)
        c += h->seats[i].state == GZ_SEAT_JOINED || h->seats[i].state == GZ_SEAT_READY;
    return c;
}

/* The last list as flat bytes, to compare two lists: each action's kind and its contents (a SEND's kind, link
 * and records; a SAVE's records; a NOTIFY's code and bytes; SET_SEATED's key and flag; a timer's id and delay).
 * With `strip26`, field 26 is left out of seat records. Its length. */
static size_t snap(uint8_t *out, size_t cap, int strip26)
{
    size_t n = 0;
#define PUT(p, len) do { if ((len) && n + (len) <= cap) memcpy(out + n, (p), (len)); n += (len); } while (0)
    for (size_t i = 0; i < A.l.count; i++) {
        const gz_action_t *x = &A.s[i];
        uint8_t k = (uint8_t)x->kind;
        PUT(&k, 1);
        switch (x->kind) {
        case GZ_ACTION_SEND:
            PUT(&x->u.send.kind, sizeof x->u.send.kind);
            PUT(x->u.send.link.remote.key, 33);
            PUT(x->u.send.records.data, x->u.send.records.len);
            break;
        case GZ_ACTION_SAVE:
            for (size_t j = 0; j < x->u.save.n_records; j++) {
                const gz_record_t *r = &x->u.save.records[j];
                uint8_t t[2048];
                size_t tn = r->bytes.len;
                const uint8_t *tb = r->bytes.data;
                if (strip26 && r->type == GZ_REC_SEAT) { tn = lt_rec_with(r->bytes.data, r->bytes.len, 26, NULL, 0, t, sizeof t); tb = t; }
                PUT(&r->type, sizeof r->type);
                PUT(tb, tn);
            }
            break;
        case GZ_ACTION_NOTIFY:
            PUT(&x->u.notify.code, sizeof x->u.notify.code);
            PUT(x->u.notify.bytes.data, x->u.notify.bytes.len);
            break;
        case GZ_ACTION_SET_SEATED:
            PUT(x->u.set_seated.member.key, 33);
            PUT(&x->u.set_seated.seated, sizeof x->u.set_seated.seated);
            break;
        case GZ_ACTION_SET_TIMER:
            PUT(&x->u.set_timer.timer_id, sizeof x->u.set_timer.timer_id);
            PUT(&x->u.set_timer.delay_ms, sizeof x->u.set_timer.delay_ms);
            break;
        default:
            break;
        }
    }
#undef PUT
    return n <= cap ? n : 0;
}


/* ---------------------------------------------------------------- the engines */

static void host_open(gz_lobby_host_t *h, const uint8_t *o, size_t on, const uint8_t *c, size_t cn)
{
    gz_ports_t p = ports();
    gz_lobby_crypto_t cr = lt_crypto(&HOST);
    gz_lobby_host_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    memcpy(cfg.factory_key, HOST.key[3].pub, 33);
    CHECK(gz_lobby_host_init(h, &p, &cr, NULL, &cfg) == GZ_OK);
    acts_reset();
    if (o) CHECK(gz_lobby_host_open(h, o, on, c, cn, &A.l) == GZ_OK);
}

static gz_status_t host_restore(gz_lobby_host_t *h, const journal_t *j)
{
    gz_status_t st;
    host_open(h, NULL, 0, NULL, 0);
    for (size_t i = 0; i < j->n; i++)
        if ((st = gz_lobby_host_restore(h, &j->r[i])) != GZ_OK) return st;
    acts_reset();
    return gz_lobby_host_resume(h, &A.l);
}

/* A join of the open lobby, with record 10 = `v` when `with`. */
static size_t join_env(uint8_t *buf, size_t cap, const uint8_t *scope, int with, uint64_t v)
{
    gz_lobby_enc_t e;
    uint8_t b[8];
    gz_lw_put(b, v, 8);
    gz_lobby_enc_start(&e, buf, cap, GZ_KIND_JOIN, scope);
    if (with) gz_lobby_enc_record(&e, 10, b, 8);
    return gz_lobby_enc_done(&e);
}

static gz_status_t join(gz_lobby_host_t *h, int who, int connect, int with, uint64_t v)
{
    uint8_t buf[600];
    size_t len;
    if (connect) CHECK(hin(h, GZ_LIN_CONNECTED, who, NULL, 0) == GZ_OK);
    len = join_env(buf, sizeof buf, h->scope, with, v);
    CLOCK += 1000;                                    /* the creation bucket refills one a second */
    return hin(h, GZ_LIN_MESSAGE, who, buf, len);
}

static uint32_t NOW_RATE;            /* what the person's saved conditions say when the join is made (reserve_now) */
static int NOW_ON;
static int reserve_now(void *ctx, uint32_t *rate) { CHECK(ctx == &NOW_ON); *rate = NOW_RATE; return NOW_ON; }

static void member_new(gz_lobby_member_t *m, int who, const uint8_t *scope, const gz_lobby_conditions_t *cond, int hook)
{
    gz_ports_t p = ports();
    static gz_lobby_crypto_t cr;
    gz_lobby_member_config_t cfg = lt_member_cfg(scope, HOST.key[1].pub, MEM[who].key[2].pub, MEM[who].key[3].pub, 1);
    cr = lt_crypto(&MEM[who]);
    cfg.accept_tree_design = 1;
    if (hook) cfg.reserve_now = reserve_now, cfg.reserve_ctx = &NOW_ON;
    CHECK(gz_lobby_member_init(m, &p, &cr, NULL, NULL, cond, &cfg) == GZ_OK);
}

static void member_connects(gz_lobby_member_t *m, int who)
{
    gz_link_t l = lt_link(MEM[who].key[2].pub, HOST.key[1].pub);
    gz_lobby_input_t in;
    acts_reset();
    lt_in(&in, GZ_LIN_CONNECTED, &l);
    CHECK(gz_lobby_member_handle(m, &in, &A.l) == GZ_OK);
}

/* The host's terms reach the member; what it does with them is in A. */
static void member_offered(gz_lobby_member_t *m, int who, int interim)
{
    uint8_t sig_o[64], sig_c[64], cd[32], offer[1024];
    const uint8_t *scope = interim ? ISCOPE : SCOPE;
    gz_link_t l = lt_link(MEM[who].key[2].pub, HOST.key[1].pub);
    gz_lobby_input_t in;
    gz_lobby_enc_t e;
    size_t n;
    gz_terms_current_digest(interim ? I2 : T2, interim ? I2N : T2N, cd);
    lt_sign(&HOST, 1, scope, sig_o);
    lt_sign(&HOST, 1, cd, sig_c);
    gz_lobby_enc_start(&e, offer, sizeof offer, GZ_KIND_TERMS_OFFER, scope);
    gz_lobby_enc_record(&e, 2, interim ? I1 : T1, interim ? I1N : T1N);
    gz_lobby_enc_record(&e, 4, sig_o, 64);
    gz_lobby_enc_record(&e, 6, interim ? I2 : T2, interim ? I2N : T2N);
    gz_lobby_enc_record(&e, 8, sig_c, 64);
    n = gz_lobby_enc_done(&e);
    acts_reset();
    CHECK(lt_in_env(&in, &l, offer, n) && gz_lobby_member_handle(m, &in, &A.l) == GZ_OK);
}

/* The host tells the member it holds no seat for it: it lost the join. */
static void member_unseated(gz_lobby_member_t *m, int who)
{
    uint8_t b[200], open = GZ_LOBBY_OPEN, none = GZ_SEAT_NONE, version[4] = {0, 0, 0, 1};
    gz_link_t l = lt_link(MEM[who].key[2].pub, HOST.key[1].pub);
    gz_lobby_input_t in;
    gz_lobby_enc_t e;
    size_t n;
    gz_lobby_enc_start(&e, b, sizeof b, GZ_KIND_LOBBY_STATUS, SCOPE);
    gz_lobby_enc_record(&e, 2, &open, 1);
    gz_lobby_enc_record(&e, 4, &none, 1);
    gz_lobby_enc_record(&e, 6, version, 4);
    gz_lobby_enc_u16(&e, 8, 0);
    gz_lobby_enc_u16(&e, 10, 0);
    n = gz_lobby_enc_done(&e);
    acts_reset();
    CHECK(lt_in_env(&in, &l, b, n) && gz_lobby_member_handle(m, &in, &A.l) == GZ_OK);
}

/* The join in the last list, as an envelope: its length, 0 when none was sent; its place in *at. */
static size_t sent_join(uint8_t *b, size_t cap, int *at)
{
    gz_lobby_msg_t g;
    for (size_t i = 0; i < A.l.count; i++)
        if (A.s[i].kind == GZ_ACTION_SEND && lt_send_decode(&A.s[i], &g) == GZ_DEC_OK && g.kind == GZ_KIND_JOIN) {
            if (at) *at = (int)i;
            return lt_send_env(&A.s[i], b, cap);
        }
    return 0;
}

static gz_lobby_conditions_t cond_with(int on, uint32_t rate)
{
    gz_lobby_conditions_t c = lt_cond_fits();
    c.require_host_reserve = (uint8_t)on;
    c.limits.planning_feerate = rate;
    return c;
}

/* ----------------------------------------------------- 1. the amount, by search */

/* What the member pays from its payout to sweep its own leaf at `r`: its transaction is 124 vB and pays R; its child
 * is 111 vB, or 65 with the 240-sat anchor as its only input, which then goes to the fee and asks for no coin. */
static uint64_t model_leaf(uint64_t R, uint64_t r)
{
    uint64_t paid = 0, lo = 0, hi = 1;
    while (paid * 1000 < R * 124) paid++;
    if ((paid + 240) * 1000 >= r * (124 + 65)) return 0;
    while ((paid + hi) * 1000 < r * (124 + 111)) hi *= 2;
    while (lo < hi) {                                 /* the smallest child fee that brings both to r */
        uint64_t mid = lo + (hi - lo) / 2;
        if ((paid + mid) * 1000 >= r * (124 + 111)) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

static void test_amount(void)
{
    static const uint32_t rates[] = {1, 253, 999, 1000, 1339, 1340, 1341, 5000, 9999, 10000, 10001, 50000, 212820, 212821,
                                     212822, 212823, 400000, 1000000, 0xffffffffu};
    static const uint32_t floors[] = {100, 253, 1000, 10000};
    static const uint64_t sizes[] = {20000, 100000, 100001, 1000001, 16777215};
    gz_terms_outer_t o;
    uint64_t sat, cap;
    CHECK(gz_terms_parse_outer(T1, T1N, &o) == GZ_TERMS_OK && o.channel_sat == 100000 && o.tree_feerate == 100);
    CHECK(model_leaf(100, 1000) == 0 && model_leaf(100, 10000) == 2337 && model_leaf(100, 50000) == 11737);
    CHECK(gz_lobby_host_reserve(&o, 1000, &sat, &cap) == 1 && sat == 0);       /* Kills hostres-zero-bump */
    CHECK(gz_lobby_host_reserve(&o, 10000, &sat, &cap) == 1 && sat == 2337 && cap == 50000);   /* Kills hostres-c-factory */
    CHECK(gz_lobby_host_reserve(&o, 0, &sat, &cap) == 1 && sat == 2337);       /* no planning rate set: 10 sat/vB */
    CHECK(gz_lobby_host_reserve(&o, 50000, &sat, &cap) == 1 && sat == 11737);
    CHECK(gz_lobby_host_reserve(&o, 212821, &sat, &cap) == 1 && sat == 50000);   /* exactly half; Kills hostres-fit-cap */
    CHECK(gz_lobby_host_reserve(&o, 212822, &sat, &cap) == 0 && sat == 50001);
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++)
        for (size_t f = 0; f < sizeof floors / sizeof floors[0]; f++)
            for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
                const uint64_t want = model_leaf(floors[f], rates[i]);
                int ok;
                o.tree_feerate = floors[f];
                o.channel_sat = sizes[s];
                ok = gz_lobby_host_reserve(&o, rates[i], &sat, &cap);
                CHECK(sat == want && ok == (2 * want <= sizes[s]));
            }
    /* INTERIM factories: the setting cannot be kept there */
    CHECK(gz_terms_parse_outer(I1, I1N, &o) == GZ_TERMS_OK);
    CHECK(gz_lobby_host_reserve(&o, 10000, &sat, &cap) == 0 && sat == 0 && cap == 0);   /* Kills hostres-scope */
}

/* The class of a lobby only looked at, by the conditions alone (terms.md 9). First that these terms fit without the
 * setting: every test below stands on it, so a new join rule they do not meet is named here. */
static void test_class(void)
{
    gz_terms_outer_t o;
    gz_terms_current_t v;
    gz_lobby_conditions_t c = cond_with(0, 212822);
    uint8_t term = 9;
    CHECK(gz_terms_parse_outer(T1, T1N, &o) == GZ_TERMS_OK && gz_terms_decode_current(T2, T2N, NULL, &v) == GZ_TERMS_OK);
    CHECK(gz_lobby_classify(&o, &v, &c, &term) == GZ_FIT_YES && term == 0);
    c = cond_with(1, 212821);
    CHECK(gz_lobby_classify(&o, &v, &c, &term) == GZ_FIT_YES && term == 0);
    c = cond_with(1, 212822);
    CHECK(gz_lobby_classify(&o, &v, &c, &term) == GZ_FIT_NO && term == GZ_TT_FIT_HOST_RESERVE);
    o.claim_delay = 0;                                                         /* another term that fails is named first */
    CHECK(gz_lobby_classify(&o, &v, &c, &term) == GZ_FIT_NO && term == GZ_TT_FIT_CLAIM_DELAY);
}

/* ------------------------------------------------------------------ 2. the wire */

static void test_wire(void)
{
    uint8_t b[600], v[9] = {0};
    gz_lobby_msg_t g;
    gz_lobby_enc_t e;
    size_t n = join_env(b, sizeof b, SCOPE, 1, 0x0102030405060708ull), n0;
    CHECK(gz_lobby_decode_env(b, n, &g) == GZ_DEC_OK && g.has_host_reserve && g.host_reserve == 0x0102030405060708ull);
    n0 = join_env(b, sizeof b, SCOPE, 0, 0);
    CHECK(n == n0 + 10 && gz_lobby_decode_env(b, n0, &g) == GZ_DEC_OK && !g.has_host_reserve && g.host_reserve == 0);
    for (size_t len = 0; len <= 9; len++) {
        gz_lobby_enc_start(&e, b, sizeof b, GZ_KIND_JOIN, SCOPE);
        gz_lobby_enc_record(&e, 10, v, len);
        n = gz_lobby_enc_done(&e);
        CHECK(gz_lobby_decode_env(b, n, &g) == (len == 8 ? GZ_DEC_OK : GZ_DEC_REFUSE));   /* Kills hostres-wire-length */
    }
    /* an even record this build does not know, as record 10 is to a host from before it: refused, no seat */
    {
        static gz_lobby_host_t h;
        gz_lobby_enc_start(&e, b, sizeof b, GZ_KIND_JOIN, SCOPE);
        gz_lobby_enc_record(&e, 12, v, 8);
        n = gz_lobby_enc_done(&e);
        CHECK(gz_lobby_decode_env(b, n, &g) == GZ_DEC_REFUSE);
        CLOCK = T0;
        host_open(&h, T1, T1N, T2, T2N);
        CHECK(hin(&h, GZ_LIN_CONNECTED, 1, NULL, 0) == GZ_OK);
        CHECK(hin(&h, GZ_LIN_MESSAGE, 1, b, n) == GZ_OK && refused_conn(1) && !saves_any() && seats_in(&h) == 0);
    }
}

/* ---------------------------------------------------------------- 3. the member */

/* A member of these conditions offered the lobby: the join it sent (its length, 0 none) in b. */
static size_t offered(gz_lobby_member_t *m, const gz_lobby_conditions_t *c, int hook, int interim, uint8_t *b, size_t cap)
{
    CLOCK = T0;
    member_new(m, 1, interim ? ISCOPE : SCOPE, c, hook);
    member_connects(m, 1);
    member_offered(m, 1, interim);
    return sent_join(b, cap, NULL);
}

static void test_member(void)
{
    static gz_lobby_member_t m;
    static uint8_t so[1 << 16], sn[1 << 16];
    uint8_t b[600], want[600];
    gz_lobby_conditions_t c = cond_with(0, 10000), old = lt_cond_fits();
    const gz_record_t *r;
    const uint8_t *v;
    uint8_t term = 0;
    size_t n, wn, a, z;
    int save = -1, at = -1;

    /* off: every byte sent and saved is that of a member with no such setting, whatever the rate */
    n = offered(&m, &old, 0, 0, b, sizeof b);
    a = snap(so, sizeof so, 0);
    wn = join_env(want, sizeof want, SCOPE, 0, 0);
    CHECK(n == wn && memcmp(b, want, n) == 0);
    n = offered(&m, &c, 0, 0, b, sizeof b);
    z = snap(sn, sizeof sn, 0);
    CHECK(n == wn && memcmp(b, want, n) == 0 && a > 0 && a == z && memcmp(so, sn, a) == 0);   /* Kills hostres-member-always */
    CHECK(!m.has_host_reserve && m.host_reserve == 0);

    /* on: record 10 is C_leaf, in the saved join too, and the save comes first */
    c = cond_with(1, 10000);
    n = offered(&m, &c, 0, 0, b, sizeof b);
    wn = join_env(want, sizeof want, SCOPE, 1, 2337);
    CHECK(n == wn && memcmp(b, want, n) == 0);                              /* Kills hostres-member-never */
    CHECK(sent_join(b, sizeof b, &at) == wn);
    r = saved(GZ_REC_JOINED, &save);
    CHECK(r && save < at && lt_rec_field(r->bytes.data, r->bytes.len, 4, &v, &n) && n == wn && memcmp(v, want, n) == 0);
    CHECK(m.has_host_reserve && m.host_reserve == 2337);

    /* C_leaf 0 is declared all the same: the record is there exactly when the setting is on */
    c = cond_with(1, 1000);
    n = offered(&m, &c, 0, 0, b, sizeof b);
    wn = join_env(want, sizeof want, SCOPE, 1, 0);
    CHECK(n == wn && memcmp(b, want, n) == 0 && m.has_host_reserve);        /* Kills hostres-member-zero */

    /* half of the channel joins, one sat more does not, and says why */
    c = cond_with(1, 212821);
    n = offered(&m, &c, 0, 0, b, sizeof b);
    wn = join_env(want, sizeof want, SCOPE, 1, 50000);
    CHECK(n == wn && memcmp(b, want, n) == 0);
    c = cond_with(1, 212822);
    CHECK(offered(&m, &c, 0, 0, b, sizeof b) == 0 && !m.joined && !saved(GZ_REC_JOINED, NULL));
    CHECK(gz_lobby_member_class(&m, NULL, &term) == GZ_FIT_NO && term == GZ_TT_FIT_HOST_RESERVE);
    c = cond_with(0, 212822);                                               /* the rate alone refuses nothing */
    CHECK(offered(&m, &c, 0, 0, b, sizeof b) > 0);

    /* an INTERIM lobby: refused with the setting, joined without it */
    c = cond_with(1, 10000);
    CHECK(offered(&m, &c, 0, 1, b, sizeof b) == 0 && !m.joined);
    CHECK(gz_lobby_member_class(&m, NULL, &term) == GZ_FIT_NO && term == GZ_TT_FIT_HOST_RESERVE);
    c = cond_with(0, 10000);
    CHECK(offered(&m, &c, 0, 1, b, sizeof b) > 0);

    /* another term that fails is named before the reserve */
    c = cond_with(1, 212822);
    c.limits.min_channel_sat = 100001;
    CHECK(offered(&m, &c, 0, 0, b, sizeof b) == 0);
    CHECK(gz_lobby_member_class(&m, NULL, &term) == GZ_FIT_NO && term != GZ_TT_FIT_HOST_RESERVE);

    /* the person's setting and rate at the moment of the join, not the copy the slot was opened with */
    c = cond_with(0, 10000);
    NOW_ON = 1;
    NOW_RATE = 50000;
    n = offered(&m, &c, 1, 0, b, sizeof b);
    wn = join_env(want, sizeof want, SCOPE, 1, 11737);
    CHECK(n == wn && memcmp(b, want, n) == 0);                              /* Kills hostres-member-own-copy */
    NOW_RATE = 212822;
    CHECK(offered(&m, &c, 1, 0, b, sizeof b) == 0);
    c = cond_with(1, 50000);
    NOW_ON = 0;
    n = offered(&m, &c, 1, 0, b, sizeof b);
    wn = join_env(want, sizeof want, SCOPE, 0, 0);
    CHECK(n == wn && memcmp(b, want, n) == 0);
}

/* ---------------------------------------------------------- 4. fixed for the seat */

static gz_status_t member_restore(gz_lobby_member_t *m, const journal_t *j, const gz_lobby_conditions_t *c)
{
    gz_status_t st;
    member_new(m, 1, SCOPE, c, 0);
    for (size_t i = 0; i < j->n; i++)
        if ((st = gz_lobby_member_restore(m, &j->r[i])) != GZ_OK) return st;
    acts_reset();
    return gz_lobby_member_resume(m, &A.l);
}

static void test_fixed(void)
{
    static gz_lobby_member_t m, m2;
    static journal_t j;
    uint8_t b[600], want[600], rec[2048];
    gz_lobby_conditions_t c = cond_with(1, 10000), later[4];
    gz_link_t l = lt_link(MEM[1].key[2].pub, HOST.key[1].pub);
    gz_lobby_input_t in;
    size_t wn = join_env(want, sizeof want, SCOPE, 1, 2337), k;
    uint8_t term;
    later[0] = cond_with(1, 50000);
    later[1] = cond_with(0, 10000);
    later[2] = cond_with(1, 1000);
    later[3] = cond_with(1, 212822);                                        /* would not fit: the seat stays */
    j.n = 0;
    CHECK(offered(&m, &c, 0, 0, b, sizeof b) == wn);
    keep(&j);
    for (k = 0; k < 4; k++) {
        acts_reset();
        CHECK(gz_lobby_member_set_conditions(&m, &later[k], &A.l) == GZ_OK);
        CHECK(m.joined && !m.ended && m.has_host_reserve && m.host_reserve == 2337 && sent_join(b, sizeof b, NULL) == 0);
        CHECK(gz_lobby_member_class(&m, NULL, &term) != GZ_FIT_NO);         /* Kills hostres-later-joins */
        CHECK(gz_lobby_member_class(&m, &later[k], &term) != GZ_FIT_NO);
        /* the connection lost and back: the saved join again, byte for byte */
        lt_in(&in, GZ_LIN_DISCONNECTED, &l);
        acts_reset();
        CHECK(gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
        member_connects(&m, 1);
        member_unseated(&m, 1);
        CHECK(sent_join(b, sizeof b, NULL) == wn && memcmp(b, want, wn) == 0);
        /* and killed: started again under the later conditions */
        CHECK(member_restore(&m2, &j, &later[k]) == GZ_OK);
        CHECK(m2.joined && m2.has_host_reserve && m2.host_reserve == 2337);   /* Kills hostres-member-restore */
        member_connects(&m2, 1);
        member_unseated(&m2, 1);
        CHECK(sent_join(b, sizeof b, NULL) == wn && memcmp(b, want, wn) == 0);
    }
    /* a saved join above half of the channel was never sent by this engine */
    for (k = 0; k < j.n && j.r[k].type != GZ_REC_JOINED; k++) {}
    CHECK(k < j.n);
    if (k < j.n) {
        gz_record_t was = j.r[k];
        wn = join_env(want, sizeof want, SCOPE, 1, 50001);
        j.r[k].bytes.len = lt_rec_with(was.bytes.data, was.bytes.len, 4, want, wn, rec, sizeof rec);
        j.r[k].bytes.data = rec;
        CHECK(member_restore(&m2, &j, &c) == GZ_ERR_CORRUPT);               /* Kills hostres-member-damaged */
        wn = join_env(want, sizeof want, SCOPE, 1, 50000);
        j.r[k].bytes.len = lt_rec_with(was.bytes.data, was.bytes.len, 4, want, wn, rec, sizeof rec);
        CHECK(member_restore(&m2, &j, &c) == GZ_OK && m2.host_reserve == 50000);
        j.r[k] = was;
    }
    {   /* a seat whose saved key is of an older epoch is no seat: its declared value goes with it, and the next join
         * declares its own (rev450g N1) */
        gz_record_t sk = {GZ_REC_SEAT_KEY, {NULL, 0}};
        uint8_t key[33], u32[4], sig[64] = {0};
        gz_lr_t w;
        CHECK(member_restore(&m2, &j, &later[0]) == GZ_OK && m2.joined && m2.host_reserve == 2337);
        memcpy(key, m2.factory_key, 33);
        gz_lr_start(&w, rec, sizeof rec, SCOPE);
        gz_lr_put(&w, 4, key, 33);
        gz_lw_put(u32, m2.key_epoch + 1u, 4);
        gz_lr_put(&w, 6, u32, 4);
        gz_lw_put(u32, m2.key_index, 4);
        gz_lr_put(&w, 8, u32, 4);
        gz_lr_put(&w, 10, sig, 64);
        sk.bytes.data = rec;
        sk.bytes.len = gz_lr_done(&w);
        CHECK(sk.bytes.len > 0);
        member_new(&m2, 1, SCOPE, &later[0], 0);
        for (k = 0; k < j.n; k++) CHECK(gz_lobby_member_restore(&m2, &j.r[k]) == GZ_OK);
        CHECK(m2.joined && m2.has_host_reserve);
        CHECK(gz_lobby_member_restore(&m2, &sk) == GZ_OK && m2.stale_seat && !m2.joined);
        CHECK(!m2.has_host_reserve && m2.host_reserve == 0);                /* Kills hostres-stale-kept */
    }
    journal_free(&j);
}

/* ------------------------------------------------------------------ 5. the host */

static void test_host(void)
{
    static gz_lobby_host_t h, plain, r;
    static journal_t j;
    static uint8_t so[1 << 16], sn[1 << 16];
    static const uint64_t bad[] = {50001, 100000, 100001, (uint64_t)1 << 63, UINT64_MAX};
    static const uint64_t good[] = {0, 1, 2337, 50000};
    uint8_t b8[9], rec[2048];
    const gz_record_t *s;
    const uint8_t *v;
    size_t n, a, z, k;
    gz_lobby_msg_t g;
    gz_lobby_enc_t e;
    CLOCK = T0;
    j.n = 0;
    host_open(&h, T1, T1N, T2, T2N);
    keep(&j);
    for (k = 0; k < sizeof bad / sizeof bad[0]; k++) {
        const uint64_t created = h.created;
        CHECK(join(&h, 1, k == 0 || k == 3, 1, bad[k]) == GZ_OK);
        CHECK(seat(&h, 1) == NULL && !saves_any() && h.created == created);  /* Kills hostres-host-cap */
        if (k != 2) CHECK(status_to(1, &g) && g.seat_state == GZ_SEAT_REFUSED && g.has_reason && g.reason == 20);
        CHECK(refused_conn(1) == (k == 2) && seats_in(&h) == 0);             /* the third closes the connection */
        if (k == 2) CHECK(hin(&h, GZ_LIN_DISCONNECTED, 1, NULL, 0) == GZ_OK);
    }
    /* up to exactly half: seated, the value saved in the batch that seats it, and nothing else differs from a join
     * without it: a declared reserve is never a reason to refuse, remove or rank a seat */
    for (k = 0; k < sizeof good / sizeof good[0]; k++) {
        const int who = 2 + (int)k;
        const uint64_t t = CLOCK;
        CHECK(join(&h, who, 1, 1, good[k]) == GZ_OK);
        CHECK(seat(&h, who) && seat(&h, who)->state == GZ_SEAT_JOINED && seat(&h, who)->has_host_reserve &&
              seat(&h, who)->host_reserve == good[k]);                      /* Kills hostres-host-range-0 */
        if (!seat(&h, who)) return;   /* the check above has failed: nothing below holds without the seat (rev450b) */
        s = saved(GZ_REC_SEAT, NULL);
        CHECK(s && lt_rec_field(s->bytes.data, s->bytes.len, 26, &v, &n) && n == 8 && gz_lw_get(v, 8) == good[k]);
        keep(&j);
        if (k) continue;
        a = snap(sn, sizeof sn, 1);
        CLOCK = T0;
        host_open(&plain, T1, T1N, T2, T2N);
        CLOCK = t;
        CHECK(join(&plain, who, 1, 0, 0) == GZ_OK);
        s = saved(GZ_REC_SEAT, NULL);
        CHECK(s && !lt_rec_field(s->bytes.data, s->bytes.len, 26, &v, &n));   /* Kills hostres-field-always */
        CHECK(seat(&plain, who) && !seat(&plain, who)->has_host_reserve);
        z = snap(so, sizeof so, 0);
        CHECK(a > 0 && a == z && memcmp(so, sn, a) == 0);
    }
    /* the same connection's second join, another value: the seat keeps its first */
    CHECK(join(&h, 4, 0, 1, 11737) == GZ_OK && seat(&h, 4)->host_reserve == 2337);
    keep(&j);
    /* it leaves and joins again: the new join's value, and none when it has none */
    for (k = 0; k < 2; k++) {
        uint8_t lb[100];
        size_t ln;
        gz_lobby_enc_start(&e, lb, sizeof lb, GZ_KIND_LEAVE, h.scope);
        gz_lobby_enc_u16(&e, 1, 2);
        ln = gz_lobby_enc_done(&e);
        CHECK(hin(&h, GZ_LIN_MESSAGE, 4, lb, ln) == GZ_OK && seat(&h, 4)->state == GZ_SEAT_LEFT);
        keep(&j);
        CHECK(hin(&h, GZ_LIN_DISCONNECTED, 4, NULL, 0) == GZ_OK);
        if (k == 0) {
            const uint64_t created = h.created;
            CHECK(join(&h, 4, 1, 1, 50001) == GZ_OK && !saves_any() && h.created == created && seat(&h, 4)->state == GZ_SEAT_LEFT);
            CHECK(join(&h, 4, 0, 1, 11737) == GZ_OK && seat(&h, 4)->host_reserve == 11737);   /* Kills hostres-rejoin-kept */
        } else {
            CHECK(join(&h, 4, 1, 0, 0) == GZ_OK && !seat(&h, 4)->has_host_reserve && seat(&h, 4)->host_reserve == 0);
        }
        CHECK(seat(&h, 4)->state == GZ_SEAT_JOINED);
        keep(&j);
        CHECK(host_restore(&r, &j) == GZ_OK && seat(&r, 4) && seat(&r, 4)->host_reserve == (k ? 0 : 11737) &&
              seat(&r, 4)->has_host_reserve == !k);
    }
    /* the host's restart gives each seat its own */
    CHECK(seat(&r, 2)->has_host_reserve && seat(&r, 2)->host_reserve == 0 && seat(&r, 3)->host_reserve == 1 &&
          seat(&r, 5)->host_reserve == 50000);                              /* Kills hostres-seat-restore */
    /* a seat record no join leaves: above half of the channel, or of another length */
    for (k = 0; k < j.n && !(j.r[k].type == GZ_REC_SEAT && lt_rec_field(j.r[k].bytes.data, j.r[k].bytes.len, 26, &v, &n)); k++) {}
    CHECK(k < j.n);
    if (k < j.n) {
        const gz_record_t was = j.r[k];
        memset(b8, 0, sizeof b8);
        for (int i = 0; i < 3; i++) {
            gz_lw_put(b8, i == 0 ? 50001 : 1, 8);
            j.r[k].bytes.len = lt_rec_with(was.bytes.data, was.bytes.len, 26, b8, i == 0 ? 8 : i == 1 ? 7 : 9, rec, sizeof rec);
            j.r[k].bytes.data = rec;
            CHECK(host_restore(&r, &j) == GZ_ERR_CORRUPT);                  /* Kills hostres-seat-damaged */
        }
        j.r[k] = was;
    }
    journal_free(&j);
}

int main(void)
{
    char label[64];
    gz_terms_outer_t o;
    gz_terms_current_t c;
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&HOST, 0, sizeof HOST);
    lt_key(&HOST.key[1], "host");
    lt_key(&HOST.key[3], "host factory");
    for (int i = 0; i < NM; i++) {
        snprintf(label, sizeof label, "member %d contribution", i);
        lt_key(&MEM[i].key[2], label);
        snprintf(label, sizeof label, "member %d factory", i);
        lt_key(&MEM[i].key[3], label);
    }
    I1N = lt_unhex(LT_T1, I1, sizeof I1);
    I2N = lt_unhex(LT_T2, I2, sizeof I2);
    gz_terms_outer_digest(I1, I1N, ISCOPE);
    CHECK(gz_terms_parse_outer(I1, I1N, &o) == GZ_TERMS_OK);
    o.tree_design = 2;
    o.claim_delay = 144;   /* as a real host's terms: without term 44 no design-2 lobby fits (terms.md 9 "The claim delay") */
    T1N = gz_terms_encode_outer(&o, T1, sizeof T1);
    gz_terms_outer_digest(T1, T1N, SCOPE);
    CHECK(T1N > 0 && gz_terms_decode_current(I2, I2N, NULL, &c) == GZ_TERMS_OK);
    memcpy(c.outer_digest, SCOPE, 32);
    T2N = gz_terms_encode_current(&c, T2, sizeof T2);
    CHECK(T2N > 0);
    RUN_COUNTED(test_amount);
    RUN_COUNTED(test_class);
    RUN_COUNTED(test_wire);
    RUN_COUNTED(test_member);
    RUN_COUNTED(test_fixed);
    RUN_COUNTED(test_host);
    CHECK(OVERSIZE == 0);
    return check_done();
}
