/* The host's design-2 recovery in the composite (docs/design-2026-12/HOST-RECOVERY.md section 5, part 2; spec/exit.md
 * 4.4a, 4.6, 6.8), beside the exit engines in the exit area (ENG_EXIT). Its state is in the caller's memory (node.h
 * rec_mem). Every line of the engine is under GZ_TEST_KINDS: a release node refuses the memory and refuses to start over
 * the records (gz_rec_load_other).
 *
 *   BEFORE FUNDING. The definition is written as recovery_inputs, READ BACK from those very bytes, the tree and the
 *   payouts are built again from what was read, and the plan is made of that (every signature checked). So a plan the
 *   next start could not make is refused now, while nothing is funded.
 *
 *   A ROUND. At every synced tip, and by the clock when no source answers (a date waits for no source): what the chain
 *   said, T_dl (exit_tdl.h) held by gz_tdl_cap, and every member's channel read again go to gz_xhr_next, and its acts
 *   are carried out in order. A SAVE stands in the list before everything it covers, so nothing leaves before it is
 *   durable (action.h).
 *
 *   WHOSE COMMITMENT. The channel is read and stopped through a port: the node's own channel part, or a test's.
 *   After a restore the node's key epoch is another than the one the factory was planned under, and then no commitment
 *   of it is published, ever (D-hostrec2-5): the journal cannot show that it is the latest.
 *
 *   THE NOTICE (force_notice, kind 257) goes out on the member's live connection, and again on every new one.
 *
 * THE ENGINE RULE. Nothing a peer, the chain, a source or the clock can cause is an error here. */
#include "internal.h"
#include "gazpacho/node_rec.h"
#include "chanterms.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

int gz_rec_owns(uint32_t type)
{
    return type == GZ_REC_INPUTS || type == GZ_REC_STATE || type == GZ_REC_TIP || type == GZ_REC_LOSS_VOID ||
           type == GZ_REC_LOSS;
}

#ifndef GZ_TEST_KINDS

/* A release node: no engine, and no start over a recovery it cannot run. */
size_t gz_node_rec_size(void) { return 0; }

gz_status_t gz_rec_init(gz_node_t *c) { return c->cfg.rec_mem ? GZ_ERR_ARGUMENT : GZ_OK; }   /* RULE-NODE:REC_NOT_RELEASED */

gz_status_t gz_rec_load(gz_node_t *c, const gz_record_t *rec)
{
    (void)c;
    (void)rec;
    return GZ_ERR_VERSION;                                                              /* RULE-NODE:REC_OLD_PROGRAM */
}

/* A solo tree's funding in a release: refused, always. There is no recovery here to get the host's money back. */
const char *gz_rec_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const gz_tree_proposal_t *p,
                         gz_action_list_t *out, gz_status_t *st)
{
    (void)c;
    (void)scope;
    (void)r;
    (void)p;
    (void)out;
    *st = GZ_OK;
    return "exit-plan-refused-no-recovery";                                             /* RULE-NODE:REC_CHECK_NOT_RELEASED */
}

#else

#define REC_TICK_MS 240000u              /* T_dl is to be asked every wake_s / 2 at least (exit_tdl.h) */
#define REC_SOON_MS 1000u                /* more to do than one step holds */
#define REC_RESEND_MS 600000u            /* the clock's own rounds: what was sent is sent again this often */
#define REC_INPUTS_MAX (512u + 67u * GZ_REC_MAX_MEMBERS + 64u * GZ_REC_MAX_NODES)
#define REC_WAIT_MS 3600000u             /* an acked attempt waits this long for the chain view, then it fails (D-planfirst-3) */
/* What one act may add: a package with its child, or a record; a step that has less room goes on in the next. */
#define REC_ACT_BYTES (GZ_XHR_MAX_COMMIT + 1024u)
#define REC_ACT_ACTIONS 4u
/* A stop is the channel part's save in this step's list, a whole record at most, and it counts in the step: while a
 * channel of the factory is not stopped, a step keeps that much room (rev449a L-2). */
#define REC_STOP_BYTES (CHP_REC_MAX + 512u)
_Static_assert(REC_STOP_BYTES + 8192u <= XS_STEP_BYTES, "a step holds its watches and one stop");
_Static_assert(GZ_REC_MAX <= GZ_NODE_EXIT_SLOTS, "each factory's step is one exit place's (XS_ENGINE_STEP_BYTES)");

enum { W_NONE = 0, W_ASKED, W_ANSWERED, W_FAILED };

typedef struct {
    int used;
    uint32_t epoch;                      /* the node's key epoch when the plan was saved */
    uint8_t host_key[33], key[GZ_REC_MAX_MEMBERS][33], script[GZ_REC_MAX_MEMBERS][34];   /* script: the channel output's */
    uint8_t fund_txid[32];
    uint32_t fund_vout;
    uint64_t tree_rate, fund_sat;        /* the three figures its tree was built by, for terms_differ */
    uint8_t fixed_levels;
    /* what the chain said, this run */
    uint32_t fund_height;
    uint8_t all;                         /* every watch the facts call for has had its answer */
    uint8_t w_fund, w_in[GZ_REC_MAX_NODES], w_out[GZ_REC_MAX_MEMBERS];
    gz_xhr_spend_t in[GZ_REC_MAX_NODES], out[GZ_REC_MAX_MEMBERS];
    /* what was done, this run */
    struct { uint8_t have, why, sent; uint32_t from, by; } note[GZ_REC_MAX_MEMBERS];
    gz_xhr_why_t why[GZ_REC_MAX_MEMBERS];
    uint8_t place[GZ_REC_MAX_MEMBERS];   /* the gz_xhr_place_t last said on a line, plus 1 */
    uint64_t unswept;                    /* the amount the person's item last named */
    gz_xhr_t x;
    gz_xhr_plan_t plan;
} rec_t;

/* An acked attempt whose plan waits for the chain view (gz_rec_check): what its outcome is given from again. */
typedef struct {
    int on;
    uint8_t scope[32], round[32], check[32];
    uint16_t attempt;
    uint64_t since;                      /* the monotonic time it began to wait, this run */
} rec_wait_t;

struct rec_mem {
    int started, have_rules, timer_soon;
    uint32_t tip;                        /* the counted tip, last given */
    uint8_t tip_hash[32];                /* its block */
    uint64_t round_ms;                   /* the monotonic time of the last round */
    uint64_t start_ms;                   /* and of the start */
    int synced;                          /* the chain view has answered for `tip` */
    gz_tdl_t tdl;
    gz_tdl_rules_t rules;
    gz_rec_channels_t port;
    const gz_rec_def_t *armed;
    /* a step's work space */
    const uint8_t *stop_scope, *stop_key;
    gz_outpoint_t stop_op;
    size_t from_count, from_used;
    gz_xhr_view_t view;
    gz_xhr_chan_t chan[GZ_REC_MAX_MEMBERS];
    uint8_t chan_tx[GZ_REC_MAX_MEMBERS][GZ_XHR_MAX_COMMIT];
    gz_chhp_t held;
    gz_chhp_scratch_t held_work;
    gz_xhr_act_t act;
    uint8_t rec[REC_INPUTS_MAX > GZ_XHR_RECORD_MAX ? REC_INPUTS_MAX : GZ_XHR_RECORD_MAX];
    uint8_t txs[GZ_XHR_MAX_COMMIT + GZ_XE_CHILD_LEN];
    uint8_t bare[GZ_XE_MAX_SIGNED];
    uint8_t payout[GZ_PAYOUT_TX_MAX];
    uint8_t scripts[GZ_REC_MAX_MEMBERS][34], sigs[GZ_REC_MAX_NODES][64], keys[GZ_REC_MAX_MEMBERS][33], levels[GZ_TREE_MAX_DEPTH];
    rec_t f[GZ_REC_MAX];
    rec_t was;                           /* the plan a new one takes the place of, until that is saved */
    rec_wait_t wait[GZ_REC_MAX];         /* only an attempt that is to take an earlier plan's place waits; one more is refused */
    size_t wait_at;
    int follow, gave_way;                /* a plan saved by the check in this event: its watches are to be set; `was` gave way to it */
    gz_payouts_t ps;
    gz_tree_t tree;
};

size_t gz_node_rec_size(void) { return sizeof(struct rec_mem); }

int gz_rec_on(const gz_node_t *c) { return c->rec != NULL; }

static uint64_t now_s(const gz_node_t *c) { return c->ports.clock.now_ms(c->ports.clock.ctx) / 1000u; }
static uint64_t mono(const gz_node_t *c) { return c->ports.clock.mono_ms(c->ports.clock.ctx); }
static uint32_t epoch_now(const gz_node_t *c) { return c->np.have_epoch ? c->np.epoch : 0; }
static int same(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, 32) == 0; }

gz_status_t gz_rec_init(gz_node_t *c)
{
    c->rec = NULL;
    if (!c->cfg.rec_mem) return GZ_OK;
    if (!c->cfg.host || !gz_xs_on(c) || !c->cfg.secp || !c->cfg.tree_crypto || !c->cfg.keys.host_pub ||
        c->cfg.rec_mem_size < sizeof(struct rec_mem) || (uintptr_t)c->cfg.rec_mem % _Alignof(struct rec_mem) != 0 ||
        c->n_exit + GZ_REC_MAX > GZ_NODE_EXIT_SLOTS)          /* its watches and steps are those slots' (watches.c) */
        return GZ_ERR_ARGUMENT;
    c->rec = c->cfg.rec_mem;
    memset(c->rec, 0, sizeof *c->rec);
    gz_tdl_rules(&c->rec->rules);
    gz_tdl_init(&c->rec->tdl, now_s(c));
    c->rec->start_ms = mono(c);
    return GZ_OK;
}

/* ---- small parts ------------------------------------------------------------ */

typedef struct { size_t n; char s[161]; } line_t;

static void l_str(line_t *t, const char *s)
{
    for (; *s && t->n < sizeof t->s - 1u; s++) t->s[t->n++] = *s;
    t->s[t->n] = 0;
}
static void l_u64(line_t *t, uint64_t v)
{
    char d[21];
    size_t i = sizeof d - 1u;
    d[i] = 0;
    do d[--i] = (char)('0' + v % 10u); while (v /= 10u);
    l_str(t, d + i);
}
static void l_hex(line_t *t, const uint8_t *b, size_t n)
{
    static const char H[] = "0123456789abcdef";
    char two[3] = { 0, 0, 0 };
    for (size_t i = 0; i < n; i++) {
        two[0] = H[b[i] >> 4];
        two[1] = H[b[i] & 15];
        l_str(t, two);
    }
}
static void l_head(line_t *t, const char *what, const uint8_t scope[32], int32_t member)
{
    t->n = 0;
    t->s[0] = 0;
    l_str(t, what);
    l_str(t, " scope=");
    l_hex(t, scope, 4);
    if (member >= 0) {
        l_str(t, " member=");
        l_u64(t, (uint64_t)member);
    }
}

static gz_status_t save(gz_action_list_t *out, uint32_t type, const uint8_t *b, size_t n)
{
    gz_record_t r;
    gz_action_t a;
    memset(&a, 0, sizeof a);
    r.type = type;
    r.bytes.data = b;
    r.bytes.len = n;
    a.kind = GZ_ACTION_SAVE;
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

static rec_t *find(gz_node_t *c, const uint8_t scope[32])
{
    if (c->rec)
        for (size_t i = 0; i < GZ_REC_MAX; i++)
            if (c->rec->f[i].used && same(c->rec->f[i].plan.scope, scope)) return &c->rec->f[i];
    return NULL;
}

static int any(const gz_node_t *c)
{
    for (size_t i = 0; i < GZ_REC_MAX; i++)
        if (c->rec->f[i].used) return 1;
    return 0;
}

static gz_status_t timer(gz_node_t *c, uint64_t delay, gz_action_list_t *out)
{
    gz_action_t a = { .kind = GZ_ACTION_SET_TIMER };
    (void)c;
    a.u.set_timer.timer_id = GZ_REC_TIMER;
    a.u.set_timer.delay_ms = delay;
    return gz_action_list_add(out, &a);
}

static gz_status_t save_tip(gz_node_t *c, gz_action_list_t *out)
{
    uint8_t b[GZ_TDL_LEN];
    gz_status_t st;
    if (!c->rec->tdl.dirty || !any(c)) return GZ_OK;
    gz_tdl_encode(&c->rec->tdl, b);
    if ((st = save(out, GZ_REC_TIP, b, sizeof b)) == GZ_OK) c->rec->tdl.dirty = 0;     /* RULE-NODE:REC_TIP_SAVED */
    return st;
}

/* ---- the plan, from the bytes that are saved ---------------------------------- */

/* BIP 340 over the signed bytes, for a transaction with one input and one 64-byte witness item. */
static int verify(void *ctx, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    gz_node_t *c = ctx;
    const secp256k1_context *s = c->cfg.secp;
    secp256k1_xonly_pubkey pk;
    uint8_t msg[32];
    size_t ul = 0;
    int had = 0;
    if (c->xs_test_verify) return c->xs_test_verify(ctx, tx, len, amount, script);
    if (script[0] != 0x51 || script[1] != 0x20 || len < 4u + 66u || tx[len - 70u] != 1 || tx[len - 69u] != 0x40) return 0;
    if (!gz_xe_strip_witness(tx, len, c->rec->bare, sizeof c->rec->bare, &ul, &had) || !had) return 0;
    if (!gz_tx_sighash1(c->rec->bare, ul, amount, script, 34, msg)) return 0;
    return secp256k1_xonly_pubkey_parse(s, &pk, script + 2) &&
           secp256k1_schnorrsig_verify(s, tx + len - 68u, msg, 32, &pk);                /* RULE-NODE:REC_VERIFY */
}

/* recovery_inputs. Fields (TLV, big-endian): 0 scope (32); 2 the node's key epoch (u32); 4 E, 6 E_wd (u32); 8 B, A,
 * M_host, S_spare, PAY_STOP, the notice lead (6 x u32); 10 the funding txid and output (36); 12 its amount (u64); 14 the
 * tree fee rate, 16 a channel's capacity, 18 the payouts' fee rate (u64); 20 the tree's levels (bytes); 22 how many of
 * them are fixed (u8); 24 the host's key (33); 26 the members' keys (33 each); 28 their payout scripts (34 each); 30 the
 * tree's signatures (64 each); 32 the spare delay the tree was built with (u32); 34, only in a plan that takes the place
 * of an earlier one, the lobby's own or a dead lobby's: that one's funding txid and output (36). One record says both, so a kill leaves the one plan
 * or the other, never none and never two. */
static void old_name(const rec_t *old, uint8_t v[36])
{
    memcpy(v, old->fund_txid, 32);
    gz_put_u32(v + 32, old->fund_vout);
}

static size_t inputs_encode(const gz_rec_def_t *d, uint32_t epoch, const rec_t *old, uint8_t *b, size_t cap)
{
    const gz_tree_build_in_t *in = d->in;
    uint8_t v[36];
    size_t at = 0;
    gz_status_t st = GZ_OK;
#define PUT(t, p, n) if (st == GZ_OK) st = gz_rec_put(b, cap, &at, (t), (p), (n))
#define PUT32(t, x) do { gz_put_u32(v, (x)); PUT(t, v, 4); } while (0)
#define PUT64(t, x) do { gz_put_u64(v, (x)); PUT(t, v, 8); } while (0)
    PUT(0, d->scope, 32);
    PUT32(2, epoch);
    PUT32(4, d->end_height);
    PUT32(6, d->wind_down);
    gz_put_u32(v, d->k.B); gz_put_u32(v + 4, d->k.A); gz_put_u32(v + 8, d->k.M_host); gz_put_u32(v + 12, d->k.S_spare);
    gz_put_u32(v + 16, d->k.pay_stop); gz_put_u32(v + 20, d->k.notice_lead);
    PUT(8, v, 24);
    memcpy(v, in->funding_txid, 32);
    gz_put_u32(v + 32, in->funding_vout);
    PUT(10, v, 36);
    PUT64(12, in->funding_amount);
    PUT64(14, in->tree_feerate);
    PUT64(16, in->capacity);
    PUT64(18, d->payout_rate);
    PUT(20, in->levels, in->n_levels);
    PUT(22, &in->fixed_levels, 1);
    PUT(24, in->host_key, 33);
    PUT(26, &in->member_keys[0][0], 33u * in->n_members);
    PUT(28, &d->scripts[0][0], 34u * in->n_members);
    PUT(30, &d->sigs[0][0], 64u * d->n_nodes);
    PUT32(32, in->lstock_csv);
    if (old) {
        old_name(old, v);
        PUT(34, v, 36);
    }
#undef PUT64
#undef PUT32
#undef PUT
    return st == GZ_OK ? at : 0;
}

static int fix(gz_bytes_t r, uint64_t type, size_t len, gz_bytes_t *v) { return gz_rec_find(r, type, v) == 1 && v->len == len; }

/* The entry `f` from a recovery_inputs record: NULL, or why not. `f` is written; the caller marks it used. */
static const char *rebuild(gz_node_t *c, gz_bytes_t r, rec_t *f)
{
    struct rec_mem *m = c->rec;
    gz_tree_build_in_t in;
    gz_xf_consts_t k;
    gz_bytes_t v;
    uint8_t scope[32];
    uint32_t E, Ewd, i;
    uint64_t rate;
    size_t n_sigs;
    memset(f, 0, sizeof *f);
    memset(&in, 0, sizeof in);
    if (!gz_rec_valid(r) || !fix(r, 0, 32, &v)) return "bad-record";
    memcpy(scope, v.data, 32);
    if (!fix(r, 2, 4, &v)) return "bad-record";
    f->epoch = gz_get_u32(v.data);
    if (!fix(r, 4, 4, &v)) return "bad-record";
    E = gz_get_u32(v.data);
    if (!fix(r, 6, 4, &v)) return "bad-record";
    Ewd = gz_get_u32(v.data);
    if (!fix(r, 8, 24, &v)) return "bad-record";
    k.B = gz_get_u32(v.data); k.A = gz_get_u32(v.data + 4); k.M_host = gz_get_u32(v.data + 8);
    k.S_spare = gz_get_u32(v.data + 12); k.pay_stop = gz_get_u32(v.data + 16); k.notice_lead = gz_get_u32(v.data + 20);
    if (!fix(r, 10, 36, &v)) return "bad-record";
    memcpy(in.funding_txid, v.data, 32);
    in.funding_vout = gz_get_u32(v.data + 32);
    if (!fix(r, 12, 8, &v)) return "bad-record";
    in.funding_amount = gz_get_u64(v.data);
    if (!fix(r, 14, 8, &v)) return "bad-record";
    in.tree_feerate = gz_get_u64(v.data);
    if (!fix(r, 16, 8, &v)) return "bad-record";
    in.capacity = gz_get_u64(v.data);
    if (!fix(r, 18, 8, &v)) return "bad-record";
    rate = gz_get_u64(v.data);
    if (gz_rec_find(r, 20, &v) != 1 || v.len == 0 || v.len > sizeof m->levels) return "bad-record";
    memcpy(m->levels, v.data, v.len);
    in.levels = m->levels;
    in.n_levels = v.len;
    if (!fix(r, 22, 1, &v)) return "bad-record";
    in.fixed_levels = v.data[0];
    if (!fix(r, 24, 33, &v)) return "bad-record";
    memcpy(f->host_key, v.data, 33);
    if (gz_rec_find(r, 26, &v) != 1 || v.len == 0 || v.len % 33u || v.len > sizeof m->keys) return "too-large";
    in.n_members = (uint32_t)(v.len / 33u);
    memcpy(m->keys, v.data, v.len);
    if (!fix(r, 28, 34u * in.n_members, &v)) return "bad-record";
    memcpy(m->scripts, v.data, v.len);
    if (gz_rec_find(r, 30, &v) != 1 || v.len == 0 || v.len % 64u || v.len > sizeof m->sigs) return "too-large";
    n_sigs = v.len / 64u;
    memcpy(m->sigs, v.data, v.len);
    if (!fix(r, 32, 4, &v)) return "bad-record";
    in.lstock_csv = gz_get_u32(v.data);
    in.host_key = f->host_key;
    in.member_keys = (const uint8_t(*)[33])m->keys;
    in.end_height = E;
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    if (gz_tree_build(&in, c->cfg.tree_crypto, &m->tree) != GZ_TREE_B_OK) return "tree";
    if (m->tree.n_nodes != n_sigs) return "signatures";                               /* RULE-NODE:REC_ALL_SIGNED */
    if (gz_tree_payouts(&m->tree, E, rate, &m->ps) != GZ_PAYOUT_OK) return "payouts";
    switch (gz_xhr_plan(scope, &m->tree, (const uint8_t(*)[64])m->sigs, &m->ps, (const uint8_t(*)[34])m->scripts, m->payout,
                        sizeof m->payout, Ewd, &k, verify, c, &f->plan)) {
    case GZ_XHR_OK: break;
    case GZ_XHR_E_SIGNATURE: return "signature";
    case GZ_XHR_E_DATES: return "dates";
    case GZ_XHR_E_PAYOUTS: return "payouts";
    default: return "tree";
    }
    if (gz_xhr_init(&f->x, &f->plan) != GZ_XHR_OK) return "tree";
    memcpy(f->fund_txid, in.funding_txid, 32);
    f->fund_vout = in.funding_vout;
    f->tree_rate = in.tree_feerate;
    f->fund_sat = in.funding_amount;
    f->fixed_levels = in.fixed_levels;
    for (i = 0; i < in.n_members; i++) {
        const gz_tree_node_t *nd = &m->tree.node[m->tree.leaf_state[i]];
        memcpy(f->key[i], m->keys[i], 33);
        memcpy(f->script[i], nd->out_script[m->tree.chan_vout[i]], 34);
    }
    return NULL;
}

/* The plan's tree against its lobby's frozen terms, by the one comparison every rebuild of a solo tree makes
 * (gz_ct_solo_terms): NULL, or why not. "lobby": this node hosts no open lobby of the scope, so nothing says what the
 * terms are. */
static const char WHY_TERMS[] = "terms";
static const char *terms_differ(const gz_node_t *c, const rec_t *f)
{
    gz_tree_params_t prm;
    int i = gz_route_slot_by_scope(c, f->plan.scope);
    if (i < 0 || c->slots[i].kind != SLOT_KIND_LOBBY || !c->slots[i].host) return "lobby";
    return gz_ct_solo_terms(&c->slots[i].lobby.h.terms, f->plan.n, f->tree_rate, f->fixed_levels, f->fund_sat, &prm) ==
                   GZ_CT_TERMS_SAME
               ? NULL
               : WHY_TERMS;
}

/* ---- load --------------------------------------------------------------------- */

gz_status_t gz_rec_load(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t v, r = rec->bytes;
    rec_t *f = NULL;
    if (!c->rec) return GZ_ERR_VERSION;                       /* a host started without the engine: not this recovery's program */
    if (rec->type == GZ_REC_TIP) return gz_tdl_decode(&c->rec->tdl, r.data, r.len, now_s(c)) ? GZ_OK : GZ_ERR_CORRUPT;
    if (!gz_rec_valid(r) || !fix(r, 0, 32, &v)) return GZ_ERR_CORRUPT;
    f = find(c, v.data);
    if (rec->type == GZ_REC_INPUTS) {
        /* one plan a factory: a later one names the plan whose place it takes, and is of no use without it. With none of
         * its own lobby held, the one it names is a dead lobby's */
        int has = gz_rec_find(r, 34, &v);
        uint8_t old[36] = { 0 };
        for (size_t i = 0; i < GZ_REC_MAX && !f && has == 1 && v.len == 36; i++) {
            old_name(&c->rec->f[i], old);
            if (c->rec->f[i].used && memcmp(v.data, old, 36) == 0) f = &c->rec->f[i];   /* RULE-NODE:REC_REPLACES_DEAD */
        }
        if (f) old_name(f, old);
        if (has != (f != NULL) || (f && (v.len != 36 || memcmp(v.data, old, 36) != 0))) return GZ_ERR_CORRUPT;   /* RULE-NODE:REC_REPLACES_NAMED */
        for (size_t i = 0; i < GZ_REC_MAX && !f; i++)
            if (!c->rec->f[i].used) f = &c->rec->f[i];
        if (!f || rebuild(c, r, f)) return GZ_ERR_CORRUPT;
        f->used = 1;
        return GZ_OK;
    }
    if (!f) return GZ_ERR_CORRUPT;
    if (rec->type == GZ_REC_STATE) return gz_xhr_restore(&f->x, &f->plan, r.data, r.len) == GZ_XHR_OK ? GZ_OK : GZ_ERR_CORRUPT;
    /* the operator's records: the state above says which stand */
    if (rec->type == GZ_REC_LOSS) {
        uint8_t scope[32];
        uint32_t member, h;
        uint64_t cap, bal, spare;
        return gz_xf_end_loss_decode(r.data, r.len, scope, &member, &cap, &bal, &spare, &h) && member < f->plan.n
                   ? GZ_OK : GZ_ERR_CORRUPT;
    }
    return fix(r, 2, 4, &v) && gz_get_u32(v.data) < f->plan.n && fix(r, 4, 4, &v) ? GZ_OK : GZ_ERR_CORRUPT;
}

/* ---- the chain ------------------------------------------------------------------ */

/* Every watch runs to the depth at which a channel's recovery is settled (D-hostrec-6), not to B: the view then
 * carries the source's own count of each spend up to that depth (rev443g L-1), one word a block for each watch. */
static gz_status_t ask_tx(const uint8_t txid[32], uint8_t *w, gz_action_list_t *out)
{
    gz_action_t a = { .kind = GZ_ACTION_WATCH_TX };
    memcpy(a.u.watch_tx.txid, txid, 32);
    a.u.watch_tx.depth = GZ_XHR_FINAL_DEPTH;
    *w = W_ASKED;
    return gz_action_list_add(out, &a);
}

static gz_status_t ask_op(const uint8_t txid[32], uint32_t vout, uint8_t *w, gz_action_list_t *out)
{
    gz_action_t a = { .kind = GZ_ACTION_WATCH_OUTPOINT };
    memcpy(a.u.watch_outpoint.outpoint.txid, txid, 32);
    a.u.watch_outpoint.outpoint.vout = vout;
    a.u.watch_outpoint.depth = GZ_XHR_FINAL_DEPTH;
    *w = W_ASKED;
    return gz_action_list_add(out, &a);
}

/* The output that tree transaction i spends. */
static const uint8_t *input_of(const rec_t *f, uint32_t i, uint32_t *vout)
{
    const gz_xhr_node_t *d = &f->plan.node[i];
    *vout = d->in_vout;
    return d->parent < 0 ? f->fund_txid : f->plan.node[d->parent].txid;
}

static int is_tree(const rec_t *f, uint32_t i) { return f->in[i].height != 0 && same(f->in[i].txid, f->plan.node[i].txid); }

/* Every watch the facts so far call for: the funding, the root's input, and what a confirmed tree transaction pays. One
 * the view could not answer is asked again at a new tip. */
static gz_status_t watch(rec_t *f, int again, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    uint32_t vout;
    f->all = 1;
#define ASK(w, call)                                                         \
    do {                                                                     \
        if (st == GZ_OK && ((w) == W_NONE || (again && (w) == W_FAILED))) st = (call); \
        if ((w) != W_ANSWERED) f->all = 0;                                   \
    } while (0)
    ASK(f->w_fund, ask_tx(f->fund_txid, &f->w_fund, out));
    for (uint32_t i = 0; i < f->plan.n_nodes; i++) {
        const uint8_t *id = input_of(f, i, &vout);
        if (f->plan.node[i].parent >= 0 && !is_tree(f, (uint32_t)f->plan.node[i].parent)) continue;
        ASK(f->w_in[i], ask_op(id, vout, &f->w_in[i], out));
    }
    for (uint32_t i = 0; i < f->plan.n; i++) {
        const gz_xhr_seat_t *s = &f->plan.seat[i];
        if (!is_tree(f, s->node)) continue;
        ASK(f->w_out[i], ask_op(f->plan.node[s->node].txid, s->vout, &f->w_out[i], out));
    }
#undef ASK
    return st;
}

/* The place a report about an outpoint goes: its spend, and its watch. */
static gz_xhr_spend_t *spend_at(rec_t *f, const gz_outpoint_t *op, uint8_t **w)
{
    uint32_t vout;
    for (uint32_t i = 0; i < f->plan.n_nodes; i++)
        if (same(input_of(f, i, &vout), op->txid) && vout == op->vout) {
            *w = &f->w_in[i];
            return &f->in[i];
        }
    for (uint32_t i = 0; i < f->plan.n; i++)
        if (same(f->plan.node[f->plan.seat[i].node].txid, op->txid) && f->plan.seat[i].vout == op->vout) {
            *w = &f->w_out[i];
            return &f->out[i];
        }
    return NULL;
}

/* The height of a confirmed spend, for the dates that count from it. Without the source's word it is counted back
 * from the tip: for the height alone, never for a depth, which is the count told (chain_fact). */
static uint32_t height_of(const gz_node_t *c, const gz_chain_event_t *ev)
{
    if (ev->confirmations == 0) return 0;                                             /* RULE-NODE:REC_CONFIRMED_ONLY */
    if (ev->height) return ev->height;
    return c->rec->tip >= ev->confirmations ? c->rec->tip - ev->confirmations + 1u : 1u;
}

static void chain_fact(gz_node_t *c, rec_t *f, const gz_chain_event_t *ev)
{
    uint8_t *w = NULL;
    gz_xhr_spend_t *s;
    int word = ev->kind == GZ_CHAIN_WATCH_SYNCED || ev->kind == GZ_CHAIN_WATCH_FAILED || ev->kind == GZ_CHAIN_WATCH_PENDING;
    if (ev->kind == GZ_CHAIN_TX_CONFIRMED || ev->kind == GZ_CHAIN_TX_UNCONFIRMED || (word && ev->is_tx)) {
        if (!same(ev->txid, f->fund_txid)) return;
        if (word) f->w_fund = ev->kind == GZ_CHAIN_WATCH_SYNCED ? W_ANSWERED : ev->kind == GZ_CHAIN_WATCH_FAILED ? W_FAILED : W_ASKED;
        else f->fund_height = ev->kind == GZ_CHAIN_TX_CONFIRMED ? height_of(c, ev) : 0;
        return;
    }
    if (!(s = spend_at(f, &ev->outpoint, &w))) return;
    if (word) {
        *w = ev->kind == GZ_CHAIN_WATCH_SYNCED ? W_ANSWERED : ev->kind == GZ_CHAIN_WATCH_FAILED ? W_FAILED : W_ASKED;
        return;
    }
    memset(s, 0, sizeof *s);
    if (ev->kind == GZ_CHAIN_OUTPOINT_SPENT && (s->height = height_of(c, ev)) != 0) {
        memcpy(s->txid, ev->txid, 32);
        s->conf = ev->confirmations;                                                  /* RULE-NODE:REC_DEPTH_TOLD */
    }
}

/* ---- the channels ------------------------------------------------------------------ */

/* The output member i's channel is: the plan's own, so the channel of the attempt this plan is for. */
static gz_outpoint_t seat_op(const rec_t *f, uint32_t i)
{
    gz_outpoint_t op;
    memcpy(op.txid, f->plan.node[f->plan.seat[i].node].txid, 32);
    op.vout = f->plan.seat[i].vout;
    return op;
}

static void read_chan(gz_node_t *c, rec_t *f, uint32_t i)
{
    struct rec_mem *m = c->rec;
    gz_xhr_chan_t *d = &m->chan[i];
    const gz_outpoint_t op = seat_op(f, i);
    int ok;
    memset(d, 0, sizeof *d);
    ok = m->port.read ? m->port.read(m->port.ctx, f->plan.scope, i, f->script[i], d, m->chan_tx[i], sizeof m->chan_tx[i])
                      : gz_chp_rec_read(c, f->plan.scope, f->key[i], &op, f->script[i], &m->held, &m->held_work, d,
                                        m->chan_tx[i], sizeof m->chan_tx[i]);
    if (!ok) memset(d, 0, sizeof *d);
    /* stopped by something other than this recovery: it failed, or its close request is saved (H6) */
    d->now = (uint8_t)(d->stopped && f->x.m[i].started_at == 0);
    if (f->epoch != epoch_now(c) || c->restored) d->may_publish = 0;                  /* RULE-NODE:REC_RESTORED_NEVER */
}

/* The channel part's step of a stop, in this bracket: its save stands in the list before anything sent after it. */
static gz_status_t stop_inline(gz_node_t *c, int eng, gz_action_list_t *out)
{
    (void)eng;
    return gz_chp_rec_stop(c, c->rec->stop_scope, c->rec->stop_key, &c->rec->stop_op, out);
}

static gz_status_t stop_chan(gz_node_t *c, rec_t *f, uint32_t i, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    size_t used = out->used;
    gz_status_t st;
    if (m->port.stop) {
        m->port.stop(m->port.ctx, f->plan.scope, i);
        return GZ_OK;
    }
    if (!c->chp_on) return GZ_OK;
    m->stop_scope = f->plan.scope;
    m->stop_key = f->key[i];
    m->stop_op = seat_op(f, i);
    st = gz_c_slot_inline(c, ENG_CHAN, stop_inline, out);
    c->nested_bytes += out->used - used;                      /* the channel part's own bytes: no engine's bound, but
                                                               * this step's room all the same (act_room) */
    return st;
}

/* ---- the notice ------------------------------------------------------------------------ */

/* The key of member i's link: its contribution key, by its channel. The plan has the tree's factory key only, which no link
 * has. A test's port stands for the channel part, and then the plan's key for the link's too. */
static int link_key(gz_node_t *c, const rec_t *f, uint32_t i, uint8_t out[33])
{
    const gz_outpoint_t op = seat_op(f, i);
    if (c->rec->port.read) {
        memcpy(out, f->key[i], 33);
        return 1;
    }
    return gz_chp_rec_link_key(c, f->plan.scope, f->key[i], &op, out);                 /* RULE-NODE:REC_NOTICE_LINK */
}

gz_status_t gz_rec_send_notice(const gz_link_t *l, const uint8_t scope[32], uint32_t from, uint32_t by, uint8_t why, int *sent,
                               gz_action_list_t *out)
{
    gz_action_t a = { .kind = GZ_ACTION_SEND };
    uint8_t b[GZ_XF_NOTICE_MSG_LEN];
    *sent = gz_xf_notice_msg_encode(from, by, why, b, sizeof b) == sizeof b;
    if (!*sent) return GZ_OK;
    a.u.send.link = *l;
    a.u.send.kind = (uint16_t)GZ_XF_NOTICE_KIND;
    memcpy(a.u.send.scope, scope, 32);
    a.u.send.records.data = b;
    a.u.send.records.len = sizeof b;
    return gz_action_list_add(out, &a);
}

static gz_status_t send_note(gz_node_t *c, rec_t *f, uint32_t i, gz_action_list_t *out)
{
    gz_link_t l;
    gz_status_t st;
    int k, sent;
    memset(&l, 0, sizeof l);
    if (!f->note[i].have || f->note[i].sent || !c->cfg.keys.host_pub(c->cfg.keys.ctx, l.local.key)) return GZ_OK;
    if (!link_key(c, f, i, l.remote.key)) return GZ_OK;
    k = np_conn_find(c, &l);
    if (k < 0 || !c->np.conns[k].connected || c->np.conns[k].closing) return GZ_OK;
    st = gz_rec_send_notice(&l, f->plan.scope, f->note[i].from, f->note[i].by, f->note[i].why, &sent, out);
    if (!sent) return gz_c_bug(c, ENG_EXIT);
    f->note[i].sent = 1;
    return st;
}

gz_status_t gz_rec_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    if (!c->rec) return GZ_OK;
    for (size_t j = 0; j < GZ_REC_MAX; j++) {
        rec_t *f = &c->rec->f[j];
        for (uint32_t i = 0; f->used && i < f->plan.n && st == GZ_OK; i++) {
            uint8_t key[33];
            if (!link_key(c, f, i, key) || memcmp(key, ev->u.peer.link.remote.key, 33) != 0) continue;
            f->note[i].sent = 0;                                                      /* RULE-NODE:REC_NOTICE_AGAIN */
            if (ev->kind == GZ_EVENT_PEER_CONNECTED) st = send_note(c, f, i, out);
        }
    }
    return st;
}

/* The member: a hint, on its own link with the host of a channel it holds there. A line, and the person is shown what
 * the host said; no date, no exit, no payment and no record reads it (messages.md 15.1). */
gz_status_t gz_rec_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    uint32_t from, by;
    uint8_t why;
    line_t t;
    gz_status_t st;
    if (c->cfg.host || !gz_chp_rec_peer(c, ev->u.message.scope, &ev->u.message.link)) return np_log(c, out, "rec-notice-dropped");
    if (!gz_xf_notice_msg_decode(ev->u.message.records.data, ev->u.message.records.len, &from, &by, &why))
        return np_log(c, out, "rec-notice-bad");
    l_head(&t, "rec-notice", ev->u.message.scope, -1);
    l_str(&t, " from=");
    l_u64(&t, from);
    l_str(&t, " by=");
    l_u64(&t, by);
    l_str(&t, why == GZ_XF_WHY_CHANNEL_FAILED ? " why=channel_failed" : " why=end_of_life");
    if ((st = np_log(c, out, t.s)) != GZ_OK) return st;
    return gz_chp_rec_hint(c, ev->u.message.scope, &ev->u.message.link, from, by, why, out);
}

/* ---- a round ------------------------------------------------------------------------------ */

/* The earliest last start the chain has not passed, of the members not started and still under the tree: past it, the
 * clock alone never goes (gz_tdl_cap). One the chain has passed is missed, whatever the clock says of the others. */
static uint32_t last_start(const gz_node_t *c, const rec_t *f)
{
    uint32_t last = 0, h, seen = gz_tdl_view(&c->rec->tdl);
    for (uint32_t i = 0; i < f->plan.n; i++) {
        gz_xhr_where_t w;
        if (f->x.m[i].started_at || !gz_xhr_where(&f->x, &c->rec->view, i, &w) || w.place != GZ_XHR_AT_TREE) continue;
        h = gz_xhr_force_by(&f->x, &c->rec->view, i);
        if (h >= seen && h != 0 && (last == 0 || h < last)) last = h;                 /* RULE-NODE:REC_CAP */
    }
    return last;
}

static void make_view(gz_node_t *c, rec_t *f)
{
    gz_xhr_view_t *v = &c->rec->view;
    uint32_t t_dl = gz_tdl_now(&c->rec->tdl, &c->rec->rules, now_s(c));
    memset(v, 0, sizeof *v);
    v->synced = (uint8_t)(c->rec->synced && f->all);                                  /* RULE-NODE:REC_ANSWERED */
    v->tip = c->rec->tip;
    v->funding_height = f->fund_height;
    v->in = f->in;
    v->out = f->out;
    v->chan = c->rec->chan;
    for (uint32_t i = 0; i < f->plan.n; i++) read_chan(c, f, i);
    v->t_dl = t_dl ? gz_tdl_cap(&c->rec->tdl, t_dl, last_start(c, f)) : 0;
}

static const char *place_word(gz_xhr_place_t p)
{
    switch (p) {
    case GZ_XHR_AT_LOCAL: return "own_commitment";
    case GZ_XHR_AT_REMOTE: return "member_commitment";
    case GZ_XHR_AT_OLD: return "old_commitment";
    case GZ_XHR_AT_CLOSED: return "closed";
    case GZ_XHR_AT_PAYOUT: return "payout";
    case GZ_XHR_AT_UNKNOWN: return "unknown";
    default: return "tree";
    }
}

const char *gz_rec_why_word(gz_xhr_why_t w)
{
    switch (w) {
    case GZ_XHR_WHY_NO_COMMIT: return "no_commitment";
    case GZ_XHR_WHY_BEHIND: return "restored_or_behind";
    case GZ_XHR_WHY_REVOKED: return "revoked";
    case GZ_XHR_WHY_ROLLED_BACK: return "rolled_back";
    case GZ_XHR_WHY_OLD_STATE: return "member_published_old_state";
    case GZ_XHR_WHY_UNKNOWN_SPEND: return "unknown_spend";
    case GZ_XHR_WHY_NO_DATE: return "no_date";
    default: return "none";
    }
}

/* The person's item on the host's screen (GET /status): the sum of those outputs, while there are any. */
static gz_status_t say_unswept(gz_node_t *c, rec_t *f, uint64_t sat, gz_action_list_t *out)
{
    static const char H[] = "0123456789abcdef";
    char id[24] = "att_hr_";
    if (sat == f->unswept) return GZ_OK;
    f->unswept = sat;
    for (size_t i = 0; i < 8; i++) {
        id[7 + 2 * i] = H[f->fund_txid[i] >> 4];
        id[8 + 2 * i] = H[f->fund_txid[i] & 15];
    }
    id[23] = 0;
    return gz_view_attention_unswept(c, id, f->fund_txid, sat, out);
}

/* Where each member's part of the host's coins came to, once each time it changes. In an output only the host can spend
 * the recovery stops: no signer purpose sweeps it yet (0x0615, D-hostrec-1), and the line says so. */
static gz_status_t say_places(gz_node_t *c, rec_t *f, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    uint64_t sat = 0;
    for (uint32_t i = 0; i < f->plan.n && st == GZ_OK; i++) {
        gz_xhr_where_t w;
        line_t t;
        if (!gz_xhr_where(&f->x, &c->rec->view, i, &w)) continue;
        if (w.place == GZ_XHR_AT_LOCAL || w.place == GZ_XHR_AT_REMOTE || w.place == GZ_XHR_AT_OLD) sat += w.value;
        if (f->place[i] == (uint8_t)(w.place + 1)) continue;
        if (f->place[i] == 0 && w.place == GZ_XHR_AT_TREE) continue;
        f->place[i] = (uint8_t)(w.place + 1);
        l_head(&t, "rec-coins", f->plan.scope, (int32_t)i);
        l_str(&t, " at=");
        l_str(&t, place_word(w.place));
        if (w.place == GZ_XHR_AT_LOCAL || w.place == GZ_XHR_AT_REMOTE || w.place == GZ_XHR_AT_OLD) {
            l_str(&t, " sat=");
            l_u64(&t, w.value);
            l_str(&t, " from=");
            l_u64(&t, w.spend_from);
            l_str(&t, " sweep=not_built_yet");                                        /* RULE-NODE:REC_NO_SWEEP_SAID */
        }
        st = np_log(c, out, t.s);
    }
    return st == GZ_OK ? say_unswept(c, f, sat, out) : st;                            /* RULE-NODE:REC_UNSWEPT_TOLD */
}

/* What is confirmed FINAL_DEPTH deep is not sent again, by a round of the clock or at a new tip either: the engine, which
 * decides a depth at a synced tip only, asks for it in every other round. Deep by the source's own last count of that
 * spend, which the watch takes back when the spend leaves the chain: no tip of the view's is used, so one T_dl doubts
 * (exit_tdl.c) ends no resending (rev449a L-4). */
static int deep(const gz_node_t *c, const rec_t *f, const gz_xhr_act_t *a)
{
    const gz_xhr_spend_t *s = a->node < 0 ? &f->out[a->member] : &f->in[a->node];
    (void)c;
    return s->height != 0 && same(s->txid, a->txid) && s->conf >= GZ_XHR_FINAL_DEPTH;
}

static gz_status_t do_send(gz_node_t *c, const gz_xhr_act_t *a, gz_action_list_t *out)
{
    gz_action_t b;
    memset(&b, 0, sizeof b);
    if (a->len > GZ_XHR_MAX_COMMIT) return gz_c_bug(c, ENG_EXIT);
    if (!a->child_len) {
        b.kind = GZ_ACTION_BROADCAST;
        b.u.broadcast.tx.data = a->tx;
        b.u.broadcast.tx.len = a->len;
        return gz_action_list_add(out, &b);
    }
    memcpy(c->rec->txs, a->tx, a->len);
    memcpy(c->rec->txs + a->len, a->child, a->child_len);
    b.kind = GZ_ACTION_BROADCAST_PACKAGE;
    b.u.broadcast_package.txs.data = c->rec->txs;
    b.u.broadcast_package.txs.len = a->len + a->child_len;
    b.u.broadcast_package.parent_len = (uint32_t)a->len;
    return gz_action_list_add(out, &b);
}

static gz_status_t do_act(gz_node_t *c, rec_t *f, const gz_xhr_act_t *a, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    uint32_t i = a->member;
    gz_status_t st;
    line_t t;
    size_t n = 0;
    switch (a->kind) {
    case GZ_XHR_SAVE:
        if ((n = gz_xhr_encode(&f->x, m->rec, sizeof m->rec)) == 0) return gz_c_bug(c, ENG_EXIT);
        if ((st = save(out, GZ_REC_STATE, m->rec, n)) != GZ_OK) return st;            /* RULE-NODE:REC_SAVE_FIRST */
        gz_xhr_saved(&f->x);
        return GZ_OK;
    case GZ_XHR_NOTICE:
        f->note[i].have = 1;
        f->note[i].sent = 0;
        f->note[i].why = a->why_notice;
        f->note[i].from = a->force_from;
        f->note[i].by = a->force_by;
        l_head(&t, "rec-notice-due", f->plan.scope, (int32_t)i);
        l_str(&t, " from=");
        l_u64(&t, a->force_from);
        l_str(&t, " by=");
        l_u64(&t, a->force_by);
        if ((st = np_log(c, out, t.s)) != GZ_OK) return st;
        return send_note(c, f, i, out);
    case GZ_XHR_STOP:
        if ((st = stop_chan(c, f, i, out)) != GZ_OK) return st;
        read_chan(c, f, i);                                    /* the engine goes on once it reads the stop */
        return GZ_OK;
    case GZ_XHR_SEND: return deep(c, f, a) ? GZ_OK : do_send(c, a, out);
    case GZ_XHR_LOSS:
        n = gz_xf_end_loss_encode(f->plan.scope, i, a->capacity, a->balance, 0, a->height, m->rec, sizeof m->rec);
        if (!n) return gz_c_bug(c, ENG_EXIT);
        if ((st = save(out, GZ_REC_LOSS, m->rec, n)) != GZ_OK) return st;
        l_head(&t, "rec-end-loss", f->plan.scope, (int32_t)i);
        l_str(&t, " sat=");
        l_u64(&t, a->capacity - a->balance);
        return np_log(c, out, t.s);
    case GZ_XHR_LOSS_VOID: {
        uint8_t v[4];
        gz_put_u32(v, i);
        if (gz_rec_put(m->rec, sizeof m->rec, &n, 0, f->plan.scope, 32) != GZ_OK || gz_rec_put(m->rec, sizeof m->rec, &n, 2, v, 4) != GZ_OK)
            return gz_c_bug(c, ENG_EXIT);
        gz_put_u32(v, m->tip);
        if (gz_rec_put(m->rec, sizeof m->rec, &n, 4, v, 4) != GZ_OK) return gz_c_bug(c, ENG_EXIT);
        if ((st = save(out, GZ_REC_LOSS_VOID, m->rec, n)) != GZ_OK) return st;
        l_head(&t, "rec-end-loss-withdrawn", f->plan.scope, (int32_t)i);
        return np_log(c, out, t.s);
    }
    case GZ_XHR_ALERT:
        if (f->why[i] == a->why) return GZ_OK;                 /* said once, until it changes */
        /* after a start T_dl waits for the view, or for the clock's leave: not a fault yet */
        if (a->why == GZ_XHR_WHY_NO_DATE && mono(c) - m->start_ms < (uint64_t)m->rules.grace_s * 1000u + REC_TICK_MS) return GZ_OK;
        f->why[i] = a->why;
        l_head(&t, "rec-alert", f->plan.scope, (int32_t)i);
        l_str(&t, " why=");
        l_str(&t, gz_rec_why_word(a->why));
        return np_log(c, out, t.s);
    default: return GZ_OK;
    }
}

/* What the next act may add: a stop while any channel of the factory may still be stopped. */
static size_t act_room(const gz_node_t *c, const rec_t *f)
{
    for (uint32_t i = 0; i < f->plan.n; i++)
        if (!c->rec->chan[i].stopped) return REC_STOP_BYTES > REC_ACT_BYTES ? REC_STOP_BYTES : REC_ACT_BYTES;   /* RULE-NODE:REC_STOP_ROOM */
    return REC_ACT_BYTES;
}

/* One factory: its watches, then the engine's acts while the step has room for one more. *more: it had not. */
static gz_status_t run_one(gz_node_t *c, rec_t *f, int fresh, int again, int *more, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    gz_status_t st;
    size_t from = out->count;
    m->from_used = out->used;
    if ((st = watch(f, again, out)) != GZ_OK) return st;
    make_view(c, f);
    if (fresh) gz_xhr_round(&f->x);
    for (;;) {
        if (out->used - m->from_used + act_room(c, f) > XS_STEP_BYTES || out->count - from + REC_ACT_ACTIONS + 2u * GZ_REC_MAX_MEMBERS > XS_STEP_ACTIONS) {
            *more = 1;
            break;
        }
        if (gz_xhr_next(&f->x, &m->view, &m->act) == GZ_XHR_NONE) break;
        if ((st = do_act(c, f, &m->act, out)) != GZ_OK) return st;
    }
    return say_places(c, f, out);
}

static gz_status_t run(gz_node_t *c, int fresh, int again, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    gz_status_t st = GZ_OK;
    int more = 0;
    if (!any(c)) return GZ_OK;
    for (size_t j = 0; j < GZ_REC_MAX && st == GZ_OK; j++)
        if (m->f[j].used) st = run_one(c, &m->f[j], fresh, again, &more, out);
    if (st == GZ_OK) st = save_tip(c, out);
    if (fresh) m->round_ms = mono(c);
    if (st == GZ_OK) st = timer(c, more ? REC_SOON_MS : REC_TICK_MS, out);
    return st;
}

gz_status_t gz_rec_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    const gz_chain_event_t *e = &ev->u.chain;
    gz_status_t st;
    if (!c->rec) return GZ_OK;
    if (e->kind == GZ_CHAIN_NEW_TIP) {
        c->rec->tip = e->height;
        memcpy(c->rec->tip_hash, e->block_hash, 32);
        c->rec->synced = 0;
        gz_tdl_tip(&c->rec->tdl, &c->rec->rules, e->height, e->block_time, now_s(c));
        if ((st = save_tip(c, out)) != GZ_OK) return st;
        return run(c, 0, 1, out);
    }
    if (e->kind == GZ_CHAIN_TIP_SYNCED) {
        /* not a block replaced at that height (funding.c G-2) */
        c->rec->synced = e->height == c->rec->tip && same(e->block_hash, c->rec->tip_hash);   /* RULE-NODE:REC_SYNCED_THIS_BLOCK */
        return run(c, 1, 0, out);
    }
    st = GZ_OK;
    for (size_t j = 0; j < GZ_REC_MAX && st == GZ_OK; j++)
        if (c->rec->f[j].used) {
            chain_fact(c, &c->rec->f[j], e);
            st = watch(&c->rec->f[j], 0, out);                /* a step confirmed: what it pays, at once */
        }
    return st;
}

gz_status_t gz_rec_timer(gz_node_t *c, gz_action_list_t *out)
{
    if (!c->rec) return GZ_OK;
    return run(c, mono(c) - c->rec->round_ms >= REC_RESEND_MS, 0, out);            /* RULE-NODE:REC_CLOCK_ROUND */
}

/* A start: a plan whose lobby is still held is compared with its terms again, and a difference is damage: nothing starts.
 * A lobby no longer held is no reason to leave the host's coins: the plan was compared before it was saved. Then the
 * watches, and the first look soon after, when the channels are bound again. */
gz_status_t gz_rec_start(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    if (!c->rec || !any(c)) return GZ_OK;
    c->rec->tip = gz_tdl_view(&c->rec->tdl);
    for (size_t j = 0; j < GZ_REC_MAX && st == GZ_OK; j++)
        if (c->rec->f[j].used) {
            const char *why = terms_differ(c, &c->rec->f[j]);
            if (why == WHY_TERMS) return GZ_ERR_CORRUPT;                               /* RULE-NODE:REC_TERMS_AT_START */
            st = watch(&c->rec->f[j], 0, out);
        }
    c->rec->round_ms = mono(c) - REC_RESEND_MS;               /* the first tick is a round */
    return st == GZ_OK ? timer(c, REC_SOON_MS, out) : st;
}

/* Nothing of this plan was seen on chain, or begun, and its journal is this program's own. After a restore the journal
 * may be older than a sending: never, and the key epoch says so at every later start too. */
static int untouched(const gz_node_t *c, const rec_t *old)
{
    if (old->epoch != epoch_now(c) || c->restored) return 0;                          /* RULE-NODE:REC_REPLACE_RESTORED */
    if (old->fund_height) return 0;                                                   /* RULE-NODE:REC_REPLACE_SEEN */
    for (uint32_t i = 0; i < old->plan.n_nodes; i++)
        if (old->in[i].height) return 0;
    for (uint32_t i = 0; i < old->plan.n; i++)
        if (old->x.m[i].noticed_at || old->x.m[i].started_at || old->x.m[i].loss_at) return 0;   /* RULE-NODE:REC_REPLACE_BEGUN */
    return 1;
}

/* May the plan of `d` take the place of this earlier one (SOLO-SWITCHES.md rows 15 and 47)? Only while the earlier one
 * can never be needed. Its own lobby's: no funding of the lobby was ever saved as signed or sent, and the one planned now
 * is d's own. Another lobby's: every attempt of that lobby is over, none of them signed. And only once the chain view has
 * answered (answered()). */
static int may_replace(const gz_node_t *c, const rec_t *old, const gz_rec_def_t *d)
{
    gz_outpoint_t op;
    if (!untouched(c, old)) return 0;
    if (!same(old->plan.scope, d->scope)) return gz_fd_host_over(c, old->plan.scope);  /* RULE-NODE:REC_PLACE_OF_THE_DEAD */
    memcpy(op.txid, d->in->funding_txid, 32);
    op.vout = d->in->funding_vout;
    return gz_fd_host_never_sent(c, d->scope, &op);                                   /* RULE-NODE:REC_REPLACE_UNSENT */
}

/* The view has answered for this tip, the earlier funding among its questions: not asked yet is not "not there". */
static int answered(const gz_node_t *c, const rec_t *old)
{
    return c->rec->synced && old->w_fund == W_ANSWERED;                               /* RULE-NODE:REC_REPLACE_ANSWERED */
}

/* The place a plan of this lobby takes: its own earlier plan's, a free one, or else a dead lobby's (one the view has
 * answered about before one it has not). *old: the plan that gives way, or NULL. NULL: every place is held. */
static rec_t *place_for(gz_node_t *c, const uint8_t scope[32], rec_t **old)
{
    struct rec_mem *m = c->rec;
    rec_t *f = *old = find(c, scope);
    for (size_t i = 0; i < GZ_REC_MAX && !f; i++)
        if (!m->f[i].used) f = &m->f[i];
    if (f) return f;
    for (size_t i = 0; i < GZ_REC_MAX; i++)
        if (untouched(c, &m->f[i]) && gz_fd_host_over(c, m->f[i].plan.scope) && (!f || !answered(c, f))) f = &m->f[i];
    return *old = f;
}

/* The watches of a plan whose place was taken, given back. */
static gz_status_t unwatch(const rec_t *f, gz_action_list_t *out)
{
    gz_action_t a = { .kind = GZ_ACTION_UNWATCH };
    gz_status_t st = GZ_OK;
    uint32_t vout = 0;
    a.u.unwatch.is_tx = 1;
    memcpy(a.u.unwatch.what.txid, f->fund_txid, 32);
    if (f->w_fund != W_NONE) st = gz_action_list_add(out, &a);
    a.u.unwatch.is_tx = 0;
    for (uint32_t i = 0; i < f->plan.n_nodes && st == GZ_OK; i++) {
        if (f->w_in[i] == W_NONE) continue;
        memcpy(a.u.unwatch.what.txid, input_of(f, i, &vout), 32);
        a.u.unwatch.what.vout = vout;
        st = gz_action_list_add(out, &a);
    }
    return st;                           /* no channel output: those are watched once a tree transaction confirmed */
}

/* ---- before funding (exit.md 6.8) ------------------------------------------------------------ */

static const char WHY_LATER[] = "not_answered";

/* The plan of `d`, made and saved: one save in `out`, and nothing else. NULL, or why not, and then nothing is changed.
 * WHY_LATER: only the chain view's answer is missing. *replaced: m->was gave way to it. */
static const char *plan_saved(gz_node_t *c, const gz_rec_def_t *d, int *replaced, gz_action_list_t *out, gz_status_t *st)
{
    struct rec_mem *m = c->rec;
    rec_t *old, *f = place_for(c, d->scope, &old);
    const char *why;
    gz_bytes_t r;
    size_t n;
    *st = GZ_OK;
    if (m->follow && m->gave_way) return WHY_LATER;           /* the plan before this one still has watches to give back */   /* RULE-NODE:REC_ONE_GIVES_WAY */
    *replaced = 0;
    if (old && !may_replace(c, old, d)) return "already_planned";
    if (old && !answered(c, old)) return WHY_LATER;
    if (!f) return "recovery_full";
    if (d->in->n_members > GZ_REC_MAX_MEMBERS || d->n_nodes > GZ_REC_MAX_NODES || d->n_nodes == 0 || d->in->n_members == 0)
        return "too_large";
    if ((n = inputs_encode(d, epoch_now(c), old, m->rec, sizeof m->rec)) == 0) return "too_large";
    r.data = m->rec;
    r.len = n;
    if (old) m->was = *old;
    if ((why = rebuild(c, r, f)) != NULL || (why = terms_differ(c, f)) != NULL) {   /* RULE-NODE:REC_PLAN_BEFORE_FUNDING */
        if (old) *f = m->was;                                 /* the earlier plan stands */
        else memset(f, 0, sizeof *f);
        return why;
    }
    *st = save(out, GZ_REC_INPUTS, m->rec, n);
    if (*st != GZ_OK) {                                       /* no record: no plan in memory either, or the earlier one */
        if (old) *f = m->was;
        else memset(f, 0, sizeof *f);
        return "not_saved";
    }
    f->used = 1;
    *replaced = old != NULL;
    return NULL;
}

/* A plan just saved: the watches of the one it replaced given back, its own set, and its first round. */
static gz_status_t plan_follow(gz_node_t *c, int replaced, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    if (replaced) st = unwatch(&c->rec->was, out);                                    /* RULE-NODE:REC_REPLACE_UNWATCH */
    return st == GZ_OK ? run(c, 1, 0, out) : st;
}

gz_status_t gz_rec_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    const gz_rec_def_t *d;
    const char *why;
    gz_status_t st;
    int replaced;
    if (!m) return np_command_result(out, cmd, 503, "recovery_unavailable");
    d = m->armed;
    m->armed = NULL;
    if (!d) return np_command_result(out, cmd, 409, "not_armed");
    why = plan_saved(c, d, &replaced, out, &st);
    if (st != GZ_OK) return st;
    if (why) return np_command_result(out, cmd, 409, why == WHY_LATER ? "already_planned" : why);
    if ((st = plan_follow(c, replaced, out)) != GZ_OK) return st;
    return np_command_result(out, cmd, 200, NULL);
}

/* ---- the creation round (SOLO-SWITCHES.md rows 13 and 14) --------------------------------------
 *
 * NO FUNDING IS SIGNED WITHOUT A SAVED PLAN. The check before funding (exitslot.c gz_xs_check) asks here for a solo tree:
 * the plan is made from the round alone, and its one save stands in the list before the lobby's Funding, and so before
 * the funding's signature. Its watches follow in the same event, in a bracket of the exit area (gz_rec_after). */

static const char WAITS[] = "exit-plan-waits";

static rec_wait_t *wait_of(gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < GZ_REC_MAX; i++)
        if (c->rec->wait[i].on && same(c->rec->wait[i].scope, scope)) return &c->rec->wait[i];
    return NULL;
}

static int wait_on(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r)
{
    rec_wait_t *w = NULL;
    for (size_t i = 0; i < GZ_REC_MAX && !w; i++)
        if (!c->rec->wait[i].on) w = &c->rec->wait[i];
    if (!w) return 0;
    memset(w, 0, sizeof *w);
    w->on = 1;
    memcpy(w->scope, scope, 32);
    memcpy(w->round, r->id, 32);
    memcpy(w->check, r->check_id, 32);
    w->attempt = r->attempt;
    w->since = mono(c);
    return 1;
}

static int wait_over(const gz_node_t *c, const rec_wait_t *w) { return mono(c) - w->since >= REC_WAIT_MS; }   /* RULE-NODE:REC_WAIT_ENDS */

/* The name a refusal of plan_saved has in the lobby's line. plan_of_round and round_whole have answered every other cause
 * by then, by a name of their own; one that came here all the same is refused by the last name. */
static const char *refusal(const char *why)
{
    static const struct { const char *why, *name; } T[] = {
        { "already_planned", "exit-plan-refused-planned" },   { "recovery_full", "exit-plan-refused-recovery-full" },
        { "signature", "exit-plan-refused-signature" },       { "dates", "exit-plan-refused-dates" },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        size_t n = 0;
        while (T[i].why[n] && T[i].why[n] == why[n]) n++;
        if (T[i].why[n] == why[n]) return T[i].name;
    }
    return "exit-plan-refused-recovery";
}

/* One final signature over the digest of what it signs, by the key of the output spent. */
static int signed_by(const gz_node_t *c, const uint8_t script[34], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    return script[0] == 0x51 && script[1] == 0x20 && secp256k1_xonly_pubkey_parse(c->cfg.secp, &pk, script + 2) &&
           secp256k1_schnorrsig_verify(c->cfg.secp, sig, msg, 32, &pk);
}

static int item_is(const gz_sign_round_t *r, size_t k, const uint8_t *tx, size_t len)
{
    return r->def.items[k].tx_len == len && memcmp(gz_sign_item_tx(&r->def, (uint16_t)k), tx, len) == 0;
}

/* The round against the tree its own proposal gives (m->tree) and that tree's payouts (m->ps): every item is one of them,
 * byte for byte and in order, and has its final signature. The tree's are checked again where the plan is made. */
static const char *round_whole(gz_node_t *c, const gz_sign_round_t *r, const gz_tree_proposal_t *p)
{
    struct rec_mem *m = c->rec;
    const size_t nn = m->tree.n_nodes;
    uint8_t fund[32];
    /* the funding whose signature comes next is the one this tree spends: the proposal's own bytes (H1 compares them) */
    if (!p->funding_tx || !p->funding_tx_len) return "exit-plan-refused-funding";
    gz_tx_txid(p->funding_tx, p->funding_tx_len, fund);
    if (!same(fund, p->funding_txid) || !same(r->def.funding_txid, fund) || r->def.funding_vout != p->funding_vout)
        return "exit-plan-refused-funding";                                           /* RULE-NODE:REC_ROUND_FUNDING */
    if (r->def.n_items != nn + m->ps.n) return "exit-plan-refused-tree";              /* RULE-NODE:REC_ROUND_COUNT */
    for (size_t k = 0; k < r->def.n_items; k++)
        if (!r->have_final[k]) return "exit-plan-refused-unsigned";                   /* RULE-NODE:REC_ROUND_SIGNED */
    for (size_t k = 0; k < nn; k++)
        if (!item_is(r, k, m->tree.node[k].tx, m->tree.node[k].tx_len)) return "exit-plan-refused-tree";   /* RULE-NODE:REC_ROUND_TREE */
    for (size_t j = 0; j < m->ps.n; j++) {
        uint8_t txid[32], msg[32];
        size_t len = 0;
        if (gz_payout_tx(&m->ps, &m->ps.p[j], p->payout_scripts, m->payout, sizeof m->payout, &len, txid, msg) != GZ_PAYOUT_OK ||
            !item_is(r, nn + j, m->payout, len))
            return "exit-plan-refused-payouts";                                       /* RULE-NODE:REC_ROUND_PAYOUTS */
        if (!signed_by(c, m->ps.p[j].spent_script, msg, r->final_sig[nn + j])) return "exit-plan-refused-signature";   /* RULE-NODE:REC_ROUND_PAYOUT_SIG */
    }
    return NULL;
}

/* The definition, from the round and its lobby's terms; then the plan. */
static const char *plan_of_round(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const gz_tree_proposal_t *p,
                                 gz_action_list_t *out, gz_status_t *st)
{
    struct rec_mem *m = c->rec;
    gz_tree_params_t prm;
    gz_tree_build_in_t in;
    gz_rec_def_t d;
    const char *why;
    uint32_t n, x;
    int i = gz_route_slot_by_scope(c, scope);
    if (i < 0 || c->slots[i].kind != SLOT_KIND_LOBBY || !c->slots[i].host) return "exit-plan-refused-no-lobby";
    if (!same(r->def.outer_digest, scope) || p->n_participants < 2 || p->n_participants != r->def.n_participants || !p->payout_scripts ||
        p->n_payout_scripts != p->n_participants - 1u || p->end_height != r->def.end_height || gz_tree_solo_records(p) != GZ_CHK_OK)
        return "exit-plan-refused-proposal";                                          /* RULE-NODE:REC_ROUND_PROPOSAL */
    n = (uint32_t)p->n_participants - 1u;
    if (n > GZ_REC_MAX_MEMBERS) return "exit-plan-refused-too-large";                 /* RULE-NODE:REC_ROUND_SIZE */
    if (gz_ct_solo_terms(&c->slots[i].lobby.h.terms, n, p->tree_feerate, p->fixed_levels, p->funding_amount, &prm) != GZ_CT_TERMS_SAME)
        return "exit-plan-refused-terms";                                             /* RULE-NODE:REC_ROUND_TERMS */
    for (uint32_t k = 0; k < n; k++) memcpy(m->keys[k], p->participants[k + 1u].factory_key, 33);
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    in.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
    in.spare_rule = GZ_TREE_SPARE_RULE_0;
    in.capacity = prm.capacity;
    in.levels = prm.levels;
    in.n_levels = prm.n_levels;
    in.fixed_levels = p->fixed_levels;
    in.n_members = n;
    in.host_key = p->participants[0].factory_key;
    in.member_keys = (const uint8_t(*)[33])m->keys;
    in.end_height = p->end_height;
    in.tree_feerate = p->tree_feerate;
    in.lstock_csv = p->lstock_delay;
    memcpy(in.funding_txid, p->funding_txid, 32);
    in.funding_vout = p->funding_vout;
    in.funding_amount = p->funding_amount;
    if (gz_tree_build(&in, c->cfg.tree_crypto, &m->tree) != GZ_TREE_B_OK) return "exit-plan-refused-tree";
    if (m->tree.n_nodes > GZ_REC_MAX_NODES) return "exit-plan-refused-too-large";
    if (gz_tree_payouts(&m->tree, p->end_height, p->tree_feerate, &m->ps) != GZ_PAYOUT_OK) return "exit-plan-refused-payouts";
    if ((why = round_whole(c, r, p)) != NULL) return why;
    for (size_t k = 0; k < m->tree.n_nodes; k++) memcpy(m->sigs[k], r->final_sig[k], 64);
    memset(&d, 0, sizeof d);
    d.scope = scope;
    d.in = &in;
    d.sigs = (const uint8_t(*)[64])m->sigs;
    d.n_nodes = m->tree.n_nodes;
    d.scripts = p->payout_scripts;
    d.payout_rate = p->tree_feerate;
    d.end_height = p->end_height;
    gz_xf_consts_signet(&d.k, 0);
    /* E_wd is in no record of the round: E less the solo placement's distance, which the host put between them
     * (exit.md 4.4a; D-planfirst-2) */
    x = (d.k.B - 1u) + ((uint32_t)p->fixed_levels + 1u) * d.k.A + d.k.M_host;         /* RULE-NODE:REC_ROUND_WIND_DOWN */
    if (d.end_height <= x) return "exit-plan-refused-dates";
    d.wind_down = d.end_height - x;
    why = plan_saved(c, &d, &m->gave_way, out, st);
    return !why ? NULL : why == WHY_LATER ? WAITS : refusal(why);
}

const char *gz_rec_check(gz_node_t *c, const uint8_t scope[32], const gz_sign_round_t *r, const gz_tree_proposal_t *p,
                         gz_action_list_t *out, gz_status_t *st)
{
    const char *why;
    rec_wait_t *w;
    *st = GZ_OK;
    if (!c->rec) return "exit-plan-refused-no-recovery";                              /* RULE-NODE:REC_NEEDED */
    why = plan_of_round(c, scope, r, p, out, st);
    w = wait_of(c, scope);
    if (why == WAITS) {
        if (w ? !wait_over(c, w) : wait_on(c, scope, r)) return WAITS;
        why = w ? "exit-plan-refused-chain-silent" : "exit-plan-refused-recovery-full";
    }
    if (w) w->on = 0;
    if (!why) c->rec->follow = 1;
    return why;
}

int gz_rec_waits(const char *why) { return why == WAITS; }

/* A start hands the lobby's saved start over again. Its attempt is acked by all, and the lobby is not in Funding: the plan
 * was waiting for the chain view when the program ended. It waits again; no new round and no new funding is begun. */
int gz_rec_wait_resume(gz_node_t *c, const uint8_t scope[32], const uint8_t check[32], uint32_t attempt)
{
    if (!c->rec || !c->sign_on || c->restored) return 0;                              /* RULE-NODE:REC_WAIT_NOT_RESTORED (H13) */
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        unsigned k = 1;
        if (r->state != GZ_SIGN_ROUND_DONE && r->state != GZ_SIGN_ROUND_COMPLETE) continue;
        if (!same(r->def.outer_digest, scope) || !same(r->check_id, check) || r->attempt != attempt || !gz_xs_solo_round(c, r, NULL)) continue;
        while (k < r->def.n_participants && gz_pset_has(&r->acked, k)) k++;
        if (k == r->def.n_participants) return wait_of(c, scope) != NULL || wait_on(c, scope, r);
    }
    return 0;
}

/* The factory that went live is the one the recovery has a plan for. */
int gz_rec_planned(gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *funding)
{
    const rec_t *f = find(c, scope);
    return f && same(f->fund_txid, funding->txid) && f->fund_vout == funding->vout;    /* RULE-NODE:REC_LIVE_PLANNED */
}

/* The lobby of this scope is this host's own, still in Signing: an attempt of it may wait. */
static int still_signing(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    return i >= 0 && c->slots[i].kind == SLOT_KIND_LOBBY && c->slots[i].host && c->slots[i].lobby.h.state == GZ_LOBBY_SIGNING;   /* RULE-NODE:REC_WAIT_LOBBY */
}

/* A waiting attempt: over with its lobby (the person ended it), and its funding's plan released; else its outcome again. */
static gz_status_t wait_step(gz_node_t *c, int eng, gz_action_list_t *out)
{
    rec_wait_t *w = &c->rec->wait[c->rec->wait_at];
    gz_sign_outcome_t o;
    (void)eng;
    if (!still_signing(c, w->scope)) {
        w->on = 0;
        return gz_fd_host_drop(c, w->scope, out);
    }
    memset(&o, 0, sizeof o);
    o.kind = GZ_SIGN_OUTCOME_FUNDING;
    o.scope = w->scope;
    o.check_id = w->check;
    o.round_id = w->round;
    o.attempt = w->attempt;
    o.released = 1;
    return gz_sg_outcome(c, &o, out);
}

static gz_status_t follow_step(gz_node_t *c, int eng, gz_action_list_t *out)
{
    (void)eng;
    c->rec->follow = 0;
    return plan_follow(c, c->rec->gave_way, out);
}

/* One more step fits beside what the event already holds; else it is taken at the next event (the saves' own
 * confirmations are events). */
static int after_room(const gz_action_list_t *out)
{
    return out->n_slots - out->count >= GZ_REC_MAX * XS_STEP_ACTIONS + LS_MAX_STEP_ACTIONS &&
           out->n_bytes - out->used >= GZ_REC_MAX * XS_STEP_BYTES + LS_MAX_STEP_BYTES;
}

/* The end of every event: the attempts that wait, once the view has answered for its tip, or the time is over, or their
 * lobby is; then the watches of a plan saved in this event. */
gz_status_t gz_rec_after(gz_node_t *c, gz_action_list_t *out)
{
    struct rec_mem *m = c->rec;
    gz_status_t st = GZ_OK;
    if (!m) return GZ_OK;
    for (size_t j = 0; j < GZ_REC_MAX && st == GZ_OK; j++) {
        const rec_wait_t *w = &m->wait[j];
        rec_t *old;
        if (!w->on || m->follow || !after_room(out)) continue;
        (void)place_for(c, w->scope, &old);                   /* the plan it waits about */
        if (still_signing(c, w->scope) && old && !answered(c, old) && !wait_over(c, w)) continue;
        m->wait_at = j;
        st = gz_c_own_bracket(c, ENG_SIGN, wait_step, out);
    }
    if (st == GZ_OK && m->follow && after_room(out)) st = gz_c_own_bracket(c, ENG_EXIT, follow_step, out);   /* RULE-NODE:REC_PLAN_WATCHED */
    return st;
}

void gz_node_rec_arm(gz_node_t *c, const gz_rec_def_t *d) { if (c && c->rec) c->rec->armed = d; }
void gz_node_rec_channels(gz_node_t *c, const gz_rec_channels_t *p) { if (c && c->rec && p) c->rec->port = *p; }
void gz_node_rec_rules(gz_node_t *c, const gz_tdl_rules_t *r) { if (c && c->rec && r) c->rec->rules = *r; }
uint32_t gz_node_rec_t_dl(gz_node_t *c) { return c && c->rec ? gz_tdl_now(&c->rec->tdl, &c->rec->rules, now_s(c)) : 0; }

int gz_node_rec_status(gz_node_t *c, const uint8_t scope[32], uint32_t i, gz_rec_status_t *o)
{
    rec_t *f = c ? find(c, scope) : NULL;
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    if (!f || i >= f->plan.n) return 0;
    make_view(c, f);
    o->noticed_at = f->x.m[i].noticed_at;
    o->started_at = f->x.m[i].started_at;
    o->loss_at = f->x.m[i].loss_at;
    o->notice_from = f->note[i].have ? f->note[i].from : 0;
    o->notice_by = f->note[i].have ? f->note[i].by : 0;
    o->notice_sent = f->note[i].sent;
    o->force_by = gz_xhr_force_by(&f->x, &c->rec->view, i);
    o->why = f->why[i];
    return gz_xhr_where(&f->x, &c->rec->view, i, &o->where);
}

#endif
