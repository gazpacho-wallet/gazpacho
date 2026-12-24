#ifndef GAZPACHO_WALLET_TX_H
#define GAZPACHO_WALLET_TX_H

/*
 * gazpacho_wallet_tx: on-chain wallet transactions (first cut, Slice 1).
 *
 *   transactions (serialise, parse, txid, weight)  ->  BIP 341 key-path
 *   signature hash  ->  BIP 86 key-path signing  ->  fees and coin selection
 *   ->  the factory funding, held until it is explicitly released
 *
 * The specification, the tests and the decisions are in docs/notes/wallet-tx.md.
 * Like gazpacho_wallet_keys, this library does no I/O, reads no randomness,
 * allocates nothing and keeps no global state.  Every function returns
 * GZT_OK (0) or a gzt_err.  Outputs are only meaningful on GZT_OK.
 * Mainnet cannot be named: gzt_network has no mainnet value.
 */

#include <stddef.h>
#include <stdint.h>

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>

#include "gazpacho/wallet_keys.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GZT_OK = 0,
    GZT_ERR_ARG = 1,         /* NULL, value out of range, inconsistent arguments */
    GZT_ERR_MAINNET = 2,     /* mainnet was asked for; this version refuses it */
    GZT_ERR_PARSE = 3,       /* the bytes are not a canonical transaction */
    GZT_ERR_LIMIT = 4,       /* well formed so far, but beyond this library's caps */
    GZT_ERR_SCRIPT = 5,      /* destination not accepted (funding: P2TR only) */
    GZT_ERR_DUST = 6,        /* amount below the dust limit of its script */
    GZT_ERR_FEE_CEILING = 7, /* the rate or the real fee rate is above the caller's ceiling */
    GZT_ERR_FUNDS = 8,       /* the coins cannot pay the amount and the fee */
    GZT_ERR_KEY = 9,         /* a key could not be derived, or does not match the script */
    GZT_ERR_SIGN = 10,       /* signing, or verifying the new signature, failed */
    GZT_ERR_STATE = 11,      /* funding: not built yet, or not the txid asked for */
    GZT_ERR_BUFFER = 12,     /* the output buffer is too small */
    GZT_ERR_INTERNAL = 13    /* a self-check failed; report it */
} gzt_err;

/* A fixed description.  Never NULL, never contains key material. */
const char *gzt_err_text(gzt_err e);

/* ---- networks: no mainnet value, and 0 is not a network ------------------- */

/* A struct, not an enum, so that it cannot be mixed up with gzw_network or
   gz_network (both enums, both with mainnet as 0) or with a plain number:
   any such mix-up is a compile error, whatever the warning flags. */
typedef struct { uint8_t id; } gzt_network;

/* Compound literals in C; aggregate initialisation in C++ (C++11), where a
   compound literal is not standard.  Tested from C++ by wallet_tx_header_cxx. */
#ifdef __cplusplus
#define GZT_NET_(id) (gzt_network{id})
#else
#define GZT_NET_(id) ((gzt_network){id})
#endif
#define GZT_NET_SIGNET GZT_NET_(1)
#define GZT_NET_TESTNET3 GZT_NET_(2)
#define GZT_NET_TESTNET4 GZT_NET_(3)
#define GZT_NET_REGTEST GZT_NET_(4)

static inline int gzt_network_eq(gzt_network a, gzt_network b) { return a.id == b.id; }

/* "signet", "testnet", "testnet4", "regtest".  "mainnet" is GZT_ERR_MAINNET,
   anything else GZT_ERR_ARG. */
gzt_err gzt_network_from_name(const char *name, gzt_network *out);
/* The key library's value for a network; GZT_ERR_ARG for any other id. */
gzt_err gzt_network_to_keys(gzt_network net, gzw_network *out);

/* ---- amounts and fee rates ------------------------------------------------ */

#define GZT_MAX_MONEY UINT64_C(2100000000000000)

/* A fee rate in satoshi per 1000 virtual bytes.  A struct so that it cannot
   be passed where an amount is expected, or the other way round. */
typedef struct { uint64_t sat_per_kvb; } gzt_feerate;

/* The project's rate for test networks: 0.1 sat/vB. */
#define GZT_FEERATE_TEST_DEFAULT_SAT_PER_KVB UINT64_C(100)
/* Largest rate accepted anywhere (100,000 sat/vB); keeps products in range. */
#define GZT_FEERATE_MAX_SAT_PER_KVB UINT64_C(100000000)

/* ceil(vsize * rate / 1000).  Requires rate <= GZT_FEERATE_MAX_SAT_PER_KVB
   and vsize <= 1,000,000; otherwise returns UINT64_MAX. */
uint64_t gzt_fee_for_vsize(gzt_feerate rate, uint64_t vsize);

/* The only way a rate reported by a chain server becomes a gzt_feerate.
   Refuses (GZT_ERR_FEE_CEILING) a rate above the caller's ceiling; refuses
   (GZT_ERR_ARG) a rate of 0 or a ceiling of 0 or above the maximum. */
gzt_err gzt_feerate_from_server(uint64_t server_sat_per_kvb, gzt_feerate ceiling,
                                gzt_feerate *out);

/* 1 if script is a witness program: OP_0 with a 20- or 32-byte push, or
   OP_1..OP_16 with a 2- to 40-byte push.  OP_RETURN and legacy scripts are 0. */
int gzt_is_witness_program(const uint8_t *script, size_t len);

/* Dust limit of an output paying a witness program, as Bitcoin Core computes
   it at 3 sat/vB: (8 + 1 + len + 67) * 3.  0 if not a witness program. */
uint64_t gzt_dust_limit(const uint8_t *script, size_t len);

/* ---- transactions --------------------------------------------------------- */

#define GZT_MAX_INPUTS 64
#define GZT_MAX_OUTPUTS 16
#define GZT_MAX_SCRIPT 128
#define GZT_MAX_WITNESS_ITEMS 4
#define GZT_MAX_WITNESS_ITEM 80

typedef struct {
    uint16_t len;
    uint8_t data[GZT_MAX_WITNESS_ITEM];
} gzt_witness_item;

typedef struct {
    uint8_t prev_txid[32];   /* internal byte order, as in the serialisation */
    uint32_t prev_vout;
    uint16_t script_sig_len;
    uint8_t script_sig[GZT_MAX_SCRIPT];
    uint32_t sequence;
    uint8_t witness_count;
    gzt_witness_item witness[GZT_MAX_WITNESS_ITEMS];
} gzt_txin;

typedef struct {
    uint64_t value;
    uint16_t script_len;
    uint8_t script[GZT_MAX_SCRIPT];
} gzt_txout;

typedef struct {
    uint32_t version;        /* the 4 bytes as an unsigned number */
    uint32_t n_in, n_out;
    gzt_txin in[GZT_MAX_INPUTS];
    gzt_txout out[GZT_MAX_OUTPUTS];
    uint32_t locktime;
} gzt_tx;

/* Largest serialisation of a gzt_tx (bounded by the caps). */
#define GZT_MAX_TX_BYTES 60000

typedef enum {
    GZT_SER_NO_WITNESS = 1,  /* legacy form: what the txid commits to */
    GZT_SER_WITNESS = 2      /* segwit form if any input has a witness, else legacy */
} gzt_ser_form;

/* Serialise.  GZT_ERR_ARG for counts or lengths outside the caps or n_in or
   n_out of 0; GZT_ERR_BUFFER if cap is too small. */
gzt_err gzt_tx_serialize(const gzt_tx *tx, gzt_ser_form form, uint8_t *out, size_t cap,
                         size_t *len_out);

/* Parse hostile bytes; see the rules in docs/notes/wallet-tx.md section 1.2.
   Whatever is accepted serialises (GZT_SER_WITNESS) to exactly the same
   bytes.  *out is zeroed on failure. */
gzt_err gzt_tx_parse(const uint8_t *raw, size_t len, gzt_tx *out);

/* Double SHA-256 of the legacy form (txid) or of the full form (wtxid), in
   internal byte order.  Reverse for display. */
gzt_err gzt_tx_txid(const gzt_tx *tx, uint8_t out[32]);
gzt_err gzt_tx_wtxid(const gzt_tx *tx, uint8_t out[32]);

/* Weight and virtual size (weight / 4 rounded up). */
gzt_err gzt_tx_weight(const gzt_tx *tx, uint64_t *weight_out, uint64_t *vsize_out);

/* The virtual size of a transaction whose n_in inputs are all taproot
   key-path spends with a 64-byte signature and empty scriptSig, paying to
   n_out outputs with the given script lengths.  0 if out of range. */
uint64_t gzt_keypath_vsize(size_t n_in, const size_t *out_script_lens, size_t n_out);

/* ---- BIP 341 signature hash, key path ------------------------------------- */

/* The output an input spends: needed by the signature hash for every input. */
typedef struct {
    uint64_t amount;
    uint16_t script_len;
    uint8_t script[GZT_MAX_SCRIPT];
} gzt_spent_output;

/* Single SHA-256 of all prevouts, amounts, spent scripts, sequences, outputs. */
typedef struct {
    uint8_t prevouts[32], amounts[32], scripts[32], sequences[32], outputs[32];
} gzt_sighash_parts;

gzt_err gzt_sighash_parts_compute(const gzt_tx *tx, const gzt_spent_output *spent,
                                  gzt_sighash_parts *out);

#define GZT_SIGHASH_DEFAULT 0x00
#define GZT_SIGHASH_ALL 0x01
#define GZT_SIGHASH_NONE 0x02
#define GZT_SIGHASH_SINGLE 0x03
#define GZT_SIGHASH_ANYONECANPAY 0x80
#define GZT_SIGMSG_MAX 256

/* BIP 341 SigMsg(hash_type, 0) for input in_index (without the epoch byte),
   no annex.  spent has tx->n_in entries.  GZT_ERR_ARG for an unknown hash
   type, or SINGLE with no output at in_index. */
gzt_err gzt_sigmsg(const gzt_tx *tx, const gzt_spent_output *spent, uint32_t in_index,
                   uint8_t hash_type, uint8_t out[GZT_SIGMSG_MAX], size_t *len_out);

/* hash_TapSighash(0x00 || SigMsg). */
gzt_err gzt_sighash_keypath(const gzt_tx *tx, const gzt_spent_output *spent,
                            uint32_t in_index, uint8_t hash_type, uint8_t out[32]);

/* ---- signing ------------------------------------------------------------- */

/* Sign input in_index with SIGHASH_DEFAULT.  spent[in_index].script must be
   OP_1 <32 bytes> and equal the x-only key of keypair (from
   gzw_bip86_tweaked_keypair), else GZT_ERR_KEY.  The signature is verified
   against that key, then written as the input's only witness item (64
   bytes).  aux32 is fresh randomness from the caller (BIP 340). */
gzt_err gzt_sign_keypath(const secp256k1_context *ctx, gzt_tx *tx,
                         const gzt_spent_output *spent, uint32_t in_index,
                         const secp256k1_keypair *keypair, const uint8_t aux32[32]);

/* ---- coin selection ------------------------------------------------------- */

/* A coin of this wallet: a BIP 86 output at m/86'/coin'/account'/change/index.
   The account and network are given with the request. */
typedef struct {
    uint8_t txid[32];        /* internal byte order */
    uint32_t vout;
    uint64_t amount;
    uint32_t change;         /* 0 receiving, 1 change */
    uint32_t index;
    uint8_t script[34];      /* OP_1 <output key>, checked against the key when signing */
} gzt_coin;

typedef struct {
    gzt_feerate rate;        /* the rate to pay */
    gzt_feerate ceiling;     /* highest real rate the caller accepts; >= rate */
} gzt_fee_policy;

typedef struct {
    uint32_t n_selected;
    uint32_t selected[GZT_MAX_INPUTS]; /* indexes into the caller's coins, in input order */
    uint64_t total_in;
    uint64_t fee;
    uint64_t vsize;
    int has_change;
    uint64_t change;         /* 0 when has_change is 0 */
} gzt_selection;

/* At most this many coins may be offered to gzt_select_coins (GZT_ERR_LIMIT). */
#define GZT_MAX_COINS 4096

/* Choose coins to pay exactly amount to dest, with a P2TR change output if
   the change would be at least its dust limit.  The rules, in order, are in
   docs/notes/wallet-tx.md section 1.7.  The result does not depend on the
   order of coins.  dest must be a witness program of at least 5 bytes (a
   2-byte program would make a one-input transaction below the 65-byte
   relay minimum).  The real fee rate is at most the ceiling, except that
   the fee is rounded up to a whole satoshi (less than 1 sat over).
   GZT_ERR_LIMIT when the coins would pay but only with more than
   GZT_MAX_INPUTS of them. */
gzt_err gzt_select_coins(const gzt_coin *coins, size_t n_coins, const uint8_t *dest,
                         size_t dest_len, uint64_t amount, gzt_fee_policy fee,
                         gzt_selection *out);

/* ---- the factory funding -------------------------------------------------- */

typedef struct {
    gzt_network net;
    uint32_t account;                /* below 2^31 */
    const uint8_t *funding_script;   /* the factory's output: OP_1 <32 bytes>, nothing else */
    size_t funding_script_len;       /* 34 */
    uint64_t amount;
    uint32_t change_index;           /* change goes to m/86'/coin'/account'/1/change_index */
    gzt_fee_policy fee;
    /* Change indexes already used (for example by coins not offered, such as
       unconfirmed ones).  change_index must not be among them, nor equal the
       change index of any offered coin.  May be NULL when n_used is 0. */
    const uint32_t *used_change_indexes;
    size_t n_used_change_indexes;
    /* H11 (safety-rule.md): with must_spend 1 the funding spends the coin
       must_txid:must_vout, which must be among the offered coins, as its
       first input (input 0), whatever its amount; GZT_ERR_ARG if it is not
       offered, GZT_ERR_FUNDS if no selection with it pays.  0: none. */
    int must_spend;
    uint8_t must_txid[32];
    uint32_t must_vout;
    /* 1: the funding always has a change output (safety-rule.md H16 bumps a
       funding only by a child on it): a selection that would leave change
       below dust takes another coin, or GZT_ERR_FUNDS.  0: as before. */
    int require_change;
    /* 1, with require_change 0 (owner decision 17c, item 1): change when any
       selection can leave it, at least its dust, taking another coin for it;
       a funding without change only when none can.  The change is the host's
       speed-up handle (safety-rule.md H16).  0: the first selection that
       pays, with or without change. */
    int prefer_change;
    /* With prefer_change or require_change, a non-zero rate (Slice 1.5 P9, the
       review of PR 156): the change counts in that first selection only from
       gzt_funding_handle_min at this rate, so that the change can pay for a
       child; a selection that leaves less goes on to the next coin, and then
       to the selection without that need, as above.  0: the dust floor. */
    gzt_feerate handle_rate;
} gzt_funding_request;

typedef struct {
    uint8_t txid[32];        /* internal byte order; the tree spends txid:vout */
    uint32_t vout;           /* always 0 */
    uint64_t amount;
    uint64_t fee;
    uint64_t vsize;
    int has_change;
    uint64_t change;
    uint32_t change_index;
    gzt_selection selection;
} gzt_funding_info;

/* Holds an unsigned funding until it is released.  It contains no signature:
   copying or reading it gives nothing that can be broadcast.  Read `info`;
   the other members are private. */
typedef struct {
    gzt_funding_info info;
    int priv_state;                                /* 0 empty, 1 built */
    gzt_network priv_net;
    uint32_t priv_account;
    gzt_tx priv_tx;                                /* unsigned */
    gzt_spent_output priv_spent[GZT_MAX_INPUTS];
    uint32_t priv_key_change[GZT_MAX_INPUTS];
    uint32_t priv_key_index[GZT_MAX_INPUTS];
} gzt_funding;

/* Select and build; sign every input, verify, check the signed size, then
   throw the signatures away, so that the funding is known to be signable
   and its size and fee are exact.  master must be a master key (depth 0).
   aux32 is fresh randomness.  On failure *out is wiped. */
gzt_err gzt_funding_build(const secp256k1_context *ctx, const gzw_xprv *master,
                          const gzt_funding_request *req, const gzt_coin *coins,
                          size_t n_coins, const uint8_t aux32[32], gzt_funding *out);

/* The funding engine's funds check (local-api 15.2, funds_short): would
   gzt_funding_build with require_change pay `amount` at `fee` from these
   coins?  The same selection, without keys, holds or signing, and with no
   must_spend (an opening or a start has no previous attempt): GZT_OK and
   *out, GZT_ERR_FUNDS (no coins, or not enough with change at least its
   dust), GZT_ERR_LIMIT (enough only with more than GZT_MAX_INPUTS coins),
   or as gzt_select_coins for bad arguments. */
gzt_err gzt_funding_can_plan(const gzt_coin *coins, size_t n_coins, uint64_t amount,
                             gzt_fee_policy fee, gzt_selection *out);

/* The same dry run for a build with prefer_change 1 and the given
   require_change: require_change 1 answers as gzt_funding_can_plan;
   0 answers with change when a selection can leave it, else without, and
   GZT_ERR_FEE_CEILING when the only selection that pays would leave more
   than the ceiling as its fee. */
gzt_err gzt_funding_can_plan_handle(const gzt_coin *coins, size_t n_coins, uint64_t amount,
                                    gzt_fee_policy fee, int require_change, gzt_feerate handle_rate,
                                    gzt_selection *out);

/* The vsize of the child that spends a funding's change whole to one P2TR
   output by the key path: one input, one output (111). */
uint64_t gzt_funding_child_vsize(void);

/* The least change that is a speed-up handle (safety-rule.md H16): a child of
   gzt_funding_child_vsize() spending it whole lifts the funding and the child
   together to `target`, and keeps an output of at least the P2TR dust limit:
   330 + max(0, fee(target, funding_vsize + child) - funding_fee).
   UINT64_MAX when the rate or the sizes are out of range. */
uint64_t gzt_funding_handle_min(gzt_feerate target, uint64_t funding_vsize, uint64_t funding_fee);

/* ---- the speed-up child of a stuck funding (H16; local-api.md 15.7) -------

   What the one child Gazpacho builds for a waiting funding pays: it spends
   the funding's change (the speed-up handle) whole, one input to one P2TR
   output by the key path (gzt_funding_child_vsize()), so that the funding
   and the child together pay `target`.  The funding itself is never replaced
   (its txid is fixed by the signed tree): a second speed-up replaces the
   child, paying the old child's fee plus `incremental` on its own size.
   Arithmetic only; nothing is built or signed here. */
typedef struct {
    uint64_t parent_fee;        /* the funding's fee, sat */
    uint64_t parent_vsize;      /* the funding's vsize, 1 to 1,000,000 */
    uint64_t change_sat;        /* the handle, spent whole */
    gzt_feerate target;         /* the rate asked for the two together */
    gzt_feerate ceiling;        /* the hard ceiling: ten times the funding's rate (15.7) */
    uint64_t replaces_fee;      /* the fee of the child already sent on this handle; 0: none */
    gzt_feerate incremental;    /* the relay's incremental rate, for a replacement */
} gzt_cpfp_request;

typedef struct {
    uint64_t child_vsize, child_fee, child_out;   /* child_out = change_sat - child_fee, at least 330 */
    uint64_t package_fee, package_vsize;
    gzt_feerate package_rate;                     /* floor(package_fee * 1000 / package_vsize) */
} gzt_cpfp_plan;

typedef enum {
    GZT_CPFP_OK = 0,
    GZT_CPFP_ARG,               /* a value out of range */
    GZT_CPFP_ABOVE_CEILING,     /* target above the ceiling: refused whatever the coins */
    GZT_CPFP_NOT_HIGHER,        /* the funding alone already pays target: nothing to lift */
    GZT_CPFP_SHORT              /* the change cannot pay the child and keep 330 sat */
} gzt_cpfp_err;

/* The child's fee: the larger of what lifts the two to `target`, the relay
   floor (0.1 sat/vB) on the child's own size and, for a replacement,
   replaces_fee + fee(incremental, child).  `out` is zeroed unless OK. */
gzt_cpfp_err gzt_cpfp_plan_child(const gzt_cpfp_request *r, gzt_cpfp_plan *out);
/* "ok", "bad_value", "fee_above_ceiling", "rate_not_higher", "change_too_small". */
const char *gzt_cpfp_err_name(gzt_cpfp_err e);

/* Sign and serialise the funding.  Call it after the whole tree is signed.
   Refused (GZT_ERR_STATE) unless f was built, its transaction is within the
   caps, and the txid recomputed from it equals both expect_txid and
   f->info.txid, and its amounts agree with info.  The signatures are made
   here, with aux32 (fresh randomness), and verified; the txid does not
   depend on them.  May be called again (to broadcast again).  On any
   failure out[0..cap) is zeroed. */
gzt_err gzt_funding_release(const secp256k1_context *ctx, const gzw_xprv *master,
                            const gzt_funding *f, const uint8_t expect_txid[32],
                            const uint8_t aux32[32], uint8_t *out, size_t cap,
                            size_t *len_out);

/* ---- for the funding engine's wallet port (composite-node.md 14.1) ------- */

/* The unsigned funding's bytes, without witnesses: what round_propose record
   18 carries and H1 compares.  GZT_ERR_STATE unless f was built and still
   describes it; GZT_ERR_BUFFER if cap is too small. */
gzt_err gzt_funding_unsigned(const gzt_funding *f, uint8_t *out, size_t cap, size_t *len_out);

/* The output input i of the funding spends: its amount and script (H1 checks
   that every one is a witness program).  GZT_ERR_ARG for i past the inputs. */
gzt_err gzt_funding_prevout(const gzt_funding *f, uint32_t i, uint64_t *amount, uint8_t *script,
                            size_t cap, size_t *len_out);

/* The spend-back (composite-node.md 14.3): a version 2 transaction spending
   input i of the funding alone to dest (a witness program of this wallet,
   never the factory's script), paying exactly fee, signed and verified, in
   the segwit form.  Its nSequence signals replacement.  GZT_ERR_DUST if what
   is left is below dest's dust limit; GZT_ERR_SCRIPT for a bad dest.
   max_fee: the most the caller lets it pay, from no field of the journal;
   GZT_ERR_FEE_CEILING above it, or for a max_fee of 0, before signing
   (F2, the boundary review of PR 101). */
gzt_err gzt_funding_spend_back(const secp256k1_context *ctx, const gzw_xprv *master,
                               const gzt_funding *f, uint32_t i, const uint8_t *dest,
                               size_t dest_len, uint64_t fee, uint64_t max_fee, const uint8_t aux32[32],
                               uint8_t *out, size_t cap, size_t *len_out);

/* One input of a funding being adopted: the output it spends, and the path
   of the key that owns it (m/86'/coin'/account'/change/index). */
typedef struct {
    uint64_t amount;
    const uint8_t *script;
    size_t script_len;
    uint32_t change;
    uint32_t index;
} gzt_adopt_input;

/* A funding this wallet built before a restart, held again from its unsigned
   bytes (raw, no witness), the outputs its inputs spend, in input order, and
   its change index (P97-3, review B of PR 97): output 0 pays a P2TR script,
   output 1, if any, is this wallet's change at change_index; every input's
   key derives its script. Signed once, as gzt_funding_build does, to know
   its size and that it can be signed; then gzt_funding_release and
   gzt_funding_spend_back work on it as on a built one. GZT_ERR_ARG for a bad
   transaction or inputs, GZT_ERR_SCRIPT for output 0, GZT_ERR_KEY when a
   script is not this wallet's, GZT_ERR_FEE_CEILING when its fee is above
   `ceiling` for its signed size, checked before anything is signed (a
   journal that was changed cannot get a dear funding signed; the boundary
   review of PR 101). On failure *out is wiped. */
gzt_err gzt_funding_adopt(const secp256k1_context *ctx, const gzw_xprv *master, gzt_network net,
                          uint32_t account, const uint8_t *raw, size_t len, const gzt_adopt_input *ins,
                          size_t n_in, uint32_t change_index, gzt_feerate ceiling, const uint8_t aux32[32],
                          gzt_funding *out);

/* Wipe everything. */
void gzt_funding_wipe(gzt_funding *f);

#ifdef __cplusplus
}
#endif

#endif /* GAZPACHO_WALLET_TX_H */
