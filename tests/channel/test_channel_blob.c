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
 *   1. what a tower acting on a breach publishes is, byte for byte, every
 *      rung the member signed for that state, and it passes the tower's own
 *      checks; every state blob has one size, whatever was in flight; a
 *      blob opens only under its own trigger, and a changed byte is refused;
 *      no plaintext holds the host's revealed secret or the backup root;
 *   2. the backup blob a tower keeps gives back the CH-19 record: the fixed
 *      fields and every (n, secret) the tower had not acknowledged;
 *   3. a member restored from the seed's backup root and the folder alone
 *      holds what it can spend: the payouts and the leaf transaction byte
 *      for byte, every penalty of every revoked state byte for byte (and the
 *      exact state blob a tower holds can be rebuilt from them), a complete
 *      record; the folder counts (gz_chc_ack) through the last state, and
 *      stops counting at a state whose item is lost, or without the payouts;
 *   4. the decoders refuse what they must. */
#include "gazpacho/channel_copy.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/exit_engine.h"
#include "gazpacho/tower.h"
#include "gazpacho/tower_chan.h"
#include "gazpacho/tower_member.h"
#include "gazpacho/tree_import.h"
#include "../tree/tree_test.h"
#include "sim_channel.h"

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

/* The member writes the folder: the factory blob (j = 0) at the factory's
 * start, then one item per revocation (counter i = n), each with the
 * entries the folder has not acknowledged; a write in `lose` (bit n) is
 * lost and so not acknowledged, and the next item carries its entry. */
static uint8_t ROOT[32], FID[32];

static void write_folder(uint32_t lose, int with_factory)
{
    static uint8_t enc[GZ_CHPF_MAX_ENTRY];
    uint8_t fixed[GZ_TWC_FIXED_LEN], fkey[33], nonce[24], loc[16], *blob;
    uint64_t acked = GZ_CHE_NONE;
    size_t len, first, n, el;
    uint32_t i;
    gz_twm_fb fb;
    gz_twc_folder_key(FID, fkey);
    if (with_factory) {
        memset(&fb, 0, sizeof fb);
        fb.j = 0;
        fb.status = GZ_TWM_FB_LIVE;
        memcpy(fb.factory_id, FACTORY, 32);
        fb.held = HELDREC;
        fb.held_len = HELDLEN;
        fb.n_chan = 1;
        gz_twc_ref(&REC, fb.chan[0].ref);
        fb.chan[0].lo = 0;
        fb.chan[0].hi = NENT - 1u;
        memset(nonce, 0x6e, 24);
        CHECK(gz_twm_fb_seal(ROOT, fkey, nonce, &fb, &blob, &len, loc) == 0);
        folder_put(loc, blob, len);
    }
    for (i = 0; i < NENT; i++) {
        gz_che_record_t r = REC;
        gz_twc_copy c;
        r.revoked_high = i;
        n = gz_twc_unacked(SEC, i + 1u, acked, &first);
        memset(&c, 0, sizeof c);
        CHECK(gz_twc_backup(&r, FACTORY, SEC + first, n, fixed, &c.bk) == 0);
        CHECK(gz_chpf_encode(&ENT[i], enc, sizeof enc, &el) == GZ_CHPF_OK);
        c.pen = enc;
        c.pen_len = el;
        blob = NULL;
        CHECK(gz_twc_copy_seal(ROOT, FID, i, &c, &blob, &len, loc) == 0);
        if (lose >> i & 1u) {
            free(blob);
            continue;
        }
        folder_put(loc, blob, len);
        acked = i;
    }
}

/* A restored member: the backup root from its seed, the folder's id read in
 * the folder, nothing else. It scans the factory blobs, follows each live
 * one's channel to its items, and reads them until 8 are missing. */
typedef struct {
    gz_twm_fb fb;
    uint8_t *fbpt;
    gz_twc_copy item[MAXR];
    uint8_t *pt[MAXR];
    gz_che_record_t rec[MAXR];
    gz_chpf_entry_t pe[MAXR];
    gz_twm_secret_entry ent[MAXR][MAXR];
    size_t n_items;
    int have_fb;
} restored_t;

static void restore(const uint8_t root[32], restored_t *R)
{
    uint8_t fkey[33], loc[16];
    uint64_t i, missing = 0;
    const ffile_t *f;
    memset(R, 0, sizeof *R);
    gz_twc_folder_key(FID, fkey);
    gz_tw_fb_locator(root, fkey, 0, loc);
    if ((f = folder_get(loc)) && gz_twm_fb_open(root, fkey, 0, f->blob, f->len, &R->fb, &R->fbpt) == 0)
        R->have_fb = R->fb.status == GZ_TWM_FB_LIVE && R->fb.n_chan == 1;
    for (i = 0; missing < 8 && R->n_items < MAXR; i++) {
        uint8_t ref[8];
        size_t k = R->n_items;
        gz_twc_ref(&REC, ref);   /* a member without the factory blob still knows the guard's channels (R6) */
        if (R->have_fb) memcpy(ref, R->fb.chan[0].ref, 8);
        gz_twc_copy_locator(root, FID, ref, i, loc);
        if (!(f = folder_get(loc)) ||
            gz_twc_copy_open(root, FID, ref, i, f->blob, f->len, &R->item[k], R->ent[k], MAXR, &R->rec[k], &R->pe[k],
                             &R->pt[k]) != 0) {
            missing++;
            continue;
        }
        missing = 0;
        R->n_items++;
    }
}

static void restored_free(restored_t *R)
{
    size_t i;
    free(R->fbpt);
    for (i = 0; i < R->n_items; i++) free(R->pt[i]);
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
    int any = 0;
    need_of(&need);
    if (gz_twc_tally(R->have_fb ? R->fb.held : NULL, R->have_fb ? R->fb.held_len : 0, R->item, R->n_items, rn,
                     MAXR * MAXR, pn, MAXR, &copy) != 0)
        return -1;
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
    CHECK(make_held());
    memset(ROOT, 0x52, 32);
    memset(FID, 0xf0, 32);
    write_folder(0, 1);
    {
        /* sizes on the folder: the factory blob, then each state's item */
        size_t lo = (size_t)-1, hi = 0;
        for (i = 1; i < NFOLDER; i++) {
            if (FOLDER[i].len < lo) lo = FOLDER[i].len;
            if (FOLDER[i].len > hi) hi = FOLDER[i].len;
        }
        CHECK(NFOLDER == NENT + 1u && lo >= 1024u + 16u && hi <= 32768u + 16u);
        printf("folder copy: factory blob %zu bytes; state items %zu to %zu bytes (nothing in flight to the fullest state)\n",
               FOLDER[0].len, lo, hi);
    }
    restore(ROOT, &R);
    CHECK(R.have_fb && R.n_items == NENT);
    /* the payouts and the leaf transaction, byte for byte */
    CHECK(R.fb.held_len == HELDLEN && memcmp(R.fb.held, HELDREC, HELDLEN) == 0);
    CHECK(memcmp(R.fb.factory_id, FACTORY, 32) == 0);
    CHECK(gz_xe_held_decode(R.fb.held, R.fb.held_len, &HELD2) == 1);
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
    /* the folder counts, through the last revoked state */
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == NENT - 1u);
    restored_free(&R);
    /* another wallet's root reads nothing */
    {
        uint8_t other[32];
        memset(other, 0x53, 32);
        restore(other, &R);
        CHECK(!R.have_fb && R.n_items == 0);
        restored_free(&R);
    }
    folder_clear();

    /* the write of state 2 lost: item 3 carries entries 2 and 3, but the
     * penalty-file entry of state 2 is nowhere, so the folder counts through 1 */
    write_folder(1u << 2, 1);
    restore(ROOT, &R);
    CHECK(R.n_items == NENT - 1u);
    CHECK(R.item[2].bk.highest == 3 && R.item[2].bk.n == 2 && R.item[2].bk.e[0].number == 2 &&
          memcmp(R.item[2].bk.e[0].secret, SEC[2].secret, 32) == 0);
    CHECK(tally_ack(&R, &through, &why) == 1 && why == GZ_CHC_COUNTS && through == 1);
    restored_free(&R);
    folder_clear();

    /* the newest write lost: counts through the one before */
    write_folder(1u << (NENT - 1u), 1);
    restore(ROOT, &R);
    CHECK(tally_ack(&R, &through, &why) == 1 && through == NENT - 2u);
    restored_free(&R);
    folder_clear();

    /* no factory blob: the folder holds every penalty but not the payouts,
     * so it does not count (SL2-D2: the balance stays at the cap) */
    write_folder(0, 0);
    restore(ROOT, &R);
    CHECK(!R.have_fb && R.n_items == NENT);
    CHECK(tally_ack(&R, &through, &why) == 0 && why == GZ_CHC_NO_PAYOUTS && through == GZ_CHE_NONE);
    restored_free(&R);
    folder_clear();

    /* a tampered item does not open, and the folder counts only below it */
    write_folder(0, 1);
    for (i = 0; i < NFOLDER; i++) {
        uint8_t loc[16], ref[8];
        gz_twc_ref(&REC, ref);
        gz_twc_copy_locator(ROOT, FID, ref, 3, loc);
        if (memcmp(FOLDER[i].loc, loc, 16) == 0) FOLDER[i].blob[FOLDER[i].len / 2] ^= 0x10;
    }
    restore(ROOT, &R);
    CHECK(R.n_items == NENT - 1u);
    CHECK(tally_ack(&R, &through, &why) == 1 && through == 2);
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
    uint8_t fixed[GZ_TWC_FIXED_LEN], fkey[33], loc[16], loc2[16], ref[8], *blob = NULL, *opt = NULL;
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
    CHECK(len == gz_twm_pad_size(used) && len >= 1024);
    CHECK(gz_twc_copy_encode(&c, pt, len - 1, &i) != 0);
    CHECK(pt[0] == 1 && pt[used - el - 4] == (uint8_t)(el >> 24) && pt[used - 1] == enc[el - 1]);
    CHECK(gz_twc_copy_decode(pt, len, &back, got, MAXR, &rec, &pe) == 0);
    CHECK(back.bk.n == 2 && back.bk.highest == s && back.pen_len == el && memcmp(back.pen, enc, el) == 0 &&
          pe.n == s && pe.n_pen == ENT[s].n_pen);
    CHECK(gz_twc_copy_decode(pt, len, &back, got, 1, &rec, &pe) != 0);       /* entries beyond cap */
    CHECK(gz_twc_copy_decode(pt, len - 1, &back, got, MAXR, &rec, &pe) != 0); /* not the padded size */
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
    /* sealed: its own key; another ref, counter or folder does not open it */
    memset(ROOT, 0x52, 32);
    memset(FID, 0xf0, 32);
    CHECK(gz_twc_copy_seal(ROOT, FID, 9, &c, &blob, &len, loc) == 0);
    gz_twc_ref(&REC, ref);
    gz_twc_copy_locator(ROOT, FID, ref, 9, loc2);
    CHECK(memcmp(loc, loc2, 16) == 0);
    ref[7] ^= 1;   /* another channel, the same counter */
    gz_twc_copy_locator(ROOT, FID, ref, 9, loc2);
    CHECK(memcmp(loc, loc2, 16) != 0);
    ref[7] ^= 1;
    /* not the tower's backup-blob locator or key for the same folder key, ref and counter */
    gz_twc_folder_key(FID, fkey);
    CHECK(fkey[0] == 0 && memcmp(fkey + 1, FID, 32) == 0);
    gz_tw_backup_locator(ROOT, fkey, ref, 9, loc2);
    CHECK(memcmp(loc, loc2, 16) != 0);
    {
        gz_twm_bk bk;
        uint8_t *bpt = NULL;
        CHECK(gz_twm_bk_open(ROOT, fkey, ref, 9, blob, len, &bk, got, MAXR, &bpt) != 0);
        free(bpt);
    }
    CHECK(gz_twc_copy_open(ROOT, FID, ref, 9, blob, len, &back, got, MAXR, &rec, &pe, &opt) == 0 && opt);
    free(opt);
    opt = NULL;
    CHECK(gz_twc_copy_open(ROOT, FID, ref, 8, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    ref[7] ^= 1;
    CHECK(gz_twc_copy_open(ROOT, FID, ref, 9, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    ref[7] ^= 1;
    FID[5] ^= 1;
    CHECK(gz_twc_copy_open(ROOT, FID, ref, 9, blob, len, &back, got, MAXR, &rec, &pe, &opt) != 0 && !opt);
    FID[5] ^= 1;
    free(blob);
    /* the tally: two channels in one call, arrays too short, a held record that does not decode */
    {
        gz_twc_copy two[2];
        two[0] = c;
        two[1] = c;
        two[1].bk.ref[7] ^= 1;
        CHECK(gz_twc_tally(NULL, 0, two, 2, rn, MAXR, pn, MAXR, &copy) != 0);
        two[1] = c;
        CHECK(gz_twc_tally(NULL, 0, two, 2, rn, 1, pn, MAXR, &copy) != 0);
        two[1].bk.highest = s + 1u;   /* a second state: two penalty-file entries */
        CHECK(gz_twc_tally(NULL, 0, two, 2, rn, MAXR, pn, 1, &copy) != 0);
        CHECK(gz_twc_tally(NULL, 0, two, 2, rn, MAXR, pn, 2, &copy) == 0 && copy.n_penalty == 2);
        two[1] = c;
        CHECK(gz_twc_tally(NULL, 0, two, 2, rn, MAXR, pn, MAXR, &copy) == 0);
        CHECK(copy.n_record == 2 && rn[0] == 2 && rn[1] == 3 && copy.n_penalty == 1 && pn[0] == s);
        CHECK(!copy.has_payouts && !copy.has_leaf && !copy.off_device && !copy.synced && !copy.failed);
        CHECK(gz_twc_tally(HELDREC, HELDLEN - 1u, two, 1, rn, MAXR, pn, MAXR, &copy) == 0);   /* cut short */
        CHECK(copy.has_payouts && !copy.has_leaf);
        CHECK(gz_twc_tally(HELDREC, HELDLEN, two, 1, rn, MAXR, pn, MAXR, &copy) == 0);
        CHECK(copy.has_payouts && copy.has_leaf);
        {
            gz_chc_need_t need;
            need_of(&need);
            CHECK(memcmp(copy.payouts_hash, need.payouts_hash, 32) == 0 &&
                  memcmp(copy.leaf_txid, need.leaf_txid, 32) == 0);
        }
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
        RUN_COUNTED(fixed_fields);
        RUN_COUNTED(backup_blobs);
        RUN_COUNTED(folder_copy);
        RUN_COUNTED(copy_refusals);
    }
    sim_free(&S);
    free(ENT);
    secp256k1_context_destroy(ctx);
    return check_done();
}
