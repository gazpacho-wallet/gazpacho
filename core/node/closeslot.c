/* The cooperative close in the composite (spec/close.md; Slice 1.5 S14): both
 * roles, in the exit area (ENG_EXIT), beside the exit engines of the same
 * factories. Its state is in the caller's close memory (node.h close_mem).
 *
 *   THE BASIS. What a party needs of a Live factory to close it, saved as
 *   close_basis when the factory goes Live (a member, beside exit_live) or at
 *   the check before funding (the host, beside exit_hold): the funding, the
 *   participants, E, the chain, and a member's way back to its host (the
 *   host's key and address, its own contribution key's epoch and index).
 *   Rounds and lobbies leave memory; the basis does not.
 *
 *   THE MEMBER. The person's word (close_approval: approve, decline,
 *   withdraw) is saved; while an approval or a decline stands the member keeps
 *   a link to the host, so that a check can reach it, and answers each
 *   close_check with gz_cm_answer (its own C40 view: a Slice 1.5 member never
 *   closes without the person's approval, E_life is never reached). A proposal
 *   is built and checked with gz_close_member_check (CCL-1 to CCL-14) and
 *   checked again at signing (may_sign); the signed close is held, saved in
 *   round_signed's batch (MJ3), broadcast and watched to burial, where the
 *   factory's exit engine ends with ended_how 6.
 *
 *   THE HOST (GZ_CMD_CLOSE). H40 item 8's time bound, no recovery begun, a
 *   destination; a close_check to every member, sent again until answered;
 *   one answer not ready (or the deadline) cancels it. All ready: close_plan
 *   saved, then the round proposed (purpose 4), the host's own build checked
 *   against its plan and the answers (H40 item 10). An attempt that failed on
 *   a silence (a step's deadline, a member gone, a member's restart) is tried
 *   again (6.5, H40 items 6 and 9): the same close_check sent to every member
 *   again, a fresh ready answer from each stating the plan's amount, then the
 *   next attempt with the same member amounts; at most CL_MAX_ATTEMPTS. A
 *   refusal, a fault or a changed answer cancels. The signed close is held,
 *   broadcast and watched as a member's.
 *
 *   A member's attempt left Unfinished (its partial signature out, no result)
 *   is resolved with the funding output's spend at depth B: Live if the close
 *   buried is that attempt's own bytes, Dead otherwise; its pause ends then.
 *
 * THE ENGINE RULE. Nothing a peer, the chain or the person can cause is an
 * error here: a refusal is a refusal, a line, a count. */
#include "internal.h"
#include "gazpacho/close.h"
#include "gazpacho/close_member.h"
#include "gazpacho/exit_engine.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdint.h>
#include <string.h>

/* A close paying every member and the host is one signing item (D-s2b-3-1; review A of #281, M-pre-1): the
 * close at GZ_SIGN_MAX_MEMBERS members is GZ_CLOSE_MAX_TX less the outputs of the members past them. */
_Static_assert(GZ_CLOSE_MAX_TX - 43u * (GZ_CLOSE_MAX_MEMBERS - GZ_SIGN_MAX_MEMBERS) <= GZ_SIGN_MAX_TX,
               "a close of the most members the engine signs is one item");

#define CL_MAX_ATTEMPTS 3u                /* a host's proposals of one check (GZ_CM_MAX_ATTEMPTS holds them) */
#define CL_RESEND_MS 3000u                /* a check unanswered is sent again */
#define CL_ANSWER_DUE_MS 20000u           /* the answers' deadline (close_check record 6) */
#define CL_PAUSE_MS 120000u               /* a ready member's pause (record 8) */
#define CL_STEP_MS 30000u                 /* each signing step's deadline */
#define CL_TIMER_ID 1u                    /* the close's one timer, in the exit area */
#define CL_TICK_MS 1000u
#define CL_RATE_DEFAULT 100u              /* sat/kvB: the owner's 0.1 sat/vB */
#define CL_RATE_CEILING_DEFAULT 5000u     /* a member with no rate ceiling of its own */

enum { CLH_NONE = 0, CLH_CHECKING, CLH_SIGNING, CLH_HELD, CLH_CANCELLED };

typedef struct {
    int used;
    int bi;                               /* its basis */
    gz_cm_t cm;                           /* the held closes, the pause, the person's word */
    int linked;                           /* member: the CONNECT to the host stands */
    int watched;                          /* the funding outpoint watched by the close itself */
    int spend_seen;                       /* a spend of the funding output by something else than a held close */
    /* the host's round */
    int hstate;
    uint8_t check_id[32];
    uint64_t due_ms, resend_ms;           /* the monotonic clock */
    gz_pset_t ready, answered;            /* member j (1-based) is in the set */
    uint16_t alen[GZ_SIGN_MAX_PARTICIPANTS];
    uint8_t answers[GZ_SIGN_MAX_PARTICIPANTS][CL_ANSWER_MAX];
    uint64_t plan[GZ_SIGN_MAX_PARTICIPANTS];
    uint64_t feerate;
    uint8_t host_script[34];
    uint16_t attempt;
    int planned;
    uint32_t own_refused;                 /* H40 item 10: the member the host's own check named (0 none) */
    int resume;                           /* the host restarted with this plan's attempt in flight (7.3): its check
                                           * is sent again at the start, the next attempt proposed under it */
} cl_t;

/* An outcome the signing engine reported while the close was calling it (U1): handled after the call. */
typedef struct {
    int kind;
    uint8_t scope[32], round_id[32];
    int has_round;
} cl_pending_t;

struct cl_mem {
    cl_basis_t basis[CL_BASES];
    cl_basis_t work_basis;                /* a basis being made (exitslot.c) */
    uint32_t basis_next;
    cl_t e[GZ_NODE_CLOSES];
    int started, timer_set, in_call;
    uint32_t load_skipped;                /* close records whose basis was not held at load */
    size_t n_pend;
    cl_pending_t pend[4];
    /* work */
    uint8_t rec[2048 + 130 * GZ_SIGN_MAX_PARTICIPANTS];
    gz_record_t r;
    uint8_t msg[GZ_RMSG_HEADER + 512];
    uint8_t amounts_be[8 * GZ_SIGN_MAX_PARTICIPANTS];
    uint8_t answers_buf[GZ_SIGN_MAX_PARTICIPANTS * (CL_ANSWER_MAX + 2)];
    gz_tree_proposal_t p;
    gz_rmsg_propose_t pr;
    gz_sign_msg_t sm;
    gz_close_tx_t tx;
    uint8_t parts_buf[130 * GZ_SIGN_MAX_PARTICIPANTS];   /* close_basis's participants, being written */
    gz_close_tx_t tx_view;                /* the local API's reads (gz_node_close_view, _preview) */
    uint8_t signed_tx[GZ_CM_MAX_SIGNED];
    gz_close_member_t view;
    int view_why;                         /* why view.recorded_balance is not 0: GZ_CHP_CLOSE_* (view_of) */
    gz_close_prior_t prior[GZ_SIGN_MAX_ROUNDS + 1];   /* the rounds held, and one for any that left memory */
    gz_sign_msg_t sm_prior;               /* an earlier attempt's proposal, read for CCL-12 */
    gz_rmsg_propose_t pr_prior;
};

static size_t last_save(const gz_node_t *c, const gz_action_list_t *out);

size_t gz_node_close_size(void)
{
    return sizeof(struct cl_mem);
}

static int same(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

static uint64_t now_ms(const gz_node_t *c) { return c->ports.clock.now_ms(c->ports.clock.ctx); }
static uint64_t mono(const gz_node_t *c) { return c->ports.clock.mono_ms(c->ports.clock.ctx); }

int gz_cl_on(const gz_node_t *c) { return c->cl != NULL; }

cl_basis_t *gz_cl_work(gz_node_t *c) { return &c->cl->work_basis; }

gz_status_t gz_cl_init(gz_node_t *c)
{
    c->cl = NULL;
    /* The close needs the signing engine (its rounds), the exit table (its end) and a secp256k1 context. */
    if (!c->cfg.close_mem || c->cfg.close_mem_size < sizeof(struct cl_mem) || !c->sign_on || !gz_xs_on(c) ||
        (uintptr_t)c->cfg.close_mem % _Alignof(struct cl_mem) != 0)
        return GZ_OK;
    c->cl = c->cfg.close_mem;
    memset(c->cl, 0, sizeof *c->cl);
    return GZ_OK;
}

/* ---- lines ------------------------------------------------------------------ */

static gz_status_t cl_line(gz_node_t *c, gz_action_list_t *out, const char *what, const uint8_t *scope, const char *k,
                           uint64_t v)
{
    static const char H[] = "0123456789abcdef";
    char t[160];
    size_t at = 0;
    for (const char *s = what; *s && at + 1 < sizeof t; s++) t[at++] = *s;
    if (scope) {
        const char *s = " scope=";
        while (*s && at + 1 < sizeof t) t[at++] = *s++;
        for (int i = 0; i < 4 && at + 2 < sizeof t; i++) {
            t[at++] = H[scope[i] >> 4];
            t[at++] = H[scope[i] & 15];
        }
    }
    if (k) {
        char d[24];
        int n = 0;
        while (*k && at + 1 < sizeof t) t[at++] = *k++;
        do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (n > 0 && at + 1 < sizeof t) t[at++] = d[--n];
    }
    t[at] = 0;
    return np_log(c, out, t);
}

/* ---- the basis ------------------------------------------------------------------ */

static int basis_find(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t i = 0; i < CL_BASES; i++)
        if (c->cl->basis[i].used && same(c->cl->basis[i].scope, scope, 32)) return (int)i;
    return -1;
}

static int entry_find(const gz_node_t *c, const uint8_t scope[32])
{
    for (int i = 0; i < GZ_NODE_CLOSES; i++)
        if (c->cl->e[i].used && same(c->cl->basis[c->cl->e[i].bi].scope, scope, 32)) return i;
    return -1;
}

static cl_basis_t *basis_of(gz_node_t *c, const cl_t *e) { return &c->cl->basis[e->bi]; }

static int partials_out(const gz_node_t *c, const uint8_t scope[32]);

/* An entry with nothing to keep (revcl2b M1): the host's, no check in progress, nothing held, no plan to
 * resume; a member's, not paused, nothing held, no partial signature out, no standing word (its link and
 * answers are the entry's). Its funding watch stays (the exit area's, shared with the factory's exit engine). */
static int entry_idle(const gz_node_t *c, const cl_t *e)
{
    const cl_basis_t *b = &c->cl->basis[e->bi];
    if (e->cm.n || e->cm.paused) return 0;
    if (b->spent && !partials_out(c, b->scope)) return 1;                             /* the factory has ended */
    if (b->host) return (e->hstate == CLH_NONE || e->hstate == CLH_CANCELLED) && !e->resume;
    return !e->linked && e->cm.approval != GZ_CA_APPROVED && e->cm.approval != GZ_CA_DECLINED &&
           !partials_out(c, b->scope);
}

/* The entry of basis bi: the one it has, or a free one: an ended close's, else an idle one's. -1: full. */
static int entry_take(gz_node_t *c, int bi)
{
    cl_basis_t *b = &c->cl->basis[bi];
    int i = entry_find(c, b->scope);
    if (i >= 0) return i;
    for (int pass = 0; pass < 3; pass++)
        for (int k = 0; k < GZ_NODE_CLOSES; k++) {
            cl_t *e = &c->cl->e[k];
            if (e->used && !(pass == 1 && e->cm.ended) && !(pass == 2 && entry_idle(c, e))) continue;   /* RULE-NODE:CLOSE_ENTRY_IDLE */
            memset(e, 0, sizeof *e);
            e->used = 1;
            e->bi = bi;
            gz_cm_init(&e->cm, b->scope, b->funding.txid, b->funding.vout, gz_exit_signet().B, NULL, NULL);
            e->cm.approval = b->approval;
            e->cm.approval_ms = b->approval_ms;
            return k;
        }
    return -1;
}

/* The funding outpoint, watched by the close for as long as its entry is in use, so that a spend by anything
 * else (a unilateral step) is seen whatever the factory's exit engine holds (CCL-3, the answer's reason 5). */
static gz_status_t watch_funding(gz_node_t *c, cl_t *e, gz_action_list_t *out)
{
    gz_action_t a = {.kind = GZ_ACTION_WATCH_OUTPOINT};
    if (e->watched || e->cm.ended) return GZ_OK;
    e->watched = 1;
    a.u.watch_outpoint.outpoint = c->cl->basis[e->bi].funding;
    a.u.watch_outpoint.depth = gz_exit_signet().B;
    return gz_action_list_add(out, &a);                                               /* RULE-NODE:CLOSE_WATCHES_FUNDING */
}

static gz_status_t save1(gz_node_t *c, gz_action_list_t *out, uint32_t type, size_t len)
{
    gz_action_t a = {.kind = GZ_ACTION_SAVE};
    c->cl->r.type = type;
    c->cl->r.bytes.data = c->cl->rec;
    c->cl->r.bytes.len = len;
    a.u.save.records = &c->cl->r;
    a.u.save.n_records = 1;
    return gz_action_list_add(out, &a);
}

static size_t basis_enc(gz_node_t *c, const cl_basis_t *b)
{
    uint8_t *o = c->cl->rec, v[40];
    size_t cap = sizeof c->cl->rec, at = 0;
    gz_status_t st = gz_rec_put(o, cap, &at, 0, b->scope, 32);
    v[0] = (uint8_t)b->host;
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 2, v, 1);
    memcpy(v, b->funding.txid, 32);
    gz_put_u32(v + 32, b->funding.vout);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 4, v, 36);
    gz_put_u64(v, b->amount);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 6, v, 8);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 8, b->script, 34);
    if (st == GZ_OK && b->n_parts) {
        size_t need = 130u * b->n_parts;
        if (at + need + 8 > cap) return 0;
        /* the participants back to back, in the close's memory (no large buffer on the stack) */
        uint8_t *tmp = c->cl->parts_buf;
        for (uint32_t i = 0; i < b->n_parts; i++) {
            memcpy(tmp + 130 * i, b->parts[i].factory_key, 33);
            memcpy(tmp + 130 * i + 33, b->parts[i].contribution_key, 33);
            memcpy(tmp + 130 * i + 66, b->parts[i].bind_by_contribution, 64);
        }
        st = gz_rec_put(o, cap, &at, 10, tmp, need);
    }
    gz_put_u32(v, b->me);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 12, v, 4);
    gz_put_u32(v, b->end_height);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 14, v, 4);
    gz_put_u32(v, b->terms_version);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 16, v, 4);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 18, b->terms_digest, 32);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 20, b->chain, 32);
    gz_put_u64(v, b->rate_floor);
    gz_put_u64(v + 8, b->rate_ceiling);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 22, v, 16);
    memcpy(v, b->host_key.key, 33);
    gz_put_u32(v + 33, b->key_epoch);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 24, v, 37);
    return st == GZ_OK ? at : 0;
}

/* Field 24 holds the host key and the key's epoch; the index is field 28 (u32), the address field 26. */
static gz_status_t basis_save(gz_node_t *c, const cl_basis_t *b, gz_action_list_t *out)
{
    size_t at = basis_enc(c, b);
    uint8_t v[4];
    if (!at) return gz_c_bug(c, ENG_EXIT);
    {
        gz_status_t st = b->host ? GZ_OK : gz_rec_put(c->cl->rec, sizeof c->cl->rec, &at, 26, b->addr, b->addr_len);
        gz_put_u32(v, b->key_index);
        if (st == GZ_OK) st = gz_rec_put(c->cl->rec, sizeof c->cl->rec, &at, 28, v, 4);
        if (st != GZ_OK) return gz_c_bug(c, ENG_EXIT);
    }
    /* journal.md: in the batch of the exit record just saved (exit_live, a member's; exit_hold, the host's), so
     * that no restart sees a Live factory without its basis (qr214 L1) */
    size_t join = last_save(c, out);
    if (join != SIZE_MAX) {                                                           /* RULE-NODE:CLOSE_BASIS_JOINS */
        c->cl->r.type = GZ_CL_REC_BASIS;
        c->cl->r.bytes.data = c->cl->rec;
        c->cl->r.bytes.len = at;
        return gz_action_list_save_append(out, join, &c->cl->r, 1);
    }
    return save1(c, out, GZ_CL_REC_BASIS, at);
}

static int fld(gz_bytes_t r, uint64_t type, size_t len, gz_bytes_t *v)
{
    return gz_rec_find(r, type, v) == 1 && (len == 0 || v->len == len);
}

static int basis_dec(gz_bytes_t r, cl_basis_t *b)
{
    gz_bytes_t v;
    memset(b, 0, sizeof *b);
    if (!gz_rec_valid(r) || !fld(r, 0, 32, &v)) return 0;
    memcpy(b->scope, v.data, 32);
    if (!fld(r, 2, 1, &v) || v.data[0] > 1) return 0;
    b->host = v.data[0];
    if (!fld(r, 4, 36, &v)) return 0;
    memcpy(b->funding.txid, v.data, 32);
    b->funding.vout = gz_get_u32(v.data + 32);
    if (!fld(r, 6, 8, &v)) return 0;
    b->amount = gz_get_u64(v.data);
    if (!fld(r, 8, 34, &v)) return 0;
    memcpy(b->script, v.data, 34);
    if (!fld(r, 10, 0, &v) || v.len % 130 != 0 || v.len / 130 < 2 || v.len / 130 > GZ_NODE_MAX_PARTICIPANTS) return 0;
    b->n_parts = (uint32_t)(v.len / 130);
    for (uint32_t i = 0; i < b->n_parts; i++) {
        memcpy(b->parts[i].factory_key, v.data + 130 * i, 33);
        memcpy(b->parts[i].contribution_key, v.data + 130 * i + 33, 33);
        memcpy(b->parts[i].bind_by_contribution, v.data + 130 * i + 66, 64);
    }
    if (!fld(r, 12, 4, &v)) return 0;
    b->me = gz_get_u32(v.data);
    if (b->me >= b->n_parts || (b->host != (b->me == 0))) return 0;
    if (!fld(r, 14, 4, &v)) return 0;
    b->end_height = gz_get_u32(v.data);
    if (!fld(r, 16, 4, &v)) return 0;
    b->terms_version = gz_get_u32(v.data);
    if (!fld(r, 18, 32, &v)) return 0;
    memcpy(b->terms_digest, v.data, 32);
    if (!fld(r, 20, 32, &v)) return 0;
    memcpy(b->chain, v.data, 32);
    if (!fld(r, 22, 16, &v)) return 0;
    b->rate_floor = gz_get_u64(v.data);
    b->rate_ceiling = gz_get_u64(v.data + 8);
    if (!fld(r, 24, 37, &v)) return 0;
    memcpy(b->host_key.key, v.data, 33);
    b->key_epoch = gz_get_u32(v.data + 33);
    if (!fld(r, 28, 4, &v)) return 0;
    b->key_index = gz_get_u32(v.data);
    if (!b->host) {
        if (!fld(r, 26, 0, &v) || v.len > GZ_LOBBY_MAX_ADDRESS) return 0;
        if (v.len) memcpy(b->addr, v.data, v.len);                                   /* none: NULL data */
        b->addr_len = (uint8_t)v.len;
    }
    b->used = 1;
    return 1;
}

static int basis_put(gz_node_t *c, const cl_basis_t *b)
{
    int i = basis_find(c, b->scope);
    if (i < 0) {
        for (size_t k = 0; k < CL_BASES && i < 0; k++)
            if (!c->cl->basis[k].used) i = (int)k;
        if (i < 0) {
            /* full: the oldest that no record of the journal names, or whose close has ended, gives way. The rule
             * reads only what the journal holds (pinned, ended), so a load makes the same choices as the run
             * that wrote it (H1). The one it names, if a close of it is in progress in memory (no record yet),
             * is kept and the new basis refused: no record is written for it, so the load never meets it and
             * chooses as the run did (revcl2b L2) */
            uint32_t from = c->cl->basis_next;
            for (uint32_t n = 0; n < CL_BASES && i < 0; n++) {
                int k = (int)(c->cl->basis_next++ % CL_BASES);
                int e = entry_find(c, c->cl->basis[k].scope);
                int ended = e >= 0 && c->cl->e[e].cm.ended;
                int busy = e >= 0 && !ended && (c->cl->e[e].hstate == CLH_CHECKING || c->cl->e[e].hstate == CLH_SIGNING ||
                                                c->cl->e[e].cm.paused || c->cl->e[e].cm.n);
                if (c->cl->basis[k].pinned && !ended) continue;                        /* RULE-NODE:CLOSE_BASIS_PINNED */
                if (busy) {                                                           /* RULE-NODE:CLOSE_BASIS_BUSY_REFUSES */
                    c->cl->basis_next = from;
                    return -1;
                }
                if (e >= 0) c->cl->e[e].used = 0;
                i = k;
            }
            if (i < 0) return -1;
        }
    }
    int kept = c->cl->basis[i].used && same(c->cl->basis[i].scope, b->scope, 32);
    uint8_t ap = kept ? c->cl->basis[i].approval : 0, pin = kept ? c->cl->basis[i].pinned : 0;
    uint64_t apm = ap ? c->cl->basis[i].approval_ms : 0;
    c->cl->basis[i] = *b;
    c->cl->basis[i].used = 1;
    c->cl->basis[i].approval = ap;
    c->cl->basis[i].approval_ms = apm;
    c->cl->basis[i].pinned = pin;
    return i;
}

gz_status_t gz_cl_basis_save(gz_node_t *c, const cl_basis_t *b, gz_action_list_t *out)
{
    if (!c->cl) return GZ_OK;
    if (basis_put(c, b) < 0) return cl_line(c, out, "close-basis-full", b->scope, NULL, 0);
    return basis_save(c, b, out);                                                     /* RULE-NODE:CLOSE_BASIS_SAVED */
}

/* ---- records -------------------------------------------------------------------- */

int gz_cl_owns(uint32_t type)
{
    return type == GZ_CL_REC_BASIS || type == GZ_CLOSE_REC_PLAN || type == GZ_CLOSE_REC_STATUS ||
           type == GZ_CLOSE_REC_APPROVAL;
}

/* close_plan (journal.md 9.1): 2 scope, 4 check_id, 6 the amounts (u64 each, the members in order), 8 the
 * destination's index (u32), 10 its script, 12 the rate (u64, sat/kvB), 14 the tip it was made at. */
static gz_status_t plan_save(gz_node_t *c, cl_t *e, uint32_t dest, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    uint8_t v[8];
    size_t at = 0, n = b->n_parts - 1;
    uint8_t *o = c->cl->rec;
    size_t cap = sizeof c->cl->rec;
    for (size_t j = 0; j < n; j++) gz_put_u64(c->cl->amounts_be + 8 * j, e->plan[j + 1]);
    gz_status_t st = gz_rec_put(o, cap, &at, 2, b->scope, 32);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 4, e->check_id, 32);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 6, c->cl->amounts_be, 8 * n);
    gz_put_u32(v, dest);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 8, v, 4);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 10, e->host_script, 34);
    gz_put_u64(v, e->feerate);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 12, v, 8);
    gz_put_u32(v, c->tip);
    if (st == GZ_OK) st = gz_rec_put(o, cap, &at, 14, v, 4);
    if (st != GZ_OK) return gz_c_bug(c, ENG_EXIT);
    b->pinned = 1;                                                                    /* its record saved: as at load */
    return save1(c, out, GZ_CLOSE_REC_PLAN, at);
}

gz_status_t gz_cl_load(gz_node_t *c, const gz_record_t *rec)
{
    gz_bytes_t v;
    int bi, i;
    if (!c->cl) return GZ_OK;   /* a node without close memory: nothing to close with */
    if (rec->type == GZ_CL_REC_BASIS) {
        cl_basis_t b;
        if (!basis_dec(rec->bytes, &b) || b.host != (c->cfg.host != 0)) return GZ_ERR_CORRUPT;
        return basis_put(c, &b) < 0 ? GZ_ERR_CORRUPT : GZ_OK;
    }
    if (!gz_rec_valid(rec->bytes)) return GZ_ERR_CORRUPT;
    if (gz_rec_find(rec->bytes, 2, &v) != 1 || v.len != 32) return GZ_ERR_CORRUPT;
    if ((bi = basis_find(c, v.data)) < 0) {
        /* its basis is not held: never the case for a journal this code wrote (the basis is pinned by the
         * factory's first close record); counted and told at the start, never a reason not to start (H1) */
        c->cl->load_skipped++;                                                        /* RULE-NODE:CLOSE_LOAD_SKIPS */
        return GZ_OK;
    }
    c->cl->basis[bi].pinned = 1;
    if (rec->type == GZ_CLOSE_REC_APPROVAL) {
        if (c->cl->basis[bi].host || gz_rec_find(rec->bytes, GZ_CA_F_VALUE, &v) != 1 || v.len != 1 || v.data[0] > GZ_CA_DECLINED)
            return GZ_ERR_CORRUPT;
        c->cl->basis[bi].approval = v.data[0];
        if (gz_rec_find(rec->bytes, GZ_CA_F_TIME, &v) == 1 && v.len == 8) c->cl->basis[bi].approval_ms = gz_get_u64(v.data);
        if ((i = entry_find(c, c->cl->basis[bi].scope)) >= 0) {
            c->cl->e[i].cm.approval = c->cl->basis[bi].approval;
            c->cl->e[i].cm.approval_ms = c->cl->basis[bi].approval_ms;
        }
        return GZ_OK;
    }
    if ((i = entry_take(c, bi)) < 0) {
        /* no entry free (more closes in progress than GZ_NODE_CLOSES): counted and told, never a reason not to
         * start; the factory's own exit is untouched */
        c->cl->load_skipped++;
        return GZ_OK;
    }
    if (rec->type == GZ_CLOSE_REC_PLAN) {
        /* the host's plan: a restart abandons the round in flight (the signing engine fails it, H13); the plan is
         * what was proposed under its check, kept whole so that the check can be sent again and the next attempt
         * proposed with the same member amounts (7.3). A later plan of the factory is a later check's. */
        cl_t *e = &c->cl->e[i];
        cl_basis_t *b = &c->cl->basis[bi];
        size_t n = b->n_parts - 1;
        if (!b->host) return GZ_ERR_CORRUPT;
        if (!fld(rec->bytes, 4, 32, &v)) return GZ_ERR_CORRUPT;
        memcpy(e->check_id, v.data, 32);
        if (!fld(rec->bytes, 6, 8 * n, &v)) return GZ_ERR_CORRUPT;
        memset(e->plan, 0, sizeof e->plan);
        for (size_t j = 0; j < n; j++) e->plan[j + 1] = gz_get_u64(v.data + 8 * j);
        if (!fld(rec->bytes, 10, 34, &v)) return GZ_ERR_CORRUPT;
        memcpy(e->host_script, v.data, 34);
        if (!fld(rec->bytes, 12, 8, &v)) return GZ_ERR_CORRUPT;
        e->feerate = gz_get_u64(v.data);
        e->planned = 1;
        e->attempt = 0;
        e->resume = 0;
        e->hstate = CLH_NONE;
        return GZ_OK;
    }
    return gz_cm_load(&c->cl->e[i].cm, rec) == GZ_OK ? GZ_OK : GZ_ERR_CORRUPT;
}

/* ---- the member's view (gz_close_member_t) ------------------------------------------ */

static int cl_verify(void *ctx, const uint8_t pub[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_xonly_pubkey pk;
    const secp256k1_context *secp = ctx;
    return (pub[0] == 2 || pub[0] == 3) && secp256k1_xonly_pubkey_parse(secp, &pk, pub + 1) &&
           secp256k1_schnorrsig_verify(secp, sig, msg, 32, &pk);
}

/* A partial signature of this party is out in an unresolved close round of the scope (6.5). */
static int partials_out(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        if (r->state == GZ_SIGN_ROUND_FREE || r->def.purpose != GZ_SIGN_PURPOSE_CLOSE) continue;
        if (!same(r->def.outer_digest, scope, 32) || !r->ever_partial) continue;
        if (r->state == GZ_SIGN_ROUND_ACTIVE || r->state == GZ_SIGN_ROUND_UNFINISHED || r->state == GZ_SIGN_ROUND_COMPLETE ||
            r->state == GZ_SIGN_ROUND_DONE)
            return 1;
    }
    /* an attempt whose round left the slots (its exposure kept, its state as it left): still out (revcl2b L3) */
    for (size_t k = 0; k < c->sign->n_exposures && k < GZ_SIGN_MAX_EXPOSURES; k++) {
        const gz_sign_exposed_t *x = &c->sign->exposed[k];
        if (x->purpose != GZ_SIGN_PURPOSE_CLOSE || !x->has_scope || !same(x->scope, scope, 32)) continue;
        if (x->state == GZ_SIGN_ROUND_ACTIVE || x->state == GZ_SIGN_ROUND_UNFINISHED || x->state == GZ_SIGN_ROUND_COMPLETE)
            return 1;                                                                 /* RULE-NODE:CLOSE_OUT_EXPOSED */
    }
    return 0;
}

/* Another round touching the funding output in progress (C10): a creation round of the scope. */
static int other_round(const gz_node_t *c, const uint8_t scope[32])
{
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        if (r->def.purpose == GZ_SIGN_PURPOSE_CLOSE || !same(r->def.outer_digest, scope, 32)) continue;
        if (r->state == GZ_SIGN_ROUND_ACTIVE) return 1;
    }
    return 0;
}

static uint32_t node_epoch(const gz_node_t *c) { return c->np.have_epoch ? c->np.epoch : 0; }

/* The balance this node records for itself in the factory of `scope`: the channel part's (every member channel
 * of the scope in whatever state it is saved in, its balance and the payments in flight on it either way; a
 * channel whose record cannot be read counts as held: gz_chp_close_held) and the channel state the leave gate
 * reads (gz_c_channel_state: the same channels, the most either side's commitment pays); the larger of the two,
 * so that either source alone refuses. The member's checks read it
 * (gz_close_ready, gz_close_member_check); the host's own check (gz_close_host_check) does not: its record of
 * each member is host_record's. The fail-closed gate before balances (second-opinion audit of #382,
 * M-3; of the exit engine, F-cl-1): view_of fills b and channel_quiet with constants, so any balance here, any
 * payment in flight or any unreadable channel stops the close before a signature.
 * [MILESTONE-ONLY] MT-26: replaced when the close reads b and the quiet
 * state from the channel and is signed inside the signer (docs/MILESTONE-PLAN.md 9, M5's close gate). */
static uint64_t recorded_balance(gz_node_t *c, const cl_basis_t *b)
{
    int has = 0;
    uint64_t state = 0, held = 0;
    int why = gz_chp_close_held(c, b->scope, &held);
    gz_c_channel_state(c, b->scope, &has, &state);
    c->cl->view_why = why;               /* which line says it (close_check's answer) */
    return held > state ? held : state;                                               /* RULE-NODE:CLOSE_BALANCE_HELD */
}

static void view_of(gz_node_t *c, cl_t *e, gz_close_member_t *m)
{
    cl_basis_t *b = basis_of(c, e);
    const gz_xe_t *x = gz_xs_find(c, b->scope);
    memset(m, 0, sizeof *m);
    m->live = 1;
    m->epoch_current = b->host || b->key_epoch == node_epoch(c);                      /* RULE-NODE:CLOSE_EPOCH */
    m->profile_ok = 1;
    m->interim = 1;                                                                   /* INTERIM (MT-26): design 2 derives it */
    m->scope = b->scope;
    memcpy(m->funding_txid, b->funding.txid, 32);
    m->funding_vout = b->funding.vout;
    m->funding_amount = b->amount;
    memcpy(m->funding_script, b->script, 34);
    m->terms_version = b->terms_version;
    memcpy(m->terms_digest, b->terms_digest, 32);
    m->participants = b->parts;
    m->n_participants = b->n_parts;
    m->me = b->me;
    m->b = 0;                                                                         /* INTERIM (MT-26): no balance */
    m->recorded_balance = recorded_balance(c, b);   /* a constant b never meets a real balance: C40 refuses first */
    m->exit_feerate = b->rate_floor;
    m->min_tree_feerate = b->rate_floor;
    m->max_feerate = b->rate_ceiling;
    m->have_tip = c->tip != 0;
    m->tip = c->tip;
    m->end_height = b->end_height;
    m->e_life = UINT32_MAX;               /* Slice 1.5: the person's approval always (close.md 5, CCL-3) */
    m->funding_buried_unspent = !e->spend_seen;
    m->foreign_spend_seen = e->spend_seen;
    m->tree_tx_seen = x && (x->started || x->ended);                                  /* RULE-NODE:CLOSE_NOT_AFTER_EXIT */
    m->approved = e->cm.approval == GZ_CA_APPROVED;
    m->declined = e->cm.approval == GZ_CA_DECLINED;
    m->answered_check = gz_cm_answered(&e->cm);
    /* CH-21, CCL-4 (docs/SLICE-3-PLAN.md 7.2): a member's channel with a saved close request is not quiet */
    m->channel_quiet = b->host || !gz_chp_closing(c, b->scope);                      /* RULE-NODE:CLOSE_NOT_ON_CLOSING */
    /* CCL-7 (B-L1; channel.md CN-18): a member's channel frozen because the factory failed the gate with a balance
     * held: no close is signed, the member leaves alone */
    m->gate_failed_with_balance = !b->host && gz_chp_gate_failed(c, b->scope);       /* RULE-NODE:CN18_CLOSE */
    /* a factory locked down to its exit, with a channel or without one: a close would be a new signature (verstart.c) */
    if (!b->host && gz_vs_locked(c, b->scope, &b->funding)) m->gate_failed_with_balance = 1;   /* RULE-NODE:VS_NO_CLOSE */
    m->other_round = other_round(c, b->scope);
    /* the close's gate: AUTO, or WHEN_UNLOCKED while unlocked; AT_JOIN has no close gate yet (locked) */
    m->gate_open = c->cfg.member_signing == GZ_MEMBER_SIGNING_AUTO ||
                   (c->cfg.member_signing == GZ_MEMBER_SIGNING_WHEN_UNLOCKED && c->unlocked);   /* RULE-NODE:CLOSE_GATE */
    m->verify = cl_verify;
    m->verify_ctx = (void *)(uintptr_t)c->cfg.secp;
}

/* ---- messages --------------------------------------------------------------------- */

/* Sign records[0..n) for (kind, scope) with this party's contribution key and send them on `link`. */
static gz_status_t timer_arm(gz_node_t *c, gz_action_list_t *out);

static gz_status_t cl_send(gz_node_t *c, cl_t *e, const gz_link_t *link, uint16_t kind, size_t n, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    uint8_t *recs = c->cl->msg + GZ_RMSG_HEADER, h[32], sig[64];
    gz_rmsg_wr_t w;
    int ok;
    /* by the crypto port, as the lobby's messages: no secret in the node (signer.md 7.1) */
    gz_rmsg_hash(kind, b->scope, recs, n, h);
    if (b->host) ok = gz_ls_key_sign(c, 1, 0, 0, h, sig) == 1;
    else ok = b->key_epoch == node_epoch(c) && gz_ls_key_sign(c, 0, b->key_epoch, b->key_index, h, sig) == 1;
    if (!ok) return cl_line(c, out, "close-no-key", b->scope, NULL, 0);
    gz_rmsg_wr_init(&w, recs + n, sizeof c->cl->msg - GZ_RMSG_HEADER - n);
    gz_rmsg_put(&w, 240, sig, 64);
    if (!gz_rmsg_wr_ok(&w)) return gz_c_bug(c, ENG_EXIT);
    gz_action_t a = {.kind = GZ_ACTION_SEND};
    a.u.send.link = *link;
    a.u.send.kind = kind;
    memcpy(a.u.send.scope, b->scope, 32);
    a.u.send.records.data = recs;
    a.u.send.records.len = n + w.n;
    return gz_action_list_add(out, &a);
}

/* A message's signature by `key` over its signed records. */
static int cl_signed_by(const gz_node_t *c, const gz_event_t *ev, const uint8_t key[33], const uint8_t *sig,
                        size_t signed_len)
{
    uint8_t h[32];
    if (!sig) return 0;
    gz_rmsg_hash(ev->u.message.kind, ev->u.message.scope, ev->u.message.records.data, signed_len, h);
    return cl_verify((void *)(uintptr_t)c->cfg.secp, key, h, sig);
}

static int member_link(gz_node_t *c, const cl_basis_t *b, gz_link_t *l)
{
    memset(l, 0, sizeof *l);
    if (!c->cfg.keys.pub || !c->cfg.keys.pub(c->cfg.keys.ctx, b->key_epoch, b->key_index, l->local.key)) return 0;
    l->remote = b->host_key;
    return 1;
}

static void host_link(gz_node_t *c, const cl_basis_t *b, uint32_t j, gz_link_t *l)
{
    memset(l, 0, sizeof *l);
    memcpy(l->local.key, b->parts[0].contribution_key, 33);
    memcpy(l->remote.key, b->parts[j].contribution_key, 33);
    (void)c;
}

/* ---- the member ------------------------------------------------------------------ */

/* The member's link to its host while the person's word stands (approve or decline). */
static gz_status_t member_connect(gz_node_t *c, cl_t *e, int want, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    gz_action_t a;
    memset(&a, 0, sizeof a);
    if (want) {
        a.kind = GZ_ACTION_CONNECT;
        a.u.connect.host = b->host_key;
        a.u.connect.address.data = b->addr;
        a.u.connect.address.len = b->addr_len;
        a.u.connect.key_epoch = b->key_epoch;
        a.u.connect.key_index = b->key_index;
        if (!gz_connect_address_ok(a.u.connect.address)) return cl_line(c, out, "close-no-host-address", b->scope, NULL, 0);
        e->linked = 1;
        return gz_action_list_add(out, &a);
    }
    if (!e->linked) return GZ_OK;
    e->linked = 0;
    a.kind = GZ_ACTION_DISCONNECT;
    if (!member_link(c, b, &a.u.disconnect.link)) return GZ_OK;
    /* the lobby's link, if its slot is still open, is the lobby's to keep */
    if (gz_route_member_slot_of_link(c, &a.u.disconnect.link) >= 0) return GZ_OK;
    a.u.disconnect.why = GZ_DISCONNECT_DONE;
    return gz_action_list_add(out, &a);
}

static gz_status_t member_check(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_close_check_t chk;
    gz_close_answer_t ans;
    const uint8_t *sig = NULL;
    size_t sl = 0, n;
    int bi = basis_find(c, ev->u.message.scope), i;
    cl_basis_t *b;
    gz_link_t l;
    if (bi < 0 || c->cl->basis[bi].host) return cl_line(c, out, "close-drop no-factory", ev->u.message.scope, NULL, 0);
    b = &c->cl->basis[bi];
    if (!member_link(c, b, &l) || !np_same_link(&l, &ev->u.message.link)) return cl_line(c, out, "close-drop link", b->scope, NULL, 0);
    if (!gz_close_check_decode(ev->u.message.records.data, ev->u.message.records.len, &chk, &sig, &sl) ||
        !cl_signed_by(c, ev, b->parts[0].contribution_key, sig, sl))                  /* RULE-NODE:CLOSE_CHECK_SIGNED */
        return cl_line(c, out, "close-drop bad-check", b->scope, NULL, 0);
    /* close.md 6.1: answer_due_ms at most the step timeout, pause_ms at most 10 times it (revcl2b L4); the
     * close's step timeout is CL_STEP_MS, the host's and the member's alike */
    if (chk.answer_due_ms > CL_STEP_MS || chk.pause_ms > 10u * CL_STEP_MS)          /* RULE-NODE:CLOSE_CHECK_BOUNDS */
        return cl_line(c, out, "close-drop check-bounds", b->scope, NULL, 0);
    if ((i = entry_take(c, bi)) < 0) return cl_line(c, out, "close-drop full", b->scope, NULL, 0);
    cl_t *e = &c->cl->e[i];
    view_of(c, e, &c->cl->view);
    gz_cm_answer(&e->cm, &c->cl->view, &chk, mono(c), partials_out(c, b->scope), &ans);
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_close_answer_balance && ans.ready) ans.balance_sat = c->cfg.test_close_answer_balance;   /* S14e(2) */
#endif
    if ((n = gz_close_answer_encode(&ans, c->cl->msg + GZ_RMSG_HEADER, sizeof c->cl->msg - GZ_RMSG_HEADER - 66)) == 0)
        return gz_c_bug(c, ENG_EXIT);
    gz_status_t st = GZ_OK;
    /* the gate before balances, in words: why this member will sign no close of this factory */
    if (!ans.ready && ans.reason == GZ_CLOSE_A_BALANCE_HELD)
        st = c->cl->view_why == GZ_CHP_CLOSE_UNREADABLE
                 ? cl_line(c, out, "close-refused-channel-unreadable", b->scope, NULL, 0)
                 : cl_line(c, out, c->cl->view_why == GZ_CHP_CLOSE_IN_FLIGHT ? "close-refused-payment-in-flight"
                                                                             : "close-refused-balance-held",
                           b->scope, " recorded_sat=", c->cl->view.recorded_balance);
    if (st == GZ_OK)
        st = cl_line(c, out, ans.ready ? "close-answer ready" : "close-answer not-ready", b->scope, " reason=", ans.reason);
    if (st != GZ_OK) return st;
    /* a ready answer pauses: the close's tick ends the pause at its time if no proposal comes (record 8) */
    if (ans.ready && (st = timer_arm(c, out)) != GZ_OK) return st;                     /* RULE-NODE:CLOSE_PAUSE_ENDS */
    return cl_send(c, e, &ev->u.message.link, GZ_KIND_CLOSE_ANSWER, n, out);
}

static gz_status_t member_cancel(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_close_cancel_t m;
    const uint8_t *sig = NULL;
    size_t sl = 0;
    int bi = basis_find(c, ev->u.message.scope), i;
    gz_link_t l;
    if (bi < 0 || c->cl->basis[bi].host || (i = entry_find(c, ev->u.message.scope)) < 0) return GZ_OK;
    cl_basis_t *b = &c->cl->basis[bi];
    if (!member_link(c, b, &l) || !np_same_link(&l, &ev->u.message.link)) return GZ_OK;
    if (!gz_close_cancel_decode(ev->u.message.records.data, ev->u.message.records.len, &m, &sig, &sl) ||
        !cl_signed_by(c, ev, b->parts[0].contribution_key, sig, sl))
        return cl_line(c, out, "close-drop bad-cancel", b->scope, NULL, 0);
    gz_cm_cancel(&c->cl->e[i].cm, m.check_id, partials_out(c, b->scope));
    return cl_line(c, out, "close-cancelled", b->scope, " reason=", m.reason);
}

/* ---- the host --------------------------------------------------------------------- */

/* H40 item 8: the close can be buried before the tree's first timeout: tip + B + 2 < E - 5 - A. */
static int too_late(const gz_node_t *c, const cl_basis_t *b)
{
    gz_exit_consts_t k = gz_exit_signet();
    return (uint64_t)c->tip + k.B + 2u + 5u + k.A >= b->end_height;                  /* RULE-NODE:CLOSE_H40_TIME */
}

static gz_status_t host_send_check(gz_node_t *c, cl_t *e, uint32_t j, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    gz_close_check_t m;
    gz_link_t l;
    size_t n;
    memset(&m, 0, sizeof m);
    gz_close_outpoint(b->funding.txid, b->funding.vout, m.funding);
    memcpy(m.check_id, e->check_id, 32);
    m.answer_due_ms = CL_ANSWER_DUE_MS;
    m.pause_ms = CL_PAUSE_MS;
    if ((n = gz_close_check_encode(&m, c->cl->msg + GZ_RMSG_HEADER, sizeof c->cl->msg - GZ_RMSG_HEADER - 66)) == 0)
        return gz_c_bug(c, ENG_EXIT);
    host_link(c, b, j, &l);
    return cl_send(c, e, &l, GZ_KIND_CLOSE_CHECK, n, out);
}

static gz_status_t host_cancel(gz_node_t *c, cl_t *e, uint16_t reason, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    gz_close_cancel_t m;
    gz_status_t st;
    size_t n;
    gz_link_t l;
    e->hstate = CLH_CANCELLED;
    memset(&m, 0, sizeof m);
    memcpy(m.check_id, e->check_id, 32);
    m.reason = reason;
    if ((st = cl_line(c, out, "close-cancel", b->scope, " reason=", reason)) != GZ_OK) return st;
    for (uint32_t j = 1; j < b->n_parts; j++) {
        if ((n = gz_close_cancel_encode(&m, c->cl->msg + GZ_RMSG_HEADER, sizeof c->cl->msg - GZ_RMSG_HEADER - 66)) == 0)
            return gz_c_bug(c, ENG_EXIT);
        host_link(c, b, j, &l);
        if ((st = cl_send(c, e, &l, GZ_KIND_CLOSE_CANCEL, n, out)) != GZ_OK) return st;
    }
    return GZ_OK;
}

static gz_status_t timer_arm(gz_node_t *c, gz_action_list_t *out)
{
    gz_action_t a = {.kind = GZ_ACTION_SET_TIMER};
    if (c->cl->timer_set) return GZ_OK;
    c->cl->timer_set = 1;
    a.u.set_timer.timer_id = CL_TIMER_ID;
    a.u.set_timer.delay_ms = CL_TICK_MS;
    return gz_action_list_add(out, &a);
}

/* Propose the close of e's plan: attempt e->attempt (gz_sign_begin, purpose 4). */
static gz_status_t host_propose(gz_node_t *c, cl_t *e, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    gz_tree_proposal_t *p = &c->cl->p;
    gz_sign_begin_t sb;
    const uint8_t *recs[GZ_SIGN_MAX_PARTICIPANTS];
    size_t lens[GZ_SIGN_MAX_PARTICIPANTS], n = b->n_parts - 1, n_ans = n, alen;
    for (size_t j = 0; j < n; j++) {
        gz_put_u64(c->cl->amounts_be + 8 * j, e->plan[j + 1]);
        recs[j] = e->answers[j + 1];
        lens[j] = e->alen[j + 1];
    }
#ifdef GZ_TEST_KINDS
    /* S14's underpay switch: a host fault between its plan and its proposal: the proposal states
     * test_close_amount for that member (its plan, its record and the member's answer say 0) */
    if (c->cfg.test_close_member && (c->cfg.test_close_member & 0x7fffffffu) - 1u < n)
        gz_put_u64(c->cl->amounts_be + 8 * ((c->cfg.test_close_member & 0x7fffffffu) - 1u), c->cfg.test_close_amount);
    /* S14e(2): member M's answer left out of the proposal (1), or with its signature spoiled (2), in the host's
     * unused slot 0 */
    if ((c->cfg.test_close_answers == 1 || c->cfg.test_close_answers == 2) && c->cfg.test_close_answer_member - 1u < n) {
        size_t k = c->cfg.test_close_answer_member - 1u;
        if (c->cfg.test_close_answers == 1) {
            for (size_t j = k; j + 1 < n; j++) { recs[j] = recs[j + 1]; lens[j] = lens[j + 1]; }
            n_ans--;
        } else if (lens[k]) {
            memcpy(e->answers[0], recs[k], lens[k]);
            e->answers[0][lens[k] - 1] ^= 1u;
            recs[k] = e->answers[0];
        }
    }
#endif
    if ((alen = gz_close_answers_put(recs, lens, n_ans, c->cl->answers_buf, sizeof c->cl->answers_buf)) == 0)
        return gz_c_bug(c, ENG_EXIT);
    memset(p, 0, sizeof *p);
    p->purpose = GZ_SIGN_PURPOSE_CLOSE;
    p->terms_version = b->terms_version;
    memcpy(p->terms_digest, b->terms_digest, 32);
    memcpy(p->funding_txid, b->funding.txid, 32);
    p->funding_vout = b->funding.vout;
    p->funding_amount = b->amount;
    memcpy(p->funding_script, b->script, 34);
    p->funding_script_len = 34;
    p->participants = b->parts;
    p->n_participants = b->n_parts;
    p->n_tiers = 1;
    p->tier_sizes[0] = 1;
    p->end_height = b->end_height;
    p->nonces_due_ms = CL_STEP_MS;
    p->sigs_due_ms = CL_STEP_MS;
    memset(&sb, 0, sizeof sb);
    sb.p = p;
    sb.scope = b->scope;
    sb.check_id = e->check_id;
    sb.has_attempt = 1;
    sb.attempt = e->attempt;
    sb.close_amounts = c->cl->amounts_be;
    sb.n_close_amounts = n;
    sb.close_host_script = e->host_script;
    sb.close_feerate = e->feerate;
    sb.close_answers = c->cl->answers_buf;
    sb.close_answers_len = alen;
    e->hstate = CLH_SIGNING;
    /* close_plan's batch goes on with the engine's round_started: the line after it */
    gz_status_t st = gz_sg_close_enter(c, 0, &sb, b->scope, NULL, 0, out);
    if (st != GZ_OK) return st;
    return cl_line(c, out, "close-propose", b->scope, " attempt=", e->attempt);
}

/* The host's own record of member j's balance (channel.md 4.5's commitment pair). Slice 1.5 has no channels:
 * nothing is owed to any member (INTERIM, MT-26: design 2 reads the commitment pair), so 0. */
static uint64_t host_record(const gz_node_t *c, const cl_basis_t *b, uint32_t j)
{
    (void)c; (void)b; (void)j;
    return 0;
}

/* Every member answered the check sent again ready, with the plan's amounts: the next attempt, if the
 * close may still be proposed (H40 item 8, no recovery begun, the funding unspent). */
static gz_status_t host_next(gz_node_t *c, cl_t *e, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    if (gz_vs_locked(c, b->scope, &b->funding)) return host_cancel(c, e, GZ_CLOSE_C_NOT_READY, out);   /* RULE-NODE:VS_NO_NEXT_CLOSE */
    if (too_late(c, b) || gz_xs_recovering(c, b->scope) || e->spend_seen)             /* RULE-NODE:CLOSE_NEXT_GUARDS */
        return host_cancel(c, e, GZ_CLOSE_C_DEADLINE, out);
    e->attempt++;
    return host_propose(c, e, out);
}

/* After an attempt failed on a silence: the same close_check to every member again (H40 item 9; 6.5),
 * their answers awaited as the first time. The checks leave at the close's next tick, so after the
 * failed attempt's round_abort (which the engine sends after this outcome): a member that answered
 * before its abort would be unpaused by it. The proposal follows from host_answer, outside the engine. */
static gz_status_t host_recheck(gz_node_t *c, cl_t *e, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    gz_status_t st;
    e->hstate = CLH_CHECKING;
    gz_pset_clear(&e->ready); gz_pset_clear(&e->answered);
    e->due_ms = mono(c) + CL_ANSWER_DUE_MS;
    e->resend_ms = mono(c);                                                           /* RULE-NODE:CLOSE_RECHECK_AFTER_ABORT */
    if ((st = cl_line(c, out, "close-recheck", b->scope, " attempt=", (uint64_t)e->attempt + 1u)) != GZ_OK) return st;
    return timer_arm(c, out);
}

static gz_status_t host_answer(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_close_answer_t a;
    const uint8_t *sig = NULL;
    size_t sl = 0;
    uint32_t j;
    int i = entry_find(c, ev->u.message.scope);
    uint8_t mine[36];
    gz_status_t st;
    if (i < 0 || c->cl->e[i].hstate != CLH_CHECKING) return cl_line(c, out, "close-drop answer", ev->u.message.scope, NULL, 0);
    cl_t *e = &c->cl->e[i];
    cl_basis_t *b = basis_of(c, e);
    for (j = 1; j < b->n_parts; j++)
        if (same(ev->u.message.link.remote.key, b->parts[j].contribution_key, 33)) break;
    if (j == b->n_parts || !same(ev->u.message.link.local.key, b->parts[0].contribution_key, 33))
        return cl_line(c, out, "close-drop answer-link", b->scope, NULL, 0);
    if (!gz_close_answer_decode(ev->u.message.records.data, ev->u.message.records.len, &a, &sig, &sl) ||
        !cl_signed_by(c, ev, b->parts[j].contribution_key, sig, sl) || !same(a.check_id, e->check_id, 32) ||
        ev->u.message.records.len > CL_ANSWER_MAX)                                     /* RULE-NODE:CLOSE_ANSWER_SIGNED */
        return cl_line(c, out, "close-drop bad-answer", b->scope, " member=", j);
    gz_close_outpoint(b->funding.txid, b->funding.vout, mine);
    gz_pset_add(&e->answered, j);
    if (!a.ready || !same(a.funding, mine, 36)) {                                     /* RULE-NODE:CLOSE_NOT_READY_CANCELS */
        if ((st = cl_line(c, out, "close-not-ready", b->scope, " member=", j)) != GZ_OK) return st;
        if ((st = cl_line(c, out, "close-not-ready-reason", b->scope, " reason=", a.reason)) != GZ_OK) return st;
        return host_cancel(c, e, GZ_CLOSE_C_NOT_READY, out);
    }
    /* H40 items 2, 9 and 10: each member's amount is the host's own record of its balance (INTERIM: nothing is
     * owed, 0), never the member's word; once planned, every attempt of the check pays the plan. A signed answer
     * stating another balance cancels (reason 2); it stays in memory as the evidence (qr214 M1) */
    uint64_t want = e->planned ? e->plan[j] : host_record(c, b, j);
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_close_answers == 3) a.balance_sat = want;   /* S14e(2): the answer's word not checked (kept as sent) */
#endif
    memcpy(e->answers[j], ev->u.message.records.data, ev->u.message.records.len);
    e->alen[j] = (uint16_t)ev->u.message.records.len;
    if (a.balance_sat != want) {                                                      /* RULE-NODE:CLOSE_ANSWER_IS_RECORD */
        if ((st = cl_line(c, out, "close-answer-differs", b->scope, " member=", j)) != GZ_OK) return st;
        return host_cancel(c, e, GZ_CLOSE_C_REFUSED, out);
    }
    gz_pset_add(&e->ready, j);
    e->plan[j] = want;
    if ((st = cl_line(c, out, "close-ready", b->scope, " member=", j)) != GZ_OK) return st;
    gz_pset_t all = gz_pset_first(b->n_parts), short_of;
    gz_pset_del(&all, 0);
    short_of = gz_pset_andnot(&all, &e->ready);
    if (!gz_pset_empty(&short_of)) return GZ_OK;
    if (e->planned) return host_next(c, e, out);
    /* every member ready: the plan saved, then the proposal */
    {
        uint32_t dest = 0;
        gz_status_t dst = GZ_OK;
        if (!gz_xs_host_dest(c, b->scope, out, &dest, &dst)) {
            if (dst != GZ_OK) return dst;
            return host_cancel(c, e, GZ_CLOSE_C_NOT_READY, out);
        }
        if ((st = plan_save(c, e, dest, out)) != GZ_OK) return st;                    /* RULE-NODE:CLOSE_PLAN_BEFORE_PROPOSAL */
        e->planned = 1;
    }
    e->attempt = 1;
    return host_propose(c, e, out);
}

static gz_status_t host_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t sc, rv;
    int fr, bi, i;
    uint64_t rate = CL_RATE_DEFAULT;
    const gz_node_exit_port_t *port = (const gz_node_exit_port_t *)c->cfg.exit_port;
    gz_status_t st;
    uint32_t dest = 0;
    if (!c->cfg.host) return np_command_result(out, cmd, 404, "no_such_factory");
    if (gz_rec_find(cmd, GZ_CMD_REC_ARGS + 2, &sc) != 1 || sc.len != 32) return np_command_result(out, cmd, 400, "bad_request");
    if ((fr = gz_rec_find(cmd, GZ_CMD_REC_ARGS + 4, &rv)) < 0 || (fr == 1 && rv.len != 4))
        return np_command_result(out, cmd, 400, "bad_request");
    if (fr == 1) rate = gz_get_u32(rv.data);
    if (rate < CL_RATE_DEFAULT) return np_command_result(out, cmd, 400, "bad_request");
    if ((bi = basis_find(c, sc.data)) < 0 || !c->cl->basis[bi].host) return np_command_result(out, cmd, 404, "no_such_factory");
    cl_basis_t *b = &c->cl->basis[bi];
    if (b->spent) return np_command_result(out, cmd, 409, "factory_ended");              /* RULE-NODE:CLOSE_SPENT_ENDS_HOST */
    if ((i = entry_find(c, b->scope)) >= 0) {
        cl_t *e = &c->cl->e[i];
        if (e->cm.ended) return np_command_result(out, cmd, 409, "factory_ended");
        if (e->hstate == CLH_CHECKING || e->hstate == CLH_SIGNING || e->cm.n)
            return np_command_result(out, cmd, 409, "close_in_progress");
    }
    if (gz_vs_locked(c, b->scope, &b->funding)) return np_command_result(out, cmd, 503, "close_unavailable");   /* RULE-NODE:VS_NO_HOST_CLOSE */
    if (!c->tip) return np_command_result(out, cmd, 503, "chain_in_doubt");
    int force = 0;
#ifdef GZ_TEST_KINDS
    force = c->cfg.test_close_force != 0;                                             /* S14f(1): past its own refusals */
#endif
    if (gz_xs_recovering(c, b->scope) && !force) return np_command_result(out, cmd, 409, "recovering");   /* RULE-NODE:CLOSE_NOT_IN_RECOVERY */
    if (too_late(c, b) && !force) return np_command_result(out, cmd, 409, "too_late");
    if (!port || !port->dest_script) return np_command_result(out, cmd, 503, "close_unavailable");
    if ((i = entry_take(c, bi)) < 0) return np_command_result(out, cmd, 503, "close_unavailable");
    cl_t *e = &c->cl->e[i];
    {
        gz_status_t dst = GZ_OK;
        if (!gz_xs_host_dest(c, b->scope, out, &dest, &dst)) {
            if (dst != GZ_OK) return dst;
            return np_command_result(out, cmd, 503, "close_unavailable");
        }
        if (!port->dest_script(port->ctx, dest, e->host_script)) return np_command_result(out, cmd, 503, "close_unavailable");
    }
    e->feerate = rate;
    gz_pset_clear(&e->ready); gz_pset_clear(&e->answered);
    /* a new check: its own plan (saved before its first proposal), its own attempts (revcl2b M2) */
    memset(e->plan, 0, sizeof e->plan);
    memset(e->alen, 0, sizeof e->alen);
    e->planned = 0;                                                                   /* RULE-NODE:CLOSE_NEW_CHECK_PLANS */
    e->attempt = 0;
    e->own_refused = 0;
    e->resume = 0;
    c->ports.random.fill(c->ports.random.ctx, GZ_RANDOM_ORDINARY, e->check_id, 32);
    e->hstate = CLH_CHECKING;
    e->due_ms = mono(c) + CL_ANSWER_DUE_MS;
    e->resend_ms = mono(c) + CL_RESEND_MS;
    if ((st = watch_funding(c, e, out)) != GZ_OK) return st;
    if ((st = cl_line(c, out, "close-check", b->scope, " members=", b->n_parts - 1)) != GZ_OK) return st;
    for (uint32_t j = 1; j < b->n_parts; j++)
        if ((st = host_send_check(c, e, j, out)) != GZ_OK) return st;
    if ((st = timer_arm(c, out)) != GZ_OK) return st;
    return np_command_result(out, cmd, 202, NULL);
}

/* ---- the person's word (member) ---------------------------------------------------- */

static gz_status_t member_command(gz_node_t *c, gz_bytes_t cmd, gz_action_list_t *out)
{
    gz_bytes_t sc, vv;
    int bi, i;
    gz_status_t st;
    if (c->cfg.host) return np_command_result(out, cmd, 404, "no_such_factory");
    if (gz_rec_find(cmd, GZ_CMD_REC_ARGS + 2, &sc) != 1 || sc.len != 32 || gz_rec_find(cmd, GZ_CMD_REC_ARGS + 4, &vv) != 1 ||
        vv.len != 1 || vv.data[0] > GZ_CA_DECLINED)
        return np_command_result(out, cmd, 400, "bad_request");
    if ((bi = basis_find(c, sc.data)) < 0 || c->cl->basis[bi].host) return np_command_result(out, cmd, 404, "no_such_factory");
    if (c->cl->basis[bi].spent) return np_command_result(out, cmd, 409, "factory_ended");   /* RULE-NODE:CLOSE_SPENT_ENDS_MEMBER */
    if ((i = entry_take(c, bi)) < 0) return np_command_result(out, cmd, 503, "close_unavailable");
    cl_t *e = &c->cl->e[i];
    if (e->cm.ended) return np_command_result(out, cmd, 409, "factory_ended");
    if ((st = gz_cm_approve(&e->cm, vv.data[0], now_ms(c), out)) != GZ_OK) return st;   /* RULE-NODE:CLOSE_APPROVAL_SAVED */
    c->cl->basis[bi].approval = vv.data[0];
    c->cl->basis[bi].approval_ms = e->cm.approval_ms;
    c->cl->basis[bi].pinned = 1;                                                      /* its record saved: as at load */
    if ((st = member_connect(c, e, vv.data[0] != GZ_CA_WITHDRAWN, out)) != GZ_OK) return st;
    if ((st = watch_funding(c, e, out)) != GZ_OK) return st;
    if ((st = cl_line(c, out, "close-approval", sc.data, " value=", vv.data[0])) != GZ_OK) return st;
    return np_command_result(out, cmd, 200, NULL);
}

gz_status_t gz_cl_command(gz_node_t *c, uint16_t code, gz_bytes_t cmd, gz_action_list_t *out)
{
    if (!c->cl) return np_command_result(out, cmd, 503, "close_unavailable");
    if (code == GZ_CMD_CLOSE_APPROVE) return member_command(c, cmd, out);
    return host_command(c, cmd, out);
}

/* ---- the signing engine's hooks ------------------------------------------------------- */

static void proposal_of(const gz_rmsg_propose_t *pr, gz_close_proposal_t *q)
{
    memset(q, 0, sizeof *q);
    q->p = &pr->p;
    q->check_id = pr->check_id;
    q->cp.amounts = pr->close_amounts;
    q->cp.n_amounts = pr->n_close_amounts;
    q->cp.host_script = pr->close_host_script;
    q->cp.feerate = pr->close_feerate;
    q->cp.answers = pr->close_answers;
    q->cp.answers_len = pr->close_answers_len;
}

static int close_in(const cl_basis_t *b, const gz_rmsg_propose_t *pr, gz_close_tx_t *t, int zero_amounts)
{
    uint64_t amounts[GZ_SIGN_MAX_PARTICIPANTS];
    gz_close_in_t in;
    gz_close_profile_t cp;
    if (pr->n_close_amounts != b->n_parts - 1 || !pr->close_host_script) return 0;
    memset(&cp, 0, sizeof cp);
    cp.amounts = pr->close_amounts;
    cp.n_amounts = pr->n_close_amounts;
    for (size_t j = 0; j < pr->n_close_amounts; j++) amounts[j] = zero_amounts ? 0 : gz_close_amount(&cp, j);
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, b->funding.txid, 32);
    in.funding_vout = b->funding.vout;
    in.funding_amount = b->amount;
    in.n_members = b->n_parts - 1;
    in.amounts = amounts;
    in.payout_scripts = NULL;                                                         /* INTERIM (MT-26) */
    memcpy(in.host_script, pr->close_host_script, 34);
    in.feerate = pr->close_feerate;
    return gz_close_build(&in, t) == GZ_CLOSE_OK;
}

static uint16_t close_def(const cl_basis_t *b, const gz_close_tx_t *t, gz_sign_def_t *out)
{
    if (t->len > GZ_SIGN_MAX_TX || b->n_parts > GZ_SIGN_MAX_SIGNERS) return 9;
    memcpy(out->chain, b->chain, 32);
    memcpy(out->outer_digest, b->scope, 32);
    memcpy(out->host_key, b->parts[0].contribution_key, 33);
    out->n_tiers = 1;
    out->n_items = 1;
    gz_sign_item_t *it = &out->items[0];
    memset(it, 0, sizeof *it);
    it->tier = 0;
    it->mode = GZ_SIGN_MODE_KEYPATH;
    it->n_signers = (uint8_t)b->n_parts;
    for (uint8_t s = 0; s < it->n_signers; s++) it->signers[s] = s;
    it->spent_amount = b->amount;
    memcpy(it->spent_script, b->script, 34);
    if (!gz_sign_item_set_tx(out, 0, t->tx, t->len)) return 9;
    return 0;
}

/* The member's CCL-12 input (6.5; revcl2b L1): every unresolved close attempt of the scope holding its partial
 * signature, other than `self`, with what it paid this member: the amount its proposal stated for it (record
 * 90; the member built and checked that close from it) and, INTERIM, no payout script. An attempt whose round
 * left the slots (its proposal no longer held) counts as paying what no close can, so the member refuses
 * (fail closed). */
static void priors(gz_node_t *c, const cl_basis_t *b, const gz_sign_round_t *self, gz_close_member_t *m)
{
    size_t n = 0;
    memset(c->cl->prior, 0, sizeof c->cl->prior);
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        gz_close_profile_t cp;
        if (r == self || r->def.purpose != GZ_SIGN_PURPOSE_CLOSE || !same(r->def.outer_digest, b->scope, 32) || !r->ever_partial)
            continue;
        if (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED && r->state != GZ_SIGN_ROUND_COMPLETE)
            continue;
        gz_close_prior_t *o = &c->cl->prior[n++];
        o->amount = UINT64_MAX;
        if (!gz_sign_decode(r->proposal, r->proposal_len, &c->cl->sm_prior) ||
            gz_rmsg_propose_decode(c->cl->sm_prior.records, c->cl->sm_prior.records_len, &c->cl->pr_prior) != GZ_RMSG_OK ||
            c->cl->pr_prior.n_close_amounts != b->n_parts - 1 || b->me < 1)
            continue;
        memset(&cp, 0, sizeof cp);
        cp.amounts = c->cl->pr_prior.close_amounts;
        cp.n_amounts = c->cl->pr_prior.n_close_amounts;
        o->amount = gz_close_amount(&cp, b->me - 1);                                  /* RULE-NODE:CLOSE_PRIORS */
    }
    for (size_t k = 0; k < c->sign->n_exposures && k < GZ_SIGN_MAX_EXPOSURES; k++) {
        const gz_sign_exposed_t *x = &c->sign->exposed[k];
        if (x->purpose != GZ_SIGN_PURPOSE_CLOSE || !x->has_scope || !same(x->scope, b->scope, 32)) continue;
        if (x->state == GZ_SIGN_ROUND_ACTIVE || x->state == GZ_SIGN_ROUND_UNFINISHED || x->state == GZ_SIGN_ROUND_COMPLETE) {
            c->cl->prior[n++].amount = UINT64_MAX;
            break;
        }
    }
    m->prior = c->cl->prior;
    m->n_prior = n;
}

uint16_t gz_cl_build(gz_node_t *c, const gz_sign_build_in_t *in, gz_sign_def_t *out)
{
    const gz_rmsg_propose_t *pr = in->msg;
    const uint8_t *scope = in->scope ? in->scope : c->sg_begin_scope;
    gz_close_proposal_t q;
    gz_cc_t cc;
    int bi, i;
    if (!c->cl || (bi = basis_find(c, scope)) < 0) return c->cfg.host || in->replay ? 9 : GZ_SIGN_BUILD_IGNORE;
    cl_basis_t *b = &c->cl->basis[bi];
    if (b->host != (c->cfg.host != 0)) return 9;
    if (b->host || in->replay) {
        int own_check = b->host && !in->replay, underpay = 0;
#ifdef GZ_TEST_KINDS
        /* S14's underpay: the proposal says test_close_amount for the member, the close pays it nothing (INTERIM
         * has no member output, so this close builds); only the members' checks stand, unless the high bit keeps
         * the host's own check (H40 item 10: the proposal against its plan) */
        if (b->host && c->cfg.test_close_member) {
            underpay = 1;
            if (!(c->cfg.test_close_member & 0x80000000u)) own_check = 0;
        }
        if (b->host && c->cfg.test_close_answers) own_check = 0;                       /* S14e(2) */
#endif
        if (!close_in(b, pr, &c->cl->tx, underpay)) return 9;
        if (own_check) {
            /* H40 item 10: the host's own proposal, against its plan and the members' answers */
            uint32_t who = 0;
            if ((i = entry_find(c, scope)) < 0) return 9;
            view_of(c, &c->cl->e[i], &c->cl->view);
            c->cl->view.me = 0;
            proposal_of(pr, &q);
            if (gz_close_host_check(&c->cl->view, &q, c->cl->e[i].plan + 1, &who) != GZ_CCL_NONE) {   /* RULE-NODE:CLOSE_HOST_H40_10 */
                /* the member named (told after the engine's refusal, which keeps nothing of the hand-off's
                 * list); its signed answer stays in the host's memory (the evidence) */
                c->cl->e[i].own_refused = who ? who : 1;
                return 141;
            }
        }
        return close_def(b, &c->cl->tx, out);
    }
    /* A member: the proposal on its host's link, under the check it answered ready to (CCL-14's pause) */
    if (!in->link || !same(in->link->remote.key, b->host_key.key, 33)) return GZ_SIGN_BUILD_IGNORE;   /* RULE-NODE:CLOSE_HOST_LINK */
    if ((i = entry_find(c, scope)) < 0) return GZ_SIGN_BUILD_IGNORE;
    cl_t *e = &c->cl->e[i];
#ifdef GZ_TEST_KINDS
    if (c->cfg.test_close_refuse) {                                                   /* S14b(2): round_abort 1 */
        c->sg_refused++;
        if (c->sg_out && c->sg_line_st == GZ_OK) c->sg_line_st = cl_line(c, c->sg_out, "test-close-refuse", scope, NULL, 0);
        return 1;
    }
#endif
    gz_cm_proposed(&e->cm, pr->check_id);
    view_of(c, e, &c->cl->view);
    priors(c, b, NULL, &c->cl->view);
    proposal_of(pr, &q);
    uint16_t why = gz_close_member_check(&c->cl->view, &q, &c->cl->tx, &cc);           /* RULE-NODE:CLOSE_MEMBER_C40 */
    if (why) {
        c->sg_refused++;
        if (c->sg_out && c->sg_line_st == GZ_OK) c->sg_line_st = cl_line(c, c->sg_out, "close-refused", scope, " rule=", (uint64_t)cc);
        return why;
    }
    return close_def(b, &c->cl->tx, out);
}

uint16_t gz_cl_may_sign(void *ctx, const gz_sign_round_t *r)
{
    gz_node_t *c = ctx;
    gz_close_proposal_t q;
    gz_cc_t cc;
    int bi, i;
    if (!c->cl || c->cfg.host || (bi = basis_find(c, r->def.outer_digest)) < 0 || (i = entry_find(c, r->def.outer_digest)) < 0)
        return 9;
    if (!gz_sign_decode(r->proposal, r->proposal_len, &c->cl->sm) ||
        gz_rmsg_propose_decode(c->cl->sm.records, c->cl->sm.records_len, &c->cl->pr) != GZ_RMSG_OK)
        return 9;
    view_of(c, &c->cl->e[i], &c->cl->view);
    priors(c, &c->cl->basis[bi], r, &c->cl->view);
    proposal_of(&c->cl->pr, &q);
    uint16_t why = gz_close_member_check(&c->cl->view, &q, &c->cl->tx, &cc);          /* RULE-NODE:CLOSE_AT_SIGNING */
    if (why) return why;
    if (c->cl->tx.len != r->def.items[0].tx_len || !same(c->cl->tx.tx, gz_sign_item_tx(&r->def, 0), c->cl->tx.len)) return 2;
    return 0;
}

/* The last SAVE of `out` since the call began: the engine's round_signed. */
static size_t last_save(const gz_node_t *c, const gz_action_list_t *out)
{
    for (size_t k = out->count; k > c->base; k--)
        if (out->slots[k - 1].kind == GZ_ACTION_SAVE) return k - 1;
    return SIZE_MAX;
}

static gz_status_t on_held(gz_node_t *c, cl_t *e, const gz_sign_round_t *r, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    uint8_t txid[32];
    size_t n, join = last_save(c, out);
    uint64_t amount = 0;
    if (!r->have_final[0]) return gz_c_bug(c, ENG_EXIT);
    n = gz_sign_tx_attach(gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, r->final_sig[0], c->cl->signed_tx, sizeof c->cl->signed_tx);
    if (!n) return gz_c_bug(c, ENG_EXIT);
    gz_tx_txid(gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, txid);
    if (b->host) {
        /* the host's own output: the close rebuilt from the round's proposal */
        if (gz_sign_decode(r->proposal, r->proposal_len, &c->cl->sm) &&
            gz_rmsg_propose_decode(c->cl->sm.records, c->cl->sm.records_len, &c->cl->pr) == GZ_RMSG_OK &&
            close_in(b, &c->cl->pr, &c->cl->tx, 0))
            amount = c->cl->tx.host_sat;
        e->hstate = CLH_HELD;
    }
    gz_status_t st = gz_cm_held(&e->cm, r->id, c->cl->signed_tx, n, txid, amount, out, join);   /* RULE-NODE:CLOSE_HELD_SAVED */
    if (st != GZ_OK) return st == GZ_ERR_NO_SPACE ? gz_c_bug(c, ENG_EXIT) : st;
    b->pinned = 1;                                                                    /* close_status saved: as at load */
    return cl_line(c, out, "close-held", b->scope, " amount=", amount);
}

/* An attempt that failed on a silence, never on what a member said of the close: a step's deadline, a
 * member gone, a member's abort for its restart (3) or its own deadline (4). A refusal (a C40 reason), a
 * bad partial signature or an equivocation is not tried again: the same close would meet the same. */
static int silence(const gz_sign_round_t *r)
{
    if (!r || r->state != GZ_SIGN_ROUND_FAILED) return 0;
    if (r->why == GZ_SIGN_WHY_DEADLINE || r->why == GZ_SIGN_WHY_MEMBER_LEFT) return 1;
    return r->why == GZ_SIGN_WHY_MEMBER_ABORT && (r->abort_reason == 3 || r->abort_reason == 4);
}

static gz_status_t on_failed(gz_node_t *c, cl_t *e, int kind, const gz_sign_round_t *r, gz_action_list_t *out)
{
    cl_basis_t *b = basis_of(c, e);
    if (!b->host) {
        gz_cm_round_ended(&e->cm, partials_out(c, b->scope));
        return cl_line(c, out, "close-round-ended", b->scope, NULL, 0);
    }
    if (e->hstate != CLH_SIGNING) {
        /* 7.3, HJ1 and "some partial signatures collected": at the start, the signing engine fails the plan's
         * attempt that was in flight (H13; its round_abort follows this outcome). The close sends the same check
         * again once it starts (gz_cl_start) and proposes the next attempt under it */
        if (r && r->why == GZ_SIGN_WHY_HOST_RESTART && !c->cl->started && e->planned && !e->cm.n &&
            same(r->check_id, e->check_id, 32)) {                                     /* RULE-NODE:CLOSE_RESUME_MARK */
            e->resume = 1;
            if (r->attempt > e->attempt) e->attempt = r->attempt;
            return cl_line(c, out, "close-resume", b->scope, " attempt=", r->attempt);
        }
        return GZ_OK;
    }
    if (e->own_refused) {
        gz_status_t st = cl_line(c, out, "close-own-refused", b->scope, " member=", e->own_refused);
        e->own_refused = 0;
        if (st != GZ_OK) return st;
        return host_cancel(c, e, GZ_CLOSE_C_REFUSED, out);
    }
    if (r) {
        gz_status_t st = cl_line(c, out, "close-attempt-failed", b->scope, " why=", r->why);
        if (st == GZ_OK && r->why == GZ_SIGN_WHY_MEMBER_ABORT)
            st = cl_line(c, out, "close-attempt-aborted", b->scope, " reason=", r->abort_reason);
        if (st != GZ_OK) return st;
    }
    if (kind == GZ_SIGN_OUTCOME_RETRY && e->cm.n == 0 && silence(r)) {                /* RULE-NODE:CLOSE_RETRY_ONLY_SILENCE */
        if (e->attempt < CL_MAX_ATTEMPTS)                                             /* RULE-NODE:CLOSE_RETRY_LIMIT */
            return host_recheck(c, e, out);                                           /* RULE-NODE:CLOSE_RECHECK_FIRST */
        return host_cancel(c, e, GZ_CLOSE_C_NOT_READY, out);                          /* still silent: reason 1 (6.6) */
    }
    return host_cancel(c, e, GZ_CLOSE_C_REFUSED, out);                                /* RULE-NODE:CLOSE_REFUSAL_CANCELS */
}

/* Is outcome o a close's? 1 with *r its round (or NULL for a begin refused before it had one). */
static int outcome_ours(gz_node_t *c, const gz_sign_outcome_t *o, const gz_sign_round_t **r)
{
    *r = NULL;
    if (!c->cl) return 0;
    if (o->round_id)
        for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
            if (c->sign->rounds[k].state != GZ_SIGN_ROUND_FREE && same(c->sign->rounds[k].id, o->round_id, 32)) {
                *r = &c->sign->rounds[k];
                return (*r)->def.purpose == GZ_SIGN_PURPOSE_CLOSE;
            }
    int i = entry_find(c, o->scope);
    return i >= 0 && c->cl->e[i].hstate == CLH_SIGNING && same(c->cl->e[i].check_id, o->check_id, 32);
}

static gz_status_t outcome_now(gz_node_t *c, int kind, const uint8_t *scope, const gz_sign_round_t *r, gz_action_list_t *out)
{
    int i = entry_find(c, scope);
    if (i < 0) return cl_line(c, out, "close-outcome-lost", scope, " kind=", (uint64_t)kind);
    if (kind == GZ_SIGN_OUTCOME_CLOSE_HELD) return r ? on_held(c, &c->cl->e[i], r, out) : gz_c_bug(c, ENG_EXIT);
    return on_failed(c, &c->cl->e[i], kind, r, out);
}

int gz_cl_outcome_ours(gz_node_t *c, const gz_sign_outcome_t *o)
{
    const gz_sign_round_t *r;
    return outcome_ours(c, o, &r);
}

gz_status_t gz_cl_outcome(gz_node_t *c, const gz_sign_outcome_t *o, const gz_sign_round_t *r0, gz_action_list_t *out)
{
    const gz_sign_round_t *r = r0;
    size_t from = out->count;
    gz_status_t st;
    (void)outcome_ours(c, o, &r);
    if (c->cl->in_call) {
        /* the close is calling the engine: after the call (U1) */
        cl_pending_t *p;
        if (c->cl->n_pend == sizeof c->cl->pend / sizeof c->cl->pend[0]) return gz_c_bug(c, ENG_EXIT);
        p = &c->cl->pend[c->cl->n_pend++];
        memset(p, 0, sizeof *p);
        p->kind = (int)o->kind;
        memcpy(p->scope, o->scope, 32);
        if (o->round_id) { memcpy(p->round_id, o->round_id, 32); p->has_round = 1; }
        return GZ_OK;
    }
    st = outcome_now(c, (int)o->kind, o->scope, r, out);
    if (st != GZ_OK) return st;
    for (size_t k = from; k < out->count; k++) {
        if (k - c->base >= GZ_NODE_LIST_ACTIONS) return gz_c_bug(c, ENG_EXIT);
        c->owner[k - c->base] = (int8_t)ENG_EXIT;                                     /* the close's: broadcasts, watches */
    }
    return GZ_OK;
}

/* After a call of the close into the signing engine: the outcomes it reported meanwhile. */
gz_status_t gz_cl_drain(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st = GZ_OK;
    for (size_t k = 0; k < c->cl->n_pend && st == GZ_OK; k++) {
        cl_pending_t p = c->cl->pend[k];
        const gz_sign_round_t *r = NULL;
        if (p.has_round)
            for (size_t j = 0; j < GZ_SIGN_MAX_ROUNDS; j++)
                if (c->sign->rounds[j].state != GZ_SIGN_ROUND_FREE && same(c->sign->rounds[j].id, p.round_id, 32))
                    r = &c->sign->rounds[j];
        st = outcome_now(c, p.kind, p.scope, r, out);
    }
    c->cl->n_pend = 0;
    return st;
}

void gz_cl_in_call(gz_node_t *c, int on)
{
    if (c->cl) c->cl->in_call = on;
}

/* ---- the end: burial (both roles) ------------------------------------------------------ */

/* A member's close attempts of the scope left Unfinished (its partial signature out, no result), resolved
 * with the funding output's spend at depth B (7): Live if `txid`, the transaction buried, is that
 * attempt's own close (a later attempt with identical outputs, 6.5), Dead otherwise. *n: how many. */
static gz_status_t resolve_left(gz_node_t *c, const uint8_t scope[32], const uint8_t *txid, gz_action_list_t *out, size_t *n,
                                int *live)
{
    gz_status_t st;
    for (size_t k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        uint8_t id[32], t[32], how;
        if (r->state != GZ_SIGN_ROUND_UNFINISHED || r->def.purpose != GZ_SIGN_PURPOSE_CLOSE || !same(r->def.outer_digest, scope, 32))
            continue;
        gz_tx_txid(gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, t);
        memcpy(id, r->id, 32);
        how = txid && same(t, txid, 32) ? GZ_SIGN_END_LIVE : GZ_SIGN_END_DEAD;       /* RULE-NODE:CLOSE_RESOLVE_LEFT */
        if ((st = gz_sg_close_enter(c, 2, NULL, scope, id, how, out)) != GZ_OK) return st;
        if (n) (*n)++;
        if (live && how == GZ_SIGN_END_LIVE) *live = 1;
    }
    return GZ_OK;
}

static gz_status_t cl_end(void *ctx, const uint8_t scope[32], uint8_t state, uint64_t amount, gz_action_list_t *out,
                          size_t save_at)
{
    gz_node_t *c = ctx;
    int i = entry_find(c, scope);
    gz_status_t st;
    if (i < 0) return gz_c_bug(c, ENG_EXIT);
    cl_t *e = &c->cl->e[i];
    /* every held attempt's round resolved (saves, in close_status's batch): Live for the one buried, Dead for
     * the rest; then the exit engine's end, which joins the batch at save_at */
    const uint8_t *buried = NULL;
    for (size_t k = 0; k < e->cm.n && !c->cfg.host; k++) {   /* a member's (the host's Done round is not resolved) */
        uint8_t how = state == GZ_CS_BURIED && e->cm.c[k].state == GZ_CS_BURIED ? GZ_SIGN_END_LIVE : GZ_SIGN_END_DEAD;
        if (how == GZ_SIGN_END_LIVE) buried = e->cm.c[k].txid;
        if ((st = gz_sg_close_enter(c, 2, NULL, scope, e->cm.c[k].round_id, how, out)) != GZ_OK) return st;
    }
    if (!c->cfg.host && (st = resolve_left(c, scope, buried, out, NULL, NULL)) != GZ_OK) return st;   /* RULE-NODE:CLOSE_RESOLVE_AT_END */
    if (state == GZ_CS_BURIED && (st = gz_xs_end_closed(c, scope, out, save_at)) != GZ_OK) return st;   /* RULE-NODE:CLOSE_ENDS_EXIT */
    if (!basis_of(c, e)->host && (st = member_connect(c, e, 0, out)) != GZ_OK) return st;
    return cl_line(c, out, state == GZ_CS_BURIED ? "close-buried" : "close-dead", scope, " amount=", amount);
}

/* ---- events in the exit area ------------------------------------------------------------- */

int gz_cl_spend_is_close(const gz_node_t *c, const gz_event_t *ev)
{
    if (!c->cl || ev->kind != GZ_EVENT_CHAIN || ev->u.chain.kind != GZ_CHAIN_OUTPOINT_SPENT) return 0;
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        const cl_t *e = &c->cl->e[i];
        if (!e->used || !same(e->cm.funding_txid, ev->u.chain.outpoint.txid, 32) || e->cm.funding_vout != ev->u.chain.outpoint.vout)
            continue;
        for (size_t k = 0; k < e->cm.n; k++)
            if (same(e->cm.c[k].txid, ev->u.chain.txid, 32)) return 1;                /* RULE-NODE:CLOSE_SPEND_OURS */
    }
    /* a member's attempt left Unfinished, completed by the others: its close is the close too (revcl2b L5) */
    for (size_t k = 0; !c->cfg.host && c->sign && k < GZ_SIGN_MAX_ROUNDS; k++) {
        const gz_sign_round_t *r = &c->sign->rounds[k];
        uint8_t t[32];
        if (r->def.purpose != GZ_SIGN_PURPOSE_CLOSE || !r->ever_partial ||
            (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED) ||
            !same(r->def.funding_txid, ev->u.chain.outpoint.txid, 32) || r->def.funding_vout != ev->u.chain.outpoint.vout)
            continue;
        gz_tx_txid(gz_sign_item_tx(&r->def, 0), r->def.items[0].tx_len, t);
        if (same(t, ev->u.chain.txid, 32)) return 1;                                  /* RULE-NODE:CLOSE_SPEND_UNFINISHED */
    }
    return 0;
}

gz_status_t gz_cl_chain(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    gz_status_t st;
    if (!c->cl) return GZ_OK;
    /* the funding's spend buried, whatever spent it: the factory has ended for the close (revcl2a M1); a
     * reorganisation that unspends it takes that back */
    for (size_t k = 0; k < CL_BASES; k++) {
        cl_basis_t *b = &c->cl->basis[k];
        if (!b->used || !same(b->funding.txid, ev->u.chain.outpoint.txid, 32) || b->funding.vout != ev->u.chain.outpoint.vout)
            continue;
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT && ev->u.chain.confirmations >= gz_exit_signet().B)
            b->spent = 1;                                                             /* RULE-NODE:CLOSE_SPENT_MARKED */
        else if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_UNSPENT)
            b->spent = 0;
    }
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        cl_t *e = &c->cl->e[i];
        if (!e->used) continue;
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT && same(e->cm.funding_txid, ev->u.chain.outpoint.txid, 32) &&
            e->cm.funding_vout == ev->u.chain.outpoint.vout && !gz_cl_spend_is_close(c, ev))
            e->spend_seen = 1;                                                        /* RULE-NODE:CLOSE_FOREIGN_SPEND */
        if (ev->u.chain.kind == GZ_CHAIN_OUTPOINT_UNSPENT && same(e->cm.funding_txid, ev->u.chain.outpoint.txid, 32) &&
            e->cm.funding_vout == ev->u.chain.outpoint.vout)
            e->spend_seen = 0;
        e->cm.on_end = cl_end;
        e->cm.ctx = c;
        st = gz_cm_chain(&e->cm, &ev->u.chain, out);
        if (st != GZ_OK) return st;
        /* a member holding no close, its attempt Unfinished: the funding spent by anything, buried, settles it */
        if (!c->cfg.host && !e->cm.n && ev->u.chain.kind == GZ_CHAIN_OUTPOINT_SPENT &&
            same(e->cm.funding_txid, ev->u.chain.outpoint.txid, 32) && e->cm.funding_vout == ev->u.chain.outpoint.vout &&
            ev->u.chain.confirmations >= e->cm.B) {                                   /* RULE-NODE:CLOSE_LEFT_AT_DEPTH */
            size_t n = 0;
            int live = 0;
            cl_basis_t *b = basis_of(c, e);
            if ((st = resolve_left(c, b->scope, ev->u.chain.txid, out, &n, &live)) != GZ_OK) return st;
            if (!n) continue;
            gz_cm_round_ended(&e->cm, partials_out(c, b->scope));
            if ((st = cl_line(c, out, "close-attempts-resolved", b->scope, " n=", n)) != GZ_OK) return st;
            /* the close buried is one of its own attempts (Unfinished, then Closed, 7): the factory's exit ends
             * all_signed_close, with what that close paid it (INTERIM: 0), in the resolution's batch (revcl2b L5) */
            if (live && (st = gz_xs_end_closed(c, b->scope, out, last_save(c, out))) != GZ_OK)   /* RULE-NODE:CLOSE_UNFINISHED_ENDS_EXIT */
                return st;
        }
    }
    return GZ_OK;
}

gz_status_t gz_cl_message(gz_node_t *c, const gz_event_t *ev, gz_action_list_t *out)
{
    if (!c->cl) return cl_line(c, out, "close-drop no-close", ev->u.message.scope, NULL, 0);
    switch (ev->u.message.kind) {
    case GZ_KIND_CLOSE_CHECK: return c->cfg.host ? GZ_OK : member_check(c, ev, out);
    case GZ_KIND_CLOSE_CANCEL: return c->cfg.host ? GZ_OK : member_cancel(c, ev, out);
    case GZ_KIND_CLOSE_ANSWER: return c->cfg.host ? host_answer(c, ev, out) : GZ_OK;
    default: return cl_line(c, out, "close-drop kind", ev->u.message.scope, " kind=", ev->u.message.kind);
    }
}

gz_status_t gz_cl_timer(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st;
    uint64_t now = mono(c);
    int again = 0;
    if (!c->cl) return GZ_OK;
    c->cl->timer_set = 0;
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        cl_t *e = &c->cl->e[i];
        if (!e->used) continue;
        cl_basis_t *b = basis_of(c, e);
        if (!b->host) {
            if (gz_cm_tick(&e->cm, now, partials_out(c, b->scope))) again = 1;
            continue;
        }
        if (e->hstate != CLH_CHECKING) continue;
        if (now >= e->due_ms) {                                                       /* RULE-NODE:CLOSE_DEADLINE */
            if ((st = host_cancel(c, e, GZ_CLOSE_C_DEADLINE, out)) != GZ_OK) return st;
            continue;
        }
        again = 1;
        if (now >= e->resend_ms) {
            e->resend_ms = now + CL_RESEND_MS;
            for (uint32_t j = 1; j < b->n_parts; j++)
                if (!gz_pset_has(&e->answered, j) && (st = host_send_check(c, e, j, out)) != GZ_OK) return st;
        }
    }
    return again ? timer_arm(c, out) : GZ_OK;
}

gz_status_t gz_cl_start(gz_node_t *c, gz_action_list_t *out)
{
    gz_status_t st;
    if (!c->cl || c->cl->started) return GZ_OK;
    c->cl->started = 1;
    if (c->cl->load_skipped &&
        (st = cl_line(c, out, "close-load-skipped", c->cl->basis[0].scope, " records=", c->cl->load_skipped)) != GZ_OK)
        return st;
    /* every held close: sent again and watched (8); a member's standing word: its link again */
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        cl_t *e = &c->cl->e[i];
        if (!e->used) continue;
        e->cm.on_end = cl_end;
        e->cm.ctx = c;
        if ((st = gz_cm_start(&e->cm, out)) != GZ_OK) return st;
        if ((st = watch_funding(c, e, out)) != GZ_OK) return st;
    }
    /* the host's plan whose attempt the restart failed (7.3): the same check again, then the next attempt with
     * the plan's amounts (host_answer, host_next), if the close may still be proposed */
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        cl_t *e = &c->cl->e[i];
        if (!e->used || !e->resume) continue;
        cl_basis_t *b = basis_of(c, e);
        e->resume = 0;
        if (e->cm.n || e->cm.ended || gz_xs_recovering(c, b->scope) || too_late(c, b) || e->attempt >= GZ_CM_MAX_ATTEMPTS) {
            if ((st = cl_line(c, out, "close-resume-refused", b->scope, " attempt=", e->attempt)) != GZ_OK) return st;
            if ((st = host_cancel(c, e, GZ_CLOSE_C_DEADLINE, out)) != GZ_OK) return st;
            continue;
        }
        if ((st = host_recheck(c, e, out)) != GZ_OK) return st;                       /* RULE-NODE:CLOSE_RESUME */
    }
    /* a member with its partial signature out on an unresolved attempt: paused from its first step, under that
     * attempt's check (7.3, "paused across a restart"; C13), as it was before the restart: a new check is busy,
     * the same check sent again is answered (revcl2a M3) */
    for (size_t k = 0; k < CL_BASES && !c->cfg.host; k++) {
        cl_basis_t *b = &c->cl->basis[k];
        const gz_sign_round_t *last = NULL;
        int i;
        if (!b->used || b->host) continue;
        for (size_t q = 0; q < GZ_SIGN_MAX_ROUNDS; q++) {
            const gz_sign_round_t *r = &c->sign->rounds[q];
            if (r->def.purpose != GZ_SIGN_PURPOSE_CLOSE || !r->ever_partial || !same(r->def.outer_digest, b->scope, 32)) continue;
            if (r->state != GZ_SIGN_ROUND_ACTIVE && r->state != GZ_SIGN_ROUND_UNFINISHED && r->state != GZ_SIGN_ROUND_COMPLETE)
                continue;
            if (!last || r->seq > last->seq) last = r;
        }
        if (!last || (i = entry_take(c, (int)k)) < 0) continue;
        c->cl->e[i].cm.paused = 1;                                                    /* RULE-NODE:CLOSE_PAUSE_RESTORED */
        c->cl->e[i].cm.proposed = 1;
        memcpy(c->cl->e[i].cm.check_id, last->check_id, 32);
    }
    for (size_t k = 0; k < CL_BASES; k++) {
        cl_basis_t *b = &c->cl->basis[k];
        int i;
        if (!b->used || b->host || (b->approval != GZ_CA_APPROVED && b->approval != GZ_CA_DECLINED)) continue;
        if ((i = entry_take(c, (int)k)) < 0) {
            /* every entry held: the word stands (saved), its link waits for an entry (revcl2a N2) */
            if ((st = cl_line(c, out, "close-relink-full", b->scope, NULL, 0)) != GZ_OK) return st;
            continue;
        }
        if (c->cl->e[i].cm.ended) continue;
        if ((st = member_connect(c, &c->cl->e[i], 1, out)) != GZ_OK) return st;      /* RULE-NODE:CLOSE_RELINK_AT_START */
        if ((st = watch_funding(c, &c->cl->e[i], out)) != GZ_OK) return st;
    }
    return GZ_OK;
}

/* ---- routing ------------------------------------------------------------------------------ */

int gz_cl_scope_active(const gz_node_t *c, const uint8_t scope[32])
{
    int i;
    if (!c->cl || (i = entry_find(c, scope)) < 0) return 0;
    if (c->cfg.host) return c->cl->e[i].hstate == CLH_SIGNING || c->cl->e[i].hstate == CLH_HELD;
    return c->cl->e[i].cm.paused;
}

int gz_cl_key_held(const gz_node_t *c, const gz_node_id_t *key)
{
    if (!c->cl || !c->cfg.host) return 0;
    for (int i = 0; i < GZ_NODE_CLOSES; i++) {
        const cl_t *e = &c->cl->e[i];
        if (!e->used || e->cm.ended) continue;
        const cl_basis_t *b = &c->cl->basis[e->bi];
        for (uint32_t j = 1; j < b->n_parts; j++)
            if (same(b->parts[j].contribution_key, key->key, 33)) return 1;
    }
    /* a Live factory's member may link at any time to answer a check: kept as seated */
    for (size_t k = 0; k < CL_BASES; k++) {
        const cl_basis_t *b = &c->cl->basis[k];
        if (!b->used || !b->host) continue;
        int e = entry_find(c, b->scope);
        if (e >= 0 && c->cl->e[e].cm.ended) continue;
        for (uint32_t j = 1; j < b->n_parts; j++)
            if (same(b->parts[j].contribution_key, key->key, 33)) return 1;
    }
    return 0;
}

/* The member's keys for a close of a factory whose lobby has left memory (signslot.c, gz_sg_keys). */
int gz_cl_scope_keys(const gz_node_t *c, const uint8_t scope[32], int *host, uint32_t *epoch, uint32_t *index)
{
    int bi;
    if (!c->cl || (bi = basis_find(c, scope)) < 0) return 0;
    *host = c->cl->basis[bi].host;
    *epoch = c->cl->basis[bi].key_epoch;
    *index = c->cl->basis[bi].key_index;
    return 1;
}

int gz_cl_holds_open(const gz_node_t *c, const uint8_t scope[32])
{
    int i;
    if (!c->cl || c->cfg.host || (i = entry_find(c, scope)) < 0) return 0;
    const cl_t *e = &c->cl->e[i];
    if (!e->cm.n || e->cm.ended || c->cl->basis[e->bi].spent) return 0;
    uint8_t s = e->cm.c[e->cm.n - 1].state;
    return s != GZ_CS_BURIED && s != GZ_CS_DEAD;
}

/* ---- the screen ------------------------------------------------------------------------- */

/* The close at `rate` from basis `b` with member amounts `amounts` (NULL: all 0) and the host's script
 * `host_script` (NULL: a placeholder; the amounts, the fee and the size do not depend on its bytes). */
static int cl_build_now(const cl_basis_t *b, const uint64_t *amounts, const uint8_t *host_script, uint64_t rate,
                        gz_close_tx_t *t)
{
    uint64_t zero[GZ_SIGN_MAX_PARTICIPANTS];
    gz_close_in_t in;
    if (b->n_parts < 2 || b->n_parts > GZ_NODE_MAX_PARTICIPANTS) return 0;
    memset(zero, 0, sizeof zero);
    memset(&in, 0, sizeof in);
    memcpy(in.funding_txid, b->funding.txid, 32);
    in.funding_vout = b->funding.vout;
    in.funding_amount = b->amount;
    in.n_members = b->n_parts - 1;
    in.amounts = amounts ? amounts : zero;
    in.payout_scripts = NULL;                                                         /* INTERIM (MT-26) */
    if (host_script) memcpy(in.host_script, host_script, 34);
    else {
        in.host_script[0] = 0x51;
        in.host_script[1] = 0x20;
    }
    in.feerate = rate;
    return gz_close_build(&in, t) == GZ_CLOSE_OK;
}

static const char *cs_word(uint8_t s)
{
    switch (s) {
    case GZ_CS_HELD: return "held";
    case GZ_CS_SENT:
    case GZ_CS_SEEN: return "broadcast";
    case GZ_CS_CONFIRMED: return "confirming";
    case GZ_CS_BURIED: return "buried";
    case GZ_CS_DEAD: return "dead";
    default: return NULL;
    }
}

int gz_node_close_view(const struct gz_node *c, const uint8_t scope[32], gz_node_close_view_t *v)
{
    int bi, i;
    memset(v, 0, sizeof *v);
    if (!c || !c->cl || (bi = basis_find(c, scope)) < 0) return 0;
    const cl_basis_t *b = &c->cl->basis[bi];
    v->host = b->host;
    v->end_height = b->end_height;
    v->tip = c->tip;
    v->n_members = b->n_parts ? b->n_parts - 1 : 0;
    v->approval = b->host ? NULL
                  : b->approval == GZ_CA_APPROVED ? "given" : b->approval == GZ_CA_DECLINED ? "declined" : "needed";
    if ((i = entry_find(c, scope)) < 0) return 1;
    const cl_t *e = &c->cl->e[i];
    int out_now = !b->host && partials_out(c, scope);
    v->payments_paused = !b->host && gz_cm_paused(&e->cm, out_now);
    if (e->cm.n) {
        const gz_cm_close_t *h = &e->cm.c[e->cm.n - 1];
        v->state = cs_word(h->state);
        v->amount_sat = h->amount;
        v->has_txid = 1;
        memcpy(v->txid, h->txid, 32);
    }
    if (b->host) {
        v->ready = e->ready;
        v->answered = e->answered;
        v->feerate = e->feerate;
        if (e->hstate == CLH_CHECKING || e->hstate == CLH_SIGNING || e->hstate == CLH_HELD) {
            v->has_check = 1;
            memcpy(v->check_id, e->check_id, 32);
        }
        if (!e->cm.n) v->state = e->hstate == CLH_CHECKING ? "asked" : e->hstate == CLH_SIGNING ? "signing" : NULL;
        gz_close_tx_t *t = &c->cl->tx_view;
        if (e->feerate && cl_build_now(b, NULL, e->host_script, e->feerate, t)) {
            v->fee_sat = t->fee;
            if (!e->cm.n && v->state) v->amount_sat = t->host_sat;
        }
    } else if (!e->cm.n || e->cm.c[e->cm.n - 1].state == GZ_CS_DEAD) {
        if (e->cm.paused) {
            v->has_check = 1;
            memcpy(v->check_id, e->cm.check_id, 32);
            v->state = e->cm.proposed ? "signing" : "asked";
        } else if (out_now) {
            v->state = "unfinished";
        }
    }
    return 1;
}

const char *gz_node_close_preview(const struct gz_node *c, const uint8_t scope[32], uint64_t rate,
                                  gz_node_close_preview_t *pv)
{
    int bi, i;
    gz_exit_consts_t k = gz_exit_signet();
    memset(pv, 0, sizeof *pv);
    if (!c || !c->cl || (bi = basis_find(c, scope)) < 0) return "not_live";
    const cl_basis_t *b = &c->cl->basis[bi];
    if (!b->host) return "member_factory";
    if (rate < CL_RATE_DEFAULT || rate > UINT32_MAX) return "bad_value";
    if ((i = entry_find(c, scope)) >= 0) {
        const cl_t *e = &c->cl->e[i];
        if (e->cm.ended) return "not_live";
        if (e->hstate == CLH_CHECKING || e->hstate == CLH_SIGNING || e->cm.n) return "already_closing";
    }
    if (!c->tip) return "chain_in_doubt";
    if (gz_xs_recovering((gz_node_t *)c, b->scope)) return "recovering";
    if ((uint64_t)c->tip + k.B + 2u + 5u + k.A >= b->end_height) return "too_late";   /* H40 item 8, as the command */
    gz_close_tx_t *t = &c->cl->tx_view;
    if (!cl_build_now(b, NULL, NULL, rate, t)) return "too_large";
    pv->n_members = b->n_parts - 1;
    pv->host_sat = t->host_sat;
    pv->fee_sat = t->fee;
    pv->anchor_sat = GZ_CLOSE_ANCHOR_SAT;
    pv->vsize = t->vsize;
    pv->rate = rate;
    pv->tip = c->tip;
    return NULL;
}
