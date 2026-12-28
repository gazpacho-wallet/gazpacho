/* The member's balance is the signer's own (S1-A piece A5; signer-process.md
 * 5.10 P-5, 5.11 C3, 11.1): see gazpacho/signer_channel.h. Built on tentative
 * owner decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * For each bound channel the signer keeps, per side, the whole state of the
 * last commitment it completed (its own) and signed (the other side's). It
 * derives the balance the next one must show from that state and the
 * payments that came and went, and refuses any other. Nothing here signs,
 * holds a secret or takes a balance from the caller. */
#include "internal.h"
#include "gazpacho/channel_rules.h"
#include "gazpacho/signing.h"

#include <secp256k1_schnorrsig.h>
#include <string.h>

#define SG_PAID_MAX GZ_CH_MAX_HTLC   /* no more payments than one commitment holds can go in a step */

static int same_htlc(const gz_ch_htlc_t *a, const gz_ch_htlc_t *b)
{
    return a->amount == b->amount && a->cltv_expiry == b->cltv_expiry && !a->offered_by_host == !b->offered_by_host &&
           memcmp(a->payment_hash, b->payment_hash, 32) == 0;
}

static int state_sane(const gz_ch_state_t *st)
{
    uint32_t i;
    if (st->n_htlcs > GZ_CH_MAX_HTLC || st->member_balance > GZ_CH_MAX_AMOUNT) return 0;
    for (i = 0; i < st->n_htlcs; i++)
        if (st->htlcs[i].amount == 0 || st->htlcs[i].amount > GZ_CH_MAX_AMOUNT) return 0;
    return 1;
}

/* 1 when one of the caller's entries names this payment and its secret
 * hashes to the payment's hash: the proof that it was fulfilled, checked
 * here (P-5). An entry proves one payment: `used` marks it. */
static int fulfilled(const gz_ch_htlc_t *h, const gz_ch_paid_t *paid, uint32_t n_paid, uint8_t *used)
{
    uint8_t d[32];
    uint32_t i;
    for (i = 0; i < n_paid; i++) {
        if (used[i] || paid[i].amount != h->amount || paid[i].cltv_expiry != h->cltv_expiry) continue;
        gz_ch_sha256(paid[i].preimage, 32, d);
        if (memcmp(d, h->payment_hash, 32) != 0) continue;
        used[i] = 1;
        return 1;
    }
    return 0;
}

/* The payments of `a` that `b` lacks, each counted as often as it occurs. */
static void only_in(const gz_ch_state_t *a, const gz_ch_state_t *b, uint8_t only[GZ_CH_MAX_HTLC])
{
    uint8_t taken[GZ_CH_MAX_HTLC] = {0};
    uint32_t i, k;
    for (i = 0; i < a->n_htlcs; i++) {
        only[i] = 1;
        for (k = 0; k < b->n_htlcs; k++) {
            if (taken[k] || !same_htlc(&a->htlcs[i], &b->htlcs[k])) continue;
            taken[k] = 1;
            only[i] = 0;
            break;
        }
    }
}

/* What the member's money and its keys rest on, the same in every state of a
 * channel (channel.md 3.1, CH-16: "the same script in every state"): both
 * sides' basepoints, the member's receive key K, the delays, and the rate
 * that says which payments are trimmed (4.6, 10.3a). */
static int fixed_same(const gz_ch_state_t *a, const gz_ch_state_t *b)
{
    return memcmp(&a->host, &b->host, sizeof a->host) == 0 && memcmp(&a->member, &b->member, sizeof a->member) == 0 &&
           memcmp(a->member_K, b->member_K, 33) == 0 && a->W == b->W && a->W_host == b->W_host &&
           a->penalty_rate == b->penalty_rate;
}

/* The balance `st` must show, from `base`. A payment the member offered is
 * out of its balance while pending; one gone without its secret was failed,
 * and comes back; one gone with it was paid. A payment the host offered is
 * credited only when it goes with its secret.
 * `across` 0: `st` is the next commitment on the same side, so a payment
 * only in `st` is new. 1: `st` is the other side's commitment and `base`
 * this signer's own, at the same moment; a payment in one only is on its
 * way in or out, and only the way BOLT 2 orders it: this side's updates
 * reach the other side's commitment first. 1 when the balance agrees. */
static int derived(const gz_signer_t *sg, const gz_ch_state_t *base, const gz_ch_state_t *st, const gz_ch_paid_t *paid,
                   uint32_t n_paid, int across)
{
    uint8_t gone[GZ_CH_MAX_HTLC], added[GZ_CH_MAX_HTLC], used[SG_PAID_MAX] = {0};
    uint64_t plus = base->member_balance, minus = 0;
    int host = sg->cfg.role == GZ_SG_ROLE_HOST;
    uint32_t i;
    only_in(base, st, gone);
    only_in(st, base, added);
    for (i = 0; i < base->n_htlcs; i++) {
        const gz_ch_htlc_t *h = &base->htlcs[i];
        int by_host = h->offered_by_host != 0;
        if (!gone[i]) continue;
        if (across && by_host == host) return 0;   /* this side's own offer, first on the other side */
        if (by_host == fulfilled(h, paid, n_paid, used)) plus += h->amount;
    }
    for (i = 0; i < st->n_htlcs; i++) {
        const gz_ch_htlc_t *h = &st->htlcs[i];
        int by_host = h->offered_by_host != 0;
        if (!added[i]) continue;
        if (across && by_host != host) return 0;   /* the other side's offer, first on this side */
        if (!by_host) {
            /* across: paid already on this side, or new or failed: out of `st` either way; in `base` only when paid */
            if (!across || !fulfilled(h, paid, n_paid, used)) minus += h->amount;
        } else if (across && fulfilled(h, paid, n_paid, used)) {
            minus += h->amount;
        }
    }
    return plus >= minus && st->member_balance == plus - minus;
}

/* Commitment 0 (C3): nothing the member holds, no payment. */
static int opens(const gz_signer_t *sg, const gz_ch_state_t *st)
{
    return sg->test_opening || (st->member_balance == 0 && st->n_htlcs == 0);
}

/* UNPROTECTED_MAX (exit.md 4.6): 1% of the capacity, at most 10,000 sat. */
static uint64_t unprotected_max(uint64_t capacity)
{
    uint64_t one = capacity / 100;
    return one < 10000 ? one : 10000;
}

/* What the member holds or may come to hold in `st` (state_sane's: no overflow). */
static uint64_t member_sum(const gz_ch_state_t *st)
{
    uint64_t sum = st->member_balance;
    uint32_t i;
    for (i = 0; i < st->n_htlcs; i++) sum += st->htlcs[i].amount;
    return sum;
}

/* CH-14 and the balance cap (C3): what the member holds or may come to hold
 * in `st`, its balance and every pending payment of either side (a payment
 * it offered comes back if it fails), within the capacity and the cap. The
 * cap bounds what the member can lose, so it is its own signer's alone, on
 * both commitments; the host's signer holds CH-14. A host's refusal of a
 * commitment the member may rightly sign would strand the channel (7.4). A
 * sum above the cap that is not above `last`'s (NULL: none) is signed: a
 * channel that stands above its cap must still be able to go down. */
static int within_cap(const gz_signer_t *sg, const sg_ch_t *ch, const gz_ch_state_t *st, const gz_ch_state_t *last)
{
    uint64_t sum = member_sum(st), cap = sg->balance_cap ? sg->balance_cap : unprotected_max(ch->capacity);
    if (sum > ch->capacity) return 0;
    if (sg->cfg.role == GZ_SG_ROLE_HOST || sum <= cap) return 1;
    return last && sum <= member_sum(last);   /* RULE-SG:BALANCE_CAP_DOWN */
}

gz_sg_err_t sg_bal_next(const gz_signer_t *sg, const sg_ch_t *ch, int own, const gz_ch_state_t *st,
                        const gz_ch_paid_t *paid, uint32_t n_paid)
{
    int have_own = ch->own_done != GZ_SG_CH_NONE, have_other = ch->other_n != GZ_SG_CH_NONE;
    int have = own ? have_own : have_other;
    const gz_ch_state_t *last = own ? &ch->own_st : &ch->other_st;
    if (n_paid > SG_PAID_MAX || (n_paid && !paid)) return GZ_SG_E_ARG;
    if (!GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) return GZ_SG_OK;
    if (!state_sane(st)) return GZ_SG_E_ARG;
    /* RULE-SG:BALANCE_FIXED: the keys the balance is paid to never move */
    if (have_own && !fixed_same(&ch->own_st, st)) return GZ_SG_E_KIND;
    if (have_other && !fixed_same(&ch->other_st, st)) return GZ_SG_E_KIND;
    if (!have) {
        /* RULE-SG:BALANCE_OPEN: commitment 0 credits the member nothing and holds no payment (C3) */
        if (!opens(sg, st)) return GZ_SG_E_KIND;
    } else if (!derived(sg, last, st, paid, n_paid, 0)) {
        return GZ_SG_E_KIND;   /* RULE-SG:BALANCE_DERIVED (P-5) */
    }
    if (!within_cap(sg, ch, st, have ? last : NULL)) return GZ_SG_E_LIMIT;   /* RULE-SG:BALANCE_CAP (CH-14, C3) */
    return GZ_SG_OK;
}

void sg_bal_took(sg_ch_t *ch, int own, const gz_ch_state_t *st)
{
    if (own) {
        ch->own_st = *st;
        return;
    }
    ch->have_prev = ch->other_n != GZ_SG_CH_NONE;
    if (ch->have_prev) {
        ch->prev_st = ch->other_st;
        memcpy(ch->prev_txid, ch->other_txid, 32);
    }
    ch->other_st = *st;
}

/* The commitment `side` of `st` spends this channel's funding output and has
 * the txid `txid` (when not NULL); `sig` (when not NULL) is its signature
 * under the 2-of-2 funding key, which no one makes without this signer. */
static int commitment_is(gz_signer_t *sg, const sg_ch_t *ch, const gz_ch_state_t *st, gz_ch_side_t side,
                         const uint8_t *txid, const uint8_t *sig)
{
    gz_ch_commit_t *c = &sg->ch_commit;
    gz_ch_out_t spent;
    secp256k1_xonly_pubkey q;
    uint8_t msg[32];
    int ok = memcmp(st->funding_txid, ch->funding_txid, 32) == 0 && st->funding_vout == ch->funding_vout &&
             st->funding_amount == ch->amount && gz_ch_seq_member(st->leaf_form) == ch->member_seq &&
             gz_ch_build_commitment(sg->cfg.secp, st, side, c) == GZ_CH_OK;
    if (ok && txid) ok = memcmp(c->txid, txid, 32) == 0;
    if (ok && sig) {
        memset(&spent, 0, sizeof spent);
        spent.value = ch->amount;
        spent.len = 34;
        memcpy(spent.script, ch->spk, 34);
        ok = gz_ch_sighash(&c->tx, &spent, 0, 0x00, NULL, msg) == GZ_CH_OK &&
             secp256k1_xonly_pubkey_parse(sg->cfg.secp, &q, ch->spk + 2) &&
             secp256k1_schnorrsig_verify(sg->cfg.secp, sig, msg, 32, &q);
    }
    memset(c, 0, sizeof *c);
    return ok;
}

static void put_be(gz_sign_sha256_t *h, uint64_t v)
{
    uint8_t b[8];
    int i;
    for (i = 7; i >= 0; i--) {
        b[i] = (uint8_t)v;
        v >>= 8;
    }
    gz_sign_sha256_write(h, b, sizeof b);
}

/* A digest of all of `st` that the member's money rests on: the balance, every payment (a trimmed one too, which the
 * txid does not show), the keys, the points, the delays and the rates. The leaf form and D are the signer's own and
 * are checked at every signature. */
static void state_id(const gz_ch_state_t *st, uint8_t id[32])
{
    gz_sign_sha256_t h;
    uint32_t i;
    gz_sign_tagged_init(&h, "gazpacho/signer-channel-state");
    gz_sign_sha256_write(&h, st->funding_txid, 32);
    put_be(&h, st->funding_vout);
    put_be(&h, st->funding_amount);
    put_be(&h, st->payout_reserve);
    put_be(&h, st->W);
    put_be(&h, st->W_host);
    gz_sign_sha256_write(&h, (const uint8_t *)&st->host, sizeof st->host);   /* arrays of bytes: no padding */
    gz_sign_sha256_write(&h, (const uint8_t *)&st->member, sizeof st->member);
    gz_sign_sha256_write(&h, st->member_K, 33);
    gz_sign_sha256_write(&h, st->pcp_host, 33);
    gz_sign_sha256_write(&h, st->pcp_member, 33);
    put_be(&h, st->member_balance);
    put_be(&h, st->commit_feerate);
    put_be(&h, st->penalty_rate);
    put_be(&h, st->n_htlcs);
    for (i = 0; i < st->n_htlcs && i < GZ_CH_MAX_HTLC; i++) {
        put_be(&h, st->htlcs[i].amount);
        put_be(&h, st->htlcs[i].cltv_expiry);
        put_be(&h, st->htlcs[i].offered_by_host != 0);
        gz_sign_sha256_write(&h, st->htlcs[i].payment_hash, 32);
    }
    gz_sign_sha256_done(&h, id);
}

/* Within one life the signer's own memory says where a channel stands, not the program's journal: an unbind or a
 * slot drop forgets the channel, never its numbers and the digests of its last states. */
gz_sg_err_t sg_life_find(const gz_signer_t *sg, sg_ch_t *t)
{
    uint32_t i, room = SG_LIFE_MAX;
    uint8_t id[32];
    for (i = 0; i < SG_LIFE_MAX; i++) {
        const sg_ch_life_t *l = &sg->ch_life[i];
        if (!l->used) {
            if (room == SG_LIFE_MAX) room = i;
            continue;
        }
        if (memcmp(l->funding_txid, t->funding_txid, 32) != 0 || l->funding_vout != t->funding_vout) continue;
        if (l->own_done != t->own_done || l->other_n != t->other_n) return GZ_SG_E_NUMBER;
        if (l->own_done != GZ_SG_CH_NONE) {
            state_id(&t->own_st, id);
            if (memcmp(id, l->own_id, 32) != 0) return GZ_SG_E_KIND;
        }
        if (l->other_n != GZ_SG_CH_NONE) {
            state_id(&t->other_st, id);
            if (memcmp(id, l->other_id, 32) != 0) return GZ_SG_E_KIND;
        }
        if (t->have_prev) {   /* another n - 1 than the one kept: not kept, as in sg_bal_bind */
            state_id(&t->prev_st, id);
            t->have_prev = l->have_prev && memcmp(id, l->prev_id, 32) == 0;
        }
        t->life = i;
        return GZ_SG_OK;
    }
    t->life = room;
    return room < SG_LIFE_MAX ? GZ_SG_OK : GZ_SG_E_SLOT;   /* RULE-SG:BALANCE_LIFE_FULL */
}

void sg_life_keep(gz_signer_t *sg, const sg_ch_t *ch)
{
    sg_ch_life_t *l = &sg->ch_life[ch->life];
    if (!GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) return;
    memset(l, 0, sizeof *l);
    l->used = 1;
    memcpy(l->funding_txid, ch->funding_txid, 32);
    l->funding_vout = ch->funding_vout;
    l->own_done = ch->own_done;
    l->other_n = ch->other_n;
    l->have_prev = ch->have_prev;
    if (l->own_done != GZ_SG_CH_NONE) state_id(&ch->own_st, l->own_id);
    if (l->other_n != GZ_SG_CH_NONE) state_id(&ch->other_st, l->other_id);
    if (l->have_prev) state_id(&ch->prev_st, l->prev_id);
}

gz_sg_err_t sg_bal_bind(gz_signer_t *sg, sg_ch_t *ch, const gz_sg_ch_bind_t *b)
{
    int host = sg->cfg.role == GZ_SG_ROLE_HOST;
    gz_ch_side_t mine = host ? GZ_CH_SIDE_HOST : GZ_CH_SIDE_MEMBER, theirs = host ? GZ_CH_SIDE_MEMBER : GZ_CH_SIDE_HOST;
    int own = ch->own_done != GZ_SG_CH_NONE, other = ch->other_n != GZ_SG_CH_NONE;
    if (b->n_paid > SG_PAID_MAX || (b->n_paid && !b->paid) || b->n_prev_paid > SG_PAID_MAX ||
        (b->n_prev_paid && !b->prev_paid))
        return GZ_SG_E_ARG;
    if (!GZ_CH_RULE(GZ_CH_RULE_SG_BALANCE)) return GZ_SG_OK;
    if ((own && (!b->own_state || !b->own_sig || !state_sane(b->own_state))) ||
        (other && (!b->other_state || !state_sane(b->other_state))))
        return GZ_SG_E_ARG;
    /* RULE-SG:BALANCE_PROVED: this signer's own commitment, proved by the signature it completed; the member's
     * also by its own point for that number, so an older state never passes for a later one */
    if (own) {
        if (!commitment_is(sg, ch, b->own_state, mine, NULL, b->own_sig)) return GZ_SG_E_KIND;
        if (!host) {
            uint8_t sec[32], pt[33];
            gz_sg_err_t e = sg_ch_member_pcs(sg, ch->c, ch->funding_txid, ch->funding_vout, ch->own_done, sec);
            if (e == GZ_SG_OK) e = sg_ch_point_of(sg, sec, pt);
            gzw_wipe(sec, sizeof sec);
            if (e != GZ_SG_OK) return e;
            if (memcmp(pt, b->own_state->pcp_member, 33) != 0) return GZ_SG_E_KIND;
        }
        ch->own_st = *b->own_state;
    }
    /* RULE-SG:BALANCE_BOTH: a member saves its commitment 0 and its signature of the host's in one batch, and a host
     * signs before it completes: a completed commitment with nothing signed is a journal with a part left out */
    if (!other) return own ? GZ_SG_E_KIND : GZ_SG_OK;
    /* RULE-SG:BALANCE_ACROSS: the other side's, which nothing the program holds proves, only as it follows from
     * the proved one; with none proved, only commitment 0 as it opens */
    if (!commitment_is(sg, ch, b->other_state, theirs, ch->other_txid, NULL)) return GZ_SG_E_KIND;
    if (own) {
        if (!fixed_same(&ch->own_st, b->other_state) || !derived(sg, &ch->own_st, b->other_state, b->paid, b->n_paid, 1))
            return GZ_SG_E_KIND;
    } else if (!host || ch->other_n != 0 || !opens(sg, b->other_state)) {
        return GZ_SG_E_KIND;
    }
    ch->other_st = *b->other_state;
    /* the host's n - 1, for a refusal that comes after the restart (7.4); one that does not follow is not kept,
     * and the rollback is then refused */
    if (host && own && ch->other_n > 0 && b->prev_state && b->prev_txid && state_sane(b->prev_state) &&
        memcmp(b->prev_txid, ch->other_txid, 32) != 0 &&
        commitment_is(sg, ch, b->prev_state, theirs, b->prev_txid, NULL) && fixed_same(&ch->own_st, b->prev_state) &&
        derived(sg, &ch->own_st, b->prev_state, b->prev_paid, b->n_prev_paid, 1)) {
        ch->prev_st = *b->prev_state;
        memcpy(ch->prev_txid, b->prev_txid, 32);
        ch->have_prev = 1;
    }
    return GZ_SG_OK;
}
