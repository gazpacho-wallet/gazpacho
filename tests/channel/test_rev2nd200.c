/* rev2nd200 M-2: the penalty file's room ends a channel's life after a few
 * hundred revocations (fewer with payments in flight). Each revocation adds
 * one entry; chanpart.c's room() refuses every message but a revocation once
 * gz_chw_room(f, 2) fails. Asserted: a channel takes at least 1,000
 * revocations at zero payments, and at least 1,000 with two payments in
 * flight at each. Under the ladder profile (spec/channel.md 10.3a, SL2-B6c)
 * an entry is what the member really holds: the to_local's four rungs (the
 * script path, 297 bytes each), and per payment one first-stage rung and
 * four second-stage rungs (the key path, 166 bytes each): 4 and 14 rungs.
 *
 * The fullest case (rev306a L4): with 4 payments in flight each way at
 * every revocation (44 rungs an entry), the rung count binds first, at
 * (14,336 - 2 x 44) / 44, so the channel freezes after exactly 324
 * revocations (D-penladder-11). Frozen means (channel.md 10.3a "The
 * penalty file's bound"): the member's node takes no step that may sign a
 * new host commitment (payments and invoices refused `not_live`, every
 * channel message but a revocation dropped, no reconnection); the money is
 * safe (every revoked state stays watched, the latest commitment is held
 * signed, pending payments are claimed on chain by the exit engine at their
 * go-on-chain heights); the channel is unusable until the member leaves or
 * the factory ends, or the penalty file's disk storage (SL2-B7) lifts the
 * bound. */
#include "gazpacho/channel_watch.h"
#include "../check.h"

#include <stdio.h>
#include <string.h>

static gz_chw_file_t F;

/* One rung of a ladder: a one-input segwit transaction's first 48 bytes
 * (version, marker and flag, the outpoint, nSequence) as the file's shape
 * check reads them, at its real signed length. */
static void rung(gz_ch_penalty_signed_t *q, uint8_t target, uint8_t htlc, const uint8_t prev[32], uint32_t vout,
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
    q->fee = 1500u << k;   /* 10, 20, 40, 80 sat/vB: rising, at most half */
    q->out_value = q->in_value - q->fee;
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

static uint32_t revocations_until_frozen(uint32_t payments)
{
    static gz_ch_penalty_signed_t p[GZ_CH_MAX_PENALTY];
    uint8_t funding[32], commit[32], htx[32];
    uint32_t i, k, h, n;
    memset(funding, 0xf0, 32);
    gz_chw_init(&F, funding, 0);
    for (i = 0; gz_chw_room(&F, 2); i++) {
        memset(commit, 0, 32);
        commit[0] = (uint8_t)i;
        commit[1] = (uint8_t)(i >> 8);
        n = 0;
        for (k = 0; k < GZ_CH_LADDER_RUNGS; k++) rung(&p[n++], 0, 0, commit, 0, k, 297);
        for (h = 0; h < payments; h++) {
            rung(&p[n++], 1, (uint8_t)h, commit, 2 + h, 0, 166);
            memcpy(htx, commit, 32);
            htx[2] = (uint8_t)(h + 1);
            for (k = 0; k < GZ_CH_LADDER_RUNGS; k++) rung(&p[n++], 2, (uint8_t)h, htx, 0, k, 166);
        }
        if (gz_chw_add(&F, i, p, n) != GZ_CHW_OK) break;
    }
    CHECK(!gz_chw_room(&F, 2));   /* ended by the room, never by a refused add */
    return i;
}

int main(void)
{
    uint32_t zero = revocations_until_frozen(0), two = revocations_until_frozen(2);
    uint32_t eight = revocations_until_frozen(GZ_CH_MAX_PENDING);
    printf("revocations before the channel freezes: %u at zero payments, %u with two payments in flight, "
           "%u with eight (4 each way)\n",
           zero, two, eight);
    CHECK(zero >= 1000);
    CHECK(two >= 1000);
    /* the fullest: the rung count binds, (GZ_CHW_MAX_PEN - 2 x 44) / 44 rounded up */
    CHECK(GZ_CH_MAX_PENALTY == 44 && F.n_entries == eight && F.n_pen == eight * 44u);
    CHECK(eight == (GZ_CHW_MAX_PEN - 2u * GZ_CH_MAX_PENALTY + GZ_CH_MAX_PENALTY - 1u) / GZ_CH_MAX_PENALTY);
    CHECK(eight == 324);
    return check_done();
}
