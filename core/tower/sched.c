/* The ladders in flight (spec/watchtower.md 4.2, 4.3, 11; TB-L4, E5, E8).
 *
 * State is kept per (session, blob, record), never per outpoint, so no record
 * of one session stops, replaces or delays another's. Every height is read
 * again from the chain at every pass (E5): nothing is kept from a first
 * confirmation, so a reorganisation moves every later lock with it. A pin
 * is bounded (4.3, "The pin's bound"): past its retain_until, a blob is
 * released once every running ladder of it is past its own bound, or once
 * the blob is past its own, counted from its T alone (confirmed at c: c + 2
 * (send_by_delta + margin); unconfirmed: the first block found so plus
 * GZ_TW_PIN_UNSEEN), which no later transaction renews. */
#include "gazpacho/tower.h"

#include <stdlib.h>
#include <string.h>
#include <sodium.h>

typedef struct armed {
    uint8_t session[32];
    uint64_t blob_id;
    uint8_t trigger[32];
    uint8_t *pt;           /* the decrypted plaintext; ladders point into it */
    size_t len;
    uint8_t pinned;        /* held by the engine past retain_until until its ladders stop (E5) */
    uint32_t sbd;          /* the header's send_by_delta, at most GZ_TW_PIN_SBD_CAP */
    uint32_t since;        /* the first tip T was found unconfirmed, NONE while confirmed */
    uint32_t last;         /* the blob's bound: the last tip it is held at past retain_until */
    uint64_t pass;         /* the tick that last set since and last */
} armed;

typedef struct rt {
    size_t armed;          /* index of its blob */
    uint16_t record;
    gz_tw_ladder l;
    uint32_t lock[GZ_TW_MAX_RUNGS];
    uint8_t rung_txid[GZ_TW_MAX_RUNGS][32];
    uint8_t payout_spk[64];
    size_t payout_spk_len;
    uint8_t fee_checked;
    uint32_t trigger_height;
    int current;
    uint8_t stop;
    uint8_t check;
    size_t pair;           /* target 2: its target-1 ladder, the record before it (2.2's order) */
    uint8_t t2_seen;       /* target 2: its HTLC transaction has been seen, so it is its trigger now */
    uint32_t since;        /* the first tip its trigger was found unconfirmed, NONE while confirmed */
    uint32_t hold_to;      /* the last tip the pin's bound holds it at, past retain_until */
} rt;

struct gz_tw_sched {
    uint32_t bury;
    uint64_t incr;
    armed *a;
    size_t na, cap_a;
    rt *r;
    size_t nr, cap_r;
    gz_tw_send *sends;
    size_t cap_sends;
    uint32_t tip;          /* the last tick's */
    int ticked;
    uint64_t pass;         /* ticks so far */
    size_t cap;            /* the most ladders one tick serves */
};

gz_tw_sched *gz_tw_sched_new(uint32_t bury_depth, uint64_t incr_sat_per_kvb)
{
    gz_tw_sched *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->bury = bury_depth ? bury_depth : 1;
    s->incr = incr_sat_per_kvb;
    return s;
}

void gz_tw_sched_free(gz_tw_sched *s)
{
    size_t i;
    if (!s) return;
    for (i = 0; i < s->na; i++) {
        sodium_memzero(s->a[i].pt, s->a[i].len);
        free(s->a[i].pt);
    }
    free(s->a);
    free(s->r);
    free(s->sends);
    free(s);
}

static rt *new_rt(gz_tw_sched *s, size_t ai, uint16_t record)
{
    rt *x;
    if (s->nr == s->cap_r) {
        size_t nc = s->cap_r ? s->cap_r * 2 : 64;
        rt *n = realloc(s->r, nc * sizeof *n);
        if (!n) abort();
        s->r = n;
        s->cap_r = nc;
    }
    x = &s->r[s->nr++];
    memset(x, 0, sizeof *x);
    x->armed = ai;
    x->record = record;
    x->current = -1;
    x->trigger_height = GZ_TW_HEIGHT_NONE;
    x->since = GZ_TW_HEIGHT_NONE;
    x->hold_to = GZ_TW_HEIGHT_NONE;   /* held until a tick says otherwise */
    return x;
}

/* Rung txids, locks and the payout script, from bytes the checks passed. */
static void index_rungs(rt *x)
{
    unsigned k;
    for (k = 0; k < x->l.n_rungs; k++) {
        gz_tw_tx tx;
        if (gz_tw_tx_parse_rung(x->l.rung[k], x->l.rung_len[k], &tx)) abort();   /* checked before */
        memcpy(x->rung_txid[k], tx.txid, 32);
        x->lock[k] = (uint32_t)gz_tw_seq_blocks(tx.in[0].sequence, tx.version);
        if (k == 0 && tx.out[0].spk_len <= sizeof x->payout_spk) {
            memcpy(x->payout_spk, tx.out[0].spk, tx.out[0].spk_len);
            x->payout_spk_len = tx.out[0].spk_len;
        }
        gz_tw_tx_free(&tx);
    }
}

typedef struct arm_ctx {
    gz_tw_sched *s;
    gz_tw_engine *e;
    const gz_tw_tx *T;
    size_t added;
} arm_ctx;

static int already(const gz_tw_sched *s, const uint8_t session[32], uint64_t blob_id)
{
    size_t i;
    for (i = 0; i < s->na; i++)
        if (s->a[i].blob_id == blob_id && memcmp(s->a[i].session, session, 32) == 0) return 1;
    return 0;
}

static void arm_one(void *vctx, const uint8_t session[32], uint64_t blob_id, const uint8_t *blob, size_t len)
{
    arm_ctx *c = vctx;
    gz_tw_sched *s = c->s;
    armed *a;
    gz_tw_parsed *p;
    gz_tw_parse_status ps;
    size_t ai, i;
    uint8_t *pt;
    int running = 0;
    if (len < GZ_TW_TAG_LEN || already(s, session, blob_id)) return;
    pt = malloc(len - GZ_TW_TAG_LEN + 1);
    if (!pt) abort();
    /* a blob that does not decrypt under SHA256(T) is not for this transaction (4.2) */
    if (gz_tw_state_open(c->T->txid, blob, len, pt)) {
        free(pt);
        return;
    }
    if (s->na == s->cap_a) {
        size_t nc = s->cap_a ? s->cap_a * 2 : 16;
        armed *n = realloc(s->a, nc * sizeof *n);
        if (!n) abort();
        s->a = n;
        s->cap_a = nc;
    }
    ai = s->na++;
    a = &s->a[ai];
    memcpy(a->session, session, 32);
    a->blob_id = blob_id;
    a->pinned = 0;
    a->since = GZ_TW_HEIGHT_NONE;
    a->last = GZ_TW_HEIGHT_NONE;   /* held until a tick says otherwise */
    a->pass = 0;
    memcpy(a->trigger, c->T->txid, 32);
    a->pt = pt;
    a->len = len - GZ_TW_TAG_LEN;
    p = malloc(sizeof *p);
    if (!p) abort();
    ps = gz_tw_blob_parse(a->pt, a->len, p);
    a->sbd = p->header.send_by_delta < GZ_TW_PIN_SBD_CAP ? p->header.send_by_delta : GZ_TW_PIN_SBD_CAP;
    if (ps == GZ_TW_PARSE_NO_HEADER || ps == GZ_TW_PARSE_TOO_MANY) {
        /* the whole blob is a bad_record: nothing from it is ever sent */
        rt *x = new_rt(s, ai, 0xffff);
        x->stop = GZ_TW_STOP_BAD_RECORD;
        x->check = GZ_TW_CHECK_EMPTY;
        free(p);
        return;
    }
    for (i = 0; i < p->n_ladders; i++) {
        rt *x = new_rt(s, ai, (uint16_t)i);
        gz_tw_check ck;
        x->l = p->ladder[i];
        if (!p->ladder_ok[i]) {
            x->stop = GZ_TW_STOP_BAD_RECORD;
            x->check = GZ_TW_CHECK_RUNG_PARSE;
            continue;
        }
        /* the cheap checks first, on every blob (E8); a target-2 ladder's fee
         * check waits for its HTLC transaction */
        if (x->l.target == GZ_TW_TARGET_SECOND) {
            /* 2.2's order: a second stage comes right after its payment ladder,
             * which stops it when the payment output is taken otherwise */
            if (i == 0 || !p->ladder_ok[i - 1] || p->ladder[i - 1].target != GZ_TW_TARGET_PAYMENT) {
                x->stop = GZ_TW_STOP_BAD_RECORD;
                x->check = GZ_TW_CHECK_ORDER;
                continue;
            }
            x->pair = s->nr - 2;   /* the record before it, of this blob */
            ck = gz_tw_check_structure(&x->l, c->T->txid);
        } else
            ck = gz_tw_check_ladder(&x->l, c->T, s->incr);
        x->check = (uint8_t)ck;
        if (ck != GZ_TW_CHECK_OK) {
            x->stop = GZ_TW_STOP_BAD_RECORD;
            continue;
        }
        x->fee_checked = x->l.target != GZ_TW_TARGET_SECOND;
        index_rungs(x);
        c->added++;
        running = 1;
    }
    free(p);
    /* E5: held, across restarts, until every ladder of it stops */
    if (running && gz_tw_engine_pin(c->e, blob_id, 1) == 0) s->a[ai].pinned = 1;
}

size_t gz_tw_sched_arm(gz_tw_sched *s, gz_tw_engine *e, const uint8_t *trigger_raw, size_t trigger_len)
{
    gz_tw_tx T;
    arm_ctx c;
    if (gz_tw_tx_parse(trigger_raw, trigger_len, &T)) return 0;
    c.s = s;
    c.e = e;
    c.T = &T;
    c.added = 0;
    gz_tw_engine_match(e, T.txid, arm_one, &c);
    gz_tw_tx_free(&T);
    return c.added;
}

static int is_rung(const rt *x, const uint8_t txid[32])
{
    unsigned k;
    for (k = 0; k < x->l.n_rungs; k++)
        if (memcmp(x->rung_txid[k], txid, 32) == 0) return 1;
    return 0;
}

/* True when txid is the HTLC transaction a target-2 ladder of the same blob names. */
static int is_second_stage(const gz_tw_sched *s, const rt *x, const uint8_t txid[32])
{
    size_t i;
    for (i = 0; i < s->nr; i++) {
        const rt *y = &s->r[i];
        if (y->armed == x->armed && y->l.target == GZ_TW_TARGET_SECOND && y->stop != GZ_TW_STOP_BAD_RECORD &&
            memcmp(y->l.spent_txid, txid, 32) == 0)
            return 1;
    }
    return 0;
}

static int pays_payout(const rt *x, const uint8_t *raw, size_t len)
{
    gz_tw_tx tx;
    size_t i;
    int hit = 0;
    if (!raw || !x->payout_spk_len || gz_tw_tx_parse(raw, len, &tx)) return 0;
    for (i = 0; i < tx.n_out; i++)
        if (tx.out[i].spk_len == x->payout_spk_len && memcmp(tx.out[i].spk, x->payout_spk, x->payout_spk_len) == 0)
            hit = 1;
    gz_tw_tx_free(&tx);
    return hit;
}

static int confirmed(uint32_t h)
{
    return h != GZ_TW_HEIGHT_NONE && h != GZ_TW_HEIGHT_MEMPOOL;
}

static uint32_t sat_add(uint32_t a, uint64_t b)
{
    uint64_t v = (uint64_t)a + b;
    return v >= GZ_TW_HEIGHT_NONE ? GZ_TW_HEIGHT_NONE - 1 : (uint32_t)v;
}

/* The blob's own bound at this tip (4.3), once per tick, from its T alone so
 * that no other transaction renews it: T confirmed at c, held to c + 2
 * (send_by_delta + the margin), which is T's bound for the last HTLC
 * transaction it promises to watch, plus that transaction's own; T
 * unconfirmed (in the mempool or nowhere), held to the first tip it was
 * found so, plus GZ_TW_PIN_UNSEEN. */
static void blob_bound(gz_tw_sched *s, armed *a, const gz_tw_chain_ops *ops, void *ctx, uint32_t tip)
{
    const uint8_t *raw = NULL;
    size_t raw_len = 0;
    uint32_t h;
    if (a->pass == s->pass) return;
    a->pass = s->pass;
    h = ops->tx_height(ctx, a->trigger, &raw, &raw_len);
    if (confirmed(h)) {
        a->since = GZ_TW_HEIGHT_NONE;
        a->last = sat_add(h, 2 * ((uint64_t)a->sbd + GZ_TW_PIN_MARGIN));
    } else {
        if (a->since == GZ_TW_HEIGHT_NONE) a->since = tip;
        a->last = sat_add(a->since, GZ_TW_PIN_UNSEEN);
    }
}

/* The pin's bound for one running ladder at this tip (4.3): its trigger is T,
 * or for target 2 its HTLC transaction once seen (T before). Confirmed at h:
 * held to h + send_by_delta + the margin. Unconfirmed, in the mempool or not
 * seen at all: held to the first tip it was found so, plus GZ_TW_PIN_UNSEEN
 * (a transaction kept in a mempool holds nothing for ever). */
static void bound(const gz_tw_sched *s, rt *x, uint32_t trig, const gz_tw_chain_ops *ops, void *ctx, uint32_t tip)
{
    uint32_t h = trig;
    if (x->l.target == GZ_TW_TARGET_SECOND) {
        if (trig != GZ_TW_HEIGHT_NONE && !x->t2_seen) {
            x->t2_seen = 1;
            x->since = GZ_TW_HEIGHT_NONE;   /* its own trigger from now on */
        }
        if (!x->t2_seen) {
            const uint8_t *raw = NULL;
            size_t raw_len = 0;
            h = ops->tx_height(ctx, s->a[x->armed].trigger, &raw, &raw_len);
        }
    }
    if (confirmed(h)) {
        x->since = GZ_TW_HEIGHT_NONE;
        x->hold_to = sat_add(h, (uint64_t)s->a[x->armed].sbd + GZ_TW_PIN_MARGIN);
    } else {
        if (x->since == GZ_TW_HEIGHT_NONE) x->since = tip;
        x->hold_to = sat_add(x->since, GZ_TW_PIN_UNSEEN);
    }
}

/* The highest rung whose relative lock lets it into the next block (BIP 68:
 * a lock of n counts from the spent output's block, c + n <= tip + 1). */
static int due_rung(const rt *x, uint32_t trig, uint32_t tip)
{
    int k, want = 0;
    if (!confirmed(trig)) return 0;   /* unconfirmed trigger: only rung 0 has no lock */
    for (k = 0; k < x->l.n_rungs; k++)
        if ((uint64_t)trig + x->lock[k] <= (uint64_t)tip + 1) want = k;
    return want;
}

static uint64_t mix(uint64_t *st)
{
    uint64_t z = (*st += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

static void shuffle(gz_tw_send *v, size_t n, uint64_t *st)
{
    size_t i;
    for (i = n; i > 1; i--) {
        size_t j = (size_t)(mix(st) % i);
        gz_tw_send t = v[i - 1];
        v[i - 1] = v[j];
        v[j] = t;
    }
}

size_t gz_tw_sched_tick(gz_tw_sched *s, uint32_t tip, const gz_tw_chain_ops *ops, void *ctx, uint64_t seed,
                        const gz_tw_send **sends)
{
    size_t i, n_first = 0, n_rest = 0, n;
    gz_tw_send *first, *rest;
    if (s->cap_sends < s->nr * 2 + 1) {
        free(s->sends);
        s->cap_sends = s->nr * 2 + 1;
        s->sends = malloc(s->cap_sends * sizeof *s->sends);
        if (!s->sends) abort();
    }
    first = s->sends;
    rest = s->sends + s->nr;
    s->tip = tip;
    s->ticked = 1;
    s->pass++;
    for (i = 0; i < s->nr; i++) {
        rt *x = &s->r[i];
        const uint8_t *raw = NULL, *sraw = NULL;
        size_t raw_len = 0, sraw_len = 0;
        uint8_t sp[32];
        uint32_t trig, sh;
        int want;
        gz_tw_send *out;
        if (x->stop != GZ_TW_RUNNING) continue;
        /* a second stage that can no longer appear: its payment output was taken otherwise */
        if (x->l.target == GZ_TW_TARGET_SECOND) {
            const rt *y = &s->r[x->pair];
            if (y->stop != GZ_TW_RUNNING && y->stop != GZ_TW_STOP_SECOND_STAGE && y->stop != GZ_TW_STOP_BAD_RECORD) {
                x->stop = y->stop;
                continue;
            }
        }
        trig = ops->tx_height(ctx, x->l.target == GZ_TW_TARGET_SECOND ? x->l.spent_txid : s->a[x->armed].trigger,
                              &raw, &raw_len);
        x->trigger_height = trig;
        blob_bound(s, &s->a[x->armed], ops, ctx, tip);
        bound(s, x, trig, ops, ctx, tip);
        if (trig == GZ_TW_HEIGHT_NONE) continue;   /* never a rung before its trigger is seen */
        if (!x->fee_checked) {
            /* target 2: the fee check against the HTLC transaction's output, once it appears (E8) */
            gz_tw_tx h;
            gz_tw_check ck = GZ_TW_CHECK_NO_OUTPUT;
            if (!raw) continue;
            if (gz_tw_tx_parse(raw, raw_len, &h) == 0) {
                if (memcmp(h.txid, x->l.spent_txid, 32) != 0) ck = GZ_TW_CHECK_SPENT_TXID;
                else if (x->l.spent_vout >= h.n_out) ck = GZ_TW_CHECK_NO_OUTPUT;
                else ck = gz_tw_check_fees(&x->l, h.out[x->l.spent_vout].value, s->incr);
                gz_tw_tx_free(&h);
            }
            x->check = (uint8_t)ck;
            if (ck != GZ_TW_CHECK_OK) {
                x->stop = GZ_TW_STOP_BAD_RECORD;
                continue;
            }
            x->fee_checked = 1;
        }
        sh = ops->spender(ctx, x->l.spent_txid, x->l.spent_vout, sp, &sraw, &sraw_len);
        if (sh != GZ_TW_HEIGHT_NONE) {
            int ours = is_rung(x, sp);
            if (confirmed(sh)) {
                if ((uint64_t)tip + 1 >= (uint64_t)sh + s->bury) {
                    /* spent B deep: the ladder stops, with who spent it (4.3) */
                    if (ours) x->stop = GZ_TW_STOP_DONE;
                    else if (x->l.target == GZ_TW_TARGET_PAYMENT && is_second_stage(s, x, sp))
                        x->stop = GZ_TW_STOP_SECOND_STAGE;
                    else if (pays_payout(x, sraw, sraw_len)) x->stop = GZ_TW_STOP_MEMBER;
                    else x->stop = GZ_TW_STOP_OTHER;
                }
                continue;   /* confirmed but shallow: a rung would conflict; a reorg re-reads it */
            }
        }
        want = due_rung(x, trig, tip);
        x->current = want;
        out = (want == 0 && x->l.target != GZ_TW_TARGET_SECOND) ? &first[n_first++] : &rest[n_rest++];
        memcpy(out->session, s->a[x->armed].session, 32);
        out->blob_id = s->a[x->armed].blob_id;
        out->record = x->record;
        out->target = x->l.target;
        out->rung = (uint8_t)want;
        out->tx = x->l.rung[want];
        out->tx_len = x->l.rung_len[want];
    }
    /* rung 0 of every target-0 and target-1 record first, interleaved across
     * sessions in a random order; then the rest, likewise (E8) */
    {
        uint64_t st = seed;
        shuffle(first, n_first, &st);
        shuffle(rest, n_rest, &st);
    }
    memmove(first + n_first, rest, n_rest * sizeof *rest);
    n = n_first + n_rest;
    *sends = s->sends;
    return n;
}

void gz_tw_sched_set_cap(gz_tw_sched *s, size_t cap)
{
    s->cap = cap ? cap : GZ_TW_TICK_CAP;
}

size_t gz_tw_sched_count(const gz_tw_sched *s)
{
    return s->nr;
}

int gz_tw_sched_get(const gz_tw_sched *s, size_t i, gz_tw_ladder_state *o)
{
    const rt *x;
    if (i >= s->nr) return -1;
    x = &s->r[i];
    memcpy(o->session, s->a[x->armed].session, 32);
    o->blob_id = s->a[x->armed].blob_id;
    o->record = x->record;
    o->target = x->l.target;
    memcpy(o->spent_txid, x->l.spent_txid, 32);
    o->spent_vout = x->l.spent_vout;
    o->n_rungs = x->l.n_rungs;
    o->trigger_height = x->trigger_height;
    o->current_rung = x->current;
    o->stop = x->stop;
    o->check = x->check;
    return 0;
}

size_t gz_tw_sched_release(gz_tw_sched *s, gz_tw_engine *e)
{
    size_t i, n = 0;
    uint8_t *running, *held;
    if (!s->na) return 0;
    running = calloc(s->na, 1);
    held = calloc(s->na, 1);
    if (!running || !held) abort();
    for (i = 0; i < s->nr; i++)
        if (s->r[i].stop == GZ_TW_RUNNING) {
            const armed *a = &s->a[s->r[i].armed];
            running[s->r[i].armed] = 1;
            /* the pin's bound: held while any running ladder of it is, and the blob's own bound is not past (4.3) */
            if (!s->ticked || (s->r[i].hold_to >= s->tip && a->last >= s->tip)) held[s->r[i].armed] = 1;
        }
    for (i = 0; i < s->na; i++) {
        uint32_t ru;
        if (running[i] && !held[i] &&
            (gz_tw_engine_retain(e, s->a[i].blob_id, &ru) != 0 || s->tip > ru)) {
            /* past retain_until and the bound: its ladders lapse below, nothing more is sent */
            running[i] = 2;
        }
    }
    /* one pass over the records for every blob that lapses together (review rev381a M2) */
    for (i = 0; i < s->nr; i++)
        if (running[s->r[i].armed] == 2 && s->r[i].stop == GZ_TW_RUNNING) s->r[i].stop = GZ_TW_STOP_LAPSED;
    for (i = 0; i < s->na; i++)
        if (s->a[i].pinned && running[i] != 1 && gz_tw_engine_pin(e, s->a[i].blob_id, 0) == 0) {
            s->a[i].pinned = 0;
            n++;
        }
    free(running);
    free(held);
    return n;
}

int gz_tw_sched_holds(const gz_tw_sched *s, uint64_t blob_id)
{
    size_t i;
    for (i = 0; i < s->na; i++)
        if (s->a[i].pinned && s->a[i].blob_id == blob_id) return 1;
    return 0;
}

int gz_tw_sched_busy(const gz_tw_sched *s)
{
    size_t i;
    for (i = 0; i < s->nr; i++)
        if (s->r[i].stop == GZ_TW_RUNNING) return 1;
    return 0;
}
