/* The round signer (program/rsigner.c; S1-A A1a part 2, piece 3) over the real signer.
 *
 * A member's ready is signed by the signer only, which registers the lobby's slot at its first ready and
 * decodes the ready before it signs (P-2; the honest ready is the end-to-end test's, tests/program/lobby.py,
 * case 1). Here, what the port itself decides: a host signs no ready; the signer is made with the key port's
 * epoch and freeze of the moment and made again when either changes (a restore), so no slot of an old epoch
 * outlives it; a slot is registered once and dropped with its lobby; a ready the signer refuses gives no
 * signature.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. */
#include <stdlib.h>
#include <string.h>

#include "gazpacho/signer.h"
#include "../tree/tree_test.h"

#include "rsigner.h"

static uint8_t SEED[64];
static int seed_fn(void *ctx, uint8_t out[64])
{
    (void)ctx;
    memcpy(out, SEED, 64);
    return 1;
}

static gzp_keys_t KEYS;

/* Is `scope` a held slot of r's signer? A member's kind 78 is not decoded (A1b's) and is signed for any held
 * slot, so the signer's own answer tells. */
static int held(gzp_rsigner_t *r, const uint8_t scope[32])
{
    static const uint8_t recs[] = {0x02, 0x01, 0x07};
    uint8_t sig[64];
    return r->on && gz_sg_sign_envelope(r->sg, GZ_SG_KEY_CONTRIBUTION, scope, 78, recs, sizeof recs, sig) == GZ_SG_OK;
}

static int zeroed(const void *m, size_t n)
{
    const uint8_t *p = m;
    uint8_t acc = 0;
    for (size_t i = 0; i < n; i++) acc |= p[i];
    return acc == 0;
}

static int zero64(const uint8_t *p)
{
    uint8_t acc = 0;
    for (int i = 0; i < 64; i++) acc |= p[i];
    return acc == 0;
}

int main(void)
{
    gzp_rsigner_t r, h;
    uint8_t a[32], b[32], sig[64];
    /* a ready of another seat: its factory key and binding are no slot's own */
    static const uint8_t bad_ready[] = {0x02, 0x20, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
                                        18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 0; i < 64; i++) SEED[i] = (uint8_t)(0x41 + i);
    memset(&KEYS, 0, sizeof KEYS);
    KEYS.secp = test_ctx();
    KEYS.wnet = GZW_NET_SIGNET;
    KEYS.epoch = 0;
    KEYS.src.seed = seed_fn;
    memset(a, 0xa1, 32);
    memset(b, 0xb2, 32);
    memset(&r, 0, sizeof r);
    memset(&h, 0, sizeof h);

    /* a host signs no ready: refused before any signer is made */
    gzp_rsigner_start(&h, test_ctx(), &KEYS, 1);
    memset(sig, 0x55, sizeof sig);
    CHECK(gzp_rsigner_ready(&h, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && zero64(sig) && !h.on);
    gzp_rsigner_end(&h);

    /* a member: nothing made before the first ready */
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0);
    CHECK(!r.on && !held(&r, a));
    /* a ready the signer refuses (P-2): no signature, but the lobby's slot is registered */
    memset(sig, 0x55, sizeof sig);
    CHECK(gzp_rsigner_ready(&r, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && zero64(sig));
    CHECK(r.on && r.epoch == 0 && !r.frozen && held(&r, a) && !held(&r, b));
    /* the same lobby again: the slot is not added twice (the signer would refuse a second add) */
    CHECK(gzp_rsigner_ready(&r, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && held(&r, a));
    /* a second lobby, its own pair */
    CHECK(gzp_rsigner_ready(&r, 0, 3, b, bad_ready, sizeof bad_ready, sig) == 0 && held(&r, b));
    /* the node's slot of `a` closed: dropped from the signer, `b` kept; an unknown scope ignored */
    gzp_rsigner_drop(&r, a);
    CHECK(!held(&r, a) && held(&r, b));
    gzp_rsigner_drop(&r, a);
    CHECK(held(&r, b));

    /* a restore start: frozen, the signer made again and frozen too, every slot gone, nothing derived */
    KEYS.frozen = 1;
    CHECK(gzp_rsigner_ready(&r, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && zero64(sig));
    CHECK(r.on && r.frozen == 1 && !held(&r, a) && !held(&r, b));
    /* the restore batch drew epoch 7: made again under it; a slot of the old epoch is refused, the new one held */
    KEYS.frozen = 0;
    KEYS.epoch = 7;
    CHECK(gzp_rsigner_ready(&r, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0);
    CHECK(r.on && r.epoch == 7 && !r.frozen && !held(&r, a));
    CHECK(gzp_rsigner_ready(&r, 7, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && held(&r, a));
    /* another epoch alone, with no freeze between: made again all the same */
    KEYS.epoch = 8;
    CHECK(gzp_rsigner_ready(&r, 8, 3, b, bad_ready, sizeof bad_ready, sig) == 0);
    CHECK(r.on && r.epoch == 8 && !held(&r, a) && held(&r, b));
    /* a new incarnation while the signer is on: every byte of the old one wiped first */
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0);
    CHECK(!r.on && r.sg && zeroed(r.sg, gz_signer_size()) && !held(&r, b));
    CHECK(gzp_rsigner_ready(&r, 8, 3, b, bad_ready, sizeof bad_ready, sig) == 0 && r.on && held(&r, b));

    /* the incarnation ends: wiped; a new one starts with nothing */
    gzp_rsigner_end(&r);
    CHECK(!r.on && zeroed(r.sg, gz_signer_size()));
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0);
    CHECK(!r.on && !held(&r, a));
    gzp_rsigner_end(&r);
    free(r.sg);
    free(h.sg);
    printf("program_rsigner: ");
    return check_done();
}
