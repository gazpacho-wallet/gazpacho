/* The payment engine: payments between two members of one host, through the
 * host as the single hop (spec/payment.md; docs/SLICE-2-PLAN.md SL2-C1 to
 * SL2-C3b). Built on tentative owner decisions (2026-12-07); to be compared
 * with the owner's final answers.
 *
 * One instance per node: a member (payer and payee, each over its own
 * channel) or the host (forwarding between its member channels). It sits on
 * the channel engines (gazpacho/channel_engine.h), which the caller owns and
 * hands in through the configuration, and drives them: every channel call
 * of the node goes through it, so that its own records are saved in the
 * right order against the channel's S1 to S5 (payment.md 8):
 *   P1 the payee's `invoice` before the invoice is returned;
 *   P2 the payer's `payment_out` before its update_add_htlc;
 *   P3 the host's `forward` before the outgoing update_add_htlc;
 *   P4 the host's `forward_preimage` on receipt of update_fulfill_htlc, so
 *      before its record of any commitment holding the fulfil's removal;
 *   P5 the payee's `release` (the channel's S4) before update_fulfill_htlc.
 *
 * A call returns, in order, what to save and what to send. A SAVE is one
 * anchored batch of the node's whole state as it stands after the call (this
 * engine's records and every channel engine's), as the channel engine's own
 * batches are; nothing after a SAVE may be done before it is confirmed.
 *
 * The onion (BOLT 4) is a port: its import and glue are SL2-C4a and SL2-C4b.
 * The engine reads only the decoded hop payload, and fails the payment back
 * on any error the port reports. The invoice string (BOLT 11, through the
 * import's codec) and its signature by node_key(ch) are not built here: the
 * engine keeps and checks the invoice's fields (gz_pay_invoice_t).
 *
 * Pure core: strict C11, no allocation, no I/O; the state is the caller's
 * gz_pay_t (large: allocate it). */
#ifndef GAZPACHO_PAYMENT_H
#define GAZPACHO_PAYMENT_H

#include "gazpacho/channel_engine.h"
#include "gazpacho/host_node.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GZ_PAY_ONION_LEN 1366u     /* BOLT 4 packet (messages.md 14.4) */
#define GZ_PAY_MAX_CH 4u           /* channels of one node */
#define GZ_PAY_MAX_INV 16u         /* invoices kept */
#define GZ_PAY_MAX_OUTP 16u        /* the payer's payments kept */
#define GZ_PAY_MAX_IN 24u          /* incoming payments (12 each way, 7.5, on two channels) */
#define GZ_PAY_MAX_FWD 24u
#define GZ_PAY_MAX_ACT 128u
#define GZ_PAY_CLTV_MAX 2016u      /* PM-D12 */
#define GZ_PAY_EXPIRY_MAX_S 608400u /* PM-4a, D-payonce-2 (tentative): an invoice to pay expires at most this long from
                                    * now: 7 days, the longest a member's lasts, and one hour for the two clocks */
#define GZ_PAY_RESTORE_SLACK_S 7200u /* PM-4a, D-fix463-1 (tentative): how far the clock that paid may have run ahead of the
                                    * moment of a restore: two hours, the chain's own tolerance for a clock */
#define GZ_PAY_PAD 3u              /* PAY_PAD (PM-6, PM-D9) */
#define GZ_PAY_REQ_LEN 16u         /* a request_id */
/* payment.md Part 2 (Slice 5 piece 3): payments to and from the wider network */
#define GZ_PAY_INV_STR 1024u       /* a BOLT 11 string kept on record, NUL-terminated */
#define GZ_PAY_MAX_QUOTE 8u        /* the host's quotes issued and not yet past PW-8 step 2's grace */
#define GZ_PAY_MAX_EXT 8u          /* the host's ext_pay records (P8, P9) */
#define GZ_PAY_MAX_XHOLD 8u        /* the host's ext_hold records (P10 to P12) */

typedef enum {
    GZ_PAY_OK = 0,
    GZ_PAY_E_ARG,        /* a bad argument */
    GZ_PAY_E_STATE,      /* not now */
    GZ_PAY_E_REFUSED,    /* refused, with the reason in `why` */
    GZ_PAY_E_FULL,       /* a table is full */
    GZ_PAY_E_CHANNEL     /* the channel engine failed or refused (its code in `che`) */
} gz_pay_err_t;

/* BOLT 4 failure codes used (payment.md 7, PM-15) */
enum {
    GZ_PAY_F_INVALID_ONION_VERSION = 0xc004,
    GZ_PAY_F_INVALID_ONION_HMAC = 0xc005,
    GZ_PAY_F_INVALID_ONION_KEY = 0xc006,
    GZ_PAY_F_INVALID_ONION_PAYLOAD = 0x4016,
    GZ_PAY_F_UNKNOWN_NEXT_PEER = 0x400a,
    GZ_PAY_F_TEMPORARY_CHANNEL_FAILURE = 0x1007,
    GZ_PAY_F_CHANNEL_DISABLED = 0x1014,
    GZ_PAY_F_AMOUNT_BELOW_MINIMUM = 0x100b,
    GZ_PAY_F_FEE_INSUFFICIENT = 0x100c,
    GZ_PAY_F_INCORRECT_CLTV_EXPIRY = 0x100d,
    GZ_PAY_F_EXPIRY_TOO_SOON = 0x100e,
    GZ_PAY_F_EXPIRY_TOO_FAR = 0x0015,
    GZ_PAY_F_INCORRECT_OR_UNKNOWN = 0x400f,
    GZ_PAY_F_FINAL_INCORRECT_CLTV = 0x0012,
    GZ_PAY_F_FINAL_INCORRECT_AMOUNT = 0x0013
};

/* local-api.md 17's reasons, as the payer's API shows them */
enum {
    GZ_PAY_WHY_NONE = 0,
    GZ_PAY_WHY_NOT_AN_INVOICE,
    GZ_PAY_WHY_EXPIRED,
    GZ_PAY_WHY_NO_CHANNEL,
    GZ_PAY_WHY_NOT_ENOUGH_BALANCE,
    GZ_PAY_WHY_BELOW_PAYMENT_MIN,
    GZ_PAY_WHY_ABOVE_PAYMENT_MAX,
    GZ_PAY_WHY_OVER_ROUTING_LIMIT,
    GZ_PAY_WHY_TOO_CLOSE_TO_END,
    GZ_PAY_WHY_HOST_OFFLINE,
    GZ_PAY_WHY_FAILED,
    GZ_PAY_WHY_ABOVE_RECEIVABLE,   /* the payee's (PM-3) */
    GZ_PAY_WHY_PATH_DELAY,         /* the payee's: a path transaction with nSequence above 1 (PM-2) */
    GZ_PAY_WHY_ALREADY_PAID,       /* the payer's: one invoice is not paid twice (PM-4) */
    GZ_PAY_WHY_LOCKING,            /* the payer's: the wallet's lock is due (local-api.md 4.10 IL-5) */
    GZ_PAY_WHY_TOO_MANY_PENDING,   /* the payer's: 4 of its payments still pending on the channel (7.5) */
    GZ_PAY_WHY_CHANNEL_REFUSED,    /* the host's own payment (HP-4): the channel engine refused the offer, by the
                                    * zero-balance gate or the host's floor (channel.md 7.1, 14) */
    GZ_PAY_WHY_RECORDS_FULL,       /* either payer's (PM-4a, HP-7): every record is pending, or paid and not yet
                                    * forgettable; nothing is paid until one is (gz_pay_records_wait: which) */
    GZ_PAY_WHY_EXPIRES_TOO_LATE,   /* either payer's (PM-4a): the invoice expires more than GZ_PAY_EXPIRY_MAX_S from now */
    GZ_PAY_WHY_MAYBE_PAID          /* either payer's (PM-4a, HP-7): this invoice may have been paid, and no record says so: it
                                    * expires no later than a paid one that was forgotten, or, a member's, the wallet was
                                    * restored from a backup */
};

/* ---- ports ---- */

/* One hop's payload (BOLT 4 TLV, PM-6), decoded. */
typedef struct {
    uint64_t amt_msat;               /* amt_to_forward */
    uint32_t cltv;                   /* outgoing_cltv_value */
    uint64_t scid;                   /* hop 1: short_channel_id = alias(ch_out) */
    uint8_t final;                   /* hop 2: the payee's */
    uint8_t has_secret;              /* hop 2: payment_data present */
    uint8_t secret[32];              /* payment_secret */
    uint64_t total_msat;
    uint8_t has_quote;               /* payment.md PW-6: the TLV gz_ext_quote_id (65537), the host's final hop */
    uint8_t quote_id[32];
} gz_pay_hop_t;

typedef struct {
    void *ctx;
    /* the payer's: the two-hop onion, hop 1 to the host's key, hop 2 to the
     * payee's node key; associated data the payment hash. 0 on success */
    int (*build)(void *ctx, const uint8_t host_id[33], const gz_pay_hop_t *h1, const uint8_t payee_id[33],
                 const gz_pay_hop_t *h2, const uint8_t hash[32], uint8_t onion[GZ_PAY_ONION_LEN]);
    /* one layer with this node's key for channel slot `ch` (the host: its
     * long-term key; a member: node_key(ch)). 0, or a BOLT 4 failure code;
     * `next` is the next layer (hop 1) */
    uint16_t (*peel)(void *ctx, uint32_t ch, const uint8_t onion[GZ_PAY_ONION_LEN], const uint8_t hash[32],
                     gz_pay_hop_t *hop, uint8_t next[GZ_PAY_ONION_LEN]);
    /* Part 2, optional: an onion of one hop to `id` (PW-6: the member's to
     * the host's long-term key, with the quote TLV; PW-14: the host's to
     * node_key(ch), final with payment_data). 0 on success. NULL: no
     * payment to or from the wider network (refused) */
    int (*build1)(void *ctx, const uint8_t id[33], const gz_pay_hop_t *h, const uint8_t hash[32],
                  uint8_t onion[GZ_PAY_ONION_LEN]);
} gz_pay_onion_t;

/* The randomness port's secret class (PM-2): preimages and payment secrets
 * are drawn from it. Named `fill` as the node's randomness port is
 * (ports.h); not the key port's secret() hook (signer.md 7.1). 0 on success. */
typedef struct {
    void *ctx;
    int (*fill)(void *ctx, uint8_t *out, size_t len);
} gz_pay_random_t;

/* The secret scan's note (spec/diagnostics.md 8.3), test builds only: told
 * every preimage the engine draws ("preimage"), receives in a fulfil
 * ("preimage_received"), gets from the host's node ("preimage_external") or
 * restores from its records ("preimage_restored"), and every payment_secret
 * it draws or restores. `told` NULL: not told, as in every release (the
 * program sets it in its test build only). Never changes what the engine
 * does, and hands nothing out: not a key hook (docs/notes/signer.md
 * 4.1), and payment secrets are the payment engine's, outside the signer. */
typedef struct {
    void *ctx;
    void (*told)(void *ctx, const char *what, const uint8_t *v, size_t n);
} gz_pay_note_t;

/* ---- what the node knows of each channel ---- */

typedef struct {
    gz_che_t *e;                     /* the channel engine (the caller's) */
    uint64_t alias;                  /* alias(ch): the host assigns it, the member learns it */
    uint32_t n;                      /* n(member) = d + 3 (exit.md 4.4, H18) */
    uint32_t A, B, M, M_host;        /* exit.md 4.3, as in the factory's exit_plan */
    uint32_t host_stop_credit;       /* host_stop_credit(member) */
    uint32_t host_force_by;          /* host_force_by(member) */
    uint32_t fwd_delta;              /* PM-7: the host's, sent in open_channel */
    uint32_t fee_base_msat, fee_ppm; /* the frozen terms (types 66, 68) */
    uint64_t payment_min_sat, payment_max_sat, max_in_flight_sat;   /* terms.md 4.6 */
    uint8_t design2;                 /* L1: a design-2 factory that passed the gate */
    uint8_t path_seq1;               /* PM-2: every transaction of the member's path has nSequence 1 */
    uint8_t connected;               /* the host's: the member is connected */
    uint8_t over;                    /* the channel's output is spent and that is buried (never saved: the caller's chain
                                      * view says it again in each run). HP-7: a payment of the host still pending there
                                      * no longer needs its channel; a member's neither, where the channel has no engine
                                      * in this run (D-heldpay-6) */
    uint32_t over_at;                /* with `over`: the block that spend is in; 0 not known (gz_pay_ended) */
    uint8_t node_id[33];             /* the member's node_key(ch) (the payee's invoice key) */
    uint8_t host_id[33];             /* the host's long-term key */
    uint8_t channel_id[32];          /* Part 2: the channel_id a quote or hold invoice names (PW-3, PW-12) */
} gz_pay_chan_t;

/* The batch port (SL2-E2a): every channel batch the engine saves, given
 * whole (the channel engine's output of that call) before the SAVE action
 * that carries it is appended. A gz_pay_act_t SAVE names the records only;
 * the node keeps from this what the action does not carry: the state saved,
 * the member's penalty-file entry and the guard's revoked_high of an S3,
 * the payment released of an S4 (channel.md 9.4, CH-19). A node that
 * drives channel engines through this engine must set it; NULL `batch`: not
 * called (the simulator journals the engines' state itself). */
typedef struct {
    void *ctx;
    void (*batch)(void *ctx, uint32_t ch, uint32_t records, const gz_che_out_t *o);
} gz_pay_batch_t;

typedef struct {
    gz_ch_side_t role;               /* GZ_CH_SIDE_HOST, or GZ_CH_SIDE_MEMBER */
    gz_pay_onion_t onion;
    gz_pay_random_t random;
    gz_pay_batch_t batch;
    gz_pay_note_t note;              /* test builds only; zero: none */
    uint32_t n_ch;
    gz_pay_chan_t ch[GZ_PAY_MAX_CH];
    /* Part 2, the host's: its Lightning node (gazpacho/host_node.h, started
     * by the caller; NULL: no wider payment, every request refused) and the
     * node's margins: K_out (PW-D12), K_node (PW-D5), hold_max_s (PW-16,
     * never above 600 s), and the timeout of a pay call */
    gz_hn_t *node;
    uint32_t K_out, K_node, hold_max_s, pay_timeout_s;
} gz_pay_config_t;

/* The host's signed quote for one payment out (payment.md PW-3), its fields
 * in the order of the signed bytes (gazpacho/payment_ext.h). */
typedef struct {
    uint8_t channel_id[32];
    uint8_t quote_id[32];
    uint8_t payment_hash[32];
    uint64_t amt_out_msat;
    uint64_t route_fee_limit_msat;
    uint64_t host_fee_msat;
    uint32_t cltv_budget;            /* blocks: the node's route room plus K_out (PW-D13) */
    uint64_t quote_expiry;           /* Unix seconds */
    uint8_t ext_node_id[33];
    uint8_t sig[64];                 /* quote_sig */
} gz_pw_quote_t;

/* ---- the records (journal.md 9.2) ---- */

enum { GZ_PAY_INV_OPEN = 1, GZ_PAY_INV_HELD, GZ_PAY_INV_PAID };

typedef struct {                     /* 0x00060002 invoice (P1) */
    uint8_t used, state;
    uint32_t ch;
    uint8_t preimage[32], secret[32], hash[32];
    uint64_t amount_msat;
    uint32_t c;                      /* min_final_cltv_expiry_delta */
    uint64_t expires_at;             /* wall time, s */
    uint64_t held_id;                /* HELD, PAID: the channel payment id that holds it */
    uint8_t fails;                   /* payments of it failed back or refused, their removal
                                      * irrevocably committed (SL2-C5: `failed` from the journal) */
    uint16_t last_fail;              /* the last one's code */
    /* Part 2 (journal.md 9.3, odd fields): kind 1, a payment from the wider
     * network through the host's hold invoice (PW-11). amount_msat is then
     * what the member receives, amt_ext − fee_in */
    uint8_t kind;                    /* 0 member to member, 1 external */
    uint8_t ext_ok;                  /* PW-13 passed: the host's checked string on record */
    uint64_t amt_ext_msat, fee_in_msat;
    uint32_t c_ext;
    uint8_t has_dh, dh[32];          /* the description hash asked for */
    uint8_t ext_node_id[33];
    char ext_str[GZ_PAY_INV_STR];
} gz_pay_inv_t;

enum { GZ_PAY_OUT_PENDING = 1, GZ_PAY_OUT_DONE, GZ_PAY_OUT_FAILED };

typedef struct {                     /* 0x00060004 payment_out (P2): a member's payment, or the host's own to a
                                      * member (HP-1; then no fee, h_in = h_out, the id is the host's counter) */
    uint8_t used, state;
    uint8_t committed;               /* the add is in a commitment this side signed (S1) */
    uint8_t has_preimage;
    uint8_t readded;                 /* re-added once after a reconnection forgot it (payment.md 9) */
    uint32_t ch;
    uint8_t request_id[GZ_PAY_REQ_LEN];
    uint8_t hash[32], preimage[32];
    uint64_t id;                     /* the channel payment id */
    uint64_t amt_in;                 /* sat, on ch_in */
    uint64_t amt_out_msat;
    uint32_t h_in, h_out;
    uint16_t fail_code;              /* FAILED: the BOLT 4 code (0: none received) */
    uint8_t why;                     /* FAILED: local-api.md 17's reason */
    uint8_t payee_id[33];            /* for a fresh onion at a re-add (9) */
    uint8_t host_id[33];
    uint8_t secret[32];
    uint64_t scid;
    uint8_t onion[GZ_PAY_ONION_LEN]; /* what was sent: a retransmission carries it unchanged */
    /* Part 2 (P2 of payment.md 25): a payment out to the wider network, with
     * the signed quote it pays (PW-7) */
    uint8_t ext;
    gz_pw_quote_t q;
    /* PM-4a, HP-7: every payment keeps its invoice's expiry and its place's mark, Unix seconds: the latest expiry
     * of the invoices this place held before that were, or may have been, paid; no invoice expiring at or before
     * it is paid again. They are in fields the kind of payment has no other use for, so the layout is unchanged
     * (read and written by pay_once_expiry, mark_of and pay_once_note alone): with no quote, q.quote_expiry and
     * q.route_fee_limit_msat; with one (ext), scid and the first 8 bytes of secret. An expiry of 0 is not known (a
     * record of an older build): never forgotten */
} gz_pay_outp_t;

/* GZ_PAY_IN_EXT (the host's): a payment out to the wider network, its
 * onion carrying a quote id (PW-6); its ext_pay decides */
enum { GZ_PAY_IN_NEW = 1, GZ_PAY_IN_FORWARDED, GZ_PAY_IN_RELEASED, GZ_PAY_IN_FAILING, GZ_PAY_IN_EXT };

typedef struct {                     /* 0x00060006 payment_in, the host's incoming add likewise */
    uint8_t used, state;
    uint32_t ch;
    uint64_t id;
    uint8_t hash[32];
    uint64_t amount;                 /* sat */
    uint32_t cltv;
    uint16_t fail_code;              /* FAILING */
    uint8_t onion[GZ_PAY_ONION_LEN];
} gz_pay_in_t;

enum { GZ_PAY_FWD_ADDING = 1, GZ_PAY_FWD_OUT, GZ_PAY_FWD_DONE };

typedef struct {                     /* 0x00060008 forward (P3), 0x0006000a forward_preimage (P4), 0x0006000c forward_resolved */
    uint8_t used, state;
    uint8_t out_committed;           /* the outgoing add is in a commitment of ch_out the host signed */
    uint8_t has_preimage;            /* P4 */
    uint8_t fulfilled_up;            /* DONE: fulfilled upstream (else failed back) */
    uint8_t down_failed;             /* the outgoing payment ended without the secret: fail back */
    uint8_t refused;                 /* the payee refused the outgoing add (7.4) */
    uint8_t readded;                 /* re-added once after a reconnection forgot it (9) */
    uint32_t ch_in, ch_out;
    uint64_t id_in, id_out;
    uint8_t hash[32], preimage[32];
    uint64_t amt_in, amt_out;        /* sat */
    uint32_t h_in, h_out;
    uint16_t fail_code;              /* the downstream failure, or the host's own */
} gz_pay_fwd_t;

/* ---- Part 2's records (journal.md 9.3), the host's ---- */

typedef struct {                     /* a quote the host issued (PW-3), kept until PW-8 step 2's grace ends */
    uint8_t used;
    uint32_t ch;
    gz_pw_quote_t q;                 /* as issued (the caller signs its digest) */
    uint32_t inv_c;                  /* the invoice's c, which the signature does not carry */
    uint64_t inv_expires_at;         /* the invoice's timestamp + expiry */
    char inv[GZ_PAY_INV_STR];        /* the string the node will pay */
} gz_pay_quote_t;

enum { GZ_PAY_EXT_PAYING = 1, GZ_PAY_EXT_DONE };

typedef struct {                     /* 0x00060014 ext_pay (P8); 0x00060016 ext_pay_result (P9) */
    uint8_t used, state;             /* PAYING: P8 on record; DONE: P9 on record */
    uint8_t result;                  /* DONE: GZ_HN_PAY_SUCCEEDED or GZ_HN_PAY_FAILED */
    uint8_t cls;                     /* FAILED: the class (host-node.md 3) */
    uint8_t fee_over;                /* SUCCEEDED above route_fee_limit: the excess is the host's loss (PW-10) */
    uint8_t resolved;                /* the member's payment has left its channel */
    uint32_t ch;
    uint64_t id;                     /* the member's HTLC id */
    gz_pw_quote_t q;
    uint32_t inv_c;
    uint64_t inv_expires_at;
    char inv[GZ_PAY_INV_STR];
    uint32_t h_in;
    uint32_t node_cltv_limit, limit_tip;   /* PW-8 step 5, and the tip it was counted from */
    uint64_t sent_at;                /* the record's time: the node may have been asked from then on */
    uint32_t sent_tip;
    uint8_t preimage[32];            /* SUCCEEDED, checked against the hash */
    uint64_t route_fee_msat;
    uint16_t fail_code;              /* FAILED: the code the member's payment is failed back with (PW-22) */
} gz_pay_ext_t;

enum { GZ_PAY_XH_ASKING = 1, GZ_PAY_XH_OPEN, GZ_PAY_XH_OFFERED, GZ_PAY_XH_END };
enum { GZ_PAY_XH_END_SETTLED = 1, GZ_PAY_XH_END_REFUSED, GZ_PAY_XH_END_CANCELLED, GZ_PAY_XH_END_LOSS };

typedef struct {                     /* 0x00060018 ext_hold (P10); 0x0006001a ext_hold_add (P11); 0x0006001c ext_hold_end (P12) */
    uint8_t used, state;             /* ASKING: P10 on record, the node not yet asked; OPEN: the string on
                                      * record; OFFERED: P11; END: P12 */
    uint8_t end;                     /* END: GZ_PAY_XH_END_* */
    uint8_t has_dh;
    uint8_t has_preimage;            /* P12 with the preimage */
    uint8_t settled;                 /* HN-4 answered settled */
    uint8_t cancel_due;              /* END without a settle: HN-5 still to be called */
    uint8_t readded;                 /* the offer re-added once after a reconnection forgot it */
    uint8_t out_committed;           /* the offer is in a commitment of the member the host signed */
    uint8_t ready;                   /* the string (or the refusal) is the caller's to send */
    uint32_t ch;
    uint8_t hash[32], secret[32], dh[32], preimage[32];
    uint64_t amt_ext_msat, fee_in_msat;
    uint32_t c_m, c_ext;
    uint64_t expiry_s;
    char inv[GZ_PAY_INV_STR];        /* the hold invoice string (HN-3), once made */
    uint32_t h_ext, h_out;           /* P11 */
    uint64_t accepted_at;            /* when the host saw the public payment accepted */
    uint64_t id;                     /* P11: the HTLC id of the offer toward the member */
    uint8_t onion[GZ_PAY_ONION_LEN]; /* the offer's onion: a retransmission carries it unchanged */
} gz_pay_xhold_t;

typedef struct {
    uint32_t magic;
    uint8_t role;
    gz_pay_inv_t inv[GZ_PAY_MAX_INV];
    gz_pay_outp_t outp[GZ_PAY_MAX_OUTP];
    gz_pay_in_t in[GZ_PAY_MAX_IN];
    gz_pay_fwd_t fwd[GZ_PAY_MAX_FWD];
    uint64_t seq;                    /* the batches this engine has saved (the host's guard, H22) */
    uint8_t h22_stale;               /* the host restored with records its guard does not prove current
                                      * (SL2-C3c): bit k channel k's commitments, GZ_PAY_H22_RECORDS the
                                      * payment records. Every gz_pay_restore of a host sets every bit;
                                      * only gz_pay_restored with this host's guard clears them */
    uint8_t h22_behind;              /* the bits a guard of this host proved behind: they stay set,
                                      * whatever guard is shown later */
    uint8_t instance[32];            /* the host's: drawn at gz_pay_init, names its records in its guard */
    /* Part 2 (journal.md 9.3) */
    gz_pay_quote_t quote[GZ_PAY_MAX_QUOTE];
    gz_pay_ext_t ext[GZ_PAY_MAX_EXT];
    gz_pay_xhold_t xhold[GZ_PAY_MAX_XHOLD];
} gz_pay_persist_t;

#define GZ_PAY_H22_RECORDS 0x80u
/* one bit per channel below GZ_PAY_H22_RECORDS (rev2nd202 N-4) */
_Static_assert(GZ_PAY_MAX_CH <= 7u, "h22_stale has 7 channel bits");

/* ---- what to do, in order ---- */

/* the records a SAVE carries, besides the channel engine's (GZ_CHE_REC_*) */
#define GZ_PAY_REC_INVOICE    0x0100u   /* P1 */
#define GZ_PAY_REC_PAYMENT    0x0200u   /* P2, and its later states */
#define GZ_PAY_REC_PAYMENT_IN 0x0400u
#define GZ_PAY_REC_FORWARD    0x0800u   /* P3 */
#define GZ_PAY_REC_PREIMAGE   0x1000u   /* P4 */
#define GZ_PAY_REC_RESOLVED   0x2000u   /* P7 */
/* Part 2 (journal.md 9.3) */
#define GZ_PAY_REC_EXT_PAY      0x4000u    /* P8, 0x00060014 */
#define GZ_PAY_REC_EXT_RESULT   0x8000u    /* P9, 0x00060016 */
#define GZ_PAY_REC_EXT_HOLD     0x10000u   /* P10, 0x00060018 */
#define GZ_PAY_REC_EXT_HOLD_ADD 0x20000u   /* P11, 0x0006001a */
#define GZ_PAY_REC_EXT_HOLD_END 0x40000u   /* P12, 0x0006001c */

/* The journal type of a batch whose SAVEs carried `records` (the OR of
 * every SAVE of one call; journal.md 9.2, 9.3). A batch with any of P8 to
 * P12 takes that record's type, before the unanchored payment_in and
 * resolved, so it is always anchored (review A of #285, L-1); a batch with
 * none of them maps as before 9.3. 0x00060010 (payment_state) when no
 * P-record is in it. */
uint32_t gz_pay_record_type(uint32_t records);

/* GZ_PAY_ACT_FORCE (the host, PM-13, PM-D10): channel `ch` has reached the
 * host's go-on-chain deadline for a payment it must resolve on chain. The
 * caller starts the host's forced exit of that member at once (exit
 * engine; on-chain claims are SL2-D3b). Signalled at every step while the
 * condition holds (a restart loses nothing): the caller treats a repeat for
 * a channel it is already forcing as done. */
/* GZ_PAY_ACT_EXT (the host's, Part 2): a hold invoice the member asked for on
 * channel `ch` is made, or refused (gz_pay_ext_hold_answer); the caller signs
 * and sends ext_invoice. Its records were saved by an earlier SAVE. */
enum { GZ_PAY_ACT_SAVE = 1, GZ_PAY_ACT_SEND, GZ_PAY_ACT_RETURN, GZ_PAY_ACT_FORCE, GZ_PAY_ACT_EXT };

/* A channel message with what the channel engine's structure does not
 * carry: the onion (update_add_htlc) and the failure (update_fail_htlc; the
 * stand-in for BOLT 4's encrypted reason, SL2-C4b). */
typedef struct {
    gz_che_msg_t m;
    uint16_t fail_code;
    uint8_t has_onion;
    uint8_t onion[GZ_PAY_ONION_LEN];
} gz_pay_wire_t;

typedef struct {
    uint8_t kind;
    uint32_t ch;                     /* SAVE: the channel whose records it carries (if any); SEND: the channel */
    uint32_t records;                /* SAVE: GZ_CHE_REC_* | GZ_PAY_REC_* */
    gz_pay_wire_t w;                 /* SEND */
} gz_pay_act_t;

typedef struct {
    uint32_t n;
    gz_pay_act_t act[GZ_PAY_MAX_ACT];
} gz_pay_out_t;

/* ---- the engine ---- */

typedef struct {
    gz_pay_config_t cfg;
    gz_pay_persist_t p;
    uint32_t tip;                    /* the wallet's chain tip */
    uint64_t now;                    /* wall time, s */
    /* local-api.md 4.10 IL-5 step 1: the lock is due. Memory only: a start
     * is locked, so a frozen engine never needs it saved (gz_pay_freeze) */
    uint8_t frozen;
    uint64_t restored_at;            /* gz_pay_set_restored */
    /* rule 9 off only: a learned preimage held in memory until the next
     * S2 of ch_out (the loss P4 prevents); never set otherwise */
    uint8_t late_pre[GZ_PAY_MAX_FWD];      /* 1 held, 2 its S2 passed: on record at the next call */
    uint64_t late_own_n[GZ_PAY_MAX_FWD];
    uint8_t late_val[GZ_PAY_MAX_FWD][32];
    /* Part 2, memory only. A record saved in this call is not acted on
     * before the caller has run the call's SAVE: the node is called at the
     * next call (P8 before HN-1, P10 before HN-3, P12 before HN-4). An
     * ext_pay is paid (HN-1) only by the run that made it; after a restart
     * its payment is only tracked (D-s5p2-7) */
    uint8_t ext_fresh[GZ_PAY_MAX_EXT], ext_mine[GZ_PAY_MAX_EXT], ext_called[GZ_PAY_MAX_EXT];
    uint8_t xh_fresh[GZ_PAY_MAX_XHOLD];
    gz_che_out_t scratch;            /* one channel call's actions */
    /* J-1 (journal.md 9.2a): the claim ladder of the call's one release that
     * needs one (scratch.j1 points here at each release); the node reads it
     * through the batch port before the call returns */
    gz_che_ladder_t ladder;
} gz_pay_t;

gz_pay_err_t gz_pay_init(gz_pay_t *p, const gz_pay_config_t *cfg);
/* After a restart: the records of the last batch saved; the channel engines
 * restored by the caller from the same batch. */
gz_pay_err_t gz_pay_restore(gz_pay_t *p, const gz_pay_config_t *cfg, const gz_pay_persist_t *saved);
/* The same node's own records again, H22 untouched: a start from its own
 * journal that is not a restore (journal.md 8.3's mark and guard files
 * proved it neither cut back nor rolled back), or a new channel set on a
 * live engine (a channel opened: `saved` is a copy of its own state, not
 * p->p). The H22 status is the saved one: a block, and what a guard proved
 * behind, stay; nothing is re-armed. `saved` NULL: none was ever saved, so
 * no record can be behind, and a host over channels that already hold a
 * commitment is not blocked (R2-2 is a restore's case). A restore uses
 * gz_pay_restore (or gz_pay_init with no records) and gz_pay_restored. */
gz_pay_err_t gz_pay_reload(gz_pay_t *p, const gz_pay_config_t *cfg, const gz_pay_persist_t *saved);
/* The wallet's tip and clock; kept until the next call. */
void gz_pay_set_env(gz_pay_t *p, uint32_t tip, uint64_t now);
/* The member's (PM-4a): this wallet was restored from a backup at `at`, Unix seconds (0: never;
 * UINT64_MAX: restored, but not known when, so every invoice is refused), the latest time where there are several.
 * What it paid after the backup is not on record, and every invoice it can have paid expires at most
 * GZ_PAY_EXPIRY_MAX_S after `at` by the clock that paid, which may have run ahead: one that expires within that and
 * GZ_PAY_RESTORE_SLACK_S is refused, GZ_PAY_WHY_MAYBE_PAID. Kept in memory
 * only: the caller says it again after every gz_pay_init, gz_pay_restore and gz_pay_reload. */
void gz_pay_set_restored(gz_pay_t *p, uint64_t at);

/* ---- the host's restore guard (safety-rule.md H22; payment.md 9, 11; SL2-C3c) ----
 *
 * A host restored from a backup, or one that lost its journal, publishes
 * no commitment of its own and forces no member out unless it can show
 * that commitment to be its latest co-signed one, and forwards and fulfils
 * nothing until its records are shown current: a forward or a
 * forward_preimage newer than the backup may be missing. The proof is the
 * guard: what the host's last batch held, written with every batch to a
 * copy outside the journal (its own tower, watchtower.md 7.3). Members
 * never rely on it.
 *
 * Fail closed (rev2nd202 M-2): every gz_pay_restore of a host, whatever it
 * was restored from, starts blocked, and only gz_pay_restored with a guard
 * of this same host clears the block. A normal restart from the host's
 * own journal shows its guard the same way, or, where the guard copy is
 * not kept yet, takes its records with gz_pay_reload: a start that is not a
 * restore has its journal proved current by journal.md 8.3's mark and guard
 * files (rev206b M-1), and keeps the saved block. gz_pay_init of a host over
 * channel engines that already hold a commitment of its own starts
 * blocked too, for good: its new instance matches no guard (R2-2).
 *
 * While blocked the host signs and revokes nothing (R2-1): gz_pay_recv
 * and gz_pay_commit return GZ_PAY_E_STATE and touch no channel (the
 * message is dropped), so the frozen guard copy is never below a
 * commitment the host revoked. gz_pay_reconnect still works: it only sends
 * channel_reestablish, which shows the member where the host stands. Once
 * gz_pay_restored lifts the block, the caller reconnects every channel. */
typedef struct {
    uint8_t instance[32];            /* the host's records (gz_pay_persist_t.instance) */
    uint8_t host_id[33];             /* the host's long-term key */
    uint32_t n_ch;
    uint64_t seq;                    /* the engine's batches saved */
    uint64_t own_n[GZ_PAY_MAX_CH];   /* each channel's latest own commitment co-signed; GZ_CHE_NONE none */
    uint8_t funding_txid[GZ_PAY_MAX_CH][32];   /* each channel's funding outpoint */
    uint32_t funding_vout[GZ_PAY_MAX_CH];
} gz_pay_guard_t;

/* What the guard copy must hold after the batch being written. Returns 1:
 * write it; 0: write nothing (a member, or a host not proved current: it
 * must never vouch for its own unproven records). The copy belongs to one
 * host: it keeps, number by number, the larger of what it holds and this
 * only for the same instance, host_id and channels, and never replaces a
 * copy of another identity. Write order (rev2nd202 L-2): the copy MUST be
 * durable before anything after the batch is sent, above all before a
 * revoke_and_ack; a failed write stops the host. */
int gz_pay_guard(const gz_pay_t *p, gz_pay_guard_t *g);
/* The host, after gz_pay_restore: compare with the guard (NULL: none was
 * found). The guard must name this host's instance, host_id, channel count
 * and funding outpoints; otherwise nothing is proved and everything stays
 * blocked. A guard of this host recomputes the block: whatever it shows
 * behind (a higher seq, or a channel's later commitment) is blocked for
 * good and saved (one SAVE); everything else is lifted. A guard older than
 * the records proves them current (its later writes were lost before
 * anything was sent). A member: GZ_PAY_E_ARG. */
gz_pay_err_t gz_pay_restored(gz_pay_t *p, const gz_pay_guard_t *g, gz_pay_out_t *out);
/* Whether this node may publish its own latest commitment of channel `ch`
 * (also the channel engine's gz_che_may_close), or force that member out
 * with it (H6). */
int gz_pay_may_publish(const gz_pay_t *p, uint32_t ch);
int gz_pay_may_force(const gz_pay_t *p, uint32_t ch);

/* ---- payment states (local-api.md 17; payment.md 10; SL2-C5) ----
 *
 * What the person sees of a payment, derived from the records the journal
 * holds and the tip alone: an engine restored from its last batch shows
 * the same. */
enum { GZ_PAY_ST_PENDING = 1, GZ_PAY_ST_DONE, GZ_PAY_ST_FAILED, GZ_PAY_ST_STUCK };

typedef struct {
    uint8_t state;
    uint8_t may_need_chain;          /* stuck: held past its expected time; the chain may be needed */
    uint32_t back_by;                /* the block by which it is back, or claimed; 0 none shown */
    uint8_t why;                     /* the payer's failed: local-api.md 17's reason */
    uint16_t fail_code;              /* failed: the BOLT 4 code, 0 none */
    uint64_t amount_msat;
} gz_pay_view_t;

/* The payer's payment of `request_id`: pending (back_by h_in) until its
 * removal is irrevocably committed, then done (P6, the preimage on record)
 * or failed; stuck from h_in − A. The host's own payment (15a) is never stuck
 * and shows no back_by (HP-10). GZ_PAY_E_STATE: no such request. */
gz_pay_err_t gz_pay_view_sent(const gz_pay_t *p, const uint8_t request_id[GZ_PAY_REQ_LEN], gz_pay_view_t *v);
/* The payee's payment of the invoice with `hash`: pending once an incoming
 * payment is in the log (back_by gz_pay_claim_date once released), done
 * once the fulfil's removal is irrevocably committed (PM-17), stuck with
 * may_need_chain and no back_by once gz_pay_ended says so, failed when
 * the last one on record was failed back (a refused add leaves no record);
 * stuck, with may_need_chain, from go_on_chain_by(h) − A to that date
 * inclusive, while its own route is open; once the tip has passed that date
 * (or it is 0) it stays pending, the
 * host going first (I-2). GZ_PAY_E_STATE: no payment of it yet. */
gz_pay_err_t gz_pay_view_received(const gz_pay_t *p, const uint8_t hash[32], gz_pay_view_t *v);
/* The member's channel `ch`: what it can send now (its balance net of the
 * payments it offered) and still receive (PM-3's room, as gz_pay_invoice
 * checks it); both 0 on a channel that fails L1 (local-api.md 17, GET
 * /payments `channel`). */
void gz_pay_amounts(const gz_pay_t *p, uint32_t ch, uint64_t *can_send_sat, uint64_t *can_receive_sat);
/* exit.md 4.4: go_on_chain_by(h) = h − (B − 1) − (n + 1)·A − M (0 if negative) */
uint32_t gz_pay_go_on_chain_by(uint32_t h, uint32_t n, uint32_t A, uint32_t B, uint32_t M);
/* The member's date for a released, unremoved incoming payment at `tip`
 * (I-2, fix round 1): go_on_chain_by(h) at its M while its own route is
 * open (tip at or before it, L8b: h >= tip + (n + 1)A + (B - 1) + M; *own 1);
 * once the tip has passed it, or it is 0, the member has
 * no own-route move, since its own commitment would lose the payment to the
 * host's direct timeout (CLAIM-SAFETY 1.4, 1.5): h − A, CE-3's release
 * deadline, and *own 0. `own` may be NULL. */
uint32_t gz_pay_claim_date(uint32_t h, uint32_t tip, uint32_t n, uint32_t A, uint32_t B, uint32_t M, int *own);
/* D-heldpay-7: 1 once an incoming payment of expiry h, on a channel this run does not have, is over at `tip`. The
 * channel's output is spent and that is buried, in block over_at (0: not so, or not known), and since the later of that
 * block and h the host has had A blocks for its timeout spend to confirm and B for its burial. */
int gz_pay_ended(uint32_t h, uint32_t tip, uint32_t over_at, uint32_t A, uint32_t B);

/* attention (local-api.md 11.4) */
#define GZ_PAY_ATT_HOST_RESTORE_UNPROVEN 0x01u   /* the host's records are not proved current (H22) */
uint32_t gz_pay_attention(const gz_pay_t *p);

/* ---- formulas (exit.md 4.4; payment.md 2, 3, 5) ---- */

/* L8b, the member's own route: (n + 1)·A + (B − 1) + M */
uint32_t gz_pay_final_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M);
/* L8a, the acceptance floor (I-2, fix round 1; payment.md section 0): the
 * host's H18 delta toward the member plus the release margin R = A,
 * (n + 1)·A + (B − 1) + M_host + A. The member commits and releases only
 * while h ≥ tip + L8a, so its last move is A blocks before the host's
 * forced-exit date toward it, go_on_chain_by(h) at M_host (PM-13). It is
 * also the host's least outgoing expiry (PM-10 step 7), so whatever expiry
 * a payer writes, the host's date is at least A blocks after the offer and
 * the member fails the payment back A blocks before it */
uint32_t gz_pay_accept_delta(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host);
/* PM-2 (I-2): c = L8a + FINAL_SLACK (= A) = (n + 1)·A + (B − 1) + M_host +
 * 2A. The member's M_spike is left out: it covers only the member's own
 * route, which a payment needs no longer (the host goes first). An honest
 * payer (h = tip + c + PAD) leaves the host A + FINAL_SLACK + PAD = 15 blocks
 * before its date and the member 9 to settle (D-claim2-1) */
uint32_t gz_pay_invoice_c(uint32_t n, uint32_t A, uint32_t B, uint32_t M_host);
/* PM-10 step 7: the host's incoming delta, (n(payer) + 2)·A + (B − 1) + M_host */
uint32_t gz_pay_in_delta(uint32_t n_payer, uint32_t A, uint32_t B, uint32_t M_host);
/* PM-7: the floor of fwd_delta, (D_max + 5)·A + (B − 1) + M_host + D, D
 * the claim delay of the host's HTLC-timeout toward the member
 * (gz_ch_claim_delay(claim_delay): 0 the default; CLAIM-SAFETY 1.4, CE-1:
 * the host's timeout waits D blocks after its commitment, so its delta
 * toward members grows by D). 0 for a claim delay gz_ch_claim_delay
 * refuses. */
uint32_t gz_pay_fwd_delta_min(uint32_t d_max, uint32_t A, uint32_t B, uint32_t M_host, uint32_t claim_delay);
/* PM-10 step 7 with CE-1: the incoming delta of a payment forwarded to a
 * member, gz_pay_in_delta plus D of the outgoing channel (0 for a refused
 * claim delay, which the caller treats as a failure). */
uint32_t gz_pay_in_delta_member(uint32_t n_payer, uint32_t A, uint32_t B, uint32_t M_host, uint32_t claim_delay);
/* PM-6: the fee on amt_out, msat */
uint64_t gz_pay_fee_msat(uint64_t amt_out_msat, uint32_t base_msat, uint32_t ppm);

/* ---- the payee (SL2-C1) ---- */

typedef struct {                     /* the fields the invoice string carries (PM-2) */
    uint8_t hash[32], secret[32];
    uint8_t has_secret;              /* bolt11_decode's has_payment_secret */
    uint64_t amount_msat;
    uint32_t c;
    uint64_t expires_at;
    uint8_t payee_id[33];            /* node_key(ch) */
    uint8_t host_id[33];             /* the route hint's one hop */
    uint64_t scid;                   /* alias(ch) */
    uint32_t fee_base_msat, fee_ppm;
    uint32_t cltv_expiry_delta;      /* fwd_delta */
} gz_pay_invoice_t;

/* A new invoice on channel slot `ch`: the preimage and payment_secret from
 * the secret class, `c` per PM-2, the `invoice` record (P1) saved, then
 * RETURN: `inv` may be shown only after the actions up to RETURN are done.
 * Refused (`why`) on a channel that fails L1, on a path with a larger
 * relative delay, or above what the channel can receive (PM-3). */
gz_pay_err_t gz_pay_invoice(gz_pay_t *p, uint32_t ch, uint64_t amount_msat, uint64_t expires_in_s,
                            gz_pay_invoice_t *inv, uint8_t *why, gz_pay_out_t *out);

/* ---- the payer (SL2-C2) ---- */

/* POST /payments for a decoded invoice (PM-4's codec checks are the
 * caller's: network, signature, features): the payer's checks, then
 * `payment_out` (P2) saved, then update_add_htlc. A `request_id` already on
 * record returns its payment and sends nothing; so does an invoice already
 * paid or pending (`why` GZ_PAY_WHY_ALREADY_PAID). `routing_limit_msat` is the
 * person's fee limit. With all GZ_PAY_MAX_OUTP records in use and none that may
 * be forgotten (PM-4a): GZ_PAY_E_FULL, `why` GZ_PAY_WHY_RECORDS_FULL. Whatever
 * refuses leaves every record as it was. */
gz_pay_err_t gz_pay_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                         const gz_pay_invoice_t *inv, uint64_t routing_limit_msat, uint8_t *why, gz_pay_out_t *out);
/* PM-4's checks alone, as gz_pay_send runs them, with nothing saved or
 * sent (local-api.md 17, POST /payments/decode's `can_pay` and `reason`):
 * GZ_PAY_OK with the amount it would take from the channel (the invoice's
 * plus the fee, rounded up to the satoshi), or GZ_PAY_E_REFUSED with `why`.
 * An invoice already paid or pending: refused, GZ_PAY_WHY_ALREADY_PAID; no
 * record free: refused, GZ_PAY_WHY_RECORDS_FULL. */
gz_pay_err_t gz_pay_check(const gz_pay_t *p, uint32_t ch, const gz_pay_invoice_t *inv, uint64_t routing_limit_msat,
                          uint8_t *why, uint64_t *amt_in_sat);
/* What a person refused with GZ_PAY_WHY_RECORDS_FULL waits for, either payer: a payment is taken again once a
 * pending one ends, or once the clock has reached `expires_at` and the tip `block`, whichever comes first. */
typedef struct {
    uint32_t pending;                /* payments still pending: each holds its record until it ends */
    uint64_t expires_at;             /* Unix seconds; with `block`, the record free first. 0: none is free by waiting */
    uint32_t block;
} gz_pay_wait_t;
void gz_pay_records_wait(const gz_pay_t *p, gz_pay_wait_t *w);
/* The payment of `request_id`, or NULL. */
const gz_pay_outp_t *gz_pay_payment(const gz_pay_t *p, const uint8_t request_id[GZ_PAY_REQ_LEN]);

/* ---- the host pays a member's invoice (payment.md 15a, HP-1 to HP-10) ----
 *
 * A payment that starts at the host: from the host's own side of channel
 * slot `ch` to the member of that channel, for an invoice that member made
 * for that channel (its node key, this host, the channel's alias: HP-3).
 * No route and no fee: the amount that leaves the host's side is the
 * invoice's. The checks in order (HP-2 to HP-6), then `payment_out` (P2)
 * saved, then update_add_htlc; the member checks the payment as any other
 * (PM-14) and the channel engine keeps the zero-balance gate, L5, the count
 * and the host's floor as for every offer of the host. On top, the member's
 * sum with this payment stays at or below UNPROTECTED_MAX (HP-4).
 *
 * Refused (`why`), with nothing saved and nothing sent, or GZ_PAY_E_STATE
 * (not now: a restored host not proved current, H22; a version taken back
 * at a refusal, channel.md 7.4). A `request_id` on record returns its
 * payment and sends nothing; so does an invoice already paid or pending
 * (`why` GZ_PAY_WHY_ALREADY_PAID). The record is the payer's: gz_pay_payment
 * and gz_pay_view_sent show it.
 *
 * A paid invoice is never paid again (HP-7). Its record is kept until the
 * invoice has expired by the clock and the payment's expiry block has passed,
 * and its expiry stays on record after that: an invoice expiring no later is
 * refused as expired even if the clock is set back. With all GZ_PAY_MAX_OUTP
 * records pending, or paid and still kept, the host pays nothing:
 * GZ_PAY_E_FULL, `why` GZ_PAY_WHY_RECORDS_FULL. The proof rests on `inv`
 * naming the expiry its member signed: the caller decodes the invoice and
 * checks its signature (nothing here does).
 *
 * Only this call starts such a payment, and no message of a peer leads to
 * it: the caller is the host's own local command (HP-2). */
gz_pay_err_t gz_pay_host_send(gz_pay_t *p, uint32_t ch, const uint8_t request_id[GZ_PAY_REQ_LEN],
                              const gz_pay_invoice_t *inv, uint8_t *why, gz_pay_out_t *out);

/* ---- every role ---- */

/* A message from the peer on channel slot `ch`, then whatever the node does
 * next. GZ_PAY_E_CHANNEL: the channel engine's error in `che`. */
gz_pay_err_t gz_pay_recv(gz_pay_t *p, uint32_t ch, const gz_pay_wire_t *w, gz_che_err_t *che, gz_pay_out_t *out);
/* commitment_signed on `ch` when there is something to sign. */
gz_pay_err_t gz_pay_commit(gz_pay_t *p, uint32_t ch, gz_pay_out_t *out);
/* A new connection on `ch` (channel_reestablish). */
gz_pay_err_t gz_pay_reconnect(gz_pay_t *p, uint32_t ch, gz_pay_out_t *out);
/* What the node does on its own: at a start, a new block, a reconnection,
 * a copy's acknowledgement (payment.md 9). */
gz_pay_err_t gz_pay_tick(gz_pay_t *p, gz_pay_out_t *out);

/* ---- the lock's freeze and holds (local-api.md 4.10 IL-4, IL-5; B0-4, B0-13) ---- */

/* IL-5 step 1 and step 3, the member's: while frozen, no secret is released
 * (a release already on record stays final and is sent again after a
 * reconnection, with no new record), no payment is offered (gz_pay_send
 * refuses, GZ_PAY_WHY_LOCKING), and every incoming payment whose secret is
 * not released is failed back as soon as it is irrevocably committed (at
 * once for one already committed, and for an add the host sends again after
 * a reconnection). Takes effect at the next gz_pay_tick or gz_pay_recv. */
void gz_pay_freeze(gz_pay_t *p, int on);

/* H3 (a): one released incoming payment the host has not removed. */
typedef struct {
    uint32_t ch;                     /* the channel slot */
    uint64_t id;                     /* the channel payment id (the host's counter) */
    uint64_t amount_sat;
    uint32_t h;                      /* its expiry, cltv */
    uint32_t go_on_chain_by;         /* the member's date, gz_pay_claim_date: exit.md 4.4's
                                      * go_on_chain_by(h) while its own route is open, else h − A (I-2) */
    uint8_t hash[32];
} gz_pay_hold_t;

/* The member's released, unremoved incoming payments (H3 a), in record
 * order, at most `cap`; the count of all of them is returned. A payment
 * stays here until its record ends (the removal irrevocably committed):
 * passing h never ends it (IL-4). On a channel this run does not have it
 * ends by gz_pay_ended (D-heldpay-7), and its record and secret stay until
 * their places are needed. */
uint32_t gz_pay_holds(const gz_pay_t *p, gz_pay_hold_t *out, uint32_t cap);
/* The member's incoming payments that are committed or in the log but whose
 * secret is not released and whose fail-back has not been taken yet: what
 * IL-5 step 3 waits for, at most PREFREEZE_S (IL-D16); none that
 * gz_pay_ended ends. */
uint32_t gz_pay_unreleased_in(const gz_pay_t *p);

#ifdef __cplusplus
}
#endif

#endif
