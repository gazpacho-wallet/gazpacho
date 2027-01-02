/* The lobby in the composite (composite-node.md, step P4.2): whole nodes, a
 * host and its members, each a composite with real lobbies in its slots and
 * the signing stand-in behind the hand-off, wired to each other in one
 * process. What a node SENDs is delivered to its peer as a message, a
 * CONNECT brings a connection up on both sides, timers fire when the clock
 * reaches them, and every save is durable at once.
 *
 * Every case asserts outcomes: the states the lobbies reach, what storage
 * holds, what a peer is sent. And in every case no call of any node returns
 * an error (the engine rule). */
#include <gazpacho/node_exit.h>
#include "node_test.h"
#include "../lobby/lobby_test.h"
#include "internal.h"
#include "gazpacho/funding.h"
#include "gazpacho/tree_import.h"
#include "gazpacho/layout_tags.h"   /* test_breach_kept: an S3 record's sparse snapshot */
#include "../../signer/tests/d2_sign.h"   /* real MuSig2 finals of a held design-2 round: test signing lives under signer/ */
#include "../../signer/tests/node_keys.h"   /* test_reuse_outpoint's host: a whole node's keys, the long-term one too */
#include "../../program/view.h"   /* the program's view: GET /status's attention list from the node's notices */
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#define NN 7                    /* node 0 is the host; 1 to 5 members; 6 a scratch node */
#define SCRATCH 6
#define W_NOW0 1794441000000ull /* ten minutes before T1's deadline */
#define ADDR "192.0.2.1:9735"   /* a documentation address: nothing is dialled here */

typedef struct {
    int to;
    gz_link_t link;             /* as the receiver names it */
    uint16_t kind;
    uint8_t scope[32];
    uint8_t *rec;
    size_t len;
} wmsg_t;
typedef struct { uint64_t id, at; } wtimer_t;
typedef struct {
    int used, up, wanted, node;
    int closer;                 /* up -1: the node whose DISCONNECT is closing it */
    gz_link_t mlink;            /* the member's side: (its key, the host's) */
    uint32_t epoch, index;
} wconn_t;
typedef struct { int node; uint16_t kind; uint8_t to[33], scope[32]; uint8_t rec[2048]; size_t len; } wsent_t;

static h_t N[NN];
static int IDENT[NN], ALIVE[NN], PUB_FAIL[NN], SIGN_FAIL[NN], FORGETS[NN];
static uint32_t BAD_INDEX[NN];  /* an index whose key the port cannot give (an invalid child) */
static wmsg_t Q[8192];
static size_t NQ;
static wtimer_t T[NN][64];
static int NT[NN];
static wconn_t C[64];
static wsent_t SENT[4096];
static size_t NSENT;
static uint64_t NOW;
static int ERRORS;
static int LOSE_ACKS_OF;        /* the round_acks of this member are lost on their way (test_reuse_outpoint); 0: none */
static int UNSEATS[NN];         /* SET_SEATED 0 actions of each node */

/* ---- the view (P6a): the newest object of each (kind, id), as the program
 * keeps it; a restart forgets it, and what the next start emits must be no
 * older than what was released before (contract-v2.md 11). */
typedef struct {
    int used, stale, gone;
    uint16_t kind;
    char id[65];
    uint8_t b[6144];
    size_t len;
    uint64_t version, old;
} wview_t;
#define NV 320
static wview_t VW[NN][NV];
static int VIEW_ERRORS;
/* Node 1's notices also go to the program's own view (program/view.c), cleared at each of its starts as the program
 * clears it: GET /status's attention list as the program builds it (re-reviews of #137, round 5, review A's L7). */
static gzp_view_t PV1;
/* The last command-result notice of each node, as the program gets it. */
static uint8_t RES[NN][2600];
static size_t RES_LEN[NN];

static void view_keep(int n, uint16_t kind, gz_bytes_t b)
{
    gz_bytes_t v;
    wview_t *w = NULL;
    char id[65];
    uint64_t ver;
    if (gz_rec_find(b, GZ_VIEW_REC_ID, &v) != 1 || v.len < 1 || v.len > 64 || b.len > sizeof VW[0][0].b) {
        VIEW_ERRORS++;
        return;
    }
    memcpy(id, v.data, v.len);
    id[v.len] = 0;
    for (int k = 0; k < NV && !w; k++)
        if (VW[n][k].used && VW[n][k].kind == kind && !strcmp(VW[n][k].id, id)) w = &VW[n][k];
    for (int k = 0; k < NV && !w; k++)
        if (!VW[n][k].used) w = &VW[n][k];
    if (!w || gz_rec_find(b, GZ_VIEW_REC_VERSION, &v) != 1 || v.len != 8) {
        VIEW_ERRORS++;
        return;
    }
    ver = gz_get_u64(v.data);
    if (w->used && ver <= (w->stale ? w->old : w->version)) {
        printf("view %d kind %u %s: version %llu not above %llu\n", n, (unsigned)kind, id, (unsigned long long)ver,
               (unsigned long long)(w->stale ? w->old : w->version));
        VIEW_ERRORS++;
    }
    w->used = 1;
    w->kind = kind;
    memcpy(w->id, id, sizeof id);
    w->stale = 0;
    w->version = ver;
    w->gone = gz_rec_find(b, GZ_VIEW_REC_GONE, &v) == 1;
    memcpy(w->b, b.data, b.len);
    w->len = b.len;
    if (n == 1) {
        char pid[GZP_VIEW_ID_MAX + 1];
        (void)gzp_view_apply(&PV1, kind, b.data, b.len, pid);
    }
}

static void view_restart(int n)
{
    if (n == 1) gzp_view_clear(&PV1);
    for (int k = 0; k < NV; k++)
        if (VW[n][k].used) {
            VW[n][k].stale = 1;
            VW[n][k].old = VW[n][k].version;
        }
}

static wview_t *view_of(int n, uint16_t kind, const char *id)
{
    for (int k = 0; k < NV; k++)
        if (VW[n][k].used && !VW[n][k].stale && VW[n][k].kind == kind && !strcmp(VW[n][k].id, id)) return &VW[n][k];
    return NULL;
}

static int vf(const wview_t *w, uint64_t type, gz_bytes_t *v)
{
    gz_bytes_t b;
    if (!w) return 0;
    b.data = w->b;
    b.len = w->len;
    return gz_rec_find(b, type, v) == 1;
}

static int vf8(const wview_t *w, uint64_t type)
{
    gz_bytes_t v;
    return vf(w, type, &v) && v.len >= 1 ? v.data[0] : -1;
}

/* GET /status's attention item `id` as the program builds it from node 1's notices (program/view.c), or NULL. */
static const gz_api_attention *pv_att(const char *id)
{
    static gzp_attention_t a;
    gzp_view_attention(&PV1, &a);
    for (int i = 0; i < a.n; i++)
        if (!strcmp(a.item[i].id, id)) return &a.item[i];
    return NULL;
}

/* 1 if the program's item `id` is up with this code and says what node 1's notice says: the lobby's local id (and
 * `joined`) when the notice names one, none when it does not, and the host key in its params when it gives one. */
static int pv_agrees(const char *id, const char *code)
{
    static const char HX[] = "0123456789abcdef";
    const wview_t *w = view_of(1, GZ_VIEW_ATTENTION, id);
    const gz_api_attention *a = pv_att(id);
    gz_bytes_t v;
    char hx[67];
    if (!w || w->gone || !a || !a->code || strcmp(a->code, code) != 0) return 0;
    if (vf(w, GZ_VAT_LOBBY, &v)) {
        if (!a->lobby_id || strlen(a->lobby_id) != v.len || memcmp(a->lobby_id, v.data, v.len) != 0 || !a->lobby_role ||
            strcmp(a->lobby_role, "joined") != 0)
            return 0;
    } else if (a->lobby_id) return 0;
    if (vf(w, GZ_VAT_HOST_KEY, &v)) {
        if (v.len != 33) return 0;
        for (int i = 0; i < 33; i++) { hx[2 * i] = HX[v.data[i] >> 4]; hx[2 * i + 1] = HX[v.data[i] & 15]; }
        hx[66] = 0;
        if (!a->params_json || !strstr(a->params_json, hx)) return 0;
    }
    return 1;
}

/* ---- keys ------------------------------------------------------------------ */

static int node_of(void *ctx) { return (int)((h_t *)ctx - N); }

static void wkey(int ident, uint32_t epoch, uint32_t index, lt_key_t *k)
{
    char l[64];
    snprintf(l, sizeof l, "node %d epoch %u index %u", ident, (unsigned)epoch, (unsigned)index);
    lt_key(k, l);
}

/* The host's long-term key. With W_HOST_NK the host node's ports are signer/tests/node_keys.h's (test_reuse_outpoint)
 * and this is that key's public half alone: the node signs by itself, no test function signs in its name. */
static int W_HOST_NK;
static void whost(lt_key_t *k)
{
    lt_key(k, "node 0 host key");
    if (!W_HOST_NK) return;
    memset(k, 0, sizeof *k);
    CHECK(nk_pub_of(NK.host_index, k->pub));
}

/* Every public key the key port gave, per node (K1 stage 3: when a factory key is derived). */
static struct { uint32_t epoch, index; } PUB_LOG[NN][256];
static int NPUB[NN];

static int w_pub(void *ctx, uint32_t epoch, uint32_t index, uint8_t pub[33])
{
    lt_key_t k;
    int n = node_of(ctx);
    if (PUB_FAIL[n] || (BAD_INDEX[n] && index == BAD_INDEX[n])) return 0;
    if (NPUB[n] < 256) { PUB_LOG[n][NPUB[n]].epoch = epoch; PUB_LOG[n][NPUB[n]].index = index; NPUB[n]++; }
    wkey(IDENT[n], epoch, index, &k);
    memcpy(pub, k.pub, 33);
    return 1;
}

static int w_host_pub(void *ctx, uint8_t pub[33])
{
    lt_key_t k;
    if (IDENT[node_of(ctx)] != 0) return 0;
    whost(&k);
    memcpy(pub, k.pub, 33);
    return 1;
}

static int w_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    (void)ctx;
    return lt_verify(NULL, pub, msg, sig);
}

static int w_point(void *ctx, const uint8_t pub[33]) { return lt_point_ok(ctx, pub); }

static int SIGNS[NN];          /* member signatures of each node (w_sign) */
/* The wallet port's dry run of a host's funding (cfg.funds.can_plan), per node: 0 enough,
 * 1 short, 2 cannot tell; W_NO_WALLET: the next w_node has no port at all. */
static int FUNDS[NN], W_NO_WALLET;
static uint64_t FUNDS_ASKED[NN];
static gz_wallet_port_t WWALLET[NN];

static int w_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins);

static int w_sign(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t msg[32], uint8_t sig[64])
{
    static const uint8_t aux[32];
    lt_key_t k;
    int n = node_of(ctx);
    if (SIGN_FAIL[n]) return 0;
    if (!host) SIGNS[n]++;
    if (host) {
        if (IDENT[n] != 0) return 0;
        whost(&k);
    } else {
        wkey(IDENT[n], epoch, index, &k);
    }
    return secp256k1_schnorrsig_sign32(lt_ctx(), sig, msg, &k.kp, aux);
}

static int w_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    int n = node_of(ctx);
    (void)feerate;
    FUNDS_ASKED[n] = amount;
    if (FUNDS[n] == 2) return -1;
    *n_coins = 1;
    *have_sat = FUNDS[n] == 1 ? amount / 2 : amount + 100000;
    return FUNDS[n] == 1 ? 0 : 1;
}

static void w_forget(void *ctx, const uint8_t scope[32])
{
    (void)scope;
    FORGETS[node_of(ctx)]++;
}

/* ---- the world --------------------------------------------------------------- */

static wconn_t *conn_of_member_key(const uint8_t key[33])
{
    for (int i = 0; i < 64; i++)
        if (C[i].used && !memcmp(C[i].mlink.local.key, key, 33)) return &C[i];
    return NULL;
}

static void fail_node(int n, const char *what, gz_status_t st)
{
    ERRORS++;
    printf("node %d: %s returned %d (error area 0x%04x)\n", n, what, (int)st, (unsigned)gz_node_error_area(N[n].n));
}

/* ---- the activity ledger's oracle (local-api.md 19; core/node/activity.c) ----
 * Read independently of the node from what storage holds: in every batch, each
 * act record has its entry IN THAT BATCH, of an allowed kind and naming the
 * act's lobby (or the act had its entry already: one entry per act), and each
 * entry is an act's (no orphan). Entry numbers run 1, 2, 3, ... across the
 * node's whole storage, restarts included: replay rebuilds the count. */
typedef struct {
    uint64_t num, at;
    uint8_t kind, who, rule;
    char lobby[GZ_LOCAL_ID_MAX + 1];
    gz_bytes_t facts, outer, current, cond;
} went_t;
static size_t LG_AT[NN];
static uint64_t LG_NUM[NN];
static int LG_ERRORS;
static struct { uint8_t scope[32]; char id[GZ_LOCAL_ID_MAX + 1]; } LG_LID[NN][96];
static int LG_NLID[NN];
static uint64_t LG_IDS[NN][1024];   /* the identities of the re-savable acts that have their entry */
static int LG_NIDS[NN];

static int went_read(const gz_record_t *r, went_t *e)
{
    gz_bytes_t b = r->bytes, v;
    memset(e, 0, sizeof *e);
    if (r->type != GZ_RECORD_ACTIVITY || !gz_rec_valid(b)) return 0;
    if (gz_rec_find(b, GZ_ACTF_NUMBER, &v) != 1 || v.len != 8) return 0;
    e->num = gz_get_u64(v.data);
    if (gz_rec_find(b, GZ_ACTF_AT, &v) != 1 || v.len != 8) return 0;
    e->at = gz_get_u64(v.data);
    if (gz_rec_find(b, GZ_ACTF_KIND, &v) != 1 || v.len != 1) return 0;
    e->kind = v.data[0];
    if (gz_rec_find(b, GZ_ACTF_WHO, &v) != 1 || v.len != 1) return 0;
    e->who = v.data[0];
    if (gz_rec_find(b, GZ_ACTF_RULE, &v) == 1) e->rule = v.len == 1 ? v.data[0] : 0xff;
    if (gz_rec_find(b, GZ_ACTF_LOBBY, &v) == 1 && v.len <= GZ_LOCAL_ID_MAX) memcpy(e->lobby, v.data, v.len);
    if (gz_rec_find(b, GZ_ACTF_FACTS, &e->facts) == 1 && !gz_rec_valid(e->facts)) return 0;
    (void)gz_rec_find(b, GZ_ACTF_OUTER, &e->outer);
    (void)gz_rec_find(b, GZ_ACTF_CURRENT, &e->current);
    (void)gz_rec_find(b, GZ_ACTF_CONDITIONS, &e->cond);
    return 1;
}

static const char *lg_lid(int n, const uint8_t *scope)
{
    for (int k = LG_NLID[n] - 1; scope && k >= 0; k--)
        if (!memcmp(LG_LID[n][k].scope, scope, 32)) return LG_LID[n][k].id;
    return NULL;
}

static uint64_t lg_fnv(uint64_t h, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

/* A record that may be saved again for the same act (a funding status saved again with a new deadline or
 * height, the same spend-back again), its identity: the status and txid, or the spend-back's bytes; a round's
 * release, its round id; a start, its check id; a values version, its number; an exit's spend, its txid. 0 for every other act record:
 * each of those is an act of its own, and has an entry of its own, always (review qr186 H1). */
static uint64_t lg_ident(const gz_record_t *r)
{
    gz_bytes_t v, w;
    uint64_t h = lg_fnv(0xcbf29ce484222325ull, (const uint8_t *)&r->type, sizeof r->type);
    switch (r->type) {
    case GZ_FUND_REC_STATUS:
        if (gz_rec_find(r->bytes, 6, &v) != 1 || gz_rec_find(r->bytes, 4, &w) != 1) return 0;
        h = lg_fnv(lg_fnv(h, v.data, v.len), w.data, w.len);
        if (gz_rec_find(r->bytes, 32, &v) == 1) h = lg_fnv(h, v.data, v.len);
        return h;
    case GZ_SIGN_REC_EXPOSURE:
        return gz_rec_find(r->bytes, 2, &v) == 1 ? lg_fnv(h, v.data, v.len) : 0;
    case GZ_XE_REC_SPEND:   /* the same spend refused or sent again: its what, verdict and txid */
        if (gz_rec_find(r->bytes, 2, &v) != 1 || gz_rec_find(r->bytes, 12, &w) != 1) return 0;
        h = lg_fnv(lg_fnv(h, v.data, v.len), w.data, w.len);
        return gz_rec_find(r->bytes, 4, &v) == 1 ? lg_fnv(h, v.data, v.len) : 0;
    case GZ_REC_START_SENT:
    case GZ_REC_TERMS_VERSION:
        return gz_rec_find(r->bytes, 4, &v) == 1 ? lg_fnv(h, v.data, v.len) : 0;
    case 0x00050016u:   /* chan_spend: a breach told again judges the same penalties, its entries written once */
        return gz_rec_find(r->bytes, 9, &v) == 1 && v.len >= 32 ? lg_fnv(h, v.data, 32) : 0;
    default:
        return 0;
    }
}

static int lg_seen(int n, uint64_t id)
{
    for (int k = 0; id && k < LG_NIDS[n]; k++)
        if (LG_IDS[n][k] == id) return 1;
    return 0;
}

static void lg_fail(int n, size_t b, const char *what, unsigned x)
{
    if (LG_ERRORS++ < 10) printf("ledger: node %d batch %zu: %s (%u)\n", n, b, what, x);
}

/* The kinds an act record allows (0: not an act); *scope its lobby, NULL if the record names none. */
static int lg_allowed(int n, const h_batch_t *bt, const gz_record_t *r, uint8_t ks[4], const uint8_t **scope)
{
    gz_bytes_t v, s, w;
    int host = N[n].n->cfg.host;
    *scope = gz_rec_find(r->bytes, 2, &s) == 1 && s.len == 32 ? s.data : NULL;
    switch (r->type) {
    case GZ_REC_LOBBY_OPENED: ks[0] = GZ_ACT_LOBBY_OPENED; return 1;
    case GZ_REC_JOINED: ks[0] = GZ_ACT_JOINED; return 1;
    case GZ_REC_START_SENT: ks[0] = GZ_ACT_READY_CHECK_RUN; return 1;
    case GZ_REC_WATCH_DROPPED: ks[0] = GZ_ACT_DROPPED_FOR_ROOM; return 1;
    case GZ_REC_HOST_FAULT: ks[0] = GZ_ACT_HOST_FAULT_EVIDENCE; return 1;
    case GZ_REC_TERMS_VERSION: ks[0] = GZ_ACT_VALUES_MOVED; return 1;
    case GZ_REC_READY_SENT:
        if (gz_rec_find(r->bytes, 4, &v) == 1) ks[0] = GZ_ACT_READIED;
        else if (gz_rec_find(r->bytes, 6, &v) == 1 && v.len == 2) ks[0] = gz_get_u16(v.data) == 1 ? GZ_ACT_REFUSED : GZ_ACT_UNREADIED;
        else return 0;
        return 1;
    case GZ_REC_LOBBY_ENDED:
        for (size_t k = 0; k < bt->n; k++)   /* a drop's leave: the drop's entry tells it */
            if (bt->recs[k].type == GZ_REC_WATCH_DROPPED && gz_rec_find(bt->recs[k].bytes, 2, &v) == 1 && *scope &&
                v.len == 32 && !memcmp(v.data, *scope, 32))
                return 0;
        ks[0] = GZ_ACT_LEFT; ks[1] = GZ_ACT_REFUSED; ks[2] = GZ_ACT_REMOVED_BY_HOST; ks[3] = GZ_ACT_LOBBY_CANCELLED;
        return 4;
    case GZ_SIGN_REC_EXPOSURE:
        if (host) return 0;
        *scope = NULL;
        ks[0] = GZ_ACT_SIGNED;
        return 1;
    case GZ_FUND_REC_STATUS:
        if (gz_rec_find(r->bytes, 6, &v) != 1 || v.len != 1) return 0;
        switch (v.data[0]) {
        case GZ_FUND_ST_BROADCAST: ks[0] = GZ_ACT_FUNDED; return 1;
        case GZ_FUND_ST_LIVE: case GZ_FUND_ST_LIVE_LATE: ks[0] = GZ_ACT_FACTORY_LIVE; return 1;
        case GZ_FUND_ST_DEAD: ks[0] = GZ_ACT_CREATION_DEAD; return 1;
        case GZ_FUND_ST_ABANDONED: ks[0] = GZ_ACT_FUNDING_SPENT_BACK; ks[1] = GZ_ACT_CREATION_ABANDONED; return 2;
        case GZ_FUND_ST_FAILED: ks[0] = GZ_ACT_CREATION_ABANDONED; return 1;
        default: return 0;
        }
    case GZ_XE_REC_SPEND:   /* an exit's automatic spend: one entry each, of its what (field 2), or asked (verdict 2) */
        if (gz_rec_find(r->bytes, 2, &v) != 1 || v.len != 1 || gz_rec_find(r->bytes, 12, &s) != 1 || s.len != 1) return 0;
        if (v.data[0] < 1 || v.data[0] > 4) return 0;   /* 5 and 6 have no entry yet (activity.c exit_act) */
        *scope = gz_rec_find(r->bytes, 0, &w) == 1 && w.len == 32 ? w.data : NULL;
        ks[0] = s.data[0] == 2 ? GZ_ACT_SPEND_ASKED : v.data[0] == 1 ? GZ_ACT_EXIT_STEP_SENT
              : v.data[0] == 2 ? GZ_ACT_PAYOUT_SENT : v.data[0] == 3 ? GZ_ACT_FEE_BUMPED : GZ_ACT_HOST_RECOVERY_SWEPT;
        return 1;
    case 0x00050016u:   /* chan_spend: its entries are for the penalties judged, one ladder in these worlds */
        if (host || gz_rec_find(r->bytes, 9, &v) != 1 || !v.len) return 0;
        *scope = NULL;
        ks[0] = GZ_ACT_OLD_STATE_ANSWERED; ks[1] = GZ_ACT_SPEND_ASKED;
        return 2;
    default: return 0;
    }
}

/* The oracle's own two answers for an automatic spend over the fee cap, each in its one place: an exit's (exit_spend, verdict
 * 2) is asked and not sent, and names its factory; a breach's (chan_spend) has an entry where it judges a penalty and
 * none where its list is there and empty; a host's has none. */
static void test_ledger_spends(void)
{
    static gz_node_t node;
    gz_node_t *was = N[1].n;
    static const uint8_t one[1] = {1}, two[1] = {2}, five[1] = {5};
    uint8_t scope[32], pen[32], b[256], ks[4] = {0};
    const uint8_t *s = NULL;
    h_batch_t bt;
    gz_record_t r;
    size_t at;
    memset(&node, 0, sizeof node);
    memset(&bt, 0, sizeof bt);
    memset(&r, 0, sizeof r);
    memset(scope, 0x5c, 32);
    memset(pen, 0x9e, 32);
    N[1].n = &node;
    r.bytes.data = b;
    for (int asked = 0; asked <= 1; asked++) {
        at = 0;
        CHECK(gz_rec_put(b, sizeof b, &at, 0, scope, 32) == GZ_OK && gz_rec_put(b, sizeof b, &at, 2, two, 1) == GZ_OK &&
              gz_rec_put(b, sizeof b, &at, 12, asked ? two : one, 1) == GZ_OK);
        r.type = GZ_XE_REC_SPEND;
        r.bytes.len = at;
        CHECK(lg_allowed(1, &bt, &r, ks, &s) == 1 && ks[0] == (asked ? GZ_ACT_SPEND_ASKED : GZ_ACT_PAYOUT_SENT));
        CHECK(s && !memcmp(s, scope, 32));
    }
    at = 0;
    CHECK(gz_rec_put(b, sizeof b, &at, 2, five, 1) == GZ_OK && gz_rec_put(b, sizeof b, &at, 12, two, 1) == GZ_OK);
    r.bytes.len = at;
    CHECK(lg_allowed(1, &bt, &r, ks, &s) == 0);               /* no entry of this kind yet */
    r.type = 0x00050016u;
    for (size_t len = 0; len <= 32; len += 32) {
        at = 0;
        CHECK(gz_rec_put(b, sizeof b, &at, 2, scope, 32) == GZ_OK && gz_rec_put(b, sizeof b, &at, 9, pen, len) == GZ_OK);
        r.bytes.len = at;
        CHECK(lg_allowed(1, &bt, &r, ks, &s) == (len ? 2 : 0));
        CHECK((lg_ident(&r) != 0) == (len != 0));
    }
    CHECK(ks[0] == GZ_ACT_OLD_STATE_ANSWERED && ks[1] == GZ_ACT_SPEND_ASKED && s == NULL);
    node.cfg.host = 1;
    CHECK(lg_allowed(1, &bt, &r, ks, &s) == 0);
    N[1].n = was;
}

static void ledger_oracle(int n)
{
    h_t *h = &N[n];
    if (!h->n) return;
    if (h->n_batches < LG_AT[n]) {   /* a new node on empty storage */
        LG_AT[n] = 0;
        LG_NUM[n] = 0;
        LG_NLID[n] = 0;
        LG_NIDS[n] = 0;
    }
    for (size_t b = LG_AT[n]; b < h->n_batches; b++) {
        const h_batch_t *bt = &h->batches[b];
        went_t e[64];
        if (bt->injected) {           /* the test's own: as another program left it; its entries are numbered */
            for (size_t k = 0; k < bt->n; k++) {
                went_t w;
                if (went_read(&bt->recs[k], &w) && w.num > LG_NUM[n]) LG_NUM[n] = w.num;
            }
            continue;
        }
        int ne = 0, used[64] = {0}, pause = 0;
        for (size_t k = 0; k < bt->n; k++) {
            gz_bytes_t s, id;
            const gz_record_t *r = &bt->recs[k];
            if (r->type == GZ_RECORD_LOCAL_IDS && gz_rec_find(r->bytes, 2, &s) == 1 && s.len == 32 &&
                gz_rec_find(r->bytes, 4, &id) == 1 && id.len <= GZ_LOCAL_ID_MAX && LG_NLID[n] < 96) {
                memcpy(LG_LID[n][LG_NLID[n]].scope, s.data, 32);
                memset(LG_LID[n][LG_NLID[n]].id, 0, sizeof LG_LID[n][0].id);
                memcpy(LG_LID[n][LG_NLID[n]].id, id.data, id.len);
                LG_NLID[n]++;
            }
            if (r->type == GZ_RECORD_PAUSE) pause++;
            if (r->type != GZ_RECORD_ACTIVITY) continue;
            if (ne == 64 || !went_read(r, &e[ne])) {
                lg_fail(n, b, "an entry that does not read", (unsigned)k);
                continue;
            }
            if (e[ne].num != LG_NUM[n] + 1) lg_fail(n, b, "entry numbers not consecutive", (unsigned)e[ne].num);
            LG_NUM[n] = e[ne].num;
            if (!e[ne].who || e[ne].who > GZ_WHO_THE_CHAIN || !e[ne].kind || e[ne].kind > GZ_ACT_MAX ||
                e[ne].rule > GZ_RULE_MAX)
                lg_fail(n, b, "an entry's codes", e[ne].kind);
            ne++;
        }
        for (size_t k = 0; k < bt->n; k++) {
            uint8_t ks[4] = {0, 0, 0, 0};
            const uint8_t *scope;
            int na = lg_allowed(n, bt, &bt->recs[k], ks, &scope), hit = -1;
            const char *lob = lg_lid(n, scope);
            if (!na) continue;
            for (int j = 0; j < ne && hit < 0; j++) {
                if (used[j]) continue;
                for (int q = 0; q < na; q++)
                    if (e[j].kind == ks[q] && (!lob || !strcmp(e[j].lobby, lob))) hit = j;
            }
            uint64_t id = lg_ident(&bt->recs[k]);
            if (hit >= 0 && bt->recs[k].type == GZ_REC_LOBBY_ENDED && !N[n].n->cfg.host) {
                /* A member's own end with reason 1 is the leave by the person's conditions, whenever it is
                 * applied: refused, under my_conditions, with its saved copy (second review of #186, M1). */
                gz_bytes_t st, rs;
                int cond_leave = gz_rec_find(bt->recs[k].bytes, 4, &st) == 1 && st.len == 1 && st.data[0] == 0 &&
                                 gz_rec_find(bt->recs[k].bytes, 6, &rs) == 1 && rs.len == 2 && gz_get_u16(rs.data) == 1 &&
                                 gz_rec_find(bt->recs[k].bytes, 10, &rs) != 1;
                if (cond_leave && (e[hit].kind != GZ_ACT_REFUSED || e[hit].rule != GZ_RULE_MY_CONDITIONS ||
                                   !e[hit].outer.len || !e[hit].cond.len))
                    lg_fail(n, b, "a conditions leave not told as a refusal with its saved copy", e[hit].kind);
            }
            if (hit >= 0 && !lg_seen(n, id)) {
                used[hit] = 1;
                if (id && LG_NIDS[n] < 1024) LG_IDS[n][LG_NIDS[n]++] = id;
            } else if (hit >= 0) {
                lg_fail(n, b, "a second entry for an act saved again", bt->recs[k].type);
                used[hit] = 1;
            } else if (!lg_seen(n, id)) {
                lg_fail(n, b, "an act without its entry in its batch", bt->recs[k].type);
            }
        }
        for (int j = 0; j < ne; j++) {
            if (used[j]) continue;
            if ((e[j].kind == GZ_ACT_PAUSED || e[j].kind == GZ_ACT_RESUMED) && pause) {
                pause--;
                continue;
            }
            lg_fail(n, b, "an entry with no act in its batch", e[j].kind);
        }
    }
    LG_AT[n] = h->n_batches;
}

/* Node n's entries of `kind` in storage (0: any), the newest into *last. */
static int lg_count(int n, uint8_t kind, went_t *last)
{
    int c = 0;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            went_t e;
            if (!went_read(&N[n].batches[b].recs[k], &e) || (kind && e.kind != kind)) continue;
            c++;
            if (last) *last = e;
        }
    return c;
}

static int lg_fact(const went_t *e, uint64_t t, gz_bytes_t *v) { return gz_rec_find(e->facts, t, v) == 1; }

/* Node n's ready_sent records in storage holding field `f` (4: a ready, 6: an unready). */
static int rs_count(int n, uint64_t f)
{
    int c = 0;
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            gz_bytes_t v;
            const gz_record_t *r = &N[n].batches[b].recs[k];
            c += r->type == GZ_REC_READY_SENT && gz_rec_find(r->bytes, f, &v) == 1;
        }
    return c;
}

/* What node `n` did since log entry `from`: its sends go on their way, its
 * CONNECTs and DISCONNECTs change the connections, its timers are kept. The
 * payloads are still in the node's list here. */
#define RAW_KEPT 8
static char RAW_LINE[NN][RAW_KEPT][1000];   /* each node's last chan-own-raw lines, whole (the log keeps 160 characters) */
static unsigned RAW_NEXT[NN];
static void post(int n, size_t from)
{
    h_t *h = &N[n];
    lt_key_t hk;
    whost(&hk);
    for (size_t i = from; i < h->n_log; i++) {
        const gz_action_t *a = &h->log[i].a;
        if (a->kind == GZ_ACTION_SEND) {
            wconn_t *c = conn_of_member_key(n == 0 ? a->u.send.link.remote.key : a->u.send.link.local.key);
            if (NSENT < 4096 && a->u.send.records.len <= sizeof SENT[0].rec) {
                wsent_t *s = &SENT[NSENT++];
                s->node = n;
                s->kind = a->u.send.kind;
                memcpy(s->to, a->u.send.link.remote.key, 33);
                memcpy(s->scope, a->u.send.scope, 32);
                s->len = a->u.send.records.len;
                if (s->len) memcpy(s->rec, a->u.send.records.data, s->len);
            }
            if (LOSE_ACKS_OF && n == LOSE_ACKS_OF && a->u.send.kind == GZ_KIND_ROUND_ACK) continue;
            if (!c || c->up != 1 || NQ == 8192) continue; /* no connection, or closing: the program drops it */
            wmsg_t *m = &Q[NQ++];
            m->to = n == 0 ? c->node : 0;
            if (n == 0) m->link = c->mlink;
            else m->link = h_link(hk.pub, c->mlink.local.key);
            m->kind = a->u.send.kind;
            memcpy(m->scope, a->u.send.scope, 32);
            m->len = a->u.send.records.len;
            m->rec = malloc(m->len + 1);
            if (m->len) memcpy(m->rec, a->u.send.records.data, m->len);
        } else if (a->kind == GZ_ACTION_CONNECT) {
            uint8_t pub[33];
            wconn_t *c;
            int k;
            if (!w_pub(h, a->u.connect.key_epoch, a->u.connect.key_index, pub)) continue;
            if (!(c = conn_of_member_key(pub))) {
                for (k = 0; k < 64 && C[k].used; k++) {}
                if (k == 64) continue;
                c = &C[k];
                memset(c, 0, sizeof *c);
                c->used = 1;
                c->node = n;
                c->mlink = h_link(pub, a->u.connect.host.key);
                c->epoch = a->u.connect.key_epoch;
                c->index = a->u.connect.key_index;
            }
            c->wanted = 1;
        } else if (a->kind == GZ_ACTION_DISCONNECT) {
            wconn_t *c = conn_of_member_key(n == 0 ? a->u.disconnect.link.remote.key : a->u.disconnect.link.local.key);
            if (!c) continue;
            if (n != 0) c->wanted = 0; /* the member's CONNECT stands no longer */
            if (c->up == 1) {          /* reported down to both sides at the next turn */
                c->up = -1;
                c->closer = n;
            }
        } else if (a->kind == GZ_ACTION_NOTIFY && a->u.notify.code == GZ_NOTIFY_LOG && !strncmp(h->log[i].text, "chan-own-raw", 12)) {
            h_text(a->u.notify.bytes, 0, RAW_LINE[n][RAW_NEXT[n]++ % RAW_KEPT], sizeof RAW_LINE[0][0]);
        } else if (a->kind == GZ_ACTION_NOTIFY && a->u.notify.code == GZ_NOTIFY_COMMAND_RESULT) {
            RES_LEN[n] = a->u.notify.bytes.len <= sizeof RES[0] ? a->u.notify.bytes.len : 0;
            if (RES_LEN[n]) memcpy(RES[n], a->u.notify.bytes.data, RES_LEN[n]);
        } else if (a->kind == GZ_ACTION_NOTIFY && (a->u.notify.code >> 16) == 1) {
            view_keep(n, (uint16_t)(a->u.notify.code & 0xffff), a->u.notify.bytes);
        } else if (a->kind == GZ_ACTION_SET_SEATED) {
            if (!a->u.set_seated.seated) UNSEATS[n]++;
        } else if (a->kind == GZ_ACTION_SET_TIMER) {
            int k;
            for (k = 0; k < NT[n] && T[n][k].id != a->u.set_timer.timer_id; k++) {}
            if (k == NT[n] && NT[n] < 64) NT[n]++;
            if (k < 64) {
                T[n][k].id = a->u.set_timer.timer_id;
                T[n][k].at = NOW + a->u.set_timer.delay_ms;
            }
        } else if (a->kind == GZ_ACTION_CANCEL_TIMER) {
            for (int k = 0; k < NT[n]; k++)
                if (T[n][k].id == a->u.cancel_timer.timer_id) T[n][k--] = T[n][--NT[n]];
        }
    }
    ledger_oracle(n);
}

/* Storage is fast here: every batch is confirmed at once, in order. */
static void confirm(int n)
{
    h_t *h = &N[n];
    while (h->n_pending && ALIVE[n]) {
        gz_event_t ev;
        size_t mark = h->n_log;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_STORAGE_CONFIRMED;
        ev.u.storage.batch = h->pending[0];
        memmove(h->pending, h->pending + 1, (--h->n_pending) * sizeof h->pending[0]);
        if (h_handle_raw(h, &ev) != GZ_OK) {
            fail_node(n, "a confirmation", h->last);
            return;
        }
        post(n, mark);
    }
}

static gz_status_t w_event(int n, const gz_event_t *ev)
{
    h_t *h = &N[n];
    size_t mark;
    if (!ALIVE[n]) return GZ_OK;
    if (h->n_log > H_MAX_LOG - 2000) h->n_log = 0; /* the log is a window: long runs start it again */
    mark = h->n_log;
    h->clock = NOW;
    if (h_handle_raw(h, ev) != GZ_OK) {
        fail_node(n, "an event", h->last);
        return h->last;
    }
    post(n, mark);
    confirm(n);
    return GZ_OK;
}

static int w_cmd(int n, uint16_t code, const h_arg_t *args, size_t na)
{
    h_t *h = &N[n];
    size_t mark = h->n_log;
    int status = 0;
    h->clock = NOW;
    if (h_cmd(h, code, args, na) != GZ_OK) {
        fail_node(n, "a command", h->last);
        return -1;
    }
    for (size_t i = mark; i < h->n_log; i++)
        if (h->log[i].a.kind == GZ_ACTION_NOTIFY && !strncmp(h->log[i].text, "result ", 7)) status = atoi(h->log[i].text + 7);
    post(n, mark);
    confirm(n);
    return status;
}

static void w_peer(int n, const gz_link_t *l, int up, int outbound, uint32_t epoch, uint32_t index)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = up ? GZ_EVENT_PEER_CONNECTED : GZ_EVENT_PEER_DISCONNECTED;
    ev.u.peer.link = *l;
    ev.u.peer.outbound = outbound;
    ev.u.peer.key_epoch = epoch;
    ev.u.peer.key_index = index;
    w_event(n, &ev);
}

static unsigned long DELIVERED[NN];
static void w_msg(int n, const gz_link_t *l, uint16_t kind, const uint8_t scope[32], const uint8_t *rec, size_t len)
{
    gz_event_t ev;
    DELIVERED[n]++;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    ev.u.message.link = *l;
    ev.u.message.kind = kind;
    memcpy(ev.u.message.scope, scope, 32);
    ev.u.message.records.data = rec;
    ev.u.message.records.len = len;
    w_event(n, &ev);
}

/* One turn: connections, messages in order, timers. */
static void w_turn(void)
{
    lt_key_t hk;
    whost(&hk);
    for (int i = 0; i < 64; i++) {
        wconn_t *c = &C[i];
        gz_link_t hl;
        if (!c->used) continue;
        hl = h_link(hk.pub, c->mlink.local.key);
        if (c->up == -1) {
            c->up = 0;
            /* A DISCONNECT is ordered (action.h): what its side queued on the
             * link is sent first, then it is closed; what the other side had
             * queued to it is lost (the program reads nothing more on a closing
             * link, program/net.c), and nothing sent after it goes. */
            for (size_t k = 0; k < NQ; k++)
                if (Q[k].rec && (!memcmp(&Q[k].link, &hl, sizeof hl) || !memcmp(&Q[k].link, &c->mlink, sizeof hl))) {
                    wmsg_t m = Q[k];
                    Q[k].rec = NULL;
                    if ((m.to == 0 ? c->node : 0) == c->closer && ALIVE[m.to])
                        w_msg(m.to, &m.link, m.kind, m.scope, m.rec, m.len);
                    free(m.rec);
                }
            w_peer(0, &hl, 0, 0, 0, 0);
            w_peer(c->node, &c->mlink, 0, 1, c->epoch, c->index);
        }
        if (c->wanted && !c->up && ALIVE[0] && ALIVE[c->node]) {
            c->up = 1;
            w_peer(0, &hl, 1, 0, 0, 0);
            if (c->up == 1) w_peer(c->node, &c->mlink, 1, 1, c->epoch, c->index);
        }
    }
    for (size_t k = 0; k < NQ; k++) {
        wmsg_t m = Q[k];
        wconn_t *c;
        if (!m.rec) continue;
        Q[k].rec = NULL;
        c = conn_of_member_key(m.to == 0 ? m.link.remote.key : m.link.local.key);
        /* Closing (a DISCONNECT, up -1): what the closing side queued before it still goes. */
        if (c && (c->up == 1 || (c->up == -1 && (m.to == 0 ? c->node : 0) == c->closer)) && ALIVE[m.to])
            w_msg(m.to, &m.link, m.kind, m.scope, m.rec, m.len);
        free(m.rec);
    }
    NQ = 0;
    for (int n = 0; n < NN; n++)
        for (int k = 0; k < NT[n]; k++)
            if (ALIVE[n] && T[n][k].at <= NOW) {
                gz_event_t ev;
                memset(&ev, 0, sizeof ev);
                ev.kind = GZ_EVENT_TIMER_FIRED;
                ev.u.timer.timer_id = T[n][k].id;
                T[n][k--] = T[n][--NT[n]];
                w_event(n, &ev);
            }
}

static void w_run(uint64_t ms, uint64_t step)
{
    for (uint64_t t = 0; t < ms; t += step) {
        NOW += step;
        w_turn();
        w_turn();
    }
}

/* The stepped start of node `n` on its storage. */
/* Called when a start has read the whole journal, before any engine resumes: what an engine's own load would leave that
 * a test's hand-made world cannot give it by records (chan_ready.h, the host at K-H3). */
static void (*W_LOADED)(int n);
static int w_next(void *ctx, gz_stored_batch_t *b)
{
    const int more = h_next(ctx, b);
    /* not at a later step of the start, which reads the journal again for its fence alone */
    if (!more && W_LOADED && !((h_t *)ctx)->n->loaded) W_LOADED((int)((h_t *)ctx - N));
    return more;
}

static gz_status_t w_start(int n)
{
    h_t *h = &N[n];
    gz_storage_reader_t rd;
    int more = 1, steps = 0;
    memset(&rd, 0, sizeof rd);
    rd.next = w_next;
    rd.rewind = h_rewind;
    rd.ctx = h;
    rd.incarnation = h->incarnation;
    rd.restored = h->restored;
    h->clock = NOW;
    ALIVE[n] = 1;
    while (more && steps++ < 1000) {
        size_t mark = h->n_log;
        gz_action_list_reset(&h->list);
        gz_status_t st = gz_node_start(h->n, &rd, &h->list, &more);
        if (st == GZ_WAITING) {
            if (!h->n_pending) return st;
            confirm(n);
            continue;
        }
        if (st != GZ_OK) return st;
        h_execute(h, &h->list);
        post(n, mark);
        confirm(n);
    }
    return more ? GZ_ERR_BUG : GZ_OK;
}

static uint32_t W_TEST_ENGINES; /* test engines in the next w_node (test_index_unique) */

/* B9-1: a member's receive allocator for design-2 payout indexes (node.h payout_take). PAYN[n] is the next index
 * it gives; PAY_BELOW[n] makes it give one below the floor the node passed (an allocator rolled back); PAY_FLOOR[n]
 * is the last floor passed; PAY_CALLS[n] counts the takes. W_PAYOUT: the next w_node has the allocator. */
static uint32_t PAYN[NN], PAY_FLOOR[NN];
static int PAY_BELOW[NN], PAY_CALLS[NN], W_PAYOUT;
static int PAY_BAD_KEY;          /* payout_key: 1 gives none; 2 gives another index's */
static secp256k1_context *w_ctx(void);
static int w_payout_point(int n, uint32_t index, uint8_t key[33])
{
    lt_key_t k;
    char l[48];
    snprintf(l, sizeof l, "payout node %d index %u", IDENT[n], (unsigned)index);
    memset(&k, 0, sizeof k);
    lt_key(&k, l);
    memcpy(key, k.pub, 33);
    key[0] = 0x02;                       /* the BIP 86 internal key, its even point */
    return 1;
}
static void w_payout_script(int n, uint32_t index, uint8_t s[34])
{
    uint8_t key[33];
    CHECK(w_payout_point(n, index, key) && gz_ch_bip86_script(w_ctx(), key, s) == GZ_CH_OK);
}
static int w_payout_key(void *ctx, uint32_t index, uint8_t key[33])
{
    return PAY_BAD_KEY == 1 ? 0 : w_payout_point(node_of(ctx), index + (PAY_BAD_KEY == 2), key);
}
static int w_payout_take(void *ctx, uint32_t floor, uint32_t *index, uint8_t script[34])
{
    int n = node_of(ctx);
    PAY_CALLS[n]++;
    PAY_FLOOR[n] = floor;
    if (PAY_BELOW[n] && floor > 0) *index = floor - 1;
    else *index = PAYN[n] > floor ? PAYN[n] : floor;
    PAYN[n] = *index + 1;
    w_payout_script(n, *index, script);
    return 1;
}

static void w_node(int n, int ident, gz_member_signing_t signing, uint32_t outcome)
{
    h_t *h = &N[n];
    memset(VW[n], 0, sizeof VW[n]); /* a new program: its view starts empty */
    h_init(h, ident == 0, W_TEST_ENGINES);
    IDENT[n] = ident;
    h->confirm_auto = 0;
    h->clock = NOW;
    h->clock_seen = NOW;
    h->cfg.keys.pub = w_pub;
    h->cfg.keys.host_pub = w_host_pub;
    h->cfg.keys.ctx = h;
    h->cfg.crypto.verify = w_verify;
    h->cfg.crypto.point_ok = w_point;
    h->cfg.crypto.sign = w_sign;
    h->cfg.crypto.forget = w_forget;
    h->cfg.crypto.ctx = h;
    h->cfg.member_signing = signing;
    h->cfg.test_sign_outcome = outcome;
    h->cfg.test_sign_delay_ms = 50;
    WWALLET[n].can_plan = w_can_plan;
    WWALLET[n].ctx = h;
    h->cfg.wallet = W_NO_WALLET ? NULL : &WWALLET[n];
    if (W_PAYOUT && ident != 0) {
        h->cfg.payout_take = w_payout_take;
        h->cfg.payout_key = w_payout_key;
        h->cfg.payout_ctx = h;
    }
    h_new_node(h);
}

/* A node with the signing engine (a secp256k1 context and the engine's memory) and a key port that gives
 * secrets; its hand-offs still go to the stand-in (`outcome`), so only the key hook and the gate are the
 * engine's here. */
static secp256k1_context *TCTX;
static secp256k1_context *w_ctx(void)
{
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    return TCTX;
}
static void *TMEM[NN];          /* one engine memory per node, the scratch node included */
/* The secret behind w_pub's key at (epoch, index), so that a key the engine derives is the one the lobby
 * saved (BD5); SECRET_SKEW[n]: another seed or passphrase than at the first ready (a different key). */
static int SECRET_SKEW[NN];
static int W_SECRET_FAIL;       /* the key port gives no secret (a signer away) */
/* Every secret the key port gave, per node: its epoch (review A of #98, M1). */
static uint32_t SEC_EPOCH[NN][256];
static int NSEC[NN];
static int secrets_at(int n, int from, uint32_t epoch)
{
    int c = 0;
    for (int k = from; k < NSEC[n] && k < 256; k++) c += SEC_EPOCH[n][k] == epoch;
    return c;
}
static int w_secret(void *ctx, uint32_t epoch, uint32_t index, uint8_t sec[32])
{
    tr_sha256_t h;
    char l[80];
    const char *pre = "gazpacho test key: ";
    int n = node_of(ctx);
    if (W_SECRET_FAIL) return 0;
    if (NSEC[n] < 256) SEC_EPOCH[n][NSEC[n]++] = epoch;
    snprintf(l, sizeof l, "node %d epoch %u index %u%s", IDENT[n], (unsigned)epoch, (unsigned)index,
             SECRET_SKEW[n] ? " skewed" : "");
    tr_sha256_init(&h);
    tr_sha256_write(&h, (const uint8_t *)pre, strlen(pre));
    tr_sha256_write(&h, (const uint8_t *)l, strlen(l));
    tr_sha256_done(&h, sec);
    return 1;
}

/* ---- a member channel over a stand-in channel port (RULE-NODE:GUARD_UNSURE_PAY at the node) ---------------------
 * The channel part needs the program's port to its signer (core/node gazpacho/chan_port.h). This one hands out
 * fixed valid keys, binds any leaf (the funding txid the leaf's, as the signer derives it) and refuses every
 * signature: enough for a member's channel to open (the test build's command) and be carried by the payment engine,
 * not to start. A payment call on it then passes every refusal but the last, host_offline (no link to the host),
 * unless the guard stops it first. */
static int FC_ON[NN];

static int fc_point(uint8_t tag, uint32_t i, uint8_t out[33])
{
    /* the generator times a fixed factor: public points only, no secret key here */
    static const uint8_t g[33] = {0x02, 0x79, 0xbe, 0x66, 0x7e, 0xf9, 0xdc, 0xbb, 0xac, 0x55, 0xa0, 0x62, 0x95,
                                  0xce, 0x87, 0x0b, 0x07, 0x02, 0x9b, 0xfc, 0xdb, 0x2d, 0xce, 0x28, 0xd9, 0x59,
                                  0xf2, 0x81, 0x5b, 0x16, 0xf8, 0x17, 0x98};
    uint8_t f[32];
    secp256k1_pubkey pk;
    size_t n = 33;
    memset(f, 0, sizeof f);
    f[0] = 0x11;
    f[29] = tag;
    f[30] = (uint8_t)(i >> 8);
    f[31] = (uint8_t)(i + 1u);
    if (!secp256k1_ec_pubkey_parse(TCTX, &pk, g, 33) || !secp256k1_ec_pubkey_tweak_mul(TCTX, &pk, f)) return 0;
    return secp256k1_ec_pubkey_serialize(TCTX, out, &n, &pk, SECP256K1_EC_COMPRESSED);
}

static int fc_bp(uint8_t tag, uint32_t c, gz_ch_basepoints_t *bp)
{
    return fc_point(tag, c, bp->revocation) && fc_point((uint8_t)(tag + 1), c, bp->payment) &&
           fc_point((uint8_t)(tag + 2), c, bp->delayed) && fc_point((uint8_t)(tag + 3), c, bp->htlc) &&
           fc_point((uint8_t)(tag + 4), c, bp->anchor);
}

static int fc_keys(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                   gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34])
{
    (void)ctx; (void)scope; (void)epoch; (void)index;
    if (!fc_point(1, c, factory) || !fc_bp(2, c, bp) || !fc_point(7, c, member_K)) return 1;
    payout[0] = 0x51;
    payout[1] = 0x20;
    memcpy(payout + 2, member_K + 1, 32);
    return 0;
}

static int fc_vnonce(void *ctx, uint64_t n, uint8_t pubnonce[66]) { (void)ctx; (void)n; (void)pubnonce; return 1; }
static int fc_sign_other(void *ctx, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                         const uint8_t v[66], gz_che_signed_t *o)
{
    (void)paid; (void)n_paid; (void)ctx; (void)st; (void)n; (void)v; (void)o;
    return 1;
}
static int fc_complete(void *ctx, const gz_ch_state_t *st, uint64_t n, const gz_ch_paid_t *paid, uint32_t n_paid,
                       const uint8_t psig[GZ_CHE_PSIG_LEN], uint8_t sig[64], uint8_t txid[32])
{
    (void)paid; (void)n_paid;
    (void)ctx; (void)st; (void)n; (void)psig; (void)sig; (void)txid;
    return 1;
}
static int fc_check_secret(void *ctx, const uint8_t p[33], const uint8_t s[32]) { (void)ctx; (void)p; (void)s; return 1; }
static int fc_pc_point(void *ctx, uint64_t n, uint8_t point[33]) { (void)ctx; return fc_point(8, (uint32_t)n, point) ? 0 : 1; }
static int fc_member_secret(void *ctx, uint64_t n, uint8_t s[32]) { (void)ctx; (void)n; (void)s; return 1; }
static int fc_host_pcs(void *ctx, uint8_t s[32], uint8_t p[33]) { (void)ctx; (void)s; (void)p; return 1; }
static int fc_rollback(void *ctx, uint64_t n, const uint8_t t[32]) { (void)ctx; (void)n; (void)t; return 1; }
static int fc_penalties(void *ctx, const gz_ch_state_t *st, const uint8_t s[32], gz_ch_penalty_signed_t *o, uint32_t *n)
{
    (void)ctx; (void)st; (void)s; (void)o; (void)n;
    return 1;
}
static int fc_drop_nonces(void *ctx) { (void)ctx; return 0; }

/* B9b TH-4: the member position the last bind named (the host's, from its channel_index record) */
static uint32_t FC_BIND_MEMBER;
static int fc_bind(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *sg, uint8_t funding_txid[32], uint64_t *amount)
{
    uint8_t h[32];
    (void)ctx;
    FC_BIND_MEMBER = b->member;
    gz_ch_sha256(b->leaf, b->leaf_len, h);
    gz_ch_sha256(h, 32, funding_txid);
    *amount = 300000;
    memset(sg, 0, sizeof *sg);
    sg->vnonce = fc_vnonce;
    sg->sign_other = fc_sign_other;
    sg->complete = fc_complete;
    sg->check_secret = fc_check_secret;
    sg->point = fc_pc_point;
    sg->member_secret = fc_member_secret;
    sg->host_pcs = fc_host_pcs;
    sg->rollback = fc_rollback;
    sg->penalties = fc_penalties;
    sg->drop_nonces = fc_drop_nonces;
    return 0;
}

static void fc_unbind(void *ctx, gz_che_signer_t *sg) { (void)ctx; (void)sg; }
static int fc_node_id(void *ctx, const uint8_t scope[32], uint32_t c, uint8_t id[33])
{
    (void)ctx; (void)scope;
    return fc_point(9, c, id) ? 0 : 1;
}
static int fc_ecdh(void *ctx, const uint8_t scope[32], uint32_t c, const uint8_t p[33], uint8_t ss[32])
{
    (void)ctx; (void)scope; (void)c; (void)p; (void)ss;
    return 1;
}
static int fc_invoice(void *ctx, const uint8_t scope[32], uint32_t c, const gz_pay_invoice_t *inv, char *out, size_t cap)
{
    (void)ctx; (void)scope; (void)c; (void)inv; (void)out; (void)cap;
    return 1;
}

static int FC_INDEX_REFUSE;   /* the signer does not record a channel index it is told (chan_ready.h) */
static int fc_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx; (void)scope; (void)epoch; (void)index; (void)c;
    return FC_INDEX_REFUSE;
}

/* B9b TH-3: the stand-in signer holds whatever it is handed */
static int fc_hold(void *ctx, const gz_chan_hold_t *h)
{
    (void)ctx; (void)h;
    return 0;
}

static const gz_chan_port_t FC_PORT = {.ctx = NULL, .keys = fc_keys, .bind = fc_bind, .unbind = fc_unbind,
                                       .index = fc_index, .hold = fc_hold, .node_id = fc_node_id, .onion_ecdh = fc_ecdh,
                                       .invoice = fc_invoice};

/* The index port of test_zero_balance_gate_design2's member: FC_PORT's, the signer refusing while ZD_IDX_REFUSE.
 * B9b TH-3: its hold port keeps a copy of what it was handed and the order of the calls (ZD.seq: hold, then
 * index), and refuses while ZD.refuse. */
static int ZD_IDX_REFUSE;
static uint32_t ZD_IDX_REFUSE_C;   /* nonzero: the signer refuses to record only this c */
static struct {
    int refuse;
    uint32_t calls, seq, hold_at, index_at;
    uint8_t scope[32], round_id[32];
    uint32_t epoch, key_index, payout_index;
    uint8_t propose[GZ_SIGN_MAX_PROPOSAL], outer[GZ_TERMS_OUTER_MAX], current[GZ_TERMS_CURRENT_MAX];
    uint8_t outer_sig[64], current_sig[64];
    size_t propose_len, outer_len, current_len;
} ZD;
static int zd_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx; (void)scope; (void)epoch; (void)index; (void)c;
    ZD.index_at = ++ZD.seq;
    return ZD_IDX_REFUSE || (ZD_IDX_REFUSE_C != 0 && c == ZD_IDX_REFUSE_C) ? 1 : 0;
}
static int zd_hold(void *ctx, const gz_chan_hold_t *h)
{
    (void)ctx;
    ZD.calls++;
    ZD.hold_at = ++ZD.seq;
    memcpy(ZD.scope, h->scope, 32);
    memcpy(ZD.round_id, h->signed_round_id, 32);
    ZD.epoch = h->key_epoch;
    ZD.key_index = h->key_index;
    ZD.payout_index = h->payout_index;
    ZD.propose_len = h->propose_len <= sizeof ZD.propose ? h->propose_len : 0;
    memcpy(ZD.propose, h->propose, ZD.propose_len);
    ZD.outer_len = h->outer_len <= sizeof ZD.outer ? h->outer_len : 0;
    memcpy(ZD.outer, h->outer, ZD.outer_len);
    memcpy(ZD.outer_sig, h->outer_sig, 64);
    ZD.current_len = h->current_len <= sizeof ZD.current ? h->current_len : 0;
    memcpy(ZD.current, h->current, ZD.current_len);
    memcpy(ZD.current_sig, h->current_sig, 64);
    return ZD.refuse ? 1 : 0;
}
static const gz_chan_port_t *ct_port(int n);   /* chan_terms.h */
static const gz_chan_port_t ZD_PORT = {.ctx = NULL, .keys = fc_keys, .bind = fc_bind, .unbind = fc_unbind,
                                       .index = zd_index, .hold = zd_hold, .node_id = fc_node_id, .onion_ecdh = fc_ecdh,
                                       .invoice = fc_invoice};

/* ---- a recording round signer (node.h, gz_node_round_signer_t; S1-A A1a part 2, step 2) ----------------------
 * What the node asks of the program's signer for its creation rounds, and with which (host, epoch, index): keys
 * from wkey (the key port's own), every signature and round refused but `sign_msg`, which answers 1 with a zero
 * signature. RS_BAD_FACTORY: a factory key that is not the seat's (BD5). */
static int RS_ON[NN];                 /* node n gets the round signer; 2: with its nonce hook missing */
static int RS_PUBS[NN], RS_SIGNS[NN], RS_OPENS[NN], RS_CLOSES[NN], RS_BAD_FACTORY;
static int RS_HOST;
static uint32_t RS_EPOCH, RS_INDEX;
static int rs_pubs(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint8_t contribution[33],
                   uint8_t *factory)
{
    int n = node_of(ctx);
    lt_key_t k;
    (void)scope;
    RS_PUBS[n]++; RS_HOST = host; RS_EPOCH = epoch; RS_INDEX = index;
    if (host) whost(&k); else wkey(IDENT[n], epoch, index, &k);
    memcpy(contribution, k.pub, 33);
    if (factory) { wkey(IDENT[n], epoch, index + (RS_BAD_FACTORY ? 3u : 1u), &k); memcpy(factory, k.pub, 33); }
    return 1;
}
static int rs_sign_msg(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], uint16_t kind,
                       const uint8_t *records, size_t len, uint8_t sig[64])
{
    int n = node_of(ctx);
    (void)scope; (void)kind; (void)records; (void)len;
    RS_SIGNS[n]++; RS_HOST = host; RS_EPOCH = epoch; RS_INDEX = index;
    memset(sig, 0, 64);
    return 1;
}
static int rs_open(void *ctx, int host, uint32_t epoch, uint32_t index, const uint8_t scope[32], const gz_node_round_open_t *in,
                   uint32_t *handle)
{
    (void)host; (void)epoch; (void)index; (void)scope; (void)in;
    RS_OPENS[node_of(ctx)]++;
    *handle = 0;
    return 0;
}
static int rs_nonce(void *ctx, uint32_t handle, uint16_t item, uint8_t pubnonce[66], uint8_t attest[64])
{
    (void)ctx; (void)handle; (void)item; memset(pubnonce, 0, 66); memset(attest, 0, 64);
    return 0;
}
static int rs_partial(void *ctx, uint32_t handle, uint16_t item, const uint8_t (*nonces)[66], uint8_t n, uint8_t psig[32])
{
    (void)ctx; (void)handle; (void)item; (void)nonces; (void)n; memset(psig, 0, 32);
    return 0;
}
static int rs_final(void *ctx, uint32_t handle, uint16_t item, const uint8_t sig[64])
{
    (void)ctx; (void)handle; (void)item; (void)sig;
    return 0;
}
static void rs_close(void *ctx, uint32_t handle) { (void)handle; RS_CLOSES[node_of(ctx)]++; }

static void w_node_engine(int n, int ident, gz_member_signing_t signing, uint32_t outcome)
{
    h_t *h = &N[n];
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!TMEM[n]) TMEM[n] = malloc(gz_node_sign_size());
    h_init(h, ident == 0, 0);
    IDENT[n] = ident;
    h->confirm_auto = 0;
    h->clock = NOW;
    h->clock_seen = NOW;
    h->cfg.keys.pub = w_pub;
    h->cfg.keys.host_pub = w_host_pub;
    h->cfg.keys.secret = w_secret;
    h->cfg.keys.ctx = h;
    h->cfg.crypto.verify = w_verify;
    h->cfg.crypto.point_ok = w_point;
    h->cfg.crypto.sign = w_sign;
    h->cfg.crypto.forget = w_forget;
    h->cfg.crypto.ctx = h;
    h->cfg.member_signing = signing;
    h->cfg.test_sign_outcome = outcome;
    h->cfg.test_sign_delay_ms = 50;
    h->cfg.secp = TCTX;
    h->cfg.sign_mem = TMEM[n];
    h->cfg.sign_mem_size = gz_node_sign_size();
    if (FC_ON[n]) h->cfg.chan = FC_ON[n] == 3 ? ct_port(n) : FC_ON[n] == 2 ? &ZD_PORT : &FC_PORT;   /* test_unsure_pay_node's channel; 2: the design-2 gate's */
    WWALLET[n].can_plan = w_can_plan;
    WWALLET[n].ctx = h;
    h->cfg.wallet = W_NO_WALLET ? NULL : &WWALLET[n];
    if (W_PAYOUT && ident != 0) {   /* B9-2: a member with the engine readies in a design-2 lobby too */
        h->cfg.payout_take = w_payout_take;
        h->cfg.payout_key = w_payout_key;
        h->cfg.payout_ctx = h;
    }
    if (RS_ON[n]) {
        h->cfg.round_signer.pubs = rs_pubs; h->cfg.round_signer.sign_msg = rs_sign_msg; h->cfg.round_signer.open = rs_open;
        h->cfg.round_signer.nonce = RS_ON[n] == 2 ? NULL : rs_nonce;
        h->cfg.round_signer.partial = rs_partial; h->cfg.round_signer.final = rs_final; h->cfg.round_signer.close = rs_close;
        h->cfg.round_signer.ctx = h;
    }
    if (RS_ON[n] == 2) {   /* a round signer with a hook missing: no node at all */
        gz_ports_t ports;
        memset(&ports, 0, sizeof ports);
        ports.random.fill = h_fill; ports.random.ctx = h;
        ports.clock.now_ms = h_now; ports.clock.mono_ms = h_mono; ports.clock.ctx = h;
        if (!h->n) h->n = malloc(gz_node_size());
        CHECK(gz_node_init(h->n, &ports, &h->cfg, ++h->incarnation) == GZ_ERR_ARGUMENT);
        return;
    }
    h_new_node(h);
}

static void w_reset(void)
{
    for (size_t k = 0; k < NQ; k++) free(Q[k].rec);
    NQ = 0;
    NSENT = 0;
    memset(NPUB, 0, sizeof NPUB);
    memset(NSEC, 0, sizeof NSEC);
    memset(C, 0, sizeof C);
    memset(NT, 0, sizeof NT);
    memset(ALIVE, 0, sizeof ALIVE);
    memset(PUB_FAIL, 0, sizeof PUB_FAIL);
    memset(BAD_INDEX, 0, sizeof BAD_INDEX);
    memset(SIGN_FAIL, 0, sizeof SIGN_FAIL);
    memset(FORGETS, 0, sizeof FORGETS);
    memset(UNSEATS, 0, sizeof UNSEATS);
    NOW = W_NOW0;
    memset(FUNDS, 0, sizeof FUNDS);
    memset(FUNDS_ASKED, 0, sizeof FUNDS_ASKED);
    W_NO_WALLET = 0;
    memset(VW, 0, sizeof VW);
    VIEW_ERRORS = 0;
    gzp_view_clear(&PV1);
}

/* A world of a host and `members` members, each started on empty storage. */
static void w_world(int members, gz_member_signing_t signing, uint32_t outcome)
{
    w_reset();
    for (int n = 0; n <= members; n++) {
        w_node(n, n, signing, outcome);
        CHECK(w_start(n) == GZ_OK);
    }
}

static void w_free(int upto)
{
    for (int n = 0; n <= upto; n++) h_free(&N[n]);
    memset(N, 0, sizeof N);
}

/* A crash and a restart of node `n` on the same storage. */
static gz_status_t w_restart(int n)
{
    for (int i = 0; i < 64; i++) {
        wconn_t *c = &C[i];
        if (!c->used || (n != 0 && c->node != n)) continue;
        if (c->up == 1) {
            lt_key_t hk;
            gz_link_t hl;
            whost(&hk);
            hl = h_link(hk.pub, c->mlink.local.key);
            c->up = 0;
            ALIVE[n] = 0;
            if (n == 0) w_peer(c->node, &c->mlink, 0, 1, c->epoch, c->index);
            else w_peer(0, &hl, 0, 0, 0, 0);
        }
        c->up = 0;
        if (n != 0) c->wanted = 0; /* issued again at its start */
    }
    for (size_t k = 0; k < NQ; k++) {
        free(Q[k].rec);
        Q[k].rec = NULL;
    }
    NQ = 0;
    NT[n] = 0;
    view_restart(n);
    h_new_node(&N[n]);
    return w_start(n);
}

/* ---- terms and commands ---------------------------------------------------------- */

typedef struct {
    uint8_t outer[512], current[128], scope[32];
    size_t on, cn;
} terms_t;

/* T1 with this world's host key, `target` seats and a deadline `plus` seconds
 * after T1's (a different lobby for each `plus`); T2 for it. */
static uint8_t W_TREE_DESIGN;   /* B9-1: term 40 of the next make_terms (0: absent, INTERIM) */
static uint16_t W_CLAIM_DELAY = 144;   /* term 44 of the next make_terms of a design-2 lobby (0: absent) */
static uint64_t W_CHANNEL_SAT;  /* channel_sat of the next make_terms (0: T1's 100,000) */
static uint32_t W_RATE;         /* term 32 of the next make_terms, sat/kvB (0: T1's 100) */
static void make_terms(terms_t *t, uint16_t target, uint16_t minimum, uint32_t plus)
{
    uint8_t t1[512], t2[128], d1[32];
    size_t n1 = lt_unhex(LT_T1, t1, sizeof t1), n2 = lt_unhex(LT_T2, t2, sizeof t2);
    gz_terms_outer_t o;
    gz_terms_current_t c;
    lt_key_t hk;
    whost(&hk);
    CHECK(lt_outer(t1, n1, &o));
    gz_terms_outer_digest(t1, n1, d1);
    CHECK(lt_current(t2, n2, &o, d1, &c));
    memcpy(o.host_key, hk.pub, 33);
    o.target = target;
    o.minimum = minimum;
    /* T1's last shape (one width-4 level, then the leaf kind) stops at 16 members: past it the same shape
     * is offered up to the target (terms.md 4: valid for every n, each member's leaf in a binary split) */
    if (o.n_shapes && target > o.shapes[o.n_shapes - 1].max_members) o.shapes[o.n_shapes - 1].max_members = target;
    o.deadline += plus;
    o.tree_design = W_TREE_DESIGN;
    o.claim_delay = W_TREE_DESIGN == 2 ? W_CLAIM_DELAY : 0;
    if (W_RATE) o.tree_feerate = W_RATE;
    if (W_CHANNEL_SAT) o.channel_sat = W_CHANNEL_SAT;
    t->on = gz_terms_encode_outer(&o, t->outer, sizeof t->outer);
    CHECK(t->on > 0);
    gz_terms_outer_digest(t->outer, t->on, t->scope);
    memcpy(c.outer_digest, t->scope, 32);
    t->cn = gz_terms_encode_current(&c, t->current, sizeof t->current);
    CHECK(t->cn > 0);
}

static int host_open(const terms_t *t, int listed)
{
    uint8_t l = (uint8_t)listed;
    h_arg_t a[3] = {{12, t->outer, t->on}, {14, t->current, t->cn}, {16, &l, 1}};
    return w_cmd(0, GZ_CMD_LOBBY_OPEN, a, 3);
}

static int member_join(int n, const terms_t *t)
{
    lt_key_t hk;
    whost(&hk);
    h_arg_t a[3] = {{12, t->scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}};
    return w_cmd(n, GZ_CMD_LOBBY_JOIN, a, 3);
}

static slot_t *slot(int n, const terms_t *t);

/* With `unlock`: the ready given with the passphrase, for the values the
 * member holds (16, the seen_current_digest; review of #79, M1), or the
 * terms' own before it has any. */
static int scope_cmd(int n, uint16_t code, const terms_t *t, int unlock)
{
    uint8_t u = 1, d[32];
    const slot_t *s = slot(n, t);
    if (s && !s->host && s->lobby.m.have_terms)
        memcpy(d, s->lobby.m.frozen ? s->lobby.m.frozen_digest : s->lobby.m.current_digest, 32);
    else
        gz_terms_current_digest(t->current, t->cn, d);
    h_arg_t a[3] = {{12, t->scope, 32}, {14, &u, 1}, {16, d, 32}};
    return w_cmd(n, code, a, unlock ? 3 : 1);
}

static slot_t *slot(int n, const terms_t *t)
{
    int i = gz_route_slot_by_scope(N[n].n, t->scope);
    return i >= 0 && N[n].n->slots[i].kind == SLOT_KIND_LOBBY ? &N[n].n->slots[i] : NULL;
}

static int host_state(const terms_t *t)
{
    slot_t *s = slot(0, t);
    return s ? s->lobby.h.state : -1;
}

static int host_ready(const terms_t *t)
{
    slot_t *s = slot(0, t);
    int r = 0;
    if (!s) return -1;
    for (uint16_t k = 0; k < s->lobby.h.n_seats; k++)
        r += s->lobby.h.seats[k].state == GZ_SEAT_READY && s->lobby.h.seats[k].ready_version == s->lobby.h.values.version;
    return r;
}

/* The member's round outcome as its lobby saved it (4 Funding), 0 none, -1 no slot. */
static int member_round(int n, const terms_t *t)
{
    slot_t *s = slot(n, t);
    return s ? s->lobby.m.round_state : -1;
}

static int member_ready(int n, const terms_t *t)
{
    slot_t *s = slot(n, t);
    return s ? s->lobby.m.ready : -1;
}

/* Log lines of node `n` since `from` that contain `text`. */
static int said(int n, size_t from, const char *text)
{
    int c = 0;
    for (size_t i = from; i < N[n].n_log; i++)
        if (N[n].log[i].a.kind == GZ_ACTION_NOTIFY && strstr(N[n].log[i].text, text)) c++;
    return c;
}

/* 1 if some stored batch of node `n` holds every one of `types`, in that order. */
static int batch_with(int n, const uint32_t *types, size_t nt)
{
    for (size_t i = 0; i < N[n].n_batches; i++) {
        size_t at = 0;
        for (size_t k = 0; k < N[n].batches[i].n && at < nt; k++)
            if (N[n].batches[i].recs[k].type == types[at]) at++;
        if (at == nt) return 1;
    }
    return 0;
}

static void no_errors(int upto)
{
    CHECK(ERRORS == 0 && VIEW_ERRORS == 0 && LG_ERRORS == 0);
    for (int n = 0; n <= upto; n++)
        if (ALIVE[n]) CHECK_NO_NODE_ERROR(&N[n]);
}

/* The last message of `kind` node `n` sent since SENT index `from`, decoded. */
static int last_sent(int n, size_t from, uint16_t kind, const uint8_t *to, gz_lobby_msg_t *m)
{
    int found = 0;
    for (size_t i = from; i < NSENT; i++)
        if (SENT[i].node == n && SENT[i].kind == kind && (!to || !memcmp(SENT[i].to, to, 33)) &&
            gz_lobby_decode(SENT[i].kind, SENT[i].scope, SENT[i].rec, SENT[i].len, m) == GZ_DEC_OK)
            found = 1;
    return found;
}

static int sent_count(int n, size_t from, uint16_t kind)
{
    int c = 0;
    for (size_t i = from; i < NSENT; i++) c += SENT[i].node == n && SENT[i].kind == kind;
    return c;
}

/* ---- the host's table ------------------------------------------------------------ */

/* The host's entry for link `l`: 1 live and seated, 0 live and unseated, -1 none or closing. */
static int host_entry(const gz_link_t *l)
{
    for (int i = 0; i < NP_MAX_CONNS; i++) {
        const np_conn_t *k = &N[0].n->np.conns[i];
        if (k->used && k->connected && !memcmp(&k->link, l, sizeof *l)) return k->closing ? -1 : k->seated;
    }
    return -1;
}

/* The seats the host's Open lobbies hold. */
static size_t host_seated(void)
{
    size_t n = 0;
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++)
        if (N[0].n->slots[i].state == SLOT_OPEN && N[0].n->slots[i].host) n += N[0].n->slots[i].n_seated;
    return n;
}

/* A stranger `who` connects to the host; with `hello`, it asks about a lobby nobody has. */
static void stranger(int who, int hello, gz_link_t *l)
{
    lt_key_t hk, sk;
    char name[40];
    uint8_t scope[32];
    whost(&hk);
    snprintf(name, sizeof name, "stranger %d", who);
    lt_key(&sk, name);
    *l = h_link(hk.pub, sk.pub);
    w_peer(0, l, 1, 0, 0, 0);
    memset(scope, 0x40 + (who & 0x3f), 32);
    if (hello) w_msg(0, l, GZ_MSG_KIND_HELLO, scope, NULL, 0);
}

/* An outsider `who` joins lobby `t` on fresh keys of its own: the connection, then the join. */
static void outsider_join(int who, const terms_t *t, gz_link_t *l)
{
    lt_key_t hk, ck;
    char name[48];
    uint8_t buf[400];
    gz_lobby_enc_t e;
    size_t n;
    whost(&hk);
    snprintf(name, sizeof name, "outsider %d contribution", who);
    lt_key(&ck, name);
    *l = h_link(hk.pub, ck.pub);
    /* K1: a join is the envelope alone, no factory key and no binding (the link proves the contribution
     * key; the factory key and its binding come with the first ready) */
    gz_lobby_enc_start(&e, buf, sizeof buf, GZ_KIND_JOIN, t->scope);
    n = gz_lobby_enc_done(&e);
    CHECK(n == 38);
    w_peer(0, l, 1, 0, 0, 0);
    w_msg(0, l, GZ_KIND_JOIN, t->scope, buf + 38, n - 38);
}

/* ---- 1. two lobbies at once, to Funding; restarts; a crash at every save -------- */

static terms_t TA, TB;

static void two_lobbies(gz_member_signing_t signing, uint32_t outcome)
{
    w_world(4, signing, outcome);
    make_terms(&TA, 3, 3, 0);
    make_terms(&TB, 3, 3, 7);
    CHECK(memcmp(TA.scope, TB.scope, 32) != 0);
    CHECK(host_open(&TA, 1) == 200 && host_open(&TB, 0) == 200);
    /* A: members 1, 2, 3. B: members 1, 2, 4. Members 1 and 2 are in both. */
    CHECK(member_join(1, &TA) == 200 && member_join(2, &TA) == 200 && member_join(3, &TA) == 200);
    CHECK(member_join(1, &TB) == 200 && member_join(2, &TB) == 200 && member_join(4, &TB) == 200);
}

static void test_two_lobbies(void)
{
    static const uint32_t first[] = {GZ_RECORD_KEY_EPOCH, GZ_RECORD_KEY_INDEX, GZ_RECORD_GUARD, GZ_RECORD_SLOT_OPENED,
                                     GZ_RECORD_LOCAL_IDS, GZ_REC_LOBBY_OPENED, GZ_RECORD_ACTIVITY};
    static const uint32_t next[] = {GZ_RECORD_KEY_INDEX, GZ_RECORD_GUARD, GZ_RECORD_SLOT_OPENED, GZ_RECORD_LOCAL_IDS,
                                    GZ_REC_LOBBY_OPENED, GZ_RECORD_ACTIVITY};
    static const uint32_t mfirst[] = {GZ_RECORD_KEY_EPOCH, GZ_RECORD_KEY_INDEX, GZ_RECORD_GUARD, GZ_RECORD_SLOT_OPENED,
                                      GZ_RECORD_LOCAL_IDS};
    size_t batches[5], marks[5];
    two_lobbies(GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    /* The slot's first batch: the key's index and the guard before the key
     * is used, the slot and its lobby together (7.4), with the lobby_opened
     * activity entry (local-api.md 19). Exactly two batches on the host so
     * far, one per lobby. */
    CHECK(N[0].n_batches == 2 && N[0].batches[0].n == 7 && N[0].batches[1].n == 6);
    CHECK(batch_with(0, first, 7) && batch_with(0, next, 6) && batch_with(1, mfirst, 5));
    /* The guard rides with every key_index, its counter one higher each time (journal.md 8.3). */
    CHECK(N[0].batches[0].recs[2].type == GZ_RECORD_GUARD && N[0].batches[1].recs[1].type == GZ_RECORD_GUARD &&
          gz_get_u64(N[0].batches[1].recs[1].bytes.data + 40) == gz_get_u64(N[0].batches[0].recs[2].bytes.data + 40) + 1 &&
          gz_get_u64(N[0].batches[0].recs[2].bytes.data + 40) == 1);
    CHECK(h_records_of(&N[0], GZ_RECORD_KEY_EPOCH) == 1 && h_records_of(&N[1], GZ_RECORD_KEY_EPOCH) == 1);
    /* A member in two lobbies has two keys and two links. */
    /* Each lobby has its own pair: the contribution key at an index, the
     * factory key at the next; the highest index saved is the last one used. */
    CHECK(slot(0, &TA)->key_index == 1 && slot(0, &TB)->key_index == 3 && N[0].n->np.highest_index == 4);
    CHECK(slot(1, &TA)->key_index == 1 && slot(1, &TB)->key_index == 3 && N[1].n->np.highest_index == 4);
    CHECK(slot(1, &TA) && slot(1, &TB) && slot(1, &TA)->key_index != slot(1, &TB)->key_index &&
          memcmp(&slot(1, &TA)->link, &slot(1, &TB)->link, sizeof(gz_link_t)) != 0);
    w_run(3000, 100);
    CHECK(host_ready(&TA) == 3 && host_ready(&TB) == 3);
    CHECK(host_state(&TA) == GZ_LOBBY_READY_CHECK && host_state(&TB) == GZ_LOBBY_READY_CHECK);
    w_run(32000, 500); /* the ready window, the starts, the hand-off, the outcome back */
    CHECK(host_state(&TA) == GZ_LOBBY_FUNDING && host_state(&TB) == GZ_LOBBY_FUNDING);
    CHECK(member_round(1, &TA) == GZ_LOBBY_FUNDING && member_round(2, &TA) == GZ_LOBBY_FUNDING &&
          member_round(3, &TA) == GZ_LOBBY_FUNDING);
    CHECK(member_round(1, &TB) == GZ_LOBBY_FUNDING && member_round(2, &TB) == GZ_LOBBY_FUNDING &&
          member_round(4, &TB) == GZ_LOBBY_FUNDING);
    CHECK(member_round(3, &TB) == -1 && member_round(4, &TA) == -1);
    /* One hand-off per lobby on every node, and its outcome once. */
    CHECK(said(0, 0, "sign-begin scope=") == 2 && said(0, 0, "sign-outcome") == 2);
    CHECK(said(1, 0, "sign-begin scope=") == 2 && said(3, 0, "sign-begin scope=") == 1 && said(4, 0, "sign-outcome") == 1);
    /* The round's end and the lobby's Funding are one batch (rule 2). */
    {
        static const uint32_t out[] = {0x7e5a0004u, GZ_REC_LOBBY_STATE};
        CHECK(batch_with(0, out, 2) && batch_with(1, out, 2) && batch_with(4, out, 2));
    }
    CHECK(h_records_of(&N[0], GZ_RECORD_SLOT_CLOSED) == 0);
    no_errors(4);

    /* Every node restarted: nothing is lost, nothing is saved or handed over twice. */
    for (int n = 0; n <= 4; n++) {
        batches[n] = N[n].n_batches;
        marks[n] = N[n].n_log;
    }
    for (int n = 0; n <= 4; n++) CHECK(w_restart(n) == GZ_OK);
    w_run(5000, 100);
    CHECK(host_state(&TA) == GZ_LOBBY_FUNDING && host_state(&TB) == GZ_LOBBY_FUNDING);
    CHECK(member_round(1, &TA) == GZ_LOBBY_FUNDING && member_round(2, &TB) == GZ_LOBBY_FUNDING &&
          member_round(4, &TB) == GZ_LOBBY_FUNDING);
    for (int n = 0; n <= 4; n++) CHECK(N[n].n_batches == batches[n] && said(n, marks[n], "sign-begin scope=") == 0);
    {   /* a slot loaded at a start takes its confirmations once its lobby has resumed (T-P42-4) */
        int ia = gz_route_slot_by_scope(N[0].n, TA.scope), ib = gz_route_slot_by_scope(N[1].n, TB.scope);
        CHECK(ia >= 0 && N[0].n->resumed[ENG_SLOT0 + ia] == 1 && N[0].n->held[ENG_SLOT0 + ia] == 0);
        CHECK(ib >= 0 && N[1].n->resumed[ENG_SLOT0 + ib] == 1 && N[1].n->held[ENG_SLOT0 + ib] == 0);
    }
    no_errors(4);

    /* A crash at every save point of the host and of a member: the node
     * starts again on what was durable, whatever prefix that is. */
    for (int who = 0; who <= 1; who++)
        for (size_t k = 0; k <= N[who].n_batches; k++) {
            h_t *x = &N[SCRATCH];
            h_batch_t *own;
            w_node(SCRATCH, who, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
            own = x->batches;
            memcpy(own, N[who].batches, k * sizeof *own); /* the records themselves stay the other node's */
            x->n_batches = k;
            x->incarnation = N[who].incarnation + 1;
            h_new_node(x);
            CHECK(w_start(SCRATCH) == GZ_OK);
            CHECK_NO_NODE_ERROR(x);
            ALIVE[SCRATCH] = 0;
            NT[SCRATCH] = 0;
            for (int i = 0; i < 64; i++)
                if (C[i].used && C[i].node == SCRATCH) C[i].used = 0;
            for (size_t i = k; i < x->n_batches; i++) { /* what this start saved is its own */
                for (size_t j = 0; j < x->batches[i].n; j++) free((void *)x->batches[i].recs[j].bytes.data);
                free(x->batches[i].recs);
            }
            x->n_batches = 0;
            h_free(x);
            memset(x, 0, sizeof *x);
        }
    CHECK(ERRORS == 0);
    w_free(4);
}

/* ---- 2. a cancel during a round: one batch; the tombstone; Closing ---------------- */

static void test_cancel_and_tombstone(void)
{
    static const uint32_t end[] = {GZ_REC_LOBBY_ENDED, 0x7e5a0004u, GZ_RECORD_SLOT_CLOSED};
    static const uint32_t mend[] = {GZ_REC_LOBBY_ENDED, 0x7e5a0004u, GZ_RECORD_SLOT_CLOSED};
    gz_lobby_msg_t g;
    lt_key_t hk, m1;
    gz_link_t l1;
    size_t from, lmark;
    uint8_t other[32];
    two_lobbies(GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_run(36000, 500);
    CHECK(host_state(&TA) == GZ_LOBBY_SIGNING && host_state(&TB) == GZ_LOBBY_SIGNING);
    whost(&hk);
    wkey(1, 0, slot(1, &TA)->key_index, &m1);
    l1 = h_link(hk.pub, m1.pub);
    /* The person cancels lobby A during its round. */
    lmark = N[0].n_log;
    uint16_t gen_a = slot(0, &TA)->gen;
    int timers_a = 0, unseats = UNSEATS[0];
    for (int k = 0; k < NT[0]; k++) timers_a += (T[0][k].id >> 48) == GZ_AREA_LOBBY && ((T[0][k].id >> 32) & 0xffff) == gen_a;
    CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &TA, 0) == 200);
    /* The closed lobby's timers are cancelled: none of its generation is left set. */
    for (int k = 0; k < NT[0]; k++) CHECK(!((T[0][k].id >> 48) == GZ_AREA_LOBBY && ((T[0][k].id >> 32) & 0xffff) == gen_a));
    CHECK(timers_a >= 0 && UNSEATS[0] == unseats); /* Closing: the round's members keep their seats */
    CHECK(batch_with(0, end, 3)); /* lobby_ended, the round's end, slot_closed: one batch */
    CHECK(slot(0, &TA) == NULL && host_state(&TB) == GZ_LOBBY_SIGNING);
    CHECK(said(0, lmark, "closing=1") == 1 && gz_ls_closing_count(N[0].n) == 1);
    w_run(1000, 100);
    for (int n = 1; n <= 3; n++) CHECK(slot(n, &TA) == NULL && batch_with(n, mend, 3));
    CHECK(slot(1, &TB) != NULL && slot(4, &TB) != NULL); /* the other lobby goes on */
    /* Closing keeps the round's members seated in the node part's table too
     * (review A of PR 44, M2): twenty strangers who each say hello, a few
     * seconds' work far inside the ten-minute limit, push out none of them. */
    {
        gz_link_t sl;
        CHECK(host_entry(&l1) == 1);
        for (int k = 0; k < 20; k++) stranger(k, 1, &sl);
        CHECK(host_entry(&l1) == 1);
        /* Its connection drops and comes back during Closing: still seated. */
        w_peer(0, &l1, 0, 0, 0, 0);
        w_peer(0, &l1, 1, 0, 0, 0);
        for (int k = 20; k < 40; k++) stranger(k, 1, &sl);
        CHECK(host_entry(&l1) == 1);
    }
    /* A late hello for the ended lobby: its final state, the reason, then the saved cancel. */
    from = NSENT;
    w_msg(0, &l1, GZ_MSG_KIND_HELLO, TA.scope, NULL, 0);
    CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, m1.pub, &g) && g.lobby_state == GZ_LOBBY_CANCELLED && g.has_reason &&
          g.reason == 2);
    CHECK(last_sent(0, from, GZ_KIND_CANCEL, m1.pub, &g) && g.reason == 2 && lt_verify(NULL, hk.pub, (gz_lobby_msg_hash(&g, other), other), g.sig));
    CHECK(sent_count(0, from, GZ_KIND_LOBBY_STATUS) == 1 && sent_count(0, from, GZ_KIND_CANCEL) == 1);
    /* Anything but a hello for the ended lobby is dropped: no answer. */
    w_run(1500, 100); /* a hello now would be answered (one a second per link) */
    from = NSENT;
    w_msg(0, &l1, GZ_KIND_UNREADY, TA.scope, NULL, 0);
    w_msg(0, &l1, GZ_KIND_LEAVE, TA.scope, NULL, 0);
    CHECK(NSENT == from);
    /* An unknown lobby: state 0 alone. Asked a second later (one answer a second per link). */
    w_run(1500, 100);
    memset(other, 0x33, 32);
    from = NSENT;
    w_msg(0, &l1, GZ_MSG_KIND_HELLO, other, NULL, 0);
    CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, m1.pub, &g) && g.lobby_state == GZ_LOBBY_UNKNOWN && !g.has_reason &&
          sent_count(0, from, GZ_KIND_CANCEL) == 0);
    /* Closing lasts the lobby's signing budget: then the members' CONNECTs
     * end and the host gives up their seats. */
    {
        int up = 0;
        for (int i = 0; i < 64; i++) up += C[i].used && C[i].up == 1;
        CHECK(up == 6);
        w_run(700000, 5000);
        up = 0;
        for (int i = 0; i < 64; i++) up += C[i].used && C[i].up == 1;
        CHECK(up == 3 && gz_ls_closing_count(N[0].n) == 0 && gz_ls_closing_count(N[1].n) == 0);
        CHECK(UNSEATS[0] == unseats + 3); /* Free: the three members' keys hold no seat any more */
    }
    /* The host restarted in Signing, after lobby B's deadline passed during
     * its round: the unfinished attempt is failed at the start (H13), the
     * lobby takes the Retry, and with nobody Ready past its deadline it is
     * cancelled at once, reason 1 (B4). The members were not connected then:
     * they learn it from the tombstone when they reconnect and say hello. */
    {
        static const uint32_t bretry[] = {0x7e5a0004u, GZ_REC_SEAT, GZ_REC_LOBBY_STATE};
        static const uint32_t bend[] = {GZ_REC_LOBBY_ENDED, GZ_RECORD_SLOT_CLOSED};
        lt_key_t m4;
        gz_link_t l4;
        size_t mark = N[0].n_log;
        wkey(4, 0, slot(4, &TB)->key_index, &m4);
        l4 = h_link(hk.pub, m4.pub);
        CHECK(w_restart(0) == GZ_OK);
        /* Two batches, in this order: the round's end with the lobby back to
         * Open (rule 2), then the lobby's end with its slot's. */
        CHECK(slot(0, &TB) == NULL && said(0, mark, "sign-resume-failed") == 1);
        CHECK(batch_with(0, bretry, 3) && batch_with(0, bend, 2));
        CHECK(slot(1, &TB) != NULL && slot(4, &TB) != NULL);
        from = NSENT;
        w_run(3000, 100);
        CHECK(slot(1, &TB) == NULL && slot(2, &TB) == NULL && slot(4, &TB) == NULL);
        CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, m4.pub, &g) && g.lobby_state == GZ_LOBBY_CANCELLED && g.reason == 1);
        CHECK(last_sent(0, from, GZ_KIND_CANCEL, m4.pub, &g) && g.reason == 1);
        /* And the lobby ended before the restart is answered from the index
         * of ended lobbies, loaded from the journal: the same answer. */
        from = NSENT;
        w_msg(0, &l4, GZ_MSG_KIND_HELLO, TA.scope, NULL, 0);
        CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, m4.pub, &g) && g.lobby_state == GZ_LOBBY_CANCELLED && g.reason == 2);
        CHECK(last_sent(0, from, GZ_KIND_CANCEL, m4.pub, &g) && g.reason == 2);
    }
    no_errors(4);
    w_free(4);
}

/* ---- 3. what a person can get wrong never stops the node, or its next start --------- */

static void test_refusals(void)
{
    terms_t t[9], bad;
    lt_key_t hk;
    uint8_t notkey[33], garbage[40];
    size_t nb;
    whost(&hk);
    /* The host: eight lobbies open; a ninth is refused, not an error. */
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int i = 0; i < 9; i++) make_terms(&t[i], 3, 3, 100 + (uint32_t)i);
    CHECK(member_join(0, &t[0]) == 409 && N[0].n_batches == 0 && gz_route_slot_by_scope(N[0].n, t[0].scope) < 0);
    for (int i = 0; i < 8; i++) CHECK(host_open(&t[i], 0) == 200);
    nb = N[0].n_batches;
    CHECK(host_open(&t[8], 0) == 409 && host_open(&t[0], 0) == 409 && N[0].n_batches == nb);
    /* Terms that are not terms: refused, nothing saved, no key index used. */
    bad = t[8];
    bad.outer[5] ^= 0x40;
    {   /* room again; the ended lobby leaves no timer of its own set (review B of PR 44, L7) */
        uint16_t g7 = slot(0, &t[7])->gen;
        CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[7], 0) == 200);
        for (int k = 0; k < NT[0]; k++)
            CHECK(!((T[0][k].id >> 48) == GZ_AREA_LOBBY && ((T[0][k].id >> 32) & 0xffff) == g7));
    }
    nb = N[0].n_batches;
    CHECK(host_open(&bad, 0) == 400 && N[0].n_batches == nb);
    bad = t[8];
    bad.cn = 3;
    CHECK(host_open(&bad, 0) == 400 && N[0].n_batches == nb);
    CHECK(host_open(&t[7], 0) == 409 && N[0].n_batches == nb); /* an ended lobby is not opened again, with room for it */
    CHECK(host_open(&t[8], 0) == 200);
    CHECK(w_restart(0) == GZ_OK);
    for (int i = 0; i < 7; i++) CHECK(host_state(&t[i]) == GZ_LOBBY_OPEN);
    CHECK(host_state(&t[8]) == GZ_LOBBY_OPEN && slot(0, &t[7]) == NULL);
    /* A member's command on the host, and the reverse: refused. */
    CHECK(member_join(0, &t[0]) == 409 && scope_cmd(0, GZ_CMD_LOBBY_READY, &t[0], 0) == 404);

    /* The member: a bad address, a host key that is no key, conditions that
     * are no conditions. Refused before anything is kept. */
    {
        h_arg_t a[4] = {{12, t[0].scope, 32}, {14, hk.pub, 33}, {16, "no-port-here", 12}, {18, garbage, 5}};
        memset(notkey, 0xff, 33);
        notkey[0] = 0x02;
        memset(garbage, 7, sizeof garbage);
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 3) == 400);
        a[2].v = "[::1]";
        a[2].len = 5;
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 3) == 400);
        a[2].v = ADDR;
        a[2].len = sizeof ADDR - 1;
        a[1].v = notkey;
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 3) == 400);
        a[1].v = hk.pub;
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 4) == 400);
        a[0].len = 31;
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 3) == 400);
        CHECK(N[1].n_batches == 0 && gz_route_slot_by_scope(N[1].n, t[0].scope) < 0);
        CHECK(w_restart(1) == GZ_OK && N[1].n_batches == 0);
    }
    /* A key the port will not sign with (K1: a join carries no signature, so it is made; the first ready,
     * which the contribution key signs and which carries the binding, is not): nothing breaks. */
    SIGN_FAIL[1] = 1;
    CHECK(member_join(1, &t[0]) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &t[0]) && slot(1, &t[0])->lobby.m.joined && h_records_of(&N[1], GZ_REC_JOINED) == 1);
    CHECK(!slot(1, &t[0])->lobby.m.ready && h_records_of(&N[1], GZ_REC_READY_SENT) == 0 &&
          h_records_of(&N[1], GZ_REC_SEAT_KEY) == 0);
    SIGN_FAIL[1] = 0;
    /* A second join for the same lobby, and a ninth lobby: refused. */
    CHECK(member_join(1, &t[0]) == 409);
    for (int i = 1; i < 7; i++) CHECK(member_join(1, &t[i]) == 200);
    CHECK(member_join(1, &t[8]) == 200 && member_join(1, &t[7]) == 409);
    /* A key port that cannot give the slots' keys at a start (an epoch this
     * wallet cannot derive): the node starts, the slots are left out. With
     * the keys back, so are the slots. */
    w_run(2000, 100); /* the joins are made and saved: Lobby records for every slot */
    CHECK(h_records_of(&N[1], GZ_REC_JOINED) >= 7);
    PUB_FAIL[1] = 1;
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) == NULL && N[1].n->np.skipped_slots == 8);
    PUB_FAIL[1] = 0;
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) != NULL && slot(1, &t[8]) != NULL && N[1].n->np.skipped_slots == 0);
    w_run(3000, 100);
    CHECK(slot(1, &t[0])->lobby.m.joined && h_records_of(&N[1], GZ_REC_JOINED) >= 1);
    /* A slot_opened whose address is no address cannot be saved by the node
     * (the join refuses it). Found in storage all the same, it stops no
     * start: the slot is left out. */
    {
        h_t *x = &N[SCRATCH];
        uint8_t rec[200], v[4];
        size_t at = 0;
        w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        gz_put_u32(v, 1);
        gz_rec_put(rec, sizeof rec, &at, 2, v, 4);
        gz_rec_put(rec, sizeof rec, &at, 4, t[0].scope, 32);
        v[0] = 0;
        gz_rec_put(rec, sizeof rec, &at, 6, v, 1);
        gz_rec_put(rec, sizeof rec, &at, 8, hk.pub, 33);
        gz_rec_put(rec, sizeof rec, &at, 10, (const uint8_t *)"no-port-here", 12);
        gz_put_u32(v, 0);
        gz_rec_put(rec, sizeof rec, &at, 12, v, 4);
        gz_put_u32(v, 1);
        gz_rec_put(rec, sizeof rec, &at, 14, v, 4);
        v[0] = 1;
        gz_rec_put(rec, sizeof rec, &at, 22, v, 1);
        h_add_batch(x, 1, 1, GZ_RECORD_SLOT_OPENED, rec, at);
        x->incarnation = 1;
        h_new_node(x);
        CHECK(w_start(SCRATCH) == GZ_OK && x->n->np.skipped_slots == 1 && gz_route_slot_by_scope(x->n, t[0].scope) < 0);
        CHECK_NO_NODE_ERROR(x);
        ALIVE[SCRATCH] = 0;
        h_free(x);
        memset(x, 0, sizeof *x);
    }
    /* Unknown commands in the lobby's and the node's ranges. */
    CHECK(w_cmd(1, 0x01ff, NULL, 0) == 404 && w_cmd(1, 0x04ff, NULL, 0) == 404 && w_cmd(0, 0x010b, NULL, 0) == 404);
    /* The test commands for the stand-in's slots do not reach a slot that
     * holds a lobby: it is closed by its lobby alone, with its records. */
    {
        h_arg_t a[1] = {{12, t[0].scope, 32}};
        size_t nb1 = N[1].n_batches;
        CHECK(w_cmd(1, 0x7e81, a, 1) == 404 && w_cmd(0, 0x7e81, a, 1) == 404 && w_cmd(0, 0x7e83, a, 1) == 404);
        CHECK(slot(1, &t[0]) != NULL && slot(0, &t[0]) != NULL && N[1].n_batches == nb1);
    }
    no_errors(1);
    w_free(1);
}

/* The index of ended lobbies keeps the newest 256: the 257th end forgets the
 * oldest, which is then answered as unknown; every later one is answered
 * with its final state. */
static void test_index(void)
{
    static terms_t t[NP_MAX_ENDED + 1];
    gz_lobby_msg_t g;
    lt_key_t hk;
    uint8_t k[33];
    gz_link_t l;
    size_t from;
    whost(&hk);
    w_world(0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int i = 0; i <= NP_MAX_ENDED; i++) {
        make_terms(&t[i], 3, 3, 1000 + (uint32_t)i);
        CHECK(host_open(&t[i], 0) == 200 && scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[i], 0) == 200);
    }
    h_key('M', 7, k);
    l = h_link(hk.pub, k);
    w_peer(0, &l, 1, 0, 0, 0);
    from = NSENT;
    w_msg(0, &l, GZ_MSG_KIND_HELLO, t[0].scope, NULL, 0);
    CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, k, &g) && g.lobby_state == GZ_LOBBY_UNKNOWN && sent_count(0, from, GZ_KIND_CANCEL) == 0);
    for (int i = 1; i <= NP_MAX_ENDED; i += 85) {
        w_run(1100, 100);
        from = NSENT;
        w_msg(0, &l, GZ_MSG_KIND_HELLO, t[i].scope, NULL, 0);
        CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, k, &g) && g.lobby_state == GZ_LOBBY_CANCELLED && g.reason == 2);
        CHECK(last_sent(0, from, GZ_KIND_CANCEL, k, &g) && !memcmp(g.scope, t[i].scope, 32));
    }
    /* The same after a restart, from the journal. */
    CHECK(w_restart(0) == GZ_OK);
    w_peer(0, &l, 1, 0, 0, 0);
    from = NSENT;
    w_msg(0, &l, GZ_MSG_KIND_HELLO, t[0].scope, NULL, 0);
    CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, k, &g) && g.lobby_state == GZ_LOBBY_UNKNOWN);
    w_run(1100, 100);
    from = NSENT;
    w_msg(0, &l, GZ_MSG_KIND_HELLO, t[NP_MAX_ENDED].scope, NULL, 0);
    CHECK(last_sent(0, from, GZ_KIND_CANCEL, k, &g) && !memcmp(g.scope, t[NP_MAX_ENDED].scope, 32));
    no_errors(0);
    w_free(0);
}

/* ---- 4. the member signing gate ----------------------------------------------------- */

static void test_gates(void)
{
    terms_t t;
    size_t b;
    /* Member 1: AT_JOIN (the default). Member 2: WHEN_UNLOCKED. Member 3: AUTO. */
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    w_node(2, 2, GZ_MEMBER_SIGNING_WHEN_UNLOCKED, GZ_TEST_SIGN_FUNDING);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    /* Both locked members hold seats and are not counted Ready: no check runs
     * that they would make fail (R5). */
    CHECK(host_ready(&t) == 1 && host_state(&t) == GZ_LOBBY_OPEN && h_records_of(&N[0], GZ_REC_FREEZE) == 0);
    CHECK(slot(1, &t)->lobby.m.joined && member_ready(1, &t) == 0 && member_ready(2, &t) == 0 && member_ready(3, &t) == 1);
    /* "Ready" without the passphrase leaves an AT_JOIN lobby locked; with it, ready. */
    scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 0);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 1);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 2);
    /* "Lock signing" closes a lobby's own gate too: the member leaves the
     * count, its scoped secret is forgotten; the passphrase opens it again. */
    CHECK(w_cmd(1, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 1 && FORGETS[1] == 1 && !slot(1, &t)->gate_open);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 2);
    /* The ledger (review qr186 H1): every ready and every unready sent is an entry, the same unready again
     * too: ready, lock (the app's unready, reason 3), ready again. */
    {
        went_t e;
        gz_bytes_t f;
        int r0 = lg_count(1, GZ_ACT_READIED, NULL);
        CHECK(r0 >= 1 && lg_count(1, GZ_ACT_READIED, &e) == r0 && e.who == GZ_WHO_YOU);
        CHECK(lg_count(1, GZ_ACT_UNREADIED, &e) == rs_count(1, 6) && rs_count(1, 6) >= 1 && e.who == GZ_WHO_THE_APP &&
              lg_fact(&e, GZ_ACTX_REASON, &f) && f.len == 2 && gz_get_u16(f.data) == 3);
        CHECK(lg_count(1, GZ_ACT_READIED, NULL) == rs_count(1, 4));
    }
    /* A restart closes every gate: the member tells the host "locked" (saved
     * first), and its seat leaves the count until the person readies again.
     * Twenty restarts in ten minutes do not cost the seat (F4). */
    for (int k = 0; k < 20; k++) {
        slot_t *s;
        int in = 0;
        CHECK(w_restart(1) == GZ_OK);
        w_run(3000, 100);
        CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 1); /* locked: out of the count, each time */
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
        w_run(27000, 500);
        CHECK(member_ready(1, &t) == 1);
        /* The first locked/ready pair is free; the host may ignore a ready
         * past its limit of changes, but the seat is never lost. */
        if (k == 0) CHECK(host_ready(&t) == 2);
        s = slot(0, &t);
        for (uint16_t j = 0; s && j < s->lobby.h.n_seats; j++)
            in += s->lobby.h.seats[j].state == GZ_SEAT_JOINED || s->lobby.h.seats[j].state == GZ_SEAT_READY;
        CHECK(in == 3);
    }
    /* Twenty restarts: twenty "locked" unreadies by the app, identical record for record, and twenty readies
     * by the person, each its own entry; the journal and the ledger agree exactly. */
    {
        went_t e;
        gz_bytes_t f;
        CHECK(rs_count(1, 6) >= 21 && lg_count(1, GZ_ACT_UNREADIED, &e) == rs_count(1, 6) && e.who == GZ_WHO_THE_APP &&
              lg_fact(&e, GZ_ACTX_REASON, &f) && gz_get_u16(f.data) == 3);
        CHECK(rs_count(1, 4) >= 21 && lg_count(1, GZ_ACT_READIED, &e) == rs_count(1, 4) && e.who == GZ_WHO_YOU);
    }
    /* Ten quiet minutes later a ready counts again. */
    w_run(601000, 2000);
    CHECK(w_restart(1) == GZ_OK);
    w_run(3000, 100);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(3000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 2 && slot(0, &t)->lobby.h.n_seats == 3);
    /* The node-wide gate: unlocked, member 2 readies; the check runs and all three sign. */
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && FORGETS[1] == 1);
    CHECK(w_cmd(2, GZ_CMD_SIGNING_UNLOCK, NULL, 0) == 200);
    w_run(2000, 100);
    CHECK(member_ready(2, &t) == 1 && host_ready(&t) == 3 && host_state(&t) == GZ_LOBBY_READY_CHECK);
    w_run(33000, 500);
    CHECK(host_state(&t) == GZ_LOBBY_FUNDING);
    for (int n = 1; n <= 3; n++) CHECK(member_round(n, &t) == GZ_LOBBY_FUNDING);
    /* The AT_JOIN gate closed when its check's round ended: the scoped secret is gone. */
    CHECK(FORGETS[1] == 2 && !slot(1, &t)->gate_open && FORGETS[2] == 0 && FORGETS[3] == 0);
    /* Locking after the round changes nothing that is saved or sent. */
    b = N[2].n_batches;
    CHECK(w_cmd(2, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200 && N[2].n_batches == b);
    no_errors(3);
    w_free(3);

    /* A host whose minimum is met only with locked members never starts a
     * check, also at its deadline: it cancels for the deadline (reason 1). */
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_WHEN_UNLOCKED, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 0);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(590000, 2000);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 0 && h_records_of(&N[0], GZ_REC_FREEZE) == 0);
    w_run(20000, 1000);
    {
        static const uint32_t end[] = {GZ_REC_LOBBY_ENDED, GZ_RECORD_SLOT_CLOSED};
        int up = 0;
        CHECK(slot(0, &t) == NULL && batch_with(0, end, 2) && h_records_of(&N[0], GZ_REC_START_SENT) == 0);
        /* The ledger (second review of #186, N4): the host's own cancel at the deadline, by the app under the
         * lobby's start rule, with its reason; each member's, by the host. */
        {
            went_t e;
            gz_bytes_t f;
            memset(&e, 0, sizeof e);
            CHECK(lg_count(0, GZ_ACT_LOBBY_CANCELLED, &e) == 1 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_START_RULE &&
                  lg_fact(&e, GZ_ACTX_REASON, &f) && f.len == 2 && gz_get_u16(f.data) == 1);
            for (int n = 1; n <= 3; n++)
                CHECK(lg_count(n, GZ_ACT_LOBBY_CANCELLED, &e) == 1 && e.who == GZ_WHO_THE_HOST);
        }
        for (int n = 1; n <= 3; n++) CHECK(slot(n, &t) == NULL && batch_with(n, end, 2));
        /* No round was ever handed over: the slots are Free at once. The
         * host's seats are given up, and the members keep no connection. */
        w_run(2000, 100);
        for (int i = 0; i < 64; i++) up += C[i].used && (C[i].up == 1 || C[i].wanted);
        CHECK(UNSEATS[0] == 3 && up == 0 && gz_ls_closing_count(N[0].n) == 0 && gz_ls_closing_count(N[1].n) == 0);
    }
    no_errors(3);
    w_free(3);
}

/* An AT_JOIN ready with the passphrase, carrying the values digest the person saw (record 16). */
static int ready_seen(int n, const terms_t *t, const uint8_t digest[32])
{
    uint8_t u = 1;
    h_arg_t a[3] = {{12, t->scope, 32}, {14, &u, 1}, {16, digest, 32}};
    return w_cmd(n, GZ_CMD_LOBBY_READY, a, 3);
}

/* Review A of PR 52, M3 and L5: the key hook under AT_JOIN. The factory key exists only once the person
 * readied with the passphrase, and only for the values digest the ready carried; a ready for other
 * values than the lobby's is refused and opens nothing; a lock closes the gate and the key is gone. The
 * contribution key (no factory asked) is the lobby's in any case. Kills sg-at-join-any-digest and the
 * reviewer's a-atjoin-bypass. */
/* A join ready under AT_JOIN (field 24, bound by 26) with the signing engine: the lobby's
 * factory key is derived at the join, as a ready's is (#52), so the key hook gives it for
 * the digest joined for, and not for another (review of #79's join-secret routing). */
static void test_join_ready_key_hook(void)
{
    terms_t t;
    lt_key_t hk;
    uint8_t d[32], other[32], one = 1;
    secp256k1_keypair f, kc;
    whost(&hk);
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(2, 2, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3010);
    CHECK(host_open(&t, 0) == 200);
    gz_terms_current_digest(t.current, t.cn, d);
    memcpy(other, d, 32);
    other[0] ^= 1;
    {
        h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, d, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 5) == 200);
        /* no key before the terms are here (L-4): the join holds none */
        CHECK(slot(1, &t) && !memcmp(slot(1, &t)->gate_secret, (const uint8_t[32]){0}, 32));
        /* member 2 joined ready for values the host does not have: no key at all, ever */
        h_arg_t j2[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, other, 32}};
        CHECK(w_cmd(2, GZ_CMD_LOBBY_JOIN, j2, 5) == 200);
    }
    w_run(4000, 100);
    CHECK(slot(2, &t) && slot(2, &t)->lobby.m.have_terms && !memcmp(slot(2, &t)->gate_secret, (const uint8_t[32]){0}, 32));
    /* and its gate is closed, not open with a key it does not have (boundary review of #55, Low) */
    CHECK(slot(2, &t) && !slot(2, &t)->gate_open && !slot(2, &t)->gate_have && member_ready(2, &t) == 0);
    slot_t *s = slot(1, &t);
    CHECK(s && N[1].n->sign_on && s->gate_open && s->gate_have && !memcmp(s->gate_digest, d, 32));
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);          /* the factory key, for the values joined for */
    CHECK(gz_sg_keys(N[1].n, t.scope, other, &f, &kc) == 0);      /* and for no other */
    /* a lock closes the gate: the secret is wiped, every byte, and the key is gone */
    CHECK(w_cmd(1, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200);
    w_run(1000, 100);
    if (s) {
        uint8_t zero[32] = {0};
        CHECK(!s->gate_have && !memcmp(s->gate_secret, zero, 32));
    }
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0);
    w_free(2);
}

/* The round signer in the node (S1-A A1a part 2, step 2; node.h): with it set, the node fills the engine's signer
 * port from it and keeps the key hook beside it for the cooperative close only (close_on_keys: INTERIM until A1b,
 * D-s1a1b-13). What the node checks before it asks the program's signer anything, as for the key hook: the scope
 * is a lobby of this node (its own (host, epoch, index) passed on); under AT_JOIN a factory key only for the
 * digest the person's ready opened the gate for, and none once the gate is closed; BD5's seat key; an open only
 * for a creation round of an open lobby whose proposal reads. A round signer with a hook missing: no node. */
static int w_zero(const uint8_t *p, size_t n)
{
    uint8_t acc = 0;
    for (size_t i = 0; i < n; i++) acc |= p[i];
    return acc == 0;
}

static void test_round_signer_port(void)
{
    terms_t t;
    lt_key_t hk, k;
    uint8_t d[32], other[32], one = 1, c[33], f[33], sig[64], unknown[32];
    static const uint8_t recs[] = {0x02, 0x01, 0x07};
    static gz_sign_round_t r;
    uint32_t h = 9;
    whost(&hk);
    w_reset();
    memset(RS_PUBS, 0, sizeof RS_PUBS); memset(RS_SIGNS, 0, sizeof RS_SIGNS);
    memset(RS_OPENS, 0, sizeof RS_OPENS); memset(RS_CLOSES, 0, sizeof RS_CLOSES);
    RS_BAD_FACTORY = 0;
    RS_ON[1] = 1;
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    RS_ON[1] = 0;
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3013);
    CHECK(host_open(&t, 0) == 200);
    gz_terms_current_digest(t.current, t.cn, d);
    memcpy(other, d, 32);
    other[0] ^= 1;
    memset(unknown, 0x77, 32);
    {
        h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, d, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 5) == 200);
    }
    w_run(4000, 100);
    slot_t *s = slot(1, &t);
    gz_sign_t *e = N[1].n->sign;
    CHECK(s && N[1].n->sign_on && s->gate_open && s->gate_have && !memcmp(s->gate_digest, d, 32));
    /* the engine's config: the port beside the key hook, routed by purpose */
    CHECK(e && e->cfg.signer.open && e->cfg.signer.pubs && e->cfg.signer.close && e->cfg.keys == gz_sg_keys &&
          e->cfg.close_on_keys == 1 && e->cfg.rebuilt_ack_on_keys == 1);
    if (!s || !e || !e->cfg.signer.open) { w_free(1); return; }
    void *x = e->cfg.signer.ctx;
    /* pubs: the slot's own pair, under the gate's digest */
    CHECK(e->cfg.signer.pubs(x, t.scope, d, c, f) == 1 && RS_PUBS[1] == 1 && RS_HOST == 0 &&
          RS_EPOCH == s->key_epoch && RS_INDEX == s->key_index);
    wkey(1, s->key_epoch, s->key_index, &k);
    CHECK(!memcmp(c, k.pub, 33));
    CHECK(s->lobby.m.seat_key_saved && !memcmp(f, s->lobby.m.factory_key, 33));
    /* another digest: refused before the signer is asked, nothing written */
    memset(c, 0x55, 33); memset(f, 0x55, 33);
    CHECK(e->cfg.signer.pubs(x, t.scope, other, c, f) == 0 && RS_PUBS[1] == 1 && w_zero(c, 33) && w_zero(f, 33));
    CHECK(e->cfg.signer.pubs(x, t.scope, NULL, c, f) == 0 && RS_PUBS[1] == 1);
    /* the contribution key alone needs no gate */
    CHECK(e->cfg.signer.pubs(x, t.scope, NULL, c, NULL) == 1 && RS_PUBS[1] == 2 && !memcmp(c, k.pub, 33));
    /* a scope that is no lobby of this node: nothing asked */
    CHECK(e->cfg.signer.pubs(x, unknown, NULL, c, NULL) == 0 && RS_PUBS[1] == 2);
    /* BD2: a slot of an older epoch than the node's (a restore drew a new one): nothing asked */
    {
        uint32_t ep = N[1].n->np.epoch;
        int have = N[1].n->np.have_epoch;
        N[1].n->np.have_epoch = 1;
        N[1].n->np.epoch = s->key_epoch + 1;
        CHECK(e->cfg.signer.pubs(x, t.scope, NULL, c, NULL) == 0 && RS_PUBS[1] == 2);
        CHECK(e->cfg.signer.sign_msg(x, t.scope, 76, recs, sizeof recs, sig) == 0 && RS_SIGNS[1] == 0);
        N[1].n->np.epoch = ep;
        N[1].n->np.have_epoch = have;
    }
    /* BD5: a factory key that is not the seat's is no key, and the seat is marked */
    RS_BAD_FACTORY = 1;
    memset(f, 0x55, 33);
    CHECK(e->cfg.signer.pubs(x, t.scope, d, c, f) == 0 && RS_PUBS[1] == 3 && w_zero(f, 33) && w_zero(c, 33) && s->bd5_mismatch);
    RS_BAD_FACTORY = 0;
    s->bd5_mismatch = 0;
    /* sign_msg: the slot's pair; another scope never reaches the signer */
    CHECK(e->cfg.signer.sign_msg(x, t.scope, 76, recs, sizeof recs, sig) == 1 && RS_SIGNS[1] == 1 && RS_INDEX == s->key_index);
    CHECK(e->cfg.signer.sign_msg(x, unknown, 76, recs, sizeof recs, sig) == 0 && RS_SIGNS[1] == 1);
    /* open: a cooperative close, a scope with no lobby, or a proposal that does not read: refused, nothing asked */
    memset(&r, 0, sizeof r);
    memcpy(r.def.outer_digest, t.scope, 32);
    memcpy(r.def.terms_digest, d, 32);
    r.def.purpose = GZ_SIGN_PURPOSE_CLOSE;
    CHECK(e->cfg.signer.open(x, &r, &h) == 0 && h == 0 && RS_OPENS[1] == 0);
    r.def.purpose = GZ_SIGN_PURPOSE_CREATION;
    memcpy(r.def.outer_digest, unknown, 32);
    h = 9;
    CHECK(e->cfg.signer.open(x, &r, &h) == 0 && h == 0 && RS_OPENS[1] == 0);
    memcpy(r.def.outer_digest, t.scope, 32);
    r.proposal_len = sizeof recs;
    memcpy(r.proposal, recs, sizeof recs);
    CHECK(e->cfg.signer.open(x, &r, &h) == 0 && h == 0 && RS_OPENS[1] == 0);
    /* a creation proposal that reads, for a check and attempt the lobby did not accept: refused, nothing asked
     * (review A of #329, L3; RULE-NODE:PORT_OPEN_ACCEPTED) */
    {
        static uint8_t ftx[60];
        static gz_tree_proposal_t pp;
        static gz_tree_participant_t pa[2];
        gz_rmsg_propose_in_t pin;
        gz_rmsg_wr_t pw;
        uint8_t rid[32], chk[32], rnd[32], psig[64];
        size_t n, k;
        memset(&pp, 0, sizeof pp); memset(pa, 0, sizeof pa); memset(&pin, 0, sizeof pin);
        memset(rid, 0x21, 32); memset(chk, 0x22, 32); memset(rnd, 0x23, 32); memset(psig, 0x24, 64);
        pp.purpose = GZ_SIGN_PURPOSE_CREATION;
        memcpy(pp.terms_digest, d, 32);
        pp.funding_script_len = 34;
        pp.funding_tx = ftx; pp.funding_tx_len = sizeof ftx;
        pp.participants = pa; pp.n_participants = 2;
        pp.n_tiers = 1; pp.tier_sizes[0] = 1;
        pin.round_id = rid; pin.check_id = chk; pin.host_random = rnd; pin.p = &pp;
        n = gz_rmsg_header(r.proposal, sizeof r.proposal, GZ_KIND_ROUND_PROPOSE, t.scope);
        k = n ? gz_rmsg_propose_encode(&pin, r.proposal + n, sizeof r.proposal - n) : 0;
        CHECK(k > 0);
        gz_rmsg_wr_init(&pw, r.proposal + n + k, sizeof r.proposal - n - k);
        gz_rmsg_put(&pw, GZ_RMSG_SIG_TYPE, psig, 64);
        CHECK(gz_rmsg_wr_ok(&pw));
        r.proposal_len = (uint32_t)(n + k + pw.n);
        memcpy(r.check_id, chk, 32);
        r.attempt = 1;
        CHECK(!gz_lobby_member_accepted(&s->lobby.m, r.check_id, r.attempt, NULL));
        h = 9;
        CHECK(e->cfg.signer.open(x, &r, &h) == 0 && h == 0 && RS_OPENS[1] == 0);
    }
    /* the key hook beside the round signer: a factory key only for a close's basis, which this lobby has none of;
     * the contribution key alone (the rebuilt ack's) is given (review A of #329, L1) */
    {
        secp256k1_keypair kf, kk;
        CHECK(gz_sg_keys(N[1].n, t.scope, d, &kf, &kk) == 0);
        CHECK(gz_sg_keys(N[1].n, t.scope, d, NULL, &kk) == 1);
    }
    /* a lock closes the gate: no factory key any more; the contribution key stays */
    CHECK(w_cmd(1, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200);
    w_run(1000, 100);
    CHECK(!s->gate_have && e->cfg.signer.pubs(x, t.scope, d, c, f) == 0 && RS_PUBS[1] == 3);
    CHECK(e->cfg.signer.pubs(x, t.scope, NULL, c, NULL) == 1 && RS_PUBS[1] == 4);
    w_free(1);
    /* a round signer with a hook missing: the node refuses to start */
    RS_ON[2] = 2;
    w_node_engine(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    RS_ON[2] = 0;
    h_free(&N[2]);
    memset(&N[2], 0, sizeof N[2]);
}

/* The boundary review of #55, Low: a join ready whose factory key cannot be derived (the key
 * port gives no secret) leaves the gate closed, never open with gate_have and a zero secret;
 * the seat is not counted Ready and the person readies again. */
static void test_join_ready_derive_fails(void)
{
    terms_t t;
    lt_key_t hk;
    uint8_t d[32], one = 1;
    secp256k1_keypair f, kc;
    whost(&hk);
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3011);
    CHECK(host_open(&t, 0) == 200);
    gz_terms_current_digest(t.current, t.cn, d);
    W_SECRET_FAIL = 1;
    {
        h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, d, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 5) == 200);
    }
    w_run(4000, 100);
    W_SECRET_FAIL = 0;
    slot_t *s = slot(1, &t);
    CHECK(s && s->lobby.m.have_terms && !s->gate_open && !s->gate_have && !s->gate_derive);
    CHECK(member_ready(1, &t) == 0);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0);
    w_free(1);
}

/* Review A of #55 (refused-ready-keeps-gate): a ready with the passphrase that opens the gate
 * and is then refused by the lobby closes the gate again. The member answered a ready check;
 * a lock closes its gate but keeps it Ready (rule 4, the check in flight); a ready with the
 * passphrase then opens the gate, and the lobby refuses it (already Ready at these values). */
static void test_refused_ready_closes_gate(void)
{
    terms_t t;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 3012);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(1000, 100);
    slot_t *s = slot(1, &t);
    CHECK(host_state(&t) == GZ_LOBBY_READY_CHECK && s && gz_lobby_member_check_in_flight(&s->lobby.m));
    CHECK(w_cmd(1, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200);
    CHECK(s && !s->gate_open && member_ready(1, &t) == 1);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 409);
    CHECK(s && !s->gate_open && !s->gate_have);
    w_free(3);
}

static void test_at_join_key_hook(void)
{
    terms_t t;
    uint8_t d[32], other[32];
    secp256k1_keypair f, kc;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_terms_current_digest(t.current, t.cn, d);
    memcpy(other, d, 32);
    other[0] ^= 1;
    slot_t *s = slot(1, &t);
    CHECK(s && N[1].n->sign_on && !s->gate_have && member_ready(1, &t) == 0);
    if (!s) { w_free(3); return; }
    /* before any ready: no factory key; the contribution key is there */
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0 && gz_sg_keys(N[1].n, t.scope, NULL, NULL, &kc) == 1);
    /* a ready for values the lobby does not have: refused, the gate untouched (L5) */
    CHECK(ready_seen(1, &t, other) == 409 && !s->gate_have && !s->gate_open);
    /* a passphrase ready without the digest: a bad request (scope_cmd sends one since W12) */
    {
        uint8_t u1 = 1;
        h_arg_t r[2] = {{12, t.scope, 32}, {14, &u1, 1}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_READY, r, 2) == 400 && !s->gate_have);
    }
    /* the ready for the values shown: the gate opens, bound to them */
    CHECK(ready_seen(1, &t, d) == 200 && s->gate_have && memcmp(s->gate_digest, d, 32) == 0);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);
    CHECK(gz_sg_keys(N[1].n, t.scope, other, &f, &kc) == 0);     /* a proposal for other values: no key */
    CHECK(gz_sg_keys(N[1].n, t.scope, NULL, &f, &kc) == 0);      /* none named: none */
    /* another ready, for other values, while the gate is open: refused, and the gate keeps its binding */
    CHECK(ready_seen(1, &t, other) == 409 && s->gate_have && memcmp(s->gate_digest, d, 32) == 0);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);
    /* a lock: the gate closes and the key is gone */
    CHECK(w_cmd(1, GZ_CMD_SIGNING_LOCK, NULL, 0) == 200);
    w_run(1000, 100);
    CHECK(!s->gate_have && gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0);
    no_errors(3);
    w_free(3);
}

/* Review A of PR 52, M2: with the engine, terms whose target's tree needs more transactions than the
 * engine signs (GZ_SIGN_MAX_ITEMS) do not open; a node without the engine (the stand-in) has no cap.
 * T1's width-4 shape offered up to 24 members: 69 transactions at 24 (1 + 4 x 17), past 64; at 8, 23. */
static void test_tree_cap(void)
{
    terms_t t;
    w_reset();
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    CHECK(w_start(0) == GZ_OK);
    make_terms(&t, 24, 3, 3000);
    CHECK(host_open(&t, 0) == 400);
    make_terms(&t, 8, 3, 3000);
    CHECK(host_open(&t, 0) == 200);
    no_errors(0);
    w_free(0);
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    CHECK(w_start(0) == GZ_OK);
    make_terms(&t, 24, 3, 3000);
    CHECK(host_open(&t, 0) == 200);
    no_errors(0);
    w_free(0);
}

/* Slice 2b piece 3 (SIGNING-64.md 7.2): the engine now signs I = 8N items, but the node keeps its own tree
 * ceiling, GZ_NODE_MAX_TREE (64), until piece 5. A member node with the engine refuses on receipt terms whose
 * target's tree passes it (24 members of T1's width-4 shape: 69 transactions), before any seat: no joined
 * record, no seat. A member without the engine (the stand-in: no cap) takes the same terms and is seated. */
static void test_tree_cap_member(void)
{
    terms_t t;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);          /* the stand-in host: no cap at its open */
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 24, 3, 3000);
    CHECK(host_open(&t, 0) == 200);
    CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(3000, 100);
    CHECK(h_records_of(&N[1], GZ_REC_JOINED) == 0 && (slot(1, &t) == NULL || !slot(1, &t)->lobby.m.joined));
    CHECK(h_records_of(&N[2], GZ_REC_JOINED) >= 1 && slot(2, &t) && slot(2, &t)->lobby.m.joined);   /* the control */
    no_errors(2);
    w_free(2);
}

/* The setting at run time (open point 46, command 0x0403, P4.3): a locked
 * member set to AUTO readies; set back to WHEN_UNLOCKED it says unready and
 * leaves the count; a value out of range is refused and changes nothing. */
static void test_signing_set(void)
{
    terms_t t;
    uint8_t v;
    h_arg_t a[1] = {{12, &v, 1}};
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(1, 1, GZ_MEMBER_SIGNING_WHEN_UNLOCKED, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 2);
    v = 3;
    CHECK(w_cmd(1, GZ_CMD_SIGNING_SET, a, 1) == 400 && N[1].n->cfg.member_signing == GZ_MEMBER_SIGNING_WHEN_UNLOCKED);
    CHECK(w_cmd(1, GZ_CMD_SIGNING_SET, NULL, 0) == 400);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 2);
    v = GZ_MEMBER_SIGNING_AUTO;
    CHECK(w_cmd(1, GZ_CMD_SIGNING_SET, a, 1) == 200 && N[1].n->cfg.member_signing == GZ_MEMBER_SIGNING_AUTO);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 3);
    v = GZ_MEMBER_SIGNING_WHEN_UNLOCKED;
    CHECK(w_cmd(1, GZ_CMD_SIGNING_SET, a, 1) == 200);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 0 && host_ready(&t) == 2);
    CHECK(w_cmd(1, GZ_CMD_SIGNING_UNLOCK, NULL, 0) == 200);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 3);
    no_errors(3);
    w_free(3);
}

/* ---- 5. the engine rule: a hostile peer, the chain and the person, at random --------- */

static uint64_t RNG = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(uint32_t n)
{
    RNG ^= RNG << 13;
    RNG ^= RNG >> 7;
    RNG ^= RNG << 17;
    return n ? (uint32_t)((RNG >> 11) % n) : 0;
}

static void test_hostile(unsigned long events, uint64_t seed)
{
    static const uint16_t kinds[] = {16, 18, 20, 22, 24, 26, 28, 30, 32, 34, 36, 63, 64, 70, 78, 80, 81, 130,
                                     32767, 0, 2, 0xffff, 15, 17};
    static const uint16_t codes[] = {GZ_CMD_API_PAUSE, GZ_CMD_API_SET_SIGNING, GZ_CMD_API_SET_CONDITIONS, 0x0d7f, 0x010a,
                                     GZ_CMD_LOBBY_OPEN, GZ_CMD_LOBBY_JOIN, GZ_CMD_LOBBY_READY, GZ_CMD_LOBBY_UNREADY,
                                     GZ_CMD_LOBBY_LEAVE, GZ_CMD_LOBBY_SET_VALUES, GZ_CMD_LOBBY_REMOVE,
                                     GZ_CMD_LOBBY_CANCEL, GZ_CMD_SIGNING_UNLOCK, GZ_CMD_SIGNING_LOCK, 0x7e86, 0x0109,
                                     0x0400, 0x7e80, 0x7e81};
    terms_t t[4];
    lt_key_t hk;
    uint8_t rec[600], scope[32];
    unsigned long done = 0;
    RNG = seed * 0x9e3779b97f4a7c15ull + 1;
    whost(&hk);
    two_lobbies(GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_RETRY);
    t[0] = TA;
    t[1] = TB;
    make_terms(&t[2], 3, 3, 50);
    make_terms(&t[3], 3, 3, 51);
    CHECK(host_open(&t[2], 1) == 200 && scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[2], 0) == 200); /* an ended lobby */
    w_run(2000, 100);
    while (done < events && ERRORS == 0 && N[0].n_batches < H_MAX_BATCHES - 600 && N[1].n_batches < H_MAX_BATCHES - 600 &&
           N[2].n_batches < H_MAX_BATCHES - 600) {
        int n = (int)rnd(3); /* the host, member 1, member 2 */
        if (done % 400 == 0) { /* a lobby that ended is followed by a new one, which the members are invited to */
            int which = (int)rnd(2);
            if (!slot(0, &t[which])) {
                make_terms(&t[which], 3, 3, 5000 + (uint32_t)done);
                SIGN_FAIL[0] = 0;
                host_open(&t[which], (int)rnd(2));
                for (int m = 1; m <= 4; m++)
                    if (rnd(4)) member_join(m, &t[which]);
            }
        }
        uint32_t what = rnd(100);
        size_t len = rnd(4) ? rnd(300) : rnd(sizeof rec);
        const terms_t *tt = &t[rnd(4)];
        done++;
        for (size_t i = 0; i < len; i++) rec[i] = (uint8_t)rnd(256);
        if (rnd(3) == 0 && NSENT) { /* something a node really sent, as it was or with a byte changed */
            const wsent_t *s = &SENT[rnd((uint32_t)NSENT)];
            len = s->len;
            memcpy(rec, s->rec, len);
            if (len && rnd(2)) rec[rnd((uint32_t)len)] ^= (uint8_t)(1u << rnd(8));
        }
        switch (rnd(5)) {
        case 0: memset(scope, 0, 32); break;
        case 1: for (int i = 0; i < 32; i++) scope[i] = (uint8_t)rnd(256); break;
        default: memcpy(scope, tt->scope, 32); break;
        }
        if (what < 55) { /* a message, on a real link or on any other */
            gz_link_t l;
            wconn_t *c = &C[rnd(8)];
            uint8_t k[33];
            h_key('M', rnd(90), k);
            if (n == 0) l = rnd(3) && c->used ? h_link(hk.pub, c->mlink.local.key) : h_link(hk.pub, k);
            else l = rnd(4) && c->used ? c->mlink : h_link(k, hk.pub);
            if (n == 0 && rnd(8) == 0) w_peer(0, &l, 1, 0, 0, 0);
            w_msg(n, &l, rnd(10) ? kinds[rnd(sizeof kinds / sizeof kinds[0])] : (uint16_t)rnd(65536), scope, rec, len);
        } else if (what < 62) { /* connections come and go */
            gz_link_t l;
            uint8_t k[33];
            h_key('M', rnd(90), k);
            l = n == 0 ? h_link(hk.pub, k) : h_link(k, hk.pub);
            w_peer(n, &l, (int)rnd(2), n != 0, rnd(3), rnd(40));
        } else if (what < 72) { /* timers: set ones early, and ids nobody set */
            gz_event_t ev;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_TIMER_FIRED;
            if (NT[n] && rnd(3)) ev.u.timer.timer_id = T[n][rnd((uint32_t)NT[n])].id;
            else ev.u.timer.timer_id = ((uint64_t)rnd(6) << 48) | ((uint64_t)rnd(12) << 32) | (0x4c000000u + rnd(8));
            w_event(n, &ev);
        } else if (what < 90) { /* the person, with good and bad arguments */
            h_arg_t a[4];
            size_t na = rnd(5);
            memset(a, 0, sizeof a);
            uint16_t code = codes[rnd(sizeof codes / sizeof codes[0])];
            for (size_t i = 0; i < na; i++) {
                a[i].type = 12 + 2 * i;
                /* One draw decides scope or record bytes, so a length never
                 * runs past the 32-byte scope. */
                int use_scope = i == 0 && rnd(4);
                a[i].v = use_scope ? scope : rec + rnd(64);
                a[i].len = use_scope ? 32 : rnd(3) == 0 ? rnd(200) : (size_t[]){1, 2, 8, 33, 16}[rnd(5)];
            }
            if (code == GZ_CMD_LOBBY_JOIN && rnd(2)) { /* a join that could be real */
                a[0].type = 12; a[0].v = scope; a[0].len = 32;
                a[1].type = 14; a[1].v = hk.pub; a[1].len = 33;
                a[2].type = 16; a[2].v = ADDR; a[2].len = sizeof ADDR - 1;
                na = 3;
            }
            if (code == GZ_CMD_LOBBY_OPEN && rnd(2)) {
                a[0].type = 12; a[0].v = t[3].outer; a[0].len = t[3].on;
                a[1].type = 14; a[1].v = t[3].current; a[1].len = t[3].cn;
                na = 2;
            }
            w_cmd(n, code, a, na);
        } else if (what < 94) { /* the chain */
            gz_event_t ev;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = (gz_chain_kind_t)(1 + rnd(6));
            ev.u.chain.height = rnd(1000);
            ev.u.chain.confirmations = rnd(8);
            w_event(n, &ev);
        } else if (what < 97) { /* the key port stops signing for a while */
            SIGN_FAIL[n] = (int)rnd(2);
        } else if (what < 99) { /* time passes: seconds, or the rest of an hour */
            w_run(rnd(4) ? 1000 + rnd(30000) : 600000, 1000 + rnd(20000));
        } else { /* a crash and a restart on what was saved */
            SIGN_FAIL[n] = 0;
            gz_status_t rs = w_restart(n);
            if (rs != GZ_OK) {
                ERRORS++;
                printf("a start of node %d failed after %lu events: status %d, error area 0x%04x, %zu batches\n", n, done,
                       (int)rs, (unsigned)gz_node_error_area(N[n].n), N[n].n_batches);
                for (size_t i = 0; i < N[n].n_batches; i++) {
                    printf("  batch %zu (%llu.%llu):", i, (unsigned long long)N[n].batches[i].id.incarnation,
                           (unsigned long long)N[n].batches[i].id.sequence);
                    for (size_t k = 0; k < N[n].batches[i].n; k++)
                        printf(" %08x/%zu", (unsigned)N[n].batches[i].recs[k].type, N[n].batches[i].recs[k].bytes.len);
                    printf("\n");
                }
            }
        }
    }
    printf("  hostile: %lu events, %zu batches on the host, %zu and %zu on the members\n", done, N[0].n_batches,
           N[1].n_batches, N[2].n_batches);
    for (int n = 0; n <= 4; n++) {
        SIGN_FAIL[n] = 0;
        CHECK(w_restart(n) == GZ_OK); /* and whatever was saved starts again */
    }
    no_errors(4);
    w_free(4);
}

/* ---- 6. seats and the connection table (review A of PR 44, M1) --------------------- */

/* The entries the table keeps for seats beside the unseated places. */
#define NP_CONNS_FOR_SEATS (NP_MAX_CONNS - NP_MAX_UNSEATED)

/* The host offers more seats than its table can hold beside the unseated
 * places. An outsider takes seat after seat on fresh keys: the joins past
 * NP_MAX_SEATED are refused like joins to a full lobby, never a node error,
 * and an honest member that holds a seat still gets an entry when it comes
 * back while strangers crowd the table. */
static void test_seat_capacity(void)
{
    terms_t t[8];
    gz_link_t l, honest, sl;
    gz_lobby_msg_t g;
    lt_key_t hk, m1;
    int who = 0, refused = 0;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int i = 0; i < 8; i++) {
        make_terms(&t[i], 7, 3, 200 + (uint32_t)i);
        CHECK(host_open(&t[i], 1) == 200);
    }
    CHECK(member_join(1, &t[0]) == 200);
    w_run(2000, 100);
    CHECK(host_seated() == 1 && slot(1, &t[0]) != NULL);
    wkey(1, 0, slot(1, &t[0])->key_index, &m1);
    honest = h_link(hk.pub, m1.pub);
    CHECK(host_entry(&honest) == 1);
    /* 8 lobbies of 7 seats: 56 offered, 48 kept for seats. */
    for (int round = 0; round < 7; round++)
        for (int i = 0; i < 8; i++) {
            size_t before = host_seated(), from = NSENT;
            outsider_join(++who, &t[i], &l);
            if (host_seated() == before) {
                refused++;
                CHECK(last_sent(0, from, GZ_KIND_LOBBY_STATUS, l.remote.key, &g) && g.seat_state == GZ_SEAT_REFUSED);
            }
        }
    CHECK(host_seated() == NP_CONNS_FOR_SEATS && refused == 56 - 47);
    no_errors(1);
    /* The honest member's connection drops; strangers crowd in; it comes back. */
    w_peer(0, &honest, 0, 0, 0, 0);
    for (int k = 0; k < 24; k++) stranger(100 + k, k & 1, &sl);
    w_peer(0, &honest, 1, 0, 0, 0);
    CHECK(host_entry(&honest) == 1);
    no_errors(1);
    w_free(1);
}

/* "Ready" with the passphrase that the lobby refuses leaves the gate as it
 * was: closed, its scoped secret forgotten (review A of PR 44, L3). */
static void test_gate_refused_ready(void)
{
    terms_t t;
    int forgets;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 4000);
    CHECK(host_open(&t, 0) == 200);
    CHECK(member_join(1, &t) == 200 && slot(1, &t) != NULL && !slot(1, &t)->gate_open);
    forgets = FORGETS[1];
    /* Not connected yet, so no terms and no seat to ready: refused. */
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 409);
    CHECK(!slot(1, &t)->gate_open && FORGETS[1] == forgets + 1);
    no_errors(1);
    w_free(1);
}

/* The host sets the lobby's values again (the same values, a new version):
 * every member's current digest changes. */
static int host_set_same_values(const terms_t *t)
{
    slot_t *s = slot(0, t);
    uint8_t vals[8 * GZ_TERMS_MAX_ADJ];
    size_t n;
    if (!s) return -1;
    n = s->lobby.h.values.n_values;
    for (size_t k = 0; k < n; k++) gz_put_u64(vals + 8 * k, s->lobby.h.values.val[k].value);
    h_arg_t a[2] = {{12, t->scope, 32}, {14, vals, 8 * n}};
    return w_cmd(0, GZ_CMD_LOBBY_SET_VALUES, a, 2);
}

/* The AT_JOIN gate is bound to the terms the person saw (RULE-NODE:GATE_DIGEST;
 * kills sg-gate-digest-off and sg-refused-ready-rebinds, which no test reached
 * before #89's CI ran these mutants).
 *
 * Why the existing tests missed them. test_at_join_key_hook readies for the
 * shown values and then for other values, but the second ready is refused at
 * its own digest check (RULE-NODE:READY_SEEN_DIGEST), before the gate is
 * touched; and the lobby's current terms never change behind an open gate,
 * so the gate's own compare in ls_may_answer is never asked a question it
 * could answer wrongly. A refused ready that had rebound the gate (the only
 * way to reach the restore) needs a ready for the current values that the
 * lobby itself refuses; no test made one.
 *
 * 1. The member readies for the values shown: the gate opens for that digest.
 * 2. The host sets new values (a new version): the gate does not answer for
 *    them. The member is not ready, and no factory key exists for them.
 * 3. A ready for the new values that the lobby refuses (it is made to refuse
 *    by marking the member not joined, a state the lobby refuses a ready in):
 *    the gate keeps the digest it had, not the refused ready's.
 * 4. The person readies for the new values: the gate opens for them. */
static void test_gate_bound_to_terms(void)
{
    terms_t t;
    uint8_t d[32], d2[32];
    secp256k1_keypair f, kc;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 5000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && N[1].n->sign_on && s->lobby.m.have_terms);
    if (!s) { w_free(3); return; }
    memcpy(d, s->lobby.m.current_digest, 32);
    /* 1 */
    CHECK(ready_seen(1, &t, d) == 200 && s->gate_open && s->gate_have && memcmp(s->gate_digest, d, 32) == 0);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 3);
    /* 2 */
    CHECK(host_set_same_values(&t) == 200);
    w_run(2000, 100);
    memcpy(d2, s->lobby.m.current_digest, 32);
    CHECK(memcmp(d2, d, 32) != 0);                          /* the member has the new values */
    CHECK(host_ready(&t) == 2);                             /* the gate does not answer for them: the other two re-ready, not this one */
    CHECK(memcmp(s->gate_digest, d, 32) == 0);              /* still bound to what the person saw */
    CHECK(gz_sg_keys(N[1].n, t.scope, d2, &f, &kc) == 0);   /* no factory key for the new values */
    /* 3 */
    s->lobby.m.joined = 0;
    CHECK(ready_seen(1, &t, d2) == 409);
    s->lobby.m.joined = 1;
    CHECK(s->gate_have && memcmp(s->gate_digest, d, 32) == 0);   /* the refused ready did not rebind */
    CHECK(gz_sg_keys(N[1].n, t.scope, d2, &f, &kc) == 0);
    /* 4 */
    CHECK(ready_seen(1, &t, d2) == 200 && memcmp(s->gate_digest, d2, 32) == 0);
    w_run(1000, 100);
    CHECK(member_ready(1, &t) == 1 && gz_sg_keys(N[1].n, t.scope, d2, &f, &kc) == 1);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0);    /* and none for the old values */
    no_errors(3);
    w_free(3);
}

/* ---- 7. a slot left out at a start keeps its place (review B of PR 44, H1) ---------- */

/* The key port cannot give a slot's keys at a start, and gives them again
 * right after it: the slot is a placeholder that keeps its scope and its
 * place, the person is told, and the same lobby joined or opened again, or
 * eight others, is refused. So the next start, with the keys, loads the same
 * journal the same way: P1 (rejoin), P2 (eight others) and P3 (reopen) of
 * the review, each followed by that start. */
static void test_left_out(void)
{
    terms_t t[9];
    size_t mark;
    int ok = 0;
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int i = 0; i < 9; i++) make_terms(&t[i], 3, 3, 600 + (uint32_t)i);
    for (int i = 0; i < 8; i++) CHECK(host_open(&t[i], 0) == 200);
    CHECK(member_join(1, &t[0]) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &t[0]) && slot(1, &t[0])->lobby.m.joined);
    /* P1: the member. */
    PUB_FAIL[1] = 1;
    mark = N[1].n_log;
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) == NULL && N[1].n->np.skipped_slots == 1);
    PUB_FAIL[1] = 0;
    CHECK(said(1, mark, "attention lobby-left-out scope=") == 1);
    {   /* and its attention item, emitted at the start (P6a) */
        char aid[80];
        const char *id = gz_api_local_id(N[1].n, t[0].scope);
        snprintf(aid, sizeof aid, "att_%s", id ? id + 4 : "");
        CHECK(id && vf8(view_of(1, GZ_VIEW_ATTENTION, aid), GZ_VAT_CODE) == GZ_ATT_LOBBY_LEFT_OUT);
    }
    CHECK(member_join(1, &t[0]) == 503 && scope_cmd(1, GZ_CMD_LOBBY_READY, &t[0], 0) == 503);
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) != NULL && N[1].n->np.skipped_slots == 0);
    w_run(3000, 100);
    CHECK(slot(1, &t[0]) && slot(1, &t[0])->lobby.m.joined);
    /* P2: the member again; eight other lobbies: seven places are free. */
    PUB_FAIL[1] = 1;
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) == NULL);
    PUB_FAIL[1] = 0;
    for (int i = 1; i < 9; i++) ok += member_join(1, &t[i]) == 200;
    CHECK(ok == 7);
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[0]) != NULL && N[1].n->np.skipped_slots == 0);
    /* P3: the host. */
    PUB_FAIL[0] = 1;
    mark = N[0].n_log;
    CHECK(w_restart(0) == GZ_OK && host_state(&t[0]) == -1 && N[0].n->np.skipped_slots == 8);
    PUB_FAIL[0] = 0;
    CHECK(said(0, mark, "attention lobby-left-out scope=") == 8);
    CHECK(host_open(&t[0], 0) == 409 && host_open(&t[8], 0) == 409); /* no place: the placeholders hold all eight */
    CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[1], 0) == 503);
    CHECK(w_restart(0) == GZ_OK && host_state(&t[0]) == GZ_LOBBY_OPEN && N[0].n->np.skipped_slots == 0);
    /* A placeholder whose lobby ended before the start is Free at it. */
    CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[2], 0) == 200);
    PUB_FAIL[0] = 1;
    CHECK(w_restart(0) == GZ_OK);
    PUB_FAIL[0] = 0;
    CHECK(host_open(&t[8], 0) == 200);
    CHECK(w_restart(0) == GZ_OK && N[0].n->np.skipped_slots == 0 && host_state(&t[8]) == GZ_LOBBY_OPEN &&
          host_state(&t[2]) == -1);
    no_errors(1);
    w_free(1);
}

/* ---- 8. a Node record with a field this program does not know ------------------------ */

/* slot_opened with an even field this program does not know (a newer
 * program requires it), or a key index whose pair would wrap: damage, so the
 * start refuses it. An odd unknown field is skipped (review B of PR 44, L3,
 * L4). A key index above 0xfffffff0, which allocation never reaches, is
 * refused too, as a second defence after the sealed journal: near the top
 * the contribution index would meet the program's reserved indexes and the
 * factory index wrap (cases 4 and 5; 0xfffffff0 itself still loads, case 6). */
static void test_node_record_fields(void)
{
    lt_key_t hk;
    terms_t t;
    whost(&hk);
    w_reset();
    make_terms(&t, 3, 3, 700);
    static const uint32_t index_of[7] = {1, 0xffffffffu, 1, 1, 0xfffffffeu, 0xfffffff1u, 0xfffffff0u};
    for (int k = 0; k < 7; k++) {
        h_t *x = &N[SCRATCH];
        uint8_t rec[300], v[4];
        size_t at = 0;
        gz_status_t st;
        w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        gz_put_u32(v, 1);
        gz_rec_put(rec, sizeof rec, &at, 2, v, 4);
        gz_rec_put(rec, sizeof rec, &at, 4, t.scope, 32);
        v[0] = 0;
        gz_rec_put(rec, sizeof rec, &at, 6, v, 1);
        gz_rec_put(rec, sizeof rec, &at, 8, hk.pub, 33);
        gz_rec_put(rec, sizeof rec, &at, 10, (const uint8_t *)ADDR, sizeof ADDR - 1);
        gz_put_u32(v, 0);
        gz_rec_put(rec, sizeof rec, &at, 12, v, 4);
        gz_put_u32(v, index_of[k]);
        gz_rec_put(rec, sizeof rec, &at, 14, v, 4);
        v[0] = 1;
        gz_rec_put(rec, sizeof rec, &at, 22, v, 1);
        if (k == 2) gz_rec_put(rec, sizeof rec, &at, 26, v, 1); /* unknown, even (24 is the conditions' version now) */
        if (k == 4) gz_rec_put(rec, sizeof rec, &at, 24, v, 1); /* the conditions' version, not 4 bytes */
        if (k == 3) gz_rec_put(rec, sizeof rec, &at, 25, v, 1); /* unknown, odd */
        h_add_batch(x, 1, 1, GZ_RECORD_SLOT_OPENED, rec, at);
        x->incarnation = 1;
        h_new_node(x);
        st = w_start(SCRATCH);
        if (k == 1 || k == 2 || k == 4 || k == 5) {
            CHECK(st == GZ_ERR_CORRUPT);   /* the start refuses: no slot is loaded */
        } else {
            CHECK(st == GZ_OK);
            CHECK(gz_route_slot_by_scope(x->n, t.scope) >= 0);
        }
        ALIVE[SCRATCH] = 0;
        NT[SCRATCH] = 0;
        for (int i = 0; i < 64; i++)
            if (C[i].used && C[i].node == SCRATCH) C[i].used = 0;
        h_free(x);
        memset(x, 0, sizeof *x);
    }
    CHECK(ERRORS == 0);
}

/* ---- 9. a timer set in the step that ends a lobby (review B of PR 44, L7) ------------- */

/* A cancel within a second of a seat's last lobby_status: the lobby wants
 * to send the final status a second later and sets a timer in the very step
 * that ends its slot. The slot is Free, and the timer is not set. */
static void test_timer_of_ended_lobby(void)
{
    terms_t t;
    uint16_t g;
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 800);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(400, 100);
    CHECK(slot(0, &t) != NULL && slot(1, &t) && slot(1, &t)->lobby.m.joined);
    g = slot(0, &t)->gen;
    CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t, 0) == 200 && slot(0, &t) == NULL);
    for (int k = 0; k < NT[0]; k++) CHECK(!((T[0][k].id >> 48) == GZ_AREA_LOBBY && ((T[0][k].id >> 32) & 0xffff) == g));
    w_run(3000, 100);
    no_errors(1);
    w_free(1);
}

/* ---- 10. the view and the API engine (P6a) ------------------------------------------ */

static const char *lid(int n, const terms_t *t)
{
    slot_t *s = slot(n, t);
    return s ? s->view.local_id : "";
}

/* An API request, as the API server sends it: an id, a method, a path, a
 * digest (here 32 bytes of `dig`), the command and its arguments. */
static int w_req(int n, uint16_t code, const char *rid, const char *path, uint8_t dig, const h_arg_t *args, size_t na)
{
    static uint8_t buf[8192];
    uint8_t c2[2], d[32];
    size_t at = 0, mark;
    if (N[n].n_log > H_MAX_LOG - 2000) N[n].n_log = 0; /* the log is a window, as in w_event */
    mark = N[n].n_log;
    int status = 0;
    gz_event_t ev;
    memset(d, dig, 32);
    gz_put_u16(c2, code);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)rid, strlen(rid));
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_METHOD, (const uint8_t *)"POST", 4);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_PATH, (const uint8_t *)path, strlen(path));
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_DIGEST, d, 32);
    gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2);
    for (size_t i = 0; i < na; i++) gz_rec_put(buf, sizeof buf, &at, args[i].type, args[i].v, args[i].len);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_USER_COMMAND;
    ev.u.user.bytes.data = buf;
    ev.u.user.bytes.len = at;
    if (w_event(n, &ev) != GZ_OK) return -1;
    for (size_t i = mark; i < N[n].n_log; i++)
        if (N[n].log[i].a.kind == GZ_ACTION_NOTIFY && !strncmp(N[n].log[i].text, "result ", 7)) status = atoi(N[n].log[i].text + 7);
    return status;
}

/* Kinds 2, 3 and 1: a member's lobby, a hosted lobby, the status; through
 * Funding; then every node restarted, and every object emitted again, no
 * older than before (rule 7). */
static void test_views(void)
{
    wview_t *w;
    gz_bytes_t v;
    two_lobbies(GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_run(3000, 100);
    /* Every lobby has a local id, saved in its slot's first batch (7.3, 7.5). */
    CHECK(strncmp(lid(0, &TA), "lob_", 4) == 0 && strlen(lid(0, &TA)) == 20 && strcmp(lid(0, &TA), lid(0, &TB)) != 0);
    CHECK(strncmp(lid(1, &TA), "lob_", 4) == 0 && h_records_of(&N[1], GZ_RECORD_LOCAL_IDS) == 2);
    /* The member's lobby. */
    w = view_of(1, GZ_VIEW_LOBBY, lid(1, &TA));
    CHECK(w && vf(w, GZ_VLB_FINGERPRINT, &v) && v.len == 32 && !memcmp(v.data, TA.scope, 32));
    CHECK(vf(w, GZ_VLB_HOST_KEY, &v) && v.len == 33 && vf(w, GZ_VLB_HOST_ADDRESS, &v) && v.len == sizeof ADDR - 1);
    CHECK(vf8(w, GZ_VLB_SEAT) == GZ_VSEAT_READY && vf(w, GZ_VLB_READY_VERSION, &v) && v.len == 4);
    CHECK(vf(w, GZ_VLB_GATE, &v) && v.len == 10 && v.data[0] == GZ_GATE_NONE && v.data[1] == 1);
    CHECK(vf(w, GZ_VLB_OUTER, &v) && v.len == TA.on && !memcmp(v.data, TA.outer, TA.on));
    CHECK(vf(w, GZ_VLB_FIT, &v) && v.len == 18 && v.data[0] == GZ_VFIT_FITS && v.data[1] == 0);
    CHECK(!vf(w, GZ_VLB_OUTCOME, &v) && !vf(w, GZ_VLB_LOCKED_SINCE, &v) && vf(w, GZ_VLB_SINCE, &v));
    CHECK(vf8(w, GZ_VLB_DOING) == GZ_DOING_READY_CHECK || vf8(w, GZ_VLB_DOING) == GZ_DOING_IN_LOBBY_WAITING);
    /* The hosted lobby: three seats, each Ready, in order of joining. */
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &TA));
    CHECK(w && vf(w, GZ_VHL_COUNTS, &v) && v.len == 8 && gz_get_u16(v.data) == 3 && gz_get_u16(v.data + 2) == 3 &&
          gz_get_u16(v.data + 4) == 0 && gz_get_u16(v.data + 6) == 0);
    CHECK(vf(w, GZ_VHL_SEATS, &v) && v.len == 3 * GZ_VHL_SEAT_LEN);
    for (int k = 0; k < 3 && v.len == 3 * GZ_VHL_SEAT_LEN; k++) {
        lt_key_t mk;
        wkey(k + 1, 0, slot(k + 1, &TA)->key_index, &mk);
        CHECK(!memcmp(v.data + k * GZ_VHL_SEAT_LEN, mk.pub, 33) && v.data[k * GZ_VHL_SEAT_LEN + 33] == GZ_VSEAT_READY &&
              (v.data[k * GZ_VHL_SEAT_LEN + 34] & GZ_VHL_F_CONNECTED));
    }
    CHECK(vf8(w, GZ_VHL_LISTED) == 1 && vf8(view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &TB)), GZ_VHL_LISTED) == 0);
    /* The status: the role, both lobbies, the signing setting in force. */
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(w && vf8(w, GZ_VST_ROLE) == 0 && vf(w, GZ_VST_SIGNING, &v) && v.len == 7 && v.data[0] == GZ_MEMBER_SIGNING_AUTO &&
          v.data[1] == 0xff && vf(w, GZ_VST_PAUSE, &v) && v.data[0] == GZ_PAUSE_OFF);
    CHECK(vf(w, GZ_VST_LOBBIES, &v) && v.len == 2 * (12 + 20) && vf(w, GZ_VST_DOING, &v) && v.len == 30);
    CHECK(vf8(view_of(0, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID), GZ_VST_ROLE) == 1);
    /* Funding: the round and the outcome. */
    w_run(32000, 500);
    w = view_of(1, GZ_VIEW_LOBBY, lid(1, &TA));
    CHECK(vf8(w, GZ_VLB_ROUND) == GZ_LOBBY_FUNDING && vf(w, GZ_VLB_OUTCOME, &v) && v.data[0] == GZ_OUTCOME_STARTED &&
          vf8(w, GZ_VLB_DOING) == GZ_DOING_AWAITING_FUNDING);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &TB));
    CHECK(vf8(w, GZ_VHL_STAGE) == GZ_LOBBY_FUNDING && vf(w, GZ_VHL_ROUND, &v) && v.len == 9 && v.data[0] == 1);
    no_errors(4);
    /* A crash of every node (kill -9): the program forgets the view; each
     * start emits every object again, newer than before (rule 7). */
    for (int n = 0; n <= 4; n++) CHECK(w_restart(n) == GZ_OK);
    CHECK(view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &TA)) && view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &TB)));
    CHECK(view_of(1, GZ_VIEW_LOBBY, lid(1, &TA)) && view_of(1, GZ_VIEW_LOBBY, lid(1, &TB)) &&
          view_of(4, GZ_VIEW_LOBBY, lid(4, &TB)) && view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID));
    CHECK(vf8(view_of(1, GZ_VIEW_LOBBY, lid(1, &TA)), GZ_VLB_ROUND) == GZ_LOBBY_FUNDING);
    no_errors(4);
    w_free(4);
}

/* A member whose conditions refuse the terms: its lobby's last object says
 * so, with the failing condition and both values (14.1, refused_at_check). */
static void test_view_refusal(void)
{
    terms_t t;
    uint8_t cond[27];
    lt_key_t hk;
    gz_bytes_t v;
    const char *id;
    wview_t *w;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 900);
    CHECK(host_open(&t, 0) == 200);
    memset(cond, 0, sizeof cond);
    gz_put_u16(cond + 23, 50);   /* the terms' minimum must be at least 50 */
    h_arg_t a[4] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {18, cond, sizeof cond}};
    CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 4) == 200);
    id = gz_api_local_id(N[1].n, t.scope);
    CHECK(id != NULL);
    w_run(3000, 100);
    /* It does not join terms its conditions refuse; the object says which term, with both values. */
    w = view_of(1, GZ_VIEW_LOBBY, id ? id : "");
    CHECK(w && vf8(w, GZ_VLB_SEAT) != GZ_VSEAT_JOINED && vf8(w, GZ_VLB_SEAT) != GZ_VSEAT_READY);
    CHECK(vf(w, GZ_VLB_FIT, &v) && v.len == 18 && v.data[0] == GZ_VFIT_DOES_NOT_FIT && v.data[1] == GZ_TT_MINIMUM &&
          gz_get_u64(v.data + 2) == 50 && gz_get_u64(v.data + 10) == 3);
    no_errors(1);
    w_free(1);
}

/* The host's side: a seat that refused (unready reason 1, 15.3), counted and
 * raised as attention; the member's side behind a closed gate: locked, with
 * its attention item, which goes once the person readies with the passphrase. */
static void test_view_seats(void)
{
    terms_t t;
    lt_key_t hk, m1;
    gz_link_t l1;
    gz_bytes_t v;
    wview_t *w;
    char aid[80];
    uint8_t rec[4] = {0x01, 0x02, 0x00, 0x01};
    whost(&hk);
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 950);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(3000, 100);
    /* Member 1 is locked (AT_JOIN, no passphrase yet). */
    w = view_of(1, GZ_VIEW_LOBBY, lid(1, &t));
    CHECK(w && vf8(w, GZ_VLB_SEAT) == GZ_VSEAT_JOINED && vf(w, GZ_VLB_LOCKED_SINCE, &v) && vf(w, GZ_VLB_GATE, &v) &&
          v.data[0] == GZ_GATE_PER_LOBBY && v.data[1] == 0 && vf8(w, GZ_VLB_DOING) == GZ_DOING_IN_LOBBY_NOT_COUNTED);
    snprintf(aid, sizeof aid, "att_%s", lid(1, &t) + 4);
    w = view_of(1, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_UNLOCK_TO_TAKE_PART);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(w && vf(w, GZ_VHL_COUNTS, &v) && gz_get_u16(v.data) == 2 && gz_get_u16(v.data + 2) == 1);
    /* The passphrase: the gate opens for the readied values; the item goes. */
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(1000, 100);
    w = view_of(1, GZ_VIEW_LOBBY, lid(1, &t));
    CHECK(w && vf8(w, GZ_VLB_SEAT) == GZ_VSEAT_READY && vf(w, GZ_VLB_GATE, &v) && v.len == 42 && v.data[1] == 1 &&
          !vf(w, GZ_VLB_LOCKED_SINCE, &v));
    w = view_of(1, GZ_VIEW_ATTENTION, aid);
    CHECK(w && w->gone);
    /* Member 2 refuses at Open (unready reason 1): the host shows it. */
    wkey(2, 0, slot(2, &t)->key_index, &m1);
    l1 = h_link(hk.pub, m1.pub);
    w_msg(0, &l1, GZ_KIND_UNREADY, t.scope, rec, sizeof rec);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(w && vf(w, GZ_VHL_COUNTS, &v) && gz_get_u16(v.data + 6) == 1 && vf(w, GZ_VHL_SEATS, &v) && v.len == 2 * GZ_VHL_SEAT_LEN);
    CHECK(v.len == 2 * GZ_VHL_SEAT_LEN && v.data[GZ_VHL_SEAT_LEN + 33] == GZ_VSEAT_REFUSED &&
          (v.data[GZ_VHL_SEAT_LEN + 34] & GZ_VHL_F_REFUSED) && gz_get_u16(v.data + GZ_VHL_SEAT_LEN + 35) == 1 &&
          v.data[GZ_VHL_SEAT_LEN + 37] == GZ_STAGE_OPEN);
    snprintf(aid, sizeof aid, "att_%s", lid(0, &t) + 4);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_MEMBER_REFUSED);
    no_errors(2);
    w_free(2);
}

/* Request ids (7.4): saved in the batch of the action's first save, before
 * the result; a replay answers the saved status and does nothing; the same
 * id for another request is refused; a restart keeps them. */
static void test_api_requests(void)
{
    terms_t t;
    size_t nb;
    uint8_t l = 0;
    static const uint32_t with[] = {GZ_RECORD_SLOT_OPENED, GZ_RECORD_REQUEST_ID, GZ_RECORD_LOCAL_IDS};
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1000);
    h_arg_t a[3] = {{12, t.outer, t.on}, {14, t.current, t.cn}, {16, &l, 1}};
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "Jq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies", 1, a, 3) == 200);
    CHECK(h_records_of(&N[0], GZ_RECORD_REQUEST_ID) == 1 && batch_with(0, with, 3));
    nb = N[0].n_batches;
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "Jq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies", 1, a, 3) == 200 && N[0].n_batches == nb);
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "Jq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies", 2, a, 3) == 409 && N[0].n_batches == nb);
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "short", "/api/v1/host/lobbies", 1, a, 3) == 400 && N[0].n_batches == nb);
    CHECK(w_restart(0) == GZ_OK);
    nb = N[0].n_batches;
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "Jq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies", 1, a, 3) == 200 && N[0].n_batches == nb);
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "Jq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies", 3, a, 3) == 409);
    /* A refused call saves nothing, so it keeps no id: the same id acts later. */
    CHECK(w_req(0, GZ_CMD_LOBBY_CANCEL, "Kq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies/x/cancel", 1, a, 1) == 404 &&
          N[0].n_batches == nb);
    {
        h_arg_t c1[1] = {{12, t.scope, 32}};
        CHECK(w_req(0, GZ_CMD_LOBBY_CANCEL, "Kq4mT9cV2xE7nR0aW5zK", "/api/v1/host/lobbies/x/cancel", 1, c1, 1) == 200 &&
              N[0].n_batches > nb && h_records_of(&N[0], GZ_RECORD_REQUEST_ID) == 2);
    }
    no_errors(1);
    w_free(1);
}

/* Pause (11.3) and the signing setting (14.3). */
static void test_api_pause_and_signing(void)
{
    terms_t t, u, d;
    uint8_t on = 1, off = 0, sv[4], ms = GZ_MEMBER_SIGNING_AT_JOIN;
    gz_bytes_t v;
    wview_t *w;
    const char *did;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1100);
    make_terms(&u, 3, 3, 1200);
    make_terms(&d, 3, 3, 0);    /* its deadline is ten minutes away */
    CHECK(host_open(&t, 0) == 200 && host_open(&u, 0) == 200 && host_open(&d, 0) == 200);
    CHECK(member_join(1, &t) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &t) && slot(1, &t)->lobby.m.joined);
    /* The member pauses: saved first, then its lobby is left; joins refused. */
    {
        h_arg_t p1[1] = {{12, &on, 1}};
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "Pq4mT9cV2xE7nR0aW5zK", "/api/v1/pause", 1, p1, 1) == 200);
    }
    w_run(2000, 100);
    CHECK(slot(1, &t) == NULL && h_records_of(&N[1], GZ_RECORD_PAUSE) == 1 && h_records_of(&N[1], GZ_RECORD_REQUEST_ID) == 1);
    CHECK(member_join(1, &u) == 409 && slot(1, &u) == NULL);
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(vf(w, GZ_VST_PAUSE, &v) && v.data[0] == GZ_PAUSE_ON);
    /* It survives a restart. */
    CHECK(w_restart(1) == GZ_OK && member_join(1, &u) == 409);
    CHECK(vf(view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID), GZ_VST_PAUSE, &v) && v.data[0] == GZ_PAUSE_ON);
    {
        uint8_t pv[4];
        h_arg_t p0[1] = {{12, &off, 1}};
        /* A resume names the pause's version (review of PR 75, M1): without it, 409. */
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "Rq4mT9cV2xE7nR0aW5zJ", "/api/v1/pause", 1, p0, 1) == 409);
        gz_put_u32(pv, N[1].n->api.pause_version);
        h_arg_t p0v[2] = {{12, &off, 1}, {14, pv, 4}};
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "Rq4mT9cV2xE7nR0aW5zK", "/api/v1/pause", 1, p0v, 2) == 200);
    }
    CHECK(member_join(1, &u) == 200);
    /* A paused host runs no ready check, even with its target ready. */
    {
        h_arg_t p1[1] = {{12, &on, 1}};
        CHECK(w_req(0, GZ_CMD_API_PAUSE, "Sq4mT9cV2xE7nR0aW5zK", "/api/v1/pause", 1, p1, 1) == 200);
    }
    CHECK(member_join(2, &u) == 200 && member_join(3, &u) == 200);
    w_run(5000, 100);
    CHECK(host_ready(&u) == 3 && host_state(&u) == GZ_LOBBY_OPEN);
    CHECK(vf8(view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &u)), GZ_VHL_PAUSED) == 1);
    /* Its deadline comes while paused: cancelled, the host's choice (reason 2). */
    did = lid(0, &d);
    {
        char id[GZ_LOCAL_ID_MAX + 1];
        snprintf(id, sizeof id, "%s", did);
        w_run(610000, 5000);
        CHECK(host_state(&d) == -1);
        w = view_of(0, GZ_VIEW_HOST_LOBBY, id);
        CHECK(vf8(w, GZ_VHL_STAGE) == GZ_LOBBY_CANCELLED && vf(w, GZ_VHL_END_REASON, &v) && gz_get_u16(v.data) == 2);
    }
    {
        uint8_t pv[4];
        gz_put_u32(pv, N[0].n->api.pause_version);
        h_arg_t p0[2] = {{12, &off, 1}, {14, pv, 4}};
        CHECK(w_req(0, GZ_CMD_API_PAUSE, "Tq4mT9cV2xE7nR0aW5zK", "/api/v1/pause", 1, p0, 2) == 200);
    }
    w_run(3000, 100);
    CHECK(host_state(&u) >= GZ_LOBBY_READY_CHECK || host_state(&u) == -1);
    /* The signing setting: saved, pending until the next start. */
    gz_put_u32(sv, 0);
    {
        h_arg_t s1[2] = {{12, &ms, 1}, {14, sv, 4}};
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "Uq4mT9cV2xE7nR0aW5zK", "/api/v1/signing", 1, s1, 2) == 200);
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "Vq4mT9cV2xE7nR0aW5zK", "/api/v1/signing", 1, s1, 2) == 409);
    }
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(vf(w, GZ_VST_SIGNING, &v) && v.data[0] == GZ_MEMBER_SIGNING_AUTO && v.data[1] == GZ_MEMBER_SIGNING_AT_JOIN &&
          gz_get_u32(v.data + 2) == 1 && N[1].n->cfg.member_signing == GZ_MEMBER_SIGNING_AUTO);
    CHECK(w_restart(1) == GZ_OK && N[1].n->cfg.member_signing == GZ_MEMBER_SIGNING_AT_JOIN);
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(vf(w, GZ_VST_SIGNING, &v) && v.data[0] == GZ_MEMBER_SIGNING_AT_JOIN && v.data[1] == 0xff);
    no_errors(3);
    w_free(3);
}

/* A pair with an invalid child (the key port gives no key at one index):
 * the next pair is used, never the same index twice, for a host and a
 * member, at either key of the pair. */
static void test_key_skip(void)
{
    terms_t t, u;
    uint32_t h0, h1;
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1300);
    make_terms(&u, 3, 3, 1310);
    h0 = N[0].n->np.highest_index;
    BAD_INDEX[0] = h0 + 1;               /* the contribution key */
    CHECK(host_open(&t, 0) == 200 && slot(0, &t) && slot(0, &t)->key_index == h0 + 3);
    h1 = N[1].n->np.highest_index;
    BAD_INDEX[1] = h1 + 2;               /* the member's factory key */
    /* K1 stage 3: a member derives its factory key at its first ready, not at the join, so the join takes
     * the pair (its contribution key is good); at the first ready the factory key cannot be had: no ready,
     * no seat_key, nothing signed (a 2^-127 case; the person leaves and joins again on a new pair). */
    CHECK(member_join(1, &t) == 200 && slot(1, &t) && slot(1, &t)->key_index == h1 + 1);
    w_run(2000, 100);
    CHECK(slot(1, &t) && slot(1, &t)->lobby.m.joined && !slot(1, &t)->lobby.m.ready &&
          h_records_of(&N[1], GZ_REC_SEAT_KEY) == 0 && host_state(&t) == GZ_LOBBY_OPEN);
    BAD_INDEX[1] = 0;
    /* The skipped indexes are never used later. */
    BAD_INDEX[0] = 0;
    CHECK(host_open(&u, 0) == 200 && slot(0, &u)->key_index > slot(0, &t)->key_index + 1);
    no_errors(1);
    w_free(1);
}

/* A restore draws its new epoch until the key port says the wallet can
 * derive it, before key_epoch is saved (review R2-8): here the first draw
 * is refused. */
static uint32_t EPOCH_SEEN[4];
static int EPOCH_CALLS;
static int w_epoch_ok(void *ctx, uint32_t epoch)
{
    (void)ctx;
    if (EPOCH_CALLS < 4) EPOCH_SEEN[EPOCH_CALLS] = epoch;
    return EPOCH_CALLS++ > 0;
}

static void test_epoch_ok(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    N[0].cfg.keys.epoch_ok = w_epoch_ok;
    h_new_node(&N[0]);
    N[0].restored = 1;
    EPOCH_CALLS = 0;
    CHECK(w_start(0) == GZ_OK && h_records_of(&N[0], GZ_RECORD_KEY_EPOCH) == 1);
    CHECK(EPOCH_CALLS == 2 && N[0].n->np.epoch == EPOCH_SEEN[1] && N[0].n->np.epoch != EPOCH_SEEN[0]);
    no_errors(0);
    w_free(0);
}

/* A record of the API's area that this program does not know: even, a newer
 * program's, stops the start; odd is skipped (journal.md 9.1). */
static void test_api_unknown_record(void)
{
    for (int k = 0; k < 2; k++) {
        h_t *x = &N[SCRATCH];
        w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        static const uint8_t tlv[3] = {0x02, 0x01, 'x'}; /* a TLV stream: type 2, one byte (L6: no raw control bytes in a literal) */
        h_add_batch(x, 1, 1, k ? 0x000d0041u : 0x000d0040u, tlv, sizeof tlv);
        x->incarnation = 1;
        h_new_node(x);
        CHECK(w_start(SCRATCH) == (k ? GZ_OK : GZ_ERR_CORRUPT));
        ALIVE[SCRATCH] = 0;
        NT[SCRATCH] = 0;
        h_free(x);
        memset(x, 0, sizeof *x);
    }
}

/* Review B of PR 52, M1 and L4: the member's ack-time check judges the round's own leaf depth, also after
 * a start, which restores nothing a builder left in the slot; and with no tip it says not yet, never no.
 * Member 1 restarts on its storage; the hook is then asked about a round in its lobby, at the last tip its
 * true depth acks at, one block later (which depth 0 would still ack), and with no tip. */
static void test_may_ack_depth(void)
{
    terms_t t;
    gz_tree_params_t prm;
    gz_tree_conditions_t cond;
    static gz_sign_round_t r;
    uint32_t tip = 0, good = 0, bad = 0;
    uint8_t me = 0, depth = GZ_SIGN_DEPTH_UNKNOWN;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && N[1].n->sign_on && s->lobby.m.have_terms);
    if (!s || gz_tree_params(&s->lobby.m.terms, 3, &prm) != GZ_TREE_P_OK) { CHECK(0); w_free(3); return; }
    for (uint8_t j = 1; j <= 3; j++) if (!me || prm.depth[j - 1] > prm.depth[me - 1]) me = j;
    CHECK(prm.depth[me - 1] >= 1);
    memset(&r, 0, sizeof r);
    memcpy(r.def.outer_digest, t.scope, 32);
    r.def.n_participants = 4;
    r.me = me;
    r.def.end_height = 100000;
    memset(&cond, 0, sizeof cond);
    cond.exit = gz_exit_signet();
    cond.funding_deadline_blocks = 36;
    cond.end_window = 6;
    for (uint32_t x = 1; x < r.def.end_height; x++) {
        if (!gz_tree_may_ack(r.def.end_height, prm.depth[me - 1], x, &cond)) { bad = x; break; }
        good = x;
    }
    CHECK(good && bad == good + 1 && gz_tree_may_ack(r.def.end_height, 0, bad, &cond));
    N[1].n->tip = good;
    CHECK(gz_sg_may_ack(N[1].n, &r, &tip, &depth) == 1 && tip == good);
    CHECK(depth == prm.depth[me - 1]);                              /* the depth judged with, saved with the ack */
    {   /* re-reviews of #137, round 4, ruling 2: the ack is never refused for room (round 3's gate is gone): with
         * the funding engine's table full the ack is made, and room is made at the ack (fundslot.c). The place is
         * checked at the proposal instead (gz_sg_may_take): free, or an Abandoned factory of another lobby none of
         * whose creations is in progress, beyond the rounds of other lobbies in flight; else refused (reason 129)
         * and the person told (watch_budget_full, `all`) */
        static gz_fund_factory_t keep[GZ_FUND_MAX_FACTORIES];
        gz_fund_t *fu = N[1].n->fund;
        gz_node_t *c = N[1].n;
        int si = gz_route_slot_by_scope(c, t.scope);
        CHECK(c->fund_on && fu && si >= 0);
        if (fu && si >= 0) {
            gz_sign_round_t *o = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
            static gz_sign_round_t keep_o;
            gz_action_list_t al;
            size_t m0 = N[1].n_log;
            memcpy(keep, fu->fac, sizeof keep);
            keep_o = *o;
            for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
                memset(&fu->fac[k], 0, sizeof fu->fac[k]);
                fu->fac[k].used = 1; fu->fac[k].state = GZ_FUND_ST_ACKED; fu->fac[k].seq = 10 + k;
                memset(fu->fac[k].scope, 0x90 + (int)k, 32); memset(fu->fac[k].funding.txid, (int)(0xa0 + k), 32);
            }
            depth = GZ_SIGN_DEPTH_UNKNOWN;
            CHECK(gz_sg_may_ack(c, &r, &tip, &depth) == 1 && depth == prm.depth[me - 1]);   /* never refused for room */
            c->sg_out = NULL;
            CHECK(gz_sg_may_take(c, &r) == 0 && c->slots[si].budget_full);                  /* no place: refused */
            fu->fac[5].state = GZ_FUND_ST_ABANDONED;                                          /* one to drop */
            CHECK(gz_sg_may_take(c, &r) == 1 && !c->slots[si].budget_full);
            memset(o, 0, sizeof *o);                                                          /* another lobby's round in flight */
            o->state = GZ_SIGN_ROUND_ACTIVE; o->def.purpose = 1; memset(o->def.outer_digest, 0x44, 32);
            CHECK(gz_sg_may_take(c, &r) == 0 && c->slots[si].budget_full);                  /* its place is taken */
            memcpy(o->def.outer_digest, t.scope, 32);                                         /* this lobby's, superseded */
            CHECK(gz_sg_may_take(c, &r) == 1);
            o->ever_partial = 1;                                                              /* ... its partials out: it counts */
            CHECK(gz_sg_may_take(c, &r) == 0);
            /* re-reviews of #137, round 5, ruling 2: a round of another lobby Unfinished (a bad result, the step timeout)
             * can come back with a valid late result and be acked: its place stays held, also once it is back (Active);
             * once it has ended (Abandoned) the place is free again */
            memset(o, 0, sizeof *o);
            o->state = GZ_SIGN_ROUND_UNFINISHED; o->def.purpose = 1; o->ever_partial = 1; memset(o->def.outer_digest, 0x44, 32);
            CHECK(gz_sg_may_take(c, &r) == 0 && c->slots[si].budget_full);                  /* its place held */
            o->state = GZ_SIGN_ROUND_ACTIVE;                                                  /* it came back */
            CHECK(gz_sg_may_take(c, &r) == 0);
            o->state = GZ_SIGN_ROUND_ABANDONED;
            CHECK(gz_sg_may_take(c, &r) == 1 && !c->slots[si].budget_full);
            /* ruling 1: the Abandoned factory of a lobby with a creation in progress in the signing engine (here acked,
             * Complete, its partial signatures out) is no place: that lobby is never dropped */
            memset(o->def.outer_digest, 0x95, 32);                                            /* fac[5]'s lobby */
            o->state = GZ_SIGN_ROUND_COMPLETE;
            CHECK(gz_sg_may_take(c, &r) == 0);
            o->ever_partial = 0;
            CHECK(gz_sg_may_take(c, &r) == 1);
            *o = keep_o;
            memcpy(fu->fac[5].scope, t.scope, 32);                                            /* this lobby's own: never dropped for it */
            CHECK(gz_sg_may_take(c, &r) == 0 && c->slots[si].budget_full);
            /* the person is told: the slot's item, watch_budget_full with `all` and the host key */
            gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
            CHECK(gz_view_slot(c, si, 1, &al) == GZ_OK);
            {
                int seen = 0;
                for (size_t k = 0; k < al.count; k++) {
                    gz_bytes_t b, v;
                    if (al.slots[k].kind != GZ_ACTION_NOTIFY || al.slots[k].u.notify.code != GZ_NOTIFY_VIEW(GZ_VIEW_ATTENTION)) continue;
                    b = al.slots[k].u.notify.bytes;
                    if (gz_rec_find(b, GZ_VAT_CODE, &v) == 1 && v.len == 1 && v.data[0] == GZ_ATT_WATCH_BUDGET_FULL &&
                        gz_rec_find(b, GZ_VAT_WHICH, &v) == 1 && v.len == 1 && v.data[0] == GZ_WHICH_ALL &&
                        gz_rec_find(b, GZ_VAT_HOST_KEY, &v) == 1 && v.len == 33 && !memcmp(v.data, c->slots[si].host_key.key, 33) &&
                        gz_rec_find(b, GZ_VAT_LOBBY, &v) == 1)
                        seen = 1;
                }
                CHECK(seen);
            }
            (void)m0;
            /* "no attempt after an abandonment": an attempt of this lobby Abandoned; the item says why, and the
             * lobby's ready checks are answered unready (its budget question says blocked) */
            CHECK(!c->slots[si].lobby.m.budget.blocked(c->slots[si].lobby.m.budget.ctx, t.scope));
            memset(o, 0, sizeof *o);
            o->state = GZ_SIGN_ROUND_ABANDONED; memcpy(o->def.outer_digest, t.scope, 32); memset(o->id, 0x3a, 32);
            CHECK(c->slots[si].lobby.m.budget.blocked(c->slots[si].lobby.m.budget.ctx, t.scope) == 1);
            gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
            CHECK(gz_view_slot(c, si, 1, &al) == GZ_OK);
            {
                int seen = 0;
                for (size_t k = 0; k < al.count; k++) {
                    gz_bytes_t b, v;
                    if (al.slots[k].kind != GZ_ACTION_NOTIFY || al.slots[k].u.notify.code != GZ_NOTIFY_VIEW(GZ_VIEW_ATTENTION)) continue;
                    b = al.slots[k].u.notify.bytes;
                    if (gz_rec_find(b, GZ_VAT_CODE, &v) == 1 && v.len == 1 && v.data[0] == GZ_ATT_WATCH_BUDGET_FULL &&
                        gz_rec_find(b, GZ_VAT_WHICH, &v) == 1 && v.len == 1 && v.data[0] == GZ_WHICH_ABANDONED)
                        seen = 1;
                }
                CHECK(seen);
            }
            *o = keep_o;
            memcpy(fu->fac, keep, sizeof keep);
            CHECK(gz_sg_may_take(c, &r) == 1 && !c->slots[si].budget_full);                 /* a place again: the item goes */
        }
    }
    N[1].n->tip = bad;
    CHECK(gz_sg_may_ack(N[1].n, &r, &tip, &depth) == 0);
    N[1].n->tip = 0;
    CHECK(gz_sg_may_ack(N[1].n, &r, &tip, &depth) == -1);
    r.def.outer_digest[0] ^= 1;                                     /* no lobby for it: no */
    N[1].n->tip = good;
    CHECK(gz_sg_may_ack(N[1].n, &r, &tip, &depth) == 0);
    no_errors(3);
    w_free(3);
}

/* RULE-NODE:ROUTE_HELD (H12, 2.4): a round message for a scope the signing engine still holds (a round
 * in a slot, or one kept compactly) goes to the engine, also where the lobby does not take it: no slot
 * for the scope (a lobby ended), or a member's slot that does not take rounds. One it does not hold is
 * dropped there. The engine's own memory is set by hand, then cleared. */
static void test_route_held(void)
{
    terms_t t;
    uint8_t other[32];
    gz_bytes_t none = {NULL, 0};
    lt_key_t hk;
    gz_link_t l;
    rt_t r;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c = N[1].n;
    slot_t *s = slot(1, &t);
    CHECK(s && c->sign_on && c->sign);
    if (!s || !c->sign) { w_free(3); return; }
    whost(&hk);
    l = h_link(hk.pub, hk.pub);
    memset(other, 0x5c, 32);
    /* no slot for the scope */
    CHECK(gz_route_slot_by_scope(c, other) < 0);
    r = gz_route_message(c, -1, &l, GZ_MSG_KIND_ROUND_FIRST, other, none);
    CHECK(r.kind == RT_DROP && r.drop == DROP_NO_SLOT);
    c->sign->kept[0].used = 1;
    memcpy(c->sign->kept[0].scope, other, 32);
    r = gz_route_message(c, -1, &l, GZ_MSG_KIND_ROUND_FIRST, other, none);
    CHECK(r.kind == RT_SIGNING);
    memset(&c->sign->kept[0], 0, sizeof c->sign->kept[0]);
    c->sign->rounds[0].state = GZ_SIGN_ROUND_DEAD;
    memcpy(c->sign->rounds[0].def.outer_digest, other, 32);
    r = gz_route_message(c, -1, &l, GZ_MSG_KIND_ROUND_FIRST, other, none);
    CHECK(r.kind == RT_SIGNING);
    memset(&c->sign->rounds[0], 0, sizeof c->sign->rounds[0]);
    /* the member's slot, not taking rounds */
    int was = s->round_ok;
    s->round_ok = 0;
    r = gz_route_message(c, -1, &l, GZ_MSG_KIND_ROUND_FIRST, t.scope, none);
    CHECK(r.kind == RT_DROP && r.drop == DROP_NO_SLOT);
    c->sign->kept[0].used = 1;
    memcpy(c->sign->kept[0].scope, t.scope, 32);
    r = gz_route_message(c, -1, &l, GZ_MSG_KIND_ROUND_FIRST, t.scope, none);
    CHECK(r.kind == RT_SIGNING);
    memset(&c->sign->kept[0], 0, sizeof c->sign->kept[0]);
    s->round_ok = was;
    no_errors(3);
    w_free(3);
}

/* Slice 2b piece 2 (SIGNING-64.md 7.2): the engine takes 65 participants, the node's rounds at most
 * GZ_NODE_MAX_PARTICIPANTS (32) until its seats, watches and budgets are raised (7.7). The node's builder, the
 * one every proposal of the node's lobbies goes through, refuses a proposal of more with reason 9, before
 * anything else (nothing of the lobby is read); one of 32 goes on to the lobby's checks (here: a check the
 * lobby never accepted, so ignored). */
static void test_node_participants_ceiling(void)
{
    terms_t t;
    static gz_rmsg_propose_t pm;
    static gz_sign_def_t def;
    static gz_tree_participant_t parts[GZ_SIGN_MAX_PARTICIPANTS];
    uint8_t check[32];
    gz_sign_build_in_t bin;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c = N[1].n;
    CHECK(slot(1, &t) && c->sign_on && c->sign && c->sign->cfg.build);
    if (!c->sign || !c->sign->cfg.build) { w_free(3); return; }
    CHECK(GZ_NODE_MAX_PARTICIPANTS == 32 && GZ_SIGN_MAX_PARTICIPANTS == 65);
    memset(check, 0x3c, 32);
    memset(&pm, 0, sizeof pm);
    pm.p.purpose = GZ_SIGN_PURPOSE_CREATION;
    pm.p.participants = parts;
    pm.check_id = check; pm.has_attempt = 1; pm.attempt = 1;
    memset(&bin, 0, sizeof bin);
    bin.msg = &pm; bin.scope = t.scope;
    const uint32_t sizes[] = {33, 64, 65, 32, 2};
    const uint16_t want[] = {9, 9, 9, GZ_SIGN_BUILD_IGNORE, GZ_SIGN_BUILD_IGNORE};
    for (size_t k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
        uint32_t refused0 = (uint32_t)c->sg_refused;
        pm.p.n_participants = sizes[k];
        memset(&def, 0, sizeof def);
        uint16_t got = c->sign->cfg.build(c->sign->cfg.build_ctx, &bin, &def);
        if (got != want[k]) printf("  node builder, %u participants: %u, want %u\n", (unsigned)sizes[k], (unsigned)got, (unsigned)want[k]);
        CHECK(got == want[k] && def.n_items == 0);
        CHECK((uint32_t)c->sg_refused == refused0);                  /* refused before the lobby's checks: no rule named */
    }
    no_errors(3);
    w_free(3);
}

/* ---- review A of PR 55 ------------------------------------------------------------ */

/* A field of node n's last command result, as text. */
static int res_text(int n, uint64_t type, char *out, size_t cap)
{
    gz_bytes_t b = {RES[n], RES_LEN[n]}, v;
    out[0] = 0;
    if (gz_rec_find(b, type, &v) != 1 || v.len >= cap) return 0;
    memcpy(out, v.data, v.len);
    out[v.len] = 0;
    return 1;
}

/* A pause or resume as the interface sends it: with the version it read. */
static int w_pause(int n, int on, const char *rid)
{
    uint8_t v = (uint8_t)on, pv[4];
    gz_put_u32(pv, N[n].n->api.pause_version);
    h_arg_t a[2] = {{12, &v, 1}, {14, pv, 4}};
    return w_req(n, GZ_CMD_API_PAUSE, rid, "/api/v1/pause", 1, a, 2);
}

/* The member's running stand-in round in lobby t, or NULL. */
static ss_round_t *ss_of(int n, const terms_t *t)
{
    for (int k = 0; k < SS_MAX; k++) {
        ss_round_t *r = &N[n].n->ss.r[k];
        if (r->used && !r->ended && !memcmp(r->scope, t->scope, 32)) return r;
    }
    return NULL;
}

/* A host and `members` AUTO members in lobby t (target 3); member 1's
 * stand-in reports `m1` after `delay` ms; the host's never reports, so that
 * no Funding of the host's reaches member 1 before its own outcome. */
static void pause_world(terms_t *t, int members, uint32_t plus, uint32_t m1, uint32_t delay)
{
    w_world(members, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    N[0].n->cfg.test_sign_outcome = GZ_TEST_SIGN_UNFINISHED;
    N[1].n->cfg.test_sign_outcome = m1;
    N[1].n->cfg.test_sign_delay_ms = delay;
    make_terms(t, 3, 3, plus);
    CHECK(host_open(t, 0) == 200);
    for (int n = 1; n <= members; n++) CHECK(member_join(n, t) == 200);
}

/* Until member 1's lobby t has a round in the stand-in (it was chosen and
 * the round was handed over), one turn at a time: T1's ready window is 30 s. */
static int until_round(const terms_t *t)
{
    for (int k = 0; k < 2400 && !ss_of(1, t); k++) {
        NOW += 25;
        w_turn();
    }
    return ss_of(1, t) != NULL;
}

/* Each row of local-api.md 11.3's table (H1, H2). */
static void test_pause_rows(void)
{
    terms_t t, u;
    char p[2048], id[GZ_LOCAL_ID_MAX + 1];
    size_t mark;
    gz_bytes_t v;
    wview_t *w;
    /* Ready, lobby Open (two of three seats): left, reason 2; 200. */
    pause_world(&t, 2, 1400, GZ_TEST_SIGN_FUNDING, 50);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && host_state(&t) == GZ_LOBBY_OPEN);
    snprintf(id, sizeof id, "%s", lid(1, &t));
    mark = NSENT;
    CHECK(w_pause(1, 1, "PauseOpenReady0001") == 200 && slot(1, &t) == NULL && sent_count(1, mark, GZ_KIND_LEAVE) == 1);
    snprintf(p, sizeof p, "{\"left_lobbies\":[\"%s\"],\"aborted_lobbies\":[],\"held_lobbies\":[]}", id);
    {
        char q[2048];
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    }
    CHECK(N[1].n->api.pause == GZ_PAUSE_ON && N[1].n->api.n_held == 0);
    /* While on, a ready is refused as a join is (rv-paused-ready-allowed). */
    {
        terms_t r2;
        make_terms(&r2, 3, 3, 1401);
        CHECK(host_open(&r2, 0) == 200);
        CHECK(member_join(2, &r2) == 200 && scope_cmd(1, GZ_CMD_LOBBY_READY, &r2, 0) == 409);
    }
    no_errors(2);
    w_free(2);

    /* In a ready check, answered, no start yet (RV2): it leaves, 200, held
     * for nothing; the host never starts a round with it. */
    pause_world(&t, 3, 1410, GZ_TEST_SIGN_FUNDING, 50);
    for (int k = 0; k < 400; k++) {
        slot_t *s = slot(1, &t);
        if (s && s->lobby.m.has_answered && !s->lobby.m.start_len) break;
        NOW += 25;
        w_turn();
    }
    CHECK(slot(1, &t) && slot(1, &t)->lobby.m.has_answered && !slot(1, &t)->lobby.m.start_len && slot(1, &t)->round_ok);
    mark = N[1].n_log;
    CHECK(w_pause(1, 1, "PauseAnswered00001") == 200 && slot(1, &t) == NULL && N[1].n->api.pause == GZ_PAUSE_ON);
    w_run(5000, 100);
    CHECK(said(1, mark, "sign-begin") == 0 && slot(1, &t) == NULL && host_state(&t) != GZ_LOBBY_SIGNING);
    no_errors(3);
    w_free(3);

    /* Chosen, the round begun, no partial signature: round_abort, then the
     * leave; 200, the lobby in aborted_lobbies. */
    pause_world(&t, 3, 1420, GZ_TEST_SIGN_FUNDING, 100000);
    CHECK(until_round(&t));
    snprintf(id, sizeof id, "%s", lid(1, &t));
    mark = N[1].n_log;
    {
        size_t ms = NSENT;
        CHECK(w_pause(1, 1, "PauseRoundBegun001") == 200 && slot(1, &t) == NULL && ss_of(1, &t) == NULL);
        CHECK(said(1, mark, "sign-abort") == 1 && sent_count(1, ms, GZ_KIND_LEAVE) == 1);
    }
    snprintf(p, sizeof p, "{\"left_lobbies\":[],\"aborted_lobbies\":[\"%s\"],\"held_lobbies\":[]}", id);
    {
        char q[2048];
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    }
    no_errors(3);
    w_free(3);

    /* Partial signatures out: held (202, held_for_signing, the lobby named),
     * until its round ends; then the pause is on, saved again. */
    pause_world(&t, 3, 1430, GZ_TEST_SIGN_FUNDING | GZ_TEST_SIGN_PARTIALS, 3000);
    CHECK(until_round(&t));
    snprintf(id, sizeof id, "%s", lid(1, &t));
    CHECK(w_pause(1, 1, "PauseHeldRound0001") == 202 && slot(1, &t) != NULL && ss_of(1, &t) != NULL);
    CHECK(N[1].n->api.pause == GZ_PAUSE_HELD && N[1].n->api.n_held == 1 && h_records_of(&N[1], GZ_RECORD_PAUSE) == 1);
    snprintf(p, sizeof p, "{\"left_lobbies\":[],\"aborted_lobbies\":[],\"held_lobbies\":[\"%s\"]}", id);
    {
        char q[2048];
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    }
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(vf(w, GZ_VST_PAUSE, &v) && v.data[0] == GZ_PAUSE_HELD && vf(w, GZ_VST_PAUSE_LOBBIES, &v) &&
          v.len == strlen(id) && !memcmp(v.data, id, v.len));
    CHECK(vf8(view_of(1, GZ_VIEW_LOBBY, id), GZ_VLB_PAUSED) == 1);
    /* Its replay gives the first answer's status, 202, flagged (7.4). */
    {
        char q[64];
        size_t nb = N[1].n_batches;
        CHECK(w_pause(1, 1, "PauseHeldRound0001") == 202 && N[1].n_batches == nb);
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    }
    make_terms(&u, 3, 3, 1431);
    CHECK(host_open(&u, 0) == 200 && member_join(1, &u) == 409);
    w_run(5000, 100);
    CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING && slot(1, &t) != NULL);
    CHECK(N[1].n->api.pause == GZ_PAUSE_ON && N[1].n->api.n_held == 0 && h_records_of(&N[1], GZ_RECORD_PAUSE) == 2);
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(vf(w, GZ_VST_PAUSE, &v) && v.data[0] == GZ_PAUSE_ON && !vf(w, GZ_VST_PAUSE_LOBBIES, &v));
    CHECK(vf8(view_of(1, GZ_VIEW_LOBBY, id), GZ_VLB_PAUSED) == -1);
    /* A restart keeps it on, from the same moment (rv-pause-since-zero). */
    {
        uint64_t since = N[1].n->api.pause_since;
        CHECK(since != 0 && w_restart(1) == GZ_OK);
        w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
        CHECK(vf(w, GZ_VST_PAUSE, &v) && v.len == 13 && v.data[0] == GZ_PAUSE_ON && gz_get_u64(v.data + 1) == since &&
              gz_get_u32(v.data + 9) == N[1].n->api.pause_version && N[1].n->api.pause_version == 1);
        CHECK(slot(1, &t) != NULL && member_round(1, &t) == GZ_LOBBY_FUNDING); /* Awaiting funding: unchanged */
    }
    no_errors(3);
    w_free(3);

    /* Held, and its round ends in a Retry: the lobby is back before Signing,
     * and the pause, now in effect, leaves it. */
    pause_world(&t, 3, 1440, GZ_TEST_SIGN_RETRY | GZ_TEST_SIGN_PARTIALS, 3000);
    CHECK(until_round(&t));
    CHECK(w_pause(1, 1, "PauseHeldRetry0001") == 202);
    w_run(5000, 100);
    CHECK(slot(1, &t) == NULL && N[1].n->api.pause == GZ_PAUSE_ON && N[1].n->api.n_held == 0);
    no_errors(3);
    w_free(3);

    /* Awaiting funding: unchanged, 200, listed nowhere. */
    pause_world(&t, 3, 1450, GZ_TEST_SIGN_FUNDING, 50);
    w_run(40000, 250);
    CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);
    CHECK(w_pause(1, 1, "PauseFunding000001") == 200 && slot(1, &t) != NULL && N[1].n->api.pause == GZ_PAUSE_ON);
    {
        char q[2048];
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
              !strcmp(q, "{\"left_lobbies\":[],\"aborted_lobbies\":[],\"held_lobbies\":[]}"));
    }
    no_errors(3);
    w_free(3);

    /* A join in flight (RV1): the member has sent nothing the host answered
     * yet; it leaves all the same and never joins. */
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1460);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && slot(1, &t) && !slot(1, &t)->lobby.m.joined);
    mark = N[1].n_log;
    CHECK(w_pause(1, 1, "PauseJoining000001") == 200 && slot(1, &t) == NULL);
    w_run(3000, 100);
    CHECK(slot(1, &t) == NULL && said(1, mark, "joined=1") == 0 && host_ready(&t) == 0);
    no_errors(1);
    w_free(1);

    /* A restart whose journal holds `pause on` and a joined, ready lobby with
     * no leave (RV1's second half): the start leaves it, after its CONNECT. */
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1470);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 1);
    {
        uint8_t rec[24];
        size_t at = 0;
        uint8_t on = GZ_PAUSE_ON, since[8], ver[4];
        gz_put_u64(since, NOW);
        gz_put_u32(ver, 1);
        gz_rec_put(rec, sizeof rec, &at, 2, &on, 1);
        gz_rec_put(rec, sizeof rec, &at, 4, since, 8);
        gz_rec_put(rec, sizeof rec, &at, 8, ver, 4);
        h_add_batch(&N[1], N[1].incarnation, ++N[1].seq, GZ_RECORD_PAUSE, rec, at);
    }
    mark = NSENT;
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    CHECK(slot(1, &t) == NULL);
    /* The leave, reason 2, sent to the host once the link was up (a lobby
     * sends only on a live link). The DISCONNECT that follows it in the same
     * list is ordered after it (action.h); this harness drops what is queued
     * on a link it takes down, so the host's side is not checked here. */
    {
        lt_key_t hk;
        gz_lobby_msg_t g;
        whost(&hk);
        CHECK(sent_count(1, mark, GZ_KIND_LEAVE) == 1 && last_sent(1, mark, GZ_KIND_LEAVE, hk.pub, &g) &&
              g.has_reason && g.reason == 2);
    }
    CHECK(N[1].n->api.pause == GZ_PAUSE_ON && member_join(1, &t) == 409);
    no_errors(1);
    w_free(1);
}

/* Request ids are kept by 7.4 without ever blocking the wallet (review A of
 * PR 55, M1 and N1):
 * - the reviewer's RV4, 600 API requests in a row: none is refused, and
 *   the ring keeps the newest of the ids with no object;
 * - a lobby whose share is full refuses only its own next call; a leave, which
 *   protects the member's funds, still goes, and other lobbies are untouched;
 * - a live lobby's id is never dropped, and stays a replay;
 * - the 30 days run on a clock that a wall clock set back cannot stretch. */
static void test_api_request_keep(void)
{
    terms_t t, u, v;
    char rid[40], q[64];
    size_t nb;
    uint8_t l = 0;
    lt_key_t hk;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1500);
    make_terms(&u, 3, 3, 1501);
    make_terms(&v, 3, 3, 1502);
    h_arg_t a[3] = {{12, t.outer, t.on}, {14, t.current, t.cn}, {16, &l, 1}};
    char oid[GZ_LOCAL_ID_MAX + 1];
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "OpenKeptLobby00001", "/api/v1/host/lobbies", 1, a, 3) == 200);
    CHECK(host_open(&u, 0) == 200);
    snprintf(oid, sizeof oid, "%s", lid(0, &t));
    /* RV4: 600 requests with a digest, none refused. */
    for (int k = 0; k < 600; k++) {
        snprintf(rid, sizeof rid, "KeepFill%010d", k);
        CHECK(w_pause(0, (k & 1) == 0, rid) == 200);
    }
    CHECK(N[0].n->api.pause == GZ_PAUSE_OFF);
    nb = N[0].n_batches;
    CHECK(w_pause(0, 0, "KeepFill0000000599") == 200 && N[0].n_batches == nb);   /* the newest: a replay */
    CHECK(res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    CHECK(gz_api_req_kept(N[0].n, "KeepFill0000000000") == 0);                   /* the ring's oldest went */
    CHECK(gz_api_req_kept(N[0].n, "KeepFill0000000590") == 1 && gz_api_req_kept(N[0].n, "KeepFill0000000568") == 1 &&
          gz_api_req_kept(N[0].n, "KeepFill0000000567") == 0); /* the newest GZ_API_RING (32) of them, no more */
    /* The open of the live lobby is still kept, and a replay. */
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "OpenKeptLobby00001", "/api/v1/host/lobbies", 1, a, 3) == 200 && N[0].n_batches == nb);
    CHECK(res_text(0, GZ_RESULT_REC_OBJECT, q, sizeof q) && !strcmp(q, oid));
    /* The member's share of lobby t: its join and 63 calls that save. */
    {
        h_arg_t j[3] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}};
        h_arg_t s1[1] = {{12, t.scope, 32}};
        CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "JoinShareLobby0001", "/api/v1/lobbies/join", 1, j, 3) == 200);
        w_run(2000, 100);
        CHECK(member_ready(1, &t) == 1);
        for (int k = 0; k < GZ_API_LOBBY_SHARE - 1; k++) {
            snprintf(rid, sizeof rid, "ShareToggle%07d", k);
            CHECK(w_req(1, (k & 1) == 0 ? GZ_CMD_LOBBY_UNREADY : GZ_CMD_LOBBY_READY, rid, "/api/v1/lobbies/x/ready", 1,
                        s1, 1) == 200);
        }
        CHECK(member_ready(1, &t) == 0);
        nb = N[1].n_batches;
        CHECK(w_req(1, GZ_CMD_LOBBY_READY, "ShareOneTooMany001", "/api/v1/lobbies/x/ready", 1, s1, 1) == 503 &&
              N[1].n_batches == nb && member_ready(1, &t) == 0);
        CHECK(res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "node_busy"));
        /* Another lobby's join is not touched; nor is a pause. */
        h_arg_t j2[3] = {{12, u.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}};
        CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "JoinOtherLobby0001", "/api/v1/lobbies/join", 1, j2, 3) == 200 && slot(1, &u));
        CHECK(w_pause(1, 0, "PauseOffWhileFull1") == 200);
        /* The leave protects the member: it has the reserve. */
        CHECK(w_req(1, GZ_CMD_LOBBY_LEAVE, "LeaveWhileFull0001", "/api/v1/lobbies/x/leave", 1, s1, 1) == 200 &&
              slot(1, &t) == NULL);
    }
    /* A wall clock set back a year does not stretch the 30 days: they run on. */
    {
        h_arg_t o[3] = {{12, v.outer, v.on}, {14, v.current, v.cn}, {16, &l, 1}};
        CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "OpenClockBack00001", "/api/v1/host/lobbies", 1, o, 3) == 200);
        CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &v, 0) == 200 && slot(0, &v) == NULL);
        CHECK(gz_api_req_kept(N[0].n, "OpenClockBack00001") == 1);
        NOW -= 365ull * 24 * 3600 * 1000;
        N[0].clock = NOW;
        CHECK(gz_api_req_kept(N[0].n, "OpenClockBack00001") == 1);
        NOW += 29ull * 24 * 3600 * 1000;
        N[0].clock = NOW;
        CHECK(gz_api_req_kept(N[0].n, "OpenClockBack00001") == 1);
        NOW += 2ull * 24 * 3600 * 1000;
        N[0].clock = NOW;
        CHECK(gz_api_req_kept(N[0].n, "OpenClockBack00001") == 2);
        NOW += 365ull * 24 * 3600 * 1000;
    }
    /* 31 days on, the live lobby's open is still kept, and a replay (M2). */
    NOW += 31ull * 24 * 3600 * 1000;
    N[0].clock = NOW;
    CHECK(slot(0, &t) != NULL && gz_api_req_kept(N[0].n, "OpenKeptLobby00001") == 1);
    nb = N[0].n_batches;
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "OpenKeptLobby00001", "/api/v1/host/lobbies", 1, a, 3) == 200 && N[0].n_batches == nb);
    CHECK(res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    no_errors(1);
    w_free(1);
}

/* A request_id record as an earlier run saved it: `object` may be "". */
static void add_req_record(int n, const char *rid, const char *object, uint64_t created)
{
    uint8_t r[200], st[2], cr[8], d[32];
    size_t at = 0;
    memset(d, 9, 32);
    gz_put_u16(st, 200);
    gz_put_u64(cr, created);
    gz_rec_put(r, sizeof r, &at, 2, (const uint8_t *)rid, strlen(rid));
    gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)"POST", 4);
    gz_rec_put(r, sizeof r, &at, 6, (const uint8_t *)"/api/v1/x", 9);
    gz_rec_put(r, sizeof r, &at, 8, d, 32);
    gz_rec_put(r, sizeof r, &at, 10, st, 2);
    if (object[0]) gz_rec_put(r, sizeof r, &at, 12, (const uint8_t *)object, strlen(object));
    gz_rec_put(r, sizeof r, &at, 14, cr, 8);
    h_add_batch(&N[n], N[n].incarnation, ++N[n].seq, GZ_RECORD_REQUEST_ID, r, at);
}

/* The review of PR 75: M1, a stale resume never turns a later pause off, and
 * M2, the guarantees N1 rests on, each tested. */
static void test_api_request_keep_more(void)
{
    terms_t t;
    char rid[40], q[64];
    size_t nb;
    lt_key_t hk;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    /* M1: pause (A), resume (B), 40 more no-object calls, pause again (C);
     * then B, pushed out of the ring, arrives again: 409, the pause stays on. */
    {
        uint8_t off = 0, pvb[4];
        CHECK(w_pause(1, 1, "StalePauseA0000001") == 200);
        gz_put_u32(pvb, N[1].n->api.pause_version);
        h_arg_t b[2] = {{12, &off, 1}, {14, pvb, 4}};
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "StaleResumeB000001", "/api/v1/pause", 1, b, 2) == 200);
        for (int k = 0; k < 40; k++) {
            snprintf(rid, sizeof rid, "StaleToggle%07d", k);
            CHECK(w_pause(1, (k & 1) == 0, rid) == 200);
        }
        CHECK(w_pause(1, 1, "StalePauseC0000001") == 200 && N[1].n->api.pause == GZ_PAUSE_ON);
        CHECK(gz_api_req_kept(N[1].n, "StaleResumeB000001") == 0);
        nb = N[1].n_batches;
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "StaleResumeB000001", "/api/v1/pause", 1, b, 2) == 409 &&
              N[1].n->api.pause == GZ_PAUSE_ON && N[1].n_batches == nb);
        CHECK(res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "changed_elsewhere"));
        CHECK(w_pause(1, 0, "ResumeAgain0000001") == 200 && N[1].n->api.pause == GZ_PAUSE_OFF);
        /* A stale pause on is not refused: it only tightens. */
        uint8_t on = 1, pv0[4];
        gz_put_u32(pv0, 0);
        h_arg_t s[2] = {{12, &on, 1}, {14, pv0, 4}};
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "StalePauseOn000001", "/api/v1/pause", 1, s, 2) == 200 &&
              N[1].n->api.pause == GZ_PAUSE_ON);
        CHECK(w_pause(1, 0, "ResumeAgain0000002") == 200 && N[1].n->api.pause == GZ_PAUSE_OFF);
    }
    /* The ring after a restart: the newest 32 ids with no object come back,
     * no more (p75-ring-not-loaded). */
    {
        for (int k = 0; k < 40; k++) {
            snprintf(rid, sizeof rid, "RingRestart%07d", k);
            CHECK(w_pause(1, (k & 1) == 0, rid) == 200);
        }
        CHECK(w_restart(1) == GZ_OK);
        CHECK(gz_api_req_kept(N[1].n, "RingRestart0000039") == 1 && gz_api_req_kept(N[1].n, "RingRestart0000008") == 1 &&
              gz_api_req_kept(N[1].n, "RingRestart0000007") == 0);
        nb = N[1].n_batches;
        CHECK(w_pause(1, 0, "RingRestart0000039") == 200 && N[1].n_batches == nb);
        CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    }
    /* The ended-lobby fallback (p75-ended-fallback-off): the table full of ids
     * of lobbies ended within 30 days, a new join and its leave still go. */
    {
        int k = 0, refused = 0;
        for (; k < GZ_API_MAX_REQUESTS / 2 + 1; k++) {
            make_terms(&t, 3, 3, 20000 + (uint32_t)k);
            h_arg_t j[3] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}};
            h_arg_t s1[1] = {{12, t.scope, 32}};
            snprintf(rid, sizeof rid, "FillJoin%010d", k);
            refused += w_req(1, GZ_CMD_LOBBY_JOIN, rid, "/api/v1/lobbies/join", 1, j, 3) != 200;
            snprintf(rid, sizeof rid, "FillLeave%09d", k);
            refused += w_req(1, GZ_CMD_LOBBY_LEAVE, rid, "/api/v1/lobbies/x/leave", 1, s1, 1) != 200;
        }
        CHECK(refused == 0);
        make_terms(&t, 3, 3, 29999);
        h_arg_t j[3] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}};
        h_arg_t s1[1] = {{12, t.scope, 32}};
        CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "FillJoinTheLast001", "/api/v1/lobbies/join", 1, j, 3) == 200 && slot(1, &t));
        CHECK(w_req(1, GZ_CMD_LOBBY_LEAVE, "FillLeaveTheLast01", "/api/v1/lobbies/x/leave", 1, s1, 1) == 200 &&
              slot(1, &t) == NULL);
    }
    /* The reserve's upper bound (p75-reserve-unbounded): a live lobby with its
     * share and reserve all kept (as an earlier run saved them) refuses its
     * leave too; a lobby is never given more than its place in the table. */
    {
        char id[GZ_LOCAL_ID_MAX + 1];
        make_terms(&t, 3, 3, 30001);
        CHECK(member_join(1, &t) == 200 && slot(1, &t));
        snprintf(id, sizeof id, "%s", lid(1, &t));
        for (int k = 0; k < GZ_API_LOBBY_SHARE + GZ_API_LOBBY_RESERVE; k++) {
            snprintf(rid, sizeof rid, "Bound%013d", k);
            add_req_record(1, rid, id, NOW);
        }
        CHECK(w_restart(1) == GZ_OK && slot(1, &t));
        h_arg_t s1[1] = {{12, t.scope, 32}};
        nb = N[1].n_batches;
        CHECK(w_req(1, GZ_CMD_LOBBY_LEAVE, "BoundLeave00000001", "/api/v1/lobbies/x/leave", 1, s1, 1) == 503 &&
              slot(1, &t) && N[1].n_batches == nb);
    }
    /* A host's cancel protects its set-aside funds: it has the reserve too
     * (review of PR 75, L1); another call of the full lobby is refused. */
    {
        char id[GZ_LOCAL_ID_MAX + 1];
        uint8_t vals[24];
        make_terms(&t, 3, 3, 30002);
        CHECK(host_open(&t, 0) == 200 && slot(0, &t));
        snprintf(id, sizeof id, "%s", lid(0, &t));
        for (int k = 0; k < GZ_API_LOBBY_SHARE; k++) {
            snprintf(rid, sizeof rid, "HostShare%09d", k);
            add_req_record(0, rid, id, NOW);
        }
        CHECK(w_restart(0) == GZ_OK && slot(0, &t));
        gz_put_u64(vals, 600);
        gz_put_u64(vals + 8, 1000);
        gz_put_u64(vals + 16, 1000);
        h_arg_t sv[2] = {{12, t.scope, 32}, {14, vals, 24}};
        h_arg_t s1[1] = {{12, t.scope, 32}};
        CHECK(w_req(0, GZ_CMD_LOBBY_SET_VALUES, "HostShareFull00001", "/api/v1/host/lobbies/x", 1, sv, 2) == 503);
        CHECK(w_req(0, GZ_CMD_LOBBY_CANCEL, "HostCancelFull0001", "/api/v1/host/lobbies/x/cancel", 1, s1, 1) == 200 &&
              slot(0, &t) == NULL);
    }
    /* The keep clock across a restart (p75-keep-load-ignored): the clock set
     * back a year, then a restart; the ids still age on from their making. */
    {
        uint64_t made = NOW;
        add_req_record(1, "KeepAcross00000001", "", made);
        CHECK(w_restart(1) == GZ_OK);
        NOW -= 365ull * 24 * 3600 * 1000;
        N[1].clock = NOW;
        CHECK(w_restart(1) == GZ_OK);
        NOW += 31ull * 24 * 3600 * 1000;
        N[1].clock = NOW;
        CHECK(gz_api_req_kept(N[1].n, "KeepAcross00000001") == 2);
        NOW += 365ull * 24 * 3600 * 1000;
    }
    no_errors(1);
    w_free(1);
}

/* An attention item's id is whole for the longest local id (N2): two lobbies
 * whose 64-character ids share their first 63 get two items. */
static void test_attention_long_ids(void)
{
    terms_t t, u;
    char a1[80], a2[80], x[GZ_LOCAL_ID_MAX + 1];
    w_world(1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1510);
    make_terms(&u, 3, 3, 1511);
    CHECK(host_open(&t, 0) == 200 && host_open(&u, 0) == 200 && member_join(1, &t) == 200 && member_join(1, &u) == 200);
    w_run(2000, 100);
    for (int k = 0; k < 2; k++) {
        uint8_t r[120];
        size_t at = 0;
        memcpy(x, "lob_", 4);
        memset(x + 4, 'q', 59);
        x[63] = k ? 'b' : 'a';
        x[64] = 0;
        gz_rec_put(r, sizeof r, &at, 2, (k ? u : t).scope, 32);
        gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)x, 64);
        h_add_batch(&N[1], N[1].incarnation, ++N[1].seq, GZ_RECORD_LOCAL_IDS, r, at);
    }
    CHECK(w_restart(1) == GZ_OK);
    CHECK(strlen(lid(1, &t)) == 64 && strlen(lid(1, &u)) == 64 && strcmp(lid(1, &t), lid(1, &u)) != 0);
    snprintf(a1, sizeof a1, "att_%s", lid(1, &t) + 4);
    snprintf(a2, sizeof a2, "att_%s", lid(1, &u) + 4);
    CHECK(strlen(a1) == 64 && strcmp(a1, a2) != 0);
    CHECK(vf8(view_of(1, GZ_VIEW_ATTENTION, a1), GZ_VAT_CODE) == GZ_ATT_UNLOCK_TO_TAKE_PART &&
          vf8(view_of(1, GZ_VIEW_ATTENTION, a2), GZ_VAT_CODE) == GZ_ATT_UNLOCK_TO_TAKE_PART);
    no_errors(1);
    w_free(1);
}

/* Replays and reuse in detail (7.4; M2, L1, L3, the review's mutants). */
static void test_api_replay_detail(void)
{
    terms_t t;
    char q[400], id[GZ_LOCAL_ID_MAX + 1], longid[80];
    uint8_t l = 0;
    size_t nb;
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1600);
    h_arg_t a[3] = {{12, t.outer, t.on}, {14, t.current, t.cn}, {16, &l, 1}};
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "ReplayDetail000001", "/api/v1/host/lobbies", 1, a, 3) == 200);
    snprintf(id, sizeof id, "%s", lid(0, &t));
    /* The first answer names the object it opened, as a replay does (review of #79: the
     * program answers a call with that object; without it the answer was empty). */
    CHECK(id[0] && res_text(0, GZ_RESULT_REC_OBJECT, q, sizeof q) && !strcmp(q, id));
    nb = N[0].n_batches;
    /* Another path, or another method, with the same id and digest: 409, with the first call named. */
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "ReplayDetail000001", "/api/v1/host/lobbiez", 1, a, 3) == 409 && N[0].n_batches == nb);
    CHECK(res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
          !strcmp(q, "{\"first\":{\"method\":\"POST\",\"path\":\"/api/v1/host/lobbies\"}}"));
    for (int mi = 0; mi < 2; mi++) { /* another method, and one that is a prefix of the first call's */
        static uint8_t buf[2048];
        uint8_t c2[2], d[32];
        size_t at = 0;
        gz_event_t ev;
        memset(d, 1, 32);
        gz_put_u16(c2, GZ_CMD_LOBBY_OPEN);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_REQUEST_ID, (const uint8_t *)"ReplayDetail000001", 18);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_METHOD, (const uint8_t *)(mi ? "POS" : "PUT"), 3);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_PATH, (const uint8_t *)"/api/v1/host/lobbies", 20);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_DIGEST, d, 32);
        gz_rec_put(buf, sizeof buf, &at, GZ_CMD_REC_COMMAND, c2, 2);
        for (int i = 0; i < 3; i++) gz_rec_put(buf, sizeof buf, &at, a[i].type, a[i].v, a[i].len);
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_USER_COMMAND;
        ev.u.user.bytes.data = buf;
        ev.u.user.bytes.len = at;
        CHECK(w_event(0, &ev) == GZ_OK);
        CHECK(res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "request_id_reused") && N[0].n_batches == nb);
    }
    /* A path with a quote, and a 65-character id: 400, nothing done. */
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "ReplayDetail000002", "/api/v1/\"x", 1, a, 3) == 400 && N[0].n_batches == nb);
    memset(longid, 'A', 65);
    longid[65] = 0;
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, longid, "/api/v1/host/lobbies", 1, a, 3) == 400 && N[0].n_batches == nb);
    /* After a restart the replay still names the lobby it opened (M2). */
    CHECK(w_restart(0) == GZ_OK);
    nb = N[0].n_batches;
    CHECK(w_req(0, GZ_CMD_LOBBY_OPEN, "ReplayDetail000001", "/api/v1/host/lobbies", 1, a, 3) == 200 && N[0].n_batches == nb);
    CHECK(res_text(0, GZ_RESULT_REC_OBJECT, q, sizeof q) && !strcmp(q, id));
    CHECK(res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    /* The ready count follows the values version (rv-host-ready-any-version). */
    CHECK(member_join(1, &t) == 200);
    CHECK(res_text(1, GZ_RESULT_REC_OBJECT, q, sizeof q) && !strcmp(q, lid(1, &t)));   /* a join names its lobby */
    w_run(2000, 100);
    CHECK(host_ready(&t) == 1);
    {
        uint8_t vals[24];
        gz_put_u64(vals, 600);
        gz_put_u64(vals + 8, 1000);
        gz_put_u64(vals + 16, 1000);
        h_arg_t s[2] = {{12, t.scope, 32}, {14, vals, 24}};
        gz_bytes_t v;
        CHECK(w_cmd(0, GZ_CMD_LOBBY_SET_VALUES, s, 2) == 200);
        CHECK(vf(view_of(0, GZ_VIEW_HOST_LOBBY, id), GZ_VHL_COUNTS, &v) && v.len == 8 && gz_get_u16(v.data) == 1 &&
              gz_get_u16(v.data + 2) == 0);
    }
    no_errors(1);
    w_free(1);
}

/* The signing setting's authority in the core (M4), and its value in force
 * for the program after a restart (H3). */
static void test_api_signing_authority(void)
{
    uint8_t sv[4], au = GZ_MEMBER_SIGNING_AUTO, wu = GZ_MEMBER_SIGNING_WHEN_UNLOCKED, bad = 3, aj = GZ_MEMBER_SIGNING_AT_JOIN;
    uint8_t two = 2;
    char q[64];
    size_t nb;
    w_world(1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    gz_put_u32(sv, 0);
    nb = N[1].n_batches;
    {
        h_arg_t s[2] = {{12, &wu, 1}, {14, sv, 4}};
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "SigningWhenUnlock1", "/api/v1/signing", 1, s, 2) == 501);
        CHECK(res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "not_in_this_release"));
    }
    {
        h_arg_t s[2] = {{12, &bad, 1}, {14, sv, 4}};
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "SigningBadValue001", "/api/v1/signing", 1, s, 2) == 400);
    }
    {
        h_arg_t p[1] = {{12, &two, 1}};
        CHECK(w_req(1, GZ_CMD_API_PAUSE, "PauseBadValue00001", "/api/v1/pause", 1, p, 1) == 400);
    }
    {
        h_arg_t s[3] = {{12, &au, 1}, {14, sv, 4}, {16, &au, 1}};
        CHECK(w_cmd(1, GZ_CMD_API_SET_SIGNING, s, 3) == 403); /* no digest: not the API's PUT /signing */
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "SigningNoEcho00001", "/api/v1/signing", 1, s, 2) == 409);
        CHECK(res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "confirm_mismatch"));
        h_arg_t s2[3] = {{12, &au, 1}, {14, sv, 4}, {16, &aj, 1}};
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "SigningWrongEcho01", "/api/v1/signing", 1, s2, 3) == 409);
    }
    CHECK(N[1].n_batches == nb && h_records_of(&N[1], GZ_RECORD_SIGNING_SETTING) == 0);
    {
        h_arg_t s[3] = {{12, &au, 1}, {14, sv, 4}, {16, &au, 1}};
        CHECK(w_req(1, GZ_CMD_API_SET_SIGNING, "SigningToAuto00001", "/api/v1/signing", 1, s, 3) == 200);
    }
    CHECK(gz_node_member_signing(N[1].n) == GZ_MEMBER_SIGNING_AT_JOIN); /* until the next start */
    CHECK(w_restart(1) == GZ_OK && gz_node_member_signing(N[1].n) == GZ_MEMBER_SIGNING_AUTO);
    /* Narrowing needs no echo, and may come from any command source. */
    gz_put_u32(sv, 1);
    {
        h_arg_t s[2] = {{12, &aj, 1}, {14, sv, 4}};
        CHECK(w_cmd(1, GZ_CMD_API_SET_SIGNING, s, 2) == 200);
    }
    CHECK(w_restart(1) == GZ_OK && gz_node_member_signing(N[1].n) == GZ_MEMBER_SIGNING_AT_JOIN);
    no_errors(1);
    w_free(1);
}

/* One start of the scratch node on one raw record; its status. */
static gz_status_t start_on(uint32_t type, const uint8_t *b, size_t n)
{
    h_t *x = &N[SCRATCH];
    gz_status_t st;
    w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    h_add_batch(x, 1, 1, type, b, n);
    x->incarnation = 1;
    h_new_node(x);
    st = w_start(SCRATCH);
    return st;
}

static void scratch_free(void)
{
    ALIVE[SCRATCH] = 0;
    NT[SCRATCH] = 0;
    h_free(&N[SCRATCH]);
    memset(&N[SCRATCH], 0, sizeof N[SCRATCH]);
}

/* The API records at load (M3, L3, L4; the review's unknown-field and bound
 * mutants): each refuses an even field it does not know, and what the live
 * path refuses. */
static void test_api_records(void)
{
    uint8_t r[400], scope[32], x8[8], d[32];
    size_t at;
    memset(scope, 7, 32);
    memset(x8, 0, 8);
    memset(d, 3, 32);
    /* pause: 9 held scopes refused, 8 taken; an unknown even field refused; held with none refused */
    for (int n = 8; n <= 9; n++) {
        uint8_t held[9 * 32], st = GZ_PAUSE_HELD;
        for (int k = 0; k < n; k++) memset(held + 32 * k, k + 1, 32);
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &st, 1);
        gz_rec_put(r, sizeof r, &at, 4, x8, 8);
        gz_rec_put(r, sizeof r, &at, 6, held, 32 * (size_t)n);
        gz_rec_put(r, sizeof r, &at, 8, x8, 4);
        CHECK(start_on(GZ_RECORD_PAUSE, r, at) == (n == 8 ? GZ_OK : GZ_ERR_CORRUPT));
        if (n == 8) /* none of them holds a slot: released at the start, saved on */
            CHECK(N[SCRATCH].n->api.pause == GZ_PAUSE_ON && N[SCRATCH].n->api.n_held == 0 &&
                  h_records_of(&N[SCRATCH], GZ_RECORD_PAUSE) == 1 + 8);
        scratch_free();
    }
    {
        uint8_t st = GZ_PAUSE_HELD;
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &st, 1);
        gz_rec_put(r, sizeof r, &at, 4, x8, 8);
        gz_rec_put(r, sizeof r, &at, 8, x8, 4);
        CHECK(start_on(GZ_RECORD_PAUSE, r, at) == GZ_ERR_CORRUPT);   /* held, with no lobby */
        scratch_free();
        st = GZ_PAUSE_ON;
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &st, 1);
        gz_rec_put(r, sizeof r, &at, 4, x8, 8);
        gz_rec_put(r, sizeof r, &at, 8, x8, 4);
        CHECK(start_on(GZ_RECORD_PAUSE, r, at) == GZ_OK);            /* the control: a good record */
        scratch_free();
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &st, 1);
        gz_rec_put(r, sizeof r, &at, 4, x8, 8);
        gz_rec_put(r, sizeof r, &at, 8, x8, 4);
        gz_rec_put(r, sizeof r, &at, 10, &st, 1);
        CHECK(start_on(GZ_RECORD_PAUSE, r, at) == GZ_ERR_CORRUPT);   /* an unknown even field */
        scratch_free();
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &st, 1);
        gz_rec_put(r, sizeof r, &at, 4, x8, 8);
        CHECK(start_on(GZ_RECORD_PAUSE, r, at) == GZ_ERR_CORRUPT);   /* no version */
        scratch_free();
    }
    /* local_ids: no "lob_", or an unknown even field */
    for (int k = 0; k < 3; k++) {
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, scope, 32);
        gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)(k == 1 ? "abc_7k2q" : "lob_7k2q"), 8);
        if (k == 2) gz_rec_put(r, sizeof r, &at, 6, x8, 1);
        CHECK(start_on(GZ_RECORD_LOCAL_IDS, r, at) == (k == 0 ? GZ_OK : GZ_ERR_CORRUPT));
        scratch_free();
    }
    /* local_ids: the same id for two scopes */
    {
        h_t *x = &N[SCRATCH];
        uint8_t r2[80], s2[32];
        size_t a2 = 0;
        memset(s2, 8, 32);
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, scope, 32);
        gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)"lob_same", 8);
        gz_rec_put(r2, sizeof r2, &a2, 2, s2, 32);
        gz_rec_put(r2, sizeof r2, &a2, 4, (const uint8_t *)"lob_same", 8);
        w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        h_add_batch(x, 1, 1, GZ_RECORD_LOCAL_IDS, r, at);
        h_add_batch(x, 1, 2, GZ_RECORD_LOCAL_IDS, r2, a2);
        x->incarnation = 1;
        h_new_node(x);
        CHECK(w_start(SCRATCH) == GZ_ERR_CORRUPT);
        scratch_free();
    }
    /* signing_setting: an unknown even field; host_funding applied (rv-host-funding-not-applied) */
    for (int k = 0; k < 2; k++) {
        uint8_t ms = GZ_MEMBER_SIGNING_AT_JOIN, hf = GZ_HOST_FUNDING_CONFIRM, ver[4];
        gz_put_u32(ver, 4);
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, &ms, 1);
        gz_rec_put(r, sizeof r, &at, 4, &hf, 1);
        gz_rec_put(r, sizeof r, &at, 6, ver, 4);
        if (k) gz_rec_put(r, sizeof r, &at, 8, &ms, 1);
        CHECK(start_on(GZ_RECORD_SIGNING_SETTING, r, at) == (k ? GZ_ERR_CORRUPT : GZ_OK));
        if (!k) CHECK(N[SCRATCH].n->cfg.host_funding == GZ_HOST_FUNDING_CONFIRM &&
                      gz_node_member_signing(N[SCRATCH].n) == GZ_MEMBER_SIGNING_AT_JOIN);
        scratch_free();
    }
    /* request_id: unknown even field 16 (M3, RV6.0); a short id, a method with a
     * quote, an object with a space (L3); and a saved error code replayed (L1). */
    for (int k = 0; k < 5; k++) {
        uint8_t s2[2];
        char q[64];
        gz_put_u16(s2, 409);
        at = 0;
        gz_rec_put(r, sizeof r, &at, 2, (const uint8_t *)(k == 1 ? "ShortId" : "SavedErrorReplay01"), k == 1 ? 7 : 18);
        gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)(k == 2 ? "PO\"ST" : "POST"), k == 2 ? 5 : 4);
        gz_rec_put(r, sizeof r, &at, 6, (const uint8_t *)"/api/v1/host/lobbies", 20);
        gz_rec_put(r, sizeof r, &at, 8, d, 32);
        gz_rec_put(r, sizeof r, &at, 10, s2, 2);
        gz_rec_put(r, sizeof r, &at, 12, (const uint8_t *)(k == 3 ? "lob x" : "lob_x"), 5);
        gz_rec_put(r, sizeof r, &at, 14, x8, 8);
        gz_rec_put(r, sizeof r, &at, 15, (const uint8_t *)"lobby_exists", 12);
        if (k == 4) gz_rec_put(r, sizeof r, &at, 16, x8, 1);
        CHECK(start_on(GZ_RECORD_REQUEST_ID, r, at) == (k == 0 ? GZ_OK : GZ_ERR_CORRUPT));
        if (k == 0) {
            uint8_t l = 0;
            terms_t t;
            make_terms(&t, 3, 3, 1700);
            h_arg_t a[3] = {{12, t.outer, t.on}, {14, t.current, t.cn}, {16, &l, 1}};
            CHECK(w_req(SCRATCH, GZ_CMD_LOBBY_OPEN, "SavedErrorReplay01", "/api/v1/host/lobbies", 3, a, 3) == 409);
            CHECK(res_text(SCRATCH, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "lobby_exists"));
            CHECK(res_text(SCRATCH, GZ_RESULT_REC_OBJECT, q, sizeof q) && !strcmp(q, "lob_x"));
        }
        scratch_free();
    }
}

/* The index of local ids is full of ended lobbies: an open slot's id is never
 * the one that goes (rv-lid-evicts-open), and no attention item or id is made
 * of the fingerprint (M5). */
static void test_api_ids_kept(void)
{
    terms_t t;
    const char *id;
    w_world(1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 1800);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(2000, 100);
    id = lid(1, &t);
    CHECK(id[0] != 0);
    for (int k = 0; k < API_MAX_IDS + 4; k++) {
        uint8_t r[80], s[32];
        char x[24];
        size_t at = 0;
        memset(s, 0, 32);
        gz_put_u32(s, (uint32_t)k + 1);
        snprintf(x, sizeof x, "lob_e%07d", k);
        gz_rec_put(r, sizeof r, &at, 2, s, 32);
        gz_rec_put(r, sizeof r, &at, 4, (const uint8_t *)x, strlen(x));
        h_add_batch(&N[1], N[1].incarnation, ++N[1].seq, GZ_RECORD_LOCAL_IDS, r, at);
    }
    CHECK(w_restart(1) == GZ_OK);
    CHECK(gz_api_local_id(N[1].n, t.scope) && !strcmp(gz_api_local_id(N[1].n, t.scope), lid(1, &t)));
    /* The member's attention item (its gate is closed): named by the local id only. */
    for (int k = 0; k < NV; k++) {
        const wview_t *w = &VW[1][k];
        gz_bytes_t v;
        if (!w->used || w->kind != GZ_VIEW_ATTENTION) continue;
        CHECK(!strncmp(w->id, "att_", 4) && strlen(w->id) == 20 && !vf(w, 12, &v)); /* "att_" and the 16 hex of the id */
    }
    CHECK(view_of(1, GZ_VIEW_ATTENTION, "att_x") == NULL);
    no_errors(1);
    w_free(1);
}


/* ---- the person's conditions (0x0d03) and the early start (0x0109) ------------ */

static int set_cond(int n, const char *rid, const gz_lobby_conditions_t *cd, uint32_t version, const uint8_t *echo,
                    size_t ne)
{
    static uint8_t b[COND_MAX];
    uint8_t v[4];
    size_t bl = gz_ls_cond_encode(cd, b, sizeof b), na = 2;
    h_arg_t a[3] = {{12, b, bl}, {14, v, 4}, {16, echo, ne}};
    gz_put_u32(v, version);
    if (echo) na = 3;
    return rid ? w_req(n, GZ_CMD_API_SET_CONDITIONS, rid, "/api/v1/conditions", 3, a, na)
               : w_cmd(n, GZ_CMD_API_SET_CONDITIONS, a, na);
}

static int host_refused(const terms_t *t)
{
    slot_t *s = slot(0, t);
    int r = 0;
    if (!s) return -1;
    for (uint16_t k = 0; k < s->lobby.h.n_seats; k++)
        r += s->lobby.h.seats[k].refused == 1 && s->lobby.h.seats[k].refused_stage == GZ_STAGE_OPEN &&
             s->lobby.h.seats[k].state == GZ_SEAT_LEFT;
    return r;
}

/* Member n's link to the host goes down and stays down: its CONNECT is
 * forgotten, as a program whose transport lost it would. */
static void link_down(int n)
{
    lt_key_t hk;
    whost(&hk);
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == n && C[i].up == 1) {
            gz_link_t hl = h_link(hk.pub, C[i].mlink.local.key);
            for (size_t k = 0; k < NQ; k++) /* lost, not flushed: the link broke */
                if (Q[k].rec && (!memcmp(&Q[k].link, &hl, sizeof hl) || !memcmp(&Q[k].link, &C[i].mlink, sizeof hl))) {
                    free(Q[k].rec);
                    Q[k].rec = NULL;
                }
            C[i].up = -1;
            C[i].closer = -1; /* a break: neither side's messages go */
            C[i].wanted = 0;
        }
    w_turn();
}

/* Design 2 (terms.md 9, S3; DESIGN-2-BUILD.md piece F1): the floor on R and
 * the worst-case exit cost in the person's conditions. Saved in the tail of
 * the conditions' encoding and read back at a start; a tightening of either
 * leaves the lobby it no longer fits (reason 1); a loosening of either needs
 * its exact echo, 32 for the floor, GZ_TT_FIT_EXIT_COST for the cost. */
/* rev2nd194 M2: the member's own floor on R reaches the signing check
 * (terms.md 9: "At signing, a proposal below it is refused (reason 9, C8)"):
 * max(100, min_tree_feerate), none when no floor is set; the ceiling as
 * before. And the profile the member signs is INTERIM until a design-2 lobby
 * profile exists, so nothing shows a design-2 payout before then (M1). */
static void test_sign_conditions_floor(void)
{
    gz_lobby_handoff_t h;
    gz_terms_limits_t lim;
    gz_tree_conditions_t cond;
    gz_terms_outer_t o;
    uint8_t t1[512];
    size_t n1 = lt_unhex(LT_T1, t1, sizeof t1);
    memset(&h, 0, sizeof h);
    memset(&lim, 0, sizeof lim);
    h.limits = &lim;
    lim.min_tree_feerate = 200; lim.max_tree_feerate = 500;
    gz_node_sign_conditions(&h, &cond);
    CHECK(cond.min_tree_feerate == 200 && cond.max_tree_feerate == 500);
    lim.min_tree_feerate = 50;                    /* below the design-2 floor: 100 */
    gz_node_sign_conditions(&h, &cond);
    CHECK(cond.min_tree_feerate == 100);
    lim.min_tree_feerate = 0;                     /* no floor set: none (INTERIM allows R under 100) */
    gz_node_sign_conditions(&h, &cond);
    CHECK(cond.min_tree_feerate == 0);
    h.limits = NULL;
    gz_node_sign_conditions(&h, &cond);
    CHECK(cond.min_tree_feerate == 0 && cond.max_tree_feerate == 0);
    CHECK(lt_outer(t1, n1, &o));                  /* T1, whose terms build a design-2 tree */
    CHECK(gz_tree_member_profile(&o) == GZ_TREE_PROFILE_INTERIM && gz_tree_member_profile(NULL) == GZ_TREE_PROFILE_INTERIM);
}

static void test_api_conditions_d2(void)
{
    terms_t t, u;
    gz_lobby_conditions_t floor101, floor100, cost, cost_up, back;
    uint8_t fr = GZ_TT_FEERATE, ec = GZ_TT_FIT_EXIT_COST, b[COND_MAX];
    char q[600], p[600], id1[GZ_LOCAL_ID_MAX + 1], id2[GZ_LOCAL_ID_MAX + 1];
    size_t bl, nl;
    uint8_t l[COND_L_MAX];
    gz_bytes_t v;
    wview_t *w;
    memset(&floor101, 0, sizeof floor101);
    floor101.limits.min_tree_feerate = 101;                  /* T1's R is 100 */
    floor100 = floor101; floor100.limits.min_tree_feerate = 100;
    cost = floor100; cost.limits.max_exit_cost = 10625;      /* T1 at 3 or 4 members: 10,626 at 10 sat/vB */
    cost_up = cost; cost_up.limits.max_exit_cost = 10626;
    /* The encoding: the tail only when set, read back exactly; a tail of zeros is not canonical. */
    CHECK(gz_ls_cond_encode(&cost, b, sizeof b) == COND_HEAD + COND_TAIL_D2 && gz_ls_cond_decode(b, COND_HEAD + COND_TAIL_D2, &back) &&
          back.limits.min_tree_feerate == 100 && back.limits.max_exit_cost == 10625 && back.limits.planning_feerate == 0);
    memset(b + COND_HEAD, 0, COND_TAIL_D2);
    CHECK(!gz_ls_cond_decode(b, COND_HEAD + COND_TAIL_D2, &back) && !gz_ls_cond_decode(b, COND_HEAD + 1, &back));
    memset(&back, 0, sizeof back);
    CHECK(gz_ls_cond_encode(&back, b, sizeof b) == COND_HEAD);
    CHECK(gz_ls_cond_encode(&cost, b, COND_HEAD + COND_TAIL_D2 - 1) == 0);
    /* What loosens: the floor lowered (32); the cost raised, removed, or r lowered under it. */
    nl = gz_api_loosens(&floor101, &floor100, l); CHECK(nl == 1 && l[0] == GZ_TT_FEERATE);
    nl = gz_api_loosens(&floor100, &floor101, l); CHECK(nl == 0);
    nl = gz_api_loosens(&cost, &cost_up, l); CHECK(nl == 1 && l[0] == GZ_TT_FIT_EXIT_COST);
    nl = gz_api_loosens(&cost, &floor100, l); CHECK(nl == 1 && l[0] == GZ_TT_FIT_EXIT_COST);
    back = cost; back.limits.planning_feerate = 9999;
    nl = gz_api_loosens(&cost, &back, l); CHECK(nl == 1 && l[0] == GZ_TT_FIT_EXIT_COST);
    back.limits.planning_feerate = 10001;
    nl = gz_api_loosens(&cost, &back, l); CHECK(nl == 0);
    back = floor100; back.limits.max_exit_cost = 1;                /* a limit where there was none: tighter */
    nl = gz_api_loosens(&floor100, &back, l); CHECK(nl == 0);
    back.limits.min_tree_feerate = 0; back.limits.max_tree_feerate = 0;
    nl = gz_api_loosens(&floor101, &back, l); CHECK(nl == 1 && l[0] == GZ_TT_FEERATE);   /* floor 101 to none */
    {   /* the opt-in host reserve (terms.md 4.2a): one byte at the end, 1, only when it is on */
        gz_lobby_conditions_t on = cost, off = cost;
        uint8_t b2[COND_MAX];
        size_t n0, n1;
        off.max_channel_feerate = on.max_channel_feerate = 5000;
        on.require_host_reserve = 1;
        n0 = gz_ls_cond_encode(&off, b, sizeof b);
        n1 = gz_ls_cond_encode(&on, b2, sizeof b2);
        CHECK(n0 == COND_HEAD + COND_TAIL + COND_TAIL_D2 && n1 == n0 + 1 && !memcmp(b, b2, n0) && b2[n0] == 1);
        CHECK(gz_ls_cond_decode(b2, n1, &back) && back.require_host_reserve == 1 && back.max_channel_feerate == 5000 &&
              back.limits.max_exit_cost == 10625);
        CHECK(gz_ls_cond_decode(b, n0, &back) && back.require_host_reserve == 0);
        b2[n0] = 0;
        CHECK(!gz_ls_cond_decode(b2, n1, &back));                           /* Kills hostres-cond-two-forms */
        b2[n0] = 2;
        CHECK(!gz_ls_cond_decode(b2, n1, &back));
        CHECK(gz_ls_cond_encode(&on, b2, n1 - 1) == 0);
        memset(&on, 0, sizeof on);
        on.require_host_reserve = 1;
        CHECK(gz_ls_cond_encode(&on, b2, sizeof b2) == COND_HEAD + 1 && gz_ls_cond_decode(b2, COND_HEAD + 1, &back) &&
              back.require_host_reserve == 1);
        /* dropping it loosens, named by its own code; a lower planning rate under it does, asking for it does not */
        off = on;
        off.require_host_reserve = 0;
        nl = gz_api_loosens(&on, &off, l); CHECK(nl == 1 && l[0] == GZ_TT_FIT_HOST_RESERVE);   /* Kills hostres-off-silent */
        nl = gz_api_loosens(&off, &on, l); CHECK(nl == 0);
        back = on; back.limits.planning_feerate = 9999;
        nl = gz_api_loosens(&on, &back, l); CHECK(nl == 1 && l[0] == GZ_TT_FIT_EXIT_COST);   /* Kills hostres-rate-silent */
        nl = gz_api_loosens(&back, &on, l); CHECK(nl == 0);
        back.require_host_reserve = 0;
        nl = gz_api_loosens(&off, &back, l); CHECK(nl == 0);                 /* the rate alone, nothing required */
    }

    w_world(2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 1950);
    make_terms(&u, 4, 3, 1951);
    CHECK(host_open(&t, 0) == 200 && host_open(&u, 0) == 200);
    CHECK(member_join(1, &t) == 200 && member_join(2, &u) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && member_ready(2, &u) == 1);
    snprintf(id1, sizeof id1, "%s", lid(1, &t));
    snprintf(id2, sizeof id2, "%s", lid(2, &u));
    /* The floor: at R it stays; one above, it leaves. Switched off (floor
     * 100), the lobby was kept. */
    CHECK(set_cond(1, NULL, &floor100, 0, NULL, 0) == 200 && slot(1, &t) != NULL && member_ready(1, &t) == 1);
    CHECK(set_cond(1, NULL, &floor101, 1, NULL, 0) == 200);
    snprintf(p, sizeof p, "{\"version\":2,\"left_lobbies\":[\"%s\"]}", id1);
    CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p) && slot(1, &t) == NULL);
    /* Its loosening needs the echo [32]. */
    CHECK(set_cond(1, "CondFloorNoEcho001", &floor100, 2, NULL, 0) == 409 && res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
          !strcmp(q, "{\"loosens\":[32]}"));
    CHECK(set_cond(1, "CondFloorEcho00001", &floor100, 2, &fr, 1) == 200);
    /* The cost: at 10,626 it stays; at 10,625 it leaves. */
    CHECK(set_cond(2, NULL, &cost_up, 0, NULL, 0) == 200 && slot(2, &u) != NULL && member_ready(2, &u) == 1);
    CHECK(set_cond(2, NULL, &cost, 1, NULL, 0) == 200);
    snprintf(p, sizeof p, "{\"version\":2,\"left_lobbies\":[\"%s\"]}", id2);
    CHECK(res_text(2, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p) && slot(2, &u) == NULL);
    snprintf(p, sizeof p, "{\"loosens\":[%u]}", (unsigned)GZ_TT_FIT_EXIT_COST);
    CHECK(set_cond(2, "CondCostNoEcho0001", &cost_up, 2, NULL, 0) == 409 && res_text(2, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
          !strcmp(q, p));
    CHECK(set_cond(2, "CondCostEcho000001", &cost_up, 2, &ec, 1) == 200);
    /* Read back at a start, the tail included. */
    CHECK(w_restart(2) == GZ_OK);
    w = view_of(2, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    bl = 0;
    CHECK(w && vf(w, GZ_VST_CONDITIONS, &v) && (bl = v.len) == 4 + COND_HEAD + COND_TAIL_D2 && gz_get_u32(v.data) == 3 &&
          gz_ls_cond_decode(v.data + 4, v.len - 4, &back) && back.limits.min_tree_feerate == 100 &&
          back.limits.max_exit_cost == 10626);
    (void)bl;
    no_errors(1);
    no_errors(2);
    w_free(2);
}

/* C463: the member's channel update_fee ceiling, max_channel_feerate, in the
 * conditions' encoding: written after the list only when set (one encoding
 * each), an encoding without it read as before, a zero tail refused; and a
 * ceiling raised or removed is a loosening, judged on the ceiling in force
 * (its own, else max_tree_feerate). */
static void test_cond_channel_feerate(void)
{
    gz_lobby_conditions_t a, b;
    uint8_t buf[COND_MAX], l[COND_L_MAX];
    size_t n, k;
    int found;
    memset(&a, 0, sizeof a);
    a.limits.min_channel_sat = 200000;
    CHECK((n = gz_ls_cond_encode(&a, buf, sizeof buf)) == COND_HEAD);
    a.max_channel_feerate = 5000;
    CHECK((n = gz_ls_cond_encode(&a, buf, sizeof buf)) == COND_HEAD + COND_TAIL && gz_get_u32(buf + COND_HEAD) == 5000);
    CHECK(gz_ls_cond_decode(buf, n, &b) && b.max_channel_feerate == 5000 && b.limits.min_channel_sat == 200000);
    CHECK(gz_ls_cond_decode(buf, COND_HEAD, &b) && b.max_channel_feerate == 0 && b.limits.min_channel_sat == 200000);
    gz_put_u32(buf + COND_HEAD, 0);
    CHECK(!gz_ls_cond_decode(buf, n, &b));                  /* unset is written by leaving it out */
    CHECK(!gz_ls_cond_decode(buf, COND_HEAD + 2, &b));      /* a short tail */
    CHECK(gz_ls_cond_encode(&a, buf, COND_HEAD + COND_TAIL - 1) == 0);
    /* Both tails (merge of C463 with design 2's F1): the ceiling first, then
     * the design-2 tail; the length after the list says which are there, and
     * each keeps its own one-encoding rule. */
    a.limits.min_tree_feerate = 150; a.limits.planning_feerate = 2000; a.limits.max_exit_cost = 9000;
    CHECK((n = gz_ls_cond_encode(&a, buf, sizeof buf)) == COND_HEAD + COND_TAIL + COND_TAIL_D2 &&
          gz_get_u32(buf + COND_HEAD) == 5000 && gz_get_u32(buf + COND_HEAD + COND_TAIL) == 150 &&
          gz_get_u32(buf + COND_HEAD + COND_TAIL + 4) == 2000 && gz_get_u64(buf + COND_HEAD + COND_TAIL + 8) == 9000);
    CHECK(gz_ls_cond_decode(buf, n, &b) && b.max_channel_feerate == 5000 && b.limits.min_tree_feerate == 150 &&
          b.limits.planning_feerate == 2000 && b.limits.max_exit_cost == 9000 && b.limits.min_channel_sat == 200000);
    CHECK(gz_ls_cond_encode(&a, buf, n - 1) == 0);
    CHECK(!gz_ls_cond_decode(buf, COND_HEAD + 8, &b) && !gz_ls_cond_decode(buf, n - 1, &b) && !gz_ls_cond_decode(buf, n + 4, &b));
    gz_put_u32(buf + COND_HEAD, 0);
    CHECK(!gz_ls_cond_decode(buf, n, &b));                  /* a zero ceiling ahead of the design-2 tail */
    gz_put_u32(buf + COND_HEAD, 5000);
    memset(buf + COND_HEAD + COND_TAIL, 0, COND_TAIL_D2);
    CHECK(!gz_ls_cond_decode(buf, n, &b));                  /* a design-2 tail of zeros after the ceiling */
    a.max_channel_feerate = 0;                              /* the design-2 tail alone sits right after the list */
    CHECK((n = gz_ls_cond_encode(&a, buf, sizeof buf)) == COND_HEAD + COND_TAIL_D2 && gz_get_u32(buf + COND_HEAD) == 150 &&
          gz_ls_cond_decode(buf, n, &b) && b.max_channel_feerate == 0 && b.limits.max_exit_cost == 9000);
    a.max_channel_feerate = 5000;
    a.limits.min_tree_feerate = 0; a.limits.planning_feerate = 0; a.limits.max_exit_cost = 0;
    /* loosenings: raised, removed with no max_tree_feerate; not: lowered, or removed for a lower default */
    memset(&b, 0, sizeof b);
    b.limits.min_channel_sat = 200000;
    for (int c = 0; c < 4; c++) {
        b.max_channel_feerate = c == 0 ? 6000 : c == 1 ? 0 : c == 2 ? 4000 : 0;
        b.limits.max_tree_feerate = c == 3 ? 3000 : 0;
        k = gz_api_loosens(&a, &b, l);
        found = 0;
        for (size_t i = 0; i < k; i++) found |= l[i] == GZ_COND_L_CHANNEL_FEE;
        CHECK(found == (c < 2));
    }
}

/* local-api.md 13.2: PUT /conditions's core. Saved with a version and read
 * back at a start; a lobby the new conditions refuse is left (reason 1, in
 * the batch of the save), seen by the host as a refusal; a loosening needs
 * the fresh sign-in and its exact echo, and changes no lobby's copy; a link
 * that is down is left once it is up again, also across a restart. */
static void test_api_conditions(void)
{
    terms_t t, u;
    gz_lobby_conditions_t none, tight;
    uint8_t ch = GZ_TT_CHANNEL, bad[1] = {9};
    char q[600], p[600], id1[GZ_LOCAL_ID_MAX + 1], id2[GZ_LOCAL_ID_MAX + 1];
    size_t mark;
    gz_lobby_msg_t m;
    gz_bytes_t v;
    wview_t *w;
    const uint32_t one_batch[3] = {GZ_RECORD_CONDITIONS, GZ_REC_LOBBY_ENDED, GZ_RECORD_SLOT_CLOSED};
    memset(&none, 0, sizeof none);
    tight = none;
    tight.limits.min_channel_sat = 200000; /* T1's channel is 100,000 */
    w_world(2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 1900);
    make_terms(&u, 4, 3, 1901);
    CHECK(host_open(&t, 0) == 200 && host_open(&u, 0) == 200);
    CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && member_ready(2, &t) == 1 && host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 2);
    snprintf(id1, sizeof id1, "%s", lid(1, &t));
    snprintf(id2, sizeof id2, "%s", lid(2, &t));
    /* The form. */
    {
        uint8_t v4[4] = {0, 0, 0, 0};
        h_arg_t a[2] = {{12, bad, 1}, {14, v4, 4}};
        CHECK(w_cmd(1, GZ_CMD_API_SET_CONDITIONS, a, 2) == 400 && w_cmd(1, GZ_CMD_API_SET_CONDITIONS, a + 1, 1) == 400);
    }
    CHECK(h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 0);
    /* A tightening needs no fresh sign-in. Member 1's lobby no longer fits:
     * it leaves, reason 1, in the batch of the save, and says which. */
    mark = NSENT;
    CHECK(set_cond(1, NULL, &tight, 0, NULL, 0) == 200);
    snprintf(p, sizeof p, "{\"version\":1,\"left_lobbies\":[\"%s\"]}", id1);
    CHECK(res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    CHECK(slot(1, &t) == NULL && sent_count(1, mark, GZ_KIND_LEAVE) == 1 &&
          last_sent(1, mark, GZ_KIND_LEAVE, NULL, &m) && m.has_reason && m.reason == 1);
    CHECK(h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 1 && batch_with(1, one_batch, 3));
    w_run(1000, 100);
    CHECK(host_refused(&t) == 1 && host_ready(&t) == 1 && member_ready(2, &t) == 1);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(w && vf(w, GZ_VHL_COUNTS, &v) && v.len == 8 && gz_get_u16(v.data + 6) == 1);
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(w && vf(w, GZ_VST_CONDITIONS, &v) && v.len == 4 + COND_HEAD && gz_get_u32(v.data) == 1 &&
          gz_get_u64(v.data + 4 + 3) == 200000 && !vf(w, GZ_VST_PRESET, &v));
    /* An older version: changed elsewhere, nothing saved. */
    CHECK(set_cond(1, NULL, &tight, 0, NULL, 0) == 409 && res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) &&
          !strcmp(q, "changed_elsewhere") && h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 1);
    /* A loosening: not as a plain command (403); as an API request only with
     * the exact list of what it loosens (409 with the list, then 200). */
    CHECK(set_cond(1, NULL, &none, 1, NULL, 0) == 403);
    CHECK(set_cond(1, "CondLoosenNoEcho01", &none, 1, NULL, 0) == 409 && res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) &&
          !strcmp(q, "confirm_mismatch") && res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"loosens\":[30]}"));
    CHECK(set_cond(1, "CondLoosenBadEcho1", &none, 1, bad, 1) == 409 && h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 1);
    CHECK(set_cond(1, "CondLoosenEcho0001", &none, 1, &ch, 1) == 200 && res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
          !strcmp(q, "{\"version\":2,\"left_lobbies\":[]}"));
    CHECK(h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 2 && h_records_of(&N[1], GZ_RECORD_REQUEST_ID) == 1);
    /* Nothing loosens with an echo: also a mismatch (a stale preview). */
    CHECK(set_cond(1, "CondTightenEcho001", &tight, 2, &ch, 1) == 409);
    /* A preset is saved with the conditions. */
    {
        static uint8_t b[COND_MAX];
        uint8_t v4[4], pre[] = "everyday", badp[] = "Every";
        size_t bl = gz_ls_cond_encode(&none, b, sizeof b);
        h_arg_t a[3] = {{12, b, bl}, {14, v4, 4}, {18, badp, 5}};
        gz_put_u32(v4, 2);
        CHECK(w_cmd(1, GZ_CMD_API_SET_CONDITIONS, a, 3) == 400);
        a[2].v = pre;
        a[2].len = 8;
        CHECK(w_cmd(1, GZ_CMD_API_SET_CONDITIONS, a, 3) == 200);
        w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
        CHECK(w && vf(w, GZ_VST_PRESET, &v) && v.len == 8 && !memcmp(v.data, "everyday", 8) &&
              vf(w, GZ_VST_CONDITIONS, &v) && gz_get_u32(v.data) == 3);
    }
    /* Read back at a start: version, conditions and preset. */
    CHECK(w_restart(1) == GZ_OK);
    CHECK(N[1].n->api.have_cond && N[1].n->api.cond_version == 3 && !strcmp(N[1].n->api.preset, "everyday") &&
          N[1].n->api.cond.limits.min_channel_sat == 0);
    w = view_of(1, GZ_VIEW_STATUS, GZ_VIEW_STATUS_ID);
    CHECK(w && vf(w, GZ_VST_CONDITIONS, &v) && gz_get_u32(v.data) == 3);
    /* A join that names no conditions copies the saved ones (here: none, so
     * the lobby fits and member 1 joins it). */
    CHECK(member_join(1, &u) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &u) == 1 && slot(1, &u)->cond.limits.min_channel_sat == 0);

    /* Member 2's link is down when its conditions tighten: its lobby is left
     * only once the leave can reach the host. It is not up again before a
     * restart: the saved conditions do it at the start. */
    link_down(2);
    CHECK(slot(2, &t) && !slot(2, &t)->lobby.m.connected);
    mark = NSENT;
    CHECK(set_cond(2, NULL, &tight, 0, NULL, 0) == 200 && res_text(2, GZ_RESULT_REC_PARAMS, q, sizeof q) &&
          !strcmp(q, "{\"version\":1,\"left_lobbies\":[]}"));
    CHECK(slot(2, &t) && !slot(2, &t)->lobby.m.ended && sent_count(2, mark, GZ_KIND_LEAVE) == 0 &&
          gz_lobby_member_misfits(&slot(2, &t)->lobby.m, &tight));
    CHECK(w_restart(2) == GZ_OK);
    CHECK(N[2].n->api.have_cond && N[2].n->api.cond_version == 1 && N[2].n->api.cond.limits.min_channel_sat == 200000);
    mark = NSENT;
    w_run(3000, 100);
    CHECK(slot(2, &t) == NULL && sent_count(2, mark, GZ_KIND_LEAVE) == 1 &&
          last_sent(2, mark, GZ_KIND_LEAVE, NULL, &m) && m.reason == 1);
    CHECK(host_refused(&t) == 2 && host_ready(&t) == 0);
    /* Its next join copies the saved conditions, which T1 does not fit: it
     * never joins. */
    CHECK(member_join(2, &u) == 200);
    w_run(2000, 100);
    CHECK(slot(2, &u) && slot(2, &u)->cond.limits.min_channel_sat == 200000 && !slot(2, &u)->lobby.m.joined);
    (void)id2;
    no_errors(2);
    w_free(2);
}

/* local-api.md 15.2: POST /host/lobbies/{id}/start's core, the early start;
 * and 13.2's signing_now: no conditions change leaves a lobby whose round
 * is on. */
static void test_api_start(void)
{
    terms_t t;
    uint8_t e8[8];
    uint64_t aside;
    char q[600], p[600], id[GZ_LOCAL_ID_MAX + 1];
    gz_bytes_t v;
    wview_t *w;
    gz_lobby_conditions_t tight, fits;
    const uint32_t freeze_batch[2] = {GZ_REC_FREEZE, GZ_RECORD_REQUEST_ID};
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 4, 3, 2000);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(2000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 2);
    aside = gz_fund_set_aside_sat(&slot(0, &t)->lobby.h.terms);
    CHECK(aside == 802811); /* terms.md T7: T1's tree for 3 or 4 members at 100 sat/kvB */
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(w && vf(w, GZ_VHL_SET_ASIDE, &v) && v.len == 8 && gz_get_u64(v.data) == aside);
    h_arg_t a[2] = {{12, t.scope, 32}, {14, e8, 8}};
    gz_put_u64(e8, aside);
    /* The person's, freshly: never a plain command. */
    CHECK(w_cmd(0, GZ_CMD_LOBBY_START, a, 2) == 403 && w_cmd(0, GZ_CMD_LOBBY_START, a, 1) == 400);
    /* The echo must be the funding engine's set-aside amount. */
    gz_put_u64(e8, aside - 1);
    snprintf(p, sizeof p, "{\"set_aside_sat\":%llu}", (unsigned long long)aside);
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartWrongEcho0001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409 &&
          res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "confirm_mismatch") &&
          res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    gz_put_u64(e8, aside + 1);
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartWrongEcho0002", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409);
    gz_put_u64(e8, aside);
    /* Two of the minimum's three. */
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartBelowMinimum1", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409 &&
          res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "below_minimum") &&
          res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"ready\":2,\"minimum\":3}"));
    CHECK(h_records_of(&N[0], GZ_REC_FREEZE) == 0 && h_records_of(&N[0], GZ_RECORD_REQUEST_ID) == 0);
    CHECK(member_join(3, &t) == 200);
    w_run(3000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 3); /* the rule waits: target 4 */
    /* Paused: no ready check, by the rule or by start (11.3). */
    CHECK(w_pause(0, 1, "StartPausedOn00001") == 200);
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartWhilePaused01", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409 &&
          res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "paused"));
    CHECK(w_pause(0, 0, "StartPausedOff0001") == 200 && host_state(&t) == GZ_LOBBY_OPEN);
    /* Start now: the ready check, its freeze in the batch of the request id. */
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartNowAtMinimum1", "/api/v1/host/lobbies/x/start", 1, a, 2) == 202 &&
          res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"stage\":\"ready_check\"}"));
    CHECK(host_state(&t) == GZ_LOBBY_READY_CHECK && h_records_of(&N[0], GZ_REC_FREEZE) == 1 && batch_with(0, freeze_batch, 2));
    /* Its replay does nothing again; a new start is not_open. */
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartNowAtMinimum1", "/api/v1/host/lobbies/x/start", 1, a, 2) == 202 &&
          res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"replayed\":true}"));
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartNowAgain00001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409 &&
          res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "not_open"));
    for (int k = 0; k < 2400 && !(ss_of(1, &t) && ss_of(2, &t) && ss_of(3, &t)); k++) {
        NOW += 25;
        w_turn();
    }
    CHECK(host_state(&t) == GZ_LOBBY_SIGNING && ss_of(1, &t) && ss_of(2, &t) && ss_of(3, &t));
    /* signing_now: conditions that would leave a lobby whose round is on are
     * refused, with nothing saved; ones it still fits are taken. */
    memset(&tight, 0, sizeof tight);
    tight.limits.min_channel_sat = 200000;
    fits = tight;
    fits.limits.min_channel_sat = 50000;
    snprintf(id, sizeof id, "%s", lid(1, &t));
    snprintf(p, sizeof p, "{\"lobby_ids\":[\"%s\"]}", id);
    CHECK(set_cond(1, NULL, &tight, 0, NULL, 0) == 409 && res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) &&
          !strcmp(q, "signing_now") && res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, p));
    CHECK(h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 0 && slot(1, &t) && !slot(1, &t)->lobby.m.ended);
    CHECK(set_cond(1, NULL, &fits, 0, NULL, 0) == 200 && h_records_of(&N[1], GZ_RECORD_CONDITIONS) == 1);
    w_run(2000, 100);
    CHECK(slot(1, &t) && !slot(1, &t)->lobby.m.ended && ss_of(1, &t));
    no_errors(3);
    w_free(3);
}


/* Review of #77. L1: after a ready check that ended without a start, an
 * early start with the same seats is refused (refused_now) until a seat
 * changes. L2: the set-aside amount the start echoes is the funding at the
 * target, the amount the opening's preview showed, for every target the
 * tests use. */
static void test_api_start_guard(void)
{
    terms_t t;
    uint8_t e8[8], cb[COND_MAX];
    char q[200];
    gz_lobby_conditions_t hint;
    gz_tree_params_t tp;
    gz_terms_outer_t o;
    lt_key_t hk;
    /* L2 */
    for (uint16_t target = 3; target <= 8; target++) {
        terms_t x;
        make_terms(&x, target, 3, 2100 + target);
        CHECK(lt_outer(x.outer, x.on, &o) && gz_tree_params(&o, target, &tp) == GZ_TREE_P_OK &&
              gz_fund_set_aside_sat(&o) == tp.funding_amount);
    }
    /* L1: three members whose ready hint is four, in a lobby of four (minimum three). */
    memset(&hint, 0, sizeof hint);
    hint.min_members = 4;
    size_t cn = gz_ls_cond_encode(&hint, cb, sizeof cb);
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 4, 3, 2200);
    CHECK(host_open(&t, 0) == 200);
    whost(&hk);
    for (int n = 1; n <= 3; n++) {
        h_arg_t j[4] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {18, cb, cn}};
        CHECK(w_cmd(n, GZ_CMD_LOBBY_JOIN, j, 4) == 200);
    }
    w_run(3000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 3);
    h_arg_t a[2] = {{12, t.scope, 32}, {14, e8, 8}};
    gz_put_u64(e8, gz_fund_set_aside_sat(&slot(0, &t)->lobby.h.terms));
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "GuardStartFirst001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 202);
    w_run(40000, 100); /* T1's ready window is 30 s: the check ends, no start (each wants four) */
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 3 && slot(0, &t)->lobby.h.check_failed);
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "GuardStartAgain001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409 &&
          res_text(0, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "refused_now") &&
          host_state(&t) == GZ_LOBBY_OPEN);
    /* A seat event: member 1 unreadies and readies again. */
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_UNREADY, &t, 0) == 200);
    w_run(500, 100);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 0) == 200);
    w_run(1000, 100);
    CHECK(host_ready(&t) == 3);
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "GuardStartAfter001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 202 &&
          host_state(&t) == GZ_LOBBY_READY_CHECK);
    no_errors(3);
    w_free(3);
}

/* Review of #77, L3: with saved conditions, a join that names its own
 * conditions looser than them needs the fresh sign-in and the echo of what
 * it loosens (field 22), as PUT /conditions does; a confirmed one keeps its
 * looser copy until the person's conditions next change. */
static void test_api_join_looser(void)
{
    terms_t t;
    gz_lobby_conditions_t none, tight;
    uint8_t cb[COND_MAX], tb[COND_MAX], ch = GZ_TT_CHANNEL, bad = 9;
    char q[200];
    lt_key_t hk;
    memset(&none, 0, sizeof none);
    tight = none;
    tight.limits.min_channel_sat = 200000;
    size_t cn = gz_ls_cond_encode(&none, cb, sizeof cb), tn = gz_ls_cond_encode(&tight, tb, sizeof tb);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 2300);
    CHECK(host_open(&t, 0) == 200);
    CHECK(set_cond(1, NULL, &tight, 0, NULL, 0) == 200);
    whost(&hk);
    h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {18, cb, cn}, {22, &ch, 1}};
    /* Looser than the saved ones, as a plain command: refused, no slot. */
    CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 4) == 403 && slot(1, &t) == NULL);
    /* As an API request: the echo must be exactly what it loosens. */
    CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "JoinLooserNoEcho01", "/api/v1/lobbies/x/join", 4, j, 4) == 409 &&
          res_text(1, GZ_RESULT_REC_ERROR, q, sizeof q) && !strcmp(q, "confirm_mismatch") &&
          res_text(1, GZ_RESULT_REC_PARAMS, q, sizeof q) && !strcmp(q, "{\"loosens\":[30]}") && slot(1, &t) == NULL);
    j[4].v = &bad;
    CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "JoinLooserBadEcho1", "/api/v1/lobbies/x/join", 4, j, 5) == 409 && slot(1, &t) == NULL);
    /* Its own conditions no looser than the saved ones: a plain join. */
    {
        h_arg_t k[4] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {18, tb, tn}};
        terms_t u;
        make_terms(&u, 4, 3, 2301);
        CHECK(host_open(&u, 0) == 200);
        k[0].v = u.scope;
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, k, 4) == 200 && slot(1, &u) != NULL);
    }
    /* With the echo: it joins under its looser copy and stays, also across a restart. */
    j[4].v = &ch;
    CHECK(w_req(1, GZ_CMD_LOBBY_JOIN, "JoinLooserEcho0001", "/api/v1/lobbies/x/join", 4, j, 5) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &t) && member_ready(1, &t) == 1 && slot(1, &t)->cond.limits.min_channel_sat == 0);
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    CHECK(slot(1, &t) && member_ready(1, &t) == 1);
    /* Confirmation of #77, N2: the same conditions saved anew, and a
     * loosening, tighten nothing: the confirmed looser copy stays. */
    CHECK(set_cond(1, NULL, &tight, 1, NULL, 0) == 200);
    w_run(1000, 100);
    CHECK(slot(1, &t) && member_ready(1, &t) == 1 && !slot(1, &t)->lobby.m.ended);
    {
        gz_lobby_conditions_t looser = tight;
        looser.limits.min_channel_sat = 150000;
        CHECK(set_cond(1, "CondLoosenAfterJn1", &looser, 2, &ch, 1) == 200);
        w_run(1000, 100);
        CHECK(slot(1, &t) && member_ready(1, &t) == 1);
        /* A change that tightens something reaches it: it is left. */
        looser.limits.min_channel_sat = 250000;
        CHECK(set_cond(1, NULL, &looser, 3, NULL, 0) == 200);
        w_run(1000, 100);
        CHECK(slot(1, &t) == NULL && host_refused(&t) == 1);
    }
    no_errors(1);
    w_free(1);
}

/* Review of #77, L5: a DISCONNECT sends what its own side had queued on the
 * link first (action.h); what the other side had queued to it is lost, as
 * the program reads nothing more on a closing link (program/net.c). */
static void test_harness_flush(void)
{
    terms_t t;
    wconn_t *c = NULL;
    lt_key_t hk;
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 2400);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(2000, 100);
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == 1 && C[i].up == 1) c = &C[i];
    CHECK(c != NULL);
    if (!c) return;
    whost(&hk);
    /* One hello each way, then member 1 closes the link. */
    for (int dir = 0; dir < 2 && NQ < 8190; dir++) {
        wmsg_t *m = &Q[NQ++];
        m->to = dir == 0 ? 0 : 1;
        m->link = dir == 0 ? h_link(hk.pub, c->mlink.local.key) : c->mlink;
        m->kind = GZ_KIND_HELLO;
        memcpy(m->scope, t.scope, 32);
        m->len = 0;
        m->rec = malloc(1);
    }
    c->up = -1;
    c->closer = 1;
    c->wanted = 0; /* and it stays down */
    unsigned long d0 = DELIVERED[0], d1 = DELIVERED[1];
    w_turn();
    CHECK(DELIVERED[0] > d0 && DELIVERED[1] == d1);
    no_errors(1);
    w_free(1);
}


/* Confirmation of #77, N1: a slot's field 24 (the saved conditions' version
 * when it joined) above the loaded conditions' version, or a conditions
 * record whose field 8 (the last tightening) is above its own version, is a
 * corrupt journal; checked once the walk is over, whatever the order. */
static void test_cond_seen_load(void)
{
    lt_key_t hk;
    terms_t t;
    whost(&hk);
    w_reset();
    make_terms(&t, 3, 3, 710);
    for (int k = 0; k < 5; k++) {
        h_t *x = &N[SCRATCH];
        uint8_t rec[300], v[4], cr[64];
        size_t at = 0, cat = 0;
        gz_status_t st;
        w_node(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        gz_put_u32(v, 1);
        gz_rec_put(rec, sizeof rec, &at, 2, v, 4);
        gz_rec_put(rec, sizeof rec, &at, 4, t.scope, 32);
        v[0] = 0;
        gz_rec_put(rec, sizeof rec, &at, 6, v, 1);
        gz_rec_put(rec, sizeof rec, &at, 8, hk.pub, 33);
        gz_rec_put(rec, sizeof rec, &at, 10, (const uint8_t *)ADDR, sizeof ADDR - 1);
        gz_put_u32(v, 0);
        gz_rec_put(rec, sizeof rec, &at, 12, v, 4);
        gz_put_u32(v, 1);
        gz_rec_put(rec, sizeof rec, &at, 14, v, 4);
        v[0] = 1;
        gz_rec_put(rec, sizeof rec, &at, 22, v, 1);
        gz_put_u32(v, 5);
        gz_rec_put(rec, sizeof rec, &at, 24, v, 4);      /* joined under conditions version 5 */
        /* k 0: no conditions saved; 1: version 4; 2: version 5; 3: version 5,
         * last tightening 6; 4: version 5, last tightening 5. */
        gz_rec_put(cr, sizeof cr, &cat, 2, v, 0);
        gz_put_u32(v, k == 1 ? 4 : 5);
        gz_rec_put(cr, sizeof cr, &cat, 4, v, 4);
        if (k >= 3) {
            gz_put_u32(v, k == 3 ? 6 : 5);
            gz_rec_put(cr, sizeof cr, &cat, 8, v, 4);
        }
        h_add_batch(x, 1, 1, GZ_RECORD_SLOT_OPENED, rec, at);
        if (k) h_add_batch(x, 1, 2, GZ_RECORD_CONDITIONS, cr, cat);
        x->incarnation = 1;
        h_new_node(x);
        st = w_start(SCRATCH);
        CHECK(k == 2 || k == 4 ? st == GZ_OK : st == GZ_ERR_CORRUPT);
        if (k == 2) {
            int i = gz_route_slot_by_scope(x->n, t.scope);
            CHECK(i >= 0 && x->n->slots[i].cond_seen == 5);
        }
        ALIVE[SCRATCH] = 0;
        NT[SCRATCH] = 0;
        for (int i = 0; i < 64; i++)
            if (C[i].used && C[i].node == SCRATCH) C[i].used = 0;
        h_free(x);
        memset(x, 0, sizeof *x);
    }
    CHECK(ERRORS == 0);
}

/* A member asks a host for its lobbies (W12: LOBBY_QUERY; messages.md 6.1):
 * the listed lobby is seen, checked and shown (kind 2 with no seat, its fit,
 * its signed terms), the unlisted one is not; the query is answered (kind
 * 10); a join of the seen lobby keeps its local id. A host key that is not
 * the host's gets nothing (failed, no_answer); a host that is down,
 * unreachable. The query's key pair is saved before its CONNECT. */
static void test_discovery(void)
{
    terms_t t, u;
    lt_key_t hk;
    char qid[32], lob[GZ_LOCAL_ID_MAX + 1];
    gz_bytes_t v;
    wview_t *w;
    size_t nb;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 3100);
    make_terms(&u, 3, 3, 3101);
    CHECK(host_open(&t, 1) == 200 && host_open(&u, 0) == 200);
    {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        nb = N[1].n_batches;
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, "QueryHostLobbies01", "/api/v1/discovery/query", 1, q, 2) == 202);
        CHECK(N[1].n_batches == nb + 1 && h_records_of(&N[1], GZ_RECORD_KEY_INDEX) >= 1);
        CHECK(res_text(1, GZ_RESULT_REC_OBJECT, qid, sizeof qid) && !strncmp(qid, "q_", 2));
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, "QueryHostLobbies02", "/api/v1/discovery/query", 1, q, 2) == 409);
    }
    w = view_of(1, GZ_VIEW_DISCOVERY, qid);
    CHECK(w && vf8(w, GZ_VDQ_STATE) == 1);
    w_run(4000, 100);
    w = view_of(1, GZ_VIEW_DISCOVERY, qid);
    CHECK(w && vf8(w, GZ_VDQ_STATE) == 2 && vf(w, GZ_VDQ_LOBBIES, &v) && v.len == 20 && !vf(w, GZ_VDQ_FAILED, &v));
    lob[0] = 0;
    if (vf(w, GZ_VDQ_LOBBIES, &v) && v.len < sizeof lob) {
        memcpy(lob, v.data, v.len);
        lob[v.len] = 0;
    }
    CHECK(gz_api_local_id(N[1].n, t.scope) && !strcmp(gz_api_local_id(N[1].n, t.scope), lob));
    CHECK(gz_api_local_id(N[1].n, u.scope) == NULL);           /* unlisted: not seen */
    w = view_of(1, GZ_VIEW_LOBBY, lob);
    CHECK(w && vf8(w, GZ_VLB_SEAT) == GZ_VSEAT_NONE && vf(w, GZ_VLB_FINGERPRINT, &v) && !memcmp(v.data, t.scope, 32));
    CHECK(vf(w, GZ_VLB_OUTER, &v) && v.len == t.on && !memcmp(v.data, t.outer, t.on));
    CHECK(vf(w, GZ_VLB_FIT, &v) && v.len == 18 && v.data[0] == GZ_VFIT_FITS && vf(w, GZ_VLB_SEEN, &v));
    CHECK(vf(w, GZ_VLB_HOST_KEY, &v) && !memcmp(v.data, hk.pub, 33));
    /* The link is closed once answered; a join of the seen lobby keeps its id. */
    CHECK(slot(1, &t) == NULL && member_join(1, &t) == 200 && !strcmp(lid(1, &t), lob));
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && view_of(1, GZ_VIEW_LOBBY, lob) && vf8(view_of(1, GZ_VIEW_LOBBY, lob), GZ_VLB_SEAT) == GZ_VSEAT_READY);
    /* A restart keeps the joined lobby's id (saved with its slot). */
    CHECK(w_restart(1) == GZ_OK && !strcmp(lid(1, &t), lob));
    /* Another host key: the offers do not check out against it; nothing seen. */
    {
        lt_key_t other;
        wkey(5, 0, 900, &other);
        h_arg_t q[2] = {{12, other.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, "QueryOtherKey00001", "/api/v1/discovery/query", 1, q, 2) == 202);
        CHECK(res_text(1, GZ_RESULT_REC_OBJECT, qid, sizeof qid));
        w_run(12000, 250);
        w = view_of(1, GZ_VIEW_DISCOVERY, qid);
        CHECK(w && vf8(w, GZ_VDQ_STATE) == 3 && !vf(w, GZ_VDQ_LOBBIES, &v) && vf(w, GZ_VDQ_FAILED, &v) && v.len == 9 &&
              !memcmp(v.data, "no_answer", 9));
    }
    /* The host down: unreachable. */
    {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        ALIVE[0] = 0;
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, "QueryHostDown00001", "/api/v1/discovery/query", 1, q, 2) == 202);
        CHECK(res_text(1, GZ_RESULT_REC_OBJECT, qid, sizeof qid));
        w_run(12000, 250);
        w = view_of(1, GZ_VIEW_DISCOVERY, qid);
        CHECK(w && vf8(w, GZ_VDQ_STATE) == 3 && vf(w, GZ_VDQ_FAILED, &v) && v.len == 11 && !memcmp(v.data, "unreachable", 11));
        ALIVE[0] = 1;
    }
    /* A host asks nobody: not a member. */
    {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        CHECK(w_req(0, GZ_CMD_LOBBY_QUERY, "QueryFromHost00001", "/api/v1/discovery/query", 1, q, 2) == 409);
    }
    no_errors(1);
    w_free(1);
}

/* Decision K21 (local-api.md 15.3): a seat that refused stays shown as
 * refused while the member, back as a new seat with a new key, readies; the
 * lobby's next attempt (its ready check) ends the showing. */
static void test_refusal_until_next_attempt(void)
{
    terms_t t;
    lt_key_t hk, m3;
    gz_link_t l3;
    gz_bytes_t v;
    wview_t *w;
    uint8_t rec[4] = {0x01, 0x02, 0x00, 0x01}, e8[8];
    whost(&hk);
    w_world(4, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 4, 3, 2100);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200 && member_join(3, &t) == 200);
    w_run(2000, 100);
    CHECK(host_ready(&t) == 3);
    /* Member 3 refuses at Open (leave reason 1): its seat is refused, never left. */
    wkey(3, 0, slot(3, &t)->key_index, &m3);
    l3 = h_link(hk.pub, m3.pub);
    w_msg(0, &l3, GZ_KIND_LEAVE, t.scope, rec, sizeof rec);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(w && vf(w, GZ_VHL_COUNTS, &v) && gz_get_u16(v.data + 6) == 1);
    /* Member 4 comes (as a rejoin does, a new key): ready, and the refused seat is still shown. */
    CHECK(member_join(4, &t) == 200);
    w_run(2000, 100);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(host_ready(&t) == 3 && w && vf(w, GZ_VHL_COUNTS, &v) && gz_get_u16(v.data + 6) == 1 && host_state(&t) == GZ_LOBBY_OPEN);
    /* The early start begins the next attempt: the refusal is no longer shown. */
    gz_put_u64(e8, gz_fund_set_aside_sat(&slot(0, &t)->lobby.h.terms));
    h_arg_t a[2] = {{12, t.scope, 32}, {14, e8, 8}};
    CHECK(w_req(0, GZ_CMD_LOBBY_START, "K21StartAttempt001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 202);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, lid(0, &t));
    CHECK(host_state(&t) == GZ_LOBBY_READY_CHECK && w && vf(w, GZ_VHL_COUNTS, &v) && gz_get_u16(v.data + 6) == 0);
    CHECK(vf(w, GZ_VHL_SEATS, &v));
    for (size_t k = 0; k + GZ_VHL_SEAT_LEN <= v.len; k += GZ_VHL_SEAT_LEN)
        CHECK(v.data[k + 33] != GZ_VSEAT_REFUSED && !(v.data[k + 34] & GZ_VHL_F_REFUSED));
    no_errors(4);
    w_free(4);
}

/* AT_JOIN, joined ready with the passphrase (LOBBY_JOIN 24, W12): the gate is
 * open from the join, so the member readies by itself and is counted; without
 * it, the member joins, locked, and is not. */
static void test_join_unlocked(void)
{
    terms_t t;
    lt_key_t hk;
    uint8_t one = 1;
    whost(&hk);
    w_world(2, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3200);
    CHECK(host_open(&t, 0) == 200);
    uint8_t d[32];
    gz_terms_current_digest(t.current, t.cn, d);
    h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, d, 32}};
    CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 5) == 200 && member_join(2, &t) == 200);
    w_run(3000, 100);
    CHECK(member_ready(1, &t) == 1 && slot(1, &t)->gate_open && host_ready(&t) == 1);
    CHECK(member_ready(2, &t) != 1 && !slot(2, &t)->gate_open);
    no_errors(2);
    w_free(2);
}

/* Review of #79, M1: the gate opened by a join or a ready under AT_JOIN is
 * bound to the values the person reviewed (local-api.md 14.3 rule 2). The
 * host changes its values between the query and the join: the member does
 * not ready under values it never saw, and the person must ready again. */
static void test_gate_bound_to_seen(void)
{
    terms_t t;
    lt_key_t hk;
    uint8_t one = 1, d0[32], d1[32], vals[24];
    gz_bytes_t v;
    wview_t *w;
    slot_t *s;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3300);
    CHECK(host_open(&t, 0) == 200);
    gz_terms_current_digest(t.current, t.cn, d0);            /* what the person reviewed */
    {
        h_arg_t j[4] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 4) == 400 && slot(1, &t) == NULL);   /* no digest: refused */
    }
    gz_put_u64(vals, 600);
    gz_put_u64(vals + 8, 1000);
    gz_put_u64(vals + 16, 1000);
    {
        h_arg_t sv[2] = {{12, t.scope, 32}, {14, vals, 24}};
        CHECK(w_cmd(0, GZ_CMD_LOBBY_SET_VALUES, sv, 2) == 200);
    }
    {
        h_arg_t j[5] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {24, &one, 1}, {26, d0, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_JOIN, j, 5) == 200);
    }
    w_run(3000, 100);
    s = slot(1, &t);
    CHECK(s && s->gate_open && s->lobby.m.have_terms && memcmp(s->lobby.m.current_digest, d0, 32) != 0);
    CHECK(member_ready(1, &t) != 1 && host_ready(&t) == 0);  /* not under values the person never saw */
    w = view_of(1, GZ_VIEW_LOBBY, lid(1, &t));
    CHECK(w && vf(w, GZ_VLB_GATE, &v) && v.len == 42 && !memcmp(v.data + 10, d0, 32));   /* opened for d0 */
    if (s) {
        h_arg_t r0[2] = {{12, t.scope, 32}, {14, &one, 1}};
        h_arg_t r1[3] = {{12, t.scope, 32}, {14, &one, 1}, {16, d0, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_READY, r0, 2) == 400);   /* a ready names what it was for */
        CHECK(w_cmd(1, GZ_CMD_LOBBY_READY, r1, 3) == 409);   /* terms_changed */
        w_run(1000, 100);
        CHECK(member_ready(1, &t) != 1 && host_ready(&t) == 0);
        memcpy(d1, s->lobby.m.current_digest, 32);
        h_arg_t r2[3] = {{12, t.scope, 32}, {14, &one, 1}, {16, d1, 32}};
        CHECK(w_cmd(1, GZ_CMD_LOBBY_READY, r2, 3) == 200);   /* the person readies again, for the new values */
        w_run(2000, 100);
        CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 1);
        w = view_of(1, GZ_VIEW_LOBBY, lid(1, &t));
        CHECK(w && vf(w, GZ_VLB_GATE, &v) && v.len == 42 && !memcmp(v.data + 10, d1, 32));
    }
    no_errors(1);
    w_free(1);
}

/* Review of #79, M3 (local-api.md 7.4): a ready replayed without the
 * passphrase is looked up first and answered from the first answer; a new
 * request without it (28) is refused, keeps no id, and does nothing. */
static void test_ready_replay_without_passphrase(void)
{
    terms_t t;
    uint8_t one = 1, d[32];
    char e[64];
    const char *path = "/api/v1/lobbies/lob_x/ready";
    w_world(1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3400);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    CHECK(slot(1, &t) && slot(1, &t)->lobby.m.have_terms && member_ready(1, &t) != 1);
    memset(d, 0, sizeof d);
    if (slot(1, &t)) memcpy(d, slot(1, &t)->lobby.m.current_digest, 32);
    h_arg_t with[3] = {{12, t.scope, 32}, {14, &one, 1}, {16, d, 32}};
    h_arg_t without[3] = {{12, t.scope, 32}, {16, d, 32}, {28, &one, 1}};
    CHECK(w_req(1, GZ_CMD_LOBBY_READY, "ReadyNoPassNew0001", path, 8, without, 3) == 400);
    CHECK(res_text(1, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "missing_field"));
    w_run(1000, 100);
    CHECK(member_ready(1, &t) != 1 && slot(1, &t) && !slot(1, &t)->gate_open);    /* nothing done */
    CHECK(w_req(1, GZ_CMD_LOBBY_READY, "ReadyWithPass00001", path, 7, with, 3) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1);
    CHECK(w_req(1, GZ_CMD_LOBBY_READY, "ReadyWithPass00001", path, 7, without, 3) == 200);
    CHECK(res_text(1, GZ_RESULT_REC_PARAMS, e, sizeof e) && !strcmp(e, "{\"replayed\":true}"));
    no_errors(1);
    w_free(1);
}

/* Review of #79, M2: a query's seen lobbies live in a table of their own
 * and end at the next query, so repeated queries neither fill the
 * program's view table nor churn the saved ids (an ended lobby's id stays). */
static void test_discovery_repeat(void)
{
    terms_t t, x;
    lt_key_t hk;
    char xid[GZ_LOCAL_ID_MAX + 1], tid[GZ_LOCAL_ID_MAX + 1], rid[40];
    int used = 0, live = 0, now = 0;
    whost(&hk);
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 3, 3, 3500);
    make_terms(&x, 3, 3, 3501);
    CHECK(host_open(&t, 1) == 200 && host_open(&x, 0) == 200 && member_join(1, &x) == 200);
    w_run(2000, 100);
    snprintf(xid, sizeof xid, "%s", lid(1, &x));
    CHECK(xid[0] && scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &x, 0) == 200);
    w_run(5000, 100);
    CHECK(slot(1, &x) == NULL && gz_api_local_id(N[1].n, x.scope) && !strcmp(gz_api_local_id(N[1].n, x.scope), xid));
    for (int k = 0; k < API_MAX_IDS; k++) used += N[1].n->api.ids[k].used;
    tid[0] = 0;
    for (int i = 0; i < 40; i++) {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        const char *id;
        snprintf(rid, sizeof rid, "QueryRepeat%08d", i);
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, rid, "/api/v1/discovery/query", (uint8_t)(i + 1), q, 2) == 202);
        w_run(4000, 100);
        id = gz_api_local_id(N[1].n, t.scope);
        CHECK(id != NULL);
        if (id && !tid[0]) snprintf(tid, sizeof tid, "%s", id);
        CHECK(id && !strcmp(id, tid));                           /* seen again: the same id for the run */
    }
    for (int k = 0; k < NV; k++)
        live += VW[1][k].used && !VW[1][k].stale && !VW[1][k].gone && VW[1][k].kind == GZ_VIEW_DISCOVERY;
    CHECK(live == 1);                                            /* only the last query */
    for (int k = 0; k < API_MAX_IDS; k++) now += N[1].n->api.ids[k].used;
    CHECK(now == used);                                          /* the seen lobby is not among the saved ids */
    CHECK(gz_api_local_id(N[1].n, x.scope) && !strcmp(gz_api_local_id(N[1].n, x.scope), xid));
    no_errors(1);
    w_free(1);
}

/* Review of #79: no two links get the same key index (a query's fresh pair
 * must not tie it to the member's other links). A member with a test engine
 * target (the program's --connect, which picks its own index), then queries,
 * a join, a restart, more of each: every pair is apart from every other. */
static uint32_t PAIRS[32];
static int NPAIRS;

static void pair_note(uint32_t first)
{
    if (NPAIRS < 32) PAIRS[NPAIRS++] = first;
}

static void test_index_unique(void)
{
    terms_t t, u;
    lt_key_t hk;
    char rid[40];
    int ok = 1;
    whost(&hk);
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    W_TEST_ENGINES = 1;                                        /* the member has the program's --connect engine */
    w_node(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    W_TEST_ENGINES = 0;
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    NPAIRS = 0;
    {
        h_arg_t a[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        /* the test engine answers no result notice; its saved target is the check */
        CHECK(w_cmd(1, GZ_TE_CMD_CONNECT, a, 2) >= 0 && N[1].n->n_test == 1 && N[1].n->test[0].n_targets == 1);
        if (N[1].n->test[0].n_targets) pair_note(N[1].n->test[0].targets[0].index);
    }
    make_terms(&t, 3, 3, 3600);
    make_terms(&u, 3, 3, 3601);
    CHECK(host_open(&t, 1) == 200 && host_open(&u, 1) == 200);
    for (int round = 0; round < 2; round++) {
        h_arg_t q[2] = {{12, hk.pub, 33}, {14, ADDR, sizeof ADDR - 1}};
        snprintf(rid, sizeof rid, "QueryIndexUnique%02d", round);
        CHECK(w_req(1, GZ_CMD_LOBBY_QUERY, rid, "/api/v1/discovery/query", (uint8_t)(40 + round), q, 2) == 202);
        pair_note(N[1].n->dq.key_index);
        w_run(4000, 100);
        CHECK(member_join(1, round ? &u : &t) == 200 && slot(1, round ? &u : &t));
        if (slot(1, round ? &u : &t)) pair_note(slot(1, round ? &u : &t)->key_index);
        w_run(2000, 100);
        if (!round) {
            /* The test engine's own view object (test builds only, id "test-...") starts at
             * version 0 at every start; it alone is forgotten here, so the version rule still
             * holds for every other object the member emits across this restart. */
            for (int k = 0; k < NV; k++)
                if (VW[1][k].used && !strncmp(VW[1][k].id, "test-", 5)) memset(&VW[1][k], 0, sizeof VW[1][k]);
            CHECK(w_restart(1) == GZ_OK);                     /* the allocator comes back from the journal */
        }
    }
    CHECK(NPAIRS == 5);
    for (int i = 0; i < NPAIRS; i++)
        for (int j = i + 1; j < NPAIRS; j++)
            if (PAIRS[i] == PAIRS[j] || PAIRS[i] == PAIRS[j] + 1 || PAIRS[i] + 1 == PAIRS[j]) ok = 0;
    if (!ok)
        for (int i = 0; i < NPAIRS; i++) printf("  pair %d: %u\n", i, (unsigned)PAIRS[i]);
    CHECK(ok);
    no_errors(1);
    w_free(1);
}

/* Review of #79 (local-api.md 14.3 rule 1): the per-lobby gate closes when the
 * seat ends, not only when the slot closes. A member that joined ready with the
 * passphrase and then leaves, and one whose tightened conditions make it refuse:
 * each gate is closed at once, its scoped secret wiped, the view says closed,
 * and nothing more is signed for it. */
static void test_gate_closes_with_seat(void)
{
    terms_t t;
    lt_key_t hk;
    gz_bytes_t v;
    wview_t *w;
    int forgets, signs;
    char l1[GZ_LOCAL_ID_MAX + 1], l2[GZ_LOCAL_ID_MAX + 1];
    whost(&hk);
    w_world(2, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 4, 3, 3700);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(3000, 100);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200 && scope_cmd(2, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &t) && slot(1, &t)->gate_open && slot(2, &t) && slot(2, &t)->gate_open);
    snprintf(l1, sizeof l1, "%s", lid(1, &t));
    snprintf(l2, sizeof l2, "%s", lid(2, &t));
    /* 1 leaves */
    forgets = FORGETS[1];
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 200);
    w_run(500, 100);
    if (slot(1, &t)) CHECK(slot(1, &t)->lobby.m.left && !slot(1, &t)->gate_open && !slot(1, &t)->gate_have);
    /* the lobby object as the program last holds it, whether the slot is still there or not */
    w = view_of(1, GZ_VIEW_LOBBY, l1);
    CHECK(w && (!vf(w, GZ_VLB_GATE, &v) || (v.len == 10 && v.data[1] == 0)));  /* closed, opened for nothing */
    CHECK(FORGETS[1] == forgets + 1);                                          /* the scoped secret wiped */
    /* 2's conditions tighten past the lobby's minimum: it refuses (leaves, reason 1) */
    forgets = FORGETS[2];
    signs = SIGNS[2];
    {
        uint8_t cb[64];
        size_t n = 27;
        memset(cb, 0, sizeof cb);
        gz_put_u16(cb + 1, 4);                      /* min_members, the ready hint */
        gz_put_u16(cb + 23, 4);                     /* limits.min_members */
        h_arg_t a[2] = {{12, cb, n}, {14, (const uint8_t *)"\0\0\0\0", 4}};
        CHECK(w_req(2, GZ_CMD_API_SET_CONDITIONS, "GateClosesRefused01", "/api/v1/conditions", 3, a, 2) == 200);
    }
    w_run(2000, 100);
    if (slot(2, &t))
        CHECK((slot(2, &t)->lobby.m.left || slot(2, &t)->lobby.m.ended) && !slot(2, &t)->gate_open && !slot(2, &t)->gate_have);
    w = view_of(2, GZ_VIEW_LOBBY, l2);
    CHECK(w && (!vf(w, GZ_VLB_GATE, &v) || (v.len == 10 && v.data[1] == 0)));
    CHECK(FORGETS[2] == forgets + 1);
    w_run(20000, 500);
    CHECK(SIGNS[2] == signs + 1 || SIGNS[2] == signs);   /* its leave at most; nothing after */
    signs = SIGNS[2];
    w_run(20000, 500);
    CHECK(SIGNS[2] == signs && SIGNS[1] >= 0);
    no_errors(2);
    w_free(2);
}


/* Slice 1 blocker C1 (local-api.md, leave: too_late): once a partial signature of the member's has left,
 * the person's leave is refused while that round is not resolved, so that the lobby, and with it the
 * round's ack, is not given up; the slot stays open. The signing engine's memory is set by hand: a round
 * of the lobby with partial signatures out, in each unresolved state; then an exposure whose round left
 * memory unresolved (its lobby is not known: refused for every lobby, fail closed). With none of these
 * the leave goes through. */
static void test_leave_partials_out(void)
{
    terms_t t;
    static const uint8_t held[] = {GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_COMPLETE};
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c = N[1].n;
    slot_t *s = slot(1, &t);
    CHECK(s && c->sign_on && c->sign);
    if (!s || !c->sign) { w_free(3); return; }
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    CHECK(r->state == GZ_SIGN_ROUND_FREE);
    for (size_t k = 0; k < sizeof held; k++) {
        size_t mark = N[1].n_log;
        memset(r, 0, sizeof *r);
        r->state = held[k];
        r->ever_partial = 1;
        r->id[0] = 0xc1;
        memcpy(r->def.outer_digest, t.scope, 32);
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late"));
        CHECK(slot(1, &t) == s && !s->lobby.m.ended && !s->lobby.m.left);
    }
    memset(r, 0, sizeof *r);
    /* An unready is not gated (review B of PR 81, B-4): with a round of the lobby out, it is not too_late. */
    {
        size_t mark = N[1].n_log;
        memset(r, 0, sizeof *r);
        r->state = GZ_SIGN_ROUND_ACTIVE; r->ever_partial = 1; r->id[0] = 0xc1;
        memcpy(r->def.outer_digest, t.scope, 32);
        (void)scope_cmd(1, GZ_CMD_LOBBY_UNREADY, &t, 0);
        CHECK(said(1, mark, "too_late") == 0);
        memset(r, 0, sizeof *r);
    }
    uint8_t other[32];
    memset(other, 0x6b, 32);
    size_t n0 = c->sign->n_exposures;
    CHECK(n0 + 1 < GZ_SIGN_MAX_EXPOSURES);
    if (n0 + 1 < GZ_SIGN_MAX_EXPOSURES) {
        gz_sign_exposed_t *x = &c->sign->exposed[n0], *y = &c->sign->exposed[n0 + 1];
        size_t mark = N[1].n_log;
        memset(&c->sign->exposures[n0], 0, 2 * sizeof c->sign->exposures[n0]);
        memset(x, 0, 2 * sizeof *x);
        /* an exposure whose round left memory, Unfinished, its lobby not known: refused with its own reason */
        x->round_id[0] = 0xc2;
        x->state = GZ_SIGN_ROUND_UNFINISHED;
        c->sign->n_exposures = n0 + 1;
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late_unknown_round"));
        CHECK(slot(1, &t) == s && !s->lobby.m.ended);
        /* the same round of this lobby (its exposure saved the scope, now from NOW on the keep clock) */
        mark = N[1].n_log;
        x->has_scope = 1;
        memcpy(x->scope, t.scope, 32);
        x->since_ms = NOW;
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late") && !said(1, mark, "unknown"));
        /* another lobby's round, left memory Complete, refuses nothing here */
        y->round_id[0] = 0xc4;
        y->state = GZ_SIGN_ROUND_COMPLETE;
        y->has_scope = 1;
        memcpy(y->scope, other, 32);
        c->sign->n_exposures = n0 + 2;
        /* the unfinished deadline: a tick before it, the leave still refused; a tick past it, Abandoned */
        gz_action_list_t l;
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_TIMER_FIRED;
        ev.u.timer.timer_id = 0x5347u;                                 /* the engine's tick */
        N[1].clock = NOW + 60000;
        gz_action_list_init(&l, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(gz_sign_handle(c->sign, &ev, &l) == GZ_OK && x->state == GZ_SIGN_ROUND_UNFINISHED);
        mark = N[1].n_log;
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late"));
        NOW += SG_UNFINISHED_MS + 60000;
        N[1].clock = NOW;
        gz_action_list_init(&l, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(gz_sign_handle(c->sign, &ev, &l) == GZ_OK && x->state == GZ_SIGN_ROUND_ABANDONED);
        /* cleared: the leave goes through, with another lobby's round still out */
        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 200);
        w_run(1000, 100);
        CHECK(slot(1, &t) == NULL || s->lobby.m.left);
        memset(x, 0, 2 * sizeof *x);
        c->sign->n_exposures = n0;
    }
    no_errors(3);
    w_free(3);
}

/* Review B of PR 81, B-1: a host that takes the member's ack and never funds does not keep the lobby for good.
 * The member's round is Complete (acked at tip 1000); the tips reach the member's signing engine, and once a tip
 * is past the ack tip plus C11's funding deadline (B-6: past, not at) the round is Abandoned and the leave goes
 * through. */
static void test_leave_after_funding_deadline(void)
{
    terms_t t;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3000);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c = N[1].n;
    slot_t *s = slot(1, &t);
    CHECK(s && c->sign_on && c->sign && c->sign->cfg.funding_deadline_blocks > 0);
    if (!s || !c->sign) { w_free(3); return; }
    uint32_t dl = c->sign->cfg.funding_deadline_blocks;
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->ever_partial = 1;
    r->ack_tip = 1000;
    r->id[0] = 0xc5;
    memcpy(r->def.outer_digest, t.scope, 32);
    /* its lobby in Funding for that factory (re-review B of #137, (d)): the leave waits for the factory's
     * end, as before, and is then taken */
    s->lobby.m.round_state = s->lobby.m.lobby_state = GZ_LOBBY_FUNDING;
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = 1000 + dl - 1;
    CHECK(w_event(1, &ev) == GZ_OK);
    size_t mark = N[1].n_log;
    CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late"));
    ev.u.chain.height = 1000 + dl;                                  /* at the deadline: not yet (C11: past it) */
    CHECK(w_event(1, &ev) == GZ_OK);
    mark = N[1].n_log;
    CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 409 && said(1, mark, "too_late"));
    ev.u.chain.height = 1000 + dl + 1;
    CHECK(w_event(1, &ev) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_ABANDONED);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) == 200);
    w_run(1000, 100);
    CHECK(slot(1, &t) == NULL || s->lobby.m.left);
    memset(r, 0, sizeof *r);
    no_errors(3);
    w_free(3);
}


/* The index ceiling at allocation (review of PR 87, L1): a slot never takes a
 * key index the next start would refuse as damage. Allocation gives
 * highest_index + 1, so it must stop once highest_index reaches
 * GZ_LS_KEY_INDEX_MAX: at 0xfffffff0 the next index would be 0xfffffff1.
 * Both open paths, the host's and the member's; one below, the last index
 * is still given and loads again after a restart. */
static void test_index_ceiling(void)
{
    terms_t t[4];
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int i = 0; i < 4; i++) make_terms(&t[i], 3, 3, 1900 + (uint32_t)i);
    size_t hb = N[0].n_batches, mb = N[1].n_batches;
    N[0].n->np.highest_index = GZ_LS_KEY_INDEX_MAX;
    CHECK(host_open(&t[0], 0) == 503 && slot(0, &t[0]) == NULL && N[0].n_batches == hb);
    N[1].n->np.highest_index = GZ_LS_KEY_INDEX_MAX;
    CHECK(member_join(1, &t[1]) == 503 && slot(1, &t[1]) == NULL && N[1].n_batches == mb);
    N[0].n->np.highest_index = GZ_LS_KEY_INDEX_MAX - 1;
    CHECK(host_open(&t[2], 0) == 200 && slot(0, &t[2]) && slot(0, &t[2])->key_index == GZ_LS_KEY_INDEX_MAX);
    N[1].n->np.highest_index = GZ_LS_KEY_INDEX_MAX - 1;
    CHECK(member_join(1, &t[3]) == 200 && slot(1, &t[3]) && slot(1, &t[3])->key_index == GZ_LS_KEY_INDEX_MAX);
    /* what was given loads again */
    CHECK(w_restart(0) == GZ_OK && slot(0, &t[2]) && slot(0, &t[2])->key_index == GZ_LS_KEY_INDEX_MAX);
    CHECK(w_restart(1) == GZ_OK && slot(1, &t[3]) && slot(1, &t[3])->key_index == GZ_LS_KEY_INDEX_MAX);
    w_free(1);
}
/* Local-api.md 15.2's funds check (#80) at LOBBY_OPEN and the early start: the wallet's dry
 * run is asked; short gives funds_short (with need and have), a port that cannot tell
 * coins_unknown, no port no_wallet; nothing is opened or started on a refusal. The interim
 * rule for several lobbies: one dry run over this lobby's set-aside and the others'
 * (unfunded) set-asides, each other with a fee bound and a change's dust. */
static void test_funds_check(void)
{
    terms_t t, u;
    char e[64], q[200];
    uint64_t one;
    gz_fund_config_t fc;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 4, 3, 3800);
    make_terms(&u, 4, 3, 3801);
    FUNDS[0] = 1;
    CHECK(host_open(&t, 0) == 409 && slot(0, &t) == NULL);
    CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "funds_short"));
    CHECK(res_text(0, GZ_RESULT_REC_PARAMS, q, sizeof q) && strstr(q, "\"need_sat\":") && strstr(q, "\"have_sat\":"));
    FUNDS[0] = 2;
    CHECK(host_open(&t, 0) == 409 && slot(0, &t) == NULL);
    CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "coins_unknown"));
    FUNDS[0] = 0;
    CHECK(host_open(&t, 0) == 200 && slot(0, &t) != NULL);
    one = FUNDS_ASKED[0];
    CHECK(one == gz_fund_set_aside_sat(&slot(0, &t)->lobby.h.terms));      /* one lobby: its own set-aside */
    /* a second lobby: one dry run over both, the first with a fee bound and dust on top */
    CHECK(host_open(&u, 0) == 200 && slot(0, &u) != NULL);
    memset(&fc, 0, sizeof fc);
    fc.feerate = 100;
    CHECK(FUNDS_ASKED[0] == gz_fund_set_aside_sat(&slot(0, &u)->lobby.h.terms) + one +
                            gz_fund_funding_fee_bound(&fc, GZ_FUND_MAX_INPUTS) + GZ_FUND_CHANGE_DUST);
    /* the early start asks again */
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(3000, 100);
    {
        uint8_t ech[8];
        gz_put_u64(ech, gz_ls_set_aside(slot(0, &t)));
        h_arg_t a[2] = {{12, t.scope, 32}, {14, ech, 8}};
        FUNDS[0] = 1;
        CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartFundsShort001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409);
        CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "funds_short"));
        FUNDS[0] = 2;
        CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartFundsUnknown1", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409);
        CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "coins_unknown"));
        CHECK(host_state(&t) == GZ_LOBBY_OPEN);                            /* nothing started */
    }
    no_errors(3);
    w_free(3);
    /* no wallet port at all: open refused, no_wallet (fail closed; a release build until integration) */
    w_reset();
    W_NO_WALLET = 1;
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_NO_WALLET = 0;
    CHECK(w_start(0) == GZ_OK);
    CHECK(host_open(&t, 0) == 409 && slot(0, &t) == NULL);
    CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "no_wallet"));
    no_errors(0);
    w_free(0);
}

/* The early start with no wallet port: no_wallet, nothing started. */
/* Review A of #55, confirmation of L2: terms whose set-aside would be 0 (a target above 256,
 * past the fundability check's reach) are refused, 400 bad_terms, with no slot and no batch
 * kept, also on the stand-in node (no signing engine, so no max_tree_nodes). They are refused
 * before the set-aside guard: the host engine takes at most GZ_LOBBY_MAX_SEATS (32) seats,
 * target and standbys, so the guard itself is unreachable (mutant set-aside-zero-taken,
 * triaged equivalent in tests/node/mutants.txt). */
static void test_set_aside_zero(void)
{
    terms_t t;
    char e[64];
    w_world(1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    CHECK(!N[0].n->sign_on);
    make_terms(&t, 300, 3, 3806);                                  /* the last shape stretched to 300 */
    size_t hb = N[0].n_batches;
    CHECK(host_open(&t, 0) == 400 && slot(0, &t) == NULL && N[0].n_batches == hb);
    CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "bad_terms"));
    no_errors(1);
    w_free(1);
}

static void test_funds_no_wallet_start(void)
{
    terms_t t;
    char e[64];
    w_reset();
    for (int n = 0; n <= 3; n++) {
        w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        CHECK(w_start(n) == GZ_OK);
    }
    make_terms(&t, 4, 3, 3802);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(3000, 100);
    /* the host restarts without a port (the wallet went away): its start is refused */
    N[0].cfg.wallet = NULL;
    CHECK(w_restart(0) == GZ_OK);
    w_run(3000, 100);
    {
        uint8_t ech[8];
        gz_put_u64(ech, gz_ls_set_aside(slot(0, &t)));
        h_arg_t a[2] = {{12, t.scope, 32}, {14, ech, 8}};
        CHECK(w_req(0, GZ_CMD_LOBBY_START, "StartNoWallet00001", "/api/v1/host/lobbies/x/start", 1, a, 2) == 409);
        CHECK(res_text(0, GZ_RESULT_REC_ERROR, e, sizeof e) && !strcmp(e, "no_wallet"));
        CHECK(host_state(&t) == GZ_LOBBY_OPEN);
    }
    no_errors(3);
    w_free(3);
}

/* K1: a ready too large for its buffer is a bug, and the node error that stops the run is its outcome (a
 * restart recovers from the journal): with the test hook shrinking member 1's ready buffer, its first ready
 * fails with the lobby's area, and nothing of that ready was saved or sent. */
static void test_ready_over_limit(void)
{
    terms_t t;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    N[1].cfg.test_ready_cap = 200;                              /* the largest K1 ready is 317 */
    h_new_node(&N[1]);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3000);
    CHECK(host_open(&t, 0) == 200);
    int before = ERRORS;
    size_t sent = NSENT;
    (void)member_join(1, &t);
    w_run(2000, 100);
    CHECK(ERRORS > before && gz_node_error_area(N[1].n) == GZ_AREA_LOBBY);
    CHECK(h_records_of(&N[1], GZ_REC_READY_SENT) == 0 && h_records_of(&N[1], GZ_REC_SEAT_KEY) == 0);
    int readies = 0;
    for (size_t k = sent; k < NSENT; k++) readies += SENT[k].node == 1 && SENT[k].kind == GZ_KIND_READY;
    CHECK(readies == 0);
    ERRORS = before;                                            /* this one was the test's */
    w_free(1);
}

/* ---- K1 stage 3 (docs/notes/k1-join-binding-check.md 6 items 1 and 4; spec/messages.md 6.4 BD2, BD3) ---- */

/* Public keys node `n` was given at (epoch, index), from PUB_LOG entry `from` on. */
static int pubs_at(int n, int from, uint32_t epoch, uint32_t index)
{
    int c = 0;
    for (int k = from; k < NPUB[n] && k < 256; k++) c += PUB_LOG[n][k].epoch == epoch && PUB_LOG[n][k].index == index;
    return c;
}

/* The bytes of the last saved record of `type` at node `n`; NULL if none. */
static const gz_record_t *last_rec(int n, uint32_t type)
{
    const gz_record_t *r = NULL;
    for (size_t i = 0; i < N[n].n_batches; i++)
        for (size_t k = 0; k < N[n].batches[i].n; k++)
            if (N[n].batches[i].recs[k].type == type) r = &N[n].batches[i].recs[k];
    return r;
}

/* Stage 3: the member derives its factory key at the seat's first ready, never at the slot's start or at
 * the join. An AT_JOIN member joins locked: its contribution key is derived, its factory key is not, and
 * the lobby holds none. Its ready with the passphrase derives it, and seat_key saves exactly that key. */
static void test_k1_factory_at_first_ready(void)
{
    terms_t t;
    uint8_t zero[33] = {0};
    lt_key_t f;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3100);
    CHECK(host_open(&t, 0) == 200);
    int from = NPUB[1];
    CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(4000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && s->lobby.m.joined && member_ready(1, &t) == 0);
    if (!s) { w_free(2); return; }
    uint32_t e = s->key_epoch, i = s->key_index;
    CHECK(pubs_at(1, from, e, i) >= 1);                              /* the contribution key, for the join */
    CHECK(pubs_at(1, from, e, i + 1) == 0);                          /* no factory key before the first ready */
    CHECK(memcmp(s->lobby.m.factory_key, zero, 33) == 0 && h_records_of(&N[1], GZ_REC_SEAT_KEY) == 0);
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(2000, 100);
    s = slot(1, &t);
    CHECK(s && member_ready(1, &t) == 1 && pubs_at(1, from, e, i + 1) >= 1);
    wkey(IDENT[1], e, i + 1, &f);
    {
        const gz_record_t *r = last_rec(1, GZ_REC_SEAT_KEY);
        const uint8_t *v;
        size_t vn;
        CHECK(r && lt_rec_field(r->bytes.data, r->bytes.len, 4, &v, &vn) == 1 && vn == 33 && memcmp(v, f.pub, 33) == 0);
        CHECK(s && memcmp(s->lobby.m.factory_key, f.pub, 33) == 0);
    }
    /* the host fixed the same key for the seat */
    {
        slot_t *h = slot(0, &t);
        int found = 0;
        for (uint16_t k = 0; h && k < h->lobby.h.n_seats; k++) found += memcmp(h->lobby.h.seats[k].fkey, f.pub, 33) == 0;
        CHECK(found == 1);
    }
    no_errors(2);
    w_free(2);
}

/* Stage 3, review B of PR 95 L-4: the lobby's signing hook cannot sign with the factory key at all, on the
 * member's slot or the host's: the call is refused and the key port is never asked. */
static void test_k1_ls_sign_no_factory(void)
{
    terms_t t;
    uint8_t msg[32], sig[64];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3110);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    slot_t *m = slot(1, &t), *h = slot(0, &t);
    CHECK(m && h);
    if (!m || !h) { w_free(1); return; }
    memset(msg, 0x42, sizeof msg);
    int before = SIGNS[1];
    CHECK(m->lobby.m.crypto.sign(m->lobby.m.crypto.ctx, GZ_LOBBY_KEY_FACTORY, msg, sig) == 0 && SIGNS[1] == before);
    CHECK(h->lobby.h.crypto.sign(h->lobby.h.crypto.ctx, GZ_LOBBY_KEY_FACTORY, msg, sig) == 0);
    /* the contribution key still signs (the ready) */
    CHECK(m->lobby.m.crypto.sign(m->lobby.m.crypto.ctx, GZ_LOBBY_KEY_CONTRIBUTION, msg, sig) == 1 && SIGNS[1] == before + 1);
    no_errors(1);
    w_free(1);
}

/* S1-A A1a part 2, piece 3 (node.h, sign_env): a member's ready reaches the envelope hook with the slot's pair,
 * its kind and scope and the records before 240, and what the hook signed is the ready the host takes; a refusal
 * makes no ready; the factory key is never asked for, and the host's envelopes reach it with host 1. */
typedef struct { int mode, calls, ready_calls, host_calls; uint32_t epoch, index; uint8_t scope[32]; } w_env_t;
static w_env_t WENV;

static int w_sign_env(void *ctx, int host, uint32_t epoch, uint32_t index, uint16_t kind, const uint8_t scope[32],
                      const uint8_t *records, size_t len, uint8_t sig[64])
{
    uint8_t d[32];
    WENV.calls++;
    if (host) { WENV.host_calls++; return -1; }
    if (kind != GZ_KIND_READY) return -1;
    WENV.ready_calls++;
    WENV.epoch = epoch;
    WENV.index = index;
    memcpy(WENV.scope, scope, 32);
    if (WENV.mode == 0) return 0;
    gz_rmsg_hash(kind, scope, records, len, d);   /* the signer's own hash (messages.md 4.3) */
    return w_sign(ctx, host, epoch, index, d, sig);
}

static void test_sign_env_ready(void)
{
    terms_t t, t2;
    uint8_t sig[64];
    w_reset();
    memset(&WENV, 0, sizeof WENV);
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AT_JOIN, GZ_TEST_SIGN_FUNDING);   /* readies only on the command */
    N[0].n->cfg.crypto.sign_env = w_sign_env;   /* the node's own copy of its config (taken at its init) */
    N[1].n->cfg.crypto.sign_env = w_sign_env;
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3120);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    CHECK(WENV.ready_calls == 0);                                  /* no ready before the command */
    slot_t *m = slot(1, &t);
    CHECK(m && m->lobby.m.joined && member_ready(1, &t) == 0);
    if (!m) { w_free(1); return; }
    /* the ready: through the hook, with the slot's pair, and taken by the host */
    WENV.mode = 1;
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 1) == 200);
    w_run(2000, 100);
    m = slot(1, &t);
    CHECK(m && member_ready(1, &t) == 1 && WENV.ready_calls >= 1 && WENV.epoch == m->key_epoch &&
          WENV.index == m->key_index && memcmp(WENV.scope, t.scope, 32) == 0);
    {
        slot_t *h = slot(0, &t);
        int ready = 0;
        for (uint16_t k = 0; h && k < h->lobby.h.n_seats; k++) ready += h->lobby.h.seats[k].ready_len != 0;   /* the ready it took and saved */
        CHECK(ready == 1);
    }
    /* the factory key: refused by the node, the hook never asked */
    {
        int calls = WENV.calls;
        CHECK(m && m->lobby.m.crypto.sign_env(m->lobby.m.crypto.ctx, GZ_LOBBY_KEY_FACTORY, GZ_KIND_READY, t.scope,
                                              t.scope, 32, sig) == 0 && WENV.calls == calls);
    }
    /* a refused ready in a second lobby: no ready */
    WENV.mode = 0;
    make_terms(&t2, 4, 3, 3121);
    CHECK(host_open(&t2, 0) == 200 && member_join(1, &t2) == 200);
    w_run(3000, 100);
    {
        int before = WENV.ready_calls;
        scope_cmd(1, GZ_CMD_LOBBY_READY, &t2, 1);
        w_run(2000, 100);
        CHECK(WENV.ready_calls > before && member_ready(1, &t2) == 0);
    }
    /* the host's slot: its host key reaches the hook with host 1 (here -1: its hash through sign); never a
     * contribution or factory key */
    {
        slot_t *h = slot(0, &t);
        int calls = WENV.calls, hc = WENV.host_calls;
        CHECK(h && h->lobby.h.crypto.sign_env(h->lobby.h.crypto.ctx, GZ_LOBBY_KEY_HOST, 30, t.scope, t.scope, 32,
                                              sig) == -1 && WENV.host_calls == hc + 1);
        CHECK(h && h->lobby.h.crypto.sign_env(h->lobby.h.crypto.ctx, GZ_LOBBY_KEY_CONTRIBUTION, 30, t.scope, t.scope,
                                              32, sig) == 0 && WENV.calls == calls + 1);
        CHECK(h && h->lobby.h.crypto.sign_env(h->lobby.h.crypto.ctx, GZ_LOBBY_KEY_FACTORY, 30, t.scope, t.scope, 32,
                                              sig) == 0 && WENV.calls == calls + 1);
        /* a member's host key: refused, the hook never asked */
        CHECK(m && m->lobby.m.crypto.sign_env(m->lobby.m.crypto.ctx, GZ_LOBBY_KEY_HOST, 30, t.scope, t.scope, 32,
                                              sig) == 0 && WENV.calls == calls + 1);
    }
    w_free(1);
}

/* The left-out slot of node `n` for `t`'s scope (stale or keys away); NULL if none. */
static slot_t *left_out(int n, const terms_t *t)
{
    for (int i = 0; i < GZ_NODE_MAX_SLOTS; i++)
        if (N[n].n->slots[i].state == SLOT_LEFT_OUT && memcmp(N[n].n->slots[i].scope, t->scope, 32) == 0)
            return &N[n].n->slots[i];
    return NULL;
}

/* BD2 and review A of PR 95, M1 (messages.md test 64): after a restore from the words the node has a new
 * epoch, and a seat of the old one is stale. It is never resumed: nothing is connected, derived or sent
 * for it, leave included; the person is told. Joining again is a new slot with a new pair of the current
 * epoch (a new contribution key, so BD1 at the host sees a new seat), and the old slot is closed in that
 * batch, so a later start loads both. */
static void test_k1_stale_epoch(void)
{
    terms_t t;
    uint8_t oldc[33];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 4, 3120);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(4000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && member_ready(1, &t) == 1 && h_records_of(&N[1], GZ_REC_SEAT_KEY) == 1 && host_ready(&t) == 2);
    if (!s) { w_free(2); return; }
    uint32_t e0 = s->key_epoch;
    memcpy(oldc, s->lobby.m.ckey, 33);
    /* a restore from the words: a new epoch */
    N[1].restored = 1;
    size_t log0 = N[1].n_log, sent0 = NSENT;
    int pub0 = NPUB[1], signs0 = SIGNS[1];
    CHECK(w_restart(1) == GZ_OK);
    N[1].restored = 0;
    CHECK(N[1].n->np.epoch != e0);
    w_run(4000, 100);
    CHECK(slot(1, &t) == NULL && left_out(1, &t) != NULL);           /* never resumed */
    CHECK(said(1, log0, "why=stale_epoch") >= 1);                    /* the person is told */
    CHECK(sent_count(1, sent0, GZ_KIND_JOIN) == 0 && sent_count(1, sent0, GZ_KIND_READY) == 0 &&
          sent_count(1, sent0, GZ_KIND_LEAVE) == 0 && sent_count(1, sent0, GZ_KIND_HELLO) == 0);
    {
        int connects = 0;
        for (size_t k = log0; k < N[1].n_log; k++) connects += N[1].log[k].a.kind == GZ_ACTION_CONNECT;
        CHECK(connects == 0);
    }
    /* no factory key under e0, and nothing signed (the contribution key's public key is still read back at
     * load, to check seat_key's binding, before the epoch is known to be old) */
    CHECK(left_out(1, &t) && pubs_at(1, pub0, e0, left_out(1, &t)->key_index + 1) == 0 && SIGNS[1] == signs0);
    /* not even its contribution public key: a member slot of a restored journal is stale before its engine
     * is made (review A of #115, H1) */
    CHECK(left_out(1, &t) && pubs_at(1, pub0, e0, left_out(1, &t)->key_index) == 0);
    /* leave: nothing is sent for the stale seat */
    sent0 = NSENT;
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t, 0) != 200);
    w_run(1000, 100);
    CHECK(sent_count(1, sent0, GZ_KIND_LEAVE) == 0);
    /* joining again: a new slot, a new pair of the current epoch; the old slot closes only now, as given up
     * (state 6, reason stale epoch), and no longer counts as left out (review A of #98, L1 and L2) */
    uint32_t skipped = N[1].n->np.skipped_slots;
    CHECK(member_join(1, &t) == 200);
    {
        const gz_record_t *r = last_rec(1, GZ_RECORD_SLOT_CLOSED);
        gz_bytes_t b, v;
        CHECK(r != NULL);
        if (r) {
            b.data = r->bytes.data; b.len = r->bytes.len;
            CHECK(gz_rec_find(b, 4, &v) == 1 && v.len == 1 && v.data[0] == GZ_LOBBY_CANCELLED);
            CHECK(gz_rec_find(b, 6, &v) == 1 && v.len == 2 && gz_get_u16(v.data) == 0x0bd2);   /* stale epoch */
        }
        CHECK(N[1].n->np.skipped_slots + 1 == skipped);
    }
    w_run(4000, 100);
    s = slot(1, &t);
    CHECK(s && left_out(1, &t) == NULL && s->key_epoch == N[1].n->np.epoch && memcmp(s->lobby.m.ckey, oldc, 33) != 0);
    /* the host sees a new seat, Ready; the old one stays Ready there, since the stale member sends nothing
     * for it, not even a leave (BD2) */
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 3);
    /* a later start loads the closed old slot and the new one */
    CHECK(w_restart(1) == GZ_OK);
    w_run(3000, 100);
    s = slot(1, &t);
    CHECK(s && left_out(1, &t) == NULL && s->key_epoch == N[1].n->np.epoch && memcmp(s->lobby.m.ckey, oldc, 33) != 0);
    no_errors(2);
    w_free(2);
}

/* BD5 (messages.md 6.4, test 61; review B of PR 95): the factory key the signing engine is given is compared
 * with seat_key. With another seed or passphrase than at the first ready the hook gives no factory key (the
 * engine then aborts with reason 12 before any nonce, and the lobby keeps the seat); with the right one, it
 * does. The contribution key alone is unaffected. */
static void test_k1_bd5_mismatch(void)
{
    terms_t t;
    uint8_t d[32];
    secp256k1_keypair f, kc;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3130);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && N[1].n->sign_on && s->lobby.m.seat_key_saved && member_ready(1, &t) == 1);
    if (!s) { w_free(1); return; }
    gz_terms_current_digest(t.current, t.cn, d);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);             /* the seat's own key */
    SECRET_SKEW[1] = 1;
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0);             /* another key: refused */
    CHECK(gz_sg_keys(N[1].n, t.scope, d, NULL, &kc) == 1);           /* the contribution key alone: given */
    SECRET_SKEW[1] = 0;
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1 && slot(1, &t) == s && s->lobby.m.joined);
    no_errors(1);
    w_free(1);
}

/* The zero-balance gate on the composite's path (safety-rule.md 12; zbgate.c). REQUIRED TEST
 * (tools/check-zero-balance-gate.py): test_zero_balance_gate_composite stays. A member's acked round holding
 * a real INTERIM tree: every credit is refused, a balance already held fails closed, zero passes; the
 * profile is derived from the round's held items on each call (a struct hint changes nothing); a round
 * that is not held (another lobby, outpoint or state, the work space busy, or gone after a restart)
 * gives UNKNOWN and is refused. A design-2-shaped tree is still refused here: the composite holds no
 * payouts before #508, so nothing is design 2 yet (fail closed). */
static void zb_keys(uint32_t n, gz_tree_participant_t *parts, uint8_t (*keys)[33])
{
    /* public keys only, from the tests' labelled keys (no secret is used here) */
    for (uint32_t i = 0; i <= n; i++) {
        lt_key_t k;
        char label[48];
        snprintf(label, sizeof label, "zero-balance gate participant %u", i);
        lt_key(&k, label);
        memcpy(parts[i].factory_key, k.pub, 33);
        if (i) memcpy(keys[i - 1], parts[i].factory_key, 33);
    }
}

/* The tree of 4 members at end height E into r's items, as signslot.c's sg_def holds them. */
static int zb_round_of(gz_sign_round_t *r, const gz_tree_crypto_t *cr, gz_tree_t *t, const uint8_t scope[32], uint32_t E,
                       int design2)
{
    static const uint8_t levels[1] = {3};
    uint8_t keys[4][33];
    gz_tree_build_in_t bi;
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->me = 2;
    r->id[0] = 0x2b;
    memcpy(r->def.outer_digest, scope, 32);
    r->def.n_participants = 5;
    zb_keys(4, r->def.participants, keys);
    memset(r->def.funding_txid, 0x3c, 32);
    r->def.funding_vout = 1;
    r->def.end_height = E;
    memset(&bi, 0, sizeof bi);
    uint8_t depths[4], D = 0;
    uint64_t need = 0;
    if (!gz_tree_split(levels, 1, 4, depths) || !gz_tree_requirement(levels, 1, 4, 100000, 100, &need)) return 0;
    for (int i = 0; i < 4; i++) if (depths[i] > D) D = depths[i];
    bi.levels = levels; bi.n_levels = 1; bi.fixed_levels = D; bi.n_members = 4;
    bi.host_key = r->def.participants[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])keys;
    bi.end_height = E; bi.tree_feerate = 100; bi.lstock_csv = 144;
    memcpy(bi.funding_txid, r->def.funding_txid, 32);
    bi.funding_vout = 1;
    bi.funding_amount = need;
    if (gz_tree_build(&bi, cr, t) != GZ_TREE_B_OK || t->n_nodes > GZ_SIGN_MAX_ITEMS) return 0;
    if (design2) {   /* key path only (E = 0), nSequence 1 everywhere, relinked */
        for (uint16_t i = 0; i < t->n_nodes; i++) {
            gz_tree_node_t *nd = &t->node[i];
            nd->tx[42] = 1; nd->tx[43] = nd->tx[44] = nd->tx[45] = 0;
            if (nd->parent >= 0) memcpy(nd->tx + 5, t->node[nd->parent].txid, 32);
            gz_tx_txid(nd->tx, nd->tx_len, nd->txid);
        }
    }
    r->def.n_tiers = 1;
    r->def.n_items = t->n_nodes;
    for (uint16_t i = 0; i < t->n_nodes; i++) {
        const gz_tree_node_t *nd = &t->node[i];
        gz_sign_item_t *it = &r->def.items[i];
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle;
        memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        it->signers[0] = 0;
        for (uint16_t k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        if (!gz_sign_item_set_tx(&r->def, i, nd->tx, nd->tx_len)) return 0;
    }
    return 1;
}

static void test_zero_balance_gate_composite(void)
{
    static gz_tree_t T;
    gz_tree_crypto_t cr;
    gz_tree_profile_t p;
    gz_outpoint_t fo, other;
    uint8_t scope[32], scope2[32];
    w_reset();
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    CHECK(w_start(1) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->sign && c->sg_tree);
    if (!c->sign_on || !c->sign) abort();   /* no engine: nothing below can run; a failure, loudly */
    gz_tree_secp_crypto(TCTX, &cr);
    c->cfg.tree_crypto = &cr;
    memset(scope, 0x71, 32);
    memset(scope2, 0x72, 32);
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    CHECK(zb_round_of(r, &cr, &T, scope, 1180, 0));
    memcpy(fo.txid, r->def.funding_txid, 32);
    fo.vout = 1;
    other = fo;
    other.vout = 0;
    /* INTERIM: any credit refused, a balance held fails closed, zero passes */
    p = GZ_PROFILE_DESIGN2;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 100000, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
    CHECK(gz_c_zb_credit(c, scope, &fo, 100000, 100000, &p) == GZ_ZB_GATE_FAILED && p == GZ_PROFILE_INTERIM);
    CHECK(gz_c_zb_credit(c, scope, &fo, 100000, 0, NULL) == GZ_ZB_GATE_FAILED);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
    r->state = GZ_SIGN_ROUND_LIVE;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
    /* the work space holds the derivation's tree, not a hint: the round's bytes decide */
    T.node[1].cltv = 0;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
    /* a round not held as acked or live, another lobby, another outpoint: UNKNOWN, refused */
    static const uint8_t not_held[] = {GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_ABANDONED,
                                       GZ_SIGN_ROUND_DEAD, GZ_SIGN_ROUND_FREE};
    for (size_t k = 0; k < sizeof not_held; k++) {
        r->state = not_held[k];
        CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    }
    r->state = GZ_SIGN_ROUND_COMPLETE;
    CHECK(gz_c_zb_credit(c, scope2, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, scope, &other, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    other = fo; other.txid[31] ^= 1;
    CHECK(gz_c_zb_credit(c, scope, &other, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
    CHECK(gz_c_zb_credit(NULL, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, NULL, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, scope, NULL, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    /* the signing engine busy (its work space in use) or no crypto: refused, the work space untouched */
    c->busy[ENG_SIGN] = 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    c->busy[ENG_SIGN] = 0;
    c->cfg.tree_crypto = NULL;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    c->cfg.tree_crypto = &cr;
    c->sign_on = 0;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    c->sign_on = 1;
    /* a host is never credited through this gate */
    c->cfg.host = 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    c->cfg.host = 0;
    /* items that are no tree: signers not the host and a run of members; a changed byte; no items */
    r->def.items[2].signers[0] = 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.items[2].signers[0] = 0;
    r->def.items[0].signers[2] = (uint8_t)(r->def.items[0].signers[2] + 1);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.items[0].signers[2] = (uint8_t)(r->def.items[0].signers[2] - 1);
    r->def.items[2].signers[1] = 0;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.items[2].signers[1] = 1;
    r->def.items[2].n_signers = 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.items[2].n_signers = 2;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
    r->def.items[2].tx_len = GZ_TREE_MAX_TX + 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.items[2].tx_len = T.node[2].tx_len;
    gz_sign_item_txw(&r->def, 3)[10] ^= 1;   /* its outpoint names no item */
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    gz_sign_item_txw(&r->def, 3)[10] ^= 1;
    gz_sign_item_txw(&r->def, 1)[4] = 0;   /* no input: does not parse */
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    gz_sign_item_txw(&r->def, 1)[4] = 1;
    r->def.n_items = 0;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.n_items = T.n_nodes;
    r->def.n_participants = 1;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    r->def.n_participants = 5;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_INTERIM);
    /* two held rounds on one funding output (a stale acked one and the live one): neither is taken, UNKNOWN;
     * the other freed, this one again */
    {
        static gz_sign_round_t saved;
        gz_sign_round_t *r2 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
        saved = *r2;
        *r2 = *r;
        r2->state = GZ_SIGN_ROUND_LIVE;
        CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
        CHECK(gz_c_zb_credit(c, scope, &fo, 100000, 100000, &p) == GZ_ZB_GATE_FAILED && p == GZ_PROFILE_UNKNOWN);
        r2->def.funding_vout ^= 1;   /* another funding output: one round again */
        CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
        r2->def.funding_vout ^= 1;
        r2->def.outer_digest[0] ^= 1;   /* another lobby */
        CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
        r2->def.outer_digest[0] ^= 1;
        r2->state = GZ_SIGN_ROUND_ABANDONED;
        CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
        *r2 = saved;
    }
    /* a design-2-shaped tree: no payouts held in the composite yet, so not design 2, refused */
    CHECK(zb_round_of(r, &cr, &T, scope, 0, 1));
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_UNKNOWN);
    /* after a restart the gate holds only what the start rebuilt from storage: this round was never
     * saved, so nothing is derived from memory of it, and a credit is refused */
    CHECK(zb_round_of(r, &cr, &T, scope, 1180, 0));
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 0, &p) == GZ_ZB_OK && p == GZ_PROFILE_INTERIM);
    memset(r, 0, sizeof *r);
    CHECK(w_restart(1) == GZ_OK);
    c = N[1].n;
    c->cfg.tree_crypto = &cr;
    CHECK(gz_c_zb_credit(c, scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    no_errors(1);
    w_free(1);
}

/* ---- B9-2 (docs/notes/d2-open.md 3.2, "zbgate.c reads a design-2 round"; safety-rule.md 12, the B0-3 gate
 * condition): the gate on a member's held design-2 round. Member 1 readies in a term-40 lobby (its payout script
 * from its allocator); its held round is the design-2 proposal gz_tree_d2_propose builds for that lobby, its items
 * the tree's then the payouts' (G1), as signslot.c's sg_def holds them, the member's own items' finals held. The
 * gate splits the items by the tree's size by the rules and answers DESIGN2 only while every byte is the rules',
 * the payout script is the member's own, and the kickoff payout of its own leaf is held fully signed. */
static gz_tree_t ZD_T;
static gz_payouts_t ZD_PS;
static uint8_t ZD_REC44[4 + 255 * 43], ZD_BUF[GZ_PAYOUT_TX_MAX], ZD_FTX[96];

static size_t zd_items(gz_sign_round_t *r, const uint8_t (*scripts)[34])
{
    size_t n = 0;
    for (uint16_t i = 0; i < ZD_T.n_nodes; i++, n++) {
        const gz_tree_node_t *nd = &ZD_T.node[i];
        gz_sign_item_t *it = &r->def.items[n];
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = nd->has_merkle;
        memcpy(it->merkle_root, nd->merkle, 32);
        it->n_signers = (uint8_t)(1u + nd->count);
        it->signers[0] = 0;
        for (uint16_t k = 0; k < nd->count; k++) it->signers[1 + k] = (uint8_t)(1u + nd->first + k);
        it->spent_amount = nd->spent_amount;
        memcpy(it->spent_script, nd->spent_script, 34);
        if (!gz_sign_item_set_tx(&r->def, (uint16_t)n, nd->tx, nd->tx_len)) return 0;
    }
    for (uint16_t j = 0; j < ZD_PS.n; j++, n++) {
        const gz_payout_t *q = &ZD_PS.p[j];
        gz_sign_item_t *it = &r->def.items[n];
        uint8_t txid[32], sh[32];
        size_t len = 0;
        if (gz_payout_tx(&ZD_PS, q, scripts, ZD_BUF, sizeof ZD_BUF, &len, txid, sh) != GZ_PAYOUT_OK || len > GZ_SIGN_MAX_TX)
            return 0;
        it->mode = GZ_SIGN_MODE_KEYPATH;
        it->has_merkle_root = q->has_merkle;
        memcpy(it->merkle_root, q->merkle, 32);
        it->n_signers = (uint8_t)(1u + q->count);
        it->signers[0] = 0;
        for (uint16_t k = 0; k < q->count; k++) it->signers[1 + k] = (uint8_t)(1u + q->first + k);
        it->spent_amount = q->spent_amount;
        memcpy(it->spent_script, q->spent_script, 34);
        if (!gz_sign_item_set_tx(&r->def, (uint16_t)n, ZD_BUF, len)) return 0;
    }
    return n;
}

/* The member's channel_index reservation for t's scope, or NULL. */
static const chp_idx_t *zd_reserved(const gz_node_t *c, const uint8_t scope[32])
{
    const chp_idx_t *f = NULL;
    for (uint32_t i = 0; c->chp && i < CHP_IDX_MAX; i++)
        if (c->chp->idx[i].used && !memcmp(c->chp->idx[i].scope, scope, 32) && !c->chp->idx[i].refused) f = &c->chp->idx[i];
    return f;
}

/* Every item's final signature: its signers' MuSig2 signature, under exactly the key it spends. */
static void zd_sign(gz_sign_round_t *r, const uint8_t (*scripts)[34])
{
    uint8_t out[32], txid[32], sh[32];
    size_t len;
    for (uint16_t i = 0; i < r->def.n_items; i++) {
        const gz_sign_item_t *it = &r->def.items[i];
        uint32_t idx[GZ_SIGN_MAX_SIGNERS];
        const uint8_t *msg = i < ZD_T.n_nodes ? ZD_T.node[i].sighash : sh;
        for (uint8_t k = 0; k < it->n_signers; k++) idx[k] = it->signers[k];
        if (i >= ZD_T.n_nodes)
            CHECK(gz_payout_tx(&ZD_PS, &ZD_PS.p[i - ZD_T.n_nodes], scripts, ZD_BUF, sizeof ZD_BUF, &len, txid, sh) ==
                  GZ_PAYOUT_OK);
        CHECK(d2s_sign(TCTX, idx, it->n_signers, it->has_merkle_root ? it->merkle_root : NULL, msg, r->final_sig[i], out));
        CHECK(memcmp(out, it->spent_script + 2, 32) == 0);
    }
}

/* The node's hooks on the held round r: held (payouts_held), reserve (R3). */
static size_t zd_held(gz_node_t *c, const gz_sign_round_t *r, gz_record_t *recs)
{
    return c->sign->cfg.held(c->sign->cfg.hook_ctx, r, recs, 4);
}
static int zd_reserve(gz_node_t *c, const gz_sign_round_t *r, size_t *n_actions)   /* n_actions: its saves */
{
    gz_action_list_t al;
    int rv;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    rv = c->sign->cfg.reserve(c->sign->cfg.hook_ctx, r, &al);
    *n_actions = 0;   /* the saves (a refusal's line is a notice, not a save) */
    for (size_t k = 0; k < al.count; k++) *n_actions += al.slots[k].kind == GZ_ACTION_SAVE;
    return rv;
}

/* B9b TH-3 at the start (review A and B of #349, M-1): the channel part's start pass (chp_resume through its
 * engine ops: the reservations told to the signer, every reservation's round held again, then the binds) run on
 * c as a start runs it, the signing engine holding the rounds the test set. Its lines, one per row, in ZD_LINES. */
static char ZD_LINES[4096];
static gz_status_t zd_start(gz_node_t *c)
{
    gz_action_list_t al;
    gz_status_t st;
    int more = 0;
    size_t n = 0;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    st = gz_chp_ops()->resume(c, &al, &more);
    ZD_LINES[0] = 0;
    for (size_t k = 0; k < al.count; k++) {
        char t[200];
        if (al.slots[k].kind != GZ_ACTION_NOTIFY || al.slots[k].u.notify.code != GZ_NOTIFY_LOG) continue;
        h_text(al.slots[k].u.notify.bytes, 0, t, sizeof t);
        n += (size_t)snprintf(ZD_LINES + n, sizeof ZD_LINES - n, "%s\n", t);
        if (n >= sizeof ZD_LINES) n = sizeof ZD_LINES - 1;
    }
    return st == GZ_OK && !more ? GZ_OK : GZ_ERR_FAILED;
}
/* A line of the last zd_start that starts with `head` and holds `tail`. */
static int zd_line(const char *head, const char *tail)
{
    for (const char *l = ZD_LINES; *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        char t[200];
        snprintf(t, sizeof t, "%.*s", (int)(len < sizeof t ? len : sizeof t - 1), l);
        if (!strncmp(t, head, strlen(head)) && strstr(t, tail)) return 1;
        l += len + (e ? 1 : 0);
    }
    return 0;
}

/* Member 1's node, its round naming it at position `seat` (1 to 3): its payout script is record 64's
 * seat - 1, the other two another's. Every item's final signature is the real MuSig2 one of its signers
 * (signer/tests/d2_sign.h), so the held hook's checks (gz_xe_held_make) run on real bytes. */
/* B9c (chan_terms.h): the same world and round, handed to a test of the channel's terms: the host too has the
 * engine and a channel port, and both hold the round. Set: zd_gate_at makes the world, calls it and ends. */
typedef struct {
    uint32_t seat;
    const uint8_t *scope;
    gz_sign_round_t *r;             /* the member's, in its engine's last place */
    int leaf;
    const gz_tree_params_t *prm;
    gz_tree_proposal_t *pr;         /* what the round was built from, for its lobby's next attempt (chan_opening.h) */
    gz_tree_d2_host_in_t *di;
    gz_rmsg_propose_in_t *in;
    const uint8_t (*scripts)[34];
} ct_world_t;
static void (*CT_BODY)(const ct_world_t *w);
static void (*CT_BEFORE_JOIN)(void);   /* what member 1's person sets before the lobby is joined */

/* The solo tree (terms.md 4.2b; channel.md CN-1a), for chan_solo.h: the same world with the round's proposal a
 * solo-tree one, built by hand from the tree library's solo builder as signer/tests/test_signer_hold.c does (no host
 * proposes record 54 before the switch): record 54 = 1, no 52, no 56, the tree in ZD_T and its payouts in ZD_PS. */
static int ZD_SOLO;
/* Payments on (chan_pay_on.h): node 3, which op_rounds seats at 3 when node 1 is at 2, is a whole node too. */
static int ZD_TWO;
#define ZD_SOLO_E 5000u
static uint8_t ZD_SOLO_KEYS[3][33];

static void zd_solo_propose(gz_tree_proposal_t *pr, const gz_tree_params_t *prm, const gz_tree_crypto_t *cr,
                            const gz_tree_participant_t *parts, const uint8_t (*scripts)[34], const gz_terms_outer_t *o)
{
    gz_tree_build_in_t bi;
    uint8_t internal[32], q[32], txid[32], sh[32];
    size_t len = 0;
    int32_t at = -1;
    for (uint32_t m = 0; m < 3; m++) memcpy(ZD_SOLO_KEYS[m], parts[m + 1].factory_key, 33);
    CHECK(cr->agg_tweak(cr->ctx, parts[0].factory_key, (const uint8_t(*)[33])ZD_SOLO_KEYS, 3, NULL, internal, q));
    memcpy(pr->funding_script + 2, q, 32);
    pr->funding_amount = prm->funding_amount;
    pr->lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    pr->end_height = ZD_SOLO_E;
    pr->tree_anchors = 1;
    pr->tree_feerate = o->tree_feerate;
    pr->fixed_levels = prm->D;
    pr->k = 1;
    pr->layer_step = GZ_TREE_SLICE1_STEP;
    pr->layer_states = GZ_TREE_SLICE1_STATES;
    pr->payout_scripts = scripts;
    pr->n_payout_scripts = 3;
    pr->has_leaf_form = 1;
    pr->leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_solo_records(pr) == GZ_CHK_OK);
    memset(&bi, 0, sizeof bi);
    bi.profile = GZ_TREE_PROFILE_D2;
    bi.levels = prm->levels;
    bi.n_levels = prm->n_levels;
    bi.fixed_levels = pr->fixed_levels;
    bi.n_members = 3;
    bi.host_key = parts[0].factory_key;
    bi.member_keys = (const uint8_t(*)[33])ZD_SOLO_KEYS;
    bi.tree_feerate = pr->tree_feerate;
    bi.lstock_csv = pr->lstock_delay;
    memcpy(bi.funding_txid, pr->funding_txid, 32);
    bi.funding_vout = pr->funding_vout;
    bi.funding_amount = pr->funding_amount;
    memcpy(bi.funding_script, pr->funding_script, 34);
    bi.spare_rule = GZ_TREE_SPARE_RULE_0;
    bi.capacity = prm->capacity;
    bi.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    CHECK(gz_tree_build(&bi, cr, &ZD_T) == GZ_TREE_B_OK && ZD_T.leaf_form == GZ_TREE_LEAF_FORM_SOLO);
    CHECK(gz_tree_solo_tree_check(&ZD_T, &bi, cr, &at) == GZ_CHK_OK);
    CHECK(gz_tree_payouts(&ZD_T, pr->end_height, pr->tree_feerate, &ZD_PS) == GZ_PAYOUT_OK);
    CHECK(gz_payout_tx(&ZD_PS, &ZD_PS.p[0], scripts, ZD_BUF, sizeof ZD_BUF, &len, txid, sh) == GZ_PAYOUT_OK);
    pr->distribution_len = gz_tree_record44(ZD_BUF, len, ZD_REC44, sizeof ZD_REC44);
    CHECK(pr->distribution_len > 0);
    pr->distribution = ZD_REC44;
    pr->has_distribution = 1;
    pr->n_tiers = 1;
    pr->tier_sizes[0] = (uint32_t)ZD_T.n_nodes + ZD_PS.n;
}

/* 1: the funding transaction is one (verstart.h), so that a funding engine takes the factory; else bytes and an id made up. */
static int ZD_REAL;
static uint8_t ZD_RTX[94];
static void zd_real_tx(gz_tree_proposal_t *pr)
{
    uint8_t *p = ZD_RTX;
    memset(ZD_RTX, 0, sizeof ZD_RTX);
    p[0] = 2; p += 4;
    *p++ = 1; memset(p, 0x6a, 32); p += 37; memset(p, 0xff, 4); p += 4;
    *p++ = 1; for (int k = 0; k < 8; k++) *p++ = (uint8_t)(pr->funding_amount >> (8 * k));
    *p++ = 34; memcpy(p, pr->funding_script, 34); p += 34 + 4;
    CHECK((size_t)(p - ZD_RTX) == sizeof ZD_RTX);
    pr->funding_tx = ZD_RTX;
    pr->funding_tx_len = sizeof ZD_RTX;
    gz_tx_txid(ZD_RTX, sizeof ZD_RTX, pr->funding_txid);
}

static void zd_gate_at(uint32_t seat)
{
    terms_t t;
    gz_tree_crypto_t cr;
    gz_tree_profile_t p;
    gz_tree_params_t prm;
    gz_tree_proposal_t pr;
    gz_tree_d2_host_in_t di;
    gz_rmsg_propose_in_t in;
    gz_tree_participant_t parts[4];
    gz_record_t recs[4];
    uint8_t scripts[3][34], id[32], check[32], rnd[32], sig[64], txid[32], sh[32];
    gz_outpoint_t fo;
    size_t len = 0, na = 0;
    int kick = -1, leaf;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    PAYN[1] = 3;   /* member 1's wallet gave receive addresses 0 to 2 before: a payout index lost is seen */
    W_PAYOUT = 1;
    FC_ON[1] = 2;
    ZD_IDX_REFUSE = 0;
    if (CT_BODY) {
        FC_ON[0] = FC_ON[1] = 3;
        FC_ON[3] = ZD_TWO ? 3 : 0;
        w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        FC_ON[0] = 0;
    } else {
        w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    }
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    if (ZD_TWO) w_node_engine(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    else w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    FC_ON[1] = FC_ON[3] = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 4300 + seat);
    W_TREE_DESIGN = 0;
    CHECK(host_open(&t, 0) == 200);
    if (CT_BODY && CT_BEFORE_JOIN) CT_BEFORE_JOIN();
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    gz_node_t *c = N[1].n;
    slot_t *s = slot(1, &t);
    CHECK(s && c->sign_on && c->sg_d2 && c->chp && s->lobby.m.have_terms && s->lobby.m.payout_records == 1);
    if (!s || !c->sign_on || !c->sg_d2 || !c->chp) abort();
    gz_tree_secp_crypto(TCTX, &cr);
    c->cfg.tree_crypto = &cr;
    /* the proposal: participant 0 the host, 1 to 3 the members; member `seat` this node, with its own script.
     * Every byte set (B9b: the proposal handed to the hold port is compared byte for byte, under valgrind too) */
    memset(parts, 0, sizeof parts);
    for (uint32_t i = 0; i < 4; i++) CHECK(d2s_pub(TCTX, i, parts[i].factory_key));
    {   /* each member's contribution key, by which a round's participant is its lobby seat (chanterms.c) */
        lt_key_t hk;
        int other = 2;
        whost(&hk);
        memcpy(parts[0].contribution_key, hk.pub, 33);
        for (uint32_t i = 1; i <= 3; i++) {
            const int n = i == seat ? 1 : other++;
            const slot_t *o = slot(n, &t);
            CHECK(o != NULL);
            if (o) memcpy(parts[i].contribution_key, o->lobby.m.ckey, 33);
        }
    }
    for (uint32_t m = 0; m < 3; m++) {
        if (m == seat - 1) { memcpy(scripts[m], s->lobby.m.payout_script, 34); continue; }
        if (ZD_TWO && m == 2) { memcpy(scripts[m], slot(3, &t)->lobby.m.payout_script, 34); continue; }
        scripts[m][0] = 0x51; scripts[m][1] = 0x20;
        memcpy(scripts[m] + 2, parts[m + 1].factory_key + 1, 32);
    }
    /* a new design-2 proposal is spare rule 1 (B0-3): T1 at 3 members, R1(root) = 305,200 (terms.md 12 test 24) */
    if (ZD_SOLO) CHECK(gz_tree_params_solo(&s->lobby.m.terms, 3, &prm) == GZ_TREE_P_OK);
    else CHECK(gz_tree_params_rule(&s->lobby.m.terms, 3, GZ_TREE_PROFILE_D2, GZ_TREE_SPARE_RULE_1, &prm) == GZ_TREE_P_OK);
    memset(&pr, 0, sizeof pr);
    pr.purpose = 1;
    pr.participants = parts;
    pr.n_participants = 4;
    for (size_t k = 0; k < sizeof ZD_FTX; k++) ZD_FTX[k] = (uint8_t)k;
    pr.funding_tx = ZD_FTX; pr.funding_tx_len = sizeof ZD_FTX;
    memset(pr.funding_txid, 0x3d, 32);
again:
    pr.funding_vout = 0;
    pr.funding_amount = prm.funding_amount;
    pr.funding_script[0] = 0x51; pr.funding_script[1] = 0x20;
    memset(pr.funding_script + 2, 0x5a, 32);
    pr.funding_script_len = 34;
    pr.nonces_due_ms = pr.sigs_due_ms = 60000;
    memset(&di, 0, sizeof di);
    di.outer = &s->lobby.m.terms;
    di.tip = 1000;
    di.consts = gz_exit_signet();
    di.funding_deadline_blocks = 36;
    di.payout_scripts = (const uint8_t(*)[34])scripts;
    di.crypto = &cr;
    di.tree = &ZD_T;
    di.payouts = &ZD_PS;
    di.rec44 = ZD_REC44; di.rec44_cap = sizeof ZD_REC44;
    di.buf = ZD_BUF; di.buf_cap = sizeof ZD_BUF;
    if (ZD_SOLO) zd_solo_propose(&pr, &prm, &cr, parts, (const uint8_t(*)[34])scripts, &s->lobby.m.terms);
    else CHECK(gz_tree_d2_propose(&di, &pr) == GZ_D2H_OK);
    if (ZD_REAL == 1) {   /* the transaction of that output; the tree again, over its id */
        zd_real_tx(&pr);
        ZD_REAL = 2;
        goto again;
    }
    if (ZD_REAL) ZD_REAL = 1;
    /* the held round, as the member holds it once acked */
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    r->me = (uint8_t)seat;
    r->id[0] = 0x2d;
    memcpy(r->def.outer_digest, t.scope, 32);
    r->def.purpose = 1;
    r->def.n_participants = 4;
    memcpy(r->def.participants, parts, sizeof parts);
    memcpy(r->def.funding_txid, pr.funding_txid, 32);
    r->def.funding_vout = 0;
    r->def.funding_amount = pr.funding_amount;
    r->def.end_height = pr.end_height;
    r->def.design2 = 1;
    r->def.n_tiers = 1;
    r->def.n_items = (uint16_t)zd_items(r, (const uint8_t(*)[34])scripts);
    CHECK(r->def.n_items == ZD_T.n_nodes + ZD_PS.n && r->def.n_items <= GZ_SIGN_MAX_ITEMS);
    {
        size_t n = gz_rmsg_header(r->proposal, sizeof r->proposal, GZ_KIND_ROUND_PROPOSE, t.scope), k;
        gz_rmsg_wr_t w;
        memset(id, 0x11, 32); memset(check, 0x12, 32); memset(rnd, 0x13, 32); memset(sig, 0x14, 64);
        memset(&in, 0, sizeof in);
        in.round_id = id; in.check_id = check; in.host_random = rnd; in.p = &pr;
        in.distribution = pr.distribution; in.distribution_len = pr.distribution_len;
        k = n ? gz_rmsg_propose_encode(&in, r->proposal + n, sizeof r->proposal - n) : 0;
        CHECK(k > 0);
        gz_rmsg_wr_init(&w, r->proposal + n + k, sizeof r->proposal - n - k);
        gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
        CHECK(gz_rmsg_wr_ok(&w));
        r->proposal_len = (uint32_t)(n + k + w.n);
    }
    zd_sign(r, (const uint8_t(*)[34])scripts);
    /* the member's own items' finals, held */
    for (uint16_t i = 0; i < r->def.n_items; i++)
        for (uint8_t k = 1; k < r->def.items[i].n_signers; k++)
            if (r->def.items[i].signers[k] == r->me) r->have_final[i] = 1;
    /* the member's leaf, and the kickoff payout of it: a tree payout of one member on the leaf kickoff's output */
    leaf = ZD_T.leaf_state[seat - 1];
    if (ZD_SOLO) kick = 1;   /* no leaf and no kickoff: `leaf` is the member's last tree transaction (chan_solo.h) */
    else CHECK(ZD_T.node[leaf].kind == GZ_NODE_LEAF_STATE && ZD_T.node[leaf].first == seat - 1);
    for (uint16_t j = 0; j < ZD_PS.n && kick < 0; j++)
        if (ZD_PS.p[j].kind == GZ_PAYOUT_TREE && ZD_PS.p[j].node == ZD_T.node[leaf].parent && ZD_PS.p[j].vout == ZD_T.node[leaf].parent_vout)
            kick = (int)(ZD_T.n_nodes + j);
    if (!ZD_SOLO) CHECK(kick > 0 && ZD_PS.p[kick - ZD_T.n_nodes].first == seat - 1 && ZD_PS.p[kick - ZD_T.n_nodes].count == 1);
    if (kick <= 0) abort();
    if (CT_BODY) {
        const ct_world_t cw = {seat, t.scope, r, leaf, &prm, &pr, &di, &in, (const uint8_t(*)[34])scripts};
        N[0].n->cfg.tree_crypto = &cr;
        CT_BODY(&cw);
        memset(r, 0, sizeof *r);
        w_free(3);
        return;
    }

    /* ---- R3 (review A of #282, M-2): the reservation is the member's own leaf's channel, at its own depth */
    {
        const chp_idx_t *x;
        uint8_t cid[32];
        gz_tree_params_t pd;
        uint32_t was_epoch = s->key_epoch;
        CHECK(gz_tree_params_profile(&s->lobby.m.terms, 3, GZ_TREE_PROFILE_D2, &pd) == GZ_TREE_P_OK);
        gz_tx_txid(ZD_T.node[leaf].tx, ZD_T.node[leaf].tx_len, cid);
        /* review B of #282, L-1: at seat 2 the slot's keys are of a later epoch (a rotated slot), so the
         * reservation's epoch is proven, not 0 by chance */
        if (seat == 2) s->key_epoch = 3;
        /* B9b TH-3 (d2-open.md 7): the signer refuses the tree hold: refused before any reservation, nothing
         * saved (so no partial signature), the hold asked once and the signer's register never */
        memset(&ZD, 0, sizeof ZD);
        ZD.refuse = 1;
        /* kills b9b-hold-at-r3 and b9b-hold-signer */
        CHECK(zd_reserve(c, r, &na) == 0 && na == 0 && zd_reserved(c, t.scope) == NULL);
        CHECK(ZD.calls == 1 && ZD.index_at == 0);
        ZD.refuse = 0;
        /* the seat has no payout index (no record 64 of its own): no hold asked, refused */
        {
            uint8_t was = s->lobby.m.payout_records;
            s->lobby.m.payout_records = 0;
            /* kills b9b-hold-payout-records */
            CHECK(zd_reserve(c, r, &na) == 0 && na == 0 && zd_reserved(c, t.scope) == NULL && ZD.calls == 1);
            s->lobby.m.payout_records = was;
        }
        /* the signer refuses to record c: refused, nothing reserved */
        ZD_IDX_REFUSE = 1;
        CHECK(zd_reserve(c, r, &na) == 0 && zd_reserved(c, t.scope) == NULL);
        ZD_IDX_REFUSE = 0;
        memset(&ZD, 0, sizeof ZD);
        uint32_t was_pi = s->lobby.m.payout_index;
        s->lobby.m.payout_index = 0x4321;   /* a value no default gives: the seat's own is what is handed */
        CHECK(zd_reserve(c, r, &na) == 1 && na >= 1);
        s->lobby.m.payout_index = was_pi;
        /* the hold came first, then c was recorded; the signer was handed the round's inputs, never a tree:
         * the saved proposal, the lobby's outer and current records with their signatures as stored, the
         * round_id signed, the slot's pair and the seat's payout index */
        CHECK(ZD.calls == 1 && ZD.hold_at == 1 && ZD.index_at == 2);
        CHECK(!memcmp(ZD.scope, t.scope, 32) && !memcmp(ZD.round_id, r->id, 32));
        /* kills b9b-hold-payout-index, b9b-hold-current and b9b-hold-round */
        CHECK(ZD.epoch == s->key_epoch && ZD.key_index == s->key_index && ZD.payout_index == 0x4321);
        CHECK(ZD.propose_len == r->proposal_len && !memcmp(ZD.propose, r->proposal, r->proposal_len));
        CHECK(ZD.outer_len == s->lobby.m.outer_len && !memcmp(ZD.outer, s->lobby.m.outer, ZD.outer_len) &&
              !memcmp(ZD.outer_sig, s->lobby.m.outer_sig, 64));
        CHECK(ZD.current_len == s->lobby.m.current_len && !memcmp(ZD.current, s->lobby.m.current, ZD.current_len) &&
              !memcmp(ZD.current_sig, s->lobby.m.current_sig, 64));
        x = zd_reserved(c, t.scope);
        CHECK(x && x->state == 1 && x->role == 2 && !memcmp(x->channel_id, cid, 32) && !memcmp(x->round_id, r->id, 32));
        CHECK(x && x->d == pd.depth[seat - 1] && x->epoch == s->key_epoch && x->key_index == s->key_index);
        CHECK(x && (seat != 2 || x->epoch == 3));
        /* and not another leaf's: the controls */
        for (uint32_t m = 0; m < 3; m++) {
            uint8_t other[32];
            gz_tx_txid(ZD_T.node[ZD_T.leaf_state[m]].tx, ZD_T.node[ZD_T.leaf_state[m]].tx_len, other);
            CHECK((m == seat - 1) == (x && !memcmp(x->channel_id, other, 32)));
        }
        CHECK(x && memcmp(x->channel_id, ZD_T.node[0].txid, 32) != 0);
        /* the same round again: the same reservation, no new record */
        CHECK(zd_reserve(c, r, &na) == 1 && na == 0);
        /* another round of the same tree: the reservation is the first round's, refused (D-b92-9) */
        r->id[0] ^= 1;
        CHECK(zd_reserve(c, r, &na) == 0 && na == 0);
        r->id[0] ^= 1;
        /* its own leaf not the round's item (one byte): refused before any reservation */
        gz_sign_item_txw(&r->def, (uint16_t)leaf)[r->def.items[leaf].tx_len - 1] ^= 1;
        CHECK(zd_reserve(c, r, &na) == 0 && na == 0);
        gz_sign_item_txw(&r->def, (uint16_t)leaf)[r->def.items[leaf].tx_len - 1] ^= 1;
        s->key_epoch = was_epoch;
    }

    /* ---- B9b TH-3 at every start (review A and B of #349, M-1; d2-open.md 7, D-b9b-4): the reservation above
     * names round r; the start asks the signer to hold r's tree again before any bind exactly while the engine
     * holds r in a state not ended (Signed, Unfinished, Complete, Abandoned, Live, Funded-not-live), with the
     * reservation's own slot pair (at seat 2 epoch 3, while the slot is back at its own epoch: the pair is the
     * reservation's, never 0 nor the slot's), and never while r is Free, Aborted, Dead or Failed (why=round) */
    {
        static const struct { uint8_t state; int held; } rs[] = {
            {GZ_SIGN_ROUND_ACTIVE, 1}, {GZ_SIGN_ROUND_UNFINISHED, 1}, {GZ_SIGN_ROUND_COMPLETE, 1},
            {GZ_SIGN_ROUND_ABANDONED, 1}, {GZ_SIGN_ROUND_LIVE, 1}, {GZ_SIGN_ROUND_NOT_LIVE, 1},
            {GZ_SIGN_ROUND_FREE, 0}, {GZ_SIGN_ROUND_ABORTED, 0}, {GZ_SIGN_ROUND_DEAD, 0}, {GZ_SIGN_ROUND_FAILED, 0},
        };
        const chp_idx_t *x = zd_reserved(c, t.scope);
        uint8_t was_state = r->state;
        int was_host = s->host;
        CHECK(x && x->state == 1 && x->key_index != 0 && (seat != 2 || (x->epoch == 3 && s->key_epoch != 3)));
        if (!x) abort();
        for (size_t k = 0; k < sizeof rs / sizeof rs[0]; k++) {
            memset(&ZD, 0, sizeof ZD);
            r->state = rs[k].state;
            CHECK(zd_start(c) == GZ_OK);
            if (rs[k].held) {
                /* kills b9b-hold-start-epoch (seat 2) and b9b-hold-start-key-index */
                CHECK(ZD.calls == 1 && ZD.epoch == x->epoch && ZD.key_index == x->key_index && (seat != 2 || ZD.epoch == 3));
                CHECK(!memcmp(ZD.scope, t.scope, 32) && !memcmp(ZD.round_id, r->id, 32) &&
                      ZD.payout_index == s->lobby.m.payout_index);
                CHECK(ZD.propose_len == r->proposal_len && !memcmp(ZD.propose, r->proposal, r->proposal_len));
                CHECK(zd_line("chan-hold ", " at=start") && !zd_line("chan-hold-missing", ""));
            } else {
                /* kills b9b-hold-start-round-free, b9b-hold-start-round-aborted, b9b-hold-start-round-dead,
                 * b9b-hold-start-round-failed and b9b-hold-start-aborted-dead */
                CHECK(ZD.calls == 0 && zd_line("chan-hold-missing", " at=start why=round") && !zd_line("chan-hold ", ""));
            }
            if (ZD.calls != (uint32_t)rs[k].held) printf("  zd_gate_at(%u): round state %u held %u times at the start\n",
                                                         (unsigned)seat, (unsigned)rs[k].state, (unsigned)ZD.calls);
        }
        r->state = GZ_SIGN_ROUND_COMPLETE;
        /* the signer refuses the hold at the start: said (why=signer), no hold */
        memset(&ZD, 0, sizeof ZD);
        ZD.refuse = 1;
        CHECK(zd_start(c) == GZ_OK);
        CHECK(ZD.calls == 1 && zd_line("chan-hold-missing", " at=start why=signer") && !zd_line("chan-hold ", ""));
        ZD.refuse = 0;
        /* the scope's slot is not a lobby of this node's role (a host's lobby on a member): nothing handed over,
         * the signer not asked (why=lobby); kills b9b-hold-lobby-role */
        memset(&ZD, 0, sizeof ZD);
        s->host = 1;
        CHECK(zd_start(c) == GZ_OK);
        CHECK(ZD.calls == 0 && zd_line("chan-hold-missing", " at=start why=lobby"));
        s->host = was_host;
        /* review A of #349 re-check 1, M-2: the engine holds other rounds besides r, ahead of it in table
         * order: an earlier attempt of the same lobby (same scope, another round id, Active, another proposal)
         * and a round of another scope under r's id. The start re-holds only the reservation's own attempt:
         * r's tree while r is held, and none (why=round) while r is Dead, whatever the others hold */
        {
            static gz_sign_round_t keep[2];
            gz_sign_round_t *d0 = &c->sign->rounds[0], *d1 = &c->sign->rounds[1];
            CHECK(d0 != r && d1 != r);
            memcpy(&keep[0], d0, sizeof *d0);
            memcpy(&keep[1], d1, sizeof *d1);
            memcpy(d0, r, sizeof *r);
            d0->state = GZ_SIGN_ROUND_ACTIVE;
            d0->id[0] = 0x2e;
            d0->proposal[d0->proposal_len - 1] ^= 0xa5;
            memcpy(d1, r, sizeof *r);
            d1->state = GZ_SIGN_ROUND_ACTIVE;
            d1->def.outer_digest[0] ^= 0x80;
            CHECK(memcmp(d0->id, r->id, 32) != 0 && !memcmp(d0->def.outer_digest, t.scope, 32));
            CHECK(!memcmp(d1->id, r->id, 32) && memcmp(d1->def.outer_digest, t.scope, 32) != 0);
            /* r held: r's own round id and proposal, under the reservation's pair; kills
             * b9b-hold-start-round-id (the earlier attempt's tree) and b9b-hold-start-round-scope (no lobby) */
            memset(&ZD, 0, sizeof ZD);
            r->state = GZ_SIGN_ROUND_COMPLETE;
            CHECK(zd_start(c) == GZ_OK);
            CHECK(ZD.calls == 1 && !memcmp(ZD.scope, t.scope, 32) && !memcmp(ZD.round_id, r->id, 32));
            CHECK(ZD.propose_len == r->proposal_len && !memcmp(ZD.propose, r->proposal, r->proposal_len));
            CHECK(ZD.epoch == x->epoch && ZD.key_index == x->key_index);
            CHECK(zd_line("chan-hold ", " at=start") && !zd_line("chan-hold-missing", ""));
            /* r Dead: nothing held, though the earlier attempt is still Active (and the other scope's too) */
            memset(&ZD, 0, sizeof ZD);
            r->state = GZ_SIGN_ROUND_DEAD;
            CHECK(zd_start(c) == GZ_OK);
            CHECK(ZD.calls == 0 && zd_line("chan-hold-missing", " at=start why=round") && !zd_line("chan-hold ", ""));
            memcpy(d0, &keep[0], sizeof *d0);
            memcpy(d1, &keep[1], sizeof *d1);
        }
        r->state = was_state;
        memset(&ZD, 0, sizeof ZD);
    }

    /* ---- G1 (review B of #282, L-2): the node's own items for the held proposal (its builder's replay path,
     * sg_tree and sg_def) are the rules' items, field by field: the tree's, then each payout with its signers,
     * what it spends (amount, script, merkle root) and its bytes */
    {
        static gz_sign_msg_t m;
        static gz_rmsg_propose_t pm;
        static gz_sign_def_t def;
        gz_sign_build_in_t bin;
        memset(&pm, 0, sizeof pm);
        memset(&def, 0, sizeof def);
        CHECK(gz_sign_decode(r->proposal, r->proposal_len, &m) && gz_rmsg_propose_decode(m.records, m.records_len, &pm) == GZ_RMSG_OK);
        memset(&bin, 0, sizeof bin);
        bin.msg = &pm;
        bin.scope = t.scope;
        bin.replay = 1;
        CHECK(c->sign->cfg.build(c->sign->cfg.build_ctx, &bin, &def) == 0);
        CHECK(def.n_items == r->def.n_items && def.n_tiers == 1);
        for (uint16_t i = 0; i < r->def.n_items && i < def.n_items; i++) {
            const gz_sign_item_t *a = &def.items[i], *b = &r->def.items[i];
            int same = a->tier == 0 && a->mode == GZ_SIGN_MODE_KEYPATH && a->n_signers == b->n_signers &&
                       !memcmp(a->signers, b->signers, b->n_signers) && a->spent_amount == b->spent_amount &&
                       !memcmp(a->spent_script, b->spent_script, 34) && a->has_merkle_root == b->has_merkle_root &&
                       (!b->has_merkle_root || !memcmp(a->merkle_root, b->merkle_root, 32)) && a->tx_len == b->tx_len &&
                       !memcmp(gz_sign_item_tx(&def, i), gz_sign_item_tx(&r->def, i), b->tx_len);
            CHECK(same);
            if (!same) printf("  zd_gate_at(%u): item %u differs\n", (unsigned)seat, (unsigned)i);
        }
        /* the payouts have merkle roots to check: at least one with, the controls */
        {
            int with = 0;
            for (uint16_t j = 0; j < ZD_PS.n; j++) with += ZD_PS.p[j].has_merkle;
            CHECK(with >= 1);
        }
    }

    /* ---- G2 (review A of #282, M-1): the held hook saves exactly the member's path, every final checked */
    {
        gz_xe_held_t *h = calloc(1, sizeof *h);
        size_t want = 0;
        if (!h) abort();
        CHECK(zd_held(c, r, recs) == 1 && recs[0].type == GZ_XE_REC_PAYOUTS_HELD);
        CHECK(gz_xe_held_decode(recs[0].bytes.data, recs[0].bytes.len, h));
        for (uint16_t j = 0; j < ZD_PS.n; j++)
            want += ZD_PS.p[j].first <= seat - 1 && seat - 1 < (uint32_t)ZD_PS.p[j].first + ZD_PS.p[j].count;
        CHECK(h->n == want && want >= 3);
        CHECK(h->member == seat - 1 && h->end_height == r->def.end_height && !memcmp(h->scope, t.scope, 32));
        for (size_t k = 0; k < h->n; k++) {
            /* each one of the member's payouts in the round (its txid), paying the member's own script */
            int found = 0, pays = 0;
            for (uint16_t j = 0; j < ZD_PS.n; j++) {
                if (gz_payout_tx(&ZD_PS, &ZD_PS.p[j], (const uint8_t(*)[34])scripts, ZD_BUF, sizeof ZD_BUF, &len, txid, sh) != GZ_PAYOUT_OK)
                    continue;
                if (!memcmp(txid, h->p[k].txid, 32))
                    found += ZD_PS.p[j].first <= seat - 1 && seat - 1 < (uint32_t)ZD_PS.p[j].first + ZD_PS.p[j].count;
            }
            for (size_t o = 0; o + 34 <= h->p[k].len; o++) pays |= !memcmp(h->p[k].tx + o, scripts[seat - 1], 34);
            CHECK(found == 1 && pays && h->p[k].own_amount > 0);
        }
        free(h);
        /* a final signature of one of its payouts, its kickoff payout's, or of its leaf, not the signers': no
         * record, so no ack; another member's payout's: unchanged */
        static const int which[] = {0, 1, 2, 3};
        for (size_t w = 0; w < sizeof which / sizeof which[0]; w++) {
            int i = which[w] == 0 ? kick : which[w] == 1 ? leaf : -1;
            if (which[w] >= 2)
                for (uint16_t j = 0; j < ZD_PS.n && i < 0; j++) {
                    int mine = ZD_PS.p[j].first <= seat - 1 && seat - 1 < (uint32_t)ZD_PS.p[j].first + ZD_PS.p[j].count;
                    if ((which[w] == 2) == mine && (j + ZD_T.n_nodes) != (uint16_t)kick) i = (int)(ZD_T.n_nodes + j);
                }
            CHECK(i >= 0);
            if (i < 0) continue;
            r->final_sig[i][63] ^= 1;
            CHECK(zd_held(c, r, recs) == (which[w] == 3 ? 1u : 0u));
            r->final_sig[i][63] ^= 1;
        }
        /* its leaf's final not held: no record */
        r->have_final[leaf] = 0;
        CHECK(zd_held(c, r, recs) == 0);
        r->have_final[leaf] = 1;
        CHECK(zd_held(c, r, recs) == 1);
    }

    memcpy(fo.txid, pr.funding_txid, 32);
    fo.vout = 0;
    /* DESIGN2: a credit may be made */
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100500, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    r->state = GZ_SIGN_ROUND_LIVE;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    /* the B0-3 condition: the kickoff payout's final not held: nothing credited, a balance fails closed */
    r->have_final[kick] = 0;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 100000, 100000, &p) == GZ_ZB_GATE_FAILED);
    {   /* P4: the same answers with their reason; a leaf-pair round is never read as a solo one. Kills
         * zb-held-always-solo, zb-why-kickoff. */
        gz_zb_reason_t why = {GZ_ZBW_OK, 0, 0};
        CHECK(gz_c_zb_credit_why(c, t.scope, &fo, 0, 1, &p, &why) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN &&
              why.why == GZ_ZBW_KICKOFF);
        r->have_final[kick] = 1;
        CHECK(gz_c_zb_credit_why(c, t.scope, &fo, 0, 1, &p, &why) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2 &&
              why.why == GZ_ZBW_OK);
        CHECK(gz_c_zb_credit_why(c, t.scope, &fo, 0, 1, &p, NULL) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
        r->state = GZ_SIGN_ROUND_COMPLETE;                             /* a leaf-pair factory, acked: as before P4 */
        CHECK(gz_c_zb_credit_why(c, t.scope, &fo, 0, 1, &p, &why) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2 &&
              why.why == GZ_ZBW_OK);
        r->state = GZ_SIGN_ROUND_LIVE;
    }
    r->have_final[kick] = 1;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    /* one byte of a payout (its last output's amount), of the distribution, or of a tree item changed */
    {
        static const struct { int item_from_end; size_t at; } bytes[] = {{1, 60}, {0, 0}, {-1, 50}};
        for (size_t b = 0; b < sizeof bytes / sizeof bytes[0]; b++) {
            uint16_t ix = bytes[b].item_from_end > 0  ? (uint16_t)(r->def.n_items - 1)
                        : bytes[b].item_from_end == 0 ? (uint16_t)ZD_T.n_nodes
                                                      : (uint16_t)(ZD_T.n_nodes - 1);
            gz_sign_item_t *it = &r->def.items[ix];
            size_t at = bytes[b].at ? bytes[b].at : (size_t)it->tx_len - 20u;
            gz_sign_item_txw(&r->def, ix)[at] ^= 1;
            CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
            gz_sign_item_txw(&r->def, ix)[at] ^= 1;
        }
    }
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    /* not split as G1: a payout missing at the end, or the tree's items alone */
    r->def.n_items--;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    r->def.n_items = ZD_T.n_nodes;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    r->def.n_items = (uint16_t)(ZD_T.n_nodes + ZD_PS.n);
    /* the member's own payout script not the one the payouts pay it */
    s->lobby.m.payout_script[10] ^= 1;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    s->lobby.m.payout_script[10] ^= 1;
    /* another seat's: the round names another member as this one (review A of #282, L-4) */
    r->me = (uint8_t)(seat % 3 + 1);
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p == GZ_PROFILE_UNKNOWN);
    r->me = (uint8_t)seat;
    /* the round not marked design 2: read as INTERIM's items, not design 2 */
    r->def.design2 = 0;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_REFUSED && p != GZ_PROFILE_DESIGN2);
    r->def.design2 = 1;
    CHECK(gz_c_zb_credit(c, t.scope, &fo, 0, 1, &p) == GZ_ZB_OK && p == GZ_PROFILE_DESIGN2);
    memset(r, 0, sizeof *r);
    w_free(3);
}

/* B9b TH-3 at the start, the host's side (review B of #349 re-check 1, M-2 and L-5): the host's start hands the
 * signer its lobby's outer and current records with their signatures as the host stores them (never the one for
 * the other), no payout index (a host has none), and the reservation's own slot pair, round id and proposal. Two
 * reservations of one round (members 1 and 2): while the signer refuses to record the first one's c, the second
 * still holds the round (a refused reservation never hides another as its duplicate). */
static void zd_host_start(void)
{
    terms_t t;
    chp_idx_t *x0 = NULL, *x1 = NULL;
    w_reset();
    FC_ON[0] = 2;
    ZD_IDX_REFUSE = 0;
    ZD_IDX_REFUSE_C = 0;
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    FC_ON[0] = 0;
    for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 4400);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    gz_node_t *c = N[0].n;
    slot_t *s = slot(0, &t);
    CHECK(s && s->host && c->cfg.host && c->sign_on && c->sign && c->chp);
    if (!s || !s->host || !c->sign_on || !c->sign || !c->chp) abort();
    /* the controls: the two records and their signatures differ, so a swap is seen */
    CHECK(s->lobby.h.outer_len > 0 && s->lobby.h.current_len > 0);
    CHECK(s->lobby.h.outer_len != s->lobby.h.current_len ||
          memcmp(s->lobby.h.outer, s->lobby.h.current, s->lobby.h.outer_len) != 0);
    CHECK(memcmp(s->lobby.h.outer_sig, s->lobby.h.current_sig, 64) != 0);
    /* the round the host's engine holds for the reservations (Complete), every proposal byte set */
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    CHECK(r->state == GZ_SIGN_ROUND_FREE);
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE;
    memset(r->id, 0x3a, 32);
    memcpy(r->def.outer_digest, t.scope, 32);
    for (uint32_t k = 0; k < 200; k++) r->proposal[k] = (uint8_t)(0x5c ^ k);
    r->proposal_len = 200;
    /* the host's reservations of the round: member 1's (and, below, member 2's), each its own c and slot pair */
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        chp_idx_t *y = &c->chp->idx[i];
        CHECK(!y->used || memcmp(y->scope, t.scope, 32) != 0);
        if (!y->used && !x0) x0 = y;
        else if (!y->used && !x1) x1 = y;
    }
    if (!x0 || !x1) abort();
    memset(x0, 0, sizeof *x0);
    x0->used = 1; x0->role = 1; x0->state = 1; x0->pos = 1;
    x0->epoch = 5; x0->c = 0x71; x0->key_index = 9;
    memset(x0->channel_id, 0x61, 32);
    memcpy(x0->scope, t.scope, 32);
    memcpy(x0->round_id, r->id, 32);

    /* M-2: the host's inputs, as its lobby stores them; kills b9b-hold-host-outer, b9b-hold-host-outer-len,
     * b9b-hold-host-outer-sig, b9b-hold-host-current, b9b-hold-host-current-len and b9b-hold-host-current-sig */
    memset(&ZD, 0, sizeof ZD);
    CHECK(zd_start(c) == GZ_OK);
    CHECK(ZD.calls == 1 && !memcmp(ZD.scope, t.scope, 32) && !memcmp(ZD.round_id, r->id, 32));
    CHECK(ZD.epoch == 5 && ZD.key_index == 9 && ZD.payout_index == 0);
    CHECK(ZD.propose_len == r->proposal_len && !memcmp(ZD.propose, r->proposal, r->proposal_len));
    CHECK(ZD.outer_len == s->lobby.h.outer_len && !memcmp(ZD.outer, s->lobby.h.outer, ZD.outer_len));
    CHECK(!memcmp(ZD.outer_sig, s->lobby.h.outer_sig, 64));
    CHECK(ZD.current_len == s->lobby.h.current_len && !memcmp(ZD.current, s->lobby.h.current, ZD.current_len));
    CHECK(!memcmp(ZD.current_sig, s->lobby.h.current_sig, 64));
    CHECK(zd_line("chan-hold ", " at=start") && !zd_line("chan-hold-missing", ""));

    /* L-5: member 2's reservation of the same round, after member 1's in table order */
    memcpy(x1, x0, sizeof *x1);
    x1->pos = 2; x1->epoch = 6; x1->c = 0x72; x1->key_index = 10;
    memset(x1->channel_id, 0x62, 32);
    /* both recorded: the round held once, from the first (b9b-hold-start-once's rule, on a host) */
    memset(&ZD, 0, sizeof ZD);
    CHECK(zd_start(c) == GZ_OK);
    CHECK(ZD.calls == 1 && ZD.epoch == 5 && ZD.key_index == 9 && !x0->refused && !x1->refused);
    /* the signer refuses to record member 1's c: the round still held once, from member 2's reservation;
     * kills b9b-hold-start-dup-refused */
    memset(&ZD, 0, sizeof ZD);
    ZD_IDX_REFUSE_C = x0->c;
    CHECK(zd_start(c) == GZ_OK);
    ZD_IDX_REFUSE_C = 0;
    CHECK(x0->refused && !x1->refused);
    CHECK(ZD.calls == 1 && ZD.epoch == 6 && ZD.key_index == 10 && !memcmp(ZD.round_id, r->id, 32));
    CHECK(zd_line("chan-hold ", " at=start") && !zd_line("chan-hold-missing", ""));
    if (ZD.calls != 1) printf("  zd_host_start: held %u times with the first reservation refused\n", (unsigned)ZD.calls);
    memset(x0, 0, sizeof *x0);
    memset(x1, 0, sizeof *x1);
    memset(r, 0, sizeof *r);
    memset(&ZD, 0, sizeof ZD);
    w_free(3);
}

static void test_zero_balance_gate_design2(void)
{
    for (uint32_t seat = 1; seat <= 3; seat++) zd_gate_at(seat);
    zd_host_start();
}

/* The signing engine runs only with a secp256k1 context (node.h): a node
 * given the engine's memory but no context starts without it, and never
 * reaches the engine with a NULL context (mutant sg-init-without-secp). */
static void test_sign_needs_secp(void)
{
    h_t *x = &N[SCRATCH];
    w_reset();
    w_node_engine(SCRATCH, 5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    CHECK(w_start(SCRATCH) == GZ_OK && x->n->sign_on && x->n->sign != NULL);   /* the control: with a context */
    x->cfg.secp = NULL;
    h_new_node(x);
    CHECK(w_start(SCRATCH) == GZ_OK && !x->n->sign_on && x->n->sign == NULL);
    ALIVE[SCRATCH] = 0;
    NT[SCRATCH] = 0;
    for (int i = 0; i < 64; i++)
        if (C[i].used && C[i].node == SCRATCH) C[i].used = 0;
    h_free(x);
    memset(x, 0, sizeof *x);
}
/* Review B of #55, M-1: the automatic start (the target reached) asks the host's funds as
 * the early start does. Coins drop after the open: the target is reached, no ready check
 * is sent, the lobby stays Open and host_funds_short is up (11.4, with need and have);
 * the coins come back and the next tip starts it, the item gone. */
static void test_funds_auto_start(void)
{
    terms_t t;
    char aid[GZ_LOCAL_ID_MAX + 8];
    wview_t *w;
    gz_bytes_t v;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3803);
    CHECK(host_open(&t, 0) == 200 && slot(0, &t));
    if (!slot(0, &t)) { w_free(3); return; }
    snprintf(aid, sizeof aid, "att_%s", lid(0, &t) + 4);
    FUNDS[0] = 1;                                                  /* the coins dropped since the open */
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);                                    /* the target is reached */
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && h_records_of(&N[0], GZ_REC_FREEZE) == 0 && slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_ROLE) == GZ_ROLE_HOSTED);   /* 11.4: the item names its lobby's role */
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_HOST_FUNDS_SHORT && vf(w, GZ_VAT_NEED, &v) && v.len == 8 &&
          vf(w, GZ_VAT_HAVE, &v) && v.len == 8);
    FUNDS[0] = 2;                                                  /* nor when the wallet cannot tell */
    {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
        ev.u.chain.height = 1001;
        CHECK(w_event(0, &ev) == GZ_OK);
        w_run(500, 100);
        CHECK(host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked);
        FUNDS[0] = 0;                                              /* the coins are back: the next tip starts it */
        ev.u.chain.height = 1002;
        CHECK(w_event(0, &ev) == GZ_OK);
    }
    w_run(1000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_READY_CHECK && !slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && w->gone);
    no_errors(3);
    w_free(3);
}

/* A tip event to node n at this height: the funds recheck's trigger. */
static void w_tip(int n, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = height;
    CHECK(w_event(n, &ev) == GZ_OK);
}

/* Review B of #55, second pass, M-2: a lobby that waits for the host's funds when its
 * deadline comes ends there, cancel reason 5, the host could not fund it by the deadline
 * (messages.md 6.10; review B of #106, L-1). It ends in the deadline second itself, not a
 * second later (L-2, mutant funds-deadline-strict). No ready check starts later when the
 * coins come back: a factory never starts after the date its members agreed it would start by. */
static void test_funds_blocked_past_deadline(void)
{
    terms_t t;
    char id[GZ_LOCAL_ID_MAX + 1], aid[GZ_LOCAL_ID_MAX + 8];
    wview_t *w;
    gz_bytes_t v;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 0);                                       /* its deadline is ten minutes away */
    CHECK(host_open(&t, 0) == 200 && slot(0, &t));
    if (!slot(0, &t)) { w_free(3); return; }
    snprintf(id, sizeof id, "%s", lid(0, &t));
    snprintf(aid, sizeof aid, "att_%s", id + 4);
    FUNDS[0] = 1;                                                  /* the coins dropped since the open */
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3 && host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked);   /* before its deadline */
    {
        uint64_t dl_ms = (uint64_t)slot(0, &t)->lobby.h.terms.deadline * 1000;
        uint64_t to = dl_ms - 1000;                                /* a second before the deadline */
        CHECK(dl_ms > NOW + 2000 && (to - NOW) % 100 == 0);
        w_run((to - NOW) / 1000 * 1000, 1000);
        w_run(to - NOW, 100);                                      /* exactly there, no step past it */
        CHECK(NOW == to);
        CHECK(host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked);
        w_run(1500, 100);                                          /* the deadline second itself, still short: it ends */
    }
    CHECK(host_state(&t) == -1 && h_records_of(&N[0], GZ_REC_FREEZE) == 0);
    w = view_of(0, GZ_VIEW_HOST_LOBBY, id);
    CHECK(w && vf8(w, GZ_VHL_STAGE) == GZ_LOBBY_CANCELLED && vf(w, GZ_VHL_END_REASON, &v) && gz_get_u16(v.data) == 5);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(!w || w->gone);
    FUNDS[0] = 0;                                                  /* the coins come back: nothing starts */
    w_tip(0, 1001);
    w_run(2000, 100);
    CHECK(host_state(&t) == -1 && h_records_of(&N[0], GZ_REC_FREEZE) == 0);
    no_errors(3);
    w_free(3);
}

/* ... and its Low: the wait for funds ends when the rule stops asking for a start. A pause,
 * then a member leaving below the target: each time funds_blocked and host_funds_short
 * clear, and a tip asks the wallet nothing. */
static void test_funds_blocked_clears(void)
{
    terms_t t;
    char aid[GZ_LOCAL_ID_MAX + 8];
    wview_t *w;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3805);
    CHECK(host_open(&t, 0) == 200 && slot(0, &t));
    if (!slot(0, &t)) { w_free(3); return; }
    snprintf(aid, sizeof aid, "att_%s", lid(0, &t) + 4);
    FUNDS[0] = 1;
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3 && host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_HOST_FUNDS_SHORT);
    /* the host pauses: no start is asked for, so nothing waits for funds */
    CHECK(w_pause(0, 1, "FundsBlockPauseOn1") == 200);
    w_run(1000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && !slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && w->gone);
    FUNDS_ASKED[0] = 0;
    w_tip(0, 1001);
    w_run(500, 100);
    CHECK(FUNDS_ASKED[0] == 0);
    /* resumed, the target asks again and waits again */
    CHECK(w_pause(0, 0, "FundsBlockPauseOff") == 200);
    w_run(1000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked && FUNDS_ASKED[0] != 0);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_HOST_FUNDS_SHORT);
    /* a member leaves: below the target before the deadline, the rule waits */
    {
        h_arg_t s3[1] = {{12, t.scope, 32}};
        CHECK(w_req(3, GZ_CMD_LOBBY_LEAVE, "FundsBlockLeave001", "/api/v1/lobbies/x/leave", 1, s3, 1) == 200);
    }
    w_run(2000, 100);
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && host_ready(&t) == 2 && !slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && w->gone);
    FUNDS_ASKED[0] = 0;
    w_tip(0, 1002);
    w_run(500, 100);
    CHECK(FUNDS_ASKED[0] == 0 && host_state(&t) == GZ_LOBBY_OPEN);
    no_errors(3);
    w_free(3);
}

/* The wait for funds also ends when the funds come back but no ready check can start: the host's
 * key will not sign the check, so the lobby stays Open with a start still due. Only the funds
 * answer itself clears the wait then (ls_funds_ok; mutant funds-blocked-never-cleared): the
 * attention item host_funds_short goes, and the lobby waits for its key, not for coins. */
static void test_funds_ok_without_start(void)
{
    terms_t t;
    char aid[GZ_LOCAL_ID_MAX + 8];
    wview_t *w;
    w_world(3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    make_terms(&t, 3, 3, 3807);
    CHECK(host_open(&t, 0) == 200 && slot(0, &t));
    if (!slot(0, &t)) { w_free(3); return; }
    snprintf(aid, sizeof aid, "att_%s", lid(0, &t) + 4);
    FUNDS[0] = 1;
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3 && host_state(&t) == GZ_LOBBY_OPEN && slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_HOST_FUNDS_SHORT);
    FUNDS[0] = 0;                                                  /* the coins are back ... */
    SIGN_FAIL[0] = 1;                                              /* ... but the host's key will not sign */
    w_tip(0, 1001);
    w_run(1000, 100);
    SIGN_FAIL[0] = 0;
    CHECK(host_state(&t) == GZ_LOBBY_OPEN && h_records_of(&N[0], GZ_REC_FREEZE) == 0);   /* no check started */
    CHECK(slot(0, &t) && !slot(0, &t)->funds_blocked);
    w = view_of(0, GZ_VIEW_ATTENTION, aid);
    CHECK(w && w->gone);
    w_free(3);
}

/* Review B of #98: the host's factory key is the pair's second key (key_index + 1), never the first, which
 * is its contribution role's index (mutant ls-factory-key-is-contribution). */
static void test_k1_host_factory_index(void)
{
    terms_t t;
    lt_key_t f, c0;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    CHECK(w_start(0) == GZ_OK);
    make_terms(&t, 4, 3, 3140);
    CHECK(host_open(&t, 0) == 200);
    slot_t *h = slot(0, &t);
    CHECK(h != NULL);
    if (!h) { w_free(0); return; }
    wkey(IDENT[0], h->key_epoch, h->key_index + 1, &f);
    wkey(IDENT[0], h->key_epoch, h->key_index, &c0);
    CHECK(memcmp(h->lobby.h.cfg.factory_key, f.pub, 33) == 0 && memcmp(h->lobby.h.cfg.factory_key, c0.pub, 33) != 0);
    no_errors(0);
    w_free(0);
}

/* Review B of #98, L-2: after a BD5 mismatch the seat is unreadied, as by the person, so that it is not
 * chosen and aborted again at every check; the person readies again once the passphrase is right. */
static void test_k1_bd5_unready(void)
{
    terms_t t;
    uint8_t d[32];
    secp256k1_keypair f, kc;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3150);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && member_ready(1, &t) == 1 && host_ready(&t) == 1);
    if (!s) { w_free(2); return; }
    gz_terms_current_digest(t.current, t.cn, d);
    SECRET_SKEW[1] = 1;
    size_t sent0 = NSENT;
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0 && s->bd5_mismatch);
    /* the slot's next step (here: the host's status as member 2 joins) unreadies it */
    CHECK(member_join(2, &t) == 200);
    w_run(3000, 100);
    CHECK(member_ready(1, &t) == 0 && s->lobby.m.user_unready && !s->bd5_mismatch);
    CHECK(sent_count(1, sent0, GZ_KIND_UNREADY) >= 1 && host_ready(&t) == 1);         /* member 2's alone */
    SECRET_SKEW[1] = 0;
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_READY, &t, 0) == 200);                   /* the person readies again */
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1 && host_ready(&t) == 2 && slot(1, &t) == s);
    no_errors(2);
    w_free(2);
}

/* Review A of #98, M1 (BD2 at the signing resume): after a restore from the words, the signing engine gives
 * no key of the old epoch for the stale seat's scope, and holds no round of it; nothing is derived under
 * the old epoch. */
static void test_k1_stale_keys(void)
{
    terms_t t, u;
    uint8_t d[32];
    secp256k1_keypair f, kc;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3160);
    make_terms(&u, 4, 3, 3161);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    CHECK(host_open(&u, 0) == 200 && member_join(1, &u) == 200);
    w_run(3000, 100);
    /* lobby u ends for the member (its leave): an ended lobby's keys are kept for its rounds */
    CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &u, 0) == 200);
    w_run(2000, 100);
    CHECK(slot(1, &u) == NULL && gz_sg_keys(N[1].n, u.scope, NULL, NULL, &kc) == 1);
    slot_t *s = slot(1, &t);
    CHECK(s && member_ready(1, &t) == 1);
    if (!s) { w_free(1); return; }
    gz_terms_current_digest(t.current, t.cn, d);
    uint32_t e0 = s->key_epoch;
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);             /* the control: the current epoch's */
    N[1].restored = 1;
    CHECK(w_restart(1) == GZ_OK);
    N[1].restored = 0;
    CHECK(N[1].n->np.epoch != e0 && left_out(1, &t) != NULL);
    int sec0 = NSEC[1];
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 0 && gz_sg_keys(N[1].n, t.scope, NULL, NULL, &kc) == 0);
    CHECK(gz_sg_keys(N[1].n, u.scope, NULL, NULL, &kc) == 0);         /* the ended lobby's entry: old epoch, none */
    CHECK(secrets_at(1, sec0, e0) == 0);                              /* nothing derived under the old epoch */
    CHECK(!gz_sign_holds_scope(N[1].n->sign, t.scope));
    /* The rule while a journal loads (review B of #115, 1: an ended lobby's entry is not a slot, so it is not
     * left out at load; only the key rule refuses it). The hook is asked as during the load: for a restored
     * journal, no member key at all, not even of the journal's final epoch (e0 here). */
    N[1].n->loaded = 0;
    CHECK(gz_sg_keys(N[1].n, u.scope, NULL, NULL, &kc) == 0);
    N[1].n->loaded = 1;
    /* in the same restored run, once the restore batch has run, the person's new slot (a rejoin, the new
     * epoch) is given its keys: the rule refuses the old epoch, not the run (review B of #115) */
    CHECK(member_join(1, &t) == 200);
    w_run(3000, 100);
    CHECK(slot(1, &t) && slot(1, &t)->key_epoch == N[1].n->np.epoch && member_ready(1, &t) == 1);
    CHECK(gz_sg_keys(N[1].n, t.scope, d, &f, &kc) == 1);
    /* An ordinary start after the restore (review A of #115, H1): while the journal loads, its walk replays
     * the old records before the restore batch's key_epoch, so the node's epoch is still e0 for them; only
     * the journal's final epoch counts. The ended lobby's entry (e0) gets none; the new slot (the final
     * epoch) gets its keys. */
    uint32_t e1 = N[1].n->np.epoch;
    CHECK(w_restart(1) == GZ_OK && N[1].n->np.epoch == e1 && N[1].n->load_epoch == e1);
    N[1].n->loaded = 0;
    CHECK(gz_sg_keys(N[1].n, u.scope, NULL, NULL, &kc) == 0);
    CHECK(gz_sg_keys(N[1].n, t.scope, NULL, NULL, &kc) == 1);
    N[1].n->loaded = 1;
    CHECK(secrets_at(1, sec0, e0) == 0);
    no_errors(1);
    w_free(1);
}

/* Review B of #98, Low, and reviews A and B of #115 (M2, L1): dropping a stale seat's scope
 * (gz_sign_drop_scope, before the signing resume).
 * - A round of the scope held in memory is freed. Its exposure becomes Abandoned if the round was
 *   unresolved and running (Active or Unfinished); otherwise it keeps the round's own state (Complete,
 *   Live, Dead), as any round leaving memory does.
 * - An exposure of the scope whose round had already left memory becomes Abandoned if it was Active or
 *   Unfinished. A Complete one stays Complete, so C11's funding deadline still watches it.
 * - Every exposure made Abandoned starts its ticks again. One with no scope known is untouched (fail
 *   closed), and so is another scope's round. */
static void test_k1_drop_scope(void)
{
    terms_t t;
    uint8_t other[32];
    static const uint8_t held_state[5] = {GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_COMPLETE,
                                          GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_DEAD};
    static const uint8_t held_want[5] = {GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_COMPLETE,
                                         GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_DEAD};
    static const uint8_t gone_state[4] = {GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_ROUND_COMPLETE,
                                          GZ_SIGN_ROUND_UNFINISHED};
    static const uint8_t gone_want[4] = {GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_COMPLETE,
                                         GZ_SIGN_ROUND_UNFINISHED};
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3170);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->sign && slot(1, &t));
    if (!c->sign) { w_free(1); return; }
    memset(other, 0x6c, 32);
    size_t n0 = c->sign->n_exposures;
    CHECK(n0 + 9 < GZ_SIGN_MAX_EXPOSURES && GZ_SIGN_MAX_ROUNDS >= 6);
    if (n0 + 9 >= GZ_SIGN_MAX_EXPOSURES || GZ_SIGN_MAX_ROUNDS < 6) { w_free(1); return; }
    gz_sign_exposed_t *x = &c->sign->exposed[n0];
    memset(&c->sign->exposures[n0], 0, 9 * sizeof c->sign->exposures[n0]);
    memset(x, 0, 9 * sizeof *x);
    /* five rounds of the scope in memory, one of another scope; each with its exposure entry (held) */
    for (int k = 0; k < 5; k++) {
        gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1 - k];
        CHECK(r->state == GZ_SIGN_ROUND_FREE);
        memset(r, 0, sizeof *r);
        r->state = held_state[k]; r->ever_partial = 1; r->id[0] = (uint8_t)(0xd0 + k);
        memcpy(r->def.outer_digest, t.scope, 32);
        x[k].round_id[0] = (uint8_t)(0xd0 + k); x[k].state = GZ_SIGN_ROUND_FREE; x[k].ticks = 7;
        /* The held Active and Unfinished rounds' exposures have no scope known: the round itself names its
         * scope, so the first loop abandons them; the second loop (by the exposure's scope) never would
         * (kills drop-held-not-active and drop-held-not-unfinished, which keep them Unfinished). */
        x[k].has_scope = k >= 2; memcpy(x[k].scope, t.scope, 32);
    }
    gz_sign_round_t *o = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 6];
    memset(o, 0, sizeof *o);
    o->state = GZ_SIGN_ROUND_ACTIVE; o->ever_partial = 1; o->id[0] = 0xdf;
    memcpy(o->def.outer_digest, other, 32);
    /* four exposures of rounds that had left memory: Unfinished, Active, Complete, and one with no scope known */
    for (int k = 0; k < 4; k++) {
        gz_sign_exposed_t *y = &x[5 + k];
        y->round_id[0] = (uint8_t)(0xe0 + k); y->state = gone_state[k]; y->ticks = 7;
        y->has_scope = k < 3; memcpy(y->scope, t.scope, 32);
    }
    c->sign->n_exposures = n0 + 9;
    CHECK(gz_ls_partials_out(c, t.scope) != GZ_SIGN_OUT_NONE);
    gz_sign_drop_scope(c->sign, t.scope);
    for (int k = 0; k < 5; k++) {
        CHECK(c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1 - k].state == GZ_SIGN_ROUND_FREE);
        CHECK(x[k].state == held_want[k]);
        if (x[k].state != held_want[k]) printf("  drop_scope: held round %d: exposure state %d\n", k, (int)x[k].state);
    }
    for (int k = 0; k < 4; k++) {
        CHECK(x[5 + k].state == gone_want[k]);
        if (x[5 + k].state != gone_want[k]) printf("  drop_scope: gone round %d: exposure state %d\n", k, (int)x[5 + k].state);
    }
    for (int k = 0; k < 9; k++)
        if (x[k].state == GZ_SIGN_ROUND_ABANDONED) CHECK(x[k].ticks == 0);   /* its deadline counts from now */
    CHECK(o->state == GZ_SIGN_ROUND_ACTIVE);                                  /* the other scope's stays */
    CHECK(!gz_sign_holds_scope(c->sign, t.scope));
    /* the Complete ones stay unresolved (C11 watches them); with them gone too, nothing of the scope is out */
    CHECK(gz_ls_partials_out(c, t.scope) != GZ_SIGN_OUT_NONE);
    x[2].state = GZ_SIGN_ROUND_ABANDONED; x[7].state = GZ_SIGN_ROUND_ABANDONED; x[8].state = GZ_SIGN_ROUND_ABANDONED;
    CHECK(gz_ls_partials_out(c, t.scope) == GZ_SIGN_OUT_NONE);
    memset(o, 0, sizeof *o);
    memset(x, 0, 9 * sizeof *x);
    c->sign->n_exposures = n0;
    no_errors(1);
    w_free(1);
}

/* Review B of #115: a host's keys are not of the member's epoch rule. Restored from its words, a host's open
 * lobby still has its factory key (the rule is the member's: its seat is the one a restore loses). */
static void test_k1_host_keys_after_restore(void)
{
    terms_t t;
    uint8_t d[32];
    secp256k1_keypair f;
    w_reset();
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    CHECK(w_start(0) == GZ_OK);
    make_terms(&t, 4, 3, 3180);
    CHECK(host_open(&t, 0) == 200 && slot(0, &t));
    gz_terms_current_digest(t.current, t.cn, d);
    CHECK(gz_sg_keys(N[0].n, t.scope, d, &f, NULL) == 1);            /* the control */
    uint32_t e0 = N[0].n->np.epoch;
    N[0].restored = 1;
    CHECK(w_restart(0) == GZ_OK);
    N[0].restored = 0;
    CHECK(N[0].n->np.epoch != e0 && slot(0, &t) != NULL);
    CHECK(gz_sg_keys(N[0].n, t.scope, d, &f, NULL) == 1);
    w_free(0);
}


/* D33 (P5 step 4): a host that funds holds an exit slot for every hosted lobby from its open, so that each
 * factory it funds can be recovered. Without exit memory it opens none; with two slots, two, and the third is
 * refused until one ends. The wallet port here can plan (a funding engine), but no lobby reaches funding. */
static int x_plan(void *c, uint64_t a, const uint8_t sc[34], uint64_t fr, const gz_outpoint_t *ms, uint8_t *tx, size_t cap,
                  size_t *tl, gz_fund_prevout_t *pv, size_t mp, size_t *np)
{ (void)c; (void)a; (void)sc; (void)fr; (void)ms; (void)tx; (void)cap; (void)tl; (void)pv; (void)mp; (void)np; return 0; }
static int x_sign_plan(void *c, const uint8_t t[32], uint8_t *o, size_t cap, size_t *ol)
{ (void)c; (void)t; (void)o; (void)cap; (void)ol; return 0; }
static int x_adopt(void *c, const uint8_t *t, size_t l, const uint8_t s[34], uint64_t a) { (void)c; (void)t; (void)l; (void)s; (void)a; return 1; }
static void x_release(void *c, const uint8_t *t, size_t l) { (void)c; (void)t; (void)l; }
static int x_sb(void *c, const uint8_t t[32], uint32_t i, uint64_t f, uint8_t *o, size_t cap, size_t *ol)
{ (void)c; (void)t; (void)i; (void)f; (void)o; (void)cap; (void)ol; return 0; }
static int x_point(void *c, const uint8_t p[33]) { (void)c; (void)p; return 0; }
static int x_verify(void *c, const uint8_t m[32], const uint8_t p[33], const uint8_t g[64]) { (void)c; (void)m; (void)p; (void)g; return 0; }
static int x_agg(void *c, const uint8_t f[33], const uint8_t (*r)[33], size_t n, const uint8_t *m, uint8_t i[32], uint8_t o[32])
{ (void)c; (void)f; (void)r; (void)n; (void)m; (void)i; (void)o; return 0; }
static int x_sweep(void *c, const gz_node_exit_key_t *k, uint32_t d, const gz_xe_sweep_in_t *in, size_t n, uint32_t lt,
                   uint32_t r, uint8_t *tx, size_t cap, size_t *tl)
{ (void)c; (void)k; (void)d; (void)in; (void)n; (void)lt; (void)r; (void)tx; (void)cap; (void)tl; return 0; }
static int x_hold(void *c, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *t, uint32_t pin)
{ (void)c; (void)k; (void)in; (void)t; (void)pin; return 0; }
static int x_take(void *c, const uint8_t sc[32], uint32_t *ix) { (void)c; (void)sc; (void)ix; return 0; }

static void test_exit_slots_at_open(void)
{
    static gz_tree_crypto_t cr = {NULL, x_point, x_verify, x_agg};
    static gz_node_exit_port_t port = {x_hold, x_take, x_sweep, NULL, NULL, NULL, NULL, NULL};
    void *xm = malloc(gz_node_exit_size());
    terms_t t[3];
    size_t m;
    for (int round = 0; round < 2; round++) {
        w_reset();
        w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        WWALLET[0].plan = x_plan;
        WWALLET[0].sign_plan = x_sign_plan;
        WWALLET[0].adopt = x_adopt;
        WWALLET[0].release = x_release;
        WWALLET[0].spend_back = x_sb;
        N[0].cfg.tree_crypto = &cr;
        if (round == 1) {
            N[0].cfg.exit_mem = xm;
            N[0].cfg.exit_mem_size = gz_node_exit_size();
            N[0].cfg.exit_slots = 2;
            N[0].cfg.exit_port = &port;
        }
        h_new_node(&N[0]);
        CHECK(w_start(0) == GZ_OK);
        CHECK(N[0].n->fund_on == 1 && gz_xs_host_on(N[0].n) == round);
        for (int i = 0; i < 3; i++) make_terms(&t[i], 3, 3, (uint32_t)(4100 + i));
        if (round == 0) {
            /* no exit engine: no hosted lobby at all, nothing saved for it */
            m = h_mark(&N[0]);
            CHECK(host_open(&t[0], 0) == 409 && h_said(&N[0], m, "exit_slots_full") && !slot(0, &t[0]));
            CHECK(h_records_of(&N[0], GZ_REC_LOBBY_OPENED) == 0);
        } else {
            CHECK(host_open(&t[0], 0) == 200 && slot(0, &t[0]));
            CHECK(host_open(&t[1], 0) == 200 && slot(0, &t[1]));
            m = h_mark(&N[0]);
            CHECK(host_open(&t[2], 0) == 409 && h_said(&N[0], m, "exit_slots_full") && !slot(0, &t[2]));
            CHECK(h_records_of(&N[0], GZ_REC_LOBBY_OPENED) == 2);
            /* one ends: its slot is free again */
            CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t[0], 0) == 200);
            CHECK(host_open(&t[2], 0) == 200 && slot(0, &t[2]));
        }
        no_errors(0);
        w_free(0);
    }
    memset(&WWALLET[0], 0, sizeof WWALLET[0]);   /* the next tests' host funds nothing, as before */
    free(xm);
}

/* exit.md 4.3 (Slice 3, S3-R1; rev266a L-2): the host refuses to propose a tree whose deepest leaf's path and
 * commitment do not fit CLOSE_ANSWER_BLOCKS, before any proposal leaves it. With the test switch at the floor
 * (D + 3)A + M_host of the terms' tree the round begins; one block below, the host says
 * sign-begin-refused-close-answer and never begins. */
static void test_begin_close_answer_floor(void)
{
    static gz_tree_crypto_t cr;
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(TCTX, &cr);
    for (int below = 0; below <= 1; below++) {
        terms_t t;
        gz_terms_outer_t o;
        gz_tree_params_t prm;
        uint32_t D = 0;
        w_reset();
        w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
        for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
        w_tip(0, 1001);
        make_terms(&t, 3, 3, 11);
        CHECK(lt_outer(t.outer, t.on, &o) && gz_tree_params(&o, 3, &prm) == GZ_TREE_P_OK);
        for (uint32_t k = 0; k < 3; k++) if (prm.depth[k] > D) D = prm.depth[k];
        CHECK(D >= 1);
        N[0].n->cfg.test_close_answer_blocks = (D + 3) * 6 + 8 - (uint32_t)below;
        N[0].n->cfg.tree_crypto = &cr;                    /* the host aggregates the funding key for real */
        CHECK(host_open(&t, 0) == 200);
        for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
        w_run(4000, 100);
        CHECK(host_ready(&t) == 3);
        w_run(60000, 500);   /* the ready window, the start, the hand-off to the engine */
        if (below) CHECK(said(0, 0, "sign-begin-refused-close-answer") >= 1 && said(0, 0, "sign-begin scope=") == 0);
        else CHECK(said(0, 0, "sign-begin-refused-close-answer") == 0 && said(0, 0, "sign-begin scope=") >= 1);
        if (below ? !said(0, 0, "sign-begin-refused-close-answer") : !said(0, 0, "sign-begin scope=")) {   /* why not */
            printf("  host state %d; its sign- lines:\n", host_state(&t));
            for (size_t i = 0; i < N[0].n_log; i++)
                if (N[0].log[i].a.kind == GZ_ACTION_NOTIFY && strstr(N[0].log[i].text, "sign")) printf("    %s\n", N[0].log[i].text);
        }
        w_free(3);
    }
}

/* The real engine's begin at the host refuses with no chain tip (review of
 * #89, L1; kills sg-begin-no-tip). The host runs the signing engine itself
 * (outcome 0: no stand-in); the members need none, since the host stops
 * before any proposal. Nothing in this world gives the host a tip. */
static void test_begin_needs_tip(void)
{
    terms_t t;
    w_reset();
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    CHECK(N[0].n->sign_on && N[0].n->tip == 0);
    make_terms(&t, 3, 3, 11);   /* three members fill it (target and minimum count members); the deadline within the run */
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    w_run(60000, 500);   /* to the deadline: the ready window, the start, the hand-off to the engine */
    CHECK(said(0, 0, "sign-begin-refused-no-tip") >= 1);
    if (!said(0, 0, "sign-begin-refused-no-tip")) {   /* what the host said instead, to see why */
        printf("  host state %d; its sign- lines:\n", host_state(&t));
        for (size_t i = 0; i < N[0].n_log; i++)
            if (N[0].log[i].a.kind == GZ_ACTION_NOTIFY && strstr(N[0].log[i].text, "sign")) printf("    %s\n", N[0].log[i].text);
    }
    w_free(3);
}

/* A stand-in import builder: never reached by a design refusal; refuses whatever reaches it. */
static int d2p_import(void *ctx, const void *in, void *out)
{
    (void)ctx; (void)in; (void)out;
    return -1;
}

static int d2p_import_dist(void *ctx, const void *in, const uint8_t (*scripts)[34], uint32_t E, uint8_t *tx, size_t cap,
                           size_t *len, uint8_t sighash[32])
{
    (void)ctx; (void)in; (void)scripts; (void)E; (void)tx; (void)cap; (void)len; (void)sighash;
    return -1;
}

/* The member's build hook on a design-2 lobby's accepted check: records 44 and 64 as given; 1 if the design
 * check refused it (its line "sign-refused-design2" and reason 9), before the rules are asked. */
static int d2p_refused(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], int rec44, int rec64)
{
    static gz_rmsg_propose_t pm;
    static gz_sign_def_t def;
    static uint8_t pscripts[3][34], dist[64];
    gz_sign_build_in_t bin;
    gz_action_list_t al;
    uint16_t rv;
    int said_it = 0;
    memset(&pm, 0, sizeof pm);
    memset(&bin, 0, sizeof bin);
    pm.check_id = check;
    pm.p.purpose = 1;
    pm.p.n_participants = 4;
    pm.p.has_distribution = (uint8_t)rec44;
    if (rec44) { pm.distribution = dist; pm.distribution_len = sizeof dist; }
    if (rec64) { pm.p.payout_scripts = (const uint8_t(*)[34])pscripts; pm.p.n_payout_scripts = 3; }
    bin.msg = &pm;
    bin.scope = scope;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    c->sg_out = &al;
    c->sg_line_st = GZ_OK;
    rv = c->sign->cfg.build(c->sign->cfg.build_ctx, &bin, &def);
    c->sg_out = NULL;
    for (size_t k = 0; k < al.count; k++) {
        const gz_action_t *a = &al.slots[k];
        const char *w = "sign-refused-design2";
        if (a->kind != GZ_ACTION_NOTIFY) continue;
        for (size_t o = 0; o + strlen(w) <= a->u.notify.bytes.len; o++)
            said_it |= !memcmp(a->u.notify.bytes.data + o, w, strlen(w));
    }
    return rv == 9 && said_it;
}

/* Review A of #282, L-3 (d2-open.md 2 item 6; 13 U-2): a member with the engine in a design-2 lobby, on its
 * accepted check: its design check refuses record 44 alone, record 64 alone, and neither (an INTERIM
 * proposal), with reason 9 and its line, before the rules are asked; both together go on to the rules. In an
 * INTERIM lobby: either record, or both, refused; neither goes on. */
static void d2_design_check_in(int design)
{
    terms_t t;
    gz_tree_crypto_t cr1;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    W_PAYOUT = 1;
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 2; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = design;
    make_terms(&t, 3, 3, 4310 + (uint32_t)design);
    W_TREE_DESIGN = 0;
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    gz_node_t *c1 = N[1].n;
    slot_t *s1 = slot(1, &t);
    for (int k = 0; k < 400 && s1 && !s1->lobby.m.has_answered; k++) w_run(200, 50);   /* to the check's answer */
    CHECK(s1 && c1->sign_on && s1->lobby.m.has_answered);
    if (s1 && c1->sign_on && s1->lobby.m.has_answered) {
        gz_tree_secp_crypto(TCTX, &cr1);
        c1->cfg.tree_crypto = &cr1;
        c1->cfg.tree_import = d2p_import;
        c1->cfg.tree_import_dist = d2p_import_dist;
        /* a design-2 lobby: records 44 and 64 together; an INTERIM one: neither (the controls go on to the rules) */
        CHECK(d2p_refused(c1, t.scope, s1->lobby.m.answered_check, 1, 0));
        CHECK(d2p_refused(c1, t.scope, s1->lobby.m.answered_check, 0, 1));
        CHECK(d2p_refused(c1, t.scope, s1->lobby.m.answered_check, 0, 0) == (design == 2));
        CHECK(d2p_refused(c1, t.scope, s1->lobby.m.answered_check, 1, 1) == (design != 2));
        c1->cfg.tree_crypto = NULL;
        c1->cfg.tree_import = NULL;
        c1->cfg.tree_import_dist = NULL;
    }
    w_free(3);
}

/* HH-32 (THREAT-MODEL-2 5.2; terms.md 9 "The join rule"): node `c`'s answer to a proposal at `rate` for the
 * check it accepted. *said_it: refused by the rule whose line starts with `w`. */
static uint16_t said_propose(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], uint64_t rate, int design2,
                             const char *w, int *said_it)
{
    static gz_rmsg_propose_t pm;
    static gz_sign_def_t def;
    gz_sign_build_in_t bin;
    gz_action_list_t al;
    static uint8_t pscripts[3][34], dist[64];
    uint16_t rv;
    *said_it = 0;
    memset(&pm, 0, sizeof pm);
    memset(&bin, 0, sizeof bin);
    pm.check_id = check;
    pm.p.purpose = 1;
    pm.p.n_participants = 4;
    pm.p.tree_feerate = rate;
    if (design2) {   /* records 44 and 64, so that the design check lets it through */
        pm.p.has_distribution = 1;
        pm.distribution = dist;
        pm.distribution_len = sizeof dist;
        pm.p.payout_scripts = (const uint8_t(*)[34])pscripts;
        pm.p.n_payout_scripts = 3;
    }
    bin.msg = &pm;
    bin.scope = scope;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    c->sg_out = &al;
    c->sg_line_st = GZ_OK;
    rv = c->sign->cfg.build(c->sign->cfg.build_ctx, &bin, &def);
    c->sg_out = NULL;
    for (size_t k = 0; k < al.count; k++) {
        const gz_action_t *a = &al.slots[k];
        if (a->kind != GZ_ACTION_NOTIFY) continue;
        for (size_t o = 0; o + strlen(w) <= a->u.notify.bytes.len; o++)
            *said_it |= !memcmp(a->u.notify.bytes.data + o, w, strlen(w));
    }
    return rv;
}

/* HH-49 (THREAT-MODEL-2 5.5; SOLO-SWITCHES.md 7, step 7: row 4): node `c`'s answer to a new proposal for the check
 * it accepted, design 2's (records 44 and 64) or INTERIM's, with record 52 (`rec52`: 0 absent, else its value + 1)
 * and record 54 (`rec54`: the same). *said_it: refused by the switch's own line, "sign-refused-not-solo". */
static uint16_t ss_propose(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], int design2, int rec52,
                           int rec54, int *said_it)
{
    static gz_rmsg_propose_t pm;
    static gz_sign_def_t def;
    static uint8_t pscripts[3][34], dist[64];
    const char *w = "sign-refused-not-solo";
    gz_sign_build_in_t bin;
    gz_action_list_t al;
    uint16_t rv;
    *said_it = 0;
    memset(&pm, 0, sizeof pm);
    memset(&bin, 0, sizeof bin);
    pm.check_id = check;
    pm.p.purpose = 1;
    pm.p.n_participants = 4;
    pm.p.tree_feerate = 100;
    if (design2) {
        pm.p.has_distribution = 1;
        pm.distribution = dist;
        pm.distribution_len = sizeof dist;
        pm.p.payout_scripts = (const uint8_t(*)[34])pscripts;
        pm.p.n_payout_scripts = 3;
    }
    if (rec52) { pm.p.has_spare_rule = 1; pm.p.spare_rule = (uint8_t)(rec52 - 1); }
    if (rec54) { pm.p.has_leaf_form = 1; pm.p.leaf_form = (uint8_t)(rec54 - 1); }
    bin.msg = &pm;
    bin.scope = scope;
    gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
    c->sg_out = &al;
    c->sg_line_st = GZ_OK;
    rv = c->sign->cfg.build(c->sign->cfg.build_ctx, &bin, &def);
    c->sg_out = NULL;
    for (size_t k = 0; k < al.count; k++) {
        const gz_action_t *a = &al.slots[k];
        if (a->kind != GZ_ACTION_NOTIFY) continue;
        for (size_t o = 0; o + strlen(w) <= a->u.notify.bytes.len; o++)
            *said_it |= !memcmp(a->u.notify.bytes.data + o, w, strlen(w));
    }
    return rv;
}

/* HH-49a to c: a host that proposes, to a member of the test builds' node, a new design-2 factory that is not the
 * solo tree: the leaf pair (record 52 = 1, no record 54), neither record, record 54 of another value. Each is
 * refused with reason 9 and the switch's line before the rules are asked and before any nonce, and counted. The
 * solo tree's records go on to the rules (which refuse this empty proposal by their own names), and so does an
 * INTERIM lobby's proposal: the switch asks nothing of it. Over the library every program people install links
 * (ctest node_solo_switch_locked) the line is never said: there the rules refuse record 54 themselves. */
static void solo_switch_in(int design)
{
#ifdef GZ_SOLO_TEST_BUILD
    const int on = 1;
#else
    const int on = 0;
#endif
    terms_t t;
    gz_tree_crypto_t cr1;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    W_PAYOUT = 1;
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 2; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = design;
    make_terms(&t, 3, 3, 4330 + (uint32_t)design);
    W_TREE_DESIGN = 0;
    CHECK(host_open(&t, 0) == 200);
    {
        /* What the host sets aside for the lobby (row 44, RULE:SOLO_SET_ASIDE): in the test builds' copy a design-2
         * lobby's is the solo tree's R_S(root), to the satoshi and below the leaf pair's; an INTERIM lobby's, and
         * every lobby's in the library people install, is the amount it always was. Kills solo-set-aside-pair. */
        gz_terms_outer_t o;
        gz_tree_params_t pair, solo;
        memset(&solo, 0, sizeof solo);
        CHECK(lt_outer(t.outer, t.on, &o) && gz_tree_params(&o, 3, &pair) == GZ_TREE_P_OK);
        if (design == 2) CHECK(gz_tree_params_solo(&o, 3, &solo) == GZ_TREE_P_OK && solo.funding_amount < pair.funding_amount);
        CHECK(gz_fund_set_aside_sat(&o) == (on && design == 2 ? solo.funding_amount : pair.funding_amount));
    }
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    gz_node_t *c1 = N[1].n;
    slot_t *s1 = slot(1, &t);
    for (int k = 0; k < 400 && s1 && !s1->lobby.m.has_answered; k++) w_run(200, 50);   /* to the check's answer */
    CHECK(s1 && c1->sign_on && s1->lobby.m.has_answered);
    if (s1 && c1->sign_on && s1->lobby.m.has_answered) {
        const uint8_t *ck = s1->lobby.m.answered_check;
        const int d2 = design == 2;
        int said_it = 0;
        uint32_t refused = c1->sg_refused;
        uint16_t rv;
        int held = 0;
        for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) held += c1->sign->rounds[i].state != 0;
        gz_tree_secp_crypto(TCTX, &cr1);
        c1->cfg.tree_crypto = &cr1;
        c1->cfg.tree_import = d2p_import;
        c1->cfg.tree_import_dist = d2p_import_dist;
        /* a: the leaf pair's records. Kills solo-required-skipped. */
        rv = ss_propose(c1, t.scope, ck, d2, 2, 0, &said_it);
        CHECK(rv != 0 && said_it == (on && d2) && (!(on && d2) || (rv == 9 && c1->sg_refused == refused + 1)));
        /* b: neither record */
        /* the refusal is counted, once. Kills solo-required-uncounted. */
        refused = c1->sg_refused;
        rv = ss_propose(c1, t.scope, ck, d2, 0, 0, &said_it);
        CHECK(rv != 0 && said_it == (on && d2) && (!(on && d2) || (rv == 9 && c1->sg_refused == refused + 1)));
        /* c: record 54 of another value, alone and beside record 52. Kills solo-required-any-54. */
        rv = ss_propose(c1, t.scope, ck, d2, 0, 3, &said_it);
        CHECK(rv != 0 && said_it == (on && d2) && (!(on && d2) || rv == 9));
        rv = ss_propose(c1, t.scope, ck, d2, 2, 1, &said_it);
        CHECK(rv != 0 && said_it == (on && d2) && (!(on && d2) || rv == 9));
        /* the solo tree's records, alone and beside record 52: on to the rules, never this line (the rules refuse
         * this empty proposal, and record 52 beside record 54, by their own names). In an INTERIM lobby the
         * switch's line is never said: kills solo-required-interim. */
        rv = ss_propose(c1, t.scope, ck, d2, 0, 2, &said_it);
        CHECK(rv != 0 && !said_it);
        rv = ss_propose(c1, t.scope, ck, d2, 2, 2, &said_it);
        CHECK(rv != 0 && !said_it);
        {   /* and no round began at the member: nothing to sign a nonce for */
            int now = 0;
            for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) now += c1->sign->rounds[i].state != 0;
            CHECK(now == held);
        }
        c1->cfg.tree_crypto = NULL;
        c1->cfg.tree_import = NULL;
        c1->cfg.tree_import_dist = NULL;
    }
    w_free(3);
}

static void test_solo_switch(void)
{
    solo_switch_in(2);
    solo_switch_in(0);
}

static uint16_t jr_propose(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], uint64_t rate, int *said_it)
{
    return said_propose(c, scope, check, rate, 0, "sign-refused-join-rate", said_it);
}

/* HH-32a, b, c, f: a host whose terms pre-pay less than the minimum, whatever the member's own conditions say
 * (none, a floor of 1): the member reads the terms, saves no join and sends none, takes no key into a ready, and
 * its view names the rule with both rates. At exactly the minimum, and at the highest rate the terms allow, it
 * joins and readies. */
static void test_join_rate_refused(void)
{
    static const struct { uint32_t rate; int joins; } CASE[] = {
        {1, 0}, {50, 0}, {99, 0}, {100, 1}, {101, 1}, {1000000, 1}
    };
    for (size_t k = 0; k < sizeof CASE / sizeof CASE[0]; k++) {
        terms_t t;
        gz_lobby_conditions_t low;
        gz_bytes_t v;
        slot_t *s;
        memset(&low, 0, sizeof low);
        low.limits.min_tree_feerate = 1;
        w_world(2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
        CHECK(set_cond(2, NULL, &low, 0, NULL, 0) == 200);
        W_RATE = CASE[k].rate;
        make_terms(&t, 3, 3, 4400 + (uint32_t)k);
        W_RATE = 0;
        CHECK(host_open(&t, 0) == 200);
        CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
        w_run(2000, 100);
        CHECK(host_ready(&t) == (CASE[k].joins ? 2 : 0));
        s = slot(0, &t);
        CHECK(s && s->lobby.h.n_seats == (CASE[k].joins ? 2 : 0));
        for (int n = 1; n <= 2; n++) {
            s = slot(n, &t);
            /* Kills jr-join-off, jr-join-only-now. */
            CHECK(s && s->lobby.m.have_terms && s->lobby.m.joined == CASE[k].joins && s->lobby.m.ready == CASE[k].joins);
            wview_t *w = view_of(n, GZ_VIEW_LOBBY, lid(n, &t));
            CHECK(w && vf(w, GZ_VLB_FIT, &v) && v.len == 18);
            if (!w || !vf(w, GZ_VLB_FIT, &v) || v.len != 18) continue;
            if (CASE[k].joins) CHECK(v.data[0] == GZ_VFIT_FITS && v.data[1] == 0);
            else   /* Kills jr-join-as-condition, jr-view-yours, jr-view-offered. */
                CHECK(v.data[0] == GZ_VFIT_DOES_NOT_FIT && v.data[1] == GZ_TT_FIT_JOIN_RATE &&
                      gz_get_u64(v.data + 2) == GZ_JOIN_MIN_RATE_SIGNET && gz_get_u64(v.data + 10) == CASE[k].rate);
            no_errors(n);
        }
        w_free(2);
    }
}

/* HH-32d, e: the host's terms were good at the join; the proposal then asks for another rate. The member judges
 * the rate it is asked to sign: under the minimum, or none, reason 9 by the join rule itself, before the rules
 * are asked; also a rate whose low 32 bits are good is not cut (it goes on to the rules, which hold it to the
 * terms' own rate). */
static void test_join_rate_at_signing(void)
{
    terms_t t;
    gz_tree_crypto_t cr1;
    w_reset();
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 2; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 4420);
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c1 = N[1].n;
    slot_t *s1 = slot(1, &t);
    for (int k = 0; k < 400 && s1 && !s1->lobby.m.has_answered; k++) w_run(200, 50);
    CHECK(s1 && c1->sign_on && s1->lobby.m.has_answered);
    if (s1 && c1->sign_on && s1->lobby.m.has_answered) {
        static const struct { uint64_t rate; int by_rule; } CASE[] = {
            {0, 1}, {1, 1}, {99, 1}, {100, 0}, {101, 0}, {(1ull << 32) + 99, 0}, {UINT64_MAX, 0}
        };
        gz_tree_secp_crypto(TCTX, &cr1);
        c1->cfg.tree_crypto = &cr1;
        c1->cfg.tree_import = d2p_import;
        for (size_t k = 0; k < sizeof CASE / sizeof CASE[0]; k++) {
            int by_rule;
            uint32_t refused = (uint32_t)c1->sg_refused;
            uint16_t rv = jr_propose(c1, t.scope, s1->lobby.m.answered_check, CASE[k].rate, &by_rule);
            /* Kills jr-sign-off, jr-sign-terms-rate (the rates under the minimum), jr-sign-cut-32 (2^32 + 99). */
            CHECK(rv != 0 && by_rule == CASE[k].by_rule && (uint32_t)c1->sg_refused == refused + 1);
            if (CASE[k].by_rule) CHECK(rv == 9);
        }
        c1->cfg.tree_crypto = NULL;
        c1->cfg.tree_import = NULL;
    }
    w_free(3);
}

static void test_join_rate(void)
{
    test_join_rate_refused();
    test_join_rate_at_signing();
}

/* HH-38 (THREAT-MODEL-2 5.2; terms.md 9 "The claim delay"): a design-2 lobby whose signed D is absent, under
 * signet's 144 or over the factory's life: the member reads the terms, saves no join and sends none, and its view
 * names the rule with the bound broken and the D offered. Inside the bounds it joins and readies. */
static void test_claim_delay_refused(void)
{
    static const struct { uint16_t d; int joins; uint32_t bound; } CASE[] = {
        {0, 0, 144}, {1, 0, 144}, {36, 0, 144}, {143, 0, 144}, {144, 1, 0}, {180, 1, 0}, {181, 0, 180}, {65535, 0, 180}
    };
    for (size_t k = 0; k < sizeof CASE / sizeof CASE[0]; k++) {
        terms_t t;
        gz_bytes_t v;
        slot_t *s;
        w_reset();
        memset(PAYN, 0, sizeof PAYN);
        memset(PAY_FLOOR, 0, sizeof PAY_FLOOR);
        memset(PAY_BELOW, 0, sizeof PAY_BELOW);
        memset(PAY_CALLS, 0, sizeof PAY_CALLS);
        W_PAYOUT = 1;
        w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
        for (int n = 1; n <= 2; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        W_PAYOUT = 0;
        for (int n = 0; n <= 2; n++) CHECK(w_start(n) == GZ_OK);
        W_TREE_DESIGN = 2;
        W_CLAIM_DELAY = CASE[k].d;
        make_terms(&t, 3, 3, 4440 + (uint32_t)k);
        W_TREE_DESIGN = 0;
        W_CLAIM_DELAY = 144;
        CHECK(host_open(&t, 0) == 200 && slot(0, &t) && slot(0, &t)->lobby.h.terms.claim_delay == CASE[k].d);
        CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
        w_run(4000, 100);
        CHECK(host_ready(&t) == (CASE[k].joins ? 2 : 0));
        s = slot(0, &t);
        CHECK(s && s->lobby.h.n_seats == (CASE[k].joins ? 2 : 0));
        for (int n = 1; n <= 2; n++) {
            s = slot(n, &t);
            /* Kills cd-join-off, cd-join-only-now. */
            CHECK(s && s->lobby.m.have_terms && s->lobby.m.joined == CASE[k].joins && s->lobby.m.ready == CASE[k].joins);
            wview_t *w = view_of(n, GZ_VIEW_LOBBY, lid(n, &t));
            CHECK(w && vf(w, GZ_VLB_FIT, &v) && v.len == 18);
            if (!w || !vf(w, GZ_VLB_FIT, &v) || v.len != 18) continue;
            if (CASE[k].joins) CHECK(v.data[0] == GZ_VFIT_FITS && v.data[1] == 0);
            else   /* Kills cd-join-as-rate, cd-view-yours, cd-view-offered */
                CHECK(v.data[0] == GZ_VFIT_DOES_NOT_FIT && v.data[1] == GZ_TT_FIT_CLAIM_DELAY &&
                      gz_get_u64(v.data + 2) == CASE[k].bound && gz_get_u64(v.data + 10) == CASE[k].d);
        }
        w_free(2);
    }
}

/* HH-38 at the signing: the terms the seat holds without a D it may sign under (an earlier version's join): the
 * proposal is refused with reason 9 by this rule's own line, before the rules are asked; inside, it goes on to them. */
static void test_claim_delay_at_signing(void)
{
    terms_t t;
    gz_tree_crypto_t cr1;
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    W_PAYOUT = 1;
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 2; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 4460);
    W_TREE_DESIGN = 0;
    CHECK(host_open(&t, 0) == 200);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    gz_node_t *c1 = N[1].n;
    slot_t *s1 = slot(1, &t);
    for (int k = 0; k < 400 && s1 && !s1->lobby.m.has_answered; k++) w_run(200, 50);
    CHECK(s1 && c1->sign_on && s1->lobby.m.has_answered);
    if (s1 && c1->sign_on && s1->lobby.m.has_answered) {
        static const struct { uint16_t d; int by_rule; } CASE[] = {
            {0, 1}, {1, 1}, {36, 1}, {143, 1}, {144, 0}, {180, 0}, {181, 1}, {65535, 1}
        };
        gz_tree_secp_crypto(TCTX, &cr1);
        c1->cfg.tree_crypto = &cr1;
        c1->cfg.tree_import = d2p_import;
        c1->cfg.tree_import_dist = d2p_import_dist;
        for (size_t k = 0; k < sizeof CASE / sizeof CASE[0]; k++) {
            int by_rule;
            uint32_t refused = (uint32_t)c1->sg_refused;
            s1->lobby.m.terms.claim_delay = CASE[k].d;
            uint16_t rv = said_propose(c1, t.scope, s1->lobby.m.answered_check, 100, 1, "sign-refused-claim-delay", &by_rule);
            CHECK(rv != 0 && by_rule == CASE[k].by_rule && (uint32_t)c1->sg_refused == refused + 1);   /* Kills cd-sign-off */
            if (CASE[k].by_rule) CHECK(rv == 9);
        }
        s1->lobby.m.terms.claim_delay = 144;
        c1->cfg.tree_import_dist = NULL;
        c1->cfg.tree_crypto = NULL;
        c1->cfg.tree_import = NULL;
    }
    w_free(3);
}

static void test_claim_delay(void)
{
    test_claim_delay_refused();
    test_claim_delay_at_signing();
}

static void test_d2_design_check(void)
{
    d2_design_check_in(2);
    d2_design_check_in(0);
}

/* B9-1 (docs/notes/d2-open.md 2 item 5; exit.md 3.4) in the composite: in a design-2 lobby (term 40 = 2) each
 * member's node takes one payout index from the wallet's allocator, passing the floor (one past every index its
 * journal names), saves it in its first ready's batch and readies; the host's engine takes the design-2 round (B9-2)
 * and, with no tip in this world, proposes nothing. A restart takes no new index and raises the floor from the journal even
 * when the allocator was rolled back; an allocator that gives an index below the floor is refused, so no index
 * is ever given twice. Kills payout-above-floor, payout-floor-load. */
/* B9b (journal.md 8.3; d2-open.md 3.1 M-a): the guard record in the batch of node n's payout_index record of
 * `index`: format 2 (its length), payout_high equal to `index`, and a counter above every guard record of an
 * earlier batch. 1 if so. */
static int payout_batch_guard(int n, uint32_t index)
{
    uint64_t before = 0;
    for (size_t i = 0; i < N[n].n_batches; i++) {
        const gz_record_t *pi = NULL, *g = NULL;
        for (size_t k = 0; k < N[n].batches[i].n; k++) {
            const gz_record_t *r = &N[n].batches[i].recs[k];
            gz_bytes_t ix;
            if (r->type == GZ_REC_PAYOUT_INDEX && gz_rec_find(r->bytes, 4, &ix) == 1 && ix.len == 4 &&
                gz_get_u32(ix.data) == index)
                pi = r;
            if (r->type == GZ_RECORD_GUARD) g = r;
        }
        if (!pi) {
            if (g && g->bytes.len >= 50) before = gz_get_u64(g->bytes.data + 40);
            continue;
        }
        if (!g || g->bytes.len < 58) return 0;
        size_t ne = gz_get_u16(g->bytes.data + 48);
        return g->bytes.len == 58 + 8 * ne + 4 && gz_get_u32(g->bytes.data + 58 + 8 * ne) == index &&
               gz_get_u64(g->bytes.data + 40) > before;
    }
    return 0;
}

static void test_d2_payout(void)
{
    terms_t t, tb, ti;
    static const uint32_t pr[2] = {GZ_REC_PAYOUT_INDEX, GZ_REC_READY_SENT};
    uint8_t want[34];
    w_reset();
    memset(PAYN, 0, sizeof PAYN);
    memset(PAY_FLOOR, 0, sizeof PAY_FLOOR);
    memset(PAY_BELOW, 0, sizeof PAY_BELOW);
    memset(PAY_CALLS, 0, sizeof PAY_CALLS);
    PAYN[1] = 5;   /* member 1's wallet gave receive addresses 0 to 4 before */
    W_PAYOUT = 1;
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, 0);
    for (int n = 1; n <= 3; n++) w_node(n, n, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    W_PAYOUT = 0;
    for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
    W_TREE_DESIGN = 2;
    make_terms(&t, 3, 3, 4200);
    make_terms(&tb, 3, 3, 4201);
    W_TREE_DESIGN = 0;
    make_terms(&ti, 3, 3, 4202);
    CHECK(host_open(&t, 0) == 200 && slot(0, &t) && slot(0, &t)->lobby.h.terms.tree_design == 2);
    for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
    w_run(4000, 100);
    CHECK(host_ready(&t) == 3);
    for (int n = 1; n <= 3; n++) {
        slot_t *s = slot(n, &t);
        uint32_t exp = n == 1 ? 5 : 0;
        w_payout_script(n, exp, want);
        CHECK(PAY_CALLS[n] == 1 && PAY_FLOOR[n] == 0);
        CHECK(s && s->lobby.m.payout_records == 1 && s->lobby.m.payout_index == exp &&
              !memcmp(s->lobby.m.payout_script, want, 34));
        CHECK(N[n].n->np.payout_next == exp + 1);
        CHECK(batch_with(n, pr, 2) && h_records_of(&N[n], GZ_REC_PAYOUT_INDEX) == 1);
        CHECK(said(n, 0, "payout-index scope=") == 1);
        CHECK(payout_batch_guard(n, exp) && N[n].n->np.payout_high == exp);   /* B9b: payout_high in that batch */
    }
    /* the host's seats hold the three scripts */
    {
        slot_t *hs = slot(0, &t);
        int found = 0;
        for (int n = 1; n <= 3 && hs; n++) {
            w_payout_script(n, n == 1 ? 5 : 0, want);
            for (uint16_t k = 0; k < hs->lobby.h.n_seats; k++) found += !memcmp(hs->lobby.h.seats[k].pscript, want, 34);
        }
        CHECK(found == 3);
    }
    w_run(60000, 500);   /* to the deadline: the start, the hand-off to the engine */
    /* B9-2: the host's engine takes the design-2 round (no design-2 refusal) and stops at the next check,
     * the tip this world never gives: nothing proposed, the lobby's outcome a failure with nobody blamed */
    CHECK(!said(0, 0, "sign-begin-refused-design2") && said(0, 0, "sign-begin-refused-no-tip") >= 1);
    CHECK(!said(0, 0, "sign-begin scope=") && said(0, 0, "outcome=3 blamed=0") >= 1);
    /* a restart of member 1 with its allocator rolled back: no new take, the floor from the journal */
    PAYN[1] = 0;
    CHECK(w_restart(1) == GZ_OK);
    CHECK(N[1].n->np.payout_next == 6);
    w_run(4000, 100);
    CHECK(PAY_CALLS[1] == 1 && h_records_of(&N[1], GZ_REC_PAYOUT_INDEX) == 1);
    /* a second design-2 lobby: the allocator gives an index below the floor (5 again): refused, no ready */
    CHECK(host_open(&tb, 0) == 200 && member_join(1, &tb) == 200);
    PAY_BELOW[1] = 1;
    w_run(3000, 100);
    CHECK(PAY_CALLS[1] >= 2 && PAY_FLOOR[1] == 6);
    CHECK(member_ready(1, &tb) == 0 && h_records_of(&N[1], GZ_REC_PAYOUT_INDEX) == 1);
    CHECK(slot(1, &tb) && slot(1, &tb)->lobby.m.payout_records == 0);
    /* the allocator mended: a fresh index above every one the journal names */
    PAY_BELOW[1] = 0;
    w_run(4000, 100);
    CHECK(slot(1, &tb) && slot(1, &tb)->lobby.m.payout_records == 1 && slot(1, &tb)->lobby.m.payout_index == 6);
    CHECK(member_ready(1, &tb) == 1 && N[1].n->np.payout_next == 7);
    CHECK(payout_batch_guard(1, 6) && N[1].n->np.payout_high == 6);
    /* an INTERIM lobby: no take, no record */
    {
        int calls = PAY_CALLS[2];
        CHECK(host_open(&ti, 0) == 200 && member_join(2, &ti) == 200);
        w_run(4000, 100);
        CHECK(member_ready(2, &ti) == 1 && PAY_CALLS[2] == calls && h_records_of(&N[2], GZ_REC_PAYOUT_INDEX) == 1);
    }
    /* revb9b L-2: an allocator that gives 2^31 (a hardened index) is refused: no ready, no record, the floor
     * kept (RULE-NODE:PAYOUT_INDEX_RANGE) */
    {
        terms_t td;
        int calls = PAY_CALLS[3];
        W_TREE_DESIGN = 2;
        make_terms(&td, 3, 3, 4203);
        W_TREE_DESIGN = 0;
        PAYN[3] = GZ_LOBBY_PAYOUT_INDEX_END;
        CHECK(host_open(&td, 0) == 200 && member_join(3, &td) == 200);
        w_run(4000, 100);
        CHECK(PAY_CALLS[3] > calls && member_ready(3, &td) == 0);
        CHECK(h_records_of(&N[3], GZ_REC_PAYOUT_INDEX) == 1 && N[3].n->np.payout_next == 1);
        CHECK(slot(3, &td) && slot(3, &td)->lobby.m.payout_records == 0);
    }
    /* and a journal naming 2^31 or more is corrupt at load; 2^31 - 1 raises the floor to 2^31, no wrap
     * (RULE-NODE:PAYOUT_INDEX_LOAD) */
    {
        const gz_record_t *pr1 = NULL;
        uint8_t b[256];
        gz_record_t r;
        gz_bytes_t ix;
        for (size_t i = 0; i < N[1].n_batches && !pr1; i++)
            for (size_t k = 0; k < N[1].batches[i].n; k++)
                if (N[1].batches[i].recs[k].type == GZ_REC_PAYOUT_INDEX) { pr1 = &N[1].batches[i].recs[k]; break; }
        CHECK(pr1 && pr1->bytes.len <= sizeof b);
        if (pr1 && pr1->bytes.len <= sizeof b) {
            memcpy(b, pr1->bytes.data, pr1->bytes.len);
            r.type = GZ_REC_PAYOUT_INDEX;
            r.bytes.data = b;
            r.bytes.len = pr1->bytes.len;
            CHECK(gz_rec_find(r.bytes, 4, &ix) == 1 && ix.len == 4);
            size_t off = (size_t)(ix.data - b);
            gz_put_u32(b + off, GZ_LOBBY_PAYOUT_INDEX_END);
            CHECK(gz_ls_load_record(N[1].n, &r) == GZ_ERR_CORRUPT && N[1].n->np.payout_next == 7);
            gz_put_u32(b + off, 0xffffffffu);
            CHECK(gz_ls_load_record(N[1].n, &r) == GZ_ERR_CORRUPT && N[1].n->np.payout_next == 7);
            gz_put_u32(b + off, GZ_LOBBY_PAYOUT_INDEX_END - 1);
            CHECK(gz_ls_load_record(N[1].n, &r) == GZ_OK && N[1].n->np.payout_next == GZ_LOBBY_PAYOUT_INDEX_END);
            /* B9b: and payout_high with it, so the next guard written holds no less than the journal names */
            CHECK(N[1].n->np.payout_high == GZ_LOBBY_PAYOUT_INDEX_END - 1);
            /* a journal naming index 0 (no allocator of this program gives it, but the record allows it) still
             * raises the floor past it, though payout_high 0 means none: 0 is never given again (kills
             * payout-floor-load, which B9b's payout_high raise covers for every other index) */
            N[1].n->np.payout_next = 0;
            N[1].n->np.payout_high = 0;
            gz_put_u32(b + off, 0);
            CHECK(gz_ls_load_record(N[1].n, &r) == GZ_OK && N[1].n->np.payout_next == 1 && N[1].n->np.payout_high == 0);
        }
    }
    w_free(3);
}

/* A key port that hands out a host key to anyone who asks: a member's node
 * must still never take one (test_keys_own_role_only). */
static int w_any_host_secret(void *ctx, uint8_t sec[32])
{
    (void)ctx;
    memset(sec, 0x42, 32);
    return 1;
}


/* gz_sg_keys answers only for a scope of this node's own role (review of #89,
 * L1; kills sg-keys-any-role). Load never keys a lobby of the other role (a
 * slot_opened of the other role is left out and wiped before its slot_closed
 * could key it), so the check is a second guard: the test forges the keyed
 * entry of an ended lobby with the other role directly. */
static void test_keys_own_role_only(void)
{
    terms_t t;
    secp256k1_keypair f, kc;
    np_keyed_t *e;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 5200);
    e = &N[1].n->np.keyed[0];
    memset(e, 0, sizeof *e);
    e->used = 1;
    e->seq = ++N[1].n->np.keyed_seq;
    memcpy(e->scope, t.scope, 32);
    e->epoch = 0;
    e->index = 1;
    e->host = 0;   /* the member's own role: the keys are given (the control) */
    CHECK(gz_sg_keys(N[1].n, t.scope, NULL, NULL, &kc) == 1);
    /* a host's ended lobby on a member: none, even though this port would hand
     * out a host key (without the role check, gz_sg_keys would take it) */
    N[1].n->cfg.keys.host_secret = w_any_host_secret;
    e->host = 1;
    CHECK(gz_sg_keys(N[1].n, t.scope, NULL, NULL, &kc) == 0);
    CHECK(gz_sg_keys(N[1].n, t.scope, NULL, &f, &kc) == 0);
    N[1].n->cfg.keys.host_secret = NULL;
    memset(e, 0, sizeof *e);
    w_free(1);
}

/* Review of #122, H1: a member's lobby can hold two acked attempts (the host gave the first up),
 * so a funding report finds its round by the funding outpoint, never by the scope alone: the
 * report for attempt 2's funding resolves attempt 2, attempt 1's resolves attempt 1, whatever
 * order the rounds are held in; an outpoint of no round of the scope finds none. */
static void test_report_round_by_outpoint(void)
{
    terms_t t;
    gz_outpoint_t o1, o2, o3;
    uint8_t other[32];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 5201);
    memcpy(other, t.scope, 32);
    other[0] ^= 1;
    memset(&o1, 0x11, sizeof o1); o1.vout = 0;
    memset(&o2, 0x22, sizeof o2); o2.vout = 0;
    o3 = o2; o3.vout = 1;
    for (int order = 0; order < 2; order++) {
        gz_sign_round_t *a = &N[1].n->sign->rounds[order ? 1 : 0], *b2 = &N[1].n->sign->rounds[order ? 0 : 1];
        memset(a, 0, sizeof *a); memset(b2, 0, sizeof *b2);
        a->state = GZ_SIGN_ROUND_COMPLETE; a->host_gave_up = 1;              /* attempt 1, given up */
        memcpy(a->def.outer_digest, t.scope, 32); memcpy(a->def.funding_txid, o1.txid, 32); a->def.funding_vout = o1.vout;
        b2->state = GZ_SIGN_ROUND_COMPLETE;                                   /* attempt 2 */
        memcpy(b2->def.outer_digest, t.scope, 32); memcpy(b2->def.funding_txid, o2.txid, 32); b2->def.funding_vout = o2.vout;
        CHECK(gz_fd_round_of_funding(N[1].n, t.scope, &o2) == b2);
        CHECK(gz_fd_round_of_funding(N[1].n, t.scope, &o1) == a);
        CHECK(gz_fd_round_of_funding(N[1].n, t.scope, &o3) == NULL);          /* same txid, other vout */
        CHECK(gz_fd_round_of_funding(N[1].n, other, &o2) == NULL);            /* another scope */
        {   /* fd_report's own choice, from real reports of each outpoint (M1) */
            gz_fund_report_t rep;
            uint8_t got[32];
            memset(&rep, 0, sizeof rep);
            rep.kind = GZ_FUND_R_LIVE;
            memcpy(rep.scope, t.scope, 32);
            memset(a->id, 0xa1, 32); memset(b2->id, 0xb2, 32);
            rep.funding = o2;
            CHECK(gz_fd_report_round(N[1].n, &rep, got) == 1 && !memcmp(got, b2->id, 32));   /* attempt 2's burial: attempt 2 */
            rep.kind = GZ_FUND_R_DEAD; rep.funding = o1;
            CHECK(gz_fd_report_round(N[1].n, &rep, got) == 1 && !memcmp(got, a->id, 32));    /* attempt 1 Dead: attempt 1 only */
            rep.funding = o3;
            CHECK(gz_fd_report_round(N[1].n, &rep, got) == 0);
        }
        memset(a, 0, sizeof *a); memset(b2, 0, sizeof *b2);
    }
    /* Reviews of #124, M1: attempt 1 Aborted before any partial signature, on the outpoint attempt 2
     * reuses (funding.c allows it), never takes attempt 2's report, in either slot order. */
    for (int order = 0; order < 2; order++) {
        gz_sign_round_t *a = &N[1].n->sign->rounds[order ? 1 : 0], *b2 = &N[1].n->sign->rounds[order ? 0 : 1];
        gz_fund_report_t rep;
        uint8_t got[32];
        memset(a, 0, sizeof *a); memset(b2, 0, sizeof *b2);
        a->state = GZ_SIGN_ROUND_ABORTED;                                      /* attempt 1 */
        b2->state = GZ_SIGN_ROUND_COMPLETE;                                   /* attempt 2, acked, same outpoint */
        memcpy(a->def.outer_digest, t.scope, 32); memcpy(a->def.funding_txid, o2.txid, 32); a->def.funding_vout = o2.vout;
        memcpy(b2->def.outer_digest, t.scope, 32); memcpy(b2->def.funding_txid, o2.txid, 32); b2->def.funding_vout = o2.vout;
        memset(a->id, 0xa1, 32); memset(b2->id, 0xb2, 32);
        CHECK(gz_fd_round_of_funding(N[1].n, t.scope, &o2) == b2);
        memset(&rep, 0, sizeof rep);
        rep.kind = GZ_FUND_R_LIVE; memcpy(rep.scope, t.scope, 32); rep.funding = o2;
        CHECK(gz_fd_report_round(N[1].n, &rep, got) == 1 && !memcmp(got, b2->id, 32));
        b2->state = GZ_SIGN_ROUND_LIVE;                                       /* ended rounds take no report either */
        CHECK(gz_fd_round_of_funding(N[1].n, t.scope, &o2) == NULL);
        memset(a, 0, sizeof *a); memset(b2, 0, sizeof *b2);
    }
    /* Reviews of #124 (L2, and M1 for entries): a report of a round that left memory is resolved
     * through its exposure entry, by fd_report itself; of two entries on one outpoint (two attempts of
     * one tree), the one already ended does not take it, in either order. */
    for (int order = 0; order < 2; order++) {
        gz_node_t *c = N[1].n;
        size_t n0 = c->sign->n_exposures;
        gz_sign_exposed_t *x = &c->sign->exposed[n0 + (order ? 1 : 0)], *y = &c->sign->exposed[n0 + (order ? 0 : 1)];
        gz_fund_report_t rep;
        gz_action_list_t l;
        CHECK(c->fund_on && n0 + 2 <= GZ_SIGN_MAX_EXPOSURES);
        memset(x, 0, sizeof *x); memset(y, 0, sizeof *y);
        for (int k = 0; k < 2; k++) {
            c->sign->exposures[n0 + k].funding.vout = o2.vout;
            memcpy(c->sign->exposures[n0 + k].funding.txid, o2.txid, 32);
        }
        memset(x->round_id, 0xc1, 32); x->state = GZ_SIGN_ROUND_LIVE;          /* attempt 1: ended */
        memset(y->round_id, 0xc2, 32); y->state = GZ_SIGN_ROUND_UNFINISHED;    /* attempt 2: left memory, unresolved */
        x->has_scope = y->has_scope = 1; memcpy(x->scope, t.scope, 32); memcpy(y->scope, t.scope, 32);
        c->sign->n_exposures = n0 + 2;
        CHECK(gz_fd_exposed_of_funding(c, t.scope, &o2) == y->round_id);
        memset(&rep, 0, sizeof rep);
        rep.kind = GZ_FUND_R_DEAD; memcpy(rep.scope, t.scope, 32); rep.funding = o2;
        gz_action_list_init(&l, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(c->fund->cfg.hooks.report(c->fund->cfg.hooks.ctx, &rep, &l) == GZ_OK);
        /* attempt 2 resolved Dead: its entry leaves the set (C4(d)); attempt 1's stays Live */
        CHECK(c->sign->n_exposures == n0 + 1 && c->sign->exposed[n0].state == GZ_SIGN_ROUND_LIVE &&
              c->sign->exposed[n0].round_id[0] == 0xc1);
        memset(&c->sign->exposed[n0], 0, 2 * sizeof c->sign->exposed[0]);
        memset(&c->sign->exposures[n0], 0, 2 * sizeof c->sign->exposures[0]);
        c->sign->n_exposures = n0;
    }
    w_free(1);
}

/* revclose1 L1: a cooperative close's round (purpose 4) shares its factory's funding outpoint and lobby with
 * the creation round, and ends only by the chain (closeslot.c: Closed or Dead). A funding report on that
 * outpoint, late or forged, resolves no close: held or left memory, the close keeps its state and the member's
 * partial signature stays out (paused). The same entry as a creation's takes the report (the filter is live). */
static void test_report_skips_close(void)
{
    terms_t t;
    gz_outpoint_t o2;
    gz_fund_report_t rep;
    gz_action_list_t l;
    uint8_t got[32];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 5202);
    gz_node_t *c = N[1].n;
    CHECK(c->fund_on);
    memset(&o2, 0x22, sizeof o2); o2.vout = 0;
    memset(&rep, 0, sizeof rep);
    memcpy(rep.scope, t.scope, 32); rep.funding = o2;
    /* held: the creation round Live, the close Complete with this member's partial signature out */
    gz_sign_round_t *cr = &c->sign->rounds[0], *cl = &c->sign->rounds[1];
    memset(cr, 0, sizeof *cr); memset(cl, 0, sizeof *cl);
    cr->state = GZ_SIGN_ROUND_LIVE; cr->def.purpose = GZ_SIGN_PURPOSE_CREATION; memset(cr->id, 0xa1, 32);
    cl->state = GZ_SIGN_ROUND_COMPLETE; cl->def.purpose = GZ_SIGN_PURPOSE_CLOSE; cl->ever_partial = 1; memset(cl->id, 0xc1, 32);
    for (int k = 0; k < 2; k++) {
        gz_sign_round_t *r = k ? cl : cr;
        memcpy(r->def.outer_digest, t.scope, 32); memcpy(r->def.funding_txid, o2.txid, 32); r->def.funding_vout = o2.vout;
    }
    CHECK(gz_sign_partials_out(c->sign, t.scope) == GZ_SIGN_OUT_THIS);
    CHECK(gz_fd_round_of_funding(c, t.scope, &o2) == NULL);
    for (int kind = 0; kind < 2; kind++) {
        rep.kind = kind ? GZ_FUND_R_DEAD : GZ_FUND_R_LIVE;
        CHECK(gz_fd_report_round(c, &rep, got) == 0);
        gz_action_list_init(&l, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(c->fund->cfg.hooks.report(c->fund->cfg.hooks.ctx, &rep, &l) == GZ_OK);
        CHECK(cl->state == GZ_SIGN_ROUND_COMPLETE && cr->state == GZ_SIGN_ROUND_LIVE);
        CHECK(gz_sign_partials_out(c->sign, t.scope) == GZ_SIGN_OUT_THIS);
    }
    cl->def.purpose = GZ_SIGN_PURPOSE_CREATION;                              /* as a creation's: found */
    CHECK(gz_fd_round_of_funding(c, t.scope, &o2) == cl);
    rep.kind = GZ_FUND_R_DEAD;
    CHECK(gz_fd_report_round(c, &rep, got) == 1 && !memcmp(got, cl->id, 32));
    memset(cr, 0, sizeof *cr); memset(cl, 0, sizeof *cl);
    /* left memory: only the close's exposure entry, Unfinished, on the outpoint */
    {
        size_t n0 = c->sign->n_exposures;
        gz_sign_exposed_t *x = &c->sign->exposed[n0];
        CHECK(n0 + 1 <= GZ_SIGN_MAX_EXPOSURES);
        memset(x, 0, sizeof *x);
        memset(&c->sign->exposures[n0], 0, sizeof c->sign->exposures[n0]);
        memcpy(c->sign->exposures[n0].funding.txid, o2.txid, 32);
        c->sign->exposures[n0].funding.vout = o2.vout;
        memset(x->round_id, 0xc2, 32); x->state = GZ_SIGN_ROUND_UNFINISHED; x->purpose = GZ_SIGN_PURPOSE_CLOSE;
        x->has_scope = 1; memcpy(x->scope, t.scope, 32);
        c->sign->n_exposures = n0 + 1;
        CHECK(gz_sign_partials_out(c->sign, t.scope) == GZ_SIGN_OUT_THIS);
        CHECK(gz_fd_exposed_of_funding(c, t.scope, &o2) == NULL);
        rep.kind = GZ_FUND_R_DEAD;
        CHECK(gz_fd_report_round(c, &rep, got) == 0);
        gz_action_list_init(&l, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(c->fund->cfg.hooks.report(c->fund->cfg.hooks.ctx, &rep, &l) == GZ_OK);
        CHECK(c->sign->n_exposures == n0 + 1 && x->state == GZ_SIGN_ROUND_UNFINISHED && x->round_id[0] == 0xc2);
        CHECK(gz_sign_partials_out(c->sign, t.scope) == GZ_SIGN_OUT_THIS);
        x->purpose = GZ_SIGN_PURPOSE_CREATION;                               /* as a creation's: found */
        CHECK(gz_fd_exposed_of_funding(c, t.scope, &o2) == x->round_id);
        memset(x, 0, sizeof *x);
        memset(&c->sign->exposures[n0], 0, sizeof c->sign->exposures[n0]);
        c->sign->n_exposures = n0;
    }
    w_free(1);
}

/* A forged exposure entry of the signing engine at index i: left memory in `state`, round id
 * bytes `id`, funding txid bytes `ftx` (output 0), its inputs in[0..n). */
static void ex_forge(gz_node_t *c, size_t i, uint8_t state, uint8_t id, uint8_t ftx, const uint8_t (*in)[36], uint8_t n)
{
    gz_sign_exposed_t *x = &c->sign->exposed[i];
    memset(x, 0, sizeof *x);
    memset(&c->sign->exposures[i], 0, sizeof c->sign->exposures[0]);
    memset(x->round_id, id, 32);
    x->state = state;
    x->n_fin = n;
    for (uint8_t k = 0; k < n; k++) memcpy(x->fin[k], in[k], 36);
    memset(c->sign->exposures[i].funding.txid, ftx, 32);
}

/* An acked factory of funding txid bytes `ftx` (vout 0, the all-zero tree digest) in the funding engine's table,
 * as a member's ack gives it (gz_fd_member_acked): a Complete round's exposure entry is then not followed (fd_exposure_open), since
 * its factory follows its funding (re-review B of #137: a Complete round without one is). 0 to remove it. */
static void ex_factory(gz_node_t *c, uint8_t ftx, int on)
{
    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
        gz_fund_factory_t *x = &c->fund->fac[k];
        if (!on && x->used && x->funding.txid[0] == ftx && x->funding.txid[31] == ftx && x->deadline == 900000) {
            memset(x, 0, sizeof *x);
            return;
        }
        if (on && !x->used) {
            memset(x, 0, sizeof *x);
            x->used = 1; x->state = GZ_FUND_ST_ACKED;
            memset(x->scope, 0x97, 32); memset(x->funding.txid, ftx, 32);
            x->deadline = 900000;
            /* round 4: an ack saves the round's tree digest, and only the outpoint with that tree is followed;
             * the forged rounds and exposure entries carry the all-zero digest */
            x->has_tree = 1; memset(x->tree_digest, 0, 32);
            return;
        }
    }
    CHECK(0);
}

/* Is funding txid bytes `ftx` followed by the funding engine as an exposure? */
static int ex_followed(const gz_node_t *c, uint8_t ftx)
{
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++)
        if (c->fund->exposed[i].used && c->fund->exposed[i].funding.txid[0] == ftx) return 1;
    return 0;
}

static void ex_tip(uint32_t h)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = h;
    CHECK(w_event(1, &ev) == GZ_OK);
}

static void ex_spent(const uint8_t op[36], uint32_t vout, uint8_t spender, uint32_t conf)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, op, 32);
    ev.u.chain.outpoint.vout = vout;
    memset(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = conf;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(500, 100);
}

/* A batch of two records put straight into node n's storage (a proposal and its round_started), as h_add_batch. */
static void j_batch2(int n, uint32_t t1, const uint8_t *b1, size_t l1, uint32_t t2, const uint8_t *b2, size_t l2)
{
    h_t *h = &N[n];
    h_add_batch(h, h->incarnation, ++h->seq, t1, b1, l1);
    h_batch_t *b = &h->batches[h->n_batches - 1];
    gz_record_t *r = realloc(b->recs, 2 * sizeof *r);
    uint8_t *c = malloc(l2 + 1);
    CHECK(r != NULL && c != NULL);
    if (r) b->recs = r;
    if (!r || !c) { free(c); return; }
    memcpy(c, b2, l2);
    r[1].type = t2; r[1].bytes.data = c; r[1].bytes.len = l2;
    b->n = 2;
}

/* The records an attempt of lobby `scope` of an earlier seat leaves in node n's journal, as a start reads them
 * (#141, round 3): its proposal and round_started in one batch, under a key that is not the seat's now (refused at a
 * start, S5: never resumed, never given keys), its exposure (funding outpoint txid bytes `ftx`, vout 0, its funding
 * spending `in0`; the lobby read from its round_partial_sigs' scope), and, with `end`, its round_ended. */
static void j_old_attempt(int n, const uint8_t scope[32], uint8_t id, uint8_t ftx, const uint8_t in0[36], uint8_t end)
{
    static uint8_t prop[GZ_RMSG_HEADER + 34], msg[GZ_RMSG_HEADER], b1[256], b2[256], b3[512], b4[128], tx[94];
    uint8_t rid[32], op[36], key[33], zero[72], at[8] = {0, 0, 0, 0, 0, 0, 0, 1}, one = 1, none = 0, att[2] = {0, 1};
    uint8_t item[4] = {0, 0, 0, 0}, reason[2] = {0, 0}, *p = tx;
    static const uint8_t ver[4] = {2, 0, 0, 0}, seq[4] = {0xff, 0xff, 0xff, 0xff};
    gz_rmsg_wr_t w1, w2, w3, w4;
    memset(rid, id, 32);
    memset(op, ftx, 32); op[32] = op[33] = op[34] = op[35] = 0;
    memset(key, 0x3c, 33); key[0] = 2;
    memset(zero, 0, sizeof zero);
    CHECK(gz_rmsg_header(prop, sizeof prop, GZ_SIGN_MSG_PROPOSE, scope) == GZ_RMSG_HEADER);
    prop[GZ_RMSG_HEADER] = 2; prop[GZ_RMSG_HEADER + 1] = 32; memcpy(prop + GZ_RMSG_HEADER + 2, rid, 32);
    CHECK(gz_rmsg_header(msg, sizeof msg, GZ_SIGN_MSG_PARTIALS, scope) == GZ_RMSG_HEADER);
    memcpy(p, ver, 4); p += 4;
    *p++ = 1; memcpy(p, in0, 36); p += 36; *p++ = 0; memcpy(p, seq, 4); p += 4;
    *p++ = 1; for (int k = 0; k < 8; k++) *p++ = (uint8_t)((uint64_t)100000u >> (8 * k));
    *p++ = 34; *p++ = 0x51; *p++ = 0x20; memset(p, 0x7e, 32); p += 32;
    memset(p, 0, 4); p += 4;
    CHECK((size_t)(p - tx) == sizeof tx);
    gz_rmsg_wr_init(&w1, b1, sizeof b1);
    gz_rmsg_put(&w1, 2, rid, 32); gz_rmsg_put(&w1, 4, prop, sizeof prop);
    gz_rmsg_wr_init(&w2, b2, sizeof b2);
    gz_rmsg_put(&w2, 2, rid, 32); gz_rmsg_put(&w2, 4, op, 36); gz_rmsg_put(&w2, 6, &one, 1); gz_rmsg_put(&w2, 8, att, 2);
    gz_rmsg_put(&w2, 10, &none, 1); gz_rmsg_put(&w2, 12, item, 4); gz_rmsg_put(&w2, 14, key, 33);
    gz_rmsg_wr_init(&w3, b3, sizeof b3);
    gz_rmsg_put(&w3, 2, rid, 32); gz_rmsg_put(&w3, 4, &none, 1); gz_rmsg_put(&w3, 6, op, 36); gz_rmsg_put(&w3, 8, tx, sizeof tx);
    gz_rmsg_put(&w3, 10, zero, 32); gz_rmsg_put(&w3, 12, zero, 72); gz_rmsg_put(&w3, 14, at, 8); gz_rmsg_put(&w3, 16, msg, sizeof msg);
    gz_rmsg_wr_init(&w4, b4, sizeof b4);
    gz_rmsg_put(&w4, 2, rid, 32); gz_rmsg_put(&w4, 4, &end, 1); gz_rmsg_put(&w4, 6, reason, 2); gz_rmsg_put(&w4, 10, &none, 1);
    CHECK(gz_rmsg_wr_ok(&w1) && gz_rmsg_wr_ok(&w2) && gz_rmsg_wr_ok(&w3) && gz_rmsg_wr_ok(&w4));
    j_batch2(n, GZ_SIGN_REC_ROUND_PROPOSAL, b1, w1.n, GZ_SIGN_REC_ROUND_STARTED, b2, w2.n);
    h_add_batch(&N[n], N[n].incarnation, ++N[n].seq, GZ_SIGN_REC_EXPOSURE, b3, w3.n);
    if (end) h_add_batch(&N[n], N[n].incarnation, ++N[n].seq, GZ_SIGN_REC_ROUND_ENDED, b4, w4.n);
}

/* Reviews A and B of #141, M1 (safety-rule.md C7 "Closed seat", exit.md 3.4, messages.md 6.4 BD2): a member
 * restored from its words while an attempt of its old seat is unresolved does not join the lobby again while that
 * attempt is followed. The join is refused at once with closed_seat_followed, rather than taken and then left
 * unready under the watch budget: nothing is saved or sent, the stale seat stays left out, and the old attempt is
 * still followed. First a Complete attempt the restore's drop keeps (partial signatures out, unresolved), then an
 * Active one the drop makes Abandoned (reason 12). Once that one is Dead (input 0's spender buried), the join is
 * taken: a new seat of the current epoch, and the stale one closed (BD2). */
static void test_k1_rejoin_while_followed(void)
{
    terms_t t;
    uint8_t in[2][36];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 4, 3, 3175);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200);
    w_run(3000, 100);
    slot_t *s = slot(1, &t);
    CHECK(s && member_ready(1, &t) == 1);
    if (!s) { w_free(1); return; }
    uint32_t e0 = s->key_epoch;
    /* a restore from the words: a new epoch, the seat stale and left out */
    N[1].restored = 1;
    CHECK(w_restart(1) == GZ_OK);
    N[1].restored = 0;
    gz_node_t *c = N[1].n;
    CHECK(c->np.epoch != e0 && slot(1, &t) == NULL && left_out(1, &t) != NULL && c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on || !left_out(1, &t)) { w_free(1); return; }
    size_t n0 = c->sign->n_exposures;
    CHECK(n0 + 1 < GZ_SIGN_MAX_EXPOSURES);
    if (n0 + 1 >= GZ_SIGN_MAX_EXPOSURES) { w_free(1); return; }
    for (int i = 0; i < 2; i++) { memset(in[i], 0x60 + i, 36); in[i][32] = in[i][33] = in[i][34] = in[i][35] = 0; }
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    CHECK(r->state == GZ_SIGN_ROUND_FREE);
    size_t opened = h_records_of(&N[1], GZ_RECORD_SLOT_OPENED), closed = h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED);
    uint32_t skipped = c->np.skipped_slots;
    size_t mark, sent0;

    /* 1. A Complete attempt of the old seat, as the restored start's drop keeps it (its ack is out) */
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_COMPLETE; r->ever_partial = 1; r->ack_tip = 1000;
    memset(r->id, 0xc1, 32);
    memcpy(r->def.outer_digest, t.scope, 32);
    memset(r->def.funding_txid, 0xe1, 32);
    r->n_fin = 1; memcpy(r->fin[0], in[1], 36);
    ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xc1, 0xe1, (const uint8_t (*)[36])&in[1], 1);
    c->sign->exposed[n0].has_scope = 1; memcpy(c->sign->exposed[n0].scope, t.scope, 32);
    c->sign->n_exposures = n0 + 1;
    gz_sign_drop_scope(c->sign, t.scope);
    CHECK(c->sign->exposed[n0].state == GZ_SIGN_ROUND_COMPLETE && !gz_sign_lobby_abandoned(c->sign, t.scope) &&
          gz_ls_partials_out(c, t.scope) == GZ_SIGN_OUT_THIS);
    mark = N[1].n_log; sent0 = NSENT;
    CHECK(member_join(1, &t) == 409 && said(1, mark, "closed_seat_followed") >= 1);   /* the person is told why */
    w_run(1000, 100);
    CHECK(slot(1, &t) == NULL && left_out(1, &t) != NULL && c->np.skipped_slots == skipped);
    CHECK(h_records_of(&N[1], GZ_RECORD_SLOT_OPENED) == opened && h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED) == closed);
    CHECK(sent_count(1, sent0, GZ_KIND_JOIN) == 0 && sent_count(1, sent0, GZ_KIND_READY) == 0);
    memset(&c->sign->exposed[n0], 0, sizeof c->sign->exposed[n0]);   /* set aside: its resolution is not this test's */
    c->sign->n_exposures = n0;

    /* 2. An Active attempt of the old seat: the drop makes it Abandoned (reason 12), and it is followed */
    memset(r, 0, sizeof *r);
    r->state = GZ_SIGN_ROUND_ACTIVE; r->ever_partial = 1;
    memset(r->id, 0xc2, 32);
    memcpy(r->def.outer_digest, t.scope, 32);
    memset(r->def.funding_txid, 0xe2, 32);
    r->n_fin = 1; memcpy(r->fin[0], in[0], 36);
    ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xc2, 0xe2, (const uint8_t (*)[36])in, 1);
    j_old_attempt(1, t.scope, 0xc2, 0xe2, in[0], 0);   /* its records, as a real round's: read back at the start below */
    c->sign->exposed[n0].has_scope = 1; memcpy(c->sign->exposed[n0].scope, t.scope, 32);
    c->sign->n_exposures = n0 + 1;
    gz_sign_drop_scope(c->sign, t.scope);
    CHECK(c->sign->exposed[n0].state == GZ_SIGN_ROUND_ABANDONED && gz_sign_lobby_abandoned(c->sign, t.scope) &&
          gz_ls_partials_out(c, t.scope) == GZ_SIGN_OUT_NONE);
    ex_tip(1001);
    CHECK(ex_followed(c, 0xe2));                                      /* who is followed: the old attempt (C4(d)) */
    mark = N[1].n_log; sent0 = NSENT;
    CHECK(member_join(1, &t) == 409 && said(1, mark, "closed_seat_followed") >= 1);
    w_run(1000, 100);
    CHECK(slot(1, &t) == NULL && left_out(1, &t) != NULL && c->np.skipped_slots == skipped && ex_followed(c, 0xe2));
    CHECK(h_records_of(&N[1], GZ_RECORD_SLOT_OPENED) == opened && h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED) == closed);
    CHECK(sent_count(1, sent0, GZ_KIND_JOIN) == 0 && sent_count(1, sent0, GZ_KIND_READY) == 0);
    /* input 0 spent by another transaction, not yet buried: still followed, still refused */
    ex_spent(in[0], 0, 0x77, 2);
    mark = N[1].n_log;
    CHECK(ex_followed(c, 0xe2) && member_join(1, &t) == 409 && said(1, mark, "closed_seat_followed") >= 1);
    CHECK(slot(1, &t) == NULL && left_out(1, &t) != NULL);
    /* buried: the old attempt is Dead, no longer followed, and the join is taken */
    ex_spent(in[0], 0, 0x77, 3);
    CHECK(!gz_sign_lobby_abandoned(c->sign, t.scope) && !ex_followed(c, 0xe2));
    for (size_t i = 0; i < c->sign->n_exposures; i++) CHECK(c->sign->exposed[i].round_id[0] != 0xc2);
    mark = N[1].n_log;
    CHECK(member_join(1, &t) == 200 && said(1, mark, "closed_seat_followed") == 0);
    {
        const gz_record_t *rc = last_rec(1, GZ_RECORD_SLOT_CLOSED);
        gz_bytes_t b, v;
        CHECK(rc != NULL && h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED) == closed + 1);
        if (rc) {
            b.data = rc->bytes.data; b.len = rc->bytes.len;
            CHECK(gz_rec_find(b, 6, &v) == 1 && v.len == 2 && gz_get_u16(v.data) == 0x0bd2);   /* the stale seat given up */
        }
    }
    w_run(3000, 100);
    s = slot(1, &t);
    CHECK(s && left_out(1, &t) == NULL && s->key_epoch == c->np.epoch && c->np.skipped_slots + 1 == skipped);
    CHECK(member_ready(1, &t) == 1);                                  /* the new seat takes part */
    /* Review B of #141, R2-3: a start after the taken rejoin, the old seat's attempt in the journal (its proposal and
     * round_started under the old seat's key, its exposure, its end Dead): the old attempt is neither held, nor given
     * keys, nor followed or counted again; the new seat keeps its keys and its ready; the stale seat stays closed */
    {
        uint8_t d[32];
        secp256k1_keypair f, kc;
        uint32_t e1 = c->np.epoch;
        uint64_t k1 = s ? (uint64_t)s->key_index : 0;
        size_t closed1 = h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED);
        int sec0 = NSEC[1];
        gz_terms_current_digest(t.current, t.cn, d);
        CHECK(w_restart(1) == GZ_OK);
        c = N[1].n;
        s = slot(1, &t);
        CHECK(c->np.epoch == e1 && s != NULL && left_out(1, &t) == NULL && c->sign_on);
        CHECK(s && s->key_epoch == e1 && (uint64_t)s->key_index == k1);
        CHECK(h_records_of(&N[1], GZ_RECORD_SLOT_CLOSED) == closed1);           /* nothing closed again at the start */
        for (int i = 0; c->sign_on && i < GZ_SIGN_MAX_ROUNDS; i++)
            CHECK(c->sign->rounds[i].state == GZ_SIGN_ROUND_FREE || c->sign->rounds[i].id[0] != 0xc2);   /* not resumed */
        for (size_t i = 0; c->sign_on && i < c->sign->n_exposures; i++) CHECK(c->sign->exposed[i].round_id[0] != 0xc2);
        CHECK(c->sign_on && !gz_sign_lobby_abandoned(c->sign, t.scope) && gz_ls_partials_out(c, t.scope) == GZ_SIGN_OUT_NONE);
        CHECK(c->fund_on && !ex_followed(c, 0xe2));
        CHECK(gz_sg_keys(c, t.scope, d, &f, &kc) == 1);                         /* the new seat's keys */
        CHECK(secrets_at(1, sec0, e0) == 0);                                     /* none under the old epoch */
        w_run(3000, 100);
        CHECK(slot(1, &t) != NULL && member_ready(1, &t) == 1);
    }
    no_errors(1);
    w_free(1);
}

/* #123's S9: a member that released partial signatures for attempt 1 and never acked it (the host
 * gave it up: Unfinished, later Abandoned) follows that exposure's funding inputs. When the next
 * attempt's funding, which spends attempt 1's input 0 (H11), is buried, attempt 1 is resolved
 * Dead (C4(d)), and its exposure entry and watches go. Taken at a new tip only, one per tip, held
 * or left memory; never an exposure of a Complete round (its acked factory's) or one without
 * inputs; one spent by its own funding is settled and never taken again, so a later one is
 * (reviews of #128, M1); one whose round is taken up again is let go; those waiting for room are
 * counted once; after a restart the funding engine takes them afresh. */
static void test_exposure_dead_by_spend(void)
{
    terms_t t;
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 5203);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    size_t n0 = c->sign->n_exposures, w0 = c->fund->n_watches;
    gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], *k = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
    uint8_t in[8][36];
    for (int i = 0; i < 8; i++) { memset(in[i], 0x50 + i, 36); in[i][32] = (uint8_t)(i & 1); in[i][33] = in[i][34] = in[i][35] = 0; }
    memset(r, 0, sizeof *r); memset(k, 0, sizeof *k);
    /* attempt 1: partial signatures out, given up by the host: Unfinished, held */
    r->state = GZ_SIGN_ROUND_UNFINISHED; r->ever_partial = 1;
    memset(r->id, 0xd1, 32);
    memcpy(r->def.outer_digest, t.scope, 32);
    memset(r->def.funding_txid, 0xf1, 32); r->def.funding_vout = 0;
    r->n_fin = 1; memcpy(r->fin[0], in[0], 36);
    /* another lobby's acked attempt, Complete: its acked factory's, never followed here */
    k->state = GZ_SIGN_ROUND_COMPLETE; k->ever_partial = 1; k->ack_tip = 1000;
    memset(k->id, 0xd2, 32);
    memset(k->def.outer_digest, 0x33, 32);
    memset(k->def.funding_txid, 0xf2, 32); k->def.funding_vout = 0;
    k->n_fin = 1; memcpy(k->fin[0], in[0], 36);
    ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xd1, 0xf1, (const uint8_t (*)[36])in, 1);
    c->sign->exposed[n0].has_scope = 1; memcpy(c->sign->exposed[n0].scope, t.scope, 32);
    ex_forge(c, n0 + 1, GZ_SIGN_ROUND_FREE, 0xd2, 0xf2, (const uint8_t (*)[36])in, 1);
    ex_factory(c, 0xf2, 1);                                                                      /* its acked factory */
    ex_forge(c, n0 + 2, GZ_SIGN_ROUND_ABANDONED, 0xd3, 0xf3, (const uint8_t (*)[36])&in[1], 1);   /* left memory, no lobby known */
    ex_forge(c, n0 + 3, GZ_SIGN_ROUND_ABANDONED, 0xd6, 0xf6, NULL, 0);                            /* no inputs kept */
    c->sign->n_exposures = n0 + 4;
    /* not before a new tip: another chain event takes nothing */
    {
        gz_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.kind = GZ_EVENT_CHAIN;
        ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
        ev.u.chain.height = 1000;
        CHECK(w_event(1, &ev) == GZ_OK);
        CHECK(!ex_followed(c, 0xf1) && c->fund->n_watches == w0);
    }
    ex_tip(1001);                                                      /* one per tip: attempt 1's */
    CHECK(ex_followed(c, 0xf1) && !ex_followed(c, 0xf3) && c->fund->n_watches == w0 + 1);
    CHECK(c->fund->exposed[0].depth == gz_exit_signet().B);
    ex_tip(1002);                                                      /* then the one that left memory */
    CHECK(ex_followed(c, 0xf3) && c->fund->n_watches == w0 + 2);
    ex_tip(1003);                                                      /* never the Complete round's, nor one without inputs */
    CHECK(!ex_followed(c, 0xf2) && !ex_followed(c, 0xf6) && c->fd_exposed_waiting == 0);
    /* attempt 2's funding spends input 0: shallow first, then buried */
    ex_spent(in[0], 0, 0x77, 2);
    CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED);
    ex_spent(in[0], 0, 0x77, 3);
    CHECK(r->state == GZ_SIGN_ROUND_DEAD);                             /* C4(d) */
    for (size_t i = 0; i < c->sign->n_exposures; i++) CHECK(c->sign->exposed[i].round_id[0] != 0xd1);   /* its C7 record left */
    CHECK(!ex_followed(c, 0xf1) && c->fund->n_watches == w0 + 1);
    /* the one that left memory: spent by its own funding, buried: not Dead, settled */
    ex_spent(in[1], 1, 0xf3, 3);
    CHECK(!ex_followed(c, 0xf3) && c->fund->n_watches == w0);
    int still = 0;
    for (size_t i = 0; i < c->sign->n_exposures; i++)
        still |= c->sign->exposed[i].round_id[0] == 0xd3 && c->sign->exposed[i].state == GZ_SIGN_ROUND_ABANDONED;
    CHECK(still);
    /* M1: two more tips; the settled one is not taken again, and a later one is */
    size_t m = c->sign->n_exposures;
    ex_forge(c, m, GZ_SIGN_ROUND_ABANDONED, 0xd4, 0xf4, (const uint8_t (*)[36])&in[2], 1);
    c->sign->n_exposures = m + 1;
    ex_tip(1004);
    CHECK(!ex_followed(c, 0xf3) && ex_followed(c, 0xf4));
    ex_tip(1005);
    CHECK(!ex_followed(c, 0xf3) && ex_followed(c, 0xf4) && c->fund->n_watches == w0 + 1);
    /* a held round followed, then taken up again (Active): let go at the next tip */
    gz_sign_round_t *g = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 3];
    memset(g, 0, sizeof *g);
    g->state = GZ_SIGN_ROUND_UNFINISHED; g->ever_partial = 1;
    memset(g->id, 0xd7, 32);
    memset(g->def.outer_digest, 0x44, 32);
    memset(g->def.funding_txid, 0xf7, 32);
    g->n_fin = 1; memcpy(g->fin[0], in[3], 36);
    m = c->sign->n_exposures;
    ex_forge(c, m, GZ_SIGN_ROUND_FREE, 0xd7, 0xf7, (const uint8_t (*)[36])&in[3], 1);
    c->sign->n_exposures = m + 1;
    ex_tip(1006);
    CHECK(ex_followed(c, 0xf7));
    g->state = GZ_SIGN_ROUND_ACTIVE;
    ex_tip(1007);
    CHECK(!ex_followed(c, 0xf7) && ex_followed(c, 0xf4) && c->fund->n_watches == w0 + 1);
    memset(g, 0, sizeof *g);
    c->sign->n_exposures = m;
    /* more open exposures than room: those waiting are counted once each, and the count does not grow */
    m = c->sign->n_exposures;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED + 2; i++) {
        uint8_t op[1][36];
        memset(op[0], (uint8_t)(0x90 + i), 36); op[0][32] = op[0][33] = op[0][34] = op[0][35] = 0;
        ex_forge(c, m + i, GZ_SIGN_ROUND_ABANDONED, (uint8_t)(0xa0 + i), (uint8_t)(0xb0 + i), (const uint8_t (*)[36])op, 1);
    }
    c->sign->n_exposures = m + GZ_FUND_MAX_EXPOSED + 2;
    for (uint32_t h = 1008; h < 1008 + GZ_FUND_MAX_EXPOSED + 2; h++) ex_tip(h);
    size_t open = 0, followed = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) followed += c->fund->exposed[i].used;
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED + 2; i++) open += !ex_followed(c, (uint8_t)(0xb0 + i));
    uint64_t full0 = c->fund->exposed_full;
    CHECK(followed == GZ_FUND_MAX_EXPOSED && gz_fund_exposed_room(c->fund) == 0 && c->fd_exposed_waiting == open && open == 3);
    ex_tip(1100);
    CHECK(c->fd_exposed_waiting == open && c->fund->exposed_full == full0);   /* counted once; not asked while full */
    memset(r, 0, sizeof *r); memset(k, 0, sizeof *k);
    w_free(1);
}

/* After a restart (review A of #128): the funding engine follows nothing (memory only), and takes
 * the exposures the signing engine restored from its journal afresh, at the first tip. (The forged
 * entry stands for one restored from its record; the records themselves are the signing tests'.) */
static void test_exposure_after_restart(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    CHECK(w_restart(1) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    CHECK(gz_fund_exposed_room(c->fund) == GZ_FUND_MAX_EXPOSED);
    uint8_t in[1][36];
    memset(in[0], 0x58, 36); in[0][32] = in[0][33] = in[0][34] = in[0][35] = 0;
    size_t m = c->sign->n_exposures;
    ex_forge(c, m, GZ_SIGN_ROUND_ABANDONED, 0xd8, 0xf8, (const uint8_t (*)[36])in, 1);
    c->sign->n_exposures = m + 1;
    ex_tip(1200);
    CHECK(ex_followed(c, 0xf8));
    memset(&c->sign->exposed[m], 0, sizeof c->sign->exposed[0]);
    memset(&c->sign->exposures[m], 0, sizeof c->sign->exposures[0]);
    c->sign->n_exposures = m;
    w_free(1);
}

/* Follow-up to #128: the scan for the next exposure to follow starts after the one given last, so
 * an exposure early in the table that comes back at every tip (a settled one forgotten past the
 * ring) cannot starve the later ones; and one exposure is let go per tip. */
static void test_exposure_rotation_letgo(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    size_t n0 = c->sign->n_exposures;
    uint8_t in[4][36];
    for (int i = 0; i < 4; i++) { memset(in[i], 0x60 + i, 36); in[i][32] = in[i][33] = in[i][34] = in[i][35] = 0; }
    gz_sign_round_t *g0 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1], *g1 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
    memset(g0, 0, sizeof *g0); memset(g1, 0, sizeof *g1);
    g0->state = GZ_SIGN_ROUND_COMPLETE; g0->ack_tip = 2000; g0->ever_partial = 1; memset(g0->id, 0xe0, 32); memset(g0->def.outer_digest, 0x44, 32);
    g1->state = GZ_SIGN_ROUND_UNFINISHED; g1->ever_partial = 1; memset(g1->id, 0xe1, 32); memset(g1->def.outer_digest, 0x44, 32);
    ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xe0, 0xc0, (const uint8_t (*)[36])&in[0], 1);   /* held, acked: not open */
    ex_factory(c, 0xc0, 1);                                                                /* (its acked factory follows it) */
    ex_forge(c, n0 + 1, GZ_SIGN_ROUND_FREE, 0xe1, 0xc1, (const uint8_t (*)[36])&in[1], 1);
    c->sign->n_exposures = n0 + 2;
    ex_tip(2001);
    CHECK(ex_followed(c, 0xc1) && !ex_followed(c, 0xc0));
    ex_factory(c, 0xc0, 0);
    g0->state = GZ_SIGN_ROUND_UNFINISHED;                                                  /* now open, earlier in the table */
    ex_forge(c, n0 + 2, GZ_SIGN_ROUND_ABANDONED, 0xe2, 0xc2, (const uint8_t (*)[36])&in[2], 1);   /* and one later */
    c->sign->n_exposures = n0 + 3;
    ex_tip(2002);
    CHECK(ex_followed(c, 0xc2) && !ex_followed(c, 0xc0));                                  /* after the last given */
    ex_tip(2003);
    CHECK(ex_followed(c, 0xc0));                                                           /* then round again */
    /* two rounds that leave the states followed at once: one let go per tip */
    g0->state = GZ_SIGN_ROUND_COMPLETE; g0->ack_tip = 2000;   /* (acked: no deadline before 2036) */
    g1->state = GZ_SIGN_ROUND_COMPLETE; g1->ack_tip = 2000;
    ex_factory(c, 0xc0, 1); ex_factory(c, 0xc1, 1);           /* their acked factories follow them */
    ex_tip(2004);
    CHECK(ex_followed(c, 0xc0) + ex_followed(c, 0xc1) == 1 && ex_followed(c, 0xc2));
    ex_tip(2005);
    CHECK(!ex_followed(c, 0xc0) && !ex_followed(c, 0xc1) && ex_followed(c, 0xc2));
    ex_factory(c, 0xc0, 0); ex_factory(c, 0xc1, 0);
    memset(g0, 0, sizeof *g0); memset(g1, 0, sizeof *g1);
    memset(&c->sign->exposed[n0], 0, 3 * sizeof c->sign->exposed[0]);
    memset(&c->sign->exposures[n0], 0, 3 * sizeof c->sign->exposures[0]);
    c->sign->n_exposures = n0;
    w_free(1);
}

/* A round_abort for round `id` under `scope` (reason 4: the attempt ended), signed with `kp` (NULL: no
 * signature), as received by node n's signing engine on the link (local, remote); its actions in *l. */
/* A round message's signature by `kp` over digest `d`: the one place these tests sign one. 1 on success. */
static int rmsg_sign(const secp256k1_keypair *kp, const uint8_t d[32], uint8_t sig[64])
{
    return secp256k1_schnorrsig_sign32(TCTX, sig, d, kp, NULL) == 1;
}

static gz_status_t ha_deliver(int n, const uint8_t id[32], const uint8_t scope[32], const secp256k1_keypair *kp,
                              const uint8_t local[33], const uint8_t remote[33], gz_action_list_t *l)
{
    static uint8_t rec[256];
    uint8_t d[32], sig[64], why[2] = {0, 4};
    gz_rmsg_wr_t w;
    gz_event_t ev;
    gz_rmsg_wr_init(&w, rec, sizeof rec);
    gz_rmsg_put(&w, 2, id, 32);
    gz_rmsg_put(&w, 4, why, 2);
    if (kp) {
        gz_rmsg_hash(GZ_SIGN_MSG_ABORT, scope, w.p, w.n, d);
        if (!rmsg_sign(kp, d, sig)) return GZ_ERR_BUG;
        gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    }
    if (!gz_rmsg_wr_ok(&w)) return GZ_ERR_BUG;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    memcpy(ev.u.message.link.local.key, local, 33);
    memcpy(ev.u.message.link.remote.key, remote, 33);
    ev.u.message.kind = GZ_SIGN_MSG_ABORT;
    memcpy(ev.u.message.scope, scope, 32);
    ev.u.message.records.data = rec;
    ev.u.message.records.len = w.n;
    gz_action_list_init(l, N[n].slots, GZ_NODE_LIST_ACTIONS, N[n].bytes, GZ_NODE_LIST_BYTES);
    return gz_sign_handle(N[n].n->sign, &ev, l);
}

/* The round_abort messages among the actions. */
static size_t ha_aborts(const gz_action_list_t *l)
{
    size_t k = 0;
    for (size_t i = 0; i < l->count; i++) k += l->slots[i].kind == GZ_ACTION_SEND && l->slots[i].u.send.kind == GZ_SIGN_MSG_ABORT;
    return k;
}

/* A held member round of node c's engine in slot `slot`: round id bytes `id`, participant 0's key `hpub`,
 * the member's `mpub`, in `state`, its one tier in `tier_state`, partial signatures out, why `why`. */
static gz_sign_round_t *ha_round(gz_node_t *c, int slot, uint8_t id, const uint8_t hpub[33], const uint8_t mpub[33],
                                 const uint8_t scope[32], uint8_t state, uint8_t tier_state, uint8_t why)
{
    gz_sign_round_t *r = &c->sign->rounds[slot];
    memset(r, 0, sizeof *r);
    r->state = state; r->ever_partial = 1; r->why = why;
    r->def.n_tiers = 1; r->tier = 0; r->tier_state[0] = tier_state;
    r->def.n_participants = 2; r->me = 1;
    memcpy(r->def.participants[0].contribution_key, hpub, 33);
    memcpy(r->def.participants[1].contribution_key, mpub, 33);
    memset(r->id, id, 32);
    memcpy(r->def.outer_digest, scope, 32);
    memset(r->def.funding_txid, (uint8_t)(id + 0x20), 32);
    return r;
}

/* #123's S9 on regtest: the host cancels attempt 1 at its last partial signatures and sends each
 * member its signed round_abort. A member holding the round Signed (its partial signatures for the
 * last tier out, the result not come) makes it Unfinished then (signing-round.md section 7;
 * messages.md 7.9), with no abort sent back and one Retry to its lobby, so that the funding engine
 * follows its funding inputs from the next tip, and the burial of attempt 2's funding, which spends
 * attempt 1's input 0, makes attempt 1 Dead (C4(d)). Before, the abort changed nothing in Signed:
 * the round stayed Active until the step timeout, past the burial, and no exposure of an Active
 * round is followed, so attempt 1 never became Dead. An abort without the host's signature, with
 * another key's, or on another link changes nothing; nor does one to a round already Unfinished
 * (its reason stays). One to a member that holds the last tier's result, round_complete not come,
 * is the same as in Signed (review A of #133, L4). */
static void test_exposure_host_abort_signed(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    /* the host's contribution key (participant 0), which signs its round_abort; another key */
    secp256k1_keypair kp, kx;
    secp256k1_xonly_pubkey xk;
    uint8_t hsec[32], xsec[32], hpub[33], mpub[33], opub[33], scope[32], in[1][36];
    memset(hsec, 0x4b, 32);
    memset(xsec, 0x4c, 32);
    CHECK(secp256k1_keypair_create(TCTX, &kp, hsec) == 1 && secp256k1_keypair_xonly_pub(TCTX, &xk, NULL, &kp) == 1);
    CHECK(secp256k1_keypair_create(TCTX, &kx, xsec) == 1);
    hpub[0] = 2;
    CHECK(secp256k1_xonly_pubkey_serialize(TCTX, hpub + 1, &xk) == 1);
    memset(mpub, 0x5c, 33); mpub[0] = 3;
    memset(opub, 0x5d, 33); opub[0] = 2;
    memset(scope, 0x3d, 32);
    memset(in[0], 0x5e, 36); in[0][32] = in[0][33] = in[0][34] = in[0][35] = 0;
    size_t n0 = c->sign->n_exposures;
    gz_action_list_t l;
    uint64_t lost = c->sg_lost;   /* the lobby's outcomes: no lobby holds this scope, so each is counted here */
    /* attempt 1, held: Signed in its last tier, the exposure saved with its funding's input 0 */
    gz_sign_round_t *r = ha_round(c, GZ_SIGN_MAX_ROUNDS - 1, 0xd9, hpub, mpub, scope, GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_TIER_SIGNED, 0);
    r->n_fin = 1; memcpy(r->fin[0], in[0], 36);
    ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xd9, 0xf9, (const uint8_t (*)[36])in, 1);
    c->sign->exposed[n0].has_scope = 1; memcpy(c->sign->exposed[n0].scope, scope, 32);
    c->sign->n_exposures = n0 + 1;
    ex_tip(1300);
    CHECK(!ex_followed(c, 0xf9));                                      /* Active: its result may still come */
    /* not the host's: no signature, another key's signature, or the host's on another link */
    CHECK(ha_deliver(1, r->id, scope, NULL, mpub, hpub, &l) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->why == 0 && ha_aborts(&l) == 0 && c->sg_lost == lost);
    CHECK(ha_deliver(1, r->id, scope, &kx, mpub, hpub, &l) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->why == 0 && ha_aborts(&l) == 0 && c->sg_lost == lost);
    CHECK(ha_deliver(1, r->id, scope, &kp, mpub, opub, &l) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && r->why == 0 && ha_aborts(&l) == 0 && c->sg_lost == lost);
    /* the host's signed round_abort on the round's own link: Unfinished, nothing sent back, one Retry */
    CHECK(ha_deliver(1, r->id, scope, &kp, mpub, hpub, &l) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED && r->why == GZ_SIGN_WHY_HOST_ABORT);   /* never Aborted */
    CHECK(ha_aborts(&l) == 0 && c->sg_lost == lost + 1);
    /* again: nothing more */
    CHECK(ha_deliver(1, r->id, scope, &kp, mpub, hpub, &l) == GZ_OK);
    CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED && r->why == GZ_SIGN_WHY_HOST_ABORT && ha_aborts(&l) == 0 && c->sg_lost == lost + 1);
    /* a round already Unfinished (the step timeout): its reason stays, nothing sent, no Retry */
    gz_sign_round_t *u = ha_round(c, GZ_SIGN_MAX_ROUNDS - 2, 0xda, hpub, mpub, scope, GZ_SIGN_ROUND_UNFINISHED, GZ_SIGN_TIER_SIGNED,
                                  GZ_SIGN_WHY_DEADLINE);
    CHECK(ha_deliver(1, u->id, scope, &kp, mpub, hpub, &l) == GZ_OK);
    CHECK(u->state == GZ_SIGN_ROUND_UNFINISHED && u->why == GZ_SIGN_WHY_DEADLINE && ha_aborts(&l) == 0 && c->sg_lost == lost + 1);
    /* the last tier's result held, round_complete not come: as in Signed */
    gz_sign_round_t *h = ha_round(c, GZ_SIGN_MAX_ROUNDS - 3, 0xdb, hpub, mpub, scope, GZ_SIGN_ROUND_ACTIVE, GZ_SIGN_TIER_DONE, 0);
    CHECK(ha_deliver(1, h->id, scope, &kp, mpub, hpub, &l) == GZ_OK);
    CHECK(h->state == GZ_SIGN_ROUND_UNFINISHED && h->why == GZ_SIGN_WHY_HOST_ABORT && ha_aborts(&l) == 0 && c->sg_lost == lost + 2);
    memset(u, 0, sizeof *u);
    memset(h, 0, sizeof *h);
    ex_tip(1301);                                                      /* followed from the next tip */
    CHECK(ex_followed(c, 0xf9));
    /* attempt 2's funding spends input 0: buried, attempt 1 is reported Dead */
    ex_spent(in[0], 0, 0x79, 3);
    CHECK(r->state == GZ_SIGN_ROUND_DEAD);                             /* C4(d) */
    for (size_t i = 0; i < c->sign->n_exposures; i++) CHECK(c->sign->exposed[i].round_id[0] != 0xd9);   /* its C7 record left */
    CHECK(!ex_followed(c, 0xf9));
    memset(r, 0, sizeof *r);
    c->sign->n_exposures = n0;
    w_free(1);
}

/* A host's signed round message under `scope` (records: the round id, then `why` if given), as the
 * member's node takes it on its lobby's link `l`. */
static void rv_host_msg(const lt_key_t *hk, const gz_link_t *l, uint16_t kind, const uint8_t scope[32], const uint8_t id[32],
                        const uint8_t *why)
{
    uint8_t rec[256], d[32], sig[64];
    gz_rmsg_wr_t w;
    gz_event_t ev;
    gz_rmsg_wr_init(&w, rec, sizeof rec);
    gz_rmsg_put(&w, 2, id, 32);
    if (why) gz_rmsg_put(&w, 4, why, 2);
    gz_rmsg_hash((uint8_t)kind, scope, w.p, w.n, d);
    CHECK(rmsg_sign(&hk->kp, d, sig));
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    CHECK(gz_rmsg_wr_ok(&w));
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_MESSAGE_RECEIVED;
    ev.u.message.link = *l;
    ev.u.message.kind = kind;
    memcpy(ev.u.message.scope, scope, 32);
    ev.u.message.records.data = rec;
    ev.u.message.records.len = w.n;
    CHECK(w_event(1, &ev) == GZ_OK);
}

/* The stored batch of node n holding a record of `type` whose bytes start with field 2 = `id`; -1 if none. */
static long rv_batch_of(int n, uint32_t type, const uint8_t id[32])
{
    for (size_t b = 0; b < N[n].n_batches; b++)
        for (size_t k = 0; k < N[n].batches[b].n; k++) {
            const gz_record_t *r = &N[n].batches[b].recs[k];
            if (r->type == type && r->bytes.len >= 34 && r->bytes.data[0] == 2 && r->bytes.data[1] == 32 &&
                !memcmp(r->bytes.data + 2, id, 32))
                return (long)b;
        }
    return -1;
}

static int rv_batch_has(int n, long b, uint32_t type)
{
    for (size_t k = 0; b >= 0 && k < N[n].batches[b].n; k++)
        if (N[n].batches[b].recs[k].type == type) return 1;
    return 0;
}

/* The member's acked factory of this funding txid in its funding engine, or NULL. */
static const gz_fund_factory_t *rv_factory(const gz_node_t *c, const uint8_t txid[32])
{
    for (size_t i = 0; i < GZ_FUND_MAX_FACTORIES; i++)
        if (c->fund->fac[i].used && !memcmp(c->fund->fac[i].funding.txid, txid, 32)) return &c->fund->fac[i];
    return NULL;
}

/* The id of a round's funding_unwatched item: "att_fu_" and its identifier's first 8 bytes in hex (fundslot.c;
 * re-reviews of #137, round 4: one item per round, never made from the lobby's fingerprint). */
static void fu_id(char aid[24], const uint8_t rid[32])
{
    static const char HX[] = "0123456789abcdef";
    memcpy(aid, "att_fu_", 7);
    for (int k = 0; k < 8; k++) { aid[7 + 2 * k] = HX[rid[k] >> 4]; aid[8 + 2 * k] = HX[rid[k] & 15]; }
    aid[23] = 0;
}

/* The person's attention item for an acked factory not followed (funding_unwatched, fundslot.c) of a round of this
 * lobby, held or with an exposure entry, as node n last showed it (one still up first), or NULL. att_clear forgets
 * what was shown, so that a later NULL means "not raised since" (the next one must still come with a higher
 * version). The item is the program's /status entry (code funding_unwatched; its lobby while the slot is open). */
static wview_t *unwatched_view(int n, const uint8_t scope[32])
{
    const gz_node_t *c = N[n].n;
    wview_t *w, *any = NULL;
    char aid[24];
    for (size_t i = 0; c->sign && i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state == GZ_SIGN_ROUND_FREE || memcmp(r->def.outer_digest, scope, 32) != 0) continue;
        fu_id(aid, r->id);
        if ((w = view_of(n, GZ_VIEW_ATTENTION, aid)) != NULL) {
            if (!w->gone) return w;
            any = w;
        }
    }
    for (size_t i = 0; c->sign && i < c->sign->n_exposures; i++) {
        const gz_sign_exposed_t *x = &c->sign->exposed[i];
        if (x->has_scope && memcmp(x->scope, scope, 32) != 0) continue;
        fu_id(aid, x->round_id);
        if ((w = view_of(n, GZ_VIEW_ATTENTION, aid)) != NULL) {
            if (!w->gone) return w;
            any = w;
        }
    }
    return any;
}

static void att_clear(int n, const uint8_t scope[32])
{
    wview_t *w;
    while ((w = unwatched_view(n, scope)) != NULL) { w->stale = 1; w->old = w->version; }
}

/* Is this funding txid followed by the funding engine as an exposure? */
static int rv_exposed(const gz_node_t *c, const uint8_t txid[32])
{
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++)
        if (c->fund->exposed[i].used && !memcmp(c->fund->exposed[i].funding.txid, txid, 32)) return 1;
    return 0;
}

/* Re-reviews of #137, round 5, ruling 48: once a lobby is dropped under the watch budget, none of its Abandoned attempts
 * is followed again through the exposure path, and the places they held are freed for lobbies still followed: lobby D's
 * attempts fill every exposure place, a third lobby's attempt waits for room; D dropped, D's are let go, one a tip, never
 * followed again, and the third lobby's is followed. Before, the drop changed nothing here. */
static void test_exposure_dropped_lobby(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    size_t n0 = c->sign->n_exposures, nd0 = c->fund->n_drops, still = 0;
    uint8_t dsc[32], esc[32], in[GZ_FUND_MAX_EXPOSED + 1][36];
    uint32_t h = 3000;
    memset(dsc, 0x5b, 32);
    memset(esc, 0x5c, 32);
    for (size_t i = 0; i <= GZ_FUND_MAX_EXPOSED; i++) {
        memset(in[i], (int)(0x70 + i), 36); in[i][32] = in[i][33] = in[i][34] = in[i][35] = 0;
        ex_forge(c, n0 + i, GZ_SIGN_ROUND_ABANDONED, (uint8_t)(0x80 + i), (uint8_t)(0x90 + i), (const uint8_t (*)[36])&in[i], 1);
        c->sign->exposed[n0 + i].has_scope = 1;
        memcpy(c->sign->exposed[n0 + i].scope, i < GZ_FUND_MAX_EXPOSED ? dsc : esc, 32);
    }
    c->sign->n_exposures = n0 + GZ_FUND_MAX_EXPOSED + 1;
    for (int k = 0; k < 20; k++) ex_tip(h++);
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) CHECK(ex_followed(c, (uint8_t)(0x90 + i)));
    CHECK(!ex_followed(c, (uint8_t)(0x90 + GZ_FUND_MAX_EXPOSED)) && c->fd_exposed_waiting == 1);   /* the third lobby's waits */
    /* lobby D dropped: the funding engine remembers it (its drops), and the signing engine archives its Abandoned
     * attempts in the drop's step (gz_sign_archive_scope, as fd_make_room has it done; #141, round 3) */
    memcpy(c->fund->drops[c->fund->n_drops].scope, dsc, 32);
    c->fund->drops[c->fund->n_drops].seq = ++c->fund->drop_seq;
    c->fund->n_drops++;
    {
        gz_action_list_t al;
        gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
        CHECK(gz_sign_archive_scope(c->sign, dsc, &al) == GZ_OK && al.count == 1 && al.slots[0].kind == GZ_ACTION_SAVE);
        for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) CHECK(c->sign->exposed[n0 + i].archived);
        CHECK(!c->sign->exposed[n0 + GZ_FUND_MAX_EXPOSED].archived);   /* another lobby's: not */
    }
    for (int k = 0; k < 20; k++) ex_tip(h++);
    for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) still += (size_t)ex_followed(c, (uint8_t)(0x90 + i));
    CHECK(still == 0 && ex_followed(c, (uint8_t)(0x90 + GZ_FUND_MAX_EXPOSED)) && c->fd_exposed_waiting == 0);
    CHECK(gz_fund_exposed_room(c->fund) == GZ_FUND_MAX_EXPOSED - 1);                           /* the places freed */
    {   /* round 6, ruling 49: the drops cache full of lobbies nothing is left of, one more lobby dropped: lobby D, whose
         * attempts the signing engine still holds, stays (the oldest one not needed is let go), and is still not followed */
        uint8_t other[32], s5f[32];
        size_t got = 0, freej = GZ_FUND_MAX_FACTORIES;
        gz_action_list_t al;
        memset(other, 0x5e, 32);
        memset(s5f, 0x5f, 32);
        CHECK(gz_fd_drop_needed(c, dsc) == 1 && gz_fd_drop_needed(c, esc) == 1 && gz_fd_drop_needed(c, other) == 0);
        {   /* a lobby of which the signing engine holds a round, and no exposure entry, is needed too (RULE-NODE:DROP_NEEDED_HELD) */
            uint8_t hsc[32];
            unsigned char keep[sizeof c->sign->rounds[0]];
            size_t r = GZ_SIGN_MAX_ROUNDS;
            memset(hsc, 0x5d, 32);
            for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS && r == GZ_SIGN_MAX_ROUNDS; i++)
                if (c->sign->rounds[i].state == GZ_SIGN_ROUND_FREE) r = i;
            CHECK(r < GZ_SIGN_MAX_ROUNDS && gz_fd_drop_needed(c, hsc) == 0);
            if (r < GZ_SIGN_MAX_ROUNDS) {
                memcpy(keep, &c->sign->rounds[r], sizeof keep);
                memcpy(c->sign->rounds[r].def.outer_digest, hsc, 32);
                c->sign->rounds[r].state = GZ_SIGN_ROUND_ABANDONED;
                CHECK(gz_fd_drop_needed(c, hsc) == 1);
                memcpy(&c->sign->rounds[r], keep, sizeof keep);
                CHECK(gz_fd_drop_needed(c, hsc) == 0);
            }
        }
        for (size_t k = c->fund->n_drops; k < GZ_FUND_MAX_DROPS; k++) {
            memset(c->fund->drops[k].scope, (int)(0x20 + k), 32);
            c->fund->drops[k].seq = ++c->fund->drop_seq;
        }
        c->fund->n_drops = GZ_FUND_MAX_DROPS;
        for (size_t j = 0; j < GZ_FUND_MAX_FACTORIES && freej == GZ_FUND_MAX_FACTORIES; j++)
            if (!c->fund->fac[j].used) freej = j;
        CHECK(freej < GZ_FUND_MAX_FACTORIES);
        if (freej < GZ_FUND_MAX_FACTORIES) {
            gz_fund_factory_t *x = &c->fund->fac[freej];
            memset(x, 0, sizeof *x);
            x->used = 1; x->state = GZ_FUND_ST_ABANDONED; x->seq = 999;
            memcpy(x->scope, s5f, 32); memset(x->funding.txid, 0x5f, 32);
            gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
            CHECK(gz_fund_member_drop_lobby(c->fund, s5f, &al, &got) == GZ_OK && got == 1);
        }
        CHECK(gz_fund_scope_dropped(c->fund, dsc) && gz_fund_scope_dropped(c->fund, s5f) && c->fund->drops_lost == 0 &&
              c->fund->n_drops == GZ_FUND_MAX_DROPS);
        for (int k = 0; k < 4; k++) ex_tip(h++);
        still = 0;
        for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) still += (size_t)ex_followed(c, (uint8_t)(0x90 + i));
        CHECK(still == 0);
    }
    {   /* #141, round 3: the drops cache alone decides nothing. Lobby E put in it (a dropped lobby whose attempt here is
         * not archived: a later seat's) is still followed; lobby D, out of it, is still not (its attempts archived) */
        size_t k0 = GZ_FUND_MAX_DROPS;
        for (size_t k = 0; k < c->fund->n_drops; k++)
            if (!memcmp(c->fund->drops[k].scope, dsc, 32)) k0 = k;
        CHECK(k0 < GZ_FUND_MAX_DROPS);
        if (k0 < GZ_FUND_MAX_DROPS) memcpy(c->fund->drops[k0].scope, esc, 32);
        for (int k = 0; k < 4; k++) ex_tip(h++);
        still = 0;
        for (size_t i = 0; i < GZ_FUND_MAX_EXPOSED; i++) still += (size_t)ex_followed(c, (uint8_t)(0x90 + i));
        CHECK(still == 0 && !gz_fund_scope_dropped(c->fund, dsc) && gz_fund_scope_dropped(c->fund, esc));
        CHECK(ex_followed(c, (uint8_t)(0x90 + GZ_FUND_MAX_EXPOSED)));
    }
    memset(&c->sign->exposed[n0], 0, (GZ_FUND_MAX_EXPOSED + 1) * sizeof c->sign->exposed[0]);
    memset(&c->sign->exposures[n0], 0, (GZ_FUND_MAX_EXPOSED + 1) * sizeof c->sign->exposures[0]);
    c->sign->n_exposures = n0;
    c->fund->n_drops = nd0;
    w_free(1);
}

/* Re-reviews of #137, round 5 (the list of funding_unwatched items to withdraw, past its size): with
 * GZ_NODE_FD_ATTENTION items remembered, a new one is still raised, not remembered, and counted; none remembered is
 * overwritten, so each is still withdrawn once its round no longer needs it (here the first, whose round is gone). */
static void test_attention_list_full(void)
{
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    gz_node_t *c = N[1].n;
    CHECK(c->sign_on && c->fund_on);
    if (!c->sign_on || !c->fund_on) { w_free(1); return; }
    gz_sign_round_t *q = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
    char aid[24];
    for (int k = 4; k-- > 0;) ex_tip((uint32_t)(4000 - k));   /* the start's pass over */
    CHECK(c->fd_acked_scan == 0 && c->fd_att_n == 0);
    for (size_t k = 0; k < GZ_NODE_FD_ATTENTION; k++) {   /* rounds of items raised before, none held now */
        memset(c->fd_att_round[k], 0x31, 32);
        c->fd_att_round[k][0] = (uint8_t)k;
    }
    c->fd_att_n = GZ_NODE_FD_ATTENTION;
    memset(q, 0, sizeof *q);
    q->state = GZ_SIGN_ROUND_ABANDONED; q->ack_tip = 1000;   /* acked, Abandoned, no factory followed */
    memset(q->id, 0xc5, 32); memset(q->def.outer_digest, 0x5d, 32); memset(q->def.funding_txid, 0xd5, 32);
    fu_id(aid, q->id);
    gz_fd_acked_arm(c);
    ex_tip(4001);
    CHECK(view_of(1, GZ_VIEW_ATTENTION, aid) != NULL && !view_of(1, GZ_VIEW_ATTENTION, aid)->gone);   /* raised */
    CHECK(pv_agrees(aid, "funding_unwatched"));
    CHECK(c->fd_att_lost == 1 && c->fd_att_n == GZ_NODE_FD_ATTENTION - 1);
    for (size_t k = 0; k + 1 < GZ_NODE_FD_ATTENTION; k++) CHECK((size_t)c->fd_att_round[k][0] == k + 1 && c->fd_att_round[k][1] == 0x31);
    memset(q, 0, sizeof *q);
    c->fd_att_n = 0;
    w_free(1);
}

/* The hostile suite's fund_late at the node (safety-rule.md section 2 and C11's late branch). The funding engine's seat
 * question (fd_seat_open) answers 1 only while the member's lobby slot of the scope is open and seated: 0 for another
 * scope, and 0 once the member left. A member's Abandoned factory (whole tree held, its time checks passing) whose
 * funding is buried late, through the node's own loop: with the seat open, Live late (fund-report kind 4), the round
 * resolved Live in the journal and the lobby Active; with the seat closed first, funded, not live: the round resolved
 * funded-not-live (round_ended outcome 6, its exposure record kept: C7), a line with why 2 (left), and the person's attention item
 * funded_not_live ("att_nl_" and the funding txid's first 8 bytes) naming the funding txid and why. */
static void test_fund_late_node(void)
{
    for (int closed = 0; closed < 2; closed++) {
        terms_t t;
        uint8_t other[32];
        const uint32_t ack_tip = 1000;
        w_reset();
        w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
        make_terms(&t, 3, 3, 11);
        CHECK(host_open(&t, 0) == 200);
        for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
        w_run(60000, 500);
        gz_node_t *c = N[1].n;
        CHECK(c->sign_on && c->fund_on && slot(1, &t) != NULL);
        if (!c->fund_on || !slot(1, &t)) { w_free(3); return; }
        int (*seat)(void *, const uint8_t[32]) = c->fund->cfg.hooks.seat_open;
        memset(other, 0x5e, 32);
        CHECK(seat != NULL && seat(c, t.scope) == 1 && seat(c, other) == 0);   /* RULE-NODE:SEAT_SLOT_OPEN */
        /* the member's round of the lobby, Abandoned after its ack, and its factory, Abandoned and still watched */
        gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
        memset(r, 0, sizeof *r);
        memset(r->id, 0xe7, 32);
        r->state = GZ_SIGN_ROUND_ABANDONED; r->ack_tip = ack_tip;
        memcpy(r->def.outer_digest, t.scope, 32);
        memset(r->def.funding_txid, 0xf7, 32); r->def.funding_vout = 0;
        r->def.n_participants = 4; r->me = 1;
        gz_fund_factory_t *x = NULL;
        for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES && !x; k++)
            if (!c->fund->fac[k].used) x = &c->fund->fac[k];
        CHECK(x != NULL);
        if (!x) { w_free(3); return; }
        memset(x, 0, sizeof *x);
        x->used = 1; x->seq = 77; x->state = GZ_FUND_ST_ABANDONED; x->watching = 1;
        memcpy(x->scope, t.scope, 32); memset(x->funding.txid, 0xf7, 32);
        x->amount = 200000; x->script[0] = 0x51; x->script[1] = 0x20; memset(x->script + 2, 0x7d, 32);
        x->ack_tip = ack_tip; x->deadline_blocks = 36; x->deadline = ack_tip + 36;
        x->end_height = 100000; x->own_depth = 2; x->whole_tree = 1; x->exit = gz_exit_signet();
        x->has_tree = 1;
        {   /* its funding txid watched for the funding engine, as its WATCH action asks (watches.c) */
            gz_action_t wa;
            memset(&wa, 0, sizeof wa);
            wa.kind = GZ_ACTION_WATCH_TX;
            memset(wa.u.watch_tx.txid, 0xf7, 32);
            wa.u.watch_tx.depth = gz_exit_signet().B;
            CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
            c->fund->n_watches++;
        }
        if (closed) {   /* the person leaves: the seat is closed before the burial */
            h_arg_t lv[1] = {{12, t.scope, 32}};
            CHECK(w_cmd(1, GZ_CMD_LOBBY_LEAVE, lv, 1) == 200);
            w_run(2000, 100);
            CHECK(seat(c, t.scope) == 0);                                                  /* RULE-NODE:SEAT_HELD */
        }
        size_t mark = N[1].n_log, ended0 = 0, ended1 = 0;
        for (size_t bb = 0; bb < N[1].n_batches; bb++)
            for (size_t k = 0; k < N[1].batches[bb].n; k++) ended0 += N[1].batches[bb].recs[k].type == GZ_SIGN_REC_ROUND_ENDED;
        {   /* buried at 1042, past its deadline 1036 */
            gz_event_t ev;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
            memset(ev.u.chain.txid, 0xf7, 32);
            ev.u.chain.confirmations = gz_exit_signet().B;
            ev.u.chain.height = ack_tip + 40;
            CHECK(w_event(1, &ev) == GZ_OK);
        }
        ex_tip(ack_tip + 40 + gz_exit_signet().B);
        w_run(2000, 100);
        for (size_t bb = 0; bb < N[1].n_batches; bb++)
            for (size_t k = 0; k < N[1].batches[bb].n; k++) ended1 += N[1].batches[bb].recs[k].type == GZ_SIGN_REC_ROUND_ENDED;
        CHECK(ended1 == ended0 + 1);                                                       /* the journal agrees, once */
        CHECK(gz_fund_scope_state(c->fund, t.scope, NULL) == (closed ? GZ_FUND_SCOPE_DEAD : GZ_FUND_SCOPE_LIVE));
        wview_t *w = view_of(1, GZ_VIEW_ATTENTION, "att_nl_f7f7f7f7f7f7f7f7");
        if (!closed) {
            CHECK(said(1, mark, "fund-report") == 1 && said(1, mark, " kind=4") == 1 && said(1, mark, "funded-not-live") == 0);
            CHECK(r->state == GZ_SIGN_ROUND_LIVE);                                         /* RULE-NODE:NOT_LIVE_RESOLVED */
            CHECK(member_round(1, &t) == GZ_LOBBY_ACTIVE);                                 /* RULE-NODE:LATE_LIVE_ACTIVE */
            CHECK(w == NULL);
        } else {
            gz_bytes_t v;
            CHECK(said(1, mark, " kind=5") == 1 && said(1, mark, "funded-not-live scope=") == 1 && said(1, mark, " why=2") == 1);
            CHECK(r->state == GZ_SIGN_ROUND_NOT_LIVE);                                     /* RULE-NODE:NOT_LIVE_RESOLVED */
            CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDED_NOT_LIVE);          /* RULE-NODE:NOT_LIVE_TOLD */
            CHECK(vf(w, GZ_VAT_WHY, &v) && v.len == 1 && v.data[0] == GZ_FUND_NL_LEFT);
            CHECK(vf(w, GZ_VAT_FUNDING_TXID, &v) && v.len == 32 && v.data[0] == 0xf7 && v.data[31] == 0xf7);
        }
        memset(r, 0, sizeof *r);
        no_errors(3);
        w_free(3);
    }
}

/* The hostile suite's reuse_outpoint (HH-27; safety-rule.md C7): whole nodes, a host and three members, each with its
 * real signing and funding engines, real keys and real MuSig2, the real tree and its import check. The host is
 * hostile: its wallet gives the same funding transaction to every attempt (ru_plan), and it broadcasts it late, so
 * the funding output of attempt 1 is proposed again with another tree. */
static uint8_t RU_TX[128], RU_TXID[32];  /* the host's one funding transaction */
static size_t RU_LEN;
static int ru_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must,
                   uint8_t *tx, size_t cap, size_t *len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    size_t n = 0;
    (void)ctx; (void)feerate; (void)must;
    if (cap < sizeof RU_TX || max_prev < 1) return 0;
    if (!RU_LEN) {
        const uint8_t head[5] = {2, 0, 0, 0, 1};
        memcpy(RU_TX, head, 5); n = 5;
        memset(RU_TX + n, 0x4b, 32); n += 32;
        memset(RU_TX + n, 0, 5); n += 5;
        RU_TX[n++] = 0xfd; memset(RU_TX + n, 0xff, 3); n += 3;
        RU_TX[n++] = 1;
        for (int b = 0; b < 8; b++) RU_TX[n++] = (uint8_t)(amount >> (8 * b));
        RU_TX[n++] = 34; memcpy(RU_TX + n, script, 34); n += 34;
        memset(RU_TX + n, 0, 4); n += 4;
        RU_LEN = n;
        gz_tx_txid(RU_TX, RU_LEN, RU_TXID);
    }
    memcpy(tx, RU_TX, RU_LEN);
    *len = RU_LEN;
    memset(prev, 0, sizeof *prev);
    prev->amount = amount + 1000; prev->script_len = 34; prev->script[0] = 0x51; prev->script[1] = 0x20;
    memset(prev->script + 2, 0xdd, 32);
    *n_prev = 1;
    return 1;
}
static int ru_sign_plan(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *len)
{
    (void)ctx; (void)txid;
    if (cap < RU_LEN + 68) return 0;
    memcpy(out, RU_TX, 4);
    out[4] = 0; out[5] = 1;
    memcpy(out + 6, RU_TX + 4, RU_LEN - 8);
    out[RU_LEN - 2] = 1; out[RU_LEN - 1] = 64; memset(out + RU_LEN, 0x5a, 64);
    memcpy(out + RU_LEN + 64, RU_TX + RU_LEN - 4, 4);
    *len = RU_LEN + 68;
    return 1;
}
static int ru_hold(void *c, const gz_node_exit_key_t *k, const gz_tree_build_in_t *in, const gz_tree_t *t, uint32_t pin)
{ (void)c; (void)k; (void)in; (void)t; (void)pin; return 1; }
static int ru_take(void *c, const uint8_t sc[32], uint32_t *ix) { (void)c; (void)sc; *ix = 1; return 1; }
static int ru_import(void *ctx, const void *in, void *out)
{
    return gz_tree_import_build((secp256k1_context *)ctx, (const gz_tree_build_in_t *)in, (gz_tree_import_t *)out) ==
           GZ_TREE_I_OK;
}

/* The host node of this test: the key port and the signing of the whole-node tests' shared harness. */
static int ru_is_host(void *ctx) { return node_of(ctx) == 0; }

/* Node n's rounds on the host's one funding output, held in memory: how many, and in *trees of how many trees. */
static int ru_rounds(int n, int *trees)
{
    const gz_sign_t *e = N[n].n->sign;
    const gz_sign_round_t *seen[GZ_SIGN_MAX_ROUNDS];
    int c = 0;
    *trees = 0;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &e->rounds[i];
        int same = 0;
        if (r->state == GZ_SIGN_ROUND_FREE || memcmp(r->def.funding_txid, RU_TXID, 32) != 0 || r->def.funding_vout != 0) continue;
        for (int k = 0; k < c; k++) same |= !memcmp(seen[k]->def.tree_digest, r->def.tree_digest, 32);
        seen[c++] = r;
        *trees += !same;
    }
    return c;
}

/* The funding output of attempt 1, buried at `height`, told to member n by its chain view; then its next tip. */
static void ru_buried(int n, uint32_t height)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, RU_TXID, 32);
    ev.u.chain.confirmations = gz_exit_signet().B;
    ev.u.chain.height = height;
    CHECK(w_event(n, &ev) == GZ_OK);
    w_tip(n, height + gz_exit_signet().B);
}

/* A journal of the version before HH-27's fix (safety-rule.md C7; D-c7-4), from step 3 of test_reuse_outpoint: every
 * member had forgotten tree 1's record in memory when it ended funded, not live, and nothing asked at the burial, so
 * tree 2 is signed, acked and Live on the same output. Started again with this version: tree 2 stays Live, and each
 * member's log names the lobby and says that its output was signed for another tree, once a start; never before, and
 * never of a creation that is not Live. With exposure records lost it says that instead. */
static int ru_open(void *ctx, const gz_outpoint_t *o) { (void)ctx; (void)o; return 0; }
static void ru_old_journal(const terms_t *t, slot_t *hs, uint32_t at)
{
    static const char TWICE[] = "live-output-signed-for-another-tree scope=";
    char line[80];
    size_t mk[4];
    int trees, n = 0;
    memcpy(line, TWICE, sizeof TWICE);
    for (int i = 0; i < 4; i++) n += snprintf(line + sizeof TWICE - 1 + n, 9 - (size_t)n, "%02x", t->scope[i]);
    N[0].n->sign->n_exposures = 0;
    for (n = 0; n <= 3; n++) mk[n] = N[n].n_log;
    for (n = 1; n <= 3; n++) {
        N[n].n->sign->n_exposures = 0;
        N[n].n->fund->cfg.hooks.output_closed = ru_open;
    }
    for (int k = 0; k < 40 && said(0, mk[0], "outcome=") == 0; k++) {
        memset(hs->lobby.h.skip, 0, sizeof hs->lobby.h.skip);
        hs->lobby.h.check_failed = 0;
        hs->lobby.h.budget_ms = NOW;
        w_run(5000, 250);
    }
    CHECK(said(0, mk[0], "outcome=1") == 1);
    for (n = 1; n <= 3; n++) {
        CHECK(said(n, mk[n], "outcome=1") == 1 && ru_rounds(n, &trees) == 2 && trees == 2);
        ru_buried(n, at);
    }
    w_run(3000, 250);
    for (n = 1; n <= 3; n++) {
        CHECK(gz_fund_scope_state(N[n].n->fund, t->scope, NULL) == GZ_FUND_SCOPE_LIVE);
        CHECK(said(n, 0, TWICE) == 0);
    }
    for (int again = 0; again < 2; again++)
        for (n = 1; n <= 3; n++) {
            mk[n] = N[n].n_log;
            CHECK(w_restart(n) == GZ_OK);
            w_tip(n, at + gz_exit_signet().B + 1);
            CHECK(N[n].n->sign->n_exposures == 2);
            CHECK(said(n, mk[n], line) == 1 && said(n, mk[n], TWICE) == 1);   /* Kills node-live-twice-silent, node-live-twice-any-state */
            CHECK(said(n, mk[n], "exposure-records-lost") == 0);
            CHECK(gz_fund_scope_state(N[n].n->fund, t->scope, NULL) == GZ_FUND_SCOPE_LIVE);
        }
    {   /* records lost: the first line of the funding engine's start, once */
        gz_action_t slots[8];
        uint8_t bytes[4096];
        gz_action_list_t out;
        int more = 0;
        N[1].n->sign->exposures_lost = 1;
        N[1].n->fd_lost_said = 0;
        gz_action_list_init(&out, slots, 8, bytes, sizeof bytes);
        CHECK(gz_fd_ops()->resume(N[1].n, &out, &more) == GZ_OK && more == 1 && out.count == 1);
        CHECK(out.count == 1 && slots[0].kind == GZ_ACTION_NOTIFY && slots[0].u.notify.code == GZ_NOTIFY_LOG);   /* Kills node-lost-silent */
        CHECK(N[1].n->fd_lost_said == 1);
        N[1].n->sign->exposures_lost = 0;
    }
}

/* 1. The members sign and ack attempt 1; the host says one ack never came and gives the attempt up, so each member's
 *    lobby is open again with its seat.
 * 2. The host has the funding buried only when no block is left before leave_by: C11's late branch fails, and the
 *    creation is funded, not live (why 3, late) with the seat still open. The output is on the chain, and every
 *    member's partial signatures for tree 1 are out.
 * 3. The host runs another ready check, which nothing refuses (no attempt of the lobby is Abandoned any more), and
 *    proposes tree 2, with a later end height, on the same funding output.
 * Each member refuses it with reason 11: no nonce, no partial signature, no second exposure record, and nothing on
 * that output is ever Live, however often its burial is told. In the second pass every member is killed and started
 * from its journal between 2 and 3; the third pass is ru_old_journal's. A member that signed tree 2 would hold a factory it reads as Live while the host
 * holds tree 1 complete, on the same coins, with an end height already reached. */
static void test_reuse_outpoint(void)
{
    static gz_tree_crypto_t cr;
    static const gz_node_exit_port_t port = {ru_hold, ru_take, x_sweep, NULL, NULL, NULL, NULL, NULL};
    const uint32_t B = gz_exit_signet().B, tip0 = 1001, late = 1180;   /* E of tree 1 is 1001 + 144 + 36 = 1181 */
    void *xm = malloc(gz_node_exit_size());
    CHECK(xm != NULL);
    if (!xm) return;
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    gz_tree_secp_crypto(TCTX, &cr);
    NK.secp = TCTX; NK.host_index = 900; NK.is_host = ru_is_host;
    W_HOST_NK = 1;
    for (int pass = 0; pass < 3; pass++) {
        const int restarted = pass == 1;
        terms_t t;
        size_t mk[4];
        int trees;
        RU_LEN = 0;
        memset(xm, 0, gz_node_exit_size());
        w_reset();
        for (int n = 0; n <= 3; n++) {
            w_node_engine(n, n, GZ_MEMBER_SIGNING_AUTO, 0);
            N[n].cfg.tree_crypto = &cr;
            N[n].cfg.tree_import = ru_import;
            N[n].cfg.tree_import_ctx = TCTX;
            if (n == 0) {
                nk_install(&N[0].cfg, &N[0]);   /* a real host: it signs its own proposals and messages */
                WWALLET[0].plan = ru_plan; WWALLET[0].sign_plan = ru_sign_plan; WWALLET[0].adopt = x_adopt;
                WWALLET[0].release = x_release; WWALLET[0].spend_back = x_sb;
                N[0].cfg.exit_mem = xm; N[0].cfg.exit_mem_size = gz_node_exit_size();
                N[0].cfg.exit_slots = 1; N[0].cfg.exit_port = &port;
            }
            h_new_node(&N[n]);
            CHECK(w_start(n) == GZ_OK);
            w_tip(n, tip0);
        }
        make_terms(&t, 3, 3, 11);
        CHECK(host_open(&t, 0) == 200);
        for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
        /* 1. signed and acked by every member; given up by the host */
        LOSE_ACKS_OF = 3;
        for (int k = 0; k < 800 && !said(1, 0, "outcome=1"); k++) w_run(250, 250);
        for (int n = 1; n <= 3; n++) CHECK(member_round(n, &t) == GZ_LOBBY_FUNDING);
        for (int k = 0; k < 800 && !said(0, 0, "outcome=2"); k++) w_run(250, 250);
        LOSE_ACKS_OF = 0;
        slot_t *hs = slot(0, &t);
        CHECK(hs != NULL && said(0, 0, "sign-begin scope=") == 1 && said(0, 0, "outcome=2") == 1);
        if (!hs) { w_free(3); free(xm); W_HOST_NK = 0; return; }
        for (int n = 1; n <= 3; n++) {
            CHECK(member_round(n, &t) == 0 && slot(n, &t) && !slot(n, &t)->lobby.m.ended);      /* open again, seated */
            CHECK(N[n].n->sign->n_exposures == 1 && h_records_of(&N[n], GZ_SIGN_REC_EXPOSURE) == 1);
            CHECK(memcmp(N[n].n->sign->exposures[0].funding.txid, RU_TXID, 32) == 0);
        }
        /* 2. buried too late for C11: funded, not live */
        for (int n = 1; n <= 3; n++) mk[n] = N[n].n_log;
        for (int n = 1; n <= 3; n++) ru_buried(n, late);
        w_run(3000, 250);
        for (int n = 1; n <= 3; n++) {
            CHECK(said(n, mk[n], "funded-not-live scope=") == 1 && said(n, mk[n], " why=3") == 1);
            CHECK(!gz_sign_lobby_abandoned(N[n].n->sign, t.scope));
        }
        w_tip(0, late + B);
        for (int n = 1; restarted && n <= 3; n++) {
            CHECK(w_restart(n) == GZ_OK);
            w_tip(n, late + B);
        }
        for (int n = 1; n <= 3; n++) {   /* kept: HH-27 */
            CHECK(N[n].n->sign->n_exposures == 1);
            CHECK(memcmp(N[n].n->sign->exposures[0].funding.txid, RU_TXID, 32) == 0);
            /* the funding engine's own barrier asks the same record: closed, and its other outputs are not */
            gz_outpoint_t o;
            memcpy(o.txid, RU_TXID, 32);
            o.vout = N[n].n->sign->exposures[0].funding.vout;
            CHECK(N[n].n->fund->cfg.hooks.output_closed && N[n].n->fund->cfg.hooks.output_closed(N[n].n, &o) == 1);   /* Kills node-output-open */
            o.vout++;
            CHECK(N[n].n->fund->cfg.hooks.output_closed && N[n].n->fund->cfg.hooks.output_closed(N[n].n, &o) == 0);
        }
        if (pass == 2) {   /* an earlier version from here on: tree 2 Live, then this version's start */
            ru_old_journal(&t, hs, late + B + 1);
            no_errors(3);
            w_free(3);
            continue;
        }
        /* 3. the hostile host: no C7 record of its own, no member left out, its signing budget never spent */
        N[0].n->sign->n_exposures = 0;
        for (int n = 0; n <= 3; n++) mk[n] = N[n].n_log;
        for (int k = 0; k < 40 && said(0, mk[0], "outcome=") == 0; k++) {
            memset(hs->lobby.h.skip, 0, sizeof hs->lobby.h.skip);
            hs->lobby.h.check_failed = 0;
            hs->lobby.h.budget_ms = NOW;
            w_run(5000, 250);
        }
        CHECK(said(0, mk[0], "sign-begin scope=") == 1 && said(0, mk[0], "outcome=2") == 1);
        CHECK(ru_rounds(0, &trees) == 2 && trees == 2);          /* two trees proposed on the one output */
        for (int n = 1; n <= 3; n++) {
            CHECK(said(n, mk[n], "sign-refused scope=") == 1 && said(n, mk[n], " reason=11") == 1);
            CHECK(said(n, mk[n], "outcome=1") == 0 && member_round(n, &t) == 0);
            CHECK(h_records_of(&N[n], GZ_SIGN_REC_EXPOSURE) == 1 && N[n].n->sign->n_exposures == 1);   /* no partial signature */
            CHECK(ru_rounds(n, &trees) == 1);                                                   /* attempt 1 alone */
        }
        for (int n = 1; n <= 3; n++) mk[n] = N[n].n_log;
        for (int n = 1; n <= 3; n++) { ru_buried(n, late); ru_buried(n, late + 1); }
        w_run(3000, 250);
        for (int n = 1; n <= 3; n++) {
            size_t m = mk[n];
            CHECK(said(n, m, " kind=1") == 0 && said(n, m, " kind=4") == 0);                    /* nothing goes Live */
            CHECK(gz_fund_scope_state(N[n].n->fund, t.scope, NULL) != GZ_FUND_SCOPE_LIVE && member_round(n, &t) != GZ_LOBBY_ACTIVE);
        }
        no_errors(3);
        w_free(3);
    }
    memset(&WWALLET[0], 0, sizeof WWALLET[0]);
    W_HOST_NK = 0;
    free(xm);
}

/* spec/exit.md C-9 at the node (register row 232; the hostile suite's reorg_buried): a member's factory goes Live
 * through the funding engine and is guarded from then on. Its funding reorganised out: payments stop
 * (gz_fd_payments_stopped, which chanpart.c's pay_gate and credit gate ask), a line, and the person's
 * funding_reorganised item naming the funding txid, the record in the journal. A restart in the middle keeps it
 * stopped and raises the item again from the journal alone. Buried again: payments may run, the item withdrawn.
 * Out again and its input spent by another transaction buried at B: void_funding, funding_double_spent with the
 * amount lost (no channel here: 0) through /status as the program builds it, and the factory's exit engine told. */
static void test_reorg_buried_node(void)
{
    terms_t t;
    const uint32_t ack_tip = 1000;
    const uint32_t B = gz_exit_signet().B;
    uint8_t ftx[32], in0[36], dbl[32];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 11);
    CHECK(host_open(&t, 0) == 200);
    CHECK(member_join(1, &t) == 200);
    w_run(60000, 500);
    gz_node_t *c = N[1].n;
    CHECK(c->fund_on);
    if (!c->fund_on) { w_free(1); return; }
    memset(ftx, 0xc9, 32);
    memset(in0, 0x4c, 36);
    in0[32] = 1; in0[33] = in0[34] = in0[35] = 0;
    memset(dbl, 0xdb, 32);
    {   /* the member's acked factory, watched: its funding txid and input 0, as its WATCH actions ask (watches.c) */
        gz_fund_factory_t *x = &c->fund->fac[0];
        memset(x, 0, sizeof *x);
        x->used = 1; x->seq = 5; x->state = GZ_FUND_ST_ACKED; x->watching = 1;
        memcpy(x->scope, t.scope, 32); memcpy(x->funding.txid, ftx, 32);
        x->amount = 200000; x->script[0] = 0x51; x->script[1] = 0x20; memset(x->script + 2, 0x7d, 32);
        x->ack_tip = ack_tip; x->deadline_blocks = 36; x->deadline = ack_tip + 36;
        x->end_height = 100000; x->own_depth = 2; x->whole_tree = 1; x->exit = gz_exit_signet();
        x->has_tree = 1; x->n_in = 1; memcpy(x->ins[0], in0, 36); memcpy(x->in0, in0, 36);
        gz_action_t wa;
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_TX;
        memcpy(wa.u.watch_tx.txid, ftx, 32);
        wa.u.watch_tx.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_OUTPOINT;
        memcpy(wa.u.watch_outpoint.outpoint.txid, in0, 32);
        wa.u.watch_outpoint.outpoint.vout = 1;
        wa.u.watch_outpoint.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        c->fund->n_watches = 2;
    }
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ex_tip(ack_tip + 5);
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    ev.u.chain.confirmations = B;
    ev.u.chain.height = ack_tip + 3;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(gz_fund_scope_state(c->fund, t.scope, NULL) == GZ_FUND_SCOPE_LIVE);
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_LIVE && !gz_fd_payments_stopped(c, t.scope));
    {   /* the guard's first record in the batch of the live status */
        static const uint32_t types[] = {GZ_FUND_REC_STATUS, GZ_FUND_REC_GUARD};
        CHECK(batch_with(1, types, 2));
    }
    /* reorganised out */
    size_t mark = N[1].n_log;
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(said(1, mark, "fund-report") == 1 && said(1, mark, " kind=6") == 1);
    CHECK(said(1, mark, "funding-reorganised payments=stopped") == 1);
    CHECK(gz_fd_payments_stopped(c, t.scope) == 1);                                       /* RULE-NODE:GUARD_STOPS_PAY */
    wview_t *w = view_of(1, GZ_VIEW_ATTENTION, "att_fr_c9c9c9c9c9c9c9c9");
    gz_bytes_t v;
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_REORGANISED);
    CHECK(vf(w, GZ_VAT_FUNDING_TXID, &v) && v.len == 32 && v.data[0] == 0xc9);
    const gz_api_attention *pa = pv_att("att_fr_c9c9c9c9c9c9c9c9");
    CHECK(pa && !strcmp(pa->code, "funding_reorganised") && strstr(pa->params_json, "\"funding_txid\":\"c9c9") != NULL);
    /* a restart in the middle: still stopped, the item raised again from the journal */
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    c = N[1].n;
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_REORGED && gz_fd_payments_stopped(c, t.scope) == 1);
    w = view_of(1, GZ_VIEW_ATTENTION, "att_fr_c9c9c9c9c9c9c9c9");
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_REORGANISED);           /* RULE-NODE:GUARD_VIEW_KEPT */
    /* buried again: payments may run, the item withdrawn */
    mark = N[1].n_log;
    ex_tip(ack_tip + 12);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    ev.u.chain.confirmations = B;
    ev.u.chain.height = ack_tip + 10;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(said(1, mark, "funding-buried-again payments=resumed") == 1 && said(1, mark, " kind=7") == 1);
    CHECK(gz_fd_payments_stopped(c, t.scope) == 0);
    w = view_of(1, GZ_VIEW_ATTENTION, "att_fr_c9c9c9c9c9c9c9c9");
    CHECK(w && w->gone);
    /* out again, and input 0 spent by another transaction buried at B: void */
    mark = N[1].n_log;
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_TX_UNCONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    CHECK(w_event(1, &ev) == GZ_OK);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, in0, 32);
    ev.u.chain.outpoint.vout = 1;
    memcpy(ev.u.chain.txid, dbl, 32);
    ev.u.chain.confirmations = B;
    ev.u.chain.height = ack_tip + 11;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(said(1, mark, "void_funding funding_double_spent") == 1 && said(1, mark, " lost=0") == 1 &&
          said(1, mark, " kind=8") == 1);
    CHECK(said(1, mark, "void-no-exit-engine") == 1 && said(1, mark, "void-exit-ended") == 0);   /* no exit engine here */
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_VOID && gz_fd_payments_stopped(c, t.scope) == 1);
    w = view_of(1, GZ_VIEW_ATTENTION, "att_ds_c9c9c9c9c9c9c9c9");
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_DOUBLE_SPENT);
    CHECK(vf(w, GZ_VAT_AMOUNT_LOST, &v) && v.len == 8 && gz_get_u64(v.data) == 0);
    pa = pv_att("att_ds_c9c9c9c9c9c9c9c9");
    CHECK(pa && !strcmp(pa->code, "funding_double_spent") && strstr(pa->params_json, "\"amount_lost_sat\":0") != NULL);
    /* the VOID factory has left the guard's table for its stopped list (revcrb L-2); a restart raises its item
     * again from there and keeps payments stopped */
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) CHECK(!c->fund->guard[i].used);
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    c = N[1].n;
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_VOID && gz_fd_payments_stopped(c, t.scope) == 1 &&
          gz_fd_funding_void(c, t.scope) == 1);
    w = view_of(1, GZ_VIEW_ATTENTION, "att_ds_c9c9c9c9c9c9c9c9");
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_DOUBLE_SPENT &&
          vf(w, GZ_VAT_AMOUNT_LOST, &v) && v.len == 8 && gz_get_u64(v.data) == 0);       /* RULE-NODE:STOPPED_VIEW_KEPT */
    no_errors(1);
    w_free(1);
}

/* The member's invoice call (0x0601, POST /invoices) on its channel: 1 if refused for `reason`. */
static int fc_invoice_refused(int n, const char *reason)
{
    uint8_t amt[8], exp[8];
    char want[64];
    size_t mark = N[n].n_log;
    gz_put_u64(amt, 1000);
    gz_put_u64(exp, 3600);
    h_arg_t a[2] = {{12, amt, 8}, {14, exp, 8}};
    snprintf(want, sizeof want, "pay-refused reason=%s", reason);
    return w_cmd(n, 0x0601, a, 2) == 409 && said(n, mark, want) == 1;
}

/* ---- B9-5 (rev270b L-1): the channel index's load and start rules, on crafted journals ------------------------
 * docs/notes/d2-open.md 4.1, journal.md 9.2. A member node with a stand-in channel port (FC_PORT's keys and bind)
 * whose signer register (ix_index) counts every (scope, c) it is told and refuses once it holds IX_LIMIT: a signer
 * short of slots. The journal is the test's, written as another program left it (h_add_batch). */
static struct {
    uint32_t n, limit, epoch;   /* epoch: the one ix_rec writes (0 unless a test sets it) */
    uint16_t pos;               /* a host's position ix_rec writes (field 16; 0: position 1) */
    uint8_t scope[16][32];
    uint32_t c[16];
} IX;

static int ix_index(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c)
{
    (void)ctx; (void)epoch; (void)index;
    if (IX.n < 16) {
        memcpy(IX.scope[IX.n], scope, 32);
        IX.c[IX.n] = c;
    }
    return ++IX.n > IX.limit ? 1 : 0;
}

static int ix_told(const uint8_t scope[32], uint32_t c)
{
    for (uint32_t i = 0; i < IX.n && i < 16; i++)
        if (IX.c[i] == c && memcmp(IX.scope[i], scope, 32) == 0) return 1;
    return 0;
}

/* B9b TH-3: the holds asked of the signer at the start */
static uint32_t IX_HOLDS;
static int ix_hold(void *ctx, const gz_chan_hold_t *h)
{
    (void)ctx; (void)h;
    IX_HOLDS++;
    return 0;
}

static const gz_chan_port_t IX_PORT = {.ctx = NULL, .keys = fc_keys, .bind = fc_bind, .unbind = fc_unbind,
                                       .index = ix_index, .hold = ix_hold, .node_id = fc_node_id, .onion_ecdh = fc_ecdh,
                                       .invoice = fc_invoice};

/* A member (or host) node, its journal empty; the test adds batches, then ix_start. */
static void ix_node(h_t *h, int host, uint32_t limit)
{
    if (!TCTX) TCTX = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    memset(&IX, 0, sizeof IX);
    IX_HOLDS = 0;
    IX.limit = limit;
    h_init(h, host, 0);
    h->cfg.secp = TCTX;
    h->cfg.sign_mem = malloc(gz_node_sign_size());
    h->cfg.sign_mem_size = gz_node_sign_size();
    h->cfg.chan = &IX_PORT;
}

static gz_status_t ix_start(h_t *h)
{
    h_new_node(h);
    /* the person's saved conditions: an update_fee ceiling, without which a member binds no channel (C463) */
    h->n->api.have_cond = 1;
    memset(&h->n->api.cond, 0, sizeof h->n->api.cond);
    h->n->api.cond.max_channel_feerate = 5000;
    return h_start(h);
}

static void ix_free(h_t *h)
{
    void *m = (void *)h->cfg.sign_mem;
    h_free(h);
    free(m);
}

/* A channel_index record (field numbers of journal.md 9.2). */
static void ix_rec(h_t *h, uint64_t seq, const uint8_t id[32], uint32_t c, uint8_t role, const uint8_t scope[32],
                   uint8_t state)
{
    uint8_t b[256], u[4], rid[32], d = 3;
    size_t at = 0;
    memset(rid, 0xe1, 32);
    gz_rec_put(b, sizeof b, &at, 2, id, 32);
    gz_put_u32(u, IX.epoch);
    gz_rec_put(b, sizeof b, &at, 4, u, 4);
    gz_put_u32(u, c);
    gz_rec_put(b, sizeof b, &at, 6, u, 4);
    gz_rec_put(b, sizeof b, &at, 8, &role, 1);
    gz_rec_put(b, sizeof b, &at, 10, scope, 32);
    gz_rec_put(b, sizeof b, &at, 12, rid, 32);
    gz_put_u32(u, 1);
    gz_rec_put(b, sizeof b, &at, 14, u, 4);
    if (role == 1) {
        uint8_t pp[2];
        gz_put_u16(pp, IX.pos ? IX.pos : 1u);
        gz_rec_put(b, sizeof b, &at, 16, pp, 2);
    }
    gz_rec_put(b, sizeof b, &at, 18, &state, 1);
    if (role == 2) gz_rec_put(b, sizeof b, &at, 20, &d, 1);
    h_add_batch(h, 1, seq, 0x0005001cu, b, at);
}

/* A member's channel_open at c, over a leaf of its own (the stand-in bind takes any leaf); its channel id, the
 * leaf's txid, in id. With `op` the funding outpoint (field 30). */
static void ix_open(h_t *h, uint64_t seq, uint8_t tag, uint32_t c, const uint8_t scope[32], const uint8_t *op,
                    uint8_t id[32])
{
    uint8_t b[1024], u[4], role = h->host ? 0 : 1, pk[33], leaf[60], kick[40], pay[34], hh[32];
    gz_ch_basepoints_t bp;
    size_t at = 0;
    memset(leaf, tag, sizeof leaf);
    memset(kick, (uint8_t)(tag + 1), sizeof kick);
    gz_ch_sha256(leaf, sizeof leaf, hh);
    gz_ch_sha256(hh, 32, id);
    CHECK(fc_point(1, 99, pk) && fc_bp(2, 99, &bp));
    memset(pay, 0x51, sizeof pay);
    gz_rec_put(b, sizeof b, &at, 2, id, 32);
    gz_rec_put(b, sizeof b, &at, 4, &role, 1);
    gz_rec_put(b, sizeof b, &at, 6, scope, 32);
    gz_rec_put(b, sizeof b, &at, 8, pk, 33);
    gz_put_u32(u, 0);
    gz_rec_put(b, sizeof b, &at, 10, u, 4);
    gz_put_u32(u, 1);
    gz_rec_put(b, sizeof b, &at, 12, u, 4);
    gz_put_u32(u, c);
    gz_rec_put(b, sizeof b, &at, 14, u, 4);
    gz_rec_put(b, sizeof b, &at, 16, pk, 33);
    gz_rec_put(b, sizeof b, &at, 18, (const uint8_t *)&bp, sizeof bp);
    gz_rec_put(b, sizeof b, &at, 20, (const uint8_t *)&bp, sizeof bp);
    gz_rec_put(b, sizeof b, &at, 22, pk, 33);
    gz_rec_put(b, sizeof b, &at, 24, pay, 34);
    gz_rec_put(b, sizeof b, &at, 26, kick, sizeof kick);
    gz_rec_put(b, sizeof b, &at, 28, leaf, sizeof leaf);
    if (op) gz_rec_put(b, sizeof b, &at, 30, op, 36);
    h_add_batch(h, 1, seq, 0x00050002u, b, at);
}

/* "chan-resumed channel=<the first 8 bytes of id>" (t_head's form) said since `from`. */
static int ix_said_chan(const h_t *h, size_t from, const char *what, const uint8_t id[32])
{
    char t[96];
    int n = snprintf(t, sizeof t, "%s channel=", what);
    for (int i = 0; i < 8 && n > 0 && (size_t)n + 2 < sizeof t; i++) n += snprintf(t + n, sizeof t - (size_t)n, "%02x", id[i]);
    return h_said(h, from, t);
}

static void test_chan_index_journal(void)
{
    static h_t h;
    uint8_t A[32], B[32], X[32], Y[32], Z[32], idY[32], idZ[32], op[36];
    memset(A, 0x41, 32);
    memset(B, 0x42, 32);
    memset(X, 0xa5, 32);
    memset(Y, 0xa6, 32);
    memset(Z, 0xa7, 32);
    memset(op, 0xc3, sizeof op);

    /* load_index's own checks: each journal fails to start (CORRUPT) and nothing runs on it */
    {
        static const struct { uint32_t c; uint8_t role, s1, s2; int two; const char *what; } bad[] = {
            {5, 1, 1, 0, 0, "a host's reservation in a member's journal (rv-role)"},
            {0, 2, 1, 0, 0, "c = 0 (rv-crange)"},
            {0x80000000u, 2, 1, 0, 0, "c = 2^31 (rv-crange)"},
            {5, 2, 2, 1, 0, "state 1 after state 2 (idx-states-rise)"},
            {5, 2, 3, 2, 0, "state 2 after state 3 (idx-states-rise)"},
            {5, 2, 1, 0, 1, "two channel_ids under one (epoch, c) (idx-load-one-channel)"},
        };
        for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            ix_node(&h, 0, 16);
            ix_rec(&h, 1, X, bad[k].c, bad[k].role, A, bad[k].s1);
            if (bad[k].s2) ix_rec(&h, 2, X, bad[k].c, bad[k].role, A, bad[k].s2);
            if (bad[k].two) ix_rec(&h, 2, Y, bad[k].c, bad[k].role, A, bad[k].s1);
            gz_status_t st = ix_start(&h);
            CHECK(st == GZ_ERR_CORRUPT);
            if (st != GZ_ERR_CORRUPT) printf("  chan_index_journal: %s loaded (%d)\n", bad[k].what, (int)st);
            CHECK(IX.n == 0);   /* nothing told to the signer */
            ix_free(&h);
        }
        /* the rising states load: 1, 2, 3, and the same state again */
        ix_node(&h, 0, 16);
        ix_rec(&h, 1, X, 5, 2, A, 1);
        ix_rec(&h, 2, X, 5, 2, A, 2);
        ix_rec(&h, 3, X, 5, 2, A, 3);
        ix_rec(&h, 4, X, 5, 2, A, 3);
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(IX.n == 0);   /* retired (state 3): not told at the start (RULE-NODE:IDX_DEAD_NOT_RECORDED) */
        ix_free(&h);
    }

    /* idx-start-records: a reservation not ended by Dead is told to the signer at the start, before any bind */
    ix_node(&h, 0, 16);
    ix_rec(&h, 1, X, 5, 2, A, 1);
    ix_rec(&h, 2, Y, 6, 2, B, 2);
    CHECK(ix_start(&h) == GZ_OK);
    CHECK(IX.n == 2 && ix_told(A, 5) && ix_told(B, 6));
    ix_free(&h);

    /* rev270a M-3's order (rv-order) and the refused flag (rv-refused-flag): a signer with room for one c.
     * Lobby A's reservation (c = 5) is in the journal first, then lobby B's channel at c = 6. The channel is
     * told first and resumes; the reservation is refused, and the same channel asked again is refused as
     * hostile (its c derives nothing this run), not given c = 5 again */
    ix_node(&h, 0, 1);
    ix_rec(&h, 1, X, 5, 2, A, 1);
    ix_open(&h, 2, 0x31, 6, B, NULL, idY);
    {
        size_t m0 = h_mark(&h);
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(IX.n == 2 && IX.c[0] == 6 && memcmp(IX.scope[0], B, 32) == 0);
        CHECK(ix_said_chan(&h, m0, "chan-resumed", idY));
        CHECK(!ix_said_chan(&h, m0, "chan-index-refused", idY));
        CHECK(h_said(&h, m0, "chan-index-refused c=5 epoch=0") && h_said(&h, m0, "why=signer"));
        uint8_t ki[4], rid[32], d = 3;
        gz_put_u32(ki, 1);
        memset(rid, 0xe1, 32);
        h_arg_t a5[5] = {{12, A, 32}, {14, ki, 4}, {16, X, 32}, {18, rid, 32}, {24, &d, 1}};
        size_t m1 = h_mark(&h);
        CHECK(h_cmd(&h, 0x7e96, a5, 5) == GZ_OK);
        CHECK(h_said(&h, m1, "chan-index-refused c=5 epoch=0") && h_said(&h, m1, "why=hostile"));
        CHECK(!h_said(&h, m1, "chan-index-same"));
    }
    ix_free(&h);

    /* a channel at the c of a retired reservation (rv-state3), and a channel at the c another channel's
     * reservation names (idx-record-owner): each refused at the start, not resumed, while a channel at a c
     * no reservation names resumes */
    ix_node(&h, 0, 16);
    ix_open(&h, 1, 0x51, 9, A, NULL, idZ);
    ix_rec(&h, 2, idZ, 9, 2, A, 1);
    ix_rec(&h, 3, idZ, 9, 2, A, 3);
    ix_open(&h, 4, 0x61, 4, A, NULL, idY);
    ix_rec(&h, 5, Z, 4, 2, A, 1);
    {
        uint8_t idW[32];
        ix_open(&h, 6, 0x71, 11, A, NULL, idW);
        size_t m0 = h_mark(&h);
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(ix_said_chan(&h, m0, "chan-index-refused", idZ) && !ix_said_chan(&h, m0, "chan-resumed", idZ));
        CHECK(ix_said_chan(&h, m0, "chan-index-refused", idY) && !ix_said_chan(&h, m0, "chan-resumed", idY));
        CHECK(ix_said_chan(&h, m0, "chan-resumed", idW) && !ix_said_chan(&h, m0, "chan-index-refused", idW));
    }
    ix_free(&h);

    /* journal.md 9.2's order rule (RULE-NODE:OPEN_NEEDS_INDEX): a channel_open with the funding outpoint needs
     * its channel_index (same channel, same c, state 2 at least), in an earlier batch or its own */
    {
        static const struct { int idx; uint32_t c; uint8_t state; uint32_t epoch; gz_status_t want; } ord[] = {
            {0, 0, 0, 0, GZ_ERR_CORRUPT}, {1, 8, 1, 0, GZ_ERR_CORRUPT}, {1, 7, 2, 0, GZ_ERR_CORRUPT},
            {1, 8, 2, 1, GZ_ERR_CORRUPT},   /* rev280a L-1 (F): the reservation of another epoch */
            {1, 8, 2, 0, GZ_OK},
        };
        for (size_t k = 0; k < sizeof ord / sizeof ord[0]; k++) {
            uint8_t idV[32], scratch[32], leaf[60], hh[32];
            size_t m0;
            memset(leaf, 0x22, sizeof leaf);   /* ix_open's leaf of tag 0x22: its txid */
            gz_ch_sha256(leaf, sizeof leaf, hh);
            gz_ch_sha256(hh, 32, idV);
            ix_node(&h, 0, 16);
            IX.epoch = ord[k].epoch;
            if (ord[k].idx) ix_rec(&h, 1, idV, ord[k].c, 2, A, ord[k].state);
            IX.epoch = 0;
            ix_open(&h, 2, 0x22, 8, A, op, scratch);
            m0 = h_mark(&h);
            CHECK(ix_start(&h) == ord[k].want);
            if (ord[k].want == GZ_OK) {
                /* B9c: it has the funding outpoint and no terms (channel_terms), as a build before B9c saved it: loaded,
                 * and never set up on the stand-ins; kills b9c-older-standin */
                CHECK(ix_said_chan(&h, m0, "chan-terms-refused", idV) && h_said(&h, m0, "why=older"));
                CHECK(!ix_said_chan(&h, m0, "chan-resumed", idV) && !h.n->chp->ch[0].active);
                CHECK(h.n->chp->ch[0].have_fund_op && memcmp(h.n->chp->ch[0].fund_op.txid, op, 32) == 0 &&
                      h.n->chp->ch[0].fund_op.vout == gz_get_u32(op + 32));
            }
            ix_free(&h);
        }
    }

    /* B9b TH-3 (d2-open.md 7) at the start: every reservation not ended by Dead names a round whose tree the
     * signer must hold again before any bind. Here the signing engine holds none of them (a crafted journal
     * with no round): each such reservation's round is said missing (why=round), each (scope, round) once, and
     * the signer is asked to hold nothing; a retired one (state 3) and one the signer refused at this start
     * are not asked about at all. The channel without a reservation still resumes (a test build's stand-in) */
    {
        ix_node(&h, 0, 3);
        ix_rec(&h, 1, X, 5, 2, A, 1);
        ix_rec(&h, 2, Y, 6, 2, B, 2);
        ix_rec(&h, 3, Z, 7, 2, Y, 3);     /* lobby Y's, retired: its own (scope, round), so no other hides it */
        ix_rec(&h, 4, idY, 8, 2, A, 1);   /* lobby A's round again (ix_rec's one round id): said once */
        ix_rec(&h, 5, idZ, 9, 2, X, 1);   /* lobby X's, the fourth c told: the signer (room for three) refuses it */
        size_t m0 = h_mark(&h);
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(IX_HOLDS == 0);
        /* kills b9b-hold-at-start */
        CHECK(h_said(&h, m0, "chan-hold-missing scope=4141414141414141 round=e1e1e1e1e1e1e1e1 at=start why=round"));
        CHECK(h_said(&h, m0, "chan-hold-missing scope=4242424242424242 round=e1e1e1e1e1e1e1e1 at=start why=round"));
        CHECK(h_said(&h, m0, "chan-index-refused c=9 epoch=0") && h_said(&h, m0, "why=signer"));
        {
            int n = 0;
            for (size_t i = m0; i < h.n_log; i++) n += h.log[i].a.kind == GZ_ACTION_NOTIFY && strstr(h.log[i].text, "chan-hold");
            /* A's once (X and idY share the round: kills b9b-hold-start-once), B's once; Z retired (kills
             * b9b-hold-start-dead) and lobby X's refused by the signer (kills b9b-hold-start-refused): none */
            CHECK(n == 2);
        }
        ix_free(&h);
    }

    /* B9b TH-4: a host's bind names the member whose channel it is, from the channel's reservation (field 16,
     * position 1 in ix_rec); a channel no reservation names binds naming no member (0) */
    {
        uint8_t idH[32], idK[32];
        ix_node(&h, 1, 16);
        ix_open(&h, 1, 0x35, 6, A, NULL, idH);
        ix_rec(&h, 2, idH, 6, 1, A, 1);
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(h.n->chp->ch[0].active && FC_BIND_MEMBER == 1);   /* kills b9b-hold-host-member */
        ix_free(&h);
        ix_node(&h, 1, 16);
        ix_open(&h, 1, 0x36, 6, A, NULL, idK);
        FC_BIND_MEMBER = 77;
        CHECK(ix_start(&h) == GZ_OK);
        CHECK(h.n->chp->ch[0].active && FC_BIND_MEMBER == 0);
        ix_free(&h);
    }

    /* B9b TH-4 (review A of #349 M-1, review B L-2): the position bound is the reservation's own, not a constant
     * (position 3: kills b9b-hold-host-member-one), and only a reservation of the same channel, scope and c names
     * the member. A reservation of this channel id at another c, or of another scope (at another epoch, so the
     * channel's own c is free and it binds), names no one: the bind says 0 (kills b9b-hold-host-guard-c,
     * b9b-hold-host-guard-scope and b9b-hold-host-guard) */
    {
        static const struct { uint32_t c, epoch; int other_scope; uint32_t want; } hb[] = {
            {6, 0, 0, 3}, {7, 0, 0, 0}, {6, 1, 1, 0},
        };
        for (size_t k = 0; k < sizeof hb / sizeof hb[0]; k++) {
            uint8_t idH[32];
            size_t m0;
            ix_node(&h, 1, 16);
            ix_open(&h, 1, 0x37, 6, A, NULL, idH);
            IX.pos = 3;
            IX.epoch = hb[k].epoch;
            ix_rec(&h, 2, idH, hb[k].c, 1, hb[k].other_scope ? B : A, 1);
            IX.pos = 0;
            IX.epoch = 0;
            FC_BIND_MEMBER = 77;
            m0 = h_mark(&h);
            CHECK(ix_start(&h) == GZ_OK);
            CHECK(h.n->chp->ch[0].active && ix_said_chan(&h, m0, "chan-resumed", idH));
            CHECK(FC_BIND_MEMBER == hb[k].want);
            if (FC_BIND_MEMBER != hb[k].want)
                printf("  chan_index_journal: host bind %zu named member %u\n", k, (unsigned)FC_BIND_MEMBER);
            ix_free(&h);
        }
    }
}

/* ---- B9-5: the reader's checks of the opening's terms (channel.md 8.3; messages.md 14.2 records 20 to 38) -------
 * A channel restored from a crafted journal (ix_open), on each side, given the other side's opening message with
 * one term off at a time: each refused with its reason (chan-open-refused why=...), the opening failed. The terms
 * as this build sets them up are taken (the stand-in signer then refuses the nonce: the opening fails there, after
 * the checks, with no refusal said). A missing term is malformed: dropped. */
typedef struct {
    uint16_t delay, max_htlcs, fwd;
    uint32_t feerate, force_by, stop;
    uint64_t in_flight, reserve;
    uint8_t ladder[18];
    size_t ladder_len;
    int no_stop, with_pay, K_off;
} ix_terms_t;

static size_t ix_opening(uint8_t *b, size_t cap, int host_sends, const uint8_t id[32], const ix_terms_t *t)
{
    uint8_t pk[33], u2[2], u4[4], u8[8], vn[66];
    gz_ch_basepoints_t bp;
    size_t at = 0;
    CHECK(fc_point(1, 99, pk) && fc_bp(2, 99, &bp));
    memset(vn, 0x02, sizeof vn);
    gz_rec_put(b, cap, &at, 2, id, 32);
    gz_rec_put(b, cap, &at, 4, bp.revocation, 33);
    if (host_sends || t->with_pay) gz_rec_put(b, cap, &at, 6, bp.payment, 33);
    gz_rec_put(b, cap, &at, 8, bp.delayed, 33);
    gz_rec_put(b, cap, &at, 10, bp.htlc, 33);
    gz_rec_put(b, cap, &at, 12, pk, 33);
    gz_rec_put(b, cap, &at, 14, pk, 33);
    gz_rec_put(b, cap, &at, 16, bp.anchor, 33);
    gz_rec_put(b, cap, &at, 18, vn, 66);
    gz_put_u16(u2, t->delay);
    gz_rec_put(b, cap, &at, 20, u2, 2);
    if (host_sends) {
        gz_put_u32(u4, t->feerate);
        gz_rec_put(b, cap, &at, 22, u4, 4);
    }
    gz_put_u16(u2, t->max_htlcs);
    gz_rec_put(b, cap, &at, 24, u2, 2);
    gz_put_u64(u8, t->in_flight);
    gz_rec_put(b, cap, &at, 26, u8, 8);
    gz_rec_put(b, cap, &at, 30, t->ladder, t->ladder_len);
    if (host_sends) {
        gz_put_u16(u2, t->fwd);
        gz_rec_put(b, cap, &at, 32, u2, 2);
    }
    gz_put_u64(u8, t->reserve);
    gz_rec_put(b, cap, &at, 34, u8, 8);
    if (host_sends) {
        gz_put_u32(u4, t->force_by);
        gz_rec_put(b, cap, &at, 36, u4, 4);
        gz_put_u32(u4, t->stop);
        if (!t->no_stop) gz_rec_put(b, cap, &at, 38, u4, 4);
    } else {
        if (t->K_off) pk[5] ^= 1;
        gz_rec_put(b, cap, &at, 36, pk, 33);
    }
    return at;
}

static void test_chan_open_terms(void)
{
    static h_t h;
    uint8_t A[32], id[32], msg[1024], pk[33], me[33];
    const uint16_t fwd = (uint16_t)gz_pay_fwd_delta_min(GZ_NODE_EXIT_MAX_DEPTH, 6, 3, 8, 0);
    memset(A, 0x41, 32);
    CHECK(fc_point(1, 99, pk));
    h_key('K', 1, me);
    for (int host = 0; host <= 1; host++) {
        /* the host receives accept_channel (1026), the member open_channel (1024) */
        const uint16_t kind = host ? 1026 : 1024;
        ix_terms_t ok;
        memset(&ok, 0, sizeof ok);
        ok.delay = 144;
        ok.feerate = 100;
        ok.max_htlcs = 4;   /* 7.5 under the ladder profile: 4 each way */
        ok.in_flight = 1000500u * 1000u;
        ok.ladder[0] = 4;   /* 10.3a: R_rungs 4 at 10, 20, 50, 200 sat/vB (sat/kvB on the wire) */
        gz_put_u32(ok.ladder + 1, 10000);
        gz_put_u32(ok.ladder + 5, 20000);
        gz_put_u32(ok.ladder + 9, 50000);
        gz_put_u32(ok.ladder + 13, 200000);
        ok.ladder_len = 17;
        ok.fwd = fwd;
        ok.reserve = 0;
        ok.force_by = 7;
        ok.stop = 1;
        struct { const char *why; ix_terms_t t; int member_only, host_only; } bad[16];
        size_t nb = 0;
#define BAD(w, mo, ho, stmt) do { bad[nb].why = (w); bad[nb].t = ok; bad[nb].member_only = (mo); bad[nb].host_only = (ho); \
                                  { ix_terms_t *t = &bad[nb].t; stmt; } nb++; } while (0)
        BAD(host ? "why=W" : "why=W_host", 0, 0, t->delay = 145);
        BAD("why=commit_feerate", 1, 0, t->feerate = 101);
        BAD("why=commit_feerate", 1, 0, t->feerate = 99);
        BAD("why=max_accepted_htlcs", 0, 0, t->max_htlcs = 5);
        BAD("why=max_accepted_htlcs", 0, 0, t->max_htlcs = 0);
        BAD("why=in_flight", 0, 0, t->in_flight = 0);
        BAD("why=penalty_terms", 0, 0, t->ladder[0] = 2);
        BAD("why=penalty_terms", 0, 0, gz_put_u32(t->ladder + 1, 9999));
        BAD("why=penalty_terms", 0, 0, t->ladder_len = 18);
        BAD("why=penalty_terms", 0, 0, (t->ladder[0] = 1, t->ladder_len = 5));   /* the one-rung profile's 5 bytes */
        BAD("why=penalty_terms", 0, 0, gz_put_u32(t->ladder + 13, 100000));      /* a lower top rung */
        BAD("why=penalty_terms", 0, 1, gz_put_u32(t->ladder + 1, 20000));   /* the host's: equal to its own */
        BAD("why=fwd_delta", 1, 0, t->fwd = (uint16_t)(fwd - 1));
        BAD("why=reserve", 1, 0, t->reserve = 1);   /* the host keeps another value as evidence (chan_terms.h) */
        BAD("why=K", 0, 1, t->K_off = 1);
#undef BAD
        ix_node(&h, host, 16);
        ix_open(&h, 1, 0x44, 3, A, NULL, id);
        {
            size_t m0 = h_mark(&h);
            CHECK(ix_start(&h) == GZ_OK);
            CHECK(ix_said_chan(&h, m0, "chan-resumed", id));
        }
        gz_link_t l = h_link(me, pk);
        for (size_t k = 0; k < nb; k++) {
            if ((bad[k].member_only && host) || (bad[k].host_only && !host)) continue;
            size_t n = ix_opening(msg, sizeof msg, !host, id, &bad[k].t), m0 = h_mark(&h);
            CHECK(h_msg(&h, &l, kind, A, msg, n) == GZ_OK);
            CHECK(ix_said_chan(&h, m0, "chan-open-refused", id) && h_said(&h, m0, bad[k].why));
            if (!h_said(&h, m0, bad[k].why)) printf("  chan_open_terms: %s %s not refused\n", host ? "host" : "member", bad[k].why);
        }
        {   /* malformed: no stop date (member), or a basepoint record 6 from the member (host): dropped */
            ix_terms_t t = ok;
            if (host) t.with_pay = 1;
            else t.no_stop = 1;
            size_t n = ix_opening(msg, sizeof msg, !host, id, &t), m0 = h_mark(&h);
            CHECK(h_msg(&h, &l, kind, A, msg, n) == GZ_OK);
            CHECK(h_said(&h, m0, "why=malformed") && !h_said(&h, m0, "chan-open-refused"));
        }
        ix_free(&h);
        /* the right terms: taken, nothing refused (a fresh channel: the refusals above failed that one) */
        ix_node(&h, host, 16);
        ix_open(&h, 1, 0x44, 3, A, NULL, id);
        CHECK(ix_start(&h) == GZ_OK);
        {
            size_t n = ix_opening(msg, sizeof msg, !host, id, &ok), m0 = h_mark(&h);
            CHECK(h_msg(&h, &l, kind, A, msg, n) == GZ_OK);
            CHECK(!h_said(&h, m0, "chan-open-refused") && !h_said(&h, m0, "why=malformed"));
            if (!host) CHECK(h.n->chp->ch[0].open_force_by == 7 && h.n->chp->ch[0].open_stop_credit == 1);
        }
        if (!host) {   /* rev280a L-4: a second open_channel with other dates changes nothing */
            ix_terms_t t2 = ok;
            t2.force_by = 99;
            t2.stop = 98;
            size_t n = ix_opening(msg, sizeof msg, 1, id, &t2);
            CHECK(h_msg(&h, &l, kind, A, msg, n) == GZ_OK);
            CHECK(h.n->chp->ch[0].open_force_by == 7 && h.n->chp->ch[0].open_stop_credit == 1);
        }
        ix_free(&h);
        /* rev280b L-1: record 20 is the sender's delay: W_host in open_channel, W in accept_channel, each compared
         * with that same field of this side's terms, never with the receiver's own delay. Here the two differ:
         * the sender's value is taken and the receiver's own is refused. */
        for (int own = 0; own <= 1; own++) {
            ix_terms_t t = ok;
            size_t n, m0;
            ix_node(&h, host, 16);
            ix_open(&h, 1, 0x44, 3, A, NULL, id);
            CHECK(ix_start(&h) == GZ_OK);
            if (host) h.n->chp->ch[0].e.cfg.base.W_host = 200;   /* the host's own; the member's W stays 144 */
            else h.n->chp->ch[0].e.cfg.base.W = 200;             /* the member's own; the host's W_host stays 144 */
            if (own) t.delay = 200;
            n = ix_opening(msg, sizeof msg, !host, id, &t);
            m0 = h_mark(&h);
            CHECK(h_msg(&h, &l, kind, A, msg, n) == GZ_OK);
            if (own) CHECK(ix_said_chan(&h, m0, "chan-open-refused", id) && h_said(&h, m0, host ? "why=W" : "why=W_host"));
            else CHECK(!h_said(&h, m0, "chan-open-refused") && !h_said(&h, m0, "why=malformed"));
            ix_free(&h);
        }
        /* rev280a L-1 (H): the partial signature meant for the other side (funding_signed at the member,
         * funding_created at the host) is malformed: dropped, the channel not failed */
        ix_node(&h, host, 16);
        ix_open(&h, 1, 0x44, 3, A, NULL, id);
        CHECK(ix_start(&h) == GZ_OK);
        {
            uint8_t psig[GZ_CHE_PSIG_LEN];
            size_t n = 0, m0 = h_mark(&h);
            memset(psig, 0x5a, sizeof psig);
            gz_rec_put(msg, sizeof msg, &n, 2, id, 32);
            gz_rec_put(msg, sizeof msg, &n, 4, psig, sizeof psig);
            CHECK(h_msg(&h, &l, host ? 1028 : 1030, A, msg, n) == GZ_OK);
            CHECK(h_said(&h, m0, "why=malformed") && !h.n->chp->ch[0].e.p.failed);
        }
        ix_free(&h);
    }
}

/* ---- rev280a L-1 (G, P): the test command's open at a reservation (cmd_open, RULE-NODE:OPEN_AT_RESERVATION) ----
 * A member node whose journal holds only a channel_index at c = 5 (key index 1, round 0xe1...), given CHP_CMD_OPEN
 * naming that round: taken only at a reservation still reserved (state 1), of the same key index and round. The
 * channel id is the stand-in leaf's, the same for every key index here (fc_keys reads only c): learnt first. */
static int ix_cmd_open(h_t *h, uint32_t key_index, uint32_t c, const uint8_t scope[32], const uint8_t *rid,
                       const uint8_t *op)
{
    uint8_t peer[33], other[33], ki[4], ci[4], bps[5 * 33];
    gz_ch_basepoints_t obp;
    h_arg_t a[8];
    size_t n = 0, mark = h_mark(h);
    int status = 0;
    if (!fc_point(20, 0, peer) || !fc_point(21, 0, other) || !fc_bp(22, 0, &obp)) return -1;
    gz_put_u32(ki, key_index);
    gz_put_u32(ci, c);
    memcpy(bps, obp.revocation, 33);
    memcpy(bps + 33, obp.payment, 33);
    memcpy(bps + 66, obp.delayed, 33);
    memcpy(bps + 99, obp.htlc, 33);
    memcpy(bps + 132, obp.anchor, 33);
    a[n++] = (h_arg_t){12, peer, 33};
    a[n++] = (h_arg_t){14, scope, 32};
    a[n++] = (h_arg_t){16, ki, 4};
    a[n++] = (h_arg_t){18, ci, 4};
    a[n++] = (h_arg_t){20, other, 33};
    a[n++] = (h_arg_t){22, bps, sizeof bps};
    if (rid) a[n++] = (h_arg_t){32, rid, 32};
    if (op) a[n++] = (h_arg_t){34, op, 36};
    if (h_cmd(h, 0x7e91, a, n) != GZ_OK) return -1;
    for (size_t i = mark; i < h->n_log; i++)
        if (h->log[i].a.kind == GZ_ACTION_NOTIFY && !strncmp(h->log[i].text, "result ", 7)) status = atoi(h->log[i].text + 7);
    return status;
}

static void test_chan_open_reserved(void)
{
    static h_t h;
    uint8_t A[32], id[32], rid[32], rid2[32], op[36];
    memset(A, 0x41, 32);
    memset(rid, 0xe1, 32);   /* ix_rec's round */
    memset(rid2, 0xe2, 32);
    memset(op, 0xc3, sizeof op);
    /* the channel id the command makes at c = 5 */
    ix_node(&h, 0, 16);
    CHECK(ix_start(&h) == GZ_OK);
    CHECK(ix_cmd_open(&h, 1, 5, A, NULL, NULL) == 200);
    memcpy(id, h.n->chp->ch[0].channel_id, 32);
    ix_free(&h);
    {
        /* why: the reason the refusal line names; a reservation the signer refused is caught by the
         * signer's record of c before the reservation is read (idx_record), so it says why=open */
        static const struct { uint8_t state; uint32_t key_index; int other_round, refused; int want; const char *what, *why; } cs[] = {
            {2, 1, 0, 0, 409, "a reservation already used (G)", "why=reservation"},
            {1, 2, 0, 0, 409, "another key index (P)", "why=reservation"},
            {1, 1, 1, 0, 409, "another round", "why=reservation"},
            {1, 1, 0, 1, 409, "a reservation the signer refused at the start (rev280b L-4)", "why=open"},
            /* the reservation itself passes, and then B9c's rule: the node holds no such round here, so the channel
             * has no terms and is not opened (opened with them: chan_terms.h, ct_open_both); kills b9c-open-no-terms */
            {1, 1, 0, 0, 409, "the reservation itself, its round not held", "why=round"},
        };
        for (size_t k = 0; k < sizeof cs / sizeof cs[0]; k++) {
            size_t m0;
            int st;
            ix_node(&h, 0, 16);
            ix_rec(&h, 1, id, 5, 2, A, cs[k].state);
            CHECK(ix_start(&h) == GZ_OK);
            if (cs[k].refused) h.n->chp->idx[0].refused = 1;   /* as the start leaves a c the signer would not record */
            m0 = h_mark(&h);
            st = ix_cmd_open(&h, cs[k].key_index, 5, A, cs[k].other_round ? rid2 : rid, op);
            CHECK(st == cs[k].want);
            if (st != cs[k].want) printf("  chan_open_reserved: %s answered %d\n", cs[k].what, st);
            if (cs[k].want == 409) {
                CHECK(h_said(&h, m0, cs[k].why) && !h_said(&h, m0, "chan-opened"));
                CHECK(h_said(&h, m0, k + 1 < sizeof cs / sizeof cs[0] ? "chan-index-refused" : "chan-terms-refused"));
                CHECK(!h.n->chp->ch[0].used && h.n->chp->idx[0].state == cs[k].state && h.n->chp->idx[0].refused == cs[k].refused);
                CHECK(!h_said(&h, m0, "chan-index-used"));
            }
            ix_free(&h);
        }
    }
}

/* ---- B9-5: the commit0 hook (signing.h; docs/notes/d2-open.md 3.2 R6, G2) ---------------------------------------
 * gz_chp_commit0 over channels restored from crafted journals, their engines' commitment numbers set by the test (the
 * engine's own opening is test_channel_engine's and chan_terms.h's): the member says yes only for its own
 * channel of the round, opened at its reservation (state 2), commitment 0 complete and not failed; the host only when
 * every member's channel has both commitments 0, naming the others in `missing`. */
static void test_chan_commit0_hook(void)
{
    static h_t h;
    static gz_sign_round_t r;
    uint8_t A[32], id1[32], id2[32], rid[32];
    gz_pset_t miss;
    memset(A, 0x41, 32);
    memset(rid, 0xe1, 32);   /* ix_rec's round */
    memset(&r, 0, sizeof r);
    memcpy(r.id, rid, 32);
    memcpy(r.def.outer_digest, A, 32);
    r.def.n_participants = 3;

    /* the member */
    ix_node(&h, 0, 16);
    ix_open(&h, 1, 0x81, 5, A, NULL, id1);
    ix_rec(&h, 2, id1, 5, 2, A, 2);
    CHECK(ix_start(&h) == GZ_OK);
    {
        chp_chan_t *k = &h.n->chp->ch[0];
        CHECK(k->active && memcmp(k->channel_id, id1, 32) == 0);
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* commitment 0 not complete */
        k->e.p.own_n = 0;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 1);
        k->e.p.failed = 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* a failed channel */
        k->e.p.failed = 0;
        r.id[0] ^= 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* another attempt's round */
        r.id[0] ^= 1;
        r.def.outer_digest[0] ^= 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* another lobby */
        r.def.outer_digest[0] ^= 1;
        h.n->chp->idx[0].state = 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* reserved, never opened at it */
        h.n->chp->idx[0].state = 2;
        h.n->chp->idx[0].refused = 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);                     /* its c refused by the signer at the start */
        h.n->chp->idx[0].refused = 0;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 1);
        k->active = 0;                                                 /* rev280a L-1 (K): not bound at the start */
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);
        k->active = 1;
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 1);
    }
    ix_free(&h);

    /* the host: members 1 and 2 (ix_rec gives position 1; the second record is written with position 2 below) */
    ix_node(&h, 1, 16);
    ix_open(&h, 1, 0x82, 5, A, NULL, id1);
    ix_rec(&h, 2, id1, 5, 1, A, 2);
    ix_open(&h, 3, 0x83, 6, A, NULL, id2);
    ix_rec(&h, 4, id2, 6, 1, A, 2);
    CHECK(ix_start(&h) == GZ_OK);
    {
        chp_t *p = h.n->chp;
        chp_chan_t *k1 = &p->ch[0], *k2 = &p->ch[1];
        chp_idx_t *x2 = memcmp(p->idx[0].channel_id, id2, 32) == 0 ? &p->idx[0] : &p->idx[1];
        x2->pos = 2;
        CHECK(k1->active && k2->active);
        k1->e.p.own_n = 0;
        k1->e.p.other_n = 0;
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && !gz_pset_has(&miss, 1) && gz_pset_has(&miss, 2));
        k2->e.p.other_n = 0;   /* the member's signed, the host's own not complete: still missing */
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && gz_pset_has(&miss, 2));
        k2->e.p.own_n = 0;
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 1 && gz_pset_empty(&miss));
        k2->e.p.other_n = GZ_CHE_NONE;   /* the host's own complete, the member's not signed */
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && gz_pset_has(&miss, 2) && !gz_pset_has(&miss, 1));
        k2->e.p.other_n = 0;
        r.def.n_participants = 4;   /* a third member with no channel */
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && gz_pset_has(&miss, 3) && !gz_pset_has(&miss, 2));
        r.def.n_participants = 3;
        /* rev280a M-1 (C): only member 1 incomplete, member 2 complete: no, and exactly member 1 missing */
        k1->e.p.own_n = GZ_CHE_NONE;
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && gz_pset_has(&miss, 1) && !gz_pset_has(&miss, 2));
        k1->e.p.own_n = 0;
        k1->e.p.other_n = GZ_CHE_NONE;   /* member 1's commitment 0 not signed by the host */
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 0 && gz_pset_has(&miss, 1) && !gz_pset_has(&miss, 2));
        k1->e.p.other_n = 0;
        gz_pset_clear(&miss);
        CHECK(gz_chp_commit0(h.n, &r, &miss) == 1 && gz_pset_empty(&miss));
        r.def.n_participants = 1;   /* no member: never yes */
        CHECK(gz_chp_commit0(h.n, &r, NULL) == 0);
    }
    ix_free(&h);
}

#include "chan_terms.h"   /* B9c: the channel's terms and dates from its factory */
#include "chan_opening.h" /* B9b: the openings O1 to O4 inside the creation round */
#include "chan_ready.h"   /* B9b, part two: channel_ready at Live */
#include "chan_solo.h"    /* CN-1a: a solo tree's channel on its own output of the last tree transaction */
#if SC_ON
#include "chan_pay_on.h"  /* payments on, by the zero-balance gate */
#endif
#include "solo_walk.h"    /* exit.md 6.4a: that member's end date in the whole node */
#include "hostrec_solo.h" /* rows 15 and 16: the host's recovery over its own channels, its plan saved by the node */
#include "verstart.h"     /* journal.md 9.4: the builder version at a start (HH-50) */
#include "solo_gate.h"    /* P4: the zero-balance gate on a held solo round (HH-42) */
#include "solo_round.h"   /* the switch: a new design-2 factory's whole round, by what was proposed and reserved (HH-49) */

/* spec/exit.md C-9, D-c9reorg-11 at the node (RULE-NODE:GUARD_UNSURE_PAY, RULE-NODE:GUARD_UNSURE_WAITS): a member's
 * Live factory with a channel. While its guard has heard from the chain this start, a payment call passes the guard
 * (refused only for the missing link to the host). A restart while Live: the guard has not heard yet, so the call is
 * refused not_live (payments neither stopped nor running: unsure), until the chain answers for the funding; then the
 * call passes the guard again. The channel itself is the test's (a stand-in port, no host): see FC_PORT. */
static void test_unsure_pay_node(void)
{
    terms_t t;
    const uint32_t ack_tip = 1000;
    const uint32_t B = gz_exit_signet().B;
    uint8_t ftx[32], in0[36];
    w_reset();
    FC_ON[1] = 1;
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 11);
    CHECK(host_open(&t, 0) == 200);
    {   /* joined with an update_fee ceiling in its conditions (C463: no ceiling, no channel) */
        gz_lobby_conditions_t cd;
        uint8_t cb[COND_MAX];
        size_t cl;
        lt_key_t hk;
        memset(&cd, 0, sizeof cd);
        cd.max_channel_feerate = 5000;
        cl = gz_ls_cond_encode(&cd, cb, sizeof cb);
        whost(&hk);
        h_arg_t a[4] = {{12, t.scope, 32}, {14, hk.pub, 33}, {16, ADDR, sizeof ADDR - 1}, {18, cb, cl}};
        CHECK(cl > 0 && w_cmd(1, GZ_CMD_LOBBY_JOIN, a, 4) == 200);
    }
    w_run(60000, 500);
    gz_node_t *c = N[1].n;
    CHECK(c->fund_on && c->chp_on && c->chp->pay_on);
    if (!c->fund_on || !c->chp_on) { FC_ON[1] = 0; w_free(1); return; }
    memset(ftx, 0xc8, 32);
    memset(in0, 0x4d, 36);
    in0[32] = 1; in0[33] = in0[34] = in0[35] = 0;
    {   /* the member's acked factory, watched (as test_reorg_buried_node) */
        gz_fund_factory_t *x = &c->fund->fac[0];
        memset(x, 0, sizeof *x);
        x->used = 1; x->seq = 5; x->state = GZ_FUND_ST_ACKED; x->watching = 1;
        memcpy(x->scope, t.scope, 32); memcpy(x->funding.txid, ftx, 32);
        x->amount = 200000; x->script[0] = 0x51; x->script[1] = 0x20; memset(x->script + 2, 0x7d, 32);
        x->ack_tip = ack_tip; x->deadline_blocks = 36; x->deadline = ack_tip + 36;
        x->end_height = 100000; x->own_depth = 2; x->whole_tree = 1; x->exit = gz_exit_signet();
        x->has_tree = 1; x->n_in = 1; memcpy(x->ins[0], in0, 36); memcpy(x->in0, in0, 36);
        gz_action_t wa;
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_TX;
        memcpy(wa.u.watch_tx.txid, ftx, 32);
        wa.u.watch_tx.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_OUTPOINT;
        memcpy(wa.u.watch_outpoint.outpoint.txid, in0, 32);
        wa.u.watch_outpoint.outpoint.vout = 1;
        wa.u.watch_outpoint.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        c->fund->n_watches = 2;
    }
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ex_tip(ack_tip + 5);
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    ev.u.chain.confirmations = B;
    ev.u.chain.height = ack_tip + 3;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_LIVE);
    CHECK(!gz_fd_payments_stopped(c, t.scope) && !gz_fd_payments_unsure(c, t.scope));   /* answered this start */
    {   /* the member's channel in that factory (the test build's command; the host's side is the test's keys) */
        uint8_t peer[33], other[33], key_index[4], ci[4];
        gz_ch_basepoints_t obp;
        CHECK(fc_point(20, 0, peer) && fc_point(21, 0, other) && fc_bp(22, 0, &obp));
        gz_put_u32(key_index, 0);
        gz_put_u32(ci, 0);
        uint8_t bps[5 * 33];
        memcpy(bps, obp.revocation, 33);
        memcpy(bps + 33, obp.payment, 33);
        memcpy(bps + 66, obp.delayed, 33);
        memcpy(bps + 99, obp.htlc, 33);
        memcpy(bps + 132, obp.anchor, 33);
        h_arg_t a[6] = {{12, peer, 33}, {14, t.scope, 32}, {16, key_index, 4}, {18, ci, 4}, {20, other, 33},
                        {22, bps, sizeof bps}};
        size_t mark = N[1].n_log;
        CHECK(w_cmd(1, 0x7e91, a, 6) == 200);
        CHECK(said(1, mark, "chan-opened") == 1 && said(1, mark, "pay-not-set-up") == 0);
    }
    CHECK(fc_invoice_refused(1, "host_offline"));                 /* past the guard: only the link is missing */
    /* a restart while Live: the guard has not heard from the chain yet this start */
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    c = N[1].n;
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_LIVE && !gz_fd_payments_stopped(c, t.scope));
    CHECK(gz_fd_payments_unsure(c, t.scope) == 1);                                       /* RULE-NODE:GUARD_UNSURE_WAITS */
    CHECK(fc_invoice_refused(1, "not_live"));                     /* not host_offline: RULE-NODE:GUARD_UNSURE_PAY */
    /* the chain view tells the funding's watches pending (its block still being linked, link_step) and the tip
     * synced without them (review A of #274, M-1): pending is no answer, so payments still wait, LIVE */
    ex_tip(ack_tip + 6);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_WATCH_PENDING;
    ev.u.chain.is_tx = 1;
    memcpy(ev.u.chain.txid, ftx, 32);
    CHECK(w_event(1, &ev) == GZ_OK);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_WATCH_PENDING;
    memcpy(ev.u.chain.outpoint.txid, in0, 32);
    ev.u.chain.outpoint.vout = 1;
    CHECK(w_event(1, &ev) == GZ_OK);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_TIP_SYNCED;
    ev.u.chain.height = ack_tip + 6;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_LIVE && !gz_fd_payments_stopped(c, t.scope));
    CHECK(gz_fd_payments_unsure(c, t.scope) == 1);
    CHECK(fc_invoice_refused(1, "not_live"));
    /* the chain answers for the funding: the call passes the guard again */
    ex_tip(ack_tip + 7);
    memset(&ev.u.chain, 0, sizeof ev.u.chain);
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    ev.u.chain.confirmations = B + 2;
    ev.u.chain.height = ack_tip + 3;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_LIVE && gz_fd_payments_unsure(c, t.scope) == 0);
    CHECK(fc_invoice_refused(1, "host_offline"));
    no_errors(1);
    FC_ON[1] = 0;
    w_free(1);
}

/* revcrb L-2 at the node: the guard's table full of REORGANISED entries (other factories, placed here), a member's
 * factory goes Live unguarded: payments stopped (fail closed), a line and the person's funding_unguarded item naming
 * the funding txid; a restart keeps both. */
static void test_unguarded_node(void)
{
    terms_t t;
    const uint32_t ack_tip = 1000;
    const uint32_t B = gz_exit_signet().B;
    uint8_t ftx[32], in0[36];
    w_reset();
    w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    for (int n = 0; n <= 1; n++) CHECK(w_start(n) == GZ_OK);
    make_terms(&t, 3, 3, 11);
    CHECK(host_open(&t, 0) == 200);
    CHECK(member_join(1, &t) == 200);
    w_run(60000, 500);
    gz_node_t *c = N[1].n;
    CHECK(c->fund_on);
    if (!c->fund_on) { w_free(1); return; }
    memset(ftx, 0xca, 32);
    memset(in0, 0x4d, 36);
    in0[32] = 1; in0[33] = in0[34] = in0[35] = 0;
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) {   /* other factories, each reorganised out (none let go) */
        gz_fund_guard_t *g = &c->fund->guard[i];
        memset(g, 0, sizeof *g);
        g->used = 1; g->state = GZ_FUND_G_REORGED; g->seq = ++c->fund->guard_seq;
        memset(g->scope, (int)(0x60 + i), 32);
        memset(g->funding.txid, (int)(0x60 + i), 32);
        g->n_in = 1; memset(g->ins[0], (int)(0x80 + i), 36);
        g->depth = B; g->conf_known = 1;
    }
    {
        gz_fund_factory_t *x = &c->fund->fac[0];
        memset(x, 0, sizeof *x);
        x->used = 1; x->seq = 5; x->state = GZ_FUND_ST_ACKED; x->watching = 1;
        memcpy(x->scope, t.scope, 32); memcpy(x->funding.txid, ftx, 32);
        x->amount = 200000; x->script[0] = 0x51; x->script[1] = 0x20; memset(x->script + 2, 0x7d, 32);
        x->ack_tip = ack_tip; x->deadline_blocks = 36; x->deadline = ack_tip + 36;
        x->end_height = 100000; x->own_depth = 2; x->whole_tree = 1; x->exit = gz_exit_signet();
        x->has_tree = 1; x->n_in = 1; memcpy(x->ins[0], in0, 36); memcpy(x->in0, in0, 36);
        gz_action_t wa;
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_TX;
        memcpy(wa.u.watch_tx.txid, ftx, 32);
        wa.u.watch_tx.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        memset(&wa, 0, sizeof wa);
        wa.kind = GZ_ACTION_WATCH_OUTPOINT;
        memcpy(wa.u.watch_outpoint.outpoint.txid, in0, 32);
        wa.u.watch_outpoint.outpoint.vout = 1;
        wa.u.watch_outpoint.depth = B;
        CHECK(gz_watch_note(c, &wa, ENG_FUNDING) == 1);
        c->fund->n_watches = 2;
    }
    size_t mark = N[1].n_log;
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ex_tip(ack_tip + 5);
    ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
    memcpy(ev.u.chain.txid, ftx, 32);
    ev.u.chain.confirmations = B;
    ev.u.chain.height = ack_tip + 3;
    CHECK(w_event(1, &ev) == GZ_OK);
    w_run(2000, 100);
    CHECK(gz_fund_scope_state(c->fund, t.scope, NULL) == GZ_FUND_SCOPE_LIVE);
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_UNGUARDED && c->fund->guard_lost == 0);
    CHECK(gz_fd_payments_stopped(c, t.scope) == 1);                                       /* RULE-NODE:GUARD_STOPS_PAY */
    CHECK(said(1, mark, "funding-unguarded payments=stopped") == 1);                      /* RULE-NODE:UNGUARDED_TOLD */
    wview_t *w = view_of(1, GZ_VIEW_ATTENTION, "att_fu_cacacacacacacaca");
    gz_bytes_t v;
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_UNGUARDED);
    CHECK(vf(w, GZ_VAT_FUNDING_TXID, &v) && v.len == 32 && v.data[0] == 0xca);
    const gz_api_attention *pa = pv_att("att_fu_cacacacacacacaca");
    CHECK(pa && !strcmp(pa->code, "funding_unguarded") && strstr(pa->params_json, "\"funding_txid\":\"caca") != NULL);
    for (size_t i = 0; i < GZ_FUND_MAX_GUARDED; i++) CHECK(c->fund->guard[i].state == GZ_FUND_G_REORGED);
    /* a restart: the hand-placed entries are not in the journal, so the table has room now; the factory stays
     * UNGUARDED from its own record, its item raised again */
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    c = N[1].n;
    CHECK(gz_fund_guard_state(c->fund, t.scope, NULL) == GZ_FUND_G_UNGUARDED && gz_fd_payments_stopped(c, t.scope) == 1);
    w = view_of(1, GZ_VIEW_ATTENTION, "att_fu_cacacacacacacaca");
    CHECK(w && !w->gone && vf8(w, GZ_VAT_CODE) == GZ_ATT_FUNDING_UNGUARDED);             /* RULE-NODE:STOPPED_VIEW_KEPT */
    no_errors(1);
    w_free(1);
}

/* Review of #133: a member's round given up and taken up again, the node's half (the signing tests take
 * each trigger: a bad result, the step timeout, the host's abort). Member 1 holds attempt 1 Signed; the
 * host's signed round_abort makes it Unfinished and its lobby hears Retry for the check it holds. The
 * host then completes the attempt after all (the round Active again with every tier done, as a valid
 * round_tier_result leaves it; set here) and sends round_complete: member 1 acks, and its lobby is told
 * Funding in the same batch as the saved ack, and the funding engine takes the acked factory (C11 from
 * the member's own ack). Its funding buried, the factory is reported Live: the round is Live, the lobby
 * Active, and the journal says Live. Before the fix the lobby stayed Open, no factory was followed, and
 * the burial changed nothing. Between the ack and the burial: (1) a restart: the lobby comes back
 * Funding and the factory is followed from the journal, so the burial still gives Live (the forged
 * round has no records before its ack, so its round_completed record is replaced in the journal by the
 * end of this world's signing stand-in round for the check, to which the lobby's hand-off went; the
 * signing engine's own restart is test_revived_round_funding's, and a round loaded from the journal
 * cannot be had in this world: see the PR); (2) the node stopped
 * between the ack's batch and the funding engine's (the factory lost; set here): after the start the
 * held Complete round gives the factory again at a tip, with its deadline from the ack, and the burial
 * still gives Live. A round not acked is never given so. (3) The host gives the acked attempt up after
 * all: the lobby leaves Funding on the Retry for the check its Funding came from (review A of #137, H1).
 * (4) The pass's limits (reviews of #137). And a Funding that does not reach its slot arms the pass.
 * Re-reviews of #137: (5) the lobby cancelled after the revived ack (its slot gone) and the factory lost:
 * given again with the member's B; (6) the lobby's end reaching the signing engine with nothing told, then
 * the ack (its Funding swallowed): the pass armed all the same; (7) a Complete round of the seat's earlier keys
 * keeps its exposure entry followed, one the funding engine refuses raises the person's attention, and an
 * arm while the pass runs does not begin it again. Re-reviews of #137, round 5: (12) to (15) a second lobby whose
 * factories are all Abandoned (attempt 1 acked, then given up) is not dropped while a creation of it is in progress:
 * attempt 2 held Unfinished with partial signatures out (12), Active before any partial signature (13: its result
 * may still come and be acked, whatever the signing engine's partial-signature fact says), an exposure entry of no known lobby with
 * partial signatures out (14, fail closed), or a factory of it waiting past the table (15); our factory waits past the
 * table and the person is told, as with nothing to drop; once that creation is over, the lobby is droppable again.
 * (16) Our factory waiting past the table, the second lobby then settled: the pass after a start drops it from inside
 * the funding engine's own step, its slot open: left (reason 1), one batch, told, and our factory given the place in
 * the same step. (17) As (10), then a start, and another: the watch_dropped notice is raised again each time, naming
 * the lobby and its host. (18) As (10) with our outpoint followed under another tree: the funding engine would refuse
 * our factory, so no lobby is dropped for it, at the ack or in the pass. #141, round 3: in (10) the acked round of the
 * dropped lobby exists before the drop, which archives it; (19) as (10), the second lobby with an Abandoned attempt
 * that left memory too, and a third lobby (never dropped) with a closed seat's Abandoned attempt: the drop archives the
 * second lobby's two attempts in its own batch (exposure_archived) and nothing else; the second lobby's join is then
 * taken and the new seat readies, while the third lobby's is still refused (closed_seat_followed); an attempt of the
 * second lobby made after the rejoin, Abandoned, is followed, and refuses a further join once its seat is closed, until
 * it is Dead. (20) As (19), then a start: the archive is read back from the journal and the join is taken. (21) As
 * (19) with 17 Abandoned attempts of the second lobby, past what one archive names (reviews of #141, round 4: B R4-2,
 * A R4-N2): the drop archives none of them and saves no exposure_archived, the join stays refused
 * (closed_seat_followed), the attempts are followed again, and once input 0's spenders are buried they are Dead and
 * the join is taken. Every item is also checked in the program's GET /status list, built from node 1's own notices. */
static void test_revived_round_live(void)
{
    for (int restart = 0; restart < 22; restart++) {
        terms_t t, t2, t3;
        gz_tree_params_t prm;
        gz_tree_conditions_t cond;
        gz_link_t l;
        lt_key_t hk;
        gz_lobby_msg_t g;
        uint8_t me = 0, id[32], ftx[94], ftxid[32], script[34], in0[36], why[2] = {0, 4};
        static uint8_t prop[GZ_SIGN_MAX_PROPOSAL];
        static gz_tree_participant_t parts[4];
        const uint32_t ack_tip = 1000, end_height = 100000;
        const uint64_t amount = 200000;
        memset(&t3, 0, sizeof t3);
        w_reset();
        w_node(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node_engine(1, 1, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node(2, 2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        w_node(3, 3, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
        for (int n = 0; n <= 3; n++) CHECK(w_start(n) == GZ_OK);
        make_terms(&t, 3, 3, 11);   /* three members fill it; the deadline within the run */
        CHECK(host_open(&t, 0) == 200);
        for (int n = 1; n <= 3; n++) CHECK(member_join(n, &t) == 200);
        if (restart == 10 || restart >= 12) {   /* a second lobby, member 1 alone in it: the one the watch budget drops */
            make_terms(&t2, 3, 3, 4000);
            if (restart >= 19) make_terms(&t3, 3, 3, 4100);   /* (19): a third lobby's scope, never joined here */
            CHECK(host_open(&t2, 0) == 200 && member_join(1, &t2) == 200);
        }
        w_run(60000, 500);   /* the ready window, the start, the hand-off to the engine */
        gz_node_t *c = N[1].n;
        int si = gz_route_slot_by_scope(c, t.scope);
        slot_t *s = slot(1, &t);
        whost(&hk);
        CHECK(s && si >= 0 && c->sign_on && c->fund_on && s->lobby.m.have_terms && s->lobby.m.start_len > 0);
        if (!s || si < 0 || !c->fund_on || !s->lobby.m.start_len || !gz_route_slot_link(c, si, &l) ||
            gz_lobby_decode_env(s->lobby.m.start_msg, s->lobby.m.start_len, &g) != GZ_DEC_OK ||
            gz_tree_params(&s->lobby.m.terms, 3, &prm) != GZ_TREE_P_OK) {
            CHECK(0);
            printf("  member 1: slot %d fund %d round %d host %d; its lines:\n", si, c->fund_on, member_round(1, &t), host_state(&t));
            for (size_t i = 0; i < N[1].n_log; i++)
                if (N[1].log[i].a.kind == GZ_ACTION_NOTIFY && (strstr(N[1].log[i].text, "sign") || strstr(N[1].log[i].text, "lobby") ||
                                                               strstr(N[1].log[i].text, "error") || strstr(N[1].log[i].text, "seat")))
                    printf("    %s\n", N[1].log[i].text);
            w_free(3);
            return;
        }
        CHECK(!memcmp(l.remote.key, hk.pub, 33));                    /* the host's key signs its round messages */
        for (uint8_t j = 1; j <= 3; j++) if (!me || prm.depth[j - 1] > prm.depth[me - 1]) me = j;
        memset(&cond, 0, sizeof cond);
        cond.exit = gz_exit_signet();
        cond.funding_deadline_blocks = 36;
        CHECK(gz_tree_may_ack(end_height, prm.depth[me - 1], ack_tip, &cond));
        /* the funding transaction: one input, the factory's output 0 */
        memset(in0, 0x6a, 36); in0[32] = in0[33] = in0[34] = in0[35] = 0;
        script[0] = 0x51; script[1] = 0x20; memset(script + 2, 0x7d, 32);
        {
            uint8_t *p = ftx;
            static const uint8_t ver[4] = {2, 0, 0, 0}, seq[4] = {0xff, 0xff, 0xff, 0xff}, lock[4] = {0};
            memcpy(p, ver, 4); p += 4;
            *p++ = 1; memcpy(p, in0, 36); p += 36; *p++ = 0; memcpy(p, seq, 4); p += 4;
            *p++ = 1; for (int k = 0; k < 8; k++) *p++ = (uint8_t)(amount >> (8 * k));
            *p++ = 34; memcpy(p, script, 34); p += 34;
            memcpy(p, lock, 4); p += 4;
            CHECK((size_t)(p - ftx) == sizeof ftx);
        }
        gz_tx_txid(ftx, sizeof ftx, ftxid);
        /* its saved round_propose: what the acked factory is read from (fd_proposed_tx) */
        size_t plen;
        {
            gz_tree_proposal_t p;
            gz_rmsg_propose_in_t pin;
            gz_rmsg_wr_t w;
            uint8_t rid[32], hr[32], sig[64];
            memset(&p, 0, sizeof p); memset(&pin, 0, sizeof pin); memset(parts, 0, sizeof parts);
            memset(rid, 0xe5, 32); memset(hr, 0x13, 32); memset(sig, 0x99, 64);
            for (int k = 0; k < 4; k++) {
                memset(parts[k].factory_key, 0x21 + k, 33); parts[k].factory_key[0] = 2;
                memset(parts[k].contribution_key, 0x41 + k, 33); parts[k].contribution_key[0] = 2;
                memset(parts[k].bind_by_contribution, 0x61 + k, 64);
            }
            p.purpose = 1; p.terms_version = 1; memset(p.terms_digest, 0x14, 32);
            memcpy(p.funding_txid, ftxid, 32); p.funding_vout = 0; p.funding_amount = amount;
            memcpy(p.funding_script, script, 34); p.funding_script_len = 34;
            p.funding_tx = ftx; p.funding_tx_len = sizeof ftx;
            p.participants = parts; p.n_participants = 4;
            p.n_tiers = 1; p.tier_sizes[0] = 1;
            p.end_height = end_height; p.tree_anchors = 1; p.tree_feerate = 100; p.lstock_delay = 144;
            p.fixed_levels = 3; p.k = 1; p.layer_step = 144; p.layer_states = 4;
            p.nonces_due_ms = 60000; p.sigs_due_ms = 59999;
            pin.round_id = rid; pin.check_id = g.check_id; pin.host_random = hr; pin.p = &p;
            plen = gz_rmsg_propose_encode(&pin, prop, sizeof prop);
            CHECK(plen > 0);
            gz_rmsg_wr_init(&w, prop + plen, sizeof prop - plen);
            gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
            CHECK(gz_rmsg_wr_ok(&w));
            plen += w.n;
        }
        /* attempt 1, held: Signed, its last partial signatures out, for the check the lobby holds */
        gz_sign_round_t *r = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 1];
        memset(r, 0, sizeof *r);
        memset(id, 0xe5, 32);
        memcpy(r->id, id, 32);
        r->state = GZ_SIGN_ROUND_ACTIVE; r->ever_partial = 1; r->attempt = 1;
        r->def.n_tiers = 1; r->tier = 0; r->tier_state[0] = GZ_SIGN_TIER_SIGNED;
        r->def.n_participants = 4; r->me = me;
        memcpy(r->def.participants[0].contribution_key, l.remote.key, 33);
        memcpy(r->def.participants[me].contribution_key, l.local.key, 33);
        r->def.n_items = 1; r->have_final[0] = 1;
        /* its one item signed by the host and this member: the whole tree as a member holds it (C11; messages.md 7.6) */
        r->def.items[0].n_signers = 2; r->def.items[0].signers[0] = 0; r->def.items[0].signers[1] = me;
        memcpy(r->def.outer_digest, t.scope, 32);
        memcpy(r->check_id, g.check_id, 32);
        memcpy(r->def.funding_txid, ftxid, 32); r->def.funding_vout = 0; r->def.funding_amount = amount;
        memcpy(r->def.funding_script, script, 34);
        r->def.end_height = end_height;
        r->n_fin = 1; memcpy(r->fin[0], in0, 36);
        memcpy(r->proposal, prop, plen); r->proposal_len = (uint32_t)plen; r->proposal_saved = 1;
        size_t xn0 = c->sign->n_exposures;
        if (restart == 5) {   /* its exposure record, as its partial signatures out left it */
            gz_sign_exposed_t *x = &c->sign->exposed[xn0];
            memset(x, 0, sizeof *x);
            memset(&c->sign->exposures[xn0], 0, sizeof c->sign->exposures[0]);
            memcpy(x->round_id, id, 32);
            x->n_fin = 1; memcpy(x->fin[0], in0, 36);
            x->has_scope = 1; memcpy(x->scope, t.scope, 32);
            memcpy(c->sign->exposures[xn0].funding.txid, ftxid, 32);
            c->sign->n_exposures = xn0 + 1;
        }
        ex_tip(ack_tip);
        if (restart == 6) {
            /* review A of #137, L5: the lobby's end reaches the signing engine (gz_sign_cancel: REPORT_ONCE set,
             * no Retry told) while the slot still holds it, and the host then completes attempt 1: the ack's
             * Funding is swallowed, nothing is told, and the node's pass is armed all the same and follows
             * the acked factory from the round */
            gz_action_list_t al;
            gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
            CHECK(gz_sign_cancel(c->sign, t.scope, &al) == GZ_OK && r->reported && !r->retry_told);
            r->tier_state[0] = GZ_SIGN_TIER_DONE;                     /* a valid result */
            c->fd_acked_scan = 0;
            rv_host_msg(&hk, &l, GZ_SIGN_MSG_COMPLETE, t.scope, id, NULL);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->tail_len > 0 && r->ack_tip == ack_tip);   /* acked */
            CHECK(member_round(1, &t) != GZ_LOBBY_FUNDING && !rv_factory(c, ftxid));                 /* nothing told */
            CHECK(c->fd_acked_scan == 1);                             /* the pass armed */
            ex_tip(ack_tip + 1);
            const gz_fund_factory_t *f6 = rv_factory(c, ftxid);
            CHECK(f6 && f6->state == GZ_FUND_ST_ACKED && f6->ack_tip == ack_tip && f6->whole_tree);
            memset(r, 0, sizeof *r);
            no_errors(3);
            w_free(3);
            continue;
        }
        /* the host's signed round_abort: Unfinished, and the lobby hears Retry for its check */
        rv_host_msg(&hk, &l, GZ_SIGN_MSG_ABORT, t.scope, id, why);
        CHECK(r->state == GZ_SIGN_ROUND_UNFINISHED && r->why == GZ_SIGN_WHY_HOST_ABORT);
        CHECK(member_round(1, &t) != GZ_LOBBY_FUNDING && s->lobby.m.start_len == 0);   /* the check is spent */
        gz_fd_acked_arm(c);                                           /* as at a start: never a round not acked */
        ex_tip(ack_tip);
        CHECK(!rv_factory(c, ftxid) && c->fd_acked_scan == 0);
        if (restart == 5) CHECK(rv_exposed(c, ftxid));               /* Unfinished: followed as an exposure */
        if (restart >= 8) {
            /* re-reviews of #137, round 3. (8) Medium 3: another output of the same funding transaction is
             * followed already (a damaged journal), so the funding engine does not follow the acked factory
             * after all: the person is told at once, in the ack's own step, not at the next start. Round 4,
             * ruling 2: the ack is never refused for room. (9) The table full of acked factories of other lobbies
             * (none to drop; the proposal's check keeps this from happening): the ack is made, the factory waits
             * past the table, and the person is told (funding_unwatched). (10) The table full, the second lobby's
             * factories all Abandoned: its oldest is dropped, in the ack's step, never silently: its status
             * "dropped" saved in one batch with the lobby's watch_dropped, its leave's lobby_ended and the slot's
             * slot_closed; `leave` reason 1 sent; the person told (watch_dropped); and our factory followed. An
             * acked round of the dropped lobby Abandoned is not alerted any more (ruling 4), and the pass makes room
             * the same way, one tip, then gives the round at the next. (11) Review B's Blocker: a factory already
             * followed on our outpoint with another tree (an earlier attempt's ack): never a silent match; the ack's
             * factory is refused, the round not counted followed, and the person told, the item kept up */
            gz_fund_t *fu = c->fund;
            static gz_fund_factory_t keep8[GZ_FUND_MAX_FACTORIES];
            size_t m8 = N[1].n_log, ms8 = NSENT, nb8 = N[1].n_batches;
            memcpy(keep8, fu->fac, sizeof keep8);
            if (restart == 8 || restart == 11) {
                gz_fund_factory_t *x8 = &fu->fac[GZ_FUND_MAX_FACTORIES - 1];
                memset(x8, 0, sizeof *x8);
                x8->used = 1; x8->state = GZ_FUND_ST_ACKED; memcpy(x8->scope, t.scope, 32);
                memcpy(x8->funding.txid, ftxid, 32); x8->funding.vout = restart == 8 ? 1 : 0; x8->deadline = 900000;
                x8->has_tree = 1; memset(x8->tree_digest, 0x77, 32); x8->ack_tip = ack_tip - 40;   /* another ack's */
            } else
                for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {
                    memset(&fu->fac[k], 0, sizeof fu->fac[k]);
                    fu->fac[k].used = 1; fu->fac[k].state = GZ_FUND_ST_ACKED; fu->fac[k].seq = 100 + k;
                    memset(fu->fac[k].scope, 0x99, 32); memset(fu->fac[k].funding.txid, (int)(0xa0 + k), 32);
                    fu->fac[k].deadline = 900000;
                }
            if (restart == 10 || restart >= 12) {   /* the second lobby's two attempts, both Abandoned: fac[6] the older */
                fu->fac[2].state = fu->fac[6].state = GZ_FUND_ST_ABANDONED;
                memcpy(fu->fac[2].scope, t2.scope, 32); memcpy(fu->fac[6].scope, t2.scope, 32);
                fu->fac[2].seq = 50; fu->fac[6].seq = 40;
                CHECK(slot(1, &t2) != NULL);
            }
            gz_sign_round_t *q2 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 5];   /* (12), (13): the second lobby's attempt 2 */
            size_t xq = c->sign->n_exposures;
            if (restart == 12 || restart == 13) {
                memset(q2, 0, sizeof *q2);
                q2->state = restart == 12 ? GZ_SIGN_ROUND_UNFINISHED : GZ_SIGN_ROUND_ACTIVE;
                q2->ever_partial = restart == 12; q2->def.purpose = 1;   /* (13): before any partial signature */
                memset(q2->id, 0xee, 32); memcpy(q2->def.outer_digest, t2.scope, 32);
                memset(q2->def.funding_txid, 0xfe, 32);
            }
            if (restart == 14) {   /* an exposure entry of no known lobby, partial signatures out */
                uint8_t xin[1][36];
                memset(xin[0], 0x6b, 36); xin[0][32] = xin[0][33] = xin[0][34] = xin[0][35] = 0;
                ex_forge(c, xq, GZ_SIGN_ROUND_UNFINISHED, 0xef, 0xff, (const uint8_t (*)[36])xin, 1);
                c->sign->n_exposures = xq + 1;
            }
            if (restart == 15) {   /* one of the second lobby's waiting past the table */
                memset(&fu->pending[0], 0, sizeof fu->pending[0]);
                fu->pending[0].used = 1; memcpy(fu->pending[0].scope, t2.scope, 32);
                memset(fu->pending[0].funding.txid, 0xfd, 32); fu->pending[0].deadline = 900000;
            }
            if (restart == 16) fu->fac[2].state = fu->fac[6].state = GZ_FUND_ST_ACKED;   /* at the ack: nothing to drop */
            if (restart == 18) {   /* our outpoint followed already, under another tree (another ack's) */
                gz_fund_factory_t *x18 = &fu->fac[GZ_FUND_MAX_FACTORIES - 1];
                memset(x18, 0, sizeof *x18);
                x18->used = 1; x18->state = GZ_FUND_ST_ACKED; memcpy(x18->scope, t.scope, 32); x18->seq = 115;
                memcpy(x18->funding.txid, ftxid, 32); x18->deadline = 900000;
                x18->has_tree = 1; memset(x18->tree_digest, 0x77, 32); x18->ack_tip = ack_tip - 40;
            }
            /* (10), (19), (20): an acked attempt of the second lobby, Abandoned with no factory, held (q) with its exposure
             * entry; (19), (20): an earlier attempt of it that left memory Abandoned, and a third lobby's (a closed seat's,
             * never dropped); (20): that earlier attempt's records in the journal, as a start reads them (#141, round 3) */
            gz_sign_round_t *q = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 4];
            uint8_t qid[32], qin[3][36];
            memset(qid, 0xec, 32);
            for (int k = 0; k < 3; k++) { memset(qin[k], 0x6c + k, 36); qin[k][32] = qin[k][33] = qin[k][34] = qin[k][35] = 0; }
            if (restart == 10 || restart >= 19) {
                size_t xn = c->sign->n_exposures;
                memset(q, 0, sizeof *q);
                q->state = GZ_SIGN_ROUND_ABANDONED; q->ack_tip = ack_tip;
                memcpy(q->id, qid, 32); memcpy(q->def.outer_digest, t2.scope, 32);
                memset(q->def.funding_txid, 0xfc, 32);
                ex_forge(c, xn, GZ_SIGN_ROUND_FREE, 0xec, 0xfc, (const uint8_t (*)[36])&qin[0], 1);
                c->sign->exposed[xn].has_scope = 1; memcpy(c->sign->exposed[xn].scope, t2.scope, 32);
                c->sign->n_exposures = ++xn;
                if (restart >= 19) {
                    ex_forge(c, xn, GZ_SIGN_ROUND_ABANDONED, 0xe7, 0xf7, (const uint8_t (*)[36])&qin[1], 1);
                    c->sign->exposed[xn].has_scope = 1; memcpy(c->sign->exposed[xn].scope, t2.scope, 32);
                    c->sign->n_exposures = ++xn;
                    if (restart == 20) j_old_attempt(1, t2.scope, 0xe7, 0xf7, qin[1], GZ_SIGN_END_ABANDONED);
                    ex_forge(c, xn, GZ_SIGN_ROUND_ABANDONED, 0xe8, 0xf8, (const uint8_t (*)[36])&qin[2], 1);
                    c->sign->exposed[xn].has_scope = 1; memcpy(c->sign->exposed[xn].scope, t3.scope, 32);
                    c->sign->n_exposures = ++xn;
                    for (int k = 0; restart == 21 && k < (int)GZ_SIGN_ARCHIVE_MAX - 1; k++) {   /* (21): 17 in all */
                        ex_forge(c, xn, GZ_SIGN_ROUND_ABANDONED, (uint8_t)(0xd0 + k), (uint8_t)(0xb0 + k),
                                 (const uint8_t (*)[36])&qin[1], 1);
                        c->sign->exposed[xn].has_scope = 1; memcpy(c->sign->exposed[xn].scope, t2.scope, 32);
                        c->sign->n_exposures = ++xn;
                    }
                }
            }
            att_clear(1, t.scope);
            r->state = GZ_SIGN_ROUND_ACTIVE; r->tier_state[0] = GZ_SIGN_TIER_DONE;
            rv_host_msg(&hk, &l, GZ_SIGN_MSG_COMPLETE, t.scope, id, NULL);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->tail_len > 0 && r->has_ack_depth && r->ack_depth == prm.depth[me - 1]);
            if (restart == 8) {
                CHECK(said(1, m8, "fund-acked-not-followed") == 1 && unwatched_view(1, t.scope) != NULL);
            } else if (restart == 11) {
                CHECK(said(1, m8, "fund-acked-refused") == 1 && fu->other_ack == 1);
                CHECK(unwatched_view(1, t.scope) != NULL && !unwatched_view(1, t.scope)->gone);
                CHECK(fu->fac[GZ_FUND_MAX_FACTORIES - 1].ack_tip == ack_tip - 40);       /* its own ack kept */
                ex_tip(ack_tip + 1);
                ex_tip(ack_tip + 2);
                CHECK(unwatched_view(1, t.scope) != NULL && !unwatched_view(1, t.scope)->gone);   /* still up */
            } else if (restart == 9) {
                CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);                       /* acked: the lobby in Funding */
                CHECK(!rv_factory(c, ftxid) && said(1, m8, "fund-acked-not-followed") == 1);
                CHECK(unwatched_view(1, t.scope) != NULL && !unwatched_view(1, t.scope)->gone);   /* told */
                CHECK(said(1, m8, "watch-dropped") == 0);                              /* nothing to drop */
                {   /* round 5 (review A's L7): GET /status says it, as the program builds it from the node's notice */
                    char a9[24];
                    fu_id(a9, id);
                    CHECK(pv_agrees(a9, "funding_unwatched") && pv_att(a9) && pv_att(a9)->lobby_id);
                }
            } else if (restart >= 12 && restart <= 15) {
                /* round 5, ruling 1: the second lobby has a creation in progress, so it is not dropped (no leave, no
                 * notice, its factories still followed); our factory waits past the table and the person is told */
                uint8_t vs[32];
                gz_outpoint_t vo;
                char a12[24];
                CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);                       /* acked */
                CHECK(slot(1, &t2) != NULL && sent_count(1, ms8, GZ_KIND_LEAVE) == 0 && said(1, m8, "watch-dropped") == 0);
                CHECK(fu->fac[2].used && fu->fac[2].state == GZ_FUND_ST_ABANDONED && !memcmp(fu->fac[2].scope, t2.scope, 32));
                CHECK(fu->fac[6].used && fu->fac[6].state == GZ_FUND_ST_ABANDONED && !memcmp(fu->fac[6].scope, t2.scope, 32));
                CHECK(!gz_fund_scope_dropped(fu, t2.scope));
                CHECK(!rv_factory(c, ftxid) && said(1, m8, "fund-acked-not-followed") == 1);   /* past the table */
                CHECK(unwatched_view(1, t.scope) != NULL && !unwatched_view(1, t.scope)->gone);   /* told */
                fu_id(a12, id);
                CHECK(pv_agrees(a12, "funding_unwatched"));
                CHECK(!gz_fund_member_victim_if(fu, t.scope, gz_fd_scope_busy, c, vs, &vo));
                CHECK(gz_fund_member_victim(fu, t.scope, vs, &vo) == (restart != 15));   /* the table alone would have */
                /* that creation over: the lobby is droppable again */
                if (restart == 12 || restart == 13) q2->state = GZ_SIGN_ROUND_ABANDONED;
                if (restart == 14) c->sign->exposed[xq].state = GZ_SIGN_ROUND_ABANDONED;
                if (restart == 15) memset(&fu->pending[0], 0, sizeof fu->pending[0]);
                CHECK(gz_fund_member_victim_if(fu, t.scope, gz_fd_scope_busy, c, vs, &vo) && !memcmp(vs, t2.scope, 32));
                memset(fu->pending, 0, sizeof fu->pending);
            } else if (restart == 16) {
                /* round 5, ruling 47, and review B's L6: our factory waits past the table; the second lobby then
                 * settled, the pass after a start drops it from inside the funding engine's own step, its slot open: the
                 * slot left with `leave` reason 1, its watch_dropped, lobby_ended and slot_closed and the funding engine's
                 * "dropped" in one batch, the person told; and our factory takes the place freed in the same step, its
                 * first status saved again in that batch; its funding_unwatched item is withdrawn */
                size_t m16, ms16, nb16, pend = 0;
                int one = 0;
                char w16[24], a16[24];
                gz_lobby_msg_t g16;
                uint8_t vtx16[32], vtx16b[32];
                memset(vtx16, 0xa6, 32);
                memset(vtx16b, 0xa2, 32);
                memcpy(w16, GZ_NODE_FD_WD_ID, sizeof GZ_NODE_FD_WD_ID);   /* round 6, ruling 50: one item for every drop */
                fu_id(a16, id);
                CHECK(!rv_factory(c, ftxid) && said(1, m8, "fund-acked-not-followed") == 1 && said(1, m8, "watch-dropped") == 0);
                for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) pend += fu->pending[k].used && !memcmp(fu->pending[k].funding.txid, ftxid, 32);
                CHECK(pend == 1 && pv_agrees(a16, "funding_unwatched"));
                fu->fac[2].state = fu->fac[6].state = GZ_FUND_ST_ABANDONED;            /* both attempts given up */
                m16 = N[1].n_log; ms16 = NSENT; nb16 = N[1].n_batches;
                gz_fd_acked_arm(c);                                                     /* as at a start */
                ex_tip(ack_tip + 1);
                CHECK(said(1, m16, "watch-dropped") == 1 && slot(1, &t2) == NULL && sent_count(1, ms16, GZ_KIND_LEAVE) == 1);
                CHECK(last_sent(1, ms16, GZ_KIND_LEAVE, hk.pub, &g16) && g16.has_reason && g16.reason == 1);
                /* round 6, ruling 49 (round 5 dropped the older factory only): the lobby dropped whole */
                CHECK(gz_fund_scope_dropped(fu, t2.scope) && !rv_factory(c, vtx16) && !rv_factory(c, vtx16b) && fu->drop_count == 1);
                CHECK(rv_factory(c, ftxid) != NULL && rv_factory(c, ftxid)->state == GZ_FUND_ST_ACKED);   /* in the same step */
                pend = 0;
                for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) pend += fu->pending[k].used && !memcmp(fu->pending[k].funding.txid, ftxid, 32);
                CHECK(pend == 0);
                for (size_t b16 = nb16; b16 < N[1].n_batches; b16++) {
                    size_t st16 = 0;
                    for (size_t k = 0; k < N[1].batches[b16].n; k++) st16 += N[1].batches[b16].recs[k].type == GZ_FUND_REC_STATUS;
                    one |= rv_batch_has(1, (long)b16, GZ_REC_WATCH_DROPPED) && rv_batch_has(1, (long)b16, GZ_REC_LOBBY_ENDED) &&
                           rv_batch_has(1, (long)b16, GZ_RECORD_SLOT_CLOSED) && st16 >= 2;
                }
                CHECK(one);                                                              /* one batch */
                CHECK(pv_agrees(w16, "watch_dropped") && vf8(view_of(1, GZ_VIEW_ATTENTION, w16), GZ_VAT_CODE) == GZ_ATT_WATCH_DROPPED);
                ex_tip(ack_tip + 2);
                CHECK(unwatched_view(1, t.scope) != NULL && unwatched_view(1, t.scope)->gone && !pv_att(a16));   /* withdrawn */
                CHECK(said(1, m16, "watch-dropped") == 1 && slot(1, &t) != NULL);       /* nothing more dropped */
            } else if (restart == 18) {
                /* round 5, ruling 47: the funding engine would refuse our factory (another ack of its outpoint): no lobby
                 * is dropped for it, at the ack or in the pass; it is refused and the person told, as before */
                char a18[24];
                fu_id(a18, id);
                CHECK(said(1, m8, "fund-acked-refused") == 1 && fu->other_ack == 1 && pv_agrees(a18, "funding_unwatched"));
                CHECK(slot(1, &t2) != NULL && sent_count(1, ms8, GZ_KIND_LEAVE) == 0 && said(1, m8, "watch-dropped") == 0);
                CHECK(fu->fac[6].used && !memcmp(fu->fac[6].scope, t2.scope, 32) && !gz_fund_scope_dropped(fu, t2.scope));
                gz_fd_acked_arm(c);
                for (uint32_t k = 1; k <= 4; k++) ex_tip(ack_tip + k);
                CHECK(said(1, m8, "fund-acked-refused") >= 2 && said(1, m8, "watch-dropped") == 0 && slot(1, &t2) != NULL);
                CHECK(fu->fac[6].used && !memcmp(fu->fac[6].scope, t2.scope, 32));
            } else {
                char wid[24];
                uint8_t vtx[32], vtx2[32];
                gz_bytes_t v10;
                wview_t *wv;
                gz_bytes_t v;
                int one = 0;
                memset(vtx, 0xa6, 32);
                memset(vtx2, 0xa2, 32);
                CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);
                const gz_fund_factory_t *f10 = rv_factory(c, ftxid);
                CHECK(f10 && f10->state == GZ_FUND_ST_ACKED && f10->has_tree);           /* ours followed */
                /* round 6, ruling 49 (round 5 dropped the older factory only): the lobby dropped whole */
                CHECK(!rv_factory(c, vtx) && !rv_factory(c, vtx2) && fu->drop_count == 1);
                CHECK(said(1, m8, "watch-dropped") == 1 && said(1, m8, "fund-acked-not-followed") == 0);
                CHECK(unwatched_view(1, t.scope) == NULL);                              /* followed: no alert */
                memcpy(wid, GZ_NODE_FD_WD_ID, sizeof GZ_NODE_FD_WD_ID);   /* round 6, ruling 50: one item for every drop */
                CHECK(vf(view_of(1, GZ_VIEW_ATTENTION, wid), GZ_VAT_DROPS, &v10) && v10.len == 4 && gz_get_u32(v10.data) == 1);
                CHECK(vf(view_of(1, GZ_VIEW_ATTENTION, wid), GZ_VAT_HOST_KEY, &v10) && v10.len == 33 && !memcmp(v10.data, hk.pub, 33));
                wv = view_of(1, GZ_VIEW_ATTENTION, wid);
                CHECK(wv && !wv->gone && vf8(wv, GZ_VAT_CODE) == GZ_ATT_WATCH_DROPPED && vf(wv, GZ_VAT_LOBBY, &v));
                CHECK(slot(1, &t2) == NULL && sent_count(1, ms8, GZ_KIND_LEAVE) == 1);   /* left */
                for (size_t b8 = nb8; b8 < N[1].n_batches; b8++)
                    one |= rv_batch_has(1, (long)b8, GZ_REC_WATCH_DROPPED) && rv_batch_has(1, (long)b8, GZ_REC_LOBBY_ENDED) &&
                           rv_batch_has(1, (long)b8, GZ_RECORD_SLOT_CLOSED) && rv_batch_has(1, (long)b8, GZ_FUND_REC_STATUS);
                CHECK(one);                                                              /* one batch */
                CHECK(gz_fund_scope_dropped(fu, t2.scope));
                CHECK(pv_agrees(wid, "watch_dropped"));   /* round 5: GET /status, as the program builds it */
                if (restart == 21) {
                    /* reviews of #141, round 4 (B R4-2, A R4-N2): 17 Abandoned attempts of the dropped lobby, more than
                     * one archive names: none archived, nothing saved; the join stays refused; they are followed
                     * again (fd_exposure_open) until they are Dead, and then the join is taken */
                    uint8_t oid[32], did[32];
                    size_t m21, arch = 0, alive = 0, seen = 0;
                    uint32_t h21 = ack_tip + 1;
                    memset(oid, 0xe7, 32);
                    for (size_t b21 = nb8; b21 < N[1].n_batches; b21++)
                        CHECK(!rv_batch_has(1, (long)b21, GZ_SIGN_REC_EXPOSURE_ARCHIVED));
                    for (int k = 0; k < (int)GZ_SIGN_ARCHIVE_MAX - 1; k++) {
                        memset(did, 0xd0 + k, 32);
                        arch += (size_t)gz_sign_archived(c->sign, did);
                    }
                    CHECK(arch == 0 && !gz_sign_archived(c->sign, qid) && !gz_sign_archived(c->sign, oid));
                    CHECK(gz_sign_lobby_abandoned(c->sign, t2.scope) && slot(1, &t2) == NULL);
                    m21 = N[1].n_log;
                    CHECK(member_join(1, &t2) == 409 && said(1, m21, "closed_seat_followed") >= 1 && slot(1, &t2) == NULL);
                    for (int k = 0; k < 8; k++) ex_tip(h21++);
                    for (int k = 0; k < (int)GZ_SIGN_ARCHIVE_MAX - 1; k++) seen += (size_t)ex_followed(c, (uint8_t)(0xb0 + k));
                    CHECK(seen > 0);                                            /* followed again */
                    for (int k = 0; k < 60 && gz_sign_lobby_abandoned(c->sign, t2.scope); k++) {
                        ex_spent(qin[0], 0, 0x7b, 3);   /* input 0's spenders buried: Dead, as each is followed */
                        ex_spent(qin[1], 0, 0x7c, 3);
                        ex_tip(h21++);
                    }
                    for (int k = 0; k < (int)GZ_SIGN_ARCHIVE_MAX - 1; k++) alive += (size_t)ex_followed(c, (uint8_t)(0xb0 + k));
                    CHECK(!gz_sign_lobby_abandoned(c->sign, t2.scope) && alive == 0 && !ex_followed(c, 0xf7));
                    m21 = N[1].n_log;
                    CHECK(member_join(1, &t2) == 200 && said(1, m21, "closed_seat_followed") == 0);
                    no_errors(3);
                    w_free(3);
                    continue;
                }
                if (restart == 19 || restart == 20) {
                    /* #141, round 3 (safety-rule.md C7 "Watch budget", exit.md 3.4): the drop archived the second lobby's
                     * Abandoned attempts, held (q) or left memory (0xe7), in its own batch, and no other lobby's */
                    uint8_t oid[32], tid[32];
                    size_t m19;
                    long ba = -1;
                    memset(oid, 0xe7, 32);
                    memset(tid, 0xe8, 32);
                    for (size_t b19 = nb8; b19 < N[1].n_batches; b19++)
                        if (rv_batch_has(1, (long)b19, GZ_REC_WATCH_DROPPED) && rv_batch_has(1, (long)b19, GZ_SIGN_REC_EXPOSURE_ARCHIVED))
                            ba = (long)b19;
                    CHECK(ba >= 0);
                    for (size_t k = 0; ba >= 0 && k < N[1].batches[ba].n; k++) {
                        const gz_record_t *ar = &N[1].batches[ba].recs[k];
                        gz_bytes_t ab, av;
                        if (ar->type != GZ_SIGN_REC_EXPOSURE_ARCHIVED) continue;
                        ab.data = ar->bytes.data; ab.len = ar->bytes.len;
                        CHECK(gz_rec_find(ab, 2, &av) == 1 && av.len == 32 && !memcmp(av.data, t2.scope, 32));
                        CHECK(gz_rec_find(ab, 4, &av) == 1 && av.len == 64);
                        if (av.len == 64)
                            CHECK((!memcmp(av.data, qid, 32) && !memcmp(av.data + 32, oid, 32)) ||
                                  (!memcmp(av.data, oid, 32) && !memcmp(av.data + 32, qid, 32)));
                    }
                    CHECK(gz_sign_archived(c->sign, qid) && gz_sign_archived(c->sign, oid) && !gz_sign_lobby_abandoned(c->sign, t2.scope));
                    CHECK(!gz_sign_archived(c->sign, tid) && gz_sign_lobby_abandoned(c->sign, t3.scope));
                    if (restart == 20) {
                        /* a start: the archive is read back from the journal (the old attempt's records, then the drop's
                         * batch); the round's round_completed is replaced as in (1) */
                        long b20 = rv_batch_of(1, GZ_SIGN_REC_ROUND_COMPLETED, id);
                        CHECK(b20 >= 0);
                        for (size_t k = 0; b20 >= 0 && k < N[1].batches[b20].n; k++) {
                            h_batch_t *hb = &N[1].batches[b20];
                            if (hb->recs[k].type != GZ_SIGN_REC_ROUND_COMPLETED) continue;
                            uint8_t *e2 = malloc(64);
                            CHECK(e2 != NULL);
                            if (!e2) break;
                            free((void *)hb->recs[k].bytes.data);
                            memcpy(e2, t.scope, 32); memcpy(e2 + 32, r->check_id, 32);
                            hb->recs[k].type = 0x7e5a0004u;   /* the stand-in's SS_REC_ENDED (lobbyslot.c) */
                            hb->recs[k].bytes.data = e2;
                            hb->recs[k].bytes.len = 64;
                            break;
                        }
                        memset(r, 0, sizeof *r);
                        memset(q, 0, sizeof *q);
                        CHECK(w_restart(1) == GZ_OK);
                        c = N[1].n;
                        CHECK(c->sign_on && gz_sign_archived(c->sign, oid) && !gz_sign_lobby_abandoned(c->sign, t2.scope));
                        CHECK(gz_ls_partials_out(c, t2.scope) == GZ_SIGN_OUT_NONE && slot(1, &t2) == NULL);
                    } else {
                        /* (d) a lobby not dropped: its closed seat's Abandoned attempt still refuses the join */
                        m19 = N[1].n_log;
                        CHECK(member_join(1, &t3) == 409 && said(1, m19, "closed_seat_followed") >= 1 && slot(1, &t3) == NULL);
                    }
                    /* (a), (b) the dropped lobby joined again: taken, and the new seat readies */
                    m19 = N[1].n_log;
                    CHECK(member_join(1, &t2) == 200 && said(1, m19, "closed_seat_followed") == 0);
                    w_run(3000, 100);
                    CHECK(slot(1, &t2) != NULL && member_ready(1, &t2) == 1);
                    if (restart == 19 && slot(1, &t2) != NULL) {
                        /* (c) an attempt made after the drop is a new exposure: Abandoned, it is followed, and once its
                         * seat is closed it refuses a further join until it is Dead */
                        uint8_t nid[32], nin[1][36];
                        uint32_t h19 = ack_tip + 1;
                        size_t xn = c->sign->n_exposures;
                        memset(nid, 0xe9, 32);
                        memset(nin[0], 0x6f, 36); nin[0][32] = nin[0][33] = nin[0][34] = nin[0][35] = 0;
                        ex_forge(c, xn, GZ_SIGN_ROUND_ABANDONED, 0xe9, 0xf9, (const uint8_t (*)[36])nin, 1);
                        c->sign->exposed[xn].has_scope = 1; memcpy(c->sign->exposed[xn].scope, t2.scope, 32);
                        c->sign->n_exposures = xn + 1;
                        CHECK(!gz_sign_archived(c->sign, nid) && gz_sign_lobby_abandoned(c->sign, t2.scope));
                        for (int k = 0; k < 8; k++) ex_tip(h19++);
                        CHECK(ex_followed(c, 0xf9));
                        CHECK(scope_cmd(1, GZ_CMD_LOBBY_LEAVE, &t2, 0) == 200);
                        w_run(2000, 100);
                        m19 = N[1].n_log;
                        CHECK(slot(1, &t2) == NULL && member_join(1, &t2) == 409 && said(1, m19, "closed_seat_followed") >= 1);
                        ex_spent(nin[0], 0, 0x7a, 3);   /* input 0's spender buried: Dead */
                        CHECK(!gz_sign_lobby_abandoned(c->sign, t2.scope) && !ex_followed(c, 0xf9));
                        m19 = N[1].n_log;
                        CHECK(member_join(1, &t2) == 200 && said(1, m19, "closed_seat_followed") == 0);
                    }
                    no_errors(3);
                    w_free(3);
                    continue;
                }
                if (restart == 17) {
                    /* round 5, ruling 46: a start, and another: the notice is raised again each time, with the lobby's
                     * local id and its host key, from the journal (the funding engine's "dropped" and the lobby's
                     * watch_dropped record); nothing withdraws it. The round's round_completed is replaced as in (1). */
                    uint8_t lob17[GZ_LOCAL_ID_MAX + 1];
                    size_t lob17n = v.len < sizeof lob17 ? v.len : 0;
                    long b17 = rv_batch_of(1, GZ_SIGN_REC_ROUND_COMPLETED, id);
                    memcpy(lob17, v.data, lob17n);
                    CHECK(b17 >= 0 && lob17n > 0);
                    for (size_t k = 0; b17 >= 0 && k < N[1].batches[b17].n; k++) {
                        h_batch_t *hb = &N[1].batches[b17];
                        if (hb->recs[k].type != GZ_SIGN_REC_ROUND_COMPLETED) continue;
                        uint8_t *e2 = malloc(64);
                        CHECK(e2 != NULL);
                        if (!e2) break;
                        free((void *)hb->recs[k].bytes.data);
                        memcpy(e2, t.scope, 32); memcpy(e2 + 32, r->check_id, 32);
                        hb->recs[k].type = 0x7e5a0004u;   /* the stand-in's SS_REC_ENDED (lobbyslot.c) */
                        hb->recs[k].bytes.data = e2;
                        hb->recs[k].bytes.len = 64;
                        break;
                    }
                    memset(r, 0, sizeof *r);
                    for (int st17 = 0; st17 < 2; st17++) {
                        wview_t *w17;
                        gz_bytes_t v17;
                        CHECK(w_restart(1) == GZ_OK);
                        c = N[1].n;
                        w17 = view_of(1, GZ_VIEW_ATTENTION, wid);
                        CHECK(w17 && !w17->gone && vf8(w17, GZ_VAT_CODE) == GZ_ATT_WATCH_DROPPED);
                        CHECK(vf(w17, GZ_VAT_LOBBY, &v17) && v17.len == lob17n && !memcmp(v17.data, lob17, lob17n));
                        CHECK(vf(w17, GZ_VAT_HOST_KEY, &v17) && v17.len == 33 && !memcmp(v17.data, hk.pub, 33));
                        CHECK(pv_agrees(wid, "watch_dropped"));
                        CHECK(c->fund_on && gz_fund_scope_dropped(c->fund, t2.scope) && slot(1, &t2) == NULL);
                        CHECK(rv_factory(c, ftxid) != NULL && rv_factory(c, ftxid)->state == GZ_FUND_ST_ACKED);   /* from the journal */
                    }
                    no_errors(3);
                    w_free(3);
                    continue;
                }
                {   /* an acked round of the dropped lobby, Abandoned with no factory, archived by the drop (forged before
                     * it): no alert (the person was told
                     * watch_dropped); and the pass, the table full again with a settled lobby's factories and our
                     * factory lost: room made, and the round given the place, at one tip (round 5, ruling 47) */
                    size_t m10 = N[1].n_log;
                    uint32_t h10 = ack_tip + 1;
                    CHECK(q->state == GZ_SIGN_ROUND_ABANDONED && gz_sign_archived(c->sign, qid));
                    memset((void *)rv_factory(c, ftxid), 0, sizeof fu->fac[0]);       /* ours lost */
                    for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++)
                        if (!fu->fac[k].used) {
                            fu->fac[k].used = 1; fu->fac[k].state = GZ_FUND_ST_ABANDONED; fu->fac[k].seq = 30;
                            memset(fu->fac[k].scope, 0x97, 32); memset(fu->fac[k].funding.txid, 0xb7, 32);
                        }
                    CHECK(!gz_fund_member_room(fu));
                    gz_fd_acked_arm(c);
                    ex_tip(h10++);
                    /* round 5, ruling 47 (before: room made at one tip, the round given at the next): in one step */
                    CHECK(said(1, m10, "fund-acked-abandoned") == 0 && said(1, m10, "watch-dropped") == 1);
                    CHECK(rv_factory(c, ftxid) != NULL && rv_factory(c, ftxid)->state == GZ_FUND_ST_ACKED);   /* given */
                    ex_tip(h10++);
                    CHECK(rv_factory(c, ftxid) != NULL && said(1, m10, "watch-dropped") == 1);   /* nothing more dropped */
                    for (int k = 0; k < 4; k++) ex_tip(h10++);
                    CHECK(said(1, m10, "fund-acked-abandoned") == 0 && c->fd_acked_scan == 0);
                    {   /* round 6, rulings 49 and 50: forty more lobbies dropped, one at each pass, more than the drops cache
                         * holds (32): each drop made and the round given; the notice one item, its count every lobby dropped;
                         * the second lobby, whose acked round the signing engine still holds, kept in the cache (no alert
                         * for it); a later proposal still finds a place; and a new important item is shown in GET /status */
                        wview_t *w6;
                        gz_bytes_t v6;
                        gz_sign_round_t *q6 = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 6];
                        char a6[24];
                        for (int k = 0; k < 40; k++) {
                            for (int z = 0; z < 4 && c->fd_acked_scan; z++) ex_tip(h10++);   /* the last pass over: an arm starts a new one */
                            size_t nw = fu->n_watches;   /* ours taken out by hand below, its watches still counted */
                            if (rv_factory(c, ftxid)) memset((void *)rv_factory(c, ftxid), 0, sizeof fu->fac[0]);   /* ours lost again */
                            r->ack_tip = h10;   /* given again with a deadline ahead of this loop's tips (a test shortcut) */
                            for (size_t j = 0; j < GZ_FUND_MAX_FACTORIES; j++)
                                if (!fu->fac[j].used) {
                                    memset(&fu->fac[j], 0, sizeof fu->fac[j]);
                                    fu->fac[j].used = 1; fu->fac[j].state = GZ_FUND_ST_ABANDONED; fu->fac[j].seq = (uint64_t)(200 + k);
                                    memset(fu->fac[j].scope, 0x10 + k, 32); fu->fac[j].scope[0] = 0x6e;
                                    memset(fu->fac[j].funding.txid, 0x10 + k, 32); fu->fac[j].funding.txid[0] = 0x6f;
                                }
                            size_t nb0 = N[1].n_batches, x0 = c->sign->n_exposures;
                            if (k == 0) {   /* #141, round 3: a drop with no seat open archives too, in the drop's batch */
                                uint8_t in0k[1][36];
                                memset(in0k[0], 0x5d, 36); in0k[0][32] = in0k[0][33] = in0k[0][34] = in0k[0][35] = 0;
                                ex_forge(c, x0, GZ_SIGN_ROUND_ABANDONED, 0xd0, 0xd1, (const uint8_t (*)[36])in0k, 1);
                                c->sign->exposed[x0].has_scope = 1;
                                memset(c->sign->exposed[x0].scope, 0x10, 32); c->sign->exposed[x0].scope[0] = 0x6e;
                                c->sign->n_exposures = x0 + 1;
                            }
                            gz_fd_acked_arm(c);
                            ex_tip(h10++);
                            CHECK(rv_factory(c, ftxid) != NULL);                               /* a lobby dropped, ours given */
                            if (k == 0) {
                                uint8_t dk0[32];
                                int one0 = 0;
                                memset(dk0, 0xd0, 32);
                                for (size_t b0 = nb0; b0 < N[1].n_batches; b0++)
                                    one0 |= rv_batch_has(1, (long)b0, GZ_FUND_REC_STATUS) && rv_batch_has(1, (long)b0, GZ_SIGN_REC_EXPOSURE_ARCHIVED);
                                CHECK(one0 && gz_sign_archived(c->sign, dk0));   /* with the funding engine's "dropped" */
                            }
                            fu->n_watches = nw;          /* given again: its watches counted once */
                        }
                        CHECK(said(1, m10, "watch-dropped") == 41 && fu->drop_count == 42 && fu->n_drops == GZ_FUND_MAX_DROPS);
                        CHECK(gz_fund_scope_dropped(fu, t2.scope) && said(1, m10, "fund-acked-abandoned") == 0);
                        w6 = view_of(1, GZ_VIEW_ATTENTION, wid);
                        CHECK(w6 && !w6->gone && vf(w6, GZ_VAT_DROPS, &v6) && v6.len == 4 && gz_get_u32(v6.data) == 42);
                        CHECK(!vf(w6, GZ_VAT_LOBBY, &v6));                                   /* the newest dropped: no lobby id kept */
                        CHECK(pv_agrees(wid, "watch_dropped") && pv_att(wid) && strstr(pv_att(wid)->params_json, "\"count\":42"));
                        for (size_t j = 0; j < GZ_FUND_MAX_FACTORIES; j++)
                            if (fu->fac[j].used && fu->fac[j].scope[0] == 0x99) {
                                fu->fac[j].state = GZ_FUND_ST_ABANDONED;
                                memset(fu->fac[j].scope, 0x6d, 32);
                                break;
                            }
                        {
                            size_t fr = 0;
                            for (size_t j = 0; j < GZ_FUND_MAX_FACTORIES; j++) fr += !fu->fac[j].used;
                            CHECK(gz_fund_member_places_if(fu, t.scope, gz_fd_scope_busy, c) == fr + 1);   /* the free ones and the settled lobby's */
                        }
                        memset(q6, 0, sizeof *q6);
                        q6->state = GZ_SIGN_ROUND_ABANDONED; q6->ack_tip = ack_tip;
                        memset(q6->id, 0xc6, 32); memset(q6->def.outer_digest, 0x6c, 32); memset(q6->def.funding_txid, 0xd6, 32);
                        fu_id(a6, q6->id);
                        gz_fd_acked_arm(c);
                        ex_tip(h10++);
                        ex_tip(h10++);
                        CHECK(pv_agrees(a6, "funding_unwatched") && pv_agrees(wid, "watch_dropped"));
                        memset(q6, 0, sizeof *q6);
                    }
                    memset(q, 0, sizeof *q);
                }
            }
            memcpy(fu->fac, keep8, sizeof keep8);
            memset(r, 0, sizeof *r);
            memset(q2, 0, sizeof *q2);
            if (restart == 14) {
                memset(&c->sign->exposed[xq], 0, sizeof c->sign->exposed[0]);
                memset(&c->sign->exposures[xq], 0, sizeof c->sign->exposures[0]);
                c->sign->n_exposures = xq;
            }
            no_errors(3);
            w_free(3);
            continue;
        }
        /* the attempt completed after all: every tier done (a valid result), then round_complete */
        r->state = GZ_SIGN_ROUND_ACTIVE; r->tier_state[0] = GZ_SIGN_TIER_DONE;
        size_t mark = N[1].n_log;
        rv_host_msg(&hk, &l, GZ_SIGN_MSG_COMPLETE, t.scope, id, NULL);
        CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->tail_len > 0 && r->ack_tip == ack_tip);
        CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);              /* the lobby agrees: Funding */
        const gz_fund_factory_t *f = rv_factory(c, ftxid);
        CHECK(f && f->state == GZ_FUND_ST_ACKED && f->whole_tree && f->ack_tip == ack_tip);
        /* the ack (round_completed) and the lobby's Funding in one batch; the funding engine's
         * funding_status in its own, the next */
        long b = rv_batch_of(1, GZ_SIGN_REC_ROUND_COMPLETED, id);
        CHECK(b >= 0 && rv_batch_has(1, b, GZ_REC_LOBBY_STATE) && rv_batch_has(1, b + 1, GZ_FUND_REC_STATUS));
        if (restart == 2 && f) {
            /* the node stopped between those two batches: the round Complete and its lobby Funding, but no
             * acked factory in the funding engine (its funding_status lost) */
            memset((void *)f, 0, sizeof *f);
            CHECK(!rv_factory(c, ftxid));
            gz_fd_acked_arm(c);                                       /* as at a start */
            ex_tip(ack_tip + 1);                                      /* given again, from the round */
            f = rv_factory(c, ftxid);
            CHECK(f && f->state == GZ_FUND_ST_ACKED && f->ack_tip == ack_tip && f->whole_tree);   /* its deadline from the ack */
            ex_tip(ack_tip + 2);
            CHECK(c->fd_acked_scan == 0);                             /* none left */
        }
        if (restart == 3) {
            /* review A of #137, H1: the host then gives the acked attempt up (another member withheld its
             * ack): its signed round_abort, the round stays Complete, and the lobby hears Retry for the
             * check its Funding came from, which takes it out of Funding (the check was spent by the
             * first Retry); the factory is still followed (its exits are section 7's) */
            rv_host_msg(&hk, &l, GZ_SIGN_MSG_ABORT, t.scope, id, why);
            CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && r->host_gave_up);
            CHECK(member_round(1, &t) != GZ_LOBBY_FUNDING && s->lobby.m.lobby_state != GZ_LOBBY_FUNDING);
            CHECK(rv_factory(c, ftxid) != NULL);
        }
        if (restart == 5 && f) {
            /* re-review B of #137, Blocker 1: the host cancels the lobby after the revived ack (the slot gone),
             * and the node stops before the funding engine's batch (the factory lost, as (2)): after the start
             * the pass gives the factory again, its depth the member's B (the lobby's terms are gone), its
             * deadline from the ack, and the round's exposure entry is let go only then. Before, the pass found
             * no depth and the Complete round's exposure entry was let go, so nothing watched the funding. */
            size_t m5 = N[1].n_log;
            CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &t, 0) == 200);
            w_run(1000, 100);
            CHECK(slot(1, &t) == NULL && r->state == GZ_SIGN_ROUND_COMPLETE && rv_factory(c, ftxid));
            if (rv_factory(c, ftxid)) memset((void *)rv_factory(c, ftxid), 0, sizeof *f);
            CHECK(!rv_factory(c, ftxid));
            gz_fd_acked_arm(c);                                       /* as at a start */
            ex_tip(ack_tip + 1);
            f = rv_factory(c, ftxid);
            /* re-reviews of #137, round 3, High 1: its depth is the member's own leaf depth saved with the ack
             * (round_completed), never the burial count B, which C11's leave-by would misread */
            CHECK(f && f->state == GZ_FUND_ST_ACKED && f->ack_tip == ack_tip && f->whole_tree && f->own_depth == prm.depth[me - 1]);
            CHECK(r->has_ack_depth && r->ack_depth == prm.depth[me - 1]);
            CHECK(said(1, m5, "fund-acked-no-depth") == 0);
            ex_tip(ack_tip + 2);
            CHECK(!rv_exposed(c, ftxid) && rv_factory(c, ftxid));      /* the acked factory follows it */
            {   /* a deep tree and a shallow one (the host shapes the tree): a saved depth below B and above it is
                 * given as it is; with none saved, nothing is guessed: no factory, a line, the person's
                 * attention, and the round's exposure entry stays followed */
                static const uint8_t DEP[2] = {1, 6};
                uint32_t h5 = ack_tip + 3;
                for (int k = 0; k < 3; k++) {
                    size_t m5b = N[1].n_log;
                    if (rv_factory(c, ftxid)) memset((void *)rv_factory(c, ftxid), 0, sizeof *f);
                    r->has_ack_depth = (uint8_t)(k < 2);
                    r->ack_depth = k < 2 ? DEP[k] : 0;
                    att_clear(1, t.scope);
                    gz_fd_acked_arm(c);
                    ex_tip(h5++);
                    f = rv_factory(c, ftxid);
                    if (k < 2) CHECK(f && f->state == GZ_FUND_ST_ACKED && f->ack_tip == ack_tip && f->own_depth == DEP[k]);
                    else {
                        CHECK(!f && said(1, m5b, "fund-acked-no-depth") == 1);
                        CHECK(unwatched_view(1, t.scope) != NULL && !unwatched_view(1, t.scope)->gone);
                        ex_tip(h5++);
                        ex_tip(h5++);
                        CHECK(rv_exposed(c, ftxid));                   /* still followed for a spend of its inputs */
                    }
                    ex_tip(h5++);
                    CHECK(c->fd_acked_scan == 0);
                }
                r->has_ack_depth = 1;                                  /* its depth as saved: followed again */
                r->ack_depth = prm.depth[me - 1];
                gz_fd_acked_arm(c);
                ex_tip(h5++);
                f = rv_factory(c, ftxid);
                CHECK(f && f->own_depth == prm.depth[me - 1]);
                ex_tip(h5++);
                CHECK(!rv_exposed(c, ftxid));
                ex_tip(h5++);   /* followed again: its alert withdrawn at a tip (round 4, ruling 4) */
                CHECK(unwatched_view(1, t.scope) != NULL && unwatched_view(1, t.scope)->gone);
            }
        }
        if (restart == 7 && f) {
            /* re-review B of #137, M1, and review A, L6: a Complete round of the seat's earlier keys (#115),
             * passed over, keeps its exposure entry followed (a buried spend of its inputs is still seen);
             * one whose funding the funding engine refuses (its funding transaction is not the one named)
             * raises the person's attention; and an arm while the pass runs keeps the rounds it took */
            gz_sign_round_t *o = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 3], *u = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
            uint8_t ein[1][36];
            size_t n0 = c->sign->n_exposures, m7 = N[1].n_log;
            uint32_t h7 = ack_tip + 1, d7;
            char aid[24];
            uint8_t uid[32];
            memset(uid, 0xe6, 32);
            fu_id(aid, uid);                                                               /* round u's item */
            memset(ein[0], 0x6d, 36); ein[0][32] = ein[0][33] = ein[0][34] = ein[0][35] = 0;
            memset(o, 0, sizeof *o); memset(u, 0, sizeof *u);
            o->state = u->state = GZ_SIGN_ROUND_COMPLETE;
            memset(o->id, 0xe8, 32); memset(u->id, 0xe6, 32);
            memcpy(o->def.outer_digest, t.scope, 32); memcpy(u->def.outer_digest, t.scope, 32);
            o->def.n_participants = u->def.n_participants = 4; o->me = u->me = me;
            memset(o->def.participants[me].contribution_key, 0x55, 33);                  /* a pair of earlier keys */
            memcpy(o->def.participants[me].contribution_key, l.local.key, 1);
            memcpy(u->def.participants[me].contribution_key, l.local.key, 33);
            memcpy(o->proposal, prop, plen); o->proposal_len = (uint32_t)plen;
            memcpy(u->proposal, prop, plen); u->proposal_len = (uint32_t)plen;
            memset(o->def.funding_txid, 0xf5, 32); memset(u->def.funding_txid, 0xf6, 32);
            u->def.funding_amount = amount; memcpy(u->def.funding_script, script, 34);
            u->def.n_items = 1; u->have_final[0] = 1;
            u->def.items[0].n_signers = 2; u->def.items[0].signers[0] = 0; u->def.items[0].signers[1] = me;
            ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xe8, 0xf5, (const uint8_t (*)[36])ein, 1);
            c->sign->n_exposures = n0 + 1;
            att_clear(1, t.scope);
            gz_fd_acked_arm(c);
            ex_tip(h7++);
            CHECK(said(1, m7, "fund-acked-other-seat") == 1 && ex_followed(c, 0xf5));   /* passed over, still watched */
            CHECK(unwatched_view(1, t.scope) != NULL);   /* and the person told (re-reviews of #137, round 3, M1) */
            att_clear(1, t.scope);
            d7 = c->fd_acked_done;
            gz_fd_acked_arm(c);                                                            /* while the pass runs */
            CHECK(d7 != 0 && c->fd_acked_done == d7 && c->fd_acked_scan == 1);
            ex_tip(h7++);
            CHECK(said(1, m7, "fund-acked-refused") == 1 && said(1, m7, "fund-acked-other-seat") == 1);
            CHECK(view_of(1, GZ_VIEW_ATTENTION, aid) != NULL);                          /* the person is told */
            for (int k = 0; k < 4; k++) ex_tip(h7++);                                     /* the pass, then one more */
            CHECK(c->fd_acked_scan == 0 && said(1, m7, "fund-acked-other-seat") == 2 && said(1, m7, "fund-acked-refused") == 2);
            CHECK(ex_followed(c, 0xf5) && rv_factory(c, ftxid) && rv_factory(c, ftxid)->state == GZ_FUND_ST_ACKED);
            memset(o, 0, sizeof *o); memset(u, 0, sizeof *u);
            memset(&c->sign->exposed[n0], 0, sizeof c->sign->exposed[0]);
            memset(&c->sign->exposures[n0], 0, sizeof c->sign->exposures[0]);
            c->sign->n_exposures = n0;
            ex_tip(h7++);                                                                  /* let go */
            CHECK(!ex_followed(c, 0xf5));
            {   /* with the lobby held, a round with no depth of its own (its place outside the round) is still
                 * passed over (fail closed), never given with the member's B: B is only for a lobby gone */
                gz_sign_round_t *q = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 4];
                size_t m7b = N[1].n_log;
                memset(q, 0, sizeof *q);
                q->state = GZ_SIGN_ROUND_COMPLETE;
                memset(q->id, 0xe9, 32);
                memcpy(q->def.outer_digest, t.scope, 32);
                q->def.n_participants = 4; q->me = 9;
                memcpy(q->proposal, prop, plen); q->proposal_len = (uint32_t)plen;
                memcpy(q->def.funding_txid, ftxid, 32); q->def.funding_vout = 1;   /* not followed: no factory of its outpoint */
                q->def.funding_amount = amount; memcpy(q->def.funding_script, script, 34);
                att_clear(1, t.scope);
                gz_fd_acked_arm(c);
                ex_tip(h7++);
                CHECK(said(1, m7b, "fund-acked-no-depth") == 1 && said(1, m7b, "fund-acked-not-followed") == 0);
                CHECK(unwatched_view(1, t.scope) != NULL);   /* the person told, not a line alone (round 3, M1, L6) */
                memset(q, 0, sizeof *q);
                ex_tip(h7++);
            }
            {   /* round 3, M2: a round acked and then Abandoned with no factory followed, held, and one acked that
                 * left memory (its exposure entry alone, nothing to give again from): each told, once a pass */
                gz_sign_round_t *q = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 4];
                size_t m7c = N[1].n_log, n0c = c->sign->n_exposures;
                uint8_t ein2[1][36];
                memset(ein2[0], 0x6e, 36); ein2[0][32] = ein2[0][33] = ein2[0][34] = ein2[0][35] = 0;
                memset(q, 0, sizeof *q);
                q->state = GZ_SIGN_ROUND_ABANDONED; q->ack_tip = ack_tip;
                memset(q->id, 0xea, 32); memcpy(q->def.outer_digest, t.scope, 32);
                memset(q->def.funding_txid, 0xfa, 32);
                ex_forge(c, n0c, GZ_SIGN_ROUND_COMPLETE, 0xeb, 0xfb, (const uint8_t (*)[36])ein2, 1);
                c->sign->exposed[n0c].ack_tip = ack_tip;
                c->sign->exposed[n0c].has_scope = 1; memcpy(c->sign->exposed[n0c].scope, t.scope, 32);
                c->sign->n_exposures = n0c + 1;
                att_clear(1, t.scope);
                gz_fd_acked_arm(c);
                ex_tip(h7++);
                CHECK(said(1, m7c, "fund-acked-abandoned") == 1 && unwatched_view(1, t.scope) != NULL);
                att_clear(1, t.scope);
                for (int k = 0; k < 4 && !said(1, m7c, "fund-acked-evicted"); k++) ex_tip(h7++);
                CHECK(said(1, m7c, "fund-acked-evicted") == 1 && unwatched_view(1, t.scope) != NULL);
                for (int k = 0; k < 6 && c->fd_acked_scan; k++) ex_tip(h7++);
                CHECK(c->fd_acked_scan == 0 && said(1, m7c, "fund-acked-evicted") == 1 && said(1, m7c, "fund-acked-abandoned") == 1);
                memset(q, 0, sizeof *q);
                memset(&c->sign->exposed[n0c], 0, sizeof c->sign->exposed[0]);
                memset(&c->sign->exposures[n0c], 0, sizeof c->sign->exposures[0]);
                c->sign->n_exposures = n0c;
                ex_tip(h7++);
            }
            {   /* RULE-NODE:AGAIN_EVICTED_TOO: the pass after an arm that came while a pass ran walks the exposure
                 * entries from the first again, not only the held rounds. An entry the running pass went past while
                 * it needed nothing (its round held, followed) and that needs the person's attention before that pass
                 * ends (its round left memory, acked, with no factory of its outpoint followed: as for a round acked
                 * while the pass ran whose Funding missed its slot, which arms, and then evicted) is told by the
                 * next pass, not left until the next start */
                gz_sign_round_t *q = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 4];
                size_t m7d = N[1].n_log, n0d = c->sign->n_exposures;
                uint8_t ein3[1][36], ein4[1][36], rid3[32];
                char aid3[24];
                memset(ein3[0], 0x6f, 36); ein3[0][32] = ein3[0][33] = ein3[0][34] = ein3[0][35] = 0;
                memset(ein4[0], 0x70, 36); ein4[0][32] = ein4[0][33] = ein4[0][34] = ein4[0][35] = 0;
                memset(rid3, 0xec, 32);
                fu_id(aid3, rid3);                                                         /* round 0xec's item */
                memset(q, 0, sizeof *q);
                q->state = GZ_SIGN_ROUND_COMPLETE; q->ack_tip = ack_tip;
                memset(q->id, 0xec, 32); memcpy(q->def.outer_digest, t.scope, 32);
                memset(q->def.funding_txid, 0xfc, 32);
                q->def.n_participants = 4; q->me = me;
                memcpy(q->def.participants[me].contribution_key, l.local.key, 33);
                ex_factory(c, 0xfc, 1);                                                    /* held and followed */
                ex_forge(c, n0d, GZ_SIGN_ROUND_FREE, 0xec, 0xfc, (const uint8_t (*)[36])ein3, 1);
                ex_forge(c, n0d + 1, GZ_SIGN_ROUND_COMPLETE, 0xed, 0xfd, (const uint8_t (*)[36])ein4, 1);   /* acked, left memory */
                c->sign->exposed[n0d + 1].ack_tip = ack_tip;
                c->sign->exposed[n0d + 1].has_scope = 1; memcpy(c->sign->exposed[n0d + 1].scope, t.scope, 32);
                c->sign->n_exposures = n0d + 2;
                att_clear(1, t.scope);
                gz_fd_acked_arm(c);
                for (int k = 0; k < 4 && !said(1, m7d, "fund-acked-evicted"); k++) ex_tip(h7++);
                CHECK(said(1, m7d, "fund-acked-evicted") == 1 && c->fd_acked_scan == 1);   /* the second entry told; the pass runs */
                CHECK(view_of(1, GZ_VIEW_ATTENTION, aid3) == NULL);                        /* round 0xec needed nothing */
                memset(q, 0, sizeof *q);                                                   /* round 0xec leaves memory, acked */
                c->sign->exposed[n0d].state = GZ_SIGN_ROUND_COMPLETE;
                c->sign->exposed[n0d].ack_tip = ack_tip;
                c->sign->exposed[n0d].has_scope = 1; memcpy(c->sign->exposed[n0d].scope, t.scope, 32);
                ex_factory(c, 0xfc, 0);                                                    /* no factory of its outpoint followed */
                gz_fd_acked_arm(c);                                                        /* while the pass runs */
                CHECK(c->fd_acked_again == 1 && c->fd_acked_scan == 1);
                for (int k = 0; k < 8 && c->fd_acked_scan; k++) ex_tip(h7++);
                CHECK(c->fd_acked_scan == 0 && view_of(1, GZ_VIEW_ATTENTION, aid3) != NULL);   /* the person is told */
                CHECK(said(1, m7d, "fund-acked-evicted") == 3);                            /* both entries, by the next pass */
                memset(&c->sign->exposed[n0d], 0, 2 * sizeof c->sign->exposed[0]);
                memset(&c->sign->exposures[n0d], 0, 2 * sizeof c->sign->exposures[0]);
                c->sign->n_exposures = n0d;
                ex_tip(h7++);
            }
            f = rv_factory(c, ftxid);
        }
        if (restart == 4 && f) {
            /* the pass's limits (reviews of #137): each round once a pass; one of the seat's earlier keys,
             * one the funding engine cannot take, passed over with a line, and the next one given; one
             * followed past the table (pending) not given again; one not followed after all (no room)
             * not given again; and no exposure followed at a tip a factory was given at */
            gz_fund_t *fu = c->fund;
            gz_sign_round_t *o = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 3], *u = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 2];
            static gz_fund_factory_t keep_fac[GZ_FUND_MAX_FACTORIES];
            size_t m4 = N[1].n_log, pend = 0;
            uint32_t h4 = ack_tip + 1;
            memcpy(keep_fac, fu->fac, sizeof keep_fac);
            memset(o, 0, sizeof *o); memset(u, 0, sizeof *u);
            o->state = u->state = GZ_SIGN_ROUND_COMPLETE;
            memset(o->id, 0xe8, 32); memset(u->id, 0xe6, 32);
            memcpy(o->def.outer_digest, t.scope, 32); memcpy(u->def.outer_digest, t.scope, 32);
            o->def.n_participants = u->def.n_participants = 4; o->me = u->me = me;
            memset(o->def.participants[me].contribution_key, 0x55, 33);                  /* a pair of earlier keys */
            memcpy(o->def.participants[me].contribution_key, l.local.key, 1);
            memcpy(u->def.participants[me].contribution_key, l.local.key, 33);
            memcpy(o->proposal, prop, plen); o->proposal_len = (uint32_t)plen;            /* usable but for its seat */
            memset(o->def.funding_txid, 0xf5, 32); memset(u->def.funding_txid, 0xf6, 32);
            for (size_t k = 0; k < GZ_FUND_MAX_FACTORIES; k++) {                          /* the table full */
                memset(&fu->fac[k], 0, sizeof fu->fac[k]);
                fu->fac[k].used = 1; fu->fac[k].state = GZ_FUND_ST_ACKED;
                memset(fu->fac[k].scope, 0x99, 32); memset(fu->fac[k].funding.txid, (int)(0xa0 + k), 32);
                fu->fac[k].deadline = 900000;
            }
            /* re-reviews of #137, round 3 (two attempts of one lobby): one of them is an earlier attempt of this
             * lobby, Abandoned, whose funding can still be buried late: it is never given up for room */
            fu->fac[0].state = GZ_FUND_ST_ABANDONED; memcpy(fu->fac[0].scope, t.scope, 32); fu->fac[0].seq = 0;
            att_clear(1, t.scope);
            gz_fd_acked_arm(c);
            ex_tip(h4++);
            CHECK(said(1, m4, "fund-acked-other-seat") == 1);
            CHECK(unwatched_view(1, t.scope) != NULL);                                     /* told (round 3, M1) */
            att_clear(1, t.scope);
            ex_tip(h4++);
            CHECK(said(1, m4, "fund-acked-no-round") == 1);
            CHECK(unwatched_view(1, t.scope) != NULL);                                     /* told (round 3, M1) */
            att_clear(1, t.scope);
            ex_tip(h4++);
            for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) pend += fu->pending[k].used && !memcmp(fu->pending[k].funding.txid, ftxid, 32);
            CHECK(pend == 1);                                                              /* ours, past the table */
            /* round 3, High 2: past the table is followed to its deadline only, never Live: not followed, and the
             * person is told; the earlier attempt Abandoned keeps its place and its watches */
            CHECK(said(1, m4, "fund-acked-not-followed") == 1 && unwatched_view(1, t.scope) != NULL);
            CHECK(fu->fac[0].used && fu->fac[0].state == GZ_FUND_ST_ABANDONED && fu->fac[0].funding.txid[0] == 0xa0);
            ex_tip(h4++);
            CHECK(c->fd_acked_scan == 0);
            gz_fd_acked_arm(c);                                                            /* a new pass: given again, not added twice */
            for (int k = 0; k < 4; k++) ex_tip(h4++);
            pend = 0;
            for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) pend += fu->pending[k].used && !memcmp(fu->pending[k].funding.txid, ftxid, 32);
            CHECK(pend == 1 && c->fd_acked_scan == 0 && said(1, m4, "fund-acked-other-seat") == 2);
            CHECK(said(1, m4, "fund-acked-not-followed") == 2);
            for (size_t k = 0; k < GZ_FUND_MAX_ENDED; k++) {                               /* past the table full too */
                memset(&fu->pending[k], 0, sizeof fu->pending[k]);
                fu->pending[k].used = 1; memset(fu->pending[k].scope, 0x98, 32);
                memset(fu->pending[k].funding.txid, (int)(0x30 + k), 32); fu->pending[k].deadline = 900000;
            }
            uint64_t d0 = fu->dropped;
            gz_fd_acked_arm(c);
            for (int k = 0; k < 5; k++) ex_tip(h4++);
            CHECK(said(1, m4, "fund-acked-not-followed") == 3 && fu->dropped == d0 + 1 && c->fd_acked_scan == 0);
            {   /* not followed after all: the person is told (re-review B of #137, M1), our round's item */
                char aid4[24];
                fu_id(aid4, id);
                CHECK(view_of(1, GZ_VIEW_ATTENTION, aid4) != NULL);
            }
            /* back to ours alone, the factory lost, and an exposure open: the tip the factory is given at
             * follows no exposure; the next does */
            memset(o, 0, sizeof *o); memset(u, 0, sizeof *u);
            memset(fu->pending, 0, sizeof fu->pending);
            memcpy(fu->fac, keep_fac, sizeof keep_fac);
            memset((void *)rv_factory(c, ftxid), 0, sizeof *f);
            {
                gz_sign_round_t *gx = &c->sign->rounds[GZ_SIGN_MAX_ROUNDS - 4];
                uint8_t ein[1][36];
                size_t n0 = c->sign->n_exposures;
                memset(ein[0], 0x6c, 36); ein[0][32] = ein[0][33] = ein[0][34] = ein[0][35] = 0;
                memset(gx, 0, sizeof *gx);
                gx->state = GZ_SIGN_ROUND_UNFINISHED; gx->ever_partial = 1;
                memset(gx->id, 0xe7, 32); memset(gx->def.outer_digest, 0x46, 32);
                memset(gx->def.funding_txid, 0xf7, 32);
                gx->n_fin = 1; memcpy(gx->fin[0], ein[0], 36);
                ex_forge(c, n0, GZ_SIGN_ROUND_FREE, 0xe7, 0xf7, (const uint8_t (*)[36])ein, 1);
                c->sign->n_exposures = n0 + 1;
                gz_fd_acked_arm(c);
                ex_tip(h4++);
                CHECK(rv_factory(c, ftxid) && !ex_followed(c, 0xf7));
                ex_tip(h4++);
                CHECK(ex_followed(c, 0xf7));
                memset(gx, 0, sizeof *gx);
                memset(&c->sign->exposed[n0], 0, sizeof c->sign->exposed[0]);
                memset(&c->sign->exposures[n0], 0, sizeof c->sign->exposures[0]);
                c->sign->n_exposures = n0;
                ex_tip(h4++);                                                              /* let go */
            }
            f = rv_factory(c, ftxid);
            CHECK(f && f->state == GZ_FUND_ST_ACKED && f->ack_tip == ack_tip);
        }
        if (restart == 0) {
            /* review A of #137, M1: a member's Funding that does not reach its slot now (its lobby gone, or
             * queued for a busy slot) arms the pass */
            gz_sign_outcome_t oc;
            gz_action_list_t al;
            uint8_t other[32];
            size_t nq = c->n_sq;
            memset(&oc, 0, sizeof oc); memset(other, 0x5d, 32);
            oc.kind = GZ_SIGN_OUTCOME_FUNDING; oc.scope = other; oc.check_id = r->check_id; oc.round_id = id; oc.released = 1;
            gz_action_list_init(&al, N[1].slots, GZ_NODE_LIST_ACTIONS, N[1].bytes, GZ_NODE_LIST_BYTES);
            c->fd_acked_scan = 0;
            CHECK(c->sign->cfg.outcome(c->sign->cfg.hook_ctx, &oc, &al) == GZ_OK && c->fd_acked_scan == 1);
            c->fd_acked_scan = 0;
            c->sg_defer = 1;
            oc.scope = t.scope;
            CHECK(c->sign->cfg.outcome(c->sign->cfg.hook_ctx, &oc, &al) == GZ_OK && c->fd_acked_scan == 1 && c->n_sq == nq + 1);
            c->sg_defer = 0;
            c->n_sq = nq;
            ex_tip(ack_tip + 1);                                                           /* ours is followed: none to give */
            CHECK(c->fd_acked_scan == 0);
        }
        if (restart == 1 && b >= 0) {
            h_batch_t *hb = &N[1].batches[b];
            for (size_t k = 0; k < hb->n; k++)
                if (hb->recs[k].type == GZ_SIGN_REC_ROUND_COMPLETED) {
                    /* in its place, the end of this world's signing stand-in's round for the check (the
                     * lobby's hand-off went to it), as the real engine's round is over: else its start
                     * would end it with a Retry */
                    uint8_t *e2 = malloc(64);
                    free((void *)hb->recs[k].bytes.data);
                    CHECK(e2 != NULL);
                    if (!e2) break;
                    memcpy(e2, t.scope, 32); memcpy(e2 + 32, r->check_id, 32);
                    hb->recs[k].type = 0x7e5a0004u;   /* the stand-in's SS_REC_ENDED (lobbyslot.c) */
                    hb->recs[k].bytes.data = e2;
                    hb->recs[k].bytes.len = 64;
                    break;
                }
            memset(r, 0, sizeof *r);
            CHECK(w_restart(1) == GZ_OK);
            c = N[1].n;
            CHECK(c->fd_acked_scan == 1);                             /* each start: the acked rounds are checked */
            CHECK(member_round(1, &t) == GZ_LOBBY_FUNDING);          /* Funding, from the journal */
            f = rv_factory(c, ftxid);
            CHECK(f && f->state == GZ_FUND_ST_ACKED);                /* followed, from the journal */
            r = NULL;
        }
        /* the funding is buried: Live */
        size_t ended0 = 0, ended1 = 0;
        for (size_t bb = 0; bb < N[1].n_batches; bb++)
            for (size_t k = 0; k < N[1].batches[bb].n; k++) ended0 += N[1].batches[bb].recs[k].type == GZ_SIGN_REC_ROUND_ENDED;
        {
            gz_event_t ev;
            memset(&ev, 0, sizeof ev);
            ev.kind = GZ_EVENT_CHAIN;
            ev.u.chain.kind = GZ_CHAIN_TX_CONFIRMED;
            memcpy(ev.u.chain.txid, ftxid, 32);
            ev.u.chain.confirmations = gz_exit_signet().B;
            ev.u.chain.height = ack_tip + 25;   /* past every tip the variants gave */
            CHECK(w_event(1, &ev) == GZ_OK);
        }
        ex_tip(ack_tip + 24 + gz_exit_signet().B);
        w_run(2000, 100);
        CHECK(said(1, mark, "fund-report") >= 1);
        if (restart != 5) CHECK(member_round(1, &t) == GZ_LOBBY_ACTIVE);   /* the lobby agrees: Live (in (5) it is gone) */
        CHECK(!rv_factory(N[1].n, ftxid) || rv_factory(N[1].n, ftxid)->state == GZ_FUND_ST_LIVE);
        for (size_t bb = 0; bb < N[1].n_batches; bb++)
            for (size_t k = 0; k < N[1].batches[bb].n; k++) ended1 += N[1].batches[bb].recs[k].type == GZ_SIGN_REC_ROUND_ENDED;
        if (r) CHECK(r->state == GZ_SIGN_ROUND_LIVE && ended1 == ended0 + 1);   /* the journal agrees: Live */
        if (restart == 5) CHECK(unwatched_view(1, t.scope) != NULL && unwatched_view(1, t.scope)->gone);   /* round 3, L2: withdrawn */
        if (r) memset(r, 0, sizeof *r);
        if (restart == 5) {
            memset(&N[1].n->sign->exposed[xn0], 0, sizeof N[1].n->sign->exposed[0]);
            memset(&N[1].n->sign->exposures[xn0], 0, sizeof N[1].n->sign->exposures[0]);
            N[1].n->sign->n_exposures = xn0;
        }
        no_errors(3);
        w_free(3);
    }
}

/* ---- the activity ledger (local-api.md 19): each act's entry, with its fields ---- */

static int same_bytes(gz_bytes_t a, const uint8_t *b, size_t n) { return a.len == n && (!n || !memcmp(a.data, b, n)); }

static void test_ledger_acts(void)
{
    terms_t t, u, v;
    went_t e;
    gz_bytes_t f;
    gz_lobby_conditions_t tight;
    char id[GZ_LOCAL_ID_MAX + 1];
    int all1;
    memset(&tight, 0, sizeof tight);
    tight.limits.min_channel_sat = 200000;   /* T1's channel is 100,000 */
    w_world(5, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 2900);              /* stays open: two members */
    make_terms(&u, 3, 3, 2901);              /* starts by its rule: three members */
    make_terms(&v, 4, 3, 2902);
    /* The host opens: lobby_opened, by you, the terms byte for byte as opened. */
    CHECK(host_open(&t, 0) == 200);
    CHECK(lg_count(0, GZ_ACT_LOBBY_OPENED, &e) == 1 && e.who == GZ_WHO_YOU && !e.rule && !strcmp(e.lobby, lid(0, &t)) &&
          same_bytes(e.outer, t.outer, t.on) && same_bytes(e.current, t.current, t.cn) && e.at == NOW);
    /* A member joins: joined, by you, its saved copy the terms it joined; then the app readies under that consent. */
    CHECK(member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(2000, 100);
    CHECK(member_ready(1, &t) == 1);
    CHECK(lg_count(1, GZ_ACT_JOINED, &e) == 1 && e.who == GZ_WHO_YOU && !strcmp(e.lobby, lid(1, &t)) &&
          same_bytes(e.outer, t.outer, t.on) && same_bytes(e.current, t.current, t.cn) && lg_fact(&e, GZ_ACTX_FIT, &f) &&
          f.len == 18 && f.data[0] == GZ_VFIT_FITS);
    CHECK(lg_count(1, GZ_ACT_READIED, &e) == 1 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_JOINING_WAS_CONSENT &&
          lg_fact(&e, GZ_ACTX_SIGNING, &f) && f.len == 1 && f.data[0] == GZ_MEMBER_SIGNING_AUTO);
    /* A crash and a start: the entries are read back, none is written again, and the numbers go on. */
    all1 = lg_count(1, 0, NULL);
    CHECK(w_restart(1) == GZ_OK);
    w_run(2000, 100);
    CHECK(lg_count(1, GZ_ACT_JOINED, NULL) == 1 && N[1].n->act.next == (uint64_t)lg_count(1, 0, NULL) + 1 &&
          lg_count(1, 0, NULL) >= all1);
    /* Tightened conditions: member 1's lobby no longer fits. Refused by the app under the person's conditions,
     * with both numbers, the terms and the conditions as saved. */
    CHECK(set_cond(1, NULL, &tight, 0, NULL, 0) == 200 && slot(1, &t) == NULL);
    CHECK(lg_count(1, GZ_ACT_REFUSED, &e) == 1 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_MY_CONDITIONS &&
          lg_fact(&e, GZ_ACTX_FIT, &f) && f.len == 18 && f.data[0] == GZ_VFIT_DOES_NOT_FIT && f.data[1] == GZ_TT_CHANNEL &&
          gz_get_u64(f.data + 2) == 200000 && gz_get_u64(f.data + 10) == 100000 && same_bytes(e.outer, t.outer, t.on) &&
          e.cond.len == COND_HEAD && gz_get_u64(e.cond.data + 3) == 200000 && lg_fact(&e, GZ_ACTX_COND_VERSION, &f) &&
          f.len == 4 && gz_get_u32(f.data) == 1);
    CHECK(lg_count(1, GZ_ACT_LEFT, NULL) == 0);
    /* The same act again is an act again (review qr186 H1): conditions loosened, the same lobby joined again
     * (a new seat), the same conditions tightened again: a second join and a second refusal, identical to the
     * first in every byte but the number. A restart writes neither again. */
    {
        gz_lobby_conditions_t none;
        uint8_t ch = GZ_TT_CHANNEL;
        memset(&none, 0, sizeof none);
        CHECK(set_cond(1, "LedgerLoosen000001", &none, 1, &ch, 1) == 200);
        CHECK(member_join(1, &t) == 200);
        w_run(2000, 100);
        CHECK(member_ready(1, &t) == 1 && lg_count(1, GZ_ACT_JOINED, NULL) == 2 && lg_count(1, GZ_ACT_READIED, NULL) == 2);
        CHECK(set_cond(1, NULL, &tight, 2, NULL, 0) == 200 && slot(1, &t) == NULL);
        CHECK(lg_count(1, GZ_ACT_REFUSED, &e) == 2 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_MY_CONDITIONS &&
              lg_fact(&e, GZ_ACTX_FIT, &f) && f.len == 18 && gz_get_u64(f.data + 2) == 200000 &&
              lg_fact(&e, GZ_ACTX_COND_VERSION, &f) && gz_get_u32(f.data) == 3);
        all1 = lg_count(1, 0, NULL);
        CHECK(w_restart(1) == GZ_OK);
        w_run(2000, 100);
        CHECK(lg_count(1, GZ_ACT_REFUSED, NULL) == 2 && lg_count(1, GZ_ACT_JOINED, NULL) == 2 &&
              lg_count(1, 0, NULL) == all1 && N[1].n->act.next == (uint64_t)all1 + 1);
    }
    /* Member 2 leaves: left, by you. */
    snprintf(id, sizeof id, "%s", lid(2, &t));
    CHECK(scope_cmd(2, GZ_CMD_LOBBY_LEAVE, &t, 0) == 200);
    CHECK(lg_count(2, GZ_ACT_LEFT, &e) == 1 && e.who == GZ_WHO_YOU && !e.rule && id[0] && !strcmp(e.lobby, id));
    /* Pause and resume: by you, one entry each; the same pause asked again writes nothing. */
    CHECK(w_pause(3, 1, "LedgerPause0000001") == 200 && w_pause(3, 1, "LedgerPause0000002") == 200 &&
          w_pause(3, 0, "LedgerResume000001") == 200);
    CHECK(lg_count(3, GZ_ACT_PAUSED, &e) == 1 && e.who == GZ_WHO_YOU && !e.lobby[0] && lg_count(3, GZ_ACT_RESUMED, NULL) == 1);
    /* A lobby full by its rule: the host's ready check, run by the app under the start rule. */
    CHECK(host_open(&u, 0) == 200 && member_join(3, &u) == 200 && member_join(4, &u) == 200 &&
          member_join(5, &u) == 200);
    w_run(3000, 100);
    w_run(32000, 500);   /* the ready window, then the start */
    CHECK(h_records_of(&N[0], GZ_REC_START_SENT) >= 1);
    CHECK(lg_count(0, GZ_ACT_READY_CHECK_RUN, &e) == 1 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_START_RULE &&
          !strcmp(e.lobby, lid(0, &u)));
    /* The host cancels a lobby: by you on the host, by the host on its member. */
    CHECK(host_open(&v, 0) == 200 && member_join(2, &v) == 200);
    w_run(2000, 100);
    snprintf(id, sizeof id, "%s", lid(0, &v));
    CHECK(slot(2, &v) && slot(2, &v)->lobby.m.joined);
    CHECK(scope_cmd(0, GZ_CMD_LOBBY_CANCEL, &v, 0) == 200);
    w_run(2000, 100);
    CHECK(lg_count(0, GZ_ACT_LOBBY_CANCELLED, &e) == 1 && e.who == GZ_WHO_YOU && id[0] && !strcmp(e.lobby, id));
    CHECK(lg_count(2, GZ_ACT_LOBBY_CANCELLED, &e) == 1 && e.who == GZ_WHO_THE_HOST && !e.rule);
    /* Every act of every node had its entry in its own batch (the oracle, over all of the above). */
    for (int n = 0; n <= 5; n++) ledger_oracle(n);
    no_errors(5);
    w_free(5);
}

/* A refusal by the person's tighter conditions applied later, not in the command (second review of #186, M1):
 * the member is offline when the conditions tighten, so the lobby is left at the next start, from the saved
 * record. Still refused by the app under the person's conditions, with the terms, the fit (both numbers) and
 * the conditions as saved; nothing signed; never "left". */
static void ledger_deferred_refusal(int signed_before)
{
    terms_t t;
    went_t e;
    gz_bytes_t f;
    gz_lobby_conditions_t tight;
    char id[GZ_LOCAL_ID_MAX + 1];
    memset(&e, 0, sizeof e);
    memset(&tight, 0, sizeof tight);
    tight.limits.min_channel_sat = 200000;   /* T1's channel is 100,000 */
    w_world(2, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_FUNDING);
    make_terms(&t, 4, 3, 2951);
    CHECK(host_open(&t, 0) == 200 && member_join(1, &t) == 200 && member_join(2, &t) == 200);
    w_run(2000, 100);
    CHECK(member_ready(2, &t) == 1);
    snprintf(id, sizeof id, "%s", lid(2, &t));
    link_down(2);
    CHECK(set_cond(2, NULL, &tight, 0, NULL, 0) == 200 && slot(2, &t) && !slot(2, &t)->lobby.m.ended);
    CHECK(lg_count(2, GZ_ACT_REFUSED, NULL) == 0);           /* not applied yet: no act, no entry */
    if (signed_before) {
        /* An earlier run of this program sent a partial signature in this lobby (an attempt that came back to
         * Open): its `signed` entry, as that run saved it. Read back at the start, it makes the refusal's
         * nothing_signed false. */
        uint8_t rec[128], v[8], kind = GZ_ACT_SIGNED, who = GZ_WHO_THE_APP, rule = GZ_RULE_JOINING_WAS_CONSENT;
        size_t at = 0;
        const h_batch_t *last = &N[2].batches[N[2].n_batches - 1];
        gz_put_u64(v, N[2].n->act.next);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_NUMBER, v, 8);
        gz_put_u64(v, NOW);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_AT, v, 8);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_KIND, &kind, 1);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_WHO, &who, 1);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_RULE, &rule, 1);
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_LOBBY, (const uint8_t *)id, strlen(id));
        (void)gz_rec_put(rec, sizeof rec, &at, GZ_ACTF_KEY, v, 8);
        h_add_batch(&N[2], last->id.incarnation, last->id.sequence + 1, GZ_RECORD_ACTIVITY, rec, at);
    }
    CHECK(w_restart(2) == GZ_OK);
    w_run(3000, 100);
    CHECK(slot(2, &t) == NULL);
    CHECK(lg_count(2, GZ_ACT_REFUSED, &e) == 1 && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_MY_CONDITIONS &&
          id[0] && !strcmp(e.lobby, id) && same_bytes(e.outer, t.outer, t.on) && same_bytes(e.current, t.current, t.cn));
    CHECK(lg_fact(&e, GZ_ACTX_FIT, &f) && f.len == 18 && f.data[0] == GZ_VFIT_DOES_NOT_FIT && f.data[1] == GZ_TT_CHANNEL &&
          gz_get_u64(f.data + 2) == 200000 && gz_get_u64(f.data + 10) == 100000);
    CHECK(e.cond.len == COND_HEAD && gz_get_u64(e.cond.data + 3) == 200000 && lg_fact(&e, GZ_ACTX_COND_VERSION, &f) &&
          f.len == 4 && gz_get_u32(f.data) == 1);
    /* computed, never assumed: nothing signed, or something signed in an earlier attempt of this lobby */
    CHECK(lg_fact(&e, GZ_ACTX_SIGNED_ANY, &f) && f.len == 1 && f.data[0] == (signed_before ? 1 : 0));
    CHECK(lg_count(2, GZ_ACT_LEFT, NULL) == 0);
    for (int n = 0; n <= 2; n++) ledger_oracle(n);
    no_errors(2);
    w_free(2);
}

static void test_ledger_deferred_refusal(void)
{
    ledger_deferred_refusal(0);
    ledger_deferred_refusal(1);
}

/* The funding engine's acts, read by the ledger from the very save they are in: a funding broadcast by AUTO or
 * by the person's confirm, the spend-back with its amount, fee and the funding it gives up, a factory gone live;
 * a status saved again writes nothing; an entry that cannot be written fails the bracket and leaves the save as it
 * was (an act is never done without its entry). */
static void ledger_one(gz_node_t *c, const uint8_t *rec, size_t len, gz_action_list_t *l, gz_status_t *st)
{
    gz_record_t r = {GZ_FUND_REC_STATUS, {rec, len}};
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    gz_action_list_reset(l);
    *st = gz_action_list_add(l, &a);
    if (*st == GZ_OK) *st = gz_act_bracket(c, 0, l);
}

static size_t status_rec(uint8_t *b, size_t cap, const uint8_t scope[32], const uint8_t txid[32], uint8_t state,
                         const uint8_t *sb, size_t sbn)
{
    size_t at = 0;
    uint8_t h[4], fee[8], lvl = 1;
    gz_put_u32(h, 812);
    gz_put_u64(fee, 222);
    (void)gz_rec_put(b, cap, &at, 2, scope, 32);
    (void)gz_rec_put(b, cap, &at, 4, txid, 32);
    (void)gz_rec_put(b, cap, &at, 6, &state, 1);
    (void)gz_rec_put(b, cap, &at, 8, h, 4);
    if (sb) {
        (void)gz_rec_put(b, cap, &at, 32, sb, sbn);
        (void)gz_rec_put(b, cap, &at, 34, fee, 8);
        (void)gz_rec_put(b, cap, &at, 36, &lvl, 1);
    }
    return at;
}

static void test_ledger_funding(void)
{
    static gz_action_t slots[8];
    static uint8_t bytes[64 * 1024];
    gz_action_list_t l;
    gz_status_t st;
    went_t e;
    gz_bytes_t f;
    uint8_t scope[32], fund[32], fund2[32], rec[512];
    /* A spend-back: version, segwit marker, one input, one output of 4,321 sat, no witness items, lock time. */
    uint8_t sb[4 + 2 + 1 + 36 + 1 + 4 + 1 + 8 + 1 + 34 + 1 + 4];
    size_t at = 0, n;
    memset(sb, 0, sizeof sb);
    sb[0] = 2;
    at = 4;
    sb[at++] = 0;
    sb[at++] = 1;
    sb[at++] = 1;                      /* one input */
    memset(sb + at, 0xab, 36);
    at += 36;
    sb[at++] = 0;                      /* empty script */
    at += 4;                           /* sequence */
    sb[at++] = 1;                      /* one output */
    sb[at++] = 0xe1;                   /* 4,321 = 0x10e1, little-endian */
    sb[at++] = 0x10;
    at += 6;
    sb[at++] = 34;
    sb[at] = 0x51;
    at += 34;
    sb[at++] = 0;                      /* the input's witness: no items */
    at += 4;
    memset(scope, 0x5c, 32);
    memset(fund, 0xf1, 32);
    memset(fund2, 0xf2, 32);
    w_reset();
    w_node_engine(0, 0, GZ_MEMBER_SIGNING_AUTO, GZ_TEST_SIGN_UNFINISHED);
    CHECK(w_start(0) == GZ_OK);
    gz_node_t *c = N[0].n;
    gz_action_list_init(&l, slots, 8, bytes, sizeof bytes);
    uint64_t before = c->act.next;
    /* AUTO's broadcast: funded, by the app, under automatic host funding, with its txid. */
    n = status_rec(rec, sizeof rec, scope, fund, GZ_FUND_ST_BROADCAST, NULL, 0);
    ledger_one(c, rec, n, &l, &st);
    CHECK(st == GZ_OK && l.count == 1 && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
          e.kind == GZ_ACT_FUNDED && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_HOST_FUNDING_AUTO &&
          lg_fact(&e, GZ_ACTX_TXID, &f) && f.len == 32 && !memcmp(f.data, fund, 32) && lg_fact(&e, GZ_ACTX_HEIGHT, &f) &&
          gz_get_u32(f.data) == 812 && e.num == (before ? before : 1));
    /* The same status saved again: no second entry. */
    ledger_one(c, rec, n, &l, &st);
    CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 1);
    /* The person's confirm (CONFIRM mode): by you, no rule. */
    n = status_rec(rec, sizeof rec, scope, fund2, GZ_FUND_ST_BROADCAST, NULL, 0);
    c->act.cmd = GZ_CMD_FUNDING_CONFIRM;
    ledger_one(c, rec, n, &l, &st);
    c->act.cmd = 0;
    CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
          e.kind == GZ_ACT_FUNDED && e.who == GZ_WHO_YOU && !e.rule);
    /* The deadline's spend-back: what it pays back, its fee, its level and the funding it gives up. */
    n = status_rec(rec, sizeof rec, scope, fund, GZ_FUND_ST_ABANDONED, sb, at);
    ledger_one(c, rec, n, &l, &st);
    CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
          e.kind == GZ_ACT_FUNDING_SPENT_BACK && e.who == GZ_WHO_THE_APP && e.rule == GZ_RULE_FUNDING_DEADLINE &&
          lg_fact(&e, GZ_ACTX_AMOUNT, &f) && gz_get_u64(f.data) == 4321 && lg_fact(&e, GZ_ACTX_FEE, &f) &&
          gz_get_u64(f.data) == 222 && lg_fact(&e, GZ_ACTX_REPLACES, &f) && f.len == 32 && !memcmp(f.data, fund, 32) &&
          lg_fact(&e, GZ_ACTX_LEVEL, &f) && f.data[0] == 1);
    /* A replacement at another fee is a spend of its own: a second entry. */
    sb[4 + 2 + 1 + 36 + 1 + 4 + 1] = 0xe0;
    n = status_rec(rec, sizeof rec, scope, fund, GZ_FUND_ST_ABANDONED, sb, at);
    ledger_one(c, rec, n, &l, &st);
    CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
          lg_fact(&e, GZ_ACTX_AMOUNT, &f) && gz_get_u64(f.data) == 4320);
    /* Live: by the chain, under the confirmations required. */
    n = status_rec(rec, sizeof rec, scope, fund2, GZ_FUND_ST_LIVE, NULL, 0);
    ledger_one(c, rec, n, &l, &st);
    CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
          e.kind == GZ_ACT_FACTORY_LIVE && e.who == GZ_WHO_THE_CHAIN && e.rule == GZ_RULE_CONFIRMATIONS);
    /* The bound of the keys kept (internal.h ACT_KEYS; second review of #186, L3): the newest act's status saved
     * again still writes nothing; a status saved again after ACT_KEYS newer such entries writes a second entry
     * for its act: one too many, never one missing. */
    {
        uint8_t tx[32];
        int extra = 0;
        memset(tx, 0x77, 32);
        for (uint32_t k = 0; k < ACT_KEYS; k++) {
            gz_put_u32(tx, k);
            n = status_rec(rec, sizeof rec, scope, tx, GZ_FUND_ST_BROADCAST, NULL, 0);
            ledger_one(c, rec, n, &l, &st);
            extra += st != GZ_OK || l.slots[0].u.save.n_records != 2;
        }
        CHECK(extra == 0);
        ledger_one(c, rec, n, &l, &st);                     /* the newest, again: nothing */
        CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 1);
        n = status_rec(rec, sizeof rec, scope, fund, GZ_FUND_ST_BROADCAST, NULL, 0);
        ledger_one(c, rec, n, &l, &st);                     /* the first, past the bound: a second entry */
        CHECK(st == GZ_OK && l.slots[0].u.save.n_records == 2 && went_read(&l.slots[0].u.save.records[1], &e) &&
              e.kind == GZ_ACT_FUNDED && lg_fact(&e, GZ_ACTX_TXID, &f) && !memcmp(f.data, fund, 32));
    }
    /* An entry of a later build (second review of #186, L2): a kind and a who this build does not know are read
     * back all the same, numbered and counted; the start goes on. */
    {
        uint8_t r8[128], v[8], kind = 200, who = 9;
        size_t at2 = 0;
        uint64_t num = c->act.next + 4;
        gz_put_u64(v, num);
        (void)gz_rec_put(r8, sizeof r8, &at2, GZ_ACTF_NUMBER, v, 8);
        (void)gz_rec_put(r8, sizeof r8, &at2, GZ_ACTF_AT, v, 8);
        (void)gz_rec_put(r8, sizeof r8, &at2, GZ_ACTF_KIND, &kind, 1);
        (void)gz_rec_put(r8, sizeof r8, &at2, GZ_ACTF_WHO, &who, 1);
        (void)gz_rec_put(r8, sizeof r8, &at2, GZ_ACTF_KEY, v, 8);
        gz_record_t r = {GZ_RECORD_ACTIVITY, {r8, at2}};
        CHECK(gz_act_load(c, &r) == GZ_OK && c->act.next == num + 1);
        r.bytes.len = at2 - 10;                               /* no key: damaged, refused */
        CHECK(gz_act_load(c, &r) == GZ_ERR_CORRUPT);
    }
    /* No room for the entry in the list: the bracket fails, and the save holds its act alone, as it was. */
    {
        static uint8_t small[160];
        gz_action_list_t s;
        n = status_rec(rec, sizeof rec, scope, fund2, GZ_FUND_ST_DEAD, NULL, 0);
        gz_action_list_init(&s, slots, 8, small, sizeof small);
        ledger_one(c, rec, n, &s, &st);
        CHECK(st == GZ_ERR_BUG && s.count == 1 && s.slots[0].u.save.n_records == 1 &&
              s.slots[0].u.save.records[0].type == GZ_FUND_REC_STATUS);
    }
    w_free(0);
}

/* ---- a second spender report never drops a breach's penalty watches (chanpart.c on_spent; spec/channel.md
 * 10.3b; reviews rev421c M-1 and rev421d finding 1) -------------------------------------------------------
 * A member's channel comes back from its journal with revoked host commitments in its penalty file (S3
 * records). The test speaks for the chain: reports on the channel output and on the revoked commitments'
 * outputs, and tips. Asserted from the node's actions: the broadcasts at each tip, the watches set and freed,
 * the lines, and the chan_spend records (field 11). */
#define BK_S3 0x0005000cu
#define BK_SPEND 0x00050016u
#define BK_RUNGS GZ_CH_LADDER_RUNGS

/* The txid bk_rung gives the penalty: target, rung k, on output vout of prev. */
static void bk_pen_txid(const uint8_t prev[32], uint32_t vout, uint8_t target, uint32_t k, uint8_t txid[32])
{
    memcpy(txid, prev, 32);
    txid[29] = (uint8_t)(0x10u + vout);
    txid[30] = (uint8_t)(0x20u + target);
    txid[31] = (uint8_t)(0x30u + k);
}

/* One rung of a ladder as the penalty file's shape check reads it (tests/channel/test_rev2nd200.c), with a
 * txid of its own. */
static void bk_rung(gz_ch_penalty_signed_t *q, uint8_t target, uint8_t htlc, const uint8_t prev[32], uint32_t vout,
                    uint32_t k, uint16_t len)
{
    uint32_t seq = k == 0 ? 0xFFFFFFFFu : 39u * k;
    memset(q, 0, sizeof *q);
    q->target = target;
    q->htlc = htlc;
    q->len = len;
    memcpy(q->prev_txid, prev, 32);
    q->prev_vout = vout;
    q->in_value = 100000;
    q->vsize = 150;
    q->fee = 1500u << k;
    q->out_value = q->in_value - q->fee;
    bk_pen_txid(prev, vout, target, k, q->txid);
    q->raw[0] = 3;
    q->raw[5] = 1;
    q->raw[6] = 1;
    memcpy(q->raw + 7, prev, 32);
    q->raw[39] = (uint8_t)vout;
    q->raw[44] = (uint8_t)seq;
    q->raw[45] = (uint8_t)(seq >> 8);
    q->raw[46] = (uint8_t)(seq >> 16);
    q->raw[47] = (uint8_t)(seq >> 24);
    q->raw[48] = (uint8_t)k;
}

/* The revoked host commitment number n of the test: its txid, and the HTLC transaction of its first payment
 * (payment h's has htx[2] = h). */
static void bk_commit(uint64_t n, uint8_t commit[32], uint8_t htx[32])
{
    memset(commit, 0xb0, 32);
    commit[0] = (uint8_t)n;
    if (htx) {
        memcpy(htx, commit, 32);
        htx[1] = 0x77;
        htx[2] = 0;
    }
}

/* An S3 record of channel `id`: host commitment n revoked, its to_local ladder and, for each of `payments`
 * payments h, a payment output (vout 2 + h) with its first-stage rung and its second-stage ladder. */
static void bk_s3(h_t *h, uint64_t seq, const uint8_t id[32], uint64_t n, uint32_t payments)
{
    static gz_ch_penalty_signed_t p[GZ_CH_MAX_PENALTY];
    static gz_che_persist_t s;
    static uint8_t b[CHP_REC_MAX], enc[GZ_SPARSE_MAX(sizeof(gz_che_persist_t))];
    uint8_t u[8], zero[32], commit[32], htx[32];
    size_t at = 0, len = 0;
    uint32_t cnt = 0, k;
    memset(zero, 0, sizeof zero);
    memset(&s, 0, sizeof s);
    s.role = GZ_CH_SIDE_MEMBER;
    s.own_n = GZ_CHE_NONE;
    s.other_n = GZ_CHE_NONE;
    s.other_revoked = n;
    CHECK(gz_sparse_encode(GZ_LAYOUT_CHE, (const uint8_t *)&s, sizeof s, enc, sizeof enc, &len) == GZ_OK);
    bk_commit(n, commit, htx);
    for (k = 0; k < BK_RUNGS; k++) bk_rung(&p[cnt++], 0, 0, commit, 0, k, 297);
    for (uint32_t hh = 0; hh < payments; hh++) {
        htx[2] = (uint8_t)hh;
        bk_rung(&p[cnt++], 1, (uint8_t)hh, commit, 2 + hh, 0, 166);
        for (k = 0; k < BK_RUNGS; k++) bk_rung(&p[cnt++], 2, (uint8_t)hh, htx, 0, k, 166);
    }
    CHECK(gz_rec_put(b, sizeof b, &at, 2, id, 32) == GZ_OK);
    gz_put_u32(u, GZ_CHE_REC_S3);
    CHECK(gz_rec_put(b, sizeof b, &at, 4, u, 4) == GZ_OK);
    gz_put_u64(u, n);
    CHECK(gz_rec_put(b, sizeof b, &at, 8, u, 8) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 10, (const uint8_t *)p, cnt * sizeof p[0]) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 12, u, 8) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 16, enc, len) == GZ_OK);
    CHECK(gz_rec_put(b, sizeof b, &at, 22, zero, 32) == GZ_OK);
    h_add_batch(h, 1, seq, BK_S3, b, at);
}

/* A member with one channel and `revoked` revoked host commitments, started. With `payments` each carries that
 * many payments; with 0, number 1 and number CHP_BREACHES carry one and the others none. */
static void bk_node(h_t *h, uint32_t revoked, uint32_t payments, uint8_t id[32])
{
    uint8_t A[32];
    memset(A, 0x41, 32);
    ix_node(h, 0, 16);
    ix_open(h, 1, 0x31, 6, A, NULL, id);
    for (uint32_t n = 0; n < revoked; n++) bk_s3(h, 2 + n, id, n, payments ? payments : (n == 1 || n == CHP_BREACHES));
    CHECK(ix_start(h) == GZ_OK);
}

static gz_status_t bk_again(h_t *h)
{
    h_new_node(h);
    h->n->api.have_cond = 1;
    memset(&h->n->api.cond, 0, sizeof h->n->api.cond);
    h->n->api.cond.max_channel_feerate = 5000;
    return h_start(h);
}

static size_t bk_spent(h_t *h, const uint8_t op[32], uint32_t vout, const uint8_t spender[32], uint32_t conf)
{
    gz_event_t ev;
    size_t m = h_mark(h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_SPENT;
    memcpy(ev.u.chain.outpoint.txid, op, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = conf;
    ev.u.chain.height = conf ? 1000 : 0;
    CHECK(h_event(h, &ev) == GZ_OK);
    return m;
}

/* The transactions broadcast at a new tip. */
static size_t bk_tip(h_t *h, uint32_t height)
{
    gz_event_t ev;
    size_t m = h_mark(h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_NEW_TIP;
    ev.u.chain.height = height;
    CHECK(h_event(h, &ev) == GZ_OK);
    return h_count(h, m, GZ_ACTION_BROADCAST);
}

/* How often the outpoint was watched (kind WATCH_OUTPOINT) or unwatched (UNWATCH) since `from`. */
static size_t bk_acts(const h_t *h, size_t from, gz_action_kind_t kind, const uint8_t txid[32], uint32_t vout)
{
    size_t n = 0;
    for (size_t i = from; i < h->n_log; i++) {
        const gz_action_t *a = &h->log[i].a;
        if (a->kind != kind) continue;
        if (kind == GZ_ACTION_UNWATCH && !a->u.unwatch.is_tx && a->u.unwatch.what.vout == vout &&
            memcmp(a->u.unwatch.what.txid, txid, 32) == 0)
            n++;
        if (kind == GZ_ACTION_WATCH_OUTPOINT && a->u.watch_outpoint.outpoint.vout == vout &&
            memcmp(a->u.watch_outpoint.outpoint.txid, txid, 32) == 0)
            n++;
    }
    return n;
}

/* Whether the outpoint's last watch since `from` was asked for as `first` (action.h): 1, 0, or -1 with none. */
static int bk_first(const h_t *h, size_t from, const uint8_t txid[32], uint32_t vout)
{
    int first = -1;
    for (size_t i = from; i < h->n_log; i++) {
        const gz_action_t *a = &h->log[i].a;
        if (a->kind == GZ_ACTION_WATCH_OUTPOINT && a->u.watch_outpoint.outpoint.vout == vout &&
            memcmp(a->u.watch_outpoint.outpoint.txid, txid, 32) == 0)
            first = a->u.watch_outpoint.first;
    }
    return first;
}

/* The latest chan_spend's field 11 (the breaches answered): its length, -1 with no chan_spend; its bytes in v. */
static int bk_recorded(const h_t *h, uint8_t v[4 * 32])
{
    int len = -1;
    for (size_t i = 0; i < h->n_batches; i++)
        for (size_t k = 0; k < h->batches[i].n; k++) {
            gz_bytes_t f = {NULL, 0};
            if (h->batches[i].recs[k].type != BK_SPEND) continue;
            len = 0;
            if (gz_rec_find(h->batches[i].recs[k].bytes, 11, &f) == 1 && f.len <= 4 * 32) {
                len = (int)f.len;
                memcpy(v, f.data, f.len);
            }
        }
    return len;
}

/* node_read.h: the watch duties the node names now. The channel's factory is the only one here: its `why`, 0
 * when the node names none. The program's list of factories asks exactly this (factories.h). */
static unsigned bk_duty(const h_t *h)
{
    gz_node_duty_t d[GZ_NODE_DUTIES_MAX];
    int unknown = 0;
    uint32_t n = gz_node_duties(h->n, d, GZ_NODE_DUTIES_MAX, &unknown);
    CHECK(!unknown && n <= 1);
    if (!n) return 0;
    CHECK(memcmp(d[0].scope, h->n->chp->ch[0].scope, 32) == 0);
    return d[0].why;
}

/* The channel's two current commitments, which the crafted journal does not bring (its snapshot is empty, so
 * the start binds no engine): the slot marked bound and the engine's numbers and states set by the test, as
 * test_chan_commit0_hook and test_chan_index do (the engine's own signing is test_channel_engine's). The state
 * is one the channel's terms build a commitment from, both sides. `host` and `own` take their txids. */
static void bk_live(h_t *h, const uint8_t id[32], uint8_t host[32], uint8_t own[32])
{
    chp_chan_t *k = &h->n->chp->ch[0];
    static gz_ch_commit_t cm;
    static gz_ch_state_t st;
    uint8_t pk[33];
    memset(&st, 0, sizeof st);
    memcpy(st.funding_txid, id, 32);
    st.funding_amount = 1000500;
    st.payout_reserve = 500;
    st.W = st.W_host = 144;
    CHECK(fc_point(1, 99, pk) && fc_bp(2, 99, &st.host) && fc_bp(2, 99, &st.member));
    memcpy(st.member_K, pk, 33);
    memcpy(st.pcp_host, pk, 33);
    memcpy(st.pcp_member, pk, 33);
    st.claim_delay = GZ_CH_CLAIM_DELAY_DEFAULT;
    st.member_balance = 400000;
    st.commit_feerate = 1000;
    st.penalty_rate = GZ_CH_PROTECT_RATE;
    CHECK(gz_ch_build_commitment(TCTX, &st, GZ_CH_SIDE_HOST, &cm) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(TCTX, &st, GZ_CH_SIDE_MEMBER, &cm) == GZ_CH_OK);
    memset(host, 0xc4, 32);
    memset(own, 0xc5, 32);
    k->active = 1;
    k->e.p.waiting_revoke = 0;
    k->e.p.other_n = 2;            /* after the two revoked ones of bk_node */
    k->e.p.other_state = st;
    memcpy(k->e.p.other_txid, host, 32);
    k->e.p.own_n = 2;
    k->e.p.own_state = st;
    memcpy(k->e.p.own_txid, own, 32);
}

/* ... and whether it says the duty has ended for the factory (gz_xd_duty, for every channel of it). */
static int bk_ended(const h_t *h)
{
    gz_node_duty_t d[GZ_NODE_DUTIES_MAX];
    int unknown = 0;
    uint32_t n = gz_node_duties(h->n, d, GZ_NODE_DUTIES_MAX, &unknown);
    CHECK(!unknown && n <= 1);
    if (n) CHECK(d[0].ended == (d[0].why == 0));   /* an entry is a duty or an end, never both, never neither */
    return n && d[0].ended;
}

static void test_breach_kept(void)
{
    static h_t h;
    uint8_t id[32], R0[32], R1[32], H1[32], X[32], L[32], S[32], own[32], t[32], rec[4 * 32];
    const chp_chan_t *k;
    size_t m;
    bk_commit(0, R0, NULL);
    bk_commit(1, R1, H1);
    memset(X, 0x7b, 32);   /* a made-up spender */
    memset(L, 0x4c, 32);   /* another one: the third */
    memset(S, 0xcd, 32);   /* a stranger spending a revoked output */

    /* 1. the reviewers' case: the breach three deep, then ONE unconfirmed report of another spender */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    CHECK(k->used && k->role == GZ_CH_SIDE_MEMBER && k->file && k->file->n_entries == 2);
    CHECK(bk_tip(&h, 1000) == 0);
    CHECK(bk_duty(&h) == 0);   /* a channel with nothing on chain: no duty named. Kills duty-breach-always */
    m = bk_spent(&h, id, 0, R0, 1);
    /* the breach recorded: the factory is named, by the table and by the hold. Kills duty-breach-never,
     * duty-scope-none, duty-penalty-unnamed, duty-merge-not */
    CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY | GZ_NODE_DUTY_CHANNEL));
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && h_said(&h, m, "chan-spent") && h_said(&h, m, "what=breach"));
    CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R0, 0) == BK_RUNGS);   /* asked with each rung, one slot */
    /* the channel output is the chain guards' to look at; a penalty's input is not.
     * Kills cg-node-flag, cg-node-every. */
    CHECK(bk_first(&h, 0, id, 0) == 1 && bk_first(&h, m, R0, 0) == 0);
    CHECK(k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0 && k->n_retry == BK_RUNGS);
    CHECK(bk_recorded(&h, rec) == 32 && memcmp(rec, R0, 32) == 0);   /* Kills fixspent-save-none */
    CHECK(bk_tip(&h, 1001) == BK_RUNGS);
    bk_spent(&h, id, 0, R0, 2);
    CHECK(bk_tip(&h, 1002) == BK_RUNGS);
    m = bk_spent(&h, id, 0, R0, 3);
    /* the same breach reported again is recorded once. Kills fixspent-at-never and fixspent-record-twice */
    CHECK(k->n_breach == 1);
    CHECK(k->n_retry == BK_RUNGS);      /* ... and its rungs kept once. Kills fixspent-queue-twice */
    CHECK(!h_said(&h, m, "chan-breach-kept"));   /* its own report is no second spender. Kills fixspent-kept-own */
    m = bk_spent(&h, id, 0, X, 0);
    /* Kills fixspent-final-any (main's rule of before: any other spender drops the breach) */
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
    CHECK(h_said(&h, m, "chan-breach-kept") && h_said(&h, m, "conf=0"));   /* Kills fixspent-kept-said */
    CHECK(k->n_breach == 1 && k->n_retry == BK_RUNGS);
    /* the revoked commitment three deep (where the exit engine saves exit_ended), another spender named:
     * the duty stands */
    CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY | GZ_NODE_DUTY_CHANNEL));
    CHECK(bk_recorded(&h, rec) == 32 && memcmp(rec, R0, 32) == 0);   /* the record after the lie still names it */
    for (uint32_t tip = 1003; tip <= 1200; tip += (tip < 1012 ? 1 : 47)) CHECK(bk_tip(&h, tip) == BK_RUNGS);
    CHECK(h_said(&h, h_mark(&h) - 1, "chan-penalty-again") && h_said(&h, h_mark(&h) - 1, "sent=4"));
    /* the to_local is still watched. A stranger's spend of it one deep ends nothing (it is not final) ... */
    m = bk_spent(&h, R0, 0, S, 1);
    CHECK(!h_said(&h, m, "chan-breach-kept"));   /* not a report on the channel output. Kills fixspent-kept-not-funding */
    /* Kills fixspent-input-any and fixspent-own-any (before: any spender's confirmation rested the penalty) */
    CHECK(bk_tip(&h, 1201) == BK_RUNGS);
    /* ... the member's own rung with a confirmation rests the resends, back at 0 they go on (as before) ... */
    bk_pen_txid(R0, 0, 0, 0, own);
    bk_spent(&h, R0, 0, own, 1);
    CHECK(bk_tip(&h, 1202) == 0);          /* Kills fixspent-input-never and fixspent-own-below (rung 0 confirmed) */
    bk_spent(&h, R0, 0, own, 0);
    CHECK(bk_tip(&h, 1203) == BK_RUNGS);
    bk_pen_txid(R0, 0, 0, BK_RUNGS - 1, own);
    bk_spent(&h, R0, 0, own, 2);
    CHECK(bk_tip(&h, 1204) == 0);          /* Kills fixspent-own-above (the last rung confirmed) */
    /* ... a stranger's unconfirmed spend after the own rung's confirmation: sent again as well */
    bk_spent(&h, R0, 0, S, 0);
    CHECK(bk_tip(&h, 1205) == BK_RUNGS);
    /* ... and buried by the stranger, the penalty is over: said, its watch freed; the breach stays recorded */
    m = bk_spent(&h, R0, 0, S, CHP_BURY - 1);
    CHECK(!h_said(&h, m, "chan-penalty-done") && bk_tip(&h, 1206) == BK_RUNGS);
    m = bk_spent(&h, R0, 0, S, CHP_BURY);
    CHECK(h_said(&h, m, "chan-penalty-done") && h_said(&h, m, "by=other") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 1);
    /* Kills fixspent-final-not-funding (a burial on another outpoint is no verdict on the channel output) */
    CHECK(!h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1);
    CHECK(bk_tip(&h, 1207) == 0 && k->n_retry == 0);
    /* every penalty is over and the breach is still in the table (no OTHER spender is final): named still,
     * by the table, and by the exit core's duty (the newest report of the channel output's spender, X, is not
     * explained). Kills duty-table-needs-retry */
    CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_CHANNEL) && !bk_ended(&h));
    {
        gz_node_duty_t d[2];
        int unknown = 0;
        /* no room for the answer is said, never a quiet "none". Kills duty-cap-silent */
        CHECK(gz_node_duties(h.n, d, 0, &unknown) == 0 && unknown == 1);
        CHECK(gz_node_duties(NULL, d, 2, &unknown) == 0 && unknown == 0);
    }
    ix_free(&h);

    /* 2. every depth: below CHP_BURY nothing is dropped; at CHP_BURY the chain has chosen the other; then the
     * revoked commitment back */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R0, 3);
    for (uint32_t d = 1; d < CHP_BURY; d++) {
        m = bk_spent(&h, id, 0, X, d);
        /* d = CHP_BURY - 1 kills fixspent-final-depth */
        CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_breach == 1);
        CHECK(h_said(&h, m, "chan-breach-kept"));
        CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY | GZ_NODE_DUTY_CHANNEL));   /* another spender d deep, 3 too: the duty stands */
        CHECK(bk_tip(&h, 1000 + d) == BK_RUNGS);
    }
    m = bk_spent(&h, id, 0, X, 0);   /* a reorganisation takes the other spender back to a mempool */
    bk_spent(&h, id, 0, R0, 4);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
    CHECK(bk_tip(&h, 1010) == BK_RUNGS);
    m = bk_spent(&h, id, 0, R0, CHP_BURY);   /* the breach itself buried: nothing to give up. Kills fixspent-final-same */
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_breach == 1);
    m = bk_spent(&h, id, 0, X, CHP_BURY);
    /* Kills fixspent-final-late (exactly CHP_BURY deep is final) */
    CHECK(h_said(&h, m, "chan-breach-dropped") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 1);
    CHECK(bk_acts(&h, m, GZ_ACTION_UNWATCH, id, 0) == 0);   /* the channel output stays watched. Kills fixspent-final-funding */
    CHECK(k->n_breach == 0 && k->n_retry == 0 && bk_tip(&h, 1011) == 0);   /* Kills fixspent-final-count */
    /* the other spender is final: the breach is over by the table's rule. That spender is nothing the member's
     * records explain, so the exit core's duty holds (gz_xd_duty: it escalates and keeps every duty), and
     * nothing is said to have ended. Kills duty-xd-unexplained-ends */
    CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h));
    CHECK(bk_recorded(&h, rec) == 0);   /* the record of that step names no breach */
    m = bk_spent(&h, id, 0, X, CHP_BURY + 1);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && !h_said(&h, m, "chan-breach-kept"));   /* nothing held: nothing said */
    m = bk_spent(&h, id, 0, L, 1);
    CHECK(!h_said(&h, m, "chan-breach-kept"));   /* Kills fixspent-kept-none */
    m = h_mark(&h);
    CHECK(bk_again(&h) == GZ_OK);   /* a start: the dropped breach stays dropped. Kills fixspent-load-keeps */
    k = &h.n->chp->ch[0];
    CHECK(k->n_breach == 0 && !h_said(&h, m, "chan-breach-resumed") && bk_tip(&h, 1012) == 0);
    m = bk_spent(&h, id, 0, R0, 1);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && k->n_breach == 1 && bk_tip(&h, 1013) == BK_RUNGS);
    ix_free(&h);

    /* 3. the second spender named before the breach has a confirmation */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R0, 0);
    m = bk_spent(&h, id, 0, X, 0);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_breach == 1);
    CHECK(bk_tip(&h, 1001) == BK_RUNGS);
    m = bk_spent(&h, id, 0, X, 1);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && bk_tip(&h, 1002) == BK_RUNGS);
    ix_free(&h);

    /* 4. three spenders: R0, then R1 (revoked as well, with a payment), then another. Both breaches are
     * answered in full; R1 buried drops R0's watches and keeps its own, its second stage included */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R0, 2);
    m = bk_spent(&h, id, 0, R1, 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS + 1 && !h_said(&h, m, "chan-breach-dropped"));
    CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R1, 2) >= 1);
    CHECK(k->n_breach == 2 && memcmp(k->breach[0], R0, 32) == 0 && memcmp(k->breach[1], R1, 32) == 0);
    /* Kills fixspent-save-one */
    CHECK(bk_recorded(&h, rec) == 64 && memcmp(rec, R0, 32) == 0 && memcmp(rec + 32, R1, 32) == 0);
    CHECK(bk_tip(&h, 1001) == 2 * BK_RUNGS + 1);
    m = bk_spent(&h, id, 0, L, 1);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_breach == 2);
    CHECK(bk_tip(&h, 1002) == 2 * BK_RUNGS + 1);
    m = bk_spent(&h, R1, 2, H1, 1);   /* the host's HTLC transaction takes R1's payment output: the second stage */
    CHECK(h_said(&h, m, "what=second-stage") && h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
    CHECK(bk_tip(&h, 1003) == 3 * BK_RUNGS + 1);   /* the first-stage rung too: its input's spender is not final */
    m = bk_spent(&h, id, 0, R1, CHP_BURY);
    /* Kills fixspent-final-unwatch-none and fixspent-needs-txid (R0's to_local is let go) */
    CHECK(h_said(&h, m, "chan-breach-dropped") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 1);
    /* Kills fixspent-final-unwatch-own (what R1's answer needs stays: its to_local, its payment output, the HTLC
     * transaction's output) */
    CHECK(bk_acts(&h, m, GZ_ACTION_UNWATCH, R1, 0) == 0 && bk_acts(&h, m, GZ_ACTION_UNWATCH, R1, 2) == 0 &&
          bk_acts(&h, m, GZ_ACTION_UNWATCH, H1, 0) == 0 && bk_acts(&h, m, GZ_ACTION_UNWATCH, id, 0) == 0);
    CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == 1);
    /* Kills fixspent-final-keeps-others (R1 is the one that stays) */
    CHECK(k->n_breach == 1 && memcmp(k->breach[0], R1, 32) == 0);
    /* Kills fixspent-final-retry-all and fixspent-final-retry-none (R1's nine rungs stay, R0's four go) */
    CHECK(k->n_retry == 2 * BK_RUNGS + 1);
    CHECK(bk_recorded(&h, rec) == 32 && memcmp(rec, R1, 32) == 0);
    CHECK(bk_tip(&h, 1004) == 2 * BK_RUNGS + 1);
    CHECK(!h_said(&h, 0, "chan-watch-cap") && !h_said(&h, 0, "chan-breach-full") && !h_said(&h, 0, "chan-retry-full"));
    ix_free(&h);
    /* ... and the other way round: R0 buried keeps exactly its own rungs (the file's next entry is R1's) */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R0, 2);
    bk_spent(&h, id, 0, R1, 0);
    m = bk_spent(&h, id, 0, R0, CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0);
    CHECK(k->n_retry == BK_RUNGS && bk_tip(&h, 1005) == BK_RUNGS);   /* Kills fixspent-entry-pen-end */
    CHECK(bk_acts(&h, m, GZ_ACTION_UNWATCH, R1, 0) == 1 && bk_acts(&h, m, GZ_ACTION_UNWATCH, R1, 2) == 1 &&
          bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 0);
    ix_free(&h);

    /* 5. a stop and a start in the middle: the breaches come back from the journal before the chain says a
     * word, and a liar that is the only voice afterwards drops nothing */
    bk_node(&h, 2, 0, id);
    bk_spent(&h, id, 0, R0, 3);
    bk_spent(&h, id, 0, R1, 0);
    bk_spent(&h, id, 0, X, 0);
    m = h_mark(&h);
    CHECK(bk_again(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    /* Kills fixspent-resume-off and fixspent-load-none */
    CHECK(h_said(&h, m, "chan-breach-resumed") && k->n_breach == 2 && k->n_retry == 2 * BK_RUNGS + 1);
    CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY | GZ_NODE_DUTY_CHANNEL));   /* after a start, before the chain says a word */
    CHECK(h_said(&h, m, "queued=4") && h_said(&h, m, "queued=5") && !h_said(&h, m, "chan-breach-lost"));
    CHECK(memcmp(k->breach[0], R0, 32) == 0 && memcmp(k->breach[1], R1, 32) == 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0);   /* the start itself sends nothing */
    /* one request an outpoint. Kills fixspent-resume-watch-again, fixspent-resume-no-watch,
     * fixspent-resume-pay-again, fixspent-watched-vout and fixspent-watched-txid */
    CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R0, 0) == 1 && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R1, 0) == 1 &&
          bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R1, 2) == 1);
    CHECK(bk_tip(&h, 1300) == 2 * BK_RUNGS + 1);
    m = bk_spent(&h, id, 0, X, 0);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_said(&h, m, "chan-breach-kept") && bk_tip(&h, 1301) == 2 * BK_RUNGS + 1);
    m = bk_spent(&h, R0, 0, S, CHP_BURY);   /* still watched: the report arrives */
    CHECK(h_said(&h, m, "chan-penalty-done") && bk_tip(&h, 1302) == BK_RUNGS + 1);
    ix_free(&h);

    /* 6. more revoked commitments named than the channel follows (CHP_BREACHES): the one over is answered
     * once and said, never at the cost of one recorded; when it is final it is the one kept */
    {
        uint8_t R[CHP_BREACHES + 1][32];
        bk_node(&h, CHP_BREACHES + 1, 0, id);
        k = &h.n->chp->ch[0];
        for (uint32_t n = 0; n <= CHP_BREACHES; n++) {
            bk_commit(n, R[n], NULL);
            m = bk_spent(&h, id, 0, R[n], 0);
            CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS + (n == 1 || n == CHP_BREACHES));
            CHECK(h_said(&h, m, "chan-breach-full") == (n == CHP_BREACHES));
        }
        CHECK(k->n_breach == CHP_BREACHES);   /* Kills fixspent-table-bound; the line above, fixspent-full-said */
        /* it takes no slot. Kills fixspent-full-tracked and fixspent-full-watch */
        CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 0) == 0 &&
              bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 2) == 0);
        CHECK(k->n_retry == CHP_BREACHES * BK_RUNGS + 1);   /* Kills fixspent-full-queued */
        CHECK(bk_tip(&h, 1001) == CHP_BREACHES * BK_RUNGS + 1);
        m = bk_spent(&h, id, 0, R[CHP_BREACHES], CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && !h_said(&h, m, "chan-breach-full"));
        CHECK(k->n_breach == 1 && memcmp(k->breach[0], R[CHP_BREACHES], 32) == 0 && k->n_retry == BK_RUNGS + 1);
        CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == CHP_BREACHES + 1);   /* each one's to_local, and R1's payment output */
        CHECK(bk_tip(&h, 1002) == BK_RUNGS + 1);
        ix_free(&h);
    }

    /* 7. the record's field 11 at a load: whole txids, at most CHP_BREACHES of them, a member's channel; a
     * txid the penalty file does not hold is kept and said */
    {
        static const struct { size_t len; int host, unknown; gz_status_t want; const char *kills; } f11[] = {
            {32, 0, 0, GZ_OK, ""}, {CHP_BREACHES * 32, 0, 0, GZ_OK, ""},
            {31, 0, 0, GZ_ERR_CORRUPT, "fixspent-load-partial"}, {0, 0, 0, GZ_ERR_CORRUPT, "fixspent-load-empty"},
            {(CHP_BREACHES + 1) * 32, 0, 0, GZ_ERR_CORRUPT, "fixspent-load-many"},
            {0, 1, 0, GZ_OK, ""}, {32, 1, 0, GZ_ERR_CORRUPT, "fixspent-load-host"},
            {32, 0, 1, GZ_OK, "fixspent-resume-lost"},
        };
        for (size_t i = 0; i < sizeof f11 / sizeof f11[0]; i++) {
            uint8_t b[512], u[4], on = 1, A[32], v[(CHP_BREACHES + 1) * 32];
            size_t at = 0;
            gz_status_t st;
            memset(A, 0x41, 32);
            ix_node(&h, f11[i].host, 16);
            ix_open(&h, 1, 0x31, 6, A, NULL, id);
            for (uint32_t n = 0; n <= CHP_BREACHES; n++) {
                if (!f11[i].host) bk_s3(&h, 2 + n, id, n, 0);
                bk_commit(n, v + 32 * n, NULL);
            }
            if (f11[i].unknown) memset(v, 0x99, 32);
            gz_put_u32(u, 0);
            gz_rec_put(b, sizeof b, &at, 2, id, 32);
            gz_rec_put(b, sizeof b, &at, 4, u, 4);
            gz_rec_put(b, sizeof b, &at, 6, &on, 1);
            if (f11[i].len || !f11[i].host) gz_rec_put(b, sizeof b, &at, 11, v, f11[i].len);
            h_add_batch(&h, 1, 20, BK_SPEND, b, at);
            m = h_mark(&h);
            st = ix_start(&h);
            CHECK(st == f11[i].want);   /* Kills fixspent-load-partial, -empty, -many, -host (f11[i].kills) */
            if (st != f11[i].want) printf("  breach_kept: field 11 case %zu gave %d (%s)\n", i, (int)st, f11[i].kills);
            if (st == GZ_OK && !f11[i].host) {
                k = &h.n->chp->ch[0];
                CHECK(k->n_breach == f11[i].len / 32);
                if (f11[i].unknown) {   /* Kills fixspent-resume-lost */
                    CHECK(h_said(&h, m, "chan-breach-lost") && !h_said(&h, m, "chan-breach-resumed") && k->n_retry == 0);
                } else {
                    CHECK(k->n_retry == k->n_breach * BK_RUNGS && bk_tip(&h, 1000) == k->n_breach * BK_RUNGS);
                }
            }
            ix_free(&h);
        }
    }

    /* 8. the room (CHP_BREACHES' note in internal.h; channel.md 10.3b rule 8): four revoked commitments, each
     * with the most payments a state carries, all have their place in the resend set (CHP_RESENDS) and the
     * watch slots (before rule 8 these held one commitment's, and the fourth was said and sent once). Nothing
     * recorded is displaced, no step fails; a start gives the same; the final one keeps all of its own */
    {
        uint8_t R[CHP_BREACHES][32];
        const uint32_t first = BK_RUNGS + GZ_CH_MAX_PENDING;   /* a commitment's first-stage penalties: 12 */
        bk_node(&h, CHP_BREACHES, GZ_CH_MAX_PENDING, id);
        k = &h.n->chp->ch[0];
        for (uint32_t n = 0; n < CHP_BREACHES; n++) {
            bk_commit(n, R[n], NULL);
            m = bk_spent(&h, id, 0, R[n], 0);
            CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first);
            CHECK(!h_said(&h, m, "chan-retry-full"));
            CHECK(!h_said(&h, m, "chan-watch-cap"));
        }
        CHECK(k->n_breach == CHP_BREACHES && k->n_retry == CHP_BREACHES * first);
        CHECK(bk_tip(&h, 1001) == CHP_BREACHES * first);
        m = bk_spent(&h, id, 0, X, 0);
        CHECK(!h_said(&h, m, "chan-breach-dropped") && bk_tip(&h, 1002) == CHP_BREACHES * first);
        m = h_mark(&h);
        CHECK(bk_again(&h) == GZ_OK);
        k = &h.n->chp->ch[0];
        CHECK(k->n_breach == CHP_BREACHES && k->n_retry == CHP_BREACHES * first);
        CHECK(!h_said(&h, m, "chan-retry-full"));
        /* the last commitment's payment outputs are watched, each once, payment 5's too (it found no slot before) */
        CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES - 1], 2 + 3) == 1 &&
              bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES - 1], 2 + 4) == 1 &&
              bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES - 1], 2 + 5) == 1);
        CHECK(bk_tip(&h, 1003) == CHP_BREACHES * first);
        m = bk_spent(&h, id, 0, R[CHP_BREACHES - 1], CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && !h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
        CHECK(k->n_breach == 1 && k->n_retry == first && bk_tip(&h, 1004) == first);
        CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == (CHP_BREACHES - 1) * (1 + GZ_CH_MAX_PENDING));
        ix_free(&h);
    }

    /* 9. "one of the member's own rungs" is exact: only a rung of the SAME ladder (the same input) rests a
     * penalty. R0's ladder is pens 0 to 3 of the file, R1's to_local 4 to 7, R1's payment rung 8 */
    bk_node(&h, 2, 0, id);
    bk_spent(&h, id, 0, R0, 1);
    bk_spent(&h, id, 0, R1, 1);
    CHECK(bk_tip(&h, 1001) == 2 * BK_RUNGS + 1);
    bk_pen_txid(R1, 0, 0, 0, t);
    bk_spent(&h, R0, 0, t, 1);    /* R0's to_local "spent" by a rung of R1's ladder: not its own */
    CHECK(bk_tip(&h, 1002) == 2 * BK_RUNGS + 1);   /* Kills fixspent-own-above-txid */
    bk_pen_txid(R0, 0, 0, BK_RUNGS - 1, t);
    bk_spent(&h, R1, 0, t, 1);    /* R1's to_local by a rung of R0's ladder */
    CHECK(bk_tip(&h, 1003) == 2 * BK_RUNGS + 1);   /* Kills fixspent-own-below-txid */
    bk_pen_txid(R1, 2, 1, 0, t);
    bk_spent(&h, R1, 0, t, 1);    /* R1's to_local by R1's payment rung (another output of R1) */
    CHECK(bk_tip(&h, 1004) == 2 * BK_RUNGS + 1);   /* Kills fixspent-own-above-vout */
    bk_pen_txid(R1, 0, 0, BK_RUNGS - 1, t);
    bk_spent(&h, R1, 2, t, 1);    /* R1's payment output by a rung of R1's to_local ladder */
    CHECK(bk_tip(&h, 1005) == 2 * BK_RUNGS + 1);   /* Kills fixspent-own-below-vout */
    bk_spent(&h, R1, 0, t, 1);    /* and the real thing: R1's to_local by its own last rung */
    CHECK(bk_tip(&h, 1006) == BK_RUNGS + 1);
    ix_free(&h);

    /* 10. a penalty in the resend set with NO breach recorded. A claim of the locked watcher on R1's payment
     * rung keeps that output watched from a start (C486), so the host's HTLC transaction can be reported there
     * before R1 is reported for the channel output. The second-stage ladder is sent at that report, as before
     * this change; with no breach recorded nothing is sent again at a tip and the idle lock holds nothing for
     * it. Once R1 is named for the channel output, all of it goes out at every tip */
    {
        gz_il_holds_t il;
        gz_chpf_claim_t cl;
        uint8_t A[32], b[256], enc[GZ_CHPF_CLAIM_LEN], no = 0;
        size_t at = 0;
        memset(A, 0x41, 32);
        memset(&cl, 0, sizeof cl);
        ix_node(&h, 0, 16);
        ix_open(&h, 1, 0x31, 6, A, NULL, id);
        bk_s3(&h, 2, id, 0, 0);
        bk_s3(&h, 3, id, 1, 1);
        cl.kind = GZ_CHPF_CLAIM_BREACH;
        memcpy(cl.funding_txid, id, 32);
        cl.n = 1;
        memcpy(cl.spender, R1, 32);
        bk_pen_txid(R1, 2, 1, 0, cl.penalty_txid);
        cl.written_while_locked = 1;
        gz_chpf_claim_encode(&cl, enc);
        gz_rec_put(b, sizeof b, &at, 2, id, 32);
        gz_rec_put(b, sizeof b, &at, 4, enc, sizeof enc);
        gz_rec_put(b, sizeof b, &at, 6, &no, 1);
        h_add_batch(&h, 1, 4, 0x00050018u, b, at);
        CHECK(ix_start(&h) == GZ_OK);
        k = &h.n->chp->ch[0];
        m = bk_spent(&h, R1, 2, H1, 1);
        CHECK(h_said(&h, m, "what=second-stage") && h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
        CHECK(k->n_breach == 0 && k->n_retry == BK_RUNGS);
        CHECK(bk_tip(&h, 1001) == 0);   /* Kills fixspent-tip-gate */
        memset(&il, 0, sizeof il);
        gz_chp_il_holds(h.n, &il);
        CHECK(il.n_items == 0);         /* Kills fixspent-il-gate */
        bk_spent(&h, id, 0, R1, 0);
        CHECK(k->n_breach == 1 && bk_tip(&h, 1002) == 2 * BK_RUNGS + 1);
        memset(&il, 0, sizeof il);
        gz_chp_il_holds(h.n, &il);
        CHECK(il.n_items == 1 && il.items[0].kind == GZ_IL_K_FEE_SHORT);
        ix_free(&h);
    }

    /* 6. THE WATCH DUTY'S END, by the exit core's own function (gz_xd_duty, exit_drain.h), asked with what the
     * member's records say took the channel output and how deep. The program's list of factories ends a watch
     * on this word alone where the exit engine's exit_ended says the channel output was taken (9, 12, 15: it
     * writes them 3 deep for any spender). */
    {
        uint8_t C[32], O[32];
        bk_node(&h, 2, 0, id);
        k = &h.n->chp->ch[0];
        bk_live(&h, id, C, O);
        CHECK(bk_tip(&h, 1000) == 0);
        /* the channel output not reported spent: no duty named, and nothing said to have ended. Kills
         * duty-xd-open-ended, duty-xd-open-duty */
        CHECK(bk_duty(&h) == 0 && !bk_ended(&h) && gz_chp_slot_xd(h.n, 0) == GZ_CHP_XD_OPEN);
        CHECK(gz_chp_slot_xd(h.n, 1) == GZ_CHP_XD_NONE && gz_chp_slot_xd(h.n, GZ_NODE_MAX_CHANNELS) == GZ_CHP_XD_NONE &&
              gz_chp_slot_xd(NULL, 0) == GZ_CHP_XD_NONE);
        /* the host's current commitment, from the mempool to one short of buried (3 deep is where the exit
         * engine saves its exit_ended): the duty holds. Kills duty-xd-unburied-ends, duty-xd-bury-below,
         * duty-xd-channel-unnamed */
        for (uint32_t d = 0; d < CHP_BURY; d++) {
            m = bk_spent(&h, id, 0, C, d);
            CHECK(h_said(&h, m, "what=close-host"));
            CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h) && gz_chp_slot_xd(h.n, 0) == GZ_CHP_XD_DUTY);
        }
        /* buried: every duty of the channel has ended, and the node says so. Kills duty-xd-never-ends,
         * duty-xd-ended-unsaid, duty-xd-current-unexplained */
        bk_spent(&h, id, 0, C, CHP_BURY);
        CHECK(bk_duty(&h) == 0 && bk_ended(&h) && gz_chp_slot_xd(h.n, 0) == GZ_CHP_XD_ENDED);
        {
            gz_node_duty_t d[2];
            int unknown = 0;
            /* no room for the word: it is not given (the factory then stays watched) */
            CHECK(gz_node_duties(h.n, d, 0, &unknown) == 0);
        }
        /* a reorganisation takes it back below the burial depth: every depth is read afresh, the duty is back.
         * Kills duty-xd-depth-kept */
        bk_spent(&h, id, 0, C, CHP_BURY - 1);
        CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h));
        bk_spent(&h, id, 0, C, CHP_BURY + 4);
        CHECK(bk_duty(&h) == 0 && bk_ended(&h));
        /* a start: the spend is known from the record alone until the chain answers again; nothing has ended
         * on that. Kills duty-xd-record-open */
        CHECK(bk_again(&h) == GZ_OK);
        k = &h.n->chp->ch[0];
        bk_live(&h, id, C, O);
        CHECK(k->on_chain && !k->fund_seen);
        CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h));
        bk_spent(&h, id, 0, C, CHP_BURY + 5);
        CHECK(bk_duty(&h) == 0 && bk_ended(&h));
        /* a revoked commitment reported after it, however deep: a breach, and no end. Kills
         * duty-xd-revoked-ends */
        bk_spent(&h, id, 0, R0, CHP_BURY + 5);
        CHECK((bk_duty(&h) & (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_CHANNEL)) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_CHANNEL) && !bk_ended(&h));
        ix_free(&h);

        /* the member's own commitment: the same rule */
        bk_node(&h, 2, 0, id);
        k = &h.n->chp->ch[0];
        bk_live(&h, id, C, O);
        m = bk_spent(&h, id, 0, O, 3);
        CHECK(h_said(&h, m, "what=close-own"));
        CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h));
        bk_spent(&h, id, 0, O, CHP_BURY);
        CHECK(bk_duty(&h) == 0 && bk_ended(&h));
        /* a spender the member's records do not explain, buried: the duty holds for good. Kills duty-xd-verdict-ignored */
        m = bk_spent(&h, id, 0, X, CHP_BURY + 100);
        CHECK(bk_duty(&h) == GZ_NODE_DUTY_CHANNEL && !bk_ended(&h));
        ix_free(&h);

        /* a revoked commitment 3 deep with its penalties going out, then every penalty buried: the breach
         * stays in the table and the duty named; never an end */
        bk_node(&h, 2, 0, id);
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, R0, 3);
        CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_PENALTY | GZ_NODE_DUTY_CHANNEL) && !bk_ended(&h));
        CHECK(bk_tip(&h, 1001) == BK_RUNGS);
        bk_spent(&h, id, 0, R0, CHP_BURY + 50);
        bk_pen_txid(R0, 0, 0, 0, own);
        bk_spent(&h, R0, 0, own, CHP_BURY);
        CHECK(k->n_retry == 0 && k->n_breach == 1 && bk_tip(&h, 1002) == 0);
        CHECK(bk_duty(&h) == (GZ_NODE_DUTY_BREACH | GZ_NODE_DUTY_CHANNEL) && !bk_ended(&h));
        ix_free(&h);
    }
}

/* ---- the member's view of a breach follows the breaches answered (the merge of S3-4 with channel.md 10.3b;
 * rev421c M-3, rev421d M-2), chan_spend's field 10 before field 11, and what spent the channel output named a
 * payout only when it is the payout held (rev421c M-2, rev421d M-3). Planted state, no chain node. ---------- */

static void bv_word(h_t *h, int kind, const uint8_t op[32], const uint8_t *spender)
{
    gz_event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = kind;
    memcpy(ev.u.chain.outpoint.txid, op, 32);
    if (spender) memcpy(ev.u.chain.txid, spender, 32);
    CHECK(h_event(h, &ev) == GZ_OK);
}

/* The latest chan_spend: 1 when it holds field 10 (its 38 bytes in v) and, if it holds field 11 too, field 10
 * comes first; 0 without field 10; -1 no chan_spend, or one whose fields the reader refuses. f11: field 11's
 * length (0: absent). */
static int bv_recorded(const h_t *h, uint8_t v[GZ_LV_SAVED_LEN], size_t *f11)
{
    int got = -1;
    for (size_t i = 0; i < h->n_batches; i++)
        for (size_t k = 0; k < h->batches[i].n; k++) {
            gz_bytes_t a = {NULL, 0}, b = {NULL, 0};
            int ra, rb;
            if (h->batches[i].recs[k].type != BK_SPEND) continue;
            ra = gz_rec_find(h->batches[i].recs[k].bytes, 10, &a);
            rb = gz_rec_find(h->batches[i].recs[k].bytes, 11, &b);
            *f11 = rb == 1 ? b.len : 0;
            if (ra < 0 || rb < 0 || (ra == 1 && a.len != GZ_LV_SAVED_LEN) || (ra == 1 && rb == 1 && b.data < a.data)) {
                got = -1;
                continue;
            }
            got = ra;
            if (ra == 1) memcpy(v, a.data, GZ_LV_SAVED_LEN);
        }
    return got;
}

/* A member's journal as bk_node's, not started: one channel, `revoked` revoked host commitments without
 * payments. */
static void bv_journal(h_t *h, uint32_t revoked, uint8_t id[32])
{
    uint8_t A[32];
    memset(A, 0x41, 32);
    ix_node(h, 0, 16);
    ix_open(h, 1, 0x31, 6, A, NULL, id);
    for (uint32_t n = 0; n < revoked; n++) bk_s3(h, 2 + n, id, n, 0);
}

/* A chan_spend put into the journal: field 10 when `f10` (a spender saved), field 11 when n11 txids. */
static void bv_spend(h_t *h, uint64_t seq, const uint8_t id[32], const gz_lv_saved_t *f10, const uint8_t *f11, uint32_t n11)
{
    uint8_t b[512], u[4], on = 1, raw[GZ_LV_SAVED_LEN];
    size_t at = 0;
    gz_put_u32(u, 0);
    gz_rec_put(b, sizeof b, &at, 2, id, 32);
    gz_rec_put(b, sizeof b, &at, 4, u, 4);
    gz_rec_put(b, sizeof b, &at, 6, &on, 1);
    if (f10) gz_rec_put(b, sizeof b, &at, 10, raw, gz_lv_saved_encode(f10, raw));
    if (n11) gz_rec_put(b, sizeof b, &at, 11, f11, n11 * 32u);
    h_add_batch(h, 1, seq, BK_SPEND, b, at);
}

/* The duty the screen would be given for channel k at `tip` (the watch interval of the tests: 121). */
static void bv_view(const chp_chan_t *k, uint32_t tip, gz_lv_view_t *v)
{
    gz_lv_facts_t f;
    memset(&f, 0, sizeof f);
    f.tip = tip;
    f.armed = 1;
    f.own_sat = f.host_sat = 1000;   /* a balance: not drained, so a duty stands until something ends it */
    f.interval = 121;
    f.bury = CHP_BURY;
    f.A = 6;
    f.B = 3;
    f.M_host = 8;
    f.breach_held = (uint8_t)(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->n_breach > 0);
    gz_lv_view(&k->lv, &f, v);
}

static void test_breach_view(void)
{
    static h_t h;
    uint8_t id[32], R0[32], R1[32], X[32], own[32], raw[GZ_LV_SAVED_LEN], two[64];
    const chp_chan_t *k;
    gz_lv_view_t v;
    gz_lv_saved_t sv;
    size_t m, f11 = 0;
    bk_commit(0, R0, NULL);
    bk_commit(1, R1, NULL);
    memset(X, 0x7b, 32);
    memcpy(two, R0, 32);
    memcpy(two + 32, R1, 32);

    /* 1. the record: field 10 (the spender, "a revoked commitment was seen", its block, its txid) BEFORE field
     * 11 (the breaches answered), in the step that first sees the breach */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    CHECK(bk_tip(&h, 1000) == 0);
    bk_spent(&h, id, 0, R0, 1);
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.breach_seen == 1 && k->lv.sp_height == 1000 && memcmp(k->lv.sp_txid, R0, 32) == 0);
    /* Kills lv-glue-field-order */
    CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 32);
    CHECK(raw[0] == GZ_LV_SP_HOST_REVOKED && raw[1] == 1 && gz_get_u32(raw + 2) == 1000 && memcmp(raw + 6, R0, 32) == 0);
    /* its to_local taken by the member's own penalty: a row of the duty */
    bk_pen_txid(R0, 0, 0, 0, own);
    bk_spent(&h, R0, 0, own, 1);
    CHECK(k->lv_n_out == 1);
    bv_view(k, 1000, &v);
    CHECK(v.duty_known && v.duty.breach == 1 && v.duty.penalty_duty == 1 && v.duty.watch_by == 1000 + 121);

    /* 2. another spender, in a mempool and one to five blocks deep: the breach, its block, its rows and its
     * date stand, as the penalties go on (10.3b); nothing new is written */
    for (uint32_t d = 0; d < CHP_BURY; d++) {
        CHECK(bk_tip(&h, 1001 + d) == 0);   /* the own rung has a confirmation: nothing to send again */
        m = bk_spent(&h, id, 0, X, d);
        CHECK(h_said(&h, m, "chan-breach-kept") && k->n_breach == 1);
        /* Kills lv-glue-breach-held */
        CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.sp_height == 1000 && memcmp(k->lv.sp_txid, R0, 32) == 0);
        CHECK(k->lv_n_out == 1);
        CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 32 && raw[0] == GZ_LV_SP_HOST_REVOKED && memcmp(raw + 6, R0, 32) == 0);
        bv_view(k, 1001 + d, &v);
        CHECK(v.duty.breach == 1 && v.duty.watch_by == 1000 + 121);
    }
    /* "unspent" for the revoked commitment (a reorganisation, or a source that lies): the same */
    bv_word(&h, GZ_CHAIN_OUTPOINT_UNSPENT, id, R0);
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.sp_height == 1000 && k->n_breach == 1);
    CHECK(k->lv_n_out == 1);   /* Kills lv-glue-unspent-rows */
    CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 32 && raw[0] == GZ_LV_SP_HOST_REVOKED);

    /* 3. a stop and a start: the breach is back from the journal before the chain view says a word; the
     * view's first answer names no spender; then the other spender again: the breach is still shown */
    m = h_mark(&h);
    CHECK(bk_again(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(h_said(&h, m, "chan-breach-resumed") && k->n_breach == 1);
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.breach_seen == 1 && k->lv.sp_height == 1000 && memcmp(k->lv.sp_txid, R0, 32) == 0);
    bk_tip(&h, 1010);
    bk_spent(&h, R0, 0, own, 3);
    CHECK(k->lv_n_out == 1);
    bv_word(&h, GZ_CHAIN_WATCH_SYNCED, id, NULL);
    CHECK(k->lv_sync == 1 && k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.sp_height == 1000 && memcmp(k->lv.sp_txid, R0, 32) == 0);
    CHECK(k->lv_n_out == 1);   /* Kills lv-glue-synced-rows */
    m = bk_spent(&h, id, 0, X, 0);
    CHECK(h_said(&h, m, "chan-breach-kept") && k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.sp_height == 1000);
    bk_spent(&h, id, 0, X, CHP_BURY - 1);
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->lv.sp_height == 1000 && k->n_breach == 1);
    for (uint32_t tip = 1011; tip <= 1200; tip += 63) {
        bk_tip(&h, tip);
        bv_view(k, tip, &v);
        CHECK(v.duty.breach == 1 && v.duty.watch_by == 1000 + 121);   /* never past the host's delay (1144) */
    }
    /* the other spender CHP_BURY deep: the chain has chosen it. The breach is given up, and only now is the
     * spender held displaced; the record of that step says both; no credit ever again (the mark stays) */
    m = bk_spent(&h, id, 0, X, CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 0);
    /* Kills lv-glue-breach-held-any */
    CHECK(k->lv.sp == GZ_LV_SP_OTHER && memcmp(k->lv.sp_txid, X, 32) == 0 && k->lv.breach_seen == 1 && k->lv_n_out == 0);
    CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 0 && raw[0] == GZ_LV_SP_OTHER && raw[1] == 1 && memcmp(raw + 6, X, 32) == 0);
    bv_view(k, 1200, &v);
    CHECK(v.duty.breach == 0);
    m = h_mark(&h);
    CHECK(bk_again(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(!h_said(&h, m, "chan-breach-resumed") && k->n_breach == 0 && k->lv.sp == GZ_LV_SP_OTHER && k->lv.breach_seen == 1);
    ix_free(&h);

    /* 4. a journal as main writes it today: field 11 and no field 10. It loads; the oldest breach answered is
     * the spender held, a revoked commitment was seen, its block not known until the view reports it */
    bv_journal(&h, 2, id);
    bv_spend(&h, 20, id, NULL, two, 2);
    m = h_mark(&h);
    CHECK(ix_start(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(h_said(&h, m, "chan-breach-resumed") && k->n_breach == 2);
    /* Kills lv-glue-follow-off, lv-glue-follow-start and lv-glue-follow-newest */
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R0, 32) == 0 && k->lv.breach_seen == 1 && k->lv.sp_height == 0);
    CHECK(bk_tip(&h, 1000) == 2 * BK_RUNGS);
    bv_word(&h, GZ_CHAIN_WATCH_SYNCED, id, NULL);
    CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R0, 32) == 0);
    bv_view(k, 1000, &v);
    CHECK(v.duty.breach == 1 && v.duty.penalty_duty == 1);
    bk_spent(&h, id, 0, R0, 2);
    CHECK(k->lv.sp_height == 999);
    CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 64 && raw[0] == GZ_LV_SP_HOST_REVOKED && raw[1] == 1 && gz_get_u32(raw + 2) == 999);
    ix_free(&h);
    /* ... with a field 10 that names another spender (unknown to the member, no breach seen) beside field 11:
     * the breach answered is the spender held */
    memset(&sv, 0, sizeof sv);
    sv.sp = GZ_LV_SP_OTHER;
    sv.sp_height = 990;
    memcpy(sv.sp_txid, X, 32);
    bv_journal(&h, 2, id);
    bv_spend(&h, 20, id, &sv, R1, 1);
    CHECK(ix_start(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(k->n_breach == 1 && k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R1, 32) == 0 && k->lv.breach_seen == 1);
    ix_free(&h);
    /* ... and with both naming the same revoked commitment: field 10's block is kept */
    sv.sp = GZ_LV_SP_HOST_REVOKED;
    sv.breach_seen = 1;
    memcpy(sv.sp_txid, R1, 32);
    bv_journal(&h, 2, id);
    bv_spend(&h, 20, id, &sv, two, 2);
    CHECK(ix_start(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    /* Kills lv-glue-follow-always */
    CHECK(k->n_breach == 2 && k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R1, 32) == 0 && k->lv.sp_height == 990);
    /* a journal with field 11 ahead of field 10 is refused (journal.md: fields ascend) */
    ix_free(&h);
    {
        uint8_t b[512], u[4], on = 1;
        size_t at = 0;
        bv_journal(&h, 2, id);
        gz_put_u32(u, 0);
        gz_rec_put(b, sizeof b, &at, 2, id, 32);
        gz_rec_put(b, sizeof b, &at, 4, u, 4);
        gz_rec_put(b, sizeof b, &at, 6, &on, 1);
        gz_rec_put(b, sizeof b, &at, 11, R1, 32);
        b[at++] = 10;
        b[at++] = (uint8_t)GZ_LV_SAVED_LEN;
        at += gz_lv_saved_encode(&sv, b + at);
        h_add_batch(&h, 1, 20, BK_SPEND, b, at);
        CHECK(ix_start(&h) == GZ_ERR_CORRUPT);
        ix_free(&h);
    }

    /* 5. a revoked commitment named, unconfirmed, while an earlier confirmed spender stands and has ended a
     * saved request: the channel answers the breach, so it is the spender held, saved in that step */
    bk_node(&h, 2, 0, id);
    {
        chp_chan_t *kw = &h.n->chp->ch[0];
        k = kw;
        CHECK(bk_tip(&h, 1000) == 0);
        kw->lv.q.saved = 1;
        kw->lv.q.t_req = 990;
        bk_spent(&h, id, 0, X, 2);
        CHECK(k->lv.sp == GZ_LV_SP_OTHER && k->lv.q.ended && k->n_breach == 0);
        bk_spent(&h, id, 0, R0, 0);
        CHECK(k->n_breach == 1);
        /* Kills lv-glue-follow-spent */
        CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R0, 32) == 0 && k->lv.breach_seen == 1);
        CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 32 && raw[0] == GZ_LV_SP_HOST_REVOKED && raw[1] == 1 && memcmp(raw + 6, R0, 32) == 0);
        bk_spent(&h, id, 0, X, 3);
        CHECK(k->lv.sp == GZ_LV_SP_HOST_REVOKED && k->n_breach == 1);
        bk_spent(&h, id, 0, X, CHP_BURY);
        CHECK(k->lv.sp == GZ_LV_SP_OTHER && k->n_breach == 0 && k->lv.breach_seen == 1);
    }
    ix_free(&h);

    /* 6. the rule of a breach answered does not reach a spender that is none: a journaled spender the member
     * does not know, which the view's first answer of a new run does not name, is unspent again, and that is
     * saved in the same step (a chan_spend with no spend in it); "a revoked commitment was seen" stays */
    memset(&sv, 0, sizeof sv);
    sv.sp = GZ_LV_SP_OTHER;
    sv.breach_seen = 1;
    sv.sp_height = 990;
    memcpy(sv.sp_txid, X, 32);
    bv_journal(&h, 2, id);
    bv_spend(&h, 20, id, &sv, NULL, 0);
    CHECK(ix_start(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(k->n_breach == 0 && k->lv.sp == GZ_LV_SP_OTHER && k->lv.breach_seen == 1 && k->lv_sync == 0);
    bk_tip(&h, 1000);
    bv_word(&h, GZ_CHAIN_WATCH_SYNCED, id, NULL);
    CHECK(k->lv_sync == 1 && k->lv.sp == GZ_LV_SP_NONE && k->lv.breach_seen == 1);   /* Kills lv-glue-synced-unspent */
    /* Kills lv-glue-spender-save-first */
    CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 0 && raw[0] == GZ_LV_SP_NONE && raw[1] == 1 && gz_get_u32(raw + 2) == 0);
    ix_free(&h);

    /* 7. what spent the channel output is a payout only when the exit engine holds a payout that spends this
     * channel's output and has that txid (7.2 rule 5). The held payout is planted into the exit memory. */
    {
        static const struct { int held, vout, other_out, other_txid, payout; const char *kills; } c6[] = {
            {1, 0, 0, 0, 1, "lv-glue-class-payout"},
            {1, 0, 0, 1, 0, "lv-glue-payout-any-txid"},      /* another transaction than the payout held */
            {1, 0, 1, 0, 0, "lv-glue-payout-any-output"},    /* a payout held that spends another output */
            {1, 1, 0, 0, 0, "lv-glue-payout-any-vout"},      /* ... or output 1 of the channel's transaction */
            {0, 0, 0, 0, 0, "lv-glue-payout-not-held"},      /* nothing held (the entry's bytes are there) */
        };
        for (size_t i = 0; i < sizeof c6 / sizeof c6[0]; i++) {
            uint8_t A[32], T[32], T2[32], O[32];
            void *xm = malloc(gz_node_exit_size());
            gz_xe_t *x;
            memset(A, 0x41, 32);
            memset(T, 0x70, 32);
            memset(T2, 0x71, 32);
            memset(O, 0x0e, 32);
            ix_node(&h, 0, 16);
            h.cfg.exit_mem = xm;
            h.cfg.exit_mem_size = gz_node_exit_size();
            ix_open(&h, 1, 0x31, 6, A, NULL, id);
            bk_s3(&h, 2, id, 0, 0);
            CHECK(ix_start(&h) == GZ_OK);
            k = &h.n->chp->ch[0];
            CHECK(gz_xs_on(h.n) && gz_xs_find(h.n, A) == NULL);
            h.n->xs_used[0] = 1;
            x = (gz_xe_t *)h.n->xs_mem;
            memset(x, 0, sizeof *x);
            memcpy(x->scope, A, 32);
            CHECK(gz_xs_find(h.n, A) == x);
            x->have_held = c6[i].held;
            x->held.n = 2;
            memcpy(x->held.p[0].spent.txid, O, 32);          /* a tree payout: not this channel's */
            memcpy(x->held.p[0].txid, T2, 32);
            memcpy(x->held.p[1].spent.txid, c6[i].other_out ? O : id, 32);
            x->held.p[1].spent.vout = (uint32_t)c6[i].vout;
            memcpy(x->held.p[1].txid, T, 32);
            CHECK(bk_tip(&h, 1000) == 0);
            m = bk_spent(&h, id, 0, c6[i].other_txid ? T2 : T, 1);
            CHECK(!h_said(&h, m, "what=breach") && k->n_breach == 0);   /* not a revoked commitment: nothing answered */
            bv_view(k, 1000, &v);
            if (c6[i].payout) {
                CHECK(k->lv.sp == GZ_LV_SP_PAYOUT);           /* Kills lv-glue-class-payout */
                CHECK(v.duty_known && v.duty.escalate == 0 && v.duty.breach == 0 && v.duty.penalty_duty == 1);
                CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 0 && raw[0] == GZ_LV_SP_PAYOUT && memcmp(raw + 6, T, 32) == 0);
                bk_tip(&h, 1005);
                bk_spent(&h, id, 0, T, CHP_BURY);
                bv_view(k, 1005, &v);
                CHECK(k->lv.sp == GZ_LV_SP_PAYOUT && v.duty_known && v.duty.escalate == 0 && v.duty.penalty_duty == 0);
            } else {
                /* Kills lv-glue-payout-any-txid, -any-output, -any-vout, -not-held (c6[i].kills): the person
                 * is told, and the duty and its date never end, however deep */
                CHECK(k->lv.sp == GZ_LV_SP_OTHER);
                if (k->lv.sp != GZ_LV_SP_OTHER) printf("  breach_view: payout case %zu named sp=%u (%s)\n", i, k->lv.sp, c6[i].kills);
                CHECK(v.duty_known && v.duty.escalate == 1 && v.duty.penalty_duty == 1);
                bk_tip(&h, 1005);
                bk_spent(&h, id, 0, c6[i].other_txid ? T2 : T, CHP_BURY);
                bv_view(k, 1005, &v);
                CHECK(k->lv.sp == GZ_LV_SP_OTHER && v.duty.escalate == 1 && v.duty.penalty_duty == 1 && v.duty.watch_by != 0);
            }
            h.n->xs_used[0] = 0;
            ix_free(&h);
            free(xm);
        }
    }
}

/* One chain source's report of a spend of the channel output (GZ_CHAIN_SPEND_ONE_SOURCE: its signature verified,
 * the other sources not agreeing; always told with 0 confirmations, any depth it carries here is a lie). */
static size_t bk_one_source(h_t *h, const uint8_t op[32], uint32_t vout, const uint8_t spender[32], uint32_t conf)
{
    gz_event_t ev;
    size_t m = h_mark(h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_SPEND_ONE_SOURCE;
    memcpy(ev.u.chain.outpoint.txid, op, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, spender, 32);
    ev.u.chain.confirmations = conf;
    ev.u.chain.height = conf ? 1000 : 0;
    CHECK(h_event(h, &ev) == GZ_OK);
    return m;
}

/* The second-spender rule (channel.md 10.3b) with the one-source path: a breach recorded by an agreed report
 * survives every one-source report (another spender, at any depth it claims; another revoked commitment; the
 * breach's own), which records nothing, takes no place and frees no watch; only an agreed report of another
 * spender CHP_BURY deep drops it, as before. */
static void test_breach_kept_one_source(void)
{
    static h_t h;
    uint8_t id[32], R0[32], R1[32], H1[32], X[32], rec[4 * 32];
    const chp_chan_t *k;
    size_t m, batches;
    bk_commit(0, R0, NULL);
    bk_commit(1, R1, H1);
    memset(X, 0x7b, 32);   /* a made-up spender */
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    /* before any breach: one source names a revoked commitment: its penalties sent, nothing recorded or watched */
    m = bk_one_source(&h, id, 0, R0, 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && h_said(&h, m, "chan-breach-one-source"));
    CHECK(k->n_breach == 0 && k->n_retry == 0 && !k->on_chain && bk_recorded(&h, rec) == -1);
    CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) == 0 && bk_tip(&h, 1000) == 0);
    /* the breach, agreed, three deep: recorded */
    bk_spent(&h, id, 0, R0, 3);
    CHECK(k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0 && k->n_retry == BK_RUNGS);
    CHECK(bk_recorded(&h, rec) == 32 && memcmp(rec, R0, 32) == 0);
    batches = h.n_batches;
    /* one source names another spender: unconfirmed, then claiming every depth up to and past CHP_BURY */
    for (uint32_t d = 0; d <= CHP_BURY + 1; d++) {
        m = bk_one_source(&h, id, 0, X, d);
        CHECK(h_said(&h, m, "chan-spent-one-source") && !h_said(&h, m, "chan-breach-dropped"));
        CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && h_count(&h, m, GZ_ACTION_BROADCAST) == 0);
        CHECK(k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0 && k->n_retry == BK_RUNGS);
        CHECK(bk_tip(&h, 1001 + d) == BK_RUNGS);
    }
    /* one source names another revoked commitment (with a payment): answered at once, and no more: no place
     * among the breaches recorded, no rung kept for the tips, no watch, R0's untouched */
    m = bk_one_source(&h, id, 0, R1, CHP_BURY);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS + 1 && h_said(&h, m, "chan-penalty-one-source"));
    CHECK(!h_said(&h, m, "chan-breach-dropped") && !h_said(&h, m, "chan-breach-full"));
    CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) == 0);
    CHECK(k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0 && k->n_retry == BK_RUNGS);
    CHECK(bk_tip(&h, 1010) == BK_RUNGS);
    /* one source names the recorded breach itself: its penalties once more, recorded once as before */
    m = bk_one_source(&h, id, 0, R0, 0);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && k->n_breach == 1 && k->n_retry == BK_RUNGS);
    /* none of it reached the journal: the record still names R0 alone, and a start resumes it */
    CHECK(h.n_batches == batches && bk_recorded(&h, rec) == 32 && memcmp(rec, R0, 32) == 0);
    CHECK(bk_again(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    CHECK(k->n_breach == 1 && memcmp(k->breach[0], R0, 32) == 0 && bk_tip(&h, 1011) == BK_RUNGS);
    /* the rule decides, on agreed reports alone: CHP_BURY - 1 deep keeps it, CHP_BURY deep drops it */
    m = bk_spent(&h, id, 0, X, CHP_BURY - 1);
    CHECK(h_said(&h, m, "chan-breach-kept") && !h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1);
    m = bk_one_source(&h, id, 0, X, CHP_BURY);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && bk_tip(&h, 1012) == BK_RUNGS);
    m = bk_spent(&h, id, 0, X, CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 1);
    CHECK(k->n_breach == 0 && k->n_retry == 0 && bk_tip(&h, 1013) == 0);
    ix_free(&h);
}

/* ---- a penalty reorganised out is sent again; a confirmed breach is never starved of resends (chanpart.c
 * on_unspent, retry_room, watch_room; spec/channel.md 10.3b rules 7 and 8; the reviews of #423, M-2 and M-1;
 * THREAT-MODEL-2 HH-24b, HH-25b) --------------------------------------------------------------------------
 * As test_breach_kept: a member's channel from its journal, the test speaking for the chain. Asserted: WHICH
 * transactions are broadcast at each tip (by the outpoint each spends), the watches set and freed, the lines. */
typedef struct {
    uint8_t prev[32];
    uint32_t vout;
    uint8_t again;   /* marked as sent again (action.h; 10.3b rule 9) */
} rs_tx_t;
static rs_tx_t RS_TX[16384];
static size_t RS_N;

/* Every broadcast, as the outpoint it spends (bk_rung's bytes). */
static void rs_on_action(void *hv, const gz_action_t *a)
{
    (void)hv;
    if (a->kind != GZ_ACTION_BROADCAST || a->u.broadcast.tx.len < 40 || RS_N == sizeof RS_TX / sizeof RS_TX[0]) return;
    memcpy(RS_TX[RS_N].prev, a->u.broadcast.tx.data + 7, 32);
    RS_TX[RS_N].again = a->u.broadcast.again;
    RS_TX[RS_N++].vout = a->u.broadcast.tx.data[39];
}

/* The broadcasts since `from` (an RS_N) that spend output vout of prev. */
static size_t rs_sent(size_t from, const uint8_t prev[32], uint32_t vout)
{
    size_t n = 0;
    for (size_t i = from; i < RS_N; i++)
        if (RS_TX[i].vout == vout && memcmp(RS_TX[i].prev, prev, 32) == 0) n++;
    return n;
}

/* The outpoint reported unspent again: its spender `was` left the chain and every mempool. */
static size_t rs_unspent(h_t *h, const uint8_t op[32], uint32_t vout, const uint8_t was[32])
{
    gz_event_t ev;
    size_t m = h_mark(h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_CHAIN;
    ev.u.chain.kind = GZ_CHAIN_OUTPOINT_UNSPENT;
    memcpy(ev.u.chain.outpoint.txid, op, 32);
    ev.u.chain.outpoint.vout = vout;
    memcpy(ev.u.chain.txid, was, 32);
    CHECK(h_event(h, &ev) == GZ_OK);
    return m;
}

/* The HTLC transaction of payment hh of revoked commitment n (bk_s3). */
static void rs_htx(uint64_t n, uint32_t hh, uint8_t htx[32])
{
    uint8_t c[32];
    bk_commit(n, c, htx);
    htx[2] = (uint8_t)hh;
}

/* The broadcasts since `from` of revoked commitment n's penalties: its to_local rungs, its payment rungs and
 * the second-stage rungs of its `payments` payments. */
static size_t rs_of(size_t from, uint64_t n, uint32_t payments)
{
    uint8_t c[32], htx[32];
    size_t sent;
    bk_commit(n, c, NULL);
    sent = rs_sent(from, c, 0);
    for (uint32_t hh = 0; hh < payments; hh++) {
        rs_htx(n, hh, htx);
        sent += rs_sent(from, c, 2 + hh) + rs_sent(from, htx, 0);
    }
    return sent;
}

static void test_breach_resend(void)
{
    static h_t h;
    const uint32_t P = GZ_CH_MAX_PENDING, first = BK_RUNGS + GZ_CH_MAX_PENDING;
    uint8_t id[32], R[CHP_BREACHES + 2][32], H1[32], X[32], S[32], own[32], t[32], rec[4 * 32];
    const chp_chan_t *k;
    size_t m, s;
    for (uint32_t n = 0; n <= CHP_BREACHES + 1; n++) bk_commit(n, R[n], NULL);
    rs_htx(1, 0, H1);
    memset(X, 0x7b, 32);
    memset(S, 0xcd, 32);

    /* ---- M-2: a penalty that rested on its own confirmation, reorganised out ---- */
    /* 1. the reviewers' case: the penalty one deep, then its input reported unspent again */
    bk_node(&h, 2, 0, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R[0], 1);
    bk_pen_txid(R[0], 0, 0, 0, own);
    bk_spent(&h, R[0], 0, own, 1);
    CHECK(bk_tip(&h, 1001) == 0);                 /* it rests on its own confirmation. Kills order-tip-rested */
    m = rs_unspent(&h, R[0], 0, own);
    CHECK(h_said(&h, m, "chan-penalty-unspent") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);   /* Kills resend-unspent-quiet */
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == 0);   /* nothing is sent by the report itself: at the next tip */
    s = RS_N;
    /* Kills resend-unspent-off and resend-unspent-keep */
    CHECK(bk_tip(&h, 1002) == BK_RUNGS && rs_sent(s, R[0], 0) == BK_RUNGS);
    CHECK(bk_tip(&h, 1003) == BK_RUNGS);          /* ... and at every tip after it */
    /* every depth below the burial: rested, taken back, sent again */
    for (uint32_t d = 1; d < CHP_BURY; d++) {
        bk_spent(&h, R[0], 0, own, d);
        CHECK(bk_tip(&h, 1010 + 2 * d) == 0);
        rs_unspent(&h, R[0], 0, own);
        CHECK(bk_tip(&h, 1011 + 2 * d) == BK_RUNGS);
    }
    /* a report that names another transaction as the one that left still returns the penalty to the tips
     * (D-resend-2: sending more is the safe side) */
    bk_spent(&h, R[0], 0, own, 2);
    rs_unspent(&h, R[0], 0, S);
    CHECK(bk_tip(&h, 1030) == BK_RUNGS);
    /* the confirmation withdrawn by a spend report at 0 (as before this change) */
    bk_spent(&h, R[0], 0, own, 2);
    bk_spent(&h, R[0], 0, own, 0);
    CHECK(bk_tip(&h, 1031) == BK_RUNGS);
    /* final at the burial depth: over, its watch freed; a later "unspent" finds nothing to send */
    m = bk_spent(&h, R[0], 0, own, CHP_BURY);
    CHECK(h_said(&h, m, "chan-penalty-done") && h_said(&h, m, "by=penalty") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R[0], 0) == 1);
    m = rs_unspent(&h, R[0], 0, own);
    CHECK(!h_said(&h, m, "chan-penalty-unspent") && bk_tip(&h, 1032) == 0 && k->n_breach == 1);
    ix_free(&h);

    /* 2. only the outpoint named: two breaches' to_local penalties rest, one is reorganised out; then a second
     * stage. R1 carries a payment: its output 2, taken by the host's HTLC transaction H1 */
    bk_node(&h, 2, 0, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    bk_spent(&h, id, 0, R[0], 0);
    bk_spent(&h, id, 0, R[1], 1);
    bk_spent(&h, R[0], 0, own, 1);
    bk_pen_txid(R[1], 0, 0, 1, t);
    bk_spent(&h, R[1], 0, t, 1);
    s = RS_N;
    CHECK(bk_tip(&h, 1001) == 1 && rs_sent(s, R[1], 2) == 1);   /* R1's payment rung alone */
    m = rs_unspent(&h, R[1], 0, t);
    s = RS_N;
    /* Kills resend-unspent-any-txid and resend-unspent-funding-any (R0's still rests) */
    CHECK(bk_tip(&h, 1002) == BK_RUNGS + 1 && rs_sent(s, R[1], 0) == BK_RUNGS && rs_sent(s, R[0], 0) == 0);
    bk_spent(&h, R[1], 0, t, 1);
    /* another WATCHED output of the same transaction reported unspent (R1's payment output; the node passes
     * on no report for an outpoint nobody watches): not the to_local penalty's input, which stays at rest */
    rs_unspent(&h, R[1], 2, t);
    CHECK(bk_tip(&h, 1003) == 1);     /* Kills resend-unspent-any-vout */
    /* the channel output itself reported unspent (the revoked commitment left the chain and the mempools): the
     * breach stays recorded, nothing is unwatched; no commitment is in the chain, so no penalty has a
     * confirmation: BOTH to_local ladders that rested are sent again, with this one report (review of #427,
     * b-1). Kills resend-unspent-funding-off and resend-unspent-funding-keep */
    m = rs_unspent(&h, id, 0, R[1]);
    CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_breach == 2);
    CHECK(h_said(&h, m, "chan-penalty-unspent") && h_count(&h, m, GZ_ACTION_BROADCAST) == 0);
    s = RS_N;
    CHECK(bk_tip(&h, 1004) == 2 * BK_RUNGS + 1 && rs_sent(s, R[0], 0) == BK_RUNGS && rs_sent(s, R[1], 0) == BK_RUNGS);
    /* said once: a second report finds nothing at rest. Kills resend-unspent-always and resend-unspent-funding-all */
    m = rs_unspent(&h, id, 0, R[1]);
    CHECK(!h_said(&h, m, "chan-penalty-unspent") && bk_tip(&h, 1004) == 2 * BK_RUNGS + 1);
    /* the commitment back one deep and both penalties confirmed again: at rest */
    bk_spent(&h, id, 0, R[1], 1);
    bk_spent(&h, R[0], 0, own, 1);
    bk_spent(&h, R[1], 0, t, 1);
    CHECK(bk_tip(&h, 1004) == 1);
    /* the second stage: its ladder rests on its own rung, the HTLC output reported unspent: sent again */
    bk_spent(&h, R[1], 2, H1, 1);
    s = RS_N;
    CHECK(bk_tip(&h, 1005) == BK_RUNGS + 1 && rs_sent(s, H1, 0) == BK_RUNGS);
    bk_pen_txid(H1, 0, 2, 0, t);
    bk_spent(&h, H1, 0, t, 3);
    CHECK(bk_tip(&h, 1006) == 1);
    rs_unspent(&h, H1, 0, t);
    s = RS_N;
    CHECK(bk_tip(&h, 1007) == BK_RUNGS + 1 && rs_sent(s, H1, 0) == BK_RUNGS);
    /* a start while a penalty rests: the confirmations are not kept, everything is sent at the next tip */
    CHECK(bk_again(&h) == GZ_OK);
    h.on_action = rs_on_action;
    CHECK(bk_tip(&h, 1008) == 2 * BK_RUNGS + 1);
    ix_free(&h);

    /* 3. a host's channel, and a member's with no breach, take the report and do nothing */
    {
        uint8_t A[32];
        memset(A, 0x41, 32);
        ix_node(&h, 1, 16);
        ix_open(&h, 1, 0x31, 6, A, NULL, id);
        CHECK(ix_start(&h) == GZ_OK);
        m = rs_unspent(&h, id, 0, X);
        CHECK(!h_said(&h, m, "chan-penalty-unspent") && h_count(&h, m, GZ_ACTION_BROADCAST) == 0);
        ix_free(&h);
        bk_node(&h, 2, 0, id);
        m = rs_unspent(&h, R[0], 0, X);
        CHECK(!h_said(&h, m, "chan-penalty-unspent") && bk_tip(&h, 1001) == 0);
        /* one report serves both: what the member is shown follows it too (the spender held, no revoked one, is
         * cleared when it left). Kills resend-unspent-view-off */
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, X, 1);
        CHECK(k->lv.sp != GZ_LV_SP_NONE);
        rs_unspent(&h, id, 0, X);
        CHECK(k->lv.sp == GZ_LV_SP_NONE);
        ix_free(&h);
    }

    /* ---- M-1 and the room (rule 8): every recorded breach and the confirmed one have their full complement ---- */
    /* 4. four unconfirmed revoked commitments, each with the most payments: R0, R2, R1 in that order (so the
     * order recorded is not the penalty file's), a second stage of R0, then R3. On main the fourth found the
     * set and the slots full (GZ_CH_MAX_PENALTY, sized for one commitment). Here all four are served in full,
     * R3 CONFIRMS and takes nothing from anyone, and with every second stage of all four the set holds
     * CHP_BREACHES whole commitments at once */
    {
        uint8_t H00[32];
        rs_htx(0, 0, H00);
        bk_node(&h, CHP_BREACHES, P, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, R[0], 0);
        bk_spent(&h, id, 0, R[2], 0);
        bk_spent(&h, id, 0, R[1], 0);
        bk_spent(&h, R[0], 2, H00, 1);
        m = bk_spent(&h, id, 0, R[3], 0);
        /* on main the fourth found the set and the slots of one commitment full */
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && !h_said(&h, m, "chan-unconfirmed-evicted"));
        s = RS_N;
        CHECK(bk_tip(&h, 1001) == CHP_BREACHES * first + BK_RUNGS && rs_sent(s, H00, 0) == BK_RUNGS);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == first + (n == 0 ? BK_RUNGS : 0));
        m = bk_spent(&h, id, 0, R[3], 1);
        CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
        /* Kills resend-evict-always (with room nothing gives way and nothing is said) */
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && !h_said(&h, m, "chan-unconfirmed-evicted"));
        s = RS_N;
        CHECK(bk_tip(&h, 1002) == CHP_BREACHES * first + BK_RUNGS);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == first + (n == 0 ? BK_RUNGS : 0));
        /* an unconfirmed one named again, a made-up spender two deep: nothing moves */
        m = bk_spent(&h, id, 0, R[1], 0);
        CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && !h_said(&h, m, "chan-retry-full") &&
              !h_said(&h, m, "chan-watch-cap") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
        bk_spent(&h, id, 0, X, 2);
        CHECK(bk_tip(&h, 1003) == CHP_BREACHES * first + BK_RUNGS);
        /* the host's HTLC transactions take every payment output of every one: the second-stage ladders */
        for (uint32_t n = 0; n < CHP_BREACHES; n++)
            for (uint32_t hh = n == 0 ? 1 : 0; hh < P; hh++) {
                rs_htx(n, hh, t);
                m = bk_spent(&h, R[n], 2 + hh, t, 1);
                CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && !h_said(&h, m, "chan-retry-full") &&
                      !h_said(&h, m, "chan-watch-cap") && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, t, 0) >= 1);
                CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
            }
        s = RS_N;
        CHECK(bk_tip(&h, 1004) == CHP_BREACHES * GZ_CH_MAX_PENALTY && k->n_retry == CHP_BREACHES * GZ_CH_MAX_PENALTY);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) {
            CHECK(rs_sent(s, R[n], 0) == BK_RUNGS && rs_of(s, n, P) == GZ_CH_MAX_PENALTY);
            for (uint32_t hh = 0; hh < P; hh++) {
                rs_htx(n, hh, t);
                CHECK(rs_sent(s, R[n], 2 + hh) == 1 && rs_sent(s, t, 0) == BK_RUNGS);
            }
        }
        CHECK(k->n_breach == CHP_BREACHES && bk_recorded(&h, rec) == (int)(CHP_BREACHES * 32));   /* none dropped */
        /* the confirmed breach back at 0 confirmations, the channel output reported unspent, an unconfirmed one
         * again: weaker reports, nothing moves */
        bk_spent(&h, id, 0, R[3], 0);
        m = rs_unspent(&h, id, 0, R[3]);
        CHECK(!h_said(&h, m, "chan-penalty-unspent"));   /* nothing rested */
        bk_spent(&h, id, 0, R[0], 0);
        CHECK(bk_tip(&h, 1005) == CHP_BREACHES * GZ_CH_MAX_PENALTY);
        /* a start: every breach comes back with its first stage (the chain's answers bring the second stages),
         * none finds the set or the slots full */
        m = h_mark(&h);
        CHECK(bk_again(&h) == GZ_OK);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && k->n_retry == CHP_BREACHES * first);
        s = RS_N;
        CHECK(bk_tip(&h, 1008) == CHP_BREACHES * first);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == first);
        m = bk_spent(&h, id, 0, R[3], 2);
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
        CHECK(bk_tip(&h, 1009) == CHP_BREACHES * first);
        /* another spender final: every breach goes, and the one that was confirmed holds nothing over from
         * it. Kills resend-lead-final-keeps */
        m = bk_spent(&h, id, 0, X, CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 0 && k->n_retry == 0 && !k->have_lead);
        bk_spent(&h, id, 0, R[0], 0);
        bk_spent(&h, id, 0, R[2], 0);
        bk_spent(&h, id, 0, R[1], 0);
        bk_spent(&h, id, 0, R[3], 0);
        CHECK(bk_tip(&h, 1010) == CHP_BREACHES * first);
        /* ... and final itself it is the one kept (as before) */
        m = bk_spent(&h, id, 0, R[3], CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && k->n_retry == first && bk_tip(&h, 1011) == first);
        ix_free(&h);
    }

    /* 5. more revoked commitments than the channel records (CHP_BREACHES), the one over CONFIRMED: R0 to R3
     * unconfirmed take every place, then R4 one deep. It takes no place from one recorded (said, as before)
     * and is answered in full all the same: sent at every tip, its outputs watched, its second stage too */
    bk_node(&h, CHP_BREACHES + 1, 0, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    for (uint32_t n = 0; n < CHP_BREACHES; n++) bk_spent(&h, id, 0, R[n], 0);
    CHECK(bk_tip(&h, 1001) == CHP_BREACHES * BK_RUNGS + 1);
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], 1);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS + 1 && h_said(&h, m, "chan-breach-full"));
    CHECK(k->n_breach == CHP_BREACHES && bk_recorded(&h, rec) == (int)(CHP_BREACHES * 32) &&
          memcmp(rec, R, CHP_BREACHES * 32) == 0);
    /* Kills resend-lead-untracked, resend-lead-never and resend-lead-depth */
    CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 0) >= 1 &&
          bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 2) >= 1);
    CHECK(!h_said(&h, m, "chan-unconfirmed-evicted"));   /* room for all: nothing gives way. Kills resend-evict-always */
    s = RS_N;
    CHECK(bk_tip(&h, 1002) == (CHP_BREACHES + 1) * BK_RUNGS + 2);
    CHECK(rs_sent(s, R[CHP_BREACHES], 0) == BK_RUNGS && rs_sent(s, R[CHP_BREACHES], 2) == 1);
    rs_htx(CHP_BREACHES, 0, t);
    m = bk_spent(&h, R[CHP_BREACHES], 2, t, 1);
    s = RS_N;
    CHECK(bk_tip(&h, 1003) == (CHP_BREACHES + 2) * BK_RUNGS + 2 && rs_sent(s, t, 0) == BK_RUNGS);
    /* a made-up spender two deep is no revoked commitment and takes the mark from nobody; then its confirmation
     * withdrawn (back in the mempools): still the confirmed one, its watches asked, answered at every tip.
     * Kills resend-lead-any-spender */
    bk_spent(&h, id, 0, X, 2);
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], 0);
    CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 0) >= 1 && k->have_lead && memcmp(k->lead, R[CHP_BREACHES], 32) == 0);
    CHECK(bk_tip(&h, 1004) == (CHP_BREACHES + 2) * BK_RUNGS + 2);
    /* a start: the journal names the four recorded; the chain's answer on the channel output brings R4 back */
    CHECK(bk_again(&h) == GZ_OK);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    CHECK(bk_tip(&h, 1005) == CHP_BREACHES * BK_RUNGS + 1);
    bk_spent(&h, id, 0, R[CHP_BREACHES], 2);
    s = RS_N;
    CHECK(bk_tip(&h, 1006) == (CHP_BREACHES + 1) * BK_RUNGS + 2 && rs_sent(s, R[CHP_BREACHES], 0) == BK_RUNGS);
    /* another spender final: everything goes, the confirmed one too, and it holds no priority afterwards:
     * named again unconfirmed behind four others it is the one over, as any other.
     * Kills resend-lead-final-keeps and resend-lead-tracked-stale */
    m = bk_spent(&h, id, 0, X, CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 0 && k->n_retry == 0 && bk_tip(&h, 1007) == 0);
    for (uint32_t n = 0; n < CHP_BREACHES; n++) bk_spent(&h, id, 0, R[n], 0);
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], 0);
    CHECK(h_said(&h, m, "chan-breach-full") && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 0) == 0);
    s = RS_N;
    CHECK(bk_tip(&h, 1008) == CHP_BREACHES * BK_RUNGS + 1 && rs_sent(s, R[CHP_BREACHES], 0) == 0);
    /* ... and final itself it is the one recorded (as before) */
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && memcmp(k->breach[0], R[CHP_BREACHES], 32) == 0);
    CHECK(bk_tip(&h, 1009) == BK_RUNGS + 1);
    ix_free(&h);
    /* ... the one over UNCONFIRMED, while another breach is the confirmed one: answered once and said, as
     * before. Kills resend-lead-tracked-any */
    bk_node(&h, CHP_BREACHES + 1, 0, id);
    h.on_action = rs_on_action;
    bk_spent(&h, id, 0, R[0], 1);
    for (uint32_t n = 1; n < CHP_BREACHES; n++) bk_spent(&h, id, 0, R[n], 0);
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], 0);
    CHECK(h_said(&h, m, "chan-breach-full") && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[CHP_BREACHES], 0) == 0);
    s = RS_N;
    CHECK(bk_tip(&h, 1001) == CHP_BREACHES * BK_RUNGS + 1 && rs_sent(s, R[CHP_BREACHES], 0) == 0);
    ix_free(&h);

    /* 5b. AT THE BOUND (D-resend-14; HH-25): the table full of four unconfirmed revoked commitments, each with
     * the most payments and every second stage, and the FIFTH one deep with every second stage of its own. The
     * set (CHP_RESENDS) and the slots hold all five in full: the confirmed fifth has its room without taking
     * any, and every recorded breach keeps all 44 at every tip (main: the four share 44 and the fifth has none) */
    bk_node(&h, CHP_BREACHES + 1, P, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    for (uint32_t n = 0; n < CHP_BREACHES; n++) {
        bk_spent(&h, id, 0, R[n], 0);
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(n, hh, t);
            bk_spent(&h, R[n], 2 + hh, t, 0);
        }
    }
    CHECK(bk_tip(&h, 1001) == CHP_BREACHES * GZ_CH_MAX_PENALTY);
    m = bk_spent(&h, id, 0, R[CHP_BREACHES], 1);
    for (uint32_t hh = 0; hh < P; hh++) {
        rs_htx(CHP_BREACHES, hh, t);
        bk_spent(&h, R[CHP_BREACHES], 2 + hh, t, 1);
    }
    CHECK(h_said(&h, m, "chan-breach-full") && !h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") &&
          !h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
    CHECK(k->n_retry == CHP_RESENDS && CHP_RESENDS == (CHP_BREACHES + 1) * GZ_CH_MAX_PENALTY);
    for (uint32_t tip = 1002; tip < 1005; tip++) {
        s = RS_N;
        CHECK(bk_tip(&h, tip) == CHP_RESENDS);
        for (uint32_t n = 0; n <= CHP_BREACHES; n++) CHECK(rs_sent(s, R[n], 0) == BK_RUNGS && rs_of(s, n, P) == GZ_CH_MAX_PENALTY);
    }
    {   /* every slot a commitment needs is taken and none is over: the channel output's and 17 for each of five */
        uint32_t used = 0;
        for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) used += k->watch_used[i];
        CHECK(used == 1 + (CHP_BREACHES + 1) * CHP_BREACH_WATCHES && CHP_CH_WATCHES == used + CHP_LWC_MAX);
    }
    /* a recorded one reported confirmed instead (a reorganisation): nothing gives way, the fifth's stay while
     * nobody needs their room; the channel output unspent: the same */
    m = bk_spent(&h, id, 0, R[0], 1);
    CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
    rs_unspent(&h, id, 0, R[0]);
    CHECK(bk_tip(&h, 1005) == CHP_RESENDS && k->n_breach == CHP_BREACHES);
    ix_free(&h);

    /* 5c. places give way only when none is free. R0 to R3 unconfirmed, R4 one deep (over the table), then R1
     * reported confirmed: R4 is neither recorded nor confirmed now, and a second stage of R1 comes while the
     * set has room: R4's twelve stay. Kills resend-room-not-full */
    bk_node(&h, CHP_BREACHES + 1, P, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    for (uint32_t n = 0; n < CHP_BREACHES; n++) bk_spent(&h, id, 0, R[n], 0);
    bk_spent(&h, id, 0, R[CHP_BREACHES], 1);
    bk_spent(&h, id, 0, R[1], 1);
    m = bk_spent(&h, R[1], 2, H1, 1);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && !h_said(&h, m, "chan-unconfirmed-evicted"));
    s = RS_N;
    CHECK(bk_tip(&h, 1001) == (CHP_BREACHES + 1) * first + BK_RUNGS && rs_of(s, CHP_BREACHES, P) == first &&
          rs_of(s, 1, P) == first + BK_RUNGS);
    ix_free(&h);

    /* 6. with a locked-watcher claim and a breach the penalty file lost. The journal names a breach the file
     * does not hold (it keeps its place: chan-breach-lost), and a claim of the locked watcher waits on R1's last
     * payment output. R0, R2, R1 unconfirmed take the other places, so R3 is the one over; R3 CONFIRMS and then
     * shows every second stage: it is served in full and nothing of the recorded ones is unwatched or gives way */
    {
        gz_chpf_claim_t cl;
        uint8_t A[32], b[512], enc[GZ_CHPF_CLAIM_LEN], u[4], no = 0, on = 1, lost[32];
        size_t at = 0, m0;
        memset(A, 0x41, 32);
        memset(lost, 0x99, 32);
        memset(&cl, 0, sizeof cl);
        ix_node(&h, 0, 16);
        ix_open(&h, 1, 0x31, 6, A, NULL, id);
        for (uint32_t n = 0; n < CHP_BREACHES + 2; n++) bk_s3(&h, 2 + n, id, n, P);
        cl.kind = GZ_CHPF_CLAIM_BREACH;
        memcpy(cl.funding_txid, id, 32);
        cl.n = 1;
        memcpy(cl.spender, R[1], 32);
        bk_pen_txid(R[1], 2 + 7, 1, 0, cl.penalty_txid);
        cl.written_while_locked = 1;
        gz_chpf_claim_encode(&cl, enc);
        gz_rec_put(b, sizeof b, &at, 2, id, 32);
        gz_rec_put(b, sizeof b, &at, 4, enc, sizeof enc);
        gz_rec_put(b, sizeof b, &at, 6, &no, 1);
        h_add_batch(&h, 1, 10, 0x00050018u, b, at);
        at = 0;
        gz_put_u32(u, 0);
        gz_rec_put(b, sizeof b, &at, 2, id, 32);
        gz_rec_put(b, sizeof b, &at, 4, u, 4);
        gz_rec_put(b, sizeof b, &at, 6, &on, 1);
        gz_rec_put(b, sizeof b, &at, 11, lost, 32);
        h_add_batch(&h, 1, 11, BK_SPEND, b, at);
        m = h_mark(&h);
        CHECK(ix_start(&h) == GZ_OK);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        CHECK(h_said(&h, m, "chan-breach-lost") && k->n_breach == 1 && k->n_lwc == 1);
        bk_spent(&h, id, 0, R[0], 0);
        bk_spent(&h, id, 0, R[2], 0);
        bk_spent(&h, id, 0, R[1], 0);
        m = bk_spent(&h, id, 0, R[3], 0);
        CHECK(k->n_breach == CHP_BREACHES && h_said(&h, m, "chan-breach-full"));
        CHECK(bk_tip(&h, 1001) == 3 * first);
        m0 = m = bk_spent(&h, id, 0, R[3], 1);
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && !h_said(&h, m, "chan-unconfirmed-evicted"));
        s = RS_N;
        CHECK(bk_tip(&h, 1002) == CHP_BREACHES * first);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == first);
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(3, hh, t);
            m = bk_spent(&h, R[3], 2 + hh, t, 1);
            CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && !h_said(&h, m, "chan-retry-full") &&
                  !h_said(&h, m, "chan-watch-cap"));
        }
        s = RS_N;
        CHECK(bk_tip(&h, 1003) == 3 * first + GZ_CH_MAX_PENALTY && rs_of(s, 3, P) == GZ_CH_MAX_PENALTY);
        for (uint32_t n = 0; n < 3; n++) CHECK(rs_of(s, n, P) == first);
        CHECK(h_count(&h, m0, GZ_ACTION_UNWATCH) == 0 && !h_said(&h, m0, "chan-unconfirmed-evicted"));
        CHECK(k->n_breach == CHP_BREACHES);   /* the recorded stay recorded, the lost one too. Its missing entry
                                               * at a tip kills order-tip-kept-guard */
        /* ... and with the set and the slots full while the table holds the lost one: every second stage of
         * the three recorded, R4 one deep with all of its own (R3 is neither recorded nor confirmed now), then
         * R5 one deep with all of its own. R3 and R4 are both neither recorded nor confirmed: the places taken
         * last, R4's, give way; the lost breach, which has no entry to look into, is passed over.
         * Kills resend-held-pen-guard and resend-held-watch-guard */
        for (uint32_t n = 0; n < 3; n++)
            for (uint32_t hh = 0; hh < P; hh++) {
                rs_htx(n, hh, t);
                bk_spent(&h, R[n], 2 + hh, t, 0);
            }
        for (uint32_t n = CHP_BREACHES; n < CHP_BREACHES + 2; n++) {
            m = bk_spent(&h, id, 0, R[n], 1);
            for (uint32_t hh = 0; hh < P; hh++) {
                rs_htx(n, hh, t);
                bk_spent(&h, R[n], 2 + hh, t, 1);
            }
            CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
            CHECK(h_said(&h, m, "chan-unconfirmed-evicted") == (n == CHP_BREACHES + 1));
        }
        s = RS_N;
        CHECK(bk_tip(&h, 1004) == CHP_RESENDS);
        CHECK(rs_of(s, 3, P) == GZ_CH_MAX_PENALTY && rs_of(s, CHP_BREACHES, P) == 0 &&
              rs_of(s, CHP_BREACHES + 1, P) == GZ_CH_MAX_PENALTY);
        for (uint32_t n = 0; n < 3; n++) CHECK(rs_of(s, n, P) == GZ_CH_MAX_PENALTY);
        CHECK(bk_acts(&h, m0, GZ_ACTION_UNWATCH, R[1], 2 + 7) == 0 && bk_acts(&h, m0, GZ_ACTION_UNWATCH, id, 0) == 0);
        ix_free(&h);
    }

    /* ---- the review round of #427 ---- */
    /* 7. (b-1, the reviewer's probe) the revoked commitment ITSELF leaves the chain while the member's penalty
     * rests one deep: ONE report, the channel output unspent, and the penalty is sent at every tip, also after
     * the commitment is back, until its own confirmation is told again. And (b-2) a watch asked again makes the
     * chain view forget what it told: the penalty rests on nothing told before the request */
    bk_node(&h, 2, 0, id);
    h.on_action = rs_on_action;
    k = &h.n->chp->ch[0];
    bk_pen_txid(R[0], 0, 0, 0, own);
    bk_spent(&h, id, 0, R[0], 1);
    bk_spent(&h, R[0], 0, own, 1);
    CHECK(bk_tip(&h, 1001) == 0);
    m = rs_unspent(&h, id, 0, R[0]);
    CHECK(h_said(&h, m, "chan-penalty-unspent") && h_count(&h, m, GZ_ACTION_BROADCAST) == 0 && k->n_breach == 1);
    s = RS_N;
    CHECK(bk_tip(&h, 1002) == BK_RUNGS && rs_sent(s, R[0], 0) == BK_RUNGS);
    m = bk_spent(&h, id, 0, R[0], 1);
    CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
    CHECK(bk_tip(&h, 1003) == BK_RUNGS && bk_tip(&h, 1004) == BK_RUNGS);
    bk_spent(&h, R[0], 0, own, 1);
    CHECK(bk_tip(&h, 1005) == 0);
    /* b-2: the commitment's next depth report asks the watch on the penalty's input again; whatever the view
     * told before is void until it answers. Kills resend-asked-rest and resend-asked-off */
    m = bk_spent(&h, id, 0, R[0], 2);
    CHECK(bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[0], 0) >= 1);
    CHECK(bk_tip(&h, 1006) == BK_RUNGS);
    bk_spent(&h, R[0], 0, own, 2);
    CHECK(bk_tip(&h, 1007) == 0);
    ix_free(&h);

    /* 8. (a-1, the reviewer's probe A) a reorganisation to ANOTHER revoked commitment and back. R0 one deep with
     * all its second stages, its to_local penalty one deep (at rest); R1 one deep with all of its: it has its
     * 44 and R0 keeps every place (on main R1 has none; on the head before this round R0's 44 gave way). The
     * chain returns to R0: at every tip the member sends R0's 44 (main: 40, the to_local penalty at rest there) */
    {
        uint8_t H0[GZ_CH_MAX_PENDING][32], H1x[GZ_CH_MAX_PENDING][32];
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(0, hh, H0[hh]);
            rs_htx(1, hh, H1x[hh]);
        }
        RS_N = 0;
        bk_node(&h, CHP_BREACHES + 2, P, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        bk_pen_txid(R[0], 0, 0, 0, own);
        bk_spent(&h, id, 0, R[0], 1);
        for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[0], 2 + hh, H0[hh], 1);
        bk_spent(&h, R[0], 0, own, 1);   /* its to_local penalty one deep: at rest (on main too) */
        CHECK(bk_tip(&h, 1001) == GZ_CH_MAX_PENALTY - BK_RUNGS);
        m = bk_spent(&h, id, 0, R[1], 1);
        CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
        for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[1], 2 + hh, H1x[hh], 1);
        s = RS_N;
        CHECK(bk_tip(&h, 1002) == 2 * GZ_CH_MAX_PENALTY - BK_RUNGS && rs_of(s, 1, P) == GZ_CH_MAX_PENALTY &&
              rs_of(s, 0, P) == GZ_CH_MAX_PENALTY - BK_RUNGS);
        /* the chain returns to R0 */
        m = bk_spent(&h, id, 0, R[0], 1);
        CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && !h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
        CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 &&
              k->n_retry == 2 * GZ_CH_MAX_PENALTY);
        /* three tips, the chain view silent on every watch: all 44 of R0's at each (main: 40, its to_local
         * penalty still at rest there; here that rest is void until the view answers the request) */
        for (uint32_t tip = 1003; tip < 1006; tip++) {
            s = RS_N;
            CHECK(bk_tip(&h, tip) == 2 * GZ_CH_MAX_PENALTY && rs_sent(s, R[0], 0) == BK_RUNGS && rs_of(s, 0, P) == GZ_CH_MAX_PENALTY);
            for (uint32_t hh = 0; hh < P; hh++) CHECK(rs_sent(s, R[0], 2 + hh) == 1 && rs_sent(s, H0[hh], 0) == BK_RUNGS);
        }
        /* the answers arrive: the to_local penalty rests again, the second stages stay as they are */
        bk_spent(&h, R[0], 0, own, 1);
        for (uint32_t hh = 0; hh < P; hh++) {
            m = bk_spent(&h, R[0], 2 + hh, H0[hh], 1);
            CHECK(!h_said(&h, m, "chan-retry-full"));
        }
        s = RS_N;
        CHECK(bk_tip(&h, 1006) == 2 * GZ_CH_MAX_PENALTY - BK_RUNGS && rs_sent(s, R[0], 0) == 0 &&
              rs_of(s, 0, P) == GZ_CH_MAX_PENALTY - BK_RUNGS);
        /* R0 FINAL (six deep): R1 is dropped (#423's rule, unchanged) and R0, the one kept, has all 44 */
        m = bk_spent(&h, id, 0, R[0], CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && k->n_retry == GZ_CH_MAX_PENALTY);
        s = RS_N;
        CHECK(bk_tip(&h, 1009) == GZ_CH_MAX_PENALTY && rs_of(s, 0, P) == GZ_CH_MAX_PENALTY && rs_of(s, 1, P) == 0);
        ix_free(&h);

        /* ... R2 named unconfirmed while R0, confirmed, has its 44, and a second stage of R2: both have room
         * (before this round both found the set full and were owed) */
        {
            uint8_t H2[32];
            rs_htx(2, 0, H2);
            bk_node(&h, CHP_BREACHES + 2, P, id);
            h.on_action = rs_on_action;
            k = &h.n->chp->ch[0];
            bk_spent(&h, id, 0, R[0], 1);
            for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[0], 2 + hh, H0[hh], 1);
            m = bk_spent(&h, id, 0, R[2], 0);
            CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
            m = bk_spent(&h, R[2], 2, H2, 0);
            CHECK(!h_said(&h, m, "chan-retry-full") && h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
            s = RS_N;
            CHECK(bk_tip(&h, 1007) == GZ_CH_MAX_PENALTY + first + BK_RUNGS && rs_of(s, 2, P) == first + BK_RUNGS &&
                  rs_of(s, 0, P) == GZ_CH_MAX_PENALTY);
            ix_free(&h);
        }

        /* ---- the second review round of #427 (rev427d Finding 1, rev427c Finding 1): per tip, main's count or more ---- */
        /* 9. (rev427d, probe A2) part 8's reorganisation, the return seen first as "the channel output unspent"
         * and then R0 with no confirmation. While R0 is unconfirmed: R0's 44 at every tip (main: 40; the head
         * before this round: none, R1 held the set) */
        RS_N = 0;
        bk_node(&h, CHP_BREACHES + 2, P, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, R[0], 1);
        for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[0], 2 + hh, H0[hh], 1);
        bk_spent(&h, R[0], 0, own, 1);
        bk_spent(&h, id, 0, R[1], 1);
        for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[1], 2 + hh, H1x[hh], 1);
        m = rs_unspent(&h, id, 0, R[1]);
        CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == 0 && k->n_retry == 2 * GZ_CH_MAX_PENALTY);
        bk_spent(&h, id, 0, R[0], 0);
        for (uint32_t tip = 1001; tip < 1004; tip++) {
            s = RS_N;
            CHECK(bk_tip(&h, tip) == 2 * GZ_CH_MAX_PENALTY);
            CHECK(rs_of(s, 0, P) == GZ_CH_MAX_PENALTY && rs_sent(s, R[0], 0) == BK_RUNGS);   /* main: 40 (0/8/32) */
            CHECK(rs_of(s, 1, P) == GZ_CH_MAX_PENALTY);                                      /* main: none */
        }
        ix_free(&h);
        /* (rev427d, probe B; review a's) R0 recorded first, unconfirmed; R1 confirms with every second stage;
         * R1 leaves the chain (the channel output unspent) and R0 is in the mempools again. R0's twelve at every
         * tip (main: 12; the head before this round: none) and R1's 44 (main: 32) */
        bk_node(&h, CHP_BREACHES + 2, P, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, R[0], 0);
        bk_spent(&h, id, 0, R[1], 1);
        for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[1], 2 + hh, H1x[hh], 1);
        rs_unspent(&h, id, 0, R[1]);
        bk_spent(&h, id, 0, R[0], 0);
        for (uint32_t tip = 1001; tip < 1004; tip++) {
            s = RS_N;
            CHECK(bk_tip(&h, tip) == first + GZ_CH_MAX_PENALTY);
            CHECK(rs_of(s, 0, P) == first && rs_sent(s, R[0], 0) == BK_RUNGS);   /* main: 12 (4/8/0) */
            CHECK(rs_of(s, 1, P) == GZ_CH_MAX_PENALTY);                          /* main: 32 (4/8/20) */
        }
        ix_free(&h);
        /* (rev427d, probe F) the table full of four unconfirmed, the FIFTH one deep with every second stage,
         * then the channel output unspent, then R1 with no confirmation: each of the four recorded has its
         * twelve at every tip (main: 44 between the four, 12/12/12/8; the head before this round: none) and
         * the fifth its 44 (main: none) */
        bk_node(&h, CHP_BREACHES + 2, P, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        for (uint32_t n = 0; n < CHP_BREACHES; n++) bk_spent(&h, id, 0, R[n], 0);
        bk_spent(&h, id, 0, R[CHP_BREACHES], 1);
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(CHP_BREACHES, hh, t);
            bk_spent(&h, R[CHP_BREACHES], 2 + hh, t, 1);
        }
        for (uint32_t step = 0; step < 3; step++) {
            if (step == 1) rs_unspent(&h, id, 0, R[CHP_BREACHES]);
            if (step == 2) bk_spent(&h, id, 0, R[1], 0);
            for (uint32_t tip = 0; tip < 2; tip++) {
                s = RS_N;
                CHECK(bk_tip(&h, 1001 + 2 * step + tip) == CHP_BREACHES * first + GZ_CH_MAX_PENALTY);
                for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == first);   /* main: 12, 12, 12, 8 */
                CHECK(rs_of(s, CHP_BREACHES, P) == GZ_CH_MAX_PENALTY);                         /* main: none */
            }
        }
        CHECK(k->n_breach == CHP_BREACHES);
        ix_free(&h);

        /* 10. (rev427c, probe E; rev427d's E) R0 recorded, one deep, with its 8 second stages; the chain goes
         * to R1 (agreed, one deep, with its second stages); it returns to R0, but the sources no longer agree
         * on the spender: R0 is told by ONE source only (#415). R0's 44 at every tip throughout (main: 44; the
         * head before this round: none at any tip until an agreed confirmed report), and the one-source
         * reports change nothing: no entry, no slot, no record */
        {
            size_t batches;
            RS_N = 0;
            bk_node(&h, CHP_BREACHES + 2, P, id);
            h.on_action = rs_on_action;
            k = &h.n->chp->ch[0];
            bk_spent(&h, id, 0, R[0], 1);
            for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[0], 2 + hh, H0[hh], 1);
            s = RS_N;
            CHECK(bk_tip(&h, 1001) == GZ_CH_MAX_PENALTY && rs_of(s, 0, P) == GZ_CH_MAX_PENALTY);
            bk_spent(&h, id, 0, R[1], 1);
            for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[1], 2 + hh, H1x[hh], 1);
            s = RS_N;
            CHECK(bk_tip(&h, 1002) == 2 * GZ_CH_MAX_PENALTY && rs_of(s, 0, P) == GZ_CH_MAX_PENALTY);   /* main: 44 */
            batches = h.n_batches;
            for (uint32_t tip = 1003; tip < 1006; tip++) {
                m = bk_one_source(&h, id, 0, R[0], 3);
                CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && h_said(&h, m, "chan-penalty-one-source"));
                CHECK(h_count(&h, m, GZ_ACTION_WATCH_OUTPOINT) == 0 && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 &&
                      k->n_retry == 2 * GZ_CH_MAX_PENALTY && h.n_batches == batches);
                s = RS_N;
                CHECK(bk_tip(&h, tip) == 2 * GZ_CH_MAX_PENALTY);
                CHECK(rs_of(s, 0, P) == GZ_CH_MAX_PENALTY && rs_sent(s, R[0], 0) == BK_RUNGS);   /* main: 44 (4/8/32) */
                for (uint32_t hh = 0; hh < P; hh++) CHECK(rs_sent(s, R[0], 2 + hh) == 1 && rs_sent(s, H0[hh], 0) == BK_RUNGS);
            }
            ix_free(&h);
            /* (rev427c, probe E2) R0 named unconfirmed first, R1 confirmed with its second stages, R1 out, R0
             * told by one source: R0's twelve at every tip (main: 12; the head before this round: none) */
            bk_node(&h, CHP_BREACHES + 2, P, id);
            h.on_action = rs_on_action;
            k = &h.n->chp->ch[0];
            bk_spent(&h, id, 0, R[0], 0);
            bk_spent(&h, id, 0, R[1], 1);
            for (uint32_t hh = 0; hh < P; hh++) bk_spent(&h, R[1], 2 + hh, H1x[hh], 1);
            rs_unspent(&h, id, 0, R[1]);
            for (uint32_t tip = 1001; tip < 1004; tip++) {
                m = bk_one_source(&h, id, 0, R[0], 0);
                CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first);
                s = RS_N;
                CHECK(bk_tip(&h, tip) == first + GZ_CH_MAX_PENALTY && rs_of(s, 0, P) == first);   /* main: 12 */
            }
            ix_free(&h);
        }
    }

    /* 11. A SIXTH (D-resend-15). The table full of four unconfirmed with every second stage; the fifth, R4, one
     * deep with seven of its second stages; R3's last second stage is seen after R4's (so a recorded breach's
     * penalties and slot are the last taken): the set is full. Two claims of the locked watcher wait: on one of
     * R4's second-stage inputs and on the to_local of a commitment never reported (a slot of the claims' share).
     * R5, unconfirmed: answered at its report and said, as any one over the table. R5 CONFIRMED (a
     * reorganisation, or a source that lies): it is the confirmed one, R4 is neither recorded nor confirmed any
     * more, and R4's places give way to it; never a recorded breach's, never the channel output's slot, never a
     * slot a claim waits on (C486) */
    {
        gz_chpf_claim_t cl;
        uint8_t A[32], b[512], enc[GZ_CHPF_CLAIM_LEN], no = 0, H4[GZ_CH_MAX_PENDING][32], H5[GZ_CH_MAX_PENDING][32], R6[32];
        const uint32_t r4 = CHP_BREACHES, r5 = CHP_BREACHES + 1;
        RS_N = 0;
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(r4, hh, H4[hh]);
            rs_htx(r5, hh, H5[hh]);
        }
        bk_commit(CHP_BREACHES + 2, R6, NULL);
        memset(A, 0x41, 32);
        ix_node(&h, 0, 16);
        ix_open(&h, 1, 0x31, 6, A, NULL, id);
        for (uint32_t n = 0; n < CHP_BREACHES + 3; n++) bk_s3(&h, 2 + n, id, n, P);
        for (uint32_t c = 0; c < 2; c++) {
            size_t at = 0;
            memset(&cl, 0, sizeof cl);
            cl.kind = GZ_CHPF_CLAIM_BREACH;
            memcpy(cl.funding_txid, id, 32);
            cl.n = c == 0 ? r4 : CHP_BREACHES + 2;
            memcpy(cl.spender, c == 0 ? R[r4] : R6, 32);
            if (c == 0) bk_pen_txid(H4[0], 0, 2, 0, cl.penalty_txid);
            else bk_pen_txid(R6, 0, 0, 0, cl.penalty_txid);
            cl.written_while_locked = 1;
            gz_chpf_claim_encode(&cl, enc);
            gz_rec_put(b, sizeof b, &at, 2, id, 32);
            gz_rec_put(b, sizeof b, &at, 4, enc, sizeof enc);
            gz_rec_put(b, sizeof b, &at, 6, &no, 1);
            h_add_batch(&h, 1, 10 + c, 0x00050018u, b, at);
        }
        CHECK(ix_start(&h) == GZ_OK);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        CHECK(k->n_lwc == 2);
        for (uint32_t n = 0; n <= CHP_BREACHES; n++) {
            bk_spent(&h, id, 0, R[n], n == r4);
            for (uint32_t hh = 0; hh < P - (n >= CHP_BREACHES - 1); hh++) {
                rs_htx(n, hh, t);
                bk_spent(&h, R[n], 2 + hh, t, n == r4);
            }
        }
        rs_htx(CHP_BREACHES - 1, P - 1, t);
        bk_spent(&h, R[CHP_BREACHES - 1], 2 + P - 1, t, 0);
        CHECK(k->n_retry == CHP_RESENDS - BK_RUNGS && bk_tip(&h, 1001) == CHP_RESENDS - BK_RUNGS);
        {
            uint32_t used = 0;
            for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) used += k->watch_used[i];
            CHECK(used == CHP_CH_WATCHES - CHP_BREACH_WATCHES + 1);   /* one slot short of a fifth commitment's 17 */
        }
        /* the sixth UNCONFIRMED: sent at its report, said, no place, no watch; nothing gives way to it.
         * Kills resend-lead-tracked-any and resend-lead-unconfirmed */
        m = bk_spent(&h, id, 0, R[r5], 0);
        CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && h_said(&h, m, "chan-breach-full") &&
              !h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0 &&
              bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[r5], 0) == 0);
        s = RS_N;
        CHECK(bk_tip(&h, 1002) == CHP_RESENDS - BK_RUNGS && rs_of(s, r5, P) == 0 && rs_of(s, r4, P) == GZ_CH_MAX_PENALTY - BK_RUNGS);
        /* the sixth CONFIRMED: four of its twelve find a place free, eight take the places of R4's last eight
         * (its second-stage ladders 6 and 5), not R3's ladder queued after them; the slots have room still.
         * Kills resend-room-off, resend-held-pen-lead, resend-held-pen-recorded, resend-victim-held,
         * resend-victim-first, resend-evict-one, resend-evict-said and resend-evict-count */
        m = bk_spent(&h, id, 0, R[r5], 1);
        CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == first && h_said(&h, m, "chan-breach-full"));
        CHECK(!h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
        CHECK(h_said(&h, m, "chan-unconfirmed-evicted") && h_said(&h, m, "resends=8 watches=0"));
        s = RS_N;
        CHECK(bk_tip(&h, 1003) == CHP_RESENDS && rs_of(s, r5, P) == first);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == GZ_CH_MAX_PENALTY);   /* the recorded: untouched */
        CHECK(rs_of(s, r4, P) == GZ_CH_MAX_PENALTY - first && rs_sent(s, R[r4], 0) == BK_RUNGS &&
              rs_sent(s, H4[4], 0) == BK_RUNGS && rs_sent(s, H4[5], 0) == 0 && rs_sent(s, H4[6], 0) == 0);
        /* a second stage of the one that gave way, seen again (its input is still watched): no room is made for
         * a commitment that is neither recorded nor confirmed, though others of its own are in the set: said,
         * sent at this report, and no more. Kills resend-room-any, fixspent-retry-bound and fixspent-retry-full-said */
        m = bk_spent(&h, R[r4], 2 + 6, H4[6], 1);
        CHECK(h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap") && h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
        CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && k->n_retry == CHP_RESENDS);
        s = RS_N;
        CHECK(bk_tip(&h, 1004) == CHP_RESENDS && rs_sent(s, H4[6], 0) == 0 && rs_of(s, r4, P) == GZ_CH_MAX_PENALTY - first);
        /* its second stages: each ladder takes four more of R4's places; the last one's input finds every slot
         * taken and takes the first of R4's that no claim waits on (its to_local's): not the channel output's
         * (the first slot of all), not the claims' two (the next), not a recorded breach's.
         * Kills resend-evict-reset, resend-wroom-off, resend-held-watch-lead, resend-held-watch-recorded,
         * resend-wroom-at, resend-wroom-unwatch, resend-wvictim-funding, resend-wvictim-held,
         * resend-wvictim-claim and resend-wroom-count */
        for (uint32_t hh = 0; hh < P; hh++) {
            m = bk_spent(&h, R[r5], 2 + hh, H5[hh], 1);
            CHECK(h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS && !h_said(&h, m, "chan-retry-full") &&
                  !h_said(&h, m, "chan-watch-cap") && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, H5[hh], 0) >= 1);
            CHECK(h_said(&h, m, hh < P - 1 ? "resends=4 watches=0" : "resends=4 watches=1"));
            CHECK(h_count(&h, m, GZ_ACTION_UNWATCH) == (hh < P - 1 ? 0u : 1u));
        }
        CHECK(bk_acts(&h, m, GZ_ACTION_UNWATCH, R[r4], 0) == 1 && bk_acts(&h, m, GZ_ACTION_UNWATCH, id, 0) == 0 &&
              bk_acts(&h, m, GZ_ACTION_UNWATCH, H4[0], 0) == 0 && bk_acts(&h, m, GZ_ACTION_UNWATCH, R6, 0) == 0);
        s = RS_N;
        CHECK(bk_tip(&h, 1005) == CHP_RESENDS && k->n_retry == CHP_RESENDS);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == GZ_CH_MAX_PENALTY);
        CHECK(rs_of(s, r5, P) == GZ_CH_MAX_PENALTY && rs_of(s, r4, P) == 0);
        CHECK(k->n_breach == CHP_BREACHES && bk_recorded(&h, rec) == (int)(CHP_BREACHES * 32) && memcmp(rec, R, CHP_BREACHES * 32) == 0);
        /* the last second stage of the one that gave way, never seen before: no place and no slot is made for
         * it: both said, sent at this report. Kills resend-wroom-any */
        m = bk_spent(&h, R[r4], 2 + P - 1, H4[P - 1], 1);
        CHECK(h_said(&h, m, "chan-retry-full") && h_said(&h, m, "chan-watch-cap") && h_count(&h, m, GZ_ACTION_BROADCAST) == BK_RUNGS);
        CHECK(!h_said(&h, m, "chan-unconfirmed-evicted") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
        s = RS_N;
        CHECK(bk_tip(&h, 1006) == CHP_RESENDS && rs_of(s, r4, P) == 0 && rs_of(s, r5, P) == GZ_CH_MAX_PENALTY);
        /* the chain back at the fifth: it is the confirmed one again; its twelve take R5's last twelve and its
         * to_local's watch the first of R5's slots, the first taken first */
        m = bk_spent(&h, id, 0, R[r4], 1);
        CHECK(h_said(&h, m, "resends=12 watches=1") && !h_said(&h, m, "chan-retry-full") && !h_said(&h, m, "chan-watch-cap"));
        /* (the slot R4's to_local gave up was taken by R5's last second-stage input: the first of R5's now) */
        CHECK(bk_acts(&h, m, GZ_ACTION_UNWATCH, H5[P - 1], 0) == 1 && h_count(&h, m, GZ_ACTION_UNWATCH) == 1);
        s = RS_N;
        CHECK(bk_tip(&h, 1007) == CHP_RESENDS && rs_of(s, r4, P) == first && rs_of(s, r5, P) == GZ_CH_MAX_PENALTY - first);
        for (uint32_t n = 0; n < CHP_BREACHES; n++) CHECK(rs_of(s, n, P) == GZ_CH_MAX_PENALTY);
        /* ... and final it is the one kept, the others dropped (#423's rule, unchanged) */
        m = bk_spent(&h, id, 0, R[r4], CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 1 && memcmp(k->breach[0], R[r4], 32) == 0);
        CHECK(k->n_retry == first && bk_tip(&h, 1008) == first);
        ix_free(&h);
    }

    /* 12. (review e of #427, nit) the locked watcher's claim asks the watch of its penalty's input again, and the
     * chain view then starts that outpoint from nothing, as at a depth report (asked_again): every rung on that
     * input is sent at the tips until the view tells its confirmation again; the payment's penalty, on another
     * input, rests on. R1 one deep, both its penalties confirmed */
    {
        gz_chpf_claim_t cl;
        uint8_t enc[GZ_CHPF_CLAIM_LEN], pay[32];
        h_arg_t a[1] = {{12, enc, sizeof enc}};
        bk_node(&h, 2, 0, id);
        h.on_action = rs_on_action;
        k = &h.n->chp->ch[0];
        bk_spent(&h, id, 0, R[1], 1);
        bk_pen_txid(R[1], 0, 0, 1, t);
        bk_pen_txid(R[1], 2, 1, 0, pay);
        bk_spent(&h, R[1], 0, t, 1);
        bk_spent(&h, R[1], 2, pay, 1);
        CHECK(bk_tip(&h, 1001) == 0);
        memset(&cl, 0, sizeof cl);
        cl.kind = GZ_CHPF_CLAIM_BREACH;
        memcpy(cl.funding_txid, id, 32);
        cl.n = 1;
        memcpy(cl.spender, R[1], 32);
        memcpy(cl.penalty_txid, t, 32);
        cl.written_while_locked = 1;
        gz_chpf_claim_encode(&cl, enc);
        m = h_mark(&h);
        CHECK(h_cmd(&h, GZ_CMD_CHAN_LOCKED_CLAIMS, a, 1) == GZ_OK);
        CHECK(h_said(&h, m, "chan-lwclaim-recorded") && bk_acts(&h, m, GZ_ACTION_WATCH_OUTPOINT, R[1], 0) == 1);
        s = RS_N;
        /* Kills resend-claim-rest and resend-claim-rest-any */
        CHECK(bk_tip(&h, 1002) == BK_RUNGS && rs_sent(s, R[1], 0) == BK_RUNGS);
        bk_spent(&h, R[1], 0, t, 2);
        CHECK(bk_tip(&h, 1003) == 0);   /* the view's answer: at rest again */
        ix_free(&h);
    }
}

/* ---- the order penalties leave in (chanpart.c on_tip; spec/channel.md 10.3b rule 9; review f of #427,
 * finding 1; THREAT-MODEL-2 HH-25b) ------------------------------------------------------------------------
 * Four channels flooded, each with four unconfirmed revoked commitments and every second stage; one more
 * commitment CONFIRMS on one of them. Asserted: the exact order and count of a tip's broadcasts, and which of
 * them are marked as sent again (all but the confirmed breach's, and none at a report), with the confirmed
 * breach on each of the four channels in turn.
 * The program's half, the last lane of its backlog (program/pchain.h, THE LAST LANE), is asserted by
 * tests/program/test_chain_real.c (scene resends) and tests/program/chain_backlog.py. */

/* Whether every broadcast in [from, to) is marked so and is of a commitment between n0 and n1. */
static int ro_all(size_t from, size_t to, uint8_t again, uint8_t n0, uint8_t n1)
{
    if (from >= to || to > RS_N) return 0;
    for (size_t i = from; i < to; i++)
        if (RS_TX[i].again != again || RS_TX[i].prev[0] < n0 || RS_TX[i].prev[0] > n1) return 0;
    return 1;
}

/* Commitment r of channel c of the four (bk_commit's number). */
#define RO_N(c, r) (8u * (c) + (r))

static void test_breach_order(void)
{
    static h_t h;
    const uint32_t P = GZ_CH_MAX_PENDING, first = BK_RUNGS + GZ_CH_MAX_PENDING, full = GZ_CH_MAX_PENALTY;
    const uint32_t kept = GZ_NODE_MAX_CHANNELS * CHP_BREACHES * GZ_CH_MAX_PENALTY;   /* 704 */
    for (uint32_t x = 0; x < GZ_NODE_MAX_CHANNELS; x++) {
        uint8_t id[GZ_NODE_MAX_CHANNELS][32], A[32], C[32], t[32], L4[32], L5[32];
        const uint8_t n4 = (uint8_t)RO_N(x, 4), n5 = (uint8_t)RO_N(x, 5);
        size_t s, m;
        ix_node(&h, 0, 16);
        for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++) {
            memset(A, (int)(0x41 + c), 32);
            ix_open(&h, 1 + c, (uint8_t)(0x31 + 2 * c), 6 + c, A, NULL, id[c]);
        }
        for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++)
            for (uint32_t r = 0; r < 6; r++) bk_s3(&h, 10 + 6 * c + r, id[c], RO_N(c, r), P);
        CHECK(ix_start(&h) == GZ_OK);
        RS_N = 0;
        h.on_action = rs_on_action;
        for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++)
            for (uint32_t r = 0; r < CHP_BREACHES; r++) {
                bk_commit(RO_N(c, r), C, NULL);
                s = RS_N;
                bk_spent(&h, id[c], 0, C, 0);
                /* a report is an answer to what a source shows: never marked. Kills order-report-marked */
                CHECK(RS_N == s + first && ro_all(s, RS_N, 0, C[0], C[0]));
                for (uint32_t hh = 0; hh < P; hh++) {
                    rs_htx(RO_N(c, r), hh, t);
                    s = RS_N;
                    bk_spent(&h, C, 2 + hh, t, 0);
                    CHECK(RS_N == s + BK_RUNGS && ro_all(s, RS_N, 0, C[0], C[0]));
                }
            }
        /* nothing confirmed: every recorded breach's, none before the others, all marked.
         * Kills order-tip-lead-guard, order-tip-kept, order-tip-kept-first and order-tip-carried */
        s = RS_N;
        CHECK(bk_tip(&h, 1001) == kept && RS_N == s + kept && ro_all(s, RS_N, 1, 0, RO_N(3, 3)));
        /* the fifth of channel x confirms: its penalties at every report of it, unmarked as any report's */
        bk_commit(RO_N(x, 4), L4, NULL);
        s = RS_N;
        bk_spent(&h, id[x], 0, L4, 1);
        CHECK(RS_N == s + first && ro_all(s, RS_N, 0, n4, n4));
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(RO_N(x, 4), hh, t);
            s = RS_N;
            bk_spent(&h, L4, 2 + hh, t, 1);
            CHECK(RS_N == s + BK_RUNGS && ro_all(s, RS_N, 0, n4, n4));
        }
        /* one source's word, of the confirmed breach or of any other: an answer too, never marked.
         * Kills order-one-source-marked */
        s = RS_N;
        bk_one_source(&h, id[x], 0, L4, 0);
        CHECK(RS_N == s + first && ro_all(s, RS_N, 0, n4, n4));
        bk_commit(RO_N(x, 1), C, NULL);
        s = RS_N;
        bk_one_source(&h, id[x], 0, C, 0);
        CHECK(RS_N == s + first && ro_all(s, RS_N, 0, C[0], C[0]));
        /* THE TIP: the confirmed breach's 44 first, on whichever channel, unmarked; then the 704 of the
         * recorded, marked. Kills order-tip-lead, order-tip-no-passes, order-tip-counted and order-tip-all-marked */
        for (uint32_t tip = 1002; tip < 1004; tip++) {
            s = RS_N;
            m = h_mark(&h);
            CHECK(bk_tip(&h, tip) == full + kept && RS_N == s + full + kept);
            CHECK(ro_all(s, s + full, 0, n4, n4));
            CHECK(ro_all(s + full, RS_N, 1, 0, RO_N(3, 3)));
            CHECK(rs_of(s, RO_N(x, 4), P) == full);
            for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++) {
                char t2[40];
                for (uint32_t r = 0; r < CHP_BREACHES; r++) CHECK(rs_of(s, RO_N(c, r), P) == full);
                snprintf(t2, sizeof t2, "sent=%u tip=%u", (unsigned)(c == x ? 5 * full : 4 * full), (unsigned)tip);
                CHECK(h_said(&h, m, t2) && ix_said_chan(&h, m, "chan-penalty-again", id[c]));
            }
        }
        /* the sixth of channel x confirms: twelve of the former fifth's places are its own now, the 32 left of
         * the former fifth (neither recorded nor confirmed) go last of all. Kills order-tip-last-pass */
        bk_commit(RO_N(x, 5), L5, NULL);
        bk_spent(&h, id[x], 0, L5, 1);
        s = RS_N;
        CHECK(bk_tip(&h, 1004) == full + kept && RS_N == s + full + kept);
        CHECK(ro_all(s, s + first, 0, n5, n5));
        CHECK(ro_all(s + first, s + first + kept, 1, 0, RO_N(3, 3)));
        CHECK(ro_all(s + first + kept, RS_N, 1, n4, n4));
        /* a recorded one confirmed: it is the first, and no longer among the recorded that follow */
        bk_commit(RO_N(x, 2), C, NULL);
        bk_spent(&h, id[x], 0, C, 1);
        s = RS_N;
        CHECK(bk_tip(&h, 1005) == full + kept && ro_all(s, s + full, 0, C[0], C[0]));
        CHECK(ro_all(s + full, s + kept, 1, 0, RO_N(3, 3)));
        CHECK(ro_all(s + kept, RS_N, 1, n4, n5));
        ix_free(&h);
    }
}

/* A member with every channel a node holds, each with `revoked` revoked host commitments (RO_N) of `payments`
 * payments, started. */
static void ro_node(h_t *h, uint32_t revoked, uint32_t payments, uint8_t id[GZ_NODE_MAX_CHANNELS][32])
{
    uint8_t A[32];
    ix_node(h, 0, 16);
    for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++) {
        memset(A, (int)(0x41 + c), 32);
        ix_open(h, 1 + c, (uint8_t)(0x31 + 2 * c), 6 + c, A, NULL, id[c]);
    }
    for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++)
        for (uint32_t r = 0; r < revoked; r++) bk_s3(h, 10 + revoked * c + r, id[c], RO_N(c, r), payments);
    CHECK(ix_start(h) == GZ_OK);
    RS_N = 0;
    h->on_action = rs_on_action;
}

/* A host that holds every channel publishes an old state on ALL of them at once (review h of #427, finding 1):
 * each channel's confirmed breach is sent at every tip, all of them before any resend and none marked. */
static void test_breach_all_channels(void)
{
    static h_t h;
    const uint32_t P = GZ_CH_MAX_PENDING, first = BK_RUNGS + GZ_CH_MAX_PENDING, full = GZ_CH_MAX_PENALTY;
    uint8_t id[GZ_NODE_MAX_CHANNELS][32], C[32], t[32];
    ro_node(&h, 6, P, id);
    /* the flood: four unconfirmed on each */
    for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++)
        for (uint32_t r = 0; r < CHP_BREACHES; r++) {
            bk_commit(RO_N(c, r), C, NULL);
            bk_spent(&h, id[c], 0, C, 0);
        }
    /* a fifth confirms on one channel after another, with its second stages: at each tip the confirmed ones of
     * channels 0 to x, in the channels' order, then the recorded of all. Kills order-tip-one-lead */
    for (uint32_t x = 0; x < GZ_NODE_MAX_CHANNELS; x++) {
        size_t s;
        bk_commit(RO_N(x, 4), C, NULL);
        bk_spent(&h, id[x], 0, C, 1);
        for (uint32_t hh = 0; hh < P; hh++) {
            rs_htx(RO_N(x, 4), hh, t);
            bk_spent(&h, C, 2 + hh, t, 1);
        }
        s = RS_N;
        CHECK(bk_tip(&h, 1001 + x) == (x + 1) * full + GZ_NODE_MAX_CHANNELS * CHP_BREACHES * first);
        for (uint32_t c = 0; c <= x; c++) {
            const uint8_t lead = (uint8_t)RO_N(c, 4);
            CHECK(ro_all(s + c * full, s + (c + 1) * full, 0, lead, lead) && rs_of(s, lead, P) == full);
        }
        CHECK(ro_all(s + (x + 1) * full, RS_N, 1, 0, RO_N(3, 3)));
    }
    ix_free(&h);
}

/* Rule 7 on EVERY channel (review h of #427, finding 1): a penalty reorganised out is sent again whichever channel's
 * it is, for its own outpoint and for the channel output, and the other channels' stay at rest. */
static void test_breach_resend_all_channels(void)
{
    static h_t h;
    uint8_t id[GZ_NODE_MAX_CHANNELS][32], R[GZ_NODE_MAX_CHANNELS][32], own[GZ_NODE_MAX_CHANNELS][32];
    uint32_t tip = 1001;
    ro_node(&h, 1, 0, id);
    for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++) {
        CHECK(memcmp(h.n->chp->ch[c].channel_id, id[c], 32) == 0);   /* channel c is in slot c */
        bk_commit(RO_N(c, 0), R[c], NULL);
        bk_pen_txid(R[c], 0, 0, 0, own[c]);
        bk_spent(&h, id[c], 0, R[c], 1);
        bk_spent(&h, R[c], 0, own[c], 1);
    }
    CHECK(bk_tip(&h, tip++) == 0);   /* all rest */
    for (uint32_t c = 0; c < GZ_NODE_MAX_CHANNELS; c++)
        for (int funding = 0; funding < 2; funding++) {
            size_t m = funding ? rs_unspent(&h, id[c], 0, R[c]) : rs_unspent(&h, R[c], 0, own[c]), s;
            CHECK(ix_said_chan(&h, m, "chan-penalty-unspent", id[c]));
            s = RS_N;
            /* at the next tip and at the one after. Kills resend-unspent-slot0 */
            CHECK(bk_tip(&h, tip++) == BK_RUNGS && rs_sent(s, R[c], 0) == BK_RUNGS);
            CHECK(bk_tip(&h, tip++) == BK_RUNGS);
            if (funding) bk_spent(&h, id[c], 0, R[c], 1);
            bk_spent(&h, R[c], 0, own[c], 1);
            CHECK(bk_tip(&h, tip++) == 0);
        }
    ix_free(&h);
}

/* The host publishes a revoked commitment and then, once a reorganisation has taken that out, its CURRENT one: what its
 * recovery does at the end date when it holds the latest state (HOST-RECOVERY.md 5; recslot.c). Both spend the channel
 * output, so one alone is in the chain, and the member's penalties spend outputs of the revoked one alone. The member
 * sends them until the current one is CHP_BURY deep and never one against it; and the other way round, the revoked one
 * back in place of the current one is answered as at first. The host's notice before its recovery changes none of it. */
static void test_breach_resend_host_recovery(void)
{
    static h_t h;
    uint8_t id[32], R0[32], C[32], own_c[32], own[32];
    const chp_chan_t *k;
    size_t m, s;
    uint32_t tip = 1001;
    bk_commit(0, R0, NULL);
    for (int current_first = 0; current_first < 2; current_first++) {
        bk_node(&h, 2, 0, id);
        h.on_action = rs_on_action;
        bk_live(&h, id, C, own_c);
        k = &h.n->chp->ch[0];
        s = RS_N;
        if (current_first) {   /* the recovery's commitment: nothing to answer; then it is reorganised out */
            bk_spent(&h, id, 0, C, CHP_BURY - 1);
            CHECK(k->n_breach == 0 && !k->have_lead && bk_tip(&h, tip++) == 0 && RS_N == s);
            rs_unspent(&h, id, 0, C);
            CHECK(bk_tip(&h, tip++) == 0);
        }
        bk_spent(&h, id, 0, R0, 1);
        CHECK(k->n_breach == 1 && k->have_lead && rs_sent(s, R0, 0) == BK_RUNGS && RS_N == s + BK_RUNGS);
        bk_pen_txid(R0, 0, 0, 0, own);
        bk_spent(&h, R0, 0, own, 2);
        CHECK(bk_tip(&h, tip++) == 0);                 /* it rests on its own confirmation */
        rs_unspent(&h, id, 0, R0);                     /* the revoked one and the penalty on it reorganised out */
        for (uint32_t d = 0; d < CHP_BURY; d++) {      /* the current one in its place, up to one short of final */
            m = bk_spent(&h, id, 0, C, d);
            CHECK(!h_said(&h, m, "chan-breach-dropped") && h_count(&h, m, GZ_ACTION_UNWATCH) == 0);
            s = RS_N;
            CHECK(bk_tip(&h, tip++) == BK_RUNGS && rs_sent(s, R0, 0) == BK_RUNGS && k->n_breach == 1);
        }
        m = bk_spent(&h, id, 0, C, CHP_BURY);
        CHECK(h_said(&h, m, "chan-breach-dropped") && bk_acts(&h, m, GZ_ACTION_UNWATCH, R0, 0) == 1);
        CHECK(k->n_breach == 0 && k->n_retry == 0 && !k->have_lead && bk_tip(&h, tip++) == 0);
        for (size_t i = 0; i < RS_N; i++) CHECK(memcmp(RS_TX[i].prev, C, 32) != 0);   /* none ever spends the current one */
        RS_N = 0;
        ix_free(&h);
    }
}

/* ---- the watch duty of a recorded breach, with the drained-state core's end of the duty (exit.md 6.4) and the
 * one-source report (GZ_CHAIN_SPEND_ONE_SOURCE) both in the tree. The duty, the breach and its date stand until
 * ANOTHER spender of the channel output is CHP_BURY deep by an agreed report (channel.md 10.3b); a one-source
 * report is no part of what the member is shown. The duty is read as test_breach_view reads it: the view the
 * leaving core gives (gz_lv_view, so gz_xd_duty) for the node's own state of the channel, "the breach is still
 * answered" taken as the channel part takes it (bv_view); this planted channel has no commitments, so the
 * node writes no chan-leave line for it. Fails if the duty, the breach or its date end early. ---------- */

/* 1 when the view at `tip` shows the duty, with the breach and its date as given. */
static int bd_duty(const chp_chan_t *k, uint32_t tip, int breach, uint32_t watch_by)
{
    gz_lv_view_t v;
    bv_view(k, tip, &v);
    return v.duty_known && v.duty.penalty_duty == 1 && v.duty.breach == breach && (!breach || v.duty.watch_by == watch_by);
}

static void test_breach_duty_held(void)
{
    static h_t h;
    uint8_t id[32], R0[32], X[32], raw[GZ_LV_SAVED_LEN];
    const chp_chan_t *k;
    size_t m, f11 = 0;
    uint8_t sync;
    bk_commit(0, R0, NULL);
    memset(X, 0x7b, 32);
    bk_node(&h, 2, 0, id);
    k = &h.n->chp->ch[0];
    CHECK(bk_tip(&h, 1000) == 0);
    /* one source names a revoked commitment: its penalties go out (main's rule), and the member is shown
     * nothing of it: no spender held, no "a revoked commitment was seen", no chan_spend (so no field 10), the
     * watch's answer not taken as given, a duty without a breach in the view */
    sync = k->lv_sync;
    m = bk_one_source(&h, id, 0, R0, 0);
    CHECK(h_said(&h, m, "chan-breach-one-source") && k->n_breach == 0);
    CHECK(k->lv.sp == GZ_LV_SP_NONE && k->lv.breach_seen == 0 && k->lv.sp_height == 0 && k->lv_n_out == 0 && k->lv_sync == sync);
    CHECK(bv_recorded(&h, raw, &f11) == -1);
    CHECK(bd_duty(k, 1000, 0, 0));
    /* the agreed report: the breach recorded, the duty and its date shown */
    bk_spent(&h, id, 0, R0, 1);
    CHECK(k->n_breach == 1 && k->lv.sp == GZ_LV_SP_HOST_REVOKED);
    CHECK(bd_duty(k, 1000, 1, 1000 + 121));
    /* another spender, agreed, unconfirmed and one to CHP_BURY - 1 deep, and one source claiming it deeper
     * than CHP_BURY: the duty has not ended, the breach and its date are the same */
    for (uint32_t d = 0; d < CHP_BURY; d++) {
        bk_tip(&h, 1001 + d);
        bk_spent(&h, id, 0, X, d);
        bk_one_source(&h, id, 0, X, CHP_BURY + 1);
        CHECK(k->n_breach == 1 && k->lv.sp == GZ_LV_SP_HOST_REVOKED && memcmp(k->lv.sp_txid, R0, 32) == 0);
        /* Kills lv-glue-breach-held */
        CHECK(bd_duty(k, 1001 + d, 1, 1000 + 121));
        CHECK(bv_recorded(&h, raw, &f11) == 1 && f11 == 32 && raw[0] == GZ_LV_SP_HOST_REVOKED && memcmp(raw + 6, R0, 32) == 0);
    }
    /* a stop and a start, then the same again */
    CHECK(bk_again(&h) == GZ_OK);
    k = &h.n->chp->ch[0];
    bk_tip(&h, 1010);
    bk_one_source(&h, id, 0, X, CHP_BURY + 1);
    bk_spent(&h, id, 0, X, CHP_BURY - 1);
    CHECK(k->n_breach == 1 && k->lv.sp == GZ_LV_SP_HOST_REVOKED && bd_duty(k, 1010, 1, 1000 + 121));
    /* the other spender CHP_BURY deep, agreed: only now is the breach no longer shown */
    m = bk_spent(&h, id, 0, X, CHP_BURY);
    CHECK(h_said(&h, m, "chan-breach-dropped") && k->n_breach == 0 && !bd_duty(k, 1010, 1, 1000 + 121));
    ix_free(&h);
}

#ifdef PLAN_AND_WALK
int plan_and_walk_main(int argc, char **argv);   /* test_node_planfirst.c, built into test_node_solo */
#endif

int main(int argc, char **argv)
{
#ifdef PLAN_AND_WALK
    if (argc > 1 && !strcmp(argv[1], "plan-and-walk")) return plan_and_walk_main(argc - 1, argv + 1);   /* node_plan_and_walk */
#endif
    if (argc > 1 && !strcmp(argv[1], "opening")) {   /* the ctest hostile_channel_opening (HH-33) */
        RUN_COUNTED(test_chan_opening);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "ready")) {   /* the ctest hostile_channel_ready (HH-33) */
        RUN_COUNTED(test_chan_ready);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "exit-choice")) {   /* the ctest node_exit_choice (HH-33j); argv[2]: the model's runs */
        if (argc > 2) EA_ARG_RUNS = atoi(argv[2]);
        RUN_COUNTED(test_exit_choice);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
#if SC_ON
    if (argc > 1 && !strcmp(argv[1], "pay-on")) {   /* the ctests hostile_payments_on and _lost (HH-47), a part each */
        const int part = argc > 2 ? atoi(argv[2]) : 0;   /* 0: both */
        CHECK(part >= 0 && part <= 2);
        if (part != 2) RUN_COUNTED(test_pay_on);
        if (part != 1) RUN_COUNTED(test_pay_on_lost);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
#endif
    if (argc > 1 && !strcmp(argv[1], "solo")) {   /* the ctests hostile_solo_channel and node_solo_locked */
        RUN_COUNTED(test_chan_solo);
        RUN_COUNTED(test_hostrec_solo);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "solo-walk")) {   /* the ctests hostile_solo_node (HH-45) and node_solo_walk_locked */
        RUN_COUNTED(test_solo_walk);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "verstart")) {   /* the ctests hostile_version_start (HH-50) and hostile_version_start_solo */
        RUN_COUNTED(test_version_start);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "solo-switch")) {   /* the ctests hostile_solo_switch (HH-49) and node_solo_switch_locked */
        RUN_COUNTED(test_solo_switch);
        RUN_COUNTED(test_solo_round);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "solo-gate")) {   /* the ctest hostile_solo_gate (HH-42) */
        RUN_COUNTED(test_solo_gate);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "terms")) {   /* the ctest hostile_channel_terms (HH-29) */
        RUN_COUNTED(test_chan_terms);
        CHECK(LG_ERRORS == 0);
        return check_done();
    }
    unsigned long events = argc > 1 ? strtoul(argv[1], NULL, 10) : 20000;
    if (argc > 1 && !strcmp(argv[1], "join-rate")) {   /* the hostile suite's HH-32, alone */
        test_join_rate();
        return check_done();
    }
    if (argc > 1 && !strcmp(argv[1], "claim-delay")) {   /* the hostile suite's HH-38, alone */
        test_claim_delay();
        return check_done();
    }
    uint64_t seed = argc > 2 ? strtoull(argv[2], NULL, 10) : 1;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && !strcmp(argv[1], "reuse_outpoint")) {
        test_reuse_outpoint();
        return check_done();
    }
    test_discovery();
    test_refusal_until_next_attempt();
    test_join_unlocked();
    test_gate_bound_to_seen();
    test_ready_replay_without_passphrase();
    test_discovery_repeat();
    test_index_unique();
    test_gate_closes_with_seat();
    test_funds_check();
    test_set_aside_zero();
    test_funds_no_wallet_start();
    test_funds_auto_start();
    test_funds_blocked_past_deadline();
    test_funds_blocked_clears();
    test_funds_ok_without_start();
    test_two_lobbies();
    test_cancel_and_tombstone();
    test_refusals();
    test_gates();
    test_signing_set();
    test_at_join_key_hook();
    test_join_ready_key_hook();
    test_round_signer_port();
    test_join_ready_derive_fails();
    test_refused_ready_closes_gate();
    test_tree_cap();
    test_tree_cap_member();
    test_may_ack_depth();
    test_route_held();
    test_node_participants_ceiling();
    test_leave_partials_out();
    test_leave_after_funding_deadline();
    test_index();
    test_key_skip();
    test_epoch_ok();
    test_api_unknown_record();
    test_views();
    test_view_refusal();
    test_view_seats();
    test_api_requests();
    test_api_pause_and_signing();
    test_pause_rows();
    test_api_request_keep();
    test_api_request_keep_more();
    test_attention_long_ids();
    test_api_replay_detail();
    test_api_signing_authority();
    test_api_conditions();
    test_api_conditions_d2();
    test_sign_conditions_floor();
    test_api_start();
    test_api_start_guard();
    test_api_join_looser();
    test_harness_flush();
    test_cond_seen_load();
    test_api_records();
    test_api_ids_kept();
    test_seat_capacity();
    test_left_out();
    test_node_record_fields();
    test_index_ceiling();
    test_sign_needs_secp();
    RUN_COUNTED(test_ledger_spends);
    RUN_COUNTED(test_zero_balance_gate_composite);
    RUN_COUNTED(test_zero_balance_gate_design2);
    RUN_COUNTED(test_solo_gate);                 /* P4: the gate on a held solo round */
    test_timer_of_ended_lobby();
    test_gate_refused_ready();
    test_gate_bound_to_terms();
    test_begin_needs_tip();
    test_begin_close_answer_floor();
    test_d2_payout();
    test_d2_design_check();
    test_join_rate();
    test_claim_delay();
    test_exit_slots_at_open();
    test_keys_own_role_only();
    test_report_round_by_outpoint();
    test_report_skips_close();
    test_exposure_dead_by_spend();
    test_exposure_after_restart();
    test_exposure_rotation_letgo();
    test_exposure_host_abort_signed();
    test_exposure_dropped_lobby();
    test_attention_list_full();
    test_revived_round_live();
    test_fund_late_node();
    test_reuse_outpoint();
    test_reorg_buried_node();
    test_unsure_pay_node();
    test_chan_index_journal();
    test_breach_kept();
    test_breach_view();
    test_breach_kept_one_source();
    test_breach_resend();
    test_breach_order();
    test_breach_all_channels();
    test_breach_resend_all_channels();
    test_breach_resend_host_recovery();
    test_breach_duty_held();
    test_chan_open_terms();
    test_chan_commit0_hook();
    RUN_COUNTED(test_chan_terms);
    RUN_COUNTED(test_chan_opening);
    RUN_COUNTED(test_chan_ready);
    RUN_COUNTED(test_chan_solo);
    RUN_COUNTED(test_solo_walk);   /* here over the library every program links: its locked half, sw_shut */
    test_chan_open_reserved();
    test_unguarded_node();
    test_hostile(events, seed);
    test_ready_over_limit();
    test_k1_factory_at_first_ready();
    test_k1_ls_sign_no_factory();
    test_sign_env_ready();
    test_k1_stale_epoch();
    test_k1_bd5_mismatch();
    test_k1_host_factory_index();
    test_k1_bd5_unready();
    test_k1_stale_keys();
    test_k1_drop_scope();
    test_k1_rejoin_while_followed();
    test_k1_host_keys_after_restore();
    test_ledger_acts();
    test_ledger_funding();
    test_ledger_deferred_refusal();
    test_cond_channel_feerate();
    CHECK(LG_ERRORS == 0);   /* the ledger's oracle, over every case above */
    return check_done();
}
