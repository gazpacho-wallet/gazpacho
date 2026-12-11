/* The channel part: a channel engine per live seat and hosted leaf, behind
 * the composite (docs/SLICE-2-PLAN.md SL2-E1a), and the member's watch on
 * its channels' outputs through the chain port (SL2-E1b). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * AREA 0x0005 (journal.md 9.2). Its records:
 *   0x00050002 channel_open   the channel's fixed part: role, scope, peer, the
 *                             slot's key pair, the channel index, both sides'
 *                             keys, the member's payout script, the leaf
 *                             kickoff and leaf transaction (the signer binds
 *                             again from them at every start)
 *   0x00050006 .. 0x00050014  one per engine batch (S5, S1, S2, S3, S4, the
 *                             host's local secrets, a status), by the batch's
 *                             first record of channel.md 9.4: the channel id,
 *                             the engine's flags, the saved state, and with S3
 *                             the revoked number, the penalty-file entry and
 *                             the guard's revoked_high
 * Field numbers are this part's until the code tables (journal.md open point
 * 3); the saved state is the engine's gz_che_persist_t as bytes, checked by
 * size, magic and role at load.
 *
 * MESSAGES: kinds 1024 to 1052 (messages.md 14), routed here by kind (route.c),
 * taken only from the channel's peer key and under its scope; a message the
 * channel cannot take is dropped and counted, never a node error (node.h, the
 * engine rule). Each engine call's actions are carried out in its order: a
 * save before the sends that depend on it (channel.md 9.4).
 *
 * THE WATCH (member): the funding output (the leaf's output 0) is watched
 * from the opening and set again at every start, to CHP_BURY deep; a spend
 * is handed to the penalty file (gazpacho/channel_watch.h). At a breach
 * every penalty is BROADCAST at once and again at every new tip (exit.md
 * 5.4) until its input is spent with a confirmation; its input is watched,
 * and once that spend is CHP_BURY deep the penalty is forgotten and the
 * slot freed. A payment output spent by its HTLC transaction starts that
 * output's second-stage penalty the same way. The funding output's spender
 * replaced (in the mempool, or by a reorganisation) ends the breach and
 * frees its watches. The retry set is memory only: at a start the chain
 * port answers every watch anew, which rebuilds it. Fail closed: a member
 * whose file has no room for two more revocations takes no message that
 * could lead it to sign another host commitment (chan-watch-full), so no
 * revocation it cannot keep is ever accepted.
 *
 * NOT HERE YET: the opening inside the creation round (SL2-B9; until then a
 * test-build command opens a channel over a stand-in leaf, below), the
 * host's own watch and penalties (10.4), the claims' transactions (SL2-D3b:
 * reported here), the tower blobs (SL2-B7), the guard record of R6 (the
 * revoked_high is kept in the S3 record). The zero-balance gate (C513): the
 * node's gate (zbgate.c) is asked at the open and at every start, and before
 * every update that would credit the member; until a design-2 factory is held
 * (#508, H1/G2) it answers no, so no member balance is ever credited. */
#include "internal.h"
#include "gazpacho/channel_standin.h"
#include <string.h>

#define CHP_REC_OPEN    0x00050002u
#define CHP_REC_COMMIT0 0x00050006u
#define CHP_REC_S1      0x00050008u
#define CHP_REC_S2      0x0005000au
#define CHP_REC_S3      0x0005000cu
#define CHP_REC_S4      0x0005000eu
#define CHP_REC_LOCAL   0x00050010u
#define CHP_REC_STATUS  0x00050014u
#define CHP_REC_LWCLAIM 0x00050018u   /* locked_claim (rev2nd203 M-6) */

/* The stand-in terms of a test-build channel (channel.md 4, 6; ch_world.h's):
 * until the opening (SL2-B9) brings the factory's own. */
#define CHP_FUNDING 1000500u
#define CHP_RESERVE 500u
#define CHP_KICK (CHP_FUNDING + 240u)
#define CHP_DELAY 144u
#define CHP_RATE 100u          /* 0.1 sat/vB: R and commit_feerate */
#define CHP_PENALTY_RATE GZ_CH_PROTECT_RATE

/* Decision C463 (row 264 revised, tentative): the member's update_fee rate
 * ceiling (CN-15, sat per 1,000 vB) is its own condition, max_channel_feerate,
 * whose default is its max_tree_feerate (lobby.h): from the joined lobby's
 * copy of the conditions for the channel's scope, else the person's saved
 * ones. 0 when neither is set: no channel is opened (fail closed), never a
 * hidden constant. */
static uint32_t chp_cond_ceiling(const gz_lobby_conditions_t *k)
{
    return k->max_channel_feerate ? k->max_channel_feerate : k->limits.max_tree_feerate;
}

static uint64_t chp_fee_ceiling(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    if (i >= 0 && c->slots[i].kind == SLOT_KIND_LOBBY && chp_cond_ceiling(&c->slots[i].cond))
        return chp_cond_ceiling(&c->slots[i].cond);
    return c->api.have_cond ? chp_cond_ceiling(&c->api.cond) : 0;
}

/* Test-build commands (0x7e90 to 0x7e9f) */
#define CHP_CMD_KEYS 0x7e90u
#define CHP_CMD_OPEN 0x7e91u
#define CHP_CMD_FEE 0x7e92u
#define CHP_CMD_STATUS 0x7e93u
#define CHP_CMD_ADD 0x7e94u

static chp_t *P(gz_node_t *c) { return c->chp; }

/* ---- small helpers ------------------------------------------------------ */

typedef struct {
    char s[900];
    size_t n;
} text_t;

/* Kept out of line: inlined, clang writes a short literal as immediate
 * stores, and program_release_build could no longer find the test build's
 * log names ("chan-keys role=") as text in the binary. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static void t_str(text_t *t, const char *s)
{
    while (*s && t->n + 1 < sizeof t->s) t->s[t->n++] = *s++;
    t->s[t->n] = 0;
}

static void t_u64(text_t *t, uint64_t v)
{
    char d[24];
    int k = 0;
    do {
        d[k++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (k > 0 && t->n + 1 < sizeof t->s) t->s[t->n++] = d[--k];
    t->s[t->n] = 0;
}

/* A number, or "none" for GZ_CHE_NONE. */
static void t_n(text_t *t, uint64_t v)
{
    if (v == GZ_CHE_NONE) t_str(t, "none");
    else t_u64(t, v);
}

static void t_hex(text_t *t, const uint8_t *b, size_t n)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < n && t->n + 2 < sizeof t->s; i++) {
        t->s[t->n++] = hex[b[i] >> 4];
        t->s[t->n++] = hex[b[i] & 15];
    }
    t->s[t->n] = 0;
}

/* A txid as the chain shows it (reversed). */
static void t_txid(text_t *t, const uint8_t txid[32])
{
    uint8_t r[32];
    for (int i = 0; i < 32; i++) r[i] = txid[31 - i];
    t_hex(t, r, 32);
}

static gz_status_t log_text(gz_action_list_t *out, const text_t *t)
{
    uint8_t buf[sizeof t->s + 16];
    size_t at = 0;
    gz_action_t a = {.kind = GZ_ACTION_NOTIFY};
    gz_status_t st = gz_rec_put(buf, sizeof buf, &at, 0, (const uint8_t *)t->s, t->n);
    if (st != GZ_OK) return st;
    a.u.notify.code = GZ_NOTIFY_LOG;
    a.u.notify.bytes.data = buf;
    a.u.notify.bytes.len = at;
    return gz_action_list_add(out, &a);
}

/* A line naming the channel: "<what> channel=<id, first 8 bytes>". */
static void t_head(text_t *t, const char *what, const chp_chan_t *k)
{
    t->n = 0;
    t->s[0] = 0;
    t_str(t, what);
    t_str(t, " channel=");
    t_hex(t, k->channel_id, 8);
}

static gz_status_t log_line(gz_action_list_t *out, const char *what, const chp_chan_t *k, const char *rest)
{
    text_t t;
    t_head(&t, what, k);
    if (rest) {
        t_str(&t, " ");
        t_str(&t, rest);
    }
    return log_text(out, &t);
}

static int fix(gz_bytes_t cmd, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(cmd, type, v) == 1 && v->len == len;
}

static uint64_t get64(const uint8_t *p) { return gz_get_u64(p); }

static gz_status_t result(gz_action_list_t *out, gz_bytes_t cmd, uint16_t status, const char *error)
{
    return np_command_result(out, cmd, status, error);
}

/* ---- the channel's set-up ------------------------------------------------ */

static chp_chan_t *find_id(chp_t *p, const uint8_t id[32])
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && memcmp(p->ch[i].channel_id, id, 32) == 0) return &p->ch[i];
    return NULL;
}

static chp_chan_t *find_free(chp_t *p)
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (!p->ch[i].used) return &p->ch[i];
    return NULL;
}

/* The stand-in leaf: the kickoff (version 3, its input a label of the
 * scope, output 0 the 2-of-2 key and a P2A) and the leaf transaction
 * (spending kickoff:0; output 0 the channel output of the 2-of-2 key, a
 * P2A), as tests/channel/ch_world.h makes them, until design 2's held tree
 * gives the real ones (DESIGN-2-BUILD d2:B2, SL2-B9). */
#ifdef GZ_TEST_KINDS /* channels open only through the test command until SL2-B9 */
static int standin_leaf(gz_node_t *c, chp_chan_t *k, const uint8_t host_f[33], const uint8_t member_f[33],
                        const uint8_t *parent)
{
    gz_ch_tx_t *kp = &P(c)->tx[0], *lp = &P(c)->tx[1];
    uint8_t spk[34], label[64], kick_txid[32];
    const secp256k1_context *ctx = c->cfg.secp;
    memset(kp, 0, sizeof *kp);
    memset(lp, 0, sizeof *lp);
    if (gz_ch_funding_script(ctx, host_f, member_f, spk) != GZ_CH_OK) return 0;
    memcpy(label, "gazpacho/ch-standin/kickoff-parent", 32);
    memcpy(label + 32, k->scope, 32);
    kp->version = 3;
    kp->n_in = 1;
    if (parent) {
        /* a regtest test's real, keyless parent (CH_OPEN's 30): the stand-in
         * path can then be put on a chain (program_locked_regtest) */
        memcpy(kp->in[0].txid, parent, 32);
        kp->in[0].vout = gz_get_u32(parent + 32);
    } else {
        gz_ch_sha256(label, sizeof label, kp->in[0].txid);
    }
    kp->in[0].sequence = 0xFFFFFFFFu;
    kp->n_out = 2;
    kp->out[0].value = CHP_KICK;
    kp->out[0].len = 34;
    memcpy(kp->out[0].script, spk, 34);
    kp->out[1].value = 240;
    kp->out[1].len = (uint8_t)GZ_CH_P2A_LEN;
    memcpy(kp->out[1].script, gz_ch_p2a(), GZ_CH_P2A_LEN);
    if (gz_ch_tx_serialize(kp, 0, k->kickoff, sizeof k->kickoff, &k->kickoff_len) != GZ_CH_OK ||
        gz_ch_tx_txid(kp, kick_txid) != GZ_CH_OK)
        return 0;
    lp->version = 3;
    lp->n_in = 1;
    memcpy(lp->in[0].txid, kick_txid, 32);
    lp->in[0].sequence = 0xFFFFFFFFu;
    lp->n_out = 2;
    lp->out[0].value = CHP_FUNDING;
    lp->out[0].len = 34;
    memcpy(lp->out[0].script, spk, 34);
    lp->out[1] = kp->out[1];
    return gz_ch_tx_serialize(lp, 0, k->leaf, sizeof k->leaf, &k->leaf_len) == GZ_CH_OK;
}
#endif

/* Decision C463 (row 264, tentative): the tip, to the channel engine (7.3), once the
 * node knows it; before that the engine has no environment and commits no
 * payment (qr197 M1). What the node does not know yet is set the closed way,
 * as pay-api does: the fee taken as high and no package check passed (L7),
 * no counting copy (L5, L9; the tower comes with SL2-B7). */
static void chp_env(const gz_node_t *c, chp_chan_t *k)
{
    gz_che_env_t env;
    if (!k->active || c->tip == 0) return;
    memset(&env, 0, sizeof env);
    env.tip = c->tip;
    env.fee_high = 1;
    env.pkg_ok = 0;
    env.copy_any = 0;
    env.copy_through = GZ_CHE_NONE;
    gz_che_set_env(&k->e, &env);
}

/* ---- the zero-balance gate (safety-rule.md 12; channel.md 14, CN-17) ------- */

/* The factory of channel k, for the gate: the funding outpoint of the
 * member's round in k's scope (Complete or Live) whose held tree holds k's
 * leaf transaction byte for byte. None (a stand-in leaf, no round held, two
 * rounds) leaves *op zero: the gate finds no round, answers UNKNOWN and
 * refuses every credit. TODO(SL2-B9): the opening saves the factory's own. */
static void chp_factory(const gz_node_t *c, const chp_chan_t *k, gz_outpoint_t *op)
{
    const gz_sign_round_t *found = NULL;
    memset(op, 0, sizeof *op);
    if (!c->sign_on || !c->sign || k->leaf_len == 0) return;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
        if (memcmp(r->def.outer_digest, k->scope, 32) != 0) continue;
        for (uint16_t j = 0; j < r->def.n_items && j < GZ_SIGN_MAX_ITEMS; j++) {
            const gz_sign_item_t *it = &r->def.items[j];
            if (it->tx_len != k->leaf_len || memcmp(it->tx, k->leaf, k->leaf_len) != 0) continue;
            if (found) return;   /* two rounds hold it: which is the factory's is not ours to pick */
            found = r;
            break;
        }
    }
    if (!found) return;
    memcpy(op->txid, found->def.funding_txid, 32);
    op->vout = found->def.funding_vout;
}

/* The gate asked for channel k: 1 only on GZ_ZB_OK (fails closed). */
static int chp_zb_ok(gz_node_t *c, const chp_chan_t *k, uint64_t owed_held, uint64_t owed_new)
{
    gz_outpoint_t op;
    chp_factory(c, k, &op);
    return gz_c_zb_credit(c, k->scope, &op, owed_held, owed_new, NULL) == GZ_ZB_OK;
}

/* The engine's gate (gz_che_config_t.gate): every update that would credit
 * the member is put to the node's gate first. */
static int chp_gate(void *ctx, uint64_t owed_held, uint64_t owed_new)
{
    const chp_chan_t *k = ctx;
    return k && k->node && chp_zb_ok(k->node, k, owed_held, owed_new);
}

/* What the member is owed in k's saved state: its balance and the payments
 * the host offered it, in the member's latest own commitment. */
static uint64_t chp_owed_saved(const chp_chan_t *k)
{
    uint64_t owed;
    if (!k->have_snap) return 0;
    owed = k->snap.own_state.member_balance;
    for (uint32_t i = 0; i < k->snap.own_state.n_htlcs && i < GZ_CH_MAX_HTLC; i++)
        if (k->snap.own_state.htlcs[i].offered_by_host) owed += k->snap.own_state.htlcs[i].amount;
    return owed;
}

/* The engine's configuration from the channel's fixed part. */
static void config(gz_node_t *c, chp_chan_t *k, const gz_ch_basepoints_t *own, const gz_che_signer_t *sg,
                   gz_che_config_t *cfg)
{
    uint64_t held;
    gz_ch_state_t *st = &cfg->base;
    memset(cfg, 0, sizeof *cfg);
    cfg->role = (gz_ch_side_t)k->role;
    memcpy(st->funding_txid, k->channel_id, 32);
    st->funding_vout = 0;
    st->funding_amount = k->funding_amount;
    st->payout_reserve = CHP_RESERVE;
    st->W = CHP_DELAY;
    st->W_host = CHP_DELAY;
    st->host = k->role == GZ_CH_SIDE_HOST ? *own : k->other_bp;
    st->member = k->role == GZ_CH_SIDE_HOST ? k->other_bp : *own;
    memcpy(st->member_K, k->member_K, 33);
    st->commit_feerate = CHP_RATE;
    st->penalty_rate = CHP_PENALTY_RATE;
    cfg->tree_rate = CHP_RATE;
    /* C463: no factory end height known to the channel yet, so L8 stays on and
     * keeps no payment (channel_standin.h); TODO(SL2-B9): the factory's own */
    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;
    if (k->role == GZ_CH_SIDE_MEMBER) {
        /* C463: L8's delta for the deepest tree the program accepts, never shorter than
         * the member's real one; TODO(SL2-B9): the member's own depth */
        cfg->min_expiry_delta = gz_ch_standin_delta(GZ_NODE_EXIT_MAX_DEPTH);
        cfg->fee_ceiling = chp_fee_ceiling(c, k->scope);
    }
    cfg->chan_index = k->c;
    cfg->epoch = k->key_epoch;
    memcpy(cfg->payout_script, k->payout, 34);
    cfg->payout_len = 34;
    /* The gate at the open and at every start (CN-17, CN-18): may this factory's
     * channel hold any member balance, with what the member is owed now. An
     * INTERIM or unknown factory: no (refused, or failed with a balance held);
     * design 2: yes. Then every crediting update asks again (chp_gate). */
    held = chp_owed_saved(k);
    k->node = c;
    cfg->gate_passed = chp_zb_ok(c, k, held, k->funding_amount > held ? k->funding_amount : held + 1u);
    cfg->gate = chp_gate;
    cfg->gate_ctx = k;
    cfg->signer = *sg;
    cfg->ctx = c->cfg.secp;
}

/* Bind the signer and set the engine up: from the saved state if any. */
static int activate(gz_node_t *c, chp_chan_t *k, gz_ch_basepoints_t *own_bp)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_chan_bind_t b;
    gz_che_signer_t sg;
    gz_che_config_t cfg;
    uint8_t txid[32], factory[33], K[33], payout[34];
    uint64_t amount = 0;
    gz_ch_basepoints_t bp;
    if (!own_bp) {
        if (port->keys(port->ctx, k->scope, k->key_epoch, k->key_index, k->c, factory, &bp, K, payout) != 0) return 0;
        own_bp = &bp;
    }
    memset(&b, 0, sizeof b);
    memcpy(b.scope, k->scope, 32);
    b.key_epoch = k->key_epoch;
    b.key_index = k->key_index;
    b.c = k->c;
    memcpy(b.other_factory, k->other_factory, 33);
    b.kickoff = k->kickoff;
    b.kickoff_len = k->kickoff_len;
    b.leaf = k->leaf;
    b.leaf_len = k->leaf_len;
    b.own_completed = k->have_snap ? k->snap.own_n : GZ_CHE_NONE;
    b.other_signed = k->have_snap ? k->snap.other_n : GZ_CHE_NONE;
    if (k->have_snap) memcpy(b.other_txid, k->snap.other_txid, 32);
    if (k->role == GZ_CH_SIDE_MEMBER) {
        b.payout = k->payout;
        b.payout_len = 34;
    }
    memset(&sg, 0, sizeof sg);
    if (port->bind(port->ctx, &b, &sg, txid, &amount) != 0) return 0;
    if (memcmp(txid, k->channel_id, 32) != 0 || (k->funding_amount && amount != k->funding_amount)) {
        port->unbind(port->ctx, &sg);
        return 0;
    }
    k->funding_amount = amount;
    config(c, k, own_bp, &sg, &cfg);
    if ((k->have_snap ? gz_che_restore(&k->e, &cfg, &k->snap) : gz_che_init(&k->e, &cfg)) != GZ_CHE_OK) {
        port->unbind(port->ctx, &sg);
        return 0;
    }
    k->active = 1;
    k->started = k->have_snap && (k->snap.open_flags & 1);
    chp_env(c, k);
    return 1;
}

/* ---- records ------------------------------------------------------------ */

static gz_status_t save_rec(gz_action_list_t *out, uint32_t type, const uint8_t *b, size_t n)
{
    gz_record_t r = {type, {b, n}};
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    a.u.save.records = &r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

#ifdef GZ_TEST_KINDS /* channels open only through the test command until SL2-B9 */
static gz_status_t save_open(gz_node_t *c, const chp_chan_t *k, const gz_ch_basepoints_t *own, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, u32[4], role = k->role;
    size_t at = 0;
    gz_status_t st = GZ_OK;
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, CHP_OPEN_MAX, &at, (t), (v), (n))
    PUT(2, k->channel_id, 32);
    PUT(4, &role, 1);
    PUT(6, k->scope, 32);
    PUT(8, k->peer.key, 33);
    gz_put_u32(u32, k->key_epoch);
    PUT(10, u32, 4);
    gz_put_u32(u32, k->key_index);
    PUT(12, u32, 4);
    gz_put_u32(u32, k->c);
    PUT(14, u32, 4);
    PUT(16, k->other_factory, 33);
    PUT(18, (const uint8_t *)&k->other_bp, sizeof k->other_bp);
    PUT(20, (const uint8_t *)own, sizeof *own);
    PUT(22, k->member_K, 33);
    PUT(24, k->payout, 34);
    PUT(26, k->kickoff, k->kickoff_len);
    PUT(28, k->leaf, k->leaf_len);
#undef PUT
    return st == GZ_OK ? save_rec(out, CHP_REC_OPEN, b, at) : st;
}
#endif

static gz_status_t load_open(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    gz_ch_basepoints_t own;
    if (!fix(rec->bytes, 2, 32, &v) || find_id(P(c), v.data)) return GZ_ERR_CORRUPT;
    if (!(k = find_free(P(c)))) return GZ_ERR_CORRUPT;
    memset(k, 0, sizeof *k);
    memcpy(k->channel_id, v.data, 32);
    if (!fix(rec->bytes, 4, 1, &v) || v.data[0] > 1) return GZ_ERR_CORRUPT;
    k->role = v.data[0];
    if ((k->role == GZ_CH_SIDE_HOST) != (c->cfg.host != 0)) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 6, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(k->scope, v.data, 32);
    if (!fix(rec->bytes, 8, 33, &v)) return GZ_ERR_CORRUPT;
    memcpy(k->peer.key, v.data, 33);
    if (!fix(rec->bytes, 10, 4, &v)) return GZ_ERR_CORRUPT;
    k->key_epoch = gz_get_u32(v.data);
    if (!fix(rec->bytes, 12, 4, &v)) return GZ_ERR_CORRUPT;
    k->key_index = gz_get_u32(v.data);
    if (!fix(rec->bytes, 14, 4, &v)) return GZ_ERR_CORRUPT;
    k->c = gz_get_u32(v.data);
    if (!fix(rec->bytes, 16, 33, &v)) return GZ_ERR_CORRUPT;
    memcpy(k->other_factory, v.data, 33);
    if (!fix(rec->bytes, 18, sizeof k->other_bp, &v)) return GZ_ERR_CORRUPT;
    memcpy(&k->other_bp, v.data, sizeof k->other_bp);
    if (!fix(rec->bytes, 20, sizeof own, &v)) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 22, 33, &v)) return GZ_ERR_CORRUPT;
    memcpy(k->member_K, v.data, 33);
    if (!fix(rec->bytes, 24, 34, &v)) return GZ_ERR_CORRUPT;
    memcpy(k->payout, v.data, 34);
    if (gz_rec_find(rec->bytes, 26, &v) != 1 || v.len == 0 || v.len > sizeof k->kickoff) return GZ_ERR_CORRUPT;
    memcpy(k->kickoff, v.data, v.len);
    k->kickoff_len = v.len;
    if (gz_rec_find(rec->bytes, 28, &v) != 1 || v.len == 0 || v.len > sizeof k->leaf) return GZ_ERR_CORRUPT;
    memcpy(k->leaf, v.data, v.len);
    k->leaf_len = v.len;
    k->used = 1;
    k->revoked_high = GZ_CHE_NONE;
    gz_chw_init(&k->file, k->channel_id, 0);
    return GZ_OK;
}

static uint32_t rec_type(uint32_t flags)
{
    if (flags & GZ_CHE_REC_S3) return CHP_REC_S3;
    if (flags & GZ_CHE_REC_S2) return CHP_REC_S2;
    if (flags & GZ_CHE_REC_S1) return CHP_REC_S1;
    if (flags & GZ_CHE_REC_COMMIT0) return CHP_REC_COMMIT0;
    if (flags & GZ_CHE_REC_S4) return CHP_REC_S4;
    if (flags & GZ_CHE_REC_LOCAL) return CHP_REC_LOCAL;
    return CHP_REC_STATUS;
}

/* One engine batch: the state after the call and the entries a record adds. */
static gz_status_t save_batch(gz_node_t *c, const chp_chan_t *k, uint32_t flags, const gz_che_persist_t *snap,
                              const gz_che_out_t *o, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, u32[4], u64[8];
    size_t at = 0;
    gz_status_t st = GZ_OK;
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, (t), (v), (n))
    PUT(2, k->channel_id, 32);
    gz_put_u32(u32, flags);
    PUT(4, u32, 4);
    PUT(6, (const uint8_t *)snap, sizeof *snap);
    if (o && (flags & GZ_CHE_REC_S3)) {
        gz_put_u64(u64, o->s3_n);
        PUT(8, u64, 8);
        if (o->n_pen) PUT(10, (const uint8_t *)o->pen, o->n_pen * sizeof o->pen[0]);
        gz_put_u64(u64, o->revoked_high);
        PUT(12, u64, 8);
    }
    if (o && (flags & GZ_CHE_REC_S4)) {
        gz_put_u64(u64, o->s4_id);
        PUT(14, u64, 8);
    }
#undef PUT
    return st == GZ_OK ? save_rec(out, rec_type(flags), b, at) : st;
}

static gz_status_t load_batch(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    uint32_t flags;
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data))) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 4, 4, &v)) return GZ_ERR_CORRUPT;
    flags = gz_get_u32(v.data);
    if (rec_type(flags) != rec->type) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 6, sizeof k->snap, &v)) return GZ_ERR_CORRUPT;
    memcpy(&k->snap, v.data, sizeof k->snap);
    if (k->snap.role != k->role) return GZ_ERR_CORRUPT;
    k->have_snap = 1;
    if (flags & GZ_CHE_REC_S3) {
        uint64_t n, high;
        if (!fix(rec->bytes, 8, 8, &v)) return GZ_ERR_CORRUPT;
        n = get64(v.data);
        if (!fix(rec->bytes, 12, 8, &v)) return GZ_ERR_CORRUPT;
        high = get64(v.data);
        if (high != GZ_CHE_NONE) k->revoked_high = high;
        if (gz_rec_find(rec->bytes, 10, &v) == 1) {
            gz_ch_penalty_signed_t *pen = P(c)->pen;
            size_t cnt = v.len / sizeof pen[0];
            if (k->role != GZ_CH_SIDE_MEMBER || v.len % sizeof pen[0] || cnt == 0 || cnt > GZ_CH_MAX_PENALTY)
                return GZ_ERR_CORRUPT;
            memcpy(pen, v.data, v.len);
            gz_chw_err_t r = gz_chw_add(&k->file, n, pen, (uint32_t)cnt);
            if (r == GZ_CHW_E_FULL) {   /* kept watching what it holds; takes no more; said at the start (L-1) */
                k->full = 1;
                k->lost = 1;
            }
            else if (r != GZ_CHW_OK) return GZ_ERR_CORRUPT;
        }
    }
    return GZ_OK;
}

/* ---- messages: gz_che_msg_t and messages.md 14 --------------------------- */

static uint16_t kind_of(uint8_t type, uint8_t role)
{
    switch (type) {
    case GZ_CHE_MSG_OPEN: return role == GZ_CH_SIDE_HOST ? 1024 : 1026;
    case GZ_CHE_MSG_READY: return 1032;
    case GZ_CHE_MSG_ADD: return 1034;
    case GZ_CHE_MSG_FULFILL: return 1036;
    case GZ_CHE_MSG_FAIL: return 1038;
    case GZ_CHE_MSG_FEE: return 1042;
    case GZ_CHE_MSG_COMMIT: return 1044;
    case GZ_CHE_MSG_REVOKE: return 1046;
    case GZ_CHE_MSG_REESTABLISH: return 1048;
    case GZ_CHE_MSG_REFUSED: return 1050;
    case GZ_CHE_MSG_CLOSE: return 1052;
    }
    return 0;
}

int gz_chp_kind(uint16_t kind)
{
    switch (kind) {
    case 1024: case 1026: case 1032: case 1034: case 1036: case 1038: case 1042: case 1044: case 1046: case 1048:
    case 1050: case 1052:
        return 1;
    }
    return 0;
}

/* Encode `m` of channel k into p->send; 0 if it does not fit or has no kind. */
static size_t encode(chp_t *p, const chp_chan_t *k, const gz_che_msg_t *m, const gz_ch_basepoints_t *own)
{
    uint8_t *b = p->send, u64[8], u32[4], u16[2], u8;
    size_t at = 0, cap = sizeof p->send;
    gz_status_t st = GZ_OK;
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, cap, &at, (t), (v), (n))
    PUT(2, k->channel_id, 32);
    switch (m->type) {
    case GZ_CHE_MSG_OPEN:
        /* The stand-in opening (channel_engine.h): the sender's keys, its
         * points 0 and 1 and the verification nonce for its commitment 0 */
        PUT(4, own->revocation, 33);
        if (k->role == GZ_CH_SIDE_HOST) PUT(6, own->payment, 33);
        PUT(8, own->delayed, 33);
        PUT(10, own->htlc, 33);
        PUT(12, m->point, 33);
        PUT(14, m->point1, 33);
        PUT(16, own->anchor, 33);
        PUT(18, m->vnonce, 66);
        break;
    case GZ_CHE_MSG_READY:
        PUT(6, m->vnonce, 66);
        break;
    case GZ_CHE_MSG_ADD:
        if (m->amount > UINT64_MAX / 1000u) return 0;
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        gz_put_u64(u64, m->amount * 1000u);
        PUT(6, u64, 8);
        PUT(8, m->hash, 32);
        gz_put_u32(u32, m->cltv);
        PUT(10, u32, 4);
        break;
    case GZ_CHE_MSG_FULFILL:
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        PUT(6, m->preimage, 32);
        break;
    case GZ_CHE_MSG_FAIL:
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        break;
    case GZ_CHE_MSG_FEE:
        if (m->amount > 0xFFFFFFFFu) return 0;
        gz_put_u32(u32, (uint32_t)m->amount);
        PUT(4, u32, 4);
        break;
    case GZ_CHE_MSG_COMMIT:
        if (m->n_htlc > GZ_CH_MAX_HTLC) return 0;
        PUT(4, m->psig, GZ_CHE_PSIG_LEN);
        PUT(6, &m->htlc_sig[0][0], (size_t)m->n_htlc * 64u);
        break;
    case GZ_CHE_MSG_REVOKE:
        PUT(4, m->secret, 32);
        PUT(6, m->point, 33);
        PUT(8, m->vnonce, 66);
        break;
    case GZ_CHE_MSG_REESTABLISH:
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        gz_put_u64(u64, m->amount);
        PUT(6, u64, 8);
        PUT(8, m->secret, 32);
        PUT(12, m->vnonce, 66);
        break;
    case GZ_CHE_MSG_REFUSED:
        if (m->amount > 0xFFFFu) return 0;
        u8 = 1;   /* an update_add_htlc: the only update the member refuses (7.4) */
        PUT(4, &u8, 1);
        gz_put_u64(u64, m->id);
        PUT(6, u64, 8);
        gz_put_u16(u16, (uint16_t)m->amount);
        PUT(8, u16, 2);
        break;
    case GZ_CHE_MSG_CLOSE:
        break;
    default:
        return 0;
    }
#undef PUT
    return st == GZ_OK ? at : 0;
}

/* Decode a message of `kind` into m; 0 if a record is missing or of the
 * wrong size. The OPEN's keys must be the ones the channel was set up with. */
static int decode(chp_chan_t *k, uint16_t kind, gz_bytes_t r, gz_che_msg_t *m)
{
    gz_bytes_t v;
    memset(m, 0, sizeof *m);
#define NEED(t, n) if (!fix(r, (t), (n), &v)) return 0
    switch (kind) {
    case 1024:
    case 1026: {
        const gz_ch_basepoints_t *o = &k->other_bp;
        if (kind != (k->role == GZ_CH_SIDE_HOST ? 1026 : 1024)) return 0;
        NEED(4, 33);
        if (memcmp(v.data, o->revocation, 33) != 0) return 0;
        if (kind == 1024) {
            NEED(6, 33);
            if (memcmp(v.data, o->payment, 33) != 0) return 0;
        }
        NEED(8, 33);
        if (memcmp(v.data, o->delayed, 33) != 0) return 0;
        NEED(10, 33);
        if (memcmp(v.data, o->htlc, 33) != 0) return 0;
        NEED(16, 33);
        if (memcmp(v.data, o->anchor, 33) != 0) return 0;
        m->type = GZ_CHE_MSG_OPEN;
        NEED(12, 33);
        memcpy(m->point, v.data, 33);
        NEED(14, 33);
        memcpy(m->point1, v.data, 33);
        NEED(18, 66);
        memcpy(m->vnonce, v.data, 66);
        return 1;
    }
    case 1032:
        m->type = GZ_CHE_MSG_READY;
        NEED(6, 66);
        memcpy(m->vnonce, v.data, 66);
        return 1;
    case 1034: {
        uint64_t msat;
        m->type = GZ_CHE_MSG_ADD;
        NEED(4, 8);
        m->id = get64(v.data);
        NEED(6, 8);
        msat = get64(v.data);
        if (msat % 1000u) return 0;   /* whole satoshis only: a commitment cannot carry the rest (N-1) */
        m->amount = msat / 1000u;
        NEED(8, 32);
        memcpy(m->hash, v.data, 32);
        NEED(10, 4);
        m->cltv = gz_get_u32(v.data);
        return 1;
    }
    case 1036:
        m->type = GZ_CHE_MSG_FULFILL;
        NEED(4, 8);
        m->id = get64(v.data);
        NEED(6, 32);
        memcpy(m->preimage, v.data, 32);
        return 1;
    case 1038:
        m->type = GZ_CHE_MSG_FAIL;
        NEED(4, 8);
        m->id = get64(v.data);
        return 1;
    case 1042:
        m->type = GZ_CHE_MSG_FEE;
        NEED(4, 4);
        m->amount = gz_get_u32(v.data);
        return 1;
    case 1044:
        m->type = GZ_CHE_MSG_COMMIT;
        NEED(4, GZ_CHE_PSIG_LEN);
        memcpy(m->psig, v.data, GZ_CHE_PSIG_LEN);
        if (gz_rec_find(r, 6, &v) != 1 || v.len % 64u || v.len / 64u > GZ_CH_MAX_HTLC) return 0;
        m->n_htlc = (uint32_t)(v.len / 64u);
        if (v.len) memcpy(&m->htlc_sig[0][0], v.data, v.len);
        return 1;
    case 1046:
        m->type = GZ_CHE_MSG_REVOKE;
        NEED(4, 32);
        memcpy(m->secret, v.data, 32);
        NEED(6, 33);
        memcpy(m->point, v.data, 33);
        NEED(8, 66);
        memcpy(m->vnonce, v.data, 66);
        return 1;
    case 1048:
        m->type = GZ_CHE_MSG_REESTABLISH;
        NEED(4, 8);
        m->id = get64(v.data);
        NEED(6, 8);
        m->amount = get64(v.data);
        NEED(8, 32);
        memcpy(m->secret, v.data, 32);
        NEED(12, 66);
        memcpy(m->vnonce, v.data, 66);
        return 1;
    case 1050:
        m->type = GZ_CHE_MSG_REFUSED;
        NEED(6, 8);
        m->id = get64(v.data);
        NEED(8, 2);
        m->amount = gz_get_u16(v.data);
        return 1;
    case 1052:
        m->type = GZ_CHE_MSG_CLOSE;
        return 1;
    }
#undef NEED
    return 0;
}

/* ---- the engine's actions ----------------------------------------------- */

static int own_bp(gz_node_t *c, const chp_chan_t *k, gz_ch_basepoints_t *bp)
{
    const gz_chan_port_t *port = c->cfg.chan;
    uint8_t factory[33], K[33], payout[34];
    return port->keys(port->ctx, k->scope, k->key_epoch, k->key_index, k->c, factory, bp, K, payout) == 0;
}

static gz_status_t send_msg(gz_node_t *c, chp_chan_t *k, const gz_che_msg_t *m, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_ch_basepoints_t bp;
    size_t n;
    memset(&bp, 0, sizeof bp);
    if (m->type == GZ_CHE_MSG_OPEN && !own_bp(c, k, &bp)) return log_line(out, "chan-send-dropped", k, "why=keys");
    if (!(n = encode(p, k, m, &bp))) return log_line(out, "chan-send-dropped", k, "why=encode");
    if (!k->have_link) return log_line(out, "chan-send-dropped", k, "why=no-link");
    gz_action_t a = {.kind = GZ_ACTION_SEND};
    a.u.send.link = k->link;
    a.u.send.kind = kind_of(m->type, k->role);
    memcpy(a.u.send.scope, k->scope, 32);
    a.u.send.records.data = p->send;
    a.u.send.records.len = n;
    return gz_action_list_add(out, &a);
}

/* What a batch says, for the logs the tests read: S1's commitment of the
 * other side, the own commitment completed, the revocation received. */
static gz_status_t log_batch(chp_chan_t *k, uint32_t flags, const gz_che_out_t *o, gz_action_list_t *out)
{
    text_t t;
    gz_status_t st = GZ_OK;
    if (flags & GZ_CHE_REC_S1) {
        t_head(&t, "chan-signed-other", k);
        t_str(&t, " n=");
        t_n(&t, o->snap.other_n);
        t_str(&t, " txid=");
        t_txid(&t, o->snap.other_txid);
        st = log_text(out, &t);
    }
    if (st == GZ_OK && (flags & (GZ_CHE_REC_S2 | GZ_CHE_REC_COMMIT0))) {
        t_head(&t, "chan-own", k);
        t_str(&t, " n=");
        t_n(&t, o->snap.own_n);
        t_str(&t, " txid=");
        t_txid(&t, o->snap.own_txid);
        st = log_text(out, &t);
    }
    if (st == GZ_OK && (flags & GZ_CHE_REC_S3)) {
        t_head(&t, "chan-revoked", k);
        t_str(&t, " n=");
        t_n(&t, o->s3_n);
        t_str(&t, " txid=");
        t_txid(&t, o->snap.prev_txid);
        t_str(&t, " penalties=");
        t_u64(&t, o->n_pen);
        t_str(&t, " revoked_high=");
        t_n(&t, o->revoked_high);
        st = log_text(out, &t);
    }
    return st;
}

/* Test builds: the host's own commitment as completed, signed, so that a
 * regtest test can publish it once it is revoked (R2-9's "the host
 * publishes a revoked commitment"). Nothing in other builds. */
static gz_status_t log_own_raw(gz_node_t *c, chp_chan_t *k, const gz_che_persist_t *snap, gz_action_list_t *out)
{
#ifdef GZ_TEST_KINDS
    gz_ch_commit_t *cm = &P(c)->live[0];   /* scratch */
    uint8_t *raw = P(c)->rec;               /* scratch */
    size_t len = 0;
    text_t t;
    if (snap->own_n == GZ_CHE_NONE ||
        gz_ch_build_commitment(c->cfg.secp, &snap->own_state, (gz_ch_side_t)k->role, cm) != GZ_CH_OK)
        return GZ_OK;
    cm->tx.in[0].n_wit = 1;
    cm->tx.in[0].wit[0].len = 64;
    memcpy(cm->tx.in[0].wit[0].b, snap->own_sig, 64);
    if (gz_ch_tx_serialize(&cm->tx, 1, raw, CHP_REC_MAX, &len) != GZ_CH_OK || 2 * len + 64 > sizeof t.s) return GZ_OK;
    t_head(&t, "chan-own-raw", k);
    t_str(&t, " n=");
    t_n(&t, snap->own_n);
    t_str(&t, " hex=");
    t_hex(&t, raw, len);
    return log_text(out, &t);
#else
    (void)c;
    (void)k;
    (void)snap;
    (void)out;
    return GZ_OK;
#endif
}

/* Carry out one engine call's actions, in order. */
static gz_status_t apply(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_che_out_t *o = &p->out;
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < o->n && st == GZ_OK; i++) {
        const gz_che_act_t *a = &o->act[i];
        if (a->kind == GZ_CHE_ACT_SAVE) {
            if ((st = save_batch(c, k, a->records, &o->snap, o, out)) != GZ_OK) break;
            if (a->records & GZ_CHE_REC_S3) {
                if (o->revoked_high != GZ_CHE_NONE) k->revoked_high = o->revoked_high;
                if (k->role == GZ_CH_SIDE_MEMBER && o->n_pen) {
                    gz_chw_err_t r = gz_chw_add(&k->file, o->s3_n, o->pen, o->n_pen);
                    /* the room was checked before the call (take()): a bug otherwise */
                    if (r != GZ_CHW_OK) return gz_c_bug(c, ENG_CHAN);
                }
            }
            st = log_batch(k, a->records, o, out);
            if (st == GZ_OK && k->role == GZ_CH_SIDE_HOST && (a->records & (GZ_CHE_REC_S2 | GZ_CHE_REC_COMMIT0)))
                st = log_own_raw(c, k, &o->snap, out);
        } else if (a->kind == GZ_CHE_ACT_SEND) {
            st = send_msg(c, k, &a->msg, out);
        }
    }
    return st;
}

static gz_status_t engine_result(gz_node_t *c, chp_chan_t *k, gz_che_err_t r, const char *what,
                                 gz_action_list_t *out)
{
    text_t t;
    if (r == GZ_CHE_OK) return apply(c, k, out);
    if (r == GZ_CHE_E_FAILED) {
        /* the channel failed (13.3): its status saved, nothing signed */
        gz_status_t st = save_batch(c, k, 0, &k->e.p, NULL, out);
        if (st != GZ_OK) return st;
        return log_line(out, "chan-failed", k, what);
    }
    k->dropped++;
    t_head(&t, "chan-not-taken", k);
    t_str(&t, " what=");
    t_str(&t, what);
    t_str(&t, " err=");
    t_u64(&t, (uint64_t)r);
    return log_text(out, &t);
}

/* Fail closed (member): a call that may sign another host commitment needs
 * room in the penalty file for two more revocations (the one the latest
 * signature still owes, and the next). */
static int room(chp_chan_t *k)
{
    if (k->role != GZ_CH_SIDE_MEMBER) return 1;
    if (!gz_chw_room(&k->file, 2)) k->full = 1;
    return !k->full;
}

/* Sign the other side's next commitment when it lacks updates (9.3). */
static gz_status_t commit_if_due(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    gz_che_t *e = &k->e;
    if (!k->active || e->p.failed || e->p.stopped || e->p.reest || e->p.waiting_revoke || !e->p.have_vnonce ||
        e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE || !gz_che_pending(e))
        return GZ_OK;
    if (!room(k)) return log_line(out, "chan-watch-full", k, "what=commit");
    return engine_result(c, k, gz_che_commit(e, &P(c)->out), "commit", out);
}

/* ---- events ------------------------------------------------------------- */

static gz_status_t on_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_bytes_t v;
    chp_chan_t *k;
    gz_status_t st;
    gz_che_msg_t *m = &p->msg;
    uint16_t kind = ev->u.message.kind;
    if (!fix(ev->u.message.records, 2, 32, &v) || !(k = find_id(p, v.data)) || !k->active) {
        text_t t;
        t.n = 0;
        t_str(&t, "chan-drop why=unknown-channel kind=");
        t_u64(&t, kind);
        return log_text(out, &t);
    }
    /* Only from its peer, under its scope (messages.md 14.1) */
    if (memcmp(ev->u.message.link.remote.key, k->peer.key, 33) != 0 ||
        memcmp(ev->u.message.scope, k->scope, 32) != 0) {
        k->dropped++;
        return log_line(out, "chan-drop", k, "why=link");
    }
    if (!decode(k, kind, ev->u.message.records, m)) {
        k->dropped++;
        return log_line(out, "chan-drop", k, "why=malformed");
    }
    k->link = ev->u.message.link;   /* a message it takes answers on its link (N-2) */
    k->have_link = 1;
    /* Fail closed: only a revocation is taken once the file is short */
    if (m->type != GZ_CHE_MSG_REVOKE && !room(k)) {
        k->dropped++;
        return log_line(out, "chan-watch-full", k, "what=message");
    }
    /* The member opens on the host's open (the stand-in opening) */
    if (m->type == GZ_CHE_MSG_OPEN && k->role == GZ_CH_SIDE_MEMBER && !k->started) {
        k->started = 1;
        if ((st = engine_result(c, k, gz_che_start(&k->e, &p->out), "start", out)) != GZ_OK) return st;
    }
    if ((st = engine_result(c, k, gz_che_recv(&k->e, m, &p->out), "recv", out)) != GZ_OK) return st;
    return commit_if_due(c, k, out);
}

static gz_status_t on_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || memcmp(ev->u.peer.link.remote.key, k->peer.key, 33) != 0) continue;
        if (ev->kind == GZ_EVENT_PEER_DISCONNECTED) {
            if (k->have_link && np_same_link(&k->link, &ev->u.peer.link)) k->have_link = 0;
            continue;
        }
        k->link = ev->u.peer.link;
        k->have_link = 1;
        /* 12.1: a channel past its opening re-establishes on every connection */
        if (!k->active || k->e.p.own_n == GZ_CHE_NONE || k->e.p.other_n == GZ_CHE_NONE || k->e.p.failed ||
            k->e.p.stopped)
            continue;
        if (!room(k)) {
            st = log_line(out, "chan-watch-full", k, "what=reconnect");
            continue;
        }
        st = engine_result(c, k, gz_che_reconnect(&k->e, &p->out), "reconnect", out);
    }
    return st;
}

/* A watch of channel k's: each channel keeps to its share of the part's
 * budget (7.2), CHP_CH_WATCHES distinct outpoints, its slots freed again by
 * unwatch() (rev2nd200 M-1). One past it would break that budget: it is
 * logged and not asked for, and cannot happen while each penalty input has
 * its slot. */
static gz_status_t watch_outpoint(chp_chan_t *k, gz_action_list_t *out, const uint8_t txid[32], uint32_t vout,
                                  uint32_t depth)
{
    gz_action_t a = {.kind = GZ_ACTION_WATCH_OUTPOINT};
    uint8_t op[36];
    uint32_t i, free_at = CHP_CH_WATCHES;
    memcpy(op, txid, 32);
    gz_put_u32(op + 32, vout);
    for (i = 0; i < CHP_CH_WATCHES; i++) {
        if (k->watch_used[i] && memcmp(k->watched[i], op, 36) == 0) break;
        if (!k->watch_used[i] && free_at == CHP_CH_WATCHES) free_at = i;
    }
    if (i == CHP_CH_WATCHES) {
        if (free_at == CHP_CH_WATCHES) return log_line(out, "chan-watch-cap", k, NULL);
        memcpy(k->watched[free_at], op, 36);
        k->watch_used[free_at] = 1;
    }
    memcpy(a.u.watch_outpoint.outpoint.txid, txid, 32);
    a.u.watch_outpoint.outpoint.vout = vout;
    a.u.watch_outpoint.depth = depth;
    return gz_action_list_add(out, &a);
}

/* Whether a locked-watcher claim of channel k not yet checked waits on the
 * outpoint (C486 (2)): its proof is a spend of it the chain shows. */
static int claim_waits(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t j = 0; j < k->n_lwc; j++)
        if (!k->lwc[j].checked && k->lwc[j].prev_vout == vout && memcmp(k->lwc[j].prev_txid, txid, 32) == 0)
            return 1;
    return 0;
}

/* Whether a penalty still sent at every tip spends the outpoint (H-1). */
static int penalty_waits(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t j = 0; j < k->n_retry; j++) {
        const gz_chw_pen_t *q = &k->file.pen[k->retry[j].pen];
        if (q->prev_vout == vout && memcmp(q->prev_txid, txid, 32) == 0) return 1;
    }
    return 0;
}

/* Free the slot of a watched outpoint and ask the chain port to forget it.
 * Never while a locked-watcher claim on it is unchecked (C486 (2), fail
 * closed: the chain port would no longer report the spend that proves it):
 * a buried penalty or a dropped breach keeps that slot, said, and the
 * claim's check frees it (lwc_seen). */
static gz_status_t unwatch(chp_chan_t *k, gz_action_list_t *out, const uint8_t txid[32], uint32_t vout)
{
    gz_action_t a = {.kind = GZ_ACTION_UNWATCH};
    uint8_t op[36];
    if (claim_waits(k, txid, vout)) return log_line(out, "chan-watch-kept", k, "why=unchecked_claim");
    memcpy(op, txid, 32);
    gz_put_u32(op + 32, vout);
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) {
        if (!k->watch_used[i] || memcmp(k->watched[i], op, 36) != 0) continue;
        k->watch_used[i] = 0;
        a.u.unwatch.is_tx = 0;
        memcpy(a.u.unwatch.what.txid, txid, 32);
        a.u.unwatch.what.vout = vout;
        return gz_action_list_add(out, &a);
    }
    return GZ_OK;
}

static int is_funding(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    return vout == 0 && memcmp(txid, k->channel_id, 32) == 0;
}

/* The breach answered so far is over (the funding output's spender changed:
 * a replacement or a reorganisation): its penalties are no longer sent and
 * the slots of every outpoint but the funding output are freed (M-1). */
static gz_status_t drop_breach(chp_chan_t *k, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < CHP_CH_WATCHES && st == GZ_OK; i++) {
        uint8_t txid[32];
        uint32_t vout;
        if (!k->watch_used[i]) continue;
        memcpy(txid, k->watched[i], 32);
        vout = gz_get_u32(k->watched[i] + 32);
        if (is_funding(k, txid, vout)) continue;
        st = unwatch(k, out, txid, vout);
    }
    k->have_breach = 0;
    k->n_retry = 0;
    if (st == GZ_OK) st = log_line(out, "chan-breach-dropped", k, NULL);
    return st;
}

/* Penalty `pen` is sent now and kept to be sent at every tip (H-1), with a
 * watch on its input to the burial depth. */
static gz_status_t send_penalty(chp_chan_t *k, gz_action_list_t *out, uint32_t pen)
{
    const gz_chw_pen_t *q = &k->file.pen[pen];
    gz_action_t b = {.kind = GZ_ACTION_BROADCAST};
    gz_status_t st;
    text_t t;
    uint32_t i;
    for (i = 0; i < k->n_retry; i++)
        if (k->retry[i].pen == pen) break;
    if (i == k->n_retry && k->n_retry < GZ_CH_MAX_PENALTY) {
        k->retry[k->n_retry].pen = pen;
        k->retry[k->n_retry].conf = 0;
        k->n_retry++;
    }
    if ((st = watch_outpoint(k, out, q->prev_txid, q->prev_vout, CHP_BURY)) != GZ_OK) return st;
    b.u.broadcast.tx.data = gz_chw_raw(&k->file, pen);
    b.u.broadcast.tx.len = q->len;
    if ((st = gz_action_list_add(out, &b)) != GZ_OK) return st;
    t_head(&t, "chan-penalty", k);
    t_str(&t, " target=");
    t_u64(&t, q->target);
    t_str(&t, " txid=");
    t_txid(&t, q->txid);
    t_str(&t, " spends=");
    t_txid(&t, q->prev_txid);
    t_str(&t, ":");
    t_u64(&t, q->prev_vout);
    t_str(&t, " in=");
    t_u64(&t, q->in_value);
    t_str(&t, " out=");
    t_u64(&t, q->out_value);
    t_str(&t, " fee=");
    t_u64(&t, q->fee);
    return log_text(out, &t);
}

/* A report on a penalty's input (H-1): spent with a confirmation, the
 * penalty is no longer sent (again if a reorganisation takes that back to
 * 0); spent CHP_BURY deep, by the penalty or by anyone (the host's HTLC
 * transaction, its delayed path: then a loss, logged), it is forgotten and
 * its slot freed. */
static gz_status_t note_input(chp_chan_t *k, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < k->n_retry && st == GZ_OK;) {
        const gz_chw_pen_t *q = &k->file.pen[k->retry[i].pen];
        text_t t;
        if (q->prev_vout != ce->outpoint.vout || memcmp(q->prev_txid, ce->outpoint.txid, 32) != 0) {
            i++;
            continue;
        }
        k->retry[i].conf = ce->confirmations;
        if (ce->confirmations < CHP_BURY) {
            i++;
            continue;
        }
        t_head(&t, "chan-penalty-done", k);
        t_str(&t, " target=");
        t_u64(&t, q->target);
        t_str(&t, memcmp(ce->txid, q->txid, 32) == 0 ? " by=penalty" : " by=other");
        t_str(&t, " spender=");
        t_txid(&t, ce->txid);
        st = log_text(out, &t);
        if (st == GZ_OK) st = unwatch(k, out, q->prev_txid, q->prev_vout);
        k->retry[i] = k->retry[--k->n_retry];
    }
    return st;
}

static const char *what_name(uint8_t w)
{
    switch (w) {
    case GZ_CHW_BREACH: return "breach";
    case GZ_CHW_SECOND_STAGE: return "second-stage";
    case GZ_CHW_PENALTY_SPENT: return "penalty-spent";
    case GZ_CHW_CLOSE_HOST: return "close-host";
    case GZ_CHW_CLOSE_OWN: return "close-own";
    case GZ_CHW_UNKNOWN: return "unknown";
    }
    return "none";
}

/* The commitments of channel k not revoked, for the claims. */
static uint32_t live_of(gz_node_t *c, chp_chan_t *k, gz_chw_live_t live[3])
{
    chp_t *p = P(c);
    const gz_che_persist_t *s = &k->e.p;
    uint32_t n = 0;
    memset(live, 0, 3 * sizeof live[0]);
    if (!k->active) return 0;
    if (s->other_n != GZ_CHE_NONE &&
        gz_ch_build_commitment(c->cfg.secp, &s->other_state, GZ_CH_SIDE_HOST, &p->live[n]) == GZ_CH_OK) {
        memcpy(live[n].txid, s->other_txid, 32);
        live[n].side = GZ_CH_SIDE_HOST;
        live[n].n = s->other_n;
        live[n].commit = &p->live[n];
        live[n].state = &s->other_state;
        n++;
    }
    /* the one before it, while its revocation is still owed */
    if (s->waiting_revoke && s->other_n != GZ_CHE_NONE && s->other_n > 0 &&
        gz_ch_build_commitment(c->cfg.secp, &s->prev_state, GZ_CH_SIDE_HOST, &p->live[n]) == GZ_CH_OK) {
        memcpy(live[n].txid, s->prev_txid, 32);
        live[n].side = GZ_CH_SIDE_HOST;
        live[n].n = s->other_n - 1;
        live[n].commit = &p->live[n];
        live[n].state = &s->prev_state;
        n++;
    }
    if (s->own_n != GZ_CHE_NONE &&
        gz_ch_build_commitment(c->cfg.secp, &s->own_state, GZ_CH_SIDE_MEMBER, &p->live[n]) == GZ_CH_OK) {
        memcpy(live[n].txid, s->own_txid, 32);
        live[n].side = GZ_CH_SIDE_MEMBER;
        live[n].n = s->own_n;
        live[n].commit = &p->live[n];
        live[n].state = &s->own_state;
        n++;
    }
    return n;
}

/* ---- the locked watcher's claims (storage 8.7.4 rule 6; rev2nd203 M-6) ---- */

/* Penalty j of the file as gz_ch_penalty_signed_t (the penalty file's entry,
 * gz_chpf_entry_t): its fields, and its signed bytes when they fit. */
static void pen_signed(const gz_chw_file_t *f, uint32_t j, gz_ch_penalty_signed_t *o)
{
    const gz_chw_pen_t *q = &f->pen[j];
    const uint8_t *raw = gz_chw_raw(f, j);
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
    if (raw && q->len <= sizeof o->raw) {
        o->len = q->len;
        memcpy(o->raw, raw, q->len);
    }
}

/* The penalty of channel k's own file a claim names: the entry for the
 * claim's n, and in it the penalty with the claim's txid. NULL when the
 * file holds none: a claim the node did not make is recorded nowhere. */
static const gz_chw_pen_t *claim_penalty(const chp_chan_t *k, const gz_chpf_claim_t *cl)
{
    for (uint32_t i = 0; i < k->file.n_entries; i++) {
        const gz_chw_entry_t *en = &k->file.e[i];
        if (en->n != cl->n) continue;
        for (uint32_t j = en->first; j < (uint32_t)en->first + en->count && j < k->file.n_pen; j++)
            if (memcmp(k->file.pen[j].txid, cl->penalty_txid, 32) == 0) return &k->file.pen[j];
    }
    return NULL;
}

static int lwc_find(const chp_chan_t *k, const uint8_t penalty_txid[32])
{
    for (uint32_t i = 0; i < k->n_lwc; i++)
        if (memcmp(k->lwc[i].c.penalty_txid, penalty_txid, 32) == 0) return (int)i;
    return -1;
}

static gz_status_t save_lwc(gz_node_t *c, const chp_chan_t *k, uint32_t i, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, enc[GZ_CHPF_CLAIM_LEN], checked = k->lwc[i].checked;
    size_t at = 0;
    gz_status_t st = GZ_OK;
    gz_chpf_claim_encode(&k->lwc[i].c, enc);
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, (t), (v), (n))
    PUT(2, k->channel_id, 32);
    PUT(4, enc, sizeof enc);
    PUT(6, &checked, 1);
#undef PUT
    return st == GZ_OK ? save_rec(out, CHP_REC_LWCLAIM, b, at) : st;
}

static gz_status_t lwc_line(gz_action_list_t *out, const char *what, const chp_chan_t *k, uint32_t i, const char *rest)
{
    text_t t;
    t_head(&t, what, k);
    t_str(&t, " n=");
    t_u64(&t, k->lwc[i].c.n);
    t_str(&t, " penalty=");
    t_txid(&t, k->lwc[i].c.penalty_txid);
    t_str(&t, " written_while_locked=1 chain_checked=");
    t_u64(&t, k->lwc[i].checked);
    t_str(&t, k->lwc[i].checked ? " shown=fact" : " shown=reported_while_locked_not_checked");
    if (rest) {
        t_str(&t, " ");
        t_str(&t, rest);
    }
    return log_text(out, &t);
}

/* A locked_claim record: the claim, kept (or its check raised). */
static gz_status_t load_lwc(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    gz_chpf_claim_t cl;
    const gz_chw_pen_t *pen;
    int i;
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data)) || k->role != GZ_CH_SIDE_MEMBER)
        return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 4, GZ_CHPF_CLAIM_LEN, &v) || gz_chpf_claim_decode(v.data, v.len, &cl) != GZ_CHPF_OK)
        return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 6, 1, &v) || v.data[0] > 1) return GZ_ERR_CORRUPT;
    if (!(pen = claim_penalty(k, &cl))) return GZ_ERR_CORRUPT;   /* recorded only for its own penalties */
    if ((i = lwc_find(k, cl.penalty_txid)) < 0) {
        if (k->n_lwc >= CHP_LWC_MAX) return GZ_ERR_CORRUPT;
        i = (int)k->n_lwc++;
        k->lwc[i].c = cl;
        memcpy(k->lwc[i].prev_txid, pen->prev_txid, 32);
        k->lwc[i].prev_vout = pen->prev_vout;
        k->lwc[i].checked = 0;
    }
    if (v.data[0]) k->lwc[i].checked = 1;
    return GZ_OK;
}

/* GZ_CMD_CHAN_LOCKED_CLAIMS: every claim of watch.gzl, given by the program
 * at an unlocked start before any peer is contacted. Each that names this
 * node's own penalty is recorded (one batch: the bracket merges the saves),
 * written_while_locked, not yet checked; the outpoint its penalty spends is
 * watched, so the chain's report decides. Anything else only gets a line. */
static gz_status_t cmd_locked_claims(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_bytes_t v;
    gz_status_t st = GZ_OK;
    if (gz_rec_find(cmd, 12, &v) != 1 || v.len == 0 || v.len % GZ_CHPF_CLAIM_LEN != 0)
        return result(out, cmd, 400, "bad_claims");
    for (size_t at = 0; at < v.len && st == GZ_OK; at += GZ_CHPF_CLAIM_LEN) {
        gz_chpf_claim_t cl;
        chp_chan_t *k;
        const gz_chw_pen_t *pen;
        int i;
        text_t t;
        if (gz_chpf_claim_decode(v.data + at, GZ_CHPF_CLAIM_LEN, &cl) != GZ_CHPF_OK || !cl.written_while_locked) {
            t.n = 0;
            t.s[0] = 0;
            t_str(&t, "chan-lwclaim-refused why=bad_claim");
            st = log_text(out, &t);
            continue;
        }
        k = find_id(p, cl.funding_txid);
        if (!k || k->role != GZ_CH_SIDE_MEMBER || cl.funding_vout != 0 || !(pen = claim_penalty(k, &cl))) {
            t.n = 0;
            t.s[0] = 0;
            t_str(&t, k ? "chan-lwclaim-refused why=unknown_penalty penalty=" : "chan-lwclaim-refused why=unknown_channel penalty=");
            t_txid(&t, cl.penalty_txid);
            st = log_text(out, &t);
            continue;
        }
        if ((i = lwc_find(k, cl.penalty_txid)) >= 0) {   /* given again (a start before the log was reset) */
            st = lwc_line(out, "chan-lwclaim-known", k, (uint32_t)i, NULL);
            continue;
        }
        if (k->n_lwc >= CHP_LWC_MAX) {
            st = log_line(out, "chan-lwclaim-full", k, NULL);
            continue;
        }
        i = (int)k->n_lwc++;
        k->lwc[i].c = cl;
        memcpy(k->lwc[i].prev_txid, pen->prev_txid, 32);
        k->lwc[i].prev_vout = pen->prev_vout;
        k->lwc[i].checked = 0;
        if ((st = save_lwc(c, k, (uint32_t)i, out)) != GZ_OK) break;
        /* CHP_BURY (6), the channel part's, which releases this watch: the larger of the two
         * burial depths (the locked watcher's LW_BURIAL is 3; C486 (3)) */
        if ((st = watch_outpoint(k, out, pen->prev_txid, pen->prev_vout, CHP_BURY)) != GZ_OK) break;
        st = lwc_line(out, "chan-lwclaim-recorded", k, (uint32_t)i, NULL);
    }
    return st == GZ_OK ? result(out, cmd, 200, NULL) : st;
}

/* An outpoint spent: the claims it proves become facts, by the node's own
 * penalty file entry (gz_chpf_claim_fact), never by what the claim says. */
static gz_status_t lwc_seen(gz_node_t *c, chp_chan_t *k, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < k->n_lwc && st == GZ_OK; i++) {
        gz_chpf_seen_t seen;
        gz_chpf_entry_t *e = &p->lwe;
        const gz_chw_entry_t *en = NULL;
        if (k->lwc[i].checked || memcmp(k->lwc[i].prev_txid, ce->outpoint.txid, 32) != 0 ||
            k->lwc[i].prev_vout != ce->outpoint.vout)
            continue;
        for (uint32_t j = 0; j < k->file.n_entries; j++)
            if (k->file.e[j].n == k->lwc[i].c.n) en = &k->file.e[j];
        if (!en) continue;
        memset(e, 0, sizeof *e);
        memcpy(e->funding_txid, k->channel_id, 32);
        e->funding_vout = 0;
        e->n = en->n;
        for (uint32_t j = en->first; j < (uint32_t)en->first + en->count && j < k->file.n_pen && e->n_pen < GZ_CH_MAX_PENALTY; j++)
            pen_signed(&k->file, j, &e->pen[e->n_pen++]);
        memcpy(seen.txid, ce->txid, 32);
        memcpy(seen.prev_txid, ce->outpoint.txid, 32);
        seen.prev_vout = ce->outpoint.vout;
        seen.confirmations = ce->confirmations;
        if (!gz_chpf_claim_fact(&k->lwc[i].c, e, &seen)) {
            st = lwc_line(out, "chan-lwclaim-unproven", k, i, NULL);
            continue;
        }
        k->lwc[i].checked = 1;
        if ((st = save_lwc(c, k, i, out)) != GZ_OK) break;
        st = lwc_line(out, "chan-lwclaim-checked", k, i, NULL);
        /* C486 (2): its slot freed once nothing waits on it any more: no other
         * unchecked claim, no penalty still sent (a buried one let it go) */
        if (st == GZ_OK && !claim_waits(k, ce->outpoint.txid, ce->outpoint.vout) &&
            !penalty_waits(k, ce->outpoint.txid, ce->outpoint.vout))
            st = unwatch(k, out, ce->outpoint.txid, ce->outpoint.vout);
    }
    return st;
}

static gz_status_t on_spent(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_chw_live_t live[3];
        gz_chw_out_t *w = &p->wout;
        text_t t;
        uint32_t n_live;
        int funding;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER) continue;
        if (k->n_lwc && (st = lwc_seen(c, k, ce, out)) != GZ_OK) break;
        funding = is_funding(k, ce->outpoint.txid, ce->outpoint.vout);
        /* the funding output spent by another transaction than the breach
         * answered so far: that breach is over (M-1) */
        if (funding && k->have_breach && memcmp(k->breach_txid, ce->txid, 32) != 0 &&
            (st = drop_breach(k, out)) != GZ_OK)
            break;
        if (!funding && (st = note_input(k, ce, out)) != GZ_OK) break;
        n_live = live_of(c, k, live);
        gz_chw_on_spend(&k->file, live, n_live, ce->outpoint.txid, ce->outpoint.vout, ce->txid, w);
        if (w->what == GZ_CHW_NONE) continue;
        t_head(&t, "chan-spent", k);
        t_str(&t, " what=");
        t_str(&t, what_name(w->what));
        t_str(&t, " n=");
        t_n(&t, w->n);
        t_str(&t, " outpoint=");
        t_txid(&t, ce->outpoint.txid);
        t_str(&t, ":");
        t_u64(&t, ce->outpoint.vout);
        t_str(&t, " spender=");
        t_txid(&t, ce->txid);
        t_str(&t, " conf=");
        t_u64(&t, ce->confirmations);
        if ((st = log_text(out, &t)) != GZ_OK) break;
        if (w->what == GZ_CHW_BREACH && funding) {
            k->have_breach = 1;
            memcpy(k->breach_txid, ce->txid, 32);
        }
        for (uint32_t j = 0; j < w->n_act && st == GZ_OK; j++) {
            const gz_chw_act_t *a = &w->act[j];
            if (a->kind == GZ_CHW_ACT_BROADCAST) {
                st = send_penalty(k, out, a->pen);
            } else if (a->kind == GZ_CHW_ACT_WATCH) {
                st = watch_outpoint(k, out, a->txid, a->vout, CHP_BURY);
            } else if (a->kind == GZ_CHW_ACT_CLAIM) {
                /* SL2-D3b builds the claim; until then it is reported */
                t_head(&t, "chan-claim-due", k);
                t_str(&t, " commitment=");
                t_txid(&t, a->txid);
                t_str(&t, ":");
                t_u64(&t, a->vout);
                t_str(&t, " amount=");
                t_u64(&t, a->amount);
                t_str(&t, a->offered_by_host ? " to=member" : " to=host");
                t_str(&t, " cltv=");
                t_u64(&t, a->cltv);
                st = log_text(out, &t);
            }
        }
    }
    return st;
}

/* exit.md 5.4 (rev2nd200 H-1): every new tip, each penalty whose input is
 * not yet spent with a confirmation is sent again; a one-rung penalty
 * (channel.md 10.3a) has no higher rung to move to. */
static gz_status_t on_tip(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        uint32_t sent = 0;
        text_t t;
        if (k->used) chp_env(c, k);   /* C463: every channel engine sees each tip */
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || !k->have_breach) continue;
        for (uint32_t j = 0; j < k->n_retry && st == GZ_OK; j++) {
            gz_action_t b = {.kind = GZ_ACTION_BROADCAST};
            if (k->retry[j].conf > 0) continue;
            b.u.broadcast.tx.data = gz_chw_raw(&k->file, k->retry[j].pen);
            b.u.broadcast.tx.len = k->file.pen[k->retry[j].pen].len;
            st = gz_action_list_add(out, &b);
            sent++;
        }
        if (st != GZ_OK || sent == 0) continue;
        t_head(&t, "chan-penalty-again", k);
        t_str(&t, " sent=");
        t_u64(&t, sent);
        t_str(&t, " tip=");
        t_u64(&t, ce->height);
        st = log_text(out, &t);
    }
    return st;
}

/* ---- test-build commands -------------------------------------------------- */

#ifdef GZ_TEST_KINDS
static void t_bp(text_t *t, const gz_ch_basepoints_t *bp)
{
    t_str(t, " rev=");
    t_hex(t, bp->revocation, 33);
    t_str(t, " pay=");
    t_hex(t, bp->payment, 33);
    t_str(t, " del=");
    t_hex(t, bp->delayed, 33);
    t_str(t, " htlc=");
    t_hex(t, bp->htlc, 33);
    t_str(t, " anchor=");
    t_hex(t, bp->anchor, 33);
}

/* CHP_CMD_KEYS {12 scope, 14 key_index, 16 c[, 18 epoch]}: this side's keys,
 * logged for the other side's CHP_CMD_OPEN. */
static gz_status_t cmd_keys(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_bytes_t s, x, y, z;
    uint8_t factory[33], K[33], payout[34];
    gz_ch_basepoints_t bp;
    text_t t;
    uint32_t epoch = 0;
    gz_status_t st;
    if (!fix(cmd, 12, 32, &s) || !fix(cmd, 14, 4, &x) || !fix(cmd, 16, 4, &y)) return result(out, cmd, 400, "bad_request");
    if (fix(cmd, 18, 4, &z)) epoch = gz_get_u32(z.data);
    memset(K, 0, sizeof K);
    memset(payout, 0, sizeof payout);
    if (port->keys(port->ctx, s.data, epoch, gz_get_u32(x.data), gz_get_u32(y.data), factory, &bp, K, payout) != 0)
        return result(out, cmd, 409, "no_key");
    t.n = 0;
    t_str(&t, "chan-keys role=");
    t_str(&t, c->cfg.host ? "host" : "member");
    t_str(&t, " factory=");
    t_hex(&t, factory, 33);
    t_bp(&t, &bp);
    t_str(&t, " K=");
    t_hex(&t, K, 33);
    t_str(&t, " payout=");
    t_hex(&t, payout, 34);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}

/* CHP_CMD_OPEN {12 peer key, 14 scope, 16 key_index, 18 c, 20 the other
 * side's factory key, 22 its basepoints (rev, pay, del, htlc, anchor), and
 * from the host 24 the member's K and 26 its payout script[, 28 epoch][,
 * 30 the kickoff's parent outpoint: txid (hashing order) and u32 vout, a
 * real keyless output on a regtest chain]}: a channel over the stand-in
 * leaf; the host sends its opening. */
static gz_status_t cmd_open(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_chan_port_t *port = c->cfg.chan;
    gz_bytes_t pk, s, x, y, f, b, kk, po, z;
    uint8_t factory[33], K[33], payout[34];
    gz_ch_basepoints_t own;
    chp_chan_t *k;
    gz_status_t st;
    text_t t;
    if (!fix(cmd, 12, 33, &pk) || !fix(cmd, 14, 32, &s) || !fix(cmd, 16, 4, &x) || !fix(cmd, 18, 4, &y) ||
        !fix(cmd, 20, 33, &f) || !fix(cmd, 22, 5 * 33, &b))
        return result(out, cmd, 400, "bad_request");
    if (c->cfg.host && (!fix(cmd, 24, 33, &kk) || !fix(cmd, 26, 34, &po))) return result(out, cmd, 400, "bad_request");
    if (!(k = find_free(p))) return result(out, cmd, 409, "too_many_channels");
    memset(k, 0, sizeof *k);
    k->role = c->cfg.host ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
    memcpy(k->peer.key, pk.data, 33);
    memcpy(k->scope, s.data, 32);
    k->key_index = gz_get_u32(x.data);
    k->c = gz_get_u32(y.data);
    if (fix(cmd, 28, 4, &z)) k->key_epoch = gz_get_u32(z.data);
    memcpy(k->other_factory, f.data, 33);
    memcpy(k->other_bp.revocation, b.data, 33);
    memcpy(k->other_bp.payment, b.data + 33, 33);
    memcpy(k->other_bp.delayed, b.data + 66, 33);
    memcpy(k->other_bp.htlc, b.data + 99, 33);
    memcpy(k->other_bp.anchor, b.data + 132, 33);
    if (port->keys(port->ctx, k->scope, k->key_epoch, k->key_index, k->c, factory, &own, K, payout) != 0) {
        memset(k, 0, sizeof *k);
        return result(out, cmd, 409, "no_key");
    }
    if (c->cfg.host) {
        memcpy(k->member_K, kk.data, 33);
        memcpy(k->payout, po.data, 34);
    } else {
        memcpy(k->member_K, K, 33);
        memcpy(k->payout, payout, 34);
    }
    if (!standin_leaf(c, k, c->cfg.host ? factory : k->other_factory, c->cfg.host ? k->other_factory : factory,
                      fix(cmd, 30, 36, &z) ? z.data : NULL)) {
        memset(k, 0, sizeof *k);
        return result(out, cmd, 400, "bad_keys");
    }
    k->used = 1;
    k->revoked_high = GZ_CHE_NONE;
    k->funding_amount = 0;
    /* the channel id is the leaf's txid (CN-1); the signer derives it again at the bind */
    {
        uint8_t h[32];
        gz_ch_sha256(k->leaf, k->leaf_len, h);
        gz_ch_sha256(h, 32, k->channel_id);
    }
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (&p->ch[i] != k && p->ch[i].used && memcmp(p->ch[i].channel_id, k->channel_id, 32) == 0) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 409, "channel_exists");
        }
    if (k->role == GZ_CH_SIDE_HOST) {
        if (!c->cfg.keys.host_pub || !c->cfg.keys.host_pub(c->cfg.keys.ctx, k->link.local.key)) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 409, "no_key");
        }
        k->link.remote = k->peer;
        k->have_link = 1;
    }
    gz_chw_init(&k->file, k->channel_id, 0);
    if (k->role == GZ_CH_SIDE_MEMBER && chp_fee_ceiling(c, k->scope) == 0) {
        memset(k, 0, sizeof *k);   /* C463: no update_fee ceiling in the conditions, no channel (fail closed) */
        return result(out, cmd, 409, "no_fee_cap");
    }
    if (!activate(c, k, &own)) {
        memset(k, 0, sizeof *k);
        return result(out, cmd, 409, "bind_refused");
    }
    if ((st = save_open(c, k, &own, out)) != GZ_OK) return st;
    if (k->role == GZ_CH_SIDE_MEMBER && (st = watch_outpoint(k, out, k->channel_id, 0, CHP_BURY)) != GZ_OK) return st;
    t_head(&t, "chan-opened", k);
    t_str(&t, k->role == GZ_CH_SIDE_HOST ? " role=host" : " role=member");
    t_str(&t, " funding=");
    t_txid(&t, k->channel_id);
    t_str(&t, ":0 amount=");
    t_u64(&t, k->funding_amount);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    /* the stand-in path's bytes, for a regtest test that puts it on a chain */
    t_head(&t, "chan-standin", k);
    t_str(&t, " kickoff=");
    t_hex(&t, k->kickoff, k->kickoff_len);
    t_str(&t, " leaf=");
    t_hex(&t, k->leaf, k->leaf_len);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    if (k->role == GZ_CH_SIDE_HOST) {
        k->started = 1;
        if ((st = engine_result(c, k, gz_che_start(&k->e, &p->out), "start", out)) != GZ_OK) return st;
    }
    return result(out, cmd, 200, NULL);
}

static chp_chan_t *find_cmd(chp_t *p, gz_bytes_t cmd)
{
    gz_bytes_t v;
    if (gz_rec_find(cmd, 12, &v) != 1 || v.len == 0 || v.len > 32) return NULL;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && memcmp(p->ch[i].channel_id, v.data, v.len) == 0) return &p->ch[i];
    return NULL;
}

/* CHP_CMD_FEE {12 channel id (or its first bytes), 14 rate}: the host's update_fee, then its commitment. */
static gz_status_t cmd_fee(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = find_cmd(P(c), cmd);
    gz_bytes_t v;
    gz_status_t st;
    gz_che_err_t r;
    if (!k || !k->active || !fix(cmd, 14, 4, &v)) return result(out, cmd, 404, "no_channel");
    r = gz_che_update_fee(&k->e, gz_get_u32(v.data), &P(c)->out);
    if (r != GZ_CHE_OK) return result(out, cmd, 409, "refused");
    if ((st = apply(c, k, out)) != GZ_OK) return st;
    if ((st = commit_if_due(c, k, out)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}

/* Says yes to every credit: the hostile host's stand-in below, never an engine's configured gate. */
static int gate_yes(void *ctx, uint64_t owed_held, uint64_t owed_new)
{
    (void)ctx;
    (void)owed_held;
    (void)owed_new;
    return 1;
}

/* CHP_CMD_ADD {12 channel id (or its first bytes), 14 amount (8 bytes), 16
 * payment hash, 18 cltv[, 20 unchecked]}: the host's update_add_htlc, then
 * its commitment. With 20, the host's own zero-balance gate is skipped for
 * this one offer and put back at once: a stand-in for a hostile host, so the
 * tests can show the member refusing the credit (CN-17, revgate M-1). */
static gz_status_t cmd_add(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = find_cmd(P(c), cmd);
    gz_bytes_t a, h, l, u;
    gz_status_t st;
    gz_che_err_t r;
    if (!k || !k->active || !fix(cmd, 14, 8, &a) || !fix(cmd, 16, 32, &h) || !fix(cmd, 18, 4, &l))
        return result(out, cmd, 404, "no_channel");
    if (k->role != GZ_CH_SIDE_HOST) return result(out, cmd, 409, "not_host");
    if (fix(cmd, 20, 1, &u) && u.data[0] == 1) {
        int passed = k->e.cfg.gate_passed;
        int (*gate)(void *, uint64_t, uint64_t) = k->e.cfg.gate;
        k->e.cfg.gate_passed = 1;
        k->e.cfg.gate = gate_yes;
        r = gz_che_add(&k->e, get64(a.data), h.data, gz_get_u32(l.data), &P(c)->out);
        k->e.cfg.gate_passed = passed;
        k->e.cfg.gate = gate;
    } else {
        r = gz_che_add(&k->e, get64(a.data), h.data, gz_get_u32(l.data), &P(c)->out);
    }
    if (r == GZ_CHE_E_STATE) return result(out, cmd, 409, "not_ready");
    if (r != GZ_CHE_OK) return result(out, cmd, 409, "refused");
    if ((st = apply(c, k, out)) != GZ_OK) return st;
    if ((st = commit_if_due(c, k, out)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}

/* CHP_CMD_STATUS {12 channel id or its first bytes}: one line. */
static gz_status_t cmd_status(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = find_cmd(P(c), cmd);
    const gz_che_persist_t *s;
    text_t t;
    gz_status_t st;
    if (!k) return result(out, cmd, 404, "no_channel");
    s = &k->e.p;
    t_head(&t, "chan-status", k);
    t_str(&t, k->active ? " active=1" : " active=0");
    t_str(&t, " own_n=");
    t_n(&t, s->own_n);
    t_str(&t, " other_n=");
    t_n(&t, s->other_n);
    t_str(&t, " other_revoked=");
    t_n(&t, s->other_revoked);
    t_str(&t, " member_balance=");
    t_u64(&t, k->active ? gz_che_member_balance(&k->e) : 0);
    /* the zero-balance gate: its answer at the open or start, and the node's
     * gate asked now for one more sat to the member (CN-17) */
    t_str(&t, k->active && k->e.cfg.gate_passed ? " gate=1" : " gate=0");
    t_str(&t, k->active && chp_gate(k, gz_che_member_balance(&k->e), gz_che_member_balance(&k->e) + 1u)
                  ? " credit_gate=1" : " credit_gate=0");
    t_str(&t, " entries=");
    t_u64(&t, k->file.n_entries);
    t_str(&t, " penalties=");
    t_u64(&t, k->file.n_pen);
    t_str(&t, " revoked_high=");
    t_n(&t, k->revoked_high);
    t_str(&t, s->failed ? " failed=1" : " failed=0");
    t_str(&t, k->full ? " full=1" : " full=0");
    t_str(&t, " own_txid=");
    t_txid(&t, s->own_txid);
    t_str(&t, " other_txid=");
    t_txid(&t, s->other_txid);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}
#endif

static gz_status_t on_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t v;
    uint16_t code = 0;
    if (gz_rec_find(cmd, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
    if (code == GZ_CMD_CHAN_LOCKED_CLAIMS) return cmd_locked_claims(c, cmd, out);
#ifdef GZ_TEST_KINDS
    switch (code) {
    case CHP_CMD_KEYS: return cmd_keys(c, cmd, out);
    case CHP_CMD_OPEN: return cmd_open(c, cmd, out);
    case CHP_CMD_FEE: return cmd_fee(c, cmd, out);
    case CHP_CMD_STATUS: return cmd_status(c, cmd, out);
    case CHP_CMD_ADD: return cmd_add(c, cmd, out);
    }
#endif
    (void)code;
    (void)c;
    return result(out, cmd, 404, "unknown_command");
}

/* ---- the engine interface ------------------------------------------------- */

static gz_status_t chp_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_node_t *c = e;
    (void)at;
    if (rec->type == CHP_REC_OPEN) return load_open(c, rec);
    switch (rec->type) {
    case CHP_REC_COMMIT0: case CHP_REC_S1: case CHP_REC_S2: case CHP_REC_S3: case CHP_REC_S4: case CHP_REC_LOCAL:
    case CHP_REC_STATUS:
        return load_batch(c, rec);
    case CHP_REC_LWCLAIM:
        return load_lwc(c, rec);
    }
    return GZ_ERR_CORRUPT;
}

/* The start: every channel bound again and its engine restored; the
 * member's funding output watched again (rule 4), with every penalty the
 * file holds ready, whether or not the signer binds. */
static gz_status_t chp_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    *more = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        text_t t;
        if (!k->used) continue;
        if (k->role == GZ_CH_SIDE_MEMBER && (st = watch_outpoint(k, out, k->channel_id, 0, CHP_BURY)) != GZ_OK) break;
        for (uint32_t j = 0; j < k->n_lwc && st == GZ_OK; j++) {   /* rule 4: the claims not yet checked */
            if (k->lwc[j].checked) continue;
            if ((st = watch_outpoint(k, out, k->lwc[j].prev_txid, k->lwc[j].prev_vout, CHP_BURY)) == GZ_OK)
                st = lwc_line(out, "chan-lwclaim-resumed", k, j, NULL);
        }
        if (st != GZ_OK) break;
        /* L-1: a revocation whose penalties did not fit is said, never dropped quietly; the
         * channel takes nothing more (full) */
        if (k->lost && (st = log_line(out, "chan-watch-lost", k, "what=load")) != GZ_OK) break;
        if (!activate(c, k, NULL)) {
            st = log_line(out, "chan-bind-refused", k, NULL);
            continue;
        }
        if (k->role == GZ_CH_SIDE_HOST && c->cfg.keys.host_pub && c->cfg.keys.host_pub(c->cfg.keys.ctx, k->link.local.key)) {
            k->link.remote = k->peer;
            k->have_link = 1;
        }
        if (k->role == GZ_CH_SIDE_MEMBER && !gz_chw_room(&k->file, 2)) k->full = 1;
        t_head(&t, "chan-resumed", k);
        t_str(&t, " own_n=");
        t_n(&t, k->e.p.own_n);
        t_str(&t, " other_n=");
        t_n(&t, k->e.p.other_n);
        t_str(&t, " other_revoked=");
        t_n(&t, k->e.p.other_revoked);
        t_str(&t, " entries=");
        t_u64(&t, k->file.n_entries);
        st = log_text(out, &t);
    }
    return st;
}

static gz_status_t chp_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    switch (ev->kind) {
    case GZ_EVENT_MESSAGE_RECEIVED: return on_message(c, ev, out);
    case GZ_EVENT_PEER_CONNECTED:
    case GZ_EVENT_PEER_DISCONNECTED: return on_peer(c, ev, out);
    case GZ_EVENT_CHAIN:
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT) return on_spent(c, &ev->u.chain, out);
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP) return on_tip(c, &ev->u.chain, out);
        return GZ_OK;
    case GZ_EVENT_USER_COMMAND: return on_command(c, ev->u.user.bytes, out);
    default: return GZ_OK;
    }
}

static const gz_engine_ops_t CHP_OPS = {
    (uint16_t)GZ_AREA_CHANNEL, chp_load, chp_resume, chp_handle, CHP_MAX_STEP_ACTIONS, CHP_MAX_STEP_BYTES, 0,
};

const gz_engine_ops_t *gz_chp_ops(void)
{
    return &CHP_OPS;
}

gz_status_t gz_chp_init(gz_node_t *c)
{
    c->chp_on = 0;
    c->chp = NULL;
    if (!c->cfg.chan || !c->cfg.secp || !c->cfg.sign_mem || c->cfg.sign_mem_size < sizeof(sg_mem_t)) return GZ_OK;
    {
        const gz_chan_port_t *port = c->cfg.chan;
        if (!port->keys || !port->bind || !port->unbind) return GZ_ERR_ARGUMENT;
    }
    c->chp = &((sg_mem_t *)c->cfg.sign_mem)->chan;
    memset(c->chp, 0, sizeof *c->chp);
    c->chp_on = 1;
    return GZ_OK;
}
