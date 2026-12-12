/* Blob crypto of the tower (spec/watchtower.md 2.1, 2.4, 2.4.1; TB-L1). */
#include "gazpacho/tower.h"

#include <string.h>
#include <sodium.h>

void gz_tw_sha256(const uint8_t *in, size_t len, uint8_t out[32])
{
    crypto_hash_sha256(out, in, (unsigned long long)len);
}

/* BIP 340 tagged hash: SHA256(SHA256(tag) || SHA256(tag) || in). */
void gz_tw_tagged(const char *tag, const uint8_t *in, size_t len, uint8_t out[32])
{
    uint8_t th[32];
    crypto_hash_sha256_state st;
    crypto_hash_sha256((unsigned char *)th, (const unsigned char *)tag, (unsigned long long)strlen(tag));
    crypto_hash_sha256_init(&st);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, th, 32);
    crypto_hash_sha256_update(&st, in, (unsigned long long)len);
    crypto_hash_sha256_final(&st, out);
}

void gz_tw_state_locator(const uint8_t txid[32], uint8_t loc[GZ_TW_LOCATOR_LEN])
{
    memcpy(loc, txid, GZ_TW_LOCATOR_LEN);   /* T[0..16], internal order */
}

void gz_tw_state_key(const uint8_t txid[32], uint8_t key[32])
{
    gz_tw_sha256(txid, 32, key);
}

static const uint8_t ZERO_NONCE[crypto_aead_chacha20poly1305_ietf_NPUBBYTES];

void gz_tw_seal_zero(const uint8_t key[32], const uint8_t *pt, size_t len, uint8_t *out)
{
    unsigned long long clen = 0;
    crypto_aead_chacha20poly1305_ietf_encrypt(out, &clen, pt, (unsigned long long)len, NULL, 0, NULL, ZERO_NONCE,
                                              key);
}

int gz_tw_open_zero(const uint8_t key[32], const uint8_t *ct, size_t len, uint8_t *out)
{
    unsigned long long plen = 0;
    if (len < GZ_TW_TAG_LEN) return -1;
    if (crypto_aead_chacha20poly1305_ietf_decrypt(out, &plen, NULL, ct, (unsigned long long)len, NULL, 0,
                                                  ZERO_NONCE, key) != 0) {
        sodium_memzero(out, len - GZ_TW_TAG_LEN);
        return -1;
    }
    return 0;
}

void gz_tw_state_seal(const uint8_t txid[32], const uint8_t *pt, size_t len, uint8_t *out)
{
    uint8_t key[32];
    gz_tw_state_key(txid, key);
    gz_tw_seal_zero(key, pt, len, out);
    sodium_memzero(key, sizeof key);
}

int gz_tw_state_open(const uint8_t txid[32], const uint8_t *ct, size_t len, uint8_t *out)
{
    uint8_t key[32];
    int r;
    gz_tw_state_key(txid, key);
    r = gz_tw_open_zero(key, ct, len, out);
    sodium_memzero(key, sizeof key);
    return r;
}

static void be64(uint64_t v, uint8_t out[8])
{
    int i;
    for (i = 7; i >= 0; i--) {
        out[i] = (uint8_t)v;
        v >>= 8;
    }
}

/* backup_root || tower_key || ref || u64(i) */
static void backup_th(const char *tag, const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8],
                      uint64_t i, uint8_t out[32])
{
    uint8_t pre[32 + 33 + 8 + 8];
    memcpy(pre, root, 32);
    memcpy(pre + 32, tower_key, 33);
    memcpy(pre + 65, ref, 8);
    be64(i, pre + 73);
    gz_tw_tagged(tag, pre, sizeof pre, out);
    sodium_memzero(pre, sizeof pre);
}

void gz_tw_backup_locator(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8], uint64_t i,
                          uint8_t loc[GZ_TW_LOCATOR_LEN])
{
    uint8_t h[32];
    backup_th("gazpacho/tower-backup-locator", root, tower_key, ref, i, h);
    memcpy(loc, h, GZ_TW_LOCATOR_LEN);
}

void gz_tw_backup_key(const uint8_t root[32], const uint8_t tower_key[33], const uint8_t ref[8], uint64_t i,
                      uint8_t key[32])
{
    backup_th("gazpacho/tower-backup-key", root, tower_key, ref, i, key);
}

/* backup_root || tower_key || u64(j): no restore epoch (2.4.1). */
static void fb_th(const char *tag, const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, uint8_t out[32])
{
    uint8_t pre[32 + 33 + 8];
    memcpy(pre, root, 32);
    memcpy(pre + 32, tower_key, 33);
    be64(j, pre + 65);
    gz_tw_tagged(tag, pre, sizeof pre, out);
    sodium_memzero(pre, sizeof pre);
}

void gz_tw_fb_locator(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, uint8_t loc[GZ_TW_LOCATOR_LEN])
{
    uint8_t h[32];
    fb_th("gazpacho/tower-factory-backup-locator", root, tower_key, j, h);
    memcpy(loc, h, GZ_TW_LOCATOR_LEN);
}

void gz_tw_fb_key(const uint8_t root[32], const uint8_t tower_key[33], uint64_t j, uint8_t key[32])
{
    fb_th("gazpacho/tower-factory-backup-key", root, tower_key, j, key);
}

void gz_tw_fb_seal(const uint8_t key[32], const uint8_t nonce[GZ_TW_XNONCE_LEN], const uint8_t *pt, size_t len,
                   uint8_t *out)
{
    unsigned long long clen = 0;
    memcpy(out, nonce, GZ_TW_XNONCE_LEN);
    crypto_aead_xchacha20poly1305_ietf_encrypt(out + GZ_TW_XNONCE_LEN, &clen, pt, (unsigned long long)len, NULL, 0,
                                               NULL, nonce, key);
}

int gz_tw_fb_open(const uint8_t key[32], const uint8_t *blob, size_t len, uint8_t *out)
{
    unsigned long long plen = 0;
    if (len < GZ_TW_XNONCE_LEN + GZ_TW_TAG_LEN) return -1;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(out, &plen, NULL, blob + GZ_TW_XNONCE_LEN,
                                                   (unsigned long long)(len - GZ_TW_XNONCE_LEN), NULL, 0, blob,
                                                   key) != 0) {
        sodium_memzero(out, len - GZ_TW_XNONCE_LEN - GZ_TW_TAG_LEN);
        return -1;
    }
    return 0;
}
