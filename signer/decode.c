/* Decoding the records that commit a party, before or as the signer signs
 * them (docs/notes/signer-process.md 5.10 P-2). S1-A piece A1a, part 1:
 * kind 22, the member's ready, recorded for C8a (5.11).
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * Part 1 records what a ready commits the member to and refuses nothing at
 * sign_envelope: round_open then refuses any creation round whose frozen
 * terms are not those of the member's own last ready signed here (C8a). P-2's
 * refusal of a ready that does not decode, and kind 76's check, come with
 * part 2 (signer-process.md 11.1, A1a). */
#include "internal.h"
#include "gazpacho/lobby.h"

#include <string.h>

/* The largest ready this signer records: messages.md 6.4's records, with a design-2 payout script. */
#define SG_READY_MAX 512u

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
    /* the lobby's own decoder needs record 240, which the signer appends after signing: a zero stand-in */
    if ((!records && len) || len > SG_READY_MAX) return;
    if (len) memcpy(buf, records, len);
    buf[len] = 0xf0;
    buf[len + 1] = 64;
    memset(buf + len + 2, 0, 64);
    if (gz_lobby_decode(GZ_KIND_READY, s->slot.scope, buf, len + 66, &m) != GZ_DEC_OK) return;
    /* a ready of this slot's lobby (the decoder: outer digest = scope) naming the slot's own factory key */
    if (!m.outer_digest || !m.current_digest || !m.factory_key || memcmp(m.factory_key, s->factory_pub, 33) != 0) return;
    s->have_ready = 1;
    s->ready_version = m.version;
    memcpy(s->ready_current, m.current_digest, 32);
    s->ready_has_payout = m.payout_script != NULL;
    if (m.payout_script) memcpy(s->ready_payout, m.payout_script, 34);
    else memset(s->ready_payout, 0, 34);
}
