/* The channel port: what the composite's channel part (core/node/chanpart.c;
 * docs/SLICE-2-PLAN.md SL2-E1a) needs from the program's signer. Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * The core holds no key: every channel signature, nonce and per-commitment
 * secret comes from the signer (signer/: gazpacho/signer_channel.h) behind
 * this port, which binds one channel at a time to the engine's own signer
 * port (gz_che_signer_t). The program passes a gz_chan_port_t as
 * gz_node_config_t.chan; NULL: no channel part. */
#ifndef GAZPACHO_CHAN_PORT_H
#define GAZPACHO_CHAN_PORT_H

#include <stddef.h>
#include <stdint.h>

#include "gazpacho/channel_engine.h"
#include "gazpacho/payment.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t scope[32];               /* the factory's lobby id */
    uint32_t key_epoch, key_index;   /* the slot's pair: contribution at key_index, factory at key_index + 1 */
    uint32_t c;                      /* the channel index (keys.md 12.2) */
    uint8_t other_factory[33];       /* the other side's factory key */
    const uint8_t *kickoff;          /* the held tree's leaf kickoff and leaf transaction, unsigned */
    size_t kickoff_len;
    const uint8_t *leaf;
    size_t leaf_len;
    uint64_t own_completed;          /* from the journal: GZ_CHE_NONE when nothing yet */
    uint64_t other_signed;
    uint8_t other_txid[32];
    const uint8_t *payout;           /* the member's: the factory's payout_script (CH-OP-1) */
    size_t payout_len;
    /* The host's: the participant position (1 to n) of the member whose
     * channel this is, from its channel_index record (field 16; TH-4); 0
     * when no reservation names it (the signer then binds nothing through
     * a tree hold). A member's is 0: its own leaf is the hold's. */
    uint32_t member;
    /* signer-process.md 5.10 P-5 (A5), after a restart: the last states of
     * the journal, NULL when nothing yet, which the signer proves before it
     * takes a balance from them (gz_sg_ch_bind_t) */
    const gz_ch_state_t *own_state, *other_state, *prev_state;
    const uint8_t *own_sig, *prev_txid;
    const gz_ch_paid_t *paid, *prev_paid;
    uint32_t n_paid, n_prev_paid;
} gz_chan_bind_t;

/* SL2-B9 B9b, TH-3 (docs/notes/d2-open.md 7): what the node hands the
 * signer for its tree hold of one creation round. The round's inputs,
 * never a tree: the saved round_propose, the scope's outer and frozen
 * current terms records as stored with their signatures, the round_id its
 * party signed (the journal's word until S1-9b, [MILESTONE-ONLY] MT-69)
 * and, on a member, the receive index of its record-64 payout script. */
typedef struct {
    uint8_t scope[32];               /* the lobby id */
    uint32_t key_epoch, key_index;   /* the slot's pair, as gz_chan_bind_t's */
    const uint8_t *propose;          /* header, records, record 240 */
    size_t propose_len;
    const uint8_t *outer, *outer_sig;     /* outer_sig: 64 bytes */
    size_t outer_len;
    const uint8_t *current, *current_sig; /* current_sig: 64 bytes */
    size_t current_len;
    const uint8_t *signed_round_id;  /* 32 */
    uint32_t payout_index;           /* a member's; a host's 0 */
} gz_chan_hold_t;

typedef struct {
    void *ctx;
    /* This side's keys for a channel: its factory key for the slot
     * (scope, epoch, index) and its basepoints for channel index c; on a
     * member also its CH-16 receive key K and its payout script. Binds
     * nothing. 0 on success. */
    int (*keys)(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c, uint8_t factory[33],
                gz_ch_basepoints_t *bp, uint8_t member_K[33], uint8_t payout[34]);
    /* Bind a channel (gz_sg_ch_bind): `signer` receives the engine's port,
     * its ctx the binding; `funding_txid` and `amount` what the signer
     * derived (CN-1, CN-3a). 0 on success; the signer's refusal otherwise
     * (an INTERIM tree among them: fail closed). */
    int (*bind)(void *ctx, const gz_chan_bind_t *b, gz_che_signer_t *signer, uint8_t funding_txid[32],
                uint64_t *amount);
    /* Forget a binding (its secret nonces erased). */
    void (*unbind)(void *ctx, gz_che_signer_t *signer);
    /* B9-4 (docs/notes/d2-open.md 4.1; D-lobbykeys-4 (b)): tell the
     * signer that channel index c of `epoch` is reserved for the slot
     * (scope, epoch, index) (gz_sg_ch_index). The node calls it at every
     * start for every channel_index reservation not ended by Dead and every
     * channel_open, and before it derives or asks any key of a new c. The
     * signer refuses a c recorded for another scope. 0 on success; any
     * refusal stops that channel's operation (chan-index-refused) and
     * nothing of c is derived. */
    int (*index)(void *ctx, const uint8_t scope[32], uint32_t epoch, uint32_t index, uint32_t c);
    /* SL2-B9 B9b, TH-3 (docs/notes/d2-open.md 7; gz_sg_tree_hold): have
     * the signer build its own tree hold of the round `h` names. The node
     * calls it at R3, before a member's first partial signature, and at
     * every start for every round holding a channel_index reservation not
     * ended by Dead, before any bind. 0 held; any refusal leaves no hold
     * for the scope (no bind through it). NULL: every hold is refused. */
    int (*hold)(void *ctx, const gz_chan_hold_t *h);
    /* The node key (SL2-E2b; docs/notes/keys.md 12.1): the member's per
     * channel index c, or the host's long-term key. All three NULL: no
     * payments run over the channels (the payment part stays off). 0 on
     * success.
     * `scope` is the channel's lobby: the signer derives a member's per-c
     * key only for a c recorded for that scope (B9-4, d2-open.md 4.1).
     *   node_id     its public key, the one invoices and onions name;
     *   onion_ecdh  BOLT 4's shared secret with an onion's ephemeral key;
     *   invoice     the member's invoice for `inv` on channel c, signed (the
     *               signer refuses one outside the key's row), as a
     *               NUL-terminated string. */
    int (*node_id)(void *ctx, const uint8_t scope[32], uint32_t c, uint8_t id[33]);
    int (*onion_ecdh)(void *ctx, const uint8_t scope[32], uint32_t c, const uint8_t point[33], uint8_t ss[32]);
    int (*invoice)(void *ctx, const uint8_t scope[32], uint32_t c, const gz_pay_invoice_t *inv, char *out, size_t cap);
    /* payment.md PM-4's first two checks (D-payonce-3): the invoice string `s` read into `inv`, once its signature
     * verifies under the payee key it names or gives. 0; -1 it does not read, or is not signed; -2 another
     * network's. NULL: no invoice string is taken. */
    int (*read_invoice)(void *ctx, const char *s, gz_pay_invoice_t *inv);
} gz_chan_port_t;

#ifdef __cplusplus
}
#endif

#endif
