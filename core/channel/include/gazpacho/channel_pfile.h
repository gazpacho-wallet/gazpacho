/* The penalty file's entries and the locked watcher's claims
 * (spec/storage-encryption.md 8.7, 8.7.4, 8.7.6; spec/exit.md 5.6;
 * docs/SLICE-2-PLAN.md SL2-D1). Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers.
 *
 * The member's penalty file `watch.gzp` holds one entry per revoked host
 * commitment: every penalty of it, fully signed, every rung of its ladders
 * (10.3a). The
 * locked program reads it with the bundle key alone, so the locked watcher
 * answers an old state without the journal and without any key that signs.
 * This header is the entry's payload: a TLV stream, decoded strictly. The
 * framing, sealing and the store record's count are the program's
 * (program/pfile.c).
 *
 * The locked watcher writes what it saw and did as claims (`watch.gzl`).
 * Anyone holding the bundle key can forge them (8.7.4 rule 6; UX-D3): a
 * claim written while locked is shown as fact only once the chain shows it
 * (`gz_chpf_claim_fact`), and until then as "reported while locked, not yet
 * checked".
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_PFILE_H
#define GAZPACHO_CHANNEL_PFILE_H

#include "gazpacho/channel.h"

#ifdef __cplusplus
extern "C" {
#endif

/* One entry's payload at most: the fixed fields and GZ_CH_MAX_PENALTY
 * penalties of GZ_CH_PENALTY_RAW bytes each, with their TLV headers. */
#define GZ_CHPF_MAX_ENTRY (128u + GZ_CH_MAX_PENALTY * (8u + 104u + GZ_CH_PENALTY_RAW))

typedef enum {
    GZ_CHPF_OK = 0,
    GZ_CHPF_E_ARG,     /* bad arguments, or an entry that is not one commitment's penalties */
    GZ_CHPF_E_SPACE,   /* the output buffer is too small */
    GZ_CHPF_E_FORMAT,  /* not a well-formed entry, or a penalty whose bytes are not the one it names */
    GZ_CHPF_E_FAMILY   /* spec/safety-rule.md 3b: the register this build compiled does not admit AX-1, the penalties */
} gz_chpf_err_t;

typedef struct {
    uint8_t journal_file_id[16];   /* type 2: the journal that recorded the revocation */
    uint64_t journal_offset;       /* type 4: that batch's sync-mark offset (6.3 step 3) */
    uint8_t funding_txid[32];      /* type 6: the channel output (the leaf transaction's ... */
    uint32_t funding_vout;         /*         ... output) */
    uint64_t n;                    /* type 8: the host's revoked commitment number */
    uint8_t trigger[32];           /* type 10: that commitment's txid */
    uint32_t n_pen;                /* type 11: how many; then type 12 once per penalty, in the engine's order */
    gz_ch_penalty_signed_t pen[GZ_CH_MAX_PENALTY];
} gz_chpf_entry_t;

/* The entry as bytes. Checks what gz_chw_add checks (target 0 first, one
 * to_local, targets 0 and 1 spending the trigger) and that each penalty's
 * bytes are the penalty it names (gz_chpf_penalty_check). */
gz_chpf_err_t gz_chpf_encode(const gz_chpf_entry_t *e, uint8_t *out, size_t cap, size_t *len);
/* Strict: every type once and in order (12 repeated), no unknown type, no
 * trailing byte, every check of gz_chpf_encode. On a refusal *e is zeroed. */
gz_chpf_err_t gz_chpf_decode(const uint8_t *b, size_t len, gz_chpf_entry_t *e);

/* GZ_CHPF_OK when p->raw is a well-formed segwit transaction with one input
 * spending (p->prev_txid, p->prev_vout), whose txid (the bytes without the
 * witness) is p->txid, paying p->out_value on its one output, with
 * in_value = out_value + fee. The witness (the signature) is not checked
 * here: the file's seal covers it (program/pfile.c), and the engine
 * verified each signature before S3 saved it (gz_ch_penalty_verify). */
gz_chpf_err_t gz_chpf_penalty_check(const gz_ch_penalty_signed_t *p);

/* The checks gz_chpf_encode and gz_chpf_decode make on an entry, for one read
 * some other way (the locked watcher's journal read on a version_mismatch,
 * program/lwatch.c): one commitment's ladders (gz_ch_ladders_ok, 10.3a),
 * target 0 first, targets 0 and 1 spending the trigger, and every rung
 * passing gz_chpf_penalty_check. GZ_CHPF_E_ARG or GZ_CHPF_E_FORMAT
 * otherwise. */
gz_chpf_err_t gz_chpf_entry_check(const gz_chpf_entry_t *e);

/* ---- the locked watcher's claims (watch.gzl) ---- */

enum {
    GZ_CHPF_CLAIM_BREACH = 1,   /* a revoked host commitment spent the channel output; its penalties sent */
    GZ_CHPF_CLAIM_SECOND = 2    /* a revoked commitment's payment output went to the second stage; its penalty sent */
};

#define GZ_CHPF_CLAIM_LEN 117u

typedef struct {
    uint8_t kind;                  /* GZ_CHPF_CLAIM_* */
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint64_t n;                    /* the revoked commitment's number */
    uint8_t spender[32];           /* what spent the watched output */
    uint8_t penalty_txid[32];      /* the penalty the watcher says it sent */
    uint32_t height;               /* the tip it saw, 0 unknown */
    uint32_t written_while_locked; /* 1: written by the locked watcher (never 0 in watch.gzl) */
} gz_chpf_claim_t;

void gz_chpf_claim_encode(const gz_chpf_claim_t *c, uint8_t out[GZ_CHPF_CLAIM_LEN]);
gz_chpf_err_t gz_chpf_claim_decode(const uint8_t *b, size_t len, gz_chpf_claim_t *c);

/* What the chain shows for a claim's penalty, as the unlocked node's chain
 * view gives it: the transaction `txid` seen spending (prev_txid,
 * prev_vout), with `confirmations`. */
typedef struct {
    uint8_t txid[32];
    uint8_t prev_txid[32];
    uint32_t prev_vout;
    uint32_t confirmations;
} gz_chpf_seen_t;

/* 1 when the claim may be shown as fact: the claimed penalty is a penalty
 * of the entry for that commitment (`e`, from the penalty file the unlocked
 * node rebuilt from its journal, never from the claim) and the chain shows
 * it, or another rung of its ladder in `e` (10.3a), confirmed, spending the
 * output that penalty spends. 0 otherwise: the claim stays "reported while
 * locked, not yet checked". */
int gz_chpf_claim_fact(const gz_chpf_claim_t *c, const gz_chpf_entry_t *e, const gz_chpf_seen_t *seen);

#ifdef __cplusplus
}
#endif

#endif
