/* SPDX-License-Identifier: MIT */
/* The diagnostic trace at the transport (spec/diagnostics.md B15a, B15b):
 * net.send, net.recv, net.frame_own, net.link. Used by program/net.c only.
 * Never a key, an address or message bytes: the peer is its 8-byte id,
 * a message its type, size and msg_digest. */
#ifndef GZP_DIAG_NET_H
#define GZP_DIAG_NET_H

#include <stddef.h>
#include <stdint.h>

#include "peers.h"

#include "diag.h"

/* net.send outcomes and net.recv outcomes and reasons, in the type table's order. */
enum { GZPN_SEND_QUEUED, GZPN_SEND_SENT, GZPN_SEND_NO_LINK, GZPN_SEND_TOO_LARGE, GZPN_SEND_RESERVED_KIND,
       GZPN_SEND_FAILED };
enum { GZPN_RECV_DELIVERED, GZPN_RECV_REFUSED, GZPN_RECV_DUPLICATE, GZPN_RECV_UNKNOWN_KIND, GZPN_RECV_TOO_LARGE,
       GZPN_RECV_BAD_ENVELOPE };
enum { GZPN_WHY_NONE = -1, GZPN_WHY_CLOSING, GZPN_WHY_TEST_DROP, GZPN_WHY_START_QUEUE_FULL,
       GZPN_WHY_CLOSED_DURING_START, GZPN_WHY_ENVELOPE_REFUSED, GZPN_WHY_ENVELOPE_IGNORED };
enum { GZPN_LINK_CONNECT_ASKED, GZPN_LINK_CONNECTING, GZPN_LINK_HANDSHAKE_OK, GZPN_LINK_HANDSHAKE_FAILED,
       GZPN_LINK_INIT_OK, GZPN_LINK_INIT_REFUSED, GZPN_LINK_PING_LATE, GZPN_LINK_CLOSED, GZPN_LINK_SEATED,
       GZPN_LINK_UNSEATED };

/* net.send, caused by the runner.carry being carried out (B13). key may be
 * NULL (no peer known). */
void gzpn_send(const uint8_t *key, uint16_t kind, size_t size, int outcome, int raw,
               const uint8_t (*digests)[GZ_PEER_DIGEST_LEN], size_t n_digests);
/* net.recv: a root. Returns its ref; with set_root, the next step's cause. */
gzd_ref_t gzpn_recv(const uint8_t *key, int have_kind, uint16_t kind, size_t size, int outcome, int why,
                    const uint8_t (*digests)[GZ_PEER_DIGEST_LEN], size_t n_digests, int set_root);
/* net.link: a root; with set_root, the cause of the step it brings. */
gzd_ref_t gzpn_link(const uint8_t *key, int event, int outbound, int have_key_slot, uint32_t key_epoch,
                    uint32_t key_index, int why, int set_root);
/* The transport's on_own callback (net.frame_own; a factory message not
 * delivered is a net.recv). */
void gzpn_own(void *ctx, const gz_peer_frame_t *f);
/* The transport's on_wire callback: the test build's frame log, one line per
 * plaintext message at the transport's queue and decrypt points (6.5). */
void gzpn_wire(void *ctx, const gz_peer_frame_t *f);

#endif
