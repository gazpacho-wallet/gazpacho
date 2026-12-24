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
 * GZ_TW_PIN_UNSEEN), which no later transaction renews.
 *
 * The work per block (11; reviews rev381a M4 and P-a, rev381b M-1 and M-4)
 * is linear in the running ladders, never a scan of every armed blob or
 * record per blob: a blob is found by its engine id in O(1), its records are
 * a range, the running ones a list, the blobs to release a list. A tick
 * reads every running ladder's heights and bounds (a few lookups each), then
 * gives at most `cap` of them a block their checks and a broadcast.
 *
 * Who gets the cap's places (reviews rev381e and rev381f H-1: a stranger's
 * sessions, send-by dates and triggers cost no coins, so none of them may
 * buy a place): rounds by network prefix (the /24 or /48 the admission
 * quotas count), one ladder per prefix in each round, and within a round
 * the prefixes served least recently first; within a prefix, its places go
 * to its sessions likewise, one per session in each round, the least
 * recently served first; only within one session does the order of its own
 * ladders follow their send-by dates (a trigger in the mempool after every
 * confirmed one, then the nearest date, ties drawn from the seed). With C
 * the cap and P the prefixes with a ladder in flight, each prefix gets at
 * least floor(C / P) places at every block while P <= C, and one at least
 * once in every ceil(P / C) blocks otherwise; a session among S in flight in
 * its prefix, given q places a block, at least once in every ceil(S / q). */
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
    uint8_t held;          /* the release's scratch: a running ladder of it is held (when mark is its pass) */
    uint32_t sbd;          /* the header's send_by_delta, at most GZ_TW_PIN_SBD_CAP */
    uint32_t sbd_raw;      /* the header's send_by_delta: the send-by date, for the order of a tick */
    uint32_t since;        /* the first tip T was found unconfirmed, NONE while confirmed */
    uint32_t last;         /* the blob's bound: the last tip it is held at past retain_until */
    uint64_t pass;         /* the tick that last set since and last */
    uint64_t mark;         /* the release that last looked at it */
    size_t r0;             /* its records: r[r0 .. r0 + nrec) */
    uint16_t nrec;
    uint16_t nrun;         /* of them running */
    size_t sess;           /* its session's number, for a tick's rounds */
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

typedef struct cand {      /* a running ladder whose trigger is seen, at one tick */
    uint64_t key;          /* its order within its session: class, send-by date, a draw from the seed */
    uint64_t ss, ps;       /* when its session and its prefix last got a place */
    size_t rec;
    size_t sess, pfx;      /* its session's and its prefix's numbers */
    size_t ks;             /* its place among its session's */
    size_t rank;           /* its place among its prefix's: the round it is in */
    const uint8_t *raw;    /* its trigger's bytes, when known */
    size_t raw_len;
} cand;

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
    size_t *byid;          /* engine blob id -> armed index + 1, 0 none */
    size_t nbyid;
    size_t *run;           /* the running records, ascending (some may have stopped since the last compaction) */
    size_t nrun, cap_run;
    size_t running;        /* records running */
    size_t *zero;          /* armed blobs whose last running ladder stopped: to unpin */
    size_t nzero, cap_zero;
    size_t *chg;           /* records stopped, or made stopped, since the last drain */
    size_t nchg, cap_chg;
    gz_tw_map sessions;    /* session key -> number */
    size_t nsess;
    size_t *sess_pfx;      /* per session number: its prefix's number */
    uint64_t *sess_stamp;  /* per session number: when it last got a place (see stamp) */
    size_t cap_sess;
    gz_tw_map prefixes;    /* network prefix -> number */
    size_t npfx;
    uint64_t *pfx_stamp;   /* per prefix number: when it last got a place */
    size_t cap_pfx;
    uint64_t stamp;        /* a counter: each place given, and each session or prefix first seen, takes the next */
    uint32_t used_tip;     /* the tip the `used` places were given at */
    size_t used;           /* places given at used_tip: the cap is per block (rev381e M-1) */
    cand *c;
    size_t cap_c;
    size_t *touched;       /* the release's scratch */
    size_t cap_touched;
    uint64_t rpass;        /* releases so far */
};

static void push(size_t **v, size_t *n, size_t *cap, size_t x)
{
    if (*n == *cap) {
        size_t nc = *cap ? *cap * 2 : 64;
        size_t *nv = realloc(*v, nc * sizeof *nv);
        if (!nv) abort();
        *v = nv;
        *cap = nc;
    }
    (*v)[(*n)++] = x;
}

gz_tw_sched *gz_tw_sched_new(uint32_t bury_depth, uint64_t incr_sat_per_kvb)
{
    gz_tw_sched *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    if (gz_tw_map_init(&s->sessions, 32)) {
        free(s);
        return NULL;
    }
    if (gz_tw_map_init(&s->prefixes, 16)) {
        gz_tw_map_free(&s->sessions);
        free(s);
        return NULL;
    }
    s->used_tip = GZ_TW_HEIGHT_NONE;
    s->bury = bury_depth ? bury_depth : 1;
    s->incr = incr_sat_per_kvb;
    s->cap = GZ_TW_TICK_CAP;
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
    free(s->byid);
    free(s->run);
    free(s->zero);
    free(s->chg);
    free(s->c);
    free(s->touched);
    gz_tw_map_free(&s->sessions);
    gz_tw_map_free(&s->prefixes);
    free(s->sess_pfx);
    free(s->sess_stamp);
    free(s->pfx_stamp);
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
    s->a[ai].nrec++;
    return x;
}

/* A running ladder stops, once: counted, logged, and its blob listed for the
 * release when it was the blob's last. */
static void stop_rec(gz_tw_sched *s, rt *x, uint8_t code)
{
    armed *a = &s->a[x->armed];
    if (x->stop != GZ_TW_RUNNING || code == GZ_TW_RUNNING) return;
    x->stop = code;
    s->running--;
    if (--a->nrun == 0) push(&s->zero, &s->nzero, &s->cap_zero, x->armed);
    push(&s->chg, &s->nchg, &s->cap_chg, (size_t)(x - s->r));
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

/* O(1): the engine's blob id is the index (review P-a: a scan of every armed blob made arming quadratic). */
static int already(const gz_tw_sched *s, const uint8_t session[32], uint64_t blob_id)
{
    if (blob_id >= s->nbyid || !s->byid[blob_id]) return 0;
    return memcmp(s->a[s->byid[blob_id] - 1].session, session, 32) == 0;
}

static void note_id(gz_tw_sched *s, uint64_t blob_id, size_t ai)
{
    if (blob_id >= s->nbyid) {
        size_t nn = s->nbyid ? s->nbyid : 64;
        size_t *nb;
        while (nn <= blob_id) nn *= 2;
        nb = realloc(s->byid, nn * sizeof *nb);
        if (!nb) abort();
        memset(nb + s->nbyid, 0, (nn - s->nbyid) * sizeof *nb);
        s->byid = nb;
        s->nbyid = nn;
    }
    s->byid[blob_id] = ai + 1;
}

/* A prefix first seen, or a session, comes after every one seen before it
 * in its round's order (least recently served first), so none waits behind
 * a newcomer. */
static size_t prefix_no(gz_tw_sched *s, const uint8_t prefix[16])
{
    int64_t v = gz_tw_map_get(&s->prefixes, prefix);
    if (v >= 0) return (size_t)v;
    if (s->npfx == s->cap_pfx) {
        size_t nc = s->cap_pfx ? s->cap_pfx * 2 : 64;
        uint64_t *n = realloc(s->pfx_stamp, nc * sizeof *n);
        if (!n) abort();
        s->pfx_stamp = n;
        s->cap_pfx = nc;
    }
    if (gz_tw_map_put(&s->prefixes, prefix, (int64_t)s->npfx)) abort();
    s->pfx_stamp[s->npfx] = ++s->stamp;
    return s->npfx++;
}

/* The session's number; its prefix is the one it was first armed under (a
 * session's prefix is fixed when it opens). */
static size_t session_no(gz_tw_sched *s, const uint8_t session[32], const uint8_t prefix[16])
{
    int64_t v = gz_tw_map_get(&s->sessions, session);
    if (v >= 0) return (size_t)v;
    if (s->nsess == s->cap_sess) {
        size_t nc = s->cap_sess ? s->cap_sess * 2 : 64;
        size_t *np = realloc(s->sess_pfx, nc * sizeof *np);
        uint64_t *ns;
        if (!np) abort();
        s->sess_pfx = np;
        ns = realloc(s->sess_stamp, nc * sizeof *ns);
        if (!ns) abort();
        s->sess_stamp = ns;
        s->cap_sess = nc;
    }
    if (gz_tw_map_put(&s->sessions, session, (int64_t)s->nsess)) abort();
    s->sess_pfx[s->nsess] = prefix_no(s, prefix);
    s->sess_stamp[s->nsess] = ++s->stamp;
    return s->nsess++;
}

static void arm_one(void *vctx, const uint8_t session[32], uint64_t blob_id, const uint8_t *blob, size_t len)
{
    arm_ctx *c = vctx;
    gz_tw_sched *s = c->s;
    armed *a;
    gz_tw_parsed *p;
    gz_tw_parse_status ps;
    size_t ai, i;
    uint8_t *pt, pfx[16];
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
    memset(a, 0, sizeof *a);
    memcpy(a->session, session, 32);
    a->blob_id = blob_id;
    a->pinned = 0;
    a->since = GZ_TW_HEIGHT_NONE;
    a->last = GZ_TW_HEIGHT_NONE;   /* held until a tick says otherwise */
    a->pass = 0;
    a->r0 = s->nr;
    if (gz_tw_engine_blob_prefix(c->e, blob_id, pfx)) memset(pfx, 0, sizeof pfx);
    a->sess = session_no(s, session, pfx);
    note_id(s, blob_id, ai);
    memcpy(a->trigger, c->T->txid, 32);
    a->pt = pt;
    a->len = len - GZ_TW_TAG_LEN;
    p = malloc(sizeof *p);
    if (!p) abort();
    ps = gz_tw_blob_parse(a->pt, a->len, p);
    a->sbd = p->header.send_by_delta < GZ_TW_PIN_SBD_CAP ? p->header.send_by_delta : GZ_TW_PIN_SBD_CAP;
    a->sbd_raw = p->header.send_by_delta;
    if (ps == GZ_TW_PARSE_NO_HEADER || ps == GZ_TW_PARSE_TOO_MANY) {
        /* the whole blob is a bad_record: nothing from it is ever sent */
        rt *x = new_rt(s, ai, 0xffff);
        x->stop = GZ_TW_STOP_BAD_RECORD;
        x->check = GZ_TW_CHECK_EMPTY;
        push(&s->chg, &s->nchg, &s->cap_chg, s->nr - 1);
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
            push(&s->chg, &s->nchg, &s->cap_chg, s->nr - 1);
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
                push(&s->chg, &s->nchg, &s->cap_chg, s->nr - 1);
                continue;
            }
            x->pair = s->nr - 2;   /* the record before it, of this blob */
            ck = gz_tw_check_structure(&x->l, c->T->txid);
        } else
            ck = gz_tw_check_ladder(&x->l, c->T, s->incr);
        x->check = (uint8_t)ck;
        if (ck != GZ_TW_CHECK_OK) {
            x->stop = GZ_TW_STOP_BAD_RECORD;
            push(&s->chg, &s->nchg, &s->cap_chg, s->nr - 1);
            continue;
        }
        x->fee_checked = x->l.target != GZ_TW_TARGET_SECOND;
        index_rungs(x);
        c->added++;
        running = 1;
        s->a[ai].nrun++;
        s->running++;
        push(&s->run, &s->nrun, &s->cap_run, s->nr - 1);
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

/* True when txid is the HTLC transaction a target-2 ladder of the same blob
 * names: among the blob's own records (at most 49), not every record. */
static int is_second_stage(const gz_tw_sched *s, const rt *x, const uint8_t txid[32])
{
    const armed *a = &s->a[x->armed];
    size_t i;
    for (i = a->r0; i < a->r0 + a->nrec; i++) {
        const rt *y = &s->r[i];
        if (y->l.target == GZ_TW_TARGET_SECOND && y->stop != GZ_TW_STOP_BAD_RECORD &&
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

/* Drops the stopped records from the running list, in order. */
static void compact_run(gz_tw_sched *s)
{
    size_t j, k = 0;
    for (j = 0; j < s->nrun; j++)
        if (s->r[s->run[j]].stop == GZ_TW_RUNNING) s->run[k++] = s->run[j];
    s->nrun = k;
}

/* A second stage whose payment output was taken otherwise can no longer appear: it stops with its pair. */
static int pair_stop(gz_tw_sched *s, rt *x)
{
    if (x->l.target == GZ_TW_TARGET_SECOND) {
        const rt *y = &s->r[x->pair];
        if (y->stop != GZ_TW_RUNNING && y->stop != GZ_TW_STOP_SECOND_STAGE && y->stop != GZ_TW_STOP_BAD_RECORD) {
            stop_rec(s, x, y->stop);
            return 1;
        }
    }
    return 0;
}

/* The order of one session's own ladders at a tick (11): a confirmed trigger
 * before one in the mempool, then the send-by date (c or s + send_by_delta;
 * for a trigger in the mempool the earliest it can get, the next block's),
 * then a draw from the seed. It orders nothing across sessions: a stranger
 * picks its dates and its triggers (rev381e, rev381f H-1). */
static uint64_t order_key(const gz_tw_sched *s, const rt *x, uint32_t trig, uint32_t tip, uint64_t seed, size_t i)
{
    uint64_t by, cls = 0, st = seed ^ ((uint64_t)i * 0xd6e8feb86659fd93ull);
    if (confirmed(trig)) {
        by = (uint64_t)trig + s->a[x->armed].sbd_raw;
    } else {
        cls = 1;
        by = (uint64_t)tip + 1 + s->a[x->armed].sbd_raw;
    }
    if (by > 0xffffffffu) by = 0xffffffffu;
    return cls << 63 | by << 24 | (mix(&st) & 0xffffffu);
}

/* A session's ladders together, in the session's own order. */
static int by_session(const void *pa, const void *pb)
{
    const cand *a = pa, *b = pb;
    if (a->sess != b->sess) return a->sess < b->sess ? -1 : 1;
    return a->key < b->key ? -1 : a->key > b->key;
}

/* A prefix's ladders together, in the order its places go: one per session
 * in each round, the session served least recently first (no two sessions
 * share a stamp). */
static int by_prefix_round(const void *pa, const void *pb)
{
    const cand *a = pa, *b = pb;
    if (a->pfx != b->pfx) return a->pfx < b->pfx ? -1 : 1;
    if (a->ks != b->ks) return a->ks < b->ks ? -1 : 1;
    return a->ss < b->ss ? -1 : a->ss > b->ss;
}

static int by_record(const void *pa, const void *pb)
{
    const cand *a = pa, *b = pb;
    return a->rec < b->rec ? -1 : a->rec > b->rec;
}

/* The order the cap's places go in: one per prefix in each round, the
 * prefix served least recently first (no two prefixes share a stamp). */
static int cand_less(const cand *a, const cand *b)
{
    if (a->rank != b->rank) return a->rank < b->rank;
    return a->ps < b->ps;
}

static int by_round(const void *pa, const void *pb)
{
    const cand *a = pa, *b = pb;
    return cand_less(a, b) ? -1 : cand_less(b, a);
}

/* Puts the k least of v[0..n) (cand_less) first, in expected O(n). */
static void select_first(cand *v, size_t n, size_t k)
{
    size_t lo = 0, hi = n;
    while (hi - lo > 1) {
        cand pv = v[lo + (hi - lo) / 2], t;
        size_t i = lo, lt = lo, gt = hi;
        while (i < gt) {
            if (cand_less(&v[i], &pv)) {
                t = v[lt];
                v[lt++] = v[i];
                v[i++] = t;
            } else if (cand_less(&pv, &v[i])) {
                t = v[--gt];
                v[gt] = v[i];
                v[i] = t;
            } else {
                i++;
            }
        }
        if (k < lt) hi = lt;
        else if (k > gt) lo = gt;
        else return;
    }
}

size_t gz_tw_sched_tick(gz_tw_sched *s, uint32_t tip, const gz_tw_chain_ops *ops, void *ctx, uint64_t seed,
                        const gz_tw_send **sends)
{
    size_t i, j, nc = 0, m, n_first = 0, n_rest = 0, n, avail;
    gz_tw_send *first, *rest;
    compact_run(s);
    /* the cap is per block (rev381e M-1): a tick between blocks gets what the block's ticks left */
    if (s->used_tip != tip) {
        s->used_tip = tip;
        s->used = 0;
    }
    avail = s->used < s->cap ? s->cap - s->used : 0;
    if (s->cap_c < s->nrun) {
        free(s->c);
        s->cap_c = s->nrun;
        s->c = malloc(s->cap_c * sizeof *s->c);
        if (!s->c) abort();
    }
    s->tip = tip;
    s->ticked = 1;
    s->pass++;
    /* every running ladder: its heights and bounds, every block (E5) */
    for (j = 0; j < s->nrun; j++) {
        rt *x = &s->r[s->run[j]];
        const uint8_t *raw = NULL;
        size_t raw_len = 0;
        uint32_t trig;
        if (x->stop != GZ_TW_RUNNING) continue;
        if (pair_stop(s, x)) continue;
        trig = ops->tx_height(ctx, x->l.target == GZ_TW_TARGET_SECOND ? x->l.spent_txid : s->a[x->armed].trigger,
                              &raw, &raw_len);
        x->trigger_height = trig;
        blob_bound(s, &s->a[x->armed], ops, ctx, tip);
        bound(s, x, trig, ops, ctx, tip);
        if (trig == GZ_TW_HEIGHT_NONE) continue;   /* never a rung before its trigger is seen */
        s->c[nc].key = order_key(s, x, trig, tip, seed, s->run[j]);
        s->c[nc].rec = s->run[j];
        s->c[nc].sess = s->a[x->armed].sess;
        s->c[nc].pfx = s->sess_pfx[s->c[nc].sess];
        s->c[nc].raw = raw;
        s->c[nc].raw_len = raw_len;
        nc++;
    }
    /* more than the places left: rounds by prefix, then by session within a prefix, the least recently
       served first (11, "The work per block") */
    m = nc;
    if (nc > avail) {
        if (avail) {
            qsort(s->c, nc, sizeof *s->c, by_session);
            for (i = 0; i < nc; i++) {   /* its place among its session's */
                s->c[i].ks = (i > 0 && s->c[i].sess == s->c[i - 1].sess) ? s->c[i - 1].ks + 1 : 0;
                s->c[i].ss = s->sess_stamp[s->c[i].sess];
            }
            qsort(s->c, nc, sizeof *s->c, by_prefix_round);
            for (i = 0; i < nc; i++) {   /* its place among its prefix's */
                s->c[i].rank = (i > 0 && s->c[i].pfx == s->c[i - 1].pfx) ? s->c[i - 1].rank + 1 : 0;
                s->c[i].ps = s->pfx_stamp[s->c[i].pfx];
            }
            select_first(s->c, nc, avail);
            /* those served go after every one left waiting, in the order they were served */
            qsort(s->c, avail, sizeof *s->c, by_round);
            for (i = 0; i < avail; i++) {
                s->pfx_stamp[s->c[i].pfx] = ++s->stamp;
                s->sess_stamp[s->c[i].sess] = ++s->stamp;
            }
        }
        m = avail;
    }
    s->used += m;
    /* in record order, so a payment ladder is looked at before its second stage */
    if (m > 1) qsort(s->c, m, sizeof *s->c, by_record);   /* none: s->c may be NULL */
    if (s->cap_sends < m * 2 + 1) {
        free(s->sends);
        s->cap_sends = m * 2 + 1;
        s->sends = malloc(s->cap_sends * sizeof *s->sends);
        if (!s->sends) abort();
    }
    first = s->sends;
    rest = s->sends + m;
    for (j = 0; j < m; j++) {
        rt *x = &s->r[s->c[j].rec];
        const uint8_t *raw = s->c[j].raw, *sraw = NULL;
        size_t raw_len = s->c[j].raw_len, sraw_len = 0;
        uint8_t sp[32];
        uint32_t trig = x->trigger_height, sh;
        int want;
        gz_tw_send *out;
        if (x->stop != GZ_TW_RUNNING || pair_stop(s, x)) continue;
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
                stop_rec(s, x, GZ_TW_STOP_BAD_RECORD);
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
                    uint8_t code;
                    if (ours) code = GZ_TW_STOP_DONE;
                    else if (x->l.target == GZ_TW_TARGET_PAYMENT && is_second_stage(s, x, sp))
                        code = GZ_TW_STOP_SECOND_STAGE;
                    else if (pays_payout(x, sraw, sraw_len)) code = GZ_TW_STOP_MEMBER;
                    else code = GZ_TW_STOP_OTHER;
                    stop_rec(s, x, code);
                    /* its second stage, right after it, stops with it unless the HTLC transaction took it */
                    if (s->c[j].rec + 1 < s->nr && s->r[s->c[j].rec + 1].pair == s->c[j].rec &&
                        s->r[s->c[j].rec + 1].armed == x->armed && s->r[s->c[j].rec + 1].stop == GZ_TW_RUNNING)
                        pair_stop(s, &s->r[s->c[j].rec + 1]);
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

/* Linear in the running ladders and the blobs to release (review rev381a M2, M4). */
size_t gz_tw_sched_release(gz_tw_sched *s, gz_tw_engine *e)
{
    size_t j, k, nt = 0, n = 0, keep = 0;
    if (!s->na) return 0;
    compact_run(s);
    s->rpass++;
    if (s->cap_touched < s->nrun) {
        free(s->touched);
        s->cap_touched = s->nrun;
        s->touched = malloc(s->cap_touched * sizeof *s->touched);
        if (!s->touched) abort();
    }
    for (j = 0; j < s->nrun; j++) {
        const rt *x = &s->r[s->run[j]];
        armed *a = &s->a[x->armed];
        if (a->mark != s->rpass) {
            a->mark = s->rpass;
            a->held = 0;
            s->touched[nt++] = x->armed;
        }
        /* the pin's bound: held while any running ladder of it is, and the blob's own bound is not past (4.3) */
        if (!s->ticked || (x->hold_to >= s->tip && a->last >= s->tip)) a->held = 1;
    }
    for (k = 0; k < nt; k++) {
        armed *a = &s->a[s->touched[k]];
        uint32_t ru;
        if (!a->held && (gz_tw_engine_retain(e, a->blob_id, &ru) != 0 || s->tip > ru)) {
            /* past retain_until and the bound: its ladders lapse, nothing more is sent (one pass over its own
               records, review rev381a M2) */
            size_t q;
            for (q = a->r0; q < a->r0 + a->nrec; q++)
                if (s->r[q].stop == GZ_TW_RUNNING) stop_rec(s, &s->r[q], GZ_TW_STOP_LAPSED);
        }
    }
    for (k = 0; k < s->nzero; k++) {
        armed *a = &s->a[s->zero[k]];
        uint32_t ru;
        if (!a->pinned || a->nrun) continue;
        if (gz_tw_engine_pin(e, a->blob_id, 0) == 0) {
            a->pinned = 0;
            n++;
        } else if (gz_tw_engine_retain(e, a->blob_id, &ru) != 0) {
            a->pinned = 0;   /* gone (deleted): nothing to unpin */
        } else {
            s->zero[keep++] = s->zero[k];   /* the pin could not be undone: tried again at the next release */
        }
    }
    s->nzero = keep;
    return n;
}

int gz_tw_sched_holds(const gz_tw_sched *s, uint64_t blob_id)
{
    if (blob_id >= s->nbyid || !s->byid[blob_id]) return 0;
    return s->a[s->byid[blob_id] - 1].pinned;
}

int gz_tw_sched_busy(const gz_tw_sched *s)
{
    return s->running != 0;
}

void gz_tw_sched_drain_stops(gz_tw_sched *s, void (*fn)(void *ctx, size_t record), void *ctx)
{
    size_t k;
    for (k = 0; k < s->nchg; k++)
        if (fn) fn(ctx, s->chg[k]);
    s->nchg = 0;
}
