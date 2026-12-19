/* Test helpers: the tower tests' keys go through signer/ like the program's
 * (gazpacho/signer_tower.h, spec/watchtower.md WT-8). The tests keep raw
 * test secrets (TEST KEYS ONLY): the tower's are imported here as the
 * service imports its key; a member's requests are signed by signer/'s
 * test-only library (signer/tests/tw_test_keys.h), since a real session key
 * is the wallet signer's and is never imported (signer-process.md 5.9).
 * Nothing in the tests signs or makes a key outside signer/. */
#ifndef GZ_TESTS_TOWER_TW_SG_H
#define GZ_TESTS_TOWER_TW_SG_H

#include "gazpacho/signer_tower.h"
#include "gazpacho/tower.h"
#include "tw_test_keys.h"

#include <stdlib.h>
#include <string.h>

/* Each engine made here owns its imported key: tws_engine_free frees the
 * engine, then the key. Pairs still open at exit are freed then. */
typedef struct {
    gz_tw_engine *e;
    gz_sg_tw_key *k;
} tws_pair;
static tws_pair *tws_pairs;
static size_t tws_npairs;
static int tws_registered;

static void tws_free_all(void)
{
    size_t i;
    for (i = 0; i < tws_npairs; i++) {
        gz_tw_engine_free(tws_pairs[i].e);
        gz_sg_tw_key_free(tws_pairs[i].k);
    }
    free(tws_pairs);
    tws_pairs = NULL;
    tws_npairs = 0;
}

/* An engine under the tower key of test secret sk (NULL when the engine
 * refuses, as gz_tw_engine_new). */
static inline gz_tw_engine *tws_engine_new(const uint8_t sk[32], const gz_tw_terms *t, gz_tw_persist_fn persist,
                                           void *persist_ctx)
{
    gz_sg_tw_key *k = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, sk);
    gz_tw_engine *e = k ? gz_tw_engine_new(k, t, persist, persist_ctx) : NULL;
    tws_pair *grown;
    if (!e) {
        gz_sg_tw_key_free(k);
        return NULL;
    }
    if (!tws_registered) {
        atexit(tws_free_all);
        tws_registered = 1;
    }
    grown = realloc(tws_pairs, (tws_npairs + 1) * sizeof *tws_pairs);
    if (!grown) abort();
    tws_pairs = grown;
    tws_pairs[tws_npairs].e = e;
    tws_pairs[tws_npairs].k = k;
    tws_npairs++;
    return e;
}

static inline void tws_engine_free(gz_tw_engine *e)
{
    size_t i;
    if (!e) return;
    for (i = 0; i < tws_npairs; i++)
        if (tws_pairs[i].e == e) {
            gz_tw_engine_free(e);
            gz_sg_tw_key_free(tws_pairs[i].k);
            tws_pairs[i] = tws_pairs[--tws_npairs];
            return;
        }
    gz_tw_engine_free(e);
}

/* The x-only and compressed public keys of a test secret; 0 on success. */
static inline int tws_pubkeys(const uint8_t sk[32], uint8_t xonly[32], uint8_t compressed[33])
{
    gz_sg_tw_key *k = gz_sg_tw_key_import(GZ_SG_TW_ROLE_TOWER, sk);
    int r = k ? gz_sg_tw_key_pubkeys(k, xonly, compressed) : -1;
    gz_sg_tw_key_free(k);
    return r;
}

/* A member's requests, signed by the session key of test secret sk. */
static inline void tws_sign(const uint8_t sk[32], gz_sg_tw_kind kind, const uint8_t *pre, size_t len, uint8_t sig[64])
{
    if (twtk_session_sign(sk, kind, pre, len, sig)) abort();
}

static inline void tws_session(const uint8_t sk[32], const uint8_t tower_key[33], const uint8_t session[32],
                               uint32_t size, uint8_t sig[64])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    tws_sign(sk, GZ_SG_TW_SESSION, p, gz_tw_pre_session(tower_key, session, size, p), sig);
}

static inline void tws_store(const uint8_t sk[32], const uint8_t locator[16], uint8_t kind, uint32_t retain_until,
                             const uint8_t blob_hash[32], uint8_t sig[64])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    tws_sign(sk, GZ_SG_TW_STORE, p, gz_tw_pre_store(locator, kind, retain_until, blob_hash, p), sig);
}

static inline void tws_extend(const uint8_t sk[32], const uint8_t tower_key[33], const uint8_t session[32],
                              const uint8_t locator[16], uint32_t retain_until, uint8_t sig[64])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    tws_sign(sk, GZ_SG_TW_EXTEND, p, gz_tw_pre_extend(tower_key, session, locator, retain_until, p), sig);
}

static inline void tws_delete(const uint8_t sk[32], const uint8_t tower_key[33], const uint8_t session[32],
                              const uint8_t locator[16], uint8_t sig[64])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    tws_sign(sk, GZ_SG_TW_DELETE, p, gz_tw_pre_delete(tower_key, session, locator, p), sig);
}

static inline void tws_query(const uint8_t sk[32], const uint8_t tower_key[33], const uint8_t session[32],
                             const uint8_t challenge[32], const uint8_t locator[16], uint8_t sig[64])
{
    uint8_t p[GZ_SG_TW_PRE_MAX];
    tws_sign(sk, GZ_SG_TW_QUERY, p, gz_tw_pre_query(tower_key, session, challenge, locator, p), sig);
}

#endif
