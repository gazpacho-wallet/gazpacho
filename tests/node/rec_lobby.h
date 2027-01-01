/* The host's lobby of a factory, put into a node by hand for its recovery to compare the plan with (core/node/recslot.c
 * terms_differ), and taken away again: the tests that hand over a plan run no lobby. Only what is read is set: the
 * slot's state, role, scope and the frozen terms. `o` NULL: taken away. It is the table's last slot, written over: no test
 * that uses this opens GZ_NODE_MAX_SLOTS lobbies, or any. */
#ifndef GZ_TESTS_NODE_REC_LOBBY_H
#define GZ_TESTS_NODE_REC_LOBBY_H

static void rec_lobby(gz_node_t *c, const uint8_t scope[32], const gz_terms_outer_t *o)
{
    slot_t *s = &c->slots[GZ_NODE_MAX_SLOTS - 1];
    s->state = o ? SLOT_OPEN : SLOT_FREE;
    s->kind = SLOT_KIND_LOBBY;
    s->host = 1;
    memcpy(s->scope, scope, 32);
    if (o) s->lobby.h.terms = *o;
}

#endif
