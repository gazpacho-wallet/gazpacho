/* SL2-B7: a channel's state blobs, backup blobs and folder copy
 * (spec/channel.md 11; spec/watchtower.md 2.1, 2.2, 2.4, 2.4.1, 7.2;
 * spec/exit.md CH-19, CH-20; DESIGN-2-BUILD JR-1; gazpacho/tower_chan.h).
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * The channel runs in the simulator under the ladder profile; every
 * revocation the member saves (S3) becomes a state blob, a backup blob and a
 * folder copy item, and the factory's payouts_held (a real design-2 tree's,
 * its signatures stand-ins) the factory blob. The outcomes asserted:
 *
 *   1. a tower's engine, holding the fullest state's blob in a session of
 *      state_blob_size and armed with the revoked commitment's bytes, sends
 *      at each block exactly the member's signed rung its lock allows, and
 *      over the run every rung the member signed, target 2's once the HTLC
 *      transaction confirms; every state blob has one size, whatever was in
 *      flight; a blob opens only under its own trigger, and a changed byte
 *      is refused; no plaintext holds the host's revealed secret or the
 *      backup root;
 *   2. the backup blob a tower keeps gives back the CH-19 record: the fixed
 *      fields and every (n, secret) the tower had not acknowledged;
 *   3. a member restored from the seed's backup root and the folder's files
 *      alone (the folder's id derived, nothing of it in the folder) holds
 *      what it can spend: the payouts and the leaf transaction byte for
 *      byte, every penalty of every revoked state byte for byte (and the
 *      exact state blob a tower holds can be rebuilt from them), a complete
 *      record; every item has one size; the folder counts (gz_chc_ack)
 *      through the last state, and stops counting at a state whose item is
 *      lost, without the payouts, or with its factory blob above a gap a
 *      seed-only restore stops at (and counts again once backfilled);
 *   4. the decoders refuse what they must. */
#include "gazpacho/channel_copy.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/tower.h"
#include "gazpacho/tower_chan.h"
#include "gazpacho/tower_member.h"
#include "gazpacho/tower_verify.h"
#include "gazpacho/tree_import.h"
#include "../tree/tree_test.h"
#include "sim_channel.h"
#include "tw_sg.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>


static secp256k1_context *ctx;
static sim_t S;

#define W_CH 144u
#define BLOB (9216u + 16u)
#define MAXR 24u

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0xb7;
    gz_ch_sha256(pre, 32, h);
}

/* ---- the run: revocations at 0 to 8 payments pending ---- */

static gz_che_record_t REC;
static gz_twm_secret_entry SEC[MAXR];     /* the record's entries, S3's (n, secret), in order */
static uint32_t NSEC;
static gz_chpf_entry_t *ENT;              /* the penalty-file entry of each revoked state, MAXR */
static uint32_t NENT;
static uint8_t FACTORY[32] = {0xfa, 0xc7};

static void entry_of(const sim_pf_t *pf, gz_chpf_entry_t *e)
{
    memset(e, 0, sizeof *e);
    memset(e->journal_file_id, 0x4a, 16);
    e->journal_offset = 4096u + pf->n;
    memcpy(e->funding_txid, REC.funding_txid, 32);
    e->funding_vout = REC.funding_vout;
    e->n = pf->n;
    memcpy(e->trigger, pf->txid, 32);
    e->n_pen = pf->count;
    memcpy(e->pen, pf->pen, sizeof e->pen);
}

static int run_channel(void)
{
    uint8_t pre[32], hs[32], p0[32];
    uint32_t i;
    int k;
    if (!sim_init(&S, ctx, 1, 1) || !sim_open(&S)) return 0;
    hash_of(pre, hs, 1);
    if (sim_call_add(&S, &S.host, 400000, hs, 700) != GZ_CHE_OK || sim_sync(&S) != 0) return 0;
    if (sim_call_fulfill(&S, &S.member, 0, pre) != GZ_CHE_OK || sim_sync(&S) != 0) return 0;
    /* two small payments in flight: their target-2 ladders keep 2 and 3 rungs
     * (the half-value cut keeps 20 sat/vB from 4,440 sat, 50 from 11,100) */
    hash_of(pre, hs, 2);
    if (sim_call_add(&S, &S.host, 5000, hs, 701) != GZ_CHE_OK) return 0;
    memcpy(p0, pre, 32);
    hash_of(pre, hs, 3);
    if (sim_call_add(&S, &S.host, 12000, hs, 702) != GZ_CHE_OK || sim_sync(&S) != 0) return 0;
    if (sim_call_fulfill(&S, &S.member, 1, p0) != GZ_CHE_OK || sim_call_fulfill(&S, &S.member, 2, pre) != GZ_CHE_OK ||
        sim_sync(&S) != 0)
        return 0;
    for (k = 0; k < 4; k++) {
        hash_of(pre, hs, 10 + k);
        if (k == 0) memcpy(p0, pre, 32);
        if (sim_call_add(&S, &S.host, 50000, hs, 720 + (uint32_t)k) != GZ_CHE_OK) return 0;
        hash_of(pre, hs, 20 + k);
        if (sim_call_add(&S, &S.member, 45000, hs, 740 + (uint32_t)k) != GZ_CHE_OK) return 0;
        if (sim_sync(&S) != 0) return 0;
    }
    if (sim_call_fulfill(&S, &S.member, 3, p0) != GZ_CHE_OK || sim_sync(&S) != 0) return 0;
    gz_che_record(S.member.e, &REC);
    for (i = 0; i < S.member.n_saves && NSEC < MAXR; i++)
        if (S.member.saves[i].records & GZ_CHE_REC_S3) {
            SEC[NSEC].number = S.member.saves[i].s3_n;
            memcpy(SEC[NSEC].secret, S.member.saves[i].s3_secret, 32);
            NSEC++;
        }
    for (i = 0; i < S.member.n_pf && NENT < MAXR; i++) entry_of(&S.member.pf[i], &ENT[NENT++]);
    return NSEC >= 4 && NSEC == NENT;
}

static void the_run(void)
{
    uint32_t i, k, full = 0, empty = 0, short2 = 0, short3 = 0;
    CHECK(run_channel());
    /* the record's entries are 0 .. revoked_high in order, one per penalty-file entry */
    for (i = 0; i < NSEC; i++) {
        CHECK(SEC[i].number == i && ENT[i].n == i);
        if (ENT[i].n_pen == GZ_CH_MAX_PENALTY) full++;
        if (ENT[i].n_pen == GZ_CH_LADDER_RUNGS) empty++;
        {
            /* 2.2's canonical order is the penalty file's: payments in output order */
            long last = -1;
            for (k = 0; k < ENT[i].n_pen; k++)
                if (ENT[i].pen[k].target == 1) {
                    CHECK((long)ENT[i].pen[k].prev_vout > last);
                    last = (long)ENT[i].pen[k].prev_vout;
                }
        }
        for (k = 0; k + 1 < ENT[i].n_pen; k++)
            if (ENT[i].pen[k].target == 2 && (k == 0 || ENT[i].pen[k - 1].target != 2 || ENT[i].pen[k - 1].htlc != ENT[i].pen[k].htlc)) {
                uint32_t r = 0;
                while (k + r < ENT[i].n_pen && ENT[i].pen[k + r].target == 2 && ENT[i].pen[k + r].htlc == ENT[i].pen[k].htlc) r++;
                short2 += r == 2;
                short3 += r == 3;
            }
    }
    CHECK(REC.revoked_high == NSEC - 1u && REC.to_self_delay == W_CH && REC.use_revocation_leaf == 1);
    CHECK(full >= 1 && empty >= 1);   /* the run holds the fullest state and one with nothing in flight */
    CHECK(NENT >= 11);                 /* enough states for nine lost writes in a row */
    printf("the run: %u revoked host states\n", (unsigned)NENT);
    CHECK(short2 >= 1 && short3 >= 1); /* and ladders the half-value cut shortened, whose locks differ */
}

/* ---- 1. state blobs ---- */

static int has(const uint8_t *hay, size_t n, const uint8_t *needle, size_t m)
{
    size_t i;
    for (i = 0; i + m <= n; i++)
        if (memcmp(hay + i, needle, m) == 0) return 1;
    return 0;
}

static void state_blobs(void)
{
    static uint8_t blob[MAXR][BLOB], pt[BLOB], other[BLOB];
    static gz_tw_parsed parsed;
    static gz_chpf_entry_t bad;
    uint8_t loc[16], root[32];
    size_t len[MAXR], i;
    gz_tw_header h;
    memset(root, 0x52, 32);
    CHECK(gz_twc_header(W_CH, &h) == 0 && h.version == 1 && h.send_by_delta == W_CH - 23u && h.rush == 3);
    CHECK(gz_twc_header(28, &h) != 0 && gz_twc_header(29, &h) == 0);
    for (i = 0; i < NENT; i++) {
        const gz_chpf_entry_t *e = &ENT[i];
        uint32_t r = 0, l, k;
        len[i] = 0;
        CHECK(gz_twc_state_seal(e, W_CH, loc, blob[i], &len[i]) == 0);
        /* one size for every state: the tower cannot tell what was in flight */
        CHECK(len[i] == BLOB);
        CHECK(memcmp(loc, e->trigger, 16) == 0);
        /* the tower, once T is on the chain, opens it ... */
        CHECK(gz_tw_state_open(e->trigger, blob[i], len[i], pt) == 0);
        CHECK(gz_tw_blob_parse(pt, BLOB - 16u, &parsed) == GZ_TW_PARSE_OK);
        CHECK(parsed.header.send_by_delta == W_CH - 23u && parsed.header.rush == 3);
        /* ... and publishes every rung the member signed, byte for byte, in its order */
        for (l = 0; l < parsed.n_ladders; l++) {
            CHECK(parsed.ladder_ok[l]);
            CHECK(gz_tw_check_structure(&parsed.ladder[l], e->trigger) == GZ_TW_CHECK_OK);
            CHECK(gz_tw_check_fees(&parsed.ladder[l], e->pen[r].in_value, 1000) == GZ_TW_CHECK_OK);
            for (k = 0; k < parsed.ladder[l].n_rungs && r < e->n_pen; k++, r++) {
                const gz_ch_penalty_signed_t *p = &e->pen[r];
                CHECK(parsed.ladder[l].target == p->target);
                CHECK(memcmp(parsed.ladder[l].spent_txid, p->prev_txid, 32) == 0);
                CHECK(parsed.ladder[l].spent_vout == p->prev_vout);
                CHECK(parsed.ladder[l].rung_len[k] == p->len && memcmp(parsed.ladder[l].rung[k], p->raw, p->len) == 0);
            }
        }
        CHECK(r == e->n_pen);
        /* nothing it should not learn: not the host's revealed secret, not the backup root */
        CHECK(!has(pt, BLOB - 16u, SEC[i].secret, 32) && !has(pt, BLOB - 16u, root, 32));
        /* the member's check (watchtower.md 6): the blob is the penalty file's, rebuilt */
        CHECK(gz_twc_state_same(e, W_CH, blob[i], len[i]) == 1);
    }
    /* a blob opens under its own trigger only */
    CHECK(gz_tw_state_open(ENT[1].trigger, blob[0], len[0], pt) != 0);
    CHECK(gz_twc_state_same(&ENT[1], W_CH, blob[0], len[0]) == 0);
    /* integrity: one byte changed anywhere is refused, and is not the member's blob */
    memcpy(other, blob[0], BLOB);
    other[777] ^= 1;
    CHECK(gz_tw_state_open(ENT[0].trigger, other, BLOB, pt) != 0);
    CHECK(gz_twc_state_same(&ENT[0], W_CH, other, BLOB) == 0);
    CHECK(gz_twc_state_same(&ENT[0], W_CH, blob[0], BLOB - 1u) == 0);
    memcpy(other, blob[0], BLOB);
    other[BLOB - 1u] ^= 1;   /* the tag's last byte */
    CHECK(gz_twc_state_same(&ENT[0], W_CH, other, BLOB) == 0);
    /* deterministic: a resend is byte-identical (2.1) */
    CHECK(gz_twc_state_seal(&ENT[0], W_CH, loc, other, &len[0]) == 0 && memcmp(other, blob[0], BLOB) == 0);
    /* refused: a header that does not match the rungs' locks, a short W */
    CHECK(gz_twc_state_seal(&ENT[NENT - 1], W_CH + 1u, loc, other, &len[0]) != 0);
    CHECK(gz_twc_state_seal(&ENT[NENT - 1], 28, loc, other, &len[0]) != 0);
    CHECK(gz_twc_state_build(&ENT[0], W_CH - 1u, pt) != 0);
    /* refused: a rung of target 0 that spends another transaction than the trigger */
    bad = ENT[NENT - 1];
    bad.trigger[0] ^= 1;
    CHECK(gz_twc_state_build(&bad, W_CH, pt) != 0);
    /* refused: not the profile's shape (target 0 not first) */
    bad = ENT[NENT - 1];
    bad.pen[0] = ENT[NENT - 1].pen[4];
    CHECK(gz_twc_state_build(&bad, W_CH, pt) != 0);
    bad = ENT[0];
    bad.n_pen = 0;
    CHECK(gz_twc_state_build(&bad, W_CH, pt) != 0);
    /* refused: a ladder whose rungs disagree on the value they spend (the bytes unchanged) */
    bad = ENT[NENT - 1];
    bad.pen[1].in_value++;
    bad.pen[1].fee++;
    CHECK(gz_twc_state_build(&bad, W_CH, pt) != 0);
    /* refused: a ladder that names another output than its rungs spend */
    bad = ENT[NENT - 1];
    for (i = 0; i < GZ_CH_LADDER_RUNGS; i++) bad.pen[i].prev_vout ^= 1;
    CHECK(gz_twc_state_build(&bad, W_CH, pt) != 0);
    CHECK(gz_twc_state_build(&ENT[NENT - 1], W_CH, pt) == 0);   /* the control */
    /* a shape gz_ch_ladders_ok accepts: two payments' target-1 ladders side
     * by side, no target-2 ladder between them; each is its own ladder */
    {
        uint32_t n1 = 0, at = GZ_CH_LADDER_RUNGS;
        bad = ENT[NENT - 1];
        bad.n_pen = GZ_CH_LADDER_RUNGS;
        for (i = 0; i < ENT[NENT - 1].n_pen && n1 < 2; i++)
            if (ENT[NENT - 1].pen[i].target == 1) bad.pen[at++] = ENT[NENT - 1].pen[i], n1++;
        bad.n_pen = at;
        CHECK(n1 == 2 && gz_ch_ladders_ok(bad.pen, bad.n_pen));
        CHECK(gz_twc_state_build(&bad, W_CH, pt) == 0);
        CHECK(gz_tw_blob_parse(pt, BLOB - 16u, &parsed) == GZ_TW_PARSE_OK && parsed.n_ladders == 3);
    }
}

/* ---- 1b. the tower's own path: store, arm, and send through every lock ---- */

typedef struct {
    uint8_t txid[32];
    uint32_t height;
    const uint8_t *raw;
    size_t len;
} e2e_tx_t;
typedef struct {
    e2e_tx_t tx[1 + GZ_CH_MAX_HTLC];
    size_t ntx;
    e2e_tx_t sp[GZ_CH_MAX_HTLC];   /* sp[x].txid spends T:sp_vout[x] */
    uint32_t sp_vout[GZ_CH_MAX_HTLC];
    size_t nsp;
    uint8_t T[32];
} e2e_chain_t;

static uint32_t e2e_tx(void *c, const uint8_t txid[32], const uint8_t **raw, size_t *len)
{
    e2e_chain_t *ch = c;
    size_t i;
    for (i = 0; i < ch->ntx; i++)
        if (memcmp(ch->tx[i].txid, txid, 32) == 0) {
            *raw = ch->tx[i].raw;
            *len = ch->tx[i].len;
            return ch->tx[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

static uint32_t e2e_sp(void *c, const uint8_t txid[32], uint32_t vout, uint8_t by[32], const uint8_t **raw, size_t *len)
{
    e2e_chain_t *ch = c;
    size_t i;
    for (i = 0; i < ch->nsp; i++)
        if (memcmp(txid, ch->T, 32) == 0 && ch->sp_vout[i] == vout) {
            memcpy(by, ch->sp[i].txid, 32);
            *raw = ch->sp[i].raw;
            *len = ch->sp[i].len;
            return ch->sp[i].height;
        }
    return GZ_TW_HEIGHT_NONE;
}

/* The rung of e the tower sent, its ladder's first index, and its lock. */
static long e2e_find(const gz_chpf_entry_t *e, const gz_tw_send *s, uint32_t *l0, long *lock)
{
    uint32_t r;
    for (r = 0; r < e->n_pen; r++)
        if (e->pen[r].len == s->tx_len && memcmp(e->pen[r].raw, s->tx, s->tx_len) == 0) {
            gz_tw_tx t;
            *l0 = r;
            while (*l0 > 0 && e->pen[*l0 - 1].target == e->pen[r].target && e->pen[*l0 - 1].htlc == e->pen[r].htlc) (*l0)--;
            *lock = -1;
            if (gz_tw_tx_parse(s->tx, s->tx_len, &t) == 0) {
                *lock = t.n_in == 1 ? gz_tw_seq_blocks(t.in[0].sequence, t.version) : -1;
                gz_tw_tx_free(&t);
            }
            return (long)r;
        }
    return -1;
}

/* The T-1 shadow (tower piece T-1, gazpacho/tower_verify.h): every rung the
 * tower sends is valid for its target's class by the rung verifier, against
 * the spent output as the chain holds it (T's output, or output 0 of the
 * host's HTLC transaction), with the delay, fee and txid the member signed.
 * Assert-only: the tower's send path does not call the verifier. */
static size_t SHADOW_VALID;
static void e2e_shadow(const gz_chpf_entry_t *e, long r, const gz_tw_send *s, const gz_ch_commit_t *cn,
                       const gz_ch_htlc_tx_t *ht, uint32_t nh)
{
    const gz_ch_penalty_signed_t *p = &e->pen[r];
    const gz_ch_out_t *o = NULL;
    gz_twv_input in;
    gz_twv_facts f;
    gz_tw_tx t;
    uint32_t x;
    if (p->target == 2) {
        for (x = 0; x < nh; x++)
            if (memcmp(ht[x].txid, p->prev_txid, 32) == 0) o = &ht[x].tx.out[0];
    } else if (memcmp(p->prev_txid, cn->txid, 32) == 0 && p->prev_vout < cn->tx.n_out) {
        o = &cn->tx.out[p->prev_vout];
    }
    CHECK(o != NULL);
    if (!o) return;
    memset(&in, 0, sizeof in);
    in.rung = s->tx;
    in.rung_len = s->tx_len;
    in.cls = s->target;   /* targets 0, 1, 2 are the verifier's classes 0, 1, 2 */
    memcpy(in.prev_txid, p->prev_txid, 32);
    in.prev_vout = p->prev_vout;
    in.prev_amount = o->value;
    in.prev_spk = o->script;
    in.prev_spk_len = o->len;
    CHECK(gz_twv_verify(ctx, &in, &f, NULL) == GZ_TWV_VALID);
    CHECK(f.fee == p->fee && f.out_total == p->out_value && f.vsize == p->vsize && memcmp(f.txid, p->txid, 32) == 0);
    CHECK(f.path == (s->target == 0 ? GZ_TWV_PATH_REVOKE_LEAF : GZ_TWV_PATH_KEY));
    CHECK(gz_tw_tx_parse(s->tx, s->tx_len, &t) == 0);
    if (t.n_in == 1) CHECK((long)f.delay == gz_tw_seq_blocks(t.in[0].sequence, t.version));
    gz_tw_tx_free(&t);
    SHADOW_VALID++;
}

/* The rung the ladder starting at l0 is due at tip (trigger at trig): the
 * highest whose own lock has passed, read from the member's signed bytes. */
static uint32_t e2e_due(const gz_chpf_entry_t *e, uint32_t l0, uint32_t trig, uint32_t tip)
{
    uint32_t r = l0, want = 0;
    while (r < e->n_pen && e->pen[r].target == e->pen[l0].target && e->pen[r].htlc == e->pen[l0].htlc) {
        gz_tw_tx t;
        if (gz_tw_tx_parse(e->pen[r].raw, e->pen[r].len, &t) == 0) {
            long lk = gz_tw_seq_blocks(t.in[0].sequence, t.version);
            if (lk >= 0 && (uint64_t)trig + (uint64_t)lk <= (uint64_t)tip + 1u) want = r - l0;
            gz_tw_tx_free(&t);
        }
        r++;
    }
    return want;
}

static void tower_acts(void)
{
    static gz_ch_commit_t cn;
    static gz_ch_htlc_tx_t ht[GZ_CH_MAX_HTLC];
    static uint8_t traw[8192], hraw[GZ_CH_MAX_HTLC][2048], blob[BLOB];
    static uint8_t sent[GZ_CH_MAX_PENALTY];
    static e2e_chain_t ch;
    static const gz_tw_chain_ops ops = {e2e_tx, e2e_sp};
    uint8_t tsk[32], tkey[33], txo[32], msk[32], mpk[32], sig[64], h[32], loc[16], addr[16] = {0};
    const gz_chpf_entry_t *e = NULL;
    const sim_pf_t *pf = NULL;
    gz_tw_terms terms;
    gz_tw_engine *eng;
    gz_tw_sched *sch;
    const gz_tw_send *sends;
    size_t tlen = 0, len = 0, n, x, n_lad = 0, n_t01 = 0, n_t2 = 0;
    uint32_t i, nh = 0, tip, c = 200, top = 0, h2;
    for (i = 0; i < NENT; i++)
        if (ENT[i].n_pen == GZ_CH_MAX_PENALTY) e = &ENT[i], pf = &S.member.pf[i];
    CHECK(e && pf);
    if (!e || !pf) return;
    for (i = 0; i < e->n_pen; i++)
        if (i == 0 || e->pen[i].target != e->pen[i - 1].target || e->pen[i].htlc != e->pen[i - 1].htlc) {
            n_lad++;
            if (e->pen[i].target == 2) n_t2++;
            else n_t01++;
        }
    /* T, the revoked host commitment, and its HTLC transactions, as the chain holds them */
    CHECK(gz_ch_build_commitment(ctx, &pf->state, GZ_CH_SIDE_HOST, &cn) == GZ_CH_OK);
    CHECK(memcmp(cn.txid, e->trigger, 32) == 0);
    CHECK(gz_ch_tx_serialize(&cn.tx, 0, traw, sizeof traw, &tlen) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &pf->state, &cn, ht, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK);
    CHECK(nh == n_t2 && nh >= 1);
    memset(&ch, 0, sizeof ch);
    memcpy(ch.T, cn.txid, 32);
    for (x = 0; x < nh; x++) {
        CHECK(gz_ch_tx_serialize(&ht[x].tx, 0, hraw[x], sizeof hraw[x], &len) == GZ_CH_OK);
        memcpy(ch.sp[x].txid, ht[x].txid, 32);
        ch.sp[x].raw = hraw[x];
        ch.sp[x].len = len;
        ch.sp[x].height = GZ_TW_HEIGHT_NONE;
        ch.sp_vout[x] = ht[x].vout;
    }
    /* a tower; the member's session at state_blob_size; the fullest state's blob stored */
    memset(tsk, 0x71, 32);
    memset(msk, 0x6d, 32);
    CHECK(tws_pubkeys(tsk, txo, tkey) == 0 && tws_pubkeys(msk, mpk, NULL) == 0);
    memset(&terms, 0, sizeof terms);
    terms.network = 3;
    terms.max_blob = 131072;
    terms.max_blobs_per_session = 100;
    terms.max_retention = 10000;
    terms.storage_budget = 1ull << 30;
    terms.max_sessions_per_addr = 100;
    terms.max_sessions_per_prefix = 100;
    terms.empty_session_expiry = 144;
    eng = tws_engine_new(tsk, &terms, NULL, NULL);
    sch = gz_tw_sched_new(6, 1000);
    CHECK(eng && sch);
    if (!eng || !sch) return;
    gz_tw_engine_set_tip(eng, 10, NULL);
    tws_session(msk, tkey, mpk, gz_ch_state_blob_size(), sig);
    CHECK(gz_tw_session_open(eng, mpk, gz_ch_state_blob_size(), sig, addr, addr) == GZ_TW_OK);
    CHECK(gz_twc_state_seal(e, W_CH, loc, blob, &len) == 0);
    gz_tw_sha256(blob, len, h);
    tws_store(msk, loc, 1, 5000, h, sig);
    CHECK(gz_tw_store(eng, mpk, 1, loc, 5000, blob, len, sig, NULL) == GZ_TW_OK);
    /* armed with T's bytes: every ladder of the blob */
    CHECK(gz_tw_sched_arm(sch, eng, traw, tlen) == n_lad);
    /* T not yet seen: nothing */
    CHECK(gz_tw_sched_tick(sch, c - 1u, &ops, &ch, 1, &sends) == 0);
    ch.tx[0].raw = traw;
    ch.tx[0].len = tlen;
    ch.tx[0].height = c;
    memcpy(ch.tx[0].txid, cn.txid, 32);
    ch.ntx = 1;
    for (i = 0; i < e->n_pen; i++) {
        gz_tw_tx t;
        if (gz_tw_tx_parse(e->pen[i].raw, e->pen[i].len, &t) == 0) {
            long lk = gz_tw_seq_blocks(t.in[0].sequence, t.version);
            if (lk > (long)top) top = (uint32_t)lk;
            gz_tw_tx_free(&t);
        }
    }
    CHECK(top > 0 && top < W_CH);
    /* T confirmed at c: at every block, one send per target-0 and target-1
     * ladder, the member's own rung, the highest its lock allows */
    memset(sent, 0, sizeof sent);
    h2 = c + top + 10u;
    for (tip = c; tip < h2; tip++) {
        n = gz_tw_sched_tick(sch, tip, &ops, &ch, tip, &sends);
        CHECK(n == n_t01);
        for (x = 0; x < n; x++) {
            uint32_t l0 = 0;
            long lock = -1, r = e2e_find(e, &sends[x], &l0, &lock);
            CHECK(r >= 0);
            if (r < 0) continue;
            sent[r] = 1;
            e2e_shadow(e, r, &sends[x], &cn, ht, nh);
            CHECK(sends[x].target == e->pen[r].target && e->pen[r].target != 2);
            CHECK(sends[x].rung == (uint32_t)r - l0 && sends[x].rung == e2e_due(e, l0, c, tip));
            CHECK(lock >= 0 && (uint64_t)c + (uint64_t)lock <= (uint64_t)tip + 1u);   /* never before its lock */
        }
    }
    /* the host's HTLC transactions confirm at h2: the target-1 ladders stop
     * once they are buried; each target-2 ladder runs from h2 */
    for (x = 0; x < nh; x++) {
        ch.sp[x].height = h2;
        ch.tx[ch.ntx] = ch.sp[x];
        ch.ntx++;
    }
    ch.nsp = nh;
    for (tip = h2; tip < h2 + top + 10u; tip++) {
        n = gz_tw_sched_tick(sch, tip, &ops, &ch, tip, &sends);
        CHECK(n == 1u + nh);   /* to_local still unspent; every second stage */
        for (x = 0; x < n; x++) {
            uint32_t l0 = 0, trig;
            long lock = -1, r = e2e_find(e, &sends[x], &l0, &lock);
            CHECK(r >= 0);
            if (r < 0) continue;
            sent[r] = 1;
            e2e_shadow(e, r, &sends[x], &cn, ht, nh);
            CHECK(e->pen[r].target != 1);
            trig = e->pen[r].target == 2 ? h2 : c;
            CHECK(sends[x].target == e->pen[r].target && sends[x].rung == (uint32_t)r - l0 &&
                  sends[x].rung == e2e_due(e, l0, trig, tip));
            CHECK(lock >= 0 && (uint64_t)trig + (uint64_t)lock <= (uint64_t)tip + 1u);
        }
    }
    /* every rung the member signed went out, and nothing else did */
    for (i = 0; i < e->n_pen; i++) CHECK(sent[i]);
    printf("T-1 shadow: %u sends, each valid by the rung verifier\n", (unsigned)SHADOW_VALID);
    CHECK(SHADOW_VALID > e->n_pen);
    for (x = 0; x < gz_tw_sched_count(sch); x++) {
        gz_tw_ladder_state st;
        CHECK(gz_tw_sched_get(sch, x, &st) == 0);
        CHECK(st.check == GZ_TW_CHECK_OK);
        CHECK(st.target == 1 ? st.stop == GZ_TW_STOP_SECOND_STAGE : st.stop == GZ_TW_RUNNING);
    }
    gz_tw_sched_free(sch);
    tws_engine_free(eng);
}

/* ---- 2. CH-19's fixed fields and the backup blob ---- */

static void fixed_fields(void)
{
    uint8_t f[GZ_TWC_FIXED_LEN], g[GZ_TWC_FIXED_LEN + 1], ref[8];
    gz_che_record_t r, back;
    r = REC;
    CHECK(gz_twc_fixed_encode(&r, f) == 0);
    /* big-endian, in 2.4's order */
    CHECK(f[0] == (uint8_t)(r.chan_index >> 24) && f[3] == (uint8_t)r.chan_index);
    CHECK(f[4] == (uint8_t)(r.epoch >> 24) && f[7] == (uint8_t)r.epoch);
    CHECK(memcmp(f + 8, r.host_delayed, 33) == 0 && memcmp(f + 41, r.host_payment, 33) == 0);
    CHECK(f[74] == 1 && f[75] == 0 && f[76] == 0 && f[77] == 0 && f[78] == W_CH);
    CHECK(memcmp(f + 79, r.funding_txid, 32) == 0 && f[114] == (uint8_t)r.funding_vout);
    CHECK(f[115] == r.payout_len && memcmp(f + 116, r.payout_script, r.payout_len) == 0);
    CHECK(gz_twc_fixed_decode(f, sizeof f, &back) == 0);
    CHECK(back.chan_index == r.chan_index && back.epoch == r.epoch && back.to_self_delay == r.to_self_delay &&
          back.funding_vout == r.funding_vout && back.payout_len == r.payout_len && back.use_revocation_leaf == 1 &&
          back.revoked_high == GZ_CHE_NONE);
    CHECK(memcmp(back.host_delayed, r.host_delayed, 33) == 0 && memcmp(back.host_payment, r.host_payment, 33) == 0 &&
          memcmp(back.funding_txid, r.funding_txid, 32) == 0 &&
          memcmp(back.payout_script, r.payout_script, r.payout_len) == 0);
    {
        /* the script's tail is written zero, whatever the buffer held */
        uint8_t dirty[GZ_TWC_FIXED_LEN];
        memset(dirty, 0xaa, sizeof dirty);
        CHECK(gz_twc_fixed_encode(&r, dirty) == 0 && memcmp(dirty, f, sizeof f) == 0);
        CHECK(gz_twc_fixed_decode(dirty, sizeof dirty, &back) == 0);        /* a 22-byte script leaves a tail of 12 */
        r.payout_len = 22;
        memset(dirty, 0xaa, sizeof dirty);
        CHECK(gz_twc_fixed_encode(&r, dirty) == 0 && dirty[116 + 21] == r.payout_script[21]);
        for (unsigned t = 116 + 22; t < GZ_TWC_FIXED_LEN; t++) CHECK(dirty[t] == 0);
        CHECK(gz_twc_fixed_decode(dirty, sizeof dirty, &back) == 0 && back.payout_len == 22);
        r = REC;
    }
    gz_twc_ref(&r, ref);
    CHECK(ref[0] == (uint8_t)(r.epoch >> 24) && ref[3] == (uint8_t)r.epoch && ref[7] == (uint8_t)r.chan_index);
    /* refused on encoding */
    r = REC, r.use_revocation_leaf = 0;
    CHECK(gz_twc_fixed_encode(&r, f) != 0);
    r = REC, r.payout_len = 0;
    CHECK(gz_twc_fixed_encode(&r, f) != 0);
    r = REC, r.payout_len = 35;
    CHECK(gz_twc_fixed_encode(&r, f) != 0);
    r = REC, r.host_delayed[0] = 4;
    CHECK(gz_twc_fixed_encode(&r, f) != 0);
    r = REC, r.host_payment[0] = 0;
    CHECK(gz_twc_fixed_encode(&r, f) != 0);
    /* refused on decoding */
    r = REC;
    CHECK(gz_twc_fixed_encode(&r, f) == 0);
    CHECK(gz_twc_fixed_decode(f, sizeof f - 1, &back) != 0);
    memcpy(g, f, sizeof f), g[150] = 0;
    CHECK(gz_twc_fixed_decode(g, sizeof g, &back) != 0);
    memcpy(g, f, sizeof f), g[74] = 0;
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    memcpy(g, f, sizeof f), g[115] = 35;
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    memcpy(g, f, sizeof f), g[115] = 0;
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    memcpy(g, f, sizeof f), g[8] = 5;
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    memcpy(g, f, sizeof f), g[41] = 1;
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    if (r.payout_len < 34) {
        memcpy(g, f, sizeof f), g[149] = 1;   /* the script's tail */
        CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
    }
    memcpy(g, f, sizeof f), g[115] = (uint8_t)(r.payout_len - 1u);   /* a shorter script leaves a non-zero byte */
    CHECK(gz_twc_fixed_decode(g, 150, &back) != 0);
}

static void backup_blobs(void)
{
    static gz_twm_secret_entry got[MAXR];
    uint8_t fixed[GZ_TWC_FIXED_LEN], tower_key[33], root[32], loc[16], loc2[16], ref[8], *blob = NULL, *pt = NULL;
    gz_twm_bk b, back;
    gz_che_record_t r = REC, fr;
    size_t len = 0, first = 99, n, i;
    memset(root, 0x52, 32);
    memset(tower_key, 0x77, 33);
    tower_key[0] = 3;
    /* what a tower has not acknowledged: a tail of the record */
    CHECK(gz_twc_unacked(SEC, NSEC, GZ_CHE_NONE, &first) == NSEC && first == 0);
    CHECK(gz_twc_unacked(SEC, NSEC, 1, &first) == NSEC - 2u && first == 2);
    CHECK(gz_twc_unacked(SEC, NSEC, NSEC - 1u, &first) == 0 && first == NSEC);
    CHECK(gz_twc_unacked(SEC, NSEC, 0, &first) == NSEC - 1u && first == 1);
    /* the revocation of revoked_high, the tower having acknowledged through 1 */
    n = gz_twc_unacked(SEC, NSEC, 1, &first);
    CHECK(gz_twc_backup(&r, FACTORY, SEC + first, n, fixed, &b) == 0);
    gz_twc_ref(&r, ref);
    CHECK(memcmp(b.ref, ref, 8) == 0 && b.fixed == fixed && b.fixed_len == GZ_TWC_FIXED_LEN && b.n == n &&
          b.highest == REC.revoked_high && memcmp(b.factory_id, FACTORY, 32) == 0);
    CHECK(b.channel[3] == (uint8_t)REC.chan_index);
    CHECK(gz_twm_bk_seal(root, tower_key, 5, &b, &blob, &len, loc) == 0);
    /* sealed as 2.4 says, at its padded size */
    gz_tw_backup_locator(root, tower_key, ref, 5, loc2);
    CHECK(memcmp(loc, loc2, 16) == 0 && len == 1024u + 16u);
    /* read back by the member: the record's fixed fields and every entry not acknowledged */
    CHECK(gz_twm_bk_open(root, tower_key, ref, 5, blob, len, &back, got, MAXR, &pt) == 0);
    if (pt) {
        CHECK(gz_twc_fixed_decode(back.fixed, back.fixed_len, &fr) == 0);
        CHECK(memcmp(fr.funding_txid, REC.funding_txid, 32) == 0 && fr.to_self_delay == W_CH);
        CHECK(back.n == n && back.highest == REC.revoked_high);
        for (i = 0; i < back.n; i++)
            CHECK(got[i].number == SEC[first + i].number && memcmp(got[i].secret, SEC[first + i].secret, 32) == 0);
        free(pt);
        pt = NULL;
    }
    /* a tower cannot open it, nor can another wallet */
    root[0] ^= 1;
    CHECK(gz_twm_bk_open(root, tower_key, ref, 5, blob, len, &back, got, MAXR, &pt) != 0 && !pt);
    root[0] ^= 1;
    free(blob);
    /* refused: entries not ascending, the last not revoked_high, no revocation yet */
    {
        gz_twm_secret_entry two[2] = {SEC[2], SEC[1]};
        CHECK(gz_twc_backup(&r, FACTORY, two, 2, fixed, &b) != 0);
        CHECK(gz_twc_backup(&r, FACTORY, SEC, NSEC - 1u, fixed, &b) != 0);
        r.revoked_high = GZ_CHE_NONE;
        CHECK(gz_twc_backup(&r, FACTORY, SEC, 0, fixed, &b) != 0);
        r = REC;
        CHECK(gz_twc_backup(&r, FACTORY, NULL, 0, fixed, &b) == 0 && b.n == 0);   /* every entry acknowledged */
        r.use_revocation_leaf = 0;
        CHECK(gz_twc_backup(&r, FACTORY, SEC, NSEC, fixed, &b) != 0);
    }
}

/* ---- 3. the folder copy, and a member restored from it ---- */

static gz_tree_crypto_t CR;
static gz_tree_t TREE;
static gz_tree_params_t P;
static gz_payouts_t PS;
static gz_xe_held_t HELD, HELD2;
static uint8_t HELDREC[1u << 18];
static size_t HELDLEN;

static int any_sig(void *c, const uint8_t *tx, size_t len, uint64_t amount, const uint8_t script[34])
{
    (void)c, (void)tx, (void)len, (void)amount, (void)script;
    return 1;
}

static int make_held(void)
{
    static uint8_t sig[GZ_PAYOUT_MAX][64], leaf[64], scr[GZ_TREE_MAX_MEMBERS][34], mem[GZ_TREE_MAX_MEMBERS][33];
    static const uint8_t scope[32] = {0xb7, 0x5c};
    gz_terms_outer_t t;
    gz_tree_build_in_t in;
    uint8_t host[33];
    uint32_t i, j;
    int k;
    t1_terms(&t);
    t.target = 16;
    gz_tree_secp_crypto(test_ctx(), &CR);
    test_pub("host", host);
    for (i = 0; i < 4; i++) {
        char label[64];
        snprintf(label, sizeof label, "member %u factory", i + 1);
        test_pub(label, mem[i]);
    }
    if (gz_tree_params_profile(&t, 4, GZ_TREE_PROFILE_D2, &P) != GZ_TREE_P_OK) return 0;
    memset(&in, 0, sizeof in);
    in.profile = GZ_TREE_PROFILE_D2;
    in.levels = P.levels;
    in.n_levels = P.n_levels;
    in.fixed_levels = P.D;
    in.n_members = 4;
    in.host_key = host;
    in.member_keys = (const uint8_t(*)[33])mem;
    in.end_height = 1180;
    in.tree_feerate = P.tree_feerate;
    in.lstock_csv = 144;
    tr_sha256((const uint8_t *)"gazpacho sl2-b7 funding", 23, in.funding_txid);
    in.funding_amount = P.funding_amount;
    if (gz_tree_build(&in, &CR, &TREE) != GZ_TREE_B_OK) return 0;
    if (gz_tree_payouts(&TREE, 1180, P.tree_feerate, &PS) != GZ_PAYOUT_OK) return 0;
    for (i = 0; i < 4; i++) {
        scr[i][0] = 0x51;
        scr[i][1] = 0x20;
        for (k = 0; k < 32; k++) scr[i][2 + k] = (uint8_t)(i * 13 + (uint32_t)k + 3);
    }
    for (j = 0; j < PS.n; j++)
        for (k = 0; k < 64; k++) sig[j][k] = (uint8_t)(j * 5 + (uint32_t)k + 1);
    for (k = 0; k < 64; k++) leaf[k] = (uint8_t)(k + 77);
    if (gz_xe_held_make(scope, &TREE, &PS, (const uint8_t(*)[34])scr, 1, (const uint8_t(*)[64])sig, leaf, any_sig,
                        NULL, &HELD) != GZ_XE_HELD_OK)
        return 0;
    HELDLEN = gz_xe_held_encode(&HELD, HELDREC, sizeof HELDREC);
    return HELDLEN > 0 && HELD.leaf_len > 0;
}

/* The folder: files named by their locators. */
#define FOLDER_MAX 64
typedef struct {
    uint8_t loc[16];
    uint8_t *blob;
    size_t len;
} ffile_t;
static ffile_t FOLDER[FOLDER_MAX];
static size_t NFOLDER;

static void folder_put(const uint8_t loc[16], uint8_t *blob, size_t len)
{
    if (NFOLDER < FOLDER_MAX) {
        memcpy(FOLDER[NFOLDER].loc, loc, 16);
        FOLDER[NFOLDER].blob = blob;
        FOLDER[NFOLDER++].len = len;
    } else {
        free(blob);
    }
}

static const ffile_t *folder_get(const uint8_t loc[16])
{
    size_t i;
    for (i = 0; i < NFOLDER; i++)
        if (memcmp(FOLDER[i].loc, loc, 16) == 0 && FOLDER[i].blob) return &FOLDER[i];
    return NULL;
}

static void folder_clear(void)
{
    size_t i;
    for (i = 0; i < NFOLDER; i++) free(FOLDER[i].blob);
    NFOLDER = 0;
}

/* The member writes folder k (its id derived from the backup root, 2.4.2):
 * the factory blobs, written once each (the channel's counters not yet
 * known, lo = hi = 0), then one item per revocation (counter i = n), each
 * with the newest entries the folder has not acknowledged, at most
 * GZ_TWC_COPY_ENTRIES; a write in `lose` (bit n) is lost and so not
 * acknowledged, and the next item carries its entry. The factory blobs:
 *   FB_NONE      none
 *   FB_J0        the live factory at j = 0
 *   FB_GAP       the live factory at j = 9 alone: a folder added when the
 *                wallet's counter stood at 9, not backfilled
 *   FB_BACKFILL  the same, backfilled: j = 0 to 8 as tombstones
 *   FB_OTHER     the live factory at j = 0, listing another channel */
enum { FB_NONE, FB_J0, FB_GAP, FB_BACKFILL, FB_OTHER };
#define FB_LIVE_J 9u
static uint8_t ROOT[32];
static int WROTE_J;   /* the highest j written (journaled), -1 none */

static void write_fb(const uint8_t fkey[33], uint64_t j, int live, int other)
{
    static gz_twm_fb fb;
    uint8_t nonce[24], loc[16], *blob = NULL;
    size_t len = 0;
    memset(&fb, 0, sizeof fb);
    fb.j = j;
    fb.status = live ? GZ_TWM_FB_LIVE : GZ_TWM_FB_ENDED;
    if (live) {
        memcpy(fb.factory_id, FACTORY, 32);
        fb.held = HELDREC;
        fb.held_len = HELDLEN;
        fb.n_chan = 1;
        gz_twc_ref(&REC, fb.chan[0].ref);
        if (other) fb.chan[0].ref[7] ^= 1;
        fb.chan[0].lo = 0;
        fb.chan[0].hi = 0;
    }
    memset(nonce, 0x6e, 24);
    nonce[0] = (uint8_t)j;
    CHECK(gz_twm_fb_seal(ROOT, fkey, nonce, &fb, &blob, &len, loc) == 0);
    folder_put(loc, blob, len);
    if ((int)j > WROTE_J) WROTE_J = (int)j;
}

static void write_folder(uint32_t k, uint32_t lose, int fbs)
{
    static uint8_t enc[GZ_CHPF_MAX_ENTRY];
    uint8_t fixed[GZ_TWC_FIXED_LEN], fid[32], fkey[33], loc[16], *blob;
    uint64_t acked = GZ_CHE_NONE;
    size_t len, first, n, el;
    uint32_t i;
    WROTE_J = -1;
    CHECK(gz_twc_folder_id(ROOT, k, fid) == 0);
    gz_twc_folder_key(fid, fkey);
    if (fbs == FB_J0 || fbs == FB_OTHER) write_fb(fkey, 0, 1, fbs == FB_OTHER);
    if (fbs == FB_BACKFILL)
        for (i = 0; i < FB_LIVE_J; i++) write_fb(fkey, i, 0, 0);
    if (fbs == FB_GAP || fbs == FB_BACKFILL) write_fb(fkey, FB_LIVE_J, 1, 0);
    for (i = 0; i < NENT; i++) {
        gz_che_record_t r = REC;
        gz_twc_copy c;
        r.revoked_high = i;
        n = gz_twc_unacked(SEC, i + 1u, acked, &first);
        if (n > GZ_TWC_COPY_ENTRIES) first += n - GZ_TWC_COPY_ENTRIES, n = GZ_TWC_COPY_ENTRIES;
        memset(&c, 0, sizeof c);
        CHECK(gz_twc_backup(&r, FACTORY, SEC + first, n, fixed, &c.bk) == 0);
        CHECK(gz_chpf_encode(&ENT[i], enc, sizeof enc, &el) == GZ_CHPF_OK);
        c.pen = enc;
        c.pen_len = el;
        blob = NULL;
        CHECK(gz_twc_copy_seal(ROOT, fid, i, &c, &blob, &len, loc) == 0);
        if (lose >> i & 1u) {
            free(blob);
            continue;
        }
        folder_put(loc, blob, len);
        acked = i;
    }
}

/* What a member reads from a folder: its factory blobs by j (a j missing is
 * all zero) and one channel's items. */
#define MAXJ 16u
typedef struct {
    gz_twm_fb fb[MAXJ];
    uint8_t *fbpt[MAXJ];
    size_t n_fb;
    const gz_twm_fb *live;   /* the first live blob read, NULL none */
    uint32_t k;              /* the folder index it was found under */
    gz_twc_copy item[MAXR];
    uint8_t *pt[MAXR];
    gz_che_record_t rec[MAXR];
    gz_chpf_entry_t pe[MAXR];
    gz_twm_secret_entry ent[MAXR][MAXR];
    uint64_t at[MAXR];       /* the counter each item was read under */
    size_t n_items;
} restored_t;

static int read_fb(const uint8_t root[32], const uint8_t fkey[33], uint64_t j, restored_t *R)
{
    uint8_t loc[16];
    const ffile_t *f;
    gz_tw_fb_locator(root, fkey, j, loc);
    if ((f = folder_get(loc)) && gz_twm_fb_open(root, fkey, j, f->blob, f->len, &R->fb[j], &R->fbpt[j]) == 0) {
        if (!R->live && R->fb[j].status == GZ_TWM_FB_LIVE) R->live = &R->fb[j];
        return 1;
    }
    memset(&R->fb[j], 0, sizeof R->fb[j]);
    return 0;
}

static int read_item(const uint8_t root[32], const uint8_t fid[32], const uint8_t ref[8], uint64_t i, restored_t *R)
{
    uint8_t loc[16];
    const ffile_t *f;
    size_t k = R->n_items;
    gz_twc_copy_locator(root, fid, ref, i, loc);
    if (k == MAXR || !(f = folder_get(loc)) ||
        gz_twc_copy_open(root, fid, ref, i, f->blob, f->len, &R->item[k], R->ent[k], MAXR, &R->rec[k], &R->pe[k],
                         &R->pt[k]) != 0)
        return 0;
    R->at[k] = i;
    R->n_items++;
    return 1;
}

static void restored_free(restored_t *R)
{
    size_t i;
    for (i = 0; i < MAXJ; i++) free(R->fbpt[i]);
    for (i = 0; i < R->n_items; i++) free(R->pt[i]);
    memset(R, 0, sizeof *R);
}

/* A restored member: the backup root from its seed and the folder's files,
 * nothing else. For each folder index k it derives the folder's id, scans
 * the factory blobs from j = 0 until 8 are missing (2.4.1), follows the
 * live one's channel to its items (or, without one, the guard's channel,
 * R6), and reads them from i = 0 until 8 are missing. */
static void restore(const uint8_t root[32], restored_t *R)
{
    uint8_t fid[32], fkey[33], ref[8];
    uint64_t i, missing;
    uint32_t k;
    memset(R, 0, sizeof *R);
    for (k = 0; k < GZ_TWC_FOLDERS_MAX; k++) {
        CHECK(gz_twc_folder_id(root, k, fid) == 0);
        gz_twc_folder_key(fid, fkey);
        for (i = 0, missing = 0; missing < GZ_TW_FB_GAP && i < MAXJ; i++) missing = read_fb(root, fkey, i, R) ? 0 : missing + 1;
        R->n_fb = (size_t)i;
        gz_twc_ref(&REC, ref);
        if (R->live && R->live->n_chan >= 1) memcpy(ref, R->live->chan[0].ref, 8);
        for (i = 0, missing = 0; missing < GZ_TWC_ITEM_GAP && R->n_items < MAXR; i++) missing = read_item(root, fid, ref, i, R) ? 0 : missing + 1;
        if (R->live || R->n_items) {
            R->k = k;
            return;
        }
        restored_free(R);
    }
}

/* The writer's read-back after its sync (the counting rule): folder k's
 * factory blobs j = 0 .. WROTE_J and the channel's items 0 .. NENT - 1, by
 * the journaled counters, gaps and all. */
static void read_back(uint32_t k, restored_t *R)
{
    uint8_t fid[32], fkey[33], ref[8];
    int j;
    uint32_t i;
    memset(R, 0, sizeof *R);
    CHECK(gz_twc_folder_id(ROOT, k, fid) == 0);
    gz_twc_folder_key(fid, fkey);
    for (j = 0; j <= WROTE_J && j < (int)MAXJ; j++) read_fb(ROOT, fkey, (uint64_t)j, R);
    R->n_fb = (size_t)(WROTE_J + 1);
    gz_twc_ref(&REC, ref);
    for (i = 0; i < NENT; i++) read_item(ROOT, fid, ref, i, R);
}

static void need_of(gz_chc_need_t *need)
{
    memset(need, 0, sizeof *need);
    need->design2 = 1;
    gz_tw_sha256(HELDREC, HELDLEN, need->payouts_hash);
    {
        gz_tw_tx tx;
        CHECK(gz_tw_tx_parse(HELD.leaf, HELD.leaf_len, &tx) == 0);
        memcpy(need->leaf_txid, tx.txid, 32);
        gz_tw_tx_free(&tx);
    }
}

static int tally_ack(const restored_t *R, uint64_t *through, gz_chc_why_t *why)
{
    static uint64_t rn[MAXR * MAXR], pn[MAXR];
    gz_chc_copy_t copy;
    gz_chc_need_t need;
    uint8_t ref[8];
    int any = 0;
    need_of(&need);
    gz_twc_ref(&REC, ref);
    if (gz_twc_tally(ref, R->fb, R->n_fb, R->item, R->at, R->n_items, rn, MAXR * MAXR, pn, MAXR, &copy) != 0) return -1;
    copy.off_device = 1;
    copy.synced = 1;
    *why = gz_chc_ack(&need, &copy, &any, through);
    return any;
}

static void folder_copy(void)
{
    static restored_t R;
    static uint8_t blob[BLOB];
    gz_chc_why_t why;
    uint64_t through = 0;
    uint32_t i, k;
    size_t len;
    uint8_t fid[32];
    CHECK(make_held());
    memset(ROOT, 0x52, 32);
    /* the folder's id is the seed's: folder indexes below 64 only */
    CHECK(gz_twc_folder_id(ROOT, GZ_TWC_FOLDERS_MAX - 1u, fid) == 0 && gz_twc_folder_id(ROOT, GZ_TWC_FOLDERS_MAX, fid) != 0);
    {
        /* 2.4.2's derivation, by hand: TH("gazpacho/folder-id", backup_root || u32(k)); another root, another id */
        uint8_t pre[36], want[32], other[32];
        memcpy(pre, ROOT, 32);
        pre[32] = 0, pre[33] = 0, pre[34] = 0, pre[35] = 5;
        gz_tw_tagged("gazpacho/folder-id", pre, sizeof pre, want);
        CHECK(gz_twc_folder_id(ROOT, 5, fid) == 0 && memcmp(fid, want, 32) == 0);
        memset(other, 0x53, 32);
        CHECK(gz_twc_folder_id(other, 5, want) == 0 && memcmp(fid, want, 32) != 0);
    }
    write_folder(3, 0, FB_J0);
    {
        /* sizes on the folder: the factory blob, then each state's item, all one size */
        size_t lo = (size_t)-1, hi = 0;
        for (i = 1; i < NFOLDER; i++) {
            if (FOLDER[i].len < lo) lo = FOLDER[i].len;
            if (FOLDER[i].len > hi) hi = FOLDER[i].len;
        }
        CHECK(NFOLDER == NENT + 1u && lo == hi && hi == gz_twc_copy_size() + 16u);
        printf("folder copy: factory blob %zu bytes; every state item %zu bytes (nothing in flight to the fullest state)\n",
               FOLDER[0].len, hi);
        {
            /* the fullest item's own bytes with 8 entries, against the item size */
            static uint8_t enc[GZ_CHPF_MAX_ENTRY];
            size_t el = 0, most = 0;
            for (i = 0; i < NENT; i++)
                if (gz_chpf_encode(&ENT[i], enc, sizeof enc, &el) == GZ_CHPF_OK && el > most) most = el;
            most += 1u + 8u + 32u + 4u + 2u + GZ_TWC_FIXED_LEN + 4u + GZ_TWC_COPY_ENTRIES * 40u + 8u + 4u;
            CHECK(most <= gz_twc_copy_size());
            printf("folder copy: the fullest item holds %zu bytes with %u entries, of %zu\n", most,
                   (unsigned)GZ_TWC_COPY_ENTRIES, gz_twc_copy_size());
        }
        /* nothing of the folder's id is written in the folder */
        CHECK(gz_twc_folder_id(ROOT, 3, fid) == 0);
        for (i = 0; i < NFOLDER; i++) CHECK(!has(FOLDER[i].blob, FOLDER[i].len, fid, 8) && !has(FOLDER[i].loc, 16, fid, 8));
    }
    restore(ROOT, &R);
    CHECK(R.k == 3 && R.live && R.n_items == NENT);
    if (!R.live) return;
    /* the payouts and the leaf transaction, byte for byte */
    CHECK(R.live->held_len == HELDLEN && memcmp(R.live->held, HELDREC, HELDLEN) == 0);
    CHECK(memcmp(R.live->factory_id, FACTORY, 32) == 0);
    CHECK(gz_xe_held_decode(R.live->held, R.live->held_len, &HELD2) == 1);
    CHECK(HELD2.leaf_len == HELD.leaf_len && memcmp(HELD2.leaf, HELD.leaf, HELD.leaf_len) == 0);
    CHECK(HELD2.n == HELD.n && HELD2.n > 0);
    for (k = 0; k < HELD.n && k < HELD2.n; k++)
        CHECK(HELD2.p[k].len == HELD.p[k].len && memcmp(HELD2.p[k].tx, HELD.p[k].tx, HELD.p[k].len) == 0 &&
              memcmp(HELD2.p[k].child, HELD.p[k].child, GZ_XE_CHILD_LEN) == 0 &&
              HELD2.p[k].own_amount == HELD.p[k].own_amount);
    /* every penalty of every revoked state, byte for byte; the record whole */
    for (i = 0; i < R.n_items && i < NENT; i++) {
        const gz_chpf_entry_t *pe = &R.pe[i], *e = &ENT[i];
        uint64_t got = 0, want = 0;
        CHECK(pe->n == e->n && memcmp(pe->trigger, e->trigger, 32) == 0 && pe->n_pen == e->n_pen);
        for (k = 0; k < pe->n_pen && k < e->n_pen; k++) {
            CHECK(pe->pen[k].len == e->pen[k].len && memcmp(pe->pen[k].raw, e->pen[k].raw, e->pen[k].len) == 0);
            if (k == 0 || pe->pen[k].prev_vout != pe->pen[k - 1].prev_vout ||
                memcmp(pe->pen[k].prev_txid, pe->pen[k - 1].prev_txid, 32) != 0) {
                got += pe->pen[k].out_value;   /* rung 0 of each ladder: what it pays the member */
                want += e->pen[k].out_value;
            }
        }
        CHECK(got == want && got > 0);
        /* the tower's exact blob is rebuilt from the restored entry */
        CHECK(gz_twc_state_seal(e, W_CH, (uint8_t[16]){0}, blob, &len) == 0);
        CHECK(gz_twc_state_same(pe, W_CH, blob, len) == 1);
        /* the record: the fixed fields, and each item's entries are its own and those of lost writes */
        CHECK(memcmp(R.rec[i].funding_txid, REC.funding_txid, 32) == 0 && R.rec[i].to_self_delay == W_CH);
        CHECK(R.item[i].bk.highest == i && R.item[i].bk.n == 1 && R.item[i].bk.e[0].number == i &&
              memcmp(R.item[i].bk.e[0].secret, SEC[i].secret, 32) == 0);
    }
    /* the folder counts, through the last revoked state: what a restore reads and the writer's read-back */
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == NENT - 1u);
    restored_free(&R);
    read_back(3, &R);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == NENT - 1u);
    restored_free(&R);
    /* another wallet's root reads nothing, under any folder index */
    {
        uint8_t other[32];
        memset(other, 0x53, 32);
        restore(other, &R);
        CHECK(!R.live && R.n_items == 0);
        restored_free(&R);
    }
    folder_clear();

    /* the write of state 2 lost: item 3 carries entries 2 and 3, but the
     * penalty-file entry of state 2 is nowhere, so the folder counts through 1 */
    write_folder(0, 1u << 2, FB_J0);
    restore(ROOT, &R);
    CHECK(R.k == 0 && R.n_items == NENT - 1u);
    CHECK(R.item[2].bk.highest == 3 && R.item[2].bk.n == 2 && R.item[2].bk.e[0].number == 2 &&
          memcmp(R.item[2].bk.e[0].secret, SEC[2].secret, 32) == 0);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == 1);
    restored_free(&R);
    folder_clear();

    /* the newest write lost: counts through the one before */
    write_folder(0, 1u << (NENT - 1u), FB_J0);
    read_back(0, &R);
    CHECK(tally_ack(&R, &through, &why) == 1 && through == NENT - 2u);
    restored_free(&R);
    folder_clear();

    /* nine writes in a row lost: the next item carries the newest 8 entries
     * only, and the folder counts through 0 */
    {
        write_folder(0, 0x3feu, FB_J0);
        read_back(0, &R);
        CHECK(R.n_items == NENT - 9u && R.item[1].bk.highest == 10 && R.item[1].bk.n == GZ_TWC_COPY_ENTRIES &&
              R.item[1].bk.e[0].number == 3);
        CHECK(tally_ack(&R, &through, &why) == 1 && through == 0);
        restored_free(&R);
        folder_clear();
    }

    /* no factory blob: the folder holds every penalty but not the payouts,
     * so it does not count (SL2-D2: the balance stays at the cap) */
    write_folder(0, 0, FB_NONE);
    restore(ROOT, &R);
    CHECK(!R.live && R.n_items == NENT);
    CHECK(tally_ack(&R, &through, &why) == 0 && why == GZ_CHC_NO_PAYOUTS && through == GZ_CHE_NONE);
    restored_free(&R);
    folder_clear();

    /* a folder added when the wallet's factory counter stood at 9: the live
     * factory blob at j = 9 and every item are read back, but a seed-only
     * restore stops after j = 0 to 7 are missing and never reaches it, so
     * the folder does not count (2.4.1's gap rule, in the tally) */
    write_folder(0, 0, FB_GAP);
    read_back(0, &R);
    CHECK(R.n_fb == FB_LIVE_J + 1u && R.live && R.live->j == FB_LIVE_J && R.n_items == NENT);
    CHECK(tally_ack(&R, &through, &why) == 0 && why == GZ_CHC_NO_PAYOUTS);
    restored_free(&R);
    restore(ROOT, &R);
    CHECK(!R.live);
    restored_free(&R);
    folder_clear();
    /* backfilled (j = 0 to 8 as tombstones): the restore reaches it, and it counts */
    write_folder(0, 0, FB_BACKFILL);
    read_back(0, &R);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == NENT - 1u);
    restored_free(&R);
    restore(ROOT, &R);
    CHECK(R.live && R.live->j == FB_LIVE_J && R.n_items == NENT);
    CHECK(tally_ack(&R, &through, &why) == 1 && through == NENT - 1u);
    restored_free(&R);
    folder_clear();

    /* a live factory blob that does not list the channel: a seed-only
     * restore would not follow it to the items, so it does not count */
    write_folder(0, 0, FB_OTHER);
    read_back(0, &R);
    CHECK(R.live && tally_ack(&R, &through, &why) == 0 && why == GZ_CHC_NO_PAYOUTS);
    restored_free(&R);
    folder_clear();

    /* a tampered item does not open, and the folder counts only below it */
    write_folder(0, 0, FB_J0);
    for (i = 0; i < NFOLDER; i++) {
        uint8_t loc[16], ref[8];
        gz_twc_ref(&REC, ref);
        CHECK(gz_twc_folder_id(ROOT, 0, fid) == 0);
        gz_twc_copy_locator(ROOT, fid, ref, 3, loc);
        if (memcmp(FOLDER[i].loc, loc, 16) == 0) FOLDER[i].blob[FOLDER[i].len / 2] ^= 0x10;
    }
    restore(ROOT, &R);
    CHECK(R.n_items == NENT - 1u);
    CHECK(tally_ack(&R, &through, &why) == 1 && through == 2);
    restored_free(&R);
    folder_clear();
}

/* An item sealed for its state under counter i whatever that is, the
 * writer's checks bypassed: 2.4.2's derivation, by hand. */
static void hand_seal(const uint8_t fid[32], uint64_t i, const gz_twc_copy *c, uint8_t **blob, size_t *len,
                      uint8_t loc[16])
{
    static uint8_t ipt[1u << 16];
    uint8_t pre[32 + 33 + 8 + 8], key[32], ref[8];
    size_t il = 0, b;
    *blob = NULL;
    *len = 0;
    CHECK(gz_twc_copy_encode(c, ipt, sizeof ipt, &il) == 0);
    gz_twc_ref(&REC, ref);
    memcpy(pre, ROOT, 32);
    gz_twc_folder_key(fid, pre + 32);
    memcpy(pre + 65, ref, 8);
    for (b = 0; b < 8; b++) pre[73 + b] = (uint8_t)(i >> (56 - 8 * b));
    gz_tw_tagged("gazpacho/folder-copy-key", pre, sizeof pre, key);
    gz_twc_copy_locator(ROOT, fid, ref, i, loc);
    if (!il || !(*blob = malloc(il + 16u))) return;
    gz_tw_seal_zero(key, ipt, il, *blob);
    *len = il + 16u;
}

/* rev327a R1-M1: an item's counter is its state's commitment number. A
 * writer whose counter drifts puts state 0 at counter 0 and state n at
 * n + GZ_TWC_ITEM_GAP: a seed-only restore stops after counters 1 to 8 and
 * finds one item, so the folder must not count past state 0. The writer
 * refuses such a counter, the reader refuses such an item, and the tally
 * refuses an item read under another counter. */
static void counter_bound(void)
{
    static restored_t R;
    static uint8_t enc[GZ_CHPF_MAX_ENTRY];
    uint8_t fixed[GZ_TWC_FIXED_LEN], fid[32], fkey[33], loc[16], ref[8], *blob;
    uint64_t through = 0, at[MAXR], acked = GZ_CHE_NONE;
    gz_chc_why_t why;
    size_t len, el, first, n;
    uint32_t s;
    CHECK(make_held());
    memset(ROOT, 0x52, 32);
    CHECK(gz_twc_folder_id(ROOT, 0, fid) == 0);
    gz_twc_folder_key(fid, fkey);
    gz_twc_ref(&REC, ref);
    WROTE_J = -1;
    write_fb(fkey, 0, 1, 0);
    for (s = 0; s < NENT; s++) {
        gz_che_record_t r = REC;
        gz_twc_copy c;
        at[s] = s ? s + GZ_TWC_ITEM_GAP : 0;
        r.revoked_high = s;
        n = gz_twc_unacked(SEC, s + 1u, acked, &first);
        if (n > GZ_TWC_COPY_ENTRIES) first += n - GZ_TWC_COPY_ENTRIES, n = GZ_TWC_COPY_ENTRIES;
        memset(&c, 0, sizeof c);
        CHECK(gz_twc_backup(&r, FACTORY, SEC + first, n, fixed, &c.bk) == 0);
        CHECK(gz_chpf_encode(&ENT[s], enc, sizeof enc, &el) == GZ_CHPF_OK);
        c.pen = enc;
        c.pen_len = el;
        blob = NULL;
        /* the writer: only under the state's own counter */
        CHECK((gz_twc_copy_seal(ROOT, fid, at[s], &c, &blob, &len, loc) == 0) == (s == 0));
        CHECK((blob != NULL) == (s == 0));
        free(blob);
        hand_seal(fid, at[s], &c, &blob, &len, loc);
        if (blob) folder_put(loc, blob, len);
        acked = s;
    }
    /* the writer's read-back by its journaled counters: only item 0 opens */
    memset(&R, 0, sizeof R);
    CHECK(read_fb(ROOT, fkey, 0, &R) == 1);
    R.n_fb = 1;
    for (s = 0; s < NENT; s++) CHECK(read_item(ROOT, fid, ref, at[s], &R) == (s == 0));
    CHECK(R.n_items == 1);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == 0);
    restored_free(&R);
    /* the seed-only restore: the same one item, the same count */
    restore(ROOT, &R);
    CHECK(R.k == 0 && R.live && R.n_items == 1);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == 0);
    restored_free(&R);
    folder_clear();
}

/* ---- 4. the copy item's decoder, and the tally's refusals ---- */

static void copy_refusals(void)
{
    static uint8_t enc[GZ_CHPF_MAX_ENTRY], pt[1u << 16], bad[1u << 16];
    static gz_chpf_entry_t pe, other;
    static gz_twm_secret_entry got[MAXR];
    static uint64_t rn[MAXR], pn[MAXR];
    uint8_t fixed[GZ_TWC_FIXED_LEN], fkey[33], loc[16], loc2[16], ref[8], FID[32], *blob = NULL, *opt = NULL;
    gz_che_record_t r = REC, rec;
    gz_twc_copy c, back;
    gz_chc_copy_t copy;
    size_t el, len = 0, used, i;
    uint32_t s = 3;
    r.revoked_high = s;
    memset(&c, 0, sizeof c);
    CHECK(gz_twc_backup(&r, FACTORY, SEC + 2, 2, fixed, &c.bk) == 0);
    CHECK(gz_chpf_encode(&ENT[s], enc, sizeof enc, &el) == GZ_CHPF_OK);
    c.pen = enc;
    c.pen_len = el;
    CHECK(gz_twc_copy_encode(&c, pt, sizeof pt, &len) == 0);
    used = 1 + 8 + 32 + 4 + 2 + GZ_TWC_FIXED_LEN + 4 + 2 * 40 + 8 + 4 + el;
    /* one size for every item: the fullest state with 8 entries fits */
    CHECK(len == gz_twc_copy_size() && len == 15360u && used < len);
    CHECK(gz_twc_copy_encode(&c, pt, len - 1, &i) != 0);
    CHECK(pt[0] == 1 && pt[used - el - 4] == (uint8_t)(el >> 24) && pt[used - 1] == enc[el - 1]);
    CHECK(gz_twc_copy_decode(pt, len, &back, got, MAXR, &rec, &pe) == 0);
    CHECK(back.bk.n == 2 && back.bk.highest == s && back.pen_len == el && memcmp(back.pen, enc, el) == 0 &&
          pe.n == s && pe.n_pen == ENT[s].n_pen);
    CHECK(gz_twc_copy_decode(pt, len, &back, got, 1, &rec, &pe) != 0);       /* entries beyond cap */
    CHECK(gz_twc_copy_decode(pt, len - 1, &back, got, MAXR, &rec, &pe) != 0); /* not the item size */
    {
        /* the same bytes cut to the power of two a smaller item once took */
        CHECK(gz_twc_copy_decode(pt, gz_twm_pad_size(used), &back, got, MAXR, &rec, &pe) != 0);
        /* a pen_len past the end, in a buffer of exactly the item's size */
        uint8_t *heap = malloc(len);
        CHECK(heap != NULL);
        if (heap) {
            memcpy(heap, pt, len);
            memset(heap + used - el - 4, 0xff, 4);
            CHECK(gz_twc_copy_decode(heap, len, &back, got, MAXR, &rec, &pe) != 0);
            free(heap);
        }
    }
#define MUT(off, x)                                                                   \
    do {                                                                              \
        memcpy(bad, pt, len);                                                         \
        bad[(off)] ^= (x);                                                            \
        CHECK(gz_twc_copy_decode(bad, len, &back, got, MAXR, &rec, &pe) != 0);        \
    } while (0)
    MUT(0, 3);                                   /* version */
    MUT(1, 1);                                   /* ref: not the fixed fields' epoch */
    MUT(8, 1);                                   /* ref: not the fixed fields' channel index */
    MUT(41 + 3, 1);                              /* channel: not the fixed fields' */
    MUT(45 + 1, 1);                              /* fixed_len */
    MUT(47 + 74, 1);                             /* a fixed field (use_revocation_leaf) */
    MUT(47 + 150 + 3, 1);                        /* n */
    MUT(47 + 150 + 4 + 7, 1);                    /* entry 0's number: not below entry 1's */
    MUT(47 + 150 + 4 + 40 + 7, 7);               /* entry 1's number: above highest */
    MUT(47 + 150 + 4 + 80 + 7, 1);               /* highest: not the penalty-file entry's */
    MUT(used - el - 1, 1);                       /* pen_len */
    MUT(used - 1, 1);                            /* the penalty-file entry: a rung's bytes */
    MUT(used, 1);                                /* padding */
    MUT(len - 1, 1);
#undef MUT
    /* the penalty-file entry of another channel output (the same length):
     * the encoder refuses it, and so does the decoder, spliced into the
     * bytes of a good item */
    {
        static uint8_t enc2[GZ_CHPF_MAX_ENTRY];
        size_t el2 = 0;
        other = ENT[s];
        other.funding_txid[0] ^= 1;
        CHECK(gz_chpf_encode(&other, enc2, sizeof enc2, &el2) == GZ_CHPF_OK && el2 == el);
        c.pen = enc2, c.pen_len = el2;
        CHECK(gz_twc_copy_encode(&c, bad, sizeof bad, &i) != 0);
        c.pen = enc, c.pen_len = el;
        CHECK(gz_twc_copy_encode(&c, pt, sizeof pt, &len) == 0);
        CHECK(gz_twc_copy_decode(pt, len, &back, got, MAXR, &rec, &pe) == 0);   /* the control */
        memcpy(bad, pt, len);
        memcpy(bad + used - el, enc2, el2);
        CHECK(gz_twc_copy_decode(bad, len, &back, got, MAXR, &rec, &pe) != 0);
        other = ENT[s];
        other.funding_vout ^= 1;
        CHECK(gz_chpf_encode(&other, enc2, sizeof enc2, &el2) == GZ_CHPF_OK && el2 == el);
        memcpy(bad, pt, len);
        memcpy(bad + used - el, enc2, el2);
        CHECK(gz_twc_copy_decode(bad, len, &back, got, MAXR, &rec, &pe) != 0);
    }
    /* the encoder refuses what the decoder would */
    CHECK(gz_chpf_encode(&ENT[s], enc, sizeof enc, &el) == GZ_CHPF_OK);
    c.pen = enc, c.pen_len = el;
    c.bk.highest = s + 1u;
    CHECK(gz_twc_copy_encode(&c, pt, sizeof pt, &len) != 0);
    c.bk.highest = s;
    c.pen_len = 0;
    CHECK(gz_twc_copy_encode(&c, pt, sizeof pt, &len) != 0);
    c.pen_len = el;
    c.bk.fixed_len = 149;
    CHECK(gz_twc_copy_encode(&c, pt, sizeof pt, &len) != 0);
    c.bk.fixed_len = GZ_TWC_FIXED_LEN;
    /* at most GZ_TWC_COPY_ENTRIES entries in an item */
    {
        static uint8_t enc9[GZ_CHPF_MAX_ENTRY];
        gz_che_record_t r9 = REC;
        gz_twc_copy c9;
        size_t el9 = 0, l9 = 0;
        r9.revoked_high = NENT - 1u;
        memset(&c9, 0, sizeof c9);
        CHECK(gz_chpf_encode(&ENT[NENT - 1u], enc9, sizeof enc9, &el9) == GZ_CHPF_OK);
        c9.pen = enc9, c9.pen_len = el9;
        CHECK(gz_twc_backup(&r9, FACTORY, SEC + NENT - 9u, 9, fixed, &c9.bk) == 0);
        CHECK(gz_twc_copy_encode(&c9, pt, sizeof pt, &l9) != 0);
        CHECK(gz_twc_backup(&r9, FACTORY, SEC + NENT - 8u, 8, fixed, &c9.bk) == 0);
        CHECK(gz_twc_copy_encode(&c9, pt, sizeof pt, &l9) == 0 && l9 == gz_twc_copy_size());
    }
    r.revoked_high = s;
    CHECK(gz_twc_backup(&r, FACTORY, SEC + 2, 2, fixed, &c.bk) == 0);
    /* sealed: its own key; another ref, counter or folder does not open it */
    memset(ROOT, 0x52, 32);
    CHECK(gz_twc_folder_id(ROOT, 0, FID) == 0);
    CHECK(gz_twc_copy_seal(ROOT, FID, s + 1u, &c, &blob, &len, loc) != 0 && !blob);   /* only under its state */
    CHECK(gz_twc_copy_seal(ROOT, FID, s, &c, &blob, &len, loc) == 0);
    gz_twc_ref(&REC, ref);
    gz_twc_copy_locator(ROOT, FID, ref, s, loc2);
    CHECK(memcmp(loc, loc2, 16) == 0);
    ref[7] ^= 1;   /* another channel, the same counter */
    gz_twc_copy_locator(ROOT, FID, ref, s, loc2);
    CHECK(memcmp(loc, loc2, 16) != 0);
    ref[7] ^= 1;
    /* not the tower's backup-blob locator or key for the same folder key, ref and counter */
    gz_twc_folder_key(FID, fkey);
    CHECK(fkey[0] == 0 && memcmp(fkey + 1, FID, 32) == 0);
    gz_tw_backup_locator(ROOT, fkey, ref, s, loc2);
    CHECK(memcmp(loc, loc2, 16) != 0);
    {
        gz_twm_bk bk;
        uint8_t *bpt = NULL;
        CHECK(gz_twm_bk_open(ROOT, fkey, ref, s, blob, len, &bk, got, MAXR, &bpt) != 0);
        free(bpt);
    }
    CHECK(gz_twc_copy_open(ROOT, FID, ref, s, blob, len, &back, got, MAXR, &rec, &pe, &opt) == 0 && opt);
    free(opt);
    opt = NULL;
    {
        /* an item that names another channel, sealed under this channel's
         * key (2.4.2's derivation, by hand): its reader refuses it */
        static uint8_t ipt[1u << 16], iblob[(1u << 16) + 16u];
        uint8_t pre[32 + 33 + 8 + 8], key[32], fx2[GZ_TWC_FIXED_LEN];
        gz_che_record_t r2 = REC;
        gz_twc_copy c2;
        size_t il = 0;
        r2.revoked_high = s;
        r2.chan_index ^= 1;
        memset(&c2, 0, sizeof c2);
        CHECK(gz_twc_backup(&r2, FACTORY, SEC + 2, 2, fx2, &c2.bk) == 0);
        c2.pen = enc, c2.pen_len = el;
        CHECK(gz_twc_copy_encode(&c2, ipt, sizeof ipt, &il) == 0);
        memcpy(pre, ROOT, 32);
        memcpy(pre + 32, fkey, 33);
        memcpy(pre + 65, ref, 8);
        memset(pre + 73, 0, 8);
        pre[80] = (uint8_t)s;
        gz_tw_tagged("gazpacho/folder-copy-key", pre, sizeof pre, key);
        gz_tw_seal_zero(key, ipt, il, iblob);
        CHECK(gz_twc_copy_open(ROOT, FID, ref, s, iblob, il + 16u, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
        free(opt);
        opt = NULL;
    }
    CHECK(gz_twc_copy_open(ROOT, FID, ref, s + 1u, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    ref[7] ^= 1;
    CHECK(gz_twc_copy_open(ROOT, FID, ref, s, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    ref[7] ^= 1;
    FID[5] ^= 1;
    CHECK(gz_twc_copy_open(ROOT, FID, ref, s, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    FID[5] ^= 1;
    free(blob);
    /* the tally: an item of another channel, arrays too short */
    {
        static gz_twm_fb fbs[3];
        gz_twc_copy two[2];
        uint64_t ti[2] = {s, s};
        gz_chc_need_t need;
        uint8_t ref2[8];
        need_of(&need);
        gz_twc_ref(&REC, ref);
        memcpy(ref2, ref, 8);
        ref2[7] ^= 1;
        two[0] = c;
        two[1] = c;
        two[1].bk.ref[7] ^= 1;
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, MAXR, &copy) != 0);
        CHECK(gz_twc_tally(ref2, NULL, 0, two + 1, ti + 1, 1, rn, MAXR, pn, MAXR, &copy) == 0);
        CHECK(gz_twc_tally(ref2, NULL, 0, two, ti, 1, rn, MAXR, pn, MAXR, &copy) != 0);   /* every item, the asked ref */
        two[1] = c;
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, 1, pn, MAXR, &copy) != 0);
        two[1].bk.highest = s + 1u;   /* a second state: two penalty-file entries ... */
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, 2, &copy) != 0);   /* ... read under s */
        ti[1] = s + 1u;
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, 1, &copy) != 0);
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, 2, &copy) == 0 && copy.n_penalty == 2);
        two[1] = c;
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, MAXR, &copy) != 0);   /* s read under s + 1 */
        CHECK(gz_twc_tally(ref, NULL, 0, two, NULL, 2, rn, MAXR, pn, MAXR, &copy) != 0); /* no counters */
        ti[1] = s;
        CHECK(gz_twc_tally(ref, NULL, 0, two, ti, 2, rn, MAXR, pn, MAXR, &copy) == 0);
        CHECK(copy.n_record == 2 && rn[0] == 2 && rn[1] == 3 && copy.n_penalty == 1 && pn[0] == s);
        CHECK(!copy.has_payouts && !copy.has_leaf && !copy.off_device && !copy.synced && !copy.failed);
        /* the factory blobs: the payouts of the lowest live j listing the channel, with no gap below */
        memset(fbs, 0, sizeof fbs);
        fbs[0].j = 0, fbs[0].status = GZ_TWM_FB_LIVE, fbs[0].held = HELDREC, fbs[0].held_len = HELDLEN;
        fbs[0].n_chan = 1;
        memcpy(fbs[0].chan[0].ref, ref, 8);
        CHECK(gz_twc_tally(ref, fbs, 1, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts && copy.has_leaf);
        CHECK(memcmp(copy.payouts_hash, need.payouts_hash, 32) == 0 && memcmp(copy.leaf_txid, need.leaf_txid, 32) == 0);
        fbs[0].held_len = HELDLEN - 1u;   /* cut short: hashed, no leaf */
        CHECK(gz_twc_tally(ref, fbs, 1, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts && !copy.has_leaf);
        fbs[0].held_len = 0;              /* live with no record: none */
        CHECK(gz_twc_tally(ref, fbs, 1, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts);
        fbs[0].held_len = HELDLEN;
        CHECK(gz_twc_tally(ref2, fbs, 1, NULL, NULL, 0, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts); /* not listed */
        fbs[0].n_chan = 2;                /* listed second */
        memcpy(fbs[0].chan[1].ref, ref2, 8);
        CHECK(gz_twc_tally(ref2, fbs, 1, NULL, NULL, 0, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts);
        fbs[0].n_chan = 1;
        fbs[0].j = 1;                     /* a blob that is not its j's */
        CHECK(gz_twc_tally(ref, fbs, 1, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts);
        /* j = 0 missing, the live blob at j = 1: a gap */
        fbs[1] = fbs[0];
        memset(&fbs[0], 0, sizeof fbs[0]);
        CHECK(gz_twc_tally(ref, fbs, 2, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts);
        fbs[0].status = 7;                /* neither live nor a tombstone */
        CHECK(gz_twc_tally(ref, fbs, 2, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts);
        fbs[0].status = GZ_TWM_FB_ENDED;  /* a tombstone below: it counts */
        CHECK(gz_twc_tally(ref, fbs, 2, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts);
        CHECK(memcmp(copy.payouts_hash, need.payouts_hash, 32) == 0);
        CHECK(gz_twc_tally(ref, fbs, 1, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && !copy.has_payouts); /* not read back */
        /* two live blobs listing the channel: the lower one's */
        fbs[2] = fbs[1];
        fbs[2].j = 2;
        fbs[2].held_len = HELDLEN - 1u;
        CHECK(gz_twc_tally(ref, fbs, 3, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts && copy.has_leaf &&
              memcmp(copy.payouts_hash, need.payouts_hash, 32) == 0);
        /* a tombstone is never the payouts, whatever it carries */
        fbs[2] = fbs[1];
        fbs[2].j = 2;
        fbs[1].status = GZ_TWM_FB_ENDED;
        fbs[1].held_len = HELDLEN - 1u;
        CHECK(gz_twc_tally(ref, fbs, 3, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts && copy.has_leaf);
        fbs[1] = fbs[2];
        fbs[1].j = 1;
        /* a gap above the live blob does not matter */
        memset(&fbs[2], 0, sizeof fbs[2]);
        CHECK(gz_twc_tally(ref, fbs, 3, two, ti, 1, rn, MAXR, pn, MAXR, &copy) == 0 && copy.has_payouts);
    }
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    ENT = calloc(MAXR, sizeof *ENT);
    if (!ENT) return 1;
    RUN_COUNTED(the_run);
    if (NENT >= 4) {
        RUN_COUNTED(state_blobs);
        RUN_COUNTED(tower_acts);
        RUN_COUNTED(fixed_fields);
        RUN_COUNTED(backup_blobs);
        RUN_COUNTED(folder_copy);
        RUN_COUNTED(copy_refusals);
        RUN_COUNTED(counter_bound);
    }
    sim_free(&S);
    free(ENT);
    secp256k1_context_destroy(ctx);
    return check_done();
}
