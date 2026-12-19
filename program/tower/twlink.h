/* The tower's wire over BOLT 8 (spec/watchtower.md 3.4, TB-S1, TB-P3,
 * TB-M1): init with one chain hash both ways, then type-47999 messages,
 * split into parts and joined again. Used by the tower's listener and by
 * the member's client. Built on tentative owner decisions (2026-12-07). */
#ifndef GZ_TWLINK_H
#define GZ_TWLINK_H

#include <stdint.h>

#include "conn.h"
#include "gazpacho/tower_wire.h"

typedef struct gz_twl {
    gz_conn_t c;
    gz_tww_reasm r;
    uint8_t *in;          /* the last message read (gz_conn's limit) */
    uint8_t *out;         /* a whole message to write */
    unsigned ignored;     /* pings and other messages skipped by gz_twl_recv, for the caller's budget */
} gz_twl;

/* The chain hash of a tower network id (1 signet, 2 testnet4, 3 regtest); NULL otherwise. */
const uint8_t *gz_twl_chain(uint8_t network);

int gz_twl_init(gz_twl *l);   /* zeroes and allocates; 0 or -1 */
void gz_twl_close(gz_twl *l); /* closes the connection, frees everything */

/* Both sides: send our init and read the peer's; -1 unless it names exactly our chain. */
int gz_twl_hello(gz_twl *l, uint8_t network);
/* Encode and send one message, in parts when it is above 65,535 bytes. */
int gz_twl_send(gz_twl *l, const gz_tww_msg *m);
/* Read until one whole tower message arrives and decode it (pointers into
 * the link's buffers, valid until the next call). Messages of other types,
 * and pings, are skipped (ping is answered) and counted in l->ignored; they
 * never extend the wait: the first part must arrive within the connection's
 * recv_ms of the call, and the whole message within recv_ms of its first
 * part (3.4: no keep-alive; a whole message within 30 s; rev2nd196 F5).
 * 0, or -1 (close). */
int gz_twl_recv(gz_twl *l, gz_tww_msg *m);

/* Member side: a fresh random static key per connection (a tower learns
 * nothing that links two connections), the tower's key pinned. 0 or -1. */
int gz_twl_connect(gz_twl *l, const secp256k1_context *secp, const char *host, uint16_t port,
                   const uint8_t tower_key[33], uint8_t network, int timeout_ms);
/* One request and its answer. 0, or -1 (the connection is closed). */
int gz_twl_ask(gz_twl *l, const gz_tww_msg *q, gz_tww_msg *a);

#endif
