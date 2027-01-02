/* A channel's terms and dates, from its factory (SL2-B9 B9c, B0-8; docs/notes/d2-open.md 8). Built on tentative
 * owner decisions (2026-12-07). SAFE lane.
 *
 * Every term that decides who can spend what and when has one source: the round the wallet signed (the saved,
 * host-signed proposal and the lobby's host-signed terms), the tree rebuilt from them, and the channel's place in
 * it. None is taken from an opening message, a software default or the clock. The claim delay D is the host-signed
 * terms' (term 44, terms.md 9; D-354-9). What the factory does not sign (the delays W and W_host, and exit.md 4.3's
 * A, B, M and M_host) is the protocol's constant when the channel opens, and is saved with the rest, so that a later
 * build with other constants never re-times an open channel. */
#ifndef GZ_NODE_CHANTERMS_H
#define GZ_NODE_CHANTERMS_H

#include "gazpacho/tree.h"
#include <stddef.h>
#include <stdint.h>

/* The order rule (docs/design-2026-12/SOLO-TREE.md 6): no build rebuilds a solo-tree factory before the piece that
 * loads one raises GZ_TREE_BUILDER_VERSION_MAX to 3 (the switch, with RULE:SOLO_NOT_LOADED and the signer's
 * GZ_SG_SOLO_HOLD). Until then a saved proposal with record 54 gives a channel no terms (chanterms.c), and a member no
 * exit plan and no end-date walk (signslot.c, exitslot.c), in every program; the node's own solo test library
 * (gazpacho_node_test_solo) defines it to 1 to run that code, as the signer's test does with GZ_SG_SOLO_HOLD; no
 * program links that library. Given from outside to a node without the test kinds, a release's, it is a compile error. */
#ifndef GZ_CT_SOLO
#define GZ_CT_SOLO (GZ_TREE_BUILDER_VERSION_MAX >= 3u)
#elif !defined(GZ_TEST_KINDS)
#error "the solo tree's switch outside the test builds' own copies"
#endif

typedef struct {
    uint8_t factory;                /* 1: a factory's; 0: a test build's stand-in, or none (n == 0) */
    /* what is saved (channel_terms field 4, journal.md 9.2) */
    uint8_t d, D;                   /* the member's leaf depth, and the factory's deepest leaf's */
    uint8_t path_seq1;              /* every transaction of the member's path has nSequence 1 (C8, PM-2) */
    uint32_t end_height;            /* E */
    uint32_t rate;                  /* R (term 32), sat/kvB: the tree's rate and commitment 0's */
    uint64_t capacity;              /* chan_amt: channel_sat + P(R), the held leaf's output 0 */
    uint16_t W, W_host;
    uint16_t claim_delay;           /* CE-1's D: the terms' (gz_ct_claim_delay), never a constant of this build */
    uint8_t A, B, M, M_host;
    /* channel.md CN-1a: GZ_TREE_LEAF_FORM_SOLO when the channel is an output of the member's last tree transaction
     * (record 54 = 1 of the signed proposal), and then that output's index there; a leaf pair's are both 0 */
    uint8_t leaf_form, vout;
    /* saved beside it, only when it is not 0 (channel_terms field 6): the reserve the member imposes on the host
     * (terms.md 4.2a), the seat's join record 10. It is the seat's, not the factory's: read once, when the channel
     * opens (gz_ct_from_round), and fixed for its life whatever the seat, the setting or the rate says later */
    uint64_t host_reserve;
    /* worked out from the above alone (gz_ct_finish) */
    uint32_t n;                     /* the steps of the member's path and the commitment: d + 3; in a solo tree
                                     * d + 1 (exit.md 4.4a) */
    uint64_t payout_reserve;        /* P(R) */
    uint32_t min_expiry_delta, accept_delta;   /* L8b and L8a at the member's own depth */
    uint32_t fwd_delta;             /* H18's largest: the deepest leaf's */
    uint32_t force_by, stop_credit; /* exit.md 4.4, the host's dates for this member */
    uint32_t stop_bound;            /* SD-1: E - (B - 1) - n A - M - PAY_STOP */
} gz_ct_t;

#define GZ_CT_PAY_STOP 6u           /* exit.md 4.3's PAY_STOP, signet */
#define GZ_CT_DELAY 144u            /* W and W_host, signet (CH-15, CN-OP-6) */
#define GZ_CT_HEIGHTS 500000000u   /* a lock time from here on is a time, not a height */
#define GZ_CT_RECORD 32u            /* its length */

/* The protocol's constants, into a cleared *t. D is not one: it stays 0, which gz_ct_finish refuses. */
void gz_ct_constants(gz_ct_t *t);
/* Check the saved part and work out the rest: 1, or 0 (nothing to rely on) if a value is out of its bounds or a
 * date would wrap. */
int gz_ct_finish(gz_ct_t *t);
/* The terms of member `m` (from 0) of the tree `t`, rebuilt from proposal `p` whose parameters are `prm`; t's
 * constants are out's own (gz_ct_constants, or a saved channel's). NULL, or why the tree gives none. *leaf: the
 * member's leaf transaction, *kick the transaction it spends (node indexes). In a solo tree *leaf is the member's
 * last tree transaction, whose output out->vout is the channel, and *kick is -1: there is no kickoff (CN-1a). */
const char *gz_ct_of_tree(const gz_tree_t *t, const gz_tree_proposal_t *p, const gz_tree_params_t *prm, uint32_t m,
                          gz_ct_t *out, int *leaf, int *kick);
/* A solo tree is rebuilt from what was saved; whatever rebuilds one holds the saved fee rate, fixed levels and funding
 * amount to the frozen terms `o` of `n` members first, and this is the one place that does (the signing check asks the
 * same, safety-rule.md 3a C8). A tree built, funded and signed at another rate agrees with itself, and its payouts and
 * its channel give the member less than the terms say. GZ_CT_TERMS_NONE: the terms give no solo tree of n members;
 * _DIFFER: one of the three is not theirs; _SAME, with the tree's parameters in *prm. */
enum { GZ_CT_TERMS_NONE = 0, GZ_CT_TERMS_DIFFER, GZ_CT_TERMS_SAME };
int gz_ct_solo_terms(const gz_terms_outer_t *o, uint32_t n, uint64_t rate, uint32_t fixed_levels, uint64_t funding_amount,
                     gz_tree_params_t *prm);
/* D of a factory whose signed terms are `o`, for a channel that has `saved` (0: one being opened). An opening needs
 * terms a member may join under as far as D goes (gz_claim_delay_ok). A channel already open keeps what its terms say
 * without that judgement, so that no later floor takes a channel, and its claims, away from its owner; terms from
 * before the term say GZ_CLAIM_DELAY_BEFORE_TERM. 0: none. The caller compares it with `saved`
 * (gz_ct_same_factory). */
uint16_t gz_ct_claim_delay(const gz_terms_outer_t *o, uint16_t saved);
/* The first height at which this side takes nothing new: the host's host_stop_credit; the member's the earlier of
 * it and its own bound (SD-1's clamp). */
uint32_t gz_ct_stop(const gz_ct_t *t, int member);
void gz_ct_encode(const gz_ct_t *t, uint8_t b[GZ_CT_RECORD]);
int gz_ct_decode(const uint8_t *b, size_t len, gz_ct_t *t);   /* 1, finished; 0 */
/* 1 when the saved terms are of a version above this build's: a later program's (version_mismatch), not damage. */
int gz_ct_newer(const uint8_t *b, size_t len);
/* 1 if both say the same of the factory (every saved term, D among them, but the constants, which are the channel's
 * own). */
int gz_ct_same_factory(const gz_ct_t *a, const gz_ct_t *b);

/* ---- which output the channel is, and its names (channel.md CN-1a, CN-6) ---- */

/* BOLT 2's channel_id of the outpoint (txid in internal order, vout): the txid with its last two bytes XORed with
 * the index, big-endian. Index 0 gives the txid itself, so a leaf pair's id is unchanged. 1, or 0 with id zeroed
 * for an index above 0xffff (no id names it). */
int gz_ct_channel_id(const uint8_t txid[32], uint32_t vout, uint8_t id[32]);
/* The outpoint a channel of terms `t` and id `id` spends: the id with the terms' index taken out again. A channel
 * with no factory terms, or a leaf pair's, is output 0 of the transaction its id names. */
void gz_ct_outpoint(const gz_ct_t *t, const uint8_t id[32], uint8_t txid[32], uint32_t *vout);
/* The channel's payment address, alias(ch) of payment.md 1. A leaf pair's is the first 8 bytes of its id, as it
 * always was. Two channels of one solo transaction share those bytes (their ids differ in the last two only), so a
 * solo channel's is the first 8 bytes of SHA-256("gazpacho/solo-alias" || txid || vout as u32): both sides work
 * it out from the outpoint they hold, and the neighbour's differs. */
uint64_t gz_ct_alias(const gz_ct_t *t, const uint8_t id[32]);
/* Member m's (from 0) place in tree `t`: its channel's outpoint and amount, and the node whose bytes create it
 * (the leaf transaction, or the solo tree's last tree transaction of m). 1, or 0. */
int gz_ct_place(const gz_tree_t *t, uint32_t m, int *node, uint8_t txid[32], uint32_t *vout, uint64_t *amount);

#endif
