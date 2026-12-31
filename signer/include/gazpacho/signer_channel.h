/* The signer's channel keys and secrets (spec/channel.md 3.1 to 3.3,
 * spec/exit.md CH-18 and CH-OP-3, docs/notes/keys.md 12; SL2-B2).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Every key is derived from the seed, hardened at every step, in the
 * signer's current restore epoch only, and wiped before the call returns;
 * only public keys and per-commitment points leave the signer, with one
 * exception, the host's random per-commitment secret, which the host's own
 * journal keeps (CH-OP-3). No operation here signs: the HTLC signatures,
 * nonces and completion come with the update protocol (SL2-B3, SL2-B4a1),
 * where the journal fixes one commitment per number (CN-13).
 *
 *   m/254315617'/net'/4'/epoch'/c'/0'  member delayed_payment_basepoint
 *                                 /1'  member htlc_basepoint
 *                                 /2'  member anchor key A_m
 *                                 /3'  member per-commitment base (pcs_seed's input; never returned)
 *   m/254315617'/net'/5'/epoch'/c'     member revocation_basepoint (CH-18's own family)
 *   m/254315617'/net'/6'/epoch'/c'/0'..3'  host delayed, htlc, anchor A_h, payment basepoint
 *   m/254315617'/net'/7'/epoch'/c'     host revocation_basepoint
 *
 * The C12 exceptions of keys.md 12.2 (an earlier epoch's branch 5' for a
 * penalty, and the sweep of a confirmed commitment after a restore) are not
 * here: every operation refuses any epoch but the current one, and refuses
 * while frozen. They come with the penalties (SL2-B6) and the restore
 * (SL2-B8). */
#ifndef GAZPACHO_SIGNER_CHANNEL_H
#define GAZPACHO_SIGNER_CHANNEL_H

#include "gazpacho/channel.h"
#include "gazpacho/signer.h"
#include "superscalar/bolt11.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The largest commitment number: BOLT 3's index space, 2^48 - 1. */
#define GZ_SG_CH_MAX_N 0xFFFFFFFFFFFFull

/* ---- SL2-B9 piece B9-4: the channel-index register ----
 * (docs/notes/d2-open.md 4.1, "The signer is told, and refuses a second
 * scope"; D-lobbykeys-4 (b); docs/notes/lobby-keys-check.md 6 P-1). Built on
 * tentative owner decisions (2026-12-07); to be compared with the owner's
 * final answers.
 *
 * The node records (scope, epoch, role, c) here at every start, for every
 * channel_index reservation and channel_open record of the journal, and
 * when each new reservation enters a batch, before any key of c is
 * derived. The epoch and the role are this signer's own. The journal
 * record is the guard; this is defence in depth: a per-c key (basepoints,
 * the member's per-commitment points, node key, onion ECDH, invoice, a
 * bind) is derived only for a c recorded here, and a bind only for a c
 * recorded for the bind's own scope.
 *   - a live signer, `slot`, c in range                        GZ_SG_E_ARG
 *   - not frozen, the slot's epoch the current one             GZ_SG_E_EPOCH
 *   - a held slot equal to `slot`                              GZ_SG_E_SLOT
 *   - c not recorded for another scope (one c, one scope, in
 *     the epoch and role: never two)                           GZ_SG_E_INDEX
 *   - room (GZ_SG_CH_INDEX_MAX)                                GZ_SG_E_SLOT
 * Recording the same (scope, c) again is a success and changes nothing. */
#define GZ_SG_CH_INDEX_MAX 1024u
gz_sg_err_t gz_sg_ch_index(gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t c);

/* This signer's basepoints for its channel index `c` (1 to 2^31 - 1, keys.md
 * 12.2) in the current epoch, as compressed public keys: on a member the
 * revocation (5'), delayed (/0'), HTLC (/1') and anchor (/2') keys, with
 * `payment` zeroed (the member's output is its CH-16 key, not a basepoint);
 * on a host the same from 7' and 6', and its static payment basepoint (/3').
 *   - a live signer, `scope`, `out`, c in range                GZ_SG_E_ARG
 *   - not frozen (C12, R3)                                     GZ_SG_E_EPOCH
 *   - c recorded by gz_sg_ch_index for `scope`, the caller's
 *     lobby (B9-4, d2-open.md 4.1)                             GZ_SG_E_INDEX
 *   - the seed source has a seed                               GZ_SG_E_NO_SEED
 *   - an invalid child anywhere on the paths (BIP 32's rare
 *     case): refused, never skipped to another key             GZ_SG_E_INTERNAL */
gz_sg_err_t gz_sg_ch_basepoints(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, gz_ch_basepoints_t *out);

/* The member's per-commitment point n (0 to GZ_SG_CH_MAX_N) of its channel
 * `c` funded by (funding_txid, vout): BOLT 3's shachain secret at index
 * 2^48 - 1 - n from
 *   pcs_seed = TH("gazpacho/chan-pcs", s3 || funding_txid || u32le(vout)),
 * s3 the secret key at 4'/epoch'/c'/3' (keys.md 12.3), times G. The seed and
 * the secret are wiped; only the point leaves. Member only  GZ_SG_E_KIND. */
gz_sg_err_t gz_sg_ch_member_point(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const uint8_t funding_txid[32],
                                  uint32_t vout, uint64_t n, uint8_t point[33]);

/* The host's next per-commitment secret, random (CH-OP-3): 32 bytes from the
 * random port (GZ_RANDOM_SECRET), drawn again in BIP 340's rare invalid case,
 * and its point. The host journals the secret (`local_secret`) before it
 * sends the point. Host only                                  GZ_SG_E_KIND. */
gz_sg_err_t gz_sg_ch_host_secret(gz_signer_t *sg, uint8_t secret[32], uint8_t point[33]);

/* CH-23 and 3.3: GZ_SG_OK when `secret` is a valid scalar whose point is
 * `point` (the host's per-commitment point the member holds for that
 * number); GZ_SG_E_SECRET otherwise. Either role. */
gz_sg_err_t gz_sg_ch_check_secret(gz_signer_t *sg, const uint8_t point[33], const uint8_t secret[32]);


/* ---- SL2-B3: the commitments' MuSig2 signatures (3.4, CN-7 to CN-10, CH-1) ----
 *
 * A channel is bound once per start to the signer's own copy of the leaf's
 * end of its held tree; every later operation names it by handle. The
 * signer derives the channel outpoint itself (CN-1, CN-3a) and signs, under
 * the MuSig2(host factory key, member factory key) key, no spend of any
 * other outpoint, in particular not of the leaf kickoff's output into the
 * leaf transaction, which carries the same key (CH-1, D2B-18).
 *
 * Nonces (CN-7, CN-10): every secret nonce is drawn as signing-round.md 8
 * forms one, session_id32 = TH("gazpacho/session-id", s || u64be(incarnation)
 * || u64be(counter)) with s 32 secret-tagged bytes from the random port, and
 * extra_input32 = TH("gazpacho/chan-nonce", funding_txid || u64be(n) || side)
 * (side 0 the host's commitment, 1 the member's). It lives in this signer's
 * memory only, signs once and is erased; nothing here derives, stores or
 * returns one, so a restart or a rolled-back journal can never bring one
 * back. */

typedef uint32_t gz_sg_ch_t;                 /* a bound channel's handle; 0 is none */
#define GZ_SG_CH_MAX 16u                     /* channels bound at once */
#define GZ_SG_CH_NONE 0xFFFFFFFFFFFFFFFFull  /* no number yet */
#define GZ_SG_CH_PSIG_LEN 98u                /* partial_signature_with_nonce: psig(32) || pubnonce(66) */

typedef struct {
    uint32_t c;                      /* the channel index of B2's keys (1 to 2^31 - 1) */
    uint8_t other_factory[33];       /* the other side's factory key, from the tree */
    /* The unsigned leaf kickoff and leaf transaction of the held tree. The
     * leaf must spend an output of the kickoff and both that output and the
     * leaf's output 0 must be exactly BIP 86 of KeyAgg(host, member) in
     * signer order (CN-2, CN-3a): the funding outpoint is the leaf's output
     * 0. An INTERIM tree, whose outputs carry the host's timeout leaf, is
     * refused (fail closed: CN-3's zero-balance channel is not signed).
     * A solo-tree factory (solo-3; channel.md CN-1a), whose hold names
     * record 54 = 1: no kickoff (NULL); `leaf` is the member's last tree
     * transaction, and the funding outpoint is its channel output there, at
     * the index and of the amount the hold has (c). */
    const uint8_t *kickoff;
    size_t kickoff_len;
    const uint8_t *leaf;
    size_t leaf_len;
    uint64_t incarnation;            /* the node's saved count of starts (signing-round.md 8) */
    /* From the journal, after a restart (GZ_SG_CH_NONE when nothing yet):
     * the highest own commitment completed (S5, S2) and the highest commitment
     * of the other side signed, with its txid (S1). */
    uint64_t own_completed;
    uint64_t other_signed;
    uint8_t other_txid[32];
    /* The member's: the factory's payout_script (CH-OP-1), the only output
     * a penalty pays (CH-17). Supplied by the program, as the tree's bytes
     * are, until the signer reads it from the held set's terms. */
    const uint8_t *payout_script;
    size_t payout_len;
    /* The host's: the participant position (1 to n) of the member whose
     * channel this is, as its channel_index record names it (TH-4). A
     * member signer binds only its own leaf of the hold and ignores it. */
    uint32_t member;
    /* A5 (signer-process.md 5.10 P-5, 11.2 A5), from the journal after a
     * restart, NULL when nothing yet: the state of commitment own_completed
     * with its completed signature (64 bytes), the state of the other
     * side's other_signed, the host's own record of other_signed - 1 (for a
     * rollback, 7.4), and the payments fulfilled between them, with their secrets. None is
     * taken at its word: see gz_sg_ch_bind. [MILESTONE-ONLY] MT-85:
     * until piece A4 keeps them in the signer's own sealed file. */
    const gz_ch_state_t *own_state;
    const uint8_t *own_sig;
    const gz_ch_state_t *other_state;
    const gz_ch_state_t *prev_state;
    const uint8_t *prev_txid;
    const gz_ch_paid_t *paid;        /* fulfilled in one of own_state and other_state only */
    uint32_t n_paid;
    const gz_ch_paid_t *prev_paid;   /* ... in one of own_state and prev_state only */
    uint32_t n_prev_paid;
} gz_sg_ch_bind_t;

/* Bind a channel of the held slot `slot`.
 *   - a live signer, the current epoch not frozen, a held slot   GZ_SG_E_ARG, GZ_SG_E_EPOCH, GZ_SG_E_SLOT
 *   - c recorded by gz_sg_ch_index for this slot's scope (B9-4)  GZ_SG_E_INDEX
 *   - c not bound to any live channel, of any lobby (G35)         GZ_SG_E_SLOT
 *   - a kickoff when the scope's hold is a solo factory's, none
 *     when it is not (solo-3)                                     GZ_SG_E_ARG
 *   - both transactions parse, the leaf spends the kickoff, both outputs are
 *     the 2-of-2 key built here from this slot's own factory key  GZ_SG_E_OUTPOINT
 *   - a solo factory (channel.md CN-1a): `leaf` parses; its txid is the
 *     last tree transaction of the hold's member (as TH-4 below) GZ_SG_E_HOLD;
 *     its output at the hold's index is the 2-of-2 key built here, of the
 *     hold's amount                                               GZ_SG_E_OUTPOINT
 *   - TH-4 (docs/notes/d2-open.md 7): a tree hold for the scope
 *     (gz_sg_tree_hold), the kickoff and leaf txids a kickoff -> leaf
 *     pair of it, on a member its own leaf, on the host the leaf of the
 *     member `b->member` names, and `other_factory` the hold's key for
 *     that other side. With no hold there is no bind, whatever the role GZ_SG_E_HOLD
 *   - room; no channel bound on the same outpoint                 GZ_SG_E_SLOT
 *   - A5, CH-14: the amount above the payout reserve P(R) at the hold's
 *     tree fee rate                                               GZ_SG_E_HOLD
 *   - A5, after a restart: the state each number needs is there    GZ_SG_E_ARG
 *     the own state rebuilds to a commitment `own_sig` signs under the
 *     channel's 2-of-2 key (a signature only this signer completes), a
 *     member's with its own point for own_completed; the other side's
 *     rebuilds to other_txid and shows the balance that follows from the
 *     own state and the payments between them (`paid`); with no own
 *     commitment yet, only the other side's 0 as it opens         GZ_SG_E_KIND
 *     (a host's prev_state that fails the same is not kept, and
 *     gz_sg_ch_rollback is then refused); an own commitment completed
 *     with nothing signed for the other side                      GZ_SG_E_KIND
 *   - A5, a channel already bound in this life of the signer, also when it
 *     was unbound or its slot dropped since: the numbers this signer
 *     left it at, none included                                 GZ_SG_E_NUMBER
 *     and the very same last states                               GZ_SG_E_KIND
 *     It remembers GZ_SG_CH_INDEX_MAX outpoints and drops none; one
 *     more needs a restart of the signer                          GZ_SG_E_SLOT
 *   - a member's: the hold has its payout script, whose key is the only
 *     member_K signed for (CH-16)                                 GZ_SG_E_HOLD
 * `funding_txid` and `amount`, when not NULL, receive what was derived.
 * CN-1b (solo-3): the channel's member commitments carry nSequence 1 in a
 * solo factory and 0xFFFFFFFE otherwise, derived here from the hold's
 * record 54; every signing operation below refuses a state whose leaf form
 * gives another (GZ_SG_E_OUTPOINT), with nothing signed. */
gz_sg_err_t gz_sg_ch_bind(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_ch_bind_t *b, gz_sg_ch_t *handle,
                          uint8_t funding_txid[32], uint64_t *amount);
/* Forget a channel, erasing every secret nonce held for it. Its numbers and
 * digests of its last states stay until the signer ends (gz_sg_ch_bind, A5). */
void gz_sg_ch_unbind(gz_signer_t *sg, gz_sg_ch_t handle);

/* ---- SL2-B9 piece B9-3: the signer's tree hold for both roles ----
 * (docs/notes/d2-open.md 7, TH-1 to TH-6; C569 (b), register row 591;
 * safety-rule.md C1). Built on tentative owner decisions (2026-12-07); to
 * be compared with the owner's final answers.
 *
 * The node hands the round's inputs, never a tree. The node calls it at
 * R3, before its party's first partial signature, and at every start for
 * every round holding a channel_index reservation not ended by Dead
 * (TH-3), before any gz_sg_ch_bind of the scope. */
typedef struct {
    const uint8_t *propose;          /* the saved round_propose: header, records, record 240 */
    size_t propose_len;
    const uint8_t *outer;            /* the scope's outer terms record, as stored */
    size_t outer_len;
    const uint8_t *outer_sig;        /* 64: the host's signature on its digest */
    const uint8_t *current;          /* the frozen current terms record */
    size_t current_len;
    const uint8_t *current_sig;      /* 64 */
    /* 32: the round_id its party signed at R3, from the round_signed
     * record. [TENTATIVE] D-b93-1, [MILESTONE-ONLY] MT-69: until the signer makes the creation
     * round's partial signatures itself (signer-process.md S1-9b), this is
     * the node's journal word; then gz_sg_partial records it. */
    const uint8_t *signed_round_id;
    /* A member's: the wallet receive index its record-64 payout script was
     * taken at (its first ready's, B9-1). The signer derives the script
     * there itself and requires it at its own position. A host ignores it. */
    uint32_t payout_index;
} gz_sg_hold_in_t;

/* Hold the design-2 creation tree of `slot`'s scope, built here.
 *   - a live signer, every pointer                              GZ_SG_E_ARG
 *   - the current epoch, not frozen; a held slot                GZ_SG_E_EPOCH, GZ_SG_E_SLOT
 *   - TH-1: scope = the outer digest of `outer`, computed here, equal
 *     to the slot's; the host key taken from those terms; both terms
 *     signatures under it (terms.md 7); tree_design = 2; on a host, the
 *     terms name its own long-term key                           GZ_SG_E_HOLD
 *   - the proposal: a round_propose of that scope whose record-240
 *     signature verifies under that key; purpose 1 (TH-6); its terms
 *     digest the frozen record's                                 GZ_SG_E_HOLD
 *   - its round_id is `signed_round_id`                         GZ_SG_E_ROUND
 *   - record 64 passes gz_tree_d2_scripts (one key-path script per
 *     member, pairwise distinct), on a member its own the BIP 86
 *     receive script of its wallet at `payout_index`; and the
 *     proposal's round_id is the one its tree gives (signing-round.md
 *     3, gz_tree_d2_round_id over the signer's own build)        GZ_SG_E_HOLD
 *   - participant 0 is this host's factory key for the slot, or this
 *     member's factory key is exactly one participant's; record 64
 *     holds one payout script per member                         GZ_SG_E_HOLD
 *   - the tree and its payouts build by core/tree's rules, profile D2
 *     (gz_tree_build, gz_tree_d2_tree_check, gz_tree_payouts), one
 *     creation tier holding them all                             GZ_SG_E_HOLD
 *   - one hold per scope: a hold of another attempt is replaced only
 *     while no channel of the scope is bound; room                GZ_SG_E_SLOT
 * It keeps, from its own build: every tree txid, every payout txid, each
 * member's factory key and kickoff -> leaf pair, and on a member its own
 * position. A hold that fails to build leaves no hold (TH-3): any earlier
 * hold of the scope is forgotten, and while a channel of the scope is bound
 * only which attempt it was is kept, so nothing more binds through it and
 * no other attempt replaces it until that attempt's proposal is held again.
 * gz_sg_slot_drop forgets it. */
gz_sg_err_t gz_sg_tree_hold(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_hold_in_t *in);

/* CN-7: a verification nonce for this signer's own commitment n, sent in
 * advance. Drawing one again for the same n erases the earlier secret nonce
 * (its public nonce can then never complete anything). Refused for an n at or
 * below the highest own commitment completed (GZ_SG_E_NUMBER). */
gz_sg_err_t gz_sg_ch_vnonce(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t pubnonce[66]);
/* CN-9: erase every secret nonce held for the channel (a reconnection, a lock). */
gz_sg_err_t gz_sg_ch_drop_nonces(gz_signer_t *sg, gz_sg_ch_t handle);

/* What signing the other side's commitment gives. */
typedef struct {
    uint8_t psig[GZ_SG_CH_PSIG_LEN]; /* partial_signature_with_nonce (9.1) */
    uint8_t txid[32];                /* the commitment signed (S1, CN-13) */
    uint32_t n_htlc;                 /* its untrimmed payments, in output order */
    uint8_t htlc_txid[GZ_CH_MAX_HTLC][32];
    uint8_t htlc_sig[GZ_CH_MAX_HTLC][64];   /* BIP 340 under SIGHASH_ALL, the 0x01 implied (CN-12) */
} gz_sg_ch_signed_t;

/* CN-10: sign the other side's commitment `n` of state `st`, which this
 * signer builds itself (gz_ch_build_commitment, the other side's), under a
 * fresh signing nonce and the other side's verification nonce `their_vnonce`,
 * and every HTLC transaction of it with this signer's per-commitment HTLC
 * key (CN-12, CN-13). Refused, with no signature made:
 *   - st's funding outpoint or amount not the bound one (CH-1), or its
 *     leaf form not the factory's (CN-1b, solo-3)                 GZ_SG_E_OUTPOINT
 *   - st's basepoints of this signer's side not its own (B2)    GZ_SG_E_KIND
 *   - the member's, signing the host's commitment (SG-1,
 *     CLAIM-SAFETY 1.4): st's claim_delay is not the D of the
 *     host-signed terms this signer holds for the channel's
 *     factory (terms.md type 44; gz_sg_tree_hold), or a host
 *     HTLC-timeout of a payment to the member built with another
 *     nSequence                                                  GZ_SG_E_CLAIM
 *   - n below the highest signed, equal with another txid, or
 *     (A5) not the next one                                     GZ_SG_E_NUMBER
 *   - a state that does not build                               GZ_SG_E_ARG
 *   - A5, P-5 (signer-process.md 5.10), of a new n: a balance other than the
 *     one that follows from the last state signed on this side: less each
 *     payment the member offered since, more each of its own gone without
 *     its secret, more each of the host's gone with its secret (`paid`,
 *     n_paid entries, each for one payment and checked against its hash
 *     here; at most GZ_CH_MAX_HTLC, else GZ_SG_E_ARG); a changed
 *     basepoint, member_K or delay; commitment 0 with any balance
 *     or payment                                                GZ_SG_E_KIND
 *   - A5: a penalty_rate other than GZ_CH_PROTECT_RATE; a member's, a
 *     member_K other than its own payout script's key           GZ_SG_E_KIND
 *   - A5, CH-14 and C3: the balance and every pending payment together above
 *     the capacity (the output less P(R)), or, a member's, above
 *     UNPROTECTED_MAX (1% of it, at most 10,000 sat) and above the last
 *     state's on this side                                      GZ_SG_E_LIMIT
 * The caller journals `out` (S1) before sending it. */
gz_sg_err_t gz_sg_ch_sign_other(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                                const gz_ch_paid_t *paid, uint32_t n_paid, const uint8_t their_vnonce[66],
                                gz_sg_ch_signed_t *out);

/* CN-8: complete this signer's own commitment `n` of state `st` (built here)
 * at once: the other side's partial signature `their_psig` verified, this
 * signer's partial made with the verification nonce held for n, the two
 * combined and the result verified under the funding key, the secret nonce
 * erased, n recorded as completed. Refused (no nonce used, nothing changed):
 *   - CH-1 as above                                             GZ_SG_E_OUTPOINT
 *   - n at or below the highest completed, or (A5) not the next GZ_SG_E_NUMBER
 *   - A5: P-5 and the cap, as sign_other above, against this
 *     signer's own last completed state                         GZ_SG_E_KIND, GZ_SG_E_LIMIT
 *   - no verification nonce held for n                          GZ_SG_E_NONCE
 *   - the member's: st's pcp_member is not its point for n      GZ_SG_E_SECRET
 *   - their partial signature does not verify                   GZ_SG_E_PSIG
 * `sig` is the commitment's 64-byte key-path signature; `txid` its txid. */
gz_sg_err_t gz_sg_ch_complete(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                              const gz_ch_paid_t *paid, uint32_t n_paid, const uint8_t their_psig[GZ_SG_CH_PSIG_LEN],
                              uint8_t sig[64], uint8_t txid[32]);

/* 10.1, 10.3a (SL2-B6b, SL2-B6c): sign every penalty of the host's revoked
 * commitment of state `st` (its pcp_host the revoked number's point), with
 * the revocation private key of that number: BOLT 3's
 *   rb_secret x SHA256(rb || pcp) + secret x SHA256(pcp || rb),
 * rb this member's revocation basepoint (CH-18, current epoch). The signer
 * builds the penalties itself (gz_ch_penalties: the ladder profile's rungs,
 * their rates and locks fixed in code, no fee above half the swept value,
 * paying only the bound payout_script) and checks every signature before it
 * returns. Member only (GZ_SG_E_KIND). Refused:
 *   - first, the family AX-1 (GZ_AX_PENALTY) not admitted by the register
 *     compiled in (safety-rule.md 3b, RULE-SG:AX_REGISTERED)  GZ_SG_E_AX_FAMILY
 *   - CH-1 or the member's own basepoints, as sign_other   GZ_SG_E_OUTPOINT, GZ_SG_E_KIND
 *   - `secret` not the secret of st->pcp_host (CH-23)       GZ_SG_E_SECRET
 *   - no payout_script bound, a state that does not build,
 *     or one outside the ladder profile                     GZ_SG_E_ARG
 * `out` holds GZ_CH_MAX_PENALTY entries; `n` receives the count. */
gz_sg_err_t gz_sg_ch_penalties(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, const uint8_t secret[32],
                               gz_ch_penalty_signed_t *out, uint32_t *n);

/* ---- CE-4, SG-2 (CLAIM-SAFETY.md 5.1, 9.7; channel.md 5.5): the member's
 * claim ladder on the host's commitment. Built on tentative owner decisions
 * (2026-12-07); to be compared with the owner's final answers. ---- */
#define GZ_SG_CH_CLAIM_RAW 512u
typedef struct {
    uint8_t rung, n_rungs;
    uint32_t lock;                   /* its input's nSequence (BIP 68 blocks after the host's commitment) */
    uint64_t fee, vsize;
    uint8_t txid[32];
    uint16_t len;
    uint8_t raw[GZ_SG_CH_CLAIM_RAW]; /* with its witness: <sig> <secret> <leaf> <control block> */
} gz_sg_ch_claim_t;

/* Sign the claim ladder of payment `htlc` (its index in `st`), which the
 * host offered this member, on the host's commitment `n` of state `st`:
 * the signer builds the ladder itself (gz_ch_claim_ladder: every rung
 * version 3, the fees and locks fixed in code, paying only the bound
 * payout_script), checks it whole (gz_ch_claim_ladder_ok), signs each rung
 * with this member's HTLC key at st->pcp_host (BIP 340, SIGHASH_DEFAULT),
 * puts the secret in and checks every signature before it returns. A new
 * signing purpose of the channel's HTLC key, by rule RULE-SG:CLAIM_LADDER:
 * it signs only spends of a payment output this member may already spend
 * alone with the secret, to its own payout script. Member only
 * (GZ_SG_E_KIND). Refused, nothing signed:
 *   - first, the family AX-2 (GZ_AX_CLAIM) not admitted by the register
 *     compiled in (safety-rule.md 3b, RULE-SG:AX_REGISTERED)  GZ_SG_E_AX_FAMILY
 *   - CH-1 or the member's own basepoints, as sign_other   GZ_SG_E_OUTPOINT, GZ_SG_E_KIND
 *   - no payout_script bound                                GZ_SG_E_ARG
 *   - SG-2: st->claim_delay other than the held terms' D (SG-1); `n` and the
 *     commitment built from `st` not the host commitment this signer last
 *     signed (sign_other); `htlc` not a payment the host offered, or
 *     `secret` not its preimage; a ladder that does not build (a trimmed
 *     payment, one too small) or fails gz_ch_claim_ladder_ok  GZ_SG_E_CLAIM
 * `out` holds GZ_CH_CLAIM_MAX_RUNGS entries; `count` receives the rungs. */
gz_sg_err_t gz_sg_ch_claims(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n, uint32_t htlc,
                            const uint8_t secret[32], gz_sg_ch_claim_t *out, uint32_t *count);

/* RULE-SG:AX_REGISTERED (spec/safety-rule.md 3b, AX-R1; owner ruling 9): the
 * signer's admission of an automatic pre-signed spend family, by its label
 * (gazpacho/autospend.h). GZ_SG_OK only for a family the register compiled
 * into this signer holds with code behind it (GZ_AX_ST_IN_CODE);
 * GZ_SG_E_AX_FAMILY for any other label: unknown, 0, or a planned family
 * (backed, coin, cover, late, ...). gz_sg_ch_penalties and gz_sg_ch_claims
 * make this check first, with their own family; a caller handing a family on
 * (to a tower, the watcher, the journal) asks it first. It signs nothing and
 * adds no purpose: the purpose table (P-1) and its refusals are unchanged. */
gz_sg_err_t gz_sg_ax_admit(uint32_t label);

/* SL2-D3a, SL2-D3b (exit.md 6.1, 6.3, P-1; channel.md 4.4, 5.1): what the
 * member needs to leave alone on its own latest commitment. */
typedef struct {
    uint8_t child_sig[64];           /* the anchor-only child's, BIP 340, SIGHASH_DEFAULT */
    uint32_t n_htlc;                 /* the commitment's untrimmed payments, in output order */
    uint8_t has_sig[GZ_CH_MAX_HTLC]; /* 1: a payment the host offered whose preimage was given */
    uint8_t htlc_sig[GZ_CH_MAX_HTLC][64];   /* the member's signature on its HTLC-success, SIGHASH_ALL (0x01 implied) */
    uint8_t htlc_child_sig[GZ_CH_MAX_HTLC][64];   /* that HTLC-success's anchor-only child (5.3), as child_sig */
} gz_sg_ch_own_t;

/* For the member's own commitment `n` of state `st` (built here): the
 * signature of its anchor-only child (4.4: the member's keyed anchor, its
 * anchor basepoint under BIP 86) and, for each untrimmed payment the host
 * offered whose preimage is among pre[0 .. n_pre) (hashing to its
 * payment_hash), the member's signature on that payment's HTLC-success
 * transaction (5.1), by its per-commitment HTLC key, and of that
 * transaction's anchor-only child (5.3: its 330-sat anchor is the member's,
 * A_m under BIP 86). Nothing is signed for
 * a payment the member offered (its timeout is the host's to race) or one
 * whose preimage is not given. Member only (GZ_SG_E_KIND). Refused, with
 * no signature made:
 *   - CH-1 or the member's own basepoints, as sign_other  GZ_SG_E_OUTPOINT, GZ_SG_E_KIND
 *   - n not the latest commitment this signer completed  GZ_SG_E_NUMBER
 *     (an older one may be revoked: its children would only feed the
 *     host's penalty)
 *   - st's pcp_member not the member's point for n        GZ_SG_E_SECRET
 *   - a state that does not build                         GZ_SG_E_ARG
 * The HTLC-success transactions also need the host's signatures, which
 * the member holds from the host's commitment_signed (S2). */
gz_sg_err_t gz_sg_ch_sign_own(gz_signer_t *sg, gz_sg_ch_t handle, const gz_ch_state_t *st, uint64_t n,
                              const uint8_t (*pre)[32], uint32_t n_pre, gz_sg_ch_own_t *out);

/* 7.4 (SL2-B4b): the host forgets its signature of the member's commitment
 * `n`, which the member refused, so that it may sign n again without the
 * refused update; `prev_txid` is the member's commitment n - 1 it signed
 * before. Signing n again draws a new signing nonce as any signature does;
 * the member's verification nonce for n was never used (CN-8: a refused
 * commitment uses none). Host only (the member's CN-13 has no exception)
 *                                                              GZ_SG_E_KIND
 *   - n the latest signed, and above 0                          GZ_SG_E_NUMBER, GZ_SG_E_ARG
 *   - A5: `prev_txid` the n - 1 this signer kept, whose state is then the
 *     last one again; once per signature                        GZ_SG_E_NUMBER */
gz_sg_err_t gz_sg_ch_rollback(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t prev_txid[32]);

/* The member's per-commitment secret n for `revoke_and_ack` (B4a2): only
 * once its commitment n + 1 or a later one is completed, so a secret never
 * revokes the member's latest commitment (GZ_SG_E_NUMBER). Member only. */
gz_sg_err_t gz_sg_ch_member_secret(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t secret[32]);
/* The member's per-commitment point n of a bound channel. Member only. */
gz_sg_err_t gz_sg_ch_point(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, uint8_t point[33]);

/* ---- SL2-E2a: the node key (keys.md 12.1; payment.md PM-2, PM-6) ----
 *
 *   member: m/254315617'/net'/4'/epoch'/c'/4', the channel's node key: it
 *           signs the channel's invoices and decrypts its onions (the final
 *           hop's ECDH). It signs no transaction.
 *   host:   its long-term key (m/254315617'/net'/1'/k'), the onion's first
 *           hop; it signs no invoice.
 * The secret is derived per call and wiped before the call returns; only
 * the public key, the shared secret and the signed invoice leave. Every
 * call needs a live signer, `scope` (the caller's lobby), a channel index c
 * in range and the current epoch not frozen, as gz_sg_ch_basepoints; on a
 * member also c recorded by gz_sg_ch_index for `scope` (B9-4, d2-open.md
 * 4.1), else GZ_SG_E_INDEX. The host's key is long-term: c and `scope` only
 * name the channel. */

/* The node id the onion and the invoice name: the member's node key for
 * channel c, or the host's long-term key. */
gz_sg_err_t gz_sg_ch_node_id(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, uint8_t id[33]);

/* BOLT 4's shared secret with an onion's ephemeral key: SHA256 of the
 * compressed point k·`point` (libsecp256k1's default ECDH hash), k the node
 * key above. A point that does not parse         GZ_SG_E_ARG (ss zeroed). */
gz_sg_err_t gz_sg_ch_onion_ecdh(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const uint8_t point[33],
                                uint8_t ss[32]);

/* The member's invoice on channel c, signed by its node key with the
 * import's bolt11_encode, into `out` (NUL-terminated). Rule 27 (INVOICE):
 * signed only when it names no payee or this node key as payee, the
 * wallet's own network ("tbs" signet, "tb" both testnets, "bcrt" regtest),
 * an amount and a payment_secret; otherwise, or on a host, GZ_SG_E_KIND
 * (outside the key's row). `out` too short                 GZ_SG_E_ARG. */
gz_sg_err_t gz_sg_ch_invoice(gz_signer_t *sg, const uint8_t scope[32], uint32_t c, const bolt11_invoice_t *inv, char *out,
                             size_t cap);

/* ---- Purpose 0x0612: the member's sweep of its own delayed outputs ----
 * (signer/chan_sweep.c; docs/notes/signer-process.md 5.8; spec/exit.md 6.3
 * step 7). THE PURPOSE IS OFF: the owner has not allowed it (D-sweeps-1,
 * [OPTIONS][CRITICAL]). In every shipped build this entry refuses every
 * request with GZ_SG_E_KIND, reads nothing of it, and zeroes `out`; the
 * operation behind the refusal is not in the shipped library (ctests
 * signer_msweep_off, signer_msweep_off_guard).
 *
 * The request the operation would take, once allowed: the channel's handle,
 * the number n of the own commitment the member published, the unsigned
 * sweep's bytes and the receive index its one output pays. What it would
 * check, each against the signer's own records and settings and nothing of
 * the request's, is written in signer/chan_sweep.c; its refusals would be
 *   - not a member's signer                                   GZ_SG_E_KIND
 *   - a frozen signer (a restore)                             GZ_SG_E_EPOCH
 *   - no channel bound under `handle`; no room for its record GZ_SG_E_SLOT
 *   - n is not the own commitment this signer completed last, or
 *     another commitment of the channel was swept before      GZ_SG_E_NUMBER
 *   - the index at or above GZ_SG_MSWEEP_INDEX_MAX (compiled in), at or
 *     above the signer's index cap, at or above its own
 *     receive mark + GZ_SG_SWEEP_GAP, not the channel's pin, or the
 *     output not the script the signer derives for it         GZ_SG_E_SWEEP_DEST
 *   - an input that is not a delayed output of that commitment the
 *     signer rebuilds (its to_local, output 0 of one of its HTLC
 *     transactions), or one named twice                       GZ_SG_E_OUTPOINT
 *   - an nSequence that is not the delay the signer computes  GZ_SG_E_SWEEP_SEQ
 *   - a lock time                                             GZ_SG_E_SWEEP_LOCK
 *   - no fee, a fee above the signer's sweep ceiling on the signed
 *     size, above its absolute fee limit, above 7,000 sat an
 *     input or a quarter of the swept value (compiled in)     GZ_SG_E_FEE
 *   - the recorded commitment has more than 9 outputs to sweep
 *     (more than 4 + 4 payments, compiled in)                 GZ_SG_E_LIMIT
 *   - bytes that do not parse, another version than 2, a scriptSig,
 *     not exactly one output, an output below 330 sat         GZ_SG_E_ARG
 * and on GZ_SG_OK `out` would hold one BIP 340 signature per input
 * (SIGHASH_DEFAULT, script path, the member's delayed key), the sweep's
 * txid and its fee. */
#define GZ_SG_CH_SWEEP_MAX_IN 16u
typedef struct {
    uint32_t n;                                  /* inputs signed */
    uint8_t sig[GZ_SG_CH_SWEEP_MAX_IN][64];
    uint8_t txid[32];
    uint64_t fee;
} gz_sg_ch_sweep_t;
gz_sg_err_t gz_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,
                           uint32_t wallet_index, gz_sg_ch_sweep_t *out);

#ifdef __cplusplus
}
#endif

#endif
