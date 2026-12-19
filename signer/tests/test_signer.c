/* The signer, stage 1 (docs/notes/signer.md; signer/include/gazpacho/signer.h).
 *
 * Vectors come from tools/signer-vectors.py (pure Python, independent of
 * this code), through signer/tests/vectors.txt. Every refusal is checked
 * three ways: its reason, every output zeroed, and the signer's bytes
 * unchanged (signer.md 2.1, "refusal-zeroes").
 *
 * usage: test_signer [VECTORS-FILE] */
#include "gazpacho/signer.h"
#include "gazpacho/round_msg.h"
#include "../../tests/check.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GZ_SG_VECTORS
#include "../vectors_aux.h"   /* the vectors build's fixed-aux entry point */
#endif

#ifndef GZ_SIGNER_VECTORS
#define GZ_SIGNER_VECTORS "signer/tests/vectors.txt"
#endif

static secp256k1_context *ctx;

/* ---- vectors ---- */

typedef struct { char name[64]; char value[160]; } vec_t;
static vec_t vecs[64];
static int n_vecs;

static void load(const char *path)
{
    char line[256];
    FILE *f = fopen(path, "r");
    if (!f) {
        printf("FAIL cannot open %s\n", path);
        check_failures++;
        return;
    }
    while (fgets(line, sizeof line, f) && n_vecs < 64) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "%63s %159s", vecs[n_vecs].name, vecs[n_vecs].value) == 2) n_vecs++;
    }
    fclose(f);
}

static const char *vget(const char *name)
{
    for (int i = 0; i < n_vecs; i++)
        if (strcmp(vecs[i].name, name) == 0) return vecs[i].value;
    printf("FAIL no vector %s\n", name);
    check_failures++;
    return NULL;
}

static int unhex(const char *s, uint8_t *out, size_t n)
{
    if (!s || strlen(s) != 2 * n) return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        if (sscanf(s + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    return 1;
}

static void vhex(const char *name, uint8_t *out, size_t n)
{
    memset(out, 0, n);
    CHECK(unhex(vget(name), out, n));
}

/* ---- the world: a seed source and a random port that count their calls ---- */

typedef struct { uint8_t seed[64]; int locked, calls; } seed_t;
static int seed_fn(void *c, uint8_t out[64])
{
    seed_t *s = c;
    s->calls++;
    if (s->locked) return 0;
    memcpy(out, s->seed, 64);
    return 1;
}

typedef struct { int calls, ordinary, secret; size_t last_len; uint8_t next; } rnd_t;
static void fill(void *c, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    rnd_t *r = c;
    r->calls++;
    if (purpose == GZ_RANDOM_ORDINARY) r->ordinary++;
    if (purpose == GZ_RANDOM_SECRET) r->secret++;
    r->last_len = len;
    for (size_t i = 0; i < len; i++) out[i] = r->next++;
}

static seed_t g_seed;
static rnd_t g_rnd;

static gz_sg_config_t config(gz_sg_role_t role)
{
    gz_sg_config_t c;
    memset(&c, 0, sizeof c);
    c.secp = ctx;
    c.role = role;
    c.network = GZW_NET_SIGNET;
    c.epoch = 7;
    c.frozen = 0;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.seed.ctx = &g_seed;
    c.random.fill = fill;
    c.random.ctx = &g_rnd;
    return c;
}

static gz_signer_t *make(gz_sg_role_t role, int frozen)
{
    gz_sg_config_t c = config(role);
    gz_signer_t *sg = malloc(gz_signer_size());
    c.frozen = frozen;
    CHECK(sg && gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    return sg;
}

static void drop(gz_signer_t *sg)
{
    gz_signer_wipe(sg);
    free(sg);
}

static int all(const void *p, int byte, size_t n)
{
    const uint8_t *q = p;
    for (size_t i = 0; i < n; i++)
        if (q[i] != (uint8_t)byte) return 0;
    return 1;
}

/* A copy of the signer's bytes, to check that a refusal changed nothing. */
static uint8_t *snap(const gz_signer_t *sg)
{
    uint8_t *s = malloc(gz_signer_size());
    memcpy(s, sg, gz_signer_size());
    return s;
}
static int same(const gz_signer_t *sg, uint8_t *s)
{
    int r = memcmp(sg, s, gz_signer_size()) == 0;
    free(s);
    return r;
}

static gz_sg_slot_t slot_of(uint32_t epoch, uint32_t index)
{
    gz_sg_slot_t s;
    vhex("scope", s.scope, 32);
    s.epoch = epoch;
    s.key_index = index;
    return s;
}

static int verify(const uint8_t sig[64], const uint8_t msg[32], const uint8_t pub33[33])
{
    secp256k1_xonly_pubkey pk;
    return secp256k1_xonly_pubkey_parse(ctx, &pk, pub33 + 1) && secp256k1_schnorrsig_verify(ctx, sig, msg, 32, &pk);
}

/* ---- init ---- */

static void test_init(void)
{
    gz_sg_config_t c;
    gz_signer_t *sg = malloc(gz_signer_size());
    uint8_t sig[64], scope[32] = {0};
    g_seed.calls = 0;

    c = config(GZ_SG_ROLE_HOST);
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    CHECK(g_seed.calls == 0);   /* nothing is taken from the seed source yet */
    CHECK(gz_signer_init(sg, gz_signer_size() - 1, &c) == GZ_SG_E_ARG);
    CHECK(gz_signer_init(NULL, gz_signer_size(), &c) == GZ_SG_E_ARG);
    CHECK(gz_signer_init(sg, gz_signer_size(), NULL) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.network = GZW_NET_MAINNET;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.network = (gzw_network)99;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.role = (gz_sg_role_t)0;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.secp = NULL;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.seed.seed = NULL;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.random.fill = NULL;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.epoch = GZ_SG_INDEX_LIMIT;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.frozen = 2;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.max_feerate = 0;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.max_feerate = GZ_SG_FEERATE_HARD_MAX + 1;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
    c = config(GZ_SG_ROLE_HOST); c.max_feerate = GZ_SG_FEERATE_HARD_MAX;
    CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    /* memory that only refused inits touched is nothing anyone can use */
    {
        gz_signer_t *z = calloc(1, gz_signer_size());
        c = config(GZ_SG_ROLE_HOST); c.network = GZW_NET_MAINNET;
        CHECK(z && gz_signer_init(z, gz_signer_size(), &c) == GZ_SG_E_ARG);
        CHECK(all(z, 0, gz_signer_size()));
        memset(sig, 0xff, 64);
        CHECK(gz_sg_sign_envelope(z, GZ_SG_KEY_HOST, scope, 72, NULL, 0, sig) == GZ_SG_E_ARG);
        CHECK(all(sig, 0, 64));
        free(z);
    }
    /* every test network is accepted */
    for (int n = GZW_NET_TESTNET; n <= GZW_NET_REGTEST; n++) {
        c = config(GZ_SG_ROLE_MEMBER); c.network = (gzw_network)n;
        CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
    }
    /* a refused init of a live signer leaves it as it was (review A, L4) */
    {
        gz_sg_slot_t s = slot_of(7, 1);
        uint8_t pub[33], *before;
        c = config(GZ_SG_ROLE_MEMBER);
        CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK);
        CHECK(gz_sg_slot_add(sg, &s, pub, NULL) == GZ_SG_OK);
        before = snap(sg);
        c.network = GZW_NET_MAINNET;
        CHECK(gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_E_ARG);
        CHECK(same(sg, before));
        before = snap(sg);
        CHECK(gz_signer_init(sg, gz_signer_size(), NULL) == GZ_SG_E_ARG);
        CHECK(same(sg, before));
        memset(sig, 0xff, 64);
        CHECK(gz_sg_sign_envelope(sg, GZ_SG_KEY_CONTRIBUTION, s.scope, 78, NULL, 0, sig) == GZ_SG_OK);
    }
    gz_signer_wipe(sg);
    free(sg);
}

/* ---- section 3: the tables ---- */

#define ALLOWED(role, key, kind) gz_sg_kind_allowed(role, key, kind)

/* The kinds a role signs, from spec/messages.md through tools/signer-vectors.py
 * (record 240, by sender), never from the code's own table (review A, H1). */
static int spec_kind(const char *which, unsigned k)
{
    const char *v = vget(which);
    char buf[160], *save = NULL, *tok;
    if (!v) return 0;
    snprintf(buf, sizeof buf, "%s", v);
    for (tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save))
        if ((unsigned)strtoul(tok, NULL, 10) == k) return 1;
    return 0;
}

static void test_tables(void)
{
    int bad = 0, nh = 0, nm = 0;
    size_t n;
    const gz_sg_purpose_t *p;
    for (unsigned k = 0; k <= 0xffffu; k++) {
        int sh = spec_kind("signed_kinds_host", k), sm = spec_kind("signed_kinds_member", k);
        nh += sh;
        nm += sm;
        if (ALLOWED(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, (uint16_t)k) != sh) {
            printf("  host kind %u: table %d, spec %d\n", k, !sh, sh);
            bad++;
        }
        if (ALLOWED(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_CONTRIBUTION, (uint16_t)k) != sm) {
            printf("  member kind %u: table %d, spec %d\n", k, !sm, sm);
            bad++;
        }
        /* no other key, and no key of the other role, signs any kind */
        for (int key = 0; key <= 5; key++) {
            if (key != GZ_SG_KEY_HOST && ALLOWED(GZ_SG_ROLE_HOST, (gz_sg_key_t)key, (uint16_t)k)) bad++;
            if (key != GZ_SG_KEY_CONTRIBUTION && ALLOWED(GZ_SG_ROLE_MEMBER, (gz_sg_key_t)key, (uint16_t)k)) bad++;
        }
        if (ALLOWED((gz_sg_role_t)0, GZ_SG_KEY_HOST, (uint16_t)k)) bad++;
    }
    CHECK(bad == 0);
    CHECK(nh >= 4 && nm >= 3);   /* the spec table was read */

    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho/msg"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho/terms/outer"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho/terms/current"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_CONTRIBUTION, "gazpacho/msg"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_CONTRIBUTION, "gazpacho/nonce"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_CONTRIBUTION, "gazpacho/terms/outer"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_HOST, "gazpacho/msg"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_CONTRIBUTION, "gazpacho/msg"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_FACTORY, "gazpacho/msg"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_FACTORY, "gazpacho/msg"));
    /* S6 (PR #59's code, BD): the factory key signs no binding, on either side; it makes MuSig2 partials only */
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_FACTORY, "gazpacho/bind"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_FACTORY, "gazpacho/bind"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_MEMBER, GZ_SG_KEY_CONTRIBUTION, "gazpacho/bind"));
    CHECK(gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho/bind"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_WALLET, "gazpacho/msg"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho" "/msgx"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, "gazpacho" "/ms"));
    CHECK(!gz_sg_may_sign_tag(GZ_SG_ROLE_HOST, GZ_SG_KEY_HOST, NULL));

    p = gz_sg_purposes(&n);
    CHECK(n == 5);
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i + 1; j < n; j++) CHECK(!(p[i].key == p[j].key && p[i].role == p[j].role));
        for (size_t t = 0; p[i].tags[t]; t++) {
            CHECK(strncmp(p[i].tags[t], "gazpacho" "/", 9) == 0);   /* never a TapSighash or BIP 340's own tags */
            CHECK(gz_sg_may_sign_tag(p[i].role, p[i].key, p[i].tags[t]));
        }
        if (p[i].key == GZ_SG_KEY_WALLET) {
            CHECK(strncmp(p[i].path, "m/86'/", 6) == 0 && p[i].branch == 86 && p[i].tags[0] == NULL &&
                  p[i].sighash == GZ_SG_SIGHASH_BIP86_KEYPATH && !p[i].ecdh);
        } else {
            CHECK(strncmp(p[i].path, "m/254315617'/net'/", 18) == 0);
        }
        /* the host's factory key alone also signs host_sweep's script-path spends (2.3, 3.1; INTERIM) */
        if (p[i].key == GZ_SG_KEY_FACTORY && p[i].role == GZ_SG_ROLE_MEMBER)
            CHECK(p[i].sighash == GZ_SG_SIGHASH_TREE_MUSIG && !p[i].ecdh && !p[i].stage1);
        if (p[i].key == GZ_SG_KEY_FACTORY && p[i].role == GZ_SG_ROLE_HOST)
            CHECK(p[i].sighash == (GZ_SG_SIGHASH_TREE_MUSIG | GZ_SG_SIGHASH_HOST_SWEEP) && !p[i].ecdh && p[i].stage1);
        if (p[i].key != GZ_SG_KEY_FACTORY) CHECK(!(p[i].sighash & GZ_SG_SIGHASH_HOST_SWEEP));
        if (p[i].key == GZ_SG_KEY_HOST) CHECK(p[i].branch == 1 && p[i].ecdh && p[i].stage1 && p[i].role == GZ_SG_ROLE_HOST);
        if (p[i].key == GZ_SG_KEY_CONTRIBUTION)
            CHECK(p[i].branch == 0 && p[i].ecdh && p[i].stage1 && p[i].role == GZ_SG_ROLE_MEMBER);
        if (p[i].key == GZ_SG_KEY_FACTORY && p[i].role == GZ_SG_ROLE_HOST) CHECK(p[i].branch == 2);
        if (p[i].key == GZ_SG_KEY_FACTORY && p[i].role == GZ_SG_ROLE_MEMBER) CHECK(p[i].branch == 0);
    }
}

/* ---- keys ---- */

static void test_keys(void)
{
    uint8_t want[33], pub[33], cpub[33], fpub[33];
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, 0), *m = make(GZ_SG_ROLE_MEMBER, 0);
    gz_sg_slot_t s = slot_of(7, 1);
    uint8_t *before;

    /* locked: no key, nothing changed */
    g_seed.locked = 1;
    memset(pub, 0xff, 33);
    before = snap(h);
    CHECK(gz_sg_host_pub(h, pub) == GZ_SG_E_NO_SEED);
    CHECK(all(pub, 0, 33));
    CHECK(same(h, before));
    g_seed.locked = 0;

    g_seed.calls = 0;
    vhex("host_pub", want, 33);
    CHECK(gz_sg_host_pub(h, pub) == GZ_SG_OK && memcmp(pub, want, 33) == 0);
    CHECK(g_seed.calls == 1);
    CHECK(gz_sg_host_pub(h, pub) == GZ_SG_OK && memcmp(pub, want, 33) == 0);
    CHECK(g_seed.calls == 1);   /* held for the signer's life */
    CHECK(gz_sg_host_pub(h, NULL) == GZ_SG_E_ARG);

    memset(pub, 0xff, 33);
    CHECK(gz_sg_host_pub(m, pub) == GZ_SG_E_KIND);
    CHECK(all(pub, 0, 33));

    /* a member's slot as the node part allocates it: contribution at index 1,
     * factory at 2, branch 0 (review A of #71, H2) */
    CHECK(gz_sg_slot_add(m, &s, cpub, fpub) == GZ_SG_OK);
    vhex("member_contribution_pub", want, 33);
    CHECK(memcmp(cpub, want, 33) == 0);
    vhex("member_factory_pub", want, 33);
    CHECK(memcmp(fpub, want, 33) == 0);

    /* a host's slot: its long-term key, and its own factory key on branch 2 */
    CHECK(gz_sg_slot_add(h, &s, cpub, fpub) == GZ_SG_OK);
    vhex("host_pub", want, 33);
    CHECK(memcmp(cpub, want, 33) == 0);
    vhex("host_factory_pub", want, 33);
    CHECK(memcmp(fpub, want, 33) == 0);

    /* factory_pub may be NULL */
    gz_sg_slot_drop(m, s.scope);
    CHECK(gz_sg_slot_add(m, &s, cpub, NULL) == GZ_SG_OK);
    vhex("member_contribution_pub", want, 33);
    CHECK(memcmp(cpub, want, 33) == 0);

    /* the member's second pair, (3, 4), odd index included */
    {
        gz_sg_slot_t s2 = slot_of(7, 3);
        s2.scope[0] ^= 0x55;
        CHECK(gz_sg_slot_add(m, &s2, cpub, fpub) == GZ_SG_OK);
        vhex("member_contribution_pub_2", want, 33);
        CHECK(memcmp(cpub, want, 33) == 0);
        vhex("member_factory_pub_2", want, 33);
        CHECK(memcmp(fpub, want, 33) == 0);
        /* the second pair's contribution key is not the first pair's factory key */
        vhex("member_factory_pub", want, 33);
        CHECK(memcmp(cpub, want, 33) != 0);
    }

    /* the network level is in the path: testnet4 and regtest give their own keys */
    {
        static const struct { gzw_network net; const char *name; } nets[] = {
            {GZW_NET_TESTNET4, "host_pub_testnet4"}, {GZW_NET_REGTEST, "host_pub_regtest"}};
        for (size_t i = 0; i < 2; i++) {
            gz_sg_config_t c = config(GZ_SG_ROLE_HOST);
            gz_signer_t *n = malloc(gz_signer_size());
            c.network = nets[i].net;
            CHECK(n && gz_signer_init(n, gz_signer_size(), &c) == GZ_SG_OK);
            vhex(nets[i].name, want, 33);
            CHECK(gz_sg_host_pub(n, pub) == GZ_SG_OK && memcmp(pub, want, 33) == 0);
            drop(n);
        }
    }

    /* a host whose first slot derives its key: the same key */
    drop(h);
    h = make(GZ_SG_ROLE_HOST, 0);
    CHECK(gz_sg_slot_add(h, &s, cpub, fpub) == GZ_SG_OK);
    CHECK(gz_sg_host_pub(h, pub) == GZ_SG_OK && memcmp(pub, cpub, 33) == 0);
    drop(h);
    drop(m);
}

/* ---- slots ---- */

static void slot_refused(gz_signer_t *sg, const gz_sg_slot_t *s, gz_sg_err_t want, int line)
{
    uint8_t cpub[33], fpub[33];
    uint8_t *before = snap(sg);
    memset(cpub, 0xff, 33);
    memset(fpub, 0xff, 33);
    gz_sg_err_t e = gz_sg_slot_add(sg, s, cpub, fpub);
    if (e != want) printf("  slot_add at line %d: %d, wanted %d\n", line, (int)e, (int)want);
    CHECK(e == want);
    CHECK(all(cpub, 0, 33) && all(fpub, 0, 33));
    CHECK(same(sg, before));
}

static void test_slots(gz_sg_role_t role)
{
    gz_signer_t *sg = make(role, 0), *fz = make(role, 1);
    gz_sg_slot_t s = slot_of(7, 1), t;
    uint8_t cpub[33], fpub[33];

    slot_refused(sg, &(gz_sg_slot_t){{0}, 6, 4}, GZ_SG_E_EPOCH, __LINE__);    /* another epoch */
    slot_refused(sg, &(gz_sg_slot_t){{0}, 8, 4}, GZ_SG_E_EPOCH, __LINE__);
    slot_refused(fz, &s, GZ_SG_E_EPOCH, __LINE__);                              /* frozen */
    t = s; t.key_index = GZ_SG_INDEX_LIMIT - 1;
    slot_refused(sg, &t, GZ_SG_E_ARG, __LINE__);                                /* factory key at 2^31 */
    t.key_index = GZ_SG_INDEX_LIMIT;
    slot_refused(sg, &t, GZ_SG_E_ARG, __LINE__);                                /* even, too high */
    t.key_index = GZ_SG_INDEX_LIMIT + 2;
    slot_refused(sg, &t, GZ_SG_E_ARG, __LINE__);
    slot_refused(sg, NULL, GZ_SG_E_ARG, __LINE__);
    CHECK(gz_sg_slot_add(sg, &s, NULL, fpub) == GZ_SG_E_ARG);
    g_seed.locked = 1;
    slot_refused(sg, &s, GZ_SG_E_NO_SEED, __LINE__);                            /* locked */
    g_seed.locked = 0;

    /* the highest index whose factory key still fits */
    t = s; t.scope[0] ^= 0x80; t.key_index = GZ_SG_INDEX_LIMIT - 2;
    CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_OK);
    gz_sg_slot_drop(sg, t.scope);
    t.key_index = GZ_SG_INDEX_LIMIT - 3;   /* odd */
    CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_OK);
    gz_sg_slot_drop(sg, t.scope);

    CHECK(gz_sg_slot_add(sg, &s, cpub, fpub) == GZ_SG_OK);
    slot_refused(sg, &s, GZ_SG_E_SLOT, __LINE__);                               /* twice */
    t = s; t.key_index = 10;
    slot_refused(sg, &t, GZ_SG_E_SLOT, __LINE__);                               /* same scope, another index */

    /* the table fills at GZ_SG_MAX_SLOTS */
    for (int i = 1; i < GZ_SG_MAX_SLOTS; i++) {
        t = s; t.scope[31] = (uint8_t)(t.scope[31] + i); t.key_index = (uint32_t)(2 * i + 10);
        CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_OK);
    }
    t = s; t.scope[30] ^= 1; t.key_index = 200;   /* a free pair: only the room is missing */
    slot_refused(sg, &t, GZ_SG_E_SLOT, __LINE__);                               /* full */
    /* dropping one makes room; dropping an unknown scope changes nothing */
    {
        uint8_t *before = snap(sg);
        gz_sg_slot_drop(sg, t.scope);
        gz_sg_slot_drop(sg, NULL);
        CHECK(same(sg, before));
    }
    gz_sg_slot_drop(sg, s.scope);
    CHECK(gz_sg_slot_add(sg, &t, cpub, fpub) == GZ_SG_OK);
    drop(sg);
    drop(fz);
}

/* review B of #71, H1: no key serves two purposes or two lobbies. */
static void test_pairs(void)
{
    gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, 0), *h = make(GZ_SG_ROLE_HOST, 0);
    gz_sg_slot_t s1 = slot_of(7, 1), s3 = slot_of(7, 3), o = slot_of(7, 2);
    uint8_t cpub[33], fpub[33], want[33];
    s3.scope[0] ^= 0x55;
    o.scope[1] ^= 0x33;

    /* the member holds pairs (1, 2) and (3, 4) */
    CHECK(gz_sg_slot_add(m, &s1, cpub, fpub) == GZ_SG_OK);
    CHECK(gz_sg_slot_add(m, &s3, cpub, fpub) == GZ_SG_OK);
    /* b-demo-overlap: index 2 would make the first slot's factory key this
     * slot's contribution key, which then BIP-340-signs */
    slot_refused(m, &o, GZ_SG_E_SLOT, __LINE__);
    o.key_index = 0;   /* (0, 1): its factory key is the first slot's contribution key */
    slot_refused(m, &o, GZ_SG_E_SLOT, __LINE__);
    o.key_index = 1;   /* the same pair under another scope */
    slot_refused(m, &o, GZ_SG_E_SLOT, __LINE__);
    o.key_index = 3;
    slot_refused(m, &o, GZ_SG_E_SLOT, __LINE__);
    o.key_index = 4;   /* (4, 5) meets (3, 4) */
    slot_refused(m, &o, GZ_SG_E_SLOT, __LINE__);
    o.key_index = 5;   /* (5, 6) meets neither */
    CHECK(gz_sg_slot_add(m, &o, cpub, fpub) == GZ_SG_OK);
    gz_sg_slot_drop(m, o.scope);
    /* a dropped slot's pair is free again */
    gz_sg_slot_drop(m, s1.scope);
    o.key_index = 0;
    CHECK(gz_sg_slot_add(m, &o, cpub, fpub) == GZ_SG_OK);
    vhex("member_factory_pub", want, 33);
    CHECK(memcmp(cpub, want, 33) != 0);   /* index 0's keys are not index 1's pair */

    /* b-demo-host-same-index: a host's second scope at index 1 would put its
     * factory key for (7, 2) into two lobbies */
    CHECK(gz_sg_slot_add(h, &s1, cpub, fpub) == GZ_SG_OK);
    vhex("host_factory_pub", want, 33);
    CHECK(memcmp(fpub, want, 33) == 0);
    o = s1;
    o.scope[2] ^= 0x77;
    slot_refused(h, &o, GZ_SG_E_SLOT, __LINE__);
    /* the host's index i itself is burned, not a key: only the factory key
     * at i + 1 must differ, so index 2 (factory at 3) is allowed */
    o.key_index = 2;
    CHECK(gz_sg_slot_add(h, &o, cpub, fpub) == GZ_SG_OK);
    vhex("host_factory_pub", want, 33);
    CHECK(memcmp(fpub, want, 33) != 0);
    drop(m);
    drop(h);
}

/* ---- envelopes ---- */

static void env_refused(gz_signer_t *sg, gz_sg_key_t key, const uint8_t *scope, uint16_t kind, const uint8_t *rec,
                        size_t len, gz_sg_err_t want, int line)
{
    uint8_t sig[64];
    uint8_t *before = snap(sg);
    int calls = g_rnd.calls;
    memset(sig, 0xff, 64);
    gz_sg_err_t e = gz_sg_sign_envelope(sg, key, scope, kind, rec, len, sig);
    if (e != want) printf("  sign_envelope at line %d: %d, wanted %d\n", line, (int)e, (int)want);
    CHECK(e == want);
    CHECK(all(sig, 0, 64));
    CHECK(same(sg, before));
    CHECK(g_rnd.calls == calls);   /* a refusal draws nothing */
}

#define ENV_REFUSED(sg, key, scope, kind, rec, len, want) \
    env_refused(sg, key, scope, kind, rec, len, want, __LINE__)

/* A stream of one record of type 2 whose whole length is `total` (>= 6). */
static size_t one_record(uint8_t *buf, size_t total)
{
    size_t body;
    memset(buf, 0x5a, total);
    buf[0] = 2;
    if (total - 4 < 0x10000u && total - 4 >= 0xfd) {
        body = total - 4;
        buf[1] = 0xfd; buf[2] = (uint8_t)(body >> 8); buf[3] = (uint8_t)body;
    } else {
        body = total - 6;
        buf[1] = 0xfe; buf[2] = (uint8_t)(body >> 24); buf[3] = (uint8_t)(body >> 16);
        buf[4] = (uint8_t)(body >> 8); buf[5] = (uint8_t)body;
    }
    return total;
}

static void test_envelope(void)
{
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, 0), *m = make(GZ_SG_ROLE_MEMBER, 0);
    gz_sg_slot_t s = slot_of(7, 1);
    uint8_t scope[32], other[32], rec[8], hp[33], mp[33], want_sig[64], want_h[32], hh[32], sig[64], sig2[64];
    uint8_t cpub[33];
    static uint8_t big[GZ_RMSG_MAX_WHOLE];
    int calls;

    vhex("scope", scope, 32);
    vhex("records", rec, 8);
    memcpy(other, scope, 32);
    other[0] ^= 1;
    CHECK(gz_sg_slot_add(h, &s, hp, NULL) == GZ_SG_OK);
    CHECK(gz_sg_slot_add(m, &s, mp, NULL) == GZ_SG_OK);

    /* the hash the signer computes is messages.md 4.3's, from the typed fields */
    vhex("msg_hash_72", want_h, 32);
    gz_rmsg_hash(72, scope, rec, 8, hh);
    CHECK(memcmp(hh, want_h, 32) == 0);

#ifdef GZ_SG_VECTORS
    /* the vectors build's own entry point (vectors_aux.c): fixed aux_rand for
     * the host's 72 and 78 only, the vectors exactly, nothing drawn */
    calls = g_rnd.calls;
    vhex("host_sig_72", want_sig, 64);
    CHECK(gz_sgv_sign_envelope_fixed(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, sig) == GZ_SG_OK);
    CHECK(memcmp(sig, want_sig, 64) == 0);
    vhex("host_sig_78_empty", want_sig, 64);
    CHECK(gz_sgv_sign_envelope_fixed(h, GZ_SG_KEY_HOST, scope, 78, NULL, 0, sig) == GZ_SG_OK);
    CHECK(memcmp(sig, want_sig, 64) == 0);
    CHECK(g_rnd.calls == calls);
    /* any other kind, or a member, is refused; and the random port is the
     * caller's again afterwards */
    {
        static const uint16_t other[] = {22, 30, 32, 34, 64, 74};
        for (size_t i = 0; i < sizeof other / sizeof other[0]; i++) {
            memset(sig, 0xff, 64);
            CHECK(gz_sgv_sign_envelope_fixed(h, GZ_SG_KEY_HOST, scope, other[i], rec, 8, sig) == GZ_SG_E_KIND &&
                  all(sig, 0, 64));
        }
        memset(sig, 0xff, 64);
        CHECK(gz_sgv_sign_envelope_fixed(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, rec, 8, sig) == GZ_SG_E_KIND &&
              all(sig, 0, 64));
        CHECK(gz_sgv_sign_envelope_fixed(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, NULL) == GZ_SG_E_ARG);
        calls = g_rnd.calls;
        CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, sig) == GZ_SG_OK);
        CHECK(g_rnd.calls == calls + 1);
        vhex("host_sig_72", want_sig, 64);
        CHECK(memcmp(sig, want_sig, 64) != 0);
    }
#else
    /* production: there is no fixed-aux mode. Every signature of every
     * signable kind draws exactly one 32-byte secret aux_rand (K20) */
    {
        static const uint16_t host_kinds[] = {30, 32, 34, 36, 64, 72, 74, 78};
        int bad = 0;
        for (size_t i = 0; i < sizeof host_kinds / sizeof host_kinds[0]; i++) {
            int c0 = g_rnd.calls, s0 = g_rnd.secret;
            g_rnd.last_len = 0;
            if (gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, host_kinds[i], rec, 8, sig) != GZ_SG_OK ||
                g_rnd.calls != c0 + 1 || g_rnd.secret != s0 + 1 || g_rnd.last_len != 32)
                bad++;
        }
        CHECK(bad == 0);
    }
    /* the kinds the vectors sign with fixed aux_rand: here one fresh draw
     * each, a valid signature, never the vector's and never twice the same */
    calls = g_rnd.calls;
    vhex("host_sig_72", want_sig, 64);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, sig) == GZ_SG_OK);
    CHECK(g_rnd.calls == calls + 1);
    CHECK(verify(sig, want_h, hp) && memcmp(sig, want_sig, 64) != 0);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, sig2) == GZ_SG_OK);
    CHECK(verify(sig2, want_h, hp) && memcmp(sig2, sig, 64) != 0 && memcmp(sig2, want_sig, 64) != 0);
    vhex("msg_hash_78_empty", hh, 32);
    vhex("host_sig_78_empty", want_sig, 64);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 78, NULL, 0, sig) == GZ_SG_OK);
    CHECK(verify(sig, hh, hp) && memcmp(sig, want_sig, 64) != 0);
    CHECK(g_rnd.calls == calls + 3);
#endif

    /* fresh: one draw of exactly 32 secret bytes of aux_rand (review A, M4
     * and L2), a valid signature, never twice the same */
    calls = g_rnd.calls;
    int sec = g_rnd.secret, ord = g_rnd.ordinary;
    g_rnd.last_len = 0;
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 30, rec, 8, sig) == GZ_SG_OK);
    CHECK(g_rnd.calls == calls + 1 && g_rnd.secret == sec + 1 && g_rnd.ordinary == ord && g_rnd.last_len == 32);
    gz_rmsg_hash(30, scope, rec, 8, hh);
    CHECK(verify(sig, hh, hp));
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 30, rec, 8, sig2) == GZ_SG_OK);
    CHECK(verify(sig2, hh, hp) && memcmp(sig, sig2, 64) != 0);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 72, rec, 8, sig) == GZ_SG_OK);

    /* a member: its contribution key over the vector's hash */
    vhex("msg_hash_22", want_h, 32);
    {   /* kind 22's hash is the vector's; a ready is decoded before it is signed (P-2, S1-A A1a part 2), so
         * the member's signature over these records is shown on kind 78, which A1a does not decode */
        uint8_t h22[32];
        gz_rmsg_hash(22, scope, rec, 8, h22);
        CHECK(memcmp(h22, want_h, 32) == 0);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, rec, 8, GZ_SG_E_KIND);
        gz_rmsg_hash(78, scope, rec, 8, want_h);
    }
    CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, rec, 8, sig) == GZ_SG_OK);
    vhex("member_contribution_pub", cpub, 33);
    CHECK(memcmp(cpub, mp, 33) == 0 && verify(sig, want_h, cpub));
    CHECK(!verify(sig, want_h, hp));

    /* 1. the key matches the role: never the factory or a wallet key */
    ENV_REFUSED(h, GZ_SG_KEY_CONTRIBUTION, scope, 72, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(h, GZ_SG_KEY_FACTORY, scope, 72, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(h, GZ_SG_KEY_FACTORY, scope, 18, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(h, GZ_SG_KEY_WALLET, scope, 18, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(h, (gz_sg_key_t)0, scope, 18, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(m, GZ_SG_KEY_HOST, scope, 22, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(m, GZ_SG_KEY_FACTORY, scope, 22, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(m, GZ_SG_KEY_WALLET, scope, 22, rec, 8, GZ_SG_E_KIND);
    /* 2. the kind is in the key's row */
    /* the ten kinds draft 1 signed and messages.md leaves unsigned (review A, H1) */
    {
        static const uint16_t host_unsigned[] = {18, 28, 68, 81}, member_unsigned[] = {16, 20, 24, 26, 66, 80};
        for (size_t i = 0; i < sizeof host_unsigned / sizeof host_unsigned[0]; i++)
            ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, host_unsigned[i], rec, 8, GZ_SG_E_KIND);
        for (size_t i = 0; i < sizeof member_unsigned / sizeof member_unsigned[0]; i++)
            ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, member_unsigned[i], rec, 8, GZ_SG_E_KIND);
    }
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 22, rec, 8, GZ_SG_E_KIND);    /* a member's kind on the host */
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 66, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 18, rec, 8, GZ_SG_E_KIND);   /* the host's on a member */
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 72, rec, 8, GZ_SG_E_KIND);
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 100, rec, 8, GZ_SG_E_KIND);   /* no such kind */
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 32767, rec, 8, GZ_SG_E_KIND);
    /* 3. (there is no fixed-aux mode to refuse: the parameter is gone, K20) */
    /* 4. length: one envelope's records, or a reassembled host round message */
    CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE),
                              sig) == GZ_SG_OK);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1), GZ_SG_E_ARG);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 70, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1), GZ_SG_E_ARG);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1), GZ_SG_E_ARG);
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 30, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1), GZ_SG_E_ARG);
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 34, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1), GZ_SG_E_ARG);
    /* each of the host's signed round kinds may be a reassembled message */
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 72, big, one_record(big, GZ_RMSG_MAX_WHOLE - GZ_RMSG_HEADER), sig) == GZ_SG_OK);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 74, big, one_record(big, GZ_RMSG_MAX_WHOLE - GZ_RMSG_HEADER), sig) == GZ_SG_OK);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 78, big, one_record(big, GZ_RMSG_MAX_WHOLE - GZ_RMSG_HEADER), sig) == GZ_SG_OK);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 64, big, one_record(big, GZ_RMSG_MAX_RECORDS_ONE + 1),
                              sig) == GZ_SG_OK);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 64, big, one_record(big, GZ_RMSG_MAX_WHOLE - GZ_RMSG_HEADER),
                              sig) == GZ_SG_OK);
    ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 64, big, one_record(big, GZ_RMSG_MAX_WHOLE - GZ_RMSG_HEADER + 1),
                GZ_SG_E_ARG);
    /* BigSize lengths at each width's edge (review A of #71, N5), with the
     * bytes present, so only minimality decides */
    {
        /* 2 bytes: 0xfc is not minimal there, 0xfd is */
        memset(big, 0x5a, 3 + 253);
        big[0] = 2; big[1] = 0xfd; big[2] = 0x00; big[3] = 0xfc;
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, big, 4 + 0xfc, GZ_SG_E_ARG);
        big[3] = 0xfd;
        CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, big, 4 + 0xfd, sig) == GZ_SG_OK);
        /* 4 bytes: 0xffff is not minimal there, 0x10000 is (a host round kind, for the size) */
        memset(big, 0x5a, 6 + 0x10000);
        big[0] = 2; big[1] = 0xfe; big[2] = 0x00; big[3] = 0x00; big[4] = 0xff; big[5] = 0xff;
        ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 64, big, 6 + 0xffff, GZ_SG_E_ARG);
        big[2] = 0x00; big[3] = 0x01; big[4] = 0x00; big[5] = 0x00;
        CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, scope, 64, big, 6 + 0x10000, sig) == GZ_SG_OK);
        /* 8 bytes: 0xffffffff is not minimal there; 0x100000000 is minimal but
         * longer than any message, so both are refused */
        {
            static const uint8_t w8_max[] = {0x02, 0xff, 0x00, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xaa};
            static const uint8_t w8_min[] = {0x02, 0xff, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xaa};
            ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 64, w8_max, sizeof w8_max, GZ_SG_E_ARG);
            ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 64, w8_min, sizeof w8_min, GZ_SG_E_ARG);
        }
    }
    /* 5. a well-formed stream, without the signature record */
    {
        static const uint8_t sig240[] = {0x02, 0x01, 0xaa, 0xf0, 0x00};
        static const uint8_t only240[] = {0xf0, 0x00};
        static const uint8_t past240[] = {0xf1, 0x00};
        static const uint8_t big_type[] = {0xfd, 0x01, 0x00, 0x00};
        static const uint8_t down[] = {0x05, 0x00, 0x02, 0x00};
        static const uint8_t twice[] = {0x02, 0x00, 0x02, 0x00};
        static const uint8_t wide[] = {0xfd, 0x00, 0x05, 0x00};
        static const uint8_t wide_len[] = {0x02, 0xfd, 0x00, 0x01, 0xaa};
        static const uint8_t wide4_len[] = {0x02, 0xfe, 0x00, 0x00, 0x00, 0x01, 0xaa};
        static const uint8_t wide8_len[] = {0x02, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xaa};
        static const uint8_t past_end[] = {0x02, 0x05, 0xaa};
        static const uint8_t cut[] = {0xfd, 0x01};
        static const uint8_t no_len[] = {0x02};
        static const uint8_t t239[] = {0x02, 0x00, 0xef, 0x01, 0x00};
        static const uint8_t zero_type[] = {0x00, 0x01, 0x07};
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, sig240, sizeof sig240, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, only240, sizeof only240, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, past240, sizeof past240, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, big_type, sizeof big_type, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, down, sizeof down, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, twice, sizeof twice, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, wide, sizeof wide, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, wide_len, sizeof wide_len, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, past_end, sizeof past_end, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, cut, sizeof cut, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, wide4_len, sizeof wide4_len, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, wide8_len, sizeof wide8_len, GZ_SG_E_ARG);
        ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, no_len, sizeof no_len, GZ_SG_E_ARG);
        ENV_REFUSED(h, GZ_SG_KEY_HOST, scope, 72, sig240, sizeof sig240, GZ_SG_E_ARG);
        CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, t239, sizeof t239, sig) == GZ_SG_OK);
        CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, zero_type, sizeof zero_type, sig) == GZ_SG_OK);
        CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 78, rec, 0, sig) == GZ_SG_OK);
    }
    /* 6. a held slot */
    ENV_REFUSED(h, GZ_SG_KEY_HOST, other, 72, rec, 8, GZ_SG_E_SLOT);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, other, 22, rec, 8, GZ_SG_E_SLOT);
    /* arguments */
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, NULL, 22, rec, 8, GZ_SG_E_ARG);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, NULL, 8, GZ_SG_E_ARG);
    CHECK(gz_sg_sign_envelope(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, rec, 8, NULL) == GZ_SG_E_ARG);
    /* a dropped slot signs nothing more */
    gz_sg_slot_drop(m, scope);
    ENV_REFUSED(m, GZ_SG_KEY_CONTRIBUTION, scope, 22, rec, 8, GZ_SG_E_SLOT);
    drop(h);
    drop(m);
}

/* ---- the operations of S4 refuse, outputs zeroed ---- */

static void test_not_yet(void)
{
    gz_signer_t *sg = make(GZ_SG_ROLE_HOST, 0);
    uint8_t a[64], b[64], c[66], d[32], scope[32] = {0}, txid[32] = {0}, out[200], nonces[2][66];
    size_t len, n_prev;
    gz_sg_round_t handle;
    gz_sg_prevout_t prev[2];
    gzt_funding_info info;
    uint8_t *before = snap(sg);

    memset(a, 0xff, 64); memset(b, 0xff, 64);
    CHECK(gz_sg_gate_open(sg, scope, scope, c) == GZ_SG_E_NOT_YET && all(c, 0, 33));
    CHECK(gz_sg_seat_key(sg, scope, c) == GZ_SG_E_NOT_YET);
    CHECK(gz_sg_sign_terms(sg, out, 10, out, 10, a, b) == GZ_SG_E_NOT_YET && all(a, 0, 64) && all(b, 0, 64));
    memset(a, 0xff, 64);
    CHECK(gz_sg_sign_binding(sg, scope, GZ_SG_KEY_HOST, a) == GZ_SG_E_NOT_YET && all(a, 0, 64));
    handle = 0xffffffffu;
    /* the round operations exist since A1a (test_signer_round.c); here: no slot, no round, nothing changes */
    CHECK(gz_sg_round_open(sg, NULL, NULL, &handle) == GZ_SG_E_ARG && handle == 0);
    memset(c, 0xff, 66); memset(a, 0xff, 64);
    CHECK(gz_sg_nonce(sg, 1, 0, c, a) == GZ_SG_E_ROUND && all(c, 0, 66) && all(a, 0, 64));
    memset(d, 0xff, 32); memset(nonces, 0, sizeof nonces);
    CHECK(gz_sg_partial(sg, 1, 0, (const uint8_t (*)[66])nonces, 2, d) == GZ_SG_E_ROUND && all(d, 0, 32));
    memset(d, 0xff, 32);
    CHECK(gz_sg_ecdh(sg, GZ_SG_KEY_HOST, NULL, c, d) == GZ_SG_E_NOT_YET && all(d, 0, 32));
    memset(out, 0xff, sizeof out); memset(prev, 0xff, sizeof prev); memset(&info, 0xff, sizeof info);
    len = n_prev = 99;
    CHECK(gz_sg_fund_plan(sg, NULL, NULL, 0, &info, out, sizeof out, &len, prev, 2, &n_prev) == GZ_SG_E_NOT_YET);
    CHECK(all(out, 0, sizeof out) && all(prev, 0, sizeof prev) && all(&info, 0, sizeof info) && len == 0 && n_prev == 0);
    memset(out, 0xff, sizeof out); len = 99;
    CHECK(gz_sg_fund_sign(sg, txid, out, sizeof out, &len) == GZ_SG_E_NOT_YET && all(out, 0, sizeof out) && len == 0);
    memset(out, 0xff, sizeof out); len = 99;
    CHECK(gz_sg_fund_spend_back(sg, txid, 0, 100, out, sizeof out, &len) == GZ_SG_E_NOT_YET && all(out, 0, sizeof out) &&
          len == 0);
    CHECK(gz_sg_fund_adopt(sg, out, 10, txid, out, 1000) == GZ_SG_E_NOT_YET);
    gz_sg_gate_close(sg, scope);
    gz_sg_gate_close_all(sg);
    gz_sg_round_close(sg, 1);
    gz_sg_fund_release(sg, txid);
    CHECK(same(sg, before));
    drop(sg);
}

/* ---- wipe ---- */

static void test_wipe(void)
{
    gz_signer_t *h = make(GZ_SG_ROLE_HOST, 0);
    gz_sg_slot_t s = slot_of(7, 1);
    uint8_t pub[33], sig[64];
    CHECK(gz_sg_slot_add(h, &s, pub, NULL) == GZ_SG_OK);
    CHECK(!all(h, 0, gz_signer_size()));
    gz_signer_wipe(h);
    CHECK(all(h, 0, gz_signer_size()));
    memset(sig, 0xff, 64);
    CHECK(gz_sg_sign_envelope(h, GZ_SG_KEY_HOST, s.scope, 72, NULL, 0, sig) == GZ_SG_E_ARG && all(sig, 0, 64));
    CHECK(gz_sg_host_pub(h, pub) == GZ_SG_E_ARG);
    gz_signer_wipe(NULL);
    free(h);

    /* a dropped slot leaves no key behind: the signer's bytes are those it had fresh (its own snapshot: since
     * row 170 the signer holds its own libsecp256k1 context, whose bytes name the signer's own address) */
    {
        gz_signer_t *m = make(GZ_SG_ROLE_MEMBER, 0);
        uint8_t *fresh = snap(m);
        CHECK(gz_sg_slot_add(m, &s, pub, NULL) == GZ_SG_OK);
        gz_sg_slot_drop(m, s.scope);
        CHECK(same(m, fresh));
        drop(m);
    }
}

/* ---- the spend-back's fee cap ---- */

/* The cap under a signer whose max_feerate is `ceiling` (review B of #71, M1:
 * the ceiling is the signer's own). A ceiling init refuses (0, or above the
 * hard maximum) gives no signer, so no cap: 0. */
static uint64_t cap_at(uint64_t plan_fee, uint64_t plan_vsize, uint64_t sb_vsize, uint64_t ceiling)
{
    gz_sg_config_t c = config(GZ_SG_ROLE_HOST);
    gz_signer_t *sg = malloc(gz_signer_size());
    uint64_t r = 0;
    c.max_feerate = ceiling;
    if (sg && gz_signer_init(sg, gz_signer_size(), &c) == GZ_SG_OK) r = gz_sg_spend_back_fee_cap(sg, plan_fee, plan_vsize, sb_vsize);
    if (sg) drop(sg);
    return r;
}

static void test_fee_cap(void)
{
    int seen = 0;
    for (int i = 0; i < n_vecs; i++) {
        unsigned long long a, b, c, d, want;
        if (sscanf(vecs[i].name, "fee_cap_%llu_%llu_%llu_%llu", &a, &b, &c, &d) != 4) continue;
        want = strtoull(vecs[i].value, NULL, 10);
        CHECK(cap_at(a, b, c, d) == want);
        seen++;
    }
    CHECK(seen == 14);
    /* review B of #56, M-3: a 16 sat, 154 vB funding; a 111 vB spend-back;
     * the harness's ceiling of 1 sat/vB. Level 0 at 0.1 sat/vB is 12 sat,
     * level 1 is 28, level 2 is 127; "ceiling x vsize" would be 111. */
    uint64_t cap = cap_at(16, 154, 111, 1000);
    CHECK(cap == 127);
    CHECK(12 <= cap && 28 <= cap && 127 <= cap && !(128 <= cap));
    CHECK((1000u * 111u + 999u) / 1000u < 127u);   /* the old cap refused level 2 */
    /* bounds */
    CHECK(cap_at(16, 0, 111, 1000) == 0);
    CHECK(cap_at(16, 154, 0, 1000) == 0);
    CHECK(cap_at(16, 4000001, 111, 1000) == 0);
    CHECK(cap_at(16, 154, 4000001, 1000) == 0);
    CHECK(cap_at(16, 154, 111, GZ_SG_FEERATE_HARD_MAX + 1) == 0);
    CHECK(cap_at(16, 154, 111, 0) == 0);
    CHECK(cap_at(UINT64_C(2100000000000001), 154, 111, 1000) == 0);
    CHECK(cap_at(16, 4000000, 4000000, GZ_SG_FEERATE_HARD_MAX) == 20000000u);
    /* review B of #71, M1 (a decision against review A's M4, which asked for
     * this vector to be admitted): a plan fee above the ceiling on the plan's
     * own size never came from a plan the signer built, so it is refused, the
     * 21 million BTC bound included. At the ceiling it is admitted; one more
     * satoshi is not. */
    CHECK(cap_at(UINT64_C(2100000000000000), 154, 111, 1000) == 0);
    CHECK(cap_at(154, 154, 111, 1000) == 154u + 111u);
    CHECK(cap_at(155, 154, 111, 1000) == 0);
    CHECK(cap_at(2000, 154, 111, 1000) == 0);
    /* no signer, or a wiped one: no cap */
    CHECK(gz_sg_spend_back_fee_cap(NULL, 16, 154, 111) == 0);
    {
        gz_signer_t *sg = make(GZ_SG_ROLE_HOST, 0);
        CHECK(gz_sg_spend_back_fee_cap(sg, 16, 154, 111) == 127);
        gz_signer_wipe(sg);
        CHECK(gz_sg_spend_back_fee_cap(sg, 16, 154, 111) == 0);
        free(sg);
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    load(argc > 1 ? argv[1] : GZ_SIGNER_VECTORS);
    vhex("seed", g_seed.seed, 64);
    printf("signer: %d vectors\n", n_vecs);
    test_init();
    test_tables();
    test_keys();
    test_slots(GZ_SG_ROLE_MEMBER);
    test_slots(GZ_SG_ROLE_HOST);
    test_pairs();
    test_envelope();
    test_not_yet();
    test_wipe();
    test_fee_cap();
    secp256k1_context_destroy(ctx);
    return check_done();
}
