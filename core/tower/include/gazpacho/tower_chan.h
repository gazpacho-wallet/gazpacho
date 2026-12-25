/* A channel's blobs for the tower and the folder copy (docs/SLICE-2-PLAN.md
 * SL2-B7; spec/channel.md 11; spec/watchtower.md 2.1, 2.2, 2.4, 2.4.1, 7.2;
 * spec/exit.md CH-19, CH-20; DESIGN-2-BUILD JR-1). Built on tentative owner
 * decisions (2026-12-07); to be compared with the owner's final answers.
 *
 * One source, two copies. What the member saved at S3 for a revoked host
 * commitment (the penalty record's entry and the penalty-file entry,
 * gazpacho/channel_pfile.h) becomes:
 *
 *   state blob    watchtower.md 2.2's canonical plaintext of that state's
 *                 ladders, padded to state_blob_size (gz_ch_state_blob_size),
 *                 sealed under SHA256(T) (2.1): what a tower acts on
 *   backup blob   2.4's plaintext: the CH-19 fixed fields (encoded here,
 *                 150 bytes), the (n, secret) entries the copy has not
 *                 acknowledged, the highest revoked number
 *   copy item     the folder copy's item for that state: the backup blob's
 *                 fields and the state's penalty-file entry, every ladder
 *                 (exit.md CH-19: "a folder write carries the state's
 *                 penalty-file entry too"), sealed like a backup blob under
 *                 tags of its own (D-sl2b7-1)
 *
 * and d2:JR-1's payouts_held (with the member's leaf transaction in its
 * field 10) goes to both as 2.4.1's factory backup blob, the folder's sealed
 * under the folder's own key, derived from the backup root (D-sl2b7-2).
 * gz_twc_tally reads a folder copy back into what gazpacho/channel_copy.h
 * counts (SL2-D2), with 2.4.1's gap rule on the factory blobs.
 *
 * What a holder learns. A tower holding a state blob holds a fixed-size
 * ciphertext under a key it can compute only once T is on the chain; a
 * backup blob or copy item it cannot open at all without the member's
 * backup_root. No plaintext holds a secret of the member: the state blob is
 * signed transactions only; the host's revealed secrets in a backup blob
 * sign nothing without the member's revocation basepoint secret
 * (watchtower.md 2.4, invariant T).
 *
 * Pure: no input or output; allocation with malloc for the sealed bytes. */
#ifndef GAZPACHO_TOWER_CHAN_H
#define GAZPACHO_TOWER_CHAN_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/channel_copy.h"
#include "gazpacho/channel_engine.h"
#include "gazpacho/channel_pfile.h"
#include "gazpacho/tower.h"
#include "gazpacho/tower_member.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------- CH-19's fixed fields */

/* Big-endian: chan_index u32 ‖ epoch u32 ‖ host_delayed (33) ‖ host_payment
 * (33) ‖ use_revocation_leaf u8 ‖ to_self_delay u32 ‖ funding_txid (32) ‖
 * funding_vout u32 ‖ payout_len u8 ‖ payout_script (34, zero after
 * payout_len). The record's revoked_high is not a fixed field (2.4 carries
 * it as `highest`). */
#define GZ_TWC_FIXED_LEN 150u

/* -1 when use_revocation_leaf is not 1 (10.2), payout_len is 0 or above 34,
 * or a basepoint is not a compressed key's encoding. */
int gz_twc_fixed_encode(const gz_che_record_t *r, uint8_t out[GZ_TWC_FIXED_LEN]);
/* Strict: exactly 150 bytes and every check of the encoder, the script's
 * tail zero. r->revoked_high is set to GZ_CHE_NONE. */
int gz_twc_fixed_decode(const uint8_t *b, size_t len, gz_che_record_t *r);

/* ref (2.4) = u32 epoch ‖ u32 channel index, big-endian. */
void gz_twc_ref(const gz_che_record_t *r, uint8_t ref[8]);

/* ---------------------------------------------------- state blobs */

/* The header of 2.2 for a channel whose host commitments carry delay W:
 * send_by_delta = W - B - A - M, rush = ceil(A/2), at exit.md 4.3's
 * constants (GZ_CH_LADDER_BAM, GZ_CH_LADDER_RUSH). -1 when W is too short
 * for the profile (gz_ch_ladder_L(W) is 0). */
int gz_twc_header(uint32_t W, gz_tw_header *h);

/* The canonical plaintext of entry e's ladders (2.2): the header, then one
 * kind-2 record per ladder in the penalty file's order (to_local, then per
 * payment its target-1 and target-2 ladders), rungs lowest first, padded to
 * exactly gz_ch_state_blob_size() bytes (pt holds that many). Refused (-1)
 * unless the entry has the profile's shape (gz_ch_ladders_ok), every target
 * 0 and 1 rung spends the entry's trigger, and every rung's BIP 68 lock is
 * the one the header gives its place (gz_tw_lock): the tower checks only
 * that locks rise, so a header that does not match the rungs is never
 * sent. -2, first, when the register this build compiled does not admit
 * AX-1, the penalties (spec/safety-rule.md 3b, AX-R1). */
int gz_twc_state_build(const gz_chpf_entry_t *e, uint32_t W, uint8_t *pt);

/* The sealed state blob: locator = T[0..16] and gz_ch_state_blob_size() +
 * 16 bytes in blob (*len), T the entry's trigger. Refused (non-zero) as gz_twc_state_build. */
int gz_twc_state_seal(const gz_chpf_entry_t *e, uint32_t W, uint8_t loc[GZ_TW_LOCATOR_LEN], uint8_t *blob,
                      size_t *len);

/* 1 when blob is byte for byte the state blob of entry e (the check of
 * watchtower.md 6 against the penalty file, and a restored member's check
 * of what a copy returns); 0 otherwise. */
int gz_twc_state_same(const gz_chpf_entry_t *e, uint32_t W, const uint8_t *blob, size_t len);

/* --------------------------------------------------- backup blobs */

/* The entries a copy has not acknowledged: those numbered above
 * acked_through (GZ_CHE_NONE: all). The record's entries are appended in
 * order (CH-19), so they are a tail: *first is its index, the count is
 * returned. */
size_t gz_twc_unacked(const gz_twm_secret_entry *all, size_t n, uint64_t acked_through, size_t *first);

/* 2.4's plaintext for the revocation of r->revoked_high: ref and channel
 * from r, the fixed fields encoded into fixed (which b->fixed points to),
 * the entries `e` (n of them, ascending, the last r->revoked_high). -1 on
 * any of those not holding, or when r->revoked_high is GZ_CHE_NONE. */
int gz_twc_backup(const gz_che_record_t *r, const uint8_t factory_id[32], const gz_twm_secret_entry *e, size_t n,
                  uint8_t fixed[GZ_TWC_FIXED_LEN], gz_twm_bk *b);

/* ------------------------------------------------ the folder copy */

/* folder_id = TH("gazpacho/folder-id", backup_root ‖ u32(k)), k the folder
 * index: a wallet-wide counter, one value per folder set up, journaled,
 * below GZ_TWC_FOLDERS_MAX. Nothing of it is written in the folder: a
 * seed-only restore tries every k (watchtower.md 2.4.2). -1 when k is out
 * of range. */
#define GZ_TWC_FOLDERS_MAX 64u
int gz_twc_folder_id(const uint8_t root[32], uint32_t k, uint8_t folder_id[32]);

/* A folder's key in the place of a tower's: 0x00 ‖ folder_id (the spec's
 * copy_folder_key). No compressed key starts with 0x00, so no folder key is
 * ever a tower's. */
void gz_twc_folder_key(const uint8_t folder_id[32], uint8_t key[GZ_TW_TOWER_KEY_LEN]);

/* The copy item of one revoked state. */
typedef struct gz_twc_copy {
    gz_twm_bk bk;                  /* the backup blob's fields (2.4) */
    const uint8_t *pen;            /* the state's penalty-file entry, gz_chpf_encode's bytes ... */
    size_t pen_len;                /* ... at most GZ_CHPF_MAX_ENTRY */
} gz_twc_copy;

/* An item carries at most this many record entries: the newest the folder
 * has not acknowledged, its own (highest) last. */
#define GZ_TWC_COPY_ENTRIES 8u

/* A seed-only restore reads a channel's items by counter from i = 0 and
 * stops once this many in a row are missing (watchtower.md 2.4.2). An entry
 * k is lost from a folder only when items k to k + GZ_TWC_COPY_ENTRIES - 1
 * are all missing, so the cap above must stay at least this stopping point
 * (D-sl2b7-6): chan.c checks it at compile time. */
#define GZ_TWC_ITEM_GAP 8u

/* Every item's plaintext is this size, whatever was in flight (D-sl2b7-3,
 * [OPTIONS]): the fullest state's item with GZ_TWC_COPY_ENTRIES entries,
 * the penalty-file entry bounded through gz_ch_state_blob_size, rounded up
 * to a multiple of 1,024 (15,360 bytes under the ladder profile). */
size_t gz_twc_copy_size(void);

/* Bytes (big-endian): version (u8, 1) ‖ ref (8) ‖ factory_id (32) ‖ channel
 * (u32) ‖ fixed_len (u16, = 150) ‖ fixed ‖ n (u32, at most
 * GZ_TWC_COPY_ENTRIES) ‖ n × (number (u64) ‖ secret (32)) ‖ highest (u64) ‖
 * pen_len (u32) ‖ the penalty-file entry ‖ zero bytes to gz_twc_copy_size().
 * -1 when an item would not fit, or as the decoder refuses. */
int gz_twc_copy_encode(const gz_twc_copy *c, uint8_t *out, size_t cap, size_t *len);
/* Strict: exactly gz_twc_copy_size() bytes; the version; the fixed fields as gz_twc_fixed_decode (into *rec)
 * and the ref and channel theirs; entries strictly ascending, none above
 * highest; the penalty-file entry decodes (into *pe) and is the entry of
 * highest on the record's channel output; the padding. out->bk.e points
 * into entries (cap of them), out->bk.fixed and out->pen into pt. */
int gz_twc_copy_decode(const uint8_t *pt, size_t len, gz_twc_copy *out, gz_twm_secret_entry *entries, size_t cap,
                       gz_che_record_t *rec, gz_chpf_entry_t *pe);

/* Sealed with the zero nonce under
 *   key_i     = TH("gazpacho/folder-copy-key",     backup_root ‖ folder_key ‖ ref ‖ u64(i))
 *   locator_i = TH("gazpacho/folder-copy-locator", backup_root ‖ folder_key ‖ ref ‖ u64(i))[0..16]
 * i the channel's backup counter (2.4), which is the state's commitment
 * number: seal refuses an item whose highest is not i. *blob is malloc'd. */
void gz_twc_copy_locator(const uint8_t root[32], const uint8_t folder_id[32], const uint8_t ref[8], uint64_t i,
                         uint8_t loc[GZ_TW_LOCATOR_LEN]);
int gz_twc_copy_seal(const uint8_t root[32], const uint8_t folder_id[32], uint64_t i, const gz_twc_copy *c,
                     uint8_t **blob, size_t *len, uint8_t loc[GZ_TW_LOCATOR_LEN]);
/* Opens and decodes (as gz_twc_copy_decode) an item read under locator_i of
 * channel ref; -1 when it does not authenticate or decode, its ref is
 * not `ref`, or its highest is not i (rev327a R1-M1). *pt is malloc'd and holds what out points into. */
int gz_twc_copy_open(const uint8_t root[32], const uint8_t folder_id[32], const uint8_t ref[8], uint64_t i,
                     const uint8_t *blob, size_t len, gz_twc_copy *out, gz_twm_secret_entry *entries, size_t cap,
                     gz_che_record_t *rec, gz_chpf_entry_t *pe, uint8_t **pt);

/* What a folder copy read back holds for channel ref, for gz_chc_ack
 * (SL2-D2; watchtower.md 2.4.2's counting rule):
 *   fbs    the folder's factory blobs read back for j = 0 .. n_fb - 1, in
 *          order, each as gz_twm_fb_open decoded it; a j read as missing
 *          is all zero (status 0)
 *   items  the copy items read back for ref, item_i[k] the counter
 *          items[k] was read under, which must be its highest: a seed-only
 *          restore reads by counter, so an item elsewhere is not restorable
 * The payouts are those of the lowest j whose blob is live and lists ref,
 * and only when every lower j was read back as a blob or a tombstone (2.4.1:
 * a seed-only restore stops at a gap, so a blob above one is not
 * restorable): has_payouts and payouts_hash (SHA-256 of its held bytes,
 * set even when they do not decode, which no wallet's hash matches),
 * has_leaf and leaf_txid (the leaf transaction's, read by
 * gz_xe_held_decode: a record that does not decode gives no leaf). Then
 * record_n (the union of the items' entries) and penalty_n (the items'
 * penalty-file entries), each ascending without repeats, in the caller's
 * arrays of rcap and pcap. The copy's own state (off_device, synced,
 * failed) is the caller's and is left 0. -1 when an item is of another ref
 * or was read under a counter other than its highest, or an array is short. */
int gz_twc_tally(const uint8_t ref[8], const gz_twm_fb *fbs, size_t n_fb, const gz_twc_copy *items,
                 const uint64_t *item_i, size_t n_items, uint64_t *record_n, size_t rcap, uint64_t *penalty_n, size_t pcap, gz_chc_copy_t *out);

#ifdef __cplusplus
}
#endif

#endif
