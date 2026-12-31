/* List sizing (composite-node.md 8.3): the static assertion, the room check
 * before a call, and the worst steps of the test engine within its declared
 * bounds (the composite's test-build check, which would return GZ_ERR_BUG),
 * the rest of a large answer going out one chunk per continuation timer. */
#include "node_test.h"
#include "internal.h"

/* The same sum composite.c asserts, so that a change to an engine's worst
 * step that breaks it fails here by name too. */
_Static_assert(NP_MAX_STEP_ACTIONS + GZ_NODE_N_TEST * TE_MAX_STEP_ACTIONS + NP_MAX_LISTED * TS_MAX_STEP_ACTIONS +
                       SLOT_MAX_TIMERS <= GZ_NODE_LIST_ACTIONS,
               "the list's actions");
_Static_assert(NP_MAX_STEP_BYTES + GZ_NODE_N_TEST * TE_MAX_STEP_BYTES + NP_MAX_LISTED * TS_MAX_STEP_BYTES +
                       GZ_ACTION_MERGE_BYTES(GZ_NODE_LIST_ACTIONS) <= GZ_NODE_LIST_BYTES,
               "the list's bytes");
_Static_assert(TE_MAX_SEND + 1024 <= TE_MAX_STEP_BYTES, "a test SEND fits one step");
_Static_assert(TE_CHUNK_BYTES + 4096 <= TE_MAX_STEP_BYTES, "a resend chunk fits one step");
/* Resources (SL2-B6c): every node process holds one sg_mem_t, the four
 * penalty files (sg_mem_t.files) most of its growth under the ladder profile:
 * 43,650,064 bytes when measured (each file 4,948,016; 31,159,936 before the
 * ladders). A bound, so that a larger file or a fifth channel is a choice
 * made here, not found later in a large factory's memory. */
_Static_assert(sizeof(gz_chw_file_t) <= 5u * 1024u * 1024u, "one penalty file within 5 MiB");
_Static_assert(sizeof(sg_mem_t) <= 48u * 1024u * 1024u, "a node's signing memory within 48 MiB");
/* A large factory multiplies it (rev306a L3; the owner's storage checks in
 * the large-factory tests, 2026-12-17): one node process per participant,
 * each with its own sg_mem_t. At the program's ceiling (GZ_SIGN_MAX_PARTICIPANTS,
 * 65 processes) 2,837,254,160 bytes when measured; at the 127-member
 * exhibition (128 processes) 5,587,208,192, about 1.6 GB more than before
 * the ladders. tests/program/big_factory.py checks each process's measured
 * peak against 64 MiB (this 48 MiB plus 16 MiB for the rest).
 * Since the host's recovery (#449) each saved channel state keeps up to seven later versions of a taken-back
 * commitment (344 bytes, in each of the 16 copies a process holds), and a test build's scratch copy of the state
 * is the node's, no longer here: 43,733,552 bytes a process when measured, in a test build and in the program
 * alike; 5,597,894,656 at 128 processes. The bounds are as they were. */
_Static_assert((unsigned long long)GZ_SIGN_MAX_PARTICIPANTS * sizeof(sg_mem_t) <= 2900000000ull,
               "a factory at the program's ceiling within 2.9 GB of signing memory");
_Static_assert(128ull * sizeof(sg_mem_t) <= 5600000000ull, "a 127-member factory within 5.6 GB of signing memory");

/* The worst event's list, printed (in a test build: both test engines counted, as composite.c asserts), and
 * the room left: at least LIST_BYTES_HEADROOM_PCT hundredths of GZ_NODE_LIST_BYTES stay free, so that the next
 * piece that adds to a worst step reads here how much is left, and raises the constant (node.h, a change for
 * the embedder, who allocates the list) before the static assertion stops the build. Never met by shrinking
 * an engine's declared worst step. */
static void test_headroom(void)
{
    size_t need = LIST_BYTES_NEEDED, limit = GZ_NODE_LIST_BYTES, acts = LIST_ACTIONS_NEEDED;
    CHECK(need <= limit && acts <= GZ_NODE_LIST_ACTIONS);
    printf("node list bytes: worst event %zu, limit %zu, free %zu (%zu.%02zu %%; at least %u %% asked)\n", need, limit,
           limit - need, (limit - need) * 100u / limit, (limit - need) * 10000u / limit % 100u, LIST_BYTES_HEADROOM_PCT);
    printf("node list bytes, the channel part: %zu (its channel step %zu, its payment step %zu, a member's leaving %zu)\n",
           (size_t)CHP_PART_STEP_BYTES, (size_t)CHP_MAX_STEP_BYTES, (size_t)CHP_PAY_STEP_BYTES, (size_t)CHP_LV_STEP_BYTES);
    printf("node list actions: worst event %zu, limit %u, free %zu\n", acts, (unsigned)GZ_NODE_LIST_ACTIONS,
           (size_t)GZ_NODE_LIST_ACTIONS - acts);
    CHECK((limit - need) * 100u >= (size_t)LIST_BYTES_HEADROOM_PCT * limit);
}

static void test_room(void)
{
    h_t h;
    gz_event_t ev;
    gz_action_list_t l;
    h_init(&h, 1, 1);
    h_start(&h);
    memset(&ev, 0, sizeof ev);
    ev.kind = GZ_EVENT_TIMER_FIRED;
    gz_action_list_init(&l, h.slots, GZ_NODE_LIST_ACTIONS - 1, h.bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_node_handle(h.n, &ev, &l) == GZ_ERR_NO_SPACE);
    gz_action_list_init(&l, h.slots, GZ_NODE_LIST_ACTIONS, h.bytes, GZ_NODE_LIST_BYTES - 1);
    CHECK(gz_node_handle(h.n, &ev, &l) == GZ_ERR_NO_SPACE);
    /* A list already holding actions has less room. */
    gz_action_list_init(&l, h.slots, GZ_NODE_LIST_ACTIONS, h.bytes, GZ_NODE_LIST_BYTES);
    gz_action_t t = {.kind = GZ_ACTION_SET_TIMER};
    CHECK(gz_action_list_add(&l, &t) == GZ_OK);
    CHECK(gz_node_handle(h.n, &ev, &l) == GZ_ERR_NO_SPACE);
    /* None of that poisons the node: exactly the declared room works. */
    gz_action_list_init(&l, h.slots, GZ_NODE_LIST_ACTIONS, h.bytes, GZ_NODE_LIST_BYTES);
    CHECK(gz_node_handle(h.n, &ev, &l) == GZ_OK);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* The largest steps: 60,000-byte replies, 40 of them answered on one hello. */
static void test_worst_steps(void)
{
    h_t h;
    gz_link_t l = h_host_link(9);
    uint8_t pad[4], payload[64];
    h_init(&h, 1, 2);
    h_start(&h);
    gz_put_u32(pad, 60000);
    h_arg_t a[1] = {{12, pad, 4}};
    CHECK(h_cmd(&h, GZ_TE_CMD_BIG_REPLY, a, 1) == GZ_OK);
    memset(payload, 'p', sizeof payload);
    for (int i = 0; i < 40; i++) CHECK(h_test_msg(&h, &l, "GZPI", payload, 64, GZ_AREA_TEST) == GZ_OK);
    CHECK(h.list.used <= GZ_NODE_LIST_BYTES);
    size_t m = h_mark(&h);
    CHECK(h_test_msg(&h, &l, "GZPH", NULL, 0, GZ_AREA_TEST) == GZ_OK);
    size_t sent = h_count(&h, m, GZ_ACTION_SEND);
    CHECK(sent >= 1 && sent < 40);
    uint64_t cont = h_last_timer(&h, m);
    CHECK(cont == ((uint64_t)GZ_AREA_TEST << 48 | 2));
    for (int k = 0; k < 100 && cont; k++) {
        size_t mm = h_mark(&h);
        CHECK(h_timer(&h, cont) == GZ_OK);
        sent += h_count(&h, mm, GZ_ACTION_SEND);
        cont = h_last_timer(&h, mm);
    }
    CHECK(sent == 40);
    /* A test SEND of the largest records the engine takes. */
    static uint8_t big[TE_MAX_SEND], fill[TE_MAX_SEND];
    size_t at = 0;
    uint8_t rk[33], kind[2], scope[32];
    gz_rec_put(big, sizeof big, &at, 1, fill, TE_MAX_SEND - 10);
    h_key('M', 9, rk);
    gz_put_u16(kind, GZ_MSG_KIND_LOBBY_STATUS);
    memset(scope, 3, sizeof scope);
    h_arg_t s[4] = {{12, rk, 33}, {14, kind, 2}, {16, scope, 32}, {18, big, at}};
    m = h_mark(&h);
    CHECK(h_cmd(&h, GZ_TE_CMD_SEND, s, 4) == GZ_OK && h_count(&h, m, GZ_ACTION_SEND) == 1);
    CHECK_NO_NODE_ERROR(&h);
    h_free(&h);
}

/* The proposal's funding transaction (integration F5): the node held 128 bytes, room for the test
 * funding only, and refused every real plan. A real one (154 bytes, one input) and one at the engine's
 * limit are taken whole; one byte past the limit, or nothing, is refused and sets nothing. */
static void test_funding_room(void)
{
    static uint8_t tx[GZ_SIGN_MAX_FUNDING_TX + 1];
    uint8_t txid[32];
    gz_tree_proposal_t p;
    h_t h;
    h_init(&h, 1, 1);
    for (size_t i = 0; i < sizeof tx; i++) tx[i] = (uint8_t)(i * 7 + 1);
    memset(txid, 0x5a, sizeof txid);
    memset(&p, 0, sizeof p);
    CHECK(gz_sg_set_funding(h.n, &p, tx, 154, txid, 1) == 1);
    CHECK(p.funding_tx == h.n->sg_ftx && p.funding_tx_len == 154 && !memcmp(p.funding_tx, tx, 154));
    CHECK(!memcmp(p.funding_txid, txid, 32) && p.funding_vout == 1);
    memset(&p, 0, sizeof p);
    CHECK(gz_sg_set_funding(h.n, &p, tx, GZ_SIGN_MAX_FUNDING_TX, txid, 0) == 1);
    CHECK(p.funding_tx_len == GZ_SIGN_MAX_FUNDING_TX && !memcmp(p.funding_tx, tx, GZ_SIGN_MAX_FUNDING_TX));
    memset(&p, 0, sizeof p);
    CHECK(gz_sg_set_funding(h.n, &p, tx, GZ_SIGN_MAX_FUNDING_TX + 1, txid, 0) == 0);
    CHECK(p.funding_tx == NULL && p.funding_tx_len == 0);
    CHECK(gz_sg_set_funding(h.n, &p, tx, 0, txid, 0) == 0);
    CHECK(p.funding_tx == NULL && p.funding_tx_len == 0);
    h_free(&h);
}

int main(void)
{
    test_headroom();
    test_room();
    test_funding_room();
    test_worst_steps();
    return check_done();
}
