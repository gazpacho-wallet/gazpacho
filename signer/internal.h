/* The signer's state, private to signer/ (signer.c and the vectors build's
 * vectors_aux.c). Never installed, never included from outside signer/. */
#ifndef GAZPACHO_SIGNER_INTERNAL_H
#define GAZPACHO_SIGNER_INTERNAL_H

#include "gazpacho/signer.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>

#include "gazpacho/signer_channel.h"
#include "gazpacho/terms.h"
#include "gazpacho/tree.h"
#include "gazpacho/round_msg.h"

#include <stddef.h>

typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint8_t contribution_pub[33];
    uint8_t contribution_xonly[32];
    uint8_t factory_pub[33];
    secp256k1_keypair contribution_kp;   /* SECRET; a member's only (a host signs with its own key) */
    /* C8a (signer-process.md 5.11): the member's last ready this signer
     * signed for the slot (gz_sg_sign_envelope, kind 22, decoded here) */
    int have_ready;
    uint32_t ready_version;
    uint8_t ready_current[32];
    int ready_has_payout;
    uint8_t ready_payout[34];
    /* P-4: the member's payout index, pinned at the slot's first round */
    int have_pin;
    uint32_t pin_index;
} sg_slot_t;

/* A round's own item (round.c): one this party signs. */
enum { SG_RI_NONE = 0, SG_RI_NONCE = 1, SG_RI_DONE = 2 };
typedef struct {
    uint16_t index;                      /* the item's index in the round */
    uint8_t tier, pos, n_signers, state;
    uint8_t digest[32];                  /* its BIP 341 signature digest, from the signer's own build */
    uint8_t pubnonce[66];
    secp256k1_musig_keyagg_cache cache;  /* tweaked, from the signer's own build */
    secp256k1_musig_secnonce sec;        /* SECRET, memory only, wiped when used */
    uint8_t have_final;                  /* C6: final_sig verified under the item's key and digest */
    uint8_t final_sig[64];
} sg_ritem_t;

/* Row 170, R170-2's test hook (round.c, GZ_SG_TEST_HOOKS builds only): the operation that fires it. */
enum { SG_AT_OPEN = 1, SG_AT_NONCE, SG_AT_PARTIAL };

/* An open round (round.c; signer-process.md 5.4). */
typedef struct {
    int used;
    gz_sg_round_t handle;
    gz_sg_slot_t slot;
    uint8_t round_id[32], tree_digest[32];
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint8_t input0[36];                  /* the funding transaction's input 0 (5.11, C7) */
    uint32_t first, n;                   /* its items: sg->ritems[first .. first + n) */
    int recorded;                        /* its C7/C10 record is held */
    uint32_t tip;                        /* a member's tip at open: the floor rises to it at the first partial (C5) */
} sg_round_t;

/* C7 and C10 (5.11): a creation round this signer partially signed, in
 * memory for the signer's life (piece A4 seals it in signer.gzs). Never
 * released on the program's word (D-signerspec-13). */
typedef struct {
    int used;
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint8_t tree_digest[32], round_id[32];
    uint8_t input0[36];
} sg_rec_t;

/* rebuild.c's: a creation round's inputs, read and verified (TH-1; P-1a steps 1 and 2) */
typedef struct {
    gz_terms_outer_t o;
    gz_terms_current_t c;
    uint8_t od[32], cd[32];             /* the outer (the scope) and current digests, computed here */
    gz_rmsg_propose_t m;                /* the proposal, decoded; its signature verified under o.host_key */
} sg_inputs_t;

/* The signer's own libsecp256k1 context (row 170, signer-process.md 9 (c)),
 * made in its own memory at init. */
#define SG_CTX_BYTES 1024u

/* host_sweep's held tree (signer.md 2.3, check 1): every output of every
 * tree transaction, read at gz_sg_sweep_hold from the tree the signer
 * rebuilt itself. */
#define SG_SW_MAX_OUT (2u * GZ_TREE_MAX_NODES + 2u * GZ_TREE_MAX_MEMBERS)   /* children, anchors, channel and spare */
enum { SG_SW_OTHER = 0, SG_SW_CLTV = 1, SG_SW_CSV = 2 };

typedef struct {
    uint16_t node;                       /* the tree transaction whose output it is */
    uint8_t vout;
    uint8_t kind;                        /* SG_SW_*: the host's leaf rebuilt here matches the script, or not */
    uint32_t lock;                       /* the leaf's cltv or csv */
    uint64_t amount;                     /* from the transaction's bytes */
    uint8_t internal[32];                /* the internal key the leaf is tweaked onto */
} sg_sw_out_t;

typedef struct {
    int used;
    int interim;                         /* the profile, derived from the bytes at the hold */
    gz_sg_slot_t slot;
    uint32_t pin;                        /* GZ_SG_SWEEP_NO_PIN until the first signature */
    uint32_t n_nodes, n_out;
    uint8_t txid[GZ_TREE_MAX_NODES][32];
    sg_sw_out_t out[SG_SW_MAX_OUT];
} sg_held_t;

/* gz_sg_tree_hold's hold (hold.c; docs/notes/d2-open.md 7): one per scope,
 * read from the signer's own build of the round's tree and payouts. */
#define SG_HOLD_MAX GZ_SG_CH_MAX
#define SG_HOLD_MAX_MEMBERS (GZ_SIGN_MAX_PARTICIPANTS - 1u)
typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint8_t round_id[32];                /* the attempt it was built from */
    uint32_t n_members;
    uint32_t own;                        /* a member's own participant position (1 to n); 0 on a host */
    uint32_t n_nodes, n_payouts;
    uint8_t host_f[33];
    uint8_t member_f[SG_HOLD_MAX_MEMBERS][33];
    uint8_t kickoff[SG_HOLD_MAX_MEMBERS][32];   /* member i's leaf kickoff -> leaf pair */
    uint8_t leaf[SG_HOLD_MAX_MEMBERS][32];
    /* solo-3 (channel.md CN-1a, CN-1b): the factory's leaf form, from its
     * proposal's record 54 (GZ_TREE_LEAF_FORM_*). In a solo factory leaf[i]
     * is the txid of member i's last tree transaction, chan_vout[i] its
     * channel output's index there, chan_amount[i] its amount (c), and
     * kickoff[i] is zero: there is none. */
    uint8_t leaf_form;
    uint64_t reserve;                    /* P(R), terms.md 4.4, at the proposal's tree fee rate (A5: the capacity) */
    uint32_t claim_delay;                /* CE-1's D, from the host-signed terms' term 44 (channel.md CN-14a) */
    uint8_t payout_spk[34];              /* a member's own record-64 script, which this signer derived itself (C2) */
    uint32_t chan_vout[SG_HOLD_MAX_MEMBERS];
    uint64_t chan_amount[SG_HOLD_MAX_MEMBERS];
    uint8_t tree_txid[GZ_SIGN_MAX_ITEMS][32];
    uint8_t payout_txid[GZ_SIGN_MAX_ITEMS][32];
} sg_hold_t;

/* A bound channel (signer_channel.h, SL2-B3). */
#define SG_CH_VN 4u                      /* verification nonces held at once */
typedef struct {
    int used;
    uint64_t n;
    uint8_t pub[66];
    secp256k1_musig_secnonce sec;        /* SECRET, memory only (CN-7) */
} sg_ch_vn_t;

typedef struct {
    int used;
    gz_sg_slot_t slot;
    uint32_t c;
    uint64_t incarnation, counter;       /* session_id32's (signing-round.md 8) */
    uint8_t host_f[33], member_f[33];    /* the factory keys, in signer order */
    uint8_t spk[34];                     /* the funding script: BIP 86 of KeyAgg(host_f, member_f) */
    uint8_t funding_txid[32];            /* derived here from the held leaf (CN-1, CH-1) */
    uint32_t funding_vout;               /* 0 on a leaf; a solo factory's channel output (CN-1a) */
    uint64_t amount;
    uint32_t member_seq;                 /* CN-1b: the member commitment's nSequence, from the hold's record 54 */
    secp256k1_musig_keyagg_cache cache;  /* with the BIP 86 tweak */
    uint64_t own_done;                   /* highest own commitment completed, or GZ_SG_CH_NONE */
    uint64_t other_n;                    /* highest other-side commitment signed, or GZ_SG_CH_NONE */
    uint8_t other_txid[32];
    /* A5 (chan_balance.c; signer-process.md 5.10 P-5): the state of commitment own_done, of the other side's
     * other_n and, on a host, of other_n - 1 (what a rollback returns to), each only when its number is one; the
     * member's balance and payments are read from these, never from a request. In memory until piece A4. */
    gz_ch_state_t own_st, other_st, prev_st;
    int have_prev;
    uint8_t prev_txid[32];
    uint64_t capacity;                   /* CH-14: the channel output less the payout reserve P(R), from the hold */
    uint32_t claim_delay;                /* SG-1's D, from the hold: the only nSequence signed on a host HTLC-timeout */
    uint8_t k_spk[34];                   /* a member's: BIP 86 of the only member_K it signs, from the hold (CH-16) */
    uint32_t life;                       /* its entry in ch_life */
    uint8_t payout[34];                  /* the member's payout_script (CH-OP-1) */
    uint8_t payout_len;
    sg_ch_vn_t vn[SG_CH_VN];
} sg_ch_t;

/* A5: a channel that was bound in this signer's life, by its funding
 * outpoint: its numbers and the digests of its last states when it was last
 * bound or unbound. A bind of the outpoint at any other numbers or states,
 * none included, is refused (chan_balance.c). Never dropped before the
 * signer ends. At most SG_LIFE_MAX outpoints in one life: one more is
 * refused (GZ_SG_E_SLOT) until a restart; the register of channel indexes
 * holds no more channels either. Across a restart piece A4 keeps it. */
#define SG_LIFE_MAX GZ_SG_CH_INDEX_MAX
typedef struct {
    int used;
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint64_t own_done, other_n;          /* as in sg_ch_t; GZ_SG_CH_NONE */
    int have_prev;
    uint8_t own_id[32], other_id[32], prev_id[32];
} sg_ch_life_t;

/* Purpose 0x0612 (chan_sweep.c; OFF: no function of the shipped library
 * writes it): the signer's own record of a channel's sweeps, by its funding
 * outpoint. Made by the first sweep signed for the channel and kept until
 * the signer ends, through an unbind, a slot drop and a later bind: the
 * receive index pinned for the channel, the own commitment swept, how many
 * sweeps were signed and the highest fee among them.
 * [MILESTONE-ONLY] MT-85, The signer takes a channel's last states from the
 * program's journal at a restart. Here: these records are in memory, so a
 * restart forgets the pin and the commitment swept. Real 1.0: piece A4
 * seals them in signer.gzs with the channel's own records. */
/* A record is never freed in a life: once SG_MSWEEP_MAX channels were swept, no further channel's sweep is
 * signed (GZ_SG_E_SLOT) until the signer starts again. */
#define SG_MSWEEP_MAX SG_LIFE_MAX
typedef struct {
    int used;
    uint8_t funding_txid[32];
    uint32_t funding_vout;
    uint64_t n;                          /* the own commitment swept */
    uint32_t pin;                        /* the receive index every sweep of the channel pays */
    uint32_t count;                      /* sweeps signed (saturates) */
    uint64_t fee;                        /* the highest fee signed, sat */
} sg_msweep_t;

/* A channel index recorded for a scope (gz_sg_ch_index, d2-open.md 4.1):
 * this signer's epoch and role, so (scope, c) is the whole key. */
typedef struct {
    int used;
    uint32_t c;
    uint8_t scope[32];
} sg_ch_index_t;

struct gz_signer {
    uint32_t magic;
    gz_sg_config_t cfg;
    uint32_t net_level;
    int have_host;
    uint8_t host_pub[33];
    uint8_t host_xonly[32];
    secp256k1_keypair host_kp;           /* SECRET, held while the program runs */
    sg_slot_t slots[GZ_SG_MAX_SLOTS];
    sg_held_t held[GZ_SG_SWEEP_MAX_TREES];
    /* gz_sg_sweep_hold's own rebuild of a tree (about 1.3 MB): all zero
     * between calls, so a refused hold leaves the signer's bytes unchanged */
    gz_tree_t work;
    sg_hold_t holds[SG_HOLD_MAX];
    gz_payouts_t hold_pay;               /* gz_sg_tree_hold's payouts, zero between calls */
    uint8_t hold_buf[GZ_PAYOUT_TX_MAX];  /* a payout's bytes, zero between calls */
    sg_ch_t chans[GZ_SG_CH_MAX];
    sg_ch_index_t ch_index[GZ_SG_CH_INDEX_MAX];   /* gz_sg_ch_index's register (B9-4) */
    sg_ch_life_t ch_life[SG_LIFE_MAX];            /* the channels bound in this life (A5) */
    sg_msweep_t msweep[SG_MSWEEP_MAX];            /* purpose 0x0612's records (chan_sweep.c; OFF) */
    gzt_tx ch_tx[2];                     /* gz_sg_ch_bind's parses, zero between calls */
    gz_ch_commit_t ch_commit;            /* chan_sign.c's builds, zero between calls */
    gz_ch_htlc_tx_t ch_htlc[GZ_CH_MAX_HTLC];
    /* A5 (signer-process.md 5.11 C3): the balance cap, sat; 0: UNPROTECTED_MAX of the channel's capacity. No
     * function of the shipped library sets either; the signer's page will set the cap (S1-11). */
    uint64_t balance_cap;
    int test_opening;                    /* signer/tests/standin_hold.c only: commitment 0 of any balance and payments */
    uint64_t ch_counter;                 /* session_id32's in-memory counter (signing-round.md 8) */
    gz_ch_penalty_t ch_pen[GZ_CH_MAX_PENALTY];   /* gz_sg_ch_penalties' builds, zero between calls */
    gz_ch_penalty_scratch_t ch_pen_sc;   /* gz_ch_penalties' work space, zero between calls */
    gz_ch_claim_rung_t ch_claim[GZ_CH_CLAIM_MAX_RUNGS];   /* gz_sg_ch_claims' builds, zero between calls */
    /* row 170: the signer's own context, its illegal-argument callback's
     * count (for status) and the per-request flag every round operation
     * checks after its last library call */
    union { max_align_t align; unsigned char b[SG_CTX_BYTES]; } ctx_mem;
    uint32_t illegal_calls;
    int illegal_flag;
    /* rounds (round.c): open rounds, their own items, the C7/C10 records,
     * the member's tip floor (C5); the work areas of round_open, zero
     * between calls */
    sg_round_t rounds[GZ_SG_ROUNDS];
    sg_ritem_t ritems[GZ_SG_ROUND_ITEMS];
    sg_rec_t recs[GZ_SG_RECORDS];
    gz_sg_round_t next_handle;
    uint64_t round_counter;              /* session_id32's in-memory counter (signing-round.md 8) */
    int have_floor;
    uint32_t tip_floor;
    sg_inputs_t hold_in, round_in;       /* the inputs of a hold and of a round_open, zero between calls */
    gz_sign_def_t round_def;             /* the signer's own build of a round's items */
    gz_tree_import_t round_imp;          /* the member check's work space (no import is run) */
    gz_tree_exposure_t round_exp[GZ_SG_RECORDS];
    uint8_t round_digest[GZ_SIGN_MAX_ITEMS][32], round_tweak[GZ_SIGN_MAX_ITEMS][32];
#ifdef GZ_SG_TEST_HOOKS
    int test_poison_partial;             /* R170-2: the next partial passes a zeroed session (tests only) */
    int test_illegal_at;                 /* R170-2: fire one callback, its 0 unread, in this operation (round.c) */
#endif
};

/* signer.c's helpers, for sweep.c */
int sg_live(const gz_signer_t *sg);
sg_slot_t *sg_find(gz_signer_t *sg, const uint8_t scope[32]);
gz_sg_err_t sg_master(const gz_signer_t *sg, gzw_xprv *m);
/* m/254315617'/net'/tail..., every step hardened (at most 3 steps); `out` is the only result */
gz_sg_err_t sg_walk(const gz_signer_t *sg, const uint32_t *tail, size_t n, gzw_xprv *out);
/* the key pair at m/254315617'/net'/branch'/epoch'/index', with its compressed and x-only keys */
gz_sg_err_t sg_derive3(const gz_signer_t *sg, uint32_t branch, uint32_t epoch, uint32_t index, secp256k1_keypair *kp,
                       uint8_t pub[33], uint8_t xonly[32]);
gz_sg_err_t sg_host_factory(const gz_signer_t *sg, const gz_sg_slot_t *slot, secp256k1_keypair *kp, uint8_t pub[33],
                            uint8_t xonly[32]);
gz_sg_err_t sg_sign32(const gz_signer_t *sg, const secp256k1_keypair *kp, const uint8_t xonly[32],
                      const uint8_t msg[32], uint8_t sig[64]);
/* This signer's factory key of `slot` (its role's branch, key_index + 1). */
gz_sg_err_t sg_own_factory(const gz_signer_t *sg, const gz_sg_slot_t *slot, secp256k1_keypair *kp, uint8_t pub[33],
                           uint8_t xonly[32]);
/* hold.c's, for gz_sg_ch_bind (TH-4): 1 only when a tree is held for the
 * slot's scope and (kickoff, leaf) is the pair of the member's own leaf (a
 * member) or of member `member` (the host), `other` the hold's key for the
 * other side; 0 otherwise, a scope with no hold included */
int sg_hold_names(const gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t member, const uint8_t other[33],
                  const uint8_t kickoff[32], const uint8_t leaf[32]);
/* hold.c's, for gz_sg_ch_bind (solo-3; channel.md CN-1a, CN-1b): 1 if the
 * scope's hold is a solo factory's; and TH-4 for a solo factory: 1 only when
 * a solo hold for the slot's scope names `txid` as the last tree transaction
 * of the member's own channel (a member) or of member `member`'s (the host),
 * `other` the hold's key for the other side, and then *vout and *amount the
 * hold's channel output and amount (c); 0 otherwise */
int sg_hold_is_solo(const gz_signer_t *sg, const uint8_t scope[32]);
int sg_hold_solo(const gz_signer_t *sg, const gz_sg_slot_t *slot, uint32_t member, const uint8_t other[33],
                 const uint8_t txid[32], uint32_t *vout, uint64_t *amount);
/* channel.c's (B9-4): 1 when c is recorded by gz_sg_ch_index, for `scope`
 * when it is not NULL; 0 otherwise */
int sg_ch_recorded(const gz_signer_t *sg, const uint8_t *scope, uint32_t c);
/* hold.c's, for gz_sg_slot_drop: forget and wipe the scope's hold */
void sg_hold_forget(gz_signer_t *sg, const uint8_t scope[32]);
/* sweep.c's: core/tree's crypto provider on the signer's own context */
typedef struct { const secp256k1_context *secp; } sg_crypto_ctx_t;
void sg_tree_crypto(const gz_signer_t *sg, sg_crypto_ctx_t *cc, gz_tree_crypto_t *cr);
/* sweep.c's: the wallet's BIP 86 receive script at `index` (account 0, chain 0), from the seed;
 * the host_sweep destination's derivation (hold.c: a member's own record-64 script) */
gz_sg_err_t sg_receive_script(const gz_signer_t *sg, uint32_t index, uint8_t script[34]);
/* sweep.c's, for gz_sg_slot_drop: forget and wipe the scope's held tree */
void sg_sweep_forget(gz_signer_t *sg, const uint8_t scope[32]);
/* hold.c's (A5): P(R) of the scope's hold; 0 with no hold */
uint64_t sg_hold_reserve(const gz_signer_t *sg, const uint8_t scope[32]);
/* CE-1's D of the scope's held factory, from its signed terms (SG-1; D-354-9); 0: no hold. */
uint32_t sg_hold_claim_delay(const gz_signer_t *sg, const uint8_t scope[32]);
/* hold.c's (A5, CH-16): 1 and the member's own payout script of the scope's hold; 0 with none */
int sg_hold_payout(const gz_signer_t *sg, const uint8_t scope[32], uint8_t spk[34]);
/* chan_balance.c's (A5): GZ_SG_OK when `t` stands where this signer left its channel, or was never bound in this
 * life, with t->life its entry (still unused when new) and a prev_st that is not the one kept forgotten. Otherwise
 * GZ_SG_E_NUMBER (other numbers, none included), GZ_SG_E_KIND (another state) or GZ_SG_E_SLOT (no room) */
gz_sg_err_t sg_life_find(const gz_signer_t *sg, sg_ch_t *t);
/* ... and write the channel's numbers and digests there: at its bind, and before it is forgotten */
void sg_life_keep(gz_signer_t *sg, const sg_ch_t *ch);
/* chan_balance.c's (A5, P-5): may `st` be this channel's next commitment, this signer's own (`own` 1) or the other
 * side's? Its balance is the one that follows from the last state on that side and the payments that came and went
 * (`paid`: those fulfilled, each with its secret), its keys are unchanged, and it is within the cap. GZ_SG_E_ARG,
 * GZ_SG_E_KIND or GZ_SG_E_LIMIT otherwise; nothing changes. */
gz_sg_err_t sg_bal_next(const gz_signer_t *sg, const sg_ch_t *ch, int own, const gz_ch_state_t *st,
                        const gz_ch_paid_t *paid, uint32_t n_paid);
/* ... and record it, once completed or signed, before own_done, other_n and other_txid move on */
void sg_bal_took(sg_ch_t *ch, int own, const gz_ch_state_t *st);
/* ... and at a bind after a restart: the last states from the journal, taken only as far as they are proved */
gz_sg_err_t sg_bal_bind(gz_signer_t *sg, sg_ch_t *ch, const gz_sg_ch_bind_t *b);
/* chan_sign.c's: unbind every channel of the scope */
void sg_ch_forget(gz_signer_t *sg, const uint8_t scope[32]);

#ifdef GZ_SWEEP_TEST_HOOK
/* chan_sweep.c's, TEST BUILDS ONLY (never in the shipped library; ctest signer_msweep_off_guard): purpose
 * 0x0612's operation behind the shipped entry's refusal, and the signer's own receive mark. `why` (may be
 * NULL) receives the gzs_why_t of a refusal. */
uint32_t gzst_sg_recv_mark(const gz_signer_t *sg);
gz_sg_err_t gzst_sg_ch_sweep(gz_signer_t *sg, gz_sg_ch_t handle, uint64_t n, const uint8_t *raw, size_t len,
                             uint32_t wallet_index, gz_sg_ch_sweep_t *out, int *why);
#endif

/* ---- rounds (round.c, rebuild.c, decode.c; signer-process.md 5.4, 5.10, 5.11) ---- */

/* round.c's, for gz_sg_slot_drop: close every round of the scope, wiping its secret nonces */
void sg_round_forget(gz_signer_t *sg, const uint8_t scope[32]);
/* round.c's, for the hold (SP-10c within a life): 1 if this signer partially signed a creation round on
 * that funding outpoint under another round_id */
int sg_rec_other(const gz_signer_t *sg, const uint8_t funding_txid[32], uint32_t vout, const uint8_t round_id[32]);
/* decode.c's (P-2, kind 22): after a member's ready for the held slot `s` was signed, record what it
 * commits to (C8a): its version, current digest and payout script, when the records decode as a ready of
 * the slot's scope naming the slot's own factory key */
void sg_ready_record(sg_slot_t *s, const uint8_t *records, size_t len);
/* decode.c's (P-2, kind 22, part 2): 1 if `records` may be signed as the member's ready of slot `s`: a
 * ready of the slot's lobby naming the slot's own factory key, with the seat's own binding (BD3) */
int sg_ready_ok(const gz_signer_t *sg, const sg_slot_t *s, const uint8_t *records, size_t len);
/* round.c's (P-2, kind 76; C6): 1 if `records` may be signed as the member's round_ack in `scope`: the
 * round is open in this signer, its partials made, a verified final held for each of its own items
 * (gz_sg_round_final), and the ack's held_digest is the one of those finals */
int sg_ack_ok(const gz_signer_t *sg, const uint8_t scope[32], const uint8_t *records, size_t len);
/* C5's plausibility ceiling (round.c): 1 and *ceiling, or *none on regtest; 0 with no clock or network. */
int sg_tip_ceiling(const gz_signer_t *sg, uint32_t *ceiling, int *none);

/* 1. scope = the outer digest of `outer`, which must be `scope`; 2. the host key from those terms, both
 * terms signatures and the proposal's record 240 under it; a round_propose of that scope. `bad` on any
 * failure. */
gz_sg_err_t sg_read_inputs(gz_signer_t *sg, const uint8_t scope[32], const uint8_t *outer, size_t outer_len,
                           const uint8_t *outer_sig, const uint8_t *current, size_t current_len,
                           const uint8_t *current_sig, const uint8_t *propose, size_t propose_len, sg_inputs_t *r,
                           gz_sg_err_t bad);
/* The tree and payouts of a decoded proposal under `profile`, built by core/tree's rules into sg->work and
 * sg->hold_pay: the spare rule from record 52 (gz_tree_proposal_rule), gz_tree_build, and under D2
 * gz_tree_d2_tree_check and gz_tree_payouts (record 64's scripts). 1, or 0. */
/* 5.11 C1's funding bytes: the funding transaction is the txid's, its output the proposal's amount and script. */
int sg_funding_ok(const gz_tree_proposal_t *p);
int sg_rebuild(gz_signer_t *sg, const sg_inputs_t *r, uint8_t profile);
#ifdef GZ_SOLO_TEST_BUILD
/* hold.c's, in the test builds' own copy alone: the solo tree and its payouts into sg->work and sg->hold_pay */
int sg_rebuild_solo(gz_signer_t *sg, const gz_terms_outer_t *o, const gz_tree_proposal_t *p, uint32_t n);
#endif
/* The round's items from the signer's own build (sg->work, and sg->hold_pay under D2), in the order and
 * form of the node's builder (core/node/signslot.c sg_def): every tree transaction, then every payout,
 * one tier; into sg->round_def, with the proposal's fields as the engine fills them. 1, or 0. */
int sg_def_build(gz_signer_t *sg, const sg_inputs_t *r, int d2);
/* 1 when `d` is exactly sg->round_def: every field the engine and the builder fill, each item's fields
 * and its transaction's bytes (wherever in the pool they lie) */
int sg_def_same(const gz_signer_t *sg, const gz_sign_def_t *d);
/* For every item of sg->round_def: the MuSig2 key aggregation of its signers' factory keys, tweaked with
 * its merkle root, equal to the script it spends; that output exists (the funding output, or an output of
 * an earlier item of the round) with that amount; its BIP 341 digest. Into sg->round_digest and
 * sg->round_tweak. 1, or 0. */
int sg_def_items(gz_signer_t *sg);

/* channel.c's, for its white-box test (V-CH-2, V-CH-3) and the penalties
 * that use them later: BOLT 3's per-commitment private key, revocation
 * private key and shachain. Each returns 1, or 0 with `out` wiped. */
int sg_ch_derive_priv(const secp256k1_context *ctx, const uint8_t base_secret[32], const uint8_t pcp[33],
                      uint8_t out[32]);
int sg_ch_revocation_priv(const secp256k1_context *ctx, const uint8_t rb_secret[32], const uint8_t pc_secret[32],
                          uint8_t out[32]);
void sg_ch_shachain(const uint8_t seed[32], uint64_t index, uint8_t out[32]);
#define SG_CH_KEY_REV 0xFFu
gz_sg_err_t sg_ch_secret(const gz_signer_t *sg, uint32_t c, uint32_t k, uint8_t key[32]);
gz_sg_err_t sg_ch_member_pcs(const gz_signer_t *sg, uint32_t c, const uint8_t txid[32], uint32_t vout, uint64_t n,
                             uint8_t secret[32]);
gz_sg_err_t sg_ch_point_of(const gz_signer_t *sg, const uint8_t key[32], uint8_t pub[33]);
gz_sg_err_t sg_host_longterm(const gz_signer_t *sg, secp256k1_keypair *kp, uint8_t pub[33]);

#endif
