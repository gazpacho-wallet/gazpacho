/* SL2-B6c: the penalty ladder profile (spec/channel.md 4.6, 7.5, 10.3,
 * 10.3a, 11.2; exit.md 5.4, CH-17, CH-25, P5; the pensize study's option 7,
 * owner 2026-12-17). Built on tentative owner decisions (2026-12-07); to be
 * compared with the owner's final answers.
 *
 *   1. sizes: state_blob_size is 9,216 bytes (the owner's hard condition:
 *      at most 10,240), the fullest revoked state's ladders fit it as the
 *      tower's own builder encodes them and pass the tower's checks, and
 *      1,000 ordinary payments, counted as the simulator revokes them (20,
 *      scaled), store at most 20.5 MB of state blobs on a tower; with the
 *      backup blobs the tower client seals, 20,544,000 bytes in all (above
 *      that line, stated for the owner, D-penladder-4);
 *   2. the ladders of the fullest state: rates, fees, locks, the half cap,
 *      every signature, the order the watch and the tower use;
 *   3. the half-value cut at its edges (to_local and payment outputs);
 *   4. a chain race over the signed bytes (finding 3 of the study, verified
 *      adversarially): a locked member, markets of 5, 15, 40, 150 and 250
 *      sat/vB, the host winning or losing the first race at every stage,
 *      the watcher starting late, fee spikes; no rung is mined before its
 *      lock. One rung on target 1 loses nothing a full target-1 ladder would
 *      have recovered, only delays it while the host never publishes its
 *      HTLC transaction;
 *   5. the watch's broadcasts and the shape checks (gz_ch_ladders_ok).
 *
 * The chain model: a transaction spending an output confirmed at height c
 * may be mined at height h >= c + 1 when h - c is at least its BIP 68 lock
 * (read from the signed bytes' nSequence), and is mined at the first such
 * block whose market rate it meets, the highest rung the watcher has sent
 * first (each replaces the one below). The host's own spends (its HTLC
 * transaction with a child at any rate, its delayed paths at c + W) win
 * every tie. The simulator opens the gate to run payments; nothing in the
 * program opens it. */
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/channel_watch.h"
#include "gazpacho/tower.h"
#include "gazpacho/tower_member.h"
#include "../check.h"
#include "sim_channel.h"

#include <secp256k1.h>
#include <stdlib.h>
#include <string.h>

static secp256k1_context *ctx;
static sim_t S;
static gz_ch_penalty_scratch_t pen_sc;

#define W_CH 144u                   /* ch_world's W */
#define L_CH 118u                   /* W - B - A - M - ceil(A/2) at 4.3's constants */
#define SEND_BY (W_CH - 23u)
#define RUSH 3u

static const uint64_t RATES[4] = {10000, 20000, 50000, 200000};

static uint64_t fee_at(uint64_t rate, uint64_t vsize) { return (rate * vsize + 999) / 1000; }

static void hash_of(uint8_t pre[32], uint8_t h[32], int k)
{
    memset(pre, 0, 32);
    pre[0] = (uint8_t)k;
    pre[1] = 0x1d;
    gz_ch_sha256(pre, 32, h);
}

static const sim_pf_t *pf_of(const sim_node_t *nd, uint64_t n)
{
    uint32_t i;
    for (i = 0; i < nd->n_pf; i++)
        if (nd->pf[i].n == n) return &nd->pf[i];
    return NULL;
}

/* nSequence of a signed one-input segwit penalty */
static uint32_t seq_of(const gz_ch_penalty_signed_t *p)
{
    return (uint32_t)p->raw[44] | (uint32_t)p->raw[45] << 8 | (uint32_t)p->raw[46] << 16 | (uint32_t)p->raw[47] << 24;
}

static uint32_t lock_of(const gz_ch_penalty_signed_t *p)
{
    uint32_t s = seq_of(p);
    return (s & 0x80000000u) ? 0u : (s & 0xFFFFu);
}

/* The member receives 400,000, then 4 payments each way are pending in
 * the host's commitment n (`in` sat each to the member, `out` sat each from
 * it), and one more update revokes n. Returns n. */
static uint64_t full_state_revoked(uint64_t in, uint64_t out)
{
    uint8_t pre[32], hs[32], p0[32];
    uint64_t n;
    int k;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    hash_of(pre, hs, 1);
    CHECK(sim_call_add(&S, &S.host, 400000, hs, 700) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(sim_call_fulfill(&S, &S.member, 0, pre) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    for (k = 0; k < 4; k++) {
        hash_of(pre, hs, 10 + k);
        if (k == 0) memcpy(p0, pre, 32);
        CHECK(sim_call_add(&S, &S.host, in, hs, 720 + (uint32_t)k) == GZ_CHE_OK);
        hash_of(pre, hs, 20 + k);
        CHECK(sim_call_add(&S, &S.member, out, hs, 740 + (uint32_t)k) == GZ_CHE_OK);
    }
    CHECK(sim_sync(&S) == 0);
    /* 7.5: a fifth each way is refused, before anything is signed */
    hash_of(pre, hs, 30);
    CHECK(sim_call_add(&S, &S.member, out, hs, 760) == GZ_CHE_E_REFUSED);
    n = S.host.e->p.own_n;
    CHECK(S.host.e->p.own_state.n_htlcs == 8);
    CHECK(sim_call_fulfill(&S, &S.member, 1, p0) == GZ_CHE_OK);
    CHECK(sim_sync(&S) == 0);
    CHECK(S.member.e->p.other_revoked >= n);
    return n;
}

/* ---- 1 and 2: the fullest state, its sizes and its ladders ---- */

/* The penalties as the tower's records: one per ladder, rungs lowest first. */
static size_t to_records(const sim_pf_t *pf, gz_tw_record_in *recs)
{
    size_t nr = 0;
    uint32_t i = 0;
    while (i < pf->count) {
        gz_tw_record_in *r = &recs[nr++];
        const gz_ch_penalty_signed_t *a = &pf->pen[i];
        memset(r, 0, sizeof *r);
        r->kind = GZ_TW_KIND_LADDER;
        r->ladder.target = a->target;
        memcpy(r->ladder.spent_txid, a->prev_txid, 32);
        r->ladder.spent_vout = a->prev_vout;
        while (i < pf->count && pf->pen[i].target == a->target && pf->pen[i].htlc == a->htlc) {
            r->ladder.rung[r->ladder.n_rungs] = pf->pen[i].raw;
            r->ladder.rung_len[r->ladder.n_rungs] = pf->pen[i].len;
            r->ladder.n_rungs++;
            i++;
        }
    }
    return nr;
}

static void fullest(void)
{
    static gz_ch_commit_t c;
    static gz_ch_htlc_tx_t h[GZ_CH_MAX_HTLC];
    static gz_tw_record_in recs[64];
    static gz_tw_parsed parsed;
    static uint8_t blob[16384];
    static uint8_t enc[GZ_CHPF_MAX_ENTRY];
    static gz_chpf_entry_t ent, back;
    const sim_pf_t *pf;
    gz_ch_state_t st;
    gz_tw_header hd = {1, SEND_BY, RUSH};
    uint32_t nh = 0, i, size = gz_ch_state_blob_size(), t[3] = {0, 0, 0};
    size_t nr, len = 0;
    uint64_t n = full_state_revoked(50000, 45000);
    pf = pf_of(&S.member, n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    /* the owner's hard condition (2026-12-17): at most 10,240 bytes */
    CHECK(size == 9216 && size <= 10240);
    CHECK(gz_ch_ladder_L(W_CH) == L_CH && gz_ch_ladder_L(26) == 0 && gz_ch_ladder_L(28) == 0 && gz_ch_ladder_L(29) == 3);
    st = pf->state;
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(gz_ch_build_htlc_txs(ctx, &st, &c, h, GZ_CH_MAX_HTLC, &nh) == GZ_CH_OK && nh == 8);
    /* every ladder full: 4 + 8 x (1 + 4) = 44 rungs, the most a state has */
    CHECK(pf->count == GZ_CH_MAX_PENALTY && GZ_CH_MAX_PENALTY == 44);
    for (i = 0; i < pf->count; i++) {
        const gz_ch_penalty_signed_t *p = &pf->pen[i];
        uint32_t k = 0, kept;
        while (k < i && (pf->pen[i - k - 1].target == p->target && pf->pen[i - k - 1].htlc == p->htlc)) k++;
        kept = p->target == 1 ? 1u : 4u;
        t[p->target]++;
        /* the payout script only; the fee from the swept value, at its rung's rate, never above half */
        CHECK(p->out_value + p->fee == p->in_value && p->fee == fee_at(RATES[k], p->vsize));
        CHECK(p->fee <= p->in_value / 2);
        CHECK(p->raw[0] == 3 && p->raw[1] == 0 && p->raw[2] == 0 && p->raw[3] == 0);   /* version 3 */
        /* rung 0 no lock; rung k floor(k L / 3) blocks, as the tower computes it */
        CHECK(lock_of(p) == (k == 0 ? 0u : (uint32_t)(k * L_CH / (kept - 1u))));
        CHECK(lock_of(p) == gz_tw_lock(k, kept, SEND_BY, RUSH));
        CHECK(k > 0 || seq_of(p) == 0xFFFFFFFFu);
        if (p->target == 0) CHECK(memcmp(p->prev_txid, c.txid, 32) == 0 && p->in_value == c.host_main);
        if (p->target == 1) CHECK(memcmp(p->prev_txid, c.txid, 32) == 0 && c.kind[p->prev_vout] == GZ_CH_OUT_HTLC);
        if (p->target == 2) {
            uint32_t j, found = 0;
            for (j = 0; j < pf->n_htlc_txid; j++) found |= memcmp(p->prev_txid, pf->htlc_txid[j], 32) == 0;
            CHECK(found && p->prev_vout == 0);
        }
    }
    CHECK(t[0] == 4 && t[1] == 8 && t[2] == 32);
    /* the locks: 0, 39, 78, 118 */
    CHECK(lock_of(&pf->pen[1]) == 39 && lock_of(&pf->pen[2]) == 78 && lock_of(&pf->pen[3]) == 118);
    /* the order the watch, the file and the tower take (gz_ch_ladders_ok) */
    CHECK(gz_ch_ladders_ok(pf->pen, pf->count));
    /* the tower's builder: 17 ladders fit state_blob_size exactly padded,
     * parse back and pass the tower's own checks */
    nr = to_records(pf, recs);
    CHECK(nr == 17);
    CHECK(gz_tw_blob_build(&hd, recs, nr, size, blob) == 0);
    CHECK(gz_tw_blob_build(&hd, recs, nr, size - 1024u, blob) != 0);   /* and needs the 9 KiB */
    CHECK(gz_tw_blob_parse(blob, size, &parsed) == GZ_TW_PARSE_OK && parsed.n_ladders == 17);
    for (i = 0; i < parsed.n_ladders && i < 17; i++) {
        const gz_ch_penalty_signed_t *a = NULL;
        uint32_t j;
        CHECK(parsed.ladder_ok[i]);
        CHECK(gz_tw_check_structure(&parsed.ladder[i], c.txid) == GZ_TW_CHECK_OK);
        for (j = 0; j < pf->count && !a; j++)
            if (pf->pen[j].target == parsed.ladder[i].target && memcmp(pf->pen[j].prev_txid, parsed.ladder[i].spent_txid, 32) == 0 &&
                pf->pen[j].prev_vout == parsed.ladder[i].spent_vout)
                a = &pf->pen[j];
        CHECK(a != NULL);
        if (a) CHECK(gz_tw_check_fees(&parsed.ladder[i], a->in_value, 1000) == GZ_TW_CHECK_OK);
    }
    /* the penalty file holds the fullest entry and gives it back */
    memset(&ent, 0, sizeof ent);
    ent.n = n;
    memcpy(ent.trigger, c.txid, 32);
    memcpy(ent.funding_txid, st.funding_txid, 32);
    ent.n_pen = pf->count;
    memcpy(ent.pen, pf->pen, sizeof ent.pen);
    CHECK(gz_chpf_encode(&ent, enc, sizeof enc, &len) == GZ_CHPF_OK && len <= GZ_CHPF_MAX_ENTRY);
    CHECK(gz_chpf_decode(enc, len, &back) == GZ_CHPF_OK && back.n_pen == 44 &&
          memcmp(back.pen[43].raw, pf->pen[43].raw, pf->pen[43].len) == 0);
    sim_free(&S);
}

/* ---- 1: 1,000 ordinary payments on a tower ---- */

/* The backup blob a revocation stores (watchtower.md 2.4), sealed by the
 * tower client's own code: the channel's CH-19 fixed fields as 2.4 lists
 * them (150 bytes) and `n` entries the tower has not acknowledged. Returns
 * the bytes the tower keeps (ciphertext and tag), 0 on a failure. */
static size_t backup_bytes_of(const gz_che_t *e, size_t n)
{
    static gz_twm_secret_entry ents[64];
    gz_che_record_t r;
    gz_twm_bk b;
    uint8_t fixed[160], root[32], tower_key[33], loc[16], *blob = NULL;
    size_t o = 0, len = 0, i;
    gz_che_record(e, &r);
    memcpy(fixed + o, &r.chan_index, 4), o += 4;
    memcpy(fixed + o, &r.epoch, 4), o += 4;
    memcpy(fixed + o, r.host_delayed, 33), o += 33;
    memcpy(fixed + o, r.host_payment, 33), o += 33;
    fixed[o++] = r.use_revocation_leaf;
    memcpy(fixed + o, &r.to_self_delay, 4), o += 4;
    memcpy(fixed + o, r.funding_txid, 32), o += 32;
    memcpy(fixed + o, &r.funding_vout, 4), o += 4;
    fixed[o++] = r.payout_len;
    memcpy(fixed + o, r.payout_script, 34), o += 34;
    memset(&b, 0, sizeof b);
    memset(root, 1, sizeof root);
    memset(tower_key, 2, sizeof tower_key);
    tower_key[0] = 2;
    b.fixed = fixed;
    b.fixed_len = o;
    for (i = 0; i < n && i < 64; i++) {
        ents[i].number = i;
        memset(ents[i].secret, (int)i, 32);
    }
    b.n = n;
    b.e = ents;
    b.highest = n;
    if (o != 150 || n > 64 || gz_twm_bk_seal(root, tower_key, 0, &b, &blob, &len, loc) != 0) len = 0;
    free(blob);
    return len;
}

static void thousand(void)
{
    static gz_tw_record_in recs[64];
    static uint8_t blob[16384];
    uint8_t pre[32], hs[32];
    uint32_t before, revoked, i, k, size = gz_ch_state_blob_size();
    uint64_t state_bytes, backup_bytes, total;
    size_t backup1, grow;
    gz_tw_header hd = {1, SEND_BY, RUSH};
    const uint32_t P = 20;
    CHECK(sim_init(&S, ctx, 1, 1));
    CHECK(sim_open(&S));
    before = S.member.n_pf;
    for (i = 0; i < P; i++) {   /* the host pays the member, one at a time */
        hash_of(pre, hs, 100 + (int)i);
        CHECK(sim_call_add(&S, &S.host, 10000, hs, 700) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
        CHECK(sim_call_fulfill(&S, &S.member, i, pre) == GZ_CHE_OK);
        CHECK(sim_sync(&S) == 0);
    }
    revoked = S.member.n_pf - before;
    /* two host revocations per payment (BOLT 2): the state before the add and the state with it */
    CHECK(revoked == 2 * P);
    /* every one of them fits state_blob_size, as the tower's builder pads it */
    for (k = before; k < S.member.n_pf; k++) {
        sim_pf_t tmp = S.member.pf[k];
        size_t nr = to_records(&tmp, recs);
        CHECK(gz_tw_blob_build(&hd, recs, nr, size, blob) == 0);
    }
    /* What a tower stores per 1,000 payments, measured over 20 (the rate of
     * revocations per payment above, times 1,000), every byte it keeps:
     *   - one state blob per revocation: state_blob_size plus its 16-byte tag;
     *   - one backup blob per revocation (watchtower.md 2.4), sealed here by
     *     the tower client's own code with one unacknowledged entry, as an
     *     acknowledging tower leaves it: 1,024 bytes padded plus the tag. It
     *     is the smallest a backup blob gets: with 19 entries unacknowledged
     *     it is still 1,040, from 20 it is 2,064 (the next power of two).
     * The owner's hard condition (2026-12-17, "about 20 MB"), as this PR
     * reads it, is 20.5 MB of state blobs; the line is kept. The total,
     * backup blobs included, is above it by 44,000 bytes (0.2 %): stated for
     * the owner (D-penladder-4), held here exactly so that any growth fails. */
    backup1 = backup_bytes_of(S.member.e, 1);
    CHECK(backup1 == 1024u + GZ_TW_TAG_LEN);
    CHECK(backup_bytes_of(S.member.e, 20) == 1024u + GZ_TW_TAG_LEN);
    grow = backup_bytes_of(S.member.e, 21);
    CHECK(grow == 2048u + GZ_TW_TAG_LEN);
    state_bytes = (uint64_t)revoked / P * 1000u * (size + GZ_TW_TAG_LEN);
    backup_bytes = (uint64_t)revoked / P * 1000u * backup1;
    total = state_bytes + backup_bytes;
    CHECK(state_bytes == 18464000u && state_bytes <= 20500000u);
    CHECK(backup_bytes == 2080000u);
    CHECK(total == 20544000u);
    printf("tower bytes per 1,000 payments: state blobs %llu (line 20,500,000), backup blobs %llu, "
           "total %llu (%s the line by %lld)\n",
           (unsigned long long)state_bytes, (unsigned long long)backup_bytes, (unsigned long long)total,
           total > 20500000u ? "above" : "within",
           (long long)total - 20500000ll);
    sim_free(&S);
}

/* ---- 3: the half-value cut at its edges ---- */

/* rev306a L1: no rung pays below the relay floor (0.1 sat/vB). A rung 0
 * that pays half and leaves 330 clears it from a to_local of 345 sat. With
 * P(r) below 330 (253 sat at R = 0.1 sat/vB) a state that holds the host's
 * floor on both commitments (L10, gz_ch_check_floor) still never comes
 * near: the host's output on the member's commitment is the smaller one (the
 * member's 330-sat keyed anchor against the host's 240-sat P2A, and a larger
 * commitment fee). Behind that, a to_local of 344 on the host's commitment
 * alone (a state the member never signs) gets no penalty at all rather than
 * one that cannot be sent, and 345 gets a rung 0 of 15 sat that leaves 330. */
static void host_alone(gz_ch_state_t *st, uint64_t to_local)
{
    static gz_ch_commit_t c;
    st->member_balance = 1000;
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    st->member_balance = 1000 + c.host_main - to_local;
    CHECK(gz_ch_build_commitment(ctx, st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK && c.host_main == to_local);
}

static void relay_floor(void)
{
    static gz_ch_penalty_t pen[GZ_CH_MAX_PENALTY];
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint8_t secret[32], point[33];
    uint32_t np = 7;
    uint64_t least;
    CHECK(chw_init(&S.w, ctx));
    CHECK(gz_sg_ch_host_secret(S.w.host.sg, secret, point) == GZ_SG_OK);
    chw_state(&S.w, &st, 1000);
    memcpy(st.pcp_host, point, 33);
    memcpy(st.pcp_member, point, 33);
    st.payout_reserve = 253;
    /* the least host to_local of any state that passes the floor: the
     * host's output on the member's commitment exactly at 330 */
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_MEMBER, &c) == GZ_CH_OK);
    st.member_balance += c.host_main - 330;
    CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_OK);
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    least = c.host_main;
    printf("the least host to_local of a state within the floor: %llu sat\n", (unsigned long long)least);
    CHECK(least >= 330u + 90u && least >= 345u);
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK);
    CHECK(np >= 1 && pen[0].target == 0 && pen[0].fee * 1000u >= GZ_CH_RELAY_RATE * pen[0].vsize);
    st.member_balance++;
    CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_E_FLOOR);   /* one sat more: L10 refuses it */
    /* the host's commitment alone at 345: rung 0 pays 15 sat at 145 vB, leaves 330 */
    host_alone(&st, 345);
    CHECK(gz_ch_check_floor(ctx, &st) == GZ_CH_E_FLOOR);   /* not a state the member signs */
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK && np == 1);
    CHECK(pen[0].target == 0 && pen[0].n_rungs == 1 && pen[0].vsize == 145 && pen[0].fee == 15 &&
          pen[0].fee == fee_at(GZ_CH_RELAY_RATE, pen[0].vsize) && pen[0].tx.out[0].value == 330);
    /* at 344 and 330: no rung could relay and leave 330, so none is built */
    host_alone(&st, 344);
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_E_ARG && np == 0);
    host_alone(&st, 330);
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_E_ARG && np == 0);
    chw_free(&S.w);
}

static gz_ch_err_t build_one(uint64_t to_local_target, uint64_t pay, gz_ch_penalty_t *pen, uint32_t *np)
{
    static gz_ch_commit_t c;
    gz_ch_state_t st;
    uint8_t secret[32], point[33];
    uint64_t base;
    CHECK(gz_sg_ch_host_secret(S.w.host.sg, secret, point) == GZ_SG_OK);
    chw_state(&S.w, &st, 1000);
    memcpy(st.pcp_host, point, 33);
    memcpy(st.pcp_member, point, 33);
    if (pay) {
        st.n_htlcs = 1;
        st.htlcs[0].amount = pay;
        st.htlcs[0].cltv_expiry = 800;
        st.htlcs[0].offered_by_host = 1;
        memset(st.htlcs[0].payment_hash, 7, 32);
    }
    if (to_local_target) {
        CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
        base = c.host_main;
        st.member_balance = 1000 + base - to_local_target;
    }
    CHECK(gz_ch_build_commitment(ctx, &st, GZ_CH_SIDE_HOST, &c) == GZ_CH_OK);
    CHECK(to_local_target == 0 || c.host_main == to_local_target);
    return gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, np, &pen_sc);
}

static void half_cut(void)
{
    static gz_ch_penalty_t pen[GZ_CH_MAX_PENALTY];
    struct {
        uint64_t amount;
        uint32_t rungs;
    } pay[] = {{2220, 1}, {4439, 1}, {4440, 2}, {11099, 2}, {11100, 3}, {44399, 3}, {44400, 4}};
    struct {
        uint64_t to_local, rungs, fee0;
    } tl[] = {{58000, 4, 1450}, {57999, 3, 1450}, {14500, 3, 1450}, {14499, 2, 1450}, {5800, 2, 1450},
              {5799, 1, 1450}, {2900, 1, 1450}, {2899, 1, 1449}, {2800, 1, 1400}, {1000, 1, 500}, {500, 1, 170}};
    uint32_t np = 0, i, k;
    gz_ch_state_t st;
    CHECK(chw_init(&S.w, ctx));
    /* payment outputs: the rungs that keep the fee at most half the value
     * (2 x ceil(rate x 111 vB)): 2,220 at 10, 4,440 at 20, 11,100 at 50, 44,400 at 200 */
    for (i = 0; i < sizeof pay / sizeof pay[0]; i++) {
        uint32_t t2 = 0, t1 = 0;
        CHECK(build_one(0, pay[i].amount, pen, &np) == GZ_CH_OK);
        for (k = 0; k < np; k++) {
            if (pen[k].target == 1) t1++;
            if (pen[k].target != 2) continue;
            CHECK(pen[k].n_rungs == pay[i].rungs && pen[k].fee <= pay[i].amount / 2 &&
                  pen[k].rate == RATES[pen[k].rung] && pen[k].fee == fee_at(RATES[pen[k].rung], pen[k].vsize));
            /* the locks spread over the rungs kept (4.6) */
            CHECK(pen[k].lock == (pen[k].rung == 0 ? 0u : pen[k].rung * L_CH / (pay[i].rungs - 1u)));
            t2++;
        }
        CHECK(t1 == 1 && t2 == pay[i].rungs);
    }
    /* below htlc_min the payment is trimmed: no ladder */
    CHECK(build_one(0, 2219, pen, &np) == GZ_CH_OK);
    for (k = 0; k < np; k++) CHECK(pen[k].target == 0);
    /* to_local: the same cut (2 x ceil(rate x 145 vB)), and rung 0 never
     * dropped: it pays at most half (owner, 2026-12-17) and leaves 330 */
    for (i = 0; i < sizeof tl / sizeof tl[0]; i++) {
        uint32_t t0 = 0;
        CHECK(build_one(tl[i].to_local, 0, pen, &np) == GZ_CH_OK);
        for (k = 0; k < np; k++) {
            if (pen[k].target != 0) continue;
            t0++;
            CHECK(pen[k].fee <= tl[i].to_local / 2 && pen[k].tx.out[0].value >= 330);
        }
        CHECK(t0 == tl[i].rungs && pen[0].fee == tl[i].fee0 && pen[0].tx.out[0].value == tl[i].to_local - tl[i].fee0);
    }
    /* outside the profile: another rung-0 rate, a delay too short for the locks */
    chw_state(&S.w, &st, 1000);
    {
        uint8_t secret[32], point[33];
        CHECK(gz_sg_ch_host_secret(S.w.host.sg, secret, point) == GZ_SG_OK);
        memcpy(st.pcp_host, point, 33);
        memcpy(st.pcp_member, point, 33);
    }
    st.penalty_rate = 20000;
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_E_PROFILE && np == 0);
    st.penalty_rate = 10000;
    st.W = 28;
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_E_PROFILE);
    st.W = 29;   /* L = 3: locks 1, 2, 3 */
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK && np == 4 &&
          pen[1].lock == 1 && pen[2].lock == 2 && pen[3].lock == 3);
    /* 7.5 and 11.2: eight payments are the most a state's penalties carry;
     * a ninth (the engine never lets one in) builds nothing */
    st.W = W_CH;
    for (i = 0; i < 9; i++) {
        st.htlcs[i].amount = 3000;
        st.htlcs[i].cltv_expiry = 800 + i;
        st.htlcs[i].offered_by_host = 1;
        memset(st.htlcs[i].payment_hash, (int)(0x40 + i), 32);
    }
    st.n_htlcs = 8;
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_OK);
    for (k = 0, i = 0; i < np; i++) k += pen[i].target == 1;
    CHECK(k == 8);
    st.n_htlcs = 9;
    CHECK(gz_ch_penalties(ctx, &st, S.w.payout, 34, pen, GZ_CH_MAX_PENALTY, &np, &pen_sc) == GZ_CH_E_PROFILE && np == 0);
    chw_free(&S.w);
}

/* ---- 4: the chain race over the signed bytes ---- */

#define NEVER 0xFFFFFFFFu
#define HORIZON 2000u

typedef struct {
    uint32_t n;
    uint32_t lock[4];
    uint64_t fee[4], vsize[4], value;
} mlad_t;

/* market(h): sat/kvB at block h */
typedef struct {
    uint64_t base, spike;
    uint32_t from, to;              /* spike in [from, to) */
} market_t;

static uint64_t market(const market_t *m, uint32_t h) { return h >= m->from && h < m->to ? m->spike : m->base; }

static int meets(const mlad_t *l, uint32_t k, uint64_t rate) { return l->fee[k] * 1000u >= rate * l->vsize[k]; }

/* One ladder against its output, confirmed at c. The watcher runs from
 * block `start` and sends every rung it holds; the mempool keeps the
 * highest one valid so far (a rung only replaces a lower one). The host's
 * own spend is mined at block `host_at` (NEVER: none) if no rung was mined
 * before. Returns the block a rung was mined and sets *k, or NEVER (the
 * host's, or nothing, by the horizon). */
static uint32_t race(const mlad_t *l, uint32_t c, uint32_t start, uint32_t host_at, const market_t *m, uint32_t *k)
{
    uint32_t h;
    int best = -1;
    for (h = c + 1; h < c + HORIZON; h++) {
        uint32_t j;
        if (h >= host_at) return NEVER;   /* the host wins the tie */
        if (h < start) continue;
        for (j = 0; j < l->n; j++)
            if (h - c >= l->lock[j] && (int)j > best) best = (int)j;   /* BIP 68: valid from c + lock */
        if (best >= 0 && meets(l, (uint32_t)best, market(m, h))) {
            *k = (uint32_t)best;
            CHECK(h - c >= l->lock[best]);   /* no rung before its lock */
            return h;
        }
    }
    return NEVER;
}

static void ladder_of(const sim_pf_t *pf, uint8_t target, uint8_t htlc, mlad_t *l)
{
    uint32_t i;
    memset(l, 0, sizeof *l);
    for (i = 0; i < pf->count; i++) {
        const gz_ch_penalty_signed_t *p = &pf->pen[i];
        if (p->target != target || (target != 0 && p->htlc != htlc)) continue;
        l->lock[l->n] = lock_of(p);
        l->fee[l->n] = p->fee;
        l->vsize[l->n] = p->vsize;
        l->value = p->in_value;
        l->n++;
    }
}

/* A target-1 ladder as a full one would be (the comparison of finding 3):
 * target 2's rates and locks on the payment output's own value. */
static void full_t1(const mlad_t *t1, const mlad_t *t2, mlad_t *f)
{
    *f = *t2;
    f->value = t1->value;
}

/* What the member gets from payment output (t1, t2): the payment output
 * confirmed at 0; the host's HTLC transaction mined at `host_htlc` unless
 * target 1 was first; its output then raced by target 2 against the host's
 * delayed path at + W. *stuck: neither side has spent the payment output by
 * the horizon. */
static uint64_t payment_outcome(const mlad_t *t1, const mlad_t *t2, uint32_t start, uint32_t host_htlc,
                                const market_t *m, int *stuck, uint64_t *host_got)
{
    uint32_t k = 0, h1, h2;
    *stuck = 0;
    *host_got = 0;
    h1 = race(t1, 0, start, host_htlc, m, &k);
    if (h1 != NEVER) return t1->value - t1->fee[k];
    if (host_htlc == NEVER) {
        *stuck = 1;   /* the host has no other spend of it: delayed, never lost */
        return 0;
    }
    h2 = race(t2, host_htlc, start > host_htlc ? start : host_htlc + 1, host_htlc + W_CH, m, &k);
    if (h2 != NEVER) return t2->value - t2->fee[k];
    *host_got = t2->value;
    return 0;
}

static void chain_race(void)
{
    static const uint64_t mk[] = {5000, 15000, 40000, 150000, 250000};
    static const uint32_t host_times[] = {NEVER, 1, 2, 39, 60, 117, 300};
    const sim_pf_t *pf;
    mlad_t t0, t1[8], t2[8];
    uint32_t i, j, s, p, shortfalls = 0, betters = 0;
    uint64_t n = full_state_revoked(50000, 45000);
    pf = pf_of(&S.member, n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    ladder_of(pf, 0, 0, &t0);
    for (p = 0; p < 8; p++) {
        ladder_of(pf, 1, pf->pen[4 + 5 * p].htlc, &t1[p]);
        ladder_of(pf, 2, pf->pen[4 + 5 * p].htlc, &t2[p]);
        /* the payment output is amount + 330 (4.5); its HTLC transaction moves the 330 to its anchor (5.3) */
        CHECK(t1[p].n == 1 && t2[p].n == 4 && t1[p].value == t2[p].value + 330u);
        CHECK(t2[p].value == (p < 4 ? 45000u : 50000u) || t2[p].value == (p < 4 ? 50000u : 45000u));
    }
    CHECK(t0.n == 4);
    for (i = 0; i < sizeof mk / sizeof mk[0]; i++) {
        market_t m = {mk[i], 0, 0, 0};
        /* the rung the market lets through: 10, 20, 50, 200; 250 none */
        uint32_t want = mk[i] <= 10000 ? 0 : mk[i] <= 20000 ? 1 : mk[i] <= 50000 ? 2 : mk[i] <= 200000 ? 3 : NEVER;
        uint32_t starts[2] = {1, L_CH};   /* the watcher at once, and late: as the top rung unlocks */
        for (s = 0; s < 2; s++) {
            uint32_t k = 0, h = race(&t0, 0, starts[s], W_CH, &m, &k);
            /* target 0: the to_local, against the host's delayed path at W */
            if (want == NEVER) {
                CHECK(h == NEVER);   /* above the top rung all of W: the host keeps it (the residual, 10.3a) */
            } else {
                uint32_t at = t0.lock[want] > starts[s] ? t0.lock[want] : starts[s];
                CHECK(h != NEVER && (s == 1 ? k >= want : k == want) && h == (at ? at : 1));
                CHECK(h < W_CH && t0.value - t0.fee[k] >= t0.value / 2);
            }
            for (p = 0; p < 8; p++)
                for (j = 0; j < sizeof host_times / sizeof host_times[0]; j++) {
                    mlad_t f;
                    int stuck = 0, fstuck = 0;
                    uint64_t host_got = 0, fhost = 0;
                    uint64_t got = payment_outcome(&t1[p], &t2[p], starts[s], host_times[j], &m, &stuck, &host_got);
                    uint64_t fgot;
                    full_t1(&t1[p], &t2[p], &f);
                    fgot = payment_outcome(&f, &t2[p], starts[s], host_times[j], &m, &fstuck, &fhost);
                    if (want == NEVER) {
                        /* above every rung: the host takes the second stage, or nobody spends it */
                        CHECK(got == 0 && (host_times[j] == NEVER ? stuck : host_got == t2[p].value));
                        continue;
                    }
                    /* a locked member recovers the payment whenever the host publishes its HTLC
                     * transaction, at any block: never the host's */
                    CHECK(host_got == 0);
                    if (host_times[j] != NEVER) CHECK(got > 0 && got >= t2[p].value / 2);
                    /* finding 3: one rung on target 1 recovers what a full target-1 ladder would;
                     * or (the host never publishing, the market above 10) leaves the output
                     * unspent for later, which the host cannot take; or, the market above 10
                     * and the host publishing its HTLC transaction after the full ladder's
                     * rung would have confirmed, recovers it at the second stage, short by
                     * exactly the 330-sat anchor the HTLC transaction moves to its
                     * broadcaster (5.3; D-penladder-1). Never more than that. */
                    {
                        /* better, with a late watcher: the full ladder's top rung is unlocked and
                         * pays 200 sat/vB; the one rung is mined at 10, or the host's HTLC
                         * transaction comes and the second stage pays the market's rung */
                        int better = got > fgot && starts[s] == L_CH && fgot == t1[p].value - t2[p].fee[3] &&
                                     (got == t1[p].value - t1[p].fee[0] ||
                                      (host_times[j] != NEVER && got == t2[p].value - t2[p].fee[want]));
                        if (host_times[j] == NEVER) {
                            CHECK(got == fgot || better || (stuck && want > 0 && fgot > 0));
                        } else {
                            CHECK(got == fgot || better ||
                                  (want > 0 && got + 330u == fgot && fgot == t1[p].value - t2[p].fee[want] &&
                                   got == t2[p].value - t2[p].fee[want]));
                            if (got < fgot) shortfalls++;
                        }
                        if (better) betters++;
                    }
                    if (want == 0 && starts[s] == 1 && host_times[j] != 1)
                        CHECK(got == t1[p].value - t1[p].fee[0]);   /* won at the first stage */
                }
        }
    }
    /* the 330-sat difference happens (market above 10, host late), so the
     * comparison above is not vacuous */
    CHECK(shortfalls > 0 && betters > 0);
    printf("  first-stage one rung vs full ladder: %u races 330 sat short, %u better, none other\n", shortfalls, betters);
    /* spikes: the market at 150 for the first 100 blocks, then 5: rung 2 (50)
     * is in the mempool when it falls and is mined then */
    {
        market_t m = {5000, 150000, 1, 100};
        uint32_t k = 0, h = race(&t0, 0, 1, W_CH, &m, &k);
        CHECK(h == 100 && k == 2 && t0.value - t0.fee[2] > 0);
        /* a spike at 250 from block 60 to the end of W: rung 0 was mined at once under a market of 5 */
        m.base = 5000;
        m.spike = 250000;
        m.from = 60;
        m.to = W_CH + 1;
        h = race(&t0, 0, 1, W_CH, &m, &k);
        CHECK(h == 1 && k == 0);   /* rung 0 at once: the spike comes too late */
        /* a spike from block 0: nothing until it ends, so the host wins at W */
        m.from = 0;
        h = race(&t0, 0, 1, W_CH, &m, &k);
        CHECK(h == NEVER);
        /* a rising market: 15 until block 50, then 150: rung 1 (20) is mined as it unlocks at 39 */
        {
            market_t a = {150000, 15000, 0, 50};
            h = race(&t0, 0, 1, W_CH, &a, &k);
            CHECK(h == 39 && k == 1);
        }
    }
    /* a watcher started after the host's delay: too late at any market */
    {
        market_t m = {5000, 0, 0, 0};
        uint32_t k = 0;
        CHECK(race(&t0, 0, W_CH, W_CH, &m, &k) == NEVER);
        CHECK(race(&t0, 0, W_CH - 1, W_CH, &m, &k) == W_CH - 1 && k == 3);   /* the top rung, unlocked since 118 */
    }
    sim_free(&S);
}

/* ---- 5: the watch's broadcasts, and the shape checks ---- */
static void watch_and_shape(void)
{
    static gz_chw_file_t F;
    static gz_ch_penalty_signed_t bad[GZ_CH_MAX_PENALTY];
    gz_chw_out_t o;
    const sim_pf_t *pf;
    uint32_t i, nb = 0, nw = 0;
    uint64_t n = full_state_revoked(50000, 45000);
    pf = pf_of(&S.member, n);
    CHECK(pf != NULL);
    if (!pf) {
        sim_free(&S);
        return;
    }
    gz_chw_init(&F, S.w.funding_txid, 0);
    CHECK(gz_chw_add(&F, n, pf->pen, pf->count) == GZ_CHW_OK);
    gz_chw_on_spend(&F, NULL, 0, S.w.funding_txid, 0, pf->txid, &o);
    CHECK(o.what == GZ_CHW_BREACH);
    for (i = 0; i < o.n_act; i++) {
        if (o.act[i].kind == GZ_CHW_ACT_BROADCAST) {
            const gz_chw_pen_t *q = &F.pen[o.act[i].pen];
            CHECK(q->target != 2);
            /* lowest first within a ladder */
            if (nb > 0 && q->target == 0) CHECK(F.pen[o.act[i].pen - 1].fee < q->fee);
            nb++;
        }
        if (o.act[i].kind == GZ_CHW_ACT_WATCH) nw++;
    }
    CHECK(nb == 4 + 8 && nw == 8);
    /* the host's HTLC transaction won one payment output's first race: its
     * second-stage ladder, all four rungs, lowest first */
    {
        const gz_chw_pen_t *t1 = &F.pen[4];
        gz_chw_out_t o2;
        uint64_t last = 0;
        CHECK(t1->target == 1);
        gz_chw_on_spend(&F, NULL, 0, t1->prev_txid, t1->prev_vout, F.pen[5].prev_txid, &o2);
        CHECK(o2.what == GZ_CHW_SECOND_STAGE && o2.n_act == 4);
        for (i = 0; i < o2.n_act; i++) {
            const gz_chw_pen_t *q = &F.pen[o2.act[i].pen];
            CHECK(o2.act[i].kind == GZ_CHW_ACT_BROADCAST && q->target == 2 && q->htlc == t1->htlc && q->fee > last);
            last = q->fee;
        }
    }
    /* the shape checks: each change refused */
    CHECK(gz_ch_ladders_ok(pf->pen, pf->count));
    memcpy(bad, pf->pen, sizeof bad);
    bad[1] = pf->pen[2];
    bad[2] = pf->pen[1];   /* rungs out of order */
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    memcpy(bad, pf->pen, sizeof bad);
    bad[2].raw[44] = bad[1].raw[44];
    bad[2].raw[45] = bad[1].raw[45];   /* a lock not above the rung below's */
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    memcpy(bad, pf->pen, sizeof bad);
    bad[3].fee = bad[3].in_value / 2 + 1;
    bad[3].out_value = bad[3].in_value - bad[3].fee;   /* above half the value */
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* a rung below the relay floor (0.1 sat/vB), refused; exactly at it, taken */
    memcpy(bad, pf->pen, sizeof bad);
    bad[0].fee = fee_at(GZ_CH_RELAY_RATE, bad[0].vsize) - 1;
    bad[0].out_value = bad[0].in_value - bad[0].fee;
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    bad[0].fee++;
    bad[0].out_value--;
    CHECK(gz_ch_ladders_ok(bad, pf->count));
    memcpy(bad, pf->pen, sizeof bad);
    bad[0].raw[44] = 0x10;   /* rung 0 with a lock */
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    memcpy(bad, pf->pen, sizeof bad);
    CHECK(!gz_ch_ladders_ok(bad + 1, pf->count - 1));   /* a ladder that starts above its rung 0 */
    /* a second target-1 rung on one payment */
    memcpy(bad, pf->pen, sizeof bad);
    bad[5] = bad[4];
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* a fifth to_local rung */
    memcpy(bad, pf->pen, 4 * sizeof bad[0]);
    bad[4] = pf->pen[3];
    bad[4].fee++;
    bad[4].out_value--;
    bad[4].raw[44]++;
    CHECK(!gz_ch_ladders_ok(bad, 5));
    CHECK(gz_ch_ladders_ok(pf->pen, 4));   /* the to_local's ladder alone is a whole entry */
    /* a higher rung, its lock above, that pays no more */
    memcpy(bad, pf->pen, sizeof bad);
    bad[2].fee = bad[1].fee;
    bad[2].out_value = bad[2].in_value - bad[2].fee;
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* a second-stage ladder with no payment-output ladder before it */
    memcpy(bad, pf->pen, 4 * sizeof bad[0]);
    memcpy(&bad[4], &pf->pen[5], (pf->count - 5) * sizeof bad[0]);
    CHECK(!gz_ch_ladders_ok(bad, pf->count - 1));
    /* a payment-output rung spending another commitment */
    memcpy(bad, pf->pen, sizeof bad);
    CHECK(bad[4].target == 1);
    bad[4].prev_txid[0] ^= 1;
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* a rung whose output and fee do not add up to what it spends */
    memcpy(bad, pf->pen, sizeof bad);
    bad[1].out_value--;
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* a rung of the to_local's ladder on another output */
    memcpy(bad, pf->pen, sizeof bad);
    bad[2].prev_vout ^= 1;
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    /* one payment twice */
    memcpy(bad, pf->pen, sizeof bad);
    memcpy(&bad[9], &pf->pen[4], 5 * sizeof bad[0]);
    CHECK(!gz_ch_ladders_ok(bad, pf->count));
    CHECK(gz_chw_add(&F, n + 1, bad, pf->count) == GZ_CHW_E_ARG);
    sim_free(&S);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    RUN_COUNTED(fullest);
    RUN_COUNTED(thousand);
    RUN_COUNTED(half_cut);
    RUN_COUNTED(relay_floor);
    RUN_COUNTED(chain_race);
    RUN_COUNTED(watch_and_shape);
    secp256k1_context_destroy(ctx);
    return check_done();
}
