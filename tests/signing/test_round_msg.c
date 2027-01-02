/* Tests of the round message codecs (core/signing/round_msg.c) against
 * spec/messages.md sections 4 and 7: vector M1 (envelope, records, message
 * hash and signature), the round trip of every kind, and each rule of 4.2
 * broken in turn (messages.md section 12, tests 1 to 6). */
#include "gazpacho/round_msg.h"
#include "gazpacho/signing.h"
#include "../check.h"
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t unhex(const char *h, uint8_t *out)
{
    size_t n = 0;
    while (*h) {
        if (*h == ' ' || *h == '\n') { h++; continue; }
        unsigned v;
        if (sscanf(h, "%2x", &v) != 1) abort();
        out[n++] = (uint8_t)v;
        h += 2;
    }
    return n;
}

/* ---- M1: a lobby `ready`, the only section 11 vector of a signed message ---- */
static void test_m1(void)
{
    uint8_t msg[256], hash[32], want[32], key[33];
    size_t n = unhex("ce37 677a6601 0016 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2"
                     "0220 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2"
                     "0404 00000001"
                     "0620 d1db6ddfd5a2c12ae197036f285457ae6ceaf468c2a47fb71691dde4b1153942"
                     "f040 7eb07e7116d893db0aa57ca3c88fd1b7c67aeb5a0772923c08a4f10350197cbc"
                     "08c19ce8d566df618ab0df88d9773f5089c63b83d4fc99636a5ba7f433762627", msg);
    CHECK(n == 180);
    uint16_t kind;
    const uint8_t *scope, *rec;
    size_t rlen;
    CHECK(gz_rmsg_open(msg + 2, n - 2, &kind, &scope, &rec, &rlen) == GZ_RMSG_OK && kind == 22);
    /* records 2, 4, 6 then 240: the signature covers everything before 240 */
    size_t signed_len = 2 + 32 + 2 + 4 + 2 + 32;
    CHECK(rlen == signed_len + 2 + 64 && rec[signed_len] == 0xf0 && rec[signed_len + 1] == 0x40);
    gz_rmsg_hash(kind, scope, rec, signed_len, hash);
    unhex("683a9673360b942f37224c92dfeb58765fc9085e14bae4c6120b46c5be42f8d0", want);
    CHECK(memcmp(hash, want, 32) == 0);
    unhex("024322bd904fa9770421b0b48f08e961d473f3ee9a36a5bc85fa3cac30fa2e15ae", key);
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    secp256k1_xonly_pubkey xk;
    CHECK(secp256k1_xonly_pubkey_parse(ctx, &xk, key + 1));
    CHECK(secp256k1_schnorrsig_verify(ctx, rec + signed_len + 2, hash, 32, &xk));
    hash[0] ^= 1;
    CHECK(!secp256k1_schnorrsig_verify(ctx, rec + signed_len + 2, hash, 32, &xk));   /* the control */
    secp256k1_context_destroy(ctx);
    uint8_t h2[GZ_RMSG_HEADER];
    CHECK(gz_rmsg_header(h2, sizeof h2, kind, scope) == GZ_RMSG_HEADER && memcmp(h2, msg + 2, GZ_RMSG_HEADER) == 0);
    msg[2] ^= 1;
    CHECK(gz_rmsg_open(msg + 2, n - 2, &kind, &scope, &rec, &rlen) == GZ_RMSG_E_PROTOCOL);
    CHECK(gz_rmsg_open(msg + 2, GZ_RMSG_HEADER - 1, &kind, &scope, &rec, &rlen) == GZ_RMSG_E_SHORT);
}

/* ---- round_propose ---- */

typedef struct {
    gz_tree_proposal_t p;
    gz_tree_participant_t parts[GZ_RMSG_MAX_PARTICIPANTS + 1];
    uint8_t funding_tx[200], round_id[32], check_id[32], host_random[32], hashes[36 * 2];
    gz_rmsg_propose_in_t in;
} prop_t;

static void fill(uint8_t *p, size_t n, uint8_t seed) { for (size_t i = 0; i < n; i++) p[i] = (uint8_t)(seed + 7 * i); }

static void prop_make(prop_t *x, size_t n_participants)
{
    memset(x, 0, sizeof *x);
    for (size_t i = 0; i < n_participants; i++) {
        fill(x->parts[i].factory_key, 33, (uint8_t)(1 + i));
        fill(x->parts[i].contribution_key, 33, (uint8_t)(40 + i));
        fill(x->parts[i].bind_by_contribution, 64, (uint8_t)(120 + i));
    }
    fill(x->funding_tx, sizeof x->funding_tx, 9);
    fill(x->round_id, 32, 11); fill(x->check_id, 32, 12); fill(x->host_random, 32, 13);
    gz_tree_proposal_t *p = &x->p;
    p->purpose = 1; p->terms_version = 0x01020304u; fill(p->terms_digest, 32, 14);
    fill(p->funding_txid, 32, 15); p->funding_vout = 0x00010203u; p->funding_amount = 802827u;
    p->funding_script[0] = 0x51; p->funding_script[1] = 0x20; fill(p->funding_script + 2, 32, 16); p->funding_script_len = 34;
    p->funding_tx = x->funding_tx; p->funding_tx_len = 154;
    p->participants = x->parts; p->n_participants = n_participants;
    p->n_tiers = 1; p->tier_sizes[0] = 45;
    p->end_height = 330796; p->tree_anchors = 1; p->tree_feerate = 100; p->lstock_delay = 144;
    p->fixed_levels = 3; p->k = 1; p->layer_step = 144; p->layer_states = 4;
    p->nonces_due_ms = 60000; p->sigs_due_ms = 59999;
    x->in.round_id = x->round_id; x->in.check_id = x->check_id; x->in.host_random = x->host_random;
    x->in.p = p;
}

static uint8_t g_buf[1 << 17], g_buf2[1 << 17];

/* Encode with a stand-in signature; returns the records' length. */
static size_t prop_encode(const prop_t *x, uint8_t *out, size_t cap)
{
    size_t n = gz_rmsg_propose_encode(&x->in, out, cap);
    if (!n) return 0;
    uint8_t sig[64];
    fill(sig, 64, 99);
    gz_rmsg_wr_t w;
    gz_rmsg_wr_init(&w, out + n, cap - n);
    gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
    return gz_rmsg_wr_ok(&w) ? n + w.n : 0;
}

static int prop_same(const gz_rmsg_propose_t *m, const prop_t *x)
{
    const gz_tree_proposal_t *a = &m->p, *b = &x->p;
    int ok = a->purpose == b->purpose && a->terms_version == b->terms_version && !memcmp(a->terms_digest, b->terms_digest, 32) &&
             !memcmp(a->funding_txid, b->funding_txid, 32) && a->funding_vout == b->funding_vout &&
             a->funding_amount == b->funding_amount && !memcmp(a->funding_script, b->funding_script, 34) &&
             a->funding_script_len == 34 && a->funding_tx_len == b->funding_tx_len &&
             !memcmp(a->funding_tx, b->funding_tx, b->funding_tx_len) && a->n_participants == b->n_participants &&
             a->n_tiers == b->n_tiers && a->end_height == b->end_height && a->tree_anchors == b->tree_anchors &&
             a->tree_feerate == b->tree_feerate && a->lstock_delay == b->lstock_delay && a->n_lstock_hashes == b->n_lstock_hashes &&
             a->fixed_levels == b->fixed_levels && a->k == b->k && a->layer_step == b->layer_step &&
             a->layer_states == b->layer_states && a->has_distribution == (x->in.distribution != NULL) && a->placement == 0 &&
             a->nonces_due_ms == b->nonces_due_ms && a->sigs_due_ms == b->sigs_due_ms &&
             !memcmp(m->round_id, x->round_id, 32) && !memcmp(m->check_id, x->check_id, 32) &&
             !memcmp(m->host_random, x->host_random, 32) && m->has_attempt == x->in.has_attempt && m->attempt == x->in.attempt;
    for (size_t t = 0; ok && t < b->n_tiers; t++) ok = a->tier_sizes[t] == b->tier_sizes[t];
    for (size_t i = 0; ok && i < b->n_participants; i++) ok = !memcmp(&a->participants[i], &b->participants[i], sizeof b->participants[i]);
    return ok;
}

/* Find record `type` in a stream; returns its offset (start of the type) or -1, and its total size. */
static long find_rec(const uint8_t *r, size_t n, uint64_t type, size_t *total, size_t *hdr)
{
    size_t at = 0;
    while (at < n) {
        size_t s = at;
        uint64_t t = r[at] < 0xfd ? r[at++] : (at += 3, (uint64_t)r[at - 2] << 8 | r[at - 1]);
        uint64_t l = r[at] < 0xfd ? r[at++] : (at += 3, (uint64_t)r[at - 2] << 8 | r[at - 1]);
        if (t == type) { *total = at - s + (size_t)l; *hdr = at - s; return (long)s; }
        at += (size_t)l;
    }
    return -1;
}

/* Replace bytes [at, at + cut) of g_buf (length n) by `ins` (k bytes), into g_buf2. */
static size_t splice(size_t n, size_t at, size_t cut, const uint8_t *ins, size_t k)
{
    if (at > n || cut > n - at || k > sizeof g_buf2 - (n - cut)) abort();
    size_t rest = n - at - cut;
    memcpy(g_buf2, g_buf, at);
    if (k) memcpy(g_buf2 + at, ins, k);
    if (rest) memmove(g_buf2 + at + k, g_buf + at + cut, rest);
    return n - cut + k;
}

static void test_propose(void)
{
    static prop_t x;
    gz_rmsg_propose_t *m = calloc(1, sizeof *m);
    for (size_t np = 2; np <= GZ_RMSG_MAX_PARTICIPANTS; np += 15) {
        prop_make(&x, np);
        size_t n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n > 0);
        CHECK(gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && prop_same(m, &x));
        CHECK(m->signed_len == n - 66 && m->sig == g_buf + n - 64);
        if (np == 17) printf("  round_propose with 17 participants: %zu bytes of records\n", n);
    }
    /* optional records present: attempt, distribution, two node hashes */
    prop_make(&x, 4);
    static const uint8_t dist[] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 2, 0x51, 0x02};
    x.in.has_attempt = 1; x.in.attempt = 7;
    x.in.distribution = dist; x.in.distribution_len = sizeof dist;
    fill(x.hashes, sizeof x.hashes, 3); x.in.lstock_hashes = x.hashes; x.p.n_lstock_hashes = 2;
    x.p.n_tiers = 2; x.p.tier_sizes[1] = 3;
    size_t n = prop_encode(&x, g_buf, sizeof g_buf);
    CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && prop_same(m, &x));
    CHECK(m->p.has_distribution && m->distribution_len == sizeof dist && m->lstock_hashes && m->p.n_lstock_hashes == 2);
    CHECK(m->p.payout_scripts == NULL && m->p.n_payout_scripts == 0);               /* record 64 absent: INTERIM */
    /* G1: record 64, the payout scripts of a design-2 proposal, one per member in participant order */
    {
        static uint8_t scr[GZ_RMSG_MAX_PAYOUT_SCRIPTS + 1][34];
        for (size_t i = 0; i < GZ_RMSG_MAX_PAYOUT_SCRIPTS + 1; i++) { scr[i][0] = 0x51; scr[i][1] = 0x20; fill(scr[i] + 2, 32, (uint32_t)(40 + i)); }
        prop_make(&x, 4);
        x.p.payout_scripts = (const uint8_t (*)[34])scr; x.p.n_payout_scripts = 3;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && prop_same(m, &x));
        CHECK(m->p.n_payout_scripts == 3 && m->p.payout_scripts && memcmp(m->p.payout_scripts[0], scr[0], 3 * 34) == 0);
        size_t tot64, hdr64;
        long at64 = find_rec(g_buf, n, 64, &tot64, &hdr64);
        CHECK(at64 > 0 && tot64 == hdr64 + 3 * 34);
        if (at64 > 0 && hdr64 == 2) {
            /* one byte short of three scripts: off a whole entry */
            static uint8_t rec[4 + 231 * 34];
            rec[0] = 64; rec[1] = 3 * 34 - 1; memcpy(rec + 2, scr[0], 3 * 34 - 1);
            size_t k64 = splice(n, (size_t)at64, tot64, rec, 2 + 3 * 34 - 1);
            CHECK(gz_rmsg_propose_decode(g_buf2, k64, m) == GZ_RMSG_E_SIZE);
            /* empty: at least one script */
            k64 = splice(n, (size_t)at64, tot64, rec, 2), g_buf2[at64 + 1] = 0;
            CHECK(gz_rmsg_propose_decode(g_buf2, k64, m) == GZ_RMSG_E_SIZE);
            /* 231 scripts: past the wire's 230 */
            rec[0] = 64; rec[1] = 0xfd; rec[2] = (uint8_t)((231 * 34) >> 8); rec[3] = (uint8_t)(231 * 34);
            memcpy(rec + 4, scr[0], 231 * 34);
            k64 = splice(n, (size_t)at64, tot64, rec, 4 + 231 * 34);
            CHECK(gz_rmsg_propose_decode(g_buf2, k64, m) == GZ_RMSG_E_SIZE);
            /* and exactly 230 taken (the control) */
            rec[2] = (uint8_t)((230 * 34) >> 8); rec[3] = (uint8_t)(230 * 34);
            k64 = splice(n, (size_t)at64, tot64, rec, 4 + 230 * 34);
            CHECK(gz_rmsg_propose_decode(g_buf2, k64, m) == GZ_RMSG_OK && m->p.n_payout_scripts == 230);
        }
        /* the most the wire allows: 230 scripts */
        x.p.n_payout_scripts = GZ_RMSG_MAX_PAYOUT_SCRIPTS;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.n_payout_scripts == GZ_RMSG_MAX_PAYOUT_SCRIPTS);
        /* the encoder refuses 231, or a count with no scripts */
        x.p.n_payout_scripts = GZ_RMSG_MAX_PAYOUT_SCRIPTS + 1; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        x.p.n_payout_scripts = 1; x.p.payout_scripts = NULL; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    }
    /* B0-3: record 52, the spare rule (messages.md 7.2; terms.md 4.2a) */
    {
        prop_make(&x, 4);
        n = prop_encode(&x, g_buf, sizeof g_buf);
        size_t tot52, hdr52;
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && !m->p.has_spare_rule && m->p.spare_rule == 0);
        CHECK(find_rec(g_buf, n, 52, &tot52, &hdr52) < 0);                     /* absent: rule 0, nothing written */
        x.p.has_spare_rule = 1; x.p.spare_rule = 1;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.has_spare_rule == 1 && m->p.spare_rule == 1);
        long at52 = find_rec(g_buf, n, 52, &tot52, &hdr52), at50 = find_rec(g_buf, n, 50, &tot52, &hdr52);
        CHECK(at52 > 0 && at50 > 0 && at52 == at50 + 6);                       /* straight after record 50 */
        at52 = find_rec(g_buf, n, 52, &tot52, &hdr52);
        CHECK(tot52 == 3 && g_buf[at52 + 1] == 1 && g_buf[at52 + 2] == 1);
        /* a value the decoder does not judge: rule 2 reaches the member's check as 2 */
        g_buf[at52 + 2] = 2;
        CHECK(gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.has_spare_rule == 1 && m->p.spare_rule == 2);
        g_buf[at52 + 2] = 1;
        /* one byte short and one long */
        size_t k52 = splice(n, (size_t)at52 + 2, 1, NULL, 0); g_buf2[at52 + 1] = 0;
        CHECK(gz_rmsg_propose_decode(g_buf2, k52, m) == GZ_RMSG_E_SIZE);
        static const uint8_t two[2] = {1, 1};
        k52 = splice(n, (size_t)at52 + 2, 1, two, 2); g_buf2[at52 + 1] = 2;
        CHECK(gz_rmsg_propose_decode(g_buf2, k52, m) == GZ_RMSG_E_SIZE);
        /* a close proposal (purpose 4) may not carry it: the encoder refuses; a stream that has it is marked
         * as carrying creation records, which the engine refuses (RULE:CLOSE_PROFILE_ONLY) */
        static uint8_t amounts[16], host_script[34] = {0x51, 0x20};
        prop_make(&x, 4);
        x.p.purpose = GZ_RMSG_PURPOSE_CLOSE; x.p.funding_tx = NULL; x.p.funding_tx_len = 0;
        x.in.close_amounts = amounts; x.in.n_close_amounts = 2; x.in.close_host_script = host_script; x.in.close_feerate = 100;
        x.p.has_spare_rule = 1; x.p.spare_rule = 1;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        x.p.has_spare_rule = 0;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK);
        int clean = m->creation_records;
        at50 = find_rec(g_buf, n, 50, &tot52, &hdr52);
        static const uint8_t r52[] = {52, 1, 1};
        k52 = splice(n, (size_t)at50 + tot52, 0, r52, 3);
        CHECK(clean == 0 && gz_rmsg_propose_decode(g_buf2, k52, m) == GZ_RMSG_OK && m->creation_records == 1);
    }
    /* solo-1: record 54 leaf_form (u8) and record 56 slot_kinds (one u8 per member), messages.md 7.2,
     * terms.md 4.2b. The codec carries both; which values a proposal may carry is the member's check
     * (gz_tree_member_check: both refused, reason 9, until the switch, solo-6) and, on a rebuild, the saved
     * form's (gz_tree_saved_form). */
    {
        static const uint8_t kinds[3] = {0, 0, 0};
        size_t tot, hdr, tot2, hdr2;
        prop_make(&x, 4);
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && !m->p.has_leaf_form && m->p.leaf_form == 0 &&
              !m->p.has_slot_kinds && m->p.slot_kinds == NULL && m->p.n_slot_kinds == 0);
        CHECK(find_rec(g_buf, n, 54, &tot, &hdr) < 0 && find_rec(g_buf, n, 56, &tot, &hdr) < 0);   /* absent: none written */
        /* 54 alone: one byte, straight after 50 (no 52) */
        x.p.has_leaf_form = 1; x.p.leaf_form = GZ_TREE_LEAF_FORM_SOLO;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && prop_same(m, &x) && m->p.has_leaf_form == 1 &&
              m->p.leaf_form == 1 && !m->p.has_slot_kinds && !m->p.has_spare_rule);
        long at54 = find_rec(g_buf, n, 54, &tot, &hdr), at50 = find_rec(g_buf, n, 50, &tot2, &hdr2);
        CHECK(at54 > 0 && at50 > 0 && at54 == at50 + 6 && tot == 3 && g_buf[at54 + 1] == 1 && g_buf[at54 + 2] == 1);
        /* a value the decoder does not judge */
        g_buf[at54 + 2] = 7;
        CHECK(gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.has_leaf_form == 1 && m->p.leaf_form == 7);
        g_buf[at54 + 2] = 1;
        /* one byte short and one long */
        size_t k54 = splice(n, (size_t)at54 + 2, 1, NULL, 0); g_buf2[at54 + 1] = 0;
        CHECK(gz_rmsg_propose_decode(g_buf2, k54, m) == GZ_RMSG_E_SIZE);
        static const uint8_t two[2] = {1, 1};
        k54 = splice(n, (size_t)at54 + 2, 1, two, 2); g_buf2[at54 + 1] = 2;
        CHECK(gz_rmsg_propose_decode(g_buf2, k54, m) == GZ_RMSG_E_SIZE);
        /* 52, 54 and 56 together, in order, each decoded as sent (the member refuses the mix) */
        x.p.has_spare_rule = 1; x.p.spare_rule = 1;
        x.p.has_slot_kinds = 1; x.p.slot_kinds = kinds; x.p.n_slot_kinds = 3;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.has_spare_rule && m->p.has_leaf_form &&
              m->p.has_slot_kinds == 1 && m->p.n_slot_kinds == 3 && m->p.slot_kinds &&
              memcmp(m->p.slot_kinds, kinds, 3) == 0);
        long a52 = find_rec(g_buf, n, 52, &tot, &hdr), a54 = find_rec(g_buf, n, 54, &tot, &hdr);
        long a56 = find_rec(g_buf, n, 56, &tot2, &hdr2), a64 = find_rec(g_buf, n, 64, &tot, &hdr);
        CHECK(a52 > 0 && a54 == a52 + 3 && a56 == a54 + 3 && tot2 == 5 && a64 < 0);
        /* record 56: one byte per entry, at least one; empty refused */
        size_t k56 = splice(n, (size_t)a56 + 2, 3, NULL, 0); g_buf2[a56 + 1] = 0;
        CHECK(gz_rmsg_propose_decode(g_buf2, k56, m) == GZ_RMSG_E_SIZE);
        /* and at most 1,000 entries (messages.md 7.2): 1,000 decoded as sent (the member judges them), 1,001
         * refused; the length a BigSize, fd 03 e8 */
        {
            static uint8_t big[4 + 1001];
            big[0] = 56; big[1] = 0xfd; big[2] = 0x03; big[3] = 0xe8;
            size_t kb = splice(n, (size_t)a56, 5, big, 4 + 1000);
            CHECK(gz_rmsg_propose_decode(g_buf2, kb, m) == GZ_RMSG_OK && m->p.has_slot_kinds && m->p.n_slot_kinds == 1000);
            big[3] = 0xe9;
            kb = splice(n, (size_t)a56, 5, big, 4 + 1001);
            CHECK(gz_rmsg_propose_decode(g_buf2, kb, m) == GZ_RMSG_E_SIZE);
        }
        /* the encoder refuses a count with no entries, and more entries than participants can name */
        x.p.slot_kinds = NULL; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        x.p.slot_kinds = kinds; x.p.n_slot_kinds = 0; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        x.p.n_slot_kinds = GZ_RMSG_MAX_PARTICIPANTS; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        /* the bounds themselves: one entry, and one per member at the ceiling (participants - 1), each encoded and
         * decoded as sent */
        {
            static const uint8_t many[GZ_RMSG_MAX_PARTICIPANTS - 1] = {0};
            x.p.slot_kinds = many; x.p.n_slot_kinds = 1;
            n = prop_encode(&x, g_buf, sizeof g_buf);
            CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.n_slot_kinds == 1);
            x.p.n_slot_kinds = GZ_RMSG_MAX_PARTICIPANTS - 1;
            n = prop_encode(&x, g_buf, sizeof g_buf);
            CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.n_slot_kinds == GZ_RMSG_MAX_PARTICIPANTS - 1);
            x.p.slot_kinds = kinds; x.p.n_slot_kinds = 3;
        }
        /* a close proposal (purpose 4) may carry neither: the encoder refuses; a stream that has one is marked as
         * carrying creation records, which the engine refuses (RULE:CLOSE_PROFILE_ONLY) */
        static uint8_t amounts[16], host_script[34] = {0x51, 0x20};
        for (int which = 0; which < 2; which++) {
            prop_make(&x, 4);
            x.p.purpose = GZ_RMSG_PURPOSE_CLOSE; x.p.funding_tx = NULL; x.p.funding_tx_len = 0;
            x.in.close_amounts = amounts; x.in.n_close_amounts = 2; x.in.close_host_script = host_script; x.in.close_feerate = 100;
            if (which == 0) { x.p.has_leaf_form = 1; x.p.leaf_form = 1; }
            else { x.p.has_slot_kinds = 1; x.p.slot_kinds = kinds; x.p.n_slot_kinds = 3; }
            CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
            x.p.has_leaf_form = 0; x.p.has_slot_kinds = 0; x.p.slot_kinds = NULL; x.p.n_slot_kinds = 0;
            n = prop_encode(&x, g_buf, sizeof g_buf);
            CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->creation_records == 0);
            at50 = find_rec(g_buf, n, 50, &tot, &hdr);
            static const uint8_t r54[] = {54, 1, 1}, r56[] = {56, 2, 0, 0};
            size_t k = which == 0 ? splice(n, (size_t)at50 + tot, 0, r54, 3) : splice(n, (size_t)at50 + tot, 0, r56, 4);
            CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_OK && m->creation_records == 1);
        }
    }
    /* the encoder refuses what cannot be sent */
    prop_make(&x, 4);
    x.p.funding_script_len = 33; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 4); x.p.funding_tx_len = 59; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 1); CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 4); x.p.n_tiers = 9; CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 4); CHECK(gz_rmsg_propose_encode(&x.in, g_buf, 100) == 0);              /* short buffer */
    prop_make(&x, GZ_RMSG_MAX_PARTICIPANTS + 1);                                       /* more than this engine holds */
    n = prop_encode(&x, g_buf, sizeof g_buf);
    CHECK(n && gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_E_CAPACITY);

    /* each rule of 4.2 broken in turn, on a clean 4-participant proposal */
    prop_make(&x, 4);
    n = prop_encode(&x, g_buf, sizeof g_buf);
    size_t tot, hdr, k;
    long at;
    static const uint8_t nonmin[] = {0xfd, 0x00, 0x02};                       /* type 2 in three bytes */
    k = splice(n, 0, 1, nonmin, 3);
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_BIGSIZE);
    static const uint8_t nonmin_len[] = {0x02, 0xfd, 0x00, 0x20};            /* length 32 in three bytes */
    k = splice(n, 0, 2, nonmin_len, 4);
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_BIGSIZE);
    at = find_rec(g_buf, n, 4, &tot, &hdr);                                    /* record 4 written as a second 2 */
    memcpy(g_buf2, g_buf, n); g_buf2[at] = 2;
    CHECK(gz_rmsg_propose_decode(g_buf2, n, m) == GZ_RMSG_E_ORDER);
    memcpy(g_buf2, g_buf, n); g_buf2[at] = 1;                                  /* decreasing */
    CHECK(gz_rmsg_propose_decode(g_buf2, n, m) == GZ_RMSG_E_ORDER);
    CHECK(gz_rmsg_propose_decode(g_buf, n - 1, m) == GZ_RMSG_E_LENGTH);        /* 240 cut short */
    CHECK(gz_rmsg_propose_decode(g_buf, 0, m) == GZ_RMSG_E_MISSING);           /* empty stream */
    at = find_rec(g_buf, n, 24, &tot, &hdr);                                   /* record 26 (draft 1's placement) */
    static const uint8_t r26[] = {26, 1, 0}, r27[] = {27, 1, 5}, r25[] = {25, 0};
    k = splice(n, (size_t)at + tot, 0, r26, 3);
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_UNKNOWN_EVEN);
    k = splice(n, (size_t)at + tot, 0, r27, 3);                                /* odd: skipped, and signed over */
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_OK && m->signed_len == n - 66 + 3);
    k = splice(n, (size_t)at + tot, 0, r25, 2);                                /* an empty odd record */
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_OK);
    static const uint8_t after[] = {0xf1, 0};                                  /* a record after 240 */
    k = splice(n, n, 0, after, 2);
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_AFTER_SIG);
    CHECK(gz_rmsg_propose_decode(g_buf, n - 66, m) == GZ_RMSG_E_MISSING);      /* no 240 */
    static const uint16_t required[] = {2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 30, 32, 34, 36, 38, 40, 42, 46, 48, 50};
    for (size_t i = 0; i < sizeof required / sizeof required[0]; i++) {
        at = find_rec(g_buf, n, required[i], &tot, &hdr);
        CHECK(at >= 0);
        k = splice(n, (size_t)at, tot, NULL, 0);
        gz_rmsg_err_t e = gz_rmsg_propose_decode(g_buf2, k, m);
        if (e != GZ_RMSG_E_MISSING) printf("  record %u removed: %d\n", required[i], (int)e);
        CHECK(e == GZ_RMSG_E_MISSING);
    }
    /* fixed sizes one short and one long; lists one byte off and over their bounds */
    static const struct { uint16_t type; int fixed; } sized[] = {{2, 1}, {4, 1}, {6, 1}, {8, 1}, {10, 1}, {12, 1}, {14, 1},
        {16, 1}, {24, 1}, {28, 1}, {30, 1}, {32, 1}, {36, 1}, {38, 1}, {40, 1}, {42, 1}, {46, 1}, {48, 1}, {50, 1},
        {20, 0}, {22, 0}, {34, 0}, {240, 1}};
    for (size_t i = 0; i < sizeof sized / sizeof sized[0]; i++)
        for (int d = -1; d <= 1; d += 2) {
            at = find_rec(g_buf, n, sized[i].type, &tot, &hdr);
            size_t vlen = tot - hdr;
            if (d < 0 && vlen == 0) continue;
            if (hdr != 2 || vlen + (size_t)d >= 0xfd) continue;                /* one-byte lengths only, here */
            memcpy(g_buf2, g_buf, n);
            uint8_t extra = 0;
            if (d > 0) { k = splice(n, (size_t)at + tot, 0, &extra, 1); }
            else { k = splice(n, (size_t)at + tot - 1, 1, NULL, 0); }
            g_buf2[at + 1] = (uint8_t)(vlen + (size_t)d);
            gz_rmsg_err_t e = gz_rmsg_propose_decode(g_buf2, k, m);
            if (e != GZ_RMSG_E_SIZE) printf("  record %u %+d byte: %d\n", sized[i].type, d, (int)e);
            CHECK(e == GZ_RMSG_E_SIZE);
        }
    prop_make(&x, 4); x.p.n_tiers = 8;                                         /* tier list at its bound: accepted */
    n = prop_encode(&x, g_buf, sizeof g_buf);
    CHECK(gz_rmsg_propose_decode(g_buf, n, m) == GZ_RMSG_OK && m->p.n_tiers == 8);
    at = find_rec(g_buf, n, 22, &tot, &hdr);                                   /* nine entries: refused */
    static const uint8_t four[4] = {0};
    k = splice(n, (size_t)at + tot, 0, four, 4); g_buf2[at + 1] = 36;
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_SIZE);
    /* distribution: outputs malformed */
    prop_make(&x, 4);
    static const uint8_t bad_dist[] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 35};
    x.in.distribution = bad_dist; x.in.distribution_len = sizeof bad_dist;
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    x.in.distribution = NULL;
    n = prop_encode(&x, g_buf, sizeof g_buf);
    at = find_rec(g_buf, n, 42, &tot, &hdr);
    static const uint8_t r44[] = {44, 13, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 34};   /* script length 34, no script */
    k = splice(n, (size_t)at + tot, 0, r44, sizeof r44);
    CHECK(gz_rmsg_propose_decode(g_buf2, k, m) == GZ_RMSG_E_VALUE);
    free(m);
}

/* ---- the other kinds ---- */

static size_t sig240(gz_rmsg_wr_t *w)
{
    uint8_t sig[64];
    fill(sig, 64, 5);
    gz_rmsg_put(w, 240, sig, 64);
    return gz_rmsg_wr_ok(w) ? w->n : 0;
}

static void test_kinds(void)
{
    uint8_t id[32], e134[134 * 3], e68[68 * 2], held[32];
    fill(id, 32, 1); fill(e134, sizeof e134, 2); fill(e68, sizeof e68, 3); fill(held, 32, 4);
    uint8_t tier = 0;
    gz_rmsg_wr_t w;
    size_t n;

    gz_rmsg_nonces_t mn;
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, e134, sizeof e134);
    n = w.n;
    CHECK(gz_rmsg_nonces_decode(g_buf, n, &mn) == GZ_RMSG_OK && mn.n == 3 && memcmp(mn.entries, e134, sizeof e134) == 0 && mn.tier == 0);
    CHECK(gz_rmsg_nonces_decode(g_buf, sig240(&w), &mn) == GZ_RMSG_E_UNKNOWN_EVEN);   /* unsigned kind: 240 is unknown */
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, e134, 133);
    CHECK(gz_rmsg_nonces_decode(g_buf, w.n, &mn) == GZ_RMSG_E_SIZE);
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, e134, 0);
    CHECK(gz_rmsg_nonces_decode(g_buf, w.n, &mn) == GZ_RMSG_E_SIZE);              /* at least one entry */

    /* all_nonces: two items of 2 and 3 signers */
    static uint8_t blk[2 * 6 + 5 * 130];
    size_t b = 0;
    for (int it = 0; it < 2; it++) {
        uint16_t k = (uint16_t)(2 + it);
        blk[b] = 0; blk[b + 1] = 0; blk[b + 2] = 0; blk[b + 3] = (uint8_t)it; blk[b + 4] = 0; blk[b + 5] = (uint8_t)k;
        fill(blk + b + 6, 130u * k, (uint8_t)it);
        b += 6 + 130u * k;
    }
    gz_rmsg_all_nonces_t ma;
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, blk, b);
    CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &ma) == GZ_RMSG_OK && ma.n == 2 && ma.n_signers[0] == 2 && ma.n_signers[1] == 3);
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, blk, b - 1);
    CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &ma) == GZ_RMSG_E_VALUE);         /* the last block cut */
    blk[5] = 0;
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, blk, b);
    CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &ma) == GZ_RMSG_E_VALUE);         /* zero signers */
    /* Review B, mutant C73: 256 entries (the bound of messages.md and of the view's lists) are read;
     * a 257th, which fits one envelope (257 entries of one signer are 34,952 bytes), is refused
     * before it is written past the lists. */
    {
        static uint8_t many[257 * 136];
        static struct { gz_rmsg_all_nonces_t m; uint8_t after[64]; } v;
        for (size_t i = 0; i < 257; i++) {
            uint8_t *q = many + 136 * i;
            q[0] = 0; q[1] = 0; q[2] = (uint8_t)(i >> 8); q[3] = (uint8_t)i; q[4] = 0; q[5] = 1;
            fill(q + 6, 130, (uint8_t)i);
        }
        memset(&v, 0x5a, sizeof v);
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, many, 256 * 136);
        CHECK(gz_rmsg_wr_ok(&w) && gz_rmsg_all_nonces_decode(g_buf, w.n, &v.m) == GZ_RMSG_OK && v.m.n == 256 && v.m.item[255] != NULL);
        {   /* the engine's view (gz_sign_decode) of that envelope: 256 entries, none past them (the lists hold
             * 256; an overrun of item[] or entry[] at the bound is what UBSan's bounds check reports) */
            static gz_sign_msg_t sm;
            uint8_t scope[32];
            fill(scope, 32, 0x31);
            size_t h = gz_rmsg_header(g_buf2, sizeof g_buf2, GZ_SIGN_MSG_ALL_NONCES, scope);
            CHECK(h == GZ_RMSG_HEADER && h + w.n <= sizeof g_buf2);
            memcpy(g_buf2 + h, g_buf, w.n);
            /* under ASan+UBSan: */
            CHECK(gz_sign_decode(g_buf2, h + w.n, &sm) == 1);   /* Kills core/signing/sign_tx.c:307 (?<![<>=!-])<(?![<=])-><= */
            CHECK(sm.kind == GZ_SIGN_MSG_ALL_NONCES && sm.n == 256 && sm.entry[0] == g_buf2 + h + (v.m.item[0] - g_buf) &&
                  sm.entry[255] == g_buf2 + h + (v.m.item[255] - g_buf));
        }
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, many, 257 * 136);
        CHECK(gz_rmsg_wr_ok(&w) && w.n <= GZ_RMSG_MAX_RECORDS_ONE);
        CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &v.m) == GZ_RMSG_E_VALUE && v.m.n == 0);
        for (size_t i = 0; i < sizeof v.after; i++) CHECK(v.after[i] == 0x5a);
    }

    gz_rmsg_list68_t ml;
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, e68, sizeof e68);
    size_t unsigned_len = w.n;
    n = sig240(&w);
    CHECK(gz_rmsg_partial_sigs_decode(g_buf, n, &ml) == GZ_RMSG_OK && ml.n == 2 && ml.signed_len == unsigned_len);
    CHECK(gz_rmsg_tier_result_decode(g_buf, unsigned_len, &ml) == GZ_RMSG_E_MISSING);

    gz_rmsg_small_t ms;
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 3, held, 5); gz_rmsg_put(&w, 5, held, 0);   /* payouts, penalties: odd */
    n = sig240(&w);
    CHECK(gz_rmsg_complete_decode(g_buf, n, &ms) == GZ_RMSG_OK && ms.signed_len == n - 66);
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, held, 32);
    n = sig240(&w);
    CHECK(gz_rmsg_ack_decode(g_buf, n, &ms) == GZ_RMSG_OK && ms.held_digest == g_buf + 36);
    CHECK(gz_rmsg_complete_decode(g_buf, n, &ms) == GZ_RMSG_E_UNKNOWN_EVEN);       /* 4 is not complete's */
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32);
    CHECK(gz_rmsg_status_decode(g_buf, w.n, &ms) == GZ_RMSG_OK && ms.round_id == g_buf + 2);
    CHECK(gz_rmsg_funded_decode(g_buf, w.n, &ms) == GZ_RMSG_OK && ms.funding_txid == g_buf + 2);
    CHECK(gz_rmsg_status_decode(g_buf, sig240(&w), &ms) == GZ_RMSG_E_UNKNOWN_EVEN);

    gz_rmsg_abort_t mb;
    uint8_t reason[2] = {0, 12}, items[8] = {0, 0, 0, 1, 0, 0, 0, 2};
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, reason, 2); gz_rmsg_put(&w, 5, held, 3);
    gz_rmsg_put(&w, 7, "no key", 6); gz_rmsg_put(&w, 9, &tier, 1); gz_rmsg_put(&w, 11, items, 8);
    n = sig240(&w);
    CHECK(gz_rmsg_abort_decode(g_buf, n, &mb) == GZ_RMSG_OK && mb.reason == 12 && mb.detail_len == 6 &&
          mb.has_tier && mb.n_items == 2);
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, reason, 2); gz_rmsg_put(&w, 7, "\x01", 1);
    CHECK(gz_rmsg_abort_decode(g_buf, sig240(&w), &mb) == GZ_RMSG_E_VALUE);       /* detail not printable ASCII */

    /* the writer refuses types out of order */
    gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
    gz_rmsg_put(&w, 4, id, 1); gz_rmsg_put(&w, 2, id, 1);
    CHECK(!gz_rmsg_wr_ok(&w));
}

/* ---- the hashes, against a direct computation ---- */
static void test_hashes(void)
{
    uint8_t id[32], nonce[66], a[32], b[32], pre[32 + 1 + 4 + 66];
    fill(id, 32, 1); fill(nonce, 66, 2);
    gz_rmsg_nonce_hash(id, 3, 0x01020304u, nonce, a);
    memcpy(pre, id, 32); pre[32] = 3; pre[33] = 1; pre[34] = 2; pre[35] = 3; pre[36] = 4; memcpy(pre + 37, nonce, 66);
    gz_sign_sha256_t s;
    gz_sign_tagged_init(&s, "gazpacho/nonce"); gz_sign_sha256_write(&s, pre, sizeof pre); gz_sign_sha256_done(&s, b);
    CHECK(memcmp(a, b, 32) == 0);
    uint8_t finals[2][64];
    uint32_t idx[2] = {0, 5};
    fill(finals[0], 128, 3);
    gz_rmsg_held_hash(idx, (const uint8_t (*)[64])finals, 2, a);
    uint8_t h[2 * 68] = {0};
    h[3] = 0; memcpy(h + 4, finals[0], 64); h[68 + 3] = 5; memcpy(h + 72, finals[1], 64);
    gz_sign_tagged_init(&s, "gazpacho/held"); gz_sign_sha256_write(&s, h, sizeof h); gz_sign_sha256_done(&s, b);
    CHECK(memcmp(a, b, 32) == 0);
}

/* ---- the nightly's surviving mutants of the codecs and the transaction reader ----
 * Each check below names the mutant of tools/signing-mutants.py it kills (the tool's own name: file:line,
 * then the operator). Lines move when the engine changes; the operator and the function stay. */

/* A transaction without witness: version 2, the inputs (outpoint fill(seed), script of `ss` bytes,
 * sequence ffffffff), the outputs (amount, script of len[k] bytes), lock time 0. Returns its length. */
static size_t tx_legacy(uint8_t *out, int n_in, size_t ss, int n_out, const uint64_t *amount, const size_t *len)
{
    size_t at = 0;
    out[at++] = 2; out[at++] = 0; out[at++] = 0; out[at++] = 0;
    out[at++] = (uint8_t)n_in;
    for (int i = 0; i < n_in; i++) {
        fill(out + at, 36, (uint8_t)(60 + i)); at += 36;
        out[at++] = (uint8_t)ss; fill(out + at, ss, 0x33); at += ss;
        memset(out + at, 0xff, 4); at += 4;
    }
    out[at++] = (uint8_t)n_out;
    for (int k = 0; k < n_out; k++) {
        for (int b = 0; b < 8; b++) out[at++] = (uint8_t)(amount[k] >> (8 * b));
        if (len[k] < 0xfd) out[at++] = (uint8_t)len[k];
        else if (len[k] <= 0xffff) { out[at++] = 0xfd; out[at++] = (uint8_t)len[k]; out[at++] = (uint8_t)(len[k] >> 8); }
        else { out[at++] = 0xfe; for (int b = 0; b < 4; b++) out[at++] = (uint8_t)(len[k] >> (8 * b)); }
        if (len[k] >= 2) { out[at] = 0x51; out[at + 1] = 0x20; fill(out + at + 2, len[k] - 2, (uint8_t)(70 + k)); }
        else if (len[k] == 1) out[at] = 0x51;
        at += len[k];
    }
    memset(out + at, 0, 4);
    return at + 4;
}

static void test_tx_reader_survivors(void)
{
    static uint8_t tx[100200];
    uint64_t amt[2] = {0x0102030405060700ull, 546}, a = 0;
    size_t len[2] = {34, 0}, sl = 0, n;
    const uint8_t *script = NULL;
    uint8_t ins[4][36], want[36];
    gz_sign_tx_t t;

    /* One input with an empty script, two outputs, the last with an empty script (9 bytes: amount and a
     * zero length): gz_sign_tx_output reads it, with its exact amount. */
    n = tx_legacy(tx, 1, 0, 2, amt, len);
    CHECK(gz_sign_tx_parse(tx, n, &t));
    a = 0; script = NULL; sl = 99;
    CHECK(gz_sign_tx_output(&t, 1, &a, &script, &sl) == 1 && a == 546 && sl == 0);   /* Kills core/signing/sign_tx.c:207 (?<![<>=!-])<(?![<=])-><= */
    CHECK(gz_sign_tx_output(&t, 0, &a, &script, &sl) == 1 && sl == 34 && script == tx + 4 + 1 + 41 + 1 + 9);
    CHECK(a == 0x0102030405060700ull);   /* the amount's 8 bytes only, not the length after them */
    CHECK(gz_sign_tx_output(&t, 2, &a, &script, &sl) == 0);
    CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 1 && a == 0x0102030405060700ull && sl == 34);

    /* An input with a script (a legacy spend, 3 bytes): skipped whole; the outpoints and the outputs are read
     * where they are. */
    n = tx_legacy(tx, 2, 3, 2, amt, len);
    fill(want, 36, 61);
    CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == 2 && memcmp(ins[1], want, 36) == 0);   /* Kills core/signing/sign_tx.c:234 delete */
    CHECK(gz_sign_tx_n_inputs(tx, n) == 2);
    a = 0;
    CHECK(gz_sign_tx_find_output(tx, n, 1, &a, &script, &sl) == 1 && a == 546 && sl == 0);

    /* Cut after an input's script, with fewer than 4 bytes (its sequence) left: not a transaction. */
    n = tx_legacy(tx, 1, 3, 2, amt, len);
    CHECK(gz_sign_tx_inputs(tx, 4 + 1 + 36 + 1 + 3 + 3, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:235 return 0;->return 1; */
    CHECK(gz_sign_tx_find_output(tx, 4 + 1 + 36 + 1 + 3 + 3, 0, &a, &script, &sl) == 0);

    /* The input count as a non-minimal compact size (fd 0100 for 1): refused, as Bitcoin refuses it. */
    n = tx_legacy(tx + 2, 1, 0, 2, amt, len);
    memmove(tx, tx + 2, 4); tx[4] = 0xfd; tx[5] = 1; tx[6] = 0;
    n += 2;
    CHECK(tx[7] == 60);   /* the outpoint follows */
    CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:228 \|\|->&& */ /* Kills core/signing/sign_tx.c:228 return 0;->return 1; */
    CHECK(gz_sign_tx_n_inputs(tx, n) == -1);
    CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 0);

    /* An output's script length as a non-minimal compact size (fd 2200 for 34): refused. */
    {
        uint8_t ok[200];
        size_t m = tx_legacy(ok, 1, 0, 1, amt, len), o = 4 + 1 + 41 + 1 + 8;   /* the script length's byte */
        CHECK(ok[o] == 34);
        memcpy(tx, ok, o); tx[o] = 0xfd; tx[o + 1] = 34; tx[o + 2] = 0; memcpy(tx + o + 3, ok + o + 1, m - o - 1);
        CHECK(gz_sign_tx_find_output(ok, m, 0, &a, &script, &sl) == 1);   /* the control */
        CHECK(gz_sign_tx_find_output(tx, m + 2, 0, &a, &script, &sl) == 0);   /* Kills core/signing/sign_tx.c:244 \|\|->&& */
        CHECK(gz_sign_tx_inputs(tx, m + 2, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:244 return 0;->return 1; */
        /* a script length past the end: refused, by the output asked for and by the input reader */
        memcpy(tx, ok, m); tx[o] = 0x50;
        CHECK(gz_sign_tx_find_output(tx, m, 0, &a, &script, &sl) == 0 && gz_sign_tx_inputs(tx, m, ins, 4) == -1);
    }

    /* With a witness (marker 00 01): not a transaction this reader takes (messages.md 7.2 record 18). */
    n = tx_legacy(tx + 2, 1, 0, 1, amt, len);
    memmove(tx, tx + 2, 4); tx[4] = 0; tx[5] = 1;
    n += 2;
    CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:227 return 0;->return 1; */
    CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 0);

    /* Past 100,000 bytes: refused, though it is otherwise whole (one output of 100,000 script bytes). The
     * same at 100,000 bytes exactly is read. */
    {
        uint64_t one = 1000;
        size_t big = 100000 - (4 + 1 + 41 + 1 + 8 + 5 + 4);
        n = tx_legacy(tx, 1, 0, 1, &one, &big);
        CHECK(n == 100000);
        CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 1 && sl == big && gz_sign_tx_inputs(tx, n, ins, 4) == 1);
        big++;
        n = tx_legacy(tx, 1, 0, 1, &one, &big);
        CHECK(n == 100001);
        CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 0);   /* Kills core/signing/sign_tx.c:227 \|\|->&& */
        CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == -1 && gz_sign_tx_n_inputs(tx, n) == -1);
    }

    /* Every proper prefix of a transaction is refused, by every reader, though the rest of it follows in the
     * buffer: in particular a cut exactly where a compact size would begin (the input count, a script length,
     * the output count, the witness), which must not be read from the byte past the end. For the readers of
     * any input: two inputs with 3-byte scripts, two outputs, the second with a 300-byte script (a 3-byte
     * compact size). For gz_sign_tx_parse (one input, empty script): the same outputs, without and with a
     * witness of one 32-byte item. */
    {
        static uint8_t sw[1000];
        size_t lens[2] = {34, 300}, ns;
        int refused = 1;
        n = tx_legacy(tx, 2, 3, 2, amt, lens);
        CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == 2 && gz_sign_tx_n_inputs(tx, n) == 2);
        CHECK(gz_sign_tx_find_output(tx, n, 1, &a, &script, &sl) == 1 && sl == 300);
        for (size_t cut = 0; cut < n; cut++)
            if (gz_sign_tx_inputs(tx, cut, ins, 4) != -1 || gz_sign_tx_n_inputs(tx, cut) != -1 ||
                gz_sign_tx_find_output(tx, cut, 0, &a, &script, &sl) || gz_sign_tx_find_output(tx, cut, 1, &a, &script, &sl)) {
                printf("  a prefix of %zu of %zu bytes was read\n", cut, n);
                refused = 0;
            }
        n = tx_legacy(tx, 1, 0, 2, amt, lens);
        CHECK(gz_sign_tx_parse(tx, n, &t) && t.outputs_end == n - 4);
        memcpy(sw, tx, 4); sw[4] = 0; sw[5] = 1;                    /* marker and flag */
        memcpy(sw + 6, tx + 4, n - 8);                              /* the inputs and outputs */
        ns = 6 + n - 8;
        sw[ns++] = 1; sw[ns++] = 32; fill(sw + ns, 32, 0x77); ns += 32;   /* one witness item */
        memset(sw + ns, 0, 4); ns += 4;
        CHECK(gz_sign_tx_parse(sw, ns, &t) && t.witness_len == 32);
        for (size_t cut = 0; cut < n; cut++)
            if (gz_sign_tx_parse(tx, cut, &t)) { printf("  a prefix of %zu of %zu bytes was parsed\n", cut, n); refused = 0; }
        for (size_t cut = 0; cut < ns; cut++)
            if (gz_sign_tx_parse(sw, cut, &t)) { printf("  a prefix of %zu of %zu bytes (witness) was parsed\n", cut, ns); refused = 0; }
        CHECK(refused);
    }

    /* A cut exactly where a compact size begins, with the bytes after the cut crafted (in a proposal they are the
     * next record, the host's to choose): ff, then 2^64 - 13. Read past the end, that length would carry the
     * position round to 4 bytes before the end, so that the transaction looked whole. Refused: a compact size
     * is never read at the end. For the readers of any input, at the last output's script length; for
     * gz_sign_tx_parse, at the witness item's length. */
    {
        static const uint8_t wrap[9] = {0xff, 0xf3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        size_t one[1] = {34}, cut;
        n = tx_legacy(tx, 1, 3, 1, amt, one);
        cut = 4 + 1 + 36 + 1 + 3 + 4 + 1 + 8;                        /* the output's script length */
        CHECK(tx[cut] == 34 && gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 1);   /* the control */
        memcpy(tx + cut, wrap, sizeof wrap);
        CHECK(gz_sign_tx_find_output(tx, cut, 0, &a, &script, &sl) == 0);   /* Kills core/signing/sign_tx.c:85 >=->> */
        CHECK(gz_sign_tx_inputs(tx, cut, ins, 4) == -1 && gz_sign_tx_n_inputs(tx, cut) == -1);
        n = tx_legacy(tx + 2, 1, 0, 1, amt, one);
        memmove(tx, tx + 2, 4); tx[4] = 0; tx[5] = 1;                 /* marker and flag */
        n += 2;
        cut = n - 4;                                                 /* the lock time's place: the witness */
        tx[cut] = 1; tx[cut + 1] = 32; fill(tx + cut + 2, 32, 0x77); memset(tx + cut + 34, 0, 4);
        CHECK(gz_sign_tx_parse(tx, cut + 38, &t) && t.witness_len == 32);   /* the control */
        memcpy(tx + cut + 1, wrap, sizeof wrap);
        CHECK(gz_sign_tx_parse(tx, cut + 1, &t) == 0);                /* Kills core/signing/sign_tx.c:85 >=->> */
        /* A witness of one item counted as 2 (or 0): not the one key-path signature this reader takes. */
        tx[cut] = 1; tx[cut + 1] = 32; fill(tx + cut + 2, 32, 0x77); memset(tx + cut + 34, 0, 4);
        CHECK(gz_sign_tx_parse(tx, cut + 38, &t));                      /* the control */
        tx[cut] = 2;
        CHECK(gz_sign_tx_parse(tx, cut + 38, &t) == 0);                 /* Kills core/signing/sign_tx.c:123 \|\|->&& */
        tx[cut] = 0;
        CHECK(gz_sign_tx_parse(tx, cut + 38, &t) == 0);
        /* The witness item's length as a non-minimal compact size (fd 2000 for 32): refused. */
        tx[cut] = 1; tx[cut + 1] = 0xfd; tx[cut + 2] = 32; tx[cut + 3] = 0;
        fill(tx + cut + 4, 32, 0x77); memset(tx + cut + 36, 0, 4);
        CHECK(gz_sign_tx_parse(tx, cut + 40, &t) == 0);                 /* Kills core/signing/sign_tx.c:124 \|\|->&& */
    }

    /* The last output's script length opened as an eight-byte compact size (ff) with only the 4 bytes of the
     * lock time after it: refused by both readers (the length is not there). */
    {
        size_t none[1] = {0};
        n = tx_legacy(tx, 1, 0, 1, amt, none);
        CHECK(n == 60 && tx[55] == 0);
        CHECK(gz_sign_tx_parse(tx, n, &t) && t.outputs_end == 56);     /* the control */
        CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 1 && sl == 0);
        tx[55] = 0xff;
        CHECK(gz_sign_tx_parse(tx, n, &t) == 0);                        /* Kills core/signing/sign_tx.c:89 return 0;->return 1; */
        CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 0);
        CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == -1);
    }
}

/* gz_sign_tx_verify takes only a transaction that parses whole: a key-path spend signed correctly, then the same
 * with one byte put before its lock time (the signature, the outputs and the lock time unchanged, so the digest
 * read from the bytes would be the same): refused. */
/* The legacy reader (gz_sign_tx_find_output, gz_sign_tx_inputs) at its edges:
 * - a transaction of exactly 100,000 bytes is read (one byte more is not);
 * - every proper prefix of a transaction is refused by both, also one cut inside the first outpoint, inside an
 *   input's script length or script, and inside an output's amount;
 * - an input's script length as a non-minimal compact size (fd 0300 for 3) is refused. */
static void test_tx_scan_survivors(void)
{
    static uint8_t tx[100200];
    uint64_t amt[2] = {0x0102030405060708ull, 546}, a = 0;
    size_t len[2] = {34, 0}, sl = 0, n;
    const uint8_t *script = NULL;
    uint8_t ins[4][36];
    /* 4 + 1 + 41 (the input) + 1 + 8 + 5 (a length of fe xxxxxxxx) + L + 4 = 64 + L */
    size_t big[1] = {100000 - 64};
    n = tx_legacy(tx, 1, 0, 1, amt, big);
    CHECK(n == 100000 && tx[4 + 1 + 41 + 1 + 8] == 0xfe);
    CHECK(gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 1 && a == amt[0] && sl == big[0]);   /* Kills core/signing/sign_tx.c:227 (?<![<>=-])>(?![>=])->>= */
    CHECK(gz_sign_tx_inputs(tx, n, ins, 4) == 1);
    big[0]++;
    n = tx_legacy(tx, 1, 0, 1, amt, big);
    CHECK(n == 100001 && gz_sign_tx_find_output(tx, n, 0, &a, &script, &sl) == 0 && gz_sign_tx_inputs(tx, n, ins, 4) == -1);
    /* every proper prefix, of a transaction with two inputs (scripts of 3 bytes) and two outputs, and of the big one */
    n = tx_legacy(tx, 2, 3, 2, amt, len);
    int refused = 1;
    for (size_t cut = 0; cut < n; cut++)
        refused &= gz_sign_tx_find_output(tx, cut, 0, &a, &script, &sl) == 0 && gz_sign_tx_find_output(tx, cut, 1, &a, &script, &sl) == 0 &&
                   gz_sign_tx_inputs(tx, cut, ins, 4) == -1;
    CHECK(refused);   /* Kills core/signing/sign_tx.c:230 return 0;->return 1; */ /* Kills core/signing/sign_tx.c:233 return 0;->return 1; */ /* Kills core/signing/sign_tx.c:241 return 0;->return 1; */
    CHECK(gz_sign_tx_find_output(tx, n, 1, &a, &script, &sl) == 1 && a == 546 && gz_sign_tx_inputs(tx, n, ins, 4) == 2);   /* the control */
    big[0] = 100000 - 64;
    n = tx_legacy(tx, 1, 0, 1, amt, big);
    refused = 1;
    for (size_t cut = 4 + 1 + 41 + 1; cut < 4 + 1 + 41 + 1 + 8 + 5 + 8; cut++)   /* around the amount and the long length */
        refused &= gz_sign_tx_find_output(tx, cut, 0, &a, &script, &sl) == 0 && gz_sign_tx_inputs(tx, cut, ins, 4) == -1;
    CHECK(refused);
    /* an input's script length as a non-minimal compact size */
    {
        uint8_t ok[200];
        size_t m = tx_legacy(ok, 1, 3, 1, amt, len), o = 4 + 1 + 36;   /* the input's script length */
        CHECK(ok[o] == 3);
        memcpy(tx, ok, o); tx[o] = 0xfd; tx[o + 1] = 3; tx[o + 2] = 0; memcpy(tx + o + 3, ok + o + 1, m - o - 1);
        CHECK(gz_sign_tx_inputs(ok, m, ins, 4) == 1 && gz_sign_tx_find_output(ok, m, 0, &a, &script, &sl) == 1);   /* the control */
        CHECK(gz_sign_tx_inputs(tx, m + 2, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:233 \|\|->&& */
        CHECK(gz_sign_tx_find_output(tx, m + 2, 0, &a, &script, &sl) == 0);
    }
}

/* The spends below are signed ahead of time (BIP 340, by the key whose x coordinate is `xonly`, each over the
 * digest this test computes): a test makes no signature with a secret key of its own (the signer boundary).
 * Each signature is first verified against its digest, so a refusal below is never a signature that was wrong. */
static void test_signed_tx_survivors(void)
{
    static const uint8_t xonly[32] = {
        0x7f, 0xd7, 0x38, 0xcb, 0x67, 0xba, 0xa2, 0xc6, 0x81, 0x88, 0x50, 0xe5, 0x6b, 0x2c, 0x7f, 0xe7,
        0xde, 0x87, 0x13, 0x09, 0x64, 0xdc, 0x1c, 0x22, 0x10, 0xb1, 0x43, 0xa8, 0xe9, 0x7b, 0xd0, 0xa6};
    static const uint8_t sigs[3][64] = {
        {
            0x6e, 0x75, 0x30, 0x4a, 0xe9, 0x56, 0x24, 0x8b, 0xb6, 0xb9, 0x7f, 0x99, 0xc5, 0x2e, 0x1d, 0xdb,
            0xd0, 0xc9, 0x36, 0xdf, 0x8e, 0x6e, 0xa2, 0x65, 0x07, 0x0e, 0x43, 0xfe, 0xf6, 0x4e, 0xc8, 0xe9,
            0xb8, 0xbc, 0x2f, 0x89, 0x4d, 0x28, 0xa6, 0x18, 0x46, 0x32, 0x41, 0xb0, 0x6f, 0x8d, 0xfd, 0x7d,
            0x63, 0xd2, 0xb7, 0x98, 0x73, 0x6d, 0x6b, 0x0f, 0xd9, 0xf6, 0x11, 0xa6, 0x41, 0xd0, 0x80, 0x49},
        {
            0xe9, 0xbd, 0xce, 0x70, 0xa4, 0xe9, 0xa2, 0xcd, 0xef, 0xe5, 0x27, 0x3b, 0x87, 0x93, 0x1d, 0x03,
            0xe2, 0x15, 0x1c, 0xc6, 0x8d, 0x89, 0xfb, 0xc9, 0x31, 0x36, 0x73, 0xe7, 0x66, 0x4f, 0x9b, 0x9a,
            0x46, 0x2e, 0xae, 0x14, 0x29, 0xfb, 0x27, 0x4d, 0xf0, 0x81, 0x4b, 0x8e, 0xd7, 0x0e, 0x51, 0x43,
            0xd6, 0x3c, 0x78, 0xa2, 0xb6, 0x37, 0x55, 0xba, 0xc7, 0xbc, 0xfc, 0x80, 0xc4, 0xcd, 0xae, 0x05},
        {
            0xfa, 0x53, 0xc2, 0x64, 0x94, 0x43, 0x3b, 0x4e, 0x13, 0xa9, 0x42, 0xca, 0x43, 0xdb, 0xf7, 0x75,
            0xb3, 0x41, 0x3c, 0xa0, 0xf5, 0x17, 0x4e, 0x1c, 0xa1, 0xe6, 0x49, 0x5f, 0xd9, 0xa3, 0xb8, 0xdc,
            0x9d, 0xa9, 0x7f, 0xfe, 0xb8, 0xdb, 0x95, 0x7b, 0xc8, 0x72, 0x50, 0x9c, 0xdc, 0xed, 0x5a, 0x98,
            0xed, 0x72, 0xf5, 0x0b, 0x59, 0x6a, 0x8e, 0xae, 0xf5, 0xa9, 0xc5, 0xf7, 0x3f, 0x7f, 0x0e, 0xb4}};
    static uint8_t tx[400], stx[400], bad[401];
    uint8_t script[34] = {0x51, 0x20}, d[32];
    uint64_t amt[1] = {50000}, spent = 100000;
    size_t len[1] = {34}, n, m;
    gz_sign_tx_t t;
    secp256k1_xonly_pubkey xk;
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    memcpy(script + 2, xonly, 32);
    CHECK(secp256k1_xonly_pubkey_parse(ctx, &xk, xonly));
    n = tx_legacy(tx, 1, 0, 1, amt, len);
    CHECK(gz_sign_tx_parse(tx, n, &t));
    gz_sign_tx_sighash(&t, spent, script, d);
    CHECK(secp256k1_schnorrsig_verify(ctx, sigs[0], d, 32, &xk));
    m = gz_sign_tx_attach(tx, n, sigs[0], stx, sizeof stx);
    CHECK(m == n + 2 + 2 + 64 && gz_sign_tx_verify(ctx, stx, m, spent, script) == 1);   /* the control */
    memcpy(bad, stx, m - 4); bad[m - 4] = 0; memcpy(bad + m - 3, stx + m - 4, 4);
    CHECK(gz_sign_tx_parse(bad, m + 1, &t) == 0);
    CHECK(gz_sign_tx_verify(ctx, bad, m + 1, spent, script) == 0);      /* Kills core/signing/sign_tx.c:196 \|\|->&& */
    /* Only a taproot key-path spend (OP_1, a 32-byte push): a signature made by the key over the digest that
     * commits to a script of witness version 2 (0x52, push 32, the same key), or to one whose push is not 32
     * bytes, is refused, however valid for that digest. */
    {
        static const uint8_t lead[2][2] = {{0x52, 0x20}, {0x51, 0x21}};
        for (int v = 0; v < 2; v++) {
            uint8_t other[34];
            memcpy(other, script, 34); other[0] = lead[v][0]; other[1] = lead[v][1];
            CHECK(gz_sign_tx_parse(tx, n, &t));
            gz_sign_tx_sighash(&t, spent, other, d);
            CHECK(secp256k1_schnorrsig_verify(ctx, sigs[1 + v], d, 32, &xk));   /* the key's own, over that digest */
            m = gz_sign_tx_attach(tx, n, sigs[1 + v], stx, sizeof stx);
            CHECK(m == n + 2 + 2 + 64);
            CHECK(gz_sign_tx_verify(ctx, stx, m, spent, other) == 0);   /* Kills core/signing/sign_tx.c:197 \|\|->&& ; :197 return 0;->return 1; */
        }
    }
    secp256k1_context_destroy(ctx);
}

static void test_codec_survivors(void)
{
    uint8_t id[32], held[32], out[GZ_RMSG_HEADER + 4];
    gz_rmsg_wr_t w;
    fill(id, 32, 1); fill(held, 32, 4);

    /* the header writer: 0 when the room is one byte short */
    memset(out, 0x5a, sizeof out);
    CHECK(gz_rmsg_header(out, GZ_RMSG_HEADER - 1, 22, id) == 0);   /* Kills core/signing/round_msg.c:31 return 0;->return 1; */
    CHECK(out[0] == 0x5a);

    /* the writer: an empty record that fills the room exactly fits */
    gz_rmsg_wr_init(&w, out, 2);
    gz_rmsg_put(&w, 2, id, 0);
    CHECK(gz_rmsg_wr_ok(&w) && w.n == 2 && out[0] == 2 && out[1] == 0);   /* Kills core/signing/round_msg.c:85 (?<![<>=!-])<(?![<=])-><= */
    gz_rmsg_wr_init(&w, out, 2);
    gz_rmsg_put(&w, 2, id, 1);
    CHECK(!gz_rmsg_wr_ok(&w));                                           /* one byte more does not */

    static prop_t x;
    static gz_rmsg_propose_t m;
    size_t n;
    /* A distribution (record 44) of its lock time alone, no output: the encoder refuses it (the decoder's
     * own size bound refuses it too); one output of an empty script is encoded, and decoded into the
     * proposal the tree is built from. */
    {
        uint8_t dist[4 + 9 + 34];
        memset(dist, 0, sizeof dist);
        prop_make(&x, 3);
        x.in.distribution = dist; x.in.distribution_len = 4;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);   /* Kills core/signing/round_msg.c:197 (?<![<>=-])>(?![>=])->>= */
        fill(dist + 4, 8, 3); dist[12] = 0;
        x.in.distribution_len = 13;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, &m) == GZ_RMSG_OK && m.p.has_distribution == 1);
        CHECK(m.distribution && m.distribution_len == 13 && memcmp(m.distribution, dist, 13) == 0);
        CHECK(m.p.distribution == m.distribution && m.p.distribution_len == 13);   /* Kills core/signing/round_msg.c:259 delete */
    }

    /* The close profile (purpose 4, close.md 6.3): 1,000 close amounts are encoded and read back; 1,001 are
     * not; none (with a list given) is not. */
    {
        static uint8_t amounts[8 * 1001], host_script[34];
        fill(amounts, sizeof amounts, 21); fill(host_script, 34, 22);
        prop_make(&x, 3);
        x.p.purpose = GZ_RMSG_PURPOSE_CLOSE; x.p.funding_tx = NULL; x.p.funding_tx_len = 0;
        x.in.close_amounts = amounts; x.in.close_host_script = host_script; x.in.close_feerate = 1000;
        x.in.n_close_amounts = 1000;
        n = prop_encode(&x, g_buf, sizeof g_buf);
        CHECK(n != 0);   /* Kills core/signing/round_msg.c:297 (?<![<>=-])>(?![>=])->>= */
        CHECK(n && gz_rmsg_propose_decode(g_buf, n, &m) == GZ_RMSG_OK && m.n_close_amounts == 1000 && !m.creation_records);
        x.in.n_close_amounts = 1001;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
        x.in.n_close_amounts = 0;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);   /* Kills core/signing/round_msg.c:297 \|\|->&& */
    }

    /* round_all_nonces: an item of 1,001 signers (the record's bound) is read; a last item of no signers
     * (6 bytes, nothing after it) is refused. */
    {
        static uint8_t blk[6 + 1001 * 130 + 6 + 2 * 130];
        static gz_rmsg_all_nonces_t ma;
        uint8_t tier = 0;
        memset(blk, 0, sizeof blk);
        blk[4] = 1001 >> 8; blk[5] = 1001 & 0xff;
        fill(blk + 6, 1001 * 130, 7);
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, blk, 6 + 1001 * 130);
        CHECK(gz_rmsg_wr_ok(&w));
        CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &ma) == GZ_RMSG_OK && ma.n == 1 && ma.n_signers[0] == 1001);   /* Kills core/signing/round_msg.c:387 (?<![<>=-])>(?![>=])->>= */
        size_t b = 0;
        memset(blk, 0, sizeof blk);
        blk[5] = 2; fill(blk + 6, 2 * 130, 8); b = 6 + 2 * 130;
        blk[b + 3] = 1; b += 6;                                         /* item 1, n_signers 0, the record's end */
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, blk, b);
        CHECK(gz_rmsg_all_nonces_decode(g_buf, w.n, &ma) == GZ_RMSG_E_VALUE && ma.n == 0);   /* Kills core/signing/round_msg.c:387 \|\|->&& */
    }

    /* round_abort's detail: printable ASCII, 0x20 to 0x7e both included; 0x7f is not. */
    {
        gz_rmsg_abort_t mb;
        uint8_t reason[2] = {0, 12};
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, reason, 2); gz_rmsg_put(&w, 7, " a~", 3);
        CHECK(gz_rmsg_abort_decode(g_buf, sig240(&w), &mb) == GZ_RMSG_OK && mb.detail_len == 3);   /* Kills core/signing/round_msg.c:474 (?<![<>=-])>(?![>=])->>= */
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, reason, 2); gz_rmsg_put(&w, 7, "a\x7f", 2);
        CHECK(gz_rmsg_abort_decode(g_buf, sig240(&w), &mb) == GZ_RMSG_E_VALUE);
    }

    /* A view holds only the message just decoded: one reused after another kind, or after a refused
     * message, keeps nothing of the earlier one. */
    {
        gz_rmsg_small_t ms;
        gz_rmsg_nonces_t mn;
        uint8_t e134[134], tier = 0;
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32);
        CHECK(gz_rmsg_funded_decode(g_buf, w.n, &ms) == GZ_RMSG_OK && ms.funding_txid == g_buf + 2);
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, held, 32);
        CHECK(gz_rmsg_ack_decode(g_buf, sig240(&w), &ms) == GZ_RMSG_OK && ms.held_digest == g_buf + 36);
        CHECK(ms.funding_txid == NULL);   /* Kills core/signing/round_msg.c:434 delete */
        fill(e134, sizeof e134, 2);
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, e134, 134);
        CHECK(gz_rmsg_nonces_decode(g_buf, w.n, &mn) == GZ_RMSG_OK && mn.n == 1);
        CHECK(gz_rmsg_nonces_decode(g_buf, w.n - 1, &mn) != GZ_RMSG_OK);
        CHECK(mn.n == 0 && mn.entries == NULL && mn.round_id == NULL);   /* Kills core/signing/round_msg.c:366 delete */
    }
}

/* The record writer and reader at their edges, and the proposal encoder's argument checks. */
static void test_rmsg_edge_survivors(void)
{
    uint8_t id[32], out[16];
    gz_rmsg_wr_t w;
    gz_rmsg_small_t ms;
    size_t n;
    fill(id, 32, 1);

    /* A type of 2^32 takes the nine-byte BigSize: 0xff, then eight bytes big-endian. */
    memset(out, 0x5a, sizeof out);
    gz_rmsg_wr_init(&w, out, sizeof out);
    gz_rmsg_put(&w, (uint64_t)1 << 32, id, 0);
    {
        static const uint8_t want[10] = {0xff, 0, 0, 0, 1, 0, 0, 0, 0, 0};
        CHECK(gz_rmsg_wr_ok(&w) && w.n == 10 && memcmp(out, want, 10) == 0);   /* Kills core/signing/round_msg.c:73 delete */
        CHECK(out[10] == 0x5a);
    }

    /* The writer refuses a type equal to the last one, as well as a smaller one. */
    gz_rmsg_wr_init(&w, out, sizeof out);
    gz_rmsg_put(&w, 5, id, 1);
    CHECK(gz_rmsg_wr_ok(&w));
    gz_rmsg_put(&w, 5, id, 1);
    CHECK(!gz_rmsg_wr_ok(&w) && w.n == 3);   /* Kills core/signing/round_msg.c:82 <=->< */

    /* The reader refuses 0xffff in the five-byte BigSize (the three-byte one holds it); 0x10001 there is read. */
    {
        static const uint8_t wide[6] = {0xfe, 0, 0, 0xff, 0xff, 0}, wide_ok[6] = {0xfe, 0, 1, 0, 1, 0};
        gz_rmsg_wr_init(&w, g_buf, sizeof g_buf);
        gz_rmsg_put(&w, 2, id, 32);
        memcpy(g_buf + w.n, wide, 6);
        CHECK(gz_rmsg_funded_decode(g_buf, w.n + 6, &ms) == GZ_RMSG_E_BIGSIZE);   /* Kills core/signing/round_msg.c:62 <=->< */
        memcpy(g_buf + w.n, wide_ok, 6);
        CHECK(gz_rmsg_funded_decode(g_buf, w.n + 6, &ms) == GZ_RMSG_OK && ms.funding_txid == g_buf + 2);
    }

    static prop_t x;
    /* Each argument the encoder needs, missing: nothing is encoded (and nothing read through it). */
    prop_make(&x, 3);
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) != 0);
    CHECK(gz_rmsg_propose_encode(NULL, g_buf, sizeof g_buf) == 0);   /* Kills core/signing/round_msg.c:293 \|\|->&& */
    x.in.p = NULL;
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 3);
    x.in.round_id = NULL;
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);   /* Kills core/signing/round_msg.c:293 return 0;->return 1; */
    prop_make(&x, 3);
    x.in.check_id = NULL;
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 3);
    x.in.host_random = NULL;
    CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);
    prop_make(&x, 3);
    CHECK(gz_rmsg_propose_encode(&x.in, NULL, sizeof g_buf) == 0);

    /* A distribution whose last output is cut inside its amount and length (eight bytes after one whole
     * output) is refused. */
    {
        uint8_t dist[4 + 9 + 8];
        memset(dist, 0, sizeof dist);
        prop_make(&x, 3);
        x.in.distribution = dist; x.in.distribution_len = 13;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) != 0);
        x.in.distribution_len = 21;
        CHECK(gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf) == 0);   /* Kills core/signing/round_msg.c:191 return 0;->return 1; */
    }

    /* The close profile's answers (record 96): a length without the bytes is refused; 1,000,000 bytes are
     * encoded and 1,000,001 are not. */
    {
        static uint8_t amounts[8 * 2], host_script[34];
        size_t big = 1000001 + 4096;
        uint8_t *answers = malloc(1000001), *o = malloc(big);
        CHECK(answers && o);
        if (answers && o) {
            fill(amounts, sizeof amounts, 21); fill(host_script, 34, 22); fill(answers, 1000001, 23);
            prop_make(&x, 3);
            x.p.purpose = GZ_RMSG_PURPOSE_CLOSE; x.p.funding_tx = NULL; x.p.funding_tx_len = 0;
            x.in.close_amounts = amounts; x.in.n_close_amounts = 2; x.in.close_host_script = host_script; x.in.close_feerate = 1000;
            x.in.close_answers = NULL; x.in.close_answers_len = 5;
            CHECK(gz_rmsg_propose_encode(&x.in, o, big) == 0);   /* Kills core/signing/round_msg.c:298 \|\|->&& */
            x.in.close_answers = answers; x.in.close_answers_len = 1000000;
            n = gz_rmsg_propose_encode(&x.in, o, big);
            CHECK(n > 1000000 && n < big);   /* Kills core/signing/round_msg.c:298 (?<![<>=-])>(?![>=])->>= */
            x.in.close_answers_len = 1000001;
            CHECK(gz_rmsg_propose_encode(&x.in, o, big) == 0);
        }
        free(answers); free(o);
    }

    /* The participants record written in place: with the room ending right after it, the encoder stops
     * (the tiers do not fit) and writes nothing past the room. */
    {
        size_t total = 0, hdr = 0, cap;
        long at;
        prop_make(&x, 3);
        n = gz_rmsg_propose_encode(&x.in, g_buf, sizeof g_buf);
        at = n ? find_rec(g_buf, n, 20, &total, &hdr) : -1;
        CHECK(at > 0 && total == hdr + 3 * 130);
        if (at > 0) {
            cap = (size_t)at + total;
            memset(g_buf, 0x5a, sizeof g_buf);
            CHECK(gz_rmsg_propose_encode(&x.in, g_buf, cap) == 0);
            size_t i = cap;
            while (i < cap + 130 && g_buf[i] == 0x5a) i++;
            CHECK(i == cap + 130);   /* Kills core/signing/round_msg.c:322 (?<![<>=!-])<(?![<=])-><= */
            CHECK(memcmp(g_buf + cap - 130, x.parts[2].factory_key, 33) == 0);   /* the last entry was written */
        }
    }
}

/* The edges of the codecs and of the transaction reader that no test noticed when they moved: what a member
 * holds after a message is exactly what the message says, at its bounds, and nothing after a refused one. */
static void test_safety_edges(void)
{
    static prop_t x;
    static gz_rmsg_propose_t m;
    static uint8_t in[1 << 17], out[1 << 17];
    uint8_t id[32], sig[64], scope_buf[GZ_RMSG_HEADER];
    const uint8_t *scope, *rec;
    size_t rlen = 9, n, total = 0, hdr = 0;
    uint16_t kind;
    gz_rmsg_wr_t w;
    gz_sign_msg_t v;
    fill(id, 32, 1); fill(sig, 64, 2);

    /* the inputs of a funding transaction with more of them than the caller has room for: the room is filled,
     * nothing past it is written (the member keeps GZ_SIGN_FUND_INPUTS_KEPT of what a host chose) */
    {
        uint64_t amt = 1000;
        size_t len = 34;
        uint8_t ins[GZ_SIGN_FUND_INPUTS_KEPT + 1][36];
        memset(ins, 0x5a, sizeof ins);
        n = tx_legacy(in, GZ_SIGN_FUND_INPUTS_KEPT + 2, 0, 1, &amt, &len);
        CHECK(gz_sign_tx_inputs(in, n, ins, GZ_SIGN_FUND_INPUTS_KEPT) == GZ_SIGN_FUND_INPUTS_KEPT);
        CHECK(memcmp(ins[GZ_SIGN_FUND_INPUTS_KEPT - 1], in + 5 + 41 * (GZ_SIGN_FUND_INPUTS_KEPT - 1), 36) == 0);
        int kept = 1;
        for (size_t i = 0; i < 36; i++) kept &= ins[GZ_SIGN_FUND_INPUTS_KEPT][i] == 0x5a;
        CHECK(kept);   /* Kills core/signing/sign_tx.c:231 (?<![<>=!-])<(?![<=])-><= */
        /* a transaction with no output is none */
        n = tx_legacy(in, 1, 0, 0, &amt, &len);
        CHECK(gz_sign_tx_inputs(in, n, ins, 4) == -1);   /* Kills core/signing/sign_tx.c:238 \|\|->&& */
    }

    /* an envelope of its header alone has no records; it is not too short */
    CHECK(gz_rmsg_header(scope_buf, sizeof scope_buf, GZ_SIGN_MSG_STATUS, id) == GZ_RMSG_HEADER);
    CHECK(gz_rmsg_open(scope_buf, GZ_RMSG_HEADER, &kind, &scope, &rec, &rlen) == GZ_RMSG_OK && rlen == 0);   /* Kills core/signing/round_msg.c:20 (?<![<>=!-])<(?![<=])-><= */

    /* a length cut off inside its own bytes is named so; a length of 65,535 takes three bytes */
    {
        const uint8_t cut[2] = {2, 0xfd};
        gz_rmsg_small_t s;
        CHECK(gz_rmsg_status_decode(cut, sizeof cut, &s) == GZ_RMSG_E_BIGSIZE);   /* Kills core/signing/round_msg.c:58 return 0;->return 1; */
        gz_rmsg_wr_init(&w, out, sizeof out);
        gz_rmsg_put(&w, 2, in, 0xffff);
        CHECK(gz_rmsg_wr_ok(&w) && w.n == 1 + 3 + 0xffff && out[1] == 0xfd && out[2] == 0xff && out[3] == 0xff);   /* Kills core/signing/round_msg.c:71 <=->< */
        /* and the largest type of four bytes takes five, never nine: a reader refuses the longer form */
        gz_rmsg_wr_init(&w, out, sizeof out);
        gz_rmsg_put(&w, 0xffffffffu, in, 1);
        CHECK(gz_rmsg_wr_ok(&w) && w.n == 5 + 1 + 1 && out[0] == 0xfe);   /* Kills core/signing/round_msg.c:72 <=->< */
    }

    /* a proposal of the smallest funding transaction the format has, and one of its 1,001 participants, are
     * encoded; one byte less, and one participant more, are not */
    prop_make(&x, 3);
    x.p.funding_tx_len = 60;
    CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) != 0);   /* Kills core/signing/round_msg.c:296 (?<![<>=!-])<(?![<=])-><= */
    x.p.funding_tx_len = 59;
    CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) == 0);
    /* and the largest, 100,000 bytes, not one more */
    x.p.funding_tx = in; x.p.funding_tx_len = 100000;
    CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) > 100000);   /* Kills core/signing/round_msg.c:296 (?<![<>=-])>(?![>=])->>= */
    x.p.funding_tx_len = 100001;
    CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) == 0);
    {
        static gz_tree_participant_t many[1002];
        prop_make(&x, 3);
        for (size_t i = 0; i < 1002; i++) many[i] = x.parts[i % 3];
        x.p.participants = many; x.p.n_participants = 1001;
        CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) > 1001 * 130);   /* Kills core/signing/round_msg.c:302 (?<![<>=-])>(?![>=])->>= */
        x.p.n_participants = 1002;
        CHECK(gz_rmsg_propose_encode(&x.in, out, sizeof out) == 0);
    }

    /* a close that carries any one of a creation's own records says so (the member refuses such a close):
     * a distribution alone, put before the host's random value */
    {
        static uint8_t amounts[16], script[34], dist[2 + 13];
        fill(amounts, sizeof amounts, 21); fill(script, 34, 22);
        prop_make(&x, 3);
        x.p.purpose = GZ_RMSG_PURPOSE_CLOSE; x.p.funding_tx = NULL; x.p.funding_tx_len = 0;
        x.in.close_amounts = amounts; x.in.n_close_amounts = 2; x.in.close_host_script = script; x.in.close_feerate = 1000;
        n = prop_encode(&x, out, sizeof out);
        CHECK(n && gz_rmsg_propose_decode(out, n, &m) == GZ_RMSG_OK && !m.creation_records);   /* the control */
        long at = n ? find_rec(out, n, 46, &total, &hdr) : -1;
        CHECK(at > 0);
        if (at > 0) {
            memset(dist, 0, sizeof dist);
            dist[0] = 44; dist[1] = 13; dist[2 + 4] = 1;                /* its lock time, one output of an empty script */
            memmove(out + at + sizeof dist, out + at, n - (size_t)at);
            memcpy(out + at, dist, sizeof dist);
            CHECK(gz_rmsg_propose_decode(out, n + sizeof dist, &m) == GZ_RMSG_OK && m.creation_records == 1);   /* Kills core/signing/round_msg.c:212 \|\|->&& */
        }
    }

    /* the view of a message lists its entries and nothing after them */
    {
        const uint8_t tier = 0, bad[3] = {2, 1, 0};
        static const uint8_t zero[sizeof(gz_sign_msg_t)];
        n = gz_rmsg_header(out, sizeof out, GZ_SIGN_MSG_NONCES, id);
        gz_rmsg_wr_init(&w, out + n, sizeof out - n);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, in, 2 * 134);
        CHECK(gz_sign_decode(out, n + w.n, &v) && v.n == 2 && v.entry[1] == v.entry[0] + 134 && v.entry[2] == NULL);   /* Kills core/signing/sign_tx.c:301 (?<![<>=!-])<(?![<=])-><= */
        n = gz_rmsg_header(out, sizeof out, GZ_SIGN_MSG_RESULT, id);
        gz_rmsg_wr_init(&w, out + n, sizeof out - n);
        gz_rmsg_put(&w, 2, id, 32); gz_rmsg_put(&w, 4, &tier, 1); gz_rmsg_put(&w, 6, in, 2 * 68); gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
        CHECK(gz_sign_decode(out, n + w.n, &v) && v.n == 2 && v.entry[1] == v.entry[0] + 68 && v.entry[2] == NULL);   /* Kills core/signing/sign_tx.c:314 (?<![<>=!-])<(?![<=])-><= */
        /* a refused message leaves an empty view, whatever was there, in every decoder */
        CHECK(!gz_sign_decode(out, n + w.n - 1, &v) && memcmp(&v, zero, sizeof v) == 0);   /* Kills core/signing/sign_tx.c:334 delete */
#define REFUSED_IS_EMPTY(type, decode)                                                                              \
        do {                                                                                                        \
            static type t;                                                                                          \
            static const type none;                                                                                 \
            memset(&t, 0xEE, sizeof t);                                                                             \
            CHECK(decode(bad, sizeof bad, &t) != GZ_RMSG_OK && memcmp(&t, &none, sizeof t) == 0);                   \
        } while (0)
        /* Kills core/signing/round_msg.c:380 delete ; :404 delete ; :456 delete */
        REFUSED_IS_EMPTY(gz_rmsg_nonces_t, gz_rmsg_nonces_decode);
        REFUSED_IS_EMPTY(gz_rmsg_all_nonces_t, gz_rmsg_all_nonces_decode);
        REFUSED_IS_EMPTY(gz_rmsg_list68_t, gz_rmsg_partial_sigs_decode);
        REFUSED_IS_EMPTY(gz_rmsg_small_t, gz_rmsg_complete_decode);
        REFUSED_IS_EMPTY(gz_rmsg_small_t, gz_rmsg_ack_decode);
        REFUSED_IS_EMPTY(gz_rmsg_small_t, gz_rmsg_status_decode);
        REFUSED_IS_EMPTY(gz_rmsg_small_t, gz_rmsg_funded_decode);
        REFUSED_IS_EMPTY(gz_rmsg_abort_t, gz_rmsg_abort_decode);
#undef REFUSED_IS_EMPTY
    }
}

/* Write a valid round_propose (4 participants), selector byte first, as a
 * seed for the fuzz target: usage test_round_msg --seed FILE. */
static int write_seed(const char *path)
{
    static prop_t x;
    prop_make(&x, 4);
    size_t n = prop_encode(&x, g_buf + 1, sizeof g_buf - 1);
    g_buf[0] = 0;
    FILE *f = fopen(path, "wb");
    if (!f || !n || fwrite(g_buf, 1, n + 1, f) != n + 1) return 1;
    return fclose(f) != 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--seed") == 0) return write_seed(argv[2]);
    test_m1();
    test_propose();
    test_kinds();
    test_hashes();
    test_tx_reader_survivors();
    test_tx_scan_survivors();
    test_codec_survivors();
    test_rmsg_edge_survivors();
    test_signed_tx_survivors();
    test_safety_edges();
    return check_done();
}
