/* SPDX-License-Identifier: MIT */
/* Keys for one lobby only (G35, B0-5; docs/notes/lobby-keys-check.md). Built
 * on tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * One wallet (one seed) in two lobbies, through both derivation paths the
 * program has: the key port (program/keys.c) and the signer (signer/), which
 * the channel port and the exit port use.
 *
 *   two_lobbies   every member key of lobby A (contribution, factory, the
 *                 channel's four basepoints, its node key) differs from every
 *                 key of lobby B, from the host's own pairs, the host key, the
 *                 process key, the payout and wallet keys, and the master key;
 *                 the key port and the signer agree on each lobby's pair.
 *                 The channel indexes 1 and 2 are the test's own choice: this
 *                 shows channel keys differ when c differs, not that each
 *                 lobby gets its own c (only an allocator can: precondition
 *                 P-1 of the note; the signer's refusal is bind_c_once).
 *   cross_lobby   a lobby's key is reached only through its own scope: an
 *                 envelope signed in lobby A verifies under A's key and not
 *                 B's; a scope not held signs nothing; under AT_JOIN, readying
 *                 lobby A hands out A's factory key and never B's.
 *   restore       a second key port and a second signer over the same words
 *                 (a restart, or a restore from the words) give the same keys;
 *                 the restore's new epoch gives none of the old ones and only
 *                 new keys; another wallet shares none.
 *
 * THE KEYS HERE ARE TEST KEYS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <secp256k1.h>
#include <secp256k1_schnorrsig.h>

#include "keys.h"
#include "gazpacho/round_msg.h"
#include "gazpacho/signer.h"
#include "gazpacho/signer_channel.h"

static int failures, checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        checks++;                                                                        \
        if (!(c)) {                                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);       \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

static secp256k1_context *ctx;

/* ---- one wallet: a fixed 64-byte seed ---- */
typedef struct {
    uint8_t seed[64];
} wallet_t;

static int seed_fn(void *c, uint8_t out[64])
{
    memcpy(out, ((wallet_t *)c)->seed, 64);
    return 1;
}

static void wallet_make(wallet_t *w, uint8_t tag)
{
    for (int i = 0; i < 64; i++) w->seed[i] = (uint8_t)(tag * 31u + (unsigned)i * 7u + 1u);
}

static uint64_t rnd_state = 0x9e3779b97f4a7c15ull;
static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)c;
    (void)purpose;
    for (size_t i = 0; i < len; i++) {
        rnd_state ^= rnd_state >> 12;
        rnd_state ^= rnd_state << 25;
        rnd_state ^= rnd_state >> 27;
        out[i] = (uint8_t)((rnd_state * 2685821657736338717ull) >> 56);
    }
}

static int keys_make(gzp_keys_t *k, wallet_t *w, int host, int at_join)
{
    gzp_seed_source_t src = {seed_fn, w};
    if (!gzp_keys_init(k, ctx, GZW_NET_REGTEST, &src, NULL)) return 0;
    gzp_keys_set_role(k, host, at_join);
    return 1;
}

static gz_signer_t *signer_make(wallet_t *w, gz_sg_role_t role, uint32_t epoch)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = role;
    c.network = GZW_NET_REGTEST;
    c.epoch = epoch;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.seed.ctx = w;
    c.random.fill = fill;
    c.random.ctx = NULL;
    if (!sg || gz_signer_init(sg, gz_signer_size(), &c) != GZ_SG_OK) {
        fprintf(stderr, "signer init failed\n");
        exit(2);
    }
    return sg;
}

static void signer_free(gz_signer_t *sg)
{
    gz_signer_wipe(sg);
    free(sg);
}

static void scope_of(uint8_t tag, uint8_t scope[32])
{
    for (int i = 0; i < 32; i++) scope[i] = (uint8_t)(tag ^ (i * 13));
}

/* ---- a set of public keys, compared by x coordinate (so a key and its
 * negation count as one: BIP 340 signs with either) ---- */
#define MAX_KEYS 64
typedef struct {
    uint8_t x[MAX_KEYS][32];
    const char *what[MAX_KEYS];
    int n;
} keyset_t;

static void add33(keyset_t *s, const uint8_t pub[33], const char *what)
{
    if (s->n == MAX_KEYS) abort();
    CHECK(pub[0] == 2 || pub[0] == 3);   /* a real key, not a zeroed refusal */
    memcpy(s->x[s->n], pub + 1, 32);
    s->what[s->n++] = what;
}

static void add32(keyset_t *s, const uint8_t x[32], const char *what)
{
    if (s->n == MAX_KEYS) abort();
    memcpy(s->x[s->n], x, 32);
    s->what[s->n++] = what;
}

static int distinct(const keyset_t *s)
{
    int ok = 1;
    for (int i = 0; i < s->n; i++)
        for (int j = i + 1; j < s->n; j++)
            if (!memcmp(s->x[i], s->x[j], 32)) {
                fprintf(stderr, "  the same key: %s and %s\n", s->what[i], s->what[j]);
                ok = 0;
            }
    return ok;
}

/* Every key of one member lobby: its pair from the key port, the same pair
 * from the signer (which must agree), its channel's basepoints and node key. */
typedef struct {
    uint8_t scope[32];
    uint32_t index, c;
    uint8_t contribution[33], factory[33];
    gz_ch_basepoints_t bp;
    uint8_t node_id[33];
} lobby_keys_t;

static void lobby_keys(gzp_keys_t *k, gz_signer_t *sg, uint8_t tag, uint32_t epoch, uint32_t index, uint32_t c,
                       lobby_keys_t *out)
{
    gz_sg_slot_t slot;
    uint8_t cpub[33], fpub[33], sec[32], pub[33];
    memset(out, 0, sizeof *out);
    scope_of(tag, out->scope);
    out->index = index;
    out->c = c;
    CHECK(gzp_keys_lobby(k, epoch, index, NULL, out->contribution, NULL));
    CHECK(gzp_keys_lobby(k, epoch, index + 1, sec, out->factory, NULL));
    /* the secret handed out is the public key's */
    {
        secp256k1_pubkey pk;
        size_t len = 33;
        CHECK(secp256k1_ec_pubkey_create(ctx, &pk, sec) &&
              secp256k1_ec_pubkey_serialize(ctx, pub, &len, &pk, SECP256K1_EC_COMPRESSED) &&
              !memcmp(pub, out->factory, 33));
        memset(sec, 0, sizeof sec);
    }
    memset(&slot, 0, sizeof slot);
    memcpy(slot.scope, out->scope, 32);
    slot.epoch = epoch;
    slot.key_index = index;
    CHECK(gz_sg_slot_add(sg, &slot, cpub, fpub) == GZ_SG_OK);
    CHECK(!memcmp(cpub, out->contribution, 33) && !memcmp(fpub, out->factory, 33));
    CHECK(gz_sg_ch_basepoints(sg, c, &out->bp) == GZ_SG_OK);
    CHECK(gz_sg_ch_node_id(sg, c, out->node_id) == GZ_SG_OK);
}

static void add_lobby(keyset_t *s, const lobby_keys_t *l, const char *names[8])
{
    add33(s, l->contribution, names[0]);
    add33(s, l->factory, names[1]);
    add33(s, l->bp.revocation, names[2]);
    /* a member has no payment basepoint: its output on the host's commitment
     * is the CH-16 key K (keys.md 12.1, "What is not here") */
    {
        static const uint8_t none[33];
        CHECK(!memcmp(l->bp.payment, none, 33));
    }
    (void)names[3];
    add33(s, l->bp.delayed, names[4]);
    add33(s, l->bp.htlc, names[5]);
    add33(s, l->bp.anchor, names[6]);
    add33(s, l->node_id, names[7]);
}

static const char *NAMES_A[8] = {"A contribution", "A factory", "A revocation bp", "A no payment bp",
                                 "A delayed bp",   "A htlc bp", "A anchor",        "A node key"};
static const char *NAMES_B[8] = {"B contribution", "B factory", "B revocation bp", "B no payment bp",
                                 "B delayed bp",   "B htlc bp", "B anchor",        "B node key"};

/* ---- two lobbies, one wallet: no member key shared ---- */
static void two_lobbies(void)
{
    wallet_t w;
    gzp_keys_t k, kh;
    gz_signer_t *sg;
    lobby_keys_t a, b;
    keyset_t s;
    uint8_t pub[33], spk[34], msec[32];
    gzw_xprv m;
    gzw_xpub mp;
    gzw_bip86_output o;
    gzw_reason r;
    wallet_make(&w, 1);
    CHECK(keys_make(&k, &w, 0, 0));
    sg = signer_make(&w, GZ_SG_ROLE_MEMBER, 0);
    /* lobby A at pair (1, 2) with channel 1; lobby B at (3, 4) with channel 2:
     * as the node part and keys.md 12.2 allocate them, one after the other */
    lobby_keys(&k, sg, 0xa1, 0, 1, 1, &a);
    lobby_keys(&k, sg, 0xb2, 0, 3, 2, &b);
    memset(&s, 0, sizeof s);
    add_lobby(&s, &a, NAMES_A);
    add_lobby(&s, &b, NAMES_B);
    /* the wallet's keys that are not a lobby's */
    CHECK(gzp_keys_member_process(&k, NULL, pub, NULL));
    add33(&s, pub, "process key");
    CHECK(gzp_keys_host(&k, NULL, pub, NULL, NULL));
    add33(&s, pub, "host key");
    /* the same words as a host: its own pairs on 2', apart from a member's */
    CHECK(keys_make(&kh, &w, 1, 0));
    CHECK(gzp_keys_lobby(&kh, 0, 2, NULL, pub, NULL));
    add33(&s, pub, "host's own factory key at 2");
    CHECK(gzp_keys_lobby(&kh, 0, 4, NULL, pub, NULL));
    add33(&s, pub, "host's own factory key at 4");
    /* the payout and receive keys (BIP 86): internal and output keys */
    for (uint32_t j = 0; j < 2; j++) {
        CHECK(gzp_keys_wallet_output(&k, 0, j, &o, NULL));
        CHECK(gzp_keys_payout_script(&k, j, spk, NULL) && !memcmp(spk, o.script_pubkey, 34));
        add32(&s, o.internal_key, j ? "receive 1 internal" : "receive 0 internal");
        add32(&s, o.output_key, j ? "payout 1 output key" : "payout 0 output key");
    }
    /* the wallet master key itself */
    CHECK(gzw_bip32_master(ctx, w.seed, 64, &m, &r) == 1 && gzw_bip32_neuter(ctx, &m, &mp) == 1);
    add33(&s, mp.pubkey, "master key");
    memcpy(msec, m.key, 32);
    gzw_wipe(&m, sizeof m);
    CHECK(s.n == 23);
    CHECK(distinct(&s));
    /* no lobby secret is the master secret (the factory secret handed out) */
    {
        uint8_t sec[32];
        for (uint32_t i = 1; i <= 4; i++) {
            CHECK(gzp_keys_lobby(&k, 0, i, sec, NULL, NULL));
            CHECK(memcmp(sec, msec, 32) != 0);
        }
        gzw_wipe(sec, sizeof sec);
    }
    gzw_wipe(msec, sizeof msec);
    /* the signer will not let lobby B's slot take lobby A's pair, or any pair
     * meeting it: one pair never serves two lobbies */
    {
        gz_sg_slot_t t;
        uint8_t cpub[33], fpub[33];
        memset(&t, 0, sizeof t);
        scope_of(0xc3, t.scope);
        for (uint32_t i = 0; i <= 4; i++) {
            t.key_index = i;
            CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_E_SLOT);
        }
        t.key_index = 5;
        CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_OK);
    }
    signer_free(sg);
    gzp_keys_free(&k);
    gzp_keys_free(&kh);
}

/* ---- a lobby's key signs only in that lobby ---- */
static int verifies(const uint8_t pub33[33], const uint8_t msg[32], const uint8_t sig[64])
{
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey x;
    return secp256k1_ec_pubkey_parse(ctx, &pk, pub33, 33) && secp256k1_xonly_pubkey_from_pubkey(ctx, &x, NULL, &pk) &&
           secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &x);
}

static void cross_lobby(void)
{
    wallet_t w;
    gzp_keys_t k;
    gz_signer_t *sg;
    lobby_keys_t a, b;
    uint8_t rec[1] = {0}, ha[32], hb[32], sig[64], sec[32], fa[32], zero[64] = {0}, scope_c[32];
    wallet_make(&w, 2);
    CHECK(keys_make(&k, &w, 0, 0));
    sg = signer_make(&w, GZ_SG_ROLE_MEMBER, 0);
    lobby_keys(&k, sg, 0xa1, 0, 1, 1, &a);
    lobby_keys(&k, sg, 0xb2, 0, 3, 2, &b);

    /* an envelope (kind 22, a member's) in lobby A: signed with A's
     * contribution key, and it does not verify under B's */
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, a.scope, 22, rec, 0, sig) == GZ_SG_OK);
    gz_rmsg_hash(22, a.scope, rec, 0, ha);
    gz_rmsg_hash(22, b.scope, rec, 0, hb);
    CHECK(verifies(a.contribution, ha, sig));
    CHECK(!verifies(b.contribution, ha, sig));
    CHECK(!verifies(a.factory, ha, sig) && !verifies(b.factory, ha, sig));
    /* the same in lobby B: B's key, not A's, and A's message is not B's */
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, b.scope, 22, rec, 0, sig) == GZ_SG_OK);
    CHECK(verifies(b.contribution, hb, sig) && !verifies(a.contribution, hb, sig));
    CHECK(!verifies(b.contribution, ha, sig));
    /* a lobby this signer does not hold: nothing signed */
    scope_of(0xc3, scope_c);
    memset(sig, 0xff, sizeof sig);
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, scope_c, 22, rec, 0, sig) == GZ_SG_E_SLOT);
    CHECK(!memcmp(sig, zero, 64));
    /* the factory key signs no envelope, in any lobby */
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_FACTORY, a.scope, 22, rec, 0, sig) == GZ_SG_E_KIND);
    /* a dropped lobby signs nothing more, and the other lobby still signs */
    gz_sg_slot_drop(sg, a.scope);
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, a.scope, 22, rec, 0, sig) == GZ_SG_E_SLOT);
    CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, b.scope, 22, rec, 0, sig) == GZ_SG_OK &&
          verifies(b.contribution, hb, sig));
    signer_free(sg);
    gzp_keys_free(&k);

    /* AT_JOIN (keys.md 7): readying lobby A opens A's factory key only */
    CHECK(keys_make(&k, &w, 0, 1));
    CHECK(gzp_keys_note_slot(&k, 1, a.scope, 0, 1));
    CHECK(gzp_keys_note_slot(&k, 2, b.scope, 0, 3));
    CHECK(gzp_keys_at_join_secret(&k, 0, 2, sec) == 0);   /* nothing readied: no factory key */
    CHECK(gzp_keys_at_join_secret(&k, 0, 4, sec) == 0);
    CHECK(gzp_keys_open_ready(&k, a.scope, NULL));
    CHECK(gzp_keys_at_join_secret(&k, 0, 2, fa) == 1);    /* A's factory secret */
    {
        secp256k1_pubkey pk;
        uint8_t pub[33];
        size_t len = 33;
        CHECK(secp256k1_ec_pubkey_create(ctx, &pk, fa) &&
              secp256k1_ec_pubkey_serialize(ctx, pub, &len, &pk, SECP256K1_EC_COMPRESSED) &&
              !memcmp(pub, a.factory, 33));
    }
    memset(sec, 0xff, sizeof sec);
    CHECK(gzp_keys_at_join_secret(&k, 0, 4, sec) == 0);   /* B's factory key: never, A's ready opens A only */
    CHECK(!memcmp(sec, zero, 32));
    CHECK(gzp_keys_scoped(&k, b.scope, zero, sec, sec) == 0);
    /* the contribution keys are not scoped (composite-node.md 12.2), each its own lobby's */
    CHECK(gzp_keys_at_join_secret(&k, 0, 3, sec) == 1);
    CHECK(memcmp(sec, fa, 32) != 0);
    /* A's gate closes: its factory key goes */
    gzp_keys_forget(&k, a.scope);
    CHECK(gzp_keys_at_join_secret(&k, 0, 2, sec) == 0);
    gzw_wipe(sec, sizeof sec);
    gzw_wipe(fa, sizeof fa);
    gzp_keys_free(&k);
}

/* ---- the same words give the same keys; a restore's epoch gives new ones ---- */
static int same_lobby(const lobby_keys_t *x, const lobby_keys_t *y)
{
    return !memcmp(x->contribution, y->contribution, 33) && !memcmp(x->factory, y->factory, 33) &&
           !memcmp(&x->bp, &y->bp, sizeof x->bp) && !memcmp(x->node_id, y->node_id, 33);
}

static void restore(void)
{
    wallet_t w, other;
    gzp_keys_t k1, k2;
    gz_signer_t *s1, *s2;
    lobby_keys_t a1, b1, a2, b2, an, bn;
    keyset_t s;
    uint8_t p1[33], p2[33], sec[32];
    gzp_keys_err_t e;
    wallet_make(&w, 3);
    CHECK(keys_make(&k1, &w, 0, 0));
    s1 = signer_make(&w, GZ_SG_ROLE_MEMBER, 0);
    lobby_keys(&k1, s1, 0xa1, 0, 1, 1, &a1);
    lobby_keys(&k1, s1, 0xb2, 0, 3, 2, &b1);
    /* a second program over the same words: the same keys, lobby by lobby */
    CHECK(keys_make(&k2, &w, 0, 0));
    s2 = signer_make(&w, GZ_SG_ROLE_MEMBER, 0);
    lobby_keys(&k2, s2, 0xa1, 0, 1, 1, &a2);
    lobby_keys(&k2, s2, 0xb2, 0, 3, 2, &b2);
    CHECK(same_lobby(&a1, &a2) && same_lobby(&b1, &b2));
    CHECK(!same_lobby(&a1, &b2));
    CHECK(gzp_keys_host(&k1, NULL, p1, NULL, NULL) && gzp_keys_host(&k2, NULL, p2, NULL, NULL) && !memcmp(p1, p2, 33));
    CHECK(gzp_keys_member_process(&k1, NULL, p1, NULL) && gzp_keys_member_process(&k2, NULL, p2, NULL) &&
          !memcmp(p1, p2, 33));
    signer_free(s2);

    /* the restore draws a new epoch (journal.md 8.2): no key of the old one
     * is derived any more, and the new epoch's keys are all new */
    gzp_keys_set_epoch(&k2, 1);
    memset(p2, 0xff, sizeof p2);
    CHECK(gzp_keys_lobby(&k2, 0, 1, sec, p2, &e) == 0 && e.why == GZP_KEYS_POLICY);
    CHECK(p2[0] == 0);
    s2 = signer_make(&w, GZ_SG_ROLE_MEMBER, 1);
    {
        gz_sg_slot_t t;
        uint8_t cpub[33], fpub[33];
        memset(&t, 0, sizeof t);
        memcpy(t.scope, a1.scope, 32);
        t.epoch = 0;
        t.key_index = 1;
        CHECK(gz_sg_slot_add(s2, &t, cpub, fpub) == GZ_SG_E_EPOCH);   /* the old epoch's pair: refused */
    }
    lobby_keys(&k2, s2, 0xa1, 1, 1, 1, &an);
    lobby_keys(&k2, s2, 0xb2, 1, 3, 2, &bn);
    memset(&s, 0, sizeof s);
    add_lobby(&s, &a1, NAMES_A);
    add_lobby(&s, &b1, NAMES_B);
    add_lobby(&s, &an, (const char *[8]){"A' contribution", "A' factory", "A' revocation bp", "A' payment bp",
                                         "A' delayed bp", "A' htlc bp", "A' anchor", "A' node key"});
    add_lobby(&s, &bn, (const char *[8]){"B' contribution", "B' factory", "B' revocation bp", "B' payment bp",
                                         "B' delayed bp", "B' htlc bp", "B' anchor", "B' node key"});
    CHECK(s.n == 28);
    CHECK(distinct(&s));
    /* the host key and the process key do not change with the epoch (keys.md 4) */
    CHECK(gzp_keys_host(&k2, NULL, p2, NULL, NULL) && gzp_keys_host(&k1, NULL, p1, NULL, NULL) && !memcmp(p1, p2, 33));
    signer_free(s2);

    /* another wallet: none of these keys */
    wallet_make(&other, 4);
    CHECK(keys_make(&k2, &other, 0, 0));
    s2 = signer_make(&other, GZ_SG_ROLE_MEMBER, 0);
    lobby_keys(&k2, s2, 0xa1, 0, 1, 1, &a2);
    lobby_keys(&k2, s2, 0xb2, 0, 3, 2, &b2);
    memset(&s, 0, sizeof s);
    add_lobby(&s, &a1, NAMES_A);
    add_lobby(&s, &b1, NAMES_B);
    add_lobby(&s, &a2, (const char *[8]){"other A contribution", "other A factory", "other A revocation bp",
                                         "other A payment bp", "other A delayed bp", "other A htlc bp",
                                         "other A anchor", "other A node key"});
    add_lobby(&s, &b2, (const char *[8]){"other B contribution", "other B factory", "other B revocation bp",
                                         "other B payment bp", "other B delayed bp", "other B htlc bp",
                                         "other B anchor", "other B node key"});
    CHECK(distinct(&s));
    gzw_wipe(sec, sizeof sec);
    signer_free(s1);
    signer_free(s2);
    gzp_keys_free(&k1);
    gzp_keys_free(&k2);
}

int main(void)
{
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    two_lobbies();
    cross_lobby();
    restore();
    secp256k1_context_destroy(ctx);
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
