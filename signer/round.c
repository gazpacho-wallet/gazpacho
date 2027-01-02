/* The signer's round operations and the creation checks in the signer
 * (docs/notes/signer-process.md 5.4, 5.10 P-1 and P-1a, 5.11 C1 to C11,
 * 5.12; section 9, row 170). S1-A piece A1a, part 1.
 *
 * Built on tentative owner decisions (2026-12-07); to be compared with the
 * owner's final answers.
 *
 * round_open checks a round before anything is held: the purpose table,
 * the round's inputs from their bytes (rebuild.c), the tree shape, and on
 * a member core/tree's own member rules on the signer's keys, records and
 * narrowed conditions (gz_tree_member_check in GZ_TREE_CHECK_NO_IMPORT
 * mode); then the program's definition against the signer's own build,
 * byte for byte, and the round_id. Only then are the items this party signs
 * kept, with their digests and key aggregation from the signer's own build.
 * gz_sg_nonce and gz_sg_partial sign those and nothing else. The C7/C10
 * record is made before the round's first partial signature leaves.
 *
 * What part 1 does not do: the program does not call these yet (part 2
 * wires core/signing's engine to them and removes its key hook), so a
 * hacked program can still sign with its own keys; and the records live in
 * memory, for one signer life (piece A4 seals them). */
#include "gazpacho/autospend.h"
#include "internal.h"
#include "gazpacho/lobby.h"

#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>
#include <secp256k1_schnorrsig.h>
#include <string.h>

/* Row 170 (c), R170-2 (signer-process.md 9): in test builds only, one illegal-argument callback fired in
 * a library call whose 0 the operation does not look at, at the named operation's last step, so only the
 * sticky flag can refuse the request. No library build has GZ_SG_TEST_HOOKS. */
#ifdef GZ_SG_TEST_HOOKS
static void test_fire(gz_signer_t *sg, int at)
{
    secp256k1_pubkey pk;
    unsigned char out[65];
    size_t n = sizeof out;
    int r;
    if (sg->test_illegal_at != at) return;
    sg->test_illegal_at = 0;
    memset(&pk, 0, sizeof pk);
    r = secp256k1_ec_pubkey_serialize(sg->cfg.secp, out, &n, &pk, 0);   /* flags 0: an ARG_CHECK */
    (void)r;
}
#define SG_TEST_FIRE(sg, at) test_fire((sg), (at))
#else
#define SG_TEST_FIRE(sg, at) ((void)0)
#endif

/* ---- the C5 plausibility ceiling's checkpoints (5.11 C5; D-s1a1-4, fix round 1 of #316; D-s1a1b-1) ----
 * The ceiling is a block compiled into the signer, (height, time), plus a fixed margin, plus at most one
 * block per `secs` seconds of the signer's clock since that time (none before it). A false tip above it is
 * refused. Because design 2's upper bound on E (record 24's END_HIGH) and INTERIM's expected end are
 * counted from the tip, a false tip under the ceiling still moves the bound on E by up to
 * (ceiling - real tip) (review B of #316, RC1-M1). So the rate is near the honest one, and the ceiling
 * expires: once the clock is more than `max_age` seconds past the checkpoint, every creation round is
 * refused until a release refreshes it (fail closed as the checkpoint ages, never looser).
 * - Signet: block 330,000 (2026-11-10). Signet's blocks come from its signers, regularly: 300,000 to
 *   330,000 took 601 seconds a block. One block per 540 seconds plus 1,008 blocks (a week) of margin:
 *   on 2026-12-18 the ceiling is 337,314 against a real tip of about 335,700 (room about 1,600 blocks),
 *   and at the age limit, 180 days on, about 3,900 blocks (27 days of signet) above the honest chain.
 * - Testnet4: block 160,000 (2026-11-10); 150,000 to 160,000 took 635 seconds a block, but its 20-minute
 *   rule lets bursts through: one block per 300 seconds plus 2,016 blocks of margin, 180 days.
 * - Testnet3: no checkpoint. Its block storms (about 5.4 million blocks, near one every 92 seconds over
 *   its life) leave no honest bound, so a member's creation round there is refused (it is retired).
 * Regtest has no ceiling. A later checkpoint only tightens it (S1-14 brings proven headers). In library
 * mode the clock is the program's (cfg.clock) until the signer runs as its own process (A3a). */
typedef struct {
    uint32_t height;
    uint64_t time;
    uint32_t secs, margin;
    uint64_t max_age;
} sg_checkpoint_t;

#define SG_CP_MAX_AGE (180ull * 86400ull)

int sg_tip_ceiling(const gz_signer_t *sg, uint32_t *ceiling, int *none)
{
    static const sg_checkpoint_t signet = {330000u, 1794172626u, 540u, 1008u, SG_CP_MAX_AGE},
                                 testnet4 = {160000u, 1794198924u, 300u, 2016u, SG_CP_MAX_AGE};
    const sg_checkpoint_t *cp;
    uint64_t now, c;
    *none = 0;
    switch (sg->cfg.network) {
    case GZW_NET_REGTEST: *none = 1; return 1;
    case GZW_NET_TESTNET4: cp = &testnet4; break;
    case GZW_NET_SIGNET: cp = &signet; break;
    default: return 0;                     /* testnet3 (no honest bound) and anything else: refused */
    }
    if (!sg->cfg.clock.now_ms) return 0;   /* no clock, no ceiling: fail closed */
    now = sg->cfg.clock.now_ms(sg->cfg.clock.ctx) / 1000u;
    if (now > cp->time && now - cp->time > cp->max_age) return 0;   /* expired: a release must refresh it */
    c = (uint64_t)cp->height + cp->margin + (now <= cp->time ? 0u : (now - cp->time) / cp->secs);
    *ceiling = c > 0xffffffffu ? 0xffffffffu : (uint32_t)c;
    return 1;
}

/* C5: the member's tip within [floor - GZ_SG_TIP_REORG, ceiling]. */
static gz_sg_err_t tip_check(const gz_signer_t *sg, uint32_t tip)
{
    uint32_t ceiling = 0;
    int none = 0;
    if (sg->have_floor && (uint64_t)tip + GZ_SG_TIP_REORG < sg->tip_floor) return GZ_SG_E_ROUND;
    if (!sg_tip_ceiling(sg, &ceiling, &none)) return GZ_SG_E_ROUND;
    if (!none && tip > ceiling) return GZ_SG_E_ROUND;
    return GZ_SG_OK;
}

/* ---- C8: the member's conditions, narrowed only (5.11; D-signerspec-6; D-s1a1-5) ----
 * The signer's own values, the library's defaults until the signer's page can set them (S1-11): the
 * signet exit constants, a funding deadline of 36 blocks and an end window of 6 (safety-rule.md 12), its
 * own max_feerate as the tree's fee-rate ceiling, the design-2 floor of 100 sat/kvB, the spare delay of
 * the import's default, any member count core/tree allows.
 *
 * A request merged here takes each field's larger or smaller value, but a larger value is not stricter
 * for every rule that reads it: design 2's upper bound on E (record 24, END_HIGH) grows with the exit
 * constants A, B and M and with the funding deadline. So the member check runs twice, under the
 * signer's own conditions and under the merged ones, and the round opens only if both pass: a request
 * can then only narrow, for every present and future rule (fix round 1 of #316, H-1). */
static uint64_t max64(uint64_t a, uint64_t b) { return a > b ? a : b; }
static uint32_t max32(uint32_t a, uint32_t b) { return a > b ? a : b; }
static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void cond_of(const gz_signer_t *sg, const gz_tree_conditions_t *req, gz_tree_conditions_t *c)
{
    memset(c, 0, sizeof *c);
    c->exit = gz_exit_signet();
    c->funding_deadline_blocks = 36;
    c->end_window = 6;
    c->max_tree_feerate = sg->cfg.max_feerate;
    c->min_tree_feerate = 100;
    c->min_lstock_delay = c->max_lstock_delay = GZ_TREE_LSTOCK_DEFAULT;
    c->min_members = 1;
    c->max_members = GZ_TREE_MAX_MEMBERS;
    if (!req) return;
    c->min_own_channel_sat = max64(c->min_own_channel_sat, req->min_own_channel_sat);
    if (req->max_tree_feerate && req->max_tree_feerate < c->max_tree_feerate) c->max_tree_feerate = req->max_tree_feerate;
    c->min_tree_feerate = max64(c->min_tree_feerate, req->min_tree_feerate);
    c->min_lstock_delay = max32(c->min_lstock_delay, req->min_lstock_delay);
    c->max_lstock_delay = min32(c->max_lstock_delay, req->max_lstock_delay ? req->max_lstock_delay : c->max_lstock_delay);
    c->min_members = max32(c->min_members, req->min_members);
    c->max_members = min32(c->max_members, req->max_members ? req->max_members : c->max_members);
    c->exit.A = max32(c->exit.A, req->exit.A);
    c->exit.B = max32(c->exit.B, req->exit.B);
    c->exit.M = max32(c->exit.M, req->exit.M);
    c->exit.M_host = max32(c->exit.M_host, req->exit.M_host);
    c->funding_deadline_blocks = max32(c->funding_deadline_blocks, req->funding_deadline_blocks);
    c->end_window = min32(c->end_window, req->end_window);
}

/* ---- the purpose table (P-1): a purpose with no check in the signer is refused ---- */
static gz_sg_err_t purpose_check(uint8_t purpose)
{
    switch (purpose) {
    case GZ_SIGN_PURPOSE_CREATION: return GZ_SG_OK;   /* P-1a, below */
    case GZ_SIGN_PURPOSE_CLOSE: return GZ_SG_E_KIND;  /* P-1b is piece A1b's: refused on both roles until then (SP-10h) */
    /* rev447a L-3, for A1b: round_open asks RULE-SG:CLAIM_DELAY_ROUND (the network's floor and the ceiling of D) of
     * every purpose, which is right only while creation is the one admitted. A closing round must NOT be asked it: a
     * factory saved before the term, or signed under a floor raised since, would be refused its own close, against
     * D-cdelay-6. Whoever admits GZ_SIGN_PURPOSE_CLOSE here makes that check creation's alone, with its test. */
    default: return GZ_SG_E_ROUND;                    /* 2, 3, 5 and every other: no check yet (SP-19) */
    }
}

/* ---- the tree shape (5.12): only a builder version the signer has ---- */
enum { SG_SHAPE_NONE = 0, SG_SHAPE_INTERIM, SG_SHAPE_LEAF_PAIR
#ifdef GZ_SOLO_TEST_BUILD
       , SG_SHAPE_SOLO
#endif
};
/* The shape a new creation proposal names, under the profile its outer terms name (term 40). The leaf
 * pair (shape A) is signed only under spare rule 1 (record 52 = 1, B0-3); rule 0 is for rebuilding saved
 * factories (the hold), never for a new one. The solo tree (shape B, record 54 of PR #309) is refused:
 * today's decoder refuses record 54 as an unknown even record, and once it decodes, its row here stays
 * SG_SHAPE_NONE until its own checks (#295 RS-1 to RS-6) are built into the signer. */
static int shape_of(const gz_tree_proposal_t *p, uint8_t profile)
{
#ifdef GZ_SOLO_TEST_BUILD
    /* The test builds' own copy of the signer alone (docs/design-2026-12/SOLO-SWITCHES.md, row 10; D-switch1-3
     * (b)): a design-2 proposal that names record 54 is the solo tree with exactly the records of terms.md
     * 4.2b step 1, or nothing. Nothing else is taken from the lines below: record 56 without record 54 goes on
     * to them and is refused where the release signer refuses it (gz_tree_proposal_rule in the rebuild, the
     * member's check), so every test and mutant of those lines reads this copy as it reads the release. This
     * copy adds one shape and takes none away. RULE-SG:SOLO_SHAPE */
    if (profile == GZ_TREE_PROFILE_D2 && p->has_leaf_form)
        return gz_tree_solo_records(p) == GZ_CHK_OK ? SG_SHAPE_SOLO : SG_SHAPE_NONE;
#endif
    if (profile == GZ_TREE_PROFILE_INTERIM) return p->has_spare_rule ? SG_SHAPE_NONE : SG_SHAPE_INTERIM;
    if (profile == GZ_TREE_PROFILE_D2)
        return p->has_spare_rule && p->spare_rule == GZ_TREE_SPARE_RULE_1 ? SG_SHAPE_LEAF_PAIR : SG_SHAPE_NONE;
    return SG_SHAPE_NONE;
}

#ifdef GZ_SOLO_TEST_BUILD
/* For the copy's own test alone (signer/tests/test_signer_round.c, solo_round): the shape the round's open reads
 * from a proposal, 0 none, 2 the solo tree's, 1 any other. The open itself only asks "none or not", and what
 * this line refuses the rebuild and the member's check refuse again, so no round can show the line alone. */
int sg_solo_shape(const gz_tree_proposal_t *p, uint8_t profile)
{
    int s = shape_of(p, profile);
    return s == SG_SHAPE_NONE ? 0 : s == SG_SHAPE_SOLO ? 2 : 1;
}
#endif

/* ---- state ---- */

static sg_round_t *round_of(gz_signer_t *sg, gz_sg_round_t handle)
{
    size_t i;
    if (handle == 0) return NULL;
    for (i = 0; i < GZ_SG_ROUNDS; i++)
        if (sg->rounds[i].used && sg->rounds[i].handle == handle) return &sg->rounds[i];
    return NULL;
}

static sg_ritem_t *item_of(gz_signer_t *sg, const sg_round_t *r, uint16_t index)
{
    uint32_t k;
    for (k = 0; k < r->n; k++)
        if (sg->ritems[r->first + k].index == index) return &sg->ritems[r->first + k];
    return NULL;
}

static void round_wipe(gz_signer_t *sg, sg_round_t *r)
{
    if (r->n) gzw_wipe(&sg->ritems[r->first], r->n * sizeof sg->ritems[0]);   /* RULE: every secret nonce goes */
    gzw_wipe(r, sizeof *r);
}

void sg_round_forget(gz_signer_t *sg, const uint8_t scope[32])
{
    size_t i;
    for (i = 0; i < GZ_SG_ROUNDS; i++)
        if (sg->rounds[i].used && memcmp(sg->rounds[i].slot.scope, scope, 32) == 0) round_wipe(sg, &sg->rounds[i]);
}

static sg_rec_t *rec_of(gz_signer_t *sg, const uint8_t txid[32], uint32_t vout)
{
    size_t i;
    for (i = 0; i < GZ_SG_RECORDS; i++)
        if (sg->recs[i].used && sg->recs[i].funding_vout == vout && memcmp(sg->recs[i].funding_txid, txid, 32) == 0)
            return &sg->recs[i];
    return NULL;
}

int sg_rec_other(const gz_signer_t *sg, const uint8_t funding_txid[32], uint32_t vout, const uint8_t round_id[32])
{
    size_t i;
    for (i = 0; i < GZ_SG_RECORDS; i++)
        if (sg->recs[i].used && sg->recs[i].funding_vout == vout && memcmp(sg->recs[i].funding_txid, funding_txid, 32) == 0 &&
            memcmp(sg->recs[i].round_id, round_id, 32) != 0)
            return 1;
    return 0;
}

uint32_t gz_sg_illegal_callbacks(const gz_signer_t *sg) { return sg_live(sg) ? sg->illegal_calls : 0; }

/* ---- round_open ---- */

/* Every key of the round told apart by its x coordinate (the engine's RULE:DUPLICATE_KEYS). */
static int keys_distinct(const gz_sign_def_t *d)
{
    int i, j;
    for (i = 0; i < d->n_participants; i++) {
        const gz_tree_participant_t *p = &d->participants[i];
        if (memcmp(p->factory_key + 1, p->contribution_key + 1, 32) == 0) return 0;
        for (j = 0; j < i; j++) {
            const gz_tree_participant_t *q = &d->participants[j];
            if (memcmp(p->factory_key + 1, q->factory_key + 1, 32) == 0 ||
                memcmp(p->factory_key + 1, q->contribution_key + 1, 32) == 0 ||
                memcmp(p->contribution_key + 1, q->factory_key + 1, 32) == 0 ||
                memcmp(p->contribution_key + 1, q->contribution_key + 1, 32) == 0)
                return 0;
        }
    }
    return 1;
}

/* core/tree's member rules in the signer's mode under conditions `cond`: 1 if they pass. */
static int member_rules(gz_signer_t *sg, sg_slot_t *s, const gz_sg_round_in_t *in, const sg_inputs_t *r,
                        uint8_t profile, uint8_t pscript[34], const gz_tree_conditions_t *cond)
{
    gz_tree_member_in_t mi;
    gz_tree_verdict_t v;
    sg_crypto_ctx_t cc;
    gz_tree_crypto_t cr;
    size_t i, n = 0;
    /* C7 (one tree per funding output): the signer's own records, never the program's */
    for (i = 0; i < GZ_SG_RECORDS; i++)
        if (sg->recs[i].used) {
            memcpy(sg->round_exp[n].funding.txid, sg->recs[i].funding_txid, 32);
            sg->round_exp[n].funding.vout = sg->recs[i].funding_vout;
            memcpy(sg->round_exp[n].tree_digest, sg->recs[i].tree_digest, 32);
            n++;
        }
    sg_tree_crypto(sg, &cc, &cr);
    memset(&mi, 0, sizeof mi);
    mi.outer = &r->o;
    mi.outer_digest = r->od;
    mi.frozen = &r->c;
    mi.frozen_digest = r->cd;
    mi.outer_rec = in->outer; mi.outer_rec_len = in->outer_len; mi.outer_sig = in->outer_sig;
    mi.frozen_rec = in->current; mi.frozen_rec_len = in->current_len; mi.frozen_sig = in->current_sig;
    mi.host_pinned_key = r->o.host_key;   /* pinned by the scope: the terms' own key (5.11 C1) */
    mi.policy = gz_lobby_policy();
    mi.ready_outer_digest = s->slot.scope;
    mi.ready_version = s->ready_version;
    mi.ready_current_digest = s->ready_current;
    mi.own_factory_key = s->factory_pub;
    mi.own_contribution_key = s->contribution_pub;
    mi.cond = cond;
    mi.tip = in->tip;
    mi.exposures = n ? sg->round_exp : NULL;
    mi.n_exposures = n;
    mi.import_out = &sg->round_imp;       /* work space only */
    mi.crypto = &cr;
    mi.profile = profile;
    if (profile == GZ_TREE_PROFILE_D2) {
        mi.own_payout_script = pscript;
        mi.payouts_out = &sg->hold_pay;
    }
    mi.flags = GZ_TREE_CHECK_NO_IMPORT;
    gz_tree_member_check(&mi, &r->m.p, &sg->work, &v);
    return v.check == GZ_CHK_OK;
}

/* The member's own checks: C8a against its own ready, its payout pin (P-4), the tip (C5), and core/tree's
 * member rules in the signer's mode, on its own keys, records and narrowed conditions (P-1a steps 3 to 5). */
static gz_sg_err_t member_checks(gz_signer_t *sg, sg_slot_t *s, const gz_sg_round_in_t *in, const sg_inputs_t *r,
                                 uint8_t profile, uint8_t pscript[34])
{
    gz_tree_conditions_t own, cond;
    gz_sg_err_t e;
    /* C8a: the frozen terms are those of the member's own last ready, which this signer signed (P-2 kind 22) */
    if (!s->have_ready) return GZ_SG_E_ROUND;
    /* P-4: the payout index is pinned to the scope at its first round; its script is derived here */
    if (s->have_pin && s->pin_index != in->payout_index) return GZ_SG_E_SWEEP_DEST;
    memset(pscript, 0, 34);
    if (profile == GZ_TREE_PROFILE_D2) {
        if (in->payout_index >= sg->cfg.sweep_index_cap) return GZ_SG_E_SWEEP_DEST;
        e = sg_receive_script(sg, in->payout_index, pscript);
        if (e != GZ_SG_OK) return e;
        if (s->ready_has_payout && memcmp(s->ready_payout, pscript, 34) != 0) return GZ_SG_E_ROUND;
    }
    /* C5: the program's tip, within the floor's reorganisation allowance and the plausibility ceiling */
    e = tip_check(sg, in->tip);
    if (e != GZ_SG_OK) return e;
    /* C8: the signer's own conditions, then the request's merged in; both must pass (H-1). The second run
     * rebuilds the same tree and payouts into the same work areas, from the same proposal. */
    cond_of(sg, NULL, &own);
    cond_of(sg, in->cond, &cond);
    if (!member_rules(sg, s, in, r, profile, pscript, &own)) return GZ_SG_E_ROUND;
    return member_rules(sg, s, in, r, profile, pscript, &cond) ? GZ_SG_OK : GZ_SG_E_ROUND;
}

/* The host's own steps (P-1a, host side: steps 1, 2, 4 and 6; SP-10g): its own terms, and participant 0
 * its own factory and host keys; the tree rebuilt from the terms. */
static gz_sg_err_t host_checks(gz_signer_t *sg, const sg_slot_t *s, const sg_inputs_t *r, uint8_t profile)
{
    secp256k1_keypair kp;
    uint8_t hp[33], f[33], fx[32];
    gz_sg_err_t e = gz_sg_host_pub(sg, hp);
    if (e != GZ_SG_OK) return e;
    if (memcmp(r->o.host_key, hp, 33) != 0) return GZ_SG_E_KIND;   /* a host acts only for terms it signed */
    memset(&kp, 0, sizeof kp);
    e = sg_host_factory(sg, &s->slot, &kp, f, fx);
    gzw_wipe(&kp, sizeof kp);
    if (e != GZ_SG_OK) return e;
    if (r->m.p.n_participants < 2 || !r->m.p.participants || memcmp(r->m.p.participants[0].factory_key, f, 33) != 0 ||
        memcmp(r->m.p.participants[0].contribution_key, hp, 33) != 0)
        return GZ_SG_E_ROUND;
    if (r->m.p.purpose != GZ_SIGN_PURPOSE_CREATION || memcmp(r->m.p.terms_digest, r->cd, 32) != 0) return GZ_SG_E_ROUND;
    return sg_rebuild(sg, r, profile) ? GZ_SG_OK : GZ_SG_E_ROUND;
}

static void open_wipe(gz_signer_t *sg)
{
    memset(&sg->work, 0, sizeof sg->work);
    memset(&sg->hold_pay, 0, sizeof sg->hold_pay);
    memset(sg->hold_buf, 0, sizeof sg->hold_buf);
    memset(&sg->round_in, 0, sizeof sg->round_in);
    memset(&sg->round_def, 0, sizeof sg->round_def);
    memset(&sg->round_imp, 0, sizeof sg->round_imp);
    memset(sg->round_exp, 0, sizeof sg->round_exp);
    memset(sg->round_digest, 0, sizeof sg->round_digest);
    memset(sg->round_tweak, 0, sizeof sg->round_tweak);
}

/* Keep the round: its own items, with their digests and tweaked key aggregation, from the signer's build. */
static gz_sg_err_t keep_round(gz_signer_t *sg, const sg_slot_t *s, const sg_inputs_t *r, int me,
                              const uint8_t tree_digest[32], uint32_t tip, gz_sg_round_t *handle)
{
    const gz_sign_def_t *d = &sg->round_def;
    sg_round_t *rd = NULL;
    secp256k1_pubkey pks[GZ_SIGN_MAX_SIGNERS], out_pk;
    const secp256k1_pubkey *ptrs[GZ_SIGN_MAX_SIGNERS];
    secp256k1_xonly_pubkey agg;
    uint8_t used[GZ_SG_ROUND_ITEMS];
    uint8_t ins[1][36];
    uint32_t mine = 0, first = 0, run = 0, k;
    size_t i;
    uint16_t j;
    int s2;
    for (i = 0; i < GZ_SG_ROUNDS && !rd; i++)
        if (!sg->rounds[i].used) rd = &sg->rounds[i];
    if (!rd) return GZ_SG_E_SLOT;
    for (j = 0; j < d->n_items; j++)
        for (s2 = 0; s2 < d->items[j].n_signers; s2++) mine += d->items[j].signers[s2] == me;
    if (mine == 0) return GZ_SG_E_ROUND;
    /* a free run of `mine` items in the pool */
    memset(used, 0, sizeof used);
    for (i = 0; i < GZ_SG_ROUNDS; i++)
        if (sg->rounds[i].used)
            for (k = 0; k < sg->rounds[i].n; k++) used[sg->rounds[i].first + k] = 1;
    for (k = 0; k < GZ_SG_ROUND_ITEMS && run < mine; k++) {
        if (used[k]) { run = 0; continue; }
        if (run++ == 0) first = k;
    }
    if (run < mine) return GZ_SG_E_SLOT;
    if (gz_sign_tx_inputs(r->m.p.funding_tx, r->m.p.funding_tx_len, ins, 1) < 1) return GZ_SG_E_ROUND;
    k = 0;
    for (j = 0; j < d->n_items; j++) {
        const gz_sign_item_t *it = &d->items[j];
        sg_ritem_t *x;
        int pos = -1;
        for (s2 = 0; s2 < it->n_signers; s2++) {
            if (it->signers[s2] == me) pos = s2;
            if (!secp256k1_ec_pubkey_parse(sg->cfg.secp, &pks[s2], d->participants[it->signers[s2]].factory_key, 33)) {
                gzw_wipe(&sg->ritems[first], k * sizeof sg->ritems[0]);
                return GZ_SG_E_ROUND;
            }
            ptrs[s2] = &pks[s2];
        }
        if (pos < 0) continue;
        x = &sg->ritems[first + k++];
        memset(x, 0, sizeof *x);
        x->index = j;
        x->tier = it->tier;
        x->pos = (uint8_t)pos;
        x->n_signers = it->n_signers;
        memcpy(x->digest, sg->round_digest[j], 32);
        if (!secp256k1_musig_pubkey_agg(sg->cfg.secp, NULL, &agg, &x->cache, ptrs, it->n_signers) ||
            !secp256k1_musig_pubkey_xonly_tweak_add(sg->cfg.secp, &out_pk, &x->cache, sg->round_tweak[j])) {
            gzw_wipe(&sg->ritems[first], k * sizeof sg->ritems[0]);
            return GZ_SG_E_ROUND;
        }
    }
    memset(rd, 0, sizeof *rd);
    rd->used = 1;
    if (++sg->next_handle == 0) ++sg->next_handle;
    rd->handle = sg->next_handle;
    rd->slot = s->slot;
    memcpy(rd->round_id, r->m.round_id, 32);
    memcpy(rd->tree_digest, tree_digest, 32);
    memcpy(rd->funding_txid, r->m.p.funding_txid, 32);
    rd->funding_vout = r->m.p.funding_vout;
    memcpy(rd->input0, ins[0], 36);
    rd->first = first;
    rd->n = mine;
    rd->tip = sg->cfg.role == GZ_SG_ROLE_MEMBER ? tip : 0;
    *handle = rd->handle;
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_round_open(gz_signer_t *sg, const gz_sg_slot_t *slot, const gz_sg_round_in_t *in,
                             gz_sg_round_t *handle)
{
    GZ_AX_LABEL(TREE);   /* spec/safety-rule.md 3b: AX family TREE, signed in this round, with the payouts */
    GZ_AX_LABEL(PAYOUT);   /* spec/safety-rule.md 3b: AX family PAYOUT, signed in this round */
    GZ_AX_LABEL(DISTRIBUTION);   /* spec/safety-rule.md 3b and 3b.1: AX family DISTRIBUTION, every design-2 round's item */
    sg_inputs_t *r;
    sg_slot_t *s;
    uint8_t profile, pscript[34], rid[32], td[32];
    int me = -1, k;
    size_t i;
    gz_sg_err_t e;
    if (handle) *handle = 0;
    if (!sg_live(sg) || !slot || !in || !handle || !in->propose || !in->outer || !in->outer_sig || !in->current ||
        !in->current_sig || !in->def || !in->round_id || !in->host_random)
        return GZ_SG_E_ARG;
    if (sg->cfg.frozen || slot->epoch != sg->cfg.epoch) return GZ_SG_E_EPOCH;
    s = sg_find(sg, slot->scope);
    if (!s || memcmp(&s->slot, slot, sizeof *slot) != 0) return GZ_SG_E_SLOT;
    /* P-1: the purpose table, before anything is read */
    e = purpose_check(in->def->purpose);
    if (e != GZ_SG_OK) return e;
    for (i = 0; i < GZ_SG_ROUNDS; i++)   /* one open round per round_id: close it first */
        if (sg->rounds[i].used && memcmp(sg->rounds[i].round_id, in->round_id, 32) == 0) return GZ_SG_E_ROUND;
    sg->illegal_flag = 0;
    r = &sg->round_in;
    /* steps 1 and 2: the scope, the host key, every signature (TH-1) */
    e = sg_read_inputs(sg, s->slot.scope, in->outer, in->outer_len, in->outer_sig, in->current, in->current_len,
                       in->current_sig, in->propose, in->propose_len, r, GZ_SG_E_ROUND);
    if (e == GZ_SG_OK && r->m.p.purpose != in->def->purpose) e = GZ_SG_E_ROUND;
    if (e == GZ_SG_OK && !sg_funding_ok(&r->m.p)) e = GZ_SG_E_ROUND;   /* C1, both roles: input 0 comes from it */
    /* 5.12: the profile from the outer terms (term 40), the shape from the proposal; nothing else is signed */
    profile = e == GZ_SG_OK ? gz_tree_member_profile(&r->o) : 0;
    if (e == GZ_SG_OK && shape_of(&r->m.p, profile) == SG_SHAPE_NONE) e = GZ_SG_E_ROUND;
    /* terms.md 9 "The claim delay": no design-2 factory is signed whose terms have no D, or one under the network's
     * floor or over the ceiling; both roles, before any check holds anything. RULE-SG:CLAIM_DELAY_ROUND */
    if (e == GZ_SG_OK && !gz_claim_delay_ok(&r->o)) e = GZ_SG_E_CLAIM;
    /* safety-rule.md 3b.1 (review b H-1): a design-2 round signs the distribution (sg_def_build requires it), so
     * the round opens only while the register admits AX-9, before any check holds anything. RULE-SG:AX_REGISTERED */
    if (e == GZ_SG_OK && profile == GZ_TREE_PROFILE_D2) e = gz_sg_ax_admit(GZ_AX_DISTRIBUTION);
    /* steps 3 to 5 (member), or the host's own steps; each fills sg->work (and sg->hold_pay under D2) */
    if (e == GZ_SG_OK)
        e = sg->cfg.role == GZ_SG_ROLE_MEMBER ? member_checks(sg, s, in, r, profile, pscript) : host_checks(sg, s, r, profile);
    /* step 6: the program's definition is exactly the signer's own build */
    if (e == GZ_SG_OK && (!sg_def_build(sg, r, profile == GZ_TREE_PROFILE_D2) || !sg_def_same(sg, in->def) ||
                          !keys_distinct(&sg->round_def) || !sg_def_items(sg)))
        e = GZ_SG_E_ROUND;
    /* the round_id (messages.md 7.1) from the signer's own items, equal to the caller's and the proposal's */
    if (e == GZ_SG_OK) {
        gz_sign_round_id(&sg->round_def, (const uint8_t(*)[32])sg->round_digest, (const uint8_t(*)[32])sg->round_tweak,
                         r->m.host_random, rid);
        if (memcmp(rid, in->round_id, 32) != 0 || memcmp(rid, r->m.round_id, 32) != 0 ||
            memcmp(in->host_random, r->m.host_random, 32) != 0)
            e = GZ_SG_E_ROUND;
    }
    /* C10: no other round_id partially signed on this funding outpoint in this signer life */
    if (e == GZ_SG_OK && sg_rec_other(sg, r->m.p.funding_txid, r->m.p.funding_vout, rid)) e = GZ_SG_E_ROUND;
    if (e == GZ_SG_OK) {
        gz_sign_tree_digest(&sg->round_def, (const uint8_t(*)[32])sg->round_digest,
                            (const uint8_t(*)[32])sg->round_tweak, td);
        /* this party's position: the host 0; a member its own two keys, exactly once (the member check's C7) */
        if (sg->cfg.role == GZ_SG_ROLE_HOST) {
            me = 0;
        } else {
            for (k = 1; k < sg->round_def.n_participants; k++)
                if (memcmp(sg->round_def.participants[k].factory_key, s->factory_pub, 33) == 0 &&
                    memcmp(sg->round_def.participants[k].contribution_key, s->contribution_pub, 33) == 0)
                    me = me < 0 ? k : -2;
            if (me < 0) e = GZ_SG_E_ROUND;
        }
    }
    if (e == GZ_SG_OK) e = keep_round(sg, s, r, me, td, in->tip, handle);
    SG_TEST_FIRE(sg, SG_AT_OPEN);
    if (e == GZ_SG_OK && sg->illegal_flag) e = GZ_SG_E_INTERNAL;   /* row 170: a callback during the checks */
    if (e != GZ_SG_OK) {
        sg_round_t *rd = round_of(sg, *handle);
        if (rd) round_wipe(sg, rd);
        *handle = 0;
    } else if (sg->cfg.role == GZ_SG_ROLE_MEMBER && !s->have_pin && profile == GZ_TREE_PROFILE_D2) {
        s->have_pin = 1;                                       /* P-4: pinned by the first round accepted */
        s->pin_index = in->payout_index;
    }
    open_wipe(sg);
    return e;
}

/* ---- nonces and partial signatures ---- */

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void put64be(uint8_t *p, uint64_t v)
{
    put32be(p, (uint32_t)(v >> 32));
    put32be(p + 4, (uint32_t)v);
}

/* This party's factory key of the round's slot, with its public key. */
static gz_sg_err_t factory_of(gz_signer_t *sg, const sg_round_t *r, secp256k1_keypair *kp, secp256k1_pubkey *pk)
{
    uint8_t pub[33], xo[32];
    gz_sg_err_t e = sg_own_factory(sg, &r->slot, kp, pub, xo);
    if (e == GZ_SG_OK && !secp256k1_ec_pubkey_parse(sg->cfg.secp, pk, pub, 33)) e = GZ_SG_E_INTERNAL;
    if (e != GZ_SG_OK) gzw_wipe(kp, sizeof *kp);
    return e;
}

gz_sg_err_t gz_sg_nonce(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, uint8_t pubnonce[66],
                        uint8_t attest_sig[64])
{
    sg_round_t *r;
    sg_ritem_t *x;
    sg_slot_t *s;
    secp256k1_keypair kp;
    secp256k1_pubkey pk;
    secp256k1_musig_pubnonce pub;
    gz_sign_sha256_t h;
    uint8_t pre[48], sid[32], ex[37], extra[32], sk[32], att[32], pn[66];
    gz_sg_err_t e;
    int ok;
    if (pubnonce) memset(pubnonce, 0, 66);
    if (attest_sig) memset(attest_sig, 0, 64);
    if (!sg_live(sg) || !pubnonce || !attest_sig) return GZ_SG_E_ARG;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (!(r = round_of(sg, handle)) || !(x = item_of(sg, r, item))) return GZ_SG_E_ROUND;
    if (x->state != SG_RI_NONE) return GZ_SG_E_NONCE;                    /* one nonce per item, ever (S2) */
    s = sg_find(sg, r->slot.scope);
    if (!s) return GZ_SG_E_SLOT;
    sg->illegal_flag = 0;
    e = factory_of(sg, r, &kp, &pk);
    if (e != GZ_SG_OK) return e;
    /* session_id32 (signing-round.md 8): fresh secret randomness, then the signer's counter; the incarnation
     * is 0 until piece A4 seals a count of the signer's starts */
    memset(pre, 0, sizeof pre);
    sg->cfg.random.fill(sg->cfg.random.ctx, GZ_RANDOM_SECRET, pre, 32);
    put64be(pre + 32, 0);
    put64be(pre + 40, sg->round_counter++);
    gz_sign_tagged_init(&h, "gazpacho/session-id");
    gz_sign_sha256_write(&h, pre, sizeof pre);
    gz_sign_sha256_done(&h, sid);
    memcpy(ex, r->round_id, 32);
    ex[32] = x->tier;
    put32be(ex + 33, x->index);
    gz_sign_tagged_init(&h, "gazpacho/nonce-extra");
    gz_sign_sha256_write(&h, ex, sizeof ex);
    gz_sign_sha256_done(&h, extra);
    ok = secp256k1_keypair_sec(sg->cfg.secp, sk, &kp);
    if (ok) ok = secp256k1_musig_nonce_gen(sg->cfg.secp, &x->sec, &pub, sid, sk, &pk, x->digest, &x->cache, extra);
    if (ok) ok = secp256k1_musig_pubnonce_serialize(sg->cfg.secp, pn, &pub);
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(sk, sizeof sk);
    gzw_wipe(pre, sizeof pre);
    gzw_wipe(sid, sizeof sid);
    if (!ok) {
        gzw_wipe(&x->sec, sizeof x->sec);
        return GZ_SG_E_INTERNAL;
    }
    /* the attestation (messages.md 7.3) by the contribution key, or the host's */
    gz_rmsg_nonce_hash(r->round_id, x->tier, x->index, pn, att);
    if (sg->cfg.role == GZ_SG_ROLE_HOST)
        e = sg->have_host ? sg_sign32(sg, &sg->host_kp, sg->host_xonly, att, attest_sig) : GZ_SG_E_INTERNAL;
    else
        e = sg_sign32(sg, &s->contribution_kp, s->contribution_xonly, att, attest_sig);
    SG_TEST_FIRE(sg, SG_AT_NONCE);
    if (e == GZ_SG_OK && sg->illegal_flag) e = GZ_SG_E_INTERNAL;          /* row 170 (c), after the last call */
    if (e != GZ_SG_OK) {
        gzw_wipe(&x->sec, sizeof x->sec);
        memset(attest_sig, 0, 64);
        return e;
    }
    memcpy(x->pubnonce, pn, 66);
    memcpy(pubnonce, pn, 66);
    x->state = SG_RI_NONCE;
    return GZ_SG_OK;
}

/* C7 and C10 before the round's first partial: the record, or refused. */
static gz_sg_err_t record_round(gz_signer_t *sg, sg_round_t *r)
{
    sg_rec_t *c;
    size_t i;
    if (r->recorded) return GZ_SG_OK;
    if (sg_rec_other(sg, r->funding_txid, r->funding_vout, r->round_id)) return GZ_SG_E_ROUND;
    c = rec_of(sg, r->funding_txid, r->funding_vout);
    if (!c) {
        for (i = 0; i < GZ_SG_RECORDS && !c; i++)
            if (!sg->recs[i].used) c = &sg->recs[i];
        if (!c) return GZ_SG_E_ROUND;   /* full: fail closed, never dropped */
        memset(c, 0, sizeof *c);
        c->used = 1;
        memcpy(c->funding_txid, r->funding_txid, 32);
        c->funding_vout = r->funding_vout;
        memcpy(c->tree_digest, r->tree_digest, 32);
        memcpy(c->round_id, r->round_id, 32);
        memcpy(c->input0, r->input0, 36);
    }
    /* C5: the floor rises to the tip of a round the member signs, at its first partial (D-s1a1-4), never
     * at open: a round opened on a false tip and never signed moves nothing; the floor only rises */
    if (sg->cfg.role == GZ_SG_ROLE_MEMBER && (!sg->have_floor || r->tip > sg->tip_floor)) {
        sg->have_floor = 1;
        sg->tip_floor = r->tip;
    }
    r->recorded = 1;
    return GZ_SG_OK;
}

gz_sg_err_t gz_sg_partial(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, const uint8_t (*nonces)[66],
                          uint8_t n, uint8_t psig[32])
{
    sg_round_t *r;
    sg_ritem_t *x;
    secp256k1_keypair kp;
    secp256k1_pubkey pk;
    secp256k1_musig_pubnonce pn[GZ_SIGN_MAX_SIGNERS];
    const secp256k1_musig_pubnonce *ptrs[GZ_SIGN_MAX_SIGNERS];
    secp256k1_musig_aggnonce agg;
    secp256k1_musig_session session;
    secp256k1_musig_partial_sig ps;
    gz_sg_err_t e;
    int ok, k;
    if (psig) memset(psig, 0, 32);
    if (!sg_live(sg) || !psig || !nonces) return GZ_SG_E_ARG;
    if (sg->cfg.frozen) return GZ_SG_E_EPOCH;
    if (!(r = round_of(sg, handle)) || !(x = item_of(sg, r, item))) return GZ_SG_E_ROUND;
    if (x->state != SG_RI_NONCE) return GZ_SG_E_NONCE;                   /* no secret nonce: none made, or used */
    /* from here the secret nonce is used up, whatever follows */
    e = GZ_SG_OK;
    if (n != x->n_signers) e = GZ_SG_E_ARG;
    else if (memcmp(nonces[x->pos], x->pubnonce, 66) != 0) e = GZ_SG_E_NONCE;   /* its own nonce, as it gave it */
    if (e == GZ_SG_OK) e = record_round(sg, r);                         /* C7, C10: before the first partial */
    if (e != GZ_SG_OK) {
        gzw_wipe(&x->sec, sizeof x->sec);
        x->state = SG_RI_DONE;
        return e;
    }
    sg->illegal_flag = 0;
    ok = 1;
    for (k = 0; k < n && ok; k++) {
        ok = secp256k1_musig_pubnonce_parse(sg->cfg.secp, &pn[k], nonces[k]);
        ptrs[k] = &pn[k];
    }
    if (ok) ok = secp256k1_musig_nonce_agg(sg->cfg.secp, &agg, ptrs, n) &&
                 secp256k1_musig_nonce_process(sg->cfg.secp, &session, &agg, x->digest, &x->cache, NULL);
    e = ok ? factory_of(sg, r, &kp, &pk) : GZ_SG_E_ARG;
    if (e == GZ_SG_OK) {
#ifdef GZ_SG_TEST_HOOKS
        if (sg->test_poison_partial) {   /* R170-2: one ARG_CHECK in the library, every call still checked */
            sg->test_poison_partial = 0;
            memset(&session, 0, sizeof session);
        }
#endif
        ok = secp256k1_musig_partial_sign(sg->cfg.secp, &ps, &x->sec, &kp, &x->cache, &session);
        /* a self-check: the partial verifies under this party's own key and nonce */
        if (ok) ok = secp256k1_musig_partial_sig_verify(sg->cfg.secp, &ps, &pn[x->pos], &pk, &x->cache, &session);
        if (ok) ok = secp256k1_musig_partial_sig_serialize(sg->cfg.secp, psig, &ps);
        if (!ok) e = GZ_SG_E_INTERNAL;
        SG_TEST_FIRE(sg, SG_AT_PARTIAL);
    }
    gzw_wipe(&kp, sizeof kp);
    gzw_wipe(&x->sec, sizeof x->sec);                                   /* used once, whatever happened */
    x->state = SG_RI_DONE;
    if (e == GZ_SG_OK && sg->illegal_flag) e = GZ_SG_E_INTERNAL;         /* row 170 (c): even if every call said yes */
    if (e != GZ_SG_OK) memset(psig, 0, 32);
    return e;
}

/* ---- C6 and P-2 kind 76: the finals, then the ack (5.11 C6; 5.10 P-2) ---- */

gz_sg_err_t gz_sg_round_final(gz_signer_t *sg, gz_sg_round_t handle, uint16_t item, const uint8_t final_sig[64])
{
    sg_round_t *r;
    sg_ritem_t *x;
    secp256k1_pubkey pk;
    secp256k1_xonly_pubkey xk;
    if (!sg_live(sg) || !final_sig) return GZ_SG_E_ARG;
    if (!(r = round_of(sg, handle)) || !(x = item_of(sg, r, item))) return GZ_SG_E_ROUND;
    /* the item's output key from the signer's own tweaked key aggregation, and its own digest */
    if (!secp256k1_musig_pubkey_get(sg->cfg.secp, &pk, &x->cache) ||
        !secp256k1_xonly_pubkey_from_pubkey(sg->cfg.secp, &xk, NULL, &pk) ||
        !secp256k1_schnorrsig_verify(sg->cfg.secp, final_sig, x->digest, 32, &xk))
        return GZ_SG_E_ROUND;
    memcpy(x->final_sig, final_sig, 64);
    x->have_final = 1;
    return GZ_SG_OK;
}

/* The largest round_ack the signer signs: its two records (messages.md 7.8) with room for odd ones. */
#define SG_ACK_MAX 256u

int sg_ack_ok(const gz_signer_t *sg, const uint8_t scope[32], const uint8_t *records, size_t len)
{
    uint8_t buf[SG_ACK_MAX + 66], held[32], b4[4];
    gz_rmsg_small_t m;
    gz_sign_sha256_t h;
    const sg_round_t *r = NULL;
    uint32_t k;
    size_t i;
    /* the engine's own decoder needs record 240, which the signer appends after signing: a zero stand-in */
    if ((!records && len) || len > SG_ACK_MAX) return 0;
    if (len) memcpy(buf, records, len);
    buf[len] = 0xf0;
    buf[len + 1] = 64;
    memset(buf + len + 2, 0, 64);
    if (gz_rmsg_ack_decode(buf, len + 66, &m) != GZ_RMSG_OK || !m.round_id || !m.held_digest) return 0;
    for (i = 0; i < GZ_SG_ROUNDS && !r; i++)
        if (sg->rounds[i].used && memcmp(sg->rounds[i].round_id, m.round_id, 32) == 0 &&
            memcmp(sg->rounds[i].slot.scope, scope, 32) == 0)
            r = &sg->rounds[i];
    if (!r || !r->recorded || r->n == 0) return 0;          /* a round whose partials this signer made */
    /* C6: every own final held and verified; held_digest over its own items in index order (keep_round
     * keeps them so), TH("gazpacho/held", u32 index || final ...) as gz_rmsg_held_hash */
    gz_sign_tagged_init(&h, "gazpacho/held");
    for (k = 0; k < r->n; k++) {
        const sg_ritem_t *x = &sg->ritems[r->first + k];
        if (!x->have_final) return 0;
        put32be(b4, x->index);
        gz_sign_sha256_write(&h, b4, 4);
        gz_sign_sha256_write(&h, x->final_sig, 64);
    }
    gz_sign_sha256_done(&h, held);
    return memcmp(held, m.held_digest, 32) == 0;
}

void gz_sg_round_close(gz_signer_t *sg, gz_sg_round_t handle)
{
    sg_round_t *r;
    if (!sg_live(sg)) return;
    r = round_of(sg, handle);
    if (r) round_wipe(sg, r);
}
