/* The host's own latest commitment of one channel, signed and ready to
 * publish, and the commitments of the member's it may meet instead, all from
 * the channel's saved state (docs/design-2026-12/HOST-RECOVERY.md sections 2
 * and 3; spec/exit.md H19; safety-rule.md H22; channel.md 4). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * It signs nothing: the commitment's one signature is the channel output's
 * aggregated one, completed when the member's part arrived and kept in the
 * saved state (own_sig). It is rebuilt here from own_state, compared with the
 * txid recorded then, and its signature verified, before a byte is handed on.
 * It decides nothing either: whether and when to publish is the recovery
 * engine's (gazpacho/exit_hostrec.h, whose gz_xhr_chan_t has these fields
 * under the same names).
 *
 * [MILESTONE-ONLY] MT-86: test builds alone call this file
 * (core/node/chanpart.c). Real 1.0: HOST-RECOVERY.md section 5, the solo
 * switch.
 *
 * Pure core: strict C11, no allocation, no I/O. */
#ifndef GAZPACHO_CHANNEL_HOSTPUB_H
#define GAZPACHO_CHANNEL_HOSTPUB_H

#include "gazpacho/channel_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_CHHP_MAX_TX 4096u
/* the latest, the one before it, the first version taken back and every later one the engine keeps */
/* (right after a take-back the latest and the one before it are one transaction, told twice: once as the
 * member's to publish and once as revoked; a reader takes the first, as gz_xhr_where does) */
#define GZ_CHHP_MAX_THEIRS (3u + GZ_CHE_MAX_HELD_MORE)

typedef enum {
    GZ_CHHP_OK = 0,
    GZ_CHHP_E_ARG,                   /* NULL, or not the host's side */
    GZ_CHHP_E_NONE,                  /* no completed commitment yet */
    GZ_CHHP_E_STATE,                 /* the saved state does not rebuild the commitment recorded with it */
    GZ_CHHP_E_SIG                    /* its signature does not verify under the channel output's key */
} gz_chhp_err_t;

typedef struct {
    uint8_t txid[32];
    uint8_t revoked;                 /* its secret came back: publishing it is the member's cheating */
    uint32_t vout;                   /* the host's to_remote on it */
    uint64_t value;
    uint32_t n_payments;             /* payment outputs on it (HOST-RECOVERY.md R7a, R7b, R8) */
} gz_chhp_theirs_t;

typedef struct {
    uint8_t present, stopped, behind;
    uint64_t own_n;
    uint64_t secrets_below;          /* no commitment below this may ever be published */
    uint8_t own_txid[32];
    size_t len;
    uint8_t tx[GZ_CHHP_MAX_TX];      /* signed */
    uint32_t local_vout, local_delay;   /* the host's delayed output (W) */
    uint64_t local_value;
    uint64_t balance;                /* the member's balance on it */
    uint32_t n_payments;             /* payment outputs on it (HOST-RECOVERY.md R5, R6: part 4) */
    uint32_t n_theirs;
    gz_chhp_theirs_t theirs[GZ_CHHP_MAX_THEIRS];
} gz_chhp_t;

typedef struct {                     /* work space (large; no static storage) */
    gz_ch_commit_t c;
    gz_ch_tx_t tx;
} gz_chhp_scratch_t;

/* `script`: the channel output's, as the held tree has it (not the saved
 * state's word). `guard_n`: the latest own commitment the host's guard knows (gz_pay_guard_t's
 * own_n of this channel, H22), or GZ_CHE_NONE. A saved state older than the
 * guard's comes back with own_n below secrets_below: the engine refuses it.
 * On an error `out` is zeroed but for the member's commitments, which are
 * still filled when they can be: what the member published must be known
 * whatever became of the host's own state. */
gz_chhp_err_t gz_chhp_read(const gz_che_t *e, const uint8_t script[34], uint64_t guard_n, gz_chhp_t *out,
                           gz_chhp_scratch_t *sc);

#ifdef __cplusplus
}
#endif
#endif
