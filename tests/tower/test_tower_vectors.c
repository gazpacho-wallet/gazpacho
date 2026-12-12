/* The tower library against tools/spec-vectors.py's W1 to W7 (watchtower.md
 * 16, the build plan's TB-S5): locators, keys and blobs byte for byte; every
 * digest byte for byte, and the vectors' signatures verify under the library;
 * the wire encoder writes W7's message and parts exactly. */
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <sodium.h>

#include "tw_test.h"
#include "tw_vectors.h"
#include "gazpacho/tower_wire.h"

static uint8_t b_[200000];

static int hexeq(const uint8_t *b, const char *h, size_t n)
{
    uint8_t x[256];
    if (strlen(h) != 2 * n || n > sizeof x) return 0;
    tw_unhex(h, x);
    return !memcmp(b, x, n);
}

static void unhex(const char *h, uint8_t *out)
{
    tw_unhex(h, out);
}

int main(void)
{
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    uint8_t T[32], loc[16], key[32], pt[64], root[32], tk[2][33], ses[32], ch[32], tip[32], bh[32], d[32], sig[64];
    uint8_t ref[8] = {0, 0, 0, 7, 0, 0, 0, 3}, zero16[16] = {0};
    size_t i;
    if (sodium_init() < 0) return 1;
    /* W1 */
    unhex(WV_T, T);
    for (i = 0; i < 64; i++) pt[i] = (uint8_t)i;
    gz_tw_state_locator(T, loc);
    gz_tw_state_key(T, key);
    CHECK(hexeq(loc, WV_LOC, 16));
    CHECK(hexeq(key, WV_KEY, 32));
    gz_tw_state_seal(T, pt, 64, b_);
    CHECK(hexeq(b_, WV_BLOB, 80));
    /* W2, W3 */
    unhex(WV_ROOT, root);
    unhex(WV_TK1, tk[0]);
    unhex(WV_TK2, tk[1]);
    for (i = 0; i < sizeof WV_BACKUP / sizeof WV_BACKUP[0]; i++) {
        gz_tw_backup_locator(root, tk[WV_BACKUP[i].tower - 1], ref, (uint64_t)WV_BACKUP[i].i, loc);
        gz_tw_backup_key(root, tk[WV_BACKUP[i].tower - 1], ref, (uint64_t)WV_BACKUP[i].i, key);
        CHECK(hexeq(loc, WV_BACKUP[i].loc, 16));
        CHECK(hexeq(key, WV_BACKUP[i].key, 32));
    }
    for (i = 0; i < sizeof WV_FACTORY / sizeof WV_FACTORY[0]; i++) {
        gz_tw_fb_locator(root, tk[WV_FACTORY[i].tower - 1], (uint64_t)WV_FACTORY[i].j, loc);
        gz_tw_fb_key(root, tk[WV_FACTORY[i].tower - 1], (uint64_t)WV_FACTORY[i].j, key);
        CHECK(hexeq(loc, WV_FACTORY[i].loc, 16));
        CHECK(hexeq(key, WV_FACTORY[i].key, 32));
    }
    {
        uint8_t nonce[24], tomb[10] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 2}, back[10];
        for (i = 0; i < 24; i++) nonce[i] = (uint8_t)i;
        gz_tw_fb_key(root, tk[0], 0, key);
        gz_tw_fb_seal(key, nonce, tomb, sizeof tomb, b_);
        CHECK(hexeq(b_, WV_FB, 24 + 10 + 16));
        CHECK(gz_tw_fb_open(key, b_, 50, back) == 0 && !memcmp(back, tomb, 10));
    }
    /* W4: the tower's digests, and the vectors' signatures verify under tower key 1 */
    unhex(WV_SES, ses);
    gz_tw_sha256((const uint8_t *)"gazpacho tower test challenge", 29, ch);
    gz_tw_sha256((const uint8_t *)"gazpacho tower test tip", 23, tip);
    unhex(WV_BLOB, b_);
    gz_tw_sha256(b_, 80, bh);
    unhex(WV_LOC, loc);
    gz_tw_digest_ack(ses, loc, 1, 400000, 300000, bh, d);
    CHECK(hexeq(d, WV_TOWER_SIGS[0].digest, 32));
    unhex(WV_TOWER_SIGS[0].sig, sig);
    CHECK(gz_tw_verify_tower(ctx, tk[0], d, sig) == 0);
    sig[5] ^= 1;
    CHECK(gz_tw_verify_tower(ctx, tk[0], d, sig) != 0);
    {
        uint8_t ans[32];
        crypto_hash_sha256_state st;
        crypto_hash_sha256_init(&st);
        crypto_hash_sha256_update(&st, ch, 32);
        crypto_hash_sha256_update(&st, b_, 80);
        crypto_hash_sha256_final(&st, ans);
        gz_tw_digest_check(ses, ch, loc, ans, d);
        CHECK(hexeq(d, WV_TOWER_SIGS[1].digest, 32));
        unhex(WV_TOWER_SIGS[1].sig, sig);
        CHECK(gz_tw_verify_tower(ctx, tk[0], d, sig) == 0);
    }
    gz_tw_digest_status(ses, ch, 300000, tip, 5, d);
    CHECK(hexeq(d, WV_TOWER_SIGS[2].digest, 32));
    unhex(WV_TOWER_SIGS[2].sig, sig);
    CHECK(gz_tw_verify_tower(ctx, tk[0], d, sig) == 0);
    /* W5: the member's digests, and the session signatures verify */
    {
        uint8_t ds[6][32];
        gz_tw_digest_session(tk[0], ses, 4096, ds[0]);
        gz_tw_digest_store(loc, 1, 400000, bh, ds[1]);
        gz_tw_digest_query(tk[0], ses, ch, loc, ds[2]);
        gz_tw_digest_query(tk[0], ses, ch, zero16, ds[3]);
        gz_tw_digest_extend(tk[0], ses, loc, 450000, ds[4]);
        gz_tw_digest_delete(tk[0], ses, loc, ds[5]);
        CHECK_EQ(sizeof WV_SESSION_SIGS / sizeof WV_SESSION_SIGS[0], 6);
        for (i = 0; i < 6; i++) {
            secp256k1_xonly_pubkey xp;
            CHECK(hexeq(ds[i], WV_SESSION_SIGS[i].digest, 32));
            unhex(WV_SESSION_SIGS[i].sig, sig);
            CHECK(secp256k1_xonly_pubkey_parse(ctx, &xp, ses) &&
                  secp256k1_schnorrsig_verify(ctx, sig, ds[i], 32, &xp));
            CHECK(gz_tw_verify(ctx, ses, ds[i], sig) == 0);
        }
    }
    /* W6 */
    CHECK_EQ(gz_tw_lock(0, 1, 200, 10), 0);
    CHECK_EQ(gz_tw_lock(1, 2, 200, 10), 190);
    CHECK(gz_tw_lock(1, 4, 200, 10) == 63 && gz_tw_lock(2, 4, 200, 10) == 126 && gz_tw_lock(3, 4, 200, 10) == 190);
    CHECK(gz_tw_lock(8, 32, 200, 10) == 49 && gz_tw_lock(31, 32, 200, 10) == 190);
    /* W7: session_open on the wire; a 70,000-byte store in two parts */
    {
        gz_tww_msg m;
        size_t len, pl;
        static uint8_t whole[GZ_TWW_HDR + 80000], part[GZ_TWW_LN_MAX];
        static uint8_t blob[70000];
        memset(&m, 0, sizeof m);
        m.kind = GZ_TWW_K_SESSION_OPEN;
        memcpy(m.session, ses, 32);
        unhex(WV_SESSION_SIGS[0].sig, m.signature);
        m.state_blob_size = 4096;
        m.network = 3;
        m.has = gz_tww_bit(GZ_TWW_R_SESSION) | gz_tww_bit(GZ_TWW_R_SIGNATURE) | gz_tww_bit(GZ_TWW_R_STATE_BLOB_SIZE) |
                gz_tww_bit(GZ_TWW_R_NETWORK);
        CHECK(gz_tww_encode(&m, whole, sizeof whole, &len) == GZ_TWW_OK && len == 117 && hexeq(whole, WV_W7, 117));
        for (i = 0; i < sizeof blob; i++) blob[i] = (uint8_t)(i * 7 + 3);
        memset(&m, 0, sizeof m);
        m.kind = GZ_TWW_K_STORE;
        memcpy(m.session, ses, 32);
        memcpy(m.locator, loc, 16);
        m.retain_until = 400000;
        m.blob_kind = 1;
        m.blob = blob;
        m.blob_len = sizeof blob;
        m.has = gz_tww_bit(GZ_TWW_R_SESSION) | gz_tww_bit(GZ_TWW_R_LOCATOR) | gz_tww_bit(GZ_TWW_R_SIGNATURE) |
                gz_tww_bit(GZ_TWW_R_RETAIN_UNTIL) | gz_tww_bit(GZ_TWW_R_BLOB_KIND) | gz_tww_bit(GZ_TWW_R_BLOB);
        CHECK(gz_tww_encode(&m, whole, sizeof whole, &len) == GZ_TWW_OK && len == GZ_TWW_HDR + 70133);
        CHECK_EQ(gz_tww_part_count(len), 2);
        for (i = 0; i < 2; i++) {
            uint8_t h[32];
            CHECK(gz_tww_part(whole, len, (unsigned)i, part, sizeof part, &pl) == GZ_TWW_OK);
            CHECK_EQ(pl, WV_PARTS[i].len);
            gz_tw_sha256(part, pl, h);
            CHECK(hexeq(h, WV_PARTS[i].sha, 32));
        }
        CHECK(gz_tww_part(whole, len, 0, part, sizeof part, &pl) == GZ_TWW_OK && hexeq(part + GZ_TWW_HDR + 2, WV_TID, 32));
    }
    secp256k1_context_destroy(ctx);
    return tw_done("tower_vectors");
}
