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
 *   0x00050016 chan_spend     an automatic spend of the channel (its
 *                             penalties), recorded before it is made (row
 *                             234): the spends so far, on chain, the txids
 * AREA 0x0006 (SL2-E2b, payments): one record per payment-engine call that
 * saves, the engine's whole state after the call, typed by its first
 * P-record (0x00060002 invoice .. 0x0006000c forward_resolved, 0x00060010
 * payment_state when it has none); see "payments" below.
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
 * output's second-stage penalty the same way. A SECOND SPENDER (channel.md
 * 10.3b): a breach once recorded is given up only when ANOTHER spender of
 * the funding output is CHP_BURY deep (the chain has chosen it); a report of
 * another spender that is unconfirmed or less deep changes nothing: the
 * penalties go out at every tip and every watch stays, and each revoked
 * commitment named is answered (CHP_BREACHES at once) until one spender is
 * final. In the same way a penalty rests only while one of the member's own
 * rungs has its input with a confirmation, never for a stranger's spend
 * that is not final. The breaches answered are saved in every chan_spend
 * (field 11) and armed again at a start, before the chain says a word; the
 * confirmations of their inputs are memory only (the chain port answers
 * every watch anew). Fail closed: a member
 * whose file has no room for two more revocations takes no message that
 * could lead it to sign another host commitment (chan-watch-full), so no
 * revocation it cannot keep is ever accepted.
 *
 * The opening is messages.md 14.2's four messages (SL2-B9 B9-5: O1 to O4,
 * their terms checked, S5 before funding_signed, the commit0 hook for the
 * signing engine). NOT HERE YET: the creation round that starts it (B9-2;
 * until then a test-build command opens a channel over a stand-in leaf, at a
 * reserved c when it names the round, below), the factory's own terms
 * (B9-6; this build's config() stands in), the
 * host's own watch and penalties (10.4), the claims' transactions (SL2-D3b:
 * reported here), the tower blobs (SL2-B7), the guard record of R6 (the
 * revoked_high is kept in the S3 record). The zero-balance gate (C513): the
 * node's gate (zbgate.c) is asked at the open and at every start, and before
 * every update that would credit the member; until a design-2 factory is held
 * (#508, H1/G2) it answers no, so no member balance is ever credited. */
#include "internal.h"
#include "gazpacho/autospend.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/channel_standin.h"
#include "gazpacho/exit_drain.h"
#include "gazpacho/feecap.h"
#include "gazpacho/layout_tags.h"
#include <string.h>

#define CHP_REC_OPEN    0x00050002u
#define CHP_REC_COMMIT0 0x00050006u
#define CHP_REC_S1      0x00050008u
#define CHP_REC_S2      0x0005000au
#define CHP_REC_S3      0x0005000cu
#define CHP_REC_S4      0x0005000eu
#define CHP_REC_LOCAL   0x00050010u
#define CHP_REC_STATUS  0x00050014u
#define CHP_REC_SPEND   0x00050016u   /* chan_spend (row 234, SL2-E2b) */
#define CHP_REC_LWCLAIM 0x00050018u   /* locked_claim (rev2nd203 M-6) */
#define CHP_REC_INDEX   0x0005001cu   /* channel_index (journal.md 9.2; docs/notes/d2-open.md 4.1; B9-4) */
#define CHP_REC_J1      0x00050020u   /* release_ladder (journal.md 9.2a; CLAIM-SAFETY 9.7 J-1) */
#define CHP_REC_TERMS   0x00050022u   /* channel_terms (journal.md 9.2; B9c): a factory's channel's, with its channel_open */
#define CHP_REC_RESERVE 0x00050024u   /* channel_reserve (journal.md 9.2; terms.md 4.2a): the host's evidence */
#define CHP_REC_LIVE    0x00050026u   /* channel_live (journal.md 9.2; d2-open.md 3.2 R9): its factory went Live, its payment address */
enum {   /* release_ladder's fields */
    J1F_ID = 2,          /* channel_id */
    J1F_KIND = 4,        /* the entry kind: 1 the ladder (2 and 3 reserved: a tower's stored and sealed) */
    J1F_PAY = 6,         /* the payment's id, the host's update_add_htlc id (u64) */
    J1F_HASH = 8,        /* payment_hash */
    J1F_N = 10,          /* the host commitment the ladder spends (u64) */
    J1F_TXID = 12,       /* its txid */
    J1F_HTLC = 14,       /* the payment's index in its state (u8) */
    J1F_RUNGS = 16,      /* the count (u8), then each rung: a u16 length and the signed transaction */
    J1F_HOST = 18        /* CE-2, a covered payment: the cover key (x-only, 32), the count (u8), each host signature */
};
#define J1_KIND_LADDER 1u
static const uint8_t J1F_KNOWN[] = {J1F_ID, J1F_KIND, J1F_PAY, J1F_HASH, J1F_N, J1F_TXID, J1F_HTLC, J1F_RUNGS, J1F_HOST};
/* the release_ladder being loaded: in the payment engine's ladder buffer, which no call uses during the load */
#define J1_LOAD(p) (&(p)->pay.ladder)
#define PAY_REC_STATE   0x00060010u   /* payment_state: a batch with no P-record (this part's, journal.md open point 3) */
#define CHP_IDX_LIMIT   0x80000000u   /* c is 1 to 2^31 - 1 (keys.md 12.2) */
#define GZ_CHP_SPEND_ITEM 101u        /* chan_spend field 9: one penalty judged by the fee cap (save_spend) */
#define CHP_SPEND_BREACHES 11u        /* chan_spend field 11: the breaches answered (save_spend; channel.md 10.3b) */
_Static_assert(sizeof(((chp_t *)0)->spend_items) == GZ_CHP_SPEND_ITEM * GZ_CHW_MAX_ACT, "chan_spend field 9");

/* The stand-in terms of a test-build channel opened over no factory (channel.md 4, 6; ch_world.h's). A factory's
 * channel takes none of them (chanterms.h, B9c). */
#define CHP_FUNDING 1000500u
#define CHP_KICK (CHP_FUNDING + 240u)
#define CHP_DELAY 144u
#define CHP_RATE 100u          /* 0.1 sat/vB: R and commit_feerate */
#define CHP_PENALTY_RATE GZ_CH_PROTECT_RATE
#define CHP_LADDER_LEN (1u + 4u * GZ_CH_LADDER_RUNGS)   /* record 30: R_rungs, then one u32 rate per rung */

/* Signet's exit plan of a stand-in channel (exit.md 4.3). n and the deepest d are the deepest tree the program
 * accepts (decision C463, never a fixed d = 2), so the payment engine's final delta is the channel's L8 stand-in
 * (channel_standin.h). A factory's channel has its own (chanterms.h, B9c). */
#define PAY_A 6u
#define PAY_B 3u
#define PAY_M 14u
#define PAY_M_HOST 8u
#define PAY_N (GZ_NODE_EXIT_MAX_DEPTH + 3u)   /* n(member) = d + 3 at the deepest d */
#define PAY_D_MAX GZ_NODE_EXIT_MAX_DEPTH
#define PAY_MIN_SAT 100u            /* the stand-in terms' payment sizes (terms.md 4.6) */
#define PAY_MAX_SAT 200000u
#ifdef GZ_TEST_KINDS
/* test_pay_live's stop dates (rev206b M-2): far past any tip of a test run;
 * host_stop_credit = host_force_by - 6, as the payment simulator's */
#define PAY_TEST_FORCE_BY 500006u
#define PAY_TEST_STOP 500000u
#endif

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
#define CHP_CMD_GATE 0x7e95u
#define CHP_CMD_LEAVE 0x7e97u     /* S3-4: the towers, the watch disarmed, the stand-in plan's E (cmd_leave) */
#define CHP_CMD_HOSTPAY 0x7e98u   /* the host pays a member's invoice (payment.md 15a; cmd_hostpay) */
#define CHP_CMD_RESERVE 0x7e96u   /* B9-4: chp_index_reserve, as the creation round will call it (B9-5) */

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

#ifdef GZ_TEST_KINDS
/* Tests: 64-bit FNV-1a of n bytes, as 16 hex digits. */
static void t_digest(text_t *t, const void *b, size_t n)
{
    const uint8_t *q = b;
    uint64_t h = 0xcbf29ce484222325u;
    uint8_t d[8];
    for (size_t i = 0; i < n; i++) h = (h ^ q[i]) * 0x100000001b3u;
    gz_put_u64(d, h);
    t_hex(t, d, 8);
}
#endif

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
/* The 8 bytes a channel is named by in lines, views and alerts: the first 8 of its id, as always, for a leaf
 * pair's; a solo tree's two channels of one transaction share those, so theirs are the payment address's
 * (gz_ct_alias), which names the output. The rest of n is zero. */
static void chp_name(const chp_chan_t *k, uint8_t n[32])
{
    memset(n, 0, 32);
    gz_put_u64(n, gz_ct_alias(&k->ct, k->channel_id));                                      /* RULE-NODE:CT_NAME */
}

static void t_head(text_t *t, const char *what, const chp_chan_t *k)
{
    uint8_t n[32];
    chp_name(k, n);
    t->n = 0;
    t->s[0] = 0;
    t_str(t, what);
    t_str(t, " channel=");
    t_hex(t, n, 8);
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

/* Slot `k`, free, cleared and bound to its penalty file (sg_mem_t.files, by slot); NULL for NULL. */
static int op_waits(const gz_node_t *c, const chp_chan_t *k);
static chp_chan_t *clear_slot(gz_node_t *c, chp_chan_t *k)
{
    chp_t *p = P(c);
    if (!k) return NULL;
    memset(k, 0, sizeof *k);
    k->file = &((sg_mem_t *)c->cfg.sign_mem)->files[k - p->ch];
    return k;
}
static chp_chan_t *take_slot(gz_node_t *c) { return clear_slot(c, find_free(P(c))); }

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
static uint8_t lv_hold(gz_node_t *c, chp_chan_t *k);
static gz_status_t save_spend(gz_node_t *c, chp_chan_t *k, const uint8_t *txids, uint32_t n, gz_action_list_t *out);
static gz_status_t lv_after(gz_node_t *c, gz_action_list_t *out);
static void chp_env(gz_node_t *c, chp_chan_t *k)
{
    gz_che_env_t env;
    if (!k->active || c->tip == 0) return;
    memset(&env, 0, sizeof env);
    env.tip = c->tip;
    env.fee_high = 1;
    env.pkg_ok = 0;
    env.copy_any = 0;
    env.copy_through = GZ_CHE_NONE;
    env.hold = lv_hold(c, k);
    gz_che_set_env(&k->e, &env);
}

/* ---- the zero-balance gate (safety-rule.md 12; channel.md 14, CN-17) ------- */

/* channel.md CN-1a: which output channel k is, from its id and its terms; called wherever either is set. */
static void chp_place(chp_chan_t *k)
{
    gz_ct_outpoint(&k->ct, k->channel_id, k->chan_txid, &k->chan_vout);
}

/* The channel whose output is (txid, vout), or NULL: two channels of a solo tree share a transaction. */
static chp_chan_t *find_op(chp_t *p, const uint8_t txid[32], uint32_t vout)
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].chan_vout == vout && memcmp(p->ch[i].chan_txid, txid, 32) == 0)   /* RULE-NODE:CT_FIND_OUTPUT */
            return &p->ch[i];
    return NULL;
}

/* The factory of channel k, for the gate: the funding outpoint of the
 * member's round in k's scope (Complete or Live) whose held tree holds k's
 * leaf transaction byte for byte. None (a stand-in leaf, no round held, two
 * rounds) leaves *op zero: the gate finds no round, answers UNKNOWN and
 * refuses every credit. TODO(SL2-B9): the opening saves the factory's own. */
static void chp_factory(const gz_node_t *c, const chp_chan_t *k, gz_outpoint_t *op)
{
    const gz_sign_round_t *found = NULL;
    memset(op, 0, sizeof *op);
    if (k->have_fund_op) {   /* B9-5 (e): opened at its reservation, the factory's own outpoint */
        *op = k->fund_op;
        return;
    }
    if (!c->sign_on || !c->sign || k->leaf_len == 0) return;
    for (size_t i = 0; i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state != GZ_SIGN_ROUND_COMPLETE && r->state != GZ_SIGN_ROUND_LIVE) continue;
        if (memcmp(r->def.outer_digest, k->scope, 32) != 0) continue;
        for (uint16_t j = 0; j < r->def.n_items && j < GZ_SIGN_MAX_ITEMS; j++) {
            const gz_sign_item_t *it = &r->def.items[j];
            if (it->tx_len != k->leaf_len || memcmp(gz_sign_item_tx(&r->def, j), k->leaf, k->leaf_len) != 0) continue;
            if (found) return;   /* two rounds hold it: which is the factory's is not ours to pick */
            found = r;
            break;
        }
    }
    if (!found) return;
    memcpy(op->txid, found->def.funding_txid, 32);
    op->vout = found->def.funding_vout;
}

static chp_idx_t *idx_by_id(chp_t *p, const uint8_t id[32]);

#ifdef GZ_TEST_KINDS
/* --test-pay-live fakes the gate, the caps and the chain for a STAND-IN channel, which is over no factory. It says
 * nothing about a channel with a factory's terms: there the gate, the cap and the dates are the real ones, and with
 * the flag set its payments are not opened at all (pay_opens). */
static int stand_in_live(const gz_node_t *c, const chp_chan_t *k)
{
    return c->cfg.test_pay_live && !k->ct.factory;                                           /* RULE-NODE:PAY_LIVE_STANDIN */
}
#endif

/* The gate's answer for channel k (gz_c_zb_credit: fails closed), and the profile it derived (*profile, when not
 * NULL; UNKNOWN when a test's stand-in answered). */
static gz_zb_t chp_zb(gz_node_t *c, const chp_chan_t *k, uint64_t owed_held, uint64_t owed_new, gz_tree_profile_t *profile)
{
    gz_outpoint_t op;
    if (profile) *profile = GZ_PROFILE_UNKNOWN;
#ifdef GZ_TEST_KINDS
    /* CN-18 (tests only): the factory no longer passes the gate, as after a restore or a builder change */
    if (c->cfg.test_gate_failed) return owed_held > 0 ? GZ_ZB_GATE_FAILED : owed_new > 0 ? GZ_ZB_REFUSED : GZ_ZB_OK;
    if (stand_in_live(c, k)) return GZ_ZB_OK;   /* rev206b M-2: a design-2 factory past the gate (tests only) */
#endif
    chp_factory(c, k, &op);
#ifdef GZ_TEST_KINDS
    if (c->cfg.host) {   /* the host's own answer, for the member its reservation names (D-payon-2) */
        const chp_idx_t *x = idx_by_id(c->chp, k->channel_id);
        return gz_c_zb_credit_host(c, k->scope, &op, x ? x->pos : 0u, k->live.have, owed_held,
                                   owed_new, profile, NULL);                                 /* RULE-NODE:PAY_HOST_LIVE */
    }
#endif
    return gz_c_zb_credit(c, k->scope, &op, owed_held, owed_new, profile);
}

#ifdef GZ_TEST_KINDS
/* ---- payments on, in the capped test build only (d2-open.md 10, S-B and S-C; SOLO-SWITCHES.md rows 27, 28) ------
 * D-payon-1. A payment over a real factory's channel is allowed when, and only when, the zero-balance gate, asked
 * here on the factory this side saved, says that the member may hold a balance: a solo tree, its whole path held and
 * signed, its funding buried. No option, saved word or message opens it, and a leaf-pair factory is never opened
 * (its fee rates are not settled: SOLO-SWITCHES.md row 2). A program started with --test-pay-live opens none
 * (D-fix462-2). The answer is asked:
 *   - when the channel is bound (config), when its funding is found Live (op_live_go) and, while it is no, at each
 *     tip: a yes opens S-B (design2) and S-C (the real stop dates) together, for this run;
 *   - again by the channel engine before every credit (chp_gate), and before every payment this side's person starts
 *     (pay_still). A no there refuses, and freezes a member that holds a balance (CN-18). It does not close design2
 *     again: the payment engine would then fail a payment back that the member is owed.
 * What bounds the balance is unchanged: 0 at commitment 0, then at most UNPROTECTED_MAX (row 29). */

/* 1 if the gate says, now, that channel k's member may hold a balance in its solo-tree factory. */
static int pay_still(gz_node_t *c, const chp_chan_t *k)
{
    gz_tree_profile_t profile;
    if (chp_zb(c, k, 0, 1, &profile) != GZ_ZB_OK) return 0;                                 /* RULE-NODE:PAY_BY_GATE */
    return profile == GZ_PROFILE_SOLO;                                                       /* RULE-NODE:PAY_SOLO_ONLY */
}

/* Channel k's payments, opened if the gate says so: k->pay_open, its fee, and what the engine's configuration says. */
static int pay_opens(gz_node_t *c, chp_chan_t *k, gz_che_config_t *cfg)
{
    const chp_idx_t *x = idx_by_id(c->chp, k->channel_id);
    uint32_t base, ppm;
    k->pay_open = 0;
    if (c->cfg.test_pay_live) return 0;                                                      /* RULE-NODE:PAY_NOT_WITH_LIVE */
    if (!x || !pay_still(c, k)) return 0;
    if (!gz_ct_fee(c, gz_ct_round(c, x), &base, &ppm)) return 0;                             /* RULE-NODE:PAY_FEE_KNOWN */
    k->fee_base_msat = base;
    k->fee_ppm = ppm;
    k->pay_open = 1;
    cfg->gate_passed = 1;
    cfg->host_stop_credit = gz_ct_stop(&k->ct, k->role == GZ_CH_SIDE_MEMBER);                /* RULE-NODE:PAY_STOP_DATE */
    return 1;
}

/* The same for a channel already bound whose answer was no: 1 if it is yes now. Never one that is frozen. */
static int pay_opens_now(gz_node_t *c, chp_chan_t *k)
{
    return k->active && !k->pay_open && !gz_che_frozen(&k->e) && pay_opens(c, k, &k->e.cfg);   /* RULE-NODE:PAY_ASK_AGAIN */
}

int gz_chp_keeps_round(void *ctx, const gz_sign_round_t *r)
{
    const gz_node_t *c = ctx;
    chp_t *p = c->chp;
    /* one that ended without a factory is nothing the gate reads */
    if (!p || r->state == GZ_SIGN_ROUND_ABORTED || r->state == GZ_SIGN_ROUND_FAILED || r->state == GZ_SIGN_ROUND_DEAD) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_idx_t *x = p->ch[i].used ? idx_by_id(p, p->ch[i].channel_id) : NULL;
        if (x && memcmp(x->round_id, r->id, 32) == 0 && memcmp(x->scope, r->def.outer_digest, 32) == 0) return 1;   /* RULE-NODE:KEEPS_CHANNEL_ROUND */
    }
    return 0;
}

/* THE HOST'S OWN WATCH (D-fix462-3). A member that publishes its commitment has its balance on chain; one that still
 * pays through the host then spends it twice, and the host is the one that loses. So a host watches the output of each
 * solo-tree channel: from the start of a run or from Live on, it re-establishes the channel, without which nothing is
 * taken or offered, only once its chain view has answered that watch (reestablish); while the view has put the watch off
 * it fails back what that member offers (pay_env); and it stops the channel for good when the output is reported spent
 * (host_spent). It answers no revoked commitment: that is not built. */
static int host_watches(const chp_chan_t *k)
{
    return k->used && k->role == GZ_CH_SIDE_HOST && k->in_round && k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO;
}
#endif

/* The engine's gate (gz_che_config_t.gate): every update that would credit
 * the member is put to the node's gate first. 1 only on GZ_ZB_OK; a member
 * holding a balance whose factory fails the gate: GZ_CHE_GATE_FAILED, and
 * the engine freezes (CN-18). */
static int chp_gate(void *ctx, uint64_t owed_held, uint64_t owed_new)
{
    const chp_chan_t *k = ctx;
    gz_zb_t z;
    if (!k || !k->node) return 0;
    /* spec/exit.md C-9: while the factory's funding is reorganised out or void, no update credits the member,
     * the test build's stand-in gate included (one that moves only the host's side still passes). Asked here,
     * per update, never in the gate at the open and at a start (gate_passed): a stop that a burial lifts must
     * not leave the channel refused for good after a restart in the middle. */
    if (owed_new > owed_held && gz_fd_payments_stopped(k->node, k->scope)) return 0;  /* RULE-NODE:GUARD_STOPS_CREDIT */
    z = chp_zb(k->node, k, owed_held, owed_new, NULL);
    if (z == GZ_ZB_GATE_FAILED && k->role == GZ_CH_SIDE_MEMBER) return GZ_CHE_GATE_FAILED;   /* RULE-NODE:CN18_GATE_ANSWER */
    return z == GZ_ZB_OK;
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

/* ---- the channel's terms and dates (B9c; chanterms.h; docs/notes/d2-open.md 8) ------------------------- */

#ifdef GZ_TEST_KINDS
/* A channel of the test command over no factory: the stand-in terms, no end height, no payment kept. */
static void standin_terms(const gz_node_t *c, gz_ct_t *t)
{
    gz_ct_constants(t);
    t->claim_delay = GZ_CLAIM_DELAY_BEFORE_TERM;   /* over no factory: no terms to take D from */
    t->d = t->D = GZ_NODE_EXIT_MAX_DEPTH;
    t->rate = CHP_RATE;
    t->W = t->W_host = CHP_DELAY;
    t->n = PAY_N;
    /* P(R) as the signer's hold computes it (sg_hold_reserve), at the same rate */
    t->payout_reserve = gz_tree_payout_reserve(CHP_RATE);
    /* C463: L8's delta for the deepest tree the program accepts, never shorter than a real one */
    t->min_expiry_delta = gz_ch_standin_delta(GZ_NODE_EXIT_MAX_DEPTH);
    t->accept_delta = gz_ch_standin_accept_delta(GZ_NODE_EXIT_MAX_DEPTH);
    t->fwd_delta = gz_pay_fwd_delta_min(PAY_D_MAX, PAY_A, PAY_B, PAY_M_HOST, t->claim_delay);
    t->stop_credit = c->cfg.test_pay_live ? PAY_TEST_STOP : GZ_CH_STANDIN_STOP_UNKNOWN;
    t->force_by = t->stop_credit + 6u;
    t->stop_bound = t->stop_credit;
}
#endif

static gz_status_t ct_line(gz_action_list_t *out, const char *what, const chp_chan_t *k, const char *why)
{
    text_t t;
    const gz_ct_t *a = &k->ct;
    t_head(&t, what, k);
    if (why) {
        t_str(&t, " why=");
        t_str(&t, why);
        return log_text(out, &t);
    }
    t_str(&t, " d=");
    t_u64(&t, a->d);
    t_str(&t, " end=");
    t_u64(&t, a->end_height);
    t_str(&t, " amount=");
    t_u64(&t, a->capacity);
    t_str(&t, " rate=");
    t_u64(&t, a->rate);
    t_str(&t, " min_expiry_delta=");
    t_u64(&t, a->min_expiry_delta);
    t_str(&t, " stop=");
    t_u64(&t, gz_ct_stop(a, k->role == GZ_CH_SIDE_MEMBER));
    t_str(&t, " force_by=");
    t_u64(&t, a->force_by);
    if (a->host_reserve) {
        t_str(&t, " host_reserve=");
        t_u64(&t, a->host_reserve);
    }
    return log_text(out, &t);
}

/* Nothing new past the factory's dates (exit.md 4.4; d2-open.md 8, "unknown tip: refuse"): 1 when a factory's
 * channel may not be opened at the counted tip. */
static int ct_late(const gz_node_t *c, const chp_chan_t *k)
{
    if (!k->ct.factory) return 0;
    return c->tip == 0 || c->tip >= gz_ct_stop(&k->ct, k->role == GZ_CH_SIDE_MEMBER);      /* RULE-NODE:CT_NOT_LATE */
}

/* A saved commitment holds the terms its channel was opened with. */
static int ct_state_same(const gz_ct_t *t, const gz_ch_state_t *s, int pre_ce1)
{
    return s->funding_amount == t->capacity && s->payout_reserve == t->payout_reserve && s->W == t->W &&
           s->W_host == t->W_host && (pre_ce1 || s->claim_delay == t->claim_delay);
}

/* At a start, before the bind: NULL when channel k has its terms, else why it may not be set up. The saved terms
 * stand; the round, while the node holds it, must say the same of the factory, and so must the saved commitments.
 * A factory's channel saved before the terms were (an older journal) has none: never the stand-ins, never terms
 * made up now. The channel is then not set up (nothing is signed) and stays watched, its penalties armed. */
static const char *ct_at_start(gz_node_t *c, chp_chan_t *k)
{
    const chp_idx_t *x = NULL;
    gz_ct_t now;
    gz_ct_leaf_t lf;
    const char *why = NULL;
    int r;
    if (!k->have_fund_op) {
#ifdef GZ_TEST_KINDS
        standin_terms(c, &k->ct);
        return NULL;
#else
        return "no_factory";                                                                /* RULE-NODE:CT_NO_STANDIN */
#endif
    }
    if (!k->ct.factory) return "older";                                                     /* RULE-NODE:CT_OLDER_REFUSED */
    for (uint32_t i = 0; i < CHP_IDX_MAX && !x; i++)
        if (P(c)->idx[i].used && memcmp(P(c)->idx[i].channel_id, k->channel_id, 32) == 0) x = &P(c)->idx[i];
    if (!x) return "reservation";
    now = k->ct;   /* the constants are the channel's own, as saved; D is read again from the terms */
    r = gz_ct_from_round(c, x, &now, &lf, &why);
    if (r == GZ_CT_WRONG) return why;                                                       /* RULE-NODE:CT_START_WRONG */
    if (r == GZ_CT_OK) {
        if (!gz_ct_same_factory(&now, &k->ct)) return "terms";                              /* RULE-NODE:CT_START_SAME */
        if (memcmp(lf.funding.txid, k->fund_op.txid, 32) != 0 || lf.funding.vout != k->fund_op.vout) return "funding";
        if (lf.leaf_len != k->leaf_len || memcmp(lf.leaf, k->leaf, k->leaf_len) != 0 || lf.kick_len != k->kickoff_len ||
            (lf.kick_len && memcmp(lf.kick, k->kickoff, k->kickoff_len) != 0))
            return "leaf";
    }
    if (k->have_snap && ((k->snap.own_n != GZ_CHE_NONE && !ct_state_same(&k->ct, &k->snap.own_state, k->snap_pre_ce1)) ||
                         (k->snap.other_n != GZ_CHE_NONE && !ct_state_same(&k->ct, &k->snap.other_state, k->snap_pre_ce1))))
        return "state";                                                                     /* RULE-NODE:CT_STATE_SAME */
    return NULL;
}

/* The engine's configuration from the channel's fixed part. */
static void config(gz_node_t *c, chp_chan_t *k, const gz_ch_basepoints_t *own, const gz_che_signer_t *sg,
                   gz_che_config_t *cfg)
{
    uint64_t held;
    gz_zb_t z;
    gz_ch_state_t *st = &cfg->base;
    memset(cfg, 0, sizeof *cfg);
    cfg->role = (gz_ch_side_t)k->role;
    cfg->ready_at_reest = k->in_round;                                                      /* RULE-NODE:READY_AT_REEST */
    memcpy(st->funding_txid, k->chan_txid, 32);
    st->funding_vout = k->chan_vout;                                                      /* RULE-NODE:CT_COMMIT_OUTPUT */
    /* CN-1b: the member commitment's nSequence is the factory's form's, from the saved terms (record 54) */
    st->leaf_form = k->ct.factory && k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO ? GZ_CH_LEAF_FORM_SOLO : GZ_CH_LEAF_FORM_PAIR;   /* RULE-NODE:CT_COMMIT_SEQ */
    st->funding_amount = k->funding_amount;
    st->payout_reserve = k->ct.payout_reserve;
    st->W = k->ct.W;
    st->W_host = k->ct.W_host;
    st->claim_delay = k->ct.claim_delay;
    st->host = k->role == GZ_CH_SIDE_HOST ? *own : k->other_bp;
    st->member = k->role == GZ_CH_SIDE_HOST ? k->other_bp : *own;
    memcpy(st->member_K, k->member_K, 33);
    st->commit_feerate = k->ct.rate;
    st->penalty_rate = CHP_PENALTY_RATE;
    cfg->tree_rate = k->ct.rate;
    /* terms.md 4.2a: the member's L2a, and what the host offers up to; a host told more than the join by record 34
     * routes by the larger */
    cfg->host_reserve = k->said_reserve > k->ct.host_reserve ? k->said_reserve : k->ct.host_reserve;   /* RULE-NODE:RESERVE_LARGER */
    /* MT-58, the second lock (d2-open.md 10, S-C): no payment is kept, although the factory's own stop date is known
     * (k->ct), until pay_opens says otherwise, in a test build alone */
    cfg->host_stop_credit = GZ_CH_STANDIN_STOP_UNKNOWN;
#ifdef GZ_TEST_KINDS
    if (stand_in_live(c, k)) cfg->host_stop_credit = gz_ct_stop(&k->ct, k->role == GZ_CH_SIDE_MEMBER);   /* rev206b M-2 */
    if (stand_in_live(c, k)) cfg->balance_cap = UINT64_MAX;           /* the stand-in's signer has no cap (MT-54) */
#endif
    if (k->role == GZ_CH_SIDE_MEMBER) {
        cfg->min_expiry_delta = k->ct.min_expiry_delta;   /* the member's own depth (B9c) */
        cfg->accept_delta = k->ct.accept_delta;           /* L8a (I-2) */
        cfg->fee_ceiling = chp_fee_ceiling(c, k->scope);
    }
    cfg->chan_index = k->c;
    cfg->epoch = k->key_epoch;
    cfg->saved_pre_ce1 = k->have_snap && k->snap_pre_ce1;   /* the decoder's fix-up (CHE_TAG_BEFORE_CE1) */
    memcpy(cfg->payout_script, k->payout, 34);
    cfg->payout_len = 34;
    /* The gate at the open and at every start (CN-17, CN-18): may this factory's
     * channel hold any member balance, with what the member is owed now. An
     * INTERIM or unknown factory: no (refused, or failed with a balance held);
     * design 2: yes. Then every crediting update asks again (chp_gate). A
     * member owed something in a factory that fails it starts frozen (CN-18),
     * derived again here at every start from the held set. */
    held = chp_owed_saved(k);
    k->node = c;
    z = chp_zb(c, k, held, k->funding_amount > held ? k->funding_amount : held + 1u, NULL);
    cfg->gate_passed = z == GZ_ZB_OK;
    cfg->gate_failed = k->role == GZ_CH_SIDE_MEMBER && z == GZ_ZB_GATE_FAILED;   /* RULE-NODE:CN18_START */
#ifdef GZ_TEST_KINDS
    (void)pay_opens(c, k, cfg);   /* S-B and S-C together, by that same gate (D-payon-1) */
#endif
    cfg->gate = chp_gate;
    cfg->gate_ctx = k;
    cfg->signer = *sg;
    cfg->ctx = c->cfg.secp;
}

/* ---- the channel index (B9-4; docs/notes/d2-open.md 4.1) ------------------- */

static gz_status_t save_rec(gz_action_list_t *out, uint32_t type, const uint8_t *b, size_t n);

static uint8_t idx_role(const gz_node_t *c) { return c->cfg.host ? 1u : 2u; }

static chp_idx_t *idx_by_id(chp_t *p, const uint8_t id[32])
{
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (p->idx[i].used && memcmp(p->idx[i].channel_id, id, 32) == 0) return &p->idx[i];
    return NULL;
}

int gz_chp_leaf_over(const gz_node_t *c, const uint8_t txid[32], uint32_t vout)
{
    uint8_t id[32];
    const chp_idx_t *x = c->chp_on && gz_ct_channel_id(txid, vout, id) ? idx_by_id(c->chp, id) : NULL;   /* RULE-NODE:CT_OVER_OUTPUT */
    return x && x->state == 3u;
}

#ifdef GZ_TEST_KINDS
int gz_node_payout_held(const gz_node_t *c)
{
    for (uint32_t i = 0; c && c->chp_on && !c->cfg.host && i < CHP_IDX_MAX; i++)
        if (c->chp->idx[i].used && c->chp->idx[i].role == 2u && c->chp->idx[i].state == 2u) return 1;   /* RULE-NODE:PAYOUT_HELD */
    return 0;
}
#endif

static chp_idx_t *idx_by_c(chp_t *p, uint32_t epoch, uint32_t ci)
{
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (p->idx[i].used && p->idx[i].epoch == epoch && p->idx[i].c == ci) return &p->idx[i];
    return NULL;
}

/* One past the highest c of `epoch` that any channel_index (every state)
 * or channel_open record names, loaded or put into a batch this run, or
 * that was skipped this run; 0 when the epoch's indexes are spent. Never
 * taken from the signer's table. */
static uint32_t idx_next(const chp_t *p, uint32_t epoch)
{
    uint32_t hi = p->idx_skip_epoch == epoch ? p->idx_skip : 0;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (p->idx[i].used && p->idx[i].epoch == epoch && p->idx[i].c > hi) hi = p->idx[i].c;   /* RULE-NODE:IDX_ALL_STATES */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].key_epoch == epoch && p->ch[i].c > hi) hi = p->ch[i].c;   /* RULE-NODE:IDX_OPEN_COUNTS */
    return hi + 1u < CHP_IDX_LIMIT ? hi + 1u : 0;
}

/* The node-side check (4.1): 1 when c of `epoch` is named by a loaded
 * channel_open, bound or not, or by any reservation, loaded or in a batch
 * not yet confirmed. */
static int idx_taken(chp_t *p, uint32_t epoch, uint32_t ci)
{
    if (idx_by_c(p, epoch, ci)) return 1;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].key_epoch == epoch && p->ch[i].c == ci) return 1;
    return 0;
}

static gz_status_t idx_line(gz_action_list_t *out, const char *what, const uint8_t scope[32], uint32_t epoch, uint32_t ci,
                            const char *why)
{
    text_t t;
    t.n = 0;
    t.s[0] = 0;
    t_str(&t, what);
    t_str(&t, " c=");
    t_u64(&t, ci);
    t_str(&t, " epoch=");
    t_u64(&t, epoch);
    t_str(&t, " scope=");
    t_hex(&t, scope, 8);
    if (why) {
        t_str(&t, " why=");
        t_str(&t, why);
    }
    return log_text(out, &t);
}

static gz_status_t save_index(gz_node_t *c, const chp_idx_t *x, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, u32[4], u16[2];
    size_t at = 0;
    gz_status_t st = GZ_OK;
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, (t), (v), (n))
    PUT(2, x->channel_id, 32);
    gz_put_u32(u32, x->epoch);
    PUT(4, u32, 4);
    gz_put_u32(u32, x->c);
    PUT(6, u32, 4);
    PUT(8, &x->role, 1);
    PUT(10, x->scope, 32);
    PUT(12, x->round_id, 32);
    gz_put_u32(u32, x->key_index);
    PUT(14, u32, 4);
    if (x->role == 1u) {
        gz_put_u16(u16, x->pos);
        PUT(16, u16, 2);
    }
    PUT(18, &x->state, 1);
    if (x->role == 2u) PUT(20, &x->d, 1);
#undef PUT
    return st == GZ_OK ? save_rec(out, CHP_REC_INDEX, b, at) : st;
}

/* A channel_index record (journal.md 9.2): this node's role only; a later
 * record of a channel_id repeats its reservation with a state no lower; two
 * channel_ids under one (epoch, c) are a corrupt journal. */
static gz_status_t load_index(gz_node_t *c, const gz_record_t *rec)
{
    chp_t *p = P(c);
    chp_idx_t x, *e;
    gz_bytes_t v;
    memset(&x, 0, sizeof x);
    if (!fix(rec->bytes, 2, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(x.channel_id, v.data, 32);
    if (!fix(rec->bytes, 4, 4, &v)) return GZ_ERR_CORRUPT;
    x.epoch = gz_get_u32(v.data);
    if (!fix(rec->bytes, 6, 4, &v)) return GZ_ERR_CORRUPT;
    x.c = gz_get_u32(v.data);
    if (x.c == 0 || x.c >= CHP_IDX_LIMIT) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 8, 1, &v) || v.data[0] != idx_role(c)) return GZ_ERR_CORRUPT;
    x.role = v.data[0];
    if (!fix(rec->bytes, 10, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(x.scope, v.data, 32);
    if (!fix(rec->bytes, 12, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(x.round_id, v.data, 32);
    if (!fix(rec->bytes, 14, 4, &v)) return GZ_ERR_CORRUPT;
    x.key_index = gz_get_u32(v.data);
    if (x.role == 1u) {
        if (!fix(rec->bytes, 16, 2, &v)) return GZ_ERR_CORRUPT;
        x.pos = gz_get_u16(v.data);
    }
    if (!fix(rec->bytes, 18, 1, &v) || v.data[0] < 1u || v.data[0] > 3u) return GZ_ERR_CORRUPT;
    x.state = v.data[0];
    if (x.role == 2u) {
        if (!fix(rec->bytes, 20, 1, &v)) return GZ_ERR_CORRUPT;
        x.d = v.data[0];
    }
    if ((e = idx_by_id(p, x.channel_id)) != NULL) {
        if (e->epoch != x.epoch || e->c != x.c || e->key_index != x.key_index || e->pos != x.pos || e->d != x.d ||
            memcmp(e->scope, x.scope, 32) != 0 || memcmp(e->round_id, x.round_id, 32) != 0 || x.state < e->state)
            return GZ_ERR_CORRUPT;
        e->state = x.state;
        if (e->state == 3u) {   /* B9b: a channel opened in a round that can never exist: its place is free again */
            chp_chan_t *k = find_id(p, x.channel_id);
            if (k && k->in_round) memset(k, 0, sizeof *k);                                     /* RULE-NODE:OP_LOAD_FREED */
        }
        return GZ_OK;
    }
    if (idx_by_c(p, x.epoch, x.c)) return GZ_ERR_CORRUPT;   /* RULE-NODE:IDX_ONE_CHANNEL */
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        if (!p->idx[i].used) {
            x.used = 1;
            p->idx[i] = x;
            return GZ_OK;
        }
    return GZ_ERR_CORRUPT;   /* more reservations than the node keeps: fail closed */
}

gz_status_t chp_index_reserve(gz_node_t *c, const chp_idx_t *want, uint32_t *c_out, int *why, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_chan_port_t *port = c->cfg.chan;
    chp_idx_t x, *e, *slot = NULL;
    uint32_t ci;
    *c_out = 0;
    *why = CHP_IDX_FULL;
    if (!p) return GZ_ERR_ARGUMENT;
    if ((e = idx_by_id(p, want->channel_id)) != NULL) {
        /* the same (channel_id, round_id): the same channel after a restart, its c again; any other match on
         * channel_id alone is a corrupt or hostile state (revbsa L-3) */
        if (e->state != 3u && memcmp(e->round_id, want->round_id, 32) == 0 && memcmp(e->scope, want->scope, 32) == 0 &&
            e->epoch == want->epoch && e->key_index == want->key_index && e->pos == want->pos && e->d == want->d &&
            !e->refused) {   /* RULE-NODE:IDX_SAME_CHANNEL */
            *c_out = e->c;
            *why = CHP_IDX_SAME;
            return GZ_OK;
        }
        *why = CHP_IDX_HOSTILE;
        return idx_line(out, "chan-index-refused", want->scope, want->epoch, e->c, "hostile");
    }
    ci = idx_next(p, want->epoch);
    for (uint32_t i = 0; i < CHP_IDX_MAX && !slot; i++)
        if (!p->idx[i].used) slot = &p->idx[i];
    if (!ci || !slot) return idx_line(out, "chan-index-refused", want->scope, want->epoch, ci, "full");
    if (idx_taken(p, want->epoch, ci)) {   /* RULE-NODE:IDX_DUP_CHECK: a storage fault, nothing derived */
        *why = CHP_IDX_DUP;
        return idx_line(out, "chan-index-refused", want->scope, want->epoch, ci, "dup");
    }
    if (!port->index || port->index(port->ctx, want->scope, want->epoch, want->key_index, ci) != 0) {
        /* RULE-NODE:IDX_SIGNER_REFUSES: c is skipped, never given to another channel */
        p->idx_skip_epoch = want->epoch;
        p->idx_skip = ci;
        *why = CHP_IDX_REFUSED;
        return idx_line(out, "chan-index-refused", want->scope, want->epoch, ci, "signer");
    }
    x = *want;
    x.used = 1;
    x.c = ci;
    x.role = idx_role(c);
    x.state = 1;
    x.refused = 0;
    if (x.role == 1u) x.d = 0;
    else x.pos = 0;
    *slot = x;   /* RULE-NODE:IDX_ADVANCE_AT_BATCH: the allocator moves on now, whatever the batch becomes */
    *c_out = ci;
    *why = CHP_IDX_OK;
    {
        /* the line before the save (B9-2): the save is then last, so the creation round's next save (the
         * exposure record and the partial signatures, R3) is adjacent and joins its batch */
        gz_status_t st = idx_line(out, "chan-index-reserved", want->scope, want->epoch, ci, NULL);
        return st == GZ_OK ? save_index(c, slot, out) : st;
    }
}

/* The signer told of c before any key of it (a test command's c, or a saved
 * channel's at the start): refused when a reservation names it for another
 * scope or channel, or when the signer refuses. 1 when it may be used. */
static int idx_record(gz_node_t *c, const uint8_t scope[32], uint32_t epoch, uint32_t key_index, uint32_t ci,
                      const uint8_t *channel_id)
{
    const gz_chan_port_t *port = c->cfg.chan;
    chp_idx_t *e = idx_by_c(P(c), epoch, ci);
    if (e && (memcmp(e->scope, scope, 32) != 0 || e->state == 3u || e->refused ||
              (channel_id && memcmp(e->channel_id, channel_id, 32) != 0)))
        return 0;   /* RULE-NODE:IDX_RECORD_OWNER */
    return port->index && port->index(port->ctx, scope, epoch, key_index, ci) == 0;
}

/* ---- the signer's tree hold (SL2-B9 B9b; docs/notes/d2-open.md 7, TH-3) ----------
 * The node hands the signer the round's inputs, never a tree: the saved
 * round_propose, the scope's outer and current terms records as its lobby
 * stores them, with their signatures, the round_id its party signed (the
 * journal's word, [MILESTONE-ONLY] MT-69) and a member's payout index. The
 * signer recomputes the scope, checks every signature and builds the tree by
 * core/tree's rules itself (gz_sg_tree_hold). Asked at R3 (signslot.c) and
 * at every start, before any bind. A refusal leaves no hold: no channel of
 * the scope binds, its watcher still runs, and the node says why
 * (chan-hold-missing). */
static gz_status_t hold_line(gz_action_list_t *out, const char *what, const uint8_t scope[32], const uint8_t round_id[32],
                             const char *at, const char *why)
{
    text_t t;
    t.n = 0;
    t.s[0] = 0;
    t_str(&t, what);
    t_str(&t, " scope=");
    t_hex(&t, scope, 8);
    t_str(&t, " round=");
    t_hex(&t, round_id, 8);
    t_str(&t, " at=");
    t_str(&t, at);
    if (why) {
        t_str(&t, " why=");
        t_str(&t, why);
    }
    return log_text(out, &t);
}

static gz_status_t op_park(gz_node_t *c, const uint8_t scope[32], const uint8_t round_id[32], const char **why, gz_action_list_t *out);
gz_status_t gz_chp_hold(gz_node_t *c, const gz_sign_round_t *r, uint32_t epoch, uint32_t key_index, const char *at,
                        int *held, gz_action_list_t *out)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_chan_hold_t h;
    const slot_t *s;
    const char *why = NULL;
    int i;
    *held = 0;
    memset(&h, 0, sizeof h);
    memcpy(h.scope, r->def.outer_digest, 32);
    h.key_epoch = epoch;
    h.key_index = key_index;
    h.propose = r->proposal;
    h.propose_len = r->proposal_len;
    h.signed_round_id = r->id;
    i = gz_route_slot_by_scope(c, r->def.outer_digest);
    s = i >= 0 ? &c->slots[i] : NULL;
    /* the terms as its lobby stores them: once the lobby is gone there is nothing to hold from (D-b92-10) */
    if (!s || s->kind != SLOT_KIND_LOBBY || s->host != c->cfg.host || r->proposal_len == 0)
        why = "lobby";
    else if (s->host) {
        h.outer = s->lobby.h.outer;
        h.outer_len = s->lobby.h.outer_len;
        h.outer_sig = s->lobby.h.outer_sig;
        h.current = s->lobby.h.current;
        h.current_len = s->lobby.h.current_len;
        h.current_sig = s->lobby.h.current_sig;
    } else if (!s->lobby.m.have_terms || s->lobby.m.payout_records == 0)
        why = "lobby";   /* a design-2 member's seat has its payout index (B9-1) */
    else {
        h.outer = s->lobby.m.outer;
        h.outer_len = s->lobby.m.outer_len;
        h.outer_sig = s->lobby.m.outer_sig;
        h.current = s->lobby.m.current;
        h.current_len = s->lobby.m.current_len;
        h.current_sig = s->lobby.m.current_sig;
        h.payout_index = s->lobby.m.payout_index;
    }
    if (!why && at[0] == 'r') {   /* the lobby's earlier attempts let go of the signer first (at a round's R3 or R4, not at a start: hold_at_start has chosen) */
        gz_status_t st = op_park(c, r->def.outer_digest, r->id, &why, out);
        if (st != GZ_OK) return st;
    }
    if (!why && (!port->hold || port->hold(port->ctx, &h) != 0)) why = "signer";   /* RULE-NODE:HOLD_SIGNER_SAYS */
    if (why) return hold_line(out, "chan-hold-missing", r->def.outer_digest, r->id, at, why);
    *held = 1;
    return hold_line(out, "chan-hold", r->def.outer_digest, r->id, at, NULL);
}

/* TH-3 at the start: the round of every reservation not ended by Dead (nor refused by the signer at this
 * start) held again, each round once, before any bind. A round the signing engine no longer holds (or holds
 * as Dead, or as an attempt the host gave up) gives no hold. */
static const gz_sign_round_t *op_hold_round(const gz_node_t *c, const uint8_t scope[32], const uint8_t round_id[32]);
static int op_held_other(const gz_node_t *c, const chp_idx_t *x);
static gz_status_t hold_at_start(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < CHP_IDX_MAX && st == GZ_OK; i++) {
        const chp_idx_t *x = &p->idx[i];
        const gz_sign_round_t *r = NULL;
        int dup = 0, held = 0;
        if (!x->used || x->state == 3u || x->refused) continue;   /* RULE-NODE:HOLD_START_STATES */
        for (uint32_t j = 0; j < i && !dup; j++)
            dup = p->idx[j].used && p->idx[j].state != 3u && !p->idx[j].refused &&
                  memcmp(p->idx[j].round_id, x->round_id, 32) == 0 && memcmp(p->idx[j].scope, x->scope, 32) == 0;
        if (dup) continue;
        r = op_hold_round(c, x->scope, x->round_id);
        if (r && op_held_other(c, x)) continue;                                            /* RULE-NODE:HOLD_START_ONE */
        if (!r) {
            st = hold_line(out, "chan-hold-missing", x->scope, x->round_id, "start", "round");
            continue;
        }
        st = gz_chp_hold(c, r, x->epoch, x->key_index, "start", &held, out);
    }
    return st;
}

/* Bind the signer and set the engine up: from the saved state if any. */
static int activate(gz_node_t *c, chp_chan_t *k, gz_ch_basepoints_t *own_bp)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_chan_bind_t b;
    gz_che_signer_t sg;
    gz_che_config_t cfg;
    uint8_t txid[32], factory[33], K[33], payout[34];
    gz_ch_paid_t paid[GZ_CHE_MAX_UPD], prev_paid[GZ_CHE_MAX_UPD];
    uint64_t amount = 0;
    gz_ch_basepoints_t bp;
    if (k->ct.n == 0) return 0;   /* RULE-NODE:CT_BEFORE_BIND: no terms, no signer */
    if (k->ct.factory) k->funding_amount = k->ct.capacity;   /* the leaf the signer binds must hold exactly this */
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
    b.kickoff = k->kickoff_len ? k->kickoff : NULL;   /* a solo tree's channel has none (CN-1a) */
    b.kickoff_len = k->kickoff_len;
    b.leaf = k->leaf;
    b.leaf_len = k->leaf_len;
    b.own_completed = k->have_snap ? k->snap.own_n : GZ_CHE_NONE;
    b.other_signed = k->have_snap ? k->snap.other_n : GZ_CHE_NONE;
    if (k->have_snap) {
        memcpy(b.other_txid, k->snap.other_txid, 32);
        /* A5: the states the signer proves, and derives the member's next balance from (P-5) */
        if (k->snap.own_n != GZ_CHE_NONE) {
            b.own_state = &k->snap.own_state;
            b.own_sig = k->snap.own_sig;
        }
        if (k->snap.other_n != GZ_CHE_NONE) {
            b.other_state = &k->snap.other_state;
            b.prev_state = &k->snap.prev_state;
            b.prev_txid = k->snap.prev_txid;
        }
        b.n_paid = gz_che_paid_between(&k->snap, 0, paid);
        b.paid = paid;
        b.n_prev_paid = gz_che_paid_between(&k->snap, 1, prev_paid);
        b.prev_paid = prev_paid;
    }
    if (k->role == GZ_CH_SIDE_MEMBER) {
        b.payout = k->payout;
        b.payout_len = 34;
    } else {
        /* TH-4: the host's bind names the member whose channel this is, as its reservation records it */
        const chp_idx_t *x = idx_by_id(P(c), k->channel_id);
        if (x && x->role == 1u && memcmp(x->scope, k->scope, 32) == 0 && x->c == k->c) b.member = x->pos;   /* RULE-NODE:HOLD_HOST_MEMBER */
    }
    memset(&sg, 0, sizeof sg);
    if (port->bind(port->ctx, &b, &sg, txid, &amount) != 0) return 0;
    /* the signer bound the transaction this node names; which output of it, the signer takes from its own hold */
    if (memcmp(txid, k->chan_txid, 32) != 0 || (k->funding_amount && amount != k->funding_amount)) {   /* RULE-NODE:CT_BIND_TXID */
        port->unbind(port->ctx, &sg);
        return 0;
    }
    k->funding_amount = amount;
    config(c, k, own_bp, &sg, &cfg);
    if ((k->have_snap ? gz_che_restore(&k->e, &cfg, &k->snap) : gz_che_init(&k->e, &cfg)) != GZ_CHE_OK) {
        port->unbind(port->ctx, &sg);
        return 0;
    }
    if (k->have_snap && c->cfg.test_secret)   /* the secret scan (8.3), test builds: the preimages it holds */
        for (uint32_t i = 0; i < k->snap.n_upd && i < GZ_CHE_MAX_UPD; i++)
            if (k->snap.upd[i].kind == GZ_CHE_FULFILL)
                c->cfg.test_secret(c->cfg.test_secret_ctx, "channel_preimage_restored", k->snap.upd[i].preimage, 32);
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
    if (k->kickoff_len) {   /* none in a solo tree (CN-1a) */
        PUT(26, k->kickoff, k->kickoff_len);
    }
    PUT(28, k->leaf, k->leaf_len);
    if (k->have_fund_op) {   /* B9-5 (e): the funding outpoint, of a channel opened at its reservation */
        uint8_t op[36];
        memcpy(op, k->fund_op.txid, 32);
        gz_put_u32(op + 32, k->fund_op.vout);
        PUT(30, op, 36);
        if (k->in_round) {      /* B9b: opened by its creation round; K's receive index (the host: 0) */
            gz_put_u32(u32, k->k_index);
            PUT(34, u32, 4);                                                                /* RULE-NODE:OP_SAVED_IN_ROUND */
        }
    }
    /* its slot, by which the payment records name it (odd: an older program passes it over). Of every channel, a test
     * command's too: a channel opened in its round is saved when its opening is answered, not when it took its slot, so a
     * record without one, saved in between, would take that slot at the start */
    const uint8_t slot = (uint8_t)(k - P(c)->ch);
    PUT(35, &slot, 1);                                                                      /* RULE-NODE:OPEN_SLOT_SAVED */
#undef PUT
    if (st == GZ_OK) st = save_rec(out, CHP_REC_OPEN, b, at);
    if (st == GZ_OK && k->ct.factory) {
        /* B9c: its terms, in the same batch. A record of their own: a program that does not know its type, an even
         * one, does not start (journal.md 6), where an unknown field of channel_open was passed over */
        uint8_t ct[GZ_CT_RECORD];
        at = 0;
        gz_ct_encode(&k->ct, ct);
        st = gz_rec_put(b, CHP_OPEN_MAX, &at, 2, k->channel_id, 32);
        if (st == GZ_OK) st = gz_rec_put(b, CHP_OPEN_MAX, &at, 4, ct, sizeof ct);
        if (st == GZ_OK && k->ct.host_reserve) {   /* only one: a channel without it keeps its bytes (terms.md 4.2a) */
            uint8_t u64[8];
            gz_put_u64(u64, k->ct.host_reserve);
            st = gz_rec_put(b, CHP_OPEN_MAX, &at, 6, u64, 8);                              /* RULE-NODE:CT_RESERVE_SAVED */
        }
        if (st == GZ_OK) st = save_rec(out, CHP_REC_TERMS, b, at);                          /* RULE-NODE:CT_SAVED */
    }
    return st;
}

/* channel_open's and channel_terms' even fields: another is a later version's (journal.md 9.2), and so are terms of a
 * version above this build's */
static const uint8_t OPEN_KNOWN[] = {2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 34};
static const uint8_t TERMS_KNOWN[] = {2, 4, 6};
static const uint8_t LIVE_KNOWN[] = {2, 4, 6};
static int even_known(gz_bytes_t b, const uint8_t *known, size_t nk, uint64_t *unknown);
static int open_known(const gz_record_t *rec, uint64_t *unknown)
{
    int terms = rec->type == CHP_REC_TERMS;
    gz_bytes_t v;
    if (rec->type == CHP_REC_LIVE) return even_known(rec->bytes, LIVE_KNOWN, sizeof LIVE_KNOWN, unknown);
    if (!even_known(rec->bytes, terms ? TERMS_KNOWN : OPEN_KNOWN, terms ? sizeof TERMS_KNOWN : sizeof OPEN_KNOWN, unknown))
        return 0;
    if (terms && gz_rec_find(rec->bytes, 4, &v) == 1 && gz_ct_newer(v.data, v.len)) {       /* RULE-NODE:CT_NEWER */
        *unknown = 4;
        return 0;
    }
    return 1;
}

static gz_status_t load_open(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    gz_ch_basepoints_t own;
    uint64_t unknown;
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    if (!open_known(rec, &unknown)) return GZ_ERR_VERSION;                                  /* RULE-NODE:OPEN_EVEN_UNKNOWN */
    if (!fix(rec->bytes, 2, 32, &v) || find_id(P(c), v.data)) return GZ_ERR_CORRUPT;
    const uint8_t *const id = v.data;
    switch (gz_rec_find(rec->bytes, 35, &v)) {
    case 0: k = find_free(P(c)); break;   /* an older program's: in the order of the records, as it was */
    case 1:                               /* the slot it was saved in, or the payment records would name another channel */
        if (v.len != 1 || v.data[0] >= GZ_NODE_MAX_CHANNELS || P(c)->ch[v.data[0]].used) return GZ_ERR_CORRUPT;   /* RULE-NODE:OPEN_SLOT_KEPT */
        k = &P(c)->ch[v.data[0]];
        break;
    default: return GZ_ERR_CORRUPT;
    }
    if (!(k = clear_slot(c, k))) return GZ_ERR_CORRUPT;
    memcpy(k->channel_id, id, 32);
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
    /* field 26, the kickoff: absent for a solo tree's channel, which has none (CN-1a); its terms, which follow in
     * the same batch, must then say so (load_terms), and a leaf pair's channel without one stays corrupt there */
    switch (gz_rec_find(rec->bytes, 26, &v)) {
    case 0:
        k->kickoff_len = 0;
        break;
    case 1:
        if (v.len == 0 || v.len > sizeof k->kickoff) return GZ_ERR_CORRUPT;
        memcpy(k->kickoff, v.data, v.len);
        k->kickoff_len = v.len;
        break;
    default: return GZ_ERR_CORRUPT;
    }
    if (gz_rec_find(rec->bytes, 28, &v) != 1 || v.len == 0 || v.len > sizeof k->leaf) return GZ_ERR_CORRUPT;
    memcpy(k->leaf, v.data, v.len);
    k->leaf_len = v.len;
    /* journal.md 9.2's order rule: a channel_open with the funding outpoint needs a channel_index of its
     * channel_id and c, in an earlier batch or its own */
    if (gz_rec_find(rec->bytes, 30, &v) == 1) {
        const chp_idx_t *x = idx_by_id(P(c), k->channel_id);
        if (v.len != 36 || !x || x->c != k->c || x->epoch != k->key_epoch || x->state < 2u)   /* RULE-NODE:OPEN_NEEDS_INDEX */
            return GZ_ERR_CORRUPT;
        memcpy(k->fund_op.txid, v.data, 32);
        k->fund_op.vout = gz_get_u32(v.data + 32);
        k->have_fund_op = 1;
    }
    /* no kickoff: only a factory's channel, whose terms then say it is a solo tree's (load_terms) */
    if (k->kickoff_len == 0 && !k->have_fund_op) return GZ_ERR_CORRUPT;                     /* RULE-NODE:OPEN_KICKOFF */
    switch (gz_rec_find(rec->bytes, 34, &v)) {   /* B9b: opened by its creation round */
    case 0: break;
    case 1:
        if (v.len != 4 || !k->have_fund_op) return GZ_ERR_CORRUPT;
        k->k_index = gz_get_u32(v.data);
        if (k->role == GZ_CH_SIDE_HOST ? k->k_index != 0 : k->k_index >= GZ_LOBBY_PAYOUT_INDEX_END) return GZ_ERR_CORRUPT;
        k->in_round = 1;
        break;
    default: return GZ_ERR_CORRUPT;
    }
    k->used = 1;
    k->revoked_high = GZ_CHE_NONE;
    chp_place(k);   /* output 0 of its id's transaction until its terms say otherwise (load_terms) */
    gz_chw_init(k->file, k->chan_txid, k->chan_vout);
    return GZ_OK;
}

/* B9c: the factory's terms of a channel opened over one. No record: an older build's channel, refused at the start
 * (ct_at_start). For no channel, one without a factory, one that has them or has a commitment saved, unreadable, or
 * of another depth than the reservation's: corrupt. */
static gz_status_t load_terms(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    const chp_idx_t *x;
    gz_bytes_t v;
    uint64_t unknown;
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    if (!open_known(rec, &unknown)) return GZ_ERR_VERSION;                                  /* RULE-NODE:TERMS_EVEN_UNKNOWN */
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data))) return GZ_ERR_CORRUPT;
    if (!k->have_fund_op || k->ct.factory || k->have_snap) return GZ_ERR_CORRUPT;           /* RULE-NODE:CT_LOAD_ONCE */
    x = idx_by_id(P(c), k->channel_id);
    if (!x || !fix(rec->bytes, 4, GZ_CT_RECORD, &v) || !gz_ct_decode(v.data, v.len, &k->ct)) return GZ_ERR_CORRUPT;
    if (x->role == 2u && x->d != k->ct.d) return GZ_ERR_CORRUPT;                            /* RULE-NODE:CT_LOAD */
    if (gz_rec_find(rec->bytes, 6, &v) == 1) {   /* terms.md 4.2a: never 0, never above half of channel_sat */
        /* channel_sat, the bound's base in terms.md 4.2a: the leaf output less the payout's fee (chanterms.c) */
        uint64_t sat = k->ct.capacity > k->ct.payout_reserve ? k->ct.capacity - k->ct.payout_reserve : 0;
        if (v.len != 8 || gz_get_u64(v.data) == 0 || gz_get_u64(v.data) > sat / 2) return GZ_ERR_CORRUPT;   /* RULE-NODE:CT_RESERVE_LOAD */
        k->ct.host_reserve = gz_get_u64(v.data);
    }
    if ((k->kickoff_len == 0) != (k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO)) return GZ_ERR_CORRUPT;   /* RULE-NODE:CT_LOAD_KICKOFF */
    /* CN-1a: the output its terms name, before anything of the channel is watched or its penalties are read */
    chp_place(k);
    gz_chw_init(k->file, k->chan_txid, k->chan_vout);                                       /* RULE-NODE:CT_LOAD_OUTPUT */
    return GZ_OK;
}

/* terms.md 4.2a: the host's evidence that accept_channel's record 34 was not the join's record 10. Once, and only
 * where they differ; the channel routes by the larger (config). */
static gz_status_t save_said(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, u64[8];
    size_t at = 0;
    gz_status_t st = gz_rec_put(b, CHP_REC_MAX, &at, 2, k->channel_id, 32);
    gz_put_u64(u64, k->said_reserve);
    if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, 4, u64, 8);
    k->said_unsaved = 0;
    return st == GZ_OK ? save_rec(out, CHP_REC_RESERVE, b, at) : st;
}

static gz_status_t load_said(gz_node_t *c, const gz_record_t *rec)
{
    static const uint8_t KNOWN[] = {2, 4};
    chp_chan_t *k;
    gz_bytes_t v;
    uint64_t unknown;
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    if (!even_known(rec->bytes, KNOWN, sizeof KNOWN, &unknown)) return GZ_ERR_VERSION;
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data)) || k->role != GZ_CH_SIDE_HOST || k->said_have ||
        !fix(rec->bytes, 4, 8, &v) || gz_get_u64(v.data) == k->ct.host_reserve)
        return GZ_ERR_CORRUPT;                                                              /* RULE-NODE:SAID_LOAD */
    k->said_reserve = gz_get_u64(v.data);
    k->said_have = 1;
    return GZ_OK;
}

/* The channel's newest state: its engine's while it is bound, else the one it was parked or loaded with. */
static const gz_che_persist_t *chan_state(const chp_chan_t *k)
{
    return k->active ? &k->e.p : k->have_snap ? &k->snap : NULL;
}

/* 1 if both commitments 0 are stored, fully signed (d2-open.md 3.2 R9: without the member's own, no channel). */
static int op_commit0(const chp_chan_t *k)
{
    const gz_che_persist_t *q = chan_state(k);
    return q && !q->failed && q->own_n != GZ_CHE_NONE && q->other_n != GZ_CHE_NONE;          /* RULE-NODE:OP_LIVE_COMMIT0 */
}

/* alias(ch) (payment.md 1): a channel opened in its round has the word its host drew for it. One opened over no round
 * (test builds) has the name both sides work out. */
static uint64_t chan_alias(const chp_chan_t *k)
{
    return k->in_round ? k->live.alias : gz_ct_alias(&k->ct, k->channel_id);                 /* RULE-NODE:CT_ALIAS */
}

/* 1 if `alias` can name channel k: some word, and no other channel's here. */
static int op_alias_free(gz_node_t *c, const chp_chan_t *k, uint64_t alias)
{
    const chp_t *p = P(c);
    if (alias == 0) return 0;                                                                /* RULE-NODE:OP_ALIAS_ZERO */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && &p->ch[i] != k && chan_alias(&p->ch[i]) == alias) return 0;     /* RULE-NODE:OP_ALIAS_ONE */
    return 1;
}

/* channel_live {2 channel id, 4 its funding output (36), 6 its payment address (u64; a member's, once it knows it)}. */
static gz_status_t save_live(gz_node_t *c, const chp_chan_t *k, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, op[36], u64[8];
    size_t at = 0;
    gz_status_t st = gz_rec_put(b, CHP_REC_MAX, &at, 2, k->channel_id, 32);
    memcpy(op, k->fund_op.txid, 32);
    gz_put_u32(op + 32, k->fund_op.vout);
    if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, 4, op, 36);
    gz_put_u64(u64, k->live.alias);
    if (st == GZ_OK && k->live.alias) st = gz_rec_put(b, CHP_REC_MAX, &at, 6, u64, 8);
    return st == GZ_OK ? save_rec(out, CHP_REC_LIVE, b, at) : st;
}

/* Once for a channel, or, a member's, once more with its address; never without its commitments 0. */
static gz_status_t load_live(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    uint64_t unknown, alias = 0;
    int f;
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    if (!open_known(rec, &unknown)) return GZ_ERR_VERSION;                                   /* RULE-NODE:LIVE_EVEN_UNKNOWN */
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data)) || !k->in_round || !op_commit0(k)) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 4, 36, &v) || memcmp(v.data, k->fund_op.txid, 32) != 0 || gz_get_u32(v.data + 32) != k->fund_op.vout)
        return GZ_ERR_CORRUPT;                                                               /* RULE-NODE:LIVE_LOAD_FUNDING */
    if ((f = gz_rec_find(rec->bytes, 6, &v)) < 0 || (f == 1 && v.len != 8)) return GZ_ERR_CORRUPT;
    if (f == 1) alias = gz_get_u64(v.data);
    if (f == 1 ? !op_alias_free(c, k, alias) : k->role == GZ_CH_SIDE_HOST) return GZ_ERR_CORRUPT;
    if (k->live.have && (k->live.alias || !alias)) return GZ_ERR_CORRUPT;                    /* RULE-NODE:LIVE_LOAD_ONCE */
    k->live.have = 1;
    k->live.due = 1;                                                                         /* RULE-NODE:LIVE_DUE_AT_START */
    k->live.alias = alias;
    return GZ_OK;
}

/* The record types holding a channel's snapshot (load_batch), and the payment engine's (load_pay). */
static int chan_snap_type(uint32_t t)
{
    switch (t) {
    case CHP_REC_COMMIT0: case CHP_REC_S1: case CHP_REC_S2: case CHP_REC_S3: case CHP_REC_S4: case CHP_REC_LOCAL:
    case CHP_REC_STATUS:
        return 1;
    }
    return 0;
}

static int pay_snap_type(uint32_t t)
{
    switch (t) {
    case 0x00060002u: case 0x00060004u: case 0x00060006u: case 0x00060008u: case 0x0006000au: case 0x0006000cu:
    case 0x00060014u: case 0x00060016u: case 0x00060018u: case 0x0006001au: case 0x0006001cu:
    case PAY_REC_STATE:
        return 1;
    }
    return 0;
}

/* ---- the snapshots (spec/journal.md 9.5; JOURNAL-STEP1.md 3) ----------- *
 * A channel or payment record holds its engine's whole state, as before, in
 * exactly one field: whole (as written before journal step 1, still read) or
 * sparse (written from step 1 on: its zero bytes skipped, its layout tag and
 * length carried). Another layout or length is a record another version
 * wrote: GZ_ERR_VERSION, never corruption (D-jstep1-5, D-jstep1-7). */
enum {   /* a channel record's fields (0x00050006 .. 0x00050014) */
    CHF_ID = 2,
    CHF_FLAGS = 4,
    CHF_WHOLE = 6,       /* gz_che_persist_t as bytes: older journals */
    CHF_S3_N = 8,
    CHF_PEN = 10,
    CHF_HIGH = 12,
    CHF_S4 = 14,
    CHF_SPARSE = 16,     /* gz_che_persist_t, sparse (gazpacho/sparse.h) */
    CHF_SECRET = 22,     /* S3: the counterparty's per-commitment secret for n (W2-0, CH-19's entry) */
    CHF_CLOSING = 26,    /* the member's closing entries, request_saved and request_delivered (exit.md 6.1;
                          * exit_request.h's gz_xq_encode), in every record of the channel from the request's
                          * save on (S3-4, docs/SLICE-3-PLAN.md 7.2 rule 1). 24 is left free: the tests of
                          * "an even field no build knows" use it (journal_sparse.py, version_watch.py) */
    CHF_OUTPUT = 28      /* S3 with penalties, a solo tree's channel only (channel.md CN-1a): the channel's output
                          * index on its last tree transaction, u32, so that the penalty file and the locked
                          * watcher, which read the S3 alone, watch that output and not output 0 (D-solo4b-26).
                          * Even: a reader that does not know it refuses the record */
};
enum {   /* a payment record's fields (0x00060002 .. 0x0006001c, 0x00060010) */
    PRF_FLAGS = 2,
    PRF_WHOLE = 4,       /* gz_pay_persist_t as bytes: older journals */
    PRF_SPARSE = 6       /* gz_pay_persist_t, sparse */
};

/* gz_che_persist_t before CE-1 (claim safety, #354): the base tag, the layout
 * journal step 1 first wrote. CE-1 put the channel state's claim_delay (2
 * bytes) where that layout had padding, with every other leaf at the same
 * offset and the same size (layout_tags.h asserts both). So a record of that
 * layout, whole or sparse, is read byte for byte into this build's struct,
 * and its fix-up is the truth about what was signed (rev354d-a H1): such a
 * channel's host HTLC-timeouts were co-signed with nSequence 1, so the load
 * notes the layout (chp_chan_t.snap_pre_ce1) and gz_che_restore marks every
 * saved state GZ_CH_CLAIM_DELAY_LEGACY, overwriting what the padding held;
 * the claim ladder and the signer never treat those states as claim-safe.
 * States built after the restore take this build's D.
 * LAYOUT-DECODER 0x54b92bdf05501937 */
#define CHE_TAG_BEFORE_CE1 UINT64_C(0x54b92bdf05501937)
_Static_assert(CHE_TAG_BEFORE_CE1 == GZ_LAYOUT_CHE_BASE, "the layout before CE-1 is the base layout");

/* gz_che_persist_t before the later versions of a taken-back member commitment were kept (held_more, rev443g
 * M-1): CE-1's layout, 18,200 bytes, as the layout before CE-1 is. The versions are appended after its last
 * member with every other leaf at the same offset and the same size (the assertions below), so a record of
 * either older layout, whole or sparse, is read byte for byte into the head of this build's struct and the rest
 * is zero: no later version kept, which is the truth of a record that had nowhere to keep one. Such a channel's
 * host knows the first and the latest version of a number it took back before this build, as before.
 * LAYOUT-DECODER 0xa5f3e7d937c62588 */
#define CHE_TAG_BEFORE_HELD UINT64_C(0xa5f3e7d937c62588)
#define CHE_SIZE_BEFORE_HELD 18200u
_Static_assert(offsetof(gz_che_persist_t, n_held_more) == CHE_SIZE_BEFORE_HELD,
               "the versions kept begin where the older layouts end");
_Static_assert(offsetof(gz_che_persist_t, held_txid) + 32u == CHE_SIZE_BEFORE_HELD, "nothing moved before them");
_Static_assert(GZ_LAYOUT_CHE_SIZE == CHE_SIZE_BEFORE_HELD + 8u + sizeof(((gz_che_persist_t *)0)->held_more),
               "gz_che_persist_t grew by the versions kept alone");

#ifdef GZ_TEST_KINDS
#define CHE_TEST_OLD_PADDING 0xA5A5u   /* tests: the bytes a build before CE-1 left where claim_delay is */
#endif

/* 1 if this build reads a snapshot of layout `found` as its own layout `want`:
 * the two older channel layouts above, and only by a build of this layout (a
 * test build pretending to have another tag has no decoder). */
static int old_layout(uint64_t want, uint64_t found)
{
    return want == GZ_LAYOUT_CHE && (found == CHE_TAG_BEFORE_CE1 || found == CHE_TAG_BEFORE_HELD);
}

/* The length of a sparse snapshot of layout `found` for a build whose own is `want`, of n bytes: its own, or an
 * older channel layout's, shorter by the versions kept since. */
static size_t layout_size(uint64_t want, uint64_t found, size_t n)
{
    return found != want && old_layout(want, found) ? n - (sizeof(gz_che_persist_t) - CHE_SIZE_BEFORE_HELD) : n;
}

/* The length of a whole snapshot for a build whose struct is n bytes: a whole record is the base layout's, at that
 * layout's length (M6), and the channel's ended before the versions kept. A test build pretending to be an older
 * one has that length already. So a test build that writes whole snapshots (test_whole_snapshots) saves no later
 * version of a taken-back commitment: after a restart it knows the first and the latest only (rev449c N-1). The
 * program writes sparse records, which hold them. */
static size_t whole_size(int pay, size_t n)
{
    return !pay && n + 8u >= sizeof(gz_che_persist_t) ? n - (sizeof(gz_che_persist_t) - CHE_SIZE_BEFORE_HELD) : n;
}

/* The tag and size this build writes and expects for a struct of `size` bytes
 * and tag `tag`: its own, or (test builds) another build's. */
static void snap_shape(const gz_node_t *c, uint64_t *tag, size_t *size)
{
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_TAG) *tag ^= 1u;
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_SMALLER) *size -= 8u;
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_LARGER) *size += 8u;
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_BASE && *tag == GZ_LAYOUT_CHE) {
        *tag = CHE_TAG_BEFORE_CE1;
        *size = CHE_SIZE_BEFORE_HELD;   /* that build's struct ended there */
    }
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_HELD && *tag == GZ_LAYOUT_CHE) {
        *tag = CHE_TAG_BEFORE_HELD;
        *size = CHE_SIZE_BEFORE_HELD;
    }
    if (c->cfg.test_layout_skew == GZ_TEST_SKEW_CHAN_TAG && *tag == GZ_LAYOUT_CHE) *tag ^= 1u;
#else
    (void)c;
    (void)tag;
    (void)size;
#endif
}

/* The snapshot as the field this build writes, after the fields before it:
 * sparse, encoded in place and checked against the snapshot before the save
 * is handed over (D-jstep1-2, RULE-SPARSE:SELF_CHECK: a codec fault stops the
 * node before anything is saved or sent). */
static gz_status_t put_snap(gz_node_t *c, uint8_t *b, size_t cap, size_t *at, uint64_t whole_t, uint64_t sparse_t,
                            const void *snap, size_t size, uint64_t tag)
{
    uint8_t t[9], l[9];
    size_t n = size, nt, nl, body, len = 0;
    gz_bytes_t v;
    snap_shape(c, &tag, &n);
    if (n > size) return gz_c_bug(c, ENG_CHAN);   /* a test build pretending to be larger only reads */
#ifdef GZ_TEST_KINDS
    /* a test build writing a channel snapshot in the layout before CE-1 (sparse under its tag, or whole, which is
     * read as the base tag) writes what that layout held where claim_delay now is: padding, here a pattern no
     * state has, so a reader that kept it would be seen (rev354d-a M1) */
    if (size == sizeof(gz_che_persist_t) && (tag == CHE_TAG_BEFORE_CE1 || c->cfg.test_whole_snapshots)) {
        gz_che_persist_t *o = &c->test_old_snap;
        memcpy(o, snap, sizeof *o);
        o->own_state.claim_delay = o->other_state.claim_delay = CHE_TEST_OLD_PADDING;
        o->prev_state.claim_delay = o->held_state.claim_delay = CHE_TEST_OLD_PADDING;
        snap = o;
    }
    if (c->cfg.test_whole_snapshots) {
        return gz_rec_put(b, cap, at, whole_t, snap, whole_size(size != sizeof(gz_che_persist_t), n));
    }
#else
    (void)whole_t;
#endif
    nt = gz_bigsize_put(sparse_t, t);
    if (*at > cap || nt + 9u > cap - *at) return GZ_ERR_NO_SPACE;
    body = *at + nt + 9u;
    if (gz_sparse_encode(tag, snap, n, b + body, cap - body, &len) != GZ_OK) return gz_c_bug(c, ENG_CHAN);
    nl = gz_bigsize_put(len, l);
    memmove(b + *at + nt + nl, b + body, len);
    memcpy(b + *at, t, nt);
    memcpy(b + *at + nt, l, nl);
    /* checked as the field the load will find, framing and all (review A of #315, L3) */
    if (gz_rec_find((gz_bytes_t){b, *at + nt + nl + len}, sparse_t, &v) != 1 || v.data != b + *at + nt + nl ||
        v.len != len || gz_sparse_check(v, tag, snap, n) != GZ_OK)
        return gz_c_bug(c, ENG_CHAN);
    *at += nt + nl + len;
    return GZ_OK;
}

/* 1 if every even field of a record is one of known[0..nk): channel and
 * payment records follow the journal's rule, "it's OK to be odd" (spec/journal.md
 * 9.5; D-jstep1-16): an even field this build does not know was written by a
 * later version, which needs it read, so the record is not this build's to
 * load. The stream is well formed (gz_rec_valid). */
static int even_known(gz_bytes_t b, const uint8_t *known, size_t nk, uint64_t *unknown)
{
    size_t at = 0;
    while (at < b.len) {
        uint64_t t, l;
        size_t n = gz_bigsize_get(b.data + at, b.len - at, &t), i;
        if (!n) return 0;
        at += n;
        n = gz_bigsize_get(b.data + at, b.len - at, &l);
        if (!n || l > b.len - at - n) return 0;
        at += n + (size_t)l;
        if (t & 1) continue;
        for (i = 0; i < nk && known[i] != t; i++) {}
        if (i == nk) {
            *unknown = t;
            return 0;
        }
    }
    return 1;
}

/* S3's field 11 (odd, so a reader that predates it passes over it; spec/journal.md 9.2): the automatic family of
 * field 10's signed spends, its label as a u16 (gazpacho/autospend.h; spec/safety-rule.md 3b). Written beside
 * every field 10 (always AX-1, the penalties). Kept out of the field enum above, whose members are all even
 * (tools/check-field-numbers.py reads only all-even enums). */
#define CHF_AX 11u

/* Field 29, why the channel is stopped (channel.md 12.2, 12.3): u8, CHP_STOP_*, in every record from the stop's save
 * on. Odd: a reader that does not know it still finds the channel stopped. Outside the field enum, as CHF_AX. */
#define CHF_STOP 29u

/* The family of an S3's penalties (safety-rule.md 3b, AX-R1; a journal carrying an unknown label is not acted
 * on): 1 when it is the penalty family AX-1 and the register admits it, or when field 11 is absent (a record
 * written before the register, whose field 10 only ever held penalties; or no field 10 at all); 0 when its label
 * is one this build's register does not admit (unknown, 0, or a planned family: another version's, or forged),
 * which the start treats as another version's record (GZ_ERR_VERSION); -1 when malformed, or a family in code
 * other than the penalties, or a label with no field 10 beside it (GZ_ERR_CORRUPT). */
static int s3_family(gz_bytes_t bytes)
{
    gz_bytes_t v = {NULL, 0};
    uint32_t label;
    int has_pen = gz_rec_find(bytes, CHF_PEN, &v), has_ax = gz_rec_find(bytes, CHF_AX, &v);
    if (has_pen < 0 || has_ax < 0) return -1;
    if (!has_ax) return 1;
    if (!has_pen || v.len != 2) return -1;
    label = ((uint32_t)v.data[0] << 8) | v.data[1];
    if (gz_ax_admit(label) != GZ_AX_OK) return 0;
    return label == GZ_AX_PENALTY ? 1 : -1;
}

/* The label an S3 carries for field 10's spends: field 11's, or AX-1 where field 11 is absent (s3_family); 0
 * when field 11 does not read as one. */
static uint32_t s3_label(gz_bytes_t bytes)
{
    gz_bytes_t v = {NULL, 0};
    int has_ax = gz_rec_find(bytes, CHF_AX, &v);
    if (has_ax == 0) return GZ_AX_PENALTY;
    if (has_ax < 0 || v.len != 2) return GZ_AX_NONE;
    return ((uint32_t)v.data[0] << 8) | v.data[1];
}

static const uint8_t CHF_KNOWN[] = {CHF_ID, CHF_FLAGS, CHF_WHOLE, CHF_S3_N, CHF_PEN, CHF_HIGH, CHF_S4, CHF_SPARSE,
                                    CHF_SECRET, CHF_CLOSING, CHF_OUTPUT};
static const uint8_t PRF_KNOWN[] = {PRF_FLAGS, PRF_WHOLE, PRF_SPARSE};

int gz_node_chan_fields_known(const gz_record_t *rec, uint64_t *unknown)
{
    uint64_t u = 0;
    int ok = rec && gz_rec_valid(rec->bytes) && even_known(rec->bytes, CHF_KNOWN, sizeof CHF_KNOWN, &u);
    if (unknown) *unknown = u;
    return ok;
}

/* Whether a channel or payment record is this build's to read (spec/journal.md
 * 5 step 7 and 9.5), reading only:
 *   GZ_OK, with its one snapshot field in *snapv (*whole 1 for field 6 or 4)
 *     and the layout it is in, this build's or one old_layout reads, in *layout;
 *   GZ_ERR_VERSION: another version wrote it: an even field this build does
 *     not know, or a snapshot of another layout tag or length; the first such
 *     record is noted for gz_node_version_mismatch;
 *   GZ_ERR_CORRUPT: malformed, or not exactly one snapshot field.
 * The start's read-only pass (gz_chp_version_scan) and every load call it. */
static gz_status_t snap_version(gz_node_t *c, const gz_record_t *rec, int pay, gz_bytes_t *snapv, int *whole,
                                uint64_t *layout)
{
    chp_t *p = P(c);
    uint64_t whole_t = pay ? PRF_WHOLE : CHF_WHOLE, sparse_t = pay ? PRF_SPARSE : CHF_SPARSE;
    uint64_t tag = pay ? GZ_LAYOUT_PAY : GZ_LAYOUT_CHE, base = pay ? GZ_LAYOUT_PAY_BASE : GZ_LAYOUT_CHE_BASE;
    size_t n = pay ? sizeof(gz_pay_persist_t) : sizeof(gz_che_persist_t);
    gz_bytes_t w = {NULL, 0}, sp = {NULL, 0};   /* gz_rec_find sets a value only when it finds it */
    int hw, hs;
    uint64_t found = base, fsize = 0, field = 0;
    gz_status_t st;
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    snap_shape(c, &tag, &n);
    if (!even_known(rec->bytes, pay ? PRF_KNOWN : CHF_KNOWN, pay ? sizeof PRF_KNOWN : sizeof CHF_KNOWN, &field)) {
        found = 0;
        st = GZ_ERR_VERSION;   /* RULE-SPARSE:EVEN_UNKNOWN */
    } else if (!pay && s3_family(rec->bytes) < 0) {
        return GZ_ERR_CORRUPT;
    } else if (!pay && s3_family(rec->bytes) == 0) {
        found = 0;
        field = CHF_AX;
        st = GZ_ERR_VERSION;   /* RULE-AX:JOURNAL_UNREGISTERED (safety-rule.md 3b): never acted on */
    } else {
        hw = gz_rec_find(rec->bytes, whole_t, &w);
        hs = gz_rec_find(rec->bytes, sparse_t, &sp);
        if (hw < 0 || hs < 0 || hw + hs != 1) return GZ_ERR_CORRUPT;
        if (hw) {
            /* a whole record carries no tag: it is the base layout's, at its length (M6) */
            fsize = w.len;
            n = whole_size(pay, n);
            st = ((base == tag || old_layout(tag, base)) && w.len == n) ? GZ_OK : GZ_ERR_VERSION;   /* RULE-SPARSE:WHOLE_VERSION */
        } else {
            st = gz_sparse_header(sp, &found, &fsize);
            if (st == GZ_OK) n = layout_size(tag, found, n);
            if (st == GZ_OK && ((found != tag && !old_layout(tag, found)) || fsize != n)) st = GZ_ERR_VERSION;
        }
        if (st == GZ_OK) {
            *snapv = hw ? w : sp;
            *whole = hw;
            *layout = found;
        }
    }
    if (st == GZ_ERR_VERSION && !p->ver_have) {
        p->ver_have = 1;
        p->ver_type = rec->type;
        p->ver_field = field;
        p->ver_found = found;
        p->ver_found_size = fsize;
        p->ver_want = tag;
        p->ver_want_size = n;
    }
    return st;
}

/* The snapshot of a record, whole or sparse (exactly one), into out[0..size);
 * out untouched unless GZ_OK. *whole: 1 for a whole record. */
static gz_status_t get_snap(gz_node_t *c, const gz_record_t *rec, int pay, void *out, size_t size, int *whole,
                            int *pre_ce1)
{
    uint64_t tag = pay ? GZ_LAYOUT_PAY : GZ_LAYOUT_CHE;
    size_t n = size;
    uint64_t layout = 0;
    gz_bytes_t v;
    gz_status_t st = snap_version(c, rec, pay, &v, whole, &layout);
    *pre_ce1 = 0;
    if (st != GZ_OK) return st;
    snap_shape(c, &tag, &n);
    if (layout != tag && !old_layout(tag, layout)) return GZ_ERR_BUG;   /* snap_version accepted no other */
    if (n > size) return GZ_ERR_BUG;   /* a test build pretending to be larger: never written (put_snap) */
    n = *whole ? whole_size(pay, n) : layout_size(tag, layout, n);   /* an older layout's head */
    if (*whole) {
        if (v.len != n) return GZ_ERR_BUG;   /* snap_version accepted no other length */
        memcpy(out, v.data, n);
    } else if ((st = gz_sparse_decode(v, layout, out, n, NULL, NULL)) != GZ_OK) {
        return st;
    }
    if (n < size) memset((uint8_t *)out + n, 0, size - n);   /* and no later version kept */
    *pre_ce1 = !pay && layout == CHE_TAG_BEFORE_CE1 && old_layout(tag, layout);   /* the fix-up: gz_che_restore */
    return GZ_OK;
}

/* The family of a release_ladder (safety-rule.md 3b, AX-R1, AX-R3, AX-R4): the member's claim ladder, AX-2. The
 * record carries no label field: its type is the family, so the label is this constant and the register is
 * asked wherever the record is written or read. 1 while the register admits AX-2. */
static int j1_admitted(void)
{
    GZ_AX_LABEL(CLAIM);   /* spec/safety-rule.md 3b: AX family CLAIM, journaled (save_batch) and replayed (load_j1) here */
    return gz_ax_admit(GZ_AX_CLAIM) == GZ_AX_OK;
}

/* Field 18 of a release_ladder, the host's rung signatures, is another family: the covered claim, AX-6, planned
 * and not signed (safety-rule.md 3b; second-opinion audit L-409-1). While the register does not admit it no
 * ladder with field 18 is written, and one read is another version's record. It carries no GZ_AX_LABEL: a
 * label names a family signed today, and this one is refused. 1 when `l` may be journaled or replayed. */
static int j1_cover_admitted(const gz_che_ladder_t *l)
{
    return l->n_host == 0 || gz_ax_admit(GZ_AX_COVER) == GZ_AX_OK;   /* RULE-AX:J1_COVER_PLANNED */
}

static gz_status_t scan_older(gz_node_t *c, const gz_record_t *rec);

/* The start's read-only pass (spec/journal.md 5 step 7): GZ_ERR_VERSION for
 * a channel or payment record another version wrote, else GZ_OK (anything
 * else is the load's to judge). Nothing is loaded or changed but the note
 * gz_node_version_mismatch reads (and the pass's own view of each channel,
 * which gz_chp_version_scan_end clears). */
gz_status_t gz_chp_version_scan(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t v;
    uint64_t layout;
    int whole, pay = pay_snap_type(rec->type);
    if (rec->type == CHP_REC_J1) {   /* J-1: another version's kind or even field (journal.md 9.2a) */
        chp_t *p = P(c);
        uint8_t id[32];
        uint64_t field = 0;
        int admitted;
        GZ_AX_LABEL(CLAIM);
        admitted = j1_admitted();   /* first: RULE-AX:J1_UNREGISTERED (safety-rule.md 3b, AX-R4) */
        gz_status_t st = admitted ? gz_chp_j1_get(rec->bytes, id, J1_LOAD(p)) : GZ_ERR_VERSION;
        int cover = st != GZ_OK || j1_cover_admitted(J1_LOAD(p));   /* 0: field 18 of a family not admitted */
        if (st != GZ_ERR_VERSION && cover) {
            p->vs_lad = 1;   /* the channel record after a ladder is this build's: the load judges it whole */
            return GZ_OK;
        }
        if (!p->ver_have) {
            p->ver_have = 1;
            p->ver_type = rec->type;
            /* field 0: the record itself is a family this build's register does not admit */
            if (!admitted) p->ver_field = 0;
            else if (!cover) p->ver_field = J1F_HOST;
            else p->ver_field = even_known(rec->bytes, J1F_KNOWN, sizeof J1F_KNOWN, &field) ? J1F_KIND : field;
            p->ver_found = p->ver_found_size = p->ver_want = p->ver_want_size = 0;
        }
        return GZ_ERR_VERSION;
    }
    if (rec->type == CHP_REC_OPEN || rec->type == CHP_REC_TERMS || rec->type == CHP_REC_LIVE) {   /* B9c: before anything is written */
        chp_t *p = P(c);
        uint64_t field = 0;
        if (!gz_rec_valid(rec->bytes) || open_known(rec, &field)) return GZ_OK;             /* RULE-NODE:OPEN_IN_PASS */
        if (!p->ver_have) {
            p->ver_have = 1;
            p->ver_type = rec->type;
            p->ver_field = field;
            p->ver_found = p->ver_found_size = p->ver_want = p->ver_want_size = 0;
        }
        return GZ_ERR_VERSION;
    }
    if (!pay && !chan_snap_type(rec->type)) return GZ_OK;
    {
        gz_status_t st = snap_version(c, rec, pay, &v, &whole, &layout);
        if (st == GZ_OK && !pay) return scan_older(c, rec);   /* RULE-J1:OLDER_IN_PASS */
        return st == GZ_ERR_VERSION ? GZ_ERR_VERSION : GZ_OK;
    }
}

void gz_chp_version_scan_begin(gz_node_t *c)
{
    chp_t *p = P(c);
    memset(p->vs, 0, sizeof p->vs);
    p->vs_lad = 0;
    p->vs_off = 0;
    /* the pass borrows the channel slots' snapshots, which only a node that has loaded nothing can lend */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used) p->vs_off = 1;
}

void gz_chp_version_scan_end(gz_node_t *c)
{
    chp_t *p = P(c);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->vs[i].used && !p->vs_off) memset(&p->ch[i].snap, 0, sizeof p->ch[i].snap);   /* as the pass found it */
    memset(p->vs, 0, sizeof p->vs);
    p->vs_lad = 0;
}

int gz_node_version_older(const gz_node_t *c)
{
    return c && c->chp_on && ((const chp_t *)P((gz_node_t *)c))->ver_have &&
           ((const chp_t *)P((gz_node_t *)c))->ver_older;
}

int gz_node_version_mismatch(const gz_node_t *c, uint32_t *type, uint64_t *field, uint64_t *found_tag,
                             uint64_t *found_size, uint64_t *want_tag, uint64_t *want_size)
{
    const chp_t *p;
    if (!c || !c->chp_on) return 0;
    p = (const chp_t *)P((gz_node_t *)c);
    if (!p->ver_have) return 0;
    if (type) *type = p->ver_type;
    if (field) *field = p->ver_field;
    if (found_tag) *found_tag = p->ver_found;
    if (found_size) *found_size = p->ver_found_size;
    if (want_tag) *want_tag = p->ver_want;
    if (want_size) *want_size = p->ver_want_size;
    return 1;
}

static uint32_t rec_type(uint32_t flags)
{
    /* B9-5: the member's S5 batch also holds S1 (the host's commitment 0 signed): it is the commit0 record */
    if (flags & GZ_CHE_REC_COMMIT0) return CHP_REC_COMMIT0;
    if (flags & GZ_CHE_REC_S3) return CHP_REC_S3;
    if (flags & GZ_CHE_REC_S2) return CHP_REC_S2;
    if (flags & GZ_CHE_REC_S1) return CHP_REC_S1;
    if (flags & GZ_CHE_REC_S4) return CHP_REC_S4;
    if (flags & GZ_CHE_REC_LOCAL) return CHP_REC_LOCAL;
    return CHP_REC_STATUS;
}

/* ---- J-1, the release journaled (CLAIM-SAFETY 6.1 step 3, 9.7; journal.md 9.2a) -----
 * The member's claim ladder, signed at a release (the engine's
 * release_ladder), goes into the batch that releases the payment as the
 * record release_ladder, immediately before the channel record whose flags
 * carry GZ_CHE_REC_J1. The batch is stored whole or not at all, and nothing
 * it covers is sent before it is confirmed, so no start ever finds the
 * payment released without its ladder. At the load the record is read,
 * checked against that channel record's snapshot, and kept (its summary) for
 * the holders that take it from the journal. */

gz_status_t gz_chp_j1_put(const uint8_t channel_id[32], const gz_che_ladder_t *l, uint8_t *b, size_t cap,
                          size_t *len)
{
    uint8_t u64[8], kind = J1_KIND_LADDER, htlc, t[9], n[9];
    size_t at = 0, rl = 1, nt, nn;
    gz_status_t st = GZ_OK;
    if (len) *len = 0;
    if (!channel_id || !l || !b || !len) return GZ_ERR_ARGUMENT;
    if (l->count == 0 || l->count > GZ_CH_CLAIM_MAX_RUNGS || l->htlc >= GZ_CH_MAX_HTLC) return GZ_ERR_ARGUMENT;
    for (uint32_t i = 0; i < l->count; i++) {
        if (l->rung[i].len == 0 || l->rung[i].len > GZ_CHE_RUNG_RAW) return GZ_ERR_ARGUMENT;
        rl += 2u + l->rung[i].len;
    }
    htlc = (uint8_t)l->htlc;
#define PUT(f, v, sz) if (st == GZ_OK) st = gz_rec_put(b, cap, &at, (f), (v), (sz))
    PUT(J1F_ID, channel_id, 32);
    PUT(J1F_KIND, &kind, 1);
    gz_put_u64(u64, l->id);
    PUT(J1F_PAY, u64, 8);
    PUT(J1F_HASH, l->hash, 32);
    gz_put_u64(u64, l->n);
    PUT(J1F_N, u64, 8);
    PUT(J1F_TXID, l->txid, 32);
    PUT(J1F_HTLC, &htlc, 1);
#undef PUT
    if (st != GZ_OK) return st;
    nt = gz_bigsize_put(J1F_RUNGS, t);
    nn = gz_bigsize_put(rl, n);
    if (at > cap || nt + nn + rl > cap - at) return GZ_ERR_NO_SPACE;
    memcpy(b + at, t, nt);
    memcpy(b + at + nt, n, nn);
    at += nt + nn;
    b[at++] = (uint8_t)l->count;
    for (uint32_t i = 0; i < l->count; i++) {
        gz_put_u16(b + at, l->rung[i].len);
        memcpy(b + at + 2, l->rung[i].raw, l->rung[i].len);
        at += 2u + l->rung[i].len;
    }
    if (l->n_host) {   /* CE-2: the host's rung signatures, one per rung (RULE-CE2:J1_HOST_EACH) */
        size_t hl = 33u + 64u * (size_t)l->n_host;
        if (l->n_host != l->count || l->n_host > GZ_CH_RUNG_SIGS_MAX) return GZ_ERR_ARGUMENT;
        nt = gz_bigsize_put(J1F_HOST, t);
        nn = gz_bigsize_put(hl, n);
        if (nt + nn + hl > cap - at) return GZ_ERR_NO_SPACE;
        memcpy(b + at, t, nt);
        memcpy(b + at + nt, n, nn);
        at += nt + nn;
        memcpy(b + at, l->host_key, 32);
        b[at + 32] = (uint8_t)l->n_host;
        memcpy(b + at + 33, l->host_sig, 64u * (size_t)l->n_host);
        at += hl;
    }
    *len = at;
    return GZ_OK;
}

gz_status_t gz_chp_j1_get(gz_bytes_t b, uint8_t channel_id[32], gz_che_ladder_t *l)
{
    gz_bytes_t v;
    uint64_t unknown = 0;
    size_t at;
    if (!channel_id || !l) return GZ_ERR_ARGUMENT;
    memset(l, 0, sizeof *l);
    if (!gz_rec_valid(b)) return GZ_ERR_CORRUPT;
    if (!even_known(b, J1F_KNOWN, sizeof J1F_KNOWN, &unknown)) return GZ_ERR_VERSION;   /* RULE-J1:EVEN_UNKNOWN */
    if (!fix(b, J1F_KIND, 1, &v)) return GZ_ERR_CORRUPT;
    if (v.data[0] != J1_KIND_LADDER) return GZ_ERR_VERSION;   /* RULE-J1:KIND_UNKNOWN: kinds 2, 3 not yet any build's */
    if (!fix(b, J1F_ID, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(channel_id, v.data, 32);
    if (!fix(b, J1F_PAY, 8, &v)) return GZ_ERR_CORRUPT;
    l->id = get64(v.data);
    if (!fix(b, J1F_HASH, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(l->hash, v.data, 32);
    if (!fix(b, J1F_N, 8, &v)) return GZ_ERR_CORRUPT;
    l->n = get64(v.data);
    if (!fix(b, J1F_TXID, 32, &v)) return GZ_ERR_CORRUPT;
    memcpy(l->txid, v.data, 32);
    if (!fix(b, J1F_HTLC, 1, &v) || v.data[0] >= GZ_CH_MAX_HTLC) return GZ_ERR_CORRUPT;
    l->htlc = v.data[0];
    if (gz_rec_find(b, J1F_RUNGS, &v) != 1 || v.len < 1) return GZ_ERR_CORRUPT;
    l->count = v.data[0];
    if (l->count == 0 || l->count > GZ_CH_CLAIM_MAX_RUNGS) return GZ_ERR_CORRUPT;
    at = 1;
    for (uint32_t i = 0; i < l->count; i++) {
        uint16_t rl;
        if (v.len - at < 2u) return GZ_ERR_CORRUPT;
        rl = (uint16_t)(((unsigned)v.data[at] << 8) | v.data[at + 1]);
        if (rl == 0 || rl > GZ_CHE_RUNG_RAW || v.len - at - 2u < rl) return GZ_ERR_CORRUPT;
        l->rung[i].len = rl;
        memcpy(l->rung[i].raw, v.data + at + 2, rl);
        at += 2u + rl;
    }
    if (at != v.len) return GZ_ERR_CORRUPT;   /* RULE-J1:RUNGS_EXACT */
    {   /* CE-2: a covered payment's host rung signatures, one per rung */
        int h = gz_rec_find(b, J1F_HOST, &v);
        if (h < 0) return GZ_ERR_CORRUPT;
        if (h == 1) {
            if (v.len < 33u || v.data[32] == 0 || v.data[32] > GZ_CH_RUNG_SIGS_MAX || v.data[32] != l->count ||
                v.len != 33u + 64u * (size_t)v.data[32])
                return GZ_ERR_CORRUPT;   /* RULE-CE2:J1_HOST_EXACT */
            l->n_host = v.data[32];
            memcpy(l->host_key, v.data, 32);
            memcpy(l->host_sig, v.data + 33, 64u * (size_t)l->n_host);
        }
    }
    return GZ_OK;
}

/* The host's payment `id` in snapshot `s`, or NULL. */
static const gz_che_upd_t *j1_add(const gz_che_persist_t *s, uint64_t id)
{
    for (uint32_t i = 0; i < s->n_upd && i < GZ_CHE_MAX_UPD; i++)
        if (s->upd[i].kind == GZ_CHE_ADD && s->upd[i].from == (uint8_t)GZ_CH_SIDE_HOST && s->upd[i].id == id)
            return &s->upd[i];
    return NULL;
}

/* journal.md 9.2a rule 4: ladder `l` against the snapshot `s` of the batch that releases its payment, for the
 * writer (before the batch is handed over) and the load alike. 1 when it holds. */
static int j1_check(gz_node_t *c, const chp_chan_t *k, const gz_che_ladder_t *l, const gz_che_persist_t *s)
{
    chp_t *p = P(c);
    const gz_ch_state_t *st = &s->other_state;
    const gz_che_upd_t *add = j1_add(s, l->id), *ful = NULL;
    gz_ch_commit_t *cm = &p->live[0];   /* scratch */
    uint8_t h[32];
    uint32_t i, n = 0;
    if (k->role != GZ_CH_SIDE_MEMBER || s->role != GZ_CH_SIDE_MEMBER) return 0;
    if (s->other_n == GZ_CHE_NONE || s->other_n != l->n || memcmp(s->other_txid, l->txid, 32) != 0) return 0;
    for (i = 0; i < s->n_upd && i < GZ_CHE_MAX_UPD; i++)
        if (s->upd[i].kind == GZ_CHE_FULFILL && s->upd[i].from == (uint8_t)GZ_CH_SIDE_MEMBER && s->upd[i].id == l->id)
            ful = &s->upd[i];
    if (!add || !ful || !add->released || memcmp(add->hash, l->hash, 32) != 0) return 0;
    gz_ch_sha256(ful->preimage, 32, h);
    if (memcmp(h, l->hash, 32) != 0) return 0;
    if (l->htlc >= st->n_htlcs || l->htlc >= GZ_CH_MAX_HTLC || !st->htlcs[l->htlc].offered_by_host ||
        st->htlcs[l->htlc].amount != add->amount || memcmp(st->htlcs[l->htlc].payment_hash, l->hash, 32) != 0)
        return 0;
    if (gz_ch_build_commitment(c->cfg.secp, st, GZ_CH_SIDE_HOST, cm) != GZ_CH_OK || memcmp(cm->txid, l->txid, 32) != 0)
        return 0;
    /* CE-4's ladder, built from public data rung by rung (one rung's room, chp_t.j1_rung): the count, and
     * every rung byte for byte but its signature, which must verify; the top is left in j1_rung */
    for (i = 0; i < l->count; i++) {
        if (gz_ch_claim_rung(c->cfg.secp, st, cm, l->htlc, k->payout, sizeof k->payout, i, &p->j1_rung, &n) !=
                GZ_CH_OK ||
            n != l->count)
            return 0;
        if (!gz_ch_claim_raw_ok(c->cfg.secp, &p->j1_rung, ful->preimage, l->rung[i].raw, l->rung[i].len))
            return 0;   /* RULE-J1:RUNG_SIGNED */
    }
    if (l->n_host) {   /* CE-2: the host's signature on every rung verifies by the cover key (RULE-CE2:J1_HOST_SIGNED) */
        gz_ch_rung_sigs_t m;
        gz_ch_claim_rung_t top = p->j1_rung;   /* the top rung, kept for j1_keep */
        int ok;
        if (l->n_host != l->count) return 0;
        memset(&m, 0, sizeof m);
        m.id = l->id;
        m.n = l->n;
        memcpy(m.txid, l->txid, 32);
        m.count = l->n_host;
        memcpy(m.sig, l->host_sig, 64u * (size_t)l->n_host);
        ok = gz_ch_rung_sigs_ok(c->cfg.secp, st, cm, l->htlc, k->payout, sizeof k->payout, l->host_key, &m,
                                &p->j1_rung);
        p->j1_rung = top;
        if (!ok) return 0;
    }
    return l->count > 0;
}

/* M-1 of J-1's read (journal.md 9.2a rule 5): 1 when the member's release of the host's payment `a` in snapshot
 * `s` is one the engine covers with a ladder (chan_engine.c release_ladder): a claim-safe state (CE-1's D) whose
 * host commitment n carries the payment untrimmed, or does not carry it at all (the engine then releases nothing:
 * fail closed). 0: no ladder can apply (a state before CE-1, the payment trimmed on n). */
static int j1_needed(gz_node_t *c, const gz_che_persist_t *s, const gz_che_upd_t *a)
{
    const gz_ch_state_t *st = &s->other_state;
    gz_ch_commit_t *cm = &P(c)->live[0];   /* scratch */
    uint32_t k;
    if (gz_ch_claim_delay(st->claim_delay) == 0) return 0;   /* RULE-J1:M1_LEGACY */
    if (s->other_n == GZ_CHE_NONE) return 1;
    for (k = 0; k < st->n_htlcs && k < GZ_CH_MAX_HTLC; k++) {
        const gz_ch_htlc_t *h = &st->htlcs[k];
        if (h->offered_by_host && h->amount == a->amount && h->cltv_expiry == a->cltv &&
            memcmp(h->payment_hash, a->hash, 32) == 0)
            break;
    }
    if (k >= st->n_htlcs || k >= GZ_CH_MAX_HTLC) return 1;
    if (gz_ch_build_commitment(c->cfg.secp, st, GZ_CH_SIDE_HOST, cm) != GZ_CH_OK ||
        memcmp(cm->txid, s->other_txid, 32) != 0)
        return 1;
    return !cm->trimmed[k];   /* RULE-J1:M1_TRIMMED */
}

/* M-1: every host payment the record `s` shows released and the channel's snapshot before it did not (`was`,
 * `n_was`: the ids released there) is either the batch's ladder's payment (`lad`, when `has_lad`), or needs no
 * ladder, or the record is a CN-18 keep (GZ_CHE_REC_KEPT: never sent). 1 when that holds; 0: corrupt. */
static int j1_all_laddered(gz_node_t *c, const gz_che_persist_t *s, const uint64_t *was, uint32_t n_was,
                           uint32_t flags, int has_lad, uint64_t lad)
{
    if (s->role != GZ_CH_SIDE_MEMBER || (flags & GZ_CHE_REC_KEPT)) return 1;
    for (uint32_t i = 0; i < s->n_upd && i < GZ_CHE_MAX_UPD; i++) {
        const gz_che_upd_t *a = &s->upd[i];
        uint32_t j;
        if (a->kind != GZ_CHE_ADD || a->from != (uint8_t)GZ_CH_SIDE_HOST || !a->released) continue;
        for (j = 0; j < n_was && was[j] != a->id; j++) {}
        if (j < n_was || (has_lad && a->id == lad)) continue;   /* released before; or this batch's ladder */
        if (j1_needed(c, s, a)) return 0;   /* RULE-J1:M1_NO_LADDER */
    }
    return 1;
}

/* journal.md 9.2a rule 5, the honest name of its refusal (second-opinion audit M-409-1, D-fixj1-4): a channel
 * record that releases a payment a ladder must cover, with no ladder before it and without bit 0x40, is what a
 * build from before J-1 wrote (and a CN-18 keep of a build before bit 0x80). The records are sealed, so only
 * another build writes that shape: it is another version's record (version_mismatch), never corruption, whose
 * remedy, a restore, would cost the channels. Noted for gz_node_version_mismatch and gz_node_version_older. */
static gz_status_t j1_older(chp_t *p, const gz_record_t *rec)
{
    if (!p->ver_have) {
        p->ver_have = 1;
        p->ver_older = 1;
        p->ver_type = rec->type;
        p->ver_field = CHF_FLAGS;   /* the flags that lack bit 0x40 */
        p->ver_found = p->ver_found_size = p->ver_want = p->ver_want_size = 0;
    }
    return GZ_ERR_VERSION;   /* RULE-J1:OLDER_IS_VERSION */
}

/* Rule 5 in the start's read-only pass, so that such a journal is refused before the start writes anything the
 * journal feeds. The pass follows each channel as the load does: the snapshot before this record (borrowed from
 * the channel slots, which hold nothing before a load; gz_chp_version_scan_end clears them) tells which payments
 * this record releases. It answers only for a record without bit 0x40 and with no ladder before it; every
 * other record, and anything it cannot read, is the load's to judge (GZ_OK). */
static gz_status_t scan_older(gz_node_t *c, const gz_record_t *rec)
{
    chp_t *p = P(c);
    gz_bytes_t v;
    uint64_t was[GZ_CHE_MAX_UPD];
    uint32_t n_was = 0, flags;
    int i, whole, pre_ce1, lad = p->vs_lad;
    gz_che_persist_t *s;
    p->vs_lad = 0;
    if (p->vs_off || !fix(rec->bytes, CHF_ID, 32, &v)) return GZ_OK;
    for (i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->vs[i].used && memcmp(p->vs[i].id, v.data, 32) == 0) break;
    if (i == GZ_NODE_MAX_CHANNELS) {
        for (i = 0; i < GZ_NODE_MAX_CHANNELS && p->vs[i].used; i++) {}
        if (i == GZ_NODE_MAX_CHANNELS) return GZ_OK;   /* more channels than a node holds: the load refuses it */
        p->vs[i].used = 1;
        p->vs[i].have = 0;
        memcpy(p->vs[i].id, v.data, 32);
    }
    s = &p->ch[i].snap;
    if (!fix(rec->bytes, CHF_FLAGS, 4, &v)) return GZ_OK;
    flags = gz_get_u32(v.data);
    for (uint32_t j = 0; p->vs[i].have && j < s->n_upd && j < GZ_CHE_MAX_UPD; j++)
        if (s->upd[j].kind == GZ_CHE_ADD && s->upd[j].from == (uint8_t)GZ_CH_SIDE_HOST && s->upd[j].released)
            was[n_was++] = s->upd[j].id;
    if (get_snap(c, rec, 0, s, sizeof *s, &whole, &pre_ce1) != GZ_OK) return GZ_OK;
    p->vs[i].have = 1;
    if (lad || (flags & GZ_CHE_REC_J1) || pre_ce1) return GZ_OK;   /* RULE-J1:OLDER_NOT_FLAGGED */
    if (j1_all_laddered(c, s, was, n_was, flags, 0, 0)) return GZ_OK;
    return j1_older(p, rec);
}

/* A checked ladder kept with its channel (the newest GZ_CHE_MAX_EACH_WAY), with the top rung's txid j1_check
 * built last (chp_t.j1_rung). */
static void j1_keep(chp_chan_t *k, const gz_che_ladder_t *l, const uint8_t top[32])
{
    uint32_t i;
    if (k->n_lad == GZ_CHE_MAX_EACH_WAY) {
        memmove(&k->lad[0], &k->lad[1], (GZ_CHE_MAX_EACH_WAY - 1u) * sizeof k->lad[0]);
        k->n_lad--;
    }
    i = k->n_lad++;
    k->lad[i].id = l->id;
    k->lad[i].n = l->n;
    k->lad[i].count = l->count;
    memcpy(k->lad[i].top, top, 32);
}

/* 1 if the record batch is written as a build before J-1 wrote it (test builds that pretend to be one): no
 * release_ladder, as such a build never wrote one. */
static int j1_old_writer(const gz_node_t *c)
{
#ifdef GZ_TEST_KINDS
    return c->cfg.test_whole_snapshots || c->cfg.test_layout_skew == GZ_TEST_SKEW_BASE;
#else
    (void)c;
    return 0;
#endif
}

/* One engine batch: the state after the call and the entries a record adds. */
static gz_status_t save_batch(gz_node_t *c, chp_chan_t *k, uint32_t flags, const gz_che_persist_t *snap,
                              const gz_che_out_t *o, gz_action_list_t *out)
{
    uint8_t *b = P(c)->rec, u32[4], u64[8];
    size_t at = 0;
    gz_status_t st = GZ_OK;
    /* only with an accept_channel the engine took (said_settle takes the value back otherwise; rev450a N1) */
    if (k->said_unsaved && !k->e.p.failed && (k->e.p.open_flags & 2) && (st = save_said(c, k, out)) != GZ_OK) return st;
    /* J-1: the ladder first, checked as its reader will check it; a ladder that fails is a bug, and the node
     * stops before anything of this batch is handed over (journal.md 9.2a) */
    if ((flags & GZ_CHE_REC_J1) && (!o || !o->j1 || !(flags & GZ_CHE_REC_S4))) return gz_c_bug(c, ENG_CHAN);
    if ((flags & GZ_CHE_REC_J1) && j1_old_writer(c)) flags &= ~GZ_CHE_REC_J1;
    if (flags & GZ_CHE_REC_J1) {
        size_t jl = 0;
        GZ_AX_LABEL(CLAIM);
        /* safety-rule.md 3b: journaled only while the register admits the family; first, so nothing of the
         * ladder is checked, kept or handed over (as the S3's penalties below) */
        if (!j1_admitted()) return gz_c_bug(c, ENG_CHAN);   /* RULE-AX:J1_SAVE_ADMITTED */
        if (!j1_cover_admitted(o->j1)) return gz_c_bug(c, ENG_CHAN);   /* RULE-AX:J1_COVER_SAVE */
        if (!j1_check(c, k, o->j1, snap)) return gz_c_bug(c, ENG_CHAN);   /* RULE-J1:WRITER_CHECKS */
        j1_keep(&P(c)->ch[k - P(c)->ch], o->j1, P(c)->j1_rung.txid);
        /* the record in the record scratch: the list copies it (gz_action_list_add) before the channel
         * record below is written there */
        if (gz_chp_j1_put(k->channel_id, o->j1, b, CHP_REC_MAX, &jl) != GZ_OK) return gz_c_bug(c, ENG_CHAN);
        if ((st = save_rec(out, CHP_REC_J1, b, jl)) != GZ_OK) return st;   /* RULE-J1:BEFORE_S4 */
    }
#define PUT(t, v, n) if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, (t), (v), (n))
    PUT(CHF_ID, k->channel_id, 32);
    gz_put_u32(u32, flags);
    PUT(CHF_FLAGS, u32, 4);
    /* fields ascend (envelope.c): the whole snapshot of a test build in its place, 6; the sparse one after 14 */
#ifdef GZ_TEST_KINDS
    if (st == GZ_OK && c->cfg.test_whole_snapshots)
        st = put_snap(c, b, CHP_REC_MAX, &at, CHF_WHOLE, CHF_SPARSE, snap, sizeof *snap, GZ_LAYOUT_CHE);
#endif
    if (o && (flags & GZ_CHE_REC_S3)) {
        gz_put_u64(u64, o->s3_n);
        PUT(CHF_S3_N, u64, 8);
        if (o->n_pen) {
            uint8_t ax[2] = {(uint8_t)(GZ_AX_PENALTY >> 8), (uint8_t)(GZ_AX_PENALTY & 0xff)};
            GZ_AX_LABEL(PENALTY);
            /* safety-rule.md 3b: journaled only while the register admits the family, with its label */
            if (st == GZ_OK && gz_ax_admit(GZ_AX_PENALTY) != GZ_AX_OK) st = gz_c_bug(c, ENG_CHAN);
            PUT(CHF_PEN, (const uint8_t *)o->pen, o->n_pen * sizeof o->pen[0]);
            PUT(CHF_AX, ax, 2);
        }
        gz_put_u64(u64, o->revoked_high);
        PUT(CHF_HIGH, u64, 8);
    }
    if (o && (flags & GZ_CHE_REC_S4)) {
        gz_put_u64(u64, o->s4_id);
        PUT(CHF_S4, u64, 8);
    }
#undef PUT
#ifdef GZ_TEST_KINDS
    if (st == GZ_OK && !c->cfg.test_whole_snapshots)
#else
    if (st == GZ_OK)
#endif
        st = put_snap(c, b, CHP_REC_MAX, &at, CHF_WHOLE, CHF_SPARSE, snap, sizeof *snap, GZ_LAYOUT_CHE);
    /* W2-0 (JOURNAL-COMPACTION.md 4.2): the secret the counterparty's revocation of n carried, last; the
     * snapshot's own, or the node stops before saving (the load's check, review A of #315, L1). A test build
     * writing whole snapshots writes the record as before W2-0, without it (review B of #315, M4). */
    if (st == GZ_OK && o && (flags & GZ_CHE_REC_S3) &&
        (o->s3_n != snap->other_revoked || memcmp(o->s3_secret, snap->their_last_secret, 32) != 0))
        st = gz_c_bug(c, ENG_CHAN);
#ifdef GZ_TEST_KINDS
    if (st == GZ_OK && o && (flags & GZ_CHE_REC_S3) && !c->cfg.test_whole_snapshots)
#else
    if (st == GZ_OK && o && (flags & GZ_CHE_REC_S3))
#endif
        st = gz_rec_put(b, CHP_REC_MAX, &at, CHF_SECRET, o->s3_secret, 32);
    /* S3-4 (7.2 rule 1): the closing entries, in every record from the request's save on; only with the channel
     * stopped in the same record, so a start never finds a request beside a channel that still signs */
    if (st == GZ_OK && k->lv.q.saved) {
        uint8_t q[GZ_XQ_RECORD_MAX];
        size_t n = gz_xq_encode(&k->lv.q, q, sizeof q);
        if (n == 0 || !snap->stopped || k->role != GZ_CH_SIDE_MEMBER) st = gz_c_bug(c, ENG_CHAN);   /* RULE-NODE:LV_SAVED_IS_STOPPED */
        if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, CHF_CLOSING, q, n);
    }
    /* CN-1a: beside a solo channel's penalties, the output they answer for */
    if (st == GZ_OK && o && (flags & GZ_CHE_REC_S3) && o->n_pen && k->ct.factory &&
        k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO) {
        gz_put_u32(u32, k->chan_vout);
        st = gz_rec_put(b, CHP_REC_MAX, &at, CHF_OUTPUT, u32, 4);                           /* RULE-NODE:CT_S3_OUTPUT */
    }
    if (st == GZ_OK && k->stop_why && snap->stopped) st = gz_rec_put(b, CHP_REC_MAX, &at, CHF_STOP, &k->stop_why, 1);   /* RULE-NODE:STOP_WHY_SAVED */
    return st == GZ_OK ? save_rec(out, rec_type(flags), b, at) : st;
}

/* J-1 (journal.md 9.2a): a release_ladder, read and held until the channel record of its batch (load_batch,
 * gz_chp_batch_end). */
static gz_status_t load_j1(gz_node_t *c, const gz_record_t *rec)
{
    chp_t *p = P(c);
    uint8_t id[32];
    const chp_chan_t *k;
    gz_status_t st;
    GZ_AX_LABEL(CLAIM);
    /* safety-rule.md 3b, AX-R4, the journal's replay: first. A ladder of a family this build's register does not
     * admit is another version's record (version_mismatch): nothing of it is read, kept or acted on */
    if (!j1_admitted()) return GZ_ERR_VERSION;   /* RULE-AX:J1_UNREGISTERED */
    if (p->j1_pend) return GZ_ERR_CORRUPT;   /* RULE-J1:ONE_PENDING */
    st = gz_chp_j1_get(rec->bytes, id, J1_LOAD(p));
    if (st != GZ_OK) return st;
    if (!j1_cover_admitted(J1_LOAD(p))) return GZ_ERR_VERSION;   /* RULE-AX:J1_COVER_UNREGISTERED */
    k = find_id(p, id);
    if (!k || k->role != GZ_CH_SIDE_MEMBER) return GZ_ERR_CORRUPT;
    p->j1_pend = 1;
    p->j1_pend_ch = k;
    return GZ_OK;
}

gz_status_t gz_chp_batch_end(gz_node_t *c)
{
    if (!c || !c->chp_on) return GZ_OK;
    /* channel_open and channel_terms are one batch (journal.md 9.2). A factory's channel saved with no kickoff is a
     * solo tree's, whose output only its terms name: without them it would be watched on a transaction that does
     * not exist */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &P(c)->ch[i];
        if (k->used && k->have_fund_op && k->kickoff_len == 0 && !k->ct.factory) return GZ_ERR_CORRUPT;   /* RULE-NODE:CT_LOAD_NO_TERMS */
    }
    return P(c)->j1_pend ? GZ_ERR_CORRUPT : GZ_OK;   /* RULE-J1:SAME_BATCH */
}

static gz_status_t load_batch(gz_node_t *c, const gz_record_t *rec)
{
    chp_t *p = P(c);
    chp_chan_t *k;
    gz_bytes_t v, sec;
    uint32_t flags;
    gz_status_t st;
    int whole, has_secret, pre_ce1, j1 = 0;
    uint64_t was[GZ_CHE_MAX_UPD];
    uint32_t n_was = 0;
    if (!fix(rec->bytes, CHF_ID, 32, &v) || !(k = find_id(P(c), v.data))) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, CHF_FLAGS, 4, &v)) return GZ_ERR_CORRUPT;
    flags = gz_get_u32(v.data);
    if (rec_type(flags) != rec->type) return GZ_ERR_CORRUPT;
    /* J-1, rule 3: a release_ladder is followed by its channel's record of S4 with GZ_CHE_REC_J1, and that
     * record is preceded by one; rule 4: its payment not released in the channel's snapshot before */
    if (p->j1_pend) {
        const gz_che_upd_t *was = k->have_snap ? j1_add(&k->snap, J1_LOAD(p)->id) : NULL;
        if (p->j1_pend_ch != k || !(flags & GZ_CHE_REC_S4) || !(flags & GZ_CHE_REC_J1)) return GZ_ERR_CORRUPT;
        if (was && was->released) return GZ_ERR_CORRUPT;   /* RULE-J1:NOT_BEFORE */
        j1 = 1;
    } else if (flags & GZ_CHE_REC_J1) {
        return GZ_ERR_CORRUPT;   /* RULE-J1:FLAG_NEEDS_RECORD */
    }
    if ((flags & GZ_CHE_REC_KEPT) && !(flags & GZ_CHE_REC_S4)) return GZ_ERR_CORRUPT;   /* RULE-J1:KEPT_IS_S4 */
    /* M-1: the payments released before this record, to tell the ones it releases */
    for (uint32_t i = 0; k->have_snap && i < k->snap.n_upd && i < GZ_CHE_MAX_UPD; i++)
        if (k->snap.upd[i].kind == GZ_CHE_ADD && k->snap.upd[i].from == (uint8_t)GZ_CH_SIDE_HOST &&
            k->snap.upd[i].released)
            was[n_was++] = k->snap.upd[i].id;
    st = get_snap(c, rec, 0, &k->snap, sizeof k->snap, &whole, &pre_ce1);
    if (st != GZ_OK) return st;
    k->snap_pre_ce1 = pre_ce1;
    if (j1) {
        p->j1_pend = 0;
        if (pre_ce1 || !j1_check(c, k, J1_LOAD(p), &k->snap)) return GZ_ERR_CORRUPT;   /* RULE-J1:LOAD_CHECKS */
        j1_keep(k, J1_LOAD(p), p->j1_rung.txid);
    }
    /* M-1 (journal.md 9.2a rule 5): no release a ladder must cover loads without it; no journal from before
     * J-1 is honoured (the project is pre-launch). Beside this batch's ladder it is corrupt; with no ladder and
     * no bit 0x40 it is a record an older build wrote: version_mismatch, as the read-only pass found it first */
    if (!pre_ce1 && !j1_all_laddered(c, &k->snap, was, n_was, flags, j1, j1 ? J1_LOAD(p)->id : 0))
        return j1 ? GZ_ERR_CORRUPT : j1_older(p, rec);   /* RULE-J1:OLDER_AT_LOAD */
    if (k->snap.role != k->role) return GZ_ERR_CORRUPT;
    /* W2-0: field 22 belongs to S3 alone (review A of #315, L2) */
    if ((has_secret = gz_rec_find(rec->bytes, CHF_SECRET, &sec)) < 0) return GZ_ERR_CORRUPT;
    if (has_secret && !(flags & GZ_CHE_REC_S3)) return GZ_ERR_CORRUPT;
    if (!k->have_snap) k->snap_restores = c->np.restores_loaded;   /* a later state does not make it newer than the restore */
    /* CN-1a: field 28 names the output its record's penalties answer for; with none it belongs to nothing */
    if (gz_rec_find(rec->bytes, CHF_OUTPUT, &v) != 0 &&
        (!(flags & GZ_CHE_REC_S3) || gz_rec_find(rec->bytes, CHF_PEN, &v) != 1))
        return GZ_ERR_CORRUPT;                                                              /* RULE-NODE:CT_OUTPUT_ALONE */
    {
        const int has = gz_rec_find(rec->bytes, CHF_STOP, &v);
        if (has != 0 && (has < 0 || v.len != 1 || v.data[0] < CHP_STOP_RESTORED || v.data[0] > CHP_STOP_OTHER || !k->snap.stopped))
            return GZ_ERR_CORRUPT;                                                          /* RULE-NODE:STOP_WHY_LOAD */
        if (has) k->stop_why = v.data[0];
    }
    k->have_snap = 1;
    /* S3-4 (7.2 rules 1 and 4): the closing entries. T_req and T_sent never move, and once a record holds
     * them every later record of the channel does */
    {
        int has = gz_rec_find(rec->bytes, CHF_CLOSING, &v);
        gz_xq_t q;
        if (has < 0) return GZ_ERR_CORRUPT;
        if (has) {
            if (k->role != GZ_CH_SIDE_MEMBER || !gz_xq_decode(v.data, v.len, &q) || !q.saved) return GZ_ERR_CORRUPT;
            if (!k->snap.stopped) return GZ_ERR_CORRUPT;                                 /* RULE-NODE:LV_LOAD_STOPPED */
            if (k->lv.q.saved && (q.t_req != k->lv.q.t_req || q.origin != k->lv.q.origin))
                return GZ_ERR_CORRUPT;                                                   /* RULE-NODE:LV_T_REQ_STANDS */
            if (k->lv.q.delivered && (!q.delivered || q.t_sent != k->lv.q.t_sent))
                return GZ_ERR_CORRUPT;                                                   /* RULE-NODE:LV_T_SENT_STANDS */
            gz_lv_reload(&k->lv, &q);
        } else if (k->lv.q.saved) {
            return GZ_ERR_CORRUPT;                                                       /* RULE-NODE:LV_ENTRIES_STAY */
        }
    }
    if (flags & GZ_CHE_REC_S3) {
        uint64_t n, high;
        if (!fix(rec->bytes, CHF_S3_N, 8, &v)) return GZ_ERR_CORRUPT;
        n = get64(v.data);
        if (!fix(rec->bytes, CHF_HIGH, 8, &v)) return GZ_ERR_CORRUPT;
        high = get64(v.data);
        if (high != GZ_CHE_NONE) k->revoked_high = high;
        /* W2-0: the revoked secret is the snapshot's own, for this record's n (RULE-W20:SECRET_MATCHES). A
         * whole record without it is one written before W2-0; every sparse S3 has it (RULE-W20:SPARSE_HAS) */
        if (!has_secret && !whole) return GZ_ERR_CORRUPT;
        if (has_secret &&
            (sec.len != 32 || memcmp(sec.data, k->snap.their_last_secret, 32) != 0 || k->snap.other_revoked != n))
            return GZ_ERR_CORRUPT;
        if (gz_rec_find(rec->bytes, CHF_PEN, &v) == 1) {
            gz_ch_penalty_signed_t *pen = P(c)->pen;
            size_t cnt = v.len / sizeof pen[0];
            gz_bytes_t op = {NULL, 0};
            const int solo = k->ct.factory && k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO;
            if (k->role != GZ_CH_SIDE_MEMBER || v.len % sizeof pen[0] || cnt == 0 || cnt > GZ_CH_MAX_PENALTY)
                return GZ_ERR_CORRUPT;
            /* CN-1a: a solo channel's penalties name its output, the one its terms give; a leaf pair's name none */
            switch (gz_rec_find(rec->bytes, CHF_OUTPUT, &op)) {
            case 0:
                if (solo) return GZ_ERR_CORRUPT;                                            /* RULE-NODE:CT_S3_OUTPUT_NEEDED */
                break;
            case 1:
                if (!solo || op.len != 4 || gz_get_u32(op.data) != k->chan_vout) return GZ_ERR_CORRUPT;   /* RULE-NODE:CT_S3_OUTPUT_SAME */
                break;
            default: return GZ_ERR_CORRUPT;
            }
            memcpy(pen, v.data, v.len);
            gz_chw_err_t r = gz_chw_add_family(k->file, s3_label(rec->bytes), n, pen, (uint32_t)cnt);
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
    case GZ_CHE_MSG_OPEN: return role == GZ_CH_SIDE_HOST ? 1024 : 0;
    case GZ_CHE_MSG_ACCEPT: return role == GZ_CH_SIDE_MEMBER ? 1026 : 0;
    case GZ_CHE_MSG_CREATED: return role == GZ_CH_SIDE_HOST ? 1028 : 0;
    case GZ_CHE_MSG_SIGNED: return role == GZ_CH_SIDE_MEMBER ? 1030 : 0;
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
    case 1024: case 1026: case 1028: case 1030: case 1032: case 1034: case 1036: case 1038: case 1042: case 1044: case 1046: case 1048:
    case 1050: case 1052:
        return 1;
    }
    return 0;
}

/* The opening's terms (messages.md 14.2, records 20 to 38), this side's own (SL2-B9 B9-5): the values the
 * engine is set up with (config()), worked out by each side from the factory both signed (B9c, chanterms.h), so
 * the commitments 0 they sign are built from the same. The member's limits (L4's in-flight cap, the reserve) are its configuration's. */
typedef struct {
    uint16_t delay;                 /* 20: the host's W_host, the member's W */
    uint32_t feerate;               /* 22 (host): commit_feerate, sat/kvB */
    uint16_t max_htlcs;             /* 24 */
    uint64_t in_flight_msat;        /* 26 */
    uint8_t ladder[CHP_LADDER_LEN]; /* 30: the ladder profile (10.3a): R_rungs = 4 and its rates */
    uint32_t fwd_delta;             /* 32 (host): PM-7's floor, sent as u16 only when 1 to 65,535 */
    uint64_t reserve;               /* 34: the host's 0; the member's host_reserve */
    uint32_t force_by, stop_credit; /* 36, 38 (host) */
} chp_terms_t;

/* Record 30 under the ladder profile (10.3a, 8.2): R_rungs = 4, then each
 * rung's rate (u32, sat/kvB), rising: 10, 20, 50, 200 sat/vB. Both sides
 * send exactly these bytes and refuse any other (8.3), so a build of the
 * one-rung profile and a build of this one never open a channel together. */
static void ladder_terms(uint8_t out[CHP_LADDER_LEN])
{
    static const uint64_t rates[GZ_CH_LADDER_RUNGS] = GZ_CH_LADDER_RATES_INIT;
    out[0] = (uint8_t)GZ_CH_LADDER_RUNGS;
    for (uint32_t i = 0; i < GZ_CH_LADDER_RUNGS; i++) gz_put_u32(out + 1 + 4 * i, (uint32_t)rates[i]);
}

static void own_terms(const chp_chan_t *k, chp_terms_t *t)
{
    const gz_che_config_t *g = &k->e.cfg;
    uint64_t cap = g->max_in_flight ? g->max_in_flight : g->base.funding_amount;
    memset(t, 0, sizeof *t);
    t->delay = (uint16_t)(k->role == GZ_CH_SIDE_HOST ? g->base.W_host : g->base.W);
    t->feerate = (uint32_t)g->base.commit_feerate;
    t->max_htlcs = (uint16_t)GZ_CHE_MAX_EACH_WAY;
    t->in_flight_msat = cap <= UINT64_MAX / 1000u ? cap * 1000u : UINT64_MAX;
    ladder_terms(t->ladder);
    /* the channel's own D (CE-1), as PM-10 step 7 checks it (fix round 1 of #354, L-3) */
    /* no cast (critic round, LT-04): 0 (a refused D) or above u16 fails closed where it is sent or compared */
    t->fwd_delta = k->ct.fwd_delta;
    t->reserve = k->role == GZ_CH_SIDE_HOST ? 0u : g->host_reserve;
    /* exit.md 4.4, from the factory's end height and this member's depth */
    t->stop_credit = k->ct.stop_credit;
    t->force_by = k->ct.force_by;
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
    case GZ_CHE_MSG_ACCEPT: {
        /* open_channel (host) and accept_channel (member), messages.md 14.2: the sender's keys, its points 0
         * and 1, the verification nonce for its commitment 0, and its terms. The member sends no record 6:
         * K (record 36) is not a basepoint and is never tweaked */
        chp_terms_t tm;
        own_terms(k, &tm);
        PUT(4, own->revocation, 33);
        if (k->role == GZ_CH_SIDE_HOST) PUT(6, own->payment, 33);
        PUT(8, own->delayed, 33);
        PUT(10, own->htlc, 33);
        PUT(12, m->point, 33);
        PUT(14, m->point1, 33);
        PUT(16, own->anchor, 33);
        PUT(18, m->vnonce, 66);
        gz_put_u16(u16, tm.delay);
        PUT(20, u16, 2);
        if (k->role == GZ_CH_SIDE_HOST) {
            gz_put_u32(u32, tm.feerate);
            PUT(22, u32, 4);
        }
        gz_put_u16(u16, tm.max_htlcs);
        PUT(24, u16, 2);
        gz_put_u64(u64, tm.in_flight_msat);
        PUT(26, u64, 8);
        PUT(30, tm.ladder, CHP_LADDER_LEN);
        if (k->role == GZ_CH_SIDE_HOST) {
            /* a floor record 32 cannot carry is never sent truncated: no open_channel at all */
            if (tm.fwd_delta == 0 || tm.fwd_delta > UINT16_MAX) st = GZ_ERR_ARGUMENT;
            gz_put_u16(u16, (uint16_t)(tm.fwd_delta & 0xFFFFu));
            PUT(32, u16, 2);
        }
        gz_put_u64(u64, tm.reserve);
        PUT(34, u64, 8);
        if (k->role == GZ_CH_SIDE_HOST) {
            gz_put_u32(u32, tm.force_by);
            PUT(36, u32, 4);
            gz_put_u32(u32, tm.stop_credit);
            PUT(38, u32, 4);
        } else {
            PUT(36, k->member_K, 33);
        }
        break;
    }
    case GZ_CHE_MSG_CREATED:
    case GZ_CHE_MSG_SIGNED:
        /* funding_created and funding_signed: the partial signature on the other side's commitment 0 */
        if (m->n_htlc) return 0;
        PUT(4, m->psig, GZ_CHE_PSIG_LEN);
        break;
    case GZ_CHE_MSG_READY:
        PUT(4, m->point, 33);
        PUT(6, m->vnonce, 66);
        if (k->role == GZ_CH_SIDE_HOST) {
            if (!chan_alias(k)) return 0;
            gz_put_u64(u64, chan_alias(k));
            PUT(8, u64, 8);
        }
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
        /* the onion (SL2-E2b): the payment engine's sends carry it */
        if (p->tx_wire && p->tx_wire->has_onion) PUT(12, p->tx_wire->onion, GZ_PAY_ONION_LEN);
        break;
    case GZ_CHE_MSG_FULFILL:
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        PUT(6, m->preimage, 32);
        break;
    case GZ_CHE_MSG_FAIL:
        gz_put_u64(u64, m->id);
        PUT(4, u64, 8);
        /* the failure code, the stand-in for BOLT 4's encrypted reason (SL2-C4b) */
        if (p->tx_wire) {
            gz_put_u16(u16, p->tx_wire->fail_code);
            PUT(6, u16, 2);
        }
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
        if (kind == 1026 && gz_rec_find(r, 6, &v) != 0) return 0;   /* K is no basepoint: no record 6 */
        m->type = kind == 1024 ? GZ_CHE_MSG_OPEN : GZ_CHE_MSG_ACCEPT;
        NEED(12, 33);
        memcpy(m->point, v.data, 33);
        NEED(14, 33);
        memcpy(m->point1, v.data, 33);
        NEED(18, 66);
        memcpy(m->vnonce, v.data, 66);
        return 1;
    }
    case 1028:
    case 1030:
        if (kind != (k->role == GZ_CH_SIDE_HOST ? 1030 : 1028)) return 0;
        m->type = kind == 1028 ? GZ_CHE_MSG_CREATED : GZ_CHE_MSG_SIGNED;
        NEED(4, GZ_CHE_PSIG_LEN);
        memcpy(m->psig, v.data, GZ_CHE_PSIG_LEN);
        return 1;
    case 1032:
        /* messages.md 14.3: the address comes from the host, and only from it (ready_take) */
        m->type = GZ_CHE_MSG_READY;
        NEED(4, 33);
        memcpy(m->point, v.data, 33);
        NEED(6, 66);
        memcpy(m->vnonce, v.data, 66);
        if (k->role == GZ_CH_SIDE_MEMBER) { NEED(8, 8); m->amount = gz_get_u64(v.data); }
        else if (gz_rec_find(r, 8, &v) != 0) return 0;                                       /* RULE-NODE:READY_HOSTS_ALIAS */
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

/* The reader's checks of the opening's terms (channel.md 8.3; messages.md 14.2; SL2-B9 B9-5): NULL when the
 * other side's open_channel (member) or accept_channel (host) may be taken, else what fails. Every check
 * compares with this side's own terms (own_terms): the commitments 0 are built from them. A missing or
 * mis-sized record is malformed (decode).
 * B9c: in a factory's channel every term is the factory's or this build's own, so any other value is refused, by
 * either side and before it signs anything: the payment count, the in-flight cap, fwd_delta longer as well as
 * shorter, and the host's two dates (D-b9c-1, a departure from SD-1, which refuses none; SD-1's clamp stays,
 * gz_ct_stop). An opening at or past the stop date, or with no tip known, is refused too. */
static const char *open_refused(chp_chan_t *k, uint16_t kind, gz_bytes_t r, int *malformed, uint32_t dates[2])
{
    chp_terms_t tm;
    gz_bytes_t v;
    *malformed = 1;
    own_terms(k, &tm);
#define NEED(t, n) if (!fix(r, (t), (n), &v)) return "malformed"
    NEED(20, 2);
    *malformed = 0;
    /* rev280b L-1: record 20 is the sender's delay, W_host from the host (1024), W from the member (1026),
     * compared with that same field of this side's terms, not with the receiver's own delay */
    if (gz_get_u16(v.data) != (kind == 1024 ? k->e.cfg.base.W_host : k->e.cfg.base.W))   /* RULE-NODE:OPEN_DELAY */
        return kind == 1024 ? "W_host" : "W";
    *malformed = 1;
    if (kind == 1024) {
        NEED(22, 4);
        if (gz_get_u32(v.data) != tm.feerate || gz_get_u32(v.data) < k->e.cfg.tree_rate) {   /* RULE-NODE:OPEN_FEERATE */
            *malformed = 0;
            return "commit_feerate";
        }
    }
    NEED(24, 2);
    if (gz_get_u16(v.data) == 0 || gz_get_u16(v.data) > GZ_CHE_MAX_EACH_WAY) {          /* RULE-NODE:OPEN_MAX_HTLCS */
        *malformed = 0;
        return "max_accepted_htlcs";
    }
    /* a factory's channel: this build's own number, no fewer (each side keeps to its own count, L3) */
    if (k->ct.factory && gz_get_u16(v.data) != GZ_CHE_MAX_EACH_WAY) {                    /* RULE-NODE:CT_OPEN_MAX_HTLCS */
        *malformed = 0;
        return "max_accepted_htlcs";
    }
    NEED(26, 8);
    if (gz_get_u64(v.data) == 0) {
        *malformed = 0;
        return "in_flight";
    }
    if (k->ct.factory && gz_get_u64(v.data) != tm.in_flight_msat) {                      /* RULE-NODE:CT_OPEN_IN_FLIGHT */
        *malformed = 0;
        return "in_flight";
    }
    /* 10.3a: exactly the ladder profile, from either side (8.3) */
    if (gz_rec_find(r, 30, &v) != 1 || v.len != CHP_LADDER_LEN ||
        memcmp(v.data, tm.ladder, CHP_LADDER_LEN) != 0) {                                /* RULE-NODE:OPEN_LADDER */
        *malformed = 0;
        return "penalty_terms";
    }
    if (kind == 1024) {
        NEED(32, 2);
        if (tm.fwd_delta == 0 || tm.fwd_delta > UINT16_MAX || gz_get_u16(v.data) < tm.fwd_delta) {   /* RULE-NODE:OPEN_FWD_DELTA */
            *malformed = 0;
            return "fwd_delta";
        }
        if (k->ct.factory && gz_get_u16(v.data) != tm.fwd_delta) {                       /* RULE-NODE:CT_OPEN_FWD */
            *malformed = 0;
            return "fwd_delta";
        }
    }
    NEED(34, 8);
    /* the host imposes no reserve on the member (7.1). The member's is never a ground to refuse (terms.md 4.2a; messages.md
     * 14.2): one that is not its join's is kept as evidence and routed by (said_take) */
    if (kind == 1024 && gz_get_u64(v.data) != 0) {                                     /* RULE-NODE:OPEN_RESERVE */
        *malformed = 0;
        return "reserve";
    }
    if (kind == 1024) {
        NEED(36, 4);
        dates[0] = gz_get_u32(v.data);
        NEED(38, 4);
        dates[1] = gz_get_u32(v.data);
        if (k->ct.factory && dates[0] != tm.force_by) {                                  /* RULE-NODE:CT_OPEN_FORCE_BY */
            *malformed = 0;
            return "host_force_by";
        }
        if (k->ct.factory && dates[1] != tm.stop_credit) {                               /* RULE-NODE:CT_OPEN_STOP */
            *malformed = 0;
            return "host_stop_credit";
        }
    } else {
        NEED(36, 33);
        if (memcmp(v.data, k->member_K, 33) != 0) {                                     /* RULE-NODE:OPEN_K */
            *malformed = 0;
            return "K";
        }
    }
#undef NEED
    *malformed = 0;
    if (k->node && ct_late(k->node, k)) return "late";                                   /* RULE-NODE:CT_OPEN_LATE */
    return NULL;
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
    /* B9b (channel.md 8.2): channel_ready says the factory is buried, which it is not inside its creation round */
    if (m->type == GZ_CHE_MSG_READY && op_waits(c, k)) return log_line(out, "chan-ready-held", k, NULL);   /* RULE-NODE:OP_READY_HELD */
    if ((m->type == GZ_CHE_MSG_OPEN || m->type == GZ_CHE_MSG_ACCEPT) && !own_bp(c, k, &bp))
        return log_line(out, "chan-send-dropped", k, "why=keys");
    if (!(n = encode(p, k, m, &bp))) return log_line(out, "chan-send-dropped", k, "why=encode");
    if (!k->have_link) return log_line(out, "chan-send-dropped", k, "why=no-link");
    /* not re-established yet: as with no link (a close_request needs a tip itself, leave.c) */
    if (k->reest_wait)
        return log_line(out, "chan-send-dropped", k, "why=no_tip");                     /* RULE-NODE:REEST_WAIT_SENDS_NONE */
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
    if (st == GZ_OK && (flags & GZ_CHE_REC_J1) && k->n_lad) {   /* J-1: the ladder journaled with the release */
        t_head(&t, "chan-ladder-saved", k);
        t_str(&t, " id=");
        t_u64(&t, k->lad[k->n_lad - 1u].id);
        t_str(&t, " n=");
        t_n(&t, k->lad[k->n_lad - 1u].n);
        t_str(&t, " rungs=");
        t_u64(&t, k->lad[k->n_lad - 1u].count);
        t_str(&t, " top=");
        t_txid(&t, k->lad[k->n_lad - 1u].top);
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

/* Test builds: this side's own commitment as completed, signed. The host's, so that a regtest test can publish it once
 * it is revoked (R2-9's "the host publishes a revoked commitment"); a member's, so that a test can read what the
 * transaction it would send pays, without this program's own account of it. Nothing in other builds. */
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

/* The round of a channel opened in one, as the signing engine holds it, in any state; or NULL. */
static const gz_sign_round_t *op_round_of(const gz_node_t *c, const chp_idx_t *x)
{
    for (size_t i = 0; x && c->sign_on && c->sign && i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        if (r->state != GZ_SIGN_ROUND_FREE && memcmp(r->id, x->round_id, 32) == 0 &&
            memcmp(r->def.outer_digest, x->scope, 32) == 0)
            return r;
    }
    return NULL;
}

/* 1 while a channel opened inside its creation round is not known to have a funded factory: nothing but its opening
 * is sent or taken, and no payment runs over it (channel.md 8.2; safety-rule.md C11). Known: this node's own chain
 * view found that very funding buried (channel_live), whatever its round's word is, at the host too, whose rounds
 * have no Live state. Until channel_ready went both ways on this connection, a channel at commitment 0 waits as well
 * while the funding is reorganised away, void or unguarded, or not asked again since the start. One past that is not
 * interrupted, since its revocations protect whoever takes them (its payments stop: gz_fd_payments_stopped). */
static int op_waits(const gz_node_t *c, const chp_chan_t *k)
{
    const gz_che_persist_t *q;
    int word;
    if (!k->in_round) return 0;
    if (!k->live.have) return 1;                                                             /* RULE-NODE:OP_WAITS_LIVE */
    q = chan_state(k);
    if (!q || q->own_n != 0 || q->other_n != 0 || (k->reest_sent && !q->reest)) return 0;
    word = gz_fd_funding_word(c, k->scope, &k->fund_op);
    return word != GZ_FD_W_NONE && word != GZ_FD_W_LIVE;                                     /* RULE-NODE:OP_WAITS_GUARD */
}

/* The round named, if a tree of it may still be held by the signer: not one that is over for good. */
static const gz_sign_round_t *op_hold_round(const gz_node_t *c, const uint8_t scope[32], const uint8_t round_id[32])
{
    for (size_t k = 0; c->sign_on && c->sign && k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *q = &c->sign->rounds[k];
        if (q->state == GZ_SIGN_ROUND_FREE || q->state == GZ_SIGN_ROUND_ABORTED || q->state == GZ_SIGN_ROUND_DEAD ||
            q->state == GZ_SIGN_ROUND_FAILED)
            continue;
        if (memcmp(q->id, round_id, 32) == 0 && memcmp(q->def.outer_digest, scope, 32) == 0) return q;
    }
    return NULL;
}

/* Reservation x's funding was found Live: its channel's own record, or its round's word (a member's; also before the
 * record of a wallet killed between the two). */
static int op_idx_live(const gz_node_t *c, const chp_idx_t *x, const gz_sign_round_t *r)
{
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (c->chp->ch[i].used && c->chp->ch[i].live.have && memcmp(c->chp->ch[i].channel_id, x->channel_id, 32) == 0) return 1;
    return r && r->state == GZ_SIGN_ROUND_LIVE;
}

static int op_live_word(const gz_node_t *c, const chp_chan_t *k)   /* the same, of a channel opened in its round */
{
    const chp_idx_t *x = idx_by_id(c->chp, k->channel_id);
    return k->live.have || (x && op_idx_live(c, x, op_round_of(c, x)));
}

/* The start: the signer holds one tree a lobby. 1 if the lobby of reservation x has an attempt that comes before x's:
 * one Live before any other, else the newest (the higher c, never given again). */
static int op_held_other(const gz_node_t *c, const chp_idx_t *x)
{
    const gz_sign_round_t *mine = op_hold_round(c, x->scope, x->round_id);
    int live = op_idx_live(c, x, mine);
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        const chp_idx_t *y = &c->chp->idx[i];
        const gz_sign_round_t *o;
        int o_live;
        if (!y->used || y->state == 3u || y->refused || memcmp(y->scope, x->scope, 32) != 0 ||
            memcmp(y->round_id, x->round_id, 32) == 0)
            continue;
        o = op_hold_round(c, y->scope, y->round_id);
        o_live = op_idx_live(c, y, o);
        if (!o && !o_live) continue;
        if (o_live > live || (o_live == live && (!mine || y->c > x->c))) return 1;           /* RULE-NODE:HOLD_START_NEWEST */
    }
    return 0;
}

/* The signer holds one tree a lobby, and takes another attempt's only while no channel of the lobby is bound
 * (signer/hold.c). Before round r's is asked for, the channels of the lobby's earlier attempts let go of it: all they
 * had to sign is signed (commitment 0), and nothing of them moves unless their own factory goes Live, which at most
 * one attempt's can (H11: one funding input 0). Their records, their index and their place stay; a start binds the
 * one that is Live. A channel of a Live factory, or one partway (op_over ended those), never lets go: *why, no hold. */
static gz_status_t op_park(gz_node_t *c, const uint8_t scope[32], const uint8_t round_id[32], const char **why, gz_action_list_t *out)
{
    const gz_chan_port_t *port = c->cfg.chan;
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int pass = 0; pass <= 1; pass++)
        for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
            chp_chan_t *k = &p->ch[i];
            const chp_idx_t *x = k->used ? idx_by_id(p, k->channel_id) : NULL;
            if (!k->used || !k->active || memcmp(k->scope, scope, 32) != 0 ||
                (x && memcmp(x->round_id, round_id, 32) == 0))
                continue;
            if (pass == 0) {
                if (!k->in_round || k->opening || op_live_word(c, k) || k->role != GZ_CH_SIDE_MEMBER) { *why = "live"; return GZ_OK; }   /* RULE-NODE:OP_PARK_NOT_LIVE */
                continue;
            }
            k->snap = k->e.p;                                                               /* RULE-NODE:OP_PARK_SNAP */
            k->have_snap = 1;
            port->unbind(port->ctx, &k->e.cfg.signer);
            k->active = 0;
            st = log_line(out, "chan-parked", k, NULL);
        }
    return st;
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
            /* B9b (journal.md 9.2): the host's channel_open waits for its member's keys, so its own secrets, drawn
             * for O1, are saved with it and S1, before O3. Lost before that, the opening has failed (OF-5) */
            if (k->unsaved && a->records == GZ_CHE_REC_LOCAL) continue;
            if (k->unsaved) return gz_c_bug(c, ENG_CHAN);
            if ((st = save_batch(c, k, a->records, &o->snap, o, out)) != GZ_OK) break;
            if (a->records & GZ_CHE_REC_S3) {
                if (o->revoked_high != GZ_CHE_NONE) k->revoked_high = o->revoked_high;
                if (k->role == GZ_CH_SIDE_MEMBER && o->n_pen) {
                    gz_chw_err_t r = gz_chw_add(k->file, o->s3_n, o->pen, o->n_pen);
                    /* the room was checked before the call (take()): a bug otherwise */
                    if (r != GZ_CHW_OK) return gz_c_bug(c, ENG_CHAN);
                }
            }
            st = log_batch(k, a->records, o, out);
            if (st == GZ_OK && (a->records & (GZ_CHE_REC_S2 | GZ_CHE_REC_COMMIT0)))         /* RULE-NODE:OWN_RAW_BOTH */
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
        gz_status_t st = k->unsaved ? GZ_OK : save_batch(c, k, 0, &k->e.p, NULL, out);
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
    if (!gz_chw_room(k->file, 2)) k->full = 1;
    return !k->full;
}

static int paid_slot(const chp_t *p, const chp_chan_t *k);
static gz_status_t pay_commit_if_due(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out);

/* rev206b L-1: a channel the payment engine should carry but cannot (its
 * engine had a record or ran, and then refused to be set up) does no
 * channel work on its own: its HTLCs live in the engine's records, and its
 * bare engine would sign states that know nothing of them. Fail closed. */
static int held_bare(const chp_t *p, const chp_chan_t *k)
{
    return p->pay_held && !paid_slot(p, k);
}

/* Sign the other side's next commitment when it lacks updates (9.3). */
static gz_status_t commit_if_due(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    gz_che_t *e = &k->e;
    if (paid_slot(P(c), k)) return pay_commit_if_due(c, k, out);
    if (held_bare(P(c), k)) return GZ_OK;
    if (!k->active || e->p.failed || e->p.stopped || e->p.reest || e->p.waiting_revoke || !e->p.have_vnonce ||
        e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE || !gz_che_pending(e))
        return GZ_OK;
    if (!room(k)) return log_line(out, "chan-watch-full", k, "what=commit");
    return engine_result(c, k, gz_che_commit(e, &P(c)->out), "commit", out);
}

/* ---- payments (SL2-E2b): the payment engine over the channel engines ------
 *
 * With a port that gives the node key (chan_port.h), one payment engine
 * (core/payment) runs over the part's channels of its role: every channel
 * message of a channel past its opening reaches the channel engine through
 * it, and so do the commitments and the reconnections. What one call does is
 * carried out as:
 *   1. the saves, consecutive (one batch): each channel's batches of the call
 *      merged (the batch port gives each whole: the state, the S3 penalty
 *      entry, the S4), then the payment record (area 0x0006, the engine's
 *      state after the call, typed by its first P-record), so a P4 preimage
 *      is never behind the S2 that needs it;
 *   2. the penalty file and the log lines;
 *   3. the sends, in the engine's order;
 *   4. the views of what changed (node rule 8: after their saves).
 * Saving everything of a call before any of its sends is never later than
 * the engine's own order asks.
 *
 * NOT HERE YET: L1 holds for every channel the program makes (no design-2
 * factory past the gate exists), so every invoice and payment is refused
 * (not_live); the stop dates and the exit plan come with the factory's own
 * terms (SL2-B9); the host's guard copy (H22) is not kept, so a restored
 * host's payment engine is blocked whole (gz_pay_restored with none). */

static uint32_t pay_rec_type(uint32_t f)
{
    return gz_pay_record_type(f);   /* journal.md 9.2 and 9.3; PAY_REC_STATE when no P-record */
}

static void wipe(void *b, size_t n)
{
    volatile uint8_t *v = b;
    while (n--) *v++ = 0;
}

static int slot_of(const chp_t *p, const chp_chan_t *k) { return (int)(k - p->ch); }

/* Connected, and not waiting for a tip before channel_reestablish (reestablish()), nor, opened in its round, for its
 * factory to be Live: payments may use the channel. */
static int linked(const chp_chan_t *k)
{
    return k->have_link && !k->reest_wait && (!k->in_round || k->reest_sent);                /* RULE-NODE:LINKED_AFTER_LIVE */
}

/* Channel k is driven through the payment engine. */
static int paid_slot(const chp_t *p, const chp_chan_t *k)
{
    return p->pay_ready && p->pcfg.ch[slot_of(p, k)].e == &k->e;
}

/* A payment secret (a preimage, a payment_secret, an onion's session key):
 * the random port's draw mixed with this run's incarnation and a counter,
 * so that a port repeating after a restore (ports.h) repeats no secret. */
static int pay_secret(void *ctx, uint8_t *out, size_t len)
{
    gz_node_t *c = ctx;
    chp_t *p = P(c);
    uint8_t buf[20 + 32 + 16], h[32];
    size_t at = 0, n;
    while (at < len) {
        memcpy(buf, "gazpacho/pay-secret", 20);
        c->ports.random.fill(c->ports.random.ctx, GZ_RANDOM_SECRET, buf + 20, 32);
        gz_put_u64(buf + 52, c->incarnation);
        gz_put_u64(buf + 60, ++p->secret_n);
        gz_ch_sha256(buf, sizeof buf, h);
        n = len - at < 32 ? len - at : 32;
        memcpy(out + at, h, n);
        at += n;
    }
    if (c->cfg.test_secret) c->cfg.test_secret(c->cfg.test_secret_ctx, "pay_secret", out, len);   /* 8.3 */
    wipe(buf, sizeof buf);
    wipe(h, sizeof h);
    return 0;
}

static int pay_ecdh(void *ctx, uint32_t ch, const uint8_t point[33], uint8_t ss[32])
{
    gz_node_t *c = ctx;
    const gz_chan_port_t *port = c->cfg.chan;
    if (ch >= GZ_NODE_MAX_CHANNELS || !P(c)->ch[ch].used) return -1;
    return port->onion_ecdh(port->ctx, P(c)->ch[ch].scope, P(c)->ch[ch].c, point, ss) == 0 ? 0 : -1;
}

/* The batch port: each channel batch of a call, merged per channel. */
static void pay_port(void *ctx, uint32_t ch, uint32_t records, const gz_che_out_t *o)
{
    gz_node_t *c = ctx;
    chp_t *p = P(c);
    chp_pb_t *b;
    if (ch >= GZ_NODE_MAX_CHANNELS || !o) {
        p->pay_bad = 1;
        return;
    }
    b = &p->pb[ch];
    b->used = 1;
    b->flags |= records;
    b->snap = o->snap;
    if (records & GZ_CHE_REC_S3) {
        /* one message, one revocation: a second in one call is not this engine's */
        if (b->s3 || o->n_pen > GZ_CH_MAX_PENALTY) {
            p->pay_bad = 1;
            return;
        }
        b->s3 = 1;
        b->s3_n = o->s3_n;
        memcpy(b->s3_secret, o->s3_secret, 32);
        b->revoked_high = o->revoked_high;
        b->n_pen = o->n_pen;
        if (o->n_pen) memcpy(p->pb_pen[ch], o->pen, o->n_pen * sizeof o->pen[0]);
    }
    if (records & GZ_CHE_REC_S4) b->s4_id = o->s4_id;
    if (records & GZ_CHE_REC_J1) {
        /* J-1: one ladder a call (pay_payee_step), in the payment engine's buffer until the call returns; a
         * second, or none, is not this engine's */
        if (p->pb_j1 || !o->j1) {
            p->pay_bad = 1;
            return;
        }
        b->j1 = 1;
        p->pb_j1 = o->j1;
    }
}

/* What the payment engine knows of channel k (gz_pay_chan_t). */
static void pay_chan(gz_node_t *c, chp_chan_t *k, gz_pay_chan_t *cc)
{
    const gz_chan_port_t *port = c->cfg.chan;
    uint8_t own[33];
    memset(cc, 0, sizeof *cc);
    cc->e = &k->e;
    /* alias(ch): one no other channel of the host has; a solo tree's two channels of one transaction share the
     * first bytes of their ids (chanterms.h) */
    cc->alias = chan_alias(k);                                                              /* RULE-NODE:PAY_ALIAS */
    /* B9c: the factory's (chanterms.h). A channel with no terms is not set up; its slot says only no */
    cc->n = k->ct.n ? k->ct.n : PAY_N;
    cc->A = k->ct.n ? k->ct.A : PAY_A;
    cc->B = k->ct.n ? k->ct.B : PAY_B;
    cc->M = k->ct.n ? k->ct.M : PAY_M;
    cc->M_host = k->ct.n ? k->ct.M_host : PAY_M_HOST;
    cc->fwd_delta = k->ct.fwd_delta;
    cc->payment_min_sat = PAY_MIN_SAT;
    cc->payment_max_sat = PAY_MAX_SAT;
    if (k->ct.factory) {
        cc->host_stop_credit = gz_ct_stop(&k->ct, k->role == GZ_CH_SIDE_MEMBER);         /* RULE-NODE:CT_PAY_STOP */
        cc->host_force_by = k->ct.force_by;
        /* terms.md 4.6: a lobby with no term 74 or 76 sets no limit beyond the channel's own (this build refuses
         * a lobby that carries one) */
        cc->payment_min_sat = 1;
        cc->payment_max_sat = k->ct.capacity;
    }
    cc->max_in_flight_sat = k->funding_amount;
    cc->design2 = 0;     /* L1: no design-2 factory past the gate (safety-rule.md 12) */
    cc->path_seq1 = k->ct.path_seq1;   /* the held path's own bytes (PM-2); a stand-in leaf's are not 1 */
    cc->connected = (uint8_t)(linked(k) ? 1 : 0);
#ifdef GZ_TEST_KINDS
    /* A member frozen with a balance (CN-18; also at a start whose gate said no) may have a payment under way: once
     * that is irrevocable, its secret is saved for the claim (D-cn18-1), which the payment engine does for a design-2
     * channel alone. gate_passed is 0 there, so nothing new is taken, invoiced or sent. */
    if (k->ct.leaf_form == GZ_TREE_LEAF_FORM_SOLO && gz_che_frozen(&k->e)) cc->design2 = 1;  /* RULE-NODE:PAY_FROZEN_KEPT */
    if (k->pay_open) {   /* the gate's answer on the saved factory (pay_opens) */
        cc->design2 = 1;                                                                     /* RULE-NODE:PAY_DESIGN2 */
        cc->fee_base_msat = k->fee_base_msat;                                                /* RULE-NODE:PAY_FEE */
        cc->fee_ppm = k->fee_ppm;
    }
    if (stand_in_live(c, k)) {
        /* rev206b M-2, tests only: a design-2 factory past the gate, its stop dates known */
        cc->design2 = 1;
        cc->path_seq1 = 1;
        cc->host_stop_credit = PAY_TEST_STOP;
        cc->host_force_by = PAY_TEST_FORCE_BY;
    }
#endif
    if (port->node_id(port->ctx, k->scope, k->c, own) != 0) memset(own, 0, 33);
    if (k->role == GZ_CH_SIDE_MEMBER) {
        memcpy(cc->node_id, own, 33);
        memcpy(cc->host_id, k->peer.key, 33);   /* the host's long-term key, its BOLT 8 key */
    } else {
        memcpy(cc->host_id, own, 33);
    }
}

/* rev206b M-1: which way the engine takes its records.
 *  - Live (a channel opened on a running engine): its own state, as it is
 *    (gz_pay_reload: the H22 block neither re-armed nor lifted).
 *  - A restore start, or a start whose newest payment record is older than
 *    the newest restored record in the journal (the restore was durable but
 *    no payment record followed it): a restore, blocked until its guard
 *    proves it current (H22; no guard copy is kept, so it stays blocked).
 *  - Any other start: the journal is proved current by journal.md 8.3's
 *    mark and guard files, so the saved block is kept as saved (reload); a
 *    start with no record at all has none to be behind. */
static gz_pay_err_t pay_start(gz_node_t *c)
{
    chp_t *p = P(c);
    int restore;
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_pay_refuse && p->have_psnap) return GZ_PAY_E_STATE;   /* revlbb N1: a held engine, tests only */
#endif
    if (p->pay_ready) {
        p->psnap = p->pay.p;   /* a copy: reload refuses its own state */
        p->have_psnap = 1;
        p->psnap_restores = c->np.restores_loaded;
        return gz_pay_reload(&p->pay, &p->pcfg, &p->psnap);
    }
    restore = c->restored || (p->have_psnap ? p->psnap_restores != c->np.restores_loaded : c->np.restores_loaded > 0);
    if (restore) return p->have_psnap ? gz_pay_restore(&p->pay, &p->pcfg, &p->psnap) : gz_pay_init(&p->pay, &p->pcfg);
    return gz_pay_reload(&p->pay, &p->pcfg, p->have_psnap ? &p->psnap : NULL);
}

/* The engine set up, or again with the channels as they are now, from its
 * latest state (the loaded record at a start). The first channel gives the
 * role; a slot with no channel of it gets the dead engine (failed: never
 * live). 0 if the engine refuses: fail closed, the channels then run alone
 * and no payment is offered. */
static int pay_setup(gz_node_t *c, const chp_chan_t *first)
{
    chp_t *p = P(c);
    int was_ready = p->pay_ready;
    if (!p->pay_on || !first) return 0;
    if (!p->pay_ready) {
        memset(&p->pcfg, 0, sizeof p->pcfg);
        p->pcfg.role = (gz_ch_side_t)first->role;
        memset(&p->dead, 0, sizeof p->dead);
        p->dead.cfg.role = p->pcfg.role;
        p->dead.p.failed = 1;
        p->dead.p.own_n = GZ_CHE_NONE;
        p->dead.p.other_n = GZ_CHE_NONE;
        p->b4.secp = c->cfg.secp;
        p->b4.ecdh.ctx = c;
        p->b4.ecdh.ecdh = pay_ecdh;
        p->pcfg.random.ctx = c;
        p->pcfg.random.fill = pay_secret;
        p->b4.random = p->pcfg.random;
        gz_pay_bolt4_port(&p->b4, &p->pcfg.onion);
        p->pcfg.batch.ctx = c;
        p->pcfg.batch.batch = pay_port;
        p->pcfg.note.ctx = c->cfg.test_secret_ctx;   /* the secret scan (8.3), test builds; NULL otherwise */
        p->pcfg.note.told = c->cfg.test_secret;
    }
    p->pcfg.n_ch = GZ_NODE_MAX_CHANNELS;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &p->ch[i];
        if (k->used && k->active && (uint8_t)k->role == (uint8_t)p->pcfg.role && !op_waits(c, k)) {   /* RULE-NODE:OP_NO_PAYMENTS */
            pay_chan(c, k, &p->pcfg.ch[i]);
        } else {
            memset(&p->pcfg.ch[i], 0, sizeof p->pcfg.ch[i]);
            p->pcfg.ch[i].e = &p->dead;
            p->pcfg.ch[i].A = PAY_A;
            p->pcfg.ch[i].B = PAY_B;
        }
    }
    if (pay_start(c) != GZ_PAY_OK) {
        if (was_ready || p->have_psnap) p->pay_held = 1;   /* L-1 */
        p->pay_ready = 0;
        for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) p->pcfg.ch[i].e = NULL;
        return 0;
    }
    p->pay_ready = 1;
    return 1;
}

/* The tip and the clock, to the payment engine and to each channel engine
 * (7.3). While the tip is not known the channel engines are given none, as in
 * chp_env: no payment is committed or released (d2-open.md 8, "The tip";
 * height 0 would be before every date). What the node does not know yet is
 * set the closed way: no package check passed and the fee taken as high (L7),
 * no counting copy (L5, L9; the tower comes with SL2-B7). */
static void pay_env(gz_node_t *c)
{
    chp_t *p = P(c);
    gz_che_env_t env;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        int known = c->tip != 0;
        memset(&env, 0, sizeof env);
        env.tip = c->tip;
        env.fee_high = 1;
        env.pkg_ok = 0;
        env.copy_any = 0;
        env.copy_through = GZ_CHE_NONE;
#ifdef GZ_TEST_KINDS
        if (stand_in_live(c, &p->ch[i])) {
            /* rev206b M-2, tests only: the package check passed, every record entry copied */
            env.fee_high = 0;
            env.pkg_ok = 1;
            env.copy_any = 1;
            env.copy_through = GZ_CHE_NONE - 1u;
            known = 1;   /* these programs run without a chain: the tip stays 0, far before PAY_TEST_STOP */
        }
#endif
        if (paid_slot(p, &p->ch[i]) && known) {                                             /* RULE-NODE:PAY_ENV_TIP */
            env.hold = lv_hold(c, &p->ch[i]);   /* S3-4: the pre-freeze and the watch duty's return, per channel */
            gz_che_set_env(&p->ch[i].e, &env);
        }
#ifdef GZ_TEST_KINDS
        /* a host whose view does not answer the watch now (not yet, put off or failed) forwards nothing from that
         * member or to it: the stop date is taken as come, so what is offered is failed back */
        if (host_watches(&p->ch[i]) && paid_slot(p, &p->ch[i])) {
            /* in the engine's copy alone: an engine set up again keeps every record until the next pay_env */
            p->pay.cfg.ch[slot_of(p, &p->ch[i])].over = p->ch[i].spent_deep;                 /* RULE-NODE:HOST_SPENT_OVER */
            p->pay.cfg.ch[slot_of(p, &p->ch[i])].host_stop_credit = p->ch[i].lv_sync ? gz_ct_stop(&p->ch[i].ct, 0) : 0;   /* RULE-NODE:HOST_WATCH_LOST */
        }
#endif
    }
    gz_pay_set_restored(&p->pay, np_restored_at(c));   /* PM-4a */
    gz_pay_set_env(&p->pay, c->tip, c->ports.clock.now_ms(c->ports.clock.ctx) / 1000u);
    /* the idle lock's freeze (local-api.md 4.10 IL-5), again before every
     * step: an engine set up again since keeps it */
    gz_pay_freeze(&p->pay, c->api.il_frozen);
}

static gz_status_t pay_save_record(gz_node_t *c, uint32_t flags, gz_action_list_t *out)
{
    chp_t *p = P(c);
    uint8_t u32[4];
    size_t at = 0;
    gz_status_t st;
    gz_put_u32(u32, flags);
    st = gz_rec_put(p->prec, sizeof p->prec, &at, PRF_FLAGS, u32, 4);
    if (st == GZ_OK)
        st = put_snap(c, p->prec, sizeof p->prec, &at, PRF_WHOLE, PRF_SPARSE, &p->pay.p, sizeof p->pay.p, GZ_LAYOUT_PAY);
    return st == GZ_OK ? save_rec(out, pay_rec_type(flags), p->prec, at) : st;
}

static gz_status_t load_pay(gz_node_t *c, const gz_record_t *rec)
{
    chp_t *p = P(c);
    gz_bytes_t v;
    gz_status_t st;
    if (!fix(rec->bytes, PRF_FLAGS, 4, &v) || pay_rec_type(gz_get_u32(v.data)) != rec->type) return GZ_ERR_CORRUPT;
    int whole, pre_ce1;   /* a payment snapshot has no decoder: always 0 */
    st = get_snap(c, rec, 1, &p->psnap, sizeof p->psnap, &whole, &pre_ce1);
    if (st != GZ_OK) return st;
    p->have_psnap = 1;
    p->psnap_restores = c->np.restores_loaded;
    return GZ_OK;
}

/* Channel i's merged batch, as the channel engine's output. */
static void pb_out(chp_t *p, int i)
{
    const chp_pb_t *b = &p->pb[i];
    gz_che_out_t *x = &p->out;
    x->n = 0;
    x->snap = b->snap;
    x->s3_n = b->s3_n;
    memcpy(x->s3_secret, b->s3_secret, 32);
    x->revoked_high = b->s3 ? b->revoked_high : GZ_CHE_NONE;
    x->n_pen = b->s3 ? b->n_pen : 0;
    if (x->n_pen) memcpy(x->pen, p->pb_pen[i], x->n_pen * sizeof x->pen[0]);
    x->s4_id = b->s4_id;
    x->j1 = b->j1 ? p->pb_j1 : NULL;
}

static gz_status_t pay_views(gz_node_t *c, int force, gz_action_list_t *out);

/* Carry out one payment-engine call (above). */
static gz_status_t pay_apply(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_pay_out_t *o = &p->pout;
    uint32_t i, pflags = 0;
    int any = 0;
    gz_status_t st = GZ_OK;
    if (p->pay_bad) return gz_c_bug(c, ENG_CHAN);
    for (i = 0; i < o->n; i++)
        if (o->act[i].kind == GZ_PAY_ACT_SAVE) {
            any = 1;
            pflags |= o->act[i].records;
        }
    /* 1. the saves */
    for (int j = 0; j < GZ_NODE_MAX_CHANNELS && st == GZ_OK; j++) {
        if (!p->pb[j].used) continue;
        if (!p->ch[j].used) return gz_c_bug(c, ENG_CHAN);
        pb_out(p, j);
        st = save_batch(c, &p->ch[j], p->pb[j].flags & 0xffu, &p->out.snap, &p->out, out);
    }
    /* the payment record when the call changed the payment state, besides
     * the batch count (a member's), or always (the host's: its guard counts
     * the batches, H22) */
    if (st == GZ_OK && any) {
        uint64_t seq = p->psaved.seq;
        int same;
        p->psaved.seq = p->pay.p.seq;
        same = p->have_psaved && !(pflags & ~0xffu) && p->pcfg.role == GZ_CH_SIDE_MEMBER &&
               memcmp(&p->psaved, &p->pay.p, sizeof p->psaved) == 0;
        p->psaved.seq = seq;
        if (!same) {
            st = pay_save_record(c, pflags, out);
            p->psaved = p->pay.p;
            p->have_psaved = 1;
        }
    }
    /* 2. the penalty file, the guard's high, the log lines */
    for (int j = 0; j < GZ_NODE_MAX_CHANNELS && st == GZ_OK; j++) {
        chp_pb_t *b = &p->pb[j];
        chp_chan_t *k = &p->ch[j];
        if (!b->used) continue;
        pb_out(p, j);
        if (b->s3) {
            if (b->revoked_high != GZ_CHE_NONE) k->revoked_high = b->revoked_high;
            /* the room was checked before the call: a bug otherwise */
            if (k->role == GZ_CH_SIDE_MEMBER && b->n_pen &&
                gz_chw_add(k->file, b->s3_n, p->pb_pen[j], b->n_pen) != GZ_CHW_OK)
                return gz_c_bug(c, ENG_CHAN);
        }
        st = log_batch(k, b->flags, &p->out, out);
        /* as the channel engine's own path does: this side's own commitment, signed (test builds) */
        if (st == GZ_OK && (b->flags & (GZ_CHE_REC_S2 | GZ_CHE_REC_COMMIT0)))
            st = log_own_raw(c, k, &p->out.snap, out);
    }
    memset(p->pb, 0, sizeof p->pb);
    p->pb_j1 = NULL;
    /* 3. the sends */
    for (i = 0; i < o->n && st == GZ_OK; i++) {
        const gz_pay_act_t *a = &o->act[i];
        if (a->kind != GZ_PAY_ACT_SEND) continue;
        if (a->ch >= GZ_NODE_MAX_CHANNELS || !p->ch[a->ch].used) return gz_c_bug(c, ENG_CHAN);
        p->tx_wire = &a->w;
        st = send_msg(c, &p->ch[a->ch], &a->w.m, out);
        p->tx_wire = NULL;
    }
    /* 4. the views */
    if (st == GZ_OK) st = pay_views(c, 0, out);
    return st;
}

/* After a payment-engine call on channel k (NULL: none in particular). */
static gz_status_t pay_done(gz_node_t *c, chp_chan_t *k, gz_pay_err_t r, gz_che_err_t ce, const char *what,
                            gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st;
    text_t t;
    if (k && r == GZ_PAY_E_CHANNEL && ce == GZ_CHE_E_FAILED) {
        /* the channel failed (13.3): its status saved with the call's saves */
        chp_pb_t *b = &p->pb[slot_of(p, k)];
        b->used = 1;
        b->snap = k->e.p;
    }
    if ((st = pay_apply(c, out)) != GZ_OK) return st;
    if (r == GZ_PAY_OK) return GZ_OK;
    if (r == GZ_PAY_E_CHANNEL && k) {
        if (ce == GZ_CHE_E_FAILED) return log_line(out, "chan-failed", k, what);
        k->dropped++;
        t_head(&t, "chan-not-taken", k);
        t_str(&t, " what=");
        t_str(&t, what);
        t_str(&t, " err=");
        t_u64(&t, (uint64_t)ce);
        return log_text(out, &t);
    }
    t.n = 0;
    t_str(&t, "pay-not-taken what=");
    t_str(&t, what);
    t_str(&t, " err=");
    t_u64(&t, (uint64_t)r);
    return log_text(out, &t);
}

/* ---- the views (kinds 11 to 13) ---- */

static void hex8(char *dst, const char *prefix, const uint8_t *b)
{
    static const char hx[] = "0123456789abcdef";
    size_t n = 0;
    while (prefix[n]) {
        dst[n] = prefix[n];
        n++;
    }
    for (int i = 0; i < 8; i++) {
        dst[n++] = hx[b[i] >> 4];
        dst[n++] = hx[b[i] & 15];
    }
    dst[n] = 0;
}

typedef struct {
    uint8_t b[2048];
    size_t at;
    int bad;
} vf_t;

static void vput(vf_t *w, uint64_t t, const void *v, size_t n)
{
    if (gz_rec_put(w->b, sizeof w->b, &w->at, t, (const uint8_t *)v, n) != GZ_OK) w->bad = 1;
}
static void vput8(vf_t *w, uint64_t t, uint8_t v) { vput(w, t, &v, 1); }
static void vput16(vf_t *w, uint64_t t, uint16_t v)
{
    uint8_t b[2];
    gz_put_u16(b, v);
    vput(w, t, b, 2);
}
static void vput32(vf_t *w, uint64_t t, uint32_t v)
{
    uint8_t b[4];
    gz_put_u32(b, v);
    vput(w, t, b, 4);
}
static void vput64(vf_t *w, uint64_t t, uint64_t v)
{
    uint8_t b[8];
    gz_put_u64(b, v);
    vput(w, t, b, 8);
}
static size_t cslen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

/* ---- the member's leaving (leave.h; docs/SLICE-3-PLAN.md 7.2, 7.3; piece S3-4) ----
 *
 * The close request and the watch duty of each member channel, from the
 * member's own records, its exit plan and its chain view, never from a host
 * message. The request's two entries are channel_status field 26, saved (the
 * runner carries the action list out in order, and a failed save stops the
 * node) before the command is answered or close_request leaves. Nothing of
 * the duty is saved: it is derived again at every event. */
_Static_assert(GZ_LV_HOLD_NEW == GZ_CHE_HOLD_NEW && GZ_LV_HOLD_RELEASE == GZ_CHE_HOLD_RELEASE, "leave.h's hold is the engine's");
_Static_assert(CHP_LV_OUTS <= GZ_XD_MAX_OUTS && GZ_CH_MAX_HTLC <= GZ_XD_MAX_PAY, "a breach's outputs fit the duty's core");

/* A member's channel past its opening: the only kind that asks, holds or shows anything here. */
static int lv_wired(const chp_chan_t *k)
{
    if (!k->used || !k->active || k->role != GZ_CH_SIDE_MEMBER) return 0;
    return !(k->e.p.own_n == GZ_CHE_NONE || k->e.p.other_n == GZ_CHE_NONE);
}

/* 7.3 rule 3: armed only when the penalty file holds every revocation the journal saved (it is rebuilt from the
 * S3 records, each saved before its message left) and the channel output is watched; a file that is short, or
 * lost an entry at load, is not. */
static int lv_answered(const gz_node_t *c, const chp_chan_t *k)
{
#ifdef GZ_TEST_KINDS
    /* test_pay_live's stand-in channel has its funding output on no chain: it counts as answered unless the
     * test answers the watch itself (test_watch_hand), as the chain view does in a release build */
    if (stand_in_live(c, k) && !c->cfg.test_watch_hand) return 1;
#else
    (void)c;
#endif
    return k->lv_sync ? 1 : 0;
}

static int lv_armed(const gz_node_t *c, const chp_chan_t *k)
{
    if (!k->file || k->full || k->lost || k->lv_t_unarmed) return 0;                    /* RULE-NODE:LV_ARMED_FILE */
    /* and only once the chain view has ANSWERED the channel output's watch in this run: asked for is not
     * answered, and one put off (WATCH_PENDING) or failed is not either (rev421a H-1, rev421b H-1) */
    if (!lv_answered(c, k)) return 0;                                                   /* RULE-NODE:LV_ARMED_ANSWERED */
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++)
        if (k->watch_used[i] && gz_get_u32(k->watched[i] + 32) == k->chan_vout &&
            memcmp(k->watched[i], k->chan_txid, 32) == 0)                                   /* RULE-NODE:CT_ARMED_OUTPUT */
            return 1;
    return 0;                                                                           /* RULE-NODE:LV_ARMED_WATCH */
}

/* The payout that applies to the path's current state (payouts_held and the chain view): the held payout
 * whose input is the factory's funding output, or the output of the deepest tree step confirmed. */
static uint64_t lv_wait_value(const gz_xe_t *x)
{
    uint64_t v = 0;
    int best = -1;
    if (!x->have_held) return 0;
    for (size_t j = 0; j < x->held.n && j < GZ_XE_MAX_HELD; j++) {
        const gz_xe_held_payout_t *h = &x->held.p[j];
        int depth = -1;
        if (h->spent.vout == x->plan.funding.vout && memcmp(h->spent.txid, x->plan.funding.txid, 32) == 0) depth = 0;
        for (size_t i = 0; i < x->plan.n_steps && i < GZ_XE_MAX_STEPS; i++) {
            uint16_t nd = x->plan.step[i].node;
            if (nd >= GZ_XE_MAX_NODES || memcmp(x->plan.node[nd].txid, h->spent.txid, 32) != 0) continue;
            if (gz_xe_step_state(x, i) >= GZ_XE_ST_CONFIRMED) depth = (int)i + 1;
        }
        if (depth > best) {                                                             /* RULE-NODE:LV_PAYOUT_APPLIES */
            best = depth;
            v = h->own_amount;
        }
    }
    return v;
}

static int lv_out_row(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t i = 0; i < k->lv_n_out; i++)
        if (gz_get_u32(k->lv_out[i].op + 32) == vout && memcmp(k->lv_out[i].op, txid, 32) == 0) return (int)i;
    return -1;
}

static int lv_watched(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) {
        if (!k->watch_used[i] || gz_get_u32(k->watched[i] + 32) != vout) continue;
        if (memcmp(k->watched[i], txid, 32) == 0) return 1;
    }
    return 0;
}

/* On a breach: the revoked commitment's outputs a penalty of the file spends (7.3 rule 4). An output is
 * listed only when the chain view holds it: watched, or reported spent. One not listed is missing, never
 * spent. The to_remote and the anchors carry no penalty and are left out. n_pay is the file's count of
 * payment ladders, never the chain's. */
static void lv_breach_outs(chp_t *p, const chp_chan_t *k, gz_lv_facts_t *f)
{
    const gz_chw_entry_t *e = gz_chw_find(k->file, k->lv.sp_txid);
    uint8_t pay[GZ_CH_MAX_HTLC];
    uint32_t n_pay = 0;
    size_t n = 0;
    f->outs = p->lv_outs;
    if (!e) return;
    for (int pass = 0; pass < 2; pass++) {   /* payment outputs first: a second stage takes its payment's index */
        for (uint32_t j = e->first; j < e->first + e->count && j < k->file->n_pen; j++) {
            const gz_chw_pen_t *q = &k->file->pen[j];
            gz_xd_out_t o;
            uint32_t pi = 0;
            int row, dup = 0;
            if ((pass == 0) != (q->target != 2)) continue;
            memset(&o, 0, sizeof o);
            if (q->target == 0) {
                o.role = GZ_XD_ROLE_TO_LOCAL;
            } else {
                while (pi < n_pay && pay[pi] != q->htlc) pi++;
                if (pi == n_pay) {
                    if (q->target == 2 || n_pay >= GZ_CH_MAX_HTLC) continue;
                    pay[n_pay++] = q->htlc;                                             /* RULE-NODE:LV_N_PAY_FROM_FILE */
                }
                o.role = q->target == 1 ? GZ_XD_ROLE_PAYMENT : GZ_XD_ROLE_SECOND_STAGE;
                o.pay_index = pi;
            }
            for (size_t i = 0; i < n; i++)
                if (p->lv_outs[i].role == o.role && p->lv_outs[i].pay_index == o.pay_index) dup = 1;   /* a ladder's rungs */
            if (dup || n >= CHP_LV_OUTS) continue;
            row = lv_out_row(k, q->prev_txid, q->prev_vout);
            if (row < 0 && !lv_watched(k, q->prev_txid, q->prev_vout)) continue;        /* RULE-NODE:LV_MISSING_NOT_SPENT */
            if (row >= 0) {
                o.by = k->lv_out[row].by;
                o.depth = k->lv_out[row].conf;
            }
            p->lv_outs[n++] = o;
        }
    }
    f->n_outs = n;
    f->n_pay = n_pay;
}

static int breach_at(const chp_chan_t *k, const uint8_t txid[32]);

/* The spender held is a revoked commitment the channel still answers (channel.md 10.3b): one of its breaches
 * recorded, given up only when another spender of the channel output is CHP_BURY deep (breach_final). */
static int lv_breach_held(const chp_chan_t *k)
{
    return k->lv.sp == GZ_LV_SP_HOST_REVOKED && breach_at(k, k->lv.sp_txid) >= 0;
}

/* The breaches answered and the spender held say the same (channel.md 10.3b): while the channel answers a
 * breach, the spender held is one of them. It is not after a start from a journal whose latest chan_spend names
 * breaches (field 11) and no such spender (written before field 10 existed), and when a revoked commitment was
 * named, unconfirmed, while an earlier confirmed spender stood (gz_lv_spent: the first answer stands). Then the
 * oldest breach answered is the spender held, and a revoked commitment was seen: no credit from that moment. */
static void lv_follow_breach(chp_chan_t *k)
{
    if (k->role != GZ_CH_SIDE_MEMBER || !k->n_breach || lv_breach_held(k)) return;      /* RULE-NODE:LV_FOLLOWS_BREACH */
    gz_lv_breach(&k->lv, k->breach[0]);
    k->lv_n_out = 0;
}

/* The member's own facts about channel k, now (7.2 rule 4, 7.3 rule 1). */
static void lv_facts(gz_node_t *c, chp_chan_t *k, gz_lv_facts_t *f)
{
    const gz_che_persist_t *s = &k->e.p;
    gz_xe_t *x = gz_xs_find(c, k->scope);
    memset(f, 0, sizeof *f);
    f->tip = c->tip;
    f->now_ms = c->ports.clock.now_ms(c->ports.clock.ctx);
    f->A = PAY_A;
    f->B = PAY_B;
    f->M_host = PAY_M_HOST;
    if (x && x->have_plan && !x->plan.host && x->plan.n_steps > 0 && x->plan.n_steps < 256u) {
        /* its own exit plan: E, its path's tree steps, its constants; what is left to confirm; the payout */
        f->have_plan = 1;
        f->end_height = x->plan.end_height;
        f->n_tree = (uint8_t)x->plan.n_steps;
        if (x->plan.c.A) f->A = x->plan.c.A;
        if (x->plan.c.B) f->B = x->plan.c.B;
        if (x->plan.c.M_host) f->M_host = x->plan.c.M_host;
        f->n_missing = 1;   /* its own commitment */
        for (size_t i = 0; i < x->plan.n_steps; i++)
            if (gz_xe_step_state(x, i) < GZ_XE_ST_CONFIRMED) f->n_missing++;
        f->wait_value = lv_wait_value(x);
        f->factory_ended = (uint8_t)(x->ended ? 1 : 0);
    }
#ifdef GZ_TEST_KINDS
    if (!f->have_plan && stand_in_live(c, k)) {
        /* test_pay_live's stand-in channel has no plan: one whose host_force_by is PAY_TEST_FORCE_BY, as the
         * payment engine's stop dates (pay_chan), at the deepest path the program accepts */
        f->have_plan = 1;
        f->n_tree = (uint8_t)(PAY_N - 1u);
        f->end_height = PAY_TEST_FORCE_BY + (PAY_B - 1u) + PAY_N * PAY_A + PAY_M_HOST;
        f->n_missing = PAY_N;
    }
    if (f->have_plan && k->lv_t_end) f->end_height = k->lv_t_end;
    if (k->lv_t_wait) f->wait_value = k->lv_t_wait;
    f->towers = k->lv_t_towers;
    f->n_towers = k->lv_t_n_towers;
#endif
    if (k->active) {
        if (s->own_n != GZ_CHE_NONE) {
            f->own_sat = s->own_state.member_balance;
            f->own_htlcs = s->own_state.n_htlcs;
        }
        if (s->other_n != GZ_CHE_NONE) {
            f->host_sat = s->other_state.member_balance;
            f->host_htlcs = s->other_state.n_htlcs;
        }
        f->pending = (uint8_t)(s->n_upd > 0 || s->waiting_revoke);
        f->failed = s->failed;
        f->interval = k->e.cfg.base.claim_delay > f->B + f->A + PAY_M ? k->e.cfg.base.claim_delay - f->B - f->A - PAY_M : 0;
    }
    /* a restored wallet's channels, but one opened since (gz_chp_opened_since's epoch, and no state from before the restore):
     * its commitment is the newest one, and it is credited as any other (exit.md 6.7, payment.md PM-4a) */
    f->restored = (uint8_t)((c->restored || c->np.restores_loaded > 0) &&
                            (k->from_backup || k->key_epoch != c->np.epoch));   /* RULE-NODE:LV_RESTORED_CHANNEL */
    f->close_held = (uint8_t)(gz_cl_holds_open(c, k->scope) ? 1 : 0);
    f->live = (uint8_t)(k->have_link ? 1 : 0);                                          /* RULE-NODE:LV_LIVE_IS_LINK */
    f->armed = (uint8_t)lv_armed(c, k);
    f->on_chain = (uint8_t)(k->on_chain ? 1 : 0);
    f->bury = CHP_BURY;   /* the depth the channel part's watches are kept to: never below B */
    f->breach_held = (uint8_t)lv_breach_held(k);                                        /* RULE-NODE:LV_BREACH_HELD */
    if (k->lv.sp == GZ_LV_SP_HOST_REVOKED) lv_breach_outs(P(c), k, f);
}

/* The engine's hold for channel k (channel_engine.h GZ_CHE_HOLD_*), asked before every step. */
static uint8_t lv_hold(gz_node_t *c, chp_chan_t *k)
{
    gz_lv_facts_t f;
    if (!lv_wired(k)) return 0;
    lv_facts(c, k, &f);
    return (uint8_t)gz_lv_hold(&k->lv, &f, NULL);
}

/* The funding output's spender, as the member's records name it (7.2 rule 5). */
static void lv_funding_spent(gz_node_t *c, chp_chan_t *k, uint8_t what, const gz_chain_event_t *ce)
{
    gz_lv_spender_t by = GZ_LV_SP_OTHER;
    gz_lv_facts_t f;
    gz_xe_t *x = gz_xs_find(c, k->scope);
    uint8_t was[32], was_sp;
    if (what == GZ_CHW_BREACH) by = GZ_LV_SP_HOST_REVOKED;                              /* RULE-NODE:LV_CLASS_REVOKED */
    else if (what == GZ_CHW_CLOSE_HOST)
        by = memcmp(ce->txid, k->e.p.other_txid, 32) == 0 ? GZ_LV_SP_HOST_CURRENT : GZ_LV_SP_HOST_PREVIOUS;
    else if (what == GZ_CHW_CLOSE_OWN) by = GZ_LV_SP_OWN;
    else if (x && x->have_held)
        for (size_t j = 0; j < x->held.n && j < GZ_XE_MAX_HELD; j++)
            if (x->held.p[j].spent.vout == k->chan_vout && memcmp(x->held.p[j].spent.txid, k->chan_txid, 32) == 0 &&
                memcmp(x->held.p[j].txid, ce->txid, 32) == 0)
                by = GZ_LV_SP_PAYOUT;                                                   /* RULE-NODE:LV_CLASS_PAYOUT */
    memcpy(was, k->lv.sp_txid, 32);
    was_sp = k->lv.sp;
    k->lv_reported = 1;
    k->lv_sync = 1;   /* a spend report is the view's answer for the watch */
    lv_facts(c, k, &f);
    (void)gz_lv_spent(&k->lv, &f, by, ce->confirmations, ce->txid);
    /* the breach's rows belong to one spender: dropped only when the spender held has changed, never for a
     * second "answer" that did not displace it (rev421a L-1) */
    if (was_sp == GZ_LV_SP_NONE || k->lv.sp == GZ_LV_SP_NONE || memcmp(k->lv.sp_txid, was, 32) != 0) k->lv_n_out = 0;   /* RULE-NODE:LV_ROWS_ONE_SPENDER */
}

/* The durable part of the leaving state saved when it differs from what the journal holds: one chan_spend
 * record, with no spend in it (7.3; fix round 1). */
static gz_status_t lv_save_if_changed(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    if (k->role != GZ_CH_SIDE_MEMBER || !gz_lv_saved_differs(&k->lv, &k->lv_saved)) return GZ_OK;
    P(c)->spend_np = 0;
    return save_spend(c, k, NULL, 0, out);                                              /* RULE-NODE:LV_SPENDER_SAVE_FIRST */
}

/* A report on an output of the revoked commitment (or of its HTLC transaction) that a penalty of the file
 * spends: who spent it and how deep, kept for the duty. spent 0: unspent again. */
static void lv_out_spent(chp_chan_t *k, const gz_chain_event_t *ce, int spent)
{
    const gz_chw_entry_t *e;
    uint8_t by = GZ_XD_BY_UNKNOWN;
    int known = 0, row;
    if (k->lv.sp != GZ_LV_SP_HOST_REVOKED || !(e = gz_chw_find(k->file, k->lv.sp_txid))) return;
    for (uint32_t j = e->first; j < e->first + e->count && j < k->file->n_pen; j++) {
        const gz_chw_pen_t *q = &k->file->pen[j];
        if (q->prev_vout != ce->outpoint.vout || memcmp(q->prev_txid, ce->outpoint.txid, 32) != 0) continue;
        known = 1;
        if (memcmp(q->txid, ce->txid, 32) == 0) by = GZ_XD_BY_OUR_PENALTY;              /* RULE-NODE:LV_OUT_OUR_PENALTY */
        if (q->target != 1) continue;
        for (uint32_t i = e->first; i < e->first + e->count && i < k->file->n_pen; i++)
            if (k->file->pen[i].target == 2 && k->file->pen[i].htlc == q->htlc &&
                memcmp(k->file->pen[i].prev_txid, ce->txid, 32) == 0 && by == GZ_XD_BY_UNKNOWN)
                by = GZ_XD_BY_HOST_HTLC;                                                /* RULE-NODE:LV_OUT_HOST_HTLC */
    }
    if (!known) return;
    row = lv_out_row(k, ce->outpoint.txid, ce->outpoint.vout);
    if (row < 0) {
        if (k->lv_n_out >= CHP_LV_OUTS) return;
        row = (int)k->lv_n_out++;
        memcpy(k->lv_out[row].op, ce->outpoint.txid, 32);
        gz_put_u32(k->lv_out[row].op + 32, ce->outpoint.vout);
    }
    k->lv_out[row].by = spent ? by : GZ_XD_BY_NONE;
    k->lv_out[row].conf = spent ? ce->confirmations : 0;                                /* RULE-NODE:LV_OUT_DEPTH_NOW */
}

/* A spender left the chain and the mempools (a reorganisation): the output is unspent again. Not so for a
 * revoked spender the channel still answers: its penalties go on, and so do the breach and its date (channel.md
 * 10.3b; gz_lv_spent). */
static gz_status_t lv_unspent(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_lv_facts_t f;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER) continue;
        if (ce->outpoint.vout == k->chan_vout && memcmp(ce->outpoint.txid, k->chan_txid, 32) == 0) {   /* RULE-NODE:CT_UNSPENT_OUTPUT */
            /* only the spender held: a late report on an earlier one does not clear a newer one (rev421b L-2) */
            if (k->lv.sp == GZ_LV_SP_NONE || memcmp(ce->txid, k->lv.sp_txid, 32) != 0) continue;   /* RULE-NODE:LV_UNSPENT_NAMES_SPENDER */
            lv_facts(c, k, &f);
            (void)gz_lv_spent(&k->lv, &f, GZ_LV_SP_NONE, 0, NULL);                      /* RULE-NODE:LV_UNSPENT_AGAIN */
            if (k->lv.sp == GZ_LV_SP_NONE) k->lv_n_out = 0;   /* a breach still answered stands, its rows with it */
            st = lv_save_if_changed(c, k, out);
        } else {
            lv_out_spent(k, ce, 0);
        }
    }
    return st;
}

/* The chain view's word on the watch of a channel output itself (action.h, WATCHES): WATCH_SYNCED is its
 * first answer of this run (what it found was reported just before); WATCH_PENDING and WATCH_FAILED say it has
 * none. Until the answer, and while there is none, the watch is not armed: no credit (7.3 rule 3). A spender
 * the journal held that the view, asked afresh, did not report is no longer one (a reorganisation while the
 * wallet was away): the duty is back; a breach once seen still holds every credit (leave.h). A revoked spender
 * the channel still answers (resume_breaches armed it from the journal before the view spoke) is not cleared by
 * that silence: only another spender CHP_BURY deep gives a breach up (channel.md 10.3b). */
static gz_status_t lv_watch_word(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    if (ce->is_tx) return GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_lv_facts_t f;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || ce->outpoint.vout != k->chan_vout ||
            memcmp(ce->outpoint.txid, k->chan_txid, 32) != 0)                               /* RULE-NODE:CT_WORD_OUTPUT */
            continue;
        if (ce->kind != GZ_CHAIN_WATCH_SYNCED) {
            k->lv_sync = 0;                                                             /* RULE-NODE:LV_PUT_OFF_NOT_ARMED */
            continue;
        }
        if (!k->lv_reported && k->lv.sp != GZ_LV_SP_NONE) {
            lv_facts(c, k, &f);
            (void)gz_lv_spent(&k->lv, &f, GZ_LV_SP_NONE, 0, NULL);                      /* RULE-NODE:LV_SYNCED_UNSPENT */
            if (k->lv.sp == GZ_LV_SP_NONE) k->lv_n_out = 0;   /* a breach still answered stands, its rows with it */
            st = lv_save_if_changed(c, k, out);
        }
        k->lv_sync = 1;                                                                 /* RULE-NODE:LV_SYNCED_ARMS */
    }
    return st;
}

static void lv_view_put(vf_t *w, const gz_lv_view_t *v)
{
    vput8(w, GZ_VCH_CLOSE_MAY_ASK, v->may_ask);
    if (!v->may_ask) vput8(w, GZ_VCH_CLOSE_ASK_WHY, v->ask_why);
    if (v->ask_by) vput32(w, GZ_VCH_CLOSE_ASK_BY, v->ask_by);
    vput8(w, GZ_VCH_CLOSE_REQUEST, v->request);
    if (v->t_req) vput32(w, GZ_VCH_CLOSE_T_REQ, v->t_req);
    if (v->t_sent) vput32(w, GZ_VCH_CLOSE_T_SENT, v->t_sent);
    if (v->answer_due) vput32(w, GZ_VCH_CLOSE_DUE, v->answer_due);
    if (v->ended_how) vput8(w, GZ_VCH_CLOSE_ENDED_HOW, v->ended_how);
    vput8(w, GZ_VCH_CLOSE_UNANSWERED, v->offer.raised);
    if (v->offer.raised) {
        if (v->offer.leave_now) vput64(w, GZ_VCH_CLOSE_LEAVE_NOW_SAT, v->offer.leave_value);
        if (v->offer.wait) vput64(w, GZ_VCH_CLOSE_WAIT_SAT, v->offer.wait_value);
        vput8(w, GZ_VCH_CLOSE_MAY_ANSWER, v->offer.may_answer);
    }
    if (v->end_height) vput32(w, GZ_VCH_END_HEIGHT, v->end_height);
    if (!v->duty_known) {   /* the duty's core refused its input: no date is dropped on it; the person is told */
        vput8(w, GZ_VCH_ESCALATE, 1);                                                   /* RULE-NODE:LV_VIEW_UNKNOWN_ESCALATES */
        return;
    }
    vput8(w, GZ_VCH_DRAINED, v->duty.drained);
    if (v->duty.penalty_duty && v->duty.watch_by) vput32(w, GZ_VCH_WATCH_BY, v->duty.watch_by);   /* RULE-NODE:LV_VIEW_NO_DATE */
    vput8(w, GZ_VCH_NOT_OWED, v->duty.not_owed);
    vput64(w, GZ_VCH_PAYOUT_AT_E, v->duty.payout_at_e);
    vput8(w, GZ_VCH_BREACH, v->duty.breach);
    vput8(w, GZ_VCH_ESCALATE, v->duty.escalate);
    if (v->duty.missing) vput32(w, GZ_VCH_MISSING, v->duty.missing);
}

/* Row 234: channel k's balance may be shown: bound, not on chain, and every
 * automatic spend of it recorded. */
static int balance_shown(const chp_chan_t *k)
{
    if (!GZ_CH_RULE(GZ_CH_RULE_BALANCE)) return k->active;
    return k->active && !k->on_chain && k->spends_unrecorded == 0;
}

static gz_status_t view_channel(gz_node_t *c, chp_chan_t *k, int force, gz_action_list_t *out)
{
    chp_t *p = P(c);
    vf_t w = {{0}, 0, 0};
    int i = slot_of(p, k);
    if (!k->view_id[0]) {
        uint8_t n[32];
        chp_name(k, n);
        hex8(k->view_id, "ch_", n);
    }
    vput8(&w, GZ_VCH_ROLE, k->role == GZ_CH_SIDE_HOST ? 1 : 0);
    vput8(&w, GZ_VCH_ACTIVE, (uint8_t)(k->active ? 1 : 0));
    if (balance_shown(k) && paid_slot(p, k)) {
        uint64_t send = 0, recv = 0;
        gz_pay_amounts(&p->pay, (uint32_t)i, &send, &recv);
        vput64(&w, GZ_VCH_CAN_SEND, send);
        vput64(&w, GZ_VCH_CAN_RECEIVE, recv);
    }
    vput8(&w, GZ_VCH_PEER_ONLINE, (uint8_t)(k->have_link ? 1 : 0));
    vput8(&w, GZ_VCH_ON_CHAIN, (uint8_t)(k->on_chain ? 1 : 0));
    vput32(&w, GZ_VCH_SPENDS, k->spends);
    vput8(&w, GZ_VCH_LIVE, (uint8_t)(paid_slot(p, k) && p->pcfg.ch[i].design2 && k->e.cfg.gate_passed ? 1 : 0));
    if (paid_slot(p, k) && (p->pay.p.h22_stale & ((1u << i) | GZ_PAY_H22_RECORDS))) vput8(&w, GZ_VCH_HOST_RESTORE, 1);
    if (lv_wired(k)) {
        gz_lv_facts_t f;
        gz_lv_view_t v;
        lv_facts(c, k, &f);
        gz_lv_view(&k->lv, &f, &v);
        lv_view_put(&w, &v);
    }
    if (k->role == GZ_CH_SIDE_MEMBER) {
        const char *fid = gz_api_local_id(c, k->scope);
        const uint8_t state = gz_chp_state(c, k);
        vput8(&w, GZ_VCH_STATE, state);
        if (fid && fid[0]) vput(&w, GZ_VCH_FACTORY_ID, fid, cslen(fid));
        if (balance_shown(k) && state != GZ_CST_RESTORED) vput64(&w, GZ_VCH_BALANCE, gz_pay_balance(&k->e));   /* RULE-NODE:BALANCE_NOT_RESTORED */
    }
    if (w.bad) return gz_c_bug(c, ENG_CHAN);
    return gz_view_emit(c, GZ_VIEW_CHANNEL, k->view_id, w.b, w.at, 0, &k->view_last, force, out);
}

/* The payment records to show: the running engine's, or, with none running in this start, the ones the journal holds
 * (as gz_chp_il_holds reads them): a payment made is shown however the start went. NULL: none. */
static const gz_pay_persist_t *pay_shown(const chp_t *p)
{
    return p->pay_ready ? &p->pay.p : p->have_psnap ? &p->psnap : NULL;
}

/* 1 if channel slot `ch` runs in the payment engine: what is under way on it is followed. */
static int pay_followed(const chp_t *p, uint32_t ch)
{
    return ch < GZ_NODE_MAX_CHANNELS && p->ch[ch].used && paid_slot(p, &p->ch[ch]);
}

/* A payment's last saved state, with no engine to say more. */
static void saved_sent(const gz_pay_outp_t *o, gz_pay_view_t *v)
{
    memset(v, 0, sizeof *v);
    v->state = o->state == GZ_PAY_OUT_DONE ? GZ_PAY_ST_DONE : o->state == GZ_PAY_OUT_FAILED ? GZ_PAY_ST_FAILED : GZ_PAY_ST_PENDING;
    v->why = o->why;
    v->fail_code = o->fail_code;
    if (v->state == GZ_PAY_ST_PENDING) v->back_by = o->h_in;
}

/* The same of an invoice: 0, nobody has paid it. A payment that reached it and is not known to have gone back is pending. */
static void saved_received(const gz_pay_persist_t *s, const gz_pay_inv_t *inv, gz_pay_view_t *v)
{
    memset(v, 0, sizeof *v);
    if (inv->state == GZ_PAY_INV_PAID) v->state = GZ_PAY_ST_DONE;
    for (uint32_t i = 0; i < GZ_PAY_MAX_IN && !v->state; i++)
        if (s->in[i].used && s->in[i].ch == inv->ch && s->in[i].state != GZ_PAY_IN_FAILING &&
            memcmp(s->in[i].hash, inv->hash, 32) == 0)
            v->state = GZ_PAY_ST_PENDING;
    if (!v->state && inv->state == GZ_PAY_INV_HELD) v->state = GZ_PAY_ST_PENDING;
    if (!v->state && inv->fails) {
        v->state = GZ_PAY_ST_FAILED;
        v->fail_code = inv->last_fail;
    }
}

static gz_status_t view_payment(gz_node_t *c, uint32_t j, int force, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_pay_outp_t *o = &pay_shown(p)->outp[j];
    chp_pview_t *pv = &p->pv_out[j];
    vf_t w = {{0}, 0, 0};
    gz_pay_view_t v;
    if (!p->pay_ready) saved_sent(o, &v);
    else if (gz_pay_view_sent(&p->pay, o->request_id, &v) != GZ_PAY_OK) return GZ_OK;
    hex8(pv->id, "pay_", o->request_id);
    vput8(&w, GZ_VPY_STATE, v.state);
    vput64(&w, GZ_VPY_AMOUNT, o->amt_out_msat / 1000u);
    vput64(&w, GZ_VPY_TAKEN, o->amt_in);
    if (v.back_by) vput32(&w, GZ_VPY_BACK_BY, v.back_by);
    if (v.may_need_chain) vput8(&w, GZ_VPY_MAY_NEED_CHAIN, 1);
    if (v.state == GZ_PAY_ST_FAILED) {
        vput8(&w, GZ_VPY_WHY, v.why);
        if (v.fail_code) vput16(&w, GZ_VPY_FAIL_CODE, v.fail_code);
    }
    vput(&w, GZ_VPY_HASH, o->hash, 32);
    if (o->ch < GZ_NODE_MAX_CHANNELS && p->ch[o->ch].view_id[0])
        vput(&w, GZ_VPY_CHANNEL, p->ch[o->ch].view_id, cslen(p->ch[o->ch].view_id));
    if (!pay_followed(p, o->ch)) vput8(&w, GZ_VPY_AS_SAVED, 1);
    if (w.bad) return gz_c_bug(c, ENG_CHAN);
    return gz_view_emit(c, GZ_VIEW_PAYMENT, pv->id, w.b, w.at, 0, &pv->last, force, out);
}

static gz_status_t view_invoice(gz_node_t *c, uint32_t j, int force, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_pay_inv_t *inv = &pay_shown(p)->inv[j];
    chp_pview_t *pv = &p->pv_inv[j];
    vf_t w = {{0}, 0, 0};
    gz_pay_view_t v;
    char was[sizeof pv->id];
    memcpy(was, pv->id, sizeof was);
    hex8(pv->id, "inv_", inv->hash);
    if (was[0] && memcmp(was, pv->id, sizeof was) != 0) {
        /* the slot's earlier invoice, its slot taken by this one (pay_payee.c
         * inv_slot): its object withdrawn, so the program's view stays
         * bounded (GZP_VIEW_MAX) however many invoices are issued */
        uint64_t gone_last = 0;
        gz_status_t st = gz_view_emit(c, GZ_VIEW_INVOICE, was, NULL, 0, 1, &gone_last, 1, out);
        if (st != GZ_OK) return st;
        pv->last = 0;
    }
    /* with no engine for its channel its payment is not looked for there: an empty engine holds none, and would make
     * one under way read as failed, or as never come */
    if (!pay_followed(p, inv->ch)) saved_received(pay_shown(p), inv, &v);
    else if (gz_pay_view_received(&p->pay, inv->hash, &v) != GZ_PAY_OK) memset(&v, 0, sizeof v);
    vput8(&w, GZ_VIN_STATE, v.state);
    vput64(&w, GZ_VIN_AMOUNT, inv->amount_msat / 1000u);
    vput64(&w, GZ_VIN_EXPIRES, inv->expires_at);
    if (p->inv_s[j][0]) vput(&w, GZ_VIN_INVOICE, p->inv_s[j], cslen(p->inv_s[j]));
    if (v.back_by) vput32(&w, GZ_VIN_BACK_BY, v.back_by);
    if (v.may_need_chain) vput8(&w, GZ_VIN_MAY_NEED_CHAIN, 1);
    if (v.fail_code) vput16(&w, GZ_VIN_FAIL_CODE, v.fail_code);
    vput(&w, GZ_VIN_HASH, inv->hash, 32);
    if (inv->ch < GZ_NODE_MAX_CHANNELS && p->ch[inv->ch].view_id[0])
        vput(&w, GZ_VIN_CHANNEL, p->ch[inv->ch].view_id, cslen(p->ch[inv->ch].view_id));
    if (!pay_followed(p, inv->ch)) vput8(&w, GZ_VIN_AS_SAVED, 1);
    if (w.bad) return gz_c_bug(c, ENG_CHAN);
    return gz_view_emit(c, GZ_VIEW_INVOICE, pv->id, w.b, w.at, 0, &pv->last, force, out);
}

/* Every channel, payment and invoice object that changed (all, `force`: at
 * a start, node rule 7). Only with the payment part on. */
static gz_status_t pay_views(gz_node_t *c, int force, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    uint32_t j;
    if (!p->pay_on) return GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++)
        if (p->ch[i].used) st = view_channel(c, &p->ch[i], force, out);
    if (!pay_shown(p)) return st;
    for (j = 0; j < GZ_PAY_MAX_OUTP && st == GZ_OK; j++)
        if (pay_shown(p)->outp[j].used) st = view_payment(c, j, force, out);
    for (j = 0; j < GZ_PAY_MAX_INV && st == GZ_OK; j++)
        if (pay_shown(p)->inv[j].used) st = view_invoice(c, j, force, out);
    return st;
}

/* After a step of this part or of the funding engine, whose guard opens and shuts payments: each channel's object
 * again if it changed, so that what it is (GZ_VCH_STATE) is never an older step's. */
gz_status_t gz_chp_views(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    if (!c->chp_on || !P(c)->pay_on || !c->resumed[ENG_CHAN]) return GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++)
        if (P(c)->ch[i].used) st = view_channel(c, &P(c)->ch[i], 0, out);
    return st;
}

/* The invoice string of invoice slot j, signed by the node key through the
 * port (the signer checks it against the key's row: keys.md 12.1). */
static void sign_invoice(gz_node_t *c, uint32_t j)
{
    chp_t *p = P(c);
    const gz_chan_port_t *port = c->cfg.chan;
    const gz_pay_inv_t *r = &p->pay.p.inv[j];
    const gz_pay_chan_t *cc;
    gz_pay_invoice_t inv;
    p->inv_s[j][0] = 0;
    if (!r->used || r->ch >= GZ_NODE_MAX_CHANNELS || !paid_slot(p, &p->ch[r->ch])) return;
    cc = &p->pay.cfg.ch[r->ch];
    memset(&inv, 0, sizeof inv);
    memcpy(inv.hash, r->hash, 32);
    memcpy(inv.secret, r->secret, 32);
    inv.has_secret = 1;
    inv.amount_msat = r->amount_msat;
    inv.c = r->c;
    inv.expires_at = r->expires_at;
    memcpy(inv.payee_id, cc->node_id, 33);
    memcpy(inv.host_id, cc->host_id, 33);
    inv.scid = cc->alias;
    inv.fee_base_msat = cc->fee_base_msat;
    inv.fee_ppm = cc->fee_ppm;
    inv.cltv_expiry_delta = cc->fwd_delta;
    if (port->invoice(port->ctx, p->ch[r->ch].scope, p->ch[r->ch].c, &inv, p->inv_s[j], sizeof p->inv_s[j]) != 0) p->inv_s[j][0] = 0;
    p->inv_s[j][sizeof p->inv_s[j] - 1] = 0;
    wipe(&inv, sizeof inv);
}

/* ---- row 234: the automatic spends, recorded before they are made ---- */

/* chan_spend {2 channel id, 4 spends (u32, the count after it), 6 on chain
 * (u8), 8 the txids broadcast (32 each), 9 (odd: B0-10, row 239) each
 * penalty judged, GZ_CHP_SPEND_ITEM bytes: txid, the outpoint it spends
 * (txid, u32 vout), what it pays the member, its fee, its input's value, the
 * fee cap, the verdict (u8 GZ_FC_*; a GZ_FC_ASK one is not in field 8); 11
 * (odd: channel.md 10.3b) the breaches answered after this step, the revoked
 * commitments' txids, 32 each, oldest first, at most CHP_BREACHES; absent:
 * none}. The latest record of a channel says which breaches a start arms
 * again (resume_breaches). The activity ledger writes one entry per item
 * (core/node/activity.c). */
static gz_status_t save_spend(gz_node_t *c, chp_chan_t *k, const uint8_t *txids, uint32_t n, gz_action_list_t *out)
{
    chp_t *p = P(c);
    uint8_t *b = p->rec, u32[4], u8 = (uint8_t)(k->on_chain ? 1 : 0), *it = p->spend_items;
    uint64_t cap = gz_fc_cap(c->cfg.auto_fee_cap_sat);
    size_t at = 0, ni = 0;
    gz_status_t st;
    gz_put_u32(u32, k->spends);
    st = gz_rec_put(b, CHP_REC_MAX, &at, 2, k->channel_id, 32);
    if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, 4, u32, 4);
    if (st == GZ_OK) st = gz_rec_put(b, CHP_REC_MAX, &at, 6, &u8, 1);
    if (st == GZ_OK && n) st = gz_rec_put(b, CHP_REC_MAX, &at, 8, txids, (size_t)n * 32u);
    for (uint32_t j = 0; j < p->spend_np && j < GZ_CHW_MAX_ACT; j++) {
        const gz_chw_pen_t *q = &k->file->pen[p->spend_pen[j]];
        uint8_t *x = it + ni;
        memcpy(x, q->txid, 32);
        memcpy(x + 32, q->prev_txid, 32);
        gz_put_u32(x + 64, q->prev_vout);
        gz_put_u64(x + 68, q->out_value);
        gz_put_u64(x + 76, q->fee);
        gz_put_u64(x + 84, q->in_value);
        gz_put_u64(x + 92, cap);
        x[100] = p->spend_verdict[j];
        ni += GZ_CHP_SPEND_ITEM;
    }
    if (st == GZ_OK && ni) st = gz_rec_put(b, CHP_REC_MAX, &at, 9, it, ni);
    /* S3-4, fix round 1 (rev421a H-1, rev421b H-1): what spent the channel output, as the member's records name
     * it, its txid and block height, and "a revoked commitment was seen": durable in the step that first learns
     * it, ahead of everything that step sends, and given back at a start (load_spend) */
    if (st == GZ_OK && k->role == GZ_CH_SIDE_MEMBER) {
        gz_lv_saved_t sv;
        uint8_t raw[GZ_LV_SAVED_LEN];
        gz_lv_saved(&k->lv, &sv);
        st = gz_rec_put(b, CHP_REC_MAX, &at, 10, raw, gz_lv_saved_encode(&sv, raw));     /* RULE-NODE:LV_SPENDER_SAVED */
        if (st == GZ_OK) k->lv_saved = sv;
    }
    if (st == GZ_OK && k->n_breach) st = gz_rec_put(b, CHP_REC_MAX, &at, CHP_SPEND_BREACHES, &k->breach[0][0], (size_t)k->n_breach * 32u);
    return st == GZ_OK ? save_rec(out, CHP_REC_SPEND, b, at) : st;
}

static gz_status_t load_spend(gz_node_t *c, const gz_record_t *rec)
{
    chp_chan_t *k;
    gz_bytes_t v;
    if (!fix(rec->bytes, 2, 32, &v) || !(k = find_id(P(c), v.data))) return GZ_ERR_CORRUPT;
    if (!fix(rec->bytes, 4, 4, &v)) return GZ_ERR_CORRUPT;
    k->spends = gz_get_u32(v.data);
    if (!fix(rec->bytes, 6, 1, &v) || v.data[0] > 1) return GZ_ERR_CORRUPT;
    if (v.data[0]) k->on_chain = 1;
    /* field 10 (S3-4, fix round 1): the spender as last saved; the latest record stands. Restored here, at the
     * load, before the node takes any event: no payment can be offered or taken ahead of it */
    {
        int has = gz_rec_find(rec->bytes, 10, &v);
        gz_lv_saved_t sv;
        if (has < 0) return GZ_ERR_CORRUPT;
        if (has) {
            if (k->role != GZ_CH_SIDE_MEMBER || !gz_lv_saved_decode(v.data, v.len, &sv)) return GZ_ERR_CORRUPT;
            if (k->lv_saved.breach_seen && !sv.breach_seen) return GZ_ERR_CORRUPT;       /* RULE-NODE:LV_BREACH_STAYS */
            k->lv_saved = sv;
            gz_lv_restore(&k->lv, &sv);                                                  /* RULE-NODE:LV_SPENDER_RESTORED */
        }
    }
    /* field 11 (channel.md 10.3b): the breaches answered after that step; the latest record stands, and one
     * without the field names none (also every record written before the field existed) */
    k->n_breach = 0;
    if (gz_rec_find(rec->bytes, CHP_SPEND_BREACHES, &v) == 1) {
        if (k->role != GZ_CH_SIDE_MEMBER || v.len == 0 || v.len % 32u != 0 || v.len > CHP_BREACHES * 32u)
            return GZ_ERR_CORRUPT;
        k->n_breach = (uint32_t)(v.len / 32u);
        memcpy(k->breach, v.data, v.len);
    }
    return GZ_OK;
}

/* ---- the payment-engine paths of the channel events ---- */

static void pay_link(chp_t *p, chp_chan_t *k)
{
    if (paid_slot(p, k)) p->pay.cfg.ch[slot_of(p, k)].connected = (uint8_t)(linked(k) ? 1 : 0);
}

/* A message of channel k, decoded into p->wire. */
static gz_status_t pay_recv(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_che_err_t ce = GZ_CHE_OK;
    gz_pay_err_t r;
    pay_env(c);
    r = gz_pay_recv(&p->pay, (uint32_t)slot_of(p, k), &p->wire, &ce, &p->pout);
    return pay_done(c, k, r, ce, "recv", out);
}

/* commitment_signed on channel k when it has something to sign (9.3). */
static gz_status_t pay_commit_if_due(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_che_t *e = &k->e;
    if (!k->active || e->p.failed || e->p.stopped || e->p.reest || e->p.waiting_revoke || !e->p.have_vnonce ||
        e->p.own_n == GZ_CHE_NONE || e->p.other_n == GZ_CHE_NONE || !gz_che_pending(e))
        return GZ_OK;
    if (!room(k)) return log_line(out, "chan-watch-full", k, "what=commit");
    pay_env(c);
    return pay_done(c, k, gz_pay_commit(&p->pay, (uint32_t)slot_of(p, k), &p->pout), GZ_CHE_OK, "commit", out);
}

/* A commitment on each paid channel that has something to sign: a call on
 * one channel may give another its update (a forward, a fulfil sent back),
 * which would otherwise wait for the next block (rev206b M-2). */
static gz_status_t pay_commit_all(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++)
        if (paid_slot(p, &p->ch[i])) st = pay_commit_if_due(c, &p->ch[i], out);
    return st;
}

/* What the node does on its own (a start, a new block); then a commitment
 * on each channel that has something to sign. */
static gz_status_t pay_tick(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st;
    if (!p->pay_ready) return GZ_OK;
    /* fail closed: a member channel whose file is short takes no step that may sign */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (paid_slot(p, &p->ch[i]) && !room(&p->ch[i])) return log_line(out, "chan-watch-full", &p->ch[i], "what=tick");
    pay_env(c);
    if ((st = pay_done(c, NULL, gz_pay_tick(&p->pay, &p->pout), GZ_CHE_OK, "tick", out)) != GZ_OK) return st;
    return pay_commit_all(c, out);
}

/* ---- the commands (range 0x06): the API's payment calls ---- */

/* local-api.md 17's reason for a refusal on channel k. */
static const char *why_name(uint8_t why, const chp_chan_t *k)
{
    switch (why) {
    case GZ_PAY_WHY_NOT_AN_INVOICE: return "not_an_invoice";
    case GZ_PAY_WHY_EXPIRED: return "expired";
    case GZ_PAY_WHY_NO_CHANNEL: return k && k->active ? "not_live" : "no_channel";
    case GZ_PAY_WHY_NOT_ENOUGH_BALANCE: return "not_enough_balance";
    case GZ_PAY_WHY_BELOW_PAYMENT_MIN: return "below_payment_min";
    case GZ_PAY_WHY_ABOVE_PAYMENT_MAX: return "above_payment_max";
    case GZ_PAY_WHY_OVER_ROUTING_LIMIT: return "over_routing_limit";
    case GZ_PAY_WHY_TOO_CLOSE_TO_END: return "too_close_to_end";
    case GZ_PAY_WHY_HOST_OFFLINE: return "host_offline";
    case GZ_PAY_WHY_ABOVE_RECEIVABLE: return "above_receivable";
    case GZ_PAY_WHY_ALREADY_PAID: return "already_paid";
    case GZ_PAY_WHY_LOCKING: return "wallet_locking";
    case GZ_PAY_WHY_TOO_MANY_PENDING: return "too_many_pending";
    case GZ_PAY_WHY_CHANNEL_REFUSED: return "channel_refused";
    case GZ_PAY_WHY_RECORDS_FULL: return "records_full";
    case GZ_PAY_WHY_EXPIRES_TOO_LATE: return "expires_too_late";
    case GZ_PAY_WHY_MAYBE_PAID: return "maybe_paid";
    default: return "not_live";
    }
}

static gz_status_t refused_as(gz_action_list_t *out, gz_bytes_t cmd, const char *line, const char *reason)
{
    char params[96];
    size_t n = 0;
    const char *a = "{\"reason\":\"";
    text_t t;
    gz_status_t st;
    t.n = 0;
    t_str(&t, line);
    t_str(&t, reason);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    while (*a) params[n++] = *a++;
    while (*reason && n < sizeof params - 3) params[n++] = *reason++;
    params[n++] = '"';
    params[n++] = '}';
    params[n] = 0;
    return np_command_result_p(out, cmd, 409, "refused", params);
}

static gz_status_t refused(gz_action_list_t *out, gz_bytes_t cmd, const char *reason)
{
    return refused_as(out, cmd, "pay-refused reason=", reason);
}

/* A payment the engine refused, either payer's. PM-4a: with every record in use the person is told what frees one:
 * a pending payment ending ("pending", how many), or the wait until both a time and a block ("free_at",
 * "free_block"; absent when no wait frees one). */
static gz_status_t pay_refused(gz_node_t *c, gz_action_list_t *out, gz_bytes_t cmd, uint8_t why, const chp_chan_t *k)
{
    gz_pay_wait_t w;
    text_t t;
    gz_status_t st;
    if (why != GZ_PAY_WHY_RECORDS_FULL) return refused(out, cmd, why_name(why, k));
    gz_pay_records_wait(&P(c)->pay, &w);
    t.n = 0;
    t_str(&t, "pay-refused reason=records_full");
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    t.n = 0;
    t_str(&t, "{\"reason\":\"records_full\",\"pending\":");
    t_u64(&t, w.pending);
    if (w.expires_at) {
        t_str(&t, ",\"free_at\":");
        t_u64(&t, w.expires_at);
        t_str(&t, ",\"free_block\":");
        t_u64(&t, w.block);
    }
    t_str(&t, "}");
    return np_command_result_p(out, cmd, 409, "refused", t.s);
}

/* payment.md PM-4a, D-fix463-1: the restore batch draws a new key epoch, so a channel of the node's epoch has a member
 * key made after the last restore, and its factory's funding, whose output commits to that key, is younger than the
 * restore. The factory must be Live and the chain must have shown that funding, buried, in this run: a funding that is
 * no longer watched is no word of this run's chain, which may be behind and not hold it. */
int gz_chp_opened_since(const gz_node_t *c)
{
    if (!c->chp_on || c->cfg.host || !c->np.have_epoch) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &c->chp->ch[i];
        int word;
        if (!k->used || !k->active || k->role != GZ_CH_SIDE_MEMBER) continue;
        if (k->key_epoch != c->np.epoch) continue;                                          /* RULE-NODE:SINCE_EPOCH */
        if (k->from_backup) continue;   /* stopped as restored (channel.md 12.3): RULE-NODE:SINCE_BACKUP */
        if (op_waits(c, k)) continue;                                                       /* RULE-NODE:SINCE_LIVE */
        /* Its own funding, seen in this run: buried under the guard now, or let go by the guard (100 deep, or for room)
         * after it was reported Live in this run. One let go in an earlier run is not watched: no word of this chain. */
        word = gz_fd_funding_word(c, k->scope, &k->fund_op);
        if (word != GZ_FD_W_LIVE && !(word == GZ_FD_W_NONE && k->live.shown)) continue;     /* RULE-NODE:SINCE_SHOWN */
        return 1;
    }
    return 0;
}

/* The reservation of round r (scope and round_id) at participant position j (host) or its own (member, j
 * ignored), opened (state 2), and its channel's commitment 0 complete on this side; the host's also needs the
 * member's commitment 0 it signed. */
static int commit0_of(chp_t *p, const gz_sign_round_t *r, int host, unsigned j)
{
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++) {
        const chp_idx_t *x = &p->idx[i];
        const chp_chan_t *k;
        if (!x->used || x->state != 2u || x->refused || memcmp(x->round_id, r->id, 32) != 0 ||
            memcmp(x->scope, r->def.outer_digest, 32) != 0 || (host && x->pos != j))
            continue;
        k = find_id(p, x->channel_id);
        return k && k->active && !k->e.p.failed && k->e.p.own_n != GZ_CHE_NONE &&
               (!host || k->e.p.other_n != GZ_CHE_NONE);                                      /* RULE-NODE:COMMIT0_STORED */
    }
    return 0;
}

int gz_chp_commit0_saved(const gz_node_t *c, const gz_sign_round_t *r)
{
    const chp_t *p = c->chp_on ? c->chp : NULL;
    if (!p || !c->cfg.host || c->restored || r->def.n_participants < 2) return 0;            /* RULE-NODE:RESUME_NOT_RESTORED */
    for (uint32_t j = 1; j < r->def.n_participants; j++) {
        int have = 0;
        for (uint32_t i = 0; i < CHP_IDX_MAX && !have; i++) {
            const chp_idx_t *x = &p->idx[i];
            const chp_chan_t *k;
            if (!x->used || x->state != 2u || x->pos != j || memcmp(r->id, x->round_id, 32) != 0 ||
                memcmp(x->scope, r->def.outer_digest, 32) != 0 || !(k = find_id(c->chp, x->channel_id)))
                continue;
            /* a snapshot older than the journal's newest restored mark came with a backup (H13) */
            have = op_commit0(k) && k->snap_restores == c->np.restores_loaded;               /* RULE-NODE:RESUME_OWN_JOURNAL */
        }
        if (!have) return 0;                                                                 /* RULE-NODE:RESUME_EVERY_MEMBER */
    }
    return 1;
}

int gz_chp_commit0(gz_node_t *c, const gz_sign_round_t *r, gz_pset_t *missing)
{
    chp_t *p = c && c->chp_on ? P(c) : NULL;
    int ok = 1;
    if (!r) return 0;
    if (!c->cfg.host) return p && commit0_of(p, r, 0, 0);
    for (unsigned j = 1; j < r->def.n_participants; j++)
        if (!p || !commit0_of(p, r, 1, j)) {                                                   /* RULE-NODE:COMMIT0_EVERY_MEMBER */
            ok = 0;
            if (missing) gz_pset_add(missing, j);
        }
    return ok && r->def.n_participants > 1;
}

uint64_t gz_chp_member_held(gz_node_t *c, const uint8_t scope[32])
{
    chp_t *p;
    uint64_t sum = 0;
    if (!c->chp_on || !scope) return 0;
    p = P(c);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || !k->active || k->role != GZ_CH_SIDE_MEMBER || memcmp(k->scope, scope, 32) != 0) continue;
        /* its balance, and the payments it offered that are not resolved: still its own until fulfilled */
        uint64_t b = gz_che_member_balance(&k->e);
        for (uint32_t j = 0; j < k->e.p.own_state.n_htlcs && j < GZ_CH_MAX_HTLC; j++)
            if (!k->e.p.own_state.htlcs[j].offered_by_host)                          /* RULE-NODE:LOST_COUNTS_OFFERED */
                b = b + k->e.p.own_state.htlcs[j].amount < b ? UINT64_MAX : b + k->e.p.own_state.htlcs[j].amount;
        sum = sum + b < sum ? UINT64_MAX : sum + b;
    }
    return sum;
}

static uint64_t sat_add(uint64_t a, uint64_t b) { return a + b < a ? UINT64_MAX : a + b; }

/* The payments on one commitment state, either way, sat. */
static uint64_t state_flight(const gz_ch_state_t *s)
{
    uint64_t sum = 0;
    for (uint32_t j = 0; j < s->n_htlcs && j < GZ_CH_MAX_HTLC; j++) sum = sat_add(sum, s->htlcs[j].amount);
    return sum;
}

/* The most state `s` pays the member: its balance, and every payment in flight as if it went to the member. */
static uint64_t state_owed(const gz_ch_state_t *s) { return sat_add(s->member_balance, state_flight(s)); }

/* The host's commitment before its latest is one the host can still send: not revoked yet. */
static int prev_live(const gz_che_persist_t *s)
{
    if (s->other_n == GZ_CHE_NONE || s->other_n == 0) return 0;
    return s->other_revoked == GZ_CHE_NONE || s->other_revoked + 1u < s->other_n;
}

int gz_chp_owed(const gz_node_t *c, const uint8_t scope[32], const gz_outpoint_t *op, uint64_t *sat)
{
    int n = 0;
    *sat = 0;
    if (!c->chp_on) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &c->chp->ch[i];
        const gz_che_persist_t *s = k->active ? &k->e.p : &k->snap;                         /* RULE-NODE:OWED_FROM_SNAPSHOT */
        uint64_t most, v;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || memcmp(k->scope, scope, 32) != 0) continue;
        if (op && (k->chan_vout != op->vout || memcmp(k->chan_txid, op->txid, 32) != 0)) continue;   /* RULE-NODE:OWED_OWN_OUTPUT */
        n++;
        if (!k->active && !k->have_snap) { *sat = UINT64_MAX; continue; }                   /* RULE-NODE:OWED_UNREADABLE */
        /* the walk's own question, of a channel that came with a backup: its state may be an old one, and a later one may pay
         * the member more. Nothing is bid against a commitment of the host's on the word of it */
        if (op && k->from_backup) { *sat = UINT64_MAX; continue; }                          /* RULE-NODE:OWED_RESTORED */
        /* the most of the three that can reach the chain: too high only bids less, too low bids the member's own */
        most = state_owed(&s->own_state);
        if ((v = state_owed(&s->other_state)) > most) most = v;                             /* RULE-NODE:OWED_THE_MOST */
        if (prev_live(s) && (v = state_owed(&s->prev_state)) > most) most = v;              /* RULE-NODE:OWED_PREVIOUS */
        *sat = sat_add(*sat, most);
    }
    return n;
}

/* What stands against a cooperative close of factory `scope` in this member's channels (the close's fail-closed
 * gate before balances, closeslot.c recorded_balance; fix round 1 of the audit of #382: review b M-1, M-2, review
 * a M-3, L-4). Unlike gz_chp_member_held (the guard's amount lost, which reads active channels only), every used
 * member channel of the scope is read in whatever state it is saved in: an active one from its engine, an
 * inactive one (the signer refused its index or its bind at the start) from its snapshot; one that is inactive
 * with no snapshot cannot be read and counts as held. "Not quiet" counts like a balance: a payment on either
 * side's latest state, whoever offered it, or an update not yet pruned. In *sat: the member balances and the
 * payments in flight, at least 1 while any channel is not quiet, UINT64_MAX when a record cannot be read; 0 only
 * when every channel of the scope is at balance 0 and quiet, or there is none. Returns which line says it
 * (GZ_CHP_CLOSE_*, the gravest of the channels'). A node with no channel part loads no channel record
 * (composite.c), so it has none to read. */
int gz_chp_close_held(gz_node_t *c, const uint8_t scope[32], uint64_t *sat)
{
    chp_t *p;
    int why = GZ_CHP_CLOSE_BALANCE;
    uint64_t sum = 0;
    *sat = 0;
    if (!c->chp_on) return why;
    p = P(c);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &p->ch[i];
        const gz_che_persist_t *s;
        uint64_t own, other;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || memcmp(k->scope, scope, 32) != 0) continue;
        if (!k->active && !k->have_snap) {                                           /* RULE-NODE:CLOSE_HELD_UNREADABLE */
            why = GZ_CHP_CLOSE_UNREADABLE;
            sum = UINT64_MAX;
            continue;
        }
        s = k->active ? &k->e.p : &k->snap;
        own = state_flight(&s->own_state);
        other = state_flight(&s->other_state);
        sum = sat_add(sum, s->own_state.member_balance);
        sum = sat_add(sum, own > other ? own : other);
        if (s->own_state.n_htlcs != 0 || s->other_state.n_htlcs != 0 || s->n_upd != 0) {   /* RULE-NODE:CLOSE_HELD_IN_FLIGHT */
            if (why < GZ_CHP_CLOSE_IN_FLIGHT) why = GZ_CHP_CLOSE_IN_FLIGHT;
            if (sum == 0) sum = 1;
        }
    }
    *sat = sum;
    return why;
}

#ifdef GZ_TEST_KINDS
/* ---- the host's recovery (recslot.c; HOST-RECOVERY.md part 2) ---- */

/* The host's channel in factory `scope` with the member whose FACTORY key is `key`, on the output `op`, the plan's own.
 * The plan and the tree have the factory key; the link and peer.key have the contribution key, and the lobby lets no
 * member join with one key for both. A lobby whose attempt failed can still have that attempt's channel with the same
 * member beside the funded one's (d2-open.md 6.4): without the output the recovery would read, and stop, whichever
 * comes first. */
static chp_chan_t *rec_chan(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op)
{
    if (!c->chp_on || !c->cfg.host) return NULL;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &P(c)->ch[i];
        if (k->used && k->active && k->role == GZ_CH_SIDE_HOST && memcmp(k->scope, scope, 32) == 0 &&
            memcmp(k->other_factory, key, 33) == 0 && k->chan_vout == op->vout &&                 /* RULE-NODE:REC_FACTORY_KEY */
            memcmp(k->chan_txid, op->txid, 32) == 0)                                              /* RULE-NODE:REC_OWN_OUTPUT */
            return k;
    }
    return NULL;
}

int gz_chp_rec_read(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op, const uint8_t script[34],
                    gz_chhp_t *h, gz_chhp_scratch_t *sc, gz_xhr_chan_t *out, uint8_t *tx, size_t cap)
{
    chp_chan_t *k = rec_chan(c, scope, key, op);
    if (!k) return 0;
    /* no copy of the guard is kept here (H22): after a restore the payment engine blocks every channel */
    (void)gz_chhp_read(&k->e, script, GZ_CHE_NONE, h, sc);
    memset(out, 0, sizeof *out);
    _Static_assert(GZ_XHR_MAX_THEIRS == GZ_CHHP_MAX_THEIRS, "the recovery has room for every commitment the channel lists");
    out->n_theirs = h->n_theirs;
    for (uint32_t i = 0; i < h->n_theirs && i < GZ_XHR_MAX_THEIRS; i++) {
        gz_xhr_theirs_t *t = &out->theirs[i];
        memcpy(t->txid, h->theirs[i].txid, 32);
        t->revoked = h->theirs[i].revoked;
        t->vout = h->theirs[i].vout;
        t->value = h->theirs[i].value;
        t->n_payments = h->theirs[i].n_payments;
    }
    out->stopped = k->e.p.stopped;
    if (!h->present || h->len > cap) return 1;
    out->present = 1;
    out->behind = h->behind;
    out->may_publish = (uint8_t)(P(c)->pay_ready && gz_pay_may_force(&P(c)->pay, (uint32_t)(k - P(c)->ch)));   /* RULE-NODE:REC_H22 */
    out->own_n = h->own_n;
    out->secrets_below = h->secrets_below;
    memcpy(out->own_txid, h->own_txid, 32);
    memcpy(tx, h->tx, h->len);
    out->tx = tx;
    out->len = h->len;
    out->local_vout = h->local_vout;
    out->local_delay = h->local_delay;
    out->local_value = h->local_value;
    out->balance = h->balance;
    out->n_payments = h->n_payments;
    return 1;
}

gz_status_t gz_chp_rec_stop(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op,
                            gz_action_list_t *out)
{
    chp_chan_t *k = rec_chan(c, scope, key, op);
    gz_status_t st;
    if (!k || k->e.p.stopped || gz_che_host_stop(&k->e) != GZ_CHE_OK) return GZ_OK;
    if ((st = save_batch(c, k, 0, &k->e.p, NULL, out)) != GZ_OK) return st;                        /* RULE-NODE:REC_STOP_SAVED */
    return log_line(out, "chan-stopped", k, "what=recovery");
}

int gz_chp_rec_link_key(gz_node_t *c, const uint8_t scope[32], const uint8_t key[33], const gz_outpoint_t *op, uint8_t out[33])
{
    const chp_chan_t *k = rec_chan(c, scope, key, op);
    if (!k) return 0;
    memcpy(out, k->peer.key, 33);
    return 1;
}

int gz_chp_rec_peer(const gz_node_t *c, const uint8_t scope[32], const gz_link_t *link)
{
    if (!c->chp_on || c->cfg.host) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &c->chp->ch[i];
        if (k->used && k->role == GZ_CH_SIDE_MEMBER && k->have_link && memcmp(k->scope, scope, 32) == 0 &&
            np_same_link(&k->link, link))
            return 1;                                                                             /* RULE-NODE:REC_NOTICE_OWN_HOST */
    }
    return 0;
}
#endif

/* Why the member's channel k is shut to payments now, whoever asks: GZ_CST_*, or 0. It changes nothing, so the view
 * asks it too (gz_chp_state): what the person is shown and what a payment call is answered are one answer. What it is
 * comes first, then why it was stopped, then what it waits for. */
static uint8_t chan_shut(const gz_node_t *c, const chp_chan_t *k)
{
    const chp_t *p = c->chp;
    if (k->on_chain) return GZ_CST_ON_CHAIN;
    if (!k->active || !paid_slot(p, k)) {
        if (k->in_round && !op_live_word(c, k)) {
            const chp_idx_t *x = idx_by_id(c->chp, k->channel_id);
            if (!x || !op_hold_round(c, x->scope, x->round_id)) return GZ_CST_OVER;   /* its attempt is over for good */
        }
        if (k->live.refused) return GZ_CST_STOPPED;   /* Live, and no payment will run over it: channel_not_usable says why */
        if (op_waits(c, k)) return GZ_CST_OPENING;
        if (k->in_round && k->from_backup) return GZ_CST_RESTORED;
        return k->active ? GZ_CST_HELD : GZ_CST_NOT_BOUND;
    }
    if (k->in_round && k->from_backup) return GZ_CST_RESTORED;   /* stopped when it was bound (stop_restored): said here too */
    if (gz_che_frozen(&k->e)) return GZ_CST_FROZEN;   /* CN-18: payments stopped */   /* RULE-NODE:CN18_PAY_STOP */
    if (gz_lv_frozen(&k->lv)) return GZ_CST_CLOSING;   /* 7.2 rule 3: from the request's first call on */   /* RULE-NODE:LV_PAY_STOP */
    if (k->e.p.failed) return GZ_CST_FAILED;
    if (k->e.p.stopped) return GZ_CST_STOPPED;
    if (k->in_round && !k->live.alias) return GZ_CST_OPENING;   /* no channel_ready taken yet, so no address: RULE-NODE:PAY_NEEDS_ALIAS */
    if (gz_fd_payments_stopped(c, k->scope)) return GZ_CST_FUNDING;   /* spec/exit.md C-9: RULE-NODE:GUARD_STOPS_PAY_CALL */
    if (gz_fd_payments_unsure(c, k->scope)) return GZ_CST_CHECKING;    /* after a start, the chain's first answer: RULE-NODE:GUARD_UNSURE_PAY */
    return 0;
}

/* GZ_VCH_STATE: chan_shut's answer, then what a payment call meets after it. The gate itself is not asked again here
 * (pay_still can freeze the channel): its last answer is the engine's gate_passed. */
uint8_t gz_chp_state(const gz_node_t *c, const chp_chan_t *k)
{
    const chp_t *p = c->chp;
    uint8_t s = chan_shut(c, k);
    if (s) return s;
    if (!p->pcfg.ch[slot_of(p, k)].design2 || !k->e.cfg.gate_passed) return GZ_CST_OPENING;
    return linked(k) ? GZ_CST_LIVE : GZ_CST_HOST_AWAY;
}

/* Why the member's bound channel k takes no payment call now, before the engine's own checks, or NULL. The host being away
 * is the one reason pay_gate tells from the others, by this very array: the node library compares no strings. */
static const char WHY_OFFLINE[] = "host_offline";
static const char *pay_why_not(gz_node_t *c, const chp_chan_t *k)
{
    if (chan_shut(c, k)) return "not_live";
#ifdef GZ_TEST_KINDS
    if (k->pay_open && !pay_still(c, k)) return "not_live";   /* RULE-NODE:PAY_CALL_ASKS */
#endif
    if (!linked(k)) return WHY_OFFLINE;   /* RULE-NODE:REEST_WAIT_PAYS_NONE */
    return NULL;
}

/* The refusals every payment call shares, before the engine's, or NULL, and in *kp the channel the call goes over: a live
 * one, whatever its slot, and of the host an invoice to pay names (`host`) when there is one. A member may hold an older
 * channel beside it that is stopped or ended, as after a restore (D-fix462b-6). With none live the answer is the one that
 * comes nearest's: its host is away, before not live. The invoice's host comes first whatever its channels are: what is
 * said is always about that host, and another host's channel is named only when there is none with it at all. */
static const char *pay_gate(gz_node_t *c, const uint8_t host[33], chp_chan_t **kp)
{
    chp_t *p = P(c);
    const char *best = "no_channel";
    int least = 9;
    *kp = NULL;
    for (int i = 0; p->pay_on && i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &p->ch[i];
        const char *why;
        int far, ours;
        if (!k->used || !k->active || k->role != GZ_CH_SIDE_MEMBER) continue;
        why = pay_why_not(c, k);
        ours = !host || memcmp(k->peer.key, host, 33) == 0;                                  /* RULE-NODE:PAY_PICK_HOST */
        far = !why ? 0 : why == WHY_OFFLINE ? 1 : 2;                                         /* RULE-NODE:PAY_PICK_LIVE */
        if (!ours) far += 3;                                                                 /* RULE-NODE:PAY_PICK_HOST_FIRST */
        if (far >= least) continue;
        least = far;
        best = why;
        *kp = k;
    }
    return best;
}

#ifdef GZ_TEST_KINDS
/* The decoded invoice of a test's command (GZ_PAY_CMD_INVOICE_LEN). */
static int inv_get(gz_bytes_t cmd, uint64_t type, gz_pay_invoice_t *inv)
{
    gz_bytes_t v;
    const uint8_t *b;
    if (!fix(cmd, type, GZ_PAY_CMD_INVOICE_LEN, &v)) return 0;
    b = v.data;
    if (b[64] > 1) return 0;
    memset(inv, 0, sizeof *inv);
    memcpy(inv->hash, b, 32);
    memcpy(inv->secret, b + 32, 32);
    inv->has_secret = b[64];
    inv->amount_msat = gz_get_u64(b + 65);
    inv->c = gz_get_u32(b + 73);
    inv->expires_at = gz_get_u64(b + 77);
    memcpy(inv->payee_id, b + 85, 33);
    memcpy(inv->host_id, b + 118, 33);
    inv->scid = gz_get_u64(b + 151);
    inv->fee_base_msat = gz_get_u32(b + 159);
    inv->fee_ppm = gz_get_u32(b + 163);
    inv->cltv_expiry_delta = gz_get_u32(b + 167);
    return 1;
}
#endif

static const char BAD_VALUE[] = "bad_value";

/* The invoice a command pays, NULL once it is read; else the error (payment.md PM-4; D-payonce-3): field `signed_t`,
 * the string, its signature checked here, so that no caller can skip it. Test builds take it decoded too (`decoded_t`). */
static const char *inv_read(gz_node_t *c, gz_bytes_t cmd, uint64_t decoded_t, uint64_t signed_t, gz_pay_invoice_t *inv)
{
    const gz_chan_port_t *port = c->cfg.chan;
    char s[GZ_PAY_INV_STR];
    gz_bytes_t v;
    int r;
#ifdef GZ_TEST_KINDS
    if (gz_rec_find(cmd, decoded_t, &v) == 1) return inv_get(cmd, decoded_t, inv) ? NULL : BAD_VALUE;
#else
    (void)decoded_t;
#endif
    if (gz_rec_find(cmd, signed_t, &v) != 1 || v.len < 1 || v.len >= sizeof s || !port || !port->read_invoice)
        return BAD_VALUE;
    memcpy(s, v.data, v.len);
    s[v.len] = 0;
    if (cslen(s) != v.len) return "not_an_invoice";
    r = port->read_invoice(port->ctx, s, inv);
    return r == 0 ? NULL : r == -2 ? "wrong_network" : "not_an_invoice";
}

static gz_status_t inv_bad(gz_action_list_t *out, gz_bytes_t cmd, const char *bad)
{
    return bad == BAD_VALUE ? result(out, cmd, 400, bad) : refused(out, cmd, bad);
}

static int arg64(gz_bytes_t cmd, uint64_t type, uint64_t *v)
{
    gz_bytes_t b;
    if (!fix(cmd, type, 8, &b)) return 0;
    *v = gz_get_u64(b.data);
    return 1;
}

/* The engine's request id: the first 16 bytes of SHA256 of the API's. */
static int request_of(gz_bytes_t cmd, uint8_t rid[GZ_PAY_REQ_LEN])
{
    gz_bytes_t v;
    uint8_t h[32];
    if (gz_rec_find(cmd, GZ_CMD_REC_REQUEST_ID, &v) != 1 || v.len < 1 || v.len > GZ_CMD_MAX_REQUEST_ID) return 0;
    gz_ch_sha256(v.data, v.len, h);
    memcpy(rid, h, GZ_PAY_REQ_LEN);
    return 1;
}

/* 0x0603: POST /payments/decode's can_pay, PM-4's checks (nothing saved). */
static gz_status_t cmd_pay_check(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    chp_chan_t *k;
    gz_pay_invoice_t inv;
    uint64_t limit = 0, amt = 0;
    uint8_t why = 0;
    char params[64], d[24];
    const char *gate, *bad, *a = "{\"can_pay\":true,\"total_sat\":";
    size_t n = 0;
    int m = 0;
    if (!arg64(cmd, 14, &limit)) return result(out, cmd, 400, "bad_value");
    if ((bad = inv_read(c, cmd, 12, 20, &inv)) != NULL) return inv_bad(out, cmd, bad);
    if ((gate = pay_gate(c, inv.host_id, &k)) != NULL) return refused(out, cmd, gate);
    pay_env(c);
    if (gz_pay_check(&p->pay, (uint32_t)slot_of(p, k), &inv, limit, &why, &amt) != GZ_PAY_OK)
        return pay_refused(c, out, cmd, why, k);
    while (*a) params[n++] = *a++;
    do d[m++] = (char)('0' + amt % 10u); while ((amt /= 10u) != 0);
    while (m) params[n++] = d[--m];
    params[n++] = '}';
    params[n] = 0;
    return np_command_result_p(out, cmd, 200, NULL, params);
}

/* 0x0602: POST /payments, after the passphrase (the API server's): the
 * confirmed amounts, PM-4, P2 saved, then update_add_htlc. */
static gz_status_t cmd_pay_send(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    chp_chan_t *k;
    gz_pay_invoice_t inv;
    uint64_t limit = 0, confirm_amount = 0, confirm_total = 0, amt = 0;
    uint8_t why = 0, rid[GZ_PAY_REQ_LEN];
    const char *gate, *bad;
    const gz_pay_outp_t *o;
    gz_pay_err_t r;
    gz_status_t st;
    if (!request_of(cmd, rid) || !arg64(cmd, 14, &limit) || !arg64(cmd, 16, &confirm_amount) ||
        !arg64(cmd, 18, &confirm_total))
        return result(out, cmd, 400, "bad_value");
    if ((bad = inv_read(c, cmd, 12, 20, &inv)) != NULL) return inv_bad(out, cmd, bad);
    if ((gate = pay_gate(c, inv.host_id, &k)) != NULL) return refused(out, cmd, gate);
    pay_env(c);
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_final_cltv_short) {
        /* SL2-E4 (R2-3), tests only: the payment's final expiry N blocks
         * short of the least the path takes (N = test_final_cltv_short - 1),
         * whatever the invoice asks; 0 short is exactly that least. Since
         * I-2 that is the payee's L8a, the host's H18 delta toward it plus
         * the release margin A (PM-10 step 7). Same constants on
         * every channel of this node (pay_chan), so the payer's are the
         * payee's. */
        const gz_pay_chan_t *pc = &p->pay.cfg.ch[slot_of(p, k)];
        uint32_t l8 = gz_pay_accept_delta(pc->n, pc->A, pc->B, pc->M_host), shortby = c->cfg.test_final_cltv_short - 1u;
        if (shortby + GZ_PAY_PAD > l8) return result(out, cmd, 400, "bad_value");
        inv.c = l8 - shortby - GZ_PAY_PAD;   /* h_out = tip + c + PAD (PM-6) = tip + L8 - N */
    }
#endif
    /* what the person confirmed is what is paid: the invoice's amount, and a
     * total no lower than what the payment takes */
    if (gz_pay_check(&p->pay, (uint32_t)slot_of(p, k), &inv, limit, &why, &amt) == GZ_PAY_OK &&
        (confirm_amount > UINT64_MAX / 1000u || confirm_amount * 1000u != inv.amount_msat || confirm_total < amt))
        return result(out, cmd, 409, "confirm_mismatch");
    if (!room(k)) {
        if ((st = log_line(out, "chan-watch-full", k, "what=pay")) != GZ_OK) return st;
        return refused(out, cmd, "not_live");
    }
    r = gz_pay_send(&p->pay, (uint32_t)slot_of(p, k), rid, &inv, limit, &why, &p->pout);
    if (r == GZ_PAY_E_REFUSED || r == GZ_PAY_E_FULL) return pay_refused(c, out, cmd, why, k);   /* PM-4a: records_full */
    if (r == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID) return refused(out, cmd, "already_paid");
    if (r != GZ_PAY_OK) return result(out, cmd, 503, "node_busy");
    if ((st = pay_apply(c, out)) != GZ_OK) return st;
    if (!(o = gz_pay_payment(&p->pay, rid))) return gz_c_bug(c, ENG_CHAN);
    hex8(c->api.object, "pay_", o->request_id);
    if ((st = pay_commit_all(c, out)) != GZ_OK) return st;   /* the add signed now, not at the next block */
    return np_command_result_o(out, cmd, 202, NULL, NULL, c->api.object);
}

#ifdef GZ_TEST_KINDS
/* Every test build (D-payon-5; before, only with test_pay_live): invoice j as the API server would decode its
 * string for 0x0602 (GZ_PAY_CMD_INVOICE_LEN bytes, inv_get's layout), so a
 * test's payer can pay it. What the string carries, no key. */
static gz_status_t log_test_invoice(gz_node_t *c, uint32_t j, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_pay_inv_t *r = &p->pay.p.inv[j];
    const gz_pay_chan_t *cc = &p->pay.cfg.ch[r->ch];
    uint8_t b[GZ_PAY_CMD_INVOICE_LEN];
    text_t t;
    gz_status_t st;
    memcpy(b, r->hash, 32);
    memcpy(b + 32, r->secret, 32);
    b[64] = 1;
    gz_put_u64(b + 65, r->amount_msat);
    gz_put_u32(b + 73, r->c);
    gz_put_u64(b + 77, r->expires_at);
    memcpy(b + 85, cc->node_id, 33);
    memcpy(b + 118, cc->host_id, 33);
    gz_put_u64(b + 151, cc->alias);
    gz_put_u32(b + 159, cc->fee_base_msat);
    gz_put_u32(b + 163, cc->fee_ppm);
    gz_put_u32(b + 167, cc->fwd_delta);
    t.n = 0;
    t_str(&t, "pay-test-invoice decoded=");
    t_hex(&t, b, sizeof b);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    t.n = 0;
    t_str(&t, "pay-test-invoice signed=");
    t_str(&t, p->inv_s[j]);
    return log_text(out, &t);
}
#endif

/* 0x0601: POST /invoices: PM-2, PM-3, P1 saved, then the invoice signed and
 * shown. */
static gz_status_t cmd_pay_invoice(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    chp_chan_t *k;
    gz_pay_invoice_t inv;
    uint64_t amount = 0, expires = 0;
    uint8_t why = 0, hash[32];
    const char *gate;
    gz_pay_err_t r;
    gz_status_t st;
    uint32_t j;
    if (!arg64(cmd, 12, &amount) || !arg64(cmd, 14, &expires)) return result(out, cmd, 400, "bad_value");
    if (amount == 0 || amount > PAY_MAX_SAT) return result(out, cmd, 400, "bad_amount");   /* in sat (rev206b L-2) */
    if (expires != 3600u && expires != 86400u && expires != 604800u) return result(out, cmd, 400, "bad_value");
    if ((gate = pay_gate(c, NULL, &k)) != NULL) return refused(out, cmd, gate);
    if (!room(k)) {
        if ((st = log_line(out, "chan-watch-full", k, "what=invoice")) != GZ_OK) return st;
        return refused(out, cmd, "not_live");
    }
    pay_env(c);
    r = gz_pay_invoice(&p->pay, (uint32_t)slot_of(p, k), amount * 1000u, expires, &inv, &why, &p->pout);
    memcpy(hash, inv.hash, 32);
    wipe(&inv, sizeof inv);   /* the string is made from the record (sign_invoice) */
    if (r == GZ_PAY_E_ARG) return result(out, cmd, 400, "bad_amount");
    if (r == GZ_PAY_E_REFUSED) return refused(out, cmd, why_name(why, k));
    if (r != GZ_PAY_OK) return result(out, cmd, 503, "node_busy");
    for (j = 0; j < GZ_PAY_MAX_INV; j++)
        if (p->pay.p.inv[j].used && memcmp(p->pay.p.inv[j].hash, hash, 32) == 0) break;
    if (j == GZ_PAY_MAX_INV) return gz_c_bug(c, ENG_CHAN);
    sign_invoice(c, j);
    /* P1 on record before the view and the answer show it */
    if ((st = pay_apply(c, out)) != GZ_OK) return st;
#ifdef GZ_TEST_KINDS
    if ((st = log_test_invoice(c, j, out)) != GZ_OK) return st;
#endif
    if (!p->inv_s[j][0]) return result(out, cmd, 503, "node_busy");
    memcpy(c->api.object, p->pv_inv[j].id, sizeof p->pv_inv[j].id);
    return np_command_result_o(out, cmd, 201, NULL, NULL, c->api.object);
}

/* terms.md 4.2a: record 34 of the accept_channel the engine takes, the first (its order rule), against the seat's join
 * record 10. Another value aborts nothing: saved in the batch of the commitment this answers (save_batch), and the
 * member is offered no payment above the room the larger one leaves. It is set before the engine is given the message,
 * so that the engine's own batch carries it, and taken back after it (said_settle) if the engine did not take this
 * accept_channel: a later one with another value is then still recorded (rev450a N1). Both openings ask it: the test
 * command's (on_message) and the creation round's (op_message). 1: set, and said_settle is owed. */
static int said_take(chp_chan_t *k, uint16_t kind, gz_bytes_t r, uint64_t *was)
{
    gz_bytes_t v;
    if (kind != 1026 || k->role != GZ_CH_SIDE_HOST || k->e.p.failed || (k->e.p.open_flags & 3) != 1 || k->said_have ||
        !fix(r, 34, 8, &v) || gz_get_u64(v.data) == k->ct.host_reserve)
        return 0;
    *was = k->e.cfg.host_reserve;
    k->said_reserve = gz_get_u64(v.data);
    k->said_have = k->said_unsaved = 1;                                                     /* RULE-NODE:RESERVE_EVIDENCE */
    if (k->said_reserve > k->e.cfg.host_reserve) k->e.cfg.host_reserve = k->said_reserve;
    return 1;
}

/* terms.md 4.2a, after the engine was given the accept_channel whose record 34 differs from the join's: kept (and
 * said, once) only if the engine took it, that is, the member's opening is now in and the channel has not failed.
 * Otherwise it is as if that message never came: save_batch wrote no record for it. "Differs" is all the record
 * and the line say: no blame rests on them (journal.md 0x00050024; rev450a L2). */
static gz_status_t said_settle(chp_chan_t *k, uint64_t was, gz_action_list_t *out)
{
    text_t t;
    if (k->e.p.failed || !(k->e.p.open_flags & 2)) {                                    /* RULE-NODE:RESERVE_EVIDENCE_TAKEN */
        k->said_have = k->said_unsaved = 0;
        k->said_reserve = 0;
        k->e.cfg.host_reserve = was;
        return GZ_OK;
    }
    if (!out) return GZ_OK;
    t_head(&t, "chan-reserve-differs", k);
    t_str(&t, " join=");
    t_u64(&t, k->ct.host_reserve);
    t_str(&t, " accept=");
    t_u64(&t, k->said_reserve);
    return log_text(out, &t);
}

static void wipe(void *b, size_t n);
static gz_status_t watch_outpoint(chp_chan_t *k, gz_action_list_t *out, const uint8_t txid[32], uint32_t vout,
                                  uint32_t depth);
static gz_status_t unwatch(chp_chan_t *k, gz_action_list_t *out, const uint8_t txid[32], uint32_t vout);

/* ---- the first channel, opened inside its creation round (B9b) ------------------
 * docs/notes/d2-open.md 3.2 R5 and 6; messages.md 14.2. The host opens each member's channel once every partial
 * signature of the round is in (O1), and learns the member's keys from its answer; the member opens its own, at the
 * reservation it saved with its partial signatures, when O1 comes. Each side takes the leaf, the terms and the
 * payout script from the round it signed, never from a message. The opening lives in one run and on one connection
 * (OF-5): anything else ends it for good, and its reservation is retired, since no transaction of the channel can
 * ever be valid: a member's with no commitment 0 on either side, a host's of an attempt it never combined. */

static void op_tell(gz_node_t *c, uint8_t what, uint16_t j, const uint8_t round_id[32])
{
    op_tell_t *t;
    if (c->n_op == OP_MAX_TELL) return;   /* the signing engine's own deadline ends what is not told */
    t = &c->op_tell[c->n_op++];
    t->what = what;
    t->j = (uint8_t)j;
    memcpy(t->round_id, round_id, 32);
}

/* Channel k and its signer binding dropped, its watch with it. */
static gz_status_t op_clear(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_status_t st = GZ_OK;
    int watched = k->role == GZ_CH_SIDE_MEMBER;
#ifdef GZ_TEST_KINDS
    watched |= host_watches(k);                                                             /* RULE-NODE:HOST_UNWATCH */
#endif
    if (watched) st = unwatch(k, out, k->chan_txid, k->chan_vout);
    if (k->e.cfg.signer.ctx) port->unbind(port->ctx, &k->e.cfg.signer);                     /* RULE-NODE:OP_UNBOUND */
    wipe(k, sizeof *k);
    return st;
}

/* Reservation x retired (state 3), its channel's place free again. */
static gz_status_t op_retire(gz_node_t *c, chp_idx_t *x, gz_action_list_t *out)
{
    chp_chan_t *k = find_id(P(c), x->channel_id);
    gz_status_t st;
    x->state = 3u;
    if ((st = save_index(c, x, out)) != GZ_OK) return st;
    if ((st = idx_line(out, "chan-index-retired", x->scope, x->epoch, x->c, NULL)) != GZ_OK) return st;
    return k ? op_clear(c, k, out) : GZ_OK;
}

/* Host: the tree of reservation x can never be funded, for sure, so the channel's place is free again, whatever its
 * members hold of it: its round failed, which it only does before its Funding outcome, where alone this host signs the
 * funding; or the lobby's funding ended with nothing that can still be buried (gz_fd_host_funding). */
static int op_never(const gz_node_t *c, const chp_idx_t *x)
{
    const gz_sign_round_t *r;
    int funding;
    if (!x->used || x->role != 1u || x->state == 3u) return 0;
    r = op_round_of(c, x);
    funding = gz_fd_host_funding(c, x->scope, r ? r->def.funding_txid : NULL);
    return funding > 0 || (funding == 0 && r && r->state == GZ_SIGN_ROUND_FAILED);           /* RULE-NODE:OP_NEVER_FUNDED */
}

/* 1 if the round of opening k no longer waits for it: given up by either side, over, or (a member) followed by the
 * lobby's next attempt, whose proposal this member has answered and not yet signed. */
static int op_over(const gz_node_t *c, const chp_chan_t *k)
{
    const gz_sign_round_t *r = op_round_of(c, idx_by_id(c->chp, k->channel_id));
    if (k->role == GZ_CH_SIDE_HOST) return !gz_sign_waits_opening(c->sign, r);
    for (size_t i = 0; c->sign_on && c->sign && i < GZ_SIGN_MAX_ROUNDS; i++) {
        const gz_sign_round_t *q = &c->sign->rounds[i];
        if (q != r && q->state == GZ_SIGN_ROUND_ACTIVE && !q->ever_partial && q->def.purpose == 1 &&
            memcmp(q->def.outer_digest, k->scope, 32) == 0)
            return 1;                                                                        /* RULE-NODE:OP_NEXT_ENDS */
    }
    return !r || r->ack_refused || r->why == GZ_SIGN_WHY_HOST_ABORT ||
           (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED);
}

/* An opening partway ends for good (OF-1, OF-2, OF-5): said, retired where nothing of it was signed for this side,
 * and the signing engine told: the host's attempt fails for all, the member never acks. */
static gz_status_t op_fail(gz_node_t *c, chp_chan_t *k, const char *why, gz_action_list_t *out)
{
    chp_idx_t *x = idx_by_id(P(c), k->channel_id);
    text_t t;
    gz_status_t st;
    t_head(&t, "chan-open-failed", k);
    t_str(&t, " why=");
    t_str(&t, why);
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    k->opening = 0;
    if (!x) return gz_c_bug(c, ENG_CHAN);
    op_tell(c, OP_FAILED, x->pos, x->round_id);
    /* The host's is retired with its attempt (op_never), whose failure the signing engine saves first */
    if (k->role == GZ_CH_SIDE_HOST) return GZ_OK;
    if (k->e.p.own_n != GZ_CHE_NONE || k->e.p.other_n != GZ_CHE_NONE) return gz_c_bug(c, ENG_CHAN);   /* S5 is one save */
    return op_retire(c, x, out);
}

/* After an engine step of an opening: what it came to. */
static gz_status_t op_after(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    const chp_idx_t *x = idx_by_id(P(c), k->channel_id);
    if (k->e.p.failed) return op_fail(c, k, "engine", out);
    if (!x) return gz_c_bug(c, ENG_CHAN);
    if (k->e.p.own_n != GZ_CHE_NONE && k->e.p.other_n != GZ_CHE_NONE) {
        k->opening = 0;
        if (k->role == GZ_CH_SIDE_HOST) op_tell(c, OP_STORED, x->pos, x->round_id);
        return log_line(out, "chan-open-stored", k, NULL);
    }
    if (k->role == GZ_CH_SIDE_HOST) op_tell(c, OP_STEP, x->pos, x->round_id);
    return GZ_OK;
}

static int op_point(const gz_node_t *c, gz_bytes_t r, uint64_t type, uint8_t out[33])
{
    secp256k1_pubkey pk;
    gz_bytes_t v;
    if (!fix(r, type, 33, &v) || !secp256k1_ec_pubkey_parse(c->cfg.secp, &pk, v.data, 33)) return 0;
    memcpy(out, v.data, 33);
    return 1;
}

/* The other side's keys, from its opening message: taken once, by the first. 0: one is missing or no point. */
static int op_learn(const gz_node_t *c, chp_chan_t *k, uint16_t kind, gz_bytes_t r)
{
    gz_ch_basepoints_t bp;
    gz_bytes_t v;
    uint8_t K[33];
    memset(&bp, 0, sizeof bp);
    if (!op_point(c, r, 4, bp.revocation) || !op_point(c, r, 8, bp.delayed) || !op_point(c, r, 10, bp.htlc) ||
        !op_point(c, r, 16, bp.anchor) || (kind == 1024 ? !op_point(c, r, 6, bp.payment) : gz_rec_find(r, 6, &v) != 0) ||
        (kind == 1026 && !op_point(c, r, 36, K)))
        return 0;                                                                            /* RULE-NODE:OP_KEYS_ARE_POINTS */
    k->other_bp = bp;
    if (kind == 1026) memcpy(k->member_K, K, 33);
    return 1;
}

/* Channel k of reservation x: everything of it that round r fixes. NULL, or why it is not opened. */
static const char *op_channel(gz_node_t *c, chp_chan_t *k, const chp_idx_t *x, const gz_sign_round_t *r)
{
    const char *why = NULL;
    const slot_t *s;
    gz_ct_leaf_t lf;
    uint16_t other = c->cfg.host ? x->pos : 0;
    int i = gz_route_slot_by_scope(c, x->scope);
    if (i < 0 || other >= r->def.n_participants) return "lobby";
    s = &c->slots[i];
    k->role = c->cfg.host ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER;
    memcpy(k->channel_id, x->channel_id, 32);
    memcpy(k->scope, x->scope, 32);
    k->key_epoch = x->epoch;
    k->key_index = x->key_index;
    k->c = x->c;
    memcpy(k->peer.key, r->def.participants[other].contribution_key, 33);
    memcpy(k->other_factory, r->def.participants[other].factory_key, 33);
    k->revoked_high = GZ_CHE_NONE;
    k->in_round = 1;
    gz_ct_constants(&k->ct);
    memset(&lf, 0, sizeof lf);
    if (gz_ct_from_round(c, x, &k->ct, &lf, &why) != GZ_CT_OK) return why;
    if (lf.leaf_len > sizeof k->leaf || lf.kick_len > sizeof k->kickoff) return "leaf";
    memcpy(k->leaf, lf.leaf, lf.leaf_len);
    k->leaf_len = lf.leaf_len;
    if (lf.kick_len) memcpy(k->kickoff, lf.kick, lf.kick_len);   /* none in a solo tree (CN-1a) */
    k->kickoff_len = lf.kick_len;
    k->fund_op = lf.funding;
    k->have_fund_op = 1;
    /* P-3: the seat's own payout script, in the proposal both signed */
    memcpy(k->payout, lf.payout, 34);
    if (!c->cfg.host && memcmp(s->lobby.m.payout_script, lf.payout, 34) != 0) return "payout";   /* RULE-NODE:OP_OWN_PAYOUT */
    if (ct_late(c, k)) return "late";
    if (k->role == GZ_CH_SIDE_MEMBER && k->ct.rate > chp_fee_ceiling(c, k->scope)) return "rate";
    chp_place(k);
    gz_chw_init(k->file, k->chan_txid, k->chan_vout);                                       /* RULE-NODE:CT_OPEN_OUTPUT */
    return NULL;
}

/* The member of an opening that is not taken: the round told (131, no ack), nothing of the channel kept. */
static gz_status_t op_refuse(gz_node_t *c, chp_chan_t *k, chp_idx_t *x, const char *why, gz_action_list_t *out)
{
    const gz_chan_port_t *port = c->cfg.chan;
    gz_status_t st = idx_line(out, "chan-open-refused", x->scope, x->epoch, x->c, why);
    if (st != GZ_OK) return st;
    op_tell(c, OP_FAILED, x->pos, x->round_id);
    if (k && k->e.cfg.signer.ctx) port->unbind(port->ctx, &k->e.cfg.signer);
    if (k) wipe(k, sizeof *k);
    return op_retire(c, x, out);                                                             /* RULE-NODE:OP_REFUSED_ENDS */
}

/* K (P-2): the key of the seat's own payout script, from the wallet at the seat's payout index: the only key the
 * member's signer takes (channel.md CH-16; signer-process.md, A5). No other index is spent, and the guard's receive
 * mark has this one since the seat's payout_index record. */
static int op_take_K(gz_node_t *c, chp_chan_t *k)
{
    int i = gz_route_slot_by_scope(c, k->scope);
    uint8_t pays[34], K[33];
    uint32_t j;
    if (i < 0 || !c->cfg.payout_key) return 0;
    j = c->slots[i].lobby.m.payout_index;
    if (c->cfg.payout_key(c->cfg.payout_ctx, j, K) != 1 || gz_ch_bip86_script(c->cfg.secp, K, pays) != GZ_CH_OK ||
        memcmp(pays, k->payout, 34) != 0)                                                    /* RULE-NODE:OP_K_PAYS_PAYOUT */
        return 0;
    memcpy(k->member_K, K, 33);
    memcpy(k->e.cfg.base.member_K, K, 33);
    k->k_index = j;
    return 1;
}

/* The opening's first save, one batch: the reservation used (state 2), and channel_open (journal.md 9.2). */
static gz_status_t op_save_open(gz_node_t *c, chp_chan_t *k, chp_idx_t *x, gz_action_list_t *out)
{
    gz_ch_basepoints_t own;
    gz_status_t st;
    if (!own_bp(c, k, &own)) return gz_c_bug(c, ENG_CHAN);
    x->state = 2u;
    if ((st = save_index(c, x, out)) != GZ_OK || (st = save_open(c, k, &own, out)) != GZ_OK) return st;
    k->unsaved = 0;
    return idx_line(out, "chan-index-used", k->scope, k->key_epoch, k->c, NULL);
}

/* O1 at the member, for reservation x (messages.md 14.2; OF-4: also after a restart, until the unfinished
 * deadline). Taken only from the round's host, under its scope, while the round holds this member's partial
 * signatures and was not given up. Anything else changes nothing: a second O1 finds the reservation used. */
static gz_status_t op_member_open(gz_node_t *c, const gz_event_t *ev, chp_idx_t *x, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_sign_round_t *r = op_round_of(c, x);
    const gz_link_t *l = &ev->u.message.link;
    gz_bytes_t rec = ev->u.message.records;
    gz_che_msg_t *m = &p->msg;
    uint32_t dates[2] = {0, 0};
    const char *why = NULL;
    chp_chan_t *k;
    gz_status_t st;
    int bad = 0;
    if (memcmp(x->scope, ev->u.message.scope, 32) != 0 || !r || r->me < 1 || r->me >= r->def.n_participants ||
        memcmp(l->remote.key, r->def.participants[0].contribution_key, 33) != 0 ||
        memcmp(l->local.key, r->def.participants[r->me].contribution_key, 33) != 0)
        return idx_line(out, "chan-drop", x->scope, x->epoch, x->c, "link");                 /* RULE-NODE:OP_HOST_LINK */
    if (x->state != 1u || x->refused || !r->ever_partial || r->ack_refused ||
        (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED))
        return idx_line(out, "chan-drop", x->scope, x->epoch, x->c, "not-waiting");          /* RULE-NODE:OP_ONCE */
    /* an earlier attempt's opening of this lobby, still partway: the host has moved on */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].opening && memcmp(p->ch[i].scope, x->scope, 32) == 0 &&
            (st = op_fail(c, &p->ch[i], "superseded", out)) != GZ_OK)
            return st;
    if (!(k = take_slot(c))) return op_refuse(c, NULL, x, "too_many_channels", out);
    if ((why = op_channel(c, k, x, r)) != NULL) return op_refuse(c, k, x, why, out);
    if (!op_learn(c, k, 1024, rec)) return op_refuse(c, k, x, "keys", out);
    if (!activate(c, k, NULL)) return op_refuse(c, k, x, "bind", out);
    k->used = 1;
    if (!decode(k, 1024, rec, m)) why = "malformed";
    else why = open_refused(k, 1024, rec, &bad, dates);
    if (!why && !op_take_K(c, k)) why = "receive_key";
    if (why) return op_refuse(c, k, x, why, out);
    k->open_force_by = dates[0];
    k->open_stop_credit = dates[1];
    k->link = *l;
    k->have_link = 1;
    k->started = 1;
    k->opening = 1;
    if ((st = op_save_open(c, k, x, out)) != GZ_OK) return st;                               /* RULE-NODE:OP_SAVED_BEFORE_O2 */
    if ((st = ct_line(out, "chan-terms", k, NULL)) != GZ_OK) return st;
    if ((st = watch_outpoint(k, out, k->chan_txid, k->chan_vout, CHP_BURY)) != GZ_OK) return st;
    if ((st = log_line(out, "chan-opening", k, "role=member")) != GZ_OK) return st;
    if ((st = engine_result(c, k, gz_che_recv(&k->e, m, &p->out), "recv", out)) != GZ_OK) return st;
    return op_after(c, k, out);
}

/* A message for a channel opened in a round whose factory is not Live: only its opening's, each once and in order.
 * Anything wrong while it is partway ends it; once both commitments 0 are stored, nothing more is taken. */
static gz_status_t op_early(gz_node_t *c, chp_chan_t *k, const gz_event_t *ev, gz_action_list_t *out);
static gz_status_t op_message(gz_node_t *c, chp_chan_t *k, const gz_event_t *ev, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_che_msg_t *m = &p->msg;
    uint16_t kind = ev->u.message.kind;
    gz_bytes_t rec = ev->u.message.records;
    uint32_t dates[2] = {0, 0};
    const char *why;
    gz_status_t st;
    int bad = 0, said_tried = 0;
    uint64_t said_was = 0;
    if (!k->opening) return op_early(c, k, ev, out);
    if (op_over(c, k)) return op_fail(c, k, "round", out);                                   /* RULE-NODE:OP_ROUND_WAITS */
    if (held_bare(p, k)) return op_fail(c, k, "pay_held", out);
    if (kind > 1030) return op_fail(c, k, "order", out);                                     /* RULE-NODE:OP_ORDER */
    if (kind == 1026 && k->unsaved && !op_learn(c, k, kind, rec)) return op_fail(c, k, "keys", out);
    if (!decode(k, kind, rec, m)) return op_fail(c, k, "malformed", out);
    if (kind == 1024 || kind == 1026) {
        if ((why = open_refused(k, kind, rec, &bad, dates)) != NULL) return op_fail(c, k, why, out);
        if (k->unsaved) {   /* the host: both openings known */
            k->e.cfg.base.member = k->other_bp;
            memcpy(k->e.cfg.base.member_K, k->member_K, 33);
            if ((st = op_save_open(c, k, idx_by_id(p, k->channel_id), out)) != GZ_OK) return st;   /* RULE-NODE:OP_SAVED_BEFORE_O3 */
        }
        said_tried = said_take(k, kind, rec, &said_was);                                     /* RULE-NODE:OP_RESERVE_EVIDENCE */
    }
    if ((st = engine_result(c, k, gz_che_recv(&k->e, m, &p->out), "recv", out)) != GZ_OK) return st;
    if (said_tried && (st = said_settle(k, said_was, out)) != GZ_OK) return st;
    return op_after(c, k, out);
}

void gz_op_due(gz_node_t *c, const gz_sign_round_t *r)
{
    if (c->chp_on && r >= c->sign->rounds && r < c->sign->rounds + GZ_SIGN_MAX_ROUNDS)
        c->op_due |= 1u << (r - c->sign->rounds);
}

/* The channels round r will still open here: its members' (host) or this member's own, less those begun. */
static uint32_t op_to_come(const gz_node_t *c, const gz_sign_round_t *r)
{
    const chp_t *p = c->chp;
    uint32_t want, begun = 0;
    if (r->state == GZ_SIGN_ROUND_FREE || !r->def.design2 || r->def.purpose != 1) return 0;
    if (c->cfg.host ? r->state != GZ_SIGN_ROUND_ACTIVE
                    : r->ack_refused || r->why == GZ_SIGN_WHY_HOST_ABORT ||
                      (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED))
        return 0;
    want = c->cfg.host ? r->def.n_participants - 1u : 1u;
    for (uint32_t i = 0; i < CHP_IDX_MAX; i++)
        begun += p->idx[i].used && memcmp(p->idx[i].round_id, r->id, 32) == 0 && memcmp(p->idx[i].scope, r->def.outer_digest, 32) == 0 &&
                 (p->idx[i].state != 1u || find_id(c->chp, p->idx[i].channel_id));
    return begun < want ? want - begun : 0;
}

uint32_t gz_op_room(const gz_node_t *c, const uint8_t *but)
{
    const chp_t *p = c->chp;
    uint32_t n = 0, due = 0;
    if (!p) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_idx_t *x = p->ch[i].used && p->ch[i].in_round ? idx_by_id(c->chp, p->ch[i].channel_id) : NULL;
        n += !p->ch[i].used || (x && op_never(c, x)) || (but && p->ch[i].opening && memcmp(p->ch[i].scope, but, 32) == 0);
    }
    for (size_t i = 0; c->sign_on && c->sign && i < GZ_SIGN_MAX_ROUNDS; i++)
        if (!but || memcmp(c->sign->rounds[i].def.outer_digest, but, 32) != 0) due += op_to_come(c, &c->sign->rounds[i]);   /* RULE-NODE:OP_ROOM_DUE */
    return n > due ? n - due : 0;
}

int gz_op_member_full(const gz_node_t *c, const uint8_t scope[32])
{
    int i = gz_route_slot_by_scope(c, scope);
    const slot_t *s = i >= 0 ? &c->slots[i] : NULL;
    if (c->cfg.host || !c->chp_on || !s || s->kind != SLOT_KIND_LOBBY || s->host || !s->lobby.m.have_terms ||
        gz_tree_member_profile(&s->lobby.m.terms) != GZ_TREE_PROFILE_D2)
        return 0;
    return gz_op_room(c, scope) == 0;
}

/* Every reservation of the attempt, and the channel at it, unless its factory is Live. */
gz_status_t gz_op_gone(gz_node_t *c, void *arg, gz_action_list_t *out)
{
    const op_gone_t *g = arg;
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    int slot;
    for (uint32_t i = 0; i < CHP_IDX_MAX && st == GZ_OK; i++) {
        chp_idx_t *x = &p->idx[i];
        chp_chan_t *k = x->used ? find_id(p, x->channel_id) : NULL;
        if (!x->used || x->state == 3u || memcmp(x->scope, g->scope, 32) != 0 || (k && (!k->in_round || op_live_word(c, k)))) continue;
        if ((k && k->have_fund_op && memcmp(k->fund_op.txid, g->funding->txid, 32) == 0 && k->fund_op.vout == g->funding->vout) ||
            (g->round_id && memcmp(x->round_id, g->round_id, 32) == 0))
            st = op_retire(c, x, out);
    }
    slot = gz_route_slot_by_scope(c, g->scope);
    if (slot >= 0) c->sg_touched |= 1u << slot;   /* its view: a place again */
    return st;
}

/* A new channel's address (payment.md 1: an 8-byte word the host draws at random and never uses again): the random
 * port's draw mixed with this run and this channel, so that a port that repeats after a restore repeats none. */
static uint64_t op_alias_draw(gz_node_t *c, const chp_chan_t *k)
{
    uint8_t b[16 + 32 + 8 + 32 + 1], h[32];
    memcpy(b, "gazpacho/alias-1", 16);
    gz_put_u64(b + 48, c->incarnation);
    memcpy(b + 56, k->channel_id, 32);
    for (uint8_t n = 0; n < 8; n++) {
        uint64_t a;
        c->ports.random.fill(c->ports.random.ctx, GZ_RANDOM_ORDINARY, b + 16, 32);
        b[88] = n;
        gz_ch_sha256(b, sizeof b, h);
        a = gz_get_u64(h);
        if (op_alias_free(c, k, a)) return a;
    }
    return 0;
}

/* Channel k's own funding is Live: said once, on record (journal.md 9.2), before anything follows from it. */
static gz_status_t op_set_live(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    gz_status_t st;
    if (k->role == GZ_CH_SIDE_HOST && !(k->live.alias = op_alias_draw(c, k)))
        return k->live.refused = GZ_UNUSABLE_NO_ADDRESS, log_line(out, "chan-live-refused", k, "why=alias");
    k->live.refused = 0;
    k->live.have = 1;
    k->live.due = 1;
    if ((st = save_live(c, k, out)) != GZ_OK) return st;                                     /* RULE-NODE:OP_LIVE_SAVED */
    return log_line(out, "chan-live", k, NULL);
}

/* A channel opened in a round, over the funding *op of lobby `scope`, not yet known Live and with its commitments 0. */
static int op_becomes_live(const chp_chan_t *k)
{
    return k->used && k->in_round && k->have_fund_op && !k->live.have && op_commit0(k);      /* RULE-NODE:OP_LIVE_ONCE */
}

gz_status_t gz_op_live(gz_node_t *c, void *arg, gz_action_list_t *out)
{
    const op_gone_t *g = arg;
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!op_becomes_live(k) || memcmp(k->scope, g->scope, 32) != 0 ||
            memcmp(k->fund_op.txid, g->funding->txid, 32) != 0 || k->fund_op.vout != g->funding->vout)
            continue;                                                                        /* RULE-NODE:OP_LIVE_OWN_FUNDING */
        if (gz_fd_funding_word(c, k->scope, &k->fund_op) != GZ_FD_W_LIVE) {   /* no room under the guard: never followed */
            k->live.refused = GZ_UNUSABLE_UNGUARDED;
            st = log_line(out, "chan-live-refused", k, "why=unguarded");                     /* RULE-NODE:OP_LIVE_GUARDED */
            continue;
        }
        k->live.shown = 1;                                                                   /* RULE-NODE:SINCE_LIVE_NOW */
        st = op_set_live(c, k, out);
    }
    return st;
}

/* The start: a funding saved Live whose channels are not (a wallet killed between two batches, or an older program's). */
static gz_status_t op_live_at_start(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        int word;
        if (!op_becomes_live(k)) continue;
        word = gz_fd_funding_word(c, k->scope, &k->fund_op);
        if (word == GZ_FD_W_LIVE || word == GZ_FD_W_UNSURE) st = op_set_live(c, k, out);     /* RULE-NODE:OP_LIVE_AT_START */
        else if (word == GZ_FD_W_STOPPED && gz_fund_guard_state(c->fund, k->scope, NULL) == GZ_FUND_G_UNGUARDED)
            k->live.refused = GZ_UNUSABLE_UNGUARDED;
    }
    return st;
}

/* O1 to participant c->op_pos of the round at c->op_round (R5), once: its reservation is saved first. A member with
 * no connection now is asked again at the signing engine's next tick, until the round's step timeout. */
static gz_status_t op_host_open(gz_node_t *c, int eng, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_sign_round_t *r = &c->sign->rounds[c->op_round];
    int i = gz_route_slot_by_scope(c, r->def.outer_digest), why_no = 0, held = 0, conn;
    const char *why = NULL;
    chp_idx_t want, *x;
    chp_chan_t *k;
    gz_link_t l;
    uint32_t ci = 0;
    gz_status_t st;
    (void)eng;
    for (uint32_t n = 0; n < CHP_IDX_MAX; n++)
        if (p->idx[n].used && p->idx[n].pos == c->op_pos && memcmp(p->idx[n].round_id, r->id, 32) == 0 &&
            memcmp(p->idx[n].scope, r->def.outer_digest, 32) == 0)
            return GZ_OK;                                                                    /* RULE-NODE:OP_O1_ONCE */
    if (i < 0 || !c->slots[i].host || !c->cfg.keys.host_pub || !c->cfg.keys.host_pub(c->cfg.keys.ctx, l.local.key)) {
        op_tell(c, OP_FAILED, 0, r->id);
        return GZ_OK;
    }
    memcpy(l.remote.key, r->def.participants[c->op_pos].contribution_key, 33);
    conn = np_conn_find(c, &l);
    if (conn < 0 || !c->np.conns[conn].connected || c->np.conns[conn].closing) return GZ_OK;
    memset(&want, 0, sizeof want);
    if (memcmp(c->op_held, r->id, 32) != 0) {   /* TH-3: the host's signer holds the tree before its first c */
        if ((st = gz_chp_hold(c, r, c->slots[i].key_epoch, c->slots[i].key_index, "r4", &held, out)) != GZ_OK) return st;
        if (held) memcpy(c->op_held, r->id, 32);
        else why = "hold";                                                                   /* RULE-NODE:OP_HOST_HOLDS */
    }
    if (!why && !gz_ct_leaf_id(c, r, c->op_pos, want.channel_id)) why = "leaf";
    if (!why) {
        memcpy(want.scope, r->def.outer_digest, 32);
        memcpy(want.round_id, r->id, 32);
        want.epoch = c->slots[i].key_epoch;
        want.key_index = c->slots[i].key_index;
        want.pos = c->op_pos;
        if ((st = chp_index_reserve(c, &want, &ci, &why_no, out)) != GZ_OK) return st;       /* RULE-NODE:OP_RESERVED_BEFORE_O1 */
        if (why_no != CHP_IDX_OK) why = "index";
    }
    if (why) {
        op_tell(c, OP_FAILED, 0, r->id);
        return idx_line(out, "chan-open-refused", r->def.outer_digest, c->slots[i].key_epoch, ci, why);
    }
    x = idx_by_id(p, want.channel_id);
    if (!(k = take_slot(c))) why = "too_many_channels";
    else if (!(why = op_channel(c, k, x, r)) && !activate(c, k, NULL)) why = "bind";
    if (why) {
        if (k) wipe(k, sizeof *k);
        op_tell(c, OP_FAILED, 0, r->id);
        return idx_line(out, "chan-open-refused", x->scope, x->epoch, x->c, why);
    }
    k->used = 1;
    k->link = l;
    k->have_link = 1;
    k->started = 1;
    k->opening = 1;
    k->unsaved = 1;
    if ((st = ct_line(out, "chan-terms", k, NULL)) != GZ_OK) return st;
    if ((st = log_line(out, "chan-opening", k, "role=host")) != GZ_OK) return st;
    if ((st = engine_result(c, k, gz_che_start(&k->e, &p->out), "start", out)) != GZ_OK) return st;
    return op_after(c, k, out);
}

static gz_status_t op_sweep(gz_node_t *c, int eng, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    (void)eng;
    for (uint32_t i = 0; i < CHP_IDX_MAX && st == GZ_OK; i++)
        if (op_never(c, &p->idx[i])) st = op_retire(c, &p->idx[i], out);
    for (int i = 0; !c->cfg.host && i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++)
        if (p->ch[i].used && p->ch[i].opening && op_over(c, &p->ch[i])) st = op_fail(c, &p->ch[i], "round", out);
    c->n_op = 0;   /* a round that is over is told nothing */
    return st;
}

static int op_sweep_due(const gz_node_t *c)
{
    for (uint32_t i = 0; c->cfg.host && i < CHP_IDX_MAX; i++)
        if (op_never(c, &c->chp->idx[i])) return 1;
    for (int i = 0; !c->cfg.host && i < GZ_NODE_MAX_CHANNELS; i++)
        if (c->chp->ch[i].used && c->chp->ch[i].opening && op_over(c, &c->chp->ch[i])) return 1;   /* RULE-NODE:OP_ENDS_WITH_ROUND */
    return 0;
}

/* The start: every opening the last run left partway has failed (OF-5). */
static gz_status_t op_start_ends(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = c->cfg.host ? op_sweep(c, ENG_CHAN, out) : GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        chp_idx_t *x = k->used && k->in_round ? idx_by_id(p, k->channel_id) : NULL;
        if (!x || k->role != GZ_CH_SIDE_MEMBER || (k->have_snap && k->snap.own_n != GZ_CHE_NONE)) continue;
        if ((st = log_line(out, "chan-open-failed", k, "why=restart")) == GZ_OK) st = op_retire(c, x, out);   /* RULE-NODE:OP_RESTART_ENDS */
    }
    return st;
}

static gz_status_t op_tell_sign(gz_node_t *c, int eng, gz_action_list_t *out)
{
    const op_tell_t *t = &c->op_tell[c->op_cur];
    gz_status_t st = GZ_OK;
    (void)eng;
    c->sg_out = out;
    c->sg_line_st = GZ_OK;
    if (t->what == OP_FAILED) st = gz_sign_opening_failed(c->sign, t->round_id, t->j, out);
    else {
        gz_sign_opening_step(c->sign, t->round_id);
        for (size_t i = 0; t->what == OP_STORED && i < GZ_SIGN_MAX_ROUNDS; i++)
            if (gz_sign_waits_opening(c->sign, &c->sign->rounds[i]) && memcmp(c->sign->rounds[i].id, t->round_id, 32) == 0) {
                st = gz_sign_commit0_stored(c->sign, c->sign->rounds[i].def.outer_digest, out);
                break;
            }
    }
    c->sg_out = NULL;
    return st == GZ_OK ? c->sg_line_st : st;
}

static gz_status_t op_live_go(gz_node_t *c, int eng, gz_action_list_t *out);
/* 1 if a Live channel is to be re-established now. One that waits again (its funding reorganised away) is due once more
 * when the funding is back. */
static int op_live_due(gz_node_t *c)
{
    int due = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &c->chp->ch[i];
        if (!k->used || !k->in_round || !k->live.have) continue;
        if (op_waits(c, k)) k->live.due = 1;                                                 /* RULE-NODE:OP_LIVE_AGAIN */
        else due |= k->live.due;
    }
    return due;
}

gz_status_t gz_op_drain(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    if (!c->chp_on || !c->sign_on) return GZ_OK;
    for (uint32_t i = 0; c->cfg.host && i < GZ_SIGN_MAX_ROUNDS && st == GZ_OK; i++) {
        const gz_sign_round_t *r = &c->sign->rounds[i];
        size_t told = c->n_op;
        if (!(c->op_due >> i & 1u)) continue;
        for (uint16_t j = 1; j < r->def.n_participants && st == GZ_OK && gz_sign_waits_opening(c->sign, r); j++) {
            if (c->n_op > told && c->op_tell[c->n_op - 1].what == OP_FAILED) break;         /* one failed: none after it (OF-1) */
            c->op_round = (uint8_t)i;
            c->op_pos = (uint8_t)j;
            st = gz_c_own_bracket(c, ENG_CHAN, op_host_open, out);
        }
    }
    c->op_due = 0;
    for (c->op_cur = 0; c->op_cur < c->n_op && st == GZ_OK; c->op_cur++) st = gz_c_own_bracket(c, ENG_SIGN, op_tell_sign, out);
    c->n_op = 0;
    c->op_due = 0;   /* what the calls above noted is asked again at the next tick */
    if (st == GZ_OK && op_sweep_due(c)) st = gz_c_own_bracket(c, ENG_CHAN, op_sweep, out);
    if (st == GZ_OK && op_live_due(c)) st = gz_c_own_bracket(c, ENG_CHAN, op_live_go, out);
    if (st == GZ_OK && c->n_sq) st = gz_sg_drain(c, out);
    return st;
}

/* The other side's channel_reestablish, come before this side can send its own (its factory not yet Live here, or no
 * tip): kept, the latest only, and taken after ours. */
static void reest_keep(chp_chan_t *k, const gz_che_msg_t *m)
{
    k->reest_msg.have = 1;
    k->reest_msg.id = m->id;
    k->reest_msg.amount = m->amount;
    memcpy(k->reest_msg.secret, m->secret, 32);
    memcpy(k->reest_msg.vnonce, m->vnonce, 66);
}

/* The other side's channel_reestablish was taken or kept on this connection, and a channel_ready follows it while ours
 * waits (our funding reorganised away between the two): kept too, and judged when it is taken. */
static void ready_keep(chp_chan_t *k, const gz_che_msg_t *m)
{
    k->ready_msg.have = 1;
    k->ready_msg.alias = m->amount;
    memcpy(k->ready_msg.point, m->point, 33);
    memcpy(k->ready_msg.vnonce, m->vnonce, 66);
}

/* A message for a completed channel whose factory is not Live here. The two sides see the same burial at different
 * times, so the first one's channel_reestablish is kept. channel_ready answers one of ours, so it is kept only when
 * ours went out on this connection; everything else comes later. */
static gz_status_t op_early(gz_node_t *c, chp_chan_t *k, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_che_msg_t *m = &P(c)->msg;
    const uint16_t kind = ev->u.message.kind;
    if ((kind == 1048 || (kind == 1032 && k->reest_sent)) && op_commit0(k) &&                /* RULE-NODE:OP_READY_ANSWERS */
        decode(k, kind, ev->u.message.records, m)) {
        /* the connection is the peer event's to say (on_peer), never a message's: one that comes late, of a connection
         * that is gone, gives none back: RULE-NODE:OP_EARLY_NO_LINK */
        if (kind == 1032) ready_keep(k, m);
        else reest_keep(k, m);                                                               /* RULE-NODE:OP_REEST_KEPT */
        return log_line(out, kind == 1032 ? "chan-ready-kept" : "chan-reest-kept", k, NULL);
    }
    if (kind == 1052 && k->in_round && !k->active) {   /* not bound yet: nothing to stop, and it is stopped as it is bound */
        k->stop_early = 1;                                                                   /* RULE-NODE:STOP_EARLY_KEPT */
        return log_line(out, "chan-stop-kept", k, NULL);
    }
    k->dropped++;
    return log_line(out, "chan-drop", k, "why=not-live");                                    /* RULE-NODE:OP_NOT_LIVE */
}

/* channel_ready with the payment address `alias`, 0 from a member (decode). The host's names it (payment.md 1): the
 * first one taken gives it, for good, and no two channels have one. Taken by the engine, it is saved before anything
 * uses it. */
static gz_status_t ready_take(gz_node_t *c, chp_chan_t *k, const gz_che_msg_t *in, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const uint64_t alias = in->amount;
    const uint8_t was = k->e.p.reest;
    gz_status_t st;
    if (k->role == GZ_CH_SIDE_MEMBER &&
        (!k->in_round || k->live.alias ? alias != chan_alias(k)                              /* RULE-NODE:READY_SAME_ALIAS */
                                       : !op_alias_free(c, k, alias))) {                     /* RULE-NODE:READY_ALIAS_FREE */
        k->dropped++;
        return log_line(out, "chan-drop", k, "why=alias");
    }
    if (paid_slot(p, k)) {
        memset(&p->wire, 0, sizeof p->wire);
        p->wire.m = *in;
        pay_link(p, k);
        st = pay_recv(c, k, out);
    } else {
        st = engine_result(c, k, gz_che_recv(&k->e, in, &p->out), "recv", out);
    }
    if (st != GZ_OK) return st;
    if (was == GZ_CHE_REEST_READY && !k->e.p.reest) {
        if (k->role == GZ_CH_SIDE_MEMBER && k->in_round && !k->live.alias) {
            k->live.alias = alias;
            if ((st = save_live(c, k, out)) != GZ_OK) return st;                             /* RULE-NODE:READY_ALIAS_SAVED */
            if (paid_slot(p, k)) p->pcfg.ch[slot_of(p, k)].alias = p->pay.cfg.ch[slot_of(p, k)].alias = alias;
        }
        if ((st = log_line(out, "chan-ready", k, NULL)) != GZ_OK) return st;
    }
    return paid_slot(p, k) ? pay_commit_all(c, out) : commit_if_due(c, k, out);
}

/* ---- a channel that is stopped, and who is told (channel.md 12.2, 12.3; exit.md CH-21) ---- */

/* Channel k opened in its round, stopped now in memory: it adds, takes, signs and re-establishes nothing more. */
static void chan_stop(chp_chan_t *k, uint8_t why)
{
    if (!k->in_round || k->opening || !k->active || k->e.p.failed || k->e.p.stopped) return;
    if ((k->role == GZ_CH_SIDE_HOST ? gz_che_host_stop(&k->e) : gz_che_closing(&k->e)) != GZ_CHE_OK) return;
    k->stop_why = why;
    k->stop_due = 1;
    k->reest_wait = 0;
}

/* CH-21 (channel.md 12.3): a channel that was here before a restore may be an old state of itself. Told the other side,
 * its numbers would be answered as an old state's; run, it could sign over one. It is stopped as soon as it is bound. */
static void stop_restored(chp_chan_t *k)
{
    if (!k->in_round || !k->active || !k->from_backup || k->stop_why == CHP_STOP_RESTORED || !op_commit0(k)) return;
    chan_stop(k, CHP_STOP_RESTORED);                                                         /* RULE-NODE:RESTORED_STOPS */
    if (k->e.p.stopped) k->stop_why = CHP_STOP_RESTORED, k->stop_due = 1;   /* stopped before the backup: for this reason now */
}

static gz_status_t stop_save(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    gz_status_t st = save_batch(c, k, 0, &k->e.p, NULL, out);                                /* RULE-NODE:STOP_SAVED_FIRST */
    if (st != GZ_OK) return st;
    k->stop_due = 0;
    return log_line(out, "chan-stopped", k, k->stop_why == CHP_STOP_RESTORED ? "what=restored" : "what=other_side");
}

/* The other side's close_request, for a channel opened in its round: this side stops too, whatever it waits for (its
 * funding's burial, a tip, the other side's channel_reestablish), so that nothing is paid into a channel the other side
 * will not run. The number of the other side's state is not known (safety-rule.md H22). A second one changes nothing. */
static gz_status_t stop_heard(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chan_stop(k, CHP_STOP_OTHER);
    return k->stop_due ? stop_save(c, k, out) : GZ_OK;
}

static int chan_connected(const gz_node_t *c, const chp_chan_t *k)
{
    const int i = k->have_link ? np_conn_find(c, &k->link) : -1;
    return i >= 0 && c->np.conns[i].connected && !c->np.conns[i].closing;
}

/* After every event: a stop not yet on record is saved, one a step as a close request's (CHP_LV_SAVES); then a restored
 * host says close_request to its member, once a connection. A restored member's goes by its close request (lv_after). */
static gz_status_t stop_after(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || !k->active || !k->stop_why) continue;
        if (k->stop_due) {
            if (p->lv_saves >= CHP_LV_SAVES) continue;
            p->lv_saves++;
            if ((st = stop_save(c, k, out)) != GZ_OK) break;
        }
        if (k->stop_why != CHP_STOP_RESTORED || k->role != GZ_CH_SIDE_HOST || k->stop_told || k->on_chain || !chan_connected(c, k)) continue;
        k->stop_told = 1;                                                                    /* RULE-NODE:STOP_TOLD_ONCE */
        memset(&p->msg, 0, sizeof p->msg);
        p->msg.type = GZ_CHE_MSG_CLOSE;
        st = send_msg(c, k, &p->msg, out);
    }
    return st;
}

/* What the person is shown of a channel that carries no payment although its factory is Live (local-api.md 11.4): code
 * and reason, 0 nothing. A restored member's is at risk until the channel output's spend is buried (exit.md 6.7). */
static uint8_t chan_notice_of(gz_node_t *c, const chp_chan_t *k, uint8_t *why)
{
    const gz_xe_t *x;
    *why = 0;
    if (!k->used || !k->in_round || (k->role == GZ_CH_SIDE_MEMBER && k->on_chain && k->fund_seen && k->fund_conf >= CHP_BURY)) return 0;
    if ((x = gz_xs_find(c, k->scope)) != NULL && x->ended) return 0;
    if (!k->live.have) *why = k->live.refused;
    else if (k->stop_why == CHP_STOP_RESTORED) {
        if (k->role == GZ_CH_SIDE_MEMBER) return GZ_ATT_RESTORED_CHANNEL_AT_RISK;
        *why = GZ_UNUSABLE_RESTORED;
    } else if (k->stop_why == CHP_STOP_OTHER) *why = GZ_UNUSABLE_OTHER_SIDE;
    else if (k->live.unbound) *why = GZ_UNUSABLE_NOT_BOUND;
    return *why ? GZ_ATT_CHANNEL_NOT_USABLE : 0;
}

static gz_status_t chan_notice(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        uint8_t why, name[32], code = chan_notice_of(c, k, &why);
        if (k->stop_due) continue;   /* channel.md 12.3: on record first; its save is a later step's: RULE-NODE:STOP_SHOWN_SAVED */
        if (code == k->att_code && why == k->att_why) continue;
        chp_name(k, name);
        if (k->att_code && k->att_code != code)
            st = gz_view_attention_channel(c, k->scope, name, k->att_code, 0, 1, out);       /* RULE-NODE:NOTICE_WITHDRAWN */
        if (st == GZ_OK && code) st = gz_view_attention_channel(c, k->scope, name, code, why, 0, out);
        k->att_code = code;
        k->att_why = why;
    }
    return st;
}

/* ---- events ------------------------------------------------------------- */

/* A channel an attempt left complete and unbound: another attempt's tree is the signer's (op_park). */
static int op_parked(const chp_chan_t *k) { return k->in_round && k->have_snap; }

static gz_status_t on_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_bytes_t v;
    chp_chan_t *k;
    gz_status_t st;
    int said_tried = 0;
    uint64_t said_was = 0;
    gz_che_msg_t *m = &p->msg;
    uint16_t kind = ev->u.message.kind;
    /* B9b: the host's open_channel for a channel of a round this member signed (O1) */
    if (kind == 1024 && !c->cfg.host && fix(ev->u.message.records, 2, 32, &v) && !find_id(p, v.data) && idx_by_id(p, v.data))
        return op_member_open(c, ev, idx_by_id(p, v.data), out);
    if (!fix(ev->u.message.records, 2, 32, &v) || !(k = find_id(p, v.data)) || (!k->active && !op_parked(k))) {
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
    if (!k->active) return op_early(c, k, ev, out);                                          /* RULE-NODE:OP_PARKED_KEEPS */
    if (kind == 1052 && k->in_round && !k->opening && !held_bare(p, k)) return stop_heard(c, k, out);   /* RULE-NODE:STOP_HEARD */
    if (k->in_round && (k->opening || op_waits(c, k))) return op_message(c, k, ev, out);
    /* the same lock as reestablish's, the other way: what came with a backup takes nothing either, whatever stopped it or did not */
    if (k->in_round && k->from_backup) {                                                /* RULE-NODE:RESTORED_TAKES_NONE */
        k->dropped++;
        return log_line(out, "chan-drop", k, "why=restored");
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
    /* Before our channel_reestablish only the host's own is taken, and kept (12.1; reest_go) */
    if (k->reest_wait) {
        if (m->type != GZ_CHE_MSG_REESTABLISH) {                                        /* RULE-NODE:REEST_WAIT_TAKES_ONE */
            k->dropped++;
            return log_line(out, "chan-drop", k, "why=no_tip");
        }
        reest_keep(k, m);
        return GZ_OK;
    }
    /* The opening's terms (channel.md 8.3; B9-5): a refusal fails the opening (reason 131 in the round) */
    if (kind == 1024 || kind == 1026) {
        int bad = 0;
        uint32_t dates[2] = {0, 0};
        const char *why = open_refused(k, kind, ev->u.message.records, &bad, dates);
        if (why && bad) {
            k->dropped++;
            return log_line(out, "chan-drop", k, "why=malformed");
        }
        if (why) {
            text_t t;
            t_head(&t, "chan-open-refused", k);
            t_str(&t, " why=");
            t_str(&t, why);
            if ((st = log_text(out, &t)) != GZ_OK) return st;
            return engine_result(c, k, gz_che_abort(&k->e, &p->out), "open-refused", out);
        }
        /* rev280a L-4: the host's dates are kept only from the open_channel the engine takes, the first one
         * (its order rule, RULE:CH_OPEN_ORDER); a later one fails the channel and changes nothing */
        if (kind == 1024 && k->role == GZ_CH_SIDE_MEMBER && !k->e.p.failed && !(k->e.p.open_flags & 2)) {
            k->open_force_by = dates[0];   /* RULE-NODE:OPEN_DATES_FIRST_O1 */
            k->open_stop_credit = dates[1];
        }
        if (k->role == GZ_CH_SIDE_MEMBER) k->started = 1;   /* its accept_channel answers this open */
        said_tried = said_take(k, kind, ev->u.message.records, &said_was);
    }
    if (kind == 1032 && !held_bare(p, k)) return ready_take(c, k, m, out);
    if (paid_slot(p, k)) {
        /* through the payment engine (SL2-E2b), with the onion and the failure code */
        gz_pay_wire_t *w = &p->wire;
        memset(w, 0, sizeof *w);
        w->m = *m;
        if (kind == 1034 && gz_rec_find(ev->u.message.records, 12, &v) == 1) {
            if (v.len != GZ_PAY_ONION_LEN) {
                k->dropped++;
                return log_line(out, "chan-drop", k, "why=malformed");
            }
            memcpy(w->onion, v.data, GZ_PAY_ONION_LEN);
            w->has_onion = 1;
        }
        if (kind == 1038 && gz_rec_find(ev->u.message.records, 6, &v) == 1) {
            if (v.len != 2) {
                k->dropped++;
                return log_line(out, "chan-drop", k, "why=malformed");
            }
            w->fail_code = gz_get_u16(v.data);
        }
        pay_link(p, k);
        if ((st = pay_recv(c, k, out)) != GZ_OK) return st;
        if (said_tried && (st = said_settle(k, said_was, out)) != GZ_OK) return st;
        return pay_commit_all(c, out);
    }
    if (held_bare(p, k)) {
        k->dropped++;
        if (said_tried) (void)said_settle(k, said_was, NULL);
        return log_line(out, "chan-drop", k, "why=pay_held");   /* L-1 */
    }
    if ((st = engine_result(c, k, gz_che_recv(&k->e, m, &p->out), "recv", out)) != GZ_OK) return st;
    if (said_tried && (st = said_settle(k, said_was, out)) != GZ_OK) return st;
    return commit_if_due(c, k, out);
}

/* 12.1: channel_reestablish on channel k's connection, for a channel past its opening that runs. A member's engine
 * that was given no tip since the start refuses every payment (L8, WHY_ENV), and the host signs a payment together
 * with offering it: the refused one would stay in both logs until another commitment, and a second one would fail
 * the host's channel (7.4). So nothing is sent before the engine has its tip: until then the host, waiting for this
 * message, can offer and sign nothing. The engine is asked, not c->tip: once it has a tip it keeps it, and a tip
 * lost later holds nothing back. */
static gz_status_t reestablish(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    k->reest_wait = 0;
    /* what came with a backup says nothing of its state, whatever stopped it or did not: stop_restored comes first */
    if (k->in_round && k->from_backup) return log_line(out, "chan-reest-held", k, "why=restored");   /* RULE-NODE:REEST_NOT_RESTORED */
    /* B9b: a channel opened in its round, once its factory is Live */
    if (op_waits(c, k) || !k->active || k->e.p.own_n == GZ_CHE_NONE || k->e.p.other_n == GZ_CHE_NONE || k->e.p.failed || k->e.p.stopped)
        return GZ_OK;
    if (!room(k)) return log_line(out, "chan-watch-full", k, "what=reconnect");
    if (held_bare(p, k)) return log_line(out, "chan-drop", k, "why=pay_held");   /* L-1 */
    if (paid_slot(p, k)) pay_env(c);
    else chp_env(c, k);
    if (k->role == GZ_CH_SIDE_MEMBER && !k->e.env_set) {                                /* RULE-NODE:REEST_NEEDS_TIP */
        k->reest_wait = 1;
        pay_link(p, k);
        return log_line(out, "chan-reest-wait", k, "why=no_tip");
    }
#ifdef GZ_TEST_KINDS
    if (host_watches(k) && !k->lv_sync) {                                               /* RULE-NODE:HOST_REEST_NEEDS_WATCH */
        k->reest_wait = 1;
        pay_link(p, k);
        return log_line(out, "chan-reest-wait", k, "why=no_watch");
    }
#endif
    k->reest_sent = 1;
    pay_link(p, k);
    if (paid_slot(p, k))
        return pay_done(c, k, gz_pay_reconnect(&p->pay, (uint32_t)slot_of(p, k), &p->pout), GZ_CHE_OK, "reconnect", out);
    return engine_result(c, k, gz_che_reconnect(&k->e, &p->out), "reconnect", out);
}

/* A tip (`live` 0): every channel that waited for it is re-established now, and the host's channel_reestablish, if it
 * came meanwhile, is taken after ours, as if it had just arrived. The host sends it once a connection. With `live`,
 * the same for every channel op_live_go found due and connected; ours goes once a connection there too: a second one
 * would only be answered by a second one. */
static gz_status_t reest_go(gz_node_t *c, int live, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_che_msg_t *m = &p->msg;
        if (!k->used || (live ? !k->live_now : !k->reest_wait)) continue;
        k->live_now = 0;
        if (!(live && k->reest_sent))                                                   /* RULE-NODE:OP_REEST_ONCE */
            if ((st = reestablish(c, k, out)) != GZ_OK || k->reest_wait) continue;
        if (!k->reest_msg.have || k->e.p.reest != GZ_CHE_REEST_SENT) goto ready;            /* RULE-NODE:REEST_KEPT_TAKEN */
        k->reest_msg.have = 0;
        memset(m, 0, sizeof *m);
        m->type = GZ_CHE_MSG_REESTABLISH;
        m->id = k->reest_msg.id;
        m->amount = k->reest_msg.amount;
        memcpy(m->secret, k->reest_msg.secret, 32);
        memcpy(m->vnonce, k->reest_msg.vnonce, 66);
        if (paid_slot(p, k)) {   /* its commitment, if one is due, by the tick that follows */
            memset(&p->wire, 0, sizeof p->wire);
            p->wire.m = *m;
            st = pay_recv(c, k, out);
        } else if ((st = engine_result(c, k, gz_che_recv(&k->e, m, &p->out), "recv", out)) == GZ_OK) {
            st = commit_if_due(c, k, out);
        }
    ready:
        if (st != GZ_OK || !k->ready_msg.have || k->e.p.reest != GZ_CHE_REEST_READY) continue;
        k->ready_msg.have = 0;                                                          /* RULE-NODE:OP_READY_KEPT */
        memset(m, 0, sizeof *m);
        m->type = GZ_CHE_MSG_READY;
        m->amount = k->ready_msg.alias;
        memcpy(m->point, k->ready_msg.point, 33);
        memcpy(m->vnonce, k->ready_msg.vnonce, 66);
        st = ready_take(c, k, m, out);
    }
    return st;
}

static gz_status_t pay_resume(gz_node_t *c, gz_action_list_t *out);

/* A Live channel whose tree the signer does not hold: another attempt of its lobby came after it, was held instead,
 * and can never be funded now (H11). That one lets go, and this one is bound, at once. */
static gz_status_t op_bind_live(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_chan_port_t *port = c->cfg.chan;
    chp_idx_t *x = idx_by_id(p, k->channel_id);
    const gz_sign_round_t *r;
    const char *why = NULL;
    gz_status_t st = GZ_OK;
    int held = 0;
    if (!x || !k->ct.n) return GZ_OK;   /* the start refused its terms, and said so */
    /* its c refused at the start is asked again first: nothing is derived from one the signer has not recorded */
    if (x->refused && port->index(port->ctx, x->scope, x->epoch, x->key_index, x->c) != 0) return GZ_OK;
    x->refused = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++)
        if (p->ch[i].used && p->ch[i].opening && memcmp(p->ch[i].scope, k->scope, 32) == 0)
            st = op_fail(c, &p->ch[i], "superseded", out);                                   /* RULE-NODE:OP_LIVE_ENDS_OPENING */
    if (st != GZ_OK) return st;
    if ((r = op_hold_round(c, k->scope, x->round_id)) != NULL) {
        if ((st = gz_chp_hold(c, r, k->key_epoch, k->key_index, "r9", &held, out)) != GZ_OK || !held) return st;
    } else {   /* as at a start: whether it still binds is the signer's word */
        if ((st = op_park(c, k->scope, x->round_id, &why, out)) != GZ_OK) return st;
        if (why) return log_line(out, "chan-bind-refused", k, "at=live why=other");
        if ((st = hold_line(out, "chan-hold-missing", k->scope, x->round_id, "r9", "round")) != GZ_OK) return st;
    }
    if (!activate(c, k, NULL)) return log_line(out, "chan-bind-refused", k, "at=live");
    return log_line(out, "chan-bound", k, "at=live");
}

/* R9: each channel whose factory is Live is bound, joins the payment engine, and is re-established on its connection;
 * with both sides at commitment 0 each then says channel_ready. Without a connection the next one does it (on_peer). */
static gz_status_t op_live_go(gz_node_t *c, int eng, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    (void)eng;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || !k->in_round || !k->live.have || !k->live.due || op_waits(c, k)) continue;
        int opened = 0;
        k->live.due = 0;
        if (!k->active) st = op_bind_live(c, k, out);                                        /* RULE-NODE:OP_LIVE_BINDS */
        k->live.unbound = (uint8_t)!k->active;
        if (st != GZ_OK || !k->active) continue;
        stop_restored(k);                                                                    /* RULE-NODE:LIVE_RESTORED_STOPS */
        if (k->stop_early) chan_stop(k, CHP_STOP_OTHER);                                     /* RULE-NODE:STOP_EARLY_TAKEN */
#ifdef GZ_TEST_KINDS
        opened = pay_opens_now(c, k);                                                        /* RULE-NODE:PAY_AT_LIVE */
        if (host_watches(k) && (st = watch_outpoint(k, out, k->chan_txid, k->chan_vout, CHP_BURY)) != GZ_OK) break;   /* RULE-NODE:HOST_WATCH_AT_LIVE */
#endif
        if (p->pay_on && !p->pay_held && (opened || !paid_slot(p, k))) {                     /* RULE-NODE:OP_LIVE_PAYS */
            if (!p->pay_ready) st = pay_resume(c, out);
            else if (!pay_setup(c, k)) st = log_line(out, "pay-not-set-up", k, NULL);
        }
        k->live_now = (uint8_t)(k->have_link != 0);
    }
    if (st == GZ_OK) st = reest_go(c, 1, out);
    if (st == GZ_OK) st = stop_after(c, out);
    return st == GZ_OK ? chan_notice(c, out) : st;
}

static gz_status_t on_peer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || memcmp(ev->u.peer.link.remote.key, k->peer.key, 33) != 0) continue;
        if (k->opening) {   /* OF-5: partway, and the connection its nonces were sent on is gone */
            st = op_fail(c, k, "link", out);                                                 /* RULE-NODE:OP_LINK_ENDS */
            continue;
        }
        if (ev->kind == GZ_EVENT_PEER_DISCONNECTED) {
            if (k->have_link && np_same_link(&k->link, &ev->u.peer.link)) {
                k->have_link = 0;
                k->reest_wait = 0;
                k->reest_sent = 0;
                gz_lv_link_down(&k->lv);
            }
            pay_link(p, k);
            continue;
        }
        k->link = ev->u.peer.link;
        k->have_link = 1;
        gz_lv_link_down(&k->lv);   /* a new connection: a saved close request is sent on it once (lv_after) */
        k->stop_told = 0;
        k->reest_sent = 0;
        k->ready_msg.have = 0;
        k->reest_msg.have = 0;     /* what came on an earlier connection is not this one's: RULE-NODE:REEST_KEPT_LINK */
        pay_link(p, k);
        st = reestablish(c, k, out);   /* 12.1: a channel past its opening re-establishes on every connection */
    }
    if (st == GZ_OK) st = pay_views(c, 0, out);   /* the peer's presence */
    return st;
}

static int is_funding(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    return vout == k->chan_vout && memcmp(txid, k->chan_txid, 32) == 0;                    /* RULE-NODE:CT_IS_OUTPUT */
}

static int claim_waits(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout);
static int entry_needs(const gz_chw_file_t *f, const gz_chw_entry_t *e, const uint8_t txid[32], uint32_t vout);
static int entry_has_pen(const gz_chw_entry_t *e, uint32_t pen);

/* The confirmed breach's entry in the penalty file (channel.md 10.3b rule 8), NULL when none is confirmed. */
static const gz_chw_entry_t *lead_entry(const chp_chan_t *k)
{
    return k->have_lead ? gz_chw_find(k->file, k->lead) : NULL;
}

/* Whether the outpoint is one a KEPT commitment's answer needs watched, the input of one of its penalties
 * (channel.md 10.3b rule 8). Kept: the confirmed breach (which may have no place in the table) and every
 * recorded breach. */
static int watch_held(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    const gz_chw_entry_t *e = lead_entry(k);
    if (e && entry_needs(k->file, e, txid, vout)) return 1;
    for (uint32_t i = 0; i < k->n_breach; i++)
        if ((e = gz_chw_find(k->file, k->breach[i])) != NULL && entry_needs(k->file, e, txid, vout)) return 1;
    return 0;
}

/* The same for penalty `pen` of the file: one of a kept commitment's. */
static int pen_held(const chp_chan_t *k, uint32_t pen)
{
    const gz_chw_entry_t *e = lead_entry(k);
    if (e && entry_has_pen(e, pen)) return 1;
    for (uint32_t i = 0; i < k->n_breach; i++)
        if ((e = gz_chw_find(k->file, k->breach[i])) != NULL && entry_has_pen(e, pen)) return 1;
    return 0;
}

/* ROOM FOR A KEPT COMMITMENT'S WATCH (channel.md 10.3b rule 8): no slot is free and the outpoint is one a
 * recorded or the confirmed commitment's answer needs. Then a slot is held for a commitment that is neither
 * (it was the confirmed one over the table until another was reported confirmed): CHP_CH_WATCHES counts the
 * channel output's slot, the claims' and CHP_BREACH_WATCHES for each of CHP_ROOM kept commitments. That slot
 * gives way, the first taken first: never the channel output's, one a locked-watcher claim waits on, or one a
 * kept commitment needs. *at is the freed slot, unchanged when there is none (the caller says chan-watch-cap). */
static gz_status_t watch_room(chp_chan_t *k, gz_action_list_t *out, const uint8_t txid[32], uint32_t vout, uint32_t *at)
{
    gz_action_t a = {.kind = GZ_ACTION_UNWATCH};
    if (!watch_held(k, txid, vout)) return GZ_OK;
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++) {
        const uint8_t *w = k->watched[i];
        uint32_t wv = gz_get_u32(w + 32);
        if (is_funding(k, w, wv) || claim_waits(k, w, wv) || watch_held(k, w, wv)) continue;
        memcpy(a.u.unwatch.what.txid, w, 32);
        a.u.unwatch.what.vout = wv;
        k->ev_watch++;   /* the caller takes the slot at once */
        *at = i;
        return gz_action_list_add(out, &a);
    }
    return GZ_OK;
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
        gz_status_t st;
        if (free_at == CHP_CH_WATCHES && (st = watch_room(k, out, txid, vout, &free_at)) != GZ_OK) return st;
        if (free_at == CHP_CH_WATCHES) return log_line(out, "chan-watch-cap", k, NULL);
        memcpy(k->watched[free_at], op, 36);
        k->watch_used[free_at] = 1;
    }
    memcpy(a.u.watch_outpoint.outpoint.txid, txid, 32);
    a.u.watch_outpoint.outpoint.vout = vout;
    a.u.watch_outpoint.depth = depth;
    a.u.watch_outpoint.first = is_funding(k, txid, vout);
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
        const gz_chw_pen_t *q = &k->file->pen[k->retry[j].pen];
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

/* The breach by revoked commitment `txid` among those answered: its place, -1 if not. */
static int breach_at(const chp_chan_t *k, const uint8_t txid[32])
{
    for (uint32_t i = 0; i < k->n_breach; i++)
        if (memcmp(k->breach[i], txid, 32) == 0) return (int)i;
    return -1;
}

/* Whether penalty `pen` of the file is one of entry e's (a revoked commitment's own ladders): e->count of them
 * from e->first (a pen before it wraps to a large number). */
static int entry_has_pen(const gz_chw_entry_t *e, uint32_t pen)
{
    return (uint32_t)(pen - e->first) < e->count;
}

/* Whether the answer to entry e's revoked commitment needs the outpoint watched: the input of one of its
 * penalties (that commitment's to_local, a payment output of it, an HTLC transaction's output 0). */
static int entry_needs(const gz_chw_file_t *f, const gz_chw_entry_t *e, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t j = 0; j < e->count; j++) {
        const gz_chw_pen_t *q = &f->pen[e->first + j];
        if (q->prev_vout == vout && memcmp(q->prev_txid, txid, 32) == 0) return 1;
    }
    return 0;
}

/* ANOTHER SPENDER IS FINAL (channel.md 10.3b): `spender` spent the funding output CHP_BURY deep, so the chain
 * has chosen it and every breach recorded for another transaction is over: those are forgotten, their penalties
 * no longer sent and their watches freed. What `spender`'s own answer holds, if it is a breach itself, stays:
 * its penalties in the resend set and the watches they need. The funding output stays watched. Called for
 * nothing less than CHP_BURY confirmations (on_spent), so no report that is not final ever comes here. */
static gz_status_t breach_final(chp_chan_t *k, const uint8_t spender[32], gz_action_list_t *out)
{
    const gz_chw_entry_t *keep = gz_chw_find(k->file, spender);
    gz_status_t st = GZ_OK;
    uint32_t n = 0;
    k->have_lead = 0;   /* the chain has chosen: a final revoked commitment is named the confirmed one again (on_spent) */
    for (uint32_t i = 0; i < k->n_breach; i++)
        if (memcmp(k->breach[i], spender, 32) == 0) memmove(k->breach[n++], k->breach[i], 32);
    if (n == k->n_breach) return GZ_OK;   /* no breach but the final spender's own: nothing is given up */
    k->n_breach = n;
    for (uint32_t i = 0; i < k->n_retry;) {
        if (keep && entry_has_pen(keep, k->retry[i].pen)) i++;
        else k->retry[i] = k->retry[--k->n_retry];
    }
    for (uint32_t i = 0; i < CHP_CH_WATCHES && st == GZ_OK; i++) {
        uint8_t txid[32];
        uint32_t vout;
        if (!k->watch_used[i]) continue;
        memcpy(txid, k->watched[i], 32);
        vout = gz_get_u32(k->watched[i] + 32);
        if (is_funding(k, txid, vout)) continue;
        if (keep && entry_needs(k->file, keep, txid, vout)) continue;
        st = unwatch(k, out, txid, vout);
    }
    if (st == GZ_OK) st = log_line(out, "chan-breach-dropped", k, NULL);
    return st;
}

/* Another spender of the funding output that is NOT final, while a breach is answered: nothing changes, said. */
static gz_status_t breach_kept(chp_chan_t *k, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    text_t t;
    t_head(&t, "chan-breach-kept", k);
    t_str(&t, " breaches=");
    t_u64(&t, k->n_breach);
    t_str(&t, " spender=");
    t_txid(&t, ce->txid);
    t_str(&t, " conf=");
    t_u64(&t, ce->confirmations);
    return log_text(out, &t);
}

/* The fee cap's verdict on penalty `pen` of the spend being handled (GZ_FC_*; a GZ_FC_ASK one is recorded and
 * never sent). A penalty not judged is refused (fail closed; never: every one broadcast is judged first). */
static int spend_verdict(const chp_t *p, uint32_t pen)
{
    for (uint32_t j = 0; j < p->spend_np && j < GZ_CHW_MAX_ACT; j++)
        if (p->spend_pen[j] == pen) return p->spend_verdict[j];
    return GZ_FC_ASK;
}

/* ROOM FOR A KEPT COMMITMENT'S PENALTY (channel.md 10.3b rule 8): the resend set is full and `pen` is one of a
 * recorded breach's or of the confirmed breach's. The set holds CHP_ROOM commitments' worst case and a kept
 * commitment's penalties are at most GZ_CH_MAX_PENALTY (gz_chw_add refuses a longer entry), so a full set
 * without `pen` holds a penalty of a commitment that is neither recorded nor the confirmed one (it was the
 * confirmed one over the table until another was reported confirmed). That one gives way, the last queued
 * first. Nothing of a recorded breach or of the confirmed one ever does. A penalty of any other commitment
 * finds no room made: the caller says chan-retry-full, and it is sent at this report as before. */
static void retry_room(chp_chan_t *k, uint32_t pen)
{
    if (k->n_retry < CHP_RESENDS || !pen_held(k, pen)) return;
    for (uint32_t i = k->n_retry; i-- > 0;) {
        if (pen_held(k, k->retry[i].pen)) continue;
        k->retry[i] = k->retry[--k->n_retry];
        k->ev_retry++;
        return;
    }
}

/* Penalty `pen` is kept to be sent at every tip (H-1). 0 when the resend set has no room for it: the caller
 * says so. A recorded breach's and the confirmed breach's always have room (CHP_RESENDS; retry_room). */
static int queue_penalty(chp_chan_t *k, uint32_t pen)
{
    uint32_t i;
    for (i = 0; i < k->n_retry; i++)
        if (k->retry[i].pen == pen) return 1;
    retry_room(k, pen);
    if (k->n_retry >= CHP_RESENDS) return 0;
    k->retry[k->n_retry].pen = pen;
    k->retry[k->n_retry].conf = 0;
    k->n_retry++;
    return 1;
}

/* Whether channel k holds a watch slot for the outpoint. */
static int is_watched(const chp_chan_t *k, const uint8_t txid[32], uint32_t vout)
{
    for (uint32_t i = 0; i < CHP_CH_WATCHES; i++)
        if (k->watch_used[i] && gz_get_u32(k->watched[i] + 32) == vout && memcmp(k->watched[i], txid, 32) == 0) return 1;
    return 0;
}

/* THE WATCH ON A KEPT PENALTY'S INPUT WAS ASKED AGAIN (review of #427, b-2): the chain view starts that outpoint
 * from nothing and tells what it finds, so an "unspent" for a confirmation it told before the request never
 * comes. The penalty therefore rests on nothing told before the request: it is sent at the tips until the answer
 * names one of the member's own rungs with a confirmation again (note_input). This is the normal course at each
 * depth report of its commitment, not only a reorganisation's; and it is done also when the request found no
 * slot (chan-watch-cap): sending is the safe side. */
static void asked_again(chp_chan_t *k, uint32_t pen)
{
    for (uint32_t i = 0; i < k->n_retry; i++)
        if (k->retry[i].pen == pen) {
            k->retry[i].conf = 0;
            return;
        }
}

/* Penalty `pen` is sent now and, with `keep`, kept to be sent at every tip (H-1), with a watch on its input to
 * the burial depth. Without `keep` (a revoked commitment over CHP_BREACHES) it is sent this once and takes no
 * slot. */
static gz_status_t send_penalty(chp_chan_t *k, gz_action_list_t *out, uint32_t pen, uint64_t cap, int verdict, int keep)
{
    const gz_chw_pen_t *q = &k->file->pen[pen];
    gz_action_t b = {.kind = GZ_ACTION_BROADCAST};
    gz_status_t st;
    text_t t;
    if (keep) {
        if (!queue_penalty(k, pen) && (st = log_line(out, "chan-retry-full", k, NULL)) != GZ_OK) return st;
        if ((st = watch_outpoint(k, out, q->prev_txid, q->prev_vout, CHP_BURY)) != GZ_OK) return st;
        asked_again(k, pen);
    }
    b.u.broadcast.tx.data = gz_chw_raw(k->file, pen);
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
    t_str(&t, " cap=");               /* B0-10: appended (the fields before are the tests' API) */
    t_u64(&t, cap);
    t_str(&t, " verdict=");
    t_u64(&t, (uint64_t)verdict);
    return log_text(out, &t);
}

/* Whether `spender` is one of the member's own penalties on the input penalty `pen` spends: `pen` itself or
 * another rung of its ladder (the rungs of one ladder lie together in the file and share their input). */
static int own_spender(const gz_chw_file_t *f, uint32_t pen, const uint8_t spender[32])
{
    const gz_chw_pen_t *q = &f->pen[pen];
    uint32_t a = pen, b = pen;
    while (a > 0 && f->pen[a - 1].prev_vout == q->prev_vout && memcmp(f->pen[a - 1].prev_txid, q->prev_txid, 32) == 0) a--;
    while (b + 1 < f->n_pen && f->pen[b + 1].prev_vout == q->prev_vout && memcmp(f->pen[b + 1].prev_txid, q->prev_txid, 32) == 0) b++;
    for (uint32_t j = a; j <= b; j++)
        if (memcmp(f->pen[j].txid, spender, 32) == 0) return 1;
    return 0;
}

/* A report on a penalty's input (H-1): spent by one of the member's own
 * rungs with a confirmation, the penalty is no longer sent (again if a
 * reorganisation takes that back to 0). Spent by anything else that is not
 * final it is still sent at every tip (channel.md 10.3b: a stranger's spend
 * a reorganisation can undo ends no duty; the network refuses the penalty
 * while that spend stands, so sending costs nothing). Spent CHP_BURY deep,
 * by the penalty or by anyone (the host's HTLC transaction, its delayed
 * path: then a loss, logged), it is forgotten and its slot freed. */
static gz_status_t note_input(chp_chan_t *k, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < k->n_retry && st == GZ_OK;) {
        const gz_chw_pen_t *q = &k->file->pen[k->retry[i].pen];
        text_t t;
        if (q->prev_vout != ce->outpoint.vout || memcmp(q->prev_txid, ce->outpoint.txid, 32) != 0) {
            i++;
            continue;
        }
        k->retry[i].conf = own_spender(k->file, k->retry[i].pen, ce->txid) ? ce->confirmations : 0;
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
    for (uint32_t i = 0; i < k->file->n_entries; i++) {
        const gz_chw_entry_t *en = &k->file->e[i];
        if (en->n != cl->n) continue;
        for (uint32_t j = en->first; j < (uint32_t)en->first + en->count && j < k->file->n_pen; j++)
            if (memcmp(k->file->pen[j].txid, cl->penalty_txid, 32) == 0) return &k->file->pen[j];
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
        /* the claim names the channel by its output, as the penalty file does: in a solo tree the neighbour's
         * channel is another output of the same transaction */
        k = find_op(p, cl.funding_txid, cl.funding_vout);
        if (!k || k->role != GZ_CH_SIDE_MEMBER || !(pen = claim_penalty(k, &cl))) {         /* RULE-NODE:CT_CLAIM_OUTPUT */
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
        /* the chain view starts that outpoint from nothing (asked_again): no rung on it rests on what was told before */
        for (uint32_t j = 0; j < k->n_retry; j++) {
            const gz_chw_pen_t *q = &k->file->pen[k->retry[j].pen];
            if (q->prev_vout == pen->prev_vout && memcmp(q->prev_txid, pen->prev_txid, 32) == 0) k->retry[j].conf = 0;
        }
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
        for (uint32_t j = 0; j < k->file->n_entries; j++)
            if (k->file->e[j].n == k->lwc[i].c.n) en = &k->file->e[j];
        if (!en) continue;
        memset(e, 0, sizeof *e);
        memcpy(e->funding_txid, k->chan_txid, 32);
        e->funding_vout = k->chan_vout;
        e->n = en->n;
        for (uint32_t j = en->first; j < (uint32_t)en->first + en->count && j < k->file->n_pen && e->n_pen < GZ_CH_MAX_PENALTY; j++)
            pen_signed(k->file, j, &e->pen[e->n_pen++]);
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

#ifdef GZ_TEST_KINDS
/* The host's side of a channel output reported spent (host_watches): whoever spent it, and however deep, in the mempool
 * alone too, the channel is over. It is stopped as the host's recovery stops one, saved in this step, so a start finds it
 * stopped: no payment is taken from this member or offered to it any more, and one waiting to be forwarded from it is
 * not. The stop is for good: a spend that a reorganisation or a replacement takes away again starts nothing, since the
 * member has shown that commitment and may send it again at any time. */
static gz_status_t host_spent(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        text_t t;
        if (!host_watches(k) || !is_funding(k, ce->outpoint.txid, ce->outpoint.vout)) continue;
        k->lv_sync = 1;   /* the view's answer; one not bound yet is watched again when it is (op_live_go) */
        k->spent_deep = ce->confirmations >= CHP_BURY;                                           /* RULE-NODE:HOST_SPENT_DEEP */
        if (!k->active || k->e.p.stopped || gz_che_host_stop(&k->e) != GZ_CHE_OK) continue;      /* RULE-NODE:HOST_SPENT_STOPS */
        if ((st = save_batch(c, k, 0, &k->e.p, NULL, out)) != GZ_OK) break;                      /* RULE-NODE:HOST_SPENT_SAVED */
        t_head(&t, "chan-stopped", k);
        t_str(&t, " what=spent spender=");
        t_txid(&t, ce->txid);
        t_str(&t, " conf=");
        t_u64(&t, ce->confirmations);
        st = log_text(out, &t);
    }
    return st;
}

/* That spend is gone from the view: the stop stays, but a payment still pending there keeps its record again. */
static void host_unspent(gz_node_t *c, const gz_chain_event_t *ce)
{
    chp_t *p = P(c);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (host_watches(&p->ch[i]) && is_funding(&p->ch[i], ce->outpoint.txid, ce->outpoint.vout))
            p->ch[i].spent_deep = 0;                                                         /* RULE-NODE:HOST_SPENT_GONE */
}

/* The view's word on that watch: its first answer lets a channel that waited for it be re-established. While there is
 * none that member's payments are held (pay_env, reestablish), and the log says so, once for each change. A watch put off
 * ends at the view's next answer; one that failed is not asked for again in this run, so it holds until the host's
 * program starts again. */
static gz_status_t host_watch_word(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    int mine = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !ce->is_tx && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        uint8_t say;
        if (!host_watches(k) || !is_funding(k, ce->outpoint.txid, ce->outpoint.vout)) continue;
        k->lv_sync = ce->kind == GZ_CHAIN_WATCH_SYNCED;                                       /* RULE-NODE:HOST_WATCH_ANSWERED */
        mine |= k->lv_sync;
        say = k->lv_sync ? 0u : (uint8_t)ce->kind;
        if (say == k->watch_said) continue;
        k->watch_said = say;
        st = log_line(out, say ? "chan-watch-lost" : "chan-watch-answered", k,
                      !say ? NULL : ce->kind == GZ_CHAIN_WATCH_PENDING ? "why=put_off until=answered" : "why=failed until=restart");   /* RULE-NODE:HOST_WATCH_SAID */
    }
    return st == GZ_OK && mine ? reest_go(c, 0, out) : st;
}
#endif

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
        int funding, tracked;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER) continue;
        if (k->n_lwc && (st = lwc_seen(c, k, ce, out)) != GZ_OK) break;
        funding = is_funding(k, ce->outpoint.txid, ce->outpoint.vout);
        /* A SECOND SPENDER (channel.md 10.3b; reviews rev421c M-1, rev421d 1). The funding output reported
         * spent by a transaction that is not a breach answered so far: only CHP_BURY deep is it final, and
         * then every other breach is over (breach_final). Anything less (unconfirmed, a few blocks deep; a
         * replacement, a reorganisation race, a source that lies) changes nothing about a breach recorded:
         * its penalties go out at every tip and its outputs stay watched. */
        if (funding && ce->confirmations >= CHP_BURY) {
            if ((st = breach_final(k, ce->txid, out)) != GZ_OK) break;
        } else if (funding && k->n_breach && breach_at(k, ce->txid) < 0) {
            if ((st = breach_kept(k, ce, out)) != GZ_OK) break;
        }
        if (!funding && (st = note_input(k, ce, out)) != GZ_OK) break;
        n_live = live_of(c, k, live);
        gz_chw_on_spend(k->file, live, n_live, ce->outpoint.txid, ce->outpoint.vout, ce->txid, w);
        if (funding) {
            /* what took the channel output, by the member's own file, and how deep, as this report has it: the
             * watch duty is worked out from the newest one (gz_chp_slot_xd) */
            k->fund_seen = 1;
            k->fund_kind = (uint8_t)(w->what == GZ_CHW_BREACH ? GZ_XD_SPEND_REVOKED :
                                     w->what == GZ_CHW_CLOSE_HOST || w->what == GZ_CHW_CLOSE_OWN ? GZ_XD_SPEND_CURRENT :
                                     GZ_XD_SPEND_UNEXPLAINED);
            k->fund_conf = ce->confirmations;
        }
        if (funding) lv_funding_spent(c, k, w->what, ce);
        else lv_out_spent(k, ce, 1);
        if (w->what == GZ_CHW_NONE) {
            /* a spender the penalty file does not answer (a payout, or one the records do not know): what the
             * view said is saved all the same, before the step ends */
            if (funding && (st = lv_save_if_changed(c, k, out)) != GZ_OK) break;
            continue;
        }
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
        /* the breach recorded, beside any before it; over CHP_BREACHES it is answered this once and said,
         * and takes nothing from one recorded (a final spender frees the places: breach_final) */
        tracked = 1;
        k->ev_retry = k->ev_watch = 0;
        /* THE CONFIRMED BREACH (10.3b rule 8): a revoked commitment reported with a confirmation is the one
         * the chain holds now. A report with none, of it or of another spender, takes that from nobody. */
        if (w->what == GZ_CHW_BREACH && funding && ce->confirmations > 0) {
            memcpy(k->lead, ce->txid, 32);
            k->have_lead = 1;
        }
        if (w->what == GZ_CHW_BREACH && funding && breach_at(k, ce->txid) < 0) {
            if (k->n_breach < CHP_BREACHES) {
                memcpy(k->breach[k->n_breach++], ce->txid, 32);
            } else {
                tracked = 0;
                if ((st = log_line(out, "chan-breach-full", k, NULL)) != GZ_OK) break;
            }
        }
        /* ... but the confirmed one is answered in full with or without a place in the table (rule 8): the set
         * and the slots hold one commitment more than the table, so it takes nothing from a breach recorded */
        if (!tracked && k->have_lead && memcmp(k->lead, ce->txid, 32) == 0) tracked = 1;
        /* the spender held follows the breaches answered, before the record of this step is written */
        if (funding) lv_follow_breach(k);
        /* Row 234: the spends recorded before they are made, and the channel
         * on chain once its funding output is spent; no balance is shown
         * until then (balance_shown). */
        {
            /* Row 239: each penalty judged by the fee cap. A penalty is deadline-bound (the revoked output's
             * delay), and its fee comes out of the very output it takes back: over the cap it is sent while
             * the fee is below that output's value (FC-2), else refused and asked (FC-3). */
            uint32_t nb = 0;
            uint64_t cap = gz_fc_cap(c->cfg.auto_fee_cap_sat);
            p->spend_np = 0;
            for (uint32_t j = 0; j < w->n_act; j++) {
                const gz_chw_pen_t *q;
                int v;
                if (w->act[j].kind != GZ_CHW_ACT_BROADCAST) continue;
                q = &k->file->pen[w->act[j].pen];
                v = gz_fc_judge_penalty(q->fee, q->in_value, cap);
                p->spend_pen[p->spend_np] = w->act[j].pen;
                p->spend_verdict[p->spend_np++] = (uint8_t)v;
                if (v != GZ_FC_ASK) memcpy(p->spend_txids[nb++], q->txid, 32);
            }
            if (funding) k->on_chain = 1;
            if (nb || p->spend_np || funding) {
                if (GZ_CH_RULE(GZ_CH_RULE_BALANCE)) {
                    k->spends += nb;
                    st = save_spend(c, k, &p->spend_txids[0][0], nb, out);
                } else {
                    /* rule 28 off: carried out and shown first, recorded after the view below */
                    k->spends += nb;
                    k->spends_unrecorded += nb;
                }
                p->spend_n = nb;
                p->spend_due = 1;
            }
            if (st != GZ_OK) break;
        }
        for (uint32_t j = 0; j < w->n_act && st == GZ_OK; j++) {
            const gz_chw_act_t *a = &w->act[j];
            if (a->kind == GZ_CHW_ACT_BROADCAST) {
                int v = spend_verdict(p, a->pen);
                if (v == GZ_FC_ASK) st = log_line(out, "chan-penalty-asked", k, "why=fee_cap");
                else st = send_penalty(k, out, a->pen, gz_fc_cap(c->cfg.auto_fee_cap_sat), v, tracked);
            } else if (a->kind == GZ_CHW_ACT_WATCH) {
                if (tracked) st = watch_outpoint(k, out, a->txid, a->vout, CHP_BURY);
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
        /* what gave way to a recorded or the confirmed commitment (never one of theirs: rule 8), said */
        if (st == GZ_OK && (k->ev_retry || k->ev_watch)) {
            t_head(&t, "chan-unconfirmed-evicted", k);
            t_str(&t, " resends=");
            t_u64(&t, k->ev_retry);
            t_str(&t, " watches=");
            t_u64(&t, k->ev_watch);
            st = log_text(out, &t);
        }
        if (st == GZ_OK && p->spend_due) {
            p->spend_due = 0;
            st = pay_views(c, 0, out);
            if (st == GZ_OK && !GZ_CH_RULE(GZ_CH_RULE_BALANCE)) {
                k->spends_unrecorded -= p->spend_n;
                st = save_spend(c, k, &p->spend_txids[0][0], p->spend_n, out);
            }
        }
    }
    return st;
}

/* A REORGANISATION TOOK A SPENDER AWAY (channel.md 10.3b rule 7; action.h, WATCHES): the outpoint, reported
 * spent before, is spent nowhere the chain view sees. A penalty that rested on its own rung's confirmation
 * there rests no longer: it is sent again from the next tip, until a spend of its input is CHP_BURY deep
 * (note_input; a buried one is not in the set and nothing brings it back). Whichever transaction the report
 * names as the one that left: sending a penalty once more costs a refused broadcast, resting one that has no
 * confirmation costs the money. THE CHANNEL OUTPUT unspent (review of #427, b-1): no commitment is in the chain,
 * so no penalty of the channel can have a confirmation, and the chain view may never say so for an output of a
 * transaction it no longer knows: every penalty of the set that rested is sent again from the next tip.
 * Nothing else changes: no breach is given up and no watch freed, also when the outpoint is the channel
 * output and the revoked commitment itself is what left (rule 3). */
static gz_status_t on_unspent(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        uint32_t back = 0;
        text_t t;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER) continue;
        if (is_funding(k, ce->outpoint.txid, ce->outpoint.vout)) {
            for (uint32_t j = 0; j < k->n_retry; j++) {
                if (k->retry[j].conf == 0) continue;
                k->retry[j].conf = 0;
                back++;
            }
        }
        for (uint32_t j = 0; j < k->n_retry; j++) {
            const gz_chw_pen_t *q = &k->file->pen[k->retry[j].pen];
            if (q->prev_vout != ce->outpoint.vout || memcmp(q->prev_txid, ce->outpoint.txid, 32) != 0) continue;
            k->retry[j].conf = 0;
            back++;
        }
        if (!back) continue;
        t_head(&t, "chan-penalty-unspent", k);
        t_str(&t, " outpoint=");
        t_txid(&t, ce->outpoint.txid);
        t_str(&t, ":");
        t_u64(&t, ce->outpoint.vout);
        t_str(&t, " was=");
        t_txid(&t, ce->txid);
        t_str(&t, " resent=");
        t_u64(&t, back);
        st = log_text(out, &t);
    }
    return st;
}

/* GZ_CHAIN_SPEND_ONE_SOURCE (event.h; fix round 3, D-chainwire-17): ONE chain source reports a spend of a
 * watched outpoint, its key-path signature verified, the other sources not agreeing. Only a breach of a member's
 * channel funding (the spender is a revoked commitment of this channel) is answered: each of its penalties is
 * sent, as judged by the fee cap. A penalty spends the revoked commitment's outputs, so the network refuses it
 * unless that commitment is really out. Nothing else moves on one source's word: no on_chain, no spend recorded,
 * no watch set, no retry list, no claim fact, no view. A spender that is not a revoked commitment (the current
 * commitment, a cooperative close, a made-up one) is only logged: payments go on. The agreed report, when it
 * comes, is an OUTPOINT_SPENT and does all the rest (on_spent).
 *
 * WITH THE SECOND-SPENDER RULE (channel.md 10.3b): the breaches recorded (k->breach, CHP_BREACHES at once) are
 * on_spent's alone. This path reads them and never writes them: it records no breach there, takes no place from
 * one recorded, and never calls breach_final, whatever the event says of its depth; so a recorded breach is
 * dropped only by an agreed report of another spender CHP_BURY deep, and no one-source report, of any spender,
 * changes that. The comparing backend's own list of verified one-source spenders (gz_outspend.seen) only decides
 * what is told here; a spender it forgets takes nothing from the breaches recorded. */
static gz_status_t on_spent_one_source(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    uint64_t cap = gz_fc_cap(c->cfg.auto_fee_cap_sat);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_chw_live_t live[3];
        gz_chw_out_t *w = &p->wout;
        text_t t;
        uint32_t n_live;
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || !is_funding(k, ce->outpoint.txid, ce->outpoint.vout))
            continue;
        n_live = live_of(c, k, live);
        gz_chw_on_spend(k->file, live, n_live, ce->outpoint.txid, ce->outpoint.vout, ce->txid, w);
        t_head(&t, w->what == GZ_CHW_BREACH ? "chan-breach-one-source" : "chan-spent-one-source", k);
        t_str(&t, " what=");
        t_str(&t, what_name(w->what));
        t_str(&t, " spender=");
        t_txid(&t, ce->txid);
        if ((st = log_text(out, &t)) != GZ_OK) break;
        if (w->what != GZ_CHW_BREACH) continue;
        for (uint32_t j = 0; j < w->n_act && st == GZ_OK; j++) {
            const gz_chw_pen_t *q;
            gz_action_t b = {.kind = GZ_ACTION_BROADCAST};
            int verdict;
            if (w->act[j].kind != GZ_CHW_ACT_BROADCAST) continue;
            q = &k->file->pen[w->act[j].pen];
            verdict = gz_fc_judge_penalty(q->fee, q->in_value, cap);
            if (verdict == GZ_FC_ASK) {
                st = log_line(out, "chan-penalty-asked", k, "why=fee_cap one_source");
                continue;
            }
            b.u.broadcast.tx.data = gz_chw_raw(k->file, w->act[j].pen);
            b.u.broadcast.tx.len = q->len;
            if ((st = gz_action_list_add(out, &b)) != GZ_OK) break;
            t_head(&t, "chan-penalty-one-source", k);
            t_str(&t, " txid=");
            t_txid(&t, q->txid);
            t_str(&t, " spends=");
            t_txid(&t, q->prev_txid);
            t_str(&t, ":");
            t_u64(&t, q->prev_vout);
            t_str(&t, " fee=");
            t_u64(&t, q->fee);
            t_str(&t, " verdict=");
            t_u64(&t, (uint64_t)verdict);
            st = log_text(out, &t);
        }
    }
    return st;
}

/* exit.md 5.4 (rev2nd200 H-1): every new tip, each penalty of every breach
 * answered whose input no rung of the member's own has yet spent with a
 * confirmation is sent again (channel.md 10.3b); a one-rung penalty
 * (channel.md 10.3a) has no higher rung to move to.
 * THE ORDER (rule 9): over all channels, first the penalties of the confirmed breaches, then the recorded
 * breaches', then any other: the chain servers are asked slowly, and only a confirmed breach's can be taken.
 * All but the confirmed breaches' are marked `again` (action.h): the program lets them wait behind everything
 * else. A penalty at a report is never marked: it answers what a chain source has just shown. */
static gz_status_t on_tip(gz_node_t *c, const gz_chain_event_t *ce, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    uint8_t order[GZ_NODE_MAX_CHANNELS][CHP_RESENDS];   /* 0: the confirmed breach's, 1: a recorded breach's, 2: any other */
    uint32_t n[GZ_NODE_MAX_CHANNELS] = {0}, sent[GZ_NODE_MAX_CHANNELS] = {0};   /* n: 0 for a channel with nothing to send */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &p->ch[i];
        const gz_chw_entry_t *lead, *kept[CHP_BREACHES] = {NULL};
        if (k->used) chp_env(c, k);   /* C463: every channel engine sees each tip */
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || !k->n_breach) continue;
        lead = lead_entry(k);
        for (uint32_t b = 0; b < k->n_breach; b++) kept[b] = gz_chw_find(k->file, k->breach[b]);
        n[i] = k->n_retry;
        for (uint32_t j = 0; j < n[i]; j++) {
            uint32_t pen = k->retry[j].pen;
            order[i][j] = 2;
            for (uint32_t b = 0; b < k->n_breach; b++)
                if (kept[b] && entry_has_pen(kept[b], pen)) order[i][j] = 1;
            if (lead && entry_has_pen(lead, pen)) order[i][j] = 0;
        }
    }
    for (uint8_t o = 0; o <= 2; o++) {
        for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
            const chp_chan_t *k = &p->ch[i];
            for (uint32_t j = 0; j < n[i]; j++) {
                gz_action_t b = {.kind = GZ_ACTION_BROADCAST};
                if (order[i][j] != o || k->retry[j].conf > 0) continue;
                b.u.broadcast.tx.data = gz_chw_raw(k->file, k->retry[j].pen);
                b.u.broadcast.tx.len = k->file->pen[k->retry[j].pen].len;
                b.u.broadcast.again = o != 0;
                if ((st = gz_action_list_add(out, &b)) != GZ_OK) return st;
                sent[i]++;
            }
        }
    }
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        text_t t;
        if (sent[i] == 0) continue;
        t_head(&t, "chan-penalty-again", &p->ch[i]);
        t_str(&t, " sent=");
        t_u64(&t, sent[i]);
        t_str(&t, " tip=");
        t_u64(&t, ce->height);
        st = log_text(out, &t);
    }
    return st;
}

#ifdef GZ_TEST_KINDS
/* A channel whose answer was no when it was last asked (a funding not yet known buried, a round the start had not yet
 * resolved): asked again at each tip, and once it is yes the payment engine takes it as open. */
static gz_status_t pay_ask_tip(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || k->ct.leaf_form != GZ_TREE_LEAF_FORM_SOLO) continue;   /* no other form ever opens: not asked for ever */
        if (!pay_opens_now(c, k) || !p->pay_on || p->pay_held) continue;
        if (!p->pay_ready) st = pay_resume(c, out);
        else if (!pay_setup(c, k)) st = log_line(out, "pay-not-set-up", k, NULL);
    }
    return st;
}
#endif

/* A START (channel.md 10.3b): the breaches the journal's latest chan_spend names are armed again before the
 * chain view has said anything, so that what on_spent recorded means the same after a start: each one's
 * penalties, judged by the fee cap as at its report, are back in the resend set (sent at the next tip; nothing
 * is broadcast by the start itself) with their inputs watched, and its payment outputs are watched. The chain
 * port then answers every watch anew, which brings back the confirmations and the second stages. A breach
 * whose entry the penalty file no longer holds (chan-watch-lost at this start) stays recorded and is said. */
static gz_status_t resume_breaches(gz_node_t *c, chp_chan_t *k, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_chw_out_t *w = &p->wout;
    uint64_t cap = gz_fc_cap(c->cfg.auto_fee_cap_sat);
    gz_status_t st = GZ_OK;
    for (uint32_t i = 0; i < k->n_breach && st == GZ_OK; i++) {
        text_t t;
        uint32_t queued = 0, full = 0;
        gz_chw_on_spend(k->file, NULL, 0, k->chan_txid, k->chan_vout, k->breach[i], w);
        for (uint32_t j = 0; j < w->n_act && st == GZ_OK; j++) {   /* none unless the file holds the breach */
            const gz_chw_act_t *a = &w->act[j];
            if (a->kind == GZ_CHW_ACT_BROADCAST) {
                const gz_chw_pen_t *q = &k->file->pen[a->pen];
                if (gz_fc_judge_penalty(q->fee, q->in_value, cap) == GZ_FC_ASK) continue;   /* asked, never sent */
                if (!queue_penalty(k, a->pen)) {
                    full = 1;
                    continue;
                }
                queued++;
                /* one request an outpoint: the rungs of a ladder share their input */
                if (!is_watched(k, q->prev_txid, q->prev_vout)) st = watch_outpoint(k, out, q->prev_txid, q->prev_vout, CHP_BURY);
            } else if (a->kind == GZ_CHW_ACT_WATCH && !is_watched(k, a->txid, a->vout)) {
                st = watch_outpoint(k, out, a->txid, a->vout, CHP_BURY);
            }
        }
        if (st != GZ_OK) break;
        if (full && (st = log_line(out, "chan-retry-full", k, NULL)) != GZ_OK) break;
        t_head(&t, w->what == GZ_CHW_BREACH ? "chan-breach-resumed" : "chan-breach-lost", k);
        t_str(&t, " spender=");
        t_txid(&t, k->breach[i]);
        t_str(&t, " queued=");
        t_u64(&t, queued);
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
    /* B9-4: c told to the signer for this scope before any key of it */
    if (!idx_record(c, s.data, epoch, gz_get_u32(x.data), gz_get_u32(y.data), NULL)) {
        if ((st = idx_line(out, "chan-index-refused", s.data, epoch, gz_get_u32(y.data), "keys")) != GZ_OK) return st;
        return result(out, cmd, 409, "chan_index_refused");
    }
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

/* CHP_CMD_RESERVE {12 scope, 14 key_index, 16 channel_id, 18 round_id[,
 * 20 epoch][, 22 the member's position (u16, host)][, 24 the depth d (u8,
 * member)]}: chp_index_reserve, as the creation round calls it (B9-5). 200
 * with chan-index-reserved (or chan-index-same, the same channel's c);
 * 409 with chan-index-refused and the reason otherwise. */
static gz_status_t cmd_reserve(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    static const char *const why_s[] = {"", "", "full", "dup", "signer", "hostile"};
    gz_bytes_t s, x, id, rid, z;
    chp_idx_t want;
    uint32_t ci = 0;
    int why = CHP_IDX_FULL;
    gz_status_t st;
    if (!fix(cmd, 12, 32, &s) || !fix(cmd, 14, 4, &x) || !fix(cmd, 16, 32, &id) || !fix(cmd, 18, 32, &rid))
        return result(out, cmd, 400, "bad_request");
    memset(&want, 0, sizeof want);
    memcpy(want.scope, s.data, 32);
    want.key_index = gz_get_u32(x.data);
    memcpy(want.channel_id, id.data, 32);
    memcpy(want.round_id, rid.data, 32);
    if (fix(cmd, 20, 4, &z)) want.epoch = gz_get_u32(z.data);
    if (fix(cmd, 22, 2, &z)) want.pos = gz_get_u16(z.data);
    if (fix(cmd, 24, 1, &z)) want.d = z.data[0];
    if ((st = chp_index_reserve(c, &want, &ci, &why, out)) != GZ_OK) return st;
    if (why == CHP_IDX_SAME && (st = idx_line(out, "chan-index-same", want.scope, want.epoch, ci, NULL)) != GZ_OK) return st;
    if (why == CHP_IDX_OK || why == CHP_IDX_SAME) return result(out, cmd, 200, NULL);
    return result(out, cmd, 409, why_s[why]);
}

/* CHP_CMD_OPEN {12 peer key, 14 scope, 16 key_index, 18 c, 20 the other
 * side's factory key, 22 its basepoints (rev, pay, del, htlc, anchor), and
 * from the host 24 the member's K and 26 its payout script[, 28 epoch][,
 * 30 the kickoff's parent outpoint: txid (hashing order) and u32 vout, a
 * real keyless output on a regtest chain][, 32 round_id and 34 the funding
 * outpoint (txid, u32 vout): the opening of a reserved channel]}: a channel
 * over the stand-in leaf; the host sends its opening.
 *
 * B9-5 (docs/notes/d2-open.md 4.1; rev270a M-2): a c that a channel_index
 * reservation names for another channel is refused at once (why=owner).
 * With 32 and 34 the channel is opened at its reservation, as the creation
 * round opens it: the reservation of this channel_id must name this lobby,
 * key index, epoch, c and round, at state 1 (reserved) and not refused by
 * the signer; its state 2 (used) and the channel_open with the funding
 * outpoint are then saved in one batch. */
static gz_status_t cmd_open(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    const gz_chan_port_t *port = c->cfg.chan;
    gz_bytes_t pk, s, x, y, f, b, kk, po, z;
    uint8_t factory[33], K[33], payout[34];
    const char *ct_why = NULL;
    gz_ct_leaf_t lf;
    gz_ch_basepoints_t own;
    chp_chan_t *k;
    gz_status_t st;
    text_t t;
    if (!fix(cmd, 12, 33, &pk) || !fix(cmd, 14, 32, &s) || !fix(cmd, 16, 4, &x) || !fix(cmd, 18, 4, &y) ||
        !fix(cmd, 20, 33, &f) || !fix(cmd, 22, 5 * 33, &b))
        return result(out, cmd, 400, "bad_request");
    if (c->cfg.host && (!fix(cmd, 24, 33, &kk) || !fix(cmd, 26, 34, &po))) return result(out, cmd, 400, "bad_request");
    if (!(k = take_slot(c))) return result(out, cmd, 409, "too_many_channels");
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
    /* B9-4: c told to the signer for this scope before any key of it */
    if (!idx_record(c, k->scope, k->key_epoch, k->key_index, k->c, NULL)) {
        if ((st = idx_line(out, "chan-index-refused", k->scope, k->key_epoch, k->c, "open")) != GZ_OK) return st;
        memset(k, 0, sizeof *k);
        return result(out, cmd, 409, "chan_index_refused");
    }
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
    /* B9c: opened at its reservation, the channel is the held factory's own leaf, with the terms that factory gives
     * it; with none, it is not opened. A command that is not its reservation's is refused below, as before */
    if (fix(cmd, 32, 32, &z)) {
        const chp_idx_t *x = idx_by_c(p, k->key_epoch, k->c);
        memset(&lf, 0, sizeof lf);
        gz_ct_constants(&k->ct);
        ct_why = "round";
        if (x && x->state == 1u && !x->refused && x->key_index == k->key_index && memcmp(x->scope, k->scope, 32) == 0 &&
            memcmp(x->round_id, z.data, 32) == 0) {
            gz_bytes_t fo;
            if (!fix(cmd, 34, 36, &fo)) {
                memset(k, 0, sizeof *k);
                return result(out, cmd, 400, "bad_request");
            }
            if (gz_ct_from_round(c, x, &k->ct, &lf, &ct_why) == GZ_CT_OK &&
                (lf.leaf_len > sizeof k->leaf || lf.kick_len > sizeof k->kickoff))
                ct_why = "leaf";
            if (ct_why) {                                                                   /* RULE-NODE:CT_OPEN_NEEDS_TERMS */
                memcpy(k->channel_id, x->channel_id, 32);
                if ((st = ct_line(out, "chan-terms-refused", k, ct_why)) != GZ_OK) return st;
                memset(k, 0, sizeof *k);
                return result(out, cmd, 409, "chan_terms_refused");
            }
            memcpy(k->leaf, lf.leaf, lf.leaf_len);
            k->leaf_len = lf.leaf_len;
            if (lf.kick_len) memcpy(k->kickoff, lf.kick, lf.kick_len);   /* none in a solo tree (CN-1a) */
            k->kickoff_len = lf.kick_len;
        }
    } else {
        standin_terms(c, &k->ct);
    }
    k->used = 1;
    k->revoked_high = GZ_CHE_NONE;
    k->funding_amount = 0;
    /* the channel id is the leaf's txid (CN-1), or in a solo tree that of the member's output of its last tree
     * transaction (CN-1a, CN-6); the signer derives the transaction again at the bind */
    {
        uint8_t h[32], txid[32];
        gz_ch_sha256(k->leaf, k->leaf_len, h);
        gz_ch_sha256(h, 32, txid);
        (void)gz_ct_channel_id(txid, k->ct.factory ? k->ct.vout : 0u, k->channel_id);
        chp_place(k);
    }
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (&p->ch[i] != k && p->ch[i].used && memcmp(p->ch[i].channel_id, k->channel_id, 32) == 0) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 409, "channel_exists");
        }
    /* B9-5: the reservation of (epoch, c), if any, names this channel; an opening at it is checked whole */
    {
        chp_idx_t *x = idx_by_c(p, k->key_epoch, k->c);
        gz_bytes_t rid, fop;
        const char *why = NULL;
        int reserved = fix(cmd, 32, 32, &rid);
        if (x && memcmp(x->channel_id, k->channel_id, 32) != 0) why = "owner";               /* RULE-NODE:OPEN_IDX_OWNER */
        else if (reserved && !fix(cmd, 34, 36, &fop)) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 400, "bad_request");
        } else if (reserved && (!x || x->state != 1u || x->refused || memcmp(x->scope, k->scope, 32) != 0 ||
                                x->key_index != k->key_index || memcmp(x->round_id, rid.data, 32) != 0))
            why = "reservation";                                                                /* RULE-NODE:OPEN_AT_RESERVATION */
        if (why) {
            if ((st = idx_line(out, "chan-index-refused", k->scope, k->key_epoch, k->c, why)) != GZ_OK) return st;
            memset(k, 0, sizeof *k);
            return result(out, cmd, 409, "chan_index_refused");
        }
        if (reserved) {
            memcpy(k->fund_op.txid, fop.data, 32);
            k->fund_op.vout = gz_get_u32(fop.data + 32);
            k->have_fund_op = 1;
            if (!ct_why && (memcmp(lf.funding.txid, k->fund_op.txid, 32) != 0 || lf.funding.vout != k->fund_op.vout))
                ct_why = "funding";                                                         /* RULE-NODE:CT_OPEN_FUNDING */
            if (!ct_why && ct_late(c, k)) ct_why = "late";
            /* CN-15: the member's own ceiling holds for the rate the factory sets too */
            if (!ct_why && k->role == GZ_CH_SIDE_MEMBER && k->ct.rate > chp_fee_ceiling(c, k->scope)) ct_why = "rate";
            if (ct_why) {
                if ((st = ct_line(out, "chan-terms-refused", k, ct_why)) != GZ_OK) return st;
                memset(k, 0, sizeof *k);
                return result(out, cmd, 409, "chan_terms_refused");
            }
        }
    }
    if (k->role == GZ_CH_SIDE_HOST) {
        if (!c->cfg.keys.host_pub || !c->cfg.keys.host_pub(c->cfg.keys.ctx, k->link.local.key)) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 409, "no_key");
        }
        k->link.remote = k->peer;
        k->have_link = 1;
    }
    gz_chw_init(k->file, k->chan_txid, k->chan_vout);
    if (k->role == GZ_CH_SIDE_MEMBER && chp_fee_ceiling(c, k->scope) == 0) {
        memset(k, 0, sizeof *k);   /* C463: no update_fee ceiling in the conditions, no channel (fail closed) */
        return result(out, cmd, 409, "no_fee_cap");
    }
    if (!activate(c, k, &own)) {
        memset(k, 0, sizeof *k);
        return result(out, cmd, 409, "bind_refused");
    }
    /* rev206b M-2 (test_pay_live only): field 30, the member's opening balance, the
     * same on both sides, as the payment simulator's */
    if (c->cfg.test_pay_live && fix(cmd, 30, 8, &z)) {
        if (gz_get_u64(z.data) >= k->funding_amount) {
            memset(k, 0, sizeof *k);
            return result(out, cmd, 400, "bad_value");
        }
        k->e.p.member_base = gz_get_u64(z.data);
    }
    if (k->have_fund_op) {
        /* B9-5: the reservation used (state 2), then channel_open, consecutive: one batch (journal.md 9.2) */
        chp_idx_t *x = idx_by_c(p, k->key_epoch, k->c);
        x->state = 2u;                                                                          /* RULE-NODE:IDX_USED_AT_OPEN */
        if ((st = save_index(c, x, out)) != GZ_OK) return st;
    }
    if ((st = save_open(c, k, &own, out)) != GZ_OK) return st;
    if (k->have_fund_op && (st = idx_line(out, "chan-index-used", k->scope, k->key_epoch, k->c, NULL)) != GZ_OK) return st;
    if (k->ct.factory && (st = ct_line(out, "chan-terms", k, NULL)) != GZ_OK) return st;
    if (p->pay_on && !pay_setup(c, k) && (st = log_line(out, "pay-not-set-up", k, NULL)) != GZ_OK) return st;
    if (k->role == GZ_CH_SIDE_MEMBER && (st = watch_outpoint(k, out, k->chan_txid, k->chan_vout, CHP_BURY)) != GZ_OK) return st;
    t_head(&t, "chan-opened", k);
    t_str(&t, k->role == GZ_CH_SIDE_HOST ? " role=host" : " role=member");
    t_str(&t, " funding=");
    t_txid(&t, k->chan_txid);
    t_str(&t, ":");
    t_u64(&t, k->chan_vout);                                                                /* RULE-NODE:CT_SAID_OUTPUT */
    t_str(&t, " amount=");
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
    chp_chan_t *k = NULL;
    if (gz_rec_find(cmd, 12, &v) != 1 || v.len == 0 || v.len > 32) return NULL;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && memcmp(p->ch[i].channel_id, v.data, v.len) == 0) {
            if (k) return NULL;   /* two channels of one solo transaction share 30 bytes: never the first by chance */   /* RULE-NODE:CT_CMD_ONE */
            k = &p->ch[i];
        }
    return k;
}

/* CHP_CMD_FEE {12 channel id (or its first bytes), 14 rate}: the host's update_fee, then its commitment. */
static gz_status_t cmd_fee(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = find_cmd(P(c), cmd);
    gz_bytes_t v;
    gz_status_t st;
    gz_che_err_t r;
    if (!k || !k->active || !fix(cmd, 14, 4, &v)) return result(out, cmd, 404, "no_channel");
    if (held_bare(P(c), k)) return result(out, cmd, 409, "pay_held");   /* L-1 */
    if (k->in_round && !linked(k)) return result(out, cmd, 409, "not_ready");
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
    if (k->in_round && !linked(k)) return result(out, cmd, 409, "not_ready");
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
    if (r == GZ_CHE_E_STATE || r == GZ_CHE_E_WAIT) return result(out, cmd, 409, "not_ready");
    if (r != GZ_CHE_OK) return result(out, cmd, 409, "refused");
    if ((st = apply(c, k, out)) != GZ_OK) return st;
    if ((st = commit_if_due(c, k, out)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}

/* CHP_CMD_HOSTPAY {12 channel id (or its first bytes), 20 the member's
 * invoice string, or 14 that invoice decoded (GZ_PAY_CMD_INVOICE_LEN, as
 * 0x0602's field 12), the request id}: the host pays the invoice of that channel's member from its
 * own side of the channel (payment.md 15a, HP-1 to HP-10): the payment
 * record saved, then update_add_htlc and its commitment.
 *
 * HP-2: this command is the only caller of gz_pay_host_send, and it is the
 * host's own person's: no message of a peer reaches it. It is in test
 * builds only (GZ_TEST_KINDS, behind --test-commands), and the engine pays
 * nothing over a channel still locked by S-B (design2 0: every channel of a
 * release build, and of a test build whose zero-balance gate has not said yes,
 * pay_opens): not reachable in a release build until payments are. */
static gz_status_t cmd_hostpay(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_t *p = P(c);
    chp_chan_t *k = find_cmd(p, cmd);
    gz_pay_invoice_t inv;
    uint8_t why = 0, rid[GZ_PAY_REQ_LEN];
    const gz_pay_outp_t *o;
    gz_pay_err_t r;
    gz_status_t st;
    const char *bad;
    if (!request_of(cmd, rid)) return result(out, cmd, 400, "bad_value");
    if ((bad = inv_read(c, cmd, 14, 20, &inv)) != NULL) return inv_bad(out, cmd, bad);
    if (!k || !k->active) return result(out, cmd, 404, "no_channel");
    if (k->role != GZ_CH_SIDE_HOST) return result(out, cmd, 409, "not_host");
    /* the refusals of every payment call (pay_gate), on the host's side */
    if (!p->pay_on) return refused(out, cmd, "no_channel");
    if (!paid_slot(p, k) || k->on_chain || k->e.p.failed || k->e.p.stopped) return refused(out, cmd, "not_live");
    if (gz_lv_frozen(&k->lv)) return refused(out, cmd, "not_live");                /* 7.2 rule 3 */
    if (gz_fd_payments_stopped(c, k->scope)) return refused(out, cmd, "not_live");   /* spec/exit.md C-9 */
    if (gz_fd_payments_unsure(c, k->scope)) return refused(out, cmd, "not_live");
    if (k->pay_open && !pay_still(c, k)) return refused(out, cmd, "not_live");     /* RULE-NODE:PAY_HOST_CALL_ASKS */
    if (!linked(k)) return refused(out, cmd, "host_offline");                      /* 12.1: nothing before channel_reestablish */
    pay_env(c);
    r = gz_pay_host_send(&p->pay, (uint32_t)slot_of(p, k), rid, &inv, &why, &p->pout);
    if (r == GZ_PAY_E_REFUSED || r == GZ_PAY_E_FULL) return pay_refused(c, out, cmd, why, k);   /* HP-7: records_full */
    if (r == GZ_PAY_OK && why == GZ_PAY_WHY_ALREADY_PAID) return refused(out, cmd, "already_paid");
    if (r != GZ_PAY_OK) return result(out, cmd, 503, "node_busy");
    if ((st = pay_apply(c, out)) != GZ_OK) return st;
    if (!(o = gz_pay_payment(&p->pay, rid))) return gz_c_bug(c, ENG_CHAN);
    hex8(c->api.object, "pay_", o->request_id);
    if ((st = pay_commit_all(c, out)) != GZ_OK) return st;   /* the add signed now, not at the next block */
    return np_command_result_o(out, cmd, 202, NULL, NULL, c->api.object);
}

/* CHP_CMD_GATE {12 one byte, 1 or 0}: from now on, every channel's factory
 * fails the zero-balance gate (1), as --test-gate-failed does at the start,
 * or passes it again (0): the mid-session answer of CN-18 (revcnb M-3). */
static gz_status_t cmd_gate(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t v;
    if (!fix(cmd, 12, 1, &v) || v.data[0] > 1) return result(out, cmd, 400, "bad_flag");
    c->cfg.test_gate_failed = v.data[0];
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
    t_str(&t, k->active && chp_gate(k, gz_che_member_balance(&k->e), gz_che_member_balance(&k->e) + 1u) == 1
                  ? " credit_gate=1" : " credit_gate=0");
    t_str(&t, k->active && gz_che_frozen(&k->e) ? " frozen=1" : " frozen=0");   /* CN-18 */
    t_str(&t, " entries=");
    t_u64(&t, k->file->n_entries);
    t_str(&t, " penalties=");
    t_u64(&t, k->file->n_pen);
    t_str(&t, " revoked_high=");
    t_n(&t, k->revoked_high);
    t_str(&t, s->failed ? " failed=1" : " failed=0");
    t_str(&t, k->full ? " full=1" : " full=0");
    t_str(&t, " own_txid=");
    t_txid(&t, s->own_txid);
    t_str(&t, " other_txid=");
    t_txid(&t, s->other_txid);
    t_str(&t, k->on_chain ? " on_chain=1" : " on_chain=0");   /* fix round 3: appended */
    if ((st = log_text(out, &t)) != GZ_OK) return st;
    return result(out, cmd, 200, NULL);
}
#endif

/* ---- the member's close request, carried out (S3-4; 7.2) ------------------ */

static gz_status_t lv_note(gz_action_list_t *out, const chp_chan_t *k, const char *what, uint64_t n)
{
    text_t t;
    t_head(&t, "chan-leave-step", k);
    t_str(&t, " what=");
    t_str(&t, what);
    t_str(&t, " n=");
    t_u64(&t, n);
    return log_text(out, &t);
}

/* A request just accepted, and close_request once per connection, carried out (7.2 rules 1, 2): the channel
 * stopped and the entries (request_saved; with a live connection also request_delivered, T_sent) in one
 * channel_status record, ahead in the list of the command's answer and of the message. */
static gz_status_t lv_carry(gz_node_t *c, chp_chan_t *k, const gz_lv_facts_t *f, int accepted, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_lv_send_t r = GZ_LV_SEND_NONE;
    gz_status_t st = GZ_OK;
    if (accepted && (!k->lv.q.saved || gz_che_closing(&k->e) != GZ_CHE_OK)) return gz_c_bug(c, ENG_CHAN);   /* RULE-NODE:LV_SAVE_STOPS */
    /* a first send needs its save: it waits for the next event when this step's is taken */
    if (accepted || k->lv.q.delivered || p->lv_saves < CHP_LV_SAVES) r = gz_lv_send(&k->lv, f);
    if (accepted || r == GZ_LV_SEND_SAVE_FIRST) {
        p->lv_saves++;
        st = save_batch(c, k, 0, &k->e.p, NULL, out);                                   /* RULE-NODE:LV_SAVE_FIRST */
        if (st == GZ_OK && accepted) st = lv_note(out, k, "saved", k->lv.q.t_req);
    }
    if (st != GZ_OK || r == GZ_LV_SEND_NONE) return st;
    memset(&p->msg, 0, sizeof p->msg);
    p->msg.type = GZ_CHE_MSG_CLOSE;
    if ((st = send_msg(c, k, &p->msg, out)) != GZ_OK) return st;                        /* RULE-NODE:LV_SEND_AFTER_SAVE */
    return lv_note(out, k, r == GZ_LV_SEND_SAVE_FIRST ? "sent" : "resent", k->lv.q.t_sent);
}

/* GZ_CMD_CHAN_CLOSE_REQUEST {12 channel id}: the person asks the host to close this channel (S3-R2). */
static gz_status_t cmd_close_request(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = NULL;
    gz_bytes_t id;
    gz_lv_facts_t f;
    gz_lv_ask_t a;
    gz_status_t st;
    if (fix(cmd, 12, 32, &id)) k = find_id(P(c), id.data);
    if (!k || !lv_wired(k)) return result(out, cmd, 404, "no_channel");
    lv_facts(c, k, &f);
    a = gz_lv_ask(&k->lv, &f, GZ_XQ_PERSON);
    switch (a) {
    case GZ_LV_ASK_ACCEPT:
        if ((st = lv_carry(c, k, &f, 1, out)) != GZ_OK) return st;
        return result(out, cmd, 200, NULL);                 /* after the save in the list: "accepted" */
    case GZ_LV_ASK_HELD: return result(out, cmd, 200, NULL);
    case GZ_LV_ASK_WAIT: return result(out, cmd, 202, NULL);
    case GZ_LV_ASK_LATE: return refused_as(out, cmd, "chan-leave-refused reason=", "close_too_late");
    case GZ_LV_ASK_NO_STAKE: return refused_as(out, cmd, "chan-leave-refused reason=", "nothing_to_close");
    case GZ_LV_ASK_CLOSE_HELD: return refused_as(out, cmd, "chan-leave-refused reason=", "close_in_progress");
    case GZ_LV_ASK_ENDED: return refused_as(out, cmd, "chan-leave-refused reason=", "channel_closed");
    case GZ_LV_ASK_NO_PLAN: return result(out, cmd, 503, "no_exit_plan");
    case GZ_LV_ASK_NO_TIP: return result(out, cmd, 503, "no_tip");
    default: return result(out, cmd, 500, "internal");
    }
}

/* One line with everything the screen is given, logged when it changes. */
static gz_status_t lv_report(chp_chan_t *k, const gz_lv_facts_t *f, gz_action_list_t *out)
{
    gz_lv_view_t v;
    gz_xd_credit_t why = GZ_XD_CREDIT_YES;
    unsigned hold = gz_lv_hold(&k->lv, f, &why);
    uint64_t h = 1469598103934665603ull;
    text_t t;
    gz_lv_view(&k->lv, f, &v);
    t_head(&t, "chan-leave", k);
#define F(name, val) do { t_str(&t, " " name "="); t_u64(&t, (uint64_t)(val)); } while (0)
    F("req", v.request);
    F("how", v.ended_how);
    F("t_req", v.t_req);
    F("t_sent", v.t_sent);
    F("due", v.answer_due);
    F("may_ask", v.may_ask);
    F("why", v.ask_why);
    F("ask_by", v.ask_by);
    F("unanswered", v.offer.raised);
    F("leave_now", v.offer.leave_now);
    F("leave_sat", v.offer.leave_value);
    F("wait_sat", v.offer.wait_value);
    F("may_answer", v.offer.may_answer);
    F("e", v.end_height);
    F("known", v.duty_known);
    F("drained", v.duty.drained);
    F("duty", v.duty.penalty_duty);
    F("watch_by", v.duty.penalty_duty ? v.duty.watch_by : 0);
    F("not_owed", v.duty.not_owed);
    F("payout_at_e", v.duty.payout_at_e);
    F("breach", v.duty.breach);
    F("escalate", v.duty.escalate);
    F("owed", v.duty.owed);
    F("missing", v.duty.missing);
    F("hold", hold);
    F("credit", why);
    F("stopped", k->e.p.stopped);
    F("own_sat", f->own_sat);
    F("host_sat", f->host_sat);
    F("armed", f->armed);
    F("in_flight", (f->own_htlcs > f->host_htlcs ? f->own_htlcs : f->host_htlcs) + (f->pending ? 1u : 0u));
    F("origin", v.origin);
    F("sp", k->lv.sp);
    F("sp_height", k->lv.sp_height);
    F("payout_watch", v.duty.payout_watch);
#undef F
    for (size_t i = 0; i < t.n; i++) h = (h ^ (uint8_t)t.s[i]) * 1099511628211ull;
    if (h == k->lv_line) return GZ_OK;
    k->lv_line = h;
    return log_text(out, &t);
}

/* After every event and at a start: the pre-freeze asked again (its wait ends by the node's clock at the
 * first event after PREFREEZE_S; the channel part has no timer), the request sent on a new connection, the
 * hold told to the engine, the view and the line. */
static gz_status_t lv_after(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        gz_lv_facts_t f;
        int accepted = 0;
        if (!lv_wired(k)) continue;
        lv_facts(c, k, &f);
        if (gz_lv_waiting(&k->lv) && p->lv_saves < CHP_LV_SAVES) {
            gz_lv_ask_t a = gz_lv_ask(&k->lv, &f, GZ_XQ_PERSON);                        /* RULE-NODE:LV_ASKED_AGAIN */
            accepted = a == GZ_LV_ASK_ACCEPT;
            if (!accepted && a != GZ_LV_ASK_WAIT && (st = lv_note(out, k, "given-back", (uint64_t)a)) != GZ_OK) break;
        } else if (k->stop_why == CHP_STOP_RESTORED && !k->stop_due && !k->lv.q.saved && f.tip && p->lv_saves < CHP_LV_SAVES) {
            /* exit.md 6.7: nobody asks for a restored channel's close; its request is made at the first tip */
            accepted = gz_lv_ask(&k->lv, &f, GZ_XQ_RESTORED) == GZ_LV_ASK_ACCEPT;       /* RULE-NODE:RESTORED_ASKS_CLOSE */
        }
        if ((st = lv_carry(c, k, &f, accepted, out)) != GZ_OK) break;
        lv_facts(c, k, &f);
        if (!paid_slot(p, k)) chp_env(c, k);   /* a paid channel's is set before each of the payment engine's steps */
        if ((st = lv_report(k, &f, out)) != GZ_OK) break;
        st = view_channel(c, k, 0, out);
    }
    return st;
}

int gz_chp_closing(const gz_node_t *c, const uint8_t scope[32])
{
    const chp_t *p = c->chp_on ? c->chp : NULL;
    if (!p) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].role == GZ_CH_SIDE_MEMBER && memcmp(p->ch[i].scope, scope, 32) == 0 &&
            gz_xq_close_check(&p->ch[i].lv.q) != 0)
            return 1;                                                                   /* RULE-NODE:LV_CLOSE_CHECK */
    return 0;
}

#ifdef GZ_TEST_KINDS
/* CHP_CMD_LEAVE {12 channel id[, 14 one byte: the watch disarmed][, 16 the towers: 13 bytes each (counts,
 * blobs, acked, retain_until), at most 2; empty: none][, 18 the stand-in plan's E (u32)][, 20 the payout
 * that applies (u64)][, 22 one byte: the penalty file counts as full]}: what the node cannot know yet (the
 * tower ledger, SL2-B7) or has no factory for; and field 22, the channel's own `full` mark set as room() sets
 * it when the file has no room for two more revocations (4,094 held: no program test makes that many), so
 * that what follows from a full file can be seen through the programs. */
static gz_status_t cmd_leave(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    chp_chan_t *k = find_cmd(P(c), cmd);
    gz_bytes_t v;
    if (!k) return result(out, cmd, 404, "no_channel");
    if (gz_rec_find(cmd, 14, &v) == 1 && v.len == 1) k->lv_t_unarmed = v.data[0] ? 1 : 0;
    if (gz_rec_find(cmd, 16, &v) == 1) {
        if (v.len % 13u || v.len > 26u) return result(out, cmd, 400, "towers");
        k->lv_t_n_towers = (uint8_t)(v.len / 13u);
        for (size_t i = 0; i < k->lv_t_n_towers; i++) {
            const uint8_t *b = v.data + 13u * i;
            k->lv_t_towers[i].counts = b[0];
            k->lv_t_towers[i].blobs = gz_get_u32(b + 1);
            k->lv_t_towers[i].acked = gz_get_u32(b + 5);
            k->lv_t_towers[i].retain_until = gz_get_u32(b + 9);
        }
    }
    if (gz_rec_find(cmd, 18, &v) == 1 && v.len == 4) k->lv_t_end = gz_get_u32(v.data);
    if (gz_rec_find(cmd, 20, &v) == 1 && v.len == 8) k->lv_t_wait = gz_get_u64(v.data);
    if (gz_rec_find(cmd, 22, &v) == 1 && v.len == 1) k->full = v.data[0] ? 1 : 0;
    return result(out, cmd, 200, NULL);
}
#endif

static gz_status_t on_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t v;
    uint16_t code = 0;
    if (gz_rec_find(cmd, GZ_CMD_REC_COMMAND, &v) == 1 && v.len == 2) code = gz_get_u16(v.data);
    if (code == GZ_CMD_CHAN_LOCKED_CLAIMS) return cmd_locked_claims(c, cmd, out);
    if (code == GZ_CMD_CHAN_PAY_TICK) {
        gz_status_t st = pay_tick(c, out);
        return st != GZ_OK ? st : result(out, cmd, 200, NULL);
    }
#ifdef GZ_TEST_KINDS
    switch (code) {
    case CHP_CMD_KEYS: return cmd_keys(c, cmd, out);
    case CHP_CMD_OPEN: return cmd_open(c, cmd, out);
    case CHP_CMD_RESERVE: return cmd_reserve(c, cmd, out);
    case CHP_CMD_FEE: return cmd_fee(c, cmd, out);
    case CHP_CMD_STATUS: return cmd_status(c, cmd, out);
    case CHP_CMD_ADD: return cmd_add(c, cmd, out);
    case CHP_CMD_HOSTPAY: return cmd_hostpay(c, cmd, out);
    case CHP_CMD_GATE: return cmd_gate(c, cmd, out);
    case CHP_CMD_LEAVE: return cmd_leave(c, cmd, out);
    }
#endif
    switch (code) {
    case GZ_CMD_PAY_INVOICE: return cmd_pay_invoice(c, cmd, out);
    case GZ_CMD_PAY_SEND: return cmd_pay_send(c, cmd, out);
    case GZ_CMD_PAY_CHECK: return cmd_pay_check(c, cmd, out);
    case GZ_CMD_CHAN_CLOSE_REQUEST: return cmd_close_request(c, cmd, out);
    }
    return result(out, cmd, 404, "unknown_command");
}

/* ---- the engine interface ------------------------------------------------- */

static gz_status_t chp_load(void *e, const gz_record_t *rec, gz_batch_id_t at)
{
    gz_node_t *c = e;
    (void)at;
    /* J-1, rule 3: nothing between a release_ladder and its channel record */
    if (P(c)->j1_pend && !chan_snap_type(rec->type)) return GZ_ERR_CORRUPT;   /* RULE-J1:NOTHING_BETWEEN */
    if (rec->type == CHP_REC_J1) return load_j1(c, rec);
    if (rec->type == CHP_REC_OPEN) return load_open(c, rec);
    if (rec->type == CHP_REC_TERMS) return load_terms(c, rec);
    if (rec->type == CHP_REC_RESERVE) return load_said(c, rec);
    if (rec->type == CHP_REC_INDEX) return load_index(c, rec);
    if (rec->type == CHP_REC_LIVE) return load_live(c, rec);
    if (chan_snap_type(rec->type)) return load_batch(c, rec);
    if (pay_snap_type(rec->type)) return load_pay(c, rec);
    switch (rec->type) {
    case CHP_REC_SPEND:
        return load_spend(c, rec);
    case CHP_REC_LWCLAIM:
        return load_lwc(c, rec);
    }
    return GZ_ERR_CORRUPT;
}

/* The payment engine at a start, over the channels bound again: from its
 * last record; a restored host blocked (H22: no guard copy is kept yet, so
 * none is found, which fails closed); then what it does on its own, each
 * invoice signed again, and every view. A payment record with no channel of
 * its role bound is kept, never dropped. */
static gz_status_t pay_resume(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    chp_chan_t *first = NULL;
    gz_status_t st;
    if (!p->pay_on) return GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && !first; i++)
        if (p->ch[i].used && p->ch[i].active && !op_waits(c, &p->ch[i])) first = &p->ch[i];
    if (!first) return pay_views(c, 1, out);
    if (p->have_psnap && p->psnap.role != (uint8_t)first->role) {
        p->pay_held = 1;   /* L-1: the record kept, no channel run bare */
        if ((st = log_line(out, "pay-role-mismatch", first, NULL)) != GZ_OK) return st;
        return pay_views(c, 1, out);
    }
    if (!pay_setup(c, first)) {
        if ((st = log_line(out, "pay-not-set-up", first, NULL)) != GZ_OK) return st;
        return pay_views(c, 1, out);   /* the channel and its payments are shown, with no engine to follow them */
    }
    if (p->have_psnap) {
        /* what the journal holds: the record loaded */
        p->psaved = p->psnap;
        p->have_psaved = 1;
    }
    if (c->restored && p->pcfg.role == GZ_CH_SIDE_HOST) {
        pay_env(c);
        if ((st = pay_done(c, NULL, gz_pay_restored(&p->pay, NULL, &p->pout), GZ_CHE_OK, "restored", out)) != GZ_OK)
            return st;
    }
    for (uint32_t j = 0; j < GZ_PAY_MAX_INV; j++)
        if (p->pay.p.inv[j].used) sign_invoice(c, j);
    if ((st = pay_tick(c, out)) != GZ_OK) return st;
    return pay_views(c, 1, out);
}

/* The start: every channel bound again and its engine restored; the
 * member's funding output watched again (rule 4), with every penalty the
 * file holds ready, whether or not the signer binds. */
static gz_status_t op_start_ends(gz_node_t *c, gz_action_list_t *out);
static gz_status_t chp_resume(void *e, gz_action_list_t *out, int *more)
{
    gz_node_t *c = e;
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    const gz_chan_port_t *port = c->cfg.chan;
    uint8_t recorded[GZ_NODE_MAX_CHANNELS];
    *more = 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &P(c)->ch[i];
        k->from_backup = k->used && k->have_snap && (c->restored || k->snap_restores != c->np.restores_loaded);
    }
    if ((st = op_start_ends(c, out)) != GZ_OK || (st = op_live_at_start(c, out)) != GZ_OK) return st;
    /* B9-4 (d2-open.md 4.1): every saved channel's c, then every reservation not ended by Dead, recorded
     * with the signer at the start, before any bind. The channels come first (rev270a M-3): a signer short
     * of slots refuses an old reservation, never a live channel's c. A refused one derives nothing this run */
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        chp_chan_t *k = &p->ch[i];
        recorded[i] = (uint8_t)(k->used && idx_record(c, k->scope, k->key_epoch, k->key_index, k->c, k->channel_id));
    }
    for (uint32_t i = 0; i < CHP_IDX_MAX && st == GZ_OK; i++) {
        chp_idx_t *x = &p->idx[i];
        if (!x->used || x->state == 3u) continue;   /* RULE-NODE:IDX_DEAD_NOT_RECORDED */
        if (port->index(port->ctx, x->scope, x->epoch, x->key_index, x->c) != 0) {
            x->refused = 1;
            st = idx_line(out, "chan-index-refused", x->scope, x->epoch, x->c, "signer");
        }
    }
    /* SL2-B9 B9b, TH-3: every such reservation's round held again by the signer, before any bind */
    if (st == GZ_OK) st = hold_at_start(c, out);
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        text_t t;
        if (!k->used) continue;
        if (k->role == GZ_CH_SIDE_MEMBER && (st = watch_outpoint(k, out, k->chan_txid, k->chan_vout, CHP_BURY)) != GZ_OK) break;
#ifdef GZ_TEST_KINDS
        if (host_watches(k) && (st = watch_outpoint(k, out, k->chan_txid, k->chan_vout, CHP_BURY)) != GZ_OK) break;   /* RULE-NODE:HOST_WATCH_AT_START */
#endif
        if ((st = resume_breaches(c, k, out)) != GZ_OK) break;   /* a member's, from its latest chan_spend */
        lv_follow_breach(k);   /* a journal with field 11 and no revoked spender in field 10 */
        for (uint32_t j = 0; j < k->n_lwc && st == GZ_OK; j++) {   /* rule 4: the claims not yet checked */
            if (k->lwc[j].checked) continue;
            if ((st = watch_outpoint(k, out, k->lwc[j].prev_txid, k->lwc[j].prev_vout, CHP_BURY)) == GZ_OK)
                st = lwc_line(out, "chan-lwclaim-resumed", k, j, NULL);
        }
        if (st != GZ_OK) break;
        /* L-1: a revocation whose penalties did not fit is said, never dropped quietly; the
         * channel takes nothing more (full) */
        if (k->lost && (st = log_line(out, "chan-watch-lost", k, "what=load")) != GZ_OK) break;
        /* J-1 (journal.md 9.2a): each ladder the journal holds for the channel, checked at the load */
        for (uint32_t j = 0; j < k->n_lad && st == GZ_OK; j++) {
            t_head(&t, "chan-ladder", k);
            t_str(&t, " id=");
            t_u64(&t, k->lad[j].id);
            t_str(&t, " n=");
            t_n(&t, k->lad[j].n);
            t_str(&t, " rungs=");
            t_u64(&t, k->lad[j].count);
            t_str(&t, " top=");
            t_txid(&t, k->lad[j].top);
            st = log_text(out, &t);
        }
        if (st != GZ_OK) break;
        /* B9-4: its c recorded first (above); refused, the channel stays inactive (nothing of c derived), watched */
        if (!recorded[i]) {
            st = log_line(out, "chan-index-refused", k, "at=start");
            continue;
        }
        {   /* B9c: its terms, before any signer is bound to it */
            const char *why = ct_at_start(c, k);
            if (why) {
                memset(&k->ct, 0, sizeof k->ct);                                            /* RULE-NODE:CT_START_REFUSED */
                st = ct_line(out, "chan-terms-refused", k, why);
                continue;
            }
        }
        if (k->in_round && op_held_other(c, idx_by_id(p, k->channel_id))) {   /* another attempt's tree is held */
            st = log_line(out, "chan-parked", k, "at=start");
            continue;
        }
        if (!activate(c, k, NULL)) {
            st = log_line(out, "chan-bind-refused", k, NULL);
            continue;
        }
        if (k->ct.factory && (st = ct_line(out, "chan-terms", k, NULL)) != GZ_OK) break;
        if (k->role == GZ_CH_SIDE_HOST && c->cfg.keys.host_pub && c->cfg.keys.host_pub(c->cfg.keys.ctx, k->link.local.key)) {
            k->link.remote = k->peer;
            k->have_link = 1;
        }
        if (k->role == GZ_CH_SIDE_MEMBER && !gz_chw_room(k->file, 2)) k->full = 1;
        t_head(&t, "chan-resumed", k);
        t_str(&t, " own_n=");
        t_n(&t, k->e.p.own_n);
        t_str(&t, " other_n=");
        t_n(&t, k->e.p.other_n);
        t_str(&t, " other_revoked=");
        t_n(&t, k->e.p.other_revoked);
        t_str(&t, " entries=");
        t_u64(&t, k->file->n_entries);
#ifdef GZ_TEST_KINDS
        /* tests (spec/journal.md 9.5, T1.2): the snapshot the start restored, by its digest, for a test to compare
         * with the journal's newest record decoded by its own reader */
        if (k->have_snap) {
            t_str(&t, " restored=");
            t_digest(&t, &k->snap, sizeof k->snap);
            t_str(&t, " high=");
            t_n(&t, k->revoked_high);
            /* the engine's states as restored, after the decoder's fix-up (rev354d-a M1): each one's claim_delay
             * (own, other, prev, held) and leaf form */
            t_str(&t, " d=");
            t_u64(&t, k->e.p.own_state.claim_delay);
            t_str(&t, ",");
            t_u64(&t, k->e.p.other_state.claim_delay);
            t_str(&t, ",");
            t_u64(&t, k->e.p.prev_state.claim_delay);
            t_str(&t, ",");
            t_u64(&t, k->e.p.held_state.claim_delay);
            t_str(&t, " form=");
            t_u64(&t, k->e.p.own_state.leaf_form);
            t_str(&t, ",");
            t_u64(&t, k->e.p.other_state.leaf_form);
            t_str(&t, ",");
            t_u64(&t, k->e.p.prev_state.leaf_form);
            t_str(&t, ",");
            t_u64(&t, k->e.p.held_state.leaf_form);
        }
#endif
        st = log_text(out, &t);
        stop_restored(k);   /* before the payment engine or any message has it */
    }
#ifdef GZ_TEST_KINDS
    if (st == GZ_OK && P(c)->have_psnap) {
        text_t t;
        t.n = 0;
        t.s[0] = 0;
        t_str(&t, "pay-restored digest=");
        t_digest(&t, &P(c)->psnap, sizeof P(c)->psnap);
        st = log_text(out, &t);
    }
#endif
    if (st == GZ_OK) st = pay_resume(c, out);
    return st;
}

static gz_status_t chp_handle(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_node_t *c = e;
    gz_status_t st;
    switch (ev->kind) {
    case GZ_EVENT_MESSAGE_RECEIVED: return on_message(c, ev, out);
    case GZ_EVENT_PEER_CONNECTED:
    case GZ_EVENT_PEER_DISCONNECTED: return on_peer(c, ev, out);
    case GZ_EVENT_CHAIN:
#ifdef GZ_TEST_KINDS
        if (c->cfg.host && ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT) return host_spent(c, &ev->u.chain, out);
        if (c->cfg.host && ev->u.chain.kind == GZ_CHAIN_OUTPOINT_UNSPENT) host_unspent(c, &ev->u.chain);
        if (c->cfg.host && (ev->u.chain.kind == GZ_CHAIN_WATCH_SYNCED || ev->u.chain.kind == GZ_CHAIN_WATCH_PENDING ||
                            ev->u.chain.kind == GZ_CHAIN_WATCH_FAILED))
            return host_watch_word(c, &ev->u.chain, out);
#endif
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT) return on_spent(c, &ev->u.chain, out);
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_UNSPENT) {
            /* the penalties that rested there go out again (10.3b rule 7), then what the member is shown (10.3b) */
            if ((st = on_unspent(c, &ev->u.chain, out)) != GZ_OK) return st;
            return lv_unspent(c, &ev->u.chain, out);
        }
        if (ev->u.chain.kind == GZ_CHAIN_WATCH_SYNCED || ev->u.chain.kind == GZ_CHAIN_WATCH_PENDING ||
            ev->u.chain.kind == GZ_CHAIN_WATCH_FAILED)
            return lv_watch_word(c, &ev->u.chain, out);
        if (ev->u.chain.kind == GZ_CHAIN_SPEND_ONE_SOURCE) return on_spent_one_source(c, &ev->u.chain, out);
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP && (st = on_tip(c, &ev->u.chain, out)) != GZ_OK) return st;
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP)
            for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
                if (P(c)->ch[i].used && P(c)->ch[i].live.unbound) P(c)->ch[i].live.due = 1;     /* RULE-NODE:OP_LIVE_BINDS_AGAIN */
        if (ev->u.chain.kind == GZ_CHAIN_NEW_TIP || ev->u.chain.kind == GZ_CHAIN_TIP_SYNCED) {
#ifdef GZ_TEST_KINDS
            if ((st = pay_ask_tip(c, out)) != GZ_OK) return st;                         /* RULE-NODE:PAY_AT_TIP */
#endif
            if ((st = reest_go(c, 0, out)) != GZ_OK) return st;                         /* RULE-NODE:REEST_AT_TIP */
            return pay_tick(c, out);
        }
        return GZ_OK;
    case GZ_EVENT_USER_COMMAND: return on_command(c, ev->u.user.bytes, out);
    default: return GZ_OK;
    }
}

/* CN-18 (channel.md 14; safety-rule.md 12): a member's channel frozen
 * because its factory, holding a balance, failed the zero-balance gate (at
 * the start, or asked for a credit). Once per channel and run, after the
 * call that froze it:
 *   - gate_failed is raised (at_risk, local-api.md 11.4), naming the factory;
 *   - payments stop: the engine cleared gate_passed, which the payment engine
 *     reads (L1), and the frozen engine signs, revokes, releases and fails
 *     back nothing (13.2), so nothing the member is owed is lowered;
 *   - the factory is left alone by its held path: the exit engine starts it
 *     with reason gate_failed at the next tip (gz_xs_gate_failed), in its
 *     own bracket, since its records are its own (area 0x0007).
 * The close path signs nothing that pays less (gz_chp_gate_failed, CCL-7).
 * [MILESTONE-ONLY] MT-19 (the zero-balance gate's INTERIM parts): today every
 * factory a member can hold is INTERIM, so only a test reaches this; real
 * 1.0 keeps it as the design-2 re-run's fail-closed branch. */
static gz_status_t gate_failed_check(gz_node_t *c, gz_action_list_t *out)
{
    chp_t *p = P(c);
    gz_status_t st = GZ_OK;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS && st == GZ_OK; i++) {
        chp_chan_t *k = &p->ch[i];
        if (!k->used || !k->active || k->role != GZ_CH_SIDE_MEMBER || !gz_che_frozen(&k->e)) continue;
        /* asked again at every event until the exit slot has room (revcna L-2) */
        if (!k->gf_queued) k->gf_queued = gz_xs_gate_failed(c, k->scope);           /* RULE-NODE:CN18_LEAVE */
        if (k->gf_raised) continue;
        k->gf_raised = 1;
        uint8_t name[32];
        chp_name(k, name);
        st = gz_view_attention_gate_failed(c, k->scope, name, out);                                  /* RULE-NODE:CN18_ALERT */
        if (st == GZ_OK) st = log_line(out, "chan-gate-failed", k, k->gf_queued ? "what=frozen leave=held_path"
                                                                                : "what=frozen leave=waits_room");
    }
    return st;
}

int gz_chp_gate_failed(const gz_node_t *c, const uint8_t scope[32])
{
    const chp_t *p = c->chp_on ? c->chp : NULL;
    if (!p) return 0;
    for (int i = 0; i < GZ_NODE_MAX_CHANNELS; i++)
        if (p->ch[i].used && p->ch[i].active && memcmp(p->ch[i].scope, scope, 32) == 0 && gz_che_frozen(&p->ch[i].e))
            return 1;
    return 0;
}

static gz_status_t chp_resume_all(void *e, gz_action_list_t *out, int *more)
{
    gz_status_t st;
    P((gz_node_t *)e)->lv_saves = 0;
    st = chp_resume(e, out, more);
    if (st == GZ_OK) st = gate_failed_check(e, out);
    if (st == GZ_OK) st = stop_after(e, out);
    if (st == GZ_OK) st = lv_after(e, out);
    return st == GZ_OK ? chan_notice(e, out) : st;
}

static gz_status_t chp_handle_all(void *e, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st;
    P((gz_node_t *)e)->lv_saves = 0;
    st = chp_handle(e, ev, out);
    if (st == GZ_OK) st = gate_failed_check(e, out);
    if (st == GZ_OK) st = stop_after(e, out);
    if (st == GZ_OK) st = lv_after(e, out);
    return st == GZ_OK ? chan_notice(e, out) : st;
}

static const gz_engine_ops_t CHP_OPS = {
    (uint16_t)GZ_AREA_CHANNEL, chp_load, chp_resume_all, chp_handle_all, CHP_PART_STEP_ACTIONS, CHP_PART_STEP_BYTES, 0,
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
        if (!port->keys || !port->bind || !port->unbind || !port->index) return GZ_ERR_ARGUMENT;   /* B9-4: the register too */
    }
    c->chp = &((sg_mem_t *)c->cfg.sign_mem)->chan;
    memset(c->chp, 0, sizeof *c->chp);
    c->chp_on = 1;
    {
        /* the payment part: with the node key's three calls, or none of them */
        const gz_chan_port_t *port = c->cfg.chan;
        int n = !!port->node_id + !!port->onion_ecdh + !!port->invoice;
        if (n != 0 && n != 3) {
            c->chp_on = 0;
            c->chp = NULL;
            return GZ_ERR_ARGUMENT;
        }
        c->chp->pay_on = n == 3;
    }
    return GZ_OK;
}

/* ---- the idle lock (local-api.md 4.10; B0-4, B0-13) ---- */

void gz_chp_il_freeze(gz_node_t *c, int on)
{
    chp_t *p = c->chp;
    if (p) gz_pay_freeze(&p->pay, on);
}

gz_il_item_t *gz_il_add(gz_il_holds_t *h, uint8_t kind)
{
    gz_il_item_t *it;
    if (h->n_items >= GZ_IL_MAX_ITEMS) return NULL;   /* the lock still holds: n_items > 0 */
    it = &h->items[h->n_items++];
    memset(it, 0, sizeof *it);
    it->kind = kind;
    return it;
}

/* The H3 items of the channels and payments, in IL-6's order:
 *   (a) the member's released, unremoved incoming payments, each with its
 *       amount and date (gz_pay_claim_date: go_on_chain_by(h) while its
 *       own route is open, else h − A, I-2). With the payment engine held (its
 *       record refused at the start, rev206b L-1) the saved record still
 *       names them: each released one is reported from it, its date from
 *       the channel's terms when known (fail closed, IL-D12; revlbb M2,
 *       revlba L-1);
 *   (c) a breach being answered on a member's channel whose penalties are
 *       not all buried: held whatever the rungs, since this engine does not
 *       compare them with the needed rate (fail closed, D-235-3);
 * (b) comes from the exit slots (gz_xs_il_holds), and chain_in_doubt is
 * added by gz_node_il_holds. A hold ends when the
 * payment record ends, not at a burial B deep (D-lockbuild-6): later,
 * never sooner. */
void gz_chp_il_holds(const gz_node_t *c, gz_il_holds_t *h)
{
    const chp_t *p = c->chp;
    gz_pay_hold_t ph[GZ_PAY_MAX_IN];
    uint32_t n = 0, i;
    gz_il_item_t *it;
    if (!p) return;
    if (p->pay_ready) {
        n = gz_pay_holds(&p->pay, ph, GZ_PAY_MAX_IN);   /* RULE-IL:NODE_H3A */
        for (i = 0; i < n && i < GZ_PAY_MAX_IN; i++) {
            if (!(it = gz_il_add(h, GZ_IL_K_PAYMENT_CLAIM))) break;
            it->ch = ph[i].ch;
            it->id = ph[i].id;
            it->amount_sat = ph[i].amount_sat;
            it->deadline = ph[i].go_on_chain_by;
            it->h = ph[i].h;
            memcpy(it->hash, ph[i].hash, 32);
        }
    } else if (p->pay_on && (p->pay_held || p->have_psnap) && p->have_psnap &&
               p->psnap.role == (uint8_t)GZ_CH_SIDE_MEMBER) {
        for (i = 0; i < GZ_PAY_MAX_IN; i++) {   /* RULE-IL:HELD_ENGINE_HOLDS */
            const gz_pay_in_t *r = &p->psnap.in[i];
            if (!r->used || r->state != GZ_PAY_IN_RELEASED) continue;
            n++;
            if (!(it = gz_il_add(h, GZ_IL_K_PAYMENT_CLAIM))) continue;
            it->ch = r->ch;
            it->id = r->id;
            it->amount_sat = r->amount;
            it->h = r->cltv;
            if (r->ch < p->pcfg.n_ch && p->pcfg.ch[r->ch].n) {
                const gz_pay_chan_t *pc = &p->pcfg.ch[r->ch];
                it->deadline = gz_pay_claim_date(r->cltv, c->tip, pc->n, pc->A, pc->B, pc->M, NULL);   /* I-2 */
            }
            memcpy(it->hash, r->hash, 32);
        }
    }
    for (i = 0; i < GZ_NODE_MAX_CHANNELS; i++) {
        const chp_chan_t *k = &p->ch[i];
        if (!k->used || k->role != GZ_CH_SIDE_MEMBER || !k->n_breach || !k->n_retry) continue;
        if (!(it = gz_il_add(h, GZ_IL_K_FEE_SHORT))) break;   /* RULE-IL:NODE_H3C */
        it->ch = (uint32_t)i;
        it->amount_sat = k->funding_amount;
        n++;
    }
}

int gz_chp_slot_scope(const gz_node_t *c, uint32_t ch, uint8_t scope[32])
{
    const chp_t *p = c ? c->chp : NULL;
    if (!p || ch >= GZ_NODE_MAX_CHANNELS || !p->ch[ch].used) return 0;
    memcpy(scope, p->ch[ch].scope, 32);
    return 1;
}

uint32_t gz_chp_slot_breaches(const gz_node_t *c, uint32_t ch)
{
    const chp_t *p = c ? c->chp : NULL;
    if (!p || ch >= GZ_NODE_MAX_CHANNELS || !p->ch[ch].used || p->ch[ch].role != GZ_CH_SIDE_MEMBER) return 0;
    return p->ch[ch].n_breach;
}

/* The stand-in exit plan's watch interval, W - B - A - M (exit.md 4.4), for the duty's date; the verdict read
 * here does not depend on it. */
#define CHP_XD_INTERVAL (CHP_DELAY - PAY_B - PAY_A - PAY_M)

static uint64_t xd_msat(uint64_t sat) { return sat > UINT64_MAX / 1000u ? UINT64_MAX : sat * 1000u; }

int gz_chp_slot_xd(const gz_node_t *c, uint32_t ch)
{
    const chp_t *p = c ? c->chp : NULL;
    const chp_chan_t *k;
    gz_xd_chan_t x;
    gz_xd_in_t in;
    gz_xd_duty_t d;
    if (!p || ch >= GZ_NODE_MAX_CHANNELS || !p->ch[ch].used || p->ch[ch].role != GZ_CH_SIDE_MEMBER) return GZ_CHP_XD_NONE;
    k = &p->ch[ch];
    if (!k->on_chain && !k->fund_seen) return GZ_CHP_XD_OPEN;
    /* the channel as the member's own records hold it; one not bound again, or from a restore, is never
     * taken as drained (exit.md 6.7), and any update in the log counts as under way */
    memset(&x, 0, sizeof x);
    x.restored = (uint8_t)(c->restored || !k->active);
    if (k->active) {
        const gz_che_persist_t *s = &k->e.p;
        x.own_msat = xd_msat(s->own_state.member_balance);
        x.host_msat = xd_msat(s->other_state.member_balance);
        x.own_htlcs = s->own_state.n_htlcs;
        x.host_htlcs = s->other_state.n_htlcs;
        x.pending = (uint8_t)(s->waiting_revoke || s->n_upd != 0);
    }
    memset(&in, 0, sizeof in);
    in.tip = c->tip;
    in.interval = CHP_XD_INTERVAL;
    in.bury = CHP_BURY;
    /* spent by the record alone (a start, before the chain answered): not explained, at no depth. A revoked
     * commitment's outputs are not listed here (the member program's wiring, SLICE-3-PLAN 7.3): by the
     * duty's rule each is then missing and owed, so a breach holds the duty.
     * [MILESTONE-ONLY] MT-48 (payouts only on the creation round's outputs): no payout at E spends a channel
     * output, so none is told apart here and one would read as a spend not explained (the duty held, the safe
     * side). Real 1.0: the wiring of SLICE-3-PLAN 7.3 rule 4 names it GZ_XD_SPEND_PAYOUT from the payouts held. */
    in.spend.kind = k->fund_seen ? k->fund_kind : (uint8_t)GZ_XD_SPEND_UNEXPLAINED;
    in.spend.depth = k->fund_seen ? k->fund_conf : 0;
    if (gz_xd_duty(&x, &in, &d) != GZ_XD_OK) return GZ_CHP_XD_DUTY;
    if (d.penalty_duty || d.payout_watch || d.breach || d.escalate || d.owed) return GZ_CHP_XD_DUTY;
    return GZ_CHP_XD_ENDED;
}

int gz_chp_il_claims_rec(const gz_node_t *c, const gz_record_t *rec, gz_il_holds_t *h)
{
    const chp_t *p = c ? c->chp : NULL;
    gz_bytes_t v;
    uint8_t role;
    memset(h, 0, sizeof *h);
    if (!p || !rec || (rec->type >> 16) != 0x0006u) return -1;
    if (!fix(rec->bytes, 2, 4, &v) || pay_rec_type(gz_get_u32(v.data)) != rec->type) return -1;
    if (!fix(rec->bytes, 4, sizeof(gz_pay_persist_t), &v)) return -1;
    memcpy(&role, v.data + offsetof(gz_pay_persist_t, role), 1);
    if (role != (uint8_t)GZ_CH_SIDE_MEMBER) return 0;
    for (uint32_t i = 0; i < GZ_PAY_MAX_IN; i++) {
        gz_pay_in_t r;
        gz_il_item_t *it;
        memcpy(&r, v.data + offsetof(gz_pay_persist_t, in) + i * sizeof r, sizeof r);
        if (!r.used || r.state != GZ_PAY_IN_RELEASED || !(it = gz_il_add(h, GZ_IL_K_PAYMENT_CLAIM))) {
            wipe(&r, sizeof r);   /* it carries the preimage */
            continue;
        }
        it->ch = r.ch;
        it->id = r.id;
        it->amount_sat = r.amount;
        it->h = r.cltv;
        if (r.ch < p->pcfg.n_ch && p->pcfg.ch[r.ch].n) {
            const gz_pay_chan_t *pc = &p->pcfg.ch[r.ch];
            it->deadline = gz_pay_claim_date(r.cltv, c->tip, pc->n, pc->A, pc->B, pc->M, NULL);   /* I-2 */
        }
        memcpy(it->hash, r.hash, 32);
        wipe(&r, sizeof r);   /* it carries the preimage */
    }
    return 1;
}

uint32_t gz_chp_il_unreleased(const gz_node_t *c)
{
    const chp_t *p = c->chp;
    return p && p->pay_ready ? gz_pay_unreleased_in(&p->pay) : 0;
}
