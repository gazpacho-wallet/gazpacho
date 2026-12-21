/* The round signer (program/rsigner.c; S1-A A1a part 2, piece 3) over the real signer.
 *
 * A member's ready is signed by the signer only, which registers the lobby's slot at its first ready and
 * decodes the ready before it signs (P-2; the honest ready is the end-to-end test's, tests/program/lobby.py,
 * case 1). Here, what the port itself decides: a host signs no ready; the signer is made with the key port's
 * epoch and freeze of the moment and made again when either changes (a restore), so no slot of an old epoch
 * outlives it; a slot is registered once and dropped with its lobby; a ready the signer refuses gives no
 * signature.
 *
 * The node's round signer (gzp_rsigner_port; step 2): keys are the slot's own, registered at their first use and
 * again after a drop, never under another pair for the same lobby, never for the other role; a round the signer
 * does not open gets no handle; a nonce, partial or final for no open round is refused with nothing written.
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
    gzp_rsigner_start(&h, test_ctx(), &KEYS, 1, NULL);
    memset(sig, 0x55, sizeof sig);
    CHECK(gzp_rsigner_ready(&h, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && zero64(sig) && !h.on);
    gzp_rsigner_end(&h);

    /* a member: nothing made before the first ready */
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0, NULL);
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
    {
        /* a handle carries the signer it came from (review A of #329, L2): one given before the signer is made
         * again is refused after, never taken for the new signer's round of the same number */
        gz_sg_round_t sr = 9;
        uint32_t g0 = r.gen, hd = gzp_rsigner_handle(&r, 5);
        CHECK(g0 > 0 && hd != 0 && (hd >> 24) == (g0 & 0xffu) && gzp_rsigner_round_of(&r, hd, &sr) == 1 && sr == 5);
        CHECK(gzp_rsigner_handle(&r, 0) == 0 && gzp_rsigner_handle(&r, 0x1000000u) == 0 && gzp_rsigner_handle(&r, 0xffffffu) != 0);
        CHECK(gzp_rsigner_round_of(&r, 5, &sr) == 0 && sr == 0 && gzp_rsigner_round_of(&r, hd & 0xff000000u, &sr) == 0);
        KEYS.frozen = 0;
        KEYS.epoch = 7;
        CHECK(gzp_rsigner_ready(&r, 0, 1, a, bad_ready, sizeof bad_ready, sig) == 0);
        CHECK(r.gen == g0 + 1 && gzp_rsigner_round_of(&r, hd, &sr) == 0 && sr == 0);
        CHECK(gzp_rsigner_handle(&r, 5) != hd && gzp_rsigner_round_of(&r, gzp_rsigner_handle(&r, 5), &sr) == 1 && sr == 5);
    }
    CHECK(r.on && r.epoch == 7 && !r.frozen && !held(&r, a));
    CHECK(gzp_rsigner_ready(&r, 7, 1, a, bad_ready, sizeof bad_ready, sig) == 0 && held(&r, a));
    /* another epoch alone, with no freeze between: made again all the same */
    KEYS.epoch = 8;
    CHECK(gzp_rsigner_ready(&r, 8, 3, b, bad_ready, sizeof bad_ready, sig) == 0);
    CHECK(r.on && r.epoch == 8 && !held(&r, a) && held(&r, b));
    /* a new incarnation while the signer is on: every byte of the old one wiped first */
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0, NULL);
    CHECK(!r.on && r.sg && zeroed(r.sg, gz_signer_size()) && !held(&r, b));
    CHECK(gzp_rsigner_ready(&r, 8, 3, b, bad_ready, sizeof bad_ready, sig) == 0 && r.on && held(&r, b));

    /* the node's round signer: a member's keys are its slot's own pair, registered at the first use */
    {
        gz_node_round_signer_t p;
        gz_node_round_open_t in;
        static gz_sign_def_t def;
        uint8_t c[33], f[33], c2[33], f2[33], hp[33], nonce[66], att[64], psig[32], ns[2][66];
        uint32_t hd = 5;
        static const uint8_t recs[] = {0x02, 0x01, 0x07};
        gzp_rsigner_port(&r, &p);
        CHECK(p.pubs && p.sign_msg && p.open && p.nonce && p.partial && p.final && p.close && p.ctx == &r);
        CHECK(p.pubs(p.ctx, 0, 8, 5, a, c, f) == 1 && held(&r, a) && memcmp(c, f, 33) != 0);
        CHECK(p.pubs(p.ctx, 0, 8, 5, a, c2, NULL) == 1 && !memcmp(c, c2, 33));            /* the same slot again */
        memset(c2, 0x55, 33); memset(f2, 0x55, 33);
        CHECK(p.pubs(p.ctx, 0, 8, 7, a, c2, f2) == 0);                                      /* another pair: refused */
        CHECK(!memcmp(c2, (const uint8_t[33]){0}, 33) && !memcmp(f2, (const uint8_t[33]){0}, 33));
        CHECK(p.pubs(p.ctx, 1, 8, 5, a, c2, f2) == 0);                                      /* the host's role: refused */
        /* a member's round envelope (kind 78, not decoded until A1b) by the slot's contribution key */
        CHECK(p.sign_msg(p.ctx, 0, 8, 5, a, 78, recs, sizeof recs, sig) == 1 && !zero64(sig));
        CHECK(p.sign_msg(p.ctx, 1, 8, 5, a, 78, recs, sizeof recs, sig) == 0 && zero64(sig));
        /* the signer's own refusal: a round_ack (kind 76) of no round it made partials for (C6) */
        memset(sig, 0x55, 64);
        CHECK(p.sign_msg(p.ctx, 0, 8, 5, a, 76, recs, sizeof recs, sig) == 0 && zero64(sig));
        /* dropped with its lobby, registered again at the next use: the same keys */
        gzp_rsigner_drop(&r, a);
        CHECK(!held(&r, a) && p.pubs(p.ctx, 0, 8, 5, a, c2, f2) == 1 && !memcmp(c, c2, 33) && !memcmp(f, f2, 33) &&
              held(&r, a));
        /* a round the signer does not open (no proposal of it): no handle */
        memset(&in, 0, sizeof in);
        in.propose = recs; in.propose_len = sizeof recs;
        in.outer = recs; in.outer_len = sizeof recs; in.outer_sig = sig;
        in.current = recs; in.current_len = sizeof recs; in.current_sig = sig;
        def.purpose = 1;
        in.def = &def; in.round_id = recs; in.host_random = recs;
        CHECK(p.open(p.ctx, 0, 8, 5, a, &in, &hd) == 0 && hd == 0);
        CHECK(p.open(p.ctx, 1, 8, 5, a, &in, &hd) == 0 && hd == 0);
        /* nothing for a handle the signer never gave */
        memset(nonce, 0x55, sizeof nonce); memset(att, 0x55, sizeof att); memset(psig, 0x55, sizeof psig);
        memset(ns, 2, sizeof ns);
        CHECK(p.nonce(p.ctx, 77, 0, nonce, att) == 0 && zero64(att) && zero64(nonce) && !nonce[64] && !nonce[65]);
        CHECK(p.partial(p.ctx, 77, 0, (const uint8_t(*)[66])ns, 2, psig) == 0 && !memcmp(psig, (const uint8_t[32]){0}, 32));
        CHECK(p.final(p.ctx, 77, 0, sig) == 0);
        p.close(p.ctx, 77);
        /* a host's: its long-term key as the contribution key, and the lobby's own factory key */
        gzp_rsigner_start(&h, test_ctx(), &KEYS, 1, NULL);
        gzp_rsigner_port(&h, &p);
        /* no signer made yet: refused, every output zero */
        memset(nonce, 0x55, sizeof nonce); memset(att, 0x55, sizeof att); memset(psig, 0x55, sizeof psig);
        CHECK(!h.on && p.nonce(p.ctx, 1, 0, nonce, att) == 0 && zero64(att) && zero64(nonce) && !nonce[64] && !nonce[65]);
        CHECK(p.partial(p.ctx, 1, 0, (const uint8_t(*)[66])ns, 2, psig) == 0 && !memcmp(psig, (const uint8_t[32]){0}, 32));
        CHECK(p.final(p.ctx, 1, 0, sig) == 0 && !h.on);
        CHECK(p.pubs(p.ctx, 0, 8, 5, b, c, f) == 0 && !h.on);                               /* a member's role: refused */
        CHECK(p.pubs(p.ctx, 1, 8, 5, b, c, f) == 1 && h.on);
        CHECK(gz_sg_host_pub(h.sg, hp) == GZ_SG_OK && !memcmp(c, hp, 33) && memcmp(f, hp, 33) != 0);
        CHECK(p.sign_msg(p.ctx, 1, 8, 5, b, 30, recs, sizeof recs, sig) == 1 && !zero64(sig));   /* a host's kind */
        gzp_rsigner_end(&h);
    }

    /* the incarnation ends: wiped; a new one starts with nothing */
    gzp_rsigner_end(&r);
    CHECK(!r.on && zeroed(r.sg, gz_signer_size()));
    gzp_rsigner_start(&r, test_ctx(), &KEYS, 0, NULL);
    CHECK(!r.on && !held(&r, a));
    gzp_rsigner_end(&r);
    free(r.sg);
    free(h.sg);
    printf("program_rsigner: ");
    return check_done();
}
