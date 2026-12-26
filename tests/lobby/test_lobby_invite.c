/* Invitation-only lobbies (messages.md 6.3 and 6.11; the host's half; M7d track L), on whole lobby engines:
 * outcomes asserted, hostile cases first.
 *
 *   1. Refusals, one at a time, each with no seat made, nothing saved, and lobby_status seat state 7 with its
 *      own reason, which a member engine fed that status ends on and shows (GZ_NOTE_ENDED): no invitation (16),
 *      a truncated or overlong one (23), one for another lobby of this host (22), forged ones: unknown, altered
 *      expiry, altered signature, validly signed by the host key but never issued (21), an expired one (17), a
 *      replayed one: another member's spent invitation (18).
 *   2. A valid invitation seats the member exactly as an open join does: the same sends, the same seat record
 *      with field 24 (the spent invitation) added, saved before the seat is announced (SET_SEATED) and before
 *      its lobby_status; a member engine given the invitation sends it in its join and is seated.
 *   3. Spent once: two joins on one invitation handled back to back (the second before the first's save is
 *      done) seat one member; the other gets 18. Across a restart from the journal, the spent invitation stays
 *      spent, and one issued but unused before the restart still seats. A seat that leaves keeps its
 *      invitation spent; it may come back on that one, not on another.
 *   4. Limits: a connection's third refused join closes it; an unknown invitation costs no signature check;
 *      at most GZ_LOBBY_MAX_INVITES invitations a lobby; no issue in an open lobby, for a past expiry, or
 *      without the invitation signer (GZ_NOTE_NO_KEY, nothing saved) or with a signer of another key.
 *   5. An open lobby behaves as before: a join with or without record 9 (any length) gives the same actions,
 *      byte for byte, and no record carries the new fields.
 *   6. Damaged storage: every new field and record out of place is refused at restore.
 *
 * usage: test_lobby_invite                      (CTest: lobby_invite)
 *        test_lobby_invite hostile [N [SEED]]    (CTest: hostile_hh17_invite_seat; THREAT-MODEL-2 5.2 HH-17):
 *        N inputs of strangers without an invitation or with a stolen, spent, altered, foreign or expired one,
 *        mixed with honest invited members, restarts in between; no stranger ever holds a seat. */
#include "../check.h"
#include "lobby_test.h"
#include "rng.h"
#include <stdlib.h>

/* ------------------------------------------------------------ helpers */

typedef struct { gz_action_list_t l; gz_action_t s[256]; uint8_t b[1 << 19]; } acts_t;
static acts_t A;
static unsigned long OVERSIZE;

static void acts_reset(void) { gz_action_list_init(&A.l, A.s, 256, A.b, sizeof A.b); }

#define NM 48
static lt_signer_t HOST, OTHERKEY, MEM[NM];
static uint8_t T1[512], T2[128], U1[512], U2[128], SCOPE[32], USCOPE[32];
static size_t T1N, T2N, U1N, U2N;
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
#define T0S (T0 / 1000)

static gz_ports_t ports(void)
{
    gz_ports_t p;
    p.random.fill = c_rand; p.random.ctx = NULL;
    p.clock.now_ms = c_now; p.clock.ctx = NULL;
    return p;
}

/* The invitation signer double ([CRITICAL] D-invite1-1: the real signer has no purpose for the tag yet). */
static int INV_SIGNS;
static int inv_sign(void *ctx, const uint8_t msg[32], uint8_t sig[64])
{
    INV_SIGNS++;
    return lt_sign(ctx, 1, msg, sig);
}

/* The other lobby of this host, for invite_elsewhere. */
static gz_lobby_host_t *ELSE;
static int elsewhere(void *ctx, const uint8_t inv[GZ_LOBBY_INVITE_LEN])
{
    (void)ctx;
    return ELSE && gz_lobby_host_invite_known(ELSE, inv);
}

static void host_new(gz_lobby_host_t *h, int invite_only, int with_signer)
{
    gz_ports_t p = ports();
    gz_lobby_crypto_t cr = lt_crypto(&HOST);
    gz_lobby_host_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    memcpy(cfg.factory_key, HOST.key[3].pub, 33);
    cfg.invitation_only = invite_only;
    cfg.invite_elsewhere = elsewhere;
    if (with_signer) { cfg.invite_sign = inv_sign; cfg.invite_ctx = &HOST; }
    CHECK(gz_lobby_host_init(h, &p, &cr, NULL, &cfg) == GZ_OK);
}

static void host_open(gz_lobby_host_t *h, int invite_only, const uint8_t *o, size_t on, const uint8_t *c, size_t cn)
{
    host_new(h, invite_only, 1);
    acts_reset();
    CHECK(gz_lobby_host_open(h, o, on, c, cn, &A.l) == GZ_OK);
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

/* A fresh host from the journal; GZ_OK if every record and the resume were taken. */
static gz_status_t restore(gz_lobby_host_t *h, const journal_t *j, int cfg_invite_only)
{
    gz_status_t st;
    host_new(h, cfg_invite_only, 1);
    for (size_t i = 0; i < j->n; i++)
        if ((st = gz_lobby_host_restore(h, &j->r[i])) != GZ_OK) return st;
    acts_reset();
    return gz_lobby_host_resume(h, &A.l);
}

/* ---- what the last list did ---- */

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

static int index_of(int kind, int at_least)
{
    for (size_t i = (size_t)at_least; i < A.l.count; i++) if ((int)A.s[i].kind == kind) return (int)i;
    return -1;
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

static int seated_note(int who)
{
    for (size_t i = 0; i < A.l.count; i++) if (lt_is_seated(&A.s[i], MEM[who].key[2].pub, 1)) return 1;
    return 0;
}

/* ---- inputs ---- */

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

/* A join for `scope` carrying `inv` of `n` bytes as record 9 (inv NULL: no record 9). */
static size_t join_env(uint8_t *buf, size_t cap, const uint8_t *scope, const uint8_t *inv, size_t n)
{
    gz_lobby_enc_t e;
    gz_lobby_enc_start(&e, buf, cap, GZ_KIND_JOIN, scope);
    if (inv) gz_lobby_enc_record(&e, 9, inv, n);
    return gz_lobby_enc_done(&e);
}

/* Member `who` connects (if `connect`) and sends a join with `inv` (n bytes); the host's answer is in A. */
static gz_status_t join(gz_lobby_host_t *h, int who, int connect, const uint8_t *inv, size_t n)
{
    uint8_t buf[600];
    size_t len;
    if (connect) CHECK(hin(h, GZ_LIN_CONNECTED, who, NULL, 0) == GZ_OK);
    len = join_env(buf, sizeof buf, h->scope, inv, n);
    CLOCK += 1000;                                    /* the creation bucket refills one a second */
    return hin(h, GZ_LIN_MESSAGE, who, buf, len);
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

/* Issue an invitation expiring at `exp` (Unix seconds): 1 and `inv` set. */
static int issue(gz_lobby_host_t *h, uint64_t exp, uint8_t inv[GZ_LOBBY_INVITE_LEN])
{
    acts_reset();
    return gz_lobby_host_invite(h, exp, inv, &A.l) == GZ_OK && saved(GZ_REC_INVITE_ISSUED, NULL) != NULL;
}

/* The member side shows the reason: a member engine of `who` fed the host's last status to it ends on it. */
static int member_shows(int who, uint16_t reason)
{
    static gz_lobby_member_t m;
    static acts_t keepA;
    gz_ports_t p = ports();
    gz_lobby_crypto_t cr = lt_crypto(&MEM[who]);
    gz_lobby_conditions_t cond = lt_cond_fits();
    gz_lobby_msg_t g;
    gz_lobby_input_t in;
    gz_link_t l = lt_link(MEM[who].key[2].pub, HOST.key[1].pub);
    uint8_t env[GZ_LOBBY_STATUS_MAX + 8], offer[1024];
    size_t n = 0, on;
    int ok = 0;
    gz_lobby_enc_t e;
    /* the status to `who` in the host's last list, as an envelope */
    for (size_t i = A.l.count; i-- > 0;)
        if (A.s[i].kind == GZ_ACTION_SEND && memcmp(A.s[i].u.send.link.remote.key, MEM[who].key[2].pub, 33) == 0 &&
            lt_send_decode(&A.s[i], &g) == GZ_DEC_OK && g.kind == GZ_KIND_LOBBY_STATUS) {
            n = lt_send_env(&A.s[i], env, sizeof env);
            break;
        }
    if (!n) return 0;
    memcpy(&keepA, &A, sizeof A);                     /* the host's list stays the caller's */
    CHECK(lt_member_init(&m, &p, &cr, NULL, NULL, &cond, SCOPE, HOST.key[1].pub, MEM[who].key[2].pub,
                         MEM[who].key[3].pub, 1) == GZ_OK);
    acts_reset();
    lt_in(&in, GZ_LIN_CONNECTED, &l);
    CHECK(gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
    /* the terms first, so the member has joined */
    {
        uint8_t sig_o[64], sig_c[64], cd[32];
        gz_terms_current_digest(T2, T2N, cd);
        lt_sign(&HOST, 1, SCOPE, sig_o);
        lt_sign(&HOST, 1, cd, sig_c);
        gz_lobby_enc_start(&e, offer, sizeof offer, GZ_KIND_TERMS_OFFER, SCOPE);
        gz_lobby_enc_record(&e, 2, T1, T1N);
        gz_lobby_enc_record(&e, 4, sig_o, 64);
        gz_lobby_enc_record(&e, 6, T2, T2N);
        gz_lobby_enc_record(&e, 8, sig_c, 64);
        on = gz_lobby_enc_done(&e);
        acts_reset();
        CHECK(lt_in_env(&in, &l, offer, on) && gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
    }
    acts_reset();
    CHECK(lt_in_env(&in, &l, env, n) && gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
    for (size_t i = 0; i < A.l.count; i++)
        if (A.s[i].kind == GZ_ACTION_NOTIFY && A.s[i].u.notify.code == GZ_NOTE_ENDED && A.s[i].u.notify.bytes.len == 3 &&
            (uint16_t)(A.s[i].u.notify.bytes.data[1] << 8 | A.s[i].u.notify.bytes.data[2]) == reason)
            ok = 1;
    ok = ok && m.ended && m.end_how == GZ_LOBBY_END_REFUSED;
    memcpy(&A, &keepA, sizeof A);                     /* its pointers are into A itself, as before */
    return ok;
}

/* A join refused for its invitation: no seat, nothing saved, status 7 with `reason`, and the member shows it. */
static void expect_refused(gz_lobby_host_t *h, int who, uint16_t reason)
{
    gz_lobby_msg_t g;
    CHECK(seat(h, who) == NULL);
    CHECK(!saves_any());
    CHECK(!seated_note(who));
    CHECK(status_to(who, &g) && g.seat_state == GZ_SEAT_REFUSED && g.has_reason && g.reason == reason);
    CHECK(member_shows(who, reason));
}

/* ----------------------------------------------------- 1. the refusals */

static void test_refusals(void)
{
    static gz_lobby_host_t h, other;
    uint8_t inv[GZ_LOBBY_INVITE_LEN], oinv[GZ_LOBBY_INVITE_LEN], bad[GZ_LOBBY_INVITE_LEN + 8], msg[32];
    unsigned long v0;
    CLOCK = T0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    host_open(&other, 1, U1, U1N, U2, U2N);
    CHECK(memcmp(h.scope, other.scope, 32) != 0);
    ELSE = &other;
    CHECK(issue(&h, T0S + 3600, inv));
    CHECK(issue(&other, T0S + 3600, oinv));

    /* no invitation: 16 */
    CHECK(join(&h, 1, 1, NULL, 0) == GZ_OK);
    expect_refused(&h, 1, GZ_LOBBY_R_INVITE_NEEDED);
    /* truncated, empty and overlong: 23 */
    CHECK(join(&h, 2, 1, inv, 87) == GZ_OK);
    expect_refused(&h, 2, GZ_LOBBY_R_INVITE_MALFORMED);
    CHECK(join(&h, 3, 1, inv, 0) == GZ_OK);
    expect_refused(&h, 3, GZ_LOBBY_R_INVITE_MALFORMED);
    memcpy(bad, inv, sizeof inv);
    memset(bad + sizeof inv, 0, 8);
    CHECK(join(&h, 4, 1, bad, sizeof bad) == GZ_OK);
    expect_refused(&h, 4, GZ_LOBBY_R_INVITE_MALFORMED);
    /* for another lobby of this host: 22; and without the node's answer, 21 */
    CHECK(join(&h, 5, 1, oinv, sizeof oinv) == GZ_OK);
    expect_refused(&h, 5, GZ_LOBBY_R_INVITE_ELSEWHERE);
    ELSE = NULL;
    CHECK(join(&h, 6, 1, oinv, sizeof oinv) == GZ_OK);
    expect_refused(&h, 6, GZ_LOBBY_R_INVITE_FORGED);
    ELSE = &other;
    /* forged: unknown id (and no signature check for it) */
    memcpy(bad, inv, sizeof inv);
    bad[0] ^= 0x80;
    v0 = HOST.verifies;
    CHECK(join(&h, 7, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 7, GZ_LOBBY_R_INVITE_FORGED);
    CHECK(HOST.verifies == v0);
    /* forged: the expiry moved later */
    memcpy(bad, inv, sizeof inv);
    bad[GZ_LOBBY_INVITE_ID + 7] ^= 1;
    CHECK(join(&h, 8, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 8, GZ_LOBBY_R_INVITE_FORGED);
    /* forged: the signature altered */
    memcpy(bad, inv, sizeof inv);
    bad[GZ_LOBBY_INVITE_LEN - 1] ^= 1;
    CHECK(join(&h, 9, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 9, GZ_LOBBY_R_INVITE_FORGED);
    /* forged, not expired: the expiry moved into the past; and an altered copy costs no signature check */
    memcpy(bad, inv, sizeof inv);
    gz_lw_put(bad + GZ_LOBBY_INVITE_ID, T0S - 60, 8);
    v0 = HOST.verifies;
    CHECK(join(&h, 38, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 38, GZ_LOBBY_R_INVITE_FORGED);
    memcpy(bad, inv, sizeof inv);
    bad[GZ_LOBBY_INVITE_LEN - 1] ^= 1;
    CHECK(join(&h, 39, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 39, GZ_LOBBY_R_INVITE_FORGED);
    CHECK(HOST.verifies == v0);
    /* forged: signed by the host's key for this lobby, but never issued (not in the lobby's saved list) */
    memset(bad, 0x5a, GZ_LOBBY_INVITE_ID);
    gz_lw_put(bad + GZ_LOBBY_INVITE_ID, T0S + 3600, 8);
    gz_lobby_invite_hash(h.scope, bad, T0S + 3600, msg);
    CHECK(lt_sign(&HOST, 1, msg, bad + GZ_LOBBY_INVITE_ID + 8));
    CHECK(lt_verify(NULL, HOST.key[1].pub, msg, bad + GZ_LOBBY_INVITE_ID + 8));
    CHECK(join(&h, 10, 1, bad, GZ_LOBBY_INVITE_LEN) == GZ_OK);
    expect_refused(&h, 10, GZ_LOBBY_R_INVITE_FORGED);
    /* expired: 17 (at its own second, and after) */
    {
        uint8_t ex[GZ_LOBBY_INVITE_LEN];
        CHECK(issue(&h, CLOCK / 1000 + 5, ex));
        CLOCK += 4000;                                /* join() adds 1 s: the clock reaches expires_at */
        CHECK(join(&h, 11, 1, ex, sizeof ex) == GZ_OK);
        expect_refused(&h, 11, GZ_LOBBY_R_INVITE_EXPIRED);
    }
    /* replayed: member 12 is seated with `inv`; member 13 presents the same bytes: 18 */
    CHECK(join(&h, 12, 1, inv, sizeof inv) == GZ_OK);
    CHECK(seat(&h, 12) && seat(&h, 12)->state == GZ_SEAT_JOINED);
    CHECK(join(&h, 13, 1, inv, sizeof inv) == GZ_OK);
    expect_refused(&h, 13, GZ_LOBBY_R_INVITE_USED);
    CHECK(seats_in(&h) == 1);
    ELSE = NULL;
}

/* ------------------------------------- 2. a valid one seats as an open join */

/* The last list as flat bytes, to compare two lists: each action's kind and its contents (a SEND's kind, link
 * and records; a SAVE's records; a NOTIFY's code and bytes; SET_SEATED's key and flag; a timer's id and delay).
 * With `strip24`, field 24 is left out of seat records. Its length. */
static size_t snap(uint8_t *out, size_t cap, int strip24)
{
    size_t n = 0;
#define PUT(p, len) do { if (n + (len) <= cap) memcpy(out + n, (p), (len)); n += (len); } while (0)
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
                if (strip24 && r->type == GZ_REC_SEAT) { tn = lt_rec_with(r->bytes.data, r->bytes.len, 24, NULL, 0, t, sizeof t); tb = t; }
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

static void test_seats_like_open(void)
{
    static gz_lobby_host_t open_h, inv_h;
    static uint8_t so[1 << 16], si[1 << 16];
    uint8_t inv[GZ_LOBBY_INVITE_LEN];
    const gz_record_t *ri;
    const uint8_t *v;
    size_t n, son, sin_;
    int at_save = -1, at_seated, at_send;
    CLOCK = T0;
    host_open(&open_h, 0, T1, T1N, T2, T2N);
    CLOCK = T0;
    host_open(&inv_h, 1, T1, T1N, T2, T2N);
    CHECK(issue(&inv_h, T0S + 3600, inv));
    CLOCK = T0;
    CHECK(join(&open_h, 1, 1, NULL, 0) == GZ_OK);
    son = snap(so, sizeof so, 0);
    ri = saved(GZ_REC_SEAT, NULL);
    CHECK(ri && !lt_rec_field(ri->bytes.data, ri->bytes.len, 24, &v, &n));
    CLOCK = T0;
    CHECK(join(&inv_h, 1, 1, inv, sizeof inv) == GZ_OK);
    /* the same actions, byte for byte, but for field 24 of the seat record */
    sin_ = snap(si, sizeof si, 1);
    CHECK(son > 0 && son == sin_ && memcmp(so, si, son) == 0);
    CHECK(snap(si, sizeof si, 0) > son);              /* field 24 is there */
    ri = saved(GZ_REC_SEAT, &at_save);
    CHECK(ri != NULL);
    if (!ri) return;
    CHECK(lt_rec_field(ri->bytes.data, ri->bytes.len, 24, &v, &n) && n == GZ_LOBBY_INVITE_ID &&
          memcmp(v, inv, GZ_LOBBY_INVITE_ID) == 0);
    /* journaled before the seat is granted: the save, then SET_SEATED, then the status */
    at_seated = index_of(GZ_ACTION_SET_SEATED, 0);
    at_send = index_of(GZ_ACTION_SEND, 0);
    CHECK(at_save >= 0 && at_seated > at_save && at_send > at_save);
    CHECK(seat(&inv_h, 1) && seat(&inv_h, 1)->has_invite && seat(&inv_h, 1)->state == GZ_SEAT_JOINED);
}

/* Envelopes in flight one way: what a list sent, in order. */
typedef struct { uint8_t b[16][2048]; size_t n[16]; size_t k; } flight_t;

static void take_sends(flight_t *f)
{
    for (size_t i = 0; i < A.l.count && f->k < 16; i++)
        if (A.s[i].kind == GZ_ACTION_SEND && (f->n[f->k] = lt_send_env(&A.s[i], f->b[f->k], sizeof f->b[f->k])) != 0) f->k++;
}

/* A member engine given the invitation: its join carries record 9, byte for byte, and the host seats it. */
static void test_member_presents(void)
{
    static gz_lobby_host_t h;
    static gz_lobby_member_t m;
    static flight_t up, down;
    uint8_t inv[GZ_LOBBY_INVITE_LEN];
    gz_ports_t p = ports();
    gz_lobby_crypto_t cr = lt_crypto(&MEM[20]);
    gz_lobby_conditions_t cond = lt_cond_fits();
    gz_lobby_member_config_t cfg;
    gz_lobby_input_t in;
    gz_link_t ml = lt_link(MEM[20].key[2].pub, HOST.key[1].pub);
    int joins = 0, with9 = 0;
    CLOCK = T0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    CHECK(issue(&h, T0S + 3600, inv));
    cfg = lt_member_cfg(h.scope, HOST.key[1].pub, MEM[20].key[2].pub, MEM[20].key[3].pub, 1);
    memcpy(cfg.invitation, inv, sizeof inv);
    cfg.has_invitation = 1;
    CHECK(gz_lobby_member_init(&m, &p, &cr, NULL, NULL, &cond, &cfg) == GZ_OK);
    CHECK(hin(&h, GZ_LIN_CONNECTED, 20, NULL, 0) == GZ_OK);
    acts_reset();
    lt_in(&in, GZ_LIN_CONNECTED, &ml);
    CHECK(gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
    up.k = 0;
    take_sends(&up);
    for (int round = 0; round < 8 && up.k; round++) {
        down.k = 0;
        for (size_t j = 0; j < up.k; j++) {
            gz_lobby_msg_t g;
            if (gz_lobby_decode_env(up.b[j], up.n[j], &g) == GZ_DEC_OK && g.kind == GZ_KIND_JOIN) {
                joins++;
                with9 += g.invitation && g.invitation_len == GZ_LOBBY_INVITE_LEN &&
                         memcmp(g.invitation, inv, GZ_LOBBY_INVITE_LEN) == 0;
            }
            CLOCK += 1000;
            CHECK(hin(&h, GZ_LIN_MESSAGE, 20, up.b[j], up.n[j]) == GZ_OK);
            take_sends(&down);
        }
        up.k = 0;
        for (size_t j = 0; j < down.k; j++) {
            CHECK(lt_in_env(&in, &ml, down.b[j], down.n[j]));
            acts_reset();
            CHECK(gz_lobby_member_handle(&m, &in, &A.l) == GZ_OK);
            take_sends(&up);
        }
    }
    CHECK(joins >= 1 && with9 == joins);
    CHECK(seat(&h, 20) && seat(&h, 20)->has_invite && memcmp(seat(&h, 20)->invite_id, inv, GZ_LOBBY_INVITE_ID) == 0);
    CHECK(m.joined && !m.ended);
}

/* -------------------------------------------- 3. spent once: race, restart */

static void test_race_and_restart(void)
{
    static gz_lobby_host_t h, r;
    static journal_t j;
    uint8_t inv[GZ_LOBBY_INVITE_LEN], unused[GZ_LOBBY_INVITE_LEN], other[GZ_LOBBY_INVITE_LEN];
    uint8_t b1[600], b2[600];
    size_t n1, n2;
    gz_lobby_msg_t g;
    CLOCK = T0;
    j.n = 0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    keep(&j);
    CHECK(issue(&h, T0S + 3600, inv));
    keep(&j);
    CHECK(issue(&h, T0S + 3600, unused));
    keep(&j);
    CHECK(issue(&h, T0S + 3600, other));
    keep(&j);
    /* two members connect, then both joins arrive back to back: the second before any save is done */
    CHECK(hin(&h, GZ_LIN_CONNECTED, 1, NULL, 0) == GZ_OK);
    CHECK(hin(&h, GZ_LIN_CONNECTED, 2, NULL, 0) == GZ_OK);
    n1 = join_env(b1, sizeof b1, h.scope, inv, sizeof inv);
    n2 = join_env(b2, sizeof b2, h.scope, inv, sizeof inv);
    CLOCK += 1000;
    CHECK(hin(&h, GZ_LIN_MESSAGE, 1, b1, n1) == GZ_OK);
    {
        static journal_t first;                       /* the first join's list, not yet applied */
        first.n = 0;
        keep(&first);
        CHECK(hin(&h, GZ_LIN_MESSAGE, 2, b2, n2) == GZ_OK);
        CHECK(status_to(2, &g) && g.seat_state == GZ_SEAT_REFUSED && g.reason == GZ_LOBBY_R_INVITE_USED);
        CHECK(!saves_any() && seat(&h, 2) == NULL);
        for (size_t i = 0; i < first.n; i++) j.r[j.n++] = first.r[i];
        first.n = 0;
    }
    CHECK(seats_in(&h) == 1 && seat(&h, 1) != NULL);
    /* the host restarts: the spent invitation is still spent */
    CHECK(restore(&r, &j, 0) == GZ_OK);              /* the config says open now: the saved lobby_opened rules */
    CHECK(r.invite_only == 1 && r.n_invites == 3 && seat(&r, 1) && seat(&r, 1)->has_invite);
    CHECK(join(&r, 3, 1, inv, sizeof inv) == GZ_OK);
    expect_refused(&r, 3, GZ_LOBBY_R_INVITE_USED);
    CHECK(join(&r, 3, 0, NULL, 0) == GZ_OK);         /* and open lobby rules do not apply: 16 */
    expect_refused(&r, 3, GZ_LOBBY_R_INVITE_NEEDED);
    /* one issued before the restart and never used still seats */
    CHECK(join(&r, 4, 1, unused, sizeof unused) == GZ_OK);
    CHECK(seat(&r, 4) && seat(&r, 4)->state == GZ_SEAT_JOINED);
    keep(&j);
    /* member 4 leaves: its invitation stays spent; it comes back on it, not on another */
    {
        gz_lobby_enc_t e;
        uint8_t lb[100];
        size_t ln;
        gz_lobby_enc_start(&e, lb, sizeof lb, GZ_KIND_LEAVE, r.scope);
        gz_lobby_enc_u16(&e, 1, 2);
        ln = gz_lobby_enc_done(&e);
        CHECK(hin(&r, GZ_LIN_MESSAGE, 4, lb, ln) == GZ_OK);
        keep(&j);
        CHECK(seat(&r, 4)->state == GZ_SEAT_LEFT);
    }
    CHECK(join(&r, 5, 1, unused, sizeof unused) == GZ_OK);
    expect_refused(&r, 5, GZ_LOBBY_R_INVITE_USED);
    CHECK(hin(&r, GZ_LIN_DISCONNECTED, 4, NULL, 0) == GZ_OK);
    CHECK(join(&r, 4, 1, other, sizeof other) == GZ_OK);
    CHECK(status_to(4, &g) && g.seat_state == GZ_SEAT_REFUSED && g.reason == GZ_LOBBY_R_INVITE_FORGED);
    CHECK(!saves_any() && seat(&r, 4)->state == GZ_SEAT_LEFT);
    CHECK(join(&r, 4, 0, unused, sizeof unused) == GZ_OK);
    CHECK(seat(&r, 4)->state == GZ_SEAT_JOINED);
    keep(&j);
    /* and `other` is still free for someone else */
    CHECK(join(&r, 6, 1, other, sizeof other) == GZ_OK);
    CHECK(seat(&r, 6) && seat(&r, 6)->state == GZ_SEAT_JOINED);
    keep(&j);
    /* a second restart: three spent invitations, each on its own seat */
    {
        static gz_lobby_host_t r2;
        int spent = 0;
        CHECK(restore(&r2, &j, 1) == GZ_OK);
        for (uint16_t i = 0; i < r2.n_seats; i++) spent += r2.seats[i].has_invite;
        CHECK(spent == 3);
        CHECK(join(&r2, 7, 1, other, sizeof other) == GZ_OK);
        expect_refused(&r2, 7, GZ_LOBBY_R_INVITE_USED);
    }
    journal_free(&j);
}

/* ------------------------------------------------------------ 4. limits */

static void test_limits(void)
{
    static gz_lobby_host_t h, open_h, nosig, wrong;
    uint8_t inv[GZ_LOBBY_INVITE_LEN], junk[GZ_LOBBY_INVITE_LEN];
    gz_lobby_msg_t g;
    int i;
    CLOCK = T0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    /* the third refused join on one connection closes it; nothing more is answered there */
    memset(junk, 0x11, sizeof junk);
    CHECK(join(&h, 30, 1, NULL, 0) == GZ_OK && status_to(30, &g) && !refused_conn(30));
    CHECK(join(&h, 30, 0, junk, sizeof junk) == GZ_OK && status_to(30, &g) && !refused_conn(30));
    CHECK(join(&h, 30, 0, junk, 10) == GZ_OK && refused_conn(30) && !status_to(30, &g));
    CHECK(join(&h, 30, 0, junk, sizeof junk) == GZ_OK && A.l.count == 0);
    CHECK(seat(&h, 30) == NULL);
    /* the bound on invitations a lobby issues */
    for (i = 0; i < GZ_LOBBY_MAX_INVITES; i++) CHECK(issue(&h, T0S + 3600, inv));
    acts_reset();
    CHECK(gz_lobby_host_invite(&h, T0S + 3600, inv, &A.l) == GZ_OK && !saves_any());
    CHECK(A.l.count == 1 && A.s[0].kind == GZ_ACTION_NOTIFY && A.s[0].u.notify.code == GZ_NOTE_COMMAND_REFUSED &&
          A.s[0].u.notify.bytes.data[0] == GZ_CMD_INVITE);
    CHECK(h.n_invites == GZ_LOBBY_MAX_INVITES);
    /* no issue in an open lobby, or for an expiry not after now */
    host_open(&open_h, 0, T1, T1N, T2, T2N);
    acts_reset();
    CHECK(gz_lobby_host_invite(&open_h, T0S + 3600, inv, &A.l) == GZ_OK && !saves_any() && open_h.n_invites == 0);
    {
        static gz_lobby_host_t x;
        host_open(&x, 1, T1, T1N, T2, T2N);
        acts_reset();
        CHECK(gz_lobby_host_invite(&x, CLOCK / 1000, inv, &A.l) == GZ_OK && !saves_any() && x.n_invites == 0);
        CHECK(issue(&x, CLOCK / 1000 + 1, inv));
        /* the issued invitation: id, expiry, a signature by the lobby's host key over the spec's hash */
        {
            uint8_t msg[32];
            gz_lobby_invite_hash(x.scope, inv, CLOCK / 1000 + 1, msg);
            CHECK(gz_lw_get(inv + GZ_LOBBY_INVITE_ID, 8) == CLOCK / 1000 + 1);
            CHECK(lt_verify(NULL, HOST.key[1].pub, msg, inv + GZ_LOBBY_INVITE_ID + 8));
            CHECK(gz_lobby_host_invite_known(&x, inv));
        }
        /* saved, then the notice with the same 88 bytes */
        {
            int at_save = -1, at_note = index_of(GZ_ACTION_NOTIFY, 0);
            CHECK(saved(GZ_REC_INVITE_ISSUED, &at_save) && at_note > at_save);
            CHECK(A.s[at_note].u.notify.code == GZ_NOTE_INVITE && A.s[at_note].u.notify.bytes.len == GZ_LOBBY_INVITE_LEN &&
                  memcmp(A.s[at_note].u.notify.bytes.data, inv, GZ_LOBBY_INVITE_LEN) == 0);
        }
        /* closed lobbies issue none */
        acts_reset();
        CHECK(gz_lobby_host_cancel(&x, 2, &A.l) == GZ_OK);
        acts_reset();
        CHECK(gz_lobby_host_invite(&x, T0S + 3600, inv, &A.l) == GZ_OK && !saves_any());
    }
    /* without the invitation signer, or with one of another key: no key, nothing saved */
    host_new(&nosig, 1, 0);
    acts_reset();
    CHECK(gz_lobby_host_open(&nosig, T1, T1N, T2, T2N, &A.l) == GZ_OK);
    acts_reset();
    CHECK(gz_lobby_host_invite(&nosig, T0S + 3600, inv, &A.l) == GZ_OK && !saves_any() && nosig.n_invites == 0);
    CHECK(A.l.count == 1 && A.s[0].kind == GZ_ACTION_NOTIFY && A.s[0].u.notify.code == GZ_NOTE_NO_KEY);
    host_new(&wrong, 1, 1);
    wrong.cfg.invite_ctx = &OTHERKEY;
    acts_reset();
    CHECK(gz_lobby_host_open(&wrong, T1, T1N, T2, T2N, &A.l) == GZ_OK);
    acts_reset();
    CHECK(gz_lobby_host_invite(&wrong, T0S + 3600, inv, &A.l) == GZ_OK && !saves_any() && wrong.n_invites == 0);
    CHECK(A.l.count == 1 && A.s[0].u.notify.code == GZ_NOTE_NO_KEY);
    /* bad arguments are errors (bugs) */
    acts_reset();
    CHECK(gz_lobby_host_invite(NULL, 1, inv, &A.l) == GZ_ERR_ARGUMENT);
    CHECK(gz_lobby_host_invite(&h, 1, NULL, &A.l) == GZ_ERR_ARGUMENT);
    CHECK(gz_lobby_host_invite(&h, 1, inv, NULL) == GZ_ERR_ARGUMENT);
    CHECK(gz_lobby_host_invite_known(NULL, inv) == 0 && gz_lobby_host_invite_known(&h, NULL) == 0);
}

/* The edges of the checks: a table row not yet issued, a near copy asked of the other lobbies, the states that
 * issue, a repeated draw. */
static void test_edges(void)
{
    static gz_lobby_host_t h;
    uint8_t inv[GZ_LOBBY_INVITE_LEN], zero[GZ_LOBBY_INVITE_LEN], alt[GZ_LOBBY_INVITE_LEN];
    uint64_t ctr;
    int st;
    CLOCK = T0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    CHECK(issue(&h, T0S + 3600, inv));
    /* an invitation of all zero bytes is no row of the table, also the unused row after the last issued one */
    memset(zero, 0, sizeof zero);
    CHECK(join(&h, 1, 1, zero, sizeof zero) == GZ_OK);
    expect_refused(&h, 1, GZ_LOBBY_R_INVITE_FORGED);
    CHECK(gz_lobby_host_invite_known(&h, zero) == 0);
    /* what the other lobbies are asked (reason 22): the whole invitation as issued, not its id alone */
    CHECK(gz_lobby_host_invite_known(&h, inv) == 1);
    memcpy(alt, inv, sizeof alt);
    alt[GZ_LOBBY_INVITE_ID + 7] ^= 1;                 /* the expiry */
    CHECK(gz_lobby_host_invite_known(&h, alt) == 0);
    memcpy(alt, inv, sizeof alt);
    alt[GZ_LOBBY_INVITE_ID + 8 + 63] ^= 1;            /* the signature */
    CHECK(gz_lobby_host_invite_known(&h, alt) == 0);
    memcpy(alt, inv, sizeof alt);
    alt[0] ^= 1;                                      /* the id */
    CHECK(gz_lobby_host_invite_known(&h, alt) == 0);
    /* a draw that repeats an issued id issues nothing (here the first row's) */
    ctr = RAND_CTR;
    RAND_CTR = 1;
    while (RAND_CTR < ctr) {                          /* find the draw that gave row 0 */
        uint64_t at = RAND_CTR;
        uint8_t d[GZ_LOBBY_INVITE_ID];
        c_rand(NULL, GZ_RANDOM_ORDINARY, d, sizeof d);
        if (memcmp(d, h.invites[0].id, sizeof d) == 0) { RAND_CTR = at; break; }
    }
    CHECK(RAND_CTR < ctr);
    acts_reset();
    CHECK(gz_lobby_host_invite(&h, T0S + 3600, alt, &A.l) == GZ_OK && !saves_any() && h.n_invites == 1);
    CHECK(A.l.count == 1 && A.s[0].kind == GZ_ACTION_NOTIFY && A.s[0].u.notify.code == GZ_NOTE_COMMAND_REFUSED);
    RAND_CTR = ctr;
    /* the states that issue: Open to Signing (a standby may still be seated); none from Funding on */
    for (st = GZ_LOBBY_OPEN; st <= GZ_LOBBY_FAILED; st++) {
        int was = h.state;
        uint16_t n = h.n_invites;
        h.state = st;
        acts_reset();
        CHECK(gz_lobby_host_invite(&h, T0S + 3600, alt, &A.l) == GZ_OK);
        CHECK((saved(GZ_REC_INVITE_ISSUED, NULL) != NULL) == (st <= GZ_LOBBY_SIGNING));
        CHECK(h.n_invites == n + (st <= GZ_LOBBY_SIGNING));
        h.state = was;
    }
}

/* ------------------------------------------------- 5. an open lobby as before */

static void test_open_unchanged(void)
{
    static gz_lobby_host_t a, b;
    static uint8_t s0[1 << 16], s1[1 << 16];
    uint8_t junk[300];
    const gz_record_t *op;
    const uint8_t *v;
    size_t n, n0, n1;
    memset(junk, 0x42, sizeof junk);
    CLOCK = T0;
    host_open(&a, 0, T1, T1N, T2, T2N);
    op = saved(GZ_REC_LOBBY_OPENED, NULL);
    CHECK(op && !lt_rec_field(op->bytes.data, op->bytes.len, 12, &v, &n));
    CHECK(a.invite_only == 0);
    for (size_t len = 0; len <= sizeof junk; len += 50) {
        int who = 1 + (int)(len / 50);
        CLOCK = T0;
        host_open(&b, 0, T1, T1N, T2, T2N);
        CLOCK = T0;
        CHECK(join(&b, who, 1, NULL, 0) == GZ_OK);
        n0 = snap(s0, sizeof s0, 0);
        CLOCK = T0;
        host_open(&b, 0, T1, T1N, T2, T2N);
        CLOCK = T0;
        CHECK(join(&b, who, 1, junk, len) == GZ_OK);   /* len 0: an empty record 9 */
        n1 = snap(s1, sizeof s1, 0);
        CHECK(n0 > 0 && n0 == n1 && memcmp(s0, s1, n0) == 0);
        CHECK(seat(&b, who) && seat(&b, who)->state == GZ_SEAT_JOINED && !seat(&b, who)->has_invite);
        {
            const gz_record_t *sr = saved(GZ_REC_SEAT, NULL);
            CHECK(sr && !lt_rec_field(sr->bytes.data, sr->bytes.len, 24, &v, &n));
        }
    }
}

/* -------------------------------------------------------- 6. damaged storage */

static void test_damaged(void)
{
    static gz_lobby_host_t h, r;
    static journal_t j, open_j;
    uint8_t inv[GZ_LOBBY_INVITE_LEN], out[2048], one = 2;
    size_t n, k, ii;
    CLOCK = T0;
    j.n = 0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    keep(&j);
    CHECK(issue(&h, T0S + 3600, inv));
    keep(&j);
    CHECK(join(&h, 1, 1, inv, sizeof inv) == GZ_OK);
    keep(&j);
    CHECK(restore(&r, &j, 1) == GZ_OK);              /* as saved: taken */
    /* invite_issued at its row's largest size (an odd field 9 pads the engine's record to it) is read;
     * one byte more is not one the engine saved */
    for (ii = 0; ii < j.n && j.r[ii].type != GZ_REC_INVITE_ISSUED; ii++) {}
    CHECK(ii < j.n && j.r[ii].bytes.len < GZ_LOBBY_REC_MAX_INVITE - 2 &&
          gz_lobby_rec_max(GZ_REC_INVITE_ISSUED) == GZ_LOBBY_REC_MAX_INVITE);
    if (ii < j.n && j.r[ii].bytes.len < GZ_LOBBY_REC_MAX_INVITE - 2) {
        gz_record_t keep1 = j.r[ii];
        static const uint8_t pad[GZ_LOBBY_REC_MAX_INVITE];
        uint8_t big[GZ_LOBBY_REC_MAX_INVITE + 16];
        gz_lf_t f;
        gz_lr_t w;
        size_t padn, got;
        CHECK(gz_lf_read(keep1.bytes.data, keep1.bytes.len, NULL, &f) && f.v[1] && f.v[2] && f.v[3] && f.v[4]);
        for (padn = GZ_LOBBY_REC_MAX_INVITE - keep1.bytes.len - 2; padn <= GZ_LOBBY_REC_MAX_INVITE - keep1.bytes.len - 1;
             padn++) {
            gz_lr_start(&w, big, sizeof big, f.v[1]);
            gz_lr_put(&w, 4, f.v[2], f.n[2]);
            gz_lr_put(&w, 6, f.v[3], f.n[3]);
            gz_lr_put(&w, 8, f.v[4], f.n[4]);
            gz_lr_put(&w, 9, pad, padn);
            got = gz_lr_done(&w);
            j.r[ii].bytes.data = big; j.r[ii].bytes.len = got;
            if (padn == GZ_LOBBY_REC_MAX_INVITE - keep1.bytes.len - 2)
                CHECK(got == GZ_LOBBY_REC_MAX_INVITE && restore(&r, &j, 1) == GZ_OK);
            else
                CHECK(got == GZ_LOBBY_REC_MAX_INVITE + 1 && restore(&r, &j, 1) == GZ_ERR_CORRUPT);
        }
        j.r[ii] = keep1;
    }
    /* an issued record whose signature does not verify (a damaged journal) reads back, but its invitation
     * seats no one: the join checks the host key's signature, not only the saved copy */
    {
        static gz_lobby_host_t d;
        static journal_t dj;
        uint8_t bad[GZ_LOBBY_INVITE_LEN], rb2[GZ_LOBBY_REC_MAX_INVITE + 16];
        size_t q;
        dj.n = 0;
        CLOCK = T0;
        host_open(&d, 1, T1, T1N, T2, T2N);
        keep(&dj);
        CHECK(issue(&d, T0S + 3600, bad));
        keep(&dj);
        bad[GZ_LOBBY_INVITE_ID + 8 + 5] ^= 1;
        for (q = 0; q < dj.n && dj.r[q].type != GZ_REC_INVITE_ISSUED; q++) {}
        CHECK(q < dj.n);
        if (q < dj.n) {
            gz_record_t was = dj.r[q];
            dj.r[q].bytes.data = rb2;
            dj.r[q].bytes.len =
                lt_rec_with(was.bytes.data, was.bytes.len, 8, bad + GZ_LOBBY_INVITE_ID + 8, 64, rb2, sizeof rb2);
            CHECK(dj.r[q].bytes.len == was.bytes.len && restore(&d, &dj, 1) == GZ_OK && d.n_invites == 1);
            CHECK(join(&d, 1, 1, bad, sizeof bad) == GZ_OK);
            expect_refused(&d, 1, GZ_LOBBY_R_INVITE_FORGED);
            dj.r[q] = was;
        }
        journal_free(&dj);
    }
    /* the index of each record */
    size_t i_open = 0, i_inv = 1, i_seat = 2;
    CHECK(j.r[i_open].type == GZ_REC_LOBBY_OPENED && j.r[i_inv].type == GZ_REC_INVITE_ISSUED && j.r[i_seat].type == GZ_REC_SEAT);
#define DAMAGE(IDX, FLD_, VAL, VLEN) do { \
        gz_record_t keep_ = j.r[IDX]; \
        n = lt_rec_with(keep_.bytes.data, keep_.bytes.len, FLD_, VAL, VLEN, out, sizeof out); \
        CHECK(n > 0); \
        j.r[IDX].bytes.data = out; j.r[IDX].bytes.len = n; \
        CHECK(restore(&r, &j, 1) == GZ_ERR_CORRUPT); \
        j.r[IDX] = keep_; \
    } while (0)
    DAMAGE(i_open, 12, &one, 1);                      /* invitation-only must be 1 */
    DAMAGE(i_open, 12, inv, 2);                       /* and one byte */
    DAMAGE(i_inv, 4, inv, 15);                        /* invite_id of 16 */
    DAMAGE(i_inv, 6, inv, 7);                         /* expires_at of 8 */
    DAMAGE(i_inv, 8, inv, 63);                        /* signature of 64 */
    DAMAGE(i_inv, 8, NULL, 0);                        /* the signature is required */
    DAMAGE(i_seat, 24, inv, 15);                      /* the seat's invitation of 16 */
    {
        uint8_t other[16];
        memset(other, 0x77, 16);
        DAMAGE(i_seat, 24, other, 16);                /* one never issued */
    }
    /* the lobby_opened without field 12: the issued record and the seat's field 24 are out of place */
    DAMAGE(i_open, 12, NULL, 0);
    /* the same invitation issued twice */
    j.r[j.n] = j.r[i_inv];
    j.n++;
    CHECK(restore(&r, &j, 1) == GZ_ERR_CORRUPT);
    j.n--;
    /* a later seat record of the same seat without its invitation: a spent invitation is never unspent */
    n = lt_rec_with(j.r[i_seat].bytes.data, j.r[i_seat].bytes.len, 24, NULL, 0, out, sizeof out);
    j.r[j.n].type = GZ_REC_SEAT; j.r[j.n].bytes.data = out; j.r[j.n].bytes.len = n;
    j.n++;
    CHECK(restore(&r, &j, 1) == GZ_ERR_CORRUPT);
    j.n--;
    /* two seats on one invitation */
    {
        uint8_t out2[2048];
        size_t n2 = lt_rec_with(j.r[i_seat].bytes.data, j.r[i_seat].bytes.len, 4, MEM[2].key[2].pub, 33, out2, sizeof out2);
        j.r[j.n].type = GZ_REC_SEAT; j.r[j.n].bytes.data = out2; j.r[j.n].bytes.len = n2;
        j.n++;
        CHECK(restore(&r, &j, 1) == GZ_ERR_CORRUPT);
        j.n--;
    }
    /* 65 issued records */
    {
        static gz_lobby_host_t big;
        static journal_t bj;
        uint8_t x[GZ_LOBBY_INVITE_LEN];
        bj.n = 0;
        CLOCK = T0;
        host_open(&big, 1, T1, T1N, T2, T2N);
        keep(&bj);
        for (k = 0; k < GZ_LOBBY_MAX_INVITES; k++) { CHECK(issue(&big, T0S + 3600, x)); keep(&bj); }
        CHECK(restore(&r, &bj, 1) == GZ_OK && r.n_invites == GZ_LOBBY_MAX_INVITES);
        {   /* one more, with a fresh id */
            uint8_t out3[512];
            uint8_t id[16];
            memset(id, 0xee, 16);
            size_t n3 = lt_rec_with(bj.r[1].bytes.data, bj.r[1].bytes.len, 4, id, 16, out3, sizeof out3);
            bj.r[bj.n].type = GZ_REC_INVITE_ISSUED; bj.r[bj.n].bytes.data = out3; bj.r[bj.n].bytes.len = n3;
            bj.n++;
            CHECK(restore(&r, &bj, 1) == GZ_ERR_CORRUPT);
            bj.n--;
        }
        journal_free(&bj);
    }
    /* an open lobby's journal with an issued record or a seat's field 24 added */
    {
        static gz_lobby_host_t o;
        open_j.n = 0;
        CLOCK = T0;
        host_open(&o, 0, T1, T1N, T2, T2N);
        keep(&open_j);
        CHECK(join(&o, 1, 1, NULL, 0) == GZ_OK);
        keep(&open_j);
        CHECK(restore(&r, &open_j, 1) == GZ_OK && r.invite_only == 0);   /* the config cannot make it one */
        open_j.r[open_j.n++] = j.r[i_inv];
        CHECK(restore(&r, &open_j, 0) == GZ_ERR_CORRUPT);
        open_j.n--;
        {
            gz_record_t seat1 = open_j.r[1];
            n = lt_rec_with(seat1.bytes.data, seat1.bytes.len, 24, inv, 16, out, sizeof out);
            open_j.r[1].bytes.data = out; open_j.r[1].bytes.len = n;
            CHECK(restore(&r, &open_j, 0) == GZ_ERR_CORRUPT);
            open_j.r[1] = seat1;                      /* journal_free frees what keep() copied */
        }
        journal_free(&open_j);
        open_j.n = 0;
    }
    journal_free(&j);
#undef DAMAGE
}

/* ------------------------------------------- the hostile case (HH-17) */

/* Strangers (members 24 to 47) try to take a seat for N inputs: no invitation, random bytes, a stolen spent
 * invitation, one altered by a bit, one of the other lobby, an expired one, truncated or padded ones, on fresh
 * and reused connections. Honest members (1 to 23) are given fresh invitations and join. Now and then the host
 * restarts from its journal. After every input: every seat holds a distinct invitation this lobby issued, no
 * stranger holds a seat, every refused join made no seat and saved nothing. */
static int hostile(unsigned long iters, uint64_t seed)
{
    static gz_lobby_host_t h, other;
    static journal_t j;
    static uint8_t issued[GZ_LOBBY_MAX_INVITES][GZ_LOBBY_INVITE_LEN], spent[GZ_LOBBY_MAX_INVITES][GZ_LOBBY_INVITE_LEN];
    uint8_t oinv[GZ_LOBBY_INVITE_LEN], expired[GZ_LOBBY_INVITE_LEN], b[GZ_LOBBY_INVITE_LEN + 32];
    int n_issued = 0, n_spent = 0, honest_next = 1, restarts = 0, fails = 0;
    unsigned long attempts = 0, refusals = 0, closes = 0, dropped = 0, honest = 0;
    sim_rng_t R;
    sim_rng_init(&R, seed, 17);
    CLOCK = T0;
    j.n = 0;
    host_open(&h, 1, T1, T1N, T2, T2N);
    keep(&j);
    host_open(&other, 1, U1, U1N, U2, U2N);
    ELSE = &other;
    acts_reset();
    CHECK(gz_lobby_host_invite(&other, T0S + 3600, oinv, &A.l) == GZ_OK);
    acts_reset();
    CHECK(gz_lobby_host_invite(&h, CLOCK / 1000 + 2, expired, &A.l) == GZ_OK);
    keep(&j);
    memcpy(issued[n_issued++], expired, sizeof expired);
    CLOCK += 3000;
    for (unsigned long it = 0; it < iters; it++) {
        uint32_t pick = sim_rng_below(&R, 100);
        if (pick < 6 && honest_next < 24 && n_issued < GZ_LOBBY_MAX_INVITES && seats_in(&h) < 7) {   /* never full: a full lobby refuses before it reads an invitation */
            /* an honest member, invited */
            uint8_t inv[GZ_LOBBY_INVITE_LEN];
            int who = honest_next++;
            acts_reset();
            if (gz_lobby_host_invite(&h, T0S + 3600, inv, &A.l) != GZ_OK || !saved(GZ_REC_INVITE_ISSUED, NULL)) { fails++; continue; }
            keep(&j);
            memcpy(issued[n_issued++], inv, sizeof inv);
            if (join(&h, who, 1, inv, sizeof inv) != GZ_OK) fails++;
            keep(&j);
            if (!seat(&h, who) || seat(&h, who)->state != GZ_SEAT_JOINED) { fails++; printf("honest member %d not seated\n", who); }
            else { memcpy(spent[n_spent++], inv, sizeof inv); honest++; }
        } else if (pick < 7) {
            /* a restart */
            static gz_lobby_host_t r;
            if (restore(&r, &j, (int)sim_rng_below(&R, 2)) != GZ_OK) { fails++; printf("restore refused\n"); }
            else { memcpy(&h, &r, sizeof h); restarts++; }
        } else {
            /* a stranger */
            int who = 24 + (int)sim_rng_below(&R, 24);
            size_t len = GZ_LOBBY_INVITE_LEN;
            const uint8_t *inv = b;
            int kind = (int)sim_rng_below(&R, 8), fresh = sim_rng_below(&R, 2) == 0;
            gz_lobby_seat_t *before = seat(&h, who);
            switch (kind) {
            case 0: inv = NULL; len = 0; break;
            case 1: sim_rng_fill(&R, b, GZ_LOBBY_INVITE_LEN); break;
            case 2: if (!n_spent) { inv = NULL; len = 0; break; }
                    memcpy(b, spent[sim_rng_below(&R, (uint64_t)n_spent)], GZ_LOBBY_INVITE_LEN); break;
            case 3: if (!n_spent) { inv = NULL; len = 0; break; }
                    memcpy(b, spent[sim_rng_below(&R, (uint64_t)n_spent)], GZ_LOBBY_INVITE_LEN);
                    b[sim_rng_below(&R, GZ_LOBBY_INVITE_LEN)] ^= (uint8_t)(1u << sim_rng_below(&R, 8)); break;
            case 4: memcpy(b, oinv, sizeof oinv); break;
            case 5: memcpy(b, expired, sizeof expired); break;
            case 6: memcpy(b, n_spent ? spent[0] : expired, GZ_LOBBY_INVITE_LEN); len = sim_rng_below(&R, GZ_LOBBY_INVITE_LEN); break;
            default: memcpy(b, n_spent ? spent[0] : expired, GZ_LOBBY_INVITE_LEN); memset(b + GZ_LOBBY_INVITE_LEN, 0, 32);
                     len = GZ_LOBBY_INVITE_LEN + 1 + sim_rng_below(&R, 31); break;
            }
            static const uint16_t want[8] = {GZ_LOBBY_R_INVITE_NEEDED, GZ_LOBBY_R_INVITE_FORGED, GZ_LOBBY_R_INVITE_USED,
                                             GZ_LOBBY_R_INVITE_FORGED, GZ_LOBBY_R_INVITE_ELSEWHERE,
                                             GZ_LOBBY_R_INVITE_EXPIRED, GZ_LOBBY_R_INVITE_MALFORMED,
                                             GZ_LOBBY_R_INVITE_MALFORMED};
            gz_lobby_msg_t g;
            if (fresh) CHECK(hin(&h, GZ_LIN_DISCONNECTED, who, NULL, 0) == GZ_OK);
            attempts++;
            if (join(&h, who, fresh, inv, len) != GZ_OK) fails++;
            if (refused_conn(who)) closes++;
            else if (status_to(who, &g)) {
                uint16_t w = inv ? want[kind] : GZ_LOBBY_R_INVITE_NEEDED;
                refusals++;
                /* the reason is the one this kind of attempt must get (a closed lobby, full: none here) */
                if (g.seat_state != GZ_SEAT_REFUSED || !g.has_reason || g.reason != w) {
                    fails++;
                    printf("stranger %d kind %d: seat %u reason %u, want %u\n", who, kind, g.seat_state, g.reason, w);
                }
            } else dropped++;                         /* no connection after a restart, or closed before */
            if (saves_any() || seat(&h, who) != before) { fails++; printf("stranger %d changed the seats (kind %d)\n", who, kind); }
        }
        /* the invariant */
        for (uint16_t i = 0; i < h.n_seats; i++) {
            const gz_lobby_seat_t *s = &h.seats[i];
            int honest_seat = 0;
            for (int m = 1; m < 24; m++) if (memcmp(s->ckey, MEM[m].key[2].pub, 33) == 0) honest_seat = 1;
            if (!honest_seat || !s->has_invite) { fails++; printf("a seat without an invitation or a stranger's\n"); }
            for (uint16_t k = 0; k < i; k++)
                if (h.seats[k].has_invite && memcmp(h.seats[k].invite_id, s->invite_id, 16) == 0) { fails++; printf("one invitation, two seats\n"); }
        }
        if (fails) break;
    }
    printf("HH-17 hostile: %lu inputs, %lu stranger joins (%lu refused with the expected reason, %lu closed, %lu on no "
           "connection), %lu honest seated, %d restarts, %d failures\n", iters, attempts, refusals, closes, dropped, honest,
           restarts, fails);
    CHECK(fails == 0 && honest > 0 && attempts > 0 && restarts > 0);
    journal_free(&j);
    ELSE = NULL;
    if (fails == 0 && check_failures == 0) printf("HH-17: no stranger took a seat\n");
    return check_done();
}

/* ---------------------------------------------- vector M5 (messages.md 11) */

static void test_vector_m5(void)
{
    uint8_t id[16], msg[32], want_hash[32], want[GZ_LOBBY_INVITE_LEN], sig[64];
    for (int i = 0; i < 16; i++) id[i] = (uint8_t)(i + 1);
    CHECK(lt_unhex("09556ce827a06fe7e9f6c106b403faddcca1e76a83ae19aed8a7db6c080bf9a6", want_hash, 32) == 32);
    CHECK(lt_unhex("0102030405060708090a0b0c0d0e0f10000000006af50180"
                   "35383e979afc0f4d8822541cedb005978f03f7717ffb639d841d8f8370c0313b"
                   "aa43642571b970f436fdf021ee364b5982d7aafa83c0bec5fc991ee3568b9e8b", want, sizeof want) == sizeof want);
    gz_lobby_invite_hash(SCOPE, id, 1794441600ull, msg);
    CHECK(memcmp(msg, want_hash, 32) == 0);
    CHECK(lt_sign(&HOST, 1, msg, sig) && memcmp(sig, want + 24, 64) == 0);   /* aux 0, as the vector */
    CHECK(lt_verify(NULL, HOST.key[1].pub, msg, want + 24));
    CHECK(memcmp(want, id, 16) == 0 && gz_lw_get(want + 16, 8) == 1794441600ull);
}

/* ------------------------------------------------------------------ main */

/* T1 with another lobby salt (another lobby of the same host), and its current record. */
static void other_terms(void)
{
    gz_terms_outer_t o;
    gz_terms_current_t c;
    CHECK(gz_terms_parse_outer(T1, T1N, &o) == GZ_TERMS_OK);
    o.lobby_salt[0] ^= 1;
    U1N = gz_terms_encode_outer(&o, U1, sizeof U1);
    CHECK(U1N > 0);
    gz_terms_outer_digest(U1, U1N, USCOPE);
    CHECK(gz_terms_decode_current(T2, T2N, NULL, &c) == GZ_TERMS_OK);
    memcpy(c.outer_digest, USCOPE, 32);
    U2N = gz_terms_encode_current(&c, U2, sizeof U2);
    CHECK(U2N > 0);
}

int main(int argc, char **argv)
{
    char label[64];
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&HOST, 0, sizeof HOST);
    lt_key(&HOST.key[1], "host");
    lt_key(&HOST.key[3], "host factory");
    lt_key(&OTHERKEY.key[1], "another host");
    for (int i = 0; i < NM; i++) {
        snprintf(label, sizeof label, "member %d contribution", i);
        lt_key(&MEM[i].key[2], label);
        snprintf(label, sizeof label, "member %d factory", i);
        lt_key(&MEM[i].key[3], label);
    }
    T1N = lt_unhex(LT_T1, T1, sizeof T1);
    T2N = lt_unhex(LT_T2, T2, sizeof T2);
    gz_terms_outer_digest(T1, T1N, SCOPE);
    other_terms();
    if (argc > 1 && strcmp(argv[1], "hostile") == 0)
        return hostile(argc > 2 ? strtoul(argv[2], NULL, 10) : 20000, argc > 3 ? strtoull(argv[3], NULL, 10) : 1);
    RUN_COUNTED(test_vector_m5);
    RUN_COUNTED(test_refusals);
    RUN_COUNTED(test_seats_like_open);
    RUN_COUNTED(test_member_presents);
    RUN_COUNTED(test_race_and_restart);
    RUN_COUNTED(test_limits);
    RUN_COUNTED(test_edges);
    RUN_COUNTED(test_open_unchanged);
    RUN_COUNTED(test_damaged);
    CHECK(OVERSIZE == 0);
    return check_done();
}
