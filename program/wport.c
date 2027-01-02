/* The funding engine's wallet port over wallet/tx: see wport.h. */
#define _POSIX_C_SOURCE 200809L   /* nanosleep */
#include "pchain.h"
#include "wport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <openssl/crypto.h>
#include <openssl/sha.h>

#include "gazpacho/chain.h"
#include "gazpacho/tree.h"
#ifdef GZP_HAVE_CURL
#include "gazpacho/chain_esplora.h"
#include "gazpacho/chain_http.h"
#endif
#include "gzp.h"

/* The next change index, the lowest never handed out: the kept mark moves
 * past it first, so a crash between this and the address's use never hands
 * the same index out again, and a restart reads the change chain that far
 * (M-3, review of PR 91). 0, or -1 if the mark could not be kept. */
static int take_change(gzp_wport_t *w, uint32_t *index)
{
    uint32_t i = w->next_change;
    /* past what a scan reads, change would be out of sight: refused, and said
     * (R2-2, review B of PR 97) */
    if (i + w->gap >= GZP_WPORT_CHANGE_MAX) {
        gzp_log("wallet-plan-refused why=change-chain-full index=%u (a scan reads %u change addresses)", (unsigned)i,
                (unsigned)GZP_WPORT_CHANGE_MAX);
        w->coin_list.refused = "change_chain_full";   /* beside change_mark (L3, review A of PR 101) */
        return -1;
    }
    if (w->marks.save && i + 1 > w->mark) {
        if (w->marks.save(w->marks.ctx, i + 1, w->wide) != 0) {
            gzp_log("wallet-change-mark-not-kept index=%u (nothing handed out)", (unsigned)i);
            return -1;
        }
        w->mark = i + 1;
    }
    w->next_change = i + 1;
    *index = i;
    w->coin_list.refused = NULL;
    return 0;
}

/* A change index that never left the port (its plan refused inside it, a
 * spend-back not made) is handed back when it is the last one handed out. A
 * plan the port returned was shown to the lobby's members, so its index is
 * never handed back, released or not (L-2, review B of PR 93). The kept mark
 * stays where it is: it only says how far a scan reads. Under the mutex. */
static void give_back(gzp_wport_t *w, uint32_t index)
{
    if (w->next_change == index + 1) w->next_change = index;
}

/* A host's port with no kept mark hands out no change index (a restart could
 * hand it out again): refused and said so. */
static int marks_missing(gzp_wport_t *w)
{
    if (w->need_marks && !w->marks.save) {
        gzp_log("wallet-plan-refused why=no-change-mark");
        return 1;
    }
    /* a wide read pending: the change chain is not known yet, and a plan
     * would keep a mark as if it were (M-1, review B of PR 93) */
    if (w->wide) {
        gzp_log("wallet-plan-refused why=change-chain-not-read (a wide read is pending)");
        return 1;
    }
    return 0;
}

static int out_of(gzp_wport_t *w, uint32_t change, uint32_t j, gzw_bip86_output *o)
{
    gzw_reason why;
    return gzw_bip86_output_from_xpub(w->secp, &w->account, w->wnet, 0, change, j, o, &why) == 1;
}

/* The master key, from the seed source, for one operation: the caller wipes it with gzw_wipe at
 * once (signer.md 2.1; the boundary review of #66). 0 while the wallet is locked. */
static int master_now(gzp_wport_t *w, gzw_xprv *m)
{
    uint8_t seed[64];
    gzw_reason why;
    int ok = w->unlock.seed && w->unlock.seed(w->unlock.ctx, seed) == 0 &&
             gzw_bip32_master(w->secp, seed, sizeof seed, m, &why) == 1;
    OPENSSL_cleanse(seed, sizeof seed);
    if (!ok) {
        gzw_wipe(m, sizeof *m);
        gzp_log("wallet-master-refused (the seed source answered no: locked)");
    }
    return ok;
}

static gzt_funding *by_tx(gzp_wport_t *w, const uint8_t *tx, size_t len, int *k_out)
{
    uint8_t buf[GZ_FUND_MAX_TX];
    size_t n;
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->used[k] && gzt_funding_unsigned(&w->plans[k], buf, sizeof buf, &n) == GZT_OK && n == len &&
            memcmp(buf, tx, n) == 0) {
            if (k_out) *k_out = k;
            return &w->plans[k];
        }
    return NULL;
}

static void hold_inputs_locked(gzp_wport_t *w, const gzt_tx *t, int by)
{
    for (uint32_t i = 0; i < t->n_in; i++)
        for (size_t j = 0; j < w->n_coins; j++)
            if (w->coins[j].vout == t->in[i].prev_vout && memcmp(w->coins[j].txid, t->in[i].prev_txid, 32) == 0)
                w->held[j] = (uint8_t)by;
}

/* Every listed coin that a live plan spends is held by that plan: the holds
 * come from the plans' inputs, so a list that missed a held coin, or a tip that
 * moved back, never frees it (review B of PR 83, L-1). A plan of the journal
 * that the list refused holds its coins too, until it is adopted or its factory
 * ends: the engine may send it still, so no other plan may have them
 * (D-walletow-2). Under the mutex. */
static void rehold_locked(gzp_wport_t *w)
{
    static gzt_tx t;
    memset(w->held, 0, sizeof w->held);
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->pend[k].used && gzt_tx_parse(w->pend[k].tx, w->pend[k].len, &t) == GZT_OK)
            hold_inputs_locked(w, &t, GZP_WPORT_PLANS + k + 1);
    for (int k = 0; k < GZP_WPORT_PLANS; k++)   /* after them: a plan held is the one that counts */
        if (w->used[k]) hold_inputs_locked(w, &w->plans[k].priv_tx, k + 1);
}

/* The fee policy of every plan: the engine's rate, a ceiling of ten times it. */
static gzt_fee_policy policy(uint64_t feerate)
{
    gzt_fee_policy p;
    p.rate.sat_per_kvb = feerate;
    /* clamped, so ten times a huge rate cannot wrap (the boundary re-review of PR 101) */
    p.ceiling.sat_per_kvb = feerate > GZT_FEERATE_MAX_SAT_PER_KVB / 10 ? GZT_FEERATE_MAX_SAT_PER_KVB : feerate * 10;
    return p;
}

#ifdef GZP_TEST_BUILD
/* 32 bytes in internal order, as hex in the order explorers show (reversed). */
static void gzp_hex_rev(const uint8_t in[32], char out[65])
{
    uint8_t r[32];
    for (int i = 0; i < 32; i++) r[i] = in[31 - i];
    gzp_hex(r, 32, out);
}
#endif

static int plan_locked(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must,
                  uint8_t *tx, size_t cap, size_t *tx_len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    gzp_wport_t *w = ctx;
    static gzt_coin offer[GZP_WPORT_COINS];
    size_t map[GZP_WPORT_COINS], n = 0;
    gzt_funding_request req;
    uint8_t aux[32];
    int k;
    if (!w->have_master) return 0;
    for (k = 0; k < GZP_WPORT_PLANS && w->used[k]; k++) {}
    if (k == GZP_WPORT_PLANS || marks_missing(w)) return 0;
    for (size_t i = 0; i < w->n_coins; i++)
        if (!w->held[i]) { map[n] = i; offer[n++] = w->coins[i]; }
    memset(&req, 0, sizeof req);
    req.net = w->net;
    req.account = 0;
    req.funding_script = script;
    req.funding_script_len = 34;
    req.amount = amount;
    if (take_change(w, &req.change_index) != 0) return 0;
    /* H16: change for a child, the speed-up handle. Change is preferred always; when the
     * host's setting wants a handle at this rate, change that can pay a child at the
     * funding's ceiling first (gzt_funding_handle_min). Never required: a funding with
     * no handle is warned about, never refused (owner decision 17c) */
    req.fee = policy(feerate);
    req.require_change = 0;
    req.prefer_change = 1;
    req.handle_rate.sat_per_kvb =
        gz_fund_handle_wanted((gz_fund_speedup_t)w->speedup, feerate) ? req.fee.ceiling.sat_per_kvb : 0;
    if (must) {                          /* H11: the previous plan's input 0 */
        req.must_spend = 1;
        memcpy(req.must_txid, must->txid, 32);
        req.must_vout = must->vout;
    }
    gzp_os_random(aux, sizeof aux);
    {
        gzw_xprv m;
        int built = master_now(w, &m) && gzt_funding_build(w->secp, &m, &req, offer, n, aux, &w->plans[k]) == GZT_OK;
        gzw_wipe(&m, sizeof m);
        OPENSSL_cleanse(aux, sizeof aux);
        if (built) goto planned;
    }
    {
        gzp_log("wallet-plan-refused coins=%zu amount=%llu", n, (unsigned long long)amount);
        give_back(w, req.change_index);
        return 0;
    }
planned:
    if (gzt_funding_unsigned(&w->plans[k], tx, cap, tx_len) != GZT_OK ||
        w->plans[k].info.selection.n_selected > max_prev) {
        gzt_funding_wipe(&w->plans[k]);
        give_back(w, req.change_index);
        return 0;
    }
    for (uint32_t i = 0; i < w->plans[k].info.selection.n_selected; i++) {
        size_t l;
        if (gzt_funding_prevout(&w->plans[k], i, &prev[i].amount, prev[i].script, GZ_FUND_MAX_SCRIPT, &l) != GZT_OK) {
            gzt_funding_wipe(&w->plans[k]);
            for (size_t q = 0; q < w->n_coins; q++)
                if (w->held[q] == k + 1) w->held[q] = 0;
            give_back(w, req.change_index);
            return 0;
        }
        prev[i].script_len = (uint8_t)l;
        w->held[map[w->plans[k].info.selection.selected[i]]] = (uint8_t)(k + 1);
    }
    *n_prev = w->plans[k].info.selection.n_selected;
    w->used[k] = 1;
    w->plan_feerate[k] = feerate;
    {
        /* a handle only when a child can spend it whole and lift the package to the
         * funding's ceiling (review B of PR 156, M-1): change below that is no handle */
        const gzt_funding_info *fi = &w->plans[k].info;
        uint64_t least = gzt_funding_handle_min(req.fee.ceiling, fi->vsize, fi->fee);
        const char *speed = gz_fund_speedup_name((gz_fund_speedup_t)w->speedup);
        w->last_handle = fi->has_change && least != UINT64_MAX && fi->change >= least;
#ifdef GZP_TEST_BUILD
        {   /* tests only: input 0 names a coin not yet broadcast; the release output names none. As explorers
             * show them: input 0, the input the funding engine required (H11; none for a first plan) and the
             * txid, so S9 can tell H11's requirement from plain coin selection (review B of #123, M1) and
             * follow the ledger */
            char in0[65], need[76] = "none", id[65];
            gzp_hex_rev(w->plans[k].priv_tx.in[0].prev_txid, in0);
            gzp_hex_rev(fi->txid, id);
            if (must) {
                gzp_hex_rev(must->txid, need);
                snprintf(need + 64, sizeof need - 64, ":%u", (unsigned)must->vout);
            }
            gzp_log("wallet-plan inputs=%zu fee=%llu in0=%s:%u must=%s txid=%s amount=%llu vsize=%llu change=%llu "
                    "handle=%s speed-up=%s handle-min=%llu",
                    *n_prev, (unsigned long long)fi->fee, in0, (unsigned)w->plans[k].priv_tx.in[0].prev_vout, need, id,
                    (unsigned long long)fi->amount, (unsigned long long)fi->vsize,
                    (unsigned long long)(fi->has_change ? fi->change : 0), w->last_handle ? "change" : "none", speed,
                    (unsigned long long)least);
        }
#else
        gzp_log("wallet-plan inputs=%zu fee=%llu change=%llu handle=%s speed-up=%s handle-min=%llu", *n_prev,
                (unsigned long long)fi->fee, (unsigned long long)(fi->has_change ? fi->change : 0),
                w->last_handle ? "change" : "none", speed, (unsigned long long)least);
#endif
    }
    return 1;
}

/* Signs only a plan this wallet holds, found by its txid (docs/notes/signer.md). */
static int w_sign_plan(void *ctx, const uint8_t txid[32], uint8_t *out, size_t cap, size_t *out_len)
{
    gzp_wport_t *w = ctx;
    uint8_t aux[32];
    gzp_os_random(aux, sizeof aux);
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->used[k] && memcmp(w->plans[k].info.txid, txid, 32) == 0) {
            gzw_xprv m;
            int ok = master_now(w, &m) &&
                     gzt_funding_release(w->secp, &m, &w->plans[k], txid, aux, out, cap, out_len) == GZT_OK;
            gzw_wipe(&m, sizeof m);
            OPENSSL_cleanse(aux, sizeof aux);
            pthread_mutex_lock(&w->mu);
            w->spends++;   /* it can be sent from here on */
            pthread_mutex_unlock(&w->mu);
            return ok;
        }
    OPENSSL_cleanse(aux, sizeof aux);
    return 0;
}

/* The change index whose address is `script`, from `from` up; the change
 * keys are derived once and kept. 1 if found. Under the mutex. */
static int change_index_of(gzp_wport_t *w, const uint8_t *script, uint32_t from, uint32_t *index)
{
    if (script[0] != 0x51 || script[1] != 0x20) return 0;   /* P2TR only: OP_1 <32 bytes> (L-3, review B of PR 101) */
    if (!w->chg && !(w->chg = malloc((size_t)GZP_WPORT_CHANGE_MAX * sizeof *w->chg))) return 0;
    for (uint32_t j = 0; j < GZP_WPORT_CHANGE_MAX; j++) {
        if (j == w->n_chg) {
            gzw_bip86_output o;
            if (!out_of(w, 1, j, &o)) return 0;
            memcpy(w->chg[j], o.script_pubkey + 2, 32);
            w->n_chg = j + 1;
        }
        if (j >= from && memcmp(w->chg[j], script + 2, 32) == 0) {
            *index = j;
            return 1;
        }
    }
    return 0;
}

/* A plan in the funding engine's journal (its plan or signed record, given
 * back at the start through adopt) raises the mark past its change output's
 * index: a plan saved and not yet on chain is never paid to again, even when
 * the mark was lost (M-4, review B of PR 93). */
static void raise_from_journal(gzp_wport_t *w, const uint8_t *tx, size_t len)
{
    gz_tx_info_t info;
    if (len > GZ_FUND_MAX_TX || !gz_tx_parse(tx, len, &info)) return;
    for (uint32_t i = 0; i < info.n_out; i++) {
        uint64_t amt;
        const uint8_t *scr;
        size_t sl;
        uint32_t ci;
        if (!gz_tx_output(tx, len, &info, i, &amt, &scr, &sl) || sl != 34 || scr[0] != 0x51 || scr[1] != 0x20)
            continue;
        pthread_mutex_lock(&w->mu);
        if (change_index_of(w, scr, w->next_change, &ci)) {
            w->next_change = ci + 1;
            if (w->marks.save && ci + 1 > w->mark) {
                if (w->marks.save(w->marks.ctx, ci + 1, w->wide) == 0) w->mark = ci + 1;
                else gzp_log("wallet-change-mark-not-kept raised from the journal mark=%u", (unsigned)(ci + 1));
            }
            gzp_log("wallet-change-mark raised=%u (a plan in the journal pays change index %u)", (unsigned)(ci + 1),
                    (unsigned)ci);
        }
        pthread_mutex_unlock(&w->mu);
    }
}

static int same_out(const uint8_t a[32], uint32_t av, const uint8_t b[32], uint32_t bv)
{
    return av == bv && memcmp(a, b, 32) == 0;
}

/* The spend-back `tx` (without witnesses) is the last one made for its coin; the ones before it are kept, as raised, while
 * there is room, since a read may still find one. With no room it is not kept, and its end is then told as a spend not
 * known. From here on it can be sent. Under the mutex. */
static void note_back_locked(gzp_wport_t *w, const uint8_t *tx, size_t len)
{
    static gzt_tx t;
    uint8_t txid[32];
    int at = -1, old = -1;
    w->spends++;
    if (gzt_tx_parse(tx, len, &t) != GZT_OK || t.n_in != 1 || t.n_out != 1) return;
    gz_tx_txid(tx, len, txid);
    for (int i = 0; i < GZP_WPORT_BACKS; i++) {
        if (w->back[i].used && memcmp(w->back[i].txid, txid, 32) == 0) w->back[i].used = 0;   /* the same one again */
        if (w->back[i].used && same_out(w->back[i].in_txid, w->back[i].in_vout, t.in[0].prev_txid, t.in[0].prev_vout))
            w->back[i].raised = 1;
        if (!w->back[i].used && at < 0) at = i;
        if (w->back[i].used && w->back[i].raised && old < 0) old = i;
    }
    if (at < 0) at = old;
    if (at < 0) return;
    w->back[at].used = 1;
    w->back[at].raised = 0;
    memcpy(w->back[at].in_txid, t.in[0].prev_txid, 32);
    w->back[at].in_vout = t.in[0].prev_vout;
    w->back[at].amount = t.out[0].value;
    memcpy(w->back[at].txid, txid, 32);
}

/* The last spend-back made for a coin, or -1. */
static int back_of(const gzp_wport_t *w, const gzt_txin *in)
{
    for (int i = 0; i < GZP_WPORT_BACKS; i++)
        if (w->back[i].used && !w->back[i].raised &&
            same_out(w->back[i].in_txid, w->back[i].in_vout, in->prev_txid, in->prev_vout))
            return i;
    return -1;
}

static void drop_backs_locked(gzp_wport_t *w, const gzt_txin *in)
{
    for (int i = 0; i < GZP_WPORT_BACKS; i++)
        if (same_out(w->back[i].in_txid, w->back[i].in_vout, in->prev_txid, in->prev_vout)) w->back[i].used = 0;
}

/* A spend-back from the journal, at a resume (funding.h, note_tx): its change
 * raises the mark (B2-3, review B of PR 93), and what it pays is known. */
static void w_note_tx(void *ctx, const uint8_t *tx, size_t len)
{
    gzp_wport_t *w = ctx;
    raise_from_journal(w, tx, len);
    pthread_mutex_lock(&w->mu);
    note_back_locked(w, tx, len);
    pthread_mutex_unlock(&w->mu);
}

/* The receive index whose address is `script`, among the first GZP_WPORT_GAP_MAX. */
static int receive_index_of(gzp_wport_t *w, const uint8_t *script, uint32_t *index)
{
    for (uint32_t j = 0; j < GZP_WPORT_GAP_MAX; j++) {
        gzw_bip86_output o;
        if (!out_of(w, 0, j, &o)) return 0;
        if (memcmp(o.script_pubkey, script, 34) == 0) {
            *index = j;
            return 1;
        }
    }
    return 0;
}

/* Holds again only a plan this run made, with or without change (the stand-in of wport.h). */
static int w_adopt(void *ctx, const uint8_t *tx, size_t len, const uint8_t script[34], uint64_t amount)
{
    gzp_wport_t *w = ctx;
    gzt_funding *f;
    raise_from_journal(w, tx, len);
    f = by_tx(w, tx, len, NULL);
    return f && f->info.vout == 0 && f->info.amount == amount &&   /* with or without change (17c) */
           memcmp(f->priv_tx.out[0].script, script, 34) == 0;
}

/* A plan from the funding engine's journal, at a resume, with the outputs its
 * inputs spend (funding.h, adopt_plan): held again, rebuilt from its bytes,
 * when every input is this wallet's and its change is, so it can be signed
 * and spent back from after a restart (P97-3, review B of PR 97). */
static int adopt_locked(gzp_wport_t *w, const uint8_t *tx, size_t len, const gz_fund_prevout_t *prev, size_t n_prev,
                        const uint8_t script[34], uint64_t amount, uint64_t feerate)
{
    static gzt_tx parsed;
    gzt_adopt_input ins[GZT_MAX_INPUTS];
    gz_tx_info_t info;
    uint8_t aux[32];
    uint32_t ci = 0;
    int k;
    if (n_prev == 0 || n_prev > GZT_MAX_INPUTS || len > GZ_FUND_MAX_TX || !gz_tx_parse(tx, len, &info) ||
        (info.n_out != 1 && info.n_out != 2))   /* without change too: its change was dust (M1, review A of PR 101) */
        return 0;
    /* every input as the chain shows it: in the coin list, at the journal's
     * amount and script; a journal's amounts set the funding's fee, and so
     * the spend-back's (F2, the boundary review of PR 101) */
    if (gzt_tx_parse(tx, len, &parsed) != GZT_OK || parsed.n_in != n_prev) goto refused;
    for (size_t i = 0; i < n_prev; i++) {
        size_t j;
        for (j = 0; j < w->n_coins; j++)
            if (w->coins[j].vout == parsed.in[i].prev_vout && memcmp(w->coins[j].txid, parsed.in[i].prev_txid, 32) == 0)
                break;
        if (j == w->n_coins || w->coins[j].amount != prev[i].amount || prev[i].script_len != 34 ||
            memcmp(w->coins[j].script, prev[i].script, 34) != 0) {
            gzp_log("wallet-plan-not-adopted input=%zu (not in the coin list at the journal's amount)", i);
            goto refused;
        }
        if (w->held[j] && w->held[j] <= GZP_WPORT_PLANS) {   /* another plan has it: never in two */
            gzp_log("wallet-plan-not-adopted input=%zu (held by another plan)", i);
            goto refused;
        }
    }
    for (k = 0; k < GZP_WPORT_PLANS && w->used[k]; k++) {}
    if (k == GZP_WPORT_PLANS) goto refused;
    for (size_t i = 0; i < n_prev; i++) {
        uint32_t idx;
        if (prev[i].script_len != 34) goto refused;
        ins[i].amount = prev[i].amount;
        ins[i].script = prev[i].script;
        ins[i].script_len = 34;
        if (receive_index_of(w, prev[i].script, &idx)) ins[i].change = 0;
        else if (change_index_of(w, prev[i].script, 0, &idx)) ins[i].change = 1;
        else goto refused;
        ins[i].index = idx;
    }
    {
        uint64_t amt;
        const uint8_t *scr;
        size_t sl;
        if (info.n_out == 2 &&
            (!gz_tx_output(tx, len, &info, 1, &amt, &scr, &sl) || sl != 34 || !change_index_of(w, scr, 0, &ci)))
            goto refused;
    }
    gzp_os_random(aux, sizeof aux);
    {
        /* the master for this check only, wiped at once (signer.md 2.1) */
        gzw_xprv m;
        int ok = master_now(w, &m) &&
                 gzt_funding_adopt(w->secp, &m, w->net, 0, tx, len, ins, n_prev, ci, policy(feerate).ceiling, aux,
                                   &w->plans[k]) == GZT_OK;
        gzw_wipe(&m, sizeof m);
        if (!ok || w->plans[k].info.amount != amount || memcmp(w->plans[k].priv_tx.out[0].script, script, 34) != 0) {
            gzt_funding_wipe(&w->plans[k]);
            goto refused;
        }
    }
    w->used[k] = 1;
    w->plan_feerate[k] = feerate;
    rehold_locked(w);
    gzp_log("wallet-plan-adopted inputs=%zu change_index=%u (held again from the journal)", n_prev, (unsigned)ci);
    return 1;
refused:
    gzp_log("wallet-plan-not-adopted (an input or the change is not this wallet's, or no room)");
    return 0;
}

/* The journal's plan with these bytes, not held, or -1. Under the mutex. */
static int pend_of(const gzp_wport_t *w, const uint8_t *tx, size_t len)
{
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->pend[k].used && w->pend[k].len == len && memcmp(w->pend[k].tx, tx, len) == 0) return k;
    return -1;
}

/* A plan from the funding engine's journal, at a resume (funding.h,
 * adopt_plan): held again once its inputs are checked against the coin list
 * from the chain; before that list is known it waits, and is checked when the
 * list comes (gzp_wport_publish). 1: held, or waiting; 0: refused. */
static int w_adopt_plan(void *ctx, const uint8_t *tx, size_t len, const gz_fund_prevout_t *prev, size_t n_prev,
                        const uint8_t script[34], uint64_t amount, uint64_t feerate)
{
    gzp_wport_t *w = ctx;
    int r = 0, at;
    if (w_adopt(ctx, tx, len, script, amount)) return 1;   /* this run's own (raises the mark too) */
    if (n_prev == 0 || n_prev > GZ_FUND_MAX_INPUTS || len > GZ_FUND_MAX_TX) return 0;
    pthread_mutex_lock(&w->mu);
    w->spends++;   /* the engine sends it again from here on */
    if (w->published) r = adopt_locked(w, tx, len, prev, n_prev, script, amount, feerate);
    at = pend_of(w, tx, len);
    if (r && at >= 0) {
        w->pend[at].used = 0;   /* refused before, and held now */
    } else if (!r && at >= 0) {
        r = !w->published;      /* given back twice: it waits once */
    } else if (!r) {
        for (at = 0; at < GZP_WPORT_PLANS && w->pend[at].used; at++) {}
        if (at < GZP_WPORT_PLANS) {
            w->pend[at].used = w->published ? 2 : 1;
            w->pend[at].len = len;
            w->pend[at].n_prev = n_prev;
            memcpy(w->pend[at].tx, tx, len);
            memcpy(w->pend[at].prev, prev, n_prev * sizeof prev[0]);
            memcpy(w->pend[at].script, script, 34);
            w->pend[at].amount = amount;
            w->pend[at].feerate = feerate;
            rehold_locked(w);   /* refused: what it spends of the list is for no other plan */
            r = !w->published;
            if (r) gzp_log("wallet-plan-adopt-waits (checked against the coin list once it is read)");
        }
    }
    pthread_mutex_unlock(&w->mu);
    return r;
}

static gzt_funding *by_txid(gzp_wport_t *w, const uint8_t txid[32])
{
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->used[k] && memcmp(w->plans[k].info.txid, txid, 32) == 0) return &w->plans[k];
    return NULL;
}

/* A plan of the journal that waits for the list stays: the engine releases a plan for the next attempt too, and takes it
 * back when that fails (adopt). Its factory's end is `forget`. One the list refused goes: only a plan never sent is
 * released, and when the next attempt makes another one nothing else ends this. */
static void release_locked(void *ctx, const uint8_t *tx, size_t len)
{
    gzp_wport_t *w = ctx;
    int k = pend_of(w, tx, len);
    if (k >= 0 && w->pend[k].used == 2) w->pend[k].used = 0;
    if (by_tx(w, tx, len, &k)) {
        gzt_funding_wipe(&w->plans[k]);
        w->used[k] = 0;
    }
    rehold_locked(w);
}

/* The coin list lacks something the program knows of, and cannot name the amount: not "complete" until the next read. An
 * incomplete list already says so. No read failed, so this alone asks for nobody's attention (11.4). Under the mutex. */
static void behind_locked(gzp_wport_t *w, const char *why)
{
    if (w->coin_list.state != GZP_COINS_COMPLETE) return;
    w->coin_list.state = GZP_COINS_SCANNING;
    w->coin_list.reason = why;
    w->coin_list.attempts = 0;
}

/* Owned, and not for a plan before the next read. Under the mutex. */
static void wait_locked(gzp_wport_t *w, const uint8_t txid[32], uint32_t vout, uint64_t amount, uint32_t height)
{
    gzp_wport_waiting_t *q = &w->waiting;
    q->sat += amount;
    if (q->n == GZP_WPORT_WAITING) return;
    memset(&q->coin[q->n], 0, sizeof q->coin[0]);
    memcpy(q->coin[q->n].txid, txid, 32);
    q->coin[q->n].vout = vout;
    q->coin[q->n].amount = amount;
    q->height[q->n++] = height;
}

/* A coin leaves what is shown: off the list, or off the waiting ones (an input that a reorganisation made less deep than
 * B). 1 with its amount and block; 0: the last read no longer had it. Under the mutex. */
static int take_off_locked(gzp_wport_t *w, const gzt_txin *in, uint64_t *amount, uint32_t *height)
{
    gzp_wport_waiting_t *q = &w->waiting;
    for (size_t j = 0; j < w->n_coins; j++)
        if (same_out(w->coins[j].txid, w->coins[j].vout, in->prev_txid, in->prev_vout)) {
            *amount = w->coins[j].amount;
            *height = w->coin_height[j];
            memmove(&w->coins[j], &w->coins[j + 1], (w->n_coins - j - 1) * sizeof w->coins[0]);
            memmove(&w->held[j], &w->held[j + 1], (w->n_coins - j - 1) * sizeof w->held[0]);
            memmove(&w->coin_height[j], &w->coin_height[j + 1], (w->n_coins - j - 1) * sizeof w->coin_height[0]);
            w->n_coins--;
            return 1;
        }
    for (size_t j = 0; j < q->n; j++)
        if (same_out(q->coin[j].txid, q->coin[j].vout, in->prev_txid, in->prev_vout)) {
            *amount = q->coin[j].amount;
            *height = q->height[j];
            memmove(&q->coin[j], &q->coin[j + 1], (q->n - j - 1) * sizeof q->coin[0]);
            memmove(&q->height[j], &q->height[j + 1], (q->n - j - 1) * sizeof q->height[0]);
            q->n--;
            q->sat -= *amount;
            return 1;
        }
    return 0;
}

/* The factory of a plan has ended (funding.h, forget): its slot and coins are
 * freed; an index it took is kept, as on any release (M-1, review B of PR 101).
 * What the wallet got for a spent coin is shown in its place from here on; a
 * read may be far off, since it waits for every other live plan. The same for a
 * plan of the journal that is not held: one that still waited for the first
 * list would be held when that came, with nothing left to free it. */
static void w_forget(void *ctx, const uint8_t *tx, size_t len, const uint8_t *spent, size_t n_in)
{
    gzp_wport_t *w = ctx;
    static gzt_tx from_journal;
    const gzt_tx *t = NULL;
    int k, at;
    pthread_mutex_lock(&w->mu);
    at = pend_of(w, tx, len);
    if (by_tx(w, tx, len, &k)) t = &w->plans[k].priv_tx;
    else if (at >= 0 && gzt_tx_parse(tx, len, &from_journal) == GZT_OK) t = &from_journal;
    if (t) {
        /* the inputs spent on chain leave the list: the list is read once a
         * run, and a coin spent by a funding that went live (or elsewhere)
         * would be offered again (F-1, review B of PR 101, round 2) */
        int off = 0, funded = 0, ours = 0, unknown = 0;
        for (uint32_t i = 0; i < t->n_in && i < n_in; i++) ours |= spent[i] == GZ_FUND_SPENT_BACK;
        for (uint32_t i = 0; i < t->n_in && i < n_in; i++) {
            uint64_t amount = 0;
            uint32_t height = 0;
            int b = back_of(w, &t->in[i]);
            if (spent[i] != GZ_FUND_SPENT_NOT) off = 1;   /* not in the list perhaps, and a read that runs may have it */
            /* an input the last read no longer had: that read saw what spent it, and what came of it */
            if (spent[i] != GZ_FUND_SPENT_NOT && take_off_locked(w, &t->in[i], &amount, &height)) {
                if (spent[i] == GZ_FUND_SPENT_FUNDED) funded = 1;
                else if (spent[i] == GZ_FUND_SPENT_BACK && b >= 0) wait_locked(w, w->back[b].txid, 0, w->back[b].amount, 0);
                /* the spend-back ended the funding, so nothing says this coin is spent: the wallet's, for no plan yet */
                else if (spent[i] == GZ_FUND_SPENT_UNSEEN && ours)
                    wait_locked(w, t->in[i].prev_txid, t->in[i].prev_vout, amount, height);
                else unknown = 1;
            }
            drop_backs_locked(w, &t->in[i]);
        }
        if (funded && t->n_out == 2) {   /* the factory's output, then the change */
            uint8_t txid[32];
            gz_tx_txid(tx, len, txid);
            wait_locked(w, txid, 1, t->out[1].value, 0);
        }
        if (unknown) behind_locked(w, "coin_spent");
        if (off) {
            w->spends++;
            w->rescan = 1;
        }
    }
    if (at >= 0) memset(&w->pend[at], 0, sizeof w->pend[at]);
    release_locked(ctx, tx, len);
    pthread_mutex_unlock(&w->mu);
}

/* The funding preview's warning (owner decision 17c, second refinement): a
 * funding with no speed-up handle at a rate within the margin of the higher of
 * the relay floor and the servers' current minimum. It never blocks: the plan
 * stands. */
static void warn_stuck(gzp_wport_t *w, uint64_t feerate, int answered, uint64_t mm)
{
    uint32_t m = w->deadline_blocks;
    if (!m) {
        gz_fund_config_t fc;
        gz_fund_config_default(&fc, 1);
        m = fc.funding_deadline_blocks;
    }
    if (answered <= 0) mm = 0;
    {
        int wanted = gz_fund_handle_wanted((gz_fund_speedup_t)w->speedup, feerate);
        w->last_warning = gz_fund_stuck_warning(wanted, 0, feerate, GZ_FUND_RELAY_FLOOR, mm);
        gzp_log("funding-speed-up handle=none rate=%llu floor=%u mempool-min=%llu servers=%d warning=%s wanted=%s",
                (unsigned long long)feerate, (unsigned)GZ_FUND_RELAY_FLOOR, (unsigned long long)mm, answered,
                w->last_warning ? "yes" : "no", wanted ? "yes" : "no");
    }
    if (w->last_warning)
        gzp_log("funding-warning code=no_speed_up_handle blocks=%u text=\"This funding can't be sped up if it gets "
                "stuck. If it doesn't confirm within %u blocks, the lobby ends and the members are released. The "
                "coins stay yours.\"", (unsigned)m, (unsigned)m);
}

/* After a plan, outside the mutex. The servers are never waited for here: this is the loop, and a breach answer
 * waits for it. */
static void stuck_warning(gzp_wport_t *w, uint64_t feerate)
{
    uint64_t mm = 0;
    int answered = 0;
    w->last_warning = 0;
    w->warn_waits = 0;
    if (w->last_handle) return;
    if (w->mempool_min) answered = w->mempool_min(w->mempool_ctx, &mm);
    if (answered == GZP_WPORT_LATER) {
        w->warn_waits = 1;
        w->warn_rate = feerate;
        return;
    }
    warn_stuck(w, feerate, answered, mm);
}

void gzp_wport_mempool_answer(void *ctx, int answered, uint64_t sat_per_kvb)
{
    gzp_wport_t *w = ctx;
    if (!w->warn_waits) return;
    w->warn_waits = 0;
    warn_stuck(w, w->warn_rate, answered, sat_per_kvb);
}

/* The coins and their holds, under the mutex the scan publishes with. */
static int w_plan(void *ctx, uint64_t amount, const uint8_t script[34], uint64_t feerate, const gz_outpoint_t *must,
                  uint8_t *tx, size_t cap, size_t *tx_len, gz_fund_prevout_t *prev, size_t max_prev, size_t *n_prev)
{
    gzp_wport_t *w = ctx;
    int r;
    pthread_mutex_lock(&w->mu);
    r = plan_locked(ctx, amount, script, feerate, must, tx, cap, tx_len, prev, max_prev, n_prev);
    pthread_mutex_unlock(&w->mu);
    if (r) stuck_warning(w, feerate);
    return r;
}

static void w_release(void *ctx, const uint8_t *tx, size_t len)
{
    gzp_wport_t *w = ctx;
    pthread_mutex_lock(&w->mu);
    release_locked(ctx, tx, len);
    pthread_mutex_unlock(&w->mu);
}

static int w_spend_back(void *ctx, const uint8_t txid[32], uint32_t index, uint64_t fee, uint8_t *out, size_t cap,
                        size_t *out_len)
{
    gzp_wport_t *w = ctx;
    gzt_funding *f = by_txid(w, txid);
    gzw_bip86_output dest;
    uint8_t aux[32];
    uint32_t ci;
    uint64_t max_fee;
    int ok;
    if (out_len) *out_len = 0;
    if (!f) return 0;
    pthread_mutex_lock(&w->mu);
    if (w->need_marks && !w->marks.save) {
        gzp_log("wallet-plan-refused why=no-change-mark (spend-back)");
        pthread_mutex_unlock(&w->mu);
        return 0;
    }
    /* a wide read pending: the spend-back is not held back (it returns the
     * coins of a funding being abandoned), but its change goes past every
     * address the read's last pass read, so it cannot pay one already used,
     * and is kept as the mark with the read still pending; a later read
     * reaches it (B2-2, review B of PR 93). Before a first pass nothing is
     * known of the chain: refused until then (P97-2, review B of PR 97) */
    if (w->wide) {
        if (!w->wide_reach) {
            gzp_log("wallet-plan-refused why=change-chain-not-read (spend-back; the wide read has made no pass yet)");
            w->coin_list.refused = "spend_back_before_first_pass";   /* told (L-2, review B of PR 101) */
            pthread_mutex_unlock(&w->mu);
            return 0;
        }
        if (w->next_change < w->wide_reach) w->next_change = w->wide_reach;
    }
    if (take_change(w, &ci) != 0) {
        pthread_mutex_unlock(&w->mu);
        return 0;
    }
    {
        /* the most this spend-back may pay: the funding's fee at its ceiling
         * (its amounts checked against the chain) and the top replacement
         * step on the spend-back, from the rate the plan was made at; no
         * journal field sets it (F2, the boundary review of PR 101) */
        gzt_fee_policy p = policy(w->plan_feerate[f - w->plans]);
        gzt_feerate step = {p.ceiling.sat_per_kvb > GZP_WPORT_INCREMENTAL_MAX ? p.ceiling.sat_per_kvb
                                                                              : GZP_WPORT_INCREMENTAL_MAX};
        uint64_t a1 = gzt_fee_for_vsize(p.ceiling, f->info.vsize), a2 = gzt_fee_for_vsize(step, GZP_WPORT_SB_VSIZE);
        max_fee = a1 == UINT64_MAX || a2 == UINT64_MAX ? 0 : a1 + a2;
    }
    pthread_mutex_unlock(&w->mu);
    gzp_os_random(aux, sizeof aux);
    {
        gzw_xprv m;
        ok = out_of(w, 1, ci, &dest) && master_now(w, &m) &&
             gzt_funding_spend_back(w->secp, &m, f, index, dest.script_pubkey, sizeof dest.script_pubkey, fee,
                                    max_fee, aux, out, cap, out_len) == GZT_OK;
        gzw_wipe(&m, sizeof m);
        OPENSSL_cleanse(aux, sizeof aux);
    }
    pthread_mutex_lock(&w->mu);
    if (ok) {
        uint8_t bare[GZ_FUND_MAX_SPEND_BACK];
        size_t n;
        if (gz_fund_tx_strip(out, *out_len, bare, sizeof bare, &n)) note_back_locked(w, bare, n);
    } else {
        give_back(w, ci);   /* nothing signed: the index never left */
    }
    pthread_mutex_unlock(&w->mu);
    return ok;
}

/* The funds check's dry run (funding.h, can_plan): the coins plan would
 * offer, the selection plan makes, with change, under the same policy. */
static int w_can_plan(void *ctx, uint64_t amount, uint64_t feerate, uint64_t *have_sat, size_t *n_coins)
{
    gzp_wport_t *w = ctx;
    static gzt_coin offer[GZP_WPORT_COINS];
    uint64_t top[GZT_MAX_INPUTS];
    size_t n = 0, nt = 0;
    gzt_selection sel;
    gzt_err e;
    int r;
    *have_sat = 0;
    *n_coins = 0;
    if (w->tip_known && !w->tip_known(w->tip_ctx)) return -1;   /* no tip stands: no round can begin */
    pthread_mutex_lock(&w->mu);
    if (!w->have_master || !w->published || w->wide) {
        /* no coin list yet, or the change chain not read (a wide read
         * pending: plan would refuse; B2-4, review B of PR 93): cannot tell */
        pthread_mutex_unlock(&w->mu);
        return -1;
    }
    for (size_t i = 0; i < w->n_coins; i++)
        if (!w->held[i]) offer[n++] = w->coins[i];
    /* what a plan could use: the largest GZT_MAX_INPUTS coins */
    for (size_t i = 0; i < n; i++) {
        size_t pos = nt;
        while (pos > 0 && offer[i].amount > top[pos - 1]) pos--;
        if (pos >= GZT_MAX_INPUTS) continue;
        if (nt < GZT_MAX_INPUTS) nt++;
        for (size_t k = nt - 1; k > pos; k--) top[k] = top[k - 1];
        top[pos] = offer[i].amount;
    }
    for (size_t k = 0; k < nt; k++) *have_sat += top[k];
    *n_coins = nt;
    {
        /* as the plan: change preferred, never required (17c), so the answer is whether the
         * coins pay at all; the handle only changes which coins */
        gzt_fee_policy p = policy(feerate);
        gzt_feerate hr = {gz_fund_handle_wanted((gz_fund_speedup_t)w->speedup, feerate) ? p.ceiling.sat_per_kvb : 0};
        e = gzt_funding_can_plan_handle(offer, n, amount, p, 0, hr, &sel);
    }
    /* FEE_CEILING: the coins pay this amount only by leaving too much as fee, and no
     * selection leaves change: short, as the plan refuses it (L-1, review B of PR 156) */
    r = e == GZT_OK ? 1
        : (e == GZT_ERR_FUNDS || e == GZT_ERR_LIMIT || e == GZT_ERR_DUST || e == GZT_ERR_FEE_CEILING) ? 0
                                                                                                   : -1;
    /* the coins left out of an incomplete list might cover what these do not:
     * "not enough" is not known, so the open answers coins_unknown, with the
     * list's state, rather than a funds_short that does not explain itself
     * (L-2, second review of PR 88) */
    /* only an address left out can hide coins that would cover it; too_many_coins
     * drops only coins smaller than every one kept, so 0 is exact there (L-3) */
    if (r == 0 && w->coin_list.state == GZP_COINS_INCOMPLETE && w->coin_list.reason &&
        strncmp(w->coin_list.reason, "address_", 8) == 0)
        r = -1;
    pthread_mutex_unlock(&w->mu);
    return r;
}

static void publish_locked(gzp_wport_t *w, const gzt_coin *coins, const uint32_t *heights, size_t n, uint32_t tip)
{
    static gzt_coin keep[GZP_WPORT_COINS];
    static uint32_t keep_h[GZP_WPORT_COINS];
    size_t nk = 0;
    for (size_t i = 0; i < n; i++)   /* every change coin given is a used index (N-2) */
        if (coins[i].change == 1 && coins[i].index + 1 > w->next_change) w->next_change = coins[i].index + 1;
    for (size_t i = 0; i < n; i++)   /* and every receive coin's index is never given again (10.5) */
        if (coins[i].change == 0 && coins[i].index + 1 > w->recv_used) w->recv_used = coins[i].index + 1;
    for (size_t i = 0; i < n && nk < GZP_WPORT_COINS; i++) {
        /* confirmed only (review A of PR 56, M5); change once buried (B deep),
         * which a funding's change is not before it is buried (N-1) */
        if (heights[i] == 0 || heights[i] > tip) continue;
        if (coins[i].change == 1 && tip - heights[i] + 1 < w->burial) continue;
        keep_h[nk] = heights[i];
        keep[nk++] = coins[i];
    }
    memcpy(w->coins, keep, nk * sizeof keep[0]);
    memcpy(w->coin_height, keep_h, nk * sizeof keep_h[0]);
    w->n_coins = nk;
    w->tip = tip;
    w->unconfirmed = w->unconfirmed_read;
    w->waiting = w->waiting_read;
    rehold_locked(w);   /* every live plan's coins, in the new list (N-1; L-1) */
    w->published = 1;
    /* plans from the journal waiting for this list (F2), and those an earlier one refused: a funding that fell out of the
     * mempool gives its coin back, and only a plan held can be signed or spent back from (D-walletow-2) */
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->pend[k].used)
            w->pend[k].used = adopt_locked(w, w->pend[k].tx, w->pend[k].len, w->pend[k].prev, w->pend[k].n_prev,
                                           w->pend[k].script, w->pend[k].amount, w->pend[k].feerate) ? 0 : 2;
    OPENSSL_cleanse(keep, sizeof keep);
}

int gzp_wport_publish(gzp_wport_t *w, const gzt_coin *coins, const uint32_t *heights, size_t n, uint32_t tip)
{
    pthread_mutex_lock(&w->mu);
    publish_locked(w, coins, heights, n, tip);
    pthread_mutex_unlock(&w->mu);
    return 0;
}

int gzp_wport_open(gzp_wport_t *w, const secp256k1_context *secp, const gzp_unlock_t *unlock, gzw_network wnet,
                   uint32_t burial)
{
    gzw_reason why;
    memset(w, 0, sizeof *w);
    w->secp = secp;
    w->wnet = wnet;
    switch (wnet) {
    case GZW_NET_SIGNET: w->net = GZT_NET_SIGNET; break;
    case GZW_NET_REGTEST: w->net = GZT_NET_REGTEST; break;
    case GZW_NET_TESTNET4: w->net = GZT_NET_TESTNET4; break;
    default: return -1;                  /* never mainnet */
    }
    if (!unlock || !unlock->seed) return -1;
    w->unlock = *unlock;
    {
        gzw_xprv m;
        w->have_master = master_now(w, &m) && gzw_bip86_account_xpub(secp, &m, wnet, 0, &w->account, &why) == 1;
        gzw_wipe(&m, sizeof m);
    }
    if (!w->have_master) return -1;
    pthread_mutex_init(&w->mu, NULL);
    w->next_change = 0;                  /* the lowest unused change index; the scan moves it past the used (N-2) */
    w->port.plan = w_plan;
    w->port.sign_plan = w_sign_plan;
    w->port.adopt = w_adopt;
    w->port.release = w_release;
    w->port.spend_back = w_spend_back;
    w->port.can_plan = w_can_plan;
    w->port.note_tx = w_note_tx;
    w->port.adopt_plan = w_adopt_plan;
    w->port.forget = w_forget;
    w->coin_list.chain = w->coin_list.index = -1;
    {
        gz_fund_config_t fc;   /* the engine's default B, as fundslot.c falls back to it */
        gz_fund_config_default(&fc, 1);
        w->burial = burial ? burial : fc.burial;
    }
    w->port.ctx = w;
    return 0;
}

void gzp_wport_coins(gzp_wport_t *w, gzp_wport_coins_t *out)
{
    pthread_mutex_lock(&w->mu);
    *out = w->coin_list;
    pthread_mutex_unlock(&w->mu);
}

int gzp_wport_coins_json(const gzp_wport_coins_t *c, char *buf, size_t cap)
{
    static const char *const STATE[] = {"scanning", "complete", "incomplete"};
    char reason[48], params[160];
    int n;
    if (c->state < 0 || c->state > GZP_COINS_INCOMPLETE) return -1;
    if (c->reason) snprintf(reason, sizeof reason, "\"%s\"", c->reason);
    else snprintf(reason, sizeof reason, "null");
    if (c->chain >= 0 && c->error)
        snprintf(params, sizeof params, "{\"chain\":%d,\"index\":%d,\"error\":\"%s\"}", c->chain, c->index,
                 c->error);
    else if (c->chain >= 0)
        snprintf(params, sizeof params, "{\"chain\":%d,\"index\":%d}", c->chain, c->index);
    else if (c->error)
        snprintf(params, sizeof params, "{\"error\":\"%s\"}", c->error);
    else if (c->reason && !strcmp(c->reason, "too_many_coins"))
        snprintf(params, sizeof params, "{\"kept\":%d}", GZP_WPORT_COINS);
    else
        snprintf(params, sizeof params, "{}");
    if (c->change_mark && c->refused)
        n = snprintf(buf, cap,
                     "{\"state\":\"%s\",\"reason\":%s,\"params\":%s,\"attempts\":%u,\"change_mark\":\"%s\","
                     "\"refused\":\"%s\"}",
                     STATE[c->state], reason, params, c->attempts, c->change_mark, c->refused);
    else if (c->change_mark)
        n = snprintf(buf, cap, "{\"state\":\"%s\",\"reason\":%s,\"params\":%s,\"attempts\":%u,\"change_mark\":\"%s\"}",
                     STATE[c->state], reason, params, c->attempts, c->change_mark);
    else
        n = snprintf(buf, cap, "{\"state\":\"%s\",\"reason\":%s,\"params\":%s,\"attempts\":%u}", STATE[c->state],
                     reason, params, c->attempts);
    return n < 0 || (size_t)n >= cap ? -1 : n;
}

/* After this many attempts without a complete list, status tells the person (11.4). */
#define GZP_WPORT_ATTENTION_AFTER 3

int gzp_wport_coins_attention(const gzp_wport_coins_t *c)
{
    return c->state == GZP_COINS_INCOMPLETE ||
           (c->state == GZP_COINS_SCANNING && c->attempts >= GZP_WPORT_ATTENTION_AFTER);
}

/* can_plan's -1 is not a locked wallet and not too few coins: its own code
 * (review of PR 88, M-1; local-api.md 8.1). */
const char *gzp_wport_funds_error(gz_fund_funds_t r)
{
    return r == GZ_FUND_FUNDS_OK ? NULL : r == GZ_FUND_FUNDS_SHORT ? "funds_short" : "coins_unknown";
}

int gzp_wport_log_attempt(unsigned n)
{
    return n == 1 || n % 10 == 0;
}

/* The words of a failed lookup, for the coin list's `error` (every code named: tools/check-chain-results.py). */
const char *gzp_wport_result_name(gz_chain_result r)
{
    switch (r) {
    case GZ_CHAIN_UNREACHABLE: return "unreachable";
    case GZ_CHAIN_MALFORMED: return "malformed";
    case GZ_CHAIN_TOO_LARGE: return "too_large";
    case GZ_CHAIN_REJECTED: return "rejected";
    case GZ_CHAIN_NOT_FOUND: return "not_found";
    /* a pruned node's "I no longer have it": no answer, never "not found" (D-chainwire-2) */
    case GZ_CHAIN_NEEDS_OTHER_SOURCE: return "needs_other_source";
    case GZ_CHAIN_OK:
    case GZ_CHAIN_BAD_PROOF:
    case GZ_CHAIN_WRONG_NETWORK:
    case GZ_CHAIN_UNSUPPORTED:
    case GZ_CHAIN_DISAGREE:
    case GZ_CHAIN_NO_QUORUM:
    case GZ_CHAIN_LAG:
    case GZ_CHAIN_INVALID_ARG:
    case GZ_CHAIN_NO_MEMORY: return "failed";
    }
    return "failed";
}
#define result_name gzp_wport_result_name

static void set_coins_locked(gzp_wport_t *w, int state, const char *reason, int chain, int index, const char *error)
{
    w->coin_list.state = state;
    w->coin_list.reason = reason;
    w->coin_list.chain = chain;
    w->coin_list.index = index;
    w->coin_list.error = error;
}

static void set_coins(gzp_wport_t *w, int state, const char *reason, int chain, int index, const char *error)
{
    pthread_mutex_lock(&w->mu);
    set_coins_locked(w, state, reason, chain, index, error);
    pthread_mutex_unlock(&w->mu);
}

/* The most outputs one address is asked for: the chain port's own cap
 * (GZ_ES_MAX_UTXOS, within its 512 KiB answer buffer). A first lookup asks for
 * GZP_WPORT_FIRST_ASK; only an address with more is asked again at this cap. */
#define GZP_WPORT_ADDR_MAX 1024
#define GZP_WPORT_FIRST_ASK 32
/* A refusal repeated this many scans in a row leaves the address out. */
#define GZP_WPORT_REFUSALS 3

/* A receive address with unspent outputs, in a wide read: 1 if its history
 * agrees that it was used (B2-1, review B of PR 93), 0 if it says never, -1
 * if it could not be asked (*res says how). */
static int history_agrees(const gz_chain *view, const gzw_bip86_output *o, int *no_history, gz_chain_result *res)
{
    gz_script_history hs;
    gz_chain_result r = gz_chain_script_history(view, o->script_pubkey, sizeof o->script_pubkey, &hs);
    *res = r;
    if (r == GZ_CHAIN_INVALID_ARG || r == GZ_CHAIN_UNSUPPORTED) *no_history = 1;
    /* GZ_CHAIN_NEEDS_OTHER_SOURCE too: not asked, never "never used" (D-chainwire-2) */
    if (r != GZ_CHAIN_OK) return -1;   /* not asked: a failure, not a disagreement (L1, review A of PR 97) */
    return hs.confirmed_txs != 0 || hs.mempool_txs != 0;
}

/* A read asks one address after another, so a transaction of the wallet's own (a funding, a spend-back: nothing else
 * spends its coins) that moves meanwhile can be counted on both of its sides, or on neither. Each one that could move
 * is known before the read's first address: the plans held, those the journal gave back and the list has not checked yet,
 * and the spend-backs. One that comes while the read runs changes `spends`, and that read is not shown. */
typedef struct {
    uint8_t txid[32];
    int pays;                         /* it has an output of the wallet's */
    int found;                        /* and the read counted one */
    uint32_t n_in;
    gz_outpoint_t in[GZT_MAX_INPUTS];
    uint8_t counted[GZT_MAX_INPUTS];  /* the read counted this coin, which it spends */
} own_t;
/* Others the read came across: of a transaction that pays a change address and is not one of these, the bytes are asked for
 * (own_learn), for so many a read: anyone can pay a known address. */
#define OWN_STRANGERS 8
#define OWN_MAX (2 * GZP_WPORT_PLANS + GZP_WPORT_BACKS + OWN_STRANGERS)
#define OWN_SEEN 1024   /* the outputs a read counted, kept for the inputs of one it learns of later */

static void own_in(own_t *o, const uint8_t txid[32], uint32_t vout)
{
    memcpy(o->in[o->n_in].txid, txid, 32);
    o->in[o->n_in++].vout = vout;
}

static own_t *own_add(own_t *own, size_t *n, const uint8_t txid[32], int pays)
{
    own_t *o = &own[(*n)++];
    memset(o, 0, sizeof *o);
    memcpy(o->txid, txid, 32);
    o->pays = pays;
    return o;
}

/* Under the mutex. */
static size_t own_list_locked(const gzp_wport_t *w, own_t own[OWN_MAX])
{
    static gzt_tx t;
    uint8_t txid[32];
    size_t n = 0;
    own_t *o;
    for (int k = 0; k < GZP_WPORT_PLANS; k++) {
        const gzt_tx *p = &w->plans[k].priv_tx;
        if (w->used[k]) {
            o = own_add(own, &n, w->plans[k].info.txid, w->plans[k].info.has_change);
            for (uint32_t i = 0; i < p->n_in; i++) own_in(o, p->in[i].prev_txid, p->in[i].prev_vout);
        }
        if (w->pend[k].used && gzt_tx_parse(w->pend[k].tx, w->pend[k].len, &t) == GZT_OK) {
            gz_tx_txid(w->pend[k].tx, w->pend[k].len, txid);
            o = own_add(own, &n, txid, t.n_out == 2);
            for (uint32_t i = 0; i < t.n_in; i++) own_in(o, t.in[i].prev_txid, t.in[i].prev_vout);
        }
    }
    for (int i = 0; i < GZP_WPORT_BACKS; i++)
        if (w->back[i].used) own_in(own_add(own, &n, w->back[i].txid, 1), w->back[i].in_txid, w->back[i].in_vout);
    return n;
}

/* The read counts this output, in whichever figure. 1: one of these transactions made it. */
static int own_seen(own_t *own, size_t n, const gz_chain_output *c)
{
    int made = 0;
    for (size_t k = 0; k < n; k++) {
        if (memcmp(own[k].txid, c->txid, 32) == 0) made = own[k].found = 1;
        for (uint32_t i = 0; i < own[k].n_in; i++)
            if (same_out(own[k].in[i].txid, own[k].in[i].vout, c->txid, c->vout)) own[k].counted[i] = 1;
    }
    return made;
}

/* A transaction the program does not know made an output at a change address, which only the wallet's own do: a spend-back or
 * a funding the journal no longer has, or the same wallet's elsewhere. What it spends is learnt from its bytes, whose hash
 * is its txid, so the server cannot make them up: from here on it counts as one of the above, also for the outputs `seen`
 * before. 0: its bytes cannot be had, or are more than a wallet's own would be. */
static int own_learn(own_t own[OWN_MAX], size_t *n, const gz_chain *view, const uint8_t txid[32],
                     const gz_outpoint_t *seen, size_t n_seen)
{
    static uint8_t raw[GZ_FUND_MAX_SIGNED], bare[GZ_FUND_MAX_SIGNED];
    static gzt_tx t;
    uint8_t id[32];
    size_t len = 0, bl = 0;
    own_t *o;
    if (n_seen >= OWN_SEEN) return 0;   /* some were not kept: not known whether it spends one */
    if (gz_chain_raw_tx(view, txid, raw, sizeof raw, &len) != GZ_CHAIN_OK ||
        !gz_fund_tx_strip(raw, len, bare, sizeof bare, &bl) || gzt_tx_parse(bare, bl, &t) != GZT_OK)
        return 0;
    gz_tx_txid(bare, bl, id);
    if (memcmp(id, txid, 32) != 0) return 0;
    o = own_add(own, n, txid, 1);
    o->found = 1;
    for (uint32_t i = 0; i < t.n_in; i++) {
        own_in(o, t.in[i].prev_txid, t.in[i].prev_vout);
        for (size_t k = 0; k < n_seen; k++)
            if (same_out(seen[k].txid, seen[k].vout, t.in[i].prev_txid, t.in[i].prev_vout)) o->counted[i] = 1;
    }
    return 1;
}

/* How often a read counted each coin that the wallet's own transactions spend: as itself, or as what one of them made of
 * it. OWN_TWICE: one of them more than once, so the read is of two moments. OWN_MISSED: one of them not at all, though
 * all that could have spent it pay the wallet: it fell out while the read ran, or another transaction spent the coin. */
enum { OWN_WHOLE = 0, OWN_TWICE, OWN_MISSED };
static int own_counts(const own_t *own, size_t n)
{
    int r = OWN_WHOLE;
    for (size_t k = 0; k < n; k++)
        for (uint32_t i = 0; i < own[k].n_in; i++) {
            int times = own[k].counted[i], all_pay = 1;
            for (size_t q = 0; q < n; q++)
                for (uint32_t j = 0; j < own[q].n_in; j++)
                    if (same_out(own[q].in[j].txid, own[q].in[j].vout, own[k].in[i].txid, own[k].in[i].vout)) {
                        times += own[q].found;
                        all_pay &= own[q].pays;
                    }
            if (times > 1) return OWN_TWICE;
            if (times == 0 && all_pay) r = OWN_MISSED;
        }
    return r;
}

int gzp_wport_scan_view(gzp_wport_t *w, const gz_chain *view)
{
    static gz_chain_output outs[GZP_WPORT_ADDR_MAX];
    static gzt_coin found[GZP_WPORT_COINS];
    static uint32_t heights[GZP_WPORT_COINS];
    static gzp_wport_waiting_t waiting;   /* owned, and told; never among `found`, which a plan may use */
    gz_chain_tip tip;
    uint64_t total = 0, unconfirmed = 0;
    size_t nf = 0;
    uint32_t next_change = 0;
    int failed = 0, truncated = 0, unsettled = 0, end_reached = 0, no_history = 0, wide;
    int refused_out = 0, disagrees = 0, too_many = 0;   /* why a wide read did not settle (P97-1) */
    uint32_t reach = 0;   /* how far the change chain was read */
    const char *left_out = NULL, *left_error = NULL;   /* the first address left out, and why */
    uint32_t rreach;   /* the receive addresses read at least: the gap past the mark and the payout floor (10.5) */
    uint32_t rbase;    /* rreach less the gap: what this read covers (rev286a M-1) */
    uint32_t recv_next = 0;   /* one past the highest receive index used: any output or any history */
    int recv_left = 0;        /* a receive address left out: its use is not known */
    int left_chain = -1, left_index = -1;
    unsigned attempt, spends;
    static own_t own[OWN_MAX];
    static gz_outpoint_t seen[OWN_SEEN];
    size_t n_own, n_seen = 0;
    int counts, torn, stranger = 0, asked = 0;
    unsigned overtaken;
    gz_chain_result tr;
    memset(&waiting, 0, sizeof waiting);
    pthread_mutex_lock(&w->mu);
    attempt = ++w->coin_list.attempts;
    overtaken = w->overtaken;
    w->overtaken = 0;
    wide = w->wide;
    {
        uint64_t fl = w->rmark > w->payout_floor ? w->rmark : w->payout_floor;
        rbase = (uint32_t)fl;
        rreach = fl + w->gap > GZP_WPORT_GAP_MAX ? GZP_WPORT_GAP_MAX : (uint32_t)(fl + w->gap);
    }
    pthread_mutex_unlock(&w->mu);
    /* the tip first, then the heights: a block found during the scan cannot make
     * a change coin look deeper than it is (review B of PR 83, L-2) */
    memset(&tip, 0, sizeof tip);
    tr = gz_chain_tip_get(view, &tip);
    if (tr != GZ_CHAIN_OK || tip.height == 0) {
        set_coins(w, GZP_COINS_SCANNING, "tip", -1, -1, tr != GZ_CHAIN_OK ? result_name(tr) : "malformed");
        if (gzp_wport_log_attempt(attempt)) gzp_log("wallet-coins incomplete why=tip attempt=%u", attempt);
        return 0;
    }
    pthread_mutex_lock(&w->mu);
    spends = w->spends;
    n_own = own_list_locked(w, own);
    pthread_mutex_unlock(&w->mu);
    for (uint32_t change = 0; change < 2 && !w->stop; change++)
        /* receive: the first `gap` addresses; change: until `gap` unused in a
         * row, a gap limit, since the wallet takes change indexes one after
         * another and a fixed range would stop seeing them (N-2, review of PR 90) */
        for (uint32_t j = 0, unused = 0;
             !w->stop && (change == 0 ? ((j < rreach || unused < w->gap) && j < GZP_WPORT_GAP_MAX)
                                      : ((j < w->mark + w->gap ||
                                          (wide ? j < (next_change > GZP_WPORT_CHANGE_WIDE ? next_change
                                                                                          : GZP_WPORT_CHANGE_WIDE) +
                                                          GZP_WPORT_WIDE_GAP
                                                : unused < w->gap)) &&
                                         j < GZP_WPORT_CHANGE_MAX));
             j++) {
            gzw_bip86_output o;
            size_t n = 0;
            int known = 0;   /* the history said whether this change address was used */
            if (change == 1) reach = j + 1;
            int never = 0;   /* and it said never */
            int rhist = 0;   /* a receive address the history says was used (paid, spent, or in the mempool) */
            if (change == 0) {
                /* the receive chain is read by its gap: an address paid and spent, or
                 * paid in the mempool, is used too (reviews of #139, B H-2 and M-1) */
                gz_script_history hr_s;
                gz_chain_result hr;
                if (!out_of(w, 0, j, &o)) {
                    failed = 1;
                    break;
                }
                hr = gz_chain_script_history(view, o.script_pubkey, sizeof o.script_pubkey, &hr_s);
                if (hr == GZ_CHAIN_OK) {
                    rhist = hr_s.confirmed_txs > 0 || hr_s.mempool_txs > 0;
                } else if (hr == GZ_CHAIN_NEEDS_OTHER_SOURCE) {
                    /* the source no longer has this history (a pruned node): no answer, never "never used";
                     * the read is not published and is asked again, as for a server that cannot be reached
                     * (D-chainwire-2) */
                    set_coins(w, GZP_COINS_SCANNING, "lookup", 0, (int)j, result_name(hr));
                    if (gzp_wport_log_attempt(attempt))
                        gzp_log("wallet-coins incomplete why=history chain=0 index=%u error=%s attempt=%u", (unsigned)j,
                                result_name(hr), attempt);
                    OPENSSL_cleanse(found, sizeof found);
                    return w->stop ? -1 : 0;
                } else if (hr == GZ_CHAIN_REJECTED || hr == GZ_CHAIN_NOT_FOUND) {
                    rhist = 1;          /* counted as used, its use not known */
                    recv_left = 1;
                } else if (hr != GZ_CHAIN_INVALID_ARG && hr != GZ_CHAIN_UNSUPPORTED) {
                    set_coins(w, GZP_COINS_SCANNING, "lookup", 0, (int)j, result_name(hr));
                    if (gzp_wport_log_attempt(attempt))
                        gzp_log("wallet-coins incomplete why=history chain=0 index=%u error=%s attempt=%u", (unsigned)j,
                                result_name(hr), attempt);
                    OPENSSL_cleanse(found, sizeof found);
                    return w->stop ? -1 : 0;
                } else {
                    recv_left = 1;      /* no history from this server: spent use not known */
                }
                if (rhist && j + 1 > recv_next) recv_next = j + 1;
            }
            if (change == 1 && j + 1 == GZP_WPORT_CHANGE_MAX) end_reached = 1;
            if (!out_of(w, change, j, &o)) {
                failed = 1;
                break;
            }
            if (wide && change == 1) {
                /* the restore case: whether the address was ever used, spent
                 * outputs too, not only what it holds now (H-1, review B of PR 93) */
                gz_script_history hs;
                gz_chain_result hr = gz_chain_script_history(view, o.script_pubkey, sizeof o.script_pubkey, &hs);
                if (hr == GZ_CHAIN_NEEDS_OTHER_SOURCE) {
                    /* as above: no answer, the wide read not settled and asked again (D-chainwire-2) */
                    set_coins(w, GZP_COINS_SCANNING, "lookup", 1, (int)j, result_name(hr));
                    if (gzp_wport_log_attempt(attempt))
                        gzp_log("wallet-coins incomplete why=history chain=1 index=%u error=%s attempt=%u", (unsigned)j,
                                result_name(hr), attempt);
                    OPENSSL_cleanse(found, sizeof found);
                    return w->stop ? -1 : 0;
                } else if (hr == GZ_CHAIN_OK) {
                    w->hist_refusals[j] = 0;
                    known = 1;
                    if (hs.confirmed_txs == 0 && hs.mempool_txs == 0) {
                        never = 1;   /* checked against the unspent outputs below (B2-1) */
                    } else {
                        if (j + 1 > next_change) next_change = j + 1;
                        unused = 0;
                    }
                } else if ((hr == GZ_CHAIN_REJECTED || hr == GZ_CHAIN_NOT_FOUND) &&
                           ++w->hist_refusals[j] >= GZP_WPORT_REFUSALS) {
                    /* refused again and again: counted as used, the read not settled */
                    if (j + 1 > next_change) next_change = j + 1;
                    unused = 0;
                    unsettled = 1;
                    refused_out = 1;
                    if (!left_out) {
                        left_out = "address_refused";
                        left_error = result_name(hr);
                        left_chain = 1;
                        left_index = (int)j;
                    }
                    gzp_log("wallet-coins left-out chain=1 index=%u error=%s (history)", (unsigned)j, result_name(hr));
                    continue;
                } else if (hr == GZ_CHAIN_INVALID_ARG || hr == GZ_CHAIN_UNSUPPORTED) {
                    unsettled = 1;   /* a view with no history: the wide read cannot be settled */
                    no_history = 1;
                } else {
                    set_coins(w, GZP_COINS_SCANNING, "lookup", 1, (int)j, result_name(hr));
                    if (gzp_wport_log_attempt(attempt))
                        gzp_log("wallet-coins incomplete why=history chain=1 index=%u error=%s attempt=%u", (unsigned)j,
                                result_name(hr), attempt);
                    OPENSSL_cleanse(found, sizeof found);
                    return w->stop ? -1 : 0;
                }
            }
            gz_chain_result r = gz_chain_script_outputs(view, o.script_pubkey, sizeof o.script_pubkey, outs,
                                                        GZP_WPORT_FIRST_ASK, &n, NULL);
            /* more outputs than a first lookup takes (33 dust outputs anyone
             * can send): asked again at the chain port's own cap (review of PR 88, M-1) */
            if (r == GZ_CHAIN_TOO_LARGE)
                r = gz_chain_script_outputs(view, o.script_pubkey, sizeof o.script_pubkey, outs, GZP_WPORT_ADDR_MAX,
                                            &n, NULL);
            uint8_t *refused = j < GZP_WPORT_CHANGE_MAX ? &w->refusals[change][j] : NULL;
            if (r == GZ_CHAIN_NEEDS_OTHER_SOURCE) {
                /* a source that no longer has the outputs: no answer, never "no coins"; nothing published, asked
                 * again (D-chainwire-2) */
                set_coins(w, GZP_COINS_SCANNING, "lookup", (int)change, (int)j, result_name(r));
                if (gzp_wport_log_attempt(attempt))
                    gzp_log("wallet-coins incomplete why=lookup chain=%u index=%u error=%s attempt=%u",
                            (unsigned)change, (unsigned)j, result_name(r), attempt);
                OPENSSL_cleanse(found, sizeof found);
                return w->stop ? -1 : 0;
            } else if (r == GZ_CHAIN_OK) {
                if (refused) *refused = 0;
                if (never && n == 0) {
                    unused++;
                    continue;   /* never used, and nothing there */
                }
                gz_chain_result ares = GZ_CHAIN_OK;
                int agrees = !never && wide && change == 0 && n > 0 ? history_agrees(view, &o, &no_history, &ares) : 1;
                if (never || agrees <= 0) {
                    /* the history says never used, the unspent outputs say
                     * otherwise: a server that lies or lags; the address is
                     * used, the read not settled (B2-1, review B of PR 93) */
                    if (agrees < 0) {
                        gzp_log("wallet-coins history-lookup-failed chain=%u index=%u error=%s (the read is not settled)",
                                (unsigned)change, (unsigned)j, result_name(ares));
                    } else {
                        gzp_log("wallet-coins history-disagrees chain=%u index=%u (outputs found; the read is not "
                                "settled)", (unsigned)change, (unsigned)j);
                        disagrees = 1;
                    }
                    unsettled = 1;
                    if (change == 1) {
                        if (j + 1 > next_change) next_change = j + 1;
                        unused = 0;
                    }
                } else if (!known) {
                    unused = n == 0 && !rhist ? unused + 1 : 0;
                }
            } else if (r == GZ_CHAIN_TOO_LARGE ||
                       ((r == GZ_CHAIN_REJECTED || r == GZ_CHAIN_NOT_FOUND) &&
                        (!refused || ++*refused >= GZP_WPORT_REFUSALS))) {
                /* an address that will not be read, too many outputs even at
                 * the cap, or a refusal again and again: left out, and the list
                 * is published marked incomplete, never held back for good (M-1) */
                if (!left_out) {
                    left_out = r == GZ_CHAIN_TOO_LARGE ? "address_too_large" : "address_refused";
                    left_error = result_name(r);
                    left_chain = (int)change;
                    left_index = (int)j;
                }
                gzp_log("wallet-coins left-out chain=%u index=%u error=%s", (unsigned)change, (unsigned)j,
                        result_name(r));
                unused = 0;   /* an address with outputs, unread: used */
                if (change == 1 && j + 1 > next_change) next_change = j + 1;   /* M-3, review B of PR 93 */
                if (change == 0) {
                    recv_left = 1;
                    if (j + 1 > recv_next) recv_next = j + 1;
                }
                continue;
            } else {
                /* could not ask (unreachable, a 5xx, a malformed answer), or a
                 * refusal not yet repeated: nothing published, asked again
                 * (review of PR 85) */
                set_coins(w, GZP_COINS_SCANNING, "lookup", (int)change, (int)j, result_name(r));
                if (gzp_wport_log_attempt(attempt))
                    gzp_log("wallet-coins incomplete why=lookup chain=%u index=%u error=%s attempt=%u",
                            (unsigned)change, (unsigned)j, result_name(r), attempt);
                OPENSSL_cleanse(found, sizeof found);
                return w->stop ? -1 : 0;
            }
            for (size_t i = 0; i < n; i++) {
                size_t at = nf;
                /* not confirmed at the tip this read stands at; or confirmed, and less deep than B */
                int above = !outs[i].confirmed || outs[i].height == 0 || outs[i].height > tip.height;
                int shallow = !above && tip.height - outs[i].height + 1 < w->burial;
                /* any output, in the mempool too, makes its change index used:
                 * the next one goes past it, never reused (N-2) */
                if (change == 1 && j + 1 > next_change) next_change = j + 1;
                if (change == 0 && j + 1 > recv_next) recv_next = j + 1;   /* in the mempool too (10.5) */
                /* only the wallet's own transactions pay its change addresses. One that is not known (a spend-back the
                 * journal no longer has) may spend a coin that is counted too, as itself or as another's: in the mempool, in
                 * a block that came while this read runs, or in one that a reorganisation may have put in another's place
                 * since (D-walletow-3). What it spends is asked for; when that cannot be known, and always while it is not
                 * confirmed at this read's tip, the list is not called complete */
                if (!own_seen(own, n_own, &outs[i]) && change == 1 && (above || shallow)) {
                    int learnt = asked++ < OWN_STRANGERS && own_learn(own, &n_own, view, outs[i].txid, seen, n_seen);
                    if (above || !learnt) stranger = 1;
                }
                if (n_seen < OWN_SEEN) {
                    memcpy(seen[n_seen].txid, outs[i].txid, 32);
                    seen[n_seen++].vout = outs[i].vout;
                }
                /* confirmed coins only (review A of PR 56, M5), at the tip this read stands at; the others are told as a sum */
                if (above) {
                    unconfirmed += outs[i].value;
                    continue;
                }
                /* what gzp_wport_publish would drop anyway (above the tip, change
                 * not yet buried) is left out before the largest are chosen, so it
                 * cannot push out coins the list keeps (third review of PR 88);
                 * such change is owned, so it is told beside the list (18, waiting_sat) */
                if (change == 1 && shallow) {
                    waiting.sat += outs[i].value;
                    if (waiting.n < GZP_WPORT_WAITING) {
                        gzt_coin *wc = &waiting.coin[waiting.n];
                        memcpy(wc->txid, outs[i].txid, 32);
                        wc->vout = outs[i].vout;
                        wc->amount = outs[i].value;
                        waiting.height[waiting.n++] = outs[i].height;
                    }
                    continue;
                }
                if (nf == GZP_WPORT_COINS) {
                    /* more coins than the list holds: incomplete, not complete
                     * (M-1), and the list keeps the largest, not the first met,
                     * so dust at an early address cannot push the real coins
                     * out (M-2, second review of PR 88; the wallet spends its
                     * 64 largest anyway) */
                    size_t m = 0;
                    truncated = 1;
                    for (size_t q = 1; q < nf; q++)
                        if (found[q].amount < found[m].amount) m = q;
                    if (outs[i].value <= found[m].amount) continue;
                    total -= found[m].amount;
                    at = m;
                } else {
                    nf++;
                }
                gzt_coin *c = &found[at];
                heights[at] = outs[i].height;
                memcpy(c->txid, outs[i].txid, 32);
                c->vout = outs[i].vout;
                c->amount = outs[i].value;
                c->change = change;
                c->index = j;
                memcpy(c->script, o.script_pubkey, 34);
                total += c->amount;
            }
        }
    if (w->stop) {
        OPENSSL_cleanse(found, sizeof found);
        return -1;
    }
    counts = own_counts(own, n_own);
    if (failed) unsettled = 1;   /* L2 of review A of PR 93 */
    /* change at the end of what a scan reads (or a mark from the journal that
     * far): settled with a warning, too_many_addresses, rather than pending for
     * good; the mark is kept, so nothing below it is handed out again (P97-5) */
    too_many = end_reached || w->mark + w->gap > GZP_WPORT_CHANGE_MAX;
    if (!left_out && w->mark + w->gap > GZP_WPORT_CHANGE_MAX) {
        left_out = "too_many_addresses";   /* change handed out past what a scan reads (M-3) */
        left_error = NULL;
        left_chain = 1;
        left_index = GZP_WPORT_CHANGE_MAX;
    }
    pthread_mutex_lock(&w->mu);
    if (next_change > w->next_change) w->next_change = next_change;
    if (recv_next > w->recv_used) w->recv_used = recv_next;
    w->unconfirmed_read = unconfirmed;
    w->waiting_read = waiting;
    w->recv_read = 1;
    w->recv_base = rbase;
    w->recv_left_out = recv_left;
    if (wide) w->wide_reach = reach;
    if (wide && w->wide && w->marks.save) {
        /* read wide (no mark, or a restore): the mark goes past what was
         * found, and the read is done, only when every change address was
         * settled (H-1, M-3 of review B of PR 93; L2 of review A) */
        uint32_t m = w->next_change > w->mark ? w->next_change : w->mark;
        if (unsettled) {
            /* the cause, in status (P97-1; review A of PR 93, round 2): a
             * derivation that failed or a server with no history cannot settle
             * with this view, so it is not asked again this run */
            const char *cause = failed       ? "derivation_failed"
                                : no_history ? "no_history"
                                : refused_out ? "history_refused"
                                : disagrees  ? "history_disagrees"
                                             : "reading";
            w->coin_list.change_mark = cause;
            w->wide_final = failed || no_history;
            if (gzp_wport_log_attempt(attempt))
                gzp_log("wallet-change-mark wide read not settled cause=%s: still pending, plans refused (attempt=%u)",
                        cause, attempt);
        } else if (w->marks.save(w->marks.ctx, m, 0) == 0) {
            w->mark = m;
            w->wide = 0;
            w->coin_list.change_mark = too_many ? "too_many_addresses" : "kept";
            if (too_many)
                gzp_log("wallet-change-mark change is handed out to the end of what a scan reads (%u addresses): "
                        "coins past it are not listed", (unsigned)GZP_WPORT_CHANGE_MAX);
            gzp_log("wallet-change-mark wide read done mark=%u", (unsigned)m);
        } else {
            gzp_log("wallet-change-mark-not-kept after the wide scan mark=%u", (unsigned)m);
        }
    }
    pthread_mutex_unlock(&w->mu);
    /* a transaction of the wallet's own moved while this read ran: it may hold a coin and what came of it both, or
     * neither. Nothing published, the figures stay as they were, and it is read again. In one hold of the mutex with the
     * publishing: a plan ends on the loop's thread */
    pthread_mutex_lock(&w->mu);
    torn = counts == OWN_TWICE || w->spends != spends;
    w->overtaken = torn ? overtaken + 1 : 0;
    if (torn) {
        set_coins_locked(w, GZP_COINS_SCANNING, "coin_spent", -1, -1, NULL);
        /* no server failed: nobody's attention (11.4), unless it goes on: a server that keeps showing both */
        if (w->overtaken <= GZP_WPORT_OVERTAKEN_QUIET) w->coin_list.attempts = 0;
    } else {
        publish_locked(w, found, heights, nf, tip.height);
        if (left_out)
            set_coins_locked(w, GZP_COINS_INCOMPLETE, left_out, left_chain, left_index, left_error);
        else if (truncated)
            set_coins_locked(w, GZP_COINS_INCOMPLETE, "too_many_coins", -1, -1, NULL);
        else
            set_coins_locked(w, GZP_COINS_COMPLETE, NULL, -1, -1, NULL);
        if (counts == OWN_MISSED || stranger) behind_locked(w, "coin_spent");   /* not what is owned, perhaps: told */
    }
    pthread_mutex_unlock(&w->mu);
    if (torn) {
        gzp_log("wallet-coins incomplete why=coin-spent attempt=%u (a funding moved while the coins were read)", attempt);
        OPENSSL_cleanse(found, sizeof found);
        return 0;
    }
    gzp_log("wallet-coins count=%zu total_sat=%llu lookups-failed=%d%s%s", nf, (unsigned long long)total, failed,
            left_out || truncated ? " incomplete=" : "", left_out ? left_out : truncated ? "too_many_coins" : "");
    OPENSSL_cleanse(found, sizeof found);
    return 1;
}

uint32_t gzp_wport_retry_ms(uint32_t base, unsigned n)
{
    uint64_t ms = base;
    while (n-- > 0 && ms < GZP_WPORT_RETRY_CAP_MS) ms *= 2;
    return ms > GZP_WPORT_RETRY_CAP_MS ? GZP_WPORT_RETRY_CAP_MS : (uint32_t)ms;
}

uint32_t gzp_wport_failed_retry_ms(uint32_t base, unsigned n, int wide)
{
    uint32_t ms = gzp_wport_retry_ms(base, n);
    /* an ordinary scan is about 40 requests: after an outage the coin list
     * is wanted soon (L-4, review B of PR 101) */
    return !wide && ms > GZP_WPORT_RETRY_CAP_PLAIN_MS ? GZP_WPORT_RETRY_CAP_PLAIN_MS : ms;
}

int gzp_wport_scan_until(gzp_wport_t *w, const gz_chain *view, uint32_t wait_ms)
{
    unsigned unsettled = 0, failed_in_row = 0, overtaken_in_row = 0;
    if (w->published) {   /* a re-read: its attempts are its own (reviews of #139, A L3) */
        pthread_mutex_lock(&w->mu);
        w->coin_list.attempts = 0;
        pthread_mutex_unlock(&w->mu);
    }
    for (unsigned tries = 1;; tries++) {
        int r = gzp_wport_scan_view(w, view);
        int pending, final;
        unsigned overtaken;
        const char *cause;
        uint32_t ms = wait_ms;
        if (r < 0) return r;
        pthread_mutex_lock(&w->mu);
        pending = w->wide;
        final = w->wide_final;
        overtaken = w->overtaken;
        cause = w->coin_list.change_mark;
        pthread_mutex_unlock(&w->mu);
        if (r == 1 && !pending) return 1;
        if (r == 1) failed_in_row = 0;
        if (r == 1) {
            /* published, the wide read not settled: asked again later and later,
             * and not at all for a cause asking cannot cure, nor after
             * GZP_WPORT_UNSETTLED_MAX reads; plans stay refused (M1 of review A,
             * P97-1 of review B of PR 97) */
            if (final) {
                gzp_log("wallet-change-mark wide read stopped cause=%s: asked again at the next start "
                        "(plans stay refused)", cause ? cause : "unknown");
                return 1;
            }
            /* after the tenth read, a cause that can clear by itself (a server
             * that refused or lagged) is asked again once an hour, not only at
             * the next start (R2-3, review B of PR 97) */
            if (++unsettled >= GZP_WPORT_UNSETTLED_MAX)
                ms = w->slow_retry_ms ? w->slow_retry_ms : GZP_WPORT_SLOW_RETRY_MS;
            else
                ms = gzp_wport_retry_ms(wait_ms, unsettled - 1);
            gzp_log("wallet-change-mark wide read not settled cause=%s: asked again in %u ms", cause ? cause : "unknown",
                    (unsigned)ms);
        } else if (overtaken) {
            /* every server answered: read again soon, and later and later if it goes on */
            ms = gzp_wport_failed_retry_ms(wait_ms < GZP_WPORT_AGAIN_MS ? wait_ms : GZP_WPORT_AGAIN_MS, overtaken_in_row++,
                                           pending);
        } else {
            /* nothing published (an unreachable server, a 5xx, a malformed answer,
             * a refusal not yet repeated): asked again later and later too
             * (R2-1, review B of PR 97) */
            ms = gzp_wport_failed_retry_ms(wait_ms, failed_in_row++, pending);
            /* no coin list without the tip and every address: every lobby would be
             * refused, so say so and ask again (review B of PR 83, L-2; review of PR 85) */
            if (gzp_wport_log_attempt(tries))
                gzp_log("wallet-coins retry attempt=%u retry_ms=%u (funding waits for the coin list; logged at the "
                        "first and every 10th attempt)", tries, (unsigned)ms);
        }
        for (uint32_t t = 0; t < ms && !w->stop; t += 100) {
            struct timespec ts = {0, (long)(ms - t < 100 ? ms - t : 100) * 1000000L};
            nanosleep(&ts, NULL);
        }
        if (w->stop) return -1;
    }
}

#ifdef GZP_HAVE_CURL
/* The scan over `view`, then again at each new block and when asked, until stopped. */
static void scan_loop(gzp_wport_t *w, gz_chain *view_p)
{
#define view (*view_p)
    if (gzp_wport_scan_until(w, &view, GZP_WPORT_TIP_RETRY_MS) == 1) {
        /* Then again at each new block, and when asked (POST /wallet/refresh), so a
         * coin received after the start is seen without one. Not while a funding plan
         * is live: a lobby's plan keeps the list it was made from. */
        uint32_t poll = w->wnet == GZW_NET_REGTEST ? 2000 : GZP_WPORT_TIP_POLL_MS;
        int deferred = 0;
        while (!w->stop) {
            int newb = 0, asked, d;
            for (uint32_t t = 0; t < poll && !w->stop; t += 100) {
                struct timespec ts = {0, 100000000L};
                if (w->rescan && !deferred) break;   /* a request, not yet deferred: at once */
                nanosleep(&ts, NULL);
            }
            if (w->stop) break;
            asked = w->rescan;
            if (!w->no_block_poll) {
                gz_chain_tip tp;
                memset(&tp, 0, sizeof tp);
                if (gz_chain_tip_get(&view, &tp) == GZ_CHAIN_OK && tp.height != 0) {
                    pthread_mutex_lock(&w->mu);
                    newb = tp.height != w->tip;
                    pthread_mutex_unlock(&w->mu);
                }
            }
            d = gzp_wport_rescan_due(w, newb);
            if (d == 2) {
                if (!deferred && asked) gzp_log("wallet-coins rescan-deferred (a funding plan is live; the request is kept)");
                deferred = 1;
                continue;
            }
            deferred = 0;
            if (d != 1) continue;
            gzp_log("wallet-coins rescan why=%s", asked ? "asked" : "new-block");
            if (gzp_wport_scan_until(w, &view, GZP_WPORT_TIP_RETRY_MS) < 0) break;
        }
    }
#undef view
}

/* The scan, in a thread of its own (it may wait on a slow server; the loop never does): an Esplora server. */
static void *scan_thread(void *arg)
{
    gzp_wport_t *w = arg;
    gz_http http, traced;
    gzpc_http_t trace;
    gz_http_curl_config hc;
    gz_esplora_config cfg;
    gz_chain view;
    memset(&hc, 0, sizeof hc);
    if (!gz_http_curl_create(&http, &hc)) return NULL;
    gz_esplora_config_default(&cfg);
    cfg.base_url = w->url;
    cfg.pacer = gzp_chain_pacer(w->url, w->wnet == GZW_NET_REGTEST);   /* the server's pace, with the chain adapter's */
    cfg.throttle_waits = 6;   /* a 429 waited out, as the chain adapter's clients do (B22, F22) */
    gzpc_http_wrap(&trace, &http, GZPC_CLIENT_WALLET, &traced);   /* chain.http (B16); http stays ours */
    gzpc_http_set_servers(&trace, &w->url, 1);
    if (gz_esplora_create(&cfg, &traced, &view) != GZ_CHAIN_OK) {
        gz_http_curl_destroy(&http);
        return NULL;
    }
    pthread_mutex_lock(&w->mu);
    w->http_live = &http;
    pthread_mutex_unlock(&w->mu);
    scan_loop(w, &view);
    pthread_mutex_lock(&w->mu);
    w->http_live = NULL;
    pthread_mutex_unlock(&w->mu);
    gz_chain_destroy(&view);
    gz_http_curl_destroy(&http);
    return NULL;
}

/* The same over an Electrum server or the person's own node (D-chainwire-2: a pruned node's
 * "needs another source" leaves the scan incomplete, asked again). */
static void *scan_thread_source(void *arg)
{
    gzp_wport_t *w = arg;
    gzp_chain_client_t *k = calloc(1, sizeof *k);
    char why[200];
    if (!k) return NULL;
    if (gzp_chain_client_open(k, &w->src, 1, w->src_net, 0, &w->src_opts, why, sizeof why) != 0) {
        gzp_log("wallet-coins source-refused why=%s", why);
        gzp_chain_client_close(k);
        free(k);
        return NULL;
    }
    pthread_mutex_lock(&w->mu);
    w->client_live = k;
    pthread_mutex_unlock(&w->mu);
    scan_loop(w, k->view);
    pthread_mutex_lock(&w->mu);
    w->client_live = NULL;
    pthread_mutex_unlock(&w->mu);
    gzp_chain_client_close(k);
    free(k);
    return NULL;
}
#endif

void gzp_wport_set_source_opts(gzp_wport_t *w, const gzp_chain_opts_t *o)
{
    if (o) w->src_opts = *o;
    w->src_opts.accepted = NULL;   /* one source: no comparing backend */
    w->src_opts.accept_ctx = NULL;
}

int gzp_wport_scan_move(gzp_wport_t *w, const gz_source_spec *src, gz_network net)
{
#ifdef GZP_HAVE_CURL
    char addr[GZ_SOURCE_URL_MAX + 16];
    gz_source_spec next;
    if (!src || !w->have_master) return -1;
    if (!w->th_on) return 0;   /* no scan started: nothing follows the chain sources */
    next = *src;
    /* the scan ends as at close: no further lookup, the one under way interrupted */
    pthread_mutex_lock(&w->mu);
    w->stop = 1;
    if (w->http_live) gz_http_curl_interrupt((gz_http *)w->http_live, true);
    if (w->client_live) gzp_chain_client_interrupt((gzp_chain_client_t *)w->client_live, 1);
    pthread_mutex_unlock(&w->mu);
    pthread_join(w->th, NULL);
    w->th_on = 0;
    gz_source_address(&next, addr, sizeof addr);
    gzp_log("wallet-scan-moved kind=%s address=%s", gz_source_kind_name(next.kind), addr);
    return gzp_wport_scan_start_source(w, &next, net, w->gap);
#else
    (void)w;
    (void)src;
    (void)net;
    return -1;
#endif
}

int gzp_wport_scan_start_source(gzp_wport_t *w, const gz_source_spec *src, gz_network net, uint32_t gap)
{
#ifdef GZP_HAVE_CURL
    char addr[GZ_SOURCE_URL_MAX + 16];
    if (!src) return -1;
    gz_source_address(src, addr, sizeof addr);
    gzp_log("wallet-scan-source kind=%s address=%s", gz_source_kind_name(src->kind), addr);
    if (src->kind == GZ_SOURCE_ESPLORA) {
        w->src = *src;   /* kept: the url below points into it */
        return gzp_wport_scan_start(w, w->src.url, gap);
    }
    if (!w->have_master || w->th_on) return -1;
    w->src = *src;
    w->src_net = net;
    w->gap = gap;
    w->stop = 0;
    if (pthread_create(&w->th, NULL, scan_thread_source, w) != 0) return -1;
    w->th_on = 1;
    return 0;
#else
    (void)w;
    (void)src;
    (void)net;
    (void)gap;
    return -1;
#endif
}

int gzp_wport_scan_start(gzp_wport_t *w, const char *url, uint32_t gap)
{
#ifdef GZP_HAVE_CURL
    if (!w->have_master || !url || w->th_on) return -1;
    w->url = url;
    w->gap = gap;
    w->stop = 0;
    if (pthread_create(&w->th, NULL, scan_thread, w) != 0) return -1;
    w->th_on = 1;
    return 0;
#else
    (void)w;
    (void)url;
    (void)gap;
    return -1;
#endif
}

int gzp_wport_set_marks(gzp_wport_t *w, const gzp_wport_marks_t *m)
{
    uint32_t mark = 0;
    int wide = 0;
    if (!m || !m->load || !m->save || m->load(m->ctx, &mark, &wide) != 0) return -1;
    gzp_log("wallet-change-mark mark=%u wide=%d", (unsigned)mark, wide);
    if (wide == 2)
        gzp_log("wallet-change-mark-not-opened: change.gzm did not open (damaged, foreign, or another file); read as "
                "missing: the change chain is read wide, then a new mark is kept; the person is told");
    pthread_mutex_lock(&w->mu);
    w->marks = *m;
    w->mark = mark;
    w->wide = wide != 0;
    if (mark > w->next_change) w->next_change = mark;
    w->coin_list.change_mark = wide == 2 ? "not_opened" : wide ? "reading" : "kept";
    /* the pending read is kept before anything else, so a stop before it is
     * done leaves it pending, never a mark that looks settled (M-1) */
    if (w->wide && m->save(m->ctx, mark, 1) != 0)
        gzp_log("wallet-change-mark-not-kept the pending wide read (pending in memory; plans are refused)");
    pthread_mutex_unlock(&w->mu);
    return 0;
}

int gzp_wport_set_receive_marks(gzp_wport_t *w, const gzp_wport_rmarks_t *m)
{
    uint32_t mark = 0;
    int missing = 0;
    if (!m || !m->load || !m->save || m->load(m->ctx, &mark, &missing) != 0) return -1;
    gzp_log("wallet-receive-mark mark=%u missing=%d", (unsigned)mark, missing);
    if (missing == 2)
        gzp_log("wallet-receive-mark-not-opened: receive.gzm did not open (damaged, foreign, or another file); read as "
                "missing: no address is given before the coin list is read");
    pthread_mutex_lock(&w->mu);
    w->rmarks = *m;
    w->rmark = mark;
    w->rmark_missing = missing != 0;
    pthread_mutex_unlock(&w->mu);
    return 0;
}

int gzp_wport_new_address(gzp_wport_t *w, char *out, size_t cap)
{
    uint32_t i;
    return gzp_wport_take_receive(w, &i, out, cap, "wallet-address");
}

uint32_t gzp_wport_receive_mark(gzp_wport_t *w)
{
    uint32_t m;
    pthread_mutex_lock(&w->mu);
    m = w->rmark;
    pthread_mutex_unlock(&w->mu);
    return m;
}

/* The next receive index under the rules (the mark, what the chain shows used, the payout floor, never 0) and
 * whether it may be given now. Under the mutex. */
static int next_receive_locked(const gzp_wport_t *w, uint32_t *index)
{
    uint32_t i, gap = w->gap ? w->gap : GZP_WPORT_RECEIVE_GAP;
    uint32_t used = w->recv_used > w->payout_floor ? w->recv_used : w->payout_floor;
    int r = GZP_ADDR_OK;
    i = w->rmark > used ? w->rmark : used;
    if (i < GZP_WPORT_RECEIVE_FIRST) i = GZP_WPORT_RECEIVE_FIRST;
    if (!w->rmarks.save) {
        r = GZP_ADDR_NOT_KEPT;   /* nowhere to keep it: a restart could give it again */
    } else if (!w->recv_read || w->recv_left_out || w->floor_wait ||
               (w->payout_floor > w->rmark && w->payout_floor > w->recv_base)) {
        /* rev286a M-1: nor before the node told the payout floor, nor while the published read stopped short
         * of the floor plus the gap (a lost mark below payout_high): the read asked for is awaited */
        /* at every load, not only a lost mark: an older copy of the file is
         * corrected by what the chain shows used (reviews of #139, B M-2, M-3) */
        r = GZP_ADDR_BUSY;
    } else if (i + gap >= GZP_WPORT_GAP_MAX) {
        r = GZP_ADDR_FULL;       /* past what a scan reads, its coins would be out of sight */
    } else if (i >= (used > GZP_WPORT_RECEIVE_FIRST ? used : GZP_WPORT_RECEIVE_FIRST) + gap) {
        r = GZP_ADDR_UNPAID;     /* a gap-limited read after a restore would stop before it (B H-2) */
    }
    *index = i;
    return r;
}

int gzp_wport_take_receive(gzp_wport_t *w, uint32_t *index, char *out, size_t cap, const char *what)
{
    gzw_bip86_output o;
    uint32_t i;
    int r;
    char tmp[128];
    *index = 0;
    if (!out) {
        out = tmp;
        cap = sizeof tmp;
    }
    memset(&o, 0, sizeof o);
    if (!w->have_master) return GZP_ADDR_NO_WALLET;
    pthread_mutex_lock(&w->mu);
    r = next_receive_locked(w, &i);
    if (r != GZP_ADDR_OK) {
    } else if (!out_of(w, 0, i, &o) || strlen(o.address) + 1 > cap) {
        r = GZP_ADDR_NOT_KEPT;
    } else if (w->rmarks.save(w->rmarks.ctx, i + 1) != 0) {
        r = GZP_ADDR_NOT_KEPT;   /* not kept: not given */
    } else {
        w->rmark = i + 1;
        w->rmark_missing = 0;
        memcpy(out, o.address, strlen(o.address) + 1);
        *index = i;
    }
    pthread_mutex_unlock(&w->mu);
    if (r == GZP_ADDR_OK) gzp_log("%s index=%u (the mark kept first)", what, (unsigned)i);
    else gzp_log("%s-refused index=%u why=%d", what, (unsigned)i, r);
    OPENSSL_cleanse(&o, sizeof o);
    return r;
}

int gzp_wport_peek_receive(gzp_wport_t *w, uint32_t *index, uint32_t *mark, char *out, size_t cap)
{
    gzw_bip86_output o;
    int r;
    *index = 0;
    *mark = 0;
    memset(&o, 0, sizeof o);
    if (!w->have_master) return GZP_ADDR_NO_WALLET;
    pthread_mutex_lock(&w->mu);
    r = next_receive_locked(w, index);
    *mark = w->rmark;
    pthread_mutex_unlock(&w->mu);
    if (r == GZP_ADDR_OK && (!out || !out_of(w, 0, *index, &o) || strlen(o.address) + 1 > cap)) r = GZP_ADDR_NOT_KEPT;
    if (r == GZP_ADDR_OK) memcpy(out, o.address, strlen(o.address) + 1);
    OPENSSL_cleanse(&o, sizeof o);
    return r;
}

int gzp_wport_receive_address(gzp_wport_t *w, uint32_t index, char *out, size_t cap)
{
    gzw_bip86_output o;
    int ok;
    memset(&o, 0, sizeof o);
    if (!w->have_master) return 0;
    ok = out_of(w, 0, index, &o) && strlen(o.address) + 1 <= cap;
    if (ok) memcpy(out, o.address, strlen(o.address) + 1);
    OPENSSL_cleanse(&o, sizeof o);
    return ok;
}

int gzp_wport_receive_script(gzp_wport_t *w, uint32_t index, uint8_t script[34])
{
    gzw_bip86_output o;
    int ok;
    memset(&o, 0, sizeof o);
    if (!w->have_master) return 0;
    ok = out_of(w, 0, index, &o);
    if (ok) memcpy(script, o.script_pubkey, 34);
    OPENSSL_cleanse(&o, sizeof o);
    return ok;
}

int gzp_wport_receive_key(gzp_wport_t *w, uint32_t index, uint8_t key[33])
{
    gzw_bip86_output o;
    int ok;
    memset(&o, 0, sizeof o);
    if (!w->have_master) return 0;
    ok = out_of(w, 0, index, &o);
    if (ok) {
        key[0] = 0x02;
        memcpy(key + 1, o.internal_key, 32);
    }
    OPENSSL_cleanse(&o, sizeof o);
    return ok;
}

static int plan_live_locked(const gzp_wport_t *w)
{
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->used[k] || w->pend[k].used == 1) return 1;
    return 0;
}

int gzp_wport_request_rescan(gzp_wport_t *w)
{
    int live;
    if (!w->have_master || !w->th_on) return 0;
    pthread_mutex_lock(&w->mu);
    live = plan_live_locked(w);
    w->rescan = 1;
    pthread_mutex_unlock(&w->mu);
    return live ? -1 : 1;
}

int gzp_wport_rescan_due(gzp_wport_t *w, int new_block)
{
    int r;
    pthread_mutex_lock(&w->mu);
    if (!w->rescan && !new_block) r = 0;
    else if (plan_live_locked(w)) {
        r = 2;
        if (new_block) behind_locked(w, "funding_plan_live");   /* what that block paid is in no figure yet */
    } else {
        w->rescan = 0;
        r = 1;
    }
    pthread_mutex_unlock(&w->mu);
    return r;
}

void gzp_wport_wait_payout_floor(gzp_wport_t *w)
{
    pthread_mutex_lock(&w->mu);
    w->floor_wait = 1;
    pthread_mutex_unlock(&w->mu);
}

void gzp_wport_payout_floor_known(gzp_wport_t *w, uint32_t floor)
{
    gzp_wport_set_payout_floor(w, floor);
    pthread_mutex_lock(&w->mu);
    w->floor_wait = 0;                                                                    /* RULE-WPORT:FLOOR_WAIT */
    pthread_mutex_unlock(&w->mu);
}

void gzp_wport_set_payout_floor(gzp_wport_t *w, uint32_t floor)
{
    pthread_mutex_lock(&w->mu);
    if (floor > w->payout_floor) w->payout_floor = floor;
    /* rev286a M-1: a floor past the mark and past what the published read covered: read again to it plus
     * the gap (the scan computes its reach from the floor) */
    if (w->recv_read && w->payout_floor > w->rmark && w->payout_floor > w->recv_base) w->rescan = 1;   /* RULE-WPORT:FLOOR_RESCAN */
    pthread_mutex_unlock(&w->mu);
    gzp_log("wallet-receive-floor payout=%u", (unsigned)floor);
}

size_t gzp_wport_snapshot(gzp_wport_t *w, gzt_coin *coins, uint32_t *heights, uint8_t *held, size_t max,
                          uint32_t *tip, int *published, gzp_wport_sums_t *sums)
{
    size_t n = 0;
    *tip = 0;
    *published = 0;
    if (sums) memset(sums, 0, sizeof *sums);
    if (!w->have_master) return 0;
    pthread_mutex_lock(&w->mu);
    for (; n < w->n_coins && n < max; n++) {
        coins[n] = w->coins[n];
        heights[n] = w->coin_height[n];
        held[n] = w->held[n] ? GZP_HELD_PLAN : GZP_HELD_NOT;
    }
    for (size_t i = 0; i < w->waiting.n && n < max; i++, n++) {
        coins[n] = w->waiting.coin[i];
        heights[n] = w->waiting.height[i];
        held[n] = GZP_HELD_BURIAL;
    }
    *tip = w->tip;
    *published = w->published;
    if (sums) {
        sums->unconfirmed = w->unconfirmed;
        sums->waiting = w->waiting.sat;
    }
    pthread_mutex_unlock(&w->mu);
    return n;
}

void gzp_wport_require_marks(gzp_wport_t *w)
{
    pthread_mutex_lock(&w->mu);
    w->need_marks = 1;
    pthread_mutex_unlock(&w->mu);
}

int gzp_wport_invent(gzp_wport_t *w)
{
    gzw_bip86_output o;
    gzt_coin *c;
    if (!w->have_master || w->n_coins || !out_of(w, 0, 0, &o)) return -1;
    c = &w->coins[w->n_coins++];
    SHA256((const unsigned char *)"gazpacho/test-invented-coin", 27, c->txid);
    c->vout = 0;
    c->amount = 1000000000;   /* 10 coins: an invented one, never on any chain */
    c->change = 0;
    c->index = 0;
    memcpy(c->script, o.script_pubkey, 34);
    w->published = 1;
    w->coin_list.state = GZP_COINS_COMPLETE;
    gzp_log("wallet-coins invented=1 (test build, no chain)");
    return 0;
}

#ifdef GZP_TEST_BUILD
int gzp_wport_invent_receive(gzp_wport_t *w)
{
    pthread_mutex_lock(&w->mu);
    w->recv_read = 1;   /* no chain: nothing is used on it, so the receive chain counts as read */
    w->recv_base = UINT32_MAX;   /* and as read past any floor */
    w->recv_left_out = 0;
    pthread_mutex_unlock(&w->mu);
    gzp_log("wallet-receive invented=1 (test build, no chain)");
    return 0;
}
#endif

void gzp_wport_close(gzp_wport_t *w)
{
    if (w->th_on) {
        /* The scan ends at once: no further lookup, the one under way interrupted. */
        pthread_mutex_lock(&w->mu);
        w->stop = 1;
#ifdef GZP_HAVE_CURL
        if (w->http_live) gz_http_curl_interrupt((gz_http *)w->http_live, true);
        if (w->client_live) gzp_chain_client_interrupt((gzp_chain_client_t *)w->client_live, 1);
#endif
        pthread_mutex_unlock(&w->mu);
        pthread_join(w->th, NULL);
        w->th_on = 0;
    }
    free(w->chg);
    w->chg = NULL;
    if (w->have_master) pthread_mutex_destroy(&w->mu);
    for (int k = 0; k < GZP_WPORT_PLANS; k++)
        if (w->used[k]) gzt_funding_wipe(&w->plans[k]);
    OPENSSL_cleanse(w, sizeof *w);
}
