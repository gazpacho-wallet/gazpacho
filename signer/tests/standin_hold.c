/* TEST BUILDS ONLY: see standin_hold.h. [MILESTONE-ONLY] MT-54. */
#include "../internal.h"
#include "standin_hold.h"

#include <stdlib.h>
#include <string.h>

gz_sg_err_t gz_sg_test_hold_standin(gz_signer_t *sg, const gz_sg_slot_t *slot, const uint8_t other_factory[33],
                                    const uint8_t *kickoff, size_t kickoff_len, const uint8_t *leaf, size_t leaf_len,
                                    const uint8_t *member_K, uint32_t *member)
{
    sg_slot_t *s;
    sg_hold_t *h = NULL;
    gzt_tx *tx;
    secp256k1_keypair kp;
    uint8_t ktxid[32], ltxid[32], own[33], ox[32];
    uint32_t i, pos = 0;
    gz_sg_err_t e;
    if (member) *member = 0;
    if (!sg_live(sg) || !slot || !other_factory || !kickoff || !leaf || !member) return GZ_SG_E_ARG;
    s = sg_find(sg, slot->scope);
    if (!s || memcmp(&s->slot, slot, sizeof *slot) != 0) return GZ_SG_E_SLOT;
    tx = calloc(1, sizeof *tx);
    if (!tx) return GZ_SG_E_INTERNAL;
    e = GZ_SG_E_ARG;
    if (gzt_tx_parse(kickoff, kickoff_len, tx) == GZT_OK && gzt_tx_txid(tx, ktxid) == GZT_OK) {
        memset(tx, 0, sizeof *tx);
        if (gzt_tx_parse(leaf, leaf_len, tx) == GZT_OK && gzt_tx_txid(tx, ltxid) == GZT_OK) e = GZ_SG_OK;
    }
    free(tx);
    if (e != GZ_SG_OK) return e;
    memset(&kp, 0, sizeof kp);
    e = sg_own_factory(sg, slot, &kp, own, ox);
    gzw_wipe(&kp, sizeof kp);
    if (e != GZ_SG_OK) return e;
    for (i = 0; i < SG_HOLD_MAX && !h; i++)
        if (sg->holds[i].used && memcmp(sg->holds[i].slot.scope, slot->scope, 32) == 0) h = &sg->holds[i];
    for (i = 0; i < SG_HOLD_MAX && !h; i++)
        if (!sg->holds[i].used) {
            h = &sg->holds[i];
            memset(h, 0, sizeof *h);
            h->used = 1;
            h->slot = s->slot;
            h->reserve = gz_tree_payout_reserve(100);   /* the test channels' tree rate R, 0.1 sat/vB (A5, CH-14) */
            h->claim_delay = GZ_CLAIM_DELAY_BEFORE_TERM;   /* no terms here: the channel's stand-in D (CE-1) */
        }
    if (!h) return GZ_SG_E_SLOT;
    for (i = 0; i < h->n_members && !pos; i++)
        if (memcmp(h->leaf[i], ltxid, 32) == 0 && memcmp(h->kickoff[i], ktxid, 32) == 0) pos = i + 1;
    if (!pos) {
        if (h->n_members >= SG_HOLD_MAX_MEMBERS) return GZ_SG_E_SLOT;
        pos = ++h->n_members;
        memcpy(h->kickoff[pos - 1], ktxid, 32);
        memcpy(h->leaf[pos - 1], ltxid, 32);
    }
    if (sg->cfg.role == GZ_SG_ROLE_HOST) {
        memcpy(h->host_f, own, 33);
        memcpy(h->member_f[pos - 1], other_factory, 33);
    } else {
        memcpy(h->host_f, other_factory, 33);
        memcpy(h->member_f[pos - 1], own, 33);
        h->own = pos;
        if (!member_K || gz_ch_bip86_script(sg->cfg.secp, member_K, h->payout_spk) != GZ_CH_OK) return GZ_SG_E_ARG;
    }
    *member = pos;
    return GZ_SG_OK;
}

void gz_sg_test_balance(gz_signer_t *sg, uint64_t cap, int opening)
{
    if (!sg_live(sg)) return;
    sg->balance_cap = cap;
    sg->test_opening = opening != 0;
}
