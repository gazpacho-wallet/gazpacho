/* The host's exit port over the real signer (program/exitport.c; rev2nd181 M2).
 *
 * The port makes ONE signer per incarnation, and the signer holds at most
 * GZ_SG_SWEEP_MAX_TREES trees. Nine factories that go live and end one after
 * the other in one run must all be held: the node gives each ended factory's
 * tree back (port.release), and the port drops it from the signer. Checked
 * against a run that does not give them back, where the ninth is refused.
 * Every tree is T1's (signer/tests/sweep_tree.h) built on the signer's own
 * factory key of its slot, read from a second signer over the same seed.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers. */
#include "gazpacho/signer.h"
#include "gazpacho/tree_import.h"
#include "../tree/tree_test.h"
#include "../../signer/tests/sweep_tree.h"

#include "exitport.h"

#define N_FACTORIES 9u

static uint8_t SEED[64];
static int seed_fn(void *ctx, uint8_t out[64])
{
    (void)ctx;
    memcpy(out, SEED, 64);
    return 1;
}
static void fill(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx; (void)purpose;
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(i * 7 + 1);
}

static gzp_keys_t KEYS;
static gz_signer_t *PEER;                       /* the same seed: the slot's factory key */
static gz_tree_t TREES[N_FACTORIES];
static sweep_tree_in_t INS[N_FACTORIES];
static gz_node_exit_key_t KS[N_FACTORIES];
static uint8_t FPUB[N_FACTORIES][33];         /* the trees' host keys (the build inputs point here) */

static void world(void)
{
    gz_sg_config_t c;
    for (int i = 0; i < 64; i++) SEED[i] = (uint8_t)(0x31 + i);
    memset(&KEYS, 0, sizeof KEYS);
    KEYS.secp = test_ctx();
    KEYS.wnet = GZW_NET_SIGNET;
    KEYS.epoch = 0;
    KEYS.src.seed = seed_fn;
    PEER = malloc(gz_signer_size());
    memset(&c, 0, sizeof c);
    c.secp = test_ctx();
    c.role = GZ_SG_ROLE_HOST;
    c.network = GZW_NET_SIGNET;
    c.epoch = 0;
    c.max_feerate = 1000;
    c.seed.seed = seed_fn;
    c.random.fill = fill;
    CHECK(PEER && gz_signer_init(PEER, gz_signer_size(), &c) == GZ_SG_OK);
    for (uint32_t f = 0; f < N_FACTORIES; f++) {
        gz_sg_slot_t s;
        uint8_t cpub[33];
        memset(&s, 0, sizeof s);
        memset(s.scope, 0x50, 32);
        s.scope[0] = (uint8_t)f;
        s.epoch = 0;
        s.key_index = 2 * f + 1;
        CHECK(gz_sg_slot_add(PEER, &s, cpub, FPUB[f]) == GZ_SG_OK);
        CHECK(sweep_tree_build(&TREES[f], FPUB[f], 4, 1000, NULL, f, &INS[f]));
        memcpy(KS[f].scope, s.scope, 32);
        KS[f].epoch = 0;
        KS[f].key_index = s.key_index;
    }
}

/* Nine factories in one incarnation, each live (held) then ended; `give_back`: the node calls release at the end.
 * The number held. */
static uint32_t run(int give_back)
{
    static gzp_exitport_t p;
    uint32_t held = 0;
    gzp_exitport_start(&p, test_ctx(), &KEYS, NULL);
    CHECK(p.port.release != NULL);
    for (uint32_t f = 0; f < N_FACTORIES; f++) {
        int ok = p.port.hold(p.port.ctx, &KS[f], &INS[f].in, &TREES[f], GZ_NODE_EXIT_NO_PIN);
        held += ok == 1;
        if (give_back && ok == 1) p.port.release(p.port.ctx, KS[f].scope);
    }
    /* a tree given back is held again by the same incarnation (the room is really free, the slot really gone) */
    if (give_back) CHECK(p.port.hold(p.port.ctx, &KS[0], &INS[0].in, &TREES[0], GZ_NODE_EXIT_NO_PIN) == 1);
    gzp_exitport_end(&p);
    return held;
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    world();
    /* without release the signer's room runs out: the ninth is refused (the finding) */
    CHECK(run(0) == GZ_SG_SWEEP_MAX_TREES);
    CHECK(GZ_SG_SWEEP_MAX_TREES < N_FACTORIES);
    /* with it, every one of the nine is held, so every one can be swept */
    CHECK(run(1) == N_FACTORIES);
    gz_signer_wipe(PEER);
    free(PEER);
    printf("program_exitport: ");
    return check_done();
}
