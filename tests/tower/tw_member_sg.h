/* Test helpers for the member's side: a wallet signer over a public test seed
 * (member, regtest), whose session keys sign every request (gazpacho/
 * signer_tower.h, docs/notes/signer-process.md 5.9), and a journal that keeps
 * every session record it is given. Sessions get t = 0, 1, 2, ... in order.
 * THE SEED IS A PUBLIC TEST SEED: BIP 86's "abandon ... about"
 * (tests/program/keys_vectors.h KV_SEED[0]), so the session keys are those
 * of KV_TOWER_SESSION's regtest rows. */
#ifndef GZ_TESTS_TOWER_TW_MEMBER_SG_H
#define GZ_TESTS_TOWER_TW_MEMBER_SG_H

#include "gazpacho/signer.h"
#include "gazpacho/signer_tower.h"
#include "gazpacho/tower_member.h"

#include <secp256k1.h>
#include <sodium.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "keys_vectors.h"

typedef struct {
    uint8_t seed[64];
    int locked;
} twms_seed_t;

static twms_seed_t twms_seed;
static gz_signer_t *twms_sg;
static secp256k1_context *twms_ctx;
static uint32_t twms_next_t;
#define TWMS_MAX_REC 64
static gz_twm_session_rec twms_rec[TWMS_MAX_REC];
static size_t twms_nrec;
/* nonzero: the journal answers this value (not synced) and records nothing */
static int twms_journal_fails;

static int twms_seed_fn(void *ctx, uint8_t out[64])
{
    twms_seed_t *s = ctx;
    if (s->locked) return 0;
    memcpy(out, s->seed, 64);
    return 1;
}

static void twms_fill(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx;
    (void)purpose;
    randombytes_buf(out, len);
}

static void twms_free(void)
{
    if (twms_sg) gz_signer_wipe(twms_sg);
    free(twms_sg);
    twms_sg = NULL;
    if (twms_ctx) secp256k1_context_destroy(twms_ctx);
    twms_ctx = NULL;
}

/* A fresh signer at `epoch` (frozen 0), replacing any earlier one. */
static inline gz_signer_t *twms_signer_at(uint32_t epoch)
{
    gz_sg_config_t c;
    uint8_t r[32];
    if (!twms_ctx) {
        twms_ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
        randombytes_buf(r, sizeof r);
        if (!twms_ctx || !secp256k1_context_randomize(twms_ctx, r)) abort();
        atexit(twms_free);
    }
    if (twms_sg) gz_signer_wipe(twms_sg);
    else if (!(twms_sg = malloc(gz_signer_size()))) abort();
    {
        size_t i;
        for (i = 0; i < 64; i++) {
            unsigned v;
            if (sscanf(KV_SEED[0] + 2 * i, "%2x", &v) != 1) abort();
            twms_seed.seed[i] = (uint8_t)v;
        }
    }
    memset(&c, 0, sizeof c);
    c.secp = twms_ctx;
    c.role = GZ_SG_ROLE_MEMBER;
    c.network = GZW_NET_REGTEST;
    c.epoch = epoch;
    c.max_feerate = 1000;
    c.seed.seed = twms_seed_fn;
    c.seed.ctx = &twms_seed;
    c.random.fill = twms_fill;
    if (gz_signer_init(twms_sg, gz_signer_size(), &c) != GZ_SG_OK) abort();
    return twms_sg;
}

static inline gz_signer_t *twms_signer(void)
{
    return twms_sg ? twms_sg : twms_signer_at(0);
}

static int twms_journal(void *ctx, const gz_twm_session_rec *r)
{
    (void)ctx;
    if (twms_journal_fails) return twms_journal_fails;
    if (twms_nrec < TWMS_MAX_REC) twms_rec[twms_nrec++] = *r;
    return 0;
}

/* The next session toward tower_key; 0 on success. */
static inline int twms_open(gz_twm_session *s, const uint8_t tower_key[33], uint32_t size)
{
    return gz_twm_session_open(s, twms_signer(), twms_next_t++, tower_key, size, twms_journal, NULL);
}

#endif
