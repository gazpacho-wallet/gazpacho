/* The counting copy: when a copy acknowledges (spec/watchtower.md 5, 7.2;
 * spec/exit.md CH-19, CH-20; DESIGN-2-BUILD JR-1 and 4.1;
 * docs/SLICE-2-PLAN.md SL2-D2). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * Above UNPROTECTED_MAX the member credits nothing more (L5) and releases
 * no payment secret (L9) until a copy the host does not control holds what
 * a restore needs: the penalty record's entries and the penalty file's
 * entries up to the host's latest revoked commitment, and, for a design-2
 * channel, d2:JR-1's payouts_held and the leaf transaction (without them a
 * member whose device is lost before E while the host is gone cannot spend
 * its channel or spare output). The folder copy (SL2-D2) is one such copy;
 * the tower's backup blob (SL2-B7) is another.
 *
 * This is the rule only: what a copy written, synced and read back holds,
 * against what the wallet needs, gives the engine's L5 and L9 inputs
 * (gz_che_env_t's copy_any and copy_through). A folder on the device's own
 * disk does not survive the device and never counts; a copy that failed
 * its last write stops counting at once; a copy missing the payouts or
 * the leaf transaction, or holding stale ones, does not count (rule 30).
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_COPY_H
#define GAZPACHO_CHANNEL_COPY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the wallet needs a copy to hold for one channel. */
typedef struct {
    uint8_t design2;               /* a design-2 factory: payouts_held and the leaf transaction are required */
    uint8_t payouts_hash[32];      /* SHA-256 of d2:JR-1's payouts_held as the wallet holds them now */
    uint8_t leaf_txid[32];         /* the leaf transaction's txid */
} gz_chc_need_t;

/* What one copy holds, as read back after its write and sync. */
typedef struct {
    uint8_t off_device;            /* the folder is not on the device's own disk (watchtower.md 7.2) */
    uint8_t synced;                /* written, synced, and read back equal to what was written */
    uint8_t failed;                /* its last write failed */
    uint8_t has_payouts;
    uint8_t payouts_hash[32];
    uint8_t has_leaf;
    uint8_t leaf_txid[32];
    const uint64_t *record_n;      /* the penalty record's entries' numbers, in the copy's order */
    uint32_t n_record;
    const uint64_t *penalty_n;     /* the penalty-file entries' numbers, in the copy's order */
    uint32_t n_penalty;
} gz_chc_copy_t;

typedef enum {
    GZ_CHC_COUNTS = 0,
    GZ_CHC_ARG,
    GZ_CHC_ON_DEVICE,              /* shown as such; does not lift the cap */
    GZ_CHC_NOT_SYNCED,
    GZ_CHC_FAILED,                 /* the folder fails: receiving above the cap stops */
    GZ_CHC_NO_PAYOUTS,             /* design 2: payouts_held missing or not the wallet's */
    GZ_CHC_NO_LEAF                 /* design 2: the leaf transaction missing or not the wallet's */
} gz_chc_why_t;

/* The engine's inputs from this copy: *copy_any 1 when it counts (L5);
 * *copy_through the highest n such that the copy holds the record entries
 * and the penalty-file entries of every host commitment 0 to n (L9), or
 * GZ_CHE_NONE (UINT64_MAX). A copy that does not count gives 0 and NONE.
 * Returns why it does not count, or GZ_CHC_COUNTS. */
gz_chc_why_t gz_chc_ack(const gz_chc_need_t *need, const gz_chc_copy_t *copy, int *copy_any,
                        uint64_t *copy_through);

#ifdef __cplusplus
}
#endif

#endif
