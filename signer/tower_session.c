/* A member's tower session keys and the tower backup root, on the wallet's
 * signer (docs/notes/signer-process.md 5.9, requests 0x0801 to 0x0803; B0-6,
 * spec/watchtower.md WT-8). See gazpacho/signer_tower.h. Built on tentative
 * owner decisions (2026-12-07); to be compared with the owner's final
 * answers. */
#include "internal.h"
#include "tower_internal.h"

#include <string.h>

#define SG_BRANCH_TOWER_ROOT 8u    /* keys.md 13: the backup root, never a signing key */
#define SG_BRANCH_TOWER_SESSION 9u /* keys.md 14: a member's session keys toward its towers */

/* Check 1 of 5.9: a live signer, not frozen, unlocked. The seed source is
 * asked once and the master key wiped at once, so a locked signer answers
 * GZ_SG_E_NO_SEED before any argument is looked at. */
static gz_sg_err_t ready(const gz_signer_t *sg)
{
    gzw_xprv m;
    gz_sg_err_t e;
    if (!sg_live(sg)) return GZ_SG_E_ARG;
    e = sg_master(sg, &m);
    gzw_wipe(&m, sizeof m);
    if (e != GZ_SG_OK) return e;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    return GZ_SG_OK;
}

static gz_sg_err_t session_key(const gz_signer_t *sg, uint32_t t, secp256k1_keypair *kp, uint8_t pub[33],
                               uint8_t xonly[32])
{
    return sg_derive3(sg, SG_BRANCH_TOWER_SESSION, sg->cfg.epoch, t, kp, pub, xonly);
}

int gz_sg_tw_session_pub(struct gz_signer *sg, uint32_t t, uint8_t xonly[32], uint8_t compressed[33])
{
    secp256k1_keypair kp;
    uint8_t p[33], x[32];
    gz_sg_err_t e;
    if (xonly) memset(xonly, 0, 32);
    if (compressed) memset(compressed, 0, 33);
    e = ready(sg);
    if (e != GZ_SG_OK) return e;
    if (t >= GZ_SG_TW_T_LIMIT || (!xonly && !compressed)) return GZ_SG_E_ARG;
    e = session_key(sg, t, &kp, p, x);
    gzw_wipe(&kp, sizeof kp);
    if (e == GZ_SG_OK) {
        if (xonly) memcpy(xonly, x, 32);
        if (compressed) memcpy(compressed, p, 33);
    }
    return e;
}

int gz_sg_tw_session_sign(struct gz_signer *sg, uint32_t t, gz_sg_tw_kind kind, const uint8_t *pre, size_t len,
                          uint8_t sig[64])
{
    secp256k1_keypair kp;
    uint8_t p[33], x[32], digest[32];
    gz_sg_err_t e;
    if (sig) memset(sig, 0, 64);
    /* 1. live, unlocked, not frozen */
    e = ready(sg);
    if (e != GZ_SG_OK) return e;
    if (!sig || !pre) return GZ_SG_E_ARG;
    /* 2. t below 2^31 */
    if (t >= GZ_SG_TW_T_LIMIT) return GZ_SG_E_ARG;
    /* 3. one of the five session kinds: a member's signer never signs a tower's answer */
    if (!gz_sg_tw_kind_is_session(kind)) return GZ_SG_E_KIND;
    /* 4. the kind's exact preimage length */
    if (len != gz_sg_tw_kind_len(kind)) return GZ_SG_E_ARG;
    e = session_key(sg, t, &kp, p, x);
    if (e == GZ_SG_OK) {
        gz_sg_tw_tagged(kind, pre, len, digest);
        /* fresh aux_rand from the random port (K20), verified under x */
        e = sg_sign32(sg, &kp, x, digest, sig);
    }
    gzw_wipe(&kp, sizeof kp);
    if (e != GZ_SG_OK) memset(sig, 0, 64);
    return e;
}

int gz_sg_tw_backup_root(struct gz_signer *sg, uint8_t root[32])
{
    static const uint32_t tail[2] = {SG_BRANCH_TOWER_ROOT, 0};
    static const char tag[] = "gazpacho/tower-backup-root";
    gzw_xprv x;
    gz_sg_err_t e;
    if (root) memset(root, 0, 32);
    if (!sg_live(sg) || !root) return GZ_SG_E_ARG;
    /* no epoch and no frozen check: the seed-only restore reads with it */
    e = sg_walk(sg, tail, 2, &x);
    /* only the hash leaves: k is never a key (keys.md 13) */
    if (e == GZ_SG_OK &&
        !secp256k1_tagged_sha256(sg->cfg.secp, root, (const unsigned char *)tag, sizeof tag - 1, x.key, 32))
        e = GZ_SG_E_INTERNAL;
    gzw_wipe(&x, sizeof x);
    if (e != GZ_SG_OK) memset(root, 0, 32);
    return e;
}
