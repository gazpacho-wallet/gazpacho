/* Tests of the signing round engine (core/signing), mostly in the simulator.
 *
 * usage: test_signing [SECTION] [quick|tiny]
 *   SECTION   run one section only (blocks, decoders, golden, model, faults,
 *             honest, t1, crashes, restores, errors, g1, g2; port with the
 *             signer port), or one half of a long one (model-1, model-2,
 *             errors-1, errors-2); CTest registers each on its own, the long
 *             ones as their two halves
 *   quick     a smaller set (for mutants)
 *   tiny      smaller still, every section's paths kept (for valgrind)
 *
 * Every run checks, after every step: no secret nonce value is ever held
 * twice and none outlives its round or tier (judged on the secret bytes);
 * the library's illegal-argument callback never fires; a member round that
 * ever sent a partial signature is never Aborted; and, unless a test says
 * otherwise, no party sends two different contributions under one
 * (round, item). */
/* DG-2: the simulated world's engine calls carry a side list too, checked
 * like the harness's (h_xcheck, harness.h). */
struct gz_action_list;
static void w_x_begin(struct gz_action_list *out);
static void w_x_end(const struct gz_action_list *out);
#define W_STEP_BEGIN(out) w_x_begin(out)
#define W_STEP_END(out) w_x_end(out)
#include "world.h"
#include "../check.h"
#include "scenarios.h"
#include "model.h"
#include "decoders.h"
#include "d2world.h"

static gz_explain_t w_xrecs[8192];
static gz_x_visit_t w_xvis[2048];
static gz_explain_list_t w_xl;

static void w_x_begin(struct gz_action_list *out)
{
    if (h_explain_mode < 0) h_explain_mode = getenv("GZ_TEST_EXPLAIN") != NULL;
    if (!h_explain_mode || out->explain) return;
    gz_explain_list_init(&w_xl, w_xrecs, sizeof w_xrecs / sizeof w_xrecs[0], w_xvis, sizeof w_xvis / sizeof w_xvis[0]);
    out->explain = &w_xl;
}

static void w_x_end(const struct gz_action_list *out)
{
    if (out->explain == &w_xl) h_xcheck(out);
}

static int g_quick;
/* The digest of fixed-generator outputs (test_definitions). After an intended
 * change: run "test_signing known", check, update. */
#ifndef W_SIGNER_PORT
#define KNOWN_ANSWERS 0x45972deccbbeab01ull   /* re-pinned for #124: the world's funding spends the host coin as input 0 */
#else
/* On the signer port (S1-A A1a part 2): the stand-in signer draws its own nonces and aux_rand, so the
 * bytes differ from the key hook's; pinned apart ("test_signing_port known"). */
#define KNOWN_ANSWERS 0x8a4d60edaf2067dcull
#endif

typedef struct {
    int done;                   /* the host's newest round has every ack */
    int members_complete;       /* members of that round holding it complete, same held set */
    int members_in_round;
    uint32_t attempts;
    uint64_t counters_host[9];
    uint64_t blame_fault, blame_silent;
    const gz_sign_round_t *first_failed;
} outcome_t;

static int w_states_ok(const sim_t *sim, void *ctx, const char **why)
{
    world_t *w = ctx;
    (void)sim;
    for (int n = 1; n < W_MAX_NODES; n++) {
        if (!w->nodes[n]) continue;
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
            const gz_sign_round_t *r = &w->nodes[n]->eng.rounds[k];
            if (r->state == GZ_SIGN_ROUND_ABORTED && r->ever_partial) { *why = "a member round that sent a partial signature was Aborted"; return 0; }
        }
    }
    return 1;
}

static sim_t *start_sim(world_t *w, sim_config_t *c, int contrib_check)
{
    sim_t *sim = sim_create(c);
    sim_add_invariant(sim, w_secrets_ok, w);
    sim_add_invariant(sim, w_states_ok, w);
    if (contrib_check) sim_add_invariant(sim, w_contrib_ok, w);
    return sim;
}

static void dump(const world_t *w)
{
    for (int n = 0; n < W_MAX_NODES; n++) {
        if (!w->nodes[n]) continue;
        const gz_sign_t *e = &w->nodes[n]->eng;
        printf("    node %d attempts %u:", n, e->attempts);
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
            const gz_sign_round_t *r = &e->rounds[k];
            if (r->state == GZ_SIGN_ROUND_FREE) continue;
            printf(" [seq %u id %02x st %u t %u ts %u%u why %u bl %x ep %u ack %x]", r->seq, r->id[0], r->state, r->tier,
                   r->tier_state[0], r->tier_state[1], r->why, w_set_low(r->blamed), r->ever_partial, w_set_low(r->acked));
        }
        printf("\n");
    }
}

/* Begin, run, quiesce, settle; report. */
static outcome_t drive(world_t *w, sim_t *sim, uint32_t members, uint8_t tiers, uint8_t flags, uint64_t steps)
{
    outcome_t o;
    uint8_t p[W_PARAMS];
    memset(&o, 0, sizeof o);
    w_params(p, tiers, 1, w_mask(members), flags);
    sim_user_command(sim, 0, p, sizeof p);
    /* Faults on for `steps`, then a quiet tail; either part ends once the host holds every ack. */
    for (int quiet = 0; quiet < 2; quiet++) {
        for (uint64_t s = 0; s < (quiet ? 3000 : steps) && !sim_failed(sim); s++) {
            sim_step(sim);
            const gz_sign_round_t *r = w->nodes[0] ? gz_sign_latest(&w->nodes[0]->eng) : NULL;
            if (w->nodes[0] && !r && s % 20 == 19) sim_user_command(sim, 0, p, sizeof p);
            if (r && r->state == GZ_SIGN_ROUND_DONE) break;
        }
        if (!quiet) sim_quiesce(sim);
    }
    if (sim_failed(sim)) printf("  sim failed at step %llu: %s\n", (unsigned long long)sim_failure_step(sim), sim_failure_reason(sim));
    const gz_sign_t *h = w->nodes[0] ? &w->nodes[0]->eng : NULL;
    const gz_sign_round_t *r = h ? gz_sign_latest(h) : NULL;
    if (!h || !r) return o;
    o.attempts = h->attempts;
    memcpy(o.counters_host, h->counters, sizeof o.counters_host);
    o.blame_fault = h->counters[GZ_SIGN_COUNT_BLAME_FAULT];
    o.blame_silent = h->counters[GZ_SIGN_COUNT_BLAME_SILENT];
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
        if (h->rounds[k].state == GZ_SIGN_ROUND_FAILED && (!o.first_failed || h->rounds[k].seq < o.first_failed->seq))
            o.first_failed = &h->rounds[k];
    o.done = r->state == GZ_SIGN_ROUND_DONE;
    if (!o.done && getenv("GZ_TRACE")) {
        size_t tl;
        const char *t = sim_trace(sim, &tl);
        FILE *fp = fopen(getenv("GZ_TRACE"), "wx");
        if (fp) { fwrite(t, 1, tl, fp); fclose(fp); }
    }
    o.members_in_round = r->def.n_participants - 1;
    for (int j = 1; j < r->def.n_participants; j++) {
        int pj = w_party_of(r->def.participants[j].contribution_key);
        w_node_t *n = pj >= 0 && pj < W_MAX_NODES ? w->nodes[pj] : NULL;
        if (!n) continue;
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
            const gz_sign_round_t *mr = &n->eng.rounds[k];
            int same_finals = 1;
            for (int i = 0; i < r->def.n_items; i++)         /* the finals of its own items, as the host holds them */
                for (int s = 0; s < r->def.items[i].n_signers; s++)
                    if (r->def.items[i].signers[s] == j && memcmp(mr->final_sig[i], r->final_sig[i], 64) != 0) same_finals = 0;
            if (mr->state == GZ_SIGN_ROUND_COMPLETE && memcmp(mr->id, r->id, 32) == 0 && same_finals) o.members_complete++;
        }
    }
    return o;
}

static void world_reset(world_t *w)
{
    free(w->seen); free(w->contrib);
    w_builder_t keep = w->builder;
    int attempts = w->max_attempts;
    memset(w, 0, sizeof *w);
    w->builder = keep;
    memset(w->builder.epoch, 0, sizeof w->builder.epoch);      /* a new world: every party in its first epoch */
    w->builder.n_outcomes = 0;
    w->builder.attempts_begun = 0;                             /* the retry hook's count is per world */
    w->max_attempts = attempts;
}

/* ---- 1. building blocks ---- */

static void hex(const char *h, uint8_t *out) { for (size_t i = 0; h[2 * i]; i++) sscanf(h + 2 * i, "%2hhx", &out[i]); }

static void test_blocks(void)
{
    static const struct { const char *in, *out; } v[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"}};
    for (size_t i = 0; i < 3; i++) {
        uint8_t got[32], want[32];
        gz_sign_sha256_t s;
        gz_sign_sha256_init(&s);
        gz_sign_sha256_write(&s, (const uint8_t *)v[i].in, strlen(v[i].in));
        gz_sign_sha256_done(&s, got);
        hex(v[i].out, want);
        CHECK(memcmp(got, want, 32) == 0);
    }
    /* A tree's transactions parse; damaged ones do not. */
    gz_sign_def_t d;
    factory_t *f = NULL;
    uint8_t p[W_PARAMS];
    gz_sign_tx_t tx;
    w_params(p, 1, 1, w_mask(3), 0);
    CHECK(w_build_params(p, &d, &f) && f);
    const gz_sign_item_t *it = &d.items[0];
    const uint8_t *itx = gz_sign_item_tx(&d, 0);
    CHECK(gz_sign_tx_parse(itx, it->tx_len, &tx) && !tx.witness_item);
    CHECK(!gz_sign_tx_parse(itx, it->tx_len - 1, &tx));
    uint8_t bad[GZ_SIGN_MAX_TX + 8];
    memcpy(bad, itx, it->tx_len); bad[it->tx_len] = 0;
    CHECK(!gz_sign_tx_parse(bad, it->tx_len + 1u, &tx));                 /* trailing byte */
    memcpy(bad, itx, it->tx_len); bad[4] = 2;
    CHECK(!gz_sign_tx_parse(bad, it->tx_len, &tx));                      /* two inputs */
    memcpy(bad, itx, it->tx_len); bad[41] = 0xfd;
    CHECK(!gz_sign_tx_parse(bad, it->tx_len, &tx));                      /* a non-minimal or overlong script length */
    factory_free(f); free(f);
}

/* ---- 2. honest rounds under every network fault ---- */

static void test_honest(void)
{
    static const uint32_t sizes[] = {3, 4, 8};
    world_t w;
    memset(&w, 0, sizeof w);
    for (size_t z = 0; z < 3; z++)
        for (int profile = 0; profile < 6; profile++)
            for (uint8_t tiers = 1; tiers <= 2; tiers++) {
                if (g_quick && (sizes[z] == 8 || profile % 2)) continue;
                if (g_quick > 1 && (z > 0 || (profile != 0 && profile != 5))) continue;
                world_reset(&w);
                sim_config_t c = w_config(&w, 1000u * sizes[z] + 10u * (uint32_t)profile + tiers, sizes[z]);
                if (profile == 1 || profile == 5) c.drop_pm = 150;
                if (profile == 2 || profile == 5) c.duplicate_pm = 500;
                if (profile == 3 || profile == 5) { c.delay_pm = 500; c.max_delay_steps = 8; }
                if (profile == 4 || profile == 5) c.reorder_pm = 600;
                if (profile == 5) { c.save_delay_pm = 300; c.max_save_delay_steps = 3; c.confirm_delay_pm = 300; c.max_confirm_delay_steps = 3; }
                sim_t *sim = start_sim(&w, &c, 1);
                outcome_t o = drive(&w, sim, sizes[z], tiers, 0, 1500);
                const sim_stats_t *st = sim_stats(sim);
                int fault_seen = profile == 0 || (profile == 1 && st->messages_dropped) ||
                                 (profile == 2 && st->messages_duplicated) || (profile == 3 && st->messages_delayed) ||
                                 (profile == 4 && st->deliveries_reordered) ||
                                 (profile == 5 && st->messages_dropped && st->messages_duplicated && st->messages_delayed);
                if (!o.done || o.members_complete != (int)sizes[z] || !fault_seen)
                    printf("  honest: members %u profile %d tiers %u: done %d complete %d/%d attempts %u fault-seen %d\n",
                           sizes[z], profile, tiers, o.done, o.members_complete, (int)sizes[z], o.attempts, fault_seen);
                if (!o.done || o.members_complete != (int)sizes[z]) dump(&w);
                CHECK(!sim_failed(sim));
                CHECK(o.done && o.members_complete == (int)sizes[z]);
                CHECK(fault_seen);
                CHECK(o.blame_fault == 0);
                CHECK(w.secrets_checked > 0 && w.zero_checks > 0);
                CHECK(o.counters_host[GZ_SIGN_COUNT_PSIGS_VERIFIED] > 0 && o.counters_host[GZ_SIGN_COUNT_FINALS_VERIFIED] > 0);
                sim_destroy(sim);
            }
    world_reset(&w);
}

/* The engine's signed transactions, checked by the imported verifier with its
 * own signature hash and tweaked keys: an independent opinion. */
static void test_import_agrees(void)
{
    world_t w;
    memset(&w, 0, sizeof w);
    sim_config_t c = w_config(&w, 77, 4);
    sim_t *sim = start_sim(&w, &c, 1);
    outcome_t o = drive(&w, sim, 4, 1, 0, 400);
    CHECK(o.done);
    const gz_sign_round_t *r = gz_sign_latest(&w.nodes[0]->eng);
    if (!r) { sim_destroy(sim); world_reset(&w); return; }
    gz_sign_def_t d;
    factory_t *f = NULL;
    uint8_t p[W_PARAMS];
    uint8_t q[W_PARAMS];
    w_params(p, 1, o.attempts, w_mask(4), 0);
    w_params_of(r, q, 0);
    CHECK(memcmp(q, p, W_PARAMS) == 0 && w_build_params(p, &d, &f));
    for (size_t i = 0; f && i < f->n_nodes; i++) {
        uint8_t tx[GZ_SIGN_MAX_TX + 80];
        size_t n = gz_sign_tx_attach(gz_sign_item_tx(&d, (uint16_t)i), d.items[i].tx_len, r->final_sig[i], tx, sizeof tx);
        tx_buf_reset(&f->nodes[i].signed_tx);   /* the builder allocated it */
        tx_buf_write_bytes(&f->nodes[i].signed_tx, tx, n);
        f->nodes[i].is_signed = 1;
    }
    CHECK(f && factory_verify_all(f) == 1);
    if (f) {
        f->nodes[f->n_nodes - 1].signed_tx.data[f->nodes[f->n_nodes - 1].signed_tx.len - 10] ^= 1;
        CHECK(factory_verify_all(f) == 0);                          /* the control: a damaged one is refused */
        factory_free(f); free(f);
    }
    sim_destroy(sim);
    world_reset(&w);
}

/* ---- 2b. T1's shape at its smallest and largest ----
 * terms.md T7: level arity [3] up to 4 members, [4, 3] above, every interior
 * level fixed, one-member pseudo-Spilman leaves. At 16 members the round has
 * 17 participants (the bit masks' seventeenth position is used by the root)
 * and 45 items (docs/notes/slice1-attempt.md, mismatch 7). The result is
 * checked again by the imported verifier. */
static void test_t1(void)
{
    static const struct { uint32_t members; uint16_t items; } t[] = {{3, 8}, {16, 45}};
    world_t w;
    memset(&w, 0, sizeof w);
    for (size_t z = 0; z < 2; z++) {
        uint32_t m = t[z].members;
        world_reset(&w);
        sim_config_t c = w_config(&w, 31000 + m, m);
        if (!g_quick) { c.drop_pm = 30; c.duplicate_pm = 100; c.reorder_pm = 200; }
        sim_t *sim = start_sim(&w, &c, 1);
        outcome_t o = drive(&w, sim, m, 1, WF_T1, 6000);
        const gz_sign_round_t *r = w.nodes[0] ? gz_sign_latest(&w.nodes[0]->eng) : NULL;
        if (!o.done || o.members_complete != (int)m) {
            printf("  t1: members %u: done %d complete %d attempts %u\n", m, o.done, o.members_complete, o.attempts);
            dump(&w);
        }
        CHECK(!sim_failed(sim));
        CHECK(o.done && o.members_complete == (int)m);
        CHECK(o.blame_fault == 0);
        CHECK(r && r->def.n_participants == m + 1 && r->def.n_items == t[z].items);
        CHECK(r && r->def.items[0].n_signers == m + 1 && SET_IS(h_slots_of(r, 0, GZ_SIGN_SLOT_PSIG), (m + 1 >= 32 ? 0xffffffffu : (1u << (m + 1)) - 1u)));
        CHECK(r && SET_IS(r->acked, ((((uint32_t)1u << (m + 1)) - 1u) & ~1u)));
        if (r) {
            gz_sign_def_t d;
            factory_t *f = NULL;
            uint8_t p[W_PARAMS];
            uint8_t q[W_PARAMS];
            w_params(p, 1, o.attempts, w_mask(m), WF_T1);
            w_params_of(r, q, WF_T1);
            CHECK(memcmp(q, p, W_PARAMS) == 0 && w_build_params(p, &d, &f));
            for (size_t i = 0; f && i < f->n_nodes; i++) {
                uint8_t tx[GZ_SIGN_MAX_TX + 80];
                size_t n = gz_sign_tx_attach(gz_sign_item_tx(&d, (uint16_t)i), d.items[i].tx_len, r->final_sig[i], tx, sizeof tx);
                tx_buf_reset(&f->nodes[i].signed_tx);
                tx_buf_write_bytes(&f->nodes[i].signed_tx, tx, n);
                f->nodes[i].is_signed = 1;
            }
            CHECK(f && factory_verify_all(f) == 1);
            size_t ps_leaves = 0;
            for (size_t i = 0; f && i < f->n_nodes; i++)
                if (f->nodes[i].is_ps_leaf) { ps_leaves++; CHECK(f->nodes[i].n_signers == 2); }
            CHECK(ps_leaves == m);                       /* one one-member pseudo-Spilman leaf per member */
            if (f) { factory_free(f); free(f); }
        }
        sim_destroy(sim);
    }
    world_reset(&w);
}

/* ---- 3. a crash of each party at each step, with a replayed proposal ---- */

static void test_crashes(void)
{
    world_t w;
    memset(&w, 0, sizeof w);
    uint64_t crashed = 0, runs = 0, replays = 0;
    for (uint32_t node = 0; node <= 3; node++)
        for (uint32_t k = 0; k < (g_quick > 1 ? 12u : g_quick ? 24u : 60u); k += g_quick > 1 ? 4u : g_quick ? 3u : 1u) {
            world_reset(&w);
            sim_config_t c = w_config(&w, 5000 + node * 100 + k, 3);
            sim_t *sim = start_sim(&w, &c, 1);
            sim_crash_after_releases(sim, node, k);
            uint8_t p[W_PARAMS];
            w_params(p, 2, 1, w_mask(3), 0);
            sim_user_command(sim, 0, p, sizeof p);
            for (int s = 0; s < 40; s++) sim_step(sim);
            if (node && w.first_proposal_len) {                    /* the proposal again, after the restart */
                w_sim_send(sim, 0, node, w.first_proposal, w.first_proposal_len);
                replays++;
            }
            outcome_t o = drive(&w, sim, 3, 2, 0, 300);
            for (uint32_t m = 1; m <= 3 && w.first_proposal_len; m++)   /* and once more to everyone at the end */
                w_sim_send(sim, 0, m, w.first_proposal, w.first_proposal_len);
            for (int s = 0; s < 30; s++) sim_step(sim);
            crashed += sim_stats(sim)->crashes_in_release;
            runs++;
            /* Every member of the round that completed holds it. A member that crashed with its nonces
             * saved but not yet at the host answers reason 3 after its restart; the host holds none of its
             * nonces, so it is left out of the next attempt (P4.3 item 12), and the round completes with
             * the other two. Any other crash ends with all three. */
            int left_out = 0;
            const gz_sign_round_t *fr = w.nodes[0] ? gz_sign_latest(&w.nodes[0]->eng) : NULL;
            const gz_sign_round_t *ff = o.first_failed;
            /* that first failure must be the crashed member's own reason 3, blaming it alone (review A of
             * PR 52, L2) */
            if (fr && node && o.members_in_round == 2 && ff && ff->why == GZ_SIGN_WHY_MEMBER_ABORT && ff->abort_reason == 3 &&
                ff->abort_from > 0 && ff->abort_from < ff->def.n_participants &&
                w_party_of(ff->def.participants[ff->abort_from].contribution_key) == (int)node &&
                SET_IS(ff->blamed, (1u << ff->abort_from))) {
                left_out = 1;
                for (int j = 1; j < fr->def.n_participants; j++)
                    if (w_party_of(fr->def.participants[j].contribution_key) == (int)node) left_out = 0;
            }
            if (!o.done || o.members_complete != 3) printf("  crash node %u at release %u: done %d complete %d attempts %u%s\n", node, k, o.done, o.members_complete, o.attempts, left_out ? " (the crashed member left out)" : "");
            CHECK(!sim_failed(sim));
            CHECK(o.done && (o.members_complete == 3 || (left_out && o.members_complete == 2)));
            CHECK(o.blame_fault == 0);
            sim_destroy(sim);
        }
    printf("  crashes: %llu runs, %llu crashes inside releases, %llu replayed proposals\n",
           (unsigned long long)runs, (unsigned long long)crashed, (unsigned long long)replays);
    CHECK(crashed >= runs * 3 / 4);                                 /* the fault happened in most runs */
    world_reset(&w);
}

/* ---- 4. restore from an old backup with repeating randomness ---- */

static void test_restores(void)
{
    world_t w;
    memset(&w, 0, sizeof w);
    uint64_t repeated_draws = 0, runs = 0, second = 0, restores = 0, epochs = 0;
    for (uint32_t node = 0; node <= 3; node++)
        for (uint32_t when = 6; when < (g_quick > 1 ? 12u : g_quick ? 20u : 40u); when += 3)
            for (size_t keep = 0; keep < 4; keep++) {
                if (g_quick > 1 && (node > 1 || keep > 1)) continue;
                world_reset(&w);
                sim_config_t c = w_config(&w, 9000 + node * 1000 + when * 10 + keep, 3);
                c.restore_repeats_random = 1;
                sim_t *sim = start_sim(&w, &c, 0);
                uint8_t p[W_PARAMS];
                w_params(p, 1, 1, w_mask(3), 0);
                sim_user_command(sim, 0, p, sizeof p);
                for (uint32_t s = 0; s < when; s++) sim_step(sim);
                size_t have = sim_storage_count(sim_node_storage(sim, node));
                sim_restore_backup(sim, node, keep < have ? keep : have ? have - 1 : 0);
                restores++;
                if (w.first_proposal_len && node) w_sim_send(sim, 0, node, w.first_proposal, w.first_proposal_len);
                outcome_t o = drive(&w, sim, 3, 1, 0, 300);
                /* Did the port really repeat? Two secret draws with the same bytes. */
                size_t nd = sim_node_draw_count(sim, node);
                for (size_t i = 0; i < nd; i++)
                    for (size_t j = i + 1; j < nd; j++) {
                        const sim_draw_t *a = sim_node_draw(sim, node, i), *b = sim_node_draw(sim, node, j);
                        if (a->purpose == GZ_RANDOM_SECRET && b->purpose == GZ_RANDOM_SECRET && a->incarnation != b->incarnation &&
                            memcmp(a->bytes, b->bytes, 32) == 0) repeated_draws++;
                    }
                second += w.second_contributions;
                for (uint32_t g = 1; g <= 3; g++) epochs += w.builder.epoch[g];
                runs++;
                if (!o.done) { printf("  restore node %u at %u keep %zu: attempts %u\n", node, when, keep, o.attempts); dump(&w); }
                CHECK(!sim_failed(sim));
                CHECK(o.done);
                sim_destroy(sim);
            }
    printf("  restores: %llu runs, %llu repeated secret draws, %llu second contributions after a restore, %llu new key epochs\n",
           (unsigned long long)runs, (unsigned long long)repeated_draws, (unsigned long long)second, (unsigned long long)epochs);
#ifndef W_SIGNER_PORT
    CHECK(repeated_draws > 0);
#else
    /* On the signer port the engine draws no secret at all (the signer draws its own): nothing of the
     * engine's can repeat, and the restores' other checks stand. */
    CHECK(repeated_draws == 0);
#endif
    CHECK(second == 0);                 /* S5: a restored member contributes only under its new keys */
    CHECK(epochs > 0);
    CHECK(restores == runs);
    world_reset(&w);
}

/* ---- 5. faults: the right party is named, nothing reaches the library unparsed ---- */

static outcome_t fault_run(world_t *w, int fault, int node, uint32_t members, uint8_t flags, sim_t **out)
{
    world_reset(w);
    w->fault = fault; w->fault_node = node;
    if (fault != WX_ALTER_NONCE && fault != WX_SWAP_NONCE && fault != WX_BAD_RESULT) w->max_attempts = 0;
    sim_config_t c = w_config(w, 30000 + (uint64_t)fault * 10 + (uint64_t)node, members);
    sim_t *sim = start_sim(w, &c, fault != WX_EQUIVOCATE && fault != WX_PARTIAL_TWICE);
    outcome_t o = drive(w, sim, members, 1, flags, 600);
    CHECK(!sim_failed(sim));
    *out = sim;                 /* the caller destroys it after its checks: node state lives there */
    return o;
}

static void test_faults(void)
{
    world_t w;
    memset(&w, 0, sizeof w);
    static const struct { int fault, node; uint8_t why; } blamed[] = {
        {WX_BAD_PARTIAL, 2, GZ_SIGN_WHY_BAD_PARTIAL}, {WX_BAD_SCALAR, 3, GZ_SIGN_WHY_BAD_PARTIAL},
        {WX_EQUIVOCATE, 1, GZ_SIGN_WHY_EQUIVOCATION}, {WX_BAD_POINT, 1, GZ_SIGN_WHY_BAD_NONCE},
        {WX_PARTIAL_TWICE, 1, GZ_SIGN_WHY_EQUIVOCATION}};
    for (size_t i = 0; i < sizeof blamed / sizeof blamed[0]; i++) {
        sim_t *sim;
        outcome_t o = fault_run(&w, blamed[i].fault, blamed[i].node, 4, 0, &sim);
        const gz_sign_round_t *f = o.first_failed;
        /* participant index = party index here: the first attempt has every member */
        if (!f || !SET_IS(f->blamed, (1u << blamed[i].node)) || f->why != blamed[i].why)
            printf("  fault %d: blamed %x why %d\n", blamed[i].fault, f ? w_set_low(f->blamed) : 0, f ? f->why : -1);
        CHECK(f && SET_IS(f->blamed, (1u << blamed[i].node)) && f->why == blamed[i].why);
        CHECK(o.done && o.members_in_round == 3 && o.members_complete == 3);   /* the next attempt, without it */
        CHECK(g_illegal == 0);
        sim_destroy(sim);
    }
    /* The host alters someone's nonce, or moves a signed nonce to another item: members refuse
     * before any partial signature, and nobody is blamed for it. */
    for (int fault = WX_ALTER_NONCE; fault <= WX_ALTER_NONCE + 1; fault++) {
        int fx = fault == WX_ALTER_NONCE ? WX_ALTER_NONCE : WX_SWAP_NONCE;
        sim_t *sim;
        w.max_attempts = 1;                         /* judge the first attempt */
        outcome_t o = fault_run(&w, fx, 0, 4, 0, &sim);
        CHECK(!o.done);
        CHECK(w.sends_partials == 0);
        CHECK(o.blame_fault == 0);
        int refused = 0;
        for (int n = 1; n <= 4; n++)
            for (int k = 0; w.nodes[n] && k < GZ_SIGN_MAX_ROUNDS; k++)
                refused += w.nodes[n]->eng.rounds[k].state == GZ_SIGN_ROUND_ABORTED && w.nodes[n]->eng.rounds[k].why == GZ_SIGN_WHY_BAD_NONCE;
        if (refused == 0) printf("  fault %d: no member refused\n", fx);
        CHECK(refused > 0);
        sim_destroy(sim);
    }
    /* The host sends a wrong final signature: members stay Unfinished, never Aborted, and hold nothing wrong. */
    {
        sim_t *sim;
        w.max_attempts = 1;
        outcome_t o = fault_run(&w, WX_BAD_RESULT, 0, 3, 0, &sim);
        int unfinished = 0;
        for (int n = 1; n <= 3; n++)
            for (int k = 0; w.nodes[n] && k < GZ_SIGN_MAX_ROUNDS; k++) {
                unfinished += w.nodes[n]->eng.rounds[k].state == GZ_SIGN_ROUND_UNFINISHED && w.nodes[n]->eng.rounds[k].why == GZ_SIGN_WHY_BAD_RESULT;
                CHECK(w.nodes[n]->eng.rounds[k].state != GZ_SIGN_ROUND_COMPLETE);
            }
        CHECK(unfinished > 0);
        (void)o;
        sim_destroy(sim);
    }
    /* Everything twice from the host: no harm. */
    {
        sim_t *sim = NULL;
        outcome_t o = fault_run(&w, WX_REPEAT_ALL, 0, 3, 0, &sim);
        if (!o.done) dump(&w);
        CHECK(o.done && o.members_complete == 3);
        uint64_t dups = 0;
        for (int n = 1; n <= 3; n++) dups += w.nodes[n] ? w.nodes[n]->eng.counters[GZ_SIGN_COUNT_DUPLICATES] : 0;
        CHECK(dups > 0);
        sim_destroy(sim);
    }
    /* Definitions the engine must refuse before anything is signed. */
    static const uint8_t refuse[] = {WF_DUP_KEY, WF_BAD_MODE, WF_DUP_SIGNER, WF_BAD_SCRIPT};
    for (size_t i = 0; i < sizeof refuse; i++) {
        world_reset(&w);
        sim_config_t c = w_config(&w, 40000 + i, 3);
        sim_t *sim = start_sim(&w, &c, 1);
        uint8_t p[W_PARAMS];
        w_params(p, 1, 1, w_mask(3), refuse[i] & WF_DUP_KEY);          /* a key twice: in the proposal */
        w.builder.damage = (uint8_t)(refuse[i] & ~WF_DUP_KEY);           /* the others: in what the builder returns */
        static gz_action_t slots[64];
        static uint8_t bytes[1u << 17];
        gz_action_list_t list;
        gz_action_list_init(&list, slots, 64, bytes, sizeof bytes);
        size_t outcomes = w.builder.n_outcomes;
        /* refused: nothing appended, and the outcome Failed (a begin refusal is an outcome: composite-node.md 8.1) */
        CHECK(w_begin_params(&w.nodes[0]->eng, &w.builder, p, W_PARAMS, &list) == GZ_OK && list.count == 0 &&
              w.builder.n_outcomes == outcomes + 1 && w.builder.outcomes[outcomes] == GZ_SIGN_OUTCOME_FAILED);
        w.builder.damage = 0;
        w_params(p, 1, 1, w_mask(3), 0);
        CHECK(w_begin_params(&w.nodes[0]->eng, &w.builder, p, W_PARAMS, &list) == GZ_OK);   /* the control: the clean tree is accepted */
        sim_destroy(sim);
    }
    /* A host restart on one funding outpoint: the next attempt has a new identifier (S4) and completes. */
    {
        world_reset(&w);
        sim_config_t c = w_config(&w, 50001, 3);
        sim_t *sim = start_sim(&w, &c, 1);
        sim_crash_after_releases(sim, 0, 6);
        outcome_t o = drive(&w, sim, 3, 1, WF_SAME_TREE, 300);
        CHECK(sim_stats(sim)->crashes_in_release == 1);
        CHECK(o.done && o.members_complete == 3 && o.attempts >= 2);
        sim_destroy(sim);
    }
    world_reset(&w);
}

/* ---- 6. definitions refused, and known answers ---- */

static uint64_t g_fill;
static void det_fill(void *ctx, gz_random_purpose_t purpose, uint8_t *out, size_t len)
{
    (void)ctx; (void)purpose;
    for (size_t i = 0; i < len; i++) { g_fill = g_fill * 6364136223846793005ull + 1442695040888963407ull; out[i] = (uint8_t)(g_fill >> 56); }
}
static uint64_t det_now(void *ctx) { (void)ctx; return 0; }

static void eng_init(gz_sign_t *e, w_builder_t *b, uint32_t g)
{
    gz_sign_config_t c;
    gz_ports_t ports = {{det_fill, NULL}, {det_now, det_now, NULL}};
    memset(&c, 0, sizeof c);
    static w_hctx_t hc[W_MAX_NODES];
    c.host = g == 0; c.ctx = w_ctx();
    hc[g].b = b; hc[g].g = g;
    c.keys = w_key_hook; c.hook_ctx = &hc[g];
    w_use_port(&hc[g], &c);
    c.build = w_build; c.retry = w_retry; c.build_ctx = b;
    b->max_attempts = 4;
    c.tick_ms = 1; c.resend_ticks = 4; c.deadline_ticks = 80;
    CHECK(gz_sign_init(e, &c, &ports, 7) == GZ_OK);
}

/* The item's transaction grown to exactly `len` bytes with more outputs (it must still parse); past the
 * item limit its bytes are not placed and only its length says so (refused before its bytes are read). */
static void pad_tx(gz_sign_def_t *d, uint16_t i, size_t len)
{
    static uint8_t t[GZ_SIGN_MAX_TX + 64];
    gz_sign_item_t *it = &d->items[i];
    const uint8_t *old = gz_sign_item_tx(d, i);
    gz_sign_tx_t tx;
    if (!gz_sign_tx_parse(old, it->tx_len, &tx) || tx.outputs_at < 1 || len > sizeof t - 4) abort();
    size_t at = tx.outputs_end, add = len - it->tx_len;
    memcpy(t, old, at);
    while (add) {                                  /* outputs of at most 252 script bytes (a one-byte length) */
        size_t script = add - 9 > 252 ? (add - 9 - 252 < 9 ? add - 9 - 9 : 252) : add - 9;
        t[tx.outputs_at - 1]++;                    /* the output count (one byte here) */
        memset(t + at, 0, 8);
        t[at + 8] = (uint8_t)script;
        memset(t + at + 9, 0x6a, script);
        at += 9 + script; add -= 9 + script;
    }
    memcpy(t + at, old + it->tx_len - 4, 4);
    if (len <= GZ_SIGN_MAX_TX) { if (!w_item_replace_tx(d, i, t, len)) abort(); }
    else it->tx_len = (uint16_t)len;               /* past the limit: refused before its bytes are read */
}

/* Damage to what the builder returns (the items, the tiers, the lobby fields). */
/* The P2TR output of an item's signers in the order listed, tweaked as the engine tweaks them. */
static void script_of(const gz_sign_def_t *d, const gz_sign_item_t *it, uint8_t out[34])
{
    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS], tw;
    const secp256k1_pubkey *ptr[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg, x;
    secp256k1_musig_keyagg_cache c;
    uint8_t ser[32], t32[32];
    gz_sign_sha256_t th;
    for (int k = 0; k < it->n_signers; k++) {
        if (!secp256k1_ec_pubkey_parse(w_ctx(), &pks[k], d->participants[it->signers[k]].factory_key, 33)) abort();
        ptr[k] = &pks[k];
    }
    if (!secp256k1_musig_pubkey_agg(w_ctx(), NULL, &agg, &c, ptr, it->n_signers) || !secp256k1_xonly_pubkey_serialize(w_ctx(), ser, &agg)) abort();
    gz_sign_tagged_init(&th, "TapTweak");
    gz_sign_sha256_write(&th, ser, 32);
    if (it->has_merkle_root) gz_sign_sha256_write(&th, it->merkle_root, 32);
    gz_sign_sha256_done(&th, t32);
    if (!secp256k1_musig_pubkey_xonly_tweak_add(w_ctx(), &tw, &c, t32) || !secp256k1_xonly_pubkey_from_pubkey(w_ctx(), &x, NULL, &tw)) abort();
    out[0] = 0x51; out[1] = 0x20;
    if (!secp256k1_xonly_pubkey_serialize(w_ctx(), out + 2, &x)) abort();
}

/* Every `len`-byte run equal to `from` in b[0..n) becomes `to`. */
static void swap_bytes(uint8_t *b, size_t n, const uint8_t *from, const uint8_t *to, size_t len)
{
    for (size_t i = 0; i + len <= n; i++)
        if (memcmp(b + i, from, len) == 0) { memcpy(b + i, to, len); i += len - 1; }
}

/* Review A, F7: an item that the host does not sign, the tree kept consistent
 * around it (its parent pays the new script, and every transaction id that
 * changes is followed by the item that spends it), so that only the engine's
 * "the host signs every item" line can refuse it. */
static void item_without_host(gz_sign_def_t *d)
{
    static uint8_t before[GZ_SIGN_MAX_ITEMS][32];
    uint8_t old[34], now[32];
    int x = -1;
    for (int i = d->n_items - 1; i > 0 && x < 0; i--)
        if (d->items[i].n_signers >= 3 && d->items[i].signers[0] == 0) x = i;
    if (x < 0) abort();
    gz_sign_item_t *it = &d->items[x];
    for (int i = 0; i < d->n_items; i++) gz_sign_txid(gz_sign_item_tx(d, (uint16_t)i), d->items[i].tx_len, before[i]);
    memcpy(old, it->spent_script, 34);
    it->n_signers--;
    memmove(it->signers, it->signers + 1, it->n_signers);
    script_of(d, it, it->spent_script);
    for (int p = 0; p < d->n_items; p++)                       /* the parent: the item whose transaction it spends */
        if (memcmp(gz_sign_item_tx(d, (uint16_t)x) + 5, before[p], 32) == 0) swap_bytes(gz_sign_item_txw(d, (uint16_t)p), d->items[p].tx_len, old, it->spent_script, 34);
    for (int pass = 0; pass < d->n_items; pass++)
        for (int j = 0; j < d->n_items; j++) {
            gz_sign_txid(gz_sign_item_tx(d, (uint16_t)j), d->items[j].tx_len, now);
            if (memcmp(now, before[j], 32) == 0) continue;
            for (int i = 0; i < d->n_items; i++)
                if (i != j && memcmp(gz_sign_item_tx(d, (uint16_t)i) + 5, before[j], 32) == 0) memcpy(gz_sign_item_txw(d, (uint16_t)i) + 5, now, 32);
            memcpy(before[j], now, 32);
        }
}

/* Copies of the items, in order, until a member signs I_m of them (the most one member may sign,
 * SIGNING-64.md 7.2), or I items; with `over`, one copy more, so that a member signs I_m + 1. */
static void fill_own(gz_sign_def_t *d, int over)
{
    uint16_t n0 = d->n_items, own[GZ_SIGN_MAX_PARTICIPANTS] = {0}, top = 0;
    for (int i = 0; i < n0; i++)
        for (int s = 1; s < d->items[i].n_signers; s++) own[d->items[i].signers[s]]++;
    for (int i = n0; i < GZ_SIGN_MAX_ITEMS; i++) {
        const gz_sign_item_t c = d->items[i % n0];
        int past = 0;
        for (int s = 1; s < c.n_signers; s++) past |= own[c.signers[s]] + 1 > GZ_SIGN_MAX_OWN_ITEMS;
        if (past && !over) break;
        d->items[d->n_items++] = c;
        for (int s = 1; s < c.n_signers; s++) own[c.signers[s]]++;
        if (past) break;
    }
    for (int j = 1; j < GZ_SIGN_MAX_PARTICIPANTS; j++) if (own[j] > top) top = own[j];
    if (top != GZ_SIGN_MAX_OWN_ITEMS + (over ? 1 : 0)) abort();        /* exactly at the limit, or one past it */
}

static void damage(gz_sign_def_t *d, int which)
{
    gz_sign_item_t *it = &d->items[d->n_items - 1];
    uint16_t last = (uint16_t)(d->n_items - 1);
    switch (which) {
    case 1: d->n_tiers = 0; break;
    case 2: d->n_tiers = GZ_SIGN_MAX_TIERS + 1; break;
    case 3: d->n_items = 0; break;
    case 4: d->n_items = GZ_SIGN_MAX_ITEMS + 1; break;
    case 5: d->n_tiers = 3;                 /* a tier skipped: the items in reverse (children first, C6), the root alone in tier 2 */
        for (int i = 0; i < d->n_items / 2; i++) { gz_sign_item_t t = d->items[i]; d->items[i] = d->items[d->n_items - 1 - i]; d->items[d->n_items - 1 - i] = t; }
        it->tier = 2;
        break;
    case 6: d->items[0].tier = 1; d->n_tiers = 2; break;                     /* tiers out of order */
    case 7: it->n_signers = 1; break;
    case 8: it->signers[it->n_signers - 1] = 40; break;                       /* no such participant */
    case 9: it->n_signers = GZ_SIGN_MAX_SIGNERS + 1; break;
    case 10: it->tx_len = GZ_SIGN_MAX_TX + 1; break;
    case 11: it->tx_len--; break;                                            /* truncated */
    case 12: it->has_merkle_root = 2; break;
    case 13: it->spent_script[1] = 0x21; break;                              /* not a P2TR output (two members on one peer is gone: links come from keys, P4.3) */
    case 14: it->spent_amount++; break;                                      /* not what its parent pays */
    case 15: { uint8_t s = it->signers[0]; it->signers[0] = it->signers[1]; it->signers[1] = s; break; }   /* host not first */
    case 16: d->host_key[1] ^= 1; break;                                     /* not participant 0's key */
    case 17: gz_sign_item_txw(d, last)[5] ^= 1; break;                                          /* spends an outpoint nothing makes */
    case 18: it->mode = 1; break;                                            /* script path: not in Slice 1 */
    case 19: it->spent_script[5] ^= 1; break;                                /* not the aggregate */
    case 20: gz_sign_item_txw(d, 0)[5] ^= 1; break;                                  /* the root does not spend the funding */
    /* at the limits: accepted (21 to 23); one past them: refused (24, 25) */
    case 21: d->n_tiers = GZ_SIGN_MAX_TIERS;                               /* the items in reverse, so that children come first (C6) */
        for (int i = 0; i < d->n_items / 2; i++) { gz_sign_item_t t = d->items[i]; d->items[i] = d->items[d->n_items - 1 - i]; d->items[d->n_items - 1 - i] = t; }
        for (int i = 0; i < d->n_items; i++) d->items[i].tier = (uint8_t)(i * GZ_SIGN_MAX_TIERS / d->n_items);
        break;
    case 22: fill_own(d, 0); break;              /* a member signs I_m items (the items' ceiling I: E-64, test_signing_wide) */
    case 23: case 24: pad_tx(d, last, which == 23 ? GZ_SIGN_MAX_TX : GZ_SIGN_MAX_TX + 1); break;   /* the last item: a leaf nobody spends */
    case 25: for (int i = d->n_items; i < GZ_SIGN_MAX_ITEMS; i++) d->items[i] = d->items[i % d->n_items];
        d->n_items = GZ_SIGN_MAX_ITEMS; d->items[GZ_SIGN_MAX_ITEMS - 1].tx_len = 0;
        break;
    /* review A, F7: refused by one line each */
    case 26: item_without_host(d); break;                                    /* the host does not sign an item */
    case 27: d->items[0].n_signers--; break;     /* the root without the last participant (with proposal damage 27) */
    /* review B: refused by one line each */
    case 28: d->n_tiers = 2;                     /* B6: the root (item 0) alone in tier 0, before its children: against C6 */
        for (int i = 1; i < d->n_items; i++) d->items[i].tier = 1;
        break;
    case 29: {                                   /* mutant D48: the last item (a leaf nobody spends) carries a witness */
        uint8_t t[GZ_SIGN_MAX_TX];
        const uint8_t *old = gz_sign_item_tx(d, last);
        size_t n = it->tx_len;
        gz_sign_tx_t x;
        if (n + 68 > GZ_SIGN_MAX_TX) abort();
        memcpy(t, old, 4); t[4] = 0; t[5] = 1;
        memcpy(t + 6, old + 4, n - 8);
        t[n - 2] = 1; t[n - 1] = 64; memset(t + n, 0x11, 64);
        memcpy(t + n + 64, old + n - 4, 4);
        if (!gz_sign_tx_parse(t, n + 68, &x) || !x.witness_item || !w_item_replace_tx(d, last, t, n + 68)) abort();
        break;
    }
    case 30: fill_own(d, 1); break;              /* a member signs I_m + 1 items: refused (reason 9, SIGNING-64.md 7.2) */
    default: break;
    }
}

/* Damage to what the host proposes. */
static void damage_proposal(gz_tree_proposal_t *p, int which)
{
    gz_tree_participant_t *pt = (gz_tree_participant_t *)(uintptr_t)p->participants;
    switch (which) {
    case 101: p->n_participants = 1; break;
    case 102: p->n_participants = GZ_SIGN_MAX_PARTICIPANTS + 1; break;
    case 103: pt[1].factory_key[0] = 5; break;                                   /* not a key */
    case 104: memset(pt[1].contribution_key + 1, 0xff, 32); break;              /* not a key */
    case 105: memcpy(pt[2].contribution_key, pt[1].contribution_key, 33); break;
    case 106: memcpy(pt[2].factory_key, pt[1].contribution_key, 33); break;    /* one key in both roles */
    case 107: memcpy(pt[0].contribution_key, w_keys(5)->c, 33); break;         /* the host's key is not the terms' */
    case 108: p->funding_amount++; break;                                       /* not the funding output's */
    case 109: p->funding_vout = 1; break;                                       /* no such output */
    case 110: p->funding_txid[3] ^= 1; break;                                   /* not the funding transaction's */
    case 111: p->tier_sizes[0]++; break;
    case 112: p->purpose = 2; break;                                            /* creation only */
    case 113: p->n_lstock_hashes = 1; break;                                    /* none in Slice 1 */
    case 114: p->has_distribution = 1; break;
    case 115: p->funding_script[5] ^= 1; break;                                 /* not the aggregate */
    case 116: memcpy(pt[1].contribution_key, pt[1].factory_key, 33); break;    /* one member's two keys the same */
    case 117: memcpy(pt[2].contribution_key, pt[1].contribution_key, 33);      /* review B, B13: one key twice, told apart */
        pt[2].contribution_key[0] ^= 1; break;                                  /* only by the parity byte */
    case 27: {                         /* the funding paid to all participants but the last (C1, with damage 27) */
        uint8_t keys[GZ_SIGN_MAX_PARTICIPANTS][33], spk[34];
        uint8_t *tx = (uint8_t *)(uintptr_t)p->funding_tx;
        for (size_t i = 0; i + 1 < p->n_participants; i++) memcpy(keys[i], pt[i].factory_key, 33);
        if (!w_agg_script((const uint8_t (*)[33])keys, p->n_participants - 1, spk)) abort();
        swap_bytes(tx, p->funding_tx_len, p->funding_script, spk, 34);
        memcpy(p->funding_script, spk, 34);
        gz_sign_txid(tx, p->funding_tx_len, p->funding_txid);
        break;
    }
    /* accepted, with a new identifier */
    case 121: memcpy(pt[1].contribution_key, w_keys(50)->c, 33); break;        /* contribution keys are inside (S6) */
    case 122: p->terms_digest[0] ^= 1; break;
    case 123: { uint8_t t[33];                                                  /* two members' contribution keys exchanged */
        memcpy(t, pt[1].contribution_key, 33); memcpy(pt[1].contribution_key, pt[2].contribution_key, 33);
        memcpy(pt[2].contribution_key, t, 33); break; }
    default: break;
    }
}

static size_t begin_proposal(w_builder_t *b, uint32_t attempt, uint8_t *out, size_t cap)
{
    static gz_sign_t e;
    static gz_action_t slots[64];
    static uint8_t bytes[1u << 17];
    gz_action_list_t list;
    uint8_t p[W_PARAMS];
    size_t n = 0;
    g_fill = 1;
    w_port_fresh();                     /* on the port, the stand-in's generator too: the same bytes again */
    eng_init(&e, b, 0);
    gz_action_list_init(&list, slots, 64, bytes, sizeof bytes);
    w_params(p, 1, attempt, w_mask(3), 0);
    if (w_begin_params(&e, b, p, W_PARAMS, &list) == GZ_OK)
        for (size_t k = 0; k < list.count; k++)
            if (list.slots[k].kind == GZ_ACTION_SEND && (n = w_send_env(&list.slots[k], out, cap)) > 0) break;
    CHECK(gz_sign_latest(&e) == NULL || n > 0);
    gz_sign_wipe(&e);
    return n;
}

static const uint8_t *id_of(const uint8_t *msg) { return msg + GZ_RMSG_HEADER + 2; }

static void test_definitions(int print)
{
    static w_builder_t b;
    static uint8_t clean[GZ_SIGN_MAX_PROPOSAL], other[GZ_SIGN_MAX_PROPOSAL];
    w_port_fresh();                     /* the known answers do not depend on the tests run before */
    memset(&b, 0, sizeof b);
    size_t n = begin_proposal(&b, 1, clean, sizeof clean);
    CHECK(n > 0);                                                   /* the control */
    b.mutate = damage;
    for (int which = 1; which <= 25; which++) {
        if (which >= 21 && which <= 23) continue;
        b.which = which;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        if (m) printf("  definition damage %d was accepted\n", which);
        CHECK(m == 0);
    }
    /* at the limits: accepted, and the identifier changes with what changed */
    for (int which = 21; which <= 23; which++) {
        b.which = which;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        if (!(m > 0 && memcmp(id_of(other), id_of(clean), 32) != 0)) printf("  definition change %d: not accepted with a new identifier\n", which);
        CHECK(m > 0 && memcmp(id_of(other), id_of(clean), 32) != 0);
    }
    /* review A, F7: an item the host does not sign (26); a root without every participant, the
     * funding made to match (27, C1). Review B: a parent signed before its children (28, C6); an
     * item with a witness (29). Slice 2b: a member's own items one past I_m (30), the round otherwise
     * as 22's, which is accepted. Each is consistent everywhere else. */
    for (int which = 26; which <= 30; which++) {
        b.which = which;
        b.mutate_proposal = which == 27 ? damage_proposal : NULL;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        if (m) printf("  definition damage %d was accepted\n", which);
        CHECK(m == 0);
    }
    b.mutate = NULL;
    b.mutate_proposal = damage_proposal;
    for (int which = 101; which <= 117; which++) {
        b.which = which;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        if (m) printf("  proposal damage %d was accepted\n", which);
        CHECK(m == 0);
    }
    for (int which = 121; which <= 123; which++) {
        b.which = which;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        if (!(m > 0 && memcmp(id_of(other), id_of(clean), 32) != 0)) printf("  proposal change %d: not accepted with a new identifier\n", which);
        CHECK(m > 0 && memcmp(id_of(other), id_of(clean), 32) != 0);
    }
    /* exchanged contribution keys: the host (participant 0) accepts; the member whose factory key is
     * at one place and whose contribution key at another has no current key there: reason 12 (S5) */
    {
        static gz_sign_t mem;
        static gz_action_t ms[16];
        static uint8_t mb[4096];
        gz_action_list_t ml;
        gz_event_t ev;
        gz_sign_msg_t msg;
        b.which = 123;
        size_t m = begin_proposal(&b, 1, other, sizeof other);
        CHECK(m > 0);
        b.mutate_proposal = NULL;
        eng_init(&mem, &b, 1);
        gz_action_list_init(&ml, ms, 16, mb, sizeof mb);
        static uint8_t env[4096];
        size_t el;
        CHECK(w_msg_event(&b, 0, 1, other, m, &ev));
        CHECK(gz_sign_handle(&mem, &ev, &ml) == GZ_OK && ml.count == 1 && ml.slots[0].kind == GZ_ACTION_SEND);
        CHECK(ml.count == 1 && (el = w_send_env(&ml.slots[0], env, sizeof env)) > 0 && gz_sign_decode(env, el, &msg) &&
              msg.kind == GZ_SIGN_MSG_ABORT && msg.reason == 12 && gz_sign_latest(&mem) == NULL);
        gz_sign_wipe(&mem);
    }
    b.mutate_proposal = NULL;
    /* the smallest round: the host and one member */
    {
        static gz_sign_t host;
        static gz_action_t hs[16];
        static uint8_t hb[1u << 15];
        gz_action_list_t hl;
        uint8_t p[W_PARAMS];
        eng_init(&host, &b, 0);
        gz_action_list_init(&hl, hs, 16, hb, sizeof hb);
        w_params(p, 1, 1, w_mask(1), 0);
        /* its save and its proposal, and the tick timer its first round needs (an idle engine sets none) */
        CHECK(w_begin_params(&host, &b, p, W_PARAMS, &hl) == GZ_OK && hl.count == 3 && hl.slots[2].kind == GZ_ACTION_SET_TIMER);
        gz_sign_wipe(&host);
    }
    size_t m;
    m = begin_proposal(&b, 2, other, sizeof other);                 /* another attempt: a new identifier */
    CHECK(m > 0 && memcmp(id_of(other), id_of(clean), 32) != 0);
    m = begin_proposal(&b, 1, other, sizeof other);                 /* the same: the same bytes */
    CHECK(m == n && memcmp(other, clean, n) == 0);

    /* The identifier and tree digest the engine computes are core/tree's
     * definitions of messages.md 7.1 and 7.12, on the items it holds: the
     * engine's computation against an independent writing of the preimage. */
    {
        static gz_sign_t host;
        static gz_action_t hs[16];
        static uint8_t hb[1u << 15];
        gz_action_list_t hl;
        uint8_t p[W_PARAMS], d1[32], d2[32];
        gz_sign_sha256_t s;
        eng_init(&host, &b, 0);
        gz_action_list_init(&hl, hs, 16, hb, sizeof hb);
        w_params(p, 2, 1, w_mask(3), 0);
        CHECK(w_begin_params(&host, &b, p, W_PARAMS, &hl) == GZ_OK);
        const gz_sign_round_t *r = gz_sign_latest(&host);
        CHECK(r != NULL);
        if (r) {
            static gz_rmsg_propose_t pr;
            gz_sign_msg_t mm;
            CHECK(gz_sign_decode(r->proposal, r->proposal_len, &mm) && gz_rmsg_propose_decode(mm.records, mm.records_len, &pr) == GZ_RMSG_OK);
            /* 7.1, written out field by field */
            static const uint8_t proto[4] = {0x67, 0x7a, 0x66, 0x01};
            uint8_t b4[4], b8[8], b2[2], b1;
            gz_sign_tagged_init(&s, "gazpacho/round_id");
            gz_sign_sha256_write(&s, proto, 4);
            gz_sign_sha256_write(&s, r->def.chain, 32);
            gz_sign_sha256_write(&s, w_keys(0)->c, 33);
            gz_sign_sha256_write(&s, r->def.outer_digest, 32);
            gz_sign_sha256_write(&s, pr.p.terms_digest, 32);
            gz_sign_sha256_write(&s, pr.p.funding_txid, 32);
            w_wr32(b4, pr.p.funding_vout); gz_sign_sha256_write(&s, b4, 4);
            for (int k = 0; k < 8; k++) b8[k] = (uint8_t)(pr.p.funding_amount >> (56 - 8 * k));
            gz_sign_sha256_write(&s, b8, 8);
            b2[0] = 0; b2[1] = (uint8_t)pr.p.n_participants; gz_sign_sha256_write(&s, b2, 2);
            for (size_t k = 0; k < pr.p.n_participants; k++) gz_sign_sha256_write(&s, pr.p.participants[k].factory_key, 33);
            for (size_t k = 0; k < pr.p.n_participants; k++) gz_sign_sha256_write(&s, pr.p.participants[k].contribution_key, 33);
            b1 = 1; gz_sign_sha256_write(&s, &b1, 1);
            b1 = pr.p.n_tiers; gz_sign_sha256_write(&s, &b1, 1);
            for (int t = 0; t < pr.p.n_tiers; t++) { w_wr32(b4, pr.p.tier_sizes[t]); gz_sign_sha256_write(&s, b4, 4); }
            w_wr32(b4, r->def.n_items); gz_sign_sha256_write(&s, b4, 4);
            for (int i = 0; i < r->def.n_items; i++) {
                const gz_sign_item_t *it = &r->def.items[i];
                gz_sign_tx_t tx;
                uint8_t sh[32], tw[32], ser[32];
                CHECK(gz_sign_tx_parse(gz_sign_item_tx(&r->def, (uint16_t)i), it->tx_len, &tx));
                w_wr32(b4, (uint32_t)i); gz_sign_sha256_write(&s, b4, 4);
                gz_sign_sha256_write(&s, tx.outpoint, 32);
                w_wr32(b4, (uint32_t)tx.outpoint[32] | (uint32_t)tx.outpoint[33] << 8 | (uint32_t)tx.outpoint[34] << 16 | (uint32_t)tx.outpoint[35] << 24);
                gz_sign_sha256_write(&s, b4, 4);
                gz_sign_tx_sighash(&tx, it->spent_amount, it->spent_script, sh);
                gz_sign_sha256_write(&s, sh, 32);
                b1 = 0; gz_sign_sha256_write(&s, &b1, 1);
                {   /* the tweak, from the signers' keys by the imported code's aggregation */
                    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS];
                    musig_keyagg_t ka;
                    for (int k = 0; k < it->n_signers; k++) CHECK(secp256k1_ec_pubkey_parse(w_ctx(), &pks[k], pr.p.participants[it->signers[k]].factory_key, 33));
                    CHECK(musig_aggregate_keys(w_ctx(), &ka, pks, it->n_signers));
                    secp256k1_xonly_pubkey_serialize(w_ctx(), ser, &ka.agg_pubkey);
                    if (it->has_merkle_root) { uint8_t pm[64]; memcpy(pm, ser, 32); memcpy(pm + 32, it->merkle_root, 32); sha256_tagged("TapTweak", pm, 64, tw); }
                    else sha256_tagged("TapTweak", ser, 32, tw);
                }
                gz_sign_sha256_write(&s, tw, 32);
                b2[0] = 0; b2[1] = it->n_signers; gz_sign_sha256_write(&s, b2, 2);
                for (int k = 0; k < it->n_signers; k++) { b2[1] = it->signers[k]; gz_sign_sha256_write(&s, b2, 2); }
            }
            gz_sign_sha256_write(&s, pr.host_random, 32);
            gz_sign_sha256_done(&s, d1);
            CHECK(memcmp(d1, r->id, 32) == 0);
            gz_sign_round_id(&r->def, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, pr.host_random, d2);
            CHECK(memcmp(d2, r->id, 32) == 0);
            /* the tree digest leaves out what 7.12 says: another host random, another contribution key, the same digest */
            uint8_t t1[32], t2[32];
            gz_sign_tree_digest(&r->def, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, t1);
            CHECK(memcmp(t1, r->def.tree_digest, 32) == 0);
            static gz_sign_def_t dd;
            dd = r->def;
            memcpy(dd.participants[1].contribution_key, w_keys(60)->c, 33);
            dd.terms_digest[0] ^= 1;
            gz_sign_tree_digest(&dd, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, t2);
            CHECK(memcmp(t1, t2, 32) == 0);
            gz_sign_round_id(&dd, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, pr.host_random, d2);
            CHECK(memcmp(d2, r->id, 32) != 0);
            dd.participants[1].factory_key[5] ^= 1;      /* a factory key is in the tree digest */
            gz_sign_tree_digest(&dd, (const uint8_t (*)[32])r->digest, (const uint8_t (*)[32])r->tweak, t2);
            CHECK(memcmp(t1, t2, 32) != 0);
        }
        gz_sign_wipe(&host);
    }

    /* Known answers, from a fixed generator: the proposal, then a member's nonces for it.
     * They pin the identifier's preimage, the nonce function's inputs and the nonce signatures. */
    static gz_sign_t mem;
    static gz_action_t slots[64];
    static uint8_t bytes[1u << 16];
    gz_action_list_t list;
    gz_event_t ev;
    uint8_t d[32];
    gz_sign_sha256_t s;
    eng_init(&mem, &b, 1);
    gz_action_list_init(&list, slots, 64, bytes, sizeof bytes);
    CHECK(w_msg_event(&b, 0, 1, clean, n, &ev));
    /* its save and its nonces, and the tick timer its first round needs (an idle engine sets none) */
    CHECK(gz_sign_handle(&mem, &ev, &list) == GZ_OK && list.count == 3 && list.slots[2].kind == GZ_ACTION_SET_TIMER);
    gz_sign_sha256_init(&s);
    gz_sign_sha256_write(&s, clean, n);
    for (size_t k = 0; k < list.count; k++)              /* each message as its whole envelope, as before contract v2 */
        if (list.slots[k].kind == GZ_ACTION_SEND) {
            static uint8_t env[1u << 15];
            size_t el = w_send_env(&list.slots[k], env, sizeof env);
            gz_sign_sha256_write(&s, env, el);
        }
    gz_sign_sha256_done(&s, d);
    uint64_t got = 0;
    for (int i = 0; i < 8; i++) got = got << 8 | d[i];
    if (print) printf("#define KNOWN_ANSWERS 0x%016llxull\n", (unsigned long long)got);
    CHECK(got == KNOWN_ANSWERS);
    gz_sign_wipe(&mem);
}

/* ---- 7. scripted scenarios, pinned ---- */

/* Transcript digests of the scenarios (scenarios.h). After an intended change:
 * run "test_signing golden-print", check what changed, update. Re-pinned in
 * P4.3: messages are envelopes on links from keys, proposals carry the check
 * and attempt, keys come per round from the hook, and the saved round state
 * changed (composite-node.md, P4.3 as built). Re-pinned for #124: the world's funding spends the
 * host coin as input 0 (H11, which members check); "trace-scenario K" with and without
 * GZ_SC_OLD_WORLD shows the transcripts' structure unchanged, only the funding's bytes. Re-pinned for
 * #123's S9: host-faults, where the host's abort reaches the blamed member in Signed, which is now
 * Unfinished (section 7's table); "trace-scenario 8" before and after differs only in that member's
 * round (Active, then Unfinished with why host abort) and its one Retry outcome. Re-pinned for #137's
 * round 3: a member's round_completed carries field 12, the leaf depth its ack was judged with; with that
 * field's writes disabled, every scenario gives its earlier pin again (golden-print on the build server). */
#if defined(W_SIGNER_PORT) && defined(W_ROUTE)
/* The routing build (close_on_keys and rebuilt_ack_on_keys, as the node sets them; INTERIM): the port's pins,
 * but for the three scenarios that restart a member after its partials, whose ack goes to the key hook
 * (D-s1a1b-19; "test_signing_route golden-print"). */
static const uint64_t SC_KNOWN[N_SCENARIOS] = {
    0x1ee7a412894b5c6dull, /* honest-1 */
    0x74107f1d7c5437f1ull, /* honest-2 */
    0x27cd96b855a94e07ull, /* duplicates */
    0x12bf8c82a6c03b09ull, /* member-restart-nonces */
    0xcbb385a30a727807ull, /* member-restart-signed: its ack, of a round rebuilt after its partials, by the key hook */
    0x6f8be4e42027f29cull, /* tier-abort */
    0x3a38f39fda94940eull, /* host-restarts */
    0x62e9fb4517f21effull, /* timers */
    0x848d7587d0285f54ull, /* host-faults */
    0x9eff60e56d397532ull, /* member-faults */
    0x841567421ce5df4aull, /* proposals */
    0x12e08d122159a0b6ull, /* journal */
    0xaec93c7fb62ddce5ull, /* edges */
    0xd431a6b5f4c5e64full, /* reconnect */
    0x088ca7390fac6d56ull, /* records */
    0xe8eddca1cd771727ull, /* exposure */
};
#elif defined(W_SIGNER_PORT)
/* The same scenarios on the signer port, pinned apart ("test_signing_port golden-print"): every nonce and
 * signature is the stand-in signer's, from its own generator. */
static const uint64_t SC_KNOWN[N_SCENARIOS] = {
    0x1ee7a412894b5c6dull, /* honest-1 */
    0x74107f1d7c5437f1ull, /* honest-2 */
    0x27cd96b855a94e07ull, /* duplicates */
    0x12bf8c82a6c03b09ull, /* member-restart-nonces */
    0xf3d490c57b72d113ull, /* member-restart-signed: the restarted member's signer round opened again for its ack */
    0x6f8be4e42027f29cull, /* tier-abort */
    0x3a38f39fda94940eull, /* host-restarts */
    0x62e9fb4517f21effull, /* timers */
    0x848d7587d0285f54ull, /* host-faults */
    0x9eff60e56d397532ull, /* member-faults */
    0x841567421ce5df4aull, /* proposals */
    0x12e08d122159a0b6ull, /* journal */
    0x80e3cdc9bbc85a34ull, /* edges */
    0x7599dee5b8b1350aull, /* reconnect */
    0x088ca7390fac6d56ull, /* records */
    0xe8eddca1cd771727ull, /* exposure */
};
#else
static const uint64_t SC_KNOWN[N_SCENARIOS] = {
    0x57f3bf4dc200e206ull, /* honest-1 */
    0x347ee95feea4d044ull, /* honest-2 */
    0xf1ab44805516e8feull, /* duplicates */
    0x6a65f93b080a1436ull, /* member-restart-nonces */
    0x2a875cddd22f266dull, /* member-restart-signed */
    0x45a31aa67f20641dull, /* tier-abort */
    0x3148fd439d9a4261ull, /* host-restarts */
    0xcdaf7794ab010584ull, /* timers */
    0x2b77334e3f8d214dull, /* host-faults */
    0xfec0f16335eb20aaull, /* member-faults */
    0x8328b5c5fb5fabafull, /* proposals */
    0x6f596a5a28538e63ull, /* journal */
    0x0b8bcb6094b08c39ull, /* edges */
    0x6c09c0a7b434cf54ull, /* reconnect */
    0xf5b58c4df303aa9cull, /* records */
    0x1ff57621f4805033ull, /* exposure: round 4, no attempt after an abandonment (reason 129) */
};
#endif

static void test_golden(int print)
{
    for (int k = 0; k < N_SCENARIOS; k++) {
        int before = check_failures;
        uint64_t d = run_scenario(k);
        if (print) printf("    0x%016llxull, /* %s */\n", (unsigned long long)d, SC_NAMES[k]);
        else if (d != SC_KNOWN[k]) printf("  scenario %s: transcript %016llx, pinned %016llx\n", SC_NAMES[k], (unsigned long long)d, (unsigned long long)SC_KNOWN[k]);
        if (check_failures != before) printf("  scenario %s: %d checks failed\n", SC_NAMES[k], check_failures - before);
        if (!print) CHECK(d == SC_KNOWN[k]);
    }
}

/* ---- 8. the independent model on random sequences ---- */

/* The model's runs `from` to `to` - 1 (seeds from + 1 to to), every check of a whole run made over those runs
 * alone: the sections "model-1" and "model-2" (the first and the second half, one CTest entry each, as
 * "errors") each hold them, so the halves together are at least as strict as "model" in one piece. */
static void test_model_range(int from, int to)
{
    model_stats_t st;
    memset(&st, 0, sizeof st);
    for (int k = from; k < to; k++) CHECK(model_run((uint64_t)k + 1, &st));
    printf("  model: %llu runs, %llu events, %llu restarts, %llu replays, %llu duplicates, %llu drops; %llu completed, %llu ran out of attempts; %llu checks, %llu violations\n",
           (unsigned long long)st.runs, (unsigned long long)st.events, (unsigned long long)st.restarts, (unsigned long long)st.replays,
           (unsigned long long)st.dups, (unsigned long long)st.drops, (unsigned long long)st.done, (unsigned long long)st.exhausted,
           (unsigned long long)st.checks, (unsigned long long)st.violations);
    CHECK(st.violations == 0 && st.restarts > 0 && st.replays > 0 && st.dups > 0 && st.drops > 0);
    CHECK(st.done >= st.runs * 9 / 10);
}

static void test_model(int runs)
{
    test_model_range(0, runs);
}

/* ---- seeds for fuzz_signing_replay: real journals, in its input form ---- */

static int write_journal(const char *dir, const char *name, const harness_t *h, uint32_t g, uint8_t hooks)
{
    char path[512];
    FILE *f;
    uint64_t batch = 0;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "wb"))) return 0;
    fputc(g == 0 ? 1 : (int)((g - 1) << 1), f);
    fputc(hooks, f);
    for (size_t i = 0; i < h->p[g].n_recs; i++) {
        const h_rec_t *r = &h->p[g].recs[i];
        uint8_t b[7];
        if (r->len > 0xffff) continue;
        if (i && r->batch != batch) fputc(0, f);
        batch = r->batch;
        b[0] = 1;
        for (int k = 0; k < 4; k++) b[1 + k] = (uint8_t)(r->type >> (8 * k));
        b[5] = (uint8_t)r->len; b[6] = (uint8_t)(r->len >> 8);
        fwrite(b, 1, 7, f);
        fwrite(r->b, 1, r->len, f);
    }
    /* a tick and one message after the start: the proposal the host sent first, again */
    fputc(3, f);
    if (h->n_sent && h->sent[0].len <= 0xffff) {
        uint8_t m[4] = {2, 0, (uint8_t)h->sent[0].len, (uint8_t)(h->sent[0].len >> 8)};
        fwrite(m, 1, 4, f);
        fwrite(h->sent[0].b, 1, h->sent[0].len, f);
    }
    fclose(f);
    return 1;
}

static int replay_seeds(const char *dir)
{
    harness_t h;
    int ok = 1;
    /* a whole two-tier round: every party's journal */
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    ok &= write_journal(dir, "host-done", &h, 0, 1) && write_journal(dir, "member-done", &h, 1, 1);
    h_free(&h);
    /* a member after its partial signatures, a host collecting them */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0) h_deliver(&h, 0, 0);
    ok &= write_journal(dir, "member-signed", &h, 2, 0) && write_journal(dir, "host-collecting", &h, 0, 0);
    h_free(&h);
    /* a member in the nonce phase */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && h_count_kind(&h, 3, GZ_SIGN_MSG_NONCES) == 0) h_deliver(&h, 0, 0);
    ok &= write_journal(dir, "member-nonces", &h, 3, 1);
    h_free(&h);
    return ok && check_done() == 0 ? 0 : 1;
}

/* Review A, F1: an error leaves the engine refusing every call until a start
 * rebuilds it from storage, and the start recovers it. */
static void test_errors(void)
{
    static gz_action_t slots[1];
    static uint8_t bytes[64];
    gz_action_list_t small;
    harness_t h;
    h_init(&h, 3);
    /* the host: a begin whose actions do not fit */
    uint8_t p[W_PARAMS];
    w_params(p, 1, 1, w_mask(3), 0);
    gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
    CHECK(w_begin_params(h.p[0].e, &h.builder, p, W_PARAMS, &small) == GZ_ERR_NO_SPACE && small.count == 0 && small.used == 0);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_ERR_FAILED);
    gz_event_t tick;
    memset(&tick, 0, sizeof tick);
    tick.kind = GZ_EVENT_TIMER_FIRED; tick.u.timer.timer_id = 0x5347u;
    gz_action_list_init(&small, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_handle(h.p[0].e, &tick, &small) == GZ_ERR_FAILED && small.count == 0);
    CHECK(h_restart(&h, 0) == GZ_OK && h_newest(&h, 0) == NULL && h.p[0].e->attempts == 0);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    /* a member: a proposal whose answer does not fit */
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(k >= 0);
    gz_event_t ev;
    CHECK(w_msg_event(&h.builder, 0, 1, h.q[k].b, h.q[k].len, &ev));
    gz_action_list_init(&small, slots, 1, bytes, sizeof bytes);
    CHECK(gz_sign_handle(h.p[1].e, &ev, &small) == GZ_ERR_NO_SPACE && small.count == 0);
    size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
    CHECK(h_deliver(&h, (size_t)k, 1) == GZ_ERR_FAILED && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces);
    CHECK(h_restart(&h, 1) == GZ_OK && h_newest(&h, 1) == NULL);
    h_flush(&h, 100000);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
    for (uint32_t j = 1; j <= 3; j++) CHECK(h_newest(&h, j) && h_newest(&h, j)->state == GZ_SIGN_ROUND_COMPLETE);
    /* the same with a start that cannot emit: still failed, and a later start recovers */
    gz_storage_reader_t rd = {h_next, h_rewind, &h.p[2], h.p[2].incarnation, 0, {NULL, 0}};
    int more = 1;
    gz_action_list_init(&small, slots, 0, bytes, 0);
    CHECK(gz_sign_start(h.p[2].e, &rd, &small, &more) != GZ_OK && small.count == 0);
    gz_action_list_init(&small, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_handle(h.p[2].e, &tick, &small) == GZ_ERR_FAILED && small.count == 0);
    gz_action_list_init(&small, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_start(h.p[2].e, &rd, &small, &more) == GZ_OK && more == 0);
    CHECK(h_newest(&h, 2) && h_newest(&h, 2)->state == GZ_SIGN_ROUND_COMPLETE);
    h_free(&h);
}

/* Review A, F3: a new round pushes out a round that is over (here a newer
 * Aborted one) before a Complete one, however old. */
static void test_eviction_order(void)
{
    harness_t h;
    uint8_t ids[GZ_SIGN_MAX_ROUNDS][32];
    h_init(&h, 3);
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        memcpy(ids[k], h_newest(&h, 0)->id, 32);
        h_flush(&h, 100000);
    }
    gz_sign_round_t *last = (gz_sign_round_t *)(uintptr_t)h_find(&h, 1, ids[GZ_SIGN_MAX_ROUNDS - 1]);
    CHECK(last && last->state == GZ_SIGN_ROUND_COMPLETE);
    if (last) last->state = GZ_SIGN_ROUND_ABORTED;      /* as if the newest had ended before its partial signatures */
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(h_find(&h, 1, ids[0]) != NULL && h_find(&h, 1, ids[GZ_SIGN_MAX_ROUNDS - 1]) == NULL);
    h_free(&h);
}

/* Review A, F2: ordinary use never fills a fixed list. Many rounds; every
 * party starts again from its journal, every member still takes part, and
 * the first identifier is still refused. */
static void test_many_rounds(int rounds)
{
    harness_t h;
    h_init(&h, 3);
    h.max_attempts = 100000;
    CHECK(h_restart(&h, 0) == GZ_OK);
    int stopped = -1;
    for (int k = 0; k < rounds; k++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        for (uint32_t j = 1; j <= 3; j++)
            if (stopped < 0 && h_newest(&h, j)->state != GZ_SIGN_ROUND_COMPLETE) stopped = k;
    }
    CHECK(stopped < 0 && h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
    for (uint32_t g = 0; g <= 3; g++) CHECK(h_restart(&h, g) == GZ_OK && h.p[g].e->n_known == (size_t)rounds - GZ_SIGN_MAX_ROUNDS);
    for (uint32_t g = 1; g <= 3; g++) CHECK(h.p[g].e->n_exposures == (size_t)rounds && !h.p[g].e->exposures_lost);   /* C7: each kept */
    const h_sent_t *p0 = h_sent_kind(&h, 0, GZ_SIGN_MSG_PROPOSE, 0);
    size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
    h_inject(&h, 0, 1, p0->b, p0->len);
    CHECK(check_abort(&h.sent[h.n_sent - 1], R(GZ_SIGN_WHY_KNOWN_ROUND), WHOLE, 0, NULL) && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces);
    printf("  many rounds: %d, each party starts again; refused identifiers held %zu\n", rounds, h.p[1].e->n_known);
    h_free(&h);
}

static void flush_but(harness_t *h, uint32_t silent, int drop);

/* Review A, F4, and P4.3 item 12: a member's signed abort. Reason 3 (it
 * restarted) is honest only if the host already holds that member's nonces
 * for the round: then it is excused every time; a member that never sent a
 * nonce is blamed. Reason 6 (another round on its outputs) is blamed unless
 * the host holds another round on that outpoint. */
/* The keep hook of gz_sign_forget_kept_unless for the tests: every scope's lobby is open when ctx is set. */
static int keep_scope_open(void *ctx, const uint8_t scope[32])
{
    (void)scope;
    return ctx != NULL;
}

static void test_abort_blame(void)
{
    harness_t h;
    uint8_t buf[512], id[32];
    const gz_sign_round_t *r, *f;
    h_init(&h, 3);
    /* member 3 is silent, so the round waits; members 1 and 2 have sent their nonces; party 1 says it
     * restarted (reason 3): with its nonces held, excused, once */
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_participants == 4);
    memcpy(id, r->id, 32);
    flush_but(&h, 3, 1);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 3, 1));                 /* party 1 is participant 1 */
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 0));
    /* the retry, everyone kept: the same again, nonces then reason 3: blamed this time. A signed reason 3
     * is no proof of a restart; it is excused once per scope and key (review A of PR 52, H1) */
    r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && memcmp(r->id, id, 32) != 0 && r->def.n_participants == 4);
    memcpy(id, r->id, 32);
    flush_but(&h, 3, 1);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 3, 1));
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u));
    r = h_newest(&h, 0);                                                /* the retry leaves party 1 out */
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_participants == 3 && w_party_of(r->def.participants[1].contribution_key) == 2);
    memcpy(id, r->id, 32);
    h_inject(&h, 2, 0, buf, make_abort(buf, id, 6, 2));                 /* no other round on its outpoint */
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u));
    h_free(&h);
    /* a restart before any of its nonces was held: blamed at once */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 3, 1));
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u));
    h_free(&h);
    /* reason 6 while the host holds a finished round on the same outpoint: not blamed */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    r = h_newest(&h, 0);
    memcpy(id, r->id, 32);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 6, 1));
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 0));
    h_free(&h);
    /* ... and once that finished round has left the slots, kept compactly (P4.3 item 8, RULE:EXCUSE_KEPT):
     * still not blamed */
    {
        gz_action_list_t list;
        uint8_t done[32];
        h_init(&h, 3);
        h.p[0].e->cfg.retry = NULL;
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        h_flush(&h, 100000);
        CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE);
        memcpy(done, h_newest(&h, 0)->id, 32);
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) {                   /* rounds on other outpoints, each cancelled */
            CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_cancel(h.p[0].e, h_newest(&h, 0)->def.outer_digest, &list) == GZ_OK);
            h_apply(&h, 0, &list);
            while (h.nq) h_drop_msg(&h, 0);
        }
        CHECK(h_find(&h, 0, done) == NULL);                               /* it has left the slots */
        CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
        r = h_newest(&h, 0);
        memcpy(id, r->id, 32);
        h_inject(&h, 1, 0, buf, make_abort(buf, id, 6, 1));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 0));
        /* At a start, kept rounds of a scope whose lobby is gone are forgotten (review A of PR 52, L3) */
        int kept = 0;
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) kept += h.p[0].e->kept[k].used;
        CHECK(kept > 0);
        gz_sign_forget_kept_unless(h.p[0].e, keep_scope_open, (void *)"open");
        kept = 0;
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) kept += h.p[0].e->kept[k].used;
        CHECK(kept > 0);                                                  /* its lobby is still open: kept */
        gz_sign_forget_kept_unless(h.p[0].e, keep_scope_open, NULL);
        kept = 0;
        for (int k = 0; k < GZ_SIGN_MAX_KEPT; k++) kept += h.p[0].e->kept[k].used;
        CHECK(kept == 0);
        h_free(&h);
    }
}

/* Review A, F6: a tier result that names an item of the tier the member does
 * not sign, with that item's valid final signature, in place of one of its
 * own. The count still matches; the member must refuse it (Unfinished,
 * nothing saved, no partial signature for the next tier: C6). */
static void test_result_foreign_item(void)
{
    harness_t h;
    static uint8_t bad[GZ_SIGN_MAX_MSG];
    gz_sign_msg_t msg;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT) < 0) h_deliver(&h, 0, 0);
    long i = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT);
    CHECK(i >= 0);
    if (i < 0) { h_free(&h); return; }
    const gz_sign_round_t *hr = h_newest(&h, 0), *m = h_newest(&h, 1);
    size_t len = h.q[i].len;
    memcpy(bad, h.q[i].b, len);
    CHECK(gz_sign_decode(bad, len, &msg) && msg.n >= 1);
    uint32_t k = 0xffffffffu;
    for (uint32_t x = 0; x < hr->def.n_items && k == 0xffffffffu; x++)
        if (hr->def.items[x].tier == msg.tier && !items_of_has(hr, m->me, (int)x) && hr->have_final[x]) k = x;
    CHECK(k != 0xffffffffu);
    if (k == 0xffffffffu) { h_free(&h); return; }
    uint8_t *e0 = (uint8_t *)(uintptr_t)msg.entry[0];
    e0[0] = (uint8_t)(k >> 24); e0[1] = (uint8_t)(k >> 16); e0[2] = (uint8_t)(k >> 8); e0[3] = (uint8_t)k;
    memcpy(e0 + 4, hr->final_sig[k], 64);
    w_resign(bad, len, 0);
    h_drop_msg(&h, (size_t)i);
    size_t recs = h.p[1].n_recs, psigs = h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS), nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
    h_inject(&h, 0, 1, bad, len);
    CHECK(m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == GZ_SIGN_WHY_BAD_RESULT && h.p[1].n_recs == recs);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == psigs && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces);
    h_free(&h);
}

/* Review A, F7 (D11): a proposal whose envelope scope is not the lobby the
 * builder names, validly signed by the host: refused as an invalid round. */
static void test_proposal_scope(void)
{
    harness_t h;
    static uint8_t bad[GZ_SIGN_MAX_PROPOSAL], good[GZ_SIGN_MAX_PROPOSAL];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    long i = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(i >= 0);
    if (i < 0) { h_free(&h); return; }
    size_t len = h.q[i].len;
    memcpy(bad, h.q[i].b, len);
    bad[6] ^= 1;                                                        /* the envelope's scope */
    w_resign(bad, len, 0);
    h_drop_msg(&h, (size_t)i);
    size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
    h_inject(&h, 0, 1, bad, len);
    CHECK(check_abort(&h.sent[h.n_sent - 1], R(GZ_SIGN_WHY_INVALID_ROUND), WHOLE, 0, NULL) && h.sent[h.n_sent - 1].party == 1);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces && h_newest(&h, 1) == NULL);
    h_free(&h);
    /* The host's own proposal, unchanged, on another member's link: a member takes a proposal only on
     * its link with the host (P4.3, RULE:PROPOSAL_LINK); on that link it is taken. */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    i = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
    CHECK(i >= 0);
    if (i < 0) { h_free(&h); return; }
    len = h.q[i].len;
    memcpy(good, h.q[i].b, len);
    h_drop_msg(&h, (size_t)i);
    nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
    h_inject(&h, 2, 1, good, len);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces && h_newest(&h, 1) == NULL);
    h_inject(&h, 0, 1, good, len);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces + 1 && h_newest(&h, 1) != NULL);
    h_free(&h);
}

/* A member's keys gone between tiers (its AT_JOIN gate closed, its lobby gone): at the next tier it has
 * no factory key, says so with reason 12, and makes no partial signature for it (review A of PR 52, M3). */
static void test_key_gone_mid_round(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    while (h.nq && h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 0) h_deliver(&h, 0, 0);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1);
    h.builder.no_factory = 1u << 1;
    h_flush(&h, 100000);
    const h_sent_t *a = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, 0);
    gz_sign_msg_t m;
    CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == 12);
    CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1 && h_newest(&h, 1)->tier_state[1] != GZ_SIGN_TIER_SIGNED);
    h.builder.no_factory = 0;
    h_free(&h);
}

/* A funding transaction longer than members hold (P4.3 item 13); its bytes are never read. */
static void long_funding_tx(gz_tree_proposal_t *q, int which)
{
    (void)which;
    q->funding_tx_len = GZ_SIGN_MAX_FUNDING_TX + 1;
}

/* P4.3: the lobby's calls into the engine (lobby_handoff.h, composite-node.md
 * 9.2). A second begin while the scope has an Active round is ignored, and so
 * is a begin of a (check, attempt) already begun; a begin the host cannot
 * propose (nonces due in less than one tick, a funding transaction over
 * 8,192 bytes) is the outcome Failed, nothing sent; member_left fails the round, blaming the member, only while it owes
 * the step under way; cancel fails the host's round with no outcome and sends
 * the aborts; a member's cancel wipes its secret nonces under the scope. */
static void test_handoff_calls(void)
{
    harness_t h;
    gz_action_list_t list;
    uint8_t p[W_PARAMS], scope[32], ckey1[33], ckey3[33];
    static w_begin_t wb;
    h_init(&h, 3);
    h.p[0].e->cfg.retry = NULL;
    h.drop_to = 1u << 3;                                   /* member 3 hears nothing: it owes its nonces */
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE);
    if (!r) { h_free(&h); return; }
    memcpy(scope, r->def.outer_digest, 32);
    memcpy(ckey1, r->def.participants[1].contribution_key, 33);
    memcpy(ckey3, r->def.participants[3].contribution_key, 33);
    /* one Active round per scope: another attempt now is ignored */
    uint64_t ignored = h.p[0].e->counters[GZ_SIGN_COUNT_IGNORED];
    size_t proposals = h_count_kind(&h, 0, GZ_SIGN_MSG_PROPOSE);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_IGNORED] == ignored + 1 && h_count_kind(&h, 0, GZ_SIGN_MSG_PROPOSE) == proposals);
    /* member 1 has sent its nonces: its leaving changes nothing yet (R7) */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_member_left(h.p[0].e, scope, ckey1, &list) == GZ_OK && list.count == 0);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_ACTIVE && h.builder.n_outcomes == 0);
    /* member 3 still owes them: the round fails at once, Retry, member 3 blamed */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_member_left(h.p[0].e, scope, ckey3, &list) == GZ_OK);
    h_apply(&h, 0, &list);
    w_keys_wiped(h.p[0].e);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_FAILED && h_newest(&h, 0)->why == GZ_SIGN_WHY_MEMBER_LEFT);
    CHECK(h.builder.n_outcomes == 1 && h.builder.outcomes[0] == GZ_SIGN_OUTCOME_RETRY && h.builder.outcome_blamed[0] == 1);
    /* the same (check, attempt) again (attempt 1; the ignored begin was never taken): ignored, its round
     * has ended */
    w_params(p, 1, 1, w_mask(3), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    ignored = h.p[0].e->counters[GZ_SIGN_COUNT_IGNORED];
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(h.p[0].e, &wb.b, &list) == GZ_OK && list.count == 0);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_IGNORED] == ignored + 1 && h.builder.n_outcomes == 1);
    /* nonces due in less than one tick: Failed, nothing sent, nothing saved */
    uint32_t due = h.builder.nonces_due_ms;
    h.p[0].e->cfg.tick_ms = 5; h.builder.nonces_due_ms = 4;
    w_params(p, 1, ++h.begun, w_mask(3), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(h.p[0].e, &wb.b, &list) == GZ_OK && list.count == 0);
    CHECK(h.builder.n_outcomes == 2 && h.builder.outcomes[1] == GZ_SIGN_OUTCOME_FAILED);
    h.p[0].e->cfg.tick_ms = 1; h.builder.nonces_due_ms = due;
    /* a funding transaction over 8,192 bytes (item 13): Failed, nothing sent */
    h.builder.mutate_proposal = long_funding_tx;
    w_params(p, 1, ++h.begun, w_mask(3), 0);
    CHECK(w_make_begin(&h.builder, p, W_PARAMS, &wb));
    h.builder.mutate_proposal = NULL;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_begin(h.p[0].e, &wb.b, &list) == GZ_OK && list.count == 0);
    CHECK(h.builder.n_outcomes == 3 && h.builder.outcomes[2] == GZ_SIGN_OUTCOME_FAILED);
    /* cancel: the host's Active round fails, no outcome (the lobby has ended), the aborts go out */
    h.drop_to = 0;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_ACTIVE);
    /* the proposal reaches the members, who make their nonces; the host hears none of them */
    h.drop_to = 1u;
    h_flush(&h, 100000);
    int with_nonces = 0;
    for (uint32_t g = 1; g <= 3; g++) {
        const gz_sign_round_t *m = h_newest(&h, g);
        for (int i = 0; m && i < GZ_SIGN_MAX_ITEMS; i++) with_nonces |= m->secnonce_serial[i] != 0;
    }
    CHECK(with_nonces);
    size_t aborts = h_count_kind(&h, 0, GZ_SIGN_MSG_ABORT);
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_cancel(h.p[0].e, scope, &list) == GZ_OK);
    h_apply(&h, 0, &list);
    CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_FAILED && h_newest(&h, 0)->why == GZ_SIGN_WHY_CANCELLED);
    CHECK(h.builder.n_outcomes == 3 && h_count_kind(&h, 0, GZ_SIGN_MSG_ABORT) > aborts);
    /* a member whose key hook gives nothing for the scope (no lobby, AT_JOIN's gate closed) ignores a
     * proposal, unanswered: no abort, no nonces (RULE:KEYS_FOR_PROPOSAL) */
    {
        h.drop_to = 0;
        h.builder.no_keys = 1u << 3;
        uint64_t ign = h.p[3].e->counters[GZ_SIGN_COUNT_IGNORED];
        size_t sent3 = 0, after3 = 0;
        for (size_t k = 0; k < h.n_sent; k++) sent3 += h.sent[k].party == 3;
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        long pi = q_find(&h, 0, 3, GZ_SIGN_MSG_PROPOSE);
        CHECK(pi >= 0);
        if (pi >= 0) h_deliver(&h, (size_t)pi, 0);
        for (size_t k = 0; k < h.n_sent; k++) after3 += h.sent[k].party == 3;
        CHECK(after3 == sent3 && h.p[3].e->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);
        h.builder.no_keys = 0;
        h.drop_to = 1u;
    }
    /* a member's cancel: its secret nonces under the scope are wiped */
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_cancel(h.p[1].e, scope, &list) == GZ_OK);
    h_apply(&h, 1, &list);
    w_keys_wiped(h.p[1].e);
    int left = 0;
    for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
        for (int i = 0; i < GZ_SIGN_MAX_ITEMS; i++) left |= h.p[1].e->rounds[k].secnonce_serial[i] != 0;
    CHECK(!left);
    h_free(&h);
}

/* Review B, B5: a member's rounds with partial signatures out come back from
 * a restart as they were. One round more than the engine holds in full, each
 * with its partial signatures sent and its result withheld: a new proposal
 * (a later attempt of the same check) leaves the one before it Unfinished,
 * which no record says. After a restart the same rounds are in memory in the
 * same states: the newest still waits for its result, the others are
 * Unfinished, not running again. */
#define RK_N (GZ_SIGN_MAX_ROUNDS + 1)
static void test_restart_keeps_unfinished(void)
{
    harness_t h;
    uint8_t ids[RK_N][32];
    const gz_sign_round_t *r;
    h_init(&h, 1);
    for (int k = 0; k < RK_N; k++) {
        CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
        memcpy(ids[k], h_newest(&h, 0)->id, 32);
        while (h.nq) {                              /* the host's result and round_complete never reach the member */
            long q;
            while ((q = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT)) >= 0 || (q = q_find(&h, 0, 1, GZ_SIGN_MSG_COMPLETE)) >= 0) h_drop_msg(&h, (size_t)q);
            if (h.nq) h_deliver(&h, 0, 0);
        }
        r = h_find(&h, 1, ids[k]);
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->ever_partial);
        if (k < RK_N - 1) h_host_settle(&h);       /* the host's Complete round ends, so the host has room */
    }
    for (int pass = 0; pass < 2; pass++) {
        CHECK(h_find(&h, 1, ids[0]) == NULL);
        for (int k = 1; k < RK_N; k++) {
            r = h_find(&h, 1, ids[k]);
            CHECK(r && r->ever_partial && r->state == (k == RK_N - 1 ? GZ_SIGN_ROUND_ACTIVE : GZ_SIGN_ROUND_UNFINISHED));
        }
        if (pass == 0) CHECK(h_restart(&h, 1) == GZ_OK);
    }
    h_free(&h);
}

/* A saved proposal with a record this software does not know is newer software's, not damage (journal.md 9.4; the owner's
 * rule): the start goes on, that round is refused for good and never taken up, whatever else its journal says of it, and
 * the next round of this member runs as ever. The same proposal cut short is damage, as before. */
/* A damaged saved proposal and the hook `damaged` (journal.md 9.4; rev474b H-1b): whoever keeps the factory to its exit says
 * so, and the start goes on with that round refused for good. Without the hook, or with its no, the start is refused as
 * ever (above). A record that cannot be read at all, and one that reads and is refused (its signature). */
static int DMG_SAYS, DMG_READ, DMG_BLIND;
static uint8_t DMG_ID[32], DMG_OP[36];
static int dmg_hook(void *ctx, const uint8_t *scope, const uint8_t *records, size_t len, const uint8_t *id)
{
    (void)ctx;
    if (!scope) { CHECK(records && len == 36 && id); memcpy(DMG_OP, records, 36); memcpy(DMG_ID, id, 32); DMG_BLIND++; }
    else { CHECK(records && len); memcpy(DMG_ID, id, 32); DMG_READ++; }
    return DMG_SAYS;
}
static void test_restart_damaged_proposal(void)
{
    for (int how = 0; how < 4; how++) {             /* empty; the message cut; its signature; its round_started in another batch */
        harness_t h;
        uint8_t id[32], fund[32];
        size_t at = SIZE_MAX;
        gz_bytes_t all, msg;
        h_init(&h, 3);
        CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        memcpy(id, h_newest(&h, 1)->id, 32);
        memcpy(fund, h_newest(&h, 1)->def.funding_txid, 32);
        for (size_t k = 0; k < h.p[1].n_recs && at == SIZE_MAX; k++) if (h.p[1].recs[k].type == GZ_SIGN_REC_ROUND_PROPOSAL) at = k;
        CHECK(at != SIZE_MAX);
        if (at == SIZE_MAX) { h_free(&h); return; }
        all.data = h.p[1].recs[at].b;
        all.len = h.p[1].recs[at].len;
        CHECK(gz_rec_find(all, 4, &msg) == 1);
        if (how == 0 || how == 3) h.p[1].recs[at].len = 0;
        if (how == 1) h.p[1].recs[at].len -= 1;
        if (how == 2) h.p[1].recs[at].b[(size_t)(msg.data - all.data) + msg.len - 1] ^= 1;
        if (how == 3) for (size_t k = at + 1; k < h.p[1].n_recs; k++) h.p[1].recs[k].batch++;
        CHECK(h_restart(&h, 1) == GZ_ERR_CORRUPT);
        for (DMG_SAYS = 0; DMG_SAYS <= 1; DMG_SAYS++) {
            DMG_READ = DMG_BLIND = 0;
            gz_sign_wipe(h.p[1].e);
            h_build(&h, 1);
            h.p[1].e->cfg.damaged = dmg_hook;
            CHECK(h_start(&h, 1) == (DMG_SAYS && how < 3 ? GZ_OK : GZ_ERR_CORRUPT));   /* kills DAMAGED_ASKED, DAMAGED_READ, DAMAGED_REFUSED */
            CHECK(DMG_BLIND == (how < 2) && DMG_READ == (how == 2));
            CHECK(how == 3 || memcmp(DMG_ID, id, 32) == 0);
            CHECK(how > 1 || memcmp(DMG_OP, fund, 32) == 0);   /* its round_started says which factory's it was */
        }
        if (how < 3) CHECK(h_find(&h, 1, id) == NULL && h.p[1].e->n_known == 1);
        h_free(&h);
    }
}

static void test_restart_newer_proposal(void)
{
    static const uint8_t more[5] = {238, 3, 1, 2, 3};
    harness_t h;
    uint8_t id[32];
    size_t at = SIZE_MAX;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    memcpy(id, h_newest(&h, 1)->id, 32);
    CHECK(h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    for (size_t k = 0; k < h.p[1].n_recs && at == SIZE_MAX; k++) if (h.p[1].recs[k].type == GZ_SIGN_REC_ROUND_PROPOSAL) at = k;
    CHECK(at != SIZE_MAX);
    if (at == SIZE_MAX) { h_free(&h); return; }
    for (int newer = 0; newer <= 1; newer++) {
        const h_rec_t keep = h.p[1].recs[at];
        gz_bytes_t old = {keep.b, keep.len}, msg;
        uint8_t *m, *b;
        size_t n = 0, ml;
        CHECK(gz_rec_find(old, 4, &msg) == 1 && msg.len > 66);
        ml = msg.len - 66;                          /* the signature is its last record */
        m = malloc(msg.len + sizeof more);
        b = malloc(keep.len + 64);
        memcpy(m, msg.data, ml);
        if (newer) { memcpy(m + ml, more, sizeof more); ml += sizeof more; }
        else ml -= 1;                               /* the last byte of the record before it lost */
        memcpy(m + ml, msg.data + msg.len - 66, 66);
        ml += 66;
        CHECK(gz_rec_put(b, keep.len + 64, &n, 2, id, 32) == GZ_OK && gz_rec_put(b, keep.len + 64, &n, 4, m, ml) == GZ_OK);
        h.p[1].recs[at].b = b;
        h.p[1].recs[at].len = n;
        CHECK(h_restart(&h, 1) == (newer ? GZ_OK : GZ_ERR_CORRUPT));   /* kills REPLAY_NEWER */
        if (newer) CHECK(h_find(&h, 1, id) == NULL && h.p[1].e->n_known == 1);
        free(m);
        if (!newer) { free(b); h.p[1].recs[at] = keep; }
        else free(keep.b);
    }
    h_host_settle(&h);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(memcmp(h_newest(&h, 1)->id, id, 32) != 0 && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
    h_free(&h);
}

/* ---- review B ---- */

/* Deliver every queued message but those from party `silent`, which stay queued (drop: are lost). */
static void flush_but(harness_t *h, uint32_t silent, int drop)
{
    size_t i = 0;
    for (size_t guard = 0; i < h->nq && guard < 200000; guard++) {
        if (h->q[i].from == silent) { if (drop) h_drop_msg(h, i); else i++; }
        else h_deliver(h, i, 0);
    }
}

/* Review B, B3 (the reviewer's probes P2 and P3), with P4.3 item 12: one
 * member cannot fail attempt after attempt with nobody blamed.
 *   Reason 3 ("I restarted") is excused only if the host holds that member's
 *   nonces for the round: a member that never sent one is blamed at once,
 *   whichever attempt it comes in and whoever began that attempt (the
 *   engine's retry hook, or the program with gz_sign_begin).
 *   Reason 6 ("another round on that output") is excused only when the host's
 *   own records show a round on that outpoint from which partial signatures
 *   may have left; an attempt that failed in its nonce step is not one. */
static void test_blame_across_attempts(void)
{
    harness_t h;
    uint8_t buf[512], id[32];
    const gz_sign_round_t *r, *f;
    int unblamed = 0, attempts = 0;
    /* P2: every attempt on one outpoint (the retry hook); member 1, silent, answers 3: blamed at once */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    for (int k = 0; k < 8; k++) {
        r = h_newest(&h, 0);
        if (!r || r->state != GZ_SIGN_ROUND_ACTIVE || r->def.n_participants != 4) break;
        memcpy(id, r->id, 32);
        flush_but(&h, 1, 1);
        h_inject(&h, 1, 0, buf, make_abort(buf, id, k == 0 ? 3 : 6, 1));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && f->why == GZ_SIGN_WHY_MEMBER_ABORT);
        attempts++;
        unblamed += f && SET_IS(f->blamed, 0);
        if (k == 0) CHECK(f && SET_IS(f->blamed, 2u));                         /* reason 3 with no nonce of it held: blamed */
    }
    CHECK(attempts == 1 && unblamed == 0);
    flush_but(&h, 1, 1);                                                 /* the second attempt goes on without member 1 */
    r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_DONE && r->def.n_participants == 3 && h.p[0].e->attempts == 2);
    h_free(&h);
    /* P3: every attempt begun by the program (no retry hook), each on its own outpoint; reason 3 every time
     * from a member that sends nothing: blamed every time */
    h_init(&h, 3);
    h.p[0].e->cfg.retry = NULL;
    unblamed = 0;
    for (int k = 0; k < 7; k++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        r = h_newest(&h, 0);
        memcpy(id, r->id, 32);
        flush_but(&h, 1, 1);
        h_inject(&h, 1, 0, buf, make_abort(buf, id, 3, 1));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u));
        unblamed += f && SET_IS(f->blamed, 0);
    }
    CHECK(unblamed == 0);
    /* a member whose nonces the host holds is excused once in the scope, then blamed: nonces then a
     * signed reason 3, attempt after attempt, would otherwise fail every attempt unblamed (review A of
     * PR 52, H1) */
    for (int k = 0; k < 3; k++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        flush_but(&h, 3, 1);
        h_inject(&h, 2, 0, buf, make_abort(buf, id, 3, 2));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, (k == 0 ? 0u : 4u)));
    }
    h_free(&h);
    /* Reason 6 from an honest member: the host restarts after the nonce sets of attempt 1 went out, which
     * fails that attempt (H13), and the test's host puts attempt 2 on the same outpoint, against H11.
     * Member 2 sent partial signatures in attempt 1, so its round there is unresolved and its reason 6
     * (C10) is honest: not blamed, since the host's own records show that attempt 1 may have released. */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0) h_deliver(&h, 0, 0);
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 1 && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_ACTIVE);
    while (h.nq) h_drop_msg(&h, 0);
    CHECK(h_restart(&h, 0) == GZ_OK);
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && f->why == GZ_SIGN_WHY_HOST_RESTART && SET_IS(f->blamed, 0));
    r = h_newest(&h, 0);                                                 /* the retry: the same outpoint */
    CHECK(r && f && r->state == GZ_SIGN_ROUND_ACTIVE && r->def.n_participants == 4 && memcmp(r->def.funding_txid, f->def.funding_txid, 32) == 0);
    if (r && r->state == GZ_SIGN_ROUND_ACTIVE) {
        memcpy(id, r->id, 32);
        h_inject(&h, 2, 0, buf, make_abort(buf, id, 6, 2));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 0));
    }
    h_free(&h);
}

/* Review B, B4 (probe P12) and its confirmations, N1 (probe C1) and N1b
 * (probe E1): the deadline of the nonce step and who is blamed for it.
 *   - Both sides take the deadline from the proposal's nonces_due_ms, the
 *     member's with a margin, whatever each one's own configuration says: the
 *     host's deadline always passes first.
 *   - A silent member is blamed, at the host's deadline; the members that
 *     waited are not, and they never give up before it.
 *   - A slow member whose nonces arrive inside the deadline completes.
 *   - A reason 4 that reaches the host while its attempt still runs was sent
 *     early: its sender is blamed at once, in every attempt, whoever else
 *     still owes nonces. */
static void test_deadline_abort(void)
{
    harness_t h;
    uint8_t id[32], buf[512];
    const gz_sign_round_t *f;
    /* Configurations that disagree (the host's deadline_ticks 30, the members' 6) change nothing: the
     * proposal says 12. Member 2 is silent: the host blames it at tick 12, and nobody gave up before. */
    h_init(&h, 3);
    h.p[0].e->cfg.deadline_ticks = 30;
    for (uint32_t g = 1; g <= 3; g++) h.p[g].e->cfg.deadline_ticks = 6;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    CHECK(h_newest(&h, 0)->nonce_ticks == 12);
    int failed_at = 0;
    for (int t = 1; t <= 60 && !failed_at; t++) {
        for (uint32_t g = 0; g <= 3; g++) h_tick(&h, g);
        f = h_find(&h, 0, id);
        if (f && f->state == GZ_SIGN_ROUND_FAILED) {
            failed_at = t;
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == 0 && h_count_kind(&h, 3, GZ_SIGN_MSG_ABORT) == 0);   /* nobody gave up first */
        }
        flush_but(&h, 2, 1);
    }
    f = h_find(&h, 0, id);
    CHECK(failed_at == 12 && f && f->why == GZ_SIGN_WHY_DEADLINE && SET_IS(f->blamed, 4u));   /* the silent one, at the host's deadline */
    CHECK(h_find(&h, 1, id) && h_find(&h, 1, id)->nonce_ticks == 12 + h.p[1].e->cfg.deadline_ticks);   /* a whole step timeout of its own (R1) */
    f = h_newest(&h, 0);                                                 /* the retry keeps members 1 and 3 */
    CHECK(f && f->def.n_participants == 3 && w_party_of(f->def.participants[1].contribution_key) == 1 &&
          w_party_of(f->def.participants[2].contribution_key) == 3);
    h_free(&h);
    /* A slow member inside the deadline: member 2's nonces arrive at tick 11. Nobody gave up, the round
     * completes, nobody is blamed. */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    for (int t = 1; t <= 11; t++) {
        for (uint32_t g = 0; g <= 3; g++) h_tick(&h, g);
        flush_but(&h, 2, 0);                                             /* member 2's messages wait */
    }
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_ACTIVE && h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == 0);
    h_flush(&h, 100000);
    CHECK(f && f->state == GZ_SIGN_ROUND_DONE && SET_IS(f->blamed, 0));
    for (uint32_t g = 1; g <= 3; g++) CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_ABORT) == 0);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_SILENT] == 0 && h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_FAULT] == 0);
    h_free(&h);
    /* The margin itself: a member waits the proposal's deadline and a whole step timeout more for the nonce
     * set (R1), then gives up. By then the host's attempt has ended, and the abort changes nothing there. */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    {
        long q = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
        CHECK(q >= 0);
        if (q >= 0) h_deliver(&h, (size_t)q, 0);
        while (h.nq) h_drop_msg(&h, 0);                                  /* everything else is lost: the host hears nobody */
        for (uint32_t t = 0; t < 12 + h.deadline_ticks - 1; t++) { h_tick(&h, 0); h_tick(&h, 1); while (h.nq) h_drop_msg(&h, 0); }
        f = h_find(&h, 1, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_ACTIVE && h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == 0);
        CHECK(h_find(&h, 0, id)->state == GZ_SIGN_ROUND_FAILED && SET_IS(h_find(&h, 0, id)->blamed, 0xeu));   /* the host's deadline came first */
        h_tick(&h, 1);
        CHECK(f && f->state == GZ_SIGN_ROUND_ABORTED && f->why == GZ_SIGN_WHY_DEADLINE);
        CHECK(check_abort(h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, 0), 4, WHOLE, 0, NULL));
        h_flush(&h, 100000);                                             /* the member's abort reaches the host: nothing changes */
        CHECK(h_find(&h, 0, id)->state == GZ_SIGN_ROUND_FAILED && SET_IS(h_find(&h, 0, id)->blamed, 0xeu) && h_find(&h, 0, id)->why == GZ_SIGN_WHY_DEADLINE);
    }
    h_free(&h);
    /* N1b, the reviewer's probe E1: member 1 sends its nonces and then, at once, a signed reason 4, while
     * member 2's nonces are still on their way. It is blamed at once, and again in every attempt the
     * program begins with it (no retry hook): it never fails one with nobody blamed. */
    h_init(&h, 3);
    h.p[0].e->cfg.retry = NULL;
    int unblamed = 0;
    for (int k = 0; k < 6; k++) {
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        flush_but(&h, 2, 0);                                             /* members 1 and 3 delivered; member 2's nonces wait */
        h_inject(&h, 1, 0, buf, make_abort(buf, id, 4, 1));
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && f->why == GZ_SIGN_WHY_MEMBER_ABORT && SET_IS(f->blamed, 2u));
        unblamed += !f || SET_IS(f->blamed, 0);
        h_flush(&h, 100000);                                             /* member 2's nonces arrive: too late to change it */
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u) && f->tier_state[0] == GZ_SIGN_TIER_NONCES);
    }
    CHECK(unblamed == 0 && h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_SILENT] == 6);
    h_free(&h);
    /* and with the retry hook: the next attempt leaves member 1 out and completes */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    flush_but(&h, 2, 0);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 4, 1));
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 2u));
    h_flush(&h, 100000);
    f = h_newest(&h, 0);
    CHECK(f && f->state == GZ_SIGN_ROUND_DONE && f->def.n_participants == 3 && w_party_of(f->def.participants[1].contribution_key) == 2 &&
          w_party_of(f->def.participants[2].contribution_key) == 3 && h.p[0].e->attempts == 2);
    h_free(&h);
    /* a reason 4 once the nonce sets are out: its sender owes its partial signatures, and is blamed */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq && h_count_kind(&h, 0, GZ_SIGN_MSG_ALL_NONCES) == 0) h_deliver(&h, 0, 0);
    CHECK(h_find(&h, 0, id)->tier_state[0] == GZ_SIGN_TIER_SIGNED);
    h_inject(&h, 3, 0, buf, make_abort(buf, id, 4, 3));
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && f->why == GZ_SIGN_WHY_MEMBER_ABORT && SET_IS(f->blamed, 8u));
    h_free(&h);
}

/* Review B, B2 and mutant M88: a proposal padded by the host (an unknown odd
 * record under its signature) up to the size the engine keeps is taken,
 * saved, and read back by the next start; a longer one is refused with
 * reason 9 before anything is built, made or saved. Never an error. */
static void test_proposal_too_long(void)
{
    static uint8_t b[GZ_SIGN_MAX_PROPOSAL + 1024];
    for (size_t more = 0; more <= 601; more = more ? more + 600 : 1) {
        harness_t h;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        long i = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
        CHECK(i >= 0);
        if (i < 0) { h_free(&h); continue; }
        size_t len = w_pad(h.q[i].b, h.q[i].len, GZ_SIGN_MAX_PROPOSAL + more - h.q[i].len - 4, 0, b);
        CHECK(len == GZ_SIGN_MAX_PROPOSAL + more);
        h_drop_msg(&h, (size_t)i);
        size_t recs = h.p[1].n_recs;
        CHECK(h_inject(&h, 0, 1, b, len) == GZ_OK && h.errors == 0);
        if (more == 0) {
            CHECK(h_newest(&h, 1) && h_newest(&h, 1)->proposal_len == len && h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 1 && h.p[1].n_recs > recs);
            h_flush(&h, 100000);
            CHECK(h_newest(&h, 0)->state == GZ_SIGN_ROUND_DONE && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE);
            CHECK(h_restart(&h, 1) == GZ_OK && h_newest(&h, 1) && h_newest(&h, 1)->state == GZ_SIGN_ROUND_COMPLETE && h.errors == 0);
        } else {
            CHECK(check_abort(&h.sent[h.n_sent - 1], 9, WHOLE, 0, NULL) && h.sent[h.n_sent - 1].party == 1);
            CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 0 && h_newest(&h, 1) == NULL && h.p[1].n_recs == recs);
            CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0);
        }
        h_free(&h);
    }
}

/* Mutant H68: the host takes a round_ack only under its member's own
 * signature (H1 funds on the acks; they are the host's evidence). */
static void test_ack_signature(void)
{
    harness_t h;
    static uint8_t ack[GZ_SIGN_MAX_SMALL_MSG], bad[GZ_SIGN_MAX_SMALL_MSG];
    size_t alen = 0;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq) {
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) {
            if (!alen && h.q[0].len <= sizeof ack) { alen = h.q[0].len; memcpy(ack, h.q[0].b, alen); }
            h_drop_msg(&h, 0);
        } else h_deliver(&h, 0, 0);
    }
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(alen && r && r->state == GZ_SIGN_ROUND_COMPLETE && SET_IS(r->acked, 0xcu));
    size_t recs = h.p[0].n_recs;
    memcpy(bad, ack, alen); bad[alen - 1] ^= 1;                          /* a damaged signature */
    h_inject(&h, 1, 0, bad, alen);
    memcpy(bad, ack, alen); w_resign(bad, alen, 2);                      /* another member's signature */
    h_inject(&h, 1, 0, bad, alen);
    CHECK(r->state == GZ_SIGN_ROUND_COMPLETE && SET_IS(r->acked, 0xcu) && h.p[0].n_recs == recs);
    h_inject(&h, 1, 0, ack, alen);
    CHECK(r->state == GZ_SIGN_ROUND_DONE && SET_IS(r->acked, 0xeu) && h.p[0].n_recs == recs + 1);
    h_free(&h);
}

/* Deliver everything queued but messages of `kind` from party `from`, which are dropped. */
static void flush_without(harness_t *h, uint32_t from, uint8_t kind)
{
    for (size_t guard = 0; h->nq && guard < 100000; guard++) {
        if (h->q[0].from == from && h_kind_of(h->q[0].b, h->q[0].len) == kind) h_drop_msg(h, 0);
        else h_deliver(h, 0, 0);
    }
}

/* Spec section 10 and messages.md 7.9 (S10 part 2): a member that withholds its ack costs the
 * attempt; the host gives it up and starts again without that member. A member that had acked
 * it keeps the round Complete (its exits stay section 7's: Live, Abandoned at the funding
 * deadline from its ack tip, Dead), saves the host's signed abort with it, and tells its lobby
 * Retry once, so the lobby takes the next check (C10). A forged abort, a duplicate and the abort
 * replayed after a restart change nothing. The next attempt, on a new outpoint that spends an
 * input of the acked one's funding (H11; WF_SAME_TREE keeps the input), is signed. */
static void test_acked_attempt_abandoned(void)
{
    harness_t h;
    uint8_t id[32], buf[512];
    size_t n;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) h_drop_msg(&h, 0);   /* member 1 withholds */
        else h_deliver(&h, 0, 0);
    }
    const gz_sign_round_t *m2 = h_find(&h, 2, id);
    CHECK(m2 && m2->state == GZ_SIGN_ROUND_COMPLETE && !m2->host_gave_up);
    size_t before = h.builder.m_n_outcomes[2];
    CHECK(before >= 1 && h.builder.m_outcomes[2][before - 1] == GZ_SIGN_OUTCOME_FUNDING);   /* its lobby went to Funding */
    /* a forged abort (another member's signature) aimed at the Complete round: ignored */
    size_t recs = h.p[2].n_recs;
    n = make_abort(buf, id, 4, 1);
    h_inject(&h, 0, 2, buf, n);
    CHECK(m2->state == GZ_SIGN_ROUND_COMPLETE && !m2->host_gave_up && h.builder.m_n_outcomes[2] == before && h.p[2].n_recs == recs);
    /* the host gives the attempt up: its abort reaches member 2 */
    for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_COMPLETE; k++) {
        h_tick(&h, 0);
        flush_without(&h, 1, GZ_SIGN_MSG_ACK);     /* member 1 keeps withholding its (resent) ack */
    }
    CHECK(h_find(&h, 0, id)->state == GZ_SIGN_ROUND_FAILED);
    m2 = h_find(&h, 2, id);
    CHECK(m2 && m2->state == GZ_SIGN_ROUND_COMPLETE && m2->host_gave_up);   /* Complete still: section 7's exits */
    {   /* the next attempt (H11: it spends the acked funding's input) is signed by member 2 */
        const gz_sign_round_t *nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id, 32) != 0 && h_find(&h, 2, nx->id) != NULL);
    }
    CHECK(h.builder.m_n_outcomes[2] >= before + 1 && h.builder.m_outcomes[2][before] == GZ_SIGN_OUTCOME_RETRY);
    size_t after = h.builder.m_n_outcomes[2];
    /* the same abort, really delivered again: nothing more */
    recs = h.p[2].n_recs;
    n = make_abort(buf, id, 4, 0);
    h_inject(&h, 0, 2, buf, n);
    CHECK(h.builder.m_n_outcomes[2] == after && h.p[2].n_recs == recs);
    /* restarted, the saved abort is known: replayed, it is not acted on again */
    CHECK(h_restart(&h, 2) == GZ_OK);
    m2 = h_find(&h, 2, id);
    CHECK(m2 && m2->state == GZ_SIGN_ROUND_COMPLETE && m2->host_gave_up);
    h_inject(&h, 0, 2, buf, n);
    CHECK(h.builder.m_n_outcomes[2] == after);
    size_t retries = 0;
    for (size_t k = before; k < h.builder.m_n_outcomes[2] && k < 8; k++)
        retries += h.builder.m_outcomes[2][k] == GZ_SIGN_OUTCOME_RETRY;
    CHECK(retries == 1);
    /* the saved abort (round_completed field 10, the record's last bytes its signature) damaged: the
     * start refuses it, never reads it as the host's (review of #122) */
    {
        long at = -1;
        for (size_t i = 0; i < h.p[2].n_recs; i++)   /* this round's newest round_completed: the one with field 10 */
            if (h.p[2].recs[i].type == GZ_SIGN_REC_ROUND_COMPLETED && h.p[2].recs[i].len > 34 && h.p[2].recs[i].b[0] == 2 &&
                h.p[2].recs[i].b[1] == 32 && !memcmp(h.p[2].recs[i].b + 2, id, 32)) at = (long)i;
        CHECK(at >= 0);
        if (at >= 0) {
            /* the abort's last byte: field 12 (type, length, the ack's depth: three bytes) follows field 10 */
            size_t last = h.p[2].recs[at].len - 1 - (h_find(&h, 2, id)->has_ack_depth ? 3u : 0u);
            h.p[2].recs[at].b[last] ^= 1;
            /* refused, as any record that does not read back: the start fails (GZ_ERR_CORRUPT) */
            CHECK(h_restart(&h, 2) != GZ_OK);
            h.p[2].recs[at].b[last] ^= 1;
        }
    }
    h_free(&h);
}

/* Review of #122: while attempt 1 of a lobby is unresolved at a member (acked and given up by the
 * host, or Unfinished: partial signatures out, no result), a proposal of another tree on that
 * attempt's own funding outpoint is refused (C10 first, reason 6; C7 would give 11), and nothing
 * is signed for it. The second tree comes from a second world whose host has the same fixed keys
 * (as test_c7_audit). */
static void other_tree_on_f1(int unfinished)
{
    static harness_t h, h2;
    uint8_t id[32];
    h_init(&h, 3);
    h_init(&h2, 3);
    h.p[0].e->cfg.retry = NULL;                    /* no next attempt in this world */
    h2.p[0].e->cfg.retry = NULL;
    CHECK(h_begin(&h, 1, 3, WF_SAME_TREE) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {
        uint8_t k = h_kind_of(h.q[0].b, h.q[0].len);
        if (!unfinished && h.q[0].from == 1 && k == GZ_SIGN_MSG_ACK) h_drop_msg(&h, 0);          /* member 1 withholds */
        else if (unfinished && h.q[0].to == 2 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    if (!unfinished) {
        for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_COMPLETE; k++) {
            h_tick(&h, 0);
            flush_without(&h, 1, GZ_SIGN_MSG_ACK);
        }
        CHECK(h_find(&h, 2, id) && h_find(&h, 2, id)->state == GZ_SIGN_ROUND_COMPLETE && h_find(&h, 2, id)->host_gave_up);
    } else {
        for (uint32_t k = 0; k <= h.deadline_ticks + 1 && h_find(&h, 2, id)->state != GZ_SIGN_ROUND_UNFINISHED; k++) {
            h_tick(&h, 2);
            while (h.nq) h_drop_msg(&h, 0);            /* its status requests go unanswered */
        }
        CHECK(h_find(&h, 2, id) && h_find(&h, 2, id)->state == GZ_SIGN_ROUND_UNFINISHED);
    }
    /* the other tree on the same outpoint, proposed by the same host key */
    h2.builder.mutate = other_tree;
    CHECK(h_begin(&h2, 1, 3, WF_SAME_TREE) == GZ_OK);
    const gz_sign_round_t *rb = h_newest(&h2, 0);
    CHECK(rb && !memcmp(rb->def.funding_txid, h_find(&h, 2, id)->def.funding_txid, 32) &&
          memcmp(rb->def.tree_digest, h_find(&h, 2, id)->def.tree_digest, 32) != 0);
    long at = -1;
    for (size_t i = 0; i < h2.nq; i++)
        if (h2.q[i].from == 0 && h2.q[i].to == 2 && h_kind_of(h2.q[i].b, h2.q[i].len) == GZ_SIGN_MSG_PROPOSE) at = (long)i;
    CHECK(at >= 0);
    if (at >= 0 && rb) {
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES), sent = h.n_sent;
        h.builder.mutate = other_tree;               /* member 2 builds the other tree from it, as its host did */
        h_inject(&h, 0, 2, h2.q[at].b, h2.q[at].len);
        h.builder.mutate = NULL;
        CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces && h_find(&h, 2, rb->id) == NULL);   /* nothing signed */
        CHECK(h.n_sent == sent + 1 && h.sent[h.n_sent - 1].party == 2 &&
              (check_abort(&h.sent[h.n_sent - 1], 6, WHOLE, 0, NULL) || check_abort(&h.sent[h.n_sent - 1], 11, WHOLE, 0, NULL)));
    }
    h_free(&h);
    h_free(&h2);
}

static void test_other_tree_on_unresolved(void)
{
    other_tree_on_f1(0);   /* acked, given up by the host */
    other_tree_on_f1(1);   /* Unfinished */
}

/* The reason of the last abort party `g` sent for round `id`, or -1. */
static int sent_abort_for(const harness_t *h, uint32_t g, const uint8_t id[32])
{
    int r = -1;
    for (size_t i = 0; i < h->n_sent; i++) {
        gz_sign_msg_t m;
        if (h->sent[i].party != g || !gz_sign_decode(h->sent[i].b, h->sent[i].len, &m) || m.kind != GZ_SIGN_MSG_ABORT) continue;
        if (m.round_id && !memcmp(m.round_id, id, 32)) r = m.reason;
    }
    return r;
}

/* H11 checked by member 2 on every later attempt (review of #124): each proposal the host sent it
 * after the attempt `first` is refused, reason 6, and not held; the host then leaves member 2 out
 * (a member that refuses is not asked again), so the host's newest attempt does not name it.
 * Returns how many such proposals there were (resends included), or -1. */
static int next_attempts_refused(const harness_t *h, const uint8_t first[32])
{
    int n = 0;
    for (size_t i = 0; i < h->n_sent; i++) {
        gz_sign_msg_t m;
        if (h->sent[i].party != 0 || h->sent[i].peer != 2 || h->sent[i].kind != GZ_SIGN_MSG_PROPOSE) continue;
        if (!gz_sign_decode(h->sent[i].b, h->sent[i].len, &m) || !m.round_id) return -1;
        if (!memcmp(m.round_id, first, 32)) continue;
        if (sent_abort_for(h, 2, m.round_id) != 6 || h_find(h, 2, m.round_id) != NULL) return -1;
        n++;
    }
    const gz_sign_round_t *nx = h_newest(h, 0);
    if (!nx || !memcmp(nx->id, first, 32)) return -1;
    for (int j = 0; j < nx->def.n_participants; j++)
        if (w_party_of(nx->def.participants[j].contribution_key) == 2) return -1;
    return n;
}

/* Review B of #122, M1: H11 checked by the member. Beside an attempt it acked (Complete), a next
 * attempt of the same lobby whose funding spends none of that funding's inputs is refused,
 * reason 6, and nothing is signed for it. */
static void test_h11_member(void)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_FRESH_INPUTS) == GZ_OK);   /* every attempt on inputs of its own: H11 broken */
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    CHECK(h_find(&h, 2, id) && h_find(&h, 2, id)->state == GZ_SIGN_ROUND_COMPLETE);
    size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
    for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_COMPLETE; k++) {
        h_tick(&h, 0);
        flush_without(&h, 1, GZ_SIGN_MSG_ACK);     /* member 1 keeps withholding its (resent) ack */
    }
    CHECK(h.builder.retries >= 1);                                   /* the host made next attempts */
    CHECK(next_attempts_refused(&h, id) >= 1);                       /* each sent to member 2: refused, reason 6 (L4) */
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);       /* member 2 signed nothing for them */
    h_free(&h);
}

/* Review B of #122, M2: H11 also beside an attempt left Unfinished (partial signatures out, no
 * result): the next attempt of the lobby on inputs of its own is refused, reason 6. */
static void test_h11_unfinished(void)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_FRESH_INPUTS) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {   /* member 1 never sends its partial signatures; member 2 sends its own */
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_PARTIALS) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    for (uint32_t k = 0; k <= h.deadline_ticks + 1 && h_find(&h, 2, id)->state != GZ_SIGN_ROUND_UNFINISHED; k++) {
        h_tick(&h, 2);
        h_flush(&h, 100000);
    }
    CHECK(h_find(&h, 2, id) && h_find(&h, 2, id)->state == GZ_SIGN_ROUND_UNFINISHED);
    size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
    for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_ACTIVE; k++) {
        h_tick(&h, 0);
        flush_without(&h, 1, GZ_SIGN_MSG_PARTIALS);   /* member 1 keeps its partial signatures back */
    }
    CHECK(next_attempts_refused(&h, id) >= 1);                       /* each next attempt sent to member 2: refused, reason 6 */
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);       /* member 2 signed nothing for them */
    h_free(&h);
}

/* Review A of #124: an exposure record whose funding transaction does not parse gives its entry no
 * inputs at the start, and H11 then fails closed: every next attempt sent to member 2 is refused,
 * reason 6, though in this world each funding spends the previous one's input 0. Undamaged, the
 * same run has member 2 sign the next attempt. */
static void h11_after_load(int damage)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);                       /* the world's fundings keep H11 */
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {   /* member 1 never sends its partial signatures; member 2 sends its own */
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_PARTIALS) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    /* member 2's exposure record: field 8, the funding transaction; its input count made 0 */
    long at = -1;
    for (size_t i = 0; i < h.p[2].n_recs; i++)
        if (h.p[2].recs[i].type == GZ_SIGN_REC_EXPOSURE && h.p[2].recs[i].len > 34 && !memcmp(h.p[2].recs[i].b + 2, id, 32)) at = (long)i;
    CHECK(at >= 0);
    if (at >= 0 && damage) {
        uint8_t *b = h.p[2].recs[at].b;
        size_t len = h.p[2].recs[at].len, k = 0;
        int done = 0;
        while (k + 2 <= len && !done) {           /* type, then a one-byte length (every field before 8 is short) */
            uint8_t type = b[k];
            size_t l = b[k + 1], v = k + 2;
            if (l >= 0xfd) { l = (size_t)b[k + 2] << 8 | b[k + 3]; v = k + 4; }
            if (type == 8) { CHECK(l > 5 && b[v + 4] != 0); b[v + 4] = 0; done = 1; }
            k = v + l;
        }
        CHECK(done);
    }
    CHECK(h_restart(&h, 2) == GZ_OK);
    size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
    for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_ACTIVE; k++) {
        h_tick(&h, 0);
        flush_without(&h, 1, GZ_SIGN_MSG_PARTIALS);
    }
    if (damage) {
        CHECK(next_attempts_refused(&h, id) >= 1);                   /* fail closed */
        CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);
    } else {
        CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) > nonces);     /* the control: member 2 signs the next attempt */
    }
    h_free(&h);
}

static void test_h11_unparsable_inputs(void)
{
    h11_after_load(0);
    h11_after_load(1);
}

/* Mutants H78 and H79: what the host tells the next attempt about released
 * partial signatures (H11: a new funding outpoint after any release). None in
 * the nonce step; possible once a nonce set went out, though no tier is done;
 * unknown, so possible, after a host restart. */
static void test_released(void)
{
    harness_t h;
    uint8_t buf[512], id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 5, 1));                 /* in the nonce step */
    CHECK(h.builder.retries == 1 && h.builder.last_released == 0);
    h_free(&h);
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq && h_count_kind(&h, 0, GZ_SIGN_MSG_ALL_NONCES) == 0) h_deliver(&h, 0, 0);
    CHECK(h_newest(&h, 0)->tier_state[0] == GZ_SIGN_TIER_SIGNED && h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0);
    h_inject(&h, 1, 0, buf, make_abort(buf, id, 5, 1));                 /* the nonce sets are out */
    CHECK(h.builder.retries == 1 && h.builder.last_released == 1);
    h_free(&h);
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    CHECK(h_restart(&h, 0) == GZ_OK);                                   /* the host restarts in the nonce step */
    CHECK(h_find(&h, 0, id) && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_FAILED && h_find(&h, 0, id)->why == GZ_SIGN_WHY_HOST_RESTART);
    CHECK(h.builder.retries == 1 && h.builder.last_released == 1);
    h_free(&h);
}

/* Mutant D55: a host message for a round the member knows is taken only in
 * that round's scope (the lobby). */
static void test_message_scope(void)
{
    harness_t h;
    static uint8_t b[GZ_SIGN_MAX_MSG];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES);
    CHECK(k >= 0);
    if (k >= 0) {
        size_t len = h.q[k].len;
        memcpy(b, h.q[k].b, len);
        b[6] ^= 1;                                                       /* the envelope's scope: another lobby */
        h_inject(&h, 0, 1, b, len);
        const gz_sign_round_t *r = h_newest(&h, 1);
        CHECK(r && r->state == GZ_SIGN_ROUND_ACTIVE && r->tier_state[0] == GZ_SIGN_TIER_NONCES && !r->have_all_nonces[0]);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0 && h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 0);
        h_deliver(&h, (size_t)q_find(&h, 0, 1, GZ_SIGN_MSG_ALL_NONCES), 0);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1);
    }
    h_free(&h);
}

/* Mutant H90: partial signatures that reach the host before it sent the
 * tier's nonce sets are counted and ignored: they blame nobody and end
 * nothing. */
static void test_early_partials(void)
{
    harness_t h;
    static uint8_t b[GZ_SIGN_MAX_LIST68_MSG], entries[GZ_SIGN_MAX_ITEMS * 68];
    uint32_t items[GZ_SIGN_MAX_ITEMS];
    uint8_t tier = 0;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    int n = items_of(r, 1, 0, items);
    CHECK(n > 0);
    memset(entries, 0x11, sizeof entries);
    for (int i = 0; i < n; i++) { entries[68 * i] = 0; entries[68 * i + 1] = 0; entries[68 * i + 2] = (uint8_t)(items[i] >> 8); entries[68 * i + 3] = (uint8_t)items[i]; }
    w_rec_t recs[3] = {{2, r->id, 32}, {4, &tier, 1}, {6, entries, (size_t)n * 68}};
    size_t len = w_message(b, sizeof b, GZ_SIGN_MSG_PARTIALS, recs, 3, 1);
    gz_sign_msg_t m;
    CHECK(len && gz_sign_decode(b, len, &m) && m.kind == GZ_SIGN_MSG_PARTIALS && m.n == n);
    uint64_t dups = h.p[0].e->counters[GZ_SIGN_COUNT_DUPLICATES];
    h_inject(&h, 1, 0, b, len);
    CHECK(r->state == GZ_SIGN_ROUND_ACTIVE && SET_IS(r->blamed, 0) && r->tier_state[0] == GZ_SIGN_TIER_NONCES);
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_DUPLICATES] == dups + 1 && h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_FAULT] == 0);
    h_flush(&h, 100000);                                                 /* and the round completes */
    CHECK(r->state == GZ_SIGN_ROUND_DONE);
    h_free(&h);
}

/* Member 1's copies of the host's round_tier_result and round_complete are held back (the first of each
 * kept in `res` and `cpl`); every other message is delivered until nothing is queued. */
static void rv_hold_back(harness_t *h, uint8_t *res, size_t *rlen, uint8_t *cpl, size_t *clen)
{
    *rlen = *clen = 0;
    for (size_t guard = 0; h->nq && guard < 100000; guard++) {
        const h_msg_t *m = &h->q[0];
        uint8_t k = h_kind_of(m->b, m->len);
        if (m->from == 0 && m->to == 1 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) {
            if (k == GZ_SIGN_MSG_RESULT && !*rlen) { memcpy(res, m->b, m->len); *rlen = m->len; }
            if (k == GZ_SIGN_MSG_COMPLETE && !*clen) { memcpy(cpl, m->b, m->len); *clen = m->len; }
            h_drop_msg(h, 0);
        } else h_deliver(h, 0, 0);
    }
}

/* Review of #133: a round given up and taken up again. Member 1 holds the round Signed (its last partial
 * signatures out) and makes it Unfinished, telling its lobby Retry (released): (0) the host's tier result is
 * bad, (1) no result comes before the step timeout, (2) the host's signed round_abort comes (#133). Then the
 * host's valid round_tier_result and round_complete come after all: the round is Active again, member 1
 * acks, and the round is Complete. Its lobby is told Funding (released) after the Retry, once: without it
 * (REPORT_ONCE) the lobby stayed Open and the node never followed the acked factory, so its burial was
 * dropped as the exposure's own funding and the journal kept the factory Abandoned. With a restart after
 * the ack: the round comes back Complete with the same ack, and nothing is told again (the lobby's Funding
 * was saved with the ack). With a restart between the Retry and the valid result instead (review A of
 * #137, L5): the round comes back from the journal, is taken up again by the result, and the lobby is
 * told Funding once, last. */
static void test_revived_round_funding(void)
{
    static uint8_t res[GZ_SIGN_MAX_MSG], cpl[GZ_SIGN_MAX_MSG], bad[GZ_SIGN_MAX_MSG];
    static const uint8_t why[3] = {GZ_SIGN_WHY_BAD_RESULT, GZ_SIGN_WHY_DEADLINE, GZ_SIGN_WHY_HOST_ABORT};
    for (int how = 0; how < 3; how++)
        for (int restart = 0; restart < 3; restart++) {
            harness_t h;
            size_t rlen, clen;
            uint8_t id[32];
            h_init(&h, 3);
            CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
            rv_hold_back(&h, res, &rlen, cpl, &clen);
            const gz_sign_round_t *m = h_newest(&h, 1);
            CHECK(rlen > 0 && clen > 0 && m && m->state == GZ_SIGN_ROUND_ACTIVE && m->tier_state[0] == GZ_SIGN_TIER_SIGNED);
            if (!rlen || !clen || !m) { h_free(&h); continue; }
            memcpy(id, m->id, 32);
            CHECK(h.builder.m_n_outcomes[1] == 0);
            if (how == 0) {                                          /* a bad final signature, re-signed by the host */
                gz_sign_msg_t mm;
                memcpy(bad, res, rlen);
                CHECK(gz_sign_decode(bad, rlen, &mm) && mm.n > 0);
                bad[(size_t)(mm.entry[0] - bad) + 4 + 10] ^= 1;
                w_resign(bad, rlen, 0);
                h_inject(&h, 0, 1, bad, rlen);
            } else if (how == 1) {                                   /* nothing reaches member 1 past its step timeout */
                h.drop_to = 1u << 1;
                for (int t = 0; t < 20; t++) { h_tick(&h, 1); h_flush(&h, 100000); }
                h.drop_to = 0;
            } else {                                                 /* the host's signed round_abort in Signed */
                uint8_t ab[512];
                h_inject(&h, 0, 1, ab, make_abort(ab, id, 4, 0));
            }
            m = h_find(&h, 1, id);
            CHECK(m && m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == why[how]);
            CHECK(h.builder.m_n_outcomes[1] == 1 && h.builder.m_outcomes[1][0] == GZ_SIGN_OUTCOME_RETRY &&
                  h.builder.m_released[1][0] == 1);
            while (h.nq) h_drop_msg(&h, 0);
            if (restart == 2) {                                      /* stopped before the result comes */
                CHECK(h_restart(&h, 1) == GZ_OK);
                while (h.nq) h_drop_msg(&h, 0);
                m = h_find(&h, 1, id);
                CHECK(m && m->tier_state[0] == GZ_SIGN_TIER_SIGNED &&
                      (m->state == GZ_SIGN_ROUND_UNFINISHED || m->state == GZ_SIGN_ROUND_ACTIVE));   /* not given up for good */
            }
            /* the host's valid result and round_complete, after all */
            unsigned long hook0 = W_KEY_HOOK_CALLS;
            h_inject(&h, 0, 1, res, rlen);
            m = h_find(&h, 1, id);
            CHECK(m && m->state == GZ_SIGN_ROUND_ACTIVE && m->tier_state[0] == GZ_SIGN_TIER_DONE);
            size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK);
            h_inject(&h, 0, 1, cpl, clen);
            m = h_find(&h, 1, id);
            CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
#ifdef W_ROUTE
            /* review of #329, H1 and B L2: per case, the key hook acks only the round rebuilt at a start */
            CHECK(restart == 2 ? W_KEY_HOOK_CALLS > hook0 : W_KEY_HOOK_CALLS == hook0);
#else
            (void)hook0;
#endif
            size_t no = h.builder.m_n_outcomes[1], fundings = 0;
            for (size_t k = 0; k < no && k < 8; k++) fundings += h.builder.m_outcomes[1][k] == GZ_SIGN_OUTCOME_FUNDING;
            CHECK(no >= 2 && no <= 8 && fundings == 1 && h.builder.m_outcomes[1][no - 1] == GZ_SIGN_OUTCOME_FUNDING &&
                  h.builder.m_released[1][no - 1] == 1);             /* Funding after the Retry, once */
            /* exactly the Retry and then the Funding, both released, also with the restart before the result: the
             * start tells nothing again (review A of #137, L on the range) */
            CHECK(no == 2 && h.builder.m_outcomes[1][0] == GZ_SIGN_OUTCOME_RETRY && h.builder.m_released[1][0] == 1);
            CHECK(restart == 2 || no == 2);
            h_flush(&h, 100000);
            CHECK(h_find(&h, 0, id) && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_DONE);
            if (restart == 1) {
                uint8_t tail[GZ_SIGN_MAX_SMALL_MSG];
                size_t tlen = m->tail_len;
                uint32_t at0 = m->ack_tip;
                uint8_t ftxid[32];
                uint32_t fvout = m->def.funding_vout;
                uint16_t nit = m->def.n_items;
                uint8_t fin0[GZ_SIGN_MAX_ITEMS];
                size_t have0 = 0;
                for (uint16_t i = 0; i < nit; i++) have0 += (fin0[i] = m->have_final[i] ? 1 : 0);
                memcpy(ftxid, m->def.funding_txid, 32);
                memcpy(tail, m->tail_msg, tlen);
                CHECK(h_restart(&h, 1) == GZ_OK);
                m = h_find(&h, 1, id);
                CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && m->tail_len == tlen && !memcmp(m->tail_msg, tail, tlen));
                if (m) {
                    /* review A of #137, M3: the round read back from the journal holds what the node's backstop
                     * gives the funding engine from (fundslot.c, fd_acked_of): its ack's tip, the same final
                     * signatures (whole_tree), and its saved proposal, whose funding transaction is the round's */
                    static gz_rmsg_propose_t rp;
                    uint16_t kd = 0;
                    const uint8_t *sc = NULL, *recs = NULL;
                    size_t nrec = 0, have = 0;
                    uint8_t txid[32];
                    int ok = (gz_rmsg_open(m->proposal, m->proposal_len, &kd, &sc, &recs, &nrec) == 0 &&
                              gz_rmsg_propose_decode(recs, nrec, &rp) == 0) ||
                             gz_rmsg_propose_decode(m->proposal, m->proposal_len, &rp) == 0;
                    for (uint16_t i = 0; i < m->def.n_items && i < nit; i++) have += (m->have_final[i] ? 1 : 0) == fin0[i];
                    CHECK(m->ack_tip == at0 && m->def.n_items == nit && nit > 0 && have0 > 0 && have == nit);
                    CHECK(ok && rp.p.funding_tx && rp.p.funding_tx_len > 0 && rp.p.funding_vout == fvout &&
                          !memcmp(rp.p.funding_txid, ftxid, 32) && !memcmp(m->def.funding_txid, ftxid, 32));
                    if (ok && rp.p.funding_tx) {
                        gz_sign_txid(rp.p.funding_tx, rp.p.funding_tx_len, txid);
                        CHECK(!memcmp(txid, ftxid, 32));
                    }
                }
            }
            h_ticks(&h, 3);
            CHECK(h.builder.m_n_outcomes[1] == no && h.errors == 0);  /* told once */
            h_free(&h);
        }
}

/* Review of #329, H1: the key hook signs the ack only of a round read back from the journal at a start with its
 * partials out (D-s1a1b-19), never of one the running engine gave up and took up again. Member 1 holds the
 * round Signed, its partials made by its signer round. Then (0) the host's signed round_abort in Signed, (1) a
 * newer attempt of the same check, which supersedes it, or (2) its lobby's cancel: the round may still be
 * acked, so its signer round stays open (sg_handle, sg_partial), and the host's valid result and round_complete
 * after all are acked through the signer, which checks the finals first (C6): no key hook call. (3) The abort,
 * then a restart: the round comes back rebuilt (sg_rebuilt) with no signer round, and its ack is the key
 * hook's, as ruled. (4) The abort, then the signer forgets its rounds with no restart (the program drops a
 * lobby's signer slot at slot_closed, D-s1a1b-24): no ack at all, never one on the key hook. (5) The abort, then
 * the round's signer round is gone from the engine's own memory too (sg_handle and sg_partial cleared, as the
 * engine did before this fix) and the signer will not open it again: still no ack, and none on the key hook, since
 * the round was not read back at a start (sg_rebuilt). */
static void test_revived_ack_route(void)
{
    static uint8_t res[GZ_SIGN_MAX_MSG], cpl[GZ_SIGN_MAX_MSG];
    for (int how = 0; how < 6; how++) {
        harness_t h;
        size_t rlen, clen;
        uint8_t id[32], scope[32];
        gz_action_list_t list;
#ifndef W_SIGNER_PORT
        if (how >= 4) continue;                                  /* no signer to forget anything */
#endif
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        rv_hold_back(&h, res, &rlen, cpl, &clen);
        const gz_sign_round_t *m = h_newest(&h, 1);
        CHECK(rlen > 0 && clen > 0 && m && m->state == GZ_SIGN_ROUND_ACTIVE && m->tier_state[0] == GZ_SIGN_TIER_SIGNED);
        if (!rlen || !clen || !m) { h_free(&h); continue; }
        memcpy(id, m->id, 32);
        memcpy(scope, m->def.outer_digest, 32);
        CHECK(!m->sg_rebuilt);
#ifdef W_SIGNER_PORT
        CHECK(m->sg_handle != 0 && m->sg_partial);
#endif
        if (how == 1) {                                          /* a newer attempt of the same check, run through */
            CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
            h_flush(&h, 100000);
        } else if (how == 2) {                                   /* its lobby's cancel */
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_cancel(h.p[1].e, scope, &list) == GZ_OK);
            h_apply(&h, 1, &list);
        } else {                                                 /* the host's signed round_abort in Signed */
            uint8_t ab[512];
            h_inject(&h, 0, 1, ab, make_abort(ab, id, 4, 0));
        }
        while (h.nq) h_drop_msg(&h, 0);
        m = h_find(&h, 1, id);
        CHECK(m && m->tier_state[0] == GZ_SIGN_TIER_SIGNED && m->ever_partial && !m->sg_rebuilt);
        if (how == 0 || how >= 3) CHECK(m && m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == GZ_SIGN_WHY_HOST_ABORT);
        if (how == 1) CHECK(m && m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == GZ_SIGN_WHY_SUPERSEDED);
#ifdef W_SIGNER_PORT
        CHECK(m && m->sg_handle != 0 && m->sg_partial);          /* RULE:PORT_KEEP_REVIVABLE */
        if (how >= 4) gz_sst_reset(W_SST[1]);
        if (how == 5) {                                          /* the engine's memory of it gone as well */
            for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++)
                if (!memcmp(h.p[1].e->rounds[k].id, id, 32)) { h.p[1].e->rounds[k].sg_handle = 0; h.p[1].e->rounds[k].sg_partial = 0; }
            gz_sst_refuse_open(W_SST[1], 1);                     /* the signer cannot take it up again (C6, D-s1a1b-5) */
        }
#endif
        if (how == 3) {
            CHECK(h_restart(&h, 1) == GZ_OK);
            while (h.nq) h_drop_msg(&h, 0);
            m = h_find(&h, 1, id);
            CHECK(m && m->sg_rebuilt && !m->sg_handle && !m->sg_partial);   /* RULE:REBUILT_FLAG */
        }
        unsigned long hook0 = W_KEY_HOOK_CALLS, fac0 = W_KEY_HOOK_FACTORY;
#ifdef W_SIGNER_PORT
        uint32_t fin0 = gz_sst_counts(W_SST[1]).finals;
#endif
        size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK);
        CHECK(h.p[1].e->acked_unreported == 0);
        h_inject(&h, 0, 1, res, rlen);
        h_inject(&h, 0, 1, cpl, clen);
        m = h_find(&h, 1, id);
        if (how >= 4) CHECK(m && m->state != GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks);
        else CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
        /* After its lobby's cancel no Retry was told, so REPORT_ONCE swallows the Funding of the acked round, and the
         * embedding is told so (acked_unreported, read by the node's after-start pass). After the host's abort in
         * Signed its lobby was told Retry and hears Funding instead: no flag. Kills SWALLOWED_FUNDING_FLAG in the
         * signing rules' own run (review of #383; tests/node/mutants.txt swallowed-funding-flag-gone is the node's). */
        if (how == 2) CHECK(h.p[1].e->acked_unreported == 1);                    /* RULE:SWALLOWED_FUNDING_FLAG */
        if (how == 0) CHECK(h.p[1].e->acked_unreported == 0);
#ifdef W_SIGNER_PORT
        /* through the signer: it took the finals before it signed the ack (C6) */
        if (how <= 2) CHECK(gz_sst_counts(W_SST[1]).finals > fin0);
#endif
#ifdef W_ROUTE
        /* RULE:ROUTE_REBUILT_AT_START: the key hook only for the rebuilt round's ack, a contribution key only */
        CHECK(how == 3 ? W_KEY_HOOK_CALLS > hook0 : W_KEY_HOOK_CALLS == hook0);
        CHECK(W_KEY_HOOK_FACTORY == fac0 && w_acks_refused() == 0);
#else
        (void)hook0; (void)fac0;
#endif
        h_free(&h);
    }
}

/* Review of #329, H1 (ROUTE_REBUILT_ACK_ONLY): a round read back at a start whose signer round of this life then made
 * partials of its own is acked through the signer, not the key hook. Member 1 restarts with its tier 0 partials out
 * (sg_rebuilt); its signer round is opened again for tier 1's nonces, makes tier 1's partials (sg_partial), and the
 * ack goes through the signer, which holds every final of member 1's items first (C6). */
static void test_rebuilt_then_signed_ack(void)
{
    harness_t h;
    uint8_t id[32];
    int own1 = 0;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    const gz_sign_round_t *m = NULL;
    for (size_t guard = 0; h.nq && guard < 100000; guard++) {
        m = h_newest(&h, 1);
        if (m && m->tier_state[0] == GZ_SIGN_TIER_SIGNED) break;
        h_deliver(&h, 0, 0);
    }
    m = h_newest(&h, 1);
    CHECK(m && m->def.n_tiers == 2 && m->tier_state[0] == GZ_SIGN_TIER_SIGNED && !m->sg_rebuilt);
    if (!m) { h_free(&h); return; }
    for (uint16_t i = 0; i < m->def.n_items; i++)
        for (uint8_t k = 0; k < m->def.items[i].n_signers; k++)
            own1 += m->def.items[i].tier == 1 && m->def.items[i].signers[k] == m->me;
    CHECK(own1 > 0);                                                 /* member 1 signs in tier 1 too */
    memcpy(id, m->id, 32);
    CHECK(h_restart(&h, 1) == GZ_OK);
    m = h_find(&h, 1, id);
    CHECK(m && m->sg_rebuilt && !m->sg_partial && !m->sg_handle);
    unsigned long hook0 = W_KEY_HOOK_CALLS;
    size_t acks = h_count_kind(&h, 1, GZ_SIGN_MSG_ACK);
    h_flush(&h, 100000);
    m = h_find(&h, 1, id);
    CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && m->sg_rebuilt && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == acks + 1);
#ifdef W_SIGNER_PORT
    CHECK(m && m->sg_partial && m->sg_handle != 0);                 /* tier 1's partials, by this life's signer round */
#endif
#ifdef W_ROUTE
    CHECK(W_KEY_HOOK_CALLS == hook0 && w_acks_refused() == 0);      /* RULE:ROUTE_REBUILT_ACK_ONLY */
#else
    (void)hook0;
#endif
    CHECK(h_find(&h, 0, id) && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_DONE);
    h_free(&h);
}

/* Review B of #137, H1: H11 asks for a new funding transaction. A next attempt of the lobby on another
 * output of the same funding transaction as an unresolved one (attempt 1, acked by member 2, member 1's
 * ack withheld) is refused by member 2, reason 6, before any nonce: once that transaction is buried both
 * outpoints exist, and two factories of the lobby could be live. */
static void test_h11_same_tx(void)
{
    harness_t h;
    uint8_t id[32], id2[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_OTHER_VOUT) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq) {
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) h_drop_msg(&h, 0);
        else h_deliver(&h, 0, 0);
    }
    const gz_sign_round_t *o = h_find(&h, 2, id);
    CHECK(o && o->state == GZ_SIGN_ROUND_COMPLETE);
    size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
    CHECK(h_begin(&h, 1, 3, WF_OTHER_VOUT) == GZ_OK);                  /* attempt 2: the same transaction, the other output */
    const gz_sign_round_t *nx = h_newest(&h, 0);
    CHECK(nx && o && memcmp(nx->id, id, 32) != 0 && !memcmp(nx->def.funding_txid, o->def.funding_txid, 32) &&
          nx->def.funding_vout != o->def.funding_vout);
    if (!nx) { h_free(&h); return; }
    memcpy(id2, nx->id, 32);
    h_flush(&h, 100000);
    CHECK(sent_abort_for(&h, 2, id2) == 6 && h_find(&h, 2, id2) == NULL);   /* refused, reason 6 */
    {   /* member 2 sent no nonce for attempt 2 */
        size_t for2 = 0;
        for (size_t i = 0; i < h.n_sent; i++) {
            gz_sign_msg_t mm;
            if (h.sent[i].party == 2 && h.sent[i].kind == GZ_SIGN_MSG_NONCES && gz_sign_decode(h.sent[i].b, h.sent[i].len, &mm) &&
                mm.round_id && !memcmp(mm.round_id, id2, 32))
                for2++;
        }
        CHECK(for2 == 0 && h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) >= nonces);
    }
    h_free(&h);
}

/* Re-reviews of #137 (A: M1; B: H1). H11's new funding transaction, against attempt 1 in each state it can
 * still be funded in, member 2 refusing attempt 2 on the other output of attempt 1's funding transaction,
 * reason 6, before any nonce: (0) attempt 1 Signed and given up by the host before member 2's ack
 * (Unfinished, held: its exposure entry and the round); (1) then Abandoned at its unfinished deadline (its
 * funding can still be buried late, and attempt 1 is followed for that, while attempt 2 would not be: the
 * funding engine follows a factory by its txid); (2) Abandoned and left memory (its exposure entry alone:
 * H11_SAME_TX_EXPOSED); (3) attempt 1 held in its nonce step, no partial signature out (the round alone:
 * H11_SAME_TX). Attempt 2's proposal reaches member 2 before anything else of attempt 2. */
static void test_h11_same_tx_unresolved(void)
{
    for (int mode = 0; mode < 4; mode++) {
        harness_t h;
        uint8_t id[32], id2[32], ab[512], t1[32];
        uint32_t v1;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, WF_OTHER_VOUT) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        memcpy(t1, h_newest(&h, 0)->def.funding_txid, 32);
        v1 = h_newest(&h, 0)->def.funding_vout;
        if (mode == 3) {   /* member 2 holds attempt 1 in its nonce step; the host gives it up, unheard */
            while (h.nq && !h_find(&h, 2, id)) h_deliver(&h, 0, 0);
            while (h.nq) h_drop_msg(&h, 0);
            for (uint32_t k = 0; k <= 4 * h.deadline_ticks && h_find(&h, 0, id) && h_find(&h, 0, id)->state == GZ_SIGN_ROUND_ACTIVE; k++) {
                h_tick(&h, 0);
                while (h.nq) h_drop_msg(&h, 0);
            }
            CHECK(!h_find(&h, 0, id) || h_find(&h, 0, id)->state != GZ_SIGN_ROUND_ACTIVE);
        } else {           /* member 2 signs and never hears the result; the host then gives attempt 1 up */
            while (h.nq) {
                uint8_t k = h_kind_of(h.q[0].b, h.q[0].len);
                if (h.q[0].to == 2 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) h_drop_msg(&h, 0);
                else h_deliver(&h, 0, 0);
            }
            h_inject(&h, 0, 2, ab, make_abort(ab, id, 4, 0));
            while (h.nq) h_drop_msg(&h, 0);
        }
        gz_sign_round_t *o = (gz_sign_round_t *)h_find(&h, 2, id);
        CHECK(o && (mode == 3 ? o->state == GZ_SIGN_ROUND_ACTIVE && !o->ever_partial
                              : o->state == GZ_SIGN_ROUND_UNFINISHED && o->ever_partial && o->tail_len == 0));
        if (!o) { h_free(&h); continue; }
        if (mode == 1 || mode == 2) {
            h.p[2].e->cfg.unfinished_ticks = 2;
            for (int k = 0; k < 20 && o->state != GZ_SIGN_ROUND_ABANDONED; k++) { h_tick(&h, 2); while (h.nq) h_drop_msg(&h, 0); }
            CHECK(o->state == GZ_SIGN_ROUND_ABANDONED);
        }
        if (mode == 2) {   /* the round leaves memory as an eviction leaves it: its exposure entry keeps its state */
            size_t i, n = h.p[2].e->n_exposures;
            for (i = 0; i < n; i++)
                if (!memcmp(h.p[2].e->exposed[i].round_id, id, 32)) break;
            CHECK(i < n);
            if (i < n) h.p[2].e->exposed[i].state = o->state;
            memset(o, 0, sizeof *o);
            CHECK(h_find(&h, 2, id) == NULL);
        }
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
        CHECK(h_begin(&h, 1, 3, WF_OTHER_VOUT) == GZ_OK);                  /* attempt 2: the same transaction, the other output */
        const gz_sign_round_t *nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id, 32) != 0 && !memcmp(nx->def.funding_txid, t1, 32) && nx->def.funding_vout != v1);
        if (!nx) { h_free(&h); continue; }
        memcpy(id2, nx->id, 32);
        long k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0) h_deliver(&h, (size_t)k, 0);
        CHECK(sent_abort_for(&h, 2, id2) == 6 && h_find(&h, 2, id2) == NULL);   /* refused, reason 6 */
        CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);             /* no nonce for it */
        h_free(&h);
    }
}

/* Re-review B of #137, M2: H11 again before the partial signatures. Member 2 holds attempt 1 in its nonce
 * step; a second Active round of the lobby on the other output of the same funding transaction is put
 * beside it (as a round read back at a start, which no proposal check saw), and then attempt 1's nonce sets
 * come: member 2 signs nothing for attempt 1 and refuses it, reason 6. */
static void test_h11_at_signing(void)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, WF_OTHER_VOUT) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    while (h.nq && q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
    long k = q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES);
    const gz_sign_round_t *o = h_find(&h, 2, id);
    gz_sign_round_t *b = NULL;
    for (int i = 0; i < GZ_SIGN_MAX_ROUNDS && !b; i++)
        if (h.p[2].e->rounds[i].state == GZ_SIGN_ROUND_FREE) b = &h.p[2].e->rounds[i];
    CHECK(k >= 0 && o && o->state == GZ_SIGN_ROUND_ACTIVE && !o->ever_partial && b);
    if (k < 0 || !o || !b) { h_free(&h); return; }
    memset(b, 0, sizeof *b);
    b->state = GZ_SIGN_ROUND_ACTIVE;
    b->def = o->def;
    b->def.funding_vout = o->def.funding_vout ^ 1u;
    memset(b->id, 0xb2, 32);
    b->seq = o->seq + 100;
    size_t partials = h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS);
    h_deliver(&h, (size_t)k, 0);
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == partials && h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    CHECK(sent_abort_for(&h, 2, id) == 6);
    memset(b, 0, sizeof *b);
    h_free(&h);
}

/* Re-reviews of #137, round 3, High 1: the member's own leaf depth its ack was judged with (the may_ack
 * hook's) is saved with the ack (round_completed field 12) and read back at a start, so that what follows
 * the acked factory has it after its lobby is gone, never a burial count in its place. */
static void test_ack_depth_saved(void)
{
    harness_t h;
    uint8_t id[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_flush(&h, 100000);
    for (int pass = 0; pass < 2; pass++) {
        for (uint32_t g = 1; g <= 3; g++) {
            const gz_sign_round_t *r = h_find(&h, g, id);
            int items = 0;
            CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
            if (!r) continue;
            for (int i = 0; i < r->def.n_items; i++)
                for (int k = 0; k < r->def.items[i].n_signers; k++) items += r->def.items[i].signers[k] == r->me;
            CHECK(items > 0 && r->has_ack_depth && r->ack_depth == (uint8_t)(items - 1));   /* the world's hook's depth */
        }
        if (!pass)
            for (uint32_t g = 1; g <= 3; g++) CHECK(h_restart(&h, g) == GZ_OK);   /* read back from round_completed */
    }
    h_free(&h);
}

/* Re-reviews of #137, round 3 (review D's H-1 of the signing checks; Low 5): H11's shared input, against
 * attempt 1 in each state its funding can still be buried in. Attempt 2 of the lobby on inputs of its own
 * (none of attempt 1's) is refused by member 2, reason 6, before any nonce: (0) attempt 1 given up by the
 * host and then Abandoned at its unfinished deadline, held; (1) Abandoned and left memory (its exposure
 * entry alone); (2) acked (Complete), held, its exposure entry gone (the round alone: H11_MEMBER); (3) acked
 * and resolved Live, the round alone; (4) Abandoned, the round alone; (5) Live, its exposure entry alone.
 * Before, an Abandoned or Live attempt was passed over: two attempts of one lobby could both be funded, the
 * first revived late by C11. */
static void test_h11_shared_input_settled(void)
{
    for (int mode = 0; mode < 6; mode++) {
        harness_t h;
        uint8_t id[32], id2[32], ab[512];
        int acked = mode == 2 || mode == 3 || mode == 5, alone = mode >= 2 && mode <= 4, left = mode == 1 || mode == 5;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, WF_FRESH_INPUTS) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        if (acked) {       /* member 2 acks; member 1 withholds its ack */
            while (h.nq) {
                if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) h_drop_msg(&h, 0);
                else h_deliver(&h, 0, 0);
            }
        } else {           /* member 2 signs and never hears the result; the host then gives attempt 1 up */
            while (h.nq) {
                uint8_t k = h_kind_of(h.q[0].b, h.q[0].len);
                if (h.q[0].to == 2 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) h_drop_msg(&h, 0);
                else h_deliver(&h, 0, 0);
            }
            h_inject(&h, 0, 2, ab, make_abort(ab, id, 4, 0));
            while (h.nq) h_drop_msg(&h, 0);
        }
        gz_sign_round_t *o = (gz_sign_round_t *)h_find(&h, 2, id);
        if (o && !acked) {
            h.p[2].e->cfg.unfinished_ticks = 2;
            for (int k = 0; k < 20 && o->state != GZ_SIGN_ROUND_ABANDONED; k++) { h_tick(&h, 2); while (h.nq) h_drop_msg(&h, 0); }
        }
        CHECK(o && o->ever_partial && o->state == (acked ? GZ_SIGN_ROUND_COMPLETE : GZ_SIGN_ROUND_ABANDONED));
        if (!o) { h_free(&h); continue; }
        if (mode == 3 || mode == 5) {   /* resolved Live */
            static gz_action_t s[8];
            static uint8_t sb[4096];
            gz_action_list_t l;
            gz_action_list_init(&l, s, 8, sb, sizeof sb);
            CHECK(gz_sign_resolve(h.p[2].e, id, GZ_SIGN_END_LIVE, &l) == GZ_OK);
            h_apply(&h, 2, &l);
            while (h.nq) h_drop_msg(&h, 0);
            CHECK(o->state == GZ_SIGN_ROUND_LIVE);
        }
        size_t i, n = h.p[2].e->n_exposures;
        for (i = 0; i < n; i++)
            if (!memcmp(h.p[2].e->exposed[i].round_id, id, 32)) break;
        CHECK(i < n);
        if (left && i < n) {    /* the round leaves memory as an eviction leaves it: its exposure entry alone */
            h.p[2].e->exposed[i].state = o->state;
            memset(o, 0, sizeof *o);
            CHECK(h_find(&h, 2, id) == NULL);
        }
        if (alone && i < n) {   /* its exposure entry gone: the round alone answers */
            h.p[2].e->n_exposures = n - 1;
            h.p[2].e->exposures[i] = h.p[2].e->exposures[n - 1];
            h.p[2].e->exposed[i] = h.p[2].e->exposed[n - 1];
            memset(&h.p[2].e->exposures[n - 1], 0, sizeof h.p[2].e->exposures[0]);
            memset(&h.p[2].e->exposed[n - 1], 0, sizeof h.p[2].e->exposed[0]);
        }
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
        CHECK(h_begin(&h, 1, 3, WF_FRESH_INPUTS) == GZ_OK);                    /* attempt 2: inputs of its own */
        const gz_sign_round_t *nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id, 32) != 0);
        if (!nx) { h_free(&h); continue; }
        memcpy(id2, nx->id, 32);
        long k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0) h_deliver(&h, (size_t)k, 0);
        CHECK(sent_abort_for(&h, 2, id2) == 6 && h_find(&h, 2, id2) == NULL);   /* refused, reason 6 */
        CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);             /* no nonce for it */
        h_free(&h);
    }
}

/* #141, round 3 (A R3-M1, B R3-1; design row 55): H11 does not consult an attempt archived under the watch budget
 * for the shared input, and keeps the same-txid refusal. Attempt 1 of the lobby: member 2 signs it and never hears
 * the result, the host gives it up, and it is Abandoned at its unfinished deadline (partial signatures out). The
 * node then drops the lobby under the watch budget, which archives it (gz_sign_archive_scope); the host spends
 * input 0 back, which member 2 never learns (an archived attempt is not followed), while members 1 and 3, which
 * still follow attempt 1, see it Dead; the person joins again. In modes 1 to 4 attempt 2 spends input 0 again (in
 * 1 and 2 as attempt 1's own funding transaction), so input 0 was not spent back: members 1 and 3 keep attempt 1
 * Complete (reviews of #141, round 4, B R4-3; review B of #149, L1), and in modes 1 and 2 they refuse attempt 2
 * too, reason 6 (H11_SAME_TX, attempt 1 not archived for them). Then attempt 2 of the lobby reaches member 2:
 *  (0) on a new input 0 (inputs of its own, none of attempt 1's): signed, no abort, nonces and partial signatures
 *      sent (before: refused, reason 6, at every later attempt, for good);
 *  (1) on the other output of attempt 1's funding transaction: still refused, reason 6 (H11_SAME_TX), no nonce;
 *  (2) as (1), attempt 1 out of memory, its exposure entry alone (H11_SAME_TX_EXPOSED);
 *  (3) spending attempt 1's input 0 again: H11 passes it as for an attempt not archived (a shared input), and
 *      the archived attempt no longer counts for "No attempt after an abandonment" either: signed;
 *  (4) as (3) without the archive: refused by "No attempt after an abandonment" (C7), reason 129, no nonce;
 *  (5) as (0), attempt 1 out of memory, its exposure entry alone (the entry loop alone). */
static void test_h11_archived(void)
{
    for (int mode = 0; mode < 6; mode++) {
        harness_t h;
        uint8_t id[32], id2[32], ab[512], scope[32], t1[32];
        static gz_action_t as[8];
        static uint8_t asb[4096];
        gz_action_list_t al;
        int same_tx = mode == 1 || mode == 2, left = mode == 2 || mode == 5, archive = mode != 4;
        uint8_t f1 = (uint8_t)(same_tx ? WF_OTHER_VOUT : 0);
        uint8_t f2 = (uint8_t)(same_tx ? WF_OTHER_VOUT : (mode == 0 || mode == 5) ? WF_FRESH_INPUTS : 0);
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, f1) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        memcpy(t1, h_newest(&h, 0)->def.funding_txid, 32);
        while (h.nq) {     /* member 2 signs and never hears the result; the host then gives attempt 1 up */
            uint8_t k = h_kind_of(h.q[0].b, h.q[0].len);
            if (h.q[0].to == 2 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) h_drop_msg(&h, 0);
            else h_deliver(&h, 0, 0);
        }
        h_inject(&h, 0, 2, ab, make_abort(ab, id, 4, 0));
        while (h.nq) h_drop_msg(&h, 0);
        gz_sign_round_t *o = (gz_sign_round_t *)h_find(&h, 2, id);
        if (o) {
            h.p[2].e->cfg.unfinished_ticks = 2;
            for (int k = 0; k < 20 && o->state != GZ_SIGN_ROUND_ABANDONED; k++) { h_tick(&h, 2); while (h.nq) h_drop_msg(&h, 0); }
        }
        CHECK(o && o->ever_partial && o->state == GZ_SIGN_ROUND_ABANDONED);
        if (!o) { h_free(&h); continue; }
        memcpy(scope, o->def.outer_digest, 32);
        for (uint32_t g = 1; g <= 3 && f2 == WF_FRESH_INPUTS; g += 2) {    /* members 1 and 3, which still follow
                                                                            * attempt 1, see the host's spend-back
                                                                            * of input 0 buried: Dead (only when
                                                                            * attempt 2 has inputs of its own) */
            gz_action_list_init(&al, as, 8, asb, sizeof asb);
            CHECK(gz_sign_resolve(h.p[g].e, id, GZ_SIGN_END_DEAD, &al) == GZ_OK);
            h_apply(&h, g, &al);
            while (h.nq) h_drop_msg(&h, 0);
        }
        if (archive) {     /* member 2's watch-budget drop of the lobby: its Abandoned attempt archived, saved */
            gz_action_list_init(&al, as, 8, asb, sizeof asb);
            CHECK(gz_sign_archive_scope(h.p[2].e, scope, &al) == GZ_OK && al.count >= 1);
            h_apply(&h, 2, &al);
            while (h.nq) h_drop_msg(&h, 0);
        }
        CHECK(gz_sign_archived(h.p[2].e, id) == archive && gz_sign_lobby_abandoned(h.p[2].e, scope) == !archive);
        if (left) {        /* the round leaves memory as an eviction leaves it: its exposure entry alone */
            size_t i, n = h.p[2].e->n_exposures;
            for (i = 0; i < n; i++)
                if (!memcmp(h.p[2].e->exposed[i].round_id, id, 32)) break;
            CHECK(i < n);
            if (i < n) h.p[2].e->exposed[i].state = o->state;
            memset(o, 0, sizeof *o);
            CHECK(h_find(&h, 2, id) == NULL && gz_sign_archived(h.p[2].e, id) == archive);
        }
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
        CHECK(h_begin(&h, 1, 3, f2) == GZ_OK);                                 /* attempt 2, after the rejoin */
        const gz_sign_round_t *nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id, 32) != 0 && (memcmp(nx->def.funding_txid, t1, 32) == 0) == same_tx);
        if (!nx) { h_free(&h); continue; }
        memcpy(id2, nx->id, 32);
        long k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0) h_deliver(&h, (size_t)k, 0);
        if (same_tx) {     /* the archived attempt's funding transaction: refused, reason 6 (H11) */
            CHECK(sent_abort_for(&h, 2, id2) == 6 && h_find(&h, 2, id2) == NULL);
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);
            for (uint32_t g = 1; g <= 3; g += 2) {   /* members 1 and 3 still follow attempt 1: also reason 6 */
                long kg = q_find(&h, 0, g, GZ_SIGN_MSG_PROPOSE);
                CHECK(kg >= 0);
                if (kg >= 0) h_deliver(&h, (size_t)kg, 0);
                CHECK(sent_abort_for(&h, g, id2) == 6 && h_find(&h, g, id2) == NULL);
            }
        } else if (!archive) {     /* C7 "No attempt after an abandonment": reason 129 (A R4-N1, B R4-3) */
            CHECK(sent_abort_for(&h, 2, id2) == 129 && h_find(&h, 2, id2) == NULL);
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);
        } else {           /* taken, and the round proceeds: member 2 releases its partial signatures */
            CHECK(sent_abort_for(&h, 2, id2) == -1 && h_find(&h, 2, id2) != NULL);
            for (int g = 0; g < 1000 && h.nq; g++) h_deliver(&h, 0, 0);
            const gz_sign_round_t *n2 = h_find(&h, 2, id2);
            CHECK(sent_abort_for(&h, 2, id2) == -1 && h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) > nonces && n2 && n2->ever_partial);
        }
        h_free(&h);
    }
}

/* #141, round 3 (B R3-2, A R3-L1): more than GZ_SIGN_ARCHIVE_MAX Abandoned attempts of the dropped lobby: none
 * is archived and nothing is saved (fail closed), counted as ignored; the attempts are still consulted (the join
 * stays refused) and, not archived, the node follows them again (fd_exposure_open) until they are Dead. With
 * exactly the maximum, every one is archived, in one record, and another lobby's attempt is not. */
static void test_archive_past_max(void)
{
    for (int over = 0; over < 2; over++) {
        harness_t h;
        uint8_t scope[32], other[32], rid[32];
        static gz_action_t s[8];
        static uint8_t sb[4096];
        gz_action_list_t l;
        size_t m = GZ_SIGN_ARCHIVE_MAX + (size_t)over, n0, arch = 0;
        gz_sign_t *e;
        h_init(&h, 3);
        e = h.p[2].e;
        n0 = e->n_exposures;
        memset(scope, 0x3a, 32);
        memset(other, 0x3b, 32);
        for (size_t k = 0; k <= m; k++) {   /* m Abandoned attempts of the lobby, and one of another lobby */
            gz_sign_exposed_t *x = &e->exposed[n0 + k];
            memset(x, 0, sizeof *x);
            memset(&e->exposures[n0 + k], 0, sizeof e->exposures[0]);
            memset(x->round_id, 0x40 + (int)k, 32);
            x->state = GZ_SIGN_ROUND_ABANDONED;
            x->has_scope = 1;
            memcpy(x->scope, k < m ? scope : other, 32);
        }
        e->n_exposures = n0 + m + 1;
        const uint64_t ign = e->counters[GZ_SIGN_COUNT_IGNORED];
        gz_action_list_init(&l, s, 8, sb, sizeof sb);
        CHECK(gz_sign_archive_scope(e, scope, &l) == GZ_OK && !e->failed);
        for (size_t k = 0; k <= m; k++) {
            memset(rid, 0x40 + (int)k, 32);
            arch += (size_t)gz_sign_archived(e, rid);
        }
        if (over) {
            CHECK(arch == 0 && l.count == 0 && e->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1);
            CHECK(gz_sign_lobby_abandoned(e, scope));     /* still consulted: the join stays refused until Dead */
        } else {
            CHECK(arch == m && l.count >= 1 && e->counters[GZ_SIGN_COUNT_IGNORED] == ign);
            CHECK(!gz_sign_lobby_abandoned(e, scope) && gz_sign_lobby_abandoned(e, other));
        }
        e->n_exposures = n0;
        h_free(&h);
    }
}

/* Re-reviews of #137, round 3, Low 1: a seat of an earlier epoch dropped at a start (gz_sign_drop_scope)
 * leaves its acked round's exposure entry in the round's state, with its ack tip and depth, as an eviction
 * does: never Free (held), which reads as a round settled for good, so the node still brings an acked
 * factory it does not follow to the person's attention. */
static void test_drop_scope_keeps_state(void)
{
    harness_t h;
    uint8_t id[32], scope[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_find(&h, 2, id);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->has_ack_depth);
    if (!r) { h_free(&h); return; }
    uint32_t tip = r->ack_tip;
    uint8_t d = r->ack_depth, hd = r->has_ack_depth;
    memcpy(scope, r->def.outer_digest, 32);
    gz_sign_drop_scope(h.p[2].e, scope);
    CHECK(h_find(&h, 2, id) == NULL);
    const gz_sign_exposed_t *x = NULL;
    for (size_t i = 0; i < h.p[2].e->n_exposures; i++)
        if (!memcmp(h.p[2].e->exposed[i].round_id, id, 32)) x = &h.p[2].e->exposed[i];
    CHECK(x && x->state == GZ_SIGN_ROUND_COMPLETE && x->ack_tip == tip && x->has_ack_depth == hd && x->ack_depth == d);
    h_free(&h);
}

/* Review B of #137, L2: a funding transaction with more inputs than the funding engine follows
 * (GZ_SIGN_MAX_FUNDING_INPUTS, its GZ_FUND_MAX_INPUTS) is refused before any nonce, so no ack is made
 * for a factory the node could not follow; at the limit the round completes. */
static void test_funding_inputs_cap(void)
{
    for (int over = 0; over < 2; over++) {
        harness_t h;
        h_init(&h, 3);
        W_FUNDING_INPUTS = over ? 198 : 197;
        gz_status_t st = h_begin(&h, 1, 3, 0);
        W_FUNDING_INPUTS = 0;
        if (st == GZ_OK) h_flush(&h, 100000);
        const gz_sign_round_t *m = h_newest(&h, 1);
        if (over) CHECK(st != GZ_OK || h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 0);
        else CHECK(st == GZ_OK && m && m->state == GZ_SIGN_ROUND_COMPLETE);
        h_free(&h);
    }
    {   /* review B of #137, round 5, L5: the member refuses it itself. The host's own begin refuses 198 inputs, so the
         * host's 197-input proposal is made again with one more input (the transaction's id, and so the funding
         * outpoint, follow), signed again with the host's key, and put to member 1 directly: no nonce, an abort with
         * reason 9 (capacity), nothing held */
        harness_t h;
        static gz_rmsg_propose_t pr;
        static uint8_t rec[GZ_SIGN_MAX_PROPOSAL], env[GZ_SIGN_MAX_PROPOSAL + 128], tx[GZ_SIGN_MAX_FUNDING_TX];
        gz_tree_proposal_t p;
        gz_rmsg_propose_in_t pin;
        gz_rmsg_wr_t w;
        uint8_t id[32], sig[64];
        long k = -1;
        memset(sig, 0, sizeof sig);
        h_init(&h, 3);
        W_FUNDING_INPUTS = 197;
        gz_status_t st = h_begin(&h, 1, 3, 0);
        W_FUNDING_INPUTS = 0;
        CHECK(st == GZ_OK);
        if (st == GZ_OK) k = q_find(&h, 0, 1, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0 && h.q[k].len > GZ_RMSG_HEADER &&
            gz_rmsg_propose_decode(h.q[k].b + GZ_RMSG_HEADER, h.q[k].len - GZ_RMSG_HEADER, &pr) == GZ_RMSG_OK &&
            pr.p.funding_tx_len + 41 <= sizeof tx && pr.p.funding_tx[4] == 197) {
            size_t n = pr.p.funding_tx_len, in_end = 5 + 197 * 41, len, at;
            size_t nonces = h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES);
            memcpy(id, pr.round_id, 32);
            memcpy(tx, pr.p.funding_tx, in_end);                            /* version, count, the 197 inputs */
            tx[4] = 198;
            memcpy(tx + in_end, pr.p.funding_tx + 5, 41);                   /* one more: input 0 with another outpoint */
            tx[in_end] ^= 0x5a;
            memcpy(tx + in_end + 41, pr.p.funding_tx + in_end, n - in_end); /* the outputs and lock time */
            p = pr.p;
            p.funding_tx = tx;
            p.funding_tx_len = n + 41;
            gz_sign_txid(tx, p.funding_tx_len, p.funding_txid);
            memset(&pin, 0, sizeof pin);
            pin.round_id = pr.round_id; pin.check_id = pr.check_id; pin.host_random = pr.host_random;
            pin.has_attempt = pr.has_attempt; pin.attempt = pr.attempt; pin.p = &p;
            pin.lstock_hashes = pr.lstock_hashes; pin.distribution = pr.distribution; pin.distribution_len = pr.distribution_len;
            len = gz_rmsg_propose_encode(&pin, rec, sizeof rec);
            CHECK(len > 0 && GZ_RMSG_HEADER + len + 66 <= sizeof env);
            if (len > 0 && GZ_RMSG_HEADER + len + 66 <= sizeof env) {
                memcpy(env, h.q[k].b, GZ_RMSG_HEADER);                        /* its header: the kind and the scope */
                memcpy(env + GZ_RMSG_HEADER, rec, len);
                at = GZ_RMSG_HEADER + len;
                gz_rmsg_wr_init(&w, env + at, sizeof env - at);
                gz_rmsg_put(&w, GZ_RMSG_SIG_TYPE, sig, 64);
                CHECK(gz_rmsg_wr_ok(&w));
                at += w.n;
                w_resign(env, at, 0);                                         /* the host's key */
                h_drop_msg(&h, (size_t)k);
                CHECK(h_inject(&h, 0, 1, env, at) == GZ_OK);
                CHECK(sent_abort_for(&h, 1, id) == 9);                        /* refused: capacity */
                CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == nonces && h_find(&h, 1, id) == NULL);
            }
        } else CHECK(0);
        h_free(&h);
    }
}

/* Review B, B9 (probe P5): a member's acks that hold something else make the
 * host resend its results and round_complete at most once per member in a
 * tick, like status requests (status_ticks 0 means every tick, not without
 * limit). */
static void test_bad_ack_rate(void)
{
    harness_t h;
    static uint8_t ack[GZ_SIGN_MAX_SMALL_MSG];
    uint8_t st[128];
    size_t alen = 0;
    h_init(&h, 1);
    CHECK(h_begin(&h, 1, 1, 0) == GZ_OK);
    while (h.nq) {
        if (h.q[0].from == 1 && h_kind_of(h.q[0].b, h.q[0].len) == GZ_SIGN_MSG_ACK) {
            if (!alen && h.q[0].len <= sizeof ack) { alen = h.q[0].len; memcpy(ack, h.q[0].b, alen); }
            h_drop_msg(&h, 0);
        } else h_deliver(&h, 0, 0);
    }
    CHECK(alen > 0);
    if (!alen) { h_free(&h); return; }
    ack[GZ_RMSG_HEADER + 34 + 2] ^= 1;                                   /* another held digest, signed by the member */
    w_resign(ack, alen, 1);
    size_t s0 = h.n_sent;
    uint64_t dups = h.p[0].e->counters[GZ_SIGN_COUNT_DUPLICATES];
    for (int i = 0; i < 100; i++) CHECK(h_inject(&h, 1, 0, ack, alen) == GZ_OK);
    CHECK(h.n_sent == s0 + 2 && h.p[0].e->counters[GZ_SIGN_COUNT_DUPLICATES] == dups + 99);   /* one result and one round_complete */
    h_inject(&h, 1, 0, st, make_status(st, h_newest(&h, 0)->id));       /* a status request in the same tick: the one limit */
    CHECK(h.n_sent == s0 + 2);
    while (h.nq) h_drop_msg(&h, 0);
    h_tick(&h, 0);
    s0 = h.n_sent;
    for (int i = 0; i < 100; i++) h_inject(&h, 1, 0, ack, alen);
    CHECK(h.n_sent == s0 + 2 && SET_IS(h_newest(&h, 0)->acked, 0));          /* the next tick: once more */
    h_free(&h);
}

/* Slice 1.5 P6e: gz_sign_partials_missing, the read-only query a host's node
 * in a test build uses to cancel a round right before it would combine. A
 * host round of two tiers, three members; member 2's partial signatures are
 * held back at each tier in turn. While held, the host's engine names exactly
 * one participant missing and says whether the tier is the last; a member's
 * engine, another scope, the nonce step and a finished round answer 0. */
/* E-SETS (SIGNING-64.md 7.1, 7.6, 8.1): the host's blamed set survives a start in both forms of
 * round_ended field 8. A round of 32 participants or fewer writes the pre-2b u32, byte for byte, and a start
 * reads it back. A blamed member outside the round (at or above its n_participants: here 4) fails the start
 * closed in either form (review A of #268, L-1): participant 4 in the u32, members 64 and 255 in the 32-byte
 * form; participant 3, the round's last, is read. Any other length, and a 32-byte form with no member at or
 * above 32 (never written), fail the start too. The 32-byte form read back as a set is test_pset's (the
 * engine holds 32 participants until Slice 2b's piece 2, whose E-64 reads it through a start). */
static const gz_rmsg_field_t ENDED_T[] = {{2, 1, GZ_RMSG_FIX, 32, 0, 0}, {4, 1, GZ_RMSG_FIX, 1, 0, 0}, {6, 1, GZ_RMSG_FIX, 2, 0, 0},
                                          {8, 0, GZ_RMSG_VAR, 0, 1, 64}, {10, 1, GZ_RMSG_FIX, 1, 0, 0}};

/* The host's newest round_ended of round `id`, parsed into g[5]; its index in *at. */
static int ended_rec(harness_t *h, const uint8_t id[32], size_t *at, gz_rmsg_got_t g[5])
{
    for (size_t k = h->p[0].n_recs; k-- > 0;) {
        h_rec_t *rec = &h->p[0].recs[k];
        if (rec->type == GZ_SIGN_REC_ROUND_ENDED && gz_rmsg_fields(rec->b, rec->len, ENDED_T, 5, g, NULL) == GZ_RMSG_OK &&
            memcmp(g[0].v, id, 32) == 0) { *at = k; return 1; }
    }
    return 0;
}

/* round_ended (outcome, reason, why taken from `old`) with field 8 replaced by `set` of `set_len` bytes. */
static void ended_with(harness_t *h, size_t at, const uint8_t *set, size_t set_len)
{
    gz_rmsg_got_t g[5];
    uint8_t out[256];
    gz_rmsg_wr_t w;
    h_rec_t *rec = &h->p[0].recs[at];
    CHECK(gz_rmsg_fields(rec->b, rec->len, ENDED_T, 5, g, NULL) == GZ_RMSG_OK);
    gz_rmsg_wr_init(&w, out, sizeof out);
    gz_rmsg_put(&w, 2, g[0].v, 32); gz_rmsg_put(&w, 4, g[1].v, 1); gz_rmsg_put(&w, 6, g[2].v, 2);
    gz_rmsg_put(&w, 8, set, set_len); gz_rmsg_put(&w, 10, g[4].v, 1);
    CHECK(gz_rmsg_wr_ok(&w));
    free(rec->b);
    rec->b = malloc(w.n); rec->len = w.n;
    if (!rec->b) abort();
    memcpy(rec->b, out, w.n);
}

static void test_sets_saved(void)
{
    harness_t h;
    uint8_t buf[512], id[32], set[GZ_PSET_BYTES], u32_2[4] = {0, 0, 0, 4}, bad[32];
    gz_rmsg_got_t g[5];
    const gz_sign_round_t *f;
    gz_pset_t want;
    size_t at = 0;
    h_init(&h, 3);
    h.max_attempts = 1;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_inject(&h, 2, 0, buf, make_abort(buf, id, 4, 2));                   /* reason 4 early: member 2 blamed */
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 1u << 2) && gz_pset_count(&f->blamed) == 1);
    /* saved in the pre-2b form: the u32 0x00000004, four bytes */
    if (!ended_rec(&h, id, &at, g)) { CHECK(0); h_free(&h); return; }
    CHECK(g[3].present && g[3].len == 4 && memcmp(g[3].v, u32_2, 4) == 0);
    /* a start reads it back as the same set */
    CHECK(h_restart(&h, 0) == GZ_OK);
    f = h_find(&h, 0, id);
    CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 1u << 2));
    CHECK(f && f->def.n_participants == 4);
    /* the round's last participant, 3, in the u32: read */
    {
        uint8_t u32_3[4] = {0, 0, 0, 8}, u32_4[4] = {0, 0, 0, 16};
        CHECK(ended_rec(&h, id, &at, g));
        ended_with(&h, at, u32_3, 4);
        CHECK(h_restart(&h, 0) == GZ_OK);
        f = h_find(&h, 0, id);
        CHECK(f && f->state == GZ_SIGN_ROUND_FAILED && SET_IS(f->blamed, 1u << 3));
        /* participant 4, one past the round: refused */
        ended_with(&h, at, u32_4, 4);
        CHECK(h_restart(&h, 0) == GZ_ERR_CORRUPT);
    }
    /* the 32-byte form: members 2, 64 and 255, outside a round of 4: refused */
    gz_pset_clear(&want);
    gz_pset_add(&want, 2); gz_pset_add(&want, 64); gz_pset_add(&want, 255);
    CHECK(gz_pset_put(&want, set) == GZ_PSET_BYTES);
    ended_with(&h, at, set, GZ_PSET_BYTES);
    CHECK(h_restart(&h, 0) == GZ_ERR_CORRUPT);
    /* refused: 5 bytes, 31 bytes, and 32 bytes with no member at or above 32 (fail closed, never guessed) */
    memset(bad, 0, sizeof bad);
    bad[0] = 4;
    ended_with(&h, at, bad, 5);
    CHECK(h_restart(&h, 0) == GZ_ERR_CORRUPT);
    ended_with(&h, at, bad, 31);
    CHECK(h_restart(&h, 0) == GZ_ERR_CORRUPT);
    ended_with(&h, at, bad, 32);
    CHECK(h_restart(&h, 0) == GZ_ERR_CORRUPT);
    /* and the pre-2b form again: started as before */
    ended_with(&h, at, u32_2, 4);
    CHECK(h_restart(&h, 0) == GZ_OK);
    f = h_find(&h, 0, id);
    CHECK(f && SET_IS(f->blamed, 1u << 2));
    h_free(&h);
}

static void test_partials_missing(void)
{
    harness_t h;
    gz_pset_t miss;
    int last = -1, stalls = 0, stalls_last = 0, stalls_early = 0;
    uint8_t other[32];
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    const gz_sign_round_t *r = h_newest(&h, 0);
    const uint8_t *scope = r->def.outer_digest;
    memcpy(other, scope, 32);
    other[0] ^= 1;
    /* the nonce step: no partial signature is awaited yet */
    CHECK(r->tier_state[r->tier] != GZ_SIGN_TIER_SIGNED && gz_sign_partials_missing(h.p[0].e, scope, &miss, &last) == 0);
    CHECK(gz_sign_partials_missing(NULL, scope, &miss, &last) == 0 && gz_sign_partials_missing(h.p[0].e, NULL, &miss, &last) == 0);
    for (size_t guard = 0; guard < 400000 && r->state == GZ_SIGN_ROUND_ACTIVE; guard++) {
        size_t i;
        for (i = 0; i < h.nq; i++)
            if (!(h.q[i].from == 2 && h_kind_of(h.q[i].b, h.q[i].len) == GZ_SIGN_MSG_PARTIALS)) break;
        if (i < h.nq) { h_deliver(&h, i, 0); continue; }
        if (!h.nq) break;
        /* only member 2's partial signatures are left: the host waits for them */
        stalls++;
        CHECK(gz_sign_partials_missing(h.p[0].e, scope, &miss, &last) == 1);
        CHECK(gz_pset_count(&miss) == 1 && SET_IS(miss, (uint32_t)1u << 2));
        CHECK(last == (r->tier + 1 == r->def.n_tiers));
        if (last) stalls_last++; else stalls_early++;
        CHECK(gz_sign_partials_missing(h.p[0].e, other, &miss, &last) == 0);
        CHECK(gz_sign_partials_missing(h.p[1].e, scope, &miss, &last) == 0);   /* a member's engine */
        CHECK(gz_sign_partials_missing(h.p[2].e, scope, &miss, &last) == 0);
        h_deliver(&h, 0, 0);
    }
    CHECK(stalls_last == 1 && stalls_early >= 1 && stalls == stalls_last + stalls_early);
    h_flush(&h, 100000);
    CHECK(r->state == GZ_SIGN_ROUND_DONE || r->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(gz_sign_partials_missing(h.p[0].e, scope, &miss, &last) == 0);   /* finished: nothing is awaited */
    h_free(&h);

    /* A round cancelled while it waits for the last partial signatures (what the node's test hook
     * does): it is no longer collecting, though its tier stays signed out. */
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    r = h_newest(&h, 0);
    scope = r->def.outer_digest;
    for (size_t guard = 0; guard < 400000; guard++) {
        size_t i;
        for (i = 0; i < h.nq; i++)
            if (!(h.q[i].from == 2 && h_kind_of(h.q[i].b, h.q[i].len) == GZ_SIGN_MSG_PARTIALS)) break;
        if (i >= h.nq) break;
        h_deliver(&h, i, 0);
    }
    CHECK(h.nq > 0 && gz_sign_partials_missing(h.p[0].e, scope, &miss, &last) == 1 && last == 1);
    {
        gz_action_list_t l;
        gz_action_list_init(&l, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_cancel(h.p[0].e, scope, &l) == GZ_OK);
    }
    CHECK(r->state != GZ_SIGN_ROUND_ACTIVE && r->tier_state[r->tier] == GZ_SIGN_TIER_SIGNED);
    CHECK(gz_sign_partials_missing(h.p[0].e, scope, &miss, &last) == 0);
    h_free(&h);
}

/* The host's round_abort to a member whose partial signatures are out (#123's S9; signing-round.md
 * section 7, messages.md 7.9; review A of #133, L1, L2 and L4). In Signed, and holding the last tier's
 * result before round_complete: Unfinished with why host abort, never Aborted, no abort sent back, and
 * exactly one Retry to its lobby. Not the host's (another key's signature, or the host's on another
 * link): nothing. Again, once Unfinished: nothing more. Not saved: after a restart the round is Signed
 * again. */
static void test_host_abort_after_partials(void)
{
    for (int held = 0; held < 2; held++) {
        harness_t h;
        uint8_t id[32], ab[512];
        size_t len;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        if (!held) {
            flush_until(&h, 1, GZ_SIGN_MSG_PARTIALS, 1);
        } else {
            for (int guard = 0; h.nq && guard < 100000; guard++) {
                const gz_sign_round_t *m = h_newest(&h, 1);
                if (m && m->state == GZ_SIGN_ROUND_ACTIVE && m->tier_state[m->tier] == GZ_SIGN_TIER_DONE) break;
                if (m && m->state != GZ_SIGN_ROUND_ACTIVE) break;
                h_deliver(&h, 0, 0);
            }
        }
        const gz_sign_round_t *m = h_newest(&h, 1);
        CHECK(m && m->state == GZ_SIGN_ROUND_ACTIVE && m->ever_partial &&
              m->tier_state[m->tier] == (held ? GZ_SIGN_TIER_DONE : GZ_SIGN_TIER_SIGNED));
        if (!m) { h_free(&h); continue; }
        memcpy(id, m->id, 32);
        size_t aborts = h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT), o0 = h.builder.m_n_outcomes[1];
        /* signed by member 2, not the host: nothing */
        len = make_abort(ab, id, 4, 2);
        h_inject(&h, 0, 1, ab, len);
        CHECK(h_find(&h, 1, id)->state == GZ_SIGN_ROUND_ACTIVE && h.builder.m_n_outcomes[1] == o0);
        /* the host's, but on member 2's link: nothing */
        len = make_abort(ab, id, 4, 0);
        h_inject(&h, 2, 1, ab, len);
        CHECK(h_find(&h, 1, id)->state == GZ_SIGN_ROUND_ACTIVE && h.builder.m_n_outcomes[1] == o0);
        /* the host's, on its link: Unfinished, why host abort, nothing sent back, one Retry */
        h_inject(&h, 0, 1, ab, len);
        m = h_find(&h, 1, id);
        CHECK(m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == GZ_SIGN_WHY_HOST_ABORT);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == aborts);
        CHECK(h.builder.m_n_outcomes[1] == o0 + 1 && o0 < 8 && h.builder.m_outcomes[1][o0] == GZ_SIGN_OUTCOME_RETRY &&
              h.builder.m_released[1][o0] == 1);
        for (int i = 0; i < m->def.n_items; i++) CHECK(m->secnonce_serial[i] == 0);
        /* again: nothing more */
        h_inject(&h, 0, 1, ab, len);
        m = h_find(&h, 1, id);
        CHECK(m->state == GZ_SIGN_ROUND_UNFINISHED && m->why == GZ_SIGN_WHY_HOST_ABORT && h.builder.m_n_outcomes[1] == o0 + 1 &&
              h_count_kind(&h, 1, GZ_SIGN_MSG_ABORT) == aborts);
        /* not saved: a restart finds it Signed (or holding its result) again, as before the abort */
        if (!held) {
            CHECK(h_restart(&h, 1) == GZ_OK);
            m = h_find(&h, 1, id);
            CHECK(m && m->state == GZ_SIGN_ROUND_ACTIVE && m->tier_state[m->tier] == GZ_SIGN_TIER_SIGNED);
        }
        h_free(&h);
    }
}

/* Re-reviews of #137, round 4 (review B's Blocker; safety-rule.md C7, "No attempt after an abandonment"): once
 * an attempt of a lobby in which member 2 released partial signatures is Abandoned, member 2 takes part in no
 * further attempt of the lobby. Attempt 2, whose funding spends an input of attempt 1's (H11 holds), is refused
 * with reason 129: (0) at its proposal, before any nonce, attempt 1 Abandoned and held; (1) the same, attempt 1
 * left memory (its exposure entry alone); (2) attempt 1 Abandoned after attempt 2's proposal was taken: refused
 * before its first partial signature. Once attempt 1 is Dead the rule lapses (modes 0 and 1): attempt 3 is
 * taken. Before, attempt 2 was signed and could be acked on attempt 1's outpoint and judged by its ack. */
static void test_no_attempt_after_abandoned(void)
{
    for (int mode = 0; mode < 3; mode++) {
        harness_t h;
        uint8_t id[32], id2[32], ab[512];
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        while (h.nq) {     /* member 2 signs and never hears the result; the host then gives attempt 1 up */
            uint8_t k = h_kind_of(h.q[0].b, h.q[0].len);
            if (h.q[0].to == 2 && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE)) h_drop_msg(&h, 0);
            else h_deliver(&h, 0, 0);
        }
        h_inject(&h, 0, 2, ab, make_abort(ab, id, 4, 0));
        while (h.nq) h_drop_msg(&h, 0);
        gz_sign_round_t *o = (gz_sign_round_t *)h_find(&h, 2, id);
        CHECK(o && o->ever_partial && o->state == GZ_SIGN_ROUND_UNFINISHED);
        if (!o) { h_free(&h); continue; }
        if (mode < 2) {
            h.p[2].e->cfg.unfinished_ticks = 2;
            for (int k = 0; k < 20 && o->state != GZ_SIGN_ROUND_ABANDONED; k++) { h_tick(&h, 2); while (h.nq) h_drop_msg(&h, 0); }
            CHECK(o->state == GZ_SIGN_ROUND_ABANDONED && gz_sign_lobby_abandoned(h.p[2].e, o->def.outer_digest));
        }
        if (mode == 1) {   /* the round leaves memory as an eviction leaves it: its exposure entry alone */
            size_t i, n = h.p[2].e->n_exposures;
            for (i = 0; i < n; i++)
                if (!memcmp(h.p[2].e->exposed[i].round_id, id, 32)) break;
            CHECK(i < n);
            if (i < n) {
                h.p[2].e->exposed[i].state = o->state;
                memset(o, 0, sizeof *o);
                o = NULL;
                CHECK(h_find(&h, 2, id) == NULL);
            }
        }
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES), partials = h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);                                  /* attempt 2: spends attempt 1's input 0 */
        const gz_sign_round_t *nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id, 32) != 0);
        if (!nx) { h_free(&h); continue; }
        memcpy(id2, nx->id, 32);
        long k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0) h_deliver(&h, (size_t)k, 0);
        if (mode < 2) {
            CHECK(sent_abort_for(&h, 2, id2) == 129 && h_find(&h, 2, id2) == NULL);   /* refused, reason 129 */
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);                /* no nonce for it */
        } else {
            CHECK(sent_abort_for(&h, 2, id2) < 0 && h_find(&h, 2, id2) != NULL);     /* taken: attempt 1 Unfinished */
            o->state = GZ_SIGN_ROUND_ABANDONED;                                       /* its unfinished deadline passes */
            while (h.nq && q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
            k = q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES);
            CHECK(k >= 0);
            if (k >= 0) h_deliver(&h, (size_t)k, 0);
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == partials && sent_abort_for(&h, 2, id2) == 129);
            h_free(&h);
            continue;
        }
        /* the host hears the refusal and settles attempt 2 before it begins another (no retry of its own) */
        h.p[0].e->cfg.retry = NULL;
        h_flush(&h, 100000);
        h_ticks(&h, 12);
        CHECK(h_newest(&h, 0)->state != GZ_SIGN_ROUND_DONE && h_find(&h, 2, id2) == NULL);
        {   /* attempt 1 Dead (an input of its funding spent elsewhere and buried): the rule lapses */
            static gz_action_t s[8];
            static uint8_t sb[4096];
            gz_action_list_t l;
            gz_action_list_init(&l, s, 8, sb, sizeof sb);
            CHECK(gz_sign_resolve(h.p[2].e, id, GZ_SIGN_END_DEAD, &l) == GZ_OK);
            h_apply(&h, 2, &l);
            while (h.nq) h_drop_msg(&h, 0);
            CHECK(!gz_sign_lobby_abandoned(h.p[2].e, h_newest(&h, 0)->def.outer_digest));
        }
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);                                  /* attempt 3 */
        nx = h_newest(&h, 0);
        CHECK(nx && memcmp(nx->id, id2, 32) != 0);
        if (nx) {
            memcpy(id2, nx->id, 32);
            k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
            CHECK(k >= 0);
            if (k >= 0) h_deliver(&h, (size_t)k, 0);
            CHECK(sent_abort_for(&h, 2, id2) < 0 && h_find(&h, 2, id2) != NULL);     /* taken */
        }
        h_free(&h);
    }
}

static int g_may_take = 1, g_may_take_calls;
static int may_take_hook(void *ctx, const gz_sign_round_t *r)
{
    (void)ctx;
    (void)r;
    g_may_take_calls++;
    return g_may_take;
}

/* Re-reviews of #137, round 4, ruling 2: the watch budget's place (the may_take hook). A member refuses a
 * creation round with reason 129 when the hook says no: (0) at its proposal, before any nonce; (1) between the
 * proposal and its first partial signature, before any partial signature. Never refused for room at the ack. */
static void test_watch_budget_place(void)
{
    for (int mode = 0; mode < 2; mode++) {
        harness_t h;
        uint8_t id[32];
        h_init(&h, 3);
        h.p[2].e->cfg.may_take = may_take_hook;
        g_may_take = mode ? 1 : 0;
        g_may_take_calls = 0;
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        memcpy(id, h_newest(&h, 0)->id, 32);
        size_t nonces = h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES);
        long k = q_find(&h, 0, 2, GZ_SIGN_MSG_PROPOSE);
        CHECK(k >= 0);
        if (k >= 0) h_deliver(&h, (size_t)k, 0);
        CHECK(g_may_take_calls == 1);
        if (!mode) {
            CHECK(sent_abort_for(&h, 2, id) == 129 && h_find(&h, 2, id) == NULL &&
                  h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == nonces);
            {   /* review A of #137, round 5, L6: the host takes reason 129 as no refusal of its terms: member 2 is silent
                 * for this attempt (local-api.md 15.3), the attempt ends and member 2 sits out the next, counted with the
                 * silent, never with the faults */
                uint64_t silent = h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_SILENT], fault = h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_FAULT];
                long a = q_find(&h, 2, 0, GZ_SIGN_MSG_ABORT);
                CHECK(a >= 0);
                if (a >= 0) h_deliver(&h, (size_t)a, 0);
                const gz_sign_round_t *hr = h_find(&h, 0, id);
                CHECK(hr && hr->state == GZ_SIGN_ROUND_FAILED && hr->why == GZ_SIGN_WHY_MEMBER_ABORT && SET_IS(hr->blamed, (1u << 2)) &&
                      hr->abort_from == 2 && hr->abort_reason == 129);
                CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_SILENT] == silent + 1 && h.p[0].e->counters[GZ_SIGN_COUNT_BLAME_FAULT] == fault);
            }
        } else {
            CHECK(sent_abort_for(&h, 2, id) < 0 && h_find(&h, 2, id) != NULL);
            g_may_take = 0;                                                         /* no place left since */
            while (h.nq && q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES) < 0) h_deliver(&h, 0, 0);
            k = q_find(&h, 0, 2, GZ_SIGN_MSG_ALL_NONCES);
            CHECK(k >= 0);
            if (k >= 0) h_deliver(&h, (size_t)k, 0);
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0 && h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
            CHECK(sent_abort_for(&h, 2, id) == 129 && g_may_take_calls == 2);
        }
        h.p[2].e->cfg.may_take = NULL;
        h_free(&h);
    }
}

/* Re-review A of #137, round 4, L4: field 12 of a member's round_completed (its ack's leaf depth) is what a start
 * reads back, value for value: a depth written in its place is the depth loaded; 32 or more (no leaf is that
 * deep) is refused, the start fails. */
static void test_ack_depth_field(void)
{
    harness_t h;
    uint8_t id[32];
    long at = -1;
    h_init(&h, 3);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    memcpy(id, h_newest(&h, 0)->id, 32);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_find(&h, 2, id);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && r->has_ack_depth);
    for (size_t i = 0; i < h.p[2].n_recs; i++)
        if (h.p[2].recs[i].type == GZ_SIGN_REC_ROUND_COMPLETED && h.p[2].recs[i].len > 37 && h.p[2].recs[i].b[0] == 2 &&
            h.p[2].recs[i].b[1] == 32 && !memcmp(h.p[2].recs[i].b + 2, id, 32)) at = (long)i;
    CHECK(at >= 0);
    if (at >= 0) {
        uint8_t *f12 = h.p[2].recs[at].b + h.p[2].recs[at].len - 3;   /* the record's last field: 12, length 1, the depth */
        uint8_t was = f12[2];
        CHECK(f12[0] == 12 && f12[1] == 1);
        f12[2] = 7;
        CHECK(h_restart(&h, 2) == GZ_OK);
        r = h_find(&h, 2, id);
        CHECK(r && r->has_ack_depth && r->ack_depth == 7);                 /* the saved depth, not a default */
        f12[2] = 31;
        CHECK(h_restart(&h, 2) == GZ_OK && (r = h_find(&h, 2, id)) != NULL && r->ack_depth == 31);
        f12[2] = 32;
        CHECK(h_restart(&h, 2) != GZ_OK);                                  /* refused */
        f12[2] = was;
        CHECK(h_restart(&h, 2) == GZ_OK && (r = h_find(&h, 2, id)) != NULL && r->ack_depth == was);
    }
    h_free(&h);
}

/* DG-2 (X5): every why is its own registry row (700 + the value, 701 to 729
 * when the range was made; main's D2_ORDER and D2_NOT_HELD took the next free
 * numbers, 730 and 731: register row 474; main's SIGNER, the signer port's
 * refusal, 732; B9b's OPENING, 733, reason 131), in the Round area; the reasons the registry gives are exactly
 * the messages.md 7.9 table gz_sign_reason held by hand before (kept here,
 * independently; SIGNER's 1 from main's table). */
static void test_reason_registry(void)
{
    static const uint16_t BEFORE[] = {0, 1, 1, 2, 5, 3, 6, 5, 5, 3, 4, 4, 5, 5, 5, 4, 4, 5, 6, 12, 9, 11, 0, 0, 4, 4, 4, 6, 129, 12,
                                      5, 5, 1, 131};
    CHECK(sizeof BEFORE / sizeof BEFORE[0] == (size_t)GZ_SIGN_WHY_OPENING + 1);
    CHECK(gz_rule_of_why(GZ_SIGN_WHY_D2_ORDER) == GZ_RULE_SIGNING_D2_ORDER && GZ_RULE_SIGNING_D2_ORDER == 730);
    CHECK(gz_rule_of_why(GZ_SIGN_WHY_D2_NOT_HELD) == GZ_RULE_SIGNING_D2_NOT_HELD && GZ_RULE_SIGNING_D2_NOT_HELD == 731);
    CHECK(gz_rule_of_why(GZ_SIGN_WHY_SIGNER) == GZ_RULE_SIGNING_SIGNER && GZ_RULE_SIGNING_SIGNER == 732);
    CHECK(gz_rule_of_why(GZ_SIGN_WHY_OPENING) == GZ_RULE_SIGNING_OPENING && GZ_RULE_SIGNING_OPENING == 733);
    for (unsigned w = 1; w <= (unsigned)GZ_SIGN_WHY_OPENING; w++) {
        uint16_t r = gz_rule_of_why((uint8_t)w);
        CHECK(r == 700u + w && gz_rule_known(r) && gz_rule_area(r) == 0x0002u); /* GZ_AREA_ROUND, node.h */
        if (w != GZ_SIGN_WHY_BUILD) CHECK(gz_sign_reason((uint8_t)w, 0) == BEFORE[w] && gz_rule_wire_reason(r) == BEFORE[w]);
    }
    CHECK(gz_sign_reason(GZ_SIGN_WHY_BUILD, 9) == 9 && gz_sign_reason(GZ_SIGN_WHY_BUILD, 0) == 1);
    CHECK(gz_sign_reason(GZ_SIGN_WHY_NONE, 0) == 0 && gz_sign_reason(200, 0) == 0);
    /* the gates' registered counts are their rows: 2 before nonces, 10 before partial signatures (319 and 320,
     * main's close and design-2 reserve checks, rev211m-b M2) */
    CHECK(gz_rule_gate_registered(GZ_RULE_SAFETY_GATE_NONCE, 0) == 2 && gz_rule_gate_registered(GZ_RULE_SAFETY_GATE_PARTIAL, 0) == 10);
    CHECK(GZ_RULE_SAFETY_GP_CLOSE_CHECKS == 319 && GZ_RULE_SAFETY_GP_D2_RESERVE == 320 &&
          gz_rule_gate(GZ_RULE_SAFETY_GP_CLOSE_CHECKS) == GZ_RULE_SAFETY_GATE_PARTIAL &&
          gz_rule_gate(GZ_RULE_SAFETY_GP_D2_RESERVE) == GZ_RULE_SAFETY_GATE_PARTIAL);
    CHECK(gz_rule_gate(GZ_RULE_SIGNING_RELEASE_NONCES) == GZ_RULE_SAFETY_GATE_NONCE &&
          gz_rule_gate(GZ_RULE_SIGNING_RELEASE_PARTIALS) == GZ_RULE_SAFETY_GATE_PARTIAL &&
          gz_rule_gate(GZ_RULE_SIGNING_RESEND_SAVED) == 0);
}

/* ---- G1: design 2's payouts in the creation tier (DESIGN-2-BUILD.md 4.1; signing-round.md 5) ---- */

/* Each party's first exposure save and first partial signatures, in the order the harness saw them. */
static uint64_t g1_seq, g1_expo[H_MAX], g1_psig[H_MAX], g1_resv[H_MAX];
#define G1_REC_RESERVED 0x7f00001cu        /* the test world's stand-in for the node's channel_index record */
static void g1_watch(harness_t *h, uint32_t g, const gz_action_t *a)
{
    (void)h;
    g1_seq++;
    if (g >= H_MAX) return;
    if (a->kind == GZ_ACTION_SAVE)
        for (size_t r = 0; r < a->u.save.n_records; r++) {
            if (a->u.save.records[r].type == GZ_SIGN_REC_EXPOSURE && !g1_expo[g]) g1_expo[g] = g1_seq;
            if (a->u.save.records[r].type == G1_REC_RESERVED && !g1_resv[g]) g1_resv[g] = g1_seq;
        }
    if (a->kind == GZ_ACTION_SEND && a->u.send.kind == GZ_SIGN_MSG_PARTIALS && !g1_psig[g]) g1_psig[g] = g1_seq;
}

/* The exposure record party g saved (fields 10 and 12), or 0. */
static int g1_exposure(const harness_t *h, uint32_t g, const uint8_t **digest, const uint8_t **items, size_t *n_items)
{
    static const gz_rmsg_field_t T[] = {{2, 1, GZ_RMSG_FIX, 32, 0, 0}, {4, 1, GZ_RMSG_FIX, 1, 0, 0}, {6, 1, GZ_RMSG_FIX, 36, 0, 0},
                                        {8, 1, GZ_RMSG_VAR, 0, 60, GZ_SIGN_MAX_FUNDING_TX}, {10, 1, GZ_RMSG_FIX, 32, 0, 0},
                                        {12, 1, GZ_RMSG_LIST, 72, 1, GZ_SIGN_MAX_OWN_ITEMS}, {14, 1, GZ_RMSG_FIX, 8, 0, 0},
                                        {16, 1, GZ_RMSG_VAR, 0, GZ_RMSG_HEADER, GZ_SIGN_MAX_LIST68_MSG}};
    gz_rmsg_got_t got[8];
    int found = 0;
    for (size_t i = 0; i < h->p[g].n_recs; i++) {
        if (h->p[g].recs[i].type != GZ_SIGN_REC_EXPOSURE) continue;
        if (gz_rmsg_fields(h->p[g].recs[i].b, h->p[g].recs[i].len, T, 8, got, NULL) != GZ_RMSG_OK) return 0;
        *digest = got[4].v; *items = got[5].v; *n_items = got[5].len / 72;
        found++;
    }
    return found == 1;
}

static size_t g2_count(const harness_t *h, uint32_t g, uint32_t type, uint64_t *batch);

/* reserve (R3): party g journals a stand-in reservation naming itself; refuses when bit g of
 * g1_refuse is set, fails (an error) when bit g of g1_error is. */
static uint32_t g1_refuse, g1_error;
static uint8_t g1_resv_bytes[H_MAX][4];
static gz_record_t g1_resv_rec[H_MAX];
static int g1_reserve(w_builder_t *b, uint32_t g, const gz_sign_round_t *r, gz_action_list_t *out)
{
    gz_action_t a;
    (void)b;
    (void)r;
    if (g >= H_MAX) return -1;
    if (g1_error >> g & 1u) return -1;
    if (g1_refuse >> g & 1u) return 0;
    g1_resv_bytes[g][3] = (uint8_t)g;
    g1_resv_rec[g].type = G1_REC_RESERVED; g1_resv_rec[g].bytes.data = g1_resv_bytes[g]; g1_resv_rec[g].bytes.len = 4;
    memset(&a, 0, sizeof a);
    a.kind = GZ_ACTION_SAVE; a.u.save.records = &g1_resv_rec[g]; a.u.save.n_records = 1;
    return gz_action_list_add(out, &a) == GZ_OK ? 1 : -1;
}

/* Is member m (from 0) among payout py's? */
static int g1_pays(const gz_payout_t *py, uint32_t m) { return m >= py->first && m < (uint32_t)py->first + py->count; }

/* A design-2 round of four members: every party signs the tree and, in the same tier, the payouts it is
 * a signer of, each with its own nonce and partial signature; the exposure record, saved before the
 * member's first partial signature leaves, lists exactly those payouts with their sighashes, and its tree
 * digest is the member check's (gz_tree_d2_digest, C7); every payout's final signature verifies. */
static void test_g1_payouts_signed(void)
{
    harness_t h;
    uint8_t id[32], d2[32], txid[32], sh[32], scripts[GZ_SIGN_MAX_PARTICIPANTS][34];
    size_t len;
    const uint32_t members = 4;
    d2w_init(&h, members);
    memset(g1_expo, 0, sizeof g1_expo); memset(g1_psig, 0, sizeof g1_psig); memset(g1_resv, 0, sizeof g1_resv); g1_seq = 0;
    g1_refuse = g1_error = 0;
    h.builder.reserve_hook = g1_reserve;
    h.watch = g1_watch;
    CHECK(h_begin(&h, 1, members, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr != NULL);
    if (!hr) { h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE);
    if (!hr) { h_free(&h); return; }
    const gz_tree_t *t = &D2W->tree;
    const gz_payouts_t *ps = &D2W->pay;
    /* T1-4 under design 2: the 7 nodes and 19 payouts (1 distribution, 10 tree (4 of them the
     * kickoff payouts, B0-1), 4 channel, 4 spare) */
    CHECK(hr->def.n_items == t->n_nodes + ps->n && ps->n == 19 && ps->p[0].kind == GZ_PAYOUT_DISTRIBUTION);
    for (uint32_t m = 0; m < members; m++) d2w_script(m, scripts[m]);
    for (uint16_t j = 0; j < ps->n; j++) {
        const gz_sign_item_t *it = &hr->def.items[t->n_nodes + j];
        /* every payout: the host and exactly its members sign it, and its final signature spends the shared output */
        CHECK(it->n_signers == 1u + ps->p[j].count && it->signers[0] == 0 && it->signers[1] == 1u + ps->p[j].first);
        CHECK(gz_payout_tx(ps, &ps->p[j], (const uint8_t (*)[34])scripts, D2W->buf, sizeof D2W->buf, &len, txid, sh) == GZ_PAYOUT_OK);
        CHECK(len == it->tx_len && memcmp(D2W->buf, gz_sign_item_tx(&hr->def, (uint16_t)(t->n_nodes + j)), len) == 0 && memcmp(hr->digest[t->n_nodes + j], sh, 32) == 0);
        secp256k1_xonly_pubkey xk;
        CHECK(hr->have_final[t->n_nodes + j] && secp256k1_xonly_pubkey_parse(w_ctx(), &xk, it->spent_script + 2) &&
              secp256k1_schnorrsig_verify(w_ctx(), hr->final_sig[t->n_nodes + j], sh, 32, &xk));
        uint8_t bad[64];
        memcpy(bad, hr->final_sig[t->n_nodes + j], 64); bad[63] ^= 1;
        CHECK(!secp256k1_schnorrsig_verify(w_ctx(), bad, sh, 32, &xk));          /* the control */
    }
    /* the member check's C7 digest is the engine's */
    CHECK(gz_tree_d2_digest(t, ps, (const uint8_t (*)[34])scripts, hr->def.chain, hr->def.funding_txid, hr->def.funding_vout,
                            hr->def.funding_amount, hr->def.participants, hr->def.n_participants, D2W->buf, sizeof D2W->buf, d2));
    CHECK(memcmp(d2, hr->def.tree_digest, 32) == 0);
    /* the round identifier rebuilt by the rules (gz_tree_d2_round_id, the signer's tree hold) is the engine's */
    {
        gz_rmsg_propose_t pm;
        uint8_t rid[32];
        uint16_t kind = 0;
        const uint8_t *sc = NULL, *recs = NULL;
        size_t rlen = 0;
        memset(&pm, 0, sizeof pm);
        CHECK(gz_rmsg_open(hr->proposal, hr->proposal_len, &kind, &sc, &recs, &rlen) == GZ_RMSG_OK &&
              gz_rmsg_propose_decode(recs, rlen, &pm) == GZ_RMSG_OK && pm.host_random && pm.round_id);
        if (pm.host_random && pm.round_id) {
            CHECK(gz_tree_d2_round_id(t, ps, (const uint8_t (*)[34])scripts, hr->def.chain, hr->def.host_key,
                                      hr->def.outer_digest, hr->def.terms_digest, hr->def.funding_txid, hr->def.funding_vout,
                                      hr->def.funding_amount, hr->def.participants, hr->def.n_participants,
                                      pm.host_random, D2W->buf, sizeof D2W->buf, rid));
            CHECK(memcmp(rid, id, 32) == 0 && memcmp(pm.round_id, id, 32) == 0);
            rid[0] ^= 1;
            CHECK(memcmp(rid, id, 32) != 0);                                     /* the control */
        }
    }
    for (uint32_t g = 1; g <= members; g++) {
        const gz_sign_round_t *r = h_find(&h, g, id);
        const uint8_t *digest = NULL, *items = NULL;
        size_t n_items = 0, want = 0, want_payouts = 0, got_payouts = 0;
        uint32_t m = g - 1;
        CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
        CHECK(g1_exposure(&h, g, &digest, &items, &n_items));
        if (!r || !items) continue;
        CHECK(memcmp(digest, d2, 32) == 0);
        /* saved before the first partial signature left */
        CHECK(g1_expo[g] && g1_psig[g] && g1_expo[g] < g1_psig[g]);
        /* R3: the channel's index reserved once, before the exposure save and the first partial signature */
        CHECK(h.builder.reserve_calls[g] == 1 && g2_count(&h, g, G1_REC_RESERVED, NULL) == 1);
        CHECK(g1_resv[g] && g1_resv[g] < g1_expo[g] && g1_resv[g] < g1_psig[g]);
        for (uint16_t i = 0; i < t->n_nodes; i++) want += (size_t)(m >= t->node[i].first && m < (uint32_t)t->node[i].first + t->node[i].count);
        for (uint16_t j = 0; j < ps->n; j++) want_payouts += (size_t)g1_pays(&ps->p[j], m);
        want += want_payouts;
        CHECK(n_items == want);
        /* the payouts it signs: its distribution share, its tree payouts, its channel and spare; none of another's */
        int dist = 0, chan = 0, spare = 0, tree = 0;
        for (size_t k = 0; k < n_items; k++) {
            const uint8_t *e = items + 72 * k;
            uint32_t idx = (uint32_t)e[0] << 24 | (uint32_t)e[1] << 16 | (uint32_t)e[2] << 8 | e[3];
            CHECK(idx < r->def.n_items && memcmp(e + 40, r->digest[idx], 32) == 0);
            if (idx < t->n_nodes) continue;
            const gz_payout_t *py = &ps->p[idx - t->n_nodes];
            got_payouts++;
            CHECK(g1_pays(py, m));
            CHECK(memcmp(e + 4, py->spent_txid, 32) == 0 && ((uint32_t)e[36] << 24 | (uint32_t)e[37] << 16 | (uint32_t)e[38] << 8 | e[39]) == py->spent_vout);
            dist += py->kind == GZ_PAYOUT_DISTRIBUTION; chan += py->kind == GZ_PAYOUT_CHANNEL;
            spare += py->kind == GZ_PAYOUT_SPARE; tree += py->kind == GZ_PAYOUT_TREE;
            if (py->kind == GZ_PAYOUT_CHANNEL || py->kind == GZ_PAYOUT_SPARE) CHECK(py->first == m && py->count == 1);
        }
        CHECK(got_payouts == want_payouts && dist == 1 && chan == 1 && spare == 1 && tree == (int)want_payouts - 3 && tree >= 1);
        /* one nonce and one partial signature per payout it signs: the round holds its own for each */
        for (uint16_t j = 0; j < ps->n; j++) {
            int pos = -1;
            const gz_sign_item_t *it = &r->def.items[t->n_nodes + j];
            for (int s = 0; s < it->n_signers; s++) if (it->signers[s] == g) pos = s;
            CHECK((pos >= 0) == g1_pays(&ps->p[j], m));
            if (pos >= 0) CHECK((hr->slot_have[hr->first_slot[t->n_nodes + j] + pos] & GZ_SIGN_SLOT_PSIG) && (hr->slot_have[hr->first_slot[t->n_nodes + j] + pos] & GZ_SIGN_SLOT_NONCE));
        }
    }
    CHECK(h.builder.reserve_calls[0] == 0 && g2_count(&h, 0, G1_REC_RESERVED, NULL) == 0);   /* the host reserves nothing here */
    CHECK(h.errors == 0);
    h_free(&h);
}

/* R3 (d2-open.md 3.2, 4.1): member 2's reservation refused (mode 0), or failing (mode 1), or no reserve
 * hook at all (mode 2): member 2 sends no partial signature and saves no exposure record, and the round
 * is never done at the host, so nothing is released or funded; the other members' reservations stand.
 * The control (mode 3): every reservation made, the round is done. */
static void test_g1_reserve_refused(void)
{
    for (int mode = 0; mode < 4; mode++) {
        harness_t h;
        uint8_t id[32];
        d2w_init(&h, 4);
        memset(g1_expo, 0, sizeof g1_expo); memset(g1_psig, 0, sizeof g1_psig); memset(g1_resv, 0, sizeof g1_resv); g1_seq = 0;
        g1_refuse = mode == 0 ? 1u << 2 : 0; g1_error = mode == 1 ? 1u << 2 : 0;
        h.builder.reserve_hook = g1_reserve;
        h.watch = g1_watch;
        if (mode == 2) h.p[2].e->cfg.reserve = NULL;   /* a node with no reserve hook */
        CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
        const gz_sign_round_t *hr = h_newest(&h, 0);
        CHECK(hr != NULL);
        if (!hr) { h_free(&h); continue; }
        memcpy(id, hr->id, 32);
        h_flush(&h, 100000);
        h_host_settle(&h);
        const gz_sign_round_t *done = h_find(&h, 0, id), *r2 = h_find(&h, 2, id);
        if (mode == 3) {
            CHECK(done && done->state == GZ_SIGN_ROUND_DONE && r2 && r2->state == GZ_SIGN_ROUND_COMPLETE);
            CHECK(g2_count(&h, 2, G1_REC_RESERVED, NULL) == 1 && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) >= 1);
        } else {
            CHECK(!done || done->state != GZ_SIGN_ROUND_DONE);
            /* a later attempt may finish without member 2 (the host's retry drops whom it blames), never with it */
            const gz_sign_round_t *last = h_newest(&h, 0);
            CHECK(last && memcmp(last->id, id, 32) != 0);
            if (last && last->state == GZ_SIGN_ROUND_DONE) CHECK(last->def.n_participants == 4);
            if (done && done->state == GZ_SIGN_ROUND_FAILED) CHECK(SET_IS(done->blamed, 1u << 2));   /* member 2 alone blamed */
            CHECK(g2_count(&h, 2, G1_REC_RESERVED, NULL) == 0 && g2_count(&h, 2, GZ_SIGN_REC_EXPOSURE, NULL) == 0);
            CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0 && h_count_kind(&h, 2, GZ_SIGN_MSG_ACK) == 0);
            CHECK(!r2 || r2->state != GZ_SIGN_ROUND_COMPLETE);
            if (mode == 0) CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_ABORT) >= 1);
        }
        /* the others reserve once per attempt they reach R3 in (a retry is a new round), never more */
        for (uint32_t g = 1; g <= 4; g++)
            if (g != 2) CHECK(g2_count(&h, g, G1_REC_RESERVED, NULL) == h.builder.reserve_calls[g] && h.builder.reserve_calls[g] >= 1);
        CHECK(h.errors == (mode == 1 ? 1u : 0u));                          /* mode 1: member 2's engine reports the hook's error */
        h_free(&h);
    }
}

/* A host whose definition asks member 1 for one more payout (a second spend of its channel output,
 * paying another script) is refused by every member before any nonce: no exposure record, no partial
 * signature. Switched off (each member's own definition carries the extra item, as if it signed what the
 * host sends), the round completes and member 1 signs the extra payout: the refusal is the member's own
 * rebuild. And the control: with no payouts in anyone's definition, the round signs the tree alone. */
static void test_g1_one_more_refused(void)
{
    for (int mode = 0; mode < 3; mode++) {
        harness_t h;
        uint8_t id[32];
        d2w_init(&h, 3);
        D2W->extra = mode == 0;
        D2W->extra_members = mode == 1;
        D2W->no_payouts = mode == 2;
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        const gz_sign_round_t *hr = h_newest(&h, 0);
        CHECK(hr != NULL);
        if (!hr) { h_free(&h); continue; }
        memcpy(id, hr->id, 32);
        size_t host_items = hr->def.n_items, rules_items = D2W->tree.n_nodes + D2W->pay.n;   /* before any retry rebuilds */
        h_flush(&h, 100000);
        h_host_settle(&h);
        if (mode == 0) {
            CHECK(host_items == rules_items + 1u);
            for (uint32_t g = 1; g <= 3; g++) {
                const gz_sign_round_t *r = h_find(&h, g, id);
                CHECK(r == NULL || r->state != GZ_SIGN_ROUND_COMPLETE);
                CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_NONCES) == 0 && h_count_kind(&h, g, GZ_SIGN_MSG_PARTIALS) == 0);
                CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_ABORT) >= 1);
                for (size_t i = 0; i < h.p[g].n_recs; i++) CHECK(h.p[g].recs[i].type != GZ_SIGN_REC_EXPOSURE);
            }
            const gz_sign_round_t *after = h_find(&h, 0, id);
            CHECK(!after || after->state != GZ_SIGN_ROUND_DONE);
        } else {
            const gz_sign_round_t *done = h_find(&h, 0, id);
            const gz_sign_round_t *r = h_find(&h, 1, id);
            const uint8_t *digest = NULL, *items = NULL;
            size_t n_items = 0, mine = 0;
            if (mode == 1) {
                CHECK(done && done->state == GZ_SIGN_ROUND_DONE);
                CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE && g1_exposure(&h, 1, &digest, &items, &n_items));
            } else {
                /* a design-2 round (record 44) with no payouts signed: G2 refuses the ack, as no payout of the
                 * member's path is held; the host never holds every ack (H1) */
                CHECK(done && done->state != GZ_SIGN_ROUND_DONE);
                CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED && r->why == GZ_SIGN_WHY_D2_NOT_HELD &&
                      h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 0 && g1_exposure(&h, 1, &digest, &items, &n_items));
            }
            for (uint16_t j = 0; mode == 1 && j < D2W->pay.n; j++) mine += (size_t)g1_pays(&D2W->pay.p[j], 0);
            if (mode == 1) {
                /* the extra item is the last, and member 1 signed it */
                const uint8_t *last = items + 72 * (n_items - 1);
                uint32_t idx = (uint32_t)last[0] << 24 | (uint32_t)last[1] << 16 | (uint32_t)last[2] << 8 | last[3];
                CHECK(r && idx == r->def.n_items - 1u && r->def.n_items == D2W->tree.n_nodes + D2W->pay.n + 1u);
                CHECK(n_items > mine);
            } else {
                CHECK(r && r->def.n_items == D2W->tree.n_nodes);
            }
        }
        CHECK(h.errors == 0);
        h_free(&h);
    }
}

/* ---- G2: the release order and the ack (DESIGN-2-BUILD.md 4.1 piece G2; exit.md 3.3, 6.6) ---------- */

static uint64_t g2_seq, g2_held_save[GZ_SIGN_MAX_PARTICIPANTS], g2_ack_send[GZ_SIGN_MAX_PARTICIPANTS];
static uint64_t g2_result_send;

/* watch: when each member's payouts_held batch was saved and its ack sent; when the host first sent a tier
 * result or round_complete (any final signature leaving the host). */
static void g2_watch(harness_t *h, uint32_t g, const gz_action_t *a)
{
    (void)h;
    g2_seq++;
    if (a->kind == GZ_ACTION_SAVE)
        for (size_t r = 0; r < a->u.save.n_records; r++)
            if (a->u.save.records[r].type == GZ_XE_REC_PAYOUTS_HELD && g < GZ_SIGN_MAX_PARTICIPANTS && !g2_held_save[g]) g2_held_save[g] = g2_seq;
    if (a->kind == GZ_ACTION_SEND) {
        uint16_t k = a->u.send.kind;
        if (g && k == GZ_SIGN_MSG_ACK && g < GZ_SIGN_MAX_PARTICIPANTS && !g2_ack_send[g]) g2_ack_send[g] = g2_seq;
        if (!g && (k == GZ_SIGN_MSG_RESULT || k == GZ_SIGN_MSG_COMPLETE) && !g2_result_send) g2_result_send = g2_seq;
    }
}

static void g2_reset(void)
{
    g2_seq = 0; g2_result_send = 0;
    memset(g2_held_save, 0, sizeof g2_held_save); memset(g2_ack_send, 0, sizeof g2_ack_send);
}

/* Member g's journal: how many records of `type`; the batch of the last one in *batch. */
static size_t g2_count(const harness_t *h, uint32_t g, uint32_t type, uint64_t *batch)
{
    size_t n = 0;
    for (size_t i = 0; i < h->p[g].n_recs; i++)
        if (h->p[g].recs[i].type == type) { n++; if (batch) *batch = h->p[g].recs[i].batch; }
    return n;
}

static gz_xe_held_t *G2H;

/* Member g acked once, with payouts_held and bundle_written in its round_completed batch, saved before the ack
 * left; the record holds exactly its path's payouts paying T1-4's amounts (DESIGN-2-BUILD 1.4) to its own
 * payout script, each the round's signed bytes, and its leaf transaction. */
static void g2_check_acked(const harness_t *h, uint32_t g, const uint8_t id[32])
{
    uint64_t b_done = 0, b_held = 0, b_bundle = 0;
    const gz_sign_round_t *r = h_find(h, g, id);
    CHECK(r && r->state == GZ_SIGN_ROUND_COMPLETE);
    CHECK(h_count_kind(h, g, GZ_SIGN_MSG_ACK) >= 1);
    CHECK(g2_count(h, g, GZ_SIGN_REC_ROUND_COMPLETED, &b_done) == 1);
    CHECK(g2_count(h, g, GZ_XE_REC_PAYOUTS_HELD, &b_held) == 1 && g2_count(h, g, GZ_XE_REC_BUNDLE_WRITTEN, &b_bundle) == 1);
    CHECK(b_done && b_held == b_done && b_bundle == b_done);                          /* one batch: journaled with the ack */
    CHECK(g2_held_save[g] && g2_ack_send[g] && g2_held_save[g] < g2_ack_send[g]);     /* saved before the ack left */
    if (!G2H && !(G2H = calloc(1, sizeof *G2H))) abort();
    const h_rec_t *rec = NULL;
    for (size_t i = 0; i < h->p[g].n_recs; i++) if (h->p[g].recs[i].type == GZ_XE_REC_PAYOUTS_HELD) rec = &h->p[g].recs[i];
    CHECK(rec && gz_xe_held_decode(rec->b, rec->len, G2H));
    if (!rec || !r) return;
    uint32_t m = g - 1;
    uint8_t want[34];
    d2w_script(m, want);
    const gz_tree_t *t = &D2W->tree;
    CHECK(G2H->member == m && G2H->end_height == r->def.end_height && G2H->n == 6);   /* with the kickoff payout (B0-1) */
    uint64_t dist = 0, tree = 0, chan = 0, spare = 0;
    static uint8_t signed_tx[GZ_SIGN_MAX_TX + 128];
    for (uint16_t i = 0; i < G2H->n; i++) {
        const gz_xe_held_payout_t *hp = &G2H->p[i];
        /* the payout the round signed on that outpoint: item n_nodes + j */
        int found = 0;
        for (uint16_t j = 0; j < D2W->pay.n && t->n_nodes + j < r->def.n_items; j++) {
            const gz_sign_item_t *it = &r->def.items[t->n_nodes + j];
            uint8_t item_txid[32];
            uint64_t amt = 0;
            const uint8_t *spk = NULL;
            size_t spk_len = 0, sl;
            if (D2W->pay.p[j].spent_vout != hp->spent.vout || memcmp(D2W->pay.p[j].spent_txid, hp->spent.txid, 32) != 0) continue;
            found++;
            const uint8_t *itx = gz_sign_item_tx(&r->def, (uint16_t)(t->n_nodes + j));
            gz_sign_txid(itx, it->tx_len, item_txid);
            CHECK(memcmp(item_txid, hp->txid, 32) == 0 && r->have_final[t->n_nodes + j] && D2W->pay.p[j].kind == hp->kind);
            /* exactly the round's bytes with its final signature */
            sl = gz_sign_tx_attach(itx, it->tx_len, r->final_sig[t->n_nodes + j], signed_tx, sizeof signed_tx);
            CHECK(sl == hp->len && memcmp(signed_tx, hp->tx, sl) == 0);
            CHECK(gz_sign_tx_find_output(itx, it->tx_len, hp->own_index, &amt, &spk, &spk_len) && amt == hp->own_amount);
            CHECK(spk && spk_len == 34 && memcmp(spk, want, 34) == 0);                   /* its own payout script */
        }
        CHECK(found == 1);
        if (hp->kind == GZ_PAYOUT_DISTRIBUTION) dist += hp->own_amount;
        else if (hp->kind == GZ_PAYOUT_TREE) tree += hp->own_amount;
        else if (hp->kind == GZ_PAYOUT_CHANNEL) chan += hp->own_amount;
        else if (hp->kind == GZ_PAYOUT_SPARE) spare += hp->own_amount;
    }
    CHECK(dist == (m == 0 ? 201143u : 201142u));
    CHECK(tree == 201016u + 200763u + 200510u);                                   /* root, depth 1, kickoff payout (B0-1) */
    CHECK(chan == 100000u && spare == 100000u);
    CHECK(G2H->leaf_len > 0);
}

/* Member g did not ack, holds nothing journaled, and its attempt ends Abandoned at the unfinished deadline. */
static void g2_check_refused(harness_t *h, uint32_t g, const uint8_t id[32], uint8_t why)
{
    const gz_sign_round_t *o = h_find(h, g, id);
    CHECK(o && o->state == GZ_SIGN_ROUND_UNFINISHED && o->why == why && (o->ack_refused || why == GZ_SIGN_WHY_BAD_RESULT));
    h->p[g].e->cfg.unfinished_ticks = 2;
    CHECK(h_count_kind(h, g, GZ_SIGN_MSG_ACK) == 0);
    CHECK(g2_count(h, g, GZ_XE_REC_PAYOUTS_HELD, NULL) == 0 && g2_count(h, g, GZ_SIGN_REC_ROUND_COMPLETED, NULL) == 0);
    for (int k = 0; o && k < 40 && o->state != GZ_SIGN_ROUND_ABANDONED; k++) { h_tick(h, g); while (h->nq) h_drop_msg(h, 0); }
    CHECK(o && o->state == GZ_SIGN_ROUND_ABANDONED && g2_count(h, g, GZ_SIGN_REC_ROUND_ENDED, NULL) >= 1);
    CHECK(h_count_kind(h, g, GZ_SIGN_MSG_ACK) == 0);
}

/* The host may not fund: some member's ack is missing (H1), and at its step timeout the attempt fails
 * blaming exactly the members in `blamed`. */
static void g2_check_host_unfunded(harness_t *h, const uint8_t id[32], uint32_t blamed)
{
    const gz_sign_round_t *hr = h_find(h, 0, id);
    CHECK(hr && hr->state != GZ_SIGN_ROUND_DONE && (gz_pset_low32(&hr->acked) & blamed) == 0);
    h_host_settle(h);
    hr = h_find(h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_FAILED && SET_IS(hr->blamed, blamed));
}

/* The honest order: every member acks once its commitment 0 is stored and its payouts are journaled with the
 * ack, in its round_completed batch, before the ack leaves; the host is Done (every ack, H1). */
static void test_g2_honest(void)
{
    harness_t h;
    uint8_t id[32];
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    CHECK(hr && hr->def.design2 == 1);
    if (!hr) { h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    hr = h_find(&h, 0, id);
    CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE);
    for (uint32_t g = 1; g <= 4; g++) { g2_check_acked(&h, g, id); CHECK(D2W->held_calls[g] == 1); }
    CHECK(h.errors == 0);
    h_free(&h);
}

/* Drop entry `drop` (an item index) from a tier result addressed to one member, and sign it again as the host. */
static size_t g2_withhold(uint8_t *msg, size_t len, uint32_t drop)
{
    gz_sign_msg_t m;
    if (!gz_sign_decode(msg, len, &m) || !m.n) return 0;
    for (int k = 0; k < m.n; k++) {
        if (be32p(m.entry[k]) != drop) continue;
        size_t at = (size_t)(m.entry[k] - msg);
        /* record 6's length precedes its first entry: find it by walking the records */
        size_t p = GZ_RMSG_HEADER;
        while (p < len) {
            uint64_t type, l;
            size_t a = gz_bigsize_get(msg + p, len - p, &type), b2 = gz_bigsize_get(msg + p + a, len - p - a, &l);
            if (!a || !b2) return 0;
            if (type == 6) {
                uint8_t lb[9];
                size_t nb = gz_bigsize_put(l - 68, lb);
                if (nb != b2) return 0;                                   /* the length's width would change */
                memcpy(msg + p + a, lb, nb);
                memmove(msg + at, msg + at + 68, len - at - 68);
                len -= 68;
                w_resign(msg, len, 0);
                return len;
            }
            p += a + b2 + (size_t)l;
        }
    }
    return 0;
}

/* A host withholding one payout: its tier result to member 1 lacks member 1's spare payout. Member 1 refuses
 * the result, never acks, journals nothing, and its attempt is Abandoned at the deadline; the host never
 * holds member 1's ack, cannot fund (H1) and fails the attempt blaming member 1. The other members ack. */
static void test_g2_withheld_payout(void)
{
    harness_t h;
    static uint8_t bad[GZ_SIGN_MAX_MSG];
    uint8_t id[32];
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    if (!hr) { CHECK(0); h_free(&h); return; }
    memcpy(id, hr->id, 32);
    while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT) < 0) h_deliver(&h, 0, 0);
    long i = q_find(&h, 0, 1, GZ_SIGN_MSG_RESULT);
    CHECK(i >= 0);
    if (i < 0) { h_free(&h); return; }
    uint32_t spare = 0xffffffffu;
    for (uint16_t j = 0; j < D2W->pay.n; j++)
        if (D2W->pay.p[j].kind == GZ_PAYOUT_SPARE && D2W->pay.p[j].first == 0) spare = D2W->tree.n_nodes + j;
    CHECK(spare != 0xffffffffu);
    size_t len = h.q[i].len;
    memcpy(bad, h.q[i].b, len);
    len = g2_withhold(bad, len, spare);
    CHECK(len > 0);
    h_drop_msg(&h, (size_t)i);
    if (len) h_inject(&h, 0, 1, bad, len);
    h_flush(&h, 100000);
    g2_check_refused(&h, 1, id, GZ_SIGN_WHY_BAD_RESULT);
    CHECK(D2W->held_calls[1] == 0);
    for (uint32_t g = 2; g <= 4; g++) g2_check_acked(&h, g, id);
    g2_check_host_unfunded(&h, id, 1u << 1);
    CHECK(h.errors == 0);
    h_free(&h);
}

/* Member 2's journal or bundle cannot take its payouts (the held hook fails): no ack, nothing journaled,
 * Abandoned at the deadline; switched off (RULE:D2_ACK_HELD), it would ack holding nothing it could exit
 * with at E. */
static void test_g2_not_held(void)
{
    harness_t h;
    uint8_t id[32];
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    D2W->held_fail = 1u << 2;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    if (!hr) { CHECK(0); h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    CHECK(D2W->held_calls[2] >= 1);
    g2_check_refused(&h, 2, id, GZ_SIGN_WHY_D2_NOT_HELD);
    g2_check_acked(&h, 1, id); g2_check_acked(&h, 3, id); g2_check_acked(&h, 4, id);
    g2_check_host_unfunded(&h, id, 1u << 2);
    h_free(&h);
}

/* The held hook may add up to GZ_SIGN_MAX_HELD_RECS records to the ack's batch (RULE:D2_ACK_HELD): member 2's
 * hook fills it exactly (its payouts_held and bundle_written, then records of a test area as padding), and
 * member 2 acks as the others do, every record in round_completed's batch. */
#define G2_PAD_TYPE 0x00ff0001u
static uint8_t g2_pad[2];
static size_t g2_held_full(w_builder_t *b, uint32_t g, const gz_sign_round_t *r, gz_record_t *recs, size_t cap)
{
    size_t n = d2w_held(b, g, r, recs, cap);
    if (g != 2 || n == 0) return n;
    for (; n < cap; n++) { recs[n].type = G2_PAD_TYPE; recs[n].bytes.data = g2_pad; recs[n].bytes.len = sizeof g2_pad; }
    return n;
}
static void test_g2_held_full(void)
{
    harness_t h;
    uint8_t id[32];
    uint64_t b_done = 0, b_pad = 0;
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    h.builder.held_hook = g2_held_full;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    if (!hr) { CHECK(0); h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    for (uint32_t g = 1; g <= 4; g++) g2_check_acked(&h, g, id);    /* the bound is inclusive: GZ_SIGN_MAX_HELD_RECS records are taken */
    CHECK(g2_count(&h, 2, G2_PAD_TYPE, &b_pad) == GZ_SIGN_MAX_HELD_RECS - 2);
    CHECK(g2_count(&h, 2, GZ_SIGN_REC_ROUND_COMPLETED, &b_done) == 1 && b_pad == b_done);
    h_free(&h);
}

/* The host's release order: with member 2's commitment 0 not stored, the host holds every partial signature
 * and releases nothing (no tier result, no round_complete; no member holds a final signature). Stored
 * (gz_sign_commit0_stored, or found at the next tick), the tier is released and every member acks. Never
 * stored: the attempt fails at the step timeout blaming member 2, with no final signature ever released. */
static void test_g2_host_release_order(void)
{
    for (int mode = 0; mode < 3; mode++) {
        harness_t h;
        uint8_t id[32];
        d2w_init(&h, 4);
        g2_reset();
        h.watch = g2_watch;
        D2W->host_missing = 1u << 2;
        CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
        const gz_sign_round_t *hr = h_newest(&h, 0);
        if (!hr) { CHECK(0); h_free(&h); continue; }
        memcpy(id, hr->id, 32);
        h_flush(&h, 100000);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE && hr->tier_state[0] == GZ_SIGN_TIER_SIGNED);
        CHECK(g2_result_send == 0 && h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0 && h_count_kind(&h, 0, GZ_SIGN_MSG_COMPLETE) == 0);
        for (uint32_t g = 1; g <= 4; g++) {
            const gz_sign_round_t *r = h_find(&h, g, id);
            int any = 0;
            for (int k = 0; r && k < r->def.n_items; k++) any |= r->have_final[k];
            CHECK(r && !any && h_count_kind(&h, g, GZ_SIGN_MSG_ACK) == 0);
        }
        if (mode == 2) {
            g2_check_host_unfunded(&h, id, 1u << 2);
            CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0 && h_count_kind(&h, 0, GZ_SIGN_MSG_COMPLETE) == 0);
            h_free(&h);
            continue;
        }
        D2W->host_missing = 0;
        if (mode == 0) {
            gz_action_list_t list;
            gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
            CHECK(gz_sign_commit0_stored(h.p[0].e, hr->def.outer_digest, &list) == GZ_OK);
            h_apply(&h, 0, &list);
        } else h_tick(&h, 0);
        h_flush(&h, 100000);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE && g2_result_send > 0);
        for (uint32_t g = 1; g <= 4; g++) g2_check_acked(&h, g, id);
        CHECK(h.errors == 0);
        h_free(&h);
    }
}

/* The host killed between the last partial signature and its release (d2-open.md 6.2; OF-6). Its result is saved (R4)
 * before any opening starts, and nothing of it leaves.
 *   0  K-H2: a member's commitment 0 is missing: the attempt fails, nothing released, nothing it could fund.
 *   1  K-H3: every commitment 0 stored, killed before the release: the start takes the attempt up again, and it
 *      releases once and collects every ack, as if it had never stopped.
 *   2  as 1, killed twice, then after the release (K-H4): one result and one round_complete a member, in all.
 *   3  as 1, but the commitments are not surely this journal's (a restored host): H13, the attempt fails. */
static void test_g2_host_kills(void)
{
    for (int mode = 0; mode < 4; mode++) {
        harness_t h;
        uint8_t id[32];
        const gz_sign_round_t *hr;
        d2w_init(&h, 4);
        g2_reset();
        h.watch = g2_watch;
        D2W->host_missing = 1u << 2;
        CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
        if (!(hr = h_newest(&h, 0))) { CHECK(0); h_free(&h); continue; }
        memcpy(id, hr->id, 32);
        h_flush(&h, 100000);
        CHECK(g2_count(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, NULL) == 1);                  /* R4: saved before O1 */
        CHECK(g2_count(&h, 0, GZ_SIGN_REC_ROUND_COMPLETED, NULL) == 0 && g2_result_send == 0);
        if (mode != 0) D2W->host_missing = 0;
        D2W->host_restored = mode == 3;
        CHECK(h_restart(&h, 0) == GZ_OK);
        if (mode == 2) CHECK(h_restart(&h, 0) == GZ_OK);
        CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0);
        hr = h_find(&h, 0, id);
        if (mode == 0 || mode == 3) {
            D2W->host_missing = 0;                                                   /* too late: it has failed */
            CHECK(hr && hr->state == GZ_SIGN_ROUND_FAILED && hr->why == GZ_SIGN_WHY_HOST_RESTART);
            for (int k = 0; k < 4; k++) { h_tick(&h, 0); h_flush(&h, 100000); }
            /* the lobby's next attempt may run; of this one no result left, and no member holds one */
            hr = h_find(&h, 0, id);
            CHECK(!hr || (hr->state == GZ_SIGN_ROUND_FAILED && !hr->complete_len));
            for (uint32_t g = 1; g <= 4; g++) {
                const gz_sign_round_t *m = h_find(&h, g, id);
                CHECK(!m || (m->state != GZ_SIGN_ROUND_COMPLETE && m->state != GZ_SIGN_ROUND_DONE && !m->complete_len));
            }
            h_free(&h);
            continue;
        }
        CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
        h_tick(&h, 0);
        CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 4 && h_count_kind(&h, 0, GZ_SIGN_MSG_COMPLETE) == 4);
        CHECK(g2_count(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, NULL) == 1 && g2_count(&h, 0, GZ_SIGN_REC_ROUND_COMPLETED, NULL) == 1);
        if (mode == 2) CHECK(h_restart(&h, 0) == GZ_OK);
        h_flush(&h, 100000);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_DONE);
        for (uint32_t g = 1; g <= 4; g++) g2_check_acked(&h, g, id);
        CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 4);
        h_free(&h);
    }
}

/* Killed anywhere: `who` (0 the host, 2 a member) is killed after `cut` messages of the attempt, and started; the
 * host's channel engine has every commitment 0 only `late` (after the kill) or at once. Whatever the cut, the attempt
 * is over in one of two ways: every member acked the one result, or it failed at the host and no member ever held it.
 * The host's kills are after every message from just before its saved result on, and after every fifth before that; a
 * member's after every fifth (its own kills: scenarios.h). The tiny set takes wider steps on the same path. */
static int g2_saved_at(void)   /* the messages delivered when the host's result is saved */
{
    harness_t h;
    int k = 0;
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    for (; h.nq && g2_count(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, NULL) == 0; k++) h_deliver(&h, 0, 0);
    CHECK(g2_count(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, NULL) == 1);
    h_free(&h);
    return k;
}

static void test_g2_host_killed_anywhere(void)
{
    const int saved_at = g2_saved_at(), tiny = g_quick == 2;
    int resumed = 0;
    for (int run = 0; run < 4; run++) {
        const uint32_t who = run & 1 ? 2 : 0;
        const int late = run >> 1;
        if (tiny && late == (who != 0)) continue;   /* the host late, the member at once */
        for (int cut = tiny ? saved_at - 2 : 0, more = 1; more && cut < 200;
             cut += who || cut < saved_at - 5 ? 5 : tiny ? 3 : 1) {
            harness_t h;
            uint8_t id[32];
            const gz_sign_round_t *hr;
            int done, k = 0;
            d2w_init(&h, 4);
            g2_reset();
            h.watch = g2_watch;
            D2W->host_missing = late ? 1u << 2 : 0;
            CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
            if (!(hr = h_newest(&h, 0))) { CHECK(0); h_free(&h); return; }
            memcpy(id, hr->id, 32);
            for (; k < cut && h.nq; k++) h_deliver(&h, 0, 0);
            more = k == cut;
            D2W->host_missing = 0;
            hr = h_find(&h, 0, id);
            {
                const int saved = hr && hr->state == GZ_SIGN_ROUND_ACTIVE && g2_count(&h, 0, GZ_SIGN_REC_ROUND_SIGNED, NULL) == 1;
                CHECK(h_restart(&h, who) == GZ_OK);
                hr = h_find(&h, 0, id);
                if (who == 0 && saved) {
                    CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
                    resumed++;
                } else if (who == 0) {
                    CHECK(!hr || hr->state != GZ_SIGN_ROUND_ACTIVE);   /* H13: nowhere else, commitment 0 or not */
                }
            }
            for (int t = 0; t < 40; t++) {
                for (uint32_t g = 0; g <= 4; g++) h_tick(&h, g);
                h_flush(&h, 100000);
                hr = h_find(&h, 0, id);
                if (!hr || (hr->state != GZ_SIGN_ROUND_ACTIVE && hr->state != GZ_SIGN_ROUND_COMPLETE)) break;
            }
            hr = h_find(&h, 0, id);
            done = hr && hr->state == GZ_SIGN_ROUND_DONE;
            CHECK(!hr || done || hr->state == GZ_SIGN_ROUND_FAILED);
            for (uint32_t g = 1; g <= 4; g++) {
                const gz_sign_round_t *m = h_find(&h, g, id);
                if (done) CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE);
                else CHECK(!m || (m->state != GZ_SIGN_ROUND_COMPLETE && !m->complete_len));
            }
            CHECK(h.errors == 0);
            h_free(&h);
            if (check_failures) { printf("  killed: party %u after %d messages, commitment 0 %s\n", who, cut, late ? "late" : "at once"); return; }
        }
    }
    CHECK(resumed > 0);
}

/* The host waits at K-H3, before and after its own start, for a member's commitment 0 that never comes: it asks nobody
 * for a partial signature it has the result of, takes none again, and at the step's deadline blames that member alone, or
 * after a start nobody. */
static void test_g2_saved_waits(void)
{
    for (int started = 0; started <= 1; started++) {
        harness_t h;
        uint8_t id[32];
        const gz_sign_round_t *hr;
        size_t from = 0, sent;
        d2w_init(&h, 4);
        g2_reset();
        h.watch = g2_watch;
        D2W->host_missing = 1u << 2;
        CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
        if (!(hr = h_newest(&h, 0))) { CHECK(0); h_free(&h); return; }
        memcpy(id, hr->id, 32);
        h_flush(&h, 100000);
        if (started) {
            D2W->host_missing = 0;                     /* on record at the start, and then not found by the hook */
            CHECK(h_restart(&h, 0) == GZ_OK);
            D2W->host_missing = 1u << 2;
        }
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE && hr->result_saved);
        for (size_t i = 0; i < h.n_sent; i++)          /* member 3 sends its partial signatures once more */
            if (h.sent[i].party == 3 && h.sent[i].kind == GZ_SIGN_MSG_PARTIALS) from = i + 1;
        CHECK(from > 0);
        if (from) {
            gz_event_t ev;
            CHECK(w_msg_event(&h.builder, 3, 0, h.sent[from - 1].b, h.sent[from - 1].len, &ev) && h_event(&h, 0, &ev) == GZ_OK);
        }
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE && hr->result_saved);
        sent = h.n_sent;
        for (uint32_t t = 0; t + 1 < h.deadline_ticks; t++) h_tick(&h, 0);
        for (size_t i = sent; i < h.n_sent; i++) CHECK(h.sent[i].party != 0);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
        for (int t = 0; t < 3; t++) h_tick(&h, 0);
        hr = h_find(&h, 0, id);
        CHECK(hr && hr->state == GZ_SIGN_ROUND_FAILED && hr->why == GZ_SIGN_WHY_DEADLINE);
        /* waited for in one run: that member's fault. After a start its commitment 0 is on record, so what is missing is
         * this host's own (a channel its signer does not bind): nobody's; kills D2_RESUMED_BLAMES_NONE */
        for (uint8_t j = 1; hr && j <= 4; j++) CHECK(gz_pset_has(&hr->blamed, j) == (!started && j == 2));
        CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0);
        h_free(&h);
    }
}

/* round_abort's reason in party g's last abort to party `to`, or 0. */
static uint16_t g2_abort[GZ_SIGN_MAX_PARTICIPANTS][GZ_SIGN_MAX_PARTICIPANTS];
static void g2_watch_aborts(harness_t *h, uint32_t g, const gz_action_t *a)
{
    g2_watch(h, g, a);
    if (a->kind != GZ_ACTION_SEND || a->u.send.kind != GZ_SIGN_MSG_ABORT || g >= GZ_SIGN_MAX_PARTICIPANTS) return;
    gz_bytes_t v = {NULL, 0}, rid = {NULL, 0};
    const gz_sign_round_t *r;
    if (gz_rec_find(a->u.send.records, 2, &rid) != 1 || rid.len != 32 || !(r = h_find(h, g, rid.data)) ||
        gz_rec_find(a->u.send.records, 4, &v) != 1 || v.len != 2) return;
    for (uint8_t j = 0; j < r->def.n_participants; j++)
        if (!memcmp(a->u.send.link.remote.key, r->def.participants[j].contribution_key, 33))
            g2_abort[g][j] = (uint16_t)(v.data[0] << 8 | v.data[1]);
}

static void g2_fail(harness_t *h, uint32_t g, const uint8_t id[32], uint8_t j)
{
    gz_action_list_t list;
    gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
    CHECK(gz_sign_opening_failed(h->p[g].e, id, j, &list) == GZ_OK);
    h_apply(h, g, &list);
}

/* B9b, OF-1, OF-2 and the step clock (d2-open.md 3.2 R5, 6). The host waits with every partial signature in, no
 * commitment 0 stored.
 *   0  member 2's opening failed at the host: the attempt ends for all, 131 to member 2 and 4 to the others, nothing
 *      combined, sent or acked; after it, neither a failure nor a stored commitment 0 changes anything.
 *   1  the host's own fault (no member named): the attempt ends the same, nobody blamed.
 *   2  member 2 refuses its opening: it says 131, never acks, even when the host, ignoring it, releases every result
 *      to it, and gives the round up at its unfinished deadline.
 *   3  opening messages every step short of the deadline keep the attempt, and silence of one step ends it. */
static void test_g2_opening(void)
{
    for (int mode = 0; mode < 4; mode++) {
        harness_t h;
        uint8_t id[32], other[32];
        const gz_sign_round_t *hr, *r;
        uint32_t dl;
        d2w_init(&h, 4);
        g2_reset();
        memset(g2_abort, 0, sizeof g2_abort);
        h.watch = g2_watch_aborts;
        D2W->host_missing = 0x1e;
        CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
        if (!(hr = h_newest(&h, 0))) { CHECK(0); h_free(&h); continue; }
        memcpy(id, hr->id, 32);
        memcpy(other, id, 32);
        other[5] ^= 1;
        CHECK(!gz_sign_waits_opening(h.p[0].e, hr));                                  /* nonces and partials to come */
        g2_fail(&h, 0, id, 2);                                                        /* before R5: nothing to fail */
        CHECK(h_find(&h, 0, id)->state == GZ_SIGN_ROUND_ACTIVE);
        h_flush(&h, 100000);
        hr = h_find(&h, 0, id);
        CHECK(hr && gz_sign_waits_opening(h.p[0].e, hr));
        CHECK(!gz_sign_waits_opening(h.p[1].e, h_find(&h, 1, id)));                   /* a host's question only */
        g2_fail(&h, 0, other, 2);                                                     /* another round's id: nothing */
        CHECK(hr->state == GZ_SIGN_ROUND_ACTIVE);
        if (mode <= 1) {
            g2_fail(&h, 0, id, mode == 0 ? 2 : 0);
            hr = h_find(&h, 0, id);
            CHECK(hr->state == GZ_SIGN_ROUND_FAILED && hr->why == GZ_SIGN_WHY_OPENING);
            for (uint8_t j = 1; j <= 4; j++) {
                CHECK(gz_pset_has(&hr->blamed, j) == (mode == 0 && j == 2));
                CHECK(g2_abort[0][j] == (mode == 0 && j == 2 ? 131 : 4));
            }
            CHECK(!gz_sign_waits_opening(h.p[0].e, hr));
            D2W->host_missing = 0;
            {
                gz_action_list_t list;
                gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
                CHECK(gz_sign_commit0_stored(h.p[0].e, hr->def.outer_digest, &list) == GZ_OK);
                h_apply(&h, 0, &list);
            }
            g2_fail(&h, 0, id, 3);
            hr = h_find(&h, 0, id);
            CHECK(hr->state == GZ_SIGN_ROUND_FAILED && !gz_pset_has(&hr->blamed, 3) && g2_result_send == 0);
            for (uint32_t g = 1; g <= 4; g++) CHECK(h_count_kind(&h, g, GZ_SIGN_MSG_ACK) == 0);
        } else if (mode == 2) {
            r = h_find(&h, 2, id);
            CHECK(r && r->ever_partial);
            g2_fail(&h, 2, id, 0);
            r = h_find(&h, 2, id);
            CHECK(r && r->state == GZ_SIGN_ROUND_UNFINISHED && r->ack_refused && r->why == GZ_SIGN_WHY_OPENING);
            CHECK(g2_abort[2][0] == 131);
            g2_abort[2][0] = 0;
            g2_fail(&h, 2, id, 0);                                                    /* told once */
            CHECK(g2_abort[2][0] == 0);
            while (h.nq) free(h.q[--h.nq].b);                                                                 /* the host never hears it */
            D2W->host_missing = 0;
            h_tick(&h, 0);
            h_flush(&h, 100000);
            CHECK(g2_result_send > 0 && h_count_kind(&h, 2, GZ_SIGN_MSG_ACK) == 0);
            CHECK(g2_count(&h, 2, GZ_SIGN_REC_ROUND_COMPLETED, NULL) == 0);
            g2_check_host_unfunded(&h, id, 1u << 2);
        } else {
            dl = h.p[0].e->cfg.deadline_ticks;
            CHECK(dl > 2);
            for (int step = 0; step < 4; step++) {
                for (uint32_t t = 0; t + 1 < dl; t++) h_tick(&h, 0);
                hr = h_find(&h, 0, id);
                CHECK(hr && hr->state == GZ_SIGN_ROUND_ACTIVE);
                gz_sign_opening_step(h.p[0].e, other);                                /* another round's: no more time */
                gz_sign_opening_step(h.p[0].e, id);
                CHECK(hr && hr->ticks == 0);
            }
            for (uint32_t t = 0; t < dl + 1; t++) h_tick(&h, 0);
            hr = h_find(&h, 0, id);
            CHECK(hr && hr->state == GZ_SIGN_ROUND_FAILED && g2_result_send == 0);
        }
        CHECK(h.errors == 0);
        h_free(&h);
    }
}

/* A host releasing before commitment 0: the host's view says stored, member 1's own commitment 0 is not when
 * the tier result reaches it (stored only afterwards): member 1 refuses, never acks, Abandoned at the
 * deadline. Member 2, whose commitment 0 is stored at the result but not at its ack (a restored journal
 * without it), refuses at the ack. The host cannot fund. With no commit0 hook at all, a design-2 round is
 * never released (fail closed). */
static void test_g2_member_release_order(void)
{
    harness_t h;
    uint8_t id[32];
    d2w_init(&h, 4);
    g2_reset();
    h.watch = g2_watch;
    D2W->c0_late = 1u << 1;
    D2W->c0_lost = 1u << 2;
    CHECK(h_begin(&h, 1, 4, 0) == GZ_OK);
    const gz_sign_round_t *hr = h_newest(&h, 0);
    if (!hr) { CHECK(0); h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    CHECK(g2_result_send > 0);
    g2_check_refused(&h, 1, id, GZ_SIGN_WHY_D2_ORDER);
    g2_check_refused(&h, 2, id, GZ_SIGN_WHY_D2_ORDER);
    CHECK(D2W->held_calls[1] == 0 && D2W->held_calls[2] == 0);
    g2_check_acked(&h, 3, id); g2_check_acked(&h, 4, id);
    g2_check_host_unfunded(&h, id, (1u << 1) | (1u << 2));
    h_free(&h);
    /* no hook: never released */
    d2w_init(&h, 3);
    g2_reset();
    h.watch = g2_watch;
    h.builder.commit0_hook = NULL;
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    hr = h_newest(&h, 0);
    if (!hr) { CHECK(0); h_free(&h); return; }
    memcpy(id, hr->id, 32);
    h_flush(&h, 100000);
    CHECK(g2_result_send == 0 && h_count_kind(&h, 0, GZ_SIGN_MSG_RESULT) == 0);
    g2_check_host_unfunded(&h, id, (1u << 1) | (1u << 2) | (1u << 3));
    h_free(&h);
}

#ifdef W_SIGNER_PORT
/* ---- the signer port (signing.h; S1-A A1a part 2, D-s1a1b-7) ----
 * On the port the engine holds no secret: every nonce, partial signature and message signature of a party
 * is its signer's (here the stand-in, signer/tests/sign_standin.c), and a signer's refusal is the party's. */

static int port_zero(const void *p, size_t n)
{
    const uint8_t *q = p;
    for (size_t i = 0; i < n; i++)
        if (q[i]) return 0;
    return 1;
}

/* gz_sign_init takes the port whole with no key hook, or the key hook with no port; nothing in between. */
static void test_port_init(void)
{
    static gz_sign_t e;
    static w_builder_t b;
    gz_sign_config_t c;
    gz_ports_t ports = {{det_fill, NULL}, {det_now, det_now, NULL}};
    gz_sst_t *s = gz_sst_new(w_ctx(), w_port_key, NULL, w_port_rnd, &W_SST_RND[0]);
    CHECK(s != NULL);
    memset(&c, 0, sizeof c);
    c.ctx = w_ctx(); c.build = w_build; c.build_ctx = &b; c.tick_ms = 1;
    gz_sst_port(s, &c.signer);
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_OK);                      /* the port, no key hook */
    c.signer.final = NULL;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);            /* a port with a hook missing */
    gz_sst_port(s, &c.signer); c.signer.close = NULL;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);
    memset(&c.signer, 0, sizeof c.signer);
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);            /* neither */
    c.keys = w_key_hook;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_OK);                      /* the key hook alone */
    gz_sst_port(s, &c.signer); c.signer.open = NULL;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);            /* the key hook with half a port */
    /* routing by purpose (close_on_keys, INTERIM until A1b): only with the whole port and the key hook */
    gz_sst_port(s, &c.signer); c.close_on_keys = 1;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_OK);                      /* both */
    c.keys = NULL;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);            /* the port alone */
    c.keys = w_key_hook; memset(&c.signer, 0, sizeof c.signer);
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);            /* the key hook alone */
    /* the rebuilt round's ack on the key hook (rebuilt_ack_on_keys, INTERIM until A4): only with close_on_keys */
    gz_sst_port(s, &c.signer); c.close_on_keys = 1; c.rebuilt_ack_on_keys = 1;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_OK);
    c.close_on_keys = 0;
    CHECK(gz_sign_init(&e, &c, &ports, 7) == GZ_ERR_ARGUMENT);
    c.rebuilt_ack_on_keys = 0;
    gz_sign_wipe(&e);
    gz_sst_free(s);
}

/* An honest two-tier round: done, every nonce and partial made by the parties' signers and none by an
 * engine, each member's finals given to its signer before its ack (C6), the engines' secret work areas
 * zero, and every signer round closed once the engines are wiped. */
static void test_port_honest(void)
{
    harness_t h;
    h_init(&h, 3);
    CHECK(h_begin(&h, 2, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    const gz_sign_round_t *r = h_newest(&h, 0);
    CHECK(r && r->state == GZ_SIGN_ROUND_DONE && SET_IS(r->acked, 0xeu));
    for (uint32_t g = 0; g <= 3; g++) {
        gz_sst_counts_t c = gz_sst_counts(W_SST[g]);
        const gz_sign_t *e = h.p[g].e;
        CHECK(c.opened == 1 && c.refused == 0 && c.open_now == 1);
        CHECK(c.nonces > 0 && c.nonces == e->counters[GZ_SIGN_COUNT_NONCES_MADE]);
        CHECK(c.partials > 0 && c.partials == e->counters[GZ_SIGN_COUNT_PARTIALS_MADE]);
        CHECK(g == 0 ? c.finals == 0 : c.finals > 0);
        CHECK(port_zero(&e->work_fkp, sizeof e->work_fkp) && port_zero(&e->work_ckp, sizeof e->work_ckp) &&
              port_zero(e->work_sk, sizeof e->work_sk) && port_zero(e->work_rnd, sizeof e->work_rnd));
        for (int k = 0; k < GZ_SIGN_MAX_ROUNDS; k++) CHECK(port_zero(e->rounds[k].secnonce, sizeof e->rounds[k].secnonce));
    }
    for (uint32_t g = 0; g <= 3; g++) {
        gz_sign_wipe(h.p[g].e);
        CHECK(gz_sst_counts(W_SST[g]).open_now == 0);                    /* RULE:PORT_CLOSE_ON_WIPE */
    }
    h_free(&h);
}

/* A member's round settled for good (gz_sign_resolve: Live, Abandoned, not live, Dead) stays in its slot but holds
 * nothing of its signer round: read in the engine's memory after the call, it names no signer handle and no partial
 * made by one (sg_handle, sg_partial: "no handle, no partial made"), and its signer round is closed in the signer
 * (C6: the signer forgets it and wipes its nonces). Acked through the signer first (its partial made there, its
 * finals given before the ack). The engine of this build never writes a secret nonce (the signer holds them), so
 * the zero secnonce checked here only holds that so; the wipe of a held secret at the settle is checked in the
 * key-hook build, test_settled_wipe_key_hook in test_signing_wb.c (review A of #383, L1).
 * RULE:PORT_WIPE_MADE RULE:PORT_CLOSE_ON_WIPE */
static void test_port_settled_wipe(void)
{
    static const uint8_t ends[] = {GZ_SIGN_END_LIVE, GZ_SIGN_END_ABANDONED, GZ_SIGN_END_NOT_LIVE, GZ_SIGN_END_DEAD};
    static const int states[] = {GZ_SIGN_ROUND_LIVE, GZ_SIGN_ROUND_ABANDONED, GZ_SIGN_ROUND_NOT_LIVE, GZ_SIGN_ROUND_DEAD};
    for (size_t k = 0; k < sizeof ends; k++) {
        harness_t h;
        gz_action_list_t list;
        uint8_t id[32];
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        const gz_sign_round_t *m = h_newest(&h, 1);
        CHECK(m && m->state == GZ_SIGN_ROUND_COMPLETE && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 1);
        CHECK(m && m->sg_handle != 0 && m->sg_partial && gz_sst_counts(W_SST[1]).finals > 0);
        if (!m) { h_free(&h); continue; }
        memcpy(id, m->id, 32);
        uint32_t open0 = gz_sst_counts(W_SST[1]).open_now;
        CHECK(open0 == 1);
        gz_action_list_init(&list, h_slots, 512, h_bytes, sizeof h_bytes);
        CHECK(gz_sign_resolve(h.p[1].e, id, ends[k], &list) == GZ_OK);
        h_apply(&h, 1, &list);
        m = h_find(&h, 1, id);
        CHECK(m && (int)m->state == states[k]);
        CHECK(m && port_zero(m->secnonce, sizeof m->secnonce) && port_zero(m->secnonce_serial, sizeof m->secnonce_serial));
        CHECK(m && m->sg_handle == 0 && m->sg_partial == 0);            /* RULE:PORT_WIPE_MADE */
        CHECK(gz_sst_counts(W_SST[1]).open_now == open0 - 1);
        h_free(&h);
    }
}

/* The member's signer refuses the round (its own checks), though the member's builder took it: the member
 * refuses with reason 1 and nothing of it leaves (no nonce, no partial, no ack), and its signer holds no
 * round. The host's own signer refusing: the host proposes nothing. */
static void test_port_refused(void)
{
    harness_t h;
    gz_sign_msg_t m;
    h_init(&h, 3);
    gz_sst_refuse_open(W_SST[2], 1);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    const h_sent_t *a = h_sent_kind(&h, 2, GZ_SIGN_MSG_ABORT, 0);
    CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == 1);
    CHECK(h_count_kind(&h, 2, GZ_SIGN_MSG_NONCES) == 0 && h_count_kind(&h, 2, GZ_SIGN_MSG_PARTIALS) == 0 &&
          h_count_kind(&h, 2, GZ_SIGN_MSG_ACK) == 0);
    gz_sst_counts_t c = gz_sst_counts(W_SST[2]);
    CHECK(c.refused >= 1 && c.opened == 0 && c.nonces == 0 && c.partials == 0 && c.open_now == 0);
    CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0 && h.p[2].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
    /* Refused at its proposal: asked once, and the round left its slot then (not later, at its nonces). */
    CHECK(c.refused == 1 && !gz_sign_latest(h.p[2].e));                 /* RULE:PORT_MEMBER_OPEN */
    CHECK(h.p[2].e->counters[GZ_SIGN_COUNT_REJECTED] == 1);             /* counted; Kills core/signing/signing.c:1811 delete */
    h_free(&h);

    h_init(&h, 3);
    gz_sst_refuse_open(W_SST[0], 1);
    const uint64_t rej0 = h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED];
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);                                /* refused: the outcome Failed, nothing sent */
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_REJECTED] == rej0 + 2);       /* by the signer, and as a begin; Kills core/signing/signing.c:2918 delete */
    CHECK(h.builder.n_outcomes >= 1 && h.builder.outcomes[h.builder.n_outcomes - 1] == (int)GZ_SIGN_OUTCOME_FAILED);
    CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_PROPOSE) == 0 && gz_sst_counts(W_SST[0]).open_now == 0);   /* RULE:PORT_HOST_OPEN */
    CHECK(h.p[0].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0 && !gz_sign_latest(h.p[0].e));
    h_free(&h);

    /* The host's signer refuses to sign the proposal (and writes a good signature all the same): nothing is
     * proposed, the outcome is Failed. */
    h_init(&h, 3);
    gz_sst_fault(W_SST[0], GZ_SST_REFUSE_SIGN_FILLED);
    CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
    h_flush(&h, 100000);
    CHECK(h.builder.n_outcomes >= 1 && h.builder.outcomes[h.builder.n_outcomes - 1] == (int)GZ_SIGN_OUTCOME_FAILED);
    CHECK(h_count_kind(&h, 0, GZ_SIGN_MSG_PROPOSE) == 0 && gz_sst_counts(W_SST[0]).opened == 0);
    CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_NONCES_MADE] == 0 && !gz_sign_latest(h.p[0].e));
    h_free(&h);
}

/* An envelope of a round is signed only under the round's own contribution key (as sign_digest's, review B
 * of #115). Member 1's signer gives another contribution key from round_complete on (as after a restore, a
 * new seat's): its ack is not signed and nothing is sent, so the old seat and the new are never linked.
 * With its own key, the same round is acked. */
static void test_port_own_key(void)
{
    for (int other = 0; other <= 1; other++) {       /* its own key (the ack leaves), then another (none does) */
        harness_t h;
        h_init(&h, 3);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        while (h.nq && q_find(&h, 0, 1, GZ_SIGN_MSG_COMPLETE) < 0) h_deliver(&h, 0, 0);
        CHECK(q_find(&h, 0, 1, GZ_SIGN_MSG_COMPLETE) >= 0 && h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1);
        if (other) h.builder.other_contribution = 1u << 1;
        h_flush(&h, 100000);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == (other ? 0 : 1));   /* RULE:PORT_SAME_CONTRIBUTION */
        h.builder.other_contribution = 0;
        h_free(&h);
    }
}

/* What the engine does with a signer that refuses a step or returns a bad value. A nonce refused, or one
 * whose attestation does not verify under the member's key: reason 1, no nonce leaves. A partial refused,
 * or one that does not verify: reason 1 (before any partial left), no partial leaves. Its finals refused
 * (C6): no ack. */
static void test_port_faults(void)
{
    static const int before_partial[] = {GZ_SST_REFUSE_NONCE, GZ_SST_BAD_ATTEST, GZ_SST_REFUSE_PARTIAL, GZ_SST_BAD_PARTIAL,
                                         GZ_SST_REFUSE_NONCE_FILLED, GZ_SST_REFUSE_PARTIAL_FILLED};   /* RULE:PORT_NONCE RULE:PORT_PARTIAL */
    for (size_t k = 0; k < sizeof before_partial / sizeof before_partial[0]; k++) {
        harness_t h;
        gz_sign_msg_t m;
        int f = before_partial[k];
        h_init(&h, 3);
        gz_sst_fault(W_SST[1], f);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        const h_sent_t *a = h_sent_kind(&h, 1, GZ_SIGN_MSG_ABORT, 0);
        CHECK(a && gz_sign_decode(a->b, a->len, &m) && m.reason == 1);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 0 && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 0);
        if (f == GZ_SST_REFUSE_NONCE || f == GZ_SST_BAD_ATTEST || f == GZ_SST_REFUSE_NONCE_FILLED) CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) == 0);
        else CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_NONCES) >= 1);
        CHECK(h.p[1].e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 0);
        CHECK(gz_sst_counts(W_SST[1]).open_now == 0);                    /* nothing could follow: closed */
        h_free(&h);
    }
    {
        harness_t h;
        h_init(&h, 3);
        gz_sst_fault(W_SST[1], GZ_SST_REFUSE_FINAL);
        CHECK(h_begin(&h, 1, 3, 0) == GZ_OK);
        h_flush(&h, 100000);
        const gz_sign_round_t *r = h_newest(&h, 0);
        CHECK(h_count_kind(&h, 1, GZ_SIGN_MSG_PARTIALS) == 1 && h_count_kind(&h, 1, GZ_SIGN_MSG_ACK) == 0);   /* RULE:PORT_FINALS_BEFORE_ACK */
        CHECK(r && !gz_pset_has(&r->acked, 1) && gz_pset_has(&r->acked, 2) && gz_pset_has(&r->acked, 3));
        h_free(&h);
    }
}
#endif

/* The errors section in two parts, one CTest entry each (signing_errors_1, signing_errors_2): every test but
 * the last, then test_many_rounds alone, which is nearly all of the section's time (128 of 133 s natively,
 * 2026-12-25) and one sequential run of 1,000 rounds in one harness, so it cannot be split further; CMake
 * gives it its own limit beside its measurement. "errors" (and no argument) runs both, in this order. */
static void errors_1(void)
{
    test_reason_registry();
    test_errors();
    test_eviction_order();
    test_restart_keeps_unfinished();
    test_restart_newer_proposal();
    test_restart_damaged_proposal();
    test_handoff_calls();
    test_key_gone_mid_round();
    test_abort_blame();
    test_result_foreign_item();
    test_proposal_scope();
    test_blame_across_attempts();
    test_deadline_abort();
    test_proposal_too_long();
    test_ack_signature();
    test_acked_attempt_abandoned();
    test_h11_member();
    test_h11_unfinished();
    test_h11_unparsable_inputs();
    test_other_tree_on_unresolved();
    test_released();
    test_host_abort_after_partials();
    test_message_scope();
    test_early_partials();
    test_bad_ack_rate();
    test_revived_round_funding();
    test_revived_ack_route();
    test_rebuilt_then_signed_ack();
    test_h11_same_tx();
    test_h11_same_tx_unresolved();
    test_h11_at_signing();
    test_ack_depth_saved();
    test_h11_shared_input_settled();
    test_archive_past_max();
    test_h11_archived();
    test_drop_scope_keeps_state();
    test_funding_inputs_cap();
    test_no_attempt_after_abandoned();
    test_watch_budget_place();
    test_ack_depth_field();
    test_partials_missing();
    test_sets_saved();
}

static void errors_2(void)
{
    test_many_rounds(g_quick ? 60 : 1000);
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "replay-seeds")) return replay_seeds(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "trace-scenario")) { h_trace = stdout; (void)run_scenario(atoi(argv[2])); h_trace = NULL; return 0; }
    const char *only = "";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "quick")) g_quick = g_quick > 1 ? g_quick : 1;
        else if (!strcmp(argv[i], "tiny")) g_quick = 2;
        else only = argv[i];
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    int stop = getenv("GZ_STOP_ON_FAIL") != NULL;          /* for mutation runs: stop at the first failing section */
#define SECTION(name, call) \
    do { if (!*only || !strcmp(only, name)) call; if ((g_quick || stop) && check_failures) return check_done(); } while (0)
    /* a part of a section, run only when named ("model-1"): the section's own name and no argument run it whole */
#define PART(name, call) \
    do { if (!strcmp(only, name)) call; if ((g_quick || stop) && check_failures) return check_done(); } while (0)
    if (!strcmp(only, "known")) { test_definitions(1); return 0; }
    if (!strcmp(only, "golden-print")) { test_golden(1); return check_done(); }
    SECTION("blocks", (test_blocks(), test_import_agrees(), test_definitions(0)));
    SECTION("decoders", (test_sha256(), test_tx_reader(), test_decoder()));
    SECTION("golden", test_golden(0));
    int model_runs = g_quick > 1 ? 4 : g_quick ? 20 : 120;
    SECTION("model", test_model(model_runs));
    PART("model-1", test_model_range(0, model_runs / 2));
    PART("model-2", test_model_range(model_runs / 2, model_runs));
    SECTION("faults", test_faults());
    unsigned long hook0 = W_KEY_HOOK_CALLS;
    SECTION("honest", test_honest());
    unsigned long hook_honest = W_KEY_HOOK_CALLS - hook0;
    SECTION("t1", test_t1());
    hook0 = W_KEY_HOOK_CALLS;
    SECTION("crashes", test_crashes());
    unsigned long hook_crashes = W_KEY_HOOK_CALLS - hook0, hook_port = 0;
    SECTION("restores", test_restores());
    SECTION("g1", (test_g1_payouts_signed(), test_g1_one_more_refused(), test_g1_reserve_refused()));
    SECTION("g2", (test_g2_honest(), test_g2_withheld_payout(), test_g2_not_held(), test_g2_held_full(), test_g2_host_release_order(),
                   test_g2_opening(), test_g2_host_kills(), test_g2_host_killed_anywhere(), test_g2_saved_waits(), test_g2_member_release_order()));
#ifdef W_SIGNER_PORT
    hook0 = W_KEY_HOOK_CALLS;
    SECTION("port", (test_port_init(), test_port_honest(), test_port_refused(), test_port_faults(), test_port_own_key(),
                     test_port_settled_wipe()));
    hook_port = W_KEY_HOOK_CALLS - hook0;
#endif
    SECTION("errors", (errors_1(), errors_2()));
    PART("errors-1", errors_1());
    PART("errors-2", errors_2());
#ifdef W_ROUTE
    /* Routing by purpose: every round of these sections is a creation round, so with the key hook set
     * beside the port it signs through the port (signing.h, close_on_keys). The one exception is the ack of
     * a round rebuilt at a start after its partials went out, which the signer would refuse (C6) and which
     * goes to the hook (rebuilt_ack_on_keys, D-s1a1b-19): never in an honest run or the port section, a
     * contribution key only, and the stand-in never refused an ack. The crashes section has such acks
     * (33 in a full run). */
    printf("  key hook calls: %lu (honest %lu, crashes %lu, port %lu; factory keys %lu), acks refused: %llu\n",
           W_KEY_HOOK_CALLS, hook_honest, hook_crashes, hook_port, W_KEY_HOOK_FACTORY,
           (unsigned long long)w_acks_refused());
    CHECK(hook_honest == 0 && hook_port == 0 && W_KEY_HOOK_FACTORY == 0 && w_acks_refused() == 0);
    CHECK(w_port_total() > 0 || !strcmp(only, "decoders"));          /* the decoders make no engine */
    if (!g_quick && (!*only || !strcmp(only, "crashes"))) CHECK(hook_crashes > 0);   /* quick runs reach none */
#else
    (void)hook_honest; (void)hook_crashes; (void)hook_port;
#endif
    printf("  illegal-argument callbacks: %d\n", g_illegal);
    CHECK(g_illegal == 0);
    /* DG-2 (diag-explain.md 6.3, 6.4): explanations on, the same run. Every step
     * keeps the invariants; every release of nonces or partial signatures has
     * exactly its gate's pass before it; the refusals and resends are named. */
    if (h_explain_mode == 1) {
        printf("  explained: %lu steps, %lu bad, releases %lu/%lu, gates passed %lu/%lu, refused %lu, resends %lu\n",
               h_x_steps, h_x_bad, h_x_release[0], h_x_release[1], h_x_passed[0], h_x_passed[1], h_x_refused, h_x_resend);
        CHECK(h_x_steps > 0 && h_x_bad == 0);
        CHECK(h_x_passed[0] == h_x_release[0] && h_x_passed[1] == h_x_release[1]);
        if (!strcmp(only, "honest") || !strcmp(only, "t1") || !strcmp(only, "golden"))
            CHECK(h_x_release[0] > 0 && h_x_release[1] > 0);
        /* the halves of "errors": its resends are all in the first (2026-12-25: 213 refusals and 22 resends
         * there; test_many_rounds, the second, refuses one known round and resends nothing) */
        if (!strcmp(only, "errors") || !strcmp(only, "errors-1")) CHECK(h_x_refused > 0 && h_x_resend > 0);
    }
    if (g_ctx) secp256k1_context_destroy(g_ctx);
    return check_done();
}
