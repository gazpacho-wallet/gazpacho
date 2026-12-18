/* Decoding the records that commit a party, before or as the signer signs
 * them (docs/notes/signer-process.md 5.10 P-2). S1-A piece A1a: kind 22, the
 * member's ready, checked before it is signed (part 2) and recorded for C8a
 * (5.11, part 1). Kind 76 is checked in round.c (sg_ack_ok), where the
 * rounds are.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * A ready is signed only when it decodes as a ready of the slot's lobby,
 * names the slot's own factory key (the seat key), and carries the binding
 * of exactly that seat (BD3): TH("gazpacho/bind", scope || factory key ||
 * contribution key) signed by the slot's own contribution key. Until piece
 * A2 moves sign_binding into the signer, the binding is checked by its
 * signature, not by a record of the signer's own (D-s1a1b-2). */
#include "internal.h"
#include "gazpacho/lobby.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* The largest ready this signer records: messages.md 6.4's records, with a design-2 payout script. */
#define SG_READY_MAX 512u

/* The ready in `records` decoded into *m, with a zero stand-in for record 240 in `buf`: 1 if it decodes as
 * a ready of the slot's lobby (the decoder: outer digest = scope). */
static int ready_decode(const sg_slot_t *s, const uint8_t *records, size_t len, uint8_t buf[SG_READY_MAX + 66],
                        gz_lobby_msg_t *m)
{
    /* the lobby's own decoder needs record 240, which the signer appends after signing: a zero stand-in */
    if ((!records && len) || len > SG_READY_MAX) return 0;
    if (len) memcpy(buf, records, len);
    buf[len] = 0xf0;
    buf[len + 1] = 64;
    memset(buf + len + 2, 0, 64);
    return gz_lobby_decode(GZ_KIND_READY, s->slot.scope, buf, len + 66, m) == GZ_DEC_OK;
}

int sg_ready_ok(const gz_signer_t *sg, const sg_slot_t *s, const uint8_t *records, size_t len)
{
    uint8_t buf[SG_READY_MAX + 66], b[32];
    gz_lobby_msg_t m;
    secp256k1_xonly_pubkey xk;
    if (!ready_decode(s, records, len, buf, &m)) return 0;                      /* RULE: a ready, of this lobby */
    if (!m.outer_digest || !m.current_digest || !m.factory_key || !m.bind_by_contribution) return 0;
    if (memcmp(m.factory_key, s->factory_pub, 33) != 0) return 0;               /* the seat key: its own */
    gz_lobby_binding(s->slot.scope, s->factory_pub, s->contribution_pub, b);     /* BD3: this seat's binding */
    return secp256k1_xonly_pubkey_parse(sg->cfg.secp, &xk, s->contribution_xonly) &&
           secp256k1_schnorrsig_verify(sg->cfg.secp, m.bind_by_contribution, b, 32, &xk);
}

void sg_ready_record(sg_slot_t *s, const uint8_t *records, size_t len)
{
    uint8_t buf[SG_READY_MAX + 66];
    gz_lobby_msg_t m;
    if (!s) return;
    /* every kind 22 signed for the slot replaces the last ready, even one that does not decode or name its
     * own key: C8a then has none and refuses, never an older ready's terms (fail closed; fix round 1 L-1) */
    s->have_ready = 0;
    s->ready_version = 0;
    memset(s->ready_current, 0, sizeof s->ready_current);
    s->ready_has_payout = 0;
    memset(s->ready_payout, 0, sizeof s->ready_payout);
    if (!ready_decode(s, records, len, buf, &m)) return;
    /* a ready of this slot's lobby (the decoder: outer digest = scope) naming the slot's own factory key */
    if (!m.outer_digest || !m.current_digest || !m.factory_key || memcmp(m.factory_key, s->factory_pub, 33) != 0) return;
    s->have_ready = 1;
    s->ready_version = m.version;
    memcpy(s->ready_current, m.current_digest, 32);
    s->ready_has_payout = m.payout_script != NULL;
    if (m.payout_script) memcpy(s->ready_payout, m.payout_script, 34);
    else memset(s->ready_payout, 0, 34);
}
